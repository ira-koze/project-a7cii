/*
 * xpan_stills_block.c — XPAN 65:24 & 2.35:1 Cinema/Pano Crop Stills Switcher, Live EVF/LCD Framing Mask
 *                       & 60 fps Cinema OSD Toast Banner Engine
 *                       (xpan_stills_c2_v1, Level 37 anonymous mmap PIC AArch64 runtime block)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 * Companion cold-boot CP hook: xpan_cp_c2_v1 (Levels 16/17 cpapp-b.bin GetStillImageSize 16px-MCU cave)
 *
 * Menu Placement:
 *   MENU > Shooting > Image Quality/Rec > Pano Crop
 *   Mounted on dead (en9=0) donor leaf 0x5a31d60 (lid=212, didx/grp=211=0x0d3, sid=0x05ab,
 *   stock main_menu_screen=0x02e1 ENTER-to-commit, +0x24 -> 0x00d4, Stills-visible/Movie-hidden).
 *
 * 3 Exclusive Angle Donor Rows (from pre-allocated 1531..1534, keeping 1534 @ 0x599dec8 spare):
 *   0 (alias 1531 @ 0x599dca0) : "Off"        — 100% stock 3:2 / 16:9 Stills & preview tables, 0 OSD bars
 *   1 (alias 1532 @ 0x599dd58) : "65:24 XPAN" — True 16px-MCU 65:24 capture (FF: 7008x2592 / 4608x1696 / 3504x1296;
 *                                               APS-C: 4608x1696 / 3072x1136 / 2304x848) + panoramic screenNail
 *                                               (1920x704 / 1616x592) + live EVF/LCD cinema letterbox bars
 *   2 (alias 1533 @ 0x599de10) : "2.35:1"     — True 16px-MCU 2.35:1 capture (FF: 7008x2976 / 4608x1968 / 3504x1488;
 *                                               APS-C: 4608x1968 / 3072x1312 / 2304x976) + panoramic screenNail
 *                                               (1920x816 / 1616x688) + live EVF/LCD cinema letterbox bars
 *
 * Wave 11 Live-Hardware Fixes & 60 fps Cinema OSD Toast Engine:
 *   - PrepareSwap fix (libObj + 0x174e50 -> 0x1133e4): passes x20 (gfxeng + 0xb0), NOT x20_40 (gfxeng + 0xf0),
 *     ensuring [gfxeng + 0xe8]->PrepareSwap executes hardware display flip & advances x20_40 dirty-ring index.
 *   - True full-screen OffBitmap invalidation via libObj + 0x12e478(gfxeng + 0xf0) across both double-buffers.
 *   - Top-most ScreenManager z-order resolution (matching appFw + 0x1e4bd4c across sm + 0x2e8..0x350) so Group 1
 *     modal/caution dialogs and Group 0 sub-overlays (Main Menu 0x02e1, Fn Menu 0x00c4..0x00d1) always suppress OSD.
 *   - 60 fps Cinema OSD Toast Engine directly inside xpan_hook_draw_fb (Stills & Movie LiveView, 0 extra hooks,
 *     0 DMA, 0 NVRAM): 1.5s first-LiveView suite boot pill + 1.8s live Film Stock / Creative Look / Open Gate /
 *     CinemaScope / Pano Crop / Anamorphic De-Squeeze / Stills Film FX / Mode-Guard warning pills with smooth
 *     cubic ease-out slide/fade, live progress bar, straight-alpha Porter-Duff compositing, and 2-FB clean wipe.
 *
 * Safety & Coherency Invariants:
 *   - 100% RAM-Only, ZERO NVRAM writes (0 Backup_write / 0x02cfXXXX calls — immune to battery-pull bootloop).
 *   - Lock-free RAM-only xpan_get(): 0 syscalls (0 svc), 0 DMM allocations, 0 PCIe DMA transfers on UI poll.
 *   - Atomic busy serialization (__atomic_exchange_n -> ARMv8.0 Cortex-A53 ldaxr/stlxr, 0 ARMv8.1 LSE insns).
 *   - 15 x 20ms DMM unit 0x192 retry backoff (300ms max window) via SYS_nanosleep.
 *   - Mandatory post-DMA _Z20sen_control_cache_cpimj(1, addr, len) == 0 + DMA readback + transactional rollback.
 *   - ZERO self-writes to pb_block in label_make() (only patches appFw.so RELRO label slots -> Level 36/38 clean).
 *   - Freestanding PIC: 0 B .data, 0 B .bss, 0 .got, 0 .rela, 0 ADRP (compiles identically under -DHOST_TEST).
 */
#ifndef HOST_TEST
typedef unsigned long      u64;
#else
typedef unsigned long long u64;
#endif
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_t_)(void);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*ccache_t)(int dir, u64 addr, u32 size);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*gperm_finish_t)(void);
typedef u32   (*draw_fb_t)(void *gfxeng);
typedef u32   (*wake_heal_tick_fn_t)(u32 sm);
typedef u32   (*fg_render_fn_t)(
    void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
    u32 sm, u32 disp_num, u32 disp_den,
    u32 og_mode, u32 dsq_idx, u32 xpan_mode, u32 fc_active);

struct xpan_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[12]; };
struct hud_label_slot  { u32 va_a, va_b, exp_a, exp_b; char text[16]; };

#include "ux_toast_bus.h"
#include "wave24_frontier_peer.h"
#include "xpan_stills_pool.h"
#include "xpan_custom_crop.h"
#include "fsys_sd_common.h"

/* =========================================================================
 * Wave 38 Leica M11 Automatic Upright Perspective Math & XMP Sidecar Helpers
 * (Pure integer C11, ZERO FP, ZERO R_AARCH64_ABS64, 0 ABI shift on struct data!)
 * ========================================================================= */

void xpan_normalize_raw_telem(u32 raw_focal_x10, u16 raw_fno_x100,
                              u32 raw_cine_num, u32 raw_cine_den,
                              u32 *out_focal_mm, u16 *out_fno_x10);

/* Normalize Ver. 2.01 appFw.so IMU PRM 0x0F92 roll ([0..359] whole deg), PRM 0x0F93 pitch (signed whole deg),
 * PRM 0x02D1 IMU invalid flag (0=valid), and CHP_OFF_FOCAL_MM (0.1 mm units -> mm, + APS-C 1.5x). */
__attribute__((noinline))
static int xpan_normalize_imu_and_focal(int raw_pitch_deg, int raw_roll_deg, u32 imu_inv,
                                        u32 raw_focal_x10, u32 apsc_mode,
                                        int *out_pitch_d10, int *out_roll_d10, u32 *out_f35) {
    if (imu_inv != 0u) return 0;
    if (raw_pitch_deg < -180 || raw_pitch_deg > 180 ||
        raw_roll_deg  < -180 || raw_roll_deg  > 359) return 0;
    int r = raw_roll_deg;
    if (r > 180) r -= 360;
    u32 fm = 0u;
    xpan_normalize_raw_telem(raw_focal_x10, 0u, 0u, 0u, &fm, 0);
    u32 f35 = (fm == 0u) ? 35u : (apsc_mode ? ((fm * 3u + 1u) / 2u) : fm);
    if (out_pitch_d10) *out_pitch_d10 = raw_pitch_deg * 10;
    if (out_roll_d10)  *out_roll_d10  = r * 10;
    if (out_f35)       *out_f35       = f35;
    return 1;
}

__attribute__((noinline))
static int xpan_upright_rotate_d10(int roll_d10) {
    int r = roll_d10;
    while (r > 1800)  r -= 3600;
    while (r <= -1800) r += 3600;
    /* Fold around nearest 90 deg cardinal so portrait shots also level accurately */
    while (r > 450)  r -= 900;
    while (r < -450) r += 900;
    int rot = -r;
    if (rot > 100)  rot = 100;
    if (rot < -100) rot = -100;
    return rot;
}

/* Pure integer tan(pitch) -> Lightroom crs:PerspectiveVertical in [-100..+100].
 * Positive pitch (tilting UP at buildings) produces negative Vertical correction;
 * wider focal lengths receive proportionally stronger correction than telephotos. */
__attribute__((noinline))
static int xpan_upright_vertical(int pitch_d10, u32 focal_35mm) {
    int p = pitch_d10;
    if (p > 450)  p = 450;
    if (p < -450) p = -450;
    long long x  = ((long long)p * 7149LL) / 1000LL; /* radians in Q12 (4096 * pi / 1800) */
    long long x2 = (x * x) >> 12;
    long long x3 = (x2 * x) >> 12;
    long long x5 = (x3 * x2) >> 12;
    long long tan_q12 = x + (x3 / 3LL) + ((2LL * x5) / 15LL);
    u32 f35 = (focal_35mm == 0u) ? 35u : ((focal_35mm < 12u) ? 12u : ((focal_35mm > 200u) ? 200u : focal_35mm));
    long long num = -tan_q12 * 3600LL;
    long long den = (long long)f35 * 4096LL;
    long long v = (num >= 0LL) ? ((num + (den >> 1)) / den) : -(((-num) + (den >> 1)) / den);
    if (v > 100LL)  v = 100LL;
    if (v < -100LL) v = -100LL;
    return (int)v;
}

__attribute__((noinline))
static u32 xpan_xmp_put_i32(char *dst, u32 pos, u32 cap, int v) {
    u32 mag;
    if (v < 0) {
        if (pos + 1u < cap) dst[pos++] = '-';
        mag = (u32)(-(long long)v);
    } else {
        mag = (u32)v;
    }
    return xpan_xmp_put_u32(dst, pos, cap, mag);
}

__attribute__((noinline))
static u32 xpan_xmp_put_deg10(char *dst, u32 pos, u32 cap, int d10) {
    u32 mag;
    if (d10 < 0) {
        if (pos + 1u < cap) dst[pos++] = '-';
        mag = (u32)(-(long long)d10);
    } else {
        mag = (u32)d10;
    }
    pos = xpan_xmp_put_u32(dst, pos, cap, mag / 10u);
    if (pos + 2u < cap) {
        dst[pos++] = '.';
        dst[pos++] = (char)('0' + (mag % 10u));
    }
    return pos;
}

__attribute__((noinline))
static u32 xpan_format_xmp_sidecar_upright(char *out, u32 cap, u32 crop_idx, const char *film_roll_tag,
                                           int pitch_d10, int roll_d10, u32 focal_35mm, int has_imu) {
    if (!out || cap < 1024u || crop_idx >= XPAN_CROP_COUNT || (crop_idx == 0u && !has_imu)) return 0u;
    const struct xpan_crop_spec *sp = &XPAN_CROP_SPECS[crop_idx];
    const char *roll = (film_roll_tag && film_roll_tag[0] != '\0') ? film_roll_tag : "SONY STOCK";

    char meta[56];
    u32 mp = xpan_xmp_put(meta, 0u, sizeof(meta), "Crop=", 0);
    mp = xpan_xmp_put(meta, mp, sizeof(meta), sp->name, 1);
    mp = xpan_xmp_put(meta, mp, sizeof(meta), "; FilmRoll=", 0);
    mp = xpan_xmp_put(meta, mp, sizeof(meta), roll, 1);
    meta[mp] = '\0';

    u32 p = xpan_xmp_put(out, 0u, cap,
        "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
        "<rdf:Description rdf:about=\"\" xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\" "
        "xmlns:exif=\"http://ns.adobe.com/exif/1.0/\" xmlns:tiff=\"http://ns.adobe.com/tiff/1.0/\" "
        "xmlns:aux=\"http://ns.adobe.com/exif/1.0/aux/\" "
        "crs:Version=\"15.0\" crs:HasSettings=\"True\"", 0);

    if (crop_idx >= 1u) {
        u32 rect[4] = { 0u, 0u, 1000000u, 1000000u };
        if (!xpan_calc_crop_xmp_rect_ppm(crop_idx, &rect[0], &rect[1], &rect[2], &rect[3])) return 0u;
        static const char k_crop_z[] =
            " crs:HasCrop=\"True\" crs:CropTop=\"\0"
            "\" crs:CropLeft=\"\0"
            "\" crs:CropBottom=\"\0"
            "\" crs:CropRight=\"\0";
        const char *ak = k_crop_z;
        for (u32 i = 0u; i < 4u; i++) {
            p = xpan_xmp_put(out, p, cap, ak, 0);
            p = xpan_xmp_put_ppm(out, p, cap, rect[i]);
            while (*ak) ak++;
            ak++;
        }
        p = xpan_xmp_put(out, p, cap, "\" crs:CropAngle=\"0\" crs:CropConstrainToWarp=\"0\"", 0);
    } else {
        p = xpan_xmp_put(out, p, cap, " crs:HasCrop=\"False\"", 0);
    }

    if (has_imu) {
        int pc = pitch_d10; if (pc > 1800) pc = 1800; else if (pc < -1800) pc = -1800;
        int rc = roll_d10;  if (rc > 1800) rc = 1800; else if (rc < -1800) rc = -1800;
        u32 f35 = (focal_35mm == 0u) ? 35u : ((focal_35mm < 4u) ? 4u : ((focal_35mm > 2000u) ? 2000u : focal_35mm));
        int vals[6] = { xpan_upright_rotate_d10(rc), xpan_upright_vertical(pc, f35), (int)f35, pc, pc, rc };
        static const char k_up_z[] =
            " crs:UprightVersion=\"151388160\" crs:UprightTransformCount=\"6\" crs:PerspectiveRotate=\"\0"
            "\" crs:PerspectiveVertical=\"\0"
            "\" crs:UprightFocalLength35mm=\"\0"
            "\" exif:CameraElevationAngle=\"\0"
            "\" aux:CameraPitchDeg=\"\0"
            "\" aux:CameraRollDeg=\"\0";
        const char *uk = k_up_z;
        for (u32 i = 0u; i < 6u; i++) {
            p = xpan_xmp_put(out, p, cap, uk, 0);
            if (i == 1u || i == 2u) p = xpan_xmp_put_i32(out, p, cap, vals[i]);
            else                    p = xpan_xmp_put_deg10(out, p, cap, vals[i]);
            while (*uk) uk++;
            uk++;
        }
        p = xpan_xmp_put(out, p, cap, "\"", 0);
    }

    p = xpan_xmp_put(out, p, cap, " tiff:ImageDescription=\"", 0);
    p = xpan_xmp_put(out, p, cap, meta, 0);
    p = xpan_xmp_put(out, p, cap, "\" exif:UserComment=\"", 0);
    p = xpan_xmp_put(out, p, cap, meta, 0);
    p = xpan_xmp_put(out, p, cap, "\"/></rdf:RDF></x:xmpmeta>\n", 0);
    out[p] = '\0';
    return p;
}

/* 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
   xpan_avail is pinned in .text.1avail at offset 0x40 so RX cave 0x1656060
   computes pb_block = *(LEAF_VA + 0xa8) - 0x40 and verifies magic == XPAN_MAGIC.
   Wave 23A: +0x38/+0x3c advertise the shared UXMB v1 toast bus at H.data + 0xDA0
   while preserving H.version == 1u and all Wave 10-21 peer ABIs! */
struct hdr {
    u32 magic, version;        /* +0x00: XPAN_MAGIC ('XPAN'), +0x04: 1 */
    u64 base;                  /* +0x08: appFw.so load base (filled by readcheck.c Level 37) */
    u64 data;                  /* +0x10: 4096 B RW data page (filled by readcheck.c Level 37) */
    u32 e_avail, e_get, e_set, e_commit, rows, nrows; /* +0x18..+0x2f */
    u32 e_cond, e_hook;        /* +0x30: e_cond, +0x34: e_hook (xpan_hook_draw_fb) */
    u32 uxmb_magic;            /* +0x38: UXMB_MAGIC ('UXMB') */
    u32 uxmb_data_off;         /* +0x3c: UXMB_DATA_OFF_DEFAULT (0x0DA0) */
};

/* Wave 21 Wake-Heal peer header.  This is deliberately distinct from the
 * xpan_stills header: the tick offset lives at +0x18 and the pinned entry is
 * block+0x40. */
struct wake_heal_hdr {
    u32 magic, version;
    u64 base, data;
    u32 tick_off, is_pal, pad[8];
};

_Static_assert(sizeof(u64) == 8u, "u64 must be 8 bytes");
_Static_assert(sizeof(struct hdr) == 0x40u, "hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct hdr, e_hook) == 0x34u, "hdr.e_hook / fg_hdr.e_render ABI offset");
_Static_assert(sizeof(struct wake_heal_hdr) == 0x40u, "wake_heal_hdr must be 64 bytes");

/*
 * First 6 u32 words match readcheck.c Level 36/37/38 summary printer verbatim:
 *   dw[0..5]:  staged, gets, commits, last, label, label_id
 * Extended Level 36 telemetry (-DPB_DATA_WORDS=18):
 *   dw[6..17]: err, last_sm, last_alias, last_target, ok_cnt, fail_cnt,
 *              dmm_retry, dmm_fail, cp_raw, mode, busy, busy_skip
 */
struct data {
    u32 staged, gets, commits, last, label, label_id;
    u32 err, last_sm, last_alias, last_target;
    u32 ok_cnt, fail_cnt, dmm_retry, dmm_fail;
    u32 cp_raw, mode, busy, busy_skip;

    /* Internal volatile OSD & HAL state (never persisted to NVRAM) */
    u32 osd_draws, osd_skips, last_wh, last_bar_h;
    u32 clear_ticks, dirty_boost, had_bars_drawn, last_drawn_mode;
    u32 wakeup_calls, offbmp_err;

    /* 60 fps Cinema OSD Toast Engine volatile state */
    u32 toast_watch_init;
    u32 toast_pending;
    u32 toast_active;
    u32 had_toast_drawn;
    u32 toast_accent;
    u32 toast_dur_ms;
    u32 toast_draws;
    u32 toast_triggers;
    u64 toast_start_ms;
    u64 synth_clock_ms;
    char toast_text[36];

    /* Watched in-process RAM snapshot (0 DMA, 0 syscalls) */
    u32 watch_xpan_mode;
    u32 watch_xpan_badmode;
    u32 watch_cl_val;
    u32 watch_og_ok;
    u32 watch_og_fail;
    u32 watch_film_ok;
    u32 watch_dsq_ok;
    u32 watch_sfx_commits;
    u32 watch_sfx_dexp;
    u32 badmode_seq;
    u32 watch_xpan_ok;
    u32 watch_xpan_cp_reload;
    u32 cp_reload_seq;
    u32 pending_alias;

    /* Wave 15 lock-free Frame Guides & Peer Toast Mailbox state */
    u32 had_fg_drawn;
    u32 fg_draws;
    u32 last_fg_key;
    u32 watch_fg_seq;
    u32 watch_w15_seq[2]; /* [0]=focus_rack ('FCRK'), [1]=mlut_ram ('MLTR') */
    u32 swipe_saved_disp; /* +0x0114: Wave 33 Swipe Clean UI volatile DISP save (bits 0..3 Stills, 4..7 Movie; exact 4B pad hole -> 0 shift!) */

    u64 libsencore_base;
    u64 libobj_base;
    u64 rec[2u * XPAN_NLABELS];

    /* Wave 15.1 Track C lock-free extensions (appended strictly AFTER rec[] -> 0 offset shift!) */
    u32 watch_film_mb_seq;
    u32 had_fcrk_hud;
    u32 fcrk_hud_draws;
    u32 last_fcrk_hud_seq;

    /* Wave 17 Native-Grade LiveView Micro-Status Pill & Scope/LiveComp watcher (appended strictly at tail!) */
    u32 watch_scope_mode;
    u32 watch_scope_commits;
    u32 had_status_pill;
    u32 status_pill_draws;
    u32 last_status_hash;

    /* Wave 18 Live Stills Film FX Monitor Previews & Onion-Skin Ghost state (appended strictly at tail!) */
    u32 had_sfx_prev;
    u32 sfx_prev_draws;
    u32 last_sfx_prev_key;

    /* Wave 19 lock-free seqlock ghost copy buffer (strictly at tail -> 0 offset shift, 0 UI stack bloat!) */
    u8  ghost_buf[64u * 48u];

    /* Wave 23A "Never Lost" UX tail (appended strictly at 0x0d98 -> 0 shift to 0x00..0x0d97!) */
    u32 hud_mode;              /* +0x0d98: 0=Active Mods (default), 1=Mods+Optics, 2=Full Pro, 3=Toasts Only, 4=Off */
    u32 hud_staged;            /* +0x0d9c: 0=none, 1..5 = staged hud_mode + 1 */
    struct ux_toast_bus ux_bus;/* +0x0da0..+0x0edf: 320 B 4-slot CAS priority toast ring bus ('UXMB' v1) */
    char active_toast_text[UXMB_TEXT_CAP]; /* +0x0ee0..+0x0f0f: 47-char Zone B consumer buffer */
    u32 active_toast_prio;     /* +0x0f10: active toast priority (0=WARN, 1=ACTION, 2=INFO) */
    u32 crop_ratio;            /* +0x0f14: Wave 35 active Custom Crop ratio (0..9) */
    u64 xmp_ext_ptr;           /* +0x0f18: Wave 35 anon-mmap XMP/Fsys ext page (0-shift!) */
    u32 had_telem_pro;         /* +0x0f20: Zone D3 Focus Tape drawn flag */
    u32 telem_pro_draws;       /* +0x0f24: Zone D3 draw counter */
    u32 last_telem_pro_hash;   /* +0x0f28: Zone D3 dirty hash */
    u32 hud_commits;           /* +0x0f2c: Cinema HUD commit counter */
    u64 rec_hud[2u * HUD_NLABELS]; /* +0x0f30..+0x0f8f: Cinema HUD leaf + 5 row mktext records (96 B) */

    /* Wave 24 Frontier Cinema HUD tail (strictly at +0x0f90 -> 4008 B <= 4096 B, 0 shift to 0x00..0x0f8f!) */
    u32 watch_proxy_warn;      /* +0x0f90: edge-trigger latch for Proxy-ON 120p/2CORE warning toast */
    u32 proxy_pill_on;         /* +0x0f94: 1 while Zone A amber PRX! pill is active */
    u32 had_slate_card;        /* +0x0f98: 1 if Digital TC Slate 1-frame optical card was drawn */
    u32 slate_draws;           /* +0x0f9c: optical clapboard card frame counter */
    u32 last_hyp_seq;          /* +0x0fa0: last observed focus_rack w24_hyp_peer.seq */
    u32 last_ettr_seq;         /* +0x0fa4: last observed scope_osd w24_ettr_peer.seq */

    /* Wave 25 Astro & Macro Lab OffBitmap peer hook tail (+0x0fa8 -> 4016 B <= 4096 B, 0 shift!) */
    u32 had_astro_hud;         /* +0x0fa8: 1 if Astro & Macro Lab 650nm Star HFR/Stack HUD was drawn */
    u32 astro_draws;           /* +0x0fac: Astro & Macro Lab peer HUD draw counter */

    /* Wave 26 Live Film FX OffBitmap peer hook tail (+0x0fb0 -> 4024 B <= 4096 B, 0 shift!) */
    u32 had_ffx_hud;           /* +0x0fb0: 1 if Live Film FX Halation/35mm Grain overlay was drawn */
    u32 ffx_draws;             /* +0x0fb4: Live Film FX peer OffBitmap composite counter */

    /* Wave 30 Continuity Ghost / Onion-Skin & Spot IRE peer hook tail (+0x0fb8 -> 4032 B <= 4096 B, 0 shift!) */
    u32 had_ghost_hud;         /* +0x0fb8: 1 if Continuity Ghost / Spot IRE overlay was drawn */
    u32 ghost_draws;           /* +0x0fbc: Continuity Ghost / Spot IRE peer OffBitmap composite counter */

    /* Wave 31 Cinema Feel & Peer Compositor Dispatch tail (+0x0fc0 -> 4072 B <= 4096 B, 0 shift!) */
    u32 had_audio_hud;         /* +0x0fc0: 1 if Pro Audio Lab ('AUDL') HUD/Scope was drawn */
    u32 audio_draws;           /* +0x0fc4: Pro Audio Lab OffBitmap composite counter */
    u32 had_vitals_hud;        /* +0x0fc8: 1 if Cinema Vitals ('VITL') HUD/Level was drawn */
    u32 vitals_draws;          /* +0x0fcc: Cinema Vitals OffBitmap composite counter */
    u32 had_fiz_hud;           /* +0x0fd0: 1 if Cine FIZ Cue ('FIZC') Track HUD was drawn */
    u32 fiz_draws;             /* +0x0fd4: Cine FIZ Cue OffBitmap composite counter */
    u32 had_rec_tally;         /* +0x0fd8: 1 if 3px ARRI Crimson REC Tally Frame was drawn */
    u32 rec_tally_draws;       /* +0x0fdc: REC Tally Frame draw counter */
    u32 toast_rec_suppressed;  /* +0x0fe0: count of UX_PRIO_INFO toasts suppressed during REC */
    /* Wave 32.3 Smart Progressive Horizontal Touch-Swipe Clean UI ABI (+0x0fe4..+0x0fef, 0 offset shift!) */
    u32 swipe_clean_mute;      /* +0x0fe4: 0=normal, 1=Swipe Clean View active (written by swipe_clean_ui_cave.S) */
    u32 swipe_has_overlays;    /* +0x0fe8: 1 if muteable Cinema Lab overlays are active in LiveView */
    u32 swipe_events;          /* +0x0fec: monotonic count of progressive horizontal swipe transitions */
    /* Wave 33 OffBitmap Peer Compositor tail (+0x0ff0..+0x0fff, exact 4096 B page, 0 shift to 0x00..0x0fef!) */
    u8  had_uhdr_hud;          /* +0x0ff0: 1 if Ultra HDR ('UHDR') badge was drawn */
    u8  had_ibis_hud;          /* +0x0ff1: 1 if IBIS Assist ('IBIS') gauge/zoom pill was drawn */
    u8  had_uxer_hud;          /* +0x0ff2: 1 if Menu Icons & UX ('UXER') Film Badge / Dual H+L was drawn */
    u8  had_arcade_hud;        /* +0x0ff3: 1 if Camera Arcade ('ARCD') frame was drawn */
    u16 uhdr_draws;            /* +0x0ff4 */
    u16 ibis_draws;            /* +0x0ff6 */
    u16 uxer_draws;            /* +0x0ff8 */
    u16 arcade_draws;          /* +0x0ffa */
    u32 w33_peer_draws;        /* +0x0ffc: monotonic 32-bit total across all 4 Wave 33 peers */
};

_Static_assert(__builtin_offsetof(struct data, staged)          == 0x00u, "dw[0] staged");
_Static_assert(__builtin_offsetof(struct data, gets)            == 0x04u, "dw[1] gets");
_Static_assert(__builtin_offsetof(struct data, commits)         == 0x08u, "dw[2] commits");
_Static_assert(__builtin_offsetof(struct data, last)            == 0x0cu, "dw[3] last");
_Static_assert(__builtin_offsetof(struct data, label)           == 0x10u, "dw[4] label");
_Static_assert(__builtin_offsetof(struct data, label_id)        == 0x14u, "dw[5] label_id");
_Static_assert(__builtin_offsetof(struct data, err)             == 0x18u, "dw[6] err");
_Static_assert(__builtin_offsetof(struct data, last_sm)         == 0x1cu, "dw[7] last_sm");
_Static_assert(__builtin_offsetof(struct data, last_alias)      == 0x20u, "dw[8] last_alias");
_Static_assert(__builtin_offsetof(struct data, last_target)     == 0x24u, "dw[9] last_target");
_Static_assert(__builtin_offsetof(struct data, ok_cnt)          == 0x28u, "dw[10] ok_cnt");
_Static_assert(__builtin_offsetof(struct data, fail_cnt)        == 0x2cu, "dw[11] fail_cnt");
_Static_assert(__builtin_offsetof(struct data, dmm_retry)       == 0x30u, "dw[12] dmm_retry");
_Static_assert(__builtin_offsetof(struct data, dmm_fail)        == 0x34u, "dw[13] dmm_fail");
_Static_assert(__builtin_offsetof(struct data, cp_raw)          == 0x38u, "dw[14] cp_raw");
_Static_assert(__builtin_offsetof(struct data, mode)            == 0x3cu, "dw[15] mode");
_Static_assert(__builtin_offsetof(struct data, busy)            == 0x40u, "dw[16] busy");
_Static_assert(__builtin_offsetof(struct data, busy_skip)       == 0x44u, "dw[17] busy_skip");
_Static_assert(__builtin_offsetof(struct data, toast_watch_init) == 0x70u, "film_recipes ABI: toast_watch_init");
_Static_assert(__builtin_offsetof(struct data, toast_text)       == 0xa0u, "film_recipes ABI: toast_text");
_Static_assert(__builtin_offsetof(struct data, watch_xpan_mode)  == 0xc4u, "film_recipes ABI: watch_xpan_mode");
_Static_assert(__builtin_offsetof(struct data, watch_film_ok)    == 0xd8u, "film_recipes ABI: watch_film_ok");
_Static_assert(__builtin_offsetof(struct data, watch_xpan_ok)    == 0xecu, "film_recipes ABI: watch_xpan_ok");
_Static_assert(__builtin_offsetof(struct data, hud_mode)         == 0xd98u, "Wave 23A ABI: hud_mode @ +0xd98");
_Static_assert(__builtin_offsetof(struct data, ux_bus)           == 0xda0u, "Wave 23A ABI: ux_bus @ +0xda0");
_Static_assert(__builtin_offsetof(struct data, crop_ratio)       == 0xf14u, "Wave 35 ABI: crop_ratio @ +0xf14");
_Static_assert(__builtin_offsetof(struct data, xmp_ext_ptr)      == 0xf18u, "Wave 35 ABI: xmp_ext_ptr @ +0xf18");
_Static_assert(__builtin_offsetof(struct data, had_telem_pro)    == 0xf20u, "Wave 23A ABI: had_telem_pro @ +0xf20");
_Static_assert(__builtin_offsetof(struct data, had_ffx_hud)      == 0xfb0u, "Wave 26 ABI: had_ffx_hud @ +0xfb0");
_Static_assert(__builtin_offsetof(struct data, had_ghost_hud)    == 0xfb8u, "Wave 30 ABI: had_ghost_hud @ +0xfb8");
_Static_assert(__builtin_offsetof(struct data, had_audio_hud)    == 0xfc0u, "Wave 31 ABI: had_audio_hud @ +0xfc0");
_Static_assert(__builtin_offsetof(struct data, had_rec_tally)      == 0xfd8u, "Wave 31 ABI: had_rec_tally @ +0xfd8");
_Static_assert(__builtin_offsetof(struct data, swipe_clean_mute)   == 0xfe4u, "Wave 32.3 ABI: swipe_clean_mute @ +0xfe4");
_Static_assert(__builtin_offsetof(struct data, swipe_has_overlays) == 0xfe8u, "Wave 32.3 ABI: swipe_has_overlays @ +0xfe8");
_Static_assert(__builtin_offsetof(struct data, swipe_saved_disp)   == 0x114u, "Wave 33 ABI: swipe_saved_disp @ +0x114");
_Static_assert(__builtin_offsetof(struct data, swipe_events)       == 0xfecu, "Wave 32.3 ABI: swipe_events @ +0xfec");
_Static_assert(__builtin_offsetof(struct data, had_uhdr_hud)       == 0xff0u, "Wave 33 ABI: had_uhdr_hud @ +0xff0");
_Static_assert(__builtin_offsetof(struct data, had_ibis_hud)       == 0xff1u, "Wave 33 ABI: had_ibis_hud @ +0xff1");
_Static_assert(__builtin_offsetof(struct data, had_uxer_hud)       == 0xff2u, "Wave 33 ABI: had_uxer_hud @ +0xff2");
_Static_assert(__builtin_offsetof(struct data, had_arcade_hud)     == 0xff3u, "Wave 33 ABI: had_arcade_hud @ +0xff3");
_Static_assert(sizeof(struct data) == 0x1000u, "struct data must stay exact 4096 B page!");

#define XPAN_MODE_OFF         0u
#define XPAN_MODE_65_24       1u
#define XPAN_MODE_235_1       2u
#define XPAN_NONE             99u

#define XPAN_WORD_OFF         0x00000000u
#define XPAN_WORD_65_24       0x58500001u /* 'XP\0\1' */
#define XPAN_WORD_235_1       0x58500002u /* 'XP\0\2' */

#define XPAN_DMM_SIZE         4096u
#define XPAN_DMM_MAX_RETRIES  15u
#define XPAN_DMM_RETRY_NS     20000000L /* 20 ms -> 300 ms max DMM unit 0x192 retry window */

#define XPAN_REG_CP           0x00115800UL
#define XPAN_HOOK_LINE_CP     0x004a8380UL
#define XPAN_HOOK2_LINE_CP    0x00b0e080UL
#define XPAN_CAVE_LINE_CP     0x00c2fe80UL
#define XPAN_CAVE_OFF_IN_LINE 0x20u      /* cave starts at 0x00c2fea0 (leaves 0x00c2fe90..9f 0 for evffill guard) */
#define XPAN_PREV_LINE_CP     0x00f05a80UL
#define XPAN_PREV_BYTES       192u       /* 3 x 64B cache lines: 0x00f05a80..0x00f05b3f (covers 0x00f05aac..0x00f05b3b) */
#define XPAN_CP_LO            0x00108000UL
#define XPAN_CP_HI            0x10000000UL
#define XPAN_DRAM_LO          0x400000000ULL
#define XPAN_DRAM_HI          0x500000000ULL

/* Verified Ver. 2.01 LiveView active screen IDs (0x51f5250 name table + 0x51f7810 ScreenTable):
 *   LCD (3:2 physical panel): sids {0,2,3,5,9,11,12,14,23} (0x00805A2D) + 225 (scr7199_0001)
 *   EVF (4:3 physical panel): sids {1,4,10,13,24}          (0x01002412) + 226 (scr7199_0001_evf)
 *   Excludes Focus Magnifier (15..20), Menus (0x2e1, 0xd4), Fn (0xc4..0xd1), Dialogs (group=1), Big6 (6), Playback. */
#define XPAN_LCD_SID_MASK     0x00805A2Du
#define XPAN_EVF_SID_MASK     0x01002412u
#define LIBOBJ_BMP_MAGIC      0x00ABCDEFu

#define XPAN_RGBA4444_BLACK     0x000Fu
#define XPAN_RGBA4444_GUIDE     0x666Fu
#define XPAN_RGBA4444_TALLY     0xF22Fu
#define XPAN_RGBA4444_SURROUND  0x0007u     /* Wave 54 GFX100RF ~50% translucent OVF outer scrim */
#define XPAN_RGBA4444_OVF_GUIDE 0xFFFEu     /* Wave 54 crisp bright white OVF crop hairline */
#define XPAN_ABGR8888_BLACK     0xFF000000u
#define XPAN_ABGR8888_GUIDE     0xFF606060u
#define XPAN_ABGR8888_TALLY     0xFF2222FFu
#define XPAN_ABGR8888_SURROUND  0x78000000u /* Wave 54 GFX100RF ~50% translucent OVF outer scrim */
#define XPAN_ABGR8888_OVF_GUIDE 0xF0FFFFFFu /* Wave 54 crisp bright white OVF crop hairline */

/* Cinema OSD Toast timing & accent palette (aligned 1:1 with ux_toast_bus.h) */
#define XPAN_TOAST_BOOT_MS    1500u
#define XPAN_TOAST_EVENT_MS   1500u
#define XPAN_TOAST_WARN_MS    3000u
#define XPAN_TOAST_IN_MS      150u
#define XPAN_TOAST_OUT_MS     200u

#define XPAN_ACCENT_GOLD      0u /* Boot, Kodak/Recipes, Armed/Step prompts, Wake-Heal Pending */
#define XPAN_ACCENT_TEAL      1u /* Fuji/EL Zone, Success/Restored (Wake-Heal OK!) */
#define XPAN_ACCENT_CYAN      2u /* Sensor / Aspect / Open Gate / FF60 / Anamorphic / Pixel Shift / Scopes */
#define XPAN_ACCENT_WARN      3u /* Mode-guard, thermal/battery & CP-reload warnings */
#define XPAN_ACCENT_SLATE     4u /* Neutral "OFF / Stock Restored" confirmations */

/* Wave 23A Cinema HUD Menu Modes (donor leaf 0x05ab8790, rows 2689..2693) */
#define XPAN_HUD_ACTIVE_MODS  0u /* Default: 0 px when all mods OFF; Zone A active-mods pill + Zone B toasts */
#define XPAN_HUD_MODS_OPTICS  1u /* Zone A pill + live optics/thermal/battery suffix */
#define XPAN_HUD_FULL_PRO     2u /* Zone A pill + Zone B toasts + Zone D3 ARRI DoF & Focus Tape */
#define XPAN_HUD_TOASTS_ONLY  3u /* Zone B toasts only (no ambient Zone A/D3) */
#define XPAN_HUD_OFF          4u /* Pure Stock Sony UI (P0 safety warnings & active rack pulls only) */
#define XPAN_HUD_NSTATES      5u

#define XPAN_PEER_OG          0u
#define XPAN_PEER_FILM        1u
#define XPAN_PEER_DSQ         2u
#define XPAN_PEER_SFX         3u
#define PEER_OG_ERR_CP_RELOADED 19u

/* Wave 15 lock-free peer discovery (0 B new appFw RX cave!) */
#define PEER_FG_LEAF_VA       0x5A59068UL
#define PEER_FG_MAGIC         0x44474D46u /* 'FMGD' */
#define PEER_SCOPE_LEAF_VA    0x5A196D0UL
#define PEER_SCOPE_MAGIC      0x504F4353u /* 'SCOP' */
#define PEER_FCRK_LEAF_VA     0x5A7F400UL
#define PEER_FCRK_MAGIC       0x4B524346u /* 'FCRK' */
#define PEER_MLTR_LEAF_VA     0x59ECA18UL
#define PEER_MLTR_MAGIC       0x52544C4Du /* 'MLTR' */
#define PEER_FF60_LEAF_VA     0x5AA80B0UL
#define PEER_FF60_MAGIC       0x50303646u /* 'F60P' */
#define PEER_PS_LEAF_VA       0x5A3C338UL
#define PEER_PS_MAGIC         0x54464853u /* 'SHFT' */
#define PEER_FILM_MB_FEAT     0x544D4232u /* '2BMT' at FILM blk+0x34 (hdr.version stays 1u for film_recipes ABI!) */
#define PEER_FCRK_HUD_FEAT    0x48554432u /* '2DUH' at FCRK blk+0x38 (hdr.version stays 1u!) */
#define W15_NMAILBOXES        3u          /* [0]=FCRK, [1]=MLTR, [2]=FILM ('2BMT') */

#define XPAN_ERR_OK           0u
#define XPAN_ERR_BADMODE      1u
#define XPAN_ERR_BADARG       2u
#define XPAN_ERR_DLSYM        3u
#define XPAN_ERR_ALLOC        4u
#define XPAN_ERR_DEVMEM       5u
#define XPAN_ERR_HOOKGUARD    6u
#define XPAN_ERR_CAVEGUARD    7u
#define XPAN_ERR_REGGUARD     8u
#define XPAN_ERR_PREVGUARD    9u
#define XPAN_ERR_WRITE        10u
#define XPAN_ERR_ROLLBACK     11u
#define XPAN_ERR_CP_RELOADED  12u

/* Wave 19 Cinema Telemetry Pro read-only live optics + thermal + power + DISP snapshot */
#define XPAN_DIST_INF_MM      0x7FFFFFFFu
#define XPAN_TEMP_INVALID     0x7FFFFFFF
#define XPAN_DISP_NO_INFO     1u
#define XPAN_DISP_MON_OFF     6u

struct xpan_cinema_telem {
    u32 focal_mm;         /* Physical focal length mm (4..2000 valid, 0 = unavailable) */
    u16 aperture_x10;     /* f-number * 10 (5..640 valid, 0 = unavailable) */
    u16 apsc_mode;        /* 0 = FF (30um CoC), 1 = APS-C (19um CoC) */
    u32 focus_dist_mm;    /* Focus distance mm (50..0x7ffffffe finite, 0x7fffffff=INF, 0=unavail) */
    int imager_temp_c;    /* CMOS sensor temp deg C (1..95 valid, <=0 or >95 unavail) */
    int board_temp_c;     /* BIONZ XR board temp deg C (1..95 valid) */
    u32 temp_warn;        /* Decoded Sony alert level: 0=OK/NORMAL, 1=PREHIGH, 2=NEARHIGH, 3=HIGH */
    u32 batt_mv;          /* Battery voltage in mV (3000..25000 valid, 0=unavail) */
    u32 disp_mode;        /* Active Sony PRM_disp_mode_* (1=NO_INFO, 6=MONITOR_OFF) */
};

__attribute__((noinline)) static int xpan_peak_temp_c(const struct xpan_cinema_telem *t) {
    int hot_c = 0;
    if (t->imager_temp_c > 0 && t->imager_temp_c <= 95) hot_c = t->imager_temp_c;
    if (t->board_temp_c  > 0 && t->board_temp_c  <= 95 && t->board_temp_c > hot_c) hot_c = t->board_temp_c;
    return hot_c;
}

/* Wave 40 (#339): Verified Ver. 2.01 libInfraFsys.so removable-SD-only probe (0 NAND!).
 * MBR SDHC/SDXC mounts at /dev/mmcaa (dev_idx 14), NOT superfloppy /dev/mmca (dev_idx 11). */
static __attribute__((noinline))
char xpan_fsys_probe_sd_drive_slots(int (*fn_gdl)(const char *), u32 (*fn_gmd)(void),
                                    const volatile u8 *media_slots_3x70) {
    if (!fn_gdl && !media_slots_3x70) return 0;
    if (!media_slots_3x70 && fn_gmd && fn_gmd() == 0u) return 0;
    return fsys_resolve_sd_drive_v45(fn_gdl, fn_gmd, media_slots_3x70,
                                     (fsys_cmn_probe_dcim_fn_t)0, (void *)0);
}

#ifdef HOST_TEST
static __attribute__((used, noinline))
char xpan_fsys_probe_sd_drive(int (*fn_gdl)(const char *), u32 (*fn_gmd)(void)) {
    return xpan_fsys_probe_sd_drive_slots(fn_gdl, fn_gmd, (const volatile u8 *)0);
}
#endif

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct hdr H = {
    XPAN_MAGIC, 1u, 0UL, 0UL, 0x40u, 0u, 0u, 0u, 0u, XPAN_NSTATES, 0u, 0u,
    UXMB_MAGIC, UXMB_DATA_OFF_DEFAULT
};
#define APPFW_FN(type, addr)  ((type)(H.base + (addr)))
#define LIBOBJ_FN(lb, type, addr) ((type)((lb) + (addr)))
#define DATA() ((volatile struct data *)H.data)
#define DSB_SY() __asm__ volatile("dsb sy" ::: "memory")

static inline long sc1(long n, long a) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline long sc2(long n, long a, long b) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory", "cc");
    return x0;
}
static inline long sc3(long n, long a, long b, long c) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static inline long sc4(long n, long a, long b, long c, long d) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c, x3 __asm__("x3") = d;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}
static inline long sc6(long n, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}
#else
extern struct data g_host_data;
#define DATA() (&g_host_data)
#define DSB_SY() do {} while (0)

