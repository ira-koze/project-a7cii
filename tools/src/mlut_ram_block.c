/*
 * mlut_ram_block.c — Wave 27: Zero-Lag 60fps Hardware 3D-MLUT v4 (`mlut_ram_c2_v1`)
 *                    Spectral Print-Film & Cinema Monitoring 20^3 Hardware IPSX Engine
 *                    11 Pure Fixed-Point Integer Procedural S-Log3 3D MLUTs (ZERO float / ZERO FP regs!)
 *                    + 16-Slot USB/SD .cube Volatile RAM Pool (100% Wave 15 USB ABI compatible!)
 *                    Freestanding PIC AArch64 runtime block (Levels 36/37/38, 124 B ZERO-ADRP RX cave,
 *                    0 /usr/data/lut writes, 0 NVRAM writes, 0 cpapp patches, 0 LSE, 0 FP/SIMD, 0 libm)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Exclusive Resources (ZERO Collisions across ALL kit/test headers):
 *   - Donor leaf: 0x059eca18 (didx=0x263, grp=602, sid=0x6d3, Cinema Lab -> "Monitor LUT")
 *   - Native rows: 2590..2616 @ 0x059d5f78 (ALL 27 contiguous iconless rows, stride 0xb8, 0 row tree rebinds!)
 *       0      : Off (Stock)
 *       1      : S-709
 *       2      : EL Zone S-Log3      (Built-in #0: Ed Lachman 15-stop scale in S-Log3, Tier A MLSP)
 *       3      : ARRI False Color    (Built-in #1: ARRI IRE False Color calibrated for S-Log3, Tier A MLSP)
 *       4      : Kodak 2383 D65      (Built-in #2: Subtractive CMY Beer-Lambert Spectral Print D65)
 *       5      : ARRI Reveal 709     (Built-in #3: ARRI Reveal-Style Neutral Cine 709)
 *       6      : Kodak Tri-X 400     (Built-in #4: Panchromatic Silver-Gelatin B&W Print)
 *       7      : Fujifilm 3513DI     (Built-in #8: Subtractive CMY Fujifilm 3513DI Print)
 *       8      : CineStill 800T      (Built-in #9: Tungsten 3200K Night-Shoulder Cinema Print)
 *       9      : 2383 D55 [Next]     (Dynamic Print/DP Bank: Kodak 2383 D55 [#7] <-> Mono Clip Check [#10])
 *       10..25 : RAM #1 .. RAM #16   (dynamically renamed to "#N:<Name>" when populated via USB or SD!)
 *       26     : Import SD *.cube    (read-only /mnt/sd/PRIVATE/SONY/PRO/LUT/ -> RAM pool!)
 *   - Tier A MLSP-only scopes: Built-in #5 (IRE Spectrum) & Built-in #6 (Astro Night Red, 8000/8000 G==0&&B==0)
 *   - Custom Key: (0x021600b9, 0x021600ba), CK Group 14 slot[2] @ 0x03e52650, direct 1-press ptr @ 0x0595e098
 *   - RX Cave: 0x016566b0..0x0165672b (124 B inside exclusive 0x016566b0..0x01656750, 0 ADRP)
 *   - Shared 60 fps OSD Toast Mailbox: struct mlut_data +0x50 + Wave 23 UXMB v1 toast bus.
 */

#include "mlut_ram_abi.h"

struct mlut_label_slot {
    u32  va_a, va_b, exp_a, exp_b;
    char text[20];
};

#include "mlut_ram_pool.h"
#include "ux_toast_bus.h"

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_t_)(void);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef void  (*prop_notify_t)(u32 prop_id);
typedef u32   (*lut_mem_alloc_t)(void);
typedef u32   (*lut_copy_dmm_t)(const struct appfw_lut_buf *buf);
typedef void  (*ipc_set_user_t)(const struct appfw_set_user_lut_in *in, u32 *out_err);
typedef void  (*ipc_set_base_t)(const struct appfw_set_base_pic_in *in, u32 *out_err);
typedef void  (*ipc_set_apply_t)(const struct appfw_set_apply_lut_in *in, u32 *out_err);
typedef void  (*mpr_set_vfx_t)(const struct appfw_set_vfx_mlut_in *in, u32 *out_err);
typedef void  (*mpr_set_disp_t)(const struct appfw_video_set_disp_lut_in *in, u32 *out_err);
typedef u32   (*seq_next_id_t)(void);
typedef u32   (*stock_load_t)(u32 user_idx, struct appfw_lut_buf *out);
typedef u32   (*stock_remove_t)(u32 user_idx);

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct mlut_hdr H = {
    MLUT_HDR_MAGIC, MLUT_ABI_VERSION,
    0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct mlut_data *)H.data)
#define DMB_ISH()            __asm__ volatile("dmb ish" ::: "memory")

static inline long sc1(long n, long a) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline long sc2(long n, long a, long b) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory", "cc");
    return x0;
}
static inline long sc3(long n, long a, long b, long c) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static inline long sc4(long n, long a, long b, long c, long d) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c, x3 __asm__("x3") = d;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}
static inline long sc6(long n, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}
#else
/* Host unit-test harness mocks (implemented in test_mlut_ram_v2.c) */
extern struct mlut_data g_host_data;
#define DATA()    (&g_host_data)
#define DMB_ISH() do {} while (0)

extern u32   host_sysmode(void);
extern void *host_alloc_anon(u64 size);
extern void  host_free_anon(void *p, u64 size);
extern u32   host_ensure_dmm_ready(u32 *out_handle);
extern u32   host_lut_copy_to_dmm(const struct appfw_lut_buf *buf);
extern u32   host_ipc_set_user_lut(const struct appfw_set_user_lut_in *in);
extern u32   host_ipc_set_base_pic(const struct appfw_set_base_pic_in *in);
extern u32   host_ipc_set_apply_lut(const struct appfw_set_apply_lut_in *in);
extern u32   host_mpr_set_vfx_mlut(const struct appfw_set_vfx_mlut_in *in);
extern u32   host_mpr_video_set_disp_lut(const struct appfw_video_set_disp_lut_in *in);
extern void  host_set_user_lut_exist(u32 slot, u32 exist, u32 input_sig);
extern void  host_set_ram_prop(u32 prop_id, u32 val);
extern u32   host_get_ram_prop(u32 prop_id);
extern u32   host_log_shoot_val(void);
extern u32   host_embed_lut_val(void);
extern u32   host_gamut_val(void);
extern u32   host_pp_val(void);
extern u32   host_gen_shoot_mode(void);
extern u32   host_sub_mode(void);
extern u32   host_disp_x2c(void);
extern u32   host_cine_mode(void);
extern u32   host_cine_look(void);
extern u32   host_seq_next_id(void);
extern u32   host_label_init(void);
extern int   host_update_slot_label(u32 slot, const char *txt);
extern int   host_update_bank_label(const char *txt);
extern void  host_request_redraw(void);
extern u32   host_stock_load_user_lut(u32 user_idx, struct appfw_lut_buf *out);
extern u32   host_stock_remove_bin(u32 user_idx);
extern u32   host_sd_list_and_read(u32 idx, char *name_out, u32 name_cap, u8 *buf_out, u32 buf_cap, u32 *out_len);
#endif

/* =========================================================================
 * Freestanding String, Memory, Toast & Volatile RAM Pool Helpers
 * ========================================================================= */

static inline void put_le16(u8 *p, u16 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8) & 0xffu);
}

static inline void put_le32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8) & 0xffu);
    p[2] = (u8)((v >> 16) & 0xffu);
    p[3] = (u8)((v >> 24) & 0xffu);
}

static void zero_bytes(void *dst, u64 n) {
    u8 *p = (u8 *)dst;
    for (u64 i = 0u; i < n; i++) p[i] = 0u;
}

static u32 copy_str_lim(char *dst, u32 cap, const char *src) {
    if (cap == 0u) return 0u;
    u32 i = 0u;
    while (i + 1u < cap && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
    return i;
}

static u32 append_str(char *dst, u32 pos, u32 cap, const char *src) {
    if (pos >= cap) return cap ? cap - 1u : 0u;
    while (pos + 1u < cap && *src != '\0') {
        dst[pos++] = *src++;
    }
    dst[pos] = '\0';
    return pos;
}

static u32 append_u32(char *dst, u32 pos, u32 cap, u32 v) {
    char tmp[12];
    u32 n = 0u;
    do {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v != 0u && n < 12u);
    while (n > 0u && pos + 1u < cap) {
        dst[pos++] = tmp[--n];
    }
    if (cap) dst[pos] = '\0';
    return pos;
}

static void to_upper_ascii(char *dst, u32 cap, const char *src) {
    if (cap == 0u) return;
    u32 i = 0u;
    while (i + 1u < cap && src[i] != '\0') {
        char c = src[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - ('a' - 'A'));
        else if (c < 0x20 || c > 0x7e) c = ' ';
        dst[i] = c;
        i++;
    }
    dst[i] = '\0';
}

static struct mlut_ram_pool *get_pool_existing(volatile struct mlut_data *d) {
    u64 p = __atomic_load_n(&d->pool_ptr, __ATOMIC_ACQUIRE);
    if (p < 0x10000ULL) return 0;
    struct mlut_ram_pool *pool = (struct mlut_ram_pool *)p;
    if (pool->magic != MLUT_POOL_MAGIC || pool->version != MLUT_ABI_VERSION) return 0;
    return pool;
}

static struct mlut_ram_pool *get_or_alloc_pool(volatile struct mlut_data *d) {
    struct mlut_ram_pool *pool = get_pool_existing(d);
    if (pool) return pool;

#ifndef HOST_TEST
    long m = sc6(222, 0, (long)sizeof(struct mlut_ram_pool), 3 /* PROT_READ|PROT_WRITE */,
                 0x22 /* MAP_PRIVATE|MAP_ANONYMOUS */, -1, 0);
    if ((m & 0xfffL) != 0 || (u64)m >= 0xfffffffffffff000UL) {
        d->pool_alloc_fails++;
        return 0;
    }
    struct mlut_ram_pool *cand = (struct mlut_ram_pool *)m;
#else
    struct mlut_ram_pool *cand = (struct mlut_ram_pool *)host_alloc_anon(sizeof(struct mlut_ram_pool));
    if (!cand) {
        d->pool_alloc_fails++;
        return 0;
    }
#endif
    cand->magic        = MLUT_POOL_MAGIC;
    cand->version      = MLUT_ABI_VERSION;
    cand->valid_mask   = 0u;
    cand->active_slot  = MLUT_SLOT_NONE;
    cand->upload_count = 0u;
    DMB_ISH();

    u64 expected = 0ULL;
    if (__atomic_compare_exchange_n(&d->pool_ptr, &expected, (u64)cand, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return cand;
    }

#ifndef HOST_TEST
    sc2(215, (long)cand, (long)sizeof(struct mlut_ram_pool));
#else
    host_free_anon(cand, sizeof(struct mlut_ram_pool));
#endif
    return get_pool_existing(d);
}

static u8 *get_or_alloc_builtin_buf(volatile struct mlut_data *d) {
    u64 p = __atomic_load_n(&d->builtin_ptr, __ATOMIC_ACQUIRE);
    if (p >= 0x10000ULL) return (u8 *)p;

#ifndef HOST_TEST
    long m = sc6(222, 0, (long)MLUT_IPSX_MMAP_SIZE, 3, 0x22, -1, 0);
    if ((m & 0xfffL) != 0 || (u64)m >= 0xfffffffffffff000UL) {
        d->pool_alloc_fails++;
        return 0;
    }
    u8 *cand = (u8 *)m;
#else
    u8 *cand = (u8 *)host_alloc_anon(MLUT_IPSX_MMAP_SIZE);
    if (!cand) {
        d->pool_alloc_fails++;
        return 0;
    }
#endif
    DMB_ISH();
    u64 expected = 0ULL;
    if (__atomic_compare_exchange_n(&d->builtin_ptr, &expected, (u64)cand, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return cand;
    }
#ifndef HOST_TEST
    sc2(215, (long)cand, (long)MLUT_IPSX_MMAP_SIZE);
#else
    host_free_anon(cand, MLUT_IPSX_MMAP_SIZE);
#endif
    p = __atomic_load_n(&d->builtin_ptr, __ATOMIC_ACQUIRE);
    return (p >= 0x10000ULL) ? (u8 *)p : 0;
}

#ifndef HOST_TEST
static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 nwords) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < nwords; k++) {
        if (p[k] != exp[k]) return 0;
    }
    return 1;
}

static u32 read_sysmode(void) {
    if (H.base < 0x10000ULL) return 0u;
    u32 *m = APPFW_FN(mode_t_, MLUT_FN_SYSMODE)();
    return m ? *m : *(const volatile u32 *)(H.base + MLUT_OFF_SYSMODE);
}

static void request_appfw_redraw(void) {
    volatile struct mlut_data *d = DATA();
    if (H.base < 0x10000ULL) return;
    if (!prologue_ok(H.base, MLUT_FN_DRAW_STATE_B, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + MLUT_GOT_DRAW_STATE_B);
    u64 dsb_va  = H.base + MLUT_OFF_DRAW_STATE_B;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->wakeup_calls++;
            return;
        }
    }
}

static u32 read_ram_prop_volatile(u32 prop_id) {
    if (H.base < 0x10000ULL) return (prop_id == MLUT_PROP_DISP_LUT_ID) ? MLUT_DISP_LUT_OFF : 0u;
    if (prop_id == MLUT_PROP_DISP_LUT_ID) {
        if (!prologue_ok(H.base, MLUT_FN_DISP_LUT_VAL, G_DISP_LUT_FN, 5u)) return MLUT_DISP_LUT_OFF;
        return __atomic_load_n((const volatile u32 *)(H.base + MLUT_OFF_DISP_LUT_VAL), __ATOMIC_ACQUIRE);
    }
    if (prop_id == MLUT_PROP_SEL_LUT_ID) {
        if (!prologue_ok(H.base, MLUT_FN_SEL_LUT_VAL, G_SEL_LUT_FN, 5u)) return 0u;
        return __atomic_load_n((const volatile u32 *)(H.base + MLUT_OFF_SEL_LUT_VAL), __ATOMIC_ACQUIRE);
    }
    return 0u;
}

static u32 read_guarded_u32(u64 fn_off, const u32 *guard, u64 ram_off, u32 fallback) {
    if (H.base < 0x10000ULL) return fallback;
    if (!prologue_ok(H.base, fn_off, guard, 5u)) return fallback;
    return __atomic_load_n((const volatile u32 *)(H.base + ram_off), __ATOMIC_ACQUIRE);
}

static u32 read_log_shoot_val(void) {
    return read_guarded_u32(MLUT_FN_LOG_SHOOT_VAL, G_LOG_SHOOT_FN, MLUT_OFF_LOG_SHOOT_VAL, 0u);
}

/* Binary-verified Ver. 2.01: 0 = ON, 1 = OFF, 2 = INVALID. Fail-closed returns 0 (ON/BLOCK)! */
static u32 read_embed_lut_val(void) {
    return read_guarded_u32(MLUT_FN_EMBED_LUT_VAL, G_EMBED_LUT_FN, MLUT_OFF_EMBED_LUT_VAL, MLUT_EMBED_LUT_ON);
}

static u32 read_gamut_val(void) {
    if (H.base < 0x10000ULL || !prologue_ok(H.base, MLUT_FN_GAMUT_VAL, G_GAMUT_FN, 5u)) return 0u;
    u32 v = __atomic_load_n((const volatile u32 *)(H.base + MLUT_OFF_GAMUT_VAL), __ATOMIC_ACQUIRE);
    if (v == 2u) {
        v = __atomic_load_n((const volatile u32 *)(H.base + MLUT_OFF_GAMUT_CUR), __ATOMIC_ACQUIRE);
    }
    return (v <= 1u) ? v : 0u;
}

static u32 read_pp_val(void) {
    return read_guarded_u32(MLUT_FN_PP_VAL, G_PP_FN, MLUT_OFF_PP_VAL, 0u);
}

static u32 read_gen_shoot_mode(void) {
    return read_guarded_u32(MLUT_FN_GEN_MODE_VAL, G_GEN_MODE_FN, MLUT_OFF_GEN_MODE_VAL, 0u);
}

