/*
 * precap_timeshift_block.c — Wave 24 G4: Native CP Pre-Capture Timeshift (`precap_timeshift_c2_v1`)
 *                            Freestanding PIC AArch64 runtime block (Levels 36/37/38, 0 B RX cave, 0 NVRAM)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Drives Sony's live 500-node CP RAM ring (`TimeshiftQueueController` @ 0x01a444f4 / 0x01a45c70)
 * strictly via volatile 64-byte cache-line-aligned `sen_dma_transfer` RMW + `sen_control_cache_cp`:
 *   - Line A: 0x01a53140 (+0x3c = 0x01a5317c timeshift_enable)
 *   - Line B: 0x01a53480 (+0x14 = 0x01a53494 bit 4 queue-route gate; +0x15..+0x17 = 0x01a53495..0x01a53497)
 *   - Line C: 0x00115880 (64 B BOOT RAM shadow register W23_TIMESHIFT_REG, magic 'TSFT')
 *
 * Ver. 2.01 Disassembly-Proven Bitfields (`is_timeshift_capture` @ 0x0b370fa, `TIMESHIFT_SETTING` @ 0x04b51d0, `TimeshiftQueueCfg` @ 0x0b11d4c):
 *   - 0x01a53494: bit 4 (0x10) = master TimeshiftQueue routing gate (`0x00b37108` -> sets `[cap+0xd8f]=1` -> `frame[0x66e8]=2` so S1/AF-ON frames stay in RAM ring instead of saving directly to SD! Bits 0/1/7 stay 0.)
 *   - 0x01a53495: bit 0 (0x01) = enable, bit 4 (0x10) = S1, bit 5 (0x20) = AF-ON, bit 6 (0x40) = S1|AF-ON
 *   - 0x01a53496: 1 = time-window mode (sets [obj+0x18] = dur_10ms * 10 ms; 2000 ticks/ms @ 0x047a376)
 *   - 0x01a53497: duration in 10 ms units (30 = 0.3s, 50 = 0.5s, 100 = 1.0s)
 *
 * Strict Safety: 0 NVRAM, 0 NAND, 0 ADRP, 0 ARMv8.1 LSE, exact stock snapshot & restore on Off & L38 Put-Back.
 */

#ifndef HOST_TEST
typedef unsigned long      u64;
#else
typedef unsigned long long u64;
#endif
typedef unsigned int       u32;
typedef int                i32;
typedef unsigned short     u16;
typedef unsigned char      u8;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_t_)(void);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*ccache_t)(int dir, u64 addr, u32 size);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef void  (*prop_notify_t)(u32 prop_id);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

struct precap_label_slot {
    u32  va_a;
    u32  va_b;
    u32  exp_a;
    u32  exp_b;
    char text[20];
};

#ifndef PRECAP_INLINE_HOST_POOL
#include "precap_timeshift_pool.h"
#endif
#include "ux_toast_bus.h"

#define PRECAP_MAGIC        0x54465354u /* 'TSFT' */
#define PRECAP_NCHOICES     5u

#define CP_LINE_EN_ADDR     0x01A53140UL /* +0x3c = 0x01a5317c */
#define CP_LINE_EN_OFF      0x3Cu
#define CP_LINE_CFG_ADDR    0x01A53480UL /* +0x14 = 0x01a53494, +0x15..+0x17 = 0x01a53495..0x01a53497 */
#define CP_LINE_GATE_OFF    0x14u        /* 0x01a53494: bit 4 (0x10) = is_timeshift_capture gate @ 0x0b370fa */
#define CP_LINE_CFG_OFF     0x15u
#define CP_GATE_BIT_QUEUE   0x10u
#define CP_SHADOW_ADDR      0x00115880UL /* W23_TIMESHIFT_REG (64 B BOOT RAM) */
#define CP_LINE_TSQ0_ADDR   0x01A45C40UL /* +0x3c = 0x01a45c7c TimeshiftQueueController.q_count */
#define CP_LINE_TSQ1_ADDR   0x01A45C80UL /* +0x0c = fsm_state, +0x20 = seq_resets, +0x2c = is_s2_rec */

#define PRECAP_ERR_OK       0u
#define PRECAP_ERR_ALIAS    1u
#define PRECAP_ERR_REC      2u
#define PRECAP_ERR_SENCORE  3u
#define PRECAP_ERR_DMM      4u
#define PRECAP_ERR_DMA_RD   5u
#define PRECAP_ERR_DMA_WR   6u
#define PRECAP_ERR_VERIFY   7u
#define PRECAP_ERR_BUSY     8u

#define PRECAP_DMM_RETRIES  8u
#define PRECAP_DMM_RETRY_NS 15000000L

#define PRECAP_WORKER_STOPPED  0u
#define PRECAP_WORKER_STARTING 1u
#define PRECAP_WORKER_RUNNING  2u
#define PRECAP_POLL_MS         40u
#define PRECAP_HOLD_REFRESH_T  30u /* ~1.2 s refresh while S1 / AF-ON stays held */

/* Verified Ver. 2.01 LiveView shooting screen IDs (LCD 3:2 + EVF 4:3; excludes Menu/Fn/Playback) */
#define PRECAP_LCD_SID_MASK    0x00805A2Du
#define PRECAP_EVF_SID_MASK    0x01002412u

/* Disassembly-proven Ver. 2.01 physical InfraInput key_codes (appFw 0x03706E98) */
#define PHY_KEY_TACT_LOCK      0x000001F1u /* log 0x001D: S1 Half-Press Shutter */
#define PHY_KEY_TACT_RELEASE   0x000000A7u /* log 0x000F: S2 Full-Press Shutter */
#define PHY_KEY_TACT_AFON      0x0F000004u /* log 0x02D7: AF-ON Button */

struct precap_preset {
    u8 en;
    u8 trig;
    u8 mode;
    u8 dur_10ms;
};

/* Presets: 0=Off, 1=0.3s S1, 2=0.5s S1, 3=1.0s S1, 4=0.5s AF-ON */
static const struct precap_preset PRECAP_PRESETS[PRECAP_NCHOICES] = {
    { 0u, 0x00u, 0u,   0u }, /* 0: Off (restores exact stock snapshot) */
    { 1u, 0x11u, 1u,  30u }, /* 1: 0.3s S1  (enable|S1, time mode, 300 ms) */
    { 1u, 0x11u, 1u,  50u }, /* 2: 0.5s S1  (enable|S1, time mode, 500 ms) */
    { 1u, 0x11u, 1u, 100u }, /* 3: 1.0s S1  (enable|S1, time mode, 1000 ms) */
    { 1u, 0x21u, 1u,  50u }, /* 4: 0.5s AF-ON (enable|AF-ON, time mode, 500 ms) */
};

