/*
 * session_snap_block.c — Wave 31 Track 9: In-Camera SD-Card Session Snapshot
 *                        & Battery-Swap Auto-Restore (`session_snap_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Exclusive Ver. 2.01 Resource Allocation (100% Dead-Owner, 0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05A9EA48 (didx=0x0170, grp=365 < 1425, sid=0x060C, en9=0->1,
 *                  scr20=0x02E1, scr24=0x00F0->0x04B7, stmv=(1,1), in_tab=0,
 *                  sole parent cont cid=0x016E @ 0x05A60218 with vis4c=0, vis4e=0!)
 *   - Native Rows: ALL 8 contiguous iconless rows 0x05A96198..0x05A966A0 (aliases 1257..1264,
 *                  grp=365 native -> 0 RB-tree rebinds, 0 clab_rel_ptrs, 0 live-leaf owners!)
 *   - Cinema Lab : Tab 0 G01 #14 ("Session Snapshot", G01: 13 -> 14 <= 18)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave, 0 libObj vtable hooks!
 *   - Persistence: Atomic SD I/O (/mnt/sd/PRIVATE/CINEMALAB/SESSION_STATE.BIN + .JSON,
 *                  fallback /mnt/sd0), *.TMP -> fsync -> close -> renameat -> *.BIN,
 *                  IEEE 802.3 CRC-32, 0 NAND writes, 0 NVRAM writes, 0% brick risk!
 *   - Toast Bus  : Lock-free UXMB v1 priority toast bus (UX_SRC_SESSION = 30u)
 *   - ISA Safety : 100% RAM+SD only, -mgeneral-regs-only, 0 FP/SIMD, 0 ADRP, 0 ARMv8.1 LSE.
 */
#include "session_snap_core.h"

typedef sn_u8  u8;
typedef sn_u16 u16;
typedef sn_u32 u32;
typedef sn_i32 i32;
typedef sn_u64 u64;
typedef sn_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

typedef u32   (*peer_avail_fn_t)(void);
typedef u32   (*peer_get_fn_t)(void);
typedef void  (*peer_set_fn_t)(u32 raw);
typedef u32   (*peer_commit_fn_t)(u32 alias);

struct snap_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "session_snap_pool.h"
#else
#ifndef SNAP_NLABELS
#define SNAP_NLABELS 9u
static const u32 SNAP_ALIASES[SNAP_NROWS] = {
    1257u, 1258u, 1259u, 1260u, 1261u, 1262u, 1263u, 1264u
};
#endif
#endif

#include "ux_toast_bus.h"

#define SNAP_WORKER_STOPPED    0u
#define SNAP_WORKER_STARTING   1u
#define SNAP_WORKER_RUNNING    2u

/* Async worker commands */
#define SNAP_CMD_NONE          0u
#define SNAP_CMD_TOGGLE_AUTO   1u
#define SNAP_CMD_SAVE_MAIN     2u
#define SNAP_CMD_RESTORE_MAIN  3u
#define SNAP_CMD_SAVE_SLOT_A   4u
#define SNAP_CMD_LOAD_SLOT_A   5u
#define SNAP_CMD_SAVE_SLOT_B   6u
#define SNAP_CMD_LOAD_SLOT_B   7u
#define SNAP_CMD_CLEAR_SAVED   8u
#define SNAP_CMD_PERSIST_AUTO  9u

#define SNAP_TOAST_STD_MS      1800u
#define SNAP_TOAST_WARN_MS     2600u

/* Linux AArch64 ABI syscall numbers & fcntl.h flags (NEVER use x86_64 0x10000 for O_DIRECTORY!) */
#define SNAP_AT_FDCWD          (-100L)
#define SNAP_NR_MKDIRAT        34L
#define SNAP_NR_UNLINKAT       35L
#define SNAP_NR_RENAMEAT       38L
#define SNAP_NR_OPENAT         56L
#define SNAP_NR_CLOSE          57L
#define SNAP_NR_READ           63L
#define SNAP_NR_WRITE          64L
#define SNAP_NR_PWRITE64       68L
#define SNAP_NR_FSYNC          82L
#define SNAP_NR_NANOSLEEP      101L
#define SNAP_NR_CLOCK_GETTIME  113L

#define SNAP_O_RDONLY          0x0000L
#define SNAP_O_WRONLY          0x0001L
#define SNAP_O_RDWR            0x0002L
#define SNAP_O_CREAT           0x0040L
#define SNAP_O_TRUNC           0x0200L
#define SNAP_O_DIRECTORY       0x4000L /* AArch64 O_DIRECTORY = 0x4000 (0x10000 is O_DIRECT!) */
#define SNAP_O_WR_NEW          (SNAP_O_WRONLY | SNAP_O_CREAT | SNAP_O_TRUNC) /* 0x241 */

#define SNAP_APPFW_SPAN        0x098A2000ULL
#define SNAP_ROW_STRIDE        0xB8ULL

/*
 * Standardized 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
 */
struct snap_hdr {
    u32 magic, version; /* +0x00: 'CSNP', +0x04: 1 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4096 B RW anonymous volatile state page */
    u32 e_avail;        /* +0x18: 0x40 (pinned in .text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 8 */
    u32 e_worker;       /* +0x30: snap_worker_main */
    u32 e_boot_kick;    /* +0x34: snap_boot_kick */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct snap_hdr) == 0x40u, "snap_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct snap_hdr, magic)       == 0x00u, "hdr.magic");
_Static_assert(__builtin_offsetof(struct snap_hdr, version)     == 0x04u, "hdr.version");
_Static_assert(__builtin_offsetof(struct snap_hdr, base)        == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct snap_hdr, data)        == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct snap_hdr, e_avail)     == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct snap_hdr, e_worker)    == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct snap_hdr, e_boot_kick) == 0x34u, "hdr.e_boot_kick");

/*
 * 4096 B anonymous RW volatile control & scratch page (H.data).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 read-only diagnostics.
 */
struct snap_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 auto_save_on;       /* +0x24 (dw[9]): 1=ON (default), 0=OFF */
    u32 boot_restored;      /* +0x28 (dw[10]): 1 once boot auto-restore has completed */
    u32 save_ok;            /* +0x2c (dw[11]) */
    u32 save_fail;          /* +0x30 (dw[12]) */
    u32 restore_ok;         /* +0x34 (dw[13]) */
    u32 restore_fail;       /* +0x38 (dw[14]) */
    u32 auto_writes;        /* +0x3c (dw[15]): zero-wear auto-save actual SD writes */
    u32 auto_skips;         /* +0x40 (dw[16]): zero-wear unchanged CRC ticks skipped */
    u32 last_restored_mods; /* +0x44 (dw[17]) */
    u32 last_saved_mods;    /* +0x48 (dw[18]) */
    u32 last_io_errno;      /* +0x4c (dw[19]) */

    /* 0x50..0x9f: Extended runtime state & telemetry */
    u32 inited;
    u32 cmd_pending;
    u32 io_busy;
    u32 seq;
    u32 has_saved_crc;
    u32 last_saved_state_crc;
    u32 crc_rejects;
    u32 rec_blocks;
    u32 stills_skips;
    u32 slot_a_saves;
    u32 slot_a_loads;
    u32 slot_b_saves;
    u32 slot_b_loads;
    u32 clears;
    u32 worker_spawns;
    u32 worker_exits;
    u32 id_auto_on;
    u32 id_auto_off;
    u32 boot_wait_ticks;
    u32 pad_align0;

    u64 libobj_base;
    u64 rec[2u * (SNAP_NLABELS + 1u)]; /* 9 static labels + 1 pre-allocated "Auto-Save: OFF" */

    /* Snapshot work buffers (kept in H.data to guarantee minimal stack usage!) */
    struct snap_file_v1 last_snap;
    char json_buf[SNAP_JSON_MAX];
};

_Static_assert(__builtin_offsetof(struct snap_data, shutdown)      == 0x1Cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct snap_data, worker_state)  == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct snap_data, auto_save_on)  == 0x24u, "dw[9] auto_save_on");
_Static_assert(__builtin_offsetof(struct snap_data, boot_restored) == 0x28u, "dw[10] boot_restored");
_Static_assert(sizeof(struct snap_data) <= 4096u, "snap_data must fit inside 4096 B page");

