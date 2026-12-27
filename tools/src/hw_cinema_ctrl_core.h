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
 *      Reads fused Ver. 2.01 rec status (0x07E54C38 procam + 0x07E54C60 slot1;
 *      0=STANDBY, 1=START_PROC, 2=START_DELAY, 3=RECORDING, 4=STOP_PROC).
 *      Supports Steady ON (with 1 Hz keep-alive) & 1 Hz Pulse; strictly OFF on
 *      rec idle/stop, Playback (4/5/6), and Level 38 teardown.
 *   2. Auto Bokeh-Safe Hybrid Shutter (<= 1/800 s EFCS <-> >= 1/1000 s Pure e-Shutter):
 *      Live volatile Cetus IPC dual-PID setter:
 *        - PID_SET_SILENT_SHUTTER_MODE (0x40B1: 0=Mech/EFCS, 1=Elec)
 *        - PID_SET_SHUTTER_TYPE        (0x40CE: 0=Auto, 1=Mech/EFCS, 2=Elec)
 *      in STILLS mode (!rec && !flash) with 1/3-stop hysteresis (800..1000),
 *      live UXMB switch toasts, and exact original 0x40B1+0x40CE restore
 *      (including Auto=0) on disable / mode change / REC / L38 teardown.
 *   3. Thermal Shield v2 & Stealth LCD Dim — Real Volatile VDF Panel Brightness:
 *      Direct OSAL BB send-and-wait (appFw.so:0x034E552C -> dst 0x92840747,
 *      VDF 0x013D slope-off + VDF 0x011A LCD panel brightness): drops rear LCD
 *      to Sony's hardware power-save dim floor (level 1) at >= 48.0 C
 *      (hysteresis release <= 45.0 C) or via Stealth LCD: Dim, restoring the
 *      user's exact live PRM Monitor Brightness (levels 2..14) in Menu,
 *      Playback (4/5/6), Off, and L38 teardown (0 NVRAM writes!).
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

/* Feature 1: Real Physical Dual REC Tally LEDs:
 *   - Front Self-Timer / AF-Assist Red Lamp:
 *       (a) Direct PMIC OSAL sync 0x902801D4 via libObj.so:0x000C9A98 (5-byte
 *           {1, 0, 0, 0, 2}=ON 30 mA thermal-derated, {1, 0, 0, 0, 0}=OFF) --
 *           matches cpapp-b.bin:0x00870F44 and bypasses CP Movie-REC afled_inhibit
 *           (0x01AD402D) cleanly!
 *       (b) Companion UIPC 0x90B80904 slot=2 via libObj.so:0x000CA684
 *           ({2, 0, 3, 0}=ON, {2, 0, 2, 0}=OFF) for standby/non-inhibited sync.
 *   - Rear Bottom-Left Access LED (indctr.ko physID=2, GPIO 18:0, 0 CP inhibit!):
 *       Direct OSAL sync 0x004E013B via libObj.so:0x000C9A98 (64-byte cmdSetIndctr:
 *       msg[0]=2 CMD_SET_STATE, msg[2]=2 physID, msg[3]=1 ON / 0 OFF). */
#define HWCTRL_UIPC_AFLED_DST        0x90B80904u
#define HWCTRL_OSAL_AFLED_PMIC_DST   0x902801D4u /* Direct PMIC AFLED OSAL sync (cpapp 0x00870F44) */
#define HWCTRL_OSAL_INDCTR_DST       0x004E013Bu /* indctr.ko OSAL sync (libObj 0x000C9D2C) */
#define HWCTRL_INDCTR_CMD_SET_STATE  2u
#define HWCTRL_INDCTR_PHYS_REAR_ACC  2u          /* Rear bottom-left Access LED (GPIO 18:0) */
#define HWCTRL_AFLED_SLOT            2u          /* Isolated from AF-assist slots 0 and 1 */
#define HWCTRL_AFLED_LEVEL_OFF       2u          /* CP LUT[2] = 0  -> LED OFF */
#define HWCTRL_AFLED_LEVEL_ON        3u          /* CP LUT[3] = 35 -> PMIC 0x02 */
#define HWCTRL_AFLED_PMIC_OFF        0u          /* PMIC 0 mA -> Front Lamp OFF */
#define HWCTRL_AFLED_PMIC_ON         2u          /* PMIC 30 mA (4.4% derated) -> Front Lamp ON */
#define HWCTRL_TALLY_OFF             0u
#define HWCTRL_TALLY_BOTH_STEADY     1u          /* Front + Rear Access LEDs Steady */
#define HWCTRL_TALLY_BOTH_PULSE      2u          /* Front + Rear Access LEDs 1 Hz Pulse */
#define HWCTRL_TALLY_REAR_STEADY     3u          /* Rear Bottom-Left Access LED Steady */
#define HWCTRL_TALLY_FRONT_STEADY    4u          /* Front Self-Timer/AF Lamp Steady */
#define HWCTRL_TALLY_STEADY          HWCTRL_TALLY_BOTH_STEADY
#define HWCTRL_TALLY_PULSE           HWCTRL_TALLY_BOTH_PULSE
#define HWCTRL_TALLY_MODE_COUNT      5u
#define HWCTRL_TALLY_PULSE_HALF_MS   500u        /* 1 Hz: 500 ms ON / 500 ms OFF */
#define HWCTRL_TALLY_KEEPALIVE_MS    200u        /* 5 Hz Steady self-heal (beats SD-write LED clear) */
#define HWCTRL_TALLY_TEST_MS         300u        /* Clearly visible 300 ms dual-LED pulse test */