struct hdr {
    u32 magic, version;
    u64 base;
    u64 data;
    u32 e_avail, e_get, e_set, e_commit, rows, nrows;
    u32 e_cond;
    u32 e_putback; /* +0x34: invoked by reclaim_pb_loader.c on Level 38 Put-Back */
    u32 e_worker;  /* +0x38: lazy armed-only S1/AF-ON live buffering feedback worker */
    u32 pad;       /* +0x3c */
};
_Static_assert(sizeof(struct hdr) == 0x40u, "hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct hdr, e_putback) == 0x34u, "hdr.e_putback");
_Static_assert(__builtin_offsetof(struct hdr, e_worker)  == 0x38u, "hdr.e_worker");

/*
 * First 6 u32 words match readcheck.c / reclaim_pb_loader.c telemetry verbatim.
 * Extended 16 words (-DPB_DATA_WORDS=16) expose exact snapshot, active preset, DMA counts, and toast count.
 */
struct data {
    volatile u32 staged;
    volatile u32 gets;
    volatile u32 commits;
    volatile u32 last;
    volatile u32 label;
    volatile u32 label_id;
    volatile u32 err;
    volatile u32 cur_mode;
    volatile u32 ok_cnt;
    volatile u32 fail_cnt;
    volatile u32 snap_valid;
    volatile u32 saved_packed;   /* byte0=saved_en, byte1..3=saved_01a53495..97 */
    volatile u32 active_packed;  /* byte0=cur_en,   byte1..3=cur_01a53495..97 */
    volatile u32 busy;
    volatile u32 toast_sent;
    volatile u32 putback_cnt;
    /* Issue #17 read-only S1/S2/AF-ON + SD Still-Write + live CP Timeshift probe (dw[16..23]) */
    volatile u32 s1_edges;       /* dw[16]: rising edges of S1 Half-Press (0x000001F1) */
    volatile u32 s2_edges;       /* dw[17]: rising edges of S2 Full-Press (0x000000A7) */
    volatile u32 afon_edges;     /* dw[18]: rising edges of AF-ON (0x0F000004) */
    volatile u32 still_wr_edges; /* dw[19]: rising edges of PRM media_still_writing_state_slot1 */
    volatile u32 cp_live_packed; /* dw[20]: live sen_dma_transfer readback pack4(en,trig,mode,dur) */
    volatile u32 diag_flags;     /* dw[21]: b0=s1,b1=s2,b2=afon,b3=wr,b4=esh,b5=cont,b6=cp_armed,b8..15=still_stat,b16=cp_ok,b24..31=cp_live_94 */
    volatile u32 ts_q_state;     /* dw[22]: (q_count&0xFFFF) | ((fsm_state&0xFF)<<16) | ((is_s2_rec&0xFF)<<24) */
    volatile u32 ts_q_stats;     /* dw[23]: (peak_q_count&0xFFFF) | ((seq_resets&0xFF)<<16) | ((saved_gate_94&0xFF)<<24) */
    u64 libsencore_base;
    u64 libobj_base;
    volatile u32 shutdown;
    volatile u32 worker_state;   /* 0=STOPPED, 1=STARTING, 2=RUNNING */
    volatile u32 prev_trig_held;
    volatile u32 hold_ticks;
    volatile u32 buf_toast_cnt;
    volatile u32 worker_spawns;
    volatile u32 worker_exits;
    volatile u32 redraw_calls;
    volatile u32 prev_s1_held;
    volatile u32 prev_s2_held;
    volatile u32 prev_afon_held;
    volatile u32 prev_still_wr;
    volatile u32 cp_probe_ticks;
    volatile u32 cp_probe_ok;
    volatile u32 cp_armed;       /* 1 while CP RAM actually holds armed Timeshift bytes (gated on Stills+E-Shutter+Cont!) */
    volatile u32 saved_gate_94;  /* exact stock Ver. 2.01 byte at 0x01a53494 */
    volatile u32 cp_live_94;     /* live readback of 0x01a53494 */
    volatile u32 peak_q_count;   /* high-water mark of TimeshiftQueueController.q_count */
    u64 rec_labels[2u * PRECAP_NLABELS];
};
_Static_assert(sizeof(struct data) <= 4096u, "struct data must fit in 4KB page");

/* Pure host+target mode helpers */
static u32 precap_mode_from_alias(u32 alias) {
    for (u32 i = 0u; i < PRECAP_NCHOICES; i++) {
        if (PRECAP_ALIASES[i] == alias) return i;
    }
    return 99u;
}

static u32 precap_pack4(u8 en, u8 t, u8 m, u8 d) {
    return (u32)en | ((u32)t << 8u) | ((u32)m << 16u) | ((u32)d << 24u);
}

static int precap_should_arm_cp(u32 mode, u32 sysmode, u32 rec_active, u32 eshutter, u32 cont_drive) {
    /* Issue #17 safety gate: CP S1INFO (0x004b52fa) fires IPC 0x4038 regardless of Drive Mode,
     * while is_timeshift_capture (0x00b370fa) ONLY routes Continuous E-Shutter modes {1, 0x1a, 0x21}
     * through TimeshiftQueueController. Never leave CP trigger armed in Single/Mech/Movie/Playback! */
    return (mode != 0u && mode < PRECAP_NCHOICES && sysmode == 2u && rec_active == 0u && eshutter != 0u && cont_drive != 0u) ? 1 : 0;
}

static void precap_target_bytes(u32 mode, u32 saved_packed, u32 saved_gate_94, u8 *out_en, u8 *out_gate_94, u8 out_cfg[3]) {
    if (mode == 0u || mode >= PRECAP_NCHOICES) {
        *out_en      = (u8)(saved_packed & 0xFFu);
        *out_gate_94 = (u8)(saved_gate_94 & 0xFFu);
        out_cfg[0]   = (u8)((saved_packed >> 8u) & 0xFFu);
        out_cfg[1]   = (u8)((saved_packed >> 16u) & 0xFFu);
        out_cfg[2]   = (u8)((saved_packed >> 24u) & 0xFFu);
    } else {
        *out_en      = PRECAP_PRESETS[mode].en;
        /* Set ONLY bit 4 (0x10 = is_timeshift_capture gate @ 0x0b37108); preserve all other stock bits of 0x01a53494! */
        *out_gate_94 = (u8)((saved_gate_94 & 0xFFu) | CP_GATE_BIT_QUEUE);
        out_cfg[0]   = PRECAP_PRESETS[mode].trig;
        out_cfg[1]   = PRECAP_PRESETS[mode].mode;
        out_cfg[2]   = PRECAP_PRESETS[mode].dur_10ms;
    }
}

static const char *precap_toast_text(u32 mode) {
    static const char s0[] = "PRE-CAP \xc2\xb7 OFF";
    static const char s1[] = "PRE-CAP 0.3s READY \xc2\xb7 HOLD S1";
    static const char s2[] = "PRE-CAP 0.5s READY \xc2\xb7 HOLD S1";
    static const char s3[] = "PRE-CAP 1.0s READY \xc2\xb7 HOLD S1";
    static const char s4[] = "PRE-CAP 0.5s READY \xc2\xb7 HOLD AF-ON";
    if (mode == 1u) return s1;
    if (mode == 2u) return s2;
    if (mode == 3u) return s3;
    if (mode == 4u) return s4;
    return s0;
}

static const char *precap_req_toast_text(u32 mode) {
    static const char r1[] = "PRE-CAP 0.3s \xc2\xb7 SET E-SHUTTER + CONT";
    static const char r2[] = "PRE-CAP 0.5s \xc2\xb7 SET E-SHUTTER + CONT";
    static const char r3[] = "PRE-CAP 1.0s \xc2\xb7 SET E-SHUTTER + CONT";
    if (mode == 1u) return r1;
    if (mode == 3u) return r3;
    return r2;
}

static const char *precap_buffering_toast_text(u32 mode) {
    static const char b1[] = "PRE-CAP BUFFERING 0.3s";
    static const char b2[] = "PRE-CAP BUFFERING 0.5s";
    static const char b3[] = "PRE-CAP BUFFERING 1.0s";
    if (mode == 1u) return b1;
    if (mode == 3u) return b3;
    return b2;
}

__attribute__((unused)) static inline u32 precap_toast_accent(u32 mode) {
    return (mode == 0u) ? UX_ACCENT_SLATE : UX_ACCENT_TEAL;
}

/* Ver. 2.01 fused REC active classifier across 0x07E54C20 (master), 0x07E54C38 (procam), 0x07E54C60 (slot1).
 * 0=STANDBY, 1=START_PROC, 2=REC/DELAY, 3=RECORDING, 4=STOP_PROC -> only 1..3 block Pre-Capture! */
static u32 precap_is_rec_active(u32 master, u32 procam, u32 slot1) {
    if ((master >= 1u && master <= 3u) ||
        (procam >= 1u && procam <= 3u) ||
        (slot1  >= 1u && slot1  <= 3u)) {
        return 1u;
    }
    return 0u;
}

/* Ver. 2.01 1-based PRM Electronic Shutter detector:
 *   - 0x07E6F200 (EXTERN_VAL_SILENT_SHUTTER_MODE): 0=INVALID, 1=OFF, 2=ON
 *   - 0x07E6F220 (EXTERN_VAL_SHUTTER_TYPE):        0=INVALID, 1=AUTO, 2=MECHA, 3=ELEC */
static u32 precap_is_eshutter_active(u32 silent_prm, u32 sh_type_prm) {
    return (silent_prm == 2u || sh_type_prm == 3u) ? 1u : 0u;
}

/* Ver. 2.01 PRM_setting_menu_drive_mode (0x02867BE4 -> 0x07E6ECE8, leaf 0x059E38C8):
 *   - 0 = Single Shooting; 1 = Continuous Shooting (Lo/Mid/Hi/Hi+); 2..4 = legacy Cont; 5..16 = Timer/Bracket */
static u32 precap_is_cont_drive(u32 drive_mode_prm) {
    return (drive_mode_prm >= 1u && drive_mode_prm <= 4u) ? 1u : 0u;
}

/* Lock-free Ver. 2.01 LiveView screen classifier & ScreenManager z-order resolver */
static u32 precap_is_liveview_sid(u32 sid) {
    if (sid < 32u && ((((PRECAP_LCD_SID_MASK | PRECAP_EVF_SID_MASK) >> sid) & 1u) != 0u)) {
        return 1u;
    }
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static u32 precap_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                         const volatile u64 *ctrl3,
                                         const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !precap_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !precap_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !precap_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4b7u;
}

/* Pure read-only binary search over Ver. 2.01 libObj.so InfraInput tables (0 locks!) */
static u32 precap_infra_key_held_ro(u64 cfg_tbl, u32 n_keys, u64 cache_tbl, u32 key_code) {
    if (cfg_tbl < 0x10000ULL || cache_tbl < 0x10000ULL || n_keys == 0u || n_keys > 2048u) return 0u;
    i32 lo = 0;
    i32 hi = (i32)n_keys - 1;
    while (lo <= hi) {
        i32 mid = lo + ((hi - lo) >> 1);
        u32 kc = *(const volatile u32 *)(cfg_tbl + (u64)(u32)mid * 0x30ULL + 0x08ULL);
        if (kc == key_code) {
            u32 st = *(const volatile u32 *)(cache_tbl + (u64)(u32)mid * 0x2CULL + 0x08ULL);
            if ((st + 0x80000004u) > 3u && st == 1u) return 1u;
            return 0u;
        }
        if (kc < key_code) lo = mid + 1;
        else               hi = mid - 1;
    }
    return 0u;
}

/* Context-aware Pre-Capture commit toast checking SysMode + Electronic Shutter + Continuous Drive. */
static const char *precap_commit_toast(u32 mode, u32 sysmode, u32 eshutter_on, u32 cont_drive_on,
                                       u32 *out_accent, u32 *out_dur_ms) {
    static const char s_mov[] = "PRE-CAP \xc2\xb7 SWITCH TO STILLS+E-SHUTTER";
    if (mode == 0u || mode >= PRECAP_NCHOICES) {
        if (out_accent) *out_accent = UX_ACCENT_SLATE;
        if (out_dur_ms) *out_dur_ms = 1500u;
        return precap_toast_text(0u);
    }
    if (sysmode == 3u) {
        if (out_accent) *out_accent = UX_ACCENT_GOLD;
        if (out_dur_ms) *out_dur_ms = 3200u;
        return s_mov;
    }
    if (!eshutter_on || !cont_drive_on) {
        if (out_accent) *out_accent = UX_ACCENT_GOLD;
        if (out_dur_ms) *out_dur_ms = 3200u;
        return precap_req_toast_text(mode);
    }
    if (out_accent) *out_accent = UX_ACCENT_TEAL;
    if (out_dur_ms) *out_dur_ms = 2600u;
    return precap_toast_text(mode);
}

/* Pure transactional state machine shared identically between HOST_TEST and AArch64 target */
struct precap_dma_ops {
    int (*read_line)(void *ctx, u64 cp_addr, u8 out64[64]);
    int (*write_line_verify)(void *ctx, u64 cp_addr, const u8 in64[64]);
};

static u32 precap_apply_cp_tx(volatile struct data *d, u32 hw_mode, const struct precap_dma_ops *ops, void *ctx) {
    if (hw_mode >= PRECAP_NCHOICES) return PRECAP_ERR_ALIAS;
    u8 line_en[64];
    u8 line_cfg[64];
    u8 line_sh[64];

    if (!ops->read_line(ctx, CP_LINE_EN_ADDR, line_en))   return PRECAP_ERR_DMA_RD;
    if (!ops->read_line(ctx, CP_LINE_CFG_ADDR, line_cfg)) return PRECAP_ERR_DMA_RD;

    /* Snapshot exact stock Ver. 2.01 bytes (0x01a5317c + 0x01a53494..0x01a53497) on first transition */
    if (!d->snap_valid) {
        d->saved_gate_94 = (u32)line_cfg[CP_LINE_GATE_OFF];
        d->saved_packed = precap_pack4(
            line_en[CP_LINE_EN_OFF],
            line_cfg[CP_LINE_CFG_OFF + 0u],
            line_cfg[CP_LINE_CFG_OFF + 1u],
            line_cfg[CP_LINE_CFG_OFF + 2u]
        );
        d->snap_valid = 1u;
    }

    u8 want_en = 0u, want_gate_94 = 0u;
    u8 want_cfg[3] = { 0u, 0u, 0u };
    precap_target_bytes(hw_mode, d->saved_packed, d->saved_gate_94, &want_en, &want_gate_94, want_cfg);

    /* Preserve all other 63 bytes of Line A and 60 bytes of Line B */
    line_en[CP_LINE_EN_OFF]        = want_en;
    line_cfg[CP_LINE_GATE_OFF]     = want_gate_94;
    line_cfg[CP_LINE_CFG_OFF + 0u] = want_cfg[0];
    line_cfg[CP_LINE_CFG_OFF + 1u] = want_cfg[1];
    line_cfg[CP_LINE_CFG_OFF + 2u] = want_cfg[2];

    /* Build 64-byte volatile BOOT RAM shadow register @ 0x00115880 (all-zero when disarmed for bit-exact stock CP RAM!) */
    for (u32 i = 0u; i < 64u; i++) line_sh[i] = 0u;
    if (hw_mode != 0u) {
        u32 sh_seq = d->ok_cnt + 1u;
        u32 *sh32  = (u32 *)line_sh;
        sh32[0] = PRECAP_MAGIC;
        sh32[1] = hw_mode;
        sh32[2] = precap_pack4(want_en, want_cfg[0], want_cfg[1], want_cfg[2]);
        sh32[3] = sh_seq;
        sh32[4] = (u32)want_gate_94;
    }

    if (hw_mode != 0u) {
        /* ARM order: write CFG (0x01a53494 bit 4 gate + trig|mode|dur) FIRST, then EN=1 SECOND! */
        if (!ops->write_line_verify(ctx, CP_LINE_CFG_ADDR, line_cfg)) return PRECAP_ERR_DMA_WR;
        if (!ops->write_line_verify(ctx, CP_LINE_EN_ADDR, line_en))   return PRECAP_ERR_DMA_WR;
    } else {
        /* DISARM order: restore EN FIRST, then restore CFG (+0x14..+0x17) SECOND! */
        if (!ops->write_line_verify(ctx, CP_LINE_EN_ADDR, line_en))   return PRECAP_ERR_DMA_WR;
        if (!ops->write_line_verify(ctx, CP_LINE_CFG_ADDR, line_cfg)) return PRECAP_ERR_DMA_WR;
    }
    if (!ops->write_line_verify(ctx, CP_SHADOW_ADDR, line_sh)) return PRECAP_ERR_DMA_WR;

    d->cp_armed       = (hw_mode != 0u) ? 1u : 0u;
    d->active_packed  = precap_pack4(want_en, want_cfg[0], want_cfg[1], want_cfg[2]);
    d->cp_live_packed = d->active_packed;
    d->cp_live_94     = (u32)want_gate_94;
    d->cp_probe_ok    = 1u;
    d->ok_cnt++;
    return PRECAP_ERR_OK;
}

#ifdef HOST_TEST
static u32 precap_apply_tx(volatile struct data *d, u32 mode, const struct precap_dma_ops *ops, void *ctx) {
    u32 err = precap_apply_cp_tx(d, mode, ops, ctx);
    if (err == PRECAP_ERR_OK) d->cur_mode = mode;
    return err;
}
#endif

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct hdr H = {
    PRECAP_MAGIC, 1u, 0UL, 0UL,
    0x40u, 0x80u, 0xc0u, 0x100u, 0u, PRECAP_NCHOICES,
    0x140u, 0u, 0u, 0u
};
#define FN(type, addr) ((type)(H.base + (addr)))
#define DATA() ((volatile struct data *)H.data)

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

static int prologue_ok(u64 base, u64 off, const u32 *want, u32 n) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != want[k]) return 0;
    }
    return 1;
}