struct host_offbmp {
    u32 magic, w, h, rowpx, fmt;
    void *virt;
};

extern u32  host_sysmode(void);
extern u32  host_active_screen_id(void);
extern void host_request_redraw(void);
extern int  host_cp_dma(u32 dir, u64 cp_addr, u8 *buf, u32 len);
extern int  host_cp_cache_inv(u64 cp_addr, u32 len);
extern int  host_dmm_alloc(void);
extern void host_dmm_free(void);
extern void host_sleep_retry(void);
extern int  host_devmem_open(void);
extern int  host_label_make(void);
extern int  host_get_offbitmap(struct host_offbmp *out);
extern void host_gperm_finish(void);
extern void host_force_full_dirty(void *gfxeng);
extern u32  host_stock_draw_fb(void *gfxeng, int render_widgets);
extern u64  host_monotonic_ms(void);
extern u32  host_creative_look(u32 *out_inhibited);
extern int  host_peer_state(u32 peer_id, u32 *out_ok, u32 *out_fail, u32 *out_err,
                            u32 *out_last, u32 *out_alias, u32 *out_extra);
extern int  host_fg_probe(u32 *out_guide_mode, u32 *out_matte_mode, u32 *out_grid_mode,
                          u32 *out_change_seq, u32 *out_change_kind, fg_render_fn_t *out_fn);
extern u32  host_scope_fc_active(u32 sm);
extern int  host_scope_state(u32 *out_mode, u32 *out_commits);
extern u32  host_ff60p_mode(void);
extern u32  host_mlut_mode(void);
extern u32  host_pixel_shift_mode(void);
extern u32  host_wake_heal_pending(void);
extern int  host_w15_toast_mailbox(u32 idx, u32 *out_seq, u32 *out_accent, u32 *out_dur_ms, char out_text[36]);
extern int  host_fcrk_hud_pill(u32 *out_accent, u32 *out_prog_pct, u32 *out_seq, char out_text[36]);
extern int  host_sfx_ghost(const u8 **out_y64x48, u32 *out_seq);
extern void host_cinema_telem(u32 sm, u32 panel_kind, struct xpan_cinema_telem *out);
extern u32  host_proxy_rec_on(void);
extern u32  host_proxy_autogate_on(void);
extern u32  host_movie_120p_active(void);
extern u32  host_rec_active(void);
extern int  host_peer_hyp(struct w24_hyp_peer *out);
extern int  host_peer_ettr(struct w24_ettr_peer *out);
extern slate_render_fn_t  host_peer_slate(void);
extern astro_render_fn_t  host_peer_astro(void);
extern ffx_render_fn_t    host_peer_ffx(void);
extern ghost_render_fn_t  host_peer_ghost(void);
extern audio_render_fn_t  host_peer_audio(void);
extern vitals_render_fn_t host_peer_vitals(void);
extern fiz_render_fn_t    host_peer_fiz(void);
extern uhdr_render_fn_t   host_peer_uhdr(void);
extern ibis_render_fn_t   host_peer_ibis(void);
extern uxer_render_fn_t   host_peer_uxer(void);
extern arcade_render_fn_t host_peer_arcade(void);
#endif

/* =========================================================================
 * Pure Freestanding Geometry, MCU Crop, ScreenManager & OSD Compositing
 * ========================================================================= */

__attribute__((unused)) static inline u16 le16(const u8 *p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8u));
}

static inline void put_le16(u8 *p, u16 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8u) & 0xffu);
}

static inline u32 le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8u) | ((u32)p[2] << 16u) | ((u32)p[3] << 24u);
}

static inline void put_le32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8u) & 0xffu);
    p[2] = (u8)((v >> 16u) & 0xffu);
    p[3] = (u8)((v >> 24u) & 0xffu);
}

static inline u32 decode_xpan_word(u32 w) {
    for (u32 k = 0u; k < XPAN_NSTATES; k++) {
        if (XPAN_WORDS[k] == w) return k;
    }
    return XPAN_NONE;
}

/* Exact closed-form 16-pixel 4:2:0 MCU mirror of the xpan_cp_c2_v1 Thumb-2 cave at 0x00c2fea0.
   Note: in cpapp-b.bin GetStillImageSize (0x004a82f4), r6 = 0x00e770a0[aspect]:
     aspect 0 (16:9) -> r6 = 1; aspect 1 (4:3) -> r6 = 4; aspect 2 (3:2) -> r6 = 3; aspect 3 (1:1) -> r6 = 0.
   Only 16:9 (r6==1) and 3:2 (r6==3) crop; 4:3 and 1:1 pass through untouched. */
u32 xpan_calc_crop_height_mcu16(u32 w, u32 stock_h, u32 r6_code, u32 reg_word) {
    if (r6_code != 1u && r6_code != 3u) return stock_h;
    if (w < 160u || reg_word == 0u) return stock_h;

    u32 num = 0u, den = 0u;
    if (reg_word == XPAN_WORD_65_24) {
        num = 24u; den = 65u;
    } else if (reg_word == XPAN_WORD_235_1) {
        num = 20u; den = 47u;
    } else {
        return stock_h;
    }

    u32 h_new = (((w * num) / den) + 8u) & ~15u;
    return (h_new < stock_h) ? h_new : stock_h;
}

/* Classify active ScreenManager sid into LCD (3:2 physical panel -> returns 1),
   EVF (4:3 physical panel -> returns 2), or non-LiveView / Focus Magnifier / Menu / Dialog (returns 0). */
u32 xpan_liveview_panel_aspect(u32 sid, u32 *out_disp_num, u32 *out_disp_den) {
    if ((sid < 32u && ((XPAN_LCD_SID_MASK >> sid) & 1u) != 0u) || sid == 225u) {
        if (out_disp_num) *out_disp_num = 3u;
        if (out_disp_den) *out_disp_den = 2u;
        return 1u;
    }
    if ((sid < 32u && ((XPAN_EVF_SID_MASK >> sid) & 1u) != 0u) || sid == 226u) {
        if (out_disp_num) *out_disp_num = 4u;
        if (out_disp_den) *out_disp_den = 3u;
        return 2u;
    }
    return 0u;
}

/* Pure lock-free top-most ScreenManager z-order resolver matching appFw.so + 0x1e4bd4c / 0x1e77454:
 *   - view9 : sm + 0x2e8..0x328 (3 groups x 3 sub-layers f18=0..2)
 *   - ctrl3 : sm + 0x330..0x340 (ctrl[0..2])
 *   - sid3  : sm + 0x348..0x350 (active sid[0..2])
 * Ensures Group 2 system screens, Group 1 modal/caution dialogs (where ctrl3[0] LiveView stays non-zero
 * underneath!), and Group 0 f18>=1 overlays (Main Menu 0x2e1, Fn Menu 0xc4..0xd1) ALWAYS suppress OSD! */
u32 xpan_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                const volatile u64 *ctrl3,
                                const volatile u32 *sid3)
{
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && xpan_liveview_panel_aspect(s2, 0, 0) == 0u) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && xpan_liveview_panel_aspect(s1, 0, 0) == 0u) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && xpan_liveview_panel_aspect(s0, 0, 0) == 0u) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) {
        return sid3[0];
    }
    return 0x4b7u;
}

/* Compute symmetric top/bottom OSD letterbox bar height (in OffBitmap rows) for a given panel & target aspect.
   Matches Sony's own view_marker_display (0x1810234) anamorphic 640x480 -> 3:2 LCD / 4:3 EVF mapping! */
static u32 xpan_calc_aspect_bar_height(u32 bmp_h, u32 disp_num, u32 disp_den,
                                       u32 crop_num, u32 crop_den) {
    if (bmp_h < 120u || disp_num == 0u || disp_den == 0u || crop_num == 0u || crop_den == 0u) return 0u;
    u32 den = disp_den * crop_num;
    u32 active_h = (bmp_h * disp_num * crop_den + (den >> 1u)) / den;
    active_h &= ~1u;
    if (active_h >= bmp_h || (bmp_h - active_h) < 4u) return 0u;
    return (bmp_h - active_h) >> 1u;
}

u32 xpan_calc_bar_height(u32 bmp_h, u32 disp_num, u32 disp_den, u32 mode) {
    if (mode == XPAN_MODE_65_24) return xpan_calc_aspect_bar_height(bmp_h, disp_num, disp_den, 65u, 24u);
    if (mode == XPAN_MODE_235_1) return xpan_calc_aspect_bar_height(bmp_h, disp_num, disp_den, 47u, 20u);
    return 0u;
}

/* Strictly idempotent projection (f(f(px)) == f(px)): composites RGBA4444 HUD pixel over opaque black,
   preserving 100% of Sony's top/bottom Shutter/Aperture/ISO/Battery/Shot-Counter HUD glyphs & AA edges! */
__attribute__((noinline)) u16 xpan_blend_rgba4444_over_black(u16 px) {
    u32 a = (u32)(px & 0x000Fu);
    if (a == 0u) return XPAN_RGBA4444_BLACK;
    if (a == 0x000Fu) return px;
    u32 r = (((px >> 12u) & 0x000Fu) * a + 7u) / 15u;
    u32 g = (((px >> 8u)  & 0x000Fu) * a + 7u) / 15u;
    u32 b = (((px >> 4u)  & 0x000Fu) * a + 7u) / 15u;
    return (u16)((r << 12u) | (g << 8u) | (b << 4u) | 0x000Fu);
}

/* Strictly idempotent projection (f(f(px)) == f(px)) for 32-bit ABGR8888 OffBitmap surfaces. */
__attribute__((noinline)) u32 xpan_blend_abgr8888_over_black(u32 px) {
    u32 a = (px >> 24u) & 0xFFu;
    if (a == 0u) return XPAN_ABGR8888_BLACK;
    if (a == 0xFFu) return px;
    u32 r = ((px & 0xFFu) * a + 127u) / 255u;
    u32 g = (((px >> 8u)  & 0xFFu) * a + 127u) / 255u;
    u32 b = (((px >> 16u) & 0xFFu) * a + 127u) / 255u;
    return 0xFF000000u | (b << 16u) | (g << 8u) | r;
}

/* Wave 54 Pure-Integer GFX100RF Surround View ~50% translucent dark outer scrim (Porter-Duff UNDER).
   Strictly idempotent on 0, SURROUND, and opaque Sony HUD (a==0xF / 0xFF); blends AA HUD edges cleanly! */
__attribute__((noinline)) u16 xpan_blend_rgba4444_under_scrim(u16 px) {
    if (px == 0u || px == XPAN_RGBA4444_SURROUND) return XPAN_RGBA4444_SURROUND;
    u32 da = (u32)(px & 0x000Fu);
    if (da == 0x000Fu) return px;
    u32 sa = (u32)(XPAN_RGBA4444_SURROUND & 0x000Fu);
    u32 inv = 15u - da;
    u32 wd = da * 15u;
    u32 oa = wd + sa * inv;
    if (oa == 0u) return XPAN_RGBA4444_SURROUND;
    u32 h = oa >> 1u;
    u32 r = (((u32)((px >> 12u) & 0xFu)) * wd + h) / oa;
    u32 g = (((u32)((px >>  8u) & 0xFu)) * wd + h) / oa;
    u32 b = (((u32)((px >>  4u) & 0xFu)) * wd + h) / oa;
    u32 a = (oa + 7u) / 15u;
    if (r > 15u) r = 15u;
    if (g > 15u) g = 15u;
    if (b > 15u) b = 15u;
    if (a > 15u) a = 15u;
    return (u16)((r << 12u) | (g << 8u) | (b << 4u) | a);
}

__attribute__((noinline)) u32 xpan_blend_abgr8888_under_scrim(u32 px) {
    if (px == 0u || px == XPAN_ABGR8888_SURROUND) return XPAN_ABGR8888_SURROUND;
    u32 da = (px >> 24u) & 0xFFu;
    if (da == 0xFFu) return px;
    u32 sa = (XPAN_ABGR8888_SURROUND >> 24u) & 0xFFu;
    u32 inv = 255u - da;
    u32 wd = da * 255u;
    u32 oa = wd + sa * inv;
    if (oa == 0u) return XPAN_ABGR8888_SURROUND;
    u32 h = oa >> 1u;
    u32 r = ((px & 0xFFu) * wd + h) / oa;
    u32 g = (((px >>  8u) & 0xFFu) * wd + h) / oa;
    u32 b = (((px >> 16u) & 0xFFu) * wd + h) / oa;
    u32 a = (oa + 127u) / 255u;
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    if (a > 255u) a = 255u;
    return (a << 24u) | (b << 16u) | (g << 8u) | r;
}

__attribute__((noinline))
static void xpan_paint_matte_rect(void *dst_virt, u32 rowpx, u32 fmt,
                                  u32 x0, u32 x1, u32 y0, u32 y1, u32 gx, u32 gy, u32 surround) {
    u16 base16  = surround ? XPAN_RGBA4444_SURROUND  : XPAN_RGBA4444_BLACK;
    u16 guide16 = surround ? XPAN_RGBA4444_OVF_GUIDE : XPAN_RGBA4444_GUIDE;
    u32 base32  = surround ? XPAN_ABGR8888_SURROUND  : XPAN_ABGR8888_BLACK;
    u32 guide32 = surround ? XPAN_ABGR8888_OVF_GUIDE : XPAN_ABGR8888_GUIDE;
    for (u32 y = y0; y < y1; y++) {
        int row_g = (y == gy);
        if (fmt == 1u) {
            u16 *row = (u16 *)dst_virt + y * rowpx;
            for (u32 x = x0; x < x1; x++) {
                u16 px = row[x];
                if ((row_g || x == gx) && px == guide16) continue;
                u16 b = surround ? xpan_blend_rgba4444_under_scrim(px)
                                 : xpan_blend_rgba4444_over_black(px);
                if ((row_g || x == gx) && (b == base16 || b == guide16)) b = guide16;
                row[x] = b;
            }
        } else {
            u32 *row = (u32 *)dst_virt + y * rowpx;
            for (u32 x = x0; x < x1; x++) {
                u32 px = row[x];
                if ((row_g || x == gx) && px == guide32) continue;
                u32 b = surround ? xpan_blend_abgr8888_under_scrim(px)
                                 : xpan_blend_abgr8888_over_black(px);
                if ((row_g || x == gx) && (b == base32 || b == guide32)) b = guide32;
                row[x] = b;
            }
        }
    }
}

__attribute__((noinline)) void xpan_paint_bars_on_offbitmap_ex(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 bar_h, u32 surround) {
    if (!dst_virt || bar_h == 0u || bar_h * 2u >= bmp_h || rowpx < bmp_w || (fmt != 1u && fmt != 2u)) return;
    xpan_paint_matte_rect(dst_virt, rowpx, fmt, 0u, bmp_w, 0u, bar_h, 0xFFFFFFFFu, bar_h - 1u, surround);
    xpan_paint_matte_rect(dst_virt, rowpx, fmt, 0u, bmp_w, bmp_h - bar_h, bmp_h, 0xFFFFFFFFu, bmp_h - bar_h, surround);
}

__attribute__((noinline)) void xpan_paint_pillarbox_on_offbitmap_ex(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 bar_w, u32 surround) {
    if (!dst_virt || bar_w == 0u || bar_w * 2u >= bmp_w || rowpx < bmp_w || (fmt != 1u && fmt != 2u)) return;
    xpan_paint_matte_rect(dst_virt, rowpx, fmt, 0u, bar_w, 0u, bmp_h, bar_w - 1u, 0xFFFFFFFFu, surround);
    xpan_paint_matte_rect(dst_virt, rowpx, fmt, bmp_w - bar_w, bmp_w, 0u, bmp_h, bmp_w - bar_w, 0xFFFFFFFFu, surround);
}

__attribute__((noinline)) void xpan_paint_bars_on_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 bar_h) {
    xpan_paint_bars_on_offbitmap_ex(dst_virt, bmp_w, bmp_h, rowpx, fmt, bar_h, 0u);
}

__attribute__((noinline)) void xpan_paint_pillarbox_on_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 bar_w) {
    xpan_paint_pillarbox_on_offbitmap_ex(dst_virt, bmp_w, bmp_h, rowpx, fmt, bar_w, 0u);
}

/* Wave 41 True 100% Zero-Icon Clean Glass Wipe + Wave 54 Surround View flag bits on d->last_bar_h (0 struct shift!) */
#define XPAN_CLEAN_WIPE_BIT    0x80000000u
#define XPAN_SURROUND_VIEW_BIT 0x40000000u
#define XPAN_BAR_FLAGS_MASK    (XPAN_CLEAN_WIPE_BIT | XPAN_SURROUND_VIEW_BIT)

/* Wave 54 Read-only C2/Delete 600 ms hold FSM (toggles Surround View OVF <-> Solid Blackout in Stills LiveView) */
#define XPAN_PHY_KEY_DELETE    0x000001F8u
#define XPAN_PHY_KEY_CUSTOM2   0x000070E7u
#define XPAN_SURR_HOLD_MS      600ULL

__attribute__((noinline)) u32 xpan_surround_c2_step(u32 eligible, u32 key_down, u64 now_ms,
                                                    u32 *held, u32 *fired, u64 *press_ms) {
    if (!held || !fired || !press_ms) return 0u;
    if (!eligible || !key_down) {
        *held  = 0u;
        *fired = 0u;
        return 0u;
    }
    if (!(*held)) {
        *held     = 1u;
        *fired    = 0u;
        *press_ms = now_ms;
        return 0u;
    }
    if (*fired) return 0u;
    if (now_ms >= *press_ms + XPAN_SURR_HOLD_MS) {
        *fired = 1u;
        return 1u;
    }
    return 0u;
}

__attribute__((noinline)) void xpan_wipe_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt) {
    if (!dst_virt || rowpx < bmp_w || (fmt != 1u && fmt != 2u)) return;
    u32 bpp_shift = (fmt == 2u) ? 2u : 1u;
    u32 row_bytes = bmp_w << bpp_shift;
    u32 stride_b  = rowpx << bpp_shift;
    u8 *row = (u8 *)dst_virt;
    for (u32 y = 0u; y < bmp_h; y++, row += stride_b) {
        u32 *p = (u32 *)(void *)row;
        u32 n4 = row_bytes >> 2u;
        for (u32 i = 0u; i < n4; i++) p[i] = 0u;
        if ((row_bytes & 2u) != 0u) ((u16 *)(void *)row)[(row_bytes >> 1u) - 1u] = 0u;
    }
}

/* =========================================================================
 * 60 fps Cinema OSD Toast Banner Renderer (Straight-Alpha Porter-Duff + 5x7 Font)
 * ========================================================================= */

static const u8 XPAN_FONT_5X7[64][7] = {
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
    { 0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D }, /* 42: '&' */
    { 0x00, 0x00, 0x06, 0x06, 0x00, 0x00, 0x00 }, /* 43: '*' / '·' -> centered middle dot */
    { 0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11 }, /* 44: 'x' -> lowercase dimension x */
    { 0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13 }, /* 45: '%' */
    { 0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E }, /* 46: '[' */
    { 0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E }, /* 47: ']' */
    { 0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00 }, /* 48: '=' */
    { 0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08 }, /* 49: '>' */
    /* Wave 23A +14 Glyphs (indices 50..63, +98 B) — fixes dropped punctuation & adds ARRI symbols! */
    { 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 }, /* 50: '(' */
    { 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 }, /* 51: ')' */
    { 0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02 }, /* 52: '<' */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, /* 53: '|' */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 }, /* 54: '!' */
    { 0x00, 0x00, 0x00, 0x00, 0x06, 0x06, 0x08 }, /* 55: ',' */
    { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 }, /* 56: '?' */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F }, /* 57: '_' */
    { 0x00, 0x00, 0x08, 0x15, 0x02, 0x00, 0x00 }, /* 58: '~' */
    { 0x06, 0x09, 0x06, 0x00, 0x00, 0x00, 0x00 }, /* 59: '°' (UTF-8 C2 B0) */
    { 0x00, 0x04, 0x0A, 0x1F, 0x0A, 0x04, 0x00 }, /* 60: '↔' (UTF-8 E2 86 94) */
    { 0x00, 0x0E, 0x1F, 0x1F, 0x1F, 0x0E, 0x00 }, /* 61: '●' (UTF-8 E2 97 8F) */
    { 0x00, 0x00, 0x00, 0x1F, 0x1F, 0x00, 0x00 }, /* 62: '━' (UTF-8 E2 94 81) */
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }, /* 63: '—' (UTF-8 E2 80 94) */
};

__attribute__((noinline)) static u32 xpan_glyph_idx(char ch) {
    static const u8 syms[23] = {
        '.',':','/','-','+','&','*','x','%','[',']','=','>','(',')','<','|','!',',','?','_','~',0xB0u
    };
    u8 c = (u8)ch;
    if (c >= (u8)'0' && c <= (u8)'9') return 1u + (u32)(c - (u8)'0');
    if (c >= (u8)'A' && c <= (u8)'Z') return 11u + (u32)(c - (u8)'A');
    if (c == (u8)'x') return 44u;
    if (c >= (u8)'a' && c <= (u8)'z') return 11u + (u32)(c - (u8)'a');
    if (c == 0xB7u) return 43u;
    for (u32 i = 0u; i < 23u; i++) if (syms[i] == c) return 37u + i;
    return 0u;
}

/* Decode next ASCII or 2/3-byte UTF-8 cinema glyph (·, °, —, ↔, ●, ━) and advance byte index. */
__attribute__((noinline)) static u32 xpan_next_glyph(const volatile char *s, u32 *pos) {
    u32 i = *pos;
    u8 b0 = (u8)s[i];
    if (b0 == 0u) return 0xFFFFFFFFu;
    if (b0 == 0xC2u) {
        u8 b1 = (u8)s[i + 1u];
        if (b1 == 0xB7u) { *pos = i + 2u; return 43u; } /* '·' */
        if (b1 == 0xB0u) { *pos = i + 2u; return 59u; } /* '°' */
    } else if (b0 == 0xE2u) {
        u8 b1 = (u8)s[i + 1u];
        u8 b2 = b1 ? (u8)s[i + 2u] : 0u;
        if (b1 == 0x80u && b2 == 0x93u) { *pos = i + 3u; return 40u; } /* '–' en-dash */
        if (b1 == 0x80u && b2 == 0x94u) { *pos = i + 3u; return 63u; } /* '—' em-dash */
        if (b1 == 0x86u && b2 == 0x94u) { *pos = i + 3u; return 60u; } /* '↔' */
        if (b1 == 0x97u && b2 == 0x8Fu) { *pos = i + 3u; return 61u; } /* '●' */
        if (b1 == 0x94u && b2 == 0x81u) { *pos = i + 3u; return 62u; } /* '━' */
    }
    *pos = i + 1u;
    return xpan_glyph_idx((char)b0);
}

__attribute__((noinline)) static u32 xpan_count_glyphs(const volatile char *s, u32 max_g) {
    u32 pos = 0u, n = 0u;
    while (n < max_g && xpan_next_glyph(s, &pos) != 0xFFFFFFFFu) n++;
    return n;
}

/* Straight-alpha Porter-Duff src OVER dst on 32-bit ABGR8888 (0xAABBGGRR).
   Preserves translucent glass over transparent video (da==0) AND 100% opacity over XPAN black bars (da==255)! */
__attribute__((noinline)) u32 xpan_over_abgr8888(u32 dst, u32 sr, u32 sg, u32 sb, u32 sa) {
    if (sa == 0u) return dst;
    if (sa >= 255u) return 0xFF000000u | ((sb & 0xFFu) << 16u) | ((sg & 0xFFu) << 8u) | (sr & 0xFFu);
    u32 da = (dst >> 24u) & 0xFFu;
    u32 inv_sa = 255u - sa;
    u32 da_rem = (da * inv_sa + 127u) / 255u;
    u32 out_a = sa + da_rem;
    if (out_a == 0u) return 0u;
    u32 dr = dst & 0xFFu;
    u32 dg = (dst >> 8u) & 0xFFu;
    u32 db = (dst >> 16u) & 0xFFu;
    u32 out_r = (sr * sa + dr * da_rem + (out_a >> 1u)) / out_a;
    u32 out_g = (sg * sa + dg * da_rem + (out_a >> 1u)) / out_a;
    u32 out_b = (sb * sa + db * da_rem + (out_a >> 1u)) / out_a;
    if (out_r > 255u) out_r = 255u;
    if (out_g > 255u) out_g = 255u;
    if (out_b > 255u) out_b = 255u;
    if (out_a > 255u) out_a = 255u;
    return (out_a << 24u) | (out_b << 16u) | (out_g << 8u) | out_r;
}

/* Straight-alpha Porter-Duff src OVER dst on 16-bit RGBA4444 (R[15:12], G[11:8], B[7:4], A[3:0]). */
__attribute__((noinline)) u16 xpan_over_rgba4444(u16 dst, u32 sr, u32 sg, u32 sb, u32 sa) {
    if (sa < 8u) return dst;
    u32 dr = ((u32)(dst >> 12u) & 0xFu) * 17u;
    u32 dg = ((u32)(dst >> 8u)  & 0xFu) * 17u;
    u32 db = ((u32)(dst >> 4u)  & 0xFu) * 17u;
    u32 da = ((u32)dst          & 0xFu) * 17u;
    u32 abgr = xpan_over_abgr8888((da << 24u) | (db << 16u) | (dg << 8u) | dr, sr, sg, sb, sa);
    u32 r4 = ((abgr & 0xFFu)         + 8u) / 17u;
    u32 g4 = (((abgr >> 8u) & 0xFFu) + 8u) / 17u;
    u32 b4 = (((abgr >> 16u)& 0xFFu) + 8u) / 17u;
    u32 a4 = (((abgr >> 24u)& 0xFFu) + 8u) / 17u;
    if (r4 > 15u) r4 = 15u;
    if (g4 > 15u) g4 = 15u;
    if (b4 > 15u) b4 = 15u;
    if (a4 > 15u) a4 = 15u;
    return (u16)((r4 << 12u) | (g4 << 8u) | (b4 << 4u) | a4);
}

struct xpan_surf { void *v; u32 w, h, rowpx, fmt; };
#define XP_RGBA(r,g,b,a) (((u32)(r)&0xFFu)|(((u32)(g)&0xFFu)<<8u)|(((u32)(b)&0xFFu)<<16u)|(((u32)(a)&0xFFu)<<24u))

__attribute__((noinline)) static void xpan_plot_px(const struct xpan_surf *s, u32 x, u32 y, u32 rgba) {
    u32 sa = (rgba >> 24u) & 0xFFu;
    if (x >= s->w || y >= s->h || sa == 0u) return;
    u32 sr = rgba & 0xFFu, sg = (rgba >> 8u) & 0xFFu, sb = (rgba >> 16u) & 0xFFu;
    if (s->fmt == 1u) {
        u16 *p = (u16 *)s->v + y * s->rowpx + x;
        *p = xpan_over_rgba4444(*p, sr, sg, sb, sa);
    } else if (s->fmt == 2u) {
        u32 *p = (u32 *)s->v + y * s->rowpx + x;
        *p = xpan_over_abgr8888(*p, sr, sg, sb, sa);
    }
}

__attribute__((noinline)) static void xpan_fill_rect(const struct xpan_surf *s, u32 x0, u32 y0, u32 w, u32 h, u32 rgba) {
    for (u32 yy = y0; yy < y0 + h; yy++)
        for (u32 xx = x0; xx < x0 + w; xx++)
            xpan_plot_px(s, xx, yy, rgba);
}

__attribute__((noinline)) static u32 xpan_accent_rgba(u32 accent, u32 a) {
    static const u32 pal[5] = { 0x0023A6F5u, 0x0090C810u, 0x00F8BD38u, 0x005E3FF4u, 0x00E1D5CBu };
    return pal[(accent < 5u) ? accent : 0u] | ((a & 0xFFu) << 24u);
}

__attribute__((noinline)) static void xpan_draw_glyph_str(const struct xpan_surf *s,
                                const volatile char *text, u32 x0, u32 y0, u32 max_x,
                                u32 scale, u32 txt_rgba, u32 shd_a)
{
    u32 adv_x = 6u * scale;
    u32 pos = 0u, cx = x0;
    u32 shd_rgba = shd_a << 24u;
    for (;;) {
        u32 gi = xpan_next_glyph(text, &pos);
        if (gi == 0xFFFFFFFFu) break;
        if (cx + 5u * scale > max_x) break;
        const u8 *g = XPAN_FONT_5X7[gi];
        for (u32 gy = 0u; gy < 7u; gy++) {
            u8 bits = g[gy];
            if (!bits) continue;
            for (u32 gx = 0u; gx < 5u; gx++) {
                if ((bits & (u8)(0x10u >> gx)) != 0u) {
                    u32 bx = cx + gx * scale, by = y0 + gy * scale;
                    if (shd_a) xpan_fill_rect(s, bx + scale, by + scale, scale, scale, shd_rgba);
                    xpan_fill_rect(s, bx, by, scale, scale, txt_rgba);
                }
            }
        }
        cx += adv_x;
    }
}

/* Compute cubic ease-out entrance (slide UP from +8*scale), hold, pure opacity fade-out & progress (0..256) */
__attribute__((noinline)) void xpan_calc_toast_anim(u32 elapsed_ms, u32 dur_ms, u32 scale,
                          u32 *out_alpha_q8, u32 *out_slide_up, u32 *out_prog_q8)
{
    if (dur_ms == 0u || elapsed_ms >= dur_ms) {
        *out_alpha_q8 = 0u; *out_slide_up = 0u; *out_prog_q8 = 0u;
        return;
    }
    u32 alpha_q8 = 256u, slide_up = 0u;
    if (elapsed_ms < XPAN_TOAST_IN_MS) {
        u32 u = (elapsed_ms * 256u) / XPAN_TOAST_IN_MS;
        u32 inv = 256u - u;
        u32 e = 256u - ((inv * inv * inv) >> 16u);
        alpha_q8 = e;
        slide_up = ((256u - e) * (8u * scale) + 128u) >> 8u;
    } else if (elapsed_ms + XPAN_TOAST_OUT_MS >= dur_ms) {
        u32 rem = dur_ms - elapsed_ms;
        u32 u = (rem * 256u) / XPAN_TOAST_OUT_MS;
        if (u > 256u) u = 256u;
        alpha_q8 = (u * (512u - u)) >> 8u;
    }
    *out_alpha_q8 = alpha_q8;
    *out_slide_up = slide_up;
    *out_prog_q8  = ((dur_ms - elapsed_ms) * 256u) / dur_ms;
}

__attribute__((noinline))
static void xpan_paint_glass_box(const struct xpan_surf *s, u32 x0, u32 y0, u32 box_w, u32 box_h, u32 rad, u32 bg_a, u32 rim_a) {
    u32 rim = XP_RGBA(0x3Eu, 0x46u, 0x56u, rim_a);
    u32 bg  = XP_RGBA(0x0Bu, 0x0Eu, 0x14u, bg_a);
    for (u32 dy = 0u; dy < box_h; dy++) {
        u32 inset = (dy < rad) ? (rad - dy) : ((dy + rad >= box_h) ? (dy + rad + 1u - box_h) : 0u);
        u32 rx0 = inset, rx1 = (box_w > inset) ? (box_w - inset) : inset;
        for (u32 dx = rx0; dx < rx1; dx++) {
            int is_rim = (dy == 0u || dy + 1u == box_h || dx == rx0 || dx + 1u == rx1);
            xpan_plot_px(s, x0 + dx, y0 + dy, is_rim ? rim : bg);
        }
    }
}

