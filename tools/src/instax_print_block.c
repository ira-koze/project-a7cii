/*
 * instax_print_block.c -- Wave 44: Direct Bluetooth Instax Link Instant Printer (`instax_print_c2_v1`)
 *                         Freestanding AArch64 PIC Block (Levels 36/37/38)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : didx = 0x02A8, LEAF_VA = 0x05AD0970, grp = 668, sid = 0x0702,
 *                  en9 = 0 -> 1, 0 Tab 0..7 refs, sole dead parent cid = 663 (vis 0/0),
 *                  scr = (0x02E1, 0x04B7), stmv = [1,1], cond = 0x01BF0CB8, sub_link = 0x0B81.
 *   - Dead Rows  : 6 orphan sole-owned rows from dead leaf didx = 0x01E2 (VA = 0x05A050E0,
 *                  en9 = 0, 0 container parents, nrows = 8; leaf 0x01E2 stays en9=0 untouched):
 *                  ROW_BASE_VA = 0x059A5008, aliases 2047..2052, RB-tree 473 -> 668.
 *                    Row 0 (2047): "Off"
 *                    Row 1 (2048): "Scan & Pair Instax"
 *                    Row 2 (2049): "Print Latest (Mini)"
 *                    Row 3 (2050): "Print Latest (Square)"
 *                    Row 4 (2051): "Print Latest (Wide)"
 *                    Row 5 (2052): "Dry-Run Test (0 Film)"
 *   - BLE Stack  : Ver. 2.01 `/usr/lib/libbsa.so` Broadcom BSA BLE GATT Client
 *                  (`BSA_MgtOpen`, `BSA_DiscStart` BLE/Dual, `BSA_BleClAppRegister`,
 *                   `BSA_BleClConnect`, `BSA_BleClSearch`, `BSA_BleClNotifRegister`,
 *                   `BSA_BleClWrite` for CCCD 0x2902 + <=80 B sliced frames, `BSA_BleClClose`).
 *   - SD Reader  : Strict 0-NAND `libInfraFsys.so` (`Fsys_GetDriveLetter` + `Fsys_FindFirst`
 *                  with 0xC30 off-stack ctx + `Fsys_Open`/`Read`/`Close`, fail-closed if drv==0).
 *   - JPEG Core  : Pure-integer `.JPG`/`.ARW` preview extraction, decode, auto-rotate/crop/resize
 *                  (600x800 Mini <=105 KB, 800x800 Square <=145 KB, 1260x840 Wide <=337 KB),
 *                  adaptive-quality baseline YCbCr 4:2:0 encode in lazy anonymous mmap scratch!
 *   - UI Surface : Unified `NATV` v1 (`NATV_SRC_INSTAX_PRINT = 60u`) + lock-free `'INST'` HUD @ H.data+0x0200.
 *   - Safety     : 0 NAND, 0 NVRAM, 0 `/tmp/`, 0 paid Sony licenses, 0 ADRP, 0 LSE, 0 FP/SIMD,
 *                  0 R_AARCH64_ABS64, 0 Section 1B internal ASCII ptrs, 0 B AP/CP RX cave,
 *                  lock-free `instax_get()`, clean Row 0 Off & L38 `instax_putback()` at H+0x34!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "instax_print_core.h"

typedef ix_u8  u8;
typedef ix_u16 u16;
typedef ix_i16 i16;
typedef ix_u32 u32;
typedef ix_i32 i32;
typedef ix_u64 u64;
typedef ix_i64 i64;

typedef void *(*dlopen_t)(const char *filename, int flags);
typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);

/* Ver. 2.01 libbsa.so BLE Client + Discovery + Mgt function signatures */
typedef int (*bsa_mgt_open_init_t)(instax_bsa_mgt_open_t *);
typedef int (*bsa_mgt_open_t)(instax_bsa_mgt_open_t *);
typedef int (*bsa_mgt_close_init_t)(instax_bsa_mgt_close_t *);
typedef int (*bsa_mgt_close_t)(instax_bsa_mgt_close_t *);
typedef int (*bsa_disc_start_init_t)(instax_bsa_disc_start_t *);
typedef int (*bsa_disc_start_t)(instax_bsa_disc_start_t *);
typedef int (*bsa_disc_abort_init_t)(instax_bsa_disc_abort_t *);
typedef int (*bsa_disc_abort_t)(instax_bsa_disc_abort_t *);
typedef int (*bsa_ble_reg_init_t)(instax_bsa_ble_cl_reg_t *);
typedef int (*bsa_ble_reg_t)(instax_bsa_ble_cl_reg_t *);
typedef int (*bsa_ble_dereg_init_t)(instax_bsa_ble_cl_dereg_t *);
typedef int (*bsa_ble_dereg_t)(instax_bsa_ble_cl_dereg_t *);
typedef int (*bsa_ble_open_init_t)(instax_bsa_ble_cl_open_t *);
typedef int (*bsa_ble_open_t)(instax_bsa_ble_cl_open_t *);
typedef int (*bsa_ble_close_init_t)(instax_bsa_ble_cl_close_t *);
typedef int (*bsa_ble_close_t)(instax_bsa_ble_cl_close_t *);
typedef int (*bsa_ble_search_init_t)(instax_bsa_ble_cl_search_t *);
typedef int (*bsa_ble_search_t)(instax_bsa_ble_cl_search_t *);
typedef int (*bsa_ble_nreg_init_t)(instax_bsa_ble_cl_notifreg_t *);
typedef int (*bsa_ble_nreg_t)(instax_bsa_ble_cl_notifreg_t *);
typedef int (*bsa_ble_write_init_t)(instax_bsa_ble_cl_write_t *);
typedef int (*bsa_ble_write_t)(instax_bsa_ble_cl_write_t *);

struct instax_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[32]; };

#ifndef HOST_TEST
#include "instax_print_pool.h"
#else
#ifndef INSTAX_NLABELS
#define INSTAX_NLABELS  7u
#define INSTAX_LEAF_SID 0x0702u
static const u32 INSTAX_ALIASES[INSTAX_NROWS] = { 2047u, 2048u, 2049u, 2050u, 2051u, 2052u };
#endif
#endif

#include "ux_toast_bus.h"
#include "natv_card_bus.h"

#define IX_WORKER_STOPPED     0u
#define IX_WORKER_STARTING    1u
#define IX_WORKER_RUNNING     2u

#define IX_AT_FDCWD           (-100L)
#define IX_NR_OPENAT          56L
#define IX_NR_CLOSE           57L
#define IX_NR_READ            63L
#define IX_NR_PWRITE64        68L
#define IX_NR_NANOSLEEP       101L
#define IX_NR_MUNMAP          215L
#define IX_NR_MMAP            222L

#define IX_FSYS_O_RDONLY      0x01u
#define IX_FSYS_ATTR_ALL      0x3Fu
#define IX_FSYS_CHUNK_MAX     262144u
#define IX_MAX_SRC_FILE_BYTES (3u * 1024u * 1024u) /* 3 MiB read cap (covers .JPG & .ARW embedded 1616x1080 preview!) */

/* 64-byte standardized Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct instax_hdr {
    u32 magic, version; /* +0x00: 'INST', +0x04: 1 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: instax_worker_main */
    u32 e_putback;      /* +0x34: instax_putback */
    u32 hud_magic;      /* +0x38: 'INST' */
    u32 hud_data_off;   /* +0x3c: INSTAX_HUD_DATA_OFF (0x0200u) */
};
_Static_assert(sizeof(struct instax_hdr) == 0x40u, "instax_hdr == 64 B");
_Static_assert(__builtin_offsetof(struct instax_hdr, e_avail)      == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct instax_hdr, e_worker)     == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct instax_hdr, e_putback)    == 0x34u, "hdr.e_putback");
_Static_assert(__builtin_offsetof(struct instax_hdr, hud_magic)    == 0x38u, "hdr.hud_magic");
_Static_assert(__builtin_offsetof(struct instax_hdr, hud_data_off) == 0x3cu, "hdr.hud_data_off");

