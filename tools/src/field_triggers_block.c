/*
 * field_triggers_block.c — Wave 36 Module 1: Field Auto-Triggers
 *                          Level 37 Freestanding PIC Block (`field_triggers_c2_v1`)
 *                          Trap Focus (Single & Burst <= 20) + Motion Auto-Capture +
 *                          Lightning Flash-Spike Trigger + Audio Clap Trigger
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05AA7F30 (didx=0x007F, grp=127 < 1425, sid=0x0569, en9=0->1,
 *                  nrows=7->6, scr=(0x02E1, 0x04B7), stmv=0001->0101, 100% iconless!)
 *   - Native Rows: 6 exclusive iconless rows 0x05AE8C38..0x05AE9087 (aliases 485..490,
 *                  stock idx60 = {0,1,2,3,4,6} mapped cleanly in ftrig_mode_to_raw/raw_to_mode):
 *                    Row 0 (485, raw 0): "Off"
 *                    Row 1 (486, raw 1): "Trap Focus (Single)"
 *                    Row 2 (487, raw 2): "Trap Focus (Burst)"
 *                    Row 3 (488, raw 3): "Motion Auto-Capture"
 *                    Row 4 (489, raw 4): "Lightning Trigger"
 *                    Row 5 (490, raw 6): "Audio Clap Trigger"
 *   - Safety     : 100% volatile RAM-only, 0 NAND, 0 NVRAM, 0 paid licenses,
 *                  0 R_AARCH64_ABS64 / Section 1B internal ASCII ptrs, 0 ADRP, 0 ARMv8.1 LSE,
 *                  0 FP-arith, lock-free ftrig_get(), 0% writes to LV DMA (`dir==0`),
 *                  Menu-Safe Guard + Playback/REC interlock, clean L38 e_putback teardown!
 */
#include "field_triggers_core.h"

typedef ft_u8  u8;
typedef ft_u16 u16;
typedef ft_u32 u32;
typedef ft_i32 i32;
typedef ft_u64 u64;
#ifndef HOST_TEST
typedef long      i64;
#else
typedef long long i64;
#endif

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef u64   (*dmm_alloc_t)(u32 size, u32 *hdl_out);
typedef int   (*dmm_free_t)(u32 hdl);
typedef u32   (*sen_dma_xfer_t)(u32 dir, u64 cp_addr, u64 ap_phys, u32 len);

/* Ver. 2.01 Volatile S2 Capture IPCs (0 NVRAM!) */
struct ft_ipc_s2_in { u32 seq_hdr, trig_type, arg8; };
typedef void (*ft_ipc_s2_fn_t)(const struct ft_ipc_s2_in *in, u32 *out_err);

/* Ver. 2.01 OSAL Key Mailbox API (verified 4-arg ABI from key_status::send_key @ 0x01794860) */
typedef ftrig_osal_valloc_t osal_valloc_t;
typedef ftrig_osal_snd_t    osal_snd_msg_t;
typedef ftrig_osal_free_t   osal_free_msg_t;

struct ft_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "field_triggers_pool.h"
#else
#ifndef FTRIG_NLABELS
#define FTRIG_NLABELS 7u
#define FTRIG_LEAF_SID 0x07CBu
static const u32 FTRIG_ALIASES[FTRIG_NROWS] = { 1474u, 1475u, 1476u, 1477u, 1478u, 1479u };
#endif
#endif

#include "ux_toast_bus.h"
#include "natv_card_bus.h"
#include "scope_dmm_yield.h"

#define FT_WORKER_STOPPED     0u
#define FT_WORKER_STARTING    1u
#define FT_WORKER_RUNNING     2u

#define FT_AT_FDCWD           (-100L)
#define FT_NR_OPENAT          56L
#define FT_NR_CLOSE           57L
#define FT_NR_PREAD64         67L
#define FT_NR_PWRITE64        68L
#define FT_NR_NANOSLEEP       101L
#define FT_NR_MUNMAP          215L
#define FT_NR_MMAP            222L

/* Dynamic anonymous scratch mmap (12 KB = 3 pages, mapped ONLY while worker runs!) */
struct ft_roi_scratch {
    u8 cur_roi[FTRIG_ROI_PIXELS];  /* 4,096 B */
    u8 prev_roi[FTRIG_ROI_PIXELS]; /* 4,096 B */
    u8 prc_tmp[4096u];             /* 4,096 B */
};
#define FT_SCRATCH_BYTES 12288ULL
_Static_assert(sizeof(struct ft_roi_scratch) == 12288u, "ft_roi_scratch must be 12 KB");

/* Standardized 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct ftrig_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: ftrig_worker_main */
    u32 e_putback;      /* +0x34: ftrig_putback (invoked by reclaim_pb_loader L38!) */
    u32 hud_magic;      /* +0x38: 'FTRG' */
    u32 hud_data_off;   /* +0x3c: FTRIG_HUD_DATA_OFF (0x0200u) */
};

_Static_assert(sizeof(struct ftrig_hdr) == 0x40u, "ftrig_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct ftrig_hdr, e_avail)      == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct ftrig_hdr, e_worker)     == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct ftrig_hdr, e_putback)    == 0x34u, "hdr.e_putback");
_Static_assert(__builtin_offsetof(struct ftrig_hdr, hud_magic)    == 0x38u, "hdr.hud_magic");
_Static_assert(__builtin_offsetof(struct ftrig_hdr, hud_data_off) == 0x3cu, "hdr.hud_data_off");

/* 4 KB anonymous RW volatile control region (H.data — exact fit for reclaim_pb_loader 0x1000 mmap!) */
struct ftrig_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by Off / L38 Put-Back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 ui_mode;            /* +0x24 (dw[9]): committed mode 0..5 */
    u32 req_mode;           /* +0x28 (dw[10]): requested mode 0..5 */
    u32 active_mode;        /* +0x2c (dw[11]): active worker mode 0..5 */
    u32 armed_state;        /* +0x30 (dw[12]): 1 when armed on shooting LiveView */
    u32 shots_fired;        /* +0x34 (dw[13]): total synthetic S2 shots fired */
    u32 rec_toggles;        /* +0x38 (dw[14]): total audio-clap Movie REC toggles */
    u32 trap_hits;          /* +0x3c (dw[15]) */
    u32 motion_hits;        /* +0x40 (dw[16]) */
    u32 lightning_hits;     /* +0x44 (dw[17]) */
    u32 clap_hits;          /* +0x48 (dw[18]) */
    u32 mmap_live;          /* +0x4c (dw[19]): active scratch mmap count (0 when idle!) */

    /* 0x50..0x9f: Extended volatile counters & diagnostics */
    u32 req_seq;
    u32 handled_seq;
    u32 worker_spawns;
    u32 worker_exits;
    u32 roi_reads_ok;
    u32 roi_reads_fail;
    u32 ipc_4038_calls;
    u32 ipc_4039_calls;
    u32 osal_key_calls;
    u32 disarmed_why;
    u32 last_metric;
    u32 last_baseline;
    u32 last_cooldown_ms;
    u32 last_burst_shots;
    u32 pad_a[2];
    u64 libobj_base;
    u64 rec_labels[2u * FTRIG_NLABELS]; /* 112 B */

    /* Pad to exact FTRIG_HUD_DATA_OFF (0x0200) */
    u8  pad_to_hud[FTRIG_HUD_DATA_OFF - 0x0108u];

    /* +0x0200..+0x023f: Lock-free peer HUD telemetry struct ('FTRG' v1) */
    struct ftrig_hud_telemetry hud;

    /* +0x0240+: State machine instances (strictly off stack!) */
    struct ftrig_trap_sm      trap;
    struct ftrig_motion_sm    motion;
    struct ftrig_lightning_sm lightning;
    struct ftrig_audio_sm     audio;
    char toast_buf[48];

    /* Wave 41 NATV interactive reticle card & background pill state */
    u32 sens_level;         /* 1..10 live sensitivity (default FTRIG_SENS_DEFAULT = 5) */
    u32 natv_minimized;     /* 0 = reticle card active, 1 = corner pill background */
    u32 natv_action_seq;    /* last consumed natv_bus.action_seq */
    u32 natv_last_sig;      /* last published signal meter (0..100) */
    u32 natv_last_thr;      /* last published threshold tick (0..100) */
    u32 natv_last_shots;    /* last published shot count */
    u32 natv_last_armed;    /* last published armed flag */
};

