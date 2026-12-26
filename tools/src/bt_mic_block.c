/*
 * bt_mic_block.c — Wave 27 Camera-Side Bluetooth Classic Wireless Mic (`bt_mic_c2_v1`)
 *                  Broadcom BSA SPP RFCOMM Receiver (`/tmp_bt/` + `libbsa.so`) with
 *                  Automatic Stale-Pairing Self-Heal (`BSA_SecRemoveDevice`) &
 *                  Zero-Glitch 48 kHz LPCM Bridge to `avcam_bt_audio_c2_v1`.
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Resource Allocation (100% Ver. 2.01 Verified, 0 Collisions):
 *   - Donor Leaf : 0x05AF5978 (didx=0x0011, grp=17, sid=0x0508, en9=0, scr0=0x02e1, fn88=0x1c2ced8)
 *   - Parent     : 0x05ACD2C8 (vis9 == 0 -> 100% dead container, 0 ghost stock tabs!)
 *   - Native Rows: 5 exclusive rows 49..53 @ 0x05AC3310 (0 RB-tree rebinds!)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP footprint (100% Wake-Heal compatible!)
 *   - Audio Link : Shared `BTAB` v1 volatile mailbox @ av-cam.bin + 0x46BF00 (phys 0x40146BF00)
 *                  + 48 KB DMM ring (allocated ONLY while active, freed on Off / L38!)
 *   - HUD Peer   : Lock-free `struct btmc_hud_telemetry` ('BTMC' v1) @ H.data + 0x0200
 *   - Toast Bus  : Lock-free `UXMB` v1 priority toast bus (UX_SRC_BTMIC = 23u)
 *   - ISA Safety : 100% RAM-Only, 0 NVRAM, 0 float/libm, 0 libc heap, 0 ADRP, 0 ARMv8.1 LSE.
 */
#include <stdint.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
#ifndef HOST_TEST
typedef unsigned long      u64;
#else
typedef unsigned long long u64;
#endif

#include "bt_audio_bridge_abi.h"
#include "bt_bsa_abi.h"
#include "bt_mic_core.h"
#ifndef BT_MIC_SKIP_CORE_IMPL
#include "bt_mic_core.c"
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
typedef int   (*pt_detach_tid_t)(u64 tid);

struct btm_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#include "bt_mic_pool.h"
#include "ux_toast_bus.h"

#define BTMC_MAGIC           0x434D5442u /* 'BTMC' */
#define BTMC_VERSION         1u
#define BTMC_NROWS           5u

#define BT_MODE_OFF          0u
#define BT_MODE_ON_0DB       1u
#define BT_MODE_ON_6DB       2u
#define BT_MODE_ON_12DB      3u
#define BT_MODE_FORCE_HEAL   4u

#define BT_WORKER_STOPPED    0u
#define BT_WORKER_STARTING   1u
#define BT_WORKER_RUNNING    2u

#define BT_RAM_LO            0x400000000ULL
#define BT_RAM_HI            0x500000000ULL
#define BT_ACK_INTERVAL_MS   100u
#define BT_TOAST_DUR_MS      1800u

/*
 * 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
 * Exposes lock-free peer HUD telemetry at +0x38 ('BTMC') and +0x3c (0x0200u)!
 */
struct bt_mic_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW control block */
    u32 e_avail;        /* +0x18: 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8!) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 5 */
    u32 e_worker;       /* +0x30: bt_mic_worker_main */
    u32 reserved0;      /* +0x34 */
    u32 hud_magic;      /* +0x38: 'BTMC' */
    u32 hud_data_off;   /* +0x3c: BTMC_HUD_DATA_OFF (0x0200u) */
};

_Static_assert(sizeof(struct bt_mic_hdr) == 0x40u, "bt_mic_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct bt_mic_hdr, e_avail)      == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct bt_mic_hdr, e_worker)     == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct bt_mic_hdr, hud_magic)    == 0x38u, "hdr.hud_magic");
_Static_assert(__builtin_offsetof(struct bt_mic_hdr, hud_data_off) == 0x3cu, "hdr.hud_data_off");

/*
 * 4 KB anonymous RW volatile control region (H.data).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 diagnostics.
 * Lock-free Cinema HUD telemetry struct `hud` is pinned at exact offset +0x0200!
 */
struct bt_mic_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 mode;               /* +0x24 (dw[9]): 0..4 (BT_MODE_*) */
    u32 force_heal_seq;     /* +0x28 (dw[10]): bumped by Row 4 to force immediate BSA_SecRemoveDevice */
    u32 avcam_linked;       /* +0x2c (dw[11]): 1 when BTAB v1 mailbox in av-cam.bin is verified */
    u32 bsa_ready;          /* +0x30 (dw[12]): 1 when libbsa.so + MGT + DG Listen are active */
    u32 spp_connected;      /* +0x34 (dw[13]): 1 when phone SPP link is open */
    u32 slots_pushed;       /* +0x38 (dw[14]): 0x1800-B slots pushed into 48 KB DMM ring */
    u32 slots_injected;     /* +0x3c (dw[15]): mirrored from av-cam.bin BTAB mailbox */
    u32 heals_total;        /* +0x40 (dw[16]): total BSA_SecRemoveDevice heals completed */
    u32 rx_frames;          /* +0x44 (dw[17]): total valid BTM1 frames decoded */
    u32 underruns;          /* +0x48 (dw[18]): jitter ring / av-cam underruns */
    u32 peak_dbfs_abs;      /* +0x4c (dw[19]): 0..96 representing -0..-96 dBFS */

    /* 0x50..0x1ff: Atomic BSA callback handoff & extended runtime fields */
    u32 worker_spawns;
    u32 worker_exits;
    u32 bsa_acks_sent;
    u32 bsa_ack_drops;
    u32 mgt_owned;
    u32 pad_align0;

    /* Lock-free callback handoff (written by libbsa.so callback threads, consumed by worker) */
    volatile u32 dg_open_seq;
    volatile u32 dg_open_seen;
    volatile u32 dg_close_seq;
    volatile u32 dg_close_seen;
    volatile u32 mgt_disc_seq;
    volatile u32 mgt_disc_seen;
    volatile u32 uipc_rx_notify_seq;
    volatile u32 uipc_tx_ready_seq;
    volatile u32 uipc_closed_flag;
    volatile u16 pending_dg_status;
    volatile u16 pending_dg_handle;
    volatile u16 pending_dg_close_handle;
    volatile u8  pending_dg_uipc_ch;
    volatile u8  pending_dg_bd_addr[6];
    u8           pad_cb0;

    u64 libsencore_base;
    u64 libobj_base;
    u64 bsa_gki_freebuf_ptr; /* Used inside bt_bsa_uipc_cb to free incoming BT_HDR! */

    /* Pad explicitly to +0x0200 for lock-free Cinema HUD peer telemetry */
    u8  pad_to_hud[BTMC_HUD_DATA_OFF - 0xB8u];

    /* +0x0200..+0x023F: Lock-free Cinema HUD telemetry ('BTMC' v1, 64 B) */
    struct btmc_hud_telemetry hud;

    /* +0x0240+: libObj mktext label record backing store */
    u64 rec[2u * BTM_NLABELS];
};

_Static_assert(__builtin_offsetof(struct bt_mic_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct bt_mic_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct bt_mic_data, mode)         == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct bt_mic_data, hud)          == BTMC_HUD_DATA_OFF, "hud @ +0x0200");
_Static_assert(sizeof(struct bt_mic_data) <= 4096u, "bt_mic_data must fit in 4 KB control page");

/*
 * Lazy anonymous mmap scratch (~64 KB): allocated ONLY when mode != 0 and
 * cleanly unmapped on Off or Level 38 Put-Back! (0 B libc heap!)
 */
struct bt_mic_scratch {
    btm_receiver_t rx;
    u8             uipc_rx_buf[2048];
    btm_i16        slot_pcm[BTAB_SLOT_FRAMES * 2u]; /* 6,144 B = 0x1800 B */
};
#define BT_SCRATCH_MMAP_BYTES (((sizeof(struct bt_mic_scratch)) + 4095ULL) & ~4095ULL)