static u32 read_sub_mode(void) {
    return read_guarded_u32(MLUT_FN_SUB_MODE_VAL, G_SUB_MODE_FN, MLUT_OFF_SUB_MODE_VAL, 0u);
}

static u32 read_disp_x2c(void) {
    return read_guarded_u32(MLUT_FN_DISP_X2C_VAL, G_DISP_X2C_FN, MLUT_OFF_DISP_X2C_VAL, 0u);
}

static u32 read_cine_mode(void) {
    return read_guarded_u32(MLUT_FN_CINE_MODE_VAL, G_CINE_MODE_FN, MLUT_OFF_CINE_MODE_VAL, 1u);
}

static u32 read_cine_look(void) {
    return read_guarded_u32(MLUT_FN_CINE_LOOK_VAL, G_CINE_LOOK_FN, MLUT_OFF_CINE_LOOK_VAL, 0u);
}

/* Mirror user_lut existence & input_signal in Sony's volatile RAM arrays (0 NVRAM!)
 * so Sony's own sequence_set_base_picture_setting preserves our RAM User LUT across Exposure/WB updates. */
static void set_user_lut_exist_volatile(u32 slot, u32 exist, u32 input_sig) {
    if (H.base < 0x10000ULL || slot >= MLUT_MAX_SLOTS) return;
    if (prologue_ok(H.base, MLUT_FN_USER_EXIST_TBL, G_USER_EXIST_FN, 5u)) {
        volatile u32 *tbl = (volatile u32 *)(H.base + MLUT_OFF_USER_EXIST_TBL);
        __atomic_store_n(&tbl[slot], exist ? 1u : 0u, __ATOMIC_RELEASE);
    }
    if (prologue_ok(H.base, MLUT_FN_USER_INSIG_TBL, G_USER_INSIG_FN, 5u)) {
        volatile u32 *tbl = (volatile u32 *)(H.base + MLUT_OFF_USER_INSIG_TBL);
        __atomic_store_n(&tbl[slot], input_sig ? 1u : 0u, __ATOMIC_RELEASE);
    }
    DMB_ISH();
}

/* Pure volatile-RAM property write + guarded observer notify (ZERO NVRAM writes!) */
__attribute__((noinline)) static void set_ram_prop_volatile(u32 prop_id, u32 val) {
    if (H.base < 0x10000ULL) return;
    u64 val_off = 0UL, shad_off = 0UL, inh_off = 0UL, fn_off = 0UL;
    const u32 *g_fn = 0;

    if (prop_id == MLUT_PROP_DISP_LUT_ID) {
        val_off  = MLUT_OFF_DISP_LUT_VAL;
        shad_off = MLUT_OFF_DISP_LUT_SHAD;
        inh_off  = MLUT_OFF_DISP_LUT_INH;
        fn_off   = MLUT_FN_DISP_LUT_VAL;
        g_fn     = G_DISP_LUT_FN;
    } else if (prop_id == MLUT_PROP_SEL_LUT_ID) {
        val_off  = MLUT_OFF_SEL_LUT_VAL;
        shad_off = MLUT_OFF_SEL_LUT_SHAD;
        inh_off  = MLUT_OFF_SEL_LUT_INH;
        fn_off   = MLUT_FN_SEL_LUT_VAL;
        g_fn     = G_SEL_LUT_FN;
    } else {
        return;
    }

    if (!prologue_ok(H.base, fn_off, g_fn, 5u)) return;

    volatile u32 *vptr = (volatile u32 *)(H.base + val_off);
    u32 prev = __atomic_load_n(vptr, __ATOMIC_ACQUIRE);
    u64 shad_va = *(const volatile u64 *)(H.base + shad_off);
    if (shad_va >= 0x10000ULL && shad_va < 0xffffffffffff0000ULL && (shad_va & 3ULL) == 0ULL) {
        volatile u32 *sptr = (volatile u32 *)shad_va;
        if (__atomic_load_n(sptr, __ATOMIC_ACQUIRE) == prev) {
            __atomic_store_n(sptr, val, __ATOMIC_RELEASE);
        }
    }
    __atomic_store_n(vptr, val, __ATOMIC_RELEASE);
    DMB_ISH();

    /* Guarded live observer notification */
    if (*(const volatile u8 *)(H.base + inh_off) != 0u) return;
    if (*(const volatile u8 *)(H.base + MLUT_OFF_PROP_READY1) == 0u) return;
    if (*(const volatile u8 *)(H.base + MLUT_OFF_PROP_READY2) == 0u) return;
    if (*(const volatile u64 *)(H.base + MLUT_OFF_PROP_BUCKETS) == 0UL) return;
    u64 obs_map = *(const volatile u64 *)(H.base + MLUT_OFF_PROP_OBSMAP);
    if (!obs_map || *(const volatile u64 *)(obs_map + 8UL) == 0UL) return;
    if (!prologue_ok(H.base, MLUT_FN_PROP_NOTIFY1, G_PROP_NOTIFY1, 6u)) return;
    if (!prologue_ok(H.base, MLUT_FN_PROP_NOTIFY2, G_PROP_NOTIFY2, 2u)) return;

    APPFW_FN(prop_notify_t, MLUT_FN_PROP_NOTIFY1)(prop_id);
    APPFW_FN(prop_notify_t, MLUT_FN_PROP_NOTIFY2)(prop_id);
}

static u32 read_dmm_handles(u32 *out_h0, u32 *out_h1) {
    if (H.base < 0x10000ULL) return 0u;
    u64 p0 = *(const volatile u64 *)(H.base + MLUT_PTR_DMM_SLOT0);
    u64 p1 = *(const volatile u64 *)(H.base + MLUT_PTR_DMM_SLOT1);
    if (p0 < 0x10000ULL || p1 < 0x10000ULL) return 0u;
    *out_h0 = *(const volatile u32 *)(p0 + 4UL);
    *out_h1 = *(const volatile u32 *)(p1 + 4UL);
    return 1u;
}

static u32 ensure_dmm_ready(u32 *out_handle) {
    u32 h0 = 0u, h1 = 0u;
    if (!read_dmm_handles(&h0, &h1)) return 0u;
    if (h0 == 0u || h1 == 0u) {
        if (!prologue_ok(H.base, MLUT_FN_MEM_ALLOC, G_MEM_ALLOC, 6u)) return 0u;
        (void)APPFW_FN(lut_mem_alloc_t, MLUT_FN_MEM_ALLOC)();
        if (!read_dmm_handles(&h0, &h1) || h0 == 0u || h1 == 0u) return 0u;
    }
    *out_handle = h1;
    return 1u;
}

static u32 call_lut_copy_to_dmm(const struct appfw_lut_buf *buf) {
    if (!prologue_ok(H.base, MLUT_FN_COPY_TO_DMM, G_COPY_TO_DMM, 6u)) return 0u;
    return (APPFW_FN(lut_copy_dmm_t, MLUT_FN_COPY_TO_DMM)(buf) & 0xffu) != 0u ? 1u : 0u;
}

static u32 runtime_dmm_linked(void) {
    if (H.base < 0x10000ULL) return 0u;
    u64 g1 = *(const volatile u64 *)(H.base + MLUT_GOT_PLT_MPR);
    u64 g2 = *(const volatile u64 *)(H.base + MLUT_GOT_PLT_IPC);
    if (g1 < 0x10000ULL || g1 == MLUT_PLT0_UNLINKED || g1 == H.base + MLUT_PLT0_UNLINKED) return 0u;
    if (g2 < 0x10000ULL || g2 == MLUT_PLT0_UNLINKED || g2 == H.base + MLUT_PLT0_UNLINKED) return 0u;
    return 1u;
}

static u32 call_seq_next_id(void) {
    if (H.base < 0x10000ULL || !runtime_dmm_linked()) return 0u;
    if (!prologue_ok(H.base, MLUT_FN_SEQ_NEXT_ID, G_SEQ_NEXT_ID, 6u)) return 0u;
    return APPFW_FN(seq_next_id_t, MLUT_FN_SEQ_NEXT_ID)();
}

static u32 call_ipc_set_user_lut(const struct appfw_set_user_lut_in *in) {
    if (!runtime_dmm_linked()) return 0u;
    if (!prologue_ok(H.base, MLUT_FN_IPC_SET_USER, G_IPC_SET_USER, 6u)) return 0xFFFFFFFFu;
    u32 err = 0u;
    APPFW_FN(ipc_set_user_t, MLUT_FN_IPC_SET_USER)(in, &err);
    return err;
}

static u32 call_ipc_set_base_pic(const struct appfw_set_base_pic_in *in) {
    if (!runtime_dmm_linked()) return 0u;
    if (!prologue_ok(H.base, MLUT_FN_IPC_SET_BASEPIC, G_IPC_SET_BASE, 8u)) return 0xFFFFFFFFu;
    u32 err = 0u;
    APPFW_FN(ipc_set_base_t, MLUT_FN_IPC_SET_BASEPIC)(in, &err);
    return err;
}

static u32 call_ipc_set_apply_lut(const struct appfw_set_apply_lut_in *in) {
    if (!runtime_dmm_linked()) return 0u;
    if (!prologue_ok(H.base, MLUT_FN_IPC_SET_APPLY, G_IPC_SET_APPLY, 8u)) return 0xFFFFFFFFu;
    u32 err = 0u;
    APPFW_FN(ipc_set_apply_t, MLUT_FN_IPC_SET_APPLY)(in, &err);
    return err;
}

static u32 call_mpr_set_vfx_mlut(const struct appfw_set_vfx_mlut_in *in) {
    if (!runtime_dmm_linked()) return 0u;
    if (!prologue_ok(H.base, MLUT_FN_MPR_SET_VFX, G_MPR_SET_VFX, 6u)) return 0xFFFFFFFFu;
    u32 err = 0u;
    APPFW_FN(mpr_set_vfx_t, MLUT_FN_MPR_SET_VFX)(in, &err);
    return err;
}

static u32 call_mpr_video_set_disp_lut(const struct appfw_video_set_disp_lut_in *in) {
    if (!runtime_dmm_linked()) return 0u;
    if (!prologue_ok(H.base, MLUT_FN_MPR_SET_DISP, G_MPR_SET_DISP, 8u)) return 0xFFFFFFFFu;
    u32 err = 0u;
    APPFW_FN(mpr_set_disp_t, MLUT_FN_MPR_SET_DISP)(in, &err);
    return err;
}

__attribute__((noinline)) static u32 label_make_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct mlut_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;

    u64 a = (u64)APPFW_FN(dlsym_t, MLUT_FN_DLSYM)(0, s_inst);
    u64 lb = a - MLUT_LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    if (!prologue_ok(lb, MLUT_LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, MLUT_LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    __atomic_store_n(&d->libobj_base, lb, __ATOMIC_RELEASE);

    u64 impl  = *(const volatile u64 *)(lb + MLUT_LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 3u;

    for (u32 k = 0u; k < MLUT_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + MLUT_LABELS[k].va_a);
        u32 vb = *(const volatile u32 *)(H.base + MLUT_LABELS[k].va_b);
        if (!(va == MLUT_LABELS[k].exp_a || (va >> 24u) == 1u) ||
            !(vb == MLUT_LABELS[k].exp_b || (vb >> 24u) == 1u)) return 4u;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;

    u32 code = 1u;
    mktext_t mk = (mktext_t)(lb + MLUT_LIBOBJ_MKTEXT);
    for (u32 k = 0u; k < MLUT_NLABELS && code == 1u; k++) {
        int id = mk((void *)table, MLUT_LABELS[k].text, (void *)&d->rec_fixed[2u * k]);
        if (id == -1 || ((u32)id >> 24u) != 1u) { code = 3u; break; }
        if (k == 0u) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + MLUT_LABELS[k].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + MLUT_LABELS[k].va_b)) != 4) {
            code = 5u;
        }
    }
    sc1(57, fd);
    return code;
}

__attribute__((noinline)) static int update_row_label_dyn(u32 row_idx, char *dst_buf, u64 *rec_pair, const char *txt) {
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct mlut_data *d = DATA();
    if (row_idx >= MLUT_NROWS || H.base < 0x10000ULL) return 0;
    u64 lb = __atomic_load_n(&d->libobj_base, __ATOMIC_ACQUIRE);
    if (!lb || (lb & 0xfffUL)) return 0;
    u64 impl  = *(const volatile u64 *)(lb + MLUT_LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 0;

    copy_str_lim(dst_buf, 24u, txt);

    mktext_t mk = (mktext_t)(lb + MLUT_LIBOBJ_MKTEXT);
    int id = mk((void *)table, dst_buf, (void *)rec_pair);
    if (id == -1 || ((u32)id >> 24u) != 1u) return 0;

    u64 rva = H.base + MLUT_ROWS_VA + (u64)row_idx * MLUT_ROW_STRIDE;
    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 0;
    volatile u32 v = (u32)id;
    int ok = (sc4(68, fd, (long)&v, 4, (long)(rva + 0x08UL)) == 4 &&
              sc4(68, fd, (long)&v, 4, (long)(rva + 0x10UL)) == 4);
    sc1(57, fd);
    return ok;
}

static int update_one_slot_label(u32 slot, const char *txt) {
    volatile struct mlut_data *d = DATA();
    if (slot >= MLUT_MAX_SLOTS) return 0;
    return update_row_label_dyn(MLUT_ROW_RAM_BASE + slot, (char *)d->dyn_label_txt[slot], (u64 *)&d->rec_dyn[slot][0], txt);
}

static int update_bank_row_label(const char *txt) {
    volatile struct mlut_data *d = DATA();
    return update_row_label_dyn(MLUT_ROW_BANK, (char *)d->bank_label_txt, (u64 *)&d->rec_bank[0], txt);
}
#else
static u32  read_sysmode(void) { return host_sysmode(); }
static void request_appfw_redraw(void) { host_request_redraw(); DATA()->wakeup_calls++; }
static void set_ram_prop_volatile(u32 prop_id, u32 val) { host_set_ram_prop(prop_id, val); }
static u32  read_ram_prop_volatile(u32 prop_id) { return host_get_ram_prop(prop_id); }
static u32  read_log_shoot_val(void) { return host_log_shoot_val(); }
static u32  read_embed_lut_val(void) { return host_embed_lut_val(); }
static u32  read_gamut_val(void) { return host_gamut_val(); }
static u32  read_pp_val(void) { return host_pp_val(); }
static u32  read_gen_shoot_mode(void) { return host_gen_shoot_mode(); }
static u32  read_sub_mode(void) { return host_sub_mode(); }
static u32  read_disp_x2c(void) { return host_disp_x2c(); }
static u32  read_cine_mode(void) { return host_cine_mode(); }
static u32  read_cine_look(void) { return host_cine_look(); }
static void set_user_lut_exist_volatile(u32 slot, u32 exist, u32 input_sig) { host_set_user_lut_exist(slot, exist, input_sig); }
static u32  call_seq_next_id(void) { return host_seq_next_id(); }
static u32  ensure_dmm_ready(u32 *out_handle) { return host_ensure_dmm_ready(out_handle); }
static u32  call_lut_copy_to_dmm(const struct appfw_lut_buf *buf) { return host_lut_copy_to_dmm(buf); }
static u32  call_ipc_set_user_lut(const struct appfw_set_user_lut_in *in) { return host_ipc_set_user_lut(in); }
static u32  call_ipc_set_base_pic(const struct appfw_set_base_pic_in *in) { return host_ipc_set_base_pic(in); }
static u32  call_ipc_set_apply_lut(const struct appfw_set_apply_lut_in *in) { return host_ipc_set_apply_lut(in); }
static u32  call_mpr_set_vfx_mlut(const struct appfw_set_vfx_mlut_in *in) { return host_mpr_set_vfx_mlut(in); }
static u32  call_mpr_video_set_disp_lut(const struct appfw_video_set_disp_lut_in *in) { return host_mpr_video_set_disp_lut(in); }
static u32  label_make_once(void) { return host_label_init(); }
static u32  runtime_dmm_linked(void) { return 1u; }
static int  update_one_slot_label(u32 slot, const char *txt) {
    volatile struct mlut_data *d = DATA();
    copy_str_lim((char *)d->dyn_label_txt[slot], 24u, txt);
    return host_update_slot_label(slot, (const char *)d->dyn_label_txt[slot]);
}
static int  update_bank_row_label(const char *txt) {
    volatile struct mlut_data *d = DATA();
    copy_str_lim((char *)d->bank_label_txt, 24u, txt);
    return host_update_bank_label((const char *)d->bank_label_txt);
}
#endif

static void mlut_post_toast(volatile struct mlut_data *d, u32 accent, u32 dur_ms, const char *msg) {
    char clean[48];
    to_upper_ascii(clean, sizeof(clean), msg);
#ifndef HOST_TEST
    ux_u64 ux_base = H.base;
#else
    ux_u64 ux_base = 0ULL;
#endif
    u32 prio   = (accent == UX_ACCENT_WARN) ? UX_PRIO_WARN : UX_PRIO_ACTION;
    u32 ux_dur = (prio == UX_PRIO_WARN) ? 3000u : 1500u;
    (void)ux_post_toast(ux_base, UX_SRC_MLUT, prio, accent, ux_dur,
                        UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, clean);

    /* Preserve Wave 15-26 legacy +0x50 toast mailbox 100% intact */
    for (u32 i = 0u; i < 36u; i++) {
        d->toast_text[i] = clean[i];
        if (clean[i] == '\0') break;
    }
    d->toast_text[35] = '\0';
    d->toast_accent   = (accent <= MLUT_ACCENT_WARN) ? accent : MLUT_ACCENT_CYAN;
    d->toast_dur_ms   = dur_ms;
    DMB_ISH();
    __atomic_fetch_add(&d->toast_seq, 1u, __ATOMIC_RELEASE);
    request_appfw_redraw();
}

static void sync_dirty_slot_labels(volatile struct mlut_data *d) {
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 1u) return;
    u32 dirty = __atomic_exchange_n(&d->label_dirty_mask, 0u, __ATOMIC_ACQ_REL);
    if (!dirty) return;
    struct mlut_ram_pool *pool = get_pool_existing(d);
    if (!pool) return;
    for (u32 s = 0u; s < MLUT_MAX_SLOTS; s++) {
        if (((dirty >> s) & 1u) == 0u) continue;
        char lbl[24];
        u32 p = 0u;
        if (((pool->valid_mask >> s) & 1u) != 0u && pool->names[s][0] != '\0') {
            p = append_str(lbl, p, sizeof(lbl), "#");
            p = append_u32(lbl, p, sizeof(lbl), s + 1u);
            p = append_str(lbl, p, sizeof(lbl), ":");
            (void)append_str(lbl, p, sizeof(lbl), pool->names[s]);
        } else {
            p = append_str(lbl, p, sizeof(lbl), "RAM #");
            (void)append_u32(lbl, p, sizeof(lbl), s + 1u);
        }
        (void)update_one_slot_label(s, lbl);
    }
}

