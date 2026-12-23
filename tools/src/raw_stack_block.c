/*
 * raw_stack_block.c — Wave 29 Level 37 Freestanding PIC Block (`raw_stack_c2_v1` v2)
 *                     In-Camera 14-Bit RAW Lab:
 *                       Row 0..4: Multi-Frame Composite RAW NR (4f/8f/16f/Handheld 8f -> .DNG 1.4)
 *                       Row 5   : Unlicensed 14-Bit Linear Bayer CinemaDNG 1.4 Sequence Recorder
 *                                 (/DCIM/104CDNG/C0001/C0001_000001.DNG.. + C0001_CDNG.JSON)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Non-Overlapping Ver. 2.01 Resource Allocation:
 *   - Donor Leaf : 0x05AC0618 (didx=0x043e >= 0x200, grp=1073 < 1425, sid=0x07fd, en9=0->1, stock nrows=6!)
 *   - Native Rows: ALL 6 exclusive iconless rows 3313..3318 @ 0x05A84E70 (0 shared rows_ptr, 0 collisions!)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave!
 *   - Menu Guard : Defers PID 0x4038 burst until Menu exits (rs_is_shooting_screen), auto-cancels if Menu opens!
 *   - OffBitmap  : Peer HUD render hook at hdr.e_hook (+0x34), magic 0x4E574152 ('RAWN')
 *   - Toast Bus  : UXMB v1 (UX_SRC_RAWNR = 25u, Cinema Lab Group 2 Tools Item #14)
 *   - Safety     : 100% RAM-Only, 0 NAND, 0 NVRAM, 0 paid licenses, 0 float arith, 0 libc heap
 *                  (bounded < 4 MB anon mmap unmapped -> mmap_live==0!), 0 ADRP, 0 LSE, <= 65,520 B
 */
#include "raw_stack_core.h"

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);

/* Verified Ver. 2.01 Cetus IPC structs (0 NVRAM!) */
struct rs_ipc_40ce_in { u32 seq_hdr, shutter_type, silent_mode, silent_sub; };
struct rs_ipc_4038_in { u32 seq_hdr, trig_type, arg8; };
struct rs_ipc_4039_in { u32 seq_hdr, trig_type, arg8; };

typedef void (*rs_ipc_40ce_fn_t)(const struct rs_ipc_40ce_in *in, u32 *out_err);
typedef void (*rs_ipc_4038_fn_t)(const struct rs_ipc_4038_in *in, u32 *out_err);
typedef void (*rs_ipc_4039_fn_t)(const struct rs_ipc_4039_in *in, u32 *out_err);

struct rs_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#include "raw_stack_pool.h"
#include "ux_toast_bus.h"

/* Include pure-integer ARM64 NEON RAW stacker, CinemaDNG 1.4 writer, ARW parser & Menu guard directly */
#include "raw_stack_neon.c"

#define RAWNR_MAGIC           0x4E574152u /* 'RAWN' */
#define RAWNR_VERSION         1u          /* ABI-compatible header v1 with 6 rows */

#define RS_WORKER_STOPPED     0u
#define RS_WORKER_STARTING    1u
#define RS_WORKER_RUNNING     2u
#define RS_TICK_MS            50u

struct rs_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08 */
    u64 data;           /* +0x10 */
    u32 e_avail;        /* +0x18: 0x40 */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: rawnr_worker_main */
    u32 e_hook;         /* +0x34: rawnr_render_offbitmap */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct rs_hdr) == 0x40u, "rs_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct rs_hdr, e_avail)  == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct rs_hdr, e_worker) == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct rs_hdr, e_hook)   == 0x34u, "hdr.e_hook");

/* 32 KB anonymous RW volatile state region (H.data) */
struct rs_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;            /* +0x18 (dw[6]) */
    u32 shutdown;       /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;   /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 inited;         /* +0x24 (dw[9]) */
    u32 active_mode;    /* +0x28 (dw[10]): RS_MODE_* */
    u32 pending_mode;   /* +0x2c (dw[11]): requested job mode */
    u32 cancel_req;     /* +0x30 (dw[12]): abort & restore flag */
    u32 stacks_done;    /* +0x34 (dw[13]) */
    u32 stacks_abort;   /* +0x38 (dw[14]) */
    u32 menu_aborts;    /* +0x3c (dw[15]) */
    u32 comp_skipped;   /* +0x40 (dw[16]): compressed ARWs cleanly skipped */
    u32 align_runs;     /* +0x44 (dw[17]) */
    u32 hud_renders;    /* +0x48 (dw[18]) */
    u32 mmap_live;      /* +0x4c (dw[19]): active anonymous mmap scratch count (0 when idle!) */

    /* 0x50..0x6f: Extended telemetry including CinemaDNG 1.4 Sequence counters (dw[20..27]) */
    u32 out_seq;        /* +0x50 (dw[20]): Monotonic RAWNxxxx.DNG counter */
    u32 cdng_clip_seq;  /* +0x54 (dw[21]): Monotonic 104CDNG/Cxxxx clip counter */
    u32 cdng_clips_done;/* +0x58 (dw[22]): Completed CinemaDNG 1.4 sequences */
    u32 cdng_frames_ok; /* +0x5c (dw[23]): Total lossless 14-bit CinemaDNG frames written */
    u32 worker_spawns;
    u32 worker_exits;
    u32 last_out_bytes;
    u32 ipc_40ce_calls;
    u32 ipc_4038_calls;
    u32 ipc_4039_calls;

    struct rs_saved_hw      saved;
    struct rs_capture_guard guard;
    struct rs_hud_snap      hud;

    u64 libobj_base;
    u64 rec[2u * RS_NLABELS];

    /* Read-only DCIM scan buffer, path scratch & parsed ARW table (kept off pthread stack!) */
    u8                 dirent_buf[4096u];
    char               last_out_path[128u];
    char               scan_paths[RS_CDNG_MAX_FRAMES][128u];
    struct rs_arw_info arw_infos[RS_MAX_FRAMES];
    struct rs_shift    shifts[RS_MAX_FRAMES];
    u8                 dng_hdr[RS_DNG_HDR_MAX_BYTES];
    char               cdng_json[RS_CDNG_SIDECAR_CAP];
};

_Static_assert(__builtin_offsetof(struct rs_data, shutdown)       == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct rs_data, worker_state)   == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct rs_data, cancel_req)     == 0x30u, "dw[12] cancel_req");
_Static_assert(__builtin_offsetof(struct rs_data, mmap_live)      == 0x4cu, "dw[19] mmap_live");
_Static_assert(__builtin_offsetof(struct rs_data, cdng_clips_done)== 0x58u, "dw[22] cdng_clips_done");
_Static_assert(__builtin_offsetof(struct rs_data, cdng_frames_ok) == 0x5cu, "dw[23] cdng_frames_ok");
_Static_assert(sizeof(struct rs_data) <= 32768u, "rs_data must fit in 32 KB mapping");