/* Runtime worker I/O session (lives on worker stack — 0 static mutable globals!) */
struct bt_worker_io {
    struct bt_bsa_api             bsa;
    int                           bsa_loaded;
    int                           mgt_open;
    int                           mgt_owned;
    int                           dg_enabled;
    int                           dg_listening;
    u16                           listen_handle;
    int                           spp_open;
    u16                           conn_handle;
    int                           uipc_open;
    u8                            uipc_ch;
    u8                            last_peer_addr[6];
    int                           has_last_peer;

    /* av-cam.bin BTAB mailbox & 48 KB DMM physical ring */
    volatile struct btab_mailbox *mbox;
    u64                           mbox_map_base;
    u64                           mbox_map_len;
    volatile u8                  *ring_va;
    u64                           ring_phys;
    u64                           ring_map_base;
    u64                           ring_map_len;
    u32                           dmm_handle;
    u32                           avcam_wp;
    u64                           cntfrq_hz;
    u64                           max_age_ticks;
    long                          devmem_fd;
    dmm_alloc_t                   fn_dmm_alloc;
    dmm_free_t                    fn_dmm_free;

    /* Timers & tracking */
    u32                           last_force_heal_seen;
    u32                           last_ack_ms;
    u32                           bsa_retry_after_ms;
    u32                           bsa_retry_backoff_ms;
};

/* =========================================================================
 * Pinned 64-byte Header & Platform Glue (Target AArch64 PIC vs HOST_TEST)
 * ========================================================================= */
#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
const volatile struct bt_mic_hdr H = {
    BTMC_MAGIC, BTMC_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, BTMC_NROWS, 0u, 0u,
    BTMC_HUD_MAGIC, BTMC_HUD_DATA_OFF
};

static inline volatile struct bt_mic_data *DATA(void) {
    return (volatile struct bt_mic_data *)H.data;
}

#define APPFW_FN(ty, va) ((ty)(H.base + (u64)(va)))

static inline long sc1(long n, long a) {
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline long sc2(long n, long a, long b) {
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory", "cc");
    return x0;
}
static inline long sc3(long n, long a, long b, long c) {
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static inline long sc4(long n, long a, long b, long c, long d) {
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}
static inline long sc6(long n, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    register long x4 __asm__("x4") = e;
    register long x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}

static inline u64 bt_read_cntvct(void) {
    u64 v; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v)); return v;
}
static inline u64 bt_read_cntfrq(void) {
    u64 v; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v)); return v;
}
static inline void bt_sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)sc2(101 /* SYS_nanosleep */, (long)&ts, 0);
}
static inline u32 bt_now_ms(void) {
    struct { long sec; long nsec; } ts;
    ts.sec = 0; ts.nsec = 0;
    if (sc2(113 /* SYS_clock_gettime */, 1 /* CLOCK_MONOTONIC */, (long)&ts) != 0) return 0u;
    return (u32)((u64)ts.sec * 1000ULL + (u64)ts.nsec / 1000000ULL);
}
static inline int prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) if (p[i] != exp[i]) return 0;
    return 1;
}
static struct bt_mic_scratch *bt_alloc_scratch(void) {
    long p = sc6(222 /* SYS_mmap */, 0, (long)BT_SCRATCH_MMAP_BYTES,
                 3 /* PROT_READ|PROT_WRITE */, 0x22 /* MAP_PRIVATE|MAP_ANON */, -1, 0);
    if ((p & 0xfffL) != 0L || (u64)p >= 0xfffffffffffff000ULL || (u64)p < 0x10000ULL) return 0;
    return (struct bt_mic_scratch *)(u64)p;
}
static void bt_free_scratch(struct bt_mic_scratch *sc) {
    if (sc) (void)sc2(215 /* SYS_munmap */, (long)(u64)sc, (long)BT_SCRATCH_MMAP_BYTES);
}
#else
/* Host / QEMU unit test bindings */
extern struct bt_mic_hdr           g_test_bt_hdr;
extern struct bt_mic_data          g_test_bt_data;
extern u64                         bt_host_cntvct(void);
extern u64                         bt_host_cntfrq(void);
extern u32                         bt_host_now_ms(void);
extern void                        bt_host_sleep_ms(u32 ms);
extern struct bt_mic_scratch      *bt_host_alloc_scratch(void);
extern void                        bt_host_free_scratch(struct bt_mic_scratch *sc);
extern int                         bt_host_spawn_worker(void);
extern int                         bt_host_resolve_bsa(struct bt_bsa_api *api);
extern int                         bt_host_avcam_acquire(struct bt_worker_io *io);
extern void                        bt_host_avcam_release(struct bt_worker_io *io);

#define H g_test_bt_hdr
static inline volatile struct bt_mic_data *DATA(void) { return &g_test_bt_data; }
static inline u64  bt_read_cntvct(void) { return bt_host_cntvct(); }
static inline u64  bt_read_cntfrq(void) { return bt_host_cntfrq(); }
static inline u32  bt_now_ms(void)      { return bt_host_now_ms(); }
static inline void bt_sleep_ms(u32 ms)  { bt_host_sleep_ms(ms); }
static inline struct bt_mic_scratch *bt_alloc_scratch(void) { return bt_host_alloc_scratch(); }
static inline void bt_free_scratch(struct bt_mic_scratch *sc) { bt_host_free_scratch(sc); }
#endif /* HOST_TEST */

/* ---- Freestanding string / byte helpers ---- */
static void bt_copy_str(char *dst, u32 cap, const char *src) {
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

static void bt_copy_bytes(volatile u8 *dst, const u8 *src, u32 n) {
    for (u32 i = 0u; i < n; i++) dst[i] = src[i];
}

static u32 bt_mode_to_gain_q8(u32 mode) {
    if (mode == BT_MODE_ON_6DB)  return BTAB_GAIN_6DB_Q8;
    if (mode == BT_MODE_ON_12DB) return BTAB_GAIN_12DB_Q8;
    return BTAB_GAIN_0DB_Q8;
}

static u32 bt_mode_to_gain_db(u32 mode) {
    if (mode == BT_MODE_ON_6DB)  return 6u;
    if (mode == BT_MODE_ON_12DB) return 12u;
    return 0u;
}

static void bt_emit_toast(const char *msg, u32 prio, u32 accent) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_BTMIC, prio, accent, BT_TOAST_DUR_MS,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    }
}

/* =========================================================================
 * Broadcom BSA Asynchronous Callbacks (invoked on libbsa.so threads!)
 * Strictly lock-free, 0 ADRP (uses PC-relative DATA()), frees GKI BT_HDR!
 * ========================================================================= */
__attribute__((used, noinline))
static void bt_bsa_mgt_cb(bsa_u8 event, void *p_data) {
    volatile struct bt_mic_data *d = DATA();
    if (!d) return;
    if (event == BSA_MGT_DISCONNECT_EVT) {
        u32 nxt = __atomic_load_n(&d->mgt_disc_seq, __ATOMIC_RELAXED) + 1u;
        __atomic_store_n(&d->mgt_disc_seq, nxt, __ATOMIC_RELEASE);
    } else if (event == BSA_MGT_STATUS_EVT && p_data) {
        bsa_u8 connected = *(const bsa_u8 *)p_data;
        if (connected == 0u) {
            u32 nxt = __atomic_load_n(&d->mgt_disc_seq, __ATOMIC_RELAXED) + 1u;
            __atomic_store_n(&d->mgt_disc_seq, nxt, __ATOMIC_RELEASE);
        }
    }
}

