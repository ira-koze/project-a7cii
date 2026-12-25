/*
 * arcade_optin_core.h — Pure Freestanding Integer Engine for Opt-In Camera Arcade
 *                       (`arcade_optin_c2_v1`, Levels 36/37/38, Strictly Opt-In `--arcade`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Strictly 100% pure integer: 0 floating-point, 0 NEON/SIMD, 0 libc, 0 NVRAM, 0 NAND!
 * All 5 interactive modes + 2-frame clean wipe + 640x480 LCD & 1024x768 EVF bounds safety:
 *   Row 0: "Off"                (0 CPU, 0 drawing)
 *   Row 1: "Mini-DOOM 3D"       (320x200 fixed-point textured DDA raycaster doubled 2x)
 *   Row 2: "Digital Rain"       (Matrix/Fenestra phosphor-green cascade on solid black)
 *   Row 3: "Rain Over LiveView" (Phosphor-green cascade on alpha=0 transparent overlay)
 *   Row 4: "Cinema Snake"       (Neon cinema-clapper Snake on 32x20 bordered grid)
 *   Row 5: "Lens Breakout"      (Aperture-ring brick breaker with wheel/D-pad paddle)
 */
#ifndef ARCADE_OPTIN_CORE_H
#define ARCADE_OPTIN_CORE_H

typedef unsigned char      ar_u8;
typedef unsigned short     ar_u16;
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

/* Normalized Controller Bitmask (Strictly Read-Only from Ver. 2.01 InfraInput) */
#define AR_BTN_UP                (1u << 0)
#define AR_BTN_DOWN              (1u << 1)
#define AR_BTN_LEFT              (1u << 2)
#define AR_BTN_RIGHT             (1u << 3)
#define AR_BTN_ACTION            (1u << 4) /* Center/ENTER or C1/C2/Trash */
#define AR_BTN_MENU              (1u << 5) /* Instant Auto-Exit */
#define AR_BTN_PLAY              (1u << 6) /* Instant Auto-Exit */
#define AR_BTN_REC               (1u << 7) /* Instant Auto-Exit */

typedef struct arcade_input {
    ar_u32 held;       /* AR_BTN_* currently held */
    ar_u32 pressed;    /* AR_BTN_* rising edge this tick */
    ar_i32 wheel_step; /* signed dial ticks (-8..+8): negative=CCW/Left, positive=CW/Right */
} arcade_input_t;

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
static inline ar_u32 arcade_classify_key_event(ar_u32 key_id, ar_i32 status,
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
        case LOG_KEY_TACT_CUSTOM:
        case LOG_KEY_TACT_CUSTOM2:
        case LOG_KEY_TACT_CUSTOM3:
        case LOG_KEY_TACT_DELETE:
        case LOG_KEY_VG_CUSTOM1:
        case LOG_KEY_VG_CUSTOM2:
        case LOG_KEY_VG_CUSTOM3:
            if (out_btn_bit) *out_btn_bit = AR_BTN_ACTION;
            return ARCADE_KEY_SWALLOW;

        case LOG_KEY_TACT_ENTER_OFF:
        case LOG_KEY_TACT_MULTI_SEL:
        case LOG_KEY_VG_MULTI_SEL:
        case LOG_KEY_TACT_MULTI_5WAY:
        case LOG_KEY_VG_MULTI_5WAY:
        case LOG_KEY_TACT_DISP:
        case LOG_KEY_TACT_DISP_SEL:
        case LOG_KEY_TACT_CONTSHOT:
        case LOG_KEY_TACT_ISO:
        case LOG_KEY_TACT_AEL:
        case LOG_KEY_RELEASE_AEL:
        case LOG_KEY_TACT_DRIVE:
        case LOG_KEY_TACT_EXP:
        case LOG_KEY_TACT_FN:
        case LOG_KEY_TACT_WB:
        case LOG_KEY_TACT_FOCUS_HOLD:
        case LOG_KEY_RELEASE_AFON:
            return ARCADE_KEY_SWALLOW;

        default:
            /* S1/S2 Shutter, Power, Mode Dial, EVF, Media/Battery/System -> ALWAYS pass through! */
            return ARCADE_KEY_PASSTHROUGH;
    }
}

/* Fixed-point constants for 3D raycaster (Q12: 1.0 = 4096) */
#define AR_Q12                   4096
#define AR_DOOM_W                320u
#define AR_DOOM_H                200u
#define AR_MAP_W                 16u
#define AR_MAP_H                 16u
#define AR_DOOM_MAX_BEACONS      6u
#define AR_DOOM_MAX_DDA_STEPS    48u
#define AR_DOOM_MARGIN_Q12       900 /* ~0.22 tile wall collision buffer */

/* Digital Rain constants (supports 640x480 LCD -> 80 cols & 1024x768 EVF -> 128 cols) */
#define AR_RAIN_MAX_COLS         128u
#define AR_RAIN_CELL_W           8u
#define AR_RAIN_CELL_H           8u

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

/* =========================================================================
 * 2. Pure Integer State Structs (Total <= 8 KB in Lazy Scratch!)
 * ========================================================================= */
typedef struct ar_beacon {
    ar_i32 x_q12;
    ar_i32 y_q12;
    ar_u8  alive;
    ar_u8  kind;   /* 0=emerald, 1=amber, 2=magenta */
    ar_u8  flash;
    ar_u8  pad;
} ar_beacon_t;

typedef struct ar_doom_state {
    ar_i32 px_q12;
    ar_i32 py_q12;
    ar_u32 ang10;        /* 0..1023 (full 360 deg, ~0.35 deg/step) */
    ar_u32 score;
    ar_u32 wave;
    ar_u32 targets_left;
    ar_u32 flash_ticks;  /* pulse flash timer on Center/C2 */
    ar_u32 bob_phase;    /* subtle walk bob counter */
    ar_u32 tick;
    ar_u32 fps_est;
    ar_u32 hit_confirm_ticks;
    ar_beacon_t beacons[AR_DOOM_MAX_BEACONS];
    ar_u32 zbuf[AR_DOOM_W]; /* 1,280 B depth buffer (Q12 perp dist per column) */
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
    ar_u32 speed_mul; /* 1=half, 2=normal, 3=fast, 4=turbo */
    ar_u32 surge_ticks;
    ar_rain_col_t cols[AR_RAIN_MAX_COLS];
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
    ar_u32 score;
    ar_u32 high_score;
    ar_u32 tick;
    ar_u32 rng;
    ar_u8  body_x[AR_SNAKE_MAX_LEN];
    ar_u8  body_y[AR_SNAKE_MAX_LEN];
} ar_snake_state_t;

