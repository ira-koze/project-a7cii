/*
 * vintage_lens_core.h — Wave 36 Module 2: Non-CPU Vintage Lens Live Sharpness Bar +
 *                       8-Slot Auto-IBIS & EXIF Lens Bank Pure-Integer Core
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Strictly 100% volatile RAM-only, pure integer (0 FP/SIMD), 0 libc heap,
 * 0 NAND, 0 NVRAM, 0 paid licenses, shared verbatim between PIC block and tests.
 */
#ifndef WAVE36_VINTAGE_LENS_CORE_H
#define WAVE36_VINTAGE_LENS_CORE_H

#if (defined(_WIN32) || defined(__x86_64__)) && !defined(HOST_TEST)
#define HOST_TEST 1
#include "fsys_sd_common.h"
#undef HOST_TEST
#else
#include "fsys_sd_common.h"
#endif

typedef __UINT8_TYPE__   vl_u8;
typedef __UINT16_TYPE__  vl_u16;
typedef __INT16_TYPE__   vl_i16;
typedef __UINT32_TYPE__  vl_u32;
typedef __INT32_TYPE__   vl_i32;
typedef __UINT64_TYPE__  vl_u64;

#define VLENS_MAGIC              0x534E4C56u /* 'VLNS' */
#define VLENS_VERSION            1u
#define VLENS_NROWS              8u          /* Row 0=Off, Rows 1..7 -> 8-slot bank */
#define VLENS_NSLOTS             8u          /* 8 Vintage Lens Bank slots (1..8) */
#define VLENS_NAME_CAP           16u         /* 15 printable chars + NUL */
#define VLENS_HUD_DATA_OFF       0x0200u
#define UX_SRC_VINTAGE_LENS      43u

/* Exact Ver. 2.01 SteadyShot Manual Focal Length Enum Count (jump table 0x04C7CC88) */
#define VLENS_IBIS_TABLE_LEN     47u
#define VLENS_STEADY_AUTO        0u
#define VLENS_STEADY_MANUAL      1u

/* Camera Modes & ScreenManager SID Masks */
#define VLENS_SYSMODE_STILLS     2u
#define VLENS_SYSMODE_MOVIE      3u
#define VLENS_SYSMODE_PLAYBACK   4u
#define VLENS_LCD_SID_MASK       0x000010F0u
#define VLENS_EVF_SID_MASK       0x00002F00u
#define VLENS_MAG_SID_MASK       0x0000C000u

/* RO LiveView Focus-Box ROI (64x64 center focus box, 0% writes to LV DMA!) */
#define VLENS_ROI_W              64u
#define VLENS_ROI_H              64u
#define VLENS_ROI_PIXELS         (VLENS_ROI_W * VLENS_ROI_H) /* 4,096 B */

/* Ver. 2.01 Read-Only AdamSequencer PRC L0 LiveView Ring */
#define VLENS_CP_PRC_ADAM_BASE   0x01211C80u
#define VLENS_CP_PRC_ADAM_OFF    0x10u
#define VLENS_CP_PRC_ADAM_LEN    0x300u
#define VLENS_DMM_SIZE           4096u
#define VLENS_DRAM_LO            0x400000000ULL
#define VLENS_DRAM_HI            0x500000000ULL

/* Sharpness Gauge Thresholds */
#define VLENS_SHARP_MIN_VALID    120u  /* Minimum score to treat scene as textured */
#define VLENS_SHARP_PEAK_PCT     92u   /* >= 92% of rolling peak => nailed critical focus! */
#define VLENS_CFG_MAX_BYTES      2048u /* Max LENSES.CFG read buffer */

/* Error Codes */
#define VLENS_ERR_NONE           0u
#define VLENS_ERR_NO_DLSYM       1u
#define VLENS_ERR_PTHREAD        2u
#define VLENS_ERR_MMAP           3u
#define VLENS_ERR_IPC_IBIS       4u
#define VLENS_ERR_NO_SD          5u

/* One Vintage Lens Bank Profile Slot */
struct vlens_profile {
    vl_u16 focal_mm;             /* Exact optical focal length (8..1000 mm) */
    vl_u16 aperture_x10;         /* Max aperture x10 (e.g. 12 = f/1.2, 14 = f/1.4, 20 = f/2.0) */
    vl_u16 ibis_mm;              /* Nearest Sony Ver. 2.01 SteadyShot mm (8..1000) */
    vl_u8  ibis_enum;            /* Exact Sony Ver. 2.01 SteadyShot enum (0..46) */
    vl_u8  from_sd;              /* 1 if loaded from SD LENSES.CFG, 0 if built-in default */
    char   name[VLENS_NAME_CAP]; /* Short label (e.g. "Helios 44-2", "Leica M") */
};

