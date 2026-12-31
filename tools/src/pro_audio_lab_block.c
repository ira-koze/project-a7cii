/*
 * pro_audio_lab_block.c — Wave 31 Track 2: Pro Audio Lab & SMPTE ST 12-1 LTC Timecode Generator
 *                         (`pro_audio_lab_c2_v1`, Cinema Lab Tab 0 G02 Slot #16 of 18)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Resource Allocation (100% Ver. 2.01 Verified, 0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05AAEA10 (didx=0x03B4 >= 0x200, grp=935 < 1425, sid=0x379E,
 *                  en9=0->1, scr=0x00B2->0x02E1, stmv=(1,1), dead parent cont 0x03B3 v4c=0/v4e=0)
 *   - 7 Contiguous Dead Iconless Rows: 0x05A690B0..0x05A69500 (aliases 2943..2949)
 *                  (native grp=935, 0 RB-tree rebinds, 0 clab_rel_ptrs, 0 live-leaf owners,
 *                  ic0c=0xFFFFFFFF, ic48=0xFFFFFFFFFFFFFFFF!)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave, 0 libObj vtable hooks!
 *   - OffBitmap  : Standardized 6-arg peer hook at hdr.e_hook (+0x34), magic 0x4C445541 ('AUDL')
 *                  dispatched lock-free via LEAF_VA + 0xA8 (Porter-Duff UNDER Sony HUD!)
 *   - Toast Bus  : Lock-free UXMB v1 priority toast bus (UX_SRC_AUDIO = 27u)
 *   - Safety     : 100% RAM-Only, 0 NVRAM, 0 NAND, 0 paid licenses, 0 FP-arith, 0 ADRP, 0 LSE,
 *                  bounded < 512 KB lazy anonymous SYS_mmap scratch (mmap_live == 0 on Off/L38!),
 *                  safe non-blocking read-only ALSA PCM tap (never locks recording),
 *                  isolated /DCIM/106AUDIO/{CAL_1KHZ.WAV, LTC_NNNN.WAV, LTC_NNNN.JSON} (0 PII!).
 */
#include "pro_audio_lab_core.h"
#if (defined(_WIN32) || defined(__x86_64__)) && !defined(HOST_TEST)
#define HOST_TEST 1
#include "fsys_sd_common.h"
#undef HOST_TEST
#else
#include "fsys_sd_common.h"
#endif

typedef au_u8  u8;
typedef au_u16 u16;
typedef au_u32 u32;
typedef au_u64 u64;
typedef au_i16 i16;
typedef au_i32 i32;

#ifndef AUDIO_SKIP_DSP_IMPL
#include "pro_audio_dsp.c"
#endif

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);
typedef void  (*aud_lvl_ipc_t)(const u8 *peak_reset, u32 out_words[10]);
typedef u32   (*fsys_get_mount_drives_t)(void);
typedef int   (*fsys_get_drive_letter_t)(const char *dev);
typedef int   (*fsys_mkdir_t)(const char *path);
typedef int   (*fsys_open_t)(const char *path, void **out_hdl, u32 flags);
typedef int   (*fsys_write_t)(void *hdl, const void *buf, int size);
typedef int   (*fsys_flush_t)(void *hdl);
typedef int   (*fsys_close_t)(void *hdl);

/* Ver. 2.01 eSOL PrFILE2 libInfraFsys.so Fsys_Open flags (verified appFw.so:0x02E318C8/0x030711C0) */
#define AUD_FSYS_O_RDONLY  0x01u
#define AUD_FSYS_O_WRCREAT 0x0Eu /* write | create | trunc */

struct audio_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "pro_audio_lab_pool.h"
#else
#ifndef AUDIO_NLABELS
#define AUDIO_NLABELS 8u
static const u32 AUDIO_ALIASES[7] = { 2943u, 2944u, 2945u, 2946u, 2947u, 2948u, 2949u };
#endif
#endif
#include "bt_audio_bridge_abi.h"
#include "ux_toast_bus.h"
#include "natv_card_bus.h"

#define AUDIO_WORKER_STOPPED     0u
#define AUDIO_WORKER_STARTING    1u
#define AUDIO_WORKER_RUNNING     2u

/* Verified Ver. 2.01 LiveView shooting screen IDs (LCD 3:2 + EVF 4:3; excludes Menu/Fn/Dialogs/Playback) */
#define AUDIO_LCD_SID_MASK       0x00805A2Du
#define AUDIO_EVF_SID_MASK       0x01002412u
#define AUDIO_TOAST_DUR_MS       1800u

/*
 * Standardized 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
 * Exact peer ABI matched by xpan_stills_c2_v1 (`probe_peer_offbmp_hook()`):
 *   +0x00: magic    = 'AUDL' (0x4C445541)
 *   +0x04: version  = 1
 *   +0x08: base     = appFw.so load base
 *   +0x10: data     = 4 KB RW anonymous volatile control block
 *   +0x18: e_avail  = 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8!)
 *   +0x30: e_worker = audio_worker_main
 *   +0x34: e_hook   = audio_render_offbitmap
 */
struct audio_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08 */
    u64 data;           /* +0x10 */
    u32 e_avail;        /* +0x18: 0x40 */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: audio_worker_main */
    u32 e_hook;         /* +0x34: audio_render_offbitmap */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct audio_hdr) == 0x40u, "audio_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct audio_hdr, magic)    == 0x00u, "hdr.magic");
_Static_assert(__builtin_offsetof(struct audio_hdr, version)  == 0x04u, "hdr.version");
_Static_assert(__builtin_offsetof(struct audio_hdr, base)     == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct audio_hdr, data)     == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct audio_hdr, e_avail)  == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct audio_hdr, e_worker) == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct audio_hdr, e_hook)   == 0x34u, "hdr.e_hook");

#define AUDIO_SCRATCH_MMAP_BYTES (((sizeof(aud_scratch_t)) + 4095ULL) & ~4095ULL)
_Static_assert(AUDIO_SCRATCH_MMAP_BYTES < 512ULL * 1024ULL, "mmap scratch must be < 512 KB");

/*
 * 4 KB anonymous RW volatile control region (H.data).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 diagnostics.
 */
struct audio_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 mode;               /* +0x24 (dw[9]): 0..5 (aud_mode_t) */
    u32 ltc_fps_mode;       /* +0x28 (dw[10]): 0=23.976, 1=25, 2=29.97 */
    u32 ready_seq;          /* +0x2c (dw[11]): bumped on meter update; 0 when inactive */
    u32 drawn_seq;          /* +0x30 (dw[12]): last ready_seq rendered */
    u32 frames_analyzed;    /* +0x34 (dw[13]) */
    u32 frames_blitted;     /* +0x38 (dw[14]) */
    u32 wav_exports;        /* +0x3c (dw[15]): CAL_1KHZ.WAV writes */
    u32 ltc_exports;        /* +0x40 (dw[16]): LTC_NNNN.WAV + JSON writes */
    u32 alsa_reads;         /* +0x44 (dw[17]): successful non-blocking ALSA PCM reads */
    u32 mmap_live;          /* +0x48 (dw[18]): live anonymous mmap count (0 when Off/L38!) */
    u32 toast_deferred;     /* +0x4c (dw[19]): Menu-safe toast deferrals while Menu open */

    /* 0x50+: Extended volatile state */
    u32 cal_req;            /* 1 = pending 1 kHz -20dB CAL_1KHZ.WAV synthesis */
    u32 ltc_req;            /* 1 = pending SMPTE ST 12-1 LTC_NNNN.WAV + JSON synthesis */
    u32 clip_clear_req;     /* 1 = reset persistent CLIP! latches cleanly */
    u32 pending_toast;      /* 1 = deferred UXMB toast waiting for LiveView */
    u32 pending_accent;
    u32 alsa_fallbacks;
    u32 worker_spawns;
    u32 worker_exits;
    u32 wakeup_calls;
    u32 last_sid;
    u32 last_sm;
    u32 ui_reading;         /* Dekker reader guard: 1 while OffBitmap reads scratch->scope */
    u32 meter_seqlock;      /* even = stable, odd = writer updating meter */
    u32 ltc_seq;            /* monotonic LTC file counter (1..9999) */
    u32 last_io_errno;
    u32 cp_ipc_div;         /* Rate-limit CP audio IPC fallback to <= 10 Hz (0 contention!) */

    u64 scratch_ptr;        /* volatile pointer to lazy aud_scratch_t (0 when unmapped!) */
    u64 libobj_base;

    aud_meter_state_t meter;
    char pending_toast_msg[48];
    char last_export_path[96];
    u64  rec[2u * AUDIO_NLABELS];
    /* Wave 41/45: NATV dual-meter bottom strip & unlatched one-shot export radio state */
    u32  natv_strip_hidden;
    u32  natv_last_seq;
    u32  meter_mode;
    u32  ui_radio;
    /* Wave 49 Track 49D: Real-Time Safety Track (-12 dB Ch 2) + Peak Limiter ('BTAB'/'BDSP') */
    u32  safety_dsp_mode;
    u32  btab_linked;
    u32  dsp_lim_slots;
    u32  dsp_slots_proc;
    u32  btab_poll_div;
};

_Static_assert(__builtin_offsetof(struct audio_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct audio_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct audio_data, mode)         == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct audio_data, ready_seq)    == 0x2cu, "dw[11] ready_seq");
_Static_assert(__builtin_offsetof(struct audio_data, mmap_live)    == 0x48u, "dw[18] mmap_live");
_Static_assert(sizeof(struct audio_data) <= 4096u, "audio_data must fit in 4 KB control page");