/* Live peer metadata snapshot structures (used by both target & HOST_TEST!) */
struct snap_slate_meta {
    u32 present;
    u32 roll;
    u32 scene;
    u32 take;
    u32 auto_log;
};

struct snap_rack_meta {
    u32 present;
    u32 has_a;
    u32 has_b;
    u32 point_a;
    u32 point_b;
    u32 speed_idx;
    u32 lim_en;
    u32 lens_id;
};

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct snap_hdr H = {
    SNAP_MAGIC, SNAP_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, SNAP_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct snap_data *)H.data)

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

static void sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)sc2(SNAP_NR_NANOSLEEP, (long)&ts, 0L);
}

static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static u32 read_sysmode(void) {
    if (!prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_rec_status(void) {
    if (!prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) return 0u;
    u32 v = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
    return (v == 1u || v == 2u) ? v : 0u;
}

static int is_outside_appfw(u64 ptr) {
    if (ptr < 0x10000ULL || H.base < 0x10000ULL) return 0;
    if (ptr >= H.base && ptr < H.base + SNAP_APPFW_SPAN) return 0;
    return 1;
}

/* Discover a loaded Level 37 peer's page-aligned pb_block header via hdr_leaf + 0xA8 */
static u64 probe_peer_block(u32 hdr_leaf_va, u32 magic, u32 magic2, u32 *out_magic) {
    if (H.base < 0x10000ULL) return 0ULL;
    u64 fn_avail = *(const volatile u64 *)(H.base + (u64)hdr_leaf_va + 0xA8ULL);
    if (!is_outside_appfw(fn_avail)) return 0ULL;
    u64 blk = fn_avail & ~0xFFFULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    u32 mag = h32[0];
    if (mag != magic && (magic2 == 0u || mag != magic2)) return 0ULL;
    if (h64[1] != H.base) return 0ULL;
    if (out_magic) *out_magic = mag;
    return blk;
}

/* Read live state of a loaded menu peer via its Sony appFw leaf struct (0 peer edits!) */
static int target_read_peer(u32 peer_id, u32 *out_row, u32 *out_raw, u32 *out_magic) {
    if (peer_id >= SNAP_NPEERS || H.base < 0x10000ULL) return 0;
    const struct snap_peer_desc *pd = &SNAP_PEERS[peer_id];
    u32 found_mag = 0u;
    if (!probe_peer_block(pd->hdr_leaf_va, pd->magic, pd->magic2, &found_mag)) return 0;

    u64 lva    = H.base + (u64)pd->leaf_va;
    u64 fn_get = *(const volatile u64 *)(lva + 0x78ULL);
    u64 fn_set = *(const volatile u64 *)(lva + 0x80ULL);
    u64 fn_com = *(const volatile u64 *)(lva + 0x88ULL);
    u64 fn_av  = *(const volatile u64 *)(lva + 0xA8ULL);
    if (!is_outside_appfw(fn_get) || !is_outside_appfw(fn_set) ||
        !is_outside_appfw(fn_com) || !is_outside_appfw(fn_av)) {
        return 0;
    }

    u32 nrows   = *(const volatile u32 *)(lva + 0x54ULL);
    u64 rows_va = *(const volatile u64 *)(lva + 0x58ULL);
    if (nrows == 0u || nrows > 64u || rows_va < 0x10000ULL) return 0;

    u32 cur_raw = ((peer_get_fn_t)fn_get)();
    for (u32 r = 0u; r < nrows; r++) {
        u64 rva = rows_va + (u64)r * SNAP_ROW_STRIDE;
        u32 rv  = *(const volatile u32 *)(rva + 0x60ULL);
        if (rv == cur_raw) {
            *out_row   = r;
            *out_raw   = cur_raw;
            *out_magic = found_mag;
            return 1;
        }
    }
    return 0;
}

/* Safely replay a single peer's saved row (checks mode, rec_stat, avail, row bounds & alias!) */
static int target_apply_peer(u32 peer_id, u32 want_row, u32 want_raw, u32 sysmode, u32 rec_stat) {
    if (peer_id >= SNAP_NPEERS || H.base < 0x10000ULL) return 0;
    if (!snap_peer_row_safe(peer_id, want_row)) return 0;
    if (!snap_peer_mode_allowed(peer_id, sysmode, rec_stat)) return 0;

    const struct snap_peer_desc *pd = &SNAP_PEERS[peer_id];
    if (!probe_peer_block(pd->hdr_leaf_va, pd->magic, pd->magic2, 0)) return 0;

    u64 lva    = H.base + (u64)pd->leaf_va;
    u64 fn_get = *(const volatile u64 *)(lva + 0x78ULL);
    u64 fn_set = *(const volatile u64 *)(lva + 0x80ULL);
    u64 fn_com = *(const volatile u64 *)(lva + 0x88ULL);
    u64 fn_av  = *(const volatile u64 *)(lva + 0xA8ULL);
    if (!is_outside_appfw(fn_get) || !is_outside_appfw(fn_set) ||
        !is_outside_appfw(fn_com) || !is_outside_appfw(fn_av)) {
        return 0;
    }

    u32 nrows   = *(const volatile u32 *)(lva + 0x54ULL);
    u64 rows_va = *(const volatile u64 *)(lva + 0x58ULL);
    if (want_row >= nrows || nrows > 64u || rows_va < 0x10000ULL) return 0;

    u64 rva   = rows_va + (u64)want_row * SNAP_ROW_STRIDE;
    u32 alias = *(const volatile u32 *)(rva + 0x00ULL);
    u32 r_raw = *(const volatile u32 *)(rva + 0x60ULL);
    if (r_raw != want_raw) return 0;

    /* Skip no-op if peer is already on want_raw (avoids redundant CP DMA / toasts!) */
    u32 cur_raw = ((peer_get_fn_t)fn_get)();
    if (cur_raw == want_raw) return 2; /* 2 = already matched (no-op) */

    /* Respect peer's own Sony inhibit guard (0 = enabled, nonzero = greyed out) */
    if (((peer_avail_fn_t)fn_av)() != 0u) return 0;

    ((peer_set_fn_t)fn_set)(want_raw);
    u32 ok = ((peer_commit_fn_t)fn_com)(alias);
    return (ok != 0u) ? 1 : 0;
}

/* Read verified volatile struct slate_data (Digital Slate @ 0x05AE6598) */
static int target_read_slate(struct snap_slate_meta *out) {
    snap_zero_bytes(out, (u32)sizeof(*out));
    u64 blk = probe_peer_block(SNAP_SLATE_LEAF_VA, SNAP_SLATE_MAGIC, 0u, 0);
    if (!blk) return 0;
    u64 dp = *(const volatile u64 *)(blk + 0x10ULL);
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0;
    u32 inited = __atomic_load_n((const volatile u32 *)(dp + SNAP_SLATE_OFF_INITED), __ATOMIC_ACQUIRE);
    if (inited != 0u) {
        u32 r  = *(const volatile u32 *)(dp + SNAP_SLATE_OFF_ROLL);
        u32 sc = *(const volatile u32 *)(dp + SNAP_SLATE_OFF_SCENE);
        u32 tk = *(const volatile u32 *)(dp + SNAP_SLATE_OFF_TAKE);
        u32 al = *(const volatile u32 *)(dp + SNAP_SLATE_OFF_AUTOLOG);
        out->roll     = (r >= 1u && r <= SNAP_SLATE_MAX_ROLL) ? r : 1u;
        out->scene    = (sc >= 1u && sc <= SNAP_SLATE_MAX_SCENE) ? sc : 1u;
        out->take     = (tk >= 1u && tk <= SNAP_SLATE_MAX_TAKE) ? tk : 1u;
        out->auto_log = (al != 0u) ? 1u : 0u;
    } else {
        out->roll = 1u; out->scene = 1u; out->take = 1u; out->auto_log = 0u;
    }
    out->present = 1u;
    return 1;
}

/* Restore verified volatile struct slate_data directly (never invokes Clap/Beep/SD Bench!) */
static int target_apply_slate(const struct snap_slate_meta *in) {
    if (!in || !in->present) return 0;
    if (in->roll < 1u || in->roll > SNAP_SLATE_MAX_ROLL ||
        in->scene < 1u || in->scene > SNAP_SLATE_MAX_SCENE ||
        in->take < 1u || in->take > SNAP_SLATE_MAX_TAKE ||
        in->auto_log > 1u) {
        return 0;
    }
    u64 blk = probe_peer_block(SNAP_SLATE_LEAF_VA, SNAP_SLATE_MAGIC, 0u, 0);
    if (!blk) return 0;
    u64 dp = *(const volatile u64 *)(blk + 0x10ULL);
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0;

    /* Latch inited = 1 FIRST so digital_slate ensure_defaults() never clobbers restored values! */
    __atomic_store_n((volatile u32 *)(dp + SNAP_SLATE_OFF_INITED), 1u, __ATOMIC_RELEASE);
    volatile u32 *p_roll = (volatile u32 *)(dp + SNAP_SLATE_OFF_ROLL);
    volatile u32 *p_scn  = (volatile u32 *)(dp + SNAP_SLATE_OFF_SCENE);
    volatile u32 *p_take = (volatile u32 *)(dp + SNAP_SLATE_OFF_TAKE);
    volatile u32 *p_alog = (volatile u32 *)(dp + SNAP_SLATE_OFF_AUTOLOG);

    if (*p_roll == in->roll && *p_scn == in->scene &&
        *p_take == in->take && *p_alog == in->auto_log) {
        return 2; /* already matched */
    }
    *p_roll = in->roll;
    *p_scn  = in->scene;
    *p_take = in->take;
    *p_alog = in->auto_log;
    return 1;
}

/* Read verified volatile struct focus_data (Focus Rack A-B @ 0x05A7F400) */
static int target_read_rack(struct snap_rack_meta *out) {
    snap_zero_bytes(out, (u32)sizeof(*out));
    u64 blk = probe_peer_block(SNAP_RACK_LEAF_VA, SNAP_RACK_MAGIC, 0u, 0);
    if (!blk) return 0;
    u64 dp = *(const volatile u64 *)(blk + 0x10ULL);
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0;

    out->has_a     = (*(const volatile u32 *)(dp + SNAP_RACK_OFF_HAS_A) != 0u) ? 1u : 0u;
    out->has_b     = (*(const volatile u32 *)(dp + SNAP_RACK_OFF_HAS_B) != 0u) ? 1u : 0u;
    out->point_a   = *(const volatile u32 *)(dp + SNAP_RACK_OFF_POS_A);
    out->point_b   = *(const volatile u32 *)(dp + SNAP_RACK_OFF_POS_B);
    out->lens_id   = *(const volatile u32 *)(dp + SNAP_RACK_OFF_LENS_ID);
    u32 spd_init   = __atomic_load_n((const volatile u32 *)(dp + SNAP_RACK_OFF_SPD_INIT), __ATOMIC_ACQUIRE);
    u32 spd        = *(const volatile u32 *)(dp + SNAP_RACK_OFF_SPEED);
    out->speed_idx = (spd_init != 0u && spd < SNAP_RACK_SPEED_COUNT) ? spd : 1u;
    out->lim_en    = (__atomic_load_n((const volatile u32 *)(dp + SNAP_RACK_OFF_LIM_ACT), __ATOMIC_ACQUIRE) != 0u) ? 1u : 0u;
    out->present   = 1u;
    return 1;
}

/* Restore verified volatile struct focus_data directly (never triggers motor drive!) */
static int target_apply_rack(const struct snap_rack_meta *in) {
    if (!in || !in->present) return 0;
    if (in->has_a > 1u || in->has_b > 1u || in->speed_idx >= SNAP_RACK_SPEED_COUNT || in->lim_en > 1u) {
        return 0;
    }
    u64 blk = probe_peer_block(SNAP_RACK_LEAF_VA, SNAP_RACK_MAGIC, 0u, 0);
    if (!blk) return 0;
    u64 dp = *(const volatile u64 *)(blk + 0x10ULL);
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0;

    /* Never overwrite while a focus rack motor pull is actively running! */
    if (__atomic_load_n((const volatile u32 *)(dp + SNAP_RACK_OFF_ACTIVE), __ATOMIC_ACQUIRE) != 0u) {
        return 0;
    }

    __atomic_store_n((volatile u32 *)(dp + SNAP_RACK_OFF_SPD_INIT), 1u, __ATOMIC_RELEASE);
    volatile u32 *p_ha   = (volatile u32 *)(dp + SNAP_RACK_OFF_HAS_A);
    volatile u32 *p_hb   = (volatile u32 *)(dp + SNAP_RACK_OFF_HAS_B);
    volatile u32 *p_pa   = (volatile u32 *)(dp + SNAP_RACK_OFF_POS_A);
    volatile u32 *p_pb   = (volatile u32 *)(dp + SNAP_RACK_OFF_POS_B);
    volatile u32 *p_lid  = (volatile u32 *)(dp + SNAP_RACK_OFF_LENS_ID);
    volatile u32 *p_spd  = (volatile u32 *)(dp + SNAP_RACK_OFF_SPEED);
    volatile u32 *p_lim  = (volatile u32 *)(dp + SNAP_RACK_OFF_LIM_ACT);
    volatile u32 *p_lo   = (volatile u32 *)(dp + SNAP_RACK_OFF_LIM_LO);
    volatile u32 *p_hi   = (volatile u32 *)(dp + SNAP_RACK_OFF_LIM_HI);

    u32 want_lim = (in->lim_en != 0u && in->has_a != 0u && in->has_b != 0u && in->point_a != in->point_b) ? 1u : 0u;
    if (*p_ha == in->has_a && *p_hb == in->has_b &&
        *p_pa == in->point_a && *p_pb == in->point_b &&
        *p_lid == in->lens_id && *p_spd == in->speed_idx && *p_lim == want_lim) {
        return 2; /* already matched */
    }

    *p_ha  = in->has_a;
    *p_hb  = in->has_b;
    *p_pa  = in->point_a;
    *p_pb  = in->point_b;
    *p_lid = in->lens_id;
    *p_spd = in->speed_idx;
    if (want_lim != 0u) {
        u32 lo = (in->point_a < in->point_b) ? in->point_a : in->point_b;
        u32 hi = (in->point_a < in->point_b) ? in->point_b : in->point_a;
        *p_lo = lo;
        *p_hi = hi;
        __atomic_store_n(p_lim, 1u, __ATOMIC_RELEASE);
    } else {
        __atomic_store_n(p_lim, 0u, __ATOMIC_RELEASE);
    }
    return 1;
}

static void snap_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_SESSION, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    }
}