_Static_assert(sizeof(struct vlens_profile) == 24u, "vlens_profile must be 24 B");

/* Live Pure-Integer Sharpness Gauge State */
struct vlens_sharp_gauge {
    vl_u32 cur_score;            /* Current Tenengrad/Sobel focus-box contrast */
    vl_u32 peak_score;           /* Rolling peak contrast (decays smoothly) */
    vl_u32 pct;                  /* 0..100% normalized sharpness */
    vl_u32 peak_pct;             /* 0..100% peak-hold marker */
    vl_u32 is_peak;              /* 1 when nailed >= 92% of peak */
    vl_u32 idle_ticks;           /* Frames since last peak for smooth decay */
};

/* Lock-Free Peer HUD & EXIF Telemetry Struct (H.data + VLENS_HUD_DATA_OFF = +0x0200, 64 B) */
struct vlens_hud_telemetry {
    volatile vl_u32 magic;        /* +0x00: VLENS_MAGIC ('VLNS') */
    volatile vl_u32 version;      /* +0x04: 1u */
    volatile vl_u32 active;       /* +0x08: 1 when a vintage lens slot is active */
    volatile vl_u32 slot_1based;  /* +0x0c: active slot 1..8 (0 = Off) */
    volatile vl_u32 focal_mm;     /* +0x10: optical focal length (e.g. 58) */
    volatile vl_u32 aperture_x10; /* +0x14: max aperture x10 (e.g. 14 = f/1.4) */
    volatile vl_u32 ibis_mm;      /* +0x18: configured Sony SteadyShot mm (e.g. 60) */
    volatile vl_u32 ibis_enum;    /* +0x1c: configured Sony SteadyShot enum (0..46) */
    volatile vl_u32 sharp_pct;    /* +0x20: live sharpness bar 0..100% */
    volatile vl_u32 sharp_peak;   /* +0x24: live sharpness peak marker 0..100% */
    volatile vl_u32 sharp_locked; /* +0x28: 1 when focus nailed at peak */
    volatile vl_u32 sd_loaded;    /* +0x2c: count of slots loaded from LENSES.CFG */
    char            lens_name[VLENS_NAME_CAP]; /* +0x30..+0x3f: active lens name */
};

_Static_assert(sizeof(struct vlens_hud_telemetry) == 64u, "vlens_hud_telemetry must be 64 B");

/* =========================================================================
 * Exact Ver. 2.01 47-Entry SteadyShot Manual Focal Length Table (0x04C7CC88)
 * Verified directly against appFw.so PID 0x40CA / 0x40CB switch jump table!
 * ========================================================================= */
static const vl_u16 VLENS_IBIS_MM[VLENS_IBIS_TABLE_LEN] = {
       8u,    9u,   10u,   11u,   12u,   13u,   14u,   15u,
      16u,   17u,   18u,   19u,   20u,   21u,   24u,   25u,
      28u,   30u,   32u,   35u,   40u,   45u,   50u,   55u,
      60u,   70u,   75u,   80u,   85u,   90u,  100u,  105u,
     120u,  135u,  150u,  180u,  200u,  210u,  250u,  300u,
     350u,  400u,  450u,  500u,  600u,  800u, 1000u
};

static inline vl_u8 vlens_mm_to_steady_enum(vl_u32 focal_mm, vl_u16 *snapped_mm_out) {
    if (focal_mm <= 8u) {
        if (snapped_mm_out) *snapped_mm_out = 8u;
        return 0u;
    }
    if (focal_mm >= 1000u) {
        if (snapped_mm_out) *snapped_mm_out = 1000u;
        return (vl_u8)(VLENS_IBIS_TABLE_LEN - 1u);
    }
    vl_u32 best_idx  = 0u;
    vl_u32 best_diff = 10000u;
    for (vl_u32 i = 0u; i < VLENS_IBIS_TABLE_LEN; i++) {
        vl_u32 m = (vl_u32)VLENS_IBIS_MM[i];
        vl_u32 d = (focal_mm >= m) ? (focal_mm - m) : (m - focal_mm);
        if (d < best_diff) {
            best_diff = d;
            best_idx  = i;
        }
    }
    if (snapped_mm_out) *snapped_mm_out = VLENS_IBIS_MM[best_idx];
    return (vl_u8)best_idx;
}

