/*
 * sq240p_menu_block.c -- Wave 54.4: Live In-Camera "240p Slow-Mo" Switcher (`sq240p_menu_c2_v1`)
 *                        Freestanding PIC AArch64 runtime block (Levels 36/37/38 -- 100% RAM-Only,
 *                        0 NAND, 0 NVRAM, 0 B RX cave, 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Menu Placement:
 *   - Unified Hub : MENU > Tab 0 (My Menu) > Cinema Lab: Video > 240p Slow-Mo (item #18/18)
 *   - Donor Leaf  : didx = 0x0154, LEAF_VA = 0x059E3C88, grp = 339, sid = 0x05F8 (pure-dead unique!),
 *                   scr = (0x02E1, 0x00D4) (ENTER-to-commit + quick picker), nr = 2,
 *                   sole-owned dead rows 1094..1095 @ 0x05A021C0..0x05A0232F (PB_N_TREE = 0!):
 *                     Row 0 (1094): "Off (Stock 120p)"   -> 100% stock 1920x1080 120p/100p (Normal + S&Q)
 *                     Row 1 (1095): "On (240p / 200p)"   -> 239.76p NTSC (1280x544) / 200p PAL (1280x720)
 *
 * Transactional Live Sync (Zero Reboot, Works in Stills + Normal Movie + S&Q!):
 *   1. Pre-flight read-only CP probe @ 0x00117000..0x0011707F (via libsencore.so + DMYL yield):
 *      Requires *(u32*)0x00117000 == 'SQ24' AND *(u32*)0x00117040 == 0x010B020B ([11,2,11,1]).
 *      NEVER writes if sq240p_cp_c2_v1 is unloaded or another Lab driver owns 0x00117000!
 *   2. In Normal Movie or S&Q (sm == 3), cleanly quiesces MprExitRec -> ImgSetStillEE (exact Ver. 2.01
 *      sequence with model_mutex release/re-acquire; excludes Time-Lapse, REC active & UVC!).
 *   3. Stage 1: 64-byte cache-line RMW @ 0x00117000 updating ONLY +0x04 (SQ24_ADDR_ENABLE = 0x00117004)
 *      preserving constant +0x00 == 'SQ24' (keeps cp_wake_heal_lab signature 100% stable!) +
 *      mandatory post-DMA sen_control_cache_cp(1, 0x00117000, 64) + readback verify.
 *   4. Stage 2: Writes libmpr_base + 0x459F08 (SQ24_LM_REG_OFF) = 'SQ24' (On) or 0x46460000 (Off)
 *      + DMB ISH + readback verify (rolls back Stage 1 CP write on any failure!).
 *   5. In Normal Movie or S&Q (sm == 3), cleanly restarts ImgSetMovieEE -> MprEnterRec(shoot_mode).
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef HOST_TEST
typedef unsigned long      u64;
#else
typedef unsigned long long u64;
#endif
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_t_)(void);
typedef u64   (*tid_t_)(void);
typedef void  (*void_fn_t)(void);
typedef u32   (*reqid_t_)(void);
typedef void  (*ipc2_t_)(const void *in, void *out);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*ccache_t)(int dir, u64 addr, u32 size);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef void  (*prop_notify_t)(u32 prop_id);

struct sq2m_label_slot {
    u32  va_a;
    u32  va_b;
    u32  exp_a;
    u32  exp_b;
    char text[24];
};

#ifndef SQ2M_INLINE_HOST_POOL
#include "sq240p_menu_pool.h"
#endif
#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

#define SQ2M_MAGIC          0x4D325153u /* 'SQ2M' */
#define SQ2M_VERSION        1u
#define SQ2M_NCHOICES       2u
#define SQ2M_UX_SRC         62u         /* Non-overlapping UXMB source ID (after RS_LAB=61) */

#define SQ2M_CP_REG_ADDR    0x00117000UL /* Constant 'SQ24' sentinel @ +0x00; live enable @ +0x04! */
#define SQ2M_CP_SENTINEL    0x53513234u  /* 'SQ24' */
#define SQ2M_CP_CFG_EXPECT  0x010B020Bu  /* struct.pack("<4B", 11, 2, 11, 1) @ 0x00117040 */
#define SQ2M_REG_ON         0x53513234u  /* 'SQ24' */
#define SQ2M_REG_OFF        0x46460000u  /* Off -> 100% stock 1920x1080 120p/100p */
#define SQ2M_LM_REG_OFF     0x00459F08UL /* libmpr.so RW .bss toggle word */
#define SQ2M_LIBSC_MIN_RX   0x00014000UL

#define SQ2M_DMM_MAX_RETRIES 10u
#define SQ2M_DMM_RETRY_NS    15000000L

/* Ver. 2.01 appFw shoot_mode masks:
 *   0x0801F000 = Normal Movie (bits 12..16, 27)
 *   0x103E0000 = S&Q Mode     (bits 17..21, 28)
 *   Combined   = 0x183FF000   (excludes Time-Lapse 0x27C00000!) */