static int parse_hex(const char *s, u64 *out, const char **end) {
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

static int ends_with(const char *s, u32 n, const char *suf, u32 m) {
    if (m > n) return 0;
    for (u32 i = 0u; i < m; i++) {
        if (s[n - m + i] != suf[i]) return 0;
    }
    return 1;
}

__attribute__((noinline)) static u64 find_sencore_base(void) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_sc[]   = "/libsencore.so";
    volatile struct data *d = DATA();
    u64 cached = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cached) return cached;

    long fd = sc3(56, -100, (long)s_maps, 0);
    if (fd < 0) return 0UL;

    u8 rbuf[512];
    char line[256];
    u32 ln = 0u;
    int over = 0;
    u64 sc_base = 0UL;

    for (;;) {
        long r = sc3(63, fd, (long)rbuf, (long)sizeof(rbuf));
        if (r <= 0) break;
        for (long i = 0; i < r; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            line[ln] = '\0';
            if (!over && !sc_base && ends_with(line, ln, s_sc, 14u)) {
                u64 lo = 0UL, hi = 0UL, foff = 0UL;
                const char *p = line;
                if (parse_hex(p, &lo, &p) && *p++ == '-' && parse_hex(p, &hi, &p) && *p++ == ' ') {
                    if (p[0] == 'r' && p[2] == 'x' && p[4] == ' ') {
                        p += 5;
                        if (parse_hex(p, &foff, &p) && foff == 0UL && hi - lo >= 0x14000UL) {
                            sc_base = lo;
                        }
                    }
                }
            }
            ln = 0u;
            over = 0;
        }
    }
    sc1(57, fd);
    if (sc_base && *(const volatile u32 *)sc_base == 0x464c457fu) {
        __atomic_store_n(&d->libsencore_base, sc_base, __ATOMIC_RELEASE);
        return sc_base;
    }
    return 0UL;
}

