/*
 * evf_dsq_block.c — Universal EVF + Rear LCD + HDMI Live Anamorphic De-Squeeze Menu Switcher
 *                   (dsqmenu_c2_v2, Level 37 anonymous mmap PIC AArch64 block)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), De-Squeeze Display leaf didx=0x421 (0x5a10c08, mid=1044)
 * Companion base module: evffill_c2_v1 (Levels 16/17 cpapp-b.bin 96B VDF + AF/Tracking scaler cave)
 *
 * 11 Choices (Stills & Movie across OLED EVF 1024x768, Rear LCD 720x480, and HDMI 1920x1080):
 *   0 (row 3163) : Off      (0x00000000 — 1.0x spherical: true 3:2 in OG Movie & 3:2 Stills, stock in 16:9/4:3/1:1/17:9)
 *   1 (row 3164) : 1.33x    (0x00010304 — mul 4/3 horizontal de-squeeze)
 *   2 (row 3165) : 1.5x     (0x00020203 — mul 3/2 horizontal de-squeeze)
 *   3 (row 1551) : 1.6x     (0x00030508 — mul 8/5 horizontal de-squeeze)
 *   4 (row 1550) : 1.8x     (0x00040509 — mul 9/5 horizontal de-squeeze)
 *   5 (row 1549) : 2.0x     (0x00050102 — mul 2/1 horizontal de-squeeze)
 *   6 (row 1548) : 1.33x V  (0x00060403 — mul 3/4 vertical de-squeeze, 90-deg lens)
 *   7 (row 1547) : 1.5x V   (0x00070302 — mul 2/3 vertical de-squeeze, 90-deg lens)
 *   8 (row 1546) : 1.6x V   (0x00080805 — mul 5/8 vertical de-squeeze, 90-deg lens)
 *   9 (row 1540) : 1.8x V   (0x00090905 — mul 5/9 vertical de-squeeze, 90-deg lens)
 *  10 (row 1539) : 2.0x V   (0x000a0201 — mul 1/2 vertical de-squeeze, 90-deg lens)
 *
 * Wave 9 & Coherency Architecture:
 *   - Lock-free RAM-only dsq_get(): 0 DMM allocations, 0 /dev/mem opens, 0 PCIe DMA transfers on UI poll/paint.
 *   - Atomic busy serialization (__atomic_exchange_n on ARMv8.0 Cortex-A53 LL/SC, 0 LSE instructions).
 *   - 15 x 20ms DMM unit 0x192 retry backoff (300ms max window) via SYS_nanosleep.
 *   - ZERO runtime .text self-modifying patches on cpapp-b.bin & ZERO writes to og_menu's LCD_SPEC
 *     (0x1f8f4c, 0x1f9154, 0xec4350..0xec4440) -> 100% friction-free interoperability with og_menu!
 *   - Single 32-bit RW register @ 0x001157c0 (own 64B cache line in SOLID BOOT Write-Back Cacheable RW
 *     0x108000..0x127fff): written via sen_dma_transfer(1, ...) + mandatory post-DMA
 *     _Z20sen_control_cache_cpimj(1, 0x001157c0, 64) == 0 + DMA readback + full rollback on fault!
 *   - Pre-flight cpapp verification checks evffill_c2_v1 hook @ 0x1f9170 and 96B cave @ 0x00c2fe30..0x00c2fe8f
 *     before writing a single byte.
 *   - 100% volatile RAM-only: ZERO NVRAM/Backup writes and ZERO calls to Sony NVRAM committers.
 *
 * Freestanding & PIC: 0 B .data, 0 B .bss, 0 relocations, 0 ADRP (compiles identically under -DHOST_TEST).
 */
#ifndef HOST_TEST
typedef unsigned long u64;
#else
typedef unsigned long long u64;
#endif
typedef unsigned int   u32;
typedef unsigned short u16;
typedef unsigned char  u8;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_t_)(void);
typedef void  (*layout_t)(void *in, void *out);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*ccache_t)(int dir, u64 addr, u32 size);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);

struct dsq_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[12]; };

#include "evf_dsq_pool.h"
#ifdef HOST_TEST
#define UXMB_HOST_HOOK
#define SCOPE_DMM_YIELD_HOST_HOOK 1
#endif
#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

struct hdr {
    u32 magic, version;
    u64 base;                  /* appFw.so load base (filled by Level 37 helper) */
    u64 data;                  /* RW anonymous data page (filled by Level 37 helper) */
    u32 e_avail, e_get, e_set, e_commit, rows, nrows;
    u32 e_cond, pad[3];
};

/*
 * First 6 u32 words match readcheck.c Level 36/37/38 diagnostic printer verbatim:
 *   dw[0..5]:  staged, gets, commits, last, label, label_id
 * Extended Level 36 Wave 9 telemetry (-DPB_DATA_WORDS=18):
 *   dw[6..17]: err, last_sm, last_alias, last_target, ok_cnt, fail_cnt,
 *              dmm_retry, dmm_fail, cp_raw, cached_state, busy, busy_skip
 */