#define SQ2M_MOVIE_OR_SQ_MASK 0x183FF000u

static inline int sq2m_is_movie_or_sq(u32 smode) {
    return (smode <= 29u) && (((SQ2M_MOVIE_OR_SQ_MASK >> smode) & 1u) != 0u);
}

static inline int sq2m_mpr_enter_err_ok(u32 e) {
    return (e == 0u || e == 0xbau || e == 0xbbu || e == 0xbdu || e == 0xbeu) ? 1 : 0;
}

/* Telemetry error codes (dw[6]) */
#define SQ2M_ERR_OK          0u
#define SQ2M_ERR_BAD_ALIAS   1u
#define SQ2M_ERR_REC_ACTIVE  2u
#define SQ2M_ERR_BAD_MODE    3u
#define SQ2M_ERR_UVC_ACTIVE  4u
#define SQ2M_ERR_BUSY        5u
#define SQ2M_ERR_NO_SENCORE  6u
#define SQ2M_ERR_NO_LIBMPR   7u
#define SQ2M_ERR_NO_DRV      8u
#define SQ2M_ERR_DMM_ALLOC   9u
#define SQ2M_ERR_DMA_RD      10u
#define SQ2M_ERR_DMA_WR      11u
#define SQ2M_ERR_VERIFY      12u
#define SQ2M_ERR_QUIESCE     13u
#define SQ2M_ERR_RESTART     14u

#ifndef HOST_TEST
#define SQ2M_DMB_ISH() __asm__ volatile("dmb ish" ::: "memory")
#define SQ2M_DSB_SY()  __asm__ volatile("dsb sy"  ::: "memory")
#else
#define SQ2M_DMB_ISH() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define SQ2M_DSB_SY()  __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif

struct sq2m_hdr {
    u32 magic, version;
    u64 base;
    u64 data;
    u32 e_avail, e_get, e_set, e_commit, rows, nrows;
    u32 e_cond, e_putback, pad[2];
};
_Static_assert(sizeof(struct sq2m_hdr) == 0x40u, "sq2m_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct sq2m_hdr, e_putback) == 0x34u, "e_putback @ +0x34");

/*
 * First 6 u32 words match reclaim_pb_loader summary verbatim:
 *   dw[0..5]:  staged, gets, commits, last, label, label_id
 * Extended Level 36 telemetry (-DPB_DATA_WORDS=16):
 *   dw[6..15]: err, last_sm, last_alias, cur_mode, ok_cnt, fail_cnt,
 *              drv_present, cp_en_val, lm_reg_val, toast_sent
 */
struct sq2m_data {
    volatile u32 staged;        /* dw[0]  +0x00 */
    volatile u32 gets;          /* dw[1]  +0x04 */
    volatile u32 commits;       /* dw[2]  +0x08 */
    volatile u32 last;          /* dw[3]  +0x0c */
    volatile u32 label;         /* dw[4]  +0x10 */
    volatile u32 label_id;      /* dw[5]  +0x14 */
    volatile u32 err;           /* dw[6]  +0x18 */
    volatile u32 last_sm;       /* dw[7]  +0x1c */
    volatile u32 last_alias;    /* dw[8]  +0x20 */
    volatile u32 cur_mode;      /* dw[9]  +0x24: 0=Off (Stock 120p), 1=On (240p/200p) [Wake-Heal peer ABI!] */
    volatile u32 ok_cnt;        /* dw[10] +0x28 */
    volatile u32 fail_cnt;      /* dw[11] +0x2c */
    volatile u32 drv_present;   /* dw[12] +0x30: 1 iff CP 'SQ24' + cfg verified */
    volatile u32 cp_en_val;     /* dw[13] +0x34: last verified CP 0x00117004 */
    volatile u32 lm_reg_val;    /* dw[14] +0x38: last verified libmpr+0x459F08 */
    volatile u32 toast_sent;    /* dw[15] +0x3c */
    volatile u32 busy;          /* +0x40 */
    volatile u32 putback_calls; /* +0x44 */
    u64          libsencore_base;
    u64          libmpr_base;
    u64          rec_labels[2u * SQ2M_NLABELS];
};
_Static_assert(__builtin_offsetof(struct sq2m_data, cur_mode) == 0x24u, "cur_mode @ +0x24 (Wake-Heal peer ABI)");
_Static_assert(sizeof(struct sq2m_data) <= 4096u, "sq2m_data must fit in 4 KB page");

static u32 sq2m_mode_from_alias(u32 alias) {
    for (u32 i = 0u; i < SQ2M_NCHOICES; i++) {
        if (SQ2M_ALIASES[i] == alias) return i;
    }
    return 99u;
}

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct sq2m_hdr H = {
    SQ2M_MAGIC, SQ2M_VERSION, 0UL, 0UL,
    0x40u, 0x80u, 0xc0u, 0x100u, 0u, SQ2M_NCHOICES,
    0x140u, 0x180u, { 0u, 0u }
};
#define FN(type, addr) ((type)(H.base + (addr)))
#define DATA() ((volatile struct sq2m_data *)H.data)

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

static int prologue_ok(u64 base, u64 off, const u32 *want, u32 n) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != want[k]) return 0;
    }
    return 1;
}

