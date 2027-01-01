/*
 * menu_icons_ux_core.h — Pure Freestanding Core for Wave 33 Custom Menu Icons & Daily UX Craft
 *                        (`menu_icons_ux_c2_v1`, Sony ILCE-7CM2 Ver. 2.01, ARMv8.0 Cortex-A53)
 *
 * 100% RAM-Only, 0 NVRAM, 0 NAND, 0 FP/SIMD, 0 libc, 0 syscalls — compiles identically
 * under AArch64 freestanding PIC (-mgeneral-regs-only) and Host x86_64 / QEMU AArch64 tests.
 *
 * Capabilities:
 *   1. Bespoke Cinema Lab Icon Mapper: 50 curated Ver. 2.01 70x60 UXC icon IDs covering
 *      Container cid=0x008 ("Cinema Lab"), all 16 G01 leaves, all 18 G02 leaves, and all 15
 *      Wave 33 + Wave 46-54 G03 Pro Lab leaves (returning 0 for stock Sony leaves so stock menus stay 100% native).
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

#include "natv_card_bus.h"

typedef unsigned char      uxer_u8;
typedef unsigned short     uxer_u16;
typedef unsigned int       uxer_u32;
typedef int                uxer_i32;
typedef unsigned long long uxer_u64;
typedef long long          uxer_i64;
typedef __UINTPTR_TYPE__   uxer_uintptr;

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

/* Wave 41 NATV Surface, Accent & Meter Palette (RGBA4444) */
#define UXER_C_NATV_GOLD             0xFA2Fu     /* #F5A623 Warm Gold */
#define UXER_C_NATV_TEAL             0x1C9Fu     /* #10C890 Emerald Teal */
#define UXER_C_NATV_CYAN             0x3BEFu     /* #38BDF8 Optics Cyan */
#define UXER_C_NATV_WARN             0xF45Fu     /* #F43F5E Crimson Alert */
#define UXER_C_NATV_SLATE            0xCDEFu     /* #CBD5E1 Neutral Slate */
#define UXER_C_CARD_BG               0x112Eu     /* Deep frosted obsidian glass */
#define UXER_C_CARD_HDR              0x123Fu     /* Header tray */
#define UXER_C_CARD_FOOT             0x011Fu     /* Key-hint footer tray */
#define UXER_C_CARD_FRAME            0x456Fu     /* Subtle 1px bezel */
#define UXER_C_CARD_DIV              0x234Fu     /* Hairline divider */
#define UXER_C_TEXT_DIM              0x9ABFu     /* Muted secondary / hint text */
#define UXER_C_BLACK                 0x000Fu     /* Pure opaque black (QR dark modules) */
#define UXER_C_METER_BG              0x223Fu     /* Recessed meter track */
#define UXER_C_METER_G               0x2D7Fu     /* Meter nominal green */
#define UXER_C_METER_Y               0xFB2Fu     /* Meter headroom amber */
#define UXER_C_METER_R               0xF34Fu     /* Meter peak crimson */

/* Wave 41 NATV Physical Key Codes (Ver. 2.01 libObj.so InfraInput singleton) */
#define UXER_PHY_KEY_CENTER          0x1ACu
#define UXER_PHY_KEY_LEFT            0x015u
#define UXER_PHY_KEY_RIGHT           0x1AFu
#define UXER_PHY_KEY_UP              0x003u
#define UXER_PHY_KEY_DOWN            0x030u
#define UXER_PHY_KEY_MENU            0x1ABu
#define UXER_PHY_KEY_TRASH           0x1F8u

/* Physical Key Held Bitmask & Edge-Trigger Debounce */
#define UXER_KM_CENTER               (1u << 0)
#define UXER_KM_LEFT                 (1u << 1)
#define UXER_KM_RIGHT                (1u << 2)
#define UXER_KM_UP                   (1u << 3)
#define UXER_KM_DOWN                 (1u << 4)
#define UXER_KM_MENU                 (1u << 5)
#define UXER_KM_TRASH                (1u << 6)
#define UXER_NATV_KEY_DEBOUNCE_MS    120u

/* Ver. 2.01 Logical Event IDs neutralized while a NATV card captures them on LiveView */
#define UXER_EV_TACT_UP_ON           0x02010001u
#define UXER_EV_TACT_UP_REP          0x02010003u
#define UXER_EV_TACT_DOWN_ON         0x02010004u
#define UXER_EV_TACT_DOWN_REP        0x02010006u
#define UXER_EV_TACT_LEFT_ON         0x02010007u
#define UXER_EV_TACT_LEFT_REP        0x02010009u
#define UXER_EV_TACT_RIGHT_ON        0x0201000Au
#define UXER_EV_TACT_RIGHT_REP       0x0201000Cu
#define UXER_EV_TACT_ENTER_ON        0x0201000Du
#define UXER_EV_TACT_ENTER_REP       0x0201000Fu
#define UXER_EV_TACT_MENU_ON         0x02010010u
#define UXER_EV_MS_UP_ON             0x02010012u
#define UXER_EV_MS_DOWN_ON           0x02010015u
#define UXER_EV_MS_LEFT_ON           0x02010018u
#define UXER_EV_MS_RIGHT_ON          0x0201001Bu
#define UXER_EV_MS_ENTER_ON          0x0201001Eu
#define UXER_EV_TACT_DELETE_ON       0x02030001u
#define UXER_EV_TACT_DELETE_REP      0x02030003u
#define UXER_EV_WHEEL_RIGHT          0x02050001u
#define UXER_EV_WHEEL_LEFT           0x02050002u
#define UXER_EV_FUNC_DRIVE_ON        0x02160019u
#define UXER_EV_FUNC_EXPCOMP_ON      0x02160045u
#define UXER_EV_FUNC_WB_ON           0x02160053u
#define UXER_EV_FUNC_FOCUS_STD_ON    0x02170010u
#define UXER_EV_FUNC_MAIN_MENU_ON    0x021D0009u
#define UXER_EV_FUNC_CUST_MENU_ON    0x021E0003u
#define UXER_EV_FUNC_DELETE_ON       0x021F0008u

/* =========================================================================
 * 1. Curated 50-Entry Ver. 2.01 Cinema Lab Menu Icon Table (all 70x60 UXC!)
 *    Keyed strictly on Ver. 2.01 MenuDataMgr::getItemIconId `mid` (0x03DF5D38
 *    DIDX -> MID mapping; 0 collisions with any stock en9=1 Sony leaf!).
 * ========================================================================= */
typedef struct {
    uxer_u16 mid;
    uxer_u16 pad;
    uxer_u32 icon_id;
} uxer_icon_entry_t;

#define UXER_N_ICON_ENTRIES 50u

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
    /* Wave 46-50 Pro Lab additions in Tab 0 G03 (5 items) */
    { 0x0163u, 0u, 0x0200194Eu }, /* didx=0x0164 Rolling Shutter Lab     -> Movie SteadyShot */
    { 0x0451u, 0u, 0x020048BFu }, /* didx=0x045E USB-C SSD Recording     -> Rec. Media Settings */
    { 0x0132u, 0u, 0x02003B43u }, /* didx=0x0133 Split LUT Compare       -> Select LUT */
    { 0x00BFu, 0u, 0x020047BAu }, /* didx=0x00C0 Video Pre-Record        -> Pre-Capture */
    { 0x00B0u, 0u, 0x02004AE8u }, /* didx=0x00B1 Step Crop Teleconv.     -> Step Crop Shooting */
    /* Wave 54 Pro Lab additions in Tab 0 G03 (2 items) */
    { 0x029Bu, 0u, 0x020046BBu }, /* didx=0x02A7 X-Half Diptych          -> Divider Frame Only */
    { 0x01ABu, 0u, 0x02002F6Au }, /* didx=0x01B4 Capture Provenance      -> Export Public Key */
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

__attribute__((noinline, unused)) static uxer_u32 uxer_append_str(char *dst, uxer_u32 pos, uxer_u32 cap, const char *s) {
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
static const uxer_u8 k_uxer_font5x7[62][7] = {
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
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, /* 45: '|' */
    { 0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E }, /* 46: '[' */
    { 0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E }, /* 47: ']' */
    { 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 }, /* 48: '(' */
    { 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 }, /* 49: ')' */
    { 0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02 }, /* 50: '<' */
    { 0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08 }, /* 51: '>' */
    { 0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00 }, /* 52: '=' */
    { 0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03 }, /* 53: '%' */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F }, /* 54: '_' */
    { 0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08 }, /* 55: ',' */
    { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 }, /* 56: '?' */
    { 0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D }, /* 57: '&' */
    { 0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A }, /* 58: '#' */
    { 0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0E }, /* 59: '@' */
    { 0x00, 0x0E, 0x1F, 0x1F, 0x1F, 0x0E, 0x00 }, /* 60: filled dot */
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }  /* 61: horizontal rule */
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
    if (c == (uxer_u8)'[') return 46u;
    if (c == (uxer_u8)']') return 47u;
    if (c == (uxer_u8)'(') return 48u;
    if (c == (uxer_u8)')') return 49u;
    if (c == (uxer_u8)'<') return 50u;
    if (c == (uxer_u8)'>') return 51u;
    if (c == (uxer_u8)'=') return 52u;
    if (c == (uxer_u8)'%') return 53u;
    if (c == (uxer_u8)'_') return 54u;
    if (c == (uxer_u8)',') return 55u;
    if (c == (uxer_u8)'?') return 56u;
    if (c == (uxer_u8)'&') return 57u;
    if (c == (uxer_u8)'#') return 58u;
    if (c == (uxer_u8)'@') return 59u;
    return 0u;
}

static inline uxer_u32 uxer_next_glyph(const char **pp) {
    const uxer_u8 *p = (const uxer_u8 *)(*pp);
    uxer_u8 b0 = p[0];
    if (b0 == 0u) return 0u;
    if (b0 < 0x80u) {
        *pp = (const char *)(p + 1);
        return uxer_glyph_idx((char)b0);
    }
    if (b0 == 0xC2u && p[1] != 0u) {
        uxer_u8 b1 = p[1];
        *pp = (const char *)(p + 2);
        if (b1 == 0xB7u) return 42u; /* middle dot */
        if (b1 == 0xB0u) return 43u; /* degree */
        return 0u;
    }
    if (b0 == 0xE2u && p[1] != 0u && p[2] != 0u) {
        uxer_u8 b1 = p[1], b2 = p[2];
        *pp = (const char *)(p + 3);
        if (b1 == 0x97u && b2 == 0x8Fu) return 60u; /* filled dot */
        if (b1 == 0x94u && (b2 == 0x80u || b2 == 0x81u)) return 61u; /* box horiz */
        if (b1 == 0x80u && (b2 == 0x93u || b2 == 0x94u)) return 40u; /* en/em dash */
        if (b1 == 0x86u && b2 == 0x94u) return 40u; /* left-right arrow */
        if (b1 == 0x80u && b2 == 0xA2u) return 42u; /* bullet */
        return 0u;
    }
    p++;
    while ((*p & 0xC0u) == 0x80u) p++;
    *pp = (const char *)p;
    return 0u;
}

