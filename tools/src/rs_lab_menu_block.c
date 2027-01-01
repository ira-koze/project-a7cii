/*
 * rs_lab_menu_block.c -- Wave 46/49/51C: Unified "Rolling Shutter Lab" Native Radio-List Control
 *                        + One-Click Zero-NVRAM Movie SteadyShot Auto-Active/Restore
 *                        (`rs_lab_menu_c2_v1`, Levels 36/37/38 -- 100% RAM-Only, 0 NVRAM,
 *                        0 NAND, 0 B AP/CP RX Cave, 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Menu Placement (0 Collisions Across All 66+ Peer Modules, 0 Edits to Cinema Lab):
 *   - Native Menu : MENU > Shooting (Tab 2) > Image Stabilization (G10) > Rolling Shutter Lab
 *   - Donor Leaf  : didx = 0x0164, LEAF_VA = 0x05A76D70, grp = 355 (0x3DF8D40[0x164]=(355,356)),
 *                   stock en9 = 0 -> 1, stmv = (0,1) -> (1,1), scr = (0x02E1, 0x00D4),
 *                   icon60 -> 0xFFFFFFFF, sid = 0x0604 -> PATCHED_SID = 0x050C (pure-dead unique),
 *                   nrows = 3 -> 7, stock rows_ptr 0x05A0B410 left 100% untouched!
 *   - Dead Rows   : 7 sole-owned dead rows from dead leaf didx = 0x00F5 (0x05A11748, en9 = 0,
 *                   stays untouched), r[2..8] @ 0x059B3118..0x059B361F, aliases 777..783,
 *                   native stmv=(1,1), iconless (0xFFFFFFFF, 0xFFFFFFFF), RB-tree 244 -> 355:
 *                     Row 0 (777): "Off (Stock 27ms)"     -> LOW_RS_OFF + RS_GYRO_OFF
 *                     Row 1 (778): "Low-RS 9.75ms (FF)"   -> LOW_RS_ON  + RS_GYRO_OFF
 *                     Row 2 (779): "RS-Gyro 1.04x (4%)"   -> LOW_RS_OFF + RS_GYRO_104
 *                     Row 3 (780): "MAX: 9.75ms + 1.04x"  -> LOW_RS_ON  + RS_GYRO_104
 *                     Row 4 (781): "RS-Gyro 1.06x (6%)"   -> LOW_RS_OFF + RS_GYRO_106
 *                     Row 5 (782): "Horizon Lock +-10d"   -> LOW_RS_OFF + RS_GYRO_HL10
 *                     Row 6 (783): "Horizon Lock +-15d"   -> LOW_RS_OFF + RS_GYRO_HL15
 *
 * Dual-Mailbox Sentinel-Guarded CP DMA Sync (100% Volatile RAM-Only via libsencore.so):
 *   - Reads CP mailbox via sen_dma_transfer (64 B cache-line RMW, DMYL yield-aware) FIRST.
 *   - Writes LOW_RS_CTRL_REG (0x00117000) ONLY when (cur & 0xFFFFFF00) == 0x4C525300 ('LRS')
 *     (never clobbers Flagship 0x46460000 or unloaded 0x00000000!).
 *   - Writes RS_GYRO_CTRL_REG (0x00115980) ONLY when (cur & 0xFFFFFF00) == 0x52534700 ('RSG')
 *     (preserves all 60 sibling bytes in the 64 B cache line + mandatory post-DMA L1D+L2
 *     sen_control_cache_cp(1, line, 64) + readback verify + reverse-order rollback on fault!).
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef HOST_TEST
typedef unsigned long      u64;
typedef long               i64;
#else
typedef unsigned long long u64;
typedef long long          i64;
#endif
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_fn_t)(void);
typedef u64   (*sc_alloc_t)(u32 size, u32 *handle);
typedef u64   (*sc_free_t)(u32 handle);
typedef u32   (*sc_xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*sc_ccache_t)(int dir, u64 addr, u32 size);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef void  (*prop_notify_t)(u32 prop_id);
typedef u32   (*ipc_seq_t)(void);

struct rs_ipc_ss_in {
    u32 seq_hdr; /* Monotonic Cetus IPC sequence ID from appFw 0x0352d794 */
    u32 ss_val;  /* Ver. 2.01 Movie SteadyShot enum: 1=DynAct, 2=Active, 3=Std, 4=Off */
};
typedef void  (*ipc_ss_fn_t)(const struct rs_ipc_ss_in *in, u32 *out_err);

struct rs_label_slot {
    u32  va_a;
    u32  va_b;
    u32  exp_a;
    u32  exp_b;
    char text[24];
};

#ifndef RS_INLINE_HOST_POOL
#include "rs_lab_menu_pool.h"
#endif
#include "ux_toast_bus.h"
#include "natv_card_bus.h"
#include "scope_dmm_yield.h"

#define RS_LAB_MAGIC          0x424C5352u /* 'RSLB' */
#define RS_LAB_VERSION        1u
#define RS_LAB_NCHOICES       7u
#define RS_LAB_UX_SRC         61u         /* Non-overlapping NATV/UXMB source ID (after INSTAX=60) */

#define RS_LIBSC_MIN_RX       0x00014000UL
#define RS_DMM_MAX_RETRIES    10u
#define RS_DMM_RETRY_NS       15000000L   /* 15 ms */
#define RS_RAM_LO             0x400000000ULL
#define RS_RAM_HI             0x500000000ULL

/* Mode indices (0..6) */
#define RS_MODE_OFF           0u /* Off (Stock 27ms) */
#define RS_MODE_LOWRS         1u /* Low-RS 9.75ms (FF) */
#define RS_MODE_GYRO_104      2u /* RS-Gyro 1.04x (4%) */
#define RS_MODE_MAX_STACK     3u /* MAX: 9.75ms + 1.04x */
#define RS_MODE_GYRO_106      4u /* RS-Gyro 1.06x (6%) */
#define RS_MODE_HLOCK_10      5u /* Horizon Lock +-10d (1.32x safe crop) */
#define RS_MODE_HLOCK_15      6u /* Horizon Lock +-15d (1.46x safe crop) */

/* Ver. 2.01 PRM_setting_movie_steadyshot (0x0286860C -> 0x07E6F5C0) enum values */
#define RS_MSTEADY_DYN_ACTIVE 1u /* Dynamic active */
#define RS_MSTEADY_ACTIVE     2u /* Active (required for 8-strip RS-Gyro warper) */
#define RS_MSTEADY_STANDARD   3u /* Standard (8-strip EIS off) */
#define RS_MSTEADY_OFF        4u /* Off (8-strip EIS off) */
#define RS_MSTEADY_UNKNOWN    0xFFu

/* Telemetry error codes (dw[6]) */
#define RS_ERR_OK             0u
#define RS_ERR_BAD_ALIAS      1u
#define RS_ERR_REC_ACTIVE     2u
#define RS_ERR_BAD_SYSMODE    3u
#define RS_ERR_BUSY           4u
#define RS_ERR_NO_SENCORE     5u
#define RS_ERR_DMM_ALLOC      6u
#define RS_ERR_DMA_RD         7u
#define RS_ERR_DMA_WR         8u
#define RS_ERR_VERIFY         9u
#define RS_ERR_NO_DRV         10u /* Neither low_rs nor rs_gyro sentinel detected in CP RAM */
#define RS_ERR_NO_LRS         11u /* Selected mode needs low_rs_cp_c2_v1, sentinel absent */
#define RS_ERR_NO_RSG         12u /* Selected mode needs rs_gyro_rtmd_cp_c2_v1, sentinel absent */

/* Syscall numbers (Linux AArch64 ABI) */
#define RS_AT_FDCWD           (-100L)
#define RS_NR_OPENAT          56L
#define RS_NR_CLOSE           57L
#define RS_NR_READ            63L
#define RS_NR_PWRITE64        68L
#define RS_NR_NANOSLEEP       101L
#define RS_NR_MUNMAP          215L
#define RS_NR_MMAP            222L