/* Feature 2: Auto Bokeh-Safe Hybrid Shutter (PID 0x40B1 + PID 0x40CE) */
#define HWCTRL_CETUS_CH_MAIN         0x90030001u
#define HWCTRL_CETUS_PKT_TYPE        0x05u
#define HWCTRL_CETUS_PKT_LEN         12u
#define HWCTRL_PID_SILENT_SHUTTER    0x40B1u /* 0=Mech/EFCS, 1=Elec (appFw:0x0352BDE4) */
#define HWCTRL_PID_SHUTTER_TYPE      0x40CEu /* 0=Auto, 1=Mech/EFCS, 2=Elec (appFw:0x03527E78) */
#define HWCTRL_SHUTTER_EFCS          0u /* Logical EFCS / Mechanical (<= 1/800 s or flash) */
#define HWCTRL_SHUTTER_ELEC          1u /* Logical Pure e-Shutter (>= 1/1000 s, round bokeh) */
#define HWCTRL_40CE_AUTO             0u /* PID 0x40CE wire value: Auto */
#define HWCTRL_40CE_MECH             1u /* PID 0x40CE wire value: Mechanical / EFCS */
#define HWCTRL_40CE_ELEC             2u /* PID 0x40CE wire value: Electronic Shutter */
#define HWCTRL_BOKEH_EFCS_DEN        800u  /* <= 1/800 s -> EFCS */
#define HWCTRL_BOKEH_ELEC_DEN        1000u /* >= 1/1000 s -> Pure Electronic Shutter */

/* Feature 3: Thermal Shield v2 & Stealth LCD Dim — Real Volatile VDF Panel Brightness
 * Verified from appFw.so:0x034E552C / 0x034E89A8 (0x013D) / 0x034E8280 & 0x034E84F8 (0x011A) */
#define HWCTRL_VDF_BB_DST            0x92840747u /* OSAL BB target for VDF panel brightness */
#define HWCTRL_VDF_HDR_MAGIC         0x200Du     /* LE bytes 0x0D, 0x20 */
#define HWCTRL_VDF_HDR_FLAGS         0x8001u     /* LE bytes 0x01, 0x80 */
#define HWCTRL_VDF_CMD_SLOPE         0x013Du     /* SET_DISP_BRIGHTNESS_SLOPE (10 bytes) */
#define HWCTRL_VDF_CMD_PANEL_BRIGHT  0x011Au     /* SET_PANEL_BRIGHTNESS (14 bytes) */
#define HWCTRL_VDF_SLOPE_LEN         10u
#define HWCTRL_VDF_BRIGHT_LEN        14u
#define HWCTRL_VDF_RX_LEN            12u
#define HWCTRL_VDF_PANEL_LCD         1u          /* Panel selector: 1=Rear LCD */
#define HWCTRL_LCD_LEVEL_DIM         1u          /* Sony power-save dim floor (0x034E8684, >0 never blanks!) */
#define HWCTRL_LCD_LEVEL_MIN_USER    2u          /* Manual -2 */
#define HWCTRL_LCD_LEVEL_NORMAL      6u          /* Manual 0 / Auto Normal */
#define HWCTRL_LCD_LEVEL_BRIGHT      10u         /* Manual +2 / Auto Bright / Force High */
#define HWCTRL_LCD_LEVEL_SUNNY       14u         /* Sunny Weather */
#define HWCTRL_LCD_LEVEL_MAX          14u
#define HWCTRL_LCD_SETTLE_REASSERT_MS 300u       /* Post-Menu-exit re-assert (beats Sony Menu-close restore) */
#define HWCTRL_LCD_KEEPALIVE_MS       1500u      /* Periodic re-assert while dimmed (beats Auto-Brightness) */
#define HWCTRL_THERM_ON_DC            480 /* 48.0 C engage threshold */
#define HWCTRL_THERM_OFF_DC          450 /* 45.0 C release threshold (3.0 C hysteresis) */
#define HWCTRL_TEMP_MIN_VALID_DC    (-200)
#define HWCTRL_TEMP_MAX_VALID_DC     950
#define HWCTRL_TEMP_INVALID_DC      (-32768)

/* Feature 4: Force 120 Hz EVF Lock (PID 0x40D4 + PID 0x40B8) */
#define HWCTRL_PID_STILL_HI_EE_FR    0x40D4u /* 0=60 Hz Standard, 1=120 Hz High */
#define HWCTRL_PID_EE_FR_BY_EVF      0x40B8u /* 0=Normal, 1=120 Hz High EVF */
#define HWCTRL_EVF_FR_60HZ           0u
#define HWCTRL_EVF_FR_120HZ          1u

/* Sony Ver. 2.01 System Modes (appFw.so:0x058625C0) & Live Recording States (0x0588B7F8) */
#define HWCTRL_SYSMODE_STILLS        2u
#define HWCTRL_SYSMODE_MOVIE         3u
#define HWCTRL_SYSMODE_PLAYBACK      4u /* 4=PLAY_STILL, 5=PLAY_MOVIE_STREAM, 6=THUMBNAIL */

/* LiveView Screen IDs (LCD 3:2 + EVF 4:3 + Focus Magnifier; excludes Menu/Fn/Dialogs/Playback) */
#define HWCTRL_LCD_SID_MASK          0x00805A2Du
#define HWCTRL_EVF_SID_MASK          0x01002412u
#define HWCTRL_MAG_SID_MASK          0x001F8000u

/* Hardware state machine transition events */
#define HWCTRL_EVT_NONE              0u
#define HWCTRL_EVT_THERM_ENGAGED     1u
#define HWCTRL_EVT_THERM_CLEARED     2u
#define HWCTRL_EVT_BOKEH_TO_ELEC     3u
#define HWCTRL_EVT_BOKEH_TO_EFCS     4u
#define HWCTRL_EVT_BOKEH_NOT_STILLS  5u
#define HWCTRL_EVT_STEALTH_ENGAGED   6u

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

