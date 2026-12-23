/*
 * pro_audio_lab_block.c — Wave 31 Track 2: Pro Audio Lab & SMPTE ST 12-1 LTC Timecode Generator
 *                         (`pro_audio_lab_c2_v1`, Cinema Lab Tab 0 G02 Slot #16 of 18)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Resource Allocation (100% Ver. 2.01 Verified, 0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05AAEA10 (didx=0x03B4 >= 0x200, grp=935 < 1425, sid=0x379E,
 *                  en9=0->1, scr=0x00B2->0x02E1, stmv=(1,1), dead parent cont 0x03B3 v4c=0/v4e=0)
 *   - 6 Contiguous Dead Iconless Rows: 0x05A690B0..0x05A69448 (aliases 2943..2948)
 *                  (native grp=935, 0 RB-tree rebinds, 0 clab_rel_ptrs, 0 live-leaf owners,
 *                  ic0c=0xFFFFFFFF, ic48=0xFFFFFFFFFFFFFFFF!)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave, 0 libObj vtable hooks!
 *   - OffBitmap  : Standardized 6-arg peer hook at hdr.e_hook (+0x34), magic 0x4C445541 ('AUDL')
 *                  dispatched lock-free via LEAF_VA + 0xA8 (Porter-Duff UNDER Sony HUD!)
 *   - Toast Bus  : Lock-free UXMB v1 priority toast bus (UX_SRC_AUDIO = 27u)
 *   - Safety     : 100% RAM-Only, 0 NVRAM, 0 NAND, 0 paid licenses, 0 FP-arith, 0 ADRP, 0 LSE,
 *                  bounded < 512 KB lazy anonymous SYS_mmap scratch (mmap_live == 0 on Off/L38!),
 *                  safe non-blocking read-only ALSA PCM tap (never locks recording),
 *                  isolated /DCIM/106AUD/{CAL_1KHZ.WAV, LTC_NNNN.WAV, LTC_NNNN.JSON} (0 PII!).
 */
#include "pro_audio_lab_core.h"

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

struct audio_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "pro_audio_lab_pool.h"
#else
#ifndef AUDIO_NLABELS
#define AUDIO_NLABELS 7u
static const u32 AUDIO_ALIASES[6] = { 2943u, 2944u, 2945u, 2946u, 2947u, 2948u };
#endif
#endif
#include "ux_toast_bus.h"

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
    u32 pad_align0;

    u64 scratch_ptr;        /* volatile pointer to lazy aud_scratch_t (0 when unmapped!) */
    u64 libobj_base;

    aud_meter_state_t meter;
    char pending_toast_msg[48];
    char last_export_path[96];
    u64  rec[2u * AUDIO_NLABELS];
};

_Static_assert(__builtin_offsetof(struct audio_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct audio_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct audio_data, mode)         == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct audio_data, ready_seq)    == 0x2cu, "dw[11] ready_seq");
_Static_assert(__builtin_offsetof(struct audio_data, mmap_live)    == 0x48u, "dw[18] mmap_live");
_Static_assert(sizeof(struct audio_data) <= 4096u, "audio_data must fit in 4 KB control page");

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
__attribute__((section(".text.0hdr"), used))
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
    if (!prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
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
    while (cur > 0u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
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
    }
}

/* Safe non-blocking read-only ALSA PCM tap:
 *   - Opens /dev/snd/pcmC* strictly O_RDONLY | O_NONBLOCK (never O_RDWR, never HW_PARAMS ioctl!).
 *   - Never grabs exclusive codec ownership or stalls Sony's movie recording pipeline.
 *   - Falls back cleanly to fail-safe digital silence if device is busy or unavailable! */
static u32 audio_read_pcm_nonblock(i16 *out_lr, u32 max_frames, long *pcm_fd_io) {
    static const char p0[] = "/dev/snd/pcmC0D0c";
    static const char p1[] = "/dev/snd/pcmC0D1c";
    static const char p2[] = "/dev/snd/pcmC1D0c";
    const char *devs[3] = { p0, p1, p2 };

    if (*pcm_fd_io < 0) {
        for (u32 i = 0u; i < 3u; ++i) {
            /* O_RDONLY (0) | O_NONBLOCK (0x800) */
            long fd = sc3(56 /* SYS_openat */, -100, (long)devs[i], 0x800);
            if (fd >= 0) {
                *pcm_fd_io = fd;
                break;
            }
        }
    }
    if (*pcm_fd_io < 0) return 0u;

    long want = (long)(max_frames * 4u);
    long r = sc3(63 /* SYS_read */, *pcm_fd_io, (long)out_lr, want);
    if (r >= 4L) {
        return (u32)(r / 4L);
    }
    /* On fatal fd error (not -EAGAIN == -11), close fd cleanly so fallback stays silent */
    if (r < 0 && r != -11L) {
        (void)sc1(57, *pcm_fd_io);
        *pcm_fd_io = -1;
    }
    return 0u;
}

