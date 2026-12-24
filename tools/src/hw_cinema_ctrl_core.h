/*
 * hw_cinema_ctrl_core.h — Pure Freestanding Integer Core for Wave 32:
 *                         Hardware Cinema Control (`hw_cinema_ctrl_c2_v1`,
 *                         Levels 36/37/38, Cinema Lab Tab 0 G01 #15 of 18)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Four 100%-GO Zero-CP-Patch Volatile Hardware Controls:
 *   1. Real Physical Front REC Tally Lamp (Front AF/Self-Timer LED, physID=5):
 *      Direct isolated slot=2 UIPC 0x90B80904 via libObj.so:0x000CA684
 *      ({2, 0, 3, 0}=ON 4.4% thermal-derated PMIC current, {2, 0, 2, 0}=OFF).
 *      Supports Steady ON & 1 Hz Pulse; strictly OFF on rec idle, Playback,
 *      menu-safe idle, and Level 38 teardown.
 *   2. Auto Bokeh-Safe Hybrid Shutter (<= 1/800 s EFCS <-> >= 1/1000 s Pure e-Shutter):
 *      Live volatile Cetus IPC PID_SET_SHUTTER_TYPE (0x40CE, 0=EFCS, 1=Elec)
 *      in STILLS mode (!rec && !flash) with 1/3-stop hysteresis (800..1000)
 *      and clean original shutter-type restore on disable / L38 teardown.
 *   3. Thermal Shield v2 — Proactive LCD Backlight Dim (PID 0x404D):
 *      Fuses Linux thermal_zone0..3 + appFw CMOS/Board thermistors; drops LCD
 *      backlight cleanly at >= 48.0 C (hysteresis release <= 45.0 C) or via
 *      manual Stealth Dim LCD toggle (auto-undims in Menu & on L38 teardown).
 *   4. Force 120 Hz EVF Lock (PID 0x40D4 + PID 0x40B8):
 *      Locks EVF High Frame Rate (120 Hz) via volatile Cetus IPC with clean
 *      original finder-framerate restore on disable / L38 teardown.
 *
 * Strictly freestanding C11:
 *   - 0 FP/SIMD arithmetic or registers (-mgeneral-regs-only)
 *   - 0 libc, 0 libm, 0 dynamic heap, 0 ADRP, 0 ARMv8.1 LSE
 *   - 0 B AP RX cave, 0 B CP RX cave, 0 libObj vtable hooks
 *   - 0 NVRAM writes, 0 NAND writes, 0 paid licenses, 0 PII / serials
 */
#ifndef WAVE32_HW_CINEMA_CTRL_CORE_H
#define WAVE32_HW_CINEMA_CTRL_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  hw_u8;
typedef int8_t   hw_i8;
typedef uint16_t hw_u16;
typedef int16_t  hw_i16;
typedef uint32_t hw_u32;
typedef int32_t  hw_i32;
#ifndef HOST_TEST
typedef unsigned long      hw_u64;
typedef long               hw_i64;
#else
typedef unsigned long long hw_u64;
typedef long long          hw_i64;
#endif

/* UXMB v1 priority toast bus source ID for hw_cinema_ctrl_c2_v1 */
#ifndef UX_SRC_HWCTRL
#define UX_SRC_HWCTRL                31u
#endif

/* Level 37 PIC block identity */
#define HWCTRL_MAGIC                 0x43574843u /* 'CHWC' */
#define HWCTRL_VERSION               1u
#define HWCTRL_NROWS                 8u

/* 8 Native Menu Rows (Exclusive dead donor leaf 0x05A19C10, didx=0x0174, aliases 1281..1288) */
#define HWCTRL_ROW_TALLY             0u /* Front Tally: Off / Steady / Pulse */
#define HWCTRL_ROW_BOKEH             1u /* Bokeh Shutter: Off / Auto >1/1000 */
#define HWCTRL_ROW_THERMAL           2u /* Thermal Dim: Off / Auto 48C */
#define HWCTRL_ROW_STEALTH           3u /* Stealth LCD: Off / Dim */
#define HWCTRL_ROW_EVF120            4u /* Force 120Hz EVF: Off / On */
#define HWCTRL_ROW_PRESET_ALL        5u /* Cinema Preset: All On */
#define HWCTRL_ROW_TALLY_TEST        6u /* Tally Pulse Test */
#define HWCTRL_ROW_ALL_OFF           7u /* All Controls: Off */

