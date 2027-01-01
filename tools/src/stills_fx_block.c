/*
 * stills_fx_block.c — Wave 19 High-Speed Level 37 PIC Runtime Block for
 *                     `stills_fx_c2_v1` (ILCE-7CM2 / Sony a7C II, Ver. 2.01).
 *
 * Wave 19 Improvements (F-12, F-15):
 *   - max_workers = 2u (3 total threads matching Sony Cpus_allowed=7 -> 0 lock convoys!)
 *   - Per-shot reusable staging buffer (1 mmap across mainJpg/screenNail/thumJpg -> cuts ~40% page faults!)
 *   - Live Composite direct cached-RAM snapshot (skips redundant 10-18 MB `:uc` DMM readback!)
 *   - Seqlock on `ghost_seq` (odd while writing, even when stable -> zero torn UI reads!)
 *   - Atomic `dexp_va/cap` swap on Live Composite re-arm (zero `double_exp_armed` N->0->N+1 flicker!)
 */
#include "stills_fx_core.h"
#if (defined(_WIN32) || defined(__x86_64__)) && !defined(HOST_TEST)
#define HOST_TEST 1
#include "fsys_sd_common.h"
#undef HOST_TEST
#else
#include "fsys_sd_common.h"
#endif
#include "ux_toast_bus.h"
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

typedef sfx_u8  u8;
typedef sfx_u16 u16;
typedef sfx_u32 u32;
typedef sfx_u64 u64;
typedef sfx_s32 s32;
typedef sfx_s64 s64;

struct sfx_label_slot {
    u32  va_a;
    u32  va_b;
    u32  exp_a;
    u32  exp_b;
    char text[16];
};

#ifndef SFX_INLINE_HOST_POOL
#include "stills_fx_pool.h"
#endif

#ifndef HOST_TEST
#include "stills_fx_core.c"
#endif

/* =========================================================================
 * 64-Byte Level 37 Block Header (Offset 0x00 of pb_block)
 * ========================================================================= */

struct sfx_hdr {
    u32 magic;       /* +0x00: 0x58465453 ('STFX') */
    u32 version;     /* +0x04: 1 */
    u64 appfw_base;  /* +0x08: filled by readcheck.c pb_make_block */
    u64 data;        /* +0x10: 4096 B RW data page, filled by pb_make_block */
    u32 e_avail;     /* +0x18: 0x40 */
    u32 e_get;       /* +0x1c */
    u32 e_set;       /* +0x20 */
    u32 e_commit;    /* +0x24 */
    u32 rows_off;    /* +0x28: 9 x 0xb8 option rows appended at end of pb_block */
    u32 nrows;       /* +0x2c: 9 */
    u32 e_cond;      /* +0x30 */
    u32 e_hook;      /* +0x34: sfx_hook_record_still offset (read by 0x1656300 cave) */
    u32 e_worker;    /* +0x38: sfx_worker_entry offset (PIC 3-core worker entry) */
    u32 reserved2;   /* +0x3c: 0 */
};

_Static_assert(sizeof(struct sfx_hdr) == 0x40u, "sfx_hdr must be 64 bytes");

#define SFX_MENU_ROWS     13u /* 9 modes (0..8) + Row 9..12 (Grain+/Clean/Mist/ColorChrome) */
#define SFX_ALIAS_GRAIN   999u
#define SFX_ALIAS_CLEAN   1000u
#define SFX_ALIAS_MIST    1001u
#define SFX_ALIAS_CHROME  298u
#define SFX_PARITY_MAGIC  0x394E5247u /* 'GRN9' */
#define SFX_NSTOCKS       13u         /* 0=Stock, 1..6=Roll A (Fuji), 7..12=Roll B (Kodak/Cine) */
#ifndef PEER_DSQ_LEAF_VA
#define PEER_DSQ_LEAF_VA  0x05A10C08ULL /* dsqmenu_c2_v2 leaf (didx=0x421, mid=1044) */
#define PEER_DSQ_MAGIC    0x32515344u   /* 'DSQ2' */
#endif
#define PEER_SCRP_LEAF_VA      0x059F91D0ULL /* step_crop_c2_v1 leaf */
#define PEER_SCRP_MAGIC        0x50524353u   /* 'SCRP' */
#define PEER_SCRP_GLRY_MAGIC   0x474C5259u   /* 'GLRY' */
typedef u32 (*sfx_scrp_cb_t)(u32 op, const u8 *in, u32 in_len, u8 *out, u32 out_cap, u32 *out_len, u32 *out_wh);

#ifndef HOST_TEST
static const volatile struct sfx_hdr H __attribute__((section(".text.hdr"), used)) = {
    SFX_MAGIC, 1u, 0ULL, 0ULL, 0x40u, 0u, 0u, 0u, 0u, SFX_MENU_ROWS, 0u, 0u, 0u, 0u
};
#else
struct sfx_hdr H = {
    SFX_MAGIC, 1u, 0ULL, 0ULL, 0x40u, 0u, 0u, 0u, 0u, SFX_MENU_ROWS, 0u, 0u, 0u, 0u
};
#endif

/* =========================================================================
 * 4 KB Volatile RAM State & Level 36 Telemetry (`PB_DATA_WORDS = 24`)
 * ========================================================================= */

#define SFX_DEXP_MAX_BYTES  (48u * 1024u * 1024u)
#define SFX_STAGE_MAX_BYTES (48u * 1024u * 1024u)
#define SFX_DRAM_PHYS_LO    0x400000000ULL
#define SFX_DRAM_PHYS_HI    0x500000000ULL

struct sfx_data {
    volatile u32 staged;           /* dw[0]  +0x00 */
    volatile u32 gets;             /* dw[1]  +0x04 */
    volatile u32 commits;          /* dw[2]  +0x08 */
    volatile u32 last;             /* dw[3]  +0x0c */
    volatile u32 label;            /* dw[4]  +0x10 */
    volatile u32 label_id;         /* dw[5]  +0x14 */

    volatile u32 mode;             /* dw[6]  +0x18 */
    volatile u32 shots_processed;  /* dw[7]  +0x1c */
    volatile u32 double_exp_armed; /* dw[8]  +0x20 */
    volatile u32 last_err;         /* dw[9]  +0x24 */
    volatile u32 ms_elapsed;       /* dw[10] +0x28 */
    volatile u32 last_wh;          /* dw[11] +0x2c */
    volatile u32 last_in_bytes;    /* dw[12] +0x30 */
    volatile u32 last_out_bytes;   /* dw[13] +0x34 */
    volatile u32 dexp_buf_bytes;   /* dw[14] +0x38 */
    volatile u32 mmap_active;      /* dw[15] +0x3c */
    volatile u32 pass_thru_cnt;    /* dw[16] +0x40 */
    volatile u32 busy_skips;       /* dw[17] +0x44 */
    volatile u32 scn_processed;    /* dw[18] +0x48 */
    volatile u32 thm_processed;    /* dw[19] +0x4c */
    volatile u32 mode_switches;    /* dw[20] +0x50 */
    volatile u32 dmm_map_ok;       /* dw[21] +0x54 */
    volatile u32 dmm_map_fail;     /* dw[22] +0x58 */
    volatile u32 shot_seq;         /* dw[23] +0x5c */

    volatile u32 hook_lock;
    volatile u32 label_lock;
    u64          libobj_base;
    u64          libmpr_base;

    u64          dexp_va;
    u64          dexp_cap;
    u32          dexp_main_len;
    u32          dexp_scn_len;
    u32          dexp_thm_len;
    u16          dexp_main_w;
    u16          dexp_main_h;

    u64          rec[20u]; /* Frozen 10-slot size so ghost_magic stays pinned at +0x180! */

    u32          pt_resolved;
    u32          pt_pad;
    u64          fn_pt_create;
    u64          fn_pt_join;
    u64          fn_pt_attr_init;
    u64          fn_pt_attr_inherit;
    u64          fn_pt_attr_policy;
    u64          fn_pt_attr_param;
    u64          fn_pt_attr_stack;
    u64          fn_pt_attr_destroy;

    /* Wave 18/19 Inline 64x48 Y8 Ghost (F-15: ghost_seq is an even/odd seqlock!) */
    volatile u32 ghost_magic;      /* +0x180: SFX_GHOST_MAGIC ('GHST') */
    volatile u32 ghost_ready;      /* +0x184: 1 while valid 64x48 ghost is populated */
    volatile u32 ghost_seq;        /* +0x188: ODD while writing ghost_y, EVEN when consistent! */
    volatile u32 ghost_pad;        /* +0x18c */
    u8           ghost_y[SFX_GHOST_W * SFX_GHOST_H]; /* +0x190..+0xd8f */

    /* Wave 24 Parity Extension (+0xd90..+0xe00, 100% volatile RAM, preserves all existing ABI!) */
    volatile u32 parity_magic;               /* +0xd90: SFX_PARITY_MAGIC ('GRN9') */
    u8           stock_grain_lvl[SFX_NSTOCKS]; /* +0xd94..+0xda0: Per-stock grain level 0..9 */
    u8           dual_save_clean;            /* +0xda1: 0=Off, 1=Save clean original to /DCIM/101CLEAN/ */
    u8           mist_mode;                  /* +0xda2: Wave 33.2 Optical Mist (0=Off,1=1/8,2=1/4,3=HDF) */
    u8           color_chrome;               /* +0xda3: Wave 33.2 Fuji Color Chrome (0=Off,1=Weak,2=Strong) */
    volatile u32 active_stock_idx;           /* +0xda4: last active stock 0..12 */
    volatile u32 eff_grain_lvl;              /* +0xda8: effective grain level on last shot (0..9) */
    volatile u32 clean_saved_cnt;            /* +0xdac: count of clean originals saved */
    volatile u32 clean_err_cnt;              /* +0xdb0: count of clean write errors */
    volatile u32 clean_seq;                  /* +0xdb4: monotonic CLN0xxxx sequence */
    volatile u32 toast_sent;                 /* +0xdb8: UXMB v1 toast telemetry */
    volatile u32 disarm_pending;             /* +0xdbc: Wave 25 [P2-03] atomic deferred disarm while hook_lock held */
    u64          rec_ext[8u];                /* +0xdc0..+0xdff: mktext RecordPtr slots for rows 9..12 */

    /* Wave 33.2 (#183) Cached Ver. 2.01 libInfraFsys.so (eSOL PrFILE2) SD Card API (+0xe00..+0xe40) */
    u32          fsys_resolved;
    u32          fsys_pad;
    u64          fn_fsys_get_drv;
    u64          fn_fsys_get_mnt;
    u64          fn_fsys_mkdir;
    u64          fn_fsys_open;
    u64          fn_fsys_write;
    u64          fn_fsys_flush;
    u64          fn_fsys_close;
    u64          fn_fsys_find_first;
};

