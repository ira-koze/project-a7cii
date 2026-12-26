/*
 * ff60p_menu_block.c — Wave 20 v2: Live In-Camera Uncropped Full-Frame 4K 50p/60p Switcher (`ff60p_menu_c2_v1`)
 *                      Freestanding PIC AArch64 runtime block (Levels 36/37/38, 0 B RX cave, 0 NVRAM, 0 LSE, 0 ADRP)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Menu Placement:
 *   - Unified Hub: MENU > Tab 0 (My Menu) > Cinema Lab > FF 4K 60p
 *                  AND Cinema Lab Popup (cid=0x008, Custom Key / Fn / Main 1 & 2)
 *   - Native Slot: Dead en9=0 donor leaf 0x05aa80b0 (didx=0x441, grp=1076, sid=0x0801,
 *                  scr0=0x02e1 ENTER-to-commit, scr1=0x00d4 quick picker, st/mv=0101,
 *                  4 strictly dead-owner rows 4738..4741 @ 0x059e2038..0x059e2317 from dead grp=1424
 *                  didx=0x59e — leaves live didx=0x443 0x59e41c8 & 0x059c0bd0..0x059c0eb0 100% stock!).
 *
 * Wave 20 v2 Transactional Sync (100% Volatile RAM-Only, Strict Reverse-Order Rollback):
 *   1. CP RAM register W15_FF60P_REG @ 0x00117000 via libsencore.so sen_dma_transfer()
 *      + mandatory post-DMA sen_control_cache_cp(1, 0x00117000, 64) L1D+L2 invalidate + readback verify.
 *      Reads CP W15_ADDR_CFG @ 0x00117040 (kind in {1..4}, nprof @ +0x03) to gate 3:2/2.4:1 on nprof >= 3.
 *   2. libmpr.so RW .bss register @ libmpr_base + 0x459f04 (syncs og_multi_file_w15 50p/60p muxer/encoder):
 *        0 (Off)  -> 0x46460001 (stock 3840x2160; blocks 24p 2.4:1 bleed!)
 *        1 (16:9) -> 0x46460001 (3840x2160)
 *        2 (3:2)  -> 0x46460002 (3840x2560)
 *        3 (2.4:1)-> 0x46460003 (3840x1600)
 *   3. av-cam.bin Normal Write-Back Cacheable DRAM (:ex, /dev/mem O_RDWR NO O_SYNC @ 0x401000000 + 0x38f000):
 *      Live-patches ALL 36 4K 50p/60p descriptors/profiles (incl. HEVC +0x8c, AVC/SI +0x90, SI +0x56,
 *      16 non-280M HEVC +0x9e L5.2 0x9c) + unused size-table slot 0x38f744 (0 B overlap with og_menu_c2_v1
 *      or og_multi_file_w15_c2_v1!) + conditional 0x39181c A0-unit (>8.85 MP) when 24p OG is Off.
 *      Zero writes to av-cam.bin at boot (Default-OFF) or when switching Off <-> 16:9!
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

struct ff60_label_slot {
    u32  va_a;
    u32  va_b;
    u32  exp_a;
    u32  exp_b;
    char text[16];
};

struct ff60_av_guard {
    u32 off;
    u8  len;
    u8  pad[3];
    u8  bytes[16];
};

#ifndef FF60_INLINE_HOST_POOL
#include "ff60p_menu_pool.h"
#endif
#include "ux_toast_bus.h"
#include "natv_card_bus.h"
#include "scope_dmm_yield.h"

#define FF60_MAGIC          0x50303646u /* 'F60P' */
#define FF60_NCHOICES       4u
#define FF60_CP_REG_ADDR    0x00117000UL
#define FF60_CP_CFG_ADDR    0x00117040UL
#define FF60_REG_OFF        0x46460000u
#define FF60_REG_16X9       0x46460001u
#define FF60_REG_3X2        0x46460002u
#define FF60_REG_241        0x46460003u

#define FF60_AV_PHYS        0x401000000UL
#define FF60_AV_WIN_BASE    0x0038f000UL
#define FF60_AV_WIN_LEN     0x00042000UL
#define FF60_A0_UNIT_OFF    0x0039181cUL
#define FF60_PRO_LV0_OFF    0x003c58baUL /* 0x3c581c + 0x9e (HEVC 60p 200M->280M Pro-BR) */
#define FF60_PRO_LV1_OFF    0x003c59baUL /* 0x3c591c + 0x9e (HEVC 50p 200M->280M Pro-BR) */
#define FF60_HEVC_L60       0xb4u
#define FF60_LM_REG_OFF     0x00459f04UL
#define FF60_LIBSC_MIN_RX   0x00014000UL

#define FF60_ERR_OK          0u
#define FF60_ERR_BAD_ALIAS   1u
#define FF60_ERR_REC_ACTIVE  2u
#define FF60_ERR_NO_DRV      3u
#define FF60_ERR_NO_SENCORE  4u
#define FF60_ERR_DMM_ALLOC   5u
#define FF60_ERR_DMA_RD      6u
#define FF60_ERR_DMA_WR      7u
#define FF60_ERR_VERIFY      8u
#define FF60_ERR_BUSY        9u
#define FF60_ERR_UNSUP_PROF  10u
#define FF60_ERR_LIBMPR      11u
#define FF60_ERR_AVCAM_MAP   12u
#define FF60_ERR_AVCAM_GUARD 13u
#define FF60_ERR_AVCAM_WR    14u
#define FF60_ERR_NOT_STILLS  15u
#define FF60_ERR_UVC_ACTIVE  16u
#define FF60_ERR_QUIESCE      17u
#define FF60_ERR_RESTART      18u
#define FF60_ERR_APSC_ON      19u /* FF 4K 60p refused while APS-C S35 == ON */
#define FF60_ERR_FMT_CONFLICT 20u /* 3:2 OG + XAVC S-I 4K refused while og_menu holds A0_57K (0x0477 CD overflow!) */

#define FF60_MOV_FMT_XAVC_SI_4K 9u
#define FF60_MOV_FMT_INVALID    12u
#define FF60_APSC_OFF           0u
#define FF60_APSC_AUTO          1u
#define FF60_APSC_ON            2u
#define FF60_PROXY_ON           0u
#define FF60_PROXY_OFF          1u

/* Exact Ver. 2.01 appFw.so is_movie_mode (0x02d464e4): bits 12..16, 27 = Normal Movie only (excludes S&Q & Time-lapse) */
#define FF60_NORMAL_MOVIE_MASK 0x0801f000u

static inline int ff60_is_normal_movie_shoot_mode(u32 smode) {
    return (smode <= 29u) && (((FF60_NORMAL_MOVIE_MASK >> smode) & 1u) != 0u);
}

/* Exact Ver. 2.01 sequence_set_movie_format::comEnterRec (0x03450e64..0x03450e88) non-fatal media/slot codes */
static inline int ff60_mpr_enter_err_ok(u32 e) {
    return (e == 0u || e == 0xbau || e == 0xbbu || e == 0xbdu || e == 0xbeu) ? 1 : 0;
}

#define FF60_DMM_MAX_RETRIES 10u
#define FF60_DMM_RETRY_NS    15000000L /* 15 ms */

#define PEER_FILM_LEAF_VA    0x05A22440UL
#define PEER_FILM_MAGIC      0x4D4C4946u /* 'FILM' */
#define FILM_TOAST_CAP_MAGIC 0x544D4232u /* '2BMT' */
#define FF60_ACCENT_GOLD     0u
#define FF60_ACCENT_TEAL     1u
#define FF60_ACCENT_CYAN     2u