static inline vl_u16 vlens_steady_enum_to_mm(vl_u32 steady_enum) {
    if (steady_enum >= VLENS_IBIS_TABLE_LEN) return 50u;
    return VLENS_IBIS_MM[steady_enum];
}

/* =========================================================================
 * Built-In 8-Slot Vintage Lens Defaults (0 NAND, 0 NVRAM, Pure RAM!)
 * ========================================================================= */
static inline void vlens_copy_name(char dst[VLENS_NAME_CAP], const char *src) {
    vl_u32 i = 0u;
    if (src) {
        while (i + 1u < VLENS_NAME_CAP && src[i] != '\0') {
            vl_u8 c = (vl_u8)src[i];
            if (c >= 0x20u && c <= 0x7Eu) dst[i] = (char)c;
            else dst[i] = ' ';
            i++;
        }
    }
    while (i > 0u && dst[i - 1u] == ' ') i--;
    dst[i] = '\0';
}

static inline void vlens_set_slot(struct vlens_profile *p, vl_u32 focal_mm,
                                  vl_u32 ap_x10, const char *name, vl_u8 from_sd) {
    if (focal_mm < 8u) focal_mm = 8u;
    if (focal_mm > 1000u) focal_mm = 1000u;
    if (ap_x10 < 9u) ap_x10 = 9u;
    if (ap_x10 > 640u) ap_x10 = 640u;
    vl_u16 snapped = 50u;
    vl_u8  en = vlens_mm_to_steady_enum(focal_mm, &snapped);
    p->focal_mm     = (vl_u16)focal_mm;
    p->aperture_x10 = (vl_u16)ap_x10;
    p->ibis_mm      = snapped;
    p->ibis_enum    = en;
    p->from_sd      = from_sd;
    vlens_copy_name(p->name, name);
}

static inline void vlens_init_default_bank(struct vlens_profile bank[VLENS_NSLOTS]) {
    vlens_set_slot(&bank[0],  28u, 20u, "Leica M 28",  0u); /* Slot 1: 28mm f/2.0 -> IBIS 28mm */
    vlens_set_slot(&bank[1],  35u, 14u, "Leica M 35",  0u); /* Slot 2: 35mm f/1.4 -> IBIS 35mm */
    vlens_set_slot(&bank[2],  50u, 14u, "Canon FD 50", 0u); /* Slot 3: 50mm f/1.4 -> IBIS 50mm */
    vlens_set_slot(&bank[3],  58u, 20u, "Helios 44-2", 0u); /* Slot 4: 58mm f/2.0 -> IBIS 60mm */
    vlens_set_slot(&bank[4],  85u, 18u, "Canon FD 85", 0u); /* Slot 5: 85mm f/1.8 -> IBIS 85mm */
    vlens_set_slot(&bank[5], 135u, 28u, "FD 135",      0u); /* Slot 6: 135mm f/2.8 -> IBIS 135mm */
    vlens_set_slot(&bank[6],  40u, 12u, "Voigt 40",    0u); /* Slot 7: 40mm f/1.2 -> IBIS 40mm */
    vlens_set_slot(&bank[7], 200u, 40u, "FD 200",      0u); /* Slot 8: 200mm f/4.0 -> IBIS 200mm */
}

/* =========================================================================
 * Strict 0-NAND libInfraFsys.so Drive Validation (MBR /dev/mmcaa..mmccd + /dev/mmca..mmcc + /dev/mssdadp0..1; 0 NAND!)
 * ========================================================================= */
static inline int vlens_fsys_is_removable_dev(const char *dev) {
    if (!dev) return 0;
    static const char p_rm[]  = "/nondev/rm";
    static const char p_mmc[] = "/dev/mmc";
    static const char p_msd[] = "/dev/mssdadp";
    int ok_rm = 1;
    for (vl_u32 i = 0u; i < 10u; ++i) { if (dev[i] != p_rm[i]) { ok_rm = 0; break; } }
    if (ok_rm && dev[10] >= '0' && dev[10] <= '3' && dev[11] == '\0') return 1;
    int ok_mmc = 1;
    for (vl_u32 i = 0u; i < 8u; ++i) { if (dev[i] != p_mmc[i]) { ok_mmc = 0; break; } }
    if (ok_mmc && (dev[8] == 'a' || dev[8] == 'b' || dev[8] == 'c')) {
        if (dev[9] == '\0') return 1;
        if (dev[9] >= 'a' && dev[9] <= 'd' && dev[10] == '\0') return 1;
    }
    int ok_msd = 1;
    for (vl_u32 i = 0u; i < 12u; ++i) { if (dev[i] != p_msd[i]) { ok_msd = 0; break; } }
    if (ok_msd && (dev[12] == '0' || dev[12] == '1') && dev[13] == '\0') return 1;
    return 0;
}

