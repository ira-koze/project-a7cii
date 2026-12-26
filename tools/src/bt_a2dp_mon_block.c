/*
 * bt_a2dp_mon_block.c — Wave 35 Feature A: Wireless Bluetooth A2DP Headphone Monitoring
 *                       Level 37 Freestanding PIC Block (`bt_a2dp_mon_c2_v1`)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05A19850 (didx=0x00FC, grp=233, sid=0x05BA, en9=0->1, nrows=8->6,
 *                  0 collisions across KIT + TEST + Wave 35/36/37, 0 live-leaf leaks!)
 *   - Native Rows: 6 exclusive rows 0x059C01C0..0x059C060F (aliases 810..815, icons cleared):
 *                    Row 0 (810): "Off"
 *                    Row 1 (811): "Scan & Pair Earbuds"
 *                    Row 2 (812): "Monitor Live (48kHz)"
 *                    Row 3 (813): "Monitor + Low-Lat"
 *                    Row 4 (814): "Reconnect Last BT"
 *                    Row 5 (815): "Test 1kHz Tone -> BT"
 *   - AP RX Cave : 0 B appFw.so RX cave, 0 B CP footprint (100% Wake-Heal compatible!)
 *   - Audio Path : Ver. 2.01 libbsa.so BSA_Av* + UIPC_Send(UIPC_CH_ID_AV_0 = 5) ->
 *                  bsa_server SBC_Encoder @ 0x42681c (48 kHz 16-bit stereo PCM).
 *                  Taps live 48 kHz stereo PCM read-only from BTAB v1 (0x40146BF00 -> lpcm_phys)
 *                  when avcam_bt_audio_c2_v1 is active, or streams clean pure-integer 1 kHz tone
 *                  on Row 5.
 *   - HUD Peer   : Lock-free `struct bta2dp_hud_telemetry` ('A2DP' v1) @ H.data + 0x0200
 *   - Toast Bus  : Lock-free `UXMB` v1 (source_id = UX_SRC_BTA2DP = 35u)
 *   - Safety     : 100% volatile RAM-only, 0 NAND, 0 NVRAM, 0 paid licenses, 0 ABS64/RELATIVE,
 *                  0 Section 1B internal ASCII ptrs, 0 ADRP, 0 ARMv8.1 LSE, 0 FP-arith,
 *                  lock-free bta2dp_get(), clean SCHED_OTHER worker & L38 Put-Back teardown!
 */
#include "bt_a2dp_mon_core.h"
#include "bt_audio_bridge_abi.h"

typedef a2_u8  u8;
typedef a2_u16 u16;
typedef a2_i16 i16;
typedef a2_u32 u32;
typedef a2_i32 i32;
typedef a2_u64 u64;
#ifndef HOST_TEST
typedef long      i64;
#else
typedef long long i64;
#endif

typedef void *(*dlopen_t)(const char *filename, int flags);
typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);

/* Ver. 2.01 libbsa.so function signatures */
typedef int  (*bsa_mgt_open_init_t)(bta2dp_bsa_mgt_open_t *);
typedef int  (*bsa_mgt_open_t)(bta2dp_bsa_mgt_open_t *);
typedef int  (*bsa_mgt_close_init_t)(bta2dp_bsa_mgt_close_t *);
typedef int  (*bsa_mgt_close_t)(bta2dp_bsa_mgt_close_t *);
typedef int  (*bsa_av_enable_init_t)(bta2dp_bsa_av_enable_t *);
typedef int  (*bsa_av_enable_t)(bta2dp_bsa_av_enable_t *);
typedef int  (*bsa_av_disable_init_t)(bta2dp_bsa_av_disable_t *);
typedef int  (*bsa_av_disable_t)(bta2dp_bsa_av_disable_t *);
typedef int  (*bsa_av_reg_init_t)(bta2dp_bsa_av_register_t *);
typedef int  (*bsa_av_reg_t)(bta2dp_bsa_av_register_t *);
typedef int  (*bsa_av_dereg_init_t)(bta2dp_bsa_av_deregister_t *);
typedef int  (*bsa_av_dereg_t)(bta2dp_bsa_av_deregister_t *);
typedef int  (*bsa_av_open_init_t)(bta2dp_bsa_av_open_t *);
typedef int  (*bsa_av_open_t)(bta2dp_bsa_av_open_t *);
typedef int  (*bsa_av_close_init_t)(bta2dp_bsa_av_close_t *);
typedef int  (*bsa_av_close_t)(bta2dp_bsa_av_close_t *);
typedef int  (*bsa_av_start_init_t)(bta2dp_bsa_av_start_t *);
typedef int  (*bsa_av_start_t)(bta2dp_bsa_av_start_t *);
typedef int  (*bsa_av_stop_init_t)(bta2dp_bsa_av_stop_t *);
typedef int  (*bsa_av_stop_t)(bta2dp_bsa_av_stop_t *);
typedef int  (*bsa_disc_start_init_t)(bta2dp_bsa_disc_start_t *);
typedef int  (*bsa_disc_start_t)(bta2dp_bsa_disc_start_t *);
typedef int  (*bsa_disc_abort_init_t)(bta2dp_bsa_disc_abort_t *);
typedef int  (*bsa_disc_abort_t)(bta2dp_bsa_disc_abort_t *);
typedef int  (*bsa_sec_bond_init_t)(bta2dp_bsa_sec_bond_t *);
typedef int  (*bsa_sec_bond_t)(bta2dp_bsa_sec_bond_t *);
typedef u8   (*bsa_uipc_open_t)(u8 ch_id, bta2dp_uipc_cback_t p_cback);
typedef u8   (*bsa_uipc_send_t)(u8 ch_id, u16 msg_evt, const u8 *p_buf, u32 msglen);
typedef void (*bsa_uipc_close_t)(u8 ch_id);

struct bta2dp_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "bt_a2dp_mon_pool.h"
#else
#ifndef BTA2DP_NLABELS
#define BTA2DP_NLABELS 7u
#define BTA2DP_LEAF_SID 0x06F4u
static const u32 BTA2DP_ALIASES[BTA2DP_NROWS] = { 1456u, 1457u, 1458u, 1459u, 1460u, 1461u };
#endif
#endif

#include "ux_toast_bus.h"
#include "natv_card_bus.h"

#define UX_SRC_BTA2DP         35u

#define A2_WORKER_STOPPED     0u
#define A2_WORKER_STARTING    1u
#define A2_WORKER_RUNNING     2u

#define A2_RAM_LO             0x400000000ULL
#define A2_RAM_HI             0x500000000ULL

#define A2_AT_FDCWD           (-100L)
#define A2_NR_OPENAT          56L
#define A2_NR_CLOSE           57L
#define A2_NR_READ            63L
#define A2_NR_PWRITE64        68L
#define A2_NR_NANOSLEEP       101L
#define A2_NR_MUNMAP          215L
#define A2_NR_MMAP            222L

/* Standardized 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct bta2dp_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: bta2dp_worker_main */
    u32 e_putback;      /* +0x34: bta2dp_putback (invoked by reclaim_pb_loader L38!) */
    u32 hud_magic;      /* +0x38: 'A2DP' */
    u32 hud_data_off;   /* +0x3c: BTA2DP_HUD_DATA_OFF (0x0200u) */
};