struct sc_io {
    alloc_t  alloc;
    free_t   free_;
    xfer_t   xfer;
    ccache_t ccache;
};

static int resolve_sencore(u64 sb, struct sc_io *io) {
    if (sb &&
        prologue_ok(sb, LIBSC_ALLOC,  G_SC_ALLOC,  4u) &&
        prologue_ok(sb, LIBSC_FREE,   G_SC_FREE,   4u) &&
        prologue_ok(sb, LIBSC_CCACHE, G_SC_CCACHE, 4u) &&
        prologue_ok(sb, LIBSC_XFER,   G_SC_XFER,   4u)) {
        io->alloc  = (alloc_t)(sb + LIBSC_ALLOC);
        io->free_  = (free_t)(sb + LIBSC_FREE);
        io->ccache = (ccache_t)(sb + LIBSC_CCACHE);
        io->xfer   = (xfer_t)(sb + LIBSC_XFER);
        return 1;
    }
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) return 0;
    dlsym_t ds = FN(dlsym_t, APPFW_DLSYM);
    static const char s_alloc[]  = "_Z9dmm_allocjPj";
    static const char s_free[]   = "_Z8dmm_freej";
    static const char s_xfer[]   = "sen_dma_transfer";
    static const char s_ccache[] = "_Z20sen_control_cache_cpimj";
    io->alloc  = (alloc_t)ds(0, s_alloc);
    io->free_  = (free_t)ds(0, s_free);
    io->xfer   = (xfer_t)ds(0, s_xfer);
    io->ccache = (ccache_t)ds(0, s_ccache);
    return (io->alloc && io->free_ && io->xfer && io->ccache) ? 1 : 0;
}