/* 4 KB anonymous RW volatile control page (H.data) */
struct instax_data {
    /* 0x00..0x4f: Standard 20-word L36 telemetry block (dw[0..19]) */
    u32 staged;          /* dw[0]  +0x00 */
    u32 gets;            /* dw[1]  +0x04 */
    u32 commits;         /* dw[2]  +0x08 */
    u32 last;            /* dw[3]  +0x0c */
    u32 label;           /* dw[4]  +0x10 */
    u32 label_id;        /* dw[5]  +0x14 */
    u32 err;             /* dw[6]  +0x18 */
    u32 shutdown;        /* dw[7]  +0x1c */
    u32 worker_state;    /* dw[8]  +0x20 */
    u32 req_mode;        /* dw[9]  +0x24 */
    u32 active_mode;     /* dw[10] +0x28 */
    u32 link_state;      /* dw[11] +0x2c */
    u32 bsa_ready;       /* dw[12] +0x30 */
    u32 ble_connected;   /* dw[13] +0x34 */
    u32 model_detected;  /* dw[14] +0x38 */
    u32 battery_pct;     /* dw[15] +0x3c */
    u32 photos_left;     /* dw[16] +0x40 */
    u32 progress_pct;    /* dw[17] +0x44 */
    u32 prints_done;     /* dw[18] +0x48 */
    u32 mmap_live;       /* dw[19] +0x4c: MUST be 0 when Off / L38! */

    /* 0x50+: Extended runtime & BLE callback synchronization */
    u32 ui_mode;         /* +0x50 */
    u32 req_seq;         /* +0x54 */
    u32 req_seen;        /* +0x58 */
    u32 worker_spawns;   /* +0x5c */
    u32 worker_exits;    /* +0x60 */
    u32 mgt_owned;       /* +0x64 */
    u32 client_if;       /* +0x68 */
    u32 conn_id;         /* +0x6c */
    u32 is_charging;     /* +0x70 */
    u32 packets_sent;    /* +0x74 */
    u32 toasts_posted;   /* +0x78 */
    u32 fsys_inited;     /* +0x7c */
    u32 fsys_avail;      /* +0x80 */
    u32 fsys_drv;        /* +0x84 */
    u32 natv_minimized;  /* +0x88 */
    u32 natv_action_seq; /* +0x8c */
    u32 last_jpeg_bytes; /* +0x90 */
    u32 last_jpeg_q;     /* +0x94 */

    volatile u32 disc_cmpl_seq;  /* +0x98 */
    volatile u32 disc_cmpl_seen; /* +0x9c */
    volatile u32 open_seq;       /* +0xa0 */
    volatile u32 open_seen;      /* +0xa4 */
    volatile u32 search_seq;     /* +0xa8 */
    volatile u32 search_seen;    /* +0xac */
    volatile u32 notif_seq;      /* +0xb0 */
    volatile u32 notif_seen;     /* +0xb4 */
    volatile u16 cb_open_status; /* +0xb8 */
    volatile u16 cb_conn_id;     /* +0xba */
    volatile u16 cb_search_st;   /* +0xbc */
    volatile u16 cb_notif_len;   /* +0xbe */
    volatile u8  cand_valid;     /* +0xc0 */
    volatile u8  cached_valid;   /* +0xc1 */
    volatile u8  cand_bd[6];     /* +0xc2..+0xc7 */
    u8           cached_bd[6];   /* +0xc8..+0xcd */
    u8           pad_bd[2];      /* +0xce..+0xcf */
    volatile i32 cand_rssi;      /* +0xd0 */
    u32          pad_align0;     /* +0xd4 */
    u64          libobj_base;    /* +0xd8 */
    void        *fsys_fn[8];     /* +0xe0..+0x11f */
    char         cand_name[24];  /* +0x120..+0x137 */
    char         cached_name[24];/* +0x138..+0x14f */
    char         last_file[32];  /* +0x150..+0x16f */
    u64          rec_labels[2u * INSTAX_NLABELS]; /* +0x170..+0x1df (112 B) */

    u8           pad_to_hud[INSTAX_HUD_DATA_OFF - 0x1e0u];

    /* +0x0200..+0x023F: Lock-free HUD telemetry ('INST' v1, 64 B) */
    struct instax_hud_telemetry hud;

    /* +0x0240+: Config + RX notification staging (64 B) */
    instax_cfg_t cfg;
    u8           cb_notif_buf[64];
};
_Static_assert(__builtin_offsetof(struct instax_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct instax_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct instax_data, mmap_live)    == 0x4cu, "dw[19] mmap_live");
_Static_assert(__builtin_offsetof(struct instax_data, hud)          == INSTAX_HUD_DATA_OFF, "hud @ +0x0200");
_Static_assert(sizeof(struct instax_data) <= 4096u, "instax_data must fit in 4 KB control page");

/* Lazy anonymous mmap workspace (~6.8 MiB, allocated ONLY during active job, munmap'd on idle/Off/L38!) */
struct instax_scratch {
    u8               fsys_find_ctx[0xC30u]; /* Fsys_FindFirst memsets 0xC28 B — strictly off stack! */
    char             cfg_buf[1024];
    ix_jpg_dec_t     dec;
    ix_jpg_enc_t     enc;
    instax_tx_ctx_t  tx;
    u8               src_file[IX_MAX_SRC_FILE_BYTES];
    u8               rgb_buf[INSTAX_WIDE_W * INSTAX_WIDE_H * 3u];
    u8               out_jpg[INSTAX_WIDE_MAX_BYTES + 1024u];
};
#define IX_SCRATCH_MMAP_BYTES (((sizeof(struct instax_scratch)) + 4095ULL) & ~4095ULL)

/* Runtime BSA BLE Client API table (on worker stack — 0 mutable static globals!) */
struct instax_bsa_api {
    bsa_mgt_open_init_t   mgt_open_init;
    bsa_mgt_open_t        mgt_open;
    bsa_mgt_close_init_t  mgt_close_init;
    bsa_mgt_close_t       mgt_close;
    bsa_disc_start_init_t disc_start_init;
    bsa_disc_start_t      disc_start;
    bsa_disc_abort_init_t disc_abort_init;
    bsa_disc_abort_t      disc_abort;
    bsa_ble_reg_init_t    ble_reg_init;
    bsa_ble_reg_t         ble_reg;
    bsa_ble_dereg_init_t  ble_dereg_init;
    bsa_ble_dereg_t       ble_dereg;
    bsa_ble_open_init_t   ble_open_init;
    bsa_ble_open_t        ble_open;
    bsa_ble_close_init_t  ble_close_init;
    bsa_ble_close_t       ble_close;
    bsa_ble_search_init_t ble_search_init;
    bsa_ble_search_t      ble_search;
    bsa_ble_nreg_init_t   ble_nreg_init;
    bsa_ble_nreg_t        ble_nreg;
    bsa_ble_write_init_t  ble_write_init;
    bsa_ble_write_t       ble_write;
};

void *instax_worker_main(void *arg);

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used, visibility("hidden")))
#endif
static const volatile struct instax_hdr H = {
    INSTAX_MAGIC, INSTAX_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, INSTAX_NROWS, 0u, 0u,
    INSTAX_MAGIC, INSTAX_HUD_DATA_OFF
};
#define D() ((volatile struct instax_data *)(u64)H.data)

static inline i64 ix_sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

__attribute__((used))
void *memcpy(void *dst, const void *src, unsigned long n) {
    volatile u8 *d = (volatile u8 *)dst;
    const u8    *s = (const u8 *)src;
    for (unsigned long i = 0UL; i < n; i++) d[i] = s[i];
    return dst;
}

__attribute__((used))
void *memset(void *dst, int c, unsigned long n) {
    volatile u8 *d = (volatile u8 *)dst;
    for (unsigned long i = 0UL; i < n; i++) d[i] = (u8)c;
    return dst;
}

static void ix_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)ix_sc6(IX_NR_NANOSLEEP, (i64)(u64)&ts, 0L, 0L, 0L, 0L, 0L);
}

static void *ix_mmap_anon(u64 sz) {
    i64 p = ix_sc6(IX_NR_MMAP, 0L, (i64)sz, 3L /* PROT_RW */, 0x22L /* MAP_PRIVATE|ANON */, -1L, 0L);
    return (p >= 0 && (u64)p >= 0x10000ULL) ? (void *)(u64)p : (void *)0;
}

static void ix_munmap(void *p, u64 sz) {
    if (p) (void)ix_sc6(IX_NR_MUNMAP, (i64)(u64)p, (i64)sz, 0L, 0L, 0L, 0L);
}