struct data {
    u32 staged, gets, commits, last, label, label_id;
    u32 err, last_sm, last_alias, last_target;
    u32 ok_cnt, fail_cnt, dmm_retry, dmm_fail;
    u32 cp_raw, cached_state, busy, busy_skip;
    u64 libsencore_base;
    u64 rec[2 * DSQ_NLABELS];
    /* Wave 12 Playback Aspect Bridge fields (strictly AFTER dw[0..17]/libsencore_base/rec[] ABI!) */
    u64 libmpr_base;
    u32 last_pb;
    u32 pb_bridge_done;
    u32 pb_calls;
    u32 pb_ok;
    u32 pb_err;
    /* Wave 25 [P2-01] Polish fields (strictly appended; 0 ABI shift!) */
    u32 caves_verified;
    u32 toast_sent;
};

_Static_assert(sizeof(u64) == 8u, "u64 must be 8 bytes");
_Static_assert(__builtin_offsetof(struct data, staged)          == 0x00u, "dw[0] staged");
_Static_assert(__builtin_offsetof(struct data, gets)            == 0x04u, "dw[1] gets");
_Static_assert(__builtin_offsetof(struct data, commits)         == 0x08u, "dw[2] commits");
_Static_assert(__builtin_offsetof(struct data, last)            == 0x0cu, "dw[3] last");
_Static_assert(__builtin_offsetof(struct data, label)           == 0x10u, "dw[4] label");
_Static_assert(__builtin_offsetof(struct data, label_id)        == 0x14u, "dw[5] label_id");
_Static_assert(__builtin_offsetof(struct data, err)             == 0x18u, "dw[6] err");
_Static_assert(__builtin_offsetof(struct data, last_sm)         == 0x1cu, "dw[7] last_sm");
_Static_assert(__builtin_offsetof(struct data, last_alias)      == 0x20u, "dw[8] last_alias");
_Static_assert(__builtin_offsetof(struct data, last_target)     == 0x24u, "dw[9] last_target");
_Static_assert(__builtin_offsetof(struct data, ok_cnt)          == 0x28u, "dw[10] ok_cnt");
_Static_assert(__builtin_offsetof(struct data, fail_cnt)        == 0x2cu, "dw[11] fail_cnt");
_Static_assert(__builtin_offsetof(struct data, dmm_retry)       == 0x30u, "dw[12] dmm_retry");
_Static_assert(__builtin_offsetof(struct data, dmm_fail)        == 0x34u, "dw[13] dmm_fail");
_Static_assert(__builtin_offsetof(struct data, cp_raw)          == 0x38u, "dw[14] cp_raw");
_Static_assert(__builtin_offsetof(struct data, cached_state)    == 0x3cu, "dw[15] cached_state");
_Static_assert(__builtin_offsetof(struct data, busy)            == 0x40u, "dw[16] busy");
_Static_assert(__builtin_offsetof(struct data, busy_skip)       == 0x44u, "dw[17] busy_skip");
_Static_assert(__builtin_offsetof(struct data, libsencore_base) == 0x48u, "libsencore_base");
_Static_assert(sizeof(struct data) <= 4096u, "struct data must fit in 4KB data page");

#define DSQ_DMM_MAX_RETRIES 15u
#define DSQ_DMM_RETRY_NS    20000000L /* 20 ms -> max 300 ms DMM unit 0x192 retry window */
#define DSQ_BUSY_MAX_RETRIES 5u
#define DSQ_BUSY_RETRY_NS   15000000L /* 15 ms -> 5 x 15 ms = 75 ms transient busy retry */

#define DSQ_REG_CP          0x001157c0UL
#define DSQ_PB_REG_OFF      0x10u     /* 0x001157d0 inside dsqmenu's own 64B cache line! */
#define DSQ_PB_16_9         0x50420000u
#define DSQ_PB_3_2          0x50420203u
#define DSQ_PB_24_1         0x5042050cu
#define DSQ_HOOK_LINE_CP    0x001f9140UL
#define DSQ_CAVE_CP         0x00c2fe30UL
#define DSQ_CAVE_BYTES      96u
#define DSQ_CP_LO           0x00108000UL
#define DSQ_CP_HI           0x10000000UL

#define DSQ_NONE            99u
#define DSQ_ERR_OK          0u
#define DSQ_ERR_BADMODE     1u
#define DSQ_ERR_BADARG      2u
#define DSQ_ERR_DLSYM       3u
#define DSQ_ERR_ALLOC       4u
#define DSQ_ERR_DEVMEM      5u
#define DSQ_ERR_HOOKGUARD   6u
#define DSQ_ERR_CAVEGUARD   7u
#define DSQ_ERR_REGGUARD    8u
#define DSQ_ERR_REGDATA     9u
#define DSQ_ERR_WRITE       10u
#define DSQ_ERR_ROLLBACK    11u

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct hdr H = { DSQ_MAGIC, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, { 0, 0, 0 } };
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
#else
/* Host test harness provides deterministic mock implementations of every OS/HAL boundary. */
extern struct data g_host_data;
extern volatile u64 g_host_pb_bridge[2];
#define DATA() (&g_host_data)
extern u32  host_sysmode(void);
extern void host_vdf_layout(void);
extern int  host_cp_dma(u32 dir, u64 cp_addr, u8 *buf, u32 len);
extern int  host_cp_cache_inv(u64 cp_addr, u32 len);
extern int  host_dmm_alloc(void);
extern void host_dmm_free(void);
extern void host_sleep_retry(void);
extern void host_sleep_15ms(void);
extern int  host_devmem_open(void);
extern int  host_label_make(void);
#endif

static inline u32 le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static inline void put_le32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8) & 0xffu);
    p[2] = (u8)((v >> 16) & 0xffu);
    p[3] = (u8)((v >> 24) & 0xffu);
}