struct hw_dma_ctx {
    struct sc_io io;
    u64 phys;
    volatile u8 *buf;
};

static int hw_read_line(void *vctx, u64 cp_addr, u8 out64[64]) {
    struct hw_dma_ctx *c = (struct hw_dma_ctx *)vctx;
    c->io.ccache(0, cp_addr, 64u);
    if (c->io.xfer(0u, cp_addr, c->phys, 64u) != 0u) return 0;
    __asm__ volatile("dsb sy" ::: "memory");
    for (u32 i = 0u; i < 64u; i++) out64[i] = c->buf[i];
    return 1;
}

static int hw_write_line_verify(void *vctx, u64 cp_addr, const u8 in64[64]) {
    struct hw_dma_ctx *c = (struct hw_dma_ctx *)vctx;
    for (u32 i = 0u; i < 64u; i++) c->buf[i] = in64[i];
    __asm__ volatile("dsb sy" ::: "memory");
    if (c->io.xfer(1u, c->phys, cp_addr, 64u) != 0u) return 0;
    c->io.ccache(1, cp_addr, 64u);

    /* Readback verify into phys+0x80 */
    for (u32 i = 0u; i < 64u; i++) c->buf[0x80u + i] = (u8)(~in64[i]);
    __asm__ volatile("dsb sy" ::: "memory");
    c->io.ccache(0, cp_addr, 64u);
    if (c->io.xfer(0u, cp_addr, c->phys + 0x80UL, 64u) != 0u) return 0;
    __asm__ volatile("dsb sy" ::: "memory");
    for (u32 i = 0u; i < 64u; i++) {
        if (c->buf[0x80u + i] != in64[i]) return 0;
    }
    return 1;
}

static u32 precap_apply_hw(u32 mode) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    volatile struct data *d = DATA();
    struct sc_io io;
    if (!resolve_sencore(find_sencore_base(), &io)) return PRECAP_ERR_SENCORE;

    u32 handle = 0u;
    u64 phys = 0UL;
    for (u32 r = 0u; r < PRECAP_DMM_RETRIES; r++) {
        handle = 0u;
        phys = io.alloc(4096u, &handle);
        if (phys) break;
        struct { long sec, nsec; } ts = { 0L, PRECAP_DMM_RETRY_NS };
        sc2(101, (long)&ts, 0L);
    }
    if (!phys || (phys & 0x3fUL) || phys < 0x400000000UL || phys + 4096UL > 0x500000000UL) {
        if (phys) io.free_(handle);
        return PRECAP_ERR_DMM;
    }

    long fd = sc3(56, -100, (long)s_mem, 2 | 0x101000); /* O_RDWR | O_SYNC */
    if (fd < 0) {
        io.free_(handle);
        return PRECAP_ERR_DMA_RD;
    }
    u64 lead   = phys & 0xfffUL;
    u64 maplen = (lead + 4096UL + 0xfffUL) & ~0xfffUL;
    long mp = sc6(222, 0, (long)maplen, 3, 1, fd, (long)(phys - lead));
    if ((mp & 0xfffL) != 0 || (u64)mp >= 0xfffffffffffff000UL) {
        sc1(57, fd);
        io.free_(handle);
        return PRECAP_ERR_DMA_RD;
    }

    struct hw_dma_ctx ctx;
    ctx.io   = io;
    ctx.phys = phys;
    ctx.buf  = (volatile u8 *)(mp + (long)lead);
    struct precap_dma_ops ops;
    ops.read_line         = hw_read_line;
    ops.write_line_verify = hw_write_line_verify;
    u32 err = precap_apply_cp_tx(d, mode, &ops, &ctx);

    sc2(215, mp, (long)maplen);
    sc1(57, fd);
    io.free_(handle);
    return err;
}