/* Pure Ver. 2.01 fused REC status & eSOL PrFILE2 SD drive/path helpers (Host + Target shared!) */
static inline u32 aud_fuse_rec_status3(u32 master, u32 procam, u32 slot1) {
    if (master == 3u || procam == 3u || slot1 == 3u) return 3u;
    if (master == 2u || procam == 2u || slot1 == 2u) return 2u;
    if (master == 1u || procam == 1u || slot1 == 1u) return 1u;
    if (master == 4u || procam == 4u || slot1 == 4u) return 4u;
    return 0u;
}

static inline u32 aud_is_rec_active(u32 rst) {
    return (rst == 1u || rst == 2u || rst == 3u) ? 1u : 0u;
}

/* Lock-free Ver. 2.01 LiveView screen classifier & ScreenManager z-order resolver */
static u32 aud_is_liveview_sid(u32 sid) {
    if (sid < 32u && ((((AUDIO_LCD_SID_MASK | AUDIO_EVF_SID_MASK) >> sid) & 1u) != 0u)) {
        return 1u;
    }
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static u32 aud_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                      const volatile u64 *ctrl3,
                                      const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !aud_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !aud_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !aud_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4b7u;
}

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct audio_hdr H = {
    AUDL_MAGIC, AUDL_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, AUDL_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct audio_data *)H.data)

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

static void sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)sc2(101, (long)&ts, 0L); /* SYS_nanosleep */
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
    u32 master = 0u, procam = 0u, slot1 = 0u;
    if (prologue_ok(H.base, APPFW_REC_MASTER_FN, G_REC_MASTER, 5u)) {
        master = *(const volatile u32 *)(H.base + APPFW_REC_MASTER_OFF);
    }
    if (prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) {
        procam = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
    }
    if (prologue_ok(H.base, APPFW_REC_SLOT1_FN, G_REC_SLOT1, 5u)) {
        slot1 = *(const volatile u32 *)(H.base + APPFW_REC_SLOT1_OFF);
    }
    return aud_fuse_rec_status3(master, procam, slot1);
}

static u32 read_active_sid(void) {
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    return aud_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static void read_camera_smpte_tc(u32 fps_mode, aud_smpte_tc_t *out_tc) {
    u32 w0 = 0u, w1 = 0u, w2 = 0u, w3 = 0u;
    if (H.base >= 0x10000ULL && prologue_ok(H.base, APPFW_GETTER_SMPTE_TC, G_SMPTE_TC, 5u)) {
        const volatile u32 *tc = (const volatile u32 *)(H.base + APPFW_SMPTE_TC_OFF);
        w0 = tc[0]; w1 = tc[1]; w2 = tc[2]; w3 = tc[3];
    }
    aud_smpte_decode_sony_ram(w0, w1, w2, w3, fps_mode, out_tc);
}

static void request_appfw_redraw(void) {
    volatile struct audio_data *d = DATA();
    if (H.base < 0x10000ULL) return;
    if (!prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->wakeup_calls++;
            return;
        }
    }
}

static aud_scratch_t *alloc_scratch_anon(volatile struct audio_data *d) {
    long p = sc6(222 /* SYS_mmap */, 0, (long)AUDIO_SCRATCH_MMAP_BYTES,
                 3 /* PROT_READ|PROT_WRITE */, 0x22 /* MAP_PRIVATE|MAP_ANON */, -1, 0);
    if ((p & 0xfffL) != 0L || (u64)p >= 0xfffffffffffff000ULL || (u64)p < 0x10000ULL) {
        return 0;
    }
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (aud_scratch_t *)(u64)p;
}

static void free_scratch_anon(volatile struct audio_data *d, aud_scratch_t *sc) {
    if (sc) {
        (void)sc2(215 /* SYS_munmap */, (long)(u64)sc, (long)AUDIO_SCRATCH_MMAP_BYTES);
        u32 cur = __atomic_load_n(&d->mmap_live, __ATOMIC_ACQUIRE);
        while (cur > 0u) {
            if (__atomic_compare_exchange_n(&d->mmap_live, &cur, cur - 1u, 0,
                                            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                break;
            }
        }
    }
}

static void audio_emit_toast(const char *msg, u32 accent) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_AUDIO, UX_PRIO_ACTION, accent, AUDIO_TOAST_DUR_MS,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
        request_appfw_redraw();
    }
}
static volatile struct natv_bus *audio_natv_bus(void) {
    return (H.base >= 0x10000ULL) ? natv_discover_bus(H.base) : (volatile struct natv_bus *)0;
}

/* Fail-closed volatile RAM bridge to avcam_bt_audio_c2_v1 ('BTAB' + 'BDSP' @ 0x40146B000).
 * Normal WB /dev/mem mapping matches av-cam.bin coherently; writes ZERO bytes unless BOTH
 * BTAB v1 and BDSP v1 magics are verified live, and unmaps + closes immediately! */
__attribute__((noinline))
static int audio_btab_set_dsp_mode(u32 new_mode, u32 *out_lim_slots, u32 *out_slots_proc) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    if (new_mode > BTAB_DSP_MODE_MAX) return 0;
    long fd = sc3(56 /* SYS_openat */, -100, (long)s_mem, 2 /* O_RDWR */);
    if (fd < 0) return 0;
    long m = sc6(222 /* SYS_mmap */, 0, 4096L, 3 /* PROT_READ|PROT_WRITE */, 1 /* MAP_SHARED */,
                 fd, (long)(BTAB_AVCAM_PHYS_BASE + (u64)BTAB_MBOX_PAGE));
    int ok = 0;
    if ((m & 0xfffL) == 0L && (u64)m >= 0x10000ULL && (u64)m < 0xfffffffffffff000ULL) {
        volatile struct btab_mailbox *mb =
            (volatile struct btab_mailbox *)((u64)m + (u64)BTAB_MBOX_PAGE_REL);
        const volatile struct btab_dsp_telem *tm =
            (const volatile struct btab_dsp_telem *)((u64)m + (u64)BTAB_DSP_PAGE_REL);
        if (mb->magic == BTAB_MAGIC && mb->version == BTAB_VERSION &&
            tm->magic == BTAB_DSP_MAGIC && tm->version == BTAB_DSP_VERSION) {
            __atomic_store_n(&mb->dsp_mode, new_mode, __ATOMIC_RELEASE);
            __asm__ volatile("dsb ish" ::: "memory");
            if (out_lim_slots)  *out_lim_slots  = tm->lim_slots;
            if (out_slots_proc) *out_slots_proc = tm->slots_processed;
            ok = 1;
        }
        (void)sc2(215 /* SYS_munmap */, m, 4096L);
    }
    (void)sc1(57 /* SYS_close */, fd);
    return ok;
}

__attribute__((noinline))
static int audio_btab_poll_ro(u32 *out_dsp_mode, u32 *out_lim_slots, u32 *out_slots_proc) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    long fd = sc3(56 /* SYS_openat */, -100, (long)s_mem, 0 /* O_RDONLY */);
    if (fd < 0) return 0;
    long m = sc6(222 /* SYS_mmap */, 0, 4096L, 1 /* PROT_READ */, 1 /* MAP_SHARED */,
                 fd, (long)(BTAB_AVCAM_PHYS_BASE + (u64)BTAB_MBOX_PAGE));
    int ok = 0;
    if ((m & 0xfffL) == 0L && (u64)m >= 0x10000ULL && (u64)m < 0xfffffffffffff000ULL) {
        const volatile struct btab_mailbox *mb =
            (const volatile struct btab_mailbox *)((u64)m + (u64)BTAB_MBOX_PAGE_REL);
        const volatile struct btab_dsp_telem *tm =
            (const volatile struct btab_dsp_telem *)((u64)m + (u64)BTAB_DSP_PAGE_REL);
        if (mb->magic == BTAB_MAGIC && mb->version == BTAB_VERSION &&
            tm->magic == BTAB_DSP_MAGIC && tm->version == BTAB_DSP_VERSION) {
            if (out_dsp_mode)   *out_dsp_mode   = __atomic_load_n(&mb->dsp_mode, __ATOMIC_ACQUIRE);
            if (out_lim_slots)  *out_lim_slots  = tm->lim_slots;
            if (out_slots_proc) *out_slots_proc = tm->slots_processed;
            ok = 1;
        }
        (void)sc2(215 /* SYS_munmap */, m, 4096L);
    }
    (void)sc1(57 /* SYS_close */, fd);
    return ok;
}

/* Real ILCE-7CM2 Ver. 2.01 has NO /dev/snd/pcm* ALSA capture nodes; skipping /dev/snd opens
 * eliminates unnecessary syscalls & any risk of blocking Sony's audio HAL! */
static u32 audio_read_pcm_nonblock(i16 *out_lr, u32 max_frames, long *pcm_fd_io) {
    (void)out_lr; (void)max_frames; (void)pcm_fd_io;
    return 0u;
}

static void audio_close_pcm_tap(long *pcm_fd_io) {
    *pcm_fd_io = -1;
}

static int camera_runtime_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    return (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) >= 0x10000ULL) ? 1 : 0;
}

static int audio_live_ui_ready(void) {
    return camera_runtime_ready();
}

static int dlsym_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    return (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) ? 1 : 0;
}

/* Read live Ver. 2.01 audio levels (0..16 steps -> -48..0 dBFS, 100% read-only, 0 NVRAM, ZERO FREEZE!):
 *   1. PRIMARY (ZERO CP IPC, LOCK-FREE RAM): Read Sony's live appFw RAM audio PRM getters
 *      0x07E827F8/0x07E82818 (ch1/2 lvl) & 0x07E82878/0x07E82898 (ch1/2 pk) populated continuously
 *      by Sony's own 0x030D35C8 monitor thread! Zero OSAL BB contention with Thermal Shield 0x92840747!
 *   2. GENTLE <=10 Hz FALLBACK: Only if RAM meters are all zero AND rate-limiter allows (every 100 ms
 *      max, NEVER at 45 Hz!), issue read-only CP Peak Detect IPC 0x034C7358 (peak_reset=0). */