__attribute__((used, noinline))
static void bt_bsa_dg_cb(bsa_u8 event, void *p_data) {
    volatile struct bt_mic_data *d = DATA();
    if (!d || !p_data) return;
    if (event == BSA_DG_OPEN_EVT) {
        const struct bsa_dg_open_msg *m = (const struct bsa_dg_open_msg *)p_data;
        d->pending_dg_status  = m->status;
        d->pending_dg_handle  = m->handle;
        d->pending_dg_uipc_ch = m->uipc_channel;
        for (u32 i = 0u; i < 6u; i++) d->pending_dg_bd_addr[i] = m->bd_addr[i];
        u32 nxt = __atomic_load_n(&d->dg_open_seq, __ATOMIC_RELAXED) + 1u;
        __atomic_store_n(&d->dg_open_seq, nxt, __ATOMIC_RELEASE);
    } else if (event == BSA_DG_CLOSE_EVT) {
        const struct bsa_dg_close_msg *m = (const struct bsa_dg_close_msg *)p_data;
        d->pending_dg_close_handle = m->handle;
        u32 nxt = __atomic_load_n(&d->dg_close_seq, __ATOMIC_RELAXED) + 1u;
        __atomic_store_n(&d->dg_close_seq, nxt, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
static void bt_bsa_uipc_cb(void *p_bt_hdr) {
    volatile struct bt_mic_data *d = DATA();
    if (!p_bt_hdr) return;
    if (d) {
        const struct bsa_bt_hdr *hdr = (const struct bsa_bt_hdr *)p_bt_hdr;
        if (hdr->event == BSA_UIPC_RX_DATA_READY_EVT) {
            u32 nxt = __atomic_load_n(&d->uipc_rx_notify_seq, __ATOMIC_RELAXED) + 1u;
            __atomic_store_n(&d->uipc_rx_notify_seq, nxt, __ATOMIC_RELEASE);
        } else if (hdr->event == BSA_UIPC_TX_DATA_READY_EVT) {
            u32 nxt = __atomic_load_n(&d->uipc_tx_ready_seq, __ATOMIC_RELAXED) + 1u;
            __atomic_store_n(&d->uipc_tx_ready_seq, nxt, __ATOMIC_RELEASE);
        } else if (hdr->event == BSA_UIPC_CLOSE_EVT) {
            __atomic_store_n(&d->uipc_closed_flag, 1u, __ATOMIC_RELEASE);
        }
        bsa_gki_freebuf_fn fn_free = (bsa_gki_freebuf_fn)__atomic_load_n(&d->bsa_gki_freebuf_ptr, __ATOMIC_ACQUIRE);
        if (fn_free) fn_free(p_bt_hdr);
    }
}

#ifndef HOST_TEST
/* =========================================================================
 * Target AArch64 HAL Discovery (libsencore.so, libbsa.so, libObj.so, pthreads)
 * ========================================================================= */
static int parse_hex(const char *s, u64 *out, const char **endp) {
    u64 v = 0UL; int any = 0;
    while (*s) {
        u32 dig;
        if (*s >= '0' && *s <= '9') dig = (u32)(*s - '0');
        else if (*s >= 'a' && *s <= 'f') dig = (u32)(*s - 'a' + 10);
        else if (*s >= 'A' && *s <= 'F') dig = (u32)(*s - 'A' + 10);
        else break;
        v = (v << 4u) | dig;
        any = 1; s++;
    }
    *out = v; *endp = s;
    return any;
}

static int ends_with(const char *line, u32 n, const char *suf, u32 sl) {
    if (n < sl) return 0;
    for (u32 i = 0u; i < sl; i++)
        if (line[n - sl + i] != suf[i]) return 0;
    return 1;
}

__attribute__((noinline))
static u64 find_libsencore_base(void) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_sc[]   = "/libsencore.so";
    volatile struct bt_mic_data *d = DATA();
    u64 cached = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cached) return cached;

    long fd = sc3(56, -100, (long)s_maps, 0);
    if (fd < 0) return 0UL;

    u8 rbuf[512];
    char line[256];
    u32 ln = 0u; int over = 0;
    u64 sc_base = 0UL;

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
            if (!over && ends_with(line, ln, s_sc, (u32)(sizeof(s_sc) - 1u))) {
                line[ln] = 0;
                u64 lo = 0UL, hi = 0UL, foff = 1UL;
                const char *p = line, *ep = 0;
                if (parse_hex(p, &lo, &ep) && *ep == '-') {
                    p = ep + 1;
                    if (parse_hex(p, &hi, &ep) && *ep == ' ' &&
                        ep[1] == 'r' && ep[3] == 'x' && ep[4] == 'p' && ep[5] == ' ') {
                        p = ep + 6;
                        if (parse_hex(p, &foff, &ep) && foff == 0UL && hi > lo && (lo & 0xfffUL) == 0UL) {
                            const volatile u8 *eh = (const volatile u8 *)lo;
                            if (eh[0] == 0x7fu && eh[1] == 'E' && eh[2] == 'L' && eh[3] == 'F') {
                                sc_base = lo;
                                break;
                            }
                        }
                    }
                }
            }
            ln = 0u; over = 0;
        }
        if (sc_base) break;
    }
    (void)sc1(57, fd);
    if (sc_base) __atomic_store_n(&d->libsencore_base, sc_base, __ATOMIC_RELEASE);
    return sc_base;
}

static int resolve_sencore_dmm(dmm_alloc_t *out_al, dmm_free_t *out_fr) {
    static const char s_al[] = "_Z9dmm_allocjPj";
    static const char s_fr[] = "_Z8dmm_freej";
    u64 sc = find_libsencore_base();
    if (sc &&
        prologue_ok(sc, SENCORE_DMM_ALLOC, G_DMM_ALLOC, 8u) &&
        prologue_ok(sc, SENCORE_DMM_FREE,  G_DMM_FREE,  8u)) {
        *out_al = (dmm_alloc_t)(sc + SENCORE_DMM_ALLOC);
        *out_fr = (dmm_free_t) (sc + SENCORE_DMM_FREE);
        return 1;
    }
    dlsym_t dl = (H.base >= 0x10000ULL) ? APPFW_FN(dlsym_t, APPFW_DLSYM) : 0;
    if (!dl) return 0;
    *out_al = (dmm_alloc_t)dl(0, s_al);
    *out_fr = (dmm_free_t) dl(0, s_fr);
    return (*out_al && *out_fr) ? 1 : 0;
}

__attribute__((noinline))
static int bt_resolve_bsa_api(struct bt_bsa_api *api) {
    static const char s_dlopen[]  = "dlopen";
    static const char s_p1[]      = "/usr/lib/libbsa.so";
    static const char s_p2[]      = "/lib/libbsa.so";
    static const char s_p3[]      = "libbsa.so";

    static const char s_mgt_oi[]  = "BSA_MgtOpenInit";
    static const char s_mgt_o[]   = "BSA_MgtOpen";
    static const char s_mgt_ci[]  = "BSA_MgtCloseInit";
    static const char s_mgt_c[]   = "BSA_MgtClose";
    static const char s_dg_ei[]   = "BSA_DgEnableInit";
    static const char s_dg_e[]    = "BSA_DgEnable";
    static const char s_dg_di[]   = "BSA_DgDisableInit";
    static const char s_dg_d[]    = "BSA_DgDisable";
    static const char s_dg_li[]   = "BSA_DgListenInit";
    static const char s_dg_l[]    = "BSA_DgListen";
    static const char s_dg_ci[]   = "BSA_DgCloseInit";
    static const char s_dg_c[]    = "BSA_DgClose";
    static const char s_dg_si[]   = "BSA_DgShutdownInit";
    static const char s_dg_s[]    = "BSA_DgShutdown";
    static const char s_sec_ri[]  = "BSA_SecRemoveDeviceInit";
    static const char s_sec_r[]   = "BSA_SecRemoveDevice";
    static const char s_u_open[]  = "UIPC_Open";
    static const char s_u_read[]  = "UIPC_Read";
    static const char s_u_sbuf[]  = "UIPC_SendBuf";
    static const char s_u_close[] = "UIPC_Close";
    static const char s_u_ioctl[] = "UIPC_Ioctl";
    static const char s_g_get[]   = "GKI_getbuf";
    static const char s_g_free[]  = "GKI_freebuf";

    if (H.base < 0x10000ULL) return 0;
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    if (!dl) return 0;

    void *h = 0;
    if (!dl(0, s_mgt_o)) {
        dlopen_t fn_open = (dlopen_t)dl(0, s_dlopen);
        if (!fn_open) return 0;
        /* RTLD_NOW | RTLD_LOCAL = 2 on Linux AArch64 glibc */
        h = fn_open(s_p1, 2);
        if (!h) h = fn_open(s_p2, 2);
        if (!h) h = fn_open(s_p3, 2);
        if (!h) return 0;
    }

    api->mgt_open_init    = (bsa_mgt_open_init_fn)   dl(h, s_mgt_oi);
    api->mgt_open         = (bsa_mgt_open_fn)        dl(h, s_mgt_o);
    api->mgt_close_init   = (bsa_mgt_close_init_fn)  dl(h, s_mgt_ci);
    api->mgt_close        = (bsa_mgt_close_fn)       dl(h, s_mgt_c);
    api->dg_enable_init   = (bsa_dg_enable_init_fn)  dl(h, s_dg_ei);
    api->dg_enable        = (bsa_dg_enable_fn)       dl(h, s_dg_e);
    api->dg_disable_init  = (bsa_dg_disable_init_fn) dl(h, s_dg_di);
    api->dg_disable       = (bsa_dg_disable_fn)      dl(h, s_dg_d);
    api->dg_listen_init   = (bsa_dg_listen_init_fn)  dl(h, s_dg_li);
    api->dg_listen        = (bsa_dg_listen_fn)       dl(h, s_dg_l);
    api->dg_close_init    = (bsa_dg_close_init_fn)   dl(h, s_dg_ci);
    api->dg_close         = (bsa_dg_close_fn)        dl(h, s_dg_c);
    api->dg_shutdown_init = (bsa_dg_shutdown_init_fn)dl(h, s_dg_si);
    api->dg_shutdown      = (bsa_dg_shutdown_fn)     dl(h, s_dg_s);
    api->sec_remove_init  = (bsa_sec_remove_init_fn) dl(h, s_sec_ri);
    api->sec_remove       = (bsa_sec_remove_fn)      dl(h, s_sec_r);
    api->uipc_open        = (bsa_uipc_open_fn)       dl(h, s_u_open);
    api->uipc_read        = (bsa_uipc_read_fn)       dl(h, s_u_read);
    api->uipc_send_buf    = (bsa_uipc_send_buf_fn)   dl(h, s_u_sbuf);
    api->uipc_close       = (bsa_uipc_close_fn)      dl(h, s_u_close);
    api->uipc_ioctl       = (bsa_uipc_ioctl_fn)      dl(h, s_u_ioctl);
    api->gki_getbuf       = (bsa_gki_getbuf_fn)      dl(h, s_g_get);
    api->gki_freebuf      = (bsa_gki_freebuf_fn)     dl(h, s_g_free);

    if (!api->mgt_open_init || !api->mgt_open || !api->mgt_close_init || !api->mgt_close ||
        !api->dg_enable_init || !api->dg_enable || !api->dg_disable_init || !api->dg_disable ||
        !api->dg_listen_init || !api->dg_listen || !api->dg_close_init || !api->dg_close ||
        !api->dg_shutdown_init || !api->dg_shutdown || !api->sec_remove_init || !api->sec_remove ||
        !api->uipc_open || !api->uipc_read || !api->uipc_send_buf || !api->uipc_close ||
        !api->uipc_ioctl || !api->gki_getbuf || !api->gki_freebuf) {
        return 0;
    }
    return 1;
}