typedef struct ar_breakout_state {
    ar_i32 pad_x;        /* left edge of paddle in 0..(AR_BRK_FIELD_W - AR_BRK_PAD_W) */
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
    ar_u8  bricks[AR_BRK_TOTAL]; /* 1 = active, 0 = cleared */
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
static inline ar_u32 ar_xorshift32(ar_u32 *state) {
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

static inline ar_i32 ar_sin256_q12(ar_u32 a8) {
    a8 &= 255u;
    if (a8 <= 64u)  return  (ar_i32)k_ar_sin_q12_qtr[a8];
    if (a8 <= 128u) return  (ar_i32)k_ar_sin_q12_qtr[128u - a8];
    if (a8 <= 192u) return -(ar_i32)k_ar_sin_q12_qtr[a8 - 128u];
    return -(ar_i32)k_ar_sin_q12_qtr[256u - a8];
}

/* Smooth 1024-step (0.35 deg) Q12 sine & cosine via 2-bit linear interpolation */
static inline ar_i32 ar_sin1024_q12(ar_u32 ang10) {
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
 * 4. OffBitmap Pixel Primitives (RGBA4444 fmt=1 & ABGR8888 fmt=2, Strict Clamp)
 * ========================================================================= */
static inline ar_u32 ar_rgba4444_to_abgr8888(ar_u16 px16) {
    ar_u32 r = ((ar_u32)((px16 >> 12u) & 0xFu)) * 17u;
    ar_u32 g = ((ar_u32)((px16 >>  8u) & 0xFu)) * 17u;
    ar_u32 b = ((ar_u32)((px16 >>  4u) & 0xFu)) * 17u;
    ar_u32 a = ((ar_u32)(px16 & 0xFu)) * 17u;
    return (a << 24u) | (b << 16u) | (g << 8u) | r;
}

static inline ar_u16 ar_pack_rgba4444(ar_u32 r4, ar_u32 g4, ar_u32 b4, ar_u32 a4) {
    if (r4 > 15u) r4 = 15u;
    if (g4 > 15u) g4 = 15u;
    if (b4 > 15u) b4 = 15u;
    if (a4 > 15u) a4 = 15u;
    return (ar_u16)((r4 << 12u) | (g4 << 8u) | (b4 << 4u) | a4);
}

static inline void ar_put_px(void *dst, ar_u32 bw, ar_u32 bh, ar_u32 rowpx, ar_u32 fmt,
                             ar_i32 x, ar_i32 y, ar_u16 px16) {
    if (!dst || x < 0 || y < 0 || (ar_u32)x >= bw || (ar_u32)y >= bh) return;
    if (fmt == 1u) {
        ((ar_u16 *)dst)[(ar_u32)y * rowpx + (ar_u32)x] = px16;
    } else if (fmt == 2u) {
        ((ar_u32 *)dst)[(ar_u32)y * rowpx + (ar_u32)x] = ar_rgba4444_to_abgr8888(px16);
    }
}

/* Transparent-preserving pixel write for Rain Over LiveView (preserves opaque Sony HUD!) */
static inline void ar_put_px_under_hud(void *dst, ar_u32 bw, ar_u32 bh, ar_u32 rowpx, ar_u32 fmt,
                                       ar_i32 x, ar_i32 y, ar_u16 px16) {
    if (!dst || x < 0 || y < 0 || (ar_u32)x >= bw || (ar_u32)y >= bh) return;
    if (fmt == 1u) {
        ar_u16 *p = (ar_u16 *)dst + (ar_u32)y * rowpx + (ar_u32)x;
        if ((*p & 0xFu) == 0u) *p = px16;
    } else if (fmt == 2u) {
        ar_u32 *p = (ar_u32 *)dst + (ar_u32)y * rowpx + (ar_u32)x;
        if (((*p >> 24u) & 0xFFu) == 0u) *p = ar_rgba4444_to_abgr8888(px16);
    }
}

static inline void ar_fill_rect(void *dst, ar_u32 bw, ar_u32 bh, ar_u32 rowpx, ar_u32 fmt,
                                ar_i32 x0, ar_i32 y0, ar_i32 w, ar_i32 h, ar_u16 px16) {
    if (!dst || w <= 0 || h <= 0 || bw == 0u || bh == 0u) return;
    ar_i32 x1 = x0 + w;
    ar_i32 y1 = y0 + h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (ar_i32)bw) x1 = (ar_i32)bw;
    if (y1 > (ar_i32)bh) y1 = (ar_i32)bh;
    if (x0 >= x1 || y0 >= y1) return;

    if (fmt == 1u) {
        for (ar_i32 y = y0; y < y1; y++) {
            ar_u16 *row = (ar_u16 *)dst + (ar_u32)y * rowpx;
            for (ar_i32 x = x0; x < x1; x++) row[x] = px16;
        }
    } else if (fmt == 2u) {
        ar_u32 px32 = ar_rgba4444_to_abgr8888(px16);
        for (ar_i32 y = y0; y < y1; y++) {
            ar_u32 *row = (ar_u32 *)dst + (ar_u32)y * rowpx;
            for (ar_i32 x = x0; x < x1; x++) row[x] = px32;
        }
    }
}

/* Clean full-framebuffer transparent wipe (0x0000 / 0x00000000) */
static inline void ar_wipe_offbitmap(void *dst, ar_u32 bw, ar_u32 bh, ar_u32 rowpx, ar_u32 fmt) {
    ar_fill_rect(dst, bw, bh, rowpx, fmt, 0, 0, (ar_i32)bw, (ar_i32)bh, 0x0000u);
}

static inline void ar_draw_glyph_idx(void *dst, ar_u32 bw, ar_u32 bh, ar_u32 rowpx, ar_u32 fmt,
                                     ar_i32 x, ar_i32 y, ar_u32 gidx, ar_u16 fg,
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
                    if (under_hud) ar_put_px_under_hud(dst, bw, bh, rowpx, fmt, px, py, fg);
                    else           ar_put_px(dst, bw, bh, rowpx, fmt, px, py, fg);
                } else {
                    for (ar_u32 sy = 0u; sy < scale; sy++) {
                        for (ar_u32 sx = 0u; sx < scale; sx++) {
                            if (under_hud) ar_put_px_under_hud(dst, bw, bh, rowpx, fmt, px + (ar_i32)sx, py + (ar_i32)sy, fg);
                            else           ar_put_px(dst, bw, bh, rowpx, fmt, px + (ar_i32)sx, py + (ar_i32)sy, fg);
                        }
                    }
                }
            }
        }
    }
}

static inline void ar_draw_text(void *dst, ar_u32 bw, ar_u32 bh, ar_u32 rowpx, ar_u32 fmt,
                                ar_i32 x, ar_i32 y, const char *s, ar_u16 fg, ar_u32 scale) {
    if (!s || scale == 0u) return;
    ar_i32 cx = x;
    ar_i32 adv = (ar_i32)(6u * scale);
    while (*s) {
        ar_u32 gi = ar_font_index(*s++);
        if (gi != 0u) ar_draw_glyph_idx(dst, bw, bh, rowpx, fmt, cx, y, gi, fg, scale, 0u);
        cx += adv;
    }
}