__attribute__((noinline))
static int audio_read_cp_levels(volatile struct audio_data *d, u32 *out_ll, u32 *out_lr, u32 *out_pl, u32 *out_pr) {
    *out_ll = 0u; *out_lr = 0u; *out_pl = 0u; *out_pr = 0u;
    if (H.base < 0x10000ULL) return 0;

    if (prologue_ok(H.base, APPFW_GETTER_AUD_CH1_LVL, G_AUD_CH1_LVL, 5u) &&
        prologue_ok(H.base, APPFW_GETTER_AUD_CH2_LVL, G_AUD_CH2_LVL, 5u) &&
        prologue_ok(H.base, APPFW_GETTER_AUD_CH1_PK,  G_AUD_CH1_PK,  5u) &&
        prologue_ok(H.base, APPFW_GETTER_AUD_CH2_PK,  G_AUD_CH2_PK,  5u)) {
        u32 ll = *(const volatile u32 *)(H.base + APPFW_AUD_CH1_LVL_OFF);
        u32 lr = *(const volatile u32 *)(H.base + APPFW_AUD_CH2_LVL_OFF);
        u32 pl = *(const volatile u32 *)(H.base + APPFW_AUD_CH1_PK_OFF);
        u32 pr = *(const volatile u32 *)(H.base + APPFW_AUD_CH2_PK_OFF);
        if (ll <= 16u && lr <= 16u && pl <= 16u && pr <= 16u && (ll | lr | pl | pr) != 0u) {
            *out_ll = ll; *out_lr = lr; *out_pl = pl; *out_pr = pr;
            d->cp_ipc_div = 0u;
            return 1;
        }
    }

    /* Rate-limit fallback CP IPC 0x034C7358 to every 2nd 50 ms tick (<= 10 Hz max!) */
    if (d->cp_ipc_div > 0u) {
        d->cp_ipc_div--;
        return 0;
    }
    d->cp_ipc_div = 1u;

    if (camera_runtime_ready() && prologue_ok(H.base, APPFW_GET_AUDIO_LEVEL_IPC, G_AUD_LVL_IPC, 6u)) {
        u8 peak_reset = 0u; /* strictly read-only: never clears Sony's native peak hold */
        u32 out[10];
        for (u32 i = 0u; i < 10u; ++i) out[i] = 0u;
        APPFW_FN(aud_lvl_ipc_t, APPFW_GET_AUDIO_LEVEL_IPC)(&peak_reset, out);
        if (out[0] == 0u && out[2] <= 16u && out[3] <= 16u && out[6] <= 16u && out[7] <= 16u) {
            *out_ll = out[2];
            *out_lr = out[3];
            *out_pl = out[6];
            *out_pr = out[7];
            return 1;
        }
    }
    return 0;
}

static int audio_write_all_fd(long fd, const void *buf, u32 len) {
    const u8 *p = (const u8 *)buf;
    u32 off = 0u;
    while (off < len) {
        long w = sc3(64 /* SYS_write */, fd, (long)(p + off), (long)(len - off));
        if (w <= 0) return 0;
        off += (u32)w;
    }
    return 1;
}

static const char *audio_find_dcim_root(void) {
    static const char roots[5][16] = {
        "/mnt/sd/DCIM",
        "/mnt/sd0/DCIM",
        "/mnt/sd1/DCIM",
        "/mnt/sd2/DCIM",
        "/DCIM",
    };
    for (u32 i = 0u; i < 5u; ++i) {
        /* AArch64 Linux: O_RDONLY (0) | O_DIRECTORY (0x4000); 0x10000 is O_DIRECT on arm64! */
        long dfd = sc3(56 /* SYS_openat */, -100, (long)roots[i], 0x4000);
        if (dfd >= 0) {
            (void)sc1(57, dfd);
            return roots[i];
        }
    }
    return 0;
}

/* Ver. 2.01 Sony eSOL PrFILE2 SD card filesystem API (`libInfraFsys.so`, linked by `appFw.so`!).
 * ILCE-7CM2 does NOT mount SD in Linux VFS (/proc/mounts has 0 /mnt/sd entries). */
struct audio_fsys_api {
    fsys_cmn_getdrv_fn_t    get_drive_letter;
    fsys_cmn_getmnt_fn_t    get_mount_drives;
    fsys_cmn_findfirst_fn_t find_first;
    fsys_mkdir_t            mkdir_fn;
    fsys_open_t             open_fn;
    fsys_write_t            write_fn;
    fsys_flush_t            flush_fn;
    fsys_close_t            close_fn;
};

__attribute__((noinline))
static int audio_fsys_resolve(struct audio_fsys_api *api) {
    static const char s_gdl[]   = "Fsys_GetDriveLetter";
    static const char s_gmd[]   = "Fsys_GetMountDrives";
    static const char s_ff[]    = "Fsys_FindFirst";
    static const char s_mkdir[] = "Fsys_Mkdir";
    static const char s_open[]  = "Fsys_Open";
    static const char s_write[] = "Fsys_Write";
    static const char s_flush[] = "Fsys_Flush";
    static const char s_close[] = "Fsys_Close";
    if (dlsym_ready()) {
        dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
        api->get_drive_letter = (fsys_cmn_getdrv_fn_t)dl(0, s_gdl);
        api->get_mount_drives = (fsys_cmn_getmnt_fn_t)dl(0, s_gmd);
        api->find_first       = (fsys_cmn_findfirst_fn_t)dl(0, s_ff);
        api->mkdir_fn         = (fsys_mkdir_t)dl(0, s_mkdir);
        api->open_fn          = (fsys_open_t)dl(0, s_open);
        api->write_fn         = (fsys_write_t)dl(0, s_write);
        api->flush_fn         = (fsys_flush_t)dl(0, s_flush);
        api->close_fn         = (fsys_close_t)dl(0, s_close);
    } else {
        volatile u64 *z = (volatile u64 *)api;
        for (u32 i = 0u; i < (u32)(sizeof(*api) / sizeof(u64)); ++i) z[i] = 0ULL;
    }
    int rdy = camera_runtime_ready();
    if (!api->get_drive_letter) {
        api->get_drive_letter = (fsys_cmn_getdrv_fn_t)fsys_cmn_plt_fallback(
            H.base, rdy, FSYS_V201_PLT_GET_DRV, FSYS_V201_GOT_GET_DRV);
    }
    if (!api->find_first) {
        api->find_first = (fsys_cmn_findfirst_fn_t)fsys_cmn_plt_fallback(
            H.base, rdy, FSYS_V201_PLT_FIND_FIRST, FSYS_V201_GOT_FIND_FIRST);
    }
    if (!api->mkdir_fn) {
        api->mkdir_fn = (fsys_mkdir_t)fsys_cmn_plt_fallback(
            H.base, rdy, FSYS_V201_PLT_MKDIR, FSYS_V201_GOT_MKDIR);
    }
    if (!api->open_fn) {
        api->open_fn = (fsys_open_t)fsys_cmn_plt_fallback(
            H.base, rdy, FSYS_V201_PLT_OPEN, FSYS_V201_GOT_OPEN);
    }
    if (!api->write_fn) {
        api->write_fn = (fsys_write_t)fsys_cmn_plt_fallback(
            H.base, rdy, FSYS_V201_PLT_WRITE, FSYS_V201_GOT_WRITE);
    }
    if (!api->close_fn) {
        api->close_fn = (fsys_close_t)fsys_cmn_plt_fallback(
            H.base, rdy, FSYS_V201_PLT_CLOSE, FSYS_V201_GOT_CLOSE);
    }
    return (api->get_drive_letter && api->mkdir_fn && api->open_fn && api->write_fn && api->close_fn) ? 1 : 0;
}

/* Wave 45 canonical 3-Tier zero-NAND SD drive resolver (fsys_sd_common.h) */
static char audio_fsys_sd_drive(const struct audio_fsys_api *api) {
    const volatile u8 *slots = prologue_ok(H.base, FSYS_V201_GETTER_MEDIA_SLOTS, G_MEDIA_SLOTS, 5u)
                             ? (const volatile u8 *)(H.base + FSYS_V201_MEDIA_SLOTS_OFF)
                             : (const volatile u8 *)0;
    return fsys_resolve_sd_drive_v45_ff(api->get_drive_letter, api->get_mount_drives,
                                        slots, api->find_first);
}

static int audio_write_all_fsys(fsys_write_t wfn, void *hdl, const void *buf, u32 len) {
    const u8 *p = (const u8 *)buf;
    u32 off = 0u;
    while (off < len) {
        u32 chunk = len - off;
        if (chunk > 32768u) chunk = 32768u;
        int w = wfn(hdl, (const void *)(p + off), (int)chunk);
        if (w <= 0) return 0;
        off += (u32)w;
    }
    return 1;
}

static void audio_fsys_ensure_aud_dirs(const struct audio_fsys_api *api, char drv) {
    char p[40];
    (void)fsys_cmn_build_path(p, (u32)sizeof(p), drv, "/DCIM", 0);
    (void)api->mkdir_fn(p);
    (void)fsys_cmn_build_path(p, (u32)sizeof(p), drv, "/DCIM/106AUDIO", 0);
    (void)api->mkdir_fn(p);
}