static inline uxer_u32 uxer_str_glyph_len(const char *s, uxer_u32 max_g) {
    if (!s) return 0u;
    uxer_u32 n = 0u;
    const char *p = s;
    while (*p != '\0' && n < max_g) {
        (void)uxer_next_glyph(&p);
        n++;
    }
    return n;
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

__attribute__((noinline, unused)) static void uxer_put_px(void *virt, uxer_u32 w, uxer_u32 h, uxer_u32 rowpx, uxer_u32 fmt,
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

__attribute__((noinline, unused)) static void uxer_fill_rect(void *virt, uxer_u32 w, uxer_u32 h, uxer_u32 rowpx, uxer_u32 fmt,
                                  uxer_i32 x0, uxer_i32 y0, uxer_i32 rw, uxer_i32 rh, uxer_u16 col) {
    if (rw <= 0 || rh <= 0) return;
    for (uxer_i32 dy = 0; dy < rh; dy++) {
        for (uxer_i32 dx = 0; dx < rw; dx++) {
            uxer_put_px(virt, w, h, rowpx, fmt, x0 + dx, y0 + dy, col);
        }
    }
}

__attribute__((noinline, unused)) static void uxer_draw_text(void *virt, uxer_u32 w, uxer_u32 h, uxer_u32 rowpx, uxer_u32 fmt,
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


/* =========================================================================
 * 8. Wave 41 Unified NATV Interactive Engine (Porter-Duff OVER, Cards, QR,
 *    Optical Reticle/Meter, Stereo/Ruler/Scrubber Strips, Corner Pill Ring,
 *    EL Zone / False Color / IRE Right-Edge Scale Legend, & Key Router)
 * ========================================================================= */
static inline uxer_u16 uxer_natv_accent_col(uxer_u32 accent) {
    if (accent == NATV_ACCENT_GOLD)  return UXER_C_NATV_GOLD;
    if (accent == NATV_ACCENT_TEAL)  return UXER_C_NATV_TEAL;
    if (accent == NATV_ACCENT_CYAN)  return UXER_C_NATV_CYAN;
    if (accent == NATV_ACCENT_WARN)  return UXER_C_NATV_WARN;
    return UXER_C_NATV_SLATE;
}

static inline uxer_u16 uxer_over_rgba4444(uxer_u16 dst_px, uxer_u16 src_px) {
    uxer_u32 sa = (uxer_u32)(src_px & 0xFu);
    if (sa == 0u) return dst_px;
    if (sa == 15u) return src_px;
    uxer_u32 da = (uxer_u32)(dst_px & 0xFu);
    if (da == 0u) return src_px;
    uxer_u32 sr = (uxer_u32)((src_px >> 12u) & 0xFu);
    uxer_u32 sg = (uxer_u32)((src_px >>  8u) & 0xFu);
    uxer_u32 sb = (uxer_u32)((src_px >>  4u) & 0xFu);
    uxer_u32 dr = (uxer_u32)((dst_px >> 12u) & 0xFu);
    uxer_u32 dg = (uxer_u32)((dst_px >>  8u) & 0xFu);
    uxer_u32 db = (uxer_u32)((dst_px >>  4u) & 0xFu);
    uxer_u32 inv_sa = 15u - sa;
    uxer_u32 out_a225 = sa * 15u + da * inv_sa;
    if (out_a225 == 0u) return 0u;
    uxer_u32 w_src = sa * 15u;
    uxer_u32 w_dst = da * inv_sa;
    uxer_u32 half  = out_a225 >> 1u;
    uxer_u32 or4 = (sr * w_src + dr * w_dst + half) / out_a225;
    uxer_u32 og4 = (sg * w_src + dg * w_dst + half) / out_a225;
    uxer_u32 ob4 = (sb * w_src + db * w_dst + half) / out_a225;
    uxer_u32 oa4 = (out_a225 + 7u) / 15u;
    if (or4 > 15u) or4 = 15u;
    if (og4 > 15u) og4 = 15u;
    if (ob4 > 15u) ob4 = 15u;
    if (oa4 > 15u) oa4 = 15u;
    return (uxer_u16)((or4 << 12u) | (og4 << 8u) | (ob4 << 4u) | oa4);
}

static inline uxer_u32 uxer_over_abgr8888(uxer_u32 dst_px, uxer_u16 src_px) {
    uxer_u32 sa4 = (uxer_u32)(src_px & 0xFu);
    if (sa4 == 0u) return dst_px;
    uxer_u32 sr = ((uxer_u32)((src_px >> 12u) & 0xFu)) * 17u;
    uxer_u32 sg = ((uxer_u32)((src_px >>  8u) & 0xFu)) * 17u;
    uxer_u32 sb = ((uxer_u32)((src_px >>  4u) & 0xFu)) * 17u;
    uxer_u32 sa = sa4 * 17u;
    if (sa4 == 15u) return (0xFFu << 24u) | (sb << 16u) | (sg << 8u) | sr;
    uxer_u32 da = (dst_px >> 24u) & 0xFFu;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;
    uxer_u32 dr = dst_px & 0xFFu;
    uxer_u32 dg = (dst_px >>  8u) & 0xFFu;
    uxer_u32 db = (dst_px >> 16u) & 0xFFu;
    uxer_u32 inv_sa = 255u - sa;
    uxer_u32 out_a = sa * 255u + da * inv_sa;
    if (out_a == 0u) return 0u;
    uxer_u32 w_src = sa * 255u;
    uxer_u32 w_dst = da * inv_sa;
    uxer_u32 half  = out_a >> 1u;
    uxer_u32 or8 = (sr * w_src + dr * w_dst + half) / out_a;
    uxer_u32 og8 = (sg * w_src + dg * w_dst + half) / out_a;
    uxer_u32 ob8 = (sb * w_src + db * w_dst + half) / out_a;
    uxer_u32 oa8 = (out_a + 127u) / 255u;
    if (or8 > 255u) or8 = 255u;
    if (og8 > 255u) og8 = 255u;
    if (ob8 > 255u) ob8 = 255u;
    if (oa8 > 255u) oa8 = 255u;
    return (oa8 << 24u) | (ob8 << 16u) | (og8 << 8u) | or8;
}

__attribute__((noinline, unused)) static void uxer_put_px_over(void *virt, uxer_u32 w, uxer_u32 h, uxer_u32 rowpx, uxer_u32 fmt,
                                    uxer_i32 x, uxer_i32 y, uxer_u16 rgba4444) {
    if (!virt || x < 0 || y < 0) return;
    uxer_u32 ux = (uxer_u32)x, uy = (uxer_u32)y;
    if (ux >= w || uy >= h) return;
    uxer_u32 off = uy * rowpx + ux;
    if (fmt == 1u) {
        volatile uxer_u16 *p = (volatile uxer_u16 *)virt;
        p[off] = uxer_over_rgba4444(p[off], rgba4444);
    } else if (fmt == 2u) {
        volatile uxer_u32 *p = (volatile uxer_u32 *)virt;
        p[off] = uxer_over_abgr8888(p[off], rgba4444);
    }
}

__attribute__((noinline, unused)) static void uxer_fill_rect_over(void *virt, uxer_u32 w, uxer_u32 h, uxer_u32 rowpx, uxer_u32 fmt,
                                       uxer_i32 x0, uxer_i32 y0, uxer_i32 rw, uxer_i32 rh, uxer_u16 col) {
    if (!virt || rw <= 0 || rh <= 0) return;
    uxer_i32 x1 = x0 + rw;
    uxer_i32 y1 = y0 + rh;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (uxer_i32)w) x1 = (uxer_i32)w;
    if (y1 > (uxer_i32)h) y1 = (uxer_i32)h;
    if (x0 >= x1 || y0 >= y1) return;
    if ((col & 0xFu) == 15u) {
        if (fmt == 1u) {
            volatile uxer_u16 *p = (volatile uxer_u16 *)virt;
            for (uxer_i32 y = y0; y < y1; y++) {
                uxer_u32 row = (uxer_u32)y * rowpx;
                for (uxer_i32 x = x0; x < x1; x++) p[row + (uxer_u32)x] = col;
            }
            return;
        } else if (fmt == 2u) {
            uxer_u32 sr = ((uxer_u32)((col >> 12u) & 0xFu)) * 17u;
            uxer_u32 sg = ((uxer_u32)((col >>  8u) & 0xFu)) * 17u;
            uxer_u32 sb = ((uxer_u32)((col >>  4u) & 0xFu)) * 17u;
            uxer_u32 c32 = (0xFFu << 24u) | (sb << 16u) | (sg << 8u) | sr;
            volatile uxer_u32 *p = (volatile uxer_u32 *)virt;
            for (uxer_i32 y = y0; y < y1; y++) {
                uxer_u32 row = (uxer_u32)y * rowpx;
                for (uxer_i32 x = x0; x < x1; x++) p[row + (uxer_u32)x] = c32;
            }
            return;
        }
    }
    for (uxer_i32 y = y0; y < y1; y++) {
        for (uxer_i32 x = x0; x < x1; x++) {
            uxer_put_px_over(virt, w, h, rowpx, fmt, x, y, col);
        }
    }
}

__attribute__((noinline, unused)) static void uxer_draw_frame_over(void *virt, uxer_u32 w, uxer_u32 h, uxer_u32 rowpx, uxer_u32 fmt,
                                        uxer_i32 x0, uxer_i32 y0, uxer_i32 rw, uxer_i32 rh,
                                        uxer_u16 bg, uxer_u16 border, uxer_u16 accent, uxer_i32 bar_w) {
    uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0, y0, rw, rh, bg);
    uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0, y0, rw, 1, border);
    uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0, y0 + rh - 1, rw, 1, border);
    uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0, y0, 1, rh, border);
    uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + rw - 1, y0, 1, rh, border);
    if (bar_w > 0) {
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0, y0, bar_w, rh, accent);
    }
}

__attribute__((noinline, unused)) static void uxer_draw_text_over_clip(void *virt, uxer_u32 w, uxer_u32 h, uxer_u32 rowpx, uxer_u32 fmt,
                                            uxer_i32 x, uxer_i32 y, const char *s, uxer_u32 scale,
                                            uxer_u16 col, uxer_i32 max_w) {
    if (!s || scale == 0u) return;
    uxer_i32 cx = x;
    uxer_i32 adv = (uxer_i32)(6u * scale);
    uxer_i32 gw  = (uxer_i32)(5u * scale);
    const char *p = s;
    while (*p != '\0') {
        if (max_w > 0 && (cx - x) + gw > max_w) break;
        uxer_u32 gi = uxer_next_glyph(&p);
        if (gi >= 62u) gi = 0u;
        for (uxer_u32 gy = 0u; gy < 7u; gy++) {
            uxer_u8 bits = k_uxer_font5x7[gi][gy];
            if (bits == 0u) continue;
            for (uxer_u32 gx = 0u; gx < 5u; gx++) {
                if ((bits & (uxer_u8)(1u << (4u - gx))) != 0u) {
                    uxer_fill_rect_over(virt, w, h, rowpx, fmt,
                                        cx + (uxer_i32)(gx * scale), y + (uxer_i32)(gy * scale),
                                        (uxer_i32)scale, (uxer_i32)scale, col);
                }
            }
        }
        cx += adv;
    }
}

__attribute__((noinline, unused)) static void uxer_draw_text_center_over(void *virt, uxer_u32 w, uxer_u32 h, uxer_u32 rowpx, uxer_u32 fmt,
                                              uxer_i32 cx, uxer_i32 y, const char *s, uxer_u32 scale,
                                              uxer_u16 col, uxer_i32 max_w) {
    if (!s || s[0] == '\0' || scale == 0u) return;
    uxer_u32 ng = uxer_str_glyph_len(s, 64u);
    if (ng == 0u) return;
    uxer_i32 tw = (uxer_i32)(ng * 6u * scale) - (uxer_i32)scale;
    if (max_w > 0 && tw > max_w) tw = max_w;
    uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, cx - tw / 2, y, s, scale, col, max_w);
}

/* Segmented horizontal dB/level meter bar (0..100) with optional vertical reference tick */
__attribute__((noinline, unused)) static void uxer_draw_meter_bar_over(void *virt, uxer_u32 w, uxer_u32 h, uxer_u32 rowpx, uxer_u32 fmt,
                                            uxer_i32 x0, uxer_i32 y0, uxer_i32 bw, uxer_i32 bh,
                                            uxer_u32 val, uxer_u32 tick_val, uxer_u16 base_col,
                                            int segmented_db, uxer_u32 sc) {
    if (bw <= 4 || bh <= 1) return;
    if (val > 100u) val = 100u;
    uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0, y0, bw, bh, UXER_C_METER_BG);
    uxer_i32 fill_w = (uxer_i32)(((uxer_u32)bw * val) / 100u);
    if (fill_w > 0) {
        if (!segmented_db) {
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0, y0, fill_w, bh, base_col);
        } else {
            uxer_i32 p_y = (uxer_i32)(((uxer_u32)bw * 75u) / 100u);
            uxer_i32 p_r = (uxer_i32)(((uxer_u32)bw * 92u) / 100u);
            uxer_i32 g_w = (fill_w < p_y) ? fill_w : p_y;
            if (g_w > 0) uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0, y0, g_w, bh, UXER_C_METER_G);
            if (fill_w > p_y) {
                uxer_i32 y_end = (fill_w < p_r) ? fill_w : p_r;
                uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + p_y, y0, y_end - p_y, bh, UXER_C_METER_Y);
            }
            if (fill_w > p_r) {
                uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + p_r, y0, fill_w - p_r, bh, UXER_C_METER_R);
            }
        }
    }
    if (tick_val > 0u && tick_val <= 100u) {
        uxer_i32 tx = x0 + (uxer_i32)(((uxer_u32)(bw - 1) * tick_val) / 100u);
        uxer_i32 ov = (uxer_i32)(2u * sc);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, tx, y0 - ov, (uxer_i32)(2u * sc), bh + 2 * ov, UXER_C_WHITE);
    }
}