/* Feature 1: Real Physical Front REC Tally Lamp (Isolated CP slot=2, UIPC 0x90B80904) */
#define HWCTRL_UIPC_AFLED_DST        0x90B80904u
#define HWCTRL_AFLED_SLOT            2u /* Isolated from AF-assist slots 0 and 1! */
#define HWCTRL_AFLED_LEVEL_OFF       2u /* CP LUT[2] = 0  -> LED OFF */
#define HWCTRL_AFLED_LEVEL_ON        3u /* CP LUT[3] = 35 -> PMIC 0x02 = 4.4% derated */
#define HWCTRL_TALLY_OFF             0u
#define HWCTRL_TALLY_STEADY          1u
#define HWCTRL_TALLY_PULSE           2u
#define HWCTRL_TALLY_MODE_COUNT      3u
#define HWCTRL_TALLY_PULSE_HALF_MS   500u /* 1 Hz: 500 ms ON / 500 ms OFF */
#define HWCTRL_TALLY_TEST_MS         150u /* Safe 150 ms diagnostic blink */

/* Feature 2: Auto Bokeh-Safe Hybrid Shutter (PID_SET_SHUTTER_TYPE = 0x40CE) */
#define HWCTRL_CETUS_CH_MAIN         0x90030001u
#define HWCTRL_CETUS_PKT_TYPE        0x05u
#define HWCTRL_CETUS_PKT_LEN         12u
#define HWCTRL_PID_SHUTTER_TYPE      0x40CEu
#define HWCTRL_SHUTTER_EFCS          0u /* Mechanical / EFCS (<= 1/800 s or flash) */
#define HWCTRL_SHUTTER_ELEC          1u /* Pure e-Shutter (>= 1/1000 s, round bokeh) */
#define HWCTRL_BOKEH_EFCS_DEN        800u  /* <= 1/800 s -> EFCS */
#define HWCTRL_BOKEH_ELEC_DEN        1000u /* >= 1/1000 s -> Pure Electronic Shutter */

/* Feature 3: Thermal Shield v2 — Proactive LCD Backlight Dim (PID 0x404D) */
#define HWCTRL_PID_AUTO_BACKLIGHT    0x404Du
#define HWCTRL_BACKLIGHT_DIM         0u /* Dimmed / power-save backlight */
#define HWCTRL_BACKLIGHT_NORMAL      1u /* Stock Ver. 2.01 CP boot default */
#define HWCTRL_THERM_ON_DC           480 /* 48.0 C engage threshold */
#define HWCTRL_THERM_OFF_DC          450 /* 45.0 C release threshold (3.0 C hysteresis) */
#define HWCTRL_TEMP_MIN_VALID_DC    (-200)
#define HWCTRL_TEMP_MAX_VALID_DC     1200
#define HWCTRL_TEMP_INVALID_DC      (-32768)

/* Feature 4: Force 120 Hz EVF Lock (PID 0x40D4 + PID 0x40B8) */
#define HWCTRL_PID_STILL_HI_EE_FR    0x40D4u /* 0=60 Hz Standard, 1=120 Hz High */
#define HWCTRL_PID_EE_FR_BY_EVF      0x40B8u /* 0=Normal, 1=120 Hz High EVF */
#define HWCTRL_EVF_FR_60HZ           0u
#define HWCTRL_EVF_FR_120HZ          1u

/* Sony Ver. 2.01 System Modes & Live Recording States */
#define HWCTRL_SYSMODE_STILLS        2u
#define HWCTRL_SYSMODE_MOVIE         3u
#define HWCTRL_SYSMODE_PLAYBACK      4u

/* LiveView Screen IDs (LCD 3:2 + EVF 4:3; excludes Menu/Fn/Dialogs/Playback) */
#define HWCTRL_LCD_SID_MASK          0x00805A2Du
#define HWCTRL_EVF_SID_MASK          0x01002412u