static int audio_export_cal_1khz_wav(volatile struct audio_data *d, aud_scratch_t *sc) {
    if (aud_is_rec_active(read_rec_status())) { d->last_io_errno = 16u /* EBUSY */; return 0; }

    u32 total_frames = AUD_CAL_TOTAL_FRAMES;
    u32 data_bytes   = total_frames * 4u;
    u8 hdr44[44];
    aud_write_wav_header(hdr44, AUD_SAMPLE_RATE, 2u, data_bytes);

    char path[96];
    struct audio_fsys_api fs;
    if (audio_fsys_resolve(&fs)) {
        char drv = audio_fsys_sd_drive(&fs);
        if (drv == '\0') { d->last_io_errno = 2u; return 0; }
        audio_fsys_ensure_aud_dirs(&fs, drv);
        (void)fsys_cmn_build_path(path, (u32)sizeof(path), drv, "/DCIM/106AUDIO", "CAL_1KHZ.WAV");
        void *hdl = 0;
        int rc = fs.open_fn(path, &hdl, AUD_FSYS_O_WRCREAT);
        if (rc != 0 || !hdl) { d->last_io_errno = (u32)(rc ? -rc : 5); return 0; }
        int ok = audio_write_all_fsys(fs.write_fn, hdl, hdr44, 44u);
        u32 phase = 0u, rem = total_frames;
        u32 chunk_frames = AUD_WAV_CHUNK_SAMPLES / 2u;
        while (ok && rem > 0u) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) { ok = 0; break; }
            u32 take = (rem > chunk_frames) ? chunk_frames : rem;
            aud_cal_1khz_fill_stereo(sc->wav_out, take, &phase);
            ok = audio_write_all_fsys(fs.write_fn, hdl, sc->wav_out, take * 4u);
            rem -= take;
        }
        if (ok && fs.flush_fn) (void)fs.flush_fn(hdl);
        (void)fs.close_fn(hdl);
        if (ok) {
            for (u32 i = 0u; i < sizeof(d->last_export_path); ++i) d->last_export_path[i] = path[i];
            d->last_io_errno = 0u;
        } else {
            d->last_io_errno = 5u;
        }
        return ok;
    }

    /* POSIX fallback ONLY when libInfraFsys.so is absent (offline QEMU / synthetic harness) */
    const char *dcim = audio_find_dcim_root();
    if (!dcim) { d->last_io_errno = 2u; return 0; }
    u32 p = 0u;
    p = aud_app_str(path, p, sizeof(path), dcim);
    p = aud_app_str(path, p, sizeof(path), "/106AUDIO");
    (void)sc3(34 /* SYS_mkdirat */, -100, (long)path, 0755);
    p = aud_app_str(path, p, sizeof(path), "/CAL_1KHZ.WAV");
    long fd = sc4(56 /* SYS_openat */, -100, (long)path, 0x241, 0644);
    if (fd < 0) { d->last_io_errno = (u32)(-fd); return 0; }
    int ok = audio_write_all_fd(fd, hdr44, 44u);
    u32 phase = 0u, rem = total_frames;
    u32 chunk_frames = AUD_WAV_CHUNK_SAMPLES / 2u;
    while (ok && rem > 0u) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) { ok = 0; break; }
        u32 take = (rem > chunk_frames) ? chunk_frames : rem;
        aud_cal_1khz_fill_stereo(sc->wav_out, take, &phase);
        ok = audio_write_all_fd(fd, sc->wav_out, take * 4u);
        rem -= take;
    }
    if (ok) (void)sc1(82 /* SYS_fsync */, fd);
    (void)sc1(57, fd);
    if (ok) {
        for (u32 i = 0u; i < sizeof(d->last_export_path); ++i) d->last_export_path[i] = path[i];
        d->last_io_errno = 0u;
    }
    return ok;
}

static void audio_fmt_ltc_names(u32 n, char wname[20], char jname[20]) {
    wname[0] = 'L'; wname[1] = 'T'; wname[2] = 'C'; wname[3] = '_';
    wname[4] = (char)('0' + ((n / 1000u) % 10u));
    wname[5] = (char)('0' + ((n / 100u)  % 10u));
    wname[6] = (char)('0' + ((n / 10u)   % 10u));
    wname[7] = (char)('0' + (n % 10u));
    wname[8] = '.'; wname[9] = 'W'; wname[10] = 'A'; wname[11] = 'V'; wname[12] = '\0';
    for (u32 i = 0u; i < 8u; ++i) jname[i] = wname[i];
    jname[8] = '.'; jname[9] = 'J'; jname[10] = 'S'; jname[11] = 'O'; jname[12] = 'N'; jname[13] = '\0';
}

static int audio_export_smpte_ltc_wav(volatile struct audio_data *d, aud_scratch_t *sc,
                                      const aud_smpte_tc_t *start_tc_in, u32 seq) {
    if (aud_is_rec_active(read_rec_status())) { d->last_io_errno = 16u /* EBUSY */; return 0; }

    char dirp[96], wavp[96], jsonp[96], wname[20], jname[20];
    u32 n = (seq == 0u) ? 1u : (seq % 10000u);
    if (n == 0u) n = 1u;

    u32 nframes = aud_ltc_clip_frame_count(start_tc_in->fps_mode, AUD_LTC_DURATION_SEC);
    u32 total_samples = (start_tc_in->fps_mode == (u32)AUD_FPS_25)
                      ? (nframes * 1920u)
                      : (start_tc_in->fps_mode == (u32)AUD_FPS_2997)
                        ? ((nframes * 8008u) / 5u)
                        : (nframes * 2002u);
    u8 hdr44[44];
    aud_write_wav_header(hdr44, AUD_SAMPLE_RATE, 1u, total_samples * 2u);

    struct audio_fsys_api fs;
    if (audio_fsys_resolve(&fs)) {
        char drv = audio_fsys_sd_drive(&fs);
        if (drv == '\0') { d->last_io_errno = 2u; return 0; }
        audio_fsys_ensure_aud_dirs(&fs, drv);
        /* Probe up to 32 existing LTC_NNNN.WAV slots so reboots never overwrite prior takes! */
        for (u32 probe = 0u; probe < 32u; ++probe) {
            audio_fmt_ltc_names(n, wname, jname);
            (void)fsys_cmn_build_path(wavp, (u32)sizeof(wavp), drv, "/DCIM/106AUDIO", wname);
            void *ph = 0;
            if (fs.open_fn(wavp, &ph, AUD_FSYS_O_RDONLY) == 0 && ph) {
                (void)fs.close_fn(ph);
                n = (n >= 9999u) ? 1u : (n + 1u);
            } else {
                break;
            }
        }
        audio_fmt_ltc_names(n, wname, jname);
        (void)fsys_cmn_build_path(wavp,  (u32)sizeof(wavp),  drv, "/DCIM/106AUDIO", wname);
        (void)fsys_cmn_build_path(jsonp, (u32)sizeof(jsonp), drv, "/DCIM/106AUDIO", jname);

        void *hdl = 0;
        int rc = fs.open_fn(wavp, &hdl, AUD_FSYS_O_WRCREAT);
        if (rc != 0 || !hdl) { d->last_io_errno = (u32)(rc ? -rc : 5); return 0; }
        int ok = audio_write_all_fsys(fs.write_fn, hdl, hdr44, 44u);
        aud_smpte_tc_t cur = *start_tc_in;
        aud_smpte_tc_t last_tc = cur;
        aud_ltc_mod_t mod;
        aud_ltc_mod_init(&mod, cur.fps_mode);
        au_u8 bits80[80];
        u32 written_samples = 0u;
        for (u32 fi = 0u; ok && fi < nframes; ++fi) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) { ok = 0; break; }
            last_tc = cur;
            aud_ltc_pack_frame_80(&cur, bits80);
            u32 ns = aud_ltc_modulate_frame(&mod, bits80, sc->wav_out, AUD_WAV_CHUNK_SAMPLES);
            ok = audio_write_all_fsys(fs.write_fn, hdl, sc->wav_out, ns * 2u);
            written_samples += ns;
            aud_smpte_tc_increment(&cur);
        }
        if (ok && fs.flush_fn) (void)fs.flush_fn(hdl);
        (void)fs.close_fn(hdl);
        if (!ok) { d->last_io_errno = 5u; return 0; }

        u32 jlen = aud_format_ltc_json(sc->json_buf, sizeof(sc->json_buf), wname,
                                       start_tc_in, &last_tc, nframes, written_samples);
        if (jlen > 0u) {
            void *jhdl = 0;
            if (fs.open_fn(jsonp, &jhdl, AUD_FSYS_O_WRCREAT) == 0 && jhdl) {
                (void)audio_write_all_fsys(fs.write_fn, jhdl, sc->json_buf, jlen);
                if (fs.flush_fn) (void)fs.flush_fn(jhdl);
                (void)fs.close_fn(jhdl);
            }
        }
        d->ltc_seq = n;
        for (u32 i = 0u; i < sizeof(d->last_export_path); ++i) d->last_export_path[i] = wavp[i];
        d->last_io_errno = 0u;
        return 1;
    }

    /* POSIX fallback ONLY when libInfraFsys.so is absent (offline QEMU / synthetic harness) */
    const char *dcim = audio_find_dcim_root();
    if (!dcim) { d->last_io_errno = 2u; return 0; }
    u32 dp = 0u;
    dp = aud_app_str(dirp, dp, sizeof(dirp), dcim);
    dp = aud_app_str(dirp, dp, sizeof(dirp), "/106AUDIO");
    (void)sc3(34 /* SYS_mkdirat */, -100, (long)dirp, 0755);
    audio_fmt_ltc_names(n, wname, jname);
    u32 wp = 0u;
    wp = aud_app_str(wavp, wp, sizeof(wavp), dirp);
    wp = aud_app_ch(wavp, wp, sizeof(wavp), '/');
    wp = aud_app_str(wavp, wp, sizeof(wavp), wname);
    u32 jp = 0u;
    jp = aud_app_str(jsonp, jp, sizeof(jsonp), dirp);
    jp = aud_app_ch(jsonp, jp, sizeof(jsonp), '/');
    jp = aud_app_str(jsonp, jp, sizeof(jsonp), jname);
    long fd = sc4(56, -100, (long)wavp, 0x241, 0644);
    if (fd < 0) { d->last_io_errno = (u32)(-fd); return 0; }
    int ok = audio_write_all_fd(fd, hdr44, 44u);
    aud_smpte_tc_t cur = *start_tc_in;
    aud_smpte_tc_t last_tc = cur;
    aud_ltc_mod_t mod;
    aud_ltc_mod_init(&mod, cur.fps_mode);
    au_u8 bits80[80];
    u32 written_samples = 0u;
    for (u32 fi = 0u; ok && fi < nframes; ++fi) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) { ok = 0; break; }
        last_tc = cur;
        aud_ltc_pack_frame_80(&cur, bits80);
        u32 ns = aud_ltc_modulate_frame(&mod, bits80, sc->wav_out, AUD_WAV_CHUNK_SAMPLES);
        ok = audio_write_all_fd(fd, sc->wav_out, ns * 2u);
        written_samples += ns;
        aud_smpte_tc_increment(&cur);
    }
    if (ok) (void)sc1(82, fd);
    (void)sc1(57, fd);
    if (!ok) return 0;
    u32 jlen = aud_format_ltc_json(sc->json_buf, sizeof(sc->json_buf), wname,
                                   start_tc_in, &last_tc, nframes, written_samples);
    if (jlen > 0u) {
        long jfd = sc4(56, -100, (long)jsonp, 0x241, 0644);
        if (jfd >= 0) {
            (void)audio_write_all_fd(jfd, sc->json_buf, jlen);
            (void)sc1(82, jfd);
            (void)sc1(57, jfd);
        }
    }
    for (u32 i = 0u; i < sizeof(d->last_export_path); ++i) d->last_export_path[i] = wavp[i];
    d->last_io_errno = 0u;
    return 1;
}

