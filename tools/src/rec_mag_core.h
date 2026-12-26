/*
 * rec_mag_core.h -- Wave 43 Track 1: Live Focus Magnifier During Active Movie Recording
 *                   (`rec_mag_c2_v1`, Default-ON Flagship, Levels 36/37/38)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) -- Pure Integer, 0 Float, 0 libc
 *
 * Architectural Summary (100% Ver. 2.01 Binary-Proven):
 *   - CP (`cpapp-b.bin`) State `0x09` (Normal Movie REC Active, `*(u32*)0x01a52ad4`)
 *     ALREADY registers `PID 0x3019` (`0x00d98318 -> 0x008dcee9 -> [2, 0x65, 0x09]`):
 *     transition `0x09 -> 0x65` (`0x00ed9cde`) locks Imager (`0x0109`) & Video Encoder
 *     (`0x0d09`) 100% untouched, switching ONLY Display Scaler Subsys 2 to `0x4e`
 *     (`SendVDF_SetMonitorFocusMag @ 0x001b9e9c`) and returning `cur_state` immediately
 *     to `0x09` (`0x00ed9cec`) so `PID 0x3000` (MOVIE STOP) remains valid at all times.
 *   - S&Q / HFR states (`0x6e`/`0x6f`) omit `PID 0x3019` (clean reject, 0 assert).
 *   - AP (`appFw.so`) blocks Focus Magnifier during Movie REC at ONE unified availability
 *     predicate (`avail_697 @ 0x01bb60a0`, shared by Menu `0x020D`, Custom Key `0x054B`,
 *     Touch `scr0132 @ 0x020df080`, and Resume `0x01b41bf0`). Downstream launch
 *     (`0x01c30374`, `0x0263280c`, `0x026324c4`, `0x0344a110`, `0x034cf148`, `0x0353a8e8`)
 *     has ZERO RecStatus checks, and `scr0033`/`scr0075` `close_screen` cleanly calls
 *     `0x0260eb3c` (`PID 0x3019 OFF`).
 *
 * Hard Silicon Safety Guards:
 *   - NEVER lifts HAITA in Stills (`sysmode == 2`), Movie Standby (`rec_status == 0`),
 *     Playback (`sysmode == 4`), UVC (`uvc != 0`), or S&Q / HFR / Time-Lapse!
 *   - Double-checks Normal Movie via BOTH Ver. 2.01 bitmasks:
 *       `is_movie_mode` (`appFw.so:0x02d464e4`, mask `0x0801f000u`) AND
 *       `!is_sq_exposure_mode` (`appFw.so:0x02d465d0`, mask `0x103e0000u`)!
 *   - Row 3 (`CP 0x09->0x65 Probe`) is 100% READ-ONLY (0 CP writes, 0 AP HAITA lift).
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef WAVE43_REC_MAG_CORE_H
#define WAVE43_REC_MAG_CORE_H

#include "natv_card_bus.h"

typedef __UINT8_TYPE__  rmag_u8;
typedef __UINT16_TYPE__ rmag_u16;
typedef __UINT32_TYPE__ rmag_u32;
typedef __INT32_TYPE__  rmag_i32;
typedef __UINT64_TYPE__ rmag_u64;

#ifndef NATV_SRC_REC_MAG
#define NATV_SRC_REC_MAG           56u
#endif

#define RMAG_MAGIC                 0x47414D52u /* 'RMAG' */
#define RMAG_VERSION               1u
#define RMAG_NROWS                 4u

/* 4 Radio-List Rows on exclusive dead donor leaf 0x05AB4BC8 (didx=0x059F, grp=1425) */
#define RMAG_ROW_OFF               0u /* Off (restores stock AP HAITA, clears HUD) */
#define RMAG_ROW_AUTO              1u /* REC Punch-In (Auto) */
#define RMAG_ROW_PILL              2u /* REC Mag + HUD Pill (NATV_PF_SHOW_REC) */
#define RMAG_ROW_PROBE             3u /* CP 0x09->0x65 Probe (100% read-only card!) */