static int parse_hex(const char *s, u64 *out, const char **end) {
    u64 v = 0UL;
    u32 n = 0u;
    for (;;) {
        char c = s[n];
        u64 d;
        if (c >= '0' && c <= '9') d = (u64)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u64)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u64)(c - 'A' + 10);
        else break;
        v = (v << 4) | d;
        n++;
    }
    if (!n) return 0;
    *out = v;
    *end = s + n;
    return 1;
}

static int ends_with(const char *s, u32 n, const char *suf, u32 m) {
    if (m > n) return 0;
    for (u32 i = 0u; i < m; i++) {
        if (s[n - m + i] != suf[i]) return 0;
    }
    return 1;
}

__attribute__((noinline)) static void find_lib_bases(u64 *out_mpr, u64 *out_sc) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_mpr[]  = "/libmpr.so";
    static const char s_sc[]   = "/libsencore.so";
    volatile struct sq2m_data *d = DATA();
    u64 cm = __atomic_load_n(&d->libmpr_base, __ATOMIC_ACQUIRE);
    u64 cs = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cm && cs) { *out_mpr = cm; *out_sc = cs; return; }

    long fd = sc3(56, -100, (long)s_maps, 0);
    if (fd < 0) { *out_mpr = cm; *out_sc = cs; return; }

    u8 rbuf[512];
    char line[256];
    u32 ln = 0u;
    int over = 0;
    u64 mpr_base = cm;
    int bss_rw = mpr_base ? 1 : 0;
    u64 sc_base = cs;

    for (;;) {
        long r = sc3(63, fd, (long)rbuf, (long)sizeof(rbuf));
        if (r <= 0) break;
        for (long i = 0; i < r; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') {
                if (ln + 1u < sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            line[ln] = '\0';
            if (!over && ln > 20u) {
                u64 lo = 0UL, hi = 0UL, foff = 0UL;
                const char *p = line;
                if (parse_hex(p, &lo, &p) && *p == '-' && parse_hex(p + 1, &hi, &p) && *p == ' ') {
                    const char *perms = p + 1;
                    if (perms[0] && perms[1] && perms[2] && perms[3] && perms[4] == ' ') {
                        if (parse_hex(perms + 5, &foff, &p)) {
                            if (!mpr_base && foff == 0UL && perms[0] == 'r' && perms[2] == 'x' &&
                                ends_with(line, ln, s_mpr, 10u)) {
                                mpr_base = lo;
                            }
                            if (mpr_base && !bss_rw && perms[0] == 'r' && perms[1] == 'w' &&
                                lo <= mpr_base + SQ2M_LM_REG_OFF && mpr_base + SQ2M_LM_REG_OFF + 4UL <= hi) {
                                bss_rw = 1;
                            }
                            if (!sc_base && foff == 0UL && perms[0] == 'r' && perms[2] == 'x' &&
                                lo + SQ2M_LIBSC_MIN_RX <= hi && ends_with(line, ln, s_sc, 14u)) {
                                sc_base = lo;
                            }
                        }
                    }
                }
            }
            ln = 0u;
            over = 0;
        }
    }
    sc1(57, fd);

    if (mpr_base && bss_rw && *(const volatile u32 *)mpr_base == 0x464c457fu) {
        __atomic_store_n(&d->libmpr_base, mpr_base, __ATOMIC_RELEASE);
    } else {
        mpr_base = 0UL;
    }
    if (sc_base && *(const volatile u32 *)sc_base == 0x464c457fu) {
        __atomic_store_n(&d->libsencore_base, sc_base, __ATOMIC_RELEASE);
    } else {
        sc_base = 0UL;
    }
    *out_mpr = mpr_base;
    *out_sc  = sc_base;
}

struct sq2m_sc_io {
    alloc_t  alloc;
    free_t   free_;
    xfer_t   xfer;
    ccache_t ccache;
};

static int resolve_sencore(u64 sb, struct sq2m_sc_io *io) {
    if (sb &&
        prologue_ok(sb, LIBSC_ALLOC,  G_SC_ALLOC,  4u) &&
        prologue_ok(sb, LIBSC_FREE,   G_SC_FREE,   4u) &&
        prologue_ok(sb, LIBSC_CCACHE, G_SC_CCACHE, 4u) &&
        prologue_ok(sb, LIBSC_XFER,   G_SC_XFER,   4u)) {
        io->alloc  = (alloc_t)(sb + LIBSC_ALLOC);
        io->free_  = (free_t)(sb + LIBSC_FREE);
        io->ccache = (ccache_t)(sb + LIBSC_CCACHE);
        io->xfer   = (xfer_t)(sb + LIBSC_XFER);
        return 1;
    }
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) return 0;
    dlsym_t ds = FN(dlsym_t, APPFW_DLSYM);
    static const char s_alloc[]  = "_Z9dmm_allocjPj";
    static const char s_free[]   = "_Z8dmm_freej";
    static const char s_xfer[]   = "sen_dma_transfer";
    static const char s_ccache[] = "_Z20sen_control_cache_cpimj";
    io->alloc  = (alloc_t)ds(0, s_alloc);
    io->free_  = (free_t)ds(0, s_free);
    io->xfer   = (xfer_t)ds(0, s_xfer);
    io->ccache = (ccache_t)ds(0, s_ccache);
    return (io->alloc && io->free_ && io->xfer && io->ccache) ? 1 : 0;
}

