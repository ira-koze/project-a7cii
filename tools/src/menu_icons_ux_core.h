/*
 * menu_icons_ux_core.h — Pure Freestanding Core for Wave 33 Custom Menu Icons & Daily UX Craft
 *                        (`menu_icons_ux_c2_v1`, Sony ILCE-7CM2 Ver. 2.01, ARMv8.0 Cortex-A53)
 *
 * 100% RAM-Only, 0 NVRAM, 0 NAND, 0 FP/SIMD, 0 libc, 0 syscalls — compiles identically
 * under AArch64 freestanding PIC (-mgeneral-regs-only) and Host x86_64 / QEMU AArch64 tests.
 *
 * Capabilities:
 *   1. Bespoke Cinema Lab Icon Mapper: 43 curated Ver. 2.01 70x60 UXC icon IDs covering
 *      Container cid=0x008 ("Cinema Lab"), all 16 G01 leaves, all 18 G02 leaves, and all 8
 *      Wave 33 G03 leaves (returning 0 for stock Sony leaves so stock menus stay 100% native).
 *   2. Playback Custom Film-Roll ID Badge: resolves active Film Roll (film_rolls_c2_v1 ABI) +
 *      Creative Look into stock name (PORTRA 400, CLASSIC CHROME, CINESTILL 800T, etc.) and
 *      renders a sleek Leica/Fuji-style badge pill with a bespoke 14x14 RGBA4444/ABGR8888
 *      35mm film-canister bitmap icon on verified Playback screens (sm == 4).
 *   3. 350 ms Double-Tap ISO Button -> Toggle Auto-ISO FSM: deterministic monotonic-ms state
 *      machine on EVENT_FUNC_ISO_SENSITIVITY_ON (0x0216003E) with 25 ms bounce rejection,
 *      350 ms window, 200 ms post-toggle cooldown, saved manual ISO memory, and clean toast text.
 *   4. Simultaneous Histogram + 2-Axis Level Coexistence Planner & OffBitmap Renderers:
 *      pairs Sony's native DISP mode (HISTOGRAM=2 -> draws center 2-Axis Roll/Pitch Level;
 *      LEVEL=3 -> draws bottom-right 128-bin HW Luma Histogram; ALL_INFO=0 in Always Dual ->
 *      draws both cleanly), yielding automatically to cinema_vitals / scope_osd / NO_INFO /
 *      MONITOR_OFF / Swipe Clean View!
 */
#ifndef WAVE33_MENU_ICONS_UX_CORE_H
#define WAVE33_MENU_ICONS_UX_CORE_H

typedef unsigned char      uxer_u8;
typedef unsigned short     uxer_u16;
typedef unsigned int       uxer_u32;
typedef int                uxer_i32;
typedef unsigned long long uxer_u64;
typedef long long          uxer_i64;

#define UXER_MAGIC                   0x52455855u /* 'UXER' */
#define UXER_VERSION                 1u
#define UXER_NROWS                   8u
#define UXER_NONE                    99u

#ifndef UX_SRC_UX_ERGO
#define UX_SRC_UX_ERGO               40u
#endif

/* Feature bitmask stored in uxer_data.feature_mask */
#define UXER_F_ICONS                 (1u << 0) /* Curated Cinema Lab 70x60 Menu Icons */
#define UXER_F_PB_BADGE              (1u << 1) /* Playback Custom Film-Roll ID Badge */
#define UXER_F_ISO_DTAP              (1u << 2) /* 350 ms Double-Tap ISO -> Auto-ISO Toggle */
#define UXER_F_DUAL_DISP             (1u << 3) /* Simultaneous Histogram + 2-Axis Level */
#define UXER_F_ALL                   (UXER_F_ICONS | UXER_F_PB_BADGE | UXER_F_ISO_DTAP | UXER_F_DUAL_DISP)
#define UXER_F_MINIMAL               (UXER_F_ICONS | UXER_F_PB_BADGE)

/* Simultaneous Histogram + 2-Axis Level sub-modes */
#define UXER_DUAL_OFF                0u /* Disabled */
#define UXER_DUAL_AUTO_PAIR          1u /* DISP=Hist -> draw Level; DISP=Level -> draw Hist */
#define UXER_DUAL_ALWAYS_BOTH        2u /* Also draw both on DISP=All Info (0) */

/* Sony Ver. 2.01 PRM_disp_mode_* enum values (verified 0x05825a58 & 0x05825b28) */
#define UXER_DISP_ALL_INFO           0u
#define UXER_DISP_NO_INFO            1u
#define UXER_DISP_HISTOGRAM          2u
#define UXER_DISP_LEVEL              3u
#define UXER_DISP_HISTOGRAM_LEVEL    4u
#define UXER_DISP_FOR_VIEWFINDER     5u
#define UXER_DISP_MONITOR_OFF        6u

/* Sony Ver. 2.01 ISO Event & Screen constants (verified 0x05849xxx & leaf 0x05a112c8) */
#define UXER_EV_ISO_ON               0x0216003Eu /* EVENT_FUNC_ISO_SENSITIVITY_ON */
#define UXER_EV_ISO_OFF              0x0216003Fu /* EVENT_FUNC_ISO_SENSITIVITY_OFF */
#define UXER_EV_NOOP_SENTINEL        0x20000001u
#define UXER_SID_ISO_POPUP           0x00D7u     /* scr7036_0012 ISO selector */

/* 350 ms Double-Tap ISO Timing Parameters */
#define UXER_ISO_DTAP_MIN_MS         25u
#define UXER_ISO_DTAP_WINDOW_MS      350u
#define UXER_ISO_DTAP_COOLDOWN_MS    200u
#define UXER_ISO_MIN_MANUAL_IDX      2u          /* ISO 50 (enum 1 = ISO 40 has en9=0 on a7C II) */
#define UXER_ISO_DEFAULT_MANUAL_IDX  5u          /* ISO 100 (native base ISO on IMX710; 0x04C67038[4]) */
#define UXER_ISO_MAX_IDX             41u         /* ISO 409600 (0x0351D7FC max valid index 0x29) */
#define UXER_ISO_INVALID_IDX         42u         /* 0x2A: Sony "-" unset/inhibited sentinel */

/* 2-Axis Level lock thresholds (0.1 degree units, matching cinema_vitals) */
#define UXER_LVL_LOCK_D10            5           /* +/- 0.5 deg -> Emerald Green */
#define UXER_LVL_AMBER_D10           20          /* +/- 2.0 deg -> Amber Gold */