/* Worker lifecycle states */
#define RMAG_WORKER_STOPPED        0u
#define RMAG_WORKER_STARTING       1u
#define RMAG_WORKER_RUNNING        2u
#define RMAG_TICK_MS               100u /* 10 Hz HUD / state tracker */

/* Exact Ver. 2.01 appFw.so SystemMode (`0x0285F040 -> 0x07E5D428`) */
#define RMAG_SYSMODE_STILL         2u
#define RMAG_SYSMODE_MOVIE         3u
#define RMAG_SYSMODE_PLAYBACK      4u

/* Exact Ver. 2.01 appFw.so Exposure/Shoot Mode bitmasks (`0x0287A4D0 -> 0x07E825F0`):
 *   - `is_movie_mode` (`appFw.so:0x02d464e4`): bits 12..16 & 27 = Normal Movie ONLY
 *   - `is_sq_exposure_mode` (`appFw.so:0x02d465d0`): bits 17..21 & 28 = S&Q / HFR Motion */
#define RMAG_NORMAL_MOVIE_MASK     0x0801F000u
#define RMAG_SQ_EXPOSURE_MASK      0x103E0000u
#define RMAG_SHOOT_MODE_MAX        29u

/* Exact Ver. 2.01 appFw.so Focus Magnifier Screen IDs (SID 15..20 = scr0033, SID 21 = scr0075) */
#define RMAG_MAG_SID_LO            15u
#define RMAG_MAG_SID_HI            21u

/* Exact Ver. 2.01 appFw.so `VAL_focus_magnification_mode` (`0x02860710 -> 0x07E65678`) */
#define RMAG_FMAG_OFF              0u
#define RMAG_FMAG_MAG0             1u /* 1.0x framing box */
#define RMAG_FMAG_MAG1             2u /* 4.0x / 5.9x punch-in */
#define RMAG_FMAG_MAG2             3u /* High punch-in */

/* Exact Ver. 2.01 CP `s_path_selector` live state register (`*(u32*)0x01a52ad4`, read-only!) */
#define RMAG_CP_STATE_VA           0x01A52AD4u
#define RMAG_CP_RAM_LO             0x00108000u
#define RMAG_CP_RAM_HI             0x04000000u
#define RMAG_AP_RAM_LO             0x040000000ULL
#define RMAG_AP_RAM_HI             0x100000000ULL

#define RMAG_CP_ST_STILL_LV        0x02u
#define RMAG_CP_ST_MOVIE_STBY      0x08u
#define RMAG_CP_ST_MOVIE_REC       0x09u
#define RMAG_CP_ST_STILL_MAG       0x1Cu
#define RMAG_CP_ST_MOVIE_STBY_MAG  0x64u
#define RMAG_CP_ST_MOVIE_REC_MAG   0x65u
#define RMAG_CP_ST_SQ_STBY         0x6Eu
#define RMAG_CP_ST_SQ_REC          0x6Fu
#define RMAG_CP_ST_UNKNOWN         0xFFFFFFFFu

/* Pure-integer HAITA decision outcome codes */
#define RMAG_DEC_STOCK_OFF         0u /* Off / Probe / Shutdown -> stock HAITA */
#define RMAG_DEC_LIFT_ALLOW        1u /* Normal Movie REC Active -> lift HAITA (return 0!) */
#define RMAG_DEC_STOCK_NOT_MOVIE   2u /* Stills / Playback / Unknown sysmode -> stock */
#define RMAG_DEC_STOCK_NOT_REC     3u /* Movie Standby (RecStatus idle) -> stock */
#define RMAG_DEC_STOCK_SQ_REFUSED  4u /* S&Q / HFR / Time-Lapse -> STRICT REFUSE! */
#define RMAG_DEC_STOCK_UVC_REFUSED 5u /* UVC Streaming active -> stock */