/* =========================================================================
 * Atomic Crash-Safe AArch64 POSIX SD I/O (/mnt/sd/PRIVATE/CINEMALAB/...)
 *   - Uses exact AArch64 O_DIRECTORY = 0x4000, O_WRONLY|O_CREAT|O_TRUNC = 0x241
 *   - Atomic write: *.TMP -> write -> fsync -> close -> renameat -> *.BIN
 *   - ZERO touches to any camera database or video folder!
 * ========================================================================= */
static const char *snap_find_sd_root(void) {
    static const char roots[2][16] = {
        "/mnt/sd",
        "/mnt/sd0",
    };
    for (u32 i = 0u; i < 2u; i++) {
        long dfd = sc3(SNAP_NR_OPENAT, SNAP_AT_FDCWD, (long)roots[i], SNAP_O_RDONLY | SNAP_O_DIRECTORY);
        if (dfd >= 0) {
            (void)sc1(SNAP_NR_CLOSE, dfd);
            return roots[i];
        }
    }
    return (const char *)0;
}

static int snap_ensure_dir(const char *sd_root, char out_dir[SNAP_PATH_MAX], u32 *out_err) {
    char p_priv[SNAP_PATH_MAX];
    u32 p = 0u;
    p_priv[0] = '\0';
    p = sn_app_str(p_priv, p, SNAP_PATH_MAX, sd_root);
    p = sn_app_str(p_priv, p, SNAP_PATH_MAX, "/PRIVATE");
    long mr0 = sc3(SNAP_NR_MKDIRAT, SNAP_AT_FDCWD, (long)p_priv, 0755L);
    if (mr0 < 0 && mr0 != -17L) {
        if (out_err) *out_err = (u32)(-mr0);
        return 0;
    }

    p = 0u;
    out_dir[0] = '\0';
    p = sn_app_str(out_dir, p, SNAP_PATH_MAX, p_priv);
    p = sn_app_str(out_dir, p, SNAP_PATH_MAX, "/CINEMALAB");
    long mr1 = sc3(SNAP_NR_MKDIRAT, SNAP_AT_FDCWD, (long)out_dir, 0755L);
    if (mr1 < 0 && mr1 != -17L) {
        if (out_err) *out_err = (u32)(-mr1);
        return 0;
    }
    return 1;
}