/* Primary NATV Interactive Card Renderer (handles all 4 NATV_KIND_* layouts) */
static inline uxer_u32 uxer_render_natv_card(void *virt, uxer_u32 w, uxer_u32 h,
                                             uxer_u32 rowpx, uxer_u32 fmt,
                                             const struct natv_card *c) {
    if (!virt || !c || c->seq == 0u || c->kind == NATV_KIND_NONE || w < 320u || h < 240u) return 0u;
    uxer_u32 sc = (w >= 960u) ? 2u : 1u;
    uxer_u16 acc = uxer_natv_accent_col(c->accent);
    uxer_i32 s   = (uxer_i32)sc;

    /* Layout 1: NATV_KIND_CARD_CENTER */
    if (c->kind == NATV_KIND_CARD_CENTER) {
        int has_l1 = (c->line1[0] != '\0');
        int has_l2 = (c->line2[0] != '\0');
        int has_l3 = (c->line3[0] != '\0');
        int has_h  = (c->hints[0] != '\0');
        int has_m  = (c->meter_l > 0u || c->meter_r > 0u ||
                      (c->flags & (NATV_F_DUAL_METERS | NATV_F_RULER_MODE)) != 0u);

        uxer_i32 cw = 368 * s;
        if (cw > (uxer_i32)w - 32 * s) cw = (uxer_i32)w - 32 * s;
        uxer_i32 hdr_h  = 24 * s;
        uxer_i32 body_h = 10 * s;
        if (has_l1) body_h += 15 * s;
        if (has_l2) body_h += 14 * s;
        if (has_l3) body_h += 14 * s;
        if (has_m)  body_h += 18 * s;
        if (body_h < 32 * s) body_h = 32 * s;
        uxer_i32 foot_h = has_h ? (20 * s) : (6 * s);
        uxer_i32 ch = hdr_h + body_h + foot_h;
        uxer_i32 x0 = ((uxer_i32)w - cw) / 2;
        uxer_i32 y0 = ((uxer_i32)h - ch) / 2;

        uxer_draw_frame_over(virt, w, h, rowpx, fmt, x0, y0, cw, ch,
                             UXER_C_CARD_BG, UXER_C_CARD_FRAME, acc, 3 * s);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + 3 * s, y0 + 1, cw - 4 * s, hdr_h - 1, UXER_C_CARD_HDR);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + 3 * s, y0 + hdr_h, cw - 4 * s, s, UXER_C_CARD_DIV);

        uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + 11 * s, y0 + 9 * s, 5 * s, 5 * s, acc);
        uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, x0 + 21 * s, y0 + 8 * s,
                                 c->title, sc, UXER_C_WHITE, cw - 86 * s);
        if (c->prog_max > 0u) {
            char pbuf[16];
            uxer_u32 pp = 0u;
            pbuf[0] = '\0';
            pp = uxer_append_u32(pbuf, pp, sizeof(pbuf), c->prog_cur);
            pp = uxer_append_ch(pbuf, pp, sizeof(pbuf), '/');
            pp = uxer_append_u32(pbuf, pp, sizeof(pbuf), c->prog_max);
            uxer_i32 pw = (uxer_i32)(pp * 6u * sc) + 8 * s;
            uxer_i32 px = x0 + cw - pw - 8 * s;
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, px, y0 + 6 * s, pw, 12 * s, UXER_C_CARD_DIV);
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, px + 4 * s, y0 + 8 * s, pbuf, sc, acc, pw);
        }

        uxer_i32 cy = y0 + hdr_h + 7 * s;
        uxer_i32 tx = x0 + 13 * s;
        uxer_i32 tw = cw - 24 * s;
        if (has_l1) {
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, tx, cy, c->line1, sc, UXER_C_WHITE, tw);
            cy += 15 * s;
        }
        if (has_l2) {
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, tx, cy, c->line2, sc, acc, tw);
            cy += 14 * s;
        }
        if (has_l3) {
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, tx, cy, c->line3, sc, UXER_C_TEXT_DIM, tw);
            cy += 14 * s;
        }
        if (has_m) {
            uxer_draw_meter_bar_over(virt, w, h, rowpx, fmt, tx, cy + 2 * s, tw, 7 * s,
                                     c->meter_l, c->meter_aux, acc,
                                     (c->flags & NATV_F_DUAL_METERS) != 0u, sc);
        }

        if (has_h) {
            uxer_i32 fy = y0 + ch - foot_h;
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + 3 * s, fy, cw - 4 * s, s, UXER_C_CARD_DIV);
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + 3 * s, fy + s, cw - 4 * s, foot_h - s - 1, UXER_C_CARD_FOOT);
            uxer_draw_text_center_over(virt, w, h, rowpx, fmt, x0 + cw / 2, fy + 6 * s,
                                       c->hints, sc, UXER_C_TEXT_DIM, cw - 16 * s);
        }
        return 1u;
    }

    /* Layout 2: NATV_KIND_CARD_QR */
    if (c->kind == NATV_KIND_CARD_QR) {
        uxer_u32 dim = c->qr_dim;
        if (dim < 21u || dim > NATV_QR_MAX_DIM) dim = 21u;
        uxer_u32 mod_base = (dim <= 21u) ? 6u : ((dim <= 29u) ? 5u : 4u);
        uxer_i32 mod_px   = (uxer_i32)(mod_base * sc);
        uxer_i32 qz_mod   = 2;
        uxer_i32 qr_box   = ((uxer_i32)dim + 2 * qz_mod) * mod_px;

        uxer_i32 cw = 508 * s;
        if (cw > (uxer_i32)w - 24 * s) cw = (uxer_i32)w - 24 * s;
        uxer_i32 foot_h = (c->hints[0] != '\0') ? (20 * s) : (8 * s);
        uxer_i32 ch = qr_box + 22 * s + foot_h;
        if (ch < 192 * s) ch = 192 * s;
        if (ch > (uxer_i32)h - 84 * s) {
            mod_base = 4u;
            mod_px   = (uxer_i32)(mod_base * sc);
            qr_box   = ((uxer_i32)dim + 2 * qz_mod) * mod_px;
            ch       = qr_box + 20 * s + foot_h;
        }
        uxer_i32 x0 = ((uxer_i32)w - cw) / 2;
        uxer_i32 y0 = ((uxer_i32)h - ch) / 2;

        uxer_draw_frame_over(virt, w, h, rowpx, fmt, x0, y0, cw, ch,
                             UXER_C_CARD_BG, UXER_C_CARD_FRAME, acc, 3 * s);

        uxer_i32 qx = x0 + 13 * s;
        uxer_i32 qy = y0 + (ch - foot_h - qr_box) / 2;
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, qx, qy, qr_box, qr_box, UXER_C_WHITE);
        uxer_i32 mx0 = qx + qz_mod * mod_px;
        uxer_i32 my0 = qy + qz_mod * mod_px;
        for (uxer_u32 ry = 0u; ry < dim; ry++) {
            for (uxer_u32 rx = 0u; rx < dim; rx++) {
                if (natv_qr_get_bit(c->qr_bits, dim, rx, ry)) {
                    uxer_fill_rect_over(virt, w, h, rowpx, fmt,
                                        mx0 + (uxer_i32)rx * mod_px,
                                        my0 + (uxer_i32)ry * mod_px,
                                        mod_px, mod_px, UXER_C_BLACK);
                }
            }
        }

        uxer_i32 rx0 = qx + qr_box + 14 * s;
        uxer_i32 rw  = (x0 + cw) - rx0 - 10 * s;
        uxer_i32 ry  = qy + 2 * s;
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx0, ry + 1 * s, 5 * s, 5 * s, acc);
        uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, rx0 + 9 * s, ry, c->title, sc, UXER_C_WHITE, rw - 9 * s);
        ry += 14 * s;
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx0, ry, rw, s, UXER_C_CARD_DIV);
        ry += 9 * s;
        if (c->line1[0] != '\0') {
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, rx0, ry, c->line1, sc, acc, rw);
            ry += 16 * s;
        }
        if (c->line2[0] != '\0') {
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, rx0, ry, c->line2, sc, UXER_C_WHITE, rw);
            ry += 16 * s;
        }
        if (c->line3[0] != '\0') {
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, rx0, ry, c->line3, sc, UXER_C_TEXT_DIM, rw);
            ry += 16 * s;
        }
        if (c->prog_max > 0u || c->prog_cur > 0u) {
            char pbuf[20];
            uxer_u32 pp = 0u;
            pbuf[0] = '\0';
            if (c->prog_max > 0u) {
                pp = uxer_append_str(pbuf, pp, sizeof(pbuf), "PAGE ");
                pp = uxer_append_u32(pbuf, pp, sizeof(pbuf), c->prog_cur);
                pp = uxer_append_ch(pbuf, pp, sizeof(pbuf), '/');
                pp = uxer_append_u32(pbuf, pp, sizeof(pbuf), c->prog_max);
            } else {
                pp = uxer_append_str(pbuf, pp, sizeof(pbuf), "CLIENTS: ");
                pp = uxer_append_u32(pbuf, pp, sizeof(pbuf), c->prog_cur);
            }
            uxer_i32 pw = (uxer_i32)(pp * 6u * sc) + 10 * s;
            if (pw > rw) pw = rw;
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx0, ry + 4 * s, pw, 14 * s, UXER_C_CARD_HDR);
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx0, ry + 4 * s, 2 * s, 14 * s, acc);
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, rx0 + 5 * s, ry + 7 * s, pbuf, sc, UXER_C_WHITE, pw - 6 * s);
        }

        if (c->hints[0] != '\0') {
            uxer_i32 fy = y0 + ch - foot_h;
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + 3 * s, fy, cw - 4 * s, s, UXER_C_CARD_DIV);
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + 3 * s, fy + s, cw - 4 * s, foot_h - s - 1, UXER_C_CARD_FOOT);
            uxer_draw_text_center_over(virt, w, h, rowpx, fmt, x0 + cw / 2, fy + 6 * s,
                                       c->hints, sc, UXER_C_TEXT_DIM, cw - 16 * s);
        }
        return 1u;
    }

    /* Layout 3: NATV_KIND_RETICLE_METER */
    if (c->kind == NATV_KIND_RETICLE_METER) {
        uxer_i32 cx = (uxer_i32)(w / 2u);
        uxer_i32 cy = (uxer_i32)(h / 2u) - 14 * s;
        uxer_i32 rw = 136 * s;
        uxer_i32 rh = 96 * s;
        uxer_i32 rx0 = cx - rw / 2;
        uxer_i32 ry0 = cy - rh / 2;
        uxer_i32 rx1 = rx0 + rw;
        uxer_i32 ry1 = ry0 + rh;
        uxer_i32 bl  = 20 * s;
        uxer_i32 bt  = 2 * s;
        uxer_u16 shd = 0x000Bu;

        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx0 - s, ry0 - s, bl + 2 * s, bt + 2 * s, shd);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx0 - s, ry0 - s, bt + 2 * s, bl + 2 * s, shd);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx0, ry0, bl, bt, acc);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx0, ry0, bt, bl, acc);

        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx1 - bl - s, ry0 - s, bl + 2 * s, bt + 2 * s, shd);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx1 - bt - s, ry0 - s, bt + 2 * s, bl + 2 * s, shd);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx1 - bl, ry0, bl, bt, acc);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx1 - bt, ry0, bt, bl, acc);

        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx0 - s, ry1 - bt - s, bl + 2 * s, bt + 2 * s, shd);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx0 - s, ry1 - bl - s, bt + 2 * s, bl + 2 * s, shd);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx0, ry1 - bt, bl, bt, acc);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx0, ry1 - bl, bt, bl, acc);

        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx1 - bl - s, ry1 - bt - s, bl + 2 * s, bt + 2 * s, shd);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx1 - bt - s, ry1 - bl - s, bt + 2 * s, bl + 2 * s, shd);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx1 - bl, ry1 - bt, bl, bt, acc);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx1 - bt, ry1 - bl, bt, bl, acc);

        uxer_fill_rect_over(virt, w, h, rowpx, fmt, cx - 9 * s, cy, 5 * s, s, UXER_C_WHITE);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, cx + 5 * s, cy, 5 * s, s, UXER_C_WHITE);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, cx, cy - 9 * s, s, 5 * s, UXER_C_WHITE);
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, cx, cy + 5 * s, s, 5 * s, UXER_C_WHITE);

        if (c->title[0] != '\0') {
            uxer_u32 tlen = uxer_str_glyph_len(c->title, NATV_TITLE_CAP);
            uxer_i32 bw = (uxer_i32)(tlen * 6u * sc) + 18 * s;
            if (bw > 240 * s) bw = 240 * s;
            uxer_i32 bh = 16 * s;
            uxer_i32 bx = cx - bw / 2;
            uxer_i32 by = ry0 - bh - 10 * s;
            if (by < 44 * s) by = 44 * s;
            uxer_draw_frame_over(virt, w, h, rowpx, fmt, bx, by, bw, bh,
                                 UXER_C_CARD_BG, UXER_C_CARD_FRAME, acc, 3 * s);
            uxer_draw_text_center_over(virt, w, h, rowpx, fmt, cx + s, by + 5 * s,
                                       c->title, sc, UXER_C_WHITE, bw - 10 * s);
        }

        uxer_i32 mw = 286 * s;
        uxer_i32 mh = (c->hints[0] != '\0') ? (48 * s) : (34 * s);
        uxer_i32 mx = cx - mw / 2;
        uxer_i32 my = ry1 + 14 * s;
        if (my + mh > (uxer_i32)h - 46 * s) my = (uxer_i32)h - mh - 46 * s;

        uxer_draw_frame_over(virt, w, h, rowpx, fmt, mx, my, mw, mh,
                             UXER_C_CARD_BG, UXER_C_CARD_FRAME, acc, 3 * s);
        uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, mx + 10 * s, my + 6 * s,
                                 c->line1, sc, UXER_C_WHITE, mw - 20 * s);
        if (c->line2[0] != '\0') {
            uxer_u32 l2n = uxer_str_glyph_len(c->line2, NATV_LINE_CAP);
            uxer_i32 l2w = (uxer_i32)(l2n * 6u * sc);
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, mx + mw - l2w - 8 * s, my + 6 * s,
                                     c->line2, sc, acc, l2w + 4 * s);
        }
        uxer_u16 mcol = (c->meter_aux > 0u && c->meter_l >= c->meter_aux) ? UXER_C_NATV_WARN : acc;
        uxer_draw_meter_bar_over(virt, w, h, rowpx, fmt, mx + 10 * s, my + 18 * s,
                                 mw - 20 * s, 8 * s, c->meter_l, c->meter_aux, mcol, 0, sc);
        if (c->hints[0] != '\0') {
            uxer_draw_text_center_over(virt, w, h, rowpx, fmt, cx, my + 34 * s,
                                       c->hints, sc, UXER_C_TEXT_DIM, mw - 14 * s);
        }
        return 1u;
    }

    /* Layout 4: NATV_KIND_STRIP_BOTTOM */
    if (c->kind == NATV_KIND_STRIP_BOTTOM) {
        int dual_m  = ((c->flags & NATV_F_DUAL_METERS) != 0u);
        int ruler_m = (!dual_m && (c->flags & NATV_F_RULER_MODE) != 0u);
        uxer_i32 sw = 446 * s;
        if (sw > (uxer_i32)w - 48 * s) sw = (uxer_i32)w - 48 * s;
        uxer_i32 sh = dual_m ? (64 * s) : (56 * s);
        uxer_i32 x0 = ((uxer_i32)w - sw) / 2;
        uxer_i32 y0 = (uxer_i32)h - sh - 46 * s;
        if (y0 < 48 * s) y0 = 48 * s;

        uxer_draw_frame_over(virt, w, h, rowpx, fmt, x0, y0, sw, sh,
                             UXER_C_CARD_BG, UXER_C_CARD_FRAME, acc, 3 * s);

        uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, x0 + 10 * s, y0 + 6 * s,
                                 c->title, sc, acc, sw / 2 - 12 * s);
        if (c->line1[0] != '\0') {
            uxer_u32 l1n = uxer_str_glyph_len(c->line1, NATV_LINE_CAP);
            uxer_i32 l1w = (uxer_i32)(l1n * 6u * sc);
            uxer_i32 max_r = sw - 130 * s;
            if (l1w > max_r) l1w = max_r;
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, x0 + sw - l1w - 10 * s, y0 + 6 * s,
                                     c->line1, sc, UXER_C_WHITE, l1w + 2 * s);
        }

        uxer_i32 tx = x0 + 10 * s;
        uxer_i32 tw = sw - 20 * s;

        if (dual_m) {
            uxer_u32 tick6 = (c->meter_aux > 0u && c->meter_aux <= 100u) ? c->meter_aux : 75u;
            uxer_i32 bx = tx + 14 * s;
            uxer_i32 bw = tw - 36 * s;
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, tx, y0 + 19 * s, "L", sc, UXER_C_TEXT_DIM, 10 * s);
            uxer_draw_meter_bar_over(virt, w, h, rowpx, fmt, bx, y0 + 19 * s, bw, 7 * s,
                                     c->meter_l, tick6, UXER_C_METER_G, 1, sc);
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, tx, y0 + 31 * s, "R", sc, UXER_C_TEXT_DIM, 10 * s);
            uxer_draw_meter_bar_over(virt, w, h, rowpx, fmt, bx, y0 + 31 * s, bw, 7 * s,
                                     c->meter_r, tick6, UXER_C_METER_G, 1, sc);
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, bx + bw + 5 * s, y0 + 25 * s, "-6", sc, UXER_C_TEXT_DIM, 20 * s);
        } else if (ruler_m) {
            uxer_i32 rx = tx + 14 * s;
            uxer_i32 rw = tw - 28 * s;
            uxer_i32 ry = y0 + 27 * s;
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, rx, ry, rw, 2 * s, UXER_C_METER_BG);
            for (uxer_u32 k = 0u; k <= 10u; k++) {
                uxer_i32 gx = rx + (uxer_i32)(((uxer_u32)rw * k) / 10u);
                uxer_fill_rect_over(virt, w, h, rowpx, fmt, gx, ry - 2 * s, s, 6 * s, UXER_C_CARD_FRAME);
            }
            uxer_u32 ma = (c->meter_l <= 100u) ? c->meter_l : 100u;
            uxer_u32 mc = (c->meter_r <= 100u) ? c->meter_r : 100u;
            uxer_u32 mb = (c->meter_aux <= 100u) ? c->meter_aux : 100u;
            uxer_i32 ax = rx + (uxer_i32)(((uxer_u32)rw * ma) / 100u);
            uxer_i32 bx = rx + (uxer_i32)(((uxer_u32)rw * mb) / 100u);
            uxer_i32 nx = rx + (uxer_i32)(((uxer_u32)rw * mc) / 100u);
            uxer_i32 sp0 = (ax < bx) ? ax : bx;
            uxer_i32 sp1 = (ax < bx) ? bx : ax;
            if (sp1 > sp0) {
                uxer_fill_rect_over(virt, w, h, rowpx, fmt, sp0, ry, sp1 - sp0, 2 * s, acc);
            }
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, ax - s, ry - 5 * s, 2 * s, 12 * s, acc);
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, bx - s, ry - 5 * s, 2 * s, 12 * s, acc);
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, tx, ry - 3 * s, "A", sc, acc, 10 * s);
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, rx + rw + 6 * s, ry - 3 * s, "B", sc, acc, 10 * s);
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, nx - 4 * s, ry - 4 * s, 9 * s, 10 * s, UXER_C_WHITE);
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, nx - 2 * s, ry - 2 * s, 5 * s, 6 * s, acc);
        } else {
            uxer_i32 py = y0 + 21 * s;
            if (c->prog_max > 1u) {
                uxer_u32 nsteps = (c->prog_max <= 18u) ? c->prog_max : 18u;
                uxer_u32 cur    = (c->prog_cur > 0u && c->prog_cur <= c->prog_max) ? (c->prog_cur - 1u) : 0u;
                if (c->prog_max > 18u) cur = (cur * 18u) / c->prog_max;
                uxer_i32 gap   = 3 * s;
                uxer_i32 pip_w = (tw - (uxer_i32)(nsteps - 1u) * gap) / (uxer_i32)nsteps;
                if (pip_w < 6 * s) pip_w = 6 * s;
                uxer_i32 total_w = (uxer_i32)nsteps * pip_w + (uxer_i32)(nsteps - 1u) * gap;
                uxer_i32 px0 = x0 + (sw - total_w) / 2;
                for (uxer_u32 i = 0u; i < nsteps; i++) {
                    uxer_u16 pcol = (i == cur) ? acc : UXER_C_METER_BG;
                    uxer_i32 ph   = (i == cur) ? (8 * s) : (5 * s);
                    uxer_i32 ppy  = (i == cur) ? (py - s) : (py + s);
                    uxer_fill_rect_over(virt, w, h, rowpx, fmt,
                                        px0 + (uxer_i32)i * (pip_w + gap), ppy, pip_w, ph, pcol);
                }
            } else if (c->line2[0] != '\0') {
                uxer_draw_text_center_over(virt, w, h, rowpx, fmt, x0 + sw / 2, py,
                                           c->line2, sc, UXER_C_WHITE, tw);
            } else {
                uxer_draw_meter_bar_over(virt, w, h, rowpx, fmt, tx, py, tw, 7 * s,
                                         c->meter_l, c->meter_aux, acc, 0, sc);
            }
        }

        if (c->hints[0] != '\0') {
            uxer_i32 fy = y0 + sh - 15 * s;
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + 3 * s, fy - 3 * s, sw - 4 * s, s, UXER_C_CARD_DIV);
            uxer_draw_text_center_over(virt, w, h, rowpx, fmt, x0 + sw / 2, fy + s,
                                       c->hints, sc, UXER_C_TEXT_DIM, sw - 16 * s);
        }
        return 1u;
    }

    return 0u;
}

