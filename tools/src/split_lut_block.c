/*
 * split_lut_block.c — Wave 49E Live Split-Screen 50/50 LUT / Film Look Compare (`split_lut_c2_v1`)
 *                     Freestanding PIC AArch64 Control & Capture Block (Levels 36/37/38)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Strictly compiled with `-mgeneral-regs-only -mcpu=cortex_a53-fp_armv8-neon -mno-implicit-float`
 * (0 FP/SIMD registers, 0 ADRP, 0 ARMv8.1 LSE, 0 R_AARCH64_ABS64, 0 NVRAM, 0 NAND, 0 B RX cave!).
 * All Cortex-A53 integer NEON trilinear 20^3 LUT + YUV->RGB + Porter-Duff HUD-underlay math
 * lives in its own dedicated TU (`tools/src/split_lut_neon.c`).
 */
#include "split_lut_core.h"

struct split_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "split_lut_pool.h"
#else
#ifndef SPLIT_NLABELS
#define SPLIT_NLABELS 6u
static const u32 SPLIT_ALIASES[SPLIT_NROWS] = { 2474u, 2475u, 2476u, 2477u };
#endif
#endif
#include "ux_toast_bus.h"
#include "natv_card_bus.h"
#include "scope_dmm_yield.h"

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*gperm_finish_t)(void);
typedef u32   (*is_dirty_t)(void);
typedef void  (*preswap_t)(void);
typedef void  (*drain_wgt_t)(void *gfxeng);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#endif
static const volatile struct split_lut_hdr H = {
    SPLIT_MAGIC, SPLIT_VERSION,
    0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u
};

#define APPFW_FN(type, addr)   ((type)(H.base + (addr)))
#define DATA()                 ((volatile struct split_lut_data *)H.data)
#define DMB_ISH()              __asm__ volatile("dmb ish" ::: "memory")
#define DSB_SY()               __asm__ volatile("dsb sy"  ::: "memory")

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

static void sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)sc2(101 /* SYS_nanosleep */, (long)&ts, 0);
}

static u64 monotonic_ms(void) {
    struct { long sec; long nsec; } ts;
    if (sc2(113 /* SYS_clock_gettime */, 1 /* CLOCK_MONOTONIC */, (long)&ts) != 0L) return 0ULL;
    return (u64)ts.sec * 1000ULL + (u64)(ts.nsec / 1000000L);
}
#else
extern struct split_lut_data g_host_split_data;
#define DATA()    (&g_host_split_data)
#define DMB_ISH() do {} while (0)
#define DSB_SY()  do {} while (0)

extern u32   host_sysmode(void);
extern u32   host_top_sid(void);
extern u32   host_rec_status(void);
extern u32   host_log_shoot(void);
extern u32   host_disp_lut(void);
extern u32   host_scope_mode(void);
extern u32   host_og_mode(void);
extern u32   host_ff60_mode(void);
extern u64   host_monotonic_ms(void);
extern void  host_sleep_ms(u32 ms);
extern u32   host_label_make(void);
extern void  host_request_redraw(void);
extern int   host_spawn_worker(void *(*fn)(void *));
extern void *host_alloc_scratch(void);
extern void  host_free_scratch(void *p);
extern int   host_probe_mltr_lut(const u8 **out_ipsx, u32 *out_kind, char out_tag[8]);
extern void  host_emit_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg);
extern void  host_clear_pill(void);
extern int   host_read_panel_touch(u32 *out_down, i32 *out_x, i32 *out_y);
extern int   host_ops_attach(volatile struct split_lut_data *d);
extern void  host_ops_detach(volatile struct split_lut_data *d);
extern u32   host_prev_is_dirty(void);
extern void  host_prev_preswap(void);
extern u32   host_gfxeng_has_partial(void);
extern void  host_gfxeng_prepare_full(u32 stock_dirty);
extern u32   host_gfxeng_was_full_clear(void);
extern int   host_get_offbitmap(void **virt, u32 *w, u32 *h, u32 *rowpx, u32 *fmt);
extern int   host_dmm_open(u32 size);
extern void  host_dmm_close(void);
extern int   host_cp_read_ro(u32 cp_addr, u8 *dst, u32 len);
extern int   host_devmem_read_ro(u64 phys, u8 *dst, u32 len);

static void sleep_ms(u32 ms) { host_sleep_ms(ms); }
static u64  monotonic_ms(void) { return host_monotonic_ms(); }
#endif

typedef u64 split_u64_a __attribute__((aligned(1), may_alias));

/* Scalar 64-bit aligned copy inside general-regs-only TU (0 FP/SIMD regs!) */
static void split_copy_bytes(u8 *dst, const u8 *src, u32 len) {
    u32 i = 0u;
    for (; i + 8u <= len; i += 8u) {
        *(split_u64_a *)(dst + i) = *(const split_u64_a *)(src + i);
    }
    for (; i < len; i++) dst[i] = src[i];
}

static void split_copy_tag(volatile char dst[8], const char *src) {
    u32 i = 0u;
    if (src) {
        while (i < 7u && src[i] != '\0') { dst[i] = src[i]; i++; }
    }
    dst[i] = '\0';
}

/* =========================================================================
 * Ver. 2.01 Platform Inspection, Prologue Guards & Peer Discovery
 * ========================================================================= */