static int snap_atomic_write_file(const char *dir_path, const char *tmp_path, const char *dst_path,
                                  const void *buf, u32 len, u32 *out_err) {
    long fd = sc4(SNAP_NR_OPENAT, SNAP_AT_FDCWD, (long)tmp_path, SNAP_O_WR_NEW, 0644L);
    if (fd < 0) {
        if (out_err) *out_err = (u32)(-fd);
        return 0;
    }
    const u8 *p = (const u8 *)buf;
    u32 off = 0u;
    int ok = 1;
    while (off < len) {
        long w = sc3(SNAP_NR_WRITE, fd, (long)(p + off), (long)(len - off));
        if (w <= 0) {
            if (out_err) *out_err = (w < 0) ? (u32)(-w) : 5u;
            ok = 0;
            break;
        }
        off += (u32)w;
    }
    if (ok) {
        long fr = sc1(SNAP_NR_FSYNC, fd);
        if (fr < 0) {
            if (out_err) *out_err = (u32)(-fr);
            ok = 0;
        }
    }
    (void)sc1(SNAP_NR_CLOSE, fd);

    if (!ok) {
        (void)sc3(SNAP_NR_UNLINKAT, SNAP_AT_FDCWD, (long)tmp_path, 0L);
        return 0;
    }

    long rr = sc4(SNAP_NR_RENAMEAT, SNAP_AT_FDCWD, (long)tmp_path, SNAP_AT_FDCWD, (long)dst_path);
    if (rr < 0) {
        if (out_err) *out_err = (u32)(-rr);
        (void)sc3(SNAP_NR_UNLINKAT, SNAP_AT_FDCWD, (long)tmp_path, 0L);
        return 0;
    }

    /* Best-effort directory fsync for power-loss rename durability */
    long dfd = sc3(SNAP_NR_OPENAT, SNAP_AT_FDCWD, (long)dir_path, SNAP_O_RDONLY | SNAP_O_DIRECTORY);
    if (dfd >= 0) {
        (void)sc1(SNAP_NR_FSYNC, dfd);
        (void)sc1(SNAP_NR_CLOSE, dfd);
    }
    if (out_err) *out_err = 0u;
    return 1;
}

static void snap_build_slot_paths(const char *dir_path, u32 slot,
                                  char bin_dst[SNAP_PATH_MAX], char bin_tmp[SNAP_PATH_MAX],
                                  char js_dst[SNAP_PATH_MAX],  char js_tmp[SNAP_PATH_MAX]) {
    static const char stems[3][16] = {
        "/SESSION_STATE",
        "/SESSION_SLOT_A",
        "/SESSION_SLOT_B",
    };
    u32 sl = (slot <= SNAP_SLOT_B) ? slot : SNAP_SLOT_MAIN;
    u32 p;

    p = sn_app_str(bin_dst, 0u, SNAP_PATH_MAX, dir_path);
    p = sn_app_str(bin_dst, p,  SNAP_PATH_MAX, stems[sl]);
    (void)sn_app_str(bin_dst, p, SNAP_PATH_MAX, ".BIN");

    p = sn_app_str(bin_tmp, 0u, SNAP_PATH_MAX, dir_path);
    p = sn_app_str(bin_tmp, p,  SNAP_PATH_MAX, stems[sl]);
    (void)sn_app_str(bin_tmp, p, SNAP_PATH_MAX, ".TMP");

    p = sn_app_str(js_dst, 0u, SNAP_PATH_MAX, dir_path);
    p = sn_app_str(js_dst, p,  SNAP_PATH_MAX, stems[sl]);
    (void)sn_app_str(js_dst, p, SNAP_PATH_MAX, ".JSON");

    p = sn_app_str(js_tmp, 0u, SNAP_PATH_MAX, dir_path);
    p = sn_app_str(js_tmp, p,  SNAP_PATH_MAX, stems[sl]);
    (void)sn_app_str(js_tmp, p, SNAP_PATH_MAX, ".JTMP");
}

static int target_sd_write_slot(volatile struct snap_data *d, u32 slot,
                                const struct snap_file_v1 *f, const char *jbuf, u32 jlen) {
    const char *root = snap_find_sd_root();
    if (!root) {
        d->last_io_errno = 2u; /* ENOENT */
        return 0;
    }
    char dir_path[SNAP_PATH_MAX];
    u32 io_err = 0u;
    if (!snap_ensure_dir(root, dir_path, &io_err)) {
        d->last_io_errno = io_err;
        return 0;
    }
    char bin_dst[SNAP_PATH_MAX], bin_tmp[SNAP_PATH_MAX];
    char js_dst[SNAP_PATH_MAX],  js_tmp[SNAP_PATH_MAX];
    snap_build_slot_paths(dir_path, slot, bin_dst, bin_tmp, js_dst, js_tmp);

    if (!snap_atomic_write_file(dir_path, bin_tmp, bin_dst, f, (u32)sizeof(*f), &io_err)) {
        d->last_io_errno = io_err;
        return 0;
    }
    if (jbuf && jlen > 0u) {
        (void)snap_atomic_write_file(dir_path, js_tmp, js_dst, jbuf, jlen, 0);
    }
    d->last_io_errno = 0u;
    return 1;
}

/* Returns: 1 = read exact 512 B, 0 = missing/no SD, -1 = I/O short read */
static int target_sd_read_slot(volatile struct snap_data *d, u32 slot, struct snap_file_v1 *out) {
    snap_zero_bytes(out, (u32)sizeof(*out));
    const char *root = snap_find_sd_root();
    if (!root) {
        d->last_io_errno = 2u;
        return 0;
    }
    char dir_path[SNAP_PATH_MAX];
    u32 p = sn_app_str(dir_path, 0u, SNAP_PATH_MAX, root);
    (void)sn_app_str(dir_path, p, SNAP_PATH_MAX, "/PRIVATE/CINEMALAB");

    char bin_dst[SNAP_PATH_MAX], bin_tmp[SNAP_PATH_MAX];
    char js_dst[SNAP_PATH_MAX],  js_tmp[SNAP_PATH_MAX];
    snap_build_slot_paths(dir_path, slot, bin_dst, bin_tmp, js_dst, js_tmp);

    long fd = sc3(SNAP_NR_OPENAT, SNAP_AT_FDCWD, (long)bin_dst, SNAP_O_RDONLY);
    if (fd < 0) {
        d->last_io_errno = (u32)(-fd);
        return 0;
    }
    u8 *dst = (u8 *)out;
    u32 off = 0u;
    while (off < (u32)sizeof(*out)) {
        long r = sc3(SNAP_NR_READ, fd, (long)(dst + off), (long)((u32)sizeof(*out) - off));
        if (r <= 0) break;
        off += (u32)r;
    }
    (void)sc1(SNAP_NR_CLOSE, fd);
    if (off != (u32)sizeof(*out)) {
        d->last_io_errno = 5u;
        return -1;
    }
    d->last_io_errno = 0u;
    return 1;
}

static int target_sd_clear_main(volatile struct snap_data *d) {
    const char *root = snap_find_sd_root();
    if (!root) {
        d->last_io_errno = 2u;
        return 0;
    }
    char dir_path[SNAP_PATH_MAX];
    u32 p = sn_app_str(dir_path, 0u, SNAP_PATH_MAX, root);
    (void)sn_app_str(dir_path, p, SNAP_PATH_MAX, "/PRIVATE/CINEMALAB");

    char bin_dst[SNAP_PATH_MAX], bin_tmp[SNAP_PATH_MAX];
    char js_dst[SNAP_PATH_MAX],  js_tmp[SNAP_PATH_MAX];
    snap_build_slot_paths(dir_path, SNAP_SLOT_MAIN, bin_dst, bin_tmp, js_dst, js_tmp);

    long r0 = sc3(SNAP_NR_UNLINKAT, SNAP_AT_FDCWD, (long)bin_dst, 0L);
    long r1 = sc3(SNAP_NR_UNLINKAT, SNAP_AT_FDCWD, (long)js_dst,  0L);
    (void)sc3(SNAP_NR_UNLINKAT, SNAP_AT_FDCWD, (long)bin_tmp, 0L);
    (void)sc3(SNAP_NR_UNLINKAT, SNAP_AT_FDCWD, (long)js_tmp,  0L);
    if ((r0 < 0 && r0 != -2L) || (r1 < 0 && r1 != -2L)) {
        d->last_io_errno = (r0 < 0 && r0 != -2L) ? (u32)(-r0) : (u32)(-r1);
        return 0;
    }
    d->last_io_errno = 0u;
    return 1;
}