_Static_assert(sizeof(struct sfx_data) <= 0x1000u, "sfx_data must fit in 4096 B page");
_Static_assert(__builtin_offsetof(struct sfx_data, ghost_magic)    == 0x180u, "ghost_magic ABI");
_Static_assert(__builtin_offsetof(struct sfx_data, ghost_ready)    == 0x184u, "ghost_ready ABI");
_Static_assert(__builtin_offsetof(struct sfx_data, ghost_seq)      == 0x188u, "ghost_seq ABI");
_Static_assert(__builtin_offsetof(struct sfx_data, ghost_y)        == 0x190u, "ghost_y ABI");
_Static_assert(__builtin_offsetof(struct sfx_data, parity_magic)   == 0xd90u, "parity_magic ABI");
_Static_assert(__builtin_offsetof(struct sfx_data, mist_mode)      == 0xda2u, "mist_mode ABI");
_Static_assert(__builtin_offsetof(struct sfx_data, color_chrome)   == 0xda3u, "color_chrome ABI");
_Static_assert(__builtin_offsetof(struct sfx_data, disarm_pending) == 0xdbcu, "disarm_pending ABI");

_Static_assert(__builtin_offsetof(struct sfx_data, fn_pt_attr_destroy) ==
               __builtin_offsetof(struct sfx_data, fn_pt_create) + 7u * sizeof(u64), "pt fn table contiguous");
_Static_assert(__builtin_offsetof(struct sfx_data, fn_fsys_close) ==
               __builtin_offsetof(struct sfx_data, fn_fsys_get_drv) + 6u * sizeof(u64), "fsys fn table contiguous");

static inline struct sfx_data *DATA(void) {
    return (struct sfx_data *)(u64)H.data;
}

/* =========================================================================
 * Sony Ver. 2.01 DefStruct::AreaInfo, JpgInfo & mpr_RecordStill_in_t
 * ========================================================================= */

struct sfx_area_info {
    u32 mem_handle;
    u32 data_offset;
    u32 valid_size;
    u32 unit_id;
};

struct sfx_jpg_info {
    struct sfx_area_info exif_src;
    u8                   pad_10[0x80];
    struct sfx_area_info main_jpg;
    struct sfx_area_info thum_jpg;
    struct sfx_area_info screen_nail;
};

_Static_assert(sizeof(struct sfx_jpg_info) == 0xC0u, "JpgInfo must be 0xC0 bytes");

struct sfx_record_still_in {
    struct sfx_jpg_info *jpg0;
    void                *hif0;
    void                *raw0;
    struct sfx_jpg_info *jpg1;
    void                *hif1;
    void                *raw1;
    void                *dum;
};

typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef void *(*mpr_get_unit_t)(u32 mem_handle, void *unit_out, u32 calc_virt, void *unused);
typedef u32   (*mpr_record_still_t)(void *in_param, void *out_param);
typedef void *(*sfx_dlsym_t)(void *handle, const char *sym);
typedef int   (*sfx_pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*sfx_pt_join_t)(u64 tid, void **retval);
typedef int   (*sfx_pt_attr_init_t)(void *attr);
typedef int   (*sfx_pt_attr_setint_t)(void *attr, int val);
typedef int   (*sfx_pt_attr_setparam_t)(void *attr, const void *param);
typedef int   (*sfx_pt_attr_setsize_t)(void *attr, u64 val);
typedef int   (*sfx_pt_attr_destroy_t)(void *attr);
typedef int   (*sfx_fsys_get_drv_t)(const char *dev);
typedef u32   (*sfx_fsys_get_mnt_t)(void);
typedef int   (*sfx_fsys_mkdir_t)(const char *path);
typedef int   (*sfx_fsys_open_t)(const char *path, void **out_hdl, u32 flags);
typedef int   (*sfx_fsys_write_t)(void *hdl, const void *buf, int size);
typedef int   (*sfx_fsys_hdl_t)(void *hdl);

/* =========================================================================
 * Raw AArch64 Linux Syscalls & Host Test Shims
 * ========================================================================= */

#ifndef HOST_TEST

static inline long sc1(long nr, long a0) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a0;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline long sc2(long nr, long a0, long a1) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory", "cc");
    return x0;
}
static inline long sc3(long nr, long a0, long a1, long a2) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static inline long sc4(long nr, long a0, long a1, long a2, long a3) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    register long x3 __asm__("x3") = a3;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}
static inline long sc6(long nr, long a0, long a1, long a2, long a3, long a4, long a5) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    register long x3 __asm__("x3") = a3;
    register long x4 __asm__("x4") = a4;
    register long x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}

#define SFX_DSB_SY()    __asm__ volatile("dsb sy" ::: "memory")
#define SFX_CPU_RELAX() __asm__ volatile("yield" ::: "memory")

__attribute__((noinline)) static void *sfx_anon_mmap(u64 bytes, u64 *out_aligned_cap) {
    u64 cap = (bytes + 0xFFFULL) & ~0xFFFULL;
    if (cap == 0ULL) cap = 0x1000ULL;
    long r = sc6(222, 0, (long)cap, 3, 0x22, -1, 0);
    if ((r & 0xFFFL) != 0 || (u64)r >= 0xfffffffffffff000ULL) return 0;
    *out_aligned_cap = cap;
    return (void *)(u64)r;
}
__attribute__((noinline)) static void sfx_anon_munmap(void *va, u64 cap) {
    if (va && cap) (void)sc2(215, (long)(u64)va, (long)cap);
}
__attribute__((noinline)) static u64 sfx_now_ms(void) {
    struct { s64 sec; s64 nsec; } ts = { 0, 0 };
    if (sc2(113, 1, (long)&ts) == 0) return (u64)ts.sec * 1000ULL + (u64)(ts.nsec / 1000000L);
    return 0ULL;
}
__attribute__((noinline)) static void sfx_sleep_ms(u32 ms) {
    struct { s64 sec; s64 nsec; } ts = { 0, (s64)ms * 1000000L };
    (void)sc2(101, (long)&ts, 0); /* SYS_nanosleep */
}

#else /* HOST_TEST */

extern void *sfx_host_anon_mmap(u64 bytes, u64 *out_aligned_cap);
extern void  sfx_host_anon_munmap(void *va, u64 cap);
extern u64   sfx_host_now_ms(void);
extern void  sfx_host_sleep_ms(u32 ms);
extern u32   sfx_host_sysmode(void);
extern u32   sfx_host_rec_status(void);
extern u32   sfx_host_label_make(void);
extern int   sfx_host_dmm_resolve(u32 handle, u8 **out_base, u32 *out_cap);
extern u32   sfx_host_stock_record_still(void *in_param, void *out_param);
extern void  sfx_host_setup_mt(struct sfx_workspace *ws, struct sfx_data *d);
extern void  sfx_host_get_active_stock(u32 *out_roll, u32 *out_cl);
extern u32   sfx_host_get_dsq_state(void);
extern int   sfx_host_write_clean_file(u32 seq, const u8 *buf, u32 len);

#define SFX_DSB_SY()    do {} while (0)
#define SFX_CPU_RELAX() do {} while (0)
#define sfx_anon_mmap   sfx_host_anon_mmap
#define sfx_anon_munmap sfx_host_anon_munmap
#define sfx_now_ms      sfx_host_now_ms
#define sfx_sleep_ms    sfx_host_sleep_ms

#endif /* HOST_TEST */

__attribute__((noinline)) static void sfx_burst_copy(void *dst, const void *src, u32 n) {
#ifndef HOST_TEST
    sfx_memcpy(dst, src, n);
#else
    u8 *d = (u8 *)dst; const u8 *s = (const u8 *)src;
    for (u32 k = 0u; k < n; k++) d[k] = s[k];
#endif
}