/* Render up to 4 simultaneous passive corner pills cleanly stacked without Sony bar collisions */
static inline uxer_u32 uxer_render_natv_pills(void *virt, uxer_u32 w, uxer_u32 h,
                                              uxer_u32 rowpx, uxer_u32 fmt,
                                              const struct natv_pill pills[NATV_MAX_PILLS],
                                              uxer_u32 rec_active, uxer_u32 right_margin_extra) {
    if (!virt || !pills || w < 320u || h < 240u) return 0u;
    uxer_u32 sc = (w >= 960u) ? 2u : 1u;
    uxer_i32 s  = (uxer_i32)sc;
    uxer_u32 drawn = 0u;
    uxer_i32 y_right = 46 * s;
    uxer_i32 y_left  = 46 * s;
    uxer_i32 right_pad = (10 + (uxer_i32)right_margin_extra) * s;

    for (uxer_u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        const struct natv_pill *p = &pills[i];
        if (p->seq == 0u || p->text[0] == '\0') continue;
        if (rec_active && (p->flags & NATV_PF_SHOW_REC) == 0u) continue;

        uxer_u32 ng = uxer_str_glyph_len(p->text, NATV_PILL_TEXT_CAP);
        if (ng == 0u) continue;
        int show_prog = ((p->flags & NATV_PF_SHOW_PROG) != 0u && p->prog_max > 0u);
        uxer_i32 pw = (uxer_i32)(ng * 6u * sc) + 14 * s;
        uxer_i32 ph = show_prog ? (19 * s) : (16 * s);
        uxer_i32 x0, y0;
        if ((p->flags & NATV_PF_LEFT_STACK) != 0u) {
            x0 = 10 * s;
            y0 = y_left;
            y_left += ph + 4 * s;
        } else {
            x0 = (uxer_i32)w - pw - right_pad;
            y0 = y_right;
            y_right += ph + 4 * s;
        }
        if (x0 < 4 * s) x0 = 4 * s;
        if (y0 + ph > (uxer_i32)h - 48 * s) continue;

        uxer_u16 acc = uxer_natv_accent_col(p->accent);
        uxer_draw_frame_over(virt, w, h, rowpx, fmt, x0, y0, pw, ph,
                             UXER_C_BG_PILL, UXER_C_CARD_FRAME, acc, 3 * s);
        uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, x0 + 7 * s, y0 + 4 * s,
                                 p->text, sc, UXER_C_WHITE, pw - 10 * s);
        if (show_prog) {
            uxer_u32 pct = (p->prog_cur >= p->prog_max) ? 100u : ((p->prog_cur * 100u) / p->prog_max);
            uxer_i32 bar_w = pw - 6 * s;
            uxer_i32 fill_w = (uxer_i32)(((uxer_u32)bar_w * pct) / 100u);
            uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + 4 * s, y0 + ph - 4 * s, bar_w, 2 * s, UXER_C_METER_BG);
            if (fill_w > 0) {
                uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + 4 * s, y0 + ph - 4 * s, fill_w, 2 * s, acc);
            }
        }
        drawn++;
    }
    return drawn;
}