static u32 read_sysmode(void) {
    if (H.base < 0x10000UL || !prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 2u)) return 0u;
    u32 *p = FN(mode_t_, APPFW_SYSTEM_MODE)();
    return p ? *p : 0u;
}

static u32 read_rec_status(void) {
    if (H.base < 0x10000UL || !prologue_ok(H.base, APPFW_REC_STAT_FN, G_RECSTAT, 2u)) return 1u;
    u32 *p = FN(mode_t_, APPFW_REC_STAT_FN)();
    return p ? *p : 1u;
}

static int read_movie_or_sq_mode(u32 *out_shoot_mode) {
    if (H.base < 0x10000UL || !prologue_ok(H.base, APPFW_SHOOT_MODE_FN, G_SHOOTMODE, 2u)) return 0;
    u32 *p = FN(mode_t_, APPFW_SHOOT_MODE_FN)();
    if (!p) return 0;
    u32 v = *p;
    if (out_shoot_mode) *out_shoot_mode = v;
    return sq2m_is_movie_or_sq(v);
}

static int uvc_streaming_active(void) {
    if (H.base < 0x10000UL || !prologue_ok(H.base, APPFW_UVC_MODE_FN, G_UVC_MODE, 5u)) return 0;
    return (*(const volatile u32 *)(H.base + APPFW_UVC_MODE_OFF) != 0u) ? 1 : 0;
}

static int movie_switch_prologues_ok(void) {
    if (H.base < 0x10000UL) return 0;
    return prologue_ok(H.base, APPFW_MODEL_GET_TID_FN,         G_GET_TID,       2u) &&
           prologue_ok(H.base, APPFW_RELEASE_MODEL_MUTEX_FN,   G_REL_MMUTEX,    2u) &&
           prologue_ok(H.base, APPFW_RESTRAINT_MODEL_MUTEX_FN, G_RES_MMUTEX,    2u) &&
           prologue_ok(H.base, APPFW_GET_IMG_REQ_ID_FN,        G_GET_REQ_ID,    2u) &&
           prologue_ok(H.base, APPFW_IMG_SET_STILL_EE_FN,      G_SET_STILL_EE,  2u) &&
           prologue_ok(H.base, APPFW_IMG_SET_MOVIE_EE_FN,      G_SET_MOVIE_EE,  2u) &&
           prologue_ok(H.base, APPFW_MPR_EXIT_REC_FN,          G_MPR_EXIT_REC,  2u) &&
           prologue_ok(H.base, APPFW_MPR_ENTER_REC_FN,         G_MPR_ENTER_REC, 2u);
}

static int model_lock_is_owned(void) {
    u64 tid = FN(tid_t_, APPFW_MODEL_GET_TID_FN)();
    u64 owner = *(const volatile u64 *)(H.base + APPFW_MODEL_LOCK_OWNER);
    return (tid != 0UL && owner == tid) ? 1 : 0;
}

static void call_release_model_mutex(void)   { FN(void_fn_t, APPFW_RELEASE_MODEL_MUTEX_FN)(); }
static void call_restraint_model_mutex(void) { FN(void_fn_t, APPFW_RESTRAINT_MODEL_MUTEX_FN)(); }
static u32  call_get_img_req_id(void)        { return FN(reqid_t_, APPFW_GET_IMG_REQ_ID_FN)(); }

static void call_img_set_still_ee(u32 req_id, u32 *out_err) {
    u32 in[2] = { req_id, 0u }; *out_err = 1u;
    FN(ipc2_t_, APPFW_IMG_SET_STILL_EE_FN)(in, out_err);
}
static void call_img_set_movie_ee(u32 req_id, u32 *out_err) {
    u32 in[2] = { req_id, 0u }; *out_err = 1u;
    FN(ipc2_t_, APPFW_IMG_SET_MOVIE_EE_FN)(in, out_err);
}
static void call_mpr_exit_rec(u32 *out_err) {
    u32 in[2] = { 0u, 0u }; *out_err = 1u;
    FN(ipc2_t_, APPFW_MPR_EXIT_REC_FN)(in, out_err);
}
static void call_mpr_enter_rec(u32 shoot_mode, u32 *out_err) {
    u32 in[8] = { shoot_mode, 0u, 0u, 0u, 0u, 0u, 0u, 0u }; *out_err = 1u;
    FN(ipc2_t_, APPFW_MPR_ENTER_REC_FN)(in, out_err);
}

static void sleep_retry(void) {
    struct { long sec, nsec; } ts = { 0L, SQ2M_DMM_RETRY_NS };
    sc2(101, (long)&ts, 0L);
}