/* Live status snapshot for HUD pill, MOVIE STOP tracking, and read-only Probe card */
typedef struct {
    rmag_u32 mode;
    rmag_u32 shutdown;
    rmag_u32 sysmode;
    rmag_u32 rec_status;
    rmag_u32 smode;
    rmag_u32 uvc_mode;
    rmag_u32 focus_mag_mode;
    rmag_u32 prm697_inh;   /* Stock *(u8*)(0x07E70BA0 + 0x14): 0=AVAIL, 1=INHIBITED */
    rmag_u32 prm604_inh;   /* Stock *(u8*)(0x07E6F5F0 + 0x14): 0=AVAIL, 1=INHIBITED */
    rmag_u32 active_sid;
    rmag_u32 cp_state;     /* RMAG_CP_ST_UNKNOWN if unread/N/A */
    rmag_u32 cp_valid;     /* 1 if live CP DMA read succeeded */
    rmag_u32 prologues_ok; /* 1 if all Ver. 2.01 getter prologues verified */
} rmag_snap_t;

/* Pure-integer state machine tracking active REC punch-ins and clean MOVIE STOP exits */
typedef struct {
    rmag_u32 prev_rec_active;
    rmag_u32 mag_active_during_rec;
    rmag_u32 rec_stop_exits;
    rmag_u32 live_punch_ins;
    rmag_u32 pill_state;   /* 0=none, 1=READY, 2=LIVE, 3=S&Q_OFF */
} rmag_sm_t;

/* Double-checked Ver. 2.01 Normal Movie & S&Q exposure mode classifiers */
static inline int rmag_is_normal_movie_mode(rmag_u32 smode) {
    return (smode <= RMAG_SHOOT_MODE_MAX &&
            (((RMAG_NORMAL_MOVIE_MASK >> smode) & 1u) != 0u)) ? 1 : 0;
}

static inline int rmag_is_sq_mode(rmag_u32 smode) {
    return (smode <= RMAG_SHOOT_MODE_MAX &&
            (((RMAG_SQ_EXPOSURE_MASK >> smode) & 1u) != 0u)) ? 1 : 0;
}

/* Exact Ver. 2.01 RecStatus (`0x0285C1E0 -> 0x07E54C38`, switch @ `0x025436C0`):
 *   0, 3, 4 = idle / standby / post; 1, 2 = active recording! */
static inline int rmag_is_rec_active(rmag_u32 rec_status) {
    return (rec_status == 1u || rec_status == 2u) ? 1 : 0;
}

static inline int rmag_is_mag_sid(rmag_u32 sid) {
    return (sid >= RMAG_MAG_SID_LO && sid <= RMAG_MAG_SID_HI) ? 1 : 0;
}

static inline int rmag_is_liveview_sid(rmag_u32 sid) {
    if (sid < 32u) {
        return (((1u << sid) & 0x00001FDFu) != 0u) ? 1 : 0;
    }
    return (sid == 225u || sid == 226u || sid == 0x343u) ? 1 : 0;
}

/* Lock-free ScreenManager z-order reader matching appFw 0x1E4BD4C */
static inline rmag_u32 rmag_resolve_scrmgr_top_sid(const volatile rmag_u64 *view9,
                                                   const volatile rmag_u64 *ctrl3,
                                                   const volatile rmag_u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4B7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        rmag_u32 s2 = sid3[2];
        return (s2 < 0x4B7u && !rmag_is_liveview_sid(s2)) ? s2 : 0x4B7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        rmag_u32 s1 = sid3[1];
        return (s1 < 0x4B7u && !rmag_is_liveview_sid(s1)) ? s1 : 0x31Au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        rmag_u32 s0 = sid3[0];
        return (s0 < 0x4B7u && !rmag_is_liveview_sid(s0)) ? s0 : 0x2E1u;
    }
    if (ctrl3[0] != 0ULL) {
        return sid3[0];
    }
    return 0x4B7u;
}

/* Core silicon-safety decision gate for `avail_697` (`0x01BB60A0`) hook.
 * Returns RMAG_DEC_LIFT_ALLOW (1) ONLY when EVERY safety condition holds! */