#ifndef HOST_TEST
__attribute__((noinline))
static int split_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != exp[k]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static void *split_safe_dlsym(const char *sym) {
    if (!split_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static u32 read_guarded_u32(u64 fn_off, const u32 *exp, u64 ram_off, u32 fb) {
    if (!split_prologue_ok(H.base, fn_off, exp, 5u)) return fb;
    return __atomic_load_n((const volatile u32 *)(H.base + ram_off), __ATOMIC_ACQUIRE);
}

static u64 resolve_libobj_base(volatile struct split_lut_data *d) {
    u64 lb = __atomic_load_n(&d->libobj_base, __ATOMIC_ACQUIRE);
    if (lb >= 0x10000ULL) return lb;
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    u64 a = (u64)split_safe_dlsym(s_inst);
    if (a < LIBOBJ_INST + 0x10000ULL) return 0ULL;
    lb = a - LIBOBJ_INST;
    if ((lb & 0xFFFULL) != 0ULL) return 0ULL;
    if (!split_prologue_ok(lb, LIBOBJ_INST, G_INST, 7u)) return 0ULL;
    __atomic_store_n(&d->libobj_base, lb, __ATOMIC_RELEASE);
    return lb;
}

static u64 resolve_valid_gfxeng(volatile struct split_lut_data *d) {
    u64 lb = __atomic_load_n(&d->libobj_base, __ATOMIC_ACQUIRE);
    if (lb < 0x10000ULL) return 0ULL;
    if (!split_prologue_ok(lb, LIBOBJ_GFXENG_INST, G_GFXENG_INST, 4u)) return 0ULL;
    if (!split_prologue_ok(lb, LIBOBJ_DRAIN_WGT, G_DRAIN_WGT, 8u)) return 0ULL;
    u64 gx = *(const volatile u64 *)(lb + LIBOBJ_GFXENG_PTR);
    return (gx >= 0x10000ULL) ? gx : 0ULL;
}
#endif

static u32 read_sysmode(void) {
#ifndef HOST_TEST
    if (H.base < 0x10000ULL) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
#else
    return host_sysmode();
#endif
}

static u32 read_top_sid(void) {
#ifndef HOST_TEST
    if (!split_prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR, 8u) ||
        !split_prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    return split_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
#else
    return host_top_sid();
#endif
}

static u32 read_rec_status_raw(void) {
#ifndef HOST_TEST
    return read_guarded_u32(APPFW_REC_STATUS_FN, G_REC_STATUS, APPFW_REC_STATUS_OFF, 0u);
#else
    return host_rec_status();
#endif
}

static u32 is_rec_transition(void) {
    /* Ver. 2.01 0x048b1778 on rec_status_procam (0x07E54C38): 0/3/4=Standby, 1=REC Start, 2=REC Active. */
    u32 rst = read_rec_status_raw();
    return (rst == 1u) ? 1u : 0u;
}

/* Lock-free read-only Ver. 2.01 capacitive touchscreen slot poll:
 *   - Reads Sony's own appFw RW touch slot array (0x05F64738, GOT-verified @ 0x05B860C8,
 *     16 slots x 0x14 B: +0x04 raw_w2, +0x08 raw_w3, +0x10 is_down) and applies the exact
 *     0x01797438 vari-angle orient/flip transform.
 *   - 0 FDs, 0 RX caves, 0 exclusive grab -> Sony Touch AF & menus are NEVER hijacked! */
static int read_panel_touch_ro(u32 *out_down, i32 *out_x, i32 *out_y) {
    *out_down = 0u;
    *out_x = 0;
    *out_y = 0;
#ifndef HOST_TEST
    if (H.base < 0x10000ULL) return 0;
    if (!split_prologue_ok(H.base, APPFW_TOUCH_MOVE_FN, G_TOUCH_MOVE, 6u) ||
        !split_prologue_ok(H.base, APPFW_TOUCH_REL_FN,  G_TOUCH_REL,  6u)) {
        return 0;
    }
    u64 got_tbl = *(const volatile u64 *)(H.base + APPFW_TOUCH_TBL_GOT);
    u64 exp_tbl = H.base + APPFW_TOUCH_TBL_OFF;
    if (got_tbl != exp_tbl) return 0;

    u32 orient = read_guarded_u32(APPFW_GETTER_TOUCH_ORIENT, G_TOUCH_ORIENT, APPFW_TOUCH_ORIENT_OFF, 0u);
    u32 mflip  = read_guarded_u32(APPFW_GETTER_MON_FLIP,     G_MON_FLIP,     APPFW_MON_FLIP_OFF,     0u);
    u32 flip   = (mflip == 4u) ? 1u : 0u;

    for (u32 s = 0u; s < 16u; s++) {
        u64 slot = exp_tbl + (u64)s * 0x14ULL;
        if (__atomic_load_n((const volatile u8 *)(slot + 0x10ULL), __ATOMIC_ACQUIRE) != 0u) {
            i32 rw2 = (i32)__atomic_load_n((const volatile u32 *)(slot + 0x04ULL), __ATOMIC_RELAXED);
            i32 rw3 = (i32)__atomic_load_n((const volatile u32 *)(slot + 0x08ULL), __ATOMIC_RELAXED);
            if (__atomic_load_n((const volatile u8 *)(slot + 0x10ULL), __ATOMIC_ACQUIRE) == 0u) {
                continue;
            }
            split_transform_panel_xy(rw2, rw3, orient, flip, out_x, out_y);
            *out_down = 1u;
            return 1;
        }
    }
    return 1;
#else
    return host_read_panel_touch(out_down, out_x, out_y);
#endif
}

static u32 read_log_shoot(void) {
#ifndef HOST_TEST
    return read_guarded_u32(APPFW_LOG_SHOOT_FN, G_LOG_SHOOT, APPFW_LOG_SHOOT_OFF, 0u);
#else
    return host_log_shoot();
#endif
}

/* Ver. 2.01 VAL_setting_apply_lut: 0 = APPLY_LUT_ON, 1 = APPLY_LUT_OFF (fail-closed returns 1 = OFF) */
static u32 read_disp_lut(void) {
#ifndef HOST_TEST
    return read_guarded_u32(APPFW_DISP_LUT_FN, G_DISP_LUT, APPFW_DISP_LUT_OFF, MLUT_DISP_LUT_OFF);
#else
    return host_disp_lut();
#endif
}

static u32 probe_peer_scope_info(volatile struct scope_dmm_yield_ctrl **out_yc) {
    if (out_yc) *out_yc = 0;
#ifndef HOST_TEST
    if (H.base < 0x10000ULL) return 0u;
    u64 av = *(const volatile u64 *)(H.base + SPLIT_PEER_SCOPE_LEAF_VA + 0xA8ULL);
    if (av < 0x10050ULL || (av & 0xFFFULL) != 0x50ULL) return 0u;
    u64 blk = av - 0x50ULL;
    if (*(const volatile u32 *)blk != SPLIT_PEER_SCOPE_MAGIC) return 0u;
    u64 st = *(const volatile u64 *)(blk + 0x10ULL);
    if (st < 0x10000ULL || (st & 0xFFFULL) != 0ULL) return 0u;
    if (out_yc) {
        volatile struct scope_dmm_yield_ctrl *yc = (volatile struct scope_dmm_yield_ctrl *)(st + SCOPE_DMM_YIELD_OFF);
        if (__atomic_load_n(&yc->magic, __ATOMIC_ACQUIRE) == SCOPE_DMM_YIELD_MAGIC && yc->version == SCOPE_DMM_YIELD_VERSION) {
            *out_yc = yc;
        }
    }
    return __atomic_load_n((const volatile u32 *)(st + 0x18ULL), __ATOMIC_ACQUIRE);
#else
    return host_scope_mode();
#endif
}

static u32 probe_peer_og_mode(void) {
#ifndef HOST_TEST
    if (H.base < 0x10000ULL) return 0xFFu;
    u64 av = *(const volatile u64 *)(H.base + SPLIT_PEER_OG_LEAF_VA + 0xA8ULL);
    if (av < 0x10040ULL || ((av - 0x40ULL) & 0xFFFULL) != 0ULL) return 0xFFu;
    u64 blk = av - 0x40ULL;
    u32 mg = *(const volatile u32 *)blk;
    if (mg != SPLIT_PEER_OG_NTSC && mg != SPLIT_PEER_OG_PAL) return 0xFFu;
    u64 dp = *(const volatile u64 *)(blk + 0x10ULL);
    if (dp < 0x10000ULL) return 0xFFu;
    /* Prefer verified CP register cache cp_raw (+0x38 = 0x4F470000..06), then last_target (+0x24) after commit;
     * otherwise return 0xFFu so live CP DMA read (d->cp_og_mode @ 0x00115780) is authoritative! */
    u32 cp_raw = __atomic_load_n((const volatile u32 *)(dp + 0x38u), __ATOMIC_ACQUIRE);
    if ((cp_raw & 0xFFFFFF00u) == 0x4F470000u && (cp_raw & 0xFFu) <= 6u) {
        return cp_raw & 0xFFu;
    }
    if (__atomic_load_n((const volatile u32 *)(dp + 0x08u), __ATOMIC_ACQUIRE) != 0u) {
        u32 lt = __atomic_load_n((const volatile u32 *)(dp + 0x24u), __ATOMIC_ACQUIRE);
        if (lt <= 6u) return lt;
    }
    return 0xFFu;
#else
    return host_og_mode();
#endif
}

static u32 probe_peer_ff60p_mode(void) {
#ifndef HOST_TEST
    if (H.base < 0x10000ULL) return 0u;
    u64 av = *(const volatile u64 *)(H.base + SPLIT_PEER_FF60_LEAF_VA + 0xA8ULL);
    if (av < 0x10040ULL || ((av - 0x40ULL) & 0xFFFULL) != 0ULL) return 0u;
    u64 blk = av - 0x40ULL;
    if (*(const volatile u32 *)blk != SPLIT_PEER_FF60_MAGIC) return 0u;
    u64 dp = *(const volatile u64 *)(blk + 0x10ULL);
    if (dp < 0x10000ULL) return 0u;
    /* ff60p_menu struct data: cur_mode is at +0x24 (0=Off, 1=16:9, 2=3:2 OG, 3=2.4:1). */
    u32 m = __atomic_load_n((const volatile u32 *)(dp + 0x24u), __ATOMIC_ACQUIRE);
    return (m <= 3u) ? m : 0u;
#else
    return host_ff60_mode();
#endif
}

/*
 * Lock-free MLTR Peer Discovery (mlut_ram_c2_v1 @ leaf 0x059ECA18):
 * Priority: 1. ext_peer ('MLTX') -> 2. active built-in (builtin_ptr) -> 3. RAM pool slot (pool->slots[active_slot]).
 * Returns 1 if a live 48,000 B IPSX 20^3 table was found, 0 if no Monitor LUT is active!
 */
static int probe_mltr_active_lut(const u8 **out_ipsx, u32 *out_kind, char out_tag[8]) {
    *out_ipsx = 0;
    *out_kind = SPLIT_LUT_SRC_FALLBACK_2383;
    out_tag[0] = 'L'; out_tag[1] = 'U'; out_tag[2] = 'T'; out_tag[3] = '\0';
#ifndef HOST_TEST
    if (H.base < 0x10000ULL) return 0;
    u64 av = *(const volatile u64 *)(H.base + SPLIT_MLUT_LEAF_VA + 0xA8ULL);
    if (av < 0x10040ULL || ((av - 0x40ULL) & 0xFFFULL) != 0ULL) return 0;
    u64 blk = av - 0x40ULL;
    const volatile struct mlut_hdr *mh = (const volatile struct mlut_hdr *)blk;
    if (mh->magic != MLUT_HDR_MAGIC || mh->version != MLUT_ABI_VERSION || mh->base != H.base) return 0;
    u64 dp = mh->data;
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0;
    const volatile struct mlut_data *md = (const volatile struct mlut_data *)dp;

    /* 1. External peer LUT (MLTX, e.g. melanin_tone_c2_v1) */
    if (md->ext_peer.magic == MLUT_EXT_PEER_MAGIC &&
        __atomic_load_n(&md->ext_peer.active, __ATOMIC_ACQUIRE) != 0u) {
        u64 ep = __atomic_load_n(&md->ext_peer.ipsx_ptr, __ATOMIC_ACQUIRE);
        if (ep >= 0x10000ULL) {
            *out_ipsx = (const u8 *)ep;
            *out_kind = SPLIT_LUT_SRC_MLTR_EXT;
            out_tag[0] = 'E'; out_tag[1] = 'X'; out_tag[2] = 'T'; out_tag[3] = '\0';
            return 1;
        }
    }

    /* 2. Active procedural built-in LUT (1..11) */
    u32 bi_id = __atomic_load_n(&md->builtin_active_id, __ATOMIC_ACQUIRE);
    u64 bi_p  = __atomic_load_n(&md->builtin_ptr, __ATOMIC_ACQUIRE);
    if (bi_id >= 1u && bi_id <= MLUT_NBUILTINS_V4 && bi_p >= 0x10000ULL) {
        static const char bi_tags[12][6] = {
            "LUT", "ELZ", "AFC", "2383", "R709", "TRIX",
            "IRE", "RED", "D55", "3513", "800T", "MONO",
        };
        *out_ipsx = (const u8 *)bi_p;
        *out_kind = SPLIT_LUT_SRC_MLTR_BUILTIN;
        for (u32 i = 0u; i < 6u; i++) out_tag[i] = bi_tags[bi_id][i];
        return 1;
    }

    /* 3. Active USB/SD .cube RAM pool slot (0..15) */
    u64 pp = __atomic_load_n(&md->pool_ptr, __ATOMIC_ACQUIRE);
    if (pp >= 0x10000ULL && (pp & 0xFFFULL) == 0ULL) {
        const volatile struct mlut_ram_pool *pool = (const volatile struct mlut_ram_pool *)pp;
        if (pool->magic == MLUT_POOL_MAGIC && pool->version == MLUT_ABI_VERSION) {
            u32 sl = __atomic_load_n(&pool->active_slot, __ATOMIC_ACQUIRE);
            u32 vm = __atomic_load_n(&pool->valid_mask, __ATOMIC_ACQUIRE);
            if (sl < MLUT_MAX_SLOTS && ((vm >> sl) & 1u) != 0u) {
                *out_ipsx = (const u8 *)&pool->slots[sl][0];
                *out_kind = SPLIT_LUT_SRC_MLTR_RAM;
                out_tag[0] = 'L'; out_tag[1] = 'U'; out_tag[2] = 'T';
                if (sl + 1u >= 10u) {
                    out_tag[3] = '1';
                    out_tag[4] = (char)('0' + ((sl + 1u) - 10u));
                    out_tag[5] = '\0';
                } else {
                    out_tag[3] = (char)('0' + (sl + 1u));
                    out_tag[4] = '\0';
                }
                return 1;
            }
        }
    }
    return 0;
#else
    return host_probe_mltr_lut(out_ipsx, out_kind, out_tag);
#endif
}

/* =========================================================================
 * UI Redraw Wakeup, UXMB Toast & NATV Corner Pill (`src_id = 63u`)
 * ========================================================================= */

static void request_appfw_redraw(void) {
    volatile struct split_lut_data *d = DATA();
#ifndef HOST_TEST
    u64 gx = resolve_valid_gfxeng(d);
    if (gx) __atomic_store_n((volatile u8 *)(gx + 0x32aULL), 0u, __ATOMIC_RELEASE);
    if (!split_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 0u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->wakeup_calls++;
            return;
        }
    }
#else
    host_request_redraw();
    d->wakeup_calls++;
#endif
}

static void split_emit_toast(u32 prio, u32 accent, const char *msg) {
#ifndef HOST_TEST
    (void)ux_post_toast(H.base, SPLIT_UX_SRC_ID, prio, accent,
                        SPLIT_TOAST_MS,
                        UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
#else
    host_emit_toast(prio, accent, SPLIT_TOAST_MS, msg);
#endif
}

/* Native minimal HUD: NEVER publish bulky floating NATV corner pills; clear slot for hygiene! */
static void split_clear_natv_pill(void) {
#ifndef HOST_TEST
    volatile struct natv_bus *bus = natv_discover_bus(H.base);
    if (!bus) return;
    (void)natv_clear_pill(bus, SPLIT_NATV_SRC_ID);
#else
    host_clear_pill();
#endif
}

/* =========================================================================
 * Runtime Label Seeder (`mktext` for Container + Leaf + 4 Dead-Pool Rows)
 * ========================================================================= */

#ifndef HOST_TEST
__attribute__((noinline))
static u32 label_make(void) {
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct split_lut_data *d = DATA();
    u64 lb = resolve_libobj_base(d);
    if (lb < 0x10000ULL) return 2u;
    if (!split_prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = (impl >= 0x10000ULL) ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (table < 0x10000ULL) return 3u;

    for (u32 k = 0u; k < SPLIT_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + SPLIT_LABELS[k].va_a);
        if (!(va == SPLIT_LABELS[k].exp_a || (va >> 24u) == 1u)) return 4u;
        if (SPLIT_LABELS[k].va_b) {
            u32 vb = *(const volatile u32 *)(H.base + SPLIT_LABELS[k].va_b);
            if (!(vb == SPLIT_LABELS[k].exp_b || (vb >> 24u) == 1u)) return 4u;
        }
    }

    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 k = 0u; k < SPLIT_NLABELS && code == 1u; k++) {
        int id = ((mktext_t)(lb + LIBOBJ_MKTEXT))((void *)table, SPLIT_LABELS[k].text, (void *)&d->rec[2u * k]);
        if (id == -1 || ((u32)id >> 24u) != 1u) { code = 3u; break; }
        if (k == 1u) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + SPLIT_LABELS[k].va_a)) != 4) code = 5u;
        if (code == 1u && SPLIT_LABELS[k].va_b) {
            if (sc4(68, fd, (long)&v, 4, (long)(H.base + SPLIT_LABELS[k].va_b)) != 4) code = 5u;
        }
    }
    (void)sc1(57, fd);
    return code;
}
#else
static u32 label_make(void) { return host_label_make(); }
#endif