static inline char vlens_fsys_validate_one(int raw_ch, vl_u32 mount_mask, int have_mask) {
    int ch = raw_ch;
    if (ch >= 'a' && ch <= 'z') ch -= ('a' - 'A');
    if (ch >= 'A' && ch <= 'Z') {
        if (!have_mask || (((mount_mask >> (vl_u32)(ch - 'A')) & 1u) != 0u)) return (char)ch;
    }
    return 0;
}

static inline char vlens_fsys_probe_removable(int (*gdl)(const char *), vl_u32 mount_mask, int have_mask) {
    if (!gdl) return 0;
    static const char devs[17][16] = {
        "/nondev/rm2", "/nondev/rm1", "/nondev/rm3",
        "/dev/mmcaa", "/dev/mmca", "/dev/mmcab", "/dev/mmcac", "/dev/mmcad",
        "/dev/mmcba", "/dev/mmcb", "/dev/mmcbb", "/dev/mmcbc", "/dev/mmcbd",
        "/dev/mmcca", "/dev/mmcc", "/dev/mssdadp0", "/dev/mssdadp1"
    };
    for (vl_u32 i = 0u; i < 17u; ++i) {
        char c = vlens_fsys_validate_one(gdl(devs[i]), mount_mask, have_mask);
        if (c != 0) return c;
    }
    return 0;
}

static inline char vlens_fsys_validate_drive(int mmca_ret, int mmcb_ret, vl_u32 mount_mask) {
    int cands[2];
    cands[0] = mmca_ret;
    cands[1] = mmcb_ret;
    for (vl_u32 i = 0u; i < 2u; i++) {
        int ch = cands[i];
        if (ch >= 'a' && ch <= 'z') ch -= ('a' - 'A');
        if (ch >= 'A' && ch <= 'Z') {
            if (((mount_mask >> (vl_u32)(ch - 'A')) & 1u) != 0u) return (char)ch;
        }
    }
    return 0; /* Fail closed: 0 NAND risk! */
}

/* =========================================================================
 * Pure-Integer `<drv>:/PRIVATE/CINEMALAB/LENSES.CFG` Parser (0 Heap, 0 FP!)
 * Format (one slot per line, '#' comments allowed):
 *   slot,focal_mm,aperture,name
 * Examples:
 *   1,28,2.0,Leica Elmarit
 *   4,58,2.0,Helios 44-2
 *   7,40,1.2,Voigt Nokton
 *   8,90,2.8,Leica Tele-E
 * Returns number of valid custom slots applied (0..8). Invalid lines ignored safely!
 * ========================================================================= */
static inline int vlens_parse_u32_field(const char **pp, const char *end, vl_u32 *out) {
    const char *p = *pp;
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    if (p >= end || *p < '0' || *p > '9') return 0;
    vl_u32 v = 0u;
    while (p < end && *p >= '0' && *p <= '9') {
        if (v < 100000u) v = v * 10u + (vl_u32)(*p - '0');
        p++;
    }
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    *pp = p;
    *out = v;
    return 1;
}

/* Parses aperture as either "1.4" / "2.0" / "2" OR integer x10 "14" if >= 10 with no dot?
 * Standard human-friendly f-stop: "1.2" -> 12, "2" -> 20, "2.8" -> 28, "11" -> 110! */
static inline int vlens_parse_aperture_x10(const char **pp, const char *end, vl_u32 *out_x10) {
    const char *p = *pp;
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    if (p < end && (*p == 'f' || *p == 'F')) {
        p++;
        if (p < end && *p == '/') p++;
    }
    if (p >= end || *p < '0' || *p > '9') return 0;
    vl_u32 whole = 0u, frac = 0u;
    while (p < end && *p >= '0' && *p <= '9') {
        if (whole < 1000u) whole = whole * 10u + (vl_u32)(*p - '0');
        p++;
    }
    if (p < end && *p == '.') {
        p++;
        if (p < end && *p >= '0' && *p <= '9') {
            frac = (vl_u32)(*p - '0');
            p++;
            while (p < end && *p >= '0' && *p <= '9') p++;
        }
    }
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    vl_u32 x10 = whole * 10u + frac;
    if (x10 < 9u || x10 > 640u) return 0;
    *pp = p;
    *out_x10 = x10;
    return 1;
}