static inline u32 decode_dsq_word(u32 w) {
    for (u32 k = 0u; k < DSQ_NSTATES; k++) {
        if (DSQ_WORDS[k] == w) return k;
    }
    return DSQ_NONE;
}

static inline int is_valid_pb_word(u32 w) {
    return (w == 0u || w == DSQ_PB_16_9 || w == DSQ_PB_3_2 || w == DSQ_PB_24_1);
}

static inline u32 canon_pb_word(u32 w) {
    return (w == 0u) ? DSQ_PB_16_9 : w;
}

static u32 dsq_set_pb_aspect(u32 pb_word);

struct dsq_io {
#ifndef HOST_TEST
    xfer_t    xfer;
    ccache_t  ccache;
    u64       phys;
    u8       *buf;
#else
    u8        buf[4096];
#endif
};

/* ------------------------------------------------------------------ Platform HAL helpers */
#ifndef HOST_TEST
static u32 sysmode(void) {
    u32 *m = FN(mode_t_, APPFW_SYSTEM_MODE)();
    return m ? *m : 0u;
}

static int parse_hex(const char *s, u64 *out, const char **endp) {
    u64 v = 0; int any = 0;
    while (*s) {
        u32 d;
        if (*s >= '0' && *s <= '9') d = (u32)(*s - '0');
        else if (*s >= 'a' && *s <= 'f') d = (u32)(*s - 'a' + 10);
        else if (*s >= 'A' && *s <= 'F') d = (u32)(*s - 'A' + 10);
        else break;
        v = (v << 4) | d;
        any = 1; s++;
    }
    *out = v; *endp = s;
    return any;
}

static int ends_with(const char *line, u32 n, const char *suf, u32 sl) {
    if (n < sl) return 0;
    for (u32 i = 0; i < sl; i++)
        if (line[n - sl + i] != suf[i]) return 0;
    return 1;
}

static int prologue_ok(u64 base, u64 off, const u32 *exp) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0; k < 8u; k++)
        if (p[k] != exp[k]) return 0;
    return 1;
}

/* Locate libsencore.so base (r-xp, foff==0) AND libmpr.so base (r-xp, foff==0, +PB_BRIDGE rw-p). */
__attribute__((noinline)) static void find_lib_bases(u64 *out_sc, u64 *out_mpr) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_sc[]   = "/libsencore.so";
    static const char s_mpr[]  = "/libmpr.so";
    volatile struct data *d = DATA();
    u64 sc_base  = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    u64 mpr_base = __atomic_load_n(&d->libmpr_base, __ATOMIC_ACQUIRE);
    if (sc_base && mpr_base) {
        if (out_sc)  *out_sc  = sc_base;
        if (out_mpr) *out_mpr = mpr_base;
        return;
    }

    long fd = sc3(56, -100, (long)s_maps, 0); /* O_RDONLY */
    if (fd < 0) {
        if (out_sc)  *out_sc  = sc_base;
        if (out_mpr) *out_mpr = mpr_base;
        return;
    }

    u8 rbuf[512];
    char line[256];
    u32 ln = 0; int over = 0;
    int bss_rw = mpr_base ? 1 : 0;

    for (;;) {
        long r = sc3(63, fd, (long)rbuf, sizeof(rbuf));
        if (r <= 0) break;
        for (long i = 0; i < r; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') {
                if (ln + 1u < sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            line[ln] = 0;
            if (!over && ln > 20u) {
                u64 lo = 0, hi = 0, foff = 0;
                const char *p = line;
                if (parse_hex(p, &lo, &p) && *p == '-' && parse_hex(p + 1, &hi, &p) && *p == ' ') {
                    const char *perms = p + 1;
                    if (perms[0] && perms[1] && perms[2] && perms[3] && perms[4] == ' ') {
                        if (parse_hex(perms + 5, &foff, &p)) {
                            if (!sc_base && foff == 0UL && perms[0] == 'r' && perms[2] == 'x' &&
                                lo + LIBSC_MIN_RX <= hi && ends_with(line, ln, s_sc, 14u)) {
                                sc_base = lo;
                            }
                            if (!mpr_base && foff == 0UL && perms[0] == 'r' && perms[2] == 'x' &&
                                ends_with(line, ln, s_mpr, 10u)) {
                                mpr_base = lo;
                            }
                            if (mpr_base && !bss_rw && perms[0] == 'r' && perms[1] == 'w' &&
                                lo <= mpr_base + PB_BRIDGE_LM_OFF && mpr_base + PB_BRIDGE_LM_OFF + 16UL <= hi) {
                                bss_rw = 1;
                            }
                        }
                    }
                }
            }
            ln = 0; over = 0;
        }
    }
    sc1(57, fd);
    if (sc_base && *(const volatile u32 *)sc_base == 0x464c457fu) {
        __atomic_store_n(&d->libsencore_base, sc_base, __ATOMIC_RELEASE);
    } else {
        sc_base = 0UL;
    }
    if (mpr_base && bss_rw && *(const volatile u32 *)mpr_base == 0x464c457fu) {
        __atomic_store_n(&d->libmpr_base, mpr_base, __ATOMIC_RELEASE);
    } else {
        mpr_base = 0UL;
    }
    if (out_sc)  *out_sc  = sc_base;
    if (out_mpr) *out_mpr = mpr_base;
}