/* Razor-thin vertical right-edge Stop (EL Zone) / IRE (False Color & IRE Spectrum) scale legend */
static inline uxer_u32 uxer_render_scope_scale_legend(void *virt, uxer_u32 w, uxer_u32 h,
                                                      uxer_u32 rowpx, uxer_u32 fmt,
                                                      uxer_u32 scope_mode) {
    if (!virt || w < 320u || h < 240u) return 0u;
    if (scope_mode != 4u && scope_mode != 5u && scope_mode != 9u) return 0u;

    typedef struct { uxer_u16 col; char lbl[4]; } uxer_scale_step_t;
    static const uxer_scale_step_t k_elz[15] = {
        { 0xFFFFu, "+6" }, { 0xFFDFu, ""   }, { 0xFF2Fu, "+4" }, { 0xFA1Fu, ""   },
        { 0xF61Fu, "+2" }, { 0xAF2Fu, "+1" }, { 0x6E3Fu, ""   }, { 0x2D4Fu, " 0" },
        { 0x2C9Fu, ""   }, { 0x2CEFu, "-1" }, { 0x38FFu, "-2" }, { 0x24FFu, ""   },
        { 0x42EFu, "-4" }, { 0x81EFu, ""   }, { 0xC1CFu, "-6" },
    };
    static const uxer_scale_step_t k_fc[10] = {
        { 0xF12Fu, "100" }, { 0xF71Fu, "94" }, { 0xFD2Fu, "85" }, { 0x999Fu, "70" },
        { 0xF8BFu, "55"  }, { 0x666Fu, "45" }, { 0x2D4Fu, "41" }, { 0x2CEFu, "20" },
        { 0x24FFu, "10"  }, { 0x72DFu, " 0" },
    };
    static const uxer_scale_step_t k_ire[11] = {
        { 0xF12Fu, "100" }, { 0xF61Fu, "90" }, { 0xFB2Fu, "80" }, { 0xFE2Fu, "70" },
        { 0x8E3Fu, "60"  }, { 0x2D4Fu, "50" }, { 0x2BBFu, "40" }, { 0x2CEFu, "30" },
        { 0x37FFu, "20"  }, { 0x23FFu, "10" }, { 0x61DFu, " 0" },
    };

    const uxer_scale_step_t *tbl = (scope_mode == 9u) ? k_elz : ((scope_mode == 4u) ? k_fc : k_ire);
    uxer_u32 nsteps              = (scope_mode == 9u) ? 15u   : ((scope_mode == 4u) ? 10u  : 11u);
    const char *hdr_txt          = (scope_mode == 9u) ? "EV"  : ((scope_mode == 4u) ? "FC" : "IRE");

    uxer_u32 sc = (w >= 960u) ? 2u : 1u;
    uxer_i32 s  = (uxer_i32)sc;
    uxer_i32 sw = 32 * s;
    uxer_i32 step_h = (scope_mode == 9u) ? (18 * s) : (26 * s);
    uxer_i32 hdr_h  = 14 * s;
    uxer_i32 sh = hdr_h + (uxer_i32)nsteps * step_h + 4 * s;
    uxer_i32 x0 = (uxer_i32)w - sw - 4 * s;
    uxer_i32 y0 = ((uxer_i32)h - sh) / 2;
    if (y0 < 48 * s) y0 = 48 * s;

    uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0, y0, sw, sh, 0x000Du);
    uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0, y0, sw, 1, UXER_C_CARD_FRAME);
    uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0, y0 + sh - 1, sw, 1, UXER_C_CARD_FRAME);
    uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0, y0, 1, sh, UXER_C_CARD_FRAME);
    uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + sw - 1, y0, 1, sh, UXER_C_CARD_FRAME);
    uxer_draw_text_center_over(virt, w, h, rowpx, fmt, x0 + sw / 2, y0 + 3 * s, hdr_txt, sc, UXER_C_TEXT_DIM, sw - 2 * s);

    uxer_i32 by = y0 + hdr_h;
    for (uxer_u32 i = 0u; i < nsteps; i++) {
        uxer_fill_rect_over(virt, w, h, rowpx, fmt, x0 + 2 * s, by, 7 * s, step_h - s, tbl[i].col);
        if (tbl[i].lbl[0] != '\0') {
            uxer_i32 ty = by + (step_h - 7 * s) / 2;
            uxer_draw_text_over_clip(virt, w, h, rowpx, fmt, x0 + 11 * s, ty,
                                     tbl[i].lbl, sc, UXER_C_WHITE, sw - 12 * s);
        }
        by += step_h;
    }
    return 1u;
}

/* =========================================================================
 * 9. Wave 41 NATV Hardware Key Router & Event Neutralizer (Pure C, 0 syscalls)
 * ========================================================================= */
typedef struct {
    uxer_u32 prev_held;
    uxer_u32 card_was_active;
    uxer_u32 last_card_src;
    uxer_u32 pad0;
    uxer_u64 last_key_ms;
} uxer_natv_key_state_t;

static inline uxer_u32 uxer_natv_key_step(volatile struct natv_bus *bus,
                                          uxer_natv_key_state_t *ks,
                                          uxer_u32 held_mask,
                                          uxer_u64 now_ms,
                                          uxer_u32 card_active,
                                          uxer_u32 src_id,
                                          uxer_u32 flags) {
    if (!bus || !ks) return NATV_KEY_NONE;
    if (!card_active || src_id == 0u) {
        ks->card_was_active = 0u;
        ks->last_card_src   = 0u;
        ks->prev_held       = held_mask;
        return NATV_KEY_NONE;
    }
    if (!ks->card_was_active || ks->last_card_src != src_id) {
        ks->card_was_active = 1u;
        ks->last_card_src   = src_id;
        ks->prev_held       = held_mask;
        return NATV_KEY_NONE;
    }
    uxer_u32 rising = held_mask & (~ks->prev_held);
    ks->prev_held   = held_mask;
    if (rising == 0u) return NATV_KEY_NONE;

    if (ks->last_key_ms != 0ULL && now_ms >= ks->last_key_ms &&
        (now_ms - ks->last_key_ms) < (uxer_u64)UXER_NATV_KEY_DEBOUNCE_MS) {
        return NATV_KEY_NONE;
    }

    if ((rising & UXER_KM_MENU) != 0u && (flags & NATV_F_DISMISS_MENU) != 0u) {
        (void)natv_clear_card(bus, src_id);
        (void)natv_push_action(bus, src_id, NATV_KEY_MENU);
        ks->last_key_ms     = now_ms;
        ks->card_was_active = 0u;
        ks->last_card_src   = 0u;
        return NATV_KEY_MENU;
    }

    uxer_u32 key = NATV_KEY_NONE;
    if      ((rising & UXER_KM_CENTER) != 0u && (flags & NATV_F_CAPTURE_CENTER) != 0u) key = NATV_KEY_CENTER;
    else if ((rising & UXER_KM_LEFT)   != 0u && (flags & NATV_F_CAPTURE_LR)     != 0u) key = NATV_KEY_LEFT;
    else if ((rising & UXER_KM_RIGHT)  != 0u && (flags & NATV_F_CAPTURE_LR)     != 0u) key = NATV_KEY_RIGHT;
    else if ((rising & UXER_KM_UP)     != 0u && (flags & NATV_F_CAPTURE_UD)     != 0u) key = NATV_KEY_UP;
    else if ((rising & UXER_KM_DOWN)   != 0u && (flags & NATV_F_CAPTURE_UD)     != 0u) key = NATV_KEY_DOWN;
    else if ((rising & UXER_KM_TRASH)  != 0u && (flags & NATV_F_CAPTURE_TRASH)  != 0u) key = NATV_KEY_TRASH;

    if (key != NATV_KEY_NONE) {
        (void)natv_push_action(bus, src_id, key);
        ks->last_key_ms = now_ms;
    }
    return key;
}

__attribute__((noinline, unused)) static uxer_u32 uxer_natv_match_ev_key(uxer_u32 ev_id, uxer_u32 card_flags) {
    if ((card_flags & NATV_F_DISMISS_MENU) != 0u) {
        if (ev_id == UXER_EV_TACT_MENU_ON || ev_id == UXER_EV_FUNC_MAIN_MENU_ON ||
            ev_id == UXER_EV_FUNC_CUST_MENU_ON) {
            return NATV_KEY_MENU;
        }
    }
    if ((card_flags & NATV_F_CAPTURE_CENTER) != 0u) {
        if (ev_id == UXER_EV_TACT_ENTER_ON || ev_id == UXER_EV_TACT_ENTER_REP ||
            ev_id == UXER_EV_MS_ENTER_ON   || ev_id == UXER_EV_FUNC_FOCUS_STD_ON) {
            return NATV_KEY_CENTER;
        }
    }
    if ((card_flags & NATV_F_CAPTURE_LR) != 0u) {
        if (ev_id == UXER_EV_TACT_LEFT_ON  || ev_id == UXER_EV_TACT_LEFT_REP ||
            ev_id == UXER_EV_MS_LEFT_ON    || ev_id == UXER_EV_FUNC_DRIVE_ON ||
            ev_id == UXER_EV_WHEEL_LEFT) {
            return NATV_KEY_LEFT;
        }
        if (ev_id == UXER_EV_TACT_RIGHT_ON || ev_id == UXER_EV_TACT_RIGHT_REP ||
            ev_id == UXER_EV_MS_RIGHT_ON   || ev_id == UXER_EV_ISO_ON ||
            ev_id == UXER_EV_ISO_OFF       || ev_id == UXER_EV_WHEEL_RIGHT) {
            return NATV_KEY_RIGHT;
        }
    }
    if ((card_flags & NATV_F_CAPTURE_UD) != 0u) {
        if (ev_id == UXER_EV_TACT_UP_ON    || ev_id == UXER_EV_TACT_UP_REP ||
            ev_id == UXER_EV_MS_UP_ON) {
            return NATV_KEY_UP;
        }
        if (ev_id == UXER_EV_TACT_DOWN_ON  || ev_id == UXER_EV_TACT_DOWN_REP ||
            ev_id == UXER_EV_MS_DOWN_ON    || ev_id == UXER_EV_FUNC_EXPCOMP_ON ||
            ev_id == UXER_EV_FUNC_WB_ON) {
            return NATV_KEY_DOWN;
        }
    }
    if ((card_flags & NATV_F_CAPTURE_TRASH) != 0u) {
        if (ev_id == UXER_EV_TACT_DELETE_ON || ev_id == UXER_EV_TACT_DELETE_REP ||
            ev_id == UXER_EV_FUNC_DELETE_ON) {
            return NATV_KEY_TRASH;
        }
    }
    return NATV_KEY_NONE;
}