/* Color palette (RGBA4444: 0xRGBA; converted cleanly to ABGR8888 for fmt==2) */
#define UXER_C_BG_PILL               0x112Du     /* Deep slate frosted backdrop */
#define UXER_C_BG_HIST               0x111Cu     /* Translucent charcoal histogram box */
#define UXER_C_BORDER_GOLD           0xEA3Fu     /* Kodak warm gold */
#define UXER_C_BORDER_TEAL           0x2D9Fu     /* Fuji/Ricoh cinema teal */
#define UXER_C_BORDER_CYAN           0x4CEFu     /* Optics / UX cyan */
#define UXER_C_BORDER_SLATE          0x9ABFu     /* Neutral Sony slate */
#define UXER_C_WHITE                 0xFFFFu
#define UXER_C_MUTED                 0xBBCFu
#define UXER_C_GREEN                 0x2E7Fu     /* Level locked emerald */
#define UXER_C_AMBER                 0xFB2Fu     /* Near-level amber */
#define UXER_C_CRIMSON               0xF34Fu     /* Highlight clip warning */
#define UXER_C_GRID                  0x5679u     /* Subtle 25/50/75% histogram grid */
#define UXER_C_HIST_BAR              0xDEEEu     /* Crisp bright luma bar */
#define UXER_C_HIST_SHADOW           0x89ACu     /* Subtle shadow fill */

/* =========================================================================
 * 1. Curated 43-Entry Ver. 2.01 Cinema Lab Menu Icon Table (all 70x60 UXC!)
 *    Keyed strictly on Ver. 2.01 MenuDataMgr::getItemIconId `mid` (0x03DF5D38
 *    DIDX -> MID mapping; 0 collisions with any stock en9=1 Sony leaf!).
 * ========================================================================= */
typedef struct {
    uxer_u16 mid;
    uxer_u16 pad;
    uxer_u32 icon_id;
} uxer_icon_entry_t;

#define UXER_N_ICON_ENTRIES 43u

static const uxer_icon_entry_t k_uxer_cinema_icons[UXER_N_ICON_ENTRIES] = {
    /* Master Cinema Lab Popup Container */
    { 0x0008u, 0u, 0x0200275Au }, /* cid=0x0008  Cinema Lab Container */
    /* Tab 0 G01: Cinema Lab Video (16 items) */
    { 0x009Au, 0u, 0x02003C34u }, /* didx=0x009A Open Gate               -> Movie File Format */
    { 0x0434u, 0u, 0x02003B52u }, /* didx=0x0441 FF 4K 60p               -> Rec Frame Rate */
    { 0x019Fu, 0u, 0x02002737u }, /* didx=0x01A8 Shutter Mode            -> Var. Shutter */
    { 0x0414u, 0u, 0x02000DE8u }, /* didx=0x0421 De-Squeeze Display      -> Aspect Ratio */
    { 0x0415u, 0u, 0x020023A3u }, /* didx=0x0422 Cinema Scopes           -> Gamma/Waveform Scope Curve */
    { 0x041Fu, 0u, 0x02004879u }, /* didx=0x042C Cinema Frame Guides     -> Aspect Marker */
    { 0x0421u, 0u, 0x02002F73u }, /* didx=0x042E Frame Guide Matte       -> Marker Display */
    { 0x0165u, 0u, 0x020023A6u }, /* didx=0x0166 Composition Grid        -> Grid Line Type */
    { 0x025Au, 0u, 0x02003C3Du }, /* didx=0x0263 Monitor LUT             -> Display LUT */
    { 0x0255u, 0u, 0x02002396u }, /* didx=0x025E Focus Rack A-B          -> AF Transition Speed */
    { 0x0278u, 0u, 0x02002CEEu }, /* didx=0x0281 Cinema HUD              -> Live View Display */
    { 0x002Bu, 0u, 0x0200485Bu }, /* didx=0x002B EVF Debounce            -> Select Finder/Monitor */
    { 0x0432u, 0u, 0x02000DDEu }, /* didx=0x043F Spot AF Size            -> Focus Area */
    { 0x016Du, 0u, 0x02004AA3u }, /* didx=0x0170 Session Snapshot        -> Clip Flag */
    { 0x0171u, 0u, 0x02002F74u }, /* didx=0x0174 Cinema HW Control       -> Finder Frame Rate / HW */
    { 0x03A8u, 0u, 0x02001C78u }, /* didx=0x03B5 Cine FIZ Cue            -> Focus Map */
    /* Tab 0 G02: Cinema Lab Tools (18 items) */
    { 0x0422u, 0u, 0x02002F6Eu }, /* didx=0x042F Film Recipes            -> Picture Profile */
    { 0x0183u, 0u, 0x02002290u }, /* didx=0x018C Film Roll               -> Creative Look */
    { 0x00D3u, 0u, 0x0200483Fu }, /* didx=0x00D4 Pano Crop (XPAN)        -> Crop */
    { 0x0143u, 0u, 0x02000DB0u }, /* didx=0x0144 Stills FX               -> D-Range Optimizer */
    { 0x010Fu, 0u, 0x02002F76u }, /* didx=0x0110 Live Film FX            -> Gamma Display Assist */
    { 0x0447u, 0u, 0x02000DE6u }, /* didx=0x0454 Cinema Textures         -> Soft Skin / Diffusion */
    { 0x012Fu, 0u, 0x020020A3u }, /* didx=0x0130 Pixel Shift             -> Interval Shooting */
    { 0x0290u, 0u, 0x02000DAFu }, /* didx=0x029A Pre-Capture             -> Drive Mode */
    { 0x00A6u, 0u, 0x0200486Bu }, /* didx=0x00A7 Digital Slate           -> TC/UB Disp. Setting */
    { 0x0137u, 0u, 0x02000DECu }, /* didx=0x0138 LCD D65 Cal             -> White Balance */
    { 0x0057u, 0u, 0x02004838u }, /* didx=0x0057 Astro & Macro Lab       -> Enlarge Image / Loupe */
    { 0x043Eu, 0u, 0x02002F7Du }, /* didx=0x044B Motion Lab              -> Shutter Type */
    { 0x0011u, 0u, 0x02004594u }, /* didx=0x0011 BT Wireless Mic         -> Streaming / Wireless */
    { 0x0431u, 0u, 0x02004B01u }, /* didx=0x043E RAW NR Stack            -> NR Shooting Settings */
    { 0x0299u, 0u, 0x02001D05u }, /* didx=0x02A5 Ghost & Spot IRE        -> Metering Mode */
    { 0x03A7u, 0u, 0x02000F65u }, /* didx=0x03B4 Pro Audio Lab           -> Audio Rec Level */
    { 0x03AAu, 0u, 0x0200241Fu }, /* didx=0x03B7 Cinema Vitals           -> Exposure Effect / Vitals */
    { 0x016Cu, 0u, 0x020048EBu }, /* didx=0x016F Shutter Sound           -> Audio Signal (Shooting) */
    /* Tab 0 G03 (0x051E0180, gid=66): Wave 33 Pro Lab (8 items) */
    { 0x0297u, 0u, 0x02002F80u }, /* didx=0x02A3 Bad-Pixel DDX           -> Setup Option / Sensor Remap */
    { 0x016Eu, 0u, 0x02002607u }, /* didx=0x0171 Menu Icons & UX         -> ISO Auto/Manual + UX */
    { 0x00A7u, 0u, 0x02002732u }, /* didx=0x00A8 Auto Subject Recog      -> Recognition Target */
    { 0x025Fu, 0u, 0x02001D02u }, /* didx=0x0268 Focus-Hold Pro          -> Focus Mode */
    { 0x03ABu, 0u, 0x0200162Bu }, /* didx=0x03B8 Lens Unfilter / Burst   -> Focal Length / Lens */
    { 0x0172u, 0u, 0x02002546u }, /* didx=0x0175 Ultra HDR Gain Map      -> HLG Still Image */
    { 0x029Au, 0u, 0x02000DE7u }, /* didx=0x02A6 IBIS Stability Assist   -> SteadyShot */
    { 0x016Fu, 0u, 0x0200483Au }, /* didx=0x0172 Camera Arcade           -> Rating / Arcade Star */
};

