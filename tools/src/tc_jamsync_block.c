/*
 * tc_jamsync_block.c — Wave 43 Track 2: Dual-Mode Studio Timecode Jam-Sync
 *                      (`tc_jamsync_c2_v1`, opt-in `--tc-jamsync`, Tab 0 G04 #15)
 *                      Freestanding AArch64 PIC Module (Levels 36 / 37 / 38)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Collisions, 0 Live-Leaf Leaks, 0 RX Caves):
 *   - Donor Leaf : didx = 0x026C, LEAF_VA = 0x05AE6C58, grp = 611, sid = 0x06DB,
 *                  en9 = 0 -> 1, scr = (0x02E1, 0x04B7), cond = 0x01BF20E0,
 *                  sub_link = 0x0B81, 0 Tab 0..7 refs, 2 dead parents (vis4c==0 && vis4e==0).
 *   - Orphan Rows: 6 exclusive sole-owned rows from dead leaf 0x05F7 r[12..17]
 *                  @ 0x05A09C58..0x05A0A0A7 (aliases 5213..5218, RB-tree 1513 -> 611).
 *   - NATV / UX  : NATV_SRC_TC_JAM = 57u (defined in natv_card_bus.h).
 *   - TC IPCs    : Disassembly-verified Ver. 2.01 appFw.so OSAL BB 0x200D/0x0400..0x0404
 *                  (0x034C8598 tcmode, 0x034C8558 run, 0x034C8518 dfmode, 0x034C8498 preset)
 *                  — 100% volatile CP RAM IPC, 0 NVRAM writes, fail-closed rec_status==0 guard!
 *   - Confirm    : Verified Ver. 2.01 speaker sync beep 0x034C7D98 (BEEP_ID_RECSTART=5, 0 NVRAM).
 *   - Peer Sync  : Lock-free discovery of digital_slate_c2_v1 (0x05AE6598 +0xA8, magic 'SLAT').
 *   - Safety     : 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD, 0 NVRAM, 0 NAND, 0 /tmp/,
 *                  0 paid Sony licenses, 0 R_AARCH64_ABS64/RELATIVE, macOS Mach-O clean!
 */
#include "tc_jamsync_core.h"
#include "natv_card_bus.h"
#include "ux_toast_bus.h"
#include "bt_audio_bridge_abi.h"
#include "wave24_frontier_peer.h"

typedef tcj_u8  u8;
typedef tcj_u16 u16;
typedef tcj_i16 i16;
typedef tcj_u32 u32;
typedef tcj_i32 i32;
typedef tcj_u64 u64;
typedef tcj_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

/* Verified Ver. 2.01 appFw.so TimeCode BB IPC signatures (0 NVRAM, volatile CP 0x200D!) */
struct tcj_ipc_preset_in {
    u32 hh; /* byte 0 @ +0x28 in 0x034EED20 (0..23) */
    u32 mm; /* byte 1 @ +0x29 in 0x034EED20 (0..59) */
    u32 ss; /* byte 2 @ +0x2A in 0x034EED20 (0..59) */
    u32 ff; /* byte 3 @ +0x2B in 0x034EED20 (0..29) */
};
_Static_assert(sizeof(struct tcj_ipc_preset_in) == 16u, "tcj_ipc_preset_in must be 16 B");

struct tcj_ipc_beep_in {
    u32 beep_id; /* 5u = BEEP_ID_RECSTART */
    u32 arg1;    /* 1u */
    u8  flag;    /* 1u */
    u8  pad[3];
};
_Static_assert(sizeof(struct tcj_ipc_beep_in) == 12u, "tcj_ipc_beep_in must be 12 B");

typedef void (*tcj_ipc_preset_fn_t)(const struct tcj_ipc_preset_in *in, u32 *out_err);
typedef void (*tcj_ipc_u32_fn_t)(const u32 *in_val, u32 *out_err);
typedef void (*tcj_ipc_beep_fn_t)(const struct tcj_ipc_beep_in *in, u32 *out_err);

struct tcj_label_slot {
    u32  va_a, va_b, exp_a, exp_b;
    char text[32];
};

#ifndef HOST_TEST
#include "tc_jamsync_pool.h"
#else
#ifndef TCJ_NLABELS
#define TCJ_NLABELS   9u
#define TCJ_LEAF_SID  0x06DBu
static const u32 TCJ_ALIASES[TCJ_NROWS] = {
    5213u, 5214u, 5215u, 5216u, 5217u, 5218u, 5219u, 5220u
};
#endif
#endif

#define TCJ_WORKER_STOPPED    0u
#define TCJ_WORKER_STARTING   1u
#define TCJ_WORKER_RUNNING    2u

#define TCJ_BEEP_ID_CONFIRM   5u    /* BEEP_ID_RECSTART @ 0x034C7D98 */
#define TCJ_RAM_LO            0x400000000ULL
#define TCJ_RAM_HI            0x500000000ULL

/* Offset of card_snap.tc_hh inside digital_slate_c2_v1's struct slate_data (0xA0 + 0x54) */
#define TCJ_SLATE_INITED_OFF  0x24u
#define TCJ_SLATE_SNAP_TC_OFF 0xF4u

/* Linux AArch64 syscall numbers */
#define TCJ_AT_FDCWD          (-100L)
#define TCJ_O_RDONLY          0L
#define TCJ_O_RDWR            2L
#define TCJ_O_NONBLOCK        0x0800L
#define TCJ_O_SYNC            0x101000L
#define TCJ_NR_IOCTL          29L
#define TCJ_NR_OPENAT         56L
#define TCJ_NR_CLOSE          57L
#define TCJ_NR_READ           63L
#define TCJ_NR_PWRITE64       68L
#define TCJ_NR_NANOSLEEP      101L
#define TCJ_NR_CLOCK_GETTIME  113L
#define TCJ_NR_SOCKET         198L
#define TCJ_NR_BIND           200L
#define TCJ_NR_SENDTO         206L
#define TCJ_NR_RECVFROM       207L
#define TCJ_NR_SETSOCKOPT     208L
#define TCJ_NR_MUNMAP         215L
#define TCJ_NR_MMAP           222L

#define TCJ_CLOCK_REALTIME    0L
#define TCJ_CLOCK_MONOTONIC   1L
#define TCJ_AF_INET           2
#define TCJ_SOCK_DGRAM        2
#define TCJ_SOCK_NONBLOCK     04000
#define TCJ_SOCK_CLOEXEC      02000000
#define TCJ_SOL_SOCKET        1
#define TCJ_SO_REUSEADDR      2
#define TCJ_SO_BROADCAST      6

/* Error status codes */
#define TCJ_ERR_OK            0u
#define TCJ_ERR_PTHREAD       1u
#define TCJ_ERR_MMAP          2u
#define TCJ_ERR_UDP_SOCK      3u
#define TCJ_ERR_TC_IPC        4u
#define TCJ_ERR_REC_ACTIVE    5u
#define TCJ_ERR_OSAL_REC      6u

struct tcj_sockaddr_in {
    u16 sin_family;
    u16 sin_port;
    u32 sin_addr;
    u8  sin_zero[8];
};

/* Standardized 64-byte Level 37 PIC block header (+0x34 e_putback invoked by L38!) */
struct tcj_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW volatile control page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: tcj_worker_main */
    u32 e_putback;      /* +0x34: tcj_putback (invoked synchronously by L38!) */
    u32 hud_magic;      /* +0x38: 'TCJS' */
    u32 hud_data_off;   /* +0x3c: TCJ_HUD_DATA_OFF (0x0200u) */
};
_Static_assert(sizeof(struct tcj_hdr) == 0x40u, "tcj_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct tcj_hdr, e_avail)      == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct tcj_hdr, e_worker)     == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct tcj_hdr, e_putback)    == 0x34u, "hdr.e_putback");
_Static_assert(__builtin_offsetof(struct tcj_hdr, hud_magic)    == 0x38u, "hdr.hud_magic");
_Static_assert(__builtin_offsetof(struct tcj_hdr, hud_data_off) == 0x3cu, "hdr.hud_data_off");

/* 4 KB anonymous RW volatile control & telemetry page (H.data) */
struct tcj_data {
    /* 0x00..0x4f: Standard L36 20-word diagnostic header (dw[0..19]) */
    u32 staged;            /* dw[0]  +0x00 */
    u32 gets;              /* dw[1]  +0x04 */
    u32 commits;           /* dw[2]  +0x08 */
    u32 last;              /* dw[3]  +0x0c */
    u32 label;             /* dw[4]  +0x10 */
    u32 label_id;          /* dw[5]  +0x14 */
    u32 err;               /* dw[6]  +0x18 */
    u32 shutdown;          /* dw[7]  +0x1c */
    u32 worker_state;      /* dw[8]  +0x20 */
    u32 req_mode;          /* dw[9]  +0x24 */
    u32 active_mode;       /* dw[10] +0x28 */
    u32 state;             /* dw[11] +0x2c: TCJ_STATE_* */
    u32 jam_count;         /* dw[12] +0x30: total successful jams */
    u32 jam_src;           /* dw[13] +0x34: TCJ_SRC_* */
    u32 ltc_locks;         /* dw[14] +0x38 */
    u32 udp_rx_ok;         /* dw[15] +0x3c */
    u32 udp_rx_rej;        /* dw[16] +0x40 */
    u32 rec_guard_blocks;  /* dw[17] +0x44 */
    u32 slate_syncs;       /* dw[18] +0x48 */
    u32 mmap_live;         /* dw[19] +0x4c: MUST be 0 when Off / L38! */

    /* 0x50+: Extended volatile runtime state */
    u32 ui_mode;           /* +0x50: 0..5 for lock-free tcj_get() */
    u32 req_seq;           /* +0x54 */
    u32 req_seen;          /* +0x58 */
    u32 worker_spawns;     /* +0x5c */
    u32 worker_exits;      /* +0x60 */
    u32 udp_fd_open;       /* +0x64: 1 while UDP :9042 bound, 0 when closed */
    u32 aud_backend;       /* +0x68: TCJ_AUD_* */
    u32 aud_slots_read;    /* +0x6c */
    u32 beep_ok;           /* +0x70 */
    u32 beep_fail;         /* +0x74 */
    u32 toasts_posted;     /* +0x78 */
    u32 redraw_calls;      /* +0x7c */
    u32 natv_minimized;    /* +0x80 */
    u32 natv_action_seq;   /* +0x84 */
    u32 last_pkt_err;      /* +0x88 */
    u32 cam_fps;           /* +0x8c */
    i32 drift_frames;      /* +0x90 */
    i32 drift_ms;          /* +0x94 */
    i32 drift_ppm;         /* +0x98 */
    u32 ltc_peak_pct;      /* +0x9c */
    u32 ltc_consec;        /* +0xa0 */
    u32 jam_card_until_ms; /* +0xa4 */
    u64 libobj_base;       /* +0xa8 */
    struct tcj_timecode jammed_tc;  /* +0xb0..+0xb7 */
    struct tcj_timecode mon_tc;     /* +0xb8..+0xbf */
    struct tcj_drift_ref drift_ref; /* +0xc0..+0xd7 */
    u64 rec_labels[2u * TCJ_NLABELS]; /* +0xd8..+0x167 (144 B for 9 labels) */
    char last_toast[48];   /* +0x168..+0x197 */

    u8  pad_to_hud[TCJ_HUD_DATA_OFF - (0xd8u + (2u * TCJ_NLABELS * 8u) + 48u)];

    /* +0x0200..+0x023F: Lock-free 64-byte peer HUD telemetry */
    struct tcj_hud_telemetry hud;

    /* +0x0240+: Wave 54 Multi-Cam LAN Sync REC state & counters */
    u32 sync_pin;          /* Active session PIN (default TCJ_DEFAULT_SYNC_PIN = 7201) */
    u32 sync_pin_idx;      /* 0..3 preset index (7201..7204) cycled via NATV [L]/[R] */
    u32 sync_bcast_ip_be32;/* Leader UDP TX dest IPv4 BE32 (0 => 255.255.255.255) */
    u32 leader_seq;        /* Monotonic Leader TX sequence counter */
    u32 sync_rx_starts;    /* Follower valid authenticated SYNC_REC_START executed */
    u32 sync_rx_stops;     /* Follower valid authenticated SYNC_REC_STOP executed */
    u32 sync_tx_starts;    /* Leader SYNC_REC_START bursts broadcast */
    u32 sync_tx_stops;     /* Leader SYNC_REC_STOP bursts broadcast */
    u32 sync_auth_rej;     /* Follower rejected auth / PIN / non-LAN Sync REC count */
    u32 osal_rec_calls;    /* Total OSAL Key Mailbox 0x005503E0 Movie REC pulses */
};
_Static_assert(__builtin_offsetof(struct tcj_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct tcj_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct tcj_data, mmap_live)    == 0x4cu, "dw[19] mmap_live");
_Static_assert(__builtin_offsetof(struct tcj_data, hud)          == TCJ_HUD_DATA_OFF, "hud @ +0x0200");
_Static_assert(sizeof(struct tcj_data) <= 4096u, "tcj_data must fit in 4 KB page");

/* Lazy anonymous mmap scratch (~16 KB): allocated ONLY while worker active, 0 on Off / L38! */
#define TCJ_PCM_CHUNK_FRAMES 1536u /* Matches Ver. 2.01 av-cam.bin 32.000 ms stereo slot */
struct tcj_scratch {
    struct tcj_ltc_dec      dec_l;
    struct tcj_ltc_dec      dec_r;
    struct tcj_replay_state replay;
    struct tcj_replay_state sync_replay; /* Isolated anti-replay gate for authenticated Sync REC */
    i16                     pcm_lr[TCJ_PCM_CHUNK_FRAMES * 2u]; /* 6,144 B stereo s16 */
    u8                      udp_buf[64];
};
#define TCJ_SCRATCH_BYTES (((sizeof(struct tcj_scratch)) + 4095ULL) & ~4095ULL)

/* Ephemeral worker I/O handles (strictly on worker stack; 0 mutable globals!) */
struct tcj_worker_io {
    int  udp_fd;
    int  udp_tx_fd;
    i64  devmem_fd;
    u64  mbox_map_base;
    const volatile struct btab_mailbox *mbox;
    u64  ring_map_base;
    u64  ring_phys;
    u32  ring_size;
    u32  last_avcam_ticks;
    int  alsa_fd;
    u32  aud_backend;
};

void *tcj_worker_main(void *arg);

static inline u16 tcj_htons(u16 v) {
    return (u16)(((v & 0xFFu) << 8u) | ((v >> 8u) & 0xFFu));
}

static inline u32 tcj_fuse_rec_status3(u32 master, u32 procam, u32 slot1) {
    if (master == 3u || procam == 3u || slot1 == 3u) return 3u;
    if (master == 2u || procam == 2u || slot1 == 2u) return 2u;
    if (master == 1u || procam == 1u || slot1 == 1u) return 1u;
    if (master == 4u || procam == 4u || slot1 == 4u) return 4u;
    return 0u;
}

/* Fail-CLOSED REC status fusion: if NONE of the 3 Ver. 2.01 REC_* getter prologues
 * verified (verified_mask == 0), return 1u (active/guarded) so no TC write IPC can run! */
static inline u32 tcj_fuse_rec_status3_checked(u32 verified_mask,
                                               u32 master, u32 procam, u32 slot1) {
    if (verified_mask == 0u) return 1u;
    return tcj_fuse_rec_status3(master, procam, slot1);
}

static inline u32 tcj_is_rec_active(u32 rst) {
    return (rst == 1u || rst == 2u || rst == 3u) ? 1u : 0u;
}

/* =========================================================================
 * Target AArch64 Freestanding Syscalls & Hardware Probes vs HOST_TEST Stubs
 * ========================================================================= */
#ifndef HOST_TEST

#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used, visibility("hidden")))
#endif
static const volatile struct tcj_hdr H = {
    TCJ_MAGIC, TCJ_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, TCJ_NROWS, 0u, 0u,
    TCJ_MAGIC, TCJ_HUD_DATA_OFF
};

#define D()              ((volatile struct tcj_data *)(u64)H.data)
#define APPFW_FN(T, OFF) ((T)(H.base + (u64)(OFF)))

static inline i64 tcj_sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static void tcj_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)tcj_sc6(TCJ_NR_NANOSLEEP, (i64)(u64)&ts, 0L, 0L, 0L, 0L, 0L);
}