static int ix_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) if (p[i] != exp[i]) return 0;
    return 1;
}

__attribute__((noinline))
static dlsym_t ix_get_dlsym(void) {
    if (H.base < 0x10000ULL) return (dlsym_t)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (dlsym_t)0;
    if (!ix_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (dlsym_t)0;
    return (dlsym_t)(H.base + APPFW_DLSYM);
}
#endif

static void ix_zero(void *dst, u32 n) {
    volatile u8 *p = (volatile u8 *)dst;
    for (u32 i = 0u; i < n; i++) p[i] = 0u;
}

static u32 ix_app_ch(char *dst, u32 pos, u32 cap, char c) {
    if (pos + 1u < cap) { dst[pos++] = c; dst[pos] = '\0'; }
    return pos;
}

static u32 ix_app_str(char *dst, u32 pos, u32 cap, const char *s) {
    if (!s) return pos;
    while (*s != '\0' && pos + 1u < cap) dst[pos++] = *s++;
    if (pos < cap) dst[pos] = '\0';
    return pos;
}

static u32 ix_app_u32(char *dst, u32 pos, u32 cap, u32 v) {
    char tmp[12];
    u32 n = 0u;
    if (v == 0u) tmp[n++] = '0';
    else { while (v > 0u && n < 11u) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } }
    while (n > 0u) pos = ix_app_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static const char *ix_zstr_nth(const char *tbl, u32 idx) {
    while (idx > 0u) { while (*tbl != '\0') tbl++; tbl++; idx--; }
    return tbl;
}

static int ix_strcmp_lex(const char *a, const char *b) {
    while (*a != '\0' && *a == *b) { a++; b++; }
    return (int)(u8)*a - (int)(u8)*b;
}

static u32 ix_alias_to_row(int alias) {
    for (u32 i = 0u; i < INSTAX_NROWS; i++) {
        if ((int)INSTAX_ALIASES[i] == alias) return i;
    }
    return INSTAX_NROWS;
}

static void ix_sync_hud(volatile struct instax_data *d) {
    if (!d) return;
    d->hud.magic        = INSTAX_MAGIC;
    d->hud.version      = INSTAX_VERSION;
    d->hud.state        = d->link_state;
    d->hud.mode         = d->active_mode;
    d->hud.model        = d->model_detected;
    d->hud.battery_pct  = d->battery_pct;
    d->hud.photos_left  = d->photos_left;
    d->hud.is_charging  = d->is_charging;
    d->hud.progress_pct = d->progress_pct;
    d->hud.prints_done  = d->prints_done;
    d->hud.last_err     = d->err;
    for (u32 i = 0u; i < 19u; i++) {
        char c = d->cached_valid ? d->cached_name[i] : '\0';
        d->hud.printer_name[i] = c;
        if (c == '\0') break;
    }
    d->hud.printer_name[19] = '\0';
}

static void ix_post_toast(volatile struct instax_data *d, u32 prio, u32 accent, const char *msg) {
#ifndef HOST_TEST
    if (!d || !msg) return;
    if (ux_post_toast(H.base, NATV_SRC_INSTAX_PRINT, prio, accent, 2400u, UX_TF_REPLACE_SRC, msg)) {
        d->toasts_posted++;
    }
#else
    (void)d; (void)prio; (void)accent; (void)msg;
#endif
}

static void ix_natv_publish(volatile struct instax_data *d, const char *line1, const char *line2, u32 accent) {
#ifndef HOST_TEST
    if (!d) return;
    volatile struct natv_bus *nb = natv_discover_bus((natv_u64)H.base);
    if (!nb) return;
    struct natv_card c;
    ix_zero(&c, (u32)sizeof(c));
    c.src_id   = NATV_SRC_INSTAX_PRINT;
    c.kind     = NATV_KIND_CARD_CENTER;
    c.accent   = accent;
    c.flags    = NATV_F_DISMISS_MENU;
    c.ttl_ms   = 5000u;
    c.prog_cur = d->progress_pct;
    c.prog_max = 100u;
    (void)ix_app_str(c.title, 0u, sizeof(c.title), "INSTAX BLE PRINT");
    if (line1) (void)ix_app_str(c.line1, 0u, sizeof(c.line1), line1);
    if (line2) (void)ix_app_str(c.line2, 0u, sizeof(c.line2), line2);
    char foot[44];
    u32 p = 0u;
    p = ix_app_str(foot, p, sizeof(foot), "BAT ");
    p = ix_app_u32(foot, p, sizeof(foot), d->battery_pct);
    p = ix_app_str(foot, p, sizeof(foot), "%  FILM ");
    p = ix_app_u32(foot, p, sizeof(foot), d->photos_left);
    p = ix_app_str(foot, p, sizeof(foot), "/10  ");
    p = ix_app_u32(foot, p, sizeof(foot), d->progress_pct);
    (void)ix_app_ch(foot, p, sizeof(foot), '%');
    (void)ix_app_str(c.line3, 0u, sizeof(c.line3), foot);
    (void)ix_app_str(c.hints, 0u, sizeof(c.hints), "MENU CLOSE");
    (void)natv_publish_card(nb, &c);
#else
    (void)d; (void)line1; (void)line2; (void)accent;
#endif
}

static void ix_natv_clear(volatile struct instax_data *d) {
#ifndef HOST_TEST
    (void)d;
    volatile struct natv_bus *nb = natv_discover_bus((natv_u64)H.base);
    if (!nb) return;
    (void)natv_clear_card(nb, NATV_SRC_INSTAX_PRINT);
    (void)natv_clear_pill(nb, NATV_SRC_INSTAX_PRINT);
#else
    (void)d;
#endif
}

/* =========================================================================
 * Broadcom BSA Callbacks (Zero Heap, Zero Blocking, Atomic Seq Handoff)
 * ========================================================================= */
static void instax_mgt_cb(u32 evt, void *p_data) { (void)evt; (void)p_data; }

static void instax_disc_cb(u32 evt, void *p_data) {
    volatile struct instax_data *d = D();
    if (!d) return;
    if (evt == INSTAX_BSA_DISC_NEW_EVT && p_data) {
        const instax_bsa_disc_new_msg_t *m = (const instax_bsa_disc_new_msg_t *)p_data;
        char matched_nm[24];
        if (instax_is_printer_adv(m->name, m->eir_data, 240u, matched_nm, sizeof(matched_nm))) {
            if (!d->cand_valid || m->rssi > d->cand_rssi) {
                for (u32 i = 0u; i < 6u; i++) d->cand_bd[i] = m->bd_addr[i];
                for (u32 i = 0u; i < 24u; i++) d->cand_name[i] = matched_nm[i];
                d->cand_rssi = m->rssi;
                __atomic_store_n(&d->cand_valid, 1u, __ATOMIC_RELEASE);
            }
        }
    } else if (evt == INSTAX_BSA_DISC_CMPL_EVT) {
        __atomic_add_fetch(&d->disc_cmpl_seq, 1u, __ATOMIC_RELEASE);
    }
}

static void instax_ble_cl_cb(u32 evt, void *p_data) {
    volatile struct instax_data *d = D();
    if (!d) return;
    if (evt == INSTAX_BSA_BLE_CL_OPEN_EVT && p_data) {
        const instax_bsa_ble_cl_open_msg_t *m = (const instax_bsa_ble_cl_open_msg_t *)p_data;
        d->cb_open_status = m->status;
        d->cb_conn_id     = m->conn_id;
        __atomic_add_fetch(&d->open_seq, 1u, __ATOMIC_RELEASE);
    } else if (evt == INSTAX_BSA_BLE_CL_CLOSE_EVT) {
        d->ble_connected = 0u;
    } else if (evt == INSTAX_BSA_BLE_CL_SEARCH_CMPL_EVT && p_data) {
        const instax_bsa_ble_cl_search_cmpl_msg_t *m = (const instax_bsa_ble_cl_search_cmpl_msg_t *)p_data;
        d->cb_search_st = m->status;
        __atomic_add_fetch(&d->search_seq, 1u, __ATOMIC_RELEASE);
    } else if (evt == INSTAX_BSA_BLE_CL_NOTIF_EVT && p_data) {
        const instax_bsa_ble_cl_notif_msg_t *m = (const instax_bsa_ble_cl_notif_msg_t *)p_data;
        u16 n = (m->len <= 64u) ? m->len : 64u;
        for (u16 i = 0u; i < n; i++) d->cb_notif_buf[i] = m->value[i];
        d->cb_notif_len = n;
        __atomic_add_fetch(&d->notif_seq, 1u, __ATOMIC_RELEASE);
    }
}

#ifndef HOST_TEST
/* Runtime label setup via libObj.so mktext (same proven pattern as bt_a2dp_mon_block.c) */
static u64 ix_find_libobj_base(void) {
    static const char s_maps[] = "/proc/self/maps";
    i64 fd = ix_sc6(IX_NR_OPENAT, IX_AT_FDCWD, (i64)(u64)s_maps, 0L, 0L, 0L, 0L);
    if (fd < 0) return 0ULL;
    char buf[512];
    char line[256];
    u32 lp = 0u;
    u64 found = 0ULL;
    for (;;) {
        i64 rd = ix_sc6(IX_NR_READ, fd, (i64)(u64)buf, (i64)sizeof(buf), 0L, 0L, 0L);
        if (rd <= 0) break;
        for (i64 i = 0; i < rd; i++) {
            char c = buf[i];
            if (c == '\n') {
                line[lp] = '\0';
                for (u32 k = 0u; k + 9u <= lp; k++) {
                    if (line[k]=='l' && line[k+1]=='i' && line[k+2]=='b' && line[k+3]=='O' &&
                        line[k+4]=='b' && line[k+5]=='j' && line[k+6]=='.' && line[k+7]=='s' && line[k+8]=='o') {
                        /* Check offset == 00000000 (first mapping) */
                        u64 addr = 0ULL;
                        u32 j = 0u;
                        while (j < lp && line[j] != '-') {
                            int nib = instax_hex_nib(line[j++]);
                            if (nib < 0) { addr = 0ULL; break; }
                            addr = (addr << 4) | (u64)nib;
                        }
                        if (addr >= 0x10000ULL && found == 0ULL) found = addr;
                        break;
                    }
                }
                lp = 0u;
                if (found) break;
            } else if (lp + 1u < sizeof(line)) {
                line[lp++] = c;
            }
        }
        if (found) break;
    }
    (void)ix_sc6(IX_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    return found;
}

static u32 ix_label_init_once(volatile struct instax_data *d) {
    static const char s_pm[] = "/proc/self/mem";
    u64 lb = d->libobj_base;
    if (!lb) { lb = ix_find_libobj_base(); d->libobj_base = lb; }
    if (!lb) return 0u;
    if (!ix_prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) || !ix_prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 4u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 0u;

    mktext_t mkt = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[INSTAX_NLABELS];
    for (u32 i = 0u; i < INSTAX_NLABELS; i++) {
        u32 ca = *(const volatile u32 *)(H.base + INSTAX_LABELS[i].va_a);
        if (!(ca == INSTAX_LABELS[i].exp_a || (ca >> 24u) == 1u)) return 4u;
        if (INSTAX_LABELS[i].va_b) {
            u32 cb = *(const volatile u32 *)(H.base + INSTAX_LABELS[i].va_b);
            if (!(cb == INSTAX_LABELS[i].exp_b || (cb >> 24u) == 1u)) return 4u;
        }
        int tid = mkt((void *)table, INSTAX_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (tid == -1 || ((u32)tid >> 24u) != 1u) return 3u;
        ids[i] = (u32)tid;
    }
    i64 fd = ix_sc6(IX_NR_OPENAT, IX_AT_FDCWD, (i64)(u64)s_pm, 2L, 0L, 0L, 0L);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < INSTAX_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (ix_sc6(IX_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + INSTAX_LABELS[i].va_a), 0L, 0L) != 4) { code = 5u; break; }
        if (INSTAX_LABELS[i].va_b) {
            if (ix_sc6(IX_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + INSTAX_LABELS[i].va_b), 0L, 0L) != 4) { code = 5u; break; }
        }
    }
    (void)ix_sc6(IX_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void ix_ensure_labels(volatile struct instax_data *d) {
    if (!d) return;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &exp, 0xFFu, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 res = ix_label_init_once(d);
    __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
}

static int ix_resolve_bsa_api(struct instax_bsa_api *api, volatile struct instax_data *d) {
    ix_zero(api, (u32)sizeof(*api));
    dlsym_t sym = ix_get_dlsym();
    if (!sym) { d->err = INSTAX_ERR_NO_DLSYM; return 0; }
    dlopen_t dlo = (dlopen_t)sym((void *)0, "dlopen");
    void *h = (void *)0;
    if (dlo) {
        h = dlo("libbsa.so", 5);
        if (!h) h = dlo("/lib/libbsa.so", 1);
        if (!h) h = dlo("/usr/lib/libbsa.so", 1);
    }
    if (!h) { d->err = INSTAX_ERR_NO_LIBBSA; return 0; }

    static const char syms_z[] =
        "BSA_MgtOpenInit\0"          "BSA_MgtOpen\0"
        "BSA_MgtCloseInit\0"         "BSA_MgtClose\0"
        "BSA_DiscStartInit\0"        "BSA_DiscStart\0"
        "BSA_DiscAbortInit\0"        "BSA_DiscAbort\0"
        "BSA_BleClAppRegisterInit\0" "BSA_BleClAppRegister\0"
        "BSA_BleClAppDeregisterInit\0" "BSA_BleClAppDeregister\0"
        "BSA_BleClConnectInit\0"     "BSA_BleClConnect\0"
        "BSA_BleClCloseInit\0"       "BSA_BleClClose\0"
        "BSA_BleClSearchInit\0"      "BSA_BleClSearch\0"
        "BSA_BleClNotifRegisterInit\0" "BSA_BleClNotifRegister\0"
        "BSA_BleClWriteInit\0"       "BSA_BleClWrite\0";
    void **slots = (void **)api;
    for (u32 i = 0u; i < 22u; i++) {
        void *p = sym(h, ix_zstr_nth(syms_z, i));
        if (!p) { d->err = INSTAX_ERR_BSA_SYM; return 0; }
        slots[i] = p;
    }
    return 1;
}

/* Strict 0-NAND libInfraFsys.so SD Card Resolver + Latest Photo (.JPG/.ARW) Reader */
static void ix_fsys_init(volatile struct instax_data *d) {
    if (d->fsys_inited) return;
    static const char syms_z[] =
        "Fsys_GetMountDrives\0" "Fsys_GetDriveLetter\0" "Fsys_FindFirst\0"
        "Fsys_FindNext\0"       "Fsys_Open\0"           "Fsys_Close\0"
        "Fsys_Read\0"           "Fsys_Seek\0";
    static const u32 plt_offs[8] = {
        0u, 0x0165d660u, 0x0165d610u, 0x0165f550u,
        0x0165e3f0u, 0x0165fa20u, 0x0165dcc0u, 0x0165e460u
    };
    dlsym_t dl = ix_get_dlsym();
    if (dl) {
        for (u32 i = 0u; i < 8u; i++) d->fsys_fn[i] = dl((void *)0, ix_zstr_nth(syms_z, i));
        for (u32 i = 1u; i < 8u; i++) {
            if (!d->fsys_fn[i] && *(const volatile u32 *)(H.base + (u64)plt_offs[i] + 12ULL) == 0xD61F0220u) {
                d->fsys_fn[i] = (void *)(H.base + (u64)plt_offs[i]);
            }
        }
    }
    d->fsys_avail  = (d->fsys_fn[1] && d->fsys_fn[2] && d->fsys_fn[3] &&
                      d->fsys_fn[4] && d->fsys_fn[5] && d->fsys_fn[6] && d->fsys_fn[7]) ? 1u : 0u;
    d->fsys_inited = 1u;
}

static char ix_fsys_validate_drv(int raw_drv, u32 mask, int use_mask) {
    if (raw_drv >= 'a' && raw_drv <= 'z') raw_drv -= 32;
    if (raw_drv < 'A' || raw_drv > 'Z') return '\0';
    if (use_mask && ((mask & (1u << (u32)(raw_drv - 'A'))) == 0u)) return '\0';
    return (char)raw_drv;
}

static char ix_resolve_sd_drv(volatile struct instax_data *d) {
    ix_fsys_init(d);
    if (!d->fsys_avail) return '\0';
    static const char devs[11][16] = {
        "/nondev/rm2", "/nondev/rm1", "/dev/mmcaa", "/dev/mmca", "/dev/mmcab",
        "/dev/mmcba", "/dev/mmcb", "/dev/mmcca", "/dev/mmcc", "/dev/mssdadp0", "/dev/mssdadp1"
    };
    int have_mask = (d->fsys_fn[0] != (void *)0) ? 1 : 0;
    u32 mask = have_mask ? ((u32 (*)(void))d->fsys_fn[0])() : 0u;
    int (*gdl)(const char *) = (int (*)(const char *))d->fsys_fn[1];
    char drv = '\0';
    for (u32 i = 0u; i < 11u; i++) {
        drv = ix_fsys_validate_drv(gdl(devs[i]), mask, have_mask);
        if (drv != '\0') break;
    }
    if (drv == '\0' && H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        int slot_chk = (have_mask && mask != 0u) ? 1 : 0;
        for (u32 s = 0u; s < 3u; s++) {
            const volatile u8 *sl = (const volatile u8 *)(H.base + 0x07E5D0F8ULL + (u64)s * 0x70ULL);
            u32 mtype = *(const volatile u32 *)(sl + 0x1cu);
            if (mtype != 3u && mtype != 9u) continue;
            drv = ix_fsys_validate_drv((int)sl[0x19u], mask, slot_chk);
            if (drv != '\0') break;
        }
    }
    d->fsys_drv = (u32)(u8)drv;
    return drv;
}

static int ix_ends_ci4(const char *s, const char ext[4]) {
    u32 n = 0u;
    while (s[n] != '\0') n++;
    if (n < 5u) return 0;
    for (u32 i = 0u; i < 4u; i++) {
        char c = s[n - 4u + i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        if (c != ext[i]) return 0;
    }
    return 1;
}

static void ix_load_sd_cfg(volatile struct instax_data *d, struct instax_scratch *sc, char drv) {
    instax_cfg_default((instax_cfg_t *)&d->cfg);
    if (drv == '\0' || !d->fsys_avail) return;
    char pth[64];
    u32 p = ix_app_ch(pth, 0u, sizeof(pth), drv);
    (void)ix_app_str(pth, p, sizeof(pth), ":/PRIVATE/CINEMALAB/INSTAX.CFG");
    void *fh = (void *)0;
    if (((int (*)(const char *, void **, u32))d->fsys_fn[4])(pth, &fh, IX_FSYS_O_RDONLY) != 0 || !fh) return;
    int rd = ((int (*)(void *, void *, int))d->fsys_fn[6])(fh, sc->cfg_buf, (int)sizeof(sc->cfg_buf) - 1);
    (void)((int (*)(void *))d->fsys_fn[5])(fh);
    if (rd > 0) {
        sc->cfg_buf[rd] = '\0';
        (void)instax_parse_cfg(sc->cfg_buf, (u32)rd, (instax_cfg_t *)&d->cfg);
        if (d->cfg.has_mac && !d->cached_valid) {
            for (u32 i = 0u; i < 6u; i++) d->cached_bd[i] = d->cfg.mac[i];
            (void)ix_app_str((char *)d->cached_name, 0u, sizeof(d->cached_name), "INSTAX-CFG");
            d->cached_valid = 1u;
        }
    }
}

/* Read newest .JPG (preferring JPG over ARW, or ARW embedded preview) from <drv>:/DCIM/ */
static u32 ix_read_latest_photo(volatile struct instax_data *d, struct instax_scratch *sc, char drv) {
    if (drv == '\0' || !d->fsys_avail) { d->err = INSTAX_ERR_NO_SD_CARD; return 0u; }
    char pat[96], best_dir[48], best_file[48];
    best_dir[0] = '\0'; best_file[0] = '\0';

    u32 p = ix_app_ch(pat, 0u, sizeof(pat), drv);
    (void)ix_app_str(pat, p, sizeof(pat), ":/DCIM/*");
    u8 *fctx = sc->fsys_find_ctx;
    if (((int (*)(const char *, u8, void *))d->fsys_fn[2])(pat, IX_FSYS_ATTR_ALL, fctx) == 0) {
        for (u32 g = 0u; g < 256u; g++) {
            const char *nm = *(const char * const *)(const void *)(fctx + 0x00u);
            u8 is_dir = ((fctx[0x26u] & 0x10u) != 0u) ? 1u : 0u;
            if (is_dir && nm && nm[0] >= '1' && nm[0] <= '9') {
                if (best_dir[0] == '\0' || ix_strcmp_lex(nm, best_dir) > 0) {
                    (void)ix_app_str(best_dir, 0u, sizeof(best_dir), nm);
                }
            }
            if (((int (*)(void *))d->fsys_fn[3])(fctx) != 0) break;
        }
    }
    if (best_dir[0] == '\0') { d->err = INSTAX_ERR_NO_PHOTO; return 0u; }

    p = ix_app_ch(pat, 0u, sizeof(pat), drv);
    p = ix_app_str(pat, p, sizeof(pat), ":/DCIM/");
    p = ix_app_str(pat, p, sizeof(pat), best_dir);
    (void)ix_app_str(pat, p, sizeof(pat), "/*");
    if (((int (*)(const char *, u8, void *))d->fsys_fn[2])(pat, IX_FSYS_ATTR_ALL, fctx) == 0) {
        for (u32 g = 0u; g < 4096u; g++) {
            const char *nm = *(const char * const *)(const void *)(fctx + 0x00u);
            u8 is_dir = ((fctx[0x26u] & 0x10u) != 0u) ? 1u : 0u;
            if (!is_dir && nm && (ix_ends_ci4(nm, ".JPG") || ix_ends_ci4(nm, ".ARW"))) {
                if (best_file[0] == '\0' || ix_strcmp_lex(nm, best_file) > 0) {
                    (void)ix_app_str(best_file, 0u, sizeof(best_file), nm);
                }
            }
            if (((int (*)(void *))d->fsys_fn[3])(fctx) != 0) break;
        }
    }
    if (best_file[0] == '\0') { d->err = INSTAX_ERR_NO_PHOTO; return 0u; }

    p = ix_app_ch(pat, 0u, sizeof(pat), drv);
    p = ix_app_str(pat, p, sizeof(pat), ":/DCIM/");
    p = ix_app_str(pat, p, sizeof(pat), best_dir);
    p = ix_app_ch(pat, p, sizeof(pat), '/');
    (void)ix_app_str(pat, p, sizeof(pat), best_file);
    (void)ix_app_str((char *)d->last_file, 0u, sizeof(d->last_file), best_file);

    void *fh = (void *)0;
    if (((int (*)(const char *, void **, u32))d->fsys_fn[4])(pat, &fh, IX_FSYS_O_RDONLY) != 0 || !fh) {
        d->err = INSTAX_ERR_NO_PHOTO;
        return 0u;
    }
    u32 total = 0u;
    while (total < IX_MAX_SRC_FILE_BYTES) {
        u32 want = IX_MAX_SRC_FILE_BYTES - total;
        if (want > IX_FSYS_CHUNK_MAX) want = IX_FSYS_CHUNK_MAX;
        int rd = ((int (*)(void *, void *, int))d->fsys_fn[6])(fh, &sc->src_file[total], (int)want);
        if (rd <= 0) break;
        total += (u32)rd;
    }
    (void)((int (*)(void *))d->fsys_fn[5])(fh);
    if (total < 64u) { d->err = INSTAX_ERR_NO_PHOTO; return 0u; }
    return total;
}
#endif

/* =========================================================================
 * Broadcom BSA BLE GATT Client Operations (Connect / Search / Notify / Write)
 * ========================================================================= */
static int ix_bsa_bringup(const struct instax_bsa_api *api, volatile struct instax_data *d) {
    if (d->bsa_ready) return 1;
    d->link_state = INSTAX_STATE_INIT;
    ix_sync_hud(d);

    instax_bsa_mgt_open_t mo;
    ix_zero(&mo, (u32)sizeof(mo));
    api->mgt_open_init(&mo);
    (void)ix_app_str(mo.uipc_path, 0u, sizeof(mo.uipc_path), "/tmp_bt/");
    mo.callback = instax_mgt_cb;
    int st = api->mgt_open(&mo);
    if (st == INSTAX_BSA_SUCCESS) d->mgt_owned = 1u;
    else if (st == INSTAX_BSA_ALREADY_CONNECTED) d->mgt_owned = 0u;
    else { d->err = INSTAX_ERR_MGT_OPEN; d->link_state = INSTAX_STATE_ERROR; return 0; }

    instax_bsa_ble_cl_reg_t rg;
    ix_zero(&rg, (u32)sizeof(rg));
    api->ble_reg_init(&rg);
    instax_fill_uuid16(&rg.uuid, 0xA7C2u);
    rg.p_cback = instax_ble_cl_cb;
    if (api->ble_reg(&rg) != INSTAX_BSA_SUCCESS) {
        d->err = INSTAX_ERR_BLE_REG; d->link_state = INSTAX_STATE_ERROR; return 0;
    }
    d->client_if = rg.client_if;
    d->bsa_ready = 1u;
    return 1;
}

static void ix_ble_disconnect(const struct instax_bsa_api *api, volatile struct instax_data *d) {
    if (!d->ble_connected) return;
    instax_bsa_ble_cl_close_t cl;
    ix_zero(&cl, (u32)sizeof(cl));
    api->ble_close_init(&cl);
    cl.conn_id = (u16)d->conn_id;
    (void)api->ble_close(&cl);
    d->ble_connected = 0u;
}

static void ix_bsa_teardown(const struct instax_bsa_api *api, volatile struct instax_data *d) {
    if (!d->bsa_ready) return;
    ix_ble_disconnect(api, d);
    instax_bsa_ble_cl_dereg_t dr;
    ix_zero(&dr, (u32)sizeof(dr));
    api->ble_dereg_init(&dr);
    dr.client_if = (u8)d->client_if;
    (void)api->ble_dereg(&dr);
    if (d->mgt_owned) {
        instax_bsa_mgt_close_t mc;
        ix_zero(&mc, (u32)sizeof(mc));
        api->mgt_close_init(&mc);
        (void)api->mgt_close(&mc);
        d->mgt_owned = 0u;
    }
    d->bsa_ready = 0u;
}

static int ix_ble_scan_printer(const struct instax_bsa_api *api, volatile struct instax_data *d) {
    d->link_state     = INSTAX_STATE_SCANNING;
    d->cand_valid     = 0u;
    d->cand_rssi      = -128;
    d->disc_cmpl_seen = __atomic_load_n(&d->disc_cmpl_seq, __ATOMIC_ACQUIRE);
    ix_sync_hud(d);
    ix_natv_publish(d, "SCANNING FOR INSTAX PRINTER...", "TURN ON MINI/SQUARE/WIDE LINK", NATV_ACCENT_CYAN);

    instax_bsa_disc_start_t ds;
    ix_zero(&ds, (u32)sizeof(ds));
    api->disc_start_init(&ds);
    ds.duration    = 8u;
    ds.p_cback     = instax_disc_cb;
    ds.device_type = INSTAX_BSA_DISC_DEV_TYPE_BLE;
    if (api->disc_start(&ds) != INSTAX_BSA_SUCCESS) {
        d->err = INSTAX_ERR_DISC_START; d->link_state = INSTAX_STATE_ERROR; return 0;
    }

    for (u32 i = 0u; i < 450u; i++) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE) == INSTAX_MODE_OFF) {
            instax_bsa_disc_abort_t da;
            ix_zero(&da, (u32)sizeof(da));
            api->disc_abort_init(&da);
            (void)api->disc_abort(&da);
            return 0;
        }
        if (__atomic_load_n(&d->cand_valid, __ATOMIC_ACQUIRE) != 0u && i >= 60u) {
            instax_bsa_disc_abort_t da;
            ix_zero(&da, (u32)sizeof(da));
            api->disc_abort_init(&da);
            (void)api->disc_abort(&da);
            break;
        }
        if (__atomic_load_n(&d->disc_cmpl_seq, __ATOMIC_ACQUIRE) != d->disc_cmpl_seen) break;
        ix_sleep_ms(20u);
    }

    if (!__atomic_load_n(&d->cand_valid, __ATOMIC_ACQUIRE)) {
        d->err = INSTAX_ERR_NO_PRINTER; d->link_state = INSTAX_STATE_ERROR;
        ix_natv_publish(d, "NO INSTAX PRINTER FOUND", "POWER ON PRINTER & RETRY", NATV_ACCENT_GOLD);
        return 0;
    }
    for (u32 i = 0u; i < 6u; i++) d->cached_bd[i] = d->cand_bd[i];
    for (u32 i = 0u; i < 24u; i++) d->cached_name[i] = d->cand_name[i];
    d->cached_valid = 1u;
    return 1;
}