#ifndef HOST_TEST
#define RS_DMB_ISH() __asm__ volatile("dmb ish" ::: "memory")
#define RS_DSB_SY()  __asm__ volatile("dsb sy"  ::: "memory")
#else
#define RS_DMB_ISH() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define RS_DSB_SY()  __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif

/* Standardized 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct rs_hdr {
    u32 magic, version;   /* +0x00: 'RSLB', +0x04: 1 */
    u64 base;             /* +0x08: appFw.so load base */
    u64 data;             /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;          /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;            /* +0x1c: (.text.2get) */
    u32 e_set;            /* +0x20: (.text.3set) */
    u32 e_commit;         /* +0x24: (.text.4commit) */
    u32 rows_off;         /* +0x28: offset of 5-row array inside pb_block */
    u32 nrows;            /* +0x2c: 5 */
    u32 e_cond;           /* +0x30: (.text.5cond) */
    u32 e_putback;        /* +0x34: (.text.6putback -- invoked by reclaim_pb_loader L38!) */
    u32 pad[2];           /* +0x38..+0x3f */
};
_Static_assert(sizeof(struct rs_hdr) == 0x40u, "rs_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct rs_hdr, e_avail)   == 0x18u, "e_avail @ +0x18");
_Static_assert(__builtin_offsetof(struct rs_hdr, e_putback) == 0x34u, "e_putback @ +0x34");

/*
 * 4 KB anonymous RW volatile control page (H.data)
 *   dw[0..5]:  staged, gets, commits, last, label, label_id (reclaim_pb_loader summary)
 *   dw[6..19]: err, last_sm, last_alias, cur_mode, ok_cnt, fail_cnt,
 *              lrs_present, rsg_present, lrs_reg_val, rsg_reg_val,
 *              lrs_writes, rsg_writes, busy, toast_sent (-DPB_DATA_WORDS=20)
 */
struct rs_data {
    volatile u32 staged;          /* dw[0]  +0x00 */
    volatile u32 gets;            /* dw[1]  +0x04 */
    volatile u32 commits;         /* dw[2]  +0x08 */
    volatile u32 last;            /* dw[3]  +0x0c */
    volatile u32 label;           /* dw[4]  +0x10 */
    volatile u32 label_id;        /* dw[5]  +0x14 */
    volatile u32 err;             /* dw[6]  +0x18 */
    volatile u32 last_sm;         /* dw[7]  +0x1c */
    volatile u32 last_alias;      /* dw[8]  +0x20 */
    volatile u32 cur_mode;        /* dw[9]  +0x24: 0..4 (default 0 Off) */
    volatile u32 ok_cnt;          /* dw[10] +0x28 */
    volatile u32 fail_cnt;        /* dw[11] +0x2c */
    volatile u32 lrs_present;     /* dw[12] +0x30: 1 iff 'LRS*' sentinel detected @ 0x00117000 */
    volatile u32 rsg_present;     /* dw[13] +0x34: 1 iff 'RSG*' sentinel detected @ RS_GYRO_CTRL_REG */
    volatile u32 lrs_reg_val;     /* dw[14] +0x38: last read/verified LOW_RS_CTRL_REG */
    volatile u32 rsg_reg_val;     /* dw[15] +0x3c: last read/verified RS_GYRO_CTRL_REG */
    volatile u32 lrs_writes;      /* dw[16] +0x40: verified DMA writes to LOW_RS_CTRL_REG */
    volatile u32 rsg_writes;      /* dw[17] +0x44: verified DMA writes to RS_GYRO_CTRL_REG */
    volatile u32 busy;            /* dw[18] +0x48: ARMv8.0 LL/SC reentrancy guard */
    volatile u32 toast_sent;      /* dw[19] +0x4c */
    volatile u32 inited_mode;     /* +0x50: 0 until first read-only sync or commit */
    volatile u32 putback_calls;   /* +0x54 */
    u64          libobj_base;     /* +0x58 */
    u64          libsencore_base; /* +0x60 */
    u64          rec_labels[2u * RS_NLABELS]; /* +0x68..+0xe7: libObj makeText RecordPtrs */
    volatile u32 last_msteady;    /* +0xe8: last read PRM_setting_movie_steadyshot */
    volatile u32 saved_ss_mode;   /* +0xec: Wave 51C saved pre-Active SteadyShot (0=none, 3=Std, 4=Off) */
    volatile u32 ss_auto_switches;/* +0xf0: Wave 51C zero-NVRAM auto-switches to Active (2) */
    volatile u32 ss_restores;     /* +0xf4: Wave 51C zero-NVRAM restores back to saved Std/Off */
    volatile u32 ss_ipc_400c_cnt; /* +0xf8: Wave 51C Cetus IPC PID 0x400c (SS On/Off) calls */
    volatile u32 ss_ipc_400d_cnt; /* +0xfc: Wave 51C Cetus IPC PID 0x400d (Active EIS) calls */
};
_Static_assert(__builtin_offsetof(struct rs_data, cur_mode) == 0x24u, "cur_mode @ +0x24");
_Static_assert(sizeof(struct rs_data) <= 4096u, "rs_data must fit in 4 KB page");

/* ------------------------------------------------------------------ Pure Mode & Sentinel Logic (Target + Host) */

static u32 rs_mode_from_alias(u32 alias) {
    for (u32 i = 0u; i < RS_LAB_NCHOICES; i++) {
        if (RS_ALIASES[i] == alias) return i;
    }
    return 99u;
}

static u32 rs_want_lrs_for_mode(u32 mode) {
    return (mode == RS_MODE_LOWRS || mode == RS_MODE_MAX_STACK) ? RS_LOW_RS_ON : RS_LOW_RS_OFF;
}

static u32 rs_want_rsg_for_mode(u32 mode) {
    if (mode == RS_MODE_GYRO_104 || mode == RS_MODE_MAX_STACK) return RS_GYRO_104;
    if (mode == RS_MODE_GYRO_106) return RS_GYRO_106;
    if (mode == RS_MODE_HLOCK_10) return RS_GYRO_HL10;
    if (mode == RS_MODE_HLOCK_15) return RS_GYRO_HL15;
    return RS_GYRO_OFF;
}

static u32 rs_lrs_sentinel_ok(u32 val) {
    return ((val & RS_LOW_RS_SENTINEL_MASK) == RS_LOW_RS_SENTINEL_VAL) ? 1u : 0u;
}

static u32 rs_rsg_sentinel_ok(u32 val) {
    return ((val & RS_GYRO_SENTINEL_MASK) == RS_GYRO_SENTINEL_VAL) ? 1u : 0u;
}

static u32 rs_mode_from_regs(u32 lrs_present, u32 lrs_val, u32 rsg_present, u32 rsg_val) {
    u32 lrs_on   = (lrs_present && lrs_val == RS_LOW_RS_ON) ? 1u : 0u;
    u32 rsg_104  = (rsg_present && rsg_val == RS_GYRO_104)  ? 1u : 0u;
    u32 rsg_106  = (rsg_present && rsg_val == RS_GYRO_106)  ? 1u : 0u;
    u32 rsg_hl10 = (rsg_present && rsg_val == RS_GYRO_HL10) ? 1u : 0u;
    u32 rsg_hl15 = (rsg_present && rsg_val == RS_GYRO_HL15) ? 1u : 0u;
    if (lrs_on && (rsg_104 || rsg_106)) return RS_MODE_MAX_STACK;
    if (rsg_hl10) return RS_MODE_HLOCK_10;
    if (rsg_hl15) return RS_MODE_HLOCK_15;
    if (lrs_on)   return RS_MODE_LOWRS;
    if (rsg_104)  return RS_MODE_GYRO_104;
    if (rsg_106)  return RS_MODE_GYRO_106;
    return RS_MODE_OFF;
}

static u32 rs_steadyshot_active_ok(u32 msteady) {
    return (msteady == RS_MSTEADY_ACTIVE || msteady == RS_MSTEADY_DYN_ACTIVE) ? 1u : 0u;
}

static u32 rs_mode_needs_active_ss(u32 mode) {
    return (mode == RS_MODE_GYRO_104 || mode == RS_MODE_MAX_STACK ||
            mode == RS_MODE_GYRO_106 || mode == RS_MODE_HLOCK_10 ||
            mode == RS_MODE_HLOCK_15) ? 1u : 0u;
}

/* Ver. 2.01 jump table 0x048b1778 on rec_status_procam (0x07E54C38):
 * 0/3/4 = Standby (ENABLED!), 1 = REC Start, 2 = REC Active. */
static u32 rs_is_rec_active(u32 rec) {
    return (rec == 1u || rec == 2u) ? 1u : 0u;
}

/* ------------------------------------------------------------------ Platform Layer (Target AArch64 vs HOST_TEST) */

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used, visibility("hidden")))
#else
__attribute__((used, visibility("hidden")))
#endif
static const volatile struct rs_hdr H = {
    RS_LAB_MAGIC, RS_LAB_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, RS_LAB_NCHOICES, 0u, 0u,
    { 0u, 0u }
};
#define FN(type, addr) ((type)(H.base + (addr)))
#define DATA()         ((volatile struct rs_data *)(u64)H.data)