static void ensure_labels(void) {
    volatile struct split_lut_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (__atomic_compare_exchange_n(&d->label, &exp, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 res = label_make();
        __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
    }
}

/* =========================================================================
 * Dynamic libObj.so Runtime RW `ops[+0x20]` & `ops[+0xC8]` Hook Chaining
 *   - 0 static libObj patches at L37 load -> 0 collisions with scope_osd / xpan_stills!
 *   - Attached ONLY while mode != Off; CAS-restored cleanly on Off (post-wipe) & L38 Put-Back!
 * ========================================================================= */

static int split_ops_attach(volatile struct split_lut_data *d) {
    if (__atomic_load_n(&d->ops_hooked, __ATOMIC_ACQUIRE) != 0u) return 1;
#ifndef HOST_TEST
    u64 lb = resolve_libobj_base(d);
    if (lb < 0x10000ULL) return 0;
    if (!split_prologue_ok(lb, LIBOBJ_GPERM_FINISH, G_GPERM, 4u)) return 0;
    if (!split_prologue_ok(lb, LIBOBJ_GFXENG_INST, G_GFXENG_INST, 4u)) return 0;
    if (!split_prologue_ok(lb, LIBOBJ_DRAIN_WGT, G_DRAIN_WGT, 8u)) return 0;
    if (H.e_is_dirty == 0u || H.e_preswap == 0u) return 0;
    u64 ops = *(const volatile u64 *)(lb + LIBOBJ_OPS_PTR);
    if (ops < 0x10000ULL) return 0;

    u64 our_dirty   = (u64)&H + (u64)H.e_is_dirty;
    u64 our_preswap = (u64)&H + (u64)H.e_preswap;
    volatile u64 *slot_dirty   = (volatile u64 *)(ops + 0x20ULL);
    volatile u64 *slot_preswap = (volatile u64 *)(ops + 0xC8ULL);

    u64 cur_d = __atomic_load_n(slot_dirty, __ATOMIC_ACQUIRE);
    u64 cur_p = __atomic_load_n(slot_preswap, __ATOMIC_ACQUIRE);
    if (cur_d < 0x10000ULL || cur_p < 0x10000ULL) return 0;

    if (cur_d != our_dirty) {
        __atomic_store_n(&d->prev_is_dirty, cur_d, __ATOMIC_RELEASE);
        if (!__atomic_compare_exchange_n(slot_dirty, &cur_d, our_dirty, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return 0;
        }
    }
    if (cur_p != our_preswap) {
        __atomic_store_n(&d->prev_preswap, cur_p, __ATOMIC_RELEASE);
        if (!__atomic_compare_exchange_n(slot_preswap, &cur_p, our_preswap, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            /* Roll back slot_dirty if preswap CAS failed */
            u64 tmp = our_dirty;
            (void)__atomic_compare_exchange_n(slot_dirty, &tmp, d->prev_is_dirty, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
            return 0;
        }
    }
    d->ops_ptr = ops;
    __atomic_store_n(&d->ops_hooked, 1u, __ATOMIC_RELEASE);
    return 1;
#else
    return host_ops_attach(d);
#endif
}

static void split_ops_detach(volatile struct split_lut_data *d) {
    if (__atomic_load_n(&d->ops_hooked, __ATOMIC_ACQUIRE) == 0u) return;
#ifndef HOST_TEST
    u64 ops = d->ops_ptr;
    if (ops >= 0x10000ULL) {
        u64 our_dirty   = (u64)&H + (u64)H.e_is_dirty;
        u64 our_preswap = (u64)&H + (u64)H.e_preswap;
        volatile u64 *slot_dirty   = (volatile u64 *)(ops + 0x20ULL);
        volatile u64 *slot_preswap = (volatile u64 *)(ops + 0xC8ULL);
        if (d->prev_preswap >= 0x10000ULL) {
            u64 exp = our_preswap;
            (void)__atomic_compare_exchange_n(slot_preswap, &exp, d->prev_preswap, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
        }
        if (d->prev_is_dirty >= 0x10000ULL) {
            u64 exp = our_dirty;
            (void)__atomic_compare_exchange_n(slot_dirty, &exp, d->prev_is_dirty, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
        }
    }
    __atomic_store_n(&d->ops_hooked, 0u, __ATOMIC_RELEASE);
#else
    host_ops_detach(d);
#endif
}

/* =========================================================================
 * Lazy Anonymous Scratch Memory (mmap_live == 0 whenever Off or L38!)
 * ========================================================================= */

static struct split_lut_scratch *alloc_scratch_anon(volatile struct split_lut_data *d) {
#ifndef HOST_TEST
    long m = sc6(222 /* SYS_mmap */, 0, (long)SPLIT_SCRATCH_MMAP_BYTES,
                 3 /* PROT_READ|PROT_WRITE */, 0x22 /* MAP_PRIVATE|MAP_ANONYMOUS */, -1, 0);
    if ((m & 0xFFFLL) != 0L || (u64)m >= 0xFFFFFFFFFFFFF000ULL) return (struct split_lut_scratch *)0;
    struct split_lut_scratch *sc = (struct split_lut_scratch *)m;
#else
    struct split_lut_scratch *sc = (struct split_lut_scratch *)host_alloc_scratch();
    if (!sc) return (struct split_lut_scratch *)0;
#endif
    __atomic_store_n(&d->mmap_live, 1u, __ATOMIC_RELEASE);
    return sc;
}

static void free_scratch_anon(volatile struct split_lut_data *d, struct split_lut_scratch *sc) {
    if (!sc) return;
#ifndef HOST_TEST
    (void)sc2(215 /* SYS_munmap */, (long)sc, (long)SPLIT_SCRATCH_MMAP_BYTES);
#else
    host_free_scratch(sc);
#endif
    __atomic_store_n(&d->mmap_live, 0u, __ATOMIC_RELEASE);
}

/* =========================================================================
 * 100% Read-Only DMA (`dir == 0`) PRC L1 Live Viewfinder Capture Worker
 * ========================================================================= */

struct split_worker_io {
    u32 dmm_size;
#ifndef HOST_TEST
    alloc_t   alloc;
    free_t    dfree;
    xfer_t    xfer;
    long      devmem_fd;
    u32       dmm_handle;
    u64       dmm_phys;
    u64       dmm_map_base;
    u64       dmm_map_len;
    const u8 *dmm_buf;
#else
    int       dmm_held;
#endif
};

static void split_dmm_release(struct split_worker_io *io) {
    io->dmm_size = 0u;
#ifndef HOST_TEST
    if (io->dmm_map_base) {
        (void)sc2(215, (long)io->dmm_map_base, (long)io->dmm_map_len);
        io->dmm_map_base = 0ULL; io->dmm_map_len = 0ULL; io->dmm_buf = 0;
    }
    if (io->dmm_phys && io->dfree) {
        (void)io->dfree(io->dmm_handle);
        io->dmm_phys = 0ULL; io->dmm_handle = 0u;
    }
#else
    if (io->dmm_held) { host_dmm_close(); io->dmm_held = 0; }
#endif
}

static int split_dmm_acquire(volatile struct split_lut_data *d, struct split_worker_io *io) {
    if (io->dmm_size >= SPLIT_DMM_FAST_SIZE) return 1;
    split_dmm_release(io);
    u32 try_sz[2] = { SPLIT_DMM_FAST_SIZE, SPLIT_DMM_SAFE_SIZE };
#ifndef HOST_TEST
    if (!io->alloc || !io->dfree || io->devmem_fd < 0) return 0;
    for (u32 k = 0u; k < 2u; k++) {
        u32 req = try_sz[k];
        u32 hdl = 0u;
        u64 phys = io->alloc(req, &hdl);
        if (!phys || (phys & 0x3fULL) != 0ULL || phys < SPLIT_RAM_LO || phys + req > SPLIT_RAM_HI) {
            if (phys) (void)io->dfree(hdl);
            continue;
        }
        u64 lead = phys & 0xFFFULL;
        u64 mlen = (lead + req + 0xFFFULL) & ~0xFFFULL;
        long m = sc6(222, 0, (long)mlen, 1 /* PROT_READ */, 1 /* MAP_SHARED */, io->devmem_fd, (long)(phys - lead));
        if ((m & 0xFFFLL) != 0L || (u64)m >= 0xFFFFFFFFFFFFF000ULL) {
            (void)io->dfree(hdl);
            continue;
        }
        io->dmm_size = req; io->dmm_handle = hdl; io->dmm_phys = phys;
        io->dmm_map_base = (u64)m; io->dmm_map_len = mlen; io->dmm_buf = (const u8 *)((u64)m + lead);
        if (req >= SPLIT_DMM_FAST_SIZE) d->dmm_fast_used++; else d->dmm_fallback_used++;
        return 1;
    }
    d->dmm_fail++;
    return 0;
#else
    for (u32 k = 0u; k < 2u; k++) {
        if (host_dmm_open(try_sz[k]) == 0) {
            io->dmm_held = 1; io->dmm_size = try_sz[k];
            if (try_sz[k] >= SPLIT_DMM_FAST_SIZE) d->dmm_fast_used++; else d->dmm_fallback_used++;
            return 1;
        }
    }
    d->dmm_fail++;
    return 0;
#endif
}

__attribute__((noinline))
static int split_cp_read_ro(struct split_worker_io *io, u32 cp_addr, u8 *dst, u32 len) {
    u32 cap = io->dmm_size ? io->dmm_size : SPLIT_DMM_SAFE_SIZE;
    if (!dst || len == 0u || len > cap || (cp_addr & 0x3fu) || (len & 0x3fu)) return 0;
#ifndef HOST_TEST
    if (!io->xfer || !io->dmm_buf || !io->dmm_phys) return 0;
    /* HARD INVARIANT: direction 0 ONLY (100% READ-ONLY DMA)! */
    if (io->xfer(0u, (u64)cp_addr, io->dmm_phys, len) != 0u) return 0;
    split_copy_bytes(dst, io->dmm_buf, len);
    return 1;
#else
    (void)io;
    return (host_cp_read_ro(cp_addr, dst, len) == 0) ? 1 : 0;
#endif
}

__attribute__((noinline))
static int split_prc_read_chunk_ro(struct split_worker_io *io, const struct split_prc_desc *pd,
                                   u64 rel_off, u8 *dst, u32 len) {
    u32 cap = io->dmm_size ? io->dmm_size : SPLIT_DMM_SAFE_SIZE;
    if (!pd || !dst || len == 0u || len > cap) return 0;
    u64 phys = pd->y_phys + rel_off;
    if (phys < pd->y_phys) return 0;

    if (pd->bank == SPLIT_BANK_CP_DRAM_8G || pd->bank == SPLIT_BANK_CP_DRAM_5G) {
        u64 lim  = (pd->bank == SPLIT_BANK_CP_DRAM_8G) ? 0x80000000ULL : 0xFE000000ULL;
        u64 cp64 = (u64)pd->cp_addr + rel_off;
        u64 alo  = cp64 & ~63ULL;
        u64 ahi  = (cp64 + (u64)len + 63ULL) & ~63ULL;
        u32 n    = (u32)(ahi - alo);
        u32 lead = (u32)(cp64 - alo);
        if (ahi > lim || n == 0u || n > cap) return 0;
#ifndef HOST_TEST
        if (!io->xfer || !io->dmm_buf || !io->dmm_phys) return 0;
        if (io->xfer(0u, alo, io->dmm_phys, n) != 0u) return 0;
        split_copy_bytes(dst, io->dmm_buf + lead, len);
        return 1;
#else
        if (lead == 0u && n == len) return (host_cp_read_ro((u32)alo, dst, n) == 0) ? 1 : 0;
        static u8 tmp[SPLIT_DMM_FAST_SIZE];
        if (n > sizeof(tmp) || host_cp_read_ro((u32)alo, tmp, n) != 0) return 0;
        split_copy_bytes(dst, tmp + lead, len);
        return 1;
#endif
    }
    if (pd->bank == SPLIT_BANK_LINUX_DRAM) {
        if (phys < SPLIT_RAM_LO || phys + (u64)len > SPLIT_RAM_HI) return 0;
#ifndef HOST_TEST
        if (io->devmem_fd < 0) return 0;
        u64 plo  = phys & ~0xFFFULL;
        u64 lead = phys - plo;
        u64 mlen = (lead + (u64)len + 0xFFFULL) & ~0xFFFULL;
        long m = sc6(222, 0, (long)mlen, 1, 1, io->devmem_fd, (long)plo);
        if ((m & 0xFFFLL) != 0L || (u64)m >= 0xFFFFFFFFFFFFF000ULL) return 0;
        split_copy_bytes(dst, (const u8 *)(u64)m + lead, len);
        (void)sc2(215, m, (long)mlen);
        return 1;
#else
        return (host_devmem_read_ro(phys, dst, len) == 0) ? 1 : 0;
#endif
    }
    return 0;
}

#ifndef HOST_TEST
static int resolve_sencore_ro_hal(volatile struct split_lut_data *d,
                                  alloc_t *out_a, free_t *out_f, xfer_t *out_x) {
    static const char s_al[] = "_Z9dmm_allocjPj";
    static const char s_fr[] = "_Z8dmm_freej";
    static const char s_xf[] = "sen_dma_transfer";
    u64 sb = d->libsencore_base;
    if (sb >= 0x10000ULL &&
        split_prologue_ok(sb, SENCORE_DMM_ALLOC, G_DMM_ALLOC, 8u) &&
        split_prologue_ok(sb, SENCORE_DMM_FREE,  G_DMM_FREE,  8u) &&
        split_prologue_ok(sb, SENCORE_DMA_XFER,  G_DMA_XFER,  8u)) {
        *out_a = (alloc_t)(sb + SENCORE_DMM_ALLOC);
        *out_f = (free_t) (sb + SENCORE_DMM_FREE);
        *out_x = (xfer_t) (sb + SENCORE_DMA_XFER);
        return 1;
    }
    alloc_t al = (alloc_t)split_safe_dlsym(s_al);
    free_t  fr = (free_t) split_safe_dlsym(s_fr);
    xfer_t  xf = (xfer_t) split_safe_dlsym(s_xf);
    if (!al || !fr || !xf) return 0;
    u64 cand = (u64)al - SENCORE_DMM_ALLOC;
    if ((cand & 0xFFFULL) == 0ULL && cand >= 0x10000ULL &&
        split_prologue_ok(cand, SENCORE_DMM_ALLOC, G_DMM_ALLOC, 8u)) {
        d->libsencore_base = cand;
    }
    *out_a = al; *out_f = fr; *out_x = xf;
    return 1;
}
#endif

static void ensure_worker_started(volatile struct split_lut_data *d);

static void sync_active_lut_cube(volatile struct split_lut_data *d, struct split_lut_scratch *sc,
                                 u32 log_shoot, u32 disp_lut, u32 *out_hw_disp_on, u32 *out_src_kind) {
    const u8 *ipsx = 0;
    u32 kind = SPLIT_LUT_SRC_FALLBACK_2383;
    char tag[8];
    int has_mltr = probe_mltr_active_lut(&ipsx, &kind, tag);

    /* If Sony Hardware Display LUT is ON (disp_lut == 0) in Log Shooting (log_shoot != 0):
     *   The live hardware video underneath OffBitmap ALREADY has Sony's 60fps HW IPSX 3D-MLUT!
     *   Painting ungraded PRC on Left/Top and leaving Right/Bottom transparent gives 0-double-LUT
     *   compare against Sony's live HW 3D-MLUT! */
    if (log_shoot >= 1u && log_shoot <= 3u && disp_lut == MLUT_DISP_LUT_ON) {
        *out_hw_disp_on = 1u;
        *out_src_kind   = SPLIT_LUT_SRC_HW_DISP_ON;
        d->hw_disp_lut_on = 1u;
        d->lut_src_kind   = SPLIT_LUT_SRC_HW_DISP_ON;
        split_copy_tag(d->lut_short_tag, has_mltr ? tag : "LUT");
        return;
    }

    *out_hw_disp_on = 0u;
    d->hw_disp_lut_on = 0u;

    if (has_mltr && ipsx) {
        u32 sig = split_hash_ipsx_quick(ipsx);
        if (!sc->cube_ready || sc->cube_src_kind != kind ||
            sc->cube_src_ptr != (u64)ipsx || sc->cube_sig != sig) {
            split_unpack_ipsx_20x20x20(ipsx, sc->cube_rgb);
            split_build_knot_tables(sc->knot_idx, sc->knot_frac, 1u);
            sc->cube_ready    = 1u;
            sc->cube_is_slog3 = 1u;
            sc->cube_src_kind = kind;
            sc->cube_src_ptr  = (u64)ipsx;
            sc->cube_sig      = sig;
        }
        *out_src_kind   = kind;
        d->lut_src_kind = kind;
        split_copy_tag(d->lut_short_tag, tag);
        return;
    }

    /* No active MLTR LUT found: post crisp guidance toast once per arm AND build built-in compare cube! */
    if (!d->mltr_missing_toasted) {
        d->mltr_missing_toasted = 1u;
        split_emit_toast(UX_PRIO_WARN, UX_ACCENT_GOLD, "LOAD MONITOR LUT FIRST");
    }
    u32 is_slog3 = (log_shoot >= 1u && log_shoot <= 3u) ? 1u : 0u;
    u32 fb_kind  = is_slog3 ? SPLIT_LUT_SRC_FALLBACK_S709 : SPLIT_LUT_SRC_FALLBACK_2383;
    if (!sc->cube_ready || sc->cube_src_kind != fb_kind || sc->cube_is_slog3 != is_slog3) {
        split_build_fallback_cube(sc->cube_rgb, is_slog3);
        split_build_knot_tables(sc->knot_idx, sc->knot_frac, is_slog3);
        sc->cube_ready    = 1u;
        sc->cube_is_slog3 = is_slog3;
        sc->cube_src_kind = fb_kind;
        sc->cube_src_ptr  = 0ULL;
        sc->cube_sig      = is_slog3 ? 0x53373039u : 0x32333833u;
    }
    *out_src_kind   = fb_kind;
    d->lut_src_kind = fb_kind;
    split_copy_tag(d->lut_short_tag, is_slog3 ? "S709" : "2383");
}

__attribute__((noinline))
static int split_worker_step(volatile struct split_lut_data *d,
                             struct split_worker_io *io,
                             struct split_lut_scratch *sc) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode == SPLIT_MODE_OFF || mode >= SPLIT_MODE_COUNT) return 0;

    u32 sm  = read_sysmode();
    u32 sid = read_top_sid();
    d->last_sm  = sm;
    d->last_sid = sid;

    /* 0 ms Playback / Menu preemption */
    if (!split_should_render_live(sm, sid, mode)) {
        split_touch_drag_reset((struct split_touch_drag *)&d->touch);
        split_dmm_release(io);
        if (__atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE) != 0u) {
            __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
            if (d->clear_ticks < 2u) d->clear_ticks = 2u;
            request_appfw_redraw();
        }
        d->has_adam_tok = 0u;
        sleep_ms(60u);
        return 1;
    }

    u32 rst = read_rec_status_raw();
    /* REC start transition pause ONLY (0/3/4 = Standby on rec_status_procam 0x07E54C38!) */
    if (rst == 1u) {
        split_touch_drag_reset((struct split_touch_drag *)&d->touch);
        split_dmm_release(io);
        d->rec_pauses++;
        sleep_ms(60u);
        return 1;
    }

    /* Yield to full-field scope_osd modes (False Color / IRE / EL Zone / Astro Red) */
    volatile struct scope_dmm_yield_ctrl *yc = 0;
    u32 scope_mode = probe_peer_scope_info(&yc);
    if (split_is_scope_fullfield_mode(scope_mode)) {
        split_dmm_release(io);
        d->scope_yields++;
        if (__atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE) != 0u) {
            __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
            if (d->clear_ticks < 2u) d->clear_ticks = 2u;
            request_appfw_redraw();
        }
        sleep_ms(80u);
        return 1;
    }

    /* Ensure dynamic libObj ops[+0x20]/[+0xC8] chain is active */
    (void)split_ops_attach(d);

    /* Auto-step Wipe Sweep (25% -> 50% -> 75%) every 3.0s unless user manually dragged wipe bar */
    u32 wipe_step = __atomic_load_n(&d->wipe_step, __ATOMIC_ACQUIRE) % SPLIT_WIPE_STEP_COUNT;
    u32 custom_pct = __atomic_load_n(&d->custom_wipe_pct, __ATOMIC_ACQUIRE);
    u32 wipe_changed = 0u;

    /* Read-only Live Touch-Drag Wipe Bar (strictly LiveView ONLY: NOT Menu, NOT Playback, NOT REC!) */
    if (split_should_poll_touch(sm, sid, mode, rst)) {
        u32 t_down = 0u;
        i32 t_x = 0, t_y = 0;
        if (read_panel_touch_ro(&t_down, &t_x, &t_y)) {
            u32 cur_pct = split_effective_wipe_pct(mode, wipe_step, custom_pct);
            u32 cur_ay0 = SPLIT_SAFE_Y_MIN, cur_ay1 = SPLIT_SAFE_Y_MAX;
            if (d->prc_h >= 120u) {
                split_compute_active_band(sm, d->prc_h, d->cp_og_mode, 0u, &cur_ay0, &cur_ay1);
            }
            if (split_touch_drag_step((struct split_touch_drag *)&d->touch, mode, t_down,
                                      t_x, t_y, cur_ay0, cur_ay1, &cur_pct)) {
                custom_pct = cur_pct;
                __atomic_store_n(&d->custom_wipe_pct, custom_pct, __ATOMIC_RELEASE);
                d->touch_drag_events++;
                d->last_wipe_ms = monotonic_ms();
                wipe_changed = 1u;
            }
        }
    } else {
        split_touch_drag_reset((struct split_touch_drag *)&d->touch);
    }

    if (mode == SPLIT_MODE_WIPE_SWEEP && custom_pct == 0u && !d->touch.dragging) {
        u64 now = monotonic_ms();
        if (d->last_wipe_ms == 0ULL) {
            d->last_wipe_ms = now;
        } else if (now >= d->last_wipe_ms + SPLIT_WIPE_AUTO_MS) {
            wipe_step = split_next_wipe_step(wipe_step);
            __atomic_store_n(&d->wipe_step, wipe_step, __ATOMIC_RELEASE);
            d->last_wipe_ms = now;
            wipe_changed = 1u;
        }
    }
    u32 wipe_pct = split_effective_wipe_pct(mode, wipe_step, custom_pct);

    /* Synchronize active MLTR LUT / Display LUT state before DMA */
    u32 hw_disp_on = 0u, lut_src = 0u;
    sync_active_lut_cube(d, sc, read_log_shoot(), read_disp_lut(), &hw_disp_on, &lut_src);

    /* Polite DMM yield to compact scope_osd */
    (void)yc;
    int keep_dmm = (scope_mode == 0u) ? 1 : 0;
#ifndef HOST_TEST
    sdy_u64 y_base = H.base;
#else
    sdy_u64 y_base = 0ULL;
#endif
    int yield_req = (scope_mode != 0u) ? scope_dmm_yield_acquire(y_base) : 0;
    if (!split_dmm_acquire(d, io)) {
        if (yield_req) scope_dmm_yield_release(y_base);
        sleep_ms(100u);
        return 1;
    }

    /* Capture PRC L1 descriptor (AdamSequencer 4-slot ring -> LC PRC fallback) */
    struct split_prc_desc pd;
    struct split_adam_tok tok;
    u32 src_kind = 0u, have_tok = 0u, dup_frame = 0u;
    u8 adam_raw[SPLIT_CP_PRC_ADAM_LEN];
    if (split_cp_read_ro(io, SPLIT_CP_PRC_ADAM_BASE, adam_raw, SPLIT_CP_PRC_ADAM_LEN) &&
        split_parse_adam_ring_l1(adam_raw + SPLIT_CP_PRC_ADAM_OFF, SPLIT_PRC_ADAM_SPAN, &pd, &tok)) {
        src_kind = 1u;
        have_tok = 1u;
        u32 has_hw_seq = (tok.ring_count != 0u || tok.frame_seq != 0u || tok.frame_id != 0u) ? 1u : 0u;
        if (!wipe_changed && has_hw_seq && d->has_adam_tok &&
            split_adam_tok_eq(&tok, &d->last_adam_tok) &&
            __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE) != 0u &&
            sc->fb_mode[d->front_idx & 1u] == mode &&
            sc->fb_wipe_pct[d->front_idx & 1u] == wipe_pct &&
            sc->fb_hw_disp_on[d->front_idx & 1u] == hw_disp_on) {
            dup_frame = 1u;
        }
    } else {
        u8 lc_raw[SPLIT_CP_PRC_LC_LEN];
        if (split_cp_read_ro(io, SPLIT_CP_PRC_LC_BASE, lc_raw, SPLIT_CP_PRC_LC_LEN) &&
            split_parse_prc_slot_l1(lc_raw + SPLIT_CP_PRC_LC_OFF, SPLIT_PRC_LC_SPAN, &pd)) {
            src_kind = 2u;
            have_tok = 1u;
            tok.widx = 0x4Cu;
            tok.ring_count = split_rd32(lc_raw + SPLIT_CP_PRC_LC_OFF + 0x54u);
            tok.frame_seq  = pd.frame_seq;
            tok.frame_id   = pd.frame_id;
            tok.y_phys     = pd.y_phys;
            u32 has_hw_seq = (tok.ring_count != 0u || tok.frame_seq != 0u || tok.frame_id != 0u) ? 1u : 0u;
            if (!wipe_changed && has_hw_seq && d->has_adam_tok &&
                split_adam_tok_eq(&tok, &d->last_adam_tok) &&
                d->lc_dup_streak < 2u &&
                __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE) != 0u &&
                sc->fb_mode[d->front_idx & 1u] == mode &&
                sc->fb_wipe_pct[d->front_idx & 1u] == wipe_pct) {
                dup_frame = 1u;
                d->lc_dup_streak++;
            } else {
                d->lc_dup_streak = 0u;
            }
        }
    }

    if (src_kind == 0u) {
        split_dmm_release(io);
        if (yield_req) scope_dmm_yield_release(y_base);
        d->src_kind = 0u;
        sleep_ms(80u);
        return 1;
    }
    if (dup_frame) {
        if (!keep_dmm || io->dmm_size < SPLIT_DMM_FAST_SIZE) split_dmm_release(io);
        if (yield_req) scope_dmm_yield_release(y_base);
        d->dup_skips++;
        sleep_ms(d->touch.dragging ? 8u : 16u);
        return 1;
    }

    u32 src_h  = pd.valid_h;
    u32 stride = pd.row_stride;
    int cap_ok = 1;
    if (stride == 0u || src_h < 120u || src_h > SPLIT_UYVY_MAX_ROWS ||
        (u32)(src_h * stride) > SPLIT_UYVY_BUF_BYTES) {
        split_dmm_release(io);
        if (yield_req) scope_dmm_yield_release(y_base);
        sleep_ms(80u);
        return 1;
    }

    u32 dma_cap = (io->dmm_size >= SPLIT_DMM_FAST_SIZE) ? (io->dmm_size & ~63u) : SPLIT_MULTI_DMA_MAX;
    u32 rows_per_dma = dma_cap / stride;
    if (rows_per_dma == 0u) rows_per_dma = 1u;
    if (src_h > rows_per_dma && src_h <= rows_per_dma * 2u) {
        u32 half = (src_h + 1u) >> 1u;
        if (half * stride <= dma_cap) rows_per_dma = half;
    }
    for (u32 r = 0u; r < src_h; r += rows_per_dma) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) != mode || is_rec_transition()) {
            cap_ok = 0; break;
        }
        u32 take = src_h - r;
        if (take > rows_per_dma) take = rows_per_dma;
        if (!split_prc_read_chunk_ro(io, &pd, (u64)r * (u64)stride, sc->uyvy_buf + r * stride, take * stride)) {
            d->dma_errors++; cap_ok = 0; break;
        }
    }

    if (cap_ok && sm == 3u) {
        u8 og_raw[64];
        if (split_cp_read_ro(io, SPLIT_CP_OG_REG_BASE, og_raw, 64u)) {
            u32 ow = split_rd32(og_raw);
            if ((ow & 0xFFFFFF00u) == 0x4F470000u) d->cp_og_mode = ow & 0xFFu;
            else if (ow == 0u) {
                u8 la[64];
                if (split_cp_read_ro(io, SPLIT_CP_LINE_A_BASE, la, 64u)) {
                    d->cp_og_mode = (split_rd32(la + SPLIT_CP_LINE_A_OFF) == 0u) ? 1u : 0u;
                }
            }
        }
    }

    if (!cap_ok || !keep_dmm || io->dmm_size < SPLIT_DMM_FAST_SIZE) split_dmm_release(io);
    if (yield_req) scope_dmm_yield_release(y_base);
    if (!cap_ok) { sleep_ms(60u); return 1; }

    d->src_kind = src_kind;
    d->prc_w    = pd.valid_w;
    d->prc_h    = src_h;
    if (have_tok) {
        d->last_adam_tok = tok;
        d->has_adam_tok  = 1u;
    }

    /* Select back buffer (Dekker guard vs UI thread) */
    u32 cur_front = __atomic_load_n(&d->front_idx, __ATOMIC_ACQUIRE);
    u32 back = 1u - (cur_front & 1u);
    if (__atomic_load_n(&d->ui_reading_idx, __ATOMIC_ACQUIRE) == back + 1u) {
        sleep_ms(1u);
        if (__atomic_load_n(&d->ui_reading_idx, __ATOMIC_ACQUIRE) == back + 1u) return 1;
    }

    u32 og_mode = 0u, ff60_mode = 0u;
    if (sm == 3u) {
        u32 pog = probe_peer_og_mode();
        og_mode = (pog == 0xFFu) ? d->cp_og_mode : pog;
        ff60_mode = probe_peer_ff60p_mode();
    }
    u32 ay0 = 0u, ay1 = 479u;
    split_compute_active_band(sm, src_h, og_mode, ff60_mode, &ay0, &ay1);

    /* Invoke dedicated Cortex-A53 NEON 20^3 trilinear split renderer! */
    split_render_frame_rgba4444(
        sc->uyvy_buf, src_h, stride,
        sc->cube_rgb, sc->knot_idx, sc->knot_frac,
        sc->row_rgb,
        mode, wipe_pct, hw_disp_on,
        ay0, ay1,
        sc->fb[back]);

    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) != mode) {
        return 1;
    }

    sc->fb_mode[back]       = mode;
    sc->fb_wipe_pct[back]   = wipe_pct;
    sc->fb_lut_src[back]    = lut_src;
    sc->fb_hw_disp_on[back] = hw_disp_on;
    sc->fb_y0[back]         = ay0;
    sc->fb_y1[back]         = ay1;
    DMB_ISH();
    __atomic_store_n(&d->front_idx, back, __ATOMIC_RELEASE);
    u32 next_seq = __atomic_load_n(&d->ready_seq, __ATOMIC_RELAXED) + 1u;
    if (next_seq == 0u) next_seq = 1u;
    __atomic_store_n(&d->ready_seq, next_seq, __ATOMIC_RELEASE);
    d->frames_captured++;

    if (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) && !is_rec_transition()) {
        request_appfw_redraw();
    }
    sleep_ms(d->touch.dragging ? 10u : 28u);
    return 1;
}

