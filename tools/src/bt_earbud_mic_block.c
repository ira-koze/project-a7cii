/*
 * bt_earbud_mic_block.c — Wave 36: Direct Bluetooth Earbuds / AirPods / Sony WF-1000XM5
 *                         Wireless Microphone (`bt_earbud_mic_c2_v1`, Approach B)
 *                         Level 37 Freestanding PIC Block
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : didx=0x01a7, LEAF_VA=0x05AE6118 (grp=414, sid=0x0635, en9=0->1,
 *                  nrows=6 exact, iconless, rows 0x05AC6858..0x05AC6CA7, aliases 1442..1447)
 *                    Row 0 (1442): "Off"
 *                    Row 1 (1443): "BCM4339 SCO Probe (5s)"
 *                    Row 2 (1444): "Pair / Connect Earbuds"
 *                    Row 3 (1445): "Live Mic (16kHz mSBC)"
 *                    Row 4 (1446): "Live Mic (8kHz CVSD)"
 *                    Row 5 (1447): "Loopback Self-Test"
 *   - Live bsa_server Hook: Approach B (0x0047e180, 0x0047cc78, 0x0047e108, 0x004908f4 ->
 *                           uipc_sv_sco_* dead cave 0x0040c424..0x0040cae0, fail-closed on
 *                           exact Ver. 2.01 stock byte guard, 100% restored on Off & L38!)
 *   - Audio Bridge : Existing silicon-proven `avcam_bt_audio_c2_v1` (BTAB v1 @ 0x46BF00)
 *   - HUD Peer     : Lock-free `struct btemic_hud_telemetry` ('BEMC' v1) @ H.data + 0x0200
 *   - Toast Bus    : Lock-free `UXMB` v1 (UX_SRC_BTEMIC = 36u)
 *   - Safety       : 100% volatile RAM-only, 0 NAND, 0 NVRAM, 0 paid licenses, 0 ABS64/RELATIVE,
 *                    0 Section 1B internal ASCII ptrs, 0 ADRP, 0 ARMv8.1 LSE, 0 FP-arith,
 *                    lock-free btemic_get(), clean SCHED_OTHER worker & L38 Put-Back!
 */
#include "bt_earbud_mic_core.h"
#include "bt_audio_bridge_abi.h"

typedef be_u8  u8;
typedef be_u16 u16;
typedef be_i16 i16;
typedef be_u32 u32;
typedef be_i32 i32;
typedef be_u64 u64;
#ifndef HOST_TEST
typedef long      i64;
#else
typedef long long i64;
#endif

typedef void *(*dlopen_t)(const char *filename, int flags);
typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u64   (*dmm_alloc_t)(u32 size, u32 *handle);
typedef u64   (*dmm_free_t)(u32 handle);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);

/* Ver. 2.01 libbsa.so function signatures */
typedef int (*bsa_mgt_open_init_t)(btemic_bsa_mgt_open_t *);
typedef int (*bsa_mgt_open_t)(btemic_bsa_mgt_open_t *);
typedef int (*bsa_mgt_close_init_t)(btemic_bsa_mgt_close_t *);
typedef int (*bsa_mgt_close_t)(btemic_bsa_mgt_close_t *);
typedef int (*bsa_tm_vsc_init_t)(btemic_bsa_tm_vsc_t *);
typedef int (*bsa_tm_vsc_t)(btemic_bsa_tm_vsc_t *);
typedef int (*bsa_tm_hci_init_t)(btemic_bsa_tm_hci_t *);
typedef int (*bsa_tm_hci_cmd_t)(btemic_bsa_tm_hci_t *);
typedef int (*bsa_tm_get_hdl_init_t)(btemic_bsa_tm_get_handle_t *);
typedef int (*bsa_tm_get_hdl_t)(btemic_bsa_tm_get_handle_t *);
typedef int (*bsa_ag_enable_init_t)(btemic_bsa_ag_enable_t *);
typedef int (*bsa_ag_enable_t)(btemic_bsa_ag_enable_t *);
typedef int (*bsa_ag_disable_init_t)(btemic_bsa_ag_disable_t *);
typedef int (*bsa_ag_disable_t)(btemic_bsa_ag_disable_t *);
typedef int (*bsa_ag_reg_init_t)(btemic_bsa_ag_register_t *);
typedef int (*bsa_ag_reg_t)(btemic_bsa_ag_register_t *);
typedef int (*bsa_ag_dereg_init_t)(btemic_bsa_ag_deregister_t *);
typedef int (*bsa_ag_dereg_t)(btemic_bsa_ag_deregister_t *);
typedef int (*bsa_ag_open_init_t)(btemic_bsa_ag_open_t *);
typedef int (*bsa_ag_open_t)(btemic_bsa_ag_open_t *);
typedef int (*bsa_ag_close_init_t)(btemic_bsa_ag_close_t *);
typedef int (*bsa_ag_close_t)(btemic_bsa_ag_close_t *);
typedef int (*bsa_ag_result_init_t)(btemic_bsa_ag_result_t *);
typedef int (*bsa_ag_result_t)(btemic_bsa_ag_result_t *);
typedef int (*bsa_disc_start_init_t)(btemic_bsa_disc_start_t *);
typedef int (*bsa_disc_start_t)(btemic_bsa_disc_start_t *);
typedef int (*bsa_disc_abort_init_t)(btemic_bsa_disc_abort_t *);
typedef int (*bsa_disc_abort_t)(btemic_bsa_disc_abort_t *);
typedef int (*bsa_sec_bond_init_t)(btemic_bsa_sec_bond_t *);
typedef int (*bsa_sec_bond_t)(btemic_bsa_sec_bond_t *);

struct btemic_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "bt_earbud_mic_pool.h"
#else
#ifndef BTEMIC_NLABELS
#define BTEMIC_NLABELS  7u
#define BTEMIC_LEAF_SID 0x06FEu
static const u32 BTEMIC_ALIASES[BTEMIC_NROWS] = { 1468u, 1469u, 1470u, 1471u, 1472u, 1473u };
#endif
#endif

#include "ux_toast_bus.h"
#include "natv_card_bus.h"

#define BE_WORKER_STOPPED   0u
#define BE_WORKER_STARTING  1u
#define BE_WORKER_RUNNING   2u

#define BE_RAM_LO           0x400000000ULL
#define BE_RAM_HI           0x500000000ULL

#define BE_AT_FDCWD         (-100L)
#define BE_NR_UNLINKAT      35L
#define BE_NR_STATFS        43L
#define BE_NR_FTRUNCATE     46L
#define BE_TMPFS_MAGIC      0x01021994ULL
#define BE_RAMFS_MAGIC      0x858458F6ULL
#define BE_NR_OPENAT        56L
#define BE_NR_CLOSE         57L
#define BE_NR_GETDENTS64    61L
#define BE_NR_READ          63L
#define BE_NR_PREAD64       67L
#define BE_NR_PWRITE64      68L
#define BE_NR_NANOSLEEP     101L
#define BE_NR_MUNMAP        215L
#define BE_NR_MMAP          222L

/* Standardized 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct btemic_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: btemic_worker_main */
    u32 e_putback;      /* +0x34: btemic_putback */
    u32 hud_magic;      /* +0x38: 'BEMC' */
    u32 hud_data_off;   /* +0x3c: BTEMIC_HUD_DATA_OFF (0x0200u) */
};
_Static_assert(sizeof(struct btemic_hdr) == 0x40u, "btemic_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct btemic_hdr, e_putback) == 0x34u, "hdr.e_putback");

/* 4 KB anonymous RW volatile control region (H.data) */
struct btemic_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by Off / L38 Put-Back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 req_mode;           /* +0x24 (dw[9]): requested row 0..5 */
    u32 active_mode;        /* +0x28 (dw[10]): active worker row 0..5 */
    u32 link_state;         /* +0x2c (dw[11]): BTEMIC_STATE_* */
    u32 bsa_ready;          /* +0x30 (dw[12]): 1 when MGT open */
    u32 ag_ready;           /* +0x34 (dw[13]): 1 when BSA_AgEnable + BSA_AgRegister(sco_route=0) active */
    u32 slc_open;           /* +0x38 (dw[14]): 1 when HFP SLC connected */
    u32 bsa_hooked;         /* +0x3c (dw[15]): 1 when Ver. 2.01 bsa_server RAM cave hooked */
    u32 probe_flags;        /* +0x40 (dw[16]): BTEMIC_PROBE_F_* */
    u32 sco_pkts_rx;        /* +0x44 (dw[17]): total eSCO packets decoded */
    u32 slots_pushed;       /* +0x48 (dw[18]): 0x1800-B 48 kHz slots pushed to BTAB */
    u32 peak_dbfs_abs;      /* +0x4c (dw[19]): 0..96 (-dBFS) */

    /* 0x50..0x87: Extended runtime state */
    u32 ui_mode;            /* +0x50: 0..5 for lock-free btemic_get() */
    u32 req_seq;            /* +0x54 */
    u32 req_seen;           /* +0x58 */
    u32 worker_spawns;      /* +0x5c */
    u32 worker_exits;       /* +0x60 */
    u32 mmap_live;          /* +0x64: MUST be 0 when Off / L38! */
    u32 mgt_owned;          /* +0x68 */
    u32 ag_handle;          /* +0x6c */
    u32 active_codec;       /* +0x70: 0=none, 1=CVSD, 2=mSBC */
    u32 selftest_passes;    /* +0x74 */
    u32 avcam_linked;       /* +0x78 */
    u32 toasts_posted;      /* +0x7c */
    u32 bsa_pid;            /* +0x80 */
    u32 probe_fc1c_st;      /* +0x84 */

    /* 0x88..0x10f: Atomic BSA callback handoff & cached earbud info */
    volatile u32 ag_open_seq;     /* +0x88 */
    volatile u32 ag_open_seen;    /* +0x8c */
    volatile u32 ag_conn_seq;     /* +0x90 */
    volatile u32 ag_conn_seen;    /* +0x94 */
    volatile u32 ag_close_seq;    /* +0x98 */
    volatile u32 ag_close_seen;   /* +0x9c */
    volatile u32 ag_bac_seq;      /* +0xa0 */
    volatile u32 ag_bac_seen;     /* +0xa4 */
    volatile u32 ag_bcs_seq;      /* +0xa8 */
    volatile u32 ag_bcs_seen;     /* +0xac */
    volatile u32 disc_cmpl_seq;   /* +0xb0 */
    volatile u32 disc_cmpl_seen;  /* +0xb4 */
    volatile u32 mgt_disc_seq;    /* +0xb8 */
    volatile u16 cb_open_status;  /* +0xbc */
    volatile u16 cb_bcs_codec;    /* +0xbe */
    volatile u8  peer_has_wbs;    /* +0xc0: 1 when AT+BAC advertised codec 2 (mSBC) */
    volatile u8  cand_valid;      /* +0xc1 */
    volatile u8  cached_valid;    /* +0xc2 */
    volatile u8  pad_cb0;         /* +0xc3 */
    volatile i32 cand_rssi;       /* +0xc4 */
    volatile u8  cand_bd[6];      /* +0xc8 */
    u8           cached_bd[6];    /* +0xce */
    char         cand_name[24];   /* +0xd4 */
    char         cached_name[24]; /* +0xec */
    u64          libobj_base;     /* +0x108 */
    u64          libsencore_base; /* +0x110 */

    u8 pad_to_hud[BTEMIC_HUD_DATA_OFF - 0x118u];

    /* +0x0200..+0x023F: Lock-free HUD peer telemetry ('BEMC' v1, 64 B) */
    struct btemic_hud_telemetry hud;

    /* +0x0240+: libObj mktext label record backing store */
    u64 rec_labels[2u * BTEMIC_NLABELS];

    /* Wave 41 NATV interactive bottom audio strip & corner pill state */
    u32 natv_minimized;
    u32 natv_action_seq;
    u32 natv_has_audio;
};

_Static_assert(__builtin_offsetof(struct btemic_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct btemic_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct btemic_data, req_mode)     == 0x24u, "dw[9] req_mode");
_Static_assert(__builtin_offsetof(struct btemic_data, hud)          == BTEMIC_HUD_DATA_OFF, "hud @ +0x0200");
_Static_assert(sizeof(struct btemic_data) <= 4096u, "btemic_data must fit in 4 KB control page");

