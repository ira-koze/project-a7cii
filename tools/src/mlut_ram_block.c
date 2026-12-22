/*
 * mlut_ram_block.c — Wave 19: Zero-Lag 60fps Hardware 3D-MLUT v2 (`mlut_ram_c2_v1`)
 *                    5 Instant Zero-USB Built-in Procedural S-Log3 3D MLUTs
 *                    + 16-Slot USB/SD .cube Volatile RAM Pool (100% Wave 15 USB ABI compatible!)
 *                    Freestanding PIC AArch64 runtime block (Levels 36/37/38, 124 B ZERO-ADRP RX cave,
 *                    0 /usr/data/lut writes, 0 NVRAM writes, 0 cpapp patches, 0 LSE insns, 0 libm)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Exclusive Resources (ZERO Collisions across Wave 14, Wave 15, and Wave 19):
 *   - Donor leaf: 0x059eca18 (didx=0x263, grp=602, sid=0x6d3, Cinema Lab -> "RAM MLUT Select")
 *   - Native rows: 2590..2613 @ 0x059d5f78 (24 of 27 contiguous iconless rows, stride 0xb8, 0 row tree rebinds!)
 *       0      : Off (Stock)
 *       1      : S-709
 *       2      : EL Zone S-Log3      (Built-in #0: Ed Lachman 15-stop scale in S-Log3)
 *       3      : ARRI False Color    (Built-in #1: ARRI IRE False Color calibrated for S-Log3 IPSX)
 *       4      : Kodak 2383 D65      (Built-in #2: S-Log3 -> Cineon -> 2383 Cinema Print -> Rec.709)
 *       5      : Clean Cine 709      (Built-in #3: Clean Cinema Rec.709 with soft highlight roll-off)
 *       6      : Tri-X B&W Print     (Built-in #4: High-Contrast Panchromatic B&W Print)
 *       7..22  : RAM #1 .. RAM #16   (dynamically renamed to "#N:<Name>" when populated via USB or SD!)
 *       23     : Import SD *.cube    (read-only /mnt/sd/PRIVATE/SONY/PRO/LUT/ -> RAM pool!)
 *   - Custom Key: (0x021600b9, 0x021600ba), CK Group 14 slot[2] @ 0x03e52650, direct 1-press ptr @ 0x0595e098
 *   - RX Cave: 0x016566b0..0x0165672b (124 B inside exclusive 0x016566b0..0x01656750, 0 ADRP):
 *       Hooks load_user_lut (0x3021228), lut_remove_bin (0x3021338), get_is_bin_lut_table (0x2887b58)
 *       with clean stock fallback when neither a built-in nor a RAM slot is active.
 *   - Shared 60 fps OSD Toast Mailbox: struct mlut_data +0x50 (polled by xpan_stills_c2_v1 v2).
 */

#include "mlut_ram_abi.h"

struct mlut_label_slot {
    u32  va_a, va_b, exp_a, exp_b;
    char text[20];
};

#include "mlut_ram_pool.h"
#include "ux_toast_bus.h"

#ifdef HOST_TEST
#include <math.h>
#endif

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_t_)(void);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef void  (*prop_notify_t)(u32 prop_id);
typedef u32   (*lut_mem_alloc_t)(void);
typedef u32   (*lut_copy_dmm_t)(const struct appfw_lut_buf *buf);
typedef void  (*ipc_set_user_t)(const struct appfw_set_user_lut_in *in, u32 *out_err);
typedef void  (*mpr_set_vfx_t)(const struct appfw_set_vfx_mlut_in *in, u32 *out_err);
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

static inline double mlut_fma_d(double a, double b, double c) {
    double r;
    __asm__("fmadd %d0, %d1, %d2, %d3" : "=w"(r) : "w"(a), "w"(b), "w"(c));
    return r;
}

static inline float mlut_fma_f(float a, float b, float c) {
    float r;
    __asm__("fmadd %s0, %s1, %s2, %s3" : "=w"(r) : "w"(a), "w"(b), "w"(c));
    return r;
}

static inline double u64_to_f64(u64 bits) {
    union { u64 u; double d; } x;
    x.u = bits;
    return x.d;
}

static inline float u32_to_f32(u32 bits) {
    union { u32 u; float f; } x;
    x.u = bits;
    return x.f;
}

static inline u32 f32_to_u32(float f) {
    union { u32 u; float f; } x;
    x.f = f;
    return x.u;
}
#else
/* Host unit-test harness mocks (implemented in test_mlut_ram_v2.c) */
extern struct mlut_data g_host_data;
#define DATA()    (&g_host_data)
#define DMB_ISH() do {} while (0)

static inline double mlut_fma_d(double a, double b, double c) { return fma(a, b, c); }
static inline float  mlut_fma_f(float a, float b, float c)   { return fmaf(a, b, c); }
static inline double u64_to_f64(u64 bits) { union { u64 u; double d; } x; x.u = bits; return x.d; }
static inline float  u32_to_f32(u32 bits) { union { u32 u; float f; } x; x.u = bits; return x.f; }
static inline u32    f32_to_u32(float f)  { union { u32 u; float f; } x; x.f = f; return x.u; }

extern u32   host_sysmode(void);
extern void *host_alloc_anon(u64 size);
extern void  host_free_anon(void *p, u64 size);
extern u32   host_ensure_dmm_ready(u32 *out_handle);
extern u32   host_lut_copy_to_dmm(const struct appfw_lut_buf *buf);
extern u32   host_ipc_set_user_lut(const struct appfw_set_user_lut_in *in);
extern u32   host_mpr_set_vfx_mlut(const struct appfw_set_vfx_mlut_in *in);
extern void  host_set_ram_prop(u32 prop_id, u32 val);
extern u32   host_get_ram_prop(u32 prop_id);
extern u32   host_log_shoot_val(void);
extern u32   host_embed_lut_val(void);
extern u32   host_label_init(void);
extern int   host_update_slot_label(u32 slot, const char *txt);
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
    if (H.base < 0x10000ULL) return 0u;
    if (prop_id == MLUT_PROP_DISP_LUT_ID) {
        if (!prologue_ok(H.base, MLUT_FN_DISP_LUT_VAL, G_DISP_LUT_FN, 5u)) return 0u;
        return __atomic_load_n((const volatile u32 *)(H.base + MLUT_OFF_DISP_LUT_VAL), __ATOMIC_ACQUIRE);
    }
    if (prop_id == MLUT_PROP_SEL_LUT_ID) {
        if (!prologue_ok(H.base, MLUT_FN_SEL_LUT_VAL, G_SEL_LUT_FN, 5u)) return 0u;
        return __atomic_load_n((const volatile u32 *)(H.base + MLUT_OFF_SEL_LUT_VAL), __ATOMIC_ACQUIRE);
    }
    return 0u;
}