__attribute__((used, noinline))
void *split_worker_main(void *arg) {
    (void)arg;
    volatile struct split_lut_data *d = DATA();
    __atomic_store_n(&d->worker_state, SPLIT_WORKER_RUNNING, __ATOMIC_RELEASE);

#ifndef HOST_TEST
    {
        struct { int sched_priority; } sp;
        sp.sched_priority = 0;
        (void)sc3(119 /* SYS_sched_setscheduler */, 0, 0 /* SCHED_OTHER */, (long)&sp);
    }
#endif

    struct split_lut_scratch *sc = alloc_scratch_anon(d);
    if (!sc) {
        d->err = 8u;
        d->worker_exits++;
        __atomic_store_n(&d->worker_state, SPLIT_WORKER_STOPPED, __ATOMIC_RELEASE);
        return (void *)0;
    }
    sc->cube_ready = 0u;
    d->has_adam_tok = 0u;
    d->last_wipe_ms = 0ULL;
    __atomic_store_n(&d->scratch_ptr, (u64)sc, __ATOMIC_RELEASE);

#ifndef HOST_TEST
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    alloc_t al = 0; free_t fr = 0; xfer_t xf = 0;
    if (resolve_sencore_ro_hal(d, &al, &fr, &xf)) {
        long fd = sc3(56, -100, (long)s_mem, 0 | 0x101000); /* O_RDONLY | O_SYNC */
        if (fd >= 0) {
            struct split_worker_io io;
            io.dmm_size = 0u; io.alloc = al; io.dfree = fr; io.xfer = xf; io.devmem_fd = fd;
            io.dmm_handle = 0u; io.dmm_phys = 0ULL; io.dmm_map_base = 0ULL; io.dmm_map_len = 0ULL; io.dmm_buf = 0;
            long prev_susp = -1L;
            while (split_worker_step(d, &io, sc)) {
                struct { long sec; long nsec; } tb, tm;
                if (sc2(113, 7 /* CLOCK_BOOTTIME */, (long)&tb) == 0L &&
                    sc2(113, 1 /* CLOCK_MONOTONIC */, (long)&tm) == 0L) {
                    long susp = (tb.sec - tm.sec) * 1024L + ((tb.nsec - tm.nsec) >> 20);
                    if (prev_susp >= 0L && susp > prev_susp + 512L) {
                        split_dmm_release(&io);
                        sleep_ms(1500u);
                        if (sc2(113, 7, (long)&tb) == 0L && sc2(113, 1, (long)&tm) == 0L) {
                            susp = (tb.sec - tm.sec) * 1024L + ((tb.nsec - tm.nsec) >> 20);
                        }
                    }
                    prev_susp = susp;
                }
            }
            split_dmm_release(&io);
            (void)sc1(57, fd);
        } else {
            d->err = 5u;
        }
    } else {
        d->err = 3u;
    }
#else
    struct split_worker_io io;
    io.dmm_size = 0u; io.dmm_held = 0;
    while (split_worker_step(d, &io, sc)) { }
    split_dmm_release(&io);
#endif

    /* Dekker-safe teardown: revoke ready_seq & scratch_ptr BEFORE draining UI reader & munmapping! */
    __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->scratch_ptr, 0ULL, __ATOMIC_SEQ_CST);
    for (u32 w = 0u; w < 50u; w++) {
        if (__atomic_load_n(&d->ui_reading_idx, __ATOMIC_SEQ_CST) == 0u) break;
        sleep_ms(1u);
    }

    free_scratch_anon(d, sc); /* Sets d->mmap_live = 0! */
    d->has_adam_tok = 0u;

    /* 2-FB clean OffBitmap wipe, then detach dynamic libObj ops hooks when Off or shutting down! */
    if (d->was_drawn) {
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        request_appfw_redraw();
        for (u32 w = 0u; w < 30u; w++) {
            if (__atomic_load_n(&d->clear_ticks, __ATOMIC_ACQUIRE) == 0u) break;
            sleep_ms(2u);
        }
    }
    split_ops_detach(d);

    d->worker_exits++;
    __atomic_store_n(&d->worker_state, SPLIT_WORKER_STOPPED, __ATOMIC_SEQ_CST);

    /* Linearizable Off -> Active re-arm closure */
    if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) == 0u) {
        u32 re_m = __atomic_load_n(&d->mode, __ATOMIC_SEQ_CST);
        if (re_m != SPLIT_MODE_OFF && re_m < SPLIT_MODE_COUNT) {
            ensure_worker_started(d);
        }
    }
    return (void *)0;
}