/* Lazy anonymous mmap scratch (~12 KB, allocated ONLY while worker active, unmapped on Off/L38!) */
struct btemic_scratch {
    struct btemic_msbc_dec   msbc_dec;
    struct btemic_msbc_enc   msbc_enc;
    struct btemic_cvsd_state cvsd_dec;
    struct btemic_cvsd_state cvsd_enc;
    struct btemic_upsampler  upsamp;
    i16 mono_tmp[BTEMIC_MSBC_PCM_SAMPLES];       /* 120 samples */
    i16 stereo_pkt[BTEMIC_OUT_48K_FRAMES * 2u];  /* 360 stereo frames */
    i16 slot_accum[BTAB_SLOT_FRAMES * 2u];       /* 1,536 stereo frames = 0x1800 B */
    u32 slot_fill_frames;
    u8  saved_cave_bytes[BSA_CAVE_MAX_BYTES];    /* Exact Ver. 2.01 uipc_sv_sco_* backup for L38 restore! */
    u32 saved_cave_len;
};
#define BE_SCRATCH_MMAP_BYTES (((sizeof(struct btemic_scratch)) + 4095ULL) & ~4095ULL)

/* Runtime BSA function table (lives on worker stack — 0 mutable static globals!) */
struct btemic_bsa_api {
    bsa_mgt_open_init_t   mgt_open_init;
    bsa_mgt_open_t        mgt_open;
    bsa_mgt_close_init_t  mgt_close_init;
    bsa_mgt_close_t       mgt_close;
    bsa_tm_vsc_init_t     tm_vsc_init;
    bsa_tm_vsc_t          tm_vsc;
    bsa_tm_hci_init_t     tm_hci_init;
    bsa_tm_hci_cmd_t      tm_hci_cmd;
    bsa_tm_get_hdl_init_t tm_get_hdl_init;
    bsa_tm_get_hdl_t      tm_get_hdl;
    bsa_ag_enable_init_t  ag_enable_init;
    bsa_ag_enable_t       ag_enable;
    bsa_ag_disable_init_t ag_disable_init;
    bsa_ag_disable_t      ag_disable;
    bsa_ag_reg_init_t     ag_reg_init;
    bsa_ag_reg_t          ag_reg;
    bsa_ag_dereg_init_t   ag_dereg_init;
    bsa_ag_dereg_t        ag_dereg;
    bsa_ag_open_init_t    ag_open_init;
    bsa_ag_open_t         ag_open;
    bsa_ag_close_init_t   ag_close_init;
    bsa_ag_close_t        ag_close;
    bsa_ag_result_init_t  ag_result_init;
    bsa_ag_result_t       ag_result;
    bsa_disc_start_init_t disc_start_init;
    bsa_disc_start_t      disc_start;
    bsa_disc_abort_init_t disc_abort_init;
    bsa_disc_abort_t      disc_abort;
    bsa_sec_bond_init_t   sec_bond_init;
    bsa_sec_bond_t        sec_bond;
};

/* Active av-cam.bin BTAB + bsa_server SHM session (lives on worker stack) */
struct btemic_io {
    volatile struct btab_mailbox *mbox;
    u64                           mbox_map_base;
    volatile u8                  *ring_va;
    u64                           ring_phys;
    u64                           ring_map_base;
    u32                           dmm_handle;
    u32                           avcam_wp;
    u64                           max_age_ticks;
    i64                           devmem_fd;
    dmm_alloc_t                   fn_dmm_alloc;
    dmm_free_t                    fn_dmm_free;

    struct btemic_sco_shm        *shm;
    int                           shm_created;
    u32                           bsa_pid;
    int                           bsa_hooked;
};

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used, visibility("hidden")))
#endif
const volatile struct btemic_hdr H = {
    BTEMIC_MAGIC, BTEMIC_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, BTEMIC_NROWS, 0u, 0u,
    BTEMIC_MAGIC, BTEMIC_HUD_DATA_OFF
};

static inline volatile struct btemic_data *D(void) {
    return (volatile struct btemic_data *)(u64)H.data;
}

static inline i64 be_sc6(i64 nr, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
    register i64 x8 __asm__("x8") = nr;
    register i64 x0 __asm__("x0") = a;
    register i64 x1 __asm__("x1") = b;
    register i64 x2 __asm__("x2") = c;
    register i64 x3 __asm__("x3") = d;
    register i64 x4 __asm__("x4") = e;
    register i64 x5 __asm__("x5") = f;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return x0;
}

static inline u64 be_read_cntvct(void) {
    u64 v; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v)); return v;
}
static inline u64 be_read_cntfrq(void) {
    u64 v; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v)); return v;
}

static inline void be_sleep_ms(u32 ms) {
    struct { i64 tv_sec; i64 tv_nsec; } ts;
    ts.tv_sec  = (i64)(ms / 1000u);
    ts.tv_nsec = (i64)((ms % 1000u) * 1000000u);
    (void)be_sc6(BE_NR_NANOSLEEP, (i64)(u64)&ts, 0, 0, 0, 0, 0);
}

static inline void *be_mmap_anon(u64 len) {
    i64 r = be_sc6(BE_NR_MMAP, 0, (i64)len, 3, 0x22, -1, 0);
    if (r < 0 && r > -4096) return (void *)0;
    return (void *)(u64)r;
}

static inline void be_munmap(void *p, u64 len) {
    if (p) (void)be_sc6(BE_NR_MUNMAP, (i64)(u64)p, (i64)len, 0, 0, 0, 0);
}

static inline void be_close_fd(int fd) {
    if (fd >= 0) (void)be_sc6(BE_NR_CLOSE, fd, 0, 0, 0, 0, 0);
}

static void be_post_toast(volatile struct btemic_data *d, u32 prio, u32 accent, const char *msg) {
    if (d) d->toasts_posted++;
    (void)ux_post_toast(H.base, UX_SRC_BTEMIC, prio, accent, 2000u, UX_TF_REPLACE_SRC, msg);
}
#else
static struct btemic_data *g_host_d;
static struct btemic_hdr   H;
static inline volatile struct btemic_data *D(void) { return g_host_d; }
static u64  be_read_cntvct(void);
static u64  be_read_cntfrq(void);
static void be_sleep_ms(u32 ms);
static void be_post_toast(volatile struct btemic_data *d, u32 prio, u32 accent, const char *msg);
static int  be_host_resolve_bsa(struct btemic_bsa_api *api);
static int  be_host_acquire_avcam(struct btemic_io *io);
static void be_host_release_avcam(struct btemic_io *io);
static int  be_host_install_bsa_hook(struct btemic_io *io, struct btemic_scratch *sc);
static void be_host_remove_bsa_hook(struct btemic_io *io, struct btemic_scratch *sc);
static void be_host_pump_doorbell(struct btemic_sco_shm *shm);
#endif

static void be_zero(void *p, u32 n) {
    u8 *b = (u8 *)p;
    for (u32 i = 0u; i < n; ++i) b[i] = 0u;
}

static void be_copy(void *dst, const void *src, u32 n) {
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (u32 i = 0u; i < n; ++i) d[i] = s[i];
}

static void be_copy_str(char *dst, u32 cap, const char *src) {
    if (!dst || cap == 0u) return;
    u32 i = 0u;
    if (src) {
        while (i + 1u < cap && src[i] != '\0') { dst[i] = src[i]; i++; }
    }
    dst[i] = '\0';
}

static u32 be_app_str(char *dst, u32 pos, u32 cap, const char *s) {
    if (!dst || !s || cap == 0u) return pos;
    while (*s != '\0' && pos + 1u < cap) dst[pos++] = *s++;
    dst[(pos < cap) ? pos : (cap - 1u)] = '\0';
    return pos;
}

static u32 be_app_u32(char *dst, u32 pos, u32 cap, u32 v) {
    char tmp[12];
    u32 n = 0u;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v != 0u && n < 11u);
    while (n > 0u && pos + 1u < cap) dst[pos++] = tmp[--n];
    if (cap > 0u) dst[(pos < cap) ? pos : (cap - 1u)] = '\0';
    return pos;
}

static u32 be_app_ascii_v(char *dst, u32 pos, u32 cap, const volatile char *s, u32 max_in) {
    if (!dst || !s || cap == 0u) return pos;
    for (u32 i = 0u; i < max_in && s[i] != '\0' && pos + 1u < cap; i++) {
        u8 ch = (u8)s[i];
        dst[pos++] = (ch >= 0x20u && ch <= 0x7Eu) ? (char)ch : ' ';
    }
    dst[(pos < cap) ? pos : (cap - 1u)] = '\0';
    return pos;
}

/* =========================================================================
 * Wave 41 NATV Unified Bottom Audio Strip & Corner Pill Integration
 * ========================================================================= */
__attribute__((noinline))
static void be_natv_clear_all(volatile struct btemic_data *d) {
    if (d) __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (!bus) return;
    (void)natv_clear_card(bus, NATV_SRC_BT_EARBUD);
    (void)natv_clear_pill(bus, NATV_SRC_BT_EARBUD);
}

__attribute__((noinline))
static void be_natv_publish_pill(void) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (!bus) return;
    (void)natv_publish_pill(bus, NATV_SRC_BT_EARBUD, NATV_ACCENT_CYAN,
                            NATV_PF_SHOW_REC, 0u, 0u, "BT MIC SCO");
}

__attribute__((noinline))
static void be_natv_publish_card(volatile struct btemic_data *d, u32 mode, int force) {
    if (!d || mode == BTEMIC_MODE_OFF || mode >= BTEMIC_NROWS) return;
    if (__atomic_load_n(&d->natv_minimized, __ATOMIC_ACQUIRE) != 0u) return;
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (!bus) return;
    if (!force && bus->card.seq != 0u && bus->card.src_id != NATV_SRC_BT_EARBUD) return;

    u32 has_aud = d->natv_has_audio ? 1u : 0u;
    u32 dbfs    = has_aud ? d->peak_dbfs_abs : 96u;
    if (dbfs > 96u) dbfs = 96u;
    u32 ml      = has_aud ? btemic_dbfs_to_meter(dbfs) : 0u;

    struct natv_card c;
    natv_zero_card(&c);
    c.src_id    = NATV_SRC_BT_EARBUD;
    c.kind      = NATV_KIND_STRIP_BOTTOM;
    c.accent    = NATV_ACCENT_CYAN;
    c.flags     = NATV_F_DUAL_METERS | NATV_F_DISMISS_MENU;
    c.ttl_ms    = 0u;
    c.meter_l   = ml;
    c.meter_r   = ml;
    c.meter_aux = BTEMIC_METER_HEADROOM_6DB;

    natv_copy_str(c.title, NATV_TITLE_CAP, "BT EARBUD MIC");

    u32 p1 = 0u;
    if (mode == BTEMIC_MODE_LIVE_CVSD || d->active_codec == 1u) {
        p1 = be_app_str(c.line1, p1, NATV_LINE_CAP, "BT SCO CVSD 8KHZ");
        if (d->link_state == BTEMIC_STATE_STREAM_CVSD) {
            (void)be_app_str(c.line1, p1, NATV_LINE_CAP, " * LIVE");
        }
    } else if (mode == BTEMIC_MODE_LIVE_MSBC || d->active_codec == 2u) {
        p1 = be_app_str(c.line1, p1, NATV_LINE_CAP, "BT SCO mSBC 16KHZ");
        if (d->link_state == BTEMIC_STATE_STREAM_MSBC) {
            (void)be_app_str(c.line1, p1, NATV_LINE_CAP, " * LIVE");
        }
    } else if (mode == BTEMIC_MODE_PROBE) {
        (void)be_app_str(c.line1, p1, NATV_LINE_CAP, "BT SCO PROBE * BCM4339");
    } else if (mode == BTEMIC_MODE_PAIR) {
        (void)be_app_str(c.line1, p1, NATV_LINE_CAP, "BT SCO mSBC 16KHZ * PAIR");
    } else {
        (void)be_app_str(c.line1, p1, NATV_LINE_CAP, "BT SCO mSBC 16KHZ * TEST");
    }

    u32 p2 = 0u;
    if (has_aud) {
        p2 = be_app_str(c.line2, p2, NATV_LINE_CAP, "L -");
        p2 = be_app_u32(c.line2, p2, NATV_LINE_CAP, dbfs);
        p2 = be_app_str(c.line2, p2, NATV_LINE_CAP, "DB  R -");
        p2 = be_app_u32(c.line2, p2, NATV_LINE_CAP, dbfs);
        p2 = be_app_str(c.line2, p2, NATV_LINE_CAP, "DB");
    } else if (d->link_state == BTEMIC_STATE_SCANNING) {
        p2 = be_app_str(c.line2, p2, NATV_LINE_CAP, "SCANNING EARBUDS");
    } else if (d->link_state == BTEMIC_STATE_SLC_OPEN) {
        p2 = be_app_str(c.line2, p2, NATV_LINE_CAP, "HFP SLC READY");
    } else {
        p2 = be_app_str(c.line2, p2, NATV_LINE_CAP, "SCO LINK STANDBY");
    }
    if (d->cached_valid && d->cached_name[0] != '\0') {
        p2 = be_app_str(c.line2, p2, NATV_LINE_CAP, " * ");
        (void)be_app_ascii_v(c.line2, p2, NATV_LINE_CAP, d->cached_name, 24u);
    }

    if (d->sco_pkts_rx > 0u) {
        u32 p3 = 0u;
        p3 = be_app_str(c.line3, p3, NATV_LINE_CAP, "SCO PKTS: ");
        (void)be_app_u32(c.line3, p3, NATV_LINE_CAP, d->sco_pkts_rx);
    }

    natv_copy_str(c.hints, NATV_HINTS_CAP, "[MENU] MINIMIZE");
    (void)natv_publish_card(bus, &c);
}

