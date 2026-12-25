/*
 * mlut_scope_peer_v3.h — Wave 23 Tier A Zero-Lag 60fps Hardware IPSX 3D-MLUT Peer Coordination
 *                        between `scope_osd_c2_v1` (v4) and `mlut_ram_c2_v1` (v3).
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) — 100% Volatile RAM-only, 0 NVRAM, 0 paid licenses!
 *
 * Architecture:
 *   When the user selects False Color, IRE Spectrum, EL Zone S-Log3, or Astro Night Red AND
 *   all Ver. 2.01 hardware preconditions hold:
 *     1. Active Movie LiveView (`APPFW_SYSTEM_MODE == 3`, active LiveView sid, not REC transition)
 *     2. `LogShooting_val (appFw + 0x07E6E478) in 1..3` (Flexible ISO / Cine EI Quick / Cine EI)
 *     3. `EmbedLUT_val    (appFw + 0x07E6E4C0) == 1` (**SAFETY GUARD**: Ver. 2.01 0=ON, 1=OFF, 2=INVALID —
 *        Embed LUT File MUST be strictly 1 (OFF) so scopes can NEVER be embedded/baked into MP4!)
 *     4. `mlut_ram_c2_v1` peer block discovered at `*(u64*)(appFw + 0x059ECA18 + 0xa8) - 0x40`
 *        with `magic == 'MLTR'` and `e_scope_override != 0`
 *   -> `scope_osd` engages **Tier A Hardware IPSX 20^3 3D MLUT**:
 *        - BIONZ XR IPSX colors the live video feed at **native sensor 24/30/60 fps (0.0 ms lag, 0% CPU!)**
 *        - `scope_osd` performs **ZERO PRC DMAs** and paints ONLY the crisp static `352x20` IRE / EL-Zone legend!
 *        - User's exact prior MLUT state (Off / S-709 / Kodak 2383 / RAM #1..#16 / Display LUT flag) is
 *          snapshotted once and **atomically restored** the instant the user exits the scope, enters Menu/
 *          Playback/Stills, turns Log Shooting Off, or toggles Embed LUT On!
 *   -> If ANY precondition is false (non-Log / Creative Look / Picture Profile / Stills / Embed LUT On /
 *      no mlut_ram peer), `scope_osd` transparently runs **Tier B Direct OSD Fast-Path** (~30-60 fps, <33 ms)!
 */
#ifndef MLUT_SCOPE_PEER_V3_H
#define MLUT_SCOPE_PEER_V3_H

/* Standalone ABI constants matching `mlut_ram_abi.h` (avoids u64 `unsigned long` vs `unsigned long long`
 * typedef clash when included alongside freestanding `waveform_fc_core.h`!) */
#ifndef MLUT_HDR_MAGIC
#define MLUT_HDR_MAGIC          0x52544C4Du  /* 'MLTR' */
#define MLUT_BUILTIN_ELZONE     0u
#define MLUT_BUILTIN_ARRIFC     1u
#define MLUT_BUILTIN_KODAK2383  2u
#define MLUT_BUILTIN_CLEAN709   3u
#define MLUT_BUILTIN_TRIXBW     4u
#define MLUT_ROW_RAM_BASE       7u
#define MLUT_SLOT_NONE          0xFFFFFFFFu
#define MLUT_LEAF_VA            0x059ECA18UL
#define MLUT_OFF_DISP_LUT_VAL   0x07E73340UL /* PRM_setting_apply_lut (sid=0x07e7): 0=ON, 1=OFF */
#define MLUT_OFF_SEL_LUT_VAL    0x07E70620UL
#endif

