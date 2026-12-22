/*
 * cinema_hud_pro.h — Wave 19 Cinema Optics Telemetry Pro HUD & Fixed-Point DoF Engine
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) — 100% Read-Only Telemetry, Volatile RAM-Only
 *
 * All Ver. 2.01 appFw.so offsets below are statically proven from the master 611-entry
 * INFRA_NOTIFY dispatcher jump table (appFw + 0x4b8df18) and its 4-instruction read-only
 * adrp+add+ret model_data getters (model_data base 0x7e504d8).
 *
 * Strict Runtime Invariants:
 *   - 100% PIC AArch64 Cortex-A53, 0 ADRP, 0 ADR, 0 ARMv8.1 LSE, 0 .data/.bss/.rodata
 *   - 0 libc, 0 floating-point (pure 64-bit integer fixed-point optical math)
 *   - 0 NVRAM / flash writes, 0 IBIS writes, strictly READ-ONLY telemetry sampling
 *   - Strictly obeys y >= 52 (zero writes to Sony top bar y = 0..51)
 *   - Strictly suppresses (0 pixels written) when DISP == NO_INFO (1) or MONITOR_OFF (6)
 *     or when top screen ID is not an active LiveView shooting screen!
 */
#ifndef CINEMA_HUD_PRO_H
#define CINEMA_HUD_PRO_H

typedef unsigned char      chp_u8;
typedef unsigned short     chp_u16;
typedef unsigned int       chp_u32;
typedef signed int         chp_s32;
typedef unsigned long long chp_u64;
typedef signed long long   chp_s64;

/* =========================================================================
 * Verified Sony ILCE-7CM2 Ver. 2.01 appFw.so Read-Only Telemetry Offsets
 * ========================================================================= */
/* 1. Lens Focal Length (INFRA_NOTIFY 0x126 @ 0x2de4038 & 0x1d9 @ 0x2de5c50) */
#define CHP_GETTER_FOCAL_MM       0x28805a8u
#define CHP_OFF_FOCAL_MM          0x7eaf728u /* u32: physical focal length (mm) */
#define CHP_GETTER_FOCAL_35MM     0x28805d0u
#define CHP_OFF_FOCAL_35MM        0x7eaf748u /* u32: 35mm-equivalent focal length (mm) */

/* 2. Lens Aperture (INFRA_NOTIFY 0x099/0x1a3 -> 0x2dd497c -> 0x2560474, 0x1d2 cine iris) */
#define CHP_GETTER_APERTURE_FNO   0x286432cu
#define CHP_OFF_APERTURE_FNO      0x7e69db8u /* u16: aperture f-number * 10 (e.g. 28 = f/2.8) */
#define CHP_GETTER_APERTURE_MIN   0x2864354u
#define CHP_OFF_APERTURE_MIN      0x7e69dd0u /* u16: min f-number * 10 */
#define CHP_GETTER_APERTURE_MAX   0x286437cu
#define CHP_OFF_APERTURE_MAX      0x7e69de8u /* u16: max f-number * 10 */
#define CHP_GETTER_CINE_IRIS      0x2896338u
#define CHP_OFF_CINE_IRIS         0x7f03288u /* u32: cine T/F iris (INFRA_NOTIFY 0x1d2) */

/* 3. Focus Distance & Encoder (INFRA_NOTIFY 0x1d5 @ 0x2de4e24 & 0x104 @ 0x2ddf7f8) */
#define CHP_GETTER_FOCUS_DIST_MM  0x287a8b8u
#define CHP_OFF_FOCUS_DIST_MM     0x7e829d8u /* s32: focus distance in mm (0x7fffffff = INF) */
#define CHP_GETTER_FOCUS_POS_CUR  0x287a890u
#define CHP_OFF_FOCUS_POS_CUR     0x7e829b8u /* u32: current lens focus encoder position */
#define CHP_GETTER_FOCUS_POS_MAX  0x287a868u
#define CHP_OFF_FOCUS_POS_MAX     0x7e82998u /* u32: max lens focus encoder position */
#define CHP_GETTER_FOLLOW_FOC_CUR 0x2899238u
#define CHP_OFF_FOLLOW_FOC_CUR    0x7f410b0u /* u16: follow-focus position (INFRA_NOTIFY 0x1fe) */