static inline ar_u32 ar_fmt_u32(char *dst, ar_u32 pos, ar_u32 cap, ar_u32 v) {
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

static inline ar_u32 ar_fmt_str(char *dst, ar_u32 pos, ar_u32 cap, const char *s) {
    while (s && *s && pos + 1u < cap) dst[pos++] = *s++;
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

/* =========================================================================
 * 5. Mode 1: "Mini-DOOM 3D" — Fixed-Point Textured 3D Corridor Raycaster
 * ========================================================================= */
/* 16x16 corridor & atrium map: 0=open, 1=stone brick, 2=amber tech, 3=cyber steel, 4=energy gate */
static const ar_u8 k_ar_doom_map[AR_MAP_H][AR_MAP_W] = {
    { 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1 },
    { 1,0,0,0,0,0,2,0,0,0,0,0,0,0,4,1 },
    { 1,0,0,0,0,0,2,0,3,3,0,0,0,0,0,1 },
    { 1,0,0,2,0,0,0,0,0,3,0,0,2,2,0,1 },
    { 1,0,0,2,0,0,0,0,0,0,0,0,0,2,0,1 },
    { 1,0,0,0,0,3,0,0,0,0,3,0,0,0,0,1 },
    { 1,2,0,0,0,3,0,0,0,0,3,0,0,0,3,1 },
    { 1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1 },
    { 1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1 },
    { 1,3,0,0,0,3,0,0,0,0,3,0,0,0,2,1 },
    { 1,0,0,0,0,3,0,0,0,0,3,0,0,0,0,1 },
    { 1,0,2,0,0,0,0,0,0,0,0,0,0,2,0,1 },
    { 1,0,2,2,0,0,1,0,0,1,0,0,2,2,0,1 },
    { 1,0,0,0,0,0,1,0,0,1,0,0,0,0,0,1 },
    { 1,4,0,0,0,0,0,0,0,0,0,0,0,0,4,1 },
    { 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1 },
};

static const ar_u8 k_ar_beacon_spawns[AR_DOOM_MAX_BEACONS][3] = {
    {  7u,  7u, 0u }, /* Central atrium emerald beacon */
    { 11u,  3u, 1u }, /* North-east corridor amber beacon */
    {  3u, 11u, 2u }, /* South-west hallway magenta beacon */
    { 13u, 10u, 0u }, /* East flank emerald beacon */
    {  2u,  5u, 1u }, /* West flank amber beacon */
    {  8u, 14u, 2u }, /* South gate magenta beacon */
};

static inline ar_u8 ar_doom_map_at(ar_i32 mx, ar_i32 my) {
    if (mx < 0 || my < 0 || mx >= (ar_i32)AR_MAP_W || my >= (ar_i32)AR_MAP_H) return 1u;
    return k_ar_doom_map[my][mx];
}

static inline void ar_doom_spawn_wave(ar_doom_state_t *ds) {
    ds->targets_left = AR_DOOM_MAX_BEACONS;
    for (ar_u32 i = 0u; i < AR_DOOM_MAX_BEACONS; i++) {
        ds->beacons[i].x_q12 = ((ar_i32)k_ar_beacon_spawns[i][0] * AR_Q12) + (AR_Q12 >> 1);
        ds->beacons[i].y_q12 = ((ar_i32)k_ar_beacon_spawns[i][1] * AR_Q12) + (AR_Q12 >> 1);
        ds->beacons[i].alive = 1u;
        ds->beacons[i].kind  = k_ar_beacon_spawns[i][2];
        ds->beacons[i].flash = 0u;
    }
}

static inline void ar_doom_init(ar_doom_state_t *ds) {
    ar_u8 *p = (ar_u8 *)ds;
    for (ar_u32 i = 0u; i < (ar_u32)sizeof(*ds); i++) p[i] = 0u;
    /* Start in open north-west foyer looking toward the central atrium */
    ds->px_q12  = (2 * AR_Q12) + (AR_Q12 >> 1);
    ds->py_q12  = (2 * AR_Q12) + (AR_Q12 >> 1);
    ds->ang10   = 112u; /* ~39 deg diagonal into corridor & central atrium */
    ds->wave    = 1u;
    ds->fps_est = 30u;
    ar_doom_spawn_wave(ds);
}

static inline ar_u32 ar_doom_can_stand(ar_i32 x_q12, ar_i32 y_q12) {
    ar_i32 m = AR_DOOM_MARGIN_Q12;
    if (x_q12 < AR_Q12 + m || y_q12 < AR_Q12 + m) return 0u;
    if (x_q12 >= ((ar_i32)(AR_MAP_W - 1u) * AR_Q12) - m) return 0u;
    if (y_q12 >= ((ar_i32)(AR_MAP_H - 1u) * AR_Q12) - m) return 0u;
    if (ar_doom_map_at((x_q12 - m) >> 12, (y_q12 - m) >> 12) != 0u) return 0u;
    if (ar_doom_map_at((x_q12 + m) >> 12, (y_q12 - m) >> 12) != 0u) return 0u;
    if (ar_doom_map_at((x_q12 - m) >> 12, (y_q12 + m) >> 12) != 0u) return 0u;
    if (ar_doom_map_at((x_q12 + m) >> 12, (y_q12 + m) >> 12) != 0u) return 0u;
    return 1u;
}

/* Single fixed-point DDA ray cast: 100% zero divide-by-zero across all 1024 angles & map cells! */
typedef struct ar_ray_hit {
    ar_u32 perp_q12;
    ar_u8  wall_type;
    ar_u8  side;     /* 0=X-side, 1=Y-side (darker) */
    ar_u8  tex_u;    /* 0..15 horizontal texel */
    ar_u8  hit;
} ar_ray_hit_t;

static inline void ar_doom_cast_ray(ar_i32 px_q12, ar_i32 py_q12,
                                    ar_i32 rdx_q12, ar_i32 rdy_q12,
                                    ar_ray_hit_t *out) {
    ar_i32 mx = px_q12 >> 12;
    ar_i32 my = py_q12 >> 12;
    if (mx < 0) mx = 0;
    if (my < 0) my = 0;
    if (mx >= (ar_i32)AR_MAP_W) mx = (ar_i32)AR_MAP_W - 1;
    if (my >= (ar_i32)AR_MAP_H) my = (ar_i32)AR_MAP_H - 1;

    ar_i32 adx = ar_abs_i32(rdx_q12);
    ar_i32 ady = ar_abs_i32(rdy_q12);
    /* Safe reciprocal: Q12 * Q12 = 16777216; guard zero denominator strictly! */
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

    ar_u8 hit = 0u, side = 0u, wt = 1u;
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
            wt = 1u; hit = 1u; break;
        }
        ar_u8 cell = k_ar_doom_map[my][mx];
        if (cell != 0u) {
            wt = cell; hit = 1u; break;
        }
    }

    ar_u32 perp = 4096u;
    if (side == 0u) {
        perp = (side_x > delta_x) ? (side_x - delta_x) : 64u;
    } else {
        perp = (side_y > delta_y) ? (side_y - delta_y) : 64u;
    }
    if (perp < 64u) perp = 64u;
    if (perp > 0x00400000u) perp = 0x00400000u;

    /* Compute horizontal wall hit coordinate (0..15 texel) */
    ar_i32 wall_hit_q12;
    if (side == 0u) {
        wall_hit_q12 = py_q12 + (ar_i32)(((ar_i64)perp * (ar_i64)rdy_q12) >> 12);
    } else {
        wall_hit_q12 = px_q12 + (ar_i32)(((ar_i64)perp * (ar_i64)rdx_q12) >> 12);
    }
    out->perp_q12  = perp;
    out->wall_type = wt;
    out->side      = side;
    out->tex_u     = (ar_u8)(((ar_u32)wall_hit_q12 >> 8u) & 15u);
    out->hit       = hit;
}

/* Procedural 16x16 textured wall shader (stone brick, amber tech, cyber steel, energy gate) */
static inline ar_u16 ar_doom_wall_texel(ar_u8 wt, ar_u8 u, ar_u8 v, ar_u8 side, ar_u32 dist_tile) {
    ar_u32 r = 8u, g = 8u, b = 8u;
    if (wt == 1u) {
        /* Weathered Stone Bricks with staggered mortar joints */
        ar_u32 brick_row = (v >> 2u) & 3u;
        ar_u32 su = (u + ((brick_row & 1u) ? 4u : 0u)) & 15u;
        if ((v & 3u) == 0u || (su & 7u) == 0u) {
            r = 4u; g = 4u; b = 5u; /* mortar groove */
        } else {
            ar_u32 grain = ((u * 5u + v * 3u) ^ (brick_row * 7u)) & 3u;
            r = 8u + (grain >> 1u);
            g = 8u + (grain >> 1u);
            b = 9u + (grain & 1u);
            if ((v & 3u) == 1u) { r += 2u; g += 2u; b += 2u; } /* top bevel */
        }
    } else if (wt == 2u) {
        /* Crimson/Amber Tech Wall with rivets and glowing stripe */
        if (v == 0u || v == 15u || u == 0u || u == 15u) {
            r = 5u; g = 3u; b = 3u;
        } else if (v == 7u || v == 8u) {
            r = 15u; g = 9u; b = 2u; /* glowing amber conduit */
        } else if ((u == 2u || u == 13u) && (v == 2u || v == 13u)) {
            r = 13u; g = 13u; b = 13u; /* metal rivets */
        } else {
            r = 10u; g = 4u; b = 4u;
        }
    } else if (wt == 3u) {
        /* Cyber Steel Bulkhead with cyan conduit */
        if (u == 7u || u == 8u) {
            r = 2u; g = 13u; b = 15u; /* vertical cyan glow */
        } else if ((u & 3u) == 0u) {
            r = 4u; g = 5u; b = 7u;   /* steel rib */
        } else if (v == 1u || v == 14u) {
            r = 10u; g = 11u; b = 13u;
        } else {
            r = 6u; g = 8u; b = 10u;
        }
    } else {
        /* Energy Gate (wt == 4): diagonal hazard stripes + emerald core */
        if (u >= 5u && u <= 10u && v >= 4u && v <= 11u) {
            r = 2u; g = 15u; b = 7u; /* glowing portal core */
        } else if (((u + v) & 3u) < 2u) {
            r = 14u; g = 11u; b = 1u; /* caution gold */
        } else {
            r = 2u; g = 2u; b = 2u;   /* caution dark */
        }
    }

    /* Side shadow for Y-axis faces (authentic 3D contrast) */
    if (side != 0u) {
        r = (r * 3u) >> 2u;
        g = (g * 3u) >> 2u;
        b = (b * 3u) >> 2u;
    }
    /* Atmospheric distance attenuation */
    ar_u32 fog = (dist_tile > 2u) ? (dist_tile - 2u) : 0u;
    if (fog > 9u) fog = 9u;
    r = (r > fog) ? (r - fog) : 1u;
    g = (g > fog) ? (g - fog) : 1u;
    b = (b > fog) ? (b - fog) : 1u;
    return ar_pack_rgba4444(r, g, b, 15u);
}