static u32 read_log_shoot_val(void) {
    if (H.base < 0x10000ULL) return 0u;
    if (!prologue_ok(H.base, MLUT_FN_LOG_SHOOT_VAL, G_LOG_SHOOT_FN, 5u)) return 0u;
    return __atomic_load_n((const volatile u32 *)(H.base + MLUT_OFF_LOG_SHOOT_VAL), __ATOMIC_ACQUIRE);
}

static u32 read_embed_lut_val(void) {
    if (H.base < 0x10000ULL) return 1u; /* fail-closed (safe!) if base invalid */
    if (!prologue_ok(H.base, MLUT_FN_EMBED_LUT_VAL, G_EMBED_LUT_FN, 5u)) return 1u; /* fail-closed! */
    return __atomic_load_n((const volatile u32 *)(H.base + MLUT_OFF_EMBED_LUT_VAL), __ATOMIC_ACQUIRE);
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

static u32 call_ipc_set_user_lut(const struct appfw_set_user_lut_in *in) {
    if (!runtime_dmm_linked()) return 0u;
    if (!prologue_ok(H.base, MLUT_FN_IPC_SET_USER, G_IPC_SET_USER, 6u)) return 0xFFFFFFFFu;
    u32 err = 0u;
    APPFW_FN(ipc_set_user_t, MLUT_FN_IPC_SET_USER)(in, &err);
    return err;
}

static u32 call_mpr_set_vfx_mlut(const struct appfw_set_vfx_mlut_in *in) {
    if (!runtime_dmm_linked()) return 0u;
    if (!prologue_ok(H.base, MLUT_FN_MPR_SET_VFX, G_MPR_SET_VFX, 6u)) return 0xFFFFFFFFu;
    u32 err = 0u;
    APPFW_FN(mpr_set_vfx_t, MLUT_FN_MPR_SET_VFX)(in, &err);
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

__attribute__((noinline)) static int update_one_slot_label(u32 slot, const char *txt) {
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct mlut_data *d = DATA();
    if (slot >= MLUT_MAX_SLOTS || H.base < 0x10000ULL) return 0;
    u64 lb = __atomic_load_n(&d->libobj_base, __ATOMIC_ACQUIRE);
    if (!lb || (lb & 0xfffUL)) return 0;
    u64 impl  = *(const volatile u64 *)(lb + MLUT_LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 0;

    char *dst = (char *)d->dyn_label_txt[slot];
    copy_str_lim(dst, 24u, txt);

    mktext_t mk = (mktext_t)(lb + MLUT_LIBOBJ_MKTEXT);
    int id = mk((void *)table, dst, (void *)&d->rec_dyn[slot][0]);
    if (id == -1 || ((u32)id >> 24u) != 1u) return 0;

    u32 row_idx = MLUT_ROW_RAM_BASE + slot;
    u64 rva = H.base + MLUT_ROWS_VA + (u64)row_idx * MLUT_ROW_STRIDE;
    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 0;
    volatile u32 v = (u32)id;
    int ok = (sc4(68, fd, (long)&v, 4, (long)(rva + 0x08UL)) == 4 &&
              sc4(68, fd, (long)&v, 4, (long)(rva + 0x10UL)) == 4);
    sc1(57, fd);
    return ok;
}
#else
static u32  read_sysmode(void) { return host_sysmode(); }
static void request_appfw_redraw(void) { host_request_redraw(); DATA()->wakeup_calls++; }
static void set_ram_prop_volatile(u32 prop_id, u32 val) { host_set_ram_prop(prop_id, val); }
static u32  read_ram_prop_volatile(u32 prop_id) { return host_get_ram_prop(prop_id); }
static u32  read_log_shoot_val(void) { return host_log_shoot_val(); }
static u32  read_embed_lut_val(void) { return host_embed_lut_val(); }
static u32  ensure_dmm_ready(u32 *out_handle) { return host_ensure_dmm_ready(out_handle); }
static u32  call_lut_copy_to_dmm(const struct appfw_lut_buf *buf) { return host_lut_copy_to_dmm(buf); }
static u32  call_ipc_set_user_lut(const struct appfw_set_user_lut_in *in) { return host_ipc_set_user_lut(in); }
static u32  call_mpr_set_vfx_mlut(const struct appfw_set_vfx_mlut_in *in) { return host_mpr_set_vfx_mlut(in); }
static u32  label_make_once(void) { return host_label_init(); }
static u32  runtime_dmm_linked(void) { return 1u; }
static int  update_one_slot_label(u32 slot, const char *txt) {
    volatile struct mlut_data *d = DATA();
    copy_str_lim((char *)d->dyn_label_txt[slot], 24u, txt);
    return host_update_slot_label(slot, (const char *)d->dyn_label_txt[slot]);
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

    /* Preserve Wave 15-21 legacy +0x50 toast mailbox 100% intact */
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
 * Bit-Exact Pure-C IPSX 3D MLUT Compiler (Matches Ver. 2.01 appFw 0x30208d4!)
 * + Zero-libm Procedural 60fps Hardware 3D-MLUT Synthesizer (5 Cinema LUTs)
 * ========================================================================= */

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

static inline float clamp01_f(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

/* Freestanding IEEE-754 log2f: max abs err 5.84e-7 across [1e-4, 100.0] (0 libm!) */
static float mlut_fast_log2f(float x) {
    if (x <= 1.0e-30f) return -100.0f;
    u32 u = f32_to_u32(x);
    i32 exp = (i32)((u >> 23u) & 0xFFu) - 127;
    float m = u32_to_f32((u & 0x007FFFFFu) | 0x3F800000u);
    if (m >= 1.41421356f) {
        m *= 0.5f;
        exp += 1;
    }
    float t = (m - 1.0f) / (m + 1.0f);
    float t2 = t * t;
    float poly = 0.14285714f * t2 + 0.2f;
    poly = poly * t2 + 0.33333334f;
    poly = poly * t2 + 1.0f;
    return (float)exp + 2.88539008f * (t * poly);
}

/* Freestanding IEEE-754 exp2f: max rel err 7.02e-7 across [-20.0, +10.0] (0 libm!) */
static float mlut_fast_exp2f(float x) {
    if (x < -126.0f) return 0.0f;
    if (x > 126.0f) x = 126.0f;
    i32 k = (x >= 0.0f) ? (i32)(x + 0.5f) : (i32)(x - 0.5f);
    float f = x - (float)k;
    float u = f * 0.69314718f;
    float p = u * 0.0013888889f + 0.0083333338f;
    p = p * u + 0.041666668f;
    p = p * u + 0.16666667f;
    p = p * u + 0.5f;
    p = p * u + 1.0f;
    p = p * u + 1.0f;
    float scale = u32_to_f32((u32)((k + 127) & 0xFF) << 23u);
    return p * scale;
}

static float mlut_fast_powf(float base, float exp) {
    if (base <= 0.0f) return 0.0f;
    return mlut_fast_exp2f(exp * mlut_fast_log2f(base));
}

/* Official Sony S-Log3 EOTF (0.000001 stop accuracy across -6..+6 stops!) */
static float slog3_to_lin_f(float x) {
    float c = x * 1023.0f;
    if (c >= 171.2102946929f) {
        float e = (c - 420.0f) * (3.321928095f / 261.5f);
        return mlut_fast_exp2f(e) * 0.19f - 0.01f;
    }
    return (c - 95.0f) * (0.01125f / (171.2102946929f - 95.0f));
}

/* Published Sony S-Gamut3.Cine -> Rec.709 linear matrix + AMPAS-style C1 gamut compression */
static void sg3c_to_709_soft_f(float r, float g, float b, float *or_, float *og, float *ob) {
    float r7 =  1.6269474f * r - 0.5401385f * g - 0.0868089f * b;
    float g7 = -0.1785155f * r + 1.4179409f * g - 0.2394254f * b;
    float b7 = -0.0444361f * r - 0.1959200f * g + 1.2403561f * b;
    float m = r7;
    if (g7 > m) m = g7;
    if (b7 > m) m = b7;
    if (m <= 1.0e-6f) {
        *or_ = 0.0f; *og = 0.0f; *ob = 0.0f;
        return;
    }
    float inv_m = 1.0f / m;
    float ch[3] = { r7, g7, b7 };
    for (u32 i = 0u; i < 3u; i++) {
        float d = (m - ch[i]) * inv_m;
        if (d > 0.85f) {
            float e = d - 0.85f;
            d = 0.85f + (0.15f * e) / (0.15f + e);
        }
        float v = m * (1.0f - d);
        ch[i] = (v < 0.0f) ? 0.0f : v;
    }
    *or_ = ch[0]; *og = ch[1]; *ob = ch[2];
}

static float hd_2383_curve_f(float c) {
    float t = clamp01_f((c - 0.145f) * (1.0f / (0.835f - 0.145f)));
    float a = mlut_fast_powf(t, 1.48f);
    float b = mlut_fast_powf(1.0f - t, 1.32f);
    float s = a / (a + b + 1.0e-12f);
    return clamp01_f(0.012f + 0.976f * s);
}

static float bt709_oetf_f(float v) {
    v = clamp01_f(v);
    if (v < 0.018f) return 4.5f * v;
    return clamp01_f(1.099f * mlut_fast_powf(v, 0.45f) - 0.099f);
}

/* Flat pure-.rodata tables (ZERO pointers / ZERO relocations / ZERO ADRP!) */
static const char BUILTIN_NAMES[MLUT_NBUILTINS_V3][20] = {
    "EL Zone S-Log3",
    "ARRI False Color",
    "Kodak 2383 D65",
    "Clean Cine 709",
    "Tri-X B&W Print",
    "IRE Spectrum",
    "Astro Night Red",
};

static const float ELZ_THRESH[14] = {
    -5.50f, -4.50f, -3.50f, -2.50f, -1.50f, -0.75f, -0.25f,
     0.25f,  0.75f,  1.75f,  2.50f,  3.50f,  4.50f,  5.80f,
};

static const float ELZ_RGB[15][3] = {
    { 0.000f, 0.000f, 0.000f }, /* <-5.5 : Black */
    { 0.080f, 0.180f, 0.760f }, /* -5    : Blue */
    { 0.280f, 0.520f, 0.960f }, /* -4    : Light Blue */
    { 0.100f, 0.780f, 0.880f }, /* -3    : Cyan */
    { 0.120f, 0.680f, 0.250f }, /* -2    : Green */
    { 0.580f, 0.900f, 0.450f }, /* -1    : Light Green */
    { 0.280f, 0.280f, 0.280f }, /* -0.5  : Dark Gray */
    { 0.500f, 0.500f, 0.500f }, /*  0    : 18% Middle Gray */
    { 0.740f, 0.740f, 0.740f }, /* +0.5  : Light Gray */
    { 0.960f, 0.540f, 0.720f }, /* +1    : Skin Pink */
    { 1.000f, 0.960f, 0.560f }, /* +2    : Light Yellow */
    { 0.980f, 0.840f, 0.100f }, /* +3    : Yellow */
    { 0.980f, 0.480f, 0.060f }, /* +4    : Orange */
    { 0.920f, 0.120f, 0.120f }, /* +5    : Red */
    { 1.000f, 1.000f, 1.000f }, /* >=+5.8: White Clip */
};

static void eval_builtin_rgb(u32 lut_id, float r, float g, float b, float out_rgb[3]) {
    if (lut_id == MLUT_BUILTIN_ASTRORED) {
        /* Wave 23B Tier A: 650 nm Scotopic Night Vision (+1.5 EV shadow lift, strictly G=0, B=0 at ALL 8,000 nodes!) */
        float y = clamp01_f(0.2126f * r + 0.7152f * g + 0.0722f * b);
        float y8 = y * 255.0f;
        float r8;
        if      (y8 <  16.0f) r8 = 12.0f  + y8 * 3.0f;
        else if (y8 <  64.0f) r8 = 60.0f  + (y8 - 16.0f)  * (84.0f / 48.0f);
        else if (y8 < 160.0f) r8 = 144.0f + (y8 - 64.0f)  * (64.0f / 96.0f);
        else                  r8 = 208.0f + (y8 - 160.0f) * (32.0f / 95.0f);
        if (r8 > 240.0f) r8 = 240.0f;
        out_rgb[0] = r8 * (1.0f / 255.0f);
        out_rgb[1] = 0.0f;
        out_rgb[2] = 0.0f;
        return;
    }
    if (lut_id == MLUT_BUILTIN_IRESPEC) {
        /* Wave 23B Tier A: Full-Field 11-Band Stepped IRE Spectrum matching FC_PROFILE_IRE_SPECTRUM */
        float y = clamp01_f(0.2126f * r + 0.7152f * g + 0.0722f * b);
        if      (y < 0.040f) { out_rgb[0] = 0x7C / 255.0f; out_rgb[1] = 0x00 / 255.0f; out_rgb[2] = 0xB8 / 255.0f; }
        else if (y < 0.100f) { out_rgb[0] = 0x00 / 255.0f; out_rgb[1] = 0x44 / 255.0f; out_rgb[2] = 0xEE / 255.0f; }
        else if (y < 0.200f) { out_rgb[0] = 0x00 / 255.0f; out_rgb[1] = 0xBC / 255.0f; out_rgb[2] = 0xE6 / 255.0f; }
        else if (y < 0.290f) { out_rgb[0] = 0x34 / 255.0f; out_rgb[1] = 0x3A / 255.0f; out_rgb[2] = 0x46 / 255.0f; }
        else if (y < 0.380f) { out_rgb[0] = 0x54 / 255.0f; out_rgb[1] = 0x5C / 255.0f; out_rgb[2] = 0x6A / 255.0f; }
        else if (y <= 0.440f){ out_rgb[0] = 0x22 / 255.0f; out_rgb[1] = 0xD4 / 255.0f; out_rgb[2] = 0x55 / 255.0f; }
        else if (y < 0.510f) { out_rgb[0] = 0x78 / 255.0f; out_rgb[1] = 0x80 / 255.0f; out_rgb[2] = 0x8E / 255.0f; }
        else if (y <= 0.570f){ out_rgb[0] = 0xFF / 255.0f; out_rgb[1] = 0x6E / 255.0f; out_rgb[2] = 0xB4 / 255.0f; }
        else if (y < 0.680f) { out_rgb[0] = 0x9E / 255.0f; out_rgb[1] = 0xA6 / 255.0f; out_rgb[2] = 0xB2 / 255.0f; }
        else if (y < 0.780f) { out_rgb[0] = 0xC6 / 255.0f; out_rgb[1] = 0xCC / 255.0f; out_rgb[2] = 0xD6 / 255.0f; }
        else if (y < 0.870f) { out_rgb[0] = 0xFF / 255.0f; out_rgb[1] = 0xE0 / 255.0f; out_rgb[2] = 0x20 / 255.0f; }
        else if (y < 0.940f) { out_rgb[0] = 0xFF / 255.0f; out_rgb[1] = 0x88 / 255.0f; out_rgb[2] = 0x11 / 255.0f; }
        else                 { out_rgb[0] = 0xF4 / 255.0f; out_rgb[1] = 0x18 / 255.0f; out_rgb[2] = 0x18 / 255.0f; }
        return;
    }
    if (lut_id == MLUT_BUILTIN_ARRIFC) {
        float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
        if (y < 0.100f) {
            out_rgb[0] = 91.0f / 255.0f;  out_rgb[1] = 0.0f;             out_rgb[2] = 128.0f / 255.0f;
        } else if (y < 0.200f) {
            out_rgb[0] = 0.0f;            out_rgb[1] = 40.0f / 255.0f;   out_rgb[2] = 200.0f / 255.0f;
        } else if (y < 0.300f) {
            out_rgb[0] = 0.0f;            out_rgb[1] = 168.0f / 255.0f;  out_rgb[2] = 232.0f / 255.0f;
        } else if (y >= 0.380f && y <= 0.440f) {
            out_rgb[0] = 34.0f / 255.0f;  out_rgb[1] = 197.0f / 255.0f;  out_rgb[2] = 94.0f / 255.0f;
        } else if (y >= 0.490f && y <= 0.550f) {
            out_rgb[0] = 244.0f / 255.0f; out_rgb[1] = 114.0f / 255.0f;  out_rgb[2] = 182.0f / 255.0f;
        } else if (y >= 0.850f) {
            out_rgb[0] = 239.0f / 255.0f; out_rgb[1] = 32.0f / 255.0f;   out_rgb[2] = 32.0f / 255.0f;
        } else if (y >= 0.780f) {
            out_rgb[0] = 250.0f / 255.0f; out_rgb[1] = 204.0f / 255.0f;  out_rgb[2] = 21.0f / 255.0f;
        } else {
            float gv = clamp01_f(y);
            out_rgb[0] = gv; out_rgb[1] = gv; out_rgb[2] = gv;
        }
        return;
    }

    float rl = slog3_to_lin_f(r); if (rl < 0.0f) rl = 0.0f;
    float gl = slog3_to_lin_f(g); if (gl < 0.0f) gl = 0.0f;
    float bl = slog3_to_lin_f(b); if (bl < 0.0f) bl = 0.0f;

    if (lut_id == MLUT_BUILTIN_ELZONE) {
        float y = 0.2150758f * rl + 0.8850685f * gl - 0.1001443f * bl;
        float y_fb = 0.0722f * bl;
        if (y < y_fb) y = y_fb;
        if (y <= 1.0e-6f) {
            out_rgb[0] = 0.0f; out_rgb[1] = 0.0f; out_rgb[2] = 0.0f;
            return;
        }
        float stops = mlut_fast_log2f(y * (1.0f / 0.18f));
        u32 zone = 14u;
        for (u32 z = 0u; z < 14u; z++) {
            if (stops < ELZ_THRESH[z]) { zone = z; break; }
        }
        out_rgb[0] = ELZ_RGB[zone][0];
        out_rgb[1] = ELZ_RGB[zone][1];
        out_rgb[2] = ELZ_RGB[zone][2];
        return;
    }

    float r7 = 0.0f, g7 = 0.0f, b7 = 0.0f;
    sg3c_to_709_soft_f(rl, gl, bl, &r7, &g7, &b7);

    if (lut_id == MLUT_BUILTIN_KODAK2383) {
        float pr =  1.075f * r7 - 0.045f * g7 - 0.030f * b7;
        float pg = -0.025f * r7 + 1.055f * g7 - 0.030f * b7;
        float pb = -0.045f * r7 - 0.065f * g7 + 1.110f * b7;
        if (pr < 1.0e-5f) pr = 1.0e-5f;
        if (pg < 1.0e-5f) pg = 1.0e-5f;
        if (pb < 1.0e-5f) pb = 1.0e-5f;

        const float k_log10 = 300.0f * 0.301029996f / 1023.0f;
        const float k_off   = 470.0f / 1023.0f;
        const float inv18   = 1.0f / 0.18f;
        float dr = hd_2383_curve_f(k_off + k_log10 * mlut_fast_log2f(pr * inv18));
        float dg = hd_2383_curve_f(k_off + k_log10 * mlut_fast_log2f(pg * inv18));
        float db = hd_2383_curve_f(k_off + k_log10 * mlut_fast_log2f(pb * inv18));

        float y = 0.2126f * dr + 0.7152f * dg + 0.0722f * db;
        float sh = 1.0f - y * 2.5f;
        sh = (sh < 0.0f) ? 0.0f : (sh * y);
        float hi = (y - 0.55f) * (1.0f / 0.45f);
        hi = (hi < 0.0f) ? 0.0f : (hi * (1.0f - y));
        out_rgb[0] = clamp01_f(dr - 0.045f * sh + 0.035f * hi);
        out_rgb[1] = clamp01_f(dg + 0.010f * sh + 0.012f * hi);
        out_rgb[2] = clamp01_f(db + 0.055f * sh - 0.038f * hi);
        return;
    }

    if (lut_id == MLUT_BUILTIN_CLEAN709) {
        float y = 0.212639f * r7 + 0.715169f * g7 + 0.072192f * b7;
        if (y <= 1.0e-7f) {
            out_rgb[0] = 0.0f; out_rgb[1] = 0.0f; out_rgb[2] = 0.0f;
            return;
        }
        float yp = mlut_fast_powf(y, 1.06f);
        float y_tm = yp / (yp + 0.76f);
        float sc = y_tm / y;
        float ds = clamp01_f((y_tm - 0.65f) * (1.0f / 0.35f));
        ds = (ds * ds) * 0.55f;
        float om = 1.0f - ds;
        out_rgb[0] = bt709_oetf_f((r7 * sc) * om + y_tm * ds);
        out_rgb[1] = bt709_oetf_f((g7 * sc) * om + y_tm * ds);
        out_rgb[2] = bt709_oetf_f((b7 * sc) * om + y_tm * ds);
        return;
    }

    /* MLUT_BUILTIN_TRIXBW: High-Contrast Panchromatic B&W Silver Print */
    float y = 0.42f * r7 + 0.48f * g7 + 0.10f * b7;
    if (y <= 1.0e-7f) {
        out_rgb[0] = 0.0f; out_rgb[1] = 0.0f; out_rgb[2] = 0.0f;
        return;
    }
    float yp = mlut_fast_powf(y, 1.55f);
    float v = yp / (yp + 0.24f);
    float bw = clamp01_f(mlut_fast_powf(v, 0.52f) * 1.02f - 0.015f);
    out_rgb[0] = bw; out_rgb[1] = bw; out_rgb[2] = bw;
}

/* Synthesize 48,128 B Sony IPSX hardware binary directly on the 20x20x20 S-Log3 lattice! */
#ifndef HOST_TEST
static
#endif
int mlut_synth_builtin_ipsx(u32 builtin_idx, u8 *out_bin) {
    if (builtin_idx >= MLUT_NBUILTINS_V3 || !out_bin) return 0;

    double d_max = u64_to_f64(0x3febced53ff64c59ULL); /* 0.8689981698283972 */
    double d_min = u64_to_f64(0x3fb7c5f17c5f17c6ULL); /* 0.09286412512218964 */
    float  f_eps = u32_to_f32(0x350637bdu);           /* 5e-7f */

    double b_inv = 1.0 / (d_max - d_min);
    double d10   = 1.0 / b_inv;
    float  s8    = (float)d10;
    float  s10   = (float)d_min;
    float  f19   = 19.0f;

    float knots[20];
    for (u32 k = 0u; k < 20u; k++) {
        float u = ((float)k) / f19;
        knots[k] = mlut_fma_f(u, s8, s10);
    }

    for (u32 r = 0u; r < 20u; r++) {
        float xr = knots[r];
        u32 r_par = (r & 1u) << 2u;
        u32 r_sub = (r >> 1u) * 100u;
        for (u32 g = 0u; g < 20u; g++) {
            float xg = knots[g];
            u32 rg_par = r_par | ((g & 1u) << 1u);
            u32 rg_sub = r_sub + (g >> 1u) * 10u;
            for (u32 b = 0u; b < 20u; b++) {
                float rgb[3];
                eval_builtin_rgb(builtin_idx, xr, xg, knots[b], rgb);
                u32 bank = rg_par | (b & 1u);
                u32 elem = rg_sub + (b >> 1u);
                u32 base_off = bank * 2000u + elem * 2u;
                for (u32 ch = 0u; ch < 3u; ch++) {
                    float val = clamp01_f(rgb[ch]);
                    float s0 = val + f_eps;
                    float qf = (float)mlut_fma_d((double)s0, 8192.0, 0.5);
                    i32 q = (i32)qf;
                    if (q < 0) q = 0;
                    else if (q > 8192) q = 8192;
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

static u32 ipsx_idx_calc(u32 n, float x) {
    u32 nm1 = n - 1u;
    double d = (double)nm1 * (double)x;
    if (d < 0.0) d = 0.0;
    else if (d > 65535.0) d = 65535.0;
    u32 i = (u32)d;
    if (i >= nm1) i = nm1;
    return i;
}

static double ipsx_tetra_interp(
    double d0, double d1, double d2,
    double c000, double c001, double c010, double c011,
    double c100, double c101, double c110, double c111,
    double step)
{
    double t;
    if (d0 >= d1 && d1 >= d2) {
        t = (d0 - d1) * c100;
        t = mlut_fma_d(step - d0, c000, t);
        t = mlut_fma_d(d1 - d2, c110, t);
        t = mlut_fma_d(d2, c111, t);
        return t / step;
    }
    if (d0 >= d2 && d1 < d2) {
        t = (d0 - d2) * c100;
        t = mlut_fma_d(c000, step - d0, t);
        t = mlut_fma_d(d2 - d1, c101, t);
        t = mlut_fma_d(d1, c111, t);
        return t / step;
    }
    if (d0 < d1 && d0 > d2) {
        t = (d0 - d2) * c110;
        t = mlut_fma_d(c000, step - d1, t);
        t = mlut_fma_d(d1 - d0, c010, t);
        t = mlut_fma_d(d2, c111, t);
        return t / step;
    }
    if (d1 > d2 && d0 <= d2) {
        t = (d1 - d2) * c010;
        t = mlut_fma_d(c000, step - d1, t);
        t = mlut_fma_d(d2 - d0, c011, t);
        t = mlut_fma_d(d0, c111, t);
        return t / step;
    }
    if (d0 < d2 && d0 >= d1) {
        t = (d2 - d0) * c001;
        t = mlut_fma_d(c000, step - d2, t);
        t = mlut_fma_d(c101, d0 - d1, t);
        t = mlut_fma_d(d1, c111, t);
        return t / step;
    }
    if (d1 <= d2 && d0 < d1) {
        t = (d2 - d1) * c001;
        t = mlut_fma_d(c000, step - d2, t);
        t = mlut_fma_d(c011, d1 - d0, t);
        t = mlut_fma_d(d0, c111, t);
        return t / step;
    }
    return 0.0;
}

/* Compile B-fastest float32 table [r*N*N + g*N + b][3] (N in {17, 33}) -> exact 48,128 B IPSX binary */
#ifndef HOST_TEST
static
#endif
int mlut_compile_table_to_ipsx_c(u32 n, const float *b_fastest_f32, u8 *out_bin) {
    if (n != 17u && n != 33u) return 0;

    u32 n2 = n * n;
    u32 nm1 = n - 1u;
    double nm1_d = (double)nm1;
    double step  = 1.0 / nm1_d;

    double d_max = u64_to_f64(0x3febced53ff64c59ULL); /* 0.8689981698283972 */
    double d_min = u64_to_f64(0x3fb7c5f17c5f17c6ULL); /* 0.09286412512218964 */
    float  f_eps = u32_to_f32(0x350637bdu);           /* 5e-7f */

    double b_inv = 1.0 / (d_max - d_min);
    double d10   = 1.0 / b_inv;
    float  s8    = (float)d10;
    float  s10   = (float)d_min;
    float  f19   = 19.0f;

    u32    grid_i0[20], grid_i1[20];
    double grid_dx[20];
    for (u32 k = 0u; k < 20u; k++) {
        float u = ((float)k) / f19;
        float x = mlut_fma_f(u, s8, s10);
        u32 i0 = ipsx_idx_calc(n, x);
        u32 i1 = (i0 < nm1) ? (i0 + 1u) : nm1;
        grid_i0[k] = i0;
        grid_i1[k] = i1;
        grid_dx[k] = (double)x - ((double)i0 / nm1_d);
    }

    for (u32 r = 0u; r < 20u; r++) {
        u32 r0 = grid_i0[r], r1 = grid_i1[r];
        double dx = grid_dx[r];
        u32 r0_off = r0 * n2, r1_off = r1 * n2;
        u32 r_par = (r & 1u) << 2u;
        u32 r_sub = (r >> 1u) * 100u;

        for (u32 g = 0u; g < 20u; g++) {
            u32 g0 = grid_i0[g], g1 = grid_i1[g];
            double dy = grid_dx[g];
            u32 rg00 = r0_off + g0 * n;
            u32 rg01 = r0_off + g1 * n;
            u32 rg10 = r1_off + g0 * n;
            u32 rg11 = r1_off + g1 * n;
            u32 rg_par = r_par | ((g & 1u) << 1u);
            u32 rg_sub = r_sub + (g >> 1u) * 10u;

            for (u32 b = 0u; b < 20u; b++) {
                u32 b0 = grid_i0[b], b1 = grid_i1[b];
                double dz = grid_dx[b];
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
                    float val = (float)ipsx_tetra_interp(
                        dx, dy, dz,
                        (double)b_fastest_f32[p000 + ch], (double)b_fastest_f32[p001 + ch],
                        (double)b_fastest_f32[p010 + ch], (double)b_fastest_f32[p011 + ch],
                        (double)b_fastest_f32[p100 + ch], (double)b_fastest_f32[p101 + ch],
                        (double)b_fastest_f32[p110 + ch], (double)b_fastest_f32[p111 + ch],
                        step);
                    if (val > 1.0f) val = 1.0f;
                    else if (val < 0.0f) val = 0.0f;
                    float s0 = val + f_eps;
                    float qf = (float)mlut_fma_d((double)s0, 8192.0, 0.5);
                    i32 q = (i32)qf;
                    if (q < 0) q = 0;
                    else if (q > 0xFFFF) q = 0xFFFF;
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

/* Freestanding decimal float parser for .cube lines */
static int parse_f32_num(const char **pp, float *out) {
    const char *s = *pp;
    while (*s == ' ' || *s == '\t') s++;
    int neg = 0;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') { s++; }

    double val = 0.0;
    int any = 0;
    while (*s >= '0' && *s <= '9') {
        val = val * 10.0 + (double)(*s - '0');
        any = 1;
        s++;
    }
    if (*s == '.') {
        s++;
        double scale = 0.1;
        while (*s >= '0' && *s <= '9') {
            val += (double)(*s - '0') * scale;
            scale *= 0.1;
            any = 1;
            s++;
        }
    }
    if (!any) return 0;

    if (*s == 'e' || *s == 'E') {
        s++;
        int eneg = 0;
        if (*s == '-') { eneg = 1; s++; }
        else if (*s == '+') { s++; }
        int exp = 0;
        while (*s >= '0' && *s <= '9') {
            if (exp < 100) exp = exp * 10 + (*s - '0');
            s++;
        }
        double p10 = 1.0;
        for (int i = 0; i < exp; i++) p10 *= 10.0;
        if (eneg) val /= p10;
        else val *= p10;
    }
    if (neg) val = -val;
    *out = (float)val;
    *pp = s;
    return 1;
}

static int str_starts(const char *s, const char *pfx) {
    while (*pfx) {
        if (*s++ != *pfx++) return 0;
    }
    return 1;
}

/* Parse in-memory .cube buffer -> B-fastest float32 table -> 48,128 B IPSX binary */
#ifndef HOST_TEST
static
#endif
int mlut_parse_and_compile_cube_buf(const u8 *buf, u32 len, float *tmp_tbl, u8 *out_bin, char *title_out, u32 title_cap) {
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
        float rf = 0.0f, gf = 0.0f, bf = 0.0f;
        if (parse_f32_num(&p, &rf) && parse_f32_num(&p, &gf) && parse_f32_num(&p, &bf)) {
            u32 r = got % n;
            u32 rem = got / n;
            u32 g = rem % n;
            u32 b = rem / n;
            u32 dst = (r * n2 + g * n + b) * 3u;
            tmp_tbl[dst + 0u] = rf;
            tmp_tbl[dst + 1u] = gf;
            tmp_tbl[dst + 2u] = bf;
            got++;
        }
    }

    if ((n != 17u && n != 33u) || got != expected) return 0;
    return mlut_compile_table_to_ipsx_c(n, tmp_tbl, out_bin);
}

/* =========================================================================
 * Live Hardware MLUT Activation (DMM Pool 0x62a + PID 0x4155 + SetVfxMlutParam)
 * ========================================================================= */

/* Common hardware push path shared by RAM slots & Zero-USB Built-in Procedural LUTs */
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
    set_ram_prop_volatile(MLUT_PROP_SEL_LUT_ID, sel_val);
    if (ensure_disp_on) {
        set_ram_prop_volatile(MLUT_PROP_DISP_LUT_ID, 1u);
    }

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
    return 1u;
}

/* Activate one of the 5 Zero-USB Built-in Procedural 60fps Hardware 3D MLUTs! */
__attribute__((noinline))
static u32 mlut_activate_builtin(u32 builtin_idx, u32 ensure_disp_on) {
    volatile struct mlut_data *d = DATA();
    if (builtin_idx >= MLUT_NBUILTINS) {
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

    /* Pick highest free hardware user_idx (default 15 = User 16), NEVER touching pool->slots[]! */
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
    u32 mode = MLUT_ROW_BUILTIN_BASE + builtin_idx;
    __atomic_store_n(&d->active_mode, mode, __ATOMIC_RELEASE);
    d->last = mode;
    d->err  = MLUT_ERR_OK;
    d->ok_cnt++;

    char msg[36];
    u32 p = append_str(msg, 0u, sizeof(msg), "MLUT * ");
    (void)append_str(msg, p, sizeof(msg), name);
    u32 accent = (builtin_idx <= MLUT_BUILTIN_ARRIFC) ? MLUT_ACCENT_TEAL : MLUT_ACCENT_GOLD;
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

    /* Release any active built-in binding so RX cave hooks serve pool->slots[slot_idx] */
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
    u32 mode = MLUT_ROW_RAM_BASE + slot_idx;
    __atomic_store_n(&d->active_mode, mode, __ATOMIC_RELEASE);
    d->valid_mask = pool->valid_mask;
    d->last       = mode;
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

    float *tmp_tbl  = (float *)work;
    u8    *file_buf = work + tbl_bytes;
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

/* Hook 1: appFw.so load_user_lut (0x3021228) -> serve active built-in or RAM slot, else stock! */
u32 mlut_hook_load(u32 user_idx, struct appfw_lut_buf *out) {
    volatile struct mlut_data *d = DATA();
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

/* Hook 2: appFw.so lut_remove_bin (0x3021338) -> protect built-in & RAM slots from NAND unlink! */
u32 mlut_hook_exist(u32 user_idx) {
    volatile struct mlut_data *d = DATA();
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

/* Hook 3: appFw.so get_is_bin_lut_table (0x2887b58 ret) -> overlay active built-in & RAM slots as IPSX bin (1)! */
u8 *mlut_hook_isbin(u8 *stock_tbl) {
    volatile struct mlut_data *d = DATA();
    struct mlut_ram_pool *pool = get_pool_existing(d);
    u32 bi_act = __atomic_load_n(&d->builtin_active_id, __ATOMIC_ACQUIRE);
    u32 bi_mask = (bi_act != 0u && d->builtin_hw_idx < MLUT_MAX_SLOTS) ? (1u << d->builtin_hw_idx) : 0u;
    u32 mask = (pool ? pool->valid_mask : 0u) | bi_mask;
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
 * Sony appFw Menu Entrypoints (Leaf 0x059eca18 + Native Rows 2590..2613)
 * + Direct 1-Press Custom Key Cycle Handler (0x0595e098, ev 0x021600b9)
 * ========================================================================= */

/* Pinned at pb_block + 0x40 (.text.1avail): RX cave computes pb_block = *(0x059eca18 + 0xa8) - 0x40! */
__attribute__((section(".text.1avail"), used, noinline))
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
    u32 cur = __atomic_load_n(&d->active_mode, __ATOMIC_ACQUIRE);
    if (cur >= MLUT_NROWS) cur = MLUT_ROW_OFF;
    d->last = cur;
    return cur;
}

/* Leaf +0x80: stage browsed choice (0..23) without side effects while scrolling! */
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

/* Leaf +0x88: ENTER-to-commit (switches Off / S-709 / 5 Built-in 60fps MLUTs / RAM #1..#16 / SD Import) */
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
    /* Explicit user MLUT selection supersedes any active Tier A scope override snapshot */
    __atomic_store_n(&d->scope_peer.override_active, 0u, __ATOMIC_RELEASE);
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
        set_ram_prop_volatile(MLUT_PROP_DISP_LUT_ID, 0u);
        struct mlut_ram_pool *pool = get_pool_existing(d);
        if (pool) pool->active_slot = MLUT_SLOT_NONE;
        __atomic_store_n(&d->active_mode, MLUT_ROW_OFF, __ATOMIC_RELEASE);
        d->last = MLUT_ROW_OFF;
        d->err  = MLUT_ERR_OK;
        d->ok_cnt++;
        mlut_post_toast(d, UX_ACCENT_SLATE, MLUT_TOAST_NORM_MS, "MLUT * OFF (STOCK LOG)");
        ok = 1u;
    } else if (choice == MLUT_ROW_S709) {
        __atomic_store_n(&d->builtin_active_id, 0u, __ATOMIC_RELEASE);
        set_ram_prop_volatile(MLUT_PROP_SEL_LUT_ID, 0u);
        set_ram_prop_volatile(MLUT_PROP_DISP_LUT_ID, 1u);
        struct appfw_set_vfx_mlut_in vfx_in;
        zero_bytes(&vfx_in, sizeof(vfx_in));
        vfx_in.select_lut = 0u; /* Sony built-in S-709 */
        (void)call_mpr_set_vfx_mlut(&vfx_in);
        struct mlut_ram_pool *pool = get_pool_existing(d);
        if (pool) pool->active_slot = MLUT_SLOT_NONE;
        __atomic_store_n(&d->active_mode, MLUT_ROW_S709, __ATOMIC_RELEASE);
        d->last = MLUT_ROW_S709;
        d->err  = MLUT_ERR_OK;
        d->ok_cnt++;
        mlut_post_toast(d, MLUT_ACCENT_CYAN, MLUT_TOAST_NORM_MS, "MLUT * SONY S-709");
        ok = 1u;
    } else if (!runtime_dmm_linked()) {
        __atomic_store_n(&d->active_mode, choice, __ATOMIC_RELEASE);
        d->last = choice;
        d->err  = MLUT_ERR_OK;
        d->ok_cnt++;
        ok = 1u;
    } else if (choice >= MLUT_ROW_BUILTIN_BASE && choice < MLUT_ROW_BUILTIN_BASE + MLUT_NBUILTINS) {
        ok = mlut_activate_builtin(choice - MLUT_ROW_BUILTIN_BASE, 1u);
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
 * Cycles Off -> S-709 -> 5 Built-in 60fps MLUTs -> populated RAM slots -> Off! */
u32 mlut_ck_cycle(void *ctx) {
    (void)ctx;
    volatile struct mlut_data *d = DATA();
    struct mlut_ram_pool *pool = get_pool_existing(d);
    u32 mask = pool ? pool->valid_mask : 0u;
    u32 cur  = __atomic_load_n(&d->active_mode, __ATOMIC_ACQUIRE);

    u32 next = MLUT_ROW_OFF;
    if (cur < MLUT_ROW_BUILTIN_BASE + MLUT_NBUILTINS - 1u) {
        next = cur + 1u;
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
 *   - Atomic 1-time snapshot + clean restore of user's exact prior MLUT/RAM slot/DispLUT!
 * ========================================================================= */
static u32 mlut_push_ipsx_silent(
    volatile struct mlut_data *d,
    u32 hw_user_idx,
    u8 *ipsx_bin,
    const char *lut_name,
    u32 disp_lut_target)
{
    u32 dmm_handle = 0u;
    if (!ensure_dmm_ready(&dmm_handle)) return 0u;

    struct appfw_lut_buf lbuf;
    lbuf.size = MLUT_IPSX_BIN_SIZE;
    lbuf.pad  = 0u;
    lbuf.ptr  = ipsx_bin;
    if (!call_lut_copy_to_dmm(&lbuf)) return 0u;

    u32 sel_val = 3u + hw_user_idx;
    set_ram_prop_volatile(MLUT_PROP_SEL_LUT_ID, sel_val);
    set_ram_prop_volatile(MLUT_PROP_DISP_LUT_ID, disp_lut_target ? 1u : 0u);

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
    return (ipc_err == 0u) ? 1u : 0u;
}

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
        if (!valid_id || read_sysmode() != 3u) {
            d->scope_peer.enter_fail_cnt++;
        } else if (read_log_shoot_val() == 0u) {
            d->scope_peer.log_guard_blocks++;
        } else if (read_embed_lut_val() != 0u) {
            /* HARD SAFETY GUARD: NEVER engage scope MLUT while Embed LUT File is ON! */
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
                        d->scope_peer.saved_active_mode = __atomic_load_n(&d->active_mode, __ATOMIC_ACQUIRE);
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

                    if (mlut_push_ipsx_silent(d, hw_idx, buf, BUILTIN_NAMES[builtin_id], 1u)) {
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
            } else if (s_bi >= 1u && s_bi <= MLUT_NBUILTINS) {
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
                set_ram_prop_volatile(MLUT_PROP_SEL_LUT_ID, s_sel);
                set_ram_prop_volatile(MLUT_PROP_DISP_LUT_ID, s_disp);
                if (s_mode == MLUT_ROW_S709 || s_sel <= 2u) {
                    struct appfw_set_vfx_mlut_in vfx_in;
                    zero_bytes(&vfx_in, sizeof(vfx_in));
                    vfx_in.select_lut = (s_mode == MLUT_ROW_S709) ? 0u : s_sel;
                    (void)call_mpr_set_vfx_mlut(&vfx_in);
                }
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