static u32 read_sysmode(void) {
    if (H.base < 0x10000UL) return 0u;
    if (!prologue_ok(H.base, APPFW_SYSMODE_FN, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_rec_active(void) {
    if (H.base < 0x10000UL) return 0u;
    u32 master = 0u, procam = 0u, slot1 = 0u;
    if (prologue_ok(H.base, APPFW_REC_MASTER_FN, G_RECMASTER, 5u)) {
        master = *(const volatile u32 *)(H.base + APPFW_REC_MASTER_OFF);
    }
    if (prologue_ok(H.base, APPFW_REC_STAT_FN, G_RECSTAT, 5u)) {
        procam = *(const volatile u32 *)(H.base + APPFW_REC_STAT_OFF);
    }
    if (prologue_ok(H.base, APPFW_REC_SLOT1_FN, G_RECSLOT1, 5u)) {
        slot1 = *(const volatile u32 *)(H.base + APPFW_REC_SLOT1_OFF);
    }
    return precap_is_rec_active(master, procam, slot1);
}

static u32 read_eshutter_active(void) {
    if (H.base < 0x10000UL) return 1u;
    u32 sil = 0u, sht = 0u, have = 0u;
    if (prologue_ok(H.base, APPFW_SH_SILENT_FN, G_SH_SILENT, 5u)) {
        sil = *(const volatile u32 *)(H.base + APPFW_SH_SILENT_OFF);
        have = 1u;
    }
    if (prologue_ok(H.base, APPFW_SH_TYPE_FN, G_SH_TYPE, 5u)) {
        sht = *(const volatile u32 *)(H.base + APPFW_SH_TYPE_OFF);
        have = 1u;
    }
    if (!have) return 1u;
    return precap_is_eshutter_active(sil, sht);
}

static u32 read_cont_drive_active(void) {
    if (H.base < 0x10000UL) return 1u;
    if (!prologue_ok(H.base, APPFW_DRIVE_MODE_FN, G_DRIVE_MODE, 5u)) return 1u;
    u32 dm = *(const volatile u32 *)(H.base + APPFW_DRIVE_MODE_OFF);
    return precap_is_cont_drive(dm);
}

static u32 read_still_writing(void) {
    if (H.base < 0x10000UL) return 0u;
    if (!prologue_ok(H.base, APPFW_STILL_WR_S1_FN, G_STILL_WR_S1, 5u)) return 0u;
    return (*(const volatile u32 *)(H.base + APPFW_STILL_WR_S1_OFF) != 0u) ? 1u : 0u;
}

static u32 read_still_stat(void) {
    if (H.base < 0x10000UL) return 0u;
    if (!prologue_ok(H.base, APPFW_STILL_STAT_FN, G_STILL_STAT, 5u)) return 0u;
    return (u32)*(const volatile u8 *)(H.base + APPFW_STILL_STAT_OFF);
}

__attribute__((noinline))
static void precap_probe_cp_ro(volatile struct data *d) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) return;
    struct sc_io io;
    if (resolve_sencore(find_sencore_base(), &io)) {
        u32 handle = 0u;
        u64 phys = io.alloc(4096u, &handle);
        if (phys && (phys & 0x3fUL) == 0UL && phys >= 0x400000000UL && phys + 4096UL <= 0x500000000UL) {
            long fd = sc3(56, -100, (long)s_mem, 0 | 0x101000); /* O_RDONLY | O_SYNC */
            if (fd >= 0) {
                u64 lead   = phys & 0xfffUL;
                u64 maplen = (lead + 4096UL + 0xfffUL) & ~0xfffUL;
                long mp = sc6(222, 0, (long)maplen, 1, 1, fd, (long)(phys - lead)); /* PROT_READ */
                if ((mp & 0xfffL) == 0 && (u64)mp < 0xfffffffffffff000UL) {
                    struct hw_dma_ctx ctx;
                    ctx.io   = io;
                    ctx.phys = phys;
                    ctx.buf  = (volatile u8 *)(mp + (long)lead);
                    u8 line_en[64], line_cfg[64], line_tsq0[64], line_tsq1[64];
                    if (hw_read_line(&ctx, CP_LINE_EN_ADDR, line_en) &&
                        hw_read_line(&ctx, CP_LINE_CFG_ADDR, line_cfg)) {
                        d->cp_live_94 = (u32)line_cfg[CP_LINE_GATE_OFF];
                        d->cp_live_packed = precap_pack4(
                            line_en[CP_LINE_EN_OFF],
                            line_cfg[CP_LINE_CFG_OFF + 0u],
                            line_cfg[CP_LINE_CFG_OFF + 1u],
                            line_cfg[CP_LINE_CFG_OFF + 2u]
                        );
                        d->cp_probe_ok = 1u;
                    }
                    if (hw_read_line(&ctx, CP_LINE_TSQ0_ADDR, line_tsq0) &&
                        hw_read_line(&ctx, CP_LINE_TSQ1_ADDR, line_tsq1)) {
                        u32 q_cnt = (u32)line_tsq0[0x3cu] | ((u32)line_tsq0[0x3du] << 8u)
                                  | ((u32)line_tsq0[0x3eu] << 16u) | ((u32)line_tsq0[0x3fu] << 24u);
                        u32 fsm   = (u32)line_tsq1[0x0cu] | ((u32)line_tsq1[0x0du] << 8u)
                                  | ((u32)line_tsq1[0x0eu] << 16u) | ((u32)line_tsq1[0x0fu] << 24u);
                        u32 rst   = (u32)line_tsq1[0x20u] | ((u32)line_tsq1[0x21u] << 8u)
                                  | ((u32)line_tsq1[0x22u] << 16u) | ((u32)line_tsq1[0x23u] << 24u);
                        u32 s2rec = (u32)line_tsq1[0x2cu];
                        if (q_cnt > d->peak_q_count) d->peak_q_count = q_cnt;
                        d->ts_q_state = (q_cnt & 0xFFFFu) | ((fsm & 0xFFu) << 16u) | ((s2rec & 0xFFu) << 24u);
                        d->ts_q_stats = (d->peak_q_count & 0xFFFFu) | ((rst & 0xFFu) << 16u) | ((d->saved_gate_94 & 0xFFu) << 24u);
                    }
                    sc2(215, mp, (long)maplen);
                }
                sc1(57, fd);
            }
            io.free_(handle);
        } else if (phys) {
            io.free_(handle);
        }
    }
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
}

__attribute__((noinline))
static void precap_sync_cp_arm(volatile struct data *d, u32 hw_mode) {
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) return;
    (void)precap_apply_hw(hw_mode);
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
}

static u32 read_active_sid(void) {
    if (H.base < 0x10000UL) return 0x4b7u;
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) return 0x4b7u;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (mgr < 0x10000UL) return 0x4b7u;
    return precap_resolve_scrmgr_top_sid(
        (const volatile u64 *)(mgr + 0x2e8UL),
        (const volatile u64 *)(mgr + 0x330UL),
        (const volatile u32 *)(mgr + 0x348UL));
}

static void sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)sc2(101, (long)&ts, 0L); /* SYS_nanosleep */
}

static void trigger_osd_redraw(void) {
    if (H.base < 0x10000UL) return;
    if (prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 4u)) {
        u64 dsb_va = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
        if (dsb_va == H.base + APPFW_DRAW_STATE_B_OFF) {
            volatile u32 *dsb = (volatile u32 *)dsb_va;
            u32 v = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
            if (v == 2u || v == 3u) {
                (void)__atomic_compare_exchange_n(dsb, &v, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
            }
            DATA()->redraw_calls++;
        }
    }
}

static int precap_post_ux_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    return ux_post_toast(H.base, UX_SRC_PRECAP, prio, accent, dur_ms,
                         UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
}

static u32 read_phy_key_held(volatile struct data *d, u32 key_code) {
    u64 lb = __atomic_load_n(&d->libobj_base, __ATOMIC_ACQUIRE);
    if (lb < 0x10000UL) return 0u;
    if (!prologue_ok(lb, LIBOBJ_INFRA_GETINST,  G_INFRA_GETINST,  8u) ||
        !prologue_ok(lb, LIBOBJ_INFRA_FINDIDX,  G_INFRA_FINDIDX,  8u) ||
        !prologue_ok(lb, LIBOBJ_INFRA_GETCACHE, G_INFRA_GETCACHE, 8u)) {
        return 0u;
    }
    u64 inst = *(const volatile u64 *)(lb + LIBOBJ_INFRA_INST_PTR);
    if (inst < 0x10000UL) return 0u;
    u64 cfg_tbl   = *(const volatile u64 *)(inst + 0x20UL);
    u32 n_keys    = *(const volatile u32 *)(inst + 0x2CUL);
    u64 cache_tbl = *(const volatile u64 *)(inst + 0x38UL);
    return precap_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, key_code);
}