static inline vl_u32 vlens_parse_lenses_cfg(const char *buf, vl_u32 len,
                                            struct vlens_profile bank[VLENS_NSLOTS]) {
    if (!buf || len == 0u || !bank) return 0u;
    if (len > VLENS_CFG_MAX_BYTES) len = VLENS_CFG_MAX_BYTES;
    const char *p   = buf;
    const char *end = buf + len;
    vl_u32 applied  = 0u;

    while (p < end) {
        const char *eol = p;
        while (eol < end && *eol != '\n' && *eol != '\r') eol++;
        const char *q = p;
        while (q < eol && (*q == ' ' || *q == '\t')) q++;
        if (q < eol && *q != '#' && *q != ';') {
            vl_u32 slot = 0u, focal = 0u, ap_x10 = 0u;
            if (vlens_parse_u32_field(&q, eol, &slot) &&
                slot >= 1u && slot <= VLENS_NSLOTS &&
                q < eol && (*q == ',' || *q == ';')) {
                q++;
                if (vlens_parse_u32_field(&q, eol, &focal) &&
                    focal >= 8u && focal <= 1000u &&
                    q < eol && (*q == ',' || *q == ';')) {
                    q++;
                    if (vlens_parse_aperture_x10(&q, eol, &ap_x10)) {
                        char nm[VLENS_NAME_CAP];
                        nm[0] = '\0';
                        if (q < eol && (*q == ',' || *q == ';')) {
                            q++;
                            while (q < eol && (*q == ' ' || *q == '\t')) q++;
                            vl_u32 k = 0u;
                            while (q < eol && *q != '#' && k + 1u < VLENS_NAME_CAP) {
                                vl_u8 c = (vl_u8)(*q++);
                                nm[k++] = (c >= 0x20u && c <= 0x7Eu) ? (char)c : ' ';
                            }
                            while (k > 0u && nm[k - 1u] == ' ') k--;
                            nm[k] = '\0';
                        }
                        vlens_set_slot(&bank[slot - 1u], focal, ap_x10,
                                       nm[0] ? nm : "Custom", 1u);
                        applied++;
                    }
                }
            }
        }
        p = eol;
        while (p < end && (*p == '\n' || *p == '\r')) p++;
    }
    return applied;
}

/* =========================================================================
 * Pure-Integer Tenengrad/Sobel Focus-Box Live Sharpness Gauge
 * ========================================================================= */
static inline vl_u32 vlens_tenengrad_score(const vl_u8 *roi, vl_u32 w, vl_u32 h) {
    if (!roi || w < 4u || h < 4u) return 0u;
    vl_u64 acc = 0ULL;
    vl_u32 cnt = 0u;
    for (vl_u32 y = 1u; y + 1u < h; y++) {
        const vl_u8 *r0 = roi + (y - 1u) * w;
        const vl_u8 *r1 = roi + y * w;
        const vl_u8 *r2 = roi + (y + 1u) * w;
        for (vl_u32 x = 1u; x + 1u < w; x++) {
            vl_i32 gx = -(vl_i32)r0[x - 1u] + (vl_i32)r0[x + 1u]
                        - 2 * (vl_i32)r1[x - 1u] + 2 * (vl_i32)r1[x + 1u]
                        - (vl_i32)r2[x - 1u] + (vl_i32)r2[x + 1u];
            vl_i32 gy = -(vl_i32)r0[x - 1u] - 2 * (vl_i32)r0[x] - (vl_i32)r0[x + 1u]
                        + (vl_i32)r2[x - 1u] + 2 * (vl_i32)r2[x] + (vl_i32)r2[x + 1u];
            vl_u32 agx = (gx < 0) ? (vl_u32)(-gx) : (vl_u32)gx;
            vl_u32 agy = (gy < 0) ? (vl_u32)(-gy) : (vl_u32)gy;
            acc += (vl_u64)agx * (vl_u64)agx + (vl_u64)agy * (vl_u64)agy;
            cnt++;
        }
    }
    return (cnt > 0u) ? (vl_u32)(acc / (vl_u64)cnt) : 0u;
}

static inline void vlens_gauge_reset(struct vlens_sharp_gauge *g) {
    g->cur_score  = 0u;
    g->peak_score = 0u;
    g->pct        = 0u;
    g->peak_pct   = 0u;
    g->is_peak    = 0u;
    g->idle_ticks = 0u;
}