__attribute__((noinline))
static void be_natv_poll_keys(volatile struct btemic_data *d) {
    if (!d) return;
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (!bus) return;
    natv_u32 seq = (natv_u32)__atomic_load_n(&d->natv_action_seq, __ATOMIC_ACQUIRE);
    for (u32 i = 0u; i < 4u; i++) {
        natv_u32 key = natv_poll_action(bus, NATV_SRC_BT_EARBUD, &seq);
        if (key == NATV_KEY_NONE) break;
        if (key == NATV_KEY_MENU) {
            __atomic_store_n(&d->natv_minimized, 1u, __ATOMIC_RELEASE);
            (void)natv_clear_card(bus, NATV_SRC_BT_EARBUD);
            be_natv_publish_pill();
        }
    }
    __atomic_store_n(&d->natv_action_seq, (u32)seq, __ATOMIC_RELEASE);
}

static void be_fmt_hex2(char *dst, u32 val) {
    static const char HEX[] = "0123456789ABCDEF";
    dst[0] = HEX[(val >> 4) & 0xFu];
    dst[1] = HEX[val & 0xFu];
}

static void be_fmt_probe_toast(char out[48], const char *tag, u32 hex_st) {
    /* Pure-integer formatter: "<tag> 0xXX" (or 0xXXXX if > 0xFF) without printf/ADRP/ABS64 */
    u32 i = 0u;
    while (i < 38u && tag[i] != '\0') { out[i] = tag[i]; i++; }
    out[i++] = ' ';
    out[i++] = '0';
    out[i++] = 'x';
    if (hex_st > 0xFFu) {
        be_fmt_hex2(out + i, (hex_st >> 8) & 0xFFu);
        i += 2u;
    }
    be_fmt_hex2(out + i, hex_st & 0xFFu);
    i += 2u;
    out[i] = '\0';
}

static u32 be_alias_to_row(int alias) {
    for (u32 i = 0u; i < BTEMIC_NROWS; ++i) {
        if ((int)BTEMIC_ALIASES[i] == alias) return i;
    }
    return 0xFFFFFFFFu;
}

static void be_sync_hud(volatile struct btemic_data *d) {
    if (!d) return;
    volatile struct btemic_hud_telemetry *h = &d->hud;
    h->version       = BTEMIC_VERSION;
    h->state         = d->link_state;
    h->mode          = d->active_mode;
    h->codec         = d->active_codec;
    h->slots_pushed  = d->slots_pushed;
    h->peak_dbfs_abs = d->peak_dbfs_abs;
    h->probe_flags   = d->probe_flags;
    h->has_bd_addr   = d->cached_valid;
    h->avcam_linked  = (u8)(d->avcam_linked ? 1u : 0u);
    for (u32 i = 0u; i < 6u; ++i) h->bd_addr[i] = d->cached_bd[i];
    for (u32 i = 0u; i < 24u; ++i) h->dev_name[i] = d->cached_name[i];
    __atomic_store_n(&h->magic, BTEMIC_MAGIC, __ATOMIC_RELEASE);
}

/* =========================================================================
 * BSA Asynchronous Callbacks (Lock-Free Atomic Handoff!)
 * ========================================================================= */
static void btemic_mgt_cb(u32 evt, void *p_data) {
    (void)p_data;
    volatile struct btemic_data *d = D();
    if (!d) return;
    if (evt == BTEMIC_MGT_DISCONNECT_EVT) {
        __atomic_add_fetch(&d->mgt_disc_seq, 1u, __ATOMIC_RELEASE);
    }
}

static void btemic_ag_cb(u32 evt, void *p_data) {
    volatile struct btemic_data *d = D();
    if (!d) return;
    if (evt == BTEMIC_AG_OPEN_EVT && p_data) {
        const btemic_bsa_ag_open_msg_t *m = (const btemic_bsa_ag_open_msg_t *)p_data;
        d->cb_open_status = m->status;
        __atomic_add_fetch(&d->ag_open_seq, 1u, __ATOMIC_RELEASE);
    } else if (evt == BTEMIC_AG_CONN_EVT) {
        __atomic_add_fetch(&d->ag_conn_seq, 1u, __ATOMIC_RELEASE);
    } else if (evt == BTEMIC_AG_CLOSE_EVT) {
        __atomic_add_fetch(&d->ag_close_seq, 1u, __ATOMIC_RELEASE);
    } else if (evt == BTEMIC_AG_AT_BAC_EVT && p_data) {
        const btemic_bsa_ag_val_msg_t *m = (const btemic_bsa_ag_val_msg_t *)p_data;
        if (btemic_bac_supports_msbc(m->str)) {
            __atomic_store_n(&d->peer_has_wbs, 1u, __ATOMIC_RELEASE);
        }
        __atomic_add_fetch(&d->ag_bac_seq, 1u, __ATOMIC_RELEASE);
    } else if (evt == BTEMIC_AG_AT_BCS_EVT && p_data) {
        const btemic_bsa_ag_val_msg_t *m = (const btemic_bsa_ag_val_msg_t *)p_data;
        d->cb_bcs_codec = m->num;
        __atomic_add_fetch(&d->ag_bcs_seq, 1u, __ATOMIC_RELEASE);
    }
}

static void btemic_disc_cb(u32 evt, void *p_data) {
    volatile struct btemic_data *d = D();
    if (!d) return;
    if (evt == BTEMIC_DISC_NEW_EVT && p_data) {
        const btemic_bsa_disc_new_msg_t *m = (const btemic_bsa_disc_new_msg_t *)p_data;
        if (!btemic_bd_nonzero(m->bd_addr)) return;
        if (!btemic_cod_is_earbud_hfp(m->class_of_device, m->services)) return;
        if (!d->cand_valid || m->rssi > d->cand_rssi) {
            for (u32 i = 0u; i < 6u; ++i) d->cand_bd[i] = m->bd_addr[i];
            for (u32 i = 0u; i < 23u; ++i) {
                char ch = m->name[i];
                d->cand_name[i] = ch;
                if (ch == '\0') break;
            }
            d->cand_name[23] = '\0';
            d->cand_rssi = m->rssi;
            __atomic_store_n(&d->cand_valid, 1u, __ATOMIC_RELEASE);
        }
    } else if (evt == BTEMIC_DISC_CMPL_EVT) {
        __atomic_add_fetch(&d->disc_cmpl_seq, 1u, __ATOMIC_RELEASE);
    }
}

#ifndef HOST_TEST
/* =========================================================================
 * Target AArch64 HAL: Labels, libbsa.so, libsencore.so DMM, /proc bsa_server
 * ========================================================================= */
static int be_check_words(u64 addr, const u32 *exp, u32 n) {
    const volatile u32 *p = (const volatile u32 *)addr;
    for (u32 i = 0u; i < n; ++i) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static dlsym_t be_get_dlsym(void) {
    if (!H.base) return (dlsym_t)0;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT);
    if (got_val < 0x10000ULL) return (dlsym_t)0;
    if (!be_check_words(H.base + APPFW_DLSYM, G_DLSYM, 4u)) return (dlsym_t)0;
    return (dlsym_t)(H.base + APPFW_DLSYM);
}