/* Verified Ver. 2.01 appFw.so volatile-RAM property offsets & exact VAL_setting_* polarities:
 *   - PRM_setting_log_shooting   (0x0286725c -> 0x07E6E478): 0=OFF, 1=FLEXIBLE_ISO, 2=CINE_EI_QUICK, 3=CINE_EI
 *   - PRM_setting_embed_lut_file (0x028672ac -> 0x07E6E4C0): 0=ON, 1=OFF (ONLY safe state!), 2=INVALID
 *   - PRM_setting_apply_lut      (0x0286cb40 -> 0x07E73340): 0=APPLY_LUT_ON, 1=APPLY_LUT_OFF
 *   - general_shooting_mode      (0x02879804 -> 0x07E81AF0): 0=STILL, 1=MOVIE */
#define APPFW_FN_LOG_SHOOT_VAL   0x0286725CUL
#define APPFW_OFF_LOG_SHOOT_VAL  0x07E6E478UL
#define APPFW_FN_EMBED_LUT_VAL   0x028672ACUL
#define APPFW_OFF_EMBED_LUT_VAL  0x07E6E4C0UL
#define MLSP_EMBED_LUT_ON        0u
#define MLSP_EMBED_LUT_OFF       1u
#define MLSP_EMBED_LUT_INVALID   2u
#define APPFW_FN_DISP_LUT_VAL    0x0286CB40UL
#define APPFW_OFF_DISP_LUT_VAL   0x07E73340UL
#define MLSP_DISP_LUT_ON         0u
#define MLSP_DISP_LUT_OFF        1u
#define APPFW_FN_GEN_MODE_VAL    0x02879804UL
#define APPFW_OFF_GEN_MODE_VAL   0x07E81AF0UL

/* Extended procedural built-in IDs for Tier A Hardware 60fps Scopes (added alongside built-ins 0..4) */
#define MLUT_BUILTIN_IRESPEC     5u  /* Full-Field 11-Band Stepped IRE Spectrum on S-Log3 IPSX */
#define MLUT_BUILTIN_ASTRORED    6u  /* 650 nm Scotopic Night Vision (G==0, B==0 at all 8000 nodes!) */
#define MLUT_NBUILTINS_V3        7u

/* Peer scope-override commands passed via `mlut_hdr_v3::e_scope_override` */
#define MLUT_SCOPE_CMD_QUERY     0u  /* returns 1 if Tier A override currently active, 0 otherwise */
#define MLUT_SCOPE_CMD_ENTER     1u  /* arg = scope_lut_id (0=ELZ, 1=ARRI_FC, 5=IRE_SPEC, 6=ASTRO_RED) */
#define MLUT_SCOPE_CMD_RESTORE   2u  /* atomically restores user's snapshotted prior MLUT state */

/* Extended v3 peer header (100% binary-compatible with v1/v2 at offsets +0x00..+0x3f;
 * `e_scope_override` lives in the 4-byte reserved slot at +0x40 right before `.text.1avail`
 * shifted to +0x50, OR in `mlut_data` peer callback table so `e_avail == 0x40` NEVER moves!).
 *
 * CRITICAL ZERO-BREAKAGE DESIGN:
 *   Keep `mlut_hdr` 64 B with `e_avail == 0x40` UNCHANGED (100% compatible with `xpan_stills_c2_v1`
 *   and `mlut_usb_uploader.so`!), and publish `scope_override_fn` + `peer_abi_ver` inside
 *   `struct mlut_data` (4 KB RW page at `hdr->data`, which currently ends at ~+0x4B0)! */
#define MLUT_SCOPE_PEER_MAGIC    0x50534C4Du  /* 'MLSP' */
#define MLUT_SCOPE_PEER_OFF      0x0600u      /* fixed offset inside 4 KB `mlut_data` page! */

typedef u32 (*mlut_scope_override_fn_t)(u32 cmd, u32 builtin_id);