static inline void vlens_gauge_update(struct vlens_sharp_gauge *g, vl_u32 score) {
    g->cur_score = score;
    if (score >= g->peak_score) {
        g->peak_score = score;
        g->idle_ticks = 0u;
    } else {
        g->idle_ticks++;
        /* Gentle peak decay after ~1.5 s (30 ticks) so panning to softer scenes re-scales */
        if (g->idle_ticks >= 30u && g->peak_score > score) {
            vl_u32 decayed = (g->peak_score * 31u + score) >> 5u;
            g->peak_score = (decayed > score) ? decayed : score;
        }
    }
    if (g->peak_score < VLENS_SHARP_MIN_VALID) {
        g->pct      = 0u;
        g->peak_pct = 0u;
        g->is_peak  = 0u;
        return;
    }
    vl_u32 pct = (vl_u32)(((vl_u64)score * 100ULL) / (vl_u64)g->peak_score);
    if (pct > 100u) pct = 100u;
    g->pct      = pct;
    g->peak_pct = 100u;
    g->is_peak  = (pct >= VLENS_SHARP_PEAK_PCT && score >= VLENS_SHARP_MIN_VALID) ? 1u : 0u;
}

/* =========================================================================
 * Pure-Integer OffBitmap Sharpness Bar Renderer (RGBA4444 fmt==1 & ABGR8888 fmt==2)
 * Porter-Duff UNDER compositing inside Safe Zone (y=56..68) — never blocks Sony menus!
 * ========================================================================= */
static inline vl_u16 vlens_under_rgba4444(vl_u16 dst_px, vl_u16 src_px) {
    vl_u32 da = (vl_u32)(dst_px & 0x0Fu);
    if (da >= 0x0Fu) return dst_px;
    if (da == 0u) return src_px;
    vl_u32 sa = (vl_u32)(src_px & 0x0Fu);
    vl_u32 inv_da = 15u - da;
    vl_u32 out_a = da + ((sa * inv_da + 7u) / 15u);
    vl_u32 out_r = (((dst_px >> 12u) & 0x0Fu) * da + (((src_px >> 12u) & 0x0Fu) * sa * inv_da + 7u) / 15u);
    vl_u32 out_g = (((dst_px >>  8u) & 0x0Fu) * da + (((src_px >>  8u) & 0x0Fu) * sa * inv_da + 7u) / 15u);
    vl_u32 out_b = (((dst_px >>  4u) & 0x0Fu) * da + (((src_px >>  4u) & 0x0Fu) * sa * inv_da + 7u) / 15u);
    if (out_a > 0u) { out_r /= out_a; out_g /= out_a; out_b /= out_a; }
    if (out_r > 15u) out_r = 15u;
    if (out_g > 15u) out_g = 15u;
    if (out_b > 15u) out_b = 15u;
    if (out_a > 15u) out_a = 15u;
    return (vl_u16)((out_r << 12u) | (out_g << 8u) | (out_b << 4u) | out_a);
}

static inline vl_u32 vlens_rgba4444_to_abgr8888(vl_u16 p4) {
    vl_u32 r = ((p4 >> 12u) & 0x0Fu) * 17u;
    vl_u32 g = ((p4 >>  8u) & 0x0Fu) * 17u;
    vl_u32 b = ((p4 >>  4u) & 0x0Fu) * 17u;
    vl_u32 a = (p4 & 0x0Fu) * 17u;
    return (a << 24u) | (b << 16u) | (g << 8u) | r;
}