__attribute__((noinline))
static void xpan_paint_pill_in_zone(const struct xpan_surf *s,
                                    const volatile char *text, u32 accent, u32 alpha_q8,
                                    u32 zone_x0, u32 zone_w, u32 y0, u32 pill_h,
                                    int show_prog, u32 prog_q8)
{
    if (!s->v || !text || s->w < 320u || s->h < 240u || s->rowpx < s->w || alpha_q8 < 8u) return;
    u32 len = xpan_count_glyphs(text, UXMB_TEXT_CAP - 1u);
    if (len == 0u) return;

    u32 sc     = (s->w >= 960u && s->h >= 700u) ? 2u : 1u;
    u32 pill_w = 24u * sc + len * 6u * sc - sc;
    if (pill_w > zone_w) pill_w = zone_w;
    if (pill_w + 16u * sc > s->w) pill_w = s->w - 16u * sc;
    u32 x0 = zone_x0 + ((zone_w > pill_w) ? ((zone_w - pill_w) >> 1u) : 0u);
    if (y0 + pill_h > s->h) y0 = (s->h > pill_h) ? (s->h - pill_h) : 0u;

    u32 acc_rgba = xpan_accent_rgba(accent, (252u * alpha_q8) >> 8u);
    xpan_paint_glass_box(s, x0, y0, pill_w, pill_h, 3u * sc, (228u * alpha_q8) >> 8u, (236u * alpha_q8) >> 8u);
    u32 bar_h = pill_h - (show_prog ? (11u * sc) : (10u * sc));
    xpan_fill_rect(s, x0 + 6u * sc, y0 + 5u * sc, 3u * sc, bar_h, acc_rgba);

    if (show_prog) {
        u32 pb_full = (pill_w > 10u * sc) ? (pill_w - 10u * sc) : 0u;
        u32 pb_fill = (pb_full * ((prog_q8 <= 256u) ? prog_q8 : 256u)) >> 8u;
        u32 pb_y0   = y0 + pill_h - 3u * sc;
        xpan_fill_rect(s, x0 + 5u * sc, pb_y0, pb_fill, sc, acc_rgba);
        xpan_fill_rect(s, x0 + 5u * sc + pb_fill, pb_y0, pb_full - pb_fill, sc, XP_RGBA(0x28u, 0x2Du, 0x38u, (90u * alpha_q8) >> 8u));
    }
    xpan_draw_glyph_str(s, text, x0 + 14u * sc, y0 + ((pill_h - (show_prog ? sc : 0u) - 7u * sc) >> 1u),
                        x0 + pill_w - 4u * sc, sc, XP_RGBA(0xF8u, 0xFAu, 0xFCu, (255u * alpha_q8) >> 8u), (180u * alpha_q8) >> 8u);
}