static inline uxer_u32 uxer_lookup_menu_icon(uxer_u32 mid, uxer_u32 icons_enabled) {
    if (!icons_enabled || mid == 0u || mid >= 0x500u) return 0u;
    for (uxer_u32 i = 0u; i < UXER_N_ICON_ENTRIES; i++) {
        if ((uxer_u32)k_uxer_cinema_icons[i].mid == mid) {
            return k_uxer_cinema_icons[i].icon_id;
        }
    }
    return 0u;
}

/* =========================================================================
 * 2. Pure String & ISO Formatting Helpers
 * ========================================================================= */
static inline uxer_u32 uxer_append_ch(char *dst, uxer_u32 pos, uxer_u32 cap, char c) {
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos] = '\0';
    }
    return pos;
}

static inline uxer_u32 uxer_append_str(char *dst, uxer_u32 pos, uxer_u32 cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) dst[pos++] = *s++;
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static inline uxer_u32 uxer_append_u32(char *dst, uxer_u32 pos, uxer_u32 cap, uxer_u32 v) {
    char tmp[12];
    uxer_u32 n = 0u;
    if (v == 0u) return uxer_append_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) pos = uxer_append_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static inline uxer_u32 uxer_append_fixed1(char *dst, uxer_u32 pos, uxer_u32 cap, uxer_i32 v10, int plus) {
    uxer_u32 mag;
    if (v10 < 0) {
        pos = uxer_append_ch(dst, pos, cap, '-');
        mag = (uxer_u32)(-(v10 + 1)) + 1u;
    } else {
        if (plus) pos = uxer_append_ch(dst, pos, cap, '+');
        mag = (uxer_u32)v10;
    }
    pos = uxer_append_u32(dst, pos, cap, mag / 10u);
    pos = uxer_append_ch(dst, pos, cap, '.');
    pos = uxer_append_ch(dst, pos, cap, (char)('0' + (mag % 10u)));
    return pos;
}

/* Exact Ver. 2.01 PRM_setting_iso_sensitivity (0x063B) enum table:
 * Verified 100% against appFw+0x04C67038[0..40], ISO leaf 0x05A112C8 rows, & string_english_horizontal.uxc:
 *   0=AUTO, 1=40 (en9=0), 2=50 .. 5=100 .. 14=800 .. 38=204800, 39=256000, 40=320000, 41=409600; 42="-" invalid */
static inline uxer_u32 uxer_iso_idx_to_value(uxer_u32 idx) {
    static const uxer_u32 k_iso_vals[42] = {
        0u,
        40u, 50u, 64u, 80u, 100u, 125u, 160u, 200u, 250u,
        320u, 400u, 500u, 640u, 800u, 1000u, 1250u, 1600u, 2000u,
        2500u, 3200u, 4000u, 5000u, 6400u, 8000u, 10000u, 12800u, 16000u,
        20000u, 25600u, 32000u, 40000u, 51200u, 64000u, 80000u, 102400u, 128000u,
        160000u, 204800u, 256000u, 320000u, 409600u
    };
    return (idx <= UXER_ISO_MAX_IDX) ? k_iso_vals[idx] : 0u;
}

/* Pack exact 15-word PID 0x4029 input matching Ver. 2.01 sequence_set_iso_speed_rate (0x0310BEA8 -> 0x0344DA24):
 * Preserves ALL 13 live Sony PRMs in in[2..14] (ISO Auto Min/Max, Flash Min/Max, ISO Auto Min-SS, etc.)! */
static inline void uxer_pack_iso_4029_in(uxer_u32 out_in[15],
                                         uxer_u32 seq_hdr,
                                         uxer_u32 target_iso,
                                         const uxer_u32 live_prm13[13]) {
    if (!out_in) return;
    out_in[0] = seq_hdr;
    out_in[1] = (target_iso <= UXER_ISO_MAX_IDX) ? target_iso : 0u;
    for (uxer_u32 i = 0u; i < 13u; i++) {
        out_in[2u + i] = live_prm13 ? live_prm13[i] : 0u;
    }
}

static inline uxer_u32 uxer_format_iso_toast(char *out, uxer_u32 cap, uxer_u32 target_idx) {
    if (!out || cap < 16u) return 0u;
    uxer_u32 p = 0u;
    out[0] = '\0';
    if (target_idx == 0u) {
        return uxer_append_str(out, p, cap, "ISO * AUTO");
    }
    p = uxer_append_str(out, p, cap, "ISO * ");
    return uxer_append_u32(out, p, cap, uxer_iso_idx_to_value(target_idx));
}

/* =========================================================================
 * 3. 350 ms Double-Tap ISO Button -> Auto-ISO Toggle State Machine
 * ========================================================================= */
typedef struct {
    uxer_u64 last_tap_ms;
    uxer_u64 last_toggle_ms;
    uxer_u32 saved_manual_iso; /* 1..41, remembers user's manual ISO across Auto toggle */
    uxer_u32 toggle_cnt;
    uxer_u32 single_tap_cnt;
    uxer_u32 bounce_reject_cnt;
} uxer_iso_dtap_fsm_t;

#define UXER_DTAP_NONE         0u /* Passthrough: let Sony handle single tap normally */
#define UXER_DTAP_TO_AUTO      1u /* Double-tap detected: switch Manual -> Auto ISO (0) */
#define UXER_DTAP_TO_MANUAL    2u /* Double-tap detected: switch Auto -> saved Manual ISO */

