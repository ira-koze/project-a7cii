/*
 * arcade_optin_core.h — Pure Freestanding Integer Engine for Opt-In Camera Arcade
 *                       (`arcade_optin_c2_v1`, Levels 36/37/38, Strictly Opt-In `--arcade`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Strictly 100% pure integer: 0 floating-point, 0 NEON/SIMD, 0 libc, 0 NVRAM, 0 NAND!
 * All 5 interactive modes + 2-frame clean wipe + 640x480 LCD & 1024x768 EVF bounds safety:
 *   Row 0: "Off"                (0 CPU, 0 drawing)
 *   Row 1: "Mini-DOOM 3D"       (Authentic 1993 E1M1 textured raycaster + STBAR + sprites)
 *   Row 2: "Digital Rain"       (Matrix/Fenestra phosphor-green cascade on solid black)
 *   Row 3: "Rain Over LiveView" (Phosphor-green cascade on alpha=0 transparent overlay)
 *   Row 4: "Cinema Snake"       (Neon cinema-clapper Snake on 32x20 bordered grid)
 *   Row 5: "Lens Breakout"      (Aperture-ring brick breaker with wheel/D-pad paddle)
 */
#ifndef ARCADE_OPTIN_CORE_H
#define ARCADE_OPTIN_CORE_H

typedef unsigned char      ar_u8;
typedef unsigned short     ar_u16;
typedef short              ar_i16;
typedef unsigned int       ar_u32;
typedef int                ar_i32;
#ifndef HOST_TEST
typedef unsigned long      ar_u64;
typedef long               ar_i64;
#else
typedef unsigned long long ar_u64;
typedef long long          ar_i64;
#endif

/* =========================================================================
 * 1. Public Peer ABI Constants ('ARCD' v1) & Menu Modes
 * ========================================================================= */
#define ARCADE_MAGIC             0x44435241u /* 'ARCD' */
#define ARCADE_VERSION           1u
#define ARCADE_NROWS             6u
#define ARCADE_UX_SRC_ID         41u         /* Reserved UX_SRC_ARCADE = 41 */

#define ARCADE_MODE_OFF          0u
#define ARCADE_MODE_DOOM3D       1u
#define ARCADE_MODE_RAIN_BLACK   2u
#define ARCADE_MODE_RAIN_LIVE    3u
#define ARCADE_MODE_SNAKE        4u
#define ARCADE_MODE_BREAKOUT     5u

/* Runtime Lifecycle Phases */
#define ARCADE_PHASE_OFF         0u
#define ARCADE_PHASE_ARMED       1u /* Selected in Menu; waiting for LiveView return */
#define ARCADE_PHASE_ACTIVE      2u /* Live gameplay / rain rendering */
#define ARCADE_PHASE_WIPE        3u /* 2-frame clean framebuffer clear before Off */

/* Auto-Exit Reason Telemetry Codes */
#define ARCADE_EXIT_NONE         0u
#define ARCADE_EXIT_USER_OFF     1u
#define ARCADE_EXIT_MENU_KEY     2u
#define ARCADE_EXIT_REC_START    3u
#define ARCADE_EXIT_PLAYBACK     4u
#define ARCADE_EXIT_SCREEN_LEFT  5u
#define ARCADE_EXIT_L38_SHUTDOWN 6u

/* Normalized Controller Bitmask (Strictly Read-Only from Ver. 2.01 InfraInput + Key-Guard) */
#define AR_BTN_UP                (1u << 0)
#define AR_BTN_DOWN              (1u << 1)
#define AR_BTN_LEFT              (1u << 2)
#define AR_BTN_RIGHT             (1u << 3)
#define AR_BTN_ACTION            (1u << 4) /* Center/ENTER or C1/C2/Trash (Fire Shotgun) */
#define AR_BTN_MENU              (1u << 5) /* Instant Auto-Exit */
#define AR_BTN_PLAY              (1u << 6) /* Instant Auto-Exit */
#define AR_BTN_REC               (1u << 7) /* Instant Auto-Exit */
#define AR_BTN_USE               (1u << 8) /* C1 / AF-ON / AEL: Open Blast Doors & Exit Switch */
#define AR_BTN_MAP               (1u << 9) /* DISP: Toggle Translucent Green Automap */
#define AR_BTN_MUTE              (1u << 10) /* Fn / ISO: Toggle Speaker SFX Mute */
#define AR_BTN_STRAFE_L          (1u << 11) /* Drive: Strafe Left (Dodge Fireballs!) */
#define AR_BTN_STRAFE_R          (1u << 12) /* WB: Strafe Right (Dodge Fireballs!) */

/* Authentic Ver. 2.01 Speaker SFX Cues (adf_sys_request @ 0x034C7D98, beeplist.txt KindIDs) */
#define AR_SFX_NONE              0u
#define AR_SFX_SHOT              1u /* KindID 2 = BEEP_ID_SHA (punchy gunshot crack) */
#define AR_SFX_DOOR              2u /* KindID 3 = BEEP_ID_KASHA (heavy blast-door clack) */
#define AR_SFX_PICKUP            3u /* KindID 4 = BEEP_ID_FORCUSLOCK (item pickup chirp) */
#define AR_SFX_KILL              4u /* KindID 5 = BEEP_ID_RECSTART (enemy kill / exit clear) */
#define AR_SFX_HURT              5u /* KindID 6 = BEEP_ID_RECSTOP (damage / warning tone) */

/* Ver. 2.01 Camera Audio Gate Constants (Silent Mode @ 0x07E6F140, Audio Signals @ 0x07E735B8) */
#define AR_SILENT_ON             0u /* Silent Mode = ON  (strictly muted!) */
#define AR_SILENT_OFF            1u /* Silent Mode = OFF (audible) */
#define AR_ASIG_ON               0u /* Audio Signals = On (all cues audible) */
#define AR_ASIG_SHUTTER_ONLY     1u /* Audio Signals = On: Shutter Only (KindIDs 2, 3) */
#define AR_ASIG_OTHER_ONLY       2u /* Audio Signals = On: Other Only (KindIDs 4, 5, 6) */
#define AR_ASIG_OFF              3u /* Audio Signals = Off (strictly muted!) */

static inline ar_u32 arcade_sfx_cue_to_kind(ar_u32 cue) {
    switch (cue) {
        case AR_SFX_SHOT:   return 2u; /* BEEP_ID_SHA */
        case AR_SFX_DOOR:   return 3u; /* BEEP_ID_KASHA */
        case AR_SFX_PICKUP: return 4u; /* BEEP_ID_FORCUSLOCK */
        case AR_SFX_KILL:   return 5u; /* BEEP_ID_RECSTART */
        case AR_SFX_HURT:   return 6u; /* BEEP_ID_RECSTOP */
        default:            return 0u;
    }
}

/* Pure shared audio safety gate (strictly respects Silent Mode, Audio Signals, & User Mute!) */
static inline ar_u32 arcade_sfx_kind_allowed(ar_u32 silent_mode, ar_u32 audio_sig,
                                             ar_u32 user_muted, ar_u32 kind_id) {
    if (user_muted != 0u || kind_id == 0u) return 0u;
    if (silent_mode != AR_SILENT_OFF) return 0u;
    if (audio_sig == AR_ASIG_OFF) return 0u;
    if (audio_sig == AR_ASIG_SHUTTER_ONLY) {
        return (kind_id == 2u || kind_id == 3u) ? 1u : 0u;
    }
    if (audio_sig == AR_ASIG_OTHER_ONLY) {
        return (kind_id >= 4u && kind_id <= 6u) ? 1u : 0u;
    }
    return (audio_sig == AR_ASIG_ON) ? 1u : 0u;
}

#ifndef AR_NOINLINE
#define AR_NOINLINE __attribute__((noinline))
#endif

typedef struct arcade_input {
    ar_u32 held;         /* AR_BTN_* currently held */
    ar_u32 pressed;      /* AR_BTN_* rising edge this tick */
    ar_i32 wheel_step;   /* signed dial ticks (-8..+8): negative=CCW/Left, positive=CW/Right */
    ar_u8  touch_down;   /* 1 while primary finger is touching 640x480 LCD */
    ar_u8  touch2_down;  /* 1 while 2nd finger is simultaneously touching 640x480 LCD */
    ar_u8  touch_tap;    /* 1 on primary finger tap (quick tap+release) */
    ar_u8  touch2_tap;   /* 1 on 2nd-finger tap (instant two-handed fire while dragging!) */
    ar_i16 touch_x;      /* primary finger 640x480 X (0..639; on tap = tap X) */
    ar_i16 touch_y;      /* primary finger 640x480 Y (0..479; on tap = tap Y) */
    ar_i16 touch_dx;     /* accumulated primary finger X delta since previous worker tick */
    ar_i16 touch_dy;     /* accumulated primary finger Y delta since previous worker tick */
    ar_i16 touch_start_x;/* primary touch-down anchor X (0..639) for virtual thumbstick */
    ar_i16 touch_start_y;/* primary touch-down anchor Y (0..479) for virtual thumbstick */
    ar_i16 touch_drag_x; /* sustained drag X offset (pri_x - pri_start_x) while touch_down */
    ar_i16 touch_drag_y; /* sustained drag Y offset (pri_y - pri_start_y) while touch_down */
} arcade_input_t;

/* =========================================================================
 * 1A-2. Pure-Integer 2-Finger Capacitive Multi-Touch Tracker & Flip Rotation
 *       (Disassembly-proven Ver. 2.01 appFw 0x01797438 + 0x0179A0C8 + libObj 0x0017BD40)
 * ========================================================================= */
#define AR_TOUCH_NO_SLOT         0xFFu
#define AR_TOUCH_TAP_MAX_DIST    20    /* <= 20 px max excursion qualifies as a tap */
#define AR_TOUCH_TAP_MAX_TICKS   10u   /* <= 10 worker ticks (~330 ms) qualifies as a tap */
#define LOG_KEY_TOUCH_PANEL      0x0270u /* UIBIZ_KEY_TOUCH_PANEL */

typedef struct ar_touch_tracker {
    ar_u16 captured_mask;  /* bitmask of hw slots (0..15) pressed while Arcade ACTIVE */
    ar_u8  pri_slot;       /* hw slot (0..15) for primary finger, or AR_TOUCH_NO_SLOT */
    ar_u8  sec_slot;       /* hw slot (0..15) for 2nd finger, or AR_TOUCH_NO_SLOT */
    ar_u8  pri_down;
    ar_u8  sec_down;
    ar_u8  tap_latch;      /* latched primary tap (never misses <33 ms sub-frame tap!) */
    ar_u8  tap2_latch;     /* latched 2nd-finger rising-edge tap */
    ar_u8  pri_hold_ticks;
    ar_u8  hook_seen;      /* >0 when event-driven raw 0x270 packets are active */
    ar_i16 pri_x;
    ar_i16 pri_y;
    ar_i16 pri_start_x;
    ar_i16 pri_start_y;
    ar_i16 pri_max_dist;
    ar_i16 tap_x;
    ar_i16 tap_y;
    ar_i16 accum_dx;
    ar_i16 accum_dy;
    ar_i16 sec_x;
    ar_i16 sec_y;
    ar_u8  ws_prev0;
    ar_u8  ws_prev1;
} ar_touch_tracker_t;

static inline ar_i32 ar_touch_clamp_x(ar_i32 x) {
    return (x < 0) ? 0 : ((x > 639) ? 639 : x);
}
static inline ar_i32 ar_touch_clamp_y(ar_i32 y) {
    return (y < 0) ? 0 : ((y > 479) ? 479 : y);
}

/* Bit-exact match to Ver. 2.01 appFw.so:0x01797438 vari-angle flip-screen transform */
static inline void ar_transform_panel_xy(ar_i32 w2, ar_i32 w3,
                                         ar_u32 orient, ar_u32 flip,
                                         ar_i32 *out_x, ar_i32 *out_y) {
    ar_u32 f = flip & 1u;
    if (orient == 1u) {
        if (f == 0u) { *out_x = 479 - w3; *out_y = w2; }
        else         { *out_x = w3;       *out_y = 639 - w2; }
    } else if (orient == 2u) {
        if (f != 0u) { *out_x = 479 - w3; *out_y = w2; }
        else         { *out_x = w3;       *out_y = 639 - w2; }
    } else {
        *out_x = w2;
        *out_y = w3;
    }
}

static inline void ar_touch_tracker_reset(ar_touch_tracker_t *tr) {
    if (!tr) return;
    ar_u8 *p = (ar_u8 *)tr;
    for (ar_u32 i = 0u; i < (ar_u32)sizeof(*tr); i++) p[i] = 0u;
    tr->pri_slot = AR_TOUCH_NO_SLOT;
    tr->sec_slot = AR_TOUCH_NO_SLOT;
}

static inline ar_i16 ar_touch_chebyshev(ar_i32 x0, ar_i32 y0, ar_i32 x1, ar_i32 y1) {
    ar_i32 dx = (x0 >= x1) ? (x0 - x1) : (x1 - x0);
    ar_i32 dy = (y0 >= y1) ? (y0 - y1) : (y1 - y0);
    ar_i32 m  = (dx >= dy) ? dx : dy;
    return (ar_i16)((m > 1000) ? 1000 : m);
}

/* Feed one raw capacitive touch event matching Ver. 2.01 appFw 0x0179A100..0x0179A1F8:
 *   - state == 0u : RELEASE (ONLY 0 releases & evaluates tap_latch!)
 *   - state == 1u : PRESS on fresh slot; repeated state==1 on an already-down slot -> MOVE!
 *   - state >= 2u : MOVE/DRAG (Sony dispatches ANY non-0, non-1 state to 0x017977F4!)
 * Returns 1u if captured by Arcade (caller swallows), 0u if pre-entry uncaptured touch. */
AR_NOINLINE __attribute__((unused))
static ar_u32 ar_touch_feed_slot_event(ar_touch_tracker_t *tr,
                                       ar_u32 slot, ar_u32 state,
                                       ar_i32 fb_x, ar_i32 fb_y) {
    if (!tr) return 0u;
    slot &= 15u;
    ar_u16 bit = (ar_u16)(1u << slot);
    ar_i16 cx  = (ar_i16)ar_touch_clamp_x(fb_x);
    ar_i16 cy  = (ar_i16)ar_touch_clamp_y(fb_y);

    ar_u32 already_pri = (tr->pri_down && tr->pri_slot == (ar_u8)slot) ? 1u : 0u;
    ar_u32 already_sec = (tr->sec_down && tr->sec_slot == (ar_u8)slot) ? 1u : 0u;

    if (state == 1u && !already_pri && !already_sec) {
        tr->captured_mask |= bit;
        tr->hook_seen = 8u;
        if (!tr->pri_down) {
            tr->pri_slot       = (ar_u8)slot;
            tr->pri_down       = 1u;
            tr->pri_x          = cx;
            tr->pri_y          = cy;
            tr->pri_start_x    = cx;
            tr->pri_start_y    = cy;
            tr->pri_max_dist   = 0;
            tr->pri_hold_ticks = 0u;
        } else if (!tr->sec_down) {
            tr->sec_slot   = (ar_u8)slot;
            tr->sec_down   = 1u;
            tr->sec_x      = cx;
            tr->sec_y      = cy;
            tr->tap2_latch = 1u; /* Instant 2nd-finger fire while dragging! */
        }
        return 1u;
    }

    if ((tr->captured_mask & bit) == 0u) {
        return 0u; /* Finger was pressed before Arcade activated -> let Sony clean up! */
    }
    tr->hook_seen = 8u;

    if (state != 0u) {
        /* MOVE / DRAG: matches Sony appFw 0x0179A1DC (any non-0 state on held slot!) */
        if (already_pri) {
            ar_i32 ndx = (ar_i32)tr->accum_dx + ((ar_i32)cx - (ar_i32)tr->pri_x);
            ar_i32 ndy = (ar_i32)tr->accum_dy + ((ar_i32)cy - (ar_i32)tr->pri_y);
            if (ndx > 320)  ndx = 320;
            if (ndx < -320) ndx = -320;
            if (ndy > 240)  ndy = 240;
            if (ndy < -240) ndy = -240;
            tr->accum_dx = (ar_i16)ndx;
            tr->accum_dy = (ar_i16)ndy;
            tr->pri_x    = cx;
            tr->pri_y    = cy;
            ar_i16 dist  = ar_touch_chebyshev(cx, cy, tr->pri_start_x, tr->pri_start_y);
            if (dist > tr->pri_max_dist) tr->pri_max_dist = dist;
        } else if (already_sec) {
            tr->sec_x = cx;
            tr->sec_y = cy;
        }
        return 1u;
    }

    /* state == 0u (RELEASE) */
    tr->captured_mask &= (ar_u16)~bit;
    if (tr->pri_down && tr->pri_slot == (ar_u8)slot) {
        ar_i16 dist = ar_touch_chebyshev(cx, cy, tr->pri_start_x, tr->pri_start_y);
        if (dist > tr->pri_max_dist) tr->pri_max_dist = dist;
        if (tr->pri_max_dist <= AR_TOUCH_TAP_MAX_DIST &&
            tr->pri_hold_ticks <= AR_TOUCH_TAP_MAX_TICKS) {
            tr->tap_latch = 1u;
            tr->tap_x     = cx;
            tr->tap_y     = cy;
        }
        if (tr->sec_down) {
            /* Smooth handoff if primary lifts while 2nd finger remains down (0 snap!) */
            tr->pri_slot       = tr->sec_slot;
            tr->pri_down       = 1u;
            tr->pri_x          = tr->sec_x;
            tr->pri_y          = tr->sec_y;
            tr->pri_start_x    = tr->sec_x;
            tr->pri_start_y    = tr->sec_y;
            tr->pri_max_dist   = 999;
            tr->sec_down       = 0u;
            tr->sec_slot       = AR_TOUCH_NO_SLOT;
        } else {
            tr->pri_down = 0u;
            tr->pri_slot = AR_TOUCH_NO_SLOT;
        }
    } else if (tr->sec_down && tr->sec_slot == (ar_u8)slot) {
        tr->sec_down = 0u;
        tr->sec_slot = AR_TOUCH_NO_SLOT;
    }
    return 1u;
}

/* Drain accumulated touch deltas & tap latches into worker tick's arcade_input_t */
AR_NOINLINE __attribute__((unused))
static void ar_touch_drain_tick(ar_touch_tracker_t *tr, arcade_input_t *out) {
    if (!tr || !out) return;
    out->touch_down  = tr->pri_down;
    out->touch2_down = tr->sec_down;
    out->touch_tap   = tr->tap_latch;
    out->touch2_tap  = tr->tap2_latch;
    out->touch_dx      = tr->accum_dx;
    out->touch_dy      = tr->accum_dy;
    out->touch_x       = tr->tap_latch ? tr->tap_x : tr->pri_x;
    out->touch_y       = tr->tap_latch ? tr->tap_y : tr->pri_y;
    out->touch_start_x = tr->pri_start_x;
    out->touch_start_y = tr->pri_start_y;
    out->touch_drag_x  = tr->pri_down ? (ar_i16)((ar_i32)tr->pri_x - (ar_i32)tr->pri_start_x) : 0;
    out->touch_drag_y  = tr->pri_down ? (ar_i16)((ar_i32)tr->pri_y - (ar_i32)tr->pri_start_y) : 0;
    tr->tap_latch    = 0u;
    tr->tap2_latch   = 0u;
    tr->accum_dx     = 0;
    tr->accum_dy     = 0;
    if (tr->pri_down && tr->pri_hold_ticks < 250u) {
        tr->pri_hold_ticks++;
    }
    if (tr->hook_seen > 0u && !tr->pri_down && !tr->sec_down) {
        tr->hook_seen--;
    }
}

/* =========================================================================
 * 1B. Ver. 2.01 Upstream Key-Guard Classification (appFw 0x058C1400 + 0x03706E98)
 * ========================================================================= */
#define ARCADE_KEY_PASSTHROUGH        0u /* S1/S2 Shutter, Power, Mode Dial, EVF, System */
#define ARCADE_KEY_SWALLOW            1u /* Gameplay D-pad, Action, Dials, DISP/ISO/Drive/WB/Fn */
#define ARCADE_KEY_EXIT_PASS          2u /* MENU / REC / PLAY: auto-exit + ALWAYS pass through! */

/* Disassembly-proven Ver. 2.01 logical key IDs passed at [key_ev + 0x00] to 0x01E7A054 */
#define LOG_KEY_SLIKEY_POWER          0x0000u /* phy 0x00000001 (PASS) */
#define LOG_KEY_TACT_POWER            0x0001u /* phy 0x00000002 (PASS) */
#define LOG_KEY_TACT_UP               0x0002u /* phy 0x00000003 */
#define LOG_KEY_TACT_LEFT             0x0004u /* phy 0x00000015 */
#define LOG_KEY_TACT_DOWN             0x0006u /* phy 0x00000030 */
#define LOG_KEY_TACT_CUSTOM           0x000Eu /* phy 0x00000066 (C1) */
#define LOG_KEY_TACT_CAP              0x000Fu /* phy 0x000000A7 (S2 Shutter PASS) */
#define LOG_KEY_RELEASE_CAP           0x0010u /* phy 0x000000A7 (S2 Release PASS) */
#define LOG_KEY_TACT_MENU             0x0013u /* phy 0x000001AB (MENU EXIT+PASS) */
#define LOG_KEY_TACT_ENTER            0x0014u /* phy 0x000001AC (Center) */
#define LOG_KEY_TACT_RIGHT            0x0016u /* phy 0x000001AF */
#define LOG_KEY_SLI_POWER             0x0018u /* phy 0x000001D1 (PASS) */
#define LOG_KEY_SLI_POWER_OFF         0x0019u /* phy 0x000001D2 (PASS) */
#define LOG_KEY_TACT_STARTSTOP        0x001Cu /* phy 0x000001F0 (REC EXIT+PASS) */
#define LOG_KEY_TACT_LOCK             0x001Du /* phy 0x000001F1 (S1 Half-Shutter PASS) */
#define LOG_KEY_RELEASE_LOCK          0x001Eu /* phy 0x000001F1 (S1 Release PASS) */
#define LOG_KEY_TACT_PLAY             0x0022u /* phy 0x000001F7 (PLAY EXIT+PASS) */
#define LOG_KEY_TACT_DELETE           0x0023u /* phy 0x000001F8 (Trash / C2) */
#define LOG_KEY_TACT_DISP             0x0024u /* phy 0x000001F9 (DISP) */
#define LOG_KEY_TACT_CONTSHOT         0x0025u /* phy 0x000001FB (Drive/ContShot) */
#define LOG_KEY_POS_MODE_DIAL         0x002Au /* phy 0x00007025 (Mode Dial PASS) */
#define LOG_KEY_TACT_ISO              0x0046u /* phy 0x0000704F (ISO) */
#define LOG_KEY_TACT_AEL              0x0087u /* phy 0x00007090 (AEL) */
#define LOG_KEY_RELEASE_AEL           0x0088u /* phy 0x00007090 (AEL rel) */
#define LOG_KEY_TACT_DRIVE            0x008Au /* phy 0x00007092 (Drive) */
#define LOG_KEY_TACT_EXP              0x008Bu /* phy 0x00007093 (Exp) */
#define LOG_KEY_TACT_FN               0x008Du /* phy 0x00007095 (Fn) */
#define LOG_KEY_TACT_WB               0x0090u /* phy 0x00007098 (WB) */
#define LOG_KEY_VG_DOWN               0x0095u /* phy 0x0000709D */
#define LOG_KEY_VG_ENTER              0x0096u /* phy 0x0000709E */
#define LOG_KEY_VG_LEFT               0x009Au /* phy 0x000070A2 */
#define LOG_KEY_VG_RIGHT              0x009Bu /* phy 0x000070A3 */
#define LOG_KEY_VG_UP                 0x009Du /* phy 0x000070A5 */
#define LOG_KEY_TACT_DOWN_BI          0x00A1u /* phy 0x000070A9 */
#define LOG_KEY_TACT_LEFT_BI          0x00A2u /* phy 0x000070AA */
#define LOG_KEY_TACT_RIGHT_BI         0x00A3u /* phy 0x000070AB */
#define LOG_KEY_TACT_UP_BI            0x00A5u /* phy 0x000070AD */
#define LOG_KEY_TACT_ENTER_BI         0x00BCu /* phy 0x000070C4 */
#define LOG_KEY_TACT_ENTER_OFF        0x00C8u /* phy 0x000070D0 */
#define LOG_KEY_VG_CUSTOM1            0x00D5u /* phy 0x000070DD */
#define LOG_KEY_TACT_CUSTOM2          0x00DFu /* phy 0x000070E7 (C2) */
#define LOG_KEY_TACT_CUSTOM3          0x00E4u /* phy 0x000070EC (C3) */
#define LOG_KEY_VG_CUSTOM2            0x00E5u /* phy 0x000070ED */
#define LOG_KEY_VG_CUSTOM3            0x00E6u /* phy 0x000070EE */
#define LOG_KEY_VG_REC                0x00E8u /* phy 0x000071D3 (REC EXIT+PASS) */
#define LOG_KEY_TACT_FOCUS_HOLD       0x00EEu /* phy 0x000070F4 */
#define LOG_KEY_TACT_MULTI_SEL        0x00EFu /* phy 0x000070F5 */
#define LOG_KEY_VG_MULTI_SEL          0x00F0u /* phy 0x000070F6 */
#define LOG_KEY_TACT_MULTI_5WAY       0x00F1u /* phy 0x000070F7 */
#define LOG_KEY_TACT_MULTI_5WAY_ENT   0x00F2u /* phy 0x000070F8 */
#define LOG_KEY_VG_MULTI_5WAY         0x00F3u /* phy 0x000070F9 */
#define LOG_KEY_LENS_REC              0x013Du /* phy 0x00007142 (REC EXIT+PASS) */
#define LOG_KEY_TACT_MENU_2ND         0x0194u /* phy 0x00007199 (MENU EXIT+PASS) */
#define LOG_KEY_TACT_MENU_CANCEL      0x0195u /* phy 0x0000719A (MENU EXIT+PASS) */
#define LOG_KEY_TACT_MENU_CANCEL2     0x0196u /* phy 0x0000719B (MENU EXIT+PASS) */
#define LOG_KEY_TACT_DISP_SEL         0x019Cu /* phy 0x000071A1 */
#define LOG_KEY_TACT_REC_TRIGGER      0x019Fu /* phy 0x000071A4 (REC EXIT+PASS) */
#define LOG_KEY_TACT_UP_LEFT          0x01A6u /* phy 0x000071AB */
#define LOG_KEY_TACT_UP_RIGHT         0x01A7u /* phy 0x000071AC */
#define LOG_KEY_TACT_DOWN_LEFT        0x01A8u /* phy 0x000071AD */
#define LOG_KEY_TACT_DOWN_RIGHT       0x01A9u /* phy 0x000071AE */
#define LOG_KEY_RELEASE_AFON          0x02D7u /* phy 0x0F000004 (AF-ON) */

/* Control Wheel & Front/Rear Dials: logical 0x02D8..0x02F8 <-> phy 0x10000000..0x1000001F */
#define LOG_DIAL_RANGE_LO             0x02D8u /* phy 0x10000000 UIBIZ_KEY_OTHER_KURU_LEFT */
#define LOG_DIAL_DISCRETE_HI          0x02E7u /* phy 0x10000010 UIBIZ_KEY_OTHER_WHEEL3_RIGHT */
#define LOG_DIAL_RANGE_HI             0x02F8u /* phy 0x1000001F UIBIZ_KEY_OTHER_KURU4 */
#define LOG_DIAL_KURU_LEFT            0x02D8u /* phy 0x10000000 */
#define LOG_DIAL_KURU_RIGHT           0x02D9u /* phy 0x10000001 */
#define LOG_DIAL_WHEEL_LEFT           0x02DAu /* phy 0x10000003 */
#define LOG_DIAL_WHEEL_RIGHT          0x02DBu /* phy 0x10000004 */
#define LOG_DIAL_WHEEL2_LEFT          0x02E0u /* phy 0x10000009 */
#define LOG_DIAL_WHEEL2_RIGHT         0x02E1u /* phy 0x1000000A */
#define LOG_DIAL_REAR_SIGNED          0x02EAu /* phy 0x10000016 */
#define LOG_DIAL_REAR2_SIGNED         0x02EFu /* phy 0x10000013 */
#define LOG_DIAL_FRONT_SIGNED         0x02F5u /* phy 0x1000001C */
#define LOG_DIAL_CTRL_SIGNED          0x02F6u /* phy 0x1000001D */

/* Pure explicit-allowlist classifier (0 pointer tables, 0 R_AARCH64_ABS64, shared Host+Target!):
 *   - MENU / REC / PLAY -> ARCADE_KEY_EXIT_PASS (auto-exit + ALWAYS pass through to Sony!)
 *   - Gameplay D-pad/Joystick, Center/C1/C2/Trash, Dials/Control Wheel (0x02D8..0x02F8),
 *     and LiveView camera keys (DISP/ISO/Drive/WB/Fn/AEL/AF-ON) -> ARCADE_KEY_SWALLOW!
 *   - S1/S2 Shutter, Power, Mode Dial, EVF Sensor, Media/Battery/System -> ARCADE_KEY_PASSTHROUGH! */
AR_NOINLINE __attribute__((unused))
static ar_u32 arcade_classify_key_event(ar_u32 key_id, ar_i32 status,
                                               ar_u32 *out_btn_bit,
                                               ar_i32 *out_wheel_delta,
                                               ar_u32 *out_exit_reason) {
    if (out_btn_bit)     *out_btn_bit     = 0u;
    if (out_wheel_delta) *out_wheel_delta = 0;
    if (out_exit_reason) *out_exit_reason = ARCADE_EXIT_NONE;

    /* 1. ALWAYS PASS THROUGH + Auto-Exit safety keys */
    if (key_id == LOG_KEY_TACT_MENU || key_id == LOG_KEY_TACT_MENU_2ND ||
        key_id == LOG_KEY_TACT_MENU_CANCEL || key_id == LOG_KEY_TACT_MENU_CANCEL2) {
        if (out_exit_reason) *out_exit_reason = ARCADE_EXIT_MENU_KEY;
        return ARCADE_KEY_EXIT_PASS;
    }
    if (key_id == LOG_KEY_TACT_STARTSTOP || key_id == LOG_KEY_TACT_REC_TRIGGER ||
        key_id == LOG_KEY_VG_REC || key_id == LOG_KEY_LENS_REC) {
        if (out_exit_reason) *out_exit_reason = ARCADE_EXIT_REC_START;
        return ARCADE_KEY_EXIT_PASS;
    }
    if (key_id == LOG_KEY_TACT_PLAY) {
        if (out_exit_reason) *out_exit_reason = ARCADE_EXIT_PLAYBACK;
        return ARCADE_KEY_EXIT_PASS;
    }

    /* 2. Front / Rear Control Dials & Control Wheel (logical 0x02D8..0x02F8) */
    if (key_id >= LOG_DIAL_RANGE_LO && key_id <= LOG_DIAL_RANGE_HI) {
        ar_i32 wd = 0;
        if (key_id <= LOG_DIAL_DISCRETE_HI) {
            if (status != 0) wd = ((key_id & 1u) != 0u) ? 1 : -1;
        } else {
            if (status > 0)      wd = 1;
            else if (status < 0) wd = -1;
        }
        if (out_wheel_delta) *out_wheel_delta = wd;
        return ARCADE_KEY_SWALLOW;
    }

    /* 3. Explicit Gameplay D-pad / Joystick / Action / LiveView Function Keys */
    switch (key_id) {
        case LOG_KEY_TACT_UP:
        case LOG_KEY_TACT_UP_BI:
        case LOG_KEY_VG_UP:
            if (out_btn_bit) *out_btn_bit = AR_BTN_UP;
            return ARCADE_KEY_SWALLOW;

        case LOG_KEY_TACT_DOWN:
        case LOG_KEY_TACT_DOWN_BI:
        case LOG_KEY_VG_DOWN:
            if (out_btn_bit) *out_btn_bit = AR_BTN_DOWN;
            return ARCADE_KEY_SWALLOW;

        case LOG_KEY_TACT_LEFT:
        case LOG_KEY_TACT_LEFT_BI:
        case LOG_KEY_VG_LEFT:
            if (out_btn_bit) *out_btn_bit = AR_BTN_LEFT;
            return ARCADE_KEY_SWALLOW;

        case LOG_KEY_TACT_RIGHT:
        case LOG_KEY_TACT_RIGHT_BI:
        case LOG_KEY_VG_RIGHT:
            if (out_btn_bit) *out_btn_bit = AR_BTN_RIGHT;
            return ARCADE_KEY_SWALLOW;

        case LOG_KEY_TACT_UP_LEFT:
            if (out_btn_bit) *out_btn_bit = AR_BTN_UP | AR_BTN_LEFT;
            return ARCADE_KEY_SWALLOW;
        case LOG_KEY_TACT_UP_RIGHT:
            if (out_btn_bit) *out_btn_bit = AR_BTN_UP | AR_BTN_RIGHT;
            return ARCADE_KEY_SWALLOW;
        case LOG_KEY_TACT_DOWN_LEFT:
            if (out_btn_bit) *out_btn_bit = AR_BTN_DOWN | AR_BTN_LEFT;
            return ARCADE_KEY_SWALLOW;
        case LOG_KEY_TACT_DOWN_RIGHT:
            if (out_btn_bit) *out_btn_bit = AR_BTN_DOWN | AR_BTN_RIGHT;
            return ARCADE_KEY_SWALLOW;

        case LOG_KEY_TACT_ENTER:
        case LOG_KEY_TACT_ENTER_BI:
        case LOG_KEY_TACT_MULTI_5WAY_ENT:
        case LOG_KEY_VG_ENTER:
        case LOG_KEY_TACT_CUSTOM2:
        case LOG_KEY_TACT_CUSTOM3:
        case LOG_KEY_TACT_DELETE:
        case LOG_KEY_VG_CUSTOM2:
        case LOG_KEY_VG_CUSTOM3:
            if (out_btn_bit) *out_btn_bit = AR_BTN_ACTION;
            return ARCADE_KEY_SWALLOW;

        case LOG_KEY_TACT_CUSTOM:
        case LOG_KEY_VG_CUSTOM1:
            /* C1: Fire Shotgun OR Open Blast Door / Flip Exit Switch when facing one */
            if (out_btn_bit) *out_btn_bit = AR_BTN_ACTION | AR_BTN_USE;
            return ARCADE_KEY_SWALLOW;

        case LOG_KEY_TACT_AEL:
        case LOG_KEY_RELEASE_AEL:
        case LOG_KEY_TACT_FOCUS_HOLD:
        case LOG_KEY_RELEASE_AFON:
            if (out_btn_bit) *out_btn_bit = AR_BTN_USE;
            return ARCADE_KEY_SWALLOW;

        case LOG_KEY_TACT_DISP:
        case LOG_KEY_TACT_DISP_SEL:
            if (out_btn_bit) *out_btn_bit = AR_BTN_MAP;
            return ARCADE_KEY_SWALLOW;

        case LOG_KEY_TACT_FN:
        case LOG_KEY_TACT_ISO:
            if (out_btn_bit) *out_btn_bit = AR_BTN_MUTE;
            return ARCADE_KEY_SWALLOW;

        case LOG_KEY_TACT_DRIVE:
        case LOG_KEY_TACT_CONTSHOT:
            if (out_btn_bit) *out_btn_bit = AR_BTN_STRAFE_L;
            return ARCADE_KEY_SWALLOW;

        case LOG_KEY_TACT_WB:
            if (out_btn_bit) *out_btn_bit = AR_BTN_STRAFE_R;
            return ARCADE_KEY_SWALLOW;

        case LOG_KEY_TACT_ENTER_OFF:
        case LOG_KEY_TACT_MULTI_SEL:
        case LOG_KEY_VG_MULTI_SEL:
        case LOG_KEY_TACT_MULTI_5WAY:
        case LOG_KEY_VG_MULTI_5WAY:
        case LOG_KEY_TACT_EXP:
        case LOG_KEY_TOUCH_PANEL:
            return ARCADE_KEY_SWALLOW;

        default:
            /* S1/S2 Shutter, Power, Mode Dial, EVF, Media/Battery/System -> ALWAYS pass through! */
            return ARCADE_KEY_PASSTHROUGH;
    }
}