#ifndef HOST_TEST
#define DMB_ISH() __asm__ volatile("dmb ish" ::: "memory")
#else
#define DMB_ISH() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif

struct hdr {
    u32 magic, version;
    u64 base;
    u64 data;
    u32 e_avail, e_get, e_set, e_commit, rows, nrows;
    u32 e_cond, pad[3];
};
_Static_assert(sizeof(struct hdr) == 0x40u, "hdr must be 64 bytes");

/*
 * First 6 u32 words match readcheck.c Level 36/37/38 summary printer verbatim:
 *   dw[0..5]:  staged, gets, commits, last, label, label_id
 * Extended Level 36 telemetry (-DPB_DATA_WORDS=16):
 *   dw[6..15]: err, last_sm, last_alias, cur_mode, ok_cnt, fail_cnt,
 *              drv_kind, cp_reg_val, busy, toast_sent
 */
struct data {
    volatile u32 staged;
    volatile u32 gets;
    volatile u32 commits;
    volatile u32 last;
    volatile u32 label;
    volatile u32 label_id;
    volatile u32 err;
    volatile u32 last_sm;
    volatile u32 last_alias;
    volatile u32 cur_mode;     /* 0=Off(S35), 1=16:9, 2=3:2 OG, 3=2.4:1 (default=0 Off; synced once from CP 0x00117000) */
    volatile u32 ok_cnt;
    volatile u32 fail_cnt;
    volatile u32 drv_kind;     /* cached CP 0x00117040: byte0=kind, byte1=nprof */
    volatile u32 cp_reg_val;   /* last verified W15_FF60P_REG @ 0x00117000 */
    volatile u32 busy;
    volatile u32 toast_sent;
    u64 libsencore_base;
    volatile u32 inited_mode;  /* 0 until first CP read-only sync or commit */
    volatile u32 avcam_mode;   /* 0=Stock 2160, 1=3:2 OG 2560, 2=2.4:1 1600 */
    u64 libmpr_base;
    volatile u32 lm_reg_val;   /* last written libmpr+0x459f04 */
    volatile u32 a0_owned;     /* 1 iff we temporarily upgraded dead stock 0x39181c for 3:2 OG while 24p OG was Off */
    volatile u32 pro_lv_owned; /* 1 iff we conditionally upgraded 0x3c58ba/0x3c59ba -> 0xB4 (HEVC L6.0) for 3:2 OG */
    u8           pro_lv_saved[2];
    u8           pro_lv_pad[2];
    volatile u32 avcam_sync_ok;
    volatile u32 lm_sync_ok;
    u64 rec_labels[2u * FF60_NLABELS];
};
_Static_assert(__builtin_offsetof(struct data, cur_mode)    == 0x24u, "cur_mode off (cp_wake_heal + proxy_autogate ABI)");
_Static_assert(__builtin_offsetof(struct data, inited_mode) == 0x48u, "inited_mode off");
_Static_assert(__builtin_offsetof(struct data, avcam_mode)  == 0x4cu, "avcam_mode off (proxy_autogate ABI)");
_Static_assert(sizeof(struct data) <= 4096u, "struct data must fit in 4KB page");

static const u32 A0_STOCK[4] = { 0x0000u, 0x0473u, 0x0476u, 0x0479u };
static const u32 A0_VALID[4] = { 0x0486u, 0x0474u, 0x0477u, 0x047au };
static const u32 A0_57K[4]   = { 0x0477u, 0x0486u, 0x0474u, 0x047au };

/* ------------------------------------------------------------------ Pure av-cam.bin 3-mode helpers (host + target) */

static int check_av_guards(const volatile u8 *win) {
    for (u32 k = 0u; k < FF60_AV_NGUARDS; k++) {
        const struct ff60_av_guard *g = &FF60_AV_GUARDS[k];
        u32 rel = g->off - (u32)FF60_AV_WIN_BASE;
        for (u32 i = 0u; i < g->len; i++) {
            if (win[rel + i] != g->bytes[i]) return 0;
        }
    }
    return 1;
}

static int check_av_mode(const volatile u8 *win, u32 mode) {
    const u8 *p = FF60_AV_TBL;
    u32 cur_off = 0u;
    for (;;) {
        u32 delta = (u32)p[0] | ((u32)p[1] << 8);
        u32 len   = p[2];
        p += 3;
        if (len == 0u) return 1;
        cur_off += delta;
        const u8 *exp = p + mode * len;
        for (u32 i = 0u; i < len; i++) {
            if (win[cur_off + i] != exp[i]) return 0;
        }
        p += 3u * len;
    }
}

static int detect_av_mode(const volatile u8 *win) {
    for (u32 m = 0u; m < 3u; m++) {
        if (check_av_mode(win, m)) return (int)m;
    }
    return -1;
}

static int write_av_mode(volatile u8 *win, u32 target) {
    const u8 *p = FF60_AV_TBL;
    u32 cur_off = 0u;
    for (;;) {
        u32 delta = (u32)p[0] | ((u32)p[1] << 8);
        u32 len   = p[2];
        p += 3;
        if (len == 0u) break;
        cur_off += delta;
        const u8 *src = p + target * len;
        for (u32 i = 0u; i < len; i++) {
            if (win[cur_off + i] != src[i]) win[cur_off + i] = src[i];
        }
        p += 3u * len;
    }
    DMB_ISH();
    return check_av_mode(win, target);
}

static int a0_matches(const volatile u8 *win, const u32 want[4]) {
    const volatile u32 *p = (const volatile u32 *)(win + (FF60_A0_UNIT_OFF - FF60_AV_WIN_BASE));
    for (u32 i = 0u; i < 4u; i++) {
        if (p[i] != want[i]) return 0;
    }
    return 1;
}

static int a0_write_verify(volatile u8 *win, const u32 val[4]) {
    volatile u32 *p = (volatile u32 *)(win + (FF60_A0_UNIT_OFF - FF60_AV_WIN_BASE));
    for (u32 i = 0u; i < 4u; i++) p[i] = val[i];
    DMB_ISH();
    return a0_matches(win, val);
}

static int pro_lv_write_verify(volatile u8 *win, u8 v0, u8 v1) {
    volatile u8 *p0 = win + (FF60_PRO_LV0_OFF - FF60_AV_WIN_BASE);
    volatile u8 *p1 = win + (FF60_PRO_LV1_OFF - FF60_AV_WIN_BASE);
    *p0 = v0;
    *p1 = v1;
    DMB_ISH();
    return (*p0 == v0 && *p1 == v1) ? 1 : 0;
}

static u32 mode_from_alias(u32 alias) {
    for (u32 i = 0u; i < FF60_NCHOICES; i++) {
        if (FF60_ALIASES[i] == alias) return i;
    }
    return 99u;
}

static u32 cp_reg_for_mode(u32 m) {
    if (m == 0u) return FF60_REG_OFF;
    if (m == 2u) return FF60_REG_3X2;
    if (m == 3u) return FF60_REG_241;
    return FF60_REG_16X9;
}

/* libmpr+0x459f04 value: 0x46460001 for Off AND 16:9 so og_multi_resolver_w15 never falls through to 24p 2.4:1! */
static u32 lm_reg_for_mode(u32 m) {
    if (m == 2u) return FF60_REG_3X2;
    if (m == 3u) return FF60_REG_241;
    return FF60_REG_16X9;
}

static u32 av_mode_for_mode(u32 m) {
    if (m == 2u) return 1u; /* 3:2 OG: 3840x2560 + HEVC L5.2 */
    if (m == 3u) return 2u; /* 2.4:1:  3840x1600 */
    return 0u;              /* Off or 16:9: 100% stock 3840x2160 */
}