static inline uxer_u32 uxer_iso_dtap_step(uxer_iso_dtap_fsm_t *fsm,
                                          uxer_u64 now_ms,
                                          uxer_u32 cur_iso_idx,
                                          uxer_u32 *out_target_iso) {
    if (!fsm || !out_target_iso) return UXER_DTAP_NONE;
    *out_target_iso = cur_iso_idx;
    if (cur_iso_idx > UXER_ISO_MAX_IDX) return UXER_DTAP_NONE; /* Reject 0x2A "-" unset/inhibited ISO */

    /* Cooldown after a completed double-tap toggle prevents triple-tap chatter */
    if (fsm->last_toggle_ms != 0ULL && now_ms >= fsm->last_toggle_ms &&
        (now_ms - fsm->last_toggle_ms) < (uxer_u64)UXER_ISO_DTAP_COOLDOWN_MS) {
        fsm->bounce_reject_cnt++;
        return UXER_DTAP_NONE;
    }

    if (fsm->last_tap_ms != 0ULL && now_ms >= fsm->last_tap_ms) {
        uxer_u64 dt = now_ms - fsm->last_tap_ms;
        if (dt < (uxer_u64)UXER_ISO_DTAP_MIN_MS) {
            /* Mechanical key bounce: ignore without clearing first-tap timestamp */
            fsm->bounce_reject_cnt++;
            return UXER_DTAP_NONE;
        }
        if (dt <= (uxer_u64)UXER_ISO_DTAP_WINDOW_MS) {
            /* Valid double-tap within 350 ms! */
            fsm->last_tap_ms    = 0ULL;
            fsm->last_toggle_ms = now_ms;
            fsm->toggle_cnt++;
            if (cur_iso_idx != 0u && cur_iso_idx <= UXER_ISO_MAX_IDX) {
                fsm->saved_manual_iso = cur_iso_idx;
                *out_target_iso       = 0u; /* AUTO ISO */
                return UXER_DTAP_TO_AUTO;
            }
            uxer_u32 restore = fsm->saved_manual_iso;
            if (restore < UXER_ISO_MIN_MANUAL_IDX || restore > UXER_ISO_MAX_IDX) {
                restore = UXER_ISO_DEFAULT_MANUAL_IDX;
            }
            *out_target_iso = restore;
            return UXER_DTAP_TO_MANUAL;
        }
    }

    /* First tap (or previous tap expired > 350 ms ago) */
    fsm->last_tap_ms = now_ms;
    fsm->single_tap_cnt++;
    return UXER_DTAP_NONE;
}

/* =========================================================================
 * 4. Playback Custom Film-Roll ID Resolver & Screen Classifiers
 * ========================================================================= */
/* Verified Ver. 2.01 LiveView shooting screen IDs (LCD 3:2 + EVF 4:3) */
#define UXER_LCD_SID_MASK 0x00805A2Du
#define UXER_EVF_SID_MASK 0x01002412u