static void ensure_labels(void) {
    volatile struct mlut_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        u32 expected = 0u;
        if (__atomic_compare_exchange_n(&d->label, &expected, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            u32 res = label_make_once();
            __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
        }
    }
    if (__atomic_load_n(&d->label_dirty_mask, __ATOMIC_ACQUIRE) != 0u) {
        sync_dirty_slot_labels(d);
    }
}

/* =========================================================================
 * Wave 27 Pure Fixed-Point Integer Q28 / Q30 Color Science Engine
 *   - 0 float / 0 double / 0 FP registers / 0 SIMD / 0 libm (-mgeneral-regs-only!)
 *   - 11 Zero-USB Procedural 20^3 S-Log3/S-Gamut3.Cine IPSX Hardware LUTs
 *   - Exact 0-LSB deterministic bit parity across AArch64, x86_64, & Python!
 * ========================================================================= */

#define Q28_SHIFT          28
#define Q28_ONE            (1LL << Q28_SHIFT)   /* 268,435,456 */
#define Q28_HALF           (1LL << (Q28_SHIFT - 1))

#define Q28_1023           274609471488LL
#define Q28_SLOG3_CUT      45958913528LL        /* 171.2102946929 * 2^28 */
#define Q28_SLOG3_420      112742891520LL       /* 420.0 * 2^28 */
#define Q28_SLOG3_95       25501368320LL        /* 95.0 * 2^28 */
#define Q28_SLOG3_EXP      3410032LL            /* (log2(10) / 261.5) * 2^28 */
#define Q28_SLOG3_LIN      39626LL              /* (0.01125 / 76.2102946929) * 2^28 */
#define Q28_019            51002737LL           /* 0.19 * 2^28 */
#define Q28_001            2684355LL            /* 0.01 * 2^28 */
#define Q28_INV18          1491308089LL         /* (1.0 / 0.18) * 2^28 */
#define Q28_LOG2_10_NEG    (-891723283LL)       /* -log2(10) * 2^28 */
#define Q28_SQRT2          379625062LL          /* sqrt(2) * 2^28 */
#define Q28_2_OV_LN2       774541002LL          /* (2 / ln(2)) * 2^28 */
#define Q28_LN2            186065279LL          /* ln(2) * 2^28 */

#define Q30_SHIFT          30
#define Q30_ONE            (1LL << Q30_SHIFT)   /* 1,073,741,824 */
#define Q30_HALF           (1LL << (Q30_SHIFT - 1))

static const u32 IPSX_REG_WORDS_C[31] = {
    0x00000001u, 0x00000000u, 0x00000000u, 0x00000000u,
    0x00000000u, 0x00010101u, 0x00000000u, 0x00000000u,
    0x00000000u, 0x00000000u, 0x00000000u,
    0x000002F8u, 0x00000447u, 0x00000596u, 0x000006E4u,
    0x00000833u, 0x00000981u, 0x00000AD0u, 0x00000C1Fu,
    0x00000D6Du, 0x00000EBCu, 0x0000100Bu, 0x00001159u,
    0x000012A8u, 0x000013F7u, 0x00001545u, 0x00001694u,
    0x000017E2u, 0x00001931u, 0x00001A80u, 0x00001BCEu,
};

/* Exact Ver. 2.01 Sony IPSX 20-point S-Log3 lattice knots in Q28 (0.092864 .. 0.868998) */
static const i32 IPSX_KNOTS_Q28[20] = {
    24928024,  35893388,  46858752,  57824112,  68789480,
    79754840,  90720200, 101685568, 112650928, 123616296,
   134581664, 145547024, 156512384, 167477744, 178443104,
   189408480, 200373840, 211339200, 222304576, 233269920,
};

/* Precomputed Sony IPSX 20-point grid indices & Q30 fractions for 17^3 and 33^3 .cube files */
static const u8 CUBE17_I0[20] = { 1, 2, 2, 3, 4, 4, 5, 6, 6, 7, 8, 8, 9, 9, 10, 11, 11, 12, 13, 13 };
static const u8 CUBE17_I1[20] = { 2, 3, 3, 4, 5, 5, 6, 7, 7, 8, 9, 9, 10, 10, 11, 12, 12, 13, 14, 14 };
static const i32 CUBE17_FQ30[20] = {
    521651712,  149693184,  851476480,  479517696,  107559424,
    809342464,  437383680,   65425408,  767208448,  395250176,
     23291904,  725074944,  353116160, 1054899200,  682940416,
    310982656, 1012765696,  640806912,  268849152,  970631168,
};

static const u8 CUBE33_I0[20] = { 2, 4, 5, 6, 8, 9, 10, 12, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27 };
static const u8 CUBE33_I1[20] = { 3, 5, 6, 7, 9, 10, 11, 13, 14, 15, 17, 18, 19, 20, 22, 23, 24, 26, 27, 28 };
static const i32 CUBE33_FQ30[20] = {
   1043303424,  299386368,  629211136,  959035392,  215118848,
    544943104,  874767360,  130850816,  460675072,  790500352,
     46583808,  376408064,  706232320, 1036056576,  292139008,
    621965312,  951789568,  207872000,  537698304,  867520512,
};

static inline i64 q28_clamp01(i64 v) {
    if (v < 0LL) return 0LL;
    if (v > Q28_ONE) return Q28_ONE;
    return v;
}

/* Native 64x64->128 multiply (AArch64 MUL + SMULH, 0 libgcc calls, 0 FP!) */
static inline i64 q28_mul(i64 a, i64 b) {
    __int128 p = (__int128)a * (__int128)b;
    if (p >= 0) {
        return (i64)((p + (__int128)Q28_HALF) >> Q28_SHIFT);
    }
    return -(i64)(((-p) + (__int128)Q28_HALF) >> Q28_SHIFT);
}

/* Pure 64-bit integer fixed-point division (AArch64 SDIV, 0 __divti3, 0 FP!) */
static i64 q28_div(i64 a, i64 b) {
    if (b == 0LL) return 0LL;
    int neg = ((a < 0LL) ^ (b < 0LL));
    u64 na = (a < 0LL) ? (u64)(-a) : (u64)a;
    u64 nb = (b < 0LL) ? (u64)(-b) : (u64)b;
    int sh = Q28_SHIFT;
    while (sh > 0 && na >= (1ULL << (62 - sh))) {
        nb >>= 1u;
        sh--;
    }
    if (nb == 0ULL) return neg ? (-16LL * Q28_ONE) : (16LL * Q28_ONE);
    u64 v = ((na << (u32)sh) + (nb >> 1u)) / nb;
    return neg ? -(i64)v : (i64)v;
}

/* Pure-integer Q28 log2(x) using AArch64 CLZ + degree-7 minimax odd polynomial (0 FP, 0 libm!) */
static i64 q28_log2(i64 x) {
    if (x <= 0LL) return -100LL * Q28_ONE;
    u64 ux = (u64)x;
    int k = 63 - __builtin_clzll(ux);
    i64 exp = (i64)(k - Q28_SHIFT);
    i64 m = (k >= Q28_SHIFT) ? (i64)(ux >> (u32)(k - Q28_SHIFT)) : (i64)(ux << (u32)(Q28_SHIFT - k));
    if (m >= Q28_SQRT2) {
        m >>= 1;
        exp += 1LL;
    }
    i64 t  = q28_div(m - Q28_ONE, m + Q28_ONE);
    i64 t2 = q28_mul(t, t);
    i64 poly = q28_mul(38347923LL, t2) + 53687091LL; /* 1/7 * t^2 + 1/5 */
    poly     = q28_mul(poly, t2)       + 89478485LL; /* + 1/3 */
    poly     = q28_mul(poly, t2)       + Q28_ONE;    /* + 1 */
    i64 log2_m = q28_mul(Q28_2_OV_LN2, q28_mul(t, poly));
    return (exp << Q28_SHIFT) + log2_m;
}

/* Pure-integer Q28 exp2(x) using range reduction + degree-6 Horner Taylor (0 FP, 0 libm!) */
static i64 q28_exp2(i64 x) {
    if (x < -28LL * Q28_ONE) return 0LL;
    if (x >  14LL * Q28_ONE) x = 14LL * Q28_ONE;
    i64 k = (x >= 0LL) ? ((x + Q28_HALF) >> Q28_SHIFT) : -(((-x) + Q28_HALF) >> Q28_SHIFT);
    i64 f = x - (k << Q28_SHIFT);
    i64 u = q28_mul(f, Q28_LN2);
    i64 p = q28_mul(u, 372827LL)   + 2236962LL;   /* 1/720 * u + 1/120 */
    p     = q28_mul(p, u)          + 11184811LL;  /* + 1/24 */
    p     = q28_mul(p, u)          + 44739243LL;  /* + 1/6 */
    p     = q28_mul(p, u)          + 134217728LL; /* + 1/2 */
    p     = q28_mul(p, u)          + Q28_ONE;     /* + 1 */
    p     = q28_mul(p, u)          + Q28_ONE;     /* + 1 */
    if (k >= 0LL) {
        return p << (u32)k;
    }
    i64 s = -k;
    if (s > 34LL) return 0LL;
    return (p + (1LL << (u32)(s - 1LL))) >> (u32)s;
}

static inline i64 q28_pow(i64 base, i64 exp_q28) {
    if (base <= 0LL) return 0LL;
    return q28_exp2(q28_mul(exp_q28, q28_log2(base)));
}

/* Official Sony S-Log3 EOTF in pure Q28 integer math */
static i64 slog3_to_lin_q28(i64 x) {
    i64 c = q28_mul(x, Q28_1023);
    if (c >= Q28_SLOG3_CUT) {
        i64 e = q28_mul(c - Q28_SLOG3_420, Q28_SLOG3_EXP);
        i64 v = q28_mul(q28_exp2(e), Q28_019) - Q28_001;
        return (v > 0LL) ? v : 0LL;
    }
    i64 v = q28_mul(c - Q28_SLOG3_95, Q28_SLOG3_LIN);
    return (v > 0LL) ? v : 0LL;
}

/* Published Sony S-Gamut3.Cine -> Rec.709 linear matrix + AMPAS C1 gamut compression (Q28) */
static void sg3c_to_709_soft_q28(i64 r, i64 g, i64 b, i64 *or_, i64 *og, i64 *ob) {
    i64 r7 = q28_mul(436730352LL, r) + q28_mul(-144992329LL, g) + q28_mul(-23302586LL, b);
    i64 g7 = q28_mul(-47919890LL, r) + q28_mul( 380625617LL, g) + q28_mul(-64270266LL, b);
    i64 b7 = q28_mul(-11928226LL, r) + q28_mul( -52591874LL, g) + q28_mul(332955556LL, b);
    i64 m = r7;
    if (g7 > m) m = g7;
    if (b7 > m) m = b7;
    if (m <= 268LL) { /* <= 1e-6 */
        *or_ = 0LL; *og = 0LL; *ob = 0LL;
        return;
    }
    const i64 th  = 228170138LL; /* 0.85 * 2^28 */
    const i64 lim =  40265318LL; /* 0.15 * 2^28 */
    i64 ch[3] = { r7, g7, b7 };
    for (u32 i = 0u; i < 3u; i++) {
        i64 d = q28_div(m - ch[i], m);
        if (d > th) {
            i64 e = d - th;
            d = th + q28_div(q28_mul(lim, e), lim + e);
        }
        i64 v = q28_mul(m, Q28_ONE - d);
        ch[i] = (v < 0LL) ? 0LL : v;
    }
    *or_ = ch[0]; *og = ch[1]; *ob = ch[2];
}

/* ITU-R BT.709 Display OETF in pure Q28 */
static i64 bt709_oetf_q28(i64 v) {
    v = q28_clamp01(v);
    if (v < 4831838LL) { /* 0.018 * 2^28 */
        return q28_mul(1207959552LL, v); /* 4.5 * v */
    }
    return q28_clamp01(q28_mul(295010566LL, q28_pow(v, 120795955LL)) - 26575110LL); /* 1.099 * v^0.45 - 0.099 */
}

/* Compact Pure-.rodata Subtractive CMY Beer-Lambert Cinema Print Stock Specification (ZERO pointers!) */
struct mlut_print_spec {
    i32 m_neg[9];    /* Negative-to-print interlayer matrix (row sums == 1.0 in Q28) */
    i32 m_dye[9];    /* Beer-Lambert subtractive CMY dye cross-coupling matrix (row sums == 1.0) */
    i32 d_min;       /* Film base minimum optical density (Q28) */
    i32 d_max;       /* Print black maximum optical density (Q28) */
    i32 gamma;       /* H&D print logistic contrast slope (Q28) */
    i32 pivot;       /* H&D log2 exposure pivot relative to 18% gray (Q28) */
    i32 exp_scale;   /* Print exposure trim (Q28, 1.0 = 268435456) */
    i32 wp_rgb[3];   /* Projection white-point balance (D65=1,1,1; D55=warm; 800T=tungsten) */
    i32 sh_rgb[3];   /* Subtle shadow split-tone offsets (Q28) */
    i32 hi_rgb[3];   /* Subtle highlight shoulder split-tone offsets (Q28) */
};