__attribute__((noinline)) static int sfx_try_lock_spin(volatile u32 *lk, u32 max_spins) {
    for (u32 i = 0u; i <= max_spins; i++) {
        u32 expected = 0u;
        if (__atomic_compare_exchange_n(lk, &expected, 1u, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return 1;
        SFX_CPU_RELAX();
    }
    return 0;
}
static inline void sfx_unlock(volatile u32 *lk) {
    __atomic_store_n(lk, 0u, __ATOMIC_RELEASE);
}

#define SFX_HOOK_LOCK_STEP_MS 5u
#define SFX_HOOK_LOCK_MAX_MS  250u

/* Wave 25 [P2-03]: Wait cleanly with 5 ms nanosleep steps up to 250 ms so burst stills
 * never fall through silently to unprocessed stock JPEG when the prior frame holds hook_lock! */
static int sfx_lock_wait_ms(volatile u32 *lk, u32 max_ms, u32 step_ms) {
    u32 waited = 0u;
    for (;;) {
        if (sfx_try_lock_spin(lk, 64u)) return 1;
        if (waited >= max_ms) return 0;
        sfx_sleep_ms(step_ms);
        waited += step_ms;
    }
}

__attribute__((noinline)) static u32 read_sysmode_direct(void) {
#ifndef HOST_TEST
    if (H.appfw_base < 0x10000ULL) return 2u;
    const volatile u32 *fn = (const volatile u32 *)(H.appfw_base + APPFW_SYSTEM_MODE);
    for (u32 k = 0u; k < 5u; k++) if (fn[k] != G_SYSMODE[k]) return 0u;
    u32 sm = *(const volatile u32 *)(H.appfw_base + APPFW_SYSMODE_OFF);
    return (sm == 0u) ? 2u : sm;
#else
    return sfx_host_sysmode();
#endif
}

__attribute__((noinline)) static u32 read_rec_status_direct(void) {
#ifndef HOST_TEST
    if (H.appfw_base < 0x10000ULL) return 0u;
    const volatile u32 *fn = (const volatile u32 *)(H.appfw_base + APPFW_REC_STATUS_FN);
    for (u32 k = 0u; k < 5u; k++) if (fn[k] != G_REC_STATUS[k]) return 0u;
    return *(const volatile u32 *)(H.appfw_base + APPFW_REC_STATUS_OFF);
#else
    return sfx_host_rec_status();
#endif
}

#ifndef HOST_TEST
__attribute__((noinline)) static int sfx_str_ends_with(const char *line, u32 len, const char *suffix, u32 slen) {
    if (len < slen) return 0;
    for (u32 i = 0u; i < slen; i++) if (line[len - slen + i] != suffix[i]) return 0;
    return 1;
}

__attribute__((noinline)) static u64 find_lib_rx_base(const char *suffix, u32 slen) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    u8 buf[512]; char line[256];
    u32 n = 0u; int over = 0; u64 found_base = 0ULL;
    long fd = sc3(56, -100, (long)s_maps, 0);
    if (fd < 0) return 0ULL;
    for (;;) {
        long r = sc3(63, fd, (long)buf, (long)sizeof(buf));
        if (r <= 0) break;
        for (long i = 0; i < r; i++) {
            char c = (char)buf[i];
            if (c != '\n') { if (n + 1u < sizeof(line)) line[n++] = c; else over = 1; continue; }
            line[n] = '\0';
            if (!over && !found_base && sfx_str_ends_with(line, n, suffix, slen)) {
                u64 lo = 0ULL; u32 p = 0u;
                while (p < n) {
                    char ch = line[p];
                    u32 d = (ch >= '0' && ch <= '9') ? (u32)(ch - '0') :
                            (ch >= 'a' && ch <= 'f') ? (u32)(ch - 'a' + 10) : 99u;
                    if (d > 15u) break;
                    lo = (lo << 4) | d; p++;
                }
                while (p < n && line[p] != ' ') p++;
                if (p + 15u <= n && line[p+1u] == 'r' && line[p+3u] == 'x' &&
                    sfx_str_ends_with(line + p + 6u, 9u, "00000000 ", 9u) &&
                    (lo & 0xFFFULL) == 0ULL) found_base = lo;
            }
            n = 0u; over = 0;
        }
        if (found_base) break;
    }
    (void)sc1(57, fd);
    return found_base;
}

__attribute__((noinline)) static u32 label_make(void) {
    static const char s_obj[] = "/libObj.so";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    struct sfx_data *d = DATA();
    if (!d || H.appfw_base < 0x10000ULL) return 2u;

    u64 lb = d->libobj_base;
    if (lb < 0x10000ULL) {
        lb = find_lib_rx_base(s_obj, 10u);
        if (lb < 0x10000ULL) return 2u;
        d->libobj_base = lb;
    }
    for (u32 k = 0u; k < 7u; k++) if (((const volatile u32 *)(lb + LIBOBJ_INST))[k] != G_INST[k]) return 2u;
    for (u32 k = 0u; k < 8u; k++) if (((const volatile u32 *)(lb + LIBOBJ_MKTEXT))[k] != G_MKTEXT[k]) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = (impl >= 0x10000ULL) ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (table < 0x10000ULL) return 3u;

    for (u32 k = 0u; k < SFX_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.appfw_base + SFX_LABELS[k].va_a);
        u32 vb = *(const volatile u32 *)(H.appfw_base + SFX_LABELS[k].va_b);
        if (!(va == SFX_LABELS[k].exp_a || (va >> 24) == 1u) ||
            !(vb == SFX_LABELS[k].exp_b || (vb >> 24) == 1u)) return 4u;
    }

    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 5u;

    u32 code = 1u;
    for (u32 k = 0u; k < SFX_NLABELS && code == 1u; k++) {
        u64 *rslot = (k < 10u) ? &d->rec[2u * k] : &d->rec_ext[2u * (k - 10u)];
        int id = ((mktext_t)(lb + LIBOBJ_MKTEXT))((void *)table, SFX_LABELS[k].text, (void *)rslot);
        if (id == -1 || ((u32)id >> 24) != 1u) { code = 3u; break; }
        if (k == 0u) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (sc4(68, fd, (long)&v, 4, (long)(H.appfw_base + SFX_LABELS[k].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.appfw_base + SFX_LABELS[k].va_b)) != 4) {
            code = 5u; break;
        }
    }
    (void)sc1(57, fd);
    return code;
}
#else
static u32 label_make(void) { return sfx_host_label_make(); }
#endif

__attribute__((noinline)) static void ensure_labels(void) {
    struct sfx_data *d = DATA();
    if (!d || __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    if (!sfx_try_lock_spin(&d->label_lock, 256u)) return;
    if (d->label == 0u) {
        __atomic_store_n(&d->label, 9u, __ATOMIC_RELEASE);
        u32 res = label_make();
        __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
    }
    sfx_unlock(&d->label_lock);
}

/* =========================================================================
 * Double Exposure / Live Composite Armed Buffer Lifecycle & Seqlock Ghost
 * ========================================================================= */

__attribute__((noinline)) static void sfx_munmap_tracked(struct sfx_data *d, void *va, u64 cap) {
    if (va && cap) {
        sfx_anon_munmap(va, cap);
        if (d->mmap_active > 0u) __atomic_fetch_sub(&d->mmap_active, 1u, __ATOMIC_RELAXED);
    }
}

__attribute__((noinline)) static void sfx_disarm_double_exp_locked(struct sfx_data *d) {
    u64 old_va = d->dexp_va, old_cap = d->dexp_cap;
    d->dexp_va = 0ULL; d->dexp_cap = 0ULL;
    d->dexp_main_len = 0u; d->dexp_scn_len = 0u; d->dexp_thm_len = 0u;
    d->dexp_main_w = 0u; d->dexp_main_h = 0u; d->dexp_buf_bytes = 0u;
    __atomic_store_n(&d->ghost_ready, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->double_exp_armed, 0u, __ATOMIC_RELEASE);
    sfx_munmap_tracked(d, (void *)old_va, old_cap);
}

/* Wave 25 [P2-03]: Race-free unlock + deferred disarm drain (Dekker double-check).
 * Eliminates the 48 MB Double Exposure disarm leak if a menu switch arrives while hook_lock is held! */
__attribute__((noinline)) static void sfx_unlock_and_drain(struct sfx_data *d) {
    for (;;) {
        if (__atomic_exchange_n(&d->disarm_pending, 0u, __ATOMIC_ACQ_REL) != 0u) {
            sfx_disarm_double_exp_locked(d);
        }
        sfx_unlock(&d->hook_lock);
        if (__atomic_load_n(&d->disarm_pending, __ATOMIC_ACQUIRE) == 0u) return;
        if (!sfx_try_lock_spin(&d->hook_lock, 0u)) return;
    }
}

/* F-15: Atomic seqlock publish of 64x48 Y8 ghost (odd while copying, even when stable -> 0 torn reads!) */
static void sfx_publish_ghost_seqlock(struct sfx_data *d, struct sfx_jpeg_dec *opt_dec,
                                      const u8 *g_src, u32 g_len) {
    struct sfx_jpeg_dec *gdec = opt_dec;
    u64 dec_cap = 0ULL;
    if (!gdec) {
        gdec = (struct sfx_jpeg_dec *)sfx_anon_mmap(sizeof(*gdec), &dec_cap);
        if (!gdec) return;
        d->mmap_active++;
    }

    u8 tmp_ghost[SFX_GHOST_W * SFX_GHOST_H];
    if (sfx_extract_ghost_64x48(gdec, g_src, g_len, tmp_ghost) == SFX_OK) {
        u32 s0 = __atomic_load_n(&d->ghost_seq, __ATOMIC_RELAXED);
        u32 odd = (s0 & 1u) ? (s0 + 2u) : (s0 + 1u);
        __atomic_store_n(&d->ghost_seq, odd, __ATOMIC_RELEASE);
        SFX_DSB_SY();
        sfx_burst_copy(d->ghost_y, tmp_ghost, SFX_GHOST_W * SFX_GHOST_H);
        d->ghost_magic = SFX_GHOST_MAGIC;
        __atomic_store_n(&d->ghost_ready, 1u, __ATOMIC_RELEASE);
        SFX_DSB_SY();
        __atomic_store_n(&d->ghost_seq, odd + 1u, __ATOMIC_RELEASE);
    }

    sfx_munmap_tracked(d, gdec, dec_cap);
}

/* F-15: Atomic armed-buffer swap (never drops double_exp_armed N->0->N+1 on Live Comp!) */
__attribute__((noinline)) static void sfx_install_armed_bundle_locked(struct sfx_data *d, struct sfx_jpeg_dec *opt_dec,
                                            u8 *buf, u64 cap, u32 main_len, u32 scn_len, u32 thm_len,
                                            u16 w1, u16 h1, u32 arm_cnt) {
    u64 old_va = d->dexp_va, old_cap = d->dexp_cap;

    const u8 *g_src = (scn_len > 0u) ? (buf + main_len) : ((thm_len > 0u) ? (buf + main_len + scn_len) : buf);
    u32       g_len = (scn_len > 0u) ? scn_len          : ((thm_len > 0u) ? thm_len                   : main_len);
    sfx_publish_ghost_seqlock(d, opt_dec, g_src, g_len);

    d->dexp_va        = (u64)buf;
    d->dexp_cap       = cap;
    d->dexp_main_len  = main_len;
    d->dexp_scn_len   = scn_len;
    d->dexp_thm_len   = thm_len;
    d->dexp_main_w    = w1;
    d->dexp_main_h    = h1;
    d->dexp_buf_bytes = (u32)cap;
    d->last_wh        = ((u32)w1 << 16) | (u32)h1;
    d->last_in_bytes  = main_len;
    d->last_out_bytes = main_len;
    __atomic_store_n(&d->double_exp_armed, arm_cnt ? arm_cnt : 1u, __ATOMIC_RELEASE);

    sfx_munmap_tracked(d, (void *)old_va, old_cap);
}

/* =========================================================================
 * Wave 24 Parity: Active Film Stock Detection, UXMB Toast & Clean Copy I/O
 * ========================================================================= */

__attribute__((noinline)) static const char *sfx_nth_zstr(const char *z, u32 idx) {
    while (idx-- > 0u) { while (*z++) {} }
    return z;
}

static u32 sfx_map_stock_idx(u32 roll, u32 cl, u32 *out_is_800t) {
    static const u8 k_cl[12] = { 4u, 5u, 6u, 17u, 7u, 18u, 4u, 5u, 17u, 18u, 6u, 7u };
    *out_is_800t = 0u;
    if (roll == 1u || roll == 2u) {
        u32 base = (roll - 1u) * 6u;
        for (u32 i = 0u; i < 6u; i++) {
            if (cl == (u32)k_cl[base + i]) {
                u32 idx = base + i + 1u;
                if (idx == 10u) *out_is_800t = 1u;
                return idx;
            }
        }
    }
    return 0u;
}

#ifndef HOST_TEST
__attribute__((noinline)) static u64 sfx_peer_dp(u64 leaf_va, u32 magic) {
    if (H.appfw_base < 0x10000ULL) return 0ULL;
    u64 fn_va = *(const volatile u64 *)(H.appfw_base + leaf_va + 0xa8ULL);
    if (fn_va < 0x10000ULL || (fn_va >= H.appfw_base && fn_va < H.appfw_base + 0x08000000ULL)) return 0ULL;
    u64 blk = fn_va & ~0xfffULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] == magic && h32[1] == 1u && h64[1] == H.appfw_base &&
        blk + (u64)h32[6] == fn_va && h64[2] >= 0x10000ULL && (h64[2] & 0xfffULL) == 0ULL) {
        return h64[2];
    }
    return 0ULL;
}

__attribute__((noinline)) static u32 sfx_read_peer_dw(u64 leaf_va, u32 magic, u32 dw_idx) {
    u64 dp = sfx_peer_dp(leaf_va, magic);
    return dp ? ((const volatile u32 *)dp)[dw_idx] : 0u;
}
#endif