/* Fixed-point constants for Authentic 1993 DOOM E1M1 Raycaster (Q12: 1.0 = 4096) */
#define AR_Q12                   4096
#define AR_DOOM_W                320u   /* 320x208 3D viewport -> crisp 2x 640x416 + 640x64 STBAR */
#define AR_DOOM_H                208u
#define AR_DOOM_STBAR_H          64u
#define AR_DOOM_ZCOLS            160u   /* 160-column z-buffer (pairs of 320 columns -> 640 B) */
#define AR_MAP_W                 16u
#define AR_MAP_H                 16u
#define AR_DOOM_MAX_DOORS        6u
#define AR_DOOM_MAX_ENEMIES      8u
#define AR_DOOM_MAX_PROJS        6u
#define AR_DOOM_MAX_PICKUPS      8u
#define AR_DOOM_MAX_DDA_STEPS    48u
#define AR_DOOM_MARGIN_Q12       920    /* ~0.225 tile wall collision buffer */

/* Wall & Sector IDs */
#define AR_WALL_OPEN             0u
#define AR_WALL_STARTAN          1u /* E1M1 green-gray riveted techbase panels */
#define AR_WALL_STONE            2u /* Classic brown/gray weathered stone castle bricks */
#define AR_WALL_COMPUTER         3u /* Blue-floor / CRT glowing green computer terminal */
#define AR_WALL_DOOR             4u /* Sliding ribbed blast door + hazard caution stripes */
#define AR_WALL_EXIT             5u /* Glowing red/orange exit switch wall */

#define AR_SEC_HANGAR            0u /* Dark gray tech floor + recessed light-panel ceiling */
#define AR_SEC_COURTYARD         1u /* Brown stone patio + overcast Phobos mountain skybox */
#define AR_SEC_COMPUTER          2u /* Iconic E1M1 royal blue carpet + dark tech ceiling */
#define AR_SEC_ARMOR             3u /* Grating + glowing green nukage seam */
#define AR_SEC_EXIT              4u /* Armored steel floor with red hazard trim */

/* Entity Kinds & States */
#define AR_ENEMY_IMP             0u
#define AR_ENEMY_ZOMBIE          1u

#define AR_PICKUP_MEDKIT         0u /* +25 HP */
#define AR_PICKUP_SHELLS         1u /* +4 AMMO */
#define AR_PICKUP_ARMOR          2u /* +50 ARMOR */

#define AR_DOOR_CLOSED           0u
#define AR_DOOR_OPENING          1u
#define AR_DOOR_OPEN             2u
#define AR_DOOR_CLOSING          3u

/* Doomguy STBAR Mugshot States */
#define AR_FACE_CENTER           0u
#define AR_FACE_LEFT             1u
#define AR_FACE_RIGHT            2u
#define AR_FACE_GRIN             3u
#define AR_FACE_PAIN             4u
#define AR_FACE_BRUISED          5u
#define AR_FACE_DEAD             6u

/* Classic 1993 DOOM Top-Left Status Messages */
#define AR_MSG_NONE              0u
#define AR_MSG_MEDKIT            1u
#define AR_MSG_SHELLS            2u
#define AR_MSG_ARMOR             3u
#define AR_MSG_DOOR              4u
#define AR_MSG_WAVE_CLEAR        5u
#define AR_MSG_SFX_MUTE          6u
#define AR_MSG_SFX_ON            7u
#define AR_MSG_DEAD              8u

/* Digital Rain constants (supports 640x480 LCD -> 80 cols & 1024x768 EVF -> 128 cols) */
#define AR_RAIN_MAX_COLS         128u
#define AR_RAIN_CELL_W           8u
#define AR_RAIN_CELL_H           8u

/* Shared Impact Particle Sparks & Power-Ups */
#define AR_MAX_SPARKS            16u
#define AR_BRK_MAX_PUPS          2u
#define AR_BRK_PUP_NONE          0u
#define AR_BRK_PUP_WIDE          1u
#define AR_BRK_PUP_BONUS         2u
#define AR_BRK_PUP_LIFE          3u

/* Shared Non-DOOM Status / Combo Flash Banner Codes */
#define AR_BANNER_NONE           0u
#define AR_BANNER_SFX_MUTE       1u
#define AR_BANNER_SFX_ON         2u
#define AR_BANNER_COMBO_2X       3u
#define AR_BANNER_COMBO_3X       4u
#define AR_BANNER_COMBO_4X       5u
#define AR_BANNER_GOLD_REEL      6u
#define AR_BANNER_SPEED_UP       7u
#define AR_BANNER_STAGE_CLEAR    8u
#define AR_BANNER_ARMOR_CRACK    9u
#define AR_BANNER_WIDE_PAD       10u
#define AR_BANNER_EXTRA_LIFE     11u
#define AR_BANNER_BONUS_100      12u
#define AR_BANNER_SURGE          13u
#define AR_BANNER_THEME          14u

/* Cinema Snake constants (32x20 arena = 576x360 px @ 18px/cell) */
#define AR_SNAKE_W               32u
#define AR_SNAKE_H               20u
#define AR_SNAKE_MAX_LEN         640u
#define AR_SNAKE_DIR_RIGHT       0u
#define AR_SNAKE_DIR_DOWN        1u
#define AR_SNAKE_DIR_LEFT        2u
#define AR_SNAKE_DIR_UP          3u

/* Lens Breakout constants (10x6 aperture-ring bricks inside 600x380 playfield) */
#define AR_BRK_COLS              10u
#define AR_BRK_ROWS              6u
#define AR_BRK_TOTAL             (AR_BRK_COLS * AR_BRK_ROWS)
#define AR_BRK_FIELD_W           600
#define AR_BRK_FIELD_H           380
#define AR_BRK_PAD_W             84
#define AR_BRK_PAD_H             12
#define AR_BRK_PAD_Y             348
#define AR_BRK_BALL_R            5

/* Pure-integer Q4 impact spark particle (12 bytes) */
typedef struct ar_spark {
    ar_i16 x_q4;
    ar_i16 y_q4;
    ar_i16 dx_q4;
    ar_i16 dy_q4;
    ar_u16 col16;
    ar_u8  life;
    ar_u8  max_life;
} ar_spark_t;

typedef struct ar_brk_pup {
    ar_i16 x_q4;
    ar_i16 y_q4;
    ar_u8  active;
    ar_u8  kind; /* AR_BRK_PUP_* */
    ar_u8  pad[2];
} ar_brk_pup_t;

/* =========================================================================
 * 2. Pure Integer State Structs (Total <= 8 KB in Lazy Scratch!)
 * ========================================================================= */
typedef struct ar_doom_door {
    ar_u8 mx;
    ar_u8 my;
    ar_u8 state;    /* AR_DOOR_* */
    ar_u8 open_q8;  /* 0=closed .. 255=fully parted */
    ar_u8 timer;    /* ticks remaining before auto-close */
    ar_u8 pad[3];
} ar_doom_door_t;

typedef struct ar_doom_enemy {
    ar_i32 x_q12;
    ar_i32 y_q12;
    ar_u8  alive;       /* 1=active, 0=corpse */
    ar_u8  kind;        /* AR_ENEMY_IMP or AR_ENEMY_ZOMBIE */
    ar_u8  hp;
    ar_u8  anim_frame;  /* 0/1 walk cycle */
    ar_u8  atk_ticks;   /* >0 = attack stance windup/release */
    ar_u8  hurt_ticks;  /* >0 = red hit-flash */
    ar_u8  cooldown;    /* ticks before next attack */
    ar_u8  dead_ticks;  /* death collapse counter */
} ar_doom_enemy_t;

typedef struct ar_doom_proj {
    ar_i32 x_q12;
    ar_i32 y_q12;
    ar_i32 dx_q12;
    ar_i32 dy_q12;
    ar_u8  active;
    ar_u8  kind;   /* 0=Imp orange plasma fireball, 1=Zombie tracer bolt */
    ar_u8  ttl;
    ar_u8  pad;
} ar_doom_proj_t;

typedef struct ar_doom_pickup {
    ar_i32 x_q12;
    ar_i32 y_q12;
    ar_u8  active;
    ar_u8  kind;   /* AR_PICKUP_MEDKIT / SHELLS / ARMOR */
    ar_u8  pad[2];
} ar_doom_pickup_t;

typedef struct ar_doom_state {
    ar_i32 px_q12;
    ar_i32 py_q12;
    ar_u32 ang10;          /* 0..1023 (full 360 deg, ~0.35 deg/step) */
    ar_u32 score;
    ar_u32 wave;           /* E1M1 wave 1..N */
    ar_u32 kills;
    ar_u32 enemies_left;
    ar_u32 hp;             /* 0..100 */
    ar_u32 armor;          /* 0..100 */
    ar_u32 ammo;           /* 0..50 shotgun shells (0 = backup pistol) */
    ar_u32 fire_ticks;     /* 14..1: muzzle flash (14..11) + pump recoil (10..1) */
    ar_u32 flash_ticks;    /* muzzle flash dynamic sector light timer (4..0) */
    ar_u32 pain_ticks;     /* red screen damage flash + wince face */
    ar_u32 bonus_ticks;    /* golden pickup flash */
    ar_u32 grin_ticks;     /* Doomguy evil grin duration */
    ar_u32 hit_confirm_ticks;
    ar_u32 bob_phase;      /* smooth walking weapon sway */
    ar_u32 bob_amp;        /* smooth amplitude decay when standing still (0..16) */
    ar_u32 tick;
    ar_u32 rng;
    ar_u32 face_state;     /* AR_FACE_* current Doomguy mugshot expression */
    ar_u32 automap_on;     /* 1 = translucent green wireframe automap overlay */
    ar_u32 sfx_muted;      /* 1 = user-toggled mute */
    ar_u32 sfx_pending;    /* AR_SFX_* cue drained by worker thread */
    ar_u32 exit_activated; /* 1 = exit switch flipped emerald glow */
    ar_u32 msg_code;       /* AR_MSG_* status banner */
    ar_u32 msg_ticks;
    ar_u32 dead_lock;      /* respawn cooldown after player death */
    ar_u8  stick_active;   /* 1 while user is actively dragging virtual thumbstick */
    ar_u8  stick_pad;
    ar_i16 stick_cx;       /* virtual thumbstick base X (640x480) */
    ar_i16 stick_cy;       /* virtual thumbstick base Y (640x480) */
    ar_i16 stick_kx;       /* virtual thumbstick knob X (clamped +-40 px) */
    ar_i16 stick_ky;       /* virtual thumbstick knob Y (clamped +-40 px) */
    ar_u16 explored[AR_MAP_H]; /* 16x16 bitmask of discovered cells for automap */
    ar_doom_door_t   doors[AR_DOOM_MAX_DOORS];
    ar_doom_enemy_t  enemies[AR_DOOM_MAX_ENEMIES];
    ar_doom_proj_t   projs[AR_DOOM_MAX_PROJS];
    ar_doom_pickup_t pickups[AR_DOOM_MAX_PICKUPS];
    ar_u32 zbuf[AR_DOOM_ZCOLS]; /* 160-column z-buffer (Q12 perp dist per 2-col pair) */
    ar_u8  col_top[AR_DOOM_W];  /* Per-column wall top Y (avoids stack bloat on GFX thread) */
    ar_u8  col_bot[AR_DOOM_W];  /* Per-column wall bottom Y */
} ar_doom_state_t;

typedef struct ar_rain_col {
    ar_i32 y_q4;     /* head row in Q4 (row = y_q4 >> 4) */
    ar_u16 seed;     /* deterministic per-column glyph stream */
    ar_u8  speed;    /* Q4 advance per tick: 3 (far), 5 (mid), 8 (near) */
    ar_u8  tail_len; /* 9..23 rows */
    ar_u8  depth;    /* 0=far dim, 1=mid, 2=bright foreground */
    ar_u8  pad[3];
} ar_rain_col_t;

typedef struct ar_rain_state {
    ar_u32 tick;
    ar_u32 rng;
    ar_u32 speed_mul;   /* 1=half, 2=normal, 3=fast, 4=turbo */
    ar_u32 surge_ticks;
    ar_u32 surge_count;
    ar_u32 palette;     /* 0=Phosphor Green, 1=Amber CRT, 2=Cyber Cyan (Mode 2) */
    ar_i32 wave_y;      /* Sweeping CRT surge scanbar Y (-1 = inactive) */
    ar_u32 sfx_muted;
    ar_u32 sfx_pending;
    ar_u32 msg_code;
    ar_u32 msg_ticks;
    ar_rain_col_t cols[AR_RAIN_MAX_COLS];
    ar_spark_t    sparks[AR_MAX_SPARKS];
} ar_rain_state_t;

typedef struct ar_snake_state {
    ar_u16 len;
    ar_u16 head_idx;
    ar_u8  dir;
    ar_u8  next_dir;
    ar_u8  food_x;
    ar_u8  food_y;
    ar_u8  game_over;
    ar_u8  step_div;
    ar_u8  step_cnt;
    ar_u8  over_lock;
    ar_u8  bonus_active;
    ar_u8  bonus_x;
    ar_u8  bonus_y;
    ar_u8  crt_grid;
    ar_u16 bonus_ticks;
    ar_u16 combo_ticks;
    ar_u8  combo;
    ar_u8  apples_eaten;
    ar_u8  eat_flash_ticks;
    ar_u8  pain_ticks;
    ar_u8  bonus_flash_ticks;
    ar_u8  msg_code;
    ar_u8  msg_ticks;
    ar_u8  pad_snk;
    ar_u32 score;
    ar_u32 high_score;
    ar_u32 tick;
    ar_u32 rng;
    ar_u32 sfx_muted;
    ar_u32 sfx_pending;
    ar_u8  body_x[AR_SNAKE_MAX_LEN];
    ar_u8  body_y[AR_SNAKE_MAX_LEN];
    ar_spark_t sparks[AR_MAX_SPARKS];
} ar_snake_state_t;

typedef struct ar_breakout_state {
    ar_i32 pad_x;        /* left edge of paddle in 0..(AR_BRK_FIELD_W - cur_pad_w) */
    ar_i32 ball_x_q8;    /* Q8 coordinates inside playfield */
    ar_i32 ball_y_q8;
    ar_i32 ball_dx_q8;
    ar_i32 ball_dy_q8;
    ar_u32 score;
    ar_u32 high_score;
    ar_u32 lives;
    ar_u32 stage;
    ar_u32 bricks_left;
    ar_u32 serve_wait;   /* >0 = ball perched on paddle before launch */
    ar_u32 game_over;
    ar_u32 over_lock;
    ar_u32 tick;
    ar_u32 combo;
    ar_u32 rng;
    ar_u32 sfx_muted;
    ar_u32 sfx_pending;
    ar_u32 bricks_broken_stage;
    ar_u16 wide_ticks;
    ar_u8  pad_flash_ticks;
    ar_u8  wall_flash_ticks;
    ar_u8  wall_flash_mask;
    ar_u8  pain_ticks;
    ar_u8  bonus_ticks;
    ar_u8  msg_code;
    ar_u8  msg_ticks;
    ar_u8  crt_grid;
    ar_u8  trail_idx;
    ar_u8  pad_brk;
    ar_i16 trail_x[4];
    ar_i16 trail_y[4];
    ar_u8  bricks[AR_BRK_TOTAL]; /* 0 = cleared, 1 = glass brick, 2 = 2-hit armored titanium */
    ar_brk_pup_t pups[AR_BRK_MAX_PUPS];
    ar_spark_t   sparks[AR_MAX_SPARKS];
} ar_breakout_state_t;

typedef struct arcade_scratch {
    ar_u32 active_mode;
    ar_u32 initialized_mode;
    ar_u32 wipe_frames_left;
    ar_u32 total_ticks;
    ar_doom_state_t     doom;
    ar_rain_state_t     rain;
    ar_snake_state_t    snake;
    ar_breakout_state_t brk;
} arcade_scratch_t;

/* =========================================================================
 * 3. Deterministic PRNG, Q12 Trig LUT & 5x7 Font + Matrix Runes (Pure Integer)
 * ========================================================================= */
AR_NOINLINE __attribute__((unused))
static ar_u32 ar_xorshift32(ar_u32 *state) {
    ar_u32 x = *state;
    if (x == 0u) x = 0xA7C2201Du;
    x ^= x << 13u;
    x ^= x >> 17u;
    x ^= x << 5u;
    *state = x;
    return x;
}

static inline ar_i32 ar_abs_i32(ar_i32 v) {
    return (v < 0) ? -v : v;
}

/* Quarter-wave Q12 sine table (65 entries covering 0..90 deg inclusive = 130 bytes) */
static const ar_u16 k_ar_sin_q12_qtr[65] = {
       0u,  101u,  201u,  301u,  401u,  501u,  601u,  700u,
     799u,  897u,  995u, 1092u, 1189u, 1285u, 1380u, 1474u,
    1567u, 1660u, 1751u, 1842u, 1931u, 2019u, 2106u, 2191u,
    2275u, 2358u, 2440u, 2520u, 2598u, 2675u, 2751u, 2824u,
    2896u, 2967u, 3035u, 3102u, 3166u, 3229u, 3290u, 3349u,
    3406u, 3461u, 3513u, 3564u, 3612u, 3659u, 3703u, 3745u,
    3784u, 3822u, 3857u, 3889u, 3920u, 3948u, 3973u, 3996u,
    4017u, 4036u, 4052u, 4065u, 4076u, 4085u, 4091u, 4095u,
    4096u
};

AR_NOINLINE __attribute__((unused))
static ar_i32 ar_sin256_q12(ar_u32 a8) {
    a8 &= 255u;
    if (a8 <= 64u)  return  (ar_i32)k_ar_sin_q12_qtr[a8];
    if (a8 <= 128u) return  (ar_i32)k_ar_sin_q12_qtr[128u - a8];
    if (a8 <= 192u) return -(ar_i32)k_ar_sin_q12_qtr[a8 - 128u];
    return -(ar_i32)k_ar_sin_q12_qtr[256u - a8];
}

/* Smooth 1024-step (0.35 deg) Q12 sine & cosine via 2-bit linear interpolation */
AR_NOINLINE __attribute__((unused))
static ar_i32 ar_sin1024_q12(ar_u32 ang10) {
    ang10 &= 1023u;
    ar_u32 idx  = ang10 >> 2u;
    ar_u32 frac = ang10 & 3u;
    ar_i32 s0 = ar_sin256_q12(idx);
    ar_i32 s1 = ar_sin256_q12((idx + 1u) & 255u);
    return s0 + (((s1 - s0) * (ar_i32)frac) >> 2);
}

static inline ar_i32 ar_cos1024_q12(ar_u32 ang10) {
    return ar_sin1024_q12((ang10 + 256u) & 1023u);
}

/* 56-glyph 5x7 bitmap font: 0=' ', 1..10='0'..'9', 11..36='A'..'Z', 37..43=punct, 44..55=Matrix katakana runes */
static const ar_u8 k_ar_font5x7[56][7] = {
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
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }, /* 37: '-' */
    { 0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10 }, /* 38: '/' */
    { 0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00 }, /* 39: ':' */
    { 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00 }, /* 40: '*' middle dot */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C }, /* 41: '.' */
    { 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00, 0x00 }, /* 42: '+' */
    { 0x04, 0x0E, 0x1F, 0x1F, 0x0E, 0x04, 0x00 }, /* 43: '#' diamond/life */
    /* 12 Matrix/Fenestra katakana-inspired crisp 5x7 cascade glyphs */
    { 0x1F, 0x02, 0x04, 0x1F, 0x04, 0x08, 0x10 }, /* 44: rune 0 */
    { 0x04, 0x04, 0x1F, 0x04, 0x04, 0x08, 0x10 }, /* 45: rune 1 */
    { 0x04, 0x1F, 0x04, 0x04, 0x15, 0x04, 0x08 }, /* 46: rune 2 */
    { 0x0E, 0x11, 0x1F, 0x02, 0x04, 0x08, 0x10 }, /* 47: rune 3 */
    { 0x1F, 0x01, 0x02, 0x1F, 0x08, 0x10, 0x1F }, /* 48: rune 4 */
    { 0x10, 0x10, 0x1E, 0x11, 0x11, 0x12, 0x1C }, /* 49: rune 5 */
    { 0x1F, 0x01, 0x02, 0x04, 0x0A, 0x04, 0x02 }, /* 50: rune 6 */
    { 0x04, 0x1F, 0x04, 0x08, 0x10, 0x04, 0x1F }, /* 51: rune 7 */
    { 0x1E, 0x01, 0x1F, 0x02, 0x04, 0x08, 0x10 }, /* 52: rune 8 */
    { 0x11, 0x11, 0x1F, 0x01, 0x01, 0x02, 0x0C }, /* 53: rune 9 */
    { 0x15, 0x00, 0x1F, 0x04, 0x04, 0x08, 0x10 }, /* 54: rune 10 */
    { 0x04, 0x0E, 0x15, 0x04, 0x04, 0x04, 0x1F }, /* 55: rune 11 */
};

static inline ar_u32 ar_font_index(char c) {
    if (c >= '0' && c <= '9') return 1u + (ar_u32)(c - '0');
    if (c >= 'A' && c <= 'Z') return 11u + (ar_u32)(c - 'A');
    if (c >= 'a' && c <= 'z') return 11u + (ar_u32)(c - 'a');
    if (c == '-') return 37u;
    if (c == '/') return 38u;
    if (c == ':') return 39u;
    if (c == '*') return 40u;
    if (c == '.') return 41u;
    if (c == '+') return 42u;
    if (c == '#') return 43u;
    return 0u;
}

/* =========================================================================
 * 4. Compact Register-Only OffBitmap Primitives (`ar_fb_t` -> 0 stack spills!)
 * ========================================================================= */
typedef struct ar_fb {
    void  *dst;
    ar_u32 bw;
    ar_u32 bh;
    ar_u32 rowpx;
    ar_u32 fmt;
} ar_fb_t;

AR_NOINLINE __attribute__((unused))
static ar_u32 ar_rgba4444_to_abgr8888(ar_u16 px16) {
    ar_u32 r = ((ar_u32)((px16 >> 12u) & 0xFu)) * 17u;
    ar_u32 g = ((ar_u32)((px16 >>  8u) & 0xFu)) * 17u;
    ar_u32 b = ((ar_u32)((px16 >>  4u) & 0xFu)) * 17u;
    ar_u32 a = ((ar_u32)(px16 & 0xFu)) * 17u;
    return (a << 24u) | (b << 16u) | (g << 8u) | r;
}

AR_NOINLINE __attribute__((unused))
static ar_u16 ar_pack_rgba4444(ar_u32 r4, ar_u32 g4, ar_u32 b4, ar_u32 a4) {
    if (r4 > 15u) r4 = 15u;
    if (g4 > 15u) g4 = 15u;
    if (b4 > 15u) b4 = 15u;
    if (a4 > 15u) a4 = 15u;
    return (ar_u16)((r4 << 12u) | (g4 << 8u) | (b4 << 4u) | a4);
}

AR_NOINLINE __attribute__((unused))
static ar_u16 ar_shade_px16(ar_u16 px16, ar_u32 shade) {
    if (shade >= 16u) return px16;
    ar_u32 r = (((ar_u32)((px16 >> 12u) & 0xFu)) * shade) >> 4u;
    ar_u32 g = (((ar_u32)((px16 >>  8u) & 0xFu)) * shade) >> 4u;
    ar_u32 b = (((ar_u32)((px16 >>  4u) & 0xFu)) * shade) >> 4u;
    return (ar_u16)((r << 12u) | (g << 8u) | (b << 4u) | (px16 & 0xFu));
}

AR_NOINLINE __attribute__((unused))
static ar_u16 ar_bright_px16(ar_u16 px16, ar_u32 boost) {
    ar_u32 r = ((ar_u32)((px16 >> 12u) & 0xFu)) + boost;
    ar_u32 g = ((ar_u32)((px16 >>  8u) & 0xFu)) + boost;
    ar_u32 b = ((ar_u32)((px16 >>  4u) & 0xFu)) + boost;
    return ar_pack_rgba4444(r, g, b, (ar_u32)(px16 & 0xFu));
}

AR_NOINLINE __attribute__((unused))
static void ar_fb_px(const ar_fb_t *fb, ar_i32 x, ar_i32 y, ar_u16 px16) {
    if (!fb->dst || x < 0 || y < 0 || (ar_u32)x >= fb->bw || (ar_u32)y >= fb->bh) return;
    if (fb->fmt == 1u) {
        ((ar_u16 *)fb->dst)[(ar_u32)y * fb->rowpx + (ar_u32)x] = px16;
    } else if (fb->fmt == 2u) {
        ((ar_u32 *)fb->dst)[(ar_u32)y * fb->rowpx + (ar_u32)x] = ar_rgba4444_to_abgr8888(px16);
    }
}

/* Transparent-preserving pixel write for Rain Over LiveView (preserves opaque Sony HUD!) */
AR_NOINLINE __attribute__((unused))
static void ar_fb_px_under_hud(const ar_fb_t *fb, ar_i32 x, ar_i32 y, ar_u16 px16) {
    if (!fb->dst || x < 0 || y < 0 || (ar_u32)x >= fb->bw || (ar_u32)y >= fb->bh) return;
    if (fb->fmt == 1u) {
        ar_u16 *p = (ar_u16 *)fb->dst + (ar_u32)y * fb->rowpx + (ar_u32)x;
        if ((*p & 0xFu) == 0u) *p = px16;
    } else if (fb->fmt == 2u) {
        ar_u32 *p = (ar_u32 *)fb->dst + (ar_u32)y * fb->rowpx + (ar_u32)x;
        if (((*p >> 24u) & 0xFFu) == 0u) *p = ar_rgba4444_to_abgr8888(px16);
    }
}

AR_NOINLINE
static void ar_fb_px2(const ar_fb_t *fb, ar_i32 sx, ar_i32 sy, ar_u16 px16) {
    if (!fb->dst || sx < 0 || sy < 0 || (ar_u32)(sx + 1) >= fb->bw || (ar_u32)(sy + 1) >= fb->bh) return;
    if (fb->fmt == 1u) {
        ar_u16 *r0 = (ar_u16 *)fb->dst + (ar_u32)sy * fb->rowpx + (ar_u32)sx;
        ar_u16 *r1 = r0 + fb->rowpx;
        r0[0] = px16; r0[1] = px16;
        r1[0] = px16; r1[1] = px16;
    } else if (fb->fmt == 2u) {
        ar_u32 px32 = ar_rgba4444_to_abgr8888(px16);
        ar_u32 *r0 = (ar_u32 *)fb->dst + (ar_u32)sy * fb->rowpx + (ar_u32)sx;
        ar_u32 *r1 = r0 + fb->rowpx;
        r0[0] = px32; r0[1] = px32;
        r1[0] = px32; r1[1] = px32;
    }
}

AR_NOINLINE
static void ar_fb_fill(const ar_fb_t *fb, ar_i32 x0, ar_i32 y0, ar_i32 w, ar_i32 h, ar_u16 px16) {
    if (!fb->dst || w <= 0 || h <= 0 || fb->bw == 0u || fb->bh == 0u) return;
    ar_i32 x1 = x0 + w;
    ar_i32 y1 = y0 + h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (ar_i32)fb->bw) x1 = (ar_i32)fb->bw;
    if (y1 > (ar_i32)fb->bh) y1 = (ar_i32)fb->bh;
    if (x0 >= x1 || y0 >= y1) return;

    if (fb->fmt == 1u) {
        for (ar_i32 y = y0; y < y1; y++) {
            ar_u16 *row = (ar_u16 *)fb->dst + (ar_u32)y * fb->rowpx;
            for (ar_i32 x = x0; x < x1; x++) row[x] = px16;
        }
    } else if (fb->fmt == 2u) {
        ar_u32 px32 = ar_rgba4444_to_abgr8888(px16);
        for (ar_i32 y = y0; y < y1; y++) {
            ar_u32 *row = (ar_u32 *)fb->dst + (ar_u32)y * fb->rowpx;
            for (ar_i32 x = x0; x < x1; x++) row[x] = px32;
        }
    }
}

/* Genuine 3D-lit beveled arcade block (cols_hishd=0 auto-computes top-left hi & bottom-right shd!) */
AR_NOINLINE
static void ar_fb_bevel(const ar_fb_t *fb, ar_i32 x, ar_i32 y, ar_i32 w, ar_i32 h,
                        ar_u16 col_core, ar_u32 cols_hishd, ar_i32 thick) {
    if (w <= 0 || h <= 0) return;
    ar_u16 col_hi  = cols_hishd ? (ar_u16)(cols_hishd >> 16u) : ar_bright_px16(col_core, 5u);
    ar_u16 col_shd = cols_hishd ? (ar_u16)(cols_hishd & 0xFFFFu) : ar_shade_px16(col_core, 7u);
    ar_fb_fill(fb, x, y, w, h, col_core);
    if (thick <= 0 || w <= thick * 2 || h <= thick * 2) return;
    ar_fb_fill(fb, x, y, w, thick, col_hi);
    ar_fb_fill(fb, x, y, thick, h, col_hi);
    ar_fb_fill(fb, x, y + h - thick, w, thick, col_shd);
    ar_fb_fill(fb, x + w - thick, y + thick, thick, h - thick, col_shd);
}

AR_NOINLINE
static void ar_fb_glyph(const ar_fb_t *fb, ar_i32 x, ar_i32 y, ar_u32 gidx, ar_u16 fg,
                        ar_u32 scale, ar_u32 under_hud) {
    if (gidx >= 56u || scale == 0u) return;
    for (ar_u32 ry = 0u; ry < 7u; ry++) {
        ar_u8 bits = k_ar_font5x7[gidx][ry];
        if (!bits) continue;
        for (ar_u32 rx = 0u; rx < 5u; rx++) {
            if ((bits & (1u << (4u - rx))) != 0u) {
                ar_i32 px = x + (ar_i32)(rx * scale);
                ar_i32 py = y + (ar_i32)(ry * scale);
                if (scale == 1u) {
                    if (under_hud) ar_fb_px_under_hud(fb, px, py, fg);
                    else           ar_fb_px(fb, px, py, fg);
                } else {
                    for (ar_u32 sy = 0u; sy < scale; sy++) {
                        for (ar_u32 sx = 0u; sx < scale; sx++) {
                            if (under_hud) ar_fb_px_under_hud(fb, px + (ar_i32)sx, py + (ar_i32)sy, fg);
                            else           ar_fb_px(fb, px + (ar_i32)sx, py + (ar_i32)sy, fg);
                        }
                    }
                }
            }
        }
    }
}

AR_NOINLINE
static void ar_fb_text(const ar_fb_t *fb, ar_i32 x, ar_i32 y, const char *s, ar_u16 fg, ar_u32 scale) {
    if (!s || scale == 0u) return;
    ar_i32 cx = x;
    ar_i32 adv = (ar_i32)(6u * scale);
    while (*s) {
        ar_u32 gi = ar_font_index(*s++);
        if (gi != 0u) ar_fb_glyph(fb, cx, y, gi, fg, scale, 0u);
        cx += adv;
    }
}

AR_NOINLINE
static ar_u32 ar_fmt_u32(char *dst, ar_u32 pos, ar_u32 cap, ar_u32 v) {
    char tmp[12];
    ar_u32 n = 0u;
    if (v == 0u) {
        if (pos + 1u < cap) { dst[pos++] = '0'; dst[pos] = '\0'; }
        return pos;
    }
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u && pos + 1u < cap) dst[pos++] = tmp[--n];
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