static void notify_leaf_sid(void) {
    if (H.base < 0x10000UL) return;
    if (*(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP) < 0x10000UL) return;
    if (!*(const volatile u64 *)(H.base + APPFW_PROP_READY1) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_READY2) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS)) return;
    if (prologue_ok(H.base, APPFW_PROP_NOTIFY1, G_PROP1, 4u)) {
        FN(prop_notify_t, APPFW_PROP_NOTIFY1)(PRECAP_LEAF_SID);
    }
}

__attribute__((noinline)) static u32 label_init_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    volatile struct data *d = DATA();
    if (H.base < 0x10000UL) return 2u;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 2u;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) return 0u;

    u64 a  = (u64)FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    __atomic_store_n(&d->libobj_base, lb, __ATOMIC_RELEASE);
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 0u;

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[PRECAP_NLABELS];
    for (u32 i = 0u; i < PRECAP_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + PRECAP_LABELS[i].va_a);
        if (!(cur_a == PRECAP_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (PRECAP_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + PRECAP_LABELS[i].va_b);
            if (!(cur_b == PRECAP_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int id = mk((void *)table, PRECAP_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < PRECAP_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + PRECAP_LABELS[i].va_a)) != 4) { code = 5u; break; }
        if (PRECAP_LABELS[i].va_b) {
            if (sc4(68, fd, (long)&v, 4, (long)(H.base + PRECAP_LABELS[i].va_b)) != 4) { code = 5u; break; }
        }
    }
    sc1(57, fd);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void ensure_labels(void) {
    volatile struct data *d = DATA();
    if (d->label == 0u) d->label = label_init_once();
}

void *precap_worker_main(void *arg);

__attribute__((noinline))
static int spawn_s1_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (H.base < 0x10000UL || H.e_worker == 0u) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000UL) return 0;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) return 0;
    dlsym_t dl = FN(dlsym_t, APPFW_DLSYM);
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
        for (u32 i = 0u; i < 16u; i++) attr[i] = 0UL;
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

static void ensure_s1_worker_started(volatile struct data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = PRECAP_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, PRECAP_WORKER_STARTING, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (spawn_s1_worker()) {
            d->worker_spawns++;
        } else {
            __atomic_store_n(&d->worker_state, PRECAP_WORKER_STOPPED, __ATOMIC_RELEASE);
        }
    }
}

__attribute__((section(".text.1avail"), used))
u32 precap_avail(void) {
    ensure_labels();
    return read_rec_active() ? 1u : 0u; /* Sony inhibit ABI: 0=enabled, 1=greyed ONLY during active Movie REC */
}

/* 100% lock-free RAM-only getter (0 svc, 0 bl, 0 blr) */
__attribute__((section(".text.2get"), used))
u32 precap_get(void) {
    volatile struct data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= PRECAP_NCHOICES) return st - 1u;
    u32 m = __atomic_load_n(&d->cur_mode, __ATOMIC_ACQUIRE);
    if (m >= PRECAP_NCHOICES) m = 0u;
    return m;
}

__attribute__((section(".text.3set"), used))
u32 precap_set(u32 raw) {
    volatile struct data *d = DATA();
    if (raw < PRECAP_NCHOICES) __atomic_store_n(&d->staged, raw + 1u, __ATOMIC_RELEASE);
    return 1u;
}

__attribute__((section(".text.4commit"), used))
u32 precap_commit(u32 alias) {
    ensure_labels();
    volatile struct data *d = DATA();
    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
    d->commits++;
    d->last = alias;

    u32 m = precap_mode_from_alias(alias);
    if (m >= PRECAP_NCHOICES) {
        d->err = PRECAP_ERR_ALIAS;
        d->fail_cnt++;
        return 0u;
    }
    if (read_rec_active() != 0u) {
        d->err = PRECAP_ERR_REC;
        d->fail_cnt++;
        static const char s_rec[] = "PRE-CAPTURE \xc2\xb7 STOP REC FIRST";
        if (ux_post_toast(H.base, UX_SRC_PRECAP, UX_PRIO_WARN, UX_ACCENT_WARN, 3000u, UX_TF_REPLACE_SRC, s_rec)) {
            d->toast_sent++;
            trigger_osd_redraw();
        }
        return 0u;
    }
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) {
        d->err = PRECAP_ERR_BUSY;
        d->fail_cnt++;
        return 0u;
    }

    u32 sm_now   = read_sysmode();
    u32 esh_now  = read_eshutter_active();
    u32 cont_now = read_cont_drive_active();
    u32 hw_mode  = precap_should_arm_cp(m, sm_now, 0u, esh_now, cont_now) ? m : 0u;
    u32 err = precap_apply_hw(hw_mode);
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    d->err = err;
    if (err != PRECAP_ERR_OK) {
        d->fail_cnt++;
        static const char s_err[] = "PRE-CAPTURE \xc2\xb7 CP DMA ERROR";
        if (ux_post_toast(H.base, UX_SRC_PRECAP, UX_PRIO_WARN, UX_ACCENT_WARN, 3000u, UX_TF_REPLACE_SRC, s_err)) {
            d->toast_sent++;
            trigger_osd_redraw();
        }
        return 0u;
    }
    __atomic_store_n(&d->cur_mode, m, __ATOMIC_RELEASE);

    u32 t_acc = UX_ACCENT_GOLD, t_dur = 2600u;
    const char *t_msg = precap_commit_toast(m, sm_now, esh_now, cont_now, &t_acc, &t_dur);
    if (precap_post_ux_toast(UX_PRIO_ACTION, t_acc, t_dur, t_msg)) {
        d->toast_sent++;
    }
    trigger_osd_redraw();
    if (m != 0u) ensure_s1_worker_started(d);
    notify_leaf_sid();
    return 1u;
}

__attribute__((section(".text.5cond"), used))
u32 precap_cond(void) {
    ensure_labels();
    return 1u;
}

__attribute__((section(".text.6putback"), used))
void precap_putback(void) {
    volatile struct data *d = DATA();
    d->putback_cnt++;
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_SEQ_CST);
    for (u32 w = 0u; w < 40u; w++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == PRECAP_WORKER_STOPPED) break;
        sleep_ms(10u);
    }
    if (!d->snap_valid || (d->cur_mode == 0u && d->cp_armed == 0u)) return;
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) return;
    (void)precap_apply_hw(0u);
    __atomic_store_n(&d->cur_mode, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
}

static int precap_worker_step(volatile struct data *d);