static u64 find_libsencore_base(void) {
    u64 sc = 0UL;
    find_lib_bases(&sc, 0);
    return sc;
}

__attribute__((noinline)) static void publish_pb_bridge_once(void) {
    volatile struct data *d = DATA();
    u64 mpr_base = 0UL;
    find_lib_bases(0, &mpr_base);
    if (!mpr_base) {
        __atomic_store_n(&d->pb_bridge_done, 2u, __ATOMIC_RELEASE);
        return;
    }
    volatile u64 *br = (volatile u64 *)(mpr_base + PB_BRIDGE_LM_OFF);
    __atomic_store_n(&br[1], (u64)dsq_set_pb_aspect, __ATOMIC_RELEASE);
    __atomic_store_n(&br[0], (u64)PB_BRIDGE_MAGIC,   __ATOMIC_RELEASE);
    __atomic_store_n(&d->pb_bridge_done, 1u, __ATOMIC_RELEASE);
}

static void sleep_20ms(void) {
    struct { long sec; long nsec; } ts;
    ts.sec  = 0L;
    ts.nsec = DSQ_DMM_RETRY_NS;
    (void)sc2(101, (long)&ts, 0); /* SYS_nanosleep */
}

static void sleep_15ms(void) {
    struct { long sec; long nsec; } ts;
    ts.sec  = 0L;
    ts.nsec = DSQ_BUSY_RETRY_NS;
    (void)sc2(101, (long)&ts, 0); /* SYS_nanosleep */
}

__attribute__((noinline)) static int cp_read_lines(struct dsq_io *io, u64 addr, u32 len, u8 **out_at) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + len + 63UL) & ~63UL) - base);
    if (addr < DSQ_CP_LO || addr + len > DSQ_CP_HI || n > 4096u) return 0;
    for (u32 i = 0; i < n; i++) io->buf[i] = 0xeeu;
    if (io->xfer(0, base, io->phys, n) != 0) return 0;
    *out_at = io->buf + (addr - base);
    return 1;
}

__attribute__((noinline)) static int cp_write_lines(struct dsq_io *io, u64 addr, u32 len) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + len + 63UL) & ~63UL) - base);
    if (addr < DSQ_CP_LO || addr + len > DSQ_CP_HI || n > 4096u) return 0;
    if (io->xfer(1, io->phys, base, n) != 0) return 0;
    /* Mandatory post-DMA L1 D-cache + L2 PL310 invalidation on Normal Write-Back Cacheable SOLID BOOT RW! */
    if (!io->ccache || io->ccache(1, base, n) != 0) return 0;
    return 1;
}

__attribute__((noinline)) static u32 label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct data *d = DATA();
    u64 a = (u64)FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    for (u32 k = 0; k < 7u; k++)
        if (((const volatile u32 *)(lb + LIBOBJ_INST))[k] != G_INST[k]) return 2u;
    for (u32 k = 0; k < 8u; k++)
        if (((const volatile u32 *)(lb + LIBOBJ_MKTEXT))[k] != G_MKTEXT[k]) return 2u;
    u64 impl = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 3u;
    for (u32 k = 0; k < DSQ_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + DSQ_LABELS[k].va_a);
        u32 vb = *(const volatile u32 *)(H.base + DSQ_LABELS[k].va_b);
        if (!(va == DSQ_LABELS[k].exp_a || (va >> 24) == 1u) ||
            !(vb == DSQ_LABELS[k].exp_b || (vb >> 24) == 1u)) return 4u;
    }
    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 k = 0; k < DSQ_NLABELS && code == 1u; k++) {
        int id = ((mktext_t)(lb + LIBOBJ_MKTEXT))((void *)table, DSQ_LABELS[k].text, (void *)&d->rec[2u * k]);
        if (id == -1 || ((u32)id >> 24) != 1u) { code = 3u; break; }
        if (!k) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + DSQ_LABELS[k].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + DSQ_LABELS[k].va_b)) != 4) code = 5u;
    }
    sc1(57, fd);
    return code;
}

static void trigger_vdf_layout(void) {
    volatile u32 io[16];
    for (u32 k = 0; k < 16u; k++) io[k] = 0u;
    FN(layout_t, APPFW_VDF_LAYOUT)((void *)io, (void *)(io + 12));
}
#else
static u32 sysmode(void) { return host_sysmode(); }
static int cp_read_lines(struct dsq_io *io, u64 addr, u32 len, u8 **out_at) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + len + 63UL) & ~63UL) - base);
    if (addr < DSQ_CP_LO || addr + len > DSQ_CP_HI || n > 4096u) return 0;
    for (u32 i = 0; i < n; i++) io->buf[i] = 0xeeu;
    if (host_cp_dma(0, base, io->buf, n) != 0) return 0;
    *out_at = io->buf + (addr - base);
    return 1;
}
static int cp_write_lines(struct dsq_io *io, u64 addr, u32 len) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + len + 63UL) & ~63UL) - base);
    if (addr < DSQ_CP_LO || addr + len > DSQ_CP_HI || n > 4096u) return 0;
    if (host_cp_dma(1, base, io->buf, n) != 0) return 0;
    if (host_cp_cache_inv(base, n) != 0) return 0;
    return 1;
}
static u32 label_make(void) { return (u32)host_label_make(); }
static void trigger_vdf_layout(void) { host_vdf_layout(); }
static void sleep_20ms(void) { host_sleep_retry(); }
static void sleep_15ms(void) { host_sleep_15ms(); }
static void publish_pb_bridge_once(void) {
    volatile struct data *d = DATA();
    __atomic_store_n(&g_host_pb_bridge[1], (u64)(unsigned long long)(uintptr_t)dsq_set_pb_aspect, __ATOMIC_RELEASE);
    __atomic_store_n(&g_host_pb_bridge[0], (u64)PB_BRIDGE_MAGIC, __ATOMIC_RELEASE);
    __atomic_store_n(&d->pb_bridge_done, 1u, __ATOMIC_RELEASE);
}
#endif