/* 0=Kodak 2383 D65, 1=Kodak 2383 D55 Warm, 2=Fujifilm 3513DI, 3=CineStill 800T Night Shoulder */
static const struct mlut_print_spec PRINT_SPECS[4] = {
    { /* [0] Kodak 2383 D65 — True Subtractive CMY Beer-Lambert Cinema Print */
        {  284541583, -10737418,  -5368709,
            -5368709, 281857229,  -8053064,
            -9395241, -14763950, 292594647 },
        {  244276265,  16106127,   8053064,
            10737418, 238907556,  18790482,
             5368709,  13421773, 249644974 },
        9395241, 684510413, 166429983, -550292685, 268435456,
        { 268435456, 268435456, 268435456 },
        { -17448305,   4026532,  21474836 },
        {  12079596,   4294967, -13958644 },
    },
    { /* [1] Kodak 2383 D55 — Warm 5500K Theatrical Print Stock */
        {  284541583, -10737418,  -5368709,
            -5368709, 281857229,  -8053064,
            -9395241, -14763950, 292594647 },
        {  244276265,  16106127,   8053064,
            10737418, 238907556,  18790482,
             5368709,  13421773, 249644974 },
        9395241, 684510413, 166429983, -550292685, 268435456,
        { 280515052, 268435456, 242934088 },
        { -10737418,   3221225,  13421773 },
        {  15569256,   5905580, -19327353 },
    },
    { /* [2] Fujifilm 3513DI — Subtractive CMY Emerald-Green & Velvety-Toe Print */
        {  277830697,  -6710886,  -2684355,
            -9395241, 283199406,  -5368709,
            -5368709,  -8053064, 281857229 },
        {  246960620,  13421773,   8053064,
            13421773, 241591910,  13421773,
             5368709,  16106127, 246960620 },
        11274289, 630823322, 150323855, -550292685, 268435456,
        { 265751101, 271656681, 269777633 },
        { -12884902,   8053064,  10737418 },
        {   7516193,   3758096,  -5905580 },
    },
    { /* [3] CineStill 800T — Tungsten 3200K Night-Shoulder Print */
        {  285883761, -10737418,  -6710886,
            -6710886, 280515052,  -5368709,
            -8053064, -13421773, 289910292 },
        {  241591910,  16106127,  10737418,
            10737418, 238907556,  18790482,
             8053064,  13421773, 246960620 },
        10200547, 644245094, 155692564, -577136230, 295279002,
        { 256355860, 267093279, 280515052 },
        { -22817014,   2147484,  29527900 },
        {  22817014,   5368709, -18253611 },
    },
};

static void eval_subtractive_print_q28(i64 r7, i64 g7, i64 b7, const struct mlut_print_spec *sp, i64 out_rgb[3]) {
    i64 sc = (i64)sp->exp_scale;
    i64 e[3];
    for (u32 c = 0u; c < 3u; c++) {
        i64 v = q28_mul((i64)sp->m_neg[c * 3u + 0u], r7)
              + q28_mul((i64)sp->m_neg[c * 3u + 1u], g7)
              + q28_mul((i64)sp->m_neg[c * 3u + 2u], b7);
        v = q28_mul(sc, v);
        e[c] = (v < 2684LL) ? 2684LL : v; /* clamp >= 1e-5 */
    }

    i64 d_min  = (i64)sp->d_min;
    i64 d_max  = (i64)sp->d_max;
    i64 d_span = d_max - d_min;
    i64 gam    = (i64)sp->gamma;
    i64 piv    = (i64)sp->pivot;

    /* 1. H&D Subtractive CMY Optical Density Curves */
    i64 cmy[3];
    for (u32 c = 0u; c < 3u; c++) {
        i64 st  = q28_log2(q28_mul(e[c], Q28_INV18));
        i64 arg = q28_mul(gam, st - piv);
        cmy[c]  = d_min + q28_div(d_span, Q28_ONE + q28_exp2(arg));
    }

    /* 2. Beer-Lambert Subtractive Dye-Coupling Matrix (unwanted secondary absorptions) */
    i64 d_eff[3];
    for (u32 c = 0u; c < 3u; c++) {
        d_eff[c] = q28_mul((i64)sp->m_dye[c * 3u + 0u], cmy[0])
                 + q28_mul((i64)sp->m_dye[c * 3u + 1u], cmy[1])
                 + q28_mul((i64)sp->m_dye[c * 3u + 2u], cmy[2]);
    }

    /* 3. Beer-Lambert Transmittance T = 10^(-D_eff), black-normalized + white-point balance + BT.709 OETF */
    i64 t_min    = q28_exp2(q28_mul(Q28_LOG2_10_NEG, d_max));
    i64 t_max    = q28_exp2(q28_mul(Q28_LOG2_10_NEG, d_min));
    i64 inv_span = q28_div(Q28_ONE, t_max - t_min);

    i64 o[3];
    for (u32 c = 0u; c < 3u; c++) {
        i64 tr  = q28_exp2(q28_mul(Q28_LOG2_10_NEG, d_eff[c]));
        i64 lin = q28_clamp01(q28_mul(tr - t_min, inv_span));
        lin     = q28_clamp01(q28_mul(lin, (i64)sp->wp_rgb[c]));
        o[c]    = bt709_oetf_q28(lin);
    }

    /* 4. Smooth luminance-keyed shadow/highlight print split-tone (vanishes at 0, mid, and 1) */
    i64 y = q28_mul(57069378LL, o[0]) + q28_mul(191985038LL, o[1]) + q28_mul(19381040LL, o[2]);
    i64 sh = Q28_ONE - q28_mul(y, 697932186LL); /* 1.0 - 2.6 * y */
    sh = (sh > 0LL) ? q28_mul(sh, y) : 0LL;
    i64 hi = q28_mul(y - 134217728LL, 536870912LL); /* (y - 0.5) * 2.0 */
    hi = (hi > 0LL) ? q28_mul(hi, Q28_ONE - y) : 0LL;

    for (u32 c = 0u; c < 3u; c++) {
        out_rgb[c] = q28_clamp01(o[c] + q28_mul((i64)sp->sh_rgb[c], sh) + q28_mul((i64)sp->hi_rgb[c], hi));
    }
}

/* Flat pure-.rodata tables (ZERO pointers / ZERO relocations / ZERO ADRP!) */
static const char BUILTIN_NAMES[MLUT_NBUILTINS_V4][20] = {
    "EL Zone S-Log3",
    "ARRI False Color",
    "Kodak 2383 D65",
    "ARRI Reveal 709",
    "Kodak Tri-X 400",
    "IRE Spectrum",
    "Astro Night Red",
    "Kodak 2383 D55",
    "Fujifilm 3513DI",
    "CineStill 800T",
    "Mono Clip Check",
};

/* Direct menu rows 2..8 -> builtin_id mapping */
static const u8 DIRECT_ROW_TO_BUILTIN[MLUT_ROW_DIRECT_BI_CNT] = {
    MLUT_BUILTIN_ELZONE,    /* Row 2 */
    MLUT_BUILTIN_ARRIFC,    /* Row 3 */
    MLUT_BUILTIN_KODAK2383, /* Row 4 */
    MLUT_BUILTIN_CLEAN709,  /* Row 5 */
    MLUT_BUILTIN_TRIXBW,    /* Row 6 */
    MLUT_BUILTIN_FUJI3513,  /* Row 7 */
    MLUT_BUILTIN_CS800T,    /* Row 8 */
};

/* Row 9 dynamic Print/DP Bank entries + menu labels (< 20 chars) */
static const u8 BANK_BUILTINS[MLUT_BANK_COUNT] = {
    MLUT_BUILTIN_KODAK2383_D55,
    MLUT_BUILTIN_MONO_CLIP,
};
static const char BANK_ROW_LABELS[MLUT_BANK_COUNT][20] = {
    "2383 D55 [Next]",
    "Mono Clip [Next]",
};

/* Map builtin_id (0..10) -> backwards-compatible xpan_stills_c2_v1 HUD active_mode (2..6) */
static u32 builtin_to_hud_mode(u32 builtin_idx) {
    if (builtin_idx == MLUT_BUILTIN_ELZONE)   return 2u; /* "ELZ" teal */
    if (builtin_idx == MLUT_BUILTIN_ARRIFC)   return 3u; /* "ARRI FC" */
    if (builtin_idx == MLUT_BUILTIN_CLEAN709) return 5u; /* "C709" */
    if (builtin_idx == MLUT_BUILTIN_TRIXBW || builtin_idx == MLUT_BUILTIN_MONO_CLIP) return 6u; /* "TRI-X" */
    return 4u; /* "2383" gold cinema print pill (2383 D65/D55, Fuji 3513DI, CineStill 800T) */
}

/* Ed Lachman EL Zone 15-stop thresholds & sRGB palette in exact Q28 */
static const i32 ELZ_THRESH_Q28[14] = {
   -1476395008, -1207959552,  -939524096,  -671088640,  -402653184,  -201326592,   -67108864,
      67108864,   201326592,   469762048,   671088640,   939524096,  1207959552,  1556925645,
};

static const i32 ELZ_RGB_Q28[15][3] = {
    {         0,         0,         0 }, /* <-5.5 : Black */
    {  21474836,  48318382, 204010947 }, /* -5    : Blue */
    {  75161928, 139586437, 257698038 }, /* -4    : Light Blue */
    {  26843546, 209379656, 236223201 }, /* -3    : Cyan */
    {  32212255, 182536110,  67108864 }, /* -2    : Green */
    { 155692564, 241591910, 120795955 }, /* -1    : Light Green */
    {  75161928,  75161928,  75161928 }, /* -0.5  : Dark Gray */
    { 134217728, 134217728, 134217728 }, /*  0    : 18% Middle Gray */
    { 198642237, 198642237, 198642237 }, /* +0.5  : Light Gray */
    { 257698038, 144955146, 193273528 }, /* +1    : Skin Pink */
    { 268435456, 257698038, 150323855 }, /* +2    : Light Yellow */
    { 263066747, 225485783,  26843546 }, /* +3    : Yellow */
    { 263066747, 128849019,  16106127 }, /* +4    : Orange */
    { 246960620,  32212255,  32212255 }, /* +5    : Red */
    { 268435456, 268435456, 268435456 }, /* >=+5.8: White Clip */
};

/* Wave 23B Tier A IRE Spectrum 13-band thresholds & RGB8 table (100% matches scope_osd v4.1) */
static const i32 IRESPEC_THRESH_Q28[12] = {
     10737418,  26843546,  53687091,  77846282, 102005473, 118111601,
    136902083, 153008210, 182536110, 209379656, 233538847, 252329329,
};
static const u8 IRESPEC_RGB8[13][3] = {
    { 0x7Cu, 0x00u, 0xB8u }, { 0x00u, 0x44u, 0xEEu }, { 0x00u, 0xBCu, 0xE6u },
    { 0x34u, 0x3Au, 0x46u }, { 0x54u, 0x5Cu, 0x6Au }, { 0x22u, 0xD4u, 0x55u },
    { 0x78u, 0x80u, 0x8Eu }, { 0xFFu, 0x6Eu, 0xB4u }, { 0x9Eu, 0xA6u, 0xB2u },
    { 0xC6u, 0xCCu, 0xD6u }, { 0xFFu, 0xE0u, 0x20u }, { 0xFFu, 0x88u, 0x11u },
    { 0xF4u, 0x18u, 0x18u },
};

static inline i64 u8_to_q28(u8 c) {
    return (((i64)c << Q28_SHIFT) + 127LL) / 255LL;
}