__attribute__((used, noinline))
void *precap_worker_main(void *arg) {
    (void)arg;
    volatile struct data *d = DATA();
    __atomic_store_n(&d->worker_state, PRECAP_WORKER_RUNNING, __ATOMIC_RELEASE);
    d->prev_trig_held = 0u;
    d->hold_ticks     = 0u;
    d->prev_s1_held   = 0u;
    d->prev_s2_held   = 0u;
    d->prev_afon_held = 0u;
    d->prev_still_wr  = 0u;
    d->cp_probe_ticks = 0u;
    while (precap_worker_step(d)) {
        /* polls read-only InfraInput S1 / S2 / AF-ON + Still-Write while Pre-Capture is armed */
    }
    d->prev_trig_held = 0u;
    d->hold_ticks     = 0u;
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, PRECAP_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}
#else /* HOST_TEST stubs for live S1/AF-ON buffering step */
extern u32  precap_host_sysmode(void);
extern u32  precap_host_rec_active(void);
extern u32  precap_host_active_sid(void);
extern u32  precap_host_eshutter(void);
extern u32  precap_host_cont_drive(void);
extern u32  precap_host_still_writing(void);
extern u32  precap_host_still_stat(void);
extern u32  precap_host_key_held(u32 key_code);
extern void precap_host_probe_cp(volatile struct data *d);
extern void precap_host_redraw(void);
extern void precap_host_sleep_ms(u32 ms);
static u32  read_sysmode(void) { return precap_host_sysmode(); }
static u32  read_rec_active(void) { return precap_host_rec_active(); }
static u32  read_active_sid(void) { return precap_host_active_sid(); }
static u32  read_eshutter_active(void) { return precap_host_eshutter(); }
static u32  read_cont_drive_active(void) { return precap_host_cont_drive(); }
static u32  read_still_writing(void) { return precap_host_still_writing(); }
static u32  read_still_stat(void) { return precap_host_still_stat(); }
static u32  read_phy_key_held(volatile struct data *d, u32 kc) { (void)d; return precap_host_key_held(kc); }
extern u32  precap_host_sync_cp(volatile struct data *d, u32 hw_mode);
static void precap_probe_cp_ro(volatile struct data *d) { precap_host_probe_cp(d); }
static void precap_sync_cp_arm(volatile struct data *d, u32 hw_mode) { (void)precap_host_sync_cp(d, hw_mode); }
static void trigger_osd_redraw(void) { precap_host_redraw(); }
static void sleep_ms(u32 ms) { precap_host_sleep_ms(ms); }
static int  precap_post_ux_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    return ux_post_toast(0x100000ULL, UX_SRC_PRECAP, prio, accent, dur_ms,
                         UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
}
#endif /* HOST_TEST */

/* Shared live S1 / AF-ON buffering monitor tick (target + HOST_TEST identical!).
 * Returns 1 while armed, 0 on Off or L38 shutdown so the lazy worker exits cleanly. */
static int precap_worker_step(volatile struct data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        d->prev_trig_held = 0u;
        d->hold_ticks     = 0u;
        return 0;
    }
    u32 mode = __atomic_load_n(&d->cur_mode, __ATOMIC_ACQUIRE);
    if (mode == 0u || mode >= PRECAP_NCHOICES) {
        d->prev_trig_held = 0u;
        d->hold_ticks     = 0u;
        return 0;
    }

    u32 sm       = read_sysmode();
    u32 rec      = read_rec_active();
    u32 s1_now   = read_phy_key_held(d, PHY_KEY_TACT_LOCK);
    u32 s2_now   = read_phy_key_held(d, PHY_KEY_TACT_RELEASE);
    u32 afon_now = read_phy_key_held(d, PHY_KEY_TACT_AFON);
    u32 wr_now   = read_still_writing();
    u32 st_stat  = read_still_stat();
    u32 esh_now  = read_eshutter_active();
    u32 cont_now = read_cont_drive_active();

    /* Dynamic CP arming safety gate: keep CP 0x01a53495 disarmed whenever not in Stills+E-Shutter+Cont! */
    u32 want_arm = (u32)precap_should_arm_cp(mode, sm, rec, esh_now, cont_now);
    if (want_arm != d->cp_armed) {
        precap_sync_cp_arm(d, want_arm ? mode : 0u);
    }

    int edge = 0;
    if (s1_now   && !d->prev_s1_held)   { d->s1_edges++;       edge = 1; }
    if (s2_now   && !d->prev_s2_held)   { d->s2_edges++;       edge = 1; }
    if (afon_now && !d->prev_afon_held) { d->afon_edges++;     edge = 1; }
    if (wr_now   && !d->prev_still_wr)  { d->still_wr_edges++; edge = 1; }
    d->prev_s1_held   = s1_now;
    d->prev_s2_held   = s2_now;
    d->prev_afon_held = afon_now;
    d->prev_still_wr  = wr_now;

    d->cp_probe_ticks++;
    if (edge || d->cp_probe_ticks >= 50u) {
        d->cp_probe_ticks = 0u;
        precap_probe_cp_ro(d);
    }

    d->diag_flags = (s1_now   ? 1u  : 0u)
                  | (s2_now   ? 2u  : 0u)
                  | (afon_now ? 4u  : 0u)
                  | (wr_now   ? 8u  : 0u)
                  | (esh_now  ? 16u : 0u)
                  | (cont_now ? 32u : 0u)
                  | (d->cp_armed ? 64u : 0u)
                  | ((st_stat & 0xFFu) << 8u)
                  | (d->cp_probe_ok ? (1u << 16u) : 0u)
                  | ((d->cp_live_94 & 0xFFu) << 24u);

    u32 held    = (mode == 4u) ? afon_now : s1_now;
    u32 prev    = d->prev_trig_held;
    d->prev_trig_held = held;

    if (held != 0u) {
        u32 sid = read_active_sid();
        if (sm == 2u && rec == 0u && precap_is_liveview_sid(sid)) {
            if (prev == 0u) {
                d->hold_ticks = 0u;
                if (esh_now && cont_now) {
                    if (precap_post_ux_toast(UX_PRIO_ACTION, UX_ACCENT_TEAL, 1600u,
                                             precap_buffering_toast_text(mode))) {
                        d->buf_toast_cnt++;
                        d->toast_sent++;
                    }
                    trigger_osd_redraw();
                } else {
                    if (precap_post_ux_toast(UX_PRIO_WARN, UX_ACCENT_GOLD, 2400u,
                                             precap_req_toast_text(mode))) {
                        d->toast_sent++;
                    }
                    trigger_osd_redraw();
                }
            } else if (esh_now && cont_now) {
                d->hold_ticks++;
                if (d->hold_ticks >= PRECAP_HOLD_REFRESH_T) {
                    d->hold_ticks = 0u;
                    if (precap_post_ux_toast(UX_PRIO_ACTION, UX_ACCENT_TEAL, 1600u,
                                             precap_buffering_toast_text(mode))) {
                        d->buf_toast_cnt++;
                        d->toast_sent++;
                    }
                    trigger_osd_redraw();
                }
            }
        }
    } else {
        d->hold_ticks = 0u;
    }

    sleep_ms(PRECAP_POLL_MS);
    return 1;
}