static inline uxer_u32 uxer_is_liveview_sid(uxer_u32 sid) {
    if (sid < 32u && ((((UXER_LCD_SID_MASK | UXER_EVF_SID_MASK) >> sid) & 1u) != 0u)) {
        return 1u;
    }
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static inline uxer_u32 uxer_is_evf_sid(uxer_u32 sid) {
    if (sid < 32u && (((UXER_EVF_SID_MASK >> sid) & 1u) != 0u)) return 1u;
    return (sid == 226u) ? 1u : 0u;
}

/* Verified Ver. 2.01 single-image Playback screen IDs from controller_api::get_playback_screen_id:
 *   54/55/60/61 (scr7146_0001 with_info/histo), 65/66/71/72 (scr7282_0001 with_info/histo),
 *   76/77/79/80/82/83 (scr7111_0008..10), 92..97 (scr0262_004), 100/102/103/105 (scr7225_0003),
 *   109/110/112/113 (scr7172), 129/130/135/136 (scr7185_0002), 837 (rep_single_playback).
 *   Strictly excludes unable-to-display/error screens (56,59,67,70,78,81,106,107,111,114,131,134)
 *   and pure no-info screens (57,58,68,69,101,104,132,133) so clean Playback stays unobstructed! */
static inline uxer_u32 uxer_is_playback_badge_sid(uxer_u32 sid) {
    if (sid == 54u || sid == 55u || sid == 60u || sid == 61u) return 1u;
    if (sid == 65u || sid == 66u || sid == 71u || sid == 72u) return 1u;
    if (sid == 76u || sid == 77u || sid == 79u || sid == 80u || sid == 82u || sid == 83u) return 1u;
    if (sid >= 92u && sid <= 97u) return 1u;
    if (sid == 100u || sid == 102u || sid == 103u || sid == 105u) return 1u;
    if (sid == 109u || sid == 110u || sid == 112u || sid == 113u) return 1u;
    if (sid == 129u || sid == 130u || sid == 135u || sid == 136u) return 1u;
    if (sid == 837u) return 1u;
    return 0u;
}

/* Map film_rolls_c2_v1 (cur_roll: 0=Stock, 1=Fuji/Ricoh, 2=Kodak/Cine) + Creative Look (0..18)
 * into a crisp Playback badge label & RGBA4444 border accent color! Returns 0 if suppressed/off. */
static inline uxer_u32 uxer_format_film_badge(uxer_u32 cur_roll,
                                              uxer_u32 cl_val,
                                              uxer_u32 cl_inhibited,
                                              char *out,
                                              uxer_u32 cap,
                                              uxer_u16 *out_accent) {
    if (!out || cap < 24u || !out_accent) return 0u;
    out[0] = '\0';
    *out_accent = UXER_C_BORDER_SLATE;
    if (cl_inhibited || cl_val == 16u || cl_val > 18u) return 0u;

    /* 6 Film-Roll swapped slots: VV2(4)->0, FL(5)->1, FL2(17)->2, FL3(18)->3, IN(6)->4, SH(7)->5 */
    uxer_u32 slot = 0xFFu;
    if      (cl_val == 4u)  slot = 0u;
    else if (cl_val == 5u)  slot = 1u;
    else if (cl_val == 17u) slot = 2u;
    else if (cl_val == 18u) slot = 3u;
    else if (cl_val == 6u)  slot = 4u;
    else if (cl_val == 7u)  slot = 5u;

    if (cur_roll == 1u && slot < 6u) {
        static const char k_fuji[6][24] = {
            "FILM * CLASSIC CHROME",
            "FILM * CLASSIC NEG",
            "FILM * REALA ACE",
            "FILM * NOSTALGIC NEG",
            "FILM * VELVIA 50",
            "FILM * RICOH POSITIVE",
        };
        *out_accent = UXER_C_BORDER_TEAL;
        return uxer_append_str(out, 0u, cap, k_fuji[slot]);
    }
    if (cur_roll == 2u && slot < 6u) {
        static const char k_kodak[6][24] = {
            "FILM * PORTRA 400",
            "FILM * GOLD 200",
            "FILM * KODACHROME 64",
            "FILM * CINESTILL 800T",
            "FILM * EKTAR 100",
            "FILM * AEROCOLOR 2460",
        };
        *out_accent = UXER_C_BORDER_GOLD;
        return uxer_append_str(out, 0u, cap, k_kodak[slot]);
    }

    /* Stock Sony Creative Look fallback (still identifies custom stock look in Playback!) */
    static const char k_sony[19][18] = {
        "LOOK * SONY ST",   "LOOK * SONY PT",   "LOOK * SONY NT",   "LOOK * SONY VV",
        "LOOK * SONY VV2",  "LOOK * SONY FL",   "LOOK * SONY IN",   "LOOK * SONY SH",
        "LOOK * SONY BW",   "LOOK * SONY SE",   "LOOK * CUSTOM 1",  "LOOK * CUSTOM 2",
        "LOOK * CUSTOM 3",  "LOOK * CUSTOM 4",  "LOOK * CUSTOM 5",  "LOOK * CUSTOM 6",
        "",                 "LOOK * SONY FL2",  "LOOK * SONY FL3",
    };
    if (k_sony[cl_val][0] == '\0') return 0u;
    *out_accent = UXER_C_BORDER_SLATE;
    return uxer_append_str(out, 0u, cap, k_sony[cl_val]);
}

/* =========================================================================
 * 5. Simultaneous Histogram + 2-Axis Level Coexistence Planner
 * ========================================================================= */
typedef struct {
    uxer_u32 draw_level;
    uxer_u32 draw_hist;
} uxer_dual_plan_t;

static inline uxer_dual_plan_t uxer_plan_dual_disp(uxer_u32 dual_mode,
                                                   uxer_u32 disp_mode,
                                                   uxer_u32 is_clean_sid,
                                                   uxer_u32 swipe_mute,
                                                   uxer_u32 vitals_level_active,
                                                   uxer_u32 scope_active) {
    uxer_dual_plan_t plan;
    plan.draw_level = 0u;
    plan.draw_hist  = 0u;
    if (dual_mode == UXER_DUAL_OFF || is_clean_sid || swipe_mute) return plan;
    if (disp_mode == UXER_DISP_NO_INFO || disp_mode == UXER_DISP_MONITOR_OFF) return plan;
    if (disp_mode == UXER_DISP_HISTOGRAM_LEVEL) return plan; /* Sony native shows both */

    if (disp_mode == UXER_DISP_HISTOGRAM) {
        /* Sony draws Histogram -> we add our 2-Axis Level (unless cinema_vitals already drew one) */
        if (!vitals_level_active) plan.draw_level = 1u;
    } else if (disp_mode == UXER_DISP_LEVEL) {
        /* Sony draws 2-Axis Level -> we add our 128-bin HW Luma Histogram (unless scope_osd active) */
        if (!scope_active) plan.draw_hist = 1u;
    } else if (dual_mode == UXER_DUAL_ALWAYS_BOTH && disp_mode == UXER_DISP_ALL_INFO) {
        if (!vitals_level_active) plan.draw_level = 1u;
        if (!scope_active)        plan.draw_hist  = 1u;
    }
    return plan;
}

/* =========================================================================
 * 6. Compact 5x7 Font, Bespoke 14x14 Film-Canister Icon & Porter-Duff UNDER
 * ========================================================================= */
static const uxer_u8 k_uxer_font5x7[46][7] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /*  0: ' ' */
    { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E }, /*  1: '0' */
    { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }, /*  2: '1' */
    { 0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F }, /*  3: '2' */
    { 0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E }, /*  4: '3' */
    { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, /*  5: '4' */
    { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E }, /*  6: '5' */
    { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E }, /*  7: '6' */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }, /*  8: '7' */
    { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E }, /*  9: '8' */
    { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C }, /* 10: '9' */
    { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, /* 11: 'A' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E }, /* 12: 'B' */
    { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E }, /* 13: 'C' */
    { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E }, /* 14: 'D' */
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F }, /* 15: 'E' */
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 }, /* 16: 'F' */
    { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F }, /* 17: 'G' */
    { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, /* 18: 'H' */
    { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E }, /* 19: 'I' */
    { 0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C }, /* 20: 'J' */
    { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 }, /* 21: 'K' */
    { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F }, /* 22: 'L' */
    { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 }, /* 23: 'M' */
    { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 }, /* 24: 'N' */
    { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* 25: 'O' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 }, /* 26: 'P' */
    { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D }, /* 27: 'Q' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 }, /* 28: 'R' */
    { 0x0E, 0x11, 0x10, 0x0E, 0x01, 0x11, 0x0E }, /* 29: 'S' */
    { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, /* 30: 'T' */
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* 31: 'U' */
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 }, /* 32: 'V' */
    { 0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11 }, /* 33: 'W' */
    { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 }, /* 34: 'X' */
    { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 }, /* 35: 'Y' */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F }, /* 36: 'Z' */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x06 }, /* 37: '.' */
    { 0x00, 0x06, 0x06, 0x00, 0x06, 0x06, 0x00 }, /* 38: ':' */
    { 0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10 }, /* 39: '/' */
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }, /* 40: '-' */
    { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 }, /* 41: '+' */
    { 0x00, 0x00, 0x06, 0x06, 0x00, 0x00, 0x00 }, /* 42: '*' middle dot */
    { 0x06, 0x09, 0x06, 0x00, 0x00, 0x00, 0x00 }, /* 43: '`' degree */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 }, /* 44: '!' */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }  /* 45: '|' */
};

/* Bespoke 14x12 1-bit Film-Strip / 35mm Canister micro-icon (rendered in accent color) */
static const uxer_u16 k_uxer_icon_film14x12[12] = {
    0x3FFCu, /*  ************  */
    0x2954u, /*  * * * * * *   (sprocket holes) */
    0x3FFCu, /*  ************  */
    0x2004u, /*  *          *  */
    0x27E4u, /*  *  ******  *  */
    0x2424u, /*  *  *    *  *  */
    0x2424u, /*  *  *    *  *  */
    0x27E4u, /*  *  ******  *  */
    0x2004u, /*  *          *  */
    0x3FFCu, /*  ************  */
    0x2954u, /*  * * * * * *   (sprocket holes) */
    0x3FFCu  /*  ************  */
};