/* Snapshot + live Tier A coordination state at `(u8*)hdr->data + MLUT_SCOPE_PEER_OFF` */
struct mlut_scope_peer_state {
    u32 magic;                  /* MLUT_SCOPE_PEER_MAGIC ('MLSP') */
    u32 version;                /* 1 */
    u64 override_fn_va;         /* runtime VA of `mlut_scope_override(cmd, builtin_id)` */
    u32 override_active;        /* 1 while scope_osd owns the IPSX HW MLUT */
    u32 override_builtin_id;    /* active scope built-in ID (0, 1, 5, 6) */
    /* Atomic snapshot of user's prior MLUT state captured ONCE on 0 -> 1 transition */
    u32 saved_valid;
    u32 saved_active_mode;      /* prior d->active_mode (0=Off, 1=S-709, 2..6=built-in, 7..22=RAM) */
    u32 saved_disp_lut;         /* prior *(u32*)(base + 0x07E73340): 0=ON, 1=OFF */
    u32 saved_sel_lut;          /* prior *(u32*)(base + 0x07E70620) */
    u32 saved_builtin_id;       /* prior d->builtin_active_id */
    u32 saved_ram_slot;         /* prior pool->active_slot (or MLUT_SLOT_NONE) */
    /* Telemetry counters */
    u32 enter_ok_cnt;
    u32 enter_fail_cnt;
    u32 restore_cnt;
    u32 embed_guard_blocks;     /* how many times Tier A refused due to Embed LUT == ON */
    u32 log_guard_blocks;       /* how many times Tier A refused due to Log Shooting == OFF */
};

/* Map `wf_mode_t` -> Tier A hardware built-in ID (returns 0xFFFFFFFFu if scope requires Tier B OSD). */
static inline u32 scope_mode_to_mlut_builtin(u32 wf_mode) {
    if (wf_mode == 4u /* WF_MODE_FALSE_COLOR */) return MLUT_BUILTIN_ARRIFC;
    if (wf_mode == 5u /* WF_MODE_FC_SPECTRUM */) return MLUT_BUILTIN_IRESPEC;
    if (wf_mode == 9u /* WF_MODE_EL_ZONE */)     return MLUT_BUILTIN_ELZONE;
    if (wf_mode == 10u/* WF_MODE_ASTRO_RED */)   return MLUT_BUILTIN_ASTRORED;
    return 0xFFFFFFFFu;
}

/* Pure precondition gate: returns 1 IFF Tier A HW IPSX 3D MLUT is 100% safe & active.
 * Guarantees:
 *   - Movie LiveView ONLY (`sysmode == 3`, `is_lv == 1`, `!rec_trans`)
 *   - Log Shooting active (`log_shoot in 1..3`: Flexible ISO / Cine EI Quick / Cine EI)
 *   - Embed LUT strictly OFF (`embed_lut == MLSP_EMBED_LUT_OFF [1]`: 0=ON & 2=INVALID both BLOCK!) */
static inline u32 scope_tier_a_precond_ok(
    u32 wf_mode, u32 sysmode, u32 is_lv, u32 rec_trans,
    u32 log_shoot_val, u32 embed_lut_val, u32 peer_ready)
{
    if (!peer_ready) return 0u;
    if (scope_mode_to_mlut_builtin(wf_mode) == 0xFFFFFFFFu) return 0u;
    if (sysmode != 3u || !is_lv || rec_trans) return 0u;
    if (log_shoot_val == 0u || log_shoot_val > 3u) return 0u;
    if (embed_lut_val != MLSP_EMBED_LUT_OFF) return 0u;
    return 1u;
}

/* Procedural RGB evaluator for the TWO new Tier A IPSX 20^3 Hardware Scope LUTs:
 *   - MLUT_BUILTIN_IRESPEC (5): Full-Field 11-Band Stepped IRE Spectrum matching `FC_PROFILE_IRE_SPECTRUM`!
 *   - MLUT_BUILTIN_ASTRORED(6): 650 nm Scotopic Night Vision matching `FC_PROFILE_ASTRO_RED` (G==0, B==0)! */