static inline void ar_doom_step(ar_doom_state_t *ds, const arcade_input_t *inp) {
    ds->tick++;
    if (ds->flash_ticks > 0u) ds->flash_ticks--;
    if (ds->hit_confirm_ticks > 0u) ds->hit_confirm_ticks--;
    for (ar_u32 i = 0u; i < AR_DOOM_MAX_BEACONS; i++) {
        if (ds->beacons[i].flash > 0u) ds->beacons[i].flash--;
    }

    /* Turning: D-pad Left/Right + Wheel CCW/CW */
    ar_i32 turn = 0;
    if (inp->held & AR_BTN_LEFT)  turn -= 14;
    if (inp->held & AR_BTN_RIGHT) turn += 14;
    if (inp->wheel_step != 0)     turn += inp->wheel_step * 18;
    ds->ang10 = (ds->ang10 + (ar_u32)(turn + 1024)) & 1023u;

    /* Forward/Back movement with axis-separated wall-slide safety */
    ar_i32 move = 0;
    if (inp->held & AR_BTN_UP)   move += 320;
    if (inp->held & AR_BTN_DOWN) move -= 260;
    if (move != 0) {
        ar_i32 dx = (ar_cos1024_q12(ds->ang10) * move) >> 12;
        ar_i32 dy = (ar_sin1024_q12(ds->ang10) * move) >> 12;
        if (ar_doom_can_stand(ds->px_q12 + dx, ds->py_q12)) ds->px_q12 += dx;
        if (ar_doom_can_stand(ds->px_q12, ds->py_q12 + dy)) ds->py_q12 += dy;
        ds->bob_phase += 2u;
    }

    /* Pulse scanner / target tag on Center / C2 press */
    if (inp->pressed & AR_BTN_ACTION) {
        ds->flash_ticks = 4u;
        ar_i32 dir_x = ar_cos1024_q12(ds->ang10);
        ar_i32 dir_y = ar_sin1024_q12(ds->ang10);
        ar_ray_hit_t center_ray;
        ar_doom_cast_ray(ds->px_q12, ds->py_q12, dir_x, dir_y, &center_ray);

        ar_i32 best_idx  = -1;
        ar_i32 best_dist = 0x7FFFFFFF;
        for (ar_u32 i = 0u; i < AR_DOOM_MAX_BEACONS; i++) {
            if (!ds->beacons[i].alive) continue;
            ar_i32 vx = ds->beacons[i].x_q12 - ds->px_q12;
            ar_i32 vy = ds->beacons[i].y_q12 - ds->py_q12;
            ar_i32 fwd = (ar_i32)(((ar_i64)vx * (ar_i64)dir_x + (ar_i64)vy * (ar_i64)dir_y) >> 12);
            ar_i32 lat = (ar_i32)(((ar_i64)vx * (ar_i64)(-dir_y) + (ar_i64)vy * (ar_i64)dir_x) >> 12);
            if (fwd > 128 && (ar_u32)fwd < center_ray.perp_q12 + 256u) {
                ar_i32 cone = 1000 + (fwd >> 3);
                if (ar_abs_i32(lat) <= cone && fwd < best_dist) {
                    best_dist = fwd;
                    best_idx  = (ar_i32)i;
                }
            }
        }
        if (best_idx >= 0) {
            ds->beacons[best_idx].alive = 0u;
            ds->score += 100u * ds->wave;
            ds->hit_confirm_ticks = 8u;
            if (ds->targets_left > 0u) ds->targets_left--;
            if (ds->targets_left == 0u) {
                ds->wave++;
                ds->score += 250u;
                ar_doom_spawn_wave(ds);
            }
        }
    }
}