static void ensure_pb_bridge(void) {
    volatile struct data *d = DATA();
    if (__atomic_load_n(&d->pb_bridge_done, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->pb_bridge_done, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    publish_pb_bridge_once();
}

static void ensure_labels(void) {
    volatile struct data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        u32 zero = 0u;
        if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            u32 r = label_make();
            __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
        }
    }
    ensure_pb_bridge();
}

/* ------------------------------------------------------------------ Core Pre-Flight, Commit & Rollback */

__attribute__((noinline)) static int preflight_evf_caves(struct dsq_io *io, u32 *out_err) {
    /* 1. Verify evffill_c2_v1 ratio_fn hook @ 0x001f9170 & adjacent stock guards
     *    (never checks Line B 0x1f9154..0x1f915b -> 100% decoupled from og_menu!). */
    u8 *at = 0;
    if (!cp_read_lines(io, DSQ_HOOK_LINE_CP, 64u, &at)) {
        *out_err = DSQ_ERR_HOOKGUARD;
        return 0;
    }
    if (le32(at + 0x28u) != EVF_GUARD_1F9168 ||
        le32(at + 0x2cu) != EVF_GUARD_1F916C ||
        le32(at + 0x30u) != EVF_HOOK_1F9170  ||
        le32(at + 0x34u) != EVF_GUARD_1F9174 ||
        le32(at + 0x38u) != EVF_GUARD_1F9178) {
        *out_err = DSQ_ERR_HOOKGUARD;
        return 0;
    }

    /* 2. Verify entire 96B CAVE1 @ 0x00c2fe30..0x00c2fe8f! */
    if (!cp_read_lines(io, DSQ_CAVE_CP, DSQ_CAVE_BYTES, &at)) {
        *out_err = DSQ_ERR_CAVEGUARD;
        return 0;
    }
    for (u32 k = 0u; k < (DSQ_CAVE_BYTES / 4u); k++) {
        if (le32(at + 4u * k) != EVF_CAVE_WORDS[k]) {
            *out_err = DSQ_ERR_CAVEGUARD;
            return 0;
        }
    }

    /* 3. Verify entire 52B CAVE2 @ 0x00c2ffac..0x00c2ffdf + LINE_A literal @ 0x00c2fff0! */
    if (!cp_read_lines(io, EVF_CAVE2_CP, (u32)(EVF_CAVE2_LIT_CP + 4UL - EVF_CAVE2_CP), &at)) {
        *out_err = DSQ_ERR_CAVEGUARD;
        return 0;
    }
    for (u32 k = 0u; k < (EVF_CAVE2_BYTES / 4u); k++) {
        if (le32(at + 4u * k) != EVF_CAVE2_WORDS[k]) {
            *out_err = DSQ_ERR_CAVEGUARD;
            return 0;
        }
    }
    if (le32(at + (u32)(EVF_CAVE2_LIT_CP - EVF_CAVE2_CP)) != EVF_LINE_A_VA) {
        *out_err = DSQ_ERR_CAVEGUARD;
        return 0;
    }
    return 1;
}