__attribute__((used))
void *memcpy(void *dst, const void *src, unsigned long n) {
    volatile u8 *d = (volatile u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (unsigned long i = 0UL; i < n; i++) d[i] = s[i];
    return dst;
}

__attribute__((used))
void *memset(void *dst, int c, unsigned long n) {
    volatile u8 *d = (volatile u8 *)dst;
    for (unsigned long i = 0UL; i < n; i++) d[i] = (u8)c;
    return dst;
}

static inline i64 rs_sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static int rs_prologue_ok(u64 base, u64 off, const u32 *want, u32 n) {
    if (base < 0x10000UL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != want[k]) return 0;
    }
    return 1;
}

static int rs_parse_hex(const char *s, u64 *out, const char **end) {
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

static int rs_ends_with(const char *s, u32 n, const char *suf, u32 m) {
    if (m > n) return 0;
    for (u32 i = 0u; i < m; i++) {
        if (s[n - m + i] != suf[i]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static void rs_find_lib_bases(u64 *out_obj, u64 *out_sc) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_obj[]  = "/libObj.so";
    static const char s_sc[]   = "/libsencore.so";
    volatile struct rs_data *d = DATA();
    u64 c_obj = __atomic_load_n(&d->libobj_base, __ATOMIC_ACQUIRE);
    u64 c_sc  = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (c_obj && c_sc) {
        if (out_obj) *out_obj = c_obj;
        if (out_sc)  *out_sc  = c_sc;
        return;
    }

    i64 fd = rs_sc6(RS_NR_OPENAT, RS_AT_FDCWD, (i64)(u64)s_maps, 0L, 0L, 0L, 0L);
    if (fd < 0) {
        if (out_obj) *out_obj = c_obj;
        if (out_sc)  *out_sc  = c_sc;
        return;
    }

    u8 rbuf[512];
    char line[256];
    u32 ln = 0u;
    int over = 0;
    u64 obj_b = c_obj;
    u64 sc_b  = c_sc;

    for (;;) {
        i64 r = rs_sc6(RS_NR_READ, fd, (i64)(u64)rbuf, (i64)sizeof(rbuf), 0L, 0L, 0L);
        if (r <= 0) break;
        for (i64 i = 0; i < r; i++) {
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
                if (rs_parse_hex(p, &lo, &p) && *p == '-' && rs_parse_hex(p + 1, &hi, &p) && *p == ' ') {
                    const char *perms = p + 1;
                    if (perms[0] && perms[1] && perms[2] && perms[3] && perms[4] == ' ') {
                        if (rs_parse_hex(perms + 5, &foff, &p)) {
                            if (!obj_b && foff == 0UL && perms[0] == 'r' && perms[2] == 'x' &&
                                rs_ends_with(line, ln, s_obj, 10u)) {
                                obj_b = lo;
                            }
                            if (!sc_b && foff == 0UL && perms[0] == 'r' && perms[2] == 'x' &&
                                lo + RS_LIBSC_MIN_RX <= hi && rs_ends_with(line, ln, s_sc, 14u)) {
                                sc_b = lo;
                            }
                        }
                    }
                }
            }
            ln = 0u;
            over = 0;
        }
    }
    (void)rs_sc6(RS_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);

    if (obj_b && *(const volatile u32 *)obj_b == 0x464c457fu) {
        __atomic_store_n(&d->libobj_base, obj_b, __ATOMIC_RELEASE);
    } else {
        obj_b = 0UL;
    }
    if (sc_b && *(const volatile u32 *)sc_b == 0x464c457fu) {
        __atomic_store_n(&d->libsencore_base, sc_b, __ATOMIC_RELEASE);
    } else {
        sc_b = 0UL;
    }
    if (out_obj) *out_obj = obj_b;
    if (out_sc)  *out_sc  = sc_b;
}

struct rs_sc_io {
    sc_alloc_t  alloc;
    sc_free_t   free_;
    sc_xfer_t   xfer;
    sc_ccache_t ccache;
};

static int rs_resolve_sencore(u64 sb, struct rs_sc_io *io) {
    if (sb &&
        rs_prologue_ok(sb, LIBSC_ALLOC,  G_SC_ALLOC,  4u) &&
        rs_prologue_ok(sb, LIBSC_FREE,   G_SC_FREE,   4u) &&
        rs_prologue_ok(sb, LIBSC_CCACHE, G_SC_CCACHE, 4u) &&
        rs_prologue_ok(sb, LIBSC_XFER,   G_SC_XFER,   4u)) {
        io->alloc  = (sc_alloc_t)(sb + LIBSC_ALLOC);
        io->free_  = (sc_free_t)(sb + LIBSC_FREE);
        io->ccache = (sc_ccache_t)(sb + LIBSC_CCACHE);
        io->xfer   = (sc_xfer_t)(sb + LIBSC_XFER);
        return 1;
    }
    if (!rs_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) return 0;
    dlsym_t ds = FN(dlsym_t, APPFW_DLSYM);
    static const char s_alloc[]  = "_Z9dmm_allocjPj";
    static const char s_free[]   = "_Z8dmm_freej";
    static const char s_xfer[]   = "sen_dma_transfer";
    static const char s_ccache[] = "_Z20sen_control_cache_cpimj";
    io->alloc  = (sc_alloc_t)ds((void *)0, s_alloc);
    io->free_  = (sc_free_t)ds((void *)0, s_free);
    io->xfer   = (sc_xfer_t)ds((void *)0, s_xfer);
    io->ccache = (sc_ccache_t)ds((void *)0, s_ccache);
    return (io->alloc && io->free_ && io->xfer && io->ccache) ? 1 : 0;
}

static u32 read_sysmode(void) {
    if (H.base < 0x10000UL) return 0u;
    if (!rs_prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 2u)) return 0u;
    u32 *p = FN(mode_fn_t, APPFW_SYSTEM_MODE)();
    return p ? *p : 0u;
}

static u32 read_rec_status(void) {
    if (H.base < 0x10000UL) return 1u; /* fail-closed */
    if (!rs_prologue_ok(H.base, APPFW_REC_STAT_FN, G_RECSTAT, 2u)) return 1u;
    u32 *p = FN(mode_fn_t, APPFW_REC_STAT_FN)();
    return p ? *p : 1u;
}

static u32 read_movie_steadyshot(void) {
    if (H.base < 0x10000UL) return RS_MSTEADY_UNKNOWN;
    if (!rs_prologue_ok(H.base, APPFW_MOVIE_STEADYSHOT, G_MSTEADY, 4u)) return RS_MSTEADY_UNKNOWN;
    u32 *p = FN(mode_fn_t, APPFW_MOVIE_STEADYSHOT)();
    return p ? *p : RS_MSTEADY_UNKNOWN;
}

static void rs_sleep_retry(void) {
    struct { i64 sec; i64 nsec; } ts = { 0L, RS_DMM_RETRY_NS };
    (void)rs_sc6(RS_NR_NANOSLEEP, (i64)(u64)&ts, 0L, 0L, 0L, 0L, 0L);
}

static void rs_kick_draw_state_b(void) {
    if (H.base < 0x10000UL) return;
    if (rs_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 4u)) {
        u64 dsb_va = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
        if (dsb_va == H.base + APPFW_DRAW_STATE_B_OFF) {
            volatile u32 *p_dsb = (volatile u32 *)dsb_va;
            u32 cur = __atomic_load_n(p_dsb, __ATOMIC_ACQUIRE);
            while (cur > 1u && cur <= 3u) {
                if (__atomic_compare_exchange_n(p_dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                    return;
                }
            }
        }
    }
}

static int rs_cetus_ready(void) {
    if (H.base < 0x10000UL) return 0;
    return (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) >= 0x10000UL) ? 1 : 0;
}