static u32 be_label_init_once(volatile struct btemic_data *d) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    dlsym_t sym = be_get_dlsym();
    if (!sym) return 0u;
    u64 a  = (u64)sym((void *)0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffULL)) return 2u;
    if (!be_check_words(lb + LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !be_check_words(lb + LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    d->libobj_base = lb;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 0u;

    mktext_t mkt = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[BTEMIC_NLABELS];
    for (u32 i = 0u; i < BTEMIC_NLABELS; ++i) {
        u32 cur_a = *(const volatile u32 *)(H.base + BTEMIC_LABELS[i].va_a);
        if (!(cur_a == BTEMIC_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (BTEMIC_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + BTEMIC_LABELS[i].va_b);
            if (!(cur_b == BTEMIC_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int tid = mkt((void *)table, BTEMIC_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (tid == -1 || ((u32)tid >> 24u) != 1u) return 3u;
        ids[i] = (u32)tid;
    }

    i64 fd = be_sc6(BE_NR_OPENAT, BE_AT_FDCWD, (i64)(u64)s_pm, 2L, 0, 0, 0);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < BTEMIC_NLABELS; ++i) {
        volatile u32 v = ids[i];
        if (be_sc6(BE_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + BTEMIC_LABELS[i].va_a), 0, 0) != 4) {
            code = 5u; break;
        }
        if (BTEMIC_LABELS[i].va_b) {
            if (be_sc6(BE_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + BTEMIC_LABELS[i].va_b), 0, 0) != 4) {
                code = 5u; break;
            }
        }
    }
    be_close_fd((int)fd);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void be_ensure_labels(volatile struct btemic_data *d) {
    if (!d) return;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &exp, 0xFFu, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 res = be_label_init_once(d);
    __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
}

static int be_resolve_bsa_api(struct btemic_bsa_api *api, volatile struct btemic_data *d) {
    be_zero(api, (u32)sizeof(*api));
    dlsym_t sym = be_get_dlsym();
    if (!sym) { d->err = BTEMIC_ERR_NO_DLSYM; return 0; }
    dlopen_t dlo = (dlopen_t)sym((void *)0, "dlopen");
    void *h = (void *)0;
    if (dlo) {
        h = dlo("libbsa.so", 5);
        if (!h) h = dlo("/usr/lib/libbsa.so", 1);
        if (!h) h = dlo("/lib/libbsa.so", 1);
        if (!h) h = dlo("libbsa.so", 1);
    }
    if (!h) { d->err = BTEMIC_ERR_NO_LIBBSA; return 0; }

#define BE_SYM(field, name) do { \
    void *p_ = sym(h, (name)); \
    if (!p_) { d->err = BTEMIC_ERR_BSA_SYM; return 0; } \
    *(void **)&(api->field) = p_; \
} while (0)
    BE_SYM(mgt_open_init,   "BSA_MgtOpenInit");
    BE_SYM(mgt_open,        "BSA_MgtOpen");
    BE_SYM(mgt_close_init,  "BSA_MgtCloseInit");
    BE_SYM(mgt_close,       "BSA_MgtClose");
    BE_SYM(tm_vsc_init,     "BSA_TmVscInit");
    BE_SYM(tm_vsc,          "BSA_TmVsc");
    BE_SYM(tm_hci_init,     "BSA_TmHciInit");
    BE_SYM(tm_hci_cmd,      "BSA_TmHciCmd");
    BE_SYM(tm_get_hdl_init, "BSA_TmGetHandleInit");
    BE_SYM(tm_get_hdl,      "BSA_TmGetHandle");
    BE_SYM(ag_enable_init,  "BSA_AgEnableInit");
    BE_SYM(ag_enable,       "BSA_AgEnable");
    BE_SYM(ag_disable_init, "BSA_AgDisableInit");
    BE_SYM(ag_disable,      "BSA_AgDisable");
    BE_SYM(ag_reg_init,     "BSA_AgRegisterInit");
    BE_SYM(ag_reg,          "BSA_AgRegister");
    BE_SYM(ag_dereg_init,   "BSA_AgDeregisterInit");
    BE_SYM(ag_dereg,        "BSA_AgDeregister");
    BE_SYM(ag_open_init,    "BSA_AgOpenInit");
    BE_SYM(ag_open,         "BSA_AgOpen");
    BE_SYM(ag_close_init,   "BSA_AgCloseInit");
    BE_SYM(ag_close,        "BSA_AgClose");
    BE_SYM(ag_result_init,  "BSA_AgResultInit");
    BE_SYM(ag_result,       "BSA_AgResult");
    BE_SYM(disc_start_init, "BSA_DiscStartInit");
    BE_SYM(disc_start,      "BSA_DiscStart");
    BE_SYM(disc_abort_init, "BSA_DiscAbortInit");
    BE_SYM(disc_abort,      "BSA_DiscAbort");
    BE_SYM(sec_bond_init,   "BSA_SecBondInit");
    BE_SYM(sec_bond,        "BSA_SecBond");
#undef BE_SYM
    return 1;
}

/* Resolve libsencore.so DMM allocator for 48 KB physical ring -> av-cam.bin BTAB 0x46BF00 */
static int be_resolve_dmm(dmm_alloc_t *out_al, dmm_free_t *out_fr) {
    dlsym_t sym = be_get_dlsym();
    if (!sym) return 0;
    u64 a = (u64)sym((void *)0, "_Z9dmm_allocjPj");
    u64 f = (u64)sym((void *)0, "_Z8dmm_freej");
    if (!a || !f) return 0;
    if (!be_check_words(a, G_DMM_ALLOC, 8u) || !be_check_words(f, G_DMM_FREE, 8u)) return 0;
    *out_al = (dmm_alloc_t)a;
    *out_fr = (dmm_free_t)f;
    return 1;
}

static int be_avcam_acquire(struct btemic_io *io) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    i64 fd = be_sc6(BE_NR_OPENAT, BE_AT_FDCWD, (i64)(u64)s_mem, 2L, 0, 0, 0);
    if (fd < 0) return 0;
    io->devmem_fd = fd;

    i64 m = be_sc6(BE_NR_MMAP, 0, 4096L, 3L, 1L, fd, (i64)(BTAB_AVCAM_PHYS_BASE + (u64)BTAB_MBOX_PAGE));
    if ((m & 0xfffL) != 0L || (u64)m >= 0xfffffffffffff000ULL) {
        be_close_fd((int)fd); io->devmem_fd = -1; return 0;
    }
    io->mbox_map_base = (u64)m;
    volatile struct btab_mailbox *mb = (volatile struct btab_mailbox *)((u64)m + (u64)BTAB_MBOX_PAGE_REL);
    if (__atomic_load_n(&mb->magic, __ATOMIC_ACQUIRE) != BTAB_MAGIC || mb->version != BTAB_VERSION) {
        be_munmap((void *)(u64)m, 4096ULL);
        be_close_fd((int)fd);
        io->mbox_map_base = 0ULL; io->devmem_fd = -1;
        return 0;
    }
    io->mbox = mb;

    if (!be_resolve_dmm(&io->fn_dmm_alloc, &io->fn_dmm_free)) return 0;
    u32 handle = 0u;
    u64 phys = io->fn_dmm_alloc(BTAB_RING_BYTES, &handle);
    if (!phys || (phys & 0xFFFULL) != 0ULL || phys < BE_RAM_LO || phys + BTAB_RING_BYTES > BE_RAM_HI) {
        if (phys) (void)io->fn_dmm_free(handle);
        return 0;
    }
    i64 rm = be_sc6(BE_NR_MMAP, 0, (i64)BTAB_RING_BYTES, 3L, 1L, fd, (i64)phys);
    if ((rm & 0xfffL) != 0L || (u64)rm >= 0xfffffffffffff000ULL) {
        (void)io->fn_dmm_free(handle);
        return 0;
    }
    io->dmm_handle    = handle;
    io->ring_phys     = phys;
    io->ring_map_base = (u64)rm;
    io->ring_va       = (volatile u8 *)(u64)rm;
    for (u32 i = 0u; i < BTAB_RING_BYTES; ++i) io->ring_va[i] = 0u;

    u64 frq = be_read_cntfrq();
    io->max_age_ticks = (frq >= 4ULL) ? (frq / 4ULL) : 6000000ULL;
    io->avcam_wp = __atomic_load_n(&mb->bt_rp, __ATOMIC_ACQUIRE);
    __atomic_store_n(&mb->bt_enable,        0u,                __ATOMIC_RELEASE);
    __atomic_store_n(&mb->bt_ring_phys,     io->ring_phys,     __ATOMIC_RELEASE);
    __atomic_store_n(&mb->bt_ring_bytes,    BTAB_RING_BYTES,   __ATOMIC_RELEASE);
    __atomic_store_n(&mb->bt_wp,            io->avcam_wp,      __ATOMIC_RELEASE);
    __atomic_store_n(&mb->bt_max_age_ticks, io->max_age_ticks, __ATOMIC_RELEASE);
    __atomic_store_n(&mb->gain_q8,          BTAB_GAIN_0DB_Q8,  __ATOMIC_RELEASE);
    __atomic_store_n(&mb->ap_magic,         BTAB_AP_MAGIC,     __ATOMIC_RELEASE);
    __atomic_store_n(&mb->ap_flags,         0u,                __ATOMIC_RELEASE);
    return 1;
}

static void be_avcam_release(struct btemic_io *io) {
    if (io->mbox) {
        __atomic_store_n(&io->mbox->bt_enable, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&io->mbox->ap_flags,  0u, __ATOMIC_RELEASE);
        be_sleep_ms(40u);
        __atomic_store_n(&io->mbox->bt_ring_phys,  0ULL, __ATOMIC_RELEASE);
        __atomic_store_n(&io->mbox->bt_ring_bytes, 0u,   __ATOMIC_RELEASE);
        io->mbox = (volatile struct btab_mailbox *)0;
    }
    if (io->ring_map_base) {
        be_munmap((void *)io->ring_map_base, BTAB_RING_BYTES);
        io->ring_map_base = 0ULL;
        io->ring_va = (volatile u8 *)0;
    }
    if (io->ring_phys && io->fn_dmm_free) {
        (void)io->fn_dmm_free(io->dmm_handle);
        io->ring_phys = 0ULL; io->dmm_handle = 0u;
    }
    if (io->mbox_map_base) {
        be_munmap((void *)io->mbox_map_base, 4096ULL);
        io->mbox_map_base = 0ULL;
    }
    if (io->devmem_fd >= 0) {
        be_close_fd((int)io->devmem_fd);
        io->devmem_fd = -1;
    }
}

/* Pure-syscall /proc scanner to find live `bsa_server` PID (0 libc, 0 popen) */
static void be_fmt_proc_path(char dst[40], u32 pid, const char *suffix) {
    dst[0] = '/'; dst[1] = 'p'; dst[2] = 'r'; dst[3] = 'o'; dst[4] = 'c'; dst[5] = '/';
    char dig[12];
    u32 nd = 0u, v = pid;
    do { dig[nd++] = (char)('0' + (v % 10u)); v /= 10u; } while (v && nd < 10u);
    u32 p = 6u;
    while (nd > 0u) dst[p++] = dig[--nd];
    for (u32 i = 0u; suffix[i] != '\0' && p < 39u; ++i) dst[p++] = suffix[i];
    dst[p] = '\0';
}

static u32 be_find_bsa_server_pid(void) {
    static const char s_proc[] = "/proc";
    static const char s_comm[] = "/comm";
    static const char s_want[] = "bsa_server";

    i64 dfd = be_sc6(BE_NR_OPENAT, BE_AT_FDCWD, (i64)(u64)s_proc, 0x4000L /* AArch64 O_RDONLY|O_DIRECTORY */, 0, 0, 0);
    if (dfd < 0) return 0u;
    u8 dbuf[1024];
    u32 found = 0u;
    for (;;) {
        i64 n = be_sc6(BE_NR_GETDENTS64, dfd, (i64)(u64)dbuf, (i64)sizeof(dbuf), 0, 0, 0);
        if (n <= 0) break;
        i64 pos = 0;
        while (pos + 20 <= n) {
            u16 reclen = (u16)((u16)dbuf[pos + 16] | ((u16)dbuf[pos + 17] << 8));
            if (reclen < 20u || pos + (i64)reclen > n) break;
            const char *nm = (const char *)(dbuf + pos + 19);
            if (nm[0] >= '1' && nm[0] <= '9') {
                u32 pid = 0u;
                int all_dig = 1;
                for (u32 i = 0u; nm[i] != '\0'; ++i) {
                    if (nm[i] < '0' || nm[i] > '9') { all_dig = 0; break; }
                    pid = pid * 10u + (u32)(nm[i] - '0');
                }
                if (all_dig && pid > 1u) {
                    char path[40];
                    be_fmt_proc_path(path, pid, s_comm);
                    i64 cfd = be_sc6(BE_NR_OPENAT, BE_AT_FDCWD, (i64)(u64)path, 0L, 0, 0, 0);
                    if (cfd >= 0) {
                        char cb[24];
                        i64 nr = be_sc6(BE_NR_READ, cfd, (i64)(u64)cb, 20L, 0, 0, 0);
                        be_close_fd((int)cfd);
                        if (nr >= 10) {
                            int eq = 1;
                            for (u32 k = 0u; k < 10u; ++k) {
                                if (cb[k] != s_want[k]) { eq = 0; break; }
                            }
                            if (eq && (nr == 10 || cb[10] == '\n' || cb[10] == '\0')) {
                                found = pid;
                                break;
                            }
                        }
                    }
                }
            }
            pos += (i64)reclen;
        }
        if (found) break;
    }
    be_close_fd((int)dfd);
    return found;
}

static int be_bsa_mem_rd(int fd, u64 va, void *out, u32 len) {
    return be_sc6(BE_NR_PREAD64, fd, (i64)(u64)out, (i64)len, (i64)va, 0, 0) == (i64)len;
}
static int be_bsa_mem_wr(int fd, u64 va, const void *in, u32 len) {
    return be_sc6(BE_NR_PWRITE64, fd, (i64)(u64)in, (i64)len, (i64)va, 0, 0) == (i64)len;
}

static int be_open_create_shm(struct btemic_io *io) {
    static const char s_dir[] = "/tmp_bt";
    static const char s_shm[] = BTEMIC_SHM_PATH;
    /* Strict 0-NAND guard: refuse to create sco_rx.shm unless /tmp_bt is mounted tmpfs/ramfs! */
    u64 sfs[16];
    be_zero(sfs, (u32)sizeof(sfs));
    if (be_sc6(BE_NR_STATFS, (i64)(u64)s_dir, (i64)(u64)sfs, 0, 0, 0, 0) != 0) return 0;
    if (sfs[0] != BE_TMPFS_MAGIC && sfs[0] != BE_RAMFS_MAGIC) return 0;
    /* O_RDWR | O_CREAT = 2 | 0x40 = 0x42, mode 0666 */
    i64 fd = be_sc6(BE_NR_OPENAT, BE_AT_FDCWD, (i64)(u64)s_shm, 0x42L, 0666L, 0, 0);
    if (fd < 0) return 0;
    if (be_sc6(BE_NR_FTRUNCATE, fd, (i64)BTEMIC_SHM_BYTES, 0, 0, 0, 0) != 0) {
        be_close_fd((int)fd);
        return 0;
    }
    i64 m = be_sc6(BE_NR_MMAP, 0, (i64)BTEMIC_SHM_BYTES, 3L, 1L, fd, 0);
    be_close_fd((int)fd);
    if ((m & 0xfffL) != 0L || (u64)m >= 0xfffffffffffff000ULL) return 0;
    io->shm = (struct btemic_sco_shm *)(u64)m;
    io->shm_created = 1;
    be_zero(io->shm, BTEMIC_SHM_BYTES);
    io->shm->version           = BTEMIC_SHM_VERSION;
    io->shm->active_sco_handle = 0xFFFFu;
    io->shm->active            = 1u;
    __atomic_store_n(&io->shm->magic, BTEMIC_SHM_MAGIC, __ATOMIC_RELEASE);
    return 1;
}

static int be_install_bsa_hook(struct btemic_io *io, struct btemic_scratch *sc, volatile struct btemic_data *d) {
    if (io->bsa_hooked) return 1;
    if (!io->shm && !be_open_create_shm(io)) {
        d->err = BTEMIC_ERR_SHM_OPEN;
        return 0;
    }
    u32 pid = be_find_bsa_server_pid();
    if (!pid) { d->err = BTEMIC_ERR_BSA_PID; return 0; }
    io->bsa_pid = pid;
    d->bsa_pid  = pid;

    static const char s_mem_suf[] = "/mem";
    char mpath[40];
    be_fmt_proc_path(mpath, pid, s_mem_suf);
    i64 fd = be_sc6(BE_NR_OPENAT, BE_AT_FDCWD, (i64)(u64)mpath, 2L, 0, 0, 0);
    if (fd < 0) { d->err = BTEMIC_ERR_BSA_PATCH; return 0; }

    /* FAIL-CLOSED GUARD: verify exact Ver. 2.01 stock instructions & cave prologue before writing 1 byte! */
    u32 w_rx = 0u, w_evt = 0u, w_db = 0u, w_sdp = 0u;
    u32 cave_pro[4];
    int ok = be_bsa_mem_rd((int)fd, BSA_HOOK_SCO_RX_VA,   &w_rx,  4u) &&
             be_bsa_mem_rd((int)fd, BSA_HOOK_EVT_TAP_VA,  &w_evt, 4u) &&
             be_bsa_mem_rd((int)fd, BSA_HOOK_DOORBELL_VA, &w_db,  4u) &&
             be_bsa_mem_rd((int)fd, BSA_HOOK_SDP_VER_VA,  &w_sdp, 4u) &&
             be_bsa_mem_rd((int)fd, BSA_CAVE_VA,          cave_pro, 16u);
    if (!ok ||
        w_rx  != BSA_STOCK_SCO_RX_INSN   ||
        w_evt != BSA_STOCK_EVT_TAP_INSN  ||
        w_db  != BSA_STOCK_DOORBELL_INSN ||
        w_sdp != BSA_STOCK_SDP_VER_INSN  ||
        cave_pro[0] != G_BSA_CAVE_STOCK[0] || cave_pro[1] != G_BSA_CAVE_STOCK[1] ||
        cave_pro[2] != G_BSA_CAVE_STOCK[2] || cave_pro[3] != G_BSA_CAVE_STOCK[3]) {
        be_close_fd((int)fd);
        d->err = BTEMIC_ERR_BSA_GUARD;
        return 0;
    }

    /* Back up original uipc_sv_sco_* bytes for 100% lossless Off / L38 restore */
    u32 clen = (u32)sizeof(BSA_CAVE_BIN);
    if (clen > BSA_CAVE_MAX_BYTES || !be_bsa_mem_rd((int)fd, BSA_CAVE_VA, sc->saved_cave_bytes, clen)) {
        be_close_fd((int)fd);
        d->err = BTEMIC_ERR_BSA_PATCH;
        return 0;
    }
    sc->saved_cave_len = clen;

    /* Zero uipc_sv_sco_cb[0] before enabling cave so lazy mmap starts clean */
    u64 zero64 = 0ULL;
    (void)be_bsa_mem_wr((int)fd, BSA_BSS_SHM_PTR_VA, &zero64, 8u);

    /* 1. Write verified AArch64 sidecar cave into dead uipc_sv_sco_* (0x0040c424) FIRST */
    if (!be_bsa_mem_wr((int)fd, BSA_CAVE_VA, BSA_CAVE_BIN, clen)) {
        be_close_fd((int)fd);
        d->err = BTEMIC_ERR_BSA_PATCH;
        return 0;
    }

    /* 2. Patch the 4 aligned 4-byte hook sites atomically (rollback all on any partial failure!) */
    u32 p_rx  = BSA_PATCH_SCO_RX_INSN;
    u32 p_evt = BSA_PATCH_EVT_TAP_INSN;
    u32 p_db  = BSA_PATCH_DOORBELL_INSN;
    u32 p_sdp = BSA_PATCH_SDP_VER_INSN;
    ok = be_bsa_mem_wr((int)fd, BSA_HOOK_SDP_VER_VA,  &p_sdp, 4u) &&
         be_bsa_mem_wr((int)fd, BSA_HOOK_SCO_RX_VA,   &p_rx,  4u) &&
         be_bsa_mem_wr((int)fd, BSA_HOOK_EVT_TAP_VA,  &p_evt, 4u) &&
         be_bsa_mem_wr((int)fd, BSA_HOOK_DOORBELL_VA, &p_db,  4u);
    if (!ok) {
        u32 s_db = BSA_STOCK_DOORBELL_INSN, s_evt = BSA_STOCK_EVT_TAP_INSN;
        u32 s_rx = BSA_STOCK_SCO_RX_INSN,   s_sdp = BSA_STOCK_SDP_VER_INSN;
        (void)be_bsa_mem_wr((int)fd, BSA_HOOK_DOORBELL_VA, &s_db,  4u);
        (void)be_bsa_mem_wr((int)fd, BSA_HOOK_EVT_TAP_VA,  &s_evt, 4u);
        (void)be_bsa_mem_wr((int)fd, BSA_HOOK_SCO_RX_VA,   &s_rx,  4u);
        (void)be_bsa_mem_wr((int)fd, BSA_HOOK_SDP_VER_VA,  &s_sdp, 4u);
        (void)be_bsa_mem_wr((int)fd, BSA_CAVE_VA, sc->saved_cave_bytes, clen);
        (void)be_bsa_mem_wr((int)fd, BSA_BSS_SHM_PTR_VA, &zero64, 8u);
        be_close_fd((int)fd);
        d->err = BTEMIC_ERR_BSA_PATCH;
        return 0;
    }
    be_close_fd((int)fd);

    io->bsa_hooked = 1;
    d->bsa_hooked  = 1u;
    return 1;
}

static void be_remove_bsa_hook(struct btemic_io *io, struct btemic_scratch *sc, volatile struct btemic_data *d) {
    if (io->shm) {
        __atomic_store_n(&io->shm->active,       0u, __ATOMIC_RELEASE);
        __atomic_store_n(&io->shm->teardown_req, 1u, __ATOMIC_RELEASE);
        be_sleep_ms(60u); /* Allow btu_task 20 ms poll to unmap shm inside bsa_server */
    }
    if (io->bsa_hooked && io->bsa_pid > 1u) {
        static const char s_mem_suf[] = "/mem";
        char mpath[40];
        be_fmt_proc_path(mpath, io->bsa_pid, s_mem_suf);
        i64 fd = be_sc6(BE_NR_OPENAT, BE_AT_FDCWD, (i64)(u64)mpath, 2L, 0, 0, 0);
        if (fd >= 0) {
            /* Restore all 4 hook instructions FIRST so bsa_server stops entering cave */
            u32 s_db  = BSA_STOCK_DOORBELL_INSN;
            u32 s_evt = BSA_STOCK_EVT_TAP_INSN;
            u32 s_rx  = BSA_STOCK_SCO_RX_INSN;
            u32 s_sdp = BSA_STOCK_SDP_VER_INSN;
            (void)be_bsa_mem_wr((int)fd, BSA_HOOK_DOORBELL_VA, &s_db,  4u);
            (void)be_bsa_mem_wr((int)fd, BSA_HOOK_EVT_TAP_VA,  &s_evt, 4u);
            (void)be_bsa_mem_wr((int)fd, BSA_HOOK_SCO_RX_VA,   &s_rx,  4u);
            (void)be_bsa_mem_wr((int)fd, BSA_HOOK_SDP_VER_VA,  &s_sdp, 4u);
            be_sleep_ms(35u);
            if (sc && sc->saved_cave_len > 0u && sc->saved_cave_len <= BSA_CAVE_MAX_BYTES) {
                (void)be_bsa_mem_wr((int)fd, BSA_CAVE_VA, sc->saved_cave_bytes, sc->saved_cave_len);
            }
            u64 zero64 = 0ULL;
            (void)be_bsa_mem_wr((int)fd, BSA_BSS_SHM_PTR_VA, &zero64, 8u);
            be_close_fd((int)fd);
        }
        io->bsa_hooked = 0;
        if (d) d->bsa_hooked = 0u;
    }
    if (io->shm) {
        be_munmap(io->shm, BTEMIC_SHM_BYTES);
        io->shm = (struct btemic_sco_shm *)0;
    }
    if (io->shm_created) {
        static const char s_shm[] = BTEMIC_SHM_PATH;
        (void)be_sc6(BE_NR_UNLINKAT, BE_AT_FDCWD, (i64)(u64)s_shm, 0, 0, 0, 0);
        io->shm_created = 0;
    }
}
#endif

/* =========================================================================
 * Doorbell RPC Helper (Runs VSC/HCI/Handle Cmds Safely on bsa_server BTU_TASK)
 * ========================================================================= */
static int be_doorbell_rpc(struct btemic_sco_shm *shm, u32 op, u16 vsc_op,
                           const u8 *payload, u16 len, const u8 bd[6], u32 *out_res) {
    if (!shm || len > 64u) return 0;
    shm->cmd_op         = op;
    shm->cmd_vsc_opcode = vsc_op;
    shm->cmd_len        = len;
    if (payload && len > 0u) be_copy(shm->cmd_payload, payload, len);
    if (bd) {
        be_copy(shm->cmd_bd_addr, bd, 6u);
        shm->cmd_transport = 1u;
    }
    u32 next_seq = shm->cmd_seq + 1u;
    __atomic_store_n(&shm->cmd_seq, next_seq, __ATOMIC_RELEASE);
#ifdef HOST_TEST
    be_host_pump_doorbell(shm);
#endif
    for (u32 i = 0u; i < 40u; ++i) {
        if (__atomic_load_n(&shm->cmd_ack, __ATOMIC_ACQUIRE) == next_seq) {
            if (out_res) *out_res = shm->cmd_result;
            return 1;
        }
        be_sleep_ms(10u);
    }
    return 0;
}

/* =========================================================================
 * BSA Control Plane: MGT Bringup, Phase-0 Probe, Pair/Connect HFP 1.6 WBS
 * ========================================================================= */
static int be_mgt_bringup(const struct btemic_bsa_api *api, volatile struct btemic_data *d) {
    if (d->bsa_ready) return 1;
    d->link_state = BTEMIC_STATE_INIT;
    be_sync_hud(d);

    btemic_bsa_mgt_open_t mo;
    be_zero(&mo, (u32)sizeof(mo));
    api->mgt_open_init(&mo);
    be_copy_str(mo.uipc_path, (u32)sizeof(mo.uipc_path), "/tmp_bt/");
    mo.callback = btemic_mgt_cb;
    int st = api->mgt_open(&mo);
    if (st == BTEMIC_BSA_SUCCESS) {
        d->mgt_owned = 1u;
    } else if (st == BTEMIC_BSA_ALREADY_CONNECTED) {
        d->mgt_owned = 0u;
    } else {
        d->err = BTEMIC_ERR_MGT_OPEN;
        d->link_state = BTEMIC_STATE_ERROR;
        return 0;
    }
    d->bsa_ready = 1u;
    return 1;
}

/*
 * Row 1: Safe Phase-0 BCM4339 Silicon Probe (ZERO bsa_server RAM patches!)
 *   1. BSA_TmHciCmd(0x1002, no_opcode_swap=1) -> Read_Local_Supported_Commands (0x0428/0x043D/0x0C26/0x0C2F)
 *   2. BSA_TmHciCmd(0x1005, no_opcode_swap=1) -> Read_Buffer_Size (sync pkt len >= 60, num >= 2)
 *   3. BSA_TmVsc(0xFC1C, [0x01,0,0,0,0])      -> Write_SCO_PCM_Int_Param (SCO_Routing = HCI)
 *   4. Restore BSA_TmVsc(0xFC1C, [0x00,0,0,0,0]) immediately!
 */
static int be_run_silicon_probe(const struct btemic_bsa_api *api, volatile struct btemic_data *d,
                                struct btemic_probe_result *out_pr) {
    struct btemic_probe_result pr;
    be_zero(&pr, (u32)sizeof(pr));
    d->link_state = BTEMIC_STATE_PROBING;
    be_sync_hud(d);

    /* Step 1: HCI_Read_Local_Supported_Commands (0x1002) */
    btemic_bsa_tm_hci_t hci;
    be_zero(&hci, (u32)sizeof(hci));
    api->tm_hci_init(&hci);
    hci.opcode         = 0x1002u;
    hci.length         = 0u;
    hci.no_opcode_swap = 1u;
    int st = api->tm_hci_cmd(&hci);
    if (st != BTEMIC_BSA_SUCCESS || hci.status != 0u) {
        pr.hci_err_status = (st != 0) ? (u16)st : hci.status;
        d->err = BTEMIC_ERR_PROBE_1002;
        d->probe_flags = 0u;
        char msg[48];
        be_fmt_probe_toast(msg, "BT SCO PROBE \xc2\xb7 1002", pr.hci_err_status);
        be_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, msg);
        if (out_pr) *out_pr = pr;
        return 0;
    }
    pr.flags |= btemic_probe_parse_1002(hci.data, hci.length);

    /* Step 2: HCI_Read_Buffer_Size (0x1005) */
    be_zero(&hci, (u32)sizeof(hci));
    api->tm_hci_init(&hci);
    hci.opcode         = 0x1005u;
    hci.length         = 0u;
    hci.no_opcode_swap = 1u;
    st = api->tm_hci_cmd(&hci);
    if (st != BTEMIC_BSA_SUCCESS || hci.status != 0u ||
        !btemic_probe_parse_1005(hci.data, hci.length, &pr.sco_pkt_len, &pr.sco_num_pkts)) {
        pr.hci_err_status = (st != 0) ? (u16)st : hci.status;
        d->err = BTEMIC_ERR_PROBE_1005;
        d->probe_flags = pr.flags;
        char msg[48];
        be_fmt_probe_toast(msg, "BT SCO PROBE \xc2\xb7 1005", pr.hci_err_status);
        be_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, msg);
        if (out_pr) *out_pr = pr;
        return 0;
    }
    pr.flags |= BTEMIC_PROBE_F_1005_OK;

    /* Step 3: Broadcom VSC 0xFC1C Write_SCO_PCM_Int_Param ([SCO_Routing=0x01, 0, 0, 0, 0]) */
    btemic_bsa_tm_vsc_t vsc;
    be_zero(&vsc, (u32)sizeof(vsc));
    api->tm_vsc_init(&vsc);
    vsc.opcode  = 0xFC1Cu;
    vsc.length  = 5u;
    vsc.data[0] = 0x01u; /* SCO_Routing = HCI UART 0x03 */
    st = api->tm_vsc(&vsc);
    /* Ver. 2.01 bsa_sv_tm_vsc_cback @ 0x4d59b4 sets vsc.status = 0x044D (returned by BSA_TmVsc)
     * on non-zero HCI command-complete status while placing the real BCM4339 HCI error byte in vsc.data[0]. */
    if (st == 0 && vsc.status == 0u) {
        pr.fc1c_status = (vsc.length >= 1u) ? (u16)vsc.data[0] : 0u;
    } else if ((st == 0x044D || vsc.status == 0x044Du) && vsc.length >= 1u && vsc.data[0] != 0u) {
        pr.fc1c_status = (u16)vsc.data[0];
    } else {
        pr.fc1c_status = (st != 0) ? (u16)st : vsc.status;
    }
    d->probe_fc1c_st = pr.fc1c_status;

    /* Step 4: Restore stock [0x00, 0, 0, 0, 0] immediately! */
    be_zero(&vsc, (u32)sizeof(vsc));
    api->tm_vsc_init(&vsc);
    vsc.opcode  = 0xFC1Cu;
    vsc.length  = 5u;
    vsc.data[0] = 0x00u;
    (void)api->tm_vsc(&vsc);

    if (pr.fc1c_status != 0u) {
        d->err = BTEMIC_ERR_PROBE_FC1C;
        d->probe_flags = pr.flags;
        char msg[48];
        be_fmt_probe_toast(msg, "BT SCO PROBE \xc2\xb7 FC1C", pr.fc1c_status);
        be_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, msg);
        if (out_pr) *out_pr = pr;
        return 0;
    }

    pr.flags |= BTEMIC_PROBE_F_FC1C_OK;
    d->probe_flags = pr.flags;
    if ((pr.flags & BTEMIC_PROBE_F_043D) != 0u) {
        be_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, "BT SCO PROBE \xc2\xb7 PASS (043D)");
    } else {
        be_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, "BT SCO PROBE \xc2\xb7 PASS (0428)");
    }
    if (out_pr) *out_pr = pr;
    be_sync_hud(d);
    return 1;
}