__attribute__((noinline)) static u32 do_switch_inner(struct dsq_io *io, u32 is_pb, u32 val, u32 *out_err, u32 *out_need_vdf) {
    volatile struct data *d = DATA();
    *out_err = DSQ_ERR_OK;
    *out_need_vdf = 0u;

    if (!is_pb) {
        if (val >= DSQ_NSTATES) { *out_err = DSQ_ERR_BADARG; return 0u; }
        u32 sm = sysmode();
        /* Wave 25 [P2-01]: Allow Stills (2), Movie (3), AND Playback (4) for live anamorphic review! */
        if (sm != 2u && sm != 3u && sm != 4u) { *out_err = DSQ_ERR_BADMODE; return 0u; }
    } else {
        if (!is_valid_pb_word(val)) { *out_err = DSQ_ERR_BADARG; return 0u; }
        val = canon_pb_word(val);
    }

    /* Wave 25 [P2-01]: Cache caves_verified=1 after first verified preflight (cuts Playback swipe DMAs in half!). */
    if (__atomic_load_n(&d->caves_verified, __ATOMIC_ACQUIRE) == 0u) {
        if (!preflight_evf_caves(io, out_err)) return 0u;
        __atomic_store_n(&d->caves_verified, 1u, __ATOMIC_RELEASE);
    }

    /* Read 64B cache line @ 0x001157c0..0x001157ff, verify trailing zero guards (+4..+15),
     * DSQ_REG @ +0, and PB_ASPECT_REG @ +0x10! */
    u8 *at = 0;
    if (!cp_read_lines(io, DSQ_REG_CP, 64u, &at)) {
        if (!is_pb) d->cp_raw = 0xffffffffu;
        __atomic_store_n(&d->caves_verified, 0u, __ATOMIC_RELEASE);
        *out_err = DSQ_ERR_REGGUARD;
        return 0u;
    }
    u8 orig_line[64];
    for (u32 i = 0u; i < 64u; i++) orig_line[i] = at[i];

    u32 orig_dsq = le32(orig_line);
    u32 orig_pb  = le32(orig_line + DSQ_PB_REG_OFF);
    if (!is_pb) d->cp_raw = orig_dsq;
    if (le32(orig_line + 4u) != 0u || le32(orig_line + 8u) != 0u || le32(orig_line + 12u) != 0u) {
        __atomic_store_n(&d->caves_verified, 0u, __ATOMIC_RELEASE);
        *out_err = DSQ_ERR_REGGUARD;
        return 0u;
    }
    u32 cur_dsq = decode_dsq_word(orig_dsq);
    if (cur_dsq >= DSQ_NSTATES || !is_valid_pb_word(orig_pb)) {
        __atomic_store_n(&d->caves_verified, 0u, __ATOMIC_RELEASE);
        *out_err = DSQ_ERR_REGDATA;
        return 0u;
    }

    u32 new_dsq = orig_dsq;
    u32 new_pb  = orig_pb;
    if (!is_pb) {
        if (cur_dsq == val) {
            __atomic_store_n(&d->cached_state, val, __ATOMIC_RELEASE);
            return 1u;
        }
        new_dsq = DSQ_WORDS[val];
    } else {
        if (canon_pb_word(orig_pb) == val) {
            __atomic_store_n(&d->last_pb, val, __ATOMIC_RELEASE);
            return 1u;
        }
        new_pb = val;
    }

    /* Transactional RMW + Post-DMA L1D/L2 Cache Invalidate + DMA Readback + Rollback on Fault! */
    for (u32 i = 0u; i < 64u; i++) io->buf[i] = orig_line[i];
    put_le32(io->buf, new_dsq);
    put_le32(io->buf + DSQ_PB_REG_OFF, new_pb);

    if (!cp_write_lines(io, DSQ_REG_CP, 64u) ||
        !cp_read_lines(io, DSQ_REG_CP, 64u, &at) ||
        le32(at) != new_dsq ||
        le32(at + DSQ_PB_REG_OFF) != new_pb) {
        for (u32 i = 0u; i < 64u; i++) io->buf[i] = orig_line[i];
        int rb_ok = cp_write_lines(io, DSQ_REG_CP, 64u) &&
                    cp_read_lines(io, DSQ_REG_CP, 64u, &at) &&
                    (le32(at) == orig_dsq) &&
                    (le32(at + DSQ_PB_REG_OFF) == orig_pb);
        if (rb_ok) {
            if (!is_pb) {
                __atomic_store_n(&d->cached_state, cur_dsq, __ATOMIC_RELEASE);
                d->cp_raw = orig_dsq;
            } else {
                __atomic_store_n(&d->last_pb, canon_pb_word(orig_pb), __ATOMIC_RELEASE);
            }
            *out_err = DSQ_ERR_WRITE;
        } else {
            *out_err = DSQ_ERR_ROLLBACK;
        }
        return 0u;
    }

    if (!is_pb) {
        __atomic_store_n(&d->cached_state, val, __ATOMIC_RELEASE);
        d->cp_raw = new_dsq;
    } else {
        __atomic_store_n(&d->last_pb, new_pb, __ATOMIC_RELEASE);
    }
    *out_need_vdf = 1u;
    return 1u;
}