static void ix_fill_char_id(instax_ble_char_id_t *cid, u8 char_b12) {
    ix_zero(cid, (u32)sizeof(*cid));
    instax_fill_uuid128(&cid->srvc_id.id.uuid, 0x82u);
    cid->srvc_id.is_primary = 1u;
    instax_fill_uuid128(&cid->char_id.uuid, char_b12);
}

static int ix_ble_send_packet_and_wait(
    const struct instax_bsa_api *api, volatile struct instax_data *d,
    const u8 *pkt, u32 pkt_len, u32 att_slice, instax_resp_t *out_resp
) {
    if (!d->ble_connected || pkt_len < 7u) return 0;
    u32 prev_seq = __atomic_load_n(&d->notif_seq, __ATOMIC_ACQUIRE);

    instax_bsa_ble_cl_write_t wr;
    u32 off = 0u;
    if (att_slice < 20u || att_slice > INSTAX_BSA_BLE_CL_WRITE_MAX_VAL) att_slice = INSTAX_BSA_DEFAULT_ATT_SLICE;
    while (off < pkt_len) {
        u32 n = pkt_len - off;
        if (n > att_slice) n = att_slice;
        ix_zero(&wr, (u32)sizeof(wr));
        api->ble_write_init(&wr);
        wr.conn_id    = (u16)d->conn_id;
        ix_fill_char_id(&wr.char_id, 0x83u); /* Write char 70954783-... */
        wr.write_type = INSTAX_BSA_GATT_WRITE_NO_RSP;
        wr.len        = (u16)n;
        wr.offset     = 0u;
        wr.descr      = 0u;
        for (u32 i = 0u; i < n; i++) wr.value[i] = pkt[off + i];
        if (api->ble_write(&wr) != INSTAX_BSA_SUCCESS) {
            d->err = INSTAX_ERR_BLE_WRITE;
            return 0;
        }
        off += n;
        if (off < pkt_len) ix_sleep_ms(6u);
    }
    d->packets_sent++;

    for (u32 t = 0u; t < 200u; t++) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
        if (__atomic_load_n(&d->notif_seq, __ATOMIC_ACQUIRE) != prev_seq) {
            u16 rlen = d->cb_notif_len;
            u8 tmp[64];
            for (u16 i = 0u; i < rlen && i < 64u; i++) tmp[i] = d->cb_notif_buf[i];
            if (out_resp) (void)instax_parse_response(tmp, (u32)rlen, out_resp);
            return 1;
        }
        ix_sleep_ms(15u);
    }
    d->err = INSTAX_ERR_ACK_TIMEOUT;
    return 0;
}