/* Render 320x200 raycaster doubled 2x onto centered 640x480 frame inside bmp_w x bmp_h */
static inline void ar_doom_render(ar_doom_state_t *ds, void *dst,
                                  ar_u32 bw, ar_u32 bh, ar_u32 rowpx, ar_u32 fmt) {
    ar_i32 fx = (bw >= 640u) ? (ar_i32)((bw - 640u) >> 1u) : 0;
    ar_i32 fy = (bh >= 480u) ? (ar_i32)((bh - 480u) >> 1u) : 0;
    ar_i32 vp_x = fx;
    ar_i32 vp_y = fy + 40;

    if (bw > 640u || bh > 480u) {
        ar_fill_rect(dst, bw, bh, rowpx, fmt, 0, 0, (ar_i32)bw, (ar_i32)bh, 0x000Fu);
    }

    ar_fill_rect(dst, bw, bh, rowpx, fmt, fx, fy, 640, 40, 0x112Fu);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, fx, fy + 38, 640, 2, 0xE32Fu);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, fx, fy + 440, 640, 40, 0x112Fu);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, fx, fy + 440, 640, 2, 0xE32Fu);

    ar_i32 dir_x   = ar_cos1024_q12(ds->ang10);
    ar_i32 dir_y   = ar_sin1024_q12(ds->ang10);
    ar_i32 plane_x = (-dir_y * 2) / 3;
    ar_i32 plane_y = ( dir_x * 2) / 3;

    /* 1. Cast 320 rays & draw doubled 2x2 textured columns + ceiling/floor gradients */
    for (ar_u32 cx = 0u; cx < AR_DOOM_W; cx++) {
        ar_i32 cam_x = (((ar_i32)cx * 2 - 319) * AR_Q12) / (ar_i32)AR_DOOM_W;
        ar_i32 rdx   = dir_x + (ar_i32)(((ar_i64)plane_x * (ar_i64)cam_x) >> 12);
        ar_i32 rdy   = dir_y + (ar_i32)(((ar_i64)plane_y * (ar_i64)cam_x) >> 12);

        ar_ray_hit_t rh;
        ar_doom_cast_ray(ds->px_q12, ds->py_q12, rdx, rdy, &rh);
        ds->zbuf[cx] = rh.perp_q12;

        ar_i32 line_h = (ar_i32)((200ULL * (ar_u64)AR_Q12) / (ar_u64)rh.perp_q12);
        if (line_h < 1) line_h = 1;
        ar_i32 draw_start = 100 - (line_h >> 1);
        ar_i32 draw_end   = 100 + (line_h >> 1);
        ar_i32 clip_start = (draw_start < 0) ? 0 : draw_start;
        ar_i32 clip_end   = (draw_end >= (ar_i32)AR_DOOM_H) ? ((ar_i32)AR_DOOM_H - 1) : draw_end;

        ar_u32 dist_tile = rh.perp_q12 >> 12u;
        ar_i32 sx = vp_x + (ar_i32)(cx * 2u);
        if (sx < 0 || (ar_u32)(sx + 1) >= bw) continue;

        /* Ceiling gradient */
        for (ar_i32 ry = 0; ry < clip_start; ry++) {
            ar_u32 cval = (ar_u32)(100 - ry) >> 4u;
            if (cval > 4u) cval = 4u;
            ar_u16 cpx = ar_pack_rgba4444(cval >> 1u, cval >> 1u, cval + 1u, 15u);
            ar_i32 sy = vp_y + ry * 2;
            ar_put_px(dst, bw, bh, rowpx, fmt, sx,     sy,     cpx);
            ar_put_px(dst, bw, bh, rowpx, fmt, sx + 1, sy,     cpx);
            ar_put_px(dst, bw, bh, rowpx, fmt, sx,     sy + 1, cpx);
            ar_put_px(dst, bw, bh, rowpx, fmt, sx + 1, sy + 1, cpx);
        }

        /* Textured wall slice */
        ar_u32 step_v_q12 = (16u * (ar_u32)AR_Q12) / (ar_u32)line_h;
        ar_u32 tex_v_q12  = (ar_u32)(clip_start - draw_start) * step_v_q12;
        for (ar_i32 ry = clip_start; ry <= clip_end; ry++) {
            ar_u8 tv = (ar_u8)((tex_v_q12 >> 12u) & 15u);
            tex_v_q12 += step_v_q12;
            ar_u16 wpx = ar_doom_wall_texel(rh.wall_type, rh.tex_u, tv, rh.side, dist_tile);
            ar_i32 sy = vp_y + ry * 2;
            ar_put_px(dst, bw, bh, rowpx, fmt, sx,     sy,     wpx);
            ar_put_px(dst, bw, bh, rowpx, fmt, sx + 1, sy,     wpx);
            ar_put_px(dst, bw, bh, rowpx, fmt, sx,     sy + 1, wpx);
            ar_put_px(dst, bw, bh, rowpx, fmt, sx + 1, sy + 1, wpx);
        }

        /* Floor gradient */
        for (ar_i32 ry = clip_end + 1; ry < (ar_i32)AR_DOOM_H; ry++) {
            ar_u32 fval = (ar_u32)(ry - 100) >> 4u;
            if (fval > 6u) fval = 6u;
            ar_u16 fpx = ar_pack_rgba4444(fval + 1u, (fval * 3u) >> 2u, fval >> 1u, 15u);
            ar_i32 sy = vp_y + ry * 2;
            ar_put_px(dst, bw, bh, rowpx, fmt, sx,     sy,     fpx);
            ar_put_px(dst, bw, bh, rowpx, fmt, sx + 1, sy,     fpx);
            ar_put_px(dst, bw, bh, rowpx, fmt, sx,     sy + 1, fpx);
            ar_put_px(dst, bw, bh, rowpx, fmt, sx + 1, sy + 1, fpx);
        }
    }

    /* 2. Glowing Target Beacon Sprites (Z-buffered against zbuf[320]) */
    ar_i64 det_q24 = (ar_i64)plane_x * (ar_i64)dir_y - (ar_i64)dir_x * (ar_i64)plane_y;
    if (det_q24 != 0) {
        ar_u32 pulse = (ds->tick >> 2u) & 3u;
        for (ar_u32 i = 0u; i < AR_DOOM_MAX_BEACONS; i++) {
            if (!ds->beacons[i].alive) continue;
            ar_i64 sx_q12 = (ar_i64)(ds->beacons[i].x_q12 - ds->px_q12);
            ar_i64 sy_q12 = (ar_i64)(ds->beacons[i].y_q12 - ds->py_q12);
            ar_i64 tx_num = ((ar_i64)dir_y * sx_q12 - (ar_i64)dir_x * sy_q12) << 12;
            ar_i64 ty_num = ((ar_i64)(-plane_y) * sx_q12 + (ar_i64)plane_x * sy_q12) << 12;
            ar_i32 tx = (ar_i32)(tx_num / det_q24);
            ar_i32 ty = (ar_i32)(ty_num / det_q24);
            if (ty <= 384) continue;

            ar_i32 scr_x = 160 + (ar_i32)(((ar_i64)tx * 160) / (ar_i64)ty);
            ar_i32 spr_h = (ar_i32)((140ULL * (ar_u64)AR_Q12) / (ar_u64)ty);
            if (spr_h < 4) spr_h = 4;
            if (spr_h > 140) spr_h = 140;
            ar_i32 spr_w = spr_h;
            ar_i32 x0 = scr_x - (spr_w >> 1);
            ar_i32 x1 = scr_x + (spr_w >> 1);
            ar_i32 y0 = 100 - (spr_h >> 1);
            ar_i32 y1 = 100 + (spr_h >> 1);

            ar_u16 core_col = (ds->beacons[i].kind == 0u) ? 0x2FFFu :
                              (ds->beacons[i].kind == 1u) ? 0xFC2Fu : 0xF3DFu;
            ar_u16 rim_col  = (pulse < 2u) ? 0xFFFFu : core_col;
            ar_i32 half = spr_w >> 1;
            if (half < 1) half = 1;

            for (ar_i32 cx = x0; cx <= x1; cx++) {
                if (cx < 0 || cx >= (ar_i32)AR_DOOM_W) continue;
                if ((ar_u32)ty >= ds->zbuf[cx]) continue;
                ar_i32 dx = ar_abs_i32(cx - scr_x);
                for (ar_i32 ry = y0; ry <= y1; ry++) {
                    if (ry < 0 || ry >= (ar_i32)AR_DOOM_H) continue;
                    ar_i32 dy = ar_abs_i32(ry - 100);
                    ar_i32 manh = dx + dy;
                    if (manh > half) continue;
                    ar_u16 px = (manh <= (half >> 1)) ? 0xFFFFu :
                                (manh >= half - 2)    ? rim_col  : core_col;
                    ar_fill_rect(dst, bw, bh, rowpx, fmt,
                                 vp_x + cx * 2, vp_y + ry * 2, 2, 2, px);
                }
            }
        }
    }

    /* 3. Center Reticle + Retro Scanner Emitter Viewmodel + Pulse Flash */
    ar_i32 rcx = vp_x + 320;
    ar_i32 rcy = vp_y + 200;
    ar_u16 ret_col = (ds->hit_confirm_ticks > 0u) ? 0x2FFFu : 0xF53Fu;
    ar_fill_rect(dst, bw, bh, rowpx, fmt, rcx - 12, rcy - 1, 8, 2, ret_col);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, rcx + 4,  rcy - 1, 8, 2, ret_col);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, rcx - 1, rcy - 12, 2, 8, ret_col);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, rcx - 1, rcy + 4,  2, 8, ret_col);

    ar_i32 bob_y = (ar_i32)((ar_sin256_q12(ds->bob_phase * 8u) * 6) >> 12);
    ar_i32 gx = vp_x + 286;
    ar_i32 gy = vp_y + 344 + bob_y;
    if (ds->flash_ticks > 0u) {
        ar_fill_rect(dst, bw, bh, rowpx, fmt, gx + 14, gy - 26, 40, 24, 0xFE4Fu);
        ar_fill_rect(dst, bw, bh, rowpx, fmt, gx + 22, gy - 34, 24, 28, 0xFFFFu);
    }
    ar_fill_rect(dst, bw, bh, rowpx, fmt, gx,      gy + 12, 68, 44, 0x445Fu);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, gx + 8,  gy,      18, 26, 0x778Fu);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, gx + 42, gy,      18, 26, 0x778Fu);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, gx + 26, gy + 16, 16, 10, 0x2EFFu);

    /* 4. Top-Right Minimap (64x64 px inside viewport, 4x4 px/cell) */
    ar_i32 mm_x = vp_x + 640 - 76;
    ar_i32 mm_y = vp_y + 10;
    ar_fill_rect(dst, bw, bh, rowpx, fmt, mm_x - 2, mm_y - 2, 68, 68, 0x223Fu);
    for (ar_u32 my = 0u; my < AR_MAP_H; my++) {
        for (ar_u32 mx = 0u; mx < AR_MAP_W; mx++) {
            ar_u8 c = k_ar_doom_map[my][mx];
            ar_u16 mcol = (c == 0u) ? 0x000Fu :
                          (c == 1u) ? 0x667Fu :
                          (c == 2u) ? 0xA43Fu :
                          (c == 3u) ? 0x48AFu : 0x2C6Fu;
            ar_fill_rect(dst, bw, bh, rowpx, fmt,
                         mm_x + (ar_i32)(mx * 4u), mm_y + (ar_i32)(my * 4u), 4, 4, mcol);
        }
    }
    for (ar_u32 i = 0u; i < AR_DOOM_MAX_BEACONS; i++) {
        if (!ds->beacons[i].alive) continue;
        ar_i32 bx = mm_x + ((ds->beacons[i].x_q12 * 4) >> 12);
        ar_i32 by = mm_y + ((ds->beacons[i].y_q12 * 4) >> 12);
        ar_fill_rect(dst, bw, bh, rowpx, fmt, bx - 1, by - 1, 3, 3, 0xFC2Fu);
    }
    ar_i32 pmx = mm_x + ((ds->px_q12 * 4) >> 12);
    ar_i32 pmy = mm_y + ((ds->py_q12 * 4) >> 12);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, pmx - 1, pmy - 1, 3, 3, 0xFFFFu);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, pmx + ((dir_x * 4) >> 12), pmy + ((dir_y * 4) >> 12), 2, 2, 0xF32Fu);

    /* 5. Top & Bottom HUD Text */
    char hdr[64];
    ar_u32 p = 0u;
    p = ar_fmt_str(hdr, p, sizeof(hdr), "MINI-DOOM 3D  SCORE:");
    p = ar_fmt_u32(hdr, p, sizeof(hdr), ds->score);
    p = ar_fmt_str(hdr, p, sizeof(hdr), "  W");
    p = ar_fmt_u32(hdr, p, sizeof(hdr), ds->wave);
    p = ar_fmt_str(hdr, p, sizeof(hdr), "  TGT:");
    p = ar_fmt_u32(hdr, p, sizeof(hdr), ds->targets_left);
    p = ar_fmt_str(hdr, p, sizeof(hdr), "/6  FPS:");
    p = ar_fmt_u32(hdr, p, sizeof(hdr), ds->fps_est);
    ar_draw_text(dst, bw, bh, rowpx, fmt, fx + 16, fy + 12, hdr, 0xFFFFu, 2u);

    ar_draw_text(dst, bw, bh, rowpx, fmt, fx + 24, fy + 454,
                 "DPAD MOVE/TURN * WHEEL TURN * CTR PULSE * MENU EXIT", 0x9BCFu, 2u);
}

/* =========================================================================
 * 6. Modes 2 & 3: "Digital Rain" (Black) & "Rain Over LiveView" (alpha=0)
 * ========================================================================= */