static inline uxer_u32 uxer_glyph_idx(char ch) {
    uxer_u8 c = (uxer_u8)ch;
    if (c >= (uxer_u8)'0' && c <= (uxer_u8)'9') return 1u + (uxer_u32)(c - (uxer_u8)'0');
    if (c >= (uxer_u8)'A' && c <= (uxer_u8)'Z') return 11u + (uxer_u32)(c - (uxer_u8)'A');
    if (c >= (uxer_u8)'a' && c <= (uxer_u8)'z') return 11u + (uxer_u32)(c - (uxer_u8)'a');
    if (c == (uxer_u8)'.') return 37u;
    if (c == (uxer_u8)':') return 38u;
    if (c == (uxer_u8)'/') return 39u;
    if (c == (uxer_u8)'-') return 40u;
    if (c == (uxer_u8)'+') return 41u;
    if (c == (uxer_u8)'*' || c == 0xB7u) return 42u;
    if (c == (uxer_u8)'`' || c == 0xB0u) return 43u;
    if (c == (uxer_u8)'!') return 44u;
    if (c == (uxer_u8)'|') return 45u;
    return 0u;
}

static inline uxer_u16 uxer_under_rgba4444(uxer_u16 dst_hud, uxer_u16 src_px) {
    uxer_u32 sa = (uxer_u32)(src_px & 0xFu);
    if (sa == 0u) return dst_hud;
    uxer_u32 da = (uxer_u32)(dst_hud & 0xFu);
    if (da == 0u) return src_px;
    if (da == 15u) return dst_hud; /* Preserve opaque Sony native HUD pixels */
    uxer_u32 sr = (uxer_u32)((src_px >> 12u) & 0xFu);
    uxer_u32 sg = (uxer_u32)((src_px >>  8u) & 0xFu);
    uxer_u32 sb = (uxer_u32)((src_px >>  4u) & 0xFu);
    uxer_u32 dr = (uxer_u32)((dst_hud >> 12u) & 0xFu);
    uxer_u32 dg = (uxer_u32)((dst_hud >>  8u) & 0xFu);
    uxer_u32 db = (uxer_u32)((dst_hud >>  4u) & 0xFu);
    uxer_u32 inv_da = 15u - da;
    uxer_u32 out_a225 = da * 15u + sa * inv_da;
    if (out_a225 == 0u) return 0u;
    uxer_u32 w_dst = da * 15u;
    uxer_u32 w_src = sa * inv_da;
    uxer_u32 half  = out_a225 >> 1u;
    uxer_u32 or4 = (dr * w_dst + sr * w_src + half) / out_a225;
    uxer_u32 og4 = (dg * w_dst + sg * w_src + half) / out_a225;
    uxer_u32 ob4 = (db * w_dst + sb * w_src + half) / out_a225;
    uxer_u32 oa4 = (out_a225 + 7u) / 15u;
    if (or4 > 15u) or4 = 15u;
    if (og4 > 15u) og4 = 15u;
    if (ob4 > 15u) ob4 = 15u;
    if (oa4 > 15u) oa4 = 15u;
    return (uxer_u16)((or4 << 12u) | (og4 << 8u) | (ob4 << 4u) | oa4);
}

static inline uxer_u32 uxer_under_abgr8888(uxer_u32 dst_hud, uxer_u16 src_px) {
    uxer_u32 sa4 = (uxer_u32)(src_px & 0xFu);
    if (sa4 == 0u) return dst_hud;
    uxer_u32 da = (dst_hud >> 24u) & 0xFFu;
    uxer_u32 sr = ((uxer_u32)((src_px >> 12u) & 0xFu)) * 17u;
    uxer_u32 sg = ((uxer_u32)((src_px >>  8u) & 0xFu)) * 17u;
    uxer_u32 sb = ((uxer_u32)((src_px >>  4u) & 0xFu)) * 17u;
    uxer_u32 sa = sa4 * 17u;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;
    if (da == 255u) return dst_hud;
    uxer_u32 dr = dst_hud & 0xFFu;
    uxer_u32 dg = (dst_hud >> 8u) & 0xFFu;
    uxer_u32 db = (dst_hud >> 16u) & 0xFFu;
    uxer_u32 inv_da = 255u - da;
    uxer_u32 out_a = da * 255u + sa * inv_da;
    if (out_a == 0u) return 0u;
    uxer_u32 w_dst = da * 255u;
    uxer_u32 w_src = sa * inv_da;
    uxer_u32 half  = out_a >> 1u;
    uxer_u32 or8 = (dr * w_dst + sr * w_src + half) / out_a;
    uxer_u32 og8 = (dg * w_dst + sg * w_src + half) / out_a;
    uxer_u32 ob8 = (db * w_dst + sb * w_src + half) / out_a;
    uxer_u32 oa8 = (out_a + 127u) / 255u;
    if (or8 > 255u) or8 = 255u;
    if (og8 > 255u) og8 = 255u;
    if (ob8 > 255u) ob8 = 255u;
    if (oa8 > 255u) oa8 = 255u;
    return (oa8 << 24u) | (ob8 << 16u) | (og8 << 8u) | or8;
}

static inline void uxer_put_px(void *virt, uxer_u32 w, uxer_u32 h, uxer_u32 rowpx, uxer_u32 fmt,
                               uxer_i32 x, uxer_i32 y, uxer_u16 rgba4444) {
    if (!virt || x < 0 || y < 0) return;
    uxer_u32 ux = (uxer_u32)x, uy = (uxer_u32)y;
    if (ux >= w || uy >= h) return;
    uxer_u32 off = uy * rowpx + ux;
    if (fmt == 1u) {
        volatile uxer_u16 *p = (volatile uxer_u16 *)virt;
        p[off] = uxer_under_rgba4444(p[off], rgba4444);
    } else if (fmt == 2u) {
        volatile uxer_u32 *p = (volatile uxer_u32 *)virt;
        p[off] = uxer_under_abgr8888(p[off], rgba4444);
    }
}

static inline void uxer_fill_rect(void *virt, uxer_u32 w, uxer_u32 h, uxer_u32 rowpx, uxer_u32 fmt,
                                  uxer_i32 x0, uxer_i32 y0, uxer_i32 rw, uxer_i32 rh, uxer_u16 col) {
    if (rw <= 0 || rh <= 0) return;
    for (uxer_i32 dy = 0; dy < rh; dy++) {
        for (uxer_i32 dx = 0; dx < rw; dx++) {
            uxer_put_px(virt, w, h, rowpx, fmt, x0 + dx, y0 + dy, col);
        }
    }
}

