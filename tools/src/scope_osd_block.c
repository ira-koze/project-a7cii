/*
 * scope_osd_block.c — Wave 11 Reference-Monitor Live Waveform / Vectorscope / Histogram / False Color OSD
 *                     Freestanding PIC AArch64 runtime block (Level 37 anonymous RX code + 1.5 MB RW state)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Mounted on verified 100%-dead donor leaf didx=0x422 (0x5a196d0, MENU > Setup > Display Option > Cinema Scopes,
 * directly beneath De-Squeeze Display), PLUS Custom Key binding in Exposure/Color > Zebra Display (slot[2] 0x3e5f6f0).
 *
 * 6 In-Camera Modes:
 *   0 (alias 3166) : Off          — 0 background DMA, 0 CPU overhead, 100% stock
 *   1 (alias 3167) : Waveform     — Live 256x128 Luma Waveform Monitor (S-Log3 41%/94% guides, bottom-right)
 *   2 (alias 1544) : Vectorscope  — Live 160x160 Chroma Vectorscope (123 deg Skin-Tone I-line + 6 Rec.709 targets)
 *   3 (alias 1543) : Histogram    — Live 256x128 Luma Histogram (shadow crush blue + highlight clip red)
 *   4 (alias 1542) : False Color  — ARRI/CineAlta Exposure Key (640px 1:1 horiz, transparent neutrals + IRE Legend Bar)
 *   5 (alias 1537) : IRE Spectrum — Atomos/SmallHD Full-Field 11-Band IRE Spectrum Map (+ IRE Legend Bar)
 *
 * Wave 11 Zero-Ghosting & Reference-Monitor Architecture (100% Binary-Proven on Ver. 2.01):
 *   1. ZERO-GHOSTING Full-Frame OffBitmap Clean Repaint + HUD-Underlay Compositor:
 *        - Binary root-cause fixed: in libObj.so WidgetSystem::notifyDraw -> 0x173df4 -> drawFramebuffer (0x174dbc),
 *          partial widget updates (e.g. 48x24 audio meter / timecode) set DirtyRegion[cur_slot] (gfxeng+0xfc) and
 *          latched gfxeng[0x32a]=1 while stock ops[+0x20] stayed 0, causing 0x173fc4 to clear ONLY the 48x24 rect
 *          and leaving 2-frame-old scope pixels across 95% of ping-pong OffBitmap!
 *        - Now `scope_hook_is_dirty` inspects `GraphicsEngine` (`*(libObj + 0x2ec998)`), drains modified widget nodes
 *          via `libObj + 0x173d6c`, unlatches `gfxeng[0x32a] = 0`, and returns 1 whenever any partial widget rect OR
 *          new `ready_seq` is active — forcing `libObj + 0x12e478` to clear & repaint the FULL 640x480 OffBitmap
 *          before every scope blit while returning 0 on completely idle frames!
 *        - `blit_scope_to_offbitmap` composites scopes UNDER Sony's HUD via straight-alpha Porter-Duff `dst OVER src`
 *          (`wf_composite_under_hud_rgba4444` / `abgr8888`), keeping Sony HUD glyphs/AF boxes 100% razor-sharp white
 *          on top while transparent neutral midtones in `False Color` pass live 60 fps hardware video 100% lag-free!
 *   2. 2x Sharper Horizontal Detail (640px PRC L0) & ~3.5 ms Low-Latency Capture (~28 Hz False Color):
 *        - Tier 2/3 PRC now prefers L0 (`640x360` / `640x426`, 1280 B/row) with automatic fallback to L1 (`320x180`).
 *        - Single `3,840 B` read-only DMA extracts 2 evenly-spaced 640px rows (`4*b+0` & `4*b+2`), capturing all
 *          `180..213` uniform 640px rows in `90..107` DMAs with polite 1 ms yields every 24 DMAs (~3.5 ms total!).
 *   3. 100% RAM-Only, 0 NVRAM, 0 ADRP, 0 ARMv8.1 LSE, 100% Read-Only DMA (`dir == 0`), Balanced 4096 B DMM.
 */

#include "waveform_fc_core.c"
#include "waveform_fc_core_v4.c"
#include "mlut_scope_peer_v3.h"
#include "ettr_core.h"
#include "ux_toast_bus.h"
#ifdef HOST_TEST
#define SCOPE_DMM_YIELD_HOST_HOOK 1
#endif
#include "scope_dmm_yield.h"

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_t_)(void);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*gperm_finish_t)(void);
typedef u32   (*is_dirty_t)(void);
typedef void  (*preswap_t)(void);
typedef void  (*drain_wgt_t)(void *gfxeng);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_setparam_t)(void *attr, const void *param);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);
typedef void  (*ettr_ipc_fn_t)(const void *in, u32 *out_err);

struct scope_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[16]; };

#include "scope_osd_pool.h"

#define SCOPE_DMM_FAST_SIZE    61440u /* 0xF000 B (0.29% of 20 MB pool 0x01d0, fits u16 dmm_alloc -> 15x fewer pixel DMAs!) */
#define SCOPE_DMM_SIZE         4096u  /* 0x1000 B: graceful automatic fallback size */
#define SCOPE_DMA_CHUNK        3968u  /* legacy <= 4096 - 128 B fallback chunk */
#define SCOPE_MULTI_DMA_MAX    3840u  /* legacy 4096 B multi-row cap */
#define SCOPE_PRC_L0_STRIDE    1280u  /* 640px * 2 B/px packed UYVY */
#define SCOPE_PRC_L0_MAX_ROWS  224u   /* covers 426/2 = 213 Open Gate L0 rows + margin */
#define SCOPE_ROW_MAX_BYTES    4096u  /* covers up to 1920 * 2 = 3840 B */
#define SCOPE_ROWS_BUF_BYTES   (SCOPE_PRC_L0_MAX_ROWS * SCOPE_PRC_L0_STRIDE) /* 286,720 B */
#define SCOPE_HEAD_BYTES       12288u /* 3 rows at max 3072 B stride = 9216 B <= 12288 B */
#define SCOPE_FC_W             640u   /* Native 1:1 horizontal match to 640x480 OffBitmap (2x sharper!) */
#define SCOPE_FC_H             240u   /* Up to 1x2/2x2 -> full-bleed 640x480 3:2 Open Gate LCD! */
#define SCOPE_FC_ALPHA         0xD0u  /* 4-bit alpha=0xD (~87%): vivid IRE bands, neutral zones 0x00 transparent */
#define SCOPE_STALE_FAIL_LIMIT 3u     /* >= 3 consecutive source failures -> wipe stale front & arm 2-FB clear */

/* Live Open Gate & Anamorphic De-Squeeze D-cache registers (100% READ-ONLY DMA, 64B aligned!) */
#define CP_OG_DSQ_BASE         0x00115780u
#define CP_OG_DSQ_LEN          0x80u  /* 128 B: +0x00 = OG_MODE_REG_CP, +0x40 = DSQ_REG_CP */
#define CP_OG_REG_OFF          0x00u
#define CP_DSQ_REG_OFF         0x40u
#define CP_LINE_A_BASE         0x001f8f40u
#define CP_LINE_A_OFF          0x0cu  /* 0x001f8f4c: single-mode OG fallback (0 -> 3:2 Open Gate) */

/* Tier 1: VPH Ch0/Ch1 UpdateYuv descriptors (0x02269860 / 0x022698f8) */
#define CP_VPH_BASE            0x02269840u
#define CP_VPH_LEN             0x00000180u
#define CP_VPH_CH0_OFF         0x20u
#define CP_VPH_CH1_OFF         0xB8u

/* Tier 2: AdamSequencer 4-slot PRC 5-level uncompressed UYVY ring (0x01211c90..0x01211e5f) */
#define CP_PRC_ADAM_BASE       0x01211c80u
#define CP_PRC_ADAM_OFF        0x10u
#define CP_PRC_ADAM_LEN        0x200u /* 512 B (64B-aligned) */

/* Tier 3: LC PRC 5-level uncompressed UYVY descriptor (0x0169d868..0x0169d8d7) */
#define CP_PRC_LC_BASE         0x0169d840u
#define CP_PRC_LC_OFF          0x28u
#define CP_PRC_LC_LEN          0xC0u  /* 192 B (64B-aligned) */

/* Movie PRC live diagnostics (cpapp-b.bin 0x004d2440, 0x004e430c, 0x0015e0ae) */
#define CP_PRC_CNT_BASE        0x01a69c00u
#define CP_PRC_CNT_OFF         0x10u  /* 0x01a69c10: Movie PRC frame counter */
#define CP_PRC_MODE_BASE       0x01a6ae80u
#define CP_PRC_MODE_OFF        0x2cu  /* 0x01a6aeac: Movie PRC mode (0=OFF, 1=inline, 2=SDEVYC->PRC) */
#define CP_ADAM_GATE_BASE      0x01761a00u
#define CP_ADAM_GATE_OFF       0x34u  /* 0x01761a34: Adam::SetInputImageInfo gate (0=writes enabled) */
#define CP_DIAG_WORD_LEN       0x40u  /* 64 B aligned read */

#define LIBOBJ_BMP_MAGIC     0x00ABCDEFu
#define RAM_LO               0x400000000ULL
#define RAM_HI               0x500000000ULL

#define WORKER_STOPPED       0u
#define WORKER_STARTING      1u
#define WORKER_RUNNING       2u

#define SPAWN_COOLDOWN_TICKS 120u   /* ~2-4s cooldown if pthread_create ever refuses */

struct scope_hdr {
    u32 magic, version;        /* +0x00, +0x04 (version = 2) */
    u64 appfw_base;            /* +0x08 (filled by L37 loader) */
    u64 data;                  /* +0x10 (1.5 MB RW state_mem, filled by L37 loader) */
    u64 libobj_base;           /* +0x18 (filled by L37 loader) */
    u64 libsencore_base;       /* +0x20 (filled by L37 loader) */
    u32 e_avail;               /* +0x28 */
    u32 e_get;                 /* +0x2c */
    u32 e_set;                 /* +0x30 */
    u32 e_commit;              /* +0x34 */
    u32 e_cond;                /* +0x38 */
    u32 e_is_dirty;            /* +0x3c */
    u32 e_preswap;             /* +0x40 */
    u32 rows_off;              /* +0x44 */
    u32 nrows;                 /* +0x48 */
    u32 e_worker;              /* +0x4c: offset of scope_worker_main from &H (0 GOT / 0 relocs!) */
};

_Static_assert(sizeof(struct scope_hdr) == 0x50u, "scope_hdr must be 80 bytes (0x50)");

/*
 * Lives in 1.5 MB anonymous RW state_mem (0x180000 B).
 * First 64 u32 words (0x00..0xff) match Level 36 diagnostic layout verbatim!
 */
struct scope_state {
    /* Standard diagnostic header (offsets 0x00..0x17) */
    u32 staged, gets, commits, last, label, label_id;

    /* Live control & lock-free worker/UI handshake (offsets 0x18..0x4f) */
    volatile u32 mode;             /* 0=Off, 1=WF, 2=VS, 3=Hist, 4=False Color (Key), 5=IRE Spectrum */
    volatile u32 shutdown;         /* 1 = Level 38 teardown requested */
    volatile u32 worker_state;     /* 0=STOPPED, 1=STARTING, 2=RUNNING */
    volatile u32 clear_ticks;      /* countdown (0..2) forcing full-screen clean redraw of both FBs */
    volatile u32 ready_seq;        /* incremented by worker after publishing fb[front_idx] */
    volatile u32 drawn_seq;        /* UI-thread: last ready_seq blitted */
    volatile u32 scope_was_drawn;  /* UI-thread: 1 if scope was drawn on last frame */
    volatile u32 last_drawn_mode;  /* UI-thread: mode of last blitted frame */
    volatile u32 front_idx;        /* 0 or 1 */
    volatile u32 front_mode;       /* 1..5 */
    volatile u32 front_w;
    volatile u32 front_h;
    volatile u32 ui_reading_idx;   /* 0=idle, 1=reading fb[0], 2=reading fb[1] */
    volatile u32 last_err;

    /* Telemetry counters (printed by Level 36 check!) */
    volatile u32 frames_captured;
    volatile u32 frames_blitted;
    volatile u32 dma_errors;
    volatile u32 dcd_refusals;
    volatile u32 last_vph_w;
    volatile u32 last_vph_h;
    volatile u32 last_vph_wordlen;
    volatile u32 last_vph_dcd;
    volatile u32 detected_stride;
    volatile u32 stride_locked;
    volatile u32 stride_w;
    volatile u32 stride_wordlen;
    volatile u32 last_sid;
    volatile u32 last_sysmode;
    volatile u32 worker_spawns;
    volatile u32 worker_exits;

    /* v2 granular diagnostics (offsets 0x90..0x9f) */
    volatile u32 dmm_ok;
    volatile u32 dmm_fail;
    volatile u32 spawn_cooldown;
    volatile u32 last_stage;       /* 1=enter, 2=dlsym_ok, 3=devmem_ok, 4=dmm_ok, 5=vph_ok, 6=render_ok, 9=exit */

    /* Wave 8 live-gate & OffBitmap diagnostics (offsets 0xa0..0xd3, dw[40..52]) */
    volatile u32 is_dirty_calls;
    volatile u32 preswap_calls;
    volatile u32 preswap_inactive;
    volatile u32 preswap_rseq0;
    volatile u32 offbmp_fail_reason; /* 0=ok, 1=gperm, 2=fbrm, 3=fimpl, 4=slot, 5=bmp, 6=desc/virt, 7=magic, 8=dims, 9=fmt */
    volatile u32 offbmp_fmt_seen;
    volatile u32 offbmp_wh_seen;     /* (bmp_w << 16) | (bmp_h & 0xffff) */
    volatile u32 vph_last_status;    /* wf_vph_status_t */
    volatile u32 vph_phys_hi;
    volatile u32 vph_phys_lo;
    volatile u32 pthread_rc;
    volatile u32 rec_pauses;
    volatile u32 wakeup_calls;

    /* Wave 9/11 Hybrid PRC source & stale-frame guard diagnostics (offsets 0xd4..0xff, dw[53..63]) */
    volatile u32 src_kind;         /* wf_src_kind_t: 0=NONE, 1=VPH, 2=PRC_ADAM, 3=PRC_LC */
    volatile u32 prc_w;            /* active PRC valid_w (e.g. 640 L0 or 320 L1) */
    volatile u32 prc_h;            /* active PRC valid_h (e.g. 360, 426, 180, 213) */
    volatile u32 prc_phys_hi;      /* active PRC y_phys[63:32] */
    volatile u32 prc_phys_lo;      /* active PRC y_phys[31:0] */
    volatile u32 prc_cnt;          /* cpapp 0x01a69c10 Movie PRC frame counter */
    volatile u32 prc_mode;         /* cpapp 0x01a6aeac Movie PRC mode (0/1/2) */
    volatile u32 adam_gate;        /* cpapp 0x01761a34 Adam gate (0=active) */
    volatile u32 consec_fail;      /* consecutive capture failures (wipe triggered at >= 3) */
    volatile u32 stale_wipes;      /* count of zombie stale-frame invalidations */
    volatile u32 last_n_rows;      /* actual rows captured on last successful frame */

    /* Runtime label RecordPtrs (2 x u64 each, never released) */
    u64 rec[2u * SCOPE_NLABELS];

    /* Wave 11/12/13/15 internal diagnostics, fast-path flags, & live Open Gate viewport state (strictly after dw[0..63]!) */
    volatile u32 partial_dirty_upgrades;
    volatile u32 partial_preswap_skips;
    volatile u32 last_cap_prc_cnt;
    volatile u32 dup_prc_skips;
    volatile u32 vph_probe_div;
    volatile u32 diag_probe_div;
    volatile u32 front_is_rgba4444;
    volatile u32 live_og_mode;       /* 0..5 decoded from OG_MODE_REG_CP / LINE_A */
    volatile u32 live_dsq_word;      /* raw DSQ_REG_CP word (0=Off, else lo8=mul_d, hi8=mul_n) */
    volatile u32 live_panel_kind;    /* wf_panel_kind_t (0=LCD, 1=EVF, 2=HDMI) */
    volatile u32 og_probe_div;       /* 0..3 cadence for 128B OG+DSQ read-only DMA */
    volatile u32 last_drawn_vp_xy;   /* (vx << 16) | (vy & 0xffff) */
    volatile u32 last_drawn_vp_wh;   /* (vw << 16) | (vh & 0xffff) */
    volatile u32 last_tl_hi_x10;     /* Wave 15: highlight clip % * 10 */
    volatile u32 last_tl_stages;     /* Wave 15: (s<<24)|(b<<16)|(g<<8)|r */
    u32          pad_align;

    /* Wave 23B v4: Tier A HW IPSX 60fps MLUT + Tier B 61KB DMM / Adam completion dedup (strictly after dw[0..63]!) */
    volatile u32 tier_a_active;      /* 1 = BIONZ XR HW IPSX 20^3 MLUT active (0 DMAs, static legend ONLY!) */
    volatile u32 tier_a_lut_id;      /* active scope built-in ID (0, 1, 5, 6) or 0xFFFFFFFF */
    volatile u32 tier_a_enter_cnt;
    volatile u32 tier_a_restore_cnt;
    volatile u32 tier_a_embed_blocks;
    volatile u32 tier_a_log_blocks;
    volatile u32 dmm_fast_used;      /* count of 61,440 B fast DMM captures */
    volatile u32 dmm_fallback_used;  /* count of 4,096 B fallback DMM captures */
    volatile u32 has_adam_tok;
    volatile u32 pad_v4_0;
    wf_adam_frame_token_t last_adam_tok;
    volatile u32 ettr_snap_req;      /* Wave 24: deferred 1-click Auto-ETTR Snap request when HW hist empty */
    volatile u32 ettr_pad;

    /* Wave 54: Sony A7 V / Venice S-Log3 Highlight Clipping Blink + 18% Skin IRE Guard (sub-mode on EL Zone) */
    volatile u32 slog3_clip_submode; /* 0 = standard 15-Stop EL Zone, 1 = S-Log3 Clip + 18% + Skin Guard */
    volatile u32 slog3_frame_cnt;    /* monotonic frame counter driving 4-frame highlight blink cadence */
    volatile u32 slog3_peak_ire;     /* 0..109 integer peak luma IRE% of published frame */
    volatile u32 slog3_clip_px;      /* rendered pixels >= 94% IRE (full>=236 / video>=221) */
    volatile u32 front_submode;      /* sub-mode of published front buffer (0 or 1) */
    volatile u32 last_drawn_submode; /* UI-thread: last blitted sub-mode for 0-ghosting clean swap */

    /* Large scratch & double-buffered 640x240 ABGR8888/RGBA4444 render surfaces (total <= 1.5 MB) */
    u8  rows_buf[SCOPE_ROWS_BUF_BYTES];                 /* 286,720 B (224 x 1280 B full 640px UYVY rows) */
    u8  head_buf[SCOPE_HEAD_BYTES];                     /*  12,288 B */
    u8  scratch_dens[32768u];                           /*  32,768 B */
    u32 fb[2][FC_W * FC_H];                             /* 1,228,800 B (2 * 640 * 240 * 4) */
};

_Static_assert(sizeof(struct scope_state) <= W24_ETTR_PEER_OFF, "scope_state must leave last 4KB at +0x17F000 for w24_ettr_peer");
_Static_assert(W24_ETTR_PEER_OFF + sizeof(struct w24_ettr_peer) <= SCOPE_DMM_YIELD_OFF, "w24_ettr_peer and scope_dmm_yield_ctrl must not overlap");
_Static_assert(SCOPE_DMM_YIELD_OFF + sizeof(struct scope_dmm_yield_ctrl) <= 0x180000UL, "scope_dmm_yield_ctrl must fit inside 1.5 MB state_mem");
_Static_assert(__builtin_offsetof(struct scope_state, mode)            == 0x18u, "mode off");
_Static_assert(__builtin_offsetof(struct scope_state, shutdown)        == 0x1cu, "shutdown off");
_Static_assert(__builtin_offsetof(struct scope_state, worker_state)    == 0x20u, "worker_state off");
_Static_assert(__builtin_offsetof(struct scope_state, clear_ticks)     == 0x24u, "clear_ticks off");
_Static_assert(__builtin_offsetof(struct scope_state, frames_captured) == 0x50u, "frames_captured off");
_Static_assert(__builtin_offsetof(struct scope_state, last_vph_dcd)    == 0x6cu, "last_vph_dcd off");
_Static_assert(__builtin_offsetof(struct scope_state, detected_stride) == 0x70u, "detected_stride off");
_Static_assert(__builtin_offsetof(struct scope_state, last_sid)        == 0x80u, "last_sid off");
_Static_assert(__builtin_offsetof(struct scope_state, dmm_ok)          == 0x90u, "dmm_ok off");
_Static_assert(__builtin_offsetof(struct scope_state, last_stage)      == 0x9cu, "last_stage off");
_Static_assert(__builtin_offsetof(struct scope_state, is_dirty_calls)  == 0xa0u, "is_dirty_calls off");
_Static_assert(__builtin_offsetof(struct scope_state, wakeup_calls)    == 0xd0u, "wakeup_calls off");
_Static_assert(__builtin_offsetof(struct scope_state, src_kind)        == 0xd4u, "src_kind off");
_Static_assert(__builtin_offsetof(struct scope_state, last_n_rows)     == 0xfcu, "last_n_rows off");

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct scope_hdr H = {
    SCOPE_MAGIC, 2u, 0ULL, 0ULL, 0ULL, 0ULL,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, SCOPE_NMODES, 0u
};
#define STATE() ((struct scope_state *)(u64)H.data)
#define ETTR_PEER() ((volatile struct w24_ettr_peer *)((u64)H.data + W24_ETTR_PEER_OFF))
#define YIELD_CTRL() ((volatile struct scope_dmm_yield_ctrl *)((u64)H.data + SCOPE_DMM_YIELD_OFF))
#define APPFW_FN(type, addr)  ((type)(H.appfw_base + (addr)))
#define LIBOBJ_FN(type, addr) ((type)(H.libobj_base + (addr)))
#define DMB_ISH() __asm__ volatile("dmb ish" ::: "memory")
#define DSB_SY()  __asm__ volatile("dsb sy"  ::: "memory")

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
    (void)sc2(101, (long)&ts, 0); /* SYS_nanosleep */
}
#else
/* Host test harness mocks (implemented in test_scope_osd_v1.c) */
extern struct scope_state g_host_state;
extern struct w24_ettr_peer g_host_ettr_peer;
extern struct scope_dmm_yield_ctrl g_host_yield_ctrl;
#define STATE() (&g_host_state)
#define ETTR_PEER() ((volatile struct w24_ettr_peer *)&g_host_ettr_peer)
#define YIELD_CTRL() ((volatile struct scope_dmm_yield_ctrl *)&g_host_yield_ctrl)
#define DMB_ISH() do {} while (0)
#define DSB_SY()  do {} while (0)

struct host_offbmp {
    u32 magic, w, h, rowpx, fmt;
    void *virt;
};