static void target_sync_auto_row_label(volatile struct snap_data *d) {
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    if (H.base < 0x10000ULL || __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 1u) return;
    u32 want_id = (__atomic_load_n(&d->auto_save_on, __ATOMIC_ACQUIRE) != 0u) ? d->id_auto_on : d->id_auto_off;
    if ((want_id >> 24u) != 1u) return;
    long fd = sc3(SNAP_NR_OPENAT, SNAP_AT_FDCWD, (long)s_pm, SNAP_O_RDWR);
    if (fd < 0) return;
    volatile u32 v = want_id;
    (void)sc4(SNAP_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + SNAP_LABELS[1].va_a));
    (void)sc4(SNAP_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + SNAP_LABELS[1].va_b));
    (void)sc1(SNAP_NR_CLOSE, fd);
}

void *snap_worker_main(void *arg);

__attribute__((noinline))
static int spawn_snap_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (H.base < 0x10000ULL || H.e_worker == 0u) return 0;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    u64 got_dl = *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT);
    if (got_dl < 0x10000ULL) return 0;

    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_create_t p_cr = (pt_create_t)dl((void *)0, s_pcr);
    if (!p_cr) return 0;

    pt_attr_init_t    p_init = (pt_attr_init_t)dl((void *)0, s_ainit);
    pt_attr_setint_t  p_det  = (pt_attr_setint_t)dl((void *)0, s_adet);
    pt_attr_destroy_t p_dest = (pt_attr_destroy_t)dl((void *)0, s_adest);
    void *(*entry)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0ULL;
    u64 attr[16];
    int rc = -1;
    if (p_init && p_det && p_dest) {
        snap_zero_bytes(attr, (u32)sizeof(attr));
        if (p_init(attr) == 0) {
            (void)p_det(attr, 1); /* PTHREAD_CREATE_DETACHED */
            rc = p_cr(&tid, (const void *)attr, entry, (void *)0);
            (void)p_dest(attr);
        }
    }
    if (rc != 0) {
        rc = p_cr(&tid, (const void *)0, entry, (void *)0);
        if (rc == 0) {
            pt_detach_tid_t p_dt = (pt_detach_tid_t)dl((void *)0, s_pdet);
            if (p_dt) (void)p_dt(tid);
        }
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 label_make(void) {
    static const char s_inst[]     = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]       __attribute__((aligned(8))) = "/proc/self/mem";
    static const char s_auto_off[] = "Auto-Save: OFF";
    volatile struct snap_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 2u;
    u64 a  = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = lb;

    for (u32 i = 0u; i < SNAP_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + SNAP_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + SNAP_LABELS[i].va_b);
        if ((cur_a != SNAP_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != SNAP_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[SNAP_NLABELS];
    for (u32 i = 0u; i < SNAP_NLABELS; i++) {
        int id = mk((void *)table, SNAP_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }
    int id_off = mk((void *)table, s_auto_off, (void *)&d->rec[2u * SNAP_NLABELS]);
    if (id_off == -1 || ((u32)id_off >> 24u) != 1u) return 3u;
    d->id_auto_on  = ids[1];
    d->id_auto_off = (u32)id_off;

    /* Reflect current auto_save_on flag immediately on Row 0 */
    u32 r0_id = (__atomic_load_n(&d->auto_save_on, __ATOMIC_ACQUIRE) != 0u) ? d->id_auto_on : d->id_auto_off;
    ids[1] = r0_id;

    long fd = sc3(SNAP_NR_OPENAT, SNAP_AT_FDCWD, (long)s_pm, SNAP_O_RDWR);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < SNAP_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(SNAP_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + SNAP_LABELS[i].va_a)) != 4L ||
            sc4(SNAP_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + SNAP_LABELS[i].va_b)) != 4L) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(SNAP_NR_CLOSE, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

#else /* HOST_TEST stubs */
extern struct snap_data g_snap_host_data;
#define DATA() ((volatile struct snap_data *)&g_snap_host_data)

extern u32  snap_host_sysmode(void);
extern u32  snap_host_rec_status(void);
extern void snap_host_sleep_ms(u32 ms);
extern int  snap_host_read_peer(u32 peer_id, u32 *out_row, u32 *out_raw, u32 *out_magic);
extern int  snap_host_apply_peer(u32 peer_id, u32 want_row, u32 want_raw, u32 sysmode, u32 rec_stat);
extern int  snap_host_read_slate(struct snap_slate_meta *out);
extern int  snap_host_apply_slate(const struct snap_slate_meta *in);
extern int  snap_host_read_rack(struct snap_rack_meta *out);
extern int  snap_host_apply_rack(const struct snap_rack_meta *in);
extern int  snap_host_sd_write_slot(volatile struct snap_data *d, u32 slot,
                                    const struct snap_file_v1 *f, const char *jbuf, u32 jlen);
extern int  snap_host_sd_read_slot(volatile struct snap_data *d, u32 slot, struct snap_file_v1 *out);
extern int  snap_host_sd_clear_main(volatile struct snap_data *d);
extern void snap_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern void snap_host_sync_auto_label(volatile struct snap_data *d);
extern int  snap_host_spawn_worker(void);
extern u32  snap_host_label_make(void);

static u32  read_sysmode(void)       { return snap_host_sysmode(); }
static u32  read_rec_status(void)    { return snap_host_rec_status(); }
static void sleep_ms(u32 ms)         { snap_host_sleep_ms(ms); }
static int  target_read_peer(u32 p, u32 *r, u32 *v, u32 *m) { return snap_host_read_peer(p, r, v, m); }
static int  target_apply_peer(u32 p, u32 r, u32 v, u32 sm, u32 rc) { return snap_host_apply_peer(p, r, v, sm, rc); }
static int  target_read_slate(struct snap_slate_meta *o) { return snap_host_read_slate(o); }
static int  target_apply_slate(const struct snap_slate_meta *i) { return snap_host_apply_slate(i); }
static int  target_read_rack(struct snap_rack_meta *o) { return snap_host_read_rack(o); }
static int  target_apply_rack(const struct snap_rack_meta *i) { return snap_host_apply_rack(i); }
static int  target_sd_write_slot(volatile struct snap_data *d, u32 sl, const struct snap_file_v1 *f, const char *jb, u32 jl) {
    return snap_host_sd_write_slot(d, sl, f, jb, jl);
}
static int  target_sd_read_slot(volatile struct snap_data *d, u32 sl, struct snap_file_v1 *o) {
    return snap_host_sd_read_slot(d, sl, o);
}
static int  target_sd_clear_main(volatile struct snap_data *d) { return snap_host_sd_clear_main(d); }
static void snap_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(0ULL, UX_SRC_SESSION, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    snap_host_emit_toast(msg, prio, accent, dur_ms);
}
static void target_sync_auto_row_label(volatile struct snap_data *d) { snap_host_sync_auto_label(d); }
static int  spawn_snap_worker(void) { return snap_host_spawn_worker(); }
static u32  label_make(void)        { return snap_host_label_make(); }
#endif

/* =========================================================================
 * Core Snapshot Capture, Safe Replay, Zero-Wear Auto-Save & Boot Restore
 * ========================================================================= */
static void ensure_defaults(volatile struct snap_data *d) {
    if (!__atomic_load_n(&d->inited, __ATOMIC_ACQUIRE)) {
        u32 zero = 0u;
        if (__atomic_compare_exchange_n(&d->inited, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&d->auto_save_on, 1u, __ATOMIC_RELEASE); /* Auto-Save: ON by default */
        }
    }
}

static void ensure_labels(void) {
    volatile struct snap_data *d = DATA();
    ensure_defaults(d);
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static int ensure_worker_started(volatile struct snap_data *d) {
    ensure_defaults(d);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
    u32 wst = __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE);
    if (wst == SNAP_WORKER_RUNNING || wst == SNAP_WORKER_STARTING) return 1;
    u32 exp = SNAP_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, SNAP_WORKER_STARTING, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (spawn_snap_worker()) {
            d->worker_spawns++;
            return 1;
        }
        __atomic_store_n(&d->worker_state, SNAP_WORKER_STOPPED, __ATOMIC_RELEASE);
    }
    return (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != SNAP_WORKER_STOPPED) ? 1 : 0;
}

/* Capture all loaded peers + Digital Slate + Focus Rack into a sealed 512 B snap_file_v1 */
static u32 snap_capture_live(volatile struct snap_data *d, struct snap_file_v1 *out) {
    snap_zero_bytes(out, (u32)sizeof(*out));
    out->magic   = SNAP_MAGIC;
    out->version = SNAP_VERSION;
    out->flags   = (__atomic_load_n(&d->auto_save_on, __ATOMIC_ACQUIRE) != 0u) ? SNAP_FLAG_AUTO_ON : 0u;
    out->seq     = d->seq + 1u;
    out->sysmode = read_sysmode();

    u32 cnt = 0u;
    for (u32 pid = 0u; pid < SNAP_NPEERS && cnt < SNAP_MAX_ENTRIES; pid++) {
        u32 r = 0u, rv = 0u, mag = 0u;
        if (!target_read_peer(pid, &r, &rv, &mag)) continue;
        /* Never record forbidden one-shot trigger rows into the persistent snapshot! */
        if (!snap_peer_row_safe(pid, r)) continue;
        struct snap_peer_entry *e = &out->entries[cnt++];
        e->peer_id  = (u8)pid;
        e->row_idx  = (u8)r;
        e->flags    = (u8)(SNAP_EF_VALID | (((SNAP_PEERS[pid].flags & SNAP_PF_STILLS_ONLY) != 0u) ? SNAP_EF_STILLS_ONLY : 0u));
        e->reserved = 0u;
        e->raw_val  = rv;
        e->leaf_va  = SNAP_PEERS[pid].leaf_va;
        e->magic    = mag;
    }
    out->entry_count = cnt;

    u32 total_mods = cnt;
    struct snap_slate_meta sl;
    if (target_read_slate(&sl) && sl.present) {
        out->flags          |= SNAP_FLAG_HAS_SLATE;
        out->slate_roll     = sl.roll;
        out->slate_scene    = sl.scene;
        out->slate_take     = sl.take;
        out->slate_auto_log = sl.auto_log;
        total_mods++;
    }
    struct snap_rack_meta rk;
    if (target_read_rack(&rk) && rk.present) {
        out->flags          |= SNAP_FLAG_HAS_RACK;
        out->rack_has_a     = rk.has_a;
        out->rack_has_b     = rk.has_b;
        out->rack_point_a   = rk.point_a;
        out->rack_point_b   = rk.point_b;
        out->rack_speed_idx = rk.speed_idx;
        out->rack_lim_en    = rk.lim_en;
        out->rack_lens_id   = rk.lens_id;
        total_mods++;
    }

    snap_file_seal(out);
    return total_mods;
}

/* Replay a verified snap_file_v1 across loaded peers with strict mode/REC/bounds safety guards */
static u32 snap_replay_verified(volatile struct snap_data *d, const struct snap_file_v1 *f,
                                u32 is_boot, u32 *out_applied, u32 *out_skipped) {
    u32 applied = 0u, skipped = 0u;
    u32 sm  = read_sysmode();
    u32 rec = read_rec_status();
    if (rec != 0u) {
        d->rec_blocks++;
        if (out_applied) *out_applied = 0u;
        if (out_skipped) *out_skipped = f->entry_count;
        return 0u;
    }
    /* Boot Auto-Restore strictly requires STILLS (sysmode == 2) & REC idle! */
    if (is_boot != 0u && sm != 2u) {
        d->stills_skips++;
        if (out_applied) *out_applied = 0u;
        if (out_skipped) *out_skipped = f->entry_count;
        return 0u;
    }

    u32 cnt = (f->entry_count <= SNAP_MAX_ENTRIES) ? f->entry_count : SNAP_MAX_ENTRIES;
    for (u32 i = 0u; i < cnt; i++) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;
        const struct snap_peer_entry *e = &f->entries[i];
        if ((e->flags & SNAP_EF_VALID) == 0u || e->peer_id >= SNAP_NPEERS) {
            skipped++;
            continue;
        }
        /* Cross-check leaf VA & magic against compiled Ver. 2.01 table! */
        const struct snap_peer_desc *pd = &SNAP_PEERS[e->peer_id];
        if (e->leaf_va != pd->leaf_va ||
            (e->magic != pd->magic && (pd->magic2 == 0u || e->magic != pd->magic2))) {
            skipped++;
            continue;
        }
        if (!snap_peer_row_safe((u32)e->peer_id, (u32)e->row_idx)) {
            skipped++;
            continue;
        }
        if (!snap_peer_mode_allowed((u32)e->peer_id, sm, rec)) {
            d->stills_skips++;
            skipped++;
            continue;
        }
        int ar = target_apply_peer((u32)e->peer_id, (u32)e->row_idx, e->raw_val, sm, rec);
        if (ar == 1) {
            applied++;
        } else if (ar == 0) {
            skipped++;
        }
        /* ar == 2 means peer already matched saved value (clean no-op) */
    }

    if ((f->flags & SNAP_FLAG_HAS_SLATE) != 0u) {
        struct snap_slate_meta sl;
        sl.present  = 1u;
        sl.roll     = f->slate_roll;
        sl.scene    = f->slate_scene;
        sl.take     = f->slate_take;
        sl.auto_log = f->slate_auto_log;
        if (target_apply_slate(&sl) == 1) applied++;
    }

    if ((f->flags & SNAP_FLAG_HAS_RACK) != 0u) {
        struct snap_rack_meta rk;
        rk.present   = 1u;
        rk.has_a     = f->rack_has_a;
        rk.has_b     = f->rack_has_b;
        rk.point_a   = f->rack_point_a;
        rk.point_b   = f->rack_point_b;
        rk.speed_idx = f->rack_speed_idx;
        rk.lim_en    = f->rack_lim_en;
        rk.lens_id   = f->rack_lens_id;
        if (target_apply_rack(&rk) == 1) applied++;
    }

    if (out_applied) *out_applied = applied;
    if (out_skipped) *out_skipped = skipped;
    return 1u;
}