/* 4. Imager & BIONZ XR Board Temperature (INFRA_NOTIFY 0x203 @ 0x2df5c38 & 0x204 @ 0x2df5d44) */
#define CHP_GETTER_IMAGER_TEMP_C  0x287ae30u
#define CHP_OFF_IMAGER_TEMP_C     0x7e82e90u /* s32: CMOS imager temp in deg C (0x7fffffff = invalid) */
#define CHP_GETTER_BOARD_TEMP_C   0x287ae58u
#define CHP_OFF_BOARD_TEMP_C      0x7e82eb0u /* s32: BIONZ XR main board temp in deg C */
#define CHP_GETTER_TEMP_STATE_BOX 0x286cf78u
#define CHP_OFF_TEMP_STATE_BOX    0x7e73728u /* u32: box thermal warning state (0=ok, >0=warn) */
#define CHP_GETTER_TEMP_STATE_BAT 0x286cfa0u
#define CHP_OFF_TEMP_STATE_BAT    0x7e73750u /* u32: battery thermal warning state */
#define CHP_GETTER_TEMP_WARN_MAIN 0x285fb58u
#define CHP_OFF_TEMP_WARN_MAIN    0x7e5df90u /* u32: main board heat warn (INFRA_NOTIFY 0x249) */
#define CHP_GETTER_HEAT_COUNTDOWN 0x285fb80u
#define CHP_OFF_HEAT_COUNTDOWN    0x7e5dfb8u /* u32: thermal countdown seconds (INFRA_NOTIFY 0x074) */

/* 5. Battery Percentage & Voltage (INFRA_NOTIFY 0x0db @ 0x2dda3a4 & 0x1f1 @ 0x2dda9dc) */
#define CHP_GETTER_BATT_REMAIN    0x28783e0u
#define CHP_OFF_BATT_REMAIN       0x7e80a50u /* s32: battery remaining % (0..100, -1 = invalid) */
#define CHP_GETTER_BATT_VOLT_MV   0x2864ee4u
#define CHP_OFF_BATT_VOLT_MV      0x7e6b790u /* u32: battery voltage in mV (e.g. 7820 = 7.82V) */
#define CHP_GETTER_DCIN_VOLT_MV   0x2864e1cu
#define CHP_OFF_DCIN_VOLT_MV      0x7e6b6e8u /* u32: USB-PD / DC-in voltage in mV */

/* 6. Digital Level Pitch & Roll (IDs 0x0f91..0x0f94, verified @ 0x2668e0c) */
#define CHP_GETTER_LEVEL_ROLL     0x287a570u
#define CHP_OFF_LEVEL_ROLL        0x7e82720u /* s32: camera body roll angle (degrees) */
#define CHP_GETTER_LEVEL_PITCH    0x287a598u
#define CHP_OFF_LEVEL_PITCH       0x7e82758u /* s32: camera body pitch angle (degrees) */
#define CHP_GETTER_LEVEL_PITCH_Y  0x287a5c0u
#define CHP_OFF_LEVEL_PITCH_Y     0x7e82778u /* s32: pitch-Y angle (degrees) */
#define CHP_GETTER_LEVEL_PITCH_Z  0x287a5e8u
#define CHP_OFF_LEVEL_PITCH_Z     0x7e82798u /* s32: pitch-Z angle (degrees) */

/* 7. DISP Mode (No Disp. Info), Sensor Crop & Active Screen State */
#define CHP_GETTER_DISP_STILL_MON 0x286f8b4u
#define CHP_OFF_DISP_STILL_MON    0x7e76d70u /* u32: 0=ALL, 1=NO_INFO, 2=HIST, 3=LVL, 4=H+L, 5=VF, 6=OFF */
#define CHP_GETTER_DISP_MOVIE_MON 0x286f9ccu
#define CHP_OFF_DISP_MOVIE_MON    0x7e76e50u /* u32: movie LCD DISP mode */
#define CHP_GETTER_DISP_STILL_EVF 0x2875cf8u
#define CHP_OFF_DISP_STILL_EVF    0x7e7c508u /* u32: still EVF DISP mode */
#define CHP_GETTER_DISP_MOVIE_EVF 0x2875d20u
#define CHP_OFF_DISP_MOVIE_EVF    0x7e7c528u /* u32: movie EVF DISP mode */
#define CHP_OFF_SYSMODE           0x7e5d428u /* u32: 2 = Stills, 3 = Movie */
#define CHP_OFF_APSC_MODE         0x7e6e9a8u /* u32: 0 = Full-Frame, 1 = APS-C / Super35 */
#define CHP_OFF_DISPLAY_OUT       0x7eaf260u /* u32: 0 = EVF, 1 = LCD */
#define CHP_FN_GET_TOP_SCREEN_ID  0x1e4bd4cu
#define CHP_LIVEVIEW_MASK_LCD     0x00805A2Du
#define CHP_LIVEVIEW_MASK_EVF     0x01002412u

/* DISP mode enum values (verified from VAL_disp_mode_* string table in appFw.so) */
#define CHP_DISP_ALL_INFO         0u
#define CHP_DISP_NO_INFO          1u
#define CHP_DISP_HISTOGRAM        2u
#define CHP_DISP_LEVEL            3u
#define CHP_DISP_HISTOGRAM_LEVEL  4u
#define CHP_DISP_FOR_VIEWFINDER   5u
#define CHP_DISP_MONITOR_OFF      6u