/*
 * Wave 51C Zero-NVRAM Movie SteadyShot Setter (`SID 0x0603`, `0x07E6F5C0`):
 *   Disassembly-proven on Ver. 2.01 appFw.so + cpapp-b.bin:
 *   - NEVER calls Sony's native SET/COMMIT (`0x01bfb494` / `0x0256aba0` / `0x0256aae0`),
 *     `PROP_NOTIFY1(0x0603)` (`0x02506ff0`), or `0x02490e18` -> `0x02f3b170`, all of which
 *     set bit `0x0603` in Backup dirty bitmask `0x088540d0` -> `0x02f3a11c` -> `Backup_write`!
 *   - Instead executes 3 strictly volatile, zero-NVRAM operations:
 *       1. Updates `0x07E6F5C0` (+ optional shadow `*[0x07E6F5D0]`) after verifying leaf
 *          inhibit `[0x07E6F5DC] == 0` and target option inhibit (`+0x17/+0x18/+0x19 == 0`).
 *       2. Sends synchronous Cetus IPC PID `0x400c` (`0x034cd648` -> `cpapp 0x00354c80` ->
 *          `[0x0165a720+0xb34]`) & PID `0x400d` (`0x034cd688` -> `cpapp 0x00354cc8` ->
 *          `[0x0165a720+0xb38]`), plus `PROP_NOTIFY2(0x0603)` (`0x02506218`, whose SOLE
 *          observer `0x0247da74` queues `model::sequence_set_steadyshot_movie`, 0 NVRAM!).
 *       3. Atomically sets bit `0x0603` (word 24, bit 3) ONLY in UI dirty bitmasks
 *          `0x07E4DC70` & `0x07E4D308` (NEVER `0x088540D0`!) + kicks drawStateB so Sony's
 *          native LiveView `Active` SteadyShot HUD icon flips immediately!
 */