static int snap_do_save_slot(volatile struct snap_data *d, u32 slot, u32 emit_toast_flag, u32 is_auto) {
    if (__atomic_exchange_n(&d->io_busy, 1u, __ATOMIC_ACQ_REL) != 0u) return 0;

    struct snap_file_v1 snap;
    u32 n_mods = snap_capture_live(d, &snap);
    u32 state_crc = snap_compute_state_crc(&snap);

    /* Zero-wear fast path for background auto-save: 0 SD writes if state CRC unchanged! */
    if (is_auto != 0u && d->has_saved_crc != 0u && state_crc == d->last_saved_state_crc) {
        d->auto_skips++;
        __atomic_store_n(&d->io_busy, 0u, __ATOMIC_RELEASE);
        return 2; /* skipped unchanged */
    }

    u32 jlen = snap_format_json((char *)d->json_buf, SNAP_JSON_MAX, &snap, slot);
    int ok = target_sd_write_slot(d, slot, &snap, (const char *)d->json_buf, jlen);
    if (ok) {
        d->seq = snap.seq;
        snap_copy_bytes((void *)&d->last_snap, &snap, (u32)sizeof(snap));
        d->last_saved_mods = n_mods;
        d->save_ok++;
        if (slot == SNAP_SLOT_MAIN) {
            d->last_saved_state_crc = state_crc;
            d->has_saved_crc = 1u;
            if (is_auto != 0u) d->auto_writes++;
        } else if (slot == SNAP_SLOT_A) {
            d->slot_a_saves++;
        } else if (slot == SNAP_SLOT_B) {
            d->slot_b_saves++;
        }
        if (emit_toast_flag != 0u) {
            char tbuf[48];
            const char *verb = (slot == SNAP_SLOT_A) ? "SLOT A SAVED"
                             : (slot == SNAP_SLOT_B) ? "SLOT B SAVED"
                                                     : "SESSION SAVED";
            snap_format_count_toast(tbuf, verb, n_mods);
            snap_emit_toast(tbuf, UX_PRIO_ACTION, UX_ACCENT_TEAL, SNAP_TOAST_STD_MS);
        }
    } else {
        d->save_fail++;
        if (emit_toast_flag != 0u) {
            snap_emit_toast("SESSION * NO SD CARD", UX_PRIO_WARN, UX_ACCENT_WARN, SNAP_TOAST_WARN_MS);
        }
    }
    __atomic_store_n(&d->io_busy, 0u, __ATOMIC_RELEASE);
    return ok;
}