/* Ver. 2.01 Direct PMIC Front Lamp OSAL sync payload for dst 0x902801D4
 * (cpapp-b.bin:0x00870F44 -- bypasses CP Movie-REC afled_inhibit 0x01AD402D!):
 *   byte[0] = 0x01 (SET), byte[1..3] = 0x00, byte[4] = pmic_lvl (2=30mA ON, 0=OFF) */
static inline void hwctrl_pack_afled_pmic(hw_u8 out[5], hw_u32 led_on) {
    out[0] = 1u;
    out[1] = 0u;
    out[2] = 0u;
    out[3] = 0u;
    out[4] = (hw_u8)((led_on != 0u) ? HWCTRL_AFLED_PMIC_ON : HWCTRL_AFLED_PMIC_OFF);
}

/* Ver. 2.01 Rear Bottom-Left Access LED OSAL sync payload for dst 0x004E013B
 * (libObj.so:0x000C9D2C cmdSetIndctr -> indctr.ko indR_set_state physID=2 GPIO 18:0):
 *   u32[0] = 2 (CMD_SET_STATE), u32[1] = 0 (ret), u32[2] = 2 (physID), u32[3] = 0/1 (OFF/ON) */
static inline void hwctrl_pack_indctr_rear(hw_u32 msg[16], hw_u32 led_on) {
    for (hw_u32 i = 0u; i < 16u; i++) msg[i] = 0u;
    msg[0] = HWCTRL_INDCTR_CMD_SET_STATE;
    msg[2] = HWCTRL_INDCTR_PHYS_REAR_ACC;
    msg[3] = (led_on != 0u) ? 1u : 0u;
}

static inline hw_u32 hwctrl_tally_uses_front(hw_u32 mode) {
    return (mode == HWCTRL_TALLY_BOTH_STEADY || mode == HWCTRL_TALLY_BOTH_PULSE ||
            mode == HWCTRL_TALLY_FRONT_STEADY) ? 1u : 0u;
}

static inline hw_u32 hwctrl_tally_uses_rear(hw_u32 mode) {
    return (mode == HWCTRL_TALLY_BOTH_STEADY || mode == HWCTRL_TALLY_BOTH_PULSE ||
            mode == HWCTRL_TALLY_REAR_STEADY) ? 1u : 0u;
}

/* Ver. 2.01 CamUserIf 12-byte volatile Cetus IPC packet for channel 0x90030001
 * (appFw.so:0x035358b8 -> cpapp-b.bin 0x00358ac4 / 0x003596cc / 0x00358910 / 0x003589c8):
 *   byte[0]    = 0x05 (type)
 *   byte[1]    = 0x00
 *   uint16[2]  = pid  (LE: 0x40B1, 0x40CE, 0x40D4, 0x40B8)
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

/* Ver. 2.01 VDF SET_DISP_BRIGHTNESS_SLOPE(OFF) 10-byte packet for dst 0x92840747
 * (appFw.so:0x034E89A8 called before 0x034E8280 / 0x034E84F8 via 0x034E552C):
 *   0D 20 | 3D 01 | 0A 00 | 01 80 | 00 01 */
static inline void hwctrl_pack_vdf_slope_off(hw_u8 pkt[10]) {
    pkt[0] = (hw_u8)(HWCTRL_VDF_HDR_MAGIC & 0xFFu);
    pkt[1] = (hw_u8)(HWCTRL_VDF_HDR_MAGIC >> 8u);
    pkt[2] = (hw_u8)(HWCTRL_VDF_CMD_SLOPE & 0xFFu);
    pkt[3] = (hw_u8)(HWCTRL_VDF_CMD_SLOPE >> 8u);
    pkt[4] = (hw_u8)HWCTRL_VDF_SLOPE_LEN;
    pkt[5] = 0u;
    pkt[6] = (hw_u8)(HWCTRL_VDF_HDR_FLAGS & 0xFFu);
    pkt[7] = (hw_u8)(HWCTRL_VDF_HDR_FLAGS >> 8u);
    pkt[8] = 0u;
    pkt[9] = 1u;
}

/* Ver. 2.01 VDF SET_PANEL_BRIGHTNESS(LCD, level) 14-byte packet for dst 0x92840747
 * (appFw.so:0x034E8280 / 0x034E84F8 -> CP 0x001CD090 -> VDF 0x9059000E):
 *   0D 20 | 1A 01 | 0E 00 | 01 80 | 01 0E 00 0E <level> 00
 * Strictly clamped to [1..14] so panel backlight is NEVER blanked (0) or out-of-range. */
static inline void hwctrl_pack_vdf_lcd_brightness(hw_u8 pkt[14], hw_u32 level) {
    hw_u32 clamped = level;
    if (clamped < HWCTRL_LCD_LEVEL_DIM) clamped = HWCTRL_LCD_LEVEL_DIM;
    if (clamped > HWCTRL_LCD_LEVEL_MAX) clamped = HWCTRL_LCD_LEVEL_MAX;
    pkt[0]  = (hw_u8)(HWCTRL_VDF_HDR_MAGIC & 0xFFu);
    pkt[1]  = (hw_u8)(HWCTRL_VDF_HDR_MAGIC >> 8u);
    pkt[2]  = (hw_u8)(HWCTRL_VDF_CMD_PANEL_BRIGHT & 0xFFu);
    pkt[3]  = (hw_u8)(HWCTRL_VDF_CMD_PANEL_BRIGHT >> 8u);
    pkt[4]  = (hw_u8)HWCTRL_VDF_BRIGHT_LEN;
    pkt[5]  = 0u;
    pkt[6]  = (hw_u8)(HWCTRL_VDF_HDR_FLAGS & 0xFFu);
    pkt[7]  = (hw_u8)(HWCTRL_VDF_HDR_FLAGS >> 8u);
    pkt[8]  = (hw_u8)HWCTRL_VDF_PANEL_LCD;
    pkt[9]  = (hw_u8)HWCTRL_VDF_BRIGHT_LEN;
    pkt[10] = 0u;
    pkt[11] = (hw_u8)HWCTRL_VDF_BRIGHT_LEN;
    pkt[12] = (hw_u8)clamped;
    pkt[13] = 0u;
}