_Static_assert(__builtin_offsetof(struct ftrig_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct ftrig_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct ftrig_data, mmap_live)    == 0x4cu, "dw[19] mmap_live");
_Static_assert(__builtin_offsetof(struct ftrig_data, hud)          == FTRIG_HUD_DATA_OFF, "hud @ +0x0200");
_Static_assert(sizeof(struct ftrig_data) <= 4096u, "ftrig_data must fit in 4 KB mapping");

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#endif
static const volatile struct ftrig_hdr H = {
    FTRIG_MAGIC, FTRIG_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, FTRIG_NROWS, 0u, 0u,
    FTRIG_MAGIC, FTRIG_HUD_DATA_OFF
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define D()                  ((volatile struct ftrig_data *)H.data)
static inline natv_u64 ft_appfw_base(void) { return (natv_u64)H.base; }

static inline i64 ft_sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static void ft_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)ft_sc6(FT_NR_NANOSLEEP, (i64)&ts, 0, 0, 0, 0, 0);
}

static void *ft_anon_mmap(volatile struct ftrig_data *d, u64 bytes) {
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    i64 p = ft_sc6(FT_NR_MMAP, 0, (i64)sz, 3L /* PROT_RW */, 0x22L /* PRIV|ANON */, -1L, 0L);
    if (p < 0 || (u64)p < 0x10000ULL) return (void *)0;
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (void *)p;
}

static void ft_anon_munmap(volatile struct ftrig_data *d, void *p, u64 bytes) {
    if (!p) return;
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    (void)ft_sc6(FT_NR_MUNMAP, (i64)p, (i64)sz, 0L, 0L, 0L, 0L);
    if (d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
}

static int ft_check_words(u64 addr, const u32 *exp, u32 n) {
    if (addr < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)addr;
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static dlsym_t ft_get_dlsym(void) {
    if (H.base < 0x10000ULL) return (dlsym_t)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (dlsym_t)0;
    if (!ft_check_words(H.base + APPFW_DLSYM, G_DLSYM, 4u)) return (dlsym_t)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM);
}

static int ft_cetus_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    return (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) >= 0x10000ULL) ? 1 : 0;
}

/* Ver. 2.01 AppFW UI redraw kick (CAS draw_state_b 2|3 -> 1, 0 NVRAM!) */
__attribute__((noinline))
static void ft_request_appfw_redraw(void) {
    if (H.base < 0x10000ULL) return;
    if (!ft_check_words(H.base + APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return;
        }
    }
}

static void ft_post_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    if (H.base < 0x10000ULL || !msg || !msg[0]) return;
    (void)ux_post_toast(H.base, UX_SRC_FIELD_TRIG, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    ft_request_appfw_redraw();
}