void *audio_worker_main(void *arg);

__attribute__((noinline))
static int spawn_audio_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (H.base < 0x10000ULL || H.e_worker == 0u || !dlsym_ready()) return 0;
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
    volatile struct audio_data *d = DATA();
    if (H.base < 0x10000ULL || !dlsym_ready()) return 2u;
    u64 a  = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = lb;

    for (u32 i = 0u; i < AUDIO_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + AUDIO_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + AUDIO_LABELS[i].va_b);
        if ((cur_a != AUDIO_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != AUDIO_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[AUDIO_NLABELS];
    for (u32 i = 0u; i < AUDIO_NLABELS; i++) {
        int id = mk((void *)table, AUDIO_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < AUDIO_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + AUDIO_LABELS[i].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + AUDIO_LABELS[i].va_b)) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(57, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

#else /* HOST_TEST stubs */
extern struct audio_data g_audio_host_data;
#define DATA() ((volatile struct audio_data *)&g_audio_host_data)

extern u32  audio_host_sysmode(void);
extern u32  audio_host_rec_status(void);
extern u32  audio_host_active_sid(void);
extern void audio_host_read_tc(u32 fps_mode, aud_smpte_tc_t *out_tc);
extern void audio_host_sleep_ms(u32 ms);
extern void audio_host_request_redraw(void);
extern aud_scratch_t *audio_host_scratch_alloc(void);
extern void audio_host_scratch_free(aud_scratch_t *sc);
extern u32  audio_host_read_pcm(i16 *out_lr, u32 max_frames);
extern int  audio_host_read_cp_levels(u32 *out_ll, u32 *out_lr, u32 *out_pl, u32 *out_pr);
extern int  audio_host_export_cal_wav(aud_scratch_t *sc);
extern int  audio_host_export_ltc_wav(aud_scratch_t *sc, const aud_smpte_tc_t *start_tc, u32 seq);
extern int  audio_host_spawn_worker(void);
extern u32  audio_host_label_make(void);
extern void audio_host_emit_toast(const char *msg, u32 accent);
extern int  audio_host_btab_set_dsp(u32 new_mode, u32 *out_lim_slots, u32 *out_slots_proc);
extern int  audio_host_btab_poll_ro(u32 *out_dsp_mode, u32 *out_lim_slots, u32 *out_slots_proc);

static u32  read_sysmode(void)       { return audio_host_sysmode(); }
static u32  read_rec_status(void)    { return audio_host_rec_status(); }
static u32  read_active_sid(void)    { return audio_host_active_sid(); }
static void read_camera_smpte_tc(u32 fm, aud_smpte_tc_t *t) { audio_host_read_tc(fm, t); }
static void sleep_ms(u32 ms)         { audio_host_sleep_ms(ms); }
static void request_appfw_redraw(void) { audio_host_request_redraw(); DATA()->wakeup_calls++; }
static int  spawn_audio_worker(void) { return audio_host_spawn_worker(); }
static u32  label_make(void)         { return audio_host_label_make(); }
static u32  audio_read_pcm_nonblock(i16 *out_lr, u32 max_f, long *fdp) { (void)fdp; return audio_host_read_pcm(out_lr, max_f); }
static void audio_close_pcm_tap(long *fdp) { *fdp = -1; }
static int  audio_read_cp_levels(volatile struct audio_data *d, u32 *ll, u32 *lr, u32 *pl, u32 *pr) { (void)d; return audio_host_read_cp_levels(ll, lr, pl, pr); }
static int  audio_export_cal_1khz_wav(volatile struct audio_data *d, aud_scratch_t *sc) { (void)d; return audio_host_export_cal_wav(sc); }
static int  audio_export_smpte_ltc_wav(volatile struct audio_data *d, aud_scratch_t *sc, const aud_smpte_tc_t *tc, u32 seq) {
    (void)d; return audio_host_export_ltc_wav(sc, tc, seq);
}
static aud_scratch_t *alloc_scratch_anon(volatile struct audio_data *d) {
    aud_scratch_t *sc = audio_host_scratch_alloc();
    if (sc) __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return sc;
}
static void free_scratch_anon(volatile struct audio_data *d, aud_scratch_t *sc) {
    if (sc) {
        audio_host_scratch_free(sc);
        if (d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    }
}
static void audio_emit_toast(const char *msg, u32 accent) {
    (void)ux_post_toast(0ULL, UX_SRC_AUDIO, UX_PRIO_ACTION, accent, AUDIO_TOAST_DUR_MS,
                        UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    audio_host_emit_toast(msg, accent);
}
static volatile struct natv_bus *audio_natv_bus(void) {
    return natv_discover_bus(0ULL);
}
static int audio_live_ui_ready(void) {
    return 1;
}
static int audio_btab_set_dsp_mode(u32 new_mode, u32 *out_lim_slots, u32 *out_slots_proc) {
    return audio_host_btab_set_dsp(new_mode, out_lim_slots, out_slots_proc);
}
static int audio_btab_poll_ro(u32 *out_dsp_mode, u32 *out_lim_slots, u32 *out_slots_proc) {
    return audio_host_btab_poll_ro(out_dsp_mode, out_lim_slots, out_slots_proc);
}
#endif

static void ensure_labels(void) {
    volatile struct audio_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static void ensure_worker_started(volatile struct audio_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) != 0u) return;
    u32 exp = AUDIO_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, AUDIO_WORKER_STARTING, 0,
                                    __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE)) {
        if (spawn_audio_worker()) {
            d->worker_spawns++;
        } else {
            __atomic_store_n(&d->worker_state, AUDIO_WORKER_STOPPED, __ATOMIC_RELEASE);
        }
    }
}

static void queue_menusafe_toast(volatile struct audio_data *d, const char *msg, u32 accent) {
    u32 i = 0u;
    for (; i < 47u && msg[i] != '\0'; ++i) d->pending_toast_msg[i] = msg[i];
    d->pending_toast_msg[i] = '\0';
    d->pending_accent = accent;
    __atomic_store_n(&d->pending_toast, 1u, __ATOMIC_RELEASE);
}

/* Wave 41: NATV Dual-Meters Bottom Strip + "AUDIO LTC" Corner Pill (0 FP, pure integer!) */
static u32 audio_dbx10_to_pct(i32 db_x10) {
    if (db_x10 <= AUD_DB_MIN_X10) return 0u;
    if (db_x10 >= 0) return 100u;
    u32 num = (u32)(db_x10 - AUD_DB_MIN_X10) * 100u + 240u;
    u32 pct = num / 480u;
    return (pct > 100u) ? 100u : pct;
}
static u32 audio_app_u32(char *dst, u32 pos, u32 cap, u32 v) {
    char tmp[12]; u32 n = 0u;
    if (v == 0u) return aud_app_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n > 0u) pos = aud_app_ch(dst, pos, cap, tmp[--n]);
    return pos;
}
static u32 audio_app_db(char *dst, u32 pos, u32 cap, i32 db_x10) {
    i32 w = (db_x10 >= 0) ? 0 : ((-db_x10 + 5) / 10);
    if (w > 0) pos = aud_app_ch(dst, pos, cap, '-');
    pos = audio_app_u32(dst, pos, cap, (u32)w);
    return aud_app_str(dst, pos, cap, "DB");
}
static void audio_clear_natv(void) {
    volatile struct natv_bus *nb = audio_natv_bus();
    if (nb) {
        (void)natv_clear_card(nb, NATV_SRC_AUDIO);
        (void)natv_clear_pill(nb, NATV_SRC_AUDIO);
    }
}
__attribute__((noinline))
static void audio_publish_natv_live(volatile struct audio_data *d, u32 mode, const aud_meter_state_t *m) {
    volatile struct natv_bus *nb = audio_natv_bus();
    if (!nb) return;
    u32 dsp = d ? __atomic_load_n(&d->safety_dsp_mode, __ATOMIC_ACQUIRE) : 0u;
    if (dsp > BTAB_DSP_MODE_MAX) dsp = 0u;
    if ((mode == (u32)AUD_MODE_OFF || mode >= (u32)AUD_MODE_COUNT) && dsp == 0u) {
        audio_clear_natv();
        return;
    }
    /* Wave 45 Zero-Conflict Guard: NEVER publish or retain an audio strip while Fn, Main 1/2,
     * MENU, Dialog, or Playback is open (!aud_is_liveview_sid(read_active_sid()))! */
    u32 sm  = read_sysmode();
    u32 sid = read_active_sid();
    if (!((sm == 2u || sm == 3u) && aud_is_liveview_sid(sid))) {
        audio_clear_natv();
        return;
    }
    if (mode == (u32)AUD_MODE_SAFETY_LIM || mode == (u32)AUD_MODE_CAL_TONE ||
        mode == (u32)AUD_MODE_SMPTE_LTC || mode == (u32)AUD_MODE_OFF) {
        (void)natv_clear_card(nb, NATV_SRC_AUDIO);
        if (dsp == BTAB_DSP_SAFETY_12) {
            (void)natv_publish_pill(nb, NATV_SRC_AUDIO, NATV_ACCENT_TEAL, NATV_PF_SHOW_REC, 0u, 0u, "SAFE -12DB");
        } else if (dsp == BTAB_DSP_LIMITER) {
            (void)natv_publish_pill(nb, NATV_SRC_AUDIO, NATV_ACCENT_GOLD, NATV_PF_SHOW_REC, 0u, 0u, "LIM -3DB");
        } else if (dsp == BTAB_DSP_SAFE_LIM) {
            (void)natv_publish_pill(nb, NATV_SRC_AUDIO, NATV_ACCENT_TEAL, NATV_PF_SHOW_REC, 0u, 0u, "SAFE+LIM");
        } else if (mode == (u32)AUD_MODE_SAFETY_LIM || mode == (u32)AUD_MODE_OFF) {
            (void)natv_clear_pill(nb, NATV_SRC_AUDIO);
        }
        return;
    }
    u32 warn = (m && (m->clip_latch[0] || m->clip_latch[1] || m->phase_alert)) ? 1u : 0u;
    u32 acc  = warn ? NATV_ACCENT_WARN : ((dsp == BTAB_DSP_LIMITER) ? NATV_ACCENT_GOLD : NATV_ACCENT_TEAL);
    char pill_txt[NATV_PILL_TEXT_CAP];
    u32 pp = 0u;
    if (mode == (u32)AUD_MODE_AUDIO_SCOPE) {
        /* Mode 3 (Live Audio Scope): clear NATV bottom strip so the real-time OffBitmap
         * waveform renders exclusively with ZERO duplicate bottom overlay! */
        (void)natv_clear_card(nb, NATV_SRC_AUDIO);
        pp = aud_app_str(pill_txt, pp, sizeof(pill_txt), (dsp == 0u) ? "AUDIO SCP" : "SCP");
    } else if (mode == (u32)AUD_MODE_VU_PHASE) {
        pp = aud_app_str(pill_txt, pp, sizeof(pill_txt), (dsp == 0u) ? "AUDIO PHS" : "PHS");
    } else {
        pp = aud_app_str(pill_txt, pp, sizeof(pill_txt), (dsp == 0u) ? "AUDIO VU" : "VU");
    }
    if (dsp == BTAB_DSP_SAFETY_12)     pp = aud_app_str(pill_txt, pp, sizeof(pill_txt), " * SAFE");
    else if (dsp == BTAB_DSP_LIMITER)  pp = aud_app_str(pill_txt, pp, sizeof(pill_txt), " * LIM");
    else if (dsp == BTAB_DSP_SAFE_LIM) pp = aud_app_str(pill_txt, pp, sizeof(pill_txt), " * S+L");
    (void)natv_publish_pill(nb, NATV_SRC_AUDIO, acc, NATV_PF_SHOW_REC, 0u, 0u, pill_txt);
    if (mode == (u32)AUD_MODE_AUDIO_SCOPE) return;

    struct natv_card c;
    natv_zero_card(&c);
    c.src_id = NATV_SRC_AUDIO;
    c.kind   = NATV_KIND_STRIP_BOTTOM;
    c.accent = acc;
    /* Passive telemetry strip: ZERO key-hijacking flags (no NATV_F_DISMISS_MENU / NATV_F_CAPTURE_CENTER)! */
    c.flags  = NATV_F_DUAL_METERS;
    c.ttl_ms = 0u;
    i32 dbl = m ? m->rms_db_x10[0] : AUD_DB_MIN_X10;
    i32 dbr = m ? m->rms_db_x10[1] : AUD_DB_MIN_X10;
    i32 phq = m ? m->phase_corr_q10 : 0;
    if (phq < -1000) phq = -1000;
    if (phq > 1000)  phq = 1000;
    c.meter_l   = audio_dbx10_to_pct(dbl);
    c.meter_r   = audio_dbx10_to_pct(dbr);
    c.meter_aux = (u32)(phq + 1000) / 20u;
    u32 tp = 0u;
    if (mode == (u32)AUD_MODE_VU_PHASE) {
        tp = aud_app_str(c.title, tp, sizeof(c.title), (dsp == 0u) ? "PRO AUDIO * PHASE" : "PRO AUDIO * PHS");
    } else {
        tp = aud_app_str(c.title, tp, sizeof(c.title), "PRO AUDIO * VU");
    }
    if (dsp == BTAB_DSP_SAFETY_12)     tp = aud_app_str(c.title, tp, sizeof(c.title), " * SAFE -12DB");
    else if (dsp == BTAB_DSP_LIMITER)  tp = aud_app_str(c.title, tp, sizeof(c.title), " * LIM -3DB");
    else if (dsp == BTAB_DSP_SAFE_LIM) tp = aud_app_str(c.title, tp, sizeof(c.title), " * SAFE+LIM");

    u32 p = 0u;
    p = aud_app_str(c.line1, p, sizeof(c.line1), "L ");
    p = audio_app_db(c.line1, p, sizeof(c.line1), dbl);
    p = aud_app_str(c.line1, p, sizeof(c.line1), "  R ");
    p = audio_app_db(c.line1, p, sizeof(c.line1), dbr);
    if (m && (m->clip_latch[0] || m->clip_latch[1])) p = aud_app_str(c.line1, p, sizeof(c.line1), "  CLIP!");
    else if (m && m->phase_alert) p = aud_app_str(c.line1, p, sizeof(c.line1), "  PHASE!");
    (void)natv_publish_card(nb, &c);
}

static void publish_meter_seqlock(volatile struct audio_data *d, const aud_meter_state_t *local_m) {
    u32 sq = __atomic_load_n(&d->meter_seqlock, __ATOMIC_RELAXED);
    __atomic_store_n(&d->meter_seqlock, sq + 1u, __ATOMIC_RELEASE);
    const u8 *sp = (const u8 *)local_m;
    volatile u8 *dp = (volatile u8 *)&d->meter;
    for (u32 i = 0u; i < (u32)sizeof(aud_meter_state_t); ++i) dp[i] = sp[i];
    __atomic_store_n(&d->meter_seqlock, sq + 2u, __ATOMIC_RELEASE);
}

/* Single worker iteration: Menu-safe WAV/LTC export & live non-blocking VU/Phase/Scope metering.
 * Returns 1 to keep running, 0 when mode == OFF or shutdown == 1. */
__attribute__((noinline))
static int audio_worker_step(aud_scratch_t *sc, aud_meter_state_t *local_m, long *pcm_fd) {
    volatile struct audio_data *d = DATA();
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        mode == (u32)AUD_MODE_OFF || mode >= (u32)AUD_MODE_COUNT) {
        return 0;
    }

    if (__atomic_exchange_n(&d->clip_clear_req, 0u, __ATOMIC_ACQ_REL) != 0u) {
        aud_meter_reset_clip(local_m);
    }

    /* 1 Hz read-only BDSP liveness sync: auto-clears safety badge if avcam_bt_audio L20 unloaded! */
    u32 cur_dsp = __atomic_load_n(&d->safety_dsp_mode, __ATOMIC_ACQUIRE);
    if (cur_dsp != 0u) {
        if (d->btab_poll_div > 0u) {
            d->btab_poll_div--;
        } else {
            u32 live_dsp = 0u, lim_s = 0u, proc_s = 0u;
            d->btab_poll_div = (mode == (u32)AUD_MODE_SAFETY_LIM) ? 5u : 20u;
            if (!audio_btab_poll_ro(&live_dsp, &lim_s, &proc_s)) {
                cur_dsp = 0u;
                __atomic_store_n(&d->safety_dsp_mode, 0u, __ATOMIC_RELEASE);
                d->btab_linked = 0u;
                if (mode == (u32)AUD_MODE_SAFETY_LIM) {
                    __atomic_store_n(&d->mode, (u32)AUD_MODE_OFF, __ATOMIC_SEQ_CST);
                    return 0;
                }
            } else {
                d->dsp_lim_slots  = lim_s;
                d->dsp_slots_proc = proc_s;
                if (live_dsp <= BTAB_DSP_MODE_MAX) {
                    cur_dsp = live_dsp;
                    __atomic_store_n(&d->safety_dsp_mode, live_dsp, __ATOMIC_RELEASE);
                }
                if (cur_dsp == 0u && mode == (u32)AUD_MODE_SAFETY_LIM) {
                    __atomic_store_n(&d->mode, (u32)AUD_MODE_OFF, __ATOMIC_SEQ_CST);
                    return 0;
                }
            }
        }
    }
    local_m->safety_dsp_mode = cur_dsp;

    /* Handle one-shot SD exports (Mode 4: 1 kHz -20dB Tone, Mode 5: SMPTE ST 12-1 LTC) */
    if (__atomic_exchange_n(&d->cal_req, 0u, __ATOMIC_ACQ_REL) != 0u) {
        if (audio_export_cal_1khz_wav(d, sc)) {
            d->wav_exports++;
            queue_menusafe_toast(d, "1KHZ -20DB TONE SAVED", UX_ACCENT_TEAL);
        } else if (d->last_io_errno == 16u) {
            queue_menusafe_toast(d, "STOP REC BEFORE SD EXPORT", UX_ACCENT_WARN);
        } else if (d->last_io_errno == 2u) {
            queue_menusafe_toast(d, "AUDIO * INSERT SD CARD", UX_ACCENT_WARN);
        } else {
            queue_menusafe_toast(d, "AUDIO SD WRITE FAIL", UX_ACCENT_WARN);
        }
    }
    if (__atomic_exchange_n(&d->ltc_req, 0u, __ATOMIC_ACQ_REL) != 0u) {
        aud_smpte_tc_t tc;
        u32 fm = __atomic_load_n(&d->ltc_fps_mode, __ATOMIC_ACQUIRE);
        if (fm > (u32)AUD_FPS_2997) fm = (u32)AUD_FPS_23976;
        read_camera_smpte_tc(fm, &tc);
        u32 next_ltc = d->ltc_seq + 1u;
        if (next_ltc > 9999u) next_ltc = 1u;
        if (audio_export_smpte_ltc_wav(d, sc, &tc, next_ltc)) {
            if (d->ltc_seq < next_ltc) d->ltc_seq = next_ltc;
            d->ltc_exports++;
            queue_menusafe_toast(d, "SMPTE LTC WAV + JSON SAVED", UX_ACCENT_TEAL);
        } else if (d->last_io_errno == 16u) {
            queue_menusafe_toast(d, "STOP REC BEFORE SD EXPORT", UX_ACCENT_WARN);
        } else if (d->last_io_errno == 2u) {
            queue_menusafe_toast(d, "LTC * INSERT SD CARD", UX_ACCENT_WARN);
        } else {
            queue_menusafe_toast(d, "LTC SD WRITE FAIL", UX_ACCENT_WARN);
        }
    }

    u32 sm  = read_sysmode();
    u32 sid = read_active_sid();
    d->last_sm  = sm;
    d->last_sid = sid;
    u32 in_liveview = ((sm == 2u || sm == 3u) && aud_is_liveview_sid(sid)) ? 1u : 0u;

    /* Strict Menu-Safe Guard via ScreenManager 0x075B1BB0:
     * Defer toast delivery & pause live OSD while Menu/Dialog/Playback is open! */
    if (!in_liveview) {
        audio_clear_natv();
        if (__atomic_load_n(&d->pending_toast, __ATOMIC_ACQUIRE) != 0u) {
            d->toast_deferred++;
        }
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
        sleep_ms(50u);
        return 1;
    }

    /* Flush deferred Menu-safe UXMB toast once LiveView is visible! */
    if (__atomic_exchange_n(&d->pending_toast, 0u, __ATOMIC_ACQ_REL) != 0u) {
        char tmsg[48];
        for (u32 i = 0u; i < 48u; ++i) tmsg[i] = d->pending_toast_msg[i];
        tmsg[47] = '\0';
        audio_emit_toast(tmsg, d->pending_accent);
    }

    /* Standalone Safety/Limiter mode (6) or one-shot export modes (4 & 5): 0 px OffBitmap clutter,
     * keep crisp NATV corner pill (if Safety/Limiter active) and idle gently at 200 ms! */
    if (mode == (u32)AUD_MODE_SAFETY_LIM || mode == (u32)AUD_MODE_CAL_TONE || mode == (u32)AUD_MODE_SMPTE_LTC) {
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
        audio_publish_natv_live(d, mode, local_m);
        sleep_ms(200u);
        return 1;
    }

    /* Modes 1..3: Real-time Pro VU / Stereo Phase / Live Audio Scope
     * Ver. 2.01 fused rec_status: 0=STANDBY, 1=START_PROC, 2=REC/DELAY, 3=RECORDING, 4=STOP_PROC.
     * Actively meters in STANDBY (0) & RECORDING (2/3); pauses only during start/stop transitions (1/4)! */
    u32 rst = read_rec_status();
    u32 got = 0u;
    u32 cp_ll = 0u, cp_lr = 0u, cp_pl = 0u, cp_pr = 0u;
    int cp_ok = 0;
    if (rst != 1u && rst != 4u) {
        got = audio_read_pcm_nonblock(sc->pcm_in, AUD_PCM_BLOCK_FRAMES, pcm_fd);
        if (got == 0u) {
            cp_ok = audio_read_cp_levels(d, &cp_ll, &cp_lr, &cp_pl, &cp_pr);
        }
    }
    if (got > 0u) {
        d->alsa_reads++;
        aud_meter_process_s16_stereo(local_m, &sc->scope, sc->pcm_in, got, AUD_SRC_ALSA_PCM);
    } else if (cp_ok) {
        d->alsa_reads++;
        aud_meter_process_cp_levels(local_m, &sc->scope, cp_ll, cp_lr, cp_pl, cp_pr, AUD_SRC_CP_PEAK);
    } else {
        d->alsa_fallbacks++;
        aud_meter_process_s16_stereo(local_m, &sc->scope, 0, 0u, AUD_SRC_SILENCE);
    }

    publish_meter_seqlock(d, local_m);
    audio_publish_natv_live(d, mode, local_m);
    d->frames_analyzed++;
    u32 next_seq = __atomic_load_n(&d->ready_seq, __ATOMIC_RELAXED) + 1u;
    if (next_seq == 0u) next_seq = 1u;
    __atomic_store_n(&d->ready_seq, next_seq, __ATOMIC_RELEASE);

    if (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE)) {
        request_appfw_redraw();
    }
    sleep_ms(50u); /* 20 Hz smooth VU/Scope, 0 CP OSAL IPC starvation! */
    return 1;
}