static int be_ag_bringup(const struct btemic_bsa_api *api, volatile struct btemic_data *d) {
    if (d->ag_ready) return 1;
    btemic_bsa_ag_enable_t en;
    be_zero(&en, (u32)sizeof(en));
    api->ag_enable_init(&en);
    en.p_cback = btemic_ag_cb;
    if (api->ag_enable(&en) != BTEMIC_BSA_SUCCESS) {
        d->err = BTEMIC_ERR_AG_ENABLE;
        return 0;
    }

    btemic_bsa_ag_register_t rg;
    be_zero(&rg, (u32)sizeof(rg));
    api->ag_reg_init(&rg);
    rg.services  = BTEMIC_BSA_SVC_HFP_HSP;
    rg.features  = (u16)(BTEMIC_BSA_AG_FEAT_CODEC | BTEMIC_BSA_AG_FEAT_ECNR);
    rg.sco_route = BTEMIC_BSA_AG_SCO_ROUTE_PCM; /* CRITICAL: 0 bypasses bsa_sco_set_route 0xD2! */
    be_copy_str(rg.service_name[0], 150u, "A7C2 HFP AG");
    be_copy_str(rg.service_name[1], 150u, "A7C2 HFP AG");
    if (api->ag_reg(&rg) != BTEMIC_BSA_SUCCESS) {
        d->err = BTEMIC_ERR_AG_REG;
        return 0;
    }
    d->ag_handle = rg.hndl;
    d->ag_ready  = 1u;
    return 1;
}