static int snap_do_restore_slot(volatile struct snap_data *d, u32 slot, u32 is_boot) {
    if (read_rec_status() != 0u) {
        d->rec_blocks++;
        if (is_boot == 0u) {
            snap_emit_toast("SESSION * STOP REC FIRST", UX_PRIO_WARN, UX_ACCENT_WARN, SNAP_TOAST_WARN_MS);
        }
        return 0;
    }
    if (is_boot != 0u && read_sysmode() != 2u) {
        return -2; /* defer boot auto-restore until STILLS idle */
    }
    if (__atomic_exchange_n(&d->io_busy, 1u, __ATOMIC_ACQ_REL) != 0u) return 0;

    struct snap_file_v1 f;
    int rr = target_sd_read_slot(d, slot, &f);
    if (rr == 0) {
        __atomic_store_n(&d->io_busy, 0u, __ATOMIC_RELEASE);
        if (is_boot == 0u) {
            d->restore_fail++;
            snap_emit_toast("SESSION * NO SAVED FILE", UX_PRIO_WARN, UX_ACCENT_WARN, SNAP_TOAST_WARN_MS);
        }
        return 0;
    }
    if (rr < 0 || !snap_file_verify(&f)) {
        d->crc_rejects++;
        d->restore_fail++;
        __atomic_store_n(&d->io_busy, 0u, __ATOMIC_RELEASE);
        snap_emit_toast("SESSION * CRC ERROR", UX_PRIO_WARN, UX_ACCENT_WARN, SNAP_TOAST_WARN_MS);
        return -1;
    }

    if (is_boot != 0u) {
        u32 want_auto = ((f.flags & SNAP_FLAG_AUTO_ON) != 0u) ? 1u : 0u;
        __atomic_store_n(&d->auto_save_on, want_auto, __ATOMIC_RELEASE);
        target_sync_auto_row_label(d);
        if (f.seq > d->seq) d->seq = f.seq;
        if (want_auto == 0u) {
            /* User persisted Auto-Save/Restore OFF -> respect it and do not auto-replay! */
            d->last_saved_state_crc = snap_compute_state_crc(&f);
            d->has_saved_crc = 1u;
            __atomic_store_n(&d->io_busy, 0u, __ATOMIC_RELEASE);
            return 2;
        }
    }

    u32 applied = 0u, skipped = 0u;
    (void)snap_replay_verified(d, &f, is_boot, &applied, &skipped);
    d->last_restored_mods = applied;
    d->restore_ok++;
    if (slot == SNAP_SLOT_A) d->slot_a_loads++;
    else if (slot == SNAP_SLOT_B) d->slot_b_loads++;

    /* Seed zero-wear fingerprint from live post-restore state so next 3s tick does 0 SD writes */
    if (slot == SNAP_SLOT_MAIN) {
        struct snap_file_v1 live_post;
        (void)snap_capture_live(d, &live_post);
        d->last_saved_state_crc = snap_compute_state_crc(&live_post);
        d->has_saved_crc = 1u;
    }

    __atomic_store_n(&d->io_busy, 0u, __ATOMIC_RELEASE);

    if (is_boot == 0u || applied > 0u) {
        char tbuf[48];
        const char *verb = (slot == SNAP_SLOT_A) ? "SLOT A LOADED"
                         : (slot == SNAP_SLOT_B) ? "SLOT B LOADED"
                                                 : "SESSION RESTORED";
        snap_format_count_toast(tbuf, verb, applied);
        snap_emit_toast(tbuf, UX_PRIO_ACTION, UX_ACCENT_TEAL, SNAP_TOAST_STD_MS);
    }
    return 1;
}

static void snap_execute_cmd(volatile struct snap_data *d, u32 cmd) {
    ensure_defaults(d);
    /* Any explicit manual menu action supersedes a deferred boot auto-restore! */
    __atomic_store_n(&d->boot_restored, 1u, __ATOMIC_RELEASE);
    if (cmd == SNAP_CMD_PERSIST_AUTO) {
        (void)snap_do_save_slot(d, SNAP_SLOT_MAIN, 0u, 0u);
        return;
    }
    if (cmd == SNAP_CMD_TOGGLE_AUTO) {
        u32 cur = __atomic_load_n(&d->auto_save_on, __ATOMIC_ACQUIRE);
        u32 nxt = (cur != 0u) ? 0u : 1u;
        __atomic_store_n(&d->auto_save_on, nxt, __ATOMIC_RELEASE);
        target_sync_auto_row_label(d);
        /* Immediately persist toggled auto_save_restore flag to SESSION_STATE.BIN */
        (void)snap_do_save_slot(d, SNAP_SLOT_MAIN, 0u, 0u);
        snap_emit_toast(nxt ? "SESSION AUTO-SAVE * ON" : "SESSION AUTO-SAVE * OFF",
                        UX_PRIO_ACTION, nxt ? UX_ACCENT_TEAL : UX_ACCENT_SLATE, SNAP_TOAST_STD_MS);
        return;
    }
    if (cmd == SNAP_CMD_SAVE_MAIN) {
        (void)snap_do_save_slot(d, SNAP_SLOT_MAIN, 1u, 0u);
        return;
    }
    if (cmd == SNAP_CMD_RESTORE_MAIN) {
        (void)snap_do_restore_slot(d, SNAP_SLOT_MAIN, 0u);
        return;
    }
    if (cmd == SNAP_CMD_SAVE_SLOT_A) {
        (void)snap_do_save_slot(d, SNAP_SLOT_A, 1u, 0u);
        return;
    }
    if (cmd == SNAP_CMD_LOAD_SLOT_A) {
        (void)snap_do_restore_slot(d, SNAP_SLOT_A, 0u);
        return;
    }
    if (cmd == SNAP_CMD_SAVE_SLOT_B) {
        (void)snap_do_save_slot(d, SNAP_SLOT_B, 1u, 0u);
        return;
    }
    if (cmd == SNAP_CMD_LOAD_SLOT_B) {
        (void)snap_do_restore_slot(d, SNAP_SLOT_B, 0u);
        return;
    }
    if (cmd == SNAP_CMD_CLEAR_SAVED) {
        if (__atomic_exchange_n(&d->io_busy, 1u, __ATOMIC_ACQ_REL) == 0u) {
            int ok = target_sd_clear_main(d);
            d->has_saved_crc = 0u;
            d->last_saved_state_crc = 0u;
            if (ok) d->clears++;
            __atomic_store_n(&d->io_busy, 0u, __ATOMIC_RELEASE);
            snap_emit_toast(ok ? "SESSION * CLEARED" : "SESSION * NO SD CARD",
                            ok ? UX_PRIO_ACTION : UX_PRIO_WARN,
                            ok ? UX_ACCENT_SLATE : UX_ACCENT_WARN, SNAP_TOAST_STD_MS);
        }
    }
}

/* Single idle auto-save tick (callable directly from worker AND host/QEMU unit tests) */
static int snap_autosave_tick(volatile struct snap_data *d) {
    ensure_defaults(d);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
    if (__atomic_load_n(&d->auto_save_on, __ATOMIC_ACQUIRE) == 0u) return 0;
    if (read_rec_status() != 0u) {
        d->rec_blocks++;
        return 0;
    }
    return snap_do_save_slot(d, SNAP_SLOT_MAIN, 0u, 1u);
}

/* Single boot auto-restore step (runs ONCE when sysmode == 2 && rec_stat == 0) */
static int snap_boot_restore_step(volatile struct snap_data *d) {
    ensure_defaults(d);
    if (__atomic_load_n(&d->boot_restored, __ATOMIC_ACQUIRE) != 0u) return 0;
    int r = snap_do_restore_slot(d, SNAP_SLOT_MAIN, 1u);
    if (r == -2) {
        /* Still in Movie/REC or booting; keep waiting cleanly */
        d->boot_wait_ticks++;
        return -2;
    }
    __atomic_store_n(&d->boot_restored, 1u, __ATOMIC_RELEASE);
    return r;
}