/* Lazy worker pthread: maps < 512 KB anonymous scratch on start, unmaps cleanly on Off / L38! */
__attribute__((used, noinline))
void *audio_worker_main(void *arg) {
    (void)arg;
    volatile struct audio_data *d = DATA();
    __atomic_store_n(&d->worker_state, AUDIO_WORKER_RUNNING, __ATOMIC_RELEASE);

#ifndef HOST_TEST
    {
        struct { int sched_priority; } sp;
        sp.sched_priority = 0;
        (void)sc3(119 /* SYS_sched_setscheduler */, 0, 0 /* SCHED_OTHER */, (long)&sp);
    }
#endif

    for (;;) {
        aud_scratch_t *sc = alloc_scratch_anon(d);
        if (!sc) {
            d->err = 8u;
            d->worker_exits++;
            __atomic_store_n(&d->worker_state, AUDIO_WORKER_STOPPED, __ATOMIC_SEQ_CST);
            return (void *)0;
        }

        aud_meter_state_t local_m;
        aud_meter_init(&local_m);
        aud_scope_init(&sc->scope);
        publish_meter_seqlock(d, &local_m);
        __atomic_store_n(&d->scratch_ptr, (u64)sc, __ATOMIC_RELEASE);

        long pcm_fd = -1;
        while (audio_worker_step(sc, &local_m, &pcm_fd)) {
            /* runs until mode == OFF or shutdown == 1 */
        }
        audio_close_pcm_tap(&pcm_fd);

        /* Dekker-safe teardown: revoke ready_seq & scratch_ptr BEFORE UI drain & munmap! */
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_SEQ_CST);
        __atomic_store_n(&d->scratch_ptr, 0ULL, __ATOMIC_SEQ_CST);
        d->meter.valid = 0u;
        for (u32 wait = 0u; wait < 50u; ++wait) {
            if (__atomic_load_n(&d->ui_reading, __ATOMIC_SEQ_CST) == 0u) break;
            sleep_ms(1u);
        }

        free_scratch_anon(d, sc);
        audio_clear_natv();
        request_appfw_redraw();

        /* Dekker exit check: publish STOPPED then re-check mode so rapid Off->On never orphans mode! */
        __atomic_store_n(&d->worker_state, AUDIO_WORKER_STOPPED, __ATOMIC_SEQ_CST);
        u32 m_chk = __atomic_load_n(&d->mode, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) == 0u &&
            m_chk != (u32)AUD_MODE_OFF && m_chk < (u32)AUD_MODE_COUNT) {
            u32 exp = AUDIO_WORKER_STOPPED;
            if (__atomic_compare_exchange_n(&d->worker_state, &exp, AUDIO_WORKER_RUNNING, 0,
                                            __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE)) {
                continue;
            }
        }
        break;
    }

    d->worker_exits++;
    return (void *)0;
}