static inline void ar_rain_init(ar_rain_state_t *rs) {
    rs->tick        = 0u;
    rs->rng         = 0x7C220133u;
    rs->speed_mul   = 2u;
    rs->surge_ticks = 0u;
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

static inline void ar_rain_step(ar_rain_state_t *rs, const arcade_input_t *inp) {
    rs->tick++;
    if (rs->surge_ticks > 0u) rs->surge_ticks--;
    if ((inp->pressed & AR_BTN_UP) != 0u || inp->wheel_step > 0) {
        if (rs->speed_mul < 4u) rs->speed_mul++;
    }
    if ((inp->pressed & AR_BTN_DOWN) != 0u || inp->wheel_step < 0) {
        if (rs->speed_mul > 1u) rs->speed_mul--;
    }
    if ((inp->pressed & AR_BTN_ACTION) != 0u) rs->surge_ticks = 18u;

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

static inline void ar_rain_render(const ar_rain_state_t *rs, void *dst,
                                  ar_u32 bw, ar_u32 bh, ar_u32 rowpx, ar_u32 fmt,
                                  ar_u32 transparent_liveview) {
    if (!transparent_liveview) {
        ar_fill_rect(dst, bw, bh, rowpx, fmt, 0, 0, (ar_i32)bw, (ar_i32)bh, 0x000Fu);
    }

    ar_u32 ncols = bw / AR_RAIN_CELL_W;
    ar_u32 nrows = bh / AR_RAIN_CELL_H;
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
            ar_u32 gidx;
            ar_u32 sel = h % 28u;
            if (sel < 12u)      gidx = 44u + sel;
            else if (sel < 22u) gidx = 1u + (sel - 12u);
            else                gidx = 11u + (sel - 22u);

            ar_u16 col16;
            if (age == 0) {
                col16 = (col->depth == 2u) ? 0xEFFFu : ((col->depth == 1u) ? 0xBFEFu : 0x7CEFu);
            } else {
                ar_u32 fade = (ar_u32)((tail - age) * 15) / (ar_u32)(tail > 0 ? tail : 1);
                if (col->depth == 0u) fade = (fade * 2u) / 3u;
                else if (col->depth == 1u) fade = (fade * 5u) / 6u;
                if (fade < 2u) fade = 2u;
                ar_u32 g4 = fade;
                ar_u32 r4 = (fade > 11u) ? (fade - 10u) : 0u;
                ar_u32 b4 = fade >> 2u;
                ar_u32 a4 = transparent_liveview ? ((fade < 5u) ? 5u : fade) : 15u;
                col16 = ar_pack_rgba4444(r4, g4, b4, a4);
            }
            ar_draw_glyph_idx(dst, bw, bh, rowpx, fmt,
                              (ar_i32)(c * AR_RAIN_CELL_W) + 1,
                              r * (ar_i32)AR_RAIN_CELL_H,
                              gidx, col16, 1u, transparent_liveview);
        }
    }
}

/* =========================================================================
 * 7. Mode 4: "Cinema Snake" — Playable Neon Cinema-Clapper Snake
 * ========================================================================= */
static inline void ar_snake_place_food(ar_snake_state_t *sk) {
    for (ar_u32 tries = 0u; tries < 96u; tries++) {
        ar_u32 r = ar_xorshift32(&sk->rng);
        ar_u8 fx = (ar_u8)(r % AR_SNAKE_W);
        ar_u8 fy = (ar_u8)((r >> 8u) % AR_SNAKE_H);
        ar_u32 hit = 0u;
        for (ar_u32 i = 0u; i < sk->len; i++) {
            if (sk->body_x[i] == fx && sk->body_y[i] == fy) { hit = 1u; break; }
        }
        if (!hit) { sk->food_x = fx; sk->food_y = fy; return; }
    }
    for (ar_u8 y = 0u; y < AR_SNAKE_H; y++) {
        for (ar_u8 x = 0u; x < AR_SNAKE_W; x++) {
            ar_u32 hit = 0u;
            for (ar_u32 i = 0u; i < sk->len; i++) {
                if (sk->body_x[i] == x && sk->body_y[i] == y) { hit = 1u; break; }
            }
            if (!hit) { sk->food_x = x; sk->food_y = y; return; }
        }
    }
}

static inline void ar_snake_reset_round(ar_snake_state_t *sk) {
    sk->len       = 5u;
    sk->dir       = AR_SNAKE_DIR_RIGHT;
    sk->next_dir  = AR_SNAKE_DIR_RIGHT;
    sk->score     = 0u;
    sk->game_over = 0u;
    sk->step_div  = 5u;
    sk->step_cnt  = 0u;
    sk->over_lock = 0u;
    for (ar_u32 i = 0u; i < sk->len; i++) {
        sk->body_x[i] = (ar_u8)(12u - i);
        sk->body_y[i] = 10u;
    }
    ar_snake_place_food(sk);
}

static inline void ar_snake_init(ar_snake_state_t *sk) {
    ar_u32 prev_hi = sk->high_score;
    ar_u8 *p = (ar_u8 *)sk;
    for (ar_u32 i = 0u; i < (ar_u32)sizeof(*sk); i++) p[i] = 0u;
    sk->high_score = prev_hi;
    sk->rng        = 0x51A4E7C2u;
    ar_snake_reset_round(sk);
}

static inline void ar_snake_step(ar_snake_state_t *sk, const arcade_input_t *inp) {
    sk->tick++;
    if (sk->game_over) {
        if (sk->over_lock > 0u) { sk->over_lock--; return; }
        if ((inp->pressed & (AR_BTN_ACTION | AR_BTN_UP | AR_BTN_DOWN | AR_BTN_LEFT | AR_BTN_RIGHT)) != 0u) {
            ar_snake_reset_round(sk);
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

    if (nx < 0 || ny < 0 || nx >= (ar_i32)AR_SNAKE_W || ny >= (ar_i32)AR_SNAKE_H) {
        sk->game_over = 1u;
        sk->over_lock = 8u;
        return;
    }

    ar_u32 ate = ((ar_u8)nx == sk->food_x && (ar_u8)ny == sk->food_y) ? 1u : 0u;
    ar_u32 check_len = ate ? sk->len : (sk->len - 1u);
    for (ar_u32 i = 0u; i < check_len; i++) {
        if (sk->body_x[i] == (ar_u8)nx && sk->body_y[i] == (ar_u8)ny) {
            sk->game_over = 1u;
            sk->over_lock = 8u;
            return;
        }
    }

    if (ate && sk->len < AR_SNAKE_MAX_LEN) {
        sk->len++;
        sk->score += 10u;
        if (sk->score > sk->high_score) sk->high_score = sk->score;
        if (sk->score >= 120u)      sk->step_div = 2u;
        else if (sk->score >= 60u)  sk->step_div = 3u;
        else if (sk->score >= 20u)  sk->step_div = 4u;
    }

    for (ar_u32 i = sk->len - 1u; i > 0u; i--) {
        sk->body_x[i] = sk->body_x[i - 1u];
        sk->body_y[i] = sk->body_y[i - 1u];
    }
    sk->body_x[0] = (ar_u8)nx;
    sk->body_y[0] = (ar_u8)ny;

    if (ate) ar_snake_place_food(sk);
}

static inline void ar_snake_render(const ar_snake_state_t *sk, void *dst,
                                   ar_u32 bw, ar_u32 bh, ar_u32 rowpx, ar_u32 fmt) {
    ar_i32 fx = (bw >= 640u) ? (ar_i32)((bw - 640u) >> 1u) : 0;
    ar_i32 fy = (bh >= 480u) ? (ar_i32)((bh - 480u) >> 1u) : 0;
    ar_fill_rect(dst, bw, bh, rowpx, fmt, 0, 0, (ar_i32)bw, (ar_i32)bh, 0x011Fu);

    ar_i32 gx = fx + 32;
    ar_i32 gy = fy + 64;
    ar_i32 gw = (ar_i32)(AR_SNAKE_W * 18u);
    ar_i32 gh = (ar_i32)(AR_SNAKE_H * 18u);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, gx - 4, gy - 4, gw + 8, gh + 8, 0x2CEFu);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, gx - 2, gy - 2, gw + 4, gh + 4, 0x011Fu);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, gx, gy, gw, gh, 0x001Fu);

    for (ar_u32 y = 0u; y < AR_SNAKE_H; y += 2u) {
        for (ar_u32 x = 0u; x < AR_SNAKE_W; x += 2u) {
            ar_put_px(dst, bw, bh, rowpx, fmt, gx + (ar_i32)(x * 18u) + 9, gy + (ar_i32)(y * 18u) + 9, 0x123Fu);
        }
    }

    ar_i32 food_px = gx + (ar_i32)(sk->food_x * 18u);
    ar_i32 food_py = gy + (ar_i32)(sk->food_y * 18u);
    ar_u16 food_c  = ((sk->tick & 4u) != 0u) ? 0xFE3Fu : 0xFA1Fu;
    ar_fill_rect(dst, bw, bh, rowpx, fmt, food_px + 2, food_py + 2, 14, 14, food_c);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, food_px + 6, food_py + 6,  6,  6, 0xFFFFu);

    for (ar_u32 i = sk->len; i > 0u; i--) {
        ar_u32 idx = i - 1u;
        ar_i32 sx = gx + (ar_i32)(sk->body_x[idx] * 18u);
        ar_i32 sy = gy + (ar_i32)(sk->body_y[idx] * 18u);
        if (idx == 0u) {
            ar_fill_rect(dst, bw, bh, rowpx, fmt, sx + 1, sy + 1, 16, 16, 0x2FFFu);
            ar_fill_rect(dst, bw, bh, rowpx, fmt, sx + 1, sy + 1, 16,  5, 0xFFFFu);
            ar_fill_rect(dst, bw, bh, rowpx, fmt, sx + 4, sy + 1,  3,  5, 0x111Fu);
            ar_fill_rect(dst, bw, bh, rowpx, fmt, sx + 11, sy + 1, 3,  5, 0x111Fu);
            ar_fill_rect(dst, bw, bh, rowpx, fmt, sx + 4, sy + 9,  3,  3, 0x000Fu);
            ar_fill_rect(dst, bw, bh, rowpx, fmt, sx + 11, sy + 9, 3,  3, 0x000Fu);
        } else {
            ar_u16 seg_col = ((idx & 1u) == 0u) ? 0x1DCFu : 0x19BFu;
            ar_fill_rect(dst, bw, bh, rowpx, fmt, sx + 2, sy + 2, 14, 14, seg_col);
        }
    }

    char hdr[64];
    ar_u32 p = 0u;
    p = ar_fmt_str(hdr, p, sizeof(hdr), "CINEMA SNAKE  SCORE:");
    p = ar_fmt_u32(hdr, p, sizeof(hdr), sk->score);
    p = ar_fmt_str(hdr, p, sizeof(hdr), "  HI:");
    p = ar_fmt_u32(hdr, p, sizeof(hdr), sk->high_score);
    ar_draw_text(dst, bw, bh, rowpx, fmt, fx + 32, fy + 24, hdr, 0xFFFFu, 2u);
    ar_draw_text(dst, bw, bh, rowpx, fmt, fx + 32, fy + 444,
                 "DPAD / WHEEL STEER * MENU EXIT", 0x8BAFu, 2u);

    if (sk->game_over) {
        ar_fill_rect(dst, bw, bh, rowpx, fmt, fx + 140, fy + 180, 360, 120, 0x201Fu);
        ar_fill_rect(dst, bw, bh, rowpx, fmt, fx + 144, fy + 184, 352, 112, 0x101Fu);
        ar_draw_text(dst, bw, bh, rowpx, fmt, fx + 216, fy + 204, "GAME OVER", 0xF44Fu, 3u);
        ar_draw_text(dst, bw, bh, rowpx, fmt, fx + 178, fy + 252, "PRESS CENTER TO RESTART", 0xFFFFu, 2u);
    }
}