static u32 mode_from_reg(u32 reg_val) {
    if (reg_val == FF60_REG_OFF) return 0u;
    if (reg_val == FF60_REG_3X2) return 2u;
    if (reg_val == FF60_REG_241) return 3u;
    if (reg_val == 0x00000000u || reg_val == FF60_REG_16X9) return 1u;
    return 0u;
}

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct hdr H = {
    FF60_MAGIC, 2u, 0UL, 0UL,
    0x40u, 0x80u, 0xc0u, 0x100u, 0u, FF60_NCHOICES,
    0x140u, { 0u, 0u, 0u }
};
#define FN(type, addr) ((type)(H.base + (addr)))
#define DATA() ((volatile struct data *)H.data)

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

/* Exact og_menu_block.c pattern: locate libmpr.so (r-xp foff==0 + base+0x459f04 rw-p) & libsencore.so (r-xp foff==0) */
__attribute__((noinline)) static void find_lib_bases(u64 *out_mpr, u64 *out_sc) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_mpr[]  = "/libmpr.so";
    static const char s_sc[]   = "/libsencore.so";
    volatile struct data *d = DATA();
    u64 cached_mpr = __atomic_load_n(&d->libmpr_base, __ATOMIC_ACQUIRE);
    u64 cached_sc  = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cached_mpr && cached_sc) {
        *out_mpr = cached_mpr;
        *out_sc  = cached_sc;
        return;
    }

    long fd = sc3(56, -100, (long)s_maps, 0);
    if (fd < 0) {
        *out_mpr = cached_mpr;
        *out_sc  = cached_sc;
        return;
    }

    u8 rbuf[512];
    char line[256];
    u32 ln = 0u;
    int over = 0;
    u64 mpr_base = cached_mpr;
    int bss_rw = mpr_base ? 1 : 0;
    u64 sc_base = cached_sc;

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
                                lo <= mpr_base + FF60_LM_REG_OFF && mpr_base + FF60_LM_REG_OFF + 4UL <= hi) {
                                bss_rw = 1;
                            }
                            if (!sc_base && foff == 0UL && perms[0] == 'r' && perms[2] == 'x' &&
                                lo + FF60_LIBSC_MIN_RX <= hi && ends_with(line, ln, s_sc, 14u)) {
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

struct sc_io {
    alloc_t  alloc;
    free_t   free_;
    xfer_t   xfer;
    ccache_t ccache;
};

static int resolve_sencore(u64 sb, struct sc_io *io) {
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
    if (H.base < 0x10000UL) return 0u;
    if (!prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 2u)) return 0u;
    u32 *p = FN(mode_t_, APPFW_SYSTEM_MODE)();
    return p ? *p : 0u;
}

static u32 read_rec_status(void) {
    if (H.base < 0x10000UL) return 1u; /* fail-closed if base invalid */
    if (!prologue_ok(H.base, APPFW_REC_STAT_FN, G_RECSTAT, 2u)) return 1u;
    u32 *p = FN(mode_t_, APPFW_REC_STAT_FN)();
    return p ? *p : 1u;
}

static int read_normal_movie_mode(u32 *out_shoot_mode) {
    if (H.base < 0x10000UL) return 0;
    if (!prologue_ok(H.base, APPFW_SHOOT_MODE_FN, G_SHOOTMODE, 2u)) return 0;
    u32 *p = FN(mode_t_, APPFW_SHOOT_MODE_FN)();
    if (!p) return 0;
    u32 v = *p;
    if (out_shoot_mode) *out_shoot_mode = v;
    return ff60_is_normal_movie_shoot_mode(v);
}

static int uvc_streaming_active(void) {
    if (H.base < 0x10000UL) return 0;
    if (!prologue_ok(H.base, APPFW_UVC_MODE_FN, G_UVC_MODE, 5u)) return 0;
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
    u32 in[2] = { req_id, 0u };
    *out_err = 1u;
    FN(ipc2_t_, APPFW_IMG_SET_STILL_EE_FN)(in, out_err);
}

static void call_img_set_movie_ee(u32 req_id, u32 *out_err) {
    u32 in[2] = { req_id, 0u };
    *out_err = 1u;
    FN(ipc2_t_, APPFW_IMG_SET_MOVIE_EE_FN)(in, out_err);
}

static void call_mpr_exit_rec(u32 *out_err) {
    u32 in[2] = { 0u, 0u };
    *out_err = 1u;
    FN(ipc2_t_, APPFW_MPR_EXIT_REC_FN)(in, out_err);
}