_Static_assert(sizeof(struct bta2dp_hdr) == 0x40u, "bta2dp_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct bta2dp_hdr, e_avail)      == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct bta2dp_hdr, e_worker)     == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct bta2dp_hdr, e_putback)    == 0x34u, "hdr.e_putback");
_Static_assert(__builtin_offsetof(struct bta2dp_hdr, hud_magic)    == 0x38u, "hdr.hud_magic");
_Static_assert(__builtin_offsetof(struct bta2dp_hdr, hud_data_off) == 0x3cu, "hdr.hud_data_off");

/* 4 KB anonymous RW volatile control region (H.data) */
struct bta2dp_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by Off / L38 Put-Back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 req_mode;           /* +0x24 (dw[9]): requested row 0..5 */
    u32 active_mode;        /* +0x28 (dw[10]): active worker row 0..5 */
    u32 link_state;         /* +0x2c (dw[11]): BTA2DP_STATE_* */
    u32 bsa_ready;          /* +0x30 (dw[12]): 1 when MGT + AvEnable + AvRegister active */
    u32 av_open;            /* +0x34 (dw[13]): 1 when A2DP sink stream open */
    u32 av_started;         /* +0x38 (dw[14]): 1 when A2DP streaming started */
    u32 uipc_open;          /* +0x3c (dw[15]): 1 when UIPC_CH_ID_AV_0 (5) open */
    u32 slots_sent;         /* +0x40 (dw[16]): 0x1800-B stereo 48kHz PCM slots pushed */
    u32 tone_runs;          /* +0x44 (dw[17]): completed 1 kHz monitor tone runs */
    u32 btab_tapped;        /* +0x48 (dw[18]): 1 when live BTAB v1 LPCM ring tapped */
    u32 peak_dbfs_abs;      /* +0x4c (dw[19]): 0..96 (-dBFS) */

    /* 0x50..0x77: Control & worker stats */
    u32 ui_mode;            /* +0x50: 0..5 for lock-free bta2dp_get() */
    u32 req_seq;            /* +0x54: bumped on every commit (re-triggers Row 1/4/5!) */
    u32 req_seen;           /* +0x58 */
    u32 worker_spawns;      /* +0x5c */
    u32 worker_exits;       /* +0x60 */
    u32 mmap_live;          /* +0x64: 0 when Off / L38! */
    u32 mgt_owned;          /* +0x68: 1 iff we opened MGT (not 0x73 ALREADY_CONNECTED) */
    u32 av_handle;          /* +0x6c: handle returned by BSA_AvRegister */
    u32 av_uipc_ch;         /* +0x70: UIPC channel returned by BSA_AvRegister (5) */
    u32 toasts_posted;      /* +0x74 */

    /* 0x78..0xf7: Atomic callback handoff & cached earbud state */
    volatile u32 av_open_seq;     /* +0x78 */
    volatile u32 av_open_seen;    /* +0x7c */
    volatile u32 av_close_seq;    /* +0x80 */
    volatile u32 av_close_seen;   /* +0x84 */
    volatile u32 av_start_seq;    /* +0x88 */
    volatile u32 av_start_seen;   /* +0x8c */
    volatile u32 av_stop_seq;     /* +0x90 */
    volatile u32 av_stop_seen;    /* +0x94 */
    volatile u32 disc_cmpl_seq;   /* +0x98 */
    volatile u32 disc_cmpl_seen;  /* +0x9c */
    volatile u32 disc_found_cnt;  /* +0xa0 */
    volatile u32 mgt_disc_seq;    /* +0xa4 */
    volatile u16 cb_open_status;  /* +0xa8 */
    volatile u16 cb_start_status; /* +0xaa */
    volatile u8  cb_open_handle;  /* +0xac */
    volatile u8  cb_start_uipc_ch;/* +0xad */
    volatile u8  cand_valid;      /* +0xae */
    volatile u8  cached_valid;    /* +0xaf */
    volatile i32 cand_rssi;       /* +0xb0 */
    volatile u8  cand_bd[6];      /* +0xb4 */
    u8           cached_bd[6];    /* +0xba */
    char         cand_name[24];   /* +0xc0 */
    char         cached_name[24]; /* +0xd8 */
    u64          libobj_base;     /* +0xf0..+0xf7 */

    /* Explicit pad to +0x0200 for lock-free HUD peer telemetry */
    u8 pad_to_hud[BTA2DP_HUD_DATA_OFF - 0xF8u];

    /* +0x0200..+0x023F: Lock-free HUD peer telemetry ('A2DP' v1, 64 B) */
    struct bta2dp_hud_telemetry hud;

    /* +0x0240+: libObj mktext label record backing store */
    u64 rec_labels[2u * BTA2DP_NLABELS];

    /* Wave 41 NATV interactive bottom audio strip & corner pill state */
    u32 natv_minimized;
    u32 natv_action_seq;
    u32 peak_l_dbfs_abs;
    u32 peak_r_dbfs_abs;
    u32 natv_has_audio;
};

_Static_assert(__builtin_offsetof(struct bta2dp_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct bta2dp_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct bta2dp_data, req_mode)     == 0x24u, "dw[9] req_mode");
_Static_assert(__builtin_offsetof(struct bta2dp_data, hud)          == BTA2DP_HUD_DATA_OFF, "hud @ +0x0200");
_Static_assert(sizeof(struct bta2dp_data) <= 4096u, "bta2dp_data must fit in 4 KB control page");

/* Lazy anonymous mmap scratch (~8 KB, allocated ONLY while worker active, unmapped on Off/L38!) */
struct bta2dp_scratch {
    i16 pcm_slot[BTA2DP_SLOT_FRAMES * 2u]; /* 6,144 B = 0x1800 B stereo 48 kHz s16 */
    u32 tone_phase;
    u32 last_avcam_ticks;
};
#define A2_SCRATCH_MMAP_BYTES (((sizeof(struct bta2dp_scratch)) + 4095ULL) & ~4095ULL)

/* Runtime BSA function table (lives on worker stack — 0 mutable static globals!) */
struct bta2dp_bsa_api {
    bsa_mgt_open_init_t   mgt_open_init;
    bsa_mgt_open_t        mgt_open;
    bsa_mgt_close_init_t  mgt_close_init;
    bsa_mgt_close_t       mgt_close;
    bsa_av_enable_init_t  av_enable_init;
    bsa_av_enable_t       av_enable;
    bsa_av_disable_init_t av_disable_init;
    bsa_av_disable_t      av_disable;
    bsa_av_reg_init_t     av_reg_init;
    bsa_av_reg_t          av_reg;
    bsa_av_dereg_init_t   av_dereg_init;
    bsa_av_dereg_t        av_dereg;
    bsa_av_open_init_t    av_open_init;
    bsa_av_open_t         av_open;
    bsa_av_close_init_t   av_close_init;
    bsa_av_close_t        av_close;
    bsa_av_start_init_t   av_start_init;
    bsa_av_start_t        av_start;
    bsa_av_stop_init_t    av_stop_init;
    bsa_av_stop_t         av_stop;
    bsa_disc_start_init_t disc_start_init;
    bsa_disc_start_t      disc_start;
    bsa_disc_abort_init_t disc_abort_init;
    bsa_disc_abort_t      disc_abort;
    bsa_sec_bond_init_t   sec_bond_init;
    bsa_sec_bond_t        sec_bond;
    bsa_uipc_open_t       uipc_open;
    bsa_uipc_send_t       uipc_send;
    bsa_uipc_close_t      uipc_close;
};

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used, visibility("hidden")))
#endif
const volatile struct bta2dp_hdr H = {
    BTA2DP_MAGIC, BTA2DP_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, BTA2DP_NROWS, 0u, 0u,
    BTA2DP_MAGIC, BTA2DP_HUD_DATA_OFF
};

static inline volatile struct bta2dp_data *D(void) {
    return (volatile struct bta2dp_data *)(u64)H.data;
}