__attribute__((noinline))
static void ensure_worker_started(volatile struct split_lut_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = SPLIT_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, SPLIT_WORKER_STARTING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
#ifndef HOST_TEST
    static const char s_pt_create[]     = "pthread_create";
    static const char s_pt_init[]       = "pthread_attr_init";
    static const char s_pt_detach[]     = "pthread_attr_setdetachstate";
    static const char s_pt_destroy[]    = "pthread_attr_destroy";
    static const char s_pt_detach_tid[] = "pthread_detach";

    pt_create_t p_create = (pt_create_t)split_safe_dlsym(s_pt_create);
    if (!p_create || H.e_worker == 0u) {
        d->err = 6u;
        __atomic_store_n(&d->worker_state, SPLIT_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    pt_attr_init_t    p_init    = (pt_attr_init_t)split_safe_dlsym(s_pt_init);
    pt_attr_setint_t  p_detach  = (pt_attr_setint_t)split_safe_dlsym(s_pt_detach);
    pt_attr_destroy_t p_destroy = (pt_attr_destroy_t)split_safe_dlsym(s_pt_destroy);

    void *(*fn)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0ULL, attr[16];
    int rc = -1;
    if (p_init && p_detach && p_destroy) {
        for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
        if (p_init(attr) == 0) {
            (void)p_detach(attr, 1);
            rc = p_create(&tid, attr, fn, 0);
            (void)p_destroy(attr);
        }
    }
    if (rc != 0) {
        rc = p_create(&tid, 0, fn, 0);
        if (rc == 0) {
            pt_detach_tid_t p_dt = (pt_detach_tid_t)split_safe_dlsym(s_pt_detach_tid);
            if (p_dt) (void)p_dt(tid);
        }
    }
    if (rc != 0) {
        d->err = 7u;
        __atomic_store_n(&d->worker_state, SPLIT_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    d->worker_spawns++;
#else
    if (host_spawn_worker(split_worker_main) != 0) {
        d->err = 7u;
        __atomic_store_n(&d->worker_state, SPLIT_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    d->worker_spawns++;
#endif
}

/* =========================================================================
 * UI-Thread Rendering: Standardized Peer Hook (`hdr.e_hook @ +0x34`)
 * + Dynamic Chained `libObj.so` `ops[+0x20]` (`is_dirty`) & `ops[+0xC8]` (`preswap`)
 * ========================================================================= */

u32 split_lut_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    (void)sm;
    volatile struct split_lut_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode == SPLIT_MODE_OFF || mode >= SPLIT_MODE_COUNT) return 0u;
    if (split_is_scope_fullfield_mode(probe_peer_scope_info(0))) return 0u;

    u32 rseq = __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE);
    u64 sp   = __atomic_load_n(&d->scratch_ptr, __ATOMIC_ACQUIRE);
    if (rseq == 0u || sp == 0ULL) return 0u;
    if (!dst_virt) return 1u;

    /* Dekker reader lock */
    u32 fidx = __atomic_load_n(&d->front_idx, __ATOMIC_ACQUIRE) & 1u;
    __atomic_store_n(&d->ui_reading_idx, fidx + 1u, __ATOMIC_SEQ_CST);
    sp   = __atomic_load_n(&d->scratch_ptr, __ATOMIC_SEQ_CST);
    rseq = __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE);
    if (sp == 0ULL || rseq == 0u || __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        __atomic_store_n(&d->ui_reading_idx, 0u, __ATOMIC_RELEASE);
        return 0u;
    }

    const struct split_lut_scratch *sc = (const struct split_lut_scratch *)sp;
    char tag_copy[8];
    for (u32 i = 0u; i < 8u; i++) tag_copy[i] = d->lut_short_tag[i];
    tag_copy[7] = '\0';

    split_blit_surface_and_chrome_under_hud(
        dst_virt, bmp_w, bmp_h, rowpx, fmt,
        sc->fb[fidx],
        sc->fb_mode[fidx], sc->fb_wipe_pct[fidx],
        sc->fb_y0[fidx], sc->fb_y1[fidx],
        tag_copy);

    d->drawn_seq       = rseq;
    d->was_drawn       = 1u;
    d->last_drawn_mode = sc->fb_mode[fidx];
    d->last_drawn_wipe = sc->fb_wipe_pct[fidx];
    d->frames_blitted++;
    __atomic_store_n(&d->ui_reading_idx, 0u, __ATOMIC_RELEASE);
    return 1u;
}

static u32 gfxeng_drain_check_partial(volatile struct split_lut_data *d, u32 prev_dirty) {
#ifndef HOST_TEST
    u64 gx = resolve_valid_gfxeng(d);
    if (!gx) return 0u;
    u64 lb = d->libobj_base;
    if (prev_dirty == 0u &&
        (*(const volatile u8 *)(gx + 0x310ULL) == 0u ||
         (*(const volatile u8 *)(gx + 0x2e0ULL) & 1u) != 0u)) {
        ((drain_wgt_t)(lb + LIBOBJ_DRAIN_WGT))((void *)gx);
    }
    if (*(const volatile u8 *)(gx + 0x32aULL) != 0u) return 1u;
    if ((*(const volatile u8 *)(gx + 0x2e0ULL) & 1u) != 0u) return 1u;
    if (*(const volatile u8 *)(gx + 0x310ULL) == 0u) return 1u;
    u32 nslots = (u32)(*(const volatile u8 *)(gx + 0xf9ULL));
    u32 cur_i  = (u32)(*(const volatile u8 *)(gx + 0xfaULL));
    if (nslots >= 1u && nslots <= 8u && cur_i < nslots) {
        if (*(const volatile u8 *)(gx + 0xfcULL + (u64)cur_i * 0x44ULL) != 0u) return 1u;
    }
    return 0u;
#else
    (void)d; (void)prev_dirty;
    return host_gfxeng_has_partial();
#endif
}

static void gfxeng_prepare_full_clean(volatile struct split_lut_data *d, u32 prev_dirty) {
#ifndef HOST_TEST
    u64 gx = resolve_valid_gfxeng(d);
    if (!gx) return;
    u64 lb = d->libobj_base;
    if (prev_dirty == 0u &&
        (*(const volatile u8 *)(gx + 0x310ULL) == 0u ||
         (*(const volatile u8 *)(gx + 0x2e0ULL) & 1u) != 0u)) {
        ((drain_wgt_t)(lb + LIBOBJ_DRAIN_WGT))((void *)gx);
    }
    *(volatile u8 *)(gx + 0x32aULL) = 0u;
#else
    (void)d;
    host_gfxeng_prepare_full(prev_dirty);
#endif
}

static u32 gfxeng_was_full_clear(volatile struct split_lut_data *d) {
#ifndef HOST_TEST
    u64 gx = resolve_valid_gfxeng(d);
    if (!gx) return 1u;
    u32 nslots = (u32)(*(const volatile u8 *)(gx + 0xf9ULL));
    if (nslots < 1u || nslots > 8u) return 1u;
    for (u32 i = 0u; i < nslots; i++) {
        if (*(const volatile u8 *)(gx + 0xfcULL + (u64)i * 0x44ULL + 2ULL) != 0u) return 1u;
    }
    return 0u;
#else
    (void)d;
    return host_gfxeng_was_full_clear();
#endif
}

__attribute__((used, noinline))
u32 split_hook_is_dirty(void) {
    volatile struct split_lut_data *d = DATA();
#ifndef HOST_TEST
    u64 prev_fn = __atomic_load_n(&d->prev_is_dirty, __ATOMIC_ACQUIRE);
    if (prev_fn < 0x10000ULL && d->libobj_base >= 0x10000ULL) prev_fn = d->libobj_base + LIBOBJ_IS_DIRTY;
    u32 prev = (prev_fn >= 0x10000ULL) ? ((is_dirty_t)prev_fn)() : 0u;
#else
    u32 prev = host_prev_is_dirty();
#endif
    d->is_dirty_calls++;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if ((mode == SPLIT_MODE_OFF || __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) &&
        !d->was_drawn && d->clear_ticks == 0u) {
        return prev;
    }

    u32 sm = read_sysmode(), sid = read_top_sid();
    u32 active = (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) && split_should_render_live(sm, sid, mode));
    u32 rseq   = __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE);
    u32 wpct   = split_effective_wipe_pct(mode,
                                          __atomic_load_n(&d->wipe_step, __ATOMIC_ACQUIRE),
                                          __atomic_load_n(&d->custom_wipe_pct, __ATOMIC_ACQUIRE));

    if (d->was_drawn && (!active || rseq == 0u || mode != d->last_drawn_mode || wpct != d->last_drawn_wipe)) {
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
    }
    if (d->clear_ticks > 0u) {
        gfxeng_prepare_full_clean(d, prev);
        return 1u;
    }
    if (active && rseq != 0u) {
        if (rseq != d->drawn_seq) {
            gfxeng_prepare_full_clean(d, prev);
            return 1u;
        }
        if (prev != 0u || gfxeng_drain_check_partial(d, prev) != 0u) {
            d->partial_upgrades++;
            gfxeng_prepare_full_clean(d, prev);
            return 1u;
        }
    }
    return prev;
}