static void be_ag_send_unat(const struct btemic_bsa_api *api, u16 hndl, const char *str, u8 ok_flag) {
    btemic_bsa_ag_result_t res;
    be_zero(&res, (u32)sizeof(res));
    api->ag_result_init(&res);
    res.hndl    = hndl;
    res.result  = BTEMIC_BSA_AG_RES_UNAT;
    res.ok_flag = ok_flag;
    if (str && str[0] != '\0') be_copy_str(res.str, (u32)sizeof(res.str), str);
    (void)api->ag_result(&res);
}

static int be_scan_and_connect_earbuds(const struct btemic_bsa_api *api, volatile struct btemic_data *d,
                                       int want_wbs) {
    if (!be_ag_bringup(api, d)) return 0;

    if (!d->cached_valid) {
        d->link_state = BTEMIC_STATE_SCANNING;
        d->cand_valid = 0u;
        d->cand_rssi  = -128;
        d->disc_cmpl_seen = __atomic_load_n(&d->disc_cmpl_seq, __ATOMIC_ACQUIRE);
        be_sync_hud(d);
        be_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_CYAN, "BT MIC \xc2\xb7 SCANNING EARBUDS");

        btemic_bsa_disc_start_t ds;
        be_zero(&ds, (u32)sizeof(ds));
        api->disc_start_init(&ds);
        ds.duration    = 8u;
        ds.p_cback     = btemic_disc_cb;
        ds.services    = BTEMIC_BSA_SVC_HFP_HSP;
        ds.device_type = BTEMIC_BSA_DISC_DEV_BR_EDR;
        if (api->disc_start(&ds) != BTEMIC_BSA_SUCCESS) {
            d->err = BTEMIC_ERR_DISC_START;
            return 0;
        }
        for (u32 i = 0u; i < 400u; ++i) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
                __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE) == BTEMIC_MODE_OFF) {
                btemic_bsa_disc_abort_t da;
                be_zero(&da, (u32)sizeof(da));
                api->disc_abort_init(&da);
                (void)api->disc_abort(&da);
                return 0;
            }
            if (__atomic_load_n(&d->disc_cmpl_seq, __ATOMIC_ACQUIRE) != d->disc_cmpl_seen) break;
            be_sleep_ms(20u);
        }
        if (!__atomic_load_n(&d->cand_valid, __ATOMIC_ACQUIRE)) {
            d->err = BTEMIC_ERR_NO_EARBUDS;
            be_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "BT MIC \xc2\xb7 NO EARBUDS FOUND");
            return 0;
        }
        for (u32 i = 0u; i < 6u; ++i) d->cached_bd[i] = d->cand_bd[i];
        for (u32 i = 0u; i < 24u; ++i) d->cached_name[i] = d->cand_name[i];
        d->cached_valid = 1u;

        btemic_bsa_sec_bond_t sb;
        be_zero(&sb, (u32)sizeof(sb));
        api->sec_bond_init(&sb);
        for (u32 i = 0u; i < 6u; ++i) sb.bd_addr[i] = d->cached_bd[i];
        (void)api->sec_bond(&sb);
    }

    if (!d->slc_open) {
        d->ag_conn_seen = __atomic_load_n(&d->ag_conn_seq, __ATOMIC_ACQUIRE);
        d->ag_bac_seen  = __atomic_load_n(&d->ag_bac_seq,  __ATOMIC_ACQUIRE);
        d->ag_bcs_seen  = __atomic_load_n(&d->ag_bcs_seq,  __ATOMIC_ACQUIRE);
        d->peer_has_wbs = 0u;

        btemic_bsa_ag_open_t op;
        be_zero(&op, (u32)sizeof(op));
        api->ag_open_init(&op);
        for (u32 i = 0u; i < 6u; ++i) op.bd_addr[i] = d->cached_bd[i];
        op.hndl     = (u16)d->ag_handle;
        op.services = BTEMIC_BSA_SVC_HFP_HSP;
        if (api->ag_open(&op) != BTEMIC_BSA_SUCCESS) {
            d->err = BTEMIC_ERR_AG_OPEN;
            return 0;
        }
        for (u32 i = 0u; i < 200u; ++i) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
            if (__atomic_load_n(&d->ag_conn_seq, __ATOMIC_ACQUIRE) != d->ag_conn_seen) {
                d->slc_open = 1u;
                break;
            }
            be_sleep_ms(20u);
        }
        if (!d->slc_open) {
            d->err = BTEMIC_ERR_AG_OPEN;
            be_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "BT MIC \xc2\xb7 HFP OPEN FAIL");
            return 0;
        }
    }

    /* HFP 1.6 WBS codec negotiation: send +BCS: 2 and wait for AT+BCS=2 -> OK */
    if (want_wbs && __atomic_load_n(&d->peer_has_wbs, __ATOMIC_ACQUIRE) != 0u) {
        d->ag_bcs_seen = __atomic_load_n(&d->ag_bcs_seq, __ATOMIC_ACQUIRE);
        be_ag_send_unat(api, (u16)d->ag_handle, "+BCS: 2", 0u);
        for (u32 i = 0u; i < 50u; ++i) {
            if (__atomic_load_n(&d->ag_bcs_seq, __ATOMIC_ACQUIRE) != d->ag_bcs_seen) {
                if (d->cb_bcs_codec == 2u) {
                    be_ag_send_unat(api, (u16)d->ag_handle, "", 1u); /* OK */
                }
                break;
            }
            be_sleep_ms(20u);
        }
    }

    d->link_state = BTEMIC_STATE_SLC_OPEN;
    be_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL,
                  d->peer_has_wbs ? "BT MIC \xc2\xb7 HFP 1.6 WBS OK" : "BT MIC \xc2\xb7 HFP CVSD OK");
    be_sync_hud(d);
    return 1;
}

static void be_push_48k_to_btab(struct btemic_io *io, struct btemic_scratch *sc,
                                volatile struct btemic_data *d, const i16 *lr, u32 nframes) {
    u32 idx = 0u;
    while (idx < nframes) {
        u32 room = BTAB_SLOT_FRAMES - sc->slot_fill_frames;
        u32 take = (nframes - idx < room) ? (nframes - idx) : room;
        be_copy(sc->slot_accum + sc->slot_fill_frames * 2u, lr + idx * 2u, take * 4u);
        sc->slot_fill_frames += take;
        idx += take;
        if (sc->slot_fill_frames >= BTAB_SLOT_FRAMES) {
            d->peak_dbfs_abs  = btemic_pcm_peak_dbfs_abs(sc->slot_accum, BTAB_SLOT_FRAMES);
            d->natv_has_audio = 1u;
            if (io->mbox && io->ring_va) {
                u32 wp_off = io->avcam_wp % BTAB_RING_BYTES;
                const u8 *src = (const u8 *)sc->slot_accum;
                for (u32 k = 0u; k < BTAB_SLOT_BYTES; ++k) {
                    io->ring_va[(wp_off + k) % BTAB_RING_BYTES] = src[k];
                }
                io->avcam_wp += BTAB_SLOT_BYTES;
                __atomic_store_n(&io->mbox->bt_wp,            io->avcam_wp,       __ATOMIC_RELEASE);
                __atomic_store_n(&io->mbox->bt_heartbeat_cnt, be_read_cntvct(),   __ATOMIC_RELEASE);
                __atomic_store_n(&io->mbox->ap_flags,         BTAB_APF_CONNECTED, __ATOMIC_RELEASE);
                __atomic_store_n(&io->mbox->bt_enable,        1u,                 __ATOMIC_RELEASE);
            }
            d->slots_pushed++;
            sc->slot_fill_frames = 0u;
        }
    }
}