void xpan_paint_toast_on_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                                   const volatile char *text, u32 accent, u32 elapsed_ms, u32 dur_ms)
{
    if (!dst_virt || !text || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return;
    struct xpan_surf s = { dst_virt, bmp_w, bmp_h, rowpx, fmt };
    int is_evf = (bmp_w >= 960u && bmp_h >= 700u);
    u32 sc = is_evf ? 2u : 1u, alpha_q8 = 0u, slide_up = 0u, prog_q8 = 0u;
    xpan_calc_toast_anim(elapsed_ms, dur_ms, sc, &alpha_q8, &slide_up, &prog_q8);
    if (alpha_q8 < 8u) return;
    xpan_paint_pill_in_zone(&s, text, accent, alpha_q8, is_evf ? 179u : 112u, is_evf ? 666u : 416u,
                            (is_evf ? 78u : 48u) + slide_up, 24u * sc, 1, prog_q8);
}

void xpan_compute_focus_rack_zone(u32 bmp_w, u32 bmp_h, u32 scope_mode, int is_241,
                                  u32 *out_x0, u32 *out_y0, u32 *out_w, u32 *out_h)
{
    int is_evf = (bmp_w >= 960u && bmp_h >= 700u);
    int cs = (scope_mode >= 1u && scope_mode <= 3u) || (scope_mode >= 6u && scope_mode <= 8u);
    int ls = (scope_mode == 4u || scope_mode == 5u || scope_mode == 9u);
    static const u16 tbl[2][4][4] = {
        { {160u,410u,320u,24u}, {112u,410u,256u,24u}, {160u,384u,320u,24u}, {160u,364u,320u,24u} },
        { {256u,644u,512u,48u}, {176u,644u,512u,48u}, {256u,608u,512u,48u}, {256u,578u,512u,48u} },
    };
    u32 k = cs ? 1u : (ls ? (is_241 ? 3u : 2u) : 0u);
    const u16 *r = tbl[is_evf ? 1u : 0u][k];
    *out_x0 = r[0]; *out_y0 = r[1]; *out_w = r[2]; *out_h = r[3];
}

void xpan_paint_focus_rack_zone_c(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                                  const volatile char *text, u32 accent, u32 prog_pct,
                                  u32 scope_mode, int is_241)
{
    if (!dst_virt || !text || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return;
    struct xpan_surf s = { dst_virt, bmp_w, bmp_h, rowpx, fmt };
    u32 sc = (bmp_w >= 960u && bmp_h >= 700u) ? 2u : 1u, zx0 = 0u, zy0 = 0u, zw = 0u, zh = 0u;
    xpan_compute_focus_rack_zone(bmp_w, bmp_h, scope_mode, is_241, &zx0, &zy0, &zw, &zh);
    if (prog_pct > 100u) {
        xpan_paint_pill_in_zone(&s, text, accent, 240u, zx0, zw, zy0, zh, 0, 0u);
        return;
    }
    u32 acc_c = xpan_accent_rgba(accent, 248u);
    xpan_paint_glass_box(&s, zx0, zy0, zw, zh, 3u * sc, 224u, 232u);
    xpan_fill_rect(&s, zx0 + 5u * sc, zy0 + 4u * sc, 3u * sc, zh - 8u * sc, acc_c);

    char lbl_l[10], lbl_r[10];
    lbl_l[0] = 'A'; lbl_l[1] = '\0'; lbl_r[0] = 'B'; lbl_r[1] = '\0';
    if ((text[0] == 'A' || text[0] == 'a') && text[1] == ':') {
        u32 p = 0u, li = 0u;
        while (text[p] && text[p] != '|' && li < 9u) lbl_l[li++] = text[p++];
        lbl_l[li] = '\0';
        if (text[p] == '|') {
            p++; u32 ri = 0u;
            while (text[p] && text[p] != '|' && ri < 9u) lbl_r[ri++] = text[p++];
            lbl_r[ri] = '\0';
        }
    }
    u32 nl = xpan_count_glyphs(lbl_l, 9u), nr = xpan_count_glyphs(lbl_r, 9u);
    u32 adv = 6u * sc, ty = zy0 + ((zh - 7u * sc) >> 1u);
    u32 lx = zx0 + 12u * sc, rx = zx0 + zw - 8u * sc - nr * adv;
    u32 white = XP_RGBA(0xF8u, 0xFAu, 0xFCu, 248u);
    xpan_draw_glyph_str(&s, lbl_l, lx, ty, rx, sc, white, 160u);
    xpan_draw_glyph_str(&s, lbl_r, rx, ty, zx0 + zw - 4u * sc, sc, white, 160u);

    u32 tx0 = lx + nl * adv + 6u * sc, tx1 = (rx > 6u * sc) ? (rx - 6u * sc) : tx0;
    if (tx1 > tx0 + 16u * sc) {
        u32 tw = tx1 - tx0, cy = zy0 + (zh >> 1u), fill_x = tx0 + (tw * prog_pct) / 100u;
        xpan_fill_rect(&s, tx0, cy - sc, fill_x - tx0 + 1u, 2u * sc, acc_c);
        if (fill_x + 1u < tx1) xpan_fill_rect(&s, fill_x + 1u, cy - sc, tx1 - fill_x - 1u, 2u * sc, XP_RGBA(0x38u, 0x42u, 0x54u, 192u));
        u32 brad = 3u * sc, b2 = brad * brad;
        u32 acc_full = xpan_accent_rgba(accent, 255u);
        for (u32 dy = 0u; dy <= 2u * brad; dy++) {
            int iy = (int)dy - (int)brad;
            for (u32 dx = 0u; dx <= 2u * brad; dx++) {
                int ix = (int)dx - (int)brad, d2 = ix * ix + iy * iy;
                if (d2 <= (int)b2) {
                    u32 px = (fill_x + dx >= brad) ? (fill_x + dx - brad) : 0u;
                    u32 py = (cy + dy >= brad) ? (cy + dy - brad) : 0u;
                    xpan_plot_px(&s, px, py, (d2 <= (int)(b2 >> 1u)) ? 0xFFFFFFFFu : acc_full);
                }
            }
        }
    }
}

void xpan_paint_hud_pill_on_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                                      const volatile char *text, u32 accent, u32 prog_pct)
{
    xpan_paint_focus_rack_zone_c(dst_virt, bmp_w, bmp_h, rowpx, fmt, text, accent, prog_pct, 0u, 0);
}

__attribute__((noinline))
static void xpan_paint_micro_status_pill(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                                         const char *text, u32 accent, u32 avoid_line_y)
{
    if (!dst_virt || !text || !text[0] || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return;
    u32 len = xpan_count_glyphs(text, 71u);
    if (len == 0u) return;
    struct xpan_surf s = { dst_virt, bmp_w, bmp_h, rowpx, fmt };
    u32 sc = (bmp_w >= 960u && bmp_h >= 700u) ? 2u : 1u;
    u32 pill_w = 17u * sc + len * 6u * sc - sc, pill_h = 13u * sc;
    if (pill_w + 16u * sc > bmp_w) pill_w = bmp_w - 16u * sc;
    u32 x0 = (bmp_w - pill_w) >> 1u, y0 = (bmp_h >= 700u) ? 84u : 52u;
    if (avoid_line_y != 0u && y0 <= avoid_line_y && avoid_line_y < y0 + pill_h) y0 = avoid_line_y + 3u * sc;
    if (y0 + pill_h > bmp_h) return;
    xpan_paint_glass_box(&s, x0, y0, pill_w, pill_h, 2u * sc, 176u, 184u);
    xpan_fill_rect(&s, x0 + 4u * sc, y0 + 3u * sc, 2u * sc, pill_h - 6u * sc, xpan_accent_rgba(accent, 240u));
    xpan_draw_glyph_str(&s, text, x0 + 10u * sc, y0 + ((pill_h - 7u * sc) >> 1u),
                        x0 + pill_w - 2u * sc, sc, XP_RGBA(0xF0u, 0xF4u, 0xF8u, 236u), 0u);
}

__attribute__((noinline))
static u32 xpan_dist_to_tape_pm(u32 mm) {
    static const u32 stops_mm[6] = { 500u, 1000u, 2000u, 5000u, 15000u, 60000u };
    static const u16 stops_pm[6] = {   0u,  170u,  360u,  600u,   820u,  1000u };
    if (mm == 0u || mm <= stops_mm[0]) return 0u;
    if (mm >= XPAN_DIST_INF_MM || mm >= stops_mm[5]) return 1000u;
    for (u32 i = 0u; i < 5u; i++) {
        if (mm <= stops_mm[i + 1u]) {
            return (u32)stops_pm[i] + ((mm - stops_mm[i]) * (u32)(stops_pm[i + 1u] - stops_pm[i])) / (stops_mm[i + 1u] - stops_mm[i]);
        }
    }
    return 1000u;
}

int xpan_calc_dof_mm(u32 focal_mm, u16 aperture_x10, u32 focus_dist_mm, u32 coc_um,
                     u32 *out_h_mm, u32 *out_near_mm, u32 *out_far_mm);
static u32 xp_sb_ch(char *b, u32 p, u32 cap, char c);
static u32 xp_sb_u32(char *b, u32 p, u32 cap, u32 v);
static u32 xp_sb_dist(char *b, u32 p, u32 cap, u32 mm, int with_m);

__attribute__((noinline))
static void xpan_fmt_ettr_tag(char out[16], const struct w24_ettr_peer *ettr) {
    int hr = ettr->headroom_ev_x10;
    int is_clip = (hr < -2 || ettr->clip_pct_x10 >= 10u);
    u32 p = xpan_xmp_put(out, 0u, 16u, is_clip ? "CLIP " : "ETTR ", 0);
    p = xp_sb_ch(out, p, 16u, (hr >= 0) ? '+' : '-');
    u32 mag = (u32)(hr >= 0 ? hr : -hr);
    if (mag > 99u) mag = 99u;
    p = xp_sb_u32(out, p, 16u, mag / 10u);
    p = xp_sb_ch(out, p, 16u, '.');
    p = xp_sb_ch(out, p, 16u, (char)('0' + (mag % 10u)));
    p = xpan_xmp_put(out, p, 16u, "EV", 0);
    out[p] = '\0';
}

__attribute__((noinline))
static u32 xpan_fmt_fno(char *b, u32 p, u32 cap, u16 fno_x10) {
    if (p > 0u) p = xp_sb_ch(b, p, cap, ' ');
    p = xp_sb_ch(b, p, cap, 'F');
    p = xp_sb_u32(b, p, cap, (u32)(fno_x10 / 10u));
    p = xp_sb_ch(b, p, cap, '.');
    return xp_sb_ch(b, p, cap, (char)('0' + (fno_x10 % 10u)));
}

__attribute__((noinline))
static u32 xpan_fmt_temp_batt(char *b, u32 p, u32 cap, const struct xpan_cinema_telem *t, int with_deg) {
    int hot_c = xpan_peak_temp_c(t);
    int batt_ok = (t->batt_mv >= 3000u && t->batt_mv <= 25000u);
    if (hot_c > 0) {
        p = xp_sb_u32(b, p, cap, (u32)hot_c);
        if (with_deg) p = xp_sb_ch(b, p, cap, (char)0xB0u);
        p = xp_sb_ch(b, p, cap, 'C');
    } else if (t->temp_warn != 0u) {
        p = xpan_xmp_put(b, p, cap, (t->temp_warn >= 2u) ? "HOT?!" : "HEAT?", 0);
    }
    if (batt_ok) {
        if (p > 0u) p = xp_sb_ch(b, p, cap, ' ');
        u32 dv = (t->batt_mv + 50u) / 100u;
        p = xp_sb_u32(b, p, cap, dv / 10u);
        p = xp_sb_ch(b, p, cap, '.');
        p = xp_sb_ch(b, p, cap, (char)('0' + (dv % 10u)));
        p = xp_sb_ch(b, p, cap, 'V');
    }
    b[p] = '\0';
    return p;
}

__attribute__((noinline))
static void xpan_paint_telem_pro_strip(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                                       const struct xpan_cinema_telem *t,
                                       const struct w24_hyp_peer *hyp,
                                       const struct w24_ettr_peer *ettr)
{
    if (!dst_virt || !t || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return;
    struct xpan_surf s = { dst_virt, bmp_w, bmp_h, rowpx, fmt };
    int is_evf = (bmp_w >= 960u && bmp_h >= 700u);
    u32 sc = is_evf ? 2u : 1u, x0 = is_evf ? 96u : 56u, y0 = is_evf ? 142u : 82u;
    u32 bw = is_evf ? 832u : 528u, bh = is_evf ? 50u : 36u;
    xpan_paint_glass_box(&s, x0, y0, bw, bh, 3u * sc, 188u, 196u);

    char lbuf[64]; u32 lp = 0u;
    int has_peer_hyp = (hyp && hyp->magic == W24_HYPF_MAGIC && hyp->hyperfocal_mm > 0u);
    int hyp_locked   = (has_peer_hyp && hyp->locked != 0u);
    int lim_on       = (hyp && hyp->magic == W24_HYPF_MAGIC && hyp->lim_active != 0u);
    u32 eff_focal    = (t->focal_mm >= 4u && t->focal_mm <= 2000u) ? t->focal_mm : (has_peer_hyp ? hyp->focal_mm : 0u);
    u16 eff_fno      = (t->aperture_x10 >= 5u && t->aperture_x10 <= 640u) ? t->aperture_x10 : (has_peer_hyp ? hyp->aperture_x10 : 0u);
    u32 eff_fdist    = (t->focus_dist_mm >= 50u) ? t->focus_dist_mm : (has_peer_hyp ? hyp->focus_dist_mm : 0u);
    int focal_ok = (eff_focal >= 4u && eff_focal <= 2000u), fno_ok = (eff_fno >= 5u && eff_fno <= 640u);
    u32 h_mm = 0u, near_mm = 0u, far_mm = 0u;
    int has_dof = 0;
    if (focal_ok) { lp = xp_sb_u32(lbuf, lp, sizeof(lbuf), eff_focal); lp = xpan_xmp_put(lbuf, lp, sizeof(lbuf), "MM", 0); }
    if (fno_ok) lp = xpan_fmt_fno(lbuf, lp, sizeof(lbuf), eff_fno);
    if (has_peer_hyp && hyp->near_mm > 0u) {
        h_mm = hyp->hyperfocal_mm; near_mm = hyp->near_mm; far_mm = hyp->far_mm; has_dof = 1;
    } else if (focal_ok && fno_ok && eff_fdist >= 50u) {
        if (xpan_calc_dof_mm(eff_focal, eff_fno, eff_fdist, t->apsc_mode ? W24_COC_APSC_UM : W24_COC_FF_UM, &h_mm, &near_mm, &far_mm)) has_dof = 1;
    }
    if (has_dof) {
        if (eff_fdist >= 50u) { lp = xp_sb_ch(lbuf, lp, sizeof(lbuf), ' '); lp = xp_sb_dist(lbuf, lp, sizeof(lbuf), eff_fdist, 1); }
        lp = xpan_xmp_put(lbuf, lp, sizeof(lbuf), " DOF ", 0);
        lp = xp_sb_dist(lbuf, lp, sizeof(lbuf), near_mm, 0);
        lp = xp_sb_ch(lbuf, lp, sizeof(lbuf), '-');
        lp = xp_sb_dist(lbuf, lp, sizeof(lbuf), far_mm, 1);
        lp = xpan_xmp_put(lbuf, lp, sizeof(lbuf), " H:", 0);
        lp = xp_sb_dist(lbuf, lp, sizeof(lbuf), h_mm, 1);
        if (hyp_locked) lp = xpan_xmp_put(lbuf, lp, sizeof(lbuf), " [HYP LOCK]", 0);
    }
    if (lim_on) {
        if (lp > 0u) lp = xp_sb_ch(lbuf, lp, sizeof(lbuf), ' ');
        lp = xpan_xmp_put(lbuf, lp, sizeof(lbuf), "[AF LIM", 0);
        if (hyp->lim_lo_dm != 0u && hyp->lim_hi_dm != 0u) {
            lp = xp_sb_ch(lbuf, lp, sizeof(lbuf), ' ');
            lp = xp_sb_dist(lbuf, lp, sizeof(lbuf), (hyp->lim_lo_dm == 0xFFFFu) ? XPAN_DIST_INF_MM : (u32)hyp->lim_lo_dm * 100u, 1);
            lp = xp_sb_ch(lbuf, lp, sizeof(lbuf), '-');
            lp = xp_sb_dist(lbuf, lp, sizeof(lbuf), (hyp->lim_hi_dm == 0xFFFFu) ? XPAN_DIST_INF_MM : (u32)hyp->lim_hi_dm * 100u, 1);
        }
        lp = xp_sb_ch(lbuf, lp, sizeof(lbuf), ']');
    }
    lbuf[lp] = '\0';

    char rbuf[24]; u32 rp = 0u;
    int hot_c = xpan_peak_temp_c(t);
    int batt_ok = (t->batt_mv >= 3000u && t->batt_mv <= 25000u);
    int warn = (t->temp_warn != 0u || hot_c >= 63 || (batt_ok && t->batt_mv < 6800u));
    if (!warn && ettr && ettr->active != 0u) {
        xpan_fmt_ettr_tag(rbuf, ettr);
        if (ettr->headroom_ev_x10 < -2 || ettr->clip_pct_x10 >= 10u) warn = 1;
    } else {
        rp = xpan_fmt_temp_batt(rbuf, rp, sizeof(rbuf), t, 1);
    }

    u32 row1_y = is_evf ? (y0 + 8u) : (y0 + 6u);
    u32 r_w = xpan_count_glyphs(rbuf, 23u) * 6u * sc;
    u32 rx  = (bw > r_w + 12u * sc) ? (x0 + bw - 10u * sc - r_w) : (x0 + bw - 10u * sc);
    u32 lc = (hyp_locked || lim_on) ? XP_RGBA(0x10u, 0xC8u, 0x90u, 244u) : XP_RGBA(0xF0u, 0xF4u, 0xF8u, 244u);
    u32 rc = warn ? XP_RGBA(0xF4u, 0x3Fu, 0x5Eu, 244u) : XP_RGBA(0x38u, 0xBDu, 0xF8u, 244u);
    xpan_draw_glyph_str(&s, lbuf, x0 + 10u * sc, row1_y, rx - 4u * sc, sc, lc, 0u);
    xpan_draw_glyph_str(&s, rbuf, rx, row1_y, x0 + bw - 4u * sc, sc, rc, 0u);

    u32 tx0 = x0 + 14u * sc, tw = bw - 28u * sc, ty = is_evf ? (y0 + 36u) : (y0 + 24u);
    xpan_fill_rect(&s, tx0, ty, tw, sc, XP_RGBA(0x48u, 0x52u, 0x64u, 200u));
    static const u16 tick_pm[6] = { 0u, 170u, 360u, 600u, 820u, 1000u };
    for (u32 i = 0u; i < 6u; i++) {
        xpan_fill_rect(&s, tx0 + (tw * (u32)tick_pm[i]) / 1000u, ty - sc, 1u, 4u * sc, XP_RGBA(0x88u, 0x94u, 0xA8u, 210u));
    }
    if (has_dof) {
        u32 nx = tx0 + (tw * xpan_dist_to_tape_pm(near_mm)) / 1000u;
        u32 fx = tx0 + (tw * xpan_dist_to_tape_pm(far_mm))  / 1000u;
        if (fx <= nx) fx = nx + sc;
        if (fx >= tx0 + tw) fx = tx0 + tw - 1u;
        xpan_fill_rect(&s, nx, ty - sc, fx - nx + 1u, 3u * sc, XP_RGBA(0x10u, 0xC8u, 0x90u, 232u));
        if (h_mm >= 100u && h_mm < XPAN_DIST_INF_MM) {
            u32 hx = tx0 + (tw * xpan_dist_to_tape_pm(h_mm)) / 1000u;
            u32 amb = XP_RGBA(0xF5u, 0xA6u, 0x23u, 248u);
            xpan_fill_rect(&s, hx, ty, 1u, 3u * sc, amb);
            if (hx > tx0) xpan_plot_px(&s, hx - 1u, ty + sc, amb);
            if (hx + 1u < tx0 + tw) xpan_plot_px(&s, hx + 1u, ty + sc, amb);
        }
        if (eff_fdist >= 50u) {
            u32 cx = tx0 + (tw * xpan_dist_to_tape_pm(eff_fdist)) / 1000u;
            u32 cc = hyp_locked ? 0xFFFFFFFFu : XP_RGBA(0xF5u, 0xA6u, 0x23u, 255u);
            for (u32 h = 0u; h < 4u * sc; h++) {
                u32 hw = (4u * sc - h) >> 1u;
                u32 py = (ty >= 2u * sc + h) ? (ty - 2u * sc - h) : 0u;
                xpan_fill_rect(&s, (cx >= hw) ? (cx - hw) : 0u, py, 2u * hw + 1u, 1u, cc);
            }
        }
    }
}

__attribute__((noinline))
static void xpan_plot_under_hud(const struct xpan_surf *s, u32 x, u32 y, u32 rgba) {
    u32 sa = (rgba >> 24u) & 0xFFu;
    if (x >= s->w || y >= s->h || sa < 8u) return;
    if (s->fmt == 1u) {
        u16 *p = (u16 *)s->v + y * s->rowpx + x;
        if ((*p & 0xFu) != 0u) return;
        u32 r4 = ((rgba & 0xFFu) * 15u + 135u) >> 8u;
        u32 g4 = (((rgba >> 8u) & 0xFFu) * 15u + 135u) >> 8u;
        u32 b4 = (((rgba >> 16u) & 0xFFu) * 15u + 135u) >> 8u;
        u32 a4 = (sa * 15u + 135u) >> 8u;
        *p = (u16)(((r4 > 15u ? 15u : r4) << 12u) | ((g4 > 15u ? 15u : g4) << 8u) | ((b4 > 15u ? 15u : b4) << 4u) | (a4 > 15u ? 15u : a4));
    } else if (s->fmt == 2u) {
        u32 *p = (u32 *)s->v + y * s->rowpx + x;
        if (((*p >> 24u) & 0xFFu) == 0u) *p = rgba;
    }
}

__attribute__((noinline))
static void xpan_hline_under_hud_tally(void *dst_virt, u32 rowpx, u32 fmt, u32 x0, u32 x1, u32 y) {
    if (fmt == 1u) {
        u16 *row = (u16 *)dst_virt + y * rowpx;
        for (u32 x = x0; x < x1; x++) if ((row[x] & 0xFu) == 0u) row[x] = XPAN_RGBA4444_TALLY;
    } else if (fmt == 2u) {
        u32 *row = (u32 *)dst_virt + y * rowpx;
        for (u32 x = x0; x < x1; x++) if (((row[x] >> 24u) & 0xFFu) == 0u) row[x] = XPAN_ABGR8888_TALLY;
    }
}

__attribute__((noinline))
static void xpan_paint_rec_tally_frame(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt) {
    if (!dst_virt || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return;
    u32 sc = (bmp_w >= 960u && bmp_h >= 700u) ? 2u : 1u;
    u32 ytop = (bmp_h * 48u) / 480u, ybot = bmp_h - ytop, t = 3u * sc, arm = 28u * sc;
    if (ybot <= ytop + 4u * t || bmp_w <= 2u * arm) return;
    for (u32 y = ytop; y < ybot; y++) {
        u32 dt = y - ytop, db = (ybot - 1u) - y, dy = (dt < db) ? dt : db;
        if (dy < t) {
            xpan_hline_under_hud_tally(dst_virt, rowpx, fmt, 0u, bmp_w, y);
        } else {
            u32 w = (dy < 2u * t) ? arm : ((dy < arm) ? (2u * t) : t);
            xpan_hline_under_hud_tally(dst_virt, rowpx, fmt, 0u, w, y);
            xpan_hline_under_hud_tally(dst_virt, rowpx, fmt, bmp_w - w, bmp_w, y);
        }
    }
}

__attribute__((noinline))
static void xpan_paint_sfx_live_preview(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                                        u32 disp_num, u32 disp_den,
                                        u32 sfx_mode, u32 dsq_idx, int is_clean_disp,
                                        const u8 *ghost_y)
{
    if (!dst_virt || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w || sfx_mode == 0u || sfx_mode > 8u) return;
    struct xpan_surf s = { dst_virt, bmp_w, bmp_h, rowpx, fmt };
    if (sfx_mode == 8u) {
        u32 sc = (bmp_w >= 960u && bmp_h >= 700u) ? 2u : 1u, bx = (bmp_w * 45u) / 1000u;
        u32 by_t = (bmp_h * 55u) / 1000u, by_b = (bmp_h * 75u) / 1000u, hl = 2u * sc;
        u32 ix0 = bx + hl, ix1 = bmp_w - bx - hl, iy0 = by_t + hl, iy1 = bmp_h - by_b - hl;
        u32 c_mat = XP_RGBA(0xF6u, 0xF3u, 0xECu, 248u), c_hl = XP_RGBA(0x28u, 0x26u, 0x23u, 248u);
        for (u32 y = 0u; y < bmp_h; y++) {
            int tb_mat = (y < by_t || y >= bmp_h - by_b), tb_hl = (!tb_mat && (y < iy0 || y >= iy1));
            for (u32 x = 0u; x < bmp_w; x++) {
                if (!tb_mat && !tb_hl && x >= ix0 && x < ix1) { x = ix1 - 1u; continue; }
                xpan_plot_under_hud(&s, x, y, (tb_mat || x < bx || x >= bmp_w - bx) ? c_mat : c_hl);
            }
        }
        return;
    }
    if ((sfx_mode == 4u || sfx_mode == 7u) && ghost_y != 0) {
        int is_lc = (sfx_mode == 7u);
        u32 sy = (47u << 16u) / (bmp_h - 1u), sx = (63u << 16u) / (bmp_w - 1u);
        for (u32 y = 0u, fy = 0u; y < bmp_h; y++, fy += sy) {
            u32 gy0 = (fy >> 16u); if (gy0 > 47u) gy0 = 47u;
            u32 wy = (fy >> 8u) & 0xFFu, gy1 = (gy0 < 47u) ? (gy0 + 1u) : 47u;
            const u8 *r0 = ghost_y + gy0 * 64u, *r1 = ghost_y + gy1 * 64u;
            for (u32 x = 0u, fx = 0u; x < bmp_w; x++, fx += sx) {
                u32 gx0 = (fx >> 16u); if (gx0 > 63u) gx0 = 63u;
                u32 wx = (fx >> 8u) & 0xFFu, gx1 = (gx0 < 63u) ? (gx0 + 1u) : 63u;
                u32 top = ((u32)r0[gx0] * (256u - wx) + (u32)r0[gx1] * wx) >> 8u;
                u32 bot = ((u32)r1[gx0] * (256u - wx) + (u32)r1[gx1] * wx) >> 8u;
                u32 lum = (top * (256u - wy) + bot * wy) >> 8u;
                if (lum <= 24u) continue;
                u32 a = ((lum - 24u) * 27236u) >> 16u;
                if (a < 17u) continue;
                u32 rr = is_lc ? lum : ((lum * 224u) >> 8u);
                u32 gg = (lum * (is_lc ? 242u : 244u)) >> 8u;
                u32 bb = is_lc ? ((lum * 212u) >> 8u) : lum;
                xpan_plot_under_hud(&s, x, y, XP_RGBA(rr, gg, bb, a));
            }
        }
        return;
    }
    if (is_clean_disp) return;
    if (sfx_mode >= 1u && sfx_mode <= 3u) {
        u32 a_max = (sfx_mode == 1u) ? 18u : ((sfx_mode == 2u) ? 26u : 34u);
        u32 thr   = (sfx_mode == 1u) ? 226u : ((sfx_mode == 2u) ? 210u : 196u);
        u32 c_hi  = (sfx_mode == 3u) ? XP_RGBA(0xF0u, 0xB8u, 0x98u, a_max) : XP_RGBA(0xD8u, 0xD8u, 0xD8u, a_max);
        u32 c_lo  = XP_RGBA(0x18u, 0x18u, 0x18u, a_max);
        for (u32 y = 48u; y + 48u < bmp_h; y += 2u) {
            u32 hrow = (y * 0x9E3779B1u) ^ (sfx_mode * 0x85EBCA6Bu);
            for (u32 x = 0u; x < bmp_w; x += 2u) {
                u32 h = hrow ^ (x * 0xC2B2AE35u);
                h ^= h >> 15u; h *= 0x2C1B3C6Du;
                if (((h >> 24u) & 0xFFu) >= thr) xpan_plot_under_hud(&s, x, y, (h & 1u) ? c_hi : c_lo);
            }
        }
        return;
    }
    if ((sfx_mode == 5u || sfx_mode == 6u) && dsq_idx == 0u) {
        u32 bh = xpan_calc_aspect_bar_height(bmp_h, (disp_num && disp_den) ? disp_num : 3u,
                                             (disp_num && disp_den) ? disp_den : 2u,
                                             (sfx_mode == 5u) ? 2u : 12u, (sfx_mode == 5u) ? 1u : 5u);
        if (bh < 8u) return;
        u32 c_ln = XP_RGBA(0x38u, 0xBDu, 0xF8u, 192u), c_bg = XP_RGBA(0x06u, 0x08u, 0x0Cu, 160u);
        for (u32 y = 0u; y < bh; y++) {
            u32 c0 = (y + 1u == bh) ? c_ln : c_bg;
            u32 y2 = bmp_h - bh + y, c2 = (y == 0u) ? c_ln : c_bg;
            for (u32 x = 0u; x < bmp_w; x++) {
                xpan_plot_under_hud(&s, x, y, c0);
                xpan_plot_under_hud(&s, x, y2, c2);
            }
        }
    }
}

static void build_preview_192(u8 *out192, const u8 *base192, u32 target_mode) {
    for (u32 i = 0u; i < XPAN_PREV_BYTES; i++) out192[i] = base192[i];
    for (u32 s = 0u; s < XPAN_NPREV_SLOTS; s++) {
        u32 off = XPAN_PREV_OFFS[s];
        put_le16(out192 + off,      XPAN_PREV_WH[target_mode][s][0]);
        put_le16(out192 + off + 2u, XPAN_PREV_WH[target_mode][s][1]);
    }
}

static int verify_preview_192(const u8 *got192) {
    u8 tmp[XPAN_PREV_BYTES];
    for (u32 m = 0u; m < XPAN_NSTATES; m++) {
        build_preview_192(tmp, XPAN_PREV_STOCK192, m);
        int eq = 1;
        for (u32 i = 0u; i < XPAN_PREV_BYTES; i++) if (got192[i] != tmp[i]) { eq = 0; break; }
        if (eq) return 1;
    }
    return 0;
}


int xpan_read_ghost_seqlock(const volatile u32 *dw, u8 out_y[64u * 48u], u32 *out_seq) {
    if (out_seq) *out_seq = 0u;
    if (!dw || !out_y) return 0;
    if (dw[96] != 0x54534847u /* 'GHST' @ +0x180 */) return 0;
    for (u32 tries = 0u; tries < 3u; tries++) {
        u32 s1 = __atomic_load_n(&dw[98], __ATOMIC_ACQUIRE); /* ghost_seq @ +0x188 */
        if ((s1 & 1u) != 0u && __atomic_load_n(&dw[24], __ATOMIC_ACQUIRE) != 0u) {
            continue; /* Wave 19 writer active -> retry */
        }
        if (__atomic_load_n(&dw[97], __ATOMIC_ACQUIRE) == 0u) return 0;
        const volatile u64 *src64 = (const volatile u64 *)(const volatile void *)(dw + 100); /* +0x190 */
        u64 *dst64 = (u64 *)(void *)out_y;
        for (u32 i = 0u; i < (64u * 48u) / 8u; i++) dst64[i] = src64[i];
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        u32 s2 = __atomic_load_n(&dw[98], __ATOMIC_ACQUIRE);
        if (s1 == s2) {
            if ((s2 & 1u) != 0u && __atomic_load_n(&dw[24], __ATOMIC_ACQUIRE) != 0u) continue;
            if (out_seq) *out_seq = s2;
            return 1;
        }
    }
    return 0; /* writer active: skip 1 LiveView frame cleanly, never draw torn pixels */
}

/* Normalize Ver. 2.01 appFw.so raw optical telemetry registers to true physical units:
 *   - zoom_focal_length_current (0x7eaf728, u32): 0.1 mm units (e.g. 240 = 24.0 mm, 350 = 35.0 mm; -1 = detached)
 *   - aperture_fno              (0x7e69db8, u16): f-number * 100 (Ver. 2.01 table 0x3dce7b0 & translator_mp_aperture
 *                                                 0x23dc2e4: e.g. 140 = F1.4, 280 = F2.8, 1100 = F11.0, 6400 = F64.0)
 *   - cine_iris fallback        (0x7f03288 / 0x7f032a0): INFRA_NOTIFY_CURRENT_IRIS_INFO rational FNoNumer / FNoDenom
 * Produces true focal_mm (4..2000 mm, or 0) and aperture_x10 (5..640 = f/0.5..f/64.0, or 0). */
void xpan_normalize_raw_telem(u32 raw_focal_x10, u16 raw_fno_x100,
                              u32 raw_cine_num, u32 raw_cine_den,
                              u32 *out_focal_mm, u16 *out_fno_x10) {
    u32 focal_mm = 0u;
    if (raw_focal_x10 >= 40u && raw_focal_x10 <= 20000u) {
        focal_mm = (raw_focal_x10 + 5u) / 10u;
    }
    u16 fno_x10 = 0u;
    if (raw_fno_x100 >= 50u && raw_fno_x100 <= 6400u) {
        fno_x10 = (u16)((raw_fno_x100 + 5u) / 10u);
    } else if (raw_fno_x100 == 0u && raw_cine_num > 0u && raw_cine_den > 0u && raw_cine_den <= 10000u) {
        u64 scaled = ((u64)raw_cine_num * 10ULL + ((u64)raw_cine_den >> 1u)) / (u64)raw_cine_den;
        if (scaled >= 5ULL && scaled <= 640ULL) fno_x10 = (u16)scaled;
    }
    if (out_focal_mm) *out_focal_mm = focal_mm;
    if (out_fno_x10)  *out_fno_x10  = fno_x10;
}

/* Pure 64-bit integer Optical DoF calculator (0 float, matches cinema_hud_pro.c to <= 1.5 mm) */
int xpan_calc_dof_mm(u32 focal_mm, u16 aperture_x10, u32 focus_dist_mm, u32 coc_um,
                     u32 *out_h_mm, u32 *out_near_mm, u32 *out_far_mm) {
    if (focal_mm < 4u || focal_mm > 2000u || aperture_x10 < 5u || aperture_x10 > 640u ||
        coc_um < 5u || coc_um > 100u) return 0;
    u64 f   = (u64)focal_mm;
    u64 num = f * f * 10000ULL;
    u64 den = (u64)aperture_x10 * (u64)coc_um;
    u64 h   = (num + (den >> 1u)) / den + f;
    if (h >= (u64)XPAN_DIST_INF_MM) h = (u64)XPAN_DIST_INF_MM - 1ULL;
    if (out_h_mm) *out_h_mm = (u32)h;
    if (focus_dist_mm == 0u || focus_dist_mm >= XPAN_DIST_INF_MM) {
        if (out_near_mm) *out_near_mm = (u32)h;
        if (out_far_mm)  *out_far_mm  = XPAN_DIST_INF_MM;
        return 1;
    }
    u64 s = (u64)focus_dist_mm;
    if (s <= f) s = f + 1ULL;
    u64 hmf = h - f;
    u64 near_den = h + s - (f << 1u);
    u64 near_v = (s * hmf + (near_den >> 1u)) / near_den;
    if (near_v > s) near_v = s;
    if (out_near_mm) *out_near_mm = (u32)near_v;
    if (s >= h) {
        if (out_far_mm) *out_far_mm = XPAN_DIST_INF_MM;
    } else {
        u64 far_den = h - s;
        u64 far_v = (s * hmf + (far_den >> 1u)) / far_den;
        if (out_far_mm) *out_far_mm = (far_v >= (u64)XPAN_DIST_INF_MM) ? XPAN_DIST_INF_MM : (u32)far_v;
    }
    return 1;
}

/* Binary-verified Ver. 2.01 PRM_temperature_state_box (0x07E73728) & PRM_temperature_state_battery
 * (0x07E73750) decoder (appFw.so heat_alert_notify_cb @ 0x0359b690, LUT @ 0x04c9bc28 = [1,2,3,4]):
 *   0=UNKNOWN, 1=NORMAL (cool standby!), 2=PREHIGH, 3=NEARHIGH, 4=HIGH.
 * Returns 0 (cool/normal/unknown), 1 (PREHIGH), 2 (NEARHIGH), or 3 (HIGH). */
static inline u32 xpan_decode_sony_temp_warn_201(u32 box_state, u32 batt_state) {
    u32 b_lvl = (box_state  >= 2u && box_state  <= 4u) ? (box_state  - 1u) : 0u;
    u32 t_lvl = (batt_state >= 2u && batt_state <= 4u) ? (batt_state - 1u) : 0u;
    return (b_lvl >= t_lvl) ? b_lvl : t_lvl;
}

/* =========================================================================
 * Platform HAL Helpers (Sysmode, ScreenManager, Clock, Peer State, DMM)
 * ========================================================================= */

struct xpan_io {
#ifndef HOST_TEST
    xfer_t    xfer;
    ccache_t  ccache;
    u64       phys;
    u8       *buf;
#else
    u8        buf[XPAN_DMM_SIZE];
#endif
};

#ifndef HOST_TEST
__attribute__((noinline)) static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 nwords) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < nwords; k++)
        if (p[k] != exp[k]) return 0;
    return 1;
}

static u32 sysmode(void) {
    if (H.base < 0x10000ULL) return 0u;
    u32 *m = APPFW_FN(mode_t_, APPFW_SYSTEM_MODE)();
    return m ? *m : *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_sysmode_direct(void) {
    if (H.base < 0x10000ULL) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

__attribute__((noinline)) static u32 read_active_screen_id(void) {
    if (H.base < 0x10000ULL) return 0x4b7u;
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    return xpan_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

__attribute__((noinline)) static void request_appfw_redraw(void) {
    volatile struct data *d = DATA();
    if (H.base < 0x10000ULL) return;
    if (!prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->wakeup_calls++;
            return;
        }
    }
}

__attribute__((noinline)) static u64 read_monotonic_ms(void) {
    struct { long tv_sec; long tv_nsec; } ts;
    ts.tv_sec = 0L;
    ts.tv_nsec = 0L;
    if (sc2(113, 1L /* CLOCK_MONOTONIC */, (long)&ts) < 0) return 0ULL;
    return (u64)ts.tv_sec * 1000ULL + (u64)(ts.tv_nsec / 1000000L);
}

static u32 read_creative_look_direct(u32 *out_inh) {
    if (out_inh) *out_inh = 1u;
    if (H.base < 0x10000ULL) return 0xFFu;
    /* Wave 23A W23-P1 fix: check 4 words on APPFW_CL_INH_FN (0x2869660) so fx3_pack_c2_v3 at +0x10 (0x2869670)
     * never breaks Creative Look readback on flagship silicon! */
    if (!prologue_ok(H.base, APPFW_CL_VAL_FN, G_CL_VAL_FN, 5u) ||
        !prologue_ok(H.base, APPFW_CL_INH_FN, G_CL_INH_FN, 4u)) {
        return 0xFFu;
    }
    u32 inh = (u32)(*(const volatile u8 *)(H.base + APPFW_CL_INH_OFF));
    if (out_inh) *out_inh = inh;
    return *(const volatile u32 *)(H.base + APPFW_CL_VAL_OFF);
}

/* Safely inspect a peer Level 37 pb_block's 4 KB RW data page on the same mapped RX page as cond/avail (0 page-fault risk!).
 * When feat_magic != 0u, also requires *(u32*)(blk + feat_off) == feat_magic (keeping hdr.version == 1u for ABI compat!). */
__attribute__((noinline)) static const volatile u32 *resolve_peer_dw_feat(u64 leaf_va, u32 magic_a, u32 magic_b, u32 feat_off, u32 feat_magic) {
    if (H.base < 0x10000ULL) return 0;
    u64 ptrs[2];
    ptrs[0] = *(const volatile u64 *)(H.base + leaf_va + 0x70ULL); /* cond */
    ptrs[1] = *(const volatile u64 *)(H.base + leaf_va + 0xa8ULL); /* avail */
    for (u32 i = 0u; i < 2u; i++) {
        u64 fn_va = ptrs[i];
        if (fn_va < 0x10000ULL) continue;
        if (fn_va >= H.base && fn_va < H.base + 0x08000000ULL) continue; /* still pointing into stock appFw.so */
        u64 blk = fn_va & ~0xfffULL; /* guaranteed same mapped 4KB RX page as fn_va! */
        const volatile struct hdr *ph = (const volatile struct hdr *)blk;
        u32 mag = ph->magic;
        if ((mag == magic_a || mag == magic_b) && ph->version == 1u && ph->base == H.base) {
            if (feat_magic != 0u && *(const volatile u32 *)(blk + (u64)feat_off) != feat_magic) continue;
            u32 exp_off = (i == 0u) ? ph->e_cond : ph->e_avail;
            u64 dp = ph->data;
            if (blk + (u64)exp_off == fn_va && dp >= 0x10000ULL && (dp & 0xfffULL) == 0ULL) {
                return (const volatile u32 *)dp;
            }
        }
    }
    return 0;
}

static const volatile u32 *resolve_peer_dw(u64 leaf_va, u32 magic_a, u32 magic_b) {
    return resolve_peer_dw_feat(leaf_va, magic_a, magic_b, 0u, 0u);
}

__attribute__((noinline)) static int read_peer_state(u32 peer_id, u32 *out_ok, u32 *out_fail, u32 *out_err,
                           u32 *out_last, u32 *out_alias, u32 *out_extra)
{
    const volatile u32 *dw = 0;
    if (peer_id == XPAN_PEER_OG) {
        dw = resolve_peer_dw(PEER_OG_LEAF_VA, PEER_OG_MAGIC_NTSC, PEER_OG_MAGIC_PAL);
    } else if (peer_id == XPAN_PEER_FILM) {
        dw = resolve_peer_dw(PEER_FILM_LEAF_VA, PEER_FILM_MAGIC, PEER_FILM_MAGIC);
    } else if (peer_id == XPAN_PEER_DSQ) {
        dw = resolve_peer_dw(PEER_DSQ_LEAF_VA, PEER_DSQ_MAGIC, PEER_DSQ_MAGIC);
    } else if (peer_id == XPAN_PEER_SFX) {
        dw = resolve_peer_dw(PEER_SFX_LEAF_VA, PEER_SFX_MAGIC, PEER_SFX_MAGIC);
    }
    if (!dw) return 0;
    if (peer_id == XPAN_PEER_SFX) {
        /* Frozen Level 36 dw[0..5] ABI + dw[8] double_exp_armed */
        *out_ok    = dw[2]; /* commits */
        *out_fail  = 0u;
        *out_err   = 0u;
        *out_last  = dw[3]; /* last */
        *out_alias = 0u;
        *out_extra = dw[8]; /* double_exp_armed */
        return 1;
    }
    *out_ok    = dw[10]; /* ok_cnt */
    *out_fail  = dw[11]; /* fail_cnt */
    *out_err   = dw[6];  /* err */
    *out_last  = dw[3];  /* last */
    *out_alias = dw[8];  /* last_alias */
    *out_extra = 0u;
    return 1;
}

/* Unified lock-free L37 peer block validator (deduplicates 7 leaf+0xA8 peer readers -> ~500 B saved!). */
__attribute__((noinline))
static u64 resolve_peer_blk_avail(u64 leaf_va, u32 mag_a, u32 mag_b, u32 max_ver, u32 avail_u32_idx, u64 *out_dp) {
    if (out_dp) *out_dp = 0ULL;
    if (H.base < 0x10000ULL) return 0ULL;
    u64 fn_va = *(const volatile u64 *)(H.base + leaf_va + 0xa8ULL);
    if (fn_va < 0x10000ULL || (fn_va >= H.base && fn_va < H.base + 0x08000000ULL)) return 0ULL;
    u64 blk = fn_va & ~0xfffULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    u32 mag = h32[0], ver = h32[1];
    if ((mag != mag_a && mag != mag_b) || ver == 0u || ver > max_ver || h64[1] != H.base) return 0ULL;
    if (blk + (u64)h32[avail_u32_idx] != fn_va) return 0ULL;
    if (out_dp) {
        u64 dp = h64[2];
        if (dp < 0x10000ULL || (dp & 0xfffULL) != 0ULL) return 0ULL;
        *out_dp = dp;
    }
    return blk;
}

__attribute__((noinline)) static int probe_peer_frame_guides(u32 *out_guide_mode, u32 *out_matte_mode, u32 *out_grid_mode,
                                   u32 *out_change_seq, u32 *out_change_kind,
                                   fg_render_fn_t *out_fn)
{
    if (out_guide_mode)  *out_guide_mode  = 0u;
    if (out_matte_mode)  *out_matte_mode  = 2u;
    if (out_grid_mode)   *out_grid_mode   = 0u;
    if (out_change_seq)  *out_change_seq  = 0u;
    if (out_change_kind) *out_change_kind = 0u;
    if (out_fn)          *out_fn          = 0;
    u64 dp = 0ULL;
    u64 blk = resolve_peer_blk_avail(PEER_FG_LEAF_VA, PEER_FG_MAGIC, PEER_FG_MAGIC, 2u, 6u, &dp);
    if (!blk) return 0;
    const volatile struct hdr *ph = (const volatile struct hdr *)blk;
    u32 e_render = ph->e_hook;
    if (e_render < 0x40u || e_render >= 0x10000u) return 0;

    const volatile u32 *dw = (const volatile u32 *)dp;
    u32 gm  = dw[3];
    u32 mm  = dw[16] ? dw[6] : 2u;
    u32 grm = (ph->version >= 2u) ? dw[18] : 0u;
    if (out_guide_mode)  *out_guide_mode  = (gm  < 12u) ? gm  : 0u;
    if (out_matte_mode)  *out_matte_mode  = (mm  < 6u)  ? mm  : 2u;
    if (out_grid_mode)   *out_grid_mode   = (grm < 23u) ? grm : 0u;
    if (out_change_seq)  *out_change_seq  = dw[7];
    if (out_change_kind) *out_change_kind = dw[8];
    if (out_fn)          *out_fn          = (fg_render_fn_t)(blk + (u64)e_render);
    return 1;
}

static wake_heal_tick_fn_t probe_wake_heal(void) {
    u64 dp = 0ULL;
    u64 blk = resolve_peer_blk_avail(PEER_WH_LEAF_VA, PEER_WH_MAGIC_NTSC, PEER_WH_MAGIC_PAL, 1u, 6u, &dp);
    if (!blk) return 0;
    u32 tick_off = ((const volatile struct wake_heal_hdr *)blk)->tick_off;
    if (tick_off < 0x40u || tick_off >= 0x10000u) return 0;
    return (wake_heal_tick_fn_t)(blk + (u64)tick_off);
}

__attribute__((noinline)) static int read_peer_scope_state(u32 *out_mode, u32 *out_commits) {
    if (out_mode)    *out_mode    = 0u;
    if (out_commits) *out_commits = 0u;
    u64 dp = 0ULL;
    if (!resolve_peer_blk_avail(PEER_SCOPE_LEAF_VA, PEER_SCOPE_MAGIC, PEER_SCOPE_MAGIC, 2u, 10u, &dp)) return 0;
    const volatile u32 *dw = (const volatile u32 *)dp;
    if (out_mode)    *out_mode    = dw[6];
    if (out_commits) *out_commits = dw[2];
    return 1;
}

static u32 read_scope_fc_active(u32 sm) {
    u32 mode = 0u, commits = 0u;
    if (!read_peer_scope_state(&mode, &commits)) return 0u;
    if (sm == 3u && (mode == 4u || mode == 5u || mode == 9u || mode == 10u)) return 1u;
    if (sm == 2u && (mode == 9u || mode == 10u)) return 1u;
    return 0u;
}

static u32 read_peer_ff60p_mode(void) {
    u64 dp = 0ULL;
    u64 blk = resolve_peer_blk_avail(PEER_FF60_LEAF_VA, PEER_FF60_MAGIC, PEER_FF60_MAGIC, 2u, 6u, &dp);
    if (!blk) return 0u;
    const volatile u32 *dw = (const volatile u32 *)dp;
    u32 m = (((const volatile struct hdr *)blk)->version >= 2u) ? dw[9] : dw[3];
    return (m <= 3u) ? m : 0u;
}

static u32 read_peer_mlut_mode(void) {
    const volatile u32 *dw = resolve_peer_dw(PEER_MLTR_LEAF_VA, PEER_MLTR_MAGIC, PEER_MLTR_MAGIC);
    if (!dw) return 0u;
    u32 m = dw[8];
    return (m <= 22u) ? m : 0u;
}

static u32 read_peer_pixel_shift_mode(void) {
    const volatile u32 *dw = resolve_peer_dw(PEER_PS_LEAF_VA, PEER_PS_MAGIC, PEER_PS_MAGIC);
    if (!dw) return 0u;
    u32 m = dw[17];
    return (m <= 2u) ? m : 0u;
}

static u32 read_peer_wake_heal_pending(void) {
    u64 dp = 0ULL;
    if (!resolve_peer_blk_avail(PEER_WH_LEAF_VA, PEER_WH_MAGIC_NTSC, PEER_WH_MAGIC_PAL, 1u, 6u, &dp)) return 0u;
    return (((const volatile u32 *)dp)[8] != 0u) ? 1u : 0u;
}

/* Lock-free Wave 19 stills_fx 64x48 Y8 Onion-Skin Ghost seqlock copy (0 torn reads, 0 page-fault risk!) */
__attribute__((noinline)) static int read_peer_sfx_ghost_copy(u8 out_y[64u * 48u], u32 *out_seq) {
    if (out_seq) *out_seq = 0u;
    const volatile u32 *dw = resolve_peer_dw(PEER_SFX_LEAF_VA, PEER_SFX_MAGIC, PEER_SFX_MAGIC);
    return xpan_read_ghost_seqlock(dw, out_y, out_seq);
}

/* Wave 19 Cinema Telemetry Pro + Ver. 2.01 DISP=NO_INFO read-only appFw.so model_data sampler
 * (prologue-guarded on verified Ver. 2.01 getters; zero-initialized QEMU .bss stays cleanly silent!) */
__attribute__((noinline)) static void read_cinema_telemetry_direct(u32 sm, u32 panel_kind, struct xpan_cinema_telem *out) {
    out->focal_mm      = 0u;
    out->aperture_x10  = 0u;
    out->apsc_mode     = 0u;
    out->focus_dist_mm = 0u;
    out->imager_temp_c = XPAN_TEMP_INVALID;
    out->board_temp_c  = XPAN_TEMP_INVALID;
    out->temp_warn     = 0u;
    out->batt_mv       = 0u;
    out->disp_mode     = 0u;
    if (H.base < 0x10000ULL) return;

    if (prologue_ok(H.base, CHP_GETTER_DISP_STILL_MON, G_CHP_DISP_SM, 5u)) {
        u32 is_evf = (panel_kind == 2u) ? 1u :
                     ((panel_kind == 1u) ? 0u :
                      ((*(const volatile u32 *)(H.base + CHP_OFF_DISPLAY_OUT)) == 0u ? 1u : 0u));
        u64 doff = is_evf ? ((sm == 3u) ? CHP_OFF_DISP_MOVIE_EVF : CHP_OFF_DISP_STILL_EVF)
                          : ((sm == 3u) ? CHP_OFF_DISP_MOVIE_MON : CHP_OFF_DISP_STILL_MON);
        out->disp_mode = *(const volatile u32 *)(H.base + doff);
    }
    u32 raw_focal = 0u;
    u16 raw_fno   = 0u;
    u32 cine_num  = 0u, cine_den = 0u;
    if (prologue_ok(H.base, CHP_GETTER_FOCAL_MM, G_CHP_FOCAL, 5u)) {
        raw_focal      = *(const volatile u32 *)(H.base + CHP_OFF_FOCAL_MM);
        out->apsc_mode = (*(const volatile u32 *)(H.base + CHP_OFF_APSC_MODE) != 0u) ? 1u : 0u;
    }
    if (prologue_ok(H.base, CHP_GETTER_APERTURE_FNO, G_CHP_FNO, 5u)) {
        raw_fno = *(const volatile u16 *)(H.base + CHP_OFF_APERTURE_FNO);
        if (raw_fno == 0u) {
            cine_num = *(const volatile u32 *)(H.base + CHP_OFF_CINE_IRIS);
            cine_den = *(const volatile u32 *)(H.base + CHP_OFF_CINE_IRIS_DEN);
        }
    }
    xpan_normalize_raw_telem(raw_focal, raw_fno, cine_num, cine_den,
                             &out->focal_mm, &out->aperture_x10);
    if (prologue_ok(H.base, CHP_GETTER_FOCUS_DIST_MM, G_CHP_FDIST, 5u)) {
        int fdist = *(const volatile int *)(H.base + CHP_OFF_FOCUS_DIST_MM);
        out->focus_dist_mm = (fdist < 0) ? 0u : (u32)fdist;
    }
    if (prologue_ok(H.base, CHP_GETTER_IMAGER_TEMP_C, G_CHP_TEMP, 5u)) {
        out->imager_temp_c = *(const volatile int *)(H.base + CHP_OFF_IMAGER_TEMP_C);
        out->board_temp_c  = *(const volatile int *)(H.base + CHP_OFF_BOARD_TEMP_C);
    }
    if (prologue_ok(H.base, CHP_GETTER_TEMP_STATE_BOX,  G_CHP_TEMP_BOX,  5u) &&
        prologue_ok(H.base, CHP_GETTER_TEMP_STATE_BATT, G_CHP_TEMP_BATT, 5u)) {
        u32 box_st  = *(const volatile u32 *)(H.base + CHP_OFF_TEMP_STATE_BOX);
        u32 batt_st = *(const volatile u32 *)(H.base + CHP_OFF_TEMP_STATE_BATT);
        out->temp_warn = xpan_decode_sony_temp_warn_201(box_st, batt_st);
    }
    if (prologue_ok(H.base, CHP_GETTER_BATT_VOLT_MV, G_CHP_BATT, 5u)) {
        out->batt_mv = *(const volatile u32 *)(H.base + CHP_OFF_BATT_VOLT_MV);
    }
}

/* Wave 24 Feature 3: Ver. 2.01 Live Active Proxy Recording reader (BKID 0x0276: 0x02860dc8 -> 0x07e65c38)
 * CRITICAL: 0u = PROXY_RECORDING_ON, 1u = OFF, 2u = INVALID -> requires boot-init self-pointer guard
 * at meta_va + 8 (0x07e65c48 == H.base + 0x07e65c40) so zeroed QEMU .bss NEVER false-triggers! */
__attribute__((noinline)) static u32 read_proxy_rec_on_direct(void) {
    if (H.base < 0x10000ULL) return 0u;
    if (!prologue_ok(H.base, APPFW_PROXY_REC_FN, G_PROXY_REC_FN, 5u)) return 0u;
    u64 meta_va = H.base + APPFW_PROXY_REC_META_OFF;
    if (*(const volatile u64 *)(meta_va + 8ULL) != meta_va) return 0u;
    return (*(const volatile u32 *)(H.base + APPFW_PROXY_REC_VAL_OFF) == 0u) ? 1u : 0u;
}

/* Wave 32.1: Detect live proxy_autogate_c2_v1 hook @ 0x03554ef4 + cave magic PRXG @ 0x01655a00 */
static u32 read_proxy_autogate_active(void) {
    if (H.base < 0x10000ULL) return 0u;
    u32 hook_w = *(const volatile u32 *)(H.base + 0x03554EF4ULL);
    if ((hook_w & 0xFC000000u) != 0x14000000u) return 0u;
    u32 magic = *(const volatile u32 *)(H.base + 0x01655A00ULL);
    return (magic == 0x47585250u /* PRXG */) ? 1u : 0u;
}

/* Wave 24 Feature 3: Ver. 2.01 Live Movie 120p / 100p Frame Rate detector (shutter_dial_v22 proven!) */
__attribute__((noinline)) static u32 read_movie_120p_direct(void) {
    if (H.base < 0x10000ULL) return 0u;
    if (!prologue_ok(H.base, APPFW_MOV_FMT_FN, G_MOV_FMT_FN, 5u) ||
        !prologue_ok(H.base, APPFW_FPS_FMT5_FN, G_FPS_FMT5_FN, 5u)) return 0u;
    u32 fmt = *(const volatile u32 *)(H.base + APPFW_MOV_FMT_OFF);
    if (fmt == 12u) fmt = *(const volatile u32 *)(H.base + APPFW_MOV_FMT_BAK_OFF);
    if (fmt < 5u || fmt >= 12u) return 0u;
    u32 idx = fmt - 5u;
    const volatile u32 *slot = (const volatile u32 *)(H.base + APPFW_FPS_FMT5_OFF + (u64)idx * 40ULL);
    u32 fps = slot[0];
    if (fps == 8u) fps = slot[2];
    return (fps == 5u || fps == 6u) ? 1u : 0u; /* 5=120p NTSC, 6=100p PAL */
}

/* Wave 31: Ver. 2.01 Live Movie Recording State reader (0x285C1E0 -> 0x7E54C38).
 * Values: 0=STANDBY (also zeroed QEMU .bss), 1=START_PROC, 2=RECORDING, 3=STOP_PROC, 4=START_DELAY. */
__attribute__((noinline)) static u32 read_rec_active_direct(void) {
    if (H.base < 0x10000ULL) return 0u;
    if (!prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) return 0u;
    u32 st = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
    return (st == 1u || st == 2u) ? 1u : 0u;
}

/* Wave 24 Feature 1: Lock-free focus_rack Hyperfocal Servo Lock + Live DoF peer reader (+0x0300) */
__attribute__((noinline)) static int probe_peer_hyp(struct w24_hyp_peer *out) {
    if (!out) return 0;
    const volatile u32 *dw = resolve_peer_dw(PEER_FCRK_LEAF_VA, PEER_FCRK_MAGIC, PEER_FCRK_MAGIC);
    if (!dw) return 0;
    const volatile struct w24_hyp_peer *p =
        (const volatile struct w24_hyp_peer *)((const volatile u8 *)dw + W24_HYPF_PEER_OFF);
    if (__atomic_load_n(&p->magic, __ATOMIC_ACQUIRE) != W24_HYPF_MAGIC || p->version != W24_HYPF_VERSION) return 0;
    const volatile u32 *sp = (const volatile u32 *)p;
    u32 *dp = (u32 *)out;
    for (u32 i = 0u; i < (u32)(sizeof(struct w24_hyp_peer) / 4u); i++) dp[i] = sp[i];
    return 1;
}

__attribute__((noinline)) static int probe_peer_ettr(struct w24_ettr_peer *out) {
    u64 dp = 0ULL;
    if (!out || !resolve_peer_blk_avail(PEER_SCOPE_LEAF_VA, PEER_SCOPE_MAGIC, PEER_SCOPE_MAGIC, 2u, 10u, &dp)) return 0;
    const volatile struct w24_ettr_peer *p = (const volatile struct w24_ettr_peer *)(dp + W24_ETTR_PEER_OFF);
    if (__atomic_load_n(&p->magic, __ATOMIC_ACQUIRE) != W24_ETTR_MAGIC ||
        p->version != W24_ETTR_VERSION || p->active == 0u) return 0;
    const volatile u32 *sp = (const volatile u32 *)p;
    u32 *dst = (u32 *)out;
    for (u32 i = 0u; i < (u32)(sizeof(struct w24_ettr_peer) / 4u); i++) dst[i] = sp[i];
    return 1;
}

/* Wave 24..33 Compact Table-Driven Lock-Free OffBitmap Peer Compositor Dispatcher (0 B RX cave!).
 * Covers all 11 standardized 6-arg OffBitmap peers (SLAT/ASTR/FFXL/GHST/AUDL/VITL/FIZC + Wave 33 UHDR/IBIS/UXER/ARCD). */
enum {
    XPAN_OB_ASTRO  = 0u,
    XPAN_OB_AUDIO  = 1u,
    XPAN_OB_VITALS = 2u,
    XPAN_OB_FIZ    = 3u,
    XPAN_OB_IBIS   = 4u,
    XPAN_OB_UXER   = 5u,
    XPAN_OB_UHDR   = 6u,
    XPAN_OB_SLATE  = 7u,
    XPAN_OB_GHOST  = 8u,
    XPAN_OB_FFX    = 9u,
    XPAN_OB_ARCADE = 10u,
    XPAN_OB_COUNT  = 11u
};

struct peer_offbmp_desc {
    u32 leaf_va;
    u32 magic;
};

static const struct peer_offbmp_desc XPAN_OB_PEERS[XPAN_OB_COUNT] = {
    { (u32)PEER_ASTRO_LEAF_VA,  PEER_ASTRO_MAGIC  }, /* 0: ASTRO  */
    { (u32)PEER_AUDIO_LEAF_VA,  PEER_AUDIO_MAGIC  }, /* 1: AUDIO  */
    { (u32)PEER_VITALS_LEAF_VA, PEER_VITALS_MAGIC }, /* 2: VITALS */
    { (u32)PEER_FIZ_LEAF_VA,    PEER_FIZ_MAGIC    }, /* 3: FIZ    */
    { (u32)PEER_IBIS_LEAF_VA,   PEER_IBIS_MAGIC   }, /* 4: IBIS   (Wave 33) */
    { (u32)PEER_UXER_LEAF_VA,   PEER_UXER_MAGIC   }, /* 5: UXER   (Wave 33) */
    { (u32)PEER_UHDR_LEAF_VA,   PEER_UHDR_MAGIC   }, /* 6: UHDR   (Wave 33) */
    { (u32)PEER_SLATE_LEAF_VA,  PEER_SLATE_MAGIC  }, /* 7: SLATE  */
    { (u32)PEER_GHOST_LEAF_VA,  PEER_GHOST_MAGIC  }, /* 8: GHOST  */
    { (u32)PEER_FFX_LEAF_VA,    PEER_FFX_MAGIC    }, /* 9: FFX    */
    { (u32)PEER_ARCADE_LEAF_VA, PEER_ARCADE_MAGIC }, /* 10: ARCADE (Wave 33 opt-in) */
};

__attribute__((noinline))
static peer_offbmp_render_fn_t probe_peer_offbmp_idx(u32 idx) {
    if (idx >= XPAN_OB_COUNT) return 0;
    u64 blk = resolve_peer_blk_avail((u64)XPAN_OB_PEERS[idx].leaf_va,
                                     XPAN_OB_PEERS[idx].magic, XPAN_OB_PEERS[idx].magic, 1u, 6u, 0);
    if (!blk) return 0;
    u32 e_hook = ((const volatile struct hdr *)blk)->e_hook;
    return e_hook ? (peer_offbmp_render_fn_t)(blk + (u64)e_hook) : 0;
}

/* Lock-free Wave 15/15.1 Peer Toast Mailbox poller:
 *   [0] focus_rack ('FCRK'), [1] mlut_ram ('MLTR'), [2] film_rolls ('FILM' + blk+0x34=='2BMT'):
 *   data+0x50: u32 toast_seq, +0x54: u32 toast_accent, +0x58: u32 toast_dur_ms, +0x5c: char toast_text[36] */
__attribute__((noinline)) static int read_w15_toast_mailbox(u32 idx, u32 *out_seq, u32 *out_accent, u32 *out_dur_ms, char out_text[36]) {
    u64 leaf_va = 0UL;
    u32 magic = 0u, feat_off = 0u, feat_magic = 0u;
    if (idx == 0u)      { leaf_va = PEER_FCRK_LEAF_VA; magic = PEER_FCRK_MAGIC; }
    else if (idx == 1u) { leaf_va = PEER_MLTR_LEAF_VA; magic = PEER_MLTR_MAGIC; }
    else if (idx == 2u) { leaf_va = PEER_FILM_LEAF_VA; magic = PEER_FILM_MAGIC; feat_off = 0x34u; feat_magic = PEER_FILM_MB_FEAT; }
    else return 0;

    const volatile u32 *dw = resolve_peer_dw_feat(leaf_va, magic, magic, feat_off, feat_magic);
    if (!dw) return 0;
    *out_seq    = dw[20]; /* +0x50 */
    *out_accent = dw[21]; /* +0x54 */
    *out_dur_ms = dw[22]; /* +0x58 */
    const volatile char *src = (const volatile char *)(dw + 23); /* +0x5c */
    for (u32 k = 0u; k < 35u; k++) {
        char c = src[k];
        out_text[k] = c;
        if (c == '\0') break;
    }
    out_text[35] = '\0';
    return 1;
}

/* Lock-free Wave 15.1 Focus Rack LiveView Armed HUD Pill poller ('FCRK' + blk+0x38=='2DUH'):
 *   data+0x100: u32 hud_active, +0x104: u32 hud_accent, +0x108: u32 hud_prog_pct (0..100 or 0xFFFFFFFFu),
 *   data+0x10c: char hud_text[36], +0x130: u32 hud_seq */
__attribute__((noinline)) static int read_fcrk_hud_pill(u32 *out_accent, u32 *out_prog_pct, u32 *out_seq, char out_text[36]) {
    const volatile u32 *dw = resolve_peer_dw_feat(PEER_FCRK_LEAF_VA, PEER_FCRK_MAGIC, PEER_FCRK_MAGIC,
                                                  0x38u, PEER_FCRK_HUD_FEAT);
    if (!dw || dw[64] == 0u) return 0;
    *out_accent   = dw[65]; /* +0x104 */
    *out_prog_pct = dw[66]; /* +0x108 */
    *out_seq      = dw[76]; /* +0x130 */
    const volatile char *src = (const volatile char *)(dw + 67); /* +0x10c */
    for (u32 k = 0u; k < 35u; k++) {
        char c = src[k];
        out_text[k] = c;
        if (c == '\0') break;
    }
    out_text[35] = '\0';
    return (out_text[0] != '\0') ? 1 : 0;
}

static int parse_hex(const char *s, u64 *out, const char **endp) {
    u64 v = 0UL; int any = 0;
    while (*s) {
        u32 dig;
        if (*s >= '0' && *s <= '9') dig = (u32)(*s - '0');
        else if (*s >= 'a' && *s <= 'f') dig = (u32)(*s - 'a' + 10);
        else if (*s >= 'A' && *s <= 'F') dig = (u32)(*s - 'A' + 10);
        else break;
        v = (v << 4u) | dig;
        any = 1; s++;
    }
    *out = v; *endp = s;
    return any;
}

static int ends_with(const char *line, u32 n, const char *suf, u32 sl) {
    if (n < sl) return 0;
    for (u32 i = 0u; i < sl; i++)
        if (line[n - sl + i] != suf[i]) return 0;
    return 1;
}

__attribute__((noinline)) static u64 find_libsencore_base(void) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_sc[]   = "/libsencore.so";
    volatile struct data *d = DATA();
    u64 cached_sc = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cached_sc) return cached_sc;

    long fd = sc3(56, -100, (long)s_maps, 0);
    if (fd < 0) return 0UL;

    u8 rbuf[512];
    char line[256];
    u32 ln = 0u; int over = 0;
    u64 sc_base = 0UL;

    for (;;) {
        long r = sc3(63, fd, (long)rbuf, sizeof(rbuf));
        if (r <= 0) break;
        for (long i = 0; i < r; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') {
                if (ln + 1u < sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            if (!over && ends_with(line, ln, s_sc, (u32)(sizeof(s_sc) - 1u))) {
                line[ln] = 0;
                u64 lo = 0UL, hi = 0UL, foff = 1UL;
                const char *p = line, *ep = 0;
                if (parse_hex(p, &lo, &ep) && *ep == '-') {
                    p = ep + 1;
                    if (parse_hex(p, &hi, &ep) && *ep == ' ' &&
                        ep[1] == 'r' && ep[3] == 'x' && ep[4] == 'p' && ep[5] == ' ') {
                        p = ep + 6;
                        if (parse_hex(p, &foff, &ep) && foff == 0UL && hi > lo && (lo & 0xfffUL) == 0UL) {
                            const volatile u8 *eh = (const volatile u8 *)lo;
                            if (eh[0] == 0x7fu && eh[1] == 'E' && eh[2] == 'L' && eh[3] == 'F') {
                                sc_base = lo;
                                break;
                            }
                        }
                    }
                }
            }
            ln = 0u; over = 0;
        }
        if (sc_base) break;
    }
    sc1(57, fd);
    if (sc_base) __atomic_store_n(&d->libsencore_base, sc_base, __ATOMIC_RELEASE);
    return sc_base;
}


/* Guarded dlsym wrapper (requires valid APPFW_DLSYM prologue + APPFW_DLSYM_GOT >= 0x10000) */
__attribute__((noinline))
static void *xpan_safe_dlsym(const char *sym) {
    if (H.base < 0x10000ULL) return 0;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)(0, sym);
}

/* =========================================================================
 * Wave 35 Strict 0-NAND Ver. 2.01 libInfraFsys.so XMP Sidecar + EXIF Film-Roll Worker
 * ========================================================================= */
#define XPAN_XMP_EXT_MAGIC   0x31504D58u /* 'XMP1' */
#define XPAN_XMP_EXT_BYTES   8192u
#define XPAN_FSYS_ATTR_ALL   0x80u
#define XPAN_FSYS_O_RDONLY   0x01u
#define XPAN_FSYS_O_WR_NEW   0x0Eu

struct xpan_xmp_ext {
    u32 magic, worker_state, xmp_written, xmp_skipped, xmp_err, fsys_avail, fsys_drv, playback_yields;
    u32 last_still_stat, poll_ticks;
    int snap_pitch_d10, snap_roll_d10;
    u32 snap_focal_35, snap_imu_valid, snap_latch_ticks;
    u32 c2_held, c2_fired;
    u64 c2_press_ms;
    void *fn[11]; /* 0:Mount 1:Drv 2:FF 3:FN 4:Open 5:Close 6:Write 7:Flush 8:FlushVol 9:Rename 10:Remove */
    char last_arw[96], cur_arw[96], cur_dir[32], tmp_path[112], xmp_path[112], xmp_buf[1536];
    u8   find_ctx[0xC30]; /* Strictly off stack (Fsys_FindFirst memsets 0xC28 B!) */
};
_Static_assert(sizeof(struct xpan_xmp_ext) <= XPAN_XMP_EXT_BYTES, "xpan_xmp_ext fits 8KB");

static const char *xpan_cl_stock_banner(u32 roll, u32 cl_val, u32 *out_accent, const char **out_pfx);
static const char *xpan_zstr_nth(const char *tbl, u32 idx, u32 count);

__attribute__((noinline))
static void xpan_sleep_ms(long ms) {
    struct { long s; long ns; } ts;
    ts.s = 0L; ts.ns = ms * 1000000L;
    (void)sc2(101, (long)&ts, 0L);
}

__attribute__((noinline))
static int xpan_str_cmp_lex(const char *a, const char *b) {
    while (*a && *b && *a == *b) { a++; b++; }
    return (int)(u8)(*a) - (int)(u8)(*b);
}

static inline void xpan_str_copy(char *dst, u32 cap, const char *src) {
    u32 n = xpan_xmp_put(dst, 0u, cap, src, 0);
    if (cap) dst[n] = '\0';
}

__attribute__((noinline))
static void xpan_fsys_init_api(struct xpan_xmp_ext *ext) {
    static const char syms_z[] =
        "Fsys_GetMountDrives\0" "Fsys_GetDriveLetter\0" "Fsys_FindFirst\0"
        "Fsys_FindNext\0"       "Fsys_Open\0"           "Fsys_Close\0"
        "Fsys_Write\0"          "Fsys_Flush\0"          "Fsys_FlushVolume\0"
        "Fsys_Rename\0"         "Fsys_Remove\0";
    /* Verified Ver. 2.01 appFw.so PLT deltas from 0x0165d000 (GOT = 0x05bc1008 + delta/2) */
    static const u16 k_pd[11] = {
        0u, 0x0660u, 0x0610u, 0x2550u, 0x13f0u, 0x2a20u, 0x0b20u, 0u, 0u, 0x2880u, 0x0a00u
    };
    for (u32 i = 0u; i < 11u; i++) {
        void *fp = xpan_safe_dlsym(xpan_zstr_nth(syms_z, i, 11u));
        u64 dlt = (u64)k_pd[i];
        if (!fp && dlt != 0ULL && H.base >= 0x10000ULL &&
            *(const volatile u32 *)(H.base + 0x0165d000ULL + dlt + 12ULL) == 0xD61F0220u &&
            *(const volatile u64 *)(H.base + 0x05bc1008ULL + (dlt >> 1u)) >= 0x10000ULL) {
            fp = (void *)(H.base + 0x0165d000ULL + dlt);
        }
        ext->fn[i] = fp;
    }
    /* Strict 0-NAND: require GetDriveLetter/FF/FN/Open/Close/Write/Rename; Mount/Flush/FlushVol optional */
    ext->fsys_avail = (ext->fn[1] && ext->fn[2] && ext->fn[3] &&
                       ext->fn[4] && ext->fn[5] && ext->fn[6] && ext->fn[9]) ? 1u : 0u;
}

__attribute__((noinline))
static int xpan_find_newest_arw_fsys(struct xpan_xmp_ext *ext, char drv, char *out_path, u32 cap) {
    typedef int (*ff_t)(const char *, u8, void *);
    typedef int (*fn_t)(void *);
    char pat[64];
    pat[0] = drv; pat[1] = ':'; pat[2] = '/';
    pat[3] = 'D'; pat[4] = 'C'; pat[5] = 'I'; pat[6] = 'M'; pat[7] = '/'; pat[8] = '*'; pat[9] = '\0';
    ext->cur_dir[0] = '\0';
    if (((ff_t)ext->fn[2])(pat, XPAN_FSYS_ATTR_ALL, ext->find_ctx) == 0) {
        for (u32 g = 0u; g < 256u; g++) {
            const char *nm = *(const char * const *)(const void *)(ext->find_ctx);
            if ((ext->find_ctx[0x26u] & 0x10u) != 0u && nm && nm[0] >= '1' && nm[0] <= '9') {
                u32 nl = 0u; while (nm[nl]) nl++;
                if (nl >= 8u && ((u8)nm[3] & ~0x20u) == 'M' && ((u8)nm[4] & ~0x20u) == 'S' &&
                    ((u8)nm[5] & ~0x20u) == 'D' && ((u8)nm[6] & ~0x20u) == 'C' && ((u8)nm[7] & ~0x20u) == 'F') {
                    if (!ext->cur_dir[0] || xpan_str_cmp_lex(nm, ext->cur_dir) > 0) {
                        xpan_str_copy(ext->cur_dir, sizeof(ext->cur_dir), nm);
                    }
                }
            }
            if (((fn_t)ext->fn[3])(ext->find_ctx) != 0) break;
        }
    }
    if (!ext->cur_dir[0]) return 0;
    u32 p = xpan_xmp_put(pat, 8u, sizeof(pat) - 3u, ext->cur_dir, 0);
    pat[p++] = '/'; pat[p++] = '*'; pat[p] = '\0';

    char best[32]; best[0] = '\0';
    if (((ff_t)ext->fn[2])(pat, XPAN_FSYS_ATTR_ALL, ext->find_ctx) == 0) {
        for (u32 g = 0u; g < 4096u; g++) {
            const char *nm = *(const char * const *)(const void *)(ext->find_ctx);
            if ((ext->find_ctx[0x26u] & 0x10u) == 0u && nm) {
                char chk[40];
                if (xpan_arw_to_xmp_path(nm, chk, sizeof(chk)) && (!best[0] || xpan_str_cmp_lex(nm, best) > 0)) {
                    xpan_str_copy(best, sizeof(best), nm);
                }
            }
            if (((fn_t)ext->fn[3])(ext->find_ctx) != 0) break;
        }
    }
    if (!best[0]) return 0;
    pat[p - 1u] = '\0';
    u32 op = xpan_xmp_put(out_path, 0u, cap, pat, 0);
    op = xpan_xmp_put(out_path, op, cap, best, 0);
    out_path[op] = '\0';
    return 1;
}

__attribute__((noinline))
static void xpan_emit_xmp_fsys(struct xpan_xmp_ext *ext, char drv, const char *arw_path,
                               u32 crop_idx, const char *film_tag) {
    typedef int (*op_t)(const char *, void **, u32);
    typedef int (*cl_t)(void *);
    typedef int (*wr_t)(void *, const void *, int);
    typedef int (*rn_t)(const char *, const char *);
    typedef int (*rm_t)(const char *);
    if (!xpan_arw_to_xmp_path(arw_path, ext->xmp_path, sizeof(ext->xmp_path))) return;
    const char *base_xmp = xpan_fsys_basename_only(ext->xmp_path);
    if (!base_xmp) return;
    void *h = 0;
    if (((op_t)ext->fn[4])(ext->xmp_path, &h, XPAN_FSYS_O_RDONLY) == 0 && h) {
        (void)((cl_t)ext->fn[5])(h);
        ext->xmp_skipped++;
        return;
    }
    u32 xml_len = xpan_format_xmp_sidecar_upright(ext->xmp_buf, sizeof(ext->xmp_buf), crop_idx, film_tag,
                                                  ext->snap_pitch_d10, ext->snap_roll_d10,
                                                  ext->snap_focal_35, (int)ext->snap_imu_valid);
    if (!xml_len) return;
    u32 dlen = (u32)(base_xmp - ext->xmp_path);
    if (dlen + 16u >= sizeof(ext->tmp_path)) return;
    for (u32 i = 0u; i < dlen; i++) ext->tmp_path[i] = ext->xmp_path[i];
    u32 tp = xpan_xmp_put(ext->tmp_path, dlen, sizeof(ext->tmp_path), "XPAN_TMP.XMP", 0);
    ext->tmp_path[tp] = '\0';
    if (((op_t)ext->fn[4])(ext->tmp_path, &h, XPAN_FSYS_O_WR_NEW) != 0 || !h) { ext->xmp_err++; return; }
    int wr = ((wr_t)ext->fn[6])(h, ext->xmp_buf, (int)xml_len);
    if (ext->fn[7]) (void)((cl_t)ext->fn[7])(h);
    (void)((cl_t)ext->fn[5])(h);
    if (wr != (int)xml_len || ((rn_t)ext->fn[9])(ext->tmp_path, base_xmp) != 0) {
        if (ext->fn[10]) (void)((rm_t)ext->fn[10])(ext->tmp_path);
        ext->xmp_err++;
        return;
    }
    if (ext->fn[8]) (void)((int (*)(char))ext->fn[8])(drv);
    ext->xmp_written++;
}

__attribute__((noinline))
static int xpan_sample_imu_upright(int *out_pitch, int *out_roll, u32 *out_f35) {
    if (H.base < 0x10000ULL) return 0;
    if (!prologue_ok(H.base, APPFW_GETTER_PITCH,   G_PITCH,   5u) ||
        !prologue_ok(H.base, APPFW_GETTER_ROLL,    G_ROLL,    5u) ||
        !prologue_ok(H.base, APPFW_GETTER_IMU_INV, G_IMU_INV, 5u)) return 0;
    u32 inv = *(const volatile u32 *)(H.base + APPFW_IMU_INV_OFF);
    int pv  = *(const volatile int *)(H.base + APPFW_PITCH_OFF);
    int rv  = *(const volatile int *)(H.base + APPFW_ROLL_OFF);
    u32 raw_f10 = prologue_ok(H.base, CHP_GETTER_FOCAL_MM, G_CHP_FOCAL, 5u)
                ? *(const volatile u32 *)(H.base + CHP_OFF_FOCAL_MM) : 0u;
    u32 apsc = (*(const volatile u32 *)(H.base + CHP_OFF_APSC_MODE) != 0u) ? 1u : 0u;
    return xpan_normalize_imu_and_focal(pv, rv, inv, raw_f10, apsc, out_pitch, out_roll, out_f35);
}

static u64 xpan_now_ms(volatile struct data *d);
u32 xpan_toggle_surround_view(void);

#ifndef HOST_TEST
static int xpan_infra_key_held_ro(u64 cfg_tbl, u32 n_keys, u64 cache_tbl, u32 key_code) {
    if (cfg_tbl < 0x10000ULL || cache_tbl < 0x10000ULL || n_keys == 0u || n_keys > 2048u) return 0;
    int lo = 0, hi = (int)n_keys - 1;
    while (lo <= hi) {
        int mid = lo + ((hi - lo) >> 1);
        u32 kc = *(const volatile u32 *)(cfg_tbl + (u64)(u32)mid * 0x30ULL + 0x08ULL);
        if (kc == key_code) {
            u32 st = *(const volatile u32 *)(cache_tbl + (u64)(u32)mid * 0x2CULL + 0x08ULL);
            return (((st + 0x80000004u) > 3u) && st == 1u) ? 1 : 0;
        }
        if (kc < key_code) lo = mid + 1;
        else               hi = mid - 1;
    }
    return 0;
}

static u64 resolve_libobj_base(void);
static u32 xpan_read_c2_held_ro(void) {
    u64 lb = resolve_libobj_base();
    if (lb < 0x10000ULL) return 0u;
    if (!prologue_ok(lb, LIBOBJ_INFRA_GETINST,  G_INFRA_GETINST,  8u) ||
        !prologue_ok(lb, LIBOBJ_INFRA_FINDIDX,  G_INFRA_FINDIDX,  8u) ||
        !prologue_ok(lb, LIBOBJ_INFRA_GETCACHE, G_INFRA_GETCACHE, 8u)) return 0u;
    u64 inst = *(const volatile u64 *)(lb + LIBOBJ_INFRA_INST_PTR);
    if (inst < 0x10000ULL) return 0u;
    u64 cfg_tbl   = *(const volatile u64 *)(inst + 0x20ULL);
    u32 n_keys    = *(const volatile u32 *)(inst + 0x2CULL);
    u64 cache_tbl = *(const volatile u64 *)(inst + 0x38ULL);
    return (xpan_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, XPAN_PHY_KEY_DELETE) ||
            xpan_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, XPAN_PHY_KEY_CUSTOM2)) ? 1u : 0u;
}
#endif