static u64 tcj_mono_ns(void) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec = 0; ts.nsec = 0;
    if (tcj_sc6(TCJ_NR_CLOCK_GETTIME, TCJ_CLOCK_MONOTONIC, (i64)(u64)&ts, 0L, 0L, 0L, 0L) != 0) {
        return 0ULL;
    }
    return (u64)ts.sec * 1000000000ULL + (u64)ts.nsec;
}

static u32 tcj_now_ms(void) {
    return (u32)(tcj_mono_ns() / 1000000ULL);
}

static int tcj_read_realtime(u64 *out_sec, u32 *out_nsec) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec = 0; ts.nsec = 0;
    if (tcj_sc6(TCJ_NR_CLOCK_GETTIME, TCJ_CLOCK_REALTIME, (i64)(u64)&ts, 0L, 0L, 0L, 0L) != 0) {
        return 0;
    }
    *out_sec  = (ts.sec > 0) ? (u64)ts.sec : 0ULL;
    *out_nsec = (ts.nsec >= 0 && ts.nsec < 1000000000L) ? (u32)ts.nsec : 0u;
    return 1;
}

static int tcj_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static int tcj_camera_runtime_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    return (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) >= 0x10000ULL) ? 1 : 0;
}

__attribute__((noinline))
static void *tcj_safe_dlsym(const char *sym) {
    if (H.base < 0x10000ULL) return (void *)0;
    if (!tcj_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static u32 tcj_read_rec_status_checked(u32 *out_verified_mask) {
    if (out_verified_mask) *out_verified_mask = 0u;
    if (H.base < 0x10000ULL) return 1u; /* fail-closed when appFw base unavailable */
    u32 master = 0u, procam = 0u, slot1 = 0u, verified_mask = 0u;
    if (tcj_prologue_ok(H.base, APPFW_REC_MASTER_FN, G_REC_MASTER, 5u)) {
        master = *(const volatile u32 *)(H.base + APPFW_REC_MASTER_OFF);
        verified_mask |= 1u;
    }
    if (tcj_prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) {
        procam = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
        verified_mask |= 2u;
    }
    if (tcj_prologue_ok(H.base, APPFW_REC_SLOT1_FN, G_REC_SLOT1, 5u)) {
        slot1 = *(const volatile u32 *)(H.base + APPFW_REC_SLOT1_OFF);
        verified_mask |= 4u;
    }
    if (out_verified_mask) *out_verified_mask = verified_mask;
    return tcj_fuse_rec_status3_checked(verified_mask, master, procam, slot1);
}

static u32 tcj_read_rec_status(void) {
    return tcj_read_rec_status_checked((u32 *)0);
}

static u32 tcj_read_sysmode(void) {
    if (H.base < 0x10000ULL) return 0u;
    if (!tcj_prologue_ok(H.base, APPFW_GETTER_SYSMODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 tcj_read_active_sid(void) {
    if (H.base < 0x10000ULL) return 0x4B7u;
    if (!tcj_prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !tcj_prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4B7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4B7u;
    return tcj_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2E8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static u32 tcj_read_camera_fps_and_df(u32 *out_is_df) {
    if (out_is_df) *out_is_df = 0u;
    u32 fps = 24u;
    if (H.base < 0x10000ULL) return fps;
    if (tcj_prologue_ok(H.base, APPFW_MOV_FMT_FN, G_MOV_FMT, 5u) &&
        tcj_prologue_ok(H.base, APPFW_FPS_FMT5_FN, G_FPS_FMT5, 5u)) {
        u32 mf = *(const volatile u32 *)(H.base + APPFW_MOV_FMT_OFF);
        if (mf == 12u) mf = *(const volatile u32 *)(H.base + APPFW_MOV_FMT_BAK_OFF);
        if (mf >= 5u && mf < 12u) {
            const volatile u32 *slot = (const volatile u32 *)(H.base + APPFW_FPS_FMT5_OFF + (u64)(mf - 5u) * 40ULL);
            u32 fc = slot[0];
            if (fc == 8u) fc = slot[2];
            static const u8 k_fps_tbl[8] = { 24u, 24u, 30u, 60u, 50u, 120u, 100u, 25u };
            fps = (fc < 8u) ? (u32)k_fps_tbl[fc] : 24u;
        }
    }
    if (out_is_df && tcj_prologue_ok(H.base, APPFW_GETTER_TC_DFMODE, G_TC_DFMODE_GET, 5u)) {
        /* Verified Ver. 2.01 leaf 0x015c: 0 == DF, 1/2 == NDF */
        u32 dfv = *(const volatile u32 *)(H.base + APPFW_TC_DFMODE_OFF);
        *out_is_df = (dfv == 0u) ? 1u : 0u;
    }
    return fps;
}

static void tcj_read_camera_live_tc(u8 fps_code, struct tcj_timecode *out_tc) {
    u32 w0 = 0u, w1 = 0u, w2 = 0u, w3 = 0u;
    if (H.base >= 0x10000ULL && tcj_prologue_ok(H.base, APPFW_GETTER_SMPTE_TC, G_SMPTE_TC, 5u)) {
        const volatile u32 *tc = (const volatile u32 *)(H.base + APPFW_SMPTE_TC_OFF);
        w0 = tc[0]; w1 = tc[1]; w2 = tc[2]; w3 = tc[3];
    }
    tcj_decode_sony_live_tc(w0, w1, w2, w3, fps_code, out_tc);
}

/* Read-only lock-free Sony audio level RAM PRMs (0..16 steps -> 0..100%) */
static u32 tcj_read_cp_audio_peak_pct(void) {
    if (H.base < 0x10000ULL) return 0u;
    if (!tcj_prologue_ok(H.base, APPFW_GETTER_AUD_CH1_LVL, G_AUD_CH1_LVL, 5u) ||
        !tcj_prologue_ok(H.base, APPFW_GETTER_AUD_CH2_LVL, G_AUD_CH2_LVL, 5u)) {
        return 0u;
    }
    u32 l1 = *(const volatile u32 *)(H.base + APPFW_AUD_CH1_LVL_OFF);
    u32 l2 = *(const volatile u32 *)(H.base + APPFW_AUD_CH2_LVL_OFF);
    if (l1 > 16u) l1 = 0u;
    if (l2 > 16u) l2 = 0u;
    u32 mx = (l1 >= l2) ? l1 : l2;
    return (mx * 100u + 8u) / 16u;
}

static void tcj_request_redraw(volatile struct tcj_data *d) {
    if (H.base < 0x10000ULL) return;
    if (!tcj_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    if (*(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT) != H.base + APPFW_DRAW_STATE_B_OFF) return;
    volatile u32 *dsb = (volatile u32 *)(H.base + APPFW_DRAW_STATE_B_OFF);
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (d) d->redraw_calls++;
            return;
        }
    }
}

static volatile struct natv_bus *tcj_natv_bus(void) {
    return (H.base >= 0x10000ULL) ? natv_discover_bus(H.base) : (volatile struct natv_bus *)0;
}

static void tcj_post_toast(volatile struct tcj_data *d, u32 prio, u32 accent, const char *msg) {
    if (!msg || !msg[0]) return;
    if (d) {
        u32 i = 0u;
        while (i < 47u && msg[i] != '\0') { d->last_toast[i] = msg[i]; i++; }
        d->last_toast[i] = '\0';
        d->toasts_posted++;
    }
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_TC_JAM, prio, accent, 2200u, UX_TF_REPLACE_SRC, msg);
        tcj_request_redraw(d);
    }
}

/*
 * Verified Ver. 2.01 Volatile CP TimeCode Jam (0 NVRAM, Fail-Closed RecStatus == 0 Guard!):
 *   1. sys_set_timecode_tcmode (0x034C8598, 0x200D/0x0400): 0 = Preset
 *   2. sys_set_timecode_run    (0x034C8558, 0x200D/0x0402): 1 = Free Run (0 = Rec Run)
 *   3. sys_set_timecode_dfmode (0x034C8518, 0x200D/0x0401): 0 = DF, 1 = NDF
 *   4. vdf_srvc_set_timecode   (0x034C8498, 0x200D/0x0404): { hh, mm, ss, ff } binary!
 */
__attribute__((noinline))
static int tcj_hw_jam_tc(const struct tcj_timecode *tc, u32 free_run) {
    if (!tc || !tcj_tc_is_valid(tc)) return 0;
    if (!tcj_camera_runtime_ready()) return 0;
    if (tcj_is_rec_active(tcj_read_rec_status()) != 0u) return -1;

    if (!tcj_prologue_ok(H.base, APPFW_TC_SET_PRESET, G_TC_SET_PRESET, 8u) ||
        !tcj_prologue_ok(H.base, APPFW_TC_SET_DFMODE, G_TC_SET_DFMODE, 8u) ||
        !tcj_prologue_ok(H.base, APPFW_TC_SET_RUN,    G_TC_SET_RUN,    8u) ||
        !tcj_prologue_ok(H.base, APPFW_TC_SET_TCMODE, G_TC_SET_TCMODE, 8u)) {
        return 0;
    }

    u32 out_err = 0u;
    u32 v_tcmode = 0u; /* 0 = Preset */
    APPFW_FN(tcj_ipc_u32_fn_t, APPFW_TC_SET_TCMODE)(&v_tcmode, &out_err);

    u32 v_run = free_run ? 1u : 0u; /* 1 = Free Run, 0 = Rec Run */
    out_err = 0u;
    APPFW_FN(tcj_ipc_u32_fn_t, APPFW_TC_SET_RUN)(&v_run, &out_err);

    u32 v_df = (tc->drop_frame != 0u) ? 0u : 1u; /* 0 = DF, 1 = NDF */
    out_err = 0u;
    APPFW_FN(tcj_ipc_u32_fn_t, APPFW_TC_SET_DFMODE)(&v_df, &out_err);

    struct tcj_ipc_preset_in pin;
    pin.hh = tc->hh;
    pin.mm = tc->mm;
    pin.ss = tc->ss;
    pin.ff = tc->ff;
    out_err = 1u;
    APPFW_FN(tcj_ipc_preset_fn_t, APPFW_TC_SET_PRESET)(&pin, &out_err);
    return (out_err == 0u) ? 1 : 0;
}

/* Verified Ver. 2.01 Movie REC Toggle via OSAL Key Mailbox 0x005503E0 (UIBIZ_KEY_TACT_STARTSTOP=0x1C)
 * Exact 4-arg osal_valloc_msg_wait(qid, &msg, 0x20, 1) + osal_free_msg on send error!
 * Strictly Menu-Safe & Movie-Mode guarded (never fires in Menu/Playback/Stills)! */
__attribute__((noinline))
static int tcj_hw_toggle_movie_rec(volatile struct tcj_data *d) {
    u32 sid = tcj_read_active_sid();
    u32 sm  = tcj_read_sysmode();
    if (!tcj_is_shooting_sid(sid) || sm != TCJ_SYSMODE_MOVIE) return 0;
    if (!tcj_camera_runtime_ready()) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_OSAL_VALLOC_GOT) < 0x10000ULL ||
        *(const volatile u64 *)(H.base + APPFW_OSAL_SND_GOT)    < 0x10000ULL ||
        *(const volatile u64 *)(H.base + APPFW_OSAL_FREE_GOT)   < 0x10000ULL ||
        !tcj_prologue_ok(H.base, APPFW_OSAL_VALLOC, G_OSAL_VALLOC, 4u) ||
        !tcj_prologue_ok(H.base, APPFW_OSAL_SND,    G_OSAL_SND,    4u) ||
        !tcj_prologue_ok(H.base, APPFW_OSAL_FREE,   G_OSAL_FREE,   4u)) {
        if (d) d->err = TCJ_ERR_OSAL_REC;
        return 0;
    }
    tcj_osal_valloc_t fn_alloc = APPFW_FN(tcj_osal_valloc_t, APPFW_OSAL_VALLOC);
    tcj_osal_snd_t    fn_snd   = APPFW_FN(tcj_osal_snd_t,    APPFW_OSAL_SND);
    tcj_osal_free_t   fn_free  = APPFW_FN(tcj_osal_free_t,   APPFW_OSAL_FREE);
    for (u32 phase = 0u; phase < 2u; phase++) {
        if (!tcj_osal_send_key_pulse(fn_alloc, fn_snd, fn_free,
                                     TCJ_KEY_TACT_STARTSTOP, (phase == 0u) ? 1u : 0u)) {
            if (d) d->err = TCJ_ERR_OSAL_REC;
            return 0;
        }
        if (d) d->osal_rec_calls++;
        if (phase == 0u) tcj_sleep_ms(40u);
    }
    return 1;
}

__attribute__((noinline))
static int tcj_hw_confirm_beep(void) {
    if (!tcj_camera_runtime_ready()) return 0;
    if (!tcj_prologue_ok(H.base, APPFW_BEEP_SYNC_FN, G_BEEP_SYNC, 8u)) return 0;
    struct tcj_ipc_beep_in in;
    in.beep_id = TCJ_BEEP_ID_CONFIRM;
    in.arg1    = 1u;
    in.flag    = 1u;
    in.pad[0]  = 0u; in.pad[1] = 0u; in.pad[2] = 0u;
    u32 out_err = 1u;
    APPFW_FN(tcj_ipc_beep_fn_t, APPFW_BEEP_SYNC_FN)(&in, &out_err);
    return (out_err == 0u) ? 1 : 0;
}

/* Lock-free peer sync to digital_slate_c2_v1 if loaded (0x05AE6598 +0xA8, magic 'SLAT') */
__attribute__((noinline))
static int tcj_sync_peer_digital_slate(const struct tcj_timecode *tc) {
    if (!tc || H.base < 0x10000ULL) return 0;
    u64 fn_va = *(const volatile u64 *)(H.base + PEER_SLATE_LEAF_VA + 0xA8ULL);
    if (fn_va < 0x10000ULL) return 0;
    if (fn_va >= H.base && fn_va < H.base + 0x08000000ULL) return 0;
    u64 blk = fn_va & ~0xFFFULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != PEER_SLATE_MAGIC || h32[1] != PEER_SLATE_VERSION || h64[1] != H.base) {
        return 0;
    }
    if (blk + (u64)h32[6] != fn_va) return 0;
    u64 dp = h64[2];
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0;
    if (*(const volatile u32 *)(dp + TCJ_SLATE_INITED_OFF) == 0u) return 0;

    volatile u8 *st = (volatile u8 *)(dp + TCJ_SLATE_SNAP_TC_OFF);
    st[0] = tc->hh;
    st[1] = tc->mm;
    st[2] = tc->ss;
    st[3] = tc->ff;
    st[4] = tc->drop_frame;
    return 1;
}

static struct tcj_scratch *tcj_alloc_scratch(volatile struct tcj_data *d) {
    i64 r = tcj_sc6(TCJ_NR_MMAP, 0L, (i64)TCJ_SCRATCH_BYTES,
                    3L /* PROT_READ|PROT_WRITE */, 0x22L /* MAP_PRIVATE|MAP_ANON */, -1L, 0L);
    if ((r & 0xFFFL) != 0L || (u64)r >= 0xFFFFFFFFFFFFF000ULL || (u64)r < 0x10000ULL) {
        return (struct tcj_scratch *)0;
    }
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (struct tcj_scratch *)(u64)r;
}

static void tcj_free_scratch(volatile struct tcj_data *d, struct tcj_scratch *sc) {
    if (!sc) return;
    (void)tcj_sc6(TCJ_NR_MUNMAP, (i64)(u64)sc, (i64)TCJ_SCRATCH_BYTES, 0L, 0L, 0L, 0L);
    u32 cur = __atomic_load_n(&d->mmap_live, __ATOMIC_ACQUIRE);
    while (cur > 0u) {
        if (__atomic_compare_exchange_n(&d->mmap_live, &cur, cur - 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            break;
        }
    }
}

/* Read-Only 48 kHz Audio Capture via Ver. 2.01 av-cam.bin BTAB Mailbox (0 writes to /dev/mem!) */
__attribute__((noinline))
static void tcj_aud_open_ro(struct tcj_worker_io *io) {
    static const char s_devmem[] = "/dev/mem";
    io->aud_backend = TCJ_AUD_CP_LEVEL_ONLY;
    if (io->devmem_fd < 0) {
        i64 fd = tcj_sc6(TCJ_NR_OPENAT, TCJ_AT_FDCWD, (i64)(u64)s_devmem,
                         TCJ_O_RDONLY | TCJ_O_SYNC, 0L, 0L, 0L);
        if (fd >= 0) io->devmem_fd = fd;
    }
    if (io->devmem_fd >= 0 && !io->mbox) {
        u64 pg = BTAB_MBOX_PHYS & ~0xFFFULL;
        i64 m = tcj_sc6(TCJ_NR_MMAP, 0L, 4096L, 1L /* PROT_READ ONLY! */,
                        1L /* MAP_SHARED */, io->devmem_fd, (i64)pg);
        if ((m & 0xFFFL) == 0L && (u64)m >= 0x10000ULL && (u64)m < 0xFFFFFFFFFFFFF000ULL) {
            io->mbox_map_base = (u64)m;
            io->mbox = (const volatile struct btab_mailbox *)(io->mbox_map_base + (u64)BTAB_MBOX_PAGE_REL);
        }
    }
    if (io->mbox) {
        u32 mag = __atomic_load_n(&io->mbox->magic, __ATOMIC_ACQUIRE);
        u32 ver = io->mbox->version;
        u64 pa  = io->mbox->lpcm_phys;
        u32 sz  = io->mbox->lpcm_size;
        u32 cb  = io->mbox->chunk_bytes;
        if (mag == BTAB_MAGIC && ver == BTAB_VERSION &&
            pa >= TCJ_RAM_LO && pa < TCJ_RAM_HI && (pa & 0xFFFULL) == 0ULL &&
            sz >= BTAB_RING_BYTES && sz <= 0x100000u &&
            (cb == BTAB_SLOT_BYTES || cb == 0x6000u)) {
            if (io->ring_map_base == 0ULL || io->ring_phys != pa || io->ring_size != sz) {
                if (io->ring_map_base != 0ULL) {
                    (void)tcj_sc6(TCJ_NR_MUNMAP, (i64)io->ring_map_base, (i64)io->ring_size, 0L, 0L, 0L, 0L);
                    io->ring_map_base = 0ULL;
                }
                u64 map_sz = (u64)((sz + 4095u) & ~4095u);
                i64 rm = tcj_sc6(TCJ_NR_MMAP, 0L, (i64)map_sz, 1L /* PROT_READ ONLY! */,
                                 1L /* MAP_SHARED */, io->devmem_fd, (i64)pa);
                if ((rm & 0xFFFL) == 0L && (u64)rm >= 0x10000ULL && (u64)rm < 0xFFFFFFFFFFFFF000ULL) {
                    io->ring_map_base    = (u64)rm;
                    io->ring_phys        = pa;
                    io->ring_size        = (u32)map_sz;
                    io->last_avcam_ticks = io->mbox->avcam_ticks;
                }
            }
            if (io->ring_map_base != 0ULL) {
                io->aud_backend = TCJ_AUD_BTAB_RING;
            }
        }
    }
}

__attribute__((noinline))
static u32 tcj_aud_read_ro(struct tcj_worker_io *io, i16 *out_lr, u32 max_frames) {
    if (!io || !out_lr || max_frames == 0u) return 0u;
    if (io->aud_backend != TCJ_AUD_BTAB_RING) {
        tcj_aud_open_ro(io);
    }
    if (io->aud_backend == TCJ_AUD_BTAB_RING && io->mbox && io->ring_map_base != 0ULL) {
        u32 ticks = __atomic_load_n(&io->mbox->avcam_ticks, __ATOMIC_ACQUIRE);
        if (ticks == io->last_avcam_ticks) return 0u;
        io->last_avcam_ticks = ticks;

        u32 slot = io->mbox->active_slot;
        u32 cb   = io->mbox->chunk_bytes;
        if (slot >= BTAB_RING_SLOTS) return 0u;
        u64 off = (u64)slot * (u64)cb;
        if (off + (u64)cb > (u64)io->ring_size) return 0u;

        if (cb == BTAB_SLOT_BYTES) {
            u32 nf = (max_frames < TCJ_PCM_CHUNK_FRAMES) ? max_frames : TCJ_PCM_CHUNK_FRAMES;
            const volatile i16 *src = (const volatile i16 *)(io->ring_map_base + off);
            for (u32 i = 0u; i < nf * 2u; i++) out_lr[i] = src[i];
            return nf;
        }
        if (cb == 0x6000u) {
            /* 4ch / 24-bit in 32-bit container (16 B/frame -> 1,536 frames): extract top 16b of ch0/ch1 */
            u32 nf = (max_frames < TCJ_PCM_CHUNK_FRAMES) ? max_frames : TCJ_PCM_CHUNK_FRAMES;
            const volatile i32 *src32 = (const volatile i32 *)(io->ring_map_base + off);
            for (u32 i = 0u; i < nf; i++) {
                out_lr[i * 2u + 0u] = (i16)(src32[i * 4u + 0u] >> 16);
                out_lr[i * 2u + 1u] = (i16)(src32[i * 4u + 1u] >> 16);
            }
            return nf;
        }
    }
    return 0u;
}

static void tcj_aud_close_ro(struct tcj_worker_io *io) {
    if (!io) return;
    if (io->ring_map_base != 0ULL) {
        (void)tcj_sc6(TCJ_NR_MUNMAP, (i64)io->ring_map_base, (i64)io->ring_size, 0L, 0L, 0L, 0L);
        io->ring_map_base = 0ULL;
        io->ring_phys     = 0ULL;
        io->ring_size     = 0u;
    }
    if (io->mbox_map_base != 0ULL) {
        (void)tcj_sc6(TCJ_NR_MUNMAP, (i64)io->mbox_map_base, 4096L, 0L, 0L, 0L, 0L);
        io->mbox_map_base = 0ULL;
        io->mbox          = (const volatile struct btab_mailbox *)0;
    }
    if (io->devmem_fd >= 0) {
        (void)tcj_sc6(TCJ_NR_CLOSE, io->devmem_fd, 0L, 0L, 0L, 0L, 0L);
        io->devmem_fd = -1;
    }
    if (io->alsa_fd >= 0) {
        (void)tcj_sc6(TCJ_NR_CLOSE, (i64)io->alsa_fd, 0L, 0L, 0L, 0L, 0L);
        io->alsa_fd = -1;
    }
    io->aud_backend = TCJ_AUD_NONE;
}

/* Non-Blocking LAN UDP :9042 Socket (0 libc, raw AArch64 syscalls) */
__attribute__((noinline))
static int tcj_udp_open(volatile struct tcj_data *d, struct tcj_worker_io *io) {
    if (io->udp_fd >= 0) return 1;
    i64 fd = tcj_sc6(TCJ_NR_SOCKET, TCJ_AF_INET,
                     TCJ_SOCK_DGRAM | TCJ_SOCK_NONBLOCK | TCJ_SOCK_CLOEXEC,
                     0L, 0L, 0L, 0L);
    if (fd < 0) {
        d->err = TCJ_ERR_UDP_SOCK;
        return 0;
    }
    int one = 1;
    (void)tcj_sc6(TCJ_NR_SETSOCKOPT, fd, TCJ_SOL_SOCKET, TCJ_SO_REUSEADDR,
                  (i64)(u64)&one, (i64)sizeof(one), 0L);

    struct tcj_sockaddr_in sin;
    sin.sin_family = (u16)TCJ_AF_INET;
    sin.sin_port   = tcj_htons((u16)TCJ_UDP_PORT);
    sin.sin_addr   = 0u; /* INADDR_ANY; source IP strictly filtered by tcj_is_lan_ipv4_be32() */
    for (u32 i = 0u; i < 8u; i++) sin.sin_zero[i] = 0u;

    if (tcj_sc6(TCJ_NR_BIND, fd, (i64)(u64)&sin, (i64)sizeof(sin), 0L, 0L, 0L) < 0) {
        (void)tcj_sc6(TCJ_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
        d->err = TCJ_ERR_UDP_SOCK;
        return 0;
    }
    io->udp_fd     = (int)fd;
    d->udp_fd_open = 1u;
    return 1;
}

static void tcj_udp_close(volatile struct tcj_data *d, struct tcj_worker_io *io) {
    if (io && io->udp_fd >= 0) {
        (void)tcj_sc6(TCJ_NR_CLOSE, (i64)io->udp_fd, 0L, 0L, 0L, 0L, 0L);
        io->udp_fd = -1;
    }
    if (d) d->udp_fd_open = (io && io->udp_tx_fd >= 0) ? 1u : 0u;
}

__attribute__((noinline))
static int tcj_udp_open_tx_bcast(volatile struct tcj_data *d, struct tcj_worker_io *io) {
    if (io->udp_tx_fd >= 0) return 1;
    i64 fd = tcj_sc6(TCJ_NR_SOCKET, TCJ_AF_INET,
                     TCJ_SOCK_DGRAM | TCJ_SOCK_NONBLOCK | TCJ_SOCK_CLOEXEC,
                     0L, 0L, 0L, 0L);
    if (fd < 0) {
        if (d) d->err = TCJ_ERR_UDP_SOCK;
        return 0;
    }
    int one = 1;
    (void)tcj_sc6(TCJ_NR_SETSOCKOPT, fd, TCJ_SOL_SOCKET, TCJ_SO_BROADCAST,
                  (i64)(u64)&one, (i64)sizeof(one), 0L);
    io->udp_tx_fd = (int)fd;
    if (d) d->udp_fd_open = 1u;
    return 1;
}

static void tcj_udp_tx_close(volatile struct tcj_data *d, struct tcj_worker_io *io) {
    if (io && io->udp_tx_fd >= 0) {
        (void)tcj_sc6(TCJ_NR_CLOSE, (i64)io->udp_tx_fd, 0L, 0L, 0L, 0L, 0L);
        io->udp_tx_fd = -1;
    }
    if (d) d->udp_fd_open = (io && io->udp_fd >= 0) ? 1u : 0u;
}

static int tcj_udp_sendto(struct tcj_worker_io *io, const u8 *buf, u32 len,
                          u32 dst_ip_be32, u16 port) {
    if (!io || io->udp_tx_fd < 0 || !buf || len == 0u) return 0;
    if (!tcj_is_lan_dest_ipv4_be32(dst_ip_be32)) return 0;
    struct tcj_sockaddr_in dst;
    for (u32 i = 0u; i < sizeof(dst); i++) ((u8 *)&dst)[i] = 0u;
    dst.sin_family = (u16)TCJ_AF_INET;
    dst.sin_port   = tcj_htons(port);
    dst.sin_addr   = dst_ip_be32;
    i64 n = tcj_sc6(TCJ_NR_SENDTO, (i64)io->udp_tx_fd, (i64)(u64)buf, (i64)len,
                    0L, (i64)(u64)&dst, (i64)sizeof(dst));
    return (n == (i64)len) ? 1 : 0;
}

static int tcj_udp_recv_nonblock(struct tcj_worker_io *io, u8 *buf, u32 cap, u32 *out_src_ip_be32) {
    if (!io || io->udp_fd < 0 || !buf || cap == 0u) return 0;
    struct tcj_sockaddr_in src;
    for (u32 i = 0u; i < sizeof(src); i++) ((u8 *)&src)[i] = 0u;
    u32 slen = (u32)sizeof(src);
    i64 n = tcj_sc6(TCJ_NR_RECVFROM, (i64)io->udp_fd, (i64)(u64)buf, (i64)cap,
                    0L, (i64)(u64)&src, (i64)(u64)&slen);
    if (n <= 0) return 0;
    if (out_src_ip_be32) *out_src_ip_be32 = src.sin_addr;
    return (int)n;
}

__attribute__((noinline))
static int tcj_spawn_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (H.base < 0x10000ULL || H.e_worker == 0u) return 0;
    pt_create_t p_cr = (pt_create_t)tcj_safe_dlsym(s_pcr);
    if (!p_cr) return 0;
    pt_attr_init_t    p_init = (pt_attr_init_t)tcj_safe_dlsym(s_ainit);
    pt_attr_setint_t  p_det  = (pt_attr_setint_t)tcj_safe_dlsym(s_adet);
    pt_attr_destroy_t p_dest = (pt_attr_destroy_t)tcj_safe_dlsym(s_adest);
    void *(*entry)(void *)   = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0ULL;
    u64 attr[16];
    int rc = -1;
    if (p_init && p_det && p_dest) {
        for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
        if (p_init(attr) == 0) {
            (void)p_det(attr, 1); /* PTHREAD_CREATE_DETACHED */
            rc = p_cr(&tid, (const void *)attr, entry, (void *)0);
            (void)p_dest(attr);
        }
    }
    if (rc != 0) {
        rc = p_cr(&tid, (const void *)0, entry, (void *)0);
        if (rc == 0) {
            pt_detach_tid_t p_dt = (pt_detach_tid_t)tcj_safe_dlsym(s_pdet);
            if (p_dt) (void)p_dt(tid);
        }
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 tcj_label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct tcj_data *d = D();
    u64 a = (u64)tcj_safe_dlsym(s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!tcj_prologue_ok(lb, LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !tcj_prologue_ok(lb, LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = lb;

    for (u32 i = 0u; i < TCJ_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + TCJ_LABELS[i].va_a);
        if (cur_a != TCJ_LABELS[i].exp_a && (cur_a >> 24u) != 1u) return 4u;
        if (TCJ_LABELS[i].va_b != 0u) {
            u32 cur_b = *(const volatile u32 *)(H.base + TCJ_LABELS[i].va_b);
            if (cur_b != TCJ_LABELS[i].exp_b && (cur_b >> 24u) != 1u) return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[TCJ_NLABELS];
    for (u32 i = 0u; i < TCJ_NLABELS; i++) {
        int id = mk((void *)table, TCJ_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = tcj_sc6(TCJ_NR_OPENAT, TCJ_AT_FDCWD, (i64)(u64)s_pm, TCJ_O_RDWR, 0L, 0L, 0L);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < TCJ_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (tcj_sc6(TCJ_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + TCJ_LABELS[i].va_a), 0L, 0L) != 4L) {
            rc = 5u; break;
        }
        if (TCJ_LABELS[i].va_b != 0u) {
            if (tcj_sc6(TCJ_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + TCJ_LABELS[i].va_b), 0L, 0L) != 4L) {
                rc = 5u; break;
            }
        }
    }
    (void)tcj_sc6(TCJ_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

#else /* HOST_TEST stubs */

extern struct tcj_data g_tcj_host_data;
#define D() ((volatile struct tcj_data *)&g_tcj_host_data)

extern void tcj_host_sleep_ms(u32 ms);
extern u64  tcj_host_mono_ns(void);
extern int  tcj_host_read_realtime(u64 *out_sec, u32 *out_nsec);
extern u32  tcj_host_read_rec_status(void);
extern u32  tcj_host_read_rec_status_checked(u32 *out_verified_mask);
extern u32  tcj_host_read_sysmode(void);
extern u32  tcj_host_read_camera_fps_and_df(u32 *out_is_df);
extern void tcj_host_read_camera_live_tc(u8 fps_code, struct tcj_timecode *out_tc);
extern u32  tcj_host_read_cp_audio_peak_pct(void);
extern int  tcj_host_hw_jam_tc(const struct tcj_timecode *tc, u32 free_run);
extern int  tcj_host_hw_toggle_movie_rec(volatile struct tcj_data *d);
extern int  tcj_host_hw_confirm_beep(void);
extern int  tcj_host_sync_peer_slate(const struct tcj_timecode *tc);
extern struct tcj_scratch *tcj_host_alloc_scratch(void);
extern void tcj_host_free_scratch(struct tcj_scratch *sc);
extern void tcj_host_aud_open_ro(struct tcj_worker_io *io);
extern u32  tcj_host_aud_read_ro(struct tcj_worker_io *io, i16 *out_lr, u32 max_frames);
extern void tcj_host_aud_close_ro(struct tcj_worker_io *io);
extern int  tcj_host_udp_open(volatile struct tcj_data *d, struct tcj_worker_io *io);
extern void tcj_host_udp_close(volatile struct tcj_data *d, struct tcj_worker_io *io);
extern int  tcj_host_udp_open_tx_bcast(volatile struct tcj_data *d, struct tcj_worker_io *io);
extern void tcj_host_udp_tx_close(volatile struct tcj_data *d, struct tcj_worker_io *io);
extern int  tcj_host_udp_sendto(struct tcj_worker_io *io, const u8 *buf, u32 len, u32 dst_ip_be32, u16 port);
extern int  tcj_host_udp_recv_nonblock(struct tcj_worker_io *io, u8 *buf, u32 cap, u32 *out_src_ip_be32);
extern int  tcj_host_spawn_worker(void);
extern u32  tcj_host_label_make(void);
extern void tcj_host_post_toast(const char *msg, u32 prio, u32 accent);

static void tcj_sleep_ms(u32 ms) { tcj_host_sleep_ms(ms); }
static u64  tcj_mono_ns(void)    { return tcj_host_mono_ns(); }
static u32  tcj_now_ms(void)     { return (u32)(tcj_host_mono_ns() / 1000000ULL); }
static int  tcj_read_realtime(u64 *s, u32 *ns) { return tcj_host_read_realtime(s, ns); }
static u32  tcj_read_rec_status(void) { return tcj_host_read_rec_status(); }
static u32  tcj_read_rec_status_checked(u32 *vm) { return tcj_host_read_rec_status_checked(vm); }
static u32  tcj_read_sysmode(void) { return tcj_host_read_sysmode(); }
static u32  tcj_read_camera_fps_and_df(u32 *df) { return tcj_host_read_camera_fps_and_df(df); }
static void tcj_read_camera_live_tc(u8 fc, struct tcj_timecode *t) { tcj_host_read_camera_live_tc(fc, t); }
static u32  tcj_read_cp_audio_peak_pct(void) { return tcj_host_read_cp_audio_peak_pct(); }
static int  tcj_hw_jam_tc(const struct tcj_timecode *tc, u32 fr) { return tcj_host_hw_jam_tc(tc, fr); }
static int  tcj_hw_toggle_movie_rec(volatile struct tcj_data *d) { return tcj_host_hw_toggle_movie_rec(d); }
static int  tcj_hw_confirm_beep(void) { return tcj_host_hw_confirm_beep(); }
static int  tcj_sync_peer_digital_slate(const struct tcj_timecode *tc) { return tcj_host_sync_peer_slate(tc); }
static struct tcj_scratch *tcj_alloc_scratch(volatile struct tcj_data *d) {
    struct tcj_scratch *sc = tcj_host_alloc_scratch();
    if (sc) __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return sc;
}
static void tcj_free_scratch(volatile struct tcj_data *d, struct tcj_scratch *sc) {
    if (sc) {
        tcj_host_free_scratch(sc);
        if (d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    }
}
static void tcj_aud_open_ro(struct tcj_worker_io *io) { tcj_host_aud_open_ro(io); }
static u32  tcj_aud_read_ro(struct tcj_worker_io *io, i16 *b, u32 n) { return tcj_host_aud_read_ro(io, b, n); }
static void tcj_aud_close_ro(struct tcj_worker_io *io) { tcj_host_aud_close_ro(io); }
static int  tcj_udp_open(volatile struct tcj_data *d, struct tcj_worker_io *io) { return tcj_host_udp_open(d, io); }
static void tcj_udp_close(volatile struct tcj_data *d, struct tcj_worker_io *io) { tcj_host_udp_close(d, io); }
static int  tcj_udp_open_tx_bcast(volatile struct tcj_data *d, struct tcj_worker_io *io) { return tcj_host_udp_open_tx_bcast(d, io); }
static void tcj_udp_tx_close(volatile struct tcj_data *d, struct tcj_worker_io *io) { tcj_host_udp_tx_close(d, io); }
static int  tcj_udp_sendto(struct tcj_worker_io *io, const u8 *b, u32 ln, u32 ip, u16 pt) {
    return tcj_host_udp_sendto(io, b, ln, ip, pt);
}
static int  tcj_udp_recv_nonblock(struct tcj_worker_io *io, u8 *b, u32 c, u32 *ip) {
    return tcj_host_udp_recv_nonblock(io, b, c, ip);
}
static int  tcj_spawn_worker(void) { return tcj_host_spawn_worker(); }
static u32  tcj_label_make(void)   { return tcj_host_label_make(); }
static volatile struct natv_bus *tcj_natv_bus(void) { return natv_discover_bus(0ULL); }
static void tcj_request_redraw(volatile struct tcj_data *d) { if (d) d->redraw_calls++; }
static void tcj_post_toast(volatile struct tcj_data *d, u32 prio, u32 accent, const char *msg) {
    if (d && msg) {
        u32 i = 0u;
        while (i < 47u && msg[i] != '\0') { d->last_toast[i] = msg[i]; i++; }
        d->last_toast[i] = '\0';
        d->toasts_posted++;
    }
    tcj_host_post_toast(msg, prio, accent);
}
#endif

/* =========================================================================
 * Shared Runtime Logic: Labels, NATV Cards/Pills/Reticle, Jam Action & Worker
 * ========================================================================= */

static void tcj_ensure_labels(volatile struct tcj_data *d) {
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = tcj_label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static void tcj_natv_clear_all(void) {
    volatile struct natv_bus *nb = tcj_natv_bus();
    if (nb) {
        (void)natv_clear_card(nb, NATV_SRC_TC_JAM);
        (void)natv_clear_pill(nb, NATV_SRC_TC_JAM);
    }
}

static void tcj_copy_tc_from_vol(struct tcj_timecode *dst, const volatile struct tcj_timecode *src) {
    dst->hh         = src->hh;
    dst->mm         = src->mm;
    dst->ss         = src->ss;
    dst->ff         = src->ff;
    dst->fps_code   = src->fps_code;
    dst->drop_frame = src->drop_frame;
    dst->valid      = src->valid;
    dst->pad        = src->pad;
}

static void tcj_copy_tc_to_vol(volatile struct tcj_timecode *dst, const struct tcj_timecode *src) {
    dst->hh         = src->hh;
    dst->mm         = src->mm;
    dst->ss         = src->ss;
    dst->ff         = src->ff;
    dst->fps_code   = src->fps_code;
    dst->drop_frame = src->drop_frame;
    dst->valid      = src->valid;
    dst->pad        = src->pad;
}

static void tcj_publish_hud(volatile struct tcj_data *d, u32 mode) {
    struct tcj_timecode tc;
    if (mode == TCJ_ROW_LTC_MON && d->mon_tc.valid != 0u) {
        tcj_copy_tc_from_vol(&tc, &d->mon_tc);
    } else {
        tcj_copy_tc_from_vol(&tc, &d->jammed_tc);
    }
    volatile struct tcj_hud_telemetry *h = &d->hud;
    h->version      = TCJ_VERSION;
    h->state        = d->state;
    h->mode         = mode;
    h->jam_src      = d->jam_src;
    h->jam_count    = d->jam_count;
    h->tc_hh        = tc.hh;
    h->tc_mm        = tc.mm;
    h->tc_ss        = tc.ss;
    h->tc_ff        = tc.ff;
    h->fps_code     = tc.fps_code;
    h->drop_frame   = tc.drop_frame;
    h->ltc_locked   = (d->ltc_consec >= TCJ_LTC_LOCK_FRAMES) ? 1u : 0u;
    h->ltc_peak_pct = (u8)((d->ltc_peak_pct > 100u) ? 100u : d->ltc_peak_pct);
    h->drift_ms     = d->drift_ms;
    h->drift_ppm    = d->drift_ppm;
    h->ltc_consec   = d->ltc_consec;
    h->udp_rx_ok    = d->udp_rx_ok;
    h->udp_rx_rej   = d->udp_rx_rej;
    h->aud_backend  = d->aud_backend;
    h->rec_guarded  = (d->state == TCJ_STATE_REC_GUARD) ? 1u : 0u;
    __atomic_store_n(&h->magic, TCJ_MAGIC, __ATOMIC_RELEASE);
    __atomic_store_n(&h->seq, h->seq + 1u, __ATOMIC_RELEASE);
}

/* Publish passive corner pill ("TC HH:MM:SS:FF" / "TC UDP * SYNCED" / etc.) */
__attribute__((noinline))
static void tcj_publish_pill(volatile struct tcj_data *d, u32 mode, const struct tcj_timecode *disp_tc) {
    volatile struct natv_bus *nb = tcj_natv_bus();
    if (!nb) return;
    char pbuf[NATV_PILL_TEXT_CAP];
    u32 p = 0u;
    u32 accent = NATV_ACCENT_TEAL;
    u32 flags  = NATV_PF_SHOW_REC;

    if (d->state == TCJ_STATE_REC_GUARD) {
        p = tcj_app_str(pbuf, p, sizeof(pbuf), "TC REC GUARD");
        accent = NATV_ACCENT_WARN;
    } else if (mode == TCJ_ROW_SYNC_FOLLOWER) {
        u32 pin = (d->sync_pin != 0u) ? d->sync_pin : TCJ_DEFAULT_SYNC_PIN;
        p = tcj_app_str(pbuf, p, sizeof(pbuf), "SYNC REC F * ");
        p = tcj_app_u32(pbuf, p, sizeof(pbuf), pin);
        accent = (d->sync_rx_starts > 0u) ? NATV_ACCENT_TEAL : NATV_ACCENT_CYAN;
    } else if (mode == TCJ_ROW_SYNC_LEADER) {
        u32 pin = (d->sync_pin != 0u) ? d->sync_pin : TCJ_DEFAULT_SYNC_PIN;
        p = tcj_app_str(pbuf, p, sizeof(pbuf), "SYNC REC L * ");
        p = tcj_app_u32(pbuf, p, sizeof(pbuf), pin);
        accent = (d->sync_tx_starts > 0u) ? NATV_ACCENT_TEAL : NATV_ACCENT_GOLD;
    } else if (mode == TCJ_ROW_UDP_SYNC) {
        if (d->jam_src == TCJ_SRC_UDP && d->jam_count > 0u) {
            p = tcj_app_str(pbuf, p, sizeof(pbuf), "TC UDP * SYNCED");
            accent = NATV_ACCENT_TEAL;
        } else {
            p = tcj_app_str(pbuf, p, sizeof(pbuf), "TC UDP :9042");
            accent = NATV_ACCENT_CYAN;
        }
    } else if (mode == TCJ_ROW_LTC_MON) {
        p = tcj_app_str(pbuf, p, sizeof(pbuf), "LTC ");
        if (disp_tc && disp_tc->valid != 0u) {
            p = tcj_fmt_tc(pbuf, p, sizeof(pbuf), disp_tc);
            accent = (d->ltc_consec >= TCJ_LTC_LOCK_FRAMES) ? NATV_ACCENT_TEAL : NATV_ACCENT_CYAN;
        } else {
            p = tcj_app_str(pbuf, p, sizeof(pbuf), "MON RO");
            accent = NATV_ACCENT_CYAN;
        }
    } else if (d->state == TCJ_STATE_JAMMED && disp_tc && disp_tc->valid != 0u) {
        p = tcj_app_str(pbuf, p, sizeof(pbuf), "TC ");
        p = tcj_fmt_tc(pbuf, p, sizeof(pbuf), disp_tc);
        accent = NATV_ACCENT_TEAL;
    } else if (mode == TCJ_ROW_LTC_JAM) {
        p = tcj_app_str(pbuf, p, sizeof(pbuf), "LTC ARM 3.5MM");
        accent = NATV_ACCENT_GOLD;
    } else if (mode == TCJ_ROW_AUTO_DRIFT) {
        p = tcj_app_str(pbuf, p, sizeof(pbuf), "TC AUTO ARM");
        accent = NATV_ACCENT_GOLD;
    } else {
        p = tcj_app_str(pbuf, p, sizeof(pbuf), "TC JAM-SYNC");
        accent = NATV_ACCENT_SLATE;
    }
    pbuf[p] = '\0';
    (void)natv_publish_pill(nb, NATV_SRC_TC_JAM, accent, flags, 0u, 0u, pbuf);
    tcj_request_redraw(d);
}

/* Publish crisp NATV modal card on successful jam ("TC JAMMED * HH:MM:SS:FF * UNPLUG 3.5MM") */
__attribute__((noinline))
static void tcj_publish_jammed_card(volatile struct tcj_data *d,
                                    const struct tcj_timecode *tc,
                                    u32 src) {
    volatile struct natv_bus *nb = tcj_natv_bus();
    if (!nb || !tc) return;
    struct natv_card c;
    natv_zero_card(&c);
    c.src_id = NATV_SRC_TC_JAM;
    c.kind   = NATV_KIND_CARD_CENTER;
    c.accent = NATV_ACCENT_TEAL;
    c.flags  = NATV_F_DISMISS_MENU | NATV_F_AUTO_HIDE_REC | NATV_F_HOLD_IN_CLEAN;
    c.ttl_ms = 4500u;

    natv_copy_str(c.title, sizeof(c.title), "TC JAMMED");
    {
        u32 p = 0u;
        p = tcj_fmt_tc(c.line1, p, sizeof(c.line1), tc);
        p = tcj_app_str(c.line1, p, sizeof(c.line1), " * ");
        p = tcj_app_fps_label(c.line1, p, sizeof(c.line1), tc->fps_code);
        c.line1[p] = '\0';
    }
    if (src == TCJ_SRC_LTC) {
        natv_copy_str(c.line2, sizeof(c.line2), "UNPLUG 3.5MM CABLE NOW");
        natv_copy_str(c.line3, sizeof(c.line3), "3/3 SMPTE 12M LOCK * AUDIO CLEAN");
    } else if (src == TCJ_SRC_UDP) {
        natv_copy_str(c.line2, sizeof(c.line2), "WI-FI UDP :9042 TCJ1 SYNCED");
        natv_copy_str(c.line3, sizeof(c.line3), "FREE-RUN ACTIVE * LAN AUTH OK");
    } else {
        natv_copy_str(c.line2, sizeof(c.line2), "SYSTEM CLOCK TOD JAMMED");
        natv_copy_str(c.line3, sizeof(c.line3), "FREE-RUN ACTIVE * 0 NVRAM");
    }
    natv_copy_str(c.hints, sizeof(c.hints), "[MENU] CLOSE");
    (void)natv_publish_card(nb, &c);
    d->jam_card_until_ms = tcj_now_ms() + 4500u;
    tcj_request_redraw(d);
}

/* Publish armed / read-only live LTC Signal Monitor NATV reticle-meter card */
__attribute__((noinline))
static void tcj_publish_monitor_card(volatile struct tcj_data *d,
                                     u32 mode,
                                     const struct tcj_timecode *tc,
                                     u32 peak_l_pct, u32 peak_r_pct,
                                     u32 consec, u32 locked, u32 aud_backend) {
    volatile struct natv_bus *nb = tcj_natv_bus();
    if (!nb) return;
    struct natv_card c;
    natv_zero_card(&c);
    c.src_id    = NATV_SRC_TC_JAM;
    c.kind      = NATV_KIND_RETICLE_METER;
    c.accent    = locked ? NATV_ACCENT_TEAL : ((mode == TCJ_ROW_LTC_MON) ? NATV_ACCENT_CYAN : NATV_ACCENT_GOLD);
    c.flags     = NATV_F_DISMISS_MENU | NATV_F_AUTO_HIDE_REC | NATV_F_DUAL_METERS;
    c.ttl_ms    = 0u;
    c.meter_l   = (peak_l_pct > 100u) ? 100u : peak_l_pct;
    c.meter_r   = (peak_r_pct > 100u) ? 100u : peak_r_pct;
    c.meter_aux = (consec >= TCJ_LTC_LOCK_FRAMES) ? 100u : ((consec * 100u) / TCJ_LTC_LOCK_FRAMES);
    c.prog_cur  = (consec > TCJ_LTC_LOCK_FRAMES) ? TCJ_LTC_LOCK_FRAMES : consec;
    c.prog_max  = TCJ_LTC_LOCK_FRAMES;

    if (mode == TCJ_ROW_LTC_MON) {
        natv_copy_str(c.title, sizeof(c.title), "LTC SIGNAL MONITOR (RO)");
    } else if (mode == TCJ_ROW_AUTO_DRIFT) {
        natv_copy_str(c.title, sizeof(c.title), "TC AUTO-JAM (LTC+UDP)");
    } else {
        natv_copy_str(c.title, sizeof(c.title), "3.5MM LTC JAM (2S)");
    }

    {
        u32 p = 0u;
        p = tcj_app_str(c.line1, p, sizeof(c.line1), "TC ");
        if (tc && tc->valid != 0u) {
            p = tcj_fmt_tc(c.line1, p, sizeof(c.line1), tc);
            p = tcj_app_str(c.line1, p, sizeof(c.line1), " * ");
            p = tcj_app_fps_label(c.line1, p, sizeof(c.line1), tc->fps_code);
        } else {
            p = tcj_app_str(c.line1, p, sizeof(c.line1), "--:--:--:-- * WAITING");
        }
        c.line1[p] = '\0';
    }
    {
        u32 p = 0u;
        p = tcj_app_str(c.line2, p, sizeof(c.line2), "LOCK ");
        p = tcj_app_u32(c.line2, p, sizeof(c.line2), c.prog_cur);
        p = tcj_app_ch(c.line2, p, sizeof(c.line2), '/');
        p = tcj_app_u32(c.line2, p, sizeof(c.line2), TCJ_LTC_LOCK_FRAMES);
        p = tcj_app_str(c.line2, p, sizeof(c.line2), " * LVL ");
        p = tcj_app_u32(c.line2, p, sizeof(c.line2), (peak_l_pct >= peak_r_pct) ? peak_l_pct : peak_r_pct);
        p = tcj_app_ch(c.line2, p, sizeof(c.line2), '%');
        if (tc && tc->valid != 0u) {
            p = tcj_app_str(c.line2, p, sizeof(c.line2), tc->drop_frame ? " * DF" : " * NDF");
        }
        c.line2[p] = '\0';
    }
    if (aud_backend == TCJ_AUD_BTAB_RING) {
        natv_copy_str(c.line3, sizeof(c.line3),
                      (mode == TCJ_ROW_LTC_MON) ? "48KHZ RO TAP * 0 TC WRITES" : "PLUG 3.5MM LTC FOR 2S");
    } else if (aud_backend == TCJ_AUD_ALSA_PCM) {
        natv_copy_str(c.line3, sizeof(c.line3), "ALSA 48KHZ RO * LISTENING");
    } else {
        natv_copy_str(c.line3, sizeof(c.line3), "LEVEL ONLY * LOAD AVCAM-BT FOR LTC");
    }
    natv_copy_str(c.hints, sizeof(c.hints), "[MENU] MINIMIZE");
    (void)natv_publish_card(nb, &c);
    tcj_request_redraw(d);
}

/* Publish Wave 54 Multi-Cam LAN Sync REC Follower / Leader interactive NATV card */
__attribute__((noinline))
static void tcj_publish_sync_rec_card(volatile struct tcj_data *d, u32 mode) {
    volatile struct natv_bus *nb = tcj_natv_bus();
    if (!nb || !d) return;
    u32 pin = (d->sync_pin != 0u) ? d->sync_pin : TCJ_DEFAULT_SYNC_PIN;
    struct natv_card c;
    natv_zero_card(&c);
    c.src_id = NATV_SRC_TC_JAM;
    c.kind   = NATV_KIND_CARD_CENTER;
    c.accent = (mode == TCJ_ROW_SYNC_LEADER) ? NATV_ACCENT_GOLD : NATV_ACCENT_CYAN;
    c.flags  = NATV_F_DISMISS_MENU | NATV_F_AUTO_HIDE_REC | NATV_F_CAPTURE_LR;
    c.ttl_ms = 0u;

    if (mode == TCJ_ROW_SYNC_LEADER) {
        natv_copy_str(c.title, sizeof(c.title), "MULTI-CAM SYNC LEADER");
    } else {
        natv_copy_str(c.title, sizeof(c.title), "MULTI-CAM SYNC FOLLOWER");
    }
    {
        u32 p = 0u;
        p = tcj_app_str(c.line1, p, sizeof(c.line1), "PIN ");
        p = tcj_app_u32(c.line1, p, sizeof(c.line1), pin);
        p = tcj_app_str(c.line1, p, sizeof(c.line1), " * UDP :9042 * LAN AUTH");
        c.line1[p] = '\0';
    }
    {
        u32 p = 0u;
        if (mode == TCJ_ROW_SYNC_LEADER) {
            p = tcj_app_str(c.line2, p, sizeof(c.line2), "TX START ");
            p = tcj_app_u32(c.line2, p, sizeof(c.line2), d->sync_tx_starts);
            p = tcj_app_str(c.line2, p, sizeof(c.line2), " * STOP ");
            p = tcj_app_u32(c.line2, p, sizeof(c.line2), d->sync_tx_stops);
            p = tcj_app_str(c.line2, p, sizeof(c.line2), " * SEQ ");
            p = tcj_app_u32(c.line2, p, sizeof(c.line2), d->leader_seq);
        } else {
            p = tcj_app_str(c.line2, p, sizeof(c.line2), "RX START ");
            p = tcj_app_u32(c.line2, p, sizeof(c.line2), d->sync_rx_starts);
            p = tcj_app_str(c.line2, p, sizeof(c.line2), " * STOP ");
            p = tcj_app_u32(c.line2, p, sizeof(c.line2), d->sync_rx_stops);
            p = tcj_app_str(c.line2, p, sizeof(c.line2), " * REJ ");
            p = tcj_app_u32(c.line2, p, sizeof(c.line2), d->sync_auth_rej);
        }
        c.line2[p] = '\0';
    }
    if (mode == TCJ_ROW_SYNC_LEADER) {
        natv_copy_str(c.line3, sizeof(c.line3), "PRESS REC TO SYNC ALL LAN CAMS");
    } else if (tcj_read_sysmode() != TCJ_SYSMODE_MOVIE) {
        natv_copy_str(c.line3, sizeof(c.line3), "SWITCH DIAL TO MOVIE MODE");
    } else {
        natv_copy_str(c.line3, sizeof(c.line3), "ARMED * READY FOR LEADER REC");
    }
    natv_copy_str(c.hints, sizeof(c.hints), "[L/R] PIN  [MENU] MINIMIZE");
    (void)natv_publish_card(nb, &c);
    tcj_request_redraw(d);
}

/* Execute a fail-closed volatile TC Jam + peer digital_slate sync + confirm beep + NATV card */
__attribute__((noinline))
static int tcj_perform_jam(volatile struct tcj_data *d,
                           const struct tcj_timecode *target_tc,
                           u32 src,
                           u32 free_run,
                           u32 do_beep,
                           u32 mode) {
    if (!d || !target_tc || !tcj_tc_is_valid(target_tc)) return 0;

    /* Hard fail-closed guard: NEVER write TimeCode IPC while recording! */
    if (tcj_is_rec_active(tcj_read_rec_status()) != 0u) {
        d->rec_guard_blocks++;
        d->state = TCJ_STATE_REC_GUARD;
        d->err   = TCJ_ERR_REC_ACTIVE;
        tcj_publish_pill(d, mode, target_tc);
        tcj_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "TC JAM BLOCKED * REC ACTIVE");
        return 0;
    }

    int rc = tcj_hw_jam_tc(target_tc, free_run);
    if (rc < 0) {
        d->rec_guard_blocks++;
        d->state = TCJ_STATE_REC_GUARD;
        d->err   = TCJ_ERR_REC_ACTIVE;
        tcj_publish_pill(d, mode, target_tc);
        return 0;
    }
    if (rc == 0) {
        d->err = TCJ_ERR_TC_IPC;
        return 0;
    }

    /* Record jam reference for crystal drift estimator */
    u64 now_ns = tcj_mono_ns();
    tcj_copy_tc_to_vol(&d->jammed_tc, target_tc);
    d->jam_src   = src;
    d->jam_count++;
    d->state     = TCJ_STATE_JAMMED;
    d->err       = TCJ_ERR_OK;
    d->drift_ref.active           = 1u;
    d->drift_ref.jam_total_frames = tcj_tc_to_total_frames(target_tc);
    d->drift_ref.jam_mono_ns      = now_ns;
    d->drift_ref.fps_code         = target_tc->fps_code;
    d->drift_ref.drop_frame       = target_tc->drop_frame;
    d->drift_frames               = 0;
    d->drift_ms                   = 0;
    d->drift_ppm                  = 0;

    if (tcj_sync_peer_digital_slate(target_tc)) {
        d->slate_syncs++;
    }
    if (do_beep) {
        if (tcj_hw_confirm_beep()) d->beep_ok++;
        else                       d->beep_fail++;
    }

    tcj_publish_jammed_card(d, target_tc, src);
    tcj_publish_pill(d, mode, target_tc);

    char tmsg[48];
    u32 p = 0u;
    p = tcj_app_str(tmsg, p, sizeof(tmsg), "TC JAMMED ");
    p = tcj_fmt_tc(tmsg, p, sizeof(tmsg), target_tc);
    if (src == TCJ_SRC_LTC)      p = tcj_app_str(tmsg, p, sizeof(tmsg), " * UNPLUG");
    else if (src == TCJ_SRC_UDP) p = tcj_app_str(tmsg, p, sizeof(tmsg), " * UDP");
    else                         p = tcj_app_str(tmsg, p, sizeof(tmsg), " * TOD");
    tmsg[p] = '\0';
    tcj_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, tmsg);
    return 1;
}

static void tcj_poll_natv_keys(volatile struct tcj_data *d) {
    volatile struct natv_bus *nb = tcj_natv_bus();
    if (!nb) return;
    u32 seq = d->natv_action_seq;
    u32 key = natv_poll_action(nb, NATV_SRC_TC_JAM, &seq);
    d->natv_action_seq = seq;
    if (key == NATV_KEY_MENU) {
        __atomic_store_n(&d->natv_minimized, 1u, __ATOMIC_RELEASE);
        (void)natv_clear_card(nb, NATV_SRC_TC_JAM);
    } else if ((key == NATV_KEY_LEFT || key == NATV_KEY_RIGHT) &&
               (d->active_mode == TCJ_ROW_SYNC_FOLLOWER || d->active_mode == TCJ_ROW_SYNC_LEADER)) {
        u32 idx = (d->sync_pin_idx + ((key == NATV_KEY_RIGHT) ? 1u : 3u)) & 3u;
        d->sync_pin_idx = idx;
        d->sync_pin     = tcj_sync_pin_preset(idx);
        d->jam_card_until_ms = 0u;
        tcj_publish_sync_rec_card(d, d->active_mode);
        tcj_publish_pill(d, d->active_mode, (const struct tcj_timecode *)0);
    }
}

/* =========================================================================
 * Background Worker Thread (Non-Blocking 3.5mm LTC + UDP :9042 + TOD + Drift)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6worker"), noinline, used))
#endif
void *tcj_worker_main(void *arg) {
    (void)arg;
    volatile struct tcj_data *d = D();
    if (!d) return (void *)0;
    __atomic_store_n(&d->worker_state, TCJ_WORKER_RUNNING, __ATOMIC_RELEASE);
    d->worker_spawns++;

    struct tcj_scratch *sc = tcj_alloc_scratch(d);
    if (!sc) {
        d->err = TCJ_ERR_MMAP;
        __atomic_store_n(&d->worker_state, TCJ_WORKER_STOPPED, __ATOMIC_RELEASE);
        d->worker_exits++;
        return (void *)0;
    }

    struct tcj_worker_io io;
    io.udp_fd           = -1;
    io.udp_tx_fd        = -1;
    io.devmem_fd        = -1;
    io.mbox_map_base    = 0ULL;
    io.mbox             = (const volatile struct btab_mailbox *)0;
    io.ring_map_base    = 0ULL;
    io.ring_phys        = 0ULL;
    io.ring_size        = 0u;
    io.last_avcam_ticks = 0u;
    io.alsa_fd          = -1;
    io.aud_backend      = TCJ_AUD_NONE;

    tcj_ltc_dec_init(&sc->dec_l);
    tcj_ltc_dec_init(&sc->dec_r);
    sc->replay.has_last            = 0u;
    sc->replay.last_seq            = 0u;
    sc->replay.last_sender_id      = 0u;
    sc->sync_replay.has_last       = 0u;
    sc->sync_replay.last_seq       = 0u;
    sc->sync_replay.last_sender_id = 0u;

    if (d->sync_pin < TCJ_SYNC_PIN_MIN || d->sync_pin > TCJ_SYNC_PIN_MAX) {
        d->sync_pin     = TCJ_DEFAULT_SYNC_PIN;
        d->sync_pin_idx = 0u;
    }

    u32 prev_mode         = TCJ_ROW_OFF;
    u32 ltc_jammed_in     = 0u;
    u32 tod_done_seq      = 0u;
    u32 last_ui_ms        = 0u;
    u32 leader_prev_rec   = 0u;
    u32 leader_rec_inited = 0u;

    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;

        u32 mode = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);
        u32 rseq = __atomic_load_n(&d->req_seq,  __ATOMIC_ACQUIRE);
        if (mode == TCJ_ROW_OFF || mode >= TCJ_NROWS) break;

        /* Handle mode transition cleanly */
        if (mode != prev_mode || rseq != d->req_seen) {
            d->req_seen    = rseq;
            d->active_mode = mode;
            d->err         = TCJ_ERR_OK;
            __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);

            tcj_ltc_dec_init(&sc->dec_l);
            tcj_ltc_dec_init(&sc->dec_r);
            ltc_jammed_in = 0u;
            d->ltc_consec = 0u;
            d->mon_tc.valid = 0u;

            if (d->sync_pin < TCJ_SYNC_PIN_MIN || d->sync_pin > TCJ_SYNC_PIN_MAX) {
                d->sync_pin     = TCJ_DEFAULT_SYNC_PIN;
                d->sync_pin_idx = 0u;
            }
            sc->sync_replay.has_last       = 0u;
            sc->sync_replay.last_seq       = 0u;
            sc->sync_replay.last_sender_id = 0u;
            leader_rec_inited              = 0u;

            u32 need_udp_rx = (mode == TCJ_ROW_UDP_SYNC || mode == TCJ_ROW_AUTO_DRIFT ||
                               mode == TCJ_ROW_SYNC_FOLLOWER) ? 1u : 0u;
            u32 need_udp_tx = (mode == TCJ_ROW_SYNC_LEADER) ? 1u : 0u;
            u32 need_aud    = (mode == TCJ_ROW_LTC_JAM || mode == TCJ_ROW_AUTO_DRIFT ||
                               mode == TCJ_ROW_LTC_MON) ? 1u : 0u;
            if (!need_udp_rx) tcj_udp_close(d, &io);
            else              (void)tcj_udp_open(d, &io);
            if (!need_udp_tx) tcj_udp_tx_close(d, &io);
            else              (void)tcj_udp_open_tx_bcast(d, &io);
            if (!need_aud)    tcj_aud_close_ro(&io);
            else              tcj_aud_open_ro(&io);
            d->aud_backend = io.aud_backend;

            if (mode == TCJ_ROW_LTC_JAM)            d->state = TCJ_STATE_ARMED_LTC;
            else if (mode == TCJ_ROW_UDP_SYNC)      d->state = TCJ_STATE_ARMED_UDP;
            else if (mode == TCJ_ROW_AUTO_DRIFT)    d->state = TCJ_STATE_ARMED_AUTO;
            else if (mode == TCJ_ROW_LTC_MON)       d->state = TCJ_STATE_MONITOR;
            else if (mode == TCJ_ROW_SYNC_FOLLOWER) d->state = TCJ_STATE_SYNC_FOLLOWER;
            else if (mode == TCJ_ROW_SYNC_LEADER) {
                d->state = TCJ_STATE_SYNC_LEADER;
                u32 vmask = 0u;
                u32 rst   = tcj_read_rec_status_checked(&vmask);
                if (vmask != 0u) {
                    leader_prev_rec   = tcj_is_rec_active(rst);
                    leader_rec_inited = 1u;
                }
            }
            prev_mode = mode;
            last_ui_ms = 0u;
        }

        /* Row 4: 1-Tap System Clock TOD Jam (fires once per user commit) */
        if (mode == TCJ_ROW_TOD_JAM && tod_done_seq != rseq) {
            tod_done_seq = rseq;
            u32 is_df = 0u;
            u32 cfps = tcj_read_camera_fps_and_df(&is_df);
            d->cam_fps = cfps;
            u8 fcode = tcj_camera_fps_to_code(cfps, is_df);
            u64 sec = 0ULL; u32 nsec = 0u;
            if (tcj_read_realtime(&sec, &nsec)) {
                struct tcj_timecode tod;
                tcj_tod_from_utc_ns(sec, nsec, 0, fcode, &tod);
                (void)tcj_perform_jam(d, &tod, TCJ_SRC_TOD, 1u, 1u, mode);
            }
        }

        /* Rows 1 / 3 / 5: Read-Only 48 kHz 3.5mm LTC Audio Capture & Decode */
        u32 need_ltc = (mode == TCJ_ROW_LTC_MON) ||
                       (mode == TCJ_ROW_LTC_JAM && ltc_jammed_in == 0u) ||
                       (mode == TCJ_ROW_AUTO_DRIFT && ltc_jammed_in == 0u);
        u32 peak_l_pct = 0u, peak_r_pct = 0u;
        if (need_ltc) {
            u32 nf = tcj_aud_read_ro(&io, sc->pcm_lr, TCJ_PCM_CHUNK_FRAMES);
            d->aud_backend = io.aud_backend;
            if (nf > 0u) {
                d->aud_slots_read++;
                u32 lock_l = tcj_ltc_dec_process_s16(&sc->dec_l, sc->pcm_lr, nf, 2u, 0u);
                u32 lock_r = tcj_ltc_dec_process_s16(&sc->dec_r, sc->pcm_lr, nf, 2u, 1u);
                peak_l_pct = tcj_peak_to_pct(sc->dec_l.block_peak_abs);
                peak_r_pct = tcj_peak_to_pct(sc->dec_r.block_peak_abs);
                d->ltc_peak_pct = (peak_l_pct >= peak_r_pct) ? peak_l_pct : peak_r_pct;

                const struct tcj_ltc_dec *best = (sc->dec_l.consec_valid >= sc->dec_r.consec_valid)
                                               ? &sc->dec_l : &sc->dec_r;
                d->ltc_consec = best->consec_valid;
                if (best->last_tc.valid != 0u) tcj_copy_tc_to_vol(&d->mon_tc, &best->last_tc);

                if ((lock_l != 0u || lock_r != 0u) && best->locked != 0u && best->locked_tc.valid != 0u) {
                    d->ltc_locks++;
                    if (mode == TCJ_ROW_LTC_JAM || mode == TCJ_ROW_AUTO_DRIFT) {
                        /* End of SMPTE frame T aligns cleanly with start of frame T + 1 */
                        struct tcj_timecode target = best->locked_tc;
                        tcj_tc_increment(&target);
                        if (tcj_perform_jam(d, &target, TCJ_SRC_LTC, 1u, 1u, mode)) {
                            ltc_jammed_in = 1u;
                            /* Release RO audio mapping immediately once jammed so unplugging is 100% clean */
                            tcj_aud_close_ro(&io);
                            d->aud_backend = TCJ_AUD_NONE;
                        }
                    }
                }
            } else {
                u32 cp_pk = tcj_read_cp_audio_peak_pct();
                peak_l_pct = cp_pk;
                peak_r_pct = cp_pk;
                d->ltc_peak_pct = cp_pk;
            }
        }

        /* Rows 2 / 3: Non-Blocking LAN UDP :9042 TCJ1 Beacon Receiver */
        if (mode == TCJ_ROW_UDP_SYNC || mode == TCJ_ROW_AUTO_DRIFT) {
            if (io.udp_fd < 0) (void)tcj_udp_open(d, &io);
            for (u32 burst = 0u; burst < 8u && io.udp_fd >= 0; burst++) {
                u32 src_ip = 0u;
                int n = tcj_udp_recv_nonblock(&io, sc->udp_buf, (u32)sizeof(sc->udp_buf), &src_ip);
                if (n <= 0) break;
                if (!tcj_is_lan_ipv4_be32(src_ip)) {
                    d->udp_rx_rej++;
                    d->last_pkt_err = TCJ_PKT_ERR_NON_LAN;
                    continue;
                }
                struct tcj_beacon_pkt pkt;
                u32 perr = tcj_pkt_decode(sc->udp_buf, (u32)n, &pkt, &sc->replay);
                if (perr != TCJ_PKT_OK) {
                    d->udp_rx_rej++;
                    d->last_pkt_err = perr;
                    continue;
                }
                d->udp_rx_ok++;
                d->last_pkt_err = TCJ_PKT_OK;

                struct tcj_timecode target = pkt.tc;
                (void)tcj_pkt_apply_latency_comp(&target, pkt.subframe_us, pkt.latency_comp_ms);
                u32 want_jam = (d->jam_count == 0u ||
                                (pkt.flags & TCJ_PKT_F_FORCE_JAM) != 0u ||
                                mode == TCJ_ROW_UDP_SYNC) ? 1u : 0u;
                if (want_jam) {
                    u32 fr = ((pkt.flags & TCJ_PKT_F_FREE_RUN) != 0u) ? 1u : 0u;
                    u32 bp = (d->jam_count == 0u || (pkt.flags & TCJ_PKT_F_TONE_BEEP) != 0u) ? 1u : 0u;
                    if (tcj_perform_jam(d, &target, TCJ_SRC_UDP, fr, bp, mode)) {
                        ltc_jammed_in = 1u;
                    }
                }
            }
        }

        /* Row 6: Multi-Cam LAN Sync REC Follower (UDP :9042, authenticated 36 B TCJ1 + legacy 32 B TC) */
        if (mode == TCJ_ROW_SYNC_FOLLOWER) {
            if (io.udp_fd < 0) (void)tcj_udp_open(d, &io);
            u32 cur_pin = (d->sync_pin >= TCJ_SYNC_PIN_MIN && d->sync_pin <= TCJ_SYNC_PIN_MAX)
                        ? d->sync_pin : TCJ_DEFAULT_SYNC_PIN;
            for (u32 burst = 0u; burst < 8u && io.udp_fd >= 0; burst++) {
                u32 src_ip = 0u;
                int n = tcj_udp_recv_nonblock(&io, sc->udp_buf, (u32)sizeof(sc->udp_buf), &src_ip);
                if (n <= 0) break;
                if (!tcj_is_lan_ipv4_be32(src_ip)) {
                    d->udp_rx_rej++;
                    d->sync_auth_rej++;
                    d->last_pkt_err = TCJ_PKT_ERR_NON_LAN;
                    continue;
                }
                struct tcj_beacon_pkt pkt;
                if ((u32)n == TCJ_PKT_BYTES) {
                    /* Backwards-compatible legacy 32-byte TC beacon */
                    u32 perr = tcj_pkt_decode(sc->udp_buf, (u32)n, &pkt, &sc->replay);
                    if (perr != TCJ_PKT_OK) {
                        d->udp_rx_rej++;
                        d->last_pkt_err = perr;
                        continue;
                    }
                    d->udp_rx_ok++;
                    d->last_pkt_err = TCJ_PKT_OK;
                    struct tcj_timecode target = pkt.tc;
                    (void)tcj_pkt_apply_latency_comp(&target, pkt.subframe_us, pkt.latency_comp_ms);
                    u32 fr = ((pkt.flags & TCJ_PKT_F_FREE_RUN) != 0u) ? 1u : 0u;
                    u32 bp = ((pkt.flags & TCJ_PKT_F_TONE_BEEP) != 0u) ? 1u : 0u;
                    (void)tcj_perform_jam(d, &target, TCJ_SRC_UDP, fr, bp, mode);
                    d->state = TCJ_STATE_SYNC_FOLLOWER;
                    continue;
                }
                if ((u32)n != TCJ_SYNC_PKT_BYTES) {
                    d->udp_rx_rej++;
                    d->last_pkt_err = TCJ_PKT_ERR_LEN;
                    continue;
                }
                u32 perr = tcj_pkt_decode_ex(sc->udp_buf, (u32)n, &pkt, &sc->sync_replay, cur_pin);
                if (perr != TCJ_PKT_OK) {
                    d->udp_rx_rej++;
                    if (perr == TCJ_PKT_ERR_AUTH || perr == TCJ_PKT_ERR_REPLAY || perr == TCJ_PKT_ERR_CMD) {
                        d->sync_auth_rej++;
                    }
                    d->last_pkt_err = perr;
                    continue;
                }
                d->udp_rx_ok++;
                d->last_pkt_err = TCJ_PKT_OK;

                u32 vmask = 0u;
                u32 rst   = tcj_read_rec_status_checked(&vmask);
                if (vmask == 0u) {
                    d->rec_guard_blocks++;
                    continue;
                }
                u32 rec_now = tcj_is_rec_active(rst);
                if (pkt.cmd == TCJ_CMD_SYNC_REC_START) {
                    if (rec_now == 0u) {
                        struct tcj_timecode target = pkt.tc;
                        (void)tcj_pkt_apply_latency_comp(&target, pkt.subframe_us, pkt.latency_comp_ms);
                        u32 fr = ((pkt.flags & TCJ_PKT_F_FREE_RUN) != 0u) ? 1u : 0u;
                        u32 bp = ((pkt.flags & TCJ_PKT_F_TONE_BEEP) != 0u) ? 1u : 0u;
                        (void)tcj_perform_jam(d, &target, TCJ_SRC_UDP, fr, bp, mode);
                        d->state = TCJ_STATE_SYNC_FOLLOWER;
                        if (tcj_hw_toggle_movie_rec(d)) {
                            d->sync_rx_starts++;
                            tcj_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, "SYNC REC * START");
                        } else {
                            tcj_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "SYNC REC * MOVIE MODE REQ");
                        }
                        tcj_publish_pill(d, mode, &target);
                    }
                } else if (pkt.cmd == TCJ_CMD_SYNC_REC_STOP) {
                    if (rec_now != 0u) {
                        if (tcj_hw_toggle_movie_rec(d)) {
                            d->sync_rx_stops++;
                            tcj_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_GOLD, "SYNC REC * STOP");
                        }
                        tcj_publish_pill(d, mode, (const struct tcj_timecode *)0);
                    }
                }
            }
        }

        /* Row 7: Multi-Cam LAN Sync REC Leader (watches live REC edges, broadcasts 36 B TCJ1!) */
        if (mode == TCJ_ROW_SYNC_LEADER) {
            if (io.udp_tx_fd < 0) (void)tcj_udp_open_tx_bcast(d, &io);
            u32 vmask = 0u;
            u32 rst   = tcj_read_rec_status_checked(&vmask);
            if (vmask != 0u) {
                u32 rec_now = tcj_is_rec_active(rst);
                if (leader_rec_inited == 0u) {
                    leader_prev_rec   = rec_now;
                    leader_rec_inited = 1u;
                } else if (rec_now != leader_prev_rec) {
                    leader_prev_rec = rec_now;
                    u8  cmd      = rec_now ? TCJ_CMD_SYNC_REC_START : TCJ_CMD_SYNC_REC_STOP;
                    u32 cur_pin  = (d->sync_pin >= TCJ_SYNC_PIN_MIN && d->sync_pin <= TCJ_SYNC_PIN_MAX)
                                 ? d->sync_pin : TCJ_DEFAULT_SYNC_PIN;
                    u32 next_seq = d->leader_seq + 1u;
                    if (next_seq == 0u) next_seq = 1u;
                    d->leader_seq = next_seq;

                    u32 is_df = 0u;
                    u32 cfps  = tcj_read_camera_fps_and_df(&is_df);
                    d->cam_fps = cfps;
                    u8 fcode  = tcj_camera_fps_to_code(cfps, is_df);

                    struct tcj_beacon_pkt lpkt;
                    lpkt.version         = TCJ_PKT_VERSION;
                    lpkt.flags           = (u8)(TCJ_PKT_F_FREE_RUN | TCJ_PKT_F_FORCE_JAM | TCJ_PKT_F_TONE_BEEP |
                                                (tcj_fps_is_df(fcode) ? TCJ_PKT_F_DROP_FRAME : 0u));
                    lpkt.fps_code        = fcode;
                    lpkt.reserved        = cmd;
                    lpkt.cmd             = cmd;
                    lpkt.pad_cmd[0]      = 0u; lpkt.pad_cmd[1] = 0u; lpkt.pad_cmd[2] = 0u;
                    lpkt.pin_tag         = 0u;
                    lpkt.seq             = next_seq;
                    lpkt.subframe_us     = 0u;
                    lpkt.latency_comp_ms = 0u;
                    lpkt.sender_id       = TCJ_SYNC_LEADER_SID;

                    u64 rt_s = 0ULL; u32 rt_ns = 0u;
                    int has_rt = tcj_read_realtime(&rt_s, &rt_ns);
                    lpkt.tx_epoch_s = has_rt ? (u32)rt_s : 0u;
                    tcj_read_camera_live_tc(fcode, &lpkt.tc);
                    if (lpkt.tc.valid == 0u) {
                        if (has_rt) {
                            tcj_tod_from_utc_ns(rt_s, rt_ns, 0, fcode, &lpkt.tc);
                        } else {
                            lpkt.tc.hh = 0u; lpkt.tc.mm = 0u; lpkt.tc.ss = 0u; lpkt.tc.ff = 0u;
                            lpkt.tc.fps_code   = fcode;
                            lpkt.tc.drop_frame = tcj_fps_is_df(fcode);
                            lpkt.tc.valid      = 1u;
                            lpkt.tc.pad        = 0u;
                        }
                    }

                    u8 wire[TCJ_SYNC_PKT_BYTES];
                    if (tcj_sync_pkt_encode(wire, &lpkt, cur_pin) == TCJ_PKT_OK && io.udp_tx_fd >= 0) {
                        u32 dst_ip = (d->sync_bcast_ip_be32 != 0u) ? d->sync_bcast_ip_be32 : 0xFFFFFFFFu;
                        u32 sent_ok = 0u;
                        for (u32 rep = 0u; rep < 3u; rep++) {
                            if (tcj_udp_sendto(&io, wire, TCJ_SYNC_PKT_BYTES, dst_ip, (u16)TCJ_UDP_PORT)) {
                                sent_ok++;
                            }
                            if (rep + 1u < 3u) tcj_sleep_ms(15u);
                        }
                        if (sent_ok > 0u) {
                            if (cmd == TCJ_CMD_SYNC_REC_START) {
                                d->sync_tx_starts++;
                                tcj_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, "SYNC TX * REC START");
                            } else {
                                d->sync_tx_stops++;
                                tcj_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_GOLD, "SYNC TX * REC STOP");
                            }
                            tcj_publish_pill(d, mode, &lpkt.tc);
                        }
                    }
                }
            }
        }

        /* Drift monitor & live NATV pill/card refresh (~4 Hz) */
        tcj_poll_natv_keys(d);
        u32 now_ms = tcj_now_ms();
        if (last_ui_ms == 0u || (now_ms - last_ui_ms) >= 250u) {
            last_ui_ms = now_ms;
            struct tcj_timecode disp_tc;
            tcj_copy_tc_from_vol(&disp_tc, &d->jammed_tc);
            if (d->drift_ref.active != 0u) {
                struct tcj_timecode cam_tc;
                tcj_read_camera_live_tc(d->drift_ref.fps_code, &cam_tc);
                struct tcj_drift_out dr;
                struct tcj_drift_ref ref_cp;
                ref_cp.active           = d->drift_ref.active;
                ref_cp.jam_total_frames = d->drift_ref.jam_total_frames;
                ref_cp.jam_mono_ns      = d->drift_ref.jam_mono_ns;
                ref_cp.fps_code         = d->drift_ref.fps_code;
                ref_cp.drop_frame       = d->drift_ref.drop_frame;
                ref_cp.pad[0] = 0u; ref_cp.pad[1] = 0u;
                tcj_drift_calc(&ref_cp, tcj_mono_ns(), &cam_tc, &dr);
                d->drift_frames = dr.drift_frames;
                d->drift_ms     = dr.drift_ms;
                d->drift_ppm    = dr.drift_ppm;
                if (cam_tc.valid != 0u)          disp_tc = cam_tc;
                else if (dr.expected_tc.valid)   disp_tc = dr.expected_tc;
            } else if (mode == TCJ_ROW_LTC_MON && d->mon_tc.valid != 0u) {
                tcj_copy_tc_from_vol(&disp_tc, &d->mon_tc);
            }

            if (d->jam_card_until_ms != 0u && (i32)(now_ms - d->jam_card_until_ms) >= 0) {
                d->jam_card_until_ms = 0u;
                volatile struct natv_bus *nb = tcj_natv_bus();
                if (nb) (void)natv_clear_card(nb, NATV_SRC_TC_JAM);
            }

            if (__atomic_load_n(&d->natv_minimized, __ATOMIC_ACQUIRE) == 0u &&
                d->jam_card_until_ms == 0u) {
                if (mode == TCJ_ROW_SYNC_FOLLOWER || mode == TCJ_ROW_SYNC_LEADER) {
                    tcj_publish_sync_rec_card(d, mode);
                } else if (mode == TCJ_ROW_LTC_MON ||
                           (mode == TCJ_ROW_LTC_JAM && ltc_jammed_in == 0u) ||
                           (mode == TCJ_ROW_AUTO_DRIFT && ltc_jammed_in == 0u)) {
                    struct tcj_timecode mon_cp;
                    tcj_copy_tc_from_vol(&mon_cp, &d->mon_tc);
                    const struct tcj_timecode *mtc = (mon_cp.valid != 0u) ? &mon_cp : (const struct tcj_timecode *)0;
                    tcj_publish_monitor_card(d, mode, mtc, peak_l_pct, peak_r_pct,
                                             d->ltc_consec, (d->ltc_consec >= TCJ_LTC_LOCK_FRAMES) ? 1u : 0u,
                                             io.aud_backend);
                }
            }
            tcj_publish_pill(d, mode, &disp_tc);
            tcj_publish_hud(d, mode);
        }

        tcj_sleep_ms(16u);
    }

    /* Clean teardown: close UDP RX/TX sockets & RO audio map, clear NATV, unmap scratch! */
    tcj_udp_close(d, &io);
    tcj_udp_tx_close(d, &io);
    tcj_aud_close_ro(&io);
    d->aud_backend       = TCJ_AUD_NONE;
    d->active_mode       = TCJ_ROW_OFF;
    d->state             = TCJ_STATE_OFF;
    d->jam_card_until_ms = 0u;
    tcj_natv_clear_all();
    tcj_publish_hud(d, TCJ_ROW_OFF);
    tcj_free_scratch(d, sc);
    __atomic_store_n(&d->worker_state, TCJ_WORKER_STOPPED, __ATOMIC_RELEASE);
    d->worker_exits++;
    return (void *)0;
}