static inline rmag_u32 rmag_eval_haita_gate(rmag_u32 mode,
                                            rmag_u32 shutdown,
                                            rmag_u32 prologues_ok,
                                            rmag_u32 sysmode,
                                            rmag_u32 rec_status,
                                            rmag_u32 smode,
                                            rmag_u32 uvc_mode) {
    if (shutdown != 0u || prologues_ok == 0u) return RMAG_DEC_STOCK_OFF;
    if (mode != RMAG_ROW_AUTO && mode != RMAG_ROW_PILL) return RMAG_DEC_STOCK_OFF;
    if (sysmode != RMAG_SYSMODE_MOVIE) return RMAG_DEC_STOCK_NOT_MOVIE;
    if (uvc_mode != 0u) return RMAG_DEC_STOCK_UVC_REFUSED;
    /* Strict double-checked S&Q / HFR / Time-Lapse refusal BEFORE checking rec! */
    if (rmag_is_sq_mode(smode) || !rmag_is_normal_movie_mode(smode)) {
        return RMAG_DEC_STOCK_SQ_REFUSED;
    }
    if (!rmag_is_rec_active(rec_status)) return RMAG_DEC_STOCK_NOT_REC;
    return RMAG_DEC_LIFT_ALLOW;
}

static inline int rmag_should_lift_haita(const rmag_snap_t *s) {
    if (!s) return 0;
    return (rmag_eval_haita_gate(s->mode, s->shutdown, s->prologues_ok,
                                 s->sysmode, s->rec_status, s->smode,
                                 s->uvc_mode) == RMAG_DEC_LIFT_ALLOW) ? 1 : 0;
}

/* Step the MOVIE STOP & live HUD pill state machine (pure integer, 0 side effects).
 * Returns 1 when a clean MOVIE STOP exit from active REC Focus Mag occurred on this tick. */
static inline int rmag_sm_step(rmag_sm_t *sm, const rmag_snap_t *s) {
    if (!sm || !s) return 0;
    int rec_now = rmag_is_rec_active(s->rec_status);
    int mag_now = (s->focus_mag_mode != RMAG_FMAG_OFF || rmag_is_mag_sid(s->active_sid)) ? 1 : 0;
    int stop_exit = 0;

    if (s->shutdown != 0u || (s->mode != RMAG_ROW_AUTO && s->mode != RMAG_ROW_PILL)) {
        sm->prev_rec_active       = (rmag_u32)rec_now;
        sm->mag_active_during_rec = 0u;
        sm->pill_state            = 0u;
        return 0;
    }

    if (rec_now && rmag_is_normal_movie_mode(s->smode) && !rmag_is_sq_mode(s->smode) &&
        s->sysmode == RMAG_SYSMODE_MOVIE && s->uvc_mode == 0u) {
        if (mag_now) {
            if (sm->mag_active_during_rec == 0u) {
                sm->live_punch_ins++;
            }
            sm->mag_active_during_rec = 1u;
        } else {
            sm->mag_active_during_rec = 0u;
        }
    } else if (sm->prev_rec_active != 0u && !rec_now) {
        if (sm->mag_active_during_rec != 0u || mag_now) {
            sm->rec_stop_exits++;
            stop_exit = 1;
        }
        sm->mag_active_during_rec = 0u;
    } else if (!rec_now) {
        sm->mag_active_during_rec = 0u;
    }

    sm->prev_rec_active = (rmag_u32)rec_now;

    if (s->mode == RMAG_ROW_PILL) {
        if (s->sysmode == RMAG_SYSMODE_MOVIE &&
            (rmag_is_sq_mode(s->smode) || !rmag_is_normal_movie_mode(s->smode))) {
            sm->pill_state = 3u;
        } else if (rec_now && mag_now && rmag_is_normal_movie_mode(s->smode) &&
                   !rmag_is_sq_mode(s->smode)) {
            sm->pill_state = 2u; /* REC MAG * LIVE */
        } else {
            sm->pill_state = 1u; /* REC MAG * READY */
        }
    } else {
        sm->pill_state = 0u;
    }
    return stop_exit;
}

/* Pure-integer string helpers (0 libc, 0 printf, 0 pointer tables in .data.rel.ro!) */
static inline rmag_u32 rmag_append_str(char *dst, rmag_u32 pos, rmag_u32 cap, const char *src) {
    if (!dst || !src || cap == 0u) return pos;
    while (*src && pos + 1u < cap) {
        dst[pos++] = *src++;
    }
    dst[pos] = '\0';
    return pos;
}

static inline char rmag_hex_ch(rmag_u32 nib) {
    rmag_u32 n = nib & 0xFu;
    return (n < 10u) ? (char)('0' + n) : (char)('A' + (n - 10u));
}