static void *xpan_xmp_worker_main(void *arg) {
    (void)arg;
    volatile struct data *d = DATA();
    struct xpan_xmp_ext *ext = (struct xpan_xmp_ext *)(void *)__atomic_load_n(&d->xmp_ext_ptr, __ATOMIC_ACQUIRE);
    if (!ext || ext->magic != XPAN_XMP_EXT_MAGIC) return 0;
    __atomic_store_n(&ext->worker_state, 2u, __ATOMIC_RELEASE);
    xpan_fsys_init_api(ext);

    int seeded = 0;
    for (;;) {
        if (H.base < 0x10000ULL ||
            *(const volatile u64 *)(H.base + XPAN_LEAF_VA + 0xA8ULL) != ((u64)(const void *)&H + 0x40ULL)) break;
        u32 sm = read_sysmode_direct();
        if (sm == 4u) { ext->playback_yields++; xpan_sleep_ms(100L); continue; }
        u32 crop = __atomic_load_n(&d->crop_ratio, __ATOMIC_ACQUIRE);
        if (crop == 0u || crop >= XPAN_CROP_COUNT || sm != 2u || read_rec_active_direct() != 0u) {
            ext->c2_held = 0u; ext->c2_fired = 0u;
            seeded = 0; xpan_sleep_ms(100L); continue;
        }
        u32 st = prologue_ok(H.base, APPFW_GETTER_STILL_STAT, G_STILL_STAT, 5u)
                 ? *(const volatile u32 *)(H.base + APPFW_STILL_STAT_OFF) : 0u;
        {
            u32 sid_w = read_active_screen_id();
            u32 lv_ok = (st == 0u && xpan_liveview_panel_aspect(sid_w, 0, 0) != 0u) ? 1u : 0u;
            u32 c2_dn = lv_ok ? xpan_read_c2_held_ro() : 0u;
            if (xpan_surround_c2_step(lv_ok, c2_dn, xpan_now_ms(d), &ext->c2_held, &ext->c2_fired, &ext->c2_press_ms)) {
                (void)xpan_toggle_surround_view();
            }
        }
        int shot_start = (ext->last_still_stat == 0u && st != 0u);
        int shot_done  = (ext->last_still_stat != 0u && st == 0u);
        ext->last_still_stat = st;
        ext->poll_ticks++;
        if (shot_start || (st == 0u && ext->snap_latch_ticks == 0u)) {
            int pv = 0, rv = 0; u32 f35 = 35u;
            if (xpan_sample_imu_upright(&pv, &rv, &f35)) {
                ext->snap_pitch_d10 = pv; ext->snap_roll_d10 = rv;
                ext->snap_focal_35 = f35; ext->snap_imu_valid = 1u;
                if (shot_start) ext->snap_latch_ticks = 30u;
            }
        } else if (ext->snap_latch_ticks > 0u) {
            ext->snap_latch_ticks--;
        }
        if (st == 0u && ext->fsys_avail && (!seeded || shot_done || (ext->poll_ticks & 7u) == 0u)) {
            const volatile u8 *mslots = (*(const volatile u32 *)(H.base + FSYS_V201_GETTER_MEDIA_SLOTS) == 0xd002af80u)
                ? (const volatile u8 *)(H.base + FSYS_V201_MEDIA_SLOTS_OFF) : (const volatile u8 *)0;
            char drv = xpan_fsys_probe_sd_drive_slots(
                (int (*)(const char *))ext->fn[1],
                (u32 (*)(void))ext->fn[0], mslots);
            ext->fsys_drv = (u32)(u8)drv;
            if (drv != 0 && xpan_find_newest_arw_fsys(ext, drv, ext->cur_arw, sizeof(ext->cur_arw))) {
                if (!seeded) {
                    xpan_str_copy(ext->last_arw, sizeof(ext->last_arw), ext->cur_arw);
                    seeded = 1;
                } else if (xpan_str_cmp_lex(ext->cur_arw, ext->last_arw) > 0) {
                    u32 fr_ok = 0u, fr_f = 0u, fr_e = 0u, fr_last = 0u, fr_a = 0u, fr_x = 0u;
                    int has_fr = read_peer_state(XPAN_PEER_FILM, &fr_ok, &fr_f, &fr_e, &fr_last, &fr_a, &fr_x);
                    u32 roll = (has_fr && fr_last <= 2u) ? fr_last : 0u;
                    u32 cl_inh = 1u, cl_val = read_creative_look_direct(&cl_inh), acc = 0u;
                    const char *ftag = (cl_inh == 0u && cl_val <= 18u) ? xpan_cl_stock_banner(roll, cl_val, &acc, 0) : 0;
                    if (!ftag || !ftag[0]) ftag = (roll == 1u) ? "FUJI FILM" : ((roll == 2u) ? "KODAK FILM" : "SONY STOCK");
                    xpan_emit_xmp_fsys(ext, drv, ext->cur_arw, crop, ftag);
                    ext->snap_latch_ticks = 0u;
                    xpan_str_copy(ext->last_arw, sizeof(ext->last_arw), ext->cur_arw);
                }
            }
        }
        xpan_sleep_ms(100L);
    }
    __atomic_store_n(&d->xmp_ext_ptr, 0ULL, __ATOMIC_RELEASE);
    __atomic_store_n(&ext->worker_state, 0u, __ATOMIC_RELEASE);
    (void)sc2(215, (long)(u64)ext, (long)XPAN_XMP_EXT_BYTES);
    return 0;
}