static u32 sfx_detect_active_stock(u32 *out_is_800t) {
    u32 roll = 0u, cl = 0u;
#ifndef HOST_TEST
    u32 r = sfx_read_peer_dw(PEER_FILM_LEAF_VA, PEER_FILM_MAGIC, 14u);
    if (r <= 2u) roll = r;
    if (H.appfw_base >= 0x10000ULL) {
        const volatile u32 *clfn = (const volatile u32 *)(H.appfw_base + APPFW_CL_VAL_FN);
        int ok = 1;
        for (u32 k = 0u; k < 4u; k++) if (clfn[k] != G_CL_VAL[k]) ok = 0;
        if (ok) cl = __atomic_load_n((const volatile u32 *)(H.appfw_base + APPFW_CL_VAL_OFF), __ATOMIC_ACQUIRE);
    }
#else
    sfx_host_get_active_stock(&roll, &cl);
#endif
    return sfx_map_stock_idx(roll, cl, out_is_800t);
}

static u32 sfx_detect_active_dsq(void) {
#ifndef HOST_TEST
    u32 st = sfx_read_peer_dw(PEER_DSQ_LEAF_VA, PEER_DSQ_MAGIC, 15u);
#else
    u32 st = sfx_host_get_dsq_state();
#endif
    return (st >= 1u && st <= 5u) ? st : 0u;
}

__attribute__((noinline)) static void sfx_emit_toast(struct sfx_data *d, u32 accent, const char *msg) {
    if (ux_post_toast(H.appfw_base, UX_SRC_SFX, UX_PRIO_ACTION, accent, 1500u, UX_TF_REPLACE_SRC, msg)) {
        d->toast_sent++;
    }
}

__attribute__((noinline)) static void sfx_emit_grain_toast(struct sfx_data *d, u32 stock, u32 lvl, u32 is_800t) {
    static const char SN[] = "STOCK CHROMENEG   VELVIAACROS RICOH REALA PORTRAGOLD  K64   800T  TRIX  AERO  ";
    char buf[36];
    const char *p = "GRAIN * ";
    u32 o = 0u;
    while (*p) buf[o++] = *p++;
    const char *sn = SN + ((stock < SFX_NSTOCKS) ? stock : 0u) * 6u;
    for (u32 i = 0u; i < 6u; i++) if (sn[i] != ' ') buf[o++] = sn[i];
    const char *t = (lvl == 0u) ? " OFF" : " LVL ";
    while (*t) buf[o++] = *t++;
    if (lvl != 0u) {
        buf[o++] = (char)('0' + lvl);
        if (is_800t) { for (t = " +HAL"; *t; ) buf[o++] = *t++; }
    }
    buf[o] = '\0';
    sfx_emit_toast(d, (lvl == 0u) ? UX_ACCENT_SLATE : UX_ACCENT_GOLD, buf);
}

/* Wave 25 [P2-03]: Zero-relocation FX mode switch UXMB toast */
__attribute__((noinline)) static void sfx_emit_mode_toast(struct sfx_data *d, u32 target) {
    static const char MN[] =
        "OFF\0" "35MM FINE\0" "35MM CLASSIC\0" "35MM 800T+HAL\0" "DOUBLE EXP\0"
        "ANAMORPH 1.33X\0" "ANAMORPH 1.6X\0" "LIVE COMP\0" "GALLERY FRAME\0";
    char buf[36];
    const char *p = "STILLS FX * ";
    u32 o = 0u;
    while (*p) buf[o++] = *p++;
    const char *m = sfx_nth_zstr(MN, (target < SFX_MODE_COUNT) ? target : 0u);
    while (*m && o < 35u) buf[o++] = *m++;
    buf[o] = '\0';
    sfx_emit_toast(d, (target == 0u) ? UX_ACCENT_SLATE : UX_ACCENT_GOLD, buf);
}

/* =========================================================================
 * 5 Native Sony Menu Entrypoints (`sfx_avail` pinned at offset 0x40!)
 * ========================================================================= */

#if !defined(HOST_TEST) && !defined(__APPLE__)
u32 __attribute__((section(".text.entry.0"), used)) sfx_avail(void) {
#else
u32 __attribute__((used)) sfx_avail(void) {
#endif
    ensure_labels();
    return (read_sysmode_direct() == 2u) ? 0u : 1u;
}

u32 __attribute__((used)) sfx_cond(void) {
    ensure_labels();
    return 1u;
}

#define SFX_NROWS 13u

u32 __attribute__((used)) sfx_get(void) {
    struct sfx_data *d = DATA();
    if (!d) return 0u;
    __atomic_fetch_add(&d->gets, 1u, __ATOMIC_RELAXED);
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st > 0u && st <= SFX_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < SFX_MODE_COUNT) ? m : 0u;
}

void __attribute__((used)) sfx_set(u32 raw) {
    struct sfx_data *d = DATA();
    if (!d) return;
    ensure_labels();
    if (raw < SFX_NROWS) __atomic_store_n(&d->staged, raw + 1u, __ATOMIC_RELEASE);
}

u32 __attribute__((used)) sfx_commit(u32 alias) {
    struct sfx_data *d = DATA();
    if (!d) return 0u;
    if (read_sysmode_direct() != 2u) {
        __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
        return 0u;
    }
    ensure_labels();
    d->parity_magic = SFX_PARITY_MAGIC;

    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
    __atomic_fetch_add(&d->commits, 1u, __ATOMIC_RELAXED);

    /* Wave 24 non-destructive toggle Row 9 (alias 999): cycle Per-Stock Grain Off, 1..9! */
    if (alias == SFX_ALIAS_GRAIN) {
        u32 is_800t = 0u;
        u32 stock = sfx_detect_active_stock(&is_800t);
        u32 nxt = ((u32)d->stock_grain_lvl[stock] + 1u) % 10u;
        d->stock_grain_lvl[stock] = (u8)nxt;
        d->active_stock_idx = stock;
        d->eff_grain_lvl = nxt;
        sfx_emit_grain_toast(d, stock, nxt, is_800t);
        return 1u;
    }

    /* Wave 24 non-destructive toggle Row 10 (alias 1000): toggle Side-by-Side Clean Copy! */
    if (alias == SFX_ALIAS_CLEAN) {
        u8 nv = (d->dual_save_clean == 0u) ? 1u : 0u;
        d->dual_save_clean = nv;
        sfx_emit_toast(d, nv ? UX_ACCENT_TEAL : UX_ACCENT_SLATE,
                       nv ? "STILLS FX * CLEAN COPY ON" : "STILLS FX * CLEAN COPY OFF");
        return 1u;
    }

    /* Wave 33.2 non-destructive toggle Row 11 (alias 1001): cycle Optical Mist HDF (0..3)! */
    if (alias == SFX_ALIAS_MIST) {
        static const char MT[] = "MIST * OFF\0MIST * BLACK 1/8\0MIST * BLACK 1/4\0MIST * WHITE HDF\0";
        u8 nv = (u8)(((u32)d->mist_mode + 1u) % (u32)SFX_MIST_COUNT);
        d->mist_mode = nv;
        sfx_emit_toast(d, nv ? UX_ACCENT_TEAL : UX_ACCENT_SLATE, sfx_nth_zstr(MT, nv));
        return 1u;
    }

    /* Wave 33.2 non-destructive toggle Row 12 (alias 298): cycle Fuji Color Chrome (0..2)! */
    if (alias == SFX_ALIAS_CHROME) {
        static const char CT[] = "CHROME * OFF\0CHROME * WEAK\0CHROME * STRONG\0";
        u8 nv = (u8)(((u32)d->color_chrome + 1u) % (u32)SFX_CHROME_COUNT);
        d->color_chrome = nv;
        sfx_emit_toast(d, nv ? UX_ACCENT_GOLD : UX_ACCENT_SLATE, sfx_nth_zstr(CT, nv));
        return 1u;
    }

    u32 target = 99u;
    for (u32 k = 0u; k < SFX_MODE_COUNT; k++) {
        if (SFX_ALIASES[k] == alias) { target = k; break; }
    }
    if (target >= SFX_MODE_COUNT) { d->last_err = SFX_ERR_BAD_ARG; return 0u; }

    u32 prev = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    __atomic_store_n(&d->mode, target, __ATOMIC_RELEASE);
    d->last = target;
    if (prev != target) __atomic_fetch_add(&d->mode_switches, 1u, __ATOMIC_RELAXED);

    if (((target != (u32)SFX_MODE_DOUBLE_EXP && target != (u32)SFX_MODE_LIVE_COMP) || target != prev) &&
        (__atomic_load_n(&d->double_exp_armed, __ATOMIC_ACQUIRE) != 0u ||
         __atomic_load_n(&d->hook_lock, __ATOMIC_ACQUIRE) != 0u)) {
        /* Wave 25 [P2-03]: Publish atomic disarm_pending BEFORE trying hook_lock (Dekker ordering)
         * so an in-flight shot immediately drains & munmaps the 48 MB buffer on lock release! */
        __atomic_store_n(&d->disarm_pending, 1u, __ATOMIC_RELEASE);
        if (sfx_try_lock_spin(&d->hook_lock, 4096u)) {
            sfx_unlock_and_drain(d);
        }
    }
    sfx_emit_mode_toast(d, target);
    return 1u;
}

/* =========================================================================
 * 2-Tier DMM AreaInfo Virtual Buffer Mapper
 * ========================================================================= */

struct sfx_mapped_area {
    u8  *ptr;
    u32  valid_len;
    u32  avail_cap;
    u64  munmap_va;
    u64  munmap_len;
    long devmem_fd;
};