/* Pure Fixed-Point Q28 Procedural RGB Evaluator for ALL 11 Built-in 20^3 IPSX LUTs! */
static void eval_builtin_rgb_q28(u32 lut_id, i64 r, i64 g, i64 b, i64 out_rgb[3]) {
    if (lut_id == MLUT_BUILTIN_ASTRORED) {
        /* Wave 23B Tier A: 650 nm Scotopic Night Vision (+1.5 EV shadow lift, strictly G==0 && B==0 at ALL 8000 nodes!) */
        i64 y = q28_clamp01(q28_mul(57069378LL, r) + q28_mul(191985038LL, g) + q28_mul(19381040LL, b));
        i64 y8 = y * 255LL;
        i64 r8;
        if      (y8 <  16LL * Q28_ONE) r8 =  12LL * Q28_ONE + y8 * 3LL;
        else if (y8 <  64LL * Q28_ONE) r8 =  60LL * Q28_ONE + ((y8 -  16LL * Q28_ONE) * 7LL) / 4LL;
        else if (y8 < 160LL * Q28_ONE) r8 = 144LL * Q28_ONE + ((y8 -  64LL * Q28_ONE) * 2LL) / 3LL;
        else                           r8 = 208LL * Q28_ONE + ((y8 - 160LL * Q28_ONE) * 32LL) / 95LL;
        if (r8 > 240LL * Q28_ONE) r8 = 240LL * Q28_ONE;
        out_rgb[0] = (r8 + 127LL) / 255LL;
        out_rgb[1] = 0LL;
        out_rgb[2] = 0LL;
        return;
    }

    if (lut_id == MLUT_BUILTIN_IRESPEC) {
        /* Wave 23B Tier A: Full-Field 11-Band Stepped IRE Spectrum matching scope_osd v4.1 */
        i64 y = q28_clamp01(q28_mul(57069378LL, r) + q28_mul(191985038LL, g) + q28_mul(19381040LL, b));
        u32 band = 12u;
        for (u32 k = 0u; k < 12u; k++) {
            /* Match original <= on 0.440 (k=5) and 0.570 (k=7), < on all others */
            int hit = (k == 5u || k == 7u) ? (y <= (i64)IRESPEC_THRESH_Q28[k]) : (y < (i64)IRESPEC_THRESH_Q28[k]);
            if (hit) { band = k; break; }
        }
        out_rgb[0] = u8_to_q28(IRESPEC_RGB8[band][0]);
        out_rgb[1] = u8_to_q28(IRESPEC_RGB8[band][1]);
        out_rgb[2] = u8_to_q28(IRESPEC_RGB8[band][2]);
        return;
    }

    if (lut_id == MLUT_BUILTIN_ARRIFC) {
        /* Wave 23B Tier A: ARRI IRE False Color calibrated for S-Log3 IPSX */
        i64 y = q28_mul(57069378LL, r) + q28_mul(191985038LL, g) + q28_mul(19381040LL, b);
        if (y < 26843546LL) { /* < 0.100 */
            out_rgb[0] = u8_to_q28(91u);  out_rgb[1] = 0LL;             out_rgb[2] = u8_to_q28(128u);
        } else if (y < 53687091LL) { /* < 0.200 */
            out_rgb[0] = 0LL;             out_rgb[1] = u8_to_q28(40u);  out_rgb[2] = u8_to_q28(200u);
        } else if (y < 80530637LL) { /* < 0.300 */
            out_rgb[0] = 0LL;             out_rgb[1] = u8_to_q28(168u); out_rgb[2] = u8_to_q28(232u);
        } else if (y >= 102005473LL && y <= 118111601LL) { /* 0.380..0.440: 18% Gray Green */
            out_rgb[0] = u8_to_q28(34u);  out_rgb[1] = u8_to_q28(197u); out_rgb[2] = u8_to_q28(94u);
        } else if (y >= 131533373LL && y <= 147639501LL) { /* 0.490..0.550: +1 Stop Skin Pink */
            out_rgb[0] = u8_to_q28(244u); out_rgb[1] = u8_to_q28(114u); out_rgb[2] = u8_to_q28(182u);
        } else if (y >= 228170138LL) { /* >= 0.850: Red Clip */
            out_rgb[0] = u8_to_q28(239u); out_rgb[1] = u8_to_q28(32u);  out_rgb[2] = u8_to_q28(32u);
        } else if (y >= 209379656LL) { /* >= 0.780: Yellow Near-Clip */
            out_rgb[0] = u8_to_q28(250u); out_rgb[1] = u8_to_q28(204u); out_rgb[2] = u8_to_q28(21u);
        } else {
            i64 gv = q28_clamp01(y);
            out_rgb[0] = gv; out_rgb[1] = gv; out_rgb[2] = gv;
        }
        return;
    }

    i64 rl = slog3_to_lin_q28(r);
    i64 gl = slog3_to_lin_q28(g);
    i64 bl = slog3_to_lin_q28(b);

    if (lut_id == MLUT_BUILTIN_ELZONE) {
        /* Ed Lachman 15-stop EL Zone in linear S-Gamut3.Cine (0 byte diff vs v3 double ref!) */
        i64 y = q28_mul(57733971LL, rl) + q28_mul(237583768LL, gl) + q28_mul(-26882283LL, bl);
        i64 y_fb = q28_mul(19381040LL, bl);
        if (y < y_fb) y = y_fb;
        if (y <= 268LL) { /* <= 1e-6 */
            out_rgb[0] = 0LL; out_rgb[1] = 0LL; out_rgb[2] = 0LL;
            return;
        }
        i64 stops = q28_log2(q28_mul(y, Q28_INV18));
        u32 zone = 14u;
        for (u32 z = 0u; z < 14u; z++) {
            if (stops < (i64)ELZ_THRESH_Q28[z]) { zone = z; break; }
        }
        out_rgb[0] = (i64)ELZ_RGB_Q28[zone][0];
        out_rgb[1] = (i64)ELZ_RGB_Q28[zone][1];
        out_rgb[2] = (i64)ELZ_RGB_Q28[zone][2];
        return;
    }

    i64 r7 = 0LL, g7 = 0LL, b7 = 0LL;
    sg3c_to_709_soft_q28(rl, gl, bl, &r7, &g7, &b7);

    if (lut_id == MLUT_BUILTIN_KODAK2383) {
        eval_subtractive_print_q28(r7, g7, b7, &PRINT_SPECS[0], out_rgb);
        return;
    }
    if (lut_id == MLUT_BUILTIN_KODAK2383_D55) {
        eval_subtractive_print_q28(r7, g7, b7, &PRINT_SPECS[1], out_rgb);
        return;
    }
    if (lut_id == MLUT_BUILTIN_FUJI3513) {
        eval_subtractive_print_q28(r7, g7, b7, &PRINT_SPECS[2], out_rgb);
        return;
    }
    if (lut_id == MLUT_BUILTIN_CS800T) {
        eval_subtractive_print_q28(r7, g7, b7, &PRINT_SPECS[3], out_rgb);
        return;
    }

    if (lut_id == MLUT_BUILTIN_CLEAN709) {
        /* ARRI Reveal-Style Neutral Cine 709: ultra-low MacBeth ΔE2000 + smooth perceptual shoulder */
        i64 y = q28_mul(57079847LL, r7) + q28_mul(191976717LL, g7) + q28_mul(19378892LL, b7);
        if (y <= 27LL) { /* <= 1e-7 */
            out_rgb[0] = 0LL; out_rgb[1] = 0LL; out_rgb[2] = 0LL;
            return;
        }
        /* y_tm = y / (1 + y^1.60)^(1/1.60): exact 1:1 midtones, smooth C-infinity highlight shoulder */
        i64 yp   = q28_pow(y, 429496730LL);        /* y^1.60 */
        i64 den  = q28_pow(Q28_ONE + yp, 167772160LL); /* (1 + y^1.60)^0.625 */
        i64 y_tm = q28_div(y, den);
        i64 sc   = q28_div(y_tm, y);
        /* Perceptual highlight desaturation + exact luminance-preserving gamut pull-in (prevents
         * trilinear 20^3 HW LUT off-diagonal clipping dips & highlight hue skews!) */
        i64 ds = q28_clamp01(q28_mul(y_tm - 166429983LL, 706409095LL)); /* (y_tm - 0.62) / 0.38 */
        ds = q28_mul(q28_mul(ds, ds), 147639501LL); /* ds^2 * 0.55 */
        i64 rs = q28_mul(r7, sc);
        i64 gs = q28_mul(g7, sc);
        i64 bs = q28_mul(b7, sc);
        i64 m_out = rs;
        if (gs > m_out) m_out = gs;
        if (bs > m_out) m_out = bs;
        if (m_out > Q28_ONE && m_out > y_tm + 1024LL) {
            i64 req = q28_clamp01(q28_div(m_out - Q28_ONE, m_out - y_tm));
            if (req > ds) ds = req;
        }
        i64 om = Q28_ONE - ds;
        out_rgb[0] = bt709_oetf_q28(q28_mul(rs, om) + q28_mul(y_tm, ds));
        out_rgb[1] = bt709_oetf_q28(q28_mul(gs, om) + q28_mul(y_tm, ds));
        out_rgb[2] = bt709_oetf_q28(q28_mul(bs, om) + q28_mul(y_tm, ds));
        return;
    }

    if (lut_id == MLUT_BUILTIN_MONO_CLIP) {
        /* Monochrome Exposure + Clip Check: >94% IRE crimson clip (#E81428), <3% IRE cobalt crush (#1448F0) */
        i64 y = q28_mul(57079847LL, r7) + q28_mul(191976717LL, g7) + q28_mul(19378892LL, b7);
        i64 y_mono = 0LL;
        if (y > 27LL) {
            /* Calibrated Rec.709 monochrome exposure shoulder: y_tm = y / (1 + y^1.25)^0.80 */
            i64 yp  = q28_pow(y, 335544320LL);             /* y^1.25 */
            i64 den = q28_pow(Q28_ONE + yp, 214748365LL);  /* (1 + y^1.25)^0.80 */
            y_mono  = bt709_oetf_q28(q28_div(y, den));
        }
        if (y_mono < 8053064LL) { /* < 3% IRE: Cobalt Crush */
            out_rgb[0] = u8_to_q28(0x14u);
            out_rgb[1] = u8_to_q28(0x48u);
            out_rgb[2] = u8_to_q28(0xF0u);
        } else if (y_mono > 252329329LL) { /* > 94% IRE: Crimson Clip */
            out_rgb[0] = u8_to_q28(0xE8u);
            out_rgb[1] = u8_to_q28(0x14u);
            out_rgb[2] = u8_to_q28(0x28u);
        } else {
            out_rgb[0] = y_mono;
            out_rgb[1] = y_mono;
            out_rgb[2] = y_mono;
        }
        return;
    }

    /* MLUT_BUILTIN_TRIXBW (4): Kodak Tri-X 400 Panchromatic Silver-Gelatin Darkroom Print */
    i64 y = q28_mul(102005473LL, r7) + q28_mul(134217728LL, g7) + q28_mul(32212255LL, b7); /* 0.38R + 0.50G + 0.12B */
    if (y <= 27LL) {
        out_rgb[0] = 0LL; out_rgb[1] = 0LL; out_rgb[2] = 0LL;
        return;
    }
    i64 yp = q28_pow(y, 397284475LL); /* y^1.48 Grade 3 contrast */
    i64 v  = q28_div(yp, yp + 64424509LL); /* yp / (yp + 0.24) */
    i64 bw = q28_clamp01(q28_mul(q28_pow(v, 134217728LL), 272461988LL) - 3221225LL); /* v^0.50 * 1.015 - 0.012 */
    out_rgb[0] = bw; out_rgb[1] = bw; out_rgb[2] = bw;
}

/* Synthesize 48,128 B Sony IPSX hardware binary directly on the 20x20x20 S-Log3 lattice (0 float!) */
#ifndef HOST_TEST
static
#endif
int mlut_synth_builtin_ipsx(u32 builtin_idx, u8 *out_bin) {
    if (builtin_idx >= MLUT_NBUILTINS_V4 || !out_bin) return 0;

    for (u32 r = 0u; r < 20u; r++) {
        i64 xr = (i64)IPSX_KNOTS_Q28[r];
        u32 r_par = (r & 1u) << 2u;
        u32 r_sub = (r >> 1u) * 100u;
        for (u32 g = 0u; g < 20u; g++) {
            i64 xg = (i64)IPSX_KNOTS_Q28[g];
            u32 rg_par = r_par | ((g & 1u) << 1u);
            u32 rg_sub = r_sub + (g >> 1u) * 10u;
            for (u32 b = 0u; b < 20u; b++) {
                i64 rgb[3];
                eval_builtin_rgb_q28(builtin_idx, xr, xg, (i64)IPSX_KNOTS_Q28[b], rgb);
                u32 bank = rg_par | (b & 1u);
                u32 elem = rg_sub + (b >> 1u);
                u32 base_off = bank * 2000u + elem * 2u;
                for (u32 ch = 0u; ch < 3u; ch++) {
                    i64 val = q28_clamp01(rgb[ch]);
                    /* Quantize to exact Sony IPSX Q13 [0..8192]: round((val + 5e-7) * 8192) */
                    i64 q = (((val + 134LL) * 8192LL) + Q28_HALF) >> Q28_SHIFT;
                    if (q < 0LL) q = 0LL;
                    else if (q > 8192LL) q = 8192LL;
                    put_le16(out_bin + ch * 16000u + base_off, (u16)q);
                }
            }
        }
    }

    for (u32 i = 0u; i < 31u; i++) {
        put_le32(out_bin + MLUT_IPSX_SRAM_SIZE + 4u * i, IPSX_REG_WORDS_C[i]);
    }
    put_le32(out_bin + MLUT_IPSX_SRAM_SIZE + MLUT_IPSX_REG_SIZE, 0u);
    return 1;
}

/* Pure-Integer Q30 6-Tetrahedron Interpolation (0 float / 0 FP registers!) */
static i64 ipsx_tetra_q30(
    i64 fx, i64 fy, i64 fz,
    i64 c000, i64 c001, i64 c010, i64 c011,
    i64 c100, i64 c101, i64 c110, i64 c111)
{
    __int128 t;
    if (fx >= fy && fy >= fz) {
        t = (__int128)(Q30_ONE - fx) * c000 + (__int128)(fx - fy) * c100
          + (__int128)(fy - fz) * c110 + (__int128)fz * c111;
    } else if (fx >= fz && fy < fz) {
        t = (__int128)(Q30_ONE - fx) * c000 + (__int128)(fx - fz) * c100
          + (__int128)(fz - fy) * c101 + (__int128)fy * c111;
    } else if (fx < fy && fx > fz) {
        t = (__int128)(Q30_ONE - fy) * c000 + (__int128)(fy - fx) * c010
          + (__int128)(fx - fz) * c110 + (__int128)fz * c111;
    } else if (fy > fz && fx <= fz) {
        t = (__int128)(Q30_ONE - fy) * c000 + (__int128)(fy - fz) * c010
          + (__int128)(fz - fx) * c011 + (__int128)fx * c111;
    } else if (fx < fz && fx >= fy) {
        t = (__int128)(Q30_ONE - fz) * c000 + (__int128)(fz - fx) * c001
          + (__int128)(fx - fy) * c101 + (__int128)fy * c111;
    } else {
        t = (__int128)(Q30_ONE - fz) * c000 + (__int128)(fz - fy) * c001
          + (__int128)(fy - fx) * c011 + (__int128)fx * c111;
    }
    if (t >= 0) return (i64)((t + (__int128)Q30_HALF) >> Q30_SHIFT);
    return -(i64)(((-t) + (__int128)Q30_HALF) >> Q30_SHIFT);
}

/* Compile B-fastest Q30 i32 table [r*N*N + g*N + b][3] (N in {17, 33}) -> 48,128 B IPSX binary (0 float!) */
#ifndef HOST_TEST
static
#endif
int mlut_compile_table_to_ipsx_c(u32 n, const i32 *b_fastest_q30, u8 *out_bin) {
    if (n != 17u && n != 33u) return 0;

    u32 n2 = n * n;
    const u8  *gi0 = (n == 17u) ? CUBE17_I0   : CUBE33_I0;
    const u8  *gi1 = (n == 17u) ? CUBE17_I1   : CUBE33_I1;
    const i32 *gf  = (n == 17u) ? CUBE17_FQ30 : CUBE33_FQ30;

    for (u32 r = 0u; r < 20u; r++) {
        u32 r0 = gi0[r], r1 = gi1[r];
        i64 fx = (i64)gf[r];
        u32 r0_off = r0 * n2, r1_off = r1 * n2;
        u32 r_par = (r & 1u) << 2u;
        u32 r_sub = (r >> 1u) * 100u;

        for (u32 g = 0u; g < 20u; g++) {
            u32 g0 = gi0[g], g1 = gi1[g];
            i64 fy = (i64)gf[g];
            u32 rg00 = r0_off + g0 * n;
            u32 rg01 = r0_off + g1 * n;
            u32 rg10 = r1_off + g0 * n;
            u32 rg11 = r1_off + g1 * n;
            u32 rg_par = r_par | ((g & 1u) << 1u);
            u32 rg_sub = r_sub + (g >> 1u) * 10u;

            for (u32 b = 0u; b < 20u; b++) {
                u32 b0 = gi0[b], b1 = gi1[b];
                i64 fz = (i64)gf[b];
                u32 p000 = (rg00 + b0) * 3u;
                u32 p001 = (rg00 + b1) * 3u;
                u32 p010 = (rg01 + b0) * 3u;
                u32 p011 = (rg01 + b1) * 3u;
                u32 p100 = (rg10 + b0) * 3u;
                u32 p101 = (rg10 + b1) * 3u;
                u32 p110 = (rg11 + b0) * 3u;
                u32 p111 = (rg11 + b1) * 3u;

                u32 bank = rg_par | (b & 1u);
                u32 elem = rg_sub + (b >> 1u);
                u32 base_off = bank * 2000u + elem * 2u;

                for (u32 ch = 0u; ch < 3u; ch++) {
                    i64 v = ipsx_tetra_q30(
                        fx, fy, fz,
                        (i64)b_fastest_q30[p000 + ch], (i64)b_fastest_q30[p001 + ch],
                        (i64)b_fastest_q30[p010 + ch], (i64)b_fastest_q30[p011 + ch],
                        (i64)b_fastest_q30[p100 + ch], (i64)b_fastest_q30[p101 + ch],
                        (i64)b_fastest_q30[p110 + ch], (i64)b_fastest_q30[p111 + ch]);
                    if (v < 0LL) v = 0LL;
                    else if (v > Q30_ONE) v = Q30_ONE;
                    /* round((v + 5e-7) * 8192): 5e-7 * 2^30 = 537 */
                    i64 q = (((v + 537LL) * 8192LL) + Q30_HALF) >> Q30_SHIFT;
                    if (q < 0LL) q = 0LL;
                    else if (q > 8192LL) q = 8192LL;
                    put_le16(out_bin + ch * 16000u + base_off, (u16)q);
                }
            }
        }
    }

    for (u32 i = 0u; i < 31u; i++) {
        put_le32(out_bin + MLUT_IPSX_SRAM_SIZE + 4u * i, IPSX_REG_WORDS_C[i]);
    }
    put_le32(out_bin + MLUT_IPSX_SRAM_SIZE + MLUT_IPSX_REG_SIZE, 0u);
    return 1;
}

/* Pure-integer decimal parser for .cube entries -> Q30 signed 32-bit fixed-point (0 float!) */
static int parse_q30_num(const char **pp, i32 *out) {
    const char *s = *pp;
    while (*s == ' ' || *s == '\t') s++;
    int neg = 0;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') { s++; }

    u64 int_part = 0ULL;
    u64 frac_num = 0ULL;
    u64 frac_den = 1ULL;
    int any = 0;
    while (*s >= '0' && *s <= '9') {
        if (int_part < 1000000ULL) int_part = int_part * 10ULL + (u64)(*s - '0');
        any = 1;
        s++;
    }
    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9') {
            if (frac_den < 1000000000ULL) {
                frac_num = frac_num * 10ULL + (u64)(*s - '0');
                frac_den *= 10ULL;
            }
            any = 1;
            s++;
        }
    }
    if (!any) return 0;

    int exp10 = 0;
    if (*s == 'e' || *s == 'E') {
        s++;
        int eneg = 0;
        if (*s == '-') { eneg = 1; s++; }
        else if (*s == '+') { s++; }
        while (*s >= '0' && *s <= '9') {
            if (exp10 < 100) exp10 = exp10 * 10 + (*s - '0');
            s++;
        }
        if (eneg) exp10 = -exp10;
    }

    /* Compute value scaled to Q30: (int_part * frac_den + frac_num) * 2^30 / frac_den * 10^exp10 */
    u64 scaled_num = int_part * frac_den + frac_num;
    while (exp10 > 0) {
        if (scaled_num < 100000000000000000ULL) scaled_num *= 10ULL;
        exp10--;
    }
    while (exp10 < 0) {
        if (frac_den < 100000000000000000ULL) frac_den *= 10ULL;
        else scaled_num /= 10ULL;
        exp10++;
    }

    /* Reduce numerator/denominator so (scaled_num << 30) fits safely in u64 */
    while (scaled_num >= (1ULL << 33u) && frac_den >= 2ULL) {
        scaled_num = (scaled_num + 1ULL) >> 1u;
        frac_den >>= 1u;
    }
    u64 q30 = (frac_den > 0ULL) ? (((scaled_num << 30u) + (frac_den >> 1u)) / frac_den) : 0ULL;
    if (q30 > 0x7FFFFFFFULL) q30 = 0x7FFFFFFFULL;
    *out = neg ? -(i32)q30 : (i32)q30;
    *pp = s;
    return 1;
}