static inline vl_u32 vlens_render_sharpness_bar(void *dst_virt,
                                                vl_u32 bmp_w, vl_u32 bmp_h,
                                                vl_u32 rowpx, vl_u32 fmt,
                                                const struct vlens_hud_telemetry *hud) {
    if (!dst_virt || !hud || !hud->active) return 0u;
    if (bmp_w < 240u || bmp_h < 80u || rowpx < bmp_w) return 0u;
    if (fmt != 1u && fmt != 2u) return 0u;

    vl_u32 bar_w = 160u;
    vl_u32 bar_h = 10u;
    vl_u32 x0    = (bmp_w - bar_w) >> 1u;
    vl_u32 y0    = 58u;
    vl_u32 pct   = (hud->sharp_pct <= 100u) ? hud->sharp_pct : 100u;
    vl_u32 fill  = (bar_w * pct) / 100u;
    vl_u32 pmark = (hud->sharp_peak <= 100u) ? ((bar_w * hud->sharp_peak) / 100u) : bar_w;
    if (pmark >= bar_w) pmark = bar_w - 1u;

    /* RGBA4444 colors: track=dark slate, fill=gold/cyan/teal-peak, peak-tick=white */
    vl_u16 c_bg   = 0x223Bu;
    vl_u16 c_fill = hud->sharp_locked ? 0x1ECFu : (pct >= 65u ? 0x3BEFu : 0xFA2Fu);
    vl_u16 c_tick = 0xFFFFu;
    vl_u32 drawn  = 0u;

    for (vl_u32 dy = 0u; dy < bar_h; dy++) {
        vl_u32 y = y0 + dy;
        for (vl_u32 dx = 0u; dx < bar_w; dx++) {
            vl_u32 x = x0 + dx;
            vl_u16 px = (dx == pmark && pct > 0u) ? c_tick : ((dx < fill) ? c_fill : c_bg);
            if (dy == 0u || dy + 1u == bar_h || dx == 0u || dx + 1u == bar_w) {
                px = hud->sharp_locked ? 0x1ECFu : 0x89AEu;
            }
            if (fmt == 1u) {
                vl_u16 *row = (vl_u16 *)dst_virt + y * rowpx;
                row[x] = vlens_under_rgba4444(row[x], px);
            } else {
                vl_u32 *row = (vl_u32 *)dst_virt + y * rowpx;
                if ((row[x] >> 24u) == 0u) row[x] = vlens_rgba4444_to_abgr8888(px);
            }
            drawn++;
        }
    }
    return drawn;
}

/* =========================================================================
 * Menu-Safe ScreenManager & Mode Helpers
 * ========================================================================= */
static inline int vlens_is_liveview_sid(vl_u32 sid) {
    if (sid >= 32u) return 0;
    return (((1u << sid) & (VLENS_LCD_SID_MASK | VLENS_EVF_SID_MASK)) != 0u) ? 1 : 0;
}

static inline int vlens_is_shooting_sid(vl_u32 sid) {
    if (sid < 32u) {
        vl_u32 bit = 1u << sid;
        return ((bit & (VLENS_LCD_SID_MASK | VLENS_EVF_SID_MASK | VLENS_MAG_SID_MASK)) != 0u) ? 1 : 0;
    }
    if (sid == 225u || sid == 226u || sid == 0x343u) return 1;
    return 0;
}

static inline vl_u32 vlens_resolve_scrmgr_top_sid(const volatile vl_u64 *view9,
                                                  const volatile vl_u64 *ctrl3,
                                                  const volatile vl_u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4B7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        vl_u32 s2 = sid3[2];
        return (s2 < 0x4B7u && !vlens_is_liveview_sid(s2)) ? s2 : 0x4B7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        vl_u32 s1 = sid3[1];
        return (s1 < 0x4B7u && !vlens_is_liveview_sid(s1)) ? s1 : 0x4B7u;
    }
    if (ctrl3[0] != 0ULL || view9[0] != 0ULL || view9[1] != 0ULL || view9[2] != 0ULL) {
        vl_u32 s0 = sid3[0];
        return (s0 < 0x4B7u) ? s0 : 0x4B7u;
    }
    return 0x4B7u;
}

/* =========================================================================
 * Pure-Integer ASCII Toast Formatters ("LENS · 35mm f/1.4 · IBIS 35mm")
 * ========================================================================= */
static inline vl_u32 vlens_append_str(char *dst, vl_u32 pos, vl_u32 cap, const char *s) {
    while (*s && pos + 1u < cap) dst[pos++] = *s++;
    dst[pos] = '\0';
    return pos;
}

static inline vl_u32 vlens_append_u32(char *dst, vl_u32 pos, vl_u32 cap, vl_u32 v) {
    char tmp[12];
    vl_u32 n = 0u;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v != 0u && n < 11u);
    while (n > 0u && pos + 1u < cap) dst[pos++] = tmp[--n];
    dst[pos] = '\0';
    return pos;
}

static inline vl_u32 vlens_append_aperture(char *dst, vl_u32 pos, vl_u32 cap, vl_u32 ap_x10) {
    pos = vlens_append_str(dst, pos, cap, "f/");
    pos = vlens_append_u32(dst, pos, cap, ap_x10 / 10u);
    vl_u32 frac = ap_x10 % 10u;
    if (frac != 0u) {
        pos = vlens_append_str(dst, pos, cap, ".");
        pos = vlens_append_u32(dst, pos, cap, frac);
    }
    return pos;
}