__attribute__((noinline)) static int sfx_map_area(struct sfx_data *d, const struct sfx_area_info *ai,
                        struct sfx_mapped_area *ma) {
    ma->ptr = 0; ma->valid_len = 0u; ma->avail_cap = 0u;
    ma->munmap_va = 0ULL; ma->munmap_len = 0ULL; ma->devmem_fd = -1;
    if (!ai || ai->mem_handle == 0u || ai->valid_size < 4u) return 0;

#ifndef HOST_TEST
    static const char s_mpr[] = "/libmpr.so";
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";

    u64 mb = d->libmpr_base;
    if (mb < 0x10000ULL) {
        mb = find_lib_rx_base(s_mpr, 10u);
        if (mb < 0x10000ULL) { d->dmm_map_fail++; return 0; }
        d->libmpr_base = mb;
    }
    for (u32 k = 0u; k < 8u; k++) {
        if (((const volatile u32 *)(mb + LIBMPR_GET_UNIT))[k] != G_MPR_GETUNIT[k] ||
            ((const volatile u32 *)(mb + LIBMPR_DMM_DISP))[k] != G_MPR_DISP[k]) {
            d->dmm_map_fail++; return 0;
        }
    }

    u8 unit_buf[0xA8];
    for (u32 i = 0u; i < sizeof(unit_buf); i++) unit_buf[i] = 0u;
    void *ret = ((mpr_get_unit_t)(mb + LIBMPR_GET_UNIT))(ai->mem_handle, (void *)unit_buf, 1u, 0);
    if (!ret) { d->dmm_map_fail++; return 0; }

    u64 phys     = *(const u64 *)(unit_buf + 0x18u);
    u32 unit_cap = *(const u32 *)(unit_buf + 0x20u);
    u64 virt     = *(const u64 *)(unit_buf + 0x98u);
    if (unit_cap == 0u || phys < SFX_DRAM_PHYS_LO || phys >= SFX_DRAM_PHYS_HI ||
        (u64)unit_cap < (u64)ai->data_offset + (u64)ai->valid_size ||
        phys + (u64)unit_cap > SFX_DRAM_PHYS_HI) {
        d->dmm_map_fail++; return 0;
    }

    u32 avail = unit_cap - ai->data_offset;
    if (avail > SFX_STAGE_MAX_BYTES) avail = SFX_STAGE_MAX_BYTES;

    u64 stream_base_ptr = *(const volatile u64 *)(mb + LIBMPR_STREAM_GOT);
    u64 stream_base = (stream_base_ptr >= 0x10000ULL) ? *(const volatile u64 *)stream_base_ptr : 0ULL;
    if (stream_base >= 0x1000000000ULL && stream_base < 0xffffffffffff0000ULL &&
        virt >= stream_base && virt < 0xffffffffffff0000ULL) {
        ma->ptr = (u8 *)(virt + (u64)ai->data_offset);
        ma->valid_len = ai->valid_size; ma->avail_cap = avail;
        d->dmm_map_ok++; return 1;
    }

    long fd = sc3(56, -100, (long)s_mem, 2 | 0x101000);
    if (fd < 0) { d->dmm_map_fail++; return 0; }
    u64 target_phys = phys + (u64)ai->data_offset;
    u64 lead = target_phys & 0xFFFULL;
    u64 map_len = (lead + (u64)avail + 0xFFFULL) & ~0xFFFULL;
    long m = sc6(222, 0, (long)map_len, 3, 1, fd, (long)(target_phys - lead));
    if ((m & 0xFFFL) != 0 || (u64)m >= 0xfffffffffffff000ULL) {
        (void)sc1(57, fd); d->dmm_map_fail++; return 0;
    }
    ma->ptr = (u8 *)((u64)m + lead); ma->valid_len = ai->valid_size; ma->avail_cap = avail;
    ma->munmap_va = (u64)m; ma->munmap_len = map_len; ma->devmem_fd = fd;
    d->dmm_map_ok++; return 1;
#else
    u8 *base = 0; u32 unit_cap = 0u;
    if (!sfx_host_dmm_resolve(ai->mem_handle, &base, &unit_cap) || !base) { d->dmm_map_fail++; return 0; }
    if (unit_cap == 0u || (u64)unit_cap < (u64)ai->data_offset + (u64)ai->valid_size) { d->dmm_map_fail++; return 0; }
    ma->ptr = base + ai->data_offset; ma->valid_len = ai->valid_size;
    ma->avail_cap = unit_cap - ai->data_offset;
    if (ma->avail_cap > SFX_STAGE_MAX_BYTES) ma->avail_cap = SFX_STAGE_MAX_BYTES;
    d->dmm_map_ok++; return 1;
#endif
}

__attribute__((noinline)) static void sfx_unmap_area(struct sfx_mapped_area *ma) {
#ifndef HOST_TEST
    if (ma->munmap_va && ma->munmap_len) (void)sc2(215, (long)ma->munmap_va, (long)ma->munmap_len);
    if (ma->devmem_fd >= 0) (void)sc1(57, ma->devmem_fd);
#else
    (void)ma;
#endif
}

/* =========================================================================
 * 3-Core Cortex-A53 Worker Pool Glue (max_workers = 2u -> Cpus_allowed=7!)
 * ========================================================================= */

void * __attribute__((used)) sfx_worker_entry(void *arg) {
    return sfx_worker_trampoline(arg);
}