static int ix_ble_connect_and_query(const struct instax_bsa_api *api, volatile struct instax_data *d) {
    if (!d->cached_valid) return 0;
    if (!d->ble_connected) {
        d->link_state = INSTAX_STATE_CONNECTING;
        d->open_seen  = __atomic_load_n(&d->open_seq, __ATOMIC_ACQUIRE);
        ix_sync_hud(d);

        instax_bsa_ble_cl_open_t op;
        ix_zero(&op, (u32)sizeof(op));
        api->ble_open_init(&op);
        op.client_if = (u8)d->client_if;
        for (u32 i = 0u; i < 6u; i++) op.bd_addr[i] = d->cached_bd[i];
        op.is_direct = 1u;
        if (api->ble_open(&op) != INSTAX_BSA_SUCCESS) {
            d->err = INSTAX_ERR_BLE_CONN; d->link_state = INSTAX_STATE_ERROR; return 0;
        }
        int opened = 0;
        for (u32 i = 0u; i < 300u; i++) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
            if (__atomic_load_n(&d->open_seq, __ATOMIC_ACQUIRE) != d->open_seen) {
                if (d->cb_open_status == 0u) {
                    d->conn_id = d->cb_conn_id;
                    d->ble_connected = 1u;
                    opened = 1;
                }
                break;
            }
            ix_sleep_ms(20u);
        }
        if (!opened) { d->err = INSTAX_ERR_BLE_CONN; d->link_state = INSTAX_STATE_ERROR; return 0; }

        /* Discover Instax primary service 70954782-... */
        d->link_state  = INSTAX_STATE_DISCOVERING;
        d->search_seen = __atomic_load_n(&d->search_seq, __ATOMIC_ACQUIRE);
        instax_bsa_ble_cl_search_t sr;
        ix_zero(&sr, (u32)sizeof(sr));
        api->ble_search_init(&sr);
        sr.conn_id = (u16)d->conn_id;
        instax_fill_uuid128(&sr.uuid, 0x82u);
        (void)api->ble_search(&sr);
        for (u32 i = 0u; i < 150u; i++) {
            if (__atomic_load_n(&d->search_seq, __ATOMIC_ACQUIRE) != d->search_seen) break;
            ix_sleep_ms(20u);
        }

        /* Register notify callback & write CCCD 0x2902 = {0x01, 0x00} on 70954784-... */
        instax_bsa_ble_cl_notifreg_t nr;
        ix_zero(&nr, (u32)sizeof(nr));
        api->ble_nreg_init(&nr);
        nr.client_if = (u8)d->client_if;
        for (u32 i = 0u; i < 6u; i++) nr.bd_addr[i] = d->cached_bd[i];
        ix_fill_char_id(&nr.notif_id, 0x84u);
        (void)api->ble_nreg(&nr);

        instax_bsa_ble_cl_write_t cccd;
        ix_zero(&cccd, (u32)sizeof(cccd));
        api->ble_write_init(&cccd);
        cccd.conn_id    = (u16)d->conn_id;
        ix_fill_char_id(&cccd.descr_id.char_id, 0x84u);
        instax_fill_uuid16(&cccd.descr_id.descr_id.uuid, 0x2902u);
        cccd.write_type = INSTAX_BSA_GATT_WRITE_RSP;
        cccd.len        = 2u;
        cccd.value[0]   = 0x01u;
        cccd.value[1]   = 0x00u;
        cccd.descr      = 1u;
        (void)api->ble_write(&cccd);
        ix_sleep_ms(60u);
    }

    /* Query Printer Model (Image Support), Battery %, and Film Sheets Remaining */
    u8 pkt[16];
    instax_resp_t r;
    for (u8 info = 0u; info < 3u; info++) {
        u32 n = instax_build_packet(INSTAX_OP_INFO_G, INSTAX_OP_SUPPORT_INFO, &info, 1u, pkt, sizeof(pkt));
        if (ix_ble_send_packet_and_wait(api, d, pkt, n, d->cfg.att_slice, &r) && r.valid) {
            if (info == INSTAX_INFO_IMAGE_SUPPORT && r.detected_model != 0u) d->model_detected = r.detected_model;
            else if (info == INSTAX_INFO_BATTERY) d->battery_pct = r.battery_pct;
            else if (info == INSTAX_INFO_PRINTER_FUNC) {
                d->photos_left = r.photos_left;
                d->is_charging = r.is_charging;
            }
        }
    }
    d->link_state = INSTAX_STATE_READY;
    ix_sync_hud(d);
    return 1;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6worker"), used, noinline))