static inline i64 a2_sc6(i64 nr, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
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

static inline void a2_sleep_ms(u32 ms) {
    struct { i64 tv_sec; i64 tv_nsec; } ts;
    ts.tv_sec  = (i64)(ms / 1000u);
    ts.tv_nsec = (i64)((ms % 1000u) * 1000000u);
    (void)a2_sc6(A2_NR_NANOSLEEP, (i64)(u64)&ts, 0, 0, 0, 0, 0);
}

static inline void *a2_mmap_anon(u64 len) {
    i64 r = a2_sc6(A2_NR_MMAP, 0, (i64)len, 3, 0x22, -1, 0);
    if (r < 0 && r > -4096) return (void *)0;
    return (void *)(u64)r;
}

static inline void a2_munmap(void *p, u64 len) {
    if (p) (void)a2_sc6(A2_NR_MUNMAP, (i64)(u64)p, (i64)len, 0, 0, 0, 0);
}

static inline int a2_open_ro(const char *path) {
    return (int)a2_sc6(A2_NR_OPENAT, A2_AT_FDCWD, (i64)(u64)path, 0, 0, 0, 0);
}

static inline void a2_close_fd(int fd) {
    if (fd >= 0) (void)a2_sc6(A2_NR_CLOSE, fd, 0, 0, 0, 0, 0);
}

static inline void *a2_mmap_phys_ro(int devmem_fd, u64 phys_page, u64 len) {
    i64 r = a2_sc6(A2_NR_MMAP, 0, (i64)len, 1, 1, devmem_fd, (i64)phys_page);
    if (r < 0 && r > -4096) return (void *)0;
    return (void *)(u64)r;
}

static void a2_post_toast(volatile struct bta2dp_data *d, u32 prio, u32 accent, const char *msg) {
    if (d) d->toasts_posted++;
    (void)ux_post_toast(H.base, UX_SRC_BTA2DP, prio, accent, 1800u, UX_TF_REPLACE_SRC, msg);
}
#else
/* Host / QEMU unit-test hooks injected by test_bt_a2dp_mon_v1.c */
static struct bta2dp_data *g_host_d;
static struct bta2dp_hdr   H;
static inline volatile struct bta2dp_data *D(void) { return g_host_d; }
static void a2_sleep_ms(u32 ms);
static void a2_post_toast(volatile struct bta2dp_data *d, u32 prio, u32 accent, const char *msg);
static int  a2_host_resolve_bsa(struct bta2dp_bsa_api *api);
static int  a2_host_tap_btab_pcm(i16 *out_lr, u32 *io_last_ticks);
#endif

static void a2_zero(void *p, u32 n) {
    u8 *b = (u8 *)p;
    for (u32 i = 0u; i < n; ++i) b[i] = 0u;
}

static inline void a2_copy(void *dst, const void *src, u32 n) {
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (u32 i = 0u; i < n; ++i) d[i] = s[i];
}

static void a2_copy_str(char *dst, u32 cap, const char *src) {
    if (!dst || cap == 0u) return;
    u32 i = 0u;
    if (src) {
        while (i + 1u < cap && src[i] != '\0') {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static u32 a2_app_str(char *dst, u32 pos, u32 cap, const char *s) {
    if (!dst || !s || cap == 0u) return pos;
    while (*s != '\0' && pos + 1u < cap) dst[pos++] = *s++;
    dst[(pos < cap) ? pos : (cap - 1u)] = '\0';
    return pos;
}

static u32 a2_app_u32(char *dst, u32 pos, u32 cap, u32 v) {
    char tmp[12];
    u32 n = 0u;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v != 0u && n < 11u);
    while (n > 0u && pos + 1u < cap) dst[pos++] = tmp[--n];
    if (cap > 0u) dst[(pos < cap) ? pos : (cap - 1u)] = '\0';
    return pos;
}

static u32 a2_app_ascii_v(char *dst, u32 pos, u32 cap, const volatile char *s, u32 max_in) {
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
static void a2_natv_clear_all(volatile struct bta2dp_data *d) {
    if (d) __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (!bus) return;
    (void)natv_clear_card(bus, NATV_SRC_BT_A2DP);
    (void)natv_clear_pill(bus, NATV_SRC_BT_A2DP);
}

__attribute__((noinline))
static void a2_natv_publish_pill(void) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (!bus) return;
    (void)natv_publish_pill(bus, NATV_SRC_BT_A2DP, NATV_ACCENT_CYAN,
                            NATV_PF_SHOW_REC, 0u, 0u, "BT A2DP");
}

__attribute__((noinline))
static void a2_natv_publish_card(volatile struct bta2dp_data *d, u32 mode, int force) {
    if (!d || mode == BTA2DP_MODE_OFF || mode >= BTA2DP_NROWS) return;
    if (__atomic_load_n(&d->natv_minimized, __ATOMIC_ACQUIRE) != 0u) return;
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (!bus) return;
    if (!force && bus->card.seq != 0u && bus->card.src_id != NATV_SRC_BT_A2DP) return;

    u32 has_aud = d->natv_has_audio ? 1u : 0u;
    u32 dbl     = has_aud ? d->peak_l_dbfs_abs : 96u;
    u32 dbr     = has_aud ? d->peak_r_dbfs_abs : 96u;
    if (dbl > 96u) dbl = 96u;
    if (dbr > 96u) dbr = 96u;

    struct natv_card c;
    natv_zero_card(&c);
    c.src_id    = NATV_SRC_BT_A2DP;
    c.kind      = NATV_KIND_STRIP_BOTTOM;
    c.accent    = NATV_ACCENT_CYAN;
    c.flags     = NATV_F_DUAL_METERS | NATV_F_DISMISS_MENU;
    c.ttl_ms    = 0u;
    c.meter_l   = has_aud ? bta2dp_dbfs_to_meter(dbl) : 0u;
    c.meter_r   = has_aud ? bta2dp_dbfs_to_meter(dbr) : 0u;
    c.meter_aux = BTA2DP_METER_HEADROOM_6DB;

    natv_copy_str(c.title, NATV_TITLE_CAP, "BT A2DP MONITOR");

    u32 p1 = 0u;
    p1 = a2_app_str(c.line1, p1, NATV_LINE_CAP, "BT A2DP SBC 48KHZ");
    if (mode == BTA2DP_MODE_MONITOR_LOLAT) {
        (void)a2_app_str(c.line1, p1, NATV_LINE_CAP, " * 20MS");
    } else if (mode == BTA2DP_MODE_TEST_TONE) {
        (void)a2_app_str(c.line1, p1, NATV_LINE_CAP, " * 1KHZ");
    } else if (mode == BTA2DP_MODE_SCAN_PAIR) {
        (void)a2_app_str(c.line1, p1, NATV_LINE_CAP, " * SCAN");
    } else if (mode == BTA2DP_MODE_RECONNECT) {
        (void)a2_app_str(c.line1, p1, NATV_LINE_CAP, " * CONN");
    } else {
        (void)a2_app_str(c.line1, p1, NATV_LINE_CAP, " * LIVE");
    }

    u32 p2 = 0u;
    if (has_aud) {
        p2 = a2_app_str(c.line2, p2, NATV_LINE_CAP, "L -");
        p2 = a2_app_u32(c.line2, p2, NATV_LINE_CAP, dbl);
        p2 = a2_app_str(c.line2, p2, NATV_LINE_CAP, "DB  R -");
        p2 = a2_app_u32(c.line2, p2, NATV_LINE_CAP, dbr);
        p2 = a2_app_str(c.line2, p2, NATV_LINE_CAP, "DB");
    } else if (d->link_state == BTA2DP_STATE_SCANNING) {
        p2 = a2_app_str(c.line2, p2, NATV_LINE_CAP, "SCANNING EARBUDS");
    } else if (d->link_state == BTA2DP_STATE_OPENING || d->link_state == BTA2DP_STATE_BONDING) {
        p2 = a2_app_str(c.line2, p2, NATV_LINE_CAP, "CONNECTING A2DP");
    } else {
        p2 = a2_app_str(c.line2, p2, NATV_LINE_CAP, "A2DP STANDBY");
    }
    if (d->cached_valid && d->cached_name[0] != '\0') {
        p2 = a2_app_str(c.line2, p2, NATV_LINE_CAP, " * ");
        (void)a2_app_ascii_v(c.line2, p2, NATV_LINE_CAP, d->cached_name, 24u);
    }

    if (d->btab_tapped) {
        natv_copy_str(c.line3, NATV_LINE_CAP, "BTAB AUDIO TAP LIVE");
    }
    natv_copy_str(c.hints, NATV_HINTS_CAP, "[MENU] MINIMIZE");
    (void)natv_publish_card(bus, &c);
}

__attribute__((noinline))
static void a2_natv_poll_keys(volatile struct bta2dp_data *d) {
    if (!d) return;
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (!bus) return;
    natv_u32 seq = (natv_u32)__atomic_load_n(&d->natv_action_seq, __ATOMIC_ACQUIRE);
    for (u32 i = 0u; i < 4u; i++) {
        natv_u32 key = natv_poll_action(bus, NATV_SRC_BT_A2DP, &seq);
        if (key == NATV_KEY_NONE) break;
        if (key == NATV_KEY_MENU) {
            __atomic_store_n(&d->natv_minimized, 1u, __ATOMIC_RELEASE);
            (void)natv_clear_card(bus, NATV_SRC_BT_A2DP);
            a2_natv_publish_pill();
        }
    }
    __atomic_store_n(&d->natv_action_seq, (u32)seq, __ATOMIC_RELEASE);
}

static u32 a2_alias_to_row(int alias) {
    for (u32 i = 0u; i < BTA2DP_NROWS; ++i) {
        if ((int)BTA2DP_ALIASES[i] == alias) return i;
    }
    return 0xFFFFFFFFu;
}

static void a2_sync_hud(volatile struct bta2dp_data *d) {
    if (!d) return;
    volatile struct bta2dp_hud_telemetry *h = &d->hud;
    h->version        = BTA2DP_VERSION;
    h->state          = d->link_state;
    h->mode           = d->active_mode;
    h->low_latency_ms = (d->active_mode == BTA2DP_MODE_MONITOR_LOLAT) ? BTA2DP_LOWLAT_MS : 0u;
    h->slots_sent     = d->slots_sent;
    h->peak_dbfs_abs  = d->peak_dbfs_abs;
    h->btab_tapped    = d->btab_tapped;
    h->has_bd_addr    = d->cached_valid;
    for (u32 i = 0u; i < 6u; ++i) h->bd_addr[i] = d->cached_bd[i];
    for (u32 i = 0u; i < 24u; ++i) h->dev_name[i] = d->cached_name[i];
    __atomic_store_n(&h->magic, BTA2DP_MAGIC, __ATOMIC_RELEASE);
}

/* =========================================================================
 * BSA Callbacks (run on libbsa.so IPC threads — 100% lock-free atomic handoff!)
 * ========================================================================= */
static void bta2dp_mgt_cb(u32 evt, void *p_data) {
    (void)p_data;
    volatile struct bta2dp_data *d = D();
    if (!d) return;
    if (evt == BTA2DP_MGT_DISCONNECT_EVT) {
        __atomic_add_fetch(&d->mgt_disc_seq, 1u, __ATOMIC_RELEASE);
    }
}

static void bta2dp_av_cb(u32 evt, void *p_data) {
    volatile struct bta2dp_data *d = D();
    if (!d) return;
    if (evt == BTA2DP_AV_OPEN_EVT && p_data) {
        const bta2dp_bsa_av_open_msg_t *m = (const bta2dp_bsa_av_open_msg_t *)p_data;
        d->cb_open_status = m->status;
        d->cb_open_handle = m->handle;
        __atomic_add_fetch(&d->av_open_seq, 1u, __ATOMIC_RELEASE);
    } else if (evt == BTA2DP_AV_CLOSE_EVT) {
        __atomic_add_fetch(&d->av_close_seq, 1u, __ATOMIC_RELEASE);
    } else if (evt == BTA2DP_AV_START_EVT && p_data) {
        const bta2dp_bsa_av_start_msg_t *m = (const bta2dp_bsa_av_start_msg_t *)p_data;
        d->cb_start_status  = m->status;
        d->cb_start_uipc_ch = m->uipc_channel;
        __atomic_add_fetch(&d->av_start_seq, 1u, __ATOMIC_RELEASE);
    } else if (evt == BTA2DP_AV_STOP_EVT) {
        __atomic_add_fetch(&d->av_stop_seq, 1u, __ATOMIC_RELEASE);
    }
}

static void bta2dp_disc_cb(u32 evt, void *p_data) {
    volatile struct bta2dp_data *d = D();
    if (!d) return;
    if (evt == BTA2DP_DISC_NEW_EVT && p_data) {
        const bta2dp_bsa_disc_new_msg_t *m = (const bta2dp_bsa_disc_new_msg_t *)p_data;
        if (!bta2dp_bd_nonzero(m->bd_addr)) return;
        if (!bta2dp_cod_is_audio_sink(m->class_of_device, m->services)) return;
        __atomic_add_fetch(&d->disc_found_cnt, 1u, __ATOMIC_RELAXED);
        if (!d->cand_valid || m->rssi > d->cand_rssi) {
            for (u32 i = 0u; i < 6u; ++i) d->cand_bd[i] = m->bd_addr[i];
            for (u32 i = 0u; i < 23u; ++i) {
                char ch = m->name[i];
                d->cand_name[i] = ch;
                if (ch == '\0') break;
            }
            d->cand_name[23] = '\0';
            d->cand_rssi  = m->rssi;
            __atomic_store_n(&d->cand_valid, 1u, __ATOMIC_RELEASE);
        }
    } else if (evt == BTA2DP_DISC_CMPL_EVT) {
        __atomic_add_fetch(&d->disc_cmpl_seq, 1u, __ATOMIC_RELEASE);
    }
}

#ifndef HOST_TEST
static int a2_check_words(u64 addr, const u32 *exp, u32 n) {
    const volatile u32 *p = (const volatile u32 *)addr;
    for (u32 i = 0u; i < n; ++i) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static dlsym_t a2_get_dlsym(void) {
    if (!H.base) return (dlsym_t)0;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT);
    if (got_val < 0x10000ULL) return (dlsym_t)0;
    if (!a2_check_words(H.base + APPFW_DLSYM, G_DLSYM, 4u)) return (dlsym_t)0;
    return (dlsym_t)(H.base + APPFW_DLSYM);
}

static u32 a2_label_init_once(volatile struct bta2dp_data *d) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    dlsym_t sym = a2_get_dlsym();
    if (!sym) return 0u;
    u64 a  = (u64)sym((void *)0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffULL)) return 2u;
    if (!a2_check_words(lb + LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !a2_check_words(lb + LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    d->libobj_base = lb;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 0u;

    mktext_t mkt = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[BTA2DP_NLABELS];
    for (u32 i = 0u; i < BTA2DP_NLABELS; ++i) {
        u32 cur_a = *(const volatile u32 *)(H.base + BTA2DP_LABELS[i].va_a);
        if (!(cur_a == BTA2DP_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (BTA2DP_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + BTA2DP_LABELS[i].va_b);
            if (!(cur_b == BTA2DP_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int tid = mkt((void *)table, BTA2DP_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (tid == -1 || ((u32)tid >> 24u) != 1u) return 3u;
        ids[i] = (u32)tid;
    }

    i64 fd = a2_sc6(A2_NR_OPENAT, A2_AT_FDCWD, (i64)(u64)s_pm, 2L /* O_RDWR */, 0, 0, 0);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < BTA2DP_NLABELS; ++i) {
        volatile u32 v = ids[i];
        if (a2_sc6(A2_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + BTA2DP_LABELS[i].va_a), 0, 0) != 4) {
            code = 5u; break;
        }
        if (BTA2DP_LABELS[i].va_b) {
            if (a2_sc6(A2_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + BTA2DP_LABELS[i].va_b), 0, 0) != 4) {
                code = 5u; break;
            }
        }
    }
    a2_close_fd((int)fd);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void a2_ensure_labels(volatile struct bta2dp_data *d) {
    if (!d) return;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &exp, 0xFFu, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 res = a2_label_init_once(d);
    __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
}

static int a2_resolve_bsa_api(struct bta2dp_bsa_api *api, volatile struct bta2dp_data *d) {
    a2_zero(api, (u32)sizeof(*api));
    dlsym_t sym = a2_get_dlsym();
    if (!sym) { d->err = BTA2DP_ERR_NO_DLSYM; return 0; }
    dlopen_t dlo = (dlopen_t)sym((void *)0, "dlopen");
    void *h = (void *)0;
    if (dlo) {
        h = dlo("libbsa.so", 5);
        if (!h) h = dlo("/lib/libbsa.so", 1);
        if (!h) h = dlo("libbsa.so", 1);
    }
    if (!h) { d->err = BTA2DP_ERR_NO_LIBBSA; return 0; }

#define A2_SYM(field, name) do { \
    void *p_ = sym(h, (name)); \
    if (!p_) { d->err = BTA2DP_ERR_BSA_SYM; return 0; } \
    *(void **)&(api->field) = p_; \
} while (0)
    A2_SYM(mgt_open_init,   "BSA_MgtOpenInit");
    A2_SYM(mgt_open,        "BSA_MgtOpen");
    A2_SYM(mgt_close_init,  "BSA_MgtCloseInit");
    A2_SYM(mgt_close,       "BSA_MgtClose");
    A2_SYM(av_enable_init,  "BSA_AvEnableInit");
    A2_SYM(av_enable,       "BSA_AvEnable");
    A2_SYM(av_disable_init, "BSA_AvDisableInit");
    A2_SYM(av_disable,      "BSA_AvDisable");
    A2_SYM(av_reg_init,     "BSA_AvRegisterInit");
    A2_SYM(av_reg,          "BSA_AvRegister");
    A2_SYM(av_dereg_init,   "BSA_AvDeregisterInit");
    A2_SYM(av_dereg,        "BSA_AvDeregister");
    A2_SYM(av_open_init,    "BSA_AvOpenInit");
    A2_SYM(av_open,         "BSA_AvOpen");
    A2_SYM(av_close_init,   "BSA_AvCloseInit");
    A2_SYM(av_close,        "BSA_AvClose");
    A2_SYM(av_start_init,   "BSA_AvStartInit");
    A2_SYM(av_start,        "BSA_AvStart");
    A2_SYM(av_stop_init,    "BSA_AvStopInit");
    A2_SYM(av_stop,         "BSA_AvStop");
    A2_SYM(disc_start_init, "BSA_DiscStartInit");
    A2_SYM(disc_start,      "BSA_DiscStart");
    A2_SYM(disc_abort_init, "BSA_DiscAbortInit");
    A2_SYM(disc_abort,      "BSA_DiscAbort");
    A2_SYM(sec_bond_init,   "BSA_SecBondInit");
    A2_SYM(sec_bond,        "BSA_SecBond");
    A2_SYM(uipc_open,       "UIPC_Open");
    A2_SYM(uipc_send,       "UIPC_Send");
    A2_SYM(uipc_close,      "UIPC_Close");
#undef A2_SYM
    return 1;
}
#endif

static int a2_bsa_bringup(const struct bta2dp_bsa_api *api, volatile struct bta2dp_data *d) {
    if (d->bsa_ready) return 1;
    d->link_state = BTA2DP_STATE_INIT;
    a2_sync_hud(d);

    bta2dp_bsa_mgt_open_t mo;
    a2_zero(&mo, (u32)sizeof(mo));
    api->mgt_open_init(&mo);
    a2_copy_str(mo.uipc_path, (u32)sizeof(mo.uipc_path), "/tmp_bt/");
    mo.callback = bta2dp_mgt_cb;
    int st = api->mgt_open(&mo);
    if (st == BTA2DP_BSA_SUCCESS) {
        d->mgt_owned = 1u;
    } else if (st == BTA2DP_BSA_ALREADY_CONNECTED) {
        d->mgt_owned = 0u;
    } else {
        d->err = BTA2DP_ERR_MGT_OPEN;
        d->link_state = BTA2DP_STATE_ERROR;
        return 0;
    }

    bta2dp_bsa_av_enable_t en;
    a2_zero(&en, (u32)sizeof(en));
    api->av_enable_init(&en);
    en.p_cback = bta2dp_av_cb;
    st = api->av_enable(&en);
    if (st != BTA2DP_BSA_SUCCESS) {
        d->err = BTA2DP_ERR_AV_ENABLE;
        d->link_state = BTA2DP_STATE_ERROR;
        return 0;
    }

    bta2dp_bsa_av_register_t rg;
    a2_zero(&rg, (u32)sizeof(rg));
    api->av_reg_init(&rg);
    rg.channel = BTA2DP_BSA_AV_CH_AUDIO;
    a2_copy_str(rg.service_name, (u32)sizeof(rg.service_name), "A7C2 A2DP Monitor");
    st = api->av_reg(&rg);
    if (st != BTA2DP_BSA_SUCCESS) {
        d->err = BTA2DP_ERR_AV_REG;
        d->link_state = BTA2DP_STATE_ERROR;
        return 0;
    }
    d->av_handle  = rg.handle;
    d->av_uipc_ch = (rg.uipc_channel != 0u) ? rg.uipc_channel : BTA2DP_BSA_UIPC_CH_AV_0;
    d->bsa_ready  = 1u;
    return 1;
}

static void a2_stop_stream(const struct bta2dp_bsa_api *api, volatile struct bta2dp_data *d) {
    if (d->uipc_open) {
        api->uipc_close((u8)d->av_uipc_ch);
        d->uipc_open = 0u;
    }
    if (d->av_started) {
        bta2dp_bsa_av_stop_t sp;
        a2_zero(&sp, (u32)sizeof(sp));
        api->av_stop_init(&sp);
        sp.pause        = 0u;
        sp.uipc_channel = (u8)d->av_uipc_ch;
        (void)api->av_stop(&sp);
        d->av_started = 0u;
    }
}

static void a2_close_link(const struct bta2dp_bsa_api *api, volatile struct bta2dp_data *d) {
    a2_stop_stream(api, d);
    if (d->av_open) {
        bta2dp_bsa_av_close_t cl;
        a2_zero(&cl, (u32)sizeof(cl));
        api->av_close_init(&cl);
        cl.handle = (u8)d->av_handle;
        (void)api->av_close(&cl);
        d->av_open = 0u;
    }
}

static void a2_teardown_bsa(const struct bta2dp_bsa_api *api, volatile struct bta2dp_data *d) {
    if (!d->bsa_ready) return;
    a2_close_link(api, d);
    {
        bta2dp_bsa_av_deregister_t dr;
        a2_zero(&dr, (u32)sizeof(dr));
        api->av_dereg_init(&dr);
        dr.handle = (u8)d->av_handle;
        (void)api->av_dereg(&dr);
    }
    {
        bta2dp_bsa_av_disable_t ds;
        a2_zero(&ds, (u32)sizeof(ds));
        api->av_disable_init(&ds);
        (void)api->av_disable(&ds);
    }
    if (d->mgt_owned) {
        bta2dp_bsa_mgt_close_t mc;
        a2_zero(&mc, (u32)sizeof(mc));
        api->mgt_close_init(&mc);
        (void)api->mgt_close(&mc);
        d->mgt_owned = 0u;
    }
    d->bsa_ready = 0u;
}

static int a2_scan_and_select_earbuds(const struct bta2dp_bsa_api *api, volatile struct bta2dp_data *d) {
    d->link_state = BTA2DP_STATE_SCANNING;
    d->cand_valid = 0u;
    d->cand_rssi  = -128;
    d->disc_found_cnt = 0u;
    d->disc_cmpl_seen = __atomic_load_n(&d->disc_cmpl_seq, __ATOMIC_ACQUIRE);
    a2_sync_hud(d);
    a2_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_CYAN, "A2DP \xc2\xb7 SCANNING EARBUDS");

    bta2dp_bsa_disc_start_t ds;
    a2_zero(&ds, (u32)sizeof(ds));
    api->disc_start_init(&ds);
    ds.duration    = BTA2DP_SCAN_DURATION_S;
    ds.p_cback     = bta2dp_disc_cb;
    ds.services    = BTA2DP_BSA_SERVICE_A2DP_SNK;
    ds.device_type = BTA2DP_BSA_DISC_DEV_TYPE_BR_EDR;
    if (api->disc_start(&ds) != BTA2DP_BSA_SUCCESS) {
        d->err = BTA2DP_ERR_DISC_START;
        d->link_state = BTA2DP_STATE_ERROR;
        return 0;
    }

    for (u32 i = 0u; i < 500u; ++i) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE) == BTA2DP_MODE_OFF) {
            bta2dp_bsa_disc_abort_t da;
            a2_zero(&da, (u32)sizeof(da));
            api->disc_abort_init(&da);
            (void)api->disc_abort(&da);
            return 0;
        }
        if (__atomic_load_n(&d->disc_cmpl_seq, __ATOMIC_ACQUIRE) != d->disc_cmpl_seen) {
            break;
        }
        a2_sleep_ms(20u);
    }

    if (!__atomic_load_n(&d->cand_valid, __ATOMIC_ACQUIRE)) {
        d->err = BTA2DP_ERR_NO_EARBUDS;
        d->link_state = BTA2DP_STATE_ERROR;
        a2_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "A2DP \xc2\xb7 NO EARBUDS FOUND");
        return 0;
    }

    for (u32 i = 0u; i < 6u; ++i) d->cached_bd[i] = d->cand_bd[i];
    for (u32 i = 0u; i < 24u; ++i) d->cached_name[i] = d->cand_name[i];
    d->cached_valid = 1u;

    d->link_state = BTA2DP_STATE_BONDING;
    a2_sync_hud(d);
    bta2dp_bsa_sec_bond_t sb;
    a2_zero(&sb, (u32)sizeof(sb));
    api->sec_bond_init(&sb);
    for (u32 i = 0u; i < 6u; ++i) sb.bd_addr[i] = d->cached_bd[i];
    (void)api->sec_bond(&sb);
    return 1;
}

static int a2_open_earbuds(const struct bta2dp_bsa_api *api, volatile struct bta2dp_data *d) {
    if (d->av_open) return 1;
    if (!d->cached_valid) {
        d->err = BTA2DP_ERR_NO_CACHED;
        d->link_state = BTA2DP_STATE_ERROR;
        a2_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "A2DP \xc2\xb7 SCAN EARBUDS FIRST");
        return 0;
    }
    d->link_state   = BTA2DP_STATE_OPENING;
    d->av_open_seen = __atomic_load_n(&d->av_open_seq, __ATOMIC_ACQUIRE);
    a2_sync_hud(d);

    bta2dp_bsa_av_open_t op;
    a2_zero(&op, (u32)sizeof(op));
    api->av_open_init(&op);
    for (u32 i = 0u; i < 6u; ++i) op.bd_addr[i] = d->cached_bd[i];
    op.handle   = (u8)d->av_handle;
    op.use_rc   = 0u;
    op.sec_mask = 0u;
    if (api->av_open(&op) != BTA2DP_BSA_SUCCESS) {
        d->err = BTA2DP_ERR_AV_OPEN;
        d->link_state = BTA2DP_STATE_ERROR;
        return 0;
    }

    for (u32 i = 0u; i < 250u; ++i) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE) == BTA2DP_MODE_OFF) {
            return 0;
        }
        if (__atomic_load_n(&d->av_open_seq, __ATOMIC_ACQUIRE) != d->av_open_seen) {
            if (d->cb_open_status == 0u) {
                d->av_open = 1u;
                a2_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, "A2DP \xc2\xb7 CONNECTED");
                return 1;
            }
            d->err = BTA2DP_ERR_AV_OPEN;
            d->link_state = BTA2DP_STATE_ERROR;
            return 0;
        }
        a2_sleep_ms(20u);
    }
    d->err = BTA2DP_ERR_AV_OPEN;
    d->link_state = BTA2DP_STATE_ERROR;
    return 0;
}