#ifndef HOST_TEST
__attribute__((noinline)) static sfx_dlsym_t sfx_get_dlsym(void) {
    if (H.appfw_base < 0x10000ULL) return 0;
    const volatile u32 *fn = (const volatile u32 *)(H.appfw_base + APPFW_DLSYM);
    for (u32 k = 0u; k < 4u; k++) if (fn[k] != G_DLSYM[k]) return 0;
    if (*(const volatile u64 *)(H.appfw_base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0;
    return (sfx_dlsym_t)(H.appfw_base + APPFW_DLSYM);
}

static int sfx_resolve_pthread(struct sfx_data *d) {
    if (d->pt_resolved != 0u) return (d->pt_resolved == 1u);
    sfx_dlsym_t dl = H.e_worker ? sfx_get_dlsym() : 0;
    if (!dl) { d->pt_resolved = 2u; return 0; }

    static const char k_pt_syms[] =
        "pthread_create\0"
        "pthread_join\0"
        "pthread_attr_init\0"
        "pthread_attr_setinheritsched\0"
        "pthread_attr_setschedpolicy\0"
        "pthread_attr_setschedparam\0"
        "pthread_attr_setstacksize\0"
        "pthread_attr_destroy\0";
    u64 *fns = &d->fn_pt_create;
    const char *p = k_pt_syms;
    for (u32 i = 0u; i < 8u; i++) {
        fns[i] = (u64)dl(0, p);
        while (*p++) {}
    }
    if (!d->fn_pt_create || !d->fn_pt_join) { d->pt_resolved = 2u; return 0; }
    d->pt_resolved = 1u;
    return 1;
}

static int sfx_mt_spawn_cb(u64 *out_tid, void *arg, void *ctx) {
    struct sfx_data *d = (struct sfx_data *)ctx;
    sfx_pt_create_t p_create = (sfx_pt_create_t)d->fn_pt_create;
    if (!p_create || !H.e_worker) return -1;
    void *(*worker_fn)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 attr[16]; int rc = -1;
    if (d->fn_pt_attr_init && d->fn_pt_attr_inherit && d->fn_pt_attr_policy &&
        d->fn_pt_attr_param && d->fn_pt_attr_destroy) {
        for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
        if (((sfx_pt_attr_init_t)d->fn_pt_attr_init)(attr) == 0) {
            struct { int sched_priority; } sp; sp.sched_priority = 0;
            (void)((sfx_pt_attr_setint_t)d->fn_pt_attr_inherit)(attr, 1);
            (void)((sfx_pt_attr_setint_t)d->fn_pt_attr_policy)(attr, 0);
            (void)((sfx_pt_attr_setparam_t)d->fn_pt_attr_param)(attr, &sp);
            if (d->fn_pt_attr_stack) (void)((sfx_pt_attr_setsize_t)d->fn_pt_attr_stack)(attr, 262144ULL);
            rc = p_create(out_tid, attr, worker_fn, arg);
            (void)((sfx_pt_attr_destroy_t)d->fn_pt_attr_destroy)(attr);
        }
    }
    if (rc != 0) rc = p_create(out_tid, 0, worker_fn, arg);
    return (rc == 0) ? 0 : -1;
}

static void sfx_mt_join_cb(u64 tid, void *ctx) {
    struct sfx_data *d = (struct sfx_data *)ctx;
    sfx_pt_join_t p_join = (sfx_pt_join_t)d->fn_pt_join;
    if (p_join) (void)p_join(tid, 0);
}
static void *sfx_mt_alloc_cb(u64 bytes, u64 *out_cap, void *ctx) {
    struct sfx_data *d = (struct sfx_data *)ctx;
    void *p = sfx_anon_mmap(bytes, out_cap);
    if (p) __atomic_fetch_add(&d->mmap_active, 1u, __ATOMIC_RELAXED);
    return p;
}
static void sfx_mt_free_cb(void *va, u64 cap, void *ctx) {
    struct sfx_data *d = (struct sfx_data *)ctx;
    if (va && cap) { sfx_anon_munmap(va, cap); __atomic_fetch_sub(&d->mmap_active, 1u, __ATOMIC_RELAXED); }
}
static void sfx_mt_wait_cb(volatile u32 *addr, u32 expected, void *ctx) {
    (void)ctx; (void)sc4(98, (long)(u64)addr, 128, (long)expected, 0);
}
static void sfx_mt_wake_cb(volatile u32 *addr, void *ctx) {
    (void)ctx; (void)sc3(98, (long)(u64)addr, 129, 0x7fffffffL);
}

static void sfx_setup_mt(struct sfx_workspace *ws, struct sfx_data *d) {
    if (!sfx_resolve_pthread(d)) return;
    ws->mt.spawn       = sfx_mt_spawn_cb;
    ws->mt.join        = sfx_mt_join_cb;
    ws->mt.alloc       = sfx_mt_alloc_cb;
    ws->mt.free_fn     = sfx_mt_free_cb;
    ws->mt.wait_u32    = sfx_mt_wait_cb;
    ws->mt.wake_u32    = sfx_mt_wake_cb;
    ws->mt.ctx         = (void *)d;
    ws->mt.max_workers = 2u; /* Wave 19 F-12: 2 workers + main = 3 cores matching Cpus_allowed=7! */
}
#else
static void sfx_setup_mt(struct sfx_workspace *ws, struct sfx_data *d) {
    sfx_host_setup_mt(ws, d);
}
#endif

/* =========================================================================
 * Reusable Per-Shot Staging Pool & Live Composite Direct-RAM Snapshot!
 * ========================================================================= */

struct sfx_stage_pool {
    u8  *va;
    u64  cap;
};

struct sfx_lc_snap {
    u8  *buf;
    u64  cap;
    u32  main_len;
    u32  scn_len;
    u32  thm_len;
    u16  main_w;
    u16  main_h;
    int  ok;
};

__attribute__((noinline)) static u8 *sfx_stage_ensure(struct sfx_data *d, struct sfx_stage_pool *pool, u64 need) {
    if (pool->va && pool->cap >= need) return pool->va;
    sfx_munmap_tracked(d, pool->va, pool->cap);
    pool->va = 0; pool->cap = 0ULL;
    u64 cap = 0ULL;
    u8 *p = (u8 *)sfx_anon_mmap(need, &cap);
    if (!p) return 0;
    d->mmap_active++;
    pool->va = p; pool->cap = cap;
    return p;
}

__attribute__((noinline)) static void sfx_stage_free(struct sfx_data *d, struct sfx_stage_pool *pool) {
    sfx_munmap_tracked(d, pool->va, pool->cap);
    pool->va = 0; pool->cap = 0ULL;
}

__attribute__((noinline)) static sfx_err_t sfx_transform_area(struct sfx_data *d,
                                    struct sfx_workspace *ws,
                                    struct sfx_stage_pool *pool,
                                    struct sfx_area_info *ai,
                                    const u8 *f1_jpg, u32 f1_len,
                                    sfx_mode_t mode, u32 seed,
                                    u16 *out_w, u16 *out_h, u32 *out_new_len,
                                    const u8 **out_cached_ptr) {
    if (out_cached_ptr) *out_cached_ptr = 0;
    struct sfx_mapped_area ma;
    if (!sfx_map_area(d, ai, &ma)) return SFX_ERR_DMM_MAP;

    u64 need = (u64)ma.valid_len + (u64)ma.avail_cap + 64ULL;
    u8 *stage = sfx_stage_ensure(d, pool, need);
    if (!stage) { sfx_unmap_area(&ma); return SFX_ERR_MMAP_WS; }

    u8 *in_buf  = stage;
    u8 *out_buf = stage + ((ma.valid_len + 15u) & ~15u);
    sfx_burst_copy(in_buf, ma.ptr, ma.valid_len);

    u32 new_len = 0u;
    sfx_err_t er = sfx_process_jpeg(ws, in_buf, ma.valid_len,
                                    f1_jpg, f1_len,
                                    out_buf, ma.avail_cap, &new_len,
                                    mode, seed, out_w, out_h);
    if (er == SFX_OK && new_len > 0u && new_len <= ma.avail_cap) {
        sfx_burst_copy(ma.ptr, out_buf, new_len);
        SFX_DSB_SY();
        ai->valid_size = new_len;
        if (out_new_len) *out_new_len = new_len;
        if (out_cached_ptr) *out_cached_ptr = out_buf; /* Valid in cached RAM until next transform! */
    }
    sfx_unmap_area(&ma);
    return er;
}

__attribute__((noinline)) static sfx_err_t sfx_arm_double_exp_cnt(struct sfx_data *d, struct sfx_jpeg_dec *opt_dec,
                                        const struct sfx_jpg_info *ji, u32 arm_cnt) {
    struct sfx_mapped_area m_main, m_scn, m_thm;
    if (!sfx_map_area(d, &ji->main_jpg, &m_main)) return SFX_ERR_DMM_MAP;
    int has_scn = sfx_map_area(d, &ji->screen_nail, &m_scn);
    int has_thm = sfx_map_area(d, &ji->thum_jpg, &m_thm);

    u64 total = (u64)m_main.valid_len + (has_scn ? (u64)m_scn.valid_len : 0ULL) +
                (has_thm ? (u64)m_thm.valid_len : 0ULL);
    sfx_err_t early_er = SFX_OK;
    u64 tmp_cap = 0ULL;
    u8 *buf = 0;
    if (total == 0ULL || total > (u64)SFX_DEXP_MAX_BYTES) early_er = SFX_ERR_OUT_OVERFLOW;
    else if (!(buf = (u8 *)sfx_anon_mmap(total, &tmp_cap))) early_er = SFX_ERR_MMAP_WS;
    if (early_er != SFX_OK) {
        if (has_thm) sfx_unmap_area(&m_thm);
        if (has_scn) sfx_unmap_area(&m_scn);
        sfx_unmap_area(&m_main);
        return early_er;
    }
    d->mmap_active++;

    sfx_burst_copy(buf, m_main.ptr, m_main.valid_len);
    u32 off_scn = m_main.valid_len, len_scn = has_scn ? m_scn.valid_len : 0u;
    if (has_scn) sfx_burst_copy(buf + off_scn, m_scn.ptr, len_scn);
    u32 off_thm = off_scn + len_scn, len_thm = has_thm ? m_thm.valid_len : 0u;
    if (has_thm) sfx_burst_copy(buf + off_thm, m_thm.ptr, len_thm);

    if (has_thm) sfx_unmap_area(&m_thm);
    if (has_scn) sfx_unmap_area(&m_scn);
    sfx_unmap_area(&m_main);

    u16 w1 = 0u, h1 = 0u;
    sfx_err_t er = sfx_jpeg_probe(buf, m_main.valid_len, &w1, &h1, 0);
    if (er != SFX_OK) {
        sfx_munmap_tracked(d, buf, tmp_cap);
        return er;
    }

    sfx_install_armed_bundle_locked(d, opt_dec, buf, tmp_cap, m_main.valid_len, len_scn, len_thm, w1, h1, arm_cnt);
    return SFX_OK;
}

__attribute__((noinline)) static void sfx_process_jpg_info(struct sfx_data *d, struct sfx_workspace *ws,
                                 struct sfx_stage_pool *pool,
                                 struct sfx_jpg_info *ji, sfx_mode_t mode, u32 seed,
                                 const u8 *f1_main, u32 f1_main_len,
                                 const u8 *f1_scn,  u32 f1_scn_len,
                                 const u8 *f1_thm,  u32 f1_thm_len,
                                 int is_primary_slot, struct sfx_lc_snap *lc_snap) {
    if (!ji || ji->main_jpg.mem_handle == 0u || ji->main_jpg.valid_size == 0u) return;

    u32 orig_in = ji->main_jpg.valid_size;
    u16 mw = 0u, mh = 0u;
    u32 new_main = orig_in;
    const u8 *cached_out = 0;

    sfx_err_t er = sfx_transform_area(d, ws, pool, &ji->main_jpg,
                                      f1_main, f1_main_len,
                                      mode, seed, &mw, &mh, &new_main, &cached_out);
    if (is_primary_slot) {
        d->last_err = (u32)er; d->last_in_bytes = orig_in; d->last_out_bytes = new_main;
        if (mw && mh) d->last_wh = ((u32)mw << 16) | (u32)mh;
    }
    if (er != SFX_OK) return;

    /* Wave 46: Keep separate BIONZ XR exif_src ImageLength (0x0101) & PixelYDimension (0xA003) in sync! */
    if (mh > 0u && mh < ws->dec1.height && ji->exif_src.mem_handle != 0u && ji->exif_src.valid_size >= 22u) {
        struct sfx_mapped_area me;
        if (sfx_map_area(d, &ji->exif_src, &me)) {
            u8 *eb = sfx_stage_ensure(d, pool, (u64)me.valid_len + 64ULL);
            if (eb) {
                sfx_burst_copy(eb, me.ptr, me.valid_len);
                sfx_patch_exif_height(eb, me.valid_len, ws->dec1.height, mh);
                sfx_burst_copy(me.ptr, eb, me.valid_len);
                SFX_DSB_SY();
            }
            sfx_unmap_area(&me);
        }
    }

    /* Wave 19 F-12: For Live Composite, snapshot transformed mainJpg straight from cached RAM
     * (skips 10-18 MB redundant uncached `:uc` DMM readback!) */
    if (lc_snap && cached_out && new_main > 0u) {
        u64 scn_res = (ji->screen_nail.mem_handle && ji->screen_nail.valid_size)
                      ? ((u64)ji->screen_nail.valid_size * 2ULL + 262144ULL) : 0ULL;
        u64 thm_res = (ji->thum_jpg.mem_handle && ji->thum_jpg.valid_size)
                      ? ((u64)ji->thum_jpg.valid_size * 2ULL + 65536ULL) : 0ULL;
        u64 tot_res = (u64)new_main + scn_res + thm_res;
        if (tot_res <= (u64)SFX_DEXP_MAX_BYTES) {
            u64 snap_cap = 0ULL;
            u8 *sb = (u8 *)sfx_anon_mmap(tot_res, &snap_cap);
            if (sb) {
                d->mmap_active++;
                sfx_burst_copy(sb, cached_out, new_main);
                lc_snap->buf = sb; lc_snap->cap = snap_cap;
                lc_snap->main_len = new_main; lc_snap->scn_len = 0u; lc_snap->thm_len = 0u;
                lc_snap->main_w = mw; lc_snap->main_h = mh; lc_snap->ok = 1;
            }
        }
    }

    int is_dual = (mode == SFX_MODE_DOUBLE_EXP || mode == SFX_MODE_LIVE_COMP);
    for (int sub = 0; sub < 2; sub++) {
        struct sfx_area_info *ai = (sub == 0) ? &ji->screen_nail : &ji->thum_jpg;
        const u8 *f1_p = (sub == 0) ? f1_scn : f1_thm;
        u32 f1_l = (sub == 0) ? f1_scn_len : f1_thm_len;
        if (ai->mem_handle == 0u || ai->valid_size == 0u || (is_dual && (!f1_p || f1_l == 0u))) continue;
        u32 new_sub = 0u; const u8 *sub_ptr = 0;
        if (sfx_transform_area(d, ws, pool, ai, f1_p, f1_l, mode,
                               seed ^ ((sub == 0) ? 0x13579BDFu : 0x2468ACE0u), 0, 0, &new_sub, &sub_ptr) == SFX_OK) {
            if (sub == 0) d->scn_processed++; else d->thm_processed++;
            if (lc_snap && lc_snap->ok && sub_ptr) {
                u64 off = (u64)lc_snap->main_len + ((sub == 0) ? 0ULL : (u64)lc_snap->scn_len);
                if (off + (u64)new_sub <= lc_snap->cap) {
                    sfx_burst_copy(lc_snap->buf + off, sub_ptr, new_sub);
                    if (sub == 0) lc_snap->scn_len = new_sub; else lc_snap->thm_len = new_sub;
                } else lc_snap->ok = 0;
            }
        }
    }

    if (is_primary_slot) d->shots_processed++;
}

/* =========================================================================
 * Wave 24 Side-by-Side Clean Original Capture & Raw Syscall /DCIM/101CLEAN/ Writer
 * (Keeps Sony mpr::RecordStill @ 0x0eb260 called STRICTLY ONCE!)
 * ========================================================================= */

struct sfx_clean_snap {
    u8  *buf;
    u64  cap;
    u32  len;
};

__attribute__((noinline)) static void sfx_capture_clean_snap(
    struct sfx_data *d, const struct sfx_jpg_info *ji, struct sfx_clean_snap *cs)
{
    cs->buf = 0; cs->cap = 0ULL; cs->len = 0u;
    struct sfx_mapped_area mm, me;
    if (!sfx_map_area(d, &ji->main_jpg, &mm)) return;
    int has_soi = (mm.valid_len >= 2u && mm.ptr[0] == 0xFFu && mm.ptr[1] == 0xD8u);
    int has_exif = (!has_soi && ji->exif_src.mem_handle != 0u && ji->exif_src.valid_size >= 4u)
                   ? sfx_map_area(d, &ji->exif_src, &me) : 0;

    u32 exif_skip = 0u;
    if (has_exif && me.valid_len >= 2u && me.ptr[0] == 0xFFu && me.ptr[1] == 0xD8u) exif_skip = 2u;
    u32 exif_copy = has_exif ? (me.valid_len - exif_skip) : 0u;
    u64 tot = (has_soi ? 0ULL : 2ULL) + (u64)exif_copy + (u64)mm.valid_len;
    if (tot > 0ULL && tot <= (u64)SFX_STAGE_MAX_BYTES) {
        u64 cap = 0ULL;
        u8 *b = (u8 *)sfx_anon_mmap(tot, &cap);
        if (b) {
            d->mmap_active++;
            u32 pos = 0u;
            if (!has_soi) { b[pos++] = 0xFFu; b[pos++] = 0xD8u; }
            if (exif_copy > 0u) { sfx_burst_copy(b + pos, me.ptr + exif_skip, exif_copy); pos += exif_copy; }
            sfx_burst_copy(b + pos, mm.ptr, mm.valid_len); pos += mm.valid_len;
            cs->buf = b; cs->cap = cap; cs->len = pos;
        }
    }
    if (has_exif) sfx_unmap_area(&me);
    sfx_unmap_area(&mm);
}

/* Wave 40 (#339): Strict 0-NAND removable-SD-only probe via Ver. 2.01 libInfraFsys.so.
 * MBR SDHC/SDXC mounts at /dev/mmcaa (dev_idx 14), NOT superfloppy /dev/mmca (dev_idx 11). */
static __attribute__((unused)) char sfx_probe_sd_drive(
    sfx_fsys_get_drv_t fn_gdl, sfx_fsys_get_mnt_t fn_gmd)
{
    if (!fn_gdl) return 0;
    u32 mnt_mask = fn_gmd ? fn_gmd() : 0x03FFFFFFu;
    if (mnt_mask == 0u) return 0;
    static const char k_devs[] =
        "/nondev/rm2\0/nondev/rm1\0/nondev/rm3\0"
        "/dev/mmcaa\0/dev/mmca\0/dev/mmcba\0/dev/mmcb\0"
        "/dev/mmcca\0/dev/mmcc\0/dev/mssdadp0\0/dev/mssdadp1\0";
    for (const char *p = k_devs; *p; ) {
        int r = fn_gdl(p);
        if (r >= 'a' && r <= 'z') r -= ('a' - 'A');
        if (r >= 'A' && r <= 'Z' && ((mnt_mask >> (u32)(r - 'A')) & 1u) != 0u) return (char)r;
        while (*p++) {}
    }
    return 0;
}

#ifndef HOST_TEST
/* Wave 45: Canonical 3-Tier Zero-NAND Removable-SD-Only Writer via fsys_sd_common.h */
__attribute__((noinline)) static int sfx_write_clean_file_raw(struct sfx_data *d, u32 seq, const u8 *buf, u32 len) {
    int rdy = (H.appfw_base >= 0x10000ULL &&
               *(const volatile u64 *)(H.appfw_base + APPFW_DLSYM_GOT) >= 0x10000ULL) ? 1 : 0;
    if (d->fsys_resolved == 0u) {
        sfx_dlsym_t dl = sfx_get_dlsym();
        static const char k_fsys_syms[] =
            "Fsys_GetDriveLetter\0" "Fsys_GetMountDrives\0" "Fsys_Mkdir\0"
            "Fsys_Open\0" "Fsys_Write\0" "Fsys_Flush\0" "Fsys_Close\0" "Fsys_FindFirst\0";
        /* Verified Ver. 2.01 appFw.so PLT deltas from 0x0165d000 (GOT = 0x05bc1008 + delta/2) */
        static const u16 k_pd[8] = { 0x0660u, 0u, 0x1080u, 0x13f0u, 0x0b20u, 0u, 0x2a20u, 0x0610u };
        u64 *fns = &d->fn_fsys_get_drv;
        const char *p = k_fsys_syms;
        for (u32 i = 0u; i < 8u; i++) {
            u64 fp = dl ? (u64)dl(0, p) : 0ULL;
            u64 dlt = (u64)k_pd[i];
            if (!fp && dlt != 0ULL) {
                fp = (u64)fsys_cmn_plt_fallback(
                    H.appfw_base, rdy, 0x0165d000ULL + dlt, 0x05bc1008ULL + (dlt >> 1u));
            }
            fns[i] = fp;
            while (*p++) {}
        }
        if (!d->fn_fsys_open || !d->fn_fsys_write || !d->fn_fsys_close || !d->fn_fsys_get_drv) {
            d->fsys_resolved = 2u; return 0;
        }
        d->fsys_resolved = 1u;
    }
    if (d->fsys_resolved != 1u || !d->fn_fsys_get_drv) return 0;
    const volatile u8 *slots = rdy
        ? (const volatile u8 *)(H.appfw_base + FSYS_V201_MEDIA_SLOTS_OFF)
        : (const volatile u8 *)0;
    char drv = fsys_resolve_sd_drive_v45_ff(
        (fsys_cmn_getdrv_fn_t)d->fn_fsys_get_drv,
        (fsys_cmn_getmnt_fn_t)d->fn_fsys_get_mnt,
        slots,
        (fsys_cmn_findfirst_fn_t)d->fn_fsys_find_first);
    if (!drv) return 0;
    char path[36];
    static const char tmpl[] = "X:/DCIM/101CLEAN/CLN00000.JPG";
    for (u32 i = 0u; i < sizeof(tmpl); i++) path[i] = tmpl[i];
    path[0] = drv;
    if (d->fn_fsys_mkdir) {
        path[7] = '\0';  (void)((sfx_fsys_mkdir_t)d->fn_fsys_mkdir)(path); path[7] = '/';
        path[16] = '\0'; (void)((sfx_fsys_mkdir_t)d->fn_fsys_mkdir)(path); path[16] = '/';
    }
    u32 n = seq % 10000u;
    path[21] = (char)('0' + (n / 1000u) % 10u); path[22] = (char)('0' + (n / 100u) % 10u);
    path[23] = (char)('0' + (n / 10u) % 10u);  path[24] = (char)('0' + (n % 10u));
    void *hdl = 0;
    if (((sfx_fsys_open_t)d->fn_fsys_open)(path, &hdl, 0x0Eu) != 0 || !hdl) return 0;
    u32 done = 0u; int ok = 1;
    while (done < len) {
        u32 chunk = len - done; if (chunk > 0x100000u) chunk = 0x100000u;
        int w = ((sfx_fsys_write_t)d->fn_fsys_write)(hdl, buf + done, (int)chunk);
        if (w <= 0) { ok = 0; break; }
        done += (u32)w;
    }
    if (ok && d->fn_fsys_flush) (void)((sfx_fsys_hdl_t)d->fn_fsys_flush)(hdl);
    (void)((sfx_fsys_hdl_t)d->fn_fsys_close)(hdl);
    return ok;
}
#else
static int sfx_write_clean_file_raw(struct sfx_data *d, u32 seq, const u8 *buf, u32 len) {
    (void)d;
    return sfx_host_write_clean_file(seq, buf, len);
}
#endif

/* =========================================================================
 * Hook Entrypoint: Intercepts `0x34d40f0: bl #0x357c9f0` (`mpr::RecordStill`)
 * ========================================================================= */

__attribute__((noinline)) static void sfx_finish_unlock_toast(
    struct sfx_data *d, u64 t0, sfx_mode_t mode, int want_arm_toast)
{
    u64 t1 = sfx_now_ms();
    d->ms_elapsed = (u32)((t1 >= t0) ? (t1 - t0) : 0ULL);
    sfx_unlock_and_drain(d);
    if (want_arm_toast && __atomic_load_n(&d->double_exp_armed, __ATOMIC_ACQUIRE) != 0u) {
        sfx_emit_toast(d, UX_ACCENT_TEAL,
                       (mode == SFX_MODE_DOUBLE_EXP) ? "DBL EXP * FRAME 1 ARMED"
                                                     : "LIVE COMP * FRAME 1 ARMED");
    }
}

/* Lock-free Wave 52D Step Crop Gallery peer probe (calls step_crop_gallery_op in-place inside mpr::RecordStill!) */
__attribute__((noinline)) static sfx_scrp_cb_t sfx_probe_step_crop(void) {
#ifndef HOST_TEST
    u64 dp = sfx_peer_dp(PEER_SCRP_LEAF_VA, PEER_SCRP_MAGIC);
    if (!dp) return 0;
    u32 m = __atomic_load_n((const volatile u32 *)(dp + 0x24ULL), __ATOMIC_ACQUIRE);
    if ((m != 1u && m != 2u) ||
        __atomic_load_n((const volatile u32 *)(dp + 0x50ULL), __ATOMIC_ACQUIRE) != PEER_SCRP_GLRY_MAGIC) return 0;
    u64 fp = __atomic_load_n((const volatile u64 *)(dp + 0x58ULL), __ATOMIC_ACQUIRE);
    return (fp >= 0x10000ULL) ? (sfx_scrp_cb_t)fp : 0;
#else
    return 0;
#endif
}

__attribute__((noinline)) static void sfx_sync_j1_sizes(struct sfx_jpg_info *j0, struct sfx_jpg_info *j1) {
    j1->main_jpg.valid_size = j0->main_jpg.valid_size;
    if (j1->screen_nail.mem_handle == j0->screen_nail.mem_handle) j1->screen_nail.valid_size = j0->screen_nail.valid_size;
    if (j1->thum_jpg.mem_handle == j0->thum_jpg.mem_handle) j1->thum_jpg.valid_size = j0->thum_jpg.valid_size;
}

__attribute__((noinline)) static void sfx_step_crop_jpg_info(
    struct sfx_data *d, struct sfx_stage_pool *pool, struct sfx_jpg_info *ji,
    sfx_scrp_cb_t cb, int is_primary)
{
    struct sfx_area_info *ais[4] = { &ji->main_jpg, &ji->screen_nail, &ji->thum_jpg, &ji->exif_src };
    u32 main_wh = 0u, main_len = 0u;
    for (u32 k = 0u; k < 4u; k++) {
        struct sfx_area_info *ai = ais[k];
        if ((k == 3u && main_wh == 0u) || ai->mem_handle == 0u || ai->valid_size == 0u) continue;
        struct sfx_mapped_area ma;
        if (!sfx_map_area(d, ai, &ma)) continue;
        u64 need = (k < 3u) ? ((u64)ma.valid_len + (u64)ma.avail_cap + 64ULL) : ((u64)ma.valid_len + 64ULL);
        u8 *st = sfx_stage_ensure(d, pool, need);
        if (st) {
            sfx_burst_copy(st, ma.ptr, ma.valid_len);
            if (k < 3u) {
                u8 *ob = st + ((ma.valid_len + 15u) & ~15u);
                u32 nl = 0u, wh = 0u;
                if (cb(0u, st, ma.valid_len, ob, ma.avail_cap, &nl, &wh) == 0u && nl > 0u && nl <= ma.avail_cap) {
                    sfx_burst_copy(ma.ptr, ob, nl);
                    SFX_DSB_SY();
                    ai->valid_size = nl;
                    if (k == 0u) { main_wh = wh; main_len = nl; }
                }
            } else {
                (void)cb(1u, 0, main_wh, st, ma.valid_len, 0, 0);
                sfx_burst_copy(ma.ptr, st, ma.valid_len);
                SFX_DSB_SY();
            }
        }
        sfx_unmap_area(&ma);
    }
    if (is_primary && main_wh != 0u) (void)cb(2u, 0, main_wh, 0, main_len, 0, 0);
}

__attribute__((noinline)) static u32 call_stock_record_still(void *in_param, void *out_param) {
#ifndef HOST_TEST
    return ((mpr_record_still_t)(H.appfw_base + APPFW_MPR_RECORD_STILL))(in_param, out_param);
#else
    return sfx_host_stock_record_still(in_param, out_param);
#endif
}

u32 __attribute__((used)) sfx_hook_record_still(void *in_param, void *out_param) {
    struct sfx_data *d = DATA();
    if (!d || !in_param) return call_stock_record_still(in_param, out_param);

    u32 raw_mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (raw_mode >= SFX_MODE_COUNT) raw_mode = 0u;

    /* Detect active film stock & per-stock grain level (0..9) */
    u32 is_800t = 0u;
    u32 stock = sfx_detect_active_stock(&is_800t);
    u8  stock_grain = d->stock_grain_lvl[stock];
    if (stock_grain > 9u) stock_grain = 0u;
    d->active_stock_idx = stock;
    d->eff_grain_lvl    = stock_grain;

    u8 mist_mode    = (d->mist_mode < (u8)SFX_MIST_COUNT) ? d->mist_mode : 0u;
    u8 color_chrome = (d->color_chrome < (u8)SFX_CHROME_COUNT) ? d->color_chrome : 0u;
    u8 dsq_state    = (u8)sfx_detect_active_dsq();
    sfx_scrp_cb_t scrp_cb = sfx_probe_step_crop();
    int sfx_active = (raw_mode != 0u || stock_grain != 0u || mist_mode != 0u || color_chrome != 0u || dsq_state != 0u);

    struct sfx_record_still_in *in = (struct sfx_record_still_in *)in_param;
    struct sfx_jpg_info *j0 = in->jpg0, *j1 = in->jpg1;
    struct sfx_jpg_info *primary = (j0 && j0->main_jpg.mem_handle != 0u) ? j0 :
                                   (j1 && j1->main_jpg.mem_handle != 0u) ? j1 : 0;
    if ((!sfx_active && !scrp_cb) || !primary ||
        read_sysmode_direct() != 2u || read_rec_status_direct() != 0u) {
        __atomic_fetch_add(&d->pass_thru_cnt, 1u, __ATOMIC_RELAXED);
        return call_stock_record_still(in_param, out_param);
    }

    if (!sfx_lock_wait_ms(&d->hook_lock, SFX_HOOK_LOCK_MAX_MS, SFX_HOOK_LOCK_STEP_MS)) {
        __atomic_fetch_add(&d->busy_skips, 1u, __ATOMIC_RELAXED);
        return call_stock_record_still(in_param, out_param);
    }

    u64 t0 = sfx_now_ms();
    sfx_mode_t mode = (sfx_mode_t)raw_mode;
    u32 seq = __atomic_fetch_add(&d->shot_seq, 1u, __ATOMIC_RELAXED) + 1u;
    u32 seed = seq * 0x9E3779B9u ^ (u32)(t0 & 0xFFFFFFFFULL) ^ 0x53544658u;

    int is_dual_mode = (mode == SFX_MODE_DOUBLE_EXP || mode == SFX_MODE_LIVE_COMP);
    u32 prev_armed = __atomic_load_n(&d->double_exp_armed, __ATOMIC_ACQUIRE);
    int arming_f1 = (is_dual_mode && (prev_armed == 0u || d->dexp_va == 0ULL));
    if (arming_f1 && dsq_state == 0u) {
        sfx_err_t er = sfx_arm_double_exp_cnt(d, 0, primary, 1u);
        d->last_err = (u32)er;
        sfx_finish_unlock_toast(d, t0, mode, er == SFX_OK);
        return call_stock_record_still(in_param, out_param);
    }

    /* Optional Side-by-Side Clean Original snapshot BEFORE in-place transform! */
    struct sfx_clean_snap clean_snap = { 0, 0ULL, 0u };
    if (d->dual_save_clean != 0u) {
        sfx_capture_clean_snap(d, primary, &clean_snap);
    }

    struct sfx_stage_pool stage_pool = { 0, 0ULL };
    int has_j1 = (j1 && j0 && j1 != j0 && primary == j0 && j1->main_jpg.mem_handle != 0u);
    int j1_alias = (has_j1 && j1->main_jpg.mem_handle == j0->main_jpg.mem_handle);

    if (sfx_active) {
        /* Wave 46: For Anamorphic Double Exposure Shot 1, arm full-res Frame 1 BEFORE de-squeezing SD copy! */
        if (arming_f1 && mode == SFX_MODE_DOUBLE_EXP) {
            (void)sfx_arm_double_exp_cnt(d, 0, primary, 1u);
        }

        u64 ws_cap = 0ULL;
        struct sfx_workspace *ws = (struct sfx_workspace *)sfx_anon_mmap(sizeof(*ws), &ws_cap);
        if (!ws) {
            sfx_munmap_tracked(d, clean_snap.buf, clean_snap.cap);
            d->last_err = (u32)SFX_ERR_MMAP_WS;
            sfx_unlock_and_drain(d);
            return call_stock_record_still(in_param, out_param);
        }
        d->mmap_active++;
        sfx_setup_mt(ws, d);

        sfx_mode_t eff_mode = arming_f1 ? SFX_MODE_OFF : mode;
        int explicit_grain_mode = (eff_mode == SFX_MODE_GRAIN_FINE || eff_mode == SFX_MODE_GRAIN_CLASSIC || eff_mode == SFX_MODE_GRAIN_800T);
        ws->grain_level    = explicit_grain_mode ? 0u : stock_grain;
        ws->grain_halation = (!explicit_grain_mode && stock_grain > 0u && is_800t) ? 1u : 0u;
        ws->mist_mode      = mist_mode;
        ws->color_chrome   = color_chrome;
        ws->dsq_state      = dsq_state;

        struct sfx_lc_snap lc_snap = { 0, 0ULL, 0u, 0u, 0u, 0u, 0u, 0 };
        struct sfx_lc_snap *snap_arg = (mode == SFX_MODE_LIVE_COMP) ? &lc_snap : 0;

        const u8 *f1_main = 0, *f1_scn = 0, *f1_thm = 0;
        u32 f1_main_len = 0u, f1_scn_len = 0u, f1_thm_len = 0u;
        if (is_dual_mode && !arming_f1 && d->dexp_va != 0ULL) {
            f1_main = (const u8 *)d->dexp_va; f1_main_len = d->dexp_main_len;
            f1_scn  = f1_main + f1_main_len;  f1_scn_len  = d->dexp_scn_len;
            f1_thm  = f1_scn + f1_scn_len;    f1_thm_len  = d->dexp_thm_len;
        }

        sfx_process_jpg_info(d, ws, &stage_pool, primary, eff_mode, seed,
                             f1_main, f1_main_len, f1_scn, f1_scn_len, f1_thm, f1_thm_len, 1, snap_arg);
        if (j1_alias) sfx_sync_j1_sizes(j0, j1);
        else if (has_j1) sfx_process_jpg_info(d, ws, &stage_pool, j1, eff_mode, seed,
                                              f1_main, f1_main_len, f1_scn, f1_scn_len, f1_thm, f1_thm_len, 0, 0);

        if (mode == SFX_MODE_DOUBLE_EXP && !arming_f1) {
            u32 err_seen = d->last_err;
            sfx_disarm_double_exp_locked(d);
            if (err_seen == (u32)SFX_ERR_DEXP_MISMATCH) {
                if (sfx_arm_double_exp_cnt(d, &ws->dec1, primary, 1u) == SFX_OK) d->last_err = (u32)SFX_ERR_DEXP_MISMATCH;
            }
        } else if (mode == SFX_MODE_LIVE_COMP) {
            u32 err_seen = d->last_err;
            if (err_seen == (u32)SFX_OK) {
                u32 next_cnt = arming_f1 ? 1u : ((prev_armed < 999u) ? (prev_armed + 1u) : 999u);
                if (lc_snap.ok && lc_snap.buf) {
                    sfx_install_armed_bundle_locked(d, &ws->dec1, lc_snap.buf, lc_snap.cap,
                                                    lc_snap.main_len, lc_snap.scn_len, lc_snap.thm_len,
                                                    lc_snap.main_w, lc_snap.main_h, next_cnt);
                    lc_snap.buf = 0; lc_snap.cap = 0ULL;
                } else {
                    (void)sfx_arm_double_exp_cnt(d, &ws->dec1, primary, next_cnt);
                }
            } else if (err_seen == (u32)SFX_ERR_DEXP_MISMATCH) {
                if (sfx_arm_double_exp_cnt(d, &ws->dec1, primary, 1u) == SFX_OK) d->last_err = (u32)SFX_ERR_DEXP_MISMATCH;
            }
        }
        sfx_munmap_tracked(d, lc_snap.buf, lc_snap.cap);
        sfx_munmap_tracked(d, ws, ws_cap);
    }

    if (scrp_cb && !arming_f1) {
        sfx_step_crop_jpg_info(d, &stage_pool, primary, scrp_cb, 1);
        if (j1_alias) sfx_sync_j1_sizes(j0, j1);
        else if (has_j1) sfx_step_crop_jpg_info(d, &stage_pool, j1, scrp_cb, 0);
    }
    sfx_stage_free(d, &stage_pool);
    sfx_finish_unlock_toast(d, t0, mode, arming_f1);
    /* Call Sony stock mpr::RecordStill STRICTLY ONCE! */
    u32 rc = call_stock_record_still(in_param, out_param);

    /* Write side-by-side clean original to /DCIM/101CLEAN/CLN0xxxx.JPG AFTER primary DCF write! */
    if (clean_snap.buf && clean_snap.len > 0u) {
        u32 cseq = __atomic_fetch_add(&d->clean_seq, 1u, __ATOMIC_RELAXED) + 1u;
        if (sfx_write_clean_file_raw(d, cseq, clean_snap.buf, clean_snap.len)) {
            __atomic_fetch_add(&d->clean_saved_cnt, 1u, __ATOMIC_RELAXED);
        } else {
            __atomic_fetch_add(&d->clean_err_cnt, 1u, __ATOMIC_RELAXED);
        }
    }
    sfx_munmap_tracked(d, clean_snap.buf, clean_snap.cap);
    return rc;
}