/* =========================================================================
 * 10. Wave 42 Native 6-Tile ARRI/Leica LiveView Cinema Command Deck
 *     (0 udiv, 0 FP, pure 7-bit ASCII '*' dot, Main UI Thread safe!)
 * ========================================================================= */
#define UXER_DECK_NTILES             6u
#define UXER_DECK_TILE_SCOPES        0u
#define UXER_DECK_TILE_GUIDES        1u
#define UXER_DECK_TILE_DSQ           2u
#define UXER_DECK_TILE_FILM          3u
#define UXER_DECK_TILE_SLATE         4u
#define UXER_DECK_TILE_CLEAN         5u
#define UXER_DECK_KEY_DEBOUNCE_MS    110u

/* ARRI / Leica Obsidian Hardware Console Palette (RGBA4444) */
#define UXER_C_DECK_GLASS            0x012Eu /* Deep frosted obsidian glass */
#define UXER_C_DECK_TILE             0x112Fu /* Recessed dark slate tile */
#define UXER_C_DECK_TILE_SEL         0x123Fu /* Illuminated active-focus tile */
#define UXER_C_DECK_TILE_BDR         0x234Fu /* Hairline tile frame */
#define UXER_C_DECK_OFF_PIP          0x345Fu /* Inactive indicator dot */
#define UXER_C_DECK_UNL_TXT          0x678Fu /* Muted UNLOADED text */
#define UXER_C_DECK_UNL_BAR          0x334Fu /* Muted UNLOADED rail */

/* Fail-Closed L37 Peer Block Validation (magic, version, base, e_avail, e_commit bounds) */
typedef struct {
    uxer_u64 blk;
    uxer_u64 data;
    uxer_u32 e_commit;
    uxer_u32 version;
} uxer_peer_info_t;

static inline int uxer_validate_peer_block(uxer_u64 fn_va,
                                           uxer_u64 appfw_base,
                                           uxer_u32 expected_magic,
                                           uxer_u32 max_ver,
                                           uxer_u32 avail_u32_idx,
                                           uxer_u32 commit_u32_idx,
                                           uxer_peer_info_t *out) {
    if (out) {
        out->blk      = 0ULL;
        out->data     = 0ULL;
        out->e_commit = 0u;
        out->version  = 0u;
    }
    if (appfw_base < 0x10000ULL || fn_va < 0x10000ULL) return 0;
    if (fn_va >= appfw_base && fn_va < appfw_base + 0x08000000ULL) return 0;
    uxer_u64 blk = fn_va & ~0xFFFULL;
    const volatile uxer_u32 *h32 = (const volatile uxer_u32 *)(uxer_uintptr)blk;
    const volatile uxer_u64 *h64 = (const volatile uxer_u64 *)(uxer_uintptr)blk;
    if (h32[0] != expected_magic) return 0;
    uxer_u32 ver = h32[1];
    if (ver < 1u || ver > max_ver) return 0;
    if (h64[1] != appfw_base) return 0;
    uxer_u32 e_avail = h32[avail_u32_idx];
    if (blk + (uxer_u64)e_avail != fn_va) return 0;
    uxer_u32 e_commit = h32[commit_u32_idx];
    if (e_commit < 0x40u || e_commit >= 0x10000u || (e_commit & 3u) != 0u) return 0;
    uxer_u64 dp = h64[2];
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0;
    if (out) {
        out->blk      = blk;
        out->data     = dp;
        out->e_commit = e_commit;
        out->version  = ver;
    }
    return 1;
}

/* 350 ms Double-Tap C2/Trash FSM (identical timing/guard invariants to 2x ISO -> Auto-ISO!) */
typedef struct {
    uxer_u64 last_tap_ms;
    uxer_u64 last_toggle_ms;
    uxer_u32 trigger_cnt;
    uxer_u32 single_tap_cnt;
    uxer_u32 bounce_reject_cnt;
    uxer_u32 pad0;
} uxer_c2_dtap_fsm_t;

static inline uxer_u32 uxer_c2_dtap_step(uxer_c2_dtap_fsm_t *fsm, uxer_u64 now_ms) {
    if (!fsm) return 0u;
    if (fsm->last_toggle_ms != 0ULL && now_ms >= fsm->last_toggle_ms &&
        (now_ms - fsm->last_toggle_ms) < (uxer_u64)UXER_ISO_DTAP_COOLDOWN_MS) {
        fsm->bounce_reject_cnt++;
        return 0u;
    }
    if (fsm->last_tap_ms != 0ULL && now_ms >= fsm->last_tap_ms) {
        uxer_u64 dt = now_ms - fsm->last_tap_ms;
        if (dt < (uxer_u64)UXER_ISO_DTAP_MIN_MS) {
            fsm->bounce_reject_cnt++;
            return 0u;
        }
        if (dt <= (uxer_u64)UXER_ISO_DTAP_WINDOW_MS) {
            fsm->last_tap_ms    = 0ULL;
            fsm->last_toggle_ms = now_ms;
            fsm->trigger_cnt++;
            return 1u;
        }
    }
    fsm->last_tap_ms = now_ms;
    fsm->single_tap_cnt++;
    return 0u;
}

/* Logical Event Matcher while Cinema Command Deck is open (neutralizes 100% of LiveView keys!) */
static inline uxer_u32 uxer_deck_match_ev_key(uxer_u32 ev_id, uxer_u32 *out_is_repeat) {
    uxer_u32 k = uxer_natv_match_ev_key(
        ev_id,
        NATV_F_DISMISS_MENU | NATV_F_CAPTURE_CENTER | NATV_F_CAPTURE_LR |
        NATV_F_CAPTURE_UD | NATV_F_CAPTURE_TRASH);
    if (out_is_repeat) {
        *out_is_repeat = (ev_id == UXER_EV_TACT_ENTER_REP || ev_id == UXER_EV_TACT_LEFT_REP ||
                          ev_id == UXER_EV_TACT_RIGHT_REP || ev_id == UXER_EV_TACT_UP_REP ||
                          ev_id == UXER_EV_TACT_DOWN_REP  || ev_id == UXER_EV_TACT_DELETE_REP ||
                          ev_id == UXER_EV_ISO_OFF) ? 1u : 0u;
    }
    return k;
}

/* 0-udiv 3x2 Grid Cursor Navigation with Clean Wrap */
static inline uxer_u32 uxer_deck_nav_step(uxer_u32 sel, uxer_u32 key) {
    if (sel >= UXER_DECK_NTILES) sel = 0u;
    uxer_u32 row = (sel >= 3u) ? 1u : 0u;
    uxer_u32 col = (row != 0u) ? (sel - 3u) : sel;
    if (key == NATV_KEY_LEFT)       col = (col == 0u) ? 2u : (col - 1u);
    else if (key == NATV_KEY_RIGHT) col = (col == 2u) ? 0u : (col + 1u);
    else if (key == NATV_KEY_UP || key == NATV_KEY_DOWN) row ^= 1u;
    return row * 3u + col;
}

/* Exact Verified Peer Cycle Alias Maps (0 udiv) */
static inline uxer_u32 uxer_deck_next_scope_alias(uxer_u32 cur_mode) {
    if (cur_mode == 0u)  return 3167u; /* Off -> Waveform (1) */
    if (cur_mode == 1u)  return 4734u; /* Waveform -> EL Zone (9) */
    if (cur_mode == 9u)  return 1542u; /* EL Zone -> False Color (4) */
    if (cur_mode == 4u)  return 4735u; /* False Color -> Astro Red (10) */
    return 3166u;                      /* Astro Red / other -> Off (0) */
}

static inline uxer_u32 uxer_deck_next_guide_alias(uxer_u32 cur_mode) {
    if (cur_mode == 0u) return 3210u; /* Off -> 2.39:1 (1) */
    if (cur_mode == 1u) return 3213u; /* 2.39:1 -> 16:9+9:16 (4) */
    if (cur_mode == 4u) return 3214u; /* 16:9+9:16 -> 3:2+2.39+9:16 (5) */
    if (cur_mode == 5u) return 3218u; /* 3:2+2.39+9:16 -> 4:5 (9) */
    return 3209u;                     /* 4:5 / other -> Off (0) */
}

static inline uxer_u32 uxer_deck_next_dsq_alias(uxer_u32 cur_ratio) {
    if (cur_ratio == 0u) return 3164u; /* Off -> 1.33x (1) */
    if (cur_ratio == 1u) return 3165u; /* 1.33x -> 1.5x (2) */
    if (cur_ratio == 2u) return 1550u; /* 1.5x -> 1.8x (4) */
    if (cur_ratio == 4u) return 1549u; /* 1.8x -> 2.0x (5) */
    return 3163u;                      /* 2.0x / other -> Off (0) */
}

static inline uxer_u32 uxer_deck_next_film_alias(uxer_u32 cur_row) {
    uxer_u32 nxt = (cur_row < 9u) ? (cur_row + 1u) : 0u;
    return 3244u + nxt; /* Native film_recipes aliases 3244..3253 */
}

/* 0-udiv 2-digit zero-padded formatter (00..99) */
static inline uxer_u32 uxer_deck_append_u2(char *dst, uxer_u32 pos, uxer_u32 cap, uxer_u32 v) {
    if (v > 999u) v = 99u;
    while (v >= 100u) v -= 100u;
    uxer_u32 tens = 0u;
    while (v >= 10u) { v -= 10u; tens++; }
    pos = uxer_append_ch(dst, pos, cap, (char)('0' + tens));
    return uxer_append_ch(dst, pos, cap, (char)('0' + v));
}

typedef struct {
    uxer_u8  loaded;
    uxer_u8  active;
    uxer_u8  step_idx;
    uxer_u8  step_cnt;
    uxer_u32 accent;
    char     value[20];
} uxer_deck_tile_t;

typedef struct {
    uxer_u32         sysmode; /* 2=STILLS, 3=MOVIE */
    uxer_u32         sel;     /* 0..5 selected tile */
    uxer_deck_tile_t tiles[UXER_DECK_NTILES];
} uxer_deck_view_t;

static inline void uxer_deck_set_unloaded(uxer_deck_tile_t *t, uxer_u8 step_cnt) {
    t->loaded   = 0u;
    t->active   = 0u;
    t->step_idx = 0u;
    t->step_cnt = step_cnt;
    t->accent   = NATV_ACCENT_SLATE;
    (void)uxer_append_str(t->value, 0u, sizeof(t->value), "UNLOADED");
}

static inline void uxer_deck_fill_tile_scope(uxer_deck_tile_t *t, int loaded, uxer_u32 mode) {
    if (!loaded) { uxer_deck_set_unloaded(t, 5u); return; }
    static const char k_sc[13][12] = {
        "OFF", "WAVEFORM", "VECTOR", "HISTOGRAM", "FALSE COLOR", "IRE SPEC",
        "PARADE", "TRAFFIC", "WF+TRAFFIC", "EL ZONE", "ASTRO RED", "ETTR LIVE", "ETTR SNAP"
    };
    t->loaded   = 1u;
    t->step_cnt = 5u;
    if (mode > 12u) mode = 0u;
    t->active   = (mode != 0u) ? 1u : 0u;
    if      (mode == 0u)  { t->step_idx = 0u; t->accent = NATV_ACCENT_SLATE; }
    else if (mode == 1u)  { t->step_idx = 1u; t->accent = NATV_ACCENT_TEAL;  }
    else if (mode == 9u)  { t->step_idx = 2u; t->accent = NATV_ACCENT_GOLD;  }
    else if (mode == 4u)  { t->step_idx = 3u; t->accent = NATV_ACCENT_CYAN;  }
    else if (mode == 10u) { t->step_idx = 4u; t->accent = NATV_ACCENT_WARN;  }
    else                  { t->step_idx = 1u; t->accent = NATV_ACCENT_TEAL;  }
    (void)uxer_append_str(t->value, 0u, sizeof(t->value), k_sc[mode]);
}