static int a2_start_pcm_stream(const struct bta2dp_bsa_api *api, volatile struct bta2dp_data *d,
                               int low_latency) {
    if (d->av_started && d->uipc_open) return 1;
    d->av_start_seen = __atomic_load_n(&d->av_start_seq, __ATOMIC_ACQUIRE);

    bta2dp_bsa_av_start_t st;
    a2_zero(&st, (u32)sizeof(st));
    api->av_start_init(&st);
    st.format         = BTA2DP_BSA_AV_FEEDING_PCM;
    st.sampling_freq  = BTA2DP_SAMPLE_RATE;
    st.num_channel    = BTA2DP_CHANNELS;
    st.bit_per_sample = BTA2DP_BITS_PER_SAMPLE;
    st.feeding_mode   = low_latency ? BTA2DP_BSA_AV_FEEDING_ASYNC : BTA2DP_BSA_AV_FEEDING_SYNC;
    st.latency        = low_latency ? BTA2DP_LOWLAT_MS : 0u;
    st.cp_scms_flag   = BTA2DP_BSA_AV_CP_SCMS_DEFAULT;
    st.uipc_channel   = (u8)d->av_uipc_ch;
    if (api->av_start(&st) != BTA2DP_BSA_SUCCESS) {
        d->err = BTA2DP_ERR_AV_START;
        d->link_state = BTA2DP_STATE_ERROR;
        return 0;
    }

    for (u32 i = 0u; i < 150u; ++i) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
        if (__atomic_load_n(&d->av_start_seq, __ATOMIC_ACQUIRE) != d->av_start_seen) {
            if (d->cb_start_status == 0u) {
                d->av_started = 1u;
                break;
            }
            d->err = BTA2DP_ERR_AV_START;
            d->link_state = BTA2DP_STATE_ERROR;
            return 0;
        }
        a2_sleep_ms(20u);
    }
    if (!d->av_started) {
        d->err = BTA2DP_ERR_AV_START;
        d->link_state = BTA2DP_STATE_ERROR;
        return 0;
    }
    if (!api->uipc_open((u8)d->av_uipc_ch, (bta2dp_uipc_cback_t)0)) {
        d->err = BTA2DP_ERR_UIPC_OPEN;
        d->link_state = BTA2DP_STATE_ERROR;
        return 0;
    }
    d->uipc_open = 1u;
    return 1;
}