static int str_starts(const char *s, const char *pfx) {
    while (*pfx) {
        if (*s++ != *pfx++) return 0;
    }
    return 1;
}

/* Parse in-memory .cube buffer -> B-fastest Q30 table -> 48,128 B IPSX binary (0 float!) */
#ifndef HOST_TEST
static
#endif
int mlut_parse_and_compile_cube_buf(const u8 *buf, u32 len, i32 *tmp_tbl, u8 *out_bin, char *title_out, u32 title_cap) {
    u32 n = 0u;
    u32 got = 0u;
    u32 expected = 0u;
    u32 n2 = 0u;
    u32 pos = 0u;
    char line[160];

    if (title_out && title_cap) title_out[0] = '\0';

    while (pos < len) {
        u32 llen = 0u;
        while (pos < len && buf[pos] != '\n' && buf[pos] != '\r') {
            if (llen + 1u < sizeof(line)) line[llen++] = (char)buf[pos];
            pos++;
        }
        while (pos < len && (buf[pos] == '\n' || buf[pos] == '\r')) pos++;
        line[llen] = '\0';

        const char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0' || *p == '#') continue;

        if (str_starts(p, "TITLE")) {
            p += 5;
            while (*p == ' ' || *p == '\t') p++;
            if (*p == '"') p++;
            u32 k = 0u;
            while (title_out && k + 1u < title_cap && p[k] != '\0' && p[k] != '"') {
                title_out[k] = p[k];
                k++;
            }
            if (title_out && title_cap) title_out[k] = '\0';
            continue;
        }
        if (str_starts(p, "LUT_3D_SIZE")) {
            p += 11;
            while (*p == ' ' || *p == '\t') p++;
            u32 v = 0u;
            while (*p >= '0' && *p <= '9') { v = v * 10u + (u32)(*p - '0'); p++; }
            if (v != 17u && v != 33u) return 0;
            n = v;
            n2 = n * n;
            expected = n2 * n;
            continue;
        }
        if (str_starts(p, "DOMAIN_") || str_starts(p, "LUT_")) continue;

        if (n == 0u || got >= expected) continue;
        i32 rq = 0, gq = 0, bq = 0;
        if (parse_q30_num(&p, &rq) && parse_q30_num(&p, &gq) && parse_q30_num(&p, &bq)) {
            u32 r = got % n;
            u32 rem = got / n;
            u32 g = rem % n;
            u32 b = rem / n;
            u32 dst = (r * n2 + g * n + b) * 3u;
            tmp_tbl[dst + 0u] = rq;
            tmp_tbl[dst + 1u] = gq;
            tmp_tbl[dst + 2u] = bq;
            got++;
        }
    }

    if ((n != 17u && n != 33u) || got != expected) return 0;
    return mlut_compile_table_to_ipsx_c(n, tmp_tbl, out_bin);
}

/* =========================================================================
 * Live Hardware MLUT Activation (DMM Pool 0x62a + PID 0x4155 + SetVfxMlutParam)
 * ========================================================================= */

static u32 mlut_pick_free_hw_idx(volatile struct mlut_data *d) {
    struct mlut_ram_pool *pool = get_pool_existing(d);
    u32 hw_idx = MLUT_MAX_SLOTS - 1u;
    if (pool) {
        u32 vm = pool->valid_mask;
        for (i32 s = (i32)MLUT_MAX_SLOTS - 1; s >= 0; s--) {
            if (((vm >> (u32)s) & 1u) == 0u) {
                hw_idx = (u32)s;
                break;
            }
        }
    }
    return hw_idx;
}

/* Synchronize CP IPSX Base Picture Setting (PID 0x4157), CP Display LUT (PID 0x4154),
 * and MPR Video Display LUT (0x200d/0x0163) — 100% volatile IPCs, 0 NVRAM, 0 abort! */
__attribute__((noinline))
static u32 mlut_sync_hw_disp_and_base(
    volatile struct mlut_data *d,
    u32 select_lut,
    u32 is_user_lut,
    u32 apply_lut_val)
{
    u32 log_shoot = read_log_shoot_val();
    if (log_shoot > 3u) log_shoot = 0u; /* HARD CLAMP: 0x352c5dc aborts if w2 > 3! */
    u32 gamut     = read_gamut_val();
    u32 input_sig = (gamut == 0u) ? 1u : 0u; /* match live S-Gamut3.Cine (1) vs S-Gamut3 (0) */
    u32 pp        = read_pp_val();
    u32 gen_mode  = read_gen_shoot_mode();
    u32 sm        = read_sysmode();
    u32 sub_mode  = read_sub_mode();
    u32 disp_x2c  = read_disp_x2c();
    u32 cine_mode = read_cine_mode();
    u32 cine_look = read_cine_look();
    u32 apply_norm = (apply_lut_val == MLUT_DISP_LUT_ON) ? MLUT_DISP_LUT_ON : MLUT_DISP_LUT_OFF;

    struct appfw_set_base_pic_in bp;
    zero_bytes(&bp, sizeof(bp));
    bp.select_lut        = select_lut;
    bp.is_exist_user_lut = is_user_lut ? 1u : 0u;
    bp.seq_id            = call_seq_next_id();
    bp.picture_profile   = pp;
    bp.log_shooting      = log_shoot;
    bp.input_signal      = input_sig;
    bp.gamut             = gamut;
    bp.gen_shoot_mode    = gen_mode;
    bp.cine_mode         = cine_mode;
    bp.cine_look         = cine_look;
    u32 err_bp = call_ipc_set_base_pic(&bp);

    struct appfw_video_set_disp_lut_in vd;
    vd.apply_lut      = apply_norm;
    vd.gen_shoot_mode = gen_mode;
    vd.sysmode        = sm;
    vd.sub_mode       = sub_mode;
    u32 err_vd = call_mpr_video_set_disp_lut(&vd);

    struct appfw_set_apply_lut_in al;
    al.seq_id          = call_seq_next_id();
    al.picture_profile = pp;
    al.apply_lut       = apply_norm;
    al.disp_x2c        = disp_x2c;
    al.gen_shoot_mode  = gen_mode;
    al.cine_mode       = cine_mode;
    al.cine_look       = cine_look;
    u32 err_al = call_ipc_set_apply_lut(&al);

    if (err_bp != 0u) d->ipc_err = err_bp;
    else if (err_al != 0u) d->ipc_err = err_al;
    else if (err_vd != 0u) d->ipc_err = err_vd;
    return (err_bp == 0u && err_al == 0u && err_vd == 0u) ? 1u : 0u;
}

static u32 mlut_push_ipsx_to_hw(
    volatile struct mlut_data *d,
    u32 hw_user_idx,
    u8 *ipsx_bin,
    const char *lut_name,
    u32 ensure_disp_on)
{
    u32 dmm_handle = 0u;
    if (!ensure_dmm_ready(&dmm_handle)) {
        d->err = MLUT_ERR_DMM_ALLOC;
        d->fail_cnt++;
        mlut_post_toast(d, MLUT_ACCENT_WARN, MLUT_TOAST_WARN_MS, "MLUT * DMM ALLOC FAILED");
        return 0u;
    }

    struct appfw_lut_buf lbuf;
    lbuf.size = MLUT_IPSX_BIN_SIZE;
    lbuf.pad  = 0u;
    lbuf.ptr  = ipsx_bin;
    if (!call_lut_copy_to_dmm(&lbuf)) {
        d->err = MLUT_ERR_DMM_COPY;
        d->fail_cnt++;
        mlut_post_toast(d, MLUT_ACCENT_WARN, MLUT_TOAST_WARN_MS, "MLUT * DMM COPY FAILED");
        return 0u;
    }

    u32 sel_val = 3u + hw_user_idx;
    u32 gamut   = read_gamut_val();
    set_user_lut_exist_volatile(hw_user_idx, 1u, (gamut == 0u) ? 1u : 0u);
    set_ram_prop_volatile(MLUT_PROP_SEL_LUT_ID, sel_val);
    if (ensure_disp_on) {
        set_ram_prop_volatile(MLUT_PROP_DISP_LUT_ID, MLUT_DISP_LUT_ON);
    }
    u32 eff_apply = ensure_disp_on ? MLUT_DISP_LUT_ON : read_ram_prop_volatile(MLUT_PROP_DISP_LUT_ID);

    struct appfw_set_user_lut_in ipc_in;
    zero_bytes(&ipc_in, sizeof(ipc_in));
    ipc_in.user_idx    = hw_user_idx;
    ipc_in.pool_id     = MLUT_DMM_POOL_ID;
    ipc_in.dmm_handle  = dmm_handle;
    ipc_in.l3d_off     = 0u;
    ipc_in.l3d_size    = MLUT_IPSX_SRAM_SIZE;
    ipc_in.reg_off     = MLUT_IPSX_REG_OFF;
    ipc_in.reg_size    = MLUT_IPSX_REG_SIZE;
    ipc_in.is_ipsx_bin = 1u;
    copy_str_lim(ipc_in.name, sizeof(ipc_in.name), lut_name);

    u32 ipc_err = call_ipc_set_user_lut(&ipc_in);
    d->ipc_err = ipc_err;
    d->ipc_seq_ctr++;

    struct appfw_set_vfx_mlut_in vfx_in;
    vfx_in.select_lut = sel_val;
    vfx_in.dmm_handle = dmm_handle;
    vfx_in.l3d_off    = 0u;
    vfx_in.zero_pad   = 0u;
    vfx_in.l3d_size   = MLUT_IPSX_SRAM_SIZE;
    vfx_in.reg_off    = MLUT_IPSX_REG_OFF;
    vfx_in.reg_size   = MLUT_IPSX_REG_SIZE;
    (void)call_mpr_set_vfx_mlut(&vfx_in);

    if (ipc_err != 0u) {
        d->err = MLUT_ERR_IPC;
        d->fail_cnt++;
        mlut_post_toast(d, MLUT_ACCENT_WARN, MLUT_TOAST_WARN_MS, "MLUT * IPC 0x4155 ERR");
        return 0u;
    }

    if (!mlut_sync_hw_disp_and_base(d, sel_val, 1u, eff_apply)) {
        d->err = MLUT_ERR_IPC;
        d->fail_cnt++;
        mlut_post_toast(d, MLUT_ACCENT_WARN, MLUT_TOAST_WARN_MS, "MLUT * DISP LUT IPC ERR");
        return 0u;
    }
    return 1u;
}

/* Activate ANY of the 11 Zero-USB Built-in Procedural 60fps Hardware 3D MLUTs! */
__attribute__((noinline))
static u32 mlut_activate_builtin(u32 builtin_idx, u32 menu_row, u32 ensure_disp_on) {
    volatile struct mlut_data *d = DATA();
    if (builtin_idx >= MLUT_NBUILTINS_V4 || menu_row >= MLUT_NROWS) {
        d->err = MLUT_ERR_BADARG;
        d->fail_cnt++;
        return 0u;
    }

    u8 *buf = get_or_alloc_builtin_buf(d);
    if (!buf) {
        d->err = MLUT_ERR_POOL_ALLOC;
        d->fail_cnt++;
        mlut_post_toast(d, MLUT_ACCENT_WARN, MLUT_TOAST_WARN_MS, "MLUT * RAM ALLOC FAILED");
        return 0u;
    }

    u32 want_id = builtin_idx + 1u;
    if (d->builtin_cached_id != want_id) {
        if (!mlut_synth_builtin_ipsx(builtin_idx, buf)) {
            d->err = MLUT_ERR_BADARG;
            d->fail_cnt++;
            return 0u;
        }
        DMB_ISH();
        d->builtin_cached_id = want_id;
        d->builtin_synth_cnt++;
    }

    struct mlut_ram_pool *pool = get_pool_existing(d);
    u32 hw_idx = mlut_pick_free_hw_idx(d);

    /* Publish active built-in binding BEFORE IPC so RX cave hooks serve builtin_ptr immediately */
    d->builtin_hw_idx = hw_idx;
    DMB_ISH();
    __atomic_store_n(&d->builtin_active_id, want_id, __ATOMIC_RELEASE);

    const char *name = BUILTIN_NAMES[builtin_idx];
    if (!mlut_push_ipsx_to_hw(d, hw_idx, buf, name, ensure_disp_on)) {
        __atomic_store_n(&d->builtin_active_id, 0u, __ATOMIC_RELEASE);
        return 0u;
    }

    if (pool) pool->active_slot = MLUT_SLOT_NONE;
    __atomic_store_n(&d->active_row, menu_row, __ATOMIC_RELEASE);
    __atomic_store_n(&d->active_mode, builtin_to_hud_mode(builtin_idx), __ATOMIC_RELEASE);
    d->last = menu_row;
    d->err  = MLUT_ERR_OK;
    d->ok_cnt++;

    char msg[36];
    u32 p = append_str(msg, 0u, sizeof(msg), "MLUT * ");
    (void)append_str(msg, p, sizeof(msg), name);
    u32 accent = (builtin_idx == MLUT_BUILTIN_ELZONE ||
                  builtin_idx == MLUT_BUILTIN_ARRIFC ||
                  builtin_idx == MLUT_BUILTIN_FUJI3513 ||
                  builtin_idx == MLUT_BUILTIN_MONO_CLIP)
                     ? MLUT_ACCENT_TEAL
                     : ((builtin_idx == MLUT_BUILTIN_CLEAN709 || builtin_idx == MLUT_BUILTIN_CS800T)
                            ? MLUT_ACCENT_CYAN
                            : MLUT_ACCENT_GOLD);
    mlut_post_toast(d, accent, MLUT_TOAST_NORM_MS, msg);
    return 1u;
}

/* Exported via H.e_activate_slot so mlut_usb_uploader.so --go can trigger live activation! */
__attribute__((noinline))
u32 mlut_activate_slot(u32 slot_idx, u32 ensure_disp_on) {
    volatile struct mlut_data *d = DATA();
    struct mlut_ram_pool *pool = get_pool_existing(d);
    if (!pool || slot_idx >= MLUT_MAX_SLOTS || ((pool->valid_mask >> slot_idx) & 1u) == 0u) {
        d->err = MLUT_ERR_EMPTY_SLOT;
        d->fail_cnt++;
        char msg[36];
        u32 p = append_str(msg, 0u, sizeof(msg), "MLUT * RAM #");
        p = append_u32(msg, p, sizeof(msg), slot_idx + 1u);
        (void)append_str(msg, p, sizeof(msg), " EMPTY");
        mlut_post_toast(d, MLUT_ACCENT_WARN, MLUT_TOAST_WARN_MS, msg);
        return 0u;
    }

    __atomic_store_n(&d->builtin_active_id, 0u, __ATOMIC_RELEASE);

    char name[64];
    if (pool->names[slot_idx][0] != '\0') {
        copy_str_lim(name, sizeof(name), pool->names[slot_idx]);
    } else {
        u32 p = append_str(name, 0u, sizeof(name), "RAM_LUT_");
        (void)append_u32(name, p, sizeof(name), slot_idx + 1u);
    }

    if (!mlut_push_ipsx_to_hw(d, slot_idx, pool->slots[slot_idx], name, ensure_disp_on)) {
        return 0u;
    }

    pool->active_slot = slot_idx;
    u32 row = MLUT_ROW_RAM_BASE + slot_idx;
    __atomic_store_n(&d->active_row, row, __ATOMIC_RELEASE);
    /* Publish xpan_stills_c2_v1 HUD-compatible RAM slot code (7..22 -> "LUT1".."LUT16")! */
    __atomic_store_n(&d->active_mode, MLUT_HUD_RAM_BASE + slot_idx, __ATOMIC_RELEASE);
    d->valid_mask = pool->valid_mask;
    d->last       = row;
    d->err        = MLUT_ERR_OK;
    d->ok_cnt++;

    char msg[36];
    u32 p = append_str(msg, 0u, sizeof(msg), "MLUT * ");
    p = append_str(msg, p, 29u, name);
    p = append_str(msg, p, sizeof(msg), " [#");
    p = append_u32(msg, p, sizeof(msg), slot_idx + 1u);
    (void)append_str(msg, p, sizeof(msg), "]");
    mlut_post_toast(d, UX_ACCENT_CYAN, MLUT_TOAST_NORM_MS, msg);
    return 1u;
}