__attribute__((noinline))
static void xpan_ensure_xmp_worker(volatile struct data *d) {
    if (H.base < 0x10000ULL || *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000ULL) return;
    if (__atomic_load_n(&d->xmp_ext_ptr, __ATOMIC_ACQUIRE) != 0ULL) return;
    long m = sc6(222, 0, (long)XPAN_XMP_EXT_BYTES, 3, 0x22, -1, 0);
    if (m < 0 || (u64)m < 0x10000ULL) return;
    struct xpan_xmp_ext *ext = (struct xpan_xmp_ext *)(void *)m;
    for (u32 i = 0u; i < XPAN_XMP_EXT_BYTES; i++) ((u8 *)ext)[i] = 0u;
    ext->magic = XPAN_XMP_EXT_MAGIC; ext->worker_state = 1u;
    u64 expected = 0ULL;
    if (!__atomic_compare_exchange_n(&d->xmp_ext_ptr, &expected, (u64)ext, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        (void)sc2(215, m, (long)XPAN_XMP_EXT_BYTES); return;
    }
    typedef int (*pai_t)(void *); typedef int (*pas_t)(void *, int);
    typedef int (*pc_t)(u64 *, const void *, void *(*)(void *), void *);
    pai_t fi = (pai_t)xpan_safe_dlsym("pthread_attr_init");
    pas_t fs = (pas_t)xpan_safe_dlsym("pthread_attr_setdetachstate");
    pai_t fd = (pai_t)xpan_safe_dlsym("pthread_attr_destroy");
    pc_t  fc = (pc_t)xpan_safe_dlsym("pthread_create");
    if (!fc) { __atomic_store_n(&d->xmp_ext_ptr, 0ULL, __ATOMIC_RELEASE); (void)sc2(215, m, (long)XPAN_XMP_EXT_BYTES); return; }
    u64 attr[16]; for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
    if (fi) (void)fi(attr);
    if (fs) (void)fs(attr, 1);
    u64 tid = 0ULL;
    int rc = fc(&tid, fi ? (const void *)attr : 0, xpan_xmp_worker_main, 0);
    if (fd) (void)fd(attr);
    if (rc != 0) { __atomic_store_n(&d->xmp_ext_ptr, 0ULL, __ATOMIC_RELEASE); (void)sc2(215, m, (long)XPAN_XMP_EXT_BYTES); }
}

static int resolve_sencore_hal(alloc_t *out_al, free_t *out_fr, xfer_t *out_xf, ccache_t *out_cc) {
    static const char s_al[] = "_Z9dmm_allocjPj";
    static const char s_fr[] = "_Z8dmm_freej";
    static const char s_xf[] = "sen_dma_transfer";
    static const char s_cc[] = "_Z20sen_control_cache_cpimj";
    u64 sc = find_libsencore_base();
    if (sc &&
        prologue_ok(sc, LIBSC_DMM_ALLOC, G_SC_ALLOC, 8u) &&
        prologue_ok(sc, LIBSC_DMM_FREE,  G_SC_FREE,  8u) &&
        prologue_ok(sc, LIBSC_DMA_XFER,  G_SC_XFER,  8u) &&
        prologue_ok(sc, LIBSC_CCACHE,    G_SC_CCACHE, 8u)) {
        *out_al = (alloc_t)(sc + LIBSC_DMM_ALLOC);
        *out_fr = (free_t)(sc + LIBSC_DMM_FREE);
        *out_xf = (xfer_t)(sc + LIBSC_DMA_XFER);
        *out_cc = (ccache_t)(sc + LIBSC_CCACHE);
        return 1;
    }
    *out_al = (alloc_t)xpan_safe_dlsym(s_al);
    *out_fr = (free_t)xpan_safe_dlsym(s_fr);
    *out_xf = (xfer_t)xpan_safe_dlsym(s_xf);
    *out_cc = (ccache_t)xpan_safe_dlsym(s_cc);
    return (*out_al && *out_fr && *out_xf && *out_cc) ? 1 : 0;
}

static inline void sleep_20ms(void) { xpan_sleep_ms(20L); }

/* Synthesize runtime 0x01xxxxxx labels for leaf 0x5a31d60 ("Pano Crop") and rows 1531..1533.
   CRITICAL: ONLY writes to appFw.so RELRO slots (XPAN_LABELS[k].va_a / va_b). NEVER writes to pb_block! */
__attribute__((noinline)) static u32 label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;

    u64 a = (u64)xpan_safe_dlsym(s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    __atomic_store_n(&d->libobj_base, lb, __ATOMIC_RELEASE);

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 3u;

    for (u32 pass = 0u; pass < 2u; pass++) {
        const u8 *tbl = pass ? (const u8 *)HUD_LABELS : (const u8 *)XPAN_LABELS;
        u32 stride    = pass ? (u32)sizeof(HUD_LABELS[0]) : (u32)sizeof(XPAN_LABELS[0]);
        u32 cnt       = pass ? HUD_NLABELS : XPAN_NLABELS;
        for (u32 k = 0u; k < cnt; k++) {
            const u32 *e = (const u32 *)(const void *)(tbl + k * stride);
            u32 va = *(const volatile u32 *)(H.base + e[0]);
            u32 vb = *(const volatile u32 *)(H.base + e[1]);
            if (!(va == e[2] || (va >> 24u) == 1u) || !(vb == e[3] || (vb >> 24u) == 1u)) return 4u;
        }
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;

    u32 code = 1u;
    for (u32 pass = 0u; pass < 2u && code == 1u; pass++) {
        const u8 *tbl      = pass ? (const u8 *)HUD_LABELS : (const u8 *)XPAN_LABELS;
        u32 stride         = pass ? (u32)sizeof(HUD_LABELS[0]) : (u32)sizeof(XPAN_LABELS[0]);
        u32 cnt            = pass ? HUD_NLABELS : XPAN_NLABELS;
        volatile u64 *recs = pass ? d->rec_hud : d->rec;
        for (u32 k = 0u; k < cnt && code == 1u; k++) {
            const u32 *e = (const u32 *)(const void *)(tbl + k * stride);
            const char *txt = (const char *)(tbl + k * stride + 16u);
            int id = ((mktext_t)(lb + LIBOBJ_MKTEXT))((void *)table, txt, (void *)&recs[2u * k]);
            if (id == -1 || ((u32)id >> 24u) != 1u) { code = 3u; break; }
            if (pass == 0u && k == 0u) d->label_id = (u32)id;
            volatile u32 v = (u32)id;
            if (sc4(68, fd, (long)&v, 4, (long)(H.base + e[0])) != 4 ||
                sc4(68, fd, (long)&v, 4, (long)(H.base + e[1])) != 4) {
                code = 5u;
            }
        }
    }
    sc1(57, fd);
    return code;
}

static u64 resolve_libobj_base(void) {
    volatile struct data *d = DATA();
    u64 lb = __atomic_load_n(&d->libobj_base, __ATOMIC_ACQUIRE);
    if (lb && (lb & 0xfffUL) == 0UL) return lb;
    if (H.base < 0x10000ULL) return 0UL;
    u64 got_draw = *(const volatile u64 *)(H.base + APPFW_DRAW_FB_GOT);
    if (got_draw > LIBOBJ_DRAW_FB) {
        u64 cand = got_draw - LIBOBJ_DRAW_FB;
        if ((cand & 0xfffUL) == 0UL && prologue_ok(cand, LIBOBJ_DRAW_FB, G_DRAW_FB, 8u)) {
            __atomic_store_n(&d->libobj_base, cand, __ATOMIC_RELEASE);
            return cand;
        }
    }
    return 0UL;
}
#else
static u32 sysmode(void)             { return host_sysmode(); }
static u32 read_sysmode_direct(void) { return host_sysmode(); }
static u32 read_active_screen_id(void) { return host_active_screen_id(); }
static void request_appfw_redraw(void) { host_request_redraw(); DATA()->wakeup_calls++; }
static void sleep_20ms(void)         { host_sleep_retry(); }
static u32 label_make(void)          { return (u32)host_label_make(); }
static u64 read_monotonic_ms(void)   { return host_monotonic_ms(); }
static u32 read_creative_look_direct(u32 *out_inh) { return host_creative_look(out_inh); }
static int read_peer_state(u32 peer_id, u32 *out_ok, u32 *out_fail, u32 *out_err,
                           u32 *out_last, u32 *out_alias, u32 *out_extra) {
    return host_peer_state(peer_id, out_ok, out_fail, out_err, out_last, out_alias, out_extra);
}
static int probe_peer_frame_guides(u32 *out_guide_mode, u32 *out_matte_mode, u32 *out_grid_mode,
                                   u32 *out_change_seq, u32 *out_change_kind,
                                   fg_render_fn_t *out_fn) {
    return host_fg_probe(out_guide_mode, out_matte_mode, out_grid_mode, out_change_seq, out_change_kind, out_fn);
}
static wake_heal_tick_fn_t probe_wake_heal(void) { return 0; }
static u32 read_scope_fc_active(u32 sm) { return host_scope_fc_active(sm); }
static int read_peer_scope_state(u32 *out_mode, u32 *out_commits) {
    return host_scope_state(out_mode, out_commits);
}
static u32 read_peer_ff60p_mode(void) { return host_ff60p_mode(); }
static u32 read_peer_mlut_mode(void)  { return host_mlut_mode(); }
static u32 read_peer_pixel_shift_mode(void) { return host_pixel_shift_mode(); }
static u32 read_peer_wake_heal_pending(void) { return host_wake_heal_pending(); }
static int read_w15_toast_mailbox(u32 idx, u32 *out_seq, u32 *out_accent, u32 *out_dur_ms, char out_text[36]) {
    return host_w15_toast_mailbox(idx, out_seq, out_accent, out_dur_ms, out_text);
}
static int read_fcrk_hud_pill(u32 *out_accent, u32 *out_prog_pct, u32 *out_seq, char out_text[36]) {
    return host_fcrk_hud_pill(out_accent, out_prog_pct, out_seq, out_text);
}
static int read_peer_sfx_ghost_copy(u8 out_y[64u * 48u], u32 *out_seq) {
    const u8 *p = 0;
    if (!host_sfx_ghost(&p, out_seq) || !p) return 0;
    for (u32 i = 0u; i < 64u * 48u; i++) out_y[i] = p[i];
    return 1;
}
static void read_cinema_telemetry_direct(u32 sm, u32 panel_kind, struct xpan_cinema_telem *out) {
    host_cinema_telem(sm, panel_kind, out);
}
static u32 read_proxy_rec_on_direct(void)   { return host_proxy_rec_on(); }
static u32 read_proxy_autogate_active(void) { return host_proxy_autogate_on(); }
static u32 read_movie_120p_direct(void)     { return host_movie_120p_active(); }
static u32 read_rec_active_direct(void)   { return host_rec_active(); }
static int probe_peer_hyp(struct w24_hyp_peer *out)   { return host_peer_hyp(out); }
static int probe_peer_ettr(struct w24_ettr_peer *out) { return host_peer_ettr(out); }
enum {
    XPAN_OB_ASTRO  = 0u,
    XPAN_OB_AUDIO  = 1u,
    XPAN_OB_VITALS = 2u,
    XPAN_OB_FIZ    = 3u,
    XPAN_OB_IBIS   = 4u,
    XPAN_OB_UXER   = 5u,
    XPAN_OB_UHDR   = 6u,
    XPAN_OB_SLATE  = 7u,
    XPAN_OB_GHOST  = 8u,
    XPAN_OB_FFX    = 9u,
    XPAN_OB_ARCADE = 10u,
    XPAN_OB_COUNT  = 11u
};
static peer_offbmp_render_fn_t probe_peer_offbmp_idx(u32 idx) {
    switch (idx) {
        case XPAN_OB_ASTRO:  return host_peer_astro();
        case XPAN_OB_AUDIO:  return host_peer_audio();
        case XPAN_OB_VITALS: return host_peer_vitals();
        case XPAN_OB_FIZ:    return host_peer_fiz();
        case XPAN_OB_IBIS:   return host_peer_ibis();
        case XPAN_OB_UXER:   return host_peer_uxer();
        case XPAN_OB_UHDR:   return host_peer_uhdr();
        case XPAN_OB_SLATE:  return host_peer_slate();
        case XPAN_OB_GHOST:  return host_peer_ghost();
        case XPAN_OB_FFX:    return host_peer_ffx();
        case XPAN_OB_ARCADE: return host_peer_arcade();
        default:             return 0;
    }
}
#endif

static void ensure_labels(void) {
    volatile struct data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 expected = 0u;
    if (__atomic_compare_exchange_n(&d->label, &expected, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 res = label_make();
        __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
    }
}

/* =========================================================================
 * Live Suite State Watcher & Toast Message Formatter (0 DMA, 0 Syscalls on Idle)
 * ========================================================================= */

__attribute__((noinline)) static void xpan_queue_toast_prio(volatile struct data *d, const char *msg, u32 accent, u32 dur_ms, u32 prio) {
    if (!msg || msg[0] == '\0') return;
    /* Do not allow a P2 INFO toast to clobber an active/pending P0 WARN,
     * nor allow a P1 ACTION to clobber a P0 WARN queued in the same frame! */
    if (d->active_toast_prio == UX_PRIO_WARN &&
        ((d->toast_pending && prio > UX_PRIO_WARN) ||
         (d->toast_active && prio >= UX_PRIO_INFO))) {
        return;
    }
    u32 i = 0u;
    while (i < UXMB_TEXT_CAP - 1u && msg[i] != '\0') {
        d->active_toast_text[i] = msg[i];
        if (i < 35u) d->toast_text[i] = msg[i];
        i++;
    }
    d->active_toast_text[i] = '\0';
    d->toast_text[(i < 35u) ? i : 35u] = '\0';
    d->toast_accent      = (accent <= XPAN_ACCENT_SLATE) ? accent : XPAN_ACCENT_CYAN;
    d->toast_dur_ms      = (dur_ms == 0u) ? ux_default_dur_ms(prio) : dur_ms;
    d->active_toast_prio = prio;
    d->toast_pending     = 1u;
    d->toast_triggers++;
}

static void xpan_queue_toast(volatile struct data *d, const char *msg, u32 accent, u32 dur_ms) {
    u32 prio = (accent == XPAN_ACCENT_WARN) ? UX_PRIO_WARN : UX_PRIO_ACTION;
    xpan_queue_toast_prio(d, msg, accent, dur_ms, prio);
}

/* Drain highest-priority unconsumed message from Wave 23A shared UXMB v1 ring bus (H.data + 0xDA0).
 * Wave 31 Subtlety #2 (Zero-Distraction Rolling): while rec_active != 0, suppress UX_PRIO_INFO
 * passive chatter while IMMEDIATELY passing UX_PRIO_ACTION, UX_PRIO_WARN, and UX_PRIO_CRIT! */
static int xpan_poll_uxmb_bus_rec(volatile struct data *d, u32 rec_active) {
    volatile struct ux_toast_bus *bus = &d->ux_bus;
    if (__atomic_load_n(&bus->magic, __ATOMIC_ACQUIRE) == 0u) {
        if (__atomic_exchange_n(&bus->lock, 1u, __ATOMIC_ACQUIRE) == 0u) {
            if (bus->magic == 0u) {
                bus->version     = UXMB_VERSION;
                bus->active_prio = 0xFFu;
                __atomic_store_n(&bus->magic, UXMB_MAGIC, __ATOMIC_RELEASE);
            }
            __atomic_store_n(&bus->lock, 0u, __ATOMIC_RELEASE);
        }
    }
    u32 wseq = __atomic_load_n(&bus->write_seq, __ATOMIC_ACQUIRE);
    u32 rseq = __atomic_load_n(&bus->read_seq, __ATOMIC_ACQUIRE);
    if (wseq == rseq) return 0;

    int got = 0;
    u32 best_prio = 0xFFu, best_seq = 0u, best_acc = UX_ACCENT_CYAN, best_dur = 1500u;
    u32 best_src = 0u;
    u32 suppressed = 0u;
    char best_txt[UXMB_TEXT_CAP];
    best_txt[0] = '\0';

    if (__atomic_exchange_n(&bus->lock, 1u, __ATOMIC_ACQUIRE) == 0u) {
        u32 cur_r = bus->read_seq;
        u32 cur_w = bus->write_seq;
        u32 chosen_k = 0xFFu;
        for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
            u32 sseq = bus->slots[k].seq;
            if (sseq > cur_r) {
                u32 sp = bus->slots[k].prio;
                if (rec_active != 0u && sp >= UX_PRIO_INFO) {
                    suppressed++;
                    continue;
                }
                if (chosen_k == 0xFFu || sp < best_prio || (sp == best_prio && sseq > best_seq)) {
                    chosen_k  = k;
                    best_prio = sp;
                    best_seq  = sseq;
                }
            }
        }
        if (chosen_k != 0xFFu) {
            volatile struct ux_toast_slot *s = &bus->slots[chosen_k];
            best_acc = s->accent;
            best_dur = s->dur_ms;
            best_src = s->source_id;
            for (u32 i = 0u; i < UXMB_TEXT_CAP; i++) {
                best_txt[i] = s->text[i];
                if (best_txt[i] == '\0') break;
            }
            best_txt[UXMB_TEXT_CAP - 1u] = '\0';
            got = (best_txt[0] != '\0');
        }
        __atomic_store_n(&bus->read_seq, cur_w, __ATOMIC_RELEASE);
        __atomic_store_n(&bus->lock, 0u, __ATOMIC_RELEASE);
    }
    if (suppressed != 0u) d->toast_rec_suppressed += suppressed;
    if (got) {
        /* Wave 33.2 Round 3B: Default-ON Cinema Overlays!
         * Any user feature action (non-swipe UX_PRIO_ACTION) clears swipe_clean_mute
         * so newly enabled overlays show IMMEDIATELY without waiting for a swipe left. */
        if (best_prio == UX_PRIO_ACTION && best_src != 32u) {
            __atomic_store_n(&d->swipe_clean_mute, 0u, __ATOMIC_RELEASE);
        }
        xpan_queue_toast_prio(d, best_txt, best_acc, best_dur, best_prio);
    }
    return got;
}

static int xpan_poll_uxmb_bus(volatile struct data *d) {
    return xpan_poll_uxmb_bus_rec(d, 0u);
}

/* Compact NUL-separated string table selector (saves >1.1 KB of dead zero padding in .rodata!) */
__attribute__((noinline))
static const char *xpan_zstr_nth(const char *tbl, u32 idx, u32 count) {
    if (idx >= count) return 0;
    while (idx > 0u) {
        while (*tbl != '\0') tbl++;
        tbl++;
        idx--;
    }
    return tbl;
}

/* Wave 39: Unified Leica-clean middot (" · ") prefix/suffix toast joiner.
 * Reclaims ~750 B of duplicated prefix .rodata AND uses genuine UTF-8 middot (glyph 43)! */
__attribute__((noinline)) static void xpan_qtoast_join(
    volatile struct data *d, const char *lhs, const char *rhs,
    u32 accent, u32 dur_ms, u32 prio)
{
    if (!lhs || !lhs[0]) return;
    char buf[UXMB_TEXT_CAP];
    u32 p = 0u;
    while (*lhs && p + 1u < UXMB_TEXT_CAP) buf[p++] = *lhs++;
    if (rhs && rhs[0] && p + 5u < UXMB_TEXT_CAP) {
        buf[p++] = ' '; buf[p++] = (char)0xC2u; buf[p++] = (char)0xB7u; buf[p++] = ' ';
        while (*rhs && p + 1u < UXMB_TEXT_CAP) buf[p++] = *rhs++;
    }
    buf[p] = '\0';
    xpan_queue_toast_prio(d, buf, accent, dur_ms, prio);
}

__attribute__((noinline)) static void xpan_qev_join(
    volatile struct data *d, const char *lhs, const char *rhs, u32 acc)
{
    xpan_qtoast_join(d, lhs, rhs, acc, XPAN_TOAST_EVENT_MS,
                     (acc == XPAN_ACCENT_WARN) ? UX_PRIO_WARN : UX_PRIO_ACTION);
}

__attribute__((noinline)) static void xpan_qev_crop(volatile struct data *d, u32 cur_mode) {
    char raw[36], buf[UXMB_TEXT_CAP];
    xpan_format_crop_toast(raw, cur_mode);
    u32 p = 0u;
    for (u32 i = 0u; raw[i] != '\0' && p + 1u < UXMB_TEXT_CAP; i++) {
        if (raw[i] == ' ' && raw[i + 1u] == '*' && raw[i + 2u] == ' ' && p + 4u < UXMB_TEXT_CAP) {
            buf[p++] = ' '; buf[p++] = (char)0xC2u; buf[p++] = (char)0xB7u; buf[p++] = ' ';
            i += 2u;
        } else {
            buf[p++] = raw[i];
        }
    }
    buf[p] = '\0';
    xpan_qtoast_join(d, buf, 0, XPAN_ACCENT_CYAN, XPAN_TOAST_EVENT_MS, UX_PRIO_ACTION);
}

__attribute__((noinline)) static u32 xpan_cl_roll_slot(u32 cl_val) {
    if (cl_val == 4u) return 0u;
    if (cl_val == 5u) return 1u;
    if (cl_val == 17u) return 2u;
    if (cl_val == 18u) return 3u;
    if (cl_val == 6u) return 4u;
    if (cl_val == 7u) return 5u;
    return 99u;
}

static const char *xpan_cl_stock_banner(u32 roll, u32 cl_val, u32 *out_accent, const char **out_pfx) {
    static const char roll_stocks_z[] =
        "FUJI CLASSIC CHROME\0" "FUJI CLASSIC NEG\0" "FUJI REALA ACE\0"
        "FUJI NOSTALGIC NEG\0"  "FUJI VELVIA 50\0"   "RICOH POSITIVE\0"
        "KODAK PORTRA 400\0"    "KODAK GOLD 200\0"   "KODACHROME 64\0"
        "CINESTILL 800T\0"      "KODAK EKTAR 100\0"  "AEROCOLOR 2460\0";
    static const char sony_looks_z[] =
        "SONY ST\0"       "SONY PT\0"       "SONY NT\0"
        "SONY VV\0"       "SONY VV2\0"      "SONY FL FILM\0"
        "SONY IN MATTE\0" "SONY SH SOFT\0"  "SONY B&W\0"
        "SONY SEPIA\0"    "CUSTOM LUT 1\0"  "CUSTOM LUT 2\0"
        "CUSTOM LUT 3\0"  "CUSTOM LUT 4\0"  "CUSTOM LUT 5\0"
        "CUSTOM LUT 6\0"  "CUSTOM LUT\0"    "SONY FL2\0"
        "SONY FL3\0";

    if (out_pfx) *out_pfx = 0;
    if (roll == 1u || roll == 2u) {
        u32 slot = xpan_cl_roll_slot(cl_val);
        if (slot < 6u) {
            *out_accent = (roll == 1u) ? XPAN_ACCENT_TEAL : XPAN_ACCENT_GOLD;
            return xpan_zstr_nth(roll_stocks_z, (roll - 1u) * 6u + slot, 12u);
        }
    }
    *out_accent = XPAN_ACCENT_GOLD;
    if (out_pfx) *out_pfx = "LOOK";
    return xpan_zstr_nth(sony_looks_z, cl_val, 19u);
}

static const char *xpan_og_banner(u32 alias, u32 last, const char **out_rhs) {
    static const char og_lhs_z[] =
        "OPEN GATE OFF\0" "4K 3:2\0" "5.7K 3:2\0"
        "6.9K 2.4:1\0" "5.7K 2.4:1\0" "4K 2.4:1\0" "OPEN GATE\0";
    u32 idx = 6u;
    if (alias == 577u)       idx = 0u;
    else if (alias == 578u)  idx = 1u;
    else if (alias == 579u)  idx = 2u;
    else if (alias == 1545u) idx = 3u;
    else if (alias == 1541u) idx = 4u;
    else if (alias == 1538u) idx = 5u;
    else if (last < 6u)      idx = last;
    if (out_rhs) *out_rhs = (idx == 0u) ? "4K 16:9" : ((idx == 1u) ? "FLIP DIAL TO MOVIE" : "FLIP TO MOVIE");
    return xpan_zstr_nth(og_lhs_z, idx, 7u);
}

static const char *xpan_dsq_banner(u32 last, const char **out_pfx) {
    static const char names_z[] =
        "1.33X\0"   "1.5X\0"    "1.6X\0"    "1.8X\0"    "2.0X\0"
        "1.33X V\0" "1.5X V\0"  "1.6X V\0"  "1.8X V\0"  "2.0X V\0";
    if (last == 0u) {
        if (out_pfx) *out_pfx = "DE-SQUEEZE";
        return "OFF";
    }
    if (out_pfx) *out_pfx = "ANAMORPHIC";
    return xpan_zstr_nth(names_z, last - 1u, 10u);
}

static const char *xpan_sfx_banner(u32 last) {
    static const char names_z[] =
        "OFF\0"
        "35MM FINE\0"      "35MM CLASSIC\0"
        "800T + HAL\0"     "DOUBLE EXP\0"
        "ANAMORPH 1.33X\0" "ANAMORPH 1.6X\0"
        "LIVE COMPOSITE\0" "GALLERY FRAME\0";
    return xpan_zstr_nth(names_z, last, 9u);
}

static const char *xpan_scope_banner(u32 mode) {
    static const char names_z[] =
        "OFF\0"            "WAVEFORM\0"      "VECTORSCOPE\0"
        "HISTOGRAM\0"      "FALSE COLOR\0"   "IRE SPECTRUM\0"
        "RGB PARADE\0"     "TRAFFIC LIGHT\0" "WF + TRAFFIC\0"
        "EL ZONE S-LOG3\0" "ASTRO NIGHT RED\0";
    return xpan_zstr_nth(names_z, mode, 11u);
}

__attribute__((noinline)) static void xpan_append_tag(char *dst, u32 cap, u32 *pos, const char *tag) {
    if (!tag || !tag[0]) return;
    u32 p = *pos;
    if (p > 0u) {
        if (p + 5u >= cap) return;
        dst[p++] = ' '; dst[p++] = (char)0xC2u; dst[p++] = (char)0xB7u; dst[p++] = ' ';
    }
    while (*tag && p + 1u < cap) dst[p++] = *tag++;
    dst[p] = '\0';
    *pos = p;
}

__attribute__((noinline)) static void xp_tag72(char *dst, u32 *pos, const char *tag) { xpan_append_tag(dst, 72u, pos, tag); }
__attribute__((noinline)) static u32 xp_sb_ch(char *b, u32 p, u32 cap, char c) {
    if (p + 1u < cap) b[p++] = c;
    return p;
}

static inline u32 xp_sb_u32(char *b, u32 p, u32 cap, u32 v) {
    return xpan_xmp_put_u32(b, p, cap, v);
}

__attribute__((noinline)) static u32 xp_sb_dist(char *b, u32 p, u32 cap, u32 mm, int with_m) {
    if (mm >= XPAN_DIST_INF_MM) {
        p = xp_sb_ch(b, p, cap, 'I');
        p = xp_sb_ch(b, p, cap, 'N');
        return xp_sb_ch(b, p, cap, 'F');
    }
    if (mm < 1000u) {
        u32 cm = (mm + 5u) / 10u;
        p = xp_sb_u32(b, p, cap, cm / 100u);
        p = xp_sb_ch(b, p, cap, '.');
        p = xp_sb_ch(b, p, cap, (char)('0' + ((cm / 10u) % 10u)));
        p = xp_sb_ch(b, p, cap, (char)('0' + (cm % 10u)));
    } else if (mm < 10000u) {
        u32 dm = (mm + 50u) / 100u;
        p = xp_sb_u32(b, p, cap, dm / 10u);
        p = xp_sb_ch(b, p, cap, '.');
        p = xp_sb_ch(b, p, cap, (char)('0' + (dm % 10u)));
    } else {
        p = xp_sb_u32(b, p, cap, (mm + 500u) / 1000u);
    }
    if (with_m) p = xp_sb_ch(b, p, cap, 'M');
    return p;
}

/* Wave 19 ARRI/RED Optical DoF + Thermal degC + Battery V suffix for Micro-Status Pill.
 * Strictly guarded against zero/invalid values (0 chars emitted in zero-initialized QEMU .bss!). */
__attribute__((noinline)) static void xpan_append_cinema_telem(char *out_buf, u32 cap, u32 *pos,
                                     const struct xpan_cinema_telem *t, u32 *out_accent) {
    if (!t) return;
    int focal_ok = (t->focal_mm >= 4u && t->focal_mm <= 2000u);
    int fno_ok   = (t->aperture_x10 >= 5u && t->aperture_x10 <= 640u);
    if (focal_ok || fno_ok) {
        char obuf[36];
        u32 op = 0u;
        if (focal_ok) {
            op = xp_sb_u32(obuf, op, sizeof(obuf), t->focal_mm);
            op = xp_sb_ch(obuf, op, sizeof(obuf), 'M');
            op = xp_sb_ch(obuf, op, sizeof(obuf), 'M');
        }
        if (fno_ok) op = xpan_fmt_fno(obuf, op, sizeof(obuf), t->aperture_x10);
        if (focal_ok && fno_ok && t->focus_dist_mm >= 50u) {
            u32 h_mm = 0u, near_mm = 0u, far_mm = 0u;
            u32 coc = t->apsc_mode ? 19u : 30u;
            if (xpan_calc_dof_mm(t->focal_mm, t->aperture_x10, t->focus_dist_mm, coc, &h_mm, &near_mm, &far_mm)) {
                op = xp_sb_ch(obuf, op, sizeof(obuf), ' ');
                if (t->focus_dist_mm >= XPAN_DIST_INF_MM) {
                    op = xpan_xmp_put(obuf, op, sizeof(obuf), "INF[H:", 0);
                    op = xp_sb_dist(obuf, op, sizeof(obuf), h_mm, 1);
                    op = xp_sb_ch(obuf, op, sizeof(obuf), ']');
                } else {
                    op = xp_sb_dist(obuf, op, sizeof(obuf), t->focus_dist_mm, 1);
                    op = xp_sb_ch(obuf, op, sizeof(obuf), '[');
                    op = xp_sb_dist(obuf, op, sizeof(obuf), near_mm, 0);
                    op = xp_sb_ch(obuf, op, sizeof(obuf), '-');
                    op = xp_sb_dist(obuf, op, sizeof(obuf), far_mm, 0);
                    op = xp_sb_ch(obuf, op, sizeof(obuf), ']');
                }
            }
        }
        obuf[op] = '\0';
        xpan_append_tag(out_buf, cap, pos, obuf);
    }

    int hot_c = xpan_peak_temp_c(t);
    int batt_ok = (t->batt_mv >= 3000u && t->batt_mv <= 25000u);
    if (hot_c > 0 || t->temp_warn != 0u || batt_ok) {
        char tbuf[20];
        (void)xpan_fmt_temp_batt(tbuf, 0u, sizeof(tbuf), t, 0);
        xpan_append_tag(out_buf, cap, pos, tbuf);
        if (t->temp_warn != 0u || hot_c >= 63 || (batt_ok && t->batt_mv < 6800u)) {
            *out_accent = XPAN_ACCENT_WARN;
        }
    }
}

static int xpan_cl_is_roll_slot(u32 cl_val) {
    return xpan_cl_roll_slot(cl_val) < 6u;
}

static const char *xpan_roll_short_tag(u32 film_roll, u32 cl_val, u32 cl_inh) {
    static const char roll_short_z[] =
        "CHROME\0" "CL NEG\0" "REALA\0" "NOSTLG\0" "VELVIA\0" "RICOH+\0"
        "PORTRA\0" "GOLD200\0" "KCHR64\0" "800T\0" "EKTAR\0" "AERO24\0";
    if (film_roll != 1u && film_roll != 2u) return 0;
    if (cl_inh == 0u) {
        u32 slot = xpan_cl_roll_slot(cl_val);
        if (slot < 6u) return xpan_zstr_nth(roll_short_z, (film_roll - 1u) * 6u + slot, 12u);
        /* UX-08: Armed on unswapped Sony stock look (ST/PT/NT/VV/BW/SE) -> explicit hint! */
        if (cl_val <= 18u) return (film_roll == 1u) ? "FUJI(ST)" : "KODAK(ST)";
    }
    return (film_roll == 1u) ? "FUJI" : "KODAK";
}

/* Wave 24 Full Active-Mods + Proxy Warning + Hyperfocal Lock + Live Auto-ETTR Zone A Pill Builder */
u32 xpan_build_status_pill_v3(u32 sm, u32 hud_mode, u32 cur_xpan, u32 og_mode, u32 ff60_mode, u32 dsq_idx,
                              u32 film_roll, u32 cl_val, u32 cl_inh, u32 mlut_mode, u32 ps_mode, u32 wh_pending,
                              u32 sfx_mode, u32 sfx_armed, u32 scope_mode,
                              u32 proxy_warn,
                              const struct w24_hyp_peer *hyp,
                              const struct w24_ettr_peer *ettr,
                              const struct xpan_cinema_telem *telem,
                              char out_buf[72], u32 *out_accent)
{
    static const char og_tags_z[]   = "\0" "OG 4K\0" "OG 5.7K\0" "CS 6.9K\0" "CS 5.7K\0" "CS 4K\0";
    static const char ff60_tags_z[] = "\0" "FF60 16:9\0" "FF60 3:2\0" "FF60 2.4\0";
    static const char dsq_tags_z[]  = "\0" "1.33X\0" "1.5X\0" "1.6X\0" "1.8X\0" "2.0X\0" "1.33V\0" "1.5V\0" "1.6V\0" "1.8V\0" "2.0V\0";
    static const char mlut_tags_z[] = "\0" "S-709\0" "ELZ\0" "ARRI FC\0" "2383\0" "C709\0" "TRI-X\0";
    static const char sfx_tags_z[]  = "\0" "FINE\0" "400\0" "800T\0" "DEXP\0" "A1.33\0" "A1.6\0" "COMP\0" "FRAME\0";
    static const char scp_tags_z[]  = "\0" "WF\0" "VS\0" "HIST\0" "FC\0" "IRE\0" "PRDE\0" "TL\0" "W+TL\0" "ELZ\0" "\0" "ETTR\0" "ETTR\0";

    out_buf[0] = '\0';
    *out_accent = XPAN_ACCENT_CYAN;
    /* Zero clutter in Astro Night Red or Toasts Only; Wave 31 Master Clean-View (HUD=Off)
     * suppresses ALL informational tags while preserving critical safety warnings (PRX!, >=63C, <6.8V)! */
    if (scope_mode == 10u || hud_mode == XPAN_HUD_TOASTS_ONLY) return 0u;
    int clean_view = (hud_mode >= XPAN_HUD_OFF);

    u32 pos = 0u;
    int has_warn = 0;

    /* Priority 1: Persistent Wake-Heal pending reminder (UX-03, suppressed in Clean-View) */
    if (!clean_view && wh_pending != 0u) {
        xp_tag72(out_buf, &pos, "HEAL->STILLS");
        *out_accent = XPAN_ACCENT_GOLD;
    }

    /* Priority 1.5 (Wave 24/31/32.1): Proxy-ON Safety Pill (1=amber PRX! warning; 2=calm teal PRX AUTO!) */
    if (sm == 3u && proxy_warn == 1u) {
        xp_tag72(out_buf, &pos, "PRX!");
        *out_accent = XPAN_ACCENT_GOLD;
    } else if (!clean_view && sm == 3u && proxy_warn == 2u) {
        xp_tag72(out_buf, &pos, "PRX AUTO");
        if (!wh_pending) *out_accent = XPAN_ACCENT_TEAL;
    }

    /* Priority 2: Critical Thermal >=63C or genuine Sony PREHIGH/NEARHIGH/HIGH alert (always surfaced, incl. Clean-View!).
     * Issue #11: When Sony thermal warn is active without a valid numeric reading, mark uncertainty explicitly (HEAT? / HOT?!). */
    if (telem && (hud_mode == XPAN_HUD_ACTIVE_MODS || clean_view)) {
        int hot_c = xpan_peak_temp_c(telem);
        if (telem->temp_warn != 0u || hot_c >= 63) {
            if (hot_c > 0) {
                char wb[10]; u32 wp = xp_sb_u32(wb, 0u, sizeof(wb), (u32)hot_c);
                wb[wp++] = 'C'; wb[wp++] = '!'; wb[wp] = '\0';
                xp_tag72(out_buf, &pos, wb);
            } else {
                xp_tag72(out_buf, &pos, (telem->temp_warn >= 2u) ? "HOT?!" : "HEAT?");
            }
            has_warn = 1;
        }
        if (telem->batt_mv >= 3000u && telem->batt_mv < 6800u) {
            struct xpan_cinema_telem bt = { 0u, 0u, 0u, 0u, XPAN_TEMP_INVALID, XPAN_TEMP_INVALID, 0u, telem->batt_mv, 0u };
            char bb[12];
            u32 bp = xpan_fmt_temp_batt(bb, 0u, sizeof(bb) - 1u, &bt, 0);
            bb[bp++] = '!'; bb[bp] = '\0';
            xp_tag72(out_buf, &pos, bb);
            has_warn = 1;
        }
    }
    if (clean_view) goto pill_done;

    if (sm == 3u) {
        if (og_mode >= 1u && og_mode < 6u) xp_tag72(out_buf, &pos, xpan_zstr_nth(og_tags_z, og_mode, 6u));
        if (ff60_mode >= 1u && ff60_mode <= 3u) xp_tag72(out_buf, &pos, xpan_zstr_nth(ff60_tags_z, ff60_mode, 4u));
        if (dsq_idx >= 1u && dsq_idx < 11u) xp_tag72(out_buf, &pos, xpan_zstr_nth(dsq_tags_z, dsq_idx, 11u));
        if (mlut_mode >= 1u && mlut_mode <= 6u) {
            xp_tag72(out_buf, &pos, xpan_zstr_nth(mlut_tags_z, mlut_mode, 7u));
            if (mlut_mode == 2u) *out_accent = XPAN_ACCENT_TEAL;
            else if (mlut_mode == 4u) *out_accent = XPAN_ACCENT_GOLD;
        } else if (mlut_mode >= 7u && mlut_mode <= 22u) {
            char lb[10];
            u32 lp = xpan_xmp_put(lb, 0u, sizeof(lb), "LUT", 0);
            lp = xp_sb_u32(lb, lp, sizeof(lb), mlut_mode - 6u);
            lb[lp] = '\0';
            xp_tag72(out_buf, &pos, lb);
        }
        if (film_roll == 1u || film_roll == 2u) {
            xp_tag72(out_buf, &pos, xpan_roll_short_tag(film_roll, cl_val, cl_inh));
            if (!wh_pending && !proxy_warn) *out_accent = (film_roll == 1u) ? XPAN_ACCENT_TEAL : XPAN_ACCENT_GOLD;
        }
        if (scope_mode >= 1u && scope_mode < 13u && !((scope_mode == 11u || scope_mode == 12u) && ettr && ettr->active != 0u)) {
            const char *st = xpan_zstr_nth(scp_tags_z, scope_mode, 13u);
            if (st && st[0] != '\0') xp_tag72(out_buf, &pos, st);
        }
    } else if (sm == 2u) {
        if (cur_xpan >= 1u && cur_xpan < XPAN_CROP_COUNT) xp_tag72(out_buf, &pos, xpan_crop_spec_at(cur_xpan)->pill);
        if (ps_mode == 1u)      xp_tag72(out_buf, &pos, "PS4");
        else if (ps_mode == 2u) xp_tag72(out_buf, &pos, "PS16");
        if (dsq_idx >= 1u && dsq_idx < 11u)   xp_tag72(out_buf, &pos, xpan_zstr_nth(dsq_tags_z, dsq_idx, 11u));
        if (film_roll == 1u || film_roll == 2u) {
            xp_tag72(out_buf, &pos, xpan_roll_short_tag(film_roll, cl_val, cl_inh));
            if (!wh_pending) *out_accent = (film_roll == 1u) ? XPAN_ACCENT_TEAL : XPAN_ACCENT_GOLD;
        }
        if (sfx_mode == 4u && sfx_armed != 0u) {
            xp_tag72(out_buf, &pos, "DEXP ARMED");
            *out_accent = XPAN_ACCENT_GOLD;
        } else if (sfx_mode == 7u && sfx_armed != 0u) {
            char cbuf[12];
            u32 ci = xpan_xmp_put(cbuf, 0u, sizeof(cbuf), "COMP ", 0);
            ci = xp_sb_u32(cbuf, ci, sizeof(cbuf), (sfx_armed > 99u) ? 99u : sfx_armed);
            cbuf[ci] = '\0';
            xp_tag72(out_buf, &pos, cbuf);
            *out_accent = XPAN_ACCENT_GOLD;
        } else if (sfx_mode >= 1u && sfx_mode < 9u) {
            xp_tag72(out_buf, &pos, xpan_zstr_nth(sfx_tags_z, sfx_mode, 9u));
        }
        if (scope_mode == 9u) xp_tag72(out_buf, &pos, "ELZ");
    }

    /* Wave 24 Feature 1 + Wave 25: Hyperfocal Servo Lock & Universal Software AF Range Limiter */
    if ((sm == 2u || sm == 3u) && hyp && hyp->magic == W24_HYPF_MAGIC) {
        if (hyp->locked != 0u) {
            xp_tag72(out_buf, &pos, "HYP LOCK");
            if (!wh_pending && !proxy_warn && !has_warn) *out_accent = XPAN_ACCENT_TEAL;
        }
        if (hyp->lim_active != 0u) {
            xp_tag72(out_buf, &pos, "AF LIM");
            if (!wh_pending && !proxy_warn && !has_warn) *out_accent = XPAN_ACCENT_TEAL;
        }
    }

    /* Wave 24 Feature 2: Live Auto-ETTR Clip-Margin Badge */
    if ((sm == 2u || sm == 3u) && ettr && ettr->active != 0u) {
        char et[16];
        xpan_fmt_ettr_tag(et, ettr);
        xp_tag72(out_buf, &pos, et);
        if (ettr->headroom_ev_x10 < -2 || ettr->clip_pct_x10 >= 10u) {
            has_warn = 1;
        } else if (!wh_pending && !proxy_warn && !has_warn &&
                   ettr->headroom_ev_x10 >= -2 && ettr->headroom_ev_x10 <= 2) {
            *out_accent = XPAN_ACCENT_TEAL;
        }
    }

    if ((sm == 2u || sm == 3u) && (hud_mode == XPAN_HUD_MODS_OPTICS || hud_mode == XPAN_HUD_FULL_PRO)) {
        xpan_append_cinema_telem(out_buf, 72u, &pos, telem, out_accent);
    }
pill_done:
    if (has_warn) *out_accent = XPAN_ACCENT_WARN;
    if (pos == 0u) return 0u;
    u32 h = 2166136261u ^ (*out_accent << 24u);
    for (u32 i = 0u; i < pos; i++) h = (h ^ (u8)out_buf[i]) * 16777619u;
    return h ? h : 1u;
}

/* Wave 23A backward-compatible wrapper */
u32 xpan_build_status_pill_v2(u32 sm, u32 hud_mode, u32 cur_xpan, u32 og_mode, u32 ff60_mode, u32 dsq_idx,
                              u32 film_roll, u32 cl_val, u32 cl_inh, u32 mlut_mode, u32 ps_mode, u32 wh_pending,
                              u32 sfx_mode, u32 sfx_armed, u32 scope_mode,
                              const struct xpan_cinema_telem *telem,
                              char out_buf[72], u32 *out_accent)
{
    return xpan_build_status_pill_v3(sm, hud_mode, cur_xpan, og_mode, ff60_mode, dsq_idx,
                                     film_roll, cl_val, cl_inh, mlut_mode, ps_mode, wh_pending,
                                     sfx_mode, sfx_armed, scope_mode, 0u, 0, 0, telem, out_buf, out_accent);
}

/* Legacy 12-arg wrapper preserved for existing Wave 19 unit tests (uses Mods+Optics mode). */
u32 xpan_build_status_pill(u32 sm, u32 cur_xpan, u32 og_mode, u32 ff60_mode, u32 dsq_idx,
                           u32 film_roll, u32 sfx_mode, u32 sfx_armed, u32 scope_mode,
                           const struct xpan_cinema_telem *telem,
                           char out_buf[72], u32 *out_accent)
{
    return xpan_build_status_pill_v2(sm, XPAN_HUD_MODS_OPTICS, cur_xpan, og_mode, ff60_mode, dsq_idx,
                                     film_roll, 0xFFu, 1u, 0u, 0u, 0u,
                                     sfx_mode, sfx_armed, scope_mode, telem, out_buf, out_accent);
}

static const char *xpan_fg_guide_banner(u32 mode, const char **out_pfx) {
    static const char names_z[] =
        "OFF\0"          "2.39:1 SCOPE\0" "1.85:1 CINEMA\0"
        "16:9\0"         "16:9 + 9:16\0"  "2.39 + 9:16\0"
        "2.39 + 4:5\0"   "16:9 + 4:5\0"   "9:16 VERT\0"
        "4:5 PORTRAIT\0" "THIRDS\0"       "ACTION+TITLE\0";
    if (out_pfx) *out_pfx = (mode >= 4u && mode <= 7u) ? "DUAL" : "GUIDES";
    return xpan_zstr_nth(names_z, mode, 12u);
}

static const char *xpan_fg_matte_banner(u32 matte) {
    static const char names_z[] =
        "LINES ONLY\0" "25%\0"        "50%\0"
        "75%\0"        "100% SOLID\0" "50% + THIRDS\0";
    return xpan_zstr_nth(names_z, matte, 6u);
}

static const char *xpan_fg_grid_banner(u32 grid) {
    static const char names_z[] =
        "OFF\0"              "RULE OF THIRDS\0"  "GOLDEN SECTION\0"
        "SPIRAL SECTION R\0" "SPIRAL SECTION L\0" "FIBONACCI MATRIX\0"
        "DYNAMIC SYMMETRY\0" "DIAGONAL PHI\0"    "GOLDEN TRI R\0"
        "GOLDEN TRI L\0"     "HARMONIOUS TRI\0"  "COMPOUND CURVE S\0"
        "PYRAMID\0"          "CIRCULAR\0"        "L-ARRANGEMENT\0"
        "RADIAL\0"           "DIAGONAL\0"        "V-ARRANGEMENT\0"
        "FOCAL MASS\0"       "CROSS\0"           "VANISHING POINT\0"
        "FRAMING DEPTH\0"    "LEADING LINES\0";
    return xpan_zstr_nth(names_z, grid, 23u);
}

static u64 xpan_now_ms(volatile struct data *d) {
    u64 ms = read_monotonic_ms();
    if (ms != 0ULL) return ms;
    d->synth_clock_ms += 16ULL;
    return d->synth_clock_ms;
}

__attribute__((noinline)) static void xpan_qev(volatile struct data *d, const char *m, u32 acc) {
    xpan_queue_toast(d, m, acc, XPAN_TOAST_EVENT_MS);
}

__attribute__((noinline)) static void xpan_poll_toast_triggers(volatile struct data *d, u32 sm, u32 cur_mode, u32 rec_active,
                                     int has_fg, u32 fg_mode, u32 fg_matte, u32 fg_grid, u32 fg_seq, u32 fg_kind,
                                     u32 *out_og_mode, u32 *out_dsq_idx,
                                     u32 *out_film_roll, u32 *out_sfx_mode, u32 *out_sfx_armed, u32 *out_scope_mode) {
    if (out_og_mode)    *out_og_mode    = 0u;
    if (out_dsq_idx)    *out_dsq_idx    = 0u;
    if (out_film_roll)  *out_film_roll  = 0u;
    if (out_sfx_mode)   *out_sfx_mode   = 0u;
    if (out_sfx_armed)  *out_sfx_armed  = 0u;
    if (out_scope_mode) *out_scope_mode = 0u;
    if (sm != 2u && sm != 3u) return;

    u32 cl_inh = 1u;
    u32 cl_val = read_creative_look_direct(&cl_inh);
    u32 og_ok = 0u, og_fail = 0u, og_err = 0u, og_last = 0u, og_alias = 0u, og_ex = 0u;
    u32 fr_ok = 0u, fr_fail = 0u, fr_err = 0u, fr_last = 0u, fr_alias = 0u, fr_ex = 0u;
    u32 dq_ok = 0u, dq_fail = 0u, dq_err = 0u, dq_last = 0u, dq_alias = 0u, dq_ex = 0u;
    u32 fx_ok = 0u, fx_fail = 0u, fx_err = 0u, fx_last = 0u, fx_alias = 0u, fx_ex = 0u;
    u32 sc_mode = 0u, sc_commits = 0u;

    int has_og = read_peer_state(XPAN_PEER_OG,   &og_ok, &og_fail, &og_err, &og_last, &og_alias, &og_ex);
    int has_fr = read_peer_state(XPAN_PEER_FILM, &fr_ok, &fr_fail, &fr_err, &fr_last, &fr_alias, &fr_ex);
    int has_dq = read_peer_state(XPAN_PEER_DSQ,  &dq_ok, &dq_fail, &dq_err, &dq_last, &dq_alias, &dq_ex);
    int has_fx = read_peer_state(XPAN_PEER_SFX,  &fx_ok, &fx_fail, &fx_err, &fx_last, &fx_alias, &fx_ex);
    int has_sc = read_peer_scope_state(&sc_mode, &sc_commits);

    if (out_og_mode && has_og)    *out_og_mode    = og_last;
    if (out_dsq_idx && has_dq)    *out_dsq_idx    = dq_last;
    if (out_film_roll && has_fr)  *out_film_roll  = fr_last;
    if (out_sfx_mode && has_fx)   *out_sfx_mode   = fx_last;
    if (out_sfx_armed && has_fx)  *out_sfx_armed  = fx_ex;
    if (out_scope_mode && has_sc) *out_scope_mode = sc_mode;

    u32 active_roll = (has_fr && fr_last <= 2u) ? fr_last : 0u;
    u32 bm_seq     = d->badmode_seq;
    u32 xpan_ok    = d->ok_cnt;
    u32 cp_rel_seq = d->cp_reload_seq;

    if (!d->toast_watch_init) {
        d->toast_watch_init     = 1u;
        d->watch_xpan_mode      = cur_mode;
        d->watch_xpan_ok        = xpan_ok;
        d->watch_xpan_badmode   = bm_seq;
        d->watch_xpan_cp_reload = cp_rel_seq;
        d->watch_cl_val         = cl_val;
        d->watch_og_ok          = has_og ? og_ok   : 0u;
        d->watch_og_fail        = has_og ? og_fail : 0u;
        d->watch_film_ok        = has_fr ? fr_ok   : 0u;
        d->watch_dsq_ok         = has_dq ? dq_ok   : 0u;
        d->watch_sfx_commits    = has_fx ? fx_ok   : 0u;
        d->watch_sfx_dexp       = has_fx ? fx_ex   : 0u;
        d->watch_fg_seq         = has_fg ? fg_seq  : 0u;
        d->watch_scope_mode     = has_sc ? sc_mode    : 0u;
        d->watch_scope_commits  = has_sc ? sc_commits : 0u;
        for (u32 mi = 0u; mi < W15_NMAILBOXES; mi++) {
            u32 mseq = 0u, macc = 0u, mdur = 0u;
            char mtxt[36];
            u32 init_seq = read_w15_toast_mailbox(mi, &mseq, &macc, &mdur, mtxt) ? mseq : 0u;
            if (mi < 2u) d->watch_w15_seq[mi] = init_seq;
            else         d->watch_film_mb_seq = init_seq;
        }
        xpan_qtoast_join(d, "A7C II UNLOCKED", "RAM SUITE", XPAN_ACCENT_GOLD, XPAN_TOAST_BOOT_MS, UX_PRIO_ACTION);
        /* Surface CP-reload warning or active Pano Crop immediately if already triggered before first LiveView frame */
        if (cp_rel_seq != 0u || (has_og && og_fail != 0u && og_err == PEER_OG_ERR_CP_RELOADED)) {
            xpan_queue_toast(d, "CP RELOADED - RE-APPLY SUITE", XPAN_ACCENT_WARN, XPAN_TOAST_WARN_MS);
        } else if (cur_mode >= 1u && cur_mode < XPAN_CROP_COUNT) {
            xpan_qev_crop(d, cur_mode);
        }
        return;
    }

    int cp_reloaded_event  = 0;
    int xpan_cp_reload_now = (cp_rel_seq != d->watch_xpan_cp_reload && d->err == XPAN_ERR_CP_RELOADED);

    if (bm_seq != d->watch_xpan_badmode) {
        d->watch_xpan_badmode = bm_seq;
        xpan_qev(d, "SWITCH IN STILLS MODE", XPAN_ACCENT_WARN);
    }

    if (xpan_ok != d->watch_xpan_ok || cur_mode != d->watch_xpan_mode) {
        d->watch_xpan_ok   = xpan_ok;
        d->watch_xpan_mode = cur_mode;
        if (!xpan_cp_reload_now) {
            if (cur_mode >= 1u && cur_mode < XPAN_CROP_COUNT) __atomic_store_n(&d->swipe_clean_mute, 0u, __ATOMIC_RELEASE);
            xpan_qev_crop(d, cur_mode);
        }
    }

    if (has_og) {
        if (og_ok != d->watch_og_ok) {
            d->watch_og_ok = og_ok;
            const char *og_rhs = 0;
            const char *og_lhs = xpan_og_banner(og_alias, og_last, &og_rhs);
            if (og_lhs) xpan_qev_join(d, og_lhs, og_rhs, XPAN_ACCENT_CYAN);
        }
        if (og_fail != d->watch_og_fail) {
            d->watch_og_fail = og_fail;
            if (og_err == 1u) {
                xpan_qev(d, "SWITCH IN STILLS MODE", XPAN_ACCENT_WARN);
            } else if (og_err == PEER_OG_ERR_CP_RELOADED) {
                cp_reloaded_event = 1;
            }
        }
    }

    u32 fmb_seq = 0u, fmb_acc = 0u, fmb_dur = 0u;
    char fmb_txt[36];
    int has_film_mb = read_w15_toast_mailbox(2u, &fmb_seq, &fmb_acc, &fmb_dur, fmb_txt);

    if (has_fr && fr_ok != d->watch_film_ok) {
        d->watch_film_ok = fr_ok;
        if (!(has_film_mb && fmb_seq != 0u)) {
            u32 acc = (active_roll == 1u) ? XPAN_ACCENT_TEAL : XPAN_ACCENT_GOLD;
            const char *stock_pfx = 0;
            const char *stock_msg = (cl_inh == 0u && active_roll != 0u &&
                                     (cl_val == 4u || cl_val == 5u || cl_val == 6u || cl_val == 7u ||
                                      cl_val == 17u || cl_val == 18u))
                                        ? xpan_cl_stock_banner(active_roll, cl_val, &acc, &stock_pfx)
                                        : 0;
            if (stock_msg) {
                if (stock_pfx) xpan_qev_join(d, stock_pfx, stock_msg, acc);
                else           xpan_qev(d, stock_msg, acc);
            } else if (active_roll == 2u) {
                if (cl_inh == 0u && cl_val <= 18u && !xpan_cl_is_roll_slot(cl_val)) {
                    xpan_qtoast_join(d, "ROLL", "KODAK ARMED (PICK VV2-SH)", XPAN_ACCENT_GOLD, 2500u, UX_PRIO_ACTION);
                } else {
                    xpan_qev_join(d, "FILM ROLL", "KODAK / CINE 6", XPAN_ACCENT_GOLD);
                }
            } else if (active_roll == 1u) {
                if (cl_inh == 0u && cl_val <= 18u && !xpan_cl_is_roll_slot(cl_val)) {
                    xpan_qtoast_join(d, "ROLL", "FUJI ARMED (PICK VV2-SH)", XPAN_ACCENT_GOLD, 2500u, UX_PRIO_ACTION);
                } else {
                    xpan_qev_join(d, "FILM ROLL", "FUJI / RICOH 6", XPAN_ACCENT_TEAL);
                }
            } else {
                xpan_qev_join(d, "FILM ROLL", "STOCK SONY", XPAN_ACCENT_SLATE);
            }
        }
    }

    if (cl_val <= 18u && cl_val != d->watch_cl_val) {
        u32 prev_cl = d->watch_cl_val;
        d->watch_cl_val = cl_val;
        if (prev_cl <= 18u && cl_inh == 0u) {
            u32 acc = XPAN_ACCENT_GOLD;
            const char *cl_pfx = 0;
            const char *msg = xpan_cl_stock_banner(active_roll, cl_val, &acc, &cl_pfx);
            if (msg) {
                if (cl_pfx) xpan_qev_join(d, cl_pfx, msg, acc);
                else        xpan_qev(d, msg, acc);
            }
        }
    }

    if (has_dq && dq_ok != d->watch_dsq_ok) {
        d->watch_dsq_ok = dq_ok;
        const char *dq_pfx = 0;
        const char *msg = xpan_dsq_banner(dq_last, &dq_pfx);
        if (msg) xpan_qev_join(d, dq_pfx, msg, XPAN_ACCENT_CYAN);
    }

    if (has_fx) {
        if (fx_ok != d->watch_sfx_commits) {
            d->watch_sfx_commits = fx_ok;
            const char *msg = xpan_sfx_banner(fx_last);
            if (msg) xpan_qev_join(d, "STILLS FX", msg, XPAN_ACCENT_CYAN);
        } else if (fx_ex != d->watch_sfx_dexp) {
            d->watch_sfx_dexp = fx_ex;
            if (fx_last == 7u) {
                if (fx_ex == 1u) {
                    xpan_qev_join(d, "LIVE COMP", "BASE FRAME ARMED", XPAN_ACCENT_GOLD);
                } else if (fx_ex >= 2u) {
                    char lmsg[24];
                    u32 p = 0u;
                    u32 n = (fx_ex > 99u) ? 99u : fx_ex;
                    if (n >= 10u) lmsg[p++] = (char)('0' + (n / 10u));
                    lmsg[p++] = (char)('0' + (n % 10u));
                    const char *sfx = " FRAMES STACKED";
                    for (u32 j = 0u; sfx[j] && p < 23u; j++) lmsg[p++] = sfx[j];
                    lmsg[p] = '\0';
                    xpan_qev_join(d, "LIVE COMP", lmsg, XPAN_ACCENT_GOLD);
                }
            } else if (fx_ex != 0u) {
                xpan_qev_join(d, "DOUBLE EXP", "FRAME 1 ARMED", XPAN_ACCENT_GOLD);
            } else if (fx_last == 4u) {
                xpan_qev_join(d, "DOUBLE EXP", "33MP BLENDED", XPAN_ACCENT_GOLD);
            }
        }
    }

    if (has_sc && (sc_commits != d->watch_scope_commits || sc_mode != d->watch_scope_mode)) {
        d->watch_scope_commits = sc_commits;
        d->watch_scope_mode    = sc_mode;
        if (sc_mode != 0u) __atomic_store_n(&d->swipe_clean_mute, 0u, __ATOMIC_RELEASE);
        const char *msg = xpan_scope_banner(sc_mode);
        if (msg) {
            u32 sacc = (sc_mode == 10u) ? XPAN_ACCENT_WARN :
                       (sc_mode == 9u)  ? XPAN_ACCENT_TEAL : XPAN_ACCENT_CYAN;
            xpan_qev_join(d, "SCOPE", msg, sacc);
        }
    }

    if (has_fg && fg_seq != d->watch_fg_seq) {
        d->watch_fg_seq = fg_seq;
        if (fg_mode != 0u || fg_grid != 0u) __atomic_store_n(&d->swipe_clean_mute, 0u, __ATOMIC_RELEASE);
        if (fg_kind == 2u) {
            const char *msg = xpan_fg_matte_banner(fg_matte);
            if (msg) xpan_qev_join(d, "MATTE", msg, XPAN_ACCENT_GOLD);
        } else if (fg_kind == 3u) {
            const char *msg = xpan_fg_grid_banner(fg_grid);
            if (msg) xpan_qev_join(d, "GRID", msg, XPAN_ACCENT_GOLD);
        } else {
            const char *fg_pfx = 0;
            const char *msg = xpan_fg_guide_banner(fg_mode, &fg_pfx);
            if (msg) xpan_qev_join(d, fg_pfx, msg, XPAN_ACCENT_CYAN);
        }
    }

    /* Wave 23A/31: Drain unified 4-slot CAS UXMB v1 toast bus FIRST (with mid-REC INFO filter!) */
    int uxmb_got = xpan_poll_uxmb_bus_rec(d, rec_active);

    for (u32 mi = 0u; mi < W15_NMAILBOXES; mi++) {
        u32 mseq = 0u, macc = 0u, mdur = 0u;
        char mtxt[36];
        int ok_mb = (mi == 2u) ? has_film_mb : read_w15_toast_mailbox(mi, &mseq, &macc, &mdur, mtxt);
        if (mi == 2u && ok_mb) {
            mseq = fmb_seq; macc = fmb_acc; mdur = fmb_dur;
            for (u32 k = 0u; k < 36u; k++) mtxt[k] = fmb_txt[k];
        }
        u32 prev_seq = (mi < 2u) ? d->watch_w15_seq[mi] : d->watch_film_mb_seq;
        if (ok_mb && mseq != prev_seq) {
            if (mi < 2u) d->watch_w15_seq[mi] = mseq;
            else         d->watch_film_mb_seq = mseq;
            /* If peer already delivered via UXMB v1 in the same frame, suppress duplicate legacy echo */
            if (!uxmb_got && mtxt[0] != '\0') {
                u32 acc = (macc <= XPAN_ACCENT_SLATE) ? macc : XPAN_ACCENT_CYAN;
                u32 dur = (mdur == 0u) ? XPAN_TOAST_EVENT_MS :
                          (mdur < 500u ? 500u : (mdur > 4000u ? 4000u : mdur));
                xpan_queue_toast(d, mtxt, acc, dur);
            }
        }
    }

    if (cp_rel_seq != d->watch_xpan_cp_reload) {
        d->watch_xpan_cp_reload = cp_rel_seq;
        if (xpan_cp_reload_now) cp_reloaded_event = 1;
    }
    if (cp_reloaded_event) {
        xpan_queue_toast(d, "CP RELOADED - RE-APPLY SUITE", XPAN_ACCENT_WARN, XPAN_TOAST_WARN_MS);
    }
}

/* =========================================================================
 * Coherent 64B-Aligned CP PCIe DMA Read & Write + Mandatory CP Cache Flush
 * ========================================================================= */

__attribute__((noinline)) static int cp_read(struct xpan_io *io, u64 cp_addr, u8 *dst, u32 len) {
    if ((cp_addr & 63UL) != 0UL || (len & 63u) != 0u || len == 0u || len > XPAN_DMM_SIZE ||
        cp_addr < XPAN_CP_LO || cp_addr + len > XPAN_CP_HI) {
        return 0;
    }
#ifndef HOST_TEST
    if (io->xfer(0u, cp_addr, io->phys, len) != 0u) return 0;
    for (u32 i = 0u; i < len; i++) dst[i] = io->buf[i];
    return 1;
#else
    (void)io;
    return host_cp_dma(0u, cp_addr, dst, len) == 0;
#endif
}

__attribute__((noinline)) static int cp_write(struct xpan_io *io, u64 cp_addr, const u8 *src, u32 len) {
    if ((cp_addr & 63UL) != 0UL || (len & 63u) != 0u || len == 0u || len > XPAN_DMM_SIZE ||
        cp_addr < XPAN_CP_LO || cp_addr + len > XPAN_CP_HI) {
        return 0;
    }
#ifndef HOST_TEST
    for (u32 i = 0u; i < len; i++) io->buf[i] = src[i];
    DSB_SY();
    if (io->xfer(1u, io->phys, cp_addr, len) != 0u) return 0;
    /* Mandatory post-DMA CP L1D + L2 cache invalidate/flush before readback or execution! */
    if (io->ccache(1, cp_addr, len) != 0) return 0;
    if (io->xfer(0u, cp_addr, io->phys, len) != 0u) return 0;
    for (u32 i = 0u; i < len; i++) {
        if (io->buf[i] != src[i]) return 0;
    }
    return 1;
#else
    for (u32 i = 0u; i < len; i++) io->buf[i] = src[i];
    if (host_cp_dma(1u, cp_addr, io->buf, len) != 0) return 0;
    if (host_cp_cache_inv(cp_addr, len) != 0) return 0;
    if (host_cp_dma(0u, cp_addr, io->buf, len) != 0) return 0;
    for (u32 i = 0u; i < len; i++) {
        if (io->buf[i] != src[i]) return 0;
    }
    return 1;
#endif
}

/* =========================================================================
 * 5 Native Sony Menu Entrypoints (leaf 0x5a31d60 & rows 1531..1533)
 * ========================================================================= */

/* Pinned at pb_block + 0x40 (.text.1avail): leaf +0xa8 & rows +0x98 (0 = enabled in Stills, 1 = greyed). */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#else
__attribute__((used))
#endif
u32 xpan_avail(void) {
    ensure_labels();
    return (sysmode() == 2u) ? 0u : 1u;
}

/* leaf +0x70 & donor rows +0x58: synthesize runtime labels before first paint, always show leaf/rows. */
u32 xpan_cond(void) {
    ensure_labels();
    return 1u;
}

/* leaf +0x78: LOCK-FREE RAM-ONLY GETTER — 0 syscalls (0 svc), 0 DMM, 0 PCIe DMA on UI poll/paint! */
u32 xpan_get(void) {
    volatile struct data *d = DATA();
    __atomic_fetch_add(&d->gets, 1u, __ATOMIC_RELAXED);
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st) return st - 1u;
    u32 cr = __atomic_load_n(&d->crop_ratio, __ATOMIC_ACQUIRE);
    if (cr >= XPAN_CROP_235_1 && cr < XPAN_CROP_COUNT) return XPAN_MODE_235_1;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < XPAN_NSTATES) ? m : 0u;
}