#endif
void *instax_worker_main(void *arg) {
    (void)arg;
    volatile struct instax_data *d = D();
    if (!d) return (void *)0;
    __atomic_store_n(&d->worker_state, IX_WORKER_RUNNING, __ATOMIC_RELEASE);

    struct instax_bsa_api api;
    struct instax_scratch *sc = (struct instax_scratch *)0;
    int bsa_ok = 0;
#ifndef HOST_TEST
    bsa_ok = ix_resolve_bsa_api(&api, d);
    sc = (struct instax_scratch *)ix_mmap_anon(IX_SCRATCH_MMAP_BYTES);
#endif
    if (!sc) {
        d->err = INSTAX_ERR_MMAP; d->link_state = INSTAX_STATE_ERROR;
        goto exit_worker;
    }
    d->mmap_live = 1u;

    if (!bsa_ok || !ix_bsa_bringup(&api, d)) goto exit_worker;

    while (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
        u32 mode = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);
        if (mode == INSTAX_MODE_OFF) break;

        u32 rseq = __atomic_load_n(&d->req_seq, __ATOMIC_ACQUIRE);
        if (rseq == d->req_seen) { ix_sleep_ms(60u); continue; }
        d->req_seen     = rseq;
        d->active_mode  = mode;
        d->err          = INSTAX_ERR_NONE;
        d->progress_pct = 0u;

#ifndef HOST_TEST
        char drv = ix_resolve_sd_drv(d);
        ix_load_sd_cfg(d, sc, drv);
#else
        char drv = 'A';
#endif

        if (mode == INSTAX_MODE_SCAN_PAIR) {
            ix_ble_disconnect(&api, d);
            if (ix_ble_scan_printer(&api, d) && ix_ble_connect_and_query(&api, d)) {
                ix_natv_publish(d, (const char *)d->cached_name, "PAIRED & READY TO PRINT", NATV_ACCENT_TEAL);
                ix_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, "INSTAX \xc2\xb7 PAIRED & READY");
            }
            ix_sync_hud(d);
            continue;
        }

        /* Print Latest (Mini / Square / Wide) or Dry-Run Test (0 Film) */
        if (!d->cached_valid) {
            if (!ix_ble_scan_printer(&api, d)) { ix_sync_hud(d); continue; }
        }
        if (!ix_ble_connect_and_query(&api, d)) { ix_sync_hud(d); continue; }

        u32 target_model = d->model_detected;
        if (mode == INSTAX_MODE_PRINT_MINI)        target_model = INSTAX_MODEL_MINI;
        else if (mode == INSTAX_MODE_PRINT_SQUARE) target_model = INSTAX_MODEL_SQUARE;
        else if (mode == INSTAX_MODE_PRINT_WIDE)   target_model = INSTAX_MODEL_WIDE;
        else if (target_model == INSTAX_MODEL_AUTO) {
            target_model = (d->cfg.model_pref != INSTAX_MODEL_AUTO) ? d->cfg.model_pref : INSTAX_MODEL_MINI;
        }
        u32 dry_run = (mode == INSTAX_MODE_DRY_RUN || d->cfg.dry_run != 0u) ? 1u : 0u;

        if (!dry_run && d->photos_left == 0u && d->model_detected != 0u) {
            d->err = INSTAX_ERR_NO_FILM; d->link_state = INSTAX_STATE_ERROR;
            ix_natv_publish(d, "OUT OF INSTAX FILM", "LOAD FRESH PACK & RETRY", NATV_ACCENT_GOLD);
            ix_sync_hud(d);
            continue;
        }

        d->link_state = INSTAX_STATE_PREPARING;
        ix_sync_hud(d);
        ix_natv_publish(d, "PREPARING PHOTO...", "RESIZING JPEG FOR INSTAX", NATV_ACCENT_CYAN);

        u32 src_len = 0u;
