/*
 * wave24_frontier_peer.h — Shared Lock-Free RAM-Only Peer ABI for Wave 24..31 Cinema Suite
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Zero new appFw.so RX caves, Zero NVRAM writes, 100% backward-compatible with Wave 15..30 ABIs:
 *   1. Hyperfocal Servo Lock + Live Near/Far DoF (`focus_rack_c2_v1` -> `xpan_stills_c2_v1`):
 *        Fixed offset W24_HYPF_PEER_OFF (0x0300) inside focus_rack's 4 KB RW data page.
 *   2. Live Auto-ETTR Clip-Margin Assistant (`scope_osd_c2_v1` -> `xpan_stills_c2_v1`):
 *        Fixed offset W24_ETTR_PEER_OFF (0x17F000) inside scope_osd's 1.5 MB RW state_mem.
 *   3. Digital TC Slate + Optical Clapboard Card (`digital_slate_c2_v1` -> `xpan_stills_c2_v1`):
 *        Lock-free leaf+0xa8 discovery on dead donor leaf 0x05AE6598 (didx=0x0A7, magic 'SLAT')
 *        exposing a direct OffBitmap optical clapboard card render callback at hdr.e_hook (+0x34).
 *   4. Astro & Macro Lab (`astro_macro_lab_c2_v1`, leaf 0x05AE7018, magic 'ASTR', hdr.e_hook +0x34).
 *   5. Live Film FX (`film_fx_live_c2_v1`, leaf 0x05ADDAD8, magic 'FFXL', hdr.e_hook +0x34).
 *   6. Continuity Ghost / Spot IRE (`ghost_overlay_c2_v1`, leaf 0x05AB8C10, magic 'GHST', hdr.e_hook +0x34).
 *   7. Pro Audio Lab (`pro_audio_lab_c2_v1`, leaf 0x05AAEA10, magic 'AUDL', hdr.e_hook +0x34).
 *   8. Cinema Vitals (`cinema_vitals_c2_v1`, leaf 0x05AAE590, magic 'VITL', hdr.e_hook +0x34).
 *   9. Cine FIZ Cue (`cine_fiz_cue_c2_v1`, leaf 0x05AA76F0, magic 'FIZC', hdr.e_hook +0x34).
 */
#ifndef WAVE24_FRONTIER_PEER_H
#define WAVE24_FRONTIER_PEER_H

/* -------------------------------------------------------------------------
 * 1. Hyperfocal Servo Lock & Live DoF Peer Contract (focus_rack -> xpan_stills)
 * ------------------------------------------------------------------------- */
#define W24_HYPF_MAGIC          0x46505948u /* 'HYPF' */
#define W24_HYPF_VERSION        1u
#define W24_HYPF_PEER_OFF       0x0300UL    /* Strictly past focus_data base fields, inside 4 KB page */
#define W24_DIST_INF_MM         0x7FFFFFFFu

#define W24_COC_FF_UM           29u         /* 0.029 mm Full-Frame Circle of Confusion */
#define W24_COC_APSC_UM         19u         /* 0.019 mm APS-C / Super35 Circle of Confusion */

#define W24_HYP_ERR_OK          0u
#define W24_HYP_ERR_NO_OPTICS   1u
#define W24_HYP_ERR_UNENCODED   2u
#define W24_HYP_ERR_RING_TOUCH  3u
#define W24_HYP_ERR_TIMEOUT     4u
#define W24_HYP_ERR_MF_FAIL     5u
#define W24_HYP_ERR_LENS_SWAP   6u

struct w24_hyp_peer {
    unsigned int   magic;           /* +0x00: W24_HYPF_MAGIC ('HYPF') */
    unsigned int   version;         /* +0x04: W24_HYPF_VERSION (1) */
    unsigned int   seq;             /* +0x08: monotonic counter bumped on every update/lock/unlock */
    unsigned int   locked;          /* +0x0c: 1 = Hyperfocal Servo Locked (volatile MF engaged) */
    unsigned int   hyperfocal_mm;   /* +0x10: exact thin-lens H = round(f^2/(N*CoC)) + f (mm) */
    unsigned int   near_mm;         /* +0x14: live near sharp distance (mm) */
    unsigned int   far_mm;          /* +0x18: live far sharp distance (mm; W24_DIST_INF_MM = INF) */
    unsigned int   focus_dist_mm;   /* +0x1c: live physical lens focus distance (mm) */
    unsigned int   focal_mm;        /* +0x20: normalized focal length (mm) */
    unsigned short aperture_x10;    /* +0x24: normalized f-number * 10 (e.g. 28 = f/2.8) */
    unsigned short coc_um;          /* +0x26: active CoC in um (29 FF / 19 APS-C) */
    unsigned int   orig_focus_mode; /* +0x28: saved Sony focus mode enum before volatile MF lock */
    unsigned int   snap_ok;         /* +0x2c: successful hyperfocal servo locks */
    unsigned int   snap_abort;      /* +0x30: aborted hyperfocal attempts */
    unsigned int   last_err;        /* +0x34: W24_HYP_ERR_* */
    unsigned int   lim_active;      /* +0x38: Wave 25: 1 = Universal Software AF Focus Range Limiter [A..B] armed */
    unsigned short lim_lo_dm;       /* +0x3c: Wave 25: near limit distance in decimeters (12 = 1.2M, 0=unencoded, 0xFFFF=INF) */
    unsigned short lim_hi_dm;       /* +0x3e: Wave 25: far limit distance in decimeters (38 = 3.8M, 0=unencoded, 0xFFFF=INF) */
};