static inline void vlens_format_lens_toast(char out[48], const struct vlens_profile *p) {
    vl_u32 pos = 0u;
    if (!p) {
        (void)vlens_append_str(out, 0u, 48u, "LENS \xc2\xb7 OFF (IBIS RESTORED)");
        return;
    }
    pos = vlens_append_str(out, pos, 48u, "LENS \xc2\xb7 ");
    pos = vlens_append_u32(out, pos, 48u, (vl_u32)p->focal_mm);
    pos = vlens_append_str(out, pos, 48u, "mm ");
    pos = vlens_append_aperture(out, pos, 48u, (vl_u32)p->aperture_x10);
    pos = vlens_append_str(out, pos, 48u, " \xc2\xb7 IBIS ");
    pos = vlens_append_u32(out, pos, 48u, (vl_u32)p->ibis_mm);
    pos = vlens_append_str(out, pos, 48u, "mm");
    (void)pos;
}

static inline void vlens_format_sharp_toast(char out[48], const struct vlens_profile *p,
                                            vl_u32 pct, vl_u32 is_peak) {
    vl_u32 pos = 0u;
    if (pct > 100u) pct = 100u;
    pos = vlens_append_str(out, pos, 48u, is_peak ? "PEAK " : "SHARP ");
    pos = vlens_append_u32(out, pos, 48u, pct);
    pos = vlens_append_str(out, pos, 48u, "% [");
    vl_u32 bars = pct / 10u;
    for (vl_u32 i = 0u; i < 10u && pos + 1u < 48u; i++) {
        out[pos++] = (i < bars) ? '#' : '-';
    }
    out[pos] = '\0';
    pos = vlens_append_str(out, pos, 48u, "] ");
    if (p) {
        pos = vlens_append_u32(out, pos, 48u, (vl_u32)p->focal_mm);
        pos = vlens_append_str(out, pos, 48u, "mm ");
        pos = vlens_append_aperture(out, pos, 48u, (vl_u32)p->aperture_x10);
    }
    (void)pos;
}

#include "natv_card_bus.h"

/* =========================================================================
 * Wave 41 NATV Passive Corner Pill Helpers (<= 19 pure 7-bit ASCII chars)
 *   Formats e.g. "50MM F1.4 IBIS", "35MM F1.4 IBIS", "85MM F1.8 IBIS",
 *   "28MM F2.0 IBIS", "135MM F2.8 IBIS", "1000MM F64.0 IBIS" (<= 17 chars).
 * ========================================================================= */
static inline void vlens_format_natv_pill(char out[NATV_PILL_TEXT_CAP],
                                          const struct vlens_profile *p) {
    if (!out) return;
    out[0] = '\0';
    if (!p) return;
    vl_u32 pos = 0u;
    pos = vlens_append_u32(out, pos, NATV_PILL_TEXT_CAP, (vl_u32)p->focal_mm);
    pos = vlens_append_str(out, pos, NATV_PILL_TEXT_CAP, "MM F");
    pos = vlens_append_u32(out, pos, NATV_PILL_TEXT_CAP, (vl_u32)p->aperture_x10 / 10u);
    pos = vlens_append_str(out, pos, NATV_PILL_TEXT_CAP, ".");
    pos = vlens_append_u32(out, pos, NATV_PILL_TEXT_CAP, (vl_u32)p->aperture_x10 % 10u);
    (void)vlens_append_str(out, pos, NATV_PILL_TEXT_CAP, " IBIS");
}

static inline natv_u32 vlens_natv_publish_pill(vl_u64 appfw_base,
                                               const struct vlens_profile *p) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)appfw_base);
    if (!bus) return 0u;
    if (!p) {
        (void)natv_clear_pill(bus, NATV_SRC_VINTAGE_LENS);
        (void)natv_clear_card(bus, NATV_SRC_VINTAGE_LENS);
        return 0u;
    }
    char text[NATV_PILL_TEXT_CAP];
    vlens_format_natv_pill(text, p);
    if (text[0] == '\0') return 0u;
    return natv_publish_pill(bus, NATV_SRC_VINTAGE_LENS, NATV_ACCENT_CYAN,
                             NATV_PF_SHOW_REC, 0u, 0u, text);
}

static inline void vlens_natv_clear_all(vl_u64 appfw_base) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)appfw_base);
    if (!bus) return;
    (void)natv_clear_pill(bus, NATV_SRC_VINTAGE_LENS);
    (void)natv_clear_card(bus, NATV_SRC_VINTAGE_LENS);
}

#endif /* WAVE36_VINTAGE_LENS_CORE_H */