/*
 * 0-Cave Standardized Peer OffBitmap Render Hook (`hdr.e_hook @ +0x34`),
 * dispatched lock-free by xpan_stills_c2_v1 (`probe_peer_offbmp_hook(0x05AAEA10UL, 'AUDL', 1)`):
 *   - 0 px pure-stock rule when mode == OFF (returns 0 immediately!).
 *   - 0 px overlap with Sony bottom bar (y >= 432) or top strip (y < 42)!
 *   - Composites strictly UNDER opaque Sony HUD pixels (`dst_hud OVER src_audio`)!
 */
__attribute__((used, noinline))
u32 audio_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    (void)sm;
    volatile struct audio_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        audio_clear_natv();
        return 0u;
    }
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode != (u32)AUD_MODE_VU_PEAK &&
        mode != (u32)AUD_MODE_VU_PHASE &&
        mode != (u32)AUD_MODE_AUDIO_SCOPE) {
        return 0u;
    }
    /* Single-overlay guarantee: Modes 1 & 2 (VU / Phase) render exclusively via the
     * unified Sony-native NATV bottom strip whenever the NATV bus is active, preventing
     * any conflicting double HUD! Mode 3 (Audio Scope) owns the OffBitmap oscilloscope. */
    if ((mode == (u32)AUD_MODE_VU_PEAK || mode == (u32)AUD_MODE_VU_PHASE) &&
        audio_natv_bus() != (volatile struct natv_bus *)0) {
        return 0u;
    }

    u32 rseq = __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE);
    if (rseq == 0u) return 0u;
    if (!d->meter.valid) return 0u;
    if (!dst_virt) return 1u;

    /* Seqlock snapshot of live audio meter */
    aud_meter_state_t snap;
    u32 ok = 0u;
    for (u32 tries = 0u; tries < 4u; ++tries) {
        u32 s1 = __atomic_load_n(&d->meter_seqlock, __ATOMIC_ACQUIRE);
        if ((s1 & 1u) != 0u) continue;
        const volatile u8 *sp = (const volatile u8 *)&d->meter;
        u8 *dp = (u8 *)&snap;
        for (u32 i = 0u; i < (u32)sizeof(aud_meter_state_t); ++i) dp[i] = sp[i];
        u32 s2 = __atomic_load_n(&d->meter_seqlock, __ATOMIC_ACQUIRE);
        if (s1 == s2) { ok = 1u; break; }
    }
    if (!ok || !snap.valid) return 0u;

    const aud_scope_ring_t *scope_ptr = 0;
    if (mode == (u32)AUD_MODE_AUDIO_SCOPE) {
        __atomic_store_n(&d->ui_reading, 1u, __ATOMIC_SEQ_CST);
        u64 sp_addr = __atomic_load_n(&d->scratch_ptr, __ATOMIC_SEQ_CST);
        if (sp_addr != 0ULL && __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
            scope_ptr = &((const aud_scratch_t *)sp_addr)->scope;
        }
    }

    aud_render_hud_offbmp(dst_virt, bmp_w, bmp_h, rowpx, fmt, mode, &snap, scope_ptr);

    if (mode == (u32)AUD_MODE_AUDIO_SCOPE) {
        __atomic_store_n(&d->ui_reading, 0u, __ATOMIC_RELEASE);
    }

    d->drawn_seq = rseq;
    d->frames_blitted++;
    return 1u;
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (audio_avail pinned @ +0x40 for leaf+0xa8!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 audio_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED / AVAILABLE in both Stills & Movie */
}