_Static_assert(sizeof(struct w24_hyp_peer) == 0x40u, "w24_hyp_peer must be 64 bytes");

/* -------------------------------------------------------------------------
 * 2. Live Auto-ETTR Peer Contract (scope_osd -> xpan_stills)
 * ------------------------------------------------------------------------- */
#define W24_ETTR_MAGIC          0x52545445u /* 'ETTR' */
#define W24_ETTR_VERSION        1u
#define W24_ETTR_PEER_OFF       0x17F000UL  /* Last 4 KB of scope_osd's 1.5 MB state_mem (0x180000) */

#define W24_ETTR_CURVE_709      0u
#define W24_ETTR_CURVE_SLOG3    1u
#define W24_ETTR_CURVE_HLG      2u

#define W24_ETTR_SRC_NONE       0u
#define W24_ETTR_SRC_HWHIST     1u          /* Zero-DMA HW luma histogram appFw+0x7e8a3c0 (128 x u16) */
#define W24_ETTR_SRC_PRCL1      2u          /* PRC L1/L0 per-channel R/G/B/Y 99.5th-pct fallback */

struct w24_ettr_peer {
    unsigned int magic;             /* +0x00: W24_ETTR_MAGIC ('ETTR') */
    unsigned int version;           /* +0x04: W24_ETTR_VERSION (1) */
    unsigned int seq;               /* +0x08: monotonic counter bumped on every sample / snap */
    unsigned int active;            /* +0x0c: 1 = live ETTR badge armed & valid */
    int          headroom_ev_x10;   /* +0x10: signed tenths of EV (+17 = +1.7EV, -3 = -0.3EV CLIP) */
    unsigned int clip_pct_x10;      /* +0x14: clipped highlight % * 10 */
    unsigned int peak_code;         /* +0x18: 99.5th-pct 8-bit code (0..255) */
    unsigned int peak_ch;           /* +0x1c: 0=Y, 1=R, 2=G, 3=B */
    unsigned int curve_kind;        /* +0x20: W24_ETTR_CURVE_* */
    unsigned int src_kind;          /* +0x24: W24_ETTR_SRC_* */
    unsigned int snap_ok;           /* +0x28: successful volatile Auto-ETTR snaps */
    unsigned int snap_fail;         /* +0x2c: skipped/rejected snaps (e.g. mid-REC) */
    int          last_delta_3rds;   /* +0x30: last applied 1/3-EV shift (-9..+9) */
    unsigned int last_snap_pid;     /* +0x34: 0x4048 (EV), 0x401c (Shutter), 0x4029 (ISO) */
    unsigned int pad[2];            /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct w24_ettr_peer) == 0x40u, "w24_ettr_peer must be 64 bytes");

/* -------------------------------------------------------------------------
 * Common 6-arg OffBitmap Peer Compositor Hook ABI (0 B new RX caves!)
 * ------------------------------------------------------------------------- */
typedef unsigned int (*peer_offbmp_render_fn_t)(
    void *dst_virt, unsigned int bmp_w, unsigned int bmp_h,
    unsigned int rowpx, unsigned int fmt, unsigned int sm);

/* -------------------------------------------------------------------------
 * 3. Digital TC Slate Peer Render Contract (digital_slate -> xpan_stills)
 * ------------------------------------------------------------------------- */
#define PEER_SLATE_LEAF_VA      0x05AE6598UL /* Untouched Ver. 2.01 en9==0 dead donor leaf (didx=0x0A7) */
#define PEER_SLATE_MAGIC        0x54414C53u  /* 'SLAT' */
#define PEER_SLATE_VERSION      1u
typedef peer_offbmp_render_fn_t slate_render_fn_t;

/* -------------------------------------------------------------------------
 * 4. Astro & Macro Lab Peer Render Contract (astro_macro_lab -> xpan_stills)
 * ------------------------------------------------------------------------- */
#define PEER_ASTRO_LEAF_VA      0x05AE7018UL /* Verified Ver. 2.01 en9==0 dead donor leaf (didx=0x0057, grp=87, sid=0x0544) */
#define PEER_ASTRO_MAGIC        0x52545341u  /* 'ASTR' */
#define PEER_ASTRO_VERSION      1u
typedef peer_offbmp_render_fn_t astro_render_fn_t;

/* -------------------------------------------------------------------------
 * 5. Live Film FX Peer Render Contract (film_fx_live -> xpan_stills)
 * ------------------------------------------------------------------------- */