__attribute__((used, noinline))
void split_hook_preswap(void) {
    volatile struct split_lut_data *d = DATA();
    d->preswap_calls++;
    if (d->clear_ticks > 0u) d->clear_ticks--;

    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    u32 sm   = read_sysmode();
    u32 sid  = read_top_sid();
    u32 active = (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) && split_should_render_live(sm, sid, mode));

    if (!active) {
        d->was_drawn = 0u;
        goto chain_prev;
    }
    if (__atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE) == 0u ||
        __atomic_load_n(&d->scratch_ptr, __ATOMIC_ACQUIRE) == 0ULL) {
        d->was_drawn = 0u;
        goto chain_prev;
    }

    void *dst_virt = 0;
    u32 bmp_w = 0u, bmp_h = 0u, rowpx = 0u, fmt = 0u;
#ifndef HOST_TEST
    u64 lb = d->libobj_base;
    if (lb < 0x10000ULL) goto chain_prev;
    u64 fbrm  = *(const volatile u64 *)(lb + LIBOBJ_FBRM_PTR);
    u64 fimpl = (fbrm  >= 0x10000ULL) ? *(const volatile u64 *)(fbrm  + 0x08ULL) : 0ULL;
    u64 slot  = (fimpl >= 0x10000ULL) ? *(const volatile u64 *)(fimpl + 0x70ULL) : 0ULL;
    u64 bmp   = (slot  >= 0x10000ULL) ? *(const volatile u64 *)(slot  + 0x00ULL) : 0ULL;
    u64 desc  = (bmp   >= 0x10000ULL) ? *(const volatile u64 *)(bmp   + 0x08ULL) : 0ULL;
    u64 virt  = (bmp   >= 0x10000ULL) ? *(const volatile u64 *)(bmp   + 0x10ULL) : 0ULL;
    if (desc < 0x10000ULL || virt < 0x10000ULL) goto chain_prev;
    if (*(const volatile u32 *)(desc + 0x00ULL) != SPLIT_LIBOBJ_BMP_MAGIC) goto chain_prev;
    bmp_w = *(const volatile u16 *)(desc + 0x08ULL);
    bmp_h = *(const volatile u16 *)(desc + 0x0aULL);
    rowpx = *(const volatile u16 *)(desc + 0x18ULL);
    fmt   = *(const volatile u32 *)(desc + 0x1cULL);
    if (bmp_w < 320u || bmp_w > 1920u || bmp_h < 240u || bmp_h > 1280u ||
        rowpx < bmp_w || rowpx > 2048u || (fmt != 1u && fmt != 2u)) goto chain_prev;
    dst_virt = (void *)virt;
    (void)((gperm_finish_t)(lb + LIBOBJ_GPERM_FINISH))();