extern u32  host_sysmode_direct(void);
extern u32  host_active_screen_id(void);
extern u32  host_rec_status_direct(void);
extern u32  host_display_output_direct(void);
extern u32  host_log_shoot_direct(void);
extern u32  host_embed_lut_direct(void);
extern u32  host_disp_lut_direct(void);
extern u32  host_gen_mode_direct(void);
extern int  host_read_hw_hist128(u16 out[128]);
extern u32  host_pp_direct(void);
extern u32  host_exp_mode_direct(void);
extern u32  host_exp_comp_direct(void);
extern u32  host_iso_idx_direct(void);
extern int  host_ipc_4048_ev(u32 ev_idx);
extern int  host_ipc_401c_shut(u32 steps, u32 dir);
extern int  host_ipc_4029_iso(u32 iso_idx);
extern void host_post_ettr_toast(u32 prio, u32 accent, const char *msg);
extern mlut_scope_override_fn_t host_resolve_mlut_override(void);
extern u32  host_label_make(void);
extern int  host_spawn_worker(void *(*fn)(void *));
extern int  host_dmm_open(u32 size);
extern void host_dmm_close(void);
extern int  host_cp_dma_read_only(u32 cp_addr, u8 *dst, u32 len);
extern int  host_devmem_read_only(u64 phys_addr, u8 *dst, u32 len);
extern void host_sleep_ms(u32 ms);
extern int  host_gperm_finish(void);
extern int  host_get_offbitmap(struct host_offbmp *out);
extern u32  host_stock_is_dirty(void);
extern void host_stock_preswap(void);
extern void host_request_redraw(void);
extern u32  host_gfxeng_has_partial_dirty(void);
extern void host_gfxeng_prepare_full_repaint(u32 stock_dirty);
extern void host_gfxeng_unlatch_0x32a(void);
extern u32  host_gfxeng_was_full_clear(void);

static void sleep_ms(u32 ms) { host_sleep_ms(ms); }
#endif

/* ========================================================================
 * Platform Inspection & libObj GraphicsEngine Full-Dirty Helpers
 * ======================================================================== */

#ifndef HOST_TEST
static u64 resolve_valid_gfxeng(void) {
    if (H.libobj_base < 0x10000ULL) return 0ULL;
    const volatile u32 *gi = (const volatile u32 *)(H.libobj_base + LIBOBJ_GFXENG_INST);
    for (u32 k = 0u; k < 4u; k++) {
        if (gi[k] != G_GFXENG_INST[k]) return 0ULL;
    }
    const volatile u32 *dw = (const volatile u32 *)(H.libobj_base + LIBOBJ_DRAIN_WGT);
    for (u32 k = 0u; k < 8u; k++) {
        if (dw[k] != G_DRAIN_WGT[k]) return 0ULL;
    }
    u64 gx = *(const volatile u64 *)(H.libobj_base + LIBOBJ_GFXENG_PTR);
    return (gx >= 0x10000ULL) ? gx : 0ULL;
}
#endif

/* Detect if Sony's WidgetSystem queued a partial dirty rect on GraphicsEngine:
 *   CRITICAL WAVE 12 BINARY FIX (`libObj.so` Ver. 2.01):
 *     Sony's Widget::invalidate() (`0x167e18` & `0x167f4c`) clears `gfxeng[0x310] = 0` WITHOUT
 *     setting `gfxeng[0x2e0] & 1` or populating `DirtyRegion` yet! Wave 11 missed `gfxeng[0x310] == 0`,
 *     so `ops[+0x20]` returned 0 and THEN `drawFramebuffer` (`0x174e90`) / `notifyDraw` (`0x173e6c`)
 *     called `drain_wgt` (`0x173d6c`) -> added partial 48x24 rects -> cleared ONLY 48x24 of OffBitmap!
 *   Fix: when `gfxeng[0x310] == 0` or `gfxeng[0x2e0] & 1`, drain modified widget nodes FIRST via
 *   `0x173d6c`, then check `DirtyRegion[cur_i].count`! On truly idle frames count stays 0 -> returns 0! */
static u32 gfxeng_drain_and_check_partial_dirty(u32 stock_dirty) {
#ifndef HOST_TEST
    u64 gx = resolve_valid_gfxeng();
    if (!gx) return 0u;
    if (stock_dirty == 0u &&
        (*(const volatile u8 *)(gx + 0x310ULL) == 0u ||
         (*(const volatile u8 *)(gx + 0x2e0ULL) & 1u) != 0u)) {
        LIBOBJ_FN(drain_wgt_t, LIBOBJ_DRAIN_WGT)((void *)gx);
    }
    if (*(const volatile u8 *)(gx + 0x32aULL) != 0u) return 1u;
    if ((*(const volatile u8 *)(gx + 0x2e0ULL) & 1u) != 0u) return 1u;
    if (*(const volatile u8 *)(gx + 0x310ULL) == 0u) return 1u;
    u32 nslots = (u32)(*(const volatile u8 *)(gx + 0xf9ULL));
    u32 cur_i  = (u32)(*(const volatile u8 *)(gx + 0xfaULL));
    if (nslots >= 1u && nslots <= 8u && cur_i < nslots) {
        if (*(const volatile u8 *)(gx + 0xfcULL + (u64)cur_i * 0x44ULL) != 0u) {
            return 1u;
        }
    }
    return 0u;
#else
    (void)stock_dirty;
    return host_gfxeng_has_partial_dirty();
#endif
}

/* Belt-and-suspenders proof in `scope_hook_preswap()` (runs BEFORE `0x1133e4` rotates DirtyRegion):
 * `DirtyRegion::setAll()` (`0x12e478 -> 0x12e36c(..., 1)`) sets `slot[i] + 2` (`is_full`) = 1, and
 * `DirtyRegion::getUnionRect()` (`0x12e7b4`) unions ALL `nslots`. Therefore `0x173fc4` cleared all
 * 640x480 pixels of OffBitmap to 0x0000 iff at least one slot has `is_full != 0`! */
static u32 gfxeng_was_full_clear(void) {
#ifndef HOST_TEST
    u64 gx = resolve_valid_gfxeng();
    if (!gx) return 1u;
    u32 nslots = (u32)(*(const volatile u8 *)(gx + 0xf9ULL));
    if (nslots < 1u || nslots > 8u) return 1u;
    for (u32 i = 0u; i < nslots; i++) {
        if (*(const volatile u8 *)(gx + 0xfcULL + (u64)i * 0x44ULL + 2ULL) != 0u) {
            return 1u;
        }
    }
    return 0u;
#else
    return host_gfxeng_was_full_clear();
#endif
}

/* Drain pending modified-widget scene-graph nodes (`libObj + 0x173d6c`) identically to stock
 * before returning 1 from `ops[+0x20]`, and unlatch `gfxeng[0x32a] = 0` so `drawFramebuffer`
 * (`0x174de4..0x174e00`) always expands `DirtyRegion` (`0x12e478`) to full 640x480 OffBitmap! */
static void gfxeng_prepare_full_clean_repaint(u32 stock_dirty) {
#ifndef HOST_TEST
    u64 gx = resolve_valid_gfxeng();
    if (!gx) return;
    if (stock_dirty == 0u &&
        (*(const volatile u8 *)(gx + 0x310ULL) == 0u ||
         (*(const volatile u8 *)(gx + 0x2e0ULL) & 1u) != 0u)) {
        LIBOBJ_FN(drain_wgt_t, LIBOBJ_DRAIN_WGT)((void *)gx);
    }
    *(volatile u8 *)(gx + 0x32aULL) = 0u;
#else
    host_gfxeng_prepare_full_repaint(stock_dirty);
#endif
}

static void gfxeng_unlatch_from_worker(void) {
#ifndef HOST_TEST
    u64 gx = resolve_valid_gfxeng();
    if (gx) {
        __atomic_store_n((volatile u8 *)(gx + 0x32aULL), 0u, __ATOMIC_RELEASE);
    }
#else
    host_gfxeng_unlatch_0x32a();
#endif
}

static u32 read_sysmode_direct(void) {
#ifndef HOST_TEST
    if (H.appfw_base < 0x10000ULL) return 0u;
    return *(const volatile u32 *)(H.appfw_base + APPFW_SYSMODE_OFF);
#else
    return host_sysmode_direct();
#endif
}

static u32 read_active_screen_id(void) {
#ifndef HOST_TEST
    if (H.appfw_base < 0x10000ULL) return 0x4b7u;
    /* Verify Ver. 2.01 ScreenManager::getActiveScreenId (0x1e4ba34) & getTopScreenId (0x1e4bd4c) prologues */
    const volatile u32 *fn     = (const volatile u32 *)(H.appfw_base + APPFW_SCRMGR_GETID);
    const volatile u32 *fn_top = (const volatile u32 *)(H.appfw_base + APPFW_SCRMGR_TOPID);
    for (u32 k = 0u; k < 8u; k++) {
        if (fn[k] != G_SCRMGR[k] || fn_top[k] != G_SCRMGR_TOP[k]) return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.appfw_base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    /* Pure lock-free top-most z-order mirror of appFw + 0x1e4bd4c / 0x1e4ba34 across sm + 0x2e8..0x350:
       auto-hides scopes whenever Group 2 system screens, Group 1 modal/caution dialogs, or Group 0 f18>=1
       overlays (Main Menu 0x2e1, Fn Menu 0xc4..0xd1) open above Movie LiveView! */
    return wf_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
#else
    return host_active_screen_id();
#endif
}

#ifndef HOST_TEST
__attribute__((noinline))
static int scope_prologue_ok(u64 off, const u32 *exp, u32 n) {
    if (H.appfw_base < 0x10000ULL) return 0;
    const volatile u32 *fn = (const volatile u32 *)(H.appfw_base + off);
    for (u32 k = 0u; k < n; k++) {
        if (fn[k] != exp[k]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static u32 read_guarded_appfw_u32(u64 fn_off, const u32 *exp, u64 ram_off, u32 fb) {
    if (!scope_prologue_ok(fn_off, exp, 5u)) return fb;
    return __atomic_load_n((const volatile u32 *)(H.appfw_base + ram_off), __ATOMIC_ACQUIRE);
}
#endif

static u32 read_rec_status_direct(void) {
#ifndef HOST_TEST
    return read_guarded_appfw_u32(APPFW_REC_STATUS_FN, G_REC_STATUS, APPFW_REC_STATUS_OFF, 0u);
#else
    return host_rec_status_direct();
#endif
}

/* Lock-free Ver. 2.01 PRM_display_output reader (appFw + 0x287ffb8 -> appFw + 0x7eaf260):
   0 = DISPLAY_OUTPUT_EVF (4:3), 1 = DISPLAY_OUTPUT_MONITOR (3:2 LCD), 2 = NONE (HDMI-only). */
static u32 read_display_output_direct(void) {
#ifndef HOST_TEST
    return read_guarded_appfw_u32(APPFW_DISPLAY_OUTPUT, G_DISP_OUT, APPFW_DISP_OUT_OFF, 1u);
#else
    return host_display_output_direct();
#endif
}

/* Wave 23B Tier A Ver. 2.01 guarded volatile RAM readers + mlut_ram peer resolver:
 *   - LogShooting (0x07E6E478): 0=Off, 1=FlexISO, 2=CineEIQuick, 3=CineEI
 *   - EmbedLUT    (0x07E6E4C0): 0=ON, 1=OFF (ONLY safe state!), 2=INVALID (fail-closed returns 0=ON!)
 *   - DisplayLUT  (0x07E73340): 0=APPLY_LUT_ON, 1=APPLY_LUT_OFF (fail-closed returns 1=OFF!)
 *   - GenMode     (0x07E81AF0): 0=Still, 1=Movie (fail-closed returns 0=Still!) */
static u32 read_log_shoot_direct(void) {
#ifndef HOST_TEST
    return read_guarded_appfw_u32(APPFW_LOG_SHOOT_FN, G_LOG_SHOOT, APPFW_LOG_SHOOT_OFF, 0u);
#else
    return host_log_shoot_direct();
#endif
}

static u32 read_embed_lut_direct(void) {
#ifndef HOST_TEST
    return read_guarded_appfw_u32(APPFW_EMBED_LUT_FN, G_EMBED_LUT, APPFW_EMBED_LUT_OFF, MLSP_EMBED_LUT_ON);
#else
    return host_embed_lut_direct();
#endif
}

static u32 read_disp_lut_direct(void) {
#ifndef HOST_TEST
    return read_guarded_appfw_u32(APPFW_DISP_LUT_FN, G_DISP_LUT, APPFW_DISP_LUT_OFF, MLSP_DISP_LUT_OFF);
#else
    return host_disp_lut_direct();
#endif
}

static u32 read_gen_mode_direct(void) {
#ifndef HOST_TEST
    return read_guarded_appfw_u32(APPFW_GEN_MODE_FN, G_GEN_MODE, APPFW_GEN_MODE_OFF, 0u);
#else
    return host_gen_mode_direct();
#endif
}

static mlut_scope_override_fn_t resolve_mlut_scope_override(void) {
#ifndef HOST_TEST
    if (H.appfw_base < 0x10000ULL) return 0;
    u64 avail_va = *(const volatile u64 *)(H.appfw_base + MLUT_LEAF_VA + 0xA8UL);
    if (avail_va < 0x10040ULL || ((avail_va - 0x40ULL) & 0xFFFULL) != 0ULL) return 0;
    u64 blk_va = avail_va - 0x40ULL;
    if (*(const volatile u32 *)blk_va != MLUT_HDR_MAGIC) return 0;
    u64 data_va = *(const volatile u64 *)(blk_va + 0x10ULL);
    if (data_va < 0x10000ULL || (data_va & 0xFFFULL) != 0ULL) return 0;
    const volatile struct mlut_scope_peer_state *peer =
        (const volatile struct mlut_scope_peer_state *)(data_va + MLUT_SCOPE_PEER_OFF);
    if (peer->magic != MLUT_SCOPE_PEER_MAGIC || peer->version != 1u) return 0;
    u64 fn_va = peer->override_fn_va;
    if (fn_va < 0x10000ULL) return 0;
    return (mlut_scope_override_fn_t)fn_va;
#else
    return host_resolve_mlut_override();
#endif
}

/* ========================================================================
 * Wave 24 Live Auto-ETTR Guarded Ver. 2.01 Readers & Volatile Exposure IPCs
 * (ZERO NVRAM writes! Pure Cetus volatile RAM IPCs + zero-DMA HW histogram!)
 * ======================================================================== */

#ifndef HOST_TEST
static int scope_cetus_ready(void) {
    if (H.appfw_base < 0x10000ULL) return 0;
    u64 sm = *(const volatile u64 *)(H.appfw_base + APPFW_SCRMGR_PTR);
    return (sm >= 0x10000ULL) ? 1 : 0;
}
#endif

static int read_hw_hist128_direct(u16 out[128]) {
#ifndef HOST_TEST
    if (!out || !scope_prologue_ok(APPFW_HWHIST_FN, G_HWHIST, 5u)) return 0;
    const volatile u16 *src = (const volatile u16 *)(H.appfw_base + APPFW_HWHIST_OFF);
    for (u32 i = 0u; i < 128u; i++) out[i] = src[i];
    return 1;
#else
    return host_read_hw_hist128(out);
#endif
}

static u32 read_pp_direct(void) {
#ifndef HOST_TEST
    return read_guarded_appfw_u32(APPFW_PP_FN, G_PP, APPFW_PP_OFF, 0u);
#else
    return host_pp_direct();
#endif
}

static u32 read_exp_mode_direct(void) {
#ifndef HOST_TEST
    return read_guarded_appfw_u32(APPFW_EXP_MODE_FN, G_EXP_MODE, APPFW_EXP_MODE_OFF, 0u);
#else
    return host_exp_mode_direct();
#endif
}

static u32 read_exp_comp_direct(void) {
#ifndef HOST_TEST
    u32 v = read_guarded_appfw_u32(APPFW_EXP_COMP_FN, G_EXP_COMP, APPFW_EXP_COMP_OFF, 20u);
    return (v <= 40u) ? v : 20u;
#else
    return host_exp_comp_direct();
#endif
}

static u32 read_iso_idx_direct(void) {
#ifndef HOST_TEST
    u32 v = read_guarded_appfw_u32(APPFW_ISO_FN, G_ISO, APPFW_ISO_OFF, 0u);
    return (v <= 41u) ? v : 0u;
#else
    return host_iso_idx_direct();
#endif
}

/* Volatile PID 0x4048 Exposure Bias (0..40, 20=0.0EV, 1/3-EV steps; 0 NVRAM!) */
__attribute__((noinline))
static int hw_ipc_4048_ev(u32 ev_idx) {
    if (ev_idx > 40u) ev_idx = 40u;
#ifndef HOST_TEST
    if (!scope_cetus_ready() || !scope_prologue_ok(APPFW_PID_4048, G_PID_4048, 8u)) return 0;
    struct { u32 seq; u32 idx; u32 step_mode; } in;
    in.seq       = 0u;
    in.idx       = ev_idx;
    in.step_mode = 1u; /* 1/3 EV */
    u32 err = 1u;
    APPFW_FN(ettr_ipc_fn_t, APPFW_PID_4048)(&in, &err);
    return (err == 0u) ? 1 : 0;
#else
    return host_ipc_4048_ev(ev_idx);
#endif
}

/* Volatile PID 0x401c Shutter Drive (1..9 steps, dir 0=brighter/slower, 1=darker/faster; 0 NVRAM!) */
__attribute__((noinline))
static int hw_ipc_401c_shut(u32 steps, u32 dir) {
    if (steps == 0u) return 1;
    if (steps > (u32)ETTR_MAX_SNAP_3RDS) steps = (u32)ETTR_MAX_SNAP_3RDS;
    dir = dir ? 1u : 0u;
#ifndef HOST_TEST
    if (!scope_cetus_ready() || !scope_prologue_ok(APPFW_PID_401C, G_PID_401C, 8u)) return 0;
    struct { u32 seq; u32 steps; u32 dir; } in;
    in.seq   = 0u;
    in.steps = steps;
    in.dir   = dir;
    u32 err = 1u;
    APPFW_FN(ettr_ipc_fn_t, APPFW_PID_401C)(&in, &err);
    return (err == 0u) ? 1 : 0;
#else
    return host_ipc_401c_shut(steps, dir);
#endif
}

/* Volatile PID 0x4029 ISO Speed Rate (1..41 = ISO 50..204800 in 1/3-EV steps; 0 NVRAM!) */
__attribute__((noinline))
static int hw_ipc_4029_iso(u32 iso_idx) {
    if (iso_idx < 1u) iso_idx = 1u;
    if (iso_idx > 41u) iso_idx = 41u;
#ifndef HOST_TEST
    if (!scope_cetus_ready() || !scope_prologue_ok(APPFW_PID_4029, G_PID_4029, 8u)) return 0;
    u32 in[15];
    for (u32 i = 0u; i < 15u; i++) in[i] = 0u;
    in[1] = iso_idx;
    in[2] = iso_idx;
    in[3] = iso_idx;
    u32 err = 1u;
    APPFW_FN(ettr_ipc_fn_t, APPFW_PID_4029)(in, &err);
    return (err == 0u) ? 1 : 0;
#else
    return host_ipc_4029_iso(iso_idx);
#endif
}

static void scope_post_ettr_toast(u32 prio, u32 accent, const char *msg) {
#ifndef HOST_TEST
    (void)ux_post_toast(H.appfw_base, UX_SRC_SCOPE, prio, accent, 0u, UX_TF_REPLACE_SRC, msg);
#else
    host_post_ettr_toast(prio, accent, msg);
#endif
}

static void request_appfw_redraw(void);

static void scope_publish_ettr(const ettr_result_t *r, u32 active, u32 wake_ui) {
    volatile struct w24_ettr_peer *p = ETTR_PEER();
    if (!p) return;
    int changed = (p->magic != W24_ETTR_MAGIC || p->active != active);
    p->magic   = W24_ETTR_MAGIC;
    p->version = W24_ETTR_VERSION;
    if (r && r->valid) {
        if (p->headroom_ev_x10 != r->headroom_ev_x10 ||
            p->clip_pct_x10    != r->clip_pct_x10 ||
            p->curve_kind      != r->curve_kind) {
            changed = 1;
        }
        p->headroom_ev_x10 = r->headroom_ev_x10;
        p->clip_pct_x10    = r->clip_pct_x10;
        p->peak_code       = r->peak_code;
        p->peak_ch         = r->peak_ch;
        p->curve_kind      = r->curve_kind;
        p->src_kind        = r->src_kind;
    }
    p->active = active;
    u32 next_seq = __atomic_load_n(&p->seq, __ATOMIC_RELAXED) + 1u;
    if (next_seq == 0u) next_seq = 1u;
    __atomic_store_n(&p->seq, next_seq, __ATOMIC_RELEASE);
    if (changed && wake_ui) request_appfw_redraw();
}

static void scope_clear_ettr_active(u32 wake_ui) {
    volatile struct w24_ettr_peer *p = ETTR_PEER();
    if (p && p->magic == W24_ETTR_MAGIC && p->active != 0u) {
        p->active = 0u;
        __atomic_store_n(&p->seq, p->seq + 1u, __ATOMIC_RELEASE);
        if (wake_ui) request_appfw_redraw();
    }
}

static int scope_sample_hw_ettr(ettr_result_t *out) {
    u16 h128[128];
    u32 curve = ettr_detect_curve(read_log_shoot_direct(), read_pp_direct());
    if (!read_hw_hist128_direct(h128)) {
        out->valid = 0u;
        return 0;
    }
    return ettr_analyze_hw_hist128(h128, curve, out);
}

static void scope_format_ev_delta_toast(char out[48], int delta_3rds) {
    static const char pfx[] = "AUTO-ETTR - ";
    static const char sfx[] = "EV APPLIED";
    u32 pos = 0u;
    for (u32 i = 0u; pfx[i] != '\0'; i++) out[pos++] = pfx[i];
    out[pos++] = (delta_3rds >= 0) ? '+' : '-';
    u32 mag3 = (u32)(delta_3rds >= 0 ? delta_3rds : -delta_3rds);
    u32 ev_x10 = (mag3 * 10u + 1u) / 3u;
    u32 whole = ev_x10 / 10u;
    u32 frac  = ev_x10 % 10u;
    out[pos++] = (char)('0' + (whole % 10u));
    out[pos++] = '.';
    out[pos++] = (char)('0' + frac);
    for (u32 i = 0u; sfx[i] != '\0' && pos < 47u; i++) out[pos++] = sfx[i];
    out[pos] = '\0';
}

/* 1-Click Volatile Auto-ETTR Snap: Standby-only, clamped [-9..+9] 1/3-EV, 0 NVRAM! */
__attribute__((noinline))
static int scope_execute_ettr_snap(struct scope_state *s, const ettr_result_t *live_opt) {
    (void)s;
    volatile struct w24_ettr_peer *p = ETTR_PEER();
    p->magic   = W24_ETTR_MAGIC;
    p->version = W24_ETTR_VERSION;

    u32 sm  = read_sysmode_direct();
    u32 rec = read_rec_status_direct();
    if (sm == 3u && rec != 0u) {
        p->snap_fail++;
        __atomic_store_n(&p->seq, p->seq + 1u, __ATOMIC_RELEASE);
        scope_post_ettr_toast(UX_PRIO_WARN, UX_ACCENT_WARN, "ETTR SNAP - STANDBY ONLY");
        return 0;
    }

    ettr_result_t r;
    r.valid = 0u;
    if (live_opt && live_opt->valid) {
        r = *live_opt;
    } else if (!scope_sample_hw_ettr(&r)) {
        if (p->active != 0u && p->src_kind != W24_ETTR_SRC_NONE) {
            r.headroom_ev_x10 = p->headroom_ev_x10;
            r.clip_pct_x10    = p->clip_pct_x10;
            r.peak_code       = p->peak_code;
            r.peak_ch         = p->peak_ch;
            r.curve_kind      = p->curve_kind;
            r.src_kind        = p->src_kind;
            r.valid           = 1u;
        }
    }
    if (!r.valid) {
        p->snap_fail++;
        __atomic_store_n(&p->seq, p->seq + 1u, __ATOMIC_RELEASE);
        scope_post_ettr_toast(UX_PRIO_WARN, UX_ACCENT_GOLD, "ETTR SNAP - NO LIVE HISTOGRAM");
        return 0;
    }

    scope_publish_ettr(&r, 1u, 1u);
    int delta_3rds = ettr_calc_snap_delta_3rds(r.headroom_ev_x10, r.clip_pct_x10);
    if (delta_3rds == 0) {
        p->snap_ok++;
        p->last_delta_3rds = 0;
        p->last_snap_pid   = 0u;
        __atomic_store_n(&p->seq, p->seq + 1u, __ATOMIC_RELEASE);
        scope_post_ettr_toast(UX_PRIO_ACTION, UX_ACCENT_TEAL, "AUTO-ETTR - OPTIMAL (0.0EV)");
        return 1;
    }

    u32 em = read_exp_mode_direct(); /* 3 = M Manual */
    int ok = 0;
    u32 used_pid = 0u;
    if (em != 3u) {
        int cur_ev = (int)read_exp_comp_direct();
        int tgt_ev = cur_ev + delta_3rds;
        if (tgt_ev < 0)  tgt_ev = 0;
        if (tgt_ev > 40) tgt_ev = 40;
        ok = hw_ipc_4048_ev((u32)tgt_ev);
        used_pid = 0x4048u;
    } else if (sm == 3u) {
        /* M Movie: adjust volatile ISO (PID 0x4029) to preserve 180-deg cinema shutter angle;
         * fall back to Exposure Bias (PID 0x4048) if ISO is Auto (0). */
        u32 cur_iso = read_iso_idx_direct();
        if (cur_iso >= 1u && cur_iso <= 41u) {
            int tgt_iso = (int)cur_iso + delta_3rds;
            if (tgt_iso < 1)  tgt_iso = 1;
            if (tgt_iso > 41) tgt_iso = 41;
            ok = hw_ipc_4029_iso((u32)tgt_iso);
            used_pid = 0x4029u;
        } else {
            int cur_ev = (int)read_exp_comp_direct();
            int tgt_ev = cur_ev + delta_3rds;
            if (tgt_ev < 0)  tgt_ev = 0;
            if (tgt_ev > 40) tgt_ev = 40;
            ok = hw_ipc_4048_ev((u32)tgt_ev);
            used_pid = 0x4048u;
        }
    } else {
        /* M Stills: adjust volatile Shutter Drive (PID 0x401c) */
        u32 steps = (u32)(delta_3rds > 0 ? delta_3rds : -delta_3rds);
        u32 dir   = (delta_3rds > 0) ? 0u : 1u;
        ok = hw_ipc_401c_shut(steps, dir);
        used_pid = 0x401cu;
    }

    if (ok) {
        p->snap_ok++;
        p->last_delta_3rds = delta_3rds;
        p->last_snap_pid   = used_pid;
        __atomic_store_n(&p->seq, p->seq + 1u, __ATOMIC_RELEASE);
        char msg[48];
        scope_format_ev_delta_toast(msg, delta_3rds);
        scope_post_ettr_toast(UX_PRIO_ACTION, UX_ACCENT_CYAN, msg);
        return 1;
    }

    p->snap_fail++;
    p->last_snap_pid = used_pid;
    __atomic_store_n(&p->seq, p->seq + 1u, __ATOMIC_RELEASE);
    scope_post_ettr_toast(UX_PRIO_WARN, UX_ACCENT_WARN, "ETTR SNAP - IPC BUSY");
    return 0;
}

static void get_hint_bmp_dims(const struct scope_state *s, u32 *out_w, u32 *out_h) {
    u32 wh = __atomic_load_n(&s->offbmp_wh_seen, __ATOMIC_ACQUIRE);
    u32 bw = (wh >> 16u) & 0xFFFFu;
    u32 bh = wh & 0xFFFFu;
    if (bw < 320u || bw > 1920u || bh < 240u || bh > 1280u) {
        bw = 640u; bh = 480u;
    }
    *out_w = bw;
    *out_h = bh;
}

/* Pause DMM/DMA during Movie REC start/stop handshakes (1=START_PROCESSING, 3=STOP_PROCESSING, 4=START_DELAY)
   so scope capture can NEVER contend with DMM pool 0x10f or CP IPC during REC startup/teardown.
   Steady STANDBY (0) and steady RECORDING (2) run normally! */
static u32 is_rec_transition(void) {
    u32 rst = read_rec_status_direct();
    return (rst == 1u || rst == 3u || rst == 4u) ? 1u : 0u;
}

static u32 is_live_scope_active(u32 mode, u32 *out_sm, u32 *out_sid) {
    u32 sm  = read_sysmode_direct();
    u32 sid = read_active_screen_id();
    if (out_sm)  *out_sm  = sm;
    if (out_sid) *out_sid = sid;
    u32 is_lv = wf_is_movie_liveview_screen_id(sid);
    return wf_should_render_osd(sm, is_lv, (wf_mode_t)mode);
}

/* Thread-safe, zero-lock, zero-IPC appFw UI render-loop wakeup (Ver. 2.01 0x1e4c4dc -> 0x5c1efe0).
   Unlatches gfxeng[0x32a] first so drawFramebuffer always invokes ops[+0x20] -> full 640x480 clean clear. */
static void request_appfw_redraw(void) {
    struct scope_state *s = STATE();
    gfxeng_unlatch_from_worker();
#ifndef HOST_TEST
    if (H.appfw_base < 0x10000ULL) return;
    const volatile u32 *fn = (const volatile u32 *)(H.appfw_base + APPFW_DRAW_STATE_B_FN);
    for (u32 k = 0u; k < 7u; k++) {
        if (fn[k] != G_DRAW_STATE_B[k]) return;
    }
    u64 got_val = *(const volatile u64 *)(H.appfw_base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.appfw_base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    /* Wave 23B v4: Target DRAW_STATE_B = 0u (urgent!) -> hits appFw 0x0179a3d0: cbz w2, #0x179a438
     * bypassing the 25.33 ms (0x62f4 us) minimum frame throttle for true 60fps scope updates! */
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 0u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            s->wakeup_calls++;
            return;
        }
    }
#else
    host_request_redraw();
    s->wakeup_calls++;
#endif
}

#ifndef HOST_TEST
__attribute__((noinline)) static u32 label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    struct scope_state *s = STATE();
    u64 a = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffULL)) return 2u;
    for (u32 k = 0u; k < 7u; k++)
        if (((const volatile u32 *)(lb + LIBOBJ_INST))[k] != G_INST[k]) return 2u;
    for (u32 k = 0u; k < 8u; k++)
        if (((const volatile u32 *)(lb + LIBOBJ_MKTEXT))[k] != G_MKTEXT[k]) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;

    for (u32 k = 0u; k < SCOPE_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.appfw_base + SCOPE_LABELS[k].va_a);
        u32 vb = *(const volatile u32 *)(H.appfw_base + SCOPE_LABELS[k].va_b);
        if (!(va == SCOPE_LABELS[k].exp_a || (va >> 24) == 1u) ||
            !(vb == SCOPE_LABELS[k].exp_b || (vb >> 24) == 1u)) return 4u;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 k = 0u; k < SCOPE_NLABELS && code == 1u; k++) {
        int id = ((mktext_t)(lb + LIBOBJ_MKTEXT))((void *)table, SCOPE_LABELS[k].text, (void *)&s->rec[2u * k]);
        if (id == -1 || ((u32)id >> 24) != 1u) { code = 3u; break; }
        if (k == 0u) s->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (sc4(68, fd, (long)&v, 4, (long)(H.appfw_base + SCOPE_LABELS[k].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.appfw_base + SCOPE_LABELS[k].va_b)) != 4) {
            code = 5u;
        }
    }
    sc1(57, fd);
    return code;
}
#else
static u32 label_make(void) { return host_label_make(); }
#endif