static void call_mpr_enter_rec(u32 shoot_mode, u32 *out_err) {
    u32 in[8] = { shoot_mode, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
    *out_err = 1u;
    FN(ipc2_t_, APPFW_MPR_ENTER_REC_FN)(in, out_err);
}

/* Live Ver. 2.01 Movie File Format enum: 6=XAVC HS 4K, 7=XAVC S 4K, 8=XAVC S HD, 9=XAVC S-I 4K; 0xff=unknown */
static u32 read_movie_fmt(void) {
    if (H.base < 0x10000UL) return 0xffu;
    if (!prologue_ok(H.base, APPFW_MOV_FMT_FN, G_MOV_FMT, 5u) ||
        !prologue_ok(H.base, APPFW_MOV_FMT_BAK_FN, G_MOV_FMT_BAK, 5u)) return 0xffu;
    u32 *pfmt = FN(mode_t_, APPFW_MOV_FMT_FN)();
    u32 *pbak = FN(mode_t_, APPFW_MOV_FMT_BAK_FN)();
    if (!pfmt) return 0xffu;
    u32 fmt = *pfmt;
    if (fmt == FF60_MOV_FMT_INVALID) {
        if (!pbak) return 0xffu;
        fmt = *pbak;
    }
    return (fmt < FF60_MOV_FMT_INVALID) ? fmt : 0xffu;
}

/* Live Ver. 2.01 Movie Rec Frame Rate enum: 0=60p, 1=50p, 2=30p, 3=25p, 4=24p, 5=120p, 6=100p; 0xff=unknown */
static u32 read_movie_fps(void) {
    u32 fmt = read_movie_fmt();
    if (fmt == 0xffu || fmt < 5u || fmt > 11u) return 0xffu;
    if (!prologue_ok(H.base, APPFW_FPS_FMT5_FN, G_FPS_FMT5, 5u)) return 0xffu;
    u32 *pfps = FN(mode_t_, APPFW_FPS_FMT5_FN)();
    if (!pfps) return 0xffu;
    u32 *slot = pfps + (fmt - 5u) * 10u;
    u32 fps = slot[0];
    if (fps == 8u) fps = slot[2];
    return (fps <= 7u) ? fps : 0xffu;
}

/* Live Ver. 2.01 APS-C S35 Shooting enum (0x0285f180 -> 0x07e5d550): 0=OFF, 1=AUTO, 2=ON; 0xff=unknown */
static u32 read_apsc_mode(void) {
    if (H.base < 0x10000UL) return 0xffu;
    if (!prologue_ok(H.base, APPFW_APSC_FN, G_APSC, 5u)) return 0xffu;
    u64 bak_va = H.base + APPFW_APSC_BAK_OFF;
    if (*(const volatile u64 *)(bak_va + 8UL) != bak_va) return 0xffu;
    u32 v = *(const volatile u32 *)(H.base + APPFW_APSC_OFF);
    return (v <= 2u) ? v : 0xffu;
}

/* Live Ver. 2.01 Proxy Recording enum (0x02860dc8 -> 0x07e65c38): 0=ON, 1=OFF, 2=INVALID; 0xff=unknown */
static u32 read_proxy_rec(void) {
    if (H.base < 0x10000UL) return 0xffu;
    if (!prologue_ok(H.base, APPFW_PROXY_FN, G_PROXY, 5u)) return 0xffu;
    u64 bak_va = H.base + APPFW_PROXY_BAK_OFF;
    if (*(const volatile u64 *)(bak_va + 8UL) != bak_va) return 0xffu;
    u32 v = *(const volatile u32 *)(H.base + APPFW_PROXY_OFF);
    return (v <= 2u) ? v : 0xffu;
}

static void sleep_retry(void) {
    struct { long sec, nsec; } ts = { 0L, FF60_DMM_RETRY_NS };
    sc2(101, (long)&ts, 0L); /* nanosleep */
}

static u32 dmm_rw_cp_reg(const struct sc_io *io, u32 write_val, u32 do_write, u32 *out_kind, u32 *out_nprof, u32 *out_reg) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    int yielded = scope_dmm_yield_acquire((sdy_u64)H.base);
    u32 handle = 0u;
    u64 phys = 0UL;
    u32 max_tries = do_write ? FF60_DMM_MAX_RETRIES : 4u;
    for (u32 r = 0u; r < max_tries; r++) {
        handle = 0u;
        phys = io->alloc(4096u, &handle);
        if (phys) break;
        sleep_retry();
    }
    if (!phys) {
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return FF60_ERR_DMM_ALLOC;
    }
    if ((phys & 0x3fUL) || phys < 0x400000000UL || phys + 4096UL > 0x500000000UL) {
        io->free_(handle);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return FF60_ERR_DMM_ALLOC;
    }

    long fd_sync = sc3(56, -100, (long)s_mem, 2 | 0x101000); /* O_RDWR | O_SYNC */
    if (fd_sync < 0) {
        io->free_(handle);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return FF60_ERR_DMA_RD;
    }
    u64 lead   = phys & 0xfffUL;
    u64 maplen = (lead + 4096UL + 0xfffUL) & ~0xfffUL;
    long m_dma = sc6(222, 0, (long)maplen, 3, 1, fd_sync, (long)(phys - lead));
    if ((m_dma & 0xfffL) != 0 || (u64)m_dma >= 0xfffffffffffff000UL) {
        sc1(57, fd_sync);
        io->free_(handle);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return FF60_ERR_DMA_RD;
    }
    volatile u8 *buf = (volatile u8 *)(m_dma + (long)lead);
    u32 err = FF60_ERR_OK;

    /* 1. Read 128 B starting at 0x00117000 (covers W15_FF60P_REG @ +0x00 and W15_ADDR_CFG @ +0x40) */
    io->ccache(0, FF60_CP_REG_ADDR, 128u);
    if (io->xfer(0u, FF60_CP_REG_ADDR, phys, 128u) != 0u) {
        err = FF60_ERR_DMA_RD;
        goto cleanup;
    }
    __asm__ volatile("dsb sy" ::: "memory");
    u32 reg_cur = *(const volatile u32 *)(buf + 0x00UL);
    u8  kind    = *(const volatile u8  *)(buf + 0x40UL);
    u8  nprof   = *(const volatile u8  *)(buf + 0x43UL);
    if (out_kind)  *out_kind  = (u32)kind;
    if (out_nprof) *out_nprof = (u32)nprof;
    if (out_reg)   *out_reg   = reg_cur;

    if (kind == 0u || kind > 4u) {
        err = FF60_ERR_NO_DRV;
        goto cleanup;
    }
    if (!do_write) goto cleanup;
    if ((write_val == FF60_REG_3X2 || write_val == FF60_REG_241) && nprof < 3u) {
        err = FF60_ERR_UNSUP_PROF;
        goto cleanup;
    }

    /* 2. Write 64-byte cache line @ 0x00117000 (preserving +0x04..+0x3f) + mandatory CP L1D+L2 invalidate */
    *(volatile u32 *)(buf + 0x00UL) = write_val;
    __asm__ volatile("dsb sy" ::: "memory");
    if (io->xfer(1u, phys, FF60_CP_REG_ADDR, 64u) != 0u) {
        err = FF60_ERR_DMA_WR;
        goto cleanup;
    }
    io->ccache(1, FF60_CP_REG_ADDR, 64u);

    /* 3. Readback verify 64-byte cache line into 64B-aligned phys+0x80 */
    *(volatile u32 *)(buf + 0x80UL) = ~write_val;
    __asm__ volatile("dsb sy" ::: "memory");
    io->ccache(0, FF60_CP_REG_ADDR, 64u);
    if (io->xfer(0u, FF60_CP_REG_ADDR, phys + 0x80UL, 64u) != 0u) {
        err = FF60_ERR_DMA_RD;
        goto cleanup;
    }
    __asm__ volatile("dsb sy" ::: "memory");
    u32 rb = *(const volatile u32 *)(buf + 0x80UL);
    if (rb != write_val) {
        err = FF60_ERR_VERIFY;
        goto cleanup;
    }
    if (out_reg) *out_reg = rb;

cleanup:
    sc2(215, m_dma, (long)maplen); /* munmap */
    sc1(57, fd_sync);
    io->free_(handle);
    if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
    return err;
}

static void post_film_toast(const char *msg, u32 accent, u32 dur_ms) {
    if (H.base < 0x10000UL) return;
    u64 film_cond = *(const volatile u64 *)(H.base + PEER_FILM_LEAF_VA + 0x70UL);
    if (film_cond < 0x10000UL) return;
    u64 film_hdr = film_cond - 0x40UL;
    if ((film_hdr & 0xfffUL) != 0UL) return;
    const volatile struct hdr *fh = (const volatile struct hdr *)film_hdr;
    if (fh->magic != PEER_FILM_MAGIC || fh->pad[0] != FILM_TOAST_CAP_MAGIC) return;
    u64 fd = fh->data;
    if (fd < 0x10000UL) return;
    volatile u32  *p_seq = (volatile u32 *)(fd + 0x50UL);
    volatile u32  *p_acc = (volatile u32 *)(fd + 0x54UL);
    volatile u32  *p_dur = (volatile u32 *)(fd + 0x58UL);
    volatile char *p_txt = (volatile char *)(fd + 0x5cUL);
    u32 i = 0u;
    while (i < 35u && msg[i]) { p_txt[i] = msg[i]; i++; }
    while (i < 36u) { p_txt[i++] = '\0'; }
    *p_acc = accent;
    *p_dur = dur_ms;
    DMB_ISH();
    *p_seq = (*p_seq) + 1u;
    if (prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 4u)) {
        u64 dsb_va = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
        if (dsb_va == H.base + APPFW_DRAW_STATE_B_OFF) {
            *(volatile u32 *)dsb_va = 1u;
        }
    }
    DATA()->toast_sent++;
}

static void notify_leaf_sid(void) {
    if (H.base < 0x10000UL) return;
    if (*(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP) < 0x10000UL) return;
    if (!*(const volatile u64 *)(H.base + APPFW_PROP_READY1) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_READY2) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS)) return;
    if (prologue_ok(H.base, APPFW_PROP_NOTIFY1, G_PROP1, 4u)) {
        FN(prop_notify_t, APPFW_PROP_NOTIFY1)(FF60_LEAF_SID);
    }
}