#else
    if (host_get_offbitmap(&dst_virt, &bmp_w, &bmp_h, &rowpx, &fmt) != 0 || !dst_virt) goto chain_prev;
#endif
    d->offbmp_wh_seen  = (bmp_w << 16u) | (bmp_h & 0xFFFFu);
    d->offbmp_fmt_seen = fmt;

    if (!gfxeng_was_full_clear(d)) {
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        request_appfw_redraw();
        goto chain_prev;
    }

    (void)split_lut_render_offbitmap(dst_virt, bmp_w, bmp_h, rowpx, fmt, sm);
    DSB_SY();

chain_prev:
#ifndef HOST_TEST
    {
        u64 prev_fn = __atomic_load_n(&d->prev_preswap, __ATOMIC_ACQUIRE);
        if (prev_fn < 0x10000ULL && d->libobj_base >= 0x10000ULL) prev_fn = d->libobj_base + LIBOBJ_PRESWAP;
        if (prev_fn >= 0x10000ULL) ((preswap_t)prev_fn)();
    }
#else
    host_prev_preswap();
#endif
}

/* =========================================================================
 * Clean Level 38 Put-Back Entrypoint (`hdr.e_putback @ +0x2c`)
 * ========================================================================= */
__attribute__((used, noinline))
void split_lut_putback(void) {
    volatile struct split_lut_data *d = DATA();
    __atomic_store_n(&d->mode, SPLIT_MODE_OFF, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->custom_wipe_pct, 0u, __ATOMIC_RELEASE);
    split_touch_drag_reset((struct split_touch_drag *)&d->touch);
    split_clear_natv_pill();
    if (d->was_drawn) {
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        request_appfw_redraw();
    }
    for (u32 w = 0u; w < 60u; w++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_SEQ_CST) == SPLIT_WORKER_STOPPED &&
            __atomic_load_n(&d->mmap_live, __ATOMIC_SEQ_CST) == 0u) {
            break;
        }
        sleep_ms(20u);
    }
    split_ops_detach(d);
    sleep_ms(25u);
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (`split_avail` pinned @ +0x40!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#endif
u32 split_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED in both Stills & Movie */
}