#ifndef HOST_TEST
struct a2_btab_tap {
    int   devmem_fd;
    void *mbox_page;
    void *lpcm_map;
    u64   lpcm_phys;
    u32   lpcm_size;
};

static void a2_btab_close(struct a2_btab_tap *t) {
    if (t->lpcm_map)  { a2_munmap(t->lpcm_map, t->lpcm_size); t->lpcm_map = (void *)0; }
    if (t->mbox_page) { a2_munmap(t->mbox_page, 4096ULL);     t->mbox_page = (void *)0; }
    a2_close_fd(t->devmem_fd);
    t->devmem_fd = -1;
    t->lpcm_phys = 0ULL;
    t->lpcm_size = 0u;
}

static int a2_btab_read_slot(struct a2_btab_tap *t, i16 *out_lr, u32 *io_last_ticks) {
    if (t->devmem_fd < 0) {
        t->devmem_fd = a2_open_ro("/dev/mem");
        if (t->devmem_fd < 0) return 0;
    }
    if (!t->mbox_page) {
        t->mbox_page = a2_mmap_phys_ro(t->devmem_fd, BTAB_AVCAM_PHYS_BASE + BTAB_MBOX_PAGE, 4096ULL);
        if (!t->mbox_page) return 0;
    }
    const volatile struct btab_mailbox *mb =
        (const volatile struct btab_mailbox *)((const u8 *)t->mbox_page + BTAB_MBOX_PAGE_REL);
    if (__atomic_load_n(&mb->magic, __ATOMIC_ACQUIRE) != BTAB_MAGIC || mb->version != BTAB_VERSION) {
        return 0;
    }
    u64 pa = mb->lpcm_phys;
    u32 sz = mb->lpcm_size;
    u32 cb = mb->chunk_bytes;
    u32 sl = mb->active_slot;
    u32 tk = __atomic_load_n(&mb->avcam_ticks, __ATOMIC_ACQUIRE);
    if (cb != BTAB_SLOT_BYTES || sz < BTAB_RING_BYTES || sz > 0x40000u ||
        pa < A2_RAM_LO || pa >= A2_RAM_HI || (pa & 0xFFFu) != 0ULL || sl >= BTAB_RING_SLOTS) {
        return 0;
    }
    if (tk == *io_last_ticks) return 0;
    if (t->lpcm_map && (t->lpcm_phys != pa || t->lpcm_size != sz)) {
        a2_munmap(t->lpcm_map, t->lpcm_size);
        t->lpcm_map = (void *)0;
    }
    if (!t->lpcm_map) {
        t->lpcm_map = a2_mmap_phys_ro(t->devmem_fd, pa, (u64)sz);
        if (!t->lpcm_map) return 0;
        t->lpcm_phys = pa;
        t->lpcm_size = sz;
    }
    const u8 *src = (const u8 *)t->lpcm_map + (u64)sl * BTAB_SLOT_BYTES;
    a2_copy(out_lr, src, BTAB_SLOT_BYTES);
    *io_last_ticks = tk;
    return 1;
}
#endif

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6worker"), used, noinline))
#endif
void *bta2dp_worker_main(void *arg) {
    (void)arg;
    volatile struct bta2dp_data *d = D();
    if (!d) return (void *)0;
    __atomic_store_n(&d->worker_state, A2_WORKER_RUNNING, __ATOMIC_RELEASE);

    struct bta2dp_bsa_api api;
    int bsa_ok = 0;
#ifndef HOST_TEST
    bsa_ok = a2_resolve_bsa_api(&api, d);
    struct bta2dp_scratch *sc = (struct bta2dp_scratch *)a2_mmap_anon(A2_SCRATCH_MMAP_BYTES);
    struct a2_btab_tap tap;
    tap.devmem_fd = -1; tap.mbox_page = (void *)0; tap.lpcm_map = (void *)0;
    tap.lpcm_phys = 0ULL; tap.lpcm_size = 0u;
#else
    bsa_ok = a2_host_resolve_bsa(&api);
    struct bta2dp_scratch sc_stack;
    struct bta2dp_scratch *sc = &sc_stack;
#endif
    if (!sc) {
        d->err = BTA2DP_ERR_MMAP;
        d->link_state = BTA2DP_STATE_ERROR;
        goto exit_worker;
    }
    a2_zero(sc, (u32)sizeof(*sc));
    d->mmap_live = 1u;

    if (!bsa_ok || !a2_bsa_bringup(&api, d)) {
        goto exit_worker;
    }

    int cur_lowlat = -1;
    while (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
        u32 mode = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);
        if (mode == BTA2DP_MODE_OFF) break;

        u32 rseq = __atomic_load_n(&d->req_seq, __ATOMIC_ACQUIRE);
        int new_cmd = (rseq != d->req_seen);
        if (new_cmd) {
            d->req_seen = rseq;
            __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
            volatile struct natv_bus *nb = natv_discover_bus((natv_u64)H.base);
            if (nb) (void)natv_clear_pill(nb, NATV_SRC_BT_A2DP);
            a2_natv_publish_card(d, mode, 1);
        }
        d->active_mode = mode;
        a2_natv_poll_keys(d);

        if (mode == BTA2DP_MODE_SCAN_PAIR) {
            a2_close_link(&api, d);
            cur_lowlat = -1;
            if (a2_scan_and_select_earbuds(&api, d) && a2_open_earbuds(&api, d)) {
                __atomic_store_n(&d->req_mode, BTA2DP_MODE_MONITOR_LIVE, __ATOMIC_RELEASE);
                __atomic_store_n(&d->ui_mode,  BTA2DP_MODE_MONITOR_LIVE, __ATOMIC_RELEASE);
            } else {
                a2_sleep_ms(100u);
                if (!new_cmd) break;
            }
            a2_sync_hud(d);
            continue;
        }

        if (mode == BTA2DP_MODE_RECONNECT) {
            a2_close_link(&api, d);
            cur_lowlat = -1;
            if (!d->cached_valid) {
                d->err = BTA2DP_ERR_NO_CACHED;
                d->link_state = BTA2DP_STATE_ERROR;
                a2_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "A2DP \xc2\xb7 NO CACHED BT");
                break;
            }
            if (a2_open_earbuds(&api, d)) {
                __atomic_store_n(&d->req_mode, BTA2DP_MODE_MONITOR_LIVE, __ATOMIC_RELEASE);
                __atomic_store_n(&d->ui_mode,  BTA2DP_MODE_MONITOR_LIVE, __ATOMIC_RELEASE);
            } else {
                break;
            }
            a2_sync_hud(d);
            continue;
        }

        if (mode == BTA2DP_MODE_TEST_TONE) {
            if (!d->av_open) {
                if (!d->cached_valid && !a2_scan_and_select_earbuds(&api, d)) break;
                if (!a2_open_earbuds(&api, d)) break;
            }
            if (cur_lowlat != 0) {
                a2_stop_stream(&api, d);
                cur_lowlat = 0;
            }
            if (!a2_start_pcm_stream(&api, d, 0)) break;
            d->link_state = BTA2DP_STATE_TONE;
            a2_sync_hud(d);
            sc->tone_phase = 0u;
            u32 pushed = 0u;
            for (u32 k = 0u; k < BTA2DP_TONE_SLOTS; ++k) {
                if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
                    __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE) != BTA2DP_MODE_TEST_TONE) {
                    break;
                }
                bta2dp_fill_tone_1khz_stereo(sc->pcm_slot, BTA2DP_SLOT_FRAMES,
                                             &sc->tone_phase, (k == 0u), (k + 1u == BTA2DP_TONE_SLOTS));
                if (!api.uipc_send((u8)d->av_uipc_ch, 0u, (const u8 *)sc->pcm_slot, BTA2DP_SLOT_BYTES)) {
                    d->err = BTA2DP_ERR_UIPC_SEND;
                    break;
                }
                d->slots_sent++;
                pushed++;
                u32 t_dbl = 96u, t_dbr = 96u;
                bta2dp_pcm_peak_lr_dbfs_abs(sc->pcm_slot, BTA2DP_SLOT_FRAMES, &t_dbl, &t_dbr);
                d->peak_l_dbfs_abs = t_dbl;
                d->peak_r_dbfs_abs = t_dbr;
                d->peak_dbfs_abs   = (t_dbl <= t_dbr) ? t_dbl : t_dbr;
                d->natv_has_audio  = 1u;
                a2_natv_poll_keys(d);
                a2_natv_publish_card(d, BTA2DP_MODE_TEST_TONE, 0);
                a2_sync_hud(d);
                a2_sleep_ms(32u);
            }
            if (pushed > 0u) {
                d->tone_runs++;
                a2_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, "A2DP \xc2\xb7 TONE SENT");
            }
            if (__atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE) == BTA2DP_MODE_TEST_TONE) {
                __atomic_store_n(&d->req_mode, BTA2DP_MODE_MONITOR_LIVE, __ATOMIC_RELEASE);
                __atomic_store_n(&d->ui_mode,  BTA2DP_MODE_MONITOR_LIVE, __ATOMIC_RELEASE);
            }
            continue;
        }

        int want_lowlat = (mode == BTA2DP_MODE_MONITOR_LOLAT) ? 1 : 0;
        if (!d->av_open) {
            if (!d->cached_valid && !a2_scan_and_select_earbuds(&api, d)) break;
            if (!a2_open_earbuds(&api, d)) break;
        }
        if (cur_lowlat != want_lowlat) {
            a2_stop_stream(&api, d);
            if (!a2_start_pcm_stream(&api, d, want_lowlat)) break;
            cur_lowlat = want_lowlat;
            a2_post_toast(d, UX_PRIO_INFO, UX_ACCENT_TEAL,
                          want_lowlat ? "A2DP \xc2\xb7 LOW-LAT 20MS" : "A2DP \xc2\xb7 MONITOR 48KHZ");
        }
        d->link_state = want_lowlat ? BTA2DP_STATE_LOWLAT : BTA2DP_STATE_STREAMING;

        int got_live = 0;