#ifndef HOST_TEST
        src_len = ix_read_latest_photo(d, sc, drv);
#endif
        if (src_len == 0u) {
            d->link_state = INSTAX_STATE_ERROR;
            ix_natv_publish(d, "NO PHOTO FOUND ON SD", "SHOOT A PHOTO IN DCIM FIRST", NATV_ACCENT_GOLD);
            ix_sync_hud(d);
            continue;
        }

        u32 q_used = 0u;
        u32 jpg_len = instax_prepare_print_jpeg(
            sc->src_file, src_len, target_model, d->cfg.rotate_mode,
            sc->rgb_buf, (u32)sizeof(sc->rgb_buf),
            sc->out_jpg, (u32)sizeof(sc->out_jpg),
            &sc->dec, &sc->enc, &q_used
        );
        if (jpg_len == 0u) {
            d->err = INSTAX_ERR_JPEG_ENCODE; d->link_state = INSTAX_STATE_ERROR;
            ix_natv_publish(d, "JPEG PREPARE FAILED", "NEED BASELINE JPG OR ARW", NATV_ACCENT_GOLD);
            ix_sync_hud(d);
            continue;
        }
        d->last_jpeg_bytes = jpg_len;
        d->last_jpeg_q     = q_used;

        instax_model_spec_t sp = instax_model_spec(target_model);
        if (!instax_tx_init(&sc->tx, sc->out_jpg, jpg_len, sp.chunk_size, dry_run, d->cfg.att_slice)) {
            d->err = INSTAX_ERR_BLE_WRITE; d->link_state = INSTAX_STATE_ERROR;
            ix_sync_hud(d);
            continue;
        }

        d->link_state = INSTAX_STATE_SENDING;
        int tx_ok = 1;
        for (;;) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
                __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE) == INSTAX_MODE_OFF) {
                tx_ok = 0; break;
            }
            if (sc->tx.phase == INSTAX_TX_PHASE_PRINT) d->link_state = INSTAX_STATE_PRINTING;
            d->progress_pct = instax_tx_progress_pct(&sc->tx);
            ix_sync_hud(d);
            if ((sc->tx.cur_chunk & 7u) == 0u || sc->tx.phase >= INSTAX_TX_PHASE_END) {
                ix_natv_publish(d, dry_run ? "DRY-RUN STREAMING (0 FILM)..." : "SENDING TO INSTAX...",
                                (const char *)d->last_file, NATV_ACCENT_CYAN);
            }
            instax_resp_t r;
            if (!ix_ble_send_packet_and_wait(&api, d, sc->tx.cur_pkt, sc->tx.cur_pkt_len, sc->tx.att_mtu_slice, &r)) {
                tx_ok = 0; break;
            }
            if (r.valid && r.op1 == INSTAX_OP_INFO_G && r.op2 == INSTAX_OP_SUPPORT_INFO && r.info_type == INSTAX_INFO_PRINTER_FUNC) {
                d->photos_left = r.photos_left;
                d->is_charging = r.is_charging;
            }
            if (!instax_tx_advance_on_ack(&sc->tx)) break;
        }

        if (tx_ok) {
            u8 led_pkt[24];
            u32 ln = instax_build_led_confirm(0x10u, 0xE8u, 0x60u, led_pkt, sizeof(led_pkt));
            (void)ix_ble_send_packet_and_wait(&api, d, led_pkt, ln, d->cfg.att_slice, (instax_resp_t *)0);
            d->progress_pct = 100u;
            d->prints_done++;
            d->link_state = INSTAX_STATE_DONE;
            ix_natv_publish(d, dry_run ? "DRY-RUN PASSED (0 FILM USED)" : "INSTAX PRINT COMPLETE!",
                            (const char *)d->last_file, NATV_ACCENT_TEAL);
            ix_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL,
                          dry_run ? "INSTAX \xc2\xb7 DRY-RUN OK (0 FILM)" : "INSTAX \xc2\xb7 PRINTED!");
        } else {
            d->link_state = INSTAX_STATE_ERROR;
            ix_natv_publish(d, "INSTAX TRANSFER INTERRUPTED", "CHECK PRINTER POWER & RANGE", NATV_ACCENT_GOLD);
        }
        ix_sync_hud(d);
    }