static u32 dmm_rw_sq24_enable(const struct sq2m_sc_io *io, u32 write_val, u32 do_write, u32 *out_en) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    int yielded = scope_dmm_yield_acquire((sdy_u64)H.base);
    u32 handle = 0u;
    u64 phys = 0UL;
    u32 max_tries = do_write ? SQ2M_DMM_MAX_RETRIES : 4u;
    for (u32 r = 0u; r < max_tries; r++) {
        handle = 0u;
        phys = io->alloc(4096u, &handle);
        if (phys) break;
        sleep_retry();
    }
    if (!phys) {
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return SQ2M_ERR_DMM_ALLOC;
    }
    if ((phys & 0x3fUL) || phys < 0x400000000UL || phys + 4096UL > 0x500000000UL) {
        io->free_(handle);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return SQ2M_ERR_DMM_ALLOC;
    }

    long fd_sync = sc3(56, -100, (long)s_mem, 2 | 0x101000); /* O_RDWR | O_SYNC */
    if (fd_sync < 0) {
        io->free_(handle);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return SQ2M_ERR_DMA_RD;
    }
    u64 lead   = phys & 0xfffUL;
    u64 maplen = (lead + 4096UL + 0xfffUL) & ~0xfffUL;
    long m_dma = sc6(222, 0, (long)maplen, 3, 1, fd_sync, (long)(phys - lead));
    if ((m_dma & 0xfffL) != 0 || (u64)m_dma >= 0xfffffffffffff000UL) {
        sc1(57, fd_sync);
        io->free_(handle);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return SQ2M_ERR_DMA_RD;
    }
    volatile u8 *buf = (volatile u8 *)(m_dma + (long)lead);
    u32 err = SQ2M_ERR_OK;

    /* 1. Read 128 B @ 0x00117000: verify sentinel (+0x00 == 'SQ24') AND cfg (+0x40 == [11,2,11,1])! */
    io->ccache(0, SQ2M_CP_REG_ADDR, 128u);
    if (io->xfer(0u, SQ2M_CP_REG_ADDR, phys, 128u) != 0u) {
        err = SQ2M_ERR_DMA_RD;
        goto cleanup;
    }
    SQ2M_DSB_SY();
    u32 sent   = *(const volatile u32 *)(buf + 0x00UL);
    u32 en_cur = *(const volatile u32 *)(buf + 0x04UL);
    u32 cfg0   = *(const volatile u32 *)(buf + 0x40UL);
    if (out_en) *out_en = en_cur;

    if (sent != SQ2M_CP_SENTINEL || cfg0 != SQ2M_CP_CFG_EXPECT) {
        err = SQ2M_ERR_NO_DRV;
        goto cleanup;
    }
    if (!do_write) goto cleanup;

    /* 2. RMW ONLY +0x04 (preserving +0x00 == 'SQ24' and +0x08..+0x3f) + mandatory CP L1D+L2 invalidate */
    *(volatile u32 *)(buf + 0x04UL) = write_val;
    SQ2M_DSB_SY();
    if (io->xfer(1u, phys, SQ2M_CP_REG_ADDR, 64u) != 0u) {
        err = SQ2M_ERR_DMA_WR;
        goto cleanup;
    }
    io->ccache(1, SQ2M_CP_REG_ADDR, 64u);

    /* 3. Readback verify into 64B-aligned phys+0x80 */
    *(volatile u32 *)(buf + 0x84UL) = ~write_val;
    SQ2M_DSB_SY();
    io->ccache(0, SQ2M_CP_REG_ADDR, 64u);
    if (io->xfer(0u, SQ2M_CP_REG_ADDR, phys + 0x80UL, 64u) != 0u) {
        err = SQ2M_ERR_DMA_RD;
        goto cleanup;
    }
    SQ2M_DSB_SY();
    u32 rb_sent = *(const volatile u32 *)(buf + 0x80UL);
    u32 rb_en   = *(const volatile u32 *)(buf + 0x84UL);
    if (rb_sent != SQ2M_CP_SENTINEL || rb_en != write_val) {
        err = SQ2M_ERR_VERIFY;
        goto cleanup;
    }
    if (out_en) *out_en = rb_en;

cleanup:
    sc2(215, m_dma, (long)maplen);
    sc1(57, fd_sync);
    io->free_(handle);
    if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
    return err;
}

static void notify_leaf_sid(void) {
    if (H.base < 0x10000UL) return;
    if (*(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP) < 0x10000UL) return;
    if (!*(const volatile u64 *)(H.base + APPFW_PROP_READY1) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_READY2) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS)) return;
    if (prologue_ok(H.base, APPFW_PROP_NOTIFY1, G_PROP1, 4u)) {
        FN(prop_notify_t, APPFW_PROP_NOTIFY1)(SQ2M_LEAF_SID);
    }
}