#ifndef HOST_TEST
        got_live = a2_btab_read_slot(&tap, sc->pcm_slot, &sc->last_avcam_ticks);
#else
        got_live = a2_host_tap_btab_pcm(sc->pcm_slot, &sc->last_avcam_ticks);
#endif
        d->btab_tapped = got_live ? 1u : 0u;
        if (!got_live) {
            a2_zero(sc->pcm_slot, BTA2DP_SLOT_BYTES);
        }
        if (!api.uipc_send((u8)d->av_uipc_ch, 0u, (const u8 *)sc->pcm_slot, BTA2DP_SLOT_BYTES)) {
            d->err = BTA2DP_ERR_UIPC_SEND;
            a2_close_link(&api, d);
            cur_lowlat = -1;
            a2_sleep_ms(100u);
            continue;
        }
        d->slots_sent++;
        u32 m_dbl = 96u, m_dbr = 96u;
        bta2dp_pcm_peak_lr_dbfs_abs(sc->pcm_slot, BTA2DP_SLOT_FRAMES, &m_dbl, &m_dbr);
        d->peak_l_dbfs_abs = m_dbl;
        d->peak_r_dbfs_abs = m_dbr;
        d->peak_dbfs_abs   = (m_dbl <= m_dbr) ? m_dbl : m_dbr;
        d->natv_has_audio  = 1u;
        a2_natv_poll_keys(d);
        a2_natv_publish_card(d, mode, 0);
        a2_sync_hud(d);
        a2_sleep_ms(want_lowlat ? BTA2DP_LOWLAT_MS : 32u);
    }