#define PEER_FFX_LEAF_VA        0x05ADDAD8UL /* Verified Ver. 2.01 en9==0 dead donor leaf (didx=0x0110, grp=271, sid=0x05C3) */
#define PEER_FFX_MAGIC          0x4C584646u  /* 'FFXL' */
#define PEER_FFX_VERSION        1u
typedef peer_offbmp_render_fn_t ffx_render_fn_t;

/* -------------------------------------------------------------------------
 * 6. Continuity Ghost / Onion-Skin & Spot IRE Peer Contract (ghost_overlay -> xpan_stills)
 * ------------------------------------------------------------------------- */
#define PEER_GHOST_LEAF_VA      0x05AB8C10UL /* Verified Ver. 2.01 en9==0 dead donor leaf (didx=0x02A5, grp=665, sid=0x06FF) */
#define PEER_GHOST_MAGIC        0x54534847u  /* 'GHST' */
#define PEER_GHOST_VERSION      1u
typedef peer_offbmp_render_fn_t ghost_render_fn_t;

/* -------------------------------------------------------------------------
 * 7. Pro Audio Lab & SMPTE LTC Peer Contract (pro_audio_lab -> xpan_stills)
 * ------------------------------------------------------------------------- */
#define PEER_AUDIO_LEAF_VA      0x05AAEA10UL /* Verified Ver. 2.01 en9==0 dead donor leaf (didx=0x03B4, grp=935, sid=0x379E) */
#define PEER_AUDIO_MAGIC        0x4C445541u  /* 'AUDL' */
#define PEER_AUDIO_VERSION      1u
typedef peer_offbmp_render_fn_t audio_render_fn_t;

/* -------------------------------------------------------------------------
 * 8. Cinema Vitals & Thermal Shield Peer Contract (cinema_vitals -> xpan_stills)
 * ------------------------------------------------------------------------- */
#define PEER_VITALS_LEAF_VA     0x05AAE590UL /* Verified Ver. 2.01 en9==0 dead donor leaf (didx=0x03B7, grp=938, sid=0x379C) */
#define PEER_VITALS_MAGIC       0x4C544956u  /* 'VITL' */
#define PEER_VITALS_VERSION     1u
typedef peer_offbmp_render_fn_t vitals_render_fn_t;

/* -------------------------------------------------------------------------
 * 9. Cine FIZ Keyframe Cue Sequencer Peer Contract (cine_fiz_cue -> xpan_stills)
 * ------------------------------------------------------------------------- */
#define PEER_FIZ_LEAF_VA        0x05AA76F0UL /* Verified Ver. 2.01 en9==0 dead donor leaf (didx=0x03B5) */
#define PEER_FIZ_MAGIC          0x435A4946u  /* 'FIZC' */
#define PEER_FIZ_VERSION        1u
typedef peer_offbmp_render_fn_t fiz_render_fn_t;

/* -------------------------------------------------------------------------
 * 10. Ultra HDR ISO 21496-1 Gain Map Peer Contract (ultra_hdr -> xpan_stills)
 * ------------------------------------------------------------------------- */
#define PEER_UHDR_LEAF_VA       0x05A12048UL /* Verified Ver. 2.01 en9==0 dead donor leaf (didx=0x0175, grp=370) */
#define PEER_UHDR_MAGIC         0x52444855u  /* 'UHDR' */
#define PEER_UHDR_VERSION       1u
typedef peer_offbmp_render_fn_t uhdr_render_fn_t;

/* -------------------------------------------------------------------------
 * 11. Handheld IBIS Stability Assist Peer Contract (ibis_assist -> xpan_stills)
 * ------------------------------------------------------------------------- */
#define PEER_IBIS_LEAF_VA       0x05AB8B50UL /* Verified Ver. 2.01 en9==0 dead donor leaf (didx=0x02A6, grp=666) */
#define PEER_IBIS_MAGIC         0x53494249u  /* 'IBIS' */
#define PEER_IBIS_VERSION       1u
typedef peer_offbmp_render_fn_t ibis_render_fn_t;

/* -------------------------------------------------------------------------
 * 12. Menu Icons & Daily UX Craft Peer Contract (menu_icons_ux -> xpan_stills)
 * ------------------------------------------------------------------------- */
#define PEER_UXER_LEAF_VA       0x05A98018UL /* Verified Ver. 2.01 en9==0 dead donor leaf (didx=0x0171, grp=366) */
#define PEER_UXER_MAGIC         0x52455855u  /* 'UXER' */
#define PEER_UXER_VERSION       1u
typedef peer_offbmp_render_fn_t uxer_render_fn_t;

/* -------------------------------------------------------------------------
 * 13. Opt-In Camera Arcade Peer Contract (arcade_optin -> xpan_stills, --arcade)
 * ------------------------------------------------------------------------- */
#define PEER_ARCADE_LEAF_VA     0x05A980D8UL /* Verified Ver. 2.01 en9==0 dead donor leaf (didx=0x0172, grp=367) */
#define PEER_ARCADE_MAGIC       0x44435241u  /* 'ARCD' */
#define PEER_ARCADE_VERSION     1u
typedef peer_offbmp_render_fn_t arcade_render_fn_t;

#endif /* WAVE24_FRONTIER_PEER_H */