/* Hardware state machine transition events */
#define HWCTRL_EVT_NONE              0u
#define HWCTRL_EVT_THERM_ENGAGED     1u
#define HWCTRL_EVT_THERM_CLEARED     2u
#define HWCTRL_EVT_BOKEH_TO_ELEC     3u
#define HWCTRL_EVT_BOKEH_TO_EFCS     4u

/* =========================================================================
 * 1. Exact Wire Packet Builders (100% Ver. 2.01 Binary-Verified Layouts)
 * ========================================================================= */

/* Ver. 2.01 Front AF/Self-Timer LED UIPC payload for channel 0x90B80904
 * (cpapp-b.bin:0x00870b2c CAM_AFLED_UIPC_RCV -> 0x01aa4168[slot=2]):
 *   byte[0]    = slot (2 = strictly isolated from AF-assist slots 0 & 1)
 *   byte[1]    = 0 (padding)
 *   uint16[2]  = level (3 = ON -> LUT[3]=35 -> PMIC 0x02 = 4.4%, 2 = OFF -> 0) */
static inline void hwctrl_pack_afled_uipc(hw_u8 out[4], hw_u32 led_on) {
    hw_u16 lvl = (led_on != 0u) ? (hw_u16)HWCTRL_AFLED_LEVEL_ON : (hw_u16)HWCTRL_AFLED_LEVEL_OFF;
    out[0] = (hw_u8)HWCTRL_AFLED_SLOT;
    out[1] = 0u;
    out[2] = (hw_u8)(lvl & 0xFFu);
    out[3] = (hw_u8)(lvl >> 8u);
}

/* Ver. 2.01 CamUserIf 12-byte volatile Cetus IPC packet for channel 0x90030001
 * (appFw.so:0x035358b8 -> cpapp-b.bin 0x003596cc / 0x0035524c / 0x00358910 / 0x003589c8):
 *   byte[0]    = 0x05 (type)
 *   byte[1]    = 0x00
 *   uint16[2]  = pid  (LE: 0x40CE, 0x404D, 0x40D4, 0x40B8)
 *   uint32[4]  = 0    (volatile seq=0)
 *   byte[8]    = val  (payload u8)
 *   byte[9..11]= 0 */
static inline void hwctrl_pack_cetus_u8(hw_u8 pkt[12], hw_u16 pid, hw_u8 val) {
    for (hw_u32 i = 0u; i < HWCTRL_CETUS_PKT_LEN; i++) pkt[i] = 0u;
    pkt[0] = (hw_u8)HWCTRL_CETUS_PKT_TYPE;
    pkt[2] = (hw_u8)(pid & 0xFFu);
    pkt[3] = (hw_u8)(pid >> 8u);
    pkt[8] = val;
}

/* =========================================================================
 * 2. Pure Integer Recording, Screen & Telemetry Helpers (0 FP!)
 * ========================================================================= */

/* Ver. 2.01 rec_status (0x0285C1E0 -> 0x07E54C38):
 * 0=STANDBY, 1=START_PROC, 2=RECORDING, 3=STOP_PROC, 4=START_DELAY. */
static inline hw_u32 hwctrl_is_rec_active(hw_u32 rec_stat) {
    return (rec_stat == 1u || rec_stat == 2u) ? 1u : 0u;
}