exit_worker:
    if (bsa_ok) a2_teardown_bsa(&api, d);
#ifndef HOST_TEST
    a2_btab_close(&tap);
    if (sc) a2_munmap(sc, A2_SCRATCH_MMAP_BYTES);
#endif
    d->mmap_live     = 0u;
    d->btab_tapped   = 0u;
    d->active_mode   = BTA2DP_MODE_OFF;
    if (d->link_state != BTA2DP_STATE_ERROR) d->link_state = BTA2DP_STATE_OFF;
    d->peak_dbfs_abs   = 96u;
    d->peak_l_dbfs_abs = 96u;
    d->peak_r_dbfs_abs = 96u;
    d->natv_has_audio  = 0u;
    a2_natv_clear_all(d);
    a2_sync_hud(d);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, A2_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

#ifndef HOST_TEST
static void a2_ensure_worker(volatile struct bta2dp_data *d) {
    u32 exp = A2_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, A2_WORKER_STARTING,
                                     0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
    dlsym_t sym = a2_get_dlsym();
    if (!sym) {
        d->err = BTA2DP_ERR_NO_DLSYM;
        __atomic_store_n(&d->worker_state, A2_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    pt_create_t       p_create  = (pt_create_t)sym((void *)0, "pthread_create");
    pt_attr_init_t    p_ainit   = (pt_attr_init_t)sym((void *)0, "pthread_attr_init");
    pt_attr_setint_t  p_detach  = (pt_attr_setint_t)sym((void *)0, "pthread_attr_setdetachstate");
    pt_attr_setint_t  p_policy  = (pt_attr_setint_t)sym((void *)0, "pthread_attr_setschedpolicy");
    pt_attr_destroy_t p_adest   = (pt_attr_destroy_t)sym((void *)0, "pthread_attr_destroy");
    if (!p_create) {
        d->err = BTA2DP_ERR_PTHREAD;
        __atomic_store_n(&d->worker_state, A2_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    u64 attr[16];
    a2_zero(attr, (u32)sizeof(attr));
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
        d->err = BTA2DP_ERR_PTHREAD;
        __atomic_store_n(&d->worker_state, A2_WORKER_STOPPED, __ATOMIC_RELEASE);
    } else {
        d->worker_spawns++;
    }
}
#endif

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#endif
u32 bta2dp_avail(void) {
    volatile struct bta2dp_data *d = D();
#ifndef HOST_TEST
    a2_ensure_labels(d);
#else
    (void)d;
#endif
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% lock-free get(): 0 svc, 0 bl, 0 blr! Returns 0-based row index (0..5). */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), used, noinline))
#endif
u32 bta2dp_get(void) {
    volatile struct bta2dp_data *d = D();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= BTA2DP_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m < BTA2DP_NROWS) ? m : 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), used, noinline))