static inline void uxer_draw_text(void *virt, uxer_u32 w, uxer_u32 h, uxer_u32 rowpx, uxer_u32 fmt,
                                  uxer_i32 x, uxer_i32 y, const char *s, uxer_u32 scale, uxer_u16 col) {
    if (!s || scale == 0u) return;
    uxer_i32 cx = x;
    uxer_i32 adv = (uxer_i32)(6u * scale);
    while (*s) {
        uxer_u32 gi = uxer_glyph_idx(*s++);
        for (uxer_u32 gy = 0u; gy < 7u; gy++) {
            uxer_u8 bits = k_uxer_font5x7[gi][gy];
            for (uxer_u32 gx = 0u; gx < 5u; gx++) {
                if ((bits & (uxer_u8)(1u << (4u - gx))) != 0u) {
                    uxer_fill_rect(virt, w, h, rowpx, fmt,
                                   cx + (uxer_i32)(gx * scale), y + (uxer_i32)(gy * scale),
                                   (uxer_i32)scale, (uxer_i32)scale, col);
                }
            }
        }
        cx += adv;
    }
}

/* =========================================================================
 * 7. OffBitmap Renderers (Playback Film-Roll Badge, 2-Axis Level, HW Hist)
 * ========================================================================= */
static inline uxer_u32 uxer_render_playback_film_badge(void *virt, uxer_u32 w, uxer_u32 h,
                                                       uxer_u32 rowpx, uxer_u32 fmt,
                                                       const char *label, uxer_u16 accent) {
    if (!virt || !label || label[0] == '\0' || w < 320u || h < 240u) return 0u;
    uxer_u32 slen = 0u;
    while (label[slen] != '\0' && slen < 32u) slen++;
    if (slen == 0u) return 0u;

    uxer_u32 sc = (w >= 960u) ? 2u : 1u; /* 1x on 640x480 LCD, 2x on 1024x768 EVF */
    uxer_i32 icon_w = (uxer_i32)(14u * sc);
    uxer_i32 icon_h = (uxer_i32)(12u * sc);
    uxer_i32 pad_x  = (uxer_i32)(6u * sc);
    uxer_i32 pad_y  = (uxer_i32)(4u * sc);
    uxer_i32 gap_x  = (uxer_i32)(5u * sc);
    uxer_i32 text_w = (uxer_i32)(slen * 6u * sc);
    uxer_i32 box_w  = pad_x + icon_w + gap_x + text_w + pad_x;
    uxer_i32 box_h  = icon_h + 2 * pad_y;
    uxer_i32 x0     = (uxer_i32)(14u * sc);
    uxer_i32 y0     = (uxer_i32)(40u * sc); /* Safely below Sony Playback top info strip */
    if (x0 + box_w >= (uxer_i32)w) box_w = (uxer_i32)w - x0 - 4;
    if (box_w < 24) return 0u;

    /* Frosted dark backdrop + crisp accent left bar + hairline border */
    uxer_fill_rect(virt, w, h, rowpx, fmt, x0, y0, box_w, box_h, UXER_C_BG_PILL);
    uxer_fill_rect(virt, w, h, rowpx, fmt, x0, y0, (uxer_i32)(3u * sc), box_h, accent);
    uxer_fill_rect(virt, w, h, rowpx, fmt, x0, y0, box_w, 1, accent);
    uxer_fill_rect(virt, w, h, rowpx, fmt, x0, y0 + box_h - 1, box_w, 1, accent);
    uxer_fill_rect(virt, w, h, rowpx, fmt, x0 + box_w - 1, y0, 1, box_h, accent);

    /* Bespoke 14x12 35mm film-canister bitmap icon */
    uxer_i32 ix0 = x0 + pad_x;
    uxer_i32 iy0 = y0 + pad_y;
    for (uxer_u32 ry = 0u; ry < 12u; ry++) {
        uxer_u16 rowbits = k_uxer_icon_film14x12[ry];
        for (uxer_u32 rx = 0u; rx < 14u; rx++) {
            if ((rowbits & (uxer_u16)(1u << (13u - rx))) != 0u) {
                uxer_fill_rect(virt, w, h, rowpx, fmt,
                               ix0 + (uxer_i32)(rx * sc), iy0 + (uxer_i32)(ry * sc),
                               (uxer_i32)sc, (uxer_i32)sc, accent);
            }
        }
    }

    /* Crisp film stock name */
    uxer_i32 tx = ix0 + icon_w + gap_x;
    uxer_i32 ty = y0 + (box_h - (uxer_i32)(7u * sc)) / 2;
    uxer_draw_text(virt, w, h, rowpx, fmt, tx, ty, label, sc, UXER_C_WHITE);
    return 1u;
}