static void sq2m_post_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (ux_post_toast((ux_u64)H.base, SQ2M_UX_SRC, prio, accent, dur_ms,
                      UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg)) {
        if (prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 4u)) {
            u64 dsb_va = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
            if (dsb_va == H.base + APPFW_DRAW_STATE_B_OFF) {
                *(volatile u32 *)dsb_va = 1u;
            }
        }
        DATA()->toast_sent++;
    }
}

__attribute__((noinline)) static u32 label_init_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct sq2m_data *d = DATA();
    if (H.base < 0x10000UL || !prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 2u;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) return 0u;

    u64 a  = (u64)FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 0u;

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[SQ2M_NLABELS];
    for (u32 i = 0u; i < SQ2M_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + SQ2M_LABELS[i].va_a);
        if (!(cur_a == SQ2M_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (SQ2M_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + SQ2M_LABELS[i].va_b);
            if (!(cur_b == SQ2M_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int id = mk((void *)table, SQ2M_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < SQ2M_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + SQ2M_LABELS[i].va_a)) != 4) { code = 5u; break; }
        if (SQ2M_LABELS[i].va_b) {
            if (sc4(68, fd, (long)&v, 4, (long)(H.base + SQ2M_LABELS[i].va_b)) != 4) { code = 5u; break; }
        }
    }
    sc1(57, fd);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void ensure_labels(void) {
    volatile struct sq2m_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        u32 zero = 0u;
        if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            u32 r = label_init_once();
            __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
        }
    }
}

struct sq2m_sys_ctx {
    struct sq2m_sc_io io;
    volatile u32     *lm_ptr;
};

static u32 sys_init(struct sq2m_sys_ctx *ctx) {
    ctx->lm_ptr = 0;
    u64 mpr_base = 0UL, sc_base = 0UL;
    find_lib_bases(&mpr_base, &sc_base);
    if (!resolve_sencore(sc_base, &ctx->io)) return SQ2M_ERR_NO_SENCORE;
    if (!mpr_base) return SQ2M_ERR_NO_LIBMPR;
    ctx->lm_ptr = (volatile u32 *)(mpr_base + SQ2M_LM_REG_OFF);
    return SQ2M_ERR_OK;
}
static u32 sys_cp_rw(struct sq2m_sys_ctx *ctx, u32 write_val, u32 do_write, u32 *out_en) {
    return dmm_rw_sq24_enable(&ctx->io, write_val, do_write, out_en);
}
#else
extern struct sq2m_data g_sq2m_host_data;
#define DATA() (&g_sq2m_host_data)
extern u32           host_read_sysmode(void);
extern u32           host_read_rec_status(void);
extern u32           host_read_shoot_mode(void);
extern u32           host_read_uvc_mode(void);
extern int           host_model_lock_owned(void);
extern void          host_release_model_mutex(void);
extern void          host_restraint_model_mutex(void);
extern u32           host_get_img_req_id(void);
extern void          host_img_set_still_ee(u32 req_id, u32 *out_err);
extern void          host_img_set_movie_ee(u32 req_id, u32 *out_err);
extern void          host_mpr_exit_rec(u32 *out_err);
extern void          host_mpr_enter_rec(u32 shoot_mode, u32 *out_err);
extern u32           host_cp_rw_enable(u32 write_val, u32 do_write, u32 *out_en);
extern volatile u32 *host_lm_reg_ptr(void);
extern void          host_post_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern void          host_notify_sid(void);
extern void          host_ensure_labels(void);
#define read_sysmode()                   host_read_sysmode()
#define read_rec_status()                host_read_rec_status()
static int read_movie_or_sq_mode(u32 *out_sm) {
    u32 v = host_read_shoot_mode();
    if (out_sm) *out_sm = v;
    return sq2m_is_movie_or_sq(v);
}
static int  uvc_streaming_active(void) { return (host_read_uvc_mode() != 0u) ? 1 : 0; }
static int  movie_switch_prologues_ok(void) { return 1; }
static int  model_lock_is_owned(void) { return host_model_lock_owned(); }
static void call_release_model_mutex(void) { host_release_model_mutex(); }
static void call_restraint_model_mutex(void) { host_restraint_model_mutex(); }
static u32  call_get_img_req_id(void) { return host_get_img_req_id(); }
static void call_img_set_still_ee(u32 r, u32 *e) { host_img_set_still_ee(r, e); }
static void call_img_set_movie_ee(u32 r, u32 *e) { host_img_set_movie_ee(r, e); }
static void call_mpr_exit_rec(u32 *e) { host_mpr_exit_rec(e); }
static void call_mpr_enter_rec(u32 sm, u32 *e) { host_mpr_enter_rec(sm, e); }
#define sq2m_post_toast(m, p, a, d) do { host_post_toast((m),(p),(a),(d)); DATA()->toast_sent++; } while (0)
#define notify_leaf_sid()           host_notify_sid()
#define ensure_labels()             host_ensure_labels()