static inline void uxer_deck_fill_tile_guide(uxer_deck_tile_t *t, int loaded, uxer_u32 mode) {
    if (!loaded) { uxer_deck_set_unloaded(t, 5u); return; }
    static const char k_fg[12][16] = {
        "OFF", "2.39:1", "1.85:1", "16:9", "16:9+9:16", "3:2+2.39+9:16",
        "2.40+4:5", "65:24 XPAN", "9:16 VERT", "4:5", "1:1 SQ", "ACT+TITLE"
    };
    t->loaded   = 1u;
    t->step_cnt = 5u;
    if (mode >= 12u) mode = 0u;
    t->active   = (mode != 0u) ? 1u : 0u;
    t->accent   = t->active ? NATV_ACCENT_CYAN : NATV_ACCENT_SLATE;
    if      (mode == 0u) t->step_idx = 0u;
    else if (mode == 1u) t->step_idx = 1u;
    else if (mode == 4u) t->step_idx = 2u;
    else if (mode == 5u) t->step_idx = 3u;
    else if (mode == 9u) t->step_idx = 4u;
    else                 t->step_idx = 1u;
    (void)uxer_append_str(t->value, 0u, sizeof(t->value), k_fg[mode]);
}

static inline void uxer_deck_fill_tile_dsq(uxer_deck_tile_t *t, int loaded, uxer_u32 ratio) {
    if (!loaded) { uxer_deck_set_unloaded(t, 5u); return; }
    static const char k_dq[11][8] = {
        "OFF", "1.33X", "1.5X", "1.6X", "1.8X", "2.0X",
        "1.33X V", "1.5X V", "1.6X V", "1.8X V", "2.0X V"
    };
    t->loaded   = 1u;
    t->step_cnt = 5u;
    if (ratio >= 11u) ratio = 0u;
    t->active   = (ratio != 0u) ? 1u : 0u;
    t->accent   = t->active ? NATV_ACCENT_TEAL : NATV_ACCENT_SLATE;
    if      (ratio == 0u) t->step_idx = 0u;
    else if (ratio == 1u) t->step_idx = 1u;
    else if (ratio == 2u) t->step_idx = 2u;
    else if (ratio == 4u) t->step_idx = 3u;
    else if (ratio == 5u) t->step_idx = 4u;
    else                  t->step_idx = 2u;
    (void)uxer_append_str(t->value, 0u, sizeof(t->value), k_dq[ratio]);
}

static inline void uxer_deck_fill_tile_film(uxer_deck_tile_t *t, int loaded, uxer_u32 row) {
    if (!loaded) { uxer_deck_set_unloaded(t, 10u); return; }
    static const char k_fr[10][16] = {
        "OFF", "LEICA CHROME", "PORTRA 400", "CINESTILL 800T", "XPAN CLASSIC",
        "KODACHROME 64", "VELVIA 50", "AEROCOLOR 2460", "RICOH POS", "GOLD 200"
    };
    t->loaded   = 1u;
    t->step_cnt = 10u;
    if (row >= 10u) row = 0u;
    t->step_idx = (uxer_u8)row;
    t->active   = (row != 0u) ? 1u : 0u;
    t->accent   = t->active ? NATV_ACCENT_GOLD : NATV_ACCENT_SLATE;
    (void)uxer_append_str(t->value, 0u, sizeof(t->value), k_fr[row]);
}

static inline void uxer_deck_fill_tile_slate(uxer_deck_tile_t *t, int loaded,
                                             uxer_u32 roll, uxer_u32 scene, uxer_u32 take, uxer_u32 auto_log) {
    if (!loaded) { uxer_deck_set_unloaded(t, 1u); return; }
    if (roll == 0u)  roll  = 1u;
    if (scene == 0u) scene = 1u;
    if (take == 0u)  take  = 1u;
    t->loaded   = 1u;
    t->active   = 1u;
    t->step_cnt = 1u;
    t->step_idx = auto_log ? 1u : 0u;
    t->accent   = NATV_ACCENT_GOLD;
    uxer_u32 p = 0u;
    t->value[0] = '\0';
    p = uxer_append_ch(t->value, p, sizeof(t->value), 'R');
    p = uxer_deck_append_u2(t->value, p, sizeof(t->value), roll);
    p = uxer_append_str(t->value, p, sizeof(t->value), " S");
    p = uxer_deck_append_u2(t->value, p, sizeof(t->value), scene);
    p = uxer_append_str(t->value, p, sizeof(t->value), " T");
    (void)uxer_deck_append_u2(t->value, p, sizeof(t->value), take);
}

static inline void uxer_deck_fill_tile_clean(uxer_deck_tile_t *t, int loaded, uxer_u32 swipe_mute) {
    if (!loaded) { uxer_deck_set_unloaded(t, 2u); return; }
    t->loaded   = 1u;
    t->active   = swipe_mute ? 1u : 0u;
    t->step_cnt = 2u;
    t->step_idx = t->active;
    t->accent   = t->active ? NATV_ACCENT_TEAL : NATV_ACCENT_SLATE;
    (void)uxer_append_str(t->value, 0u, sizeof(t->value), t->active ? "ACTIVE" : "OFF");
}

typedef struct {
    void    *virt;
    uxer_u32 w, h, rowpx, fmt;
} uxer_deck_fb_t;

/* 0-udiv Opaque Solid Fill (RGBA4444 & ABGR8888) */
__attribute__((noinline, unused))
static void uxer_deck_fill_solid(const uxer_deck_fb_t *fb,
                                 uxer_i32 x0, uxer_i32 y0, uxer_i32 rw, uxer_i32 rh, uxer_u16 rgba4444) {
    if (!fb || !fb->virt || rw <= 0 || rh <= 0) return;
    uxer_i32 x1 = x0 + rw;
    uxer_i32 y1 = y0 + rh;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (uxer_i32)fb->w) x1 = (uxer_i32)fb->w;
    if (y1 > (uxer_i32)fb->h) y1 = (uxer_i32)fb->h;
    if (x0 >= x1 || y0 >= y1) return;
    uxer_u16 c16 = (uxer_u16)(rgba4444 | 0x000Fu);
    uxer_u32 rp  = fb->rowpx;
    if (fb->fmt == 1u) {
        volatile uxer_u16 *p = (volatile uxer_u16 *)fb->virt;
        for (uxer_i32 y = y0; y < y1; y++) {
            uxer_u32 row = (uxer_u32)y * rp;
            for (uxer_i32 x = x0; x < x1; x++) p[row + (uxer_u32)x] = c16;
        }
    } else if (fb->fmt == 2u) {
        uxer_u32 sr = ((uxer_u32)((c16 >> 12u) & 0xFu)) * 17u;
        uxer_u32 sg = ((uxer_u32)((c16 >>  8u) & 0xFu)) * 17u;
        uxer_u32 sb = ((uxer_u32)((c16 >>  4u) & 0xFu)) * 17u;
        uxer_u32 c32 = (0xFFu << 24u) | (sb << 16u) | (sg << 8u) | sr;
        volatile uxer_u32 *p = (volatile uxer_u32 *)fb->virt;
        for (uxer_i32 y = y0; y < y1; y++) {
            uxer_u32 row = (uxer_u32)y * rp;
            for (uxer_i32 x = x0; x < x1; x++) p[row + (uxer_u32)x] = c32;
        }
    }
}

/* 0-udiv Bordered Box Helper (replaces 4 repeated edge calls -> crisp & compact!) */
__attribute__((noinline, unused))
static void uxer_deck_draw_box(const uxer_deck_fb_t *fb,
                               uxer_i32 x0, uxer_i32 y0, uxer_i32 rw, uxer_i32 rh,
                               uxer_u16 bdr_col, uxer_i32 b) {
    uxer_deck_fill_solid(fb, x0, y0, rw, b, bdr_col);
    uxer_deck_fill_solid(fb, x0, y0 + rh - b, rw, b, bdr_col);
    uxer_deck_fill_solid(fb, x0, y0, b, rh, bdr_col);
    uxer_deck_fill_solid(fb, x0 + rw - b, y0, b, rh, bdr_col);
}

/* 0-udiv Frosted Translucent Glass Backdrop (13/16 blend in RGBA4444, 7/8 in ABGR8888) */
__attribute__((noinline, unused))
static void uxer_deck_fill_glass(const uxer_deck_fb_t *fb,
                                 uxer_i32 x0, uxer_i32 y0, uxer_i32 rw, uxer_i32 rh, uxer_u16 rgba4444) {
    if (!fb || !fb->virt || rw <= 0 || rh <= 0) return;
    uxer_i32 x1 = x0 + rw;
    uxer_i32 y1 = y0 + rh;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (uxer_i32)fb->w) x1 = (uxer_i32)fb->w;
    if (y1 > (uxer_i32)fb->h) y1 = (uxer_i32)fb->h;
    if (x0 >= x1 || y0 >= y1) return;
    uxer_u32 sr4 = (uxer_u32)((rgba4444 >> 12u) & 0xFu);
    uxer_u32 sg4 = (uxer_u32)((rgba4444 >>  8u) & 0xFu);
    uxer_u32 sb4 = (uxer_u32)((rgba4444 >>  4u) & 0xFu);
    uxer_u32 sa4 = (uxer_u32)(rgba4444 & 0xFu);
    uxer_u32 rp  = fb->rowpx;
    if (fb->fmt == 1u) {
        volatile uxer_u16 *p = (volatile uxer_u16 *)fb->virt;
        for (uxer_i32 y = y0; y < y1; y++) {
            uxer_u32 row = (uxer_u32)y * rp;
            for (uxer_i32 x = x0; x < x1; x++) {
                uxer_u16 d = p[row + (uxer_u32)x];
                uxer_u32 da = (uxer_u32)(d & 0xFu);
                if (da == 0u) {
                    p[row + (uxer_u32)x] = rgba4444;
                } else {
                    uxer_u32 dr = (uxer_u32)((d >> 12u) & 0xFu);
                    uxer_u32 dg = (uxer_u32)((d >>  8u) & 0xFu);
                    uxer_u32 db = (uxer_u32)((d >>  4u) & 0xFu);
                    uxer_u32 or4 = (sr4 * 13u + dr * 3u + 8u) >> 4u;
                    uxer_u32 og4 = (sg4 * 13u + dg * 3u + 8u) >> 4u;
                    uxer_u32 ob4 = (sb4 * 13u + db * 3u + 8u) >> 4u;
                    uxer_u32 oa4 = 15u - (((15u - da) * 3u) >> 4u);
                    if (oa4 < sa4) oa4 = sa4;
                    p[row + (uxer_u32)x] = (uxer_u16)((or4 << 12u) | (og4 << 8u) | (ob4 << 4u) | oa4);
                }
            }
        }
    } else if (fb->fmt == 2u) {
        uxer_u32 sr8 = sr4 * 17u, sg8 = sg4 * 17u, sb8 = sb4 * 17u, sa8 = sa4 * 17u;
        uxer_u32 s32 = (sa8 << 24u) | (sb8 << 16u) | (sg8 << 8u) | sr8;
        volatile uxer_u32 *p = (volatile uxer_u32 *)fb->virt;
        for (uxer_i32 y = y0; y < y1; y++) {
            uxer_u32 row = (uxer_u32)y * rp;
            for (uxer_i32 x = x0; x < x1; x++) {
                uxer_u32 d = p[row + (uxer_u32)x];
                uxer_u32 da = (d >> 24u) & 0xFFu;
                if (da == 0u) {
                    p[row + (uxer_u32)x] = s32;
                } else {
                    uxer_u32 dr = d & 0xFFu;
                    uxer_u32 dg = (d >> 8u) & 0xFFu;
                    uxer_u32 db = (d >> 16u) & 0xFFu;
                    uxer_u32 or8 = (sr8 * 7u + dr + 4u) >> 3u;
                    uxer_u32 og8 = (sg8 * 7u + dg + 4u) >> 3u;
                    uxer_u32 ob8 = (sb8 * 7u + db + 4u) >> 3u;
                    uxer_u32 oa8 = 255u - ((255u - da) >> 3u);
                    if (oa8 < sa8) oa8 = sa8;
                    p[row + (uxer_u32)x] = (oa8 << 24u) | (ob8 << 16u) | (og8 << 8u) | or8;
                }
            }
        }
    }
}