exit_worker:
    if (bsa_ok) ix_bsa_teardown(&api, d);
#ifndef HOST_TEST
    if (sc) ix_munmap(sc, IX_SCRATCH_MMAP_BYTES);
#endif
    d->mmap_live   = 0u;
    d->active_mode = INSTAX_MODE_OFF;
    if (d->link_state != INSTAX_STATE_ERROR) d->link_state = INSTAX_STATE_OFF;
    ix_natv_clear(d);
    ix_sync_hud(d);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, IX_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

#ifndef HOST_TEST
static void ix_ensure_worker(volatile struct instax_data *d) {
    u32 exp = IX_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, IX_WORKER_STARTING,
                                     0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
    dlsym_t sym = ix_get_dlsym();
    if (!sym) { d->err = INSTAX_ERR_NO_DLSYM; __atomic_store_n(&d->worker_state, IX_WORKER_STOPPED, __ATOMIC_RELEASE); return; }
    pt_create_t       p_create = (pt_create_t)sym((void *)0, "pthread_create");
    pt_attr_init_t    p_ainit  = (pt_attr_init_t)sym((void *)0, "pthread_attr_init");
    pt_attr_setint_t  p_detach = (pt_attr_setint_t)sym((void *)0, "pthread_attr_setdetachstate");
    pt_attr_setint_t  p_policy = (pt_attr_setint_t)sym((void *)0, "pthread_attr_setschedpolicy");
    pt_attr_destroy_t p_adest  = (pt_attr_destroy_t)sym((void *)0, "pthread_attr_destroy");
    if (!p_create) { d->err = INSTAX_ERR_PTHREAD; __atomic_store_n(&d->worker_state, IX_WORKER_STOPPED, __ATOMIC_RELEASE); return; }
    u64 attr[16];
    ix_zero(attr, (u32)sizeof(attr));
    const void *ap = (const void *)0;
    if (p_ainit && p_detach && p_ainit(attr) == 0) {
        (void)p_detach(attr, 1);
        if (p_policy) (void)p_policy(attr, 0);
        ap = attr;
    }
    u64 tid = 0ULL;
    void *(*fn)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    int rc = p_create(&tid, ap, fn, (void *)0);
    if (ap && p_adest) (void)p_adest(attr);
    if (rc != 0) {
        d->err = INSTAX_ERR_PTHREAD;
        __atomic_store_n(&d->worker_state, IX_WORKER_STOPPED, __ATOMIC_RELEASE);
    } else {
        d->worker_spawns++;
    }
}
#endif

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#endif
u32 instax_avail(void) {
    volatile struct instax_data *d = D();
#ifndef HOST_TEST
    ix_ensure_labels(d);
#else
    (void)d;
#endif
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED */
}

/* 100% lock-free get(): 0 svc, 0 bl, 0 blr! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), used, noinline))
#endif
u32 instax_get(void) {
    volatile struct instax_data *d = D();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= INSTAX_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m < INSTAX_NROWS) ? m : 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), used, noinline))
#endif
u32 instax_set(u32 raw_val) {
    volatile struct instax_data *d = D();
    if (!d) return 1u;
    if (raw_val < INSTAX_NROWS) __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), used, noinline))
#endif
u32 instax_commit(u32 alias) {
    volatile struct instax_data *d = D();
    if (!d) return 0u;
#ifndef HOST_TEST
    ix_ensure_labels(d);
#endif
    u32 st  = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 row = ix_alias_to_row((int)alias);
    if (row >= INSTAX_NROWS && st >= 1u && st <= INSTAX_NROWS) row = st - 1u;
    if (row >= INSTAX_NROWS) return 0u;

    d->commits++;
    d->last = INSTAX_ALIASES[row];
    d->err  = INSTAX_ERR_NONE;
    __atomic_store_n(&d->ui_mode,  row, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, row, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);

    if (row == INSTAX_MODE_OFF) {
        __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
        ix_natv_clear(d);
        ix_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_SLATE, "INSTAX \xc2\xb7 OFF");
    } else {
        __atomic_store_n(&d->shutdown, 0u, __ATOMIC_RELEASE);
#ifndef HOST_TEST
        ix_ensure_worker(d);
#endif
    }
    ix_sync_hud(d);
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), used, noinline))
#endif
u32 instax_cond(void) {
    volatile struct instax_data *d = D();
#ifndef HOST_TEST
    ix_ensure_labels(d);
#else
    (void)d;
#endif
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Clean Level 38 Put-Back hook (invoked by reclaim_pb_loader.c @ H+0x34 BEFORE unhooking!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.7putback"), used, noinline))
#endif
void instax_putback(void) {
    volatile struct instax_data *d = D();
    if (!d) return;
    __atomic_store_n(&d->req_mode, INSTAX_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->ui_mode,  INSTAX_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    for (u32 i = 0u; i < 30u; i++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == IX_WORKER_STOPPED) break;
        ix_sleep_ms(20u);
    }
    d->link_state = INSTAX_STATE_OFF;
    ix_natv_clear(d);
    ix_sync_hud(d);
}