struct sq2m_sys_ctx { volatile u32 *lm_ptr; };
static u32 sys_init(struct sq2m_sys_ctx *ctx) {
    ctx->lm_ptr = host_lm_reg_ptr();
    return ctx->lm_ptr ? SQ2M_ERR_OK : SQ2M_ERR_NO_LIBMPR;
}
static u32 sys_cp_rw(struct sq2m_sys_ctx *ctx, u32 write_val, u32 do_write, u32 *out_en) {
    (void)ctx;
    int yielded = scope_dmm_yield_acquire(0ULL);
    u32 err = host_cp_rw_enable(write_val, do_write, out_en);
    if (yielded) scope_dmm_yield_release(0ULL);
    return err;
}
#endif

struct sq2m_movie_ctx {
    u32 shoot_mode;
    int released_lock;
    int quiesced;
};

__attribute__((noinline)) static int sq2m_movie_quiesce(u32 shoot_mode, struct sq2m_movie_ctx *mq) {
    mq->shoot_mode = shoot_mode;
    mq->released_lock = 0;
    mq->quiesced = 0;
    if (!movie_switch_prologues_ok()) return 0;

    if (model_lock_is_owned()) {
        call_release_model_mutex();
        mq->released_lock = 1;
    }

    u32 mpr_err = 1u;
    call_mpr_exit_rec(&mpr_err);
    if (mpr_err != 0u) {
        if (mq->released_lock) { call_restraint_model_mutex(); mq->released_lock = 0; }
        return 0;
    }

    u32 req_id = call_get_img_req_id();
    u32 ee_err = 1u;
    call_img_set_still_ee(req_id, &ee_err);
    if (ee_err != 0u) {
        u32 re_err = 1u;
        call_mpr_enter_rec(shoot_mode, &re_err);
        if (mq->released_lock) { call_restraint_model_mutex(); mq->released_lock = 0; }
        return 0;
    }
    mq->quiesced = 1;
    return 1;
}

__attribute__((noinline)) static int sq2m_movie_restart(struct sq2m_movie_ctx *mq) {
    if (!mq->quiesced) return 1;
    u32 req_id = call_get_img_req_id();
    u32 ee_err = 1u;
    call_img_set_movie_ee(req_id, &ee_err);

    u32 mpr_err = 1u;
    call_mpr_enter_rec(mq->shoot_mode, &mpr_err);

    if (mq->released_lock) { call_restraint_model_mutex(); mq->released_lock = 0; }
    mq->quiesced = 0;
    return (ee_err == 0u && sq2m_mpr_enter_err_ok(mpr_err)) ? 1 : 0;
}