/* 0-udiv Pure 7-bit ASCII Text Renderer for Command Deck */
__attribute__((noinline, unused))
static void uxer_deck_draw_text(const uxer_deck_fb_t *fb,
                                uxer_i32 x, uxer_i32 y, const char *s, uxer_u32 scale,
                                uxer_u16 col, uxer_i32 max_w) {
    if (!s || scale == 0u) return;
    uxer_i32 cx  = x;
    uxer_i32 adv = (uxer_i32)(6u * scale);
    uxer_i32 gw  = (uxer_i32)(5u * scale);
    while (*s != '\0') {
        if (max_w > 0 && (cx - x) + gw > max_w) break;
        uxer_u32 gi = uxer_glyph_idx(*s++);
        for (uxer_u32 gy = 0u; gy < 7u; gy++) {
            uxer_u8 bits = k_uxer_font5x7[gi][gy];
            if (bits == 0u) continue;
            for (uxer_u32 gx = 0u; gx < 5u; gx++) {
                if ((bits & (uxer_u8)(1u << (4u - gx))) != 0u) {
                    uxer_deck_fill_solid(fb, cx + (uxer_i32)(gx * scale), y + (uxer_i32)(gy * scale),
                                         (uxer_i32)scale, (uxer_i32)scale, col);
                }
            }
        }
        cx += adv;
    }
}

/* 0-udiv, 0-FP Native 6-Tile ARRI/Leica LiveView Cinema Command Deck Renderer */
__attribute__((noinline, unused))
static uxer_u32 uxer_render_command_deck(void *virt, uxer_u32 w, uxer_u32 h,
                                         uxer_u32 rowpx, uxer_u32 fmt,
                                         const uxer_deck_view_t *v) {
    if (!virt || !v || w < 320u || h < 240u || (fmt != 1u && fmt != 2u)) return 0u;
    uxer_deck_fb_t fb = { virt, w, h, rowpx, fmt };
    uxer_u32 sc = (w >= 960u) ? 2u : 1u;
    uxer_i32 s  = (uxer_i32)sc;

    /* Exact centered console geometry: 484x236 on 640x480 LCD, 968x472 on 1024x768 EVF (0 udiv!) */
    uxer_i32 cw = 484 * s;
    uxer_i32 ch = 236 * s;
    if (cw > (uxer_i32)w - 16 * s) cw = (uxer_i32)w - 16 * s;
    if (ch > (uxer_i32)h - 16 * s) ch = (uxer_i32)h - 16 * s;
    uxer_i32 x0 = (uxer_i32)((w - (uxer_u32)cw) >> 1u);
    uxer_i32 y0 = (uxer_i32)((h - (uxer_u32)ch) >> 1u);

    uxer_i32 hdr_h  = 28 * s;
    uxer_i32 foot_h = 24 * s;

    /* 1. Subtle 2px outer frosted drop shadow + Obsidian Frosted Console Body */
    uxer_deck_fill_glass(&fb, x0 - 2 * s, y0 - 2 * s, cw + 4 * s, ch + 4 * s, 0x0009u);
    uxer_deck_fill_glass(&fb, x0, y0, cw, ch, UXER_C_DECK_GLASS);

    /* Crisp 1px brushed-titanium bezel + 2px top Leica/ARRI warm-gold signature rail */
    uxer_deck_draw_box(&fb, x0, y0, cw, ch, UXER_C_CARD_FRAME, s);
    uxer_deck_fill_solid(&fb, x0, y0, cw, 2 * s, UXER_C_NATV_GOLD);

    /* Bottom optical corner alignment ticks (ARRI console accent) */
    uxer_deck_fill_solid(&fb, x0, y0 + ch - 8 * s, 2 * s, 8 * s, UXER_C_NATV_GOLD);
    uxer_deck_fill_solid(&fb, x0, y0 + ch - 2 * s, 8 * s, 2 * s, UXER_C_NATV_GOLD);
    uxer_deck_fill_solid(&fb, x0 + cw - 2 * s, y0 + ch - 8 * s, 2 * s, 8 * s, UXER_C_NATV_GOLD);
    uxer_deck_fill_solid(&fb, x0 + cw - 8 * s, y0 + ch - 2 * s, 8 * s, 2 * s, UXER_C_NATV_GOLD);

    /* 2. Instrument Header Bar: "CINEMA COMMAND DECK" + live MOVIE/STILLS pill + "2x C2" hint */
    uxer_deck_fill_solid(&fb, x0 + s, y0 + 2 * s, cw - 2 * s, hdr_h - 2 * s, UXER_C_CARD_HDR);
    uxer_deck_fill_solid(&fb, x0 + s, y0 + hdr_h, cw - 2 * s, s, UXER_C_CARD_DIV);
    uxer_deck_fill_solid(&fb, x0 + 12 * s, y0 + 11 * s, 5 * s, 5 * s, UXER_C_NATV_GOLD);
    uxer_deck_draw_text(&fb, x0 + 23 * s, y0 + 10 * s, "CINEMA COMMAND DECK", sc, UXER_C_WHITE, 160 * s);

    /* Rightmost "2x C2" gesture badge */
    uxer_i32 c2_x = x0 + cw - 42 * s;
    uxer_deck_draw_text(&fb, c2_x, y0 + 10 * s, "2X C2", sc, UXER_C_TEXT_DIM, 36 * s);

    /* Live Mode Badge Pill: MOVIE (warm gold) vs STILLS (optics cyan) */
    int is_movie = (v->sysmode == 3u);
    const char *mb_txt = is_movie ? "MOVIE" : "STILLS";
    uxer_u16    mb_acc = is_movie ? UXER_C_NATV_GOLD : UXER_C_NATV_CYAN;
    uxer_i32    mb_w   = (is_movie ? 44 : 50) * s;
    uxer_i32    mb_x   = c2_x - mb_w - 10 * s;
    uxer_deck_fill_solid(&fb, mb_x, y0 + 7 * s, mb_w, 14 * s, UXER_C_DECK_TILE);
    uxer_deck_draw_box(&fb, mb_x, y0 + 7 * s, mb_w, 14 * s, UXER_C_CARD_DIV, s);
    uxer_deck_fill_solid(&fb, mb_x, y0 + 7 * s, 3 * s, 14 * s, mb_acc);
    uxer_deck_draw_text(&fb, mb_x + 7 * s, y0 + 10 * s, mb_txt, sc, mb_acc, mb_w - 8 * s);

    /* 3. 3x2 Interactive Cinema Tile Grid (each tile 148*s x 76*s, exact fit in 484*s!) */
    static const char k_titles[UXER_DECK_NTILES][12] = {
        "SCOPES", "GUIDES", "DE-SQUEEZE", "FILM LOOK", "SLATE", "CLEAN GLASS"
    };
    uxer_i32 tw  = 148 * s;
    uxer_i32 th  = 76 * s;
    uxer_i32 gx0 = x0 + 12 * s;
    uxer_i32 gy0 = y0 + hdr_h + 11 * s;
    uxer_u32 sel = (v->sel < UXER_DECK_NTILES) ? v->sel : 0u;

    for (uxer_u32 idx = 0u; idx < UXER_DECK_NTILES; idx++) {
        uxer_u32 row = (idx >= 3u) ? 1u : 0u;
        uxer_u32 col = (row != 0u) ? (idx - 3u) : idx;
        uxer_i32 tx  = gx0 + (uxer_i32)col * (156 * s);
        uxer_i32 ty  = gy0 + (uxer_i32)row * (84 * s);
        int is_sel   = (idx == sel);
        const uxer_deck_tile_t *t = &v->tiles[idx];

        uxer_u16 acc      = t->loaded ? uxer_natv_accent_col(t->accent) : UXER_C_DECK_UNL_BAR;
        uxer_u16 rail_col = t->loaded ? (t->active ? acc : UXER_C_CARD_FRAME) : UXER_C_DECK_UNL_BAR;
        uxer_i32 b        = is_sel ? (2 * s) : s;

        /* Tile surface + focus frame + left accent rail */
        uxer_deck_fill_solid(&fb, tx, ty, tw, th, is_sel ? UXER_C_DECK_TILE_SEL : UXER_C_DECK_TILE);
        uxer_deck_draw_box(&fb, tx, ty, tw, th, is_sel ? UXER_C_NATV_GOLD : UXER_C_DECK_TILE_BDR, b);
        uxer_deck_fill_solid(&fb, tx + b, ty + b, 3 * s, th - 2 * b,
                             (is_sel && !t->active) ? UXER_C_NATV_GOLD : rail_col);

        /* Tile header label + top-right live status dot */
        uxer_deck_draw_text(&fb, tx + 11 * s, ty + 9 * s,
                            k_titles[idx], sc, is_sel ? UXER_C_WHITE : UXER_C_TEXT_DIM, tw - 28 * s);
        uxer_u16 dot_col = (!t->loaded) ? UXER_C_DECK_UNL_BAR : (t->active ? acc : UXER_C_DECK_OFF_PIP);
        uxer_deck_fill_solid(&fb, tx + tw - 13 * s, ty + 10 * s, 5 * s, 5 * s, dot_col);

        /* Hero live value readout: crisp 2x bold for <= 11 chars, centered 1x for > 11 chars */
        uxer_u32 vlen = 0u;
        while (t->value[vlen] != '\0' && vlen < 19u) vlen++;
        uxer_u16 val_col = (!t->loaded) ? UXER_C_DECK_UNL_TXT
                                        : (t->active ? UXER_C_WHITE : UXER_C_TEXT_DIM);
        if (vlen > 0u) {
            int big = (vlen <= 11u);
            uxer_i32 vx = tx + ((vlen == 11u) ? (10 * s) : (11 * s));
            uxer_deck_draw_text(&fb, vx, ty + (big ? (27 * s) : (34 * s)),
                                t->value, big ? (sc << 1u) : sc, val_col, tw - 14 * s);
        }

        /* Bottom step-pip indicator bar (0 udiv constant geometry for step_cnt in {1,2,5,10}) */
        uxer_u32 nsteps = t->step_cnt;
        uxer_i32 px0 = tx + 11 * s;
        uxer_i32 py0 = ty + th - 14 * s;
        uxer_i32 ph  = 4 * s;
        uxer_i32 pw  = 126 * s;
        uxer_i32 pg  = 0;
        if      (nsteps == 2u)  { pw = 61 * s; pg = 4 * s; }
        else if (nsteps == 5u)  { pw = 23 * s; pg = 3 * s; }
        else if (nsteps == 10u) { pw = 11 * s; pg = 2 * s; }
        else                    { nsteps = 1u; pw = 126 * s; pg = 0; }

        for (uxer_u32 k = 0u; k < nsteps; k++) {
            uxer_u16 pcol = UXER_C_METER_BG;
            if (t->loaded) {
                if (nsteps == 1u) {
                    pcol = (t->step_idx != 0u) ? acc : UXER_C_CARD_FRAME;
                } else if (k == (uxer_u32)t->step_idx) {
                    pcol = t->active ? acc : UXER_C_TEXT_DIM;
                }
            }
            uxer_deck_fill_solid(&fb, px0 + (uxer_i32)k * (pw + pg), py0, pw, ph, pcol);
        }
    }

    /* 4. Footer Key-Hint Bar */
    uxer_i32 fy = y0 + ch - foot_h;
    uxer_deck_fill_solid(&fb, x0 + s, fy, cw - 2 * s, s, UXER_C_CARD_DIV);
    uxer_deck_fill_solid(&fb, x0 + s, fy + s, cw - 2 * s, foot_h - 2 * s, UXER_C_CARD_FOOT);
    static const char k_foot[] = "[D-PAD] SELECT   [CTR] CYCLE   [MENU] CLOSE";
    uxer_i32 ftw = 257 * s;
    uxer_i32 ftx = x0 + (uxer_i32)(((uxer_u32)(cw - ftw)) >> 1u);
    uxer_deck_draw_text(&fb, ftx, fy + 8 * s, k_foot, sc, UXER_C_TEXT_DIM, cw - 16 * s);
    return 1u;
}

#endif /* WAVE33_MENU_ICONS_UX_CORE_H */