/* Lock-free Ver. 2.01 ScreenManager active screen ID reader (Menu-Safe Guard!) */
static u32 ft_read_active_sid(void) {
    if (H.base < 0x10000ULL) return 0x4B7u;
    if (!ft_check_words(H.base + APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !ft_check_words(H.base + APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4B7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4B7u;
    return ftrig_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2E8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

/* Guarded Ver. 2.01 Volatile RAM Getters (0 CP IPC, 0 NVRAM!) */
static u32 ft_read_u32_ram(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (H.base < 0x10000ULL || !ft_check_words(H.base + fn_off, sig, 5u)) return defv;
    return *(const volatile u32 *)(H.base + ram_off);
}

static u32 ft_read_u8_ram(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (H.base < 0x10000ULL || !ft_check_words(H.base + fn_off, sig, 5u)) return defv;
    return (u32)(*(const volatile u8 *)(H.base + ram_off));
}

static u32 ft_read_sysmode(void) {
    return ft_read_u32_ram(APPFW_GETTER_SYSMODE, G_SYSMODE, APPFW_SYSMODE_OFF, 0u);
}

static u32 ft_read_rec_active(void) {
    u32 rm  = ft_read_u32_ram(APPFW_GETTER_REC_MASTER, G_REC_MASTER, APPFW_REC_MASTER_OFF, 0u);
    u32 rp  = ft_read_u32_ram(APPFW_GETTER_REC_PROCAM, G_REC_PROCAM, APPFW_REC_PROCAM_OFF, 0u);
    u32 rs1 = ft_read_u32_ram(APPFW_GETTER_REC_SLOT1,  G_REC_SLOT1,  APPFW_REC_SLOT1_OFF,  0u);
    u32 rs2 = ft_read_u32_ram(APPFW_GETTER_REC_SLOT2,  G_REC_SLOT2,  APPFW_REC_SLOT2_OFF,  0u);
    return ftrig_rec_is_active(rm, rp, rs1, rs2);
}

static u32 ft_read_still_busy(void) {
    u32 a = ft_read_u8_ram(APPFW_GETTER_STILL_5F0, G_STILL_5F0, APPFW_STILL_5F0_OFF, 0u);
    u32 b = ft_read_u32_ram(APPFW_GETTER_STILL_5F8, G_STILL_5F8, APPFW_STILL_5F8_OFF, 0u);
    return (a != 0u || b != 0u) ? 1u : 0u;
}

static u32 ft_read_af_lock_state(void) {
    return ft_read_u32_ram(APPFW_GETTER_AF_LOCK, G_AF_LOCK, APPFW_AF_LOCK_OFF, FTRIG_AF_CLEAR);
}

static u32 ft_read_focus_mode(void) {
    return ft_read_u32_ram(APPFW_GETTER_FOCUS_MODE, G_FOCUS_MODE, APPFW_FOCUS_MODE_OFF, 0u);
}

static void ft_read_mic_meters(u32 *ch1_l, u32 *ch2_l, u32 *ch1_p, u32 *ch2_p) {
    *ch1_l = ft_read_u32_ram(APPFW_GETTER_MIC_CH1_LVL, G_MIC_CH1_LVL, APPFW_MIC_CH1_LVL_OFF, 0u);
    *ch2_l = ft_read_u32_ram(APPFW_GETTER_MIC_CH2_LVL, G_MIC_CH2_LVL, APPFW_MIC_CH2_LVL_OFF, 0u);
    *ch1_p = ft_read_u32_ram(APPFW_GETTER_MIC_CH1_PK,  G_MIC_CH1_PK,  APPFW_MIC_CH1_PK_OFF,  0u);
    *ch2_p = ft_read_u32_ram(APPFW_GETTER_MIC_CH2_PK,  G_MIC_CH2_PK,  APPFW_MIC_CH2_PK_OFF,  0u);
}

/* Synthetic S2 Capture via Ver. 2.01 PID 0x4038 + PID 0x4039 (0 NVRAM, Menu-Safe!) */
__attribute__((noinline))
static int ft_hw_fire_s2(volatile struct ftrig_data *d) {
    u32 sid = ft_read_active_sid();
    u32 sm  = ft_read_sysmode();
    u32 rec = ft_read_rec_active();
    if (!ftrig_is_shooting_sid(sid) || sm != FTRIG_SYSMODE_STILLS || rec != 0u) return 0;
    if (!ft_cetus_ready()) return 0;
    if (!ft_check_words(H.base + APPFW_PID_4038, G_PID_4038, 6u) ||
        !ft_check_words(H.base + APPFW_PID_4039, G_PID_4039, 6u)) {
        d->err = FTRIG_ERR_IPC_S2;
        return 0;
    }
    struct ft_ipc_s2_in i38 = { 0u, 0u, 0u };
    struct ft_ipc_s2_in i39 = { 0u, 0u, 0u };
    u32 e1 = 1u, e2 = 1u;
    APPFW_FN(ft_ipc_s2_fn_t, APPFW_PID_4038)(&i38, &e1);
    d->ipc_4038_calls++;
    ft_sleep_ms(45u);
    APPFW_FN(ft_ipc_s2_fn_t, APPFW_PID_4039)(&i39, &e2);
    d->ipc_4039_calls++;
    if (e1 != 0u || e2 != 0u) {
        d->err = FTRIG_ERR_IPC_S2;
        return 0;
    }
    return 1;
}

/* Movie REC Toggle via Ver. 2.01 OSAL Key Mailbox 0x005503E0 (UIBIZ_KEY_TACT_STARTSTOP = 0x1C)
 * Exact 4-arg osal_valloc_msg_wait(qid, &msg, 0x20, 1) + osal_free_msg(qid, msg) on send error! */
__attribute__((noinline))
static int ft_hw_toggle_movie_rec(volatile struct ftrig_data *d) {
    u32 sid = ft_read_active_sid();
    u32 sm  = ft_read_sysmode();
    if (!ftrig_is_shooting_sid(sid) || sm != FTRIG_SYSMODE_MOVIE) return 0;
    if (!ft_cetus_ready()) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_OSAL_VALLOC_GOT) < 0x10000ULL ||
        *(const volatile u64 *)(H.base + APPFW_OSAL_SND_GOT)    < 0x10000ULL ||
        *(const volatile u64 *)(H.base + APPFW_OSAL_FREE_GOT)   < 0x10000ULL ||
        !ft_check_words(H.base + APPFW_OSAL_VALLOC, G_OSAL_VALLOC, 4u) ||
        !ft_check_words(H.base + APPFW_OSAL_SND,    G_OSAL_SND,    4u) ||
        !ft_check_words(H.base + APPFW_OSAL_FREE,   G_OSAL_FREE,   4u)) {
        d->err = FTRIG_ERR_OSAL_REC;
        return 0;
    }
    osal_valloc_t   fn_alloc = APPFW_FN(osal_valloc_t,   APPFW_OSAL_VALLOC);
    osal_snd_msg_t  fn_snd   = APPFW_FN(osal_snd_msg_t,  APPFW_OSAL_SND);
    osal_free_msg_t fn_free  = APPFW_FN(osal_free_msg_t, APPFW_OSAL_FREE);

    for (u32 phase = 0u; phase < 2u; phase++) {
        if (!ftrig_osal_send_key_pulse(fn_alloc, fn_snd, fn_free,
                                       FTRIG_KEY_TACT_STARTSTOP, (phase == 0u) ? 1u : 0u)) {
            d->err = FTRIG_ERR_OSAL_REC;
            return 0;
        }
        d->osal_key_calls++;
        if (phase == 0u) ft_sleep_ms(40u);
    }
    return 1;
}

static inline u32 ft_rd_le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8u) | ((u32)p[2] << 16u) | ((u32)p[3] << 24u);
}