#endif
u32 bta2dp_set(u32 raw_val) {
    volatile struct bta2dp_data *d = D();
    if (!d) return 1u;
    if (raw_val < BTA2DP_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), used, noinline))
#endif
u32 bta2dp_commit(u32 alias) {
    volatile struct bta2dp_data *d = D();
    if (!d) return 0u;
#ifndef HOST_TEST
    a2_ensure_labels(d);
#endif
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 row = a2_alias_to_row((int)alias);
    if (row >= BTA2DP_NROWS && st >= 1u && st <= BTA2DP_NROWS) row = st - 1u;
    if (row >= BTA2DP_NROWS) return 0u;

    d->commits++;
    d->last = BTA2DP_ALIASES[row];
    d->err  = BTA2DP_ERR_NONE;
    __atomic_store_n(&d->ui_mode,  row, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, row, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);

    if (row == BTA2DP_MODE_OFF) {
        __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
        a2_natv_clear_all(d);
        a2_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_SLATE, "A2DP \xc2\xb7 OFF");
    } else {
        __atomic_store_n(&d->shutdown, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
        d->natv_has_audio  = 0u;
        d->peak_l_dbfs_abs = 96u;
        d->peak_r_dbfs_abs = 96u;
        volatile struct natv_bus *nb = natv_discover_bus((natv_u64)H.base);
        if (nb) {
            (void)natv_clear_pill(nb, NATV_SRC_BT_A2DP);
            a2_natv_publish_card(d, row, 1);
            if (__atomic_load_n(&nb->magic, __ATOMIC_ACQUIRE) == NATV_MAGIC) {
                __atomic_store_n(&d->natv_action_seq,
                                 (u32)__atomic_load_n(&nb->action_seq, __ATOMIC_ACQUIRE),
                                 __ATOMIC_RELEASE);
            }
        }
#ifndef HOST_TEST
        a2_ensure_worker(d);
#endif
    }
    a2_sync_hud(d);
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), used, noinline))
#endif
u32 bta2dp_cond(void) {
    volatile struct bta2dp_data *d = D();
#ifndef HOST_TEST
    a2_ensure_labels(d);
#else
    (void)d;
#endif
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Clean Level 38 Put-Back hook (invoked by reclaim_pb_loader.c @ H+0x34 BEFORE unhooking!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.7putback"), used, noinline))
#endif
void bta2dp_putback(void) {
    volatile struct bta2dp_data *d = D();
    if (!d) return;
    __atomic_store_n(&d->req_mode, BTA2DP_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->ui_mode,  BTA2DP_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    for (u32 i = 0u; i < 30u; ++i) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == A2_WORKER_STOPPED) break;
        a2_sleep_ms(20u);
    }
    d->link_state = BTA2DP_STATE_OFF;
    a2_natv_clear_all(d);
    a2_sync_hud(d);
}