static inline rmag_u32 rmag_append_hex2(char *dst, rmag_u32 pos, rmag_u32 cap, rmag_u32 v) {
    if (pos + 2u < cap) {
        dst[pos++] = rmag_hex_ch(v >> 4u);
        dst[pos++] = rmag_hex_ch(v);
        dst[pos]   = '\0';
    }
    return pos;
}

static inline rmag_u32 rmag_append_hex3(char *dst, rmag_u32 pos, rmag_u32 cap, rmag_u32 v) {
    if (pos + 3u < cap) {
        dst[pos++] = rmag_hex_ch(v >> 8u);
        dst[pos++] = rmag_hex_ch(v >> 4u);
        dst[pos++] = rmag_hex_ch(v);
        dst[pos]   = '\0';
    }
    return pos;
}

static inline rmag_u32 rmag_append_u32(char *dst, rmag_u32 pos, rmag_u32 cap, rmag_u32 v) {
    char tmp[12];
    rmag_u32 n = 0u;
    if (v == 0u) {
        if (pos + 1u < cap) { dst[pos++] = '0'; dst[pos] = '\0'; }
        return pos;
    }
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u && pos + 1u < cap) {
        dst[pos++] = tmp[--n];
    }
    dst[pos] = '\0';
    return pos;
}

/* Append human-readable CP s_path_selector state tag (0 pointer tables!) */
static inline rmag_u32 rmag_append_cp_state_tag(char *dst, rmag_u32 pos, rmag_u32 cap, rmag_u32 st) {
    if (st == RMAG_CP_ST_STILL_LV)       return rmag_append_str(dst, pos, cap, "STILL LV");
    if (st == RMAG_CP_ST_MOVIE_STBY)     return rmag_append_str(dst, pos, cap, "MOV STBY");
    if (st == RMAG_CP_ST_MOVIE_REC)      return rmag_append_str(dst, pos, cap, "MOV REC");
    if (st == RMAG_CP_ST_STILL_MAG)      return rmag_append_str(dst, pos, cap, "STILL MAG");
    if (st == RMAG_CP_ST_MOVIE_STBY_MAG) return rmag_append_str(dst, pos, cap, "STBY MAG");
    if (st == RMAG_CP_ST_MOVIE_REC_MAG)  return rmag_append_str(dst, pos, cap, "REC MAG");
    if (st == RMAG_CP_ST_SQ_STBY)        return rmag_append_str(dst, pos, cap, "SQ STBY");
    if (st == RMAG_CP_ST_SQ_REC)         return rmag_append_str(dst, pos, cap, "SQ HFR");
    return rmag_append_str(dst, pos, cap, "OTHER");
}

/* Format Row 2 persistent NATV corner pill (<= 19 chars, NATV_PF_SHOW_REC).
 * Returns 1 if a pill should be shown, 0 if pill should be cleared. */
static inline int rmag_format_pill(rmag_u32 pill_state, char out[NATV_PILL_TEXT_CAP], rmag_u32 *out_accent) {
    if (!out || !out_accent) return 0;
    out[0] = '\0';
    if (pill_state == 2u) {
        natv_copy_str(out, NATV_PILL_TEXT_CAP, "REC MAG * LIVE");
        *out_accent = NATV_ACCENT_TEAL;
        return 1;
    }
    if (pill_state == 1u) {
        natv_copy_str(out, NATV_PILL_TEXT_CAP, "REC MAG * READY");
        *out_accent = NATV_ACCENT_CYAN;
        return 1;
    }
    if (pill_state == 3u) {
        natv_copy_str(out, NATV_PILL_TEXT_CAP, "REC MAG * S&Q OFF");
        *out_accent = NATV_ACCENT_GOLD;
        return 1;
    }
    *out_accent = NATV_ACCENT_SLATE;
    return 0;
}