/* Strictly Read-Only (dir==0, 0% writes to LV DMA!) Center 1/2 LiveView 64x64 Luma ROI Capture */
__attribute__((noinline))
static int ft_hw_capture_center_half_roi(struct ft_roi_scratch *sc, u8 *roi_out) {
    static const char s_alloc[] = "_Z9dmm_allocjPj";
    static const char s_free[]  = "_Z8dmm_freej";
    static const char s_xfer[]  = "sen_dma_transfer";
    static const char s_mem[]   __attribute__((aligned(8))) = "/dev/mem";

    if (!sc || !roi_out || !ft_cetus_ready()) return 0;
    dlsym_t dl = ft_get_dlsym();
    if (!dl) return 0;
    dmm_alloc_t    fn_alloc = (dmm_alloc_t)   dl((void *)0, s_alloc);
    dmm_free_t     fn_free  = (dmm_free_t)    dl((void *)0, s_free);
    sen_dma_xfer_t fn_xfer  = (sen_dma_xfer_t)dl((void *)0, s_xfer);
    if (!fn_alloc || !fn_free || !fn_xfer) return 0;

    i64 fd = ft_sc6(FT_NR_OPENAT, FT_AT_FDCWD, (i64)s_mem, 0L | 0x101000L /* O_RDONLY|O_SYNC */, 0L, 0L, 0L);
    if (fd < 0) return 0;

    int yielded = scope_dmm_yield_acquire(H.base);
    u32 hdl = 0u;
    u64 phys = fn_alloc(FTRIG_DMM_SIZE, &hdl);
    int ok = 0;
    if (phys >= FTRIG_DRAM_LO && phys < FTRIG_DRAM_HI) {
        /* dir == 0u: STRICTLY READ-ONLY CP -> AP DMA! */
        if (fn_xfer(0u, (u64)FTRIG_CP_PRC_ADAM_BASE, phys, FTRIG_CP_PRC_ADAM_LEN) == 0u &&
            ft_sc6(FT_NR_PREAD64, fd, (i64)sc->prc_tmp, (i64)FTRIG_CP_PRC_ADAM_LEN, (i64)phys, 0L, 0L)
                == (i64)FTRIG_CP_PRC_ADAM_LEN) {
            const u8 *ring = sc->prc_tmp + FTRIG_CP_PRC_ADAM_OFF;
            u64 best_p = 0ULL;
            u32 best_w = 0u, best_h = 0u;
            for (u32 slot = 0u; slot < 4u; slot++) {
                const u8 *e = ring + slot * 0x74u;
                u32 w = ft_rd_le32(e + 0x04u);
                u32 h = ft_rd_le32(e + 0x08u);
                u64 p = (u64)ft_rd_le32(e + 0x0cu) | ((u64)ft_rd_le32(e + 0x10u) << 32u);
                if (w >= 320u && w <= 640u && h >= 180u && h <= 480u &&
                    p >= FTRIG_DRAM_LO && p + (u64)w * (u64)h * 2ULL < FTRIG_DRAM_HI) {
                    best_p = p; best_w = w; best_h = h;
                    break;
                }
            }
            if (best_p != 0ULL) {
                /* Center 1/2 ROI: x in [w/4 .. 3w/4), y in [h/4 .. 3h/4), sampled to 64x64 */
                u32 stride_b = best_w * 2u;
                u32 roi_w_px = best_w >> 1u;
                u32 roi_h_px = best_h >> 1u;
                u32 x0_px    = best_w >> 2u;
                u32 y0_px    = best_h >> 2u;
                u32 row_off  = (x0_px * 2u) & ~63u;
                u32 row_len  = ((roi_w_px * 2u) + 63u) & ~63u;
                if (row_off + row_len > stride_b) row_len = stride_b - row_off;
                if (row_len > 4096u) row_len = 4096u;
                u32 x_bias   = (x0_px * 2u) - row_off;

                ok = 1;
                for (u32 r = 0u; r < FTRIG_ROI_H; r++) {
                    u32 sy = y0_px + ((r * roi_h_px) >> 6u);
                    u64 src_row = best_p + (u64)sy * (u64)stride_b + (u64)row_off;
                    if (ft_sc6(FT_NR_PREAD64, fd, (i64)sc->prc_tmp, (i64)row_len, (i64)src_row, 0L, 0L)
                            != (i64)row_len) {
                        ok = 0;
                        break;
                    }
                    u8 *dst = roi_out + r * FTRIG_ROI_W;
                    for (u32 c = 0u; c < FTRIG_ROI_W; c++) {
                        u32 sx = (c * roi_w_px) >> 6u;
                        u32 byte_idx = x_bias + sx * 2u + 1u; /* UYVY: odd bytes are luma Y */
                        dst[c] = (byte_idx < row_len) ? sc->prc_tmp[byte_idx] : 0u;
                    }
                }
            }
        }
        (void)fn_free(hdl);
    }
    if (yielded) scope_dmm_yield_release(H.base);
    (void)ft_sc6(FT_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    return ok;
}

static u32 ft_label_init_once(volatile struct ftrig_data *d) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    dlsym_t sym = ft_get_dlsym();
    if (!sym) return 0u;
    u64 a  = (u64)sym((void *)0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!ft_check_words(lb + LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !ft_check_words(lb + LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    d->libobj_base = lb;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 0u;

    mktext_t mkt = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[FTRIG_NLABELS];
    for (u32 i = 0u; i < FTRIG_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + FTRIG_LABELS[i].va_a);
        if (!(cur_a == FTRIG_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (FTRIG_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + FTRIG_LABELS[i].va_b);
            if (!(cur_b == FTRIG_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int tid = mkt((void *)table, FTRIG_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (tid == -1 || ((u32)tid >> 24u) != 1u) return 3u;
        ids[i] = (u32)tid;
    }

    i64 fd = ft_sc6(FT_NR_OPENAT, FT_AT_FDCWD, (i64)s_pm, 2L /* O_RDWR */, 0L, 0L, 0L);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < FTRIG_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (ft_sc6(FT_NR_PWRITE64, fd, (i64)&v, 4L, (i64)(H.base + FTRIG_LABELS[i].va_a), 0L, 0L) != 4) {
            code = 5u; break;
        }
        if (FTRIG_LABELS[i].va_b) {
            if (ft_sc6(FT_NR_PWRITE64, fd, (i64)&v, 4L, (i64)(H.base + FTRIG_LABELS[i].va_b), 0L, 0L) != 4) {
                code = 5u; break;
            }
        }
    }
    (void)ft_sc6(FT_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void ft_ensure_labels(volatile struct ftrig_data *d) {
    if (!d) return;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &exp, 0xFFu, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 res = ft_label_init_once(d);
    __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
}

#else /* HOST_TEST stubs */
extern struct ftrig_data g_ftrig_host_data;
#define D() ((volatile struct ftrig_data *)&g_ftrig_host_data)
extern u32  ftrig_host_active_sid(void);
extern u32  ftrig_host_sysmode(void);
extern u32  ftrig_host_rec_active(void);
extern u32  ftrig_host_still_busy(void);
extern u32  ftrig_host_af_lock(void);
extern u32  ftrig_host_focus_mode(void);
extern void ftrig_host_mic_meters(u32 *c1l, u32 *c2l, u32 *c1p, u32 *c2p);
extern int  ftrig_host_fire_s2(void);
extern int  ftrig_host_toggle_rec(void);
extern int  ftrig_host_capture_roi(u8 *roi_out);
extern void ftrig_host_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg);
extern void ftrig_host_sleep_ms(u32 ms);

static u32  ft_read_active_sid(void)   { return ftrig_host_active_sid(); }
static u32  ft_read_sysmode(void)      { return ftrig_host_sysmode(); }
static u32  ft_read_rec_active(void)   { return ftrig_host_rec_active(); }
static u32  ft_read_still_busy(void)   { return ftrig_host_still_busy(); }
static u32  ft_read_af_lock_state(void){ return ftrig_host_af_lock(); }
static u32  ft_read_focus_mode(void)   { return ftrig_host_focus_mode(); }
static void ft_read_mic_meters(u32 *a, u32 *b, u32 *c, u32 *e) { ftrig_host_mic_meters(a, b, c, e); }
static int  ft_hw_fire_s2(volatile struct ftrig_data *d) {
    d->ipc_4038_calls++; d->ipc_4039_calls++;
    return ftrig_host_fire_s2();
}
static int  ft_hw_toggle_movie_rec(volatile struct ftrig_data *d) {
    d->osal_key_calls++;
    return ftrig_host_toggle_rec();
}
static int  ft_hw_capture_center_half_roi(struct ft_roi_scratch *sc, u8 *out) {
    (void)sc;
    return ftrig_host_capture_roi(out);
}
static void ft_post_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    (void)ux_post_toast(0ULL, UX_SRC_FIELD_TRIG, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    ftrig_host_toast(prio, accent, dur_ms, msg);
}
static void ft_sleep_ms(u32 ms) { ftrig_host_sleep_ms(ms); }
static inline natv_u64 ft_appfw_base(void) { return 0ULL; }
static inline void ft_request_appfw_redraw(void) {}
#endif

static u32 ft_alias_to_mode(int alias) {
    for (u32 i = 0u; i < FTRIG_NROWS; i++) {
        if ((int)FTRIG_ALIASES[i] == alias) return i;
    }
    return FTRIG_NROWS;
}

static void ft_copy_bytes(u8 *dst, const u8 *src, u32 n) {
    for (u32 i = 0u; i < n; i++) dst[i] = src[i];
}

static void ft_sync_hud(volatile struct ftrig_data *d) {
    d->hud.version      = FTRIG_VERSION;
    d->hud.mode         = d->active_mode;
    d->hud.armed        = d->armed_state;
    d->hud.shots_fired  = d->shots_fired;
    d->hud.rec_toggles  = d->rec_toggles;
    d->hud.last_metric  = d->last_metric;
    d->hud.baseline     = d->last_baseline;
    d->hud.cooldown_ms  = d->last_cooldown_ms;
    d->hud.burst_shots  = d->last_burst_shots;
    d->hud.disarmed_why = d->disarmed_why;
    __atomic_store_n(&d->hud.magic, FTRIG_MAGIC, __ATOMIC_RELEASE);
}

static void ft_reset_mode_sms(volatile struct ftrig_data *d, u32 mode) {
    ftrig_trap_init((struct ftrig_trap_sm *)&d->trap, (mode == FTRIG_MODE_TRAP_BURST) ? 1u : 0u);
    ftrig_motion_init((struct ftrig_motion_sm *)&d->motion);
    ftrig_lightning_init((struct ftrig_lightning_sm *)&d->lightning);
    ftrig_audio_init((struct ftrig_audio_sm *)&d->audio);
}

/* =========================================================================
 * Wave 41 NATV Unified Interactive Reticle Card & Corner Pill Integration
 * ========================================================================= */
__attribute__((noinline))
static volatile struct natv_bus *ft_natv_bus(void) {
    return natv_discover_bus(ft_appfw_base());
}

__attribute__((noinline))
static void ft_compute_meters(u32 mode, u32 sens, u32 metric, u32 focus_mode,
                              u32 *sig_pct, u32 *thr_pct) {
    ftrig_compute_meters(mode, sens, metric, focus_mode, sig_pct, thr_pct);
}

__attribute__((noinline))
static void ft_natv_clear_all(volatile struct ftrig_data *d) {
    if (d) __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
    volatile struct natv_bus *bus = ft_natv_bus();
    if (!bus) return;
    int c1 = natv_clear_card(bus, NATV_SRC_FIELD_TRIG);
    int c2 = natv_clear_pill(bus, NATV_SRC_FIELD_TRIG);
    if (c1 || c2) ft_request_appfw_redraw();
}

__attribute__((noinline))
static void ft_natv_publish_pill(volatile struct ftrig_data *d, int force) {
    if (!d) return;
    volatile struct natv_bus *bus = ft_natv_bus();
    if (!bus) return;
    u32 shots = d->shots_fired + d->rec_toggles;
    if (!force && shots == d->natv_last_shots) {
        int has_pill = 0;
        for (u32 i = 0u; i < NATV_MAX_PILLS; i++) {
            if (bus->pills[i].seq != 0u && bus->pills[i].src_id == NATV_SRC_FIELD_TRIG) {
                has_pill = 1;
                break;
            }
        }
        if (has_pill) return;
    }
    (void)natv_publish_pill(bus, NATV_SRC_FIELD_TRIG, NATV_ACCENT_GOLD,
                            NATV_PF_SHOW_REC, shots, 0u, "TRIG ARMED");
    d->natv_last_shots = shots;
    ft_request_appfw_redraw();
}

__attribute__((noinline))
static void ft_natv_publish_card(volatile struct ftrig_data *d, u32 mode,
                                 u32 sig_pct, u32 thr_pct, int force) {
    if (!d || mode == FTRIG_MODE_OFF || mode >= FTRIG_NROWS) return;
    if (__atomic_load_n(&d->natv_minimized, __ATOMIC_ACQUIRE) != 0u) return;
    volatile struct natv_bus *bus = ft_natv_bus();
    if (!bus) return;
    if (!force && bus->card.seq != 0u && bus->card.src_id != NATV_SRC_FIELD_TRIG) return;

    u32 sens  = ftrig_clamp_sens(__atomic_load_n(&d->sens_level, __ATOMIC_ACQUIRE));
    u32 shots = (mode == FTRIG_MODE_AUDIO_CLAP) ? (d->shots_fired + d->rec_toggles) : d->shots_fired;
    u32 armed = d->armed_state ? 1u : 0u;
    if (sig_pct > 100u) sig_pct = 100u;
    if (thr_pct > 100u) thr_pct = 100u;

    struct natv_card c;
    natv_zero_card(&c);
    c.src_id    = NATV_SRC_FIELD_TRIG;
    c.kind      = NATV_KIND_RETICLE_METER;
    c.accent    = NATV_ACCENT_GOLD;
    c.flags     = NATV_F_DISMISS_MENU | NATV_F_CAPTURE_LR | NATV_F_AUTO_HIDE_REC;
    c.ttl_ms    = 0u;
    c.meter_l   = sig_pct;
    c.meter_r   = 0u;
    c.meter_aux = thr_pct;
    c.prog_cur  = shots;
    c.prog_max  = (mode == FTRIG_MODE_TRAP_BURST) ? FTRIG_TRAP_BURST_MAX : 0u;

    const char *m_tag = (const char *)0;
    const char *m_sub = (const char *)0;
    switch (mode) {
        case FTRIG_MODE_TRAP_SINGLE: m_tag = "TRAP";      m_sub = "TRAP SINGLE"; break;
        case FTRIG_MODE_TRAP_BURST:  m_tag = "TRAP";      m_sub = "TRAP BURST";  break;
        case FTRIG_MODE_MOTION:      m_tag = "MOTION";    m_sub = "MOTION";      break;
        case FTRIG_MODE_LIGHTNING:   m_tag = "LIGHTNING"; m_sub = "LIGHTNING";   break;
        case FTRIG_MODE_AUDIO_CLAP:  m_tag = "CLAP";      m_sub = "CLAP";        break;
        default: return;
    }
    u32 pt = ftrig_append_str(c.title, 0u, NATV_TITLE_CAP, "FIELD TRIG * ");
    (void)ftrig_append_str(c.title, pt, NATV_TITLE_CAP, m_tag);
    u32 p1 = ftrig_append_str(c.line1, 0u, NATV_LINE_CAP, m_sub);
    (void)ftrig_append_str(c.line1, p1, NATV_LINE_CAP, armed ? " * ARMED" : " * STANDBY");

    u32 p2 = 0u;
    p2 = ftrig_append_str(c.line2, p2, NATV_LINE_CAP, "SENS ");
    p2 = ftrig_append_u32(c.line2, p2, NATV_LINE_CAP, sens);
    p2 = ftrig_append_str(c.line2, p2, NATV_LINE_CAP, "/10 * THR ");
    p2 = ftrig_append_u32(c.line2, p2, NATV_LINE_CAP, thr_pct);
    p2 = ftrig_append_str(c.line2, p2, NATV_LINE_CAP, " * SIG ");
    (void)ftrig_append_u32(c.line2, p2, NATV_LINE_CAP, sig_pct);

    u32 p3 = 0u;
    p3 = ftrig_append_str(c.line3, p3, NATV_LINE_CAP, "SHOTS: ");
    p3 = ftrig_append_u32(c.line3, p3, NATV_LINE_CAP, d->shots_fired);
    if (mode == FTRIG_MODE_TRAP_BURST) {
        p3 = ftrig_append_str(c.line3, p3, NATV_LINE_CAP, " * BURST ");
        p3 = ftrig_append_u32(c.line3, p3, NATV_LINE_CAP, d->last_burst_shots);
        (void)ftrig_append_str(c.line3, p3, NATV_LINE_CAP, "/20");
    } else if (mode == FTRIG_MODE_AUDIO_CLAP) {
        p3 = ftrig_append_str(c.line3, p3, NATV_LINE_CAP, " * REC: ");
        (void)ftrig_append_u32(c.line3, p3, NATV_LINE_CAP, d->rec_toggles);
    }

    natv_copy_str(c.hints, NATV_HINTS_CAP, "[L/R] SENS  [MENU] BG");

    int changed = force ||
                  (sig_pct != d->natv_last_sig) ||
                  (thr_pct != d->natv_last_thr) ||
                  (shots   != d->natv_last_shots) ||
                  (armed   != d->natv_last_armed) ||
                  (bus->card.seq == 0u);
    (void)natv_publish_card(bus, &c);
    d->natv_last_sig   = sig_pct;
    d->natv_last_thr   = thr_pct;
    d->natv_last_shots = shots;
    d->natv_last_armed = armed;
    if (changed) ft_request_appfw_redraw();
}

__attribute__((noinline))
static int ft_natv_poll_keys(volatile struct ftrig_data *d, u32 mode, u32 focus_mode) {
    if (!d || mode == FTRIG_MODE_OFF || mode >= FTRIG_NROWS) return 0;
    volatile struct natv_bus *bus = ft_natv_bus();
    if (!bus) return 0;

    int sens_changed = 0;
    natv_u32 seq = (natv_u32)__atomic_load_n(&d->natv_action_seq, __ATOMIC_ACQUIRE);
    for (u32 iter = 0u; iter < 4u; iter++) {
        natv_u32 key = natv_poll_action(bus, NATV_SRC_FIELD_TRIG, &seq);
        if (key == NATV_KEY_NONE) break;
        if (key == NATV_KEY_LEFT || key == NATV_KEY_RIGHT) {
            u32 cur = ftrig_clamp_sens(__atomic_load_n(&d->sens_level, __ATOMIC_ACQUIRE));
            if (key == NATV_KEY_LEFT && cur > FTRIG_SENS_MIN) cur--;
            if (key == NATV_KEY_RIGHT && cur < FTRIG_SENS_MAX) cur++;
            __atomic_store_n(&d->sens_level, cur, __ATOMIC_RELEASE);
            __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
            (void)natv_clear_pill(bus, NATV_SRC_FIELD_TRIG);
            u32 sp = 0u, tp = 50u;
            ft_compute_meters(mode, cur, d->last_metric, focus_mode, &sp, &tp);
            ft_natv_publish_card(d, mode, sp, tp, 1);
            sens_changed = 1;
        } else if (key == NATV_KEY_MENU) {
            __atomic_store_n(&d->natv_minimized, 1u, __ATOMIC_RELEASE);
            (void)natv_clear_card(bus, NATV_SRC_FIELD_TRIG);
            ft_natv_publish_pill(d, 1);
        }
    }
    __atomic_store_n(&d->natv_action_seq, (u32)seq, __ATOMIC_RELEASE);
    return sens_changed;
}

/* Single worker step (shared verbatim by target SCHED_OTHER worker and HOST_TEST!) */
static u32 ft_worker_step_once(volatile struct ftrig_data *d, struct ft_roi_scratch *sc, u32 dt_ms) {
    u32 req = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);
    if (req >= FTRIG_NROWS) req = FTRIG_MODE_OFF;
    int mode_changed = 0;
    if (req != d->active_mode) {
        d->active_mode = req;
        ft_reset_mode_sms(d, req);
        mode_changed = 1;
    }
    if (req == FTRIG_MODE_OFF) {
        d->armed_state = 0u;
        ft_natv_clear_all(d);
        ft_sync_hud(d);
        return 0u;
    }

    if (__atomic_load_n(&d->sens_level, __ATOMIC_ACQUIRE) == 0u) {
        __atomic_store_n(&d->sens_level, FTRIG_SENS_DEFAULT, __ATOMIC_RELEASE);
    }

    u32 fmode_now = (req == FTRIG_MODE_TRAP_SINGLE || req == FTRIG_MODE_TRAP_BURST)
                    ? ft_read_focus_mode() : 0u;
    int key_nudged = ft_natv_poll_keys(d, req, fmode_now);
    u32 sens = ftrig_clamp_sens(__atomic_load_n(&d->sens_level, __ATOMIC_ACQUIRE));

    u32 sid = ft_read_active_sid();
    u32 sm  = ft_read_sysmode();
    u32 rec = ft_read_rec_active();
    u32 why = ftrig_check_arm_guard(req, sid, sm, rec);
    u32 armed = (why == FTRIG_DISARM_OK) ? 1u : 0u;
    d->disarmed_why = why;
    d->armed_state  = armed;

    u32 act = FTRIG_ACT_NONE;
    u32 meter_metric = 0u;
    if (req == FTRIG_MODE_TRAP_SINGLE || req == FTRIG_MODE_TRAP_BURST) {
        u32 af_st = ft_read_af_lock_state();
        u32 busy  = ft_read_still_busy();
        u32 sharp = 0u;
        if (armed && fmode_now == FTRIG_FMODE_MF && sc) {
            if (ft_hw_capture_center_half_roi(sc, sc->cur_roi)) {
                d->roi_reads_ok++;
                sharp = ftrig_roi_sharpness(sc->cur_roi, FTRIG_ROI_W, FTRIG_ROI_H);
            } else {
                d->roi_reads_fail++;
            }
        }
        act = ftrig_trap_step_sens((struct ftrig_trap_sm *)&d->trap, af_st, fmode_now,
                                   sharp, busy, armed, dt_ms, sens);
        d->last_metric      = (fmode_now == FTRIG_FMODE_MF) ? sharp : af_st;
        d->last_baseline    = (fmode_now == FTRIG_FMODE_MF) ? ftrig_trap_sharp_thr(sens) : FTRIG_AF_LOCKED_CMP;
        d->last_cooldown_ms = d->trap.defocus_ms;
        d->last_burst_shots = d->trap.burst_count;
        meter_metric        = d->last_metric;
    } else if (req == FTRIG_MODE_MOTION) {
        int do_step = 1;
        const u8 *p_prev = (const u8 *)0, *p_cur = (const u8 *)0;
        u32 step_armed = 0u;
        if (armed && sc) {
            if (ft_hw_capture_center_half_roi(sc, sc->cur_roi)) {
                d->roi_reads_ok++;
                p_prev = sc->prev_roi;
                p_cur  = sc->cur_roi;
                step_armed = armed;
            } else {
                d->roi_reads_fail++;
                do_step = 0;
            }
        }
        if (do_step) {
            act = ftrig_motion_step_sens((struct ftrig_motion_sm *)&d->motion,
                                         p_prev, p_cur, FTRIG_ROI_W, FTRIG_ROI_H,
                                         step_armed, dt_ms, sens);
            if (step_armed) ft_copy_bytes(sc->prev_roi, sc->cur_roi, FTRIG_ROI_PIXELS);
        }
        d->last_metric      = d->motion.last_sad;
        d->last_baseline    = d->motion.last_edge_sad;
        d->last_cooldown_ms = d->motion.cooldown_ms;
        d->last_burst_shots = 0u;
        meter_metric        = (d->motion.last_sad >= d->motion.last_edge_sad)
                              ? d->motion.last_sad : d->motion.last_edge_sad;
    } else if (req == FTRIG_MODE_LIGHTNING) {
        int do_step = 1;
        const u8 *p_cur = (const u8 *)0;
        u32 step_armed = 0u;
        if (armed && sc) {
            if (ft_hw_capture_center_half_roi(sc, sc->cur_roi)) {
                d->roi_reads_ok++;
                p_cur = sc->cur_roi;
                step_armed = armed;
            } else {
                d->roi_reads_fail++;
                do_step = 0;
            }
        }
        if (do_step) {
            act = ftrig_lightning_step_sens((struct ftrig_lightning_sm *)&d->lightning,
                                            p_cur, FTRIG_ROI_W, FTRIG_ROI_H,
                                            step_armed, dt_ms, sens);
        }
        d->last_metric      = (d->lightning.last_delta > 0) ? (u32)d->lightning.last_delta : 0u;
        d->last_baseline    = d->lightning.base_q8 >> 8u;
        d->last_cooldown_ms = d->lightning.cooldown_ms;
        d->last_burst_shots = 0u;
        meter_metric        = d->last_metric;
    } else if (req == FTRIG_MODE_AUDIO_CLAP) {
        u32 c1l = 0u, c2l = 0u, c1p = 0u, c2p = 0u;
        ft_read_mic_meters(&c1l, &c2l, &c1p, &c2p);
        act = ftrig_audio_step_sens((struct ftrig_audio_sm *)&d->audio,
                                    c1l, c2l, c1p, c2p, sm, armed, dt_ms, sens);
        u32 lvl = (c1l >= c2l) ? c1l : c2l;
        u32 pk  = (c1p >= c2p) ? c1p : c2p;
        d->last_metric      = pk;
        d->last_baseline    = d->audio.floor_q4 >> 4u;
        d->last_cooldown_ms = d->audio.debounce_ms;
        d->last_burst_shots = 0u;
        meter_metric        = (lvl >= pk) ? lvl : pk;
    }

    if (act == FTRIG_ACT_FIRE_S2) {
        if (ft_hw_fire_s2(d)) {
            d->shots_fired++;
            if (req == FTRIG_MODE_TRAP_SINGLE || req == FTRIG_MODE_TRAP_BURST) d->trap_hits++;
            else if (req == FTRIG_MODE_MOTION)    d->motion_hits++;
            else if (req == FTRIG_MODE_LIGHTNING) d->lightning_hits++;
            else if (req == FTRIG_MODE_AUDIO_CLAP) d->clap_hits++;
            ftrig_format_fire_toast((char *)d->toast_buf, req, d->shots_fired, 0u);
            ft_post_toast(UX_PRIO_ACTION, UX_ACCENT_TEAL, 1200u, (const char *)d->toast_buf);
        }
    } else if (act == FTRIG_ACT_TOGGLE_REC) {
        if (ft_hw_toggle_movie_rec(d)) {
            d->rec_toggles++;
            d->clap_hits++;
            ftrig_format_fire_toast((char *)d->toast_buf, req, d->rec_toggles, 1u);
            ft_post_toast(UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u, (const char *)d->toast_buf);
        }
    }

    if (__atomic_load_n(&d->natv_minimized, __ATOMIC_ACQUIRE) != 0u) {
        ft_natv_publish_pill(d, (act != FTRIG_ACT_NONE) ? 1 : 0);
    } else {
        u32 sig_pct = 0u, thr_pct = 50u;
        ft_compute_meters(req, sens, meter_metric, fmode_now, &sig_pct, &thr_pct);
        ft_natv_publish_card(d, req, sig_pct, thr_pct,
                             (mode_changed || key_nudged || act != FTRIG_ACT_NONE) ? 1 : 0);
    }

    ft_sync_hud(d);
    return act;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6worker"), used, noinline))
#endif
void *ftrig_worker_main(void *arg) {
    (void)arg;
    volatile struct ftrig_data *d = D();
    if (!d) return (void *)0;
restart_worker:
    __atomic_store_n(&d->worker_state, FT_WORKER_RUNNING, __ATOMIC_RELEASE);

    struct ft_roi_scratch *sc = (struct ft_roi_scratch *)0;
#ifndef HOST_TEST
    sc = (struct ft_roi_scratch *)ft_anon_mmap(d, FT_SCRATCH_BYTES);
    if (!sc) d->err = FTRIG_ERR_MMAP;
#endif

    while (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE)) {
        u32 req = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);
        if (req == FTRIG_MODE_OFF) break;
        u32 dt_ms = (req == FTRIG_MODE_MOTION) ? 25u : 10u;
        (void)ft_worker_step_once(d, sc, dt_ms);
        ft_sleep_ms(dt_ms);
    }

#ifndef HOST_TEST
    if (sc) ft_anon_munmap(d, sc, FT_SCRATCH_BYTES);
#endif
    d->active_mode = FTRIG_MODE_OFF;
    d->armed_state = 0u;
    ft_natv_clear_all(d);
    ft_sync_hud(d);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, FT_WORKER_STOPPED, __ATOMIC_SEQ_CST);
    /* Dekker race guard: re-enter if a new mode was committed during teardown! */
    if (!__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) &&
        __atomic_load_n(&d->req_mode, __ATOMIC_SEQ_CST) != FTRIG_MODE_OFF) {
        u32 exp = FT_WORKER_STOPPED;
        if (__atomic_compare_exchange_n(&d->worker_state, &exp, FT_WORKER_STARTING,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            goto restart_worker;
        }
    }
    return (void *)0;
}

#ifndef HOST_TEST
static void ft_ensure_worker(volatile struct ftrig_data *d) {
    u32 exp = FT_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, FT_WORKER_STARTING,
                                     0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
    dlsym_t sym = ft_get_dlsym();
    if (!sym) {
        d->err = FTRIG_ERR_NO_DLSYM;
        __atomic_store_n(&d->worker_state, FT_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    pt_create_t       p_create = (pt_create_t)      sym((void *)0, "pthread_create");
    pt_attr_init_t    p_ainit  = (pt_attr_init_t)   sym((void *)0, "pthread_attr_init");
    pt_attr_setint_t  p_detach = (pt_attr_setint_t) sym((void *)0, "pthread_attr_setdetachstate");
    pt_attr_setint_t  p_policy = (pt_attr_setint_t) sym((void *)0, "pthread_attr_setschedpolicy");
    pt_attr_destroy_t p_adest  = (pt_attr_destroy_t)sym((void *)0, "pthread_attr_destroy");
    if (!p_create) {
        d->err = FTRIG_ERR_PTHREAD;
        __atomic_store_n(&d->worker_state, FT_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    u64 attr[16];
    for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
    const void *ap = (const void *)0;
    if (p_ainit && p_detach && p_ainit(attr) == 0) {
        (void)p_detach(attr, 1); /* PTHREAD_CREATE_DETACHED */
        if (p_policy) (void)p_policy(attr, 0); /* SCHED_OTHER */
        ap = attr;
    }
    u64 tid = 0ULL;
    void *(*fn)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    int rc = p_create(&tid, ap, fn, (void *)0);
    if (ap && p_adest) (void)p_adest(attr);
    if (rc != 0) {
        d->err = FTRIG_ERR_PTHREAD;
        __atomic_store_n(&d->worker_state, FT_WORKER_STOPPED, __ATOMIC_RELEASE);
    } else {
        d->worker_spawns++;
    }
}
#endif

/* =========================================================================
 * Sony AppFW Menu Callbacks (avail / lock-free get / set / commit / cond / putback)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#endif
u32 ftrig_avail(void) {
    volatile struct ftrig_data *d = D();
#ifndef HOST_TEST
    ft_ensure_labels(d);
#else
    (void)d;
#endif
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% Lock-Free get(): 0 svc, 0 bl, 0 blr! Maps mode 0..5 -> stock idx60 {0,1,2,3,4,6}! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), used, noinline))
#endif
u32 ftrig_get(void) {
    volatile struct ftrig_data *d = D();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    u32 m  = (st >= 1u && st <= FTRIG_NROWS) ? (st - 1u) : __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m == 5u) ? 6u : ((m < 5u) ? m : 0u);
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), used, noinline))
#endif
u32 ftrig_set(u32 raw_val) {
    volatile struct ftrig_data *d = D();
    if (!d) return 1u;
    if (raw_val < 5u || raw_val == 6u) {
        u32 mode = (raw_val == 6u) ? 5u : raw_val;
        __atomic_store_n(&d->staged, mode + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), used, noinline))
#endif
u32 ftrig_commit(u32 alias) {
    volatile struct ftrig_data *d = D();
    if (!d) return 0u;
#ifndef HOST_TEST
    ft_ensure_labels(d);
#endif
    u32 st   = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 mode = ft_alias_to_mode((int)alias);
    if (mode >= FTRIG_NROWS && st >= 1u && st <= FTRIG_NROWS) mode = st - 1u;
    if (mode >= FTRIG_NROWS) return 0u;

    d->commits++;
    d->last = FTRIG_ALIASES[mode];
    d->err  = FTRIG_ERR_NONE;
    __atomic_store_n(&d->ui_mode,  mode, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, mode, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);

    ftrig_format_mode_toast((char *)d->toast_buf, mode);
    if (mode == FTRIG_MODE_OFF) {
        __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
        d->armed_state = 0u;
        ft_natv_clear_all(d);
        ft_post_toast(UX_PRIO_ACTION, UX_ACCENT_SLATE, 1500u, (const char *)d->toast_buf);
    } else {
        __atomic_store_n(&d->shutdown, 0u, __ATOMIC_RELEASE);
        u32 sens = ftrig_clamp_sens(__atomic_load_n(&d->sens_level, __ATOMIC_ACQUIRE));
        __atomic_store_n(&d->sens_level, sens, __ATOMIC_RELEASE);
        __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
        volatile struct natv_bus *bus = ft_natv_bus();
        if (bus) {
            (void)natv_clear_pill(bus, NATV_SRC_FIELD_TRIG);
            u32 sp = 0u, tp = 50u;
            ft_compute_meters(mode, sens, 0u, 0u, &sp, &tp);
            ft_natv_publish_card(d, mode, sp, tp, 1);
            if (__atomic_load_n(&bus->magic, __ATOMIC_ACQUIRE) == NATV_MAGIC) {
                __atomic_store_n(&d->natv_action_seq,
                                 (u32)__atomic_load_n(&bus->action_seq, __ATOMIC_ACQUIRE),
                                 __ATOMIC_RELEASE);
            }
        }
        ft_post_toast(UX_PRIO_ACTION, UX_ACCENT_GOLD, 1800u, (const char *)d->toast_buf);
#ifndef HOST_TEST
        ft_ensure_worker(d);
#endif
    }
    ft_sync_hud(d);
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), used, noinline))
#endif
u32 ftrig_cond(void) {
    volatile struct ftrig_data *d = D();
#ifndef HOST_TEST
    ft_ensure_labels(d);
#else
    (void)d;
#endif
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Clean Level 38 Put-Back hook (invoked by reclaim_pb_loader.c @ H+0x34 BEFORE unhooking!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.7putback"), used, noinline))
#endif
void ftrig_putback(void) {
    volatile struct ftrig_data *d = D();
    if (!d) return;
    __atomic_store_n(&d->req_mode, FTRIG_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->ui_mode,  FTRIG_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    for (u32 i = 0u; i < 30u; i++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == FT_WORKER_STOPPED) break;
        ft_sleep_ms(20u);
    }
    d->active_mode = FTRIG_MODE_OFF;
    d->armed_state = 0u;
    ft_natv_clear_all(d);
    ft_sync_hud(d);
}