/* ------------------------------------------------------------------ Resource Wrapper (DMM retry + /dev/mem) */
#ifndef HOST_TEST
__attribute__((noinline)) static u32 run_with_io(u32 is_pb, u32 val, u32 *out_err, u32 *out_need_vdf) {
    static const char s_alloc[]  = "_Z9dmm_allocjPj";
    static const char s_free[]   = "_Z8dmm_freej";
    static const char s_xfer[]   = "sen_dma_transfer";
    static const char s_ccache[] = "_Z20sen_control_cache_cpimj";
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";

    volatile struct data *d = DATA();
    *out_err = DSQ_ERR_OK;
    *out_need_vdf = 0u;

    /* Prefer direct libsencore.so base+offset after 8-word prologue guard, with dlsym fallback. */
    u64 sc_base = find_libsencore_base();
    alloc_t  alloc = 0;
    free_t   dfree = 0;
    xfer_t   xfer  = 0;
    ccache_t cc    = 0;
    if (sc_base) {
        if (prologue_ok(sc_base, LIBSC_ALLOC,  G_SC_ALLOC))  alloc = (alloc_t)(sc_base + LIBSC_ALLOC);
        if (prologue_ok(sc_base, LIBSC_FREE,   G_SC_FREE))   dfree = (free_t)(sc_base + LIBSC_FREE);
        if (prologue_ok(sc_base, LIBSC_XFER,   G_SC_XFER))   xfer  = (xfer_t)(sc_base + LIBSC_XFER);
        if (prologue_ok(sc_base, LIBSC_CCACHE, G_SC_CCACHE)) cc    = (ccache_t)(sc_base + LIBSC_CCACHE);
    }
    if (!alloc || !dfree || !xfer || !cc) {
        dlsym_t dl = FN(dlsym_t, APPFW_DLSYM);
        if (!alloc) alloc = (alloc_t)dl(0, s_alloc);
        if (!dfree) dfree = (free_t)dl(0, s_free);
        if (!xfer)  xfer  = (xfer_t)dl(0, s_xfer);
        if (!cc)    cc    = (ccache_t)dl(0, s_ccache);
    }
    if (!alloc || !dfree || !xfer || !cc) { *out_err = DSQ_ERR_DLSYM; return 0u; }

    /* Wave 26: Ask persistent scope_osd_c2_v1 v4.1 to yield DMM Unit 0x192 before alloc! */
    int sdy_tok = scope_dmm_yield_acquire(H.base);

    /* DMM unit 0x192 (extent 0x1d0, count==1): retry up to 15x x 20ms (300ms max window) if transiently held! */
    u32 handle = 0u;
    u64 phys = 0UL;
    for (u32 attempt = 0u; attempt <= DSQ_DMM_MAX_RETRIES; attempt++) {
        handle = 0u;
        phys = alloc(4096u, &handle);
        if (phys) break;
        if (attempt < DSQ_DMM_MAX_RETRIES) {
            d->dmm_retry++;
            sleep_20ms();
        }
    }
    if (!phys) {
        if (sdy_tok) scope_dmm_yield_release(H.base);
        d->dmm_fail++;
        *out_err = DSQ_ERR_ALLOC;
        return 0u;
    }

    u32 res = 0u;
    if (!(phys & 0x3fUL) && phys >= 0x400000000UL && phys + 4096UL <= 0x500000000UL) {
        long fd_sync = sc3(56, -100, (long)s_mem, 2 | 0x101000); /* O_RDWR | O_SYNC */
        if (fd_sync >= 0) {
            u64 lead = phys & 0xfffUL;
            u64 maplen = (lead + 4096UL + 0xfffUL) & ~0xfffUL;
            long m_dma = sc6(222, 0, (long)maplen, 3, 1, fd_sync, (long)(phys - lead));
            if ((m_dma & 0xfffL) == 0 && (u64)m_dma < 0xfffffffffffff000UL) {
                struct dsq_io io;
                io.xfer   = xfer;
                io.ccache = cc;
                io.phys   = phys;
                io.buf    = (u8 *)(m_dma + (long)lead);
                res = do_switch_inner(&io, is_pb, val, out_err, out_need_vdf);
                sc2(215, m_dma, (long)maplen);
            } else {
                *out_err = DSQ_ERR_DEVMEM;
            }
            sc1(57, fd_sync);
        } else {
            *out_err = DSQ_ERR_DEVMEM;
        }
    } else {
        d->dmm_fail++;
        *out_err = DSQ_ERR_ALLOC;
    }
    dfree(handle);
    if (sdy_tok) scope_dmm_yield_release(H.base);
    return res;
}
#else
static u32 run_with_io(u32 is_pb, u32 val, u32 *out_err, u32 *out_need_vdf) {
    volatile struct data *d = DATA();
    *out_err = DSQ_ERR_OK;
    *out_need_vdf = 0u;
    int sdy_tok = scope_dmm_yield_acquire(0x100000ULL);
    int got_dmm = 0;
    for (u32 attempt = 0u; attempt <= DSQ_DMM_MAX_RETRIES; attempt++) {
        if (host_dmm_alloc() == 0) { got_dmm = 1; break; }
        if (attempt < DSQ_DMM_MAX_RETRIES) {
            d->dmm_retry++;
            host_sleep_retry();
        }
    }
    if (!got_dmm) {
        if (sdy_tok) scope_dmm_yield_release(0x100000ULL);
        d->dmm_fail++;
        *out_err = DSQ_ERR_ALLOC;
        return 0u;
    }
    if (host_devmem_open() != 0) {
        host_dmm_free();
        if (sdy_tok) scope_dmm_yield_release(0x100000ULL);
        *out_err = DSQ_ERR_DEVMEM;
        return 0u;
    }
    struct dsq_io io;
    u32 r = do_switch_inner(&io, is_pb, val, out_err, out_need_vdf);
    host_dmm_free();
    if (sdy_tok) scope_dmm_yield_release(0x100000ULL);
    return r;
}
#endif

/* ------------------------------------------------------------------ Wave 12 Playback Aspect Bridge Entrypoint */
/* Called from libmpr.so play57proxy_v2 via bridge @ libmpr_base + 0x459f10:
 *   pb_word in { 0 / 0x50420000 (16:9), 0x50420203 (3:2), 0x5042050c (2.4:1) }.
 * Preserves DSQ_REG @ 0x001157c0 untouched, writes PB_ASPECT_REG @ 0x001157d0 + L1D/L2 inv + VDF layout! */