/* Optical DoF constants */
#define CHP_COC_FF_UM             30u          /* 0.030 mm Full-Frame Circle of Confusion */
#define CHP_COC_APSC_UM           19u          /* 0.019 mm APS-C / Super35 Circle of Confusion */
#define CHP_DIST_INF_MM           0x7fffffffu  /* Infinity sentinel (matches appFw 0x7e829d8) */
#define CHP_TEMP_INVALID          0x7fffffff   /* Invalid temp sentinel (matches appFw 0x7e82e90) */

/* Safe HUD drawing region invariant: strictly y >= 52 (top Sony bar is y = 0..51) */
#define CHP_SAFE_Y_MIN            52u

/* Pixel format targets (Sony OffBitmap LCD/EVF buffers) */
#define CHP_FMT_RGBA4444          0u
#define CHP_FMT_ABGR8888          1u

/* Read-only live camera telemetry snapshot */
struct chp_telemetry {
    chp_u32 focal_mm;         /* Physical lens focal length (mm) */
    chp_u32 focal_35mm;       /* 35mm-equivalent focal length (mm) */
    chp_u16 aperture_x10;     /* Aperture f-number * 10 (e.g. 14 = f/1.4, 28 = f/2.8) */
    chp_u16 apsc_mode;        /* 0 = Full-Frame (CoC 0.030mm), 1 = APS-C (CoC 0.019mm) */
    chp_u32 focus_dist_mm;    /* Focus distance in mm (CHP_DIST_INF_MM = infinity) */
    chp_u32 focus_pos_cur;    /* Lens focus encoder position */
    chp_u32 focus_pos_max;    /* Lens focus encoder max */
    chp_s32 imager_temp_c;    /* CMOS sensor temp (deg C, CHP_TEMP_INVALID if unavailable) */
    chp_s32 board_temp_c;     /* BIONZ XR board temp (deg C, CHP_TEMP_INVALID if unavailable) */
    chp_u32 temp_warn_box;    /* 0 = normal, >0 = thermal warning active */
    chp_s32 batt_pct;         /* Battery remaining % (0..100, -1 if unavailable) */
    chp_u32 batt_mv;          /* Battery voltage in mV (0 if unavailable) */
    chp_s32 pitch_deg;        /* Digital level pitch (degrees, clamped -90..+90) */
    chp_s32 roll_deg;         /* Digital level roll (degrees, clamped -180..+180) */
    chp_u32 disp_mode;        /* Active DISP mode (1 = NO_INFO -> suppress HUD!) */
    chp_u32 sysmode;          /* 2 = Stills, 3 = Movie */
    chp_u32 display_out;      /* 0 = EVF, 1 = LCD */
    chp_u32 top_screen_id;    /* Current ScreenManager top screen ID (0..31) */
};

/* Pure 64-bit integer Optical Depth-of-Field calculation output */
struct chp_dof_result {
    chp_u32 hyperfocal_mm;    /* Hyperfocal distance H (mm) */
    chp_u32 near_mm;          /* Near sharp focus limit (mm) */
    chp_u32 far_mm;           /* Far sharp focus limit (mm, CHP_DIST_INF_MM = infinity) */
    chp_u32 total_dof_mm;     /* Total depth of field (mm, CHP_DIST_INF_MM = infinity) */
    chp_u32 coc_um;           /* Circle of Confusion used (30 or 19 um) */
    chp_u8  valid;            /* 1 if focal_mm > 0 and aperture_x10 > 0, else 0 */
    chp_u8  is_hyperfocal;    /* 1 if focus_dist_mm >= hyperfocal_mm (far == INF) */
    chp_u16 pad;
};

/* Framebuffer descriptor for OffBitmap HUD overlay rendering */
struct chp_canvas {
    void   *pixels;           /* Base pointer to RGBA4444 (u16*) or ABGR8888 (u32*) buffer */
    chp_u32 width;            /* Framebuffer width in pixels (e.g. 640 or 720 or 1024) */
    chp_u32 height;           /* Framebuffer height in pixels (e.g. 480) */
    chp_u32 stride_px;        /* Row stride in pixels (>= width) */
    chp_u32 fmt;              /* CHP_FMT_RGBA4444 or CHP_FMT_ABGR8888 */
};

/* Core API */
void    chp_sample_from_appfw(const chp_u8 *appfw_base, chp_u32 top_screen_id, struct chp_telemetry *out);
int     chp_should_render(const struct chp_telemetry *t);
void    chp_calc_dof(chp_u32 focal_mm, chp_u16 aperture_x10, chp_u32 focus_dist_mm,
                     chp_u32 coc_um, struct chp_dof_result *out);
chp_u32 chp_dist_to_tape_x(chp_u32 dist_mm, chp_u32 x0, chp_u32 span_w);
chp_u32 chp_render_hud(const struct chp_canvas *cv, const struct chp_telemetry *t,
                       const struct chp_dof_result *dof_opt);

#endif /* CINEMA_HUD_PRO_H */