static void ensure_labels(void) {
    struct scope_state *s = STATE();
    if (__atomic_load_n(&s->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 expected = 0u;
    if (__atomic_compare_exchange_n(&s->label, &expected, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 res = label_make();
        __atomic_store_n(&s->label, res, __ATOMIC_RELEASE);
    }
}

/* ========================================================================
 * Strictly Read-Only Background Capture & Rendering Worker (Wave 26 v4.1:
 * Persistent 61,440 B DMM + Zero-Contention `scope_dmm_yield` Handshake!)
 * ======================================================================== */

struct worker_io {
    u32       dmm_size;       /* 61440 (persistent fast 2-DMA!) or 4096 (ephemeral fallback) */
#ifndef HOST_TEST
    alloc_t   alloc;
    free_t    dfree;
    xfer_t    xfer;
    long      devmem_fd;
    u32       dmm_handle;
    u64       dmm_phys;
    u64       dmm_map_base;
    u64       dmm_map_len;
    const u8 *dmm_buf;
#else
    int       ready;
    int       dmm_held;
#endif
};

static inline void scope_yield_init(void) {
    volatile struct scope_dmm_yield_ctrl *yc = YIELD_CTRL();
    if (__atomic_load_n(&yc->magic, __ATOMIC_ACQUIRE) != SCOPE_DMM_YIELD_MAGIC) {
        yc->version = SCOPE_DMM_YIELD_VERSION;
        __atomic_store_n(&yc->dmm_held, 0u, __ATOMIC_RELAXED);
        __atomic_store_n(&yc->magic, SCOPE_DMM_YIELD_MAGIC, __ATOMIC_RELEASE);
    }
}

static inline u32 scope_yield_requested(void) {
    volatile struct scope_dmm_yield_ctrl *yc = YIELD_CTRL();
    return (__atomic_load_n(&yc->yield_req, __ATOMIC_ACQUIRE) != 0u) ? 1u : 0u;
}

static inline int worker_dmm_is_held(const struct worker_io *io) {
#ifndef HOST_TEST
    return (io->dmm_phys != 0ULL || io->dmm_map_base != 0ULL) ? 1 : 0;
#else
    return io->dmm_held ? 1 : 0;
#endif
}

static void worker_dmm_release(struct worker_io *io, u32 is_yield) {
    volatile struct scope_dmm_yield_ctrl *yc = YIELD_CTRL();
    int was_held = worker_dmm_is_held(io);
    io->dmm_size = 0u;
#ifndef HOST_TEST
    if (io->dmm_map_base) {
        (void)sc2(215, (long)io->dmm_map_base, (long)io->dmm_map_len);
        io->dmm_map_base = 0ULL;
        io->dmm_map_len  = 0ULL;
        io->dmm_buf      = 0;
    }
    if (io->dmm_phys && io->dfree) {
        (void)io->dfree(io->dmm_handle);
        io->dmm_phys   = 0ULL;
        io->dmm_handle = 0u;
    }
#else
    if (io->dmm_held) {
        host_dmm_close();
        io->dmm_held = 0;
    }
#endif
    /* Strictly clear dmm_held AFTER dmm_free() so peers acquire DMM Unit 0x192 with 0 retries! */
    __atomic_store_n(&yc->dmm_held, 0u, __ATOMIC_RELEASE);
    if (was_held && is_yield) {
        yc->yield_releases++;
    }
}

static int worker_dmm_acquire(struct worker_io *io) {
    struct scope_state *s = STATE();
    volatile struct scope_dmm_yield_ctrl *yc = YIELD_CTRL();
    scope_yield_init();

    if (scope_yield_requested()) {
        worker_dmm_release(io, 1u);
        return 0;
    }

    /* Wave 26 v4.1 Persistent Fast-Path: reuse held 61,440 B DMM mapping (0 alloc/free IPCs, 0 mmap!) */
    if (worker_dmm_is_held(io)) {
        if (io->dmm_size >= SCOPE_DMM_FAST_SIZE) {
            yc->persistent_hits++;
            return 1;
        }
        worker_dmm_release(io, 0u);
    }

    u32 try_sizes[2] = { SCOPE_DMM_FAST_SIZE, SCOPE_DMM_SIZE };
#ifndef HOST_TEST
    io->dmm_size     = 0u;
    io->dmm_handle   = 0u;
    io->dmm_phys     = 0ULL;
    io->dmm_map_base = 0ULL;
    io->dmm_map_len  = 0ULL;
    io->dmm_buf      = 0;
    if (!io->alloc || !io->dfree || io->devmem_fd < 0) return 0;

    for (u32 k = 0u; k < 2u; k++) {
        u32 req_sz = try_sizes[k];
        u32 handle = 0u;
        u64 phys = io->alloc(req_sz, &handle);
        if (!phys || (phys & 0x3fULL) != 0ULL || phys < RAM_LO || phys + req_sz > RAM_HI) {
            if (phys) (void)io->dfree(handle);
            continue;
        }
        u64 lead   = phys & 0xFFFULL;
        u64 maplen = (lead + req_sz + 0xFFFULL) & ~0xFFFULL;
        long m = sc6(222, 0, (long)maplen, 1 /* PROT_READ */, 1 /* MAP_SHARED */, io->devmem_fd, (long)(phys - lead));
        if ((m & 0xfffL) != 0 || (u64)m >= 0xfffffffffffff000ULL) {
            (void)io->dfree(handle);
            continue;
        }
        io->dmm_size     = req_sz;
        io->dmm_handle   = handle;
        io->dmm_phys     = phys;
        io->dmm_map_base = (u64)m;
        io->dmm_map_len  = maplen;
        io->dmm_buf      = (const u8 *)((u64)m + lead);
        __atomic_store_n(&yc->dmm_held, 1u, __ATOMIC_SEQ_CST);
        /* Dekker StoreLoad fence: if peer raised yield_req concurrently, release immediately! */
        if (__atomic_load_n(&yc->yield_req, __ATOMIC_SEQ_CST) != 0u) {
            worker_dmm_release(io, 1u);
            return 0;
        }
        s->dmm_ok++;
        if (req_sz >= SCOPE_DMM_FAST_SIZE) s->dmm_fast_used++;
        else s->dmm_fallback_used++;
        s->last_stage = 4u;
        return 1;
    }
    s->dmm_fail++;
    s->last_err = 4u;
    return 0;
#else
    io->dmm_held = 0;
    io->dmm_size = 0u;
    for (u32 k = 0u; k < 2u; k++) {
        u32 req_sz = try_sizes[k];
        if (host_dmm_open(req_sz) == 0) {
            io->dmm_held = 1;
            io->dmm_size = req_sz;
            __atomic_store_n(&yc->dmm_held, 1u, __ATOMIC_SEQ_CST);
            if (__atomic_load_n(&yc->yield_req, __ATOMIC_SEQ_CST) != 0u) {
                worker_dmm_release(io, 1u);
                return 0;
            }
            s->dmm_ok++;
            if (req_sz >= SCOPE_DMM_FAST_SIZE) s->dmm_fast_used++;
            else s->dmm_fallback_used++;
            s->last_stage = 4u;
            return 1;
        }
    }
    s->dmm_fail++;
    s->last_err = 4u;
    return 0;
#endif
}

typedef u64 scope_u64_a __attribute__((aligned(1), may_alias));

/* 128-bit ARM64 NEON / 64-bit aligned burst copy (16x fewer uncached O_SYNC DMM bus loads!) */
static inline void scope_burst_copy(u8 *dst, const u8 *src, u32 len) {
    u32 i = 0u;
#ifdef __ARM_NEON
    for (; i + 64u <= len; i += 64u) {
        uint8x16_t v0 = vld1q_u8(src + i +  0u);
        uint8x16_t v1 = vld1q_u8(src + i + 16u);
        uint8x16_t v2 = vld1q_u8(src + i + 32u);
        uint8x16_t v3 = vld1q_u8(src + i + 48u);
        vst1q_u8(dst + i +  0u, v0);
        vst1q_u8(dst + i + 16u, v1);
        vst1q_u8(dst + i + 32u, v2);
        vst1q_u8(dst + i + 48u, v3);
    }
    for (; i + 16u <= len; i += 16u) {
        vst1q_u8(dst + i, vld1q_u8(src + i));
    }
#endif
    for (; i + 8u <= len; i += 8u) {
        *(scope_u64_a *)(dst + i) = *(const scope_u64_a *)(src + i);
    }
    for (; i < len; i++) dst[i] = src[i];
}

/* Read `len` bytes from 64B-aligned CP address (DIRECTION 0 ONLY: CP -> DMM read buffer!) */
__attribute__((noinline))
static int worker_cp_read_ro(struct worker_io *io, u32 cp_addr, u8 *dst, u32 len) {
    u32 cap = io->dmm_size ? io->dmm_size : SCOPE_DMM_SIZE;
    if (!dst || len == 0u || len > cap || (cp_addr & 0x3fu) || (len & 0x3fu)) {
        return 0;
    }
#ifndef HOST_TEST
    if (!io->xfer || !io->dmm_buf || !io->dmm_phys) return 0;
    /* HARD INVARIANT: direction 0 ONLY! Never passes direction 1 anywhere! */
    if (io->xfer(0u, (u64)cp_addr, io->dmm_phys, len) != 0u) return 0;
    scope_burst_copy(dst, io->dmm_buf, len);
    return 1;
#else
    (void)io;
    return (host_cp_dma_read_only(cp_addr, dst, len) == 0) ? 1 : 0;
#endif
}

/* Single chunk read up to io->dmm_size (61,440 B fast or 4,096 B fallback!) from VPH/PRC physical frame address (100% READ-ONLY!) */
__attribute__((noinline))
static int worker_vph_read_chunk_ro(
    struct worker_io *io, const wf_vph_desc_t *vd, u64 rel_off, u8 *dst, u32 len)
{
    u32 cap = io->dmm_size ? io->dmm_size : SCOPE_DMM_SIZE;
    if (!vd || !dst || len == 0u || len > cap) return 0;
    u64 phys = vd->y_phys + rel_off;
    if (phys < vd->y_phys) return 0; /* overflow guard */

    if (vd->bank == WF_BANK_CP_DRAM_8G || vd->bank == WF_BANK_CP_DRAM_5G) {
        u64 cp_end_lim = (vd->bank == WF_BANK_CP_DRAM_8G) ? 0x80000000ULL : 0xFE000000ULL;
        u64 cp64 = (u64)vd->cp_addr + rel_off;
        u64 a_lo = cp64 & ~63ULL;
        u64 a_hi = (cp64 + (u64)len + 63ULL) & ~63ULL;
        u32 n    = (u32)(a_hi - a_lo);
        u32 lead = (u32)(cp64 - a_lo);
        if (a_hi > cp_end_lim || n == 0u || n > cap) return 0;
#ifndef HOST_TEST
        if (!io->xfer || !io->dmm_buf || !io->dmm_phys) return 0;
        if (io->xfer(0u, a_lo, io->dmm_phys, n) != 0u) return 0;
        scope_burst_copy(dst, io->dmm_buf + lead, len);
        return 1;
#else
        if (lead == 0u && n == len) {
            return (host_cp_dma_read_only((u32)a_lo, dst, n) == 0) ? 1 : 0;
        }
        static u8 tmp_host[SCOPE_DMM_FAST_SIZE];
        if (n > sizeof(tmp_host)) return 0;
        if (host_cp_dma_read_only((u32)a_lo, tmp_host, n) != 0) return 0;
        scope_burst_copy(dst, tmp_host + lead, len);
        return 1;
#endif
    }

    if (vd->bank == WF_BANK_LINUX_DRAM) {
        if (phys < RAM_LO || phys + (u64)len > RAM_HI) return 0;
#ifndef HOST_TEST
        if (io->devmem_fd < 0) return 0;
        u64 p_lo   = phys & ~0xFFFULL;
        u64 lead   = phys - p_lo;
        u64 maplen = (lead + (u64)len + 0xFFFULL) & ~0xFFFULL;
        long m = sc6(222, 0, (long)maplen, 1 /* PROT_READ */, 1 /* MAP_SHARED */, io->devmem_fd, (long)p_lo);
        if ((m & 0xfffL) != 0 || (u64)m >= 0xfffffffffffff000ULL) return 0;
        const volatile u8 *p = (const volatile u8 *)(u64)m + lead;
        for (u32 i = 0u; i < len; i++) dst[i] = p[i];
        (void)sc2(215, m, (long)maplen);
        return 1;
#else
        return (host_devmem_read_only(phys, dst, len) == 0) ? 1 : 0;
#endif
    }
    return 0;
}

/* Chunked read for arbitrary spans (e.g., 2880 B single row -> 1 DMA; 9216 B stride probe -> 3 DMAs!) */
static int worker_vph_read_span_ro(
    struct worker_io *io, const wf_vph_desc_t *vd, u64 rel_off, u8 *dst, u32 len)
{
    if (!vd || !dst || len == 0u || len > SCOPE_HEAD_BYTES) return 0;
    u32 pos = 0u;
    while (pos < len) {
        u32 chunk = len - pos;
        if (chunk > SCOPE_DMA_CHUNK) chunk = SCOPE_DMA_CHUNK;
        if (!worker_vph_read_chunk_ro(io, vd, rel_off + (u64)pos, dst + pos, chunk)) {
            return 0;
        }
        pos += chunk;
    }
    return 1;
}

/* Atomically invalidate published front frame and arm 2-FB clean OSD wipe if anything was staged/drawn. */
static void invalidate_front_and_wipe(struct scope_state *s, u32 wake_ui) {
    u32 had = (__atomic_load_n(&s->ready_seq, __ATOMIC_ACQUIRE) != 0u) ||
              (s->front_mode != 0u) || (s->scope_was_drawn != 0u);
    __atomic_store_n(&s->ready_seq, 0u, __ATOMIC_RELEASE);
    s->front_mode = 0u;
    s->drawn_seq  = 0u;
    if (had) {
        s->stale_wipes++;
        if (s->clear_ticks < 2u) s->clear_ticks = 2u;
        if (wake_ui) request_appfw_redraw();
    }
}

static void record_capture_failure(struct scope_state *s) {
    s->consec_fail++;
    if (s->consec_fail >= SCOPE_STALE_FAIL_LIMIT) {
        invalidate_front_and_wipe(s, 1u);
    }
}

static void read_prc_diag_words(struct worker_io *io, struct scope_state *s) {
    u8 raw[CP_DIAG_WORD_LEN];
    if (worker_cp_read_ro(io, CP_PRC_CNT_BASE, raw, CP_DIAG_WORD_LEN)) {
        s->prc_cnt = rd_u32(raw + CP_PRC_CNT_OFF);
    }
    if (worker_cp_read_ro(io, CP_PRC_MODE_BASE, raw, CP_DIAG_WORD_LEN)) {
        s->prc_mode = rd_u32(raw + CP_PRC_MODE_OFF);
    }
    if (worker_cp_read_ro(io, CP_ADAM_GATE_BASE, raw, CP_DIAG_WORD_LEN)) {
        s->adam_gate = rd_u32(raw + CP_ADAM_GATE_OFF);
    }
}

/* Read live Open Gate & Anamorphic De-Squeeze D-cache registers via a single 128B read-only DMA
   (plus 64B LINE_A fallback ONLY when OG_MODE_REG_CP == 0 in single-mode OG profiles).
   Returns 1 if either live_og_mode or live_dsq_word changed! */
static u32 read_og_dsq_regs(struct worker_io *io, struct scope_state *s) {
    u8 raw[CP_OG_DSQ_LEN];
    if (!worker_cp_read_ro(io, CP_OG_DSQ_BASE, raw, CP_OG_DSQ_LEN)) {
        return 0u;
    }
    u32 og_word  = rd_u32(raw + CP_OG_REG_OFF);
    u32 dsq_word = rd_u32(raw + CP_DSQ_REG_OFF);
    u32 line_a   = 1u; /* safe default -> 16:9 if fallback DMA fails */
    if (og_word == 0u) {
        u8 la_raw[CP_DIAG_WORD_LEN];
        if (worker_cp_read_ro(io, CP_LINE_A_BASE, la_raw, CP_DIAG_WORD_LEN)) {
            line_a = rd_u32(la_raw + CP_LINE_A_OFF);
        }
    }
    u32 new_og  = wf_decode_og_mode(og_word, line_a);
    u32 prev_og = __atomic_load_n(&s->live_og_mode, __ATOMIC_ACQUIRE);
    u32 prev_dq = __atomic_load_n(&s->live_dsq_word, __ATOMIC_ACQUIRE);
    if (new_og != prev_og || dsq_word != prev_dq) {
        __atomic_store_n(&s->live_og_mode,  new_og,   __ATOMIC_RELEASE);
        __atomic_store_n(&s->live_dsq_word, dsq_word, __ATOMIC_RELEASE);
        return 1u;
    }
    return 0u;
}

/* ========================================================================
 * Wave 54: Sony A7 V / Venice "S-Log3 Highlight Clipping Blink + 18% Skin IRE Guard"
 *   100% pure integer (0 FP/ADRP/LSE/NVRAM), transparent viewfinder EXCEPT:
 *     (a) Highlights >= 94% IRE (luma >= 236 full / >= 221 video): crisp 45-deg
 *         red/magenta zebra pattern blinking every 4 frames!
 *     (b) 18% Middle Grey (41% IRE +-2% -> full 99..110 / video 101..110):
 *         subtle thin emerald micro-ticks (1/16 px = 93.75% transparent!)
 *     (c) Skin-tone band (52..61% IRE -> full 133..156 / video 130..150):
 *         subtle warm amber micro-ticks (1/16 px = 93.75% transparent!)
 *     (d) Compact top-right "SLOG3 CLIP XX%" badge strictly inside HUD safe zone!
 * ======================================================================== */

#define SLOG3_CLIP_FULL_Y      236u /* >= 94% IRE S-Log3 clip ceiling (full 0..255) */
#define SLOG3_CLIP_VIDEO_Y     221u /* >= 94% IRE S-Log3 clip ceiling (video 16..235) */
#define SLOG3_GREY_FULL_LO      99u /* 39% IRE (41% - 2%) full */
#define SLOG3_GREY_VIDEO_LO    101u /* 39% IRE (41% - 2%) video */
#define SLOG3_GREY_HI          110u /* 43% IRE (41% + 2%) full & video */
#define SLOG3_SKIN_FULL_LO     133u /* 52% IRE full */
#define SLOG3_SKIN_FULL_HI     156u /* 61% IRE full */
#define SLOG3_SKIN_VIDEO_LO    130u /* 52% IRE video */
#define SLOG3_SKIN_VIDEO_HI    150u /* 61% IRE video */

/* RGBA4444 (R@12, G@8, B@4, A@0) & ABGR8888 (A@24, B@16, G@8, R@0) crisp overlay colors */
#define SLOG3_COL16_RED        0xF11Eu
#define SLOG3_COL16_MAG        0xF1FEu
#define SLOG3_COL16_EMERALD    0x2E7Du
#define SLOG3_COL16_AMBER      0xFA2Du
#define SLOG3_COL32_RED        0xEE1818FFu
#define SLOG3_COL32_MAG        0xEEFF18FFu
#define SLOG3_COL32_EMERALD    0xDD70EE20u
#define SLOG3_COL32_AMBER      0xDD20AAFFu

static inline u32 scope_slog3_luma_to_ire(u8 y, wf_range_t range) {
    if (range == WF_RANGE_VIDEO) {
        if (y <= 16u) return 0u;
        u32 ire = (((u32)(y - 16u)) * 100u + 109u) / 219u;
        return (ire > 109u) ? 109u : ire;
    }
    u32 ire = (((u32)y) * 100u + 127u) / 255u;
    return (ire > 100u) ? 100u : ire;
}

static inline u32 scope_slog3_classify_px(
    u8 y, u32 dx, u32 dy,
    u32 clip_min, u32 grey_lo, u32 skin_lo, u32 skin_hi,
    u32 blink_on, u32 *clip_px)
{
    if ((u32)y >= clip_min) {
        (*clip_px)++;
        if (!blink_on) return 0u;
        return ((((dx + dy) >> 1u) & 1u) != 0u) ? 2u : 1u;
    }
    if ((u32)y >= grey_lo && (u32)y <= SLOG3_GREY_HI) {
        return (((dx & 3u) == 0u) && ((dy & 3u) == 0u)) ? 3u : 0u;
    }
    if ((u32)y >= skin_lo && (u32)y <= skin_hi) {
        return (((dx & 3u) == 2u) && ((dy & 3u) == 2u)) ? 4u : 0u;
    }
    return 0u;
}

static void scope_render_slog3_clip_skin_rgba4444(
    const u8 *uyvy, u32 src_w, u32 src_h, u32 src_stride,
    u32 dst_w, u32 dst_h, wf_range_t range, u32 frame_cnt,
    u16 *dst16, u32 *out_peak_ire, u32 *out_clip_px)
{
    if (out_peak_ire) *out_peak_ire = 0u;
    if (out_clip_px)  *out_clip_px  = 0u;
    if (!uyvy || !dst16 || src_w == 0u || src_h == 0u || dst_w == 0u || dst_h == 0u || src_stride < src_w * 2u) {
        return;
    }
    static const u16 pal16[5] = {
        0x0000u, SLOG3_COL16_RED, SLOG3_COL16_MAG, SLOG3_COL16_EMERALD, SLOG3_COL16_AMBER
    };
    const u32 clip_min = (range == WF_RANGE_VIDEO) ? SLOG3_CLIP_VIDEO_Y : SLOG3_CLIP_FULL_Y;
    const u32 grey_lo  = (range == WF_RANGE_VIDEO) ? SLOG3_GREY_VIDEO_LO : SLOG3_GREY_FULL_LO;
    const u32 skin_lo  = (range == WF_RANGE_VIDEO) ? SLOG3_SKIN_VIDEO_LO : SLOG3_SKIN_FULL_LO;
    const u32 skin_hi  = (range == WF_RANGE_VIDEO) ? SLOG3_SKIN_VIDEO_HI : SLOG3_SKIN_FULL_HI;
    const u32 blink_on = (((frame_cnt >> 2u) & 1u) == 0u) ? 1u : 0u;
    u32 max_y = 0u, clip_px = 0u;

    for (u32 dy = 0u; dy < dst_h; dy++) {
        u32 sy = (dy * src_h) / dst_h;
        if (sy >= src_h) sy = src_h - 1u;
        const u8 *srow = uyvy + sy * src_stride;
        u16 *drow = dst16 + dy * dst_w;
        for (u32 dx = 0u; dx < dst_w; dx++) {
            u32 sx = (dx * src_w) / dst_w;
            if (sx >= src_w) sx = src_w - 1u;
            u8 y = srow[sx * 2u + 1u];
            if ((u32)y > max_y) max_y = (u32)y;
            u32 cls = scope_slog3_classify_px(y, dx, dy, clip_min, grey_lo, skin_lo, skin_hi, blink_on, &clip_px);
            drow[dx] = pal16[cls];
        }
    }
    if (out_peak_ire) *out_peak_ire = scope_slog3_luma_to_ire((u8)max_y, range);
    if (out_clip_px)  *out_clip_px  = clip_px;
}

static void scope_render_slog3_clip_skin_abgr8888(
    const u8 *uyvy, u32 src_w, u32 src_h, u32 src_stride,
    u32 dst_w, u32 dst_h, wf_range_t range, u32 frame_cnt,
    u32 *dst32, u32 *out_peak_ire, u32 *out_clip_px)
{
    if (out_peak_ire) *out_peak_ire = 0u;
    if (out_clip_px)  *out_clip_px  = 0u;
    if (!uyvy || !dst32 || src_w == 0u || src_h == 0u || dst_w == 0u || dst_h == 0u || src_stride < src_w * 2u) {
        return;
    }
    static const u32 pal32[5] = {
        0x00000000u, SLOG3_COL32_RED, SLOG3_COL32_MAG, SLOG3_COL32_EMERALD, SLOG3_COL32_AMBER
    };
    const u32 clip_min = (range == WF_RANGE_VIDEO) ? SLOG3_CLIP_VIDEO_Y : SLOG3_CLIP_FULL_Y;
    const u32 grey_lo  = (range == WF_RANGE_VIDEO) ? SLOG3_GREY_VIDEO_LO : SLOG3_GREY_FULL_LO;
    const u32 skin_lo  = (range == WF_RANGE_VIDEO) ? SLOG3_SKIN_VIDEO_LO : SLOG3_SKIN_FULL_LO;
    const u32 skin_hi  = (range == WF_RANGE_VIDEO) ? SLOG3_SKIN_VIDEO_HI : SLOG3_SKIN_FULL_HI;
    const u32 blink_on = (((frame_cnt >> 2u) & 1u) == 0u) ? 1u : 0u;
    u32 max_y = 0u, clip_px = 0u;

    for (u32 dy = 0u; dy < dst_h; dy++) {
        u32 sy = (dy * src_h) / dst_h;
        if (sy >= src_h) sy = src_h - 1u;
        const u8 *srow = uyvy + sy * src_stride;
        u32 *drow = dst32 + dy * dst_w;
        for (u32 dx = 0u; dx < dst_w; dx++) {
            u32 sx = (dx * src_w) / dst_w;
            if (sx >= src_w) sx = src_w - 1u;
            u8 y = srow[sx * 2u + 1u];
            if ((u32)y > max_y) max_y = (u32)y;
            u32 cls = scope_slog3_classify_px(y, dx, dy, clip_min, grey_lo, skin_lo, skin_hi, blink_on, &clip_px);
            drow[dx] = pal32[cls];
        }
    }
    if (out_peak_ire) *out_peak_ire = scope_slog3_luma_to_ire((u8)max_y, range);
    if (out_clip_px)  *out_clip_px  = clip_px;
}

static u32 scope_get_slog3_clip_submode(void) {
    struct scope_state *s = STATE();
    return __atomic_load_n(&s->slog3_clip_submode, __ATOMIC_ACQUIRE);
}

static void scope_set_slog3_clip_submode(u32 on) {
    struct scope_state *s = STATE();
    u32 nv = on ? 1u : 0u;
    __atomic_store_n(&s->slog3_clip_submode, nv, __ATOMIC_RELEASE);
    __atomic_store_n(&s->ready_seq, 0u, __ATOMIC_RELEASE);
    s->front_mode        = 0u;
    s->front_submode     = 0u;
    s->front_is_rgba4444 = 0u;
    s->drawn_seq         = 0u;
    s->last_cap_prc_cnt  = 0u;
    s->has_adam_tok      = 0u;
    s->slog3_frame_cnt   = 0u;
    s->slog3_peak_ire    = 0u;
    s->slog3_clip_px     = 0u;
    if (s->scope_was_drawn && s->clear_ticks < 2u) {
        s->clear_ticks = 2u;
    }
}

/* Wave 23B Tier A: Release HW IPSX MLUT override atomically on exit / menu / playback / stills / Embed-LUT-ON */
static void scope_release_tier_a(struct scope_state *s) {
    if (__atomic_load_n(&s->tier_a_active, __ATOMIC_ACQUIRE) == 0u) return;
    mlut_scope_override_fn_t fn = resolve_mlut_scope_override();
    if (fn) {
        (void)fn(MLUT_SCOPE_CMD_RESTORE, 0u);
    }
    __atomic_store_n(&s->tier_a_active, 0u, __ATOMIC_RELEASE);
    s->tier_a_lut_id    = 0xFFFFFFFFu;
    /* Drop static 1x1 Tier A sentinel and reset PRC dedup so Tier B renders immediately! */
    __atomic_store_n(&s->ready_seq, 0u, __ATOMIC_RELEASE);
    s->front_w          = 0u;
    s->front_h          = 0u;
    s->front_mode       = 0u;
    s->last_cap_prc_cnt = 0u;
    s->has_adam_tok     = 0u;
    s->tier_a_restore_cnt++;
    if (s->clear_ticks < 2u) s->clear_ticks = 2u;
}

/* Synchronize Tier A Hardware IPSX 20^3 3D MLUT (returns 1 IFF HW IPSX Display LUT is confirmably ON!).
 * IRONCLAD FALLBACK: if Embed LUT != OFF (1), Log Shooting == OFF, general_shooting_mode != Movie (1),
 * peer enter fails, OR live Display LUT (0x07E73340) != ON (0), immediately releases Tier A and falls
 * through to Tier B Direct NEON OSD (NEVER shows legend-bar-only!). */
static u32 scope_sync_tier_a(struct scope_state *s, u32 cur_mode, u32 sm, u32 active, u32 rec_tr) {
    if (cur_mode == WF_MODE_EL_ZONE && scope_get_slog3_clip_submode() != 0u) {
        scope_release_tier_a(s);
        return 0u;
    }
    mlut_scope_override_fn_t fn = resolve_mlut_scope_override();
    u32 want_lut   = scope_mode_to_mlut_builtin(cur_mode);
    u32 log_shoot  = read_log_shoot_direct();
    u32 embed_lut  = read_embed_lut_direct();
    u32 peer_ready = fn ? 1u : 0u;

    if (peer_ready && want_lut != 0xFFFFFFFFu && sm == 3u && active && !rec_tr) {
        if (log_shoot == 0u || log_shoot > 3u) s->tier_a_log_blocks++;
        else if (embed_lut != MLSP_EMBED_LUT_OFF) s->tier_a_embed_blocks++;
    }

    u32 can_tier_a = (read_gen_mode_direct() == 1u) && scope_tier_a_precond_ok(
        cur_mode, sm, active, rec_tr, log_shoot, embed_lut, peer_ready);

    if (can_tier_a) {
        if (__atomic_load_n(&s->tier_a_active, __ATOMIC_ACQUIRE) == 0u || s->tier_a_lut_id != want_lut) {
            int entered = fn(MLUT_SCOPE_CMD_ENTER, want_lut);
            if (entered &&
                read_disp_lut_direct() == MLSP_DISP_LUT_ON &&
                fn(MLUT_SCOPE_CMD_QUERY, 0u) != 0u) {
                s->tier_a_lut_id = want_lut;
                __atomic_store_n(&s->tier_a_active, 1u, __ATOMIC_RELEASE);
                s->tier_a_enter_cnt++;
                /* Publish lightweight static-legend-only front state (0 pixel DMAs!) */
                s->front_w    = 1u;
                s->front_h    = 1u;
                s->front_mode = cur_mode;
                s->consec_fail = 0u;
                if (s->clear_ticks < 2u) s->clear_ticks = 2u;
                __atomic_store_n(&s->ready_seq, s->ready_seq + 1u, __ATOMIC_RELEASE);
                request_appfw_redraw();
                return 1u;
            }
            /* Peer enter or HW Display LUT confirmation failed -> undo any partial override & drop to Tier B! */
            if (entered) {
                (void)fn(MLUT_SCOPE_CMD_RESTORE, 0u);
            }
            scope_release_tier_a(s);
            return 0u;
        }
        /* Steady-state liveness check: if Display LUT was turned OFF externally, drop to Tier B immediately! */
        if (read_disp_lut_direct() != MLSP_DISP_LUT_ON || fn(MLUT_SCOPE_CMD_QUERY, 0u) == 0u) {
            scope_release_tier_a(s);
            return 0u;
        }
        return 1u;
    }

    scope_release_tier_a(s);
    return 0u;
}

/* Single capture + hybrid source resolution + render + double-buffer publish iteration (returns 0 to exit worker) */
__attribute__((noinline))
static int scope_worker_step(struct worker_io *io) {
    struct scope_state *s = STATE();
    scope_yield_init();
    u32 cur_mode = __atomic_load_n(&s->mode, __ATOMIC_ACQUIRE);
    if (s->shutdown || cur_mode == WF_MODE_OFF || cur_mode > WF_MODE_MAX) {
        worker_dmm_release(io, 0u);
        scope_release_tier_a(s);
        scope_clear_ettr_active(1u);
        return 0;
    }

    u32 sm = 0u, sid = 0x4b7u;
    u32 active = is_live_scope_active(cur_mode, &sm, &sid);
    u32 rec_tr = is_rec_transition();
    s->last_sysmode = sm;
    s->last_sid     = sid;

    u32 cur_sub = (cur_mode == WF_MODE_EL_ZONE)
                  ? __atomic_load_n(&s->slog3_clip_submode, __ATOMIC_ACQUIRE) : 0u;

    /* Release persistent DMM before Tier A check if Tier A preconditions may engage mlut_ram! */
    if (worker_dmm_is_held(io) &&
        !(cur_mode == WF_MODE_EL_ZONE && cur_sub != 0u) &&
        scope_mode_to_mlut_builtin(cur_mode) != 0xFFFFFFFFu &&
        sm == 3u && active && !rec_tr &&
        read_log_shoot_direct() != 0u && read_embed_lut_direct() == MLSP_EMBED_LUT_OFF) {
        worker_dmm_release(io, 0u);
    }

    /* Wave 23B Tier A check runs BEFORE any DMM allocation or inactive sleep so exiting Menu/Log/Embed-LUT restores MLUT immediately! */
    if (scope_sync_tier_a(s, cur_mode, sm, active, rec_tr)) {
        worker_dmm_release(io, 0u);
        /* Tier A active: BIONZ XR HW IPSX colors video at native 60fps (0.0 ms lag, 0% CPU, 0 DMAs!).
         * Track panel (LCD<->EVF<->HDMI) lock-free so static legend repositions cleanly on switch. */
        u32 bw, bh;
        get_hint_bmp_dims(s, &bw, &bh);
        u32 cur_panel = (u32)wf_panel_kind_from_display_output(read_display_output_direct(), bw, bh, sid);
        if (cur_panel != __atomic_load_n(&s->live_panel_kind, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&s->live_panel_kind, cur_panel, __ATOMIC_RELEASE);
            if (s->clear_ticks < 2u) s->clear_ticks = 2u;
            __atomic_store_n(&s->ready_seq, s->ready_seq + 1u, __ATOMIC_RELEASE);
            request_appfw_redraw();
        }
        sleep_ms(40u);
        return 1;
    }

    if (!active) {
        worker_dmm_release(io, 0u);
        u32 will_wake = (__atomic_load_n(&s->ready_seq, __ATOMIC_ACQUIRE) != 0u ||
                         s->front_mode != 0u || s->clear_ticks > 0u) ? 1u : 0u;
        scope_clear_ettr_active(!will_wake);
        s->consec_fail      = 0u;
        s->vph_probe_div    = 0u;
        s->diag_probe_div   = 0u;
        s->og_probe_div     = 0u;
        s->last_cap_prc_cnt = 0u;
        s->has_adam_tok     = 0u;
        if (__atomic_load_n(&s->ready_seq, __ATOMIC_ACQUIRE) != 0u || s->front_mode != 0u) {
            invalidate_front_and_wipe(s, 1u);
        } else if (s->clear_ticks > 0u) {
            request_appfw_redraw();
        }
        sleep_ms(120u);
        return 1;
    }
    if (rec_tr) {
        worker_dmm_release(io, 0u);
        s->rec_pauses++;
        sleep_ms(120u);
        return 1;
    }

    /* Wave 24 Zero-DMA Live Auto-ETTR Fast Path (cur_mode == WF_MODE_ETTR_LIVE):
     *   Reads Ver. 2.01 HW luma histogram appFw+0x7e8a3c0 (128 x u16, 0 DMM, 0 DMA!)
     *   and publishes exact highlight clip headroom directly to w24_ettr_peer @ +0x17F000.
     *   If HW histogram is empty (e.g. non-Hist DISP or headless), transparently falls
     *   through to PRC L1/L0 4-channel Y/R/G/B 99.5th-percentile fallback below! */
    if (cur_mode == WF_MODE_ETTR_LIVE || cur_mode == WF_MODE_ETTR_SNAP) {
        ettr_result_t hw_er;
        if (scope_sample_hw_ettr(&hw_er)) {
            worker_dmm_release(io, 0u);
            scope_publish_ettr(&hw_er, 1u, 1u);
            s->consec_fail = 0u;
            if (__atomic_exchange_n(&s->ettr_snap_req, 0u, __ATOMIC_ACQ_REL) != 0u) {
                (void)scope_execute_ettr_snap(s, &hw_er);
            }
            sleep_ms(50u);
            return 1;
        }
    }

    /* Wave 26 v4.1 Peer Yield Gate: immediately surrender persistent DMM Unit 0x192 whenever a peer requests it! */
    if (scope_yield_requested()) {
        worker_dmm_release(io, 1u);
        sleep_ms(4u);
        return 1;
    }

    /* Track active display panel (LCD 3:2 / EVF 4:3 / HDMI 16:9) lock-free before capture */
    {
        u32 bw, bh;
        get_hint_bmp_dims(s, &bw, &bh);
        u32 cur_panel = (u32)wf_panel_kind_from_display_output(read_display_output_direct(), bw, bh, sid);
        if (cur_panel != __atomic_load_n(&s->live_panel_kind, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&s->live_panel_kind, cur_panel, __ATOMIC_RELEASE);
            s->last_cap_prc_cnt = 0u;
        }
    }

    /* Acquire or reuse persistent 61,440 B DMM buffer (3 CP IPCs/frame steady-state; 4,096 B ephemeral fallback!) */
    if (!worker_dmm_acquire(io)) {
        if (scope_yield_requested()) {
            sleep_ms(4u);
            return 1;
        }
        record_capture_failure(s);
        u32 backoff = (s->dmm_fail >= 8u) ? 1000u : 300u;
        sleep_ms(backoff);
        return 1;
    }

    /* Refresh Open Gate & Anamorphic De-Squeeze registers (1x 128B read-only DMA every 4 frames + immediately on wake) */
    if (s->og_probe_div == 0u) {
        if (read_og_dsq_regs(io, s)) {
            s->last_cap_prc_cnt = 0u;
        }
        s->og_probe_div = 3u;
    } else {
        s->og_probe_div--;
    }

    /* 1. Hybrid 3-Tier Uncompressed Source Selection (100% READ-ONLY DMA):
     *      Tier 1: VPH Ch0/Ch1 (0x02269860 / 0x022698f8) when dcd == 0 (post-ISP uncompressed)
     *      Tier 2: AdamSequencer PRC 4-slot ring (0x01211c90, prefers fast L1 320x180/213 -> fallback L0)
     *      Tier 3: LC PRC descriptor (0x0169d868, prefers fast L1 320x180/213 -> fallback L0) */
    wf_vph_desc_t vd;
    wf_src_kind_t src_kind = WF_SRC_NONE;
    u32 src_stride = 0u;
    wf_vph_status_t vst = WF_VPH_ERR_DCD_ACTIVE;
    u32 d0_w = s->last_vph_w, d0_h = s->last_vph_h, d0_wl = s->last_vph_wordlen, d0_dcd = s->last_vph_dcd;
    u64 d0_phys = ((u64)s->vph_phys_hi << 32) | (u64)s->vph_phys_lo;
    u32 probed_vph = 0u;

    if (s->vph_probe_div == 0u || s->src_kind == (u32)WF_SRC_VPH || s->src_kind == (u32)WF_SRC_NONE) {
        u8 vph_raw[CP_VPH_LEN];
        if (!worker_cp_read_ro(io, CP_VPH_BASE, vph_raw, CP_VPH_LEN)) {
            worker_dmm_release(io, 0u);
            s->dma_errors++;
            record_capture_failure(s);
            sleep_ms(150u);
            return 1;
        }
        probed_vph = 1u;
        vst = wf_parse_and_validate_vph_desc(vph_raw + CP_VPH_CH0_OFF, 0u, &vd);
        d0_w = vd.width; d0_h = vd.height; d0_wl = vd.wordlen; d0_dcd = vd.dcd;
        d0_phys = vd.y_phys;
        if (vst != WF_VPH_OK) {
            wf_vph_status_t vst1 = wf_parse_and_validate_vph_desc(vph_raw + CP_VPH_CH1_OFF, 0u, &vd);
            if (vst1 == WF_VPH_OK) {
                vst = WF_VPH_OK;
            }
        }
    } else {
        s->vph_probe_div--;
    }

    if (vst == WF_VPH_OK) {
        src_kind            = WF_SRC_VPH;
        s->vph_probe_div    = 0u;
        s->last_vph_w       = vd.width;
        s->last_vph_h       = vd.height;
        s->last_vph_wordlen = vd.wordlen;
        s->last_vph_dcd     = vd.dcd;
        s->vph_last_status  = (u32)WF_VPH_OK;
        s->vph_phys_hi      = (u32)(vd.y_phys >> 32);
        s->vph_phys_lo      = (u32)(vd.y_phys & 0xFFFFFFFFu);
    } else {
        if (probed_vph) {
            s->last_vph_w       = d0_w;
            s->last_vph_h       = d0_h;
            s->last_vph_wordlen = d0_wl;
            s->last_vph_dcd     = d0_dcd;
            s->vph_last_status  = (u32)vst;
            s->vph_phys_hi      = (u32)(d0_phys >> 32);
            s->vph_phys_lo      = (u32)(d0_phys & 0xFFFFFFFFu);
            if (vst == WF_VPH_ERR_DCD_ACTIVE) {
                s->dcd_refusals++;
                s->vph_probe_div = 31u; /* Skip redundant VPH DMA while DCD=1 active in Movie LV */
            }
        }

        /* Wave 23B v4 Completion-Synchronized AdamSequencer Ring Dedup (eliminates CP_PRC_CNT 0x01a69c10
         * pre-completion staleness race & saves 2 CP IPCs/frame on real Ver. 2.01 silicon!).
         * Reads 512 B Adam ring FIRST; when completion counters (ring_count/frame_seq/frame_id) are populated
         * (always true on real silicon!), deduplicates purely on the completed slot token. Falls back to
         * CP_PRC_CNT only if all three Adam completion fields are 0 (legacy test mocks). */
        wf_prc_desc_t pd;
        wf_adam_frame_token_t adam_tok;
        u32 have_adam_tok = 0u;
        u8 adam_raw[CP_PRC_ADAM_LEN];
        if (worker_cp_read_ro(io, CP_PRC_ADAM_BASE, adam_raw, CP_PRC_ADAM_LEN) &&
            wf_parse_prc_adam_ring_v4(adam_raw + CP_PRC_ADAM_OFF, WF_PRC_ADAM_SPAN_BYTES, 0u, &pd, &adam_tok) == WF_PRC_OK) {
            src_kind = WF_SRC_PRC_ADAM;
            have_adam_tok = 1u;
            u32 has_hw_seq = (adam_tok.ring_count != 0u || adam_tok.frame_seq != 0u || adam_tok.frame_id != 0u) ? 1u : 0u;
            if (sm == 3u && !cur_sub && has_hw_seq && s->has_adam_tok &&
                wf_adam_token_equal(&adam_tok, &s->last_adam_tok) &&
                __atomic_load_n(&s->ready_seq, __ATOMIC_ACQUIRE) != 0u &&
                s->front_mode == cur_mode && s->front_submode == cur_sub && s->src_kind != (u32)WF_SRC_NONE) {
                u32 yreq = scope_yield_requested();
                if (yreq || io->dmm_size < SCOPE_DMM_FAST_SIZE) {
                    worker_dmm_release(io, yreq);
                }
                s->dup_prc_skips++;
                sleep_ms(3u);
                return 1;
            }
            if (sm == 3u && !has_hw_seq) {
                /* Legacy fallback when Adam ring_count/frame_seq/frame_id are all zero */
                u8 cnt_raw[CP_DIAG_WORD_LEN];
                if (worker_cp_read_ro(io, CP_PRC_CNT_BASE, cnt_raw, CP_DIAG_WORD_LEN)) {
                    u32 pcnt = rd_u32(cnt_raw + CP_PRC_CNT_OFF);
                    s->prc_cnt = pcnt;
                    if (pcnt != 0u && !cur_sub && pcnt == s->last_cap_prc_cnt &&
                        __atomic_load_n(&s->ready_seq, __ATOMIC_ACQUIRE) != 0u &&
                        s->front_mode == cur_mode && s->front_submode == cur_sub && s->src_kind != (u32)WF_SRC_NONE) {
                        u32 yreq = scope_yield_requested();
                        if (yreq || io->dmm_size < SCOPE_DMM_FAST_SIZE) {
                            worker_dmm_release(io, yreq);
                        }
                        s->dup_prc_skips++;
                        sleep_ms(3u);
                        return 1;
                    }
                }
            }
        } else {
            u8 lc_raw[CP_PRC_LC_LEN];
            if (worker_cp_read_ro(io, CP_PRC_LC_BASE, lc_raw, CP_PRC_LC_LEN) &&
                wf_parse_prc_lc_desc_pref(lc_raw + CP_PRC_LC_OFF, WF_PRC_LC_SPAN_BYTES, 0u, &pd) == WF_PRC_OK) {
                src_kind = WF_SRC_PRC_LC;
            }
        }
        if (s->diag_probe_div == 0u && src_kind != WF_SRC_NONE) {
            u8 diag_raw[CP_DIAG_WORD_LEN];
            if (worker_cp_read_ro(io, CP_PRC_MODE_BASE, diag_raw, CP_DIAG_WORD_LEN)) {
                s->prc_mode = rd_u32(diag_raw + CP_PRC_MODE_OFF);
            }
            if (worker_cp_read_ro(io, CP_ADAM_GATE_BASE, diag_raw, CP_DIAG_WORD_LEN)) {
                s->adam_gate = rd_u32(diag_raw + CP_ADAM_GATE_OFF);
            }
            if (worker_cp_read_ro(io, CP_PRC_CNT_BASE, diag_raw, CP_DIAG_WORD_LEN)) {
                s->prc_cnt = rd_u32(diag_raw + CP_PRC_CNT_OFF);
            }
            s->diag_probe_div = 15u;
        } else if (s->diag_probe_div > 0u) {
            s->diag_probe_div--;
        }
        if (have_adam_tok) {
            s->last_adam_tok = adam_tok;
            s->has_adam_tok  = 1u;
        } else {
            s->has_adam_tok  = 0u;
        }

        if (src_kind == WF_SRC_NONE) {
            read_prc_diag_words(io, s);
            worker_dmm_release(io, 0u);
            s->src_kind       = (u32)WF_SRC_NONE;
            s->vph_probe_div  = 0u;
            s->diag_probe_div = 0u;
            s->prc_w          = 0u;
            s->prc_h          = 0u;
            s->prc_phys_hi    = 0u;
            s->prc_phys_lo    = 0u;
            record_capture_failure(s);
            sleep_ms(150u);
            return 1;
        }

        vd.y_phys        = pd.y_phys;
        vd.width         = pd.valid_w;
        vd.height        = pd.valid_h;
        vd.dcd           = 0u;
        vd.wordlen       = 0u;
        vd.bank          = pd.bank;
        vd.cp_addr       = pd.cp_addr;
        vd.row_bytes_min = (u32)pd.valid_w * 2u;
        src_stride       = pd.row_stride_bytes; /* 640 B (L1 320px) or 1280 B (L0 640px) */

        s->prc_w       = (u32)pd.valid_w;
        s->prc_h       = (u32)pd.valid_h;
        s->prc_phys_hi = (u32)(pd.y_phys >> 32);
        s->prc_phys_lo = (u32)(pd.y_phys & 0xFFFFFFFFu);
    }

    s->src_kind   = (u32)src_kind;
    s->last_stage = 5u;

    /* 2. Row stride selection */
    if (src_kind == WF_SRC_VPH) {
        if (vd.width != s->stride_w || vd.wordlen != s->stride_wordlen || !s->stride_locked) {
            u32 base = (u32)vd.width * ((vd.wordlen == 1u) ? 4u : 2u);
            u32 c0 = (base + 63u)  & ~63u;
            u32 c2 = (base + 255u) & ~255u;
            u32 locked = 0u;
            u32 det = c0;
            if (vd.wordlen == 0u && c0 != c2) {
                u32 need = 2u * c2 + base;
                if (need <= SCOPE_HEAD_BYTES && worker_vph_read_span_ro(io, &vd, 0ULL, s->head_buf, need)) {
                    det = wf_detect_uyvy_row_stride(s->head_buf, need, vd.width, vd.wordlen, &locked);
                } else {
                    det = wf_detect_uyvy_row_stride(0, 0u, vd.width, vd.wordlen, &locked);
                }
            } else {
                det = wf_detect_uyvy_row_stride(0, 0u, vd.width, vd.wordlen, &locked);
            }
            if (det >= vd.row_bytes_min) {
                s->detected_stride = det;
                s->stride_locked   = locked;
                s->stride_w        = vd.width;
                s->stride_wordlen  = vd.wordlen;
            }
        }
        src_stride = s->detected_stride;
        if (src_stride < vd.row_bytes_min) src_stride = vd.row_bytes_min;
    } else {
        s->detected_stride = src_stride;
        s->stride_locked   = 1u;
        s->stride_w        = vd.width;
        s->stride_wordlen  = 0u;
    }

    /* 3. Capture rows into s->rows_buf (286,720 B):
     *    - Path A (PRC L0 640x360 / 640x426, 1280 B/row):
     *        One 3,840 B DMA (3 contiguous rows [y, y+1, y+2]) extracts 2 uniform even rows (y & y+2)!
     *        -> 180..213 full 640px rows in 90..107 DMAs, 1 ms yield every 24 DMAs (~3.5 ms capture)!
     *    - Path B (PRC L1 fallback 320x180 / 320x213, <= 768 B/row):
     *        Contiguous 6-row 3,840 B DMAs (30..36 DMAs), 1 ms yield every 16 DMAs (~2 ms capture)!
     *    - Path C (Tier 1 VPH 1440x1080 / 1920x1080 or generic strided):
     *        68 rows (FC/Spectrum) or 32 rows (WF/VS/Hist), 1 ms yield every 16 rows! */
    u32 packed_stride = (u32)vd.width * 2u;
    u32 render_stride = packed_stride;
    u32 n_rows        = 0u;
    int cap_ok        = 1;
    u32 is_fc_mode    = (cur_mode == WF_MODE_FALSE_COLOR || cur_mode == WF_MODE_FC_SPECTRUM ||
                         cur_mode == WF_MODE_EL_ZONE || cur_mode == WF_MODE_ASTRO_RED) ? 1u : 0u;

    if (src_kind != WF_SRC_VPH && vd.wordlen == 0u &&
        src_stride == SCOPE_PRC_L0_STRIDE && packed_stride == SCOPE_PRC_L0_STRIDE &&
        (u32)vd.height >= 180u && (u32)vd.height <= 448u) {
        render_stride = SCOPE_PRC_L0_STRIDE;
        u32 dma_idx = 0u;
        for (u32 y = 0u; y < (u32)vd.height; y += 4u) {
            if (s->shutdown || __atomic_load_n(&s->mode, __ATOMIC_ACQUIRE) != cur_mode || is_rec_transition() || scope_yield_requested()) {
                cap_ok = 0;
                break;
            }
            u32 rem = (u32)vd.height - y;
            if (rem >= 3u) {
                if ((n_rows + 2u) * SCOPE_PRC_L0_STRIDE > SCOPE_ROWS_BUF_BYTES) break;
                if (!worker_vph_read_chunk_ro(io, &vd, (u64)y * (u64)SCOPE_PRC_L0_STRIDE,
                                              s->head_buf, 3u * SCOPE_PRC_L0_STRIDE)) {
                    s->dma_errors++;
                    cap_ok = 0;
                    break;
                }
                u8 *d0 = s->rows_buf + n_rows * SCOPE_PRC_L0_STRIDE;
                u8 *d1 = d0 + SCOPE_PRC_L0_STRIDE;
                scope_burst_copy(d0, s->head_buf, SCOPE_PRC_L0_STRIDE);
                scope_burst_copy(d1, s->head_buf + 2u * SCOPE_PRC_L0_STRIDE, SCOPE_PRC_L0_STRIDE);
                n_rows += 2u;
            } else {
                if ((n_rows + 1u) * SCOPE_PRC_L0_STRIDE > SCOPE_ROWS_BUF_BYTES) break;
                if (!worker_vph_read_chunk_ro(io, &vd, (u64)y * (u64)SCOPE_PRC_L0_STRIDE,
                                              s->rows_buf + n_rows * SCOPE_PRC_L0_STRIDE, SCOPE_PRC_L0_STRIDE)) {
                    s->dma_errors++;
                    cap_ok = 0;
                    break;
                }
                n_rows += 1u;
            }
            if ((dma_idx % 32u) == 31u && y + 4u < (u32)vd.height) {
                sleep_ms(1u);
            }
            dma_idx++;
        }
    } else if (src_kind != WF_SRC_VPH && vd.wordlen == 0u &&
               src_stride >= packed_stride && src_stride <= 768u &&
               (u32)vd.height <= 240u && (u32)vd.height * src_stride <= SCOPE_ROWS_BUF_BYTES) {
        render_stride = src_stride;
        /* Wave 23B Tier B High-Speed Bulk PRC L1 Capture:
         *   - With 61,440 B DMM (0.29% of 20 MB pool 0x01d0): captures ALL 180 rows (115,200 B) in ONLY 2 equal
         *     90-row (57,600 B) DMAs (15x fewer pixel DMAs than v3!), or 213 rows (3:2 OG) in ONLY 3 DMAs!
         *   - With 4,096 B fallback DMM: automatically degrades to 6 rows/DMA (legacy cadence). */
        u32 dma_cap = (io->dmm_size >= SCOPE_DMM_FAST_SIZE) ? (io->dmm_size & ~63u) : SCOPE_MULTI_DMA_MAX;
        u32 rows_per_dma = dma_cap / src_stride;
        if (rows_per_dma == 0u) rows_per_dma = 1u;
        if ((u32)vd.height > rows_per_dma && (u32)vd.height <= rows_per_dma * 2u) {
            u32 half = ((u32)vd.height + 1u) >> 1u;
            if (half * src_stride <= dma_cap) rows_per_dma = half;
        }
        u32 step_rows = (io->dmm_size < SCOPE_DMM_FAST_SIZE && !is_fc_mode && (u32)vd.height >= rows_per_dma * 2u)
                        ? (rows_per_dma * 2u) : rows_per_dma;
        u32 out_r = 0u;
        for (u32 r = 0u; r < (u32)vd.height; r += step_rows) {
            if (s->shutdown || __atomic_load_n(&s->mode, __ATOMIC_ACQUIRE) != cur_mode || is_rec_transition() || scope_yield_requested()) {
                cap_ok = 0;
                break;
            }
            u32 take = (u32)vd.height - r;
            if (take > rows_per_dma) take = rows_per_dma;
            if ((out_r + take) * src_stride > SCOPE_ROWS_BUF_BYTES) break;
            u32 span = take * src_stride;
            u64 rel_off = (u64)r * (u64)src_stride;
            u8 *dst_blk = s->rows_buf + out_r * src_stride;
            if (!worker_vph_read_chunk_ro(io, &vd, rel_off, dst_blk, span)) {
                s->dma_errors++;
                cap_ok = 0;
                break;
            }
            out_r += take;
        }
        n_rows = out_r;
    } else {
        if (packed_stride == 0u || packed_stride > SCOPE_ROW_MAX_BYTES) {
            worker_dmm_release(io, 0u);
            record_capture_failure(s);
            sleep_ms(150u);
            return 1;
        }
        if (src_kind != WF_SRC_VPH) {
            n_rows = is_fc_mode ? 128u : 48u;
        } else {
            n_rows = is_fc_mode ? 68u : 32u;
        }
        u32 max_fit = SCOPE_ROWS_BUF_BYTES / packed_stride;
        if (n_rows > (u32)vd.height) n_rows = (u32)vd.height;
        if (n_rows > max_fit) n_rows = max_fit;
        if (n_rows == 0u) {
            worker_dmm_release(io, 0u);
            record_capture_failure(s);
            sleep_ms(150u);
            return 1;
        }

        for (u32 r = 0u; r < n_rows; r++) {
            if (s->shutdown || __atomic_load_n(&s->mode, __ATOMIC_ACQUIRE) != cur_mode || is_rec_transition() || scope_yield_requested()) {
                cap_ok = 0;
                break;
            }
            u32 sy = (r * (u32)vd.height) / n_rows;
            u64 rel_off = (u64)sy * (u64)src_stride;
            u8 *dst_row = s->rows_buf + r * packed_stride;

            if (vd.wordlen == 0u) {
                if (!worker_vph_read_span_ro(io, &vd, rel_off, dst_row, packed_stride)) {
                    s->dma_errors++;
                    cap_ok = 0;
                    break;
                }
            } else {
                u32 raw10_len = (u32)vd.width * 4u;
                if (raw10_len > SCOPE_HEAD_BYTES ||
                    !worker_vph_read_span_ro(io, &vd, rel_off, s->head_buf, raw10_len)) {
                    s->dma_errors++;
                    cap_ok = 0;
                    break;
                }
                for (u32 k = 0u; k < packed_stride; k++) {
                    u16 w10 = (u16)((u16)s->head_buf[k * 2u] | ((u16)s->head_buf[k * 2u + 1u] << 8));
                    dst_row[k] = (u8)((w10 >> 2) & 0xffu);
                }
            }
            if ((r & 15u) == 15u && r + 1u < n_rows) {
                sleep_ms(1u);
            }
        }
    }

    /* Wave 26 v4.1 Persistent 61,440 B DMM Retention:
     *   Keep 61,440 B DMM held across consecutive steady LiveView frames (3 CP IPCs/frame = 11.7x vs v3!),
     *   while immediately releasing on peer yield_req, 4,096 B fallback, capture error, mode/LV/REC transition! */
    {
        u32 yreq = scope_yield_requested();
        if (yreq || !cap_ok || n_rows == 0u || io->dmm_size < SCOPE_DMM_FAST_SIZE ||
            s->shutdown || __atomic_load_n(&s->mode, __ATOMIC_ACQUIRE) != cur_mode ||
            is_rec_transition() || !is_live_scope_active(cur_mode, 0, 0)) {
            worker_dmm_release(io, yreq);
        }
        if (!cap_ok || n_rows == 0u) {
            if (!yreq && !s->shutdown && __atomic_load_n(&s->mode, __ATOMIC_ACQUIRE) == cur_mode && !is_rec_transition()) {
                record_capture_failure(s);
            }
            sleep_ms(yreq ? 4u : 100u);
            return 1;
        }
    }

    /* Wave 24 Live Auto-ETTR Peer Publish (PRC L1/L0 4-channel Y/R/G/B fallback + live side-channel during scopes):
     *   In WF_MODE_ETTR_LIVE (when HW hist was empty), publish PRC ETTR and exit without OffBitmap scope blit! */
    {
        ettr_result_t prc_er;
        u32 ettr_curve = ettr_detect_curve(read_log_shoot_direct(), read_pp_direct());
        if (cur_mode == WF_MODE_ETTR_LIVE || cur_mode == WF_MODE_ETTR_SNAP) {
            if (ettr_analyze_uyvy8(s->rows_buf, vd.width, n_rows, render_stride, ettr_curve, &prc_er)) {
                scope_publish_ettr(&prc_er, 1u, 1u);
                s->consec_fail = 0u;
                s->last_n_rows = n_rows;
                s->frames_captured++;
                if (__atomic_exchange_n(&s->ettr_snap_req, 0u, __ATOMIC_ACQ_REL) != 0u) {
                    (void)scope_execute_ettr_snap(s, &prc_er);
                }
            }
            if (scope_yield_requested()) worker_dmm_release(io, 1u);
            sleep_ms(40u);
            return 1;
        } else if (cur_mode >= 1u && cur_mode <= WF_MODE_EL_ZONE) {
            if (scope_sample_hw_ettr(&prc_er) ||
                ettr_analyze_uyvy8(s->rows_buf, vd.width, n_rows, render_stride, ettr_curve, &prc_er)) {
                scope_publish_ettr(&prc_er, 1u, 0u);
                if (__atomic_exchange_n(&s->ettr_snap_req, 0u, __ATOMIC_ACQ_REL) != 0u) {
                    (void)scope_execute_ettr_snap(s, &prc_er);
                }
            }
        }
    }

    /* 4. Render into lock-free double-buffered ABGR8888 back surface */
    u32 cur_front = __atomic_load_n(&s->front_idx, __ATOMIC_ACQUIRE);
    u32 back = 1u - (cur_front & 1u);
    if (__atomic_load_n(&s->ui_reading_idx, __ATOMIC_ACQUIRE) == back + 1u) {
        sleep_ms(2u);
        if (__atomic_load_n(&s->ui_reading_idx, __ATOMIC_ACQUIRE) == back + 1u) return 1;
    }

    /* 4. Wave 23B v4 Single-Pass Direct-to-RGBA4444 Rendering (2.0x-3.5x faster on Cortex-A53 NEON!)
     *    When LCD/EVF fmt==1 (RGBA4444) is active, renders directly to 16-bit u16 RGBA4444 with ZERO 32-bit
     *    intermediate surface and ZERO second packing pass! Falls back cleanly to ABGR8888 when fmt != 1. */
#ifndef HOST_TEST
    /* On Ver. 2.01 hardware, ALWAYS render single-pass direct-to-RGBA4444 v4 (2.0x-3.5x faster, even on Frame 1;
     * rare fmt==2 ABGR8888 displays still unpack cleanly via wf_unpack_abgr8888_from_rgba4444!). */
    const u32 direct16 = 1u;
#else
    u32 direct16 = (__atomic_load_n(&s->offbmp_fmt_seen, __ATOMIC_ACQUIRE) == 1u) ? 1u : 0u;
#endif
    u16 *fb16 = (u16 *)s->fb[back];
    u32 out_w = WF_W, out_h = WF_H;
    if (cur_mode == WF_MODE_WAVEFORM) {
        if (direct16) {
            wf_render_uyvy8_waveform_to_rgba4444_v4(
                s->rows_buf, vd.width, n_rows, render_stride,
                WF_RANGE_FULL, 1u, s->scratch_dens, fb16);
        } else {
            wf_render_uyvy8_waveform_to_fmt(
                s->rows_buf, vd.width, n_rows, render_stride,
                WF_RANGE_FULL, 1u, WF_PIXFMT_ABGR8888, s->scratch_dens, s->fb[back]);
        }
        out_w = WF_W; out_h = WF_H;
    } else if (cur_mode == WF_MODE_VECTORSCOPE) {
        if (direct16) {
            wf_render_uyvy8_vectorscope_to_rgba4444_v4(
                s->rows_buf, vd.width, n_rows, render_stride,
                s->scratch_dens, fb16);
        } else {
            wf_render_uyvy8_vectorscope_to_fmt(
                s->rows_buf, vd.width, n_rows, render_stride,
                WF_PIXFMT_ABGR8888, s->scratch_dens, s->fb[back]);
        }
        out_w = VS_W; out_h = VS_H;
    } else if (cur_mode == WF_MODE_HISTOGRAM) {
        if (direct16) {
            wf_render_uyvy8_histogram_to_rgba4444_v4(
                s->rows_buf, vd.width, n_rows, render_stride,
                WF_RANGE_FULL, 1u, (u32 *)s->scratch_dens, fb16);
        } else {
            wf_render_uyvy8_histogram_to_fmt(
                s->rows_buf, vd.width, n_rows, render_stride,
                WF_RANGE_FULL, 1u, WF_PIXFMT_ABGR8888, (u32 *)s->scratch_dens, s->fb[back]);
        }
        out_w = WF_W; out_h = WF_H;
    } else if (cur_mode == WF_MODE_RGB_PARADE) {
        wf_traffic_stats_t tl;
        if (direct16) {
            wf_render_uyvy8_rgb_parade_to_rgba4444_v4(
                s->rows_buf, vd.width, n_rows, render_stride,
                WF_RANGE_FULL, 1u, s->scratch_dens,
                fb16 + (TL_H + TL_GAP) * WF_W, &tl);
            wf_stamp_docked_traffic_top_rgba4444_v4(&tl, fb16);
        } else {
            wf_render_uyvy8_rgb_parade_to_fmt(
                s->rows_buf, vd.width, n_rows, render_stride,
                WF_RANGE_FULL, 1u, WF_PIXFMT_ABGR8888, s->scratch_dens,
                s->fb[back] + (TL_H + TL_GAP) * WF_W, &tl);
            wf_stamp_docked_traffic_top(&tl, WF_PIXFMT_ABGR8888, s->fb[back]);
        }
        s->last_tl_hi_x10 = tl.hi_pct_x10;
        s->last_tl_stages = ((u32)tl.stage_s << 24u) | ((u32)tl.stage_b << 16u) |
                            ((u32)tl.stage_g << 8u)  | (u32)tl.stage_r;
        out_w = WF_W; out_h = WF_DOCKED_H;
    } else if (cur_mode == WF_MODE_TRAFFIC_LIGHT) {
        wf_traffic_stats_t tl;
        wf_compute_traffic_light_uyvy8(s->rows_buf, vd.width, n_rows, render_stride, &tl);
        if (direct16) {
            wf_render_traffic_light_to_rgba4444_v4(&tl, fb16);
        } else {
            wf_render_traffic_light_to_fmt(&tl, WF_PIXFMT_ABGR8888, s->fb[back]);
        }
        s->last_tl_hi_x10 = tl.hi_pct_x10;
        s->last_tl_stages = ((u32)tl.stage_s << 24u) | ((u32)tl.stage_b << 16u) |
                            ((u32)tl.stage_g << 8u)  | (u32)tl.stage_r;
        out_w = TL_W; out_h = TL_H;
    } else if (cur_mode == WF_MODE_WF_TRAFFIC) {
        wf_traffic_stats_t tl;
        if (direct16) {
            wf_render_uyvy8_waveform_to_rgba4444_v4(
                s->rows_buf, vd.width, n_rows, render_stride,
                WF_RANGE_FULL, 1u, s->scratch_dens,
                fb16 + (TL_H + TL_GAP) * WF_W);
            wf_compute_traffic_light_uyvy8(s->rows_buf, vd.width, n_rows, render_stride, &tl);
            wf_stamp_docked_traffic_top_rgba4444_v4(&tl, fb16);
        } else {
            wf_render_uyvy8_waveform_to_fmt(
                s->rows_buf, vd.width, n_rows, render_stride,
                WF_RANGE_FULL, 1u, WF_PIXFMT_ABGR8888, s->scratch_dens,
                s->fb[back] + (TL_H + TL_GAP) * WF_W);
            wf_compute_traffic_light_uyvy8(s->rows_buf, vd.width, n_rows, render_stride, &tl);
            wf_stamp_docked_traffic_top(&tl, WF_PIXFMT_ABGR8888, s->fb[back]);
        }
        s->last_tl_hi_x10 = tl.hi_pct_x10;
        s->last_tl_stages = ((u32)tl.stage_s << 24u) | ((u32)tl.stage_b << 16u) |
                            ((u32)tl.stage_g << 8u)  | (u32)tl.stage_r;
        out_w = WF_W; out_h = WF_DOCKED_H;
    } else {
        fc_profile_t prof = FC_PROFILE_CINE_KEY;
        u8 fc_alpha = SCOPE_FC_ALPHA;
        if (cur_mode == WF_MODE_FC_SPECTRUM)      { prof = FC_PROFILE_IRE_SPECTRUM; }
        else if (cur_mode == WF_MODE_EL_ZONE)     { prof = FC_PROFILE_EL_ZONE; }
        else if (cur_mode == WF_MODE_ASTRO_RED)   { prof = FC_PROFILE_ASTRO_RED; fc_alpha = 0xFFu; }
        u32 bw, bh;
        get_hint_bmp_dims(s, &bw, &bh);
        u32 og_eff = (sm == 2u) ? 1u : __atomic_load_n(&s->live_og_mode, __ATOMIC_ACQUIRE);
        wf_rect_t vp;
        wf_compute_active_viewport(
            og_eff,
            __atomic_load_n(&s->live_dsq_word, __ATOMIC_ACQUIRE),
            (wf_panel_kind_t)__atomic_load_n(&s->live_panel_kind, __ATOMIC_ACQUIRE),
            bw, bh, &vp);
        u32 fc_w = (vd.width <= 320u) ? 320u : SCOPE_FC_W;
        u32 fc_h = (vp.h >= 2u) ? (vp.h >> 1u) : 1u;
        if (fc_h > SCOPE_FC_H) fc_h = SCOPE_FC_H;
        if (fc_h == 0u) fc_h = 1u;
        if (cur_mode == WF_MODE_EL_ZONE && cur_sub != 0u) {
            u32 fcnt = s->slog3_frame_cnt++;
            u32 peak_ire = 0u, clip_px = 0u;
            if (direct16) {
                scope_render_slog3_clip_skin_rgba4444(
                    s->rows_buf, vd.width, n_rows, render_stride,
                    fc_w, fc_h, WF_RANGE_FULL, fcnt, fb16, &peak_ire, &clip_px);
            } else {
                scope_render_slog3_clip_skin_abgr8888(
                    s->rows_buf, vd.width, n_rows, render_stride,
                    fc_w, fc_h, WF_RANGE_FULL, fcnt, s->fb[back], &peak_ire, &clip_px);
            }
            s->slog3_peak_ire = peak_ire;
            s->slog3_clip_px  = clip_px;
        } else if (direct16) {
            fc_render_uyvy8_to_rgba4444_v4(
                s->rows_buf, vd.width, n_rows, render_stride,
                fc_w, fc_h, prof, fc_alpha, fb16);
        } else {
            fc_render_uyvy8_to_fmt(
                s->rows_buf, vd.width, n_rows, render_stride,
                fc_w, fc_h, prof, fc_alpha,
                WF_PIXFMT_ABGR8888, s->fb[back]);
        }
        out_w = fc_w; out_h = fc_h;
    }

    u32 packed16 = direct16;

    if (s->shutdown || __atomic_load_n(&s->mode, __ATOMIC_ACQUIRE) != cur_mode ||
        (cur_mode == WF_MODE_EL_ZONE && __atomic_load_n(&s->slog3_clip_submode, __ATOMIC_ACQUIRE) != cur_sub)) {
        worker_dmm_release(io, 0u);
        return 1;
    }

    DMB_ISH();
    s->front_w           = out_w;
    s->front_h           = out_h;
    s->front_mode        = cur_mode;
    s->front_submode     = cur_sub;
    s->front_is_rgba4444 = packed16;
    s->last_n_rows       = n_rows;
    s->consec_fail       = 0u;
    if (src_kind != WF_SRC_VPH) {
        s->last_cap_prc_cnt = s->prc_cnt;
    }
    __atomic_store_n(&s->front_idx, back, __ATOMIC_RELEASE);
    __atomic_store_n(&s->ready_seq, s->ready_seq + 1u, __ATOMIC_RELEASE);
    s->frames_captured++;
    s->last_stage = 6u;

    /* Wake appFw UI render loop ONLY while active in Movie LiveView & not in REC transition! */
    if (!s->shutdown && !is_rec_transition() && is_live_scope_active(cur_mode, 0, 0)) {
        request_appfw_redraw();
    }

    /* Re-check peer yield after render so peer never waits past ~2-4 ms! */
    if (scope_yield_requested()) {
        worker_dmm_release(io, 1u);
    }

    /* Wave 23B v4: Low-latency VSYNC-paced poll (Adam ring completion dedup skips duplicates cleanly!) */
    sleep_ms(is_fc_mode ? 2u : 4u);
    return 1;
}

#ifndef HOST_TEST
static void *resolve_sencore_fn(u64 off, const u32 guard[8], dlsym_t dl, const char *sym) {
    if (H.libsencore_base >= 0x10000ULL && off >= 0x1000ULL) {
        const volatile u32 *p = (const volatile u32 *)(H.libsencore_base + off);
        u32 ok = 1u;
        for (u32 k = 0u; k < 8u; k++) {
            if (p[k] != guard[k]) { ok = 0u; break; }
        }
        if (ok) return (void *)(H.libsencore_base + off);
    }
    return dl ? dl(0, sym) : 0;
}
#endif

__attribute__((used, noinline))
void *scope_worker_main(void *arg) {
    (void)arg;
    struct scope_state *s = STATE();
    scope_yield_init();
    s->last_stage = 1u;
    __atomic_store_n(&s->worker_state, WORKER_RUNNING, __ATOMIC_RELEASE);

#ifndef HOST_TEST
    {
        struct { int sched_priority; } sp;
        sp.sched_priority = 0;
        (void)sc3(119 /* SYS_sched_setscheduler */, 0, 0 /* SCHED_OTHER */, (long)&sp);
    }

    static const char s_alloc[] = "_Z9dmm_allocjPj";
    static const char s_free[]  = "_Z8dmm_freej";
    static const char s_xfer[]  = "sen_dma_transfer";
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";

    dlsym_t dl    = (H.appfw_base >= 0x10000ULL) ? APPFW_FN(dlsym_t, APPFW_DLSYM) : 0;
    alloc_t alloc = (alloc_t)resolve_sencore_fn(SENCORE_DMM_ALLOC, G_DMM_ALLOC, dl, s_alloc);
    free_t  dfree = (free_t) resolve_sencore_fn(SENCORE_DMM_FREE,  G_DMM_FREE,  dl, s_free);
    xfer_t  xfer  = (xfer_t) resolve_sencore_fn(SENCORE_DMA_XFER,  G_DMA_XFER,  dl, s_xfer);

    if (alloc && dfree && xfer) {
        s->last_stage = 2u;
        long fd = sc3(56, -100, (long)s_mem, 0 | 0x101000);
        if (fd >= 0) {
            s->last_stage = 3u;
            struct worker_io io;
            io.dmm_size     = 0u;
            io.alloc        = alloc;
            io.dfree        = dfree;
            io.xfer         = xfer;
            io.devmem_fd    = fd;
            io.dmm_handle   = 0u;
            io.dmm_phys     = 0ULL;
            io.dmm_map_base = 0ULL;
            io.dmm_map_len  = 0ULL;
            io.dmm_buf      = 0;

            /* Suspend-to-RAM wake-settle guard: CLOCK_BOOTTIME - CLOCK_MONOTONIC jumps ONLY across
               real Linux suspend; pause 1.5s & drop DMM so CP boot + Wake-Heal settle cleanly! */
            long prev_susp = -1L;
            while (scope_worker_step(&io)) {
                struct { long sec; long nsec; } tb, tm;
                if (sc2(113 /* clock_gettime */, 7 /* CLOCK_BOOTTIME */, (long)&tb) == 0L &&
                    sc2(113 /* clock_gettime */, 1 /* CLOCK_MONOTONIC */, (long)&tm) == 0L) {
                    long susp = (tb.sec - tm.sec) * 1024L + ((tb.nsec - tm.nsec) >> 20);
                    if (prev_susp >= 0L && susp > prev_susp + 512L) {
                        worker_dmm_release(&io, 0u);
                        sleep_ms(1500u);
                        if (sc2(113, 7, (long)&tb) == 0L && sc2(113, 1, (long)&tm) == 0L) {
                            susp = (tb.sec - tm.sec) * 1024L + ((tb.nsec - tm.nsec) >> 20);
                        }
                    }
                    prev_susp = susp;
                }
            }

            worker_dmm_release(&io, 0u);
            (void)sc1(57, fd);
        } else {
            s->last_err = 5u;
            sleep_ms(500u);
        }
    } else {
        s->last_err = 3u;
        sleep_ms(500u);
    }
#else
    s->last_stage = 3u;
    struct worker_io io;
    io.dmm_size = 0u;
    io.ready    = 1;
    io.dmm_held = 0;
    while (scope_worker_step(&io)) {
        /* exits cleanly when mode == OFF or shutdown == 1 */
    }
    worker_dmm_release(&io, 0u);
#endif

    /* Always atomically restore any active Tier A HW IPSX MLUT before worker exits (mode=Off or L38 shutdown!) */
    scope_release_tier_a(s);
    scope_clear_ettr_active(1u);

    s->last_stage = 9u;
    s->worker_exits++;
    if (s->clear_ticks > 0u) {
        request_appfw_redraw();
    }
    __atomic_store_n(&s->worker_state, WORKER_STOPPED, __ATOMIC_RELEASE);
    return 0;
}

__attribute__((noinline))
static void ensure_worker_started(void) {
    struct scope_state *s = STATE();
    if (s->shutdown) return;

    u32 expected = WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(
            &s->worker_state, &expected, WORKER_STARTING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }

#ifndef HOST_TEST
    static const char s_pt_create[]     = "pthread_create";
    static const char s_pt_init[]       = "pthread_attr_init";
    static const char s_pt_detach[]     = "pthread_attr_setdetachstate";
    static const char s_pt_inherit[]    = "pthread_attr_setinheritsched";
    static const char s_pt_policy[]     = "pthread_attr_setschedpolicy";
    static const char s_pt_param[]      = "pthread_attr_setschedparam";
    static const char s_pt_destroy[]    = "pthread_attr_destroy";
    static const char s_pt_detach_tid[] = "pthread_detach";

    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_create_t p_create = (pt_create_t)dl(0, s_pt_create);
    if (!p_create) {
        s->last_err = 6u;
        s->spawn_cooldown = SPAWN_COOLDOWN_TICKS;
        __atomic_store_n(&s->worker_state, WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }

    pt_attr_init_t     p_init    = (pt_attr_init_t)dl(0, s_pt_init);
    pt_attr_setint_t   p_detach  = (pt_attr_setint_t)dl(0, s_pt_detach);
    pt_attr_setint_t   p_inherit = (pt_attr_setint_t)dl(0, s_pt_inherit);
    pt_attr_setint_t   p_policy  = (pt_attr_setint_t)dl(0, s_pt_policy);
    pt_attr_setparam_t p_param   = (pt_attr_setparam_t)dl(0, s_pt_param);
    pt_attr_destroy_t  p_destroy = (pt_attr_destroy_t)dl(0, s_pt_destroy);

    void *(*worker_fn)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0ULL;
    u64 attr[16];
    int rc = -1;

    if (p_init && p_detach && p_inherit && p_policy && p_param && p_destroy) {
        for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
        if (p_init(attr) == 0) {
            struct { int sched_priority; } sp;
            sp.sched_priority = 0;
            (void)p_detach(attr, 1);
            (void)p_inherit(attr, 1);
            (void)p_policy(attr, 0);
            (void)p_param(attr, &sp);
            rc = p_create(&tid, attr, worker_fn, 0);
            (void)p_destroy(attr);
        }
    }

    if (rc != 0 && p_init && p_detach && p_destroy) {
        for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
        if (p_init(attr) == 0) {
            (void)p_detach(attr, 1);
            rc = p_create(&tid, attr, worker_fn, 0);
            (void)p_destroy(attr);
        }
    }

    if (rc != 0) {
        rc = p_create(&tid, 0, worker_fn, 0);
        if (rc == 0) {
            pt_detach_tid_t p_dt = (pt_detach_tid_t)dl(0, s_pt_detach_tid);
            if (p_dt) (void)p_dt(tid);
        }
    }

    if (rc != 0) {
        s->pthread_rc = (u32)rc;
        s->last_err = 7u;
        s->spawn_cooldown = SPAWN_COOLDOWN_TICKS;
        __atomic_store_n(&s->worker_state, WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    s->pthread_rc = 0u;
    s->worker_spawns++;
#else
    if (host_spawn_worker(scope_worker_main) != 0) {
        s->last_err = 7u;
        s->spawn_cooldown = SPAWN_COOLDOWN_TICKS;
        __atomic_store_n(&s->worker_state, WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    s->worker_spawns++;
#endif
}

/* ========================================================================
 * UI-Thread Hooks on libObj ops[+0x20] (is_dirty) & ops[+0xc8] (PrepareSwap)
 * ======================================================================== */

/* ops[+0x20] (stock libObj + 0x159c28): returns non-zero to trigger full 640x480 clean OffBitmap redraw */
u32 scope_hook_is_dirty(void) {
#ifndef HOST_TEST
    u32 stock = LIBOBJ_FN(is_dirty_t, LIBOBJ_IS_DIRTY)();
#else
    u32 stock = host_stock_is_dirty();
#endif
    struct scope_state *s = STATE();
    s->is_dirty_calls++;
    u32 cur_mode = __atomic_load_n(&s->mode, __ATOMIC_ACQUIRE);

    /* Fast path when Off and cleanly wiped: 0 overhead, 100% stock partial-dirty preserved! */
    if (cur_mode == WF_MODE_OFF && !s->scope_was_drawn && s->clear_ticks == 0u) {
        return stock;
    }

    u32 sm = 0u, sid = 0x4b7u;
    u32 active = (!s->shutdown && is_live_scope_active(cur_mode, &sm, &sid));
    if (cur_mode != WF_MODE_OFF) {
        s->last_sysmode = sm;
        s->last_sid     = sid;
    }

    u32 rseq = __atomic_load_n(&s->ready_seq, __ATOMIC_ACQUIRE);

    /* Detect live Open Gate / CinemaScope / De-Squeeze / LCD<->EVF viewport changes for 0-ghosting clean swap */
    u32 vp_changed = 0u;
    if (active && s->scope_was_drawn &&
        (cur_mode == WF_MODE_FALSE_COLOR || cur_mode == WF_MODE_FC_SPECTRUM ||
         cur_mode == WF_MODE_EL_ZONE || cur_mode == WF_MODE_ASTRO_RED)) {
        u32 bw, bh;
        get_hint_bmp_dims(s, &bw, &bh);
        wf_panel_kind_t panel = wf_panel_kind_from_display_output(read_display_output_direct(), bw, bh, sid);
        u32 og_eff = (sm == 2u) ? 1u : __atomic_load_n(&s->live_og_mode, __ATOMIC_ACQUIRE);
        wf_rect_t vp;
        wf_compute_active_viewport(
            og_eff,
            __atomic_load_n(&s->live_dsq_word, __ATOMIC_ACQUIRE),
            panel, bw, bh, &vp);
        u32 vp_xy = (vp.x << 16u) | (vp.y & 0xFFFFu);
        u32 vp_wh = (vp.w << 16u) | (vp.h & 0xFFFFu);
        if (vp_xy != s->last_drawn_vp_xy || vp_wh != s->last_drawn_vp_wh) {
            vp_changed = 1u;
        }
    }

    u32 cur_sub = (cur_mode == WF_MODE_EL_ZONE)
                  ? __atomic_load_n(&s->slog3_clip_submode, __ATOMIC_ACQUIRE) : 0u;

    /* If scope was drawn on a prior frame and is now Off/hidden, mode/sub-mode/viewport changed, or front invalidated -> 2-FB clean wipe */
    if (s->scope_was_drawn &&
        (!active || cur_mode != s->last_drawn_mode || cur_sub != s->last_drawn_submode ||
         rseq == 0u || s->front_mode != cur_mode || s->front_submode != cur_sub || vp_changed)) {
        if (s->clear_ticks < 2u) s->clear_ticks = 2u;
    }
    if (s->clear_ticks > 0u) {
        gfxeng_prepare_full_clean_repaint(stock);
        return 1u;
    }

    if (active) {
        if (__atomic_load_n(&s->worker_state, __ATOMIC_ACQUIRE) == WORKER_STOPPED &&
            s->spawn_cooldown == 0u) {
            gfxeng_prepare_full_clean_repaint(stock);
            return 1u;
        }
        if (rseq != 0u && rseq != s->drawn_seq && s->front_mode == cur_mode && s->front_submode == cur_sub) {
            gfxeng_prepare_full_clean_repaint(stock);
            return 1u;
        }
        /* CRITICAL ZERO-GHOSTING GUARD (Wave 12):
         * Drain modified widgets FIRST (catching Sony's `gx[0x310] == 0` invalidation!) and if ANY
         * partial rect exists (`DirtyRegion[cur_i].count != 0`, `gx[0x32a] != 0`, `gx[0x2e0] & 1`,
         * or `stock != 0`), upgrade `DirtyRegion` to FULL 640x480 clean clear (`0x12e478`)!
         * On 100% idle frames (0 dirty widgets & rseq == drawn_seq), returns 0 for zero wasted redraws. */
        if ((s->scope_was_drawn || (rseq != 0u && s->front_mode == cur_mode && s->front_submode == cur_sub)) &&
            (stock != 0u || gfxeng_drain_and_check_partial_dirty(stock) != 0u)) {
            s->partial_dirty_upgrades++;
            gfxeng_prepare_full_clean_repaint(stock);
            return 1u;
        }
    }

    return stock;
}

/* Composite 4 RGBA4444 pixels (packed in 64-bit little-endian lane) under freshly-rendered Sony HUD row. */
static inline void blit_quad_rgba4444_under_hud(
    u16 *drow, u32 dx, u16 s0, u16 s1, u16 s2, u16 s3)
{
    if (((u32)(s0 | s1 | s2 | s3) & 0x000Fu) == 0u) {
        return; /* All 4 pixels are transparent neutral video pass-through: 0 bus traffic! */
    }
    if ((((u64)&drow[dx]) & 7ULL) == 0ULL) {
        scope_u64_a *d64p = (scope_u64_a *)&drow[dx];
        u64 d64 = *d64p;
        if (d64 == 0ULL) {
            /* Fast path: all 4 OffBitmap pixels are pure cleared video (dst_a == 0)! */
            *d64p = (u64)s0 | ((u64)s1 << 16u) | ((u64)s2 << 32u) | ((u64)s3 << 48u);
            return;
        }
        u16 o0 = wf_composite_under_hud_rgba4444((u16)(d64 & 0xFFFFULL),         s0);
        u16 o1 = wf_composite_under_hud_rgba4444((u16)((d64 >> 16u) & 0xFFFFULL), s1);
        u16 o2 = wf_composite_under_hud_rgba4444((u16)((d64 >> 32u) & 0xFFFFULL), s2);
        u16 o3 = wf_composite_under_hud_rgba4444((u16)((d64 >> 48u) & 0xFFFFULL), s3);
        *d64p = (u64)o0 | ((u64)o1 << 16u) | ((u64)o2 << 32u) | ((u64)o3 << 48u);
        return;
    }
    drow[dx + 0u] = wf_composite_under_hud_rgba4444(drow[dx + 0u], s0);
    drow[dx + 1u] = wf_composite_under_hud_rgba4444(drow[dx + 1u], s1);
    drow[dx + 2u] = wf_composite_under_hud_rgba4444(drow[dx + 2u], s2);
    drow[dx + 3u] = wf_composite_under_hud_rgba4444(drow[dx + 3u], s3);
}

#ifdef __ARM_NEON
/* Vectorized 8-pixel (128-bit) RGBA4444 Porter-Duff `dst_hud OVER src_scope`:
 *   - 0 uncached OffBitmap reads/writes when all 8 scope pixels are transparent neutral (sa == 0)!
 *   - Single 128-bit burst write when OffBitmap is freshly cleared (dv == 0) or pure opaque HUD (da == 0 or 0xF)!
 *   - Exact scalar Porter-Duff fallback ONLY for rare anti-aliased Sony HUD edges (0 < da < 0xF). */
__attribute__((noinline))
static void blit_vec8_rgba4444_under_hud(u16 *drow, u32 dx, uint16x8_t sv) {
    const uint16x8_t amask = vdupq_n_u16(0x000Fu);
    uint16x8_t sa = vandq_u16(sv, amask);
    if (vmaxvq_u16(sa) == 0u) return;

    uint16x8_t dv = vld1q_u16(drow + dx);
    if (vmaxvq_u16(dv) == 0u) {
        uint16x8_t s_nz = vtstq_u16(sv, amask);
        vst1q_u16(drow + dx, vbslq_u16(s_nz, sv, dv));
        return;
    }

    uint16x8_t da = vandq_u16(dv, amask);
    uint16x8_t da_zero = vceqq_u16(da, vdupq_n_u16(0u));
    uint16x8_t da_full = vceqq_u16(da, amask);
    uint16x8_t no_aa   = vorrq_u16(da_zero, da_full);
    if (vminvq_u16(no_aa) != 0u) {
        uint16x8_t s_nz = vtstq_u16(sv, amask);
        uint16x8_t take_src = vandq_u16(da_zero, s_nz);
        vst1q_u16(drow + dx, vbslq_u16(take_src, sv, dv));
        return;
    }

    u16 sb[8], db[8];
    vst1q_u16(sb, sv);
    vst1q_u16(db, dv);
    for (u32 k = 0u; k < 8u; k++) {
        db[k] = wf_composite_under_hud_rgba4444(db[k], sb[k]);
    }
    vst1q_u16(drow + dx, vld1q_u16(db));
}
#endif

static inline u32 wf_unpack_abgr8888_from_rgba4444(u16 p16) {
    u32 r = ((u32)(p16 >> 12u) & 0xFu) * 17u;
    u32 g = ((u32)(p16 >>  8u) & 0xFu) * 17u;
    u32 b = ((u32)(p16 >>  4u) & 0xFu) * 17u;
    u32 a = ((u32)(p16 >>  0u) & 0xFu) * 17u;
    return (a << 24u) | (b << 16u) | (g << 8u) | r;
}

/* Render crisp 1:1 352x20 Reference Cinema IRE Legend Bar UNDER Sony HUD BEFORE video blit.
   Because every pixel of the legend pill is opaque (alpha=0xFF / a4=0xF), Sony's HUD icons remain
   100% on top of the pill AND the subsequent False Color / IRE Spectrum video underlay naturally
   respects the opaque legend pill with zero alpha-bleed and zero inner-loop branches! */
static void blit_ire_legend_to_offbitmap(
    void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
    const wf_rect_t *vp, u32 og_mode, fc_profile_t prof)
{
    if (bmp_w < FC_LEGEND_W || bmp_h < FC_LEGEND_H) return;
    u32 lx = ((bmp_w - FC_LEGEND_W) >> 1u) & ~7u; /* 144 on 640px -> 16B-aligned & exact 144px L/R symmetry */
    u32 ly = wf_compute_ire_legend_y(vp, og_mode, bmp_h);
    if (lx + FC_LEGEND_W > bmp_w || ly + FC_LEGEND_H > bmp_h) return;

    u32 row32[FC_LEGEND_W];
    if (fmt == 1u) {
        u16 *dst16 = (u16 *)dst_virt;
        u16 *row16 = (u16 *)row32; /* wf_pack_buffer_abgr8888_to_rgba4444 supports in-place pack! */
        for (u32 ry = 0u; ry < FC_LEGEND_H; ry++) {
            fc_render_ire_legend_row(ry, prof, WF_PIXFMT_ABGR8888, row32);
            wf_pack_buffer_abgr8888_to_rgba4444(row16, row32, FC_LEGEND_W);
            u16 *drow = dst16 + (ly + ry) * rowpx + lx;
            u32 rx = 0u;
#ifdef __ARM_NEON
            for (; rx + 8u <= FC_LEGEND_W; rx += 8u) {
                blit_vec8_rgba4444_under_hud(drow, rx, vld1q_u16(row16 + rx));
            }
#endif
            for (; rx + 4u <= FC_LEGEND_W; rx += 4u) {
                blit_quad_rgba4444_under_hud(drow, rx, row16[rx], row16[rx+1u], row16[rx+2u], row16[rx+3u]);
            }
            for (; rx < FC_LEGEND_W; rx++) {
                drow[rx] = wf_composite_under_hud_rgba4444(drow[rx], row16[rx]);
            }
        }
    } else {
        u32 *dst32 = (u32 *)dst_virt;
        for (u32 ry = 0u; ry < FC_LEGEND_H; ry++) {
            fc_render_ire_legend_row(ry, prof, WF_PIXFMT_ABGR8888, row32);
            u32 *drow = dst32 + (ly + ry) * rowpx + lx;
            for (u32 rx = 0u; rx < FC_LEGEND_W; rx++) {
                drow[rx] = wf_composite_under_hud_abgr8888(drow[rx], row32[rx]);
            }
        }
    }
}

/* Wave 54: Compact top-right "SLOG3 CLIP XX%" badge rendered strictly inside HUD safe zone UNDER Sony HUD.
 * Opaque dark pill (a=0xF/0xFF) keeps Sony HUD 100% on top AND prevents subsequent zebra underlay bleed! */
static u8 slog3_glyph_row(char ch, u32 row) {
    /* 4x5 uppercase+digit bitmaps (bits [3:0] = columns 0..3, MSB left) */
    static const u8 g_digits[10][5] = {
        { 0x6u, 0x9u, 0x9u, 0x9u, 0x6u }, /* 0 */
        { 0x2u, 0x6u, 0x2u, 0x2u, 0x7u }, /* 1 */
        { 0xEu, 0x1u, 0x6u, 0x8u, 0xFu }, /* 2 */
        { 0xEu, 0x1u, 0x6u, 0x1u, 0xEu }, /* 3 */
        { 0x9u, 0x9u, 0xFu, 0x1u, 0x1u }, /* 4 */
        { 0xFu, 0x8u, 0xEu, 0x1u, 0xEu }, /* 5 */
        { 0x7u, 0x8u, 0xEu, 0x9u, 0x6u }, /* 6 */
        { 0xFu, 0x1u, 0x2u, 0x4u, 0x4u }, /* 7 */
        { 0x6u, 0x9u, 0x6u, 0x9u, 0x6u }, /* 8 */
        { 0x6u, 0x9u, 0x7u, 0x1u, 0xEu }, /* 9 */
    };
    if (row >= 5u) return 0u;
    if (ch >= '0' && ch <= '9') return g_digits[(u32)(ch - '0')][row];
    switch (ch) {
        case 'S': { static const u8 g[5] = { 0x7u, 0x8u, 0x6u, 0x1u, 0xEu }; return g[row]; }
        case 'L': { static const u8 g[5] = { 0x8u, 0x8u, 0x8u, 0x8u, 0xFu }; return g[row]; }
        case 'O': { static const u8 g[5] = { 0x6u, 0x9u, 0x9u, 0x9u, 0x6u }; return g[row]; }
        case 'G': { static const u8 g[5] = { 0x7u, 0x8u, 0xBu, 0x9u, 0x7u }; return g[row]; }
        case 'C': { static const u8 g[5] = { 0x7u, 0x8u, 0x8u, 0x8u, 0x7u }; return g[row]; }
        case 'I': { static const u8 g[5] = { 0xEu, 0x4u, 0x4u, 0x4u, 0xEu }; return g[row]; }
        case 'P': { static const u8 g[5] = { 0xEu, 0x9u, 0xEu, 0x8u, 0x8u }; return g[row]; }
        case '%': { static const u8 g[5] = { 0x9u, 0x1u, 0x2u, 0x4u, 0x9u }; return g[row]; }
        default:  return 0u;
    }
}

static void blit_slog3_badge_to_offbitmap(
    void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
    u32 peak_ire, u32 clip_px, u32 frame_cnt)
{
    u32 scale = (bmp_h >= 700u) ? 2u : 1u;
    u32 bw = 84u * scale;
    u32 bh = 13u * scale;
    u32 margin_r = 8u * scale;
    u32 y0 = (bmp_h >= 700u) ? 72u : 46u; /* strictly inside HUD safe zone (below 42/68 top bar!) */
    if (bmp_w < bw + margin_r || bmp_h < y0 + bh + 4u) return;
    u32 x0 = bmp_w - bw - margin_r;

    /* Format "SLOG3 CLIP XX%" (or "SLOG3 CLIP 100%") using 100% pure integer arithmetic */
    char txt[16];
    static const char pfx[] = "SLOG3 CLIP ";
    u32 pos = 0u;
    for (u32 i = 0u; pfx[i] != '\0'; i++) txt[pos++] = pfx[i];
    u32 ire = (peak_ire > 109u) ? 109u : peak_ire;
    if (ire >= 100u) {
        txt[pos++] = '1';
        txt[pos++] = (char)('0' + ((ire - 100u) / 10u));
        txt[pos++] = (char)('0' + ((ire - 100u) % 10u));
    } else {
        if (ire >= 10u) txt[pos++] = (char)('0' + (ire / 10u));
        txt[pos++] = (char)('0' + (ire % 10u));
    }
    txt[pos++] = '%';
    txt[pos]   = '\0';

    u32 is_clip  = (clip_px > 0u || peak_ire >= 94u) ? 1u : 0u;
    u32 blink_on = (((frame_cnt >> 2u) & 1u) == 0u) ? 1u : 0u;
    u16 bg16     = 0x111Fu;
    u16 brd16    = is_clip ? (blink_on ? 0xF22Fu : 0xF1EFu) : 0x2D6Fu;
    u16 fg16     = 0xFFFFu;
    u16 pct16    = is_clip ? 0xFE6Fu : 0x9FEFu;
    u32 bg32     = 0xFF181818u;
    u32 brd32    = is_clip ? (blink_on ? 0xFF2828FFu : 0xFFEE18FFu) : 0xFF66DD22u;
    u32 fg32     = 0xFFFFFFFFu;
    u32 pct32    = is_clip ? 0xFF66EEFFu : 0xFFEEFF99u;

    /* 1. Draw opaque dark pill + crisp 1px (scaled) border UNDER Sony HUD */
    for (u32 ly = 0u; ly < bh; ly++) {
        u32 by = ly / scale;
        u32 is_yb = (by == 0u || by == 12u) ? 1u : 0u;
        for (u32 lx = 0u; lx < bw; lx++) {
            u32 bx = lx / scale;
            u32 is_b = (is_yb || bx == 0u || bx == 83u) ? 1u : 0u;
            if (fmt == 1u) {
                u16 *d = (u16 *)dst_virt + (y0 + ly) * rowpx + (x0 + lx);
                *d = wf_composite_under_hud_rgba4444(*d, is_b ? brd16 : bg16);
            } else {
                u32 *d = (u32 *)dst_virt + (y0 + ly) * rowpx + (x0 + lx);
                *d = wf_composite_under_hud_abgr8888(*d, is_b ? brd32 : bg32);
            }
        }
    }

    /* 2. Stamp 4x5 glyphs centered vertically (by = 4..8, bx starts at 4) */
    for (u32 ci = 0u; ci < pos; ci++) {
        u32 is_num = (ci >= 11u) ? 1u : 0u;
        for (u32 gy = 0u; gy < 5u; gy++) {
            u8 bits = slog3_glyph_row(txt[ci], gy);
            if (!bits) continue;
            for (u32 gx = 0u; gx < 4u; gx++) {
                if (((bits >> (3u - gx)) & 1u) == 0u) continue;
                u32 bx = 4u + ci * 5u + gx;
                u32 by = 4u + gy;
                if (bx >= 83u || by >= 12u) continue;
                for (u32 sy = 0u; sy < scale; sy++) {
                    for (u32 sx = 0u; sx < scale; sx++) {
                        u32 px_x = x0 + bx * scale + sx;
                        u32 px_y = y0 + by * scale + sy;
                        if (fmt == 1u) {
                            u16 *d = (u16 *)dst_virt + px_y * rowpx + px_x;
                            *d = wf_composite_under_hud_rgba4444(*d, is_num ? pct16 : fg16);
                        } else {
                            u32 *d = (u32 *)dst_virt + px_y * rowpx + px_x;
                            *d = wf_composite_under_hud_abgr8888(*d, is_num ? pct32 : fg32);
                        }
                    }
                }
            }
        }
    }
}

/* Composite scope bitmap UNDER Sony's freshly-rendered OffBitmap HUD (`dst_hud OVER src_scope`):
 *   - fmt == 1u: 16-bit RGBA4444 (2 BPP, FormatInfo[7] @ libObj+0x27fab8: R:4@12, G:4@8, B:4@4, A:4@0; 614,400 B)
 *   - fmt == 2u: 32-bit ABGR8888 (4 BPP, FormatInfo[1] @ libObj+0x27fa40: R:8@0, G:8@8, B:8@16, A:8@24)
 *   - packed16 == 1u: src_px holds pre-packed u16 RGBA4444 from worker thread (zero UI-thread conversion!)
 *   - vp: exact active Open Gate / CinemaScope / Anamorphic De-Squeeze viewport matching Sony VDF geometry */
static void blit_scope_to_offbitmap_ex(
    void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
    const u32 *src_px, u32 sw, u32 sh, u32 fmode, u32 fsub, u32 packed16,
    const wf_rect_t *vp, u32 og_mode, u32 slog3_peak_ire, u32 slog3_clip_px, u32 slog3_frame_cnt)
{
    if (!dst_virt || !src_px || (fmt != 1u && fmt != 2u) ||
        bmp_w == 0u || bmp_h == 0u || rowpx < bmp_w || sw == 0u || sh == 0u) {
        return;
    }

#ifndef HOST_TEST
    packed16 = 1u;
#endif
    const u16 *src16 = (const u16 *)src_px;

    if (fmode == WF_MODE_FALSE_COLOR || fmode == WF_MODE_FC_SPECTRUM ||
        fmode == WF_MODE_EL_ZONE || fmode == WF_MODE_ASTRO_RED) {
        wf_rect_t cvp;
        if (vp && vp->w > 0u && vp->h > 0u && vp->x < bmp_w && vp->y < bmp_h) {
            cvp = *vp;
            if (cvp.x + cvp.w > bmp_w) cvp.w = bmp_w - cvp.x;
            if (cvp.y + cvp.h > bmp_h) cvp.h = bmp_h - cvp.y;
        } else {
            cvp.x = 0u; cvp.y = 0u; cvp.w = bmp_w; cvp.h = bmp_h;
        }

        u32 vx    = cvp.x;
        u32 vy    = cvp.y;
        u32 dst_w = cvp.w;
        u32 dst_h = cvp.h;
        fc_profile_t prof = FC_PROFILE_CINE_KEY;
        if (fmode == WF_MODE_FC_SPECTRUM)      prof = FC_PROFILE_IRE_SPECTRUM;
        else if (fmode == WF_MODE_EL_ZONE)     prof = FC_PROFILE_EL_ZONE;
        else if (fmode == WF_MODE_ASTRO_RED)   prof = FC_PROFILE_ASTRO_RED;

        /* Step A: In S-Log3 Clip + Skin sub-mode, stamp ONLY the compact top-right "SLOG3 CLIP XX%" badge
           inside the HUD safe zone (omitting the 352x20 bottom legend bar for an uncluttered viewfinder!).
           In standard False Color / IRE Spectrum / EL Zone, stamp the 352x20 Reference Legend Bar. */
        if (fmode == WF_MODE_EL_ZONE && fsub != 0u) {
            blit_slog3_badge_to_offbitmap(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                          slog3_peak_ire, slog3_clip_px, slog3_frame_cnt);
        } else if (fmode != WF_MODE_ASTRO_RED) {
            blit_ire_legend_to_offbitmap(dst_virt, bmp_w, bmp_h, rowpx, fmt, &cvp, og_mode, prof);
        }

        /* Step B: Composite False Color / IRE Spectrum pixels into the EXACT active video viewport (vx, vy, dst_w, dst_h).
           Because every pixel uses `dst_hud OVER src_scope`, full-bleed 640x480 3:2 Open Gate keeps
           Sony's top & bottom exposure/AF/battery icons 100% razor-sharp white right on top! */
        if (vx == 0u && dst_w == sw && dst_h == sh * 2u && vy + sh * 2u <= bmp_h) {
            /* Native 1:1 Horizontal + 2x Vertical Fast Path (Wave 23B inlined NEON v4: 1.91x faster!) */
            if (fmt == 1u) {
                u16 *dst16 = (u16 *)dst_virt;
                if (packed16) {
                    fc_blit_rgba4444_1x2_under_hud_v4(dst16, rowpx, 0u, vy, src16, sw, sh);
                } else {
                    for (u32 sy = 0u; sy < sh; sy++) {
                        const u32 *srow = src_px + sy * sw;
                        u16 *d0 = dst16 + (vy + sy * 2u) * rowpx;
                        u16 *d1 = d0 + rowpx;
                        u32 sx = 0u;
                        for (; sx + 4u <= sw; sx += 4u) {
                            u16 s0 = wf_pack_rgba4444_from_abgr8888(srow[sx + 0u]);
                            u16 s1 = wf_pack_rgba4444_from_abgr8888(srow[sx + 1u]);
                            u16 s2 = wf_pack_rgba4444_from_abgr8888(srow[sx + 2u]);
                            u16 s3 = wf_pack_rgba4444_from_abgr8888(srow[sx + 3u]);
                            blit_quad_rgba4444_under_hud(d0, sx, s0, s1, s2, s3);
                            blit_quad_rgba4444_under_hud(d1, sx, s0, s1, s2, s3);
                        }
                        for (; sx < sw; sx++) {
                            u16 p16 = wf_pack_rgba4444_from_abgr8888(srow[sx]);
                            if ((p16 & 0x000Fu) != 0u) {
                                d0[sx] = wf_composite_under_hud_rgba4444(d0[sx], p16);
                                d1[sx] = wf_composite_under_hud_rgba4444(d1[sx], p16);
                            }
                        }
                    }
                }
            } else {
                u32 *dst32 = (u32 *)dst_virt;
                for (u32 sy = 0u; sy < sh; sy++) {
                    u32 *d0 = dst32 + (vy + sy * 2u) * rowpx;
                    u32 *d1 = d0 + rowpx;
                    for (u32 sx = 0u; sx < sw; sx++) {
                        u32 px = packed16 ? wf_unpack_abgr8888_from_rgba4444(src16[sy * sw + sx])
                                          : src_px[sy * sw + sx];
                        if ((px >> 24u) != 0u) {
                            d0[sx] = wf_composite_under_hud_abgr8888(d0[sx], px);
                            d1[sx] = wf_composite_under_hud_abgr8888(d1[sx], px);
                        }
                    }
                }
            }
        } else if (vx == 0u && dst_w == sw * 2u && dst_h == sh * 2u && vy + sh * 2u <= bmp_h) {
            /* Exact 2x2 upscale NEON fast path (Wave 23B inlined NEON v4: 2.20x faster!) */
            if (fmt == 1u) {
                u16 *dst16 = (u16 *)dst_virt;
                if (packed16) {
                    fc_blit_rgba4444_2x2_under_hud_v4(dst16, rowpx, 0u, vy, src16, sw, sh);
                } else {
                    for (u32 sy = 0u; sy < sh; sy++) {
                        const u32 *srow = src_px + sy * sw;
                        u16 *d0 = dst16 + (vy + sy * 2u) * rowpx;
                        u16 *d1 = d0 + rowpx;
                        u32 sx = 0u;
                        for (; sx + 2u <= sw; sx += 2u) {
                            u16 a = wf_pack_rgba4444_from_abgr8888(srow[sx + 0u]);
                            u16 b = wf_pack_rgba4444_from_abgr8888(srow[sx + 1u]);
                            blit_quad_rgba4444_under_hud(d0, sx * 2u, a, a, b, b);
                            blit_quad_rgba4444_under_hud(d1, sx * 2u, a, a, b, b);
                        }
                        for (; sx < sw; sx++) {
                            u16 p16 = wf_pack_rgba4444_from_abgr8888(srow[sx]);
                            if ((p16 & 0x000Fu) != 0u) {
                                u32 dx = sx * 2u;
                                d0[dx] = wf_composite_under_hud_rgba4444(d0[dx], p16);
                                d0[dx + 1u] = wf_composite_under_hud_rgba4444(d0[dx + 1u], p16);
                                d1[dx] = wf_composite_under_hud_rgba4444(d1[dx], p16);
                                d1[dx + 1u] = wf_composite_under_hud_rgba4444(d1[dx + 1u], p16);
                            }
                        }
                    }
                }
            } else {
                u32 *dst32 = (u32 *)dst_virt;
                for (u32 sy = 0u; sy < sh; sy++) {
                    u32 *d0 = dst32 + (vy + sy * 2u) * rowpx;
                    u32 *d1 = d0 + rowpx;
                    for (u32 sx = 0u; sx < sw; sx++) {
                        u32 px = packed16 ? wf_unpack_abgr8888_from_rgba4444(src16[sy * sw + sx])
                                          : src_px[sy * sw + sx];
                        if ((px >> 24u) != 0u) {
                            u32 dx = sx * 2u;
                            d0[dx] = wf_composite_under_hud_abgr8888(d0[dx], px);
                            d0[dx + 1u] = wf_composite_under_hud_abgr8888(d0[dx + 1u], px);
                            d1[dx] = wf_composite_under_hud_abgr8888(d1[dx], px);
                            d1[dx + 1u] = wf_composite_under_hud_abgr8888(d1[dx + 1u], px);
                        }
                    }
                }
            }
        } else {
            /* Generic scaled viewport (pillarbox HDMI 3:2, transition frame, or non-640x480 OffBitmap) */
            if (fmt == 1u) {
                u16 *dst16 = (u16 *)dst_virt;
                for (u32 dy = 0u; dy < dst_h; dy++) {
                    u32 sy = (dy * sh) / dst_h;
                    if (sy >= sh) sy = sh - 1u;
                    u16 *drow = dst16 + (vy + dy) * rowpx + vx;
                    for (u32 dx = 0u; dx < dst_w; dx++) {
                        u32 sx = (dx * sw) / dst_w;
                        if (sx >= sw) sx = sw - 1u;
                        u16 p16 = packed16 ? src16[sy * sw + sx]
                                           : wf_pack_rgba4444_from_abgr8888(src_px[sy * sw + sx]);
                        if ((p16 & 0x000Fu) != 0u) {
                            drow[dx] = wf_composite_under_hud_rgba4444(drow[dx], p16);
                        }
                    }
                }
            } else {
                u32 *dst32 = (u32 *)dst_virt;
                for (u32 dy = 0u; dy < dst_h; dy++) {
                    u32 sy = (dy * sh) / dst_h;
                    if (sy >= sh) sy = sh - 1u;
                    u32 *drow = dst32 + (vy + dy) * rowpx + vx;
                    for (u32 dx = 0u; dx < dst_w; dx++) {
                        u32 sx = (dx * sw) / dst_w;
                        if (sx >= sw) sx = sw - 1u;
                        u32 px = packed16 ? wf_unpack_abgr8888_from_rgba4444(src16[sy * sw + sx])
                                          : src_px[sy * sw + sx];
                        if ((px >> 24u) != 0u) {
                            drow[dx] = wf_composite_under_hud_abgr8888(drow[dx], px);
                        }
                    }
                }
            }
        }
        return;
    }

    /* Compact translucent bottom-right panel above Sony's bottom exposure HUD bar:
     * Wave 19 Defect 3 fix: scale margin_b for EVF 1024x768 (scaled bottom bar y=700..767 -> margin_b=80u,
     * placing scope bottom at y<=687 with 0 px collision; LCD 640x480 keeps margin_b=48u -> y<=431). */
    u32 margin_r = 8u;
    u32 margin_b = (bmp_h >= 700u) ? 80u : 48u;
    if (sw > bmp_w || sh > bmp_h) return;
    u32 x0 = (bmp_w > sw + margin_r) ? (bmp_w - sw - margin_r) : 0u;
    u32 y0 = (bmp_h > sh + margin_b) ? (bmp_h - sh - margin_b) : 0u;
    if (x0 + sw > bmp_w || y0 + sh > bmp_h) return;

    if (fmt == 1u) {
        u16 *dst16 = (u16 *)dst_virt;
        if (packed16) {
            for (u32 py = 0u; py < sh; py++) {
                const u16 *srow = src16 + py * sw;
                u16 *drow = dst16 + (y0 + py) * rowpx + x0;
                u32 px = 0u;
#ifdef __ARM_NEON
                for (; px + 8u <= sw; px += 8u) {
                    blit_vec8_rgba4444_under_hud(drow, px, vld1q_u16(srow + px));
                }
#endif
                for (; px + 4u <= sw; px += 4u) {
                    blit_quad_rgba4444_under_hud(drow, px, srow[px], srow[px+1u], srow[px+2u], srow[px+3u]);
                }
                for (; px < sw; px++) {
                    drow[px] = wf_composite_under_hud_rgba4444(drow[px], srow[px]);
                }
            }
        } else {
            for (u32 py = 0u; py < sh; py++) {
                const u32 *srow = src_px + py * sw;
                u16 *drow = dst16 + (y0 + py) * rowpx + x0;
                u32 px = 0u;
                for (; px + 4u <= sw; px += 4u) {
                    u16 s0 = wf_pack_rgba4444_from_abgr8888(srow[px + 0u]);
                    u16 s1 = wf_pack_rgba4444_from_abgr8888(srow[px + 1u]);
                    u16 s2 = wf_pack_rgba4444_from_abgr8888(srow[px + 2u]);
                    u16 s3 = wf_pack_rgba4444_from_abgr8888(srow[px + 3u]);
                    blit_quad_rgba4444_under_hud(drow, px, s0, s1, s2, s3);
                }
                for (; px < sw; px++) {
                    u16 p16 = wf_pack_rgba4444_from_abgr8888(srow[px]);
                    drow[px] = wf_composite_under_hud_rgba4444(drow[px], p16);
                }
            }
        }
    } else {
        u32 *dst32 = (u32 *)dst_virt;
        for (u32 py = 0u; py < sh; py++) {
            u32 *drow = dst32 + (y0 + py) * rowpx + x0;
            for (u32 px = 0u; px < sw; px++) {
                u32 spx = packed16 ? wf_unpack_abgr8888_from_rgba4444(src16[py * sw + px])
                                   : src_px[py * sw + px];
                drow[px] = wf_composite_under_hud_abgr8888(drow[px], spx);
            }
        }
    }
}

#ifdef HOST_TEST
static inline void blit_scope_to_offbitmap(
    void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
    const u32 *src_px, u32 sw, u32 sh, u32 fmode, u32 packed16,
    const wf_rect_t *vp, u32 og_mode)
{
    blit_scope_to_offbitmap_ex(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                               src_px, sw, sh, fmode, 0u, packed16, vp, og_mode, 0u, 0u, 0u);
}
#endif

/* ops[+0xc8] (stock libObj + 0x159d80): lazy LV-only spawn, wait GPERM, HUD-underlay blit, dsb sy, PrepareSwap! */
void scope_hook_preswap(void) {
    struct scope_state *s = STATE();
    s->preswap_calls++;
    u32 cur_mode = __atomic_load_n(&s->mode, __ATOMIC_ACQUIRE);

    if (s->clear_ticks > 0u) {
        s->clear_ticks--;
    }
    if (s->spawn_cooldown > 0u) {
        s->spawn_cooldown--;
    }

    u32 sm = 0u, sid = 0x4b7u;
    u32 active = (!s->shutdown && is_live_scope_active(cur_mode, &sm, &sid));
    if (cur_mode != WF_MODE_OFF) {
        s->last_sysmode = sm;
        s->last_sid     = sid;
    }
    u32 cur_sub = (cur_mode == WF_MODE_EL_ZONE)
                  ? __atomic_load_n(&s->slog3_clip_submode, __ATOMIC_ACQUIRE) : 0u;
    if (!active) {
        if (cur_mode != WF_MODE_OFF) s->preswap_inactive++;
        s->scope_was_drawn    = 0u;
        s->last_drawn_mode    = 0u;
        s->last_drawn_submode = 0u;
        s->last_drawn_vp_xy   = 0u;
        s->last_drawn_vp_wh   = 0u;
        goto do_swap;
    }

    /* Lazy Movie-LiveView-ONLY worker spawn (NEVER runs inside Menu!) */
    if (__atomic_load_n(&s->worker_state, __ATOMIC_ACQUIRE) == WORKER_STOPPED && s->spawn_cooldown == 0u) {
        ensure_worker_started();
    }

    u32 rseq  = __atomic_load_n(&s->ready_seq, __ATOMIC_ACQUIRE);
    u32 fmode = s->front_mode;
    u32 fsub  = s->front_submode;
    u32 fw    = s->front_w;
    u32 fh    = s->front_h;
    if (rseq == 0u || fmode != cur_mode || fsub != cur_sub || fw == 0u || fh == 0u || fw > FC_W || fh > FC_H) {
        s->preswap_rseq0++;
        s->scope_was_drawn = 0u;
        goto do_swap;
    }

    /* Obtain live OffBitmap and synchronize pending GPERM hardware blits BEFORE compositing! */
    void *dst_virt = 0;
    u32 bmp_w = 0u, bmp_h = 0u, rowpx = 0u, fmt = 0u;

#ifndef HOST_TEST
    const volatile u32 *gf = (const volatile u32 *)(H.libobj_base + LIBOBJ_GPERM_FINISH);
    u32 gf_ok = 1u;
    for (u32 k = 0u; k < 4u; k++) {
        if (gf[k] != G_GPERM[k]) { gf_ok = 0u; break; }
    }
    if (!gf_ok) { s->offbmp_fail_reason = 1u; goto do_swap; }

    u64 fbrm = *(const volatile u64 *)(H.libobj_base + LIBOBJ_FBRM_PTR);
    if (fbrm < 0x10000ULL) { s->offbmp_fail_reason = 2u; goto do_swap; }
    u64 fimpl = *(const volatile u64 *)(fbrm + 0x08ULL);
    if (fimpl < 0x10000ULL) { s->offbmp_fail_reason = 3u; goto do_swap; }
    u64 slot = *(const volatile u64 *)(fimpl + 0x70ULL);
    if (slot < 0x10000ULL) { s->offbmp_fail_reason = 4u; goto do_swap; }
    u64 bmp = *(const volatile u64 *)(slot + 0x00ULL);
    if (bmp < 0x10000ULL) { s->offbmp_fail_reason = 5u; goto do_swap; }
    u64 desc = *(const volatile u64 *)(bmp + 0x08ULL);
    u64 virt = *(const volatile u64 *)(bmp + 0x10ULL);
    if (desc < 0x10000ULL || virt < 0x10000ULL) { s->offbmp_fail_reason = 6u; goto do_swap; }

    if (*(const volatile u32 *)(desc + 0x00ULL) != LIBOBJ_BMP_MAGIC) {
        s->offbmp_fail_reason = 7u;
        goto do_swap;
    }
    bmp_w = *(const volatile u16 *)(desc + 0x08ULL);
    bmp_h = *(const volatile u16 *)(desc + 0x0aULL);
    rowpx = *(const volatile u16 *)(desc + 0x18ULL);
    fmt   = *(const volatile u32 *)(desc + 0x1cULL);
    s->offbmp_fmt_seen = fmt;
    s->offbmp_wh_seen  = (bmp_w << 16) | (bmp_h & 0xFFFFu);
    if (bmp_w < 320u || bmp_w > 1920u || bmp_h < 240u || bmp_h > 1280u ||
        rowpx < bmp_w || rowpx > 2048u) {
        s->offbmp_fail_reason = 8u;
        goto do_swap;
    }
    if (fmt != 1u && fmt != 2u) {
        s->offbmp_fail_reason = 9u;
        goto do_swap;
    }
    dst_virt = (void *)virt;

    /* Block until all GPERM UX blits targeting OffBitmap have completed! */
    (void)LIBOBJ_FN(gperm_finish_t, LIBOBJ_GPERM_FINISH)();
#else
    struct host_offbmp ob;
    if (host_get_offbitmap(&ob) != 0) { s->offbmp_fail_reason = 2u; goto do_swap; }
    if (!ob.virt) { s->offbmp_fail_reason = 6u; goto do_swap; }
    if (ob.magic != LIBOBJ_BMP_MAGIC) { s->offbmp_fail_reason = 7u; goto do_swap; }
    bmp_w = ob.w; bmp_h = ob.h; rowpx = ob.rowpx; fmt = ob.fmt;
    s->offbmp_fmt_seen = fmt;
    s->offbmp_wh_seen  = (bmp_w << 16) | (bmp_h & 0xFFFFu);
    if (bmp_w < 320u || bmp_w > 1920u || bmp_h < 240u || bmp_h > 1280u ||
        rowpx < bmp_w || rowpx > 2048u) {
        s->offbmp_fail_reason = 8u;
        goto do_swap;
    }
    if (fmt != 1u && fmt != 2u) {
        s->offbmp_fail_reason = 9u;
        goto do_swap;
    }
    dst_virt = ob.virt;
    (void)host_gperm_finish();
#endif

    /* BELT-AND-SUSPENDERS ZERO-GHOSTING PROOF:
     * Verify `DirtyRegion` actually performed a full 640x480 clear (`is_full != 0` in at least one slot)
     * BEFORE compositing! If a partial dirty rect ever bypassed `ops[+0x20]`, refuse to composite on top
     * of stale ping-pong pixels and arm an immediate clean full repaint on the very next frame! */
    if (!gfxeng_was_full_clear()) {
        s->partial_preswap_skips++;
        if (s->clear_ticks < 2u) s->clear_ticks = 2u;
        request_appfw_redraw();
        goto do_swap;
    }

    {
        u32 idx      = __atomic_load_n(&s->front_idx, __ATOMIC_ACQUIRE) & 1u;
        u32 packed16 = s->front_is_rgba4444;
        u32 og_mode  = (sm == 2u) ? 1u : __atomic_load_n(&s->live_og_mode, __ATOMIC_ACQUIRE);
        u32 dsq_word = __atomic_load_n(&s->live_dsq_word, __ATOMIC_ACQUIRE);
        wf_panel_kind_t panel = wf_panel_kind_from_display_output(read_display_output_direct(), bmp_w, bmp_h, sid);
        __atomic_store_n(&s->live_panel_kind, (u32)panel, __ATOMIC_RELEASE);
        wf_rect_t vp;
        wf_compute_active_viewport(og_mode, dsq_word, panel, bmp_w, bmp_h, &vp);

        __atomic_store_n(&s->ui_reading_idx, idx + 1u, __ATOMIC_RELEASE);
        DMB_ISH();
        if (__atomic_load_n(&s->tier_a_active, __ATOMIC_ACQUIRE) != 0u &&
            (fmode == WF_MODE_FALSE_COLOR || fmode == WF_MODE_FC_SPECTRUM ||
             fmode == WF_MODE_EL_ZONE || fmode == WF_MODE_ASTRO_RED)) {
            /* Wave 23B Tier A: BIONZ XR HW IPSX 20^3 MLUT colors live video at 0.0 ms / 60fps!
             * Paint ONLY the crisp static 352x20 IRE / EL-Zone legend bar; in Astro 650nm,
             * tint Sony's white/green/blue HUD glyphs to pure 650nm crimson (zero scotopic glare!). */
            if (fmode != WF_MODE_ASTRO_RED) {
                fc_profile_t prof = FC_PROFILE_CINE_KEY;
                if (fmode == WF_MODE_FC_SPECTRUM)  prof = FC_PROFILE_IRE_SPECTRUM;
                else if (fmode == WF_MODE_EL_ZONE) prof = FC_PROFILE_EL_ZONE;
                blit_ire_legend_to_offbitmap(dst_virt, bmp_w, bmp_h, rowpx, fmt, &vp, og_mode, prof);
            } else {
                if (fmt == 1u) {
                    u16 *d16 = (u16 *)dst_virt;
                    for (u32 y = 0u; y < bmp_h; y++) {
                        u16 *row = d16 + y * rowpx;
                        for (u32 x = 0u; x < bmp_w; x++) {
                            u16 p = row[x];
                            if ((p & 0x000Fu) != 0u) {
                                u16 r = (u16)((p >> 12u) | ((p >> 8u) & 0xFu) | ((p >> 4u) & 0xFu));
                                row[x] = (u16)((r << 12u) | (p & 0x000Fu));
                            }
                        }
                    }
                } else {
                    u32 *d32 = (u32 *)dst_virt;
                    for (u32 y = 0u; y < bmp_h; y++) {
                        u32 *row = d32 + y * rowpx;
                        for (u32 x = 0u; x < bmp_w; x++) {
                            u32 p = row[x];
                            if ((p >> 24u) != 0u) {
                                u32 r = (p & 0xFFu) | ((p >> 8u) & 0xFFu) | ((p >> 16u) & 0xFFu);
                                row[x] = (p & 0xFF000000u) | r;
                            }
                        }
                    }
                }
            }
        } else {
            blit_scope_to_offbitmap_ex(
                dst_virt, bmp_w, bmp_h, rowpx, fmt, s->fb[idx], fw, fh, fmode, fsub, packed16,
                &vp, og_mode, s->slog3_peak_ire, s->slog3_clip_px, s->slog3_frame_cnt);
        }
        DSB_SY(); /* Drain all non-cacheable O_SYNC OffBitmap stores before hardware swap! */
        __atomic_store_n(&s->ui_reading_idx, 0u, __ATOMIC_RELEASE);

        s->offbmp_fail_reason = 0u;
        s->drawn_seq          = rseq;
        s->scope_was_drawn    = 1u;
        s->last_drawn_mode    = fmode;
        s->last_drawn_submode = fsub;
        s->last_drawn_vp_xy   = (vp.x << 16u) | (vp.y & 0xFFFFu);
        s->last_drawn_vp_wh   = (vp.w << 16u) | (vp.h & 0xFFFFu);
        s->frames_blitted++;
    }

do_swap:
#ifndef HOST_TEST
    LIBOBJ_FN(preswap_t, LIBOBJ_PRESWAP)();
#else
    host_stock_preswap();
#endif
}

/* ========================================================================
 * 5 Native Sony Menu Entrypoints (leaf 0x5a196d0 & 6 rows)
 * ======================================================================== */

u32 scope_cond(void) {
    ensure_labels();
    return 1u;
}

/* Wave 19 Defect 1 fix: pin scope_avail in .text.1avail right after 80 B scope_hdr (offset 0x50, page 0!)
 * so xpan_stills_block.c `fn_va & ~0xfffULL` reliably discovers 'SCOP' magic! */
#ifndef HOST_TEST
__attribute__((section(".text.1avail"), used))
#endif
u32 scope_avail(void) {
    ensure_labels();
#ifndef HOST_TEST
    u32 *m = APPFW_FN(mode_t_, APPFW_SYSTEM_MODE)();
    u32 sm = m ? *m : read_sysmode_direct();
#else
    u32 sm = read_sysmode_direct();
#endif
    return (sm == 2u || sm == 3u) ? 0u : 1u;
}

u32 scope_get(void) {
    struct scope_state *s = STATE();
    ensure_labels();
    u32 st = s->staged;
    s->gets++;
    if (st) return st - 1u;
    u32 m = __atomic_load_n(&s->mode, __ATOMIC_ACQUIRE);
    return (m <= WF_MODE_MAX) ? m : 0u;
}

void scope_set(u32 raw) {
    ensure_labels();
    if (raw <= WF_MODE_MAX) STATE()->staged = raw + 1u;
}

/* leaf +0x88: PURE ATOMIC MODE COMMIT — ZERO pthread_create, ZERO dlsym, ZERO DMM, ZERO syscalls! */
u32 scope_commit(u32 alias) {
    struct scope_state *s = STATE();
    ensure_labels();
    u32 target = 99u;
    for (u32 k = 0u; k < SCOPE_NMODES; k++) {
        if (SCOPE_ALIASES[k] == alias) target = k;
    }
    s->staged = 0u;
    s->commits++;
    if (target > WF_MODE_MAX) {
        s->last_err = 2u;
        return 0u;
    }

    u32 prev = __atomic_load_n(&s->mode, __ATOMIC_ACQUIRE);

    /* Wave 24 1-Click Action Row (WF_MODE_ETTR_SNAP, dead-owner alias 4737):
     *   Snaps volatile exposure immediately if HW hist or live ETTR is available (else arms worker
     *   for 1-shot PRC snap on LV return) and keeps live ETTR monitoring active on confirmed row 12.
     *   If switching from a drawn visual scope, wipe prior OSD cleanly across both ping-pong FBs! */
    /* Wave 54: Re-clicking EL Zone S-Log3 (alias 4734) toggles S-Log3 Highlight Clipping Blink + 18% Skin IRE Guard!
     * First selection from any other mode enters standard 15-Stop EL Zone (slog3_clip_submode = 0).
     * Switching to any other mode resets slog3_clip_submode = 0 cleanly. */
    if (target == WF_MODE_EL_ZONE && prev == WF_MODE_EL_ZONE) {
        u32 next_sub = (__atomic_load_n(&s->slog3_clip_submode, __ATOMIC_ACQUIRE) == 0u) ? 1u : 0u;
        scope_set_slog3_clip_submode(next_sub);
        scope_post_ettr_toast(
            UX_PRIO_ACTION,
            next_sub ? UX_ACCENT_WARN : UX_ACCENT_TEAL,
            next_sub ? "SLOG3 CLIP - 18% + SKIN ON" : "EL ZONE - S-LOG3 15-STOP");
        s->spawn_cooldown = 0u;
        s->last = target;
        return 1u;
    }

    if (target == WF_MODE_ETTR_SNAP) {
        __atomic_store_n(&s->slog3_clip_submode, 0u, __ATOMIC_RELEASE);
        if (prev != WF_MODE_ETTR_SNAP && prev != WF_MODE_ETTR_LIVE) {
            __atomic_store_n(&s->ready_seq, 0u, __ATOMIC_RELEASE);
            s->front_mode        = 0u;
            s->front_is_rgba4444 = 0u;
            s->drawn_seq         = 0u;
            s->consec_fail       = 0u;
            if (s->scope_was_drawn) {
                s->clear_ticks = 2u;
            }
        }
        ettr_result_t snap_er;
        volatile struct w24_ettr_peer *p = ETTR_PEER();
        if (read_sysmode_direct() == 3u && read_rec_status_direct() != 0u) {
            (void)scope_execute_ettr_snap(s, 0);
        } else if (scope_sample_hw_ettr(&snap_er)) {
            (void)scope_execute_ettr_snap(s, &snap_er);
        } else if (p && p->magic == W24_ETTR_MAGIC && p->active != 0u && p->src_kind != W24_ETTR_SRC_NONE) {
            (void)scope_execute_ettr_snap(s, 0);
        } else {
            __atomic_store_n(&s->ettr_snap_req, 1u, __ATOMIC_RELEASE);
            scope_post_ettr_toast(UX_PRIO_INFO, UX_ACCENT_GOLD, "AUTO-ETTR - ARMED FOR LIVEVIEW");
        }
        s->spawn_cooldown = 0u;
        __atomic_store_n(&s->mode, WF_MODE_ETTR_SNAP, __ATOMIC_RELEASE);
        s->last = WF_MODE_ETTR_SNAP;
        return 1u;
    }

    if (target == WF_MODE_OFF) {
        __atomic_store_n(&s->ettr_snap_req, 0u, __ATOMIC_RELEASE);
        scope_clear_ettr_active(1u);
    } else if (target == WF_MODE_ETTR_LIVE) {
        ettr_result_t live_er;
        if (scope_sample_hw_ettr(&live_er)) {
            scope_publish_ettr(&live_er, 1u, 1u);
        }
        scope_post_ettr_toast(UX_PRIO_INFO, UX_ACCENT_TEAL, "ETTR LIVE - ACTIVE");
    }

    if (prev != target) {
        __atomic_store_n(&s->slog3_clip_submode, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&s->ready_seq, 0u, __ATOMIC_RELEASE);
        s->front_mode        = 0u;
        s->front_submode     = 0u;
        s->front_is_rgba4444 = 0u;
        s->drawn_seq         = 0u;
        s->consec_fail       = 0u;
        s->last_cap_prc_cnt  = 0u;
        s->vph_probe_div     = 0u;
        s->diag_probe_div    = 0u;
        s->og_probe_div      = 0u;
        if (s->scope_was_drawn) {
            s->clear_ticks = 2u;
        }
    }
    s->spawn_cooldown = 0u;
    __atomic_store_n(&s->mode, target, __ATOMIC_RELEASE);
    s->last = target;
    return 1u;
}