__attribute__((noinline)) static u32 label_init_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    volatile struct data *d = DATA();
    if (H.base < 0x10000UL) return 2u;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 2u;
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
    u32 ids[FF60_NLABELS];
    for (u32 i = 0u; i < FF60_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + FF60_LABELS[i].va_a);
        if (!(cur_a == FF60_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (FF60_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + FF60_LABELS[i].va_b);
            if (!(cur_b == FF60_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int id = mk((void *)table, FF60_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < FF60_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + FF60_LABELS[i].va_a)) != 4) { code = 5u; break; }
        if (FF60_LABELS[i].va_b) {
            if (sc4(68, fd, (long)&v, 4, (long)(H.base + FF60_LABELS[i].va_b)) != 4) { code = 5u; break; }
        }
    }
    sc1(57, fd);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void ensure_labels(void) {
    volatile struct data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        u32 zero = 0u;
        if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            u32 r = label_init_once();
            __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
        }
    }
}

struct ff60_sys_ctx {
    struct sc_io io;
    volatile u32 *lm_ptr;
    volatile u8  *av_win;
    long          fd_av;
};

static u32 sys_cp_rw(struct ff60_sys_ctx *ctx, u32 write_val, u32 do_write, u32 *kind, u32 *nprof, u32 *reg) {
    return dmm_rw_cp_reg(&ctx->io, write_val, do_write, kind, nprof, reg);
}

static volatile u8 *sys_map_avcam(struct ff60_sys_ctx *ctx) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    /* Normal Write-Back Cacheable DRAM (:ex): /dev/mem O_RDWR (NO O_SYNC! Matches og_menu_block.c!) */
    long fd_wb = sc3(56, -100, (long)s_mem, 2);
    if (fd_wb < 0) return 0;
    long m_av = sc6(222, 0, (long)FF60_AV_WIN_LEN, 3, 1, fd_wb, (long)(FF60_AV_PHYS + FF60_AV_WIN_BASE));
    if ((m_av & 0xfffL) != 0 || (u64)m_av >= 0xfffffffffffff000UL) {
        sc1(57, fd_wb);
        return 0;
    }
    ctx->fd_av  = fd_wb;
    ctx->av_win = (volatile u8 *)m_av;
    return ctx->av_win;
}

static inline ux_u64 ff60_appfw_base(void) { return (ux_u64)H.base; }

static void sys_unmap_avcam(struct ff60_sys_ctx *ctx) {
    if (ctx->av_win) {
        sc2(215, (long)ctx->av_win, (long)FF60_AV_WIN_LEN);
        ctx->av_win = 0;
    }
    if (ctx->fd_av >= 0) {
        sc1(57, ctx->fd_av);
        ctx->fd_av = -1;
    }
}
#else
extern struct data g_ff60_host_data;
#define DATA() (&g_ff60_host_data)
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
extern u32           host_read_movie_fmt(void);
extern u32           host_read_movie_fps(void);
extern u32           host_read_apsc_mode(void);
extern u32           host_read_proxy_rec(void);
extern u32           host_cp_rw_reg(u32 write_val, u32 do_write, u32 *out_kind, u32 *out_nprof, u32 *out_reg);
extern volatile u32 *host_lm_reg_ptr(void);
extern volatile u8  *host_av_map(void);
extern void          host_av_unmap(volatile u8 *win);
extern void          host_post_toast(const char *msg, u32 accent, u32 dur_ms);
extern void          host_notify_sid(void);
extern void          host_ensure_labels(void);
#define read_sysmode()                   host_read_sysmode()
#define read_rec_status()                host_read_rec_status()
#define read_movie_fmt()                 host_read_movie_fmt()
#define read_movie_fps()                 host_read_movie_fps()
#define read_apsc_mode()                 host_read_apsc_mode()
#define read_proxy_rec()                 host_read_proxy_rec()
static int read_normal_movie_mode(u32 *out_shoot_mode) {
    u32 v = host_read_shoot_mode();
    if (out_shoot_mode) *out_shoot_mode = v;
    return ff60_is_normal_movie_shoot_mode(v);
}
static int  uvc_streaming_active(void) { return (host_read_uvc_mode() != 0u) ? 1 : 0; }
static int  movie_switch_prologues_ok(void) { return 1; }
static int  model_lock_is_owned(void) { return host_model_lock_owned(); }
static void call_release_model_mutex(void) { host_release_model_mutex(); }
static void call_restraint_model_mutex(void) { host_restraint_model_mutex(); }
static u32  call_get_img_req_id(void) { return host_get_img_req_id(); }
static void call_img_set_still_ee(u32 req_id, u32 *out_err) { host_img_set_still_ee(req_id, out_err); }
static void call_img_set_movie_ee(u32 req_id, u32 *out_err) { host_img_set_movie_ee(req_id, out_err); }
static void call_mpr_exit_rec(u32 *out_err) { host_mpr_exit_rec(out_err); }
static void call_mpr_enter_rec(u32 shoot_mode, u32 *out_err) { host_mpr_enter_rec(shoot_mode, out_err); }
#define post_film_toast(m, a, d)         host_post_toast((m), (a), (d))
#define notify_leaf_sid()                host_notify_sid()
#define ensure_labels()                  host_ensure_labels()

struct ff60_sys_ctx {
    volatile u32 *lm_ptr;
    volatile u8  *av_win;
};
static u32 sys_cp_rw(struct ff60_sys_ctx *ctx, u32 write_val, u32 do_write, u32 *kind, u32 *nprof, u32 *reg) {
    (void)ctx;
    int yielded = scope_dmm_yield_acquire(0ULL);
    u32 err = host_cp_rw_reg(write_val, do_write, kind, nprof, reg);
    if (yielded) scope_dmm_yield_release(0ULL);
    return err;
}
static volatile u8 *sys_map_avcam(struct ff60_sys_ctx *ctx) {
    ctx->av_win = host_av_map();
    return ctx->av_win;
}
static inline ux_u64 ff60_appfw_base(void) { return 0ULL; }

static void sys_unmap_avcam(struct ff60_sys_ctx *ctx) {
    if (ctx->av_win) {
        host_av_unmap(ctx->av_win);
        ctx->av_win = 0;
    }
}
#endif

/* Wave 33: Ver. 2.01-proven In-Movie Quiesce & Restart (Zero Stills-Dial Dance!) */
struct ff60_movie_ctx {
    u32 shoot_mode;
    int released_lock;
    int quiesced;
};

__attribute__((noinline)) static int ff60_movie_quiesce(u32 shoot_mode, struct ff60_movie_ctx *mq) {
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
        if (mq->released_lock) {
            call_restraint_model_mutex();
            mq->released_lock = 0;
        }
        return 0;
    }

    u32 req_id = call_get_img_req_id();
    u32 ee_err = 1u;
    call_img_set_still_ee(req_id, &ee_err);
    if (ee_err != 0u) {
        u32 re_err = 1u;
        call_mpr_enter_rec(shoot_mode, &re_err);
        if (mq->released_lock) {
            call_restraint_model_mutex();
            mq->released_lock = 0;
        }
        return 0;
    }

    mq->quiesced = 1;
    return 1;
}

__attribute__((noinline)) static int ff60_movie_restart(struct ff60_movie_ctx *mq) {
    if (!mq->quiesced) return 1;
    u32 req_id = call_get_img_req_id();
    u32 ee_err = 1u;
    call_img_set_movie_ee(req_id, &ee_err);

    u32 mpr_err = 1u;
    call_mpr_enter_rec(mq->shoot_mode, &mpr_err);

    if (mq->released_lock) {
        call_restraint_model_mutex();
        mq->released_lock = 0;
    }
    mq->quiesced = 0;
    return (ee_err == 0u && ff60_mpr_enter_err_ok(mpr_err)) ? 1 : 0;
}