/* =========================================================================
 * Level 37 Menu Callbacks (Exact Ver. 2.01 ABI + Lock-Free tcj_get()!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), noinline, used))
#endif
u32 tcj_avail(void) {
    volatile struct tcj_data *d = D();
    if (d && __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        tcj_ensure_labels(d);
    }
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% Lock-Free: 0 svc, 0 bl, 0 blr! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), noinline, used))
#endif
u32 tcj_get(void) {
    volatile struct tcj_data *d = D();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= TCJ_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m < TCJ_NROWS) ? m : 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), noinline, used))
#endif
u32 tcj_set(u32 idx) {
    volatile struct tcj_data *d = D();
    if (d && idx < TCJ_NROWS) {
        __atomic_store_n(&d->staged, idx + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), noinline, used))
#endif
u32 tcj_commit(u32 alias) {
    volatile struct tcj_data *d = D();
    if (!d) return 0u;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        tcj_ensure_labels(d);
    }
    u32 st  = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 row = TCJ_NROWS;
    for (u32 k = 0u; k < TCJ_NROWS; k++) {
        if (TCJ_ALIASES[k] == alias) { row = k; break; }
    }
    if (row >= TCJ_NROWS && st >= 1u && st <= TCJ_NROWS) {
        row = st - 1u;
    }
    if (row >= TCJ_NROWS) return 0u;

    d->commits++;
    d->last = TCJ_ALIASES[row];
    __atomic_store_n(&d->ui_mode,  row, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, row, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_seq,  d->req_seq + 1u, __ATOMIC_RELEASE);

    if (row == TCJ_ROW_OFF) {
        d->state = TCJ_STATE_OFF;
        tcj_natv_clear_all();
        tcj_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_SLATE, "TIMECODE JAM-SYNC OFF");
        return 1u;
    }

    __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
    volatile struct natv_bus *nb = tcj_natv_bus();
    if (nb && __atomic_load_n(&nb->magic, __ATOMIC_ACQUIRE) == NATV_MAGIC) {
        __atomic_store_n(&d->natv_action_seq,
                         (u32)__atomic_load_n(&nb->action_seq, __ATOMIC_ACQUIRE),
                         __ATOMIC_RELEASE);
    }

    u32 ws = __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE);
    if (ws == TCJ_WORKER_STOPPED) {
        u32 exp = TCJ_WORKER_STOPPED;
        if (__atomic_compare_exchange_n(&d->worker_state, &exp, TCJ_WORKER_STARTING,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u || !tcj_spawn_worker()) {
                __atomic_store_n(&d->worker_state, TCJ_WORKER_STOPPED, __ATOMIC_RELEASE);
                if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) d->err = TCJ_ERR_PTHREAD;
            }
        }
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), noinline, used))
#endif
u32 tcj_cond(void) {
    volatile struct tcj_data *d = D();
    if (d && __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        tcj_ensure_labels(d);
    }
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Clean L38 Put-Back hook invoked by reclaim_pb_loader at H+0x34 BEFORE unmapping pb_block! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.7putback"), noinline, used))
#endif
void tcj_putback(void) {
    volatile struct tcj_data *d = D();
    if (!d) return;
    __atomic_store_n(&d->req_mode, TCJ_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->ui_mode,  TCJ_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u,          __ATOMIC_RELEASE);
    for (u32 step = 0u; step < 40u; step++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == TCJ_WORKER_STOPPED) {
            break;
        }
        tcj_sleep_ms(10u);
    }
    tcj_natv_clear_all();
}