/* =========================================================================
 * Read-Only SD `/mnt/sd/PRIVATE/SONY/PRO/LUT/` .cube -> Volatile RAM Import
 * ========================================================================= */

static int has_cube_ext(const char *name) {
    u32 n = 0u;
    while (name[n] != '\0') n++;
    if (n < 6u) return 0;
    const char *e = name + n - 5u;
    if (e[0] != '.') return 0;
    char c1 = e[1], c2 = e[2], c3 = e[3], c4 = e[4];
    if (c1 >= 'A' && c1 <= 'Z') c1 = (char)(c1 + 32);
    if (c2 >= 'A' && c2 <= 'Z') c2 = (char)(c2 + 32);
    if (c3 >= 'A' && c3 <= 'Z') c3 = (char)(c3 + 32);
    if (c4 >= 'A' && c4 <= 'Z') c4 = (char)(c4 + 32);
    return (c1 == 'c' && c2 == 'u' && c3 == 'b' && c4 == 'e');
}

static void strip_ext_name(char *dst, u32 cap, const char *fn) {
    u32 n = 0u;
    while (fn[n] != '\0') n++;
    if (n > 5u && has_cube_ext(fn)) n -= 5u;
    if (n + 1u > cap) n = cap - 1u;
    for (u32 i = 0u; i < n; i++) dst[i] = fn[i];
    dst[n] = '\0';
}

__attribute__((noinline)) static u32 import_sd_cubes_to_ram(volatile struct mlut_data *d) {
    struct mlut_ram_pool *pool = get_or_alloc_pool(d);
    if (!pool) {
        d->err = MLUT_ERR_POOL_ALLOC;
        mlut_post_toast(d, MLUT_ACCENT_WARN, MLUT_TOAST_WARN_MS, "MLUT * RAM POOL FAILED");
        return 0u;
    }

    const u64 tbl_bytes  = 0x70000ULL;
    const u64 file_bytes = 0x180000ULL;
    const u64 work_bytes = tbl_bytes + file_bytes;

#ifndef HOST_TEST
    long wm = sc6(222, 0, (long)work_bytes, 3, 0x22, -1, 0);
    if ((wm & 0xfffL) != 0 || (u64)wm >= 0xfffffffffffff000UL) {
        d->err = MLUT_ERR_POOL_ALLOC;
        return 0u;
    }
    u8 *work = (u8 *)wm;
#else
    u8 *work = (u8 *)host_alloc_anon(work_bytes);
    if (!work) {
        d->err = MLUT_ERR_POOL_ALLOC;
        return 0u;
    }
#endif

    i32 *tmp_tbl  = (i32 *)work;
    u8  *file_buf = work + tbl_bytes;
    u32 imported = 0u;

#ifndef HOST_TEST
    static const char dir_a[] = "/mnt/sd/PRIVATE/SONY/PRO/LUT";
    static const char dir_b[] = "/mnt/sd/Private/Sony/PRO/LUT";
    const char *dir_used = dir_a;
    long dfd = sc3(56, -100, (long)dir_a, 0x4000 /* O_RDONLY|O_DIRECTORY */);
    if (dfd < 0) {
        dir_used = dir_b;
        dfd = sc3(56, -100, (long)dir_b, 0x4000);
    }
    if (dfd >= 0) {
        u8 dbuf[1024];
        for (;;) {
            long nr = sc3(61 /* SYS_getdents64 */, dfd, (long)dbuf, (long)sizeof(dbuf));
            if (nr <= 0) break;
            for (long o = 0; o < nr && imported < MLUT_MAX_SLOTS;) {
                u16 reclen = (u16)dbuf[o + 16] | ((u16)dbuf[o + 17] << 8u);
                if (reclen == 0u) break;
                const char *fn = (const char *)(dbuf + o + 19);
                if (fn[0] != '.' && has_cube_ext(fn)) {
                    char path[160];
                    u32 pp = append_str(path, 0u, sizeof(path), dir_used);
                    pp = append_str(path, pp, sizeof(path), "/");
                    (void)append_str(path, pp, sizeof(path), fn);
                    long ffd = sc3(56, -100, (long)path, 0 /* O_RDONLY */);
                    if (ffd >= 0) {
                        u32 total = 0u;
                        while (total < (u32)file_bytes) {
                            long r = sc3(63, ffd, (long)(file_buf + total), (long)((u32)file_bytes - total));
                            if (r <= 0) break;
                            total += (u32)r;
                        }
                        sc1(57, ffd);
                        char title[64];
                        if (total > 64u && mlut_parse_and_compile_cube_buf(
                                file_buf, total, tmp_tbl, pool->slots[imported], title, sizeof(title))) {
                            if (title[0] != '\0') copy_str_lim(pool->names[imported], 64u, title);
                            else strip_ext_name(pool->names[imported], 64u, fn);
                            pool->valid_mask |= (1u << imported);
                            __atomic_fetch_or(&d->label_dirty_mask, (1u << imported), __ATOMIC_RELEASE);
                            imported++;
                        }
                    }
                }
                o += reclen;
            }
            if (imported >= MLUT_MAX_SLOTS) break;
        }
        sc1(57, dfd);
    } else {
        d->err = MLUT_ERR_SD_OPEN;
    }
    sc2(215, wm, (long)work_bytes);
#else
    for (u32 idx = 0u; idx < MLUT_MAX_SLOTS; idx++) {
        char fname[64];
        u32 flen = 0u;
        if (!host_sd_list_and_read(idx, fname, sizeof(fname), file_buf, (u32)file_bytes, &flen)) break;
        if (!has_cube_ext(fname)) continue;
        char title[64];
        if (mlut_parse_and_compile_cube_buf(file_buf, flen, tmp_tbl, pool->slots[imported], title, sizeof(title))) {
            if (title[0] != '\0') copy_str_lim(pool->names[imported], 64u, title);
            else strip_ext_name(pool->names[imported], 64u, fname);
            pool->valid_mask |= (1u << imported);
            __atomic_fetch_or(&d->label_dirty_mask, (1u << imported), __ATOMIC_RELEASE);
            imported++;
        }
    }
    host_free_anon(work, work_bytes);
#endif

    if (imported > 0u) {
        pool->upload_count += imported;
        d->valid_mask = pool->valid_mask;
        d->sd_imports += imported;
        d->err = MLUT_ERR_OK;
        sync_dirty_slot_labels(d);

        char msg[36];
        u32 p = append_str(msg, 0u, sizeof(msg), "SD IMPORT * ");
        p = append_u32(msg, p, sizeof(msg), imported);
        (void)append_str(msg, p, sizeof(msg), " LUT -> RAM");
        mlut_post_toast(d, MLUT_ACCENT_TEAL, MLUT_TOAST_NORM_MS, msg);
    } else {
        if (d->err == MLUT_ERR_OK) d->err = MLUT_ERR_SD_EMPTY;
        mlut_post_toast(d, MLUT_ACCENT_WARN, MLUT_TOAST_WARN_MS, "SD IMPORT * NO .CUBE FOUND");
    }
    return imported;
}

/* =========================================================================
 * 3 RX Cave Hook Targets (0x3021228, 0x3021338, 0x2887b58) + Clean Fallback
 * ========================================================================= */

u32 mlut_hook_load(u32 user_idx, struct appfw_lut_buf *out) {
    volatile struct mlut_data *d = DATA();
    if (out &&
        __atomic_load_n(&d->ext_peer.magic, __ATOMIC_ACQUIRE) == MLUT_EXT_PEER_MAGIC &&
        __atomic_load_n(&d->ext_peer.active, __ATOMIC_ACQUIRE) != 0u &&
        user_idx == d->ext_peer.hw_idx) {
        u64 ep_ptr = __atomic_load_n(&d->ext_peer.ipsx_ptr, __ATOMIC_ACQUIRE);
        if (ep_ptr >= 0x10000ULL) {
            out->size = MLUT_IPSX_BIN_SIZE;
            out->pad  = 0u;
            out->ptr  = (u8 *)ep_ptr;
            __atomic_fetch_add(&d->hook_load_hits, 1u, __ATOMIC_RELAXED);
            return 1u;
        }
    }
    u32 bi_act = __atomic_load_n(&d->builtin_active_id, __ATOMIC_ACQUIRE);
    u64 bi_ptr = __atomic_load_n(&d->builtin_ptr, __ATOMIC_ACQUIRE);
    if (out && bi_act != 0u && bi_ptr >= 0x10000ULL && user_idx == d->builtin_hw_idx) {
        out->size = MLUT_IPSX_BIN_SIZE;
        out->pad  = 0u;
        out->ptr  = (u8 *)bi_ptr;
        __atomic_fetch_add(&d->hook_load_hits, 1u, __ATOMIC_RELAXED);
        return 1u;
    }
    struct mlut_ram_pool *pool = get_pool_existing(d);
    if (out && pool && user_idx < MLUT_MAX_SLOTS && ((pool->valid_mask >> user_idx) & 1u) != 0u) {
        out->size = MLUT_IPSX_BIN_SIZE;
        out->pad  = 0u;
        out->ptr  = pool->slots[user_idx];
        __atomic_fetch_add(&d->hook_load_hits, 1u, __ATOMIC_RELAXED);
        return 1u;
    }
    __atomic_fetch_add(&d->hook_fallback_hits, 1u, __ATOMIC_RELAXED);
#ifndef HOST_TEST
    return APPFW_FN(stock_load_t, MLUT_CAVE_FB_LOAD)(user_idx, out);
#else
    return host_stock_load_user_lut(user_idx, out);
#endif
}

u32 mlut_hook_exist(u32 user_idx) {
    volatile struct mlut_data *d = DATA();
    if (__atomic_load_n(&d->ext_peer.magic, __ATOMIC_ACQUIRE) == MLUT_EXT_PEER_MAGIC &&
        __atomic_load_n(&d->ext_peer.active, __ATOMIC_ACQUIRE) != 0u &&
        user_idx == d->ext_peer.hw_idx) {
        return 0u;
    }
    if (__atomic_load_n(&d->builtin_active_id, __ATOMIC_ACQUIRE) != 0u && user_idx == d->builtin_hw_idx) {
        return 0u;
    }
    struct mlut_ram_pool *pool = get_pool_existing(d);
    if (pool && user_idx < MLUT_MAX_SLOTS && ((pool->valid_mask >> user_idx) & 1u) != 0u) {
        return 0u;
    }
#ifndef HOST_TEST
    return APPFW_FN(stock_remove_t, MLUT_CAVE_FB_EXIST)(user_idx);
#else
    return host_stock_remove_bin(user_idx);
#endif
}

u8 *mlut_hook_isbin(u8 *stock_tbl) {
    volatile struct mlut_data *d = DATA();
    struct mlut_ram_pool *pool = get_pool_existing(d);
    u32 bi_act = __atomic_load_n(&d->builtin_active_id, __ATOMIC_ACQUIRE);
    u32 bi_mask = (bi_act != 0u && d->builtin_hw_idx < MLUT_MAX_SLOTS) ? (1u << d->builtin_hw_idx) : 0u;
    u32 ep_mask = 0u;
    if (__atomic_load_n(&d->ext_peer.magic, __ATOMIC_ACQUIRE) == MLUT_EXT_PEER_MAGIC &&
        __atomic_load_n(&d->ext_peer.active, __ATOMIC_ACQUIRE) != 0u &&
        d->ext_peer.hw_idx < MLUT_MAX_SLOTS) {
        ep_mask = (1u << d->ext_peer.hw_idx);
    }
    u32 mask = (pool ? pool->valid_mask : 0u) | bi_mask | ep_mask;
    if (!stock_tbl || mask == 0u) {
        return stock_tbl;
    }
    u8 *ov = pool ? pool->is_bin_overlay : (u8 *)d->is_bin_overlay_bi;
    for (u32 i = 0u; i < MLUT_MAX_SLOTS; i++) {
        ov[i] = (u8)(stock_tbl[i] | ((mask >> i) & 1u));
    }
    return ov;
}

/* =========================================================================
 * Sony appFw Menu Entrypoints (Leaf 0x059eca18 + 27 Native Rows 2590..2616)
 * + Direct 1-Press Custom Key Cycle Handler (0x0595e098, ev 0x021600b9)
 * ========================================================================= */

/* Pinned at pb_block + 0x40 (.text.1avail): RX cave computes pb_block = *(0x059eca18 + 0xa8) - 0x40! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 mlut_avail(void) {
    ensure_labels();
    u32 sm = read_sysmode();
    return (sm == 2u || sm == 3u) ? 0u : 1u;
}

u32 mlut_cond(void) {
    ensure_labels();
    return 1u;
}

/* Lock-free RAM-only getter (0 syscalls, 0 svc!) */
u32 mlut_get(void) {
    volatile struct mlut_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st != 0u) return st - 1u;
    u32 cur = __atomic_load_n(&d->active_row, __ATOMIC_ACQUIRE);
    if (cur >= MLUT_NROWS) cur = MLUT_ROW_OFF;
    d->last = cur;
    return cur;
}

/* Leaf +0x80: stage browsed choice (0..26) without side effects while scrolling! */
void mlut_set(u32 raw) {
    volatile struct mlut_data *d = DATA();
    ensure_labels();
    if (raw >= MLUT_ALIAS_BASE && raw < MLUT_ALIAS_BASE + MLUT_NROWS) {
        raw -= MLUT_ALIAS_BASE;
    }
    if (raw < MLUT_NROWS) {
        __atomic_store_n(&d->staged, raw + 1u, __ATOMIC_RELEASE);
    }
}