static int bt_avcam_acquire(struct bt_worker_io *io) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    /* Open /dev/mem WITHOUT O_SYNC so Normal WB mapping matches av-cam.bin coherently! */
    long fd = sc3(56, -100, (long)s_mem, 2 /* O_RDWR */);
    if (fd < 0) return 0;
    io->devmem_fd = fd;

    /* Map av-cam.bin page BTAB_MBOX_PAGE (0x46B000) containing struct btab_mailbox @ +0x0F00 (phys 0x40146BF00) */
    long m = sc6(222, 0, 4096L, 3 /* PROT_READ|PROT_WRITE */, 1 /* MAP_SHARED */,
                 fd, (long)(BTAB_AVCAM_PHYS_BASE + (u64)BTAB_MBOX_PAGE));
    if ((m & 0xfffL) != 0L || (u64)m >= 0xfffffffffffff000ULL) {
        (void)sc1(57, fd);
        io->devmem_fd = -1;
        return 0;
    }
    io->mbox_map_base = (u64)m;
    io->mbox_map_len  = 4096ULL;

    volatile struct btab_mailbox *mb = (volatile struct btab_mailbox *)((u64)m + (u64)BTAB_MBOX_PAGE_REL);
    if (__atomic_load_n(&mb->magic, __ATOMIC_ACQUIRE) != BTAB_MAGIC || mb->version != BTAB_VERSION) {
        /* avcam_bt_audio_c2_v1 not loaded — unmap cleanly and continue in monitor-only mode */
        (void)sc2(215, m, 4096L);
        (void)sc1(57, fd);
        io->mbox_map_base = 0ULL;
        io->mbox_map_len  = 0ULL;
        io->devmem_fd     = -1;
        return 0;
    }
    io->mbox = mb;

    /* Allocate 48 KB physical DMM ring for 8 x 0x1800-byte 48 kHz LPCM slots */
    if (!resolve_sencore_dmm(&io->fn_dmm_alloc, &io->fn_dmm_free)) {
        return 0;
    }
    u32 handle = 0u;
    u64 phys = io->fn_dmm_alloc(BTAB_RING_BYTES, &handle);
    if (!phys || (phys & 0xFFFULL) != 0ULL || phys < BT_RAM_LO || phys + BTAB_RING_BYTES > BT_RAM_HI) {
        if (phys) (void)io->fn_dmm_free(handle);
        return 0;
    }
    long rm = sc6(222, 0, (long)BTAB_RING_BYTES, 3 /* PROT_READ|PROT_WRITE */, 1 /* MAP_SHARED */,
                  fd, (long)phys);
    if ((rm & 0xfffL) != 0L || (u64)rm >= 0xfffffffffffff000ULL) {
        (void)io->fn_dmm_free(handle);
        return 0;
    }
    io->dmm_handle    = handle;
    io->ring_phys     = phys;
    io->ring_map_base = (u64)rm;
    io->ring_map_len  = BTAB_RING_BYTES;
    io->ring_va       = (volatile u8 *)(u64)rm;
    for (u32 i = 0u; i < BTAB_RING_BYTES; i++) io->ring_va[i] = 0u;

    /* Publish ring geometry (keeping bt_enable = 0 until phone connects & primes!) */
    io->avcam_wp = __atomic_load_n(&mb->bt_rp, __ATOMIC_ACQUIRE);
    __atomic_store_n(&mb->bt_enable,        0u,                  __ATOMIC_RELEASE);
    __atomic_store_n(&mb->bt_ring_phys,     io->ring_phys,       __ATOMIC_RELEASE);
    __atomic_store_n(&mb->bt_ring_bytes,    BTAB_RING_BYTES,     __ATOMIC_RELEASE);
    __atomic_store_n(&mb->bt_wp,            io->avcam_wp,        __ATOMIC_RELEASE);
    __atomic_store_n(&mb->bt_max_age_ticks, io->max_age_ticks,   __ATOMIC_RELEASE);
    __atomic_store_n(&mb->gain_q8,          BTAB_GAIN_0DB_Q8,    __ATOMIC_RELEASE);
    __atomic_store_n(&mb->ap_magic,         BTAB_AP_MAGIC,       __ATOMIC_RELEASE);
    __atomic_store_n(&mb->ap_flags,         0u,                  __ATOMIC_RELEASE);
    return 1;
}

static void bt_avcam_release(struct bt_worker_io *io) {
    if (io->mbox) {
        __atomic_store_n(&io->mbox->bt_enable, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&io->mbox->ap_flags,  0u, __ATOMIC_RELEASE);
        /* Let any in-flight SendLpcmPin disengage cleanly (32 ms slot cadence) before freeing DMM! */
        bt_sleep_ms(40u);
        __atomic_store_n(&io->mbox->bt_ring_phys,  0ULL, __ATOMIC_RELEASE);
        __atomic_store_n(&io->mbox->bt_ring_bytes, 0u,   __ATOMIC_RELEASE);
        io->mbox = 0;
    }
    if (io->ring_map_base) {
        (void)sc2(215, (long)io->ring_map_base, (long)io->ring_map_len);
        io->ring_map_base = 0ULL;
        io->ring_map_len  = 0ULL;
        io->ring_va       = 0;
    }
    if (io->ring_phys && io->fn_dmm_free) {
        (void)io->fn_dmm_free(io->dmm_handle);
        io->ring_phys  = 0ULL;
        io->dmm_handle = 0u;
    }
    if (io->mbox_map_base) {
        (void)sc2(215, (long)io->mbox_map_base, (long)io->mbox_map_len);
        io->mbox_map_base = 0ULL;
        io->mbox_map_len  = 0ULL;
    }
    if (io->devmem_fd >= 0) {
        (void)sc1(57, io->devmem_fd);
        io->devmem_fd = -1;
    }
}

void *bt_mic_worker_main(void *arg);