/* Row 5: Pure-Integer In-RAM Loopback Self-Test (mSBC + CVSD + 3x/6x + BTAB ring packing!) */
static int be_run_loopback_selftest(struct btemic_io *io, struct btemic_scratch *sc,
                                    volatile struct btemic_data *d) {
    d->link_state = BTEMIC_STATE_SELFTEST;
    be_sync_hud(d);

    /* Pure-integer 1 kHz sine table @ 16 kHz (16 exact samples/cycle, peak = 12000) */
    static const i16 SIN16[16] = {
           0,  4592,  8485, 11087, 12000, 11087,  8485,  4592,
           0, -4592, -8485,-11087,-12000,-11087, -8485, -4592
    };
    /* Pure-integer 1 kHz sine table @ 8 kHz (8 exact samples/cycle, peak = 12000) */
    static const i16 SIN8[8] = { 0, 8485, 12000, 8485, 0, -8485, -12000, -8485 };

    /* 1. mSBC 16 kHz encode -> 60 B H2 eSCO framing -> decode -> 3x 48 kHz upsample */
    btemic_msbc_enc_init(&sc->msbc_enc);
    btemic_msbc_dec_init(&sc->msbc_dec);
    btemic_upsampler_init(&sc->upsamp, 3u);
    sc->slot_fill_frames = 0u;

    u32 msbc_energy = 0u;
    for (u32 f = 0u; f < 6u; ++f) {
        i16 in120[120];
        for (u32 i = 0u; i < 120u; ++i) in120[i] = SIN16[(f * 120u + i) & 15u];
        u8 pkt60[60];
        btemic_msbc_fill_silence_60(pkt60, (u8)(f & 3u));
        btemic_msbc_encode_frame(&sc->msbc_enc, in120, pkt60 + 2);
        if (!btemic_msbc_decode_esco_pkt(&sc->msbc_dec, pkt60, 60u, 0u, sc->mono_tmp)) {
            d->err = BTEMIC_ERR_SELFTEST;
            be_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "BT MIC TEST \xc2\xb7 MSBC FAIL");
            return 0;
        }
        u32 n48 = btemic_upsample_to_48k_stereo(&sc->upsamp, sc->mono_tmp, 120u, sc->stereo_pkt);
        if (f >= 2u) {
            for (u32 i = 0u; i < n48; ++i) {
                i32 v = sc->stereo_pkt[2u * i];
                msbc_energy += (u32)(v < 0 ? -v : v);
            }
        }
        be_push_48k_to_btab(io, sc, d, sc->stereo_pkt, n48);
    }

    /* 2. CVSD 8 kHz encode -> 60 B decode -> 6x 48 kHz upsample */
    btemic_cvsd_init(&sc->cvsd_enc);
    btemic_cvsd_init(&sc->cvsd_dec);
    btemic_upsampler_init(&sc->upsamp, 6u);
    u32 cvsd_energy = 0u;
    for (u32 f = 0u; f < 6u; ++f) {
        i16 in60[60];
        for (u32 i = 0u; i < 60u; ++i) in60[i] = SIN8[(f * 60u + i) & 7u];
        u8 pkt60[60];
        btemic_cvsd_encode_60(&sc->cvsd_enc, in60, pkt60);
        btemic_cvsd_decode_60(&sc->cvsd_dec, pkt60, 0u, sc->mono_tmp);
        u32 n48 = btemic_upsample_to_48k_stereo(&sc->upsamp, sc->mono_tmp, 60u, sc->stereo_pkt);
        if (f >= 2u) {
            for (u32 i = 0u; i < n48; ++i) {
                i32 v = sc->stereo_pkt[2u * i];
                cvsd_energy += (u32)(v < 0 ? -v : v);
            }
        }
        be_push_48k_to_btab(io, sc, d, sc->stereo_pkt, n48);
    }

    if (sc->msbc_dec.frames_ok != 6u || sc->cvsd_dec.pkts_ok != 6u ||
        msbc_energy < 500000u || cvsd_energy < 500000u) {
        d->err = BTEMIC_ERR_SELFTEST;
        be_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "BT MIC TEST \xc2\xb7 DSP FAIL");
        return 0;
    }

    d->selftest_passes++;
    be_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, "BT MIC TEST \xc2\xb7 PASS");
    be_sync_hud(d);
    return 1;
}

static void be_teardown_sco_stream(struct btemic_io *io, struct btemic_scratch *sc,
                                   volatile struct btemic_data *d) {
    if (io->mbox) {
        __atomic_store_n(&io->mbox->bt_enable, 0u, __ATOMIC_RELEASE);
    }
    if (io->shm && io->bsa_hooked) {
        u32 sco_h = __atomic_load_n(&io->shm->active_sco_handle, __ATOMIC_ACQUIRE);
        if (sco_h < 0x1000u) {
            u8 cmd[8];
            u16 clen = btemic_build_hci_0406(cmd, (u16)sco_h, 0x13u);
            (void)be_doorbell_rpc(io->shm, BTEMIC_CMD_RAW_HCI, 0u, cmd, clen, (const u8 *)0, (u32 *)0);
        }
        /* Restore stock PCM routing (0xFC1C [0x00, 0, 0, 0, 0]) */
        u8 vsc_off[5] = { 0u, 0u, 0u, 0u, 0u };
        (void)be_doorbell_rpc(io->shm, BTEMIC_CMD_VSC, 0xFC1Cu, vsc_off, 5u, (const u8 *)0, (u32 *)0);
    }
#ifndef HOST_TEST
    be_remove_bsa_hook(io, sc, d);
#else
    be_host_remove_bsa_hook(io, sc);
    if (d) d->bsa_hooked = 0u;
#endif
    d->active_codec = 0u;
}

static void be_teardown_bsa(const struct btemic_bsa_api *api, volatile struct btemic_data *d) {
    if (d->slc_open) {
        btemic_bsa_ag_close_t cl;
        be_zero(&cl, (u32)sizeof(cl));
        api->ag_close_init(&cl);
        cl.hndl = (u16)d->ag_handle;
        (void)api->ag_close(&cl);
        d->slc_open = 0u;
    }
    if (d->ag_ready) {
        btemic_bsa_ag_deregister_t dr;
        be_zero(&dr, (u32)sizeof(dr));
        api->ag_dereg_init(&dr);
        dr.hndl = (u16)d->ag_handle;
        (void)api->ag_dereg(&dr);
        btemic_bsa_ag_disable_t ds;
        be_zero(&ds, (u32)sizeof(ds));
        api->ag_disable_init(&ds);
        (void)api->ag_disable(&ds);
        d->ag_ready = 0u;
    }
    if (d->bsa_ready && d->mgt_owned) {
        btemic_bsa_mgt_close_t mc;
        be_zero(&mc, (u32)sizeof(mc));
        api->mgt_close_init(&mc);
        (void)api->mgt_close(&mc);
        d->mgt_owned = 0u;
    }
    d->bsa_ready = 0u;
}

static int be_ensure_bsa_hook(struct btemic_io *io, struct btemic_scratch *sc, volatile struct btemic_data *d) {
    if (io->bsa_hooked) return 1;
#ifndef HOST_TEST
    return be_install_bsa_hook(io, sc, d);
#else
    if (!be_host_install_bsa_hook(io, sc)) { d->err = BTEMIC_ERR_BSA_GUARD; return 0; }
    d->bsa_hooked = 1u;
    return 1;
#endif
}

static int be_start_esco_stream(const struct btemic_bsa_api *api, struct btemic_io *io,
                                struct btemic_scratch *sc, volatile struct btemic_data *d,
                                int want_msbc) {
    /* CRITICAL: install guarded bsa_server hook BEFORE BSA_AgRegister() so Hook 3
     * (0x004908F4: mov w2,#0x105 -> #0x106) is active when bta_ag_add_record runs! */
    if (!be_ensure_bsa_hook(io, sc, d)) return 0;

    if (!be_scan_and_connect_earbuds(api, d, want_msbc)) return 0;

    if (!io->mbox) {
#ifndef HOST_TEST
        d->avcam_linked = be_avcam_acquire(io) ? 1u : 0u;
#else
        d->avcam_linked = be_host_acquire_avcam(io) ? 1u : 0u;
#endif
    }

    int use_043d = (want_msbc &&
                    ((d->probe_flags & BTEMIC_PROBE_F_1002_OK) == 0u ||
                     (d->probe_flags & BTEMIC_PROBE_F_043D) != 0u)) ? 1 : 0;

    /* Prepare TX silence keepalive & incoming 0x04 auto-accept template in shm */
    if (want_msbc) {
        btemic_msbc_fill_silence_60(io->shm->tx_silence_payload, 0u);
        io->shm->tx_keepalive_en = 1u;
    } else {
        for (u32 i = 0u; i < 60u; ++i) io->shm->tx_silence_payload[i] = 0x55u;
        io->shm->tx_keepalive_en = 2u;
    }
    if (use_043d) {
        (void)btemic_build_hci_043e_tpl(io->shm->accept_hci_template, want_msbc);
    } else {
        (void)btemic_build_hci_0429_tpl(io->shm->accept_hci_template, want_msbc);
    }
    io->shm->auto_accept_esco = 1u;

    /* Wait briefly for bsa_server BTU_TASK to map /tmp_bt/sco_rx.shm */
    for (u32 i = 0u; i < 20u && io->shm->doorbell_ticks == 0u; ++i) {
#ifdef HOST_TEST
        be_host_pump_doorbell(io->shm);
#else
        be_sleep_ms(15u);
#endif
    }

    /* 1. Broadcom VSC 0xFC1C: route SCO over HCI UART (0x03) */
    u8 vsc_hci[5] = { 0x01u, 0x00u, 0x00u, 0x00u, 0x00u };
    if (!be_doorbell_rpc(io->shm, BTEMIC_CMD_VSC, 0xFC1Cu, vsc_hci, 5u, (const u8 *)0, (u32 *)0)) {
        d->err = BTEMIC_ERR_SCO_SETUP;
        return 0;
    }

    /* 2. HCI_Write_Voice_Setting (0x0C26) + HCI_Write_Synchronous_Flow_Control_Enable (0x0C2F) */
    u8 hci_buf[64];
    u16 hlen = btemic_build_hci_0c26(hci_buf, want_msbc ? 0x0063u : 0x0060u);
    (void)be_doorbell_rpc(io->shm, BTEMIC_CMD_RAW_HCI, 0u, hci_buf, hlen, (const u8 *)0, (u32 *)0);
    hlen = btemic_build_hci_0c2f(hci_buf, 1u);
    (void)be_doorbell_rpc(io->shm, BTEMIC_CMD_RAW_HCI, 0u, hci_buf, hlen, (const u8 *)0, (u32 *)0);

    /* 3. Resolve live BR/EDR ACL handle via BTM_GetHCIConnHandle (doorbell) or BSA_TmGetHandle */
    u32 acl_hdl = 0xFFFFu;
    u8 bd_local[6];
    for (u32 i = 0u; i < 6u; ++i) bd_local[i] = d->cached_bd[i];
    (void)be_doorbell_rpc(io->shm, BTEMIC_CMD_GET_ACL_HANDLE, 0u, (const u8 *)0, 0u, bd_local, &acl_hdl);
    if (acl_hdl >= 0x1000u) {
        btemic_bsa_tm_get_handle_t gh;
        be_zero(&gh, (u32)sizeof(gh));
        api->tm_get_hdl_init(&gh);
        for (u32 i = 0u; i < 6u; ++i) gh.bd_addr[i] = d->cached_bd[i];
        gh.transport = 1u;
        if (api->tm_get_hdl(&gh) == BTEMIC_BSA_SUCCESS && gh.handle < 0x1000u) {
            acl_hdl = gh.handle;
        }
    }
    if (acl_hdl >= 0x1000u) {
        d->err = BTEMIC_ERR_SCO_SETUP;
        be_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "BT MIC \xc2\xb7 NO ACL HANDLE");
        return 0;
    }

    /* 4. Fire 0x043D (Enhanced) or 0x0428 (Legacy) Setup Synchronous Connection */
    if (use_043d) {
        hlen = btemic_build_hci_043d(hci_buf, (u16)acl_hdl, want_msbc);
    } else {
        hlen = btemic_build_hci_0428(hci_buf, (u16)acl_hdl, want_msbc);
    }
    if (!be_doorbell_rpc(io->shm, BTEMIC_CMD_RAW_HCI, 0u, hci_buf, hlen, (const u8 *)0, (u32 *)0)) {
        d->err = BTEMIC_ERR_SCO_SETUP;
        return 0;
    }

    /* Initialize decoder & polyphase upsampler */
    btemic_msbc_dec_init(&sc->msbc_dec);
    btemic_cvsd_init(&sc->cvsd_dec);
    btemic_upsampler_init(&sc->upsamp, want_msbc ? 3u : 6u);
    sc->slot_fill_frames = 0u;

    d->active_codec = want_msbc ? 2u : 1u;
    d->link_state   = want_msbc ? BTEMIC_STATE_STREAM_MSBC : BTEMIC_STATE_STREAM_CVSD;
    be_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL,
                  want_msbc ? "BT MIC \xc2\xb7 LIVE 16KHZ MSBC" : "BT MIC \xc2\xb7 LIVE 8KHZ CVSD");
    be_natv_publish_card(d, want_msbc ? BTEMIC_MODE_LIVE_MSBC : BTEMIC_MODE_LIVE_CVSD, 0);
    be_sync_hud(d);
    return 1;
}