__attribute__((section(".text.0hdr"), used))
static const volatile struct rs_hdr H = {
    RAWNR_MAGIC, RAWNR_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, RS_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct rs_data *)H.data)

/* Raw AArch64 Linux syscalls (0 libc dependency) */
static inline i64 rs_sc(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
    register i64 x8 __asm__("x8") = nr;
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    register i64 x4 __asm__("x4") = a4;
    register i64 x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return x0;
}

static void rs_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)rs_sc(101 /* SYS_nanosleep */, (i64)&ts, 0, 0, 0, 0, 0);
}

static void *rs_anon_mmap(volatile struct rs_data *d, u64 bytes) {
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    i64 p = rs_sc(222 /* SYS_mmap */, 0, (i64)sz, 3 /* PROT_RW */, 0x22 /* PRIV|ANON */, -1, 0);
    if (p < 0 || (u64)p < 0x10000ULL) return (void *)0;
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (void *)p;
}

static void rs_anon_munmap(volatile struct rs_data *d, void *p, u64 bytes) {
    if (!p) return;
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    (void)rs_sc(215 /* SYS_munmap */, (i64)p, (i64)sz, 0, 0, 0, 0);
    if (d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
}

static int rs_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) if (p[i] != exp[i]) return 0;
    return 1;
}

static int rs_cetus_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    return (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) >= 0x10000ULL) ? 1 : 0;
}

/* Lock-free Ver. 2.01 ScreenManager active screen ID reader (Menu-Safe Guard!) */
static u32 rs_read_active_screen_id(void) {
    if (H.base < 0x10000ULL) return 0x4B7u;
    if (!rs_prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !rs_prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4B7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4B7u;
    return rs_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2E8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

/* =========================================================================
 * Live Ver. 2.01 RAM Getters & Silent E-Shutter Cetus IPC (0 NVRAM!)
 * ========================================================================= */
static i32 rs_read_temp_c(void) {
    if (!rs_prologue_ok(H.base, APPFW_GETTER_TEMP, G_TEMP, 5u)) return 30;
    i32 t = *(const volatile i32 *)(H.base + APPFW_TEMP_OFF);
    return (t >= -20 && t <= 120) ? t : 30;
}

static u32 rs_read_u32_getter(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (!rs_prologue_ok(H.base, fn_off, sig, 5u)) return defv;
    return *(const volatile u32 *)(H.base + ram_off);
}

static int rs_ipc_shutter_type(volatile struct rs_data *d, u32 stype) {
    if (!rs_cetus_ready() || !rs_prologue_ok(H.base, APPFW_PID_40CE, G_PID_40CE, 3u)) return 0;
    struct rs_ipc_40ce_in in = { 0u, (stype <= 2u) ? stype : 0u, 0u, 0u };
    u32 err = 1u;
    APPFW_FN(rs_ipc_40ce_fn_t, APPFW_PID_40CE)(&in, &err);
    d->ipc_40ce_calls++;
    return (err == 0u);
}

static int rs_ipc_capture_once(volatile struct rs_data *d) {
    if (!rs_cetus_ready() ||
        !rs_prologue_ok(H.base, APPFW_PID_4038, G_PID_4038, 3u) ||
        !rs_prologue_ok(H.base, APPFW_PID_4039, G_PID_4039, 3u)) return 0;
    struct rs_ipc_4038_in i38 = { 0u, 0u, 0u };
    struct rs_ipc_4039_in i39 = { 0u, 0u, 0u };
    u32 e1 = 1u, e2 = 1u;
    APPFW_FN(rs_ipc_4038_fn_t, APPFW_PID_4038)(&i38, &e1);
    d->ipc_4038_calls++;
    rs_sleep_ms(60u);
    APPFW_FN(rs_ipc_4039_fn_t, APPFW_PID_4039)(&i39, &e2);
    d->ipc_4039_calls++;
    for (u32 w = 0u; w < 40u; w++) {
        if (d->cancel_req || d->shutdown) break;
        u32 st = rs_read_u32_getter(APPFW_GETTER_STILL_STAT, G_STILL_STAT, APPFW_STILL_STAT_OFF, 0u);
        if (st == 0u && w >= 3u) break;
        rs_sleep_ms(50u);
    }
    return (e1 == 0u && e2 == 0u);
}

static void rs_save_stock_hw(volatile struct rs_data *d) {
    if (d->saved.valid) return;
    d->saved.orig_shutter_type = rs_read_u32_getter(APPFW_GETTER_SHUT_TYPE, G_SHUT_TYPE, APPFW_SHUT_TYPE_OFF, 0u);
    d->saved.valid = 1u;
}

static void rs_restore_stock_hw(volatile struct rs_data *d) {
    if (!d->saved.valid) return;
    (void)rs_ipc_shutter_type(d, d->saved.orig_shutter_type);
    d->saved.valid = 0u;
}

static void rs_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_RAWNR, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    }
}

/* =========================================================================
 * Read-Only SD DCIM .ARW Scanner & Isolated /103RAWN/ + /104CDNG/ Writers
 * ========================================================================= */
struct rs_linux_dirent64 {
    u64 d_ino;
    i64 d_off;
    u16 d_reclen;
    u8  d_type;
    char d_name[1];
};

static u32 rs_strlen(const char *s) {
    u32 n = 0u;
    while (s[n]) n++;
    return n;
}

static int rs_str_cmp(const char *a, const char *b) {
    while (*a && (*a == *b)) { a++; b++; }
    return (int)(u8)*a - (int)(u8)*b;
}

static int rs_is_arw_name(const char *nm) {
    u32 n = rs_strlen(nm);
    if (n < 5u) return 0;
    char a = nm[n - 4u], b = nm[n - 3u], c = nm[n - 2u], d = nm[n - 1u];
    return (a == '.') && ((b == 'A' || b == 'a') && (c == 'R' || c == 'r') && (d == 'W' || d == 'w'));
}

static void rs_join_path(char *dst, u32 cap, const char *a, const char *b) {
    u32 p = 0u;
    for (u32 i = 0u; a[i] && p + 2u < cap; i++) dst[p++] = a[i];
    if (p > 0u && dst[p - 1u] != '/' && p + 2u < cap) dst[p++] = '/';
    for (u32 i = 0u; b[i] && p + 1u < cap; i++) dst[p++] = b[i];
    dst[p] = '\0';
}

static void rs_fmt_digits(char *dst, u32 val, u32 width) {
    for (u32 k = width; k > 0u; k--) {
        dst[k - 1u] = (char)('0' + (val % 10u));
        val /= 10u;
    }
}