__attribute__((used, noinline))
u32 audio_cond(void) {
    ensure_labels();
    return 1u;
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr — audited by Capstone!)
 * Wave 45: returns unlatched ui_radio (0 or active meter 1..3 on live UI) so one-shot
 * exports AUD_MODE_CAL_TONE (4) and AUD_MODE_SMPTE_LTC (5) never skip audio_commit()
 * inside Sony appFw.so 0x01B5A3A0 (cmp w23, w0) when clicked a 2nd/3rd time! */
__attribute__((used, noinline))
u32 audio_get(void) {
    volatile struct audio_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= AUDL_NROWS) return st - 1u;
    u32 r = __atomic_load_n(&d->ui_radio, __ATOMIC_ACQUIRE);
    return (r < AUDL_NROWS) ? r : 0u;
}

__attribute__((used, noinline))
void audio_set(u32 raw_val) {
    volatile struct audio_data *d = DATA();
    ensure_labels();
    if (raw_val < AUDL_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
u32 audio_commit(u32 alias) {
    static const char toast_msgs[AUDL_NROWS][28] = {
        "AUDIO LAB * OFF",
        "AUDIO * VU + PEAK HOLD",
        "AUDIO * VU + STEREO PHASE",
        "AUDIO * LIVE AUDIO SCOPE",
        "AUDIO * 1KHZ -20DB TONE",
        "AUDIO * SMPTE LTC GEN",
        "SAFETY / LIMITER",
    };
    static const u8 toast_acc[AUDL_NROWS] = {
        UX_ACCENT_SLATE,
        UX_ACCENT_TEAL,
        UX_ACCENT_CYAN,
        UX_ACCENT_CYAN,
        UX_ACCENT_GOLD,
        UX_ACCENT_GOLD,
        UX_ACCENT_TEAL,
    };
    static const char dsp_toasts[4][28] = {
        "SAFETY / LIMITER * OFF",
        "SAFE -12DB CH2 BACKUP ON",
        "PEAK LIMITER -3DB ON",
        "SAFE -12DB + LIM -3DB ON",
    };
    static const u8 dsp_acc[4] = {
        UX_ACCENT_SLATE,
        UX_ACCENT_TEAL,
        UX_ACCENT_GOLD,
        UX_ACCENT_TEAL,
    };

    volatile struct audio_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < AUDL_NROWS; i++) {
        if (AUDIO_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= AUDL_NROWS && st >= 1u && st <= AUDL_NROWS) {
        idx = st - 1u;
    }
    if (idx >= AUDL_NROWS) return 0u;

    d->last = idx;
    d->natv_strip_hidden = 0u;
    __atomic_store_n(&d->clip_clear_req, 1u, __ATOMIC_RELEASE);

    if (idx == (u32)AUD_MODE_OFF) {
        if (audio_live_ui_ready() && (d->safety_dsp_mode != 0u || d->btab_linked != 0u)) {
            (void)audio_btab_set_dsp_mode(BTAB_DSP_OFF, (u32 *)0, (u32 *)0);
        }
        __atomic_store_n(&d->safety_dsp_mode, 0u, __ATOMIC_RELEASE);
        d->btab_linked = 0u;
        d->meter_mode = 0u;
        __atomic_store_n(&d->ui_radio, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->mode, 0u, __ATOMIC_SEQ_CST);
        __atomic_store_n(&d->cal_req, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->ltc_req, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->pending_toast, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
        audio_clear_natv();
        audio_emit_toast(toast_msgs[0], toast_acc[0]);
        request_appfw_redraw();
        return 1u;
    }

    if (idx == (u32)AUD_MODE_SAFETY_LIM) {
        if (!audio_live_ui_ready()) {
            /* Offline Layer-1 QEMU verification: latch idx=6 cleanly without touching /dev/mem */
            __atomic_store_n(&d->ui_radio, idx, __ATOMIC_RELEASE);
            __atomic_store_n(&d->mode, idx, __ATOMIC_SEQ_CST);
            return 1u;
        }
        u32 cur_m = d->meter_mode;
        if (cur_m > (u32)AUD_MODE_AUDIO_SCOPE) cur_m = 0u;
        /* Never latch radio on Row 6 so Sony 0x01B5A3A0 allows cycling 0 -> 1 -> 2 -> 3 -> 0! */
        __atomic_store_n(&d->ui_radio, cur_m, __ATOMIC_RELEASE);
        u32 cur_dsp  = __atomic_load_n(&d->safety_dsp_mode, __ATOMIC_ACQUIRE);
        u32 next_dsp = (cur_dsp + 1u) & 3u;
        u32 lim_s = 0u, proc_s = 0u;
        if (!audio_btab_set_dsp_mode(next_dsp, &lim_s, &proc_s)) {
            /* Strictly fail-closed when avcam_bt_audio_c2_v1 ('BTAB'+'BDSP') is not loaded! */
            __atomic_store_n(&d->safety_dsp_mode, 0u, __ATOMIC_RELEASE);
            d->btab_linked = 0u;
            __atomic_store_n(&d->mode, cur_m, __ATOMIC_SEQ_CST);
            audio_publish_natv_live(d, cur_m, (const aud_meter_state_t *)0);
            audio_emit_toast("LOAD AVCAM AUDIO FIRST", UX_ACCENT_WARN);
            request_appfw_redraw();
            return 1u;
        }
        __atomic_store_n(&d->safety_dsp_mode, next_dsp, __ATOMIC_RELEASE);
        d->btab_linked    = 1u;
        d->dsp_lim_slots  = lim_s;
        d->dsp_slots_proc = proc_s;
        d->btab_poll_div  = (cur_m == 0u) ? 5u : 20u;
        u32 eff_mode = (cur_m != 0u) ? cur_m
                     : ((next_dsp != 0u) ? (u32)AUD_MODE_SAFETY_LIM : (u32)AUD_MODE_OFF);
        __atomic_store_n(&d->mode, eff_mode, __ATOMIC_SEQ_CST);
        if (eff_mode != (u32)AUD_MODE_OFF) {
            audio_publish_natv_live(d, eff_mode, (const aud_meter_state_t *)0);
            ensure_worker_started(d);
        } else {
            audio_clear_natv();
        }
        audio_emit_toast(dsp_toasts[next_dsp], dsp_acc[next_dsp]);
        request_appfw_redraw();
        return 1u;
    }

    u32 eff_mode = idx;
    if (idx == (u32)AUD_MODE_CAL_TONE || idx == (u32)AUD_MODE_SMPTE_LTC) {
        u32 cur_m = d->meter_mode;
        if (cur_m > (u32)AUD_MODE_AUDIO_SCOPE) cur_m = 0u;
        __atomic_store_n(&d->ui_radio, audio_live_ui_ready() ? cur_m : idx, __ATOMIC_RELEASE);
        eff_mode = (cur_m != 0u) ? cur_m : idx;
        __atomic_store_n(&d->mode, eff_mode, __ATOMIC_SEQ_CST);
        if (idx == (u32)AUD_MODE_CAL_TONE) {
            __atomic_store_n(&d->cal_req, 1u, __ATOMIC_RELEASE);
        } else {
            __atomic_store_n(&d->ltc_req, 1u, __ATOMIC_RELEASE);
        }
    } else {
        d->meter_mode = idx;
        __atomic_store_n(&d->ui_radio, idx, __ATOMIC_RELEASE);
        __atomic_store_n(&d->mode, idx, __ATOMIC_SEQ_CST);
    }

    audio_publish_natv_live(d, eff_mode, (const aud_meter_state_t *)0);
    ensure_worker_started(d);
    audio_emit_toast(toast_msgs[idx], toast_acc[idx]);
    request_appfw_redraw();
    return 1u;
}