static void ff60_post_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (ux_post_toast(ff60_appfw_base(), UX_SRC_FF60, prio, accent, dur_ms,
                      UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg)) {
#ifndef HOST_TEST
        if (prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 4u)) {
            u64 dsb_va = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
            if (dsb_va == H.base + APPFW_DRAW_STATE_B_OFF) {
                *(volatile u32 *)dsb_va = 1u;
            }
        }
#endif
        DATA()->toast_sent++;
        return;
    }
    post_film_toast(msg, (accent <= UX_ACCENT_WARN) ? accent : UX_ACCENT_CYAN, dur_ms);
}

__attribute__((noinline))
static void sync_mode_once(void) {
    volatile struct data *d = DATA();
    if (__atomic_load_n(&d->inited_mode, __ATOMIC_ACQUIRE) != 0u) return;
    u32 sm = read_sysmode();
    if ((sm != 2u && sm != 3u) || read_rec_status() != 0u) return;
    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
    if (__atomic_load_n(&d->inited_mode, __ATOMIC_ACQUIRE) == 0u) {
        u32 kind = 0u, nprof = 0u, reg_out = 0u;
        u32 err = FF60_ERR_OK;
        struct ff60_sys_ctx ctx;
        ctx.lm_ptr = 0;
        ctx.av_win = 0;
#ifndef HOST_TEST
        ctx.fd_av = -1;
        u64 mpr_base = 0UL, sc_base = 0UL;
        find_lib_bases(&mpr_base, &sc_base);
        if (mpr_base) ctx.lm_ptr = (volatile u32 *)(mpr_base + FF60_LM_REG_OFF);
        if (!resolve_sencore(sc_base, &ctx.io)) {
            err = FF60_ERR_NO_SENCORE;
        } else {
            err = sys_cp_rw(&ctx, 0u, 0u, &kind, &nprof, &reg_out);
        }
#else
        ctx.lm_ptr = host_lm_reg_ptr();
        err = sys_cp_rw(&ctx, 0u, 0u, &kind, &nprof, &reg_out);
#endif
        if (err == FF60_ERR_OK) {
            u32 m = mode_from_reg(reg_out);
            d->drv_kind   = (kind & 0xffu) | ((nprof & 0xffu) << 8);
            d->cp_reg_val = reg_out;
            d->cur_mode   = m;
            d->avcam_mode = av_mode_for_mode(m);
            /* If libmpr+0x459f04 is still 0 at boot while Gate 2F is loaded (0x46460000 Off),
             * initialize it to 0x46460001 so 24p 2.4:1 Open Gate never bleeds into 60p! */
            if (ctx.lm_ptr && *ctx.lm_ptr == 0u) {
                u32 init_lm = lm_reg_for_mode(m);
                *ctx.lm_ptr = init_lm;
                DMB_ISH();
                d->lm_reg_val = *ctx.lm_ptr;
            }
            __atomic_store_n(&d->inited_mode, 1u, __ATOMIC_RELEASE);
        } else {
            /* Do NOT permanently latch inited_mode on transient DMM/CP failure; retry cleanly next call. */
            d->err = err;
        }
    }
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
}


/* Wave 33 Optional 'DDXP' Bad-Pixel DDX Peer Sync (0-overhead no-op if ddx_badpixel_c2_v1 is not loaded).
 * Invoked ONLY while CP is quiescent (Stills sm==2 or Movie sm==3 inside STILL_EE) & after local DMM/DMYL release! */
#define PEER_DDX_LEAF_VA  0x05AE6AD8UL
#define PEER_DDX_MAGIC    0x50584444u /* 'DDXP' */

typedef u32 (*ddx_peer_sync_fn_t)(u32 og_reg_hint, u32 ff60_reg_hint);

__attribute__((noinline))
static void notify_ddx_peer_sync(u32 og_reg_hint, u32 ff60_reg_hint) {
#ifndef HOST_TEST
    if (H.base < 0x10000UL) return;
    u64 avail_ptr = *(const volatile u64 *)(H.base + PEER_DDX_LEAF_VA + 0xA8UL);
    if (avail_ptr < 0x10040UL) return;
    if (avail_ptr >= H.base && avail_ptr < H.base + 0x9900000UL) return;
    u64 hdr_va = avail_ptr - 0x40UL;
    if ((hdr_va & 0xfffUL) != 0UL) return;
    const volatile u32 *hdr = (const volatile u32 *)hdr_va;
    if (hdr[0] != PEER_DDX_MAGIC || hdr[1] != 1u) return;
    u64 peer_base = *(const volatile u64 *)(hdr_va + 0x08UL);
    if (peer_base != H.base) return;
    u32 e_sync = hdr[13]; /* +0x34: e_peer_sync */
    if (e_sync < 0x40u || e_sync > 0xE000u) return;
    ((ddx_peer_sync_fn_t)(hdr_va + (u64)e_sync))(og_reg_hint, ff60_reg_hint);
#else
    (void)og_reg_hint; (void)ff60_reg_hint;
#endif
}