static inline hw_u32 hwctrl_is_liveview_sid(hw_u32 sid) {
    if (sid < 32u && ((((HWCTRL_LCD_SID_MASK | HWCTRL_EVF_SID_MASK) >> sid) & 1u) != 0u)) {
        return 1u;
    }
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

/* Lock-free Ver. 2.01 ScreenManager z-order top Screen ID resolver */
static inline hw_u32 hwctrl_resolve_scrmgr_top_sid(const volatile hw_u64 *view9,
                                                   const volatile hw_u64 *ctrl3,
                                                   const volatile hw_u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4B7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        hw_u32 s2 = sid3[2];
        return (s2 < 0x4B7u && !hwctrl_is_liveview_sid(s2)) ? s2 : 0x4B7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        hw_u32 s1 = sid3[1];
        return (s1 < 0x4B7u && !hwctrl_is_liveview_sid(s1)) ? s1 : 0x31Au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        hw_u32 s0 = sid3[0];
        return (s0 < 0x4B7u && !hwctrl_is_liveview_sid(s0)) ? s0 : 0x2E1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4B7u;
}

static inline int hwctrl_parse_sysfs_i32(const char *buf, hw_u32 len, hw_i32 *out_val) {
    if (!buf || !out_val || len == 0u) return 0;
    hw_u32 i = 0u;
    while (i < len && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\r' || buf[i] == '\n')) i++;
    if (i >= len) return 0;
    int neg = 0;
    if (buf[i] == '-') { neg = 1; i++; }
    else if (buf[i] == '+') { i++; }
    hw_i64 acc = 0;
    int any = 0;
    while (i < len && buf[i] >= '0' && buf[i] <= '9') {
        acc = acc * 10 + (hw_i64)(buf[i] - '0');
        if (acc > 2000000000LL) return 0;
        any = 1;
        i++;
    }
    if (!any) return 0;
    if (neg) acc = -acc;
    *out_val = (hw_i32)acc;
    return 1;
}

static inline hw_i32 hwctrl_sysfs_temp_to_dc(hw_i32 raw_val) {
    hw_i32 dc;
    if (raw_val >= 1000 || raw_val <= -1000) {
        dc = (raw_val >= 0) ? ((raw_val + 50) / 100) : ((raw_val - 50) / 100);
    } else {
        dc = raw_val * 10;
    }
    if (dc < HWCTRL_TEMP_MIN_VALID_DC || dc > HWCTRL_TEMP_MAX_VALID_DC) {
        return HWCTRL_TEMP_INVALID_DC;
    }
    return dc;
}

static inline hw_i32 hwctrl_fuse_temp_dc(hw_i32 sysfs_dc, hw_i32 cmos_c, hw_i32 board_c) {
    hw_i32 best = HWCTRL_TEMP_INVALID_DC;
    if (sysfs_dc >= HWCTRL_TEMP_MIN_VALID_DC && sysfs_dc <= HWCTRL_TEMP_MAX_VALID_DC) {
        best = sysfs_dc;
    }
    if (cmos_c > 0 && cmos_c <= 120) {
        hw_i32 cd = cmos_c * 10;
        if (best == HWCTRL_TEMP_INVALID_DC || cd > best) best = cd;
    }
    if (board_c > 0 && board_c <= 120) {
        hw_i32 bd = board_c * 10;
        if (best == HWCTRL_TEMP_INVALID_DC || bd > best) best = bd;
    }
    return best;
}

/* =========================================================================
 * 3. Deterministic State Machines for All 4 Hardware Breakthroughs
 * ========================================================================= */

/* Live hardware sensor snapshot fed into pure deterministic evaluator */
typedef struct {
    hw_u64 now_ms;
    hw_u32 sysmode;       /* 2=STILLS, 3=MOVIE, 4=PLAYBACK */
    hw_u32 rec_stat;      /* 0=STBY, 1=START, 2=REC, 3=STOP, 4=DELAY */
    hw_u32 is_menu_open;  /* 1 when Menu/Fn/Dialog is visible */
    hw_u32 tv_num;        /* shutter speed numerator (e.g. 1 for 1/1000) */
    hw_u32 tv_den;        /* shutter speed denominator (e.g. 1000 for 1/1000) */
    hw_u32 flash_active;  /* 1 when strobe/flash active or firing on S2 */
    hw_i32 temp_dc;       /* fused peak internal temperature in 0.1 C */
    hw_u32 sony_temp_warn;/* native Sony thermal warn bit */
    hw_u32 cur_evf_fr;    /* live PRM_setting_finder_framerate (0=60Hz, 1=120Hz) */
    hw_u32 orig_shutter;  /* baseline user shutter type (0=EFCS, 1=Elec) */
} hwctrl_sensors_t;

/* User configuration (all default OFF -> zero unsolicited hardware changes on load!) */
typedef struct {
    hw_u32 tally_mode;    /* 0=Off, 1=Steady, 2=1Hz Pulse */
    hw_u32 bokeh_en;      /* 0=Off, 1=Auto Hybrid <=1/800 EFCS <-> >=1/1000 Elec */
    hw_u32 therm_dim_en;  /* 0=Off, 1=Auto 48.0 C / 45.0 C LCD Backlight Dim */
    hw_u32 stealth_dim;   /* 0=Off, 1=Manual Stealth Dim LCD */
    hw_u32 evf_120_en;    /* 0=Off, 1=Force 120 Hz EVF Lock */
} hwctrl_cfg_t;

/* Persistent volatile hardware-actuator state & clean-restore tracking */
typedef struct {
    /* Feature 1: Front REC Tally LED (slot=2) */
    hw_u32 tally_hw_on;      /* last commanded LED state (0=OFF, 1=ON) */
    hw_u32 tally_touched;    /* 1 if slot=2 was ever turned ON (ensures teardown OFF) */
    hw_u32 tally_pulse_arm;  /* 1 while pulse clock is running */
    hw_u64 tally_pulse_t0;   /* monotonic ms when recording started in pulse mode */

    /* Feature 2: Auto Bokeh-Safe Hybrid Shutter (PID 0x40CE) */
    hw_u32 bokeh_active;     /* 1 while we hold an active shutter override */
    hw_u32 bokeh_orig_type;  /* captured user shutter type before override (0=EFCS) */
    hw_u32 bokeh_hw_type;    /* last commanded shutter type (0=EFCS, 1=Elec) */

    /* Feature 3: Thermal Shield v2 LCD Backlight Dim (PID 0x404D) */
    hw_u32 therm_latched;    /* 48.0 C / 45.0 C hysteresis latch */
    hw_u32 lcd_hw_dimmed;    /* 1 while PID 0x404D=0 (DIM) is currently active */
    hw_u32 lcd_touched;      /* 1 if PID 0x404D was ever modified */

    /* Feature 4: Force 120 Hz EVF Lock (PID 0x40D4 / 0x40B8) */
    hw_u32 evf_hw_locked;    /* 1 while 120 Hz lock is asserted */
    hw_u32 evf_orig_fr;      /* captured baseline finder framerate (0 or 1) */
    hw_u32 evf_last_sysmode; /* tracks Stills <-> Movie re-assertion */
    hw_u32 evf_touched;      /* 1 if EVF PIDs were ever modified */
} hwctrl_fsm_t;

/* Desired hardware actions emitted by a single pure tick evaluation */
typedef struct {
    hw_u32 send_tally;       /* 1 -> send UIPC 0x90B80904 slot=2 */
    hw_u32 tally_val;        /* 0=OFF (lvl=2), 1=ON (lvl=3) */

    hw_u32 send_shutter;     /* 1 -> send Cetus PID 0x40CE */
    hw_u32 shutter_val;      /* 0=EFCS, 1=Elec */

    hw_u32 send_backlight;   /* 1 -> send Cetus PID 0x404D */
    hw_u32 backlight_val;    /* 0=DIM, 1=NORMAL */

    hw_u32 send_evf;         /* 1 -> send Cetus PID 0x40D4 + PID 0x40B8 */
    hw_u32 evf_val;          /* 0=60Hz, 1=120Hz */

    hw_u32 evt_therm;        /* HWCTRL_EVT_NONE / THERM_ENGAGED / THERM_CLEARED */
    hw_u32 evt_bokeh;        /* HWCTRL_EVT_NONE / BOKEH_TO_ELEC / BOKEH_TO_EFCS */
} hwctrl_actions_t;

static inline void hwctrl_zero_bytes(void *p, hw_u32 n) {
    hw_u8 *b = (hw_u8 *)p;
    for (hw_u32 i = 0u; i < n; i++) b[i] = 0u;
}

static inline void hwctrl_fsm_reset(hwctrl_fsm_t *f) {
    if (!f) return;
    hwctrl_zero_bytes(f, (hw_u32)sizeof(*f));
}

/* Feature 1 pure evaluator: Front REC Tally Lamp */
static inline hw_u32 hwctrl_eval_tally_want(hwctrl_fsm_t *f,
                                            hw_u32 tally_mode,
                                            const hwctrl_sensors_t *s,
                                            hw_u32 shutdown) {
    hw_u32 rec = hwctrl_is_rec_active(s->rec_stat);
    /* Mandatory Safety Invariant:
     *   - Strictly OFF on shutdown (L38 teardown), tally_mode==OFF, rec_stat idle (0/3/4),
     *     Playback (sysmode==4), Boot/Unknown (sysmode==0), or idle Menu screen!
     *   - Only lights during active recording in shooting modes (Movie=3 or Stills Quick-Rec=2). */
    hw_u32 mode_shoot = (s->sysmode == HWCTRL_SYSMODE_MOVIE || s->sysmode == HWCTRL_SYSMODE_STILLS) ? 1u : 0u;
    if (shutdown != 0u || tally_mode == HWCTRL_TALLY_OFF || rec == 0u || !mode_shoot) {
        f->tally_pulse_arm = 0u;
        return 0u;
    }
    if (tally_mode == HWCTRL_TALLY_STEADY) {
        f->tally_pulse_arm = 0u;
        return 1u;
    }
    if (tally_mode == HWCTRL_TALLY_PULSE) {
        if (f->tally_pulse_arm == 0u) {
            f->tally_pulse_arm = 1u;
            f->tally_pulse_t0  = s->now_ms;
            return 1u; /* Start pulse cycle immediately ON so REC cue is instant! */
        }
        hw_u64 dt = (s->now_ms >= f->tally_pulse_t0) ? (s->now_ms - f->tally_pulse_t0) : 0ULL;
        hw_u64 half_cycles = dt / (hw_u64)HWCTRL_TALLY_PULSE_HALF_MS;
        return ((half_cycles & 1ULL) == 0ULL) ? 1u : 0u;
    }
    f->tally_pulse_arm = 0u;
    return 0u;
}

/* Feature 2 pure evaluator: Auto Bokeh-Safe Hybrid Shutter (1/3-stop hysteresis 1/800 <-> 1/1000) */
static inline hw_u32 hwctrl_eval_bokeh_want(hw_u32 tv_num, hw_u32 tv_den,
                                            hw_u32 flash_active, hw_u32 cur_type) {
    /* Flash sync strictly requires EFCS (0)! */
    if (flash_active != 0u) return HWCTRL_SHUTTER_EFCS;
    /* Invalid or Bulb shutter speed (0/0): hold current state safely */
    if (tv_num == 0u || tv_den == 0u) return (cur_type != 0u) ? HWCTRL_SHUTTER_ELEC : HWCTRL_SHUTTER_EFCS;

    /* Pure 64-bit integer comparison: zero FP, zero overflow, zero rounding error!
     *   Speed >= 1/1000 s  <=>  num/den <= 1/1000  <=>  den >= 1000 * num  -> Pure e-Shutter (1)
     *   Speed <= 1/800  s  <=>  num/den >= 1/800   <=>  den <=  800 * num  -> EFCS (0)
     *   Deadband (1/801..1/999): preserve cur_type (1/3-stop hysteresis, zero chatter!) */
    hw_u64 lhs = (hw_u64)tv_den;
    hw_u64 hi  = (hw_u64)HWCTRL_BOKEH_ELEC_DEN * (hw_u64)tv_num;
    hw_u64 lo  = (hw_u64)HWCTRL_BOKEH_EFCS_DEN * (hw_u64)tv_num;
    if (lhs >= hi) return HWCTRL_SHUTTER_ELEC;
    if (lhs <= lo) return HWCTRL_SHUTTER_EFCS;
    return (cur_type != 0u) ? HWCTRL_SHUTTER_ELEC : HWCTRL_SHUTTER_EFCS;
}

/* Feature 3 pure evaluator: Thermal Shield v2 (48.0 C engage / 45.0 C clear + manual Stealth Dim) */
static inline hw_u32 hwctrl_eval_therm_step(hwctrl_fsm_t *f, hw_u32 auto_en,
                                            hw_i32 temp_dc, hw_u32 sony_warn) {
    if (auto_en == 0u) {
        if (f->therm_latched != 0u) {
            f->therm_latched = 0u;
            return HWCTRL_EVT_THERM_CLEARED;
        }
        return HWCTRL_EVT_NONE;
    }
    if (temp_dc == HWCTRL_TEMP_INVALID_DC) {
        if (sony_warn != 0u && f->therm_latched == 0u) {
            f->therm_latched = 1u;
            return HWCTRL_EVT_THERM_ENGAGED;
        }
        return HWCTRL_EVT_NONE;
    }
    if (f->therm_latched == 0u) {
        if (temp_dc >= HWCTRL_THERM_ON_DC || (sony_warn != 0u && temp_dc > HWCTRL_THERM_OFF_DC)) {
            f->therm_latched = 1u;
            return HWCTRL_EVT_THERM_ENGAGED;
        }
    } else {
        if (temp_dc <= HWCTRL_THERM_OFF_DC && sony_warn == 0u) {
            f->therm_latched = 0u;
            return HWCTRL_EVT_THERM_CLEARED;
        }
    }
    return HWCTRL_EVT_NONE;
}

/* Unified single-tick pure state machine step across all 4 hardware controls.
 * Produces exact idempotent hardware actions (zero redundant IPC chatter!). */
static inline void hwctrl_fsm_step(hwctrl_fsm_t *f,
                                   const hwctrl_cfg_t *cfg,
                                   const hwctrl_sensors_t *s,
                                   hw_u32 shutdown,
                                   hwctrl_actions_t *out) {
    hwctrl_zero_bytes(out, (hw_u32)sizeof(*out));
    if (!f || !cfg || !s) return;

    /* ---------------------------------------------------------------------
     * 1. Real Physical Front REC Tally Lamp (slot=2, UIPC 0x90B80904)
     * --------------------------------------------------------------------- */
    hw_u32 want_led = hwctrl_eval_tally_want(f, cfg->tally_mode, s, shutdown);
    if (shutdown != 0u) {
        if (f->tally_hw_on != 0u || f->tally_touched != 0u) {
            out->send_tally = 1u;
            out->tally_val  = 0u;
            f->tally_hw_on  = 0u;
            f->tally_touched = 0u;
        }
    } else if (want_led != f->tally_hw_on) {
        out->send_tally = 1u;
        out->tally_val  = want_led;
        f->tally_hw_on  = want_led;
        if (want_led != 0u) f->tally_touched = 1u;
    }

    /* ---------------------------------------------------------------------
     * 2. Auto Bokeh-Safe Hybrid Shutter (PID_SET_SHUTTER_TYPE 0x40CE)
     * --------------------------------------------------------------------- */
    hw_u32 rec = hwctrl_is_rec_active(s->rec_stat);
    if (shutdown != 0u || cfg->bokeh_en == 0u) {
        if (f->bokeh_active != 0u) {
            if (f->bokeh_hw_type != f->bokeh_orig_type) {
                out->send_shutter = 1u;
                out->shutter_val  = f->bokeh_orig_type;
                f->bokeh_hw_type  = f->bokeh_orig_type;
            }
            f->bokeh_active = 0u;
        }
    } else if (s->sysmode == HWCTRL_SYSMODE_STILLS && rec == 0u) {
        if (f->bokeh_active == 0u) {
            /* Capture user's original baseline shutter type before first override */
            f->bokeh_orig_type = (s->orig_shutter <= 1u) ? s->orig_shutter : HWCTRL_SHUTTER_EFCS;
            f->bokeh_hw_type   = f->bokeh_orig_type;
            f->bokeh_active    = 1u;
        }
        hw_u32 want_sh = hwctrl_eval_bokeh_want(s->tv_num, s->tv_den, s->flash_active, f->bokeh_hw_type);
        if (want_sh != f->bokeh_hw_type) {
            out->send_shutter = 1u;
            out->shutter_val  = want_sh;
            f->bokeh_hw_type  = want_sh;
            out->evt_bokeh    = (want_sh == HWCTRL_SHUTTER_ELEC) ? HWCTRL_EVT_BOKEH_TO_ELEC
                                                                 : HWCTRL_EVT_BOKEH_TO_EFCS;
        }
    } else {
        /* Left STILLS (e.g. Movie / Playback / Recording): cleanly restore user baseline */
        if (f->bokeh_active != 0u && f->bokeh_hw_type != f->bokeh_orig_type) {
            out->send_shutter = 1u;
            out->shutter_val  = f->bokeh_orig_type;
            f->bokeh_hw_type  = f->bokeh_orig_type;
        }
    }

    /* ---------------------------------------------------------------------
     * 3. Thermal Shield v2 — Proactive LCD Backlight Dim (PID 0x404D)
     * --------------------------------------------------------------------- */
    if (shutdown != 0u) {
        f->therm_latched = 0u;
        if (f->lcd_hw_dimmed != 0u || f->lcd_touched != 0u) {
            out->send_backlight = 1u;
            out->backlight_val  = HWCTRL_BACKLIGHT_NORMAL;
            f->lcd_hw_dimmed    = 0u;
            f->lcd_touched      = 0u;
        }
    } else {
        out->evt_therm = hwctrl_eval_therm_step(f, cfg->therm_dim_en, s->temp_dc, s->sony_temp_warn);
        /* Menu-safe: temporarily restore normal brightness while Menu/Fn is open so UI stays legible! */
        hw_u32 want_dim = ((f->therm_latched != 0u || cfg->stealth_dim != 0u) &&
                           s->is_menu_open == 0u && s->sysmode != HWCTRL_SYSMODE_PLAYBACK) ? 1u : 0u;
        if (want_dim != f->lcd_hw_dimmed) {
            out->send_backlight = 1u;
            out->backlight_val  = want_dim ? HWCTRL_BACKLIGHT_DIM : HWCTRL_BACKLIGHT_NORMAL;
            f->lcd_hw_dimmed    = want_dim;
            f->lcd_touched      = 1u;
        }
    }

    /* ---------------------------------------------------------------------
     * 4. Force 120 Hz EVF Lock (PID 0x40D4 + PID 0x40B8)
     * --------------------------------------------------------------------- */
    if (shutdown != 0u || cfg->evf_120_en == 0u) {
        if (f->evf_hw_locked != 0u || f->evf_touched != 0u) {
            out->send_evf    = 1u;
            out->evf_val     = (f->evf_orig_fr <= 1u) ? f->evf_orig_fr : HWCTRL_EVF_FR_60HZ;
            f->evf_hw_locked = 0u;
            f->evf_touched   = 0u;
        }
    } else {
        if (f->evf_hw_locked == 0u) {
            f->evf_orig_fr      = (s->cur_evf_fr <= 1u) ? s->cur_evf_fr : HWCTRL_EVF_FR_60HZ;
            f->evf_hw_locked    = 1u;
            f->evf_touched      = 1u;
            f->evf_last_sysmode = s->sysmode;
            out->send_evf       = 1u;
            out->evf_val        = HWCTRL_EVF_FR_120HZ;
        } else if (s->sysmode != f->evf_last_sysmode &&
                   (s->sysmode == HWCTRL_SYSMODE_STILLS || s->sysmode == HWCTRL_SYSMODE_MOVIE)) {
            /* Re-assert volatile 120 Hz lock on Stills <-> Movie mode change */
            f->evf_last_sysmode = s->sysmode;
            out->send_evf       = 1u;
            out->evf_val        = HWCTRL_EVF_FR_120HZ;
        }
    }
}

/* True if any of the 4 controls is armed or any HW state needs active monitoring/restoring */
static inline hw_u32 hwctrl_any_active(const hwctrl_cfg_t *cfg, const hwctrl_fsm_t *f) {
    if (cfg && (cfg->tally_mode != 0u || cfg->bokeh_en != 0u ||
                cfg->therm_dim_en != 0u || cfg->stealth_dim != 0u || cfg->evf_120_en != 0u)) {
        return 1u;
    }
    if (f && (f->tally_hw_on != 0u || f->bokeh_active != 0u ||
              f->lcd_hw_dimmed != 0u || f->evf_hw_locked != 0u)) {
        return 1u;
    }
    return 0u;
}

#ifdef __cplusplus
}
#endif

#endif /* WAVE32_HW_CINEMA_CTRL_CORE_H */