/* =========================================================================
 * 8. Mode 5: "Lens Breakout" — Aperture-Ring Retro Brick Breaker
 * ========================================================================= */
static inline void ar_brk_reset_bricks(ar_breakout_state_t *bk) {
    for (ar_u32 i = 0u; i < AR_BRK_TOTAL; i++) bk->bricks[i] = 1u;
    bk->bricks_left = AR_BRK_TOTAL;
}

static inline void ar_brk_serve_ball(ar_breakout_state_t *bk) {
    ar_i32 spd_boost = (ar_i32)((bk->stage > 1u ? (bk->stage - 1u) : 0u) * 80u);
    if (spd_boost > 320) spd_boost = 320;
    bk->ball_x_q8  = (bk->pad_x + (AR_BRK_PAD_W / 2)) << 8;
    bk->ball_y_q8  = (AR_BRK_PAD_Y - AR_BRK_BALL_R - 2) << 8;
    bk->ball_dx_q8 = ((bk->tick & 1u) ? 768 : -768) + ((bk->tick & 1u) ? spd_boost : -spd_boost);
    bk->ball_dy_q8 = -(1024 + spd_boost);
    bk->serve_wait = 18u;
    bk->combo      = 0u;
}

static inline void ar_brk_reset_game(ar_breakout_state_t *bk) {
    bk->pad_x      = (AR_BRK_FIELD_W - AR_BRK_PAD_W) / 2;
    bk->score      = 0u;
    bk->lives      = 3u;
    bk->stage      = 1u;
    bk->game_over  = 0u;
    bk->over_lock  = 0u;
    ar_brk_reset_bricks(bk);
    ar_brk_serve_ball(bk);
}

static inline void ar_brk_init(ar_breakout_state_t *bk) {
    ar_u32 prev_hi = bk->high_score;
    ar_u8 *p = (ar_u8 *)bk;
    for (ar_u32 i = 0u; i < (ar_u32)sizeof(*bk); i++) p[i] = 0u;
    bk->high_score = prev_hi;
    ar_brk_reset_game(bk);
}

static inline void ar_brk_step(ar_breakout_state_t *bk, const arcade_input_t *inp) {
    bk->tick++;
    if (bk->game_over) {
        if (bk->over_lock > 0u) { bk->over_lock--; return; }
        if ((inp->pressed & (AR_BTN_ACTION | AR_BTN_LEFT | AR_BTN_RIGHT)) != 0u) {
            ar_brk_reset_game(bk);
        }
        return;
    }

    ar_i32 move = 0;
    if (inp->held & AR_BTN_LEFT)  move -= 10;
    if (inp->held & AR_BTN_RIGHT) move += 10;
    if (inp->wheel_step != 0)     move += inp->wheel_step * 22;
    bk->pad_x += move;
    if (bk->pad_x < 4) bk->pad_x = 4;
    if (bk->pad_x > AR_BRK_FIELD_W - AR_BRK_PAD_W - 4) bk->pad_x = AR_BRK_FIELD_W - AR_BRK_PAD_W - 4;

    if (bk->serve_wait > 0u) {
        bk->ball_x_q8 = (bk->pad_x + (AR_BRK_PAD_W / 2)) << 8;
        bk->ball_y_q8 = (AR_BRK_PAD_Y - AR_BRK_BALL_R - 2) << 8;
        if (inp->pressed & AR_BTN_ACTION) bk->serve_wait = 0u;
        else bk->serve_wait--;
        return;
    }

    for (ar_u32 sub = 0u; sub < 2u; sub++) {
        ar_i32 prev_x = bk->ball_x_q8 >> 8;
        ar_i32 prev_y = bk->ball_y_q8 >> 8;
        bk->ball_x_q8 += bk->ball_dx_q8 >> 1;
        bk->ball_y_q8 += bk->ball_dy_q8 >> 1;

        ar_i32 bx = bk->ball_x_q8 >> 8;
        ar_i32 by = bk->ball_y_q8 >> 8;

        if (bx < AR_BRK_BALL_R) {
            bk->ball_x_q8 = AR_BRK_BALL_R << 8;
            if (bk->ball_dx_q8 < 0) bk->ball_dx_q8 = -bk->ball_dx_q8;
            bx = AR_BRK_BALL_R;
        } else if (bx > AR_BRK_FIELD_W - AR_BRK_BALL_R) {
            bk->ball_x_q8 = (AR_BRK_FIELD_W - AR_BRK_BALL_R) << 8;
            if (bk->ball_dx_q8 > 0) bk->ball_dx_q8 = -bk->ball_dx_q8;
            bx = AR_BRK_FIELD_W - AR_BRK_BALL_R;
        }
        if (by < AR_BRK_BALL_R) {
            bk->ball_y_q8 = AR_BRK_BALL_R << 8;
            if (bk->ball_dy_q8 < 0) bk->ball_dy_q8 = -bk->ball_dy_q8;
            by = AR_BRK_BALL_R;
        }

        if (bk->ball_dy_q8 > 0 &&
            by + AR_BRK_BALL_R >= AR_BRK_PAD_Y &&
            by - AR_BRK_BALL_R <= AR_BRK_PAD_Y + AR_BRK_PAD_H &&
            bx + AR_BRK_BALL_R >= bk->pad_x &&
            bx - AR_BRK_BALL_R <= bk->pad_x + AR_BRK_PAD_W) {
            bk->ball_y_q8 = (AR_BRK_PAD_Y - AR_BRK_BALL_R) << 8;
            ar_i32 rel = bx - (bk->pad_x + (AR_BRK_PAD_W / 2));
            ar_i32 new_dx = rel * 28;
            if (new_dx > -220 && new_dx < 220) new_dx = (new_dx < 0) ? -256 : 256;
            bk->ball_dx_q8 = new_dx;
            bk->ball_dy_q8 = -ar_abs_i32(bk->ball_dy_q8);
            bk->combo      = 0u;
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
                        bk->bricks[idx] = 0u;
                        bk->combo++;
                        ar_u32 pts = (AR_BRK_ROWS - r) * 10u;
                        bk->score += pts;
                        if (bk->score > bk->high_score) bk->high_score = bk->score;
                        if (bk->bricks_left > 0u) bk->bricks_left--;
                        if (prev_y + AR_BRK_BALL_R < ry0 || prev_y - AR_BRK_BALL_R > ry1) {
                            bk->ball_dy_q8 = -bk->ball_dy_q8;
                        } else if (prev_x + AR_BRK_BALL_R < rx0 || prev_x - AR_BRK_BALL_R > rx1) {
                            bk->ball_dx_q8 = -bk->ball_dx_q8;
                        } else {
                            bk->ball_dy_q8 = -bk->ball_dy_q8;
                        }
                        if (bk->bricks_left == 0u) {
                            bk->stage++;
                            bk->score += 200u;
                            if (bk->score > bk->high_score) bk->high_score = bk->score;
                            ar_brk_reset_bricks(bk);
                            ar_brk_serve_ball(bk);
                            return;
                        }
                        goto brk_hit_done;
                    }
                }
            }
        }