/* Format Row 3 100% read-only NATV_KIND_CARD_CENTER diagnostic probe card */
static inline void rmag_format_probe_card(const rmag_snap_t *s,
                                          rmag_u32 probe_reads,
                                          rmag_u32 haita_lifts,
                                          struct natv_card *out) {
    if (!s || !out) return;
    natv_zero_card(out);
    out->src_id   = NATV_SRC_REC_MAG;
    out->kind     = NATV_KIND_CARD_CENTER;
    out->accent   = (s->cp_valid && (s->cp_state == RMAG_CP_ST_MOVIE_REC ||
                                     s->cp_state == RMAG_CP_ST_MOVIE_REC_MAG))
                    ? NATV_ACCENT_TEAL : NATV_ACCENT_CYAN;
    out->flags    = NATV_F_DISMISS_MENU | NATV_F_HOLD_IN_CLEAN;
    out->ttl_ms   = 0u;
    out->prog_cur = probe_reads;
    out->prog_max = haita_lifts;

    natv_copy_str(out->title, NATV_TITLE_CAP, "REC MAG CP 0x09->0x65 PROBE");

    rmag_u32 p = 0u;
    p = rmag_append_str(out->line1, p, NATV_LINE_CAP, "CP 1A52AD4: ");
    if (s->cp_valid) {
        p = rmag_append_str(out->line1, p, NATV_LINE_CAP, "0x");
        p = rmag_append_hex2(out->line1, p, NATV_LINE_CAP, s->cp_state);
        p = rmag_append_str(out->line1, p, NATV_LINE_CAP, " ");
        p = rmag_append_cp_state_tag(out->line1, p, NATV_LINE_CAP, s->cp_state);
        if (s->cp_state == RMAG_CP_ST_MOVIE_REC || s->cp_state == RMAG_CP_ST_MOVIE_STBY) {
            p = rmag_append_str(out->line1, p, NATV_LINE_CAP, " 3019:OK");
        } else if (s->cp_state == RMAG_CP_ST_SQ_STBY || s->cp_state == RMAG_CP_ST_SQ_REC) {
            p = rmag_append_str(out->line1, p, NATV_LINE_CAP, " 3019:NO");
        }
    } else {
        p = rmag_append_str(out->line1, p, NATV_LINE_CAP, "DMA IDLE (RO)");
    }

    p = 0u;
    p = rmag_append_str(out->line2, p, NATV_LINE_CAP, "AP SM=");
    p = rmag_append_u32(out->line2, p, NATV_LINE_CAP, s->sysmode);
    p = rmag_append_str(out->line2, p, NATV_LINE_CAP, " REC=");
    p = rmag_append_u32(out->line2, p, NATV_LINE_CAP, s->rec_status);
    p = rmag_append_str(out->line2, p, NATV_LINE_CAP, " ");
    if (rmag_is_sq_mode(s->smode)) {
        p = rmag_append_str(out->line2, p, NATV_LINE_CAP, "SQ:BLOCKED");
    } else if (rmag_is_normal_movie_mode(s->smode)) {
        p = rmag_append_str(out->line2, p, NATV_LINE_CAP, "MOV:OK");
    } else {
        p = rmag_append_str(out->line2, p, NATV_LINE_CAP, "NON-MOV");
    }
    p = rmag_append_str(out->line2, p, NATV_LINE_CAP, " S=");
    p = rmag_append_u32(out->line2, p, NATV_LINE_CAP, s->smode);

    p = 0u;
    p = rmag_append_str(out->line3, p, NATV_LINE_CAP, "H697=");
    p = rmag_append_u32(out->line3, p, NATV_LINE_CAP, s->prm697_inh);
    p = rmag_append_str(out->line3, p, NATV_LINE_CAP, " H604=");
    p = rmag_append_u32(out->line3, p, NATV_LINE_CAP, s->prm604_inh);
    p = rmag_append_str(out->line3, p, NATV_LINE_CAP, " FMAG=");
    p = rmag_append_u32(out->line3, p, NATV_LINE_CAP, s->focus_mag_mode);
    p = rmag_append_str(out->line3, p, NATV_LINE_CAP, " SID=0x");
    p = rmag_append_hex3(out->line3, p, NATV_LINE_CAP, s->active_sid);

    natv_copy_str(out->hints, NATV_HINTS_CAP, "100% READ-ONLY * [MENU] CLOSE * 0 WRITES");
}

#endif /* WAVE43_REC_MAG_CORE_H */