u32 split_cond(void) {
    ensure_labels();
    return 1u;
}

/* Strictly lock-free get() (0 syscalls, 0 bl/blr — audited by Capstone!) */
u32 split_get(void) {
    volatile struct split_lut_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= SPLIT_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < SPLIT_NROWS) ? m : 0u;
}

void split_set(u32 raw) {
    volatile struct split_lut_data *d = DATA();
    ensure_labels();
    if (raw < SPLIT_NROWS) {
        __atomic_store_n(&d->staged, raw + 1u, __ATOMIC_RELEASE);
    }
}

u32 split_commit(u32 alias) {
    static const char k_toasts[4][24] = {
        "SPLIT LUT * OFF",
        "SPLIT LUT * VERT 50/50",
        "SPLIT LUT * HORIZ 50/50",
        "SPLIT LUT * WIPE 25%",
    };
    static const char k_wipe_toasts[3][24] = {
        "SPLIT LUT * WIPE 25%",
        "SPLIT LUT * WIPE 50%",
        "SPLIT LUT * WIPE 75%",
    };
    volatile struct split_lut_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < SPLIT_NROWS; i++) {
        if (SPLIT_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= SPLIT_NROWS && st >= 1u && st <= SPLIT_NROWS) idx = st - 1u;
    if (idx >= SPLIT_NROWS) return 0u;

    u32 prev_mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    d->last = idx;

    __atomic_store_n(&d->custom_wipe_pct, 0u, __ATOMIC_RELEASE);
    split_touch_drag_reset((struct split_touch_drag *)&d->touch);

    if (idx == SPLIT_MODE_OFF) {
        __atomic_store_n(&d->mode, SPLIT_MODE_OFF, __ATOMIC_SEQ_CST);
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_SEQ_CST);
        d->mltr_missing_toasted = 0u;
        if (d->was_drawn && d->clear_ticks < 2u) d->clear_ticks = 2u;
        split_clear_natv_pill();
        split_emit_toast(UX_PRIO_INFO, UX_ACCENT_SLATE, k_toasts[0]);
        request_appfw_redraw();
        return 1u;
    }

    u32 ws = d->wipe_step % SPLIT_WIPE_STEP_COUNT;
    if (idx == SPLIT_MODE_WIPE_SWEEP) {
        if (prev_mode == SPLIT_MODE_WIPE_SWEEP) ws = split_next_wipe_step(ws);
        else ws = SPLIT_WIPE_STEP_25;
        __atomic_store_n(&d->wipe_step, ws, __ATOMIC_RELEASE);
        d->last_wipe_ms = monotonic_ms();
    } else {
        __atomic_store_n(&d->wipe_step, SPLIT_WIPE_STEP_50, __ATOMIC_RELEASE);
    }

    d->has_adam_tok = 0u;
    if (prev_mode == SPLIT_MODE_OFF) d->mltr_missing_toasted = 0u;
    __atomic_store_n(&d->mode, idx, __ATOMIC_SEQ_CST);
    (void)split_ops_attach(d);
    ensure_worker_started(d);
    split_clear_natv_pill();

    if (idx == SPLIT_MODE_WIPE_SWEEP) {
        split_emit_toast(UX_PRIO_ACTION, UX_ACCENT_CYAN, k_wipe_toasts[ws]);
    } else {
        split_emit_toast(UX_PRIO_ACTION, UX_ACCENT_GOLD, k_toasts[idx]);
    }
    request_appfw_redraw();
    return 1u;
}