brk_hit_done:
        if (by > AR_BRK_FIELD_H + AR_BRK_BALL_R) {
            if (bk->lives > 1u) {
                bk->lives--;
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

static inline void ar_brk_render(const ar_breakout_state_t *bk, void *dst,
                                 ar_u32 bw, ar_u32 bh, ar_u32 rowpx, ar_u32 fmt) {
    static const ar_u16 k_row_col[AR_BRK_ROWS] = {
        0xF34Fu, 0xFA2Fu, 0xFD3Fu, 0x2E8Fu, 0x3BFFu, 0x57FFu,
    };
    ar_i32 fx = (bw >= 640u) ? (ar_i32)((bw - 640u) >> 1u) : 0;
    ar_i32 fy = (bh >= 480u) ? (ar_i32)((bh - 480u) >> 1u) : 0;
    ar_fill_rect(dst, bw, bh, rowpx, fmt, 0, 0, (ar_i32)bw, (ar_i32)bh, 0x012Fu);

    ar_i32 ax = fx + 20;
    ar_i32 ay = fy + 56;
    ar_fill_rect(dst, bw, bh, rowpx, fmt, ax - 3, ay - 3, AR_BRK_FIELD_W + 6, AR_BRK_FIELD_H + 6, 0x48CFu);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, ax,     ay,     AR_BRK_FIELD_W,     AR_BRK_FIELD_H,     0x001Fu);

    for (ar_u32 r = 0u; r < AR_BRK_ROWS; r++) {
        ar_u16 bc = k_row_col[r];
        for (ar_u32 c = 0u; c < AR_BRK_COLS; c++) {
            if (!bk->bricks[r * AR_BRK_COLS + c]) continue;
            ar_i32 bx = ax + 10 + (ar_i32)(c * 58u);
            ar_i32 by = ay + 28 + (ar_i32)(r * 20u);
            ar_fill_rect(dst, bw, bh, rowpx, fmt, bx, by, 54, 16, bc);
            ar_fill_rect(dst, bw, bh, rowpx, fmt, bx, by, 54,  2, 0xFFFFu);
        }
    }

    ar_i32 px = ax + bk->pad_x;
    ar_i32 py = ay + AR_BRK_PAD_Y;
    ar_fill_rect(dst, bw, bh, rowpx, fmt, px, py, AR_BRK_PAD_W, AR_BRK_PAD_H, 0x9ABFu);
    ar_fill_rect(dst, bw, bh, rowpx, fmt, px + 30, py, 24, AR_BRK_PAD_H, 0x3DFFu);
    for (ar_i32 k = 4; k < AR_BRK_PAD_W - 4; k += 8) {
        ar_fill_rect(dst, bw, bh, rowpx, fmt, px + k, py + 2, 2, AR_BRK_PAD_H - 4, 0x223Fu);
    }

    ar_i32 ballx = ax + (bk->ball_x_q8 >> 8);
    ar_i32 bally = ay + (bk->ball_y_q8 >> 8);
    ar_fill_rect(dst, bw, bh, rowpx, fmt,
                 ballx - AR_BRK_BALL_R, bally - AR_BRK_BALL_R,
                 AR_BRK_BALL_R * 2 + 1, AR_BRK_BALL_R * 2 + 1, 0xFFFFu);

    char hdr[64];
    ar_u32 p = 0u;
    p = ar_fmt_str(hdr, p, sizeof(hdr), "LENS BREAKOUT  SCORE:");
    p = ar_fmt_u32(hdr, p, sizeof(hdr), bk->score);
    p = ar_fmt_str(hdr, p, sizeof(hdr), "  STG:");
    p = ar_fmt_u32(hdr, p, sizeof(hdr), bk->stage);
    p = ar_fmt_str(hdr, p, sizeof(hdr), "  ");
    for (ar_u32 l = 0u; l < bk->lives && l < 5u; l++) p = ar_fmt_str(hdr, p, sizeof(hdr), "#");
    ar_draw_text(dst, bw, bh, rowpx, fmt, fx + 20, fy + 20, hdr, 0xFFFFu, 2u);
    ar_draw_text(dst, bw, bh, rowpx, fmt, fx + 20, fy + 448,
                 "WHEEL / L-R PADDLE * CTR SERVE * MENU EXIT", 0x8BAFu, 2u);

    if (bk->game_over) {
        ar_fill_rect(dst, bw, bh, rowpx, fmt, fx + 140, fy + 180, 360, 120, 0x201Fu);
        ar_fill_rect(dst, bw, bh, rowpx, fmt, fx + 144, fy + 184, 352, 112, 0x101Fu);
        ar_draw_text(dst, bw, bh, rowpx, fmt, fx + 216, fy + 204, "GAME OVER", 0xF44Fu, 3u);
        ar_draw_text(dst, bw, bh, rowpx, fmt, fx + 178, fy + 252, "PRESS CENTER TO RESTART", 0xFFFFu, 2u);
    }
}

/* =========================================================================
 * 9. Unified Mode Dispatch & Clean 2-Frame Exit Wipe Engine
 * ========================================================================= */
static inline void arcade_scratch_init_mode(arcade_scratch_t *sc, ar_u32 mode) {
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

static inline ar_u32 arcade_scratch_render(arcade_scratch_t *sc, ar_u32 mode,
                                           void *dst, ar_u32 bw, ar_u32 bh, ar_u32 rowpx, ar_u32 fmt) {
    if (!sc || !dst || bw < 320u || bh < 240u || rowpx < bw || (fmt != 1u && fmt != 2u)) return 0u;
    if (sc->wipe_frames_left > 0u) {
        ar_wipe_offbitmap(dst, bw, bh, rowpx, fmt);
        sc->wipe_frames_left--;
        return 1u;
    }
    if (mode == ARCADE_MODE_OFF || mode >= ARCADE_NROWS) return 0u;
    if (sc->initialized_mode != mode) arcade_scratch_init_mode(sc, mode);

    if      (mode == ARCADE_MODE_DOOM3D)     ar_doom_render(&sc->doom, dst, bw, bh, rowpx, fmt);
    else if (mode == ARCADE_MODE_RAIN_BLACK) ar_rain_render(&sc->rain, dst, bw, bh, rowpx, fmt, 0u);
    else if (mode == ARCADE_MODE_RAIN_LIVE)  ar_rain_render(&sc->rain, dst, bw, bh, rowpx, fmt, 1u);
    else if (mode == ARCADE_MODE_SNAKE)      ar_snake_render(&sc->snake, dst, bw, bh, rowpx, fmt);
    else if (mode == ARCADE_MODE_BREAKOUT)   ar_brk_render(&sc->brk, dst, bw, bh, rowpx, fmt);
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