/* Probe SD DCIM mount root: /mnt/sd0/DCIM -> /mnt/sd1/DCIM -> /mnt/sd/DCIM */
static const char *rs_find_dcim_root(void) {
    static const char r0[] = "/mnt/sd0/DCIM";
    static const char r1[] = "/mnt/sd1/DCIM";
    static const char r2[] = "/mnt/sd/DCIM";
    const char *cands[3] = { r0, r1, r2 };
    for (u32 i = 0u; i < 3u; i++) {
        i64 fd = rs_sc(56 /* openat */, -100, (i64)cands[i], 0x10000 /* O_RDONLY|O_DIRECTORY */, 0, 0, 0);
        if (fd >= 0) {
            (void)rs_sc(57 /* close */, fd, 0, 0, 0, 0, 0);
            return cands[i];
        }
    }
    return (const char *)0;
}

/* Scan newest max_n .ARW files from <dcim>/<folder>/ (excluding 103RAWN/104CDNG/102MOTN/101CLEAN), read-only! */
static u32 rs_scan_latest_dcim_arws(volatile struct rs_data *d, const char *dcim_root, u32 max_n) {
    if (!dcim_root || max_n == 0u) return 0u;
    if (max_n > RS_CDNG_MAX_FRAMES) max_n = RS_CDNG_MAX_FRAMES;

    i64 dfd = rs_sc(56, -100, (i64)dcim_root, 0x10000, 0, 0, 0);
    if (dfd < 0) return 0u;
    char best_sub[32];
    best_sub[0] = '\0';
    for (;;) {
        i64 nr = rs_sc(61 /* getdents64 */, dfd, (i64)d->dirent_buf, 4096, 0, 0, 0);
        if (nr <= 0) break;
        i64 pos = 0;
        while (pos < nr) {
            const struct rs_linux_dirent64 *de = (const struct rs_linux_dirent64 *)((const u8 *)d->dirent_buf + pos);
            const char *nm = de->d_name;
            if (nm[0] >= '1' && nm[0] <= '9' &&
                rs_str_cmp(nm, RS_OUT_DIR_NAME) != 0 &&
                rs_str_cmp(nm, RS_CDNG_DIR_NAME) != 0 &&
                rs_str_cmp(nm, "102MOTN") != 0 &&
                rs_str_cmp(nm, "101CLEAN") != 0) {
                if (best_sub[0] == '\0' || rs_str_cmp(nm, best_sub) > 0) {
                    u32 k = 0u;
                    while (nm[k] && k < 31u) { best_sub[k] = nm[k]; k++; }
                    best_sub[k] = '\0';
                }
            }
            if (de->d_reclen == 0u) break;
            pos += de->d_reclen;
        }
    }
    (void)rs_sc(57, dfd, 0, 0, 0, 0, 0);
    if (best_sub[0] == '\0') return 0u;

    char sub_path[96];
    rs_join_path(sub_path, 96u, dcim_root, best_sub);
    i64 sfd = rs_sc(56, -100, (i64)sub_path, 0x10000, 0, 0, 0);
    if (sfd < 0) return 0u;

    u32 cnt = 0u;
    for (;;) {
        i64 nr = rs_sc(61, sfd, (i64)d->dirent_buf, 4096, 0, 0, 0);
        if (nr <= 0) break;
        i64 pos = 0;
        while (pos < nr) {
            const struct rs_linux_dirent64 *de = (const struct rs_linux_dirent64 *)((const u8 *)d->dirent_buf + pos);
            if (rs_is_arw_name(de->d_name)) {
                char full[128];
                rs_join_path(full, 128u, sub_path, de->d_name);
                if (cnt < max_n) {
                    rs_copy((void *)d->scan_paths[cnt], full, 128u);
                    cnt++;
                } else {
                    u32 min_i = 0u;
                    for (u32 i = 1u; i < cnt; i++) {
                        if (rs_str_cmp((const char *)d->scan_paths[i], (const char *)d->scan_paths[min_i]) < 0) min_i = i;
                    }
                    if (rs_str_cmp(full, (const char *)d->scan_paths[min_i]) > 0) {
                        rs_copy((void *)d->scan_paths[min_i], full, 128u);
                    }
                }
            }
            if (de->d_reclen == 0u) break;
            pos += de->d_reclen;
        }
    }
    (void)rs_sc(57, sfd, 0, 0, 0, 0, 0);

    for (u32 i = 1u; i < cnt; i++) {
        char key[128];
        rs_copy(key, (const void *)d->scan_paths[i], 128u);
        u32 j = i;
        while (j > 0u && rs_str_cmp((const char *)d->scan_paths[j - 1u], key) > 0) {
            rs_copy((void *)d->scan_paths[j], (const void *)d->scan_paths[j - 1u], 128u);
            j--;
        }
        rs_copy((void *)d->scan_paths[j], key, 128u);
    }
    return cnt;
}

static int rs_pread_exact(int fd, void *buf, u64 len, u64 off) {
    u8 *p = (u8 *)buf;
    u64 done = 0ULL;
    while (done < len) {
        i64 r = rs_sc(67 /* SYS_pread64 */, fd, (i64)(p + done), (i64)(len - done), (i64)(off + done), 0, 0);
        if (r <= 0) return 0;
        done += (u64)r;
    }
    return 1;
}

static int rs_write_exact(int fd, const void *buf, u64 len) {
    const u8 *p = (const u8 *)buf;
    u64 done = 0ULL;
    while (done < len) {
        i64 w = rs_sc(64 /* SYS_write */, fd, (i64)(p + done), (i64)(len - done), 0, 0, 0);
        if (w <= 0) return 0;
        done += (u64)w;
    }
    return 1;
}