/*
 * Detached background worker (spawned at L37 load via snap_boot_kick & idempotently on menu open):
 *   1. Sleeps ~1.2 s (24 x 50 ms, interruptible by shutdown or manual menu cmd) so sibling L37 peers load.
 *   2. Executes Boot Auto-Restore ONCE when sysmode == 2 && rec_stat == 0.
 *   3. Loops at 50 ms cadence: services manual menu commands immediately + runs Zero-Wear Auto-Save every 3 s.
 *   4. Exits cleanly within <= 50 ms when L38 sets d->shutdown = 1!
 */
__attribute__((used))
void *snap_worker_main(void *arg) {
    (void)arg;
    volatile struct snap_data *d = DATA();
    ensure_defaults(d);
    __atomic_store_n(&d->worker_state, SNAP_WORKER_RUNNING, __ATOMIC_RELEASE);

    /* Phase 1: ~1.2 s settle window (24 x 50 ms) */
    for (u32 t = 0u; t < 24u; t++) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) goto done;
        u32 cmd = __atomic_exchange_n(&d->cmd_pending, SNAP_CMD_NONE, __ATOMIC_ACQ_REL);
        if (cmd != SNAP_CMD_NONE) {
            snap_execute_cmd(d, cmd);
        }
        sleep_ms(50u);
    }

    /* Phase 2: Steady-state boot restore + 3 s zero-wear auto-save + command pump */
    u32 auto_ticks = 0u;
    u32 resume_holdoff = 0u;
#ifndef HOST_TEST
    long prev_susp = -1L;
    long prev_rt   = -1L;
#endif
    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;

#ifndef HOST_TEST
        {
            /* Suspend-to-RAM wake-settle guard: hold off SD auto-save/restore for 5.0 s
               when CLOCK_BOOTTIME - CLOCK_MONOTONIC or CLOCK_REALTIME jumps across suspend,
               letting SD-TRAN remount + cp_wake_heal finish cleanly first. */
            struct { long sec; long nsec; } tb, tm, tr;
            int wake_hit = 0;
            if (sc2(SNAP_NR_CLOCK_GETTIME, 7L /* CLOCK_BOOTTIME */, (long)&tb) == 0L &&
                sc2(SNAP_NR_CLOCK_GETTIME, 1L /* CLOCK_MONOTONIC */, (long)&tm) == 0L) {
                long susp = ((tb.sec - tm.sec) << 10) + ((tb.nsec - tm.nsec) >> 20);
                if (prev_susp >= 0L && susp > prev_susp + 512L) wake_hit = 1;
                prev_susp = susp;
            }
            if (sc2(SNAP_NR_CLOCK_GETTIME, 0L /* CLOCK_REALTIME */, (long)&tr) == 0L) {
                if (prev_rt >= 0L && (tr.sec < prev_rt - 1L || tr.sec > prev_rt + 2L)) wake_hit = 1;
                prev_rt = tr.sec;
            }
            if (wake_hit) {
                auto_ticks = 0u;
                resume_holdoff = 100u; /* 100 x 50 ms = 5.0 s */
            }
        }
#endif

        u32 cmd = __atomic_exchange_n(&d->cmd_pending, SNAP_CMD_NONE, __ATOMIC_ACQ_REL);
        if (cmd != SNAP_CMD_NONE) {
            snap_execute_cmd(d, cmd);
        }

        if (resume_holdoff > 0u) {
            resume_holdoff--;
        } else if (__atomic_load_n(&d->boot_restored, __ATOMIC_ACQUIRE) == 0u) {
            (void)snap_boot_restore_step(d);
        } else {
            auto_ticks++;
            if (auto_ticks >= 60u) { /* 60 * 50 ms = 3.0 s */
                auto_ticks = 0u;
                (void)snap_autosave_tick(d);
            }
        }

        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;
        sleep_ms(50u);
    }

done:
    __atomic_store_n(&d->worker_state, SNAP_WORKER_STOPPED, __ATOMIC_RELEASE);
    d->worker_exits++;
    return (void *)0;
}

/* Called once by Level 37 loader right after wiring leaf pointers (safe no-op if pthread unavailable!) */
__attribute__((used))
void snap_boot_kick(void) {
    volatile struct snap_data *d = DATA();
    ensure_defaults(d);
    /* Wave 52F: Zero idle background polling when POSIX /mnt/sd is unmounted on Ver. 2.01! */
#ifndef HOST_TEST
    if (!snap_find_sd_root()) return;
#endif
    (void)ensure_worker_started(d);
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (`snap_avail` pinned @ +0x40 for leaf+0xA8!)
 *   - snap_get() is 100% lock-free (0 svc, 0 bl, 0 blr — verified by Capstone!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 snap_avail(void) {
    ensure_labels();
#ifndef HOST_TEST
    if (snap_find_sd_root()) (void)ensure_worker_started(DATA());
#else
    (void)ensure_worker_started(DATA());
#endif
    return 0u; /* 0 = ENABLED / AVAILABLE in Stills & Movie */
}

__attribute__((used, noinline))
u32 snap_cond(void) {
    ensure_labels();
    return 1u; /* 1 = VISIBLE */
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr — audited by Capstone!) */
__attribute__((used, noinline))
u32 snap_get(void) {
    volatile struct snap_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= SNAP_NROWS) return st - 1u;
    u32 last = d->last;
    return (last < SNAP_NROWS) ? last : 0u;
}

__attribute__((used, noinline))
void snap_set(u32 raw_val) {
    volatile struct snap_data *d = DATA();
    ensure_labels();
    if (raw_val < SNAP_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
u32 snap_commit(u32 alias) {
    volatile struct snap_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < SNAP_NROWS; i++) {
        if (SNAP_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= SNAP_NROWS && st >= 1u && st <= SNAP_NROWS) {
        idx = st - 1u;
    }
    if (idx >= SNAP_NROWS) return 0u;

    d->last = idx;
    u32 cmd = SNAP_CMD_NONE;
    switch (idx) {
        case SNAP_ROW_AUTO_TOGGLE: cmd = SNAP_CMD_TOGGLE_AUTO;  break;
        case SNAP_ROW_SAVE_NOW:    cmd = SNAP_CMD_SAVE_MAIN;    break;
        case SNAP_ROW_RESTORE_NOW: cmd = SNAP_CMD_RESTORE_MAIN; break;
        case SNAP_ROW_SAVE_SLOT_A: cmd = SNAP_CMD_SAVE_SLOT_A;  break;
        case SNAP_ROW_LOAD_SLOT_A: cmd = SNAP_CMD_LOAD_SLOT_A;  break;
        case SNAP_ROW_SAVE_SLOT_B: cmd = SNAP_CMD_SAVE_SLOT_B;  break;
        case SNAP_ROW_LOAD_SLOT_B: cmd = SNAP_CMD_LOAD_SLOT_B;  break;
        case SNAP_ROW_CLEAR_SAVED: cmd = SNAP_CMD_CLEAR_SAVED;  break;
        default: return 0u;
    }

    if (ensure_worker_started(d)) {
        if (cmd == SNAP_CMD_TOGGLE_AUTO) {
            /* Update auto_save_on + Row 0 menu label immediately so UI redraws on the very next frame;
             * offload the atomic SD write to the detached worker so UI thread never blocks on SD! */
            u32 cur = __atomic_load_n(&d->auto_save_on, __ATOMIC_ACQUIRE);
            u32 nxt = (cur != 0u) ? 0u : 1u;
            __atomic_store_n(&d->auto_save_on, nxt, __ATOMIC_RELEASE);
            __atomic_store_n(&d->boot_restored, 1u, __ATOMIC_RELEASE);
            target_sync_auto_row_label(d);
            snap_emit_toast(nxt ? "SESSION AUTO-SAVE * ON" : "SESSION AUTO-SAVE * OFF",
                            UX_PRIO_ACTION, nxt ? UX_ACCENT_TEAL : UX_ACCENT_SLATE, SNAP_TOAST_STD_MS);
            __atomic_store_n(&d->cmd_pending, SNAP_CMD_PERSIST_AUTO, __ATOMIC_RELEASE);
        } else {
            __atomic_store_n(&d->cmd_pending, cmd, __ATOMIC_RELEASE);
        }
    } else {
        /* Fallback when pthreads are absent (e.g. single-threaded QEMU smoke): run cleanly inline */
        snap_execute_cmd(d, cmd);
    }
    return 1u;
}