/* Maps live Ver. 2.01 LCD PRM settings (appFw.so:0x034E8280) to exact VDF panel level (2..14):
 *   force_hi==1 -> 10; mode==0 (Auto): auto_lvl==1 ? 10 : 6; mode==2 (Sunny) -> 14;
 *   mode==1 (Manual): step 0..4 (-2..+2) -> 2, 4, 6, 8, 10; safe fallback -> 6. */
static inline hw_u32 hwctrl_resolve_user_lcd_level(hw_u32 mode, hw_u32 man_step,
                                                   hw_u32 auto_lvl, hw_u32 force_hi) {
    if (force_hi == 1u) return HWCTRL_LCD_LEVEL_BRIGHT;
    if (mode == 0u) return (auto_lvl == 1u) ? HWCTRL_LCD_LEVEL_BRIGHT : HWCTRL_LCD_LEVEL_NORMAL;
    if (mode == 2u) return HWCTRL_LCD_LEVEL_SUNNY;
    if (mode == 1u && man_step <= 4u) return (man_step + 1u) * 2u;
    return HWCTRL_LCD_LEVEL_NORMAL;
}

static inline hw_u32 hwctrl_shutter_to_40ce(hw_u32 sh_type) {
    return (sh_type != 0u) ? HWCTRL_40CE_ELEC : HWCTRL_40CE_MECH;
}

/* Ver. 2.01 PRM 1-based shutter enum decoders (verified appFw.so:0x018742A8..0x01B9030C):
 *   - 0x07E6F200 (EXTERN_VAL_SILENT_SHUTTER_MODE): 0=INVALID, 1=OFF, 2=ON
 *     -> wire PID 0x40B1: 0=EFCS/OFF, 1=Elec/ON
 *   - 0x07E6F220 (EXTERN_VAL_SHUTTER_TYPE): 0=INVALID, 1=AUTO, 2=MECHA, 3=ELEC
 *     -> wire PID 0x40CE: 0=Auto, 1=Mech/EFCS, 2=Elec */
static inline hw_u32 hwctrl_decode_prm_silent(hw_u32 prm_val) {
    return (prm_val == 2u) ? HWCTRL_SHUTTER_ELEC : HWCTRL_SHUTTER_EFCS;
}

static inline hw_u32 hwctrl_decode_prm_shutter_type(hw_u32 prm_val) {
    if (prm_val == 3u) return HWCTRL_40CE_ELEC;
    if (prm_val == 2u) return HWCTRL_40CE_MECH;
    return HWCTRL_40CE_AUTO;
}

/* =========================================================================
 * 2. Pure Integer Recording, Screen & Telemetry Helpers (0 FP!)
 * ========================================================================= */

static inline hw_u32 hwctrl_is_shoot_mode(hw_u32 sysmode) {
    return (sysmode == HWCTRL_SYSMODE_STILLS || sysmode == HWCTRL_SYSMODE_MOVIE) ? 1u : 0u;
}

/* Ver. 2.01 rec_status enum (appFw.so:0x01B34CA0 jump table [55,0,0,0,55] & 0x0588B7F8):
 *   0 = STANDBY
 *   1 = START_PROCESSING
 *   2 = RECORDING (master 0x07E54C20) / START_PROCESSING_DELAY (procam/slot1)
 *   3 = RECORDING (procam 0x07E54C38 & slot1 0x07E54C60)
 *   4 = STOP_PROCESSING */
static inline hw_u32 hwctrl_is_rec_active(hw_u32 rec_stat) {
    return (rec_stat == 1u || rec_stat == 2u || rec_stat == 3u) ? 1u : 0u;
}

/* Fuse Ver. 2.01 master movie_recording_status_t (0x07E54C20, 1708 callers) +
 * movie_recording_status_procam (0x07E54C38) + media_movie_recording_state_slot1_detail (0x07E54C60).
 * Priority: 3 (RECORDING) > 2 (REC/DELAY) > 1 (START_PROC) > 4 (STOP_PROC) > 0 (STANDBY). */
static inline hw_u32 hwctrl_fuse_rec_status3(hw_u32 master, hw_u32 procam, hw_u32 slot1) {
    if (master == 3u || procam == 3u || slot1 == 3u) return 3u;
    if (master == 2u || procam == 2u || slot1 == 2u) return 2u;
    if (master == 1u || procam == 1u || slot1 == 1u) return 1u;
    if (master == 4u || procam == 4u || slot1 == 4u) return 4u;
    return 0u;
}

static inline hw_u32 hwctrl_fuse_rec_status(hw_u32 procam, hw_u32 slot1) {
    return hwctrl_fuse_rec_status3(0u, procam, slot1);
}

static inline hw_u32 hwctrl_is_evf_sid(hw_u32 sid) {
    if (sid < 32u && (((HWCTRL_EVF_SID_MASK >> sid) & 1u) != 0u)) return 1u;
    return (sid == 226u) ? 1u : 0u;
}