static u32 do_commit_inner(u32 alias) {
    volatile struct data *d = DATA();
    d->staged = 0u;
    d->commits++;
    d->last_alias = alias;
    u32 sm = read_sysmode();
    d->last_sm = sm;

    u32 target = mode_from_alias(alias);
    if (target >= FF60_NCHOICES) {
        d->err = FF60_ERR_BAD_ALIAS;
        d->fail_cnt++;
        return 0u;
    }
    if (read_rec_status() != 0u) {
        d->err = FF60_ERR_REC_ACTIVE;
        d->fail_cnt++;
        ff60_post_toast("FF 4K 60P * STOP REC FIRST", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    /* Wave 33: Allow Stills (sm == 2) AND idle Normal Movie (sm == 3, rec == 0, non-S&Q/TL, non-UVC)! */
    u32 shoot_mode = 0u;
    if (sm != 2u && sm != 3u) {
        d->err = FF60_ERR_NOT_STILLS;
        d->fail_cnt++;
        ff60_post_toast("FF 60P * STILLS OR MOVIE ONLY", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    if (sm == 3u && !read_normal_movie_mode(&shoot_mode)) {
        d->err = FF60_ERR_NOT_STILLS;
        d->fail_cnt++;
        ff60_post_toast("FF 60P * NOT IN S&Q / TL", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    if (uvc_streaming_active()) {
        d->err = FF60_ERR_UVC_ACTIVE;
        d->fail_cnt++;
        ff60_post_toast("FF 4K 60P * UVC ACTIVE", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    if (target != 0u && read_apsc_mode() == FF60_APSC_ON) {
        d->err = FF60_ERR_APSC_ON;
        d->fail_cnt++;
        ff60_post_toast("FF 4K60 * TURN APS-C S35 OFF", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        volatile struct natv_bus *nbus = natv_discover_bus((natv_u64)ff60_appfw_base());
        if (nbus) (void)natv_publish_pill(nbus, UX_SRC_FF60, NATV_ACCENT_WARN, NATV_PF_SHOW_REC, 0u, 0u, "FF 4K60 * S35 ON");
        return 0u;
    }

    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        d->err = FF60_ERR_BUSY;
        d->fail_cnt++;
        return 0u;
    }

    u32 want_cp  = cp_reg_for_mode(target);
    u32 want_lm  = lm_reg_for_mode(target);
    u32 tgt_av   = av_mode_for_mode(target);
    u32 kind = 0u, nprof = 0u, reg_cur = 0u, reg_out = 0u;
    u32 err = FF60_ERR_OK;

    struct ff60_sys_ctx ctx;
    ctx.lm_ptr = 0;
    ctx.av_win = 0;
#ifndef HOST_TEST
    ctx.fd_av = -1;
    u64 mpr_base = 0UL, sc_base = 0UL;
    find_lib_bases(&mpr_base, &sc_base);
    if (mpr_base) ctx.lm_ptr = (volatile u32 *)(mpr_base + FF60_LM_REG_OFF);
    if (!resolve_sencore(sc_base, &ctx.io)) {
        err = FF60_ERR_NO_SENCORE;
        goto done;
    }
#else
    ctx.lm_ptr = host_lm_reg_ptr();
#endif

    /* 1. Pre-flight read-only CP probe (verify driver loaded + nprof >= 3 for 3:2/2.4:1 BEFORE any writes!) */
    err = sys_cp_rw(&ctx, 0u, 0u, &kind, &nprof, &reg_cur);
    d->drv_kind = (kind & 0xffu) | ((nprof & 0xffu) << 8);
    if (err != FF60_ERR_OK) goto done;
    if ((target == 2u || target == 3u) && nprof < 3u) {
        err = FF60_ERR_UNSUP_PROF;
        goto done;
    }
    if ((target == 2u || target == 3u) && !ctx.lm_ptr) {
        err = FF60_ERR_LIBMPR;
        goto done;
    }

    /* Wave 33: In Movie mode (sm == 3), cleanly quiesce VIDEO_ENC_CLOSE + CP MOVIE_EE->STILL_EE BEFORE any write! */
    struct ff60_movie_ctx mq;
    mq.shoot_mode = shoot_mode;
    mq.released_lock = 0;
    mq.quiesced = 0;
    if (sm == 3u) {
        if (!ff60_movie_quiesce(shoot_mode, &mq)) {
            err = FF60_ERR_QUIESCE;
            goto done;
        }
    }

    /* 2. Pre-flight & Stage 1: av-cam.bin 36x 4K 50p/60p profiles + 4x HEVC Proxy + 0x38f744 + conditional 0x39181c & Pro-BR HEVC L6.0.
     *    When transitioning Off <-> 16:9 and avcam_mode is already 0, check-only if mapped or skip writes! */
    int cur_av = (int)d->avcam_mode;
    int need_av_map = (tgt_av != 0u || d->avcam_mode != 0u || d->a0_owned != 0u || d->pro_lv_owned != 0u) ? 1 : 0;
    int av_wrote = 0;
    int a0_changed = 0;     /* +1 = upgraded STOCK->VALID, -1 = restored VALID->STOCK */
    int pro_lv_changed = 0; /* +1 = upgraded (0x99/0x9c)->0xB4, -1 = restored 0xB4->saved */
    u8  pro_lv_orig[2] = { 0u, 0u };
    u32 new_a0_owned = d->a0_owned;
    u32 new_pro_lv_owned = d->pro_lv_owned;
    u32 orig_lm = 0u;
    int lm_wrote = 0;

    if (need_av_map) {
        volatile u8 *win = sys_map_avcam(&ctx);
        if (!win) {
            err = FF60_ERR_AVCAM_MAP;
            goto cleanup;
        }
        if (!check_av_guards(win)) {
            err = FF60_ERR_AVCAM_GUARD;
            goto cleanup;
        }
        cur_av = detect_av_mode(win);
        if (cur_av < 0) {
            err = FF60_ERR_AVCAM_GUARD;
            goto cleanup;
        }
        /* Wave 42 Peer Conflict Guard: 3:2 OG + XAVC S-I 4K requires CD=0x05468000 (84.4 MiB), which overflows
         * A0_57K[0]=0x0477 (13.56 MiB, err 0x6000) if og_menu is currently in 5.7K/6.9K! Fail closed cleanly! */
        if (tgt_av == 1u && read_movie_fmt() == FF60_MOV_FMT_XAVC_SI_4K && a0_matches(win, A0_57K)) {
            err = FF60_ERR_FMT_CONFLICT;
            goto cleanup;
        }
        if ((u32)cur_av != tgt_av) {
            if (!write_av_mode(win, tgt_av)) {
                (void)write_av_mode(win, (u32)cur_av);
                err = FF60_ERR_AVCAM_WR;
                goto cleanup;
            }
            av_wrote = 1;
        }
        /* Conditional A0-unit 0x39181c (>8.85 MP for 3840x2560): ONLY touch if 24p OG is currently Off (stock 0)! */
        if (tgt_av == 1u) {
            if (a0_matches(win, A0_STOCK)) {
                if (!a0_write_verify(win, A0_VALID)) {
                    err = FF60_ERR_AVCAM_WR;
                    goto rollback;
                }
                a0_changed = 1;
                new_a0_owned = 1u;
            }
        } else if (d->a0_owned != 0u) {
            if (a0_matches(win, A0_VALID)) {
                if (!a0_write_verify(win, A0_STOCK)) {
                    err = FF60_ERR_AVCAM_WR;
                    goto rollback;
                }
                a0_changed = -1;
            }
            new_a0_owned = 0u;
        }
        /* Conditional Pro-BR HEVC L6.0 (0x3c58ba / 0x3c59ba): 0-byte static overlap with og_multi_file_w15!
         * Saves prior byte (0x9c if Pro-BR active, or 0x99 stock) and upgrades to 0xB4 for 3840x2560 @ 50p/60p. */
        if (tgt_av == 1u) {
            if (d->pro_lv_owned == 0u) {
                u8 b0 = win[FF60_PRO_LV0_OFF - FF60_AV_WIN_BASE];
                u8 b1 = win[FF60_PRO_LV1_OFF - FF60_AV_WIN_BASE];
                if ((b0 == 0x9cu || b0 == 0x99u) && (b1 == 0x9cu || b1 == 0x99u)) {
                    pro_lv_orig[0] = b0;
                    pro_lv_orig[1] = b1;
                    if (!pro_lv_write_verify(win, FF60_HEVC_L60, FF60_HEVC_L60)) {
                        err = FF60_ERR_AVCAM_WR;
                        goto rollback;
                    }
                    pro_lv_changed = 1;
                    new_pro_lv_owned = 1u;
                } else if (b0 != FF60_HEVC_L60 || b1 != FF60_HEVC_L60) {
                    err = FF60_ERR_AVCAM_GUARD;
                    goto rollback;
                }
            }
        } else if (d->pro_lv_owned != 0u) {
            u8 b0 = win[FF60_PRO_LV0_OFF - FF60_AV_WIN_BASE];
            u8 b1 = win[FF60_PRO_LV1_OFF - FF60_AV_WIN_BASE];
            if (b0 == FF60_HEVC_L60 && b1 == FF60_HEVC_L60) {
                if (!pro_lv_write_verify(win, d->pro_lv_saved[0], d->pro_lv_saved[1])) {
                    err = FF60_ERR_AVCAM_WR;
                    goto rollback;
                }
                pro_lv_changed = -1;
            }
            new_pro_lv_owned = 0u;
        }
    }

    /* 3. Stage 2: libmpr.so + 0x459f04 RW .bss sync */
    if (ctx.lm_ptr) {
        orig_lm = *ctx.lm_ptr;
        if (orig_lm != want_lm) {
            *ctx.lm_ptr = want_lm;
            DMB_ISH();
            if (*ctx.lm_ptr != want_lm) {
                err = FF60_ERR_LIBMPR;
                goto rollback;
            }
            lm_wrote = 1;
        }
    }

    /* 4. Stage 3: CP 0x00117000 DMA write + L1D/L2 invalidate + readback verify */
    err = sys_cp_rw(&ctx, want_cp, 1u, &kind, &nprof, &reg_out);
    d->drv_kind = (kind & 0xffu) | ((nprof & 0xffu) << 8);
    if (err != FF60_ERR_OK) goto rollback;

    /* Commit succeeded across all 3 planes (av-cam + libmpr + CP)! */
    d->cur_mode     = target;
    d->avcam_mode   = tgt_av;
    d->a0_owned     = new_a0_owned;
    if (pro_lv_changed == 1) {
        d->pro_lv_saved[0] = pro_lv_orig[0];
        d->pro_lv_saved[1] = pro_lv_orig[1];
    }
    d->pro_lv_owned = new_pro_lv_owned;
    if (ctx.lm_ptr) {
        d->lm_reg_val = *ctx.lm_ptr;
        d->lm_sync_ok++;
    }
    if (av_wrote) d->avcam_sync_ok++;
    __atomic_store_n(&d->inited_mode, 1u, __ATOMIC_RELEASE);
    d->last       = target;
    d->cp_reg_val = reg_out;
    d->ok_cnt++;
    goto cleanup;

rollback:
    if (lm_wrote && ctx.lm_ptr) {
        *ctx.lm_ptr = orig_lm;
        DMB_ISH();
    }
    if (ctx.av_win) {
        if (pro_lv_changed == 1)       (void)pro_lv_write_verify(ctx.av_win, pro_lv_orig[0], pro_lv_orig[1]);
        else if (pro_lv_changed == -1) (void)pro_lv_write_verify(ctx.av_win, FF60_HEVC_L60, FF60_HEVC_L60);
        if (a0_changed == 1)           (void)a0_write_verify(ctx.av_win, A0_STOCK);
        else if (a0_changed == -1)     (void)a0_write_verify(ctx.av_win, A0_VALID);
        if (av_wrote && cur_av >= 0)   (void)write_av_mode(ctx.av_win, (u32)cur_av);
    }

cleanup:
    sys_unmap_avcam(&ctx);
    if (err == FF60_ERR_OK) notify_ddx_peer_sync(0xFFFFFFFFu, want_cp);
    if (mq.quiesced) {
        int rest_ok = ff60_movie_restart(&mq);
        if (err == FF60_ERR_OK && !rest_ok) {
            err = FF60_ERR_RESTART;
        }
    }

done:
    d->err = err;
    if (err == FF60_ERR_OK) {
        notify_leaf_sid();
        volatile struct natv_bus *nbus = natv_discover_bus((natv_u64)ff60_appfw_base());
        if (target == 0u) {
            if (nbus) (void)natv_clear_pill(nbus, UX_SRC_FF60);
            ff60_post_toast("FF 4K 60P * OFF", UX_PRIO_ACTION, UX_ACCENT_SLATE, 1500u);
        } else {
            u32 fps = read_movie_fps();
            int need_60p_hint = (fps != 0xffu && fps > 1u);
            const char *pill_txt = (target == 1u) ? "FF 4K60 16:9" : ((target == 2u) ? "FF 4K60 3:2" : "FF 4K60 2.4");
            if (need_60p_hint) {
                /* Wave 42 Explicit UX Fix: immediately guide user to switch Movie Frame Rate to 60p + publish NATV pill! */
                ff60_post_toast("FF 4K60 ARMED * SET 60P FPS", UX_PRIO_ACTION, UX_ACCENT_GOLD, 2600u);
                if (nbus) (void)natv_publish_pill(nbus, UX_SRC_FF60, NATV_ACCENT_GOLD, NATV_PF_SHOW_REC, 0u, 0u, pill_txt);
            } else {
                if (target == 1u)      ff60_post_toast("FF 4K 60P * 16:9 FULL-FRAME",           UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u);
                else if (target == 2u) ff60_post_toast("FF 4K 60P * 3:2 OPEN GATE (3840x2560)", UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u);
                else                   ff60_post_toast("FF 4K 60P * 2.4:1 SCOPE (3840x1600)",   UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u);
                if (nbus) (void)natv_publish_pill(nbus, UX_SRC_FF60, NATV_ACCENT_CYAN, NATV_PF_SHOW_REC, 0u, 0u, pill_txt);
            }
            (void)read_proxy_rec(); /* keep getter linked/exercised cleanly */
        }
    } else {
        d->fail_cnt++;
        if (err == FF60_ERR_FMT_CONFLICT) {
            volatile struct natv_bus *nbus = natv_discover_bus((natv_u64)ff60_appfw_base());
            if (nbus) (void)natv_publish_pill(nbus, UX_SRC_FF60, NATV_ACCENT_WARN, NATV_PF_SHOW_REC, 0u, 0u, "FF 4K60 * OG/S-I");
            ff60_post_toast("FF 4K60 * SET OG 4K/OFF FOR S-I", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        } else if (err == FF60_ERR_UNSUP_PROF) {
            ff60_post_toast("FF 4K 60P * 16:9 ONLY (LOAD 3-PROF)", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        } else if (err == FF60_ERR_NO_DRV) {
            ff60_post_toast("FF 4K 60P * DRIVER NOT LOADED", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        } else if (err == FF60_ERR_AVCAM_GUARD || err == FF60_ERR_AVCAM_MAP || err == FF60_ERR_AVCAM_WR) {
            ff60_post_toast("FF 4K 60P * AV-CAM SYNC REFUSED", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        } else if (err == FF60_ERR_QUIESCE) {
            ff60_post_toast("FF 4K 60P * MOVIE QUIESCE BUSY", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        } else if (err == FF60_ERR_RESTART) {
            ff60_post_toast("FF 4K 60P * MOVIE RESTART ERR", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        } else {
            ff60_post_toast("FF 4K 60P * CP SYNC FAILED", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        }
    }
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return (err == FF60_ERR_OK) ? 1u : 0u;
}

/* Fixed entry slots matching readcheck.c / og_menu_block.c ABI:
 *   avail() : 0 = enabled STRICTLY in Stills (sm == 2u && rec == 0u); 1 = greyed out in Movie/Playback/Rec
 *   get()   : returns choice index 0..3 (100% lock-free, syscall-free!)
 *   set(r)  : stages browsed choice index 0..3
 *   commit(a): confirms dead-owner alias 4738..4741 -> transactional av-cam + libmpr + CP 0x00117000 sync */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#else
__attribute__((used))
#endif
u32 ff60_avail(void) {
    ensure_labels();
    u32 sm  = read_sysmode();
    u32 rec = read_rec_status();
    if ((sm == 2u || sm == 3u) && rec == 0u) {
        sync_mode_once();
    }
    if (sm == 2u && rec == 0u) return 0u;
    if (sm == 3u && rec == 0u && read_normal_movie_mode(0) && !uvc_streaming_active()) return 0u;
    return 1u;
}

/* Lock-free, syscall-free getter (0 svc, 0 DMA, 0 DMM!) — defaults to 0 (Off Stock S35) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), used))
#else
__attribute__((used))
#endif
u32 ff60_get(void) {
    volatile struct data *d = DATA();
    u32 s = d->staged;
    d->gets++;
    if (s) return s - 1u;
    u32 m = d->inited_mode ? d->cur_mode : 0u;
    if (m >= FF60_NCHOICES) m = 0u;
    return m;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), used))
#else
__attribute__((used))
#endif
void ff60_set(u32 raw) {
    ensure_labels();
    if (raw < FF60_NCHOICES) DATA()->staged = raw + 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), used))
#else
__attribute__((used))
#endif
u32 ff60_commit(u32 alias) {
    ensure_labels();
    return do_commit_inner(alias);
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), used))
#else
__attribute__((used))
#endif
u32 ff60_cond(void) {
    ensure_labels();
    sync_mode_once();
    return 1u;
}