/* =========================================================================
 * Worker Main Loop (SCHED_OTHER Detached Thread — 0 Static Mutable Globals!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6worker"), used, noinline))
#endif
#ifndef HOST_TEST
static void be_ensure_worker(volatile struct btemic_data *d);
#endif
void *btemic_worker_main(void *arg) {
    (void)arg;
    volatile struct btemic_data *d = D();
    if (!d) return (void *)0;
    __atomic_store_n(&d->worker_state, BE_WORKER_RUNNING, __ATOMIC_RELEASE);

    struct btemic_bsa_api api;
    struct btemic_io io;
    be_zero(&io, (u32)sizeof(io));
    io.devmem_fd = -1;

    int bsa_ok = 0;
#ifndef HOST_TEST
    struct btemic_scratch *sc = (struct btemic_scratch *)be_mmap_anon(BE_SCRATCH_MMAP_BYTES);
    bsa_ok = be_resolve_bsa_api(&api, d);
#else
    struct btemic_scratch sc_stack;
    struct btemic_scratch *sc = &sc_stack;
    bsa_ok = be_host_resolve_bsa(&api);
#endif
    if (!sc) {
        d->err = BTEMIC_ERR_MMAP;
        d->link_state = BTEMIC_STATE_ERROR;
        goto exit_worker;
    }
    be_zero(sc, (u32)sizeof(*sc));
    d->mmap_live = 1u;

    int stream_codec = 0; /* 0=none, 1=CVSD, 2=mSBC */

    while (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
        u32 mode = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);
        if (mode == BTEMIC_MODE_OFF) break;

        u32 rseq = __atomic_load_n(&d->req_seq, __ATOMIC_ACQUIRE);
        int new_cmd = (rseq != d->req_seen);
        if (new_cmd) {
            d->req_seen = rseq;
            __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
            volatile struct natv_bus *nb = natv_discover_bus((natv_u64)H.base);
            if (nb) (void)natv_clear_pill(nb, NATV_SRC_BT_EARBUD);
            be_natv_publish_card(d, mode, 1);
        }
        d->active_mode = mode;
        be_natv_poll_keys(d);

        /* Row 5: Loopback Self-Test runs cleanly offline without needing BSA! */
        if (mode == BTEMIC_MODE_SELFTEST) {
            if (stream_codec != 0 || io.bsa_hooked) {
                be_teardown_sco_stream(&io, sc, d);
                stream_codec = 0;
            }
            if (!io.mbox) {
#ifndef HOST_TEST
                d->avcam_linked = be_avcam_acquire(&io) ? 1u : 0u;
#else
                d->avcam_linked = be_host_acquire_avcam(&io) ? 1u : 0u;
#endif
            }
            (void)be_run_loopback_selftest(&io, sc, d);
            __atomic_store_n(&d->req_mode, BTEMIC_MODE_OFF, __ATOMIC_RELEASE);
            __atomic_store_n(&d->ui_mode,  BTEMIC_MODE_OFF, __ATOMIC_RELEASE);
            break;
        }

        if (!bsa_ok || !be_mgt_bringup(&api, d)) {
            be_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "BT MIC \xc2\xb7 BSA UNAVAIL");
            break;
        }

        /* Row 1: Safe Phase-0 BCM4339 Silicon Probe (STRICTLY 0 bsa_server patches!) */
        if (mode == BTEMIC_MODE_PROBE) {
            if (stream_codec != 0 || io.bsa_hooked) {
                be_teardown_sco_stream(&io, sc, d);
                stream_codec = 0;
            }
            (void)be_run_silicon_probe(&api, d, (struct btemic_probe_result *)0);
            __atomic_store_n(&d->req_mode, BTEMIC_MODE_OFF, __ATOMIC_RELEASE);
            __atomic_store_n(&d->ui_mode,  BTEMIC_MODE_OFF, __ATOMIC_RELEASE);
            break;
        }

        /* Row 2: Pair / Connect Earbuds (installs Hook 3 0x004908F4 BEFORE BSA_AgRegister for HFP 1.6 SDP!) */
        if (mode == BTEMIC_MODE_PAIR) {
            if (stream_codec != 0) {
                be_teardown_sco_stream(&io, sc, d);
                stream_codec = 0;
            }
            if (new_cmd || !d->slc_open) {
                if (new_cmd) {
                    d->cached_valid = 0u;
                    d->slc_open     = 0u;
                }
                if (!be_ensure_bsa_hook(&io, sc, d)) break;
                if (!be_scan_and_connect_earbuds(&api, d, 1)) break;
            }
            be_sleep_ms(50u);
            continue;
        }

        /* Row 3 (16 kHz mSBC) or Row 4 (8 kHz CVSD) Live Streaming */
        int want_msbc  = (mode == BTEMIC_MODE_LIVE_MSBC) ? 1 : 0;
        int want_codec = want_msbc ? 2 : 1;
        if (stream_codec != want_codec) {
            if (stream_codec != 0) {
                be_teardown_sco_stream(&io, sc, d);
                stream_codec = 0;
            }
            if (!be_start_esco_stream(&api, &io, sc, d, want_msbc)) {
                be_teardown_sco_stream(&io, sc, d);
                break;
            }
            stream_codec = want_codec;
        }

        /* Drain lock-free SPSC ring from /tmp_bt/sco_rx.shm -> decode -> upsample -> BTAB 0x46BF00 */
        u32 drained = 0u;
        if (io.shm) {
            u32 wp = __atomic_load_n(&io.shm->rx_wp, __ATOMIC_ACQUIRE);
            u32 rp = io.shm->rx_rp;
            while (rp != wp && drained < 16u) {
                const struct btemic_sco_slot *sl = &io.shm->ring[rp & BTEMIC_SHM_RING_MASK];
                u32 psf = ((u32)sl->handle_flags >> 12) & 3u;
                u32 n_out = 0u;
                if (want_msbc) {
                    if (btemic_msbc_decode_esco_pkt(&sc->msbc_dec, sl->payload, sl->data_len, psf, sc->mono_tmp)) {
                        n_out = btemic_upsample_to_48k_stereo(&sc->upsamp, sc->mono_tmp,
                                                              BTEMIC_MSBC_PCM_SAMPLES, sc->stereo_pkt);
                    }
                } else {
                    btemic_cvsd_decode_60(&sc->cvsd_dec, sl->payload, psf, sc->mono_tmp);
                    n_out = btemic_upsample_to_48k_stereo(&sc->upsamp, sc->mono_tmp,
                                                          BTEMIC_CVSD_PCM_SAMPLES, sc->stereo_pkt);
                }
                if (n_out > 0u) {
                    d->peak_dbfs_abs  = btemic_pcm_peak_dbfs_abs(sc->stereo_pkt, n_out);
                    d->natv_has_audio = 1u;
                    be_push_48k_to_btab(&io, sc, d, sc->stereo_pkt, n_out);
                }
                d->sco_pkts_rx++;
                rp++;
                drained++;
            }
            if (drained > 0u) {
                __atomic_store_n(&io.shm->rx_rp, rp, __ATOMIC_RELEASE);
                be_natv_poll_keys(d);
                be_natv_publish_card(d, mode, 0);
                be_sync_hud(d);
            }
        }
        be_natv_poll_keys(d);
        be_sleep_ms(drained > 0u ? 4u : 8u);
    }

exit_worker:
    be_teardown_sco_stream(&io, sc, d);
    if (bsa_ok) be_teardown_bsa(&api, d);
#ifndef HOST_TEST
    be_avcam_release(&io);
    if (sc) be_munmap(sc, BE_SCRATCH_MMAP_BYTES);
#else
    be_host_release_avcam(&io);
#endif
    d->mmap_live     = 0u;
    d->avcam_linked  = 0u;
    d->active_mode   = BTEMIC_MODE_OFF;
    d->active_codec  = 0u;
    if (d->link_state != BTEMIC_STATE_ERROR) d->link_state = BTEMIC_STATE_OFF;
    d->peak_dbfs_abs  = 96u;
    d->natv_has_audio = 0u;
    be_natv_clear_all(d);
    be_sync_hud(d);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, BE_WORKER_STOPPED, __ATOMIC_RELEASE);
#ifndef HOST_TEST
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u &&
        __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE) != BTEMIC_MODE_OFF) {
        be_ensure_worker(d);
    }
#endif
    return (void *)0;
}

#ifndef HOST_TEST
static void be_ensure_worker(volatile struct btemic_data *d) {
    u32 exp = BE_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, BE_WORKER_STARTING,
                                     0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
    dlsym_t sym = be_get_dlsym();
    if (!sym) {
        d->err = BTEMIC_ERR_NO_DLSYM;
        __atomic_store_n(&d->worker_state, BE_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    pt_create_t       p_create = (pt_create_t)sym((void *)0, "pthread_create");
    pt_attr_init_t    p_ainit  = (pt_attr_init_t)sym((void *)0, "pthread_attr_init");
    pt_attr_setint_t  p_detach = (pt_attr_setint_t)sym((void *)0, "pthread_attr_setdetachstate");
    pt_attr_setint_t  p_policy = (pt_attr_setint_t)sym((void *)0, "pthread_attr_setschedpolicy");
    pt_attr_destroy_t p_adest  = (pt_attr_destroy_t)sym((void *)0, "pthread_attr_destroy");
    if (!p_create) {
        d->err = BTEMIC_ERR_PTHREAD;
        __atomic_store_n(&d->worker_state, BE_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    u64 attr[16];
    be_zero(attr, (u32)sizeof(attr));
    const void *ap = (const void *)0;
    if (p_ainit && p_detach && p_ainit(attr) == 0) {
        (void)p_detach(attr, 1);
        if (p_policy) (void)p_policy(attr, 0); /* SCHED_OTHER */
        ap = attr;
    }
    u64 tid = 0ULL;
    void *(*fn)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    int rc = p_create(&tid, ap, fn, (void *)0);
    if (ap && p_adest) (void)p_adest(attr);
    if (rc != 0) {
        d->err = BTEMIC_ERR_PTHREAD;
        __atomic_store_n(&d->worker_state, BE_WORKER_STOPPED, __ATOMIC_RELEASE);
    } else {
        d->worker_spawns++;
    }
}
#endif

/* =========================================================================
 * Sony Ver. 2.01 Menu Callbacks (.text.1avail .. .text.5cond + .text.7putback)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#endif
u32 btemic_avail(void) {
    volatile struct btemic_data *d = D();
#ifndef HOST_TEST
    be_ensure_labels(d);
#else
    (void)d;
#endif
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% LOCK-FREE get(): 0 svc, 0 bl, 0 blr! Loads runtime H.data and returns 0..5. */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), used, noinline))
#endif
u32 btemic_get(void) {
    volatile struct btemic_data *d = D();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= BTEMIC_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m < BTEMIC_NROWS) ? m : 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), used, noinline))
#endif
u32 btemic_set(u32 raw_val) {
    volatile struct btemic_data *d = D();
    if (!d) return 1u;
    if (raw_val < BTEMIC_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), used, noinline))
#endif
u32 btemic_commit(u32 alias) {
    volatile struct btemic_data *d = D();
    if (!d) return 0u;
#ifndef HOST_TEST
    be_ensure_labels(d);
#endif
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 row = be_alias_to_row((int)alias);
    if (row >= BTEMIC_NROWS && st >= 1u && st <= BTEMIC_NROWS) row = st - 1u;
    if (row >= BTEMIC_NROWS) return 0u;

    d->commits++;
    d->last = BTEMIC_ALIASES[row];
    d->err  = BTEMIC_ERR_NONE;
    __atomic_store_n(&d->ui_mode,  row, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, row, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);

    if (row == BTEMIC_MODE_OFF) {
        __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
        be_natv_clear_all(d);
        be_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_SLATE, "BT EARBUD MIC \xc2\xb7 OFF");
    } else {
        __atomic_store_n(&d->shutdown, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
        d->natv_has_audio = 0u;
        d->peak_dbfs_abs  = 96u;
        volatile struct natv_bus *nb = natv_discover_bus((natv_u64)H.base);
        if (nb) {
            (void)natv_clear_pill(nb, NATV_SRC_BT_EARBUD);
            be_natv_publish_card(d, row, 1);
            if (__atomic_load_n(&nb->magic, __ATOMIC_ACQUIRE) == NATV_MAGIC) {
                __atomic_store_n(&d->natv_action_seq,
                                 (u32)__atomic_load_n(&nb->action_seq, __ATOMIC_ACQUIRE),
                                 __ATOMIC_RELEASE);
            }
        }
#ifndef HOST_TEST
        be_ensure_worker(d);
#endif
    }
    be_sync_hud(d);
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), used, noinline))
#endif
u32 btemic_cond(void) {
    volatile struct btemic_data *d = D();
#ifndef HOST_TEST
    be_ensure_labels(d);
#else
    (void)d;
#endif
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Clean Level 38 Put-Back hook (invoked by reclaim_pb_loader.c @ H+0x34 BEFORE unhooking!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.7putback"), used, noinline))
#endif
void btemic_putback(void) {
    volatile struct btemic_data *d = D();
    if (!d) return;
    __atomic_store_n(&d->req_mode, BTEMIC_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->ui_mode,  BTEMIC_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    for (u32 i = 0u; i < 35u; ++i) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == BE_WORKER_STOPPED) break;
        be_sleep_ms(20u);
    }
    d->link_state = BTEMIC_STATE_OFF;
    be_natv_clear_all(d);
    be_sync_hud(d);
}