static u32 do_commit_inner(u32 alias) {
    volatile struct sq2m_data *d = DATA();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;
    d->last_alias = alias;
    u32 sm = read_sysmode();
    d->last_sm = sm;

    u32 target = sq2m_mode_from_alias(alias);
    if (target >= SQ2M_NCHOICES && st >= 1u && st <= SQ2M_NCHOICES) {
        target = st - 1u;
    }
    if (target >= SQ2M_NCHOICES) {
        d->err = SQ2M_ERR_BAD_ALIAS;
        d->fail_cnt++;
        return 0u;
    }
    if (read_rec_status() != 0u) {
        d->err = SQ2M_ERR_REC_ACTIVE;
        d->fail_cnt++;
        sq2m_post_toast("240P * STOP REC FIRST", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    u32 shoot_mode = 0u;
    if (sm != 2u && sm != 3u) {
        d->err = SQ2M_ERR_BAD_MODE;
        d->fail_cnt++;
        sq2m_post_toast("240P * STILLS, MOVIE OR S&Q", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    if (sm == 3u && !read_movie_or_sq_mode(&shoot_mode)) {
        d->err = SQ2M_ERR_BAD_MODE;
        d->fail_cnt++;
        sq2m_post_toast("240P * NOT IN TIME-LAPSE", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    if (uvc_streaming_active()) {
        d->err = SQ2M_ERR_UVC_ACTIVE;
        d->fail_cnt++;
        sq2m_post_toast("240P * UVC ACTIVE", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }

    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        d->err = SQ2M_ERR_BUSY;
        d->fail_cnt++;
        return 0u;
    }

    struct sq2m_sys_ctx ctx;
    u32 err = sys_init(&ctx);
    u32 cp_cur = 0u, cp_out = 0u;
    u32 want_val = target ? SQ2M_REG_ON : SQ2M_REG_OFF;
    struct sq2m_movie_ctx mq = { shoot_mode, 0, 0 };

    if (err != SQ2M_ERR_OK) goto done;

    /* 1. Pre-flight read-only CP probe (verifies sq240p_cp_c2_v1 sentinel + cfg BEFORE any write!) */
    err = sys_cp_rw(&ctx, 0u, 0u, &cp_cur);
    if (err != SQ2M_ERR_OK) {
        d->drv_present = 0u;
        goto done;
    }
    d->drv_present = 1u;
    d->cp_en_val   = cp_cur;

    /* 2. Quiesce Movie / S&Q encoder + CP pipeline cleanly if currently in Movie/S&Q */
    if (sm == 3u) {
        if (!sq2m_movie_quiesce(shoot_mode, &mq)) {
            err = SQ2M_ERR_QUIESCE;
            goto done;
        }
    }

    /* 3. Stage 1: Write CP 0x00117004 (preserving constant 0x00117000 == 'SQ24') + readback verify */
    err = sys_cp_rw(&ctx, want_val, 1u, &cp_out);
    if (err != SQ2M_ERR_OK) goto restart_and_done;

    /* 4. Stage 2: Write libmpr+0x459F08 + DMB ISH + readback verify (roll back CP on fault!) */
    *ctx.lm_ptr = want_val;
    SQ2M_DMB_ISH();
    u32 lm_rb = *ctx.lm_ptr;
    if (lm_rb != want_val) {
        (void)sys_cp_rw(&ctx, cp_cur, 1u, &cp_out);
        err = SQ2M_ERR_VERIFY;
        goto restart_and_done;
    }

    d->cp_en_val  = cp_out;
    d->lm_reg_val = lm_rb;
    d->cur_mode   = target;
    d->last       = alias;

restart_and_done:
    if (sm == 3u) {
        if (!sq2m_movie_restart(&mq) && err == SQ2M_ERR_OK) {
            err = SQ2M_ERR_RESTART;
        }
    }

done:
    d->err = err;
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    if (err == SQ2M_ERR_OK) {
        d->ok_cnt++;
        notify_leaf_sid();
        if (target) {
            sq2m_post_toast("240P SLOW-MO * ON (USE 120P)", UX_PRIO_ACTION, UX_ACCENT_TEAL, 2000u);
        } else {
            sq2m_post_toast("240P SLOW-MO * OFF (STOCK 120P)", UX_PRIO_ACTION, UX_ACCENT_SLATE, 1800u);
        }
        return 1u;
    }
    d->fail_cnt++;
    if (err == SQ2M_ERR_NO_DRV) {
        sq2m_post_toast("240P * NEEDS --lab-sq240p", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
    } else if (err == SQ2M_ERR_DMM_ALLOC) {
        sq2m_post_toast("240P * CP BUSY, RETRY", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
    } else {
        sq2m_post_toast("240P * SWITCH FAILED", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
    }
    return 0u;
}

/* ============================================================================
 * Exported Level 37 Menu Callbacks (Exact Section Order!)
 * ============================================================================ */

#ifndef HOST_TEST
__attribute__((section(".text.1avail"), used))
#endif
int sq2m_avail(void) {
    ensure_labels();
    /* Sony Ver. 2.01 ABI: 0 = ENABLED / SELECTABLE, 1 = DISABLED / GREYED OUT! */
    if (read_rec_status() != 0u) return 1;
    u32 sm = read_sysmode();
    return (sm == 2u || sm == 3u) ? 0 : 1;
}

/* 100% LOCK-FREE, SYSCALL-FREE, BL-FREE! Returns raw row value 0..1 matching row+0x60. */
#ifndef HOST_TEST
__attribute__((section(".text.2get"), used))
#endif
u32 sq2m_get(void) {
    volatile struct sq2m_data *d = DATA();
    d->gets++;
    u32 s = d->staged;
    if (s >= 1u && s <= SQ2M_NCHOICES) return s - 1u;
    u32 m = d->cur_mode;
    return (m < SQ2M_NCHOICES) ? m : 0u;
}

#ifndef HOST_TEST
__attribute__((section(".text.3set"), used))
#endif
void sq2m_set(u32 raw) {
    volatile struct sq2m_data *d = DATA();
    if (raw < SQ2M_NCHOICES) {
        d->staged = raw + 1u;
    } else {
        u32 idx = sq2m_mode_from_alias(raw);
        if (idx < SQ2M_NCHOICES) d->staged = idx + 1u;
    }
}

#ifndef HOST_TEST
__attribute__((section(".text.4commit"), used))
#endif
u32 sq2m_commit(u32 alias) {
    ensure_labels();
    return do_commit_inner(alias);
}

#ifndef HOST_TEST
__attribute__((section(".text.5cond"), used))
#endif
int sq2m_cond(void) {
    ensure_labels();
    return 1;
}

/* Level 38 clean putback: restore CP 0x00117004 & libmpr+0x459F08 to OFF (Stock 120p) before unload! */
#ifndef HOST_TEST
__attribute__((section(".text.6putback"), used))
#endif
u32 sq2m_putback(void) {
    volatile struct sq2m_data *d = DATA();
    d->putback_calls++;
    if (read_rec_status() != 0u) return 0u;
    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return 0u;
    }
    struct sq2m_sys_ctx ctx;
    if (sys_init(&ctx) == SQ2M_ERR_OK) {
        u32 cp_out = 0u;
        (void)sys_cp_rw(&ctx, SQ2M_REG_OFF, 1u, &cp_out);
        if (ctx.lm_ptr) {
            *ctx.lm_ptr = SQ2M_REG_OFF;
            SQ2M_DMB_ISH();
        }
        d->cp_en_val  = cp_out;
        d->lm_reg_val = SQ2M_REG_OFF;
    }
    d->cur_mode = 0u;
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return 1u;
}