/* Leaf +0x88: ENTER-to-commit (Off / S-709 / 7 Direct + 2-Entry Print Bank / RAM #1..#16 / SD Import) */
u32 mlut_commit(u32 alias) {
    volatile struct mlut_data *d = DATA();
    ensure_labels();

    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQ_REL) != 0u) {
        return 0u;
    }

    u32 choice = alias;
    if (choice >= MLUT_ALIAS_BASE && choice < MLUT_ALIAS_BASE + MLUT_NROWS) {
        choice -= MLUT_ALIAS_BASE;
    }

    u32 sm = read_sysmode();
    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
    /* Explicit user MLUT selection supersedes any active Tier A scope override or external peer LUT */
    __atomic_store_n(&d->scope_peer.override_active, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->ext_peer.active, 0u, __ATOMIC_RELEASE);
    d->scope_peer.override_builtin_id = 0xFFFFFFFFu;
    d->scope_peer.saved_valid = 0u;
    d->commits++;
    d->last_sm = sm;

    u32 ok = 0u;
    if (choice >= MLUT_NROWS) {
        d->err = MLUT_ERR_BADARG;
        d->fail_cnt++;
    } else if (sm != 2u && sm != 3u) {
        d->err = MLUT_ERR_BADMODE;
        d->fail_cnt++;
        mlut_post_toast(d, MLUT_ACCENT_WARN, MLUT_TOAST_WARN_MS, "MLUT * SHOOT MODE ONLY");
    } else if (choice == MLUT_ROW_OFF) {
        __atomic_store_n(&d->builtin_active_id, 0u, __ATOMIC_RELEASE);
        set_ram_prop_volatile(MLUT_PROP_DISP_LUT_ID, MLUT_DISP_LUT_OFF);
        u32 cur_sel = read_ram_prop_volatile(MLUT_PROP_SEL_LUT_ID);
        (void)mlut_sync_hw_disp_and_base(d, cur_sel, (cur_sel >= 3u) ? 1u : 0u, MLUT_DISP_LUT_OFF);
        struct mlut_ram_pool *pool = get_pool_existing(d);
        if (pool) pool->active_slot = MLUT_SLOT_NONE;
        __atomic_store_n(&d->active_row, MLUT_ROW_OFF, __ATOMIC_RELEASE);
        __atomic_store_n(&d->active_mode, MLUT_ROW_OFF, __ATOMIC_RELEASE);
        d->last = MLUT_ROW_OFF;
        d->err  = MLUT_ERR_OK;
        d->ok_cnt++;
        mlut_post_toast(d, UX_ACCENT_SLATE, MLUT_TOAST_NORM_MS, "MLUT * OFF (STOCK LOG)");
        ok = 1u;
    } else if (choice == MLUT_ROW_S709) {
        __atomic_store_n(&d->builtin_active_id, 0u, __ATOMIC_RELEASE);
        set_ram_prop_volatile(MLUT_PROP_SEL_LUT_ID, 0u);
        set_ram_prop_volatile(MLUT_PROP_DISP_LUT_ID, MLUT_DISP_LUT_ON);
        struct appfw_set_vfx_mlut_in vfx_in;
        zero_bytes(&vfx_in, sizeof(vfx_in));
        vfx_in.select_lut = 0u; /* Sony built-in S-709 */
        (void)call_mpr_set_vfx_mlut(&vfx_in);
        (void)mlut_sync_hw_disp_and_base(d, 0u, 0u, MLUT_DISP_LUT_ON);
        struct mlut_ram_pool *pool = get_pool_existing(d);
        if (pool) pool->active_slot = MLUT_SLOT_NONE;
        __atomic_store_n(&d->active_row, MLUT_ROW_S709, __ATOMIC_RELEASE);
        __atomic_store_n(&d->active_mode, MLUT_ROW_S709, __ATOMIC_RELEASE);
        d->last = MLUT_ROW_S709;
        d->err  = MLUT_ERR_OK;
        d->ok_cnt++;
        mlut_post_toast(d, MLUT_ACCENT_CYAN, MLUT_TOAST_NORM_MS, "MLUT * SONY S-709");
        ok = 1u;
    } else if (!runtime_dmm_linked()) {
        __atomic_store_n(&d->active_row, choice, __ATOMIC_RELEASE);
        __atomic_store_n(&d->active_mode, (choice <= 22u) ? choice : 4u, __ATOMIC_RELEASE);
        d->last = choice;
        d->err  = MLUT_ERR_OK;
        d->ok_cnt++;
        ok = 1u;
    } else if (choice >= MLUT_ROW_BUILTIN_BASE && choice < MLUT_ROW_BUILTIN_BASE + MLUT_ROW_DIRECT_BI_CNT) {
        u32 bi_id = (u32)DIRECT_ROW_TO_BUILTIN[choice - MLUT_ROW_BUILTIN_BASE];
        ok = mlut_activate_builtin(bi_id, choice, 1u);
    } else if (choice == MLUT_ROW_BANK) {
        /* Dynamic Print/DP Bank Row 9: activates current bank_idx; re-committing while on Row 9 advances! */
        u32 prev_row = __atomic_load_n(&d->active_row, __ATOMIC_ACQUIRE);
        u32 bidx = d->bank_idx % MLUT_BANK_COUNT;
        if (prev_row == MLUT_ROW_BANK) {
            bidx = (bidx + 1u) % MLUT_BANK_COUNT;
            d->bank_idx = bidx;
        }
        ok = mlut_activate_builtin((u32)BANK_BUILTINS[bidx], MLUT_ROW_BANK, 1u);
        if (ok && __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 1u) {
            (void)update_bank_row_label(BANK_ROW_LABELS[bidx]);
        }
    } else if (choice == MLUT_ROW_SD_IMPORT) {
        ok = (import_sd_cubes_to_ram(d) > 0u) ? 1u : 0u;
    } else {
        u32 slot = choice - MLUT_ROW_RAM_BASE;
        ok = mlut_activate_slot(slot, 1u);
    }

    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return ok;
}

/* Direct 1-press Custom Key handler @ 0x0595e098 (ev 0x021600b9):
 * Cycles Off -> S-709 -> 7 Direct Built-ins -> Print Bank (2383 D55 -> Mono Clip) -> populated RAM #1..#16 -> Off! */
u32 mlut_ck_cycle(void *ctx) {
    (void)ctx;
    volatile struct mlut_data *d = DATA();
    struct mlut_ram_pool *pool = get_pool_existing(d);
    u32 mask = pool ? pool->valid_mask : 0u;
    u32 cur  = __atomic_load_n(&d->active_row, __ATOMIC_ACQUIRE);

    u32 next = MLUT_ROW_OFF;
    if (cur < MLUT_ROW_BANK) {
        next = cur + 1u;
        if (next == MLUT_ROW_BANK) {
            /* Always enter Print Bank at entry 0 (Kodak 2383 D55) on forward cycle */
            d->bank_idx = 0u;
        }
    } else if (cur == MLUT_ROW_BANK && (d->bank_idx % MLUT_BANK_COUNT) + 1u < MLUT_BANK_COUNT) {
        /* Step through remaining Print Bank entries (2383 D55 -> Mono Clip Check) on Row 9 */
        next = MLUT_ROW_BANK;
    } else {
        u32 start_slot = (cur >= MLUT_ROW_RAM_BASE && cur < MLUT_ROW_SD_IMPORT)
                             ? (cur - MLUT_ROW_RAM_BASE + 1u)
                             : 0u;
        next = MLUT_ROW_OFF;
        for (u32 s = start_slot; s < MLUT_MAX_SLOTS; s++) {
            if (((mask >> s) & 1u) != 0u) {
                next = MLUT_ROW_RAM_BASE + s;
                break;
            }
        }
    }

    d->ck_cycles++;
    (void)mlut_commit(MLUT_ALIAS_BASE + next);
    return 1u; /* handled */
}

/* =========================================================================
 * Wave 23B Tier A: Zero-Lag 60fps Hardware IPSX Scope Override Peer Hook
 *   Published at `(u8*)H.data + 0x0600` (magic='MLSP') at Level 37 load time!
 *   - Strict Defense-in-Depth Safety Guards: Movie LV + LogShooting!=0 + EmbedLUT==0!
 *   - Atomic 1-time snapshot + clean restore of ALL 11 built-ins & 16 RAM slots!
 * ========================================================================= */
static u32 mlut_push_ipsx_silent(
    volatile struct mlut_data *d,
    u32 hw_user_idx,
    u8 *ipsx_bin,
    const char *lut_name,
    u32 apply_lut_val)
{
    u32 dmm_handle = 0u;
    if (!ensure_dmm_ready(&dmm_handle)) return 0u;

    struct appfw_lut_buf lbuf;
    lbuf.size = MLUT_IPSX_BIN_SIZE;
    lbuf.pad  = 0u;
    lbuf.ptr  = ipsx_bin;
    if (!call_lut_copy_to_dmm(&lbuf)) return 0u;

    u32 sel_val = 3u + hw_user_idx;
    u32 gamut   = read_gamut_val();
    u32 apply_norm = (apply_lut_val == MLUT_DISP_LUT_ON) ? MLUT_DISP_LUT_ON : MLUT_DISP_LUT_OFF;
    set_user_lut_exist_volatile(hw_user_idx, 1u, (gamut == 0u) ? 1u : 0u);
    set_ram_prop_volatile(MLUT_PROP_SEL_LUT_ID, sel_val);
    set_ram_prop_volatile(MLUT_PROP_DISP_LUT_ID, apply_norm);

    struct appfw_set_user_lut_in ipc_in;
    zero_bytes(&ipc_in, sizeof(ipc_in));
    ipc_in.user_idx    = hw_user_idx;
    ipc_in.pool_id     = MLUT_DMM_POOL_ID;
    ipc_in.dmm_handle  = dmm_handle;
    ipc_in.l3d_off     = 0u;
    ipc_in.l3d_size    = MLUT_IPSX_SRAM_SIZE;
    ipc_in.reg_off     = MLUT_IPSX_REG_OFF;
    ipc_in.reg_size    = MLUT_IPSX_REG_SIZE;
    ipc_in.is_ipsx_bin = 1u;
    copy_str_lim(ipc_in.name, sizeof(ipc_in.name), lut_name);

    u32 ipc_err = call_ipc_set_user_lut(&ipc_in);
    d->ipc_err = ipc_err;
    d->ipc_seq_ctr++;
    if (ipc_err != 0u) return 0u;

    struct appfw_set_vfx_mlut_in vfx_in;
    vfx_in.select_lut = sel_val;
    vfx_in.dmm_handle = dmm_handle;
    vfx_in.l3d_off    = 0u;
    vfx_in.zero_pad   = 0u;
    vfx_in.l3d_size   = MLUT_IPSX_SRAM_SIZE;
    vfx_in.reg_off    = MLUT_IPSX_REG_OFF;
    vfx_in.reg_size   = MLUT_IPSX_REG_SIZE;
    u32 vfx_err = call_mpr_set_vfx_mlut(&vfx_in);
    if (vfx_err != 0u) {
        d->ipc_err = vfx_err;
        return 0u;
    }

    return mlut_sync_hw_disp_and_base(d, sel_val, 1u, apply_norm);
}

__attribute__((noinline, used))
u32 mlut_scope_override(u32 cmd, u32 builtin_id) {
    volatile struct mlut_data *d = DATA();
    if (cmd == MLUT_SCOPE_CMD_QUERY) {
        return __atomic_load_n(&d->scope_peer.override_active, __ATOMIC_ACQUIRE);
    }

    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQ_REL) != 0u) {
        if (cmd == MLUT_SCOPE_CMD_ENTER) d->scope_peer.enter_fail_cnt++;
        return 0u;
    }

    u32 ok = 0u;
    if (cmd == MLUT_SCOPE_CMD_ENTER) {
        u32 valid_id = (builtin_id == MLUT_BUILTIN_ELZONE ||
                        builtin_id == MLUT_BUILTIN_ARRIFC ||
                        builtin_id == MLUT_BUILTIN_IRESPEC ||
                        builtin_id == MLUT_BUILTIN_ASTRORED) ? 1u : 0u;
        u32 log_shoot = read_log_shoot_val();
        u32 embed_lut = read_embed_lut_val();
        if (!valid_id || read_sysmode() != 3u || read_gen_shoot_mode() != 1u) {
            d->scope_peer.enter_fail_cnt++;
        } else if (log_shoot == 0u || log_shoot > 3u) {
            d->scope_peer.log_guard_blocks++;
        } else if (embed_lut != MLUT_EMBED_LUT_OFF) {
            /* HARD SAFETY GUARD: Ver. 2.01 0=ON, 1=OFF, 2=INVALID -> allow ONLY 1 (OFF)! */
            d->scope_peer.embed_guard_blocks++;
        } else if (!runtime_dmm_linked()) {
            d->scope_peer.enter_fail_cnt++;
        } else {
            u8 *buf = get_or_alloc_builtin_buf(d);
            if (!buf) {
                d->scope_peer.enter_fail_cnt++;
            } else {
                u32 want_id = builtin_id + 1u;
                int synth_ok = 1;
                if (d->builtin_cached_id != want_id) {
                    synth_ok = mlut_synth_builtin_ipsx(builtin_id, buf);
                    if (synth_ok) {
                        DMB_ISH();
                        d->builtin_cached_id = want_id;
                        d->builtin_synth_cnt++;
                    }
                }
                if (synth_ok) {
                    /* Capture user's prior MLUT state ONCE before first override */
                    if (d->scope_peer.saved_valid == 0u) {
                        struct mlut_ram_pool *pool = get_pool_existing(d);
                        d->scope_peer.saved_active_mode = __atomic_load_n(&d->active_row, __ATOMIC_ACQUIRE);
                        d->scope_peer.saved_disp_lut    = read_ram_prop_volatile(MLUT_PROP_DISP_LUT_ID);
                        d->scope_peer.saved_sel_lut     = read_ram_prop_volatile(MLUT_PROP_SEL_LUT_ID);
                        d->scope_peer.saved_builtin_id  = __atomic_load_n(&d->builtin_active_id, __ATOMIC_ACQUIRE);
                        d->scope_peer.saved_ram_slot    = pool ? pool->active_slot : MLUT_SLOT_NONE;
                        d->scope_peer.saved_valid       = 1u;
                    }
                    u32 prev_bi = __atomic_load_n(&d->builtin_active_id, __ATOMIC_ACQUIRE);
                    u32 prev_hw = d->builtin_hw_idx;
                    u32 hw_idx  = mlut_pick_free_hw_idx(d);
                    d->builtin_hw_idx = hw_idx;
                    DMB_ISH();
                    __atomic_store_n(&d->builtin_active_id, want_id, __ATOMIC_RELEASE);

                    if (mlut_push_ipsx_silent(d, hw_idx, buf, BUILTIN_NAMES[builtin_id], MLUT_DISP_LUT_ON) &&
                        read_ram_prop_volatile(MLUT_PROP_DISP_LUT_ID) == MLUT_DISP_LUT_ON) {
                        d->scope_peer.override_builtin_id = builtin_id;
                        DMB_ISH();
                        __atomic_store_n(&d->scope_peer.override_active, 1u, __ATOMIC_RELEASE);
                        d->scope_peer.enter_ok_cnt++;
                        ok = 1u;
                    } else {
                        d->builtin_hw_idx = prev_hw;
                        __atomic_store_n(&d->builtin_active_id, prev_bi, __ATOMIC_RELEASE);
                        d->scope_peer.enter_fail_cnt++;
                    }
                } else {
                    d->scope_peer.enter_fail_cnt++;
                }
            }
        }
    } else if (cmd == MLUT_SCOPE_CMD_RESTORE) {
        if (!d->scope_peer.override_active && !d->scope_peer.saved_valid) {
            ok = 1u;
        } else {
            u32 s_mode = d->scope_peer.saved_active_mode;
            u32 s_disp = d->scope_peer.saved_disp_lut;
            u32 s_sel  = d->scope_peer.saved_sel_lut;
            u32 s_bi   = d->scope_peer.saved_builtin_id;
            u32 s_slot = d->scope_peer.saved_ram_slot;
            struct mlut_ram_pool *pool = get_pool_existing(d);

            if (s_slot < MLUT_MAX_SLOTS && pool && ((pool->valid_mask >> s_slot) & 1u) != 0u) {
                __atomic_store_n(&d->builtin_active_id, 0u, __ATOMIC_RELEASE);
                char nm[64];
                if (pool->names[s_slot][0] != '\0') copy_str_lim(nm, sizeof(nm), pool->names[s_slot]);
                else copy_str_lim(nm, sizeof(nm), "RAM_LUT");
                (void)mlut_push_ipsx_silent(d, s_slot, pool->slots[s_slot], nm, s_disp);
                pool->active_slot = s_slot;
            } else if (s_bi >= 1u && s_bi <= MLUT_NBUILTINS_V4) {
                u32 bi_idx = s_bi - 1u;
                u8 *buf = get_or_alloc_builtin_buf(d);
                if (buf) {
                    if (d->builtin_cached_id != s_bi) {
                        if (mlut_synth_builtin_ipsx(bi_idx, buf)) {
                            DMB_ISH();
                            d->builtin_cached_id = s_bi;
                            d->builtin_synth_cnt++;
                        }
                    }
                    u32 hw_idx = mlut_pick_free_hw_idx(d);
                    d->builtin_hw_idx = hw_idx;
                    DMB_ISH();
                    __atomic_store_n(&d->builtin_active_id, s_bi, __ATOMIC_RELEASE);
                    (void)mlut_push_ipsx_silent(d, hw_idx, buf, BUILTIN_NAMES[bi_idx], s_disp);
                }
            } else {
                __atomic_store_n(&d->builtin_active_id, 0u, __ATOMIC_RELEASE);
                u32 restore_sel = (s_mode == MLUT_ROW_S709) ? 0u : s_sel;
                set_ram_prop_volatile(MLUT_PROP_SEL_LUT_ID, restore_sel);
                set_ram_prop_volatile(MLUT_PROP_DISP_LUT_ID, s_disp);
                if (s_mode == MLUT_ROW_S709 || restore_sel <= 2u) {
                    struct appfw_set_vfx_mlut_in vfx_in;
                    zero_bytes(&vfx_in, sizeof(vfx_in));
                    vfx_in.select_lut = restore_sel;
                    (void)call_mpr_set_vfx_mlut(&vfx_in);
                }
                (void)mlut_sync_hw_disp_and_base(d, restore_sel, (restore_sel >= 3u) ? 1u : 0u, s_disp);
                if (pool) pool->active_slot = MLUT_SLOT_NONE;
            }

            __atomic_store_n(&d->scope_peer.override_active, 0u, __ATOMIC_RELEASE);
            d->scope_peer.override_builtin_id = 0xFFFFFFFFu;
            d->scope_peer.saved_valid         = 0u;
            d->scope_peer.restore_cnt++;
            ok = 1u;
        }
    }

    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return ok;
}