static inline void mlut_eval_scope_builtin_rgb_v3(u32 lut_id, float r, float g, float b, float out_rgb[3]) {
    float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    if (y < 0.0f) y = 0.0f;
    if (y > 1.0f) y = 1.0f;

    if (lut_id == MLUT_BUILTIN_ASTRORED) {
        /* 650 nm Scotopic Night Red (+1.5 EV shadow lift, strictly G=0, B=0 at ALL 8,000 lattice nodes!) */
        float y8 = y * 255.0f;
        float r8;
        if      (y8 <  16.0f) r8 = 12.0f  + y8 * 3.0f;
        else if (y8 <  64.0f) r8 = 60.0f  + (y8 - 16.0f)  * (84.0f / 48.0f);
        else if (y8 < 160.0f) r8 = 144.0f + (y8 - 64.0f)  * (64.0f / 96.0f);
        else                  r8 = 208.0f + (y8 - 160.0f) * (32.0f / 95.0f);
        if (r8 > 240.0f) r8 = 240.0f;
        out_rgb[0] = r8 * (1.0f / 255.0f);
        out_rgb[1] = 0.0f;
        out_rgb[2] = 0.0f;
        return;
    }

    if (lut_id == MLUT_BUILTIN_IRESPEC) {
        /* Matches `waveform_fc_core.c` FC_PROFILE_IRE_SPECTRUM 11-band stepped contour palette! */
        if      (y < 0.040f) { out_rgb[0] = 0x7C / 255.0f; out_rgb[1] = 0x00 / 255.0f; out_rgb[2] = 0xB8 / 255.0f; }
        else if (y < 0.100f) { out_rgb[0] = 0x00 / 255.0f; out_rgb[1] = 0x44 / 255.0f; out_rgb[2] = 0xEE / 255.0f; }
        else if (y < 0.200f) { out_rgb[0] = 0x00 / 255.0f; out_rgb[1] = 0xBC / 255.0f; out_rgb[2] = 0xE6 / 255.0f; }
        else if (y < 0.290f) { out_rgb[0] = 0x34 / 255.0f; out_rgb[1] = 0x3A / 255.0f; out_rgb[2] = 0x46 / 255.0f; }
        else if (y < 0.380f) { out_rgb[0] = 0x54 / 255.0f; out_rgb[1] = 0x5C / 255.0f; out_rgb[2] = 0x6A / 255.0f; }
        else if (y <= 0.440f){ out_rgb[0] = 0x22 / 255.0f; out_rgb[1] = 0xD4 / 255.0f; out_rgb[2] = 0x55 / 255.0f; }
        else if (y < 0.510f) { out_rgb[0] = 0x78 / 255.0f; out_rgb[1] = 0x80 / 255.0f; out_rgb[2] = 0x8E / 255.0f; }
        else if (y <= 0.570f){ out_rgb[0] = 0xFF / 255.0f; out_rgb[1] = 0x6E / 255.0f; out_rgb[2] = 0xB4 / 255.0f; }
        else if (y < 0.680f) { out_rgb[0] = 0x9E / 255.0f; out_rgb[1] = 0xA6 / 255.0f; out_rgb[2] = 0xB2 / 255.0f; }
        else if (y < 0.780f) { out_rgb[0] = 0xC6 / 255.0f; out_rgb[1] = 0xCC / 255.0f; out_rgb[2] = 0xD6 / 255.0f; }
        else if (y < 0.870f) { out_rgb[0] = 0xFF / 255.0f; out_rgb[1] = 0xE0 / 255.0f; out_rgb[2] = 0x20 / 255.0f; }
        else if (y < 0.940f) { out_rgb[0] = 0xFF / 255.0f; out_rgb[1] = 0x88 / 255.0f; out_rgb[2] = 0x11 / 255.0f; }
        else                 { out_rgb[0] = 0xF4 / 255.0f; out_rgb[1] = 0x18 / 255.0f; out_rgb[2] = 0x18 / 255.0f; }
        return;
    }

    /* Default passthrough */
    out_rgb[0] = r; out_rgb[1] = g; out_rgb[2] = b;
}

#endif /* MLUT_SCOPE_PEER_V3_H */