/* leaf +0x80: stage browsed choice (0..2). */
void xpan_set(u32 raw) {
    ensure_labels();
    if (raw < XPAN_NSTATES) {
        __atomic_store_n(&DATA()->staged, raw + 1u, __ATOMIC_RELEASE);
    }
}

static int bytes_equal(const u8 *a, const u8 *b, u32 n) {
    for (u32 i = 0u; i < n; i++) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

static int bytes_all_zero(const u8 *a, u32 n) {
    for (u32 i = 0u; i < n; i++) {
        if (a[i] != 0u) return 0;
    }
    return 1;
}

__attribute__((noinline)) static u32 xpan_commit_once(u32 alias, u32 *out_err) {
    static const char s_dm[] __attribute__((aligned(8))) = "/dev/mem";
    volatile struct data *d = DATA();

    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
    d->commits++;
    d->last_alias = alias;

    u32 row_target = XPAN_NONE;
    for (u32 k = 0u; k < XPAN_NSTATES; k++) {
        if (XPAN_ALIASES[k] == alias) { row_target = k; break; }
    }
    d->last_target = row_target;

    u32 sm = sysmode();
    d->last_sm = sm;
    u32 err = XPAN_ERR_OK;
    int cp_reloaded = 0;

    /* Stills-only runtime mode guard (sysmode 2 = Stills; refuses Movie=3 / Playback=4). */
    if (sm != 2u) {
        d->badmode_seq++;
        err = XPAN_ERR_BADMODE;
        goto fail_early;
    }
    if (row_target >= XPAN_NSTATES) {
        err = XPAN_ERR_BADARG;
        goto fail_early;
    }

    /* Wave 35 Custom Crop compact Row-2 cycle: first entry -> 2.35:1 (CP HW); re-press cycles
     * 2.40:1 -> 16:9 -> 1:1 -> 4:5 -> 9:16 -> 5:4 -> 7:6 -> 2.35:1 with CP HW=0 on non-CP ratios
     * so cp_wake_heal stays 100% consistent and untouched 33MP RAW + clean JPEG + XMP are saved! */
    u32 cur_crop = __atomic_load_n(&d->crop_ratio, __ATOMIC_ACQUIRE);
    if (cur_crop == 0u) {
        u32 cm = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
        if (cm == XPAN_MODE_65_24 || cm == XPAN_MODE_235_1) cur_crop = cm;
    }
    u32 next_crop = XPAN_CROP_OFF;
    u32 target    = XPAN_MODE_OFF;
    if (row_target == XPAN_MODE_65_24) {
        next_crop = XPAN_CROP_65_24;
        target    = XPAN_MODE_65_24;
    } else if (row_target == XPAN_MODE_235_1) {
        if (cur_crop < XPAN_CROP_235_1 || cur_crop >= XPAN_CROP_COUNT) {
            next_crop = XPAN_CROP_235_1;
        } else {
            next_crop = (cur_crop + 1u < XPAN_CROP_COUNT) ? (cur_crop + 1u) : XPAN_CROP_235_1;
        }
        target = (u32)xpan_crop_spec_at(next_crop)->cp_mode;
    }

    struct xpan_io io;
#ifndef HOST_TEST
    (void)s_dm;
    alloc_t  al = 0;
    free_t   fr = 0;
    xfer_t   xf = 0;
    ccache_t cc = 0;
    if (!resolve_sencore_hal(&al, &fr, &xf, &cc)) {
        err = XPAN_ERR_DLSYM;
        goto fail_early;
    }

    u32 handle = 0u;
    u64 phys = 0UL;
    for (u32 attempt = 0u; ; attempt++) {
        handle = 0u;
        phys = al(XPAN_DMM_SIZE, &handle);
        if (phys && !(phys & 63UL) && phys >= XPAN_DRAM_LO && phys + XPAN_DMM_SIZE <= XPAN_DRAM_HI) {
            break;
        }
        if (phys) { (void)fr(handle); phys = 0UL; }
        if (attempt >= XPAN_DMM_MAX_RETRIES) {
            d->dmm_fail++;
            err = XPAN_ERR_ALLOC;
            goto fail_early;
        }
        d->dmm_retry++;
        sleep_20ms();
    }

    long fd = sc3(56, -100, (long)s_dm, 2 | 04010000); /* O_RDWR | O_SYNC */
    if (fd < 0) {
        (void)fr(handle);
        err = XPAN_ERR_DEVMEM;
        goto fail_early;
    }
    u64 lead = phys & 0xfffUL;
    u64 maplen = (lead + XPAN_DMM_SIZE + 0xfffUL) & ~0xfffUL;
    long m = sc6(222, 0, (long)maplen, 3 /* PROT_READ|PROT_WRITE */, 1 /* MAP_SHARED */, fd, (long)(phys - lead));
    sc1(57, fd);
    if ((m & 0xfffL) != 0L || (u64)m >= 0xfffffffffffff000UL) {
        (void)fr(handle);
        err = XPAN_ERR_DEVMEM;
        goto fail_early;
    }

    io.xfer   = xf;
    io.ccache = cc;
    io.phys   = phys;
    io.buf    = (u8 *)((u64)m + lead);
#else
    (void)s_dm;
    for (u32 attempt = 0u; ; attempt++) {
        if (host_dmm_alloc() == 0) break;
        if (attempt >= XPAN_DMM_MAX_RETRIES) {
            d->dmm_fail++;
            err = XPAN_ERR_ALLOC;
            goto fail_early;
        }
        d->dmm_retry++;
        sleep_20ms();
    }
    if (host_devmem_open() != 0) {
        host_dmm_free();
        err = XPAN_ERR_DEVMEM;
        goto fail_early;
    }
#endif

    {
        u8 hook_line[64];
        u8 cave_lines[128];
        u8 prev_reg64[64];
        u8 prev_prev192[XPAN_PREV_BYTES];
        u8 next_reg64[64];
        u8 next_prev192[XPAN_PREV_BYTES];

        /* 1a. Pre-flight verify xpan_cp_c2_v1 Hook 1 @ 0x004a8398 (distinguish stock CP reload vs foreign!). */
        if (!cp_read(&io, XPAN_HOOK_LINE_CP, hook_line, 64u)) {
            err = XPAN_ERR_HOOKGUARD;
            goto cleanup_dmm;
        }
        if (!bytes_equal(hook_line, XPAN_HOOK_EXP64, 64u)) {
            if (bytes_equal(hook_line, XPAN_HOOK_STOCK64, 64u)) {
                cp_reloaded = 1;
                err = XPAN_ERR_CP_RELOADED;
            } else {
                err = XPAN_ERR_HOOKGUARD;
            }
            goto cleanup_dmm;
        }

        /* 1b. Pre-flight verify xpan_cp_c2_v1 Hook 2 @ 0x00b0e0ac (distinguish stock CP reload vs foreign!). */
        if (!cp_read(&io, XPAN_HOOK2_LINE_CP, hook_line, 64u)) {
            err = XPAN_ERR_HOOKGUARD;
            goto cleanup_dmm;
        }
        if (!bytes_equal(hook_line, XPAN_HOOK2_EXP64, 64u)) {
            if (bytes_equal(hook_line, XPAN_HOOK2_STOCK64, 64u)) {
                cp_reloaded = 1;
                err = XPAN_ERR_CP_RELOADED;
            } else {
                err = XPAN_ERR_HOOKGUARD;
            }
            goto cleanup_dmm;
        }

        /* 2. Pre-flight verify xpan_cp_c2_v1 Thumb-2 cave @ 0x00c2fea0..0x00c2fef7 (zeroed == stock CP reload!). */
        if (!cp_read(&io, XPAN_CAVE_LINE_CP, cave_lines, 128u)) {
            err = XPAN_ERR_CAVEGUARD;
            goto cleanup_dmm;
        }
        if (!bytes_equal(cave_lines + XPAN_CAVE_OFF_IN_LINE, XPAN_CAVE_EXP, XPAN_CAVE_BYTES)) {
            if (bytes_all_zero(cave_lines + XPAN_CAVE_OFF_IN_LINE, XPAN_CAVE_BYTES)) {
                cp_reloaded = 1;
                err = XPAN_ERR_CP_RELOADED;
            } else {
                err = XPAN_ERR_CAVEGUARD;
            }
            goto cleanup_dmm;
        }

        /* 3. Pre-flight verify RW mode word line @ 0x00115800..0x0011583f. */
        if (!cp_read(&io, XPAN_REG_CP, prev_reg64, 64u)) {
            err = XPAN_ERR_REGGUARD;
            goto cleanup_dmm;
        }
        u32 cur_word = le32(prev_reg64);
        d->cp_raw = cur_word;
        if (decode_xpan_word(cur_word) == XPAN_NONE || !bytes_all_zero(prev_reg64 + 4u, 60u)) {
            err = XPAN_ERR_REGGUARD;
            goto cleanup_dmm;
        }

        /* 4. Pre-flight verify Stills preview / screenNail / thumJpg table @ 0x00f05a80..0x00f05b3f. */
        if (!cp_read(&io, XPAN_PREV_LINE_CP, prev_prev192, XPAN_PREV_BYTES) ||
            !verify_preview_192(prev_prev192)) {
            err = XPAN_ERR_PREVGUARD;
            goto cleanup_dmm;
        }

        /* 5. Build target buffers and execute transactional DMA + cache sync + readback + rollback! */
        for (u32 i = 0u; i < 64u; i++) next_reg64[i] = prev_reg64[i];
        put_le32(next_reg64, XPAN_WORDS[target]);
        build_preview_192(next_prev192, prev_prev192, target);

        if (target == XPAN_MODE_OFF) {
            /* Disarm main capture crop word FIRST, then restore stock preview table. */
            if (!cp_write(&io, XPAN_REG_CP, next_reg64, 64u)) {
                (void)cp_write(&io, XPAN_REG_CP, prev_reg64, 64u);
                err = XPAN_ERR_WRITE;
                goto cleanup_dmm;
            }
            if (!cp_write(&io, XPAN_PREV_LINE_CP, next_prev192, XPAN_PREV_BYTES)) {
                int rb1 = cp_write(&io, XPAN_PREV_LINE_CP, prev_prev192, XPAN_PREV_BYTES);
                int rb2 = cp_write(&io, XPAN_REG_CP,       prev_reg64,   64u);
                err = (rb1 && rb2) ? XPAN_ERR_WRITE : XPAN_ERR_ROLLBACK;
                goto cleanup_dmm;
            }
        } else {
            /* Stage panoramic preview table FIRST, then arm main capture crop word. */
            if (!cp_write(&io, XPAN_PREV_LINE_CP, next_prev192, XPAN_PREV_BYTES)) {
                (void)cp_write(&io, XPAN_PREV_LINE_CP, prev_prev192, XPAN_PREV_BYTES);
                err = XPAN_ERR_WRITE;
                goto cleanup_dmm;
            }
            if (!cp_write(&io, XPAN_REG_CP, next_reg64, 64u)) {
                int rb1 = cp_write(&io, XPAN_REG_CP,       prev_reg64,   64u);
                int rb2 = cp_write(&io, XPAN_PREV_LINE_CP, prev_prev192, XPAN_PREV_BYTES);
                err = (rb1 && rb2) ? XPAN_ERR_WRITE : XPAN_ERR_ROLLBACK;
                goto cleanup_dmm;
            }
        }
        d->cp_raw = XPAN_WORDS[target];
    }

cleanup_dmm:
    /* Always release DMM unit 0x192 & unmap /dev/mem BEFORE waking appFw UI redraw! */
#ifndef HOST_TEST
    sc2(215, m, (long)maplen);
    (void)fr(handle);
#else
    host_dmm_free();
#endif

    if (err == XPAN_ERR_OK) {
        if (next_crop == XPAN_CROP_OFF) {
            if (cur_crop != XPAN_CROP_OFF || d->had_bars_drawn) {
                d->clear_ticks = 2u; /* Cleanly wipe both double-buffered OSD OffBitmaps */
            }
        } else if (cur_crop != next_crop) {
            d->dirty_boost = 2u;     /* Force full 2-FB repaint at new aspect geometry */
        }
        __atomic_store_n(&d->mode, target, __ATOMIC_RELEASE);
        __atomic_store_n(&d->crop_ratio, next_crop, __ATOMIC_RELEASE);
        d->last = row_target;
        d->err  = XPAN_ERR_OK;
        d->ok_cnt++;
        *out_err = XPAN_ERR_OK;
#ifndef HOST_TEST
        if (next_crop != XPAN_CROP_OFF) xpan_ensure_xmp_worker(d);
#endif
        request_appfw_redraw();
        return 1u;
    }

    if (cp_reloaded) {
        /* CP reloaded fresh to stock (e.g. WBI power-switch OFF->ON): self-heal AP framing state back
         * to Off so bars never stay stuck on LiveView, and signal RED OSD Toast "CP RELOADED - RE-APPLY SUITE"! */
        if (cur_crop != XPAN_CROP_OFF || d->had_bars_drawn) {
            if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        }
        __atomic_store_n(&d->mode, XPAN_MODE_OFF, __ATOMIC_RELEASE);
        __atomic_store_n(&d->crop_ratio, XPAN_CROP_OFF, __ATOMIC_RELEASE);
        d->last   = XPAN_MODE_OFF;
        d->cp_raw = 0u;
        d->cp_reload_seq++;
    }

fail_early:
    d->err = err;
    d->fail_cnt++;
    *out_err = err;
    request_appfw_redraw();
    return 0u;
}

/* leaf +0x88: CAS-serialized + pending_alias coalesced, Stills-guarded, 15x20ms DMM-retry, transactional CP commit! */
u32 xpan_commit(u32 alias) {
    volatile struct data *d = DATA();
    ensure_labels();

    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQ_REL) != 0u) {
        __atomic_store_n(&d->pending_alias, alias + 1u, __ATOMIC_RELEASE);
        __atomic_fetch_add(&d->busy_skip, 1u, __ATOMIC_RELAXED);
        return 0u;
    }
    __atomic_store_n(&d->pending_alias, 0u, __ATOMIC_RELEASE);

    u32 ok = 0u;
    for (;;) {
        u32 err = XPAN_ERR_OK;
        ok = xpan_commit_once(alias, &err);
        u32 pend = __atomic_exchange_n(&d->pending_alias, 0u, __ATOMIC_ACQ_REL);
        if (pend != 0u && err != XPAN_ERR_CP_RELOADED) {
            alias = pend - 1u;
            continue;
        }
        __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
        if (err != XPAN_ERR_CP_RELOADED &&
            __atomic_load_n(&d->pending_alias, __ATOMIC_ACQUIRE) != 0u &&
            __atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQ_REL) == 0u) {
            pend = __atomic_exchange_n(&d->pending_alias, 0u, __ATOMIC_ACQ_REL);
            if (pend != 0u) {
                alias = pend - 1u;
                continue;
            }
            __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
        }
        break;
    }
    return ok;
}

/* =========================================================================
 * Wave 23A Cinema HUD Menu Entrypoints (Donor Leaf 0x05ab8790, Rows 2689..2693)
 * 0 new .so modules, 0 B new RX cave, 0 NVRAM, lock-free 0-svc hud_get()!
 * ========================================================================= */
u32 hud_avail(void) {
    ensure_labels();
    return 0u; /* Always enabled in Stills & Movie! */
}

u32 hud_cond(void) {
    ensure_labels();
    return 1u;
}

u32 hud_get(void) {
    volatile struct data *d = DATA();
    u32 st = __atomic_load_n(&d->hud_staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= XPAN_HUD_NSTATES) return st - 1u;
    u32 m = __atomic_load_n(&d->hud_mode, __ATOMIC_ACQUIRE);
    return (m < XPAN_HUD_NSTATES) ? m : XPAN_HUD_ACTIVE_MODS;
}

void hud_set(u32 raw) {
    ensure_labels();
    if (raw < XPAN_HUD_NSTATES) {
        __atomic_store_n(&DATA()->hud_staged, raw + 1u, __ATOMIC_RELEASE);
    }
}

u32 hud_commit(u32 alias) {
    static const char hud_toasts_z[] =
        "ACTIVE MODS\0"
        "MODS + OPTICS\0"
        "FULL PRO HUD\0"
        "TOASTS ONLY\0"
        "OFF\0";
    volatile struct data *d = DATA();
    __atomic_store_n(&d->hud_staged, 0u, __ATOMIC_RELEASE);
    u32 target = XPAN_NONE;
    for (u32 k = 0u; k < XPAN_HUD_NSTATES; k++) {
        if (HUD_ALIASES[k] == alias) { target = k; break; }
    }
    if (target >= XPAN_HUD_NSTATES) return 0u;
    __atomic_store_n(&d->hud_mode, target, __ATOMIC_RELEASE);
    __atomic_store_n(&d->swipe_clean_mute, 0u, __ATOMIC_RELEASE);
    d->hud_commits++;
    u32 acc = (target == XPAN_HUD_OFF) ? XPAN_ACCENT_SLATE : XPAN_ACCENT_CYAN;
    /* Always confirm HUD mode change via UXMB / Zone B so operator gets immediate visual receipt */
    xpan_qtoast_join(d, "HUD", xpan_zstr_nth(hud_toasts_z, target, XPAN_HUD_NSTATES), acc, XPAN_TOAST_EVENT_MS, UX_PRIO_WARN);
    request_appfw_redraw();
    return 1u;
}

/* =========================================================================
 * Live EVF/LCD Stills Framing Mask + 60 fps Cinema OSD Toast Hook (0x1798fc8)
 * =========================================================================
 * Wraps ux::gfxeng::GraphicsEngine::drawFramebuffer(GraphicsEngine *gfxeng) via
 * magic-checked RX cave 0x1656060..0x1656097.
 *   - Playback, Menus, Fn, Modal Dialogs, Focus Magnifier, or idle Off:
 *     zero-overhead pass-through to stock drawFramebuffer (with 2-FB 0x12e478 wipe on transition).
 *   - Stills/Movie Live-View (sysmode in {2, 3}, active LCD 3:2 or EVF 4:3 shooting screen):
 *     executes exact libObj GraphicsEngine::drawFramebuffer sequence, waits GRM_gpermFinish(),
 *     paints idempotent HUD-preserving cinema black bars (in Stills Pano Crop) + 60 fps Cinema
 *     OSD Toast Banner (boot / Film Stock / Open Gate / Aspect / Anamorphic / FX), drains writes
 *     with dsb sy, and calls 0x1133e4(x20) (invoking ops[+0xc8] scope_osd + hardware display swap!).
 */
/* Compact dirty-tracking and peer-compositor helpers (noinline keeps L37 .so well under 65,520 B!) */
__attribute__((noinline))
static void xpan_sync_flag(volatile struct data *d, int active, volatile u32 *had, int always_dirty) {
    if (active) {
        if (always_dirty || !(*had)) d->dirty_boost = 2u;
    } else if (*had) {
        *had = 0u;
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
    }
}

__attribute__((noinline))
static void xpan_sync_key(volatile struct data *d, int active, u32 key, volatile u32 *had, volatile u32 *last_key) {
    if (active) {
        if (!(*had) || *last_key != key) d->dirty_boost = 2u;
    } else if (*had) {
        *had = 0u;
        *last_key = 0u;
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
    }
}

__attribute__((noinline))
static int xpan_peer_ready(peer_offbmp_render_fn_t fn, u32 sm) {
    return (fn != 0 && fn(0, 0u, 0u, 0u, 0u, sm) != 0u);
}

struct xpan_peer_stat_desc {
    u16 had_off;
    u16 drw_off;
};

#define XPAN_OB_W33_MASK ((1u << XPAN_OB_IBIS) | (1u << XPAN_OB_UXER) | (1u << XPAN_OB_UHDR) | (1u << XPAN_OB_ARCADE))

static const struct xpan_peer_stat_desc XPAN_PEER_STATS[XPAN_OB_COUNT] = {
    [XPAN_OB_ASTRO]  = { (u16)__builtin_offsetof(struct data, had_astro_hud),  (u16)__builtin_offsetof(struct data, astro_draws)  },
    [XPAN_OB_AUDIO]  = { (u16)__builtin_offsetof(struct data, had_audio_hud),  (u16)__builtin_offsetof(struct data, audio_draws)  },
    [XPAN_OB_VITALS] = { (u16)__builtin_offsetof(struct data, had_vitals_hud), (u16)__builtin_offsetof(struct data, vitals_draws) },
    [XPAN_OB_FIZ]    = { (u16)__builtin_offsetof(struct data, had_fiz_hud),    (u16)__builtin_offsetof(struct data, fiz_draws)    },
    [XPAN_OB_IBIS]   = { (u16)__builtin_offsetof(struct data, had_ibis_hud),   (u16)__builtin_offsetof(struct data, ibis_draws)   },
    [XPAN_OB_UXER]   = { (u16)__builtin_offsetof(struct data, had_uxer_hud),   (u16)__builtin_offsetof(struct data, uxer_draws)   },
    [XPAN_OB_UHDR]   = { (u16)__builtin_offsetof(struct data, had_uhdr_hud),   (u16)__builtin_offsetof(struct data, uhdr_draws)   },
    [XPAN_OB_SLATE]  = { (u16)__builtin_offsetof(struct data, had_slate_card), (u16)__builtin_offsetof(struct data, slate_draws)  },
    [XPAN_OB_GHOST]  = { (u16)__builtin_offsetof(struct data, had_ghost_hud),  (u16)__builtin_offsetof(struct data, ghost_draws)  },
    [XPAN_OB_FFX]    = { (u16)__builtin_offsetof(struct data, had_ffx_hud),    (u16)__builtin_offsetof(struct data, ffx_draws)    },
    [XPAN_OB_ARCADE] = { (u16)__builtin_offsetof(struct data, had_arcade_hud), (u16)__builtin_offsetof(struct data, arcade_draws) },
};

__attribute__((noinline))
static void xpan_sync_all_peers(volatile struct data *d, const u8 p_act[XPAN_OB_COUNT]) {
    volatile u8 *base = (volatile u8 *)d;
    for (u32 i = 0u; i < XPAN_OB_COUNT; i++) {
        u32 off = XPAN_PEER_STATS[i].had_off;
        if (((XPAN_OB_W33_MASK >> i) & 1u) == 0u) {
            xpan_sync_flag(d, (int)p_act[i], (volatile u32 *)(base + off), (i == XPAN_OB_SLATE) ? 1 : 0);
        } else {
            volatile u8 *h8 = base + off;
            if (p_act[i]) {
                if (!(*h8)) d->dirty_boost = 2u;
            } else if (*h8) {
                *h8 = 0u;
                if (d->clear_ticks < 2u) d->clear_ticks = 2u;
            }
        }
    }
}

__attribute__((noinline))
static int xpan_clear_all_peer_had(volatile struct data *d) {
    volatile u8 *base = (volatile u8 *)d;
    int any = 0;
    for (u32 i = 0u; i < XPAN_OB_COUNT; i++) {
        u32 off = XPAN_PEER_STATS[i].had_off;
        if (((XPAN_OB_W33_MASK >> i) & 1u) == 0u) {
            volatile u32 *h32 = (volatile u32 *)(base + off);
            if (*h32) { *h32 = 0u; any = 1; }
        } else {
            volatile u8 *h8 = base + off;
            if (*h8) { *h8 = 0u; any = 1; }
        }
    }
    return any;
}

__attribute__((noinline))
static void xpan_run_peer_range(volatile struct data *d,
                                const peer_offbmp_render_fn_t p_fn[XPAN_OB_COUNT],
                                const u8 p_act[XPAN_OB_COUNT], u32 i0, u32 i1,
                                void *virt, u32 w, u32 h, u32 rowpx, u32 fmt, u32 sm) {
    volatile u8 *base = (volatile u8 *)d;
    for (u32 i = i0; i < i1; i++) {
        if (!p_act[i] || !p_fn[i]) continue;
        if (p_fn[i](virt, w, h, rowpx, fmt, sm) != 0u) {
            u32 hoff = XPAN_PEER_STATS[i].had_off;
            u32 doff = XPAN_PEER_STATS[i].drw_off;
            if (((XPAN_OB_W33_MASK >> i) & 1u) == 0u) {
                *(volatile u32 *)(base + hoff) = 1u;
                (*(volatile u32 *)(base + doff))++;
            } else {
                *(volatile u8 *)(base + hoff) = 1u;
                (*(volatile u16 *)(base + doff))++;
                d->w33_peer_draws++;
            }
        }
    }
}

__attribute__((noinline)) u32 xpan_get_surround_view(void) {
    return ((__atomic_load_n(&DATA()->last_bar_h, __ATOMIC_ACQUIRE) & XPAN_SURROUND_VIEW_BIT) != 0u) ? 1u : 0u;
}