__attribute__((noinline))
static int spawn_bt_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (H.base < 0x10000ULL || H.e_worker == 0u) return 0;
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_create_t p_cr = (pt_create_t)dl(0, s_pcr);
    if (!p_cr) return 0;
    pt_attr_init_t    p_init = (pt_attr_init_t)dl(0, s_ainit);
    pt_attr_setint_t  p_det  = (pt_attr_setint_t)dl(0, s_adet);
    pt_attr_destroy_t p_dest = (pt_attr_destroy_t)dl(0, s_adest);
    void *(*entry)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0UL;
    u64 attr[16];
    int rc = -1;
    if (p_init && p_det && p_dest) {
        for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
        if (p_init(attr) == 0) {
            (void)p_det(attr, 1); /* PTHREAD_CREATE_DETACHED */
            rc = p_cr(&tid, (const void *)attr, entry, 0);
            (void)p_dest(attr);
        }
    }
    if (rc != 0) {
        rc = p_cr(&tid, 0, entry, 0);
        if (rc == 0) {
            pt_detach_tid_t p_dt = (pt_detach_tid_t)dl(0, s_pdet);
            if (p_dt) (void)p_dt(tid);
        }
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct bt_mic_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;
    u64 a  = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = lb;

    for (u32 i = 0u; i < BTM_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + BTM_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + BTM_LABELS[i].va_b);
        if ((cur_a != BTM_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != BTM_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[BTM_NLABELS];
    for (u32 i = 0u; i < BTM_NLABELS; i++) {
        int id = mk((void *)table, BTM_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2 /* O_RDWR */);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < BTM_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68 /* SYS_pwrite64 */, fd, (long)&v, 4, (long)(H.base + BTM_LABELS[i].va_a)) != 4 ||
            sc4(68 /* SYS_pwrite64 */, fd, (long)&v, 4, (long)(H.base + BTM_LABELS[i].va_b)) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(57, fd);
    d->label_id = ids[0];
    return rc;
}

static void ensure_labels(void) {
    volatile struct bt_mic_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 1u) return;
    u32 expected = 0u;
    if (__atomic_compare_exchange_n(&d->label, &expected, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 res = label_make();
        __atomic_store_n(&d->label, (res == 1u) ? 1u : res, __ATOMIC_RELEASE);
    }
}
#else
static int  bt_resolve_bsa_api(struct bt_bsa_api *api) { return bt_host_resolve_bsa(api); }
static int  bt_avcam_acquire(struct bt_worker_io *io)  { return bt_host_avcam_acquire(io); }
static void bt_avcam_release(struct bt_worker_io *io)  { bt_host_avcam_release(io); }
static int  spawn_bt_worker(void)                      { return bt_host_spawn_worker(); }
static void ensure_labels(void)                        { DATA()->label = 1u; }
#endif

/* =========================================================================
 * Broadcom BSA SPP RFCOMM Server & Stale-Bond Self-Heal Helpers
 * ========================================================================= */
static void bt_bsa_close_uipc(struct bt_worker_io *io) {
    if (io->uipc_open && io->bsa_loaded) {
        io->bsa.uipc_close(io->uipc_ch);
        io->uipc_open = 0;
        io->uipc_ch   = 0u;
    }
}

static int bt_bsa_start_listen(struct bt_worker_io *io) {
    static const char s_name[] = BT_MIC_SPP_SERVICE_NAME;
    if (!io->bsa_loaded || !io->dg_enabled) return 0;

    struct bsa_dg_listen ls;
    for (u32 i = 0u; i < (u32)sizeof(ls); i++) ((u8 *)&ls)[i] = 0u;
    (void)io->bsa.dg_listen_init(&ls);
    ls.service        = BSA_SPP_SERVICE_ID;
    ls.sec_mask       = BSA_SEC_AUTH_ENC;
    bt_copy_str(ls.service_name, (u32)sizeof(ls.service_name), s_name);
    ls.uuid.len       = 2u;
    ls.uuid.uu.uuid16 = BT_MIC_SPP_UUID16;

    if (io->bsa.dg_listen(&ls) != BSA_SUCCESS) {
        return 0;
    }
    io->listen_handle = ls.handle;
    io->dg_listening  = 1;
    return 1;
}

static void bt_bsa_stop_listen(struct bt_worker_io *io) {
    if (!io->bsa_loaded) return;
    bt_bsa_close_uipc(io);
    if (io->spp_open) {
        struct bsa_dg_close cl;
        (void)io->bsa.dg_close_init(&cl);
        cl.handle = io->conn_handle;
        (void)io->bsa.dg_close(&cl);
        io->spp_open    = 0;
        io->conn_handle = 0u;
    }
    if (io->dg_listening) {
        struct bsa_dg_shutdown sd;
        (void)io->bsa.dg_shutdown_init(&sd);
        sd.handle = io->listen_handle;
        (void)io->bsa.dg_shutdown(&sd);
        io->dg_listening  = 0;
        io->listen_handle = 0u;
    }
}

static int bt_bsa_connect_and_listen(struct bt_worker_io *io) {
    static const char s_uipc_path[] = BSA_UIPC_PATH_DEFAULT;
    volatile struct bt_mic_data *d = DATA();

    if (!io->bsa_loaded) {
        if (!bt_resolve_bsa_api(&io->bsa)) {
            d->bsa_ready = 0u;
            return 0;
        }
        io->bsa_loaded = 1;
        __atomic_store_n(&d->bsa_gki_freebuf_ptr, (u64)io->bsa.gki_freebuf, __ATOMIC_RELEASE);
    }

    if (!io->mgt_open) {
        struct bsa_mgt_open mo;
        for (u32 i = 0u; i < (u32)sizeof(mo); i++) ((u8 *)&mo)[i] = 0u;
        (void)io->bsa.mgt_open_init(&mo);
        bt_copy_str(mo.uipc_path, (u32)sizeof(mo.uipc_path), s_uipc_path);
        mo.callback = bt_bsa_mgt_cb;
        bsa_status_t st = io->bsa.mgt_open(&mo);
        if (st == BSA_SUCCESS) {
            io->mgt_open  = 1;
            io->mgt_owned = 1;
            d->mgt_owned  = 1u;
        } else if (st == BSA_ERR_ALREADY_CONNECTED) {
            /* Reuse existing Sony MGT session cleanly — NEVER close Sony's shared session! */
            io->mgt_open  = 1;
            io->mgt_owned = 0;
            d->mgt_owned  = 0u;
        } else {
            return 0;
        }
    }

    if (!io->dg_enabled) {
        struct bsa_dg_enable en;
        (void)io->bsa.dg_enable_init(&en);
        en.p_cback = bt_bsa_dg_cb;
        if (io->bsa.dg_enable(&en) != BSA_SUCCESS) {
            return 0;
        }
        io->dg_enabled = 1;
    }

    if (!io->dg_listening) {
        if (!bt_bsa_start_listen(io)) {
            return 0;
        }
    }
    d->bsa_ready = 1u;
    return 1;
}

static void bt_bsa_teardown_all(struct bt_worker_io *io) {
    volatile struct bt_mic_data *d = DATA();
    bt_bsa_stop_listen(io);
    if (io->bsa_loaded) {
        if (io->dg_enabled) {
            struct bsa_dg_disable dis;
            (void)io->bsa.dg_disable_init(&dis);
            (void)io->bsa.dg_disable(&dis);
            io->dg_enabled = 0;
        }
        if (io->mgt_open && io->mgt_owned) {
            struct bsa_mgt_close mc;
            (void)io->bsa.mgt_close_init(&mc);
            (void)io->bsa.mgt_close(&mc);
        }
        io->mgt_open  = 0;
        io->mgt_owned = 0;
    }
    d->bsa_ready     = 0u;
    d->spp_connected = 0u;
    __atomic_store_n(&d->bsa_gki_freebuf_ptr, 0ULL, __ATOMIC_RELEASE);
}

static int bt_bsa_do_sec_remove_device(struct bt_worker_io *io, const u8 bd_addr[6]) {
    if (!io->bsa_loaded || !io->mgt_open || !bd_addr) return 0;
    struct bsa_sec_remove_dev rem;
    (void)io->bsa.sec_remove_init(&rem);
    for (u32 i = 0u; i < 6u; i++) rem.bd_addr[i] = bd_addr[i];
    return (io->bsa.sec_remove(&rem) == BSA_SUCCESS) ? 1 : 0;
}

/*
 * Send 12-byte BTA1 downlink ack over Broadcom UIPC DG channel using GKI_getbuf + UIPC_SendBuf!
 * (Binary-proven: UIPC_Send rejects DG channels 0x0B..0x11!)
 */
static void bt_bsa_send_ack(struct bt_worker_io *io, const btm_receiver_t *rx) {
    volatile struct bt_mic_data *d = DATA();
    if (!io->uipc_open || !io->bsa_loaded) return;

    btm_ack_t ack;
    u8 wire[BTA_ACK_BYTES];
    btm_receiver_build_ack(rx, &ack);
    if (btm_encode_ack(&ack, wire) != (btm_i32)BTA_ACK_BYTES) return;

    struct bsa_bt_hdr *pkt = (struct bsa_bt_hdr *)io->bsa.gki_getbuf(
        (bsa_u16)(sizeof(struct bsa_bt_hdr) + BTA_ACK_BYTES));
    if (!pkt) {
        d->bsa_ack_drops++;
        return;
    }
    pkt->event          = 0u;
    pkt->len            = BTA_ACK_BYTES;
    pkt->offset         = 0u;
    pkt->layer_specific = 0u;
    u8 *body = (u8 *)pkt + sizeof(struct bsa_bt_hdr);
    for (u32 i = 0u; i < BTA_ACK_BYTES; i++) body[i] = wire[i];

    bsa_u8 ok = io->bsa.uipc_send_buf(io->uipc_ch, pkt);
    if (ok != 0u) {
        d->bsa_acks_sent++;
    } else {
        if (pkt->layer_specific == 0u) {
            (void)io->bsa.uipc_ioctl(io->uipc_ch, BSA_UIPC_REQ_TX_READY, 0);
        }
        io->bsa.gki_freebuf(pkt);
        d->bsa_ack_drops++;
    }
}

static void bt_execute_fsm_action(struct bt_worker_io *io, struct bt_mic_scratch *sc,
                                  u32 act, u32 now_ms) {
    static const char s_healed[] = "BT MIC * BOND HEALED";
    volatile struct bt_mic_data *d = DATA();

    if (act == BTM_ACT_SEC_REMOVE_DEVICE) {
        /* Disarm av-cam.bin immediately while healing */
        if (io->mbox) __atomic_store_n(&io->mbox->bt_enable, 0u, __ATOMIC_RELEASE);
        bt_bsa_stop_listen(io);
        const u8 *addr = sc->rx.fsm.has_peer_addr ? sc->rx.fsm.peer_bd_addr
                       : (io->has_last_peer ? io->last_peer_addr : 0);
        int ok = addr ? bt_bsa_do_sec_remove_device(io, addr) : 0;
        u32 next_act = btm_fsm_step(&sc->rx.fsm,
                                    ok ? BTM_EV_SEC_REMOVE_DONE : BTM_EV_SEC_REMOVE_FAIL,
                                    now_ms, 0);
        if (ok) {
            d->heals_total = sc->rx.fsm.stale_bonds_healed_total;
            bt_emit_toast(s_healed, UX_PRIO_INFO, UX_ACCENT_TEAL);
        }
        if (next_act == BTM_ACT_DG_REOPEN_LISTEN || next_act == BTM_ACT_DG_ENABLE_LISTEN) {
            (void)bt_bsa_start_listen(io);
        }
    } else if (act == BTM_ACT_DG_REOPEN_LISTEN || act == BTM_ACT_DG_ENABLE_LISTEN) {
        if (io->mbox) __atomic_store_n(&io->mbox->bt_enable, 0u, __ATOMIC_RELEASE);
        bt_bsa_stop_listen(io);
        (void)bt_bsa_start_listen(io);
    } else if (act == BTM_ACT_DG_CLOSE_DISABLE) {
        if (io->mbox) __atomic_store_n(&io->mbox->bt_enable, 0u, __ATOMIC_RELEASE);
        bt_bsa_stop_listen(io);
    }
}

static void bt_publish_hud_telemetry(struct bt_worker_io *io, const struct bt_mic_scratch *sc,
                                     u32 mode) {
    volatile struct bt_mic_data *d = DATA();
    volatile struct btmc_hud_telemetry *h = &d->hud;

    u32 st = BTMC_STATE_OFF;
    if (mode != BT_MODE_OFF) {
        if (sc->rx.fsm.state == BTM_FSM_STALE_PAIR_DETECTED ||
            sc->rx.fsm.state == BTM_FSM_BSA_SEC_REMOVE_DEV) {
            st = BTMC_STATE_HEALING;
        } else if (io->spp_open) {
            st = BTMC_STATE_STREAMING;
        } else if (io->bsa_loaded) {
            st = BTMC_STATE_LISTENING;
        } else {
            st = BTMC_STATE_ERROR;
        }
    }

    u32 fl = 0u;
    if (io->spp_open) fl |= (1u << 0);
    if (sc->rx.last_slot.clipping) fl |= (1u << 1);
    if ((sc->rx.last_rx_flags & BTM_FLAG_MUTED) != 0u) fl |= (1u << 2);
    if ((sc->rx.last_rx_flags & BTM_FLAG_IMA_ADPCM) != 0u) fl |= (1u << 3);
    if (io->mbox && __atomic_load_n(&io->mbox->bt_enable, __ATOMIC_ACQUIRE) == 1u) fl |= (1u << 4);
    if (sc->rx.fsm.stale_bonds_healed_total > 0u) fl |= (1u << 5);

    u32 av_inj = io->mbox ? __atomic_load_n(&io->mbox->slots_injected, __ATOMIC_RELAXED) : 0u;
    d->slots_injected = av_inj;
    d->heals_total    = sc->rx.fsm.stale_bonds_healed_total;
    d->rx_frames      = sc->rx.rx_frames_decoded;
    d->underruns      = (u32)sc->rx.ring.underrun_count +
                        (io->mbox ? __atomic_load_n(&io->mbox->slots_underrun, __ATOMIC_RELAXED) : 0u);
    d->peak_dbfs_abs  = (u32)sc->rx.last_slot.peak_dbfs_abs;

    h->version        = BTMC_HUD_VERSION;
    h->state          = st;
    h->mode           = mode;
    h->gain_db        = bt_mode_to_gain_db(mode);
    h->peak_q15       = (u32)sc->rx.last_slot.peak_q15;
    h->peak_dbfs_q8   = (btab_i32)sc->rx.last_slot.peak_dbfs_q8;
    h->peak_dbfs_abs  = (u32)sc->rx.last_slot.peak_dbfs_abs;
    h->buffer_fill_ms = (u32)btm_ring_fill_ms(&sc->rx.ring);
    h->flags          = fl;
    h->underrun_count = d->underruns;
    h->heals_total    = d->heals_total;
    h->slots_injected = av_inj;
    h->has_peer_addr  = (u8)(sc->rx.fsm.has_peer_addr ? 1u : (io->has_last_peer ? 1u : 0u));
    if (sc->rx.fsm.has_peer_addr) {
        for (u32 i = 0u; i < 6u; i++) h->peer_bd_addr[i] = sc->rx.fsm.peer_bd_addr[i];
    } else if (io->has_last_peer) {
        for (u32 i = 0u; i < 6u; i++) h->peer_bd_addr[i] = io->last_peer_addr[i];
    }
    u32 nseq = h->seq + 1u;
    if (nseq == 0u) nseq = 1u;
    h->seq = nseq;
    __atomic_store_n(&h->magic, BTMC_HUD_MAGIC, __ATOMIC_RELEASE);
}

/* =========================================================================
 * Single Deterministic Worker Step (100% shared between Target & HOST_TEST!)
 * Returns 1 to continue looping, 0 when mode == OFF or shutdown == 1.
 * ========================================================================= */
__attribute__((used, noinline))
static int bt_mic_worker_step(struct bt_worker_io *io, struct bt_mic_scratch *sc) {
    static const char s_conn[]    = "BT MIC * CONNECTED";
    static const char s_disc[]    = "BT MIC * FALLBACK STOCK";
    static const char s_healing[] = "BT MIC * HEALING STALE BOND";

    volatile struct bt_mic_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode == BT_MODE_OFF || mode >= BTMC_NROWS) return 0;

    u32 now_ms = bt_now_ms();

    /* 1. Ensure BSA MGT + DG Listen are online (respecting FSM RE_LISTEN settle window!) */
    if (!io->dg_listening && !io->spp_open &&
        (sc->rx.fsm.state == BTM_FSM_IDLE || sc->rx.fsm.state == BTM_FSM_LISTENING)) {
        if (now_ms >= io->bsa_retry_after_ms) {
            if (bt_bsa_connect_and_listen(io)) {
                io->bsa_retry_backoff_ms = 500u;
                (void)btm_fsm_step(&sc->rx.fsm, BTM_EV_START, now_ms, 0);
            } else {
                if (io->bsa_retry_backoff_ms == 0u) io->bsa_retry_backoff_ms = 500u;
                io->bsa_retry_after_ms = now_ms + io->bsa_retry_backoff_ms;
                if (io->bsa_retry_backoff_ms < 4000u) io->bsa_retry_backoff_ms <<= 1;
            }
        }
    }

    /* 2. Handle MGT server disconnect (e.g. Bluetooth toggled in Sony menu) */
    u32 mdisc = __atomic_load_n(&d->mgt_disc_seq, __ATOMIC_ACQUIRE);
    if (mdisc != d->mgt_disc_seen) {
        d->mgt_disc_seen = mdisc;
        if (io->mbox) __atomic_store_n(&io->mbox->bt_enable, 0u, __ATOMIC_RELEASE);
        bt_bsa_teardown_all(io);
        io->bsa_retry_after_ms = now_ms + 500u;
    }

    /* 3. Handle explicit user "Force Unpair & Heal" request (Row 4) */
    u32 fh = __atomic_load_n(&d->force_heal_seq, __ATOMIC_ACQUIRE);
    if (fh != io->last_force_heal_seen) {
        io->last_force_heal_seen = fh;
        if (io->bsa_loaded && io->mgt_open) {
            const u8 *peer = sc->rx.fsm.has_peer_addr ? sc->rx.fsm.peer_bd_addr
                           : (io->has_last_peer ? io->last_peer_addr : 0);
            if (peer) {
                /* Force immediate stale-bond heal even during cooldown */
                sc->rx.fsm.consecutive_heals = 0u;
                sc->rx.fsm.last_heal_ms = 0u;
                u32 act = btm_fsm_step(&sc->rx.fsm, BTM_EV_REBIND_REQ, now_ms, peer);
                bt_execute_fsm_action(io, sc, act, now_ms);
            } else {
                /* No peer yet -> cleanly recycle SPP listen socket */
                bt_execute_fsm_action(io, sc, BTM_ACT_DG_REOPEN_LISTEN, now_ms);
            }
        }
    }

    /* 4. Handle incoming BSA_DG_OPEN_EVT (phone connected or auth/bond failure!) */
    u32 dgo = __atomic_load_n(&d->dg_open_seq, __ATOMIC_ACQUIRE);
    if (dgo != d->dg_open_seen) {
        d->dg_open_seen = dgo;
        u16 status = d->pending_dg_status;
        u16 handle = d->pending_dg_handle;
        u8  ch     = d->pending_dg_uipc_ch;
        u8  bd[6];
        for (u32 i = 0u; i < 6u; i++) {
            bd[i] = d->pending_dg_bd_addr[i];
            io->last_peer_addr[i] = bd[i];
        }
        io->has_last_peer = 1;

        if (status == BSA_SUCCESS && ch >= BSA_UIPC_CH_DG_FIRST && ch <= BSA_UIPC_CH_DG_LAST) {
            bt_bsa_close_uipc(io);
            __atomic_store_n(&d->uipc_closed_flag, 0u, __ATOMIC_RELEASE);
            if (io->bsa.uipc_open(ch, bt_bsa_uipc_cb) != 0u) {
                io->uipc_open   = 1;
                io->uipc_ch     = ch;
                io->spp_open    = 1;
                io->conn_handle = handle;
                io->last_ack_ms = now_ms;
                d->spp_connected = 1u;
                (void)io->bsa.uipc_ioctl(ch, BSA_UIPC_REQ_RX_READY, 0);
                btm_parser_init(&sc->rx.parser);
                btm_ring_reset(&sc->rx.ring);
                if (io->mbox) {
                    io->avcam_wp = __atomic_load_n(&io->mbox->bt_rp, __ATOMIC_ACQUIRE);
                    __atomic_store_n(&io->mbox->bt_wp, io->avcam_wp, __ATOMIC_RELEASE);
                }
                (void)btm_fsm_step(&sc->rx.fsm, BTM_EV_SPP_OPEN, now_ms, bd);
                bt_emit_toast(s_conn, UX_PRIO_INFO, UX_ACCENT_TEAL);
            }
        } else {
            /* Non-zero status on DG_OPEN_EVT -> stale bond / auth failure -> auto-heal! */
            bt_emit_toast(s_healing, UX_PRIO_WARN, UX_ACCENT_GOLD);
            u32 act = btm_fsm_step(&sc->rx.fsm, BTM_EV_AUTH_FAIL, now_ms, bd);
            bt_execute_fsm_action(io, sc, act, now_ms);
        }
    }

    /* 5. Handle BSA_DG_CLOSE_EVT or UIPC_CLOSE_EVT -> instant zero-glitch fallback to stock mic! */
    u32 dgc = __atomic_load_n(&d->dg_close_seq, __ATOMIC_ACQUIRE);
    u32 ucl = __atomic_exchange_n(&d->uipc_closed_flag, 0u, __ATOMIC_ACQ_REL);
    if (dgc != d->dg_close_seen || ucl != 0u) {
        d->dg_close_seen = dgc;
        if (io->mbox) __atomic_store_n(&io->mbox->bt_enable, 0u, __ATOMIC_RELEASE);
        bt_bsa_close_uipc(io);
        if (io->spp_open) {
            io->spp_open    = 0;
            io->conn_handle = 0u;
            d->spp_connected = 0u;
            bt_emit_toast(s_disc, UX_PRIO_INFO, UX_ACCENT_SLATE);
            u32 act = btm_fsm_step(&sc->rx.fsm, BTM_EV_SPP_CLOSE, now_ms, 0);
            bt_execute_fsm_action(io, sc, act, now_ms);
        }
    }

    /* 6. Drain UIPC RFCOMM RX stream -> BTM1 parser -> IMA-ADPCM/PCM16 -> 48 kHz jitter ring */
    if (io->uipc_open && io->bsa_loaded) {
        u16 msg_evt = 0u;
        u32 total_rx = 0u;
        for (u32 iter = 0u; iter < 16u; iter++) {
            bsa_u32 got = io->bsa.uipc_read(io->uipc_ch, &msg_evt, sc->uipc_rx_buf, 1024u);
            if (got == 0u) {
                (void)io->bsa.uipc_ioctl(io->uipc_ch, BSA_UIPC_REQ_RX_READY, 0);
                break;
            }
            total_rx += (u32)got;
            u32 fsm_act = BTM_ACT_NONE;
            (void)btm_receiver_ingest(&sc->rx, sc->uipc_rx_buf, (u32)got, now_ms, &fsm_act);
            if (fsm_act != BTM_ACT_NONE) {
                bt_execute_fsm_action(io, sc, fsm_act, now_ms);
                break;
            }
        }
        (void)total_rx;
    }

    /* 7. Periodic FSM tick (handles 3000 ms stream-timeout & backoff retry!) */
    {
        u32 act = btm_fsm_step(&sc->rx.fsm, BTM_EV_TICK, now_ms, 0);
        if (act != BTM_ACT_NONE) {
            bt_execute_fsm_action(io, sc, act, now_ms);
        }
    }

    /* 8. Bridge live 48 kHz LPCM 0x1800-B slots into av-cam.bin 48 KB DMM ring + BTAB mailbox! */
    if (io->mbox && io->ring_va) {
        u32 gain_q8 = bt_mode_to_gain_q8(mode);
        __atomic_store_n(&io->mbox->gain_q8, gain_q8, __ATOMIC_RELEASE);

        if (io->spp_open && sc->rx.fsm.state == BTM_FSM_STREAMING) {
            /* Mark primed once at least 1 full 32 ms slot (1536 frames) is buffered */
            if (!sc->rx.ring.primed && btm_ring_avail_frames(&sc->rx.ring) >= BTAB_SLOT_FRAMES) {
                sc->rx.ring.primed = 1u;
            }
            if (sc->rx.ring.primed) {
                /* Drain up to 4 slots per step while DMM ring has free capacity */
                for (u32 s = 0u; s < 4u; s++) {
                    if (btm_ring_avail_frames(&sc->rx.ring) < BTAB_SLOT_FRAMES) break;
                    u32 rp = __atomic_load_n(&io->mbox->bt_rp, __ATOMIC_ACQUIRE);
                    u32 queued = (u32)(io->avcam_wp - rp);
                    if (queued > BTAB_RING_BYTES) {
                        /* av-cam snapped rp; resync cleanly */
                        io->avcam_wp = rp;
                        queued = 0u;
                    }
                    if (queued + BTAB_SLOT_BYTES > BTAB_RING_BYTES) break;

                    btm_slot_telemetry_t telem;
                    (void)btm_receiver_pull_lpcm_slot(&sc->rx, sc->slot_pcm, BTAB_SLOT_FRAMES, &telem);

                    u32 ring_off = io->avcam_wp % BTAB_RING_BYTES;
                    bt_copy_bytes(io->ring_va + ring_off, (const u8 *)sc->slot_pcm, BTAB_SLOT_BYTES);
                    __atomic_thread_fence(__ATOMIC_RELEASE);
                    io->avcam_wp += BTAB_SLOT_BYTES;
                    __atomic_store_n(&io->mbox->bt_wp, io->avcam_wp, __ATOMIC_RELEASE);
                    d->slots_pushed++;
                }

                /* Refresh cntvct_el0 heartbeat (< 250 ms budget) and arm bt_enable = 1! */
                u32 ap_fl = BTAB_APF_CONNECTED;
                if ((sc->rx.last_rx_flags & BTM_FLAG_MUTED) != 0u) ap_fl |= BTAB_APF_MUTED;
                if ((sc->rx.last_rx_flags & BTM_FLAG_IMA_ADPCM) != 0u) ap_fl |= BTAB_APF_ADPCM;
                __atomic_store_n(&io->mbox->ap_flags,         ap_fl,             __ATOMIC_RELEASE);
                __atomic_store_n(&io->mbox->bt_heartbeat_cnt, bt_read_cntvct(),  __ATOMIC_RELEASE);
                __atomic_store_n(&io->mbox->bt_enable,        1u,                __ATOMIC_RELEASE);
            } else {
                __atomic_store_n(&io->mbox->bt_enable, 0u, __ATOMIC_RELEASE);
            }
        } else {
            /* Not streaming -> disarm bt_enable so av-cam.bin runs 100% stock mic! */
            u32 ap_fl = (sc->rx.fsm.state == BTM_FSM_STALE_PAIR_DETECTED ||
                         sc->rx.fsm.state == BTM_FSM_BSA_SEC_REMOVE_DEV) ? BTAB_APF_HEALING : 0u;
            __atomic_store_n(&io->mbox->ap_flags,  ap_fl, __ATOMIC_RELEASE);
            __atomic_store_n(&io->mbox->bt_enable, 0u,    __ATOMIC_RELEASE);
        }
    }

    /* 9. Send 12-byte BTA1 downlink ack every 100 ms while connected */
    if (io->uipc_open && (u32)(now_ms - io->last_ack_ms) >= BT_ACK_INTERVAL_MS) {
        io->last_ack_ms = now_ms;
        bt_bsa_send_ack(io, &sc->rx);
        sc->rx.fsm.stale_bond_healed_flag = 0u;
    }

    /* 10. Publish lock-free Cinema HUD telemetry ('BTMC' @ H.data + 0x0200) */
    bt_publish_hud_telemetry(io, sc, mode);

    bt_sleep_ms(io->spp_open ? 4u : 20u);
    return 1;
}

/* =========================================================================
 * Lazy Background Worker Thread (0 DMM & 0 scratch while Off or after L38!)
 * ========================================================================= */
__attribute__((used, noinline))
void *bt_mic_worker_main(void *arg) {
    (void)arg;
    volatile struct bt_mic_data *d = DATA();
    __atomic_store_n(&d->worker_state, BT_WORKER_RUNNING, __ATOMIC_RELEASE);

    struct bt_mic_scratch *sc = bt_alloc_scratch();
    if (!sc) {
        d->err = 8u;
        d->worker_exits++;
        __atomic_store_n(&d->worker_state, BT_WORKER_STOPPED, __ATOMIC_RELEASE);
        return (void *)0;
    }

    btm_receiver_init(&sc->rx, BTM_DEFAULT_TARGET_FRAMES);

    struct bt_worker_io io;
    for (u32 i = 0u; i < (u32)sizeof(io); i++) ((u8 *)&io)[i] = 0u;
    io.devmem_fd            = -1;
    {
        u32 fh_cur = __atomic_load_n(&d->force_heal_seq, __ATOMIC_ACQUIRE);
        io.last_force_heal_seen = (__atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == BT_MODE_FORCE_HEAL && fh_cur > 0u)
                                ? (fh_cur - 1u) : fh_cur;
    }
    io.cntfrq_hz            = bt_read_cntfrq();
    io.max_age_ticks        = (io.cntfrq_hz > 0ULL) ? (io.cntfrq_hz / 4ULL) : 15625000ULL;

    /* Link av-cam.bin BTAB v1 mailbox + 48 KB DMM ring if avcam_bt_audio_c2_v1 is loaded */
    d->avcam_linked = bt_avcam_acquire(&io) ? 1u : 0u;

    while (bt_mic_worker_step(&io, sc)) {
        /* runs until mode == OFF or L38 shutdown == 1 */
    }

    /* Clean zero-glitch teardown: disarm av-cam.bin -> close BSA/UIPC -> free DMM -> unmap scratch */
    bt_bsa_teardown_all(&io);
    bt_avcam_release(&io);
    d->avcam_linked = 0u;

    /* Reset HUD telemetry cleanly to Off */
    bt_publish_hud_telemetry(&io, sc, BT_MODE_OFF);

    bt_free_scratch(sc);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, BT_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

static void ensure_worker_started(volatile struct bt_mic_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    u32 expected = BT_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &expected, BT_WORKER_STARTING,
                                    0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (spawn_bt_worker()) {
            d->worker_spawns++;
        } else {
            __atomic_store_n(&d->worker_state, BT_WORKER_STOPPED, __ATOMIC_RELEASE);
        }
    }
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (bt_avail pinned @ +0x40 for leaf+0xa8 discovery!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#else
__attribute__((used))
#endif
u32 bt_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED / AVAILABLE in both Stills & Movie */
}

u32 bt_cond(void) {
    ensure_labels();
    return 1u;
}

/* 100% Lock-Free get() (0 syscalls, 0 bl, 0 blr — audited by Capstone!) */
u32 bt_get(void) {
    volatile struct bt_mic_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= BTMC_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < BTMC_NROWS) ? m : 0u;
}

void bt_set(u32 raw_val) {
    volatile struct bt_mic_data *d = DATA();
    ensure_labels();
    if (raw_val < BTMC_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

u32 bt_commit(u32 alias) {
    static const char toast_msgs[BTMC_NROWS][32] = {
        "BT MIC * OFF (STOCK MIC)",
        "BT MIC * ON (AUTO-HEAL)",
        "BT MIC * +6DB BOOST",
        "BT MIC * +12DB BOOST",
        "BT MIC * FORCE UNPAIR & HEAL",
    };
    static const u8 toast_acc[BTMC_NROWS] = {
        UX_ACCENT_SLATE,
        UX_ACCENT_TEAL,
        UX_ACCENT_CYAN,
        UX_ACCENT_GOLD,
        UX_ACCENT_GOLD,
    };

    volatile struct bt_mic_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < BTMC_NROWS; i++) {
        if (BTM_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= BTMC_NROWS && st >= 1u && st <= BTMC_NROWS) {
        idx = st - 1u;
    }
    if (idx >= BTMC_NROWS) return 0u;

    d->last = idx;
    __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);

    if (idx == BT_MODE_FORCE_HEAL) {
        u32 fh = __atomic_load_n(&d->force_heal_seq, __ATOMIC_RELAXED) + 1u;
        __atomic_store_n(&d->force_heal_seq, fh, __ATOMIC_RELEASE);
    }
    if (idx != BT_MODE_OFF) {
        ensure_worker_started(d);
    }

    bt_emit_toast(toast_msgs[idx], UX_PRIO_ACTION, (u32)toast_acc[idx]);
    return 1u;
}