/* Crisp center-frame 2-Axis Roll + Pitch Horizon Level (0 FP! Safe alongside Sony Histogram!) */
static inline uxer_u32 uxer_render_2axis_level(void *virt, uxer_u32 w, uxer_u32 h,
                                               uxer_u32 rowpx, uxer_u32 fmt,
                                               uxer_i32 roll_d10, uxer_i32 pitch_d10) {
    if (!virt || w < 320u || h < 240u) return 0u;
    uxer_u32 sc = (w >= 960u) ? 2u : 1u;
    uxer_i32 cx = (uxer_i32)(w / 2u);
    uxer_i32 cy = (uxer_i32)(h / 2u);
    uxer_i32 half_w = (uxer_i32)(64u * sc);
    uxer_i32 gap    = (uxer_i32)(14u * sc);

    uxer_i32 ar = (roll_d10  < 0) ? -roll_d10  : roll_d10;
    uxer_i32 ap = (pitch_d10 < 0) ? -pitch_d10 : pitch_d10;
    uxer_u16 col = (ar <= UXER_LVL_LOCK_D10 && ap <= UXER_LVL_LOCK_D10)
                       ? UXER_C_GREEN
                       : ((ar <= UXER_LVL_AMBER_D10 && ap <= UXER_LVL_AMBER_D10)
                              ? UXER_C_AMBER
                              : UXER_C_WHITE);

    /* Fixed reference horizon ticks (left & right outer brackets) */
    uxer_fill_rect(virt, w, h, rowpx, fmt, cx - half_w - (uxer_i32)(10u * sc), cy, (uxer_i32)(8u * sc), (uxer_i32)sc, UXER_C_MUTED);
    uxer_fill_rect(virt, w, h, rowpx, fmt, cx + half_w + (uxer_i32)(2u * sc),  cy, (uxer_i32)(8u * sc), (uxer_i32)sc, UXER_C_MUTED);

    /* Pitch vertical offset clamped to +/- 24*sc px (~1.5 deg per px) */
    uxer_i32 py_off = (pitch_d10 * (uxer_i32)sc) / 15;
    if (py_off >  (uxer_i32)(24u * sc)) py_off =  (uxer_i32)(24u * sc);
    if (py_off < -(uxer_i32)(24u * sc)) py_off = -(uxer_i32)(24u * sc);

    /* Roll slope clamped to +/- 30 deg (~sin(theta)*1024 linear approx: 17.87 * deg, ~18/deg10*10) */
    uxer_i32 rc = roll_d10;
    if (rc >  300) rc =  300;
    if (rc < -300) rc = -300;
    uxer_i32 slope_q10 = (rc * 18) / 10; /* ~tan(roll)*1024 for small-to-medium angles */

    for (uxer_i32 dx = -half_w; dx <= half_w; dx++) {
        if (dx > -gap && dx < gap) continue;
        uxer_i32 dy = (dx * slope_q10) >> 10;
        uxer_fill_rect(virt, w, h, rowpx, fmt, cx + dx, cy + py_off + dy, 1, (uxer_i32)(2u * sc), col);
    }

    /* Center pitch crosshair diamond */
    uxer_fill_rect(virt, w, h, rowpx, fmt, cx - (uxer_i32)(4u * sc), cy + py_off, (uxer_i32)(9u * sc), (uxer_i32)sc, col);
    uxer_fill_rect(virt, w, h, rowpx, fmt, cx, cy + py_off - (uxer_i32)(3u * sc), (uxer_i32)sc, (uxer_i32)(7u * sc), col);

    /* Compact numeric readout directly below center level */
    char txt[24];
    uxer_u32 p = 0u;
    txt[0] = '\0';
    p = uxer_append_ch(txt, p, sizeof(txt), 'R');
    p = uxer_append_fixed1(txt, p, sizeof(txt), roll_d10, 1);
    p = uxer_append_ch(txt, p, sizeof(txt), '`');
    p = uxer_append_str(txt, p, sizeof(txt), " P");
    p = uxer_append_fixed1(txt, p, sizeof(txt), pitch_d10, 1);
    p = uxer_append_ch(txt, p, sizeof(txt), '`');
    uxer_i32 tw = (uxer_i32)(p * 6u * sc);
    uxer_fill_rect(virt, w, h, rowpx, fmt, cx - tw / 2 - (uxer_i32)(3u * sc),
                   cy + (uxer_i32)(28u * sc), tw + (uxer_i32)(6u * sc), (uxer_i32)(11u * sc), UXER_C_BG_PILL);
    uxer_draw_text(virt, w, h, rowpx, fmt, cx - tw / 2, cy + (uxer_i32)(30u * sc), txt, sc, col);
    return 1u;
}

/* Crisp 128-bin Real-Time Hardware Luma Histogram (0 DMA, 0 FP! Safe alongside Sony 2-Axis Level!) */
static inline uxer_u32 uxer_render_hw_histogram(void *virt, uxer_u32 w, uxer_u32 h,
                                                uxer_u32 rowpx, uxer_u32 fmt,
                                                const uxer_u16 bins[128]) {
    if (!virt || !bins || w < 320u || h < 240u) return 0u;
    uxer_u32 sc = (w >= 960u) ? 2u : 1u;
    uxer_i32 bw = (uxer_i32)(128u * sc);
    uxer_i32 bh = (uxer_i32)(52u * sc);
    uxer_i32 x0 = (uxer_i32)w - bw - (uxer_i32)(18u * sc);
    uxer_i32 y0 = (uxer_i32)h - bh - (uxer_i32)(56u * sc); /* Safely above Sony bottom exposure bar */
    if (x0 < 8 || y0 < 8) return 0u;

    /* Find peak count across bins 2..125 (avoid 0/255 rail spikes crushing midtone visibility) */
    uxer_u32 peak = 1u;
    uxer_u32 total = 0u;
    for (uxer_u32 i = 0u; i < 128u; i++) {
        uxer_u32 v = (uxer_u32)bins[i];
        total += v;
        if (i >= 2u && i <= 125u && v > peak) peak = v;
    }
    if (peak < 8u) {
        for (uxer_u32 i = 0u; i < 128u; i++) {
            if ((uxer_u32)bins[i] > peak) peak = (uxer_u32)bins[i];
        }
    }

    /* Translucent backdrop + subtle border + 25/50/75% vertical graticules */
    uxer_fill_rect(virt, w, h, rowpx, fmt, x0 - 2, y0 - 2, bw + 4, bh + 4, UXER_C_BG_HIST);
    uxer_fill_rect(virt, w, h, rowpx, fmt, x0 - 2, y0 - 2, bw + 4, 1, UXER_C_BORDER_SLATE);
    uxer_fill_rect(virt, w, h, rowpx, fmt, x0 - 2, y0 + bh + 1, bw + 4, 1, UXER_C_BORDER_SLATE);
    uxer_fill_rect(virt, w, h, rowpx, fmt, x0 - 2, y0 - 2, 1, bh + 4, UXER_C_BORDER_SLATE);
    uxer_fill_rect(virt, w, h, rowpx, fmt, x0 + bw + 1, y0 - 2, 1, bh + 4, UXER_C_BORDER_SLATE);
    for (uxer_u32 q = 1u; q <= 3u; q++) {
        uxer_fill_rect(virt, w, h, rowpx, fmt, x0 + (uxer_i32)((q * 32u) * sc), y0, 1, bh, UXER_C_GRID);
    }

    /* Draw 128 vertical bars with highlight-clip crimson accent on bins 126..127 */
    uxer_u32 clip_cnt = (uxer_u32)bins[126] + (uxer_u32)bins[127];
    int highlight_clip = (total > 0u && (clip_cnt * 100u) >= (total * 2u)); /* >= 2% clipped */
    for (uxer_u32 i = 0u; i < 128u; i++) {
        uxer_u32 v = (uxer_u32)bins[i];
        uxer_u32 bar_h = (v * (uxer_u32)bh) / peak;
        if (bar_h > (uxer_u32)bh) bar_h = (uxer_u32)bh;
        if (bar_h == 0u) continue;
        uxer_u16 bcol = (i >= 126u && highlight_clip) ? UXER_C_CRIMSON
                                                      : ((i < 8u) ? UXER_C_HIST_SHADOW : UXER_C_HIST_BAR);
        uxer_fill_rect(virt, w, h, rowpx, fmt,
                       x0 + (uxer_i32)(i * sc), y0 + bh - (uxer_i32)bar_h,
                       (uxer_i32)sc, (uxer_i32)bar_h, bcol);
    }
    return 1u;
}

#endif /* WAVE33_MENU_ICONS_UX_CORE_H */