static inline hw_u32 hwctrl_is_liveview_sid(hw_u32 sid) {
    if (sid < 32u && ((((HWCTRL_LCD_SID_MASK | HWCTRL_EVF_SID_MASK | HWCTRL_MAG_SID_MASK) >> sid) & 1u) != 0u)) {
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

/* Binary-verified Ver. 2.01 PRM_temperature_state_box (0x07E73728) & PRM_temperature_state_battery (0x07E73750):
 *   0=UNKNOWN, 1=NORMAL (cool standby!), 2=PREHIGH, 3=NEARHIGH, 4=HIGH. */
static inline hw_u32 hwctrl_decode_sony_temp_warn_201(hw_u32 box_state, hw_u32 batt_state) {
    hw_u32 b_lvl = (box_state  >= 2u && box_state  <= 4u) ? (box_state  - 1u) : 0u;
    hw_u32 t_lvl = (batt_state >= 2u && batt_state <= 4u) ? (batt_state - 1u) : 0u;
    return (b_lvl >= t_lvl) ? b_lvl : t_lvl;
}

static inline hw_i32 hwctrl_fuse_temp_dc(hw_i32 sysfs_dc, hw_i32 cmos_c, hw_i32 board_c) {
    hw_i32 best = HWCTRL_TEMP_INVALID_DC;
    if (sysfs_dc >= HWCTRL_TEMP_MIN_VALID_DC && sysfs_dc <= HWCTRL_TEMP_MAX_VALID_DC) {
        best = sysfs_dc;
    }
    if (cmos_c > 0 && cmos_c <= 95) {
        hw_i32 cd = cmos_c * 10;
        if (best == HWCTRL_TEMP_INVALID_DC || cd > best) best = cd;
    }
    if (board_c > 0 && board_c <= 95) {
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
    hw_u32 sysmode;           /* 2=STILLS, 3=MOVIE, 4=PLAY_STILL, 5=PLAY_MOVIE, 6=THUMB */
    hw_u32 rec_stat;          /* 0=STBY, 1=START_PROC, 2=START_DELAY, 3=RECORDING, 4=STOP_PROC */
    hw_u32 is_menu_open;      /* 1 when Menu/Fn/Dialog is visible */
    hw_u32 evf_active;        /* 1 when LiveView is currently routed to EVF (eye sensor) */
    hw_u32 tv_num;            /* shutter speed numerator (e.g. 1 for 1/1000) */
    hw_u32 tv_den;            /* shutter speed denominator (e.g. 1000 for 1/1000) */
    hw_u32 flash_active;      /* 1 when strobe/flash active or firing on S2 */
    hw_i32 temp_dc;           /* fused peak internal temperature in 0.1 C */
    hw_u32 sony_temp_warn;    /* native Sony thermal warn bit */
    hw_u32 cur_evf_fr;        /* live PRM_setting_finder_framerate (0=60Hz, 1=120Hz) */
    hw_u32 orig_shutter;      /* live PRM 0x07E6F200 (0x40B1: 0=EFCS, 1=Elec) */
    hw_u32 orig_shutter_anti; /* live PRM 0x07E6F220 (0x40CE: 0=Auto, 1=Mech/EFCS, 2=Elec) */
    hw_u32 user_lcd_level;    /* live resolved VDF LCD brightness level (2..14; 0=unknown -> 6) */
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
    /* Feature 1: Dual Physical REC Tally LEDs (Front PMIC/UIPC + Rear indctr.ko physID=2) */
    hw_u32 tally_hw_on;      /* last commanded Front LED state (0=OFF, 1=ON) */
    hw_u32 tally_rear_on;    /* last commanded Rear Access LED state (0=OFF, 1=ON) */
    hw_u32 tally_touched;    /* bit 0 = Front touched, bit 1 = Rear touched (ensures L38 OFF) */
    hw_u32 tally_pulse_arm;  /* 1 while pulse clock is running */
    hw_u64 tally_pulse_t0;   /* monotonic ms when recording started in pulse mode */
    hw_u64 tally_last_tx_ms; /* monotonic ms of last steady keep-alive refresh */

    /* Feature 2: Auto Bokeh-Safe Hybrid Shutter (PID 0x40B1 + PID 0x40CE) */
    hw_u32 bokeh_active;     /* 1 while we hold an active shutter override */
    hw_u32 bokeh_orig_type;  /* captured baseline 0x40B1 (0=EFCS, 1=Elec) */
    hw_u32 bokeh_orig_anti;  /* captured baseline 0x40CE (0=Auto, 1=Mech/EFCS, 2=Elec) */
    hw_u32 bokeh_hw_type;    /* last commanded logical/0x40B1 shutter type (0=EFCS, 1=Elec) */
    hw_u32 bokeh_hw_40ce;    /* last commanded 0x40CE wire value (0=Auto, 1=Mech/EFCS, 2=Elec) */
    hw_u32 bokeh_touched;    /* 1 if 0x40B1/0x40CE was ever modified */
    hw_u32 bokeh_announced;  /* 0 until first LiveView state toast emitted after enable */
    hw_u32 bokeh_warned_mov; /* 1 once Movie-mode reminder emitted on LiveView */

    /* Feature 3: Thermal Shield v2 & Stealth LCD Dim (VDF 0x013D + 0x011A) */
    hw_u32 therm_latched;    /* 48.0 C / 45.0 C hysteresis latch */
    hw_u32 lcd_hw_dimmed;    /* 1 while VDF LCD level=1 (DIM) is currently active */
    hw_u32 lcd_touched;      /* 1 if VDF panel brightness was ever modified */
    hw_u32 lcd_orig_level;   /* captured user VDF brightness level (2..14) before dim */
    hw_u32 lcd_last_sysmode; /* tracks Stills <-> Movie re-assertion while dimmed */
    hw_u32 lcd_last_evf;     /* tracks EVF -> LCD panel wake re-assertion while dimmed */
    hw_u32 lcd_reassert_done;/* 1 once +300 ms post-Menu-exit re-assert has fired */
    hw_u32 stealth_announced;/* 1 once LiveView Stealth Dim toast emitted */
    hw_u64 lcd_dim_start_ms; /* monotonic ms when lcd_hw_dimmed transitioned 0->1 */
    hw_u64 lcd_last_tx_ms;   /* monotonic ms of last VDF 0x011A dim write */

    /* Feature 4: Force 120 Hz EVF Lock (PID 0x40D4 + PID 0x40B8) */
    hw_u32 evf_hw_locked;    /* 1 while 120 Hz lock is asserted */
    hw_u32 evf_orig_fr;      /* captured baseline finder framerate (0 or 1) */
    hw_u32 evf_last_sysmode; /* tracks Stills <-> Movie re-assertion */
    hw_u32 evf_touched;      /* 1 if EVF PIDs were ever modified */
} hwctrl_fsm_t;

/* Desired hardware actions emitted by a single pure tick evaluation */
typedef struct {
    hw_u32 send_tally;       /* 1 -> send Front LED (PMIC 0x902801D4 + UIPC 0x90B80904) */
    hw_u32 tally_val;        /* 0=OFF, 1=ON */
    hw_u32 send_tally_rear;  /* 1 -> send Rear Bottom-Left Access LED (0x004E013B physID=2) */
    hw_u32 tally_rear_val;   /* 0=OFF, 1=ON */

    hw_u32 send_shutter;     /* 1 -> send Cetus PID 0x40B1 + PID 0x40CE */
    hw_u32 shutter_val;      /* 0x40B1 wire value: 0=EFCS, 1=Elec */
    hw_u32 shutter_40ce_val; /* 0x40CE wire value: 0=Auto, 1=Mech/EFCS, 2=Elec */

    hw_u32 send_backlight;   /* 1 -> send VDF 0x013D (slope off) + 0x011A (LCD brightness) */
    hw_u32 backlight_val;    /* VDF LCD brightness level: 1=DIM floor, 2..14=user normal */

    hw_u32 send_evf;         /* 1 -> send Cetus PID 0x40D4 + PID 0x40B8 */
    hw_u32 evf_val;          /* 0=60Hz, 1=120Hz */

    hw_u32 evt_therm;        /* HWCTRL_EVT_NONE / THERM_ENGAGED / THERM_CLEARED */
    hw_u32 evt_bokeh;        /* HWCTRL_EVT_NONE / BOKEH_TO_ELEC / BOKEH_TO_EFCS / NOT_STILLS */
    hw_u32 evt_stealth;      /* HWCTRL_EVT_NONE / STEALTH_ENGAGED */
} hwctrl_actions_t;

static inline void hwctrl_zero_bytes(void *p, hw_u32 n) {
    hw_u8 *b = (hw_u8 *)p;
    for (hw_u32 i = 0u; i < n; i++) b[i] = 0u;
}

static inline void hwctrl_fsm_reset(hwctrl_fsm_t *f) {
    if (!f) return;
    hwctrl_zero_bytes(f, (hw_u32)sizeof(*f));
}

/* Feature 1 pure evaluator: Dual Physical REC Tally LEDs */
static inline hw_u32 hwctrl_eval_tally_want(hwctrl_fsm_t *f,
                                            hw_u32 tally_mode,
                                            const hwctrl_sensors_t *s,
                                            hw_u32 shutdown) {
    hw_u32 rec = hwctrl_is_rec_active(s->rec_stat);
    /* Mandatory Safety Invariant:
     *   - Strictly OFF on shutdown (L38 teardown), tally_mode==OFF, rec_stat idle/stop (0/4),
     *     Playback (4/5/6), or Boot/Init (0/1).
     *   - Only lights during active recording (1/2/3) in shooting modes (Movie=3 or Stills=2). */
    hw_u32 mode_shoot = hwctrl_is_shoot_mode(s->sysmode);
    if (shutdown != 0u || tally_mode == HWCTRL_TALLY_OFF ||
        tally_mode >= HWCTRL_TALLY_MODE_COUNT || rec == 0u || !mode_shoot) {
        f->tally_pulse_arm = 0u;
        return 0u;
    }
    if (tally_mode == HWCTRL_TALLY_BOTH_PULSE) {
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
    return 1u; /* BOTH_STEADY / REAR_STEADY / FRONT_STEADY */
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
     * 1. Dual Physical REC Tally LEDs (Front PMIC/UIPC + Rear Access physID=2)
     * --------------------------------------------------------------------- */
    hw_u32 want_any   = hwctrl_eval_tally_want(f, cfg->tally_mode, s, shutdown);
    hw_u32 want_front = (want_any != 0u && hwctrl_tally_uses_front(cfg->tally_mode)) ? 1u : 0u;
    hw_u32 want_rear  = (want_any != 0u && hwctrl_tally_uses_rear(cfg->tally_mode))  ? 1u : 0u;
    if (shutdown != 0u) {
        if (f->tally_hw_on != 0u || (f->tally_touched & 1u) != 0u) {
            out->send_tally = 1u;
            out->tally_val  = 0u;
            f->tally_hw_on  = 0u;
        }
        if (f->tally_rear_on != 0u || (f->tally_touched & 2u) != 0u) {
            out->send_tally_rear = 1u;
            out->tally_rear_val  = 0u;
            f->tally_rear_on     = 0u;
        }
        f->tally_touched    = 0u;
        f->tally_last_tx_ms = s->now_ms;
    } else {
        hw_u32 steady_mode = (cfg->tally_mode == HWCTRL_TALLY_BOTH_STEADY ||
                              cfg->tally_mode == HWCTRL_TALLY_REAR_STEADY ||
                              cfg->tally_mode == HWCTRL_TALLY_FRONT_STEADY) ? 1u : 0u;
        hw_u32 keepalive_due = (steady_mode && want_any != 0u &&
                                s->now_ms >= f->tally_last_tx_ms &&
                                (s->now_ms - f->tally_last_tx_ms) >= (hw_u64)HWCTRL_TALLY_KEEPALIVE_MS) ? 1u : 0u;
        hw_u32 tx_any = 0u;
        if (want_front != f->tally_hw_on || (keepalive_due && want_front != 0u)) {
            out->send_tally = 1u;
            out->tally_val  = want_front;
            f->tally_hw_on  = want_front;
            if (want_front != 0u) f->tally_touched |= 1u;
            tx_any = 1u;
        }
        if (want_rear != f->tally_rear_on || (keepalive_due && want_rear != 0u)) {
            out->send_tally_rear = 1u;
            out->tally_rear_val  = want_rear;
            f->tally_rear_on     = want_rear;
            if (want_rear != 0u) f->tally_touched |= 2u;
            tx_any = 1u;
        }
        if (tx_any) f->tally_last_tx_ms = s->now_ms;
    }

    /* ---------------------------------------------------------------------
     * 2. Auto Bokeh-Safe Hybrid Shutter (PID 0x40B1 + PID 0x40CE)
     * --------------------------------------------------------------------- */
    hw_u32 rec = hwctrl_is_rec_active(s->rec_stat);
    if (shutdown != 0u || cfg->bokeh_en == 0u) {
        if (f->bokeh_active != 0u || f->bokeh_touched != 0u) {
            if (f->bokeh_hw_type != f->bokeh_orig_type || f->bokeh_hw_40ce != f->bokeh_orig_anti) {
                out->send_shutter     = 1u;
                out->shutter_val      = f->bokeh_orig_type;
                out->shutter_40ce_val = f->bokeh_orig_anti;
                f->bokeh_hw_type      = f->bokeh_orig_type;
                f->bokeh_hw_40ce      = f->bokeh_orig_anti;
            }
            f->bokeh_active  = 0u;
            f->bokeh_touched = 0u;
        }
        f->bokeh_announced  = 0u;
        f->bokeh_warned_mov = 0u;
    } else if (s->is_menu_open != 0u) {
        /* Defer Bokeh shutter switches & toasts while Menu is open so live toasts
         * never expire invisibly behind the menu! */
    } else if (s->sysmode == HWCTRL_SYSMODE_STILLS && rec == 0u) {
        f->bokeh_warned_mov = 0u;
        if (f->bokeh_active == 0u) {
            /* Capture user's original baseline shutter settings before first override */
            hw_u32 o40b1 = (s->orig_shutter <= 1u) ? s->orig_shutter : HWCTRL_SHUTTER_EFCS;
            hw_u32 o40ce = (s->orig_shutter_anti <= HWCTRL_40CE_ELEC)
                               ? s->orig_shutter_anti
                               : hwctrl_shutter_to_40ce(o40b1);
            f->bokeh_orig_type = o40b1;
            f->bokeh_orig_anti = o40ce;
            /* Effective current mode is Elec if either 0x40B1==1 or 0x40CE==2 */
            f->bokeh_hw_type   = (o40b1 == HWCTRL_SHUTTER_ELEC || o40ce == HWCTRL_40CE_ELEC)
                                     ? HWCTRL_SHUTTER_ELEC
                                     : HWCTRL_SHUTTER_EFCS;
            f->bokeh_hw_40ce   = o40ce;
            f->bokeh_active    = 1u;
        }
        hw_u32 want_sh   = hwctrl_eval_bokeh_want(s->tv_num, s->tv_den, s->flash_active, f->bokeh_hw_type);
        hw_u32 want_40ce = hwctrl_shutter_to_40ce(want_sh);
        hw_u32 first_lv  = (f->bokeh_announced == 0u) ? 1u : 0u;
        if (want_sh != f->bokeh_hw_type) {
            out->send_shutter     = 1u;
            out->shutter_val      = want_sh;
            out->shutter_40ce_val = want_40ce;
            f->bokeh_hw_type      = want_sh;
            f->bokeh_hw_40ce      = want_40ce;
            f->bokeh_touched      = 1u;
            f->bokeh_announced    = 1u;
            out->evt_bokeh        = (want_sh == HWCTRL_SHUTTER_ELEC) ? HWCTRL_EVT_BOKEH_TO_ELEC
                                                                     : HWCTRL_EVT_BOKEH_TO_EFCS;
        } else if (first_lv) {
            /* First LiveView tick after arming: announce live state clearly even if already
             * in the desired shutter type (e.g. already in Electronic Shutter!), and enforce
             * deterministic 0x40CE if baseline was mismatched (e.g. Silent=0 while 40CE=2). */
            f->bokeh_announced = 1u;
            if (f->bokeh_hw_40ce != want_40ce && f->bokeh_hw_40ce != HWCTRL_40CE_AUTO) {
                out->send_shutter     = 1u;
                out->shutter_val      = want_sh;
                out->shutter_40ce_val = want_40ce;
                f->bokeh_hw_40ce      = want_40ce;
                f->bokeh_touched      = 1u;
            }
            out->evt_bokeh = (want_sh == HWCTRL_SHUTTER_ELEC) ? HWCTRL_EVT_BOKEH_TO_ELEC
                                                              : HWCTRL_EVT_BOKEH_TO_EFCS;
        }
    } else {
        /* Left STILLS (e.g. Movie / Playback / Recording): cleanly restore user baseline */
        if (f->bokeh_active != 0u &&
            (f->bokeh_hw_type != f->bokeh_orig_type || f->bokeh_hw_40ce != f->bokeh_orig_anti)) {
            out->send_shutter     = 1u;
            out->shutter_val      = f->bokeh_orig_type;
            out->shutter_40ce_val = f->bokeh_orig_anti;
            f->bokeh_hw_type      = f->bokeh_orig_type;
            f->bokeh_hw_40ce      = f->bokeh_orig_anti;
        }
        if (s->sysmode == HWCTRL_SYSMODE_MOVIE && rec == 0u && f->bokeh_warned_mov == 0u) {
            f->bokeh_warned_mov = 1u;
            out->evt_bokeh      = HWCTRL_EVT_BOKEH_NOT_STILLS;
        }
    }

    /* ---------------------------------------------------------------------
     * 3. Thermal Shield v2 & Stealth LCD Dim — Real Volatile VDF Panel Brightness
     * --------------------------------------------------------------------- */
    hw_u32 live_user_lvl = (s->user_lcd_level >= HWCTRL_LCD_LEVEL_MIN_USER &&
                            s->user_lcd_level <= HWCTRL_LCD_LEVEL_MAX)
                               ? s->user_lcd_level
                               : 0u;
    hw_u32 saved_orig_lvl = (f->lcd_orig_level >= HWCTRL_LCD_LEVEL_MIN_USER &&
                             f->lcd_orig_level <= HWCTRL_LCD_LEVEL_MAX)
                                ? f->lcd_orig_level
                                : HWCTRL_LCD_LEVEL_NORMAL;
    hw_u32 restore_lvl = (live_user_lvl != 0u) ? live_user_lvl : saved_orig_lvl;

    if (shutdown != 0u) {
        f->therm_latched     = 0u;
        f->stealth_announced = 0u;
        f->lcd_reassert_done = 0u;
        if (f->lcd_hw_dimmed != 0u || f->lcd_touched != 0u) {
            out->send_backlight = 1u;
            out->backlight_val  = restore_lvl;
            f->lcd_hw_dimmed    = 0u;
            f->lcd_touched      = 0u;
            f->lcd_last_tx_ms   = s->now_ms;
        }
    } else {
        out->evt_therm = hwctrl_eval_therm_step(f, cfg->therm_dim_en, s->temp_dc, s->sony_temp_warn);
        if (cfg->stealth_dim == 0u) f->stealth_announced = 0u;
        /* Menu-safe & Playback-safe: temporarily restore user's exact brightness while
         * Menu/Fn is open or outside shooting modes (Playback 4/5/6, Boot/Init 0/1). */
        hw_u32 want_dim = ((f->therm_latched != 0u || cfg->stealth_dim != 0u) &&
                           s->is_menu_open == 0u && hwctrl_is_shoot_mode(s->sysmode)) ? 1u : 0u;
        if (want_dim != f->lcd_hw_dimmed) {
            if (want_dim != 0u) {
                f->lcd_orig_level    = (live_user_lvl != 0u) ? live_user_lvl : HWCTRL_LCD_LEVEL_NORMAL;
                f->lcd_last_sysmode  = s->sysmode;
                f->lcd_last_evf      = s->evf_active;
                f->lcd_dim_start_ms  = s->now_ms;
                f->lcd_last_tx_ms    = s->now_ms;
                f->lcd_reassert_done = 0u;
                out->send_backlight  = 1u;
                out->backlight_val   = HWCTRL_LCD_LEVEL_DIM;
                if (cfg->stealth_dim != 0u && f->stealth_announced == 0u) {
                    f->stealth_announced = 1u;
                    out->evt_stealth     = HWCTRL_EVT_STEALTH_ENGAGED;
                }
            } else {
                out->send_backlight  = 1u;
                out->backlight_val   = restore_lvl;
                f->lcd_last_tx_ms    = s->now_ms;
                f->lcd_reassert_done = 0u;
            }
            f->lcd_hw_dimmed = want_dim;
            f->lcd_touched   = 1u;
        } else if (want_dim != 0u) {
            /* Re-assert dim floor:
             *   1) +300 ms post-Menu-exit settle (defeats Sony's MainMenu->LiveView brightness restore!)
             *   2) Every 1500 ms keep-alive (defeats Sony's Auto-Brightness ambient loop!)
             *   3) Stills <-> Movie mode switch or EVF -> LCD eye-sensor wake */
            hw_u32 post_menu_reassert = (f->lcd_reassert_done == 0u &&
                                         s->now_ms >= f->lcd_dim_start_ms &&
                                         (s->now_ms - f->lcd_dim_start_ms) >= (hw_u64)HWCTRL_LCD_SETTLE_REASSERT_MS) ? 1u : 0u;
            hw_u32 keepalive_reassert = (s->now_ms >= f->lcd_last_tx_ms &&
                                         (s->now_ms - f->lcd_last_tx_ms) >= (hw_u64)HWCTRL_LCD_KEEPALIVE_MS) ? 1u : 0u;
            if (post_menu_reassert || keepalive_reassert ||
                s->sysmode != f->lcd_last_sysmode || (f->lcd_last_evf != 0u && s->evf_active == 0u)) {
                out->send_backlight = 1u;
                out->backlight_val  = HWCTRL_LCD_LEVEL_DIM;
                f->lcd_last_tx_ms   = s->now_ms;
                if (post_menu_reassert) f->lcd_reassert_done = 1u;
            }
            f->lcd_last_sysmode = s->sysmode;
            f->lcd_last_evf     = s->evf_active;
        } else {
            f->lcd_last_evf = s->evf_active;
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
    if (f && (f->tally_hw_on != 0u || f->tally_rear_on != 0u || f->bokeh_active != 0u ||
              f->bokeh_touched != 0u || f->lcd_hw_dimmed != 0u || f->evf_hw_locked != 0u)) {
        return 1u;
    }
    return 0u;
}

#ifdef __cplusplus
}
#endif

#endif /* WAVE32_HW_CINEMA_CTRL_CORE_H */