__attribute__((noinline))
static int rs_set_movie_steadyshot_zero_nvram(u32 new_ss, u32 cur_ss, u32 send_ipc) {
    if (H.base < 0x10000UL) return 0;
    if (new_ss != RS_MSTEADY_ACTIVE && new_ss != RS_MSTEADY_STANDARD && new_ss != RS_MSTEADY_OFF) {
        return 0;
    }
    if (!rs_prologue_ok(H.base, APPFW_MOVIE_STEADYSHOT, G_MSTEADY, 4u) ||
        !rs_prologue_ok(H.base, APPFW_MSTEADY_META_FN, G_MSTEADY_META, 4u)) {
        return 0;
    }

    u64 meta_va = H.base + APPFW_MSTEADY_META_OFF;
    if (send_ipc) {
        if (!rs_cetus_ready()) return 0;
        if (*(const volatile u8 *)(meta_va + 0x14UL) != 0u) return 0;
        u64 row_inh_off = (new_ss == RS_MSTEADY_ACTIVE)   ? 0x17UL :
                          (new_ss == RS_MSTEADY_STANDARD) ? 0x18UL : 0x19UL;
        if (*(const volatile u8 *)(meta_va + row_inh_off) != 0u) return 0;
        if (!rs_prologue_ok(H.base, APPFW_IPC_SEQ_FN, G_IPC_SEQ, 6u) ||
            !rs_prologue_ok(H.base, APPFW_PID_400C,   G_PID_400C, 6u) ||
            !rs_prologue_ok(H.base, APPFW_PID_400D,   G_PID_400D, 6u)) {
            return 0;
        }
    }

    u64 shad_va = *(const volatile u64 *)(meta_va + 0x08UL);
    if (shad_va >= 0x10000UL && shad_va < 0xffffffffffff0000UL && (shad_va & 3UL) == 0UL) {
        volatile u32 *cand = (volatile u32 *)shad_va;
        if (__atomic_load_n(cand, __ATOMIC_ACQUIRE) == cur_ss) {
            __atomic_store_n(cand, new_ss, __ATOMIC_RELEASE);
        }
    }
    __atomic_store_n((volatile u32 *)(H.base + APPFW_MSTEADY_VAL_OFF), new_ss, __ATOMIC_RELEASE);
    RS_DMB_ISH();

    if (send_ipc) {
        volatile struct rs_data *d = DATA();
        u32 seq = FN(ipc_seq_t, APPFW_IPC_SEQ_FN)();
        if (seq == 0u) seq = 0x80000001u;

        struct rs_ipc_ss_in in;
        u32 err_c = 1u, err_d = 1u;
        in.seq_hdr = seq;
        in.ss_val  = new_ss;
        FN(ipc_ss_fn_t, APPFW_PID_400C)(&in, &err_c);
        d->ss_ipc_400c_cnt++;

        in.seq_hdr = seq;
        in.ss_val  = new_ss;
        FN(ipc_ss_fn_t, APPFW_PID_400D)(&in, &err_d);
        d->ss_ipc_400d_cnt++;

        /* Fire PROP_NOTIFY2(0x0603) ONLY (SOLE observer 0x0247da74 -> event 0x00DA; 0 NVRAM!). */
        if (*(const volatile u8 *)(H.base + APPFW_PROP_READY1) != 0u &&
            *(const volatile u8 *)(H.base + APPFW_PROP_READY2) != 0u &&
            *(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS) != 0UL &&
            rs_prologue_ok(H.base, APPFW_PROP_NOTIFY2, G_PROP2, 2u)) {
            FN(prop_notify_t, APPFW_PROP_NOTIFY2)(APPFW_MSTEADY_SID);
        }
    }

    /* Refresh Sony's native HUD SteadyShot icon via pure-RAM UI dirty bitmasks (0x07E4DC70 / 0x07E4D308). */
    if (rs_prologue_ok(H.base, APPFW_UI_DIRTY1_FN, G_UI_DIRTY1, 4u) &&
        rs_prologue_ok(H.base, APPFW_UI_DIRTY2_FN, G_UI_DIRTY2, 4u)) {
        const u64 bit_mask = 1ULL << (APPFW_MSTEADY_SID & 63u);
        const u64 word_off = (u64)(APPFW_MSTEADY_SID >> 6u) * 8UL;
        volatile u64 *m1 = (volatile u64 *)(H.base + APPFW_UI_DIRTY1_OFF + word_off);
        volatile u64 *m2 = (volatile u64 *)(H.base + APPFW_UI_DIRTY2_OFF + word_off);
        u64 old1 = __atomic_load_n(m1, __ATOMIC_ACQUIRE);
        while ((old1 & bit_mask) == 0ULL &&
               !__atomic_compare_exchange_n(m1, &old1, old1 | bit_mask, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {}
        u64 old2 = __atomic_load_n(m2, __ATOMIC_ACQUIRE);
        while ((old2 & bit_mask) == 0ULL &&
               !__atomic_compare_exchange_n(m2, &old2, old2 | bit_mask, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {}
    }
    rs_kick_draw_state_b();
    return 1;
}

static void notify_leaf_sid(void) {
    if (H.base < 0x10000UL) return;
    if (*(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP) < 0x10000UL) return;
    if (!*(const volatile u64 *)(H.base + APPFW_PROP_READY1) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_READY2) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS)) return;
    if (rs_prologue_ok(H.base, APPFW_PROP_NOTIFY1, G_PROP1, 4u)) {
        FN(prop_notify_t, APPFW_PROP_NOTIFY1)(RS_LEAF_SID);
    }
}

static inline ux_u64 rs_appfw_base(void) { return (ux_u64)H.base; }

__attribute__((noinline))
static u32 label_init_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    volatile struct rs_data *d = DATA();
    if (H.base < 0x10000UL) return 2u;

    u64 lb = 0UL;
    rs_find_lib_bases(&lb, (u64 *)0);
    if (!lb && rs_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u) &&
        *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000UL) {
        u64 a = (u64)FN(dlsym_t, APPFW_DLSYM)((void *)0, s_inst);
        if (a > LIBOBJ_INST && ((a - LIBOBJ_INST) & 0xfffUL) == 0UL) {
            lb = a - LIBOBJ_INST;
            __atomic_store_n(&d->libobj_base, lb, __ATOMIC_RELEASE);
        }
    }
    if (!lb) return 0u;
    if (!rs_prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !rs_prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 0u;

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[RS_NLABELS];
    for (u32 i = 0u; i < RS_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + RS_LABELS[i].va_a);
        if (!(cur_a == RS_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (RS_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + RS_LABELS[i].va_b);
            if (!(cur_b == RS_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int id = mk((void *)table, RS_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = rs_sc6(RS_NR_OPENAT, RS_AT_FDCWD, (i64)(u64)s_pm, 2L, 0L, 0L, 0L);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < RS_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (rs_sc6(RS_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + RS_LABELS[i].va_a), 0L, 0L) != 4L) {
            code = 5u;
            break;
        }
        if (RS_LABELS[i].va_b) {
            if (rs_sc6(RS_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + RS_LABELS[i].va_b), 0L, 0L) != 4L) {
                code = 5u;
                break;
            }
        }
    }
    (void)rs_sc6(RS_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void ensure_labels(void) {
    volatile struct rs_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        u32 zero = 0u;
        if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            u32 r = label_init_once();
            __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
        }
    }
}

struct rs_dma_session {
    struct rs_sc_io io;
    u32             handle;
    u64             phys;
    i64             fd_sync;
    i64             map_addr;
    u64             map_len;
    volatile u8    *buf;
    int             yielded;
    int             open;
};

static u32 rs_dma_open(struct rs_dma_session *s, u32 max_tries) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    s->handle   = 0u;
    s->phys     = 0UL;
    s->fd_sync  = -1L;
    s->map_addr = 0L;
    s->map_len  = 0UL;
    s->buf      = (volatile u8 *)0;
    s->yielded  = 0;
    s->open     = 0;

    u64 sb = 0UL;
    rs_find_lib_bases((u64 *)0, &sb);
    if (!rs_resolve_sencore(sb, &s->io)) return RS_ERR_NO_SENCORE;

    s->yielded = scope_dmm_yield_acquire((sdy_u64)H.base);
    for (u32 r = 0u; r < max_tries; r++) {
        s->handle = 0u;
        s->phys   = s->io.alloc(4096u, &s->handle);
        if (s->phys) break;
        rs_sleep_retry();
    }
    if (!s->phys || (s->phys & 0x3fUL) || s->phys < RS_RAM_LO || s->phys + 4096UL > RS_RAM_HI) {
        if (s->phys) s->io.free_(s->handle);
        if (s->yielded) scope_dmm_yield_release((sdy_u64)H.base);
        s->yielded = 0;
        return RS_ERR_DMM_ALLOC;
    }

    s->fd_sync = rs_sc6(RS_NR_OPENAT, RS_AT_FDCWD, (i64)(u64)s_mem, 2L | 0x101000L, 0L, 0L, 0L); /* O_RDWR | O_SYNC */
    if (s->fd_sync < 0) {
        s->io.free_(s->handle);
        if (s->yielded) scope_dmm_yield_release((sdy_u64)H.base);
        s->yielded = 0;
        return RS_ERR_DMA_RD;
    }

    u64 lead   = s->phys & 0xfffUL;
    s->map_len = (lead + 4096UL + 0xfffUL) & ~0xfffUL;
    s->map_addr = rs_sc6(RS_NR_MMAP, 0L, (i64)s->map_len, 3L, 1L, s->fd_sync, (i64)(s->phys - lead));
    if ((s->map_addr & 0xfffL) != 0 || (u64)s->map_addr >= 0xfffffffffffff000UL) {
        (void)rs_sc6(RS_NR_CLOSE, s->fd_sync, 0L, 0L, 0L, 0L, 0L);
        s->io.free_(s->handle);
        if (s->yielded) scope_dmm_yield_release((sdy_u64)H.base);
        s->fd_sync = -1L;
        s->yielded = 0;
        return RS_ERR_DMA_RD;
    }

    s->buf  = (volatile u8 *)(s->map_addr + (i64)lead);
    s->open = 1;
    return RS_ERR_OK;
}

static void rs_dma_close(struct rs_dma_session *s) {
    if (!s->open) return;
    (void)rs_sc6(RS_NR_MUNMAP, s->map_addr, (i64)s->map_len, 0L, 0L, 0L, 0L);
    (void)rs_sc6(RS_NR_CLOSE, s->fd_sync, 0L, 0L, 0L, 0L, 0L);
    s->io.free_(s->handle);
    if (s->yielded) scope_dmm_yield_release((sdy_u64)H.base);
    s->buf     = (volatile u8 *)0;
    s->fd_sync = -1L;
    s->yielded = 0;
    s->open    = 0;
}

/* Read one 32-bit word from CP RAM by DMA-reading its enclosing 64-byte cache line into buf[0..63]. */
static u32 rs_dma_read_u32(struct rs_dma_session *s, u64 cp_addr, u32 *out_val) {
    u64 line = cp_addr & ~0x3fUL;
    u64 off  = cp_addr & 0x3fUL;
    s->io.ccache(0, line, 64u);
    if (s->io.xfer(0u, line, s->phys, 64u) != 0u) return RS_ERR_DMA_RD;
    RS_DSB_SY();
    *out_val = *(const volatile u32 *)(s->buf + off);
    return RS_ERR_OK;
}

/*
 * 64-byte cache-line RMW + mandatory CP L1D+L2 invalidate + readback verify.
 * Reads full 64-byte line first so all 60 sibling bytes in the cache line are preserved verbatim!
 */
static u32 rs_dma_write_u32_verified(struct rs_dma_session *s, u64 cp_addr, u32 new_val) {
    u64 line = cp_addr & ~0x3fUL;
    u64 off  = cp_addr & 0x3fUL;
    s->io.ccache(0, line, 64u);
    if (s->io.xfer(0u, line, s->phys, 64u) != 0u) return RS_ERR_DMA_RD;
    RS_DSB_SY();

    *(volatile u32 *)(s->buf + off) = new_val;
    RS_DSB_SY();
    if (s->io.xfer(1u, s->phys, line, 64u) != 0u) return RS_ERR_DMA_WR;
    s->io.ccache(1, line, 64u);

    /* Readback verify into separate 64B-aligned phys+0x80 staging slot */
    *(volatile u32 *)(s->buf + 0x80UL + off) = ~new_val;
    RS_DSB_SY();
    s->io.ccache(0, line, 64u);
    if (s->io.xfer(0u, line, s->phys + 0x80UL, 64u) != 0u) return RS_ERR_DMA_RD;
    RS_DSB_SY();
    if (*(const volatile u32 *)(s->buf + 0x80UL + off) != new_val) return RS_ERR_VERIFY;
    return RS_ERR_OK;
}

#else /* HOST_TEST */

extern struct rs_data g_rs_host_data;
#define DATA() (&g_rs_host_data)
extern u32  host_read_sysmode(void);
extern u32  host_read_rec_status(void);
extern u32  host_read_movie_steadyshot(void);
extern int  host_set_movie_steadyshot(u32 new_ss, u32 cur_ss, u32 send_ipc);
extern u32  host_cp_read_u32(u64 cp_addr, u32 *out_val);
extern u32  host_cp_write_u32(u64 cp_addr, u32 new_val);
extern void host_notify_sid(void);
extern void host_ensure_labels(void);
extern void host_kick_draw_state_b(void);

#define read_sysmode()         host_read_sysmode()
#define read_rec_status()      host_read_rec_status()
#define read_movie_steadyshot() host_read_movie_steadyshot()
#define notify_leaf_sid()      host_notify_sid()
#define ensure_labels()        host_ensure_labels()
#define rs_kick_draw_state_b() host_kick_draw_state_b()
static inline ux_u64 rs_appfw_base(void) { return 0ULL; }

struct rs_dma_session {
    int yielded;
    int open;
};

static u32 rs_dma_open(struct rs_dma_session *s, u32 max_tries) {
    (void)max_tries;
    s->yielded = scope_dmm_yield_acquire(0ULL);
    s->open    = 1;
    return RS_ERR_OK;
}

static void rs_dma_close(struct rs_dma_session *s) {
    if (!s->open) return;
    if (s->yielded) scope_dmm_yield_release(0ULL);
    s->yielded = 0;
    s->open    = 0;
}

static u32 rs_dma_read_u32(struct rs_dma_session *s, u64 cp_addr, u32 *out_val) {
    (void)s;
    return host_cp_read_u32(cp_addr, out_val);
}

static u32 rs_dma_write_u32_verified(struct rs_dma_session *s, u64 cp_addr, u32 new_val) {
    (void)s;
    return host_cp_write_u32(cp_addr, new_val);
}

static int rs_set_movie_steadyshot_zero_nvram(u32 new_ss, u32 cur_ss, u32 send_ipc) {
    int ok = host_set_movie_steadyshot(new_ss, cur_ss, send_ipc);
    if (ok && send_ipc) {
        DATA()->ss_ipc_400c_cnt++;
        DATA()->ss_ipc_400d_cnt++;
    }
    return ok;
}

#endif /* HOST_TEST */

/* ------------------------------------------------------------------ Feedback (UXMB Toast + NATV Pill) */

static void rs_post_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (ux_post_toast(rs_appfw_base(), RS_LAB_UX_SRC, prio, accent, dur_ms,
                      UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg)) {
        rs_kick_draw_state_b();
        DATA()->toast_sent++;
    }
}

static void rs_update_natv_pill(u32 active_mode, u32 msteady) {
    volatile struct natv_bus *nbus = natv_discover_bus((natv_u64)rs_appfw_base());
    if (!nbus) return;
    u32 ss_need_active = (msteady != RS_MSTEADY_UNKNOWN && !rs_steadyshot_active_ok(msteady)) ? 1u : 0u;
    if (active_mode == RS_MODE_OFF) {
        (void)natv_clear_pill(nbus, RS_LAB_UX_SRC);
    } else if (active_mode == RS_MODE_LOWRS) {
        (void)natv_publish_pill(nbus, RS_LAB_UX_SRC, NATV_ACCENT_CYAN, NATV_PF_SHOW_REC, 0u, 0u, "LOW-RS 9.75MS");
    } else if (rs_mode_needs_active_ss(active_mode)) {
        if (ss_need_active) {
            /* Only surface a compact warning pill if Active SteadyShot could not be auto-engaged! */
            if (active_mode == RS_MODE_MAX_STACK) {
                (void)natv_publish_pill(nbus, RS_LAB_UX_SRC, NATV_ACCENT_GOLD, NATV_PF_SHOW_REC, 0u, 0u, "9.75+SET SS ACT");
            } else {
                (void)natv_publish_pill(nbus, RS_LAB_UX_SRC, NATV_ACCENT_WARN, NATV_PF_SHOW_REC, 0u, 0u, "SET SS: ACTIVE!");
            }
        } else {
            /* Active SS is ON: skip redundant floating pill and let Sony's native Active HUD icon speak! */
            (void)natv_clear_pill(nbus, RS_LAB_UX_SRC);
        }
    }
}

/* ------------------------------------------------------------------ Sentinel-Guarded Dual-Mailbox Engine */

__attribute__((noinline))
static u32 rs_sync_mailboxes(u32 do_write, u32 target_mode) {
    volatile struct rs_data *d = DATA();
    struct rs_dma_session s;
    u32 err = rs_dma_open(&s, do_write ? RS_DMM_MAX_RETRIES : 4u);
    if (err != RS_ERR_OK) return err;

    u32 orig_lrs = 0u, orig_rsg = 0u;
    err = rs_dma_read_u32(&s, RS_LOW_RS_REG_ADDR, &orig_lrs);
    if (err != RS_ERR_OK) {
        rs_dma_close(&s);
        return err;
    }
    err = rs_dma_read_u32(&s, RS_GYRO_REG_ADDR, &orig_rsg);
    if (err != RS_ERR_OK) {
        rs_dma_close(&s);
        return err;
    }

    u32 lrs_ok = rs_lrs_sentinel_ok(orig_lrs);
    u32 rsg_ok = rs_rsg_sentinel_ok(orig_rsg);
    d->lrs_present = lrs_ok;
    d->rsg_present = rsg_ok;
    d->lrs_reg_val = orig_lrs;
    d->rsg_reg_val = orig_rsg;

    if (!do_write) {
        d->cur_mode = rs_mode_from_regs(lrs_ok, orig_lrs, rsg_ok, orig_rsg);
        rs_dma_close(&s);
        return RS_ERR_OK;
    }

    u32 want_lrs  = rs_want_lrs_for_mode(target_mode);
    u32 want_rsg  = rs_want_rsg_for_mode(target_mode);
    u32 final_lrs = orig_lrs;
    u32 final_rsg = orig_rsg;
    int lrs_wrote = 0;

    /* Stage 1: LOW_RS_CTRL_REG (0x00117000) -- ONLY if upper 24 bits match 'LRS' sentinel! */
    if (lrs_ok && orig_lrs != want_lrs) {
        err = rs_dma_write_u32_verified(&s, RS_LOW_RS_REG_ADDR, want_lrs);
        if (err != RS_ERR_OK) {
            rs_dma_close(&s);
            return err;
        }
        lrs_wrote = 1;
        final_lrs = want_lrs;
        d->lrs_writes++;
    }

    /* Stage 2: RS_GYRO_CTRL_REG -- ONLY if upper 24 bits match 'RSG' sentinel! (Rollback Stage 1 on fault.) */
    if (rsg_ok && orig_rsg != want_rsg) {
        err = rs_dma_write_u32_verified(&s, RS_GYRO_REG_ADDR, want_rsg);
        if (err != RS_ERR_OK) {
            if (lrs_wrote) {
                (void)rs_dma_write_u32_verified(&s, RS_LOW_RS_REG_ADDR, orig_lrs);
            }
            rs_dma_close(&s);
            return err;
        }
        final_rsg = want_rsg;
        d->rsg_writes++;
    }

    rs_dma_close(&s);

    d->lrs_reg_val = final_lrs;
    d->rsg_reg_val = final_rsg;
    d->cur_mode    = rs_mode_from_regs(lrs_ok, final_lrs, rsg_ok, final_rsg);

    u32 need_lrs = (target_mode == RS_MODE_LOWRS || target_mode == RS_MODE_MAX_STACK) ? 1u : 0u;
    u32 need_rsg = (target_mode >= RS_MODE_GYRO_104 && target_mode < RS_LAB_NCHOICES) ? 1u : 0u;

    if (!lrs_ok && !rsg_ok) {
        return (target_mode == RS_MODE_OFF) ? RS_ERR_OK : RS_ERR_NO_DRV;
    }
    if (need_lrs && !lrs_ok) return RS_ERR_NO_LRS;
    if (need_rsg && !rsg_ok) return RS_ERR_NO_RSG;
    return RS_ERR_OK;
}

__attribute__((noinline))
static void rs_sync_mode_once(void) {
    volatile struct rs_data *d = DATA();
    if (__atomic_load_n(&d->inited_mode, __ATOMIC_ACQUIRE) != 0u) return;
    u32 sm = read_sysmode();
    if ((sm != 2u && sm != 3u) || rs_is_rec_active(read_rec_status())) return;
    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
    if (__atomic_load_n(&d->inited_mode, __ATOMIC_ACQUIRE) == 0u) {
        u32 err = rs_sync_mailboxes(0u, RS_MODE_OFF);
        if (err == RS_ERR_OK) {
            __atomic_store_n(&d->inited_mode, 1u, __ATOMIC_RELEASE);
        } else {
            d->err = err;
        }
    }
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
}

static u32 rs_do_commit_inner(u32 alias) {
    volatile struct rs_data *d = DATA();
    u32 prev_staged = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;
    d->last_alias = alias;
    u32 sm = read_sysmode();
    d->last_sm = sm;

    u32 target = rs_mode_from_alias(alias);
    if (target >= RS_LAB_NCHOICES && prev_staged >= 1u && prev_staged <= RS_LAB_NCHOICES) {
        target = prev_staged - 1u;
    }
    if (target >= RS_LAB_NCHOICES) {
        d->err = RS_ERR_BAD_ALIAS;
        d->fail_cnt++;
        return 0u;
    }
    if (rs_is_rec_active(read_rec_status())) {
        d->err = RS_ERR_REC_ACTIVE;
        d->fail_cnt++;
        rs_post_toast("RS LAB * STOP REC FIRST", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    if (sm != 2u && sm != 3u) {
        d->err = RS_ERR_BAD_SYSMODE;
        d->fail_cnt++;
        rs_post_toast("RS LAB * STILLS OR MOVIE ONLY", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }

    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        d->err = RS_ERR_BUSY;
        d->fail_cnt++;
        return 0u;
    }

    u32 err = rs_sync_mailboxes(1u, target);
    d->err = err;
    u32 active  = d->cur_mode;
    u32 msteady = read_movie_steadyshot();
    u32 auto_switched_ss = 0u;
    u32 restored_ss      = 0u;

    /*
     * Wave 51C One-Click Movie SteadyShot Integration (100% Zero-NVRAM!):
     *   - Entering any RS-Gyro / MAX / Horizon Lock mode while Movie SteadyShot is Standard (3)
     *     or Off (4): save original once and auto-switch to Active (2) via pure-RAM + PID 0x400c/0x400d!
     *   - Returning to Off (0) or Low-RS (1) (or falling back out of RS-Gyro): cleanly restore
     *     saved_ss_mode if SteadyShot is still Active (2) (respects manual user overrides!).
     */
    if (rs_mode_needs_active_ss(active)) {
        if (msteady == RS_MSTEADY_STANDARD || msteady == RS_MSTEADY_OFF) {
            if (rs_set_movie_steadyshot_zero_nvram(RS_MSTEADY_ACTIVE, msteady, 1u)) {
                if (d->saved_ss_mode == 0u) {
                    d->saved_ss_mode = msteady;
                }
                d->ss_auto_switches++;
                auto_switched_ss = 1u;
                msteady = read_movie_steadyshot();
            }
        }
    } else if (d->saved_ss_mode == RS_MSTEADY_STANDARD || d->saved_ss_mode == RS_MSTEADY_OFF) {
        u32 want_ss = d->saved_ss_mode;
        d->saved_ss_mode = 0u;
        if (msteady == RS_MSTEADY_ACTIVE) {
            if (rs_set_movie_steadyshot_zero_nvram(want_ss, msteady, 1u)) {
                d->ss_restores++;
                restored_ss = 1u;
                msteady = read_movie_steadyshot();
            }
        }
    }

    d->last_msteady = msteady;
    u32 ss_need_active = (msteady != RS_MSTEADY_UNKNOWN && !rs_steadyshot_active_ok(msteady)) ? 1u : 0u;

    if (err == RS_ERR_OK) {
        __atomic_store_n(&d->inited_mode, 1u, __ATOMIC_RELEASE);
        d->last = target;
        d->ok_cnt++;
        notify_leaf_sid();
        rs_update_natv_pill(active, msteady);
        if (active == RS_MODE_OFF) {
            if (restored_ss) {
                rs_post_toast("RS LAB OFF * STEADYSHOT RESTORED", UX_PRIO_ACTION, UX_ACCENT_SLATE, 2000u);
            } else {
                rs_post_toast("RS LAB * OFF (STOCK 27MS)", UX_PRIO_ACTION, UX_ACCENT_SLATE, 1500u);
            }
        } else if (active == RS_MODE_LOWRS) {
            if (sm == 2u) {
                rs_post_toast("RS 9.75MS ARMED * SWITCH TO MOVIE", UX_PRIO_ACTION, UX_ACCENT_CYAN, 2400u);
            } else if (restored_ss) {
                rs_post_toast("RS 9.75MS ON * STEADYSHOT RESTORED", UX_PRIO_ACTION, UX_ACCENT_CYAN, 2400u);
            } else {
                rs_post_toast("RS 9.75MS ON * 24-60P FF ZERO-CROP", UX_PRIO_ACTION, UX_ACCENT_CYAN, 2200u);
            }
        } else if (active == RS_MODE_GYRO_104) {
            if (ss_need_active) {
                rs_post_toast("RS-GYRO ARMED * SET STEADYSHOT: ACTIVE", UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
            } else if (sm == 2u) {
                rs_post_toast(auto_switched_ss ? "RS 1.04X * SS AUTO-ON (USE MOVIE)"
                                               : "RS-GYRO 1.04X ARMED * SWITCH TO MOVIE",
                              UX_PRIO_ACTION, UX_ACCENT_TEAL, 2400u);
            } else if (auto_switched_ss) {
                rs_post_toast("RS-GYRO 1.04X * ACTIVE SS AUTO-ON", UX_PRIO_ACTION, UX_ACCENT_TEAL, 2400u);
            } else {
                rs_post_toast("RS-GYRO 1.04X ACTIVE * 4% CROP", UX_PRIO_ACTION, UX_ACCENT_TEAL, 2200u);
            }
        } else if (active == RS_MODE_MAX_STACK) {
            if (ss_need_active) {
                rs_post_toast("RS 9.75MS ON * SET STEADYSHOT: ACTIVE", UX_PRIO_WARN, UX_ACCENT_GOLD, 3200u);
            } else if (sm == 2u) {
                rs_post_toast(auto_switched_ss ? "RS MAX * SS AUTO-ON (USE MOVIE)"
                                               : "RS MAX ARMED * SWITCH TO MOVIE",
                              UX_PRIO_ACTION, UX_ACCENT_GOLD, 2400u);
            } else if (auto_switched_ss) {
                rs_post_toast("RS MAX 9.75+1.04 * ACTIVE SS AUTO-ON", UX_PRIO_ACTION, UX_ACCENT_GOLD, 2400u);
            } else {
                rs_post_toast("RS MAX ACTIVE * 9.75MS + 1.04X", UX_PRIO_ACTION, UX_ACCENT_GOLD, 2400u);
            }
        } else if (active == RS_MODE_GYRO_106) {
            if (ss_need_active) {
                rs_post_toast("RS-GYRO ARMED * SET STEADYSHOT: ACTIVE", UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
            } else if (sm == 2u) {
                rs_post_toast(auto_switched_ss ? "RS 1.06X * SS AUTO-ON (USE MOVIE)"
                                               : "RS-GYRO 1.06X ARMED * SWITCH TO MOVIE",
                              UX_PRIO_ACTION, UX_ACCENT_TEAL, 2400u);
            } else if (auto_switched_ss) {
                rs_post_toast("RS-GYRO 1.06X * ACTIVE SS AUTO-ON", UX_PRIO_ACTION, UX_ACCENT_TEAL, 2400u);
            } else {
                rs_post_toast("RS-GYRO 1.06X ACTIVE * 6% CROP", UX_PRIO_ACTION, UX_ACCENT_TEAL, 2200u);
            }
        } else if (active == RS_MODE_HLOCK_10) {
            if (ss_need_active) {
                rs_post_toast("HORIZON LOCK * SET STEADYSHOT: ACTIVE", UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
            } else if (sm == 2u) {
                rs_post_toast(auto_switched_ss ? "HLOCK +-10D * SS AUTO-ON (MOVIE)"
                                               : "HORIZON LOCK 10D * SWITCH TO MOVIE",
                              UX_PRIO_ACTION, UX_ACCENT_TEAL, 2400u);
            } else if (auto_switched_ss) {
                rs_post_toast("HORIZON LOCK +-10D * ACTIVE SS AUTO-ON", UX_PRIO_ACTION, UX_ACCENT_TEAL, 2400u);
            } else {
                rs_post_toast("HORIZON LOCK ON * +-10D HW ROLL", UX_PRIO_ACTION, UX_ACCENT_TEAL, 2400u);
            }
        } else {
            if (ss_need_active) {
                rs_post_toast("HORIZON LOCK * SET STEADYSHOT: ACTIVE", UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
            } else if (sm == 2u) {
                rs_post_toast(auto_switched_ss ? "HLOCK +-15D * SS AUTO-ON (MOVIE)"
                                               : "HORIZON LOCK 15D * SWITCH TO MOVIE",
                              UX_PRIO_ACTION, UX_ACCENT_GOLD, 2400u);
            } else if (auto_switched_ss) {
                rs_post_toast("HORIZON LOCK +-15D * ACTIVE SS AUTO-ON", UX_PRIO_ACTION, UX_ACCENT_GOLD, 2400u);
            } else {
                rs_post_toast("HORIZON LOCK ON * +-15D HW ROLL", UX_PRIO_ACTION, UX_ACCENT_GOLD, 2400u);
            }
        }
    } else {
        d->fail_cnt++;
        if (err == RS_ERR_NO_DRV || err == RS_ERR_NO_LRS || err == RS_ERR_NO_RSG) {
            __atomic_store_n(&d->inited_mode, 1u, __ATOMIC_RELEASE);
            notify_leaf_sid();
            rs_update_natv_pill(active, msteady);
        }
        if (err == RS_ERR_NO_DRV) {
            if (target == RS_MODE_LOWRS) {
                rs_post_toast("RS LAB * NEEDS --lab-lowrs", UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
            } else if (target == RS_MODE_GYRO_104 || target == RS_MODE_GYRO_106 ||
                       target == RS_MODE_HLOCK_10 || target == RS_MODE_HLOCK_15) {
                rs_post_toast("RS LAB * NEEDS --rs-gyro", UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
            } else {
                rs_post_toast("RS LAB * NEEDS --lab-lowrs / --rs-gyro", UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
            }
        } else if (err == RS_ERR_NO_LRS) {
            if (active == RS_MODE_GYRO_104) {
                if (ss_need_active) {
                    rs_post_toast("RS 1.04X * SET STEADYSHOT: ACTIVE", UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
                } else if (auto_switched_ss) {
                    rs_post_toast("RS 1.04X * ACTIVE SS AUTO-ON", UX_PRIO_ACTION, UX_ACCENT_GOLD, 2600u);
                } else {
                    rs_post_toast("RS 1.04X ON * NEEDS --lab-lowrs", UX_PRIO_WARN, UX_ACCENT_GOLD, 3200u);
                }
            } else {
                rs_post_toast("RS LAB * NEEDS --lab-lowrs", UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
            }
        } else if (err == RS_ERR_NO_RSG) {
            if (active == RS_MODE_LOWRS) {
                rs_post_toast("RS 9.75MS ON * NEEDS --rs-gyro", UX_PRIO_WARN, UX_ACCENT_GOLD, 3200u);
            } else {
                rs_post_toast("RS LAB * NEEDS --rs-gyro", UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
            }
        } else {
            rs_post_toast("RS LAB * CP SYNC FAILED", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        }
    }

    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return (err == RS_ERR_OK) ? 1u : 0u;
}

/* ------------------------------------------------------------------ Fixed Sony Menu ABI Entry Points */

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 rs_avail(void) {
    ensure_labels();
    u32 sm  = read_sysmode();
    u32 rec = read_rec_status();
    if ((sm == 2u || sm == 3u) && !rs_is_rec_active(rec)) {
        rs_sync_mode_once();
        volatile struct rs_data *d = DATA();
        if (d && __atomic_load_n(&d->inited_mode, __ATOMIC_ACQUIRE) != 0u) {
            u32 active = d->cur_mode;
            if (rs_mode_needs_active_ss(active)) {
                u32 ms = read_movie_steadyshot();
                d->last_msteady = ms;
                rs_update_natv_pill(active, ms);
            }
        }
        return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED */
    }
    return 1u; /* Greyed out during active REC or Playback */
}

/* 100% lock-free, syscall-free getter (0 svc, 0 bl, 0 blr -- verified by Capstone!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 rs_get(void) {
    volatile struct rs_data *d = DATA();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= RS_LAB_NCHOICES) return st - 1u;
    u32 m = d->inited_mode ? d->cur_mode : 0u;
    return (m < RS_LAB_NCHOICES) ? m : 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 rs_set(u32 raw_val) {
    ensure_labels();
    volatile struct rs_data *d = DATA();
    if (d && raw_val < RS_LAB_NCHOICES) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 rs_commit(u32 alias) {
    ensure_labels();
    return rs_do_commit_inner(alias);
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 rs_cond(void) {
    ensure_labels();
    rs_sync_mode_once();
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Clean Level 38 Put-Back hook (invoked by reclaim_pb_loader.c @ H+0x34 BEFORE unhooking!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6putback"), used, noinline))
#else
__attribute__((used, noinline))
#endif
void rs_putback(void) {
    volatile struct rs_data *d = DATA();
    if (!d) return;
    d->putback_calls++;
    rs_update_natv_pill(RS_MODE_OFF, RS_MSTEADY_UNKNOWN);
    if (rs_is_rec_active(read_rec_status())) return;
    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
    (void)rs_sync_mailboxes(1u, RS_MODE_OFF);
    if (d->saved_ss_mode == RS_MSTEADY_STANDARD || d->saved_ss_mode == RS_MSTEADY_OFF) {
        u32 want_ss = d->saved_ss_mode;
        d->saved_ss_mode = 0u;
        u32 cur_ss = read_movie_steadyshot();
        if (cur_ss == RS_MSTEADY_ACTIVE) {
            u32 sm = read_sysmode();
            u32 send_ipc = (sm == 2u || sm == 3u) ? 1u : 0u;
            if (rs_set_movie_steadyshot_zero_nvram(want_ss, cur_ss, send_ipc)) {
                d->ss_restores++;
                d->last_msteady = read_movie_steadyshot();
            }
        }
    }
    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
}