static void audio_close_pcm_tap(long *pcm_fd_io) {
    if (*pcm_fd_io >= 0) {
        (void)sc1(57, *pcm_fd_io);
        *pcm_fd_io = -1;
    }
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
    static const char d0[] = "/mnt/sd/DCIM";
    static const char d1[] = "/mnt/sd0/DCIM";
    static const char d2[] = "/mnt/sd1/DCIM";
    static const char d3[] = "/mnt/sd2/DCIM";
    static const char d4[] = "/DCIM";
    const char *roots[5] = { d0, d1, d2, d3, d4 };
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

static int audio_export_cal_1khz_wav(volatile struct audio_data *d, aud_scratch_t *sc) {
    const char *dcim = audio_find_dcim_root();
    if (!dcim) { d->last_io_errno = 2u; return 0; }

    char path[96];
    u32 p = 0u;
    p = aud_app_str(path, p, sizeof(path), dcim);
    p = aud_app_str(path, p, sizeof(path), "/106AUD");
    (void)sc3(34 /* SYS_mkdirat */, -100, (long)path, 0755);
    p = aud_app_str(path, p, sizeof(path), "/CAL_1KHZ.WAV");

    long fd = sc4(56 /* SYS_openat */, -100, (long)path, 0x241 /* O_WRONLY|O_CREAT|O_TRUNC */, 0644);
    if (fd < 0) { d->last_io_errno = (u32)(-fd); return 0; }

    u32 total_frames = AUD_CAL_TOTAL_FRAMES;
    u32 data_bytes   = total_frames * 4u;
    u8 hdr44[44];
    aud_write_wav_header(hdr44, AUD_SAMPLE_RATE, 2u, data_bytes);
    int ok = audio_write_all_fd(fd, hdr44, 44u);

    u32 phase = 0u;
    u32 rem = total_frames;
    u32 chunk_frames = AUD_WAV_CHUNK_SAMPLES / 2u; /* stereo */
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

static int audio_export_smpte_ltc_wav(volatile struct audio_data *d, aud_scratch_t *sc,
                                      const aud_smpte_tc_t *start_tc_in, u32 seq) {
    const char *dcim = audio_find_dcim_root();
    if (!dcim) { d->last_io_errno = 2u; return 0; }

    char dirp[96], wavp[96], jsonp[96], wname[20];
    u32 dp = 0u;
    dp = aud_app_str(dirp, dp, sizeof(dirp), dcim);
    dp = aud_app_str(dirp, dp, sizeof(dirp), "/106AUD");
    (void)sc3(34 /* SYS_mkdirat */, -100, (long)dirp, 0755);

    u32 n = (seq == 0u) ? 1u : (seq % 10000u);
    if (n == 0u) n = 1u;
    wname[0] = 'L'; wname[1] = 'T'; wname[2] = 'C'; wname[3] = '_';
    wname[4] = (char)('0' + ((n / 1000u) % 10u));
    wname[5] = (char)('0' + ((n / 100u)  % 10u));
    wname[6] = (char)('0' + ((n / 10u)   % 10u));
    wname[7] = (char)('0' + (n % 10u));
    wname[8] = '.'; wname[9] = 'W'; wname[10] = 'A'; wname[11] = 'V'; wname[12] = '\0';

    u32 wp = 0u;
    wp = aud_app_str(wavp, wp, sizeof(wavp), dirp);
    wp = aud_app_ch(wavp, wp, sizeof(wavp), '/');
    wp = aud_app_str(wavp, wp, sizeof(wavp), wname);

    u32 jp = 0u;
    jp = aud_app_str(jsonp, jp, sizeof(jsonp), dirp);
    jp = aud_app_ch(jsonp, jp, sizeof(jsonp), '/');
    for (u32 i = 0u; i < 8u; ++i) jp = aud_app_ch(jsonp, jp, sizeof(jsonp), wname[i]);
    jp = aud_app_str(jsonp, jp, sizeof(jsonp), ".JSON");

    u32 nframes = aud_ltc_clip_frame_count(start_tc_in->fps_mode, AUD_LTC_DURATION_SEC);
    /* Exact sample count for 10 s: 23.976->480480, 25->480000, 29.97->480480 */
    u32 total_samples = (start_tc_in->fps_mode == (u32)AUD_FPS_25)
                      ? (nframes * 1920u)
                      : (start_tc_in->fps_mode == (u32)AUD_FPS_2997)
                        ? ((nframes * 8008u) / 5u)
                        : (nframes * 2002u);

    long fd = sc4(56, -100, (long)wavp, 0x241, 0644);
    if (fd < 0) { d->last_io_errno = (u32)(-fd); return 0; }

    u8 hdr44[44];
    aud_write_wav_header(hdr44, AUD_SAMPLE_RATE, 1u, total_samples * 2u);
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

    /* Write detached privacy-redacted LTC_NNNN.JSON sync sidecar (0 PII, 0 M4ROOT!) */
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
    volatile struct audio_data *d = DATA();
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
extern int  audio_host_export_cal_wav(aud_scratch_t *sc);
extern int  audio_host_export_ltc_wav(aud_scratch_t *sc, const aud_smpte_tc_t *start_tc, u32 seq);
extern int  audio_host_spawn_worker(void);
extern u32  audio_host_label_make(void);
extern void audio_host_emit_toast(const char *msg, u32 accent);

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
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = AUDIO_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, AUDIO_WORKER_STARTING, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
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

    /* Handle one-shot SD exports (Mode 4: 1 kHz -20dB Tone, Mode 5: SMPTE ST 12-1 LTC) */
    if (__atomic_exchange_n(&d->cal_req, 0u, __ATOMIC_ACQ_REL) != 0u) {
        if (audio_export_cal_1khz_wav(d, sc)) {
            d->wav_exports++;
            queue_menusafe_toast(d, "1KHZ -20DB TONE SAVED", UX_ACCENT_TEAL);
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
            d->ltc_seq = next_ltc;
            d->ltc_exports++;
            queue_menusafe_toast(d, "SMPTE LTC WAV + JSON SAVED", UX_ACCENT_TEAL);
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

    /* One-shot export modes (4 & 5) leave 0 px OSD clutter once toast is delivered */
    if (mode == (u32)AUD_MODE_CAL_TONE || mode == (u32)AUD_MODE_SMPTE_LTC) {
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
        sleep_ms(60u);
        return 1;
    }

    /* Modes 1..3: Real-time Pro VU / Stereo Phase / Live Audio Scope
     * Never contend during recording start/stop transitions! */
    u32 rst = read_rec_status();
    u32 got = 0u;
    if (rst != 1u && rst != 3u && rst != 4u) {
        got = audio_read_pcm_nonblock(sc->pcm_in, AUD_PCM_BLOCK_FRAMES, pcm_fd);
    }
    if (got > 0u) {
        d->alsa_reads++;
        aud_meter_process_s16_stereo(local_m, &sc->scope, sc->pcm_in, got, AUD_SRC_ALSA_PCM);
    } else {
        d->alsa_fallbacks++;
        aud_meter_process_s16_stereo(local_m, &sc->scope, 0, 0u, AUD_SRC_SILENCE);
    }

    publish_meter_seqlock(d, local_m);
    d->frames_analyzed++;
    u32 next_seq = __atomic_load_n(&d->ready_seq, __ATOMIC_RELAXED) + 1u;
    if (next_seq == 0u) next_seq = 1u;
    __atomic_store_n(&d->ready_seq, next_seq, __ATOMIC_RELEASE);

    if (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE)) {
        request_appfw_redraw();
    }
    sleep_ms(22u);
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

    aud_scratch_t *sc = alloc_scratch_anon(d);
    if (!sc) {
        d->err = 8u;
        d->worker_exits++;
        __atomic_store_n(&d->worker_state, AUDIO_WORKER_STOPPED, __ATOMIC_RELEASE);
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
    request_appfw_redraw();
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, AUDIO_WORKER_STOPPED, __ATOMIC_RELEASE);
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
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode != (u32)AUD_MODE_VU_PEAK &&
        mode != (u32)AUD_MODE_VU_PHASE &&
        mode != (u32)AUD_MODE_AUDIO_SCOPE) {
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
__attribute__((section(".text.1avail"), used, noinline))
u32 audio_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED / AVAILABLE in both Stills & Movie */
}

__attribute__((used, noinline))
u32 audio_cond(void) {
    ensure_labels();
    return 1u;
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr — audited by Capstone!) */
__attribute__((used, noinline))
u32 audio_get(void) {
    volatile struct audio_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= AUDL_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < AUDL_NROWS) ? m : 0u;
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
    };
    static const u8 toast_acc[AUDL_NROWS] = {
        UX_ACCENT_SLATE,
        UX_ACCENT_TEAL,
        UX_ACCENT_CYAN,
        UX_ACCENT_CYAN,
        UX_ACCENT_GOLD,
        UX_ACCENT_GOLD,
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
    __atomic_store_n(&d->clip_clear_req, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);

    if (idx == (u32)AUD_MODE_OFF) {
        __atomic_store_n(&d->cal_req, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->ltc_req, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->pending_toast, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
        audio_emit_toast(toast_msgs[0], toast_acc[0]);
        request_appfw_redraw();
        return 1u;
    }

    if (idx == (u32)AUD_MODE_CAL_TONE) {
        __atomic_store_n(&d->cal_req, 1u, __ATOMIC_RELEASE);
    } else if (idx == (u32)AUD_MODE_SMPTE_LTC) {
        __atomic_store_n(&d->ltc_req, 1u, __ATOMIC_RELEASE);
    }

    ensure_worker_started(d);
    audio_emit_toast(toast_msgs[idx], toast_acc[idx]);
    request_appfw_redraw();
    return 1u;
}