__attribute__((noinline)) u32 xpan_set_surround_view(u32 on) {
    volatile struct data *d = DATA();
    u32 bit = (on != 0u) ? XPAN_SURROUND_VIEW_BIT : 0u;
    u32 cur = __atomic_load_n(&d->last_bar_h, __ATOMIC_ACQUIRE);
    for (;;) {
        u32 nxt = (cur & ~XPAN_SURROUND_VIEW_BIT) | bit;
        if (__atomic_compare_exchange_n(&d->last_bar_h, &cur, nxt, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
    d->dirty_boost = 2u;
    d->clear_ticks = 2u;
    (void)ux_post_toast_bus(&d->ux_bus, UX_SRC_XPAN, UX_PRIO_ACTION,
                            (on != 0u) ? UX_ACCENT_TEAL : UX_ACCENT_SLATE,
                            XPAN_TOAST_EVENT_MS, UX_TF_REPLACE_SRC,
                            (on != 0u) ? "PANO \xC2\xB7 SURROUND VIEW ON" : "PANO \xC2\xB7 SOLID BLACKOUT");
    request_appfw_redraw();
    return (on != 0u) ? 1u : 0u;
}

__attribute__((noinline)) u32 xpan_toggle_surround_view(void) {
    return xpan_set_surround_view(xpan_get_surround_view() ? 0u : 1u);
}

u32 xpan_hook_draw_fb(void *gfxeng) {
    volatile struct data *d = DATA();
    u32 cur_mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    u32 cur_crop = __atomic_load_n(&d->crop_ratio, __ATOMIC_ACQUIRE);
    if (cur_crop == 0u && (cur_mode == XPAN_MODE_65_24 || cur_mode == XPAN_MODE_235_1)) cur_crop = cur_mode;
    if (cur_crop >= XPAN_CROP_COUNT) cur_crop = 0u;
    u32 sm  = read_sysmode_direct();
    /* Wave 21: give the RAM-only CP wake engine its early, lock-free frame tick. */
    wake_heal_tick_fn_t wh_tick = probe_wake_heal();
    if (wh_tick) (void)wh_tick(sm);
    u32 sid = read_active_screen_id();

    u32 disp_num = 0u, disp_den = 0u;
    u32 panel_kind = xpan_liveview_panel_aspect(sid, &disp_num, &disp_den);
    int is_liveview = ((sm == 2u || sm == 3u) && (panel_kind != 0u) && (gfxeng != 0));
    u32 rec_active = is_liveview ? read_rec_active_direct() : 0u;

    /* Discover Wave 15.1 frame_guides_c2_v1 lock-free (Frame Guides + Matte + Composition Grid!) */
    u32 fg_mode = 0u, fg_matte = 2u, fg_grid = 0u, fg_seq = 0u, fg_kind = 0u;
    fg_render_fn_t fg_render_fn = 0;
    int has_fg = probe_peer_frame_guides(&fg_mode, &fg_matte, &fg_grid, &fg_seq, &fg_kind, &fg_render_fn);

    /* Poll lock-free RAM state across suite modules for toast notifications, status pill & active OG/DSQ geometry.
     * Any user UX_PRIO_ACTION (non-swipe) clears swipe_clean_mute BEFORE we snapshot swipe_mute below! */
    u32 og_mode = 0u, dsq_idx = 0u, film_roll = 0u, sfx_mode = 0u, sfx_armed = 0u, scope_mode = 0u;
    xpan_poll_toast_triggers(d, sm, cur_crop, rec_active, has_fg, fg_mode, fg_matte, fg_grid, fg_seq, fg_kind,
                             &og_mode, &dsq_idx, &film_roll, &sfx_mode, &sfx_armed, &scope_mode);

    u32 toast_elapsed_ms = 0u;
    if (!is_liveview) {
        /* Leaving LiveView (e.g. Menu 0x2e1, Fn, Caution Dialog, Focus Magnifier, Playback):
           immediately dismiss any active toast and arm 2-FB clean wipe for ZERO menu overlap!
           Note: newly queued d->toast_pending stays armed so it plays cleanly upon return to LiveView! */
        if (d->toast_active || d->had_toast_drawn) {
            d->toast_active    = 0u;
            d->had_toast_drawn = 0u;
            if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        }
    } else {
        if (d->toast_pending) {
            d->toast_start_ms = xpan_now_ms(d);
            d->toast_active   = 1u;
            d->toast_pending  = 0u;
        }
        if (d->toast_active) {
            u64 now_ms = xpan_now_ms(d);
            toast_elapsed_ms = (now_ms >= d->toast_start_ms) ? (u32)(now_ms - d->toast_start_ms) : 0u;
            if (toast_elapsed_ms >= d->toast_dur_ms) {
                d->toast_active    = 0u;
                d->had_toast_drawn = 0u;
                if (d->clear_ticks < 2u) d->clear_ticks = 2u;
            }
        }
    }

    /* Wave 19 Cinema Telemetry Pro + Ver. 2.01 DISP sampler (0 writes, prologue-guarded!) */
    struct xpan_cinema_telem telem;
    if (is_liveview) {
        read_cinema_telemetry_direct(sm, panel_kind, &telem);
    } else {
        telem.focal_mm = 0u; telem.aperture_x10 = 0u; telem.apsc_mode = 0u;
        telem.focus_dist_mm = 0u; telem.imager_temp_c = XPAN_TEMP_INVALID;
        telem.board_temp_c = XPAN_TEMP_INVALID; telem.temp_warn = 0u;
        telem.batt_mv = 0u; telem.disp_mode = 0u;
    }

    /* Wave 33.2 Round 3B: Default-ON Cinema Overlays!
     * Enabled Cinema Lab overlays render IMMEDIATELY by default regardless of Sony's active DISP mode
     * (including DISP=NO_INFO / sid 2,4,9,10,11!). They ONLY hide when swipe_clean_mute == 1
     * (explicit Stage-2 Clean View), hud_mode == XPAN_HUD_OFF, or MONITOR_OFF (6). */
    u32 swipe_mute = __atomic_load_n(&d->swipe_clean_mute, __ATOMIC_ACQUIRE);
    int is_clean_disp = (telem.disp_mode == XPAN_DISP_MON_OFF);
    int lv_vis      = (is_liveview && !swipe_mute && !is_clean_disp);
    int bars_active = (lv_vis && (sm == 2u) &&
                       (cur_crop >= 1u && cur_crop < XPAN_CROP_COUNT));
    u32 surround_view = ((__atomic_load_n(&d->last_bar_h, __ATOMIC_ACQUIRE) & XPAN_SURROUND_VIEW_BIT) != 0u) ? 1u : 0u;
    u32 bars_key = cur_crop | (surround_view ? 0x100u : 0u);
    u32 fc_active = (lv_vis && has_fg && (fg_mode != 0u || fg_grid != 0u)) ? read_scope_fc_active(sm) : 0u;
    int fg_active = (lv_vis && has_fg && fg_render_fn != 0 && (fg_mode != 0u || fg_grid != 0u));
    u32 fg_key = fg_active
        ? (1u | (fg_mode << 1u) | (fg_matte << 5u) | ((og_mode & 0xFu) << 8u) |
           ((dsq_idx & 0xFu) << 12u) | ((bars_active ? cur_mode : 0u) << 16u) |
           (fc_active << 18u) | ((sm & 7u) << 19u) | ((panel_kind & 3u) << 22u) |
           ((fg_grid & 0x3Fu) << 24u))
        : 0u;

    u32 hud_mode = __atomic_load_n(&d->hud_mode, __ATOMIC_ACQUIRE);
    if (hud_mode >= XPAN_HUD_NSTATES) hud_mode = XPAN_HUD_ACTIVE_MODS;
    u32 eff_hud  = swipe_mute ? XPAN_HUD_OFF : hud_mode;

    /* Wave 31 Subtlety #2: Zero-Distraction Rolling dismisses any pending/active UX_PRIO_INFO toast on REC */
    if (rec_active != 0u && d->active_toast_prio >= UX_PRIO_INFO) {
        if (d->toast_pending) {
            d->toast_pending = 0u;
            d->toast_rec_suppressed++;
        }
        if (d->toast_active || d->had_toast_drawn) {
            d->toast_active    = 0u;
            d->had_toast_drawn = 0u;
            if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        }
    }

    int clean_view     = (eff_hud == XPAN_HUD_OFF);
    int toast_draw_now = (is_liveview && d->toast_active != 0u &&
                          !is_clean_disp &&
                          !(rec_active != 0u && d->active_toast_prio >= UX_PRIO_INFO) &&
                          (!clean_view || d->active_toast_prio == UX_PRIO_WARN));
    const volatile char *toast_str = (d->active_toast_text[0] != '\0') ? d->active_toast_text : d->toast_text;

    /* Wave 19/23/32.3 Cross-Mod Hygiene: Suppress Focus Rack bottom HUD in Astro Night Red (0 scotopic glare!),
     * suppress idle lv_armed Focus Rack pill on DISP=NO_INFO, HUD=Off, or Swipe Clean View while keeping active pulls (prog<=100)! */
    u32 fcrk_hud_acc = 0u, fcrk_hud_prog = 0xFFFFFFFFu, fcrk_hud_seq = 0u;
    char fcrk_hud_txt[36];
    int fcrk_hud_active = (is_liveview && scope_mode != 10u &&
                           read_fcrk_hud_pill(&fcrk_hud_acc, &fcrk_hud_prog, &fcrk_hud_seq, fcrk_hud_txt) &&
                           ((!is_clean_disp && !clean_view) || fcrk_hud_prog <= 100u));

    /* Wave 18/19 Live Monitor Previews for Stills Film FX (Gallery Frame, Seqlock Onion-Skin Ghost, 35mm Grain, Anamorphic) */
    const u8 *sfx_ghost_y = 0;
    u32 sfx_ghost_seq = 0u;
    int sfx_prev_active = 0;
    if (lv_vis && sm == 2u && sfx_mode >= 1u && sfx_mode <= 8u && scope_mode != 9u && scope_mode != 10u) {
        if (sfx_mode == 8u) {
            sfx_prev_active = 1;
        } else if (sfx_mode == 4u || sfx_mode == 7u) {
            if (sfx_armed > 0u && read_peer_sfx_ghost_copy((u8 *)(void *)d->ghost_buf, &sfx_ghost_seq)) {
                sfx_ghost_y = (const u8 *)(const void *)d->ghost_buf;
                sfx_prev_active = 1;
            }
        } else if (!is_clean_disp) {
            if ((sfx_mode >= 1u && sfx_mode <= 3u) || ((sfx_mode == 5u || sfx_mode == 6u) && dsq_idx == 0u)) {
                sfx_prev_active = 1;
            }
        }
    }
    u32 sfx_prev_key = sfx_prev_active
        ? (1u | (sfx_mode << 1u) | ((dsq_idx & 0xFu) << 5u) | ((u32)(is_clean_disp ? 1u : 0u) << 9u) |
           ((sfx_ghost_seq & 0xFFFFu) << 12u))
        : 0u;

    /* Wave 23A/24 Peer State Snapshot for Zone A Active Mods Pill, Proxy-OFF Warning, Hyperfocal, ETTR & Slate */
    u32 ff60_mode  = (is_liveview && sm == 3u) ? read_peer_ff60p_mode() : 0u;
    u32 mlut_mode  = is_liveview ? read_peer_mlut_mode() : 0u;
    u32 ps_mode    = (is_liveview && sm == 2u) ? read_peer_pixel_shift_mode() : 0u;
    u32 wh_pending = is_liveview ? read_peer_wake_heal_pending() : 0u;
    int is_241     = (sm == 3u && (og_mode >= 3u || ff60_mode == 3u));

    /* Wave 24/32.1: Live Proxy Safety & Smart Auto-Gate (2=auto-muted safely by proxy_autogate_c2_v1, 1=warn fallback) */
    u32 proxy_on   = (is_liveview && sm == 3u) ? read_proxy_rec_on_direct() : 0u;
    u32 prx_auto   = (proxy_on != 0u) ? read_proxy_autogate_active() : 0u;
    u32 is_120p    = (sm == 3u) ? read_movie_120p_direct() : 0u;
    u32 is_2core   = (sm == 3u && (ff60_mode == 2u || ff60_mode == 3u || is_120p != 0u)) ? 1u : 0u;
    u32 is_gated   = (sm == 3u && (ff60_mode >= 1u || is_120p != 0u)) ? 1u : 0u;
    u32 proxy_warn = (proxy_on != 0u) ? (prx_auto ? (is_gated ? 2u : 0u) : (is_2core ? 1u : 0u)) : 0u;
    d->proxy_pill_on = proxy_warn;
    if (proxy_warn != 0u && d->watch_proxy_warn == 0u) {
        int is_w = (proxy_warn == 1u);
        d->watch_proxy_warn = proxy_warn;
        (void)ux_post_toast_bus(&d->ux_bus, UX_SRC_HUD,
                                is_w ? UX_PRIO_WARN : UX_PRIO_INFO,
                                is_w ? UX_ACCENT_GOLD : UX_ACCENT_TEAL,
                                is_w ? 3000u : 1800u, UX_TF_REPLACE_SRC,
                                is_w ? "PROXY REC ON \xC2\xB7 TURN OFF FOR 120P"
                                     : "PROXY AUTO-MUTED \xC2\xB7 HIGH-FPS");
        if (xpan_poll_uxmb_bus(d) && d->toast_pending) {
            d->toast_start_ms = xpan_now_ms(d);
            d->toast_active   = 1u;
            d->toast_pending  = 0u;
            toast_elapsed_ms  = 0u;
            toast_draw_now    = (is_liveview && telem.disp_mode != XPAN_DISP_MON_OFF);
            toast_str         = (d->active_toast_text[0] != '\0') ? d->active_toast_text : d->toast_text;
        }
    } else if (proxy_warn == 0u) {
        d->watch_proxy_warn = 0u;
    }

    /* Wave 24 Feature 1 & 2 lock-free peer telemetry snapshots (Hyperfocal Lock + Live Auto-ETTR) */
    struct w24_hyp_peer hyp_peer;
    int has_hyp_peer = is_liveview ? probe_peer_hyp(&hyp_peer) : 0;
    const struct w24_hyp_peer *hyp_ptr = has_hyp_peer ? &hyp_peer : 0;
    if (has_hyp_peer) d->last_hyp_seq = hyp_peer.seq;

    struct w24_ettr_peer ettr_peer;
    int has_ettr_peer = is_liveview ? probe_peer_ettr(&ettr_peer) : 0;
    const struct w24_ettr_peer *ettr_ptr = has_ettr_peer ? &ettr_peer : 0;
    if (has_ettr_peer) d->last_ettr_seq = ettr_peer.seq;

    /* Wave 24..33: Lock-free OffBitmap peer compositor hooks (0 B new RX cave!).
     * Subtlety #3 (Master Clean-View): HUD=Off & Swipe Clean View mute floating informational peers
     * while Playback (sm==4) ALWAYS renders Ultra HDR ('UHDR') & Film-Roll ID ('UXER') badges! */
    int is_playback = (sm == 4u && gfxeng != 0 &&
                       sid != 0x2e1u && sid != 0x31au && sid != 0x4b7u &&
                       !(sid >= 0xc4u && sid <= 0xd1u));
    int hud_peer_ok = (lv_vis && !clean_view && scope_mode != 10u);
    peer_offbmp_render_fn_t p_fn[XPAN_OB_COUNT];
    u8 p_act[XPAN_OB_COUNT];
    u32 peer_allow_mask =
        ((lv_vis)                                                  ? ((1u << XPAN_OB_ASTRO) | (1u << XPAN_OB_GHOST) | (1u << XPAN_OB_FFX)) : 0u) |
        ((hud_peer_ok)                                             ? ((1u << XPAN_OB_AUDIO) | (1u << XPAN_OB_VITALS) | (1u << XPAN_OB_FIZ) | (1u << XPAN_OB_IBIS)) : 0u) |
        ((is_playback || (is_liveview && !is_clean_disp))          ? (1u << XPAN_OB_UXER) : 0u) |
        ((is_playback || (lv_vis && sm == 2u && scope_mode != 10u))? (1u << XPAN_OB_UHDR) : 0u) |
        ((is_liveview)                                             ? (1u << XPAN_OB_SLATE) : 0u) |
        ((is_liveview && rec_active == 0u)                         ? (1u << XPAN_OB_ARCADE) : 0u);
    u32 any_peer_act = 0u;
    for (u32 i = 0u; i < XPAN_OB_COUNT; i++) {
        p_fn[i]  = ((peer_allow_mask >> i) & 1u) ? probe_peer_offbmp_idx(i) : 0;
        p_act[i] = (u8)(xpan_peer_ready(p_fn[i], sm) ? 1u : 0u);
        if (p_act[i]) any_peer_act |= (1u << i);
    }
    int rec_tally_active = (is_liveview && rec_active != 0u && !clean_view &&
                            telem.disp_mode != XPAN_DISP_MON_OFF && scope_mode != 10u);

    /* Wave 23A/24/31 Zone A Ambient Active Mods Pill (Pure Stock = 0 px; Clean-View preserves PRX!/HOT!/BATT!) */
    char status_txt[72];
    u32 status_acc = XPAN_ACCENT_CYAN;
    u32 status_hash = 0u;
    if (is_liveview && !toast_draw_now && telem.disp_mode != XPAN_DISP_MON_OFF && (!is_clean_disp || clean_view)) {
        u32 cl_inh_s = 1u;
        u32 cl_val_s = read_creative_look_direct(&cl_inh_s);
        status_hash = xpan_build_status_pill_v3(sm, eff_hud, cur_crop, og_mode, ff60_mode, dsq_idx,
                                                film_roll, cl_val_s, cl_inh_s, mlut_mode, ps_mode, wh_pending,
                                                sfx_mode, sfx_armed, scope_mode,
                                                proxy_warn, hyp_ptr, ettr_ptr,
                                                &telem, status_txt, &status_acc);
    } else {
        status_txt[0] = '\0';
    }
    int status_pill_active = (status_hash != 0u);

    /* Wave 23A/24/25 Zone D3 Telemetry Pro Focus Tape Strip:
     *   Shown when HUD == Full Pro HUD OR when Hyperfocal Lock / AF Focus Range Limiter is armed (< Toasts Only)! */
    int has_telem_data = ((telem.focal_mm >= 4u && telem.focal_mm <= 2000u) ||
                          (telem.aperture_x10 >= 5u && telem.aperture_x10 <= 640u) ||
                          (telem.imager_temp_c > 0 && telem.imager_temp_c < 150) ||
                          (telem.batt_mv >= 3000u && telem.batt_mv <= 25000u) ||
                          (has_hyp_peer && (hyp_peer.hyperfocal_mm > 0u || hyp_peer.lim_active != 0u)));
    int hyp_force_d3 = (has_hyp_peer && (hyp_peer.locked != 0u || hyp_peer.lim_active != 0u) &&
                        eff_hud < XPAN_HUD_TOASTS_ONLY);
    int telem_pro_active = (is_liveview && (eff_hud == XPAN_HUD_FULL_PRO || hyp_force_d3) &&
                            !is_clean_disp && scope_mode != 10u && has_telem_data);
    u32 telem_pro_hash = telem_pro_active
        ? (1u ^ (telem.focal_mm * 31u) ^ ((u32)telem.aperture_x10 << 10u) ^
           (telem.focus_dist_mm << 1u) ^ ((u32)telem.imager_temp_c << 20u) ^
           (((telem.batt_mv + 50u) / 100u) << 14u) ^ (telem.temp_warn << 28u) ^
           (has_hyp_peer ? ((hyp_peer.seq * 131u) ^ (hyp_peer.locked << 29u) ^
                            (hyp_peer.lim_active << 30u) ^ ((u32)hyp_peer.lim_lo_dm << 16u) ^ (u32)hyp_peer.lim_hi_dm) : 0u) ^
           (has_ettr_peer ? ((u32)(ettr_peer.headroom_ev_x10 + 100) << 22u) : 0u))
        : 0u;

    /* Wave 33 Opt-In Camera Arcade ('ARCD'): when drawing, cleanly yield floating Cinema HUD tags &
     * overlays so the viewport is unobstructed, while preserving P0 WARN toasts and 2-FB wipe on exit! */
    int arcade_active = (p_act[XPAN_OB_ARCADE] != 0u);
    if (arcade_active) {
        bars_active = 0; fg_active = 0; fcrk_hud_active = 0; status_pill_active = 0;
        sfx_prev_active = 0; telem_pro_active = 0; rec_tally_active = 0;
        if (d->active_toast_prio != UX_PRIO_WARN) toast_draw_now = 0;
        for (u32 i = 0u; i < XPAN_OB_ARCADE; i++) p_act[i] = 0u;
        any_peer_act = (1u << XPAN_OB_ARCADE);
    }

    /* Wave 32.3 / 33: Publish live muteable-overlay presence for swipe_clean_ui_cave.S (pure-stock stays 100% silent!).
     * Includes IBIS Assist, Menu Icons & UX shooting HUD, and Ultra HDR active badge so Stage-2 swipe hides them too! */
    if (lv_vis && !arcade_active) {
        u32 muteable_peers = any_peer_act & ~((1u << XPAN_OB_SLATE) | (1u << XPAN_OB_ARCADE));
        u32 ov = (bars_active || fg_active || (fcrk_hud_active && fcrk_hud_prog > 100u) ||
                  (status_pill_active && hud_mode != XPAN_HUD_OFF) ||
                  sfx_prev_active || telem_pro_active || (muteable_peers != 0u) ||
                  rec_tally_active) ? 1u : 0u;
        if (ov || !toast_draw_now) {
            __atomic_store_n(&d->swipe_has_overlays, ov, __ATOMIC_RELEASE);
        }
    }

    /* Wave 41 True 100% Zero-Icon Clean Glass Wipe (strictly LiveView ONLY — NEVER wipes Menu/Fn/Playback/Caution!) */
    int clean_glass = (is_liveview && swipe_mute != 0u && !arcade_active && !is_clean_disp);
    if (!clean_glass && (d->last_bar_h & XPAN_CLEAN_WIPE_BIT) != 0u) {
        d->last_bar_h &= ~XPAN_CLEAN_WIPE_BIT;
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
    } else if (clean_glass && (d->last_bar_h & XPAN_CLEAN_WIPE_BIT) == 0u) {
        if (d->dirty_boost < 2u) d->dirty_boost = 2u;
    }

    int active = bars_active || fg_active || toast_draw_now || fcrk_hud_active ||
                 status_pill_active || sfx_prev_active || telem_pro_active ||
                 (any_peer_act != 0u) || rec_tally_active || clean_glass;

    if (!active) {
        int had_any = xpan_clear_all_peer_had(d);
        if (had_any || d->had_bars_drawn || d->had_fg_drawn || d->had_toast_drawn || d->had_fcrk_hud ||
            d->had_status_pill || d->had_sfx_prev || d->had_telem_pro || d->had_rec_tally) {
            d->had_bars_drawn      = 0u;
            d->had_fg_drawn        = 0u;
            d->had_toast_drawn     = 0u;
            d->had_fcrk_hud        = 0u;
            d->had_status_pill     = 0u;
            d->had_sfx_prev        = 0u;
            d->had_telem_pro       = 0u;
            d->had_rec_tally       = 0u;
            d->last_drawn_mode     = 0u;
            d->last_fg_key         = 0u;
            d->last_fcrk_hud_seq   = 0u;
            d->last_status_hash    = 0u;
            d->last_sfx_prev_key   = 0u;
            d->last_telem_pro_hash = 0u;
            if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        }
        u32 wake_next_clear = 0u;
        if (d->clear_ticks > 0u && gfxeng != 0) {
#ifndef HOST_TEST
            u64 lb_clr = resolve_libobj_base();
            if (lb_clr && prologue_ok(lb_clr, LIBOBJ_FULL_DIRTY, G_FULL_DIRTY, 6u)) {
                LIBOBJ_FN(lb_clr, void (*)(void *), LIBOBJ_FULL_DIRTY)((void *)((u8 *)gfxeng + 0xf0u));
            }
#else
            host_force_full_dirty(gfxeng);
#endif
            *((volatile u8 *)gfxeng + 0x32au) = 1u;
            d->clear_ticks--;
            if (d->clear_ticks > 0u) wake_next_clear = 1u;
        }
        d->osd_skips++;
#ifndef HOST_TEST
        u32 rc = APPFW_FN(draw_fb_t, APPFW_PLT_DRAW_FB)(gfxeng);
#else
        u32 rc = host_stock_draw_fb(gfxeng, 1);
#endif
        if (wake_next_clear) request_appfw_redraw();
        return rc;
    }

#ifndef HOST_TEST
    u64 lb = resolve_libobj_base();
    if (!lb ||
        !prologue_ok(lb, LIBOBJ_DRAW_FB,    G_DRAW_FB,    8u) ||
        !prologue_ok(lb, LIBOBJ_GPERM,      G_GPERM,      4u) ||
        !prologue_ok(lb, LIBOBJ_FULL_DIRTY, G_FULL_DIRTY, 6u) ||
        !prologue_ok(lb, LIBOBJ_PREP_SWAP,  G_PREP_SWAP,  6u)) {
        d->offbmp_err = 1u;
        d->osd_skips++;
        return APPFW_FN(draw_fb_t, APPFW_PLT_DRAW_FB)(gfxeng);
    }

    xpan_sync_key(d, bars_active,        bars_key,        &d->had_bars_drawn,  &d->last_drawn_mode);
    xpan_sync_key(d, fg_active,          fg_key,          &d->had_fg_drawn,    &d->last_fg_key);
    xpan_sync_key(d, fcrk_hud_active,    fcrk_hud_seq,    &d->had_fcrk_hud,    &d->last_fcrk_hud_seq);
    xpan_sync_key(d, status_pill_active, status_hash,     &d->had_status_pill, &d->last_status_hash);
    xpan_sync_key(d, sfx_prev_active,    sfx_prev_key,    &d->had_sfx_prev,    &d->last_sfx_prev_key);
    xpan_sync_key(d, telem_pro_active,   telem_pro_hash,  &d->had_telem_pro,   &d->last_telem_pro_hash);
    xpan_sync_all_peers(d, p_act);
    xpan_sync_flag(d, rec_tally_active,  &d->had_rec_tally,  0);

    u8 *x19 = (u8 *)gfxeng;
    void *x20 = (void *)(x19 + 0xb0u);
    void *x20_40 = (void *)(x19 + 0xf0u); /* x20 + 0x40 (libObj + 0x1134dc) */

    int force_full_rect = 0;
    if (d->dirty_boost > 0u) {
        d->dirty_boost--;
        force_full_rect = 1;
    }
    if (d->clear_ticks > 0u) {
        d->clear_ticks--;
        force_full_rect = 1;
    }
    u32 static_peers = (1u << XPAN_OB_ASTRO) | (1u << XPAN_OB_UXER) | (1u << XPAN_OB_UHDR);
    if (toast_draw_now || clean_glass || (any_peer_act & ~static_peers) != 0u) {
        /* Force clean full-screen OffBitmap repaint on animating toast/peers/arcade/Clean Glass -> ZERO ghosts!
         * Static Playback/LiveView badges (ASTRO/UXER/UHDR) only repaint when Sony marks OSD dirty! */
        force_full_rect = 1;
    }

    /* Exact mirror of libObj.so + 0x174dbc..0x174e48 (widget render phase) */
    LIBOBJ_FN(lb, void (*)(void),   0x163560UL)();
    LIBOBJ_FN(lb, void (*)(void),   0x1584f0UL)();
    LIBOBJ_FN(lb, void (*)(void *), 0x16c9b0UL)(x20);
    if (force_full_rect) {
        LIBOBJ_FN(lb, void (*)(void *), LIBOBJ_FULL_DIRTY)(x20_40);
        x19[0x32au] = 1u;
    } else if (x19[0x32au] == 0u) {
        if ((LIBOBJ_FN(lb, u32 (*)(void), 0x163578UL)() & 0xffu) != 0u) {
            LIBOBJ_FN(lb, void (*)(void *), LIBOBJ_FULL_DIRTY)(x20_40);
            LIBOBJ_FN(lb, void (*)(void),   0x163594UL)();
        } else {
            LIBOBJ_FN(lb, void (*)(void *), 0x173d6cUL)(x19);
        }
    }
    if (LIBOBJ_FN(lb, u32 (*)(void *), 0x12dec0UL)(x20_40) == 0u) {
        LIBOBJ_FN(lb, void (*)(void),   0x1636f8UL)();
        x19[0x32au] = 0u;
        goto finish_gfx_ret0;
    }

    if (((bars_active && surround_view != 0u) || fg_active || fcrk_hud_active || status_pill_active || sfx_prev_active || telem_pro_active || ((any_peer_act & static_peers) != 0u) || rec_tally_active) && !force_full_rect) {
        LIBOBJ_FN(lb, void (*)(void *), LIBOBJ_FULL_DIRTY)(x20_40);
    }

    u16 rect[4];
    rect[0] = 0u; rect[1] = 0u; rect[2] = 0u; rect[3] = 0u;
    LIBOBJ_FN(lb, void (*)(void *, void *),         0x12e7b4UL)(x20_40, rect);
    LIBOBJ_FN(lb, void (*)(u32, u32, u32, u32),     0x163648UL)(rect[0], rect[1], rect[2], rect[3]);
    LIBOBJ_FN(lb, void (*)(void *, void *),         0x173fc4UL)(x19, rect);

    /* Inspect OffBitmap and wait GRM_gpermFinish() before compositing */
    u64 fbrm  = *(const volatile u64 *)(lb + LIBOBJ_FBRM_PTR);
    u64 fimpl = (fbrm  >= 0x10000ULL) ? *(const volatile u64 *)(fbrm  + 0x08ULL) : 0ULL;
    u64 slot  = (fimpl >= 0x10000ULL) ? *(const volatile u64 *)(fimpl + 0x70ULL) : 0ULL;
    u64 bmp   = (slot  >= 0x10000ULL) ? *(const volatile u64 *)(slot  + 0x00ULL) : 0ULL;
    u64 desc  = (bmp   >= 0x10000ULL) ? *(const volatile u64 *)(bmp   + 0x08ULL) : 0ULL;
    u64 virt  = (bmp   >= 0x10000ULL) ? *(const volatile u64 *)(bmp   + 0x10ULL) : 0ULL;

    if (desc >= 0x10000ULL && virt >= 0x10000ULL &&
        *(const volatile u32 *)(desc + 0x00ULL) == LIBOBJ_BMP_MAGIC) {
        u32 bmp_w = *(const volatile u16 *)(desc + 0x08ULL);
        u32 bmp_h = *(const volatile u16 *)(desc + 0x0aULL);
        u32 rowpx = *(const volatile u16 *)(desc + 0x18ULL);
        u32 fmt   = *(const volatile u32 *)(desc + 0x1cULL);
        if (bmp_w >= 320u && bmp_w <= 1920u && bmp_h >= 240u && bmp_h <= 1280u &&
            rowpx >= bmp_w && rowpx <= 2048u && (fmt == 1u || fmt == 2u)) {
            u32 bar_h = 0u, bar_w = 0u;
            if (bars_active) xpan_calc_crop_bars(bmp_w, bmp_h, disp_num, disp_den, cur_crop, &bar_h, &bar_w);
            if (bar_h > 0u || bar_w > 0u || fg_active || toast_draw_now || fcrk_hud_active || status_pill_active ||
                sfx_prev_active || telem_pro_active || (any_peer_act != 0u) || rec_tally_active || clean_glass) {
                (void)LIBOBJ_FN(lb, gperm_finish_t, LIBOBJ_GPERM)();
                if (clean_glass) {
                    xpan_wipe_offbitmap((void *)virt, bmp_w, bmp_h, rowpx, fmt);
                    d->last_bar_h |= XPAN_CLEAN_WIPE_BIT;
                }
                if (sfx_prev_active) {
                    xpan_paint_sfx_live_preview((void *)virt, bmp_w, bmp_h, rowpx, fmt,
                                                disp_num, disp_den,
                                                sfx_mode, dsq_idx, is_clean_disp, sfx_ghost_y);
                    d->had_sfx_prev      = 1u;
                    d->last_sfx_prev_key = sfx_prev_key;
                    d->sfx_prev_draws++;
                }
                if (bar_h > 0u || bar_w > 0u) {
                    if (bar_h > 0u) xpan_paint_bars_on_offbitmap_ex((void *)virt, bmp_w, bmp_h, rowpx, fmt, bar_h, surround_view);
                    else            xpan_paint_pillarbox_on_offbitmap_ex((void *)virt, bmp_w, bmp_h, rowpx, fmt, bar_w, surround_view);
                    d->last_bar_h      = (d->last_bar_h & XPAN_BAR_FLAGS_MASK) | (bar_h ? bar_h : bar_w);
                    d->had_bars_drawn  = 1u;
                    d->last_drawn_mode = bars_key;
                    d->osd_draws++;
                }
                if (rec_tally_active) {
                    xpan_paint_rec_tally_frame((void *)virt, bmp_w, bmp_h, rowpx, fmt);
                    d->had_rec_tally = 1u;
                    d->rec_tally_draws++;
                }
                if (fg_active) {
                    if (fg_render_fn((void *)virt, bmp_w, bmp_h, rowpx, fmt,
                                     sm, disp_num, disp_den,
                                     og_mode, dsq_idx, bars_active ? cur_mode : 0u, fc_active) != 0u) {
                        d->had_fg_drawn = 1u;
                        d->last_fg_key  = fg_key;
                        d->fg_draws++;
                    }
                }
                if (fcrk_hud_active) {
                    xpan_paint_focus_rack_zone_c((void *)virt, bmp_w, bmp_h, rowpx, fmt,
                                                 fcrk_hud_txt, fcrk_hud_acc, fcrk_hud_prog,
                                                 scope_mode, is_241);
                    d->had_fcrk_hud      = 1u;
                    d->last_fcrk_hud_seq = fcrk_hud_seq;
                    d->fcrk_hud_draws++;
                }
                if (telem_pro_active) {
                    xpan_paint_telem_pro_strip((void *)virt, bmp_w, bmp_h, rowpx, fmt, &telem, hyp_ptr, ettr_ptr);
                    d->had_telem_pro       = 1u;
                    d->last_telem_pro_hash = telem_pro_hash;
                    d->telem_pro_draws++;
                }
                if (status_pill_active) {
                    u32 avoid_y = 0u;
                    if (sfx_prev_active && (sfx_mode == 5u || sfx_mode == 6u) && dsq_idx == 0u) {
                        u32 abh = xpan_calc_aspect_bar_height(bmp_h, disp_num ? disp_num : 3u, disp_den ? disp_den : 2u,
                                                              (sfx_mode == 5u) ? 2u : 12u, (sfx_mode == 5u) ? 1u : 5u);
                        if (abh >= 8u) avoid_y = abh - 1u;
                    }
                    xpan_paint_micro_status_pill((void *)virt, bmp_w, bmp_h, rowpx, fmt,
                                                 status_txt, status_acc, avoid_y);
                    d->had_status_pill  = 1u;
                    d->last_status_hash = status_hash;
                    d->status_pill_draws++;
                }
                xpan_run_peer_range(d, p_fn, p_act, XPAN_OB_ASTRO, XPAN_OB_SLATE, (void *)virt, bmp_w, bmp_h, rowpx, fmt, sm);
                if (toast_draw_now) {
                    xpan_paint_toast_on_offbitmap((void *)virt, bmp_w, bmp_h, rowpx, fmt,
                                                  toast_str, d->toast_accent,
                                                  toast_elapsed_ms, d->toast_dur_ms);
                    d->had_toast_drawn = 1u;
                    d->toast_draws++;
                }
                xpan_run_peer_range(d, p_fn, p_act, XPAN_OB_SLATE, XPAN_OB_COUNT, (void *)virt, bmp_w, bmp_h, rowpx, fmt, sm);
                DSB_SY();
                d->last_wh    = (bmp_w << 16u) | (bmp_h & 0xFFFFu);
                d->offbmp_err = 0u;
            }
        } else {
            d->offbmp_err = 3u;
        }
    } else {
        d->offbmp_err = 2u;
    }

    /* Exact mirror of libObj.so + 0x174e4c..0x174e88:
       CRITICAL FIX: 0x1133e4 (PrepareSwap) takes x20 (gfxeng + 0xb0), NOT x20_40 (gfxeng + 0xf0)! */
    LIBOBJ_FN(lb, void (*)(void),   0x1637bcUL)();
    LIBOBJ_FN(lb, void (*)(void *), LIBOBJ_PREP_SWAP)(x20);
    x19[0x32au] = 0u;
    {
        u32 rv = 1u;
        if (0) { finish_gfx_ret0: rv = 0u; }
        LIBOBJ_FN(lb, void (*)(void *), 0x173a68UL)(x19);
        LIBOBJ_FN(lb, void (*)(void *), 0x173b60UL)(x19);
        LIBOBJ_FN(lb, void (*)(void *), 0x174098UL)(x19);
        if (!rv) return 0u;
    }

    if (toast_draw_now || d->clear_ticks > 0u || d->dirty_boost > 0u) {
        request_appfw_redraw();
    }
    return 1u;
#else
    xpan_sync_key(d, bars_active,        bars_key,        &d->had_bars_drawn,  &d->last_drawn_mode);
    xpan_sync_key(d, fg_active,          fg_key,          &d->had_fg_drawn,    &d->last_fg_key);
    xpan_sync_key(d, fcrk_hud_active,    fcrk_hud_seq,    &d->had_fcrk_hud,    &d->last_fcrk_hud_seq);
    xpan_sync_key(d, status_pill_active, status_hash,     &d->had_status_pill, &d->last_status_hash);
    xpan_sync_key(d, sfx_prev_active,    sfx_prev_key,    &d->had_sfx_prev,    &d->last_sfx_prev_key);
    xpan_sync_key(d, telem_pro_active,   telem_pro_hash,  &d->had_telem_pro,   &d->last_telem_pro_hash);
    xpan_sync_all_peers(d, p_act);
    xpan_sync_flag(d, rec_tally_active,  &d->had_rec_tally,  0);

    int force_full_rect = 0;
    if (d->dirty_boost > 0u) { d->dirty_boost--; force_full_rect = 1; }
    if (d->clear_ticks > 0u) { d->clear_ticks--; force_full_rect = 1; }
    if ((bars_active && surround_view != 0u) || toast_draw_now || fg_active || fcrk_hud_active || status_pill_active || sfx_prev_active ||
        telem_pro_active || (any_peer_act != 0u) || rec_tally_active || clean_glass) { force_full_rect = 1; }
    if (force_full_rect) {
        host_force_full_dirty(gfxeng);
        *((volatile u8 *)gfxeng + 0x32au) = 1u;
    }

    /* Simulate Sony rendering HUD widgets into OffBitmap BEFORE our pre-swap framing bar, guides + toast paint */
    (void)host_stock_draw_fb(gfxeng, 1);

    struct host_offbmp ob;
    if (host_get_offbitmap(&ob) == 0 && ob.virt && ob.magic == LIBOBJ_BMP_MAGIC &&
        ob.w >= 320u && ob.w <= 1920u && ob.h >= 240u && ob.h <= 1280u &&
        ob.rowpx >= ob.w && ob.rowpx <= 2048u && (ob.fmt == 1u || ob.fmt == 2u)) {
        u32 bar_h = 0u, bar_w = 0u;
        if (bars_active) xpan_calc_crop_bars(ob.w, ob.h, disp_num, disp_den, cur_crop, &bar_h, &bar_w);
        if (bar_h > 0u || bar_w > 0u || fg_active || toast_draw_now || fcrk_hud_active || status_pill_active ||
            sfx_prev_active || telem_pro_active || (any_peer_act != 0u) || rec_tally_active || clean_glass) {
            host_gperm_finish();
            if (clean_glass) {
                xpan_wipe_offbitmap(ob.virt, ob.w, ob.h, ob.rowpx, ob.fmt);
                d->last_bar_h |= XPAN_CLEAN_WIPE_BIT;
            }
            if (sfx_prev_active) {
                xpan_paint_sfx_live_preview(ob.virt, ob.w, ob.h, ob.rowpx, ob.fmt,
                                            disp_num, disp_den,
                                            sfx_mode, dsq_idx, is_clean_disp, sfx_ghost_y);
                d->had_sfx_prev      = 1u;
                d->last_sfx_prev_key = sfx_prev_key;
                d->sfx_prev_draws++;
            }
            if (bar_h > 0u || bar_w > 0u) {
                if (bar_h > 0u) xpan_paint_bars_on_offbitmap_ex(ob.virt, ob.w, ob.h, ob.rowpx, ob.fmt, bar_h, surround_view);
                else            xpan_paint_pillarbox_on_offbitmap_ex(ob.virt, ob.w, ob.h, ob.rowpx, ob.fmt, bar_w, surround_view);
                d->last_bar_h      = (d->last_bar_h & XPAN_BAR_FLAGS_MASK) | (bar_h ? bar_h : bar_w);
                d->had_bars_drawn  = 1u;
                d->last_drawn_mode = bars_key;
                d->osd_draws++;
            }
            if (rec_tally_active) {
                xpan_paint_rec_tally_frame(ob.virt, ob.w, ob.h, ob.rowpx, ob.fmt);
                d->had_rec_tally = 1u;
                d->rec_tally_draws++;
            }
            if (fg_active) {
                if (fg_render_fn(ob.virt, ob.w, ob.h, ob.rowpx, ob.fmt,
                                 sm, disp_num, disp_den,
                                 og_mode, dsq_idx, bars_active ? cur_mode : 0u, fc_active) != 0u) {
                    d->had_fg_drawn = 1u;
                    d->last_fg_key  = fg_key;
                    d->fg_draws++;
                }
            }
            if (fcrk_hud_active) {
                xpan_paint_focus_rack_zone_c(ob.virt, ob.w, ob.h, ob.rowpx, ob.fmt,
                                             fcrk_hud_txt, fcrk_hud_acc, fcrk_hud_prog,
                                             scope_mode, is_241);
                d->had_fcrk_hud      = 1u;
                d->last_fcrk_hud_seq = fcrk_hud_seq;
                d->fcrk_hud_draws++;
            }
            if (telem_pro_active) {
                xpan_paint_telem_pro_strip(ob.virt, ob.w, ob.h, ob.rowpx, ob.fmt, &telem, hyp_ptr, ettr_ptr);
                d->had_telem_pro       = 1u;
                d->last_telem_pro_hash = telem_pro_hash;
                d->telem_pro_draws++;
            }
            if (status_pill_active) {
                u32 avoid_y = 0u;
                if (sfx_prev_active && (sfx_mode == 5u || sfx_mode == 6u) && dsq_idx == 0u) {
                    u32 abh = xpan_calc_aspect_bar_height(ob.h, disp_num ? disp_num : 3u, disp_den ? disp_den : 2u,
                                                          (sfx_mode == 5u) ? 2u : 12u, (sfx_mode == 5u) ? 1u : 5u);
                    if (abh >= 8u) avoid_y = abh - 1u;
                }
                xpan_paint_micro_status_pill(ob.virt, ob.w, ob.h, ob.rowpx, ob.fmt,
                                             status_txt, status_acc, avoid_y);
                d->had_status_pill  = 1u;
                d->last_status_hash = status_hash;
                d->status_pill_draws++;
            }
            xpan_run_peer_range(d, p_fn, p_act, XPAN_OB_ASTRO, XPAN_OB_SLATE, ob.virt, ob.w, ob.h, ob.rowpx, ob.fmt, sm);
            if (toast_draw_now) {
                xpan_paint_toast_on_offbitmap(ob.virt, ob.w, ob.h, ob.rowpx, ob.fmt,
                                              toast_str, d->toast_accent,
                                              toast_elapsed_ms, d->toast_dur_ms);
                d->had_toast_drawn = 1u;
                d->toast_draws++;
            }
            xpan_run_peer_range(d, p_fn, p_act, XPAN_OB_SLATE, XPAN_OB_COUNT, ob.virt, ob.w, ob.h, ob.rowpx, ob.fmt, sm);
            d->last_wh    = (ob.w << 16u) | (ob.h & 0xFFFFu);
            d->offbmp_err = 0u;
        }
    } else {
        d->offbmp_err = 2u;
    }
    *((volatile u8 *)gfxeng + 0x32au) = 0u;
    if (toast_draw_now || d->clear_ticks > 0u || d->dirty_boost > 0u) {
        request_appfw_redraw();
    }
    return 1u;
#endif
}