/* Stream-stack validated uncompressed 14-bit .ARW files into /mnt/sd0/DCIM/103RAWN/RAWNxxxx.DNG. */
static u32 rs_stream_stack_arws_to_dng(volatile struct rs_data *d, const char *dcim_root,
                                       u32 found, u32 do_align) {
    int fds[RS_MAX_FRAMES];
    u32 n_valid = 0u;
    for (u32 i = 0u; i < RS_MAX_FRAMES; i++) fds[i] = -1;

    const u64 hdr_cap = 65536ULL;
    u8 *hdr_buf = (u8 *)rs_anon_mmap(d, hdr_cap);
    if (!hdr_buf) return RS_ERR_MMAP_FAIL;

    u32 ref_w = 0u, ref_h = 0u;
    for (u32 i = 0u; i < found && n_valid < RS_MAX_FRAMES; i++) {
        i64 fd = rs_sc(56, -100, (i64)d->scan_paths[i], 0 /* O_RDONLY */, 0, 0, 0);
        if (fd < 0) continue;
        i64 fsz = rs_sc(62 /* lseek */, fd, 0, 2 /* SEEK_END */, 0, 0, 0);
        if (fsz < 64) { (void)rs_sc(57, fd, 0, 0, 0, 0, 0); continue; }
        u64 rd_n = ((u64)fsz < hdr_cap) ? (u64)fsz : hdr_cap;
        i64 got = rs_sc(67, fd, (i64)hdr_buf, (i64)rd_n, 0, 0, 0);
        if (got < 64) { (void)rs_sc(57, fd, 0, 0, 0, 0, 0); continue; }

        struct rs_arw_info info;
        u32 rc = rs_arw_parse_header(hdr_buf, (u32)got, (u64)fsz, &info);
        if (rc != RS_OK) {
            if (rc == RS_ERR_UNSUP_COMP) d->comp_skipped++;
            (void)rs_sc(57, fd, 0, 0, 0, 0, 0);
            continue;
        }
        if (n_valid == 0u) {
            ref_w = info.width;
            ref_h = info.height;
        } else if (info.width != ref_w || info.height != ref_h) {
            (void)rs_sc(57, fd, 0, 0, 0, 0, 0);
            continue;
        }
        fds[n_valid] = (int)fd;
        rs_copy((void *)&d->arw_infos[n_valid], &info, (u32)sizeof(info));
        n_valid++;
    }
    rs_anon_munmap(d, hdr_buf, hdr_cap);

    if (n_valid == 0u) {
        if (d->comp_skipped > 0u) rs_toast("RAW NR: Use Uncompressed ARW", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        else rs_toast("RAW NR: No Valid ARW Found", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
        return (d->comp_skipped > 0u) ? RS_ERR_UNSUP_COMP : RS_ERR_NO_FRAMES;
    }

    u32 band_rows = (ref_h < RS_BAND_ROWS) ? ref_h : RS_BAND_ROWS;
    band_rows &= ~1u;
    if (band_rows < 2u) band_rows = 2u;
    u64 row_bytes = (u64)ref_w * 2ULL;
    u64 scratch_sz = rs_stack_scratch_bytes(ref_w, band_rows) + ((row_bytes + 4095ULL) & ~4095ULL);
    u8 *scratch = (u8 *)rs_anon_mmap(d, scratch_sz);
    if (!scratch) {
        for (u32 i = 0u; i < n_valid; i++) (void)rs_sc(57, fds[i], 0, 0, 0, 0, 0);
        return RS_ERR_MMAP_FAIL;
    }

    u64 band_px = (u64)ref_w * (u64)band_rows;
    u64 acc_sz  = (band_px * 4ULL + 63ULL) & ~63ULL;
    u64 out_sz  = (band_px * 2ULL + 63ULL) & ~63ULL;
    u64 pat_sz  = (u64)RS_ALIGN_PATCH_MAX * (u64)RS_ALIGN_PATCH_MAX * 2ULL;

    u32 *acc_band  = (u32 *)scratch;
    u16 *out_band  = (u16 *)(scratch + acc_sz);
    u16 *ref_patch = (u16 *)(scratch + acc_sz + out_sz);
    u16 *cur_patch = (u16 *)(scratch + acc_sz + out_sz + pat_sz);
    u16 *row_tmp   = (u16 *)(scratch + acc_sz + out_sz + 2ULL * pat_sz);

    for (u32 f = 0u; f < n_valid; f++) {
        d->shifts[f].dx = 0; d->shifts[f].dy = 0; d->shifts[f].min_sad = 0ULL;
    }
    if (do_align && n_valid > 1u && ref_w >= 48u && ref_h >= 48u) {
        d->hud.phase = 3u;
        d->align_runs++;
        u32 pw = ref_w / 2u; if (pw > RS_ALIGN_PATCH_MAX) pw = RS_ALIGN_PATCH_MAX;
        u32 ph = ref_h / 2u; if (ph > RS_ALIGN_PATCH_MAX) ph = RS_ALIGN_PATCH_MAX;
        u32 x0 = ((ref_w - pw * 2u) / 2u) & ~1u;
        u32 y0 = ((ref_h - ph * 2u) / 2u) & ~1u;
        for (u32 f = 0u; f < n_valid && !d->cancel_req && !d->shutdown; f++) {
            u16 *dst_p = (f == 0u) ? ref_patch : cur_patch;
            u32 base_off = d->arw_infos[f].strip_offset;
            for (u32 v = 0u; v < ph; v++) {
                u64 roff = (u64)base_off + (u64)(y0 + v * 2u) * row_bytes;
                if (!rs_pread_exact(fds[f], out_band, row_bytes * 2ULL, roff)) break;
                const u16 *r0 = out_band + x0;
                const u16 *r1 = out_band + ref_w + x0;
                u16 *prow = dst_p + v * pw;
                for (u32 u = 0u; u < pw; u++) {
                    u32 s = (u32)r0[u * 2u] + (u32)r0[u * 2u + 1u]
                          + (u32)r1[u * 2u] + (u32)r1[u * 2u + 1u] + 2u;
                    prow[u] = (u16)(s >> 2);
                }
            }
            if (f > 0u) {
                struct rs_shift sh = rs_estimate_bayer_shift(ref_patch, cur_patch, pw, ph, RS_ALIGN_MAX_SUPER);
                d->shifts[f].dx = sh.dx;
                d->shifts[f].dy = sh.dy;
                d->shifts[f].min_sad = sh.min_sad;
                d->hud.last_dx = sh.dx;
                d->hud.last_dy = sh.dy;
            }
        }
    }

    d->hud.phase = 4u;
    struct rs_dng_params dp;
    rs_zero(&dp, (u32)sizeof(dp));
    dp.width       = ref_w;
    dp.height      = ref_h;
    dp.black_level = d->arw_infos[0].black_level;
    dp.white_level = d->arw_infos[0].white_level;
    for (u32 k = 0u; k < 4u; k++) dp.cfa_pattern[k] = d->arw_infos[0].cfa_pattern[k];
    if (d->arw_infos[0].has_neutral) {
        for (u32 k = 0u; k < 6u; k++) dp.as_shot_neutral[k] = d->arw_infos[0].as_shot_neutral[k];
    }

    u32 hdr_len = 0u, pix_off = 0u;
    u32 rc = rs_dng_build_header(&dp, (u8 *)d->dng_hdr, RS_DNG_HDR_MAX_BYTES, &hdr_len, &pix_off);
    if (rc == RS_OK && !d->cancel_req && !d->shutdown) {
        char out_dir[96], fname[16], fpath[128];
        rs_join_path(out_dir, 96u, dcim_root, RS_OUT_DIR_NAME);
        (void)rs_sc(34 /* mkdirat */, -100, (i64)out_dir, 0755, 0, 0, 0);
        d->out_seq++;
        u32 seq = d->out_seq % 10000u;
        fname[0] = 'R'; fname[1] = 'A'; fname[2] = 'W'; fname[3] = 'N';
        rs_fmt_digits(fname + 4u, seq, 4u);
        fname[8] = '.'; fname[9] = 'D'; fname[10] = 'N'; fname[11] = 'G'; fname[12] = '\0';
        rs_join_path(fpath, 128u, out_dir, fname);

        i64 ofd = rs_sc(56, -100, (i64)fpath, 0x241 /* WRONLY|CREAT|TRUNC */, 0644, 0, 0);
        if (ofd < 0) {
            rc = RS_ERR_IO_FAIL;
        } else {
            int ok = rs_write_exact((int)ofd, (const void *)d->dng_hdr, hdr_len);
            for (u32 y0 = 0u; y0 < ref_h && ok && !d->cancel_req && !d->shutdown; y0 += band_rows) {
                u32 bh = (y0 + band_rows <= ref_h) ? band_rows : (ref_h - y0);
                u32 bpx = bh * ref_w;
                rs_zero(acc_band, bpx * 4u);

                for (u32 f = 0u; f < n_valid && ok; f++) {
                    i32 dx = d->shifts[f].dx & ~1;
                    i32 dy = d->shifts[f].dy & ~1;
                    u32 soff = d->arw_infos[f].strip_offset;
                    for (u32 r = 0u; r < bh; r++) {
                        u32 out_y = y0 + r;
                        i32 sy = (i32)out_y + dy;
                        if (sy < 0) sy = (i32)(out_y & 1u);
                        else if (sy >= (i32)ref_h) sy = (i32)((ref_h - 2u) + (out_y & 1u));
                        if (!rs_pread_exact(fds[f], row_tmp, row_bytes, (u64)soff + (u64)(u32)sy * row_bytes)) {
                            ok = 0;
                            break;
                        }
                        rs_neon_accum_row_shifted(acc_band + r * ref_w, row_tmp, ref_w, dx);
                    }
                }
                if (ok) {
                    rs_neon_finalize_div_u32_to_u16(out_band, acc_band, bpx, n_valid);
                    ok = rs_write_exact((int)ofd, out_band, (u64)bpx * 2ULL);
                }
            }
            if (ok && !d->cancel_req && !d->shutdown) {
                (void)rs_sc(82 /* fsync */, ofd, 0, 0, 0, 0, 0);
                (void)rs_sc(57, ofd, 0, 0, 0, 0, 0);
                rs_copy((void *)d->last_out_path, fpath, 128u);
                d->last_out_bytes = hdr_len + ref_w * ref_h * 2u;
                rc = RS_OK;
            } else {
                (void)rs_sc(57, ofd, 0, 0, 0, 0, 0);
                (void)rs_sc(35 /* unlinkat */, -100, (i64)fpath, 0, 0, 0, 0);
                rc = (d->cancel_req || d->shutdown) ? RS_ERR_CANCELLED : RS_ERR_IO_FAIL;
            }
        }
    }

    rs_anon_munmap(d, scratch, scratch_sz);
    for (u32 i = 0u; i < n_valid; i++) (void)rs_sc(57, fds[i], 0, 0, 0, 0, 0);
    return rc;
}

/* Stream validated 14-bit uncompressed .ARW burst into DaVinci Resolve-native CinemaDNG 1.4 sequence:
 *   /mnt/sd0/DCIM/104CDNG/C0001/C0001_000001.DNG .. C0001_000024.DNG + C0001_CDNG.JSON
 * Uses bounded < 2 MB anonymous mmap band buffer unconditionally unmapped on return (mmap_live == 0). */
static u32 rs_stream_arws_to_cinemadng_seq(volatile struct rs_data *d, const char *dcim_root, u32 found) {
    if (!dcim_root || found == 0u) return RS_ERR_NO_FRAMES;
    if (found > RS_CDNG_MAX_FRAMES) found = RS_CDNG_MAX_FRAMES;

    const u64 hdr_cap = 65536ULL;
    u8 *hdr_buf = (u8 *)rs_anon_mmap(d, hdr_cap);
    if (!hdr_buf) return RS_ERR_MMAP_FAIL;

    /* Create /DCIM/104CDNG/Cxxxx/ clip directory */
    char cdng_root[96], clip_id[8], clip_dir[112], reel[16];
    rs_join_path(cdng_root, 96u, dcim_root, RS_CDNG_DIR_NAME);
    (void)rs_sc(34 /* mkdirat */, -100, (i64)cdng_root, 0755, 0, 0, 0);

    d->cdng_clip_seq++;
    u32 cseq = d->cdng_clip_seq % 10000u;
    if (cseq == 0u) cseq = 1u;
    clip_id[0] = 'C';
    rs_fmt_digits(clip_id + 1u, cseq, 4u);
    clip_id[5] = '\0';
    rs_join_path(clip_dir, 112u, cdng_root, clip_id);
    (void)rs_sc(34 /* mkdirat */, -100, (i64)clip_dir, 0755, 0, 0, 0);

    reel[0] = 'A'; reel[1] = '0'; reel[2] = '0'; reel[3] = '1'; reel[4] = '_';
    rs_copy(reel + 5u, clip_id, 6u);

    u8 *band_buf = (u8 *)0;
    u64 band_cap = 0ULL;
    u32 ref_w = 0u, ref_h = 0u, ref_bl = RS_DEFAULT_BLACK_LEVEL, ref_wl = RS_DEFAULT_WHITE_LEVEL;
    u32 written = 0u;
    u32 rc = RS_OK;
    u8 start_bcd[8], end_bcd[8];
    rs_smpte_frames_to_bcd(0u, RS_CDNG_TB_24, 0u, start_bcd);
    rs_smpte_frames_to_bcd(0u, RS_CDNG_TB_24, 0u, end_bcd);

    d->hud.phase = 5u; /* CinemaDNG streaming */
    for (u32 i = 0u; i < found && !d->cancel_req && !d->shutdown; i++) {
        i64 ifd = rs_sc(56, -100, (i64)d->scan_paths[i], 0 /* O_RDONLY */, 0, 0, 0);
        if (ifd < 0) continue;
        i64 fsz = rs_sc(62, ifd, 0, 2 /* SEEK_END */, 0, 0, 0);
        if (fsz < 64) { (void)rs_sc(57, ifd, 0, 0, 0, 0, 0); continue; }
        u64 rd_n = ((u64)fsz < hdr_cap) ? (u64)fsz : hdr_cap;
        i64 got = rs_sc(67, ifd, (i64)hdr_buf, (i64)rd_n, 0, 0, 0);
        if (got < 64) { (void)rs_sc(57, ifd, 0, 0, 0, 0, 0); continue; }

        struct rs_arw_info info;
        u32 prc = rs_arw_parse_header(hdr_buf, (u32)got, (u64)fsz, &info);
        if (prc != RS_OK) {
            if (prc == RS_ERR_UNSUP_COMP) d->comp_skipped++;
            (void)rs_sc(57, ifd, 0, 0, 0, 0, 0);
            continue;
        }
        if (written == 0u) {
            ref_w = info.width;
            ref_h = info.height;
            ref_bl = info.black_level;
            ref_wl = info.white_level;
            u32 brows = (ref_h < RS_BAND_ROWS) ? ref_h : RS_BAND_ROWS;
            band_cap = (u64)ref_w * (u64)brows * 2ULL;
            band_buf = (u8 *)rs_anon_mmap(d, band_cap);
            if (!band_buf) {
                (void)rs_sc(57, ifd, 0, 0, 0, 0, 0);
                rc = RS_ERR_MMAP_FAIL;
                break;
            }
        } else if (info.width != ref_w || info.height != ref_h) {
            (void)rs_sc(57, ifd, 0, 0, 0, 0, 0);
            continue;
        }

        struct rs_dng_params dp;
        rs_zero(&dp, (u32)sizeof(dp));
        dp.width            = ref_w;
        dp.height           = ref_h;
        dp.black_level      = info.black_level;
        dp.white_level      = info.white_level;
        dp.is_cinemadng     = 1u;
        dp.baseline_exp_num = 0;
        dp.baseline_exp_den = 100;
        dp.fps_num          = RS_CDNG_FPS_NUM_23976;
        dp.fps_den          = RS_CDNG_FPS_DEN_23976;
        for (u32 k = 0u; k < 4u; k++) dp.cfa_pattern[k] = info.cfa_pattern[k];
        if (info.has_neutral) {
            for (u32 k = 0u; k < 6u; k++) dp.as_shot_neutral[k] = info.as_shot_neutral[k];
        }
        rs_smpte_frames_to_bcd(written, RS_CDNG_TB_24, 0u, dp.timecode_bcd);
        rs_copy(dp.reel_name, reel, 11u);

        u32 hdr_len = 0u, pix_off = 0u;
        if (rs_cdng_build_header(&dp, (u8 *)d->dng_hdr, RS_DNG_HDR_MAX_BYTES, &hdr_len, &pix_off) != RS_OK) {
            (void)rs_sc(57, ifd, 0, 0, 0, 0, 0);
            rc = RS_ERR_IO_FAIL;
            break;
        }

        /* Filename: C0001_000001.DNG (1-based frame numbering standard in DaVinci Resolve!) */
        char fname[24], fpath[128];
        rs_copy(fname, clip_id, 5u);
        fname[5] = '_';
        rs_fmt_digits(fname + 6u, written + 1u, 6u);
        fname[12] = '.'; fname[13] = 'D'; fname[14] = 'N'; fname[15] = 'G'; fname[16] = '\0';
        rs_join_path(fpath, 128u, clip_dir, fname);

        i64 ofd = rs_sc(56, -100, (i64)fpath, 0x241, 0644, 0, 0);
        if (ofd < 0) {
            (void)rs_sc(57, ifd, 0, 0, 0, 0, 0);
            rc = RS_ERR_IO_FAIL;
            break;
        }

        int ok = rs_write_exact((int)ofd, (const void *)d->dng_hdr, hdr_len);
        u32 brows = (ref_h < RS_BAND_ROWS) ? ref_h : RS_BAND_ROWS;
        u64 row_bytes = (u64)ref_w * 2ULL;
        for (u32 y0 = 0u; y0 < ref_h && ok && !d->cancel_req && !d->shutdown; y0 += brows) {
            u32 bh = (y0 + brows <= ref_h) ? brows : (ref_h - y0);
            u64 bbytes = (u64)bh * row_bytes;
            if (!rs_pread_exact((int)ifd, band_buf, bbytes, (u64)info.strip_offset + (u64)y0 * row_bytes)) {
                ok = 0;
                break;
            }
            rs_neon_clamp14_copy_u16((u16 *)band_buf, (const u16 *)band_buf, bh * ref_w);
            ok = rs_write_exact((int)ofd, band_buf, bbytes);
        }
        (void)rs_sc(57, ifd, 0, 0, 0, 0, 0);

        if (ok && !d->cancel_req && !d->shutdown) {
            (void)rs_sc(57, ofd, 0, 0, 0, 0, 0);
            rs_copy(end_bcd, dp.timecode_bcd, 8u);
            rs_copy((void *)d->last_out_path, fpath, 128u);
            d->last_out_bytes = hdr_len + ref_w * ref_h * 2u;
            written++;
            d->cdng_frames_ok++;
            d->hud.done_frames = written;
        } else {
            (void)rs_sc(57, ofd, 0, 0, 0, 0, 0);
            (void)rs_sc(35 /* unlinkat */, -100, (i64)fpath, 0, 0, 0, 0);
            rc = (d->cancel_req || d->shutdown) ? RS_ERR_CANCELLED : RS_ERR_IO_FAIL;
            break;
        }
    }

    /* Emit C0001_CDNG.JSON sidecar inside /DCIM/104CDNG/C0001/ */
    if (written > 0u) {
        u32 jlen = rs_cdng_format_sidecar_json(
            (char *)d->cdng_json, RS_CDNG_SIDECAR_CAP,
            clip_id, reel, ref_w, ref_h, written,
            RS_CDNG_FPS_NUM_23976, RS_CDNG_FPS_DEN_23976,
            start_bcd, end_bcd, ref_bl, ref_wl);
        if (jlen > 0u) {
            char jname[24], jpath[128];
            rs_copy(jname, clip_id, 5u);
            rs_copy(jname + 5u, "_CDNG.JSON", 11u);
            rs_join_path(jpath, 128u, clip_dir, jname);
            i64 jfd = rs_sc(56, -100, (i64)jpath, 0x241, 0644, 0, 0);
            if (jfd >= 0) {
                (void)rs_write_exact((int)jfd, (const void *)d->cdng_json, jlen);
                (void)rs_sc(82 /* fsync */, jfd, 0, 0, 0, 0, 0);
                (void)rs_sc(57, jfd, 0, 0, 0, 0, 0);
            }
        }
    } else if (rc == RS_OK) {
        if (d->comp_skipped > 0u) rs_toast("CDNG: Use Uncompressed ARW", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        else rs_toast("CDNG: No Valid ARW Found", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
        rc = (d->comp_skipped > 0u) ? RS_ERR_UNSUP_COMP : RS_ERR_NO_FRAMES;
    }

    /* Unconditionally unmap ALL anonymous mmap buffers -> mmap_live == 0 guaranteed! */
    rs_anon_munmap(d, band_buf, band_cap);
    rs_anon_munmap(d, hdr_buf, hdr_cap);
    return rc;
}

/* =========================================================================
 * Worker Job Runner with Menu-Safe Capture Guard (RAW NR & CinemaDNG Seq)
 * ========================================================================= */
static void rs_run_raw_stack_job(volatile struct rs_data *d, u32 mode) {
    u32 n_frames = 4u;
    u32 do_align = 0u;
    u32 is_cdng  = (mode == RS_MODE_CINEMADNG_SEQ) ? 1u : 0u;
    if (mode == RS_MODE_STACK_8F)          { n_frames = 8u;  do_align = 0u; }
    else if (mode == RS_MODE_STACK_16F)    { n_frames = 16u; do_align = 0u; }
    else if (mode == RS_MODE_HANDHELD_8F)  { n_frames = 8u;  do_align = 1u; }
    else if (mode == RS_MODE_CINEMADNG_SEQ){ n_frames = RS_CDNG_MAX_FRAMES; do_align = 0u; }

    rs_guard_init((struct rs_capture_guard *)&d->guard, n_frames);
    d->hud.active = 1u;
    d->hud.mode = mode;
    d->hud.phase = 1u;
    d->hud.done_frames = 0u;
    d->hud.total_frames = n_frames;
    d->hud.last_err = RS_OK;
    rs_toast(is_cdng ? "CDNG 14b: Exit Menu to Roll" : "RAW NR: Exit Menu to Start",
             UX_PRIO_INFO, UX_ACCENT_GOLD, 2500u);

    /* Phase 1: Strictly defer PID 0x4038 burst until user exits Menu to Live View! */
    u32 gst = RS_GUARD_WAIT_EXIT;
    while (gst == RS_GUARD_WAIT_EXIT || gst == RS_GUARD_SETTLING) {
        u32 sid = rs_read_active_screen_id();
        gst = rs_guard_tick_wait((struct rs_capture_guard *)&d->guard, sid, (d->cancel_req || d->shutdown) ? 1u : 0u);
        if (gst == RS_GUARD_READY || gst == RS_GUARD_ABORT_MENU || gst == RS_GUARD_ABORT_CANCEL) break;
        rs_sleep_ms(RS_TICK_MS);
    }
    if (gst != RS_GUARD_READY) {
        d->stacks_abort++;
        if (gst == RS_GUARD_ABORT_MENU) {
            d->menu_aborts++;
            d->hud.last_err = RS_ERR_MENU_ABORT;
            rs_toast(is_cdng ? "CDNG 14b: Cancelled (Menu)" : "RAW NR: Cancelled (Menu)",
                     UX_PRIO_INFO, UX_ACCENT_SLATE, 1800u);
        }
        d->hud.active = 0u;
        d->hud.phase = 0u;
        return;
    }

    /* Phase 2: Silent E-Shutter burst (auto-cancels cleanly if Menu opens mid-burst!) */
    rs_save_stock_hw(d);
    (void)rs_ipc_shutter_type(d, 2u /* Silent E-Shutter via PID 0x40CE */);
    d->hud.phase = 2u;
    rs_toast(is_cdng ? "CDNG 14b: Recording Sequence" : (do_align ? "RAW NR: Handheld 8f Burst" : "RAW NR: Silent Burst"),
             UX_PRIO_ACTION, UX_ACCENT_CYAN, 1800u);

    u32 cap_ok = 0u;
    int menu_cancelled = 0;
    for (u32 f = 0u; f < n_frames; f++) {
        u32 sid = rs_read_active_screen_id();
        u32 chk = rs_guard_check_before_shot((struct rs_capture_guard *)&d->guard, sid,
                                             (d->cancel_req || d->shutdown) ? 1u : 0u);
        if (chk != RS_GUARD_READY) {
            if (chk == RS_GUARD_ABORT_MENU) { menu_cancelled = 1; d->menu_aborts++; d->hud.last_err = RS_ERR_MENU_ABORT; }
            break;
        }
        i32 tc = rs_read_temp_c();
        d->hud.temp_c = tc;
        if (tc >= RS_TEMP_ABORT_C) { d->hud.last_err = RS_ERR_THERMAL_ABORT; break; }
        if (rs_ipc_capture_once(d)) cap_ok++;
        d->hud.done_frames = f + 1u;
        rs_sleep_ms(is_cdng ? 80u : 120u);
    }

    /* Restore stock shutter immediately after burst finishes or aborts */
    rs_restore_stock_hw(d);

    /* Phase 3: Stream-process newest uncompressed 14-bit .ARW files */
    if (!menu_cancelled && !d->cancel_req && !d->shutdown && d->hud.last_err == RS_OK && cap_ok > 0u) {
        const char *dcim = rs_find_dcim_root();
        u32 found = rs_scan_latest_dcim_arws(d, dcim, n_frames);
        if (found > 0u) {
            u32 rc = is_cdng
                   ? rs_stream_arws_to_cinemadng_seq(d, dcim, found)
                   : rs_stream_stack_arws_to_dng(d, dcim, found, do_align);
            if (rc == RS_OK) {
                if (is_cdng) {
                    d->cdng_clips_done++;
                    rs_toast("CDNG 14b: 104CDNG Seq Saved", UX_PRIO_ACTION, UX_ACCENT_TEAL, 2200u);
                } else {
                    d->stacks_done++;
                    rs_toast("RAW NR: 103RAWN .DNG Saved", UX_PRIO_ACTION, UX_ACCENT_TEAL, 2200u);
                }
            } else {
                d->stacks_abort++;
                d->hud.last_err = rc;
            }
        } else {
            d->stacks_abort++;
            d->hud.last_err = RS_ERR_NO_FRAMES;
            rs_toast(is_cdng ? "CDNG 14b: No ARW on SD Card" : "RAW NR: No ARW on SD Card",
                     UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
        }
    } else {
        d->stacks_abort++;
        if (menu_cancelled) {
            rs_toast(is_cdng ? "CDNG 14b: Cancelled (Menu)" : "RAW NR: Cancelled (Menu)",
                     UX_PRIO_INFO, UX_ACCENT_SLATE, 1800u);
        }
    }

    d->hud.active = 0u;
    d->hud.phase = 0u;
}

__attribute__((noinline))
void *rawnr_worker_main(void *arg) {
    (void)arg;
    volatile struct rs_data *d = DATA();
    __atomic_store_n(&d->worker_state, RS_WORKER_RUNNING, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE)) {
        u32 req = __atomic_exchange_n(&d->pending_mode, 0u, __ATOMIC_ACQ_REL);
        if (req == 0u) {
            rs_sleep_ms(RS_TICK_MS);
            continue;
        }
        __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
        d->active_mode = req;
        rs_run_raw_stack_job(d, req);
        d->active_mode = RS_MODE_OFF_RESTORE;
    }
    rs_restore_stock_hw(d);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, RS_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

static void rs_ensure_worker(volatile struct rs_data *d) {
    if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != RS_WORKER_STOPPED) return;
    u32 exp = RS_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, RS_WORKER_STARTING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    if (H.base < 0x10000ULL || H.e_worker == 0u) {
        __atomic_store_n(&d->worker_state, RS_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_attr_init_t    fn_init = (pt_attr_init_t)dl((void *)0, s_ainit);
    pt_attr_setint_t  fn_det  = (pt_attr_setint_t)dl((void *)0, s_adet);
    pt_attr_destroy_t fn_dest = (pt_attr_destroy_t)dl((void *)0, s_adest);
    pt_create_t       fn_cr   = (pt_create_t)dl((void *)0, s_pcr);
    if (!fn_cr) {
        __atomic_store_n(&d->worker_state, RS_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    u64 attr[16];
    rs_zero(attr, (u32)sizeof(attr));
    if (fn_init) (void)fn_init(attr);
    if (fn_det)  (void)fn_det(attr, 1 /* PTHREAD_CREATE_DETACHED */);
    u64 tid = 0ULL;
    u64 entry = (u64)(const void *)&H + (u64)H.e_worker;
    int rc = fn_cr(&tid, fn_init ? (const void *)attr : (const void *)0, (void *(*)(void *))entry, (void *)0);
    if (fn_dest) (void)fn_dest(attr);
    if (rc != 0) __atomic_store_n(&d->worker_state, RS_WORKER_STOPPED, __ATOMIC_RELEASE);
    else d->worker_spawns++;
}

/* =========================================================================
 * Runtime Menu Label Seeder (libObj.so mktext + /proc/self/mem RELRO write)
 * ========================================================================= */
__attribute__((noinline))
static u32 rs_seed_labels(volatile struct rs_data *d) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";
    if (H.base < 0x10000ULL) return 2u;
    u64 fn_inst = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, s_inst);
    u64 obj_base = fn_inst - LIBOBJ_INST;
    if (!fn_inst || (obj_base & 0xFFFULL)) return 2u;
    if (!rs_prologue_ok(obj_base, LIBOBJ_INST, G_INST, 7u) ||
        !rs_prologue_ok(obj_base, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(obj_base + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = obj_base;

    for (u32 i = 0u; i < RS_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + RS_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + RS_LABELS[i].va_b);
        if ((cur_a != RS_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != RS_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(obj_base + LIBOBJ_MKTEXT);
    u32 ids[RS_NLABELS];
    for (u32 i = 0u; i < RS_NLABELS; i++) {
        int id = mk((void *)table, RS_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = rs_sc(56, -100, (i64)s_pm, 2 /* O_RDWR */, 0, 0, 0);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < RS_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (rs_sc(68 /* pwrite64 */, fd, (i64)&v, 4, (i64)(H.base + RS_LABELS[i].va_a), 0, 0) != 4 ||
            rs_sc(68 /* pwrite64 */, fd, (i64)&v, 4, (i64)(H.base + RS_LABELS[i].va_b), 0, 0) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)rs_sc(57, fd, 0, 0, 0, 0, 0);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

static void rs_ensure_labels(volatile struct rs_data *d) {
    if (!__atomic_load_n(&d->inited, __ATOMIC_ACQUIRE)) {
        u32 z = 0u;
        if (__atomic_compare_exchange_n(&d->inited, &z, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->last = 0u;
            d->staged = 0u;
        }
    }
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 z = 0u;
    if (__atomic_compare_exchange_n(&d->label, &z, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = rs_seed_labels(d);
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (Ver. 2.01 ABI: avail @ +0x40 returns 0 = ON)
 * ========================================================================= */
__attribute__((section(".text.1avail"), used, noinline))
u32 rawnr_avail(void) {
    volatile struct rs_data *d = DATA();
    rs_ensure_labels(d);
    return 0u; /* Sony inhibit convention: 0 = ENABLED / AVAILABLE */
}

__attribute__((noinline))
u32 rawnr_cond(void) {
    volatile struct rs_data *d = DATA();
    rs_ensure_labels(d);
    return 1u;
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr — audited by Capstone!) */
__attribute__((noinline))
u32 rawnr_get(void) {
    volatile struct rs_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= RS_NROWS) return st - 1u;
    u32 last = d->last;
    return (last < RS_NROWS) ? last : 0u;
}

__attribute__((noinline))
void rawnr_set(u32 raw_val) {
    volatile struct rs_data *d = DATA();
    rs_ensure_labels(d);
    if (raw_val < RS_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((noinline))
u32 rawnr_commit(u32 alias) {
    volatile struct rs_data *d = DATA();
    rs_ensure_labels(d);
    d->commits++;
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 idx = (st >= 1u && st <= RS_NROWS) ? (st - 1u) : d->last;
    for (u32 i = 0u; i < RS_NROWS; i++) {
        if (RS_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= RS_NROWS) idx = 0u;
    d->last = idx;

    if (idx == RS_MODE_OFF_RESTORE) {
        __atomic_store_n(&d->pending_mode, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
        rs_toast("RAW Lab: Off & Stock Restored", UX_PRIO_INFO, UX_ACCENT_SLATE, 1800u);
    } else if (rs_cetus_ready()) {
        __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->pending_mode, idx, __ATOMIC_RELEASE);
        rs_ensure_worker(d);
    } else {
        __atomic_store_n(&d->pending_mode, idx, __ATOMIC_RELEASE);
    }
    return 1u; /* Sony Ver. 2.01 commit convention: non-zero = accepted */
}

/* 0-Cave Peer OffBitmap HUD Hook (hdr.e_hook @ +0x34, 6-arg peer ABI) */
__attribute__((noinline))
u32 rawnr_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    (void)fmt; (void)sm;
    volatile struct rs_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    if (!d->hud.active) return 0u;
    if (!dst_virt) return 1u; /* Lock-free active probe */
    if (bmp_w < 160u || bmp_h < 64u) return 0u;
    u16 *fb = (u16 *)dst_virt;
    u32 x0 = 16u, y0 = 32u, pw = 120u, ph = 10u;
    u16 col = (d->hud.phase == 1u) ? 0xFFC4u
            : ((d->hud.phase == 5u) ? 0xFF45u /* CinemaDNG crimson-amber */
            : ((d->hud.phase == 4u) ? 0xF3ECu : 0xF3BCu));
    u32 fill = (d->hud.total_frames > 0u) ? ((d->hud.done_frames * pw) / d->hud.total_frames) : pw;
    if (d->hud.phase == 1u) fill = pw / 4u;
    if (fill > pw) fill = pw;
    for (u32 dy = 0u; dy < ph && (y0 + dy) < bmp_h; dy++) {
        u16 *row = fb + (y0 + dy) * rowpx + x0;
        for (u32 dx = 0u; dx < pw && (x0 + dx) < bmp_w; dx++) {
            row[dx] = (dx < fill) ? col : 0xA222u;
        }
    }
    d->hud_renders++;
    return 1u;
}