AR_NOINLINE
static ar_u32 ar_fmt_str(char *dst, ar_u32 pos, ar_u32 cap, const char *s) {
    while (s && *s && pos + 1u < cap) dst[pos++] = *s++;
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

/* =========================================================================
 * 4B. Shared Retro Arcade Cabinet Primitives (Sparks, SFX, Banners, STBAR)
 * ========================================================================= */
#define AR_PAIR16(hi, lo) ((((ar_u32)(hi)) << 16u) | ((ar_u32)(lo) & 0xFFFFu))

static inline void ar_queue_sfx_u32(ar_u32 *pending, ar_u32 cue) {
    if (!pending || cue == AR_SFX_NONE) return;
    if (*pending == AR_SFX_NONE || cue >= *pending) {
        *pending = cue;
    }
}

AR_NOINLINE
static void ar_sparks_spawn(ar_spark_t *sp, ar_u32 *rng,
                            ar_i32 cx, ar_i32 cy, ar_u32 count, ar_u32 cols_ab) {
    if (!sp || !rng || count == 0u) return;
    ar_u16 col_a = (ar_u16)(cols_ab >> 16u);
    ar_u16 col_b = (ar_u16)(cols_ab & 0xFFFFu);
    ar_u32 step_ang = 256u / count;
    if (step_ang == 0u) step_ang = 16u;
    ar_u32 spawned = 0u;
    for (ar_u32 i = 0u; i < AR_MAX_SPARKS && spawned < count; i++) {
        if (sp[i].life != 0u) continue;
        ar_u32 r = ar_xorshift32(rng);
        ar_u32 ang = (spawned * step_ang + (r & 31u)) & 255u;
        ar_i32 spd = 20 + (ar_i32)((r >> 6u) & 31u);
        sp[i].x_q4     = (ar_i16)(cx << 4);
        sp[i].y_q4     = (ar_i16)(cy << 4);
        sp[i].dx_q4    = (ar_i16)((ar_sin256_q12((ang + 64u) & 255u) * spd) >> 12);
        sp[i].dy_q4    = (ar_i16)((ar_sin256_q12(ang) * spd) >> 12);
        sp[i].col16    = ((spawned & 1u) == 0u) ? col_a : col_b;
        sp[i].max_life = (ar_u8)(10u + ((r >> 12u) & 7u));
        sp[i].life     = sp[i].max_life;
        spawned++;
    }
}

AR_NOINLINE
static void ar_sparks_step(ar_spark_t *sp, ar_i32 gravity_q4) {
    for (ar_u32 i = 0u; i < AR_MAX_SPARKS; i++) {
        if (sp[i].life == 0u) continue;
        sp[i].x_q4  = (ar_i16)(sp[i].x_q4 + sp[i].dx_q4);
        sp[i].y_q4  = (ar_i16)(sp[i].y_q4 + sp[i].dy_q4);
        sp[i].dy_q4 = (ar_i16)(sp[i].dy_q4 + gravity_q4);
        sp[i].dx_q4 = (ar_i16)(sp[i].dx_q4 - (sp[i].dx_q4 >> 4));
        sp[i].life--;
    }
}

AR_NOINLINE
static void ar_fb_sparks(const ar_fb_t *fb, const ar_spark_t *sp,
                         ar_i32 ox, ar_i32 oy, ar_i32 clip_w, ar_i32 clip_h, ar_u32 under_hud) {
    for (ar_u32 i = 0u; i < AR_MAX_SPARKS; i++) {
        if (sp[i].life == 0u) continue;
        ar_i32 rx = (ar_i32)sp[i].x_q4 >> 4;
        ar_i32 ry = (ar_i32)sp[i].y_q4 >> 4;
        if (rx < 0 || ry < 0 || rx + 3 > clip_w || ry + 3 > clip_h) continue;
        ar_i32 sx = ox + rx;
        ar_i32 sy = oy + ry;
        ar_u32 ml = sp[i].max_life ? (ar_u32)sp[i].max_life : 1u;
        ar_u32 sz = ((ar_u32)sp[i].life * 3u > ml * 2u) ? 3u :
                    (((ar_u32)sp[i].life * 3u > ml) ? 2u : 1u);
        ar_u32 shade = 6u + (((ar_u32)sp[i].life * 10u) / ml);
        ar_u16 c = ar_shade_px16(sp[i].col16, shade);
        if (under_hud) {
            if (((c >> 8u) & 0xFu) < 3u) c = (ar_u16)((c & 0xF0FFu) | (3u << 8u));
            for (ar_u32 dy = 0u; dy < sz; dy++) {
                for (ar_u32 dx = 0u; dx < sz; dx++) {
                    ar_fb_px_under_hud(fb, sx + (ar_i32)dx, sy + (ar_i32)dy, c);
                }
            }
        } else {
            ar_fb_fill(fb, sx, sy, (ar_i32)sz, (ar_i32)sz, c);
        }
    }
}

AR_NOINLINE
static void ar_fb_edge_flash(const ar_fb_t *fb, ar_i32 fx, ar_i32 fy, ar_i32 vp_h,
                             ar_u32 pain_ticks, ar_u32 bonus_ticks) {
    if (pain_ticks > 0u) {
        ar_u16 pcol = (pain_ticks > 5u) ? 0xE21Fu : 0x911Fu;
        ar_fb_fill(fb, fx,       fy,            640, 6, pcol);
        ar_fb_fill(fb, fx,       fy + vp_h - 6, 640, 6, pcol);
        ar_fb_fill(fb, fx,       fy,            6, vp_h, pcol);
        ar_fb_fill(fb, fx + 634, fy,            6, vp_h, pcol);
    } else if (bonus_ticks > 0u) {
        ar_u16 bcol = (bonus_ticks > 3u) ? 0xFE5Fu : 0xC92Fu;
        ar_fb_fill(fb, fx,       fy,            640, 4, bcol);
        ar_fb_fill(fb, fx,       fy + vp_h - 4, 640, 4, bcol);
        ar_fb_fill(fb, fx,       fy,            4, vp_h, bcol);
        ar_fb_fill(fb, fx + 636, fy,            4, vp_h, bcol);
    }
}

typedef struct ar_banner_def {
    ar_u16 fg;
    ar_u16 bd;
    char   txt[20];
} ar_banner_def_t;

static const ar_banner_def_t k_ar_banners[14] = {
    { 0xBBDFu, 0x668Fu, "SFX MUTED"        }, /*  1 */
    { 0x4FFFu, 0x2A6Fu, "SFX ENABLED"      }, /*  2 */
    { 0x5FFFu, 0x29DFu, "2X COMBO"         }, /*  3 */
    { 0xFE4Fu, 0xD81Fu, "3X COMBO"         }, /*  4 */
    { 0xF53Fu, 0xFE4Fu, "4X UNSTOPPABLE"   }, /*  5 */
    { 0xFF7Fu, 0xEA1Fu, "GOLD REEL +50"    }, /*  6 */
    { 0xFA3Fu, 0xE51Fu, "SPEED UP"         }, /*  7 */
    { 0xFF8Fu, 0x3EFFu, "STAGE CLEAR +200" }, /*  8 */
    { 0xEEFFu, 0x89BFu, "ARMOR CRACK +20"  }, /*  9 */
    { 0x4FFFu, 0x28DFu, "WIDE APERTURE"    }, /* 10 */
    { 0x4F7Fu, 0x2B4Fu, "EXTRA LIFE +1"    }, /* 11 */
    { 0xFF7Fu, 0xE92Fu, "BONUS +100"       }, /* 12 */
    { 0x8FFFu, 0x2E5Fu, "DATA SURGE"       }, /* 13 */
    { 0xFE5Fu, 0x3DFFu, "CRT PHOSPHOR"     }, /* 14 */
};

AR_NOINLINE
static void ar_fb_banner(const ar_fb_t *fb, ar_i32 cx, ar_i32 y, ar_u32 code, ar_u32 ticks) {
    if (ticks == 0u || code == AR_BANNER_NONE || code > 14u) return;
    const ar_banner_def_t *bd = &k_ar_banners[code - 1u];
    ar_u32 slen = 0u;
    while (bd->txt[slen]) slen++;
    ar_i32 pw = (ar_i32)(slen * 12u) + 22;
    ar_i32 bx = cx - (pw >> 1);
    ar_u16 bg = ((ticks & 4u) != 0u) ? 0x112Fu : 0x223Fu;
    ar_fb_bevel(fb, bx, y, pw, 22, bg, AR_PAIR16(bd->bd, 0x111Fu), 2);
    ar_fb_text(fb, bx + 12, y + 4, bd->txt, bd->fg, 2u);
}

AR_NOINLINE
static void ar_fb_gameover(const ar_fb_t *fb, ar_i32 fx, ar_i32 fy, ar_u32 score, ar_u32 hi) {
    ar_fb_bevel(fb, fx + 128, fy + 132, 384, 148, 0x112Fu, AR_PAIR16(0xF43Fu, 0x301Fu), 3);
    ar_fb_fill(fb, fx + 134, fy + 138, 372, 136, 0x001Fu);
    ar_fb_fill(fb, fx + 134, fy + 138, 372,   3, 0xA22Fu);
    ar_fb_text(fb, fx + 214, fy + 154, "GAME OVER", 0xF43Fu, 3u);
    char sbuf[40];
    ar_u32 p = 0u;
    p = ar_fmt_str(sbuf, p, sizeof(sbuf), "SCORE:");
    p = ar_fmt_u32(sbuf, p, sizeof(sbuf), score);
    p = ar_fmt_str(sbuf, p, sizeof(sbuf), "  HI:");
    p = ar_fmt_u32(sbuf, p, sizeof(sbuf), hi);
    ar_fb_text(fb, fx + 178, fy + 198, sbuf, 0xFE5Fu, 2u);
    ar_fb_text(fb, fx + 176, fy + 234, "TAP/CTR:PLAY * MENU:EXIT", 0xEEFFu, 2u);
}

/* Shared 640x64 Metallic Arcade Cabinet STBAR Chassis (accent_col=0 -> bit-exact DOOM!) */
AR_NOINLINE
static void ar_fb_stbar_chassis(const ar_fb_t *fb, ar_i32 fx, ar_i32 sy, ar_u16 accent_col) {
    ar_fb_fill(fb, fx, sy,      640, 64, 0x556Fu);
    ar_fb_fill(fb, fx, sy,      640,  2, accent_col ? accent_col : 0x99AFu);
    if (accent_col != 0u) {
        ar_fb_fill(fb, fx, sy + 2, 640, 1, 0x99AFu);
    }
    ar_fb_fill(fb, fx, sy + 62, 640,  2, 0x223Fu);
    for (ar_i32 rx = 8; rx < 632; rx += 16) {
        ar_fb_fill(fb, fx + rx,     sy + 4, 2, 56, 0x445Fu);
        ar_fb_fill(fb, fx + rx + 2, sy + 4, 1, 56, 0x667Fu);
    }
    static const ar_i32 k_wells[4][2] = {
        {   8, 118 },
        { 136, 136 },
        { 368, 136 },
        { 514, 118 },
    };
    for (ar_u32 i = 0u; i < 4u; i++) {
        ar_i32 wx = fx + k_wells[i][0];
        ar_i32 ww = k_wells[i][1];
        ar_fb_fill(fb, wx,     sy + 6,  ww,     52, 0x223Fu);
        ar_fb_fill(fb, wx + 2, sy + 8,  ww - 4, 48, 0x334Fu);
        ar_fb_fill(fb, wx + 2, sy + 54, ww - 4,  2, 0x778Fu);
    }
    ar_fb_fill(fb, fx + 280, sy,     80, 64, 0x334Fu);
    ar_fb_fill(fb, fx + 282, sy + 2, 76, 60, 0x112Fu);
    ar_fb_fill(fb, fx + 284, sy + 4, 72, 56, 0x222Fu);
}

/* =========================================================================
 * 5. Mode 1: "Mini-DOOM 3D" — Authentic 1993 DOOM E1M1 Textured Engine
 *    320x208 3D Viewport (2x crisp -> 640x416) + 640x64 Metallic STBAR HUD
 *    100% Pure Fixed-Point Integer Math (0 FP, 0 SIMD, 0 ABS64 pointers!)
 * ========================================================================= */

/* Authentic 16x16 E1M1 Hangar-inspired Multi-Room Map:
 *   0 = Open floor, 1 = STARTAN riveted panels, 2 = Stone castle bricks,
 *   3 = Glowing green CRT computer terminal, 4 = Sliding ribbed hazard blast door,
 *   5 = Glowing red/orange Exit Switch wall!
 * Layout:
 *   - Start Hangar (1..7, 6..8): spawns at (2.5, 7.5) looking East (+X) with
 *     STARTAN left, open Phobos Courtyard & mountain sky upper-left, glowing CRT
 *     terminals on royal blue carpet right, and sliding Blast Door ahead!
 *   - Open Courtyard (5..9, 1..5): stone bricks + F_SKY1 overcast mountain vista
 *   - NE Armor/Nukage Alcove (11..14, 1..4): green security armor + nukage seam
 *   - SW Computer Lab (1..7, 10..14): blue carpet + shells + medkit
 *   - East Blast Corridor (9..14, 6..9) & SE Exit Chamber (13..14, 11..14) w/ Exit Switch! */
static const ar_u8 k_ar_doom_map[AR_MAP_H][AR_MAP_W] = {
    { 1,1,1,1,2,2,2,2,2,2,2,1,1,1,1,1 },
    { 1,0,0,0,2,0,0,0,0,0,2,0,0,0,0,1 },
    { 1,0,0,0,2,0,0,0,0,0,2,0,0,0,0,1 },
    { 1,0,0,0,2,0,0,0,0,0,4,0,0,0,0,1 },
    { 1,0,0,0,2,0,0,0,0,0,2,0,0,0,0,1 },
    { 1,0,1,1,1,0,0,0,0,2,1,1,4,1,1,1 },
    { 1,0,0,0,0,0,0,0,1,0,0,0,0,0,0,1 },
    { 1,0,0,0,0,0,0,0,4,0,0,0,0,0,0,1 },
    { 1,0,0,0,0,0,0,0,1,0,0,0,0,0,0,1 },
    { 1,3,3,4,3,3,3,0,1,0,0,0,0,0,0,1 },
    { 1,0,0,0,0,0,0,0,1,1,0,0,1,1,1,1 },
    { 1,0,0,0,0,0,0,0,1,0,0,0,1,0,0,1 },
    { 1,0,2,0,0,3,0,0,4,0,0,0,4,0,5,1 },
    { 1,0,2,0,0,3,0,0,1,0,0,0,1,0,0,1 },
    { 1,0,0,0,0,0,0,0,1,0,0,0,1,0,0,1 },
    { 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1 },
};

/* Sector floor/ceiling theme map:
 *   0=Hangar steel tile, 1=Courtyard (F_SKY1 sky + stone patio),
 *   2=E1M1 Blue Carpet Computer Room, 3=Armor/Nukage Alcove, 4=Exit Chamber */
static const ar_u8 k_ar_doom_sector[AR_MAP_H][AR_MAP_W] = {
    { 0,0,0,0,1,1,1,1,1,1,1,3,3,3,3,0 },
    { 0,0,0,0,1,1,1,1,1,1,1,3,3,3,3,0 },
    { 0,0,0,0,1,1,1,1,1,1,1,3,3,3,3,0 },
    { 0,0,0,0,1,1,1,1,1,1,1,3,3,3,3,0 },
    { 0,0,0,0,1,1,1,1,1,1,1,3,3,3,3,0 },
    { 0,0,0,0,0,1,1,1,1,1,0,0,0,0,0,0 },
    { 0,0,0,0,0,1,1,1,0,0,0,0,0,0,0,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
    { 0,0,2,2,2,2,2,2,0,0,0,0,0,0,0,0 },
    { 0,2,2,2,2,2,2,2,0,0,0,0,0,0,0,0 },
    { 0,2,2,2,2,2,2,2,0,0,0,0,0,4,4,0 },
    { 0,2,2,2,2,2,2,2,0,0,0,0,0,4,4,0 },
    { 0,2,2,2,2,2,2,2,0,0,0,0,4,4,4,0 },
    { 0,2,2,2,2,2,2,2,0,0,0,0,0,4,4,0 },
    { 0,2,2,2,2,2,2,2,0,0,0,0,0,4,4,0 },
    { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 },
};

/* 6 sliding ribbed blast doors (mx, my) */
static const ar_u8 k_ar_door_locs[AR_DOOM_MAX_DOORS][2] = {
    {  8u,  7u }, /* Main Hangar -> East Blast Corridor */
    { 10u,  3u }, /* Courtyard -> NE Armor/Nukage Alcove */
    { 12u,  5u }, /* NE Armor Alcove -> East Blast Corridor */
    {  3u,  9u }, /* Hangar -> SW Blue-Carpet Computer Lab */
    {  8u, 12u }, /* SW Computer Lab -> SE Approach Hall */
    { 12u, 12u }, /* SE Approach Hall -> Exit Switch Chamber */
};

/* 8 Enemy spawns (x_q4, y_q4 [quarter-tiles], kind: 0=Imp, 1=Zombieman) */
static const ar_u8 k_ar_enemy_spawns[AR_DOOM_MAX_ENEMIES][3] = {
    { 25u, 27u, AR_ENEMY_IMP    }, /* (6.25, 6.75) Hangar archway Imp */
    { 28u, 33u, AR_ENEMY_ZOMBIE }, /* (7.00, 8.25) Hangar blue-carpet Zombieman */
    { 30u, 11u, AR_ENEMY_IMP    }, /* (7.50, 2.75) Phobos Courtyard Imp */
    { 52u, 10u, AR_ENEMY_IMP    }, /* (13.0, 2.50) NE Armor Alcove guardian Imp */
    { 46u, 30u, AR_ENEMY_ZOMBIE }, /* (11.5, 7.50) East Blast Corridor Zombieman */
    { 18u, 46u, AR_ENEMY_ZOMBIE }, /* (4.50, 11.5) SW Computer Lab Zombieman */
    { 42u, 52u, AR_ENEMY_IMP    }, /* (10.5, 13.0) SE Approach Hall Imp */
    { 54u, 54u, AR_ENEMY_IMP    }, /* (13.5, 13.5) Exit Chamber guardian Imp */
};

/* 8 Collectible Pickups (x_q4, y_q4 [quarter-tiles], kind) */
static const ar_u8 k_ar_pickup_spawns[AR_DOOM_MAX_PICKUPS][3] = {
    { 18u, 26u, AR_PICKUP_MEDKIT }, /* (4.50, 6.50) Hangar left Medkit (+25 HP) */
    { 20u, 34u, AR_PICKUP_SHELLS }, /* (5.00, 8.50) Hangar blue-carpet Shells (+4 AMMO) */
    { 52u,  6u, AR_PICKUP_ARMOR  }, /* (13.0, 1.50) NE Alcove Green Armor (+50 ARMOR) */
    { 26u,  7u, AR_PICKUP_SHELLS }, /* (6.50, 1.75) Courtyard Shells (+4 AMMO) */
    {  9u,  9u, AR_PICKUP_MEDKIT }, /* (2.25, 2.25) NW Storage Medkit (+25 HP) */
    { 10u, 54u, AR_PICKUP_SHELLS }, /* (2.50, 13.5) SW Computer Lab Shells (+4 AMMO) */
    { 46u, 34u, AR_PICKUP_MEDKIT }, /* (11.5, 8.50) East Hall Medkit (+25 HP) */
    { 40u, 46u, AR_PICKUP_SHELLS }, /* (10.0, 11.5) SE Hub Shells (+4 AMMO) */
};

/* Authentic 1993 DOOM RGBA4444 Palettes (0 ABS64 pointers — flat 2D arrays!) */
static const ar_u16 k_ar_wall_pal[5][16] = {
    /* 0: STARTAN green-gray riveted techbase */
    { 0x222Fu, 0x443Fu, 0x665Fu, 0x775Fu, 0x886Fu, 0x997Fu, 0xBB9Fu, 0x554Fu,
       0x343Fu, 0x564Fu, 0x963Fu, 0x232Fu, 0x776Fu, 0x887Fu, 0xAA8Fu, 0xCCBFu },
    /* 1: Weathered Stone Castle Bricks */
    { 0x222Fu, 0x333Fu, 0x544Fu, 0x654Fu, 0x765Fu, 0x876Fu, 0x987Fu, 0x555Fu,
       0x666Fu, 0x453Fu, 0x754Fu, 0x444Fu, 0x887Fu, 0x777Fu, 0x998Fu, 0xAA9Fu },
    /* 2: E1M1 Computer Terminal (indices >= 7 are emissive CRT / LEDs!) */
    { 0x112Fu, 0x334Fu, 0x456Fu, 0x678Fu, 0x89AFu, 0x131Fu, 0x162Fu, 0x2A4Fu,
       0x4F7Fu, 0xAFFFu, 0xF32Fu, 0xFB2Fu, 0x2CEFu, 0x234Fu, 0x567Fu, 0xFFFFu },
    /* 3: Sliding Ribbed Blast Door + Black/Yellow Hazard Caution Stripes */
    { 0x111Fu, 0x223Fu, 0x445Fu, 0x667Fu, 0x889Fu, 0xAABFu, 0xEB1Fu, 0xC81Fu,
       0x333Fu, 0xF41Fu, 0x3F5Fu, 0x556Fu, 0x778Fu, 0x99AFu, 0xCCDFu, 0xFFFFu },
    /* 4: Glowing Red/Orange Exit Switch Wall */
    { 0x111Fu, 0x333Fu, 0x555Fu, 0x777Fu, 0x999Fu, 0xDB1Fu, 0x711Fu, 0xC21Fu,
       0xF51Fu, 0xFA2Fu, 0xFFBFu, 0x2F5Fu, 0x444Fu, 0x666Fu, 0x888Fu, 0xFFFFu },
};

static const ar_u16 k_ar_spr_pal[2][16] = {
    /* 0: Enemies (Imp + Zombieman) */
    { 0x0000u, 0x211Fu, 0x532Fu, 0x853Fu, 0xB74Fu, 0xDC9Fu, 0xF21Fu, 0xA11Fu,
       0x252Fu, 0x483Fu, 0x6B5Fu, 0x543Fu, 0x445Fu, 0x889Fu, 0xF81Fu, 0xFF7Fu },
    /* 1: Pickups (Medkit, Shotgun Shells, Green Security Armor) */
    { 0x0000u, 0x112Fu, 0x556Fu, 0x99AFu, 0xCCDFu, 0xEEFFu, 0xB11Fu, 0xF22Fu,
       0x431Fu, 0x753Fu, 0xD92Fu, 0xFE5Fu, 0x051Fu, 0x193Fu, 0x3D5Fu, 0x8F9Fu },
};

static const ar_u16 k_ar_shotgun_pal[16] = {
    0x0000u, 0x111Fu, 0x223Fu, 0x445Fu, 0x667Fu, 0x99AFu, 0xCCDFu, 0xF92Fu,
    0x421Fu, 0x742Fu, 0xA63Fu, 0x342Fu, 0x754Fu, 0xB86Fu, 0xE42Fu, 0xFF7Fu
};

static const ar_u16 k_ar_face_pal[16] = {
    0x222Fu, 0x111Fu, 0x421Fu, 0x642Fu, 0x863Fu, 0x743Fu, 0xA64Fu, 0xD96Fu,
    0xFB8Fu, 0xEEEFu, 0x26AFu, 0x353Fu, 0x575Fu, 0x911Fu, 0xE22Fu, 0x523Fu
};

static const ar_u8 k_ar_wall_tex[5][128] = {
    { /* 0 */
        0x56u, 0x66u, 0x66u, 0x66u, 0x66u, 0x66u, 0x66u, 0x65u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u,
        0x55u, 0x55u, 0x55u, 0x50u, 0x55u, 0x55u, 0x55u, 0x50u, 0x56u, 0x33u, 0x43u, 0x60u, 0x56u, 0x34u, 0x33u, 0x60u,
        0x53u, 0x44u, 0x37u, 0x30u, 0x53u, 0x37u, 0x44u, 0x30u, 0x53u, 0x3Au, 0x43u, 0x30u, 0x54u, 0x43u, 0x33u, 0x20u,
        0x56u, 0x23u, 0x32u, 0x60u, 0x56u, 0x23u, 0xA2u, 0x60u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x55u, 0x50u, 0x55u, 0x55u, 0x55u, 0x50u, 0x55u, 0x55u, 0x34u, 0x60u, 0x56u, 0x33u, 0x46u, 0x50u, 0x63u, 0x43u,
        0x43u, 0x30u, 0x53u, 0x74u, 0x33u, 0x30u, 0x33u, 0x74u, 0x32u, 0x60u, 0x56u, 0x23u, 0x32u, 0x60u, 0x62u, 0x33u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x99u, 0x99u, 0x99u, 0x99u, 0x99u, 0x99u, 0x99u, 0x99u,
        0x88u, 0xB8u, 0x8Bu, 0x88u, 0x88u, 0xB8u, 0x8Bu, 0x88u, 0x18u, 0x88u, 0x88u, 0x81u, 0x18u, 0x88u, 0x88u, 0x81u,
    },
    { /* 1 */
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x06u, 0x65u, 0x65u, 0x65u, 0x06u, 0x66u, 0x56u, 0x56u,
        0x04u, 0x34u, 0xA3u, 0x42u, 0x08u, 0x78u, 0x79u, 0x72u, 0x03u, 0x23u, 0x43u, 0x21u, 0x07u, 0x28u, 0x77u, 0x21u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x56u, 0x55u, 0x06u, 0x65u, 0x65u, 0x65u, 0x06u, 0x65u,
        0x78u, 0x72u, 0x03u, 0x43u, 0xA4u, 0x32u, 0x04u, 0x34u, 0x72u, 0x81u, 0x02u, 0x39u, 0x32u, 0x31u, 0x03u, 0x23u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x65u, 0x06u, 0x65u, 0x65u, 0x66u, 0x06u, 0x65u, 0x65u,
        0x42u, 0x08u, 0x79u, 0x78u, 0x72u, 0x03u, 0xA4u, 0x34u, 0x31u, 0x07u, 0x27u, 0x82u, 0x71u, 0x02u, 0x32u, 0x32u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x56u, 0x56u, 0x55u, 0x06u, 0x65u, 0x66u, 0x55u, 0x06u,
        0x34u, 0xA3u, 0x42u, 0x04u, 0x34u, 0x93u, 0x42u, 0x08u, 0x23u, 0x23u, 0x21u, 0x03u, 0x23u, 0x23u, 0x21u, 0x07u,
    },
    { /* 2 */
        0x44u, 0x44u, 0x44u, 0x44u, 0x44u, 0x44u, 0x44u, 0x44u, 0x31u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x13u,
        0x31u, 0x00u, 0x00u, 0x00u, 0x10u, 0x00u, 0x00u, 0x03u, 0x31u, 0x05u, 0x58u, 0x50u, 0x10u, 0x5Cu, 0x5Cu, 0x03u,
        0x31u, 0x05u, 0x89u, 0x80u, 0x10u, 0xCCu, 0x7Cu, 0x03u, 0x31u, 0x07u, 0x85u, 0x80u, 0x10u, 0x5Cu, 0x9Cu, 0x03u,
        0x31u, 0x05u, 0x67u, 0x50u, 0x10u, 0x7Cu, 0xC7u, 0x03u, 0x31u, 0x06u, 0x65u, 0x60u, 0x10u, 0x5Cu, 0x5Cu, 0x03u,
        0x31u, 0x00u, 0x00u, 0x00u, 0x10u, 0x00u, 0x00u, 0x03u, 0x32u, 0x22u, 0x22u, 0x22u, 0x22u, 0x22u, 0x22u, 0x23u,
        0x31u, 0xA1u, 0xB1u, 0x81u, 0x1Du, 0x2Du, 0x2Du, 0x13u, 0x31u, 0x11u, 0x11u, 0x11u, 0x12u, 0xD2u, 0xD2u, 0x13u,
        0x31u, 0xD2u, 0xD2u, 0xD2u, 0x1Du, 0x2Du, 0x2Du, 0x13u, 0x31u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x13u,
        0x22u, 0x22u, 0x22u, 0x22u, 0x22u, 0x22u, 0x22u, 0x22u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    },
    { /* 3 */
        0x66u, 0x00u, 0x66u, 0x00u, 0x66u, 0x00u, 0x66u, 0x00u, 0x06u, 0x60u, 0x06u, 0x60u, 0x06u, 0x60u, 0x06u, 0x60u,
        0x00u, 0x77u, 0x00u, 0x77u, 0x00u, 0x77u, 0x00u, 0x77u, 0x11u, 0x11u, 0x11u, 0x10u, 0x01u, 0x11u, 0x11u, 0x11u,
        0x55u, 0x55u, 0x55u, 0x40u, 0x04u, 0x55u, 0x55u, 0x55u, 0x38u, 0x33u, 0x33u, 0x20u, 0x02u, 0x33u, 0x33u, 0x83u,
        0x11u, 0x11u, 0x11u, 0x10u, 0x01u, 0x11u, 0x11u, 0x11u, 0x55u, 0x55u, 0x54u, 0x90u, 0x09u, 0x45u, 0x55u, 0x55u,
        0x33u, 0x33u, 0x32u, 0x90u, 0x09u, 0x23u, 0x33u, 0x33u, 0x11u, 0x11u, 0x11u, 0x10u, 0x01u, 0x11u, 0x11u, 0x11u,
        0x55u, 0x55u, 0x55u, 0x40u, 0x04u, 0x55u, 0x55u, 0x55u, 0x38u, 0x33u, 0x33u, 0x20u, 0x02u, 0x33u, 0x33u, 0x83u,
        0x11u, 0x11u, 0x11u, 0x10u, 0x01u, 0x11u, 0x11u, 0x11u, 0x77u, 0x00u, 0x77u, 0x00u, 0x77u, 0x00u, 0x77u, 0x00u,
        0x06u, 0x60u, 0x06u, 0x60u, 0x06u, 0x60u, 0x06u, 0x60u, 0x00u, 0x66u, 0x00u, 0x66u, 0x00u, 0x66u, 0x00u, 0x66u,
    },
    { /* 4 */
        0x55u, 0x00u, 0x55u, 0x00u, 0x55u, 0x00u, 0x55u, 0x00u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u,
        0x43u, 0x20u, 0x78u, 0x70u, 0x07u, 0x87u, 0x02u, 0x34u, 0x42u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x24u,
        0x42u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x24u, 0x42u, 0x10u, 0x67u, 0x88u, 0x88u, 0x76u, 0x01u, 0x24u,
        0x42u, 0x10u, 0x78u, 0x9Au, 0xA9u, 0x87u, 0x01u, 0x24u, 0x42u, 0x10u, 0x89u, 0xAAu, 0xAAu, 0x98u, 0x01u, 0x24u,
        0x42u, 0x10u, 0x89u, 0xAAu, 0xAAu, 0x98u, 0x01u, 0x24u, 0x42u, 0x10u, 0x78u, 0x9Au, 0xA9u, 0x87u, 0x01u, 0x24u,
        0x42u, 0x10u, 0x67u, 0x88u, 0x88u, 0x76u, 0x01u, 0x24u, 0x42u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x24u,
        0x42u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x24u, 0x43u, 0x22u, 0x22u, 0x22u, 0x22u, 0x22u, 0x22u, 0x34u,
        0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x00u, 0x55u, 0x00u, 0x55u, 0x00u, 0x55u, 0x00u, 0x55u,
    },
};

static const ar_u8 k_ar_spr_tex[11][128] = {
    { /* 0 */
        0x00u, 0x00u, 0x05u, 0x00u, 0x00u, 0x50u, 0x00u, 0x00u, 0x00u, 0x00u, 0x13u, 0x11u, 0x11u, 0x31u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x13u, 0x43u, 0x34u, 0x31u, 0x00u, 0x00u, 0x00u, 0x00u, 0x16u, 0x32u, 0x23u, 0x61u, 0x00u, 0x00u,
        0x00u, 0x05u, 0x13u, 0x37u, 0x73u, 0x31u, 0x50u, 0x00u, 0x00u, 0x13u, 0x14u, 0x43u, 0x34u, 0x41u, 0x31u, 0x00u,
        0x00u, 0x14u, 0x33u, 0x44u, 0x44u, 0x33u, 0x41u, 0x00u, 0x01u, 0x52u, 0x33u, 0x32u, 0x23u, 0x33u, 0x25u, 0x10u,
        0x01u, 0x20u, 0x13u, 0x43u, 0x34u, 0x31u, 0x02u, 0x10u, 0x00u, 0x00u, 0x12u, 0x33u, 0x33u, 0x21u, 0x00u, 0x00u,
        0x00u, 0x01u, 0x34u, 0x10u, 0x01u, 0x34u, 0x10u, 0x00u, 0x00u, 0x01u, 0x32u, 0x10u, 0x01u, 0x23u, 0x10u, 0x00u,
        0x00u, 0x13u, 0x21u, 0x00u, 0x00u, 0x12u, 0x31u, 0x00u, 0x00u, 0x12u, 0x10u, 0x00u, 0x00u, 0x01u, 0x32u, 0x10u,
        0x01u, 0x51u, 0x00u, 0x00u, 0x00u, 0x00u, 0x15u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    },
    { /* 1 */
        0x00u, 0x00u, 0x05u, 0x00u, 0x00u, 0x50u, 0x00u, 0x00u, 0x00u, 0x00u, 0x13u, 0x11u, 0x11u, 0x31u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x13u, 0x43u, 0x34u, 0x31u, 0x00u, 0x00u, 0x00u, 0x00u, 0x16u, 0x32u, 0x23u, 0x61u, 0x00u, 0x00u,
        0x00u, 0x05u, 0x13u, 0x37u, 0x73u, 0x31u, 0x50u, 0x00u, 0x00u, 0x13u, 0x14u, 0x43u, 0x34u, 0x41u, 0x31u, 0x00u,
        0x01u, 0x43u, 0x33u, 0x44u, 0x44u, 0x33u, 0x34u, 0x10u, 0x01u, 0x52u, 0x01u, 0x32u, 0x23u, 0x10u, 0x25u, 0x10u,
        0x00u, 0x00u, 0x01u, 0x43u, 0x34u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x12u, 0x33u, 0x33u, 0x21u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x13u, 0x41u, 0x13u, 0x41u, 0x00u, 0x00u, 0x00u, 0x01u, 0x23u, 0x10u, 0x01u, 0x32u, 0x10u, 0x00u,
        0x00u, 0x01u, 0x32u, 0x10u, 0x00u, 0x12u, 0x31u, 0x00u, 0x00u, 0x01u, 0x21u, 0x00u, 0x00u, 0x01u, 0x21u, 0x00u,
        0x00u, 0x15u, 0x10u, 0x00u, 0x00u, 0x01u, 0x51u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    },
    { /* 2 */
        0x0Eu, 0xF0u, 0x05u, 0x00u, 0x00u, 0x50u, 0x0Fu, 0xE0u, 0xEFu, 0xF1u, 0x13u, 0x11u, 0x11u, 0x31u, 0x1Fu, 0xFEu,
        0x0Eu, 0xE1u, 0x34u, 0x33u, 0x43u, 0x34u, 0x1Eu, 0xE0u, 0x00u, 0x13u, 0x16u, 0x32u, 0x23u, 0x61u, 0x31u, 0x00u,
        0x00u, 0x14u, 0x13u, 0x37u, 0x73u, 0x31u, 0x41u, 0x00u, 0x00u, 0x01u, 0x34u, 0x43u, 0x34u, 0x43u, 0x10u, 0x00u,
        0x00u, 0x00u, 0x13u, 0x44u, 0x44u, 0x31u, 0x00u, 0x00u, 0x00u, 0x00u, 0x12u, 0x32u, 0x23u, 0x21u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x13u, 0x43u, 0x34u, 0x31u, 0x00u, 0x00u, 0x00u, 0x01u, 0x23u, 0x32u, 0x23u, 0x32u, 0x10u, 0x00u,
        0x00u, 0x01u, 0x34u, 0x10u, 0x01u, 0x43u, 0x10u, 0x00u, 0x00u, 0x13u, 0x21u, 0x00u, 0x00u, 0x12u, 0x31u, 0x00u,
        0x00u, 0x12u, 0x10u, 0x00u, 0x00u, 0x01u, 0x21u, 0x00u, 0x01u, 0x32u, 0x10u, 0x00u, 0x00u, 0x01u, 0x23u, 0x10u,
        0x01u, 0x51u, 0x00u, 0x00u, 0x00u, 0x00u, 0x15u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    },
    { /* 3 */
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x07u, 0x70u, 0x07u, 0x70u, 0x00u, 0x00u,
        0x00u, 0x07u, 0x12u, 0x31u, 0x13u, 0x21u, 0x70u, 0x00u, 0x00u, 0x71u, 0x34u, 0x37u, 0x73u, 0x43u, 0x17u, 0x00u,
        0x07u, 0x12u, 0x33u, 0x76u, 0x67u, 0x33u, 0x21u, 0x70u, 0x07u, 0x71u, 0x12u, 0x27u, 0x72u, 0x21u, 0x17u, 0x70u,
        0x00u, 0x77u, 0x77u, 0x77u, 0x77u, 0x77u, 0x77u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    },
    { /* 4 */
        0x00u, 0x00u, 0x01u, 0x88u, 0x88u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x18u, 0x9Au, 0xA9u, 0x81u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x11u, 0x55u, 0x55u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u, 0x15u, 0x15u, 0x51u, 0x51u, 0x00u, 0x00u,
        0x00u, 0x01u, 0x89u, 0x57u, 0x75u, 0x98u, 0x10u, 0x00u, 0x00u, 0x18u, 0x9Au, 0x99u, 0x99u, 0xA9u, 0x81u, 0x00u,
        0x00u, 0x19u, 0x98u, 0x99u, 0x99u, 0x89u, 0x91u, 0x00u, 0x00u, 0x15u, 0x18u, 0x99u, 0x99u, 0x1Du, 0xD1u, 0x00u,
        0x00u, 0x11u, 0x01u, 0xCCu, 0xCCu, 0xDDu, 0xDDu, 0x10u, 0x00u, 0x00u, 0x1Bu, 0xB1u, 0x1Bu, 0xB1u, 0x10u, 0x00u,
        0x00u, 0x01u, 0xBBu, 0xB1u, 0x1Bu, 0xBBu, 0x10u, 0x00u, 0x00u, 0x01u, 0xBBu, 0x10u, 0x01u, 0xBBu, 0x10u, 0x00u,
        0x00u, 0x1Bu, 0xB1u, 0x00u, 0x00u, 0x1Bu, 0xB1u, 0x00u, 0x00u, 0x11u, 0x10u, 0x00u, 0x00u, 0x01u, 0xBBu, 0x10u,
        0x00u, 0x11u, 0x10u, 0x00u, 0x00u, 0x01u, 0x11u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    },
    { /* 5 */
        0x00u, 0x00u, 0x01u, 0x88u, 0x88u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x18u, 0x9Au, 0xA9u, 0x81u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x11u, 0x55u, 0x55u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u, 0x15u, 0x15u, 0x51u, 0x51u, 0x00u, 0x00u,
        0x00u, 0x01u, 0x89u, 0x57u, 0x75u, 0x98u, 0x10u, 0x00u, 0x00u, 0x18u, 0x9Au, 0x99u, 0x99u, 0xA9u, 0x81u, 0x00u,
        0x00u, 0x19u, 0x98u, 0x99u, 0x99u, 0x89u, 0x91u, 0x00u, 0x00u, 0x15u, 0x18u, 0x99u, 0x99u, 0x1Du, 0xD1u, 0x00u,
        0x00u, 0x00u, 0x01u, 0xCCu, 0xCCu, 0xDDu, 0xDDu, 0x10u, 0x00u, 0x00u, 0x1Bu, 0xB1u, 0x1Bu, 0xB1u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x1Bu, 0xB1u, 0x1Bu, 0xB1u, 0x00u, 0x00u, 0x00u, 0x01u, 0xBBu, 0x10u, 0x01u, 0xBBu, 0x10u, 0x00u,
        0x00u, 0x01u, 0xBBu, 0x10u, 0x01u, 0xBBu, 0x10u, 0x00u, 0x00u, 0x01u, 0x11u, 0x00u, 0x00u, 0x11u, 0x10u, 0x00u,
        0x00u, 0x01u, 0x11u, 0x00u, 0x00u, 0x11u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    },
    { /* 6 */
        0x00u, 0x00u, 0x01u, 0x88u, 0x88u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x18u, 0x9Au, 0xA9u, 0x81u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x11u, 0x55u, 0x55u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u, 0x15u, 0x15u, 0x51u, 0x51u, 0x00u, 0x00u,
        0x00u, 0x01u, 0x89u, 0x57u, 0x75u, 0x98u, 0x10u, 0xE0u, 0x00u, 0x18u, 0x9Au, 0x99u, 0x99u, 0xA9u, 0x1Eu, 0xFEu,
        0x00u, 0x19u, 0x98u, 0x99u, 0x99u, 0xCCu, 0xFFu, 0xFEu, 0x00u, 0x15u, 0x18u, 0x99u, 0x99u, 0xCCu, 0xDEu, 0xFEu,
        0x00u, 0x00u, 0x18u, 0x99u, 0x99u, 0x11u, 0x00u, 0xE0u, 0x00u, 0x00u, 0x1Bu, 0xB1u, 0x1Bu, 0xB1u, 0x00u, 0x00u,
        0x00u, 0x01u, 0xBBu, 0x10u, 0x01u, 0xBBu, 0x10u, 0x00u, 0x00u, 0x01u, 0xBBu, 0x10u, 0x01u, 0xBBu, 0x10u, 0x00u,
        0x00u, 0x1Bu, 0xB1u, 0x00u, 0x00u, 0x1Bu, 0xB1u, 0x00u, 0x00u, 0x11u, 0x10u, 0x00u, 0x00u, 0x01u, 0x11u, 0x00u,
        0x00u, 0x11u, 0x10u, 0x00u, 0x00u, 0x01u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    },
    { /* 7 */
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x77u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x71u, 0x89u, 0x91u, 0x15u, 0x51u, 0x70u, 0x00u, 0x07u, 0x18u, 0x9Au, 0x97u, 0x75u, 0x65u, 0x17u, 0x00u,
        0x07u, 0x1Bu, 0xBBu, 0x76u, 0x67u, 0x89u, 0x1Cu, 0x70u, 0x07u, 0x71u, 0x11u, 0x77u, 0x77u, 0x11u, 0x1Du, 0xD0u,
        0x00u, 0x77u, 0x77u, 0x77u, 0x77u, 0x77u, 0x77u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    },
    { /* 8 */
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x11u, 0x11u, 0x10u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x12u, 0x33u, 0x33u, 0x21u, 0x00u, 0x00u, 0x00u, 0x11u, 0x15u, 0x55u, 0x55u, 0x51u, 0x11u, 0x00u,
        0x01u, 0x55u, 0x54u, 0x47u, 0x74u, 0x45u, 0x55u, 0x10u, 0x01u, 0x54u, 0x44u, 0x47u, 0x74u, 0x44u, 0x43u, 0x10u,
        0x01u, 0x54u, 0x47u, 0x77u, 0x77u, 0x74u, 0x43u, 0x10u, 0x01u, 0x54u, 0x47u, 0x76u, 0x67u, 0x74u, 0x43u, 0x10u,
        0x01u, 0x44u, 0x44u, 0x47u, 0x74u, 0x44u, 0x33u, 0x10u, 0x01u, 0x43u, 0x34u, 0x47u, 0x74u, 0x43u, 0x32u, 0x10u,
        0x01u, 0x33u, 0x33u, 0x33u, 0x33u, 0x33u, 0x22u, 0x10u, 0x01u, 0x22u, 0x22u, 0x22u, 0x22u, 0x22u, 0x22u, 0x10u,
        0x00u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    },
    { /* 9 */
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x10u, 0x11u, 0x01u, 0x10u, 0x11u, 0x00u,
        0x00u, 0x1Bu, 0xA1u, 0xBAu, 0x1Bu, 0xA1u, 0xBAu, 0x10u, 0x00u, 0x17u, 0x61u, 0x76u, 0x17u, 0x61u, 0x76u, 0x10u,
        0x01u, 0x17u, 0x61u, 0x76u, 0x17u, 0x61u, 0x76u, 0x11u, 0x01u, 0x99u, 0x99u, 0x99u, 0x99u, 0x99u, 0x99u, 0x81u,
        0x01u, 0x99u, 0x89u, 0x99u, 0x99u, 0x98u, 0x99u, 0x81u, 0x01u, 0x99u, 0x99u, 0x88u, 0x88u, 0x99u, 0x99u, 0x81u,
        0x01u, 0x89u, 0x99u, 0x99u, 0x99u, 0x99u, 0x98u, 0x81u, 0x01u, 0x88u, 0x88u, 0x88u, 0x88u, 0x88u, 0x88u, 0x81u,
        0x00u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x11u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    },
    { /* 10 */
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x01u, 0x11u, 0x00u, 0x00u, 0x11u, 0x10u, 0x00u, 0x00u, 0x1Eu, 0xDEu, 0x10u, 0x01u, 0xEDu, 0xE1u, 0x00u,
        0x00u, 0x1Du, 0xCDu, 0x11u, 0x11u, 0xDCu, 0xD1u, 0x00u, 0x00u, 0x1Du, 0xEFu, 0xFDu, 0xDFu, 0xFEu, 0xD1u, 0x00u,
        0x01u, 0x1Du, 0xEEu, 0xEFu, 0xFEu, 0xEEu, 0x11u, 0x00u, 0x01u, 0xCDu, 0xEDu, 0xDDu, 0xDDu, 0xEDu, 0xC1u, 0x00u,
        0x01u, 0xCDu, 0xDDu, 0xDEu, 0xEDu, 0xDDu, 0xDCu, 0x10u, 0x01u, 0xCCu, 0xDDu, 0xDEu, 0xEDu, 0xDDu, 0xCCu, 0x10u,
        0x00u, 0x1Cu, 0xDDu, 0xDDu, 0xDDu, 0xDDu, 0xC1u, 0x00u, 0x00u, 0x1Cu, 0xCDu, 0xEEu, 0xEEu, 0xDCu, 0xC1u, 0x00u,
        0x00u, 0x01u, 0xCCu, 0xDDu, 0xDDu, 0xCCu, 0x10u, 0x00u, 0x00u, 0x01u, 0xCCu, 0xCCu, 0xCCu, 0xCCu, 0x10u, 0x00u,
        0x00u, 0x00u, 0x11u, 0x11u, 0x11u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    },
};

static const ar_u8 k_ar_shotgun_tex[416] = {
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x07u, 0x70u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x16u, 0x51u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x16u, 0x51u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x36u, 0x52u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x36u, 0x52u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x46u, 0x53u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x13u, 0x46u, 0x53u, 0x21u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x13u, 0x46u, 0x53u, 0x21u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x14u, 0x56u, 0x54u, 0x31u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x34u, 0x56u, 0x54u, 0x32u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x34u, 0x56u, 0x54u, 0x32u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x23u, 0x45u, 0x54u, 0x32u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x12u, 0x34u, 0x56u, 0x54u, 0x32u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x12u, 0x34u, 0x45u, 0x44u, 0x32u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x89u, 0xAAu, 0x99u, 0x9Au, 0xA9u, 0x81u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x89u, 0xAAu, 0x99u, 0x9Au, 0xA9u, 0x81u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x88u, 0x99u, 0x88u, 0x89u, 0x98u, 0x81u, 0x10u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x18u, 0x9Au, 0xAAu, 0x99u, 0x9Au, 0xAAu, 0x98u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x18u, 0x99u, 0x99u, 0x88u, 0x89u, 0x99u, 0x98u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x18u, 0x89u, 0xAAu, 0x99u, 0x9Au, 0xA9u, 0x88u, 0x11u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x01u, 0xCDu, 0x18u, 0x99u, 0x88u, 0x89u, 0x98u, 0x1Du, 0xC1u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x1Cu, 0xDDu, 0x18u, 0x9Au, 0x99u, 0x9Au, 0x98u, 0x1Du, 0xDCu, 0x10u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x1Cu, 0xDDu, 0x18u, 0x89u, 0x99u, 0x99u, 0x88u, 0x1Du, 0xDCu, 0x10u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x01u, 0xBCu, 0xCDu, 0x12u, 0x34u, 0x55u, 0x43u, 0x21u, 0xDCu, 0xCBu, 0x10u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x01u, 0xBBu, 0xCCu, 0x12u, 0x34u, 0x44u, 0x43u, 0x21u, 0xCCu, 0xBBu, 0x10u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x1Bu, 0xBBu, 0xCCu, 0x11u, 0x23u, 0x33u, 0x32u, 0x11u, 0xCCu, 0xBBu, 0xB1u, 0x00u, 0x00u, 0x00u,
};

static const ar_u8 k_ar_face_tex[3][144] = {
    { /* 0 */
        0x00u, 0x00u, 0x11u, 0x11u, 0x11u, 0x11u, 0x00u, 0x00u, 0x00u, 0x01u, 0x23u, 0x43u, 0x34u, 0x32u, 0x10u, 0x00u,
        0x00u, 0x12u, 0x33u, 0x44u, 0x44u, 0x33u, 0x21u, 0x00u, 0x00u, 0x12u, 0x23u, 0x33u, 0x33u, 0x32u, 0x21u, 0x00u,
        0x00u, 0x12u, 0x16u, 0x78u, 0x87u, 0x61u, 0x21u, 0x00u, 0x00u, 0x16u, 0x78u, 0x88u, 0x88u, 0x87u, 0x61u, 0x00u,
        0x01u, 0x67u, 0x55u, 0x67u, 0x76u, 0x55u, 0x76u, 0x10u, 0x01u, 0x67u, 0x9Au, 0x17u, 0x71u, 0xA9u, 0x76u, 0x10u,
        0x01u, 0x67u, 0x66u, 0x78u, 0x87u, 0x66u, 0x76u, 0x10u, 0x00u, 0x16u, 0x77u, 0x88u, 0x88u, 0x77u, 0x61u, 0x00u,
        0x00u, 0x16u, 0x77u, 0x57u, 0x75u, 0x77u, 0x61u, 0x00u, 0x00u, 0x15u, 0x67u, 0x77u, 0x77u, 0x76u, 0x51u, 0x00u,
        0x00u, 0x01u, 0x56u, 0x11u, 0x11u, 0x65u, 0x10u, 0x00u, 0x00u, 0x01u, 0x56u, 0x77u, 0x77u, 0x65u, 0x10u, 0x00u,
        0x00u, 0x00u, 0x15u, 0x66u, 0x66u, 0x51u, 0x00u, 0x00u, 0x00u, 0x01u, 0xB1u, 0x55u, 0x55u, 0x1Bu, 0x10u, 0x00u,
        0x00u, 0x1Bu, 0xCBu, 0xB1u, 0x1Bu, 0xBCu, 0xB1u, 0x00u, 0x01u, 0xBBu, 0xBBu, 0xBBu, 0xBBu, 0xBBu, 0xBBu, 0x10u,
    },
    { /* 1 */
        0x00u, 0x00u, 0x11u, 0x11u, 0x11u, 0x11u, 0x00u, 0x00u, 0x00u, 0x01u, 0x23u, 0x43u, 0x34u, 0x32u, 0x10u, 0x00u,
        0x00u, 0x12u, 0x33u, 0x44u, 0x44u, 0x33u, 0x21u, 0x00u, 0x00u, 0x12u, 0x23u, 0x33u, 0x33u, 0x32u, 0x21u, 0x00u,
        0x00u, 0x12u, 0x16u, 0x78u, 0x87u, 0x61u, 0x21u, 0x00u, 0x00u, 0x16u, 0x78u, 0x88u, 0x88u, 0x87u, 0x61u, 0x00u,
        0x01u, 0x67u, 0x55u, 0x67u, 0x76u, 0x55u, 0x76u, 0x10u, 0x01u, 0x67u, 0x9Au, 0x17u, 0x71u, 0xA9u, 0x76u, 0x10u,
        0x01u, 0x67u, 0x66u, 0x78u, 0x87u, 0x66u, 0x76u, 0x10u, 0x00u, 0x16u, 0x77u, 0x88u, 0x88u, 0x77u, 0x61u, 0x00u,
        0x00u, 0x16u, 0x77u, 0x57u, 0x75u, 0x77u, 0x61u, 0x00u, 0x00u, 0x15u, 0x19u, 0x99u, 0x99u, 0x91u, 0x51u, 0x00u,
        0x00u, 0x01u, 0x51u, 0x99u, 0x99u, 0x15u, 0x10u, 0x00u, 0x00u, 0x01u, 0x56u, 0x77u, 0x77u, 0x65u, 0x10u, 0x00u,
        0x00u, 0x00u, 0x15u, 0x66u, 0x66u, 0x51u, 0x00u, 0x00u, 0x00u, 0x01u, 0xB1u, 0x55u, 0x55u, 0x1Bu, 0x10u, 0x00u,
        0x00u, 0x1Bu, 0xCBu, 0xB1u, 0x1Bu, 0xBCu, 0xB1u, 0x00u, 0x01u, 0xBBu, 0xBBu, 0xBBu, 0xBBu, 0xBBu, 0xBBu, 0x10u,
    },
    { /* 2 */
        0x00u, 0x00u, 0x11u, 0x11u, 0x11u, 0x11u, 0x00u, 0x00u, 0x00u, 0x01u, 0x23u, 0x43u, 0x34u, 0x32u, 0x10u, 0x00u,
        0x00u, 0x12u, 0x33u, 0x44u, 0x44u, 0x33u, 0x21u, 0x00u, 0x00u, 0x12u, 0x23u, 0x33u, 0x33u, 0x32u, 0x21u, 0x00u,
        0x00u, 0x12u, 0x16u, 0x78u, 0x87u, 0x61u, 0x21u, 0x00u, 0x00u, 0x16u, 0x55u, 0x78u, 0x87u, 0x55u, 0x61u, 0x00u,
        0x01u, 0x67u, 0x11u, 0x17u, 0x71u, 0x11u, 0x76u, 0x10u, 0x01u, 0x67u, 0x55u, 0x78u, 0x87u, 0x55u, 0x76u, 0x10u,
        0x01u, 0x67u, 0x67u, 0x88u, 0x88u, 0x76u, 0x76u, 0x10u, 0x00u, 0x16u, 0x77u, 0x57u, 0x75u, 0x77u, 0x61u, 0x00u,
        0x00u, 0x15u, 0x61u, 0xEEu, 0xEEu, 0x16u, 0x51u, 0x00u, 0x00u, 0x15u, 0x1Eu, 0x99u, 0x99u, 0xE1u, 0x51u, 0x00u,
        0x00u, 0x01u, 0x51u, 0xEEu, 0xEEu, 0x15u, 0x10u, 0x00u, 0x00u, 0x01u, 0x56u, 0x77u, 0x77u, 0x65u, 0x10u, 0x00u,
        0x00u, 0x00u, 0x15u, 0x66u, 0x66u, 0x51u, 0x00u, 0x00u, 0x00u, 0x01u, 0xB1u, 0x55u, 0x55u, 0x1Bu, 0x10u, 0x00u,
        0x00u, 0x1Bu, 0xCBu, 0xB1u, 0x1Bu, 0xBCu, 0xB1u, 0x00u, 0x01u, 0xBBu, 0xBBu, 0xBBu, 0xBBu, 0xBBu, 0xBBu, 0x10u,
    },
};

static const ar_u8 k_ar_doom_digits[11][11] = {
    { /* 0 */
        0x7Eu, 0xFFu, 0xE7u, 0xE7u, 0xE7u, 0xE7u, 0xE7u, 0xE7u, 0xE7u, 0xFFu, 0x7Eu,
    },
    { /* 1 */
        0x1Cu, 0x3Cu, 0x7Cu, 0x1Cu, 0x1Cu, 0x1Cu, 0x1Cu, 0x1Cu, 0x1Cu, 0x7Fu, 0x7Fu,
    },
    { /* 2 */
        0x7Eu, 0xFFu, 0xC7u, 0x07u, 0x1Eu, 0x7Cu, 0xF0u, 0xE0u, 0xE0u, 0xFFu, 0xFFu,
    },
    { /* 3 */
        0x7Eu, 0xFFu, 0xC7u, 0x07u, 0x3Eu, 0x3Eu, 0x07u, 0x07u, 0xC7u, 0xFFu, 0x7Eu,
    },
    { /* 4 */
        0x0Eu, 0x1Eu, 0x3Eu, 0x76u, 0xE6u, 0xFFu, 0xFFu, 0x06u, 0x06u, 0x06u, 0x06u,
    },
    { /* 5 */
        0xFFu, 0xFFu, 0xE0u, 0xE0u, 0xFEu, 0xFFu, 0x07u, 0x07u, 0xC7u, 0xFFu, 0x7Eu,
    },
    { /* 6 */
        0x7Eu, 0xFFu, 0xE0u, 0xE0u, 0xFEu, 0xFFu, 0xE7u, 0xE7u, 0xE7u, 0xFFu, 0x7Eu,
    },
    { /* 7 */
        0xFFu, 0xFFu, 0x07u, 0x0Eu, 0x1Cu, 0x1Cu, 0x38u, 0x38u, 0x38u, 0x38u, 0x38u,
    },
    { /* 8 */
        0x7Eu, 0xFFu, 0xE7u, 0xE7u, 0x7Eu, 0x7Eu, 0xE7u, 0xE7u, 0xE7u, 0xFFu, 0x7Eu,
    },
    { /* 9 */
        0x7Eu, 0xFFu, 0xE7u, 0xE7u, 0xE7u, 0xFFu, 0x7Fu, 0x07u, 0x07u, 0xFFu, 0x7Eu,
    },
    { /* 10 */
        0xE1u, 0xE3u, 0xE6u, 0x0Cu, 0x18u, 0x30u, 0x60u, 0xC7u, 0x87u, 0x07u, 0x00u,
    },
};


/* (ar_shade_px16 & ar_put2x2 hoisted to Section 4B for shared use across all Arcade modes) */

AR_NOINLINE __attribute__((unused))
static ar_u32 ar_doom_dist_shade(ar_u32 perp_q12, ar_u32 side, ar_u32 flash_ticks) {
    /* Smooth exponential-like integer distance lighting (16=bright near -> 3=deep corridor fog) */
    ar_u32 atten = perp_q12 >> 11u; /* 0.5-tile steps */
    ar_u32 shade = (atten < 13u) ? (16u - atten) : 3u;
    if (flash_ticks > 0u) {
        shade += (flash_ticks > 2u) ? 4u : 2u;
        if (shade > 16u) shade = 16u;
    }
    if (side != 0u) {
        shade = (shade * 3u) >> 2u;
        if (shade < 2u) shade = 2u;
    }
    return shade;
}

static inline ar_u8 ar_doom_map_at(ar_i32 mx, ar_i32 my) {
    if (mx < 0 || my < 0 || mx >= (ar_i32)AR_MAP_W || my >= (ar_i32)AR_MAP_H) return AR_WALL_STARTAN;
    return k_ar_doom_map[my][mx];
}

static inline ar_u8 ar_doom_sector_at(ar_i32 mx, ar_i32 my) {
    if (mx < 0 || my < 0 || mx >= (ar_i32)AR_MAP_W || my >= (ar_i32)AR_MAP_H) return AR_SEC_HANGAR;
    return k_ar_doom_sector[my][mx];
}

static inline ar_i32 ar_doom_find_door(const ar_doom_state_t *ds, ar_i32 mx, ar_i32 my) {
    if (!ds) return -1;
    for (ar_u32 i = 0u; i < AR_DOOM_MAX_DOORS; i++) {
        if ((ar_i32)ds->doors[i].mx == mx && (ar_i32)ds->doors[i].my == my) return (ar_i32)i;
    }
    return -1;
}

AR_NOINLINE __attribute__((unused))
static ar_u32 ar_doom_cell_solid(const ar_doom_state_t *ds, ar_i32 mx, ar_i32 my) {
    ar_u8 c = ar_doom_map_at(mx, my);
    if (c == AR_WALL_OPEN) return 0u;
    if (c == AR_WALL_DOOR && ds != (const ar_doom_state_t *)0) {
        ar_i32 di = ar_doom_find_door(ds, mx, my);
        if (di >= 0 && ds->doors[di].open_q8 >= 192u) return 0u;
    }
    return 1u;
}

AR_NOINLINE __attribute__((unused))
static ar_u32 ar_doom_can_stand_ex(const ar_doom_state_t *ds, ar_i32 x_q12, ar_i32 y_q12) {
    ar_i32 m = AR_DOOM_MARGIN_Q12;
    if (x_q12 < AR_Q12 + m || y_q12 < AR_Q12 + m) return 0u;
    if (x_q12 >= ((ar_i32)(AR_MAP_W - 1u) * AR_Q12) - m) return 0u;
    if (y_q12 >= ((ar_i32)(AR_MAP_H - 1u) * AR_Q12) - m) return 0u;
    if (ar_doom_cell_solid(ds, (x_q12 - m) >> 12, (y_q12 - m) >> 12) != 0u) return 0u;
    if (ar_doom_cell_solid(ds, (x_q12 + m) >> 12, (y_q12 - m) >> 12) != 0u) return 0u;
    if (ar_doom_cell_solid(ds, (x_q12 - m) >> 12, (y_q12 + m) >> 12) != 0u) return 0u;
    if (ar_doom_cell_solid(ds, (x_q12 + m) >> 12, (y_q12 + m) >> 12) != 0u) return 0u;
    return 1u;
}

static inline ar_u32 ar_doom_can_stand(ar_i32 x_q12, ar_i32 y_q12) {
    return ar_doom_can_stand_ex((const ar_doom_state_t *)0, x_q12, y_q12);
}

static inline void ar_doom_queue_sfx(ar_doom_state_t *ds, ar_u32 cue) {
    if (!ds || cue == AR_SFX_NONE) return;
    /* Priority order: HURT/KILL > PICKUP > SHOT > DOOR */
    if (ds->sfx_pending == AR_SFX_NONE || cue >= ds->sfx_pending) {
        ds->sfx_pending = cue;
    }
}

static inline void ar_doom_set_msg(ar_doom_state_t *ds, ar_u32 code, ar_u32 ticks) {
    ds->msg_code  = code;
    ds->msg_ticks = ticks;
}

AR_NOINLINE
static void ar_doom_spawn_wave(ar_doom_state_t *ds) {
    ds->enemies_left   = AR_DOOM_MAX_ENEMIES;
    ds->exit_activated = 0u;
    for (ar_u32 i = 0u; i < AR_DOOM_MAX_DOORS; i++) {
        ds->doors[i].mx      = k_ar_door_locs[i][0];
        ds->doors[i].my      = k_ar_door_locs[i][1];
        ds->doors[i].state   = AR_DOOR_CLOSED;
        ds->doors[i].open_q8 = 0u;
        ds->doors[i].timer   = 0u;
    }
    for (ar_u32 i = 0u; i < AR_DOOM_MAX_ENEMIES; i++) {
        ar_u8 kind = k_ar_enemy_spawns[i][2];
        ds->enemies[i].x_q12      = (ar_i32)k_ar_enemy_spawns[i][0] * (AR_Q12 >> 2);
        ds->enemies[i].y_q12      = (ar_i32)k_ar_enemy_spawns[i][1] * (AR_Q12 >> 2);
        ds->enemies[i].alive      = 1u;
        ds->enemies[i].kind       = kind;
        ds->enemies[i].hp         = (kind == AR_ENEMY_IMP) ? 3u : 2u;
        ds->enemies[i].anim_frame = (ar_u8)(i & 1u);
        ds->enemies[i].atk_ticks  = 0u;
        ds->enemies[i].hurt_ticks = 0u;
        ds->enemies[i].cooldown   = (ar_u8)(24u + (i * 9u));
        ds->enemies[i].dead_ticks = 0u;
    }
    for (ar_u32 i = 0u; i < AR_DOOM_MAX_PROJS; i++) {
        ds->projs[i].active = 0u;
    }
    for (ar_u32 i = 0u; i < AR_DOOM_MAX_PICKUPS; i++) {
        ds->pickups[i].x_q12  = (ar_i32)k_ar_pickup_spawns[i][0] * (AR_Q12 >> 2);
        ds->pickups[i].y_q12  = (ar_i32)k_ar_pickup_spawns[i][1] * (AR_Q12 >> 2);
        ds->pickups[i].kind   = k_ar_pickup_spawns[i][2];
        ds->pickups[i].active = 1u;
    }
}

AR_NOINLINE
static void ar_doom_init(ar_doom_state_t *ds) {
    ar_u32 keep_mute = ds->sfx_muted;
    ar_u8 *p = (ar_u8 *)ds;
    for (ar_u32 i = 0u; i < (ar_u32)sizeof(*ds); i++) p[i] = 0u;
    /* Spawn in E1M1 Start Hangar looking East (+X) across STARTAN, Courtyard sky, CRT blue carpet & Blast Door! */
    ds->px_q12    = (2 * AR_Q12) + (AR_Q12 >> 1);
    ds->py_q12    = (7 * AR_Q12) + (AR_Q12 >> 1);
    ds->ang10     = 0u;
    ds->wave      = 1u;
    ds->hp        = 100u;
    ds->armor     = 25u;
    ds->ammo      = 16u;
    ds->rng       = 0x1993E1A1u;
    ds->sfx_muted = keep_mute;
    ds->explored[7] |= (ar_u16)(1u << 2u);
    ar_doom_spawn_wave(ds);
}

/* Single fixed-point DDA ray cast with real recessed parting blast doors!
 * Strictly 0 divide-by-zero across all 1024 angles & map cells! */
typedef struct ar_ray_hit {
    ar_u32 perp_q12;
    ar_u8  wall_type;
    ar_u8  side;      /* 0=X-side (E/W), 1=Y-side (N/S darker) */
    ar_u8  tex_u;     /* 0..15 horizontal texel */
    ar_u8  hit;
    ar_u8  door_open; /* 1 if blast door is currently sliding/unlocked */
    ar_u8  mx;
    ar_u8  my;
    ar_u8  pad;
} ar_ray_hit_t;

AR_NOINLINE
static void ar_doom_cast_ray_ex(ar_doom_state_t *ds,
                                ar_i32 px_q12, ar_i32 py_q12,
                                ar_i32 rdx_q12, ar_i32 rdy_q12,
                                ar_u32 mark_explored,
                                ar_ray_hit_t *out) {
    ar_i32 mx = px_q12 >> 12;
    ar_i32 my = py_q12 >> 12;
    if (mx < 0) mx = 0;
    if (my < 0) my = 0;
    if (mx >= (ar_i32)AR_MAP_W) mx = (ar_i32)AR_MAP_W - 1;
    if (my >= (ar_i32)AR_MAP_H) my = (ar_i32)AR_MAP_H - 1;

    ar_i32 adx = ar_abs_i32(rdx_q12);
    ar_i32 ady = ar_abs_i32(rdy_q12);
    ar_u32 delta_x = (adx <= 1) ? 0x20000000u : (16777216u / (ar_u32)adx);
    ar_u32 delta_y = (ady <= 1) ? 0x20000000u : (16777216u / (ar_u32)ady);

    ar_i32 step_x, step_y;
    ar_u32 side_x, side_y;
    ar_u32 frac_x = (ar_u32)(px_q12 & 4095);
    ar_u32 frac_y = (ar_u32)(py_q12 & 4095);

    if (rdx_q12 < 0) {
        step_x = -1;
        side_x = (ar_u32)(((ar_u64)frac_x * (ar_u64)delta_x) >> 12u);
    } else {
        step_x = 1;
        side_x = (ar_u32)(((ar_u64)(4096u - frac_x) * (ar_u64)delta_x) >> 12u);
    }
    if (rdy_q12 < 0) {
        step_y = -1;
        side_y = (ar_u32)(((ar_u64)frac_y * (ar_u64)delta_y) >> 12u);
    } else {
        step_y = 1;
        side_y = (ar_u32)(((ar_u64)(4096u - frac_y) * (ar_u64)delta_y) >> 12u);
    }

    ar_u8 hit = 0u, side = 0u, wt = AR_WALL_STARTAN, d_open = 0u, tex_u = 0u;
    ar_u32 perp = 4096u;
    ar_u32 custom_hit = 0u;

    for (ar_u32 s = 0u; s < AR_DOOM_MAX_DDA_STEPS; s++) {
        if (side_x < side_y) {
            side_x += delta_x;
            mx += step_x;
            side = 0u;
        } else {
            side_y += delta_y;
            my += step_y;
            side = 1u;
        }
        if (mx < 0 || my < 0 || mx >= (ar_i32)AR_MAP_W || my >= (ar_i32)AR_MAP_H) {
            wt = AR_WALL_STARTAN; hit = 1u; break;
        }
        if (mark_explored && ds) {
            ds->explored[my] |= (ar_u16)(1u << (ar_u32)mx);
        }
        ar_u8 cell = k_ar_doom_map[my][mx];
        if (cell == AR_WALL_OPEN) continue;

        if (cell == AR_WALL_DOOR) {
            ar_u32 open_q8 = 0u;
            if (ds) {
                ar_i32 di = ar_doom_find_door(ds, mx, my);
                if (di >= 0) open_q8 = (ar_u32)ds->doors[di].open_q8;
            }
            if (open_q8 >= 244u) continue; /* Fully open blast door! */

            ar_u32 dperp = (side == 0u) ? (side_x - (delta_x >> 1u)) : (side_y - (delta_y >> 1u));
            /* If ray clips out the perpendicular face before mid-plane, continue to hit doorframe */
            if (side == 0u && dperp >= side_y) continue;
            if (side == 1u && dperp >= side_x) continue;
            if (dperp < 64u) dperp = 64u;

            ar_i32 dhit = (side == 0u)
                ? (py_q12 + (ar_i32)(((ar_i64)dperp * (ar_i64)rdy_q12) >> 12))
                : (px_q12 + (ar_i32)(((ar_i64)dperp * (ar_i64)rdx_q12) >> 12));
            ar_u32 u_q8 = ((ar_u32)dhit >> 4u) & 255u;
            ar_u32 hg   = open_q8 >> 1u;
            if (u_q8 < (128u - hg)) {
                tex_u = (ar_u8)(((u_q8 + hg) >> 4u) & 15u);
                perp = dperp; wt = AR_WALL_DOOR; d_open = (open_q8 > 8u) ? 1u : 0u;
                hit = 1u; custom_hit = 1u; break;
            } else if (u_q8 >= (128u + hg)) {
                tex_u = (ar_u8)(((u_q8 - hg) >> 4u) & 15u);
                perp = dperp; wt = AR_WALL_DOOR; d_open = (open_q8 > 8u) ? 1u : 0u;
                hit = 1u; custom_hit = 1u; break;
            }
            continue; /* Ray sails right through the parting blast door opening! */
        }

        wt = cell; hit = 1u; break;
    }

    if (!custom_hit) {
        if (side == 0u) {
            perp = (side_x > delta_x) ? (side_x - delta_x) : 64u;
        } else {
            perp = (side_y > delta_y) ? (side_y - delta_y) : 64u;
        }
        if (perp < 64u) perp = 64u;
        if (perp > 0x00400000u) perp = 0x00400000u;

        ar_i32 wall_hit_q12 = (side == 0u)
            ? (py_q12 + (ar_i32)(((ar_i64)perp * (ar_i64)rdy_q12) >> 12))
            : (px_q12 + (ar_i32)(((ar_i64)perp * (ar_i64)rdx_q12) >> 12));
        tex_u = (ar_u8)(((ar_u32)wall_hit_q12 >> 8u) & 15u);
    } else if (perp > 0x00400000u) {
        perp = 0x00400000u;
    }

    out->perp_q12  = perp;
    out->wall_type = wt;
    out->side      = side;
    out->tex_u     = tex_u;
    out->hit       = hit;
    out->door_open = d_open;
    out->mx        = (ar_u8)((mx >= 0 && mx < (ar_i32)AR_MAP_W) ? mx : 0);
    out->my        = (ar_u8)((my >= 0 && my < (ar_i32)AR_MAP_H) ? my : 0);
    out->pad       = 0u;
}

static inline void ar_doom_cast_ray(ar_i32 px_q12, ar_i32 py_q12,
                                    ar_i32 rdx_q12, ar_i32 rdy_q12,
                                    ar_ray_hit_t *out) {
    ar_doom_cast_ray_ex((ar_doom_state_t *)0, px_q12, py_q12, rdx_q12, rdy_q12, 0u, out);
}

/* Sample 16x16 palette-indexed DOOM texture with emissive CRT/Exit glow + multiplicative fog */
AR_NOINLINE __attribute__((unused))
static ar_u16 ar_doom_wall_texel_ex(ar_u8 wt, ar_u8 u, ar_u8 v, ar_u32 shade,
                                           ar_u8 door_open, ar_u32 exit_act, ar_u32 tick) {
    ar_u32 tidx = (wt >= 1u && wt <= 5u) ? (ar_u32)(wt - 1u) : 0u;
    ar_u32 row_off = ((ar_u32)(v & 15u) << 3u) + ((ar_u32)(u & 15u) >> 1u);
    ar_u8  packed  = k_ar_wall_tex[tidx][row_off];
    ar_u32 pidx    = ((u & 1u) == 0u) ? ((ar_u32)packed >> 4u) : ((ar_u32)packed & 0xFu);

    ar_u32 eff_shade = shade;
    if (wt == AR_WALL_COMPUTER) {
        /* Animated CRT waveform shimmer + blinking status LEDs stay luminous in dark rooms */
        if (pidx >= 7u && pidx <= 12u) {
            if (pidx == 10u && ((tick >> 3u) & 1u) != 0u) pidx = 11u;
            else if (pidx == 11u && ((tick >> 4u) & 1u) != 0u) pidx = 8u;
            if (eff_shade < 13u) eff_shade = 13u;
        }
    } else if (wt == AR_WALL_DOOR) {
        if (pidx == 9u) {
            if (door_open != 0u) pidx = 10u; /* Turns emerald green while sliding open! */
            if (eff_shade < 14u) eff_shade = 14u;
        }
    } else if (wt == AR_WALL_EXIT) {
        if (pidx >= 7u && pidx <= 10u) {
            if (exit_act != 0u) pidx = 11u; /* Activated glowing emerald switch! */
            else if (pidx == 9u && ((tick >> 2u) & 1u) != 0u) pidx = 10u;
            if (eff_shade < 14u) eff_shade = 14u;
        }
    }

    return ar_shade_px16(k_ar_wall_pal[tidx][pidx], eff_shade);
}

/* Overcast Phobos Mountain & Cloud Skybox (classic DOOM E1M1 SKY1!) */
AR_NOINLINE __attribute__((unused))
static ar_u16 ar_doom_sky_px(ar_u32 sky_u, ar_i32 ry) {
    ar_i32 m1 = (ar_sin256_q12(sky_u * 4u + 18u) * 9) >> 12;
    ar_i32 m2 = (ar_sin256_q12(sky_u * 11u + 60u) * 5) >> 12;
    ar_i32 m3 = (ar_sin256_q12(sky_u * 23u + 15u) * 3) >> 12;
    ar_i32 mtn_y = 75 + m1 + m2 + m3; /* Jagged Phobos peaks right above courtyard walls (ry 58..92) */
    ar_i32 far_y = 66 + ((ar_sin256_q12(sky_u * 6u + 140u) * 7) >> 12)
                      + ((ar_sin256_q12(sky_u * 15u + 33u) * 3) >> 12);

    if (ry >= mtn_y) {
        ar_u32 crag = ((sky_u * 5u + (ar_u32)ry * 3u) ^ (sky_u >> 1u)) & 3u;
        if (ry <= mtn_y + 1) return 0x889Fu; /* Sunlit pale rocky ridge edge */
        return (crag == 0u) ? 0x223Fu : ((crag == 3u) ? 0x544Fu : 0x334Fu);
    }
    if (ry >= far_y) {
        ar_u32 mist = ((sky_u * 3u + (ar_u32)ry * 2u) & 3u);
        if (ry <= far_y + 1) return 0x9ABFu;
        return (mist == 0u) ? 0x456Fu : 0x567Fu;
    }
    /* Dramatic E1M1 billowing overcast clouds */
    ar_i32 cld = (ar_sin256_q12(sky_u * 5u + (ar_u32)ry * 7u)
                + ar_sin256_q12(sky_u * 11u - (ar_u32)ry * 5u)) >> 10;
    ar_u32 base = (ry < 28) ? 7u : ((ry < 52) ? 9u : 11u);
    ar_i32 v = (ar_i32)base + cld;
    if (v < 5)  v = 5;
    if (v > 14) v = 14;
    return ar_pack_rgba4444((ar_u32)(v - 1), (ar_u32)v, (ar_u32)((v < 14) ? (v + 1) : 15), 15u);
}

/* Perspective Sector Floor & Tech Ceiling Texels */
AR_NOINLINE __attribute__((unused))
static ar_u16 ar_doom_floor_px(ar_u8 sec, ar_u32 tu, ar_u32 tv, ar_u32 shade, ar_u32 tick) {
    ar_u16 px;
    if (sec == AR_SEC_COMPUTER) {
        /* Iconic DOOM E1M1 Royal Blue Carpet (FLAT14)! */
        if (tu == 0u || tv == 0u)                  px = 0x125Fu;
        else if (tu == 1u || tv == 1u)             px = 0x24BFu;
        else if (((tu + tv) & 3u) == 0u)           px = 0x138Fu;
        else                                       px = 0x249Fu;
    } else if (sec == AR_SEC_COURTYARD) {
        /* Outdoor weathered brown stone flagstones */
        ar_u32 su = (tu + ((tv & 8u) ? 4u : 0u)) & 15u;
        if ((tv & 7u) == 0u || (su & 7u) == 0u)    px = 0x332Fu;
        else if (((tu * 3u + tv * 5u) & 3u) == 0u) px = 0x765Fu;
        else                                       px = 0x654Fu;
    } else if (sec == AR_SEC_ARMOR) {
        /* Grating over animated glowing green nukage channel! */
        if (tu >= 5u && tu <= 10u && tv >= 5u && tv <= 10u) {
            ar_u32 wave = ((tu + tv + (tick >> 2u)) & 3u);
            px = (wave == 0u) ? 0x5F6Fu : ((wave == 1u) ? 0x3D4Fu : 0x2A3Fu);
            if (shade < 12u) shade = 12u;
        } else if ((tu & 3u) == 0u || (tv & 3u) == 0u) {
            px = 0x223Fu;
        } else {
            px = 0x556Fu;
        }
    } else if (sec == AR_SEC_EXIT) {
        /* Exit chamber dark steel with crimson hazard border */
        if (tu <= 1u || tu >= 14u || tv <= 1u || tv >= 14u) {
            px = (((tu + tv) & 3u) < 2u) ? 0xE32Fu : 0x222Fu;
            if (shade < 11u) shade = 11u;
        } else {
            px = ((tu & 3u) == 0u || (tv & 3u) == 0u) ? 0x223Fu : 0x445Fu;
        }
    } else {
        /* Standard E1M1 Hangar beveled dark steel floor plates */
        if (tu == 0u || tv == 0u)                  px = 0x222Fu;
        else if (tu == 1u || tv == 1u)             px = 0x666Fu;
        else if (tu == 8u || tv == 8u)             px = 0x333Fu;
        else if (((tu ^ tv) & 3u) == 0u)           px = 0x555Fu;
        else                                       px = 0x444Fu;
    }
    return ar_shade_px16(px, shade);
}

AR_NOINLINE __attribute__((unused))
static ar_u16 ar_doom_ceil_px(ar_u32 tu, ar_u32 tv, ar_u32 shade) {
    /* Recessed glowing ceiling light fixture inside E1M1 hangar panels */
    if (tu >= 6u && tu <= 9u && tv >= 5u && tv <= 10u) {
        ar_u32 ls = (shade < 11u) ? 11u : shade;
        ar_u16 lpx = (tu == 6u || tu == 9u || tv == 5u || tv == 10u) ? 0x99AFu : 0xDDEFu;
        return ar_shade_px16(lpx, ls);
    }
    ar_u16 cpx = (tu == 0u || tv == 0u) ? 0x112Fu :
                 ((tu == 1u || tv == 1u) ? 0x445Fu : 0x334Fu);
    return ar_shade_px16(cpx, shade);
}

/* Open blast door or flip Exit Switch directly in front of player (returns 1 if triggered) */
AR_NOINLINE __attribute__((unused))
static ar_u32 ar_doom_try_use(ar_doom_state_t *ds) {
    ar_i32 dx = ar_cos1024_q12(ds->ang10);
    ar_i32 dy = ar_sin1024_q12(ds->ang10);
    ar_i32 tx = (ds->px_q12 + ((dx * 5600) >> 12)) >> 12;
    ar_i32 ty = (ds->py_q12 + ((dy * 5600) >> 12)) >> 12;
    ar_u8 cell = ar_doom_map_at(tx, ty);
    if (cell == AR_WALL_DOOR) {
        ar_i32 di = ar_doom_find_door(ds, tx, ty);
        if (di >= 0 && (ds->doors[di].state == AR_DOOR_CLOSED || ds->doors[di].state == AR_DOOR_CLOSING)) {
            ds->doors[di].state = AR_DOOR_OPENING;
            ar_doom_set_msg(ds, AR_MSG_DOOR, 45u);
            ar_doom_queue_sfx(ds, AR_SFX_DOOR);
            return 1u;
        }
    } else if (cell == AR_WALL_EXIT) {
        ds->exit_activated = 1u;
        ds->wave++;
        ds->score += 500u;
        ds->hp     = (ds->hp < 75u) ? 75u : ds->hp;
        ds->ammo   = (ds->ammo < 12u) ? 12u : ds->ammo;
        ds->px_q12 = (2 * AR_Q12) + (AR_Q12 >> 1);
        ds->py_q12 = (7 * AR_Q12) + (AR_Q12 >> 1);
        ds->ang10  = 0u;
        ar_doom_spawn_wave(ds);
        ar_doom_set_msg(ds, AR_MSG_WAVE_CLEAR, 75u);
        ar_doom_queue_sfx(ds, AR_SFX_KILL);
        return 1u;
    }
    return 0u;
}

/* Apply damage to player with authentic 50% Green Armor absorption */
AR_NOINLINE __attribute__((unused))
static void ar_doom_hurt_player(ar_doom_state_t *ds, ar_u32 dmg) {
    if (ds->hp == 0u || dmg == 0u) return;
    ar_u32 absorbed = dmg >> 1u;
    if (absorbed > ds->armor) absorbed = ds->armor;
    ds->armor -= absorbed;
    ar_u32 hp_dmg = dmg - absorbed;
    if (hp_dmg >= ds->hp) {
        ds->hp        = 0u;
        ds->dead_lock = 24u;
        ar_doom_set_msg(ds, AR_MSG_DEAD, 120u);
    } else {
        ds->hp -= hp_dmg;
    }
    ds->pain_ticks = 10u;
    ar_doom_queue_sfx(ds, AR_SFX_HURT);
}

AR_NOINLINE
static void ar_doom_step(ar_doom_state_t *ds, const arcade_input_t *inp) {
    ds->tick++;
    ds->sfx_pending = AR_SFX_NONE;

    if (ds->fire_ticks > 0u)        ds->fire_ticks--;
    if (ds->flash_ticks > 0u)       ds->flash_ticks--;
    if (ds->pain_ticks > 0u)        ds->pain_ticks--;
    if (ds->bonus_ticks > 0u)       ds->bonus_ticks--;
    if (ds->grin_ticks > 0u)        ds->grin_ticks--;
    if (ds->hit_confirm_ticks > 0u) ds->hit_confirm_ticks--;
    if (ds->msg_ticks > 0u)         ds->msg_ticks--;
    for (ar_u32 i = 0u; i < AR_DOOM_MAX_ENEMIES; i++) {
        if (ds->enemies[i].hurt_ticks > 0u) ds->enemies[i].hurt_ticks--;
    }

    /* Classify primary screen tap zones (Top-Left = Automap, Bottom-Right STBAR = SFX, Viewport = Use/Fire) */
    ar_u32 tap_map  = (inp->touch_tap && inp->touch_x < 156 && inp->touch_y < 48) ? 1u : 0u;
    ar_u32 tap_mute = (inp->touch_tap && inp->touch_x >= 510 && inp->touch_y >= 416) ? 1u : 0u;
    ar_u32 tap_act  = ((inp->touch_tap && !tap_map && !tap_mute) || inp->touch2_tap) ? 1u : 0u;

    /* Toggle Automap (DISP or Top-Left Tap) & Speaker SFX Mute (Fn / ISO or STBAR SFX Tap) even while dead */
    if ((inp->pressed & AR_BTN_MAP) != 0u || tap_map) {
        ds->automap_on ^= 1u;
    }
    if ((inp->pressed & AR_BTN_MUTE) != 0u || tap_mute) {
        ds->sfx_muted ^= 1u;
        ar_doom_set_msg(ds, ds->sfx_muted ? AR_MSG_SFX_MUTE : AR_MSG_SFX_ON, 55u);
    }

    /* Player Death & Clean Respawn */
    if (ds->hp == 0u) {
        ds->stick_active = 0u;
        ds->face_state = AR_FACE_DEAD;
        if (ds->dead_lock > 0u) {
            ds->dead_lock--;
            return;
        }
        if ((inp->pressed & AR_BTN_ACTION) != 0u || tap_act) {
            ar_doom_init(ds);
        }
        return;
    }

    /* 1. Turning: D-pad Left/Right + Control Wheel / Dials + Touch Swipe & Virtual Stick X */
    ar_i32 turn = 0;
    if (inp->held & AR_BTN_LEFT)  turn -= 14;
    if (inp->held & AR_BTN_RIGHT) turn += 14;
    if (inp->wheel_step != 0)     turn += inp->wheel_step * 18;
    if (inp->touch_down) {
        ar_i32 t_turn = 0;
        if (inp->touch_dx != 0) {
            ar_i32 d_turn = ((ar_i32)inp->touch_dx * 3) / 2;
            if (d_turn > 36)  d_turn = 36;
            if (d_turn < -36) d_turn = -36;
            t_turn += d_turn;
        }
        ar_i32 gx = (ar_i32)inp->touch_drag_x;
        if (gx > 16 || gx < -16) {
            ar_i32 eff_x = (gx > 0) ? (gx - 16) : (gx + 16);
            ar_i32 s_turn = eff_x / 4;
            if (s_turn > 22)  s_turn = 22;
            if (s_turn < -22) s_turn = -22;
            t_turn += s_turn;
        }
        if (t_turn > 48)  t_turn = 48;
        if (t_turn < -48) t_turn = -48;
        turn += t_turn;
    }
    ds->ang10 = (ds->ang10 + (ar_u32)(turn + 1024)) & 1023u;

    /* 2. Forward/Back + Strafe Left/Right (D-pad + Virtual Analog Thumbstick Drag Y!) */
    ar_i32 cos_a = ar_cos1024_q12(ds->ang10);
    ar_i32 sin_a = ar_sin1024_q12(ds->ang10);
    ar_i32 fwd_m = 0, str_m = 0;
    if (inp->held & AR_BTN_UP)       fwd_m += 320;
    if (inp->held & AR_BTN_DOWN)     fwd_m -= 260;
    if (inp->held & AR_BTN_STRAFE_L) str_m -= 260;
    if (inp->held & AR_BTN_STRAFE_R) str_m += 260;
    if (inp->touch_down) {
        ar_i32 t_fwd = 0;
        ar_i32 gy = (ar_i32)inp->touch_drag_y;
        if (gy < -14) {
            t_fwd = (-gy - 14) * 9;
            if (t_fwd > 340) t_fwd = 340;
        } else if (gy > 14) {
            t_fwd = -(gy - 14) * 8;
            if (t_fwd < -280) t_fwd = -280;
        }
        if (inp->touch_dy != 0) {
            ar_i32 d_fwd = -(ar_i32)inp->touch_dy * 18;
            if (d_fwd > 280)  d_fwd = 280;
            if (d_fwd < -240) d_fwd = -240;
            if ((t_fwd == 0) || (t_fwd > 0 && d_fwd > 0) || (t_fwd < 0 && d_fwd < 0)) {
                t_fwd += d_fwd;
            }
        }
        if (t_fwd > 340)  t_fwd = 340;
        if (t_fwd < -280) t_fwd = -280;
        fwd_m += t_fwd;
        if (fwd_m > 360)  fwd_m = 360;
        if (fwd_m < -300) fwd_m = -300;
    }

    /* Update visual virtual thumbstick HUD indicator while dragging */
    if (inp->touch_down &&
        (ar_abs_i32((ar_i32)inp->touch_drag_x) > 10 || ar_abs_i32((ar_i32)inp->touch_drag_y) > 10)) {
        ar_i32 cx = (ar_i32)inp->touch_start_x;
        ar_i32 cy = (ar_i32)inp->touch_start_y;
        ar_i32 ox = (ar_i32)inp->touch_drag_x;
        ar_i32 oy = (ar_i32)inp->touch_drag_y;
        if (cx < 48)  cx = 48;
        if (cx > 592) cx = 592;
        if (cy < 48)  cy = 48;
        if (cy > 364) cy = 364;
        if (ox > 40)  ox = 40;
        if (ox < -40) ox = -40;
        if (oy > 40)  oy = 40;
        if (oy < -40) oy = -40;
        ds->stick_active = 1u;
        ds->stick_cx     = (ar_i16)cx;
        ds->stick_cy     = (ar_i16)cy;
        ds->stick_kx     = (ar_i16)(cx + ox);
        ds->stick_ky     = (ar_i16)(cy + oy);
    } else {
        ds->stick_active = 0u;
    }
    if (fwd_m != 0 || str_m != 0) {
        ar_i32 dx = ((cos_a * fwd_m) + (-sin_a * str_m)) >> 12;
        ar_i32 dy = ((sin_a * fwd_m) + ( cos_a * str_m)) >> 12;
        if (ar_doom_can_stand_ex(ds, ds->px_q12 + dx, ds->py_q12)) ds->px_q12 += dx;
        if (ar_doom_can_stand_ex(ds, ds->px_q12, ds->py_q12 + dy)) ds->py_q12 += dy;
        ds->bob_phase += 3u;
        if (ds->bob_amp < 16u) ds->bob_amp += 2u;
    } else if (ds->bob_amp > 0u) {
        ds->bob_amp--;
    }

    /* Mark player's cell explored for Automap */
    ar_i32 pmx = ds->px_q12 >> 12;
    ar_i32 pmy = ds->py_q12 >> 12;
    if (pmx >= 0 && pmx < (ar_i32)AR_MAP_W && pmy >= 0 && pmy < (ar_i32)AR_MAP_H) {
        ds->explored[pmy] |= (ar_u16)(1u << (ar_u32)pmx);
    }

    /* 3. Blast Door Auto-Proximity & Smooth Slide Animation */
    for (ar_u32 i = 0u; i < AR_DOOM_MAX_DOORS; i++) {
        ar_doom_door_t *dr = &ds->doors[i];
        ar_i32 dcx = ((ar_i32)dr->mx << 12) + 2048;
        ar_i32 dcy = ((ar_i32)dr->my << 12) + 2048;
        ar_i32 dist = ar_abs_i32(ds->px_q12 - dcx) + ar_abs_i32(ds->py_q12 - dcy);

        if (dist < 5600 && (dr->state == AR_DOOR_CLOSED || dr->state == AR_DOOR_CLOSING)) {
            dr->state = AR_DOOR_OPENING;
            ar_doom_queue_sfx(ds, AR_SFX_DOOR);
        }

        if (dr->state == AR_DOOR_OPENING) {
            if (dr->open_q8 + 18u >= 255u) {
                dr->open_q8 = 255u;
                dr->state   = AR_DOOR_OPEN;
                dr->timer   = 90u;
            } else {
                dr->open_q8 = (ar_u8)(dr->open_q8 + 18u);
            }
        } else if (dr->state == AR_DOOR_OPEN) {
            if (dist < 4800) {
                dr->timer = 70u; /* Hold open while player stands in doorway */
            } else if (dr->timer > 0u) {
                dr->timer--;
            } else {
                dr->state = AR_DOOR_CLOSING;
            }
        } else if (dr->state == AR_DOOR_CLOSING) {
            if (dist < 4800) {
                dr->state = AR_DOOR_OPENING;
            } else if (dr->open_q8 <= 14u) {
                dr->open_q8 = 0u;
                dr->state   = AR_DOOR_CLOSED;
            } else {
                dr->open_q8 = (ar_u8)(dr->open_q8 - 14u);
            }
        }
    }

    /* 4. Manual Use (AF-ON / AEL / C1 / Single-Tap on Door/Switch) & Shotgun / Pistol Firing */
    ar_u32 used_door = 0u;
    if ((inp->pressed & AR_BTN_USE) != 0u || (inp->touch_tap && !tap_map && !tap_mute && !inp->touch2_tap)) {
        used_door = ar_doom_try_use(ds);
    }
    if (!used_door && ((inp->pressed & AR_BTN_ACTION) != 0u || tap_act) && ds->fire_ticks == 0u) {
        ar_u32 is_shotgun = (ds->ammo > 0u) ? 1u : 0u;
        if (is_shotgun) {
            ds->ammo--;
            ds->fire_ticks  = 14u;
            ds->flash_ticks = 4u;
        } else {
            ds->fire_ticks  = 9u;
            ds->flash_ticks = 3u;
        }
        ar_doom_queue_sfx(ds, AR_SFX_SHOT);

        ar_ray_hit_t center_ray;
        ar_doom_cast_ray_ex(ds, ds->px_q12, ds->py_q12, cos_a, sin_a, 0u, &center_ray);

        ar_i32 best_idx  = -1;
        ar_i32 best_dist = 0x7FFFFFFF;
        for (ar_u32 i = 0u; i < AR_DOOM_MAX_ENEMIES; i++) {
            if (!ds->enemies[i].alive) continue;
            ar_i32 vx  = ds->enemies[i].x_q12 - ds->px_q12;
            ar_i32 vy  = ds->enemies[i].y_q12 - ds->py_q12;
            ar_i32 fwd = (ar_i32)(((ar_i64)vx * (ar_i64)cos_a + (ar_i64)vy * (ar_i64)sin_a) >> 12);
            ar_i32 lat = (ar_i32)(((ar_i64)vx * (ar_i64)(-sin_a) + (ar_i64)vy * (ar_i64)cos_a) >> 12);
            if (fwd > 128 && (ar_u32)fwd < center_ray.perp_q12 + 320u) {
                ar_i32 cone = (is_shotgun ? 1200 : 850) + (fwd >> 3);
                if (ar_abs_i32(lat) <= cone && fwd < best_dist) {
                    best_dist = fwd;
                    best_idx  = (ar_i32)i;
                }
            }
        }
        if (best_idx >= 0) {
            ar_doom_enemy_t *en = &ds->enemies[best_idx];
            /* Close-range shotgun blast deals 2 dmg (1-shots Zombieman, 2-shots Imp!) */
            ar_u32 dmg = (is_shotgun && best_dist < 18000) ? 2u : 1u;
            en->hurt_ticks        = 5u;
            ds->hit_confirm_ticks = 8u;
            if (dmg >= en->hp) {
                en->hp         = 0u;
                en->alive      = 0u;
                en->dead_ticks = 1u;
                en->atk_ticks  = 0u;
                ds->kills++;
                ds->score += ((en->kind == AR_ENEMY_IMP) ? 150u : 100u) * ds->wave;
                if (ds->enemies_left > 0u) ds->enemies_left--;
                ar_doom_queue_sfx(ds, AR_SFX_KILL);
                if (ds->enemies_left == 0u) {
                    ds->wave++;
                    ds->score += 400u;
                    ar_doom_spawn_wave(ds);
                    ar_doom_set_msg(ds, AR_MSG_WAVE_CLEAR, 75u);
                }
            } else {
                en->hp = (ar_u8)(en->hp - dmg);
            }
        }
    }

    /* 5. Collectible Pickups: Medkit (+25 HP), Shotgun Shells (+4 AMMO), Green Armor (+50 ARMOR) */
    for (ar_u32 i = 0u; i < AR_DOOM_MAX_PICKUPS; i++) {
        ar_doom_pickup_t *pk = &ds->pickups[i];
        if (!pk->active) continue;
        ar_i32 dist = ar_abs_i32(ds->px_q12 - pk->x_q12) + ar_abs_i32(ds->py_q12 - pk->y_q12);
        if (dist < 2800) {
            ar_u32 took = 0u;
            if (pk->kind == AR_PICKUP_MEDKIT && ds->hp < 100u) {
                ds->hp = (ds->hp + 25u > 100u) ? 100u : (ds->hp + 25u);
                ar_doom_set_msg(ds, AR_MSG_MEDKIT, 60u);
                took = 1u;
            } else if (pk->kind == AR_PICKUP_SHELLS && ds->ammo < 50u) {
                ds->ammo = (ds->ammo + 4u > 50u) ? 50u : (ds->ammo + 4u);
                ar_doom_set_msg(ds, AR_MSG_SHELLS, 60u);
                took = 1u;
            } else if (pk->kind == AR_PICKUP_ARMOR && ds->armor < 100u) {
                ds->armor = (ds->armor + 50u > 100u) ? 100u : (ds->armor + 50u);
                ar_doom_set_msg(ds, AR_MSG_ARMOR, 60u);
                took = 1u;
            }
            if (took) {
                pk->active      = 0u;
                ds->score      += 25u;
                ds->grin_ticks  = 26u;
                ds->bonus_ticks = 6u;
                ar_doom_queue_sfx(ds, AR_SFX_PICKUP);
            }
        }
    }

    /* 6. Enemy AI: Walk Cycle, LOS Awareness, Imp Plasma Fireball & Zombieman Tracer Attacks */
    for (ar_u32 i = 0u; i < AR_DOOM_MAX_ENEMIES; i++) {
        ar_doom_enemy_t *en = &ds->enemies[i];
        if (!en->alive) {
            if (en->dead_ticks > 0u && en->dead_ticks < 20u) en->dead_ticks++;
            continue;
        }
        if (en->cooldown > 0u) en->cooldown--;

        ar_i32 vx = ds->px_q12 - en->x_q12;
        ar_i32 vy = ds->py_q12 - en->y_q12;
        ar_i32 adist = ar_abs_i32(vx) + ar_abs_i32(vy);
        if (adist > 36000 || adist < 64) continue; /* Sleep until player is within ~9 tiles */

        /* Normalize vector roughly using Manhattan scale (zero sqrt, zero FP!) */
        ar_i32 rdx = (ar_i32)(((ar_i64)vx * AR_Q12) / (ar_i64)adist);
        ar_i32 rdy = (ar_i32)(((ar_i64)vy * AR_Q12) / (ar_i64)adist);
        ar_ray_hit_t los;
        ar_doom_cast_ray_ex(ds, en->x_q12, en->y_q12, rdx, rdy, 0u, &los);
        ar_u32 has_los = (los.perp_q12 + 800u >= (ar_u32)adist) ? 1u : 0u;

        if (en->atk_ticks > 0u) {
            en->atk_ticks--;
            if (en->atk_ticks == 4u && has_los) {
                /* Spawn dodgeable Imp fireball or Zombieman bolt */
                for (ar_u32 p = 0u; p < AR_DOOM_MAX_PROJS; p++) {
                    if (!ds->projs[p].active) {
                        ar_i32 spd = (en->kind == AR_ENEMY_IMP) ? 380 : 480;
                        ds->projs[p].x_q12  = en->x_q12;
                        ds->projs[p].y_q12  = en->y_q12;
                        ds->projs[p].dx_q12 = (rdx * spd) >> 12;
                        ds->projs[p].dy_q12 = (rdy * spd) >> 12;
                        ds->projs[p].kind   = en->kind;
                        ds->projs[p].ttl    = 90u;
                        ds->projs[p].active = 1u;
                        break;
                    }
                }
            }
            continue;
        }

        if (has_los) {
            if (en->cooldown == 0u && adist < 28000) {
                en->atk_ticks = 14u;
                en->cooldown  = (ar_u8)(58u + (ar_xorshift32(&ds->rng) & 31u));
            } else if (adist > 7800) {
                /* Advance steadily with 2-frame walk cycle */
                ar_i32 spd = (en->kind == AR_ENEMY_IMP) ? 84 : 72;
                ar_i32 nx = en->x_q12 + ((rdx * spd) >> 12);
                ar_i32 ny = en->y_q12 + ((rdy * spd) >> 12);
                if (ar_doom_can_stand_ex(ds, nx, en->y_q12)) en->x_q12 = nx;
                if (ar_doom_can_stand_ex(ds, en->x_q12, ny)) en->y_q12 = ny;
                if (((ds->tick + i * 3u) & 7u) == 0u) en->anim_frame ^= 1u;
            }
        }
    }

    /* 7. Enemy Projectiles (Imp Plasma Fireballs — Strafe/Dodgeable!) */
    for (ar_u32 p = 0u; p < AR_DOOM_MAX_PROJS; p++) {
        ar_doom_proj_t *pr = &ds->projs[p];
        if (!pr->active) continue;
        if (pr->ttl == 0u) { pr->active = 0u; continue; }
        pr->ttl--;
        pr->x_q12 += pr->dx_q12;
        pr->y_q12 += pr->dy_q12;
        if (ar_doom_cell_solid(ds, pr->x_q12 >> 12, pr->y_q12 >> 12) != 0u) {
            pr->active = 0u;
            continue;
        }
        ar_i32 pdist = ar_abs_i32(pr->x_q12 - ds->px_q12) + ar_abs_i32(pr->y_q12 - ds->py_q12);
        if (pdist < 1750) {
            pr->active = 0u;
            ar_doom_hurt_player(ds, (pr->kind == AR_ENEMY_IMP) ? 12u : 8u);
        }
    }

    /* 8. Update Doomguy STBAR Mugshot State */
    if (ds->hp == 0u)             ds->face_state = AR_FACE_DEAD;
    else if (ds->pain_ticks > 0u) ds->face_state = AR_FACE_PAIN;
    else if (ds->grin_ticks > 0u) ds->face_state = AR_FACE_GRIN;
    else if (ds->hp <= 40u)       ds->face_state = AR_FACE_BRUISED;
    else {
        ar_u32 g = (ds->tick >> 5u) & 3u;
        ds->face_state = (g == 1u) ? AR_FACE_LEFT : ((g == 3u) ? AR_FACE_RIGHT : AR_FACE_CENTER);
    }
}

/* Shared chunky beveled arcade numeral themes (0=DOOM red, 1=DOOM warn, 2=Emerald, 3=Gold, 4=Cyan, 5=Amber) */
#define AR_NUM_DOOM_RED   0u
#define AR_NUM_DOOM_WARN  1u
#define AR_NUM_EMERALD    2u
#define AR_NUM_GOLD       3u
#define AR_NUM_CYAN       4u
#define AR_NUM_AMBER      5u
#define AR_NUM_PCT_FLAG   0x80u

static const ar_u16 k_ar_num_pal[6][4] = {
    { 0xF43Fu, 0xC11Fu, 0x911Fu, 0x200Fu }, /* 0: DOOM blood-red */
    { 0xFE4Fu, 0xF32Fu, 0xF32Fu, 0x200Fu }, /* 1: DOOM low-warn */
    { 0x8FFFu, 0x2E8Fu, 0x185Fu, 0x021Fu }, /* 2: Emerald CRT */
    { 0xFF8Fu, 0xFD3Fu, 0xC81Fu, 0x210Fu }, /* 3: Cabinet gold */
    { 0x9FFFu, 0x3CEFu, 0x17AFu, 0x012Fu }, /* 4: Electric cyan */
    { 0xFF8Fu, 0xFA2Fu, 0xA51Fu, 0x110Fu }, /* 5: Amber CRT */
};

AR_NOINLINE
static void ar_fb_num(const ar_fb_t *fb, ar_i32 right_x, ar_i32 y, ar_u32 val, ar_u32 theme_flags) {
    ar_u8 glyphs[6];
    ar_u32 ng = 0u;
    if (theme_flags & AR_NUM_PCT_FLAG) glyphs[ng++] = 10u; /* '%' */
    if (val == 0u) {
        glyphs[ng++] = 0u;
    } else {
        ar_u32 v = val;
        while (v > 0u && ng < 5u) {
            glyphs[ng++] = (ar_u8)(v % 10u);
            v /= 10u;
        }
    }
    ar_u32 ti = theme_flags & 0x7Fu;
    if (ti >= 6u) ti = 0u;
    ar_u16 c_top = k_ar_num_pal[ti][0];
    ar_u16 c_mid = k_ar_num_pal[ti][1];
    ar_u16 c_bot = k_ar_num_pal[ti][2];
    ar_u16 c_shd = k_ar_num_pal[ti][3];
    ar_u32 top_rows = (c_mid == c_bot) ? 4u : 3u;

    ar_i32 cx = right_x;
    for (ar_u32 g = 0u; g < ng; g++) {
        cx -= 18;
        ar_u8 gi = glyphs[g];
        for (ar_u32 ry = 0u; ry < 11u; ry++) {
            ar_u8 bits = k_ar_doom_digits[gi][ry];
            if (!bits) continue;
            ar_u16 col = (ry < top_rows) ? c_top : ((ry < 8u) ? c_mid : c_bot);
            for (ar_u32 rx = 0u; rx < 8u; rx++) {
                if ((bits & (1u << (7u - rx))) != 0u) {
                    ar_i32 px = cx + (ar_i32)(rx * 2u);
                    ar_i32 py = y  + (ar_i32)(ry * 2u);
                    ar_fb_px2(fb, px + 2, py + 2, c_shd);
                    ar_fb_px2(fb, px,     py,     col);
                }
            }
        }
    }
}

/* Render animated Doomguy STBAR mugshot (16x18 @ 3x = 48x54 px inside 80x64 recessed bay) */
AR_NOINLINE
static void ar_doom_draw_face(const ar_doom_state_t *ds, const ar_fb_t *fb, ar_i32 bx, ar_i32 by) {
    ar_u32 fidx = 0u;
    if (ds->face_state == AR_FACE_GRIN)      fidx = 1u;
    else if (ds->face_state == AR_FACE_PAIN || ds->face_state == AR_FACE_DEAD) fidx = 2u;

    ar_u32 bruised = (ds->hp <= 40u) ? 1u : 0u;
    ar_u32 glance  = ds->face_state;
    ar_i32 ox = bx + 16;
    ar_i32 oy = by + 5;

    for (ar_u32 ry = 0u; ry < 18u; ry++) {
        for (ar_u32 rx = 0u; rx < 16u; rx++) {
            ar_u8 packed = k_ar_face_tex[fidx][(ry << 3u) + (rx >> 1u)];
            ar_u32 pidx  = ((rx & 1u) == 0u) ? ((ar_u32)packed >> 4u) : ((ar_u32)packed & 0xFu);

            if (fidx == 0u && ry == 7u) {
                if (glance == AR_FACE_LEFT) {
                    if (rx == 4u || rx == 9u)       pidx = 10u;
                    else if (rx == 5u || rx == 10u) pidx = 9u;
                    else if (rx == 6u || rx == 11u) pidx = 9u;
                } else if (glance == AR_FACE_RIGHT) {
                    if (rx == 4u || rx == 9u)       pidx = 9u;
                    else if (rx == 5u || rx == 10u) pidx = 9u;
                    else if (rx == 6u || rx == 11u) pidx = 10u;
                }
            }
            if (bruised && pidx >= 6u && pidx <= 8u) {
                if ((rx == 4u && ry == 9u) || (rx == 5u && ry == 10u) || (rx == 11u && ry == 8u)) {
                    pidx = 14u;
                } else if ((rx == 10u && ry == 9u) || (rx == 11u && ry == 9u) || (rx == 5u && ry == 5u)) {
                    pidx = 15u;
                }
            }
            if (ds->face_state == AR_FACE_DEAD && (ry == 6u || ry == 7u) &&
                (rx == 4u || rx == 6u || rx == 9u || rx == 11u)) {
                pidx = 14u;
            }
            ar_fb_fill(fb, ox + (ar_i32)(rx * 3u), oy + (ar_i32)(ry * 3u), 3, 3, k_ar_face_pal[pidx]);
        }
    }
}

/* Render authentic 1993 DOOM metallic beveled STBAR (640x64 at bottom of viewport) */
AR_NOINLINE
static void ar_doom_draw_stbar(const ar_doom_state_t *ds, const ar_fb_t *fb, ar_i32 fx, ar_i32 sy) {
    ar_fb_stbar_chassis(fb, fx, sy, 0u);

    ar_fb_num(fb, fx + 104, sy + 12, ds->ammo, (ds->ammo == 0u) ? AR_NUM_DOOM_WARN : AR_NUM_DOOM_RED);
    ar_fb_text(fb, fx + 40, sy + 40, (ds->ammo > 0u) ? "AMMO" : "PISTOL", 0xDC8Fu, 2u);

    ar_fb_num(fb, fx + 258, sy + 12, ds->hp,
              AR_NUM_PCT_FLAG | ((ds->hp <= 25u) ? AR_NUM_DOOM_WARN : AR_NUM_DOOM_RED));
    ar_fb_text(fb, fx + 168, sy + 40, "HEALTH", 0xDC8Fu, 2u);

    ar_doom_draw_face(ds, fb, fx + 280, sy);

    ar_fb_num(fb, fx + 490, sy + 12, ds->armor, AR_NUM_PCT_FLAG | AR_NUM_DOOM_RED);
    ar_fb_text(fb, fx + 406, sy + 40, "ARMOR", 0xDC8Fu, 2u);

    char buf[24];
    ar_u32 p = 0u;
    p = ar_fmt_str(buf, p, sizeof(buf), "E1M");
    p = ar_fmt_u32(buf, p, sizeof(buf), ds->wave);
    ar_fb_text(fb, fx + 524, sy + 10, buf, 0xFE4Fu, 2u);

    p = 0u;
    p = ar_fmt_str(buf, p, sizeof(buf), "K:");
    p = ar_fmt_u32(buf, p, sizeof(buf), ds->kills);
    ar_fb_text(fb, fx + 524, sy + 24, buf, 0xF43Fu, 2u);

    ar_fb_text(fb, fx + 524, sy + 38,
               ds->sfx_muted ? "SFX:OFF" : (ds->automap_on ? "MAP:ON" : "SFX:ON"),
               ds->sfx_muted ? 0x889Fu : 0x4F7Fu, 2u);
}

/* Render Centered Animated First-Person DOOM Shotgun / Pistol + Muzzle Flash! */
AR_NOINLINE
static void ar_doom_draw_weapon(const ar_doom_state_t *ds, const ar_fb_t *fb, ar_i32 fx, ar_i32 vp_bot) {
    ar_i32 amp   = (ar_i32)ds->bob_amp;
    ar_i32 bob_x = (ar_i32)(((ar_sin256_q12(ds->bob_phase * 4u) * amp) >> 12));
    ar_i32 bob_y = ar_abs_i32((ar_i32)(((ar_sin256_q12(ds->bob_phase * 8u) * amp) >> 13)));

    ar_i32 recoil_y = 0;
    ar_i32 pump_x   = 0;
    if (ds->fire_ticks >= 11u) {
        recoil_y = 8;
    } else if (ds->fire_ticks >= 5u) {
        ar_i32 ph = (ar_i32)(ds->fire_ticks - 5u);
        recoil_y = 4 + (ph * 2);
        pump_x   = (ph & 1) ? 4 : -4;
    }

    if (ds->flash_ticks > 0u) {
        ar_i32 mx = fx + 320 + bob_x;
        ar_i32 my = vp_bot - 104 + bob_y + recoil_y;
        static const struct { ar_i16 dx, dy, w, h; ar_u16 col; } k_mflash[11] = {
            {  -4, -52,  8, 18, 0xE41Fu },
            { -38, -30, 14,  8, 0xF51Fu },
            {  24, -30, 14,  8, 0xF51Fu },
            { -46, -12, 92, 10, 0xE31Fu },
            { -28, -36, 56, 30, 0xF61Fu },
            { -14, -44, 28, 38, 0xF81Fu },
            { -22, -26, 44, 22, 0xFD3Fu },
            { -10, -38, 20, 34, 0xFE5Fu },
            { -10, -20, 20, 16, 0xFFDFu },
            { -30, -42,  6,  6, 0xFD3Fu },
            {  26, -40,  6,  6, 0xFD3Fu },
        };
        for (ar_u32 i = 0u; i < 11u; i++) {
            ar_fb_fill(fb, mx + k_mflash[i].dx, my + k_mflash[i].dy,
                       k_mflash[i].w, k_mflash[i].h, k_mflash[i].col);
        }
    }

    if (ds->fire_ticks >= 6u && ds->fire_ticks <= 10u) {
        ar_i32 t  = (ar_i32)(10u - ds->fire_ticks);
        ar_i32 ex = fx + 344 + bob_x + t * 14;
        ar_i32 ey = vp_bot - 56 - t * 6 + t * t * 3;
        ar_fb_fill(fb, ex,     ey, 10, 6, 0xE22Fu);
        ar_fb_fill(fb, ex + 8, ey,  4, 6, 0xFE5Fu);
    }

    ar_i32 wx = fx + 320 - 64 + bob_x + pump_x;
    ar_i32 wy = vp_bot - 108 + bob_y + recoil_y;
    ar_u32 shade = (ds->flash_ticks > 0u) ? 16u : 15u;

    for (ar_u32 ry = 0u; ry < 26u; ry++) {
        ar_i32 py = wy + (ar_i32)(ry * 4u);
        if (py >= vp_bot) break;
        ar_i32 rh = ((py + 4) > vp_bot) ? (vp_bot - py) : 4;
        for (ar_u32 rx = 0u; rx < 32u; rx++) {
            ar_u8 packed = k_ar_shotgun_tex[(ry << 4u) + (rx >> 1u)];
            ar_u32 pidx  = ((rx & 1u) == 0u) ? ((ar_u32)packed >> 4u) : ((ar_u32)packed & 0xFu);
            if (pidx == 0u) continue;
            if (ds->ammo == 0u && ry < 14u && (rx < 13u || rx > 18u)) continue;
            ar_u16 px = ar_shade_px16(k_ar_shotgun_pal[pidx], shade);
            ar_fb_fill(fb, wx + (ar_i32)(rx * 4u), py, 4, rh, px);
        }
    }
}

/* Render Toggleable Translucent Green Wireframe Automap Overlay (Classic 1993 DOOM TAB Map!) */
AR_NOINLINE
static void ar_doom_draw_automap(const ar_doom_state_t *ds, const ar_fb_t *fb, ar_i32 fx, ar_i32 fy) {
    for (ar_i32 y = fy; y < fy + 416; y += 2) {
        ar_fb_fill(fb, fx, y, 640, 1, 0x010Fu);
    }

    ar_i32 cell_px = 22;
    ar_i32 ox = fx + 320 - (ar_i32)(AR_MAP_W * 11u);
    ar_i32 oy = fy + 208 - (ar_i32)(AR_MAP_H * 11u);

    for (ar_u32 my = 0u; my < AR_MAP_H; my++) {
        for (ar_u32 mx = 0u; mx < AR_MAP_W; mx++) {
            if ((ds->explored[my] & (1u << mx)) == 0u) continue;
            ar_u8 c = k_ar_doom_map[my][mx];
            ar_i32 cx = ox + (ar_i32)(mx * (ar_u32)cell_px);
            ar_i32 cy = oy + (ar_i32)(my * (ar_u32)cell_px);
            if (c != AR_WALL_OPEN) {
                ar_u16 wcol = (c == AR_WALL_DOOR) ? 0xFE2Fu :
                              (c == AR_WALL_EXIT) ? 0xF42Fu :
                              (c == AR_WALL_COMPUTER) ? 0x3DFFu : 0x2E4Fu;
                ar_fb_fill(fb, cx, cy, cell_px, 2, wcol);
                ar_fb_fill(fb, cx, cy + cell_px - 2, cell_px, 2, wcol);
                ar_fb_fill(fb, cx, cy, 2, cell_px, wcol);
                ar_fb_fill(fb, cx + cell_px - 2, cy, 2, cell_px, wcol);
            }
        }
    }

    for (ar_u32 i = 0u; i < AR_DOOM_MAX_PICKUPS; i++) {
        if (!ds->pickups[i].active) continue;
        ar_u32 pmx = (ar_u32)(ds->pickups[i].x_q12 >> 12);
        ar_u32 pmy = (ar_u32)(ds->pickups[i].y_q12 >> 12);
        if (pmy < AR_MAP_H && (ds->explored[pmy] & (1u << pmx)) != 0u) {
            ar_i32 px = ox + ((ds->pickups[i].x_q12 * cell_px) >> 12);
            ar_i32 py = oy + ((ds->pickups[i].y_q12 * cell_px) >> 12);
            ar_fb_fill(fb, px - 2, py - 2, 5, 5, 0x3EFFu);
        }
    }
    for (ar_u32 i = 0u; i < AR_DOOM_MAX_ENEMIES; i++) {
        if (!ds->enemies[i].alive) continue;
        ar_u32 emx = (ar_u32)(ds->enemies[i].x_q12 >> 12);
        ar_u32 emy = (ar_u32)(ds->enemies[i].y_q12 >> 12);
        if (emy < AR_MAP_H && (ds->explored[emy] & (1u << emx)) != 0u) {
            ar_i32 ex = ox + ((ds->enemies[i].x_q12 * cell_px) >> 12);
            ar_i32 ey = oy + ((ds->enemies[i].y_q12 * cell_px) >> 12);
            ar_fb_fill(fb, ex - 3, ey - 3, 6, 6, 0xF32Fu);
        }
    }

    ar_i32 px = ox + ((ds->px_q12 * cell_px) >> 12);
    ar_i32 py = oy + ((ds->py_q12 * cell_px) >> 12);
    ar_i32 dx = ar_cos1024_q12(ds->ang10);
    ar_i32 dy = ar_sin1024_q12(ds->ang10);
    ar_fb_fill(fb, px - 3, py - 3, 7, 7, 0xFFFFu);
    for (ar_i32 s = 2; s <= 12; s += 2) {
        ar_fb_fill(fb, px + ((dx * s) >> 12) - 1, py + ((dy * s) >> 12) - 1, 3, 3, 0xAFFFu);
    }
    ar_fb_text(fb, fx + 14, fy + 10, "E1M1 HANGAR * AUTOMAP - TAP/DISP:CLOSE", 0x4F6Fu, 2u);
}

/* Z-Buffered Billboard Entry for Back-to-Front Sorting */
typedef struct ar_billboard {
    ar_i32 ty_q12;
    ar_i32 scr_x;
    ar_u8  cat;   /* 0=enemy, 1=pickup, 2=fireball */
    ar_u8  sidx;  /* sprite index 0..10 */
    ar_u8  pidx;  /* palette 0/1 */
    ar_u8  flags; /* bit0=hurt_flash, bit1=corpse, bit2=fullbright */
} ar_billboard_t;

static const char k_ar_doom_msgs[8][36] = {
    "PICKED UP A MEDIKIT.",
    "PICKED UP 4 SHOTGUN SHELLS.",
    "PICKED UP THE ARMOR.",
    "BLAST DOOR OPENED.",
    "E1M1 HANGAR CLEARED!",
    "SPEAKER SFX MUTED.",
    "SPEAKER SFX ENABLED.",
    "YOU DIED * TAP OR CTR TO RESTART",
};

/* Render Full 640x480 Authentic 1993 DOOM E1M1 Frame (centered inside bw x bh) */
AR_NOINLINE
static void ar_doom_render(ar_doom_state_t *ds, const ar_fb_t *fb) {
    ar_i32 fx = (fb->bw >= 640u) ? (ar_i32)((fb->bw - 640u) >> 1u) : 0;
    ar_i32 fy = (fb->bh >= 480u) ? (ar_i32)((fb->bh - 480u) >> 1u) : 0;
    ar_i32 vp_bot = fy + (ar_i32)(AR_DOOM_H * 2u);

    if (fb->bw > 640u || fb->bh > 480u) {
        ar_fb_fill(fb, 0, 0, (ar_i32)fb->bw, (ar_i32)fb->bh, 0x000Fu);
    }

    ar_i32 dir_x   = ar_cos1024_q12(ds->ang10);
    ar_i32 dir_y   = ar_sin1024_q12(ds->ang10);
    ar_i32 plane_x = (-dir_y * 2) / 3;
    ar_i32 plane_y = ( dir_x * 2) / 3;

    /* PASS 1: 320-Column Textured Wall & Parting Blast-Door Raycaster */
    for (ar_u32 cx = 0u; cx < AR_DOOM_W; cx++) {
        ar_i32 cam_x = (((ar_i32)cx * 2 - 319) * AR_Q12) / (ar_i32)AR_DOOM_W;
        ar_i32 rdx   = dir_x + (ar_i32)(((ar_i64)plane_x * (ar_i64)cam_x) >> 12);
        ar_i32 rdy   = dir_y + (ar_i32)(((ar_i64)plane_y * (ar_i64)cam_x) >> 12);

        ar_ray_hit_t rh;
        ar_doom_cast_ray_ex(ds, ds->px_q12, ds->py_q12, rdx, rdy, 1u, &rh);

        ar_u32 zc = cx >> 1u;
        if ((cx & 1u) == 0u || rh.perp_q12 < ds->zbuf[zc]) {
            ds->zbuf[zc] = rh.perp_q12;
        }

        ar_i32 line_h = (ar_i32)(((ar_u64)AR_DOOM_H * (ar_u64)AR_Q12) / (ar_u64)rh.perp_q12);
        if (line_h < 1) line_h = 1;
        ar_i32 draw_start = (ar_i32)(AR_DOOM_H >> 1u) - (line_h >> 1);
        ar_i32 draw_end   = (ar_i32)(AR_DOOM_H >> 1u) + (line_h >> 1);
        ar_i32 clip_start = (draw_start < 0) ? 0 : draw_start;
        ar_i32 clip_end   = (draw_end >= (ar_i32)AR_DOOM_H) ? ((ar_i32)AR_DOOM_H - 1) : draw_end;

        ds->col_top[cx] = (ar_u8)clip_start;
        ds->col_bot[cx] = (ar_u8)clip_end;

        ar_u32 shade = ar_doom_dist_shade(rh.perp_q12, rh.side, ds->flash_ticks);
        ar_i32 sx = fx + (ar_i32)(cx * 2u);
        if (sx < 0 || (ar_u32)(sx + 1) >= fb->bw) continue;

        ar_u32 step_v_q12 = (16u * (ar_u32)AR_Q12) / (ar_u32)line_h;
        ar_u32 tex_v_q12  = (ar_u32)(clip_start - draw_start) * step_v_q12;
        for (ar_i32 ry = clip_start; ry <= clip_end; ry++) {
            ar_u8 tv = (ar_u8)((tex_v_q12 >> 12u) & 15u);
            tex_v_q12 += step_v_q12;
            ar_u16 wpx = ar_doom_wall_texel_ex(rh.wall_type, rh.tex_u, tv, shade,
                                               rh.door_open, ds->exit_activated, ds->tick);
            ar_fb_px2(fb, sx, fy + ry * 2, wpx);
        }
    }

    /* PASS 2: Perspective Sector Floor, Recessed-Light Tech Ceiling & Phobos Skybox! */
    ar_i32 rdx0 = dir_x - plane_x;
    ar_i32 rdy0 = dir_y - plane_y;
    ar_i32 rdx1 = dir_x + plane_x;
    ar_i32 rdy1 = dir_y + plane_y;
    ar_i32 half_h = (ar_i32)(AR_DOOM_H >> 1u);
    ar_u32 sky_base = ds->ang10 >> 2u;

    for (ar_i32 ry = 0; ry < (ar_i32)AR_DOOM_H; ry++) {
        ar_i32 is_floor = (ry >= half_h) ? 1 : 0;
        ar_i32 p = is_floor ? (ry - half_h + 1) : (half_h - ry);
        ar_u32 row_dist_q12 = ((ar_u32)half_h * (ar_u32)AR_Q12) / (ar_u32)p;
        ar_u32 row_shade    = ar_doom_dist_shade(row_dist_q12, 0u, ds->flash_ticks);

        ar_i64 step_x_q16 = (((ar_i64)row_dist_q12 * (ar_i64)(rdx1 - rdx0)) >> 8) / (ar_i64)AR_DOOM_W;
        ar_i64 step_y_q16 = (((ar_i64)row_dist_q12 * (ar_i64)(rdy1 - rdy0)) >> 8) / (ar_i64)AR_DOOM_W;
        ar_i64 cur_x_q16  = ((ar_i64)ds->px_q12 << 4) + (((ar_i64)row_dist_q12 * (ar_i64)rdx0) >> 8);
        ar_i64 cur_y_q16  = ((ar_i64)ds->py_q12 << 4) + (((ar_i64)row_dist_q12 * (ar_i64)rdy0) >> 8);
        ar_i32 sy = fy + ry * 2;

        for (ar_u32 cx = 0u; cx < AR_DOOM_W; cx++) {
            ar_i32 draw_here = is_floor ? (ry > (ar_i32)ds->col_bot[cx])
                                        : (ry < (ar_i32)ds->col_top[cx]);
            if (draw_here) {
                ar_i32 mx = (ar_i32)(cur_x_q16 >> 16);
                ar_i32 my = (ar_i32)(cur_y_q16 >> 16);
                ar_u8 sec = ar_doom_sector_at(mx, my);
                ar_u32 tu = (ar_u32)(cur_x_q16 >> 12) & 15u;
                ar_u32 tv = (ar_u32)(cur_y_q16 >> 12) & 15u;
                ar_u16 px;
                if (is_floor) {
                    px = ar_doom_floor_px(sec, tu, tv, row_shade, ds->tick);
                } else if (sec == AR_SEC_COURTYARD) {
                    ar_u32 sky_u = (sky_base + ((cx * 96u) >> 8u)) & 255u;
                    px = ar_doom_sky_px(sky_u, ry);
                } else {
                    px = ar_doom_ceil_px(tu, tv, row_shade);
                }
                ar_fb_px2(fb, fx + (ar_i32)(cx * 2u), sy, px);
            }
            cur_x_q16 += step_x_q16;
            cur_y_q16 += step_y_q16;
        }
    }

    /* PASS 3: Z-Buffered Sorted Billboards (Imps, Zombiemen, Fireballs, Pickups) */
    ar_i64 det_q24 = (ar_i64)plane_x * (ar_i64)dir_y - (ar_i64)dir_x * (ar_i64)plane_y;
    if (det_q24 != 0) {
        ar_billboard_t bbs[24];
        ar_u32 nbb = 0u;

        for (ar_u32 i = 0u; i < AR_DOOM_MAX_ENEMIES && nbb < 24u; i++) {
            const ar_doom_enemy_t *en = &ds->enemies[i];
            ar_i64 sx_q = (ar_i64)(en->x_q12 - ds->px_q12);
            ar_i64 sy_q = (ar_i64)(en->y_q12 - ds->py_q12);
            ar_i32 tx = (ar_i32)((((ar_i64)dir_y * sx_q - (ar_i64)dir_x * sy_q) << 12) / det_q24);
            ar_i32 ty = (ar_i32)((((ar_i64)(-plane_y) * sx_q + (ar_i64)plane_x * sy_q) << 12) / det_q24);
            if (ty <= 420) continue;
            ar_u8 base = (en->kind == AR_ENEMY_IMP) ? 0u : 4u;
            ar_u8 frm  = (!en->alive) ? 3u : ((en->atk_ticks > 0u) ? 2u : (en->anim_frame & 1u));
            bbs[nbb].ty_q12 = ty;
            bbs[nbb].scr_x  = 160 + (ar_i32)(((ar_i64)tx * 160) / (ar_i64)ty);
            bbs[nbb].cat    = 0u;
            bbs[nbb].sidx   = (ar_u8)(base + frm);
            bbs[nbb].pidx   = 0u;
            bbs[nbb].flags  = (ar_u8)((en->hurt_ticks > 0u ? 1u : 0u) | (!en->alive ? 2u : 0u));
            nbb++;
        }

        for (ar_u32 i = 0u; i < AR_DOOM_MAX_PICKUPS && nbb < 24u; i++) {
            const ar_doom_pickup_t *pk = &ds->pickups[i];
            if (!pk->active) continue;
            ar_i64 sx_q = (ar_i64)(pk->x_q12 - ds->px_q12);
            ar_i64 sy_q = (ar_i64)(pk->y_q12 - ds->py_q12);
            ar_i32 tx = (ar_i32)((((ar_i64)dir_y * sx_q - (ar_i64)dir_x * sy_q) << 12) / det_q24);
            ar_i32 ty = (ar_i32)((((ar_i64)(-plane_y) * sx_q + (ar_i64)plane_x * sy_q) << 12) / det_q24);
            if (ty <= 420) continue;
            bbs[nbb].ty_q12 = ty;
            bbs[nbb].scr_x  = 160 + (ar_i32)(((ar_i64)tx * 160) / (ar_i64)ty);
            bbs[nbb].cat    = 1u;
            bbs[nbb].sidx   = (ar_u8)(8u + pk->kind);
            bbs[nbb].pidx   = 1u;
            bbs[nbb].flags  = 0u;
            nbb++;
        }

        for (ar_u32 i = 0u; i < AR_DOOM_MAX_PROJS && nbb < 24u; i++) {
            const ar_doom_proj_t *pr = &ds->projs[i];
            if (!pr->active) continue;
            ar_i64 sx_q = (ar_i64)(pr->x_q12 - ds->px_q12);
            ar_i64 sy_q = (ar_i64)(pr->y_q12 - ds->py_q12);
            ar_i32 tx = (ar_i32)((((ar_i64)dir_y * sx_q - (ar_i64)dir_x * sy_q) << 12) / det_q24);
            ar_i32 ty = (ar_i32)((((ar_i64)(-plane_y) * sx_q + (ar_i64)plane_x * sy_q) << 12) / det_q24);
            if (ty <= 360) continue;
            bbs[nbb].ty_q12 = ty;
            bbs[nbb].scr_x  = 160 + (ar_i32)(((ar_i64)tx * 160) / (ar_i64)ty);
            bbs[nbb].cat    = 2u;
            bbs[nbb].sidx   = pr->kind;
            bbs[nbb].pidx   = 0u;
            bbs[nbb].flags  = 4u;
            nbb++;
        }

        for (ar_u32 i = 1u; i < nbb; i++) {
            ar_billboard_t key = bbs[i];
            ar_i32 j = (ar_i32)i - 1;
            while (j >= 0 && bbs[j].ty_q12 < key.ty_q12) {
                bbs[j + 1] = bbs[j];
                j--;
            }
            bbs[j + 1] = key;
        }

        for (ar_u32 i = 0u; i < nbb; i++) {
            const ar_billboard_t *bb = &bbs[i];
            ar_i32 wall_h = (ar_i32)(((ar_u64)AR_DOOM_H * (ar_u64)AR_Q12) / (ar_u64)bb->ty_q12);
            if (wall_h < 4) wall_h = 4;
            ar_i32 spr_h = (bb->cat == 0u) ? ((wall_h * 15) >> 4) :
                           (bb->cat == 1u) ? ((wall_h * 9)  >> 4) :
                                             ((wall_h * 6)  >> 4);
            if (spr_h < 4)   spr_h = 4;
            if (spr_h > 200) spr_h = 200;
            ar_i32 spr_w = spr_h;

            ar_i32 x0 = bb->scr_x - (spr_w >> 1);
            ar_i32 x1 = x0 + spr_w;
            ar_i32 y1 = (bb->cat == 2u) ? (half_h + (spr_h >> 1)) : (half_h + (wall_h >> 1));
            ar_i32 y0 = y1 - spr_h;
            ar_u32 shade = (bb->flags & 4u) ? 16u : ar_doom_dist_shade((ar_u32)bb->ty_q12, 0u, ds->flash_ticks);

            if (bb->cat == 2u) {
                ar_i32 r_rad = spr_w >> 1;
                if (r_rad < 2) r_rad = 2;
                ar_i32 r2_max = r_rad * r_rad;
                ar_i32 cy_mid = (y0 + y1) >> 1;
                for (ar_i32 cx = x0; cx < x1; cx++) {
                    if (cx < 0 || cx >= (ar_i32)AR_DOOM_W) continue;
                    if ((ar_u32)bb->ty_q12 >= ds->zbuf[(ar_u32)cx >> 1u]) continue;
                    ar_i32 dx = cx - bb->scr_x;
                    for (ar_i32 ry = y0; ry < y1; ry++) {
                        if (ry < 0 || ry >= (ar_i32)AR_DOOM_H) continue;
                        ar_i32 dy = ry - cy_mid;
                        ar_i32 d2 = dx * dx + dy * dy;
                        ar_i32 flicker = (((ar_u32)(dx * 5 + dy * 7 + (ar_i32)ds->tick * 3)) & 3u) ? 0 : (r2_max >> 3);
                        if (d2 > r2_max - flicker) continue;
                        ar_u16 fcol = (d2 * 6 < r2_max) ? 0xFFDFu :
                                      (d2 * 3 < r2_max) ? 0xFD3Fu :
                                      (d2 * 3 < r2_max * 2) ? 0xF61Fu : 0xB11Fu;
                        if (bb->sidx != 0u && d2 * 2 >= r2_max) fcol = 0xFD4Fu;
                        ar_fb_px2(fb, fx + cx * 2, fy + ry * 2, fcol);
                    }
                }
                continue;
            }

            for (ar_i32 cx = x0; cx < x1; cx++) {
                if (cx < 0 || cx >= (ar_i32)AR_DOOM_W) continue;
                if ((ar_u32)bb->ty_q12 >= ds->zbuf[(ar_u32)cx >> 1u]) continue;
                ar_u32 su = (ar_u32)(((cx - x0) * 16) / spr_w);
                if (su > 15u) su = 15u;
                for (ar_i32 ry = y0; ry < y1; ry++) {
                    if (ry < 0 || ry >= (ar_i32)AR_DOOM_H) continue;
                    ar_u32 sv = (ar_u32)(((ry - y0) * 16) / spr_h);
                    if (sv > 15u) sv = 15u;
                    ar_u8 packed = k_ar_spr_tex[bb->sidx][(sv << 3u) + (su >> 1u)];
                    ar_u32 pidx  = ((su & 1u) == 0u) ? ((ar_u32)packed >> 4u) : ((ar_u32)packed & 0xFu);
                    if (pidx == 0u) continue;
                    ar_u16 px;
                    if (bb->flags & 1u) {
                        px = (pidx >= 12u) ? 0xFFFFu : 0xF54Fu;
                    } else {
                        ar_u32 s = (bb->pidx == 0u && (pidx == 6u || pidx >= 14u)) ? 16u : shade;
                        px = ar_shade_px16(k_ar_spr_pal[bb->pidx][pidx], s);
                    }
                    ar_fb_px2(fb, fx + cx * 2, fy + ry * 2, px);
                }
            }
        }
    }

    /* PASS 4: Crosshair, Shotgun, Automap, Edge Flash, Status Message & STBAR */
    if (!ds->automap_on) {
        ar_i32 rcx = fx + 320;
        ar_i32 rcy = fy + 208;
        ar_u16 rcol = (ds->hit_confirm_ticks > 0u) ? 0xF32Fu : 0xDC9Fu;
        ar_fb_fill(fb, rcx - 8, rcy - 1, 5, 2, rcol);
        ar_fb_fill(fb, rcx + 3, rcy - 1, 5, 2, rcol);
        ar_fb_fill(fb, rcx - 1, rcy - 8, 2, 5, rcol);
        ar_fb_fill(fb, rcx - 1, rcy + 3, 2, 5, rcol);
    }

    ar_doom_draw_weapon(ds, fb, fx, vp_bot);

    if (ds->automap_on) {
        ar_doom_draw_automap(ds, fb, fx, fy);
    } else if (ds->stick_active) {
        /* Crisp Virtual Analog Thumbstick HUD (anchored at touch-down origin, clipped inside viewport!) */
        ar_i32 sx = fx + (ar_i32)ds->stick_cx;
        ar_i32 sy = fy + (ar_i32)ds->stick_cy;
        ar_i32 kx = fx + (ar_i32)ds->stick_kx;
        ar_i32 ky = fy + (ar_i32)ds->stick_ky;
        if (sy + 42 < vp_bot && sy - 42 >= fy) {
            ar_fb_fill(fb, sx - 42, sy - 42, 84, 2,  0x9ABCu);
            ar_fb_fill(fb, sx - 42, sy + 40, 84, 2,  0x9ABCu);
            ar_fb_fill(fb, sx - 42, sy - 40, 2,  80, 0x9ABCu);
            ar_fb_fill(fb, sx + 40, sy - 40, 2,  80, 0x9ABCu);
            ar_fb_fill(fb, sx - 8,  sy - 1,  16, 2,  0x678Cu);
            ar_fb_fill(fb, sx - 1,  sy - 8,  2,  16, 0x678Cu);
            ar_fb_fill(fb, kx - 9,  ky - 9,  18, 18, 0x222Fu);
            ar_fb_fill(fb, kx - 7,  ky - 7,  14, 14, 0xFD5Fu);
            ar_fb_fill(fb, kx - 3,  ky - 3,  6,  6,  0xFFFFu);
        }
    }

    if (ds->pain_ticks > 0u) {
        ar_u16 pcol = (ds->pain_ticks > 5u) ? 0xE21Fu : 0x911Fu;
        ar_fb_fill(fb, fx,       fy,       640, 8, pcol);
        ar_fb_fill(fb, fx,       vp_bot-8, 640, 8, pcol);
        ar_fb_fill(fb, fx,       fy,       8, 416, pcol);
        ar_fb_fill(fb, fx + 632, fy,       8, 416, pcol);
    } else if (ds->bonus_ticks > 0u) {
        ar_fb_fill(fb, fx,       fy,       640, 5, 0xFE5Fu);
        ar_fb_fill(fb, fx,       fy,       5, 416, 0xFE5Fu);
        ar_fb_fill(fb, fx + 635, fy,       5, 416, 0xFE5Fu);
    }

    if (ds->msg_ticks > 0u && ds->msg_code >= 1u && ds->msg_code <= 8u) {
        ar_fb_text(fb, fx + 16, fy + 12, k_ar_doom_msgs[ds->msg_code - 1u], 0x000Fu, 2u);
        ar_fb_text(fb, fx + 14, fy + 10, k_ar_doom_msgs[ds->msg_code - 1u], 0xF43Fu, 2u);
    } else if (!ds->automap_on) {
        if (ds->tick <= 210u) {
            ar_fb_fill(fb, fx + 10, fy + 4, 404, 38, 0x112Fu);
            ar_fb_text(fb, fx + 16, fy + 10, "DRAG:AIM+WALK * TAP/CTR:FIRE", 0x000Fu, 2u);
            ar_fb_text(fb, fx + 14, fy + 8,  "DRAG:AIM+WALK * TAP/CTR:FIRE", 0xFE6Fu, 2u);
            ar_fb_text(fb, fx + 16, fy + 26, "WHEEL:TURN * DISP:MAP * MENU:EXIT", 0x000Fu, 2u);
            ar_fb_text(fb, fx + 14, fy + 24, "WHEEL:TURN * DISP:MAP * MENU:EXIT", 0x9CDFu, 2u);
        } else {
            ar_fb_fill(fb, fx + 450, fy + 5, 176, 13, 0x112Fu);
            ar_fb_text(fb, fx + 454, fy + 8, "DRAG+TAP * WHEEL * MENU:EXIT", 0x9CDFu, 1u);
        }
    }

    ar_doom_draw_stbar(ds, fb, fx, vp_bot);
}

/* =========================================================================
 * 6. Modes 2 & 3: "Digital Rain" (CRT Cabinet) & "Rain Over LiveView" (alpha=0)
 * ========================================================================= */
AR_NOINLINE
static void ar_rain_init(ar_rain_state_t *rs) {
    ar_u32 keep_mute = rs->sfx_muted;
    ar_u8 *p = (ar_u8 *)rs;
    for (ar_u32 i = 0u; i < (ar_u32)sizeof(*rs); i++) p[i] = 0u;
    rs->rng         = 0x7C220133u;
    rs->speed_mul   = 2u;
    rs->wave_y      = -1;
    rs->sfx_muted   = keep_mute;
    for (ar_u32 c = 0u; c < AR_RAIN_MAX_COLS; c++) {
        ar_u32 r = ar_xorshift32(&rs->rng);
        ar_u8 depth = (ar_u8)(r % 3u);
        rs->cols[c].depth    = depth;
        rs->cols[c].speed    = (depth == 0u) ? 3u : ((depth == 1u) ? 5u : 8u);
        rs->cols[c].tail_len = (ar_u8)(9u + ((r >> 4u) % 14u));
        rs->cols[c].y_q4     = (ar_i32)((r >> 10u) % 60u) * 16 - 80;
        rs->cols[c].seed     = (ar_u16)((r >> 16u) ^ (c * 131u));
    }
}

AR_NOINLINE
static void ar_rain_step(ar_rain_state_t *rs, const arcade_input_t *inp) {
    rs->tick++;
    rs->sfx_pending = AR_SFX_NONE;
    if (rs->surge_ticks > 0u) rs->surge_ticks--;
    if (rs->msg_ticks > 0u)   rs->msg_ticks--;

    ar_u32 tap_theme = (inp->touch_tap && inp->touch_x >= 510 && inp->touch_y >= 416 && inp->touch_y < 444) ? 1u : 0u;
    ar_u32 tap_mute  = (inp->touch_tap && inp->touch_x >= 510 && inp->touch_y >= 444) ? 1u : 0u;
    ar_u32 tap_surge = ((inp->touch_tap && !tap_theme && !tap_mute) || inp->touch2_tap) ? 1u : 0u;

    if ((inp->pressed & AR_BTN_MUTE) != 0u || tap_mute) {
        rs->sfx_muted ^= 1u;
        rs->msg_code  = rs->sfx_muted ? AR_BANNER_SFX_MUTE : AR_BANNER_SFX_ON;
        rs->msg_ticks = 45u;
    }
    if ((inp->pressed & AR_BTN_MAP) != 0u || tap_theme) {
        rs->palette   = (rs->palette + 1u) % 3u;
        rs->msg_code  = AR_BANNER_THEME;
        rs->msg_ticks = 38u;
        ar_queue_sfx_u32(&rs->sfx_pending, AR_SFX_DOOR);
    }
    if ((inp->pressed & AR_BTN_UP) != 0u || inp->wheel_step > 0 ||
        (inp->touch_down && inp->touch_dy >= 14)) {
        if (rs->speed_mul < 4u) {
            rs->speed_mul++;
            ar_queue_sfx_u32(&rs->sfx_pending, AR_SFX_PICKUP);
        }
    }
    if ((inp->pressed & AR_BTN_DOWN) != 0u || inp->wheel_step < 0 ||
        (inp->touch_down && inp->touch_dy <= -14)) {
        if (rs->speed_mul > 1u) {
            rs->speed_mul--;
            ar_queue_sfx_u32(&rs->sfx_pending, AR_SFX_PICKUP);
        }
    }
    if ((inp->pressed & AR_BTN_ACTION) != 0u || tap_surge) {
        rs->surge_ticks = 18u;
        rs->surge_count++;
        rs->wave_y      = 0;
        rs->msg_code    = AR_BANNER_SURGE;
        rs->msg_ticks   = 32u;
        ar_queue_sfx_u32(&rs->sfx_pending, AR_SFX_SHOT);
        ar_u32 scols = (rs->palette == 1u) ? AR_PAIR16(0xFF8Fu, 0xFA2Fu)
                     : ((rs->palette == 2u) ? AR_PAIR16(0x9FFFu, 0x3CEFu) : AR_PAIR16(0xBFFFu, 0x3E5Fu));
        ar_i32 spx = (tap_surge && inp->touch_x > 16 && inp->touch_x < 624) ? (ar_i32)inp->touch_x : 320;
        ar_i32 spy = (tap_surge && inp->touch_y > 16 && inp->touch_y < 400) ? (ar_i32)inp->touch_y : 190;
        ar_sparks_spawn(rs->sparks, &rs->rng, spx, spy, 12u, scols);
    }

    if (rs->wave_y >= 0) {
        rs->wave_y += 22;
        if (rs->wave_y >= 416) rs->wave_y = -1;
    }
    ar_sparks_step(rs->sparks, 0);

    ar_u32 mult = rs->speed_mul + ((rs->surge_ticks > 0u) ? 2u : 0u);
    for (ar_u32 c = 0u; c < AR_RAIN_MAX_COLS; c++) {
        ar_rain_col_t *col = &rs->cols[c];
        col->y_q4 += (ar_i32)((col->speed * mult) >> 1u);
        if ((col->y_q4 >> 4) - (ar_i32)col->tail_len > 98) {
            ar_u32 r = ar_xorshift32(&rs->rng);
            col->y_q4     = -(ar_i32)(16 + ((r & 31u) * 16u));
            col->tail_len = (ar_u8)(9u + ((r >> 5u) % 15u));
            col->seed     = (ar_u16)(r >> 12u);
        } else if (((rs->tick + c) & 7u) == 0u) {
            col->seed ^= (ar_u16)(ar_xorshift32(&rs->rng) & 0xFFu);
        }
    }
}

AR_NOINLINE
static ar_u16 ar_rain_color(ar_u32 pal, ar_u32 fade, ar_u32 is_head, ar_u32 depth, ar_u32 a4) {
    if (is_head) {
        static const ar_u16 k_hd[3][3] = {
            { 0x7CEFu, 0xBFEFu, 0xEFFFu },
            { 0xCA4Fu, 0xFD8Fu, 0xFFDFu },
            { 0x5CEFu, 0x9FFFu, 0xEFFFu },
        };
        ar_u16 c = k_hd[pal % 3u][depth < 3u ? depth : 2u];
        return (ar_u16)((c & 0xFFF0u) | (a4 & 0xFu));
    }
    if (pal == 1u) {
        return ar_pack_rgba4444(fade, (fade * 3u) >> 2u, (fade > 12u) ? (fade - 11u) : 0u, a4);
    }
    if (pal == 2u) {
        return ar_pack_rgba4444((fade > 11u) ? (fade - 10u) : 0u, (fade * 7u) >> 3u, fade, a4);
    }
    return ar_pack_rgba4444((fade > 11u) ? (fade - 10u) : 0u, fade, fade >> 2u, a4);
}

AR_NOINLINE
static void ar_rain_draw_stbar(const ar_rain_state_t *rs, const ar_fb_t *fb, ar_i32 fx, ar_i32 sy) {
    ar_u32 pal = rs->palette % 3u;
    static const ar_u16 k_acc[3]   = { 0x2E5Fu, 0xFA2Fu, 0x3DFFu };
    static const ar_u8  k_nt[3]    = { AR_NUM_EMERALD, AR_NUM_AMBER, AR_NUM_CYAN };
    static const char   k_lbl[3][8] = { "CRT:GRN", "CRT:AMB", "CRT:CYN" };
    ar_u16 acc = k_acc[pal];
    ar_u32 nth = k_nt[pal];

    ar_fb_stbar_chassis(fb, fx, sy, acc);

    ar_fb_num(fb, fx + 104, sy + 12, rs->speed_mul, nth);
    ar_fb_text(fb, fx + 34, sy + 40, "SPEED", 0xDC8Fu, 2u);

    ar_fb_num(fb, fx + 258, sy + 12, rs->surge_count, AR_NUM_GOLD);
    ar_fb_text(fb, fx + 174, sy + 40, "SURGE", 0xDC8Fu, 2u);

    /* Center 80x64 Bay: Live Animated Dual-Trace CRT Oscilloscope! */
    ar_i32 bx = fx + 284;
    ar_i32 by = sy + 4;
    ar_fb_fill(fb, bx, by, 72, 56, 0x010Fu);
    ar_fb_fill(fb, bx, by + 28, 72, 1, 0x031Fu);
    ar_fb_fill(fb, bx + 36, by, 1, 56, 0x031Fu);
    ar_u16 tr_hi = (rs->surge_ticks > 0u) ? 0xEFFFu : k_ar_num_pal[nth][0];
    ar_u16 tr_lo = (rs->surge_ticks > 0u) ? k_ar_num_pal[nth][1] : k_ar_num_pal[nth][2];
    ar_i32 amp = (rs->surge_ticks > 0u) ? 20 : 12;
    for (ar_i32 x = 2; x < 70; x += 2) {
        ar_i32 dy1 = (ar_sin256_q12(((ar_u32)x * 5u + rs->tick * (3u + rs->speed_mul)) & 255u) * amp) >> 12;
        ar_i32 dy2 = (ar_sin256_q12(((ar_u32)x * 9u - rs->tick * 5u) & 255u) * (amp >> 1)) >> 12;
        ar_fb_px2(fb, bx + x, by + 27 + dy2, tr_lo);
        ar_fb_px2(fb, bx + x, by + 27 + dy1, tr_hi);
    }

    ar_u32 baud = (rs->speed_mul + (rs->surge_ticks > 0u ? 2u : 0u)) * 30u;
    ar_fb_num(fb, fx + 490, sy + 12, baud, nth);
    ar_fb_text(fb, fx + 412, sy + 40, "BAUD", 0xDC8Fu, 2u);

    ar_fb_text(fb, fx + 524, sy + 9,  k_lbl[pal], acc, 2u);
    ar_fb_text(fb, fx + 524, sy + 24, (rs->surge_ticks > 0u) ? "PLS:MAX" : "CTR:PLS", 0xFE4Fu, 2u);
    ar_fb_text(fb, fx + 524, sy + 39, rs->sfx_muted ? "SFX:OFF" : "SFX:ON",
               rs->sfx_muted ? 0x889Fu : 0x4F7Fu, 2u);
}

AR_NOINLINE
static void ar_rain_render(const ar_rain_state_t *rs, const ar_fb_t *fb, ar_u32 transparent_liveview) {
    ar_i32 fx = (fb->bw >= 640u) ? (ar_i32)((fb->bw - 640u) >> 1u) : 0;
    ar_i32 fy = (fb->bh >= 480u) ? (ar_i32)((fb->bh - 480u) >> 1u) : 0;
    ar_u32 pal = transparent_liveview ? 0u : (rs->palette % 3u);
    ar_u32 rain_h = (!transparent_liveview && fb->bh >= 480u) ? (ar_u32)(fy + 416) : fb->bh;

    if (!transparent_liveview) {
        ar_fb_fill(fb, 0, 0, (ar_i32)fb->bw, (ar_i32)fb->bh, 0x000Fu);
    }

    ar_u32 ncols = fb->bw / AR_RAIN_CELL_W;
    ar_u32 nrows = rain_h / AR_RAIN_CELL_H;
    if (ncols > AR_RAIN_MAX_COLS) ncols = AR_RAIN_MAX_COLS;

    for (ar_u32 c = 0u; c < ncols; c++) {
        const ar_rain_col_t *col = &rs->cols[c];
        ar_i32 head_r = col->y_q4 >> 4;
        ar_i32 tail   = (ar_i32)col->tail_len;
        ar_i32 r0     = head_r - tail;
        ar_i32 r1     = head_r;
        if (r1 < 0 || r0 >= (ar_i32)nrows) continue;
        if (r0 < 0) r0 = 0;
        if (r1 >= (ar_i32)nrows) r1 = (ar_i32)nrows - 1;

        for (ar_i32 r = r0; r <= r1; r++) {
            ar_i32 age = head_r - r;
            ar_u32 h = ((ar_u32)col->seed * 37u) ^ ((ar_u32)r * 17u) ^ (c * 13u);
            if (age == 0) h ^= (rs->tick >> 1u);
            ar_u32 sel = h % 28u;
            ar_u32 gidx = (sel < 12u) ? (44u + sel) : ((sel < 22u) ? (1u + sel - 12u) : (11u + sel - 22u));

            ar_u16 col16;
            if (age == 0) {
                col16 = ar_rain_color(pal, 15u, 1u, col->depth, 15u);
                if (!transparent_liveview && col->depth == 2u) {
                    ar_fb_fill(fb, (ar_i32)(c * AR_RAIN_CELL_W), r * (ar_i32)AR_RAIN_CELL_H,
                               7, 7, ar_rain_color(pal, 4u, 0u, 1u, 15u));
                }
            } else {
                ar_u32 fade = (ar_u32)((tail - age) * 15) / (ar_u32)(tail > 0 ? tail : 1);
                if (col->depth == 0u) fade = (fade * 2u) / 3u;
                else if (col->depth == 1u) fade = (fade * 5u) / 6u;
                if (rs->surge_ticks > 0u && fade < 14u) fade += 2u;
                if (fade > 15u) fade = 15u;
                if (fade < 2u)  fade = 2u;
                ar_u32 a4 = transparent_liveview ? ((fade < 5u) ? 5u : fade) : 15u;
                col16 = ar_rain_color(pal, fade, 0u, col->depth, a4);
            }
            ar_fb_glyph(fb, (ar_i32)(c * AR_RAIN_CELL_W) + 1, r * (ar_i32)AR_RAIN_CELL_H,
                        gidx, col16, 1u, transparent_liveview);
        }
    }

    if (rs->wave_y >= 0) {
        ar_i32 wy = fy + rs->wave_y;
        if (!transparent_liveview) {
            if (wy >= fy && wy + 3 < fy + 416) {
                ar_fb_fill(fb, fx, wy,     640, 2, ar_rain_color(pal, 14u, 0u, 2u, 15u));
                ar_fb_fill(fb, fx, wy + 2, 640, 1, ar_rain_color(pal, 5u,  0u, 1u, 15u));
            }
        } else if (wy >= 0 && wy < (ar_i32)fb->bh - 28) {
            for (ar_i32 sx = 0; sx < (ar_i32)fb->bw; sx += 6) {
                ar_fb_px_under_hud(fb, sx,     wy, 0x4F6Fu);
                ar_fb_px_under_hud(fb, sx + 1, wy, 0x4F6Fu);
            }
        }
    }

    if (!transparent_liveview) {
        ar_fb_sparks(fb, rs->sparks, fx, fy, 640, 416, 0u);
        ar_fb_banner(fb, fx + 320, fy + 10, rs->msg_code, rs->msg_ticks);
        if (fb->bh >= 480u) ar_rain_draw_stbar(rs, fb, fx, fy + 416);
    } else {
        ar_fb_sparks(fb, rs->sparks, fx, fy, (ar_i32)fb->bw, (ar_i32)fb->bh - 28, 1u);
    }
}

/* =========================================================================
 * 7. Mode 4: "Cinema Snake" — DOOM-Grade Emerald CRT Arcade Cabinet Snake
 * ========================================================================= */
AR_NOINLINE
static void ar_snake_find_free_cell(ar_snake_state_t *sk, ar_u8 *out_x, ar_u8 *out_y, ar_u32 avoid_food) {
    for (ar_u32 tries = 0u; tries < 96u; tries++) {
        ar_u32 r = ar_xorshift32(&sk->rng);
        ar_u8 fx = (ar_u8)(r % AR_SNAKE_W);
        ar_u8 fy = (ar_u8)((r >> 8u) % AR_SNAKE_H);
        if (avoid_food && fx == sk->food_x && fy == sk->food_y) continue;
        ar_u32 hit = 0u;
        for (ar_u32 i = 0u; i < sk->len; i++) {
            if (sk->body_x[i] == fx && sk->body_y[i] == fy) { hit = 1u; break; }
        }
        if (!hit) { *out_x = fx; *out_y = fy; return; }
    }
    for (ar_u8 y = 0u; y < AR_SNAKE_H; y++) {
        for (ar_u8 x = 0u; x < AR_SNAKE_W; x++) {
            if (avoid_food && x == sk->food_x && y == sk->food_y) continue;
            ar_u32 hit = 0u;
            for (ar_u32 i = 0u; i < sk->len; i++) {
                if (sk->body_x[i] == x && sk->body_y[i] == y) { hit = 1u; break; }
            }
            if (!hit) { *out_x = x; *out_y = y; return; }
        }
    }
}

AR_NOINLINE
static void ar_snake_reset_round(ar_snake_state_t *sk) {
    sk->len               = 5u;
    sk->dir               = AR_SNAKE_DIR_RIGHT;
    sk->next_dir          = AR_SNAKE_DIR_RIGHT;
    sk->score             = 0u;
    sk->game_over         = 0u;
    sk->step_div          = 5u;
    sk->step_cnt          = 0u;
    sk->over_lock         = 0u;
    sk->bonus_active      = 0u;
    sk->bonus_ticks       = 0u;
    sk->combo_ticks       = 0u;
    sk->combo             = 0u;
    sk->apples_eaten      = 0u;
    sk->eat_flash_ticks   = 0u;
    sk->pain_ticks        = 0u;
    sk->bonus_flash_ticks = 0u;
    sk->msg_code          = AR_BANNER_NONE;
    sk->msg_ticks         = 0u;
    for (ar_u32 i = 0u; i < AR_MAX_SPARKS; i++) sk->sparks[i].life = 0u;
    for (ar_u32 i = 0u; i < sk->len; i++) {
        sk->body_x[i] = (ar_u8)(12u - i);
        sk->body_y[i] = 10u;
    }
    ar_snake_find_free_cell(sk, &sk->food_x, &sk->food_y, 0u);
}

AR_NOINLINE
static void ar_snake_init(ar_snake_state_t *sk) {
    ar_u32 prev_hi   = sk->high_score;
    ar_u32 keep_mute = sk->sfx_muted;
    ar_u8 *p = (ar_u8 *)sk;
    for (ar_u32 i = 0u; i < (ar_u32)sizeof(*sk); i++) p[i] = 0u;
    sk->high_score = prev_hi;
    sk->sfx_muted  = keep_mute;
    sk->crt_grid   = 1u;
    sk->rng        = 0x51A4E7C2u;
    ar_snake_reset_round(sk);
}

AR_NOINLINE
static void ar_snake_step(ar_snake_state_t *sk, const arcade_input_t *inp) {
    sk->tick++;
    sk->sfx_pending = AR_SFX_NONE;

    if (sk->eat_flash_ticks > 0u)   sk->eat_flash_ticks--;
    if (sk->pain_ticks > 0u)        sk->pain_ticks--;
    if (sk->bonus_flash_ticks > 0u) sk->bonus_flash_ticks--;
    if (sk->msg_ticks > 0u)         sk->msg_ticks--;
    if (sk->combo_ticks > 0u) {
        sk->combo_ticks--;
        if (sk->combo_ticks == 0u) sk->combo = 0u;
    }
    if (sk->bonus_active) {
        if (sk->bonus_ticks > 0u) sk->bonus_ticks--;
        if (sk->bonus_ticks == 0u) sk->bonus_active = 0u;
    }
    ar_sparks_step(sk->sparks, 0);

    ar_u32 tap_mute = (inp->touch_tap && inp->touch_x >= 510 && inp->touch_y >= 416) ? 1u : 0u;
    ar_u32 tap_play = ((inp->touch_tap && !tap_mute) || inp->touch2_tap) ? 1u : 0u;

    if ((inp->pressed & AR_BTN_MUTE) != 0u || tap_mute) {
        sk->sfx_muted ^= 1u;
        sk->msg_code  = (ar_u8)(sk->sfx_muted ? AR_BANNER_SFX_MUTE : AR_BANNER_SFX_ON);
        sk->msg_ticks = 45u;
    }
    if ((inp->pressed & AR_BTN_MAP) != 0u) {
        sk->crt_grid ^= 1u;
        ar_queue_sfx_u32(&sk->sfx_pending, AR_SFX_DOOR);
    }

    if (sk->game_over) {
        if (sk->over_lock > 0u) { sk->over_lock--; return; }
        if ((inp->pressed & (AR_BTN_ACTION | AR_BTN_UP | AR_BTN_DOWN | AR_BTN_LEFT | AR_BTN_RIGHT)) != 0u || tap_play) {
            ar_snake_reset_round(sk);
            ar_queue_sfx_u32(&sk->sfx_pending, AR_SFX_DOOR);
        }
        return;
    }

    ar_u8 want = sk->next_dir;
    if      ((inp->pressed | inp->held) & AR_BTN_UP)    { if (sk->dir != AR_SNAKE_DIR_DOWN)  want = AR_SNAKE_DIR_UP; }
    else if ((inp->pressed | inp->held) & AR_BTN_DOWN)  { if (sk->dir != AR_SNAKE_DIR_UP)    want = AR_SNAKE_DIR_DOWN; }
    else if ((inp->pressed | inp->held) & AR_BTN_LEFT)  { if (sk->dir != AR_SNAKE_DIR_RIGHT) want = AR_SNAKE_DIR_LEFT; }
    else if ((inp->pressed | inp->held) & AR_BTN_RIGHT) { if (sk->dir != AR_SNAKE_DIR_LEFT)  want = AR_SNAKE_DIR_RIGHT; }
    else if (inp->wheel_step > 0) { want = (ar_u8)((sk->dir + 1u) & 3u); }
    else if (inp->wheel_step < 0) { want = (ar_u8)((sk->dir + 3u) & 3u); }
    else if (inp->touch_down && (ar_abs_i32(inp->touch_dx) >= 8 || ar_abs_i32(inp->touch_dy) >= 8)) {
        if (ar_abs_i32(inp->touch_dx) >= ar_abs_i32(inp->touch_dy)) {
            if (inp->touch_dx > 0 && sk->dir != AR_SNAKE_DIR_LEFT)       want = AR_SNAKE_DIR_RIGHT;
            else if (inp->touch_dx < 0 && sk->dir != AR_SNAKE_DIR_RIGHT) want = AR_SNAKE_DIR_LEFT;
        } else {
            if (inp->touch_dy > 0 && sk->dir != AR_SNAKE_DIR_UP)         want = AR_SNAKE_DIR_DOWN;
            else if (inp->touch_dy < 0 && sk->dir != AR_SNAKE_DIR_DOWN)  want = AR_SNAKE_DIR_UP;
        }
    } else if (inp->touch_down && (ar_abs_i32(inp->touch_drag_x) >= 18 || ar_abs_i32(inp->touch_drag_y) >= 18)) {
        if (ar_abs_i32(inp->touch_drag_x) >= ar_abs_i32(inp->touch_drag_y)) {
            if (inp->touch_drag_x > 0 && sk->dir != AR_SNAKE_DIR_LEFT)       want = AR_SNAKE_DIR_RIGHT;
            else if (inp->touch_drag_x < 0 && sk->dir != AR_SNAKE_DIR_RIGHT) want = AR_SNAKE_DIR_LEFT;
        } else {
            if (inp->touch_drag_y > 0 && sk->dir != AR_SNAKE_DIR_UP)         want = AR_SNAKE_DIR_DOWN;
            else if (inp->touch_drag_y < 0 && sk->dir != AR_SNAKE_DIR_DOWN)  want = AR_SNAKE_DIR_UP;
        }
    } else if (inp->touch_tap && !tap_mute && inp->touch_y < 416) {
        ar_i32 hx = 32 + (ar_i32)(sk->body_x[0] * 18u) + 9;
        ar_i32 hy = 32 + (ar_i32)(sk->body_y[0] * 18u) + 9;
        if (sk->dir == AR_SNAKE_DIR_LEFT || sk->dir == AR_SNAKE_DIR_RIGHT) {
            want = ((ar_i32)inp->touch_y < hy) ? AR_SNAKE_DIR_UP : AR_SNAKE_DIR_DOWN;
        } else {
            want = ((ar_i32)inp->touch_x < hx) ? AR_SNAKE_DIR_LEFT : AR_SNAKE_DIR_RIGHT;
        }
    }
    sk->next_dir = want;

    sk->step_cnt++;
    if (sk->step_cnt < sk->step_div) return;
    sk->step_cnt = 0u;
    sk->dir = sk->next_dir;

    ar_i32 nx = (ar_i32)sk->body_x[0];
    ar_i32 ny = (ar_i32)sk->body_y[0];
    if      (sk->dir == AR_SNAKE_DIR_RIGHT) nx++;
    else if (sk->dir == AR_SNAKE_DIR_LEFT)  nx--;
    else if (sk->dir == AR_SNAKE_DIR_DOWN)  ny++;
    else                                    ny--;

    ar_u32 crashed = (nx < 0 || ny < 0 || nx >= (ar_i32)AR_SNAKE_W || ny >= (ar_i32)AR_SNAKE_H) ? 1u : 0u;
    ar_u32 ate = (!crashed && (ar_u8)nx == sk->food_x && (ar_u8)ny == sk->food_y) ? 1u : 0u;
    if (!crashed) {
        ar_u32 check_len = ate ? sk->len : (sk->len - 1u);
        for (ar_u32 i = 0u; i < check_len; i++) {
            if (sk->body_x[i] == (ar_u8)nx && sk->body_y[i] == (ar_u8)ny) { crashed = 1u; break; }
        }
    }
    if (crashed) {
        sk->game_over  = 1u;
        sk->over_lock  = 8u;
        sk->pain_ticks = 14u;
        ar_sparks_spawn(sk->sparks, &sk->rng,
                        (ar_i32)(sk->body_x[0] * 18u) + 9, (ar_i32)(sk->body_y[0] * 18u) + 9,
                        16u, AR_PAIR16(0xF43Fu, 0xFE4Fu));
        ar_queue_sfx_u32(&sk->sfx_pending, AR_SFX_HURT);
        return;
    }

    if (ate && sk->len < AR_SNAKE_MAX_LEN) {
        ar_u8 prev_div = sk->step_div;
        sk->len++;
        sk->apples_eaten++;
        sk->combo = (sk->combo_ticks > 0u) ? (ar_u8)((sk->combo < 4u) ? (sk->combo + 1u) : 4u) : 1u;
        sk->combo_ticks = 95u;
        sk->score += 10u * (ar_u32)sk->combo;
        if (sk->score > sk->high_score) sk->high_score = sk->score;
        if (sk->score >= 120u)      sk->step_div = 2u;
        else if (sk->score >= 60u)  sk->step_div = 3u;
        else if (sk->score >= 20u)  sk->step_div = 4u;

        sk->eat_flash_ticks   = 14u;
        sk->bonus_flash_ticks = 6u;
        ar_sparks_spawn(sk->sparks, &sk->rng, nx * 18 + 9, ny * 18 + 9, 10u, AR_PAIR16(0xFF7Fu, 0xF44Fu));

        if (sk->step_div < prev_div) {
            sk->msg_code  = AR_BANNER_SPEED_UP;
            sk->msg_ticks = 45u;
            ar_queue_sfx_u32(&sk->sfx_pending, AR_SFX_KILL);
        } else if (sk->combo >= 2u) {
            sk->msg_code  = (ar_u8)(AR_BANNER_COMBO_2X + (sk->combo - 2u));
            sk->msg_ticks = 40u;
            ar_queue_sfx_u32(&sk->sfx_pending, (sk->combo >= 4u) ? AR_SFX_KILL : AR_SFX_PICKUP);
        } else {
            ar_queue_sfx_u32(&sk->sfx_pending, AR_SFX_PICKUP);
        }

        if ((sk->apples_eaten % 5u) == 0u && !sk->bonus_active) {
            ar_snake_find_free_cell(sk, &sk->bonus_x, &sk->bonus_y, 1u);
            sk->bonus_active = 1u;
            sk->bonus_ticks  = 150u;
        }
    }

    for (ar_u32 i = sk->len - 1u; i > 0u; i--) {
        sk->body_x[i] = sk->body_x[i - 1u];
        sk->body_y[i] = sk->body_y[i - 1u];
    }
    sk->body_x[0] = (ar_u8)nx;
    sk->body_y[0] = (ar_u8)ny;

    if (sk->bonus_active && (ar_u8)nx == sk->bonus_x && (ar_u8)ny == sk->bonus_y) {
        sk->bonus_active      = 0u;
        sk->bonus_ticks       = 0u;
        sk->score            += 50u;
        if (sk->score > sk->high_score) sk->high_score = sk->score;
        sk->eat_flash_ticks   = 18u;
        sk->bonus_flash_ticks = 10u;
        sk->msg_code          = AR_BANNER_GOLD_REEL;
        sk->msg_ticks         = 50u;
        ar_sparks_spawn(sk->sparks, &sk->rng, nx * 18 + 9, ny * 18 + 9, 14u, AR_PAIR16(0xFF8Fu, 0xFA2Fu));
        ar_queue_sfx_u32(&sk->sfx_pending, AR_SFX_KILL);
    }

    if (ate) ar_snake_find_free_cell(sk, &sk->food_x, &sk->food_y, 0u);
}

/* Live Animated Emerald Viper Mascot inside Center 80x64 STBAR Bay! */
AR_NOINLINE
static void ar_snake_draw_mascot(const ar_snake_state_t *sk, const ar_fb_t *fb, ar_i32 bx, ar_i32 by) {
    ar_fb_fill(fb, bx, by, 72, 56, 0x011Fu);
    ar_u16 head_c = sk->game_over ? 0x676Fu : ((sk->combo >= 2u) ? 0x2F8Fu : 0x2D7Fu);

    if (!sk->game_over && sk->combo >= 2u) {
        ar_fb_fill(fb, bx + 10, by + 4, 52, 48, 0x541Fu);
    }
    ar_fb_bevel(fb, bx + 14, by + 8,  44, 34, head_c, 0u, 3);
    ar_fb_bevel(fb, bx + 20, by + 40, 32, 10, head_c, 0u, 2);
    for (ar_i32 k = 0; k < 3; k++) {
        ar_fb_fill(fb, bx + 20 + k * 12, by + 11, 8, 4, 0xEEFFu);
    }

    if (sk->game_over) {
        for (ar_i32 e = 0; e < 2; e++) {
            ar_i32 ex = bx + 20 + e * 22;
            ar_fb_fill(fb, ex,     by + 20, 3, 3, 0xF32Fu);
            ar_fb_fill(fb, ex + 6, by + 20, 3, 3, 0xF32Fu);
            ar_fb_fill(fb, ex + 3, by + 23, 3, 3, 0xF32Fu);
            ar_fb_fill(fb, ex,     by + 26, 3, 3, 0xF32Fu);
            ar_fb_fill(fb, ex + 6, by + 26, 3, 3, 0xF32Fu);
        }
        ar_fb_fill(fb, bx + 26, by + 39, 20, 4, 0x200Fu);
    } else {
        ar_i32 px_off = (sk->dir == AR_SNAKE_DIR_RIGHT) ? 4 : ((sk->dir == AR_SNAKE_DIR_LEFT) ? 0 : 2);
        ar_i32 py_off = (sk->dir == AR_SNAKE_DIR_DOWN)  ? 4 : ((sk->dir == AR_SNAKE_DIR_UP)   ? 0 : 2);
        ar_u16 eye_bg = (sk->eat_flash_ticks > 0u) ? 0xFF7Fu : 0xFFFFu;
        for (ar_i32 e = 0; e < 2; e++) {
            ar_i32 ex = bx + 20 + e * 22;
            ar_fb_fill(fb, ex, by + 20, 9, 9, eye_bg);
            ar_fb_fill(fb, ex + px_off, by + 20 + py_off, 5, 5, 0x111Fu);
        }
        if (sk->eat_flash_ticks > 0u) {
            ar_fb_fill(fb, bx + 24, by + 35, 24, 9, 0x511Fu);
            ar_fb_fill(fb, bx + 27, by + 35,  4, 4, 0xFFFFu);
            ar_fb_fill(fb, bx + 41, by + 35,  4, 4, 0xFFFFu);
        } else {
            ar_fb_fill(fb, bx + 28, by + 38, 16, 3, 0x052Fu);
            if (((sk->tick >> 3u) & 3u) == 0u) {
                ar_fb_fill(fb, bx + 34, by + 41, 4, 8, 0xF33Fu);
                ar_fb_fill(fb, bx + 31, by + 48, 3, 4, 0xF33Fu);
                ar_fb_fill(fb, bx + 38, by + 48, 3, 4, 0xF33Fu);
            }
        }
    }
}

AR_NOINLINE
static void ar_snake_draw_stbar(const ar_snake_state_t *sk, const ar_fb_t *fb, ar_i32 fx, ar_i32 sy) {
    ar_fb_stbar_chassis(fb, fx, sy, 0x3FEFu);

    ar_fb_num(fb, fx + 120, sy + 12, sk->score, AR_NUM_EMERALD);
    ar_fb_text(fb, fx + 34, sy + 40, "SCORE", 0xDC8Fu, 2u);

    ar_fb_num(fb, fx + 264, sy + 12, sk->high_score, AR_NUM_GOLD);
    ar_fb_text(fb, fx + 158, sy + 40, "HI-SCORE", 0xDC8Fu, 2u);

    ar_snake_draw_mascot(sk, fb, fx + 284, sy + 4);

    ar_fb_num(fb, fx + 486, sy + 12, (ar_u32)sk->len, AR_NUM_CYAN);
    ar_fb_text(fb, fx + 398, sy + 40, "LENGTH", 0xDC8Fu, 2u);

    char buf[20];
    ar_u32 lvl = (sk->step_div < 6u) ? (6u - (ar_u32)sk->step_div) : 1u;
    ar_u32 p = ar_fmt_str(buf, 0u, sizeof(buf), "LVL:");
    (void)ar_fmt_u32(buf, p, sizeof(buf), lvl);
    ar_fb_text(fb, fx + 524, sy + 9, buf, 0xFE4Fu, 2u);

    p = ar_fmt_str(buf, 0u, sizeof(buf), "CMB:");
    p = ar_fmt_u32(buf, p, sizeof(buf), sk->combo ? (ar_u32)sk->combo : 1u);
    (void)ar_fmt_str(buf, p, sizeof(buf), "X");
    ar_fb_text(fb, fx + 524, sy + 24, buf, (sk->combo >= 2u) ? 0x5FFFu : 0xAABFu, 2u);

    ar_fb_text(fb, fx + 524, sy + 39, sk->sfx_muted ? "SFX:OFF" : "SFX:ON",
               sk->sfx_muted ? 0x889Fu : 0x4F7Fu, 2u);
}

AR_NOINLINE
static void ar_snake_render(const ar_snake_state_t *sk, const ar_fb_t *fb) {
    ar_i32 fx = (fb->bw >= 640u) ? (ar_i32)((fb->bw - 640u) >> 1u) : 0;
    ar_i32 fy = (fb->bh >= 480u) ? (ar_i32)((fb->bh - 480u) >> 1u) : 0;
    ar_fb_fill(fb, 0, 0, (ar_i32)fb->bw, (ar_i32)fb->bh, 0x011Fu);

    for (ar_i32 y = fy; y < fy + 416; y += 4) {
        ar_fb_fill(fb, fx, y, 640, 1, 0x022Fu);
    }

    ar_i32 gx = fx + 32;
    ar_i32 gy = fy + 32;
    ar_i32 gw = (ar_i32)(AR_SNAKE_W * 18u);
    ar_i32 gh = (ar_i32)(AR_SNAKE_H * 18u);

    ar_u16 fr_hi = (sk->bonus_active || sk->combo >= 2u) ? 0xFE5Fu : 0x4FFFu;
    ar_fb_bevel(fb, gx - 6, gy - 6, gw + 12, gh + 12, 0x154Fu, AR_PAIR16(fr_hi, 0x032Fu), 2);
    ar_fb_fill(fb, gx - 2, gy - 2, gw + 4, gh + 4, 0x011Fu);
    ar_fb_fill(fb, gx,     gy,     gw,     gh,     0x001Fu);

    ar_fb_fill(fb, gx - 16,      gy - 4,      6, 6, 0x387Fu);
    ar_fb_fill(fb, gx + gw + 10, gy - 4,      6, 6, 0x387Fu);
    ar_fb_fill(fb, gx - 16,      gy + gh - 2, 6, 6, 0x387Fu);
    ar_fb_fill(fb, gx + gw + 10, gy + gh - 2, 6, 6, 0x387Fu);

    if (sk->crt_grid) {
        for (ar_i32 sy = 0; sy < gh; sy += 3) {
            ar_fb_fill(fb, gx, gy + sy, gw, 1, 0x011Fu);
        }
        for (ar_u32 y = 1u; y < AR_SNAKE_H; y++) {
            for (ar_u32 x = 1u; x < AR_SNAKE_W; x++) {
                ar_fb_px(fb, gx + (ar_i32)(x * 18u), gy + (ar_i32)(y * 18u), 0x133Fu);
            }
        }
    }

    /* Animated Pulsing Cinema Apple */
    {
        ar_i32 ax = gx + (ar_i32)(sk->food_x * 18u);
        ar_i32 ay = gy + (ar_i32)(sk->food_y * 18u);
        ar_u32 pulse = (sk->tick >> 2u) & 3u;
        ar_fb_fill(fb, ax + 1, ay + 1, 16, 16, (pulse == 0u) ? 0x611Fu : ((pulse == 2u) ? 0x411Fu : 0x511Fu));
        ar_fb_bevel(fb, ax + 3, ay + 4, 12, 12, (pulse == 0u) ? 0xF34Fu : 0xE23Fu, AR_PAIR16(0xF88Fu, 0x811Fu), 2);
        ar_fb_fill(fb, ax + 5, ay + 6, 3, 3, 0xFFFFu);
        ar_fb_fill(fb, ax + 8, ay + 1, 4, 3, 0x3F6Fu);
    }

    /* Timed Golden Film Reel Bonus Pickup */
    if (sk->bonus_active) {
        ar_i32 rx = gx + (ar_i32)(sk->bonus_x * 18u);
        ar_i32 ry = gy + (ar_i32)(sk->bonus_y * 18u);
        ar_fb_fill(fb, rx + 1, ry + 1, 16, 16, ((sk->tick & 4u) != 0u) ? 0x861Fu : 0x541Fu);
        ar_fb_bevel(fb, rx + 2, ry + 2, 14, 14, 0xFD2Fu, AR_PAIR16(0xFFBFu, 0x951Fu), 2);
        ar_fb_fill(fb, rx + 7, ry + 7, 4, 4, 0x320Fu);
        ar_u32 sp = (sk->tick >> 2u) & 1u;
        ar_fb_px(fb, rx + (sp ? 5 : 9),  ry + (sp ? 5 : 4),  0xFFFFu);
        ar_fb_px(fb, rx + (sp ? 12 : 9), ry + (sp ? 12 : 13), 0xFFFFu);
    }

    /* 3D-Lit Beveled Glowing Snake with Directional Eyes & Forked Tongue */
    for (ar_u32 i = sk->len; i > 0u; i--) {
        ar_u32 idx = i - 1u;
        ar_i32 sx = gx + (ar_i32)(sk->body_x[idx] * 18u);
        ar_i32 sy = gy + (ar_i32)(sk->body_y[idx] * 18u);
        if (idx == 0u) {
            ar_i32 df = ar_abs_i32((ar_i32)sk->body_x[0] - (ar_i32)sk->food_x) +
                        ar_abs_i32((ar_i32)sk->body_y[0] - (ar_i32)sk->food_y);
            if (!sk->game_over && (df <= 3 || ((sk->tick >> 2u) & 3u) == 0u)) {
                if (sk->dir == AR_SNAKE_DIR_RIGHT && sk->body_x[0] + 1u < AR_SNAKE_W) {
                    ar_fb_fill(fb, sx + 17, sy + 8, 4, 2, 0xF33Fu);
                    ar_fb_px(fb, sx + 21, sy + 7, 0xF33Fu); ar_fb_px(fb, sx + 21, sy + 10, 0xF33Fu);
                } else if (sk->dir == AR_SNAKE_DIR_LEFT && sk->body_x[0] > 0u) {
                    ar_fb_fill(fb, sx - 3, sy + 8, 4, 2, 0xF33Fu);
                    ar_fb_px(fb, sx - 4, sy + 7, 0xF33Fu); ar_fb_px(fb, sx - 4, sy + 10, 0xF33Fu);
                } else if (sk->dir == AR_SNAKE_DIR_DOWN && sk->body_y[0] + 1u < AR_SNAKE_H) {
                    ar_fb_fill(fb, sx + 8, sy + 17, 2, 4, 0xF33Fu);
                    ar_fb_px(fb, sx + 7, sy + 21, 0xF33Fu); ar_fb_px(fb, sx + 10, sy + 21, 0xF33Fu);
                } else if (sk->dir == AR_SNAKE_DIR_UP && sk->body_y[0] > 0u) {
                    ar_fb_fill(fb, sx + 8, sy - 3, 2, 4, 0xF33Fu);
                    ar_fb_px(fb, sx + 7, sy - 4, 0xF33Fu); ar_fb_px(fb, sx + 10, sy - 4, 0xF33Fu);
                }
            }
            ar_fb_bevel(fb, sx + 1, sy + 1, 16, 16, sk->eat_flash_ticks ? 0x6FFFu : 0x2FFFu,
                        AR_PAIR16(0xCFFFu, 0x087Fu), 2);
            static const ar_u8 k_eye[4][6] = {
                { 10, 3, 10, 11, 2, 1 }, /* RIGHT */
                {  3, 10, 11, 10, 1, 2 }, /* DOWN */
                {  3, 3,  3, 11, 0, 1 }, /* LEFT */
                {  3, 3, 11,  3, 1, 0 }, /* UP */
            };
            const ar_u8 *ep = k_eye[sk->dir & 3u];
            ar_fb_fill(fb, sx + ep[0], sy + ep[1], 4, 4, 0xFFFFu);
            ar_fb_fill(fb, sx + ep[2], sy + ep[3], 4, 4, 0xFFFFu);
            ar_fb_fill(fb, sx + ep[0] + ep[4], sy + ep[1] + ep[5], 2, 2, 0x000Fu);
            ar_fb_fill(fb, sx + ep[2] + ep[4], sy + ep[3] + ep[5], 2, 2, 0x000Fu);
        } else if (idx == (ar_u32)(sk->len - 1u)) {
            ar_fb_bevel(fb, sx + 3, sy + 3, 12, 12, 0x198Fu, AR_PAIR16(0x3BDFu, 0x054Fu), 2);
        } else {
            ar_u32 gold_wave = (sk->eat_flash_ticks > 0u && (((idx + sk->tick) & 3u) == 0u)) ? 1u : 0u;
            ar_u16 sc_core = gold_wave ? 0xFE5Fu : (((idx & 1u) == 0u) ? 0x1DCFu : 0x1A9Fu);
            ar_fb_bevel(fb, sx + 1, sy + 1, 16, 16, sc_core, 0u, 2);
            ar_fb_fill(fb, sx + 7, sy + 7, 4, 4, gold_wave ? 0xFFFFu : ar_bright_px16(sc_core, 4u));
        }
    }

    ar_fb_sparks(fb, sk->sparks, gx, gy, gw, gh, 0u);

    ar_fb_text(fb, fx + 32, fy + 8, "CINEMA SNAKE", 0x4FFFu, 2u);
    if (sk->bonus_active) {
        ar_fb_text(fb, fx + 312, fy + 8, "GOLD REEL", 0xFE5Fu, 2u);
        ar_i32 bw_fill = (ar_i32)(((ar_u32)sk->bonus_ticks * 160u) / 150u);
        if (bw_fill > 160) bw_fill = 160;
        ar_fb_bevel(fb, fx + 444, fy + 9, 164, 12, 0x111Fu, AR_PAIR16(0x778Fu, 0x222Fu), 1);
        if (bw_fill > 0) ar_fb_fill(fb, fx + 446, fy + 11, bw_fill, 8, 0xFE4Fu);
    } else {
        ar_fb_text(fb, fx + 236, fy + 8, "SWIPE/DPAD * DISP:CRT * MENU:EXIT", 0x7A9Fu, 2u);
    }

    ar_fb_banner(fb, fx + 320, gy + 8, sk->msg_code, sk->msg_ticks);
    ar_fb_edge_flash(fb, fx, fy, 416, sk->pain_ticks, sk->bonus_flash_ticks);
    if (sk->game_over) ar_fb_gameover(fb, fx, fy, sk->score, sk->high_score);
    ar_snake_draw_stbar(sk, fb, fx, fy + 416);
}

/* =========================================================================
 * 8. Mode 5: "Lens Breakout" — DOOM-Grade Metallic Aperture Brick Breaker
 * ========================================================================= */
static inline ar_i32 ar_brk_cur_pad_w(const ar_breakout_state_t *bk) {
    return (bk->wide_ticks > 0u) ? (AR_BRK_PAD_W + 28) : AR_BRK_PAD_W;
}

AR_NOINLINE
static void ar_brk_reset_bricks(ar_breakout_state_t *bk) {
    ar_u32 armor_rows = (bk->stage >= 2u) ? 2u : 1u;
    for (ar_u32 r = 0u; r < AR_BRK_ROWS; r++) {
        ar_u8 hp = (r < armor_rows) ? 2u : 1u;
        for (ar_u32 c = 0u; c < AR_BRK_COLS; c++) {
            bk->bricks[r * AR_BRK_COLS + c] = hp;
        }
    }
    bk->bricks_left         = AR_BRK_TOTAL;
    bk->bricks_broken_stage = 0u;
}

AR_NOINLINE
static void ar_brk_serve_ball(ar_breakout_state_t *bk) {
    ar_i32 spd_boost = (ar_i32)((bk->stage > 1u ? (bk->stage - 1u) : 0u) * 80u);
    if (spd_boost > 320) spd_boost = 320;
    ar_i32 cur_w = ar_brk_cur_pad_w(bk);
    bk->ball_x_q8  = (bk->pad_x + (cur_w / 2)) << 8;
    bk->ball_y_q8  = (AR_BRK_PAD_Y - AR_BRK_BALL_R - 2) << 8;
    bk->ball_dx_q8 = ((bk->tick & 1u) ? 768 : -768) + ((bk->tick & 1u) ? spd_boost : -spd_boost);
    bk->ball_dy_q8 = -(1024 + spd_boost);
    bk->serve_wait = 18u;
    bk->combo      = 0u;
    for (ar_u32 i = 0u; i < 4u; i++) {
        bk->trail_x[i] = (ar_i16)(bk->ball_x_q8 >> 8);
        bk->trail_y[i] = (ar_i16)(bk->ball_y_q8 >> 8);
    }
}

AR_NOINLINE
static void ar_brk_reset_game(ar_breakout_state_t *bk) {
    bk->pad_x            = (AR_BRK_FIELD_W - AR_BRK_PAD_W) / 2;
    bk->score            = 0u;
    bk->lives            = 3u;
    bk->stage            = 1u;
    bk->game_over        = 0u;
    bk->over_lock        = 0u;
    bk->wide_ticks       = 0u;
    bk->pad_flash_ticks  = 0u;
    bk->wall_flash_ticks = 0u;
    bk->wall_flash_mask  = 0u;
    bk->pain_ticks       = 0u;
    bk->bonus_ticks      = 0u;
    bk->msg_code         = AR_BANNER_NONE;
    bk->msg_ticks        = 0u;
    for (ar_u32 i = 0u; i < AR_BRK_MAX_PUPS; i++) bk->pups[i].active = 0u;
    for (ar_u32 i = 0u; i < AR_MAX_SPARKS; i++)   bk->sparks[i].life = 0u;
    ar_brk_reset_bricks(bk);
    ar_brk_serve_ball(bk);
}

AR_NOINLINE
static void ar_brk_init(ar_breakout_state_t *bk) {
    ar_u32 prev_hi   = bk->high_score;
    ar_u32 keep_mute = bk->sfx_muted;
    ar_u8 *p = (ar_u8 *)bk;
    for (ar_u32 i = 0u; i < (ar_u32)sizeof(*bk); i++) p[i] = 0u;
    bk->high_score = prev_hi;
    bk->sfx_muted  = keep_mute;
    bk->crt_grid   = 1u;
    bk->rng        = 0xB8E4A7C2u;
    ar_brk_reset_game(bk);
}

static const ar_u16 k_ar_brk_row_col[AR_BRK_ROWS] = {
    0xF34Fu, 0xFA2Fu, 0xFD3Fu, 0x2E8Fu, 0x3BFFu, 0x76FFu,
};

AR_NOINLINE
static void ar_brk_step(ar_breakout_state_t *bk, const arcade_input_t *inp) {
    bk->tick++;
    bk->sfx_pending = AR_SFX_NONE;

    if (bk->wide_ticks > 0u)       bk->wide_ticks--;
    if (bk->pad_flash_ticks > 0u)  bk->pad_flash_ticks--;
    if (bk->wall_flash_ticks > 0u) {
        bk->wall_flash_ticks--;
        if (bk->wall_flash_ticks == 0u) bk->wall_flash_mask = 0u;
    }
    if (bk->pain_ticks > 0u)       bk->pain_ticks--;
    if (bk->bonus_ticks > 0u)      bk->bonus_ticks--;
    if (bk->msg_ticks > 0u)        bk->msg_ticks--;
    ar_sparks_step(bk->sparks, 2);

    ar_u32 tap_mute  = (inp->touch_tap && inp->touch_x >= 510 && inp->touch_y >= 416) ? 1u : 0u;
    ar_u32 tap_serve = ((inp->touch_tap && !tap_mute) || inp->touch2_tap) ? 1u : 0u;

    if ((inp->pressed & AR_BTN_MUTE) != 0u || tap_mute) {
        bk->sfx_muted ^= 1u;
        bk->msg_code  = (ar_u8)(bk->sfx_muted ? AR_BANNER_SFX_MUTE : AR_BANNER_SFX_ON);
        bk->msg_ticks = 45u;
    }
    if ((inp->pressed & AR_BTN_MAP) != 0u) {
        bk->crt_grid ^= 1u;
        ar_queue_sfx_u32(&bk->sfx_pending, AR_SFX_DOOR);
    }

    if (bk->game_over) {
        if (bk->over_lock > 0u) { bk->over_lock--; return; }
        if ((inp->pressed & (AR_BTN_ACTION | AR_BTN_LEFT | AR_BTN_RIGHT)) != 0u || tap_serve) {
            ar_brk_reset_game(bk);
            ar_queue_sfx_u32(&bk->sfx_pending, AR_SFX_DOOR);
        }
        return;
    }

    ar_i32 cur_w = ar_brk_cur_pad_w(bk);
    if (inp->touch_down && inp->touch_y < 416) {
        bk->pad_x = ((ar_i32)inp->touch_x - 20) - (cur_w / 2);
    } else {
        ar_i32 move = 0;
        if (inp->held & AR_BTN_LEFT)  move -= 10;
        if (inp->held & AR_BTN_RIGHT) move += 10;
        if (inp->wheel_step != 0)     move += inp->wheel_step * 22;
        bk->pad_x += move;
    }
    if (bk->pad_x < 4) bk->pad_x = 4;
    if (bk->pad_x > AR_BRK_FIELD_W - cur_w - 4) bk->pad_x = AR_BRK_FIELD_W - cur_w - 4;

    for (ar_u32 i = 0u; i < AR_BRK_MAX_PUPS; i++) {
        ar_brk_pup_t *pu = &bk->pups[i];
        if (!pu->active) continue;
        pu->y_q4 = (ar_i16)(pu->y_q4 + 44);
        ar_i32 px = (ar_i32)pu->x_q4 >> 4;
        ar_i32 py = (ar_i32)pu->y_q4 >> 4;
        if (py + 6 >= AR_BRK_PAD_Y && py - 6 <= AR_BRK_PAD_Y + AR_BRK_PAD_H &&
            px + 12 >= bk->pad_x && px - 12 <= bk->pad_x + cur_w) {
            pu->active      = 0u;
            bk->bonus_ticks = 8u;
            ar_u32 pcols = AR_PAIR16(0xFF7Fu, 0xFA2Fu);
            if (pu->kind == AR_BRK_PUP_WIDE) {
                bk->wide_ticks = 320u;
                bk->msg_code   = AR_BANNER_WIDE_PAD;
                pcols          = AR_PAIR16(0x4FFFu, 0xFFFFu);
            } else if (pu->kind == AR_BRK_PUP_LIFE && bk->lives < 5u) {
                bk->lives++;
                bk->msg_code   = AR_BANNER_EXTRA_LIFE;
                pcols          = AR_PAIR16(0x4F7Fu, 0xFFFFu);
            } else {
                bk->score     += 100u;
                if (bk->score > bk->high_score) bk->high_score = bk->score;
                bk->msg_code   = AR_BANNER_BONUS_100;
            }
            ar_sparks_spawn(bk->sparks, &bk->rng, px, AR_BRK_PAD_Y, 10u, pcols);
            bk->msg_ticks = 45u;
            ar_queue_sfx_u32(&bk->sfx_pending, AR_SFX_KILL);
        } else if (py > AR_BRK_FIELD_H + 10) {
            pu->active = 0u;
        }
    }

    if (bk->serve_wait > 0u) {
        bk->ball_x_q8 = (bk->pad_x + (cur_w / 2)) << 8;
        bk->ball_y_q8 = (AR_BRK_PAD_Y - AR_BRK_BALL_R - 2) << 8;
        if ((inp->pressed & AR_BTN_ACTION) != 0u || tap_serve) {
            bk->serve_wait = 0u;
            ar_queue_sfx_u32(&bk->sfx_pending, AR_SFX_SHOT);
        } else {
            bk->serve_wait--;
        }
        return;
    }

    bk->trail_x[bk->trail_idx & 3u] = (ar_i16)(bk->ball_x_q8 >> 8);
    bk->trail_y[bk->trail_idx & 3u] = (ar_i16)(bk->ball_y_q8 >> 8);
    bk->trail_idx = (ar_u8)((bk->trail_idx + 1u) & 3u);

    for (ar_u32 sub = 0u; sub < 2u; sub++) {
        ar_i32 prev_x = bk->ball_x_q8 >> 8;
        ar_i32 prev_y = bk->ball_y_q8 >> 8;
        bk->ball_x_q8 += bk->ball_dx_q8 >> 1;
        bk->ball_y_q8 += bk->ball_dy_q8 >> 1;

        ar_i32 bx = bk->ball_x_q8 >> 8;
        ar_i32 by = bk->ball_y_q8 >> 8;
        ar_u8 wmask = 0u;

        if (bx < AR_BRK_BALL_R) {
            bk->ball_x_q8 = AR_BRK_BALL_R << 8;
            if (bk->ball_dx_q8 < 0) bk->ball_dx_q8 = -bk->ball_dx_q8;
            bx = AR_BRK_BALL_R;
            wmask |= 1u;
        } else if (bx > AR_BRK_FIELD_W - AR_BRK_BALL_R) {
            bk->ball_x_q8 = (AR_BRK_FIELD_W - AR_BRK_BALL_R) << 8;
            if (bk->ball_dx_q8 > 0) bk->ball_dx_q8 = -bk->ball_dx_q8;
            bx = AR_BRK_FIELD_W - AR_BRK_BALL_R;
            wmask |= 2u;
        }
        if (by < AR_BRK_BALL_R) {
            bk->ball_y_q8 = AR_BRK_BALL_R << 8;
            if (bk->ball_dy_q8 < 0) bk->ball_dy_q8 = -bk->ball_dy_q8;
            by = AR_BRK_BALL_R;
            wmask |= 4u;
        }
        if (wmask) {
            bk->wall_flash_ticks = 5u;
            bk->wall_flash_mask |= wmask;
            ar_sparks_spawn(bk->sparks, &bk->rng, bx, by, 4u, AR_PAIR16(0x5FFFu, 0xFFFFu));
        }

        if (bk->ball_dy_q8 > 0 &&
            by + AR_BRK_BALL_R >= AR_BRK_PAD_Y &&
            by - AR_BRK_BALL_R <= AR_BRK_PAD_Y + AR_BRK_PAD_H &&
            bx + AR_BRK_BALL_R >= bk->pad_x &&
            bx - AR_BRK_BALL_R <= bk->pad_x + cur_w) {
            bk->ball_y_q8 = (AR_BRK_PAD_Y - AR_BRK_BALL_R) << 8;
            ar_i32 rel = bx - (bk->pad_x + (cur_w / 2));
            ar_i32 new_dx = rel * 28;
            if (new_dx > 1344)  new_dx = 1344;
            if (new_dx < -1344) new_dx = -1344;
            if (new_dx > -220 && new_dx < 220) new_dx = (new_dx < 0) ? -256 : 256;
            bk->ball_dx_q8      = new_dx;
            bk->ball_dy_q8      = -ar_abs_i32(bk->ball_dy_q8);
            bk->combo           = 0u;
            bk->pad_flash_ticks = 8u;
            ar_sparks_spawn(bk->sparks, &bk->rng, bx, AR_BRK_PAD_Y, 6u, AR_PAIR16(0x4FFFu, 0xFFFFu));
            ar_queue_sfx_u32(&bk->sfx_pending, AR_SFX_DOOR);
        }

        if (by - AR_BRK_BALL_R < 28 + (ar_i32)(AR_BRK_ROWS * 20u) && by + AR_BRK_BALL_R >= 28) {
            for (ar_u32 r = 0u; r < AR_BRK_ROWS; r++) {
                ar_i32 ry0 = 28 + (ar_i32)(r * 20u);
                ar_i32 ry1 = ry0 + 16;
                if (by + AR_BRK_BALL_R < ry0 || by - AR_BRK_BALL_R > ry1) continue;
                for (ar_u32 c = 0u; c < AR_BRK_COLS; c++) {
                    ar_u32 idx = r * AR_BRK_COLS + c;
                    if (!bk->bricks[idx]) continue;
                    ar_i32 rx0 = 10 + (ar_i32)(c * 58u);
                    ar_i32 rx1 = rx0 + 54;
                    if (bx + AR_BRK_BALL_R >= rx0 && bx - AR_BRK_BALL_R <= rx1) {
                        ar_i32 b_cx = rx0 + 27;
                        ar_i32 b_cy = ry0 + 8;
                        ar_u32 hit_horiz = 0u;
                        if (prev_y + AR_BRK_BALL_R < ry0 || prev_y - AR_BRK_BALL_R > ry1) {
                            bk->ball_dy_q8 = -bk->ball_dy_q8;
                        } else if (prev_x + AR_BRK_BALL_R < rx0 || prev_x - AR_BRK_BALL_R > rx1) {
                            bk->ball_dx_q8 = -bk->ball_dx_q8;
                            hit_horiz = 1u;
                        } else {
                            bk->ball_dy_q8 = -bk->ball_dy_q8;
                        }

                        if (bk->bricks[idx] > 1u) {
                            bk->bricks[idx]--;
                            bk->score += 20u;
                            if (bk->score > bk->high_score) bk->high_score = bk->score;
                            if (hit_horiz) {
                                bk->ball_x_q8 = ((bk->ball_dx_q8 > 0) ? (rx1 + AR_BRK_BALL_R + 1)
                                                                      : (rx0 - AR_BRK_BALL_R - 1)) << 8;
                            } else {
                                bk->ball_y_q8 = ((bk->ball_dy_q8 > 0) ? (ry1 + AR_BRK_BALL_R + 1)
                                                                      : (ry0 - AR_BRK_BALL_R - 1)) << 8;
                            }
                            ar_sparks_spawn(bk->sparks, &bk->rng, b_cx, b_cy, 8u, AR_PAIR16(0xEEFFu, 0xFE5Fu));
                            if (bk->msg_ticks < 10u) {
                                bk->msg_code  = AR_BANNER_ARMOR_CRACK;
                                bk->msg_ticks = 30u;
                            }
                            ar_queue_sfx_u32(&bk->sfx_pending, AR_SFX_DOOR);
                            return;
                        }

                        bk->bricks[idx] = 0u;
                        bk->combo++;
                        bk->bricks_broken_stage++;
                        ar_u32 c_bonus = (bk->combo > 1u) ? (((bk->combo > 5u) ? 4u : (bk->combo - 1u)) * 5u) : 0u;
                        bk->score += (AR_BRK_ROWS - r) * 10u + c_bonus;
                        if (bk->score > bk->high_score) bk->high_score = bk->score;
                        if (bk->bricks_left > 0u) bk->bricks_left--;

                        ar_sparks_spawn(bk->sparks, &bk->rng, b_cx, b_cy, 10u,
                                        AR_PAIR16(k_ar_brk_row_col[r], 0xFFFFu));

                        if ((bk->bricks_broken_stage % 12u) == 0u) {
                            ar_i32 ady = ar_abs_i32(bk->ball_dy_q8);
                            if (ady < 1480) {
                                ady += 72;
                                bk->ball_dy_q8 = (bk->ball_dy_q8 < 0) ? -ady : ady;
                                bk->msg_code   = AR_BANNER_SPEED_UP;
                                bk->msg_ticks  = 38u;
                            }
                        } else if (bk->combo >= 2u) {
                            bk->msg_code  = (ar_u8)((bk->combo >= 4u) ? AR_BANNER_COMBO_4X
                                          : ((bk->combo == 3u) ? AR_BANNER_COMBO_3X : AR_BANNER_COMBO_2X));
                            bk->msg_ticks = 34u;
                        }

                        if (bk->bricks_left > 0u && (ar_xorshift32(&bk->rng) % 6u) == 0u) {
                            for (ar_u32 pi = 0u; pi < AR_BRK_MAX_PUPS; pi++) {
                                if (!bk->pups[pi].active) {
                                    ar_u32 pr = ar_xorshift32(&bk->rng) % 5u;
                                    bk->pups[pi].x_q4   = (ar_i16)(b_cx << 4);
                                    bk->pups[pi].y_q4   = (ar_i16)(b_cy << 4);
                                    bk->pups[pi].kind   = (pr == 0u && bk->lives < 3u) ? AR_BRK_PUP_LIFE
                                                        : ((pr <= 2u) ? AR_BRK_PUP_WIDE : AR_BRK_PUP_BONUS);
                                    bk->pups[pi].active = 1u;
                                    break;
                                }
                            }
                        }

                        if (bk->bricks_left == 0u) {
                            bk->stage++;
                            bk->score       += 200u;
                            if (bk->score > bk->high_score) bk->high_score = bk->score;
                            bk->bonus_ticks  = 12u;
                            bk->msg_code     = AR_BANNER_STAGE_CLEAR;
                            bk->msg_ticks    = 60u;
                            for (ar_u32 pi = 0u; pi < AR_BRK_MAX_PUPS; pi++) bk->pups[pi].active = 0u;
                            ar_sparks_spawn(bk->sparks, &bk->rng, 300, 140, 16u, AR_PAIR16(0xFF8Fu, 0x4FFFu));
                            ar_queue_sfx_u32(&bk->sfx_pending, AR_SFX_KILL);
                            ar_brk_reset_bricks(bk);
                            ar_brk_serve_ball(bk);
                            return;
                        }
                        ar_queue_sfx_u32(&bk->sfx_pending, (bk->combo >= 4u) ? AR_SFX_KILL : AR_SFX_PICKUP);
                        goto brk_hit_done;
                    }
                }
            }
        }
brk_hit_done:
        if (by > AR_BRK_FIELD_H + AR_BRK_BALL_R) {
            bk->pain_ticks = 12u;
            ar_sparks_spawn(bk->sparks, &bk->rng, bx, AR_BRK_FIELD_H - 6, 14u, AR_PAIR16(0xF33Fu, 0xFA2Fu));
            ar_queue_sfx_u32(&bk->sfx_pending, AR_SFX_HURT);
            if (bk->lives > 1u) {
                bk->lives--;
                bk->wide_ticks = 0u;
                ar_brk_serve_ball(bk);
            } else {
                bk->lives     = 0u;
                bk->game_over = 1u;
                bk->over_lock = 10u;
            }
            return;
        }
    }
}

/* Live Reactive G-Master Lens Aperture Diaphragm Emblem inside Center 80x64 STBAR Bay! */
AR_NOINLINE
static void ar_brk_draw_emblem(const ar_breakout_state_t *bk, const ar_fb_t *fb, ar_i32 bx, ar_i32 by) {
    ar_fb_fill(fb, bx, by, 72, 56, 0x012Fu);
    ar_i32 cx = bx + 36;
    ar_i32 cy = by + 28;
    ar_u16 ring_c = (bk->pain_ticks > 0u || bk->game_over) ? 0xF32Fu
                  : ((bk->combo >= 3u) ? 0xFD3Fu
                  : ((bk->pad_flash_ticks > 0u) ? 0x8FFFu : 0x3BFFu));
    ar_u16 glass  = (bk->pain_ticks > 0u || bk->game_over) ? 0x711Fu
                  : ((bk->combo >= 3u) ? 0xA61Fu : 0x158Fu);
    ar_i32 iris_r2 = (bk->pad_flash_ticks > 0u) ? 81 : ((bk->combo >= 3u) ? 144 : 100);

    for (ar_i32 dy = -23; dy <= 23; dy++) {
        for (ar_i32 dx = -23; dx <= 23; dx++) {
            ar_i32 d2 = dx * dx + dy * dy;
            if (d2 > 529) continue;
            ar_u16 c;
            if (d2 > 420)      c = (((dx + dy) & 3) == 0) ? 0x9ABFu : 0x456Fu;
            else if (d2 > 340) c = ring_c;
            else if (d2 > iris_r2) c = ((((dx * 2 + dy) ^ (dx - dy * 2)) & 7) < 2) ? 0x334Fu : 0x223Fu;
            else if (dx >= -5 && dx <= -1 && dy >= -5 && dy <= -1) c = 0xEEFFu;
            else c = (d2 < 25) ? ar_bright_px16(glass, 4u) : glass;
            ar_fb_px(fb, cx + dx, cy + dy, c);
        }
    }
}

AR_NOINLINE
static void ar_brk_draw_stbar(const ar_breakout_state_t *bk, const ar_fb_t *fb, ar_i32 fx, ar_i32 sy) {
    ar_fb_stbar_chassis(fb, fx, sy, 0x3DFFu);

    ar_fb_num(fb, fx + 120, sy + 12, bk->score, AR_NUM_CYAN);
    ar_fb_text(fb, fx + 34, sy + 40, "SCORE", 0xDC8Fu, 2u);

    ar_fb_num(fb, fx + 264, sy + 12, bk->high_score, AR_NUM_GOLD);
    ar_fb_text(fb, fx + 158, sy + 40, "HI-SCORE", 0xDC8Fu, 2u);

    ar_brk_draw_emblem(bk, fb, fx + 284, sy + 4);

    for (ar_u32 l = 0u; l < 5u; l++) {
        ar_i32 lx = fx + 382 + (ar_i32)(l * 22u);
        if (l < bk->lives) {
            ar_fb_bevel(fb, lx, sy + 16, 16, 16, 0x4FFFu, AR_PAIR16(0xFFFFu, 0x17AFu), 2);
            ar_fb_fill(fb, lx + 4, sy + 20, 4, 4, 0xFFFFu);
        } else {
            ar_fb_bevel(fb, lx, sy + 16, 16, 16, 0x223Fu, AR_PAIR16(0x334Fu, 0x112Fu), 1);
        }
    }
    ar_fb_text(fb, fx + 404, sy + 40, "LIVES", 0xDC8Fu, 2u);

    char buf[20];
    ar_u32 p = ar_fmt_str(buf, 0u, sizeof(buf), "STG:");
    (void)ar_fmt_u32(buf, p, sizeof(buf), bk->stage);
    ar_fb_text(fb, fx + 524, sy + 9, buf, 0xFE4Fu, 2u);

    if (bk->wide_ticks > 0u) {
        ar_fb_text(fb, fx + 524, sy + 24, "WIDE:ON", 0x4FFFu, 2u);
    } else {
        p = ar_fmt_str(buf, 0u, sizeof(buf), "CMB:");
        p = ar_fmt_u32(buf, p, sizeof(buf), bk->combo ? bk->combo : 1u);
        (void)ar_fmt_str(buf, p, sizeof(buf), "X");
        ar_fb_text(fb, fx + 524, sy + 24, buf, (bk->combo >= 3u) ? 0xFD3Fu : 0xAABFu, 2u);
    }
    ar_fb_text(fb, fx + 524, sy + 39, bk->sfx_muted ? "SFX:OFF" : "SFX:ON",
               bk->sfx_muted ? 0x889Fu : 0x4F7Fu, 2u);
}

AR_NOINLINE
static void ar_brk_render(const ar_breakout_state_t *bk, const ar_fb_t *fb) {
    ar_i32 fx = (fb->bw >= 640u) ? (ar_i32)((fb->bw - 640u) >> 1u) : 0;
    ar_i32 fy = (fb->bh >= 480u) ? (ar_i32)((fb->bh - 480u) >> 1u) : 0;
    ar_fb_fill(fb, 0, 0, (ar_i32)fb->bw, (ar_i32)fb->bh, 0x012Fu);

    ar_i32 ax = fx + 20;
    ar_i32 ay = fy + 28;

    ar_fb_fill(fb, ax - 4, ay - 4, AR_BRK_FIELD_W + 8, 4,
               (bk->wall_flash_ticks && (bk->wall_flash_mask & 4u)) ? 0x9FFFu : 0x49DFu);
    ar_fb_fill(fb, ax - 4, ay,     4, AR_BRK_FIELD_H + 4,
               (bk->wall_flash_ticks && (bk->wall_flash_mask & 1u)) ? 0x9FFFu : 0x49DFu);
    ar_fb_fill(fb, ax + AR_BRK_FIELD_W, ay, 4, AR_BRK_FIELD_H + 4,
               (bk->wall_flash_ticks && (bk->wall_flash_mask & 2u)) ? 0x9FFFu : 0x49DFu);
    ar_fb_fill(fb, ax - 4, ay + AR_BRK_FIELD_H, AR_BRK_FIELD_W + 8, 4, 0x224Fu);

    ar_fb_fill(fb, ax, ay,       AR_BRK_FIELD_W, 140, 0x001Fu);
    ar_fb_fill(fb, ax, ay + 140, AR_BRK_FIELD_W, 130, 0x002Fu);
    ar_fb_fill(fb, ax, ay + 270, AR_BRK_FIELD_W, 110, 0x013Fu);
    if (bk->crt_grid) {
        for (ar_i32 gy = 24; gy < AR_BRK_FIELD_H; gy += 28) {
            ar_fb_fill(fb, ax, ay + gy, AR_BRK_FIELD_W, 1, (gy > 260) ? 0x125Fu : 0x114Fu);
        }
        for (ar_i32 gx = 60; gx < AR_BRK_FIELD_W; gx += 60) {
            ar_fb_fill(fb, ax + gx, ay, 1, AR_BRK_FIELD_H, 0x113Fu);
        }
    }

    ar_u32 armor_rows = (bk->stage >= 2u) ? 2u : 1u;
    for (ar_u32 r = 0u; r < AR_BRK_ROWS; r++) {
        ar_u16 bc  = k_ar_brk_row_col[(r + bk->stage - 1u) % AR_BRK_ROWS];
        ar_u16 bhi = ar_bright_px16(bc, 5u);
        for (ar_u32 c = 0u; c < AR_BRK_COLS; c++) {
            ar_u8 hp = bk->bricks[r * AR_BRK_COLS + c];
            if (hp == 0u) continue;
            ar_i32 bx = ax + 10 + (ar_i32)(c * 58u);
            ar_i32 by = ay + 28 + (ar_i32)(r * 20u);
            if (hp >= 2u) {
                ar_fb_bevel(fb, bx, by, 54, 16, 0x9ABFu, AR_PAIR16(0xEEFFu, 0x446Fu), 2);
                ar_fb_fill(fb, bx + 4,  by + 4,  46, 2, 0xDDEFu);
                ar_fb_fill(fb, bx + 4,  by + 10,  4, 3, 0x223Fu);
                ar_fb_fill(fb, bx + 46, by + 10,  4, 3, 0x223Fu);
                ar_fb_fill(fb, bx + 22, by + 6,  10, 4, 0xFE4Fu);
            } else {
                ar_fb_bevel(fb, bx, by, 54, 16, bc, 0u, 2);
                ar_fb_fill(fb, bx + 5, by + 3, 44, 2, bhi);
                if (r < armor_rows) {
                    ar_fb_fill(fb, bx + 16, by + 2, 2, 7, 0x112Fu);
                    ar_fb_fill(fb, bx + 18, by + 7, 6, 2, 0x112Fu);
                    ar_fb_fill(fb, bx + 36, by + 4, 2, 9, 0x112Fu);
                }
            }
        }
    }

    for (ar_u32 i = 0u; i < AR_BRK_MAX_PUPS; i++) {
        const ar_brk_pup_t *pu = &bk->pups[i];
        if (!pu->active) continue;
        ar_i32 px = ax + ((ar_i32)pu->x_q4 >> 4) - 12;
        ar_i32 py = ay + ((ar_i32)pu->y_q4 >> 4) - 6;
        ar_u16 pc = (pu->kind == AR_BRK_PUP_WIDE) ? 0x3BFFu : ((pu->kind == AR_BRK_PUP_LIFE) ? 0x2E7Fu : 0xFD3Fu);
        ar_fb_bevel(fb, px, py, 24, 12, pc, 0u, 2);
        ar_fb_glyph(fb, px + 9, py + 2,
                    ar_font_index((pu->kind == AR_BRK_PUP_WIDE) ? 'W' : ((pu->kind == AR_BRK_PUP_LIFE) ? '#' : '+')),
                    0xFFFFu, 1u, 0u);
    }

    {
        ar_i32 cur_w = ar_brk_cur_pad_w(bk);
        ar_i32 px = ax + bk->pad_x;
        ar_i32 py = ay + AR_BRK_PAD_Y;
        ar_u16 p_led = (bk->wide_ticks > 0u) ? 0xFE5Fu : ((bk->pad_flash_ticks > 0u) ? 0xFFFFu : 0x3DFFu);
        ar_fb_bevel(fb, px, py, cur_w, AR_BRK_PAD_H, (bk->pad_flash_ticks > 0u) ? 0xCCEFu : 0x89AFu,
                    AR_PAIR16(0xEEFFu, 0x334Fu), 2);
        ar_i32 mid_w = cur_w / 3;
        ar_i32 mid_x = px + (cur_w - mid_w) / 2;
        ar_fb_fill(fb, mid_x, py + 2, mid_w, AR_BRK_PAD_H - 4, p_led);
        for (ar_i32 k = 6; k < cur_w - 6; k += 8) {
            if (px + k >= mid_x - 2 && px + k <= mid_x + mid_w + 2) continue;
            ar_fb_fill(fb, px + k, py + 3, 2, AR_BRK_PAD_H - 6, 0x223Fu);
        }
    }

    {
        ar_u16 tr_base = (bk->combo >= 3u) ? 0xFA2Fu : 0x3BFFu;
        for (ar_u32 i = 0u; i < 4u; i++) {
            ar_u32 ti = (bk->trail_idx + i) & 3u;
            ar_i32 tr = 2 + (ar_i32)(i >> 1u);
            ar_fb_fill(fb, ax + (ar_i32)bk->trail_x[ti] - tr, ay + (ar_i32)bk->trail_y[ti] - tr,
                       tr * 2 + 1, tr * 2 + 1, ar_shade_px16(tr_base, 4u + i * 3u));
        }
        ar_i32 ballx = ax + (bk->ball_x_q8 >> 8);
        ar_i32 bally = ay + (bk->ball_y_q8 >> 8);
        ar_u16 b_rim = (bk->combo >= 3u) ? 0xFE4Fu : 0x6FFFu;
        ar_fb_fill(fb, ballx - 4, bally - 5, 9, 11, b_rim);
        ar_fb_fill(fb, ballx - 5, bally - 4, 11, 9, b_rim);
        ar_fb_fill(fb, ballx - 3, bally - 3, 7, 7, 0xEEFFu);
        ar_fb_fill(fb, ballx - 2, bally - 2, 3, 3, 0xFFFFu);
    }

    ar_fb_sparks(fb, bk->sparks, ax, ay, AR_BRK_FIELD_W, AR_BRK_FIELD_H, 0u);
    ar_fb_text(fb, fx + 20,  fy + 6, "LENS BREAKOUT", 0x4FFFu, 2u);
    ar_fb_text(fb, fx + 212, fy + 6, "DRAG/WHEEL * TAP:SERVE * MENU:EXIT", 0x7A9Fu, 2u);
    ar_fb_banner(fb, fx + 320, ay + 4, bk->msg_code, bk->msg_ticks);
    ar_fb_edge_flash(fb, fx, fy, 416, bk->pain_ticks, bk->bonus_ticks);
    if (bk->game_over) ar_fb_gameover(fb, fx, fy, bk->score, bk->high_score);
    ar_brk_draw_stbar(bk, fb, fx, fy + 416);
}

/* =========================================================================
 * 9. Unified Mode Dispatch & Clean 2-Frame Exit Wipe Engine
 * ========================================================================= */
AR_NOINLINE
static void arcade_scratch_init_mode(arcade_scratch_t *sc, ar_u32 mode) {
    if (!sc) return;
    sc->active_mode      = mode;
    sc->initialized_mode = mode;
    sc->wipe_frames_left = 0u;
    if      (mode == ARCADE_MODE_DOOM3D)     ar_doom_init(&sc->doom);
    else if (mode == ARCADE_MODE_RAIN_BLACK || mode == ARCADE_MODE_RAIN_LIVE) ar_rain_init(&sc->rain);
    else if (mode == ARCADE_MODE_SNAKE)      ar_snake_init(&sc->snake);
    else if (mode == ARCADE_MODE_BREAKOUT)   ar_brk_init(&sc->brk);
}

static inline void arcade_scratch_step(arcade_scratch_t *sc, ar_u32 mode, const arcade_input_t *inp) {
    if (!sc || !inp || mode == ARCADE_MODE_OFF || mode >= ARCADE_NROWS) return;
    if (sc->initialized_mode != mode) {
        arcade_scratch_init_mode(sc, mode);
    }
    sc->total_ticks++;
    if      (mode == ARCADE_MODE_DOOM3D)     ar_doom_step(&sc->doom, inp);
    else if (mode == ARCADE_MODE_RAIN_BLACK || mode == ARCADE_MODE_RAIN_LIVE) ar_rain_step(&sc->rain, inp);
    else if (mode == ARCADE_MODE_SNAKE)      ar_snake_step(&sc->snake, inp);
    else if (mode == ARCADE_MODE_BREAKOUT)   ar_brk_step(&sc->brk, inp);
}

AR_NOINLINE
static ar_u32 arcade_scratch_render(arcade_scratch_t *sc, ar_u32 mode,
                                    void *dst, ar_u32 bw, ar_u32 bh, ar_u32 rowpx, ar_u32 fmt) {
    if (!sc || !dst || bw < 320u || bh < 240u || rowpx < bw || (fmt != 1u && fmt != 2u)) return 0u;
    ar_fb_t fb = { dst, bw, bh, rowpx, fmt };
    if (sc->wipe_frames_left > 0u) {
        ar_fb_fill(&fb, 0, 0, (ar_i32)bw, (ar_i32)bh, 0x0000u);
        sc->wipe_frames_left--;
        return 1u;
    }
    if (mode == ARCADE_MODE_OFF || mode >= ARCADE_NROWS) return 0u;
    if (sc->initialized_mode != mode) arcade_scratch_init_mode(sc, mode);

    if      (mode == ARCADE_MODE_DOOM3D)     ar_doom_render(&sc->doom, &fb);
    else if (mode == ARCADE_MODE_RAIN_BLACK) ar_rain_render(&sc->rain, &fb, 0u);
    else if (mode == ARCADE_MODE_RAIN_LIVE)  ar_rain_render(&sc->rain, &fb, 1u);
    else if (mode == ARCADE_MODE_SNAKE)      ar_snake_render(&sc->snake, &fb);
    else if (mode == ARCADE_MODE_BREAKOUT)   ar_brk_render(&sc->brk, &fb);
    else return 0u;
    return 1u;
}

/* Pure safety auto-exit evaluator (shared identically by target PIC & Host/QEMU tests) */
static inline ar_u32 arcade_eval_auto_exit(ar_u32 phase, ar_u32 mode, ar_u32 shutdown,
                                           ar_u32 sm, ar_u32 rec_active, ar_u32 in_liveview,
                                           const arcade_input_t *inp) {
    if (shutdown != 0u)                   return ARCADE_EXIT_L38_SHUTDOWN;
    if (mode == ARCADE_MODE_OFF)          return ARCADE_EXIT_USER_OFF;
    if (rec_active != 0u)                 return ARCADE_EXIT_REC_START;
    if (sm == 4u)                         return ARCADE_EXIT_PLAYBACK;
    if (inp && (inp->held & AR_BTN_REC))  return ARCADE_EXIT_REC_START;
    if (inp && (inp->held & AR_BTN_PLAY)) return ARCADE_EXIT_PLAYBACK;

    if (phase == ARCADE_PHASE_ACTIVE) {
        if (sm != 2u && sm != 3u)             return ARCADE_EXIT_PLAYBACK;
        if (!in_liveview)                     return ARCADE_EXIT_SCREEN_LEFT;
        if (inp && (inp->held & AR_BTN_MENU)) return ARCADE_EXIT_MENU_KEY;
    }
    return ARCADE_EXIT_NONE;
}

#endif /* ARCADE_OPTIN_CORE_H */