static __attribute__((noinline, used)) u32 dsq_set_pb_aspect(u32 pb_word) {
    volatile struct data *d = DATA();
    d->pb_calls++;
    if (!is_valid_pb_word(pb_word)) {
        d->pb_err = DSQ_ERR_BADARG;
        return 0u;
    }
    u32 want = canon_pb_word(pb_word);
    u32 cached = __atomic_load_n(&d->last_pb, __ATOMIC_ACQUIRE);
    if (canon_pb_word(cached) == want) {
        if (cached == 0u) __atomic_store_n(&d->last_pb, want, __ATOMIC_RELEASE);
        d->pb_err = DSQ_ERR_OK;
        return 1u;
    }

    int got_lock = 0;
    for (u32 attempt = 0u; attempt <= 20u; attempt++) {
        if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) == 0u) {
            got_lock = 1;
            break;
        }
        if (attempt < 20u) sleep_20ms();
    }
    if (!got_lock) {
        d->busy_skip++;
        d->pb_err = DSQ_ERR_ALLOC;
        return 0u;
    }

    u32 ok = 1u;
    u32 err = DSQ_ERR_OK;
    u32 need_vdf = 0u;
    cached = __atomic_load_n(&d->last_pb, __ATOMIC_ACQUIRE);
    if (canon_pb_word(cached) != want) {
        ok = run_with_io(1u, want, &err, &need_vdf);
    }
    if (ok && need_vdf) {
        trigger_vdf_layout();
    }
    d->pb_err = err;
    if (ok) d->pb_ok++;
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return ok;
}

/* ------------------------------------------------------------------ 5 Menu Entrypoints */

/* leaf +0x70 & donor rows +0x58: initialize runtime labels before first paint, always visible! */
u32 dsq_cond(void) {
    ensure_labels();
    return 1u;
}

__attribute__((noinline)) static void dsq_emit_toast(volatile struct data *d, u32 target) {
    static const char msgs[DSQ_NSTATES][22] = {
        "DE-SQUEEZE * OFF",
        "DE-SQUEEZE * 1.33X H",
        "DE-SQUEEZE * 1.50X H",
        "DE-SQUEEZE * 1.60X H",
        "DE-SQUEEZE * 1.80X H",
        "DE-SQUEEZE * 2.00X H",
        "DE-SQUEEZE * 1.33X V",
        "DE-SQUEEZE * 1.50X V",
        "DE-SQUEEZE * 1.60X V",
        "DE-SQUEEZE * 1.80X V",
        "DE-SQUEEZE * 2.00X V",
    };
    if (target >= DSQ_NSTATES) return;
    u32 acc = (target == 0u) ? UX_ACCENT_SLATE : UX_ACCENT_CYAN;
#ifndef HOST_TEST
    u64 app_base = H.base;
#else
    u64 app_base = 0x100000ULL;
#endif
    if (ux_post_toast(app_base, UX_SRC_DSQ, UX_PRIO_ACTION, acc, 1500u, UX_TF_REPLACE_SRC, msgs[target])) {
        d->toast_sent++;
    }
}

/* leaf +0xa8 & all 11 rows +0x98 inhibit: 0 = enabled in Stills (2), Movie (3), & Playback (4); 1 = greyed out elsewhere. */
u32 dsq_avail(void) {
    ensure_labels();
    u32 sm = sysmode();
    return (sm == 2u || sm == 3u || sm == 4u) ? 0u : 1u;
}

/* leaf +0x78: returns browsed staged choice, else lock-free RAM-only cached_state (0 DMM, 0 /dev/mem, 0 DMA!). */
u32 dsq_get(void) {
    volatile struct data *d = DATA();
    ensure_labels();
    u32 s = d->staged;
    d->gets++;
    if (s) return s - 1u;
    u32 now = __atomic_load_n(&d->cached_state, __ATOMIC_ACQUIRE);
    if (now >= DSQ_NSTATES) now = 0u;
    d->last = now;
    return now;
}

/* leaf +0x80: stage browsed choice (0..10). */
void dsq_set(u32 raw) {
    ensure_labels();
    if (raw < DSQ_NSTATES) DATA()->staged = raw + 1u;
}

/* leaf +0x88: confirm alias -> serialized transactional switch + live EVF/LCD/HDMI VDF layout refresh + UXMB toast! */
u32 dsq_commit(u32 alias) {
    volatile struct data *d = DATA();
    ensure_labels();

    /* Wave 25 [P2-01]: 5 x 15 ms spin-retry when d->busy is transiently held (eliminates silent dropped presses!). */
    int got_lock = 0;
    for (u32 attempt = 0u; attempt <= DSQ_BUSY_MAX_RETRIES; attempt++) {
        if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) == 0u) {
            got_lock = 1;
            break;
        }
        if (attempt < DSQ_BUSY_MAX_RETRIES) sleep_15ms();
    }
    if (!got_lock) {
        d->busy_skip++;
        return 0u;
    }

    u32 target = DSQ_NONE;
    for (u32 k = 0u; k < DSQ_NSTATES; k++) {
        if (DSQ_ALIASES[k] == alias) target = k;
    }

    u32 sm = sysmode();
    d->staged      = 0u;
    d->commits++;
    d->last_sm     = sm;
    d->last_alias  = alias;
    d->last_target = target;

    u32 ok = 0u;
    u32 err = DSQ_ERR_OK;
    u32 need_vdf = 0u;
    if (target >= DSQ_NSTATES) {
        err = DSQ_ERR_BADARG;
    } else if (sm != 2u && sm != 3u && sm != 4u) {
        err = DSQ_ERR_BADMODE;
    } else {
        ok = run_with_io(0u, target, &err, &need_vdf);
    }

    /* Release DMM unit 0x192 inside run_with_io BEFORE triggering VDF layout! */
    if (ok && need_vdf) {
        trigger_vdf_layout();
    }

    d->err = err;
    if (ok) {
        d->last = target;
        d->ok_cnt++;
        dsq_emit_toast(d, target);
    } else {
        d->fail_cnt++;
    }

    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return ok;
}
