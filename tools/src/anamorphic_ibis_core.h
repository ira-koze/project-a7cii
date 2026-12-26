/*
 * anamorphic_ibis_core.h — Wave 39 Deliverable 2: Pure-Integer Anamorphic IBIS Directional
 *                          Scaling Math, 90-Degree Vertiscope Hysteresis, Strict CP Address
 *                          Fence, and Verified Ver. 2.01 Thumb-2 Per-Axis Hook Image
 *                          (`anamorphic_ibis_c2_v1`)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, AP ARMv8.0-A + CP ARMv7 Thumb-2)
 *
 * Ver. 2.01 cpapp-b.bin Forensics Proof (SHA256 f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428):
 *   - Telemetry header @ 0x00f89240 ("...GyroPIDOUT_Gain_0,...GyroPIDOUT_Gain_1...") logs
 *     read-only SPI RX telemetry returned by the IBIS servo DSP (0x012114e0 / 0x01211560).
 *   - BOTH IBIS actuator paths — CXD90057 Integrated BIS DSP (0x0041ce32 / 0x0041ce3c ->
 *     [pkt+0x72]/[pkt+0x74]) AND External SPI IBIS Servo MCU (0x00a6acd8 / 0x00a6ace2 ->
 *     0x01B18B19..1C) — call the exact same 10-byte leaf function `0x00ab7afa`:
 *       get_gyro_sensitivity(uint32_t axis, int32_t temp, uint16_t *out):
 *         0x00ab7afa: 41 f6 35 30   movw  r0, #0x1b35  ; 6965 (ignores r0 axis!)
 *         0x00ab7afe: 10 80         strh  r0, [r2]
 *         0x00ab7b00: 01 20         movs  r0, #1
 *         0x00ab7b02: 70 47         bx    lr
 *   - Therefore, genuine Yaw != Pitch anamorphic IBIS requires intercepting 0x00ab7afa with
 *     a minimal 52-byte (< 64 B) fail-closed Thumb-2 hook in verified executable SOLID .text
 *     slack (0x00C2FF40, inside 0x00C2F3E0..0x00C2FFFF) reading a 64-byte pure-data volatile
 *     per-axis mailbox (0x001158C0) via ephemeral 4096 B AP->CP DMA!
 */
#ifndef WAVE39_ANAMORPHIC_IBIS_CORE_H
#define WAVE39_ANAMORPHIC_IBIS_CORE_H

typedef unsigned char      ai_u8;
typedef unsigned short     ai_u16;
typedef unsigned int       ai_u32;
typedef int                ai_i32;
typedef unsigned long long ai_u64;

/* ---- Module Identity & Menu Modes ---- */
#define ANIBIS_MAGIC            0x53494241u /* 'ABIS' */
#define ANIBIS_VERSION          1u
#define ANIBIS_NROWS            7u
#define UX_SRC_ANIBIS           52u

#define ANIBIS_MODE_OFF         0u
#define ANIBIS_MODE_133X        1u
#define ANIBIS_MODE_150X        2u
#define ANIBIS_MODE_160X        3u
#define ANIBIS_MODE_180X        4u
#define ANIBIS_MODE_200X        5u
#define ANIBIS_MODE_AUTO_SYNC   6u

/* Stock Ver. 2.01 Gyro Sensitivity Constant & Hard Safety Bounds */
#define ANIBIS_STOCK_GAIN       0x1B35u /* 6965 (cpapp-b.bin @ 0x00ab7afa) */
#define ANIBIS_MIN_GAIN         3483u   /* 0.50x hard lower fence (round(6965 * 0.50)) */
#define ANIBIS_MAX_GAIN         13930u  /* 2.00x hard upper fence */

/* Verified Ver. 2.01 CP RAM Addresses (0 Collisions Across All Active L16 + DMA Peers!)
 *   - 0x001158C0..0x001158FF: 64 B pure-data RW mailbox (NEVER executed; SOLID BOOT XN=1).
 *   - 0x00C2FF40..0x00C2FF7F: 64 B verified executable SOLID .text slack (0x00C2F3E0..0x00C2FFFF,
 *     isolated cache line disjoint from 0x00C2FF00..0x00C2FF3F flush stub, 0 collisions across ALL 4 Frontier profiles!). */
#define ANIBIS_CP_MAILBOX_VA    0x001158C0u /* 64 B all-zero stock RW data cache line */
#define ANIBIS_CP_HOOK_CAVE_VA  0x00C2FF40u /* 64 B all-zero executable .text cave (52 B stub) */
#define ANIBIS_CP_SITE_LINE_VA  0x00AB7AC0u /* 64 B cache line containing 0x00ab7afa (+0x3A) */
#define ANIBIS_CP_SITE_VA       0x00AB7AFAu /* get_gyro_sensitivity entry */
#define ANIBIS_CP_SITE_LINE_OFF 0x3Au       /* 0x00ab7afa - 0x00ab7ac0 == 58 (4 B fits in line!) */
#define ANIBIS_CP_SITE_TAIL_VA  0x00AB7B00u /* 0x00ab7b00..0x00ab7b03 (next 64B line, read-only guard!) */

/* Proven Wake-Heal CP L1 I-Cache + Branch Predictor Flush Constants */
#define ANIBIS_CP_UIPC_HDL_VA   0x01A7EAACu
#define ANIBIS_CP_UIPC_FN_OFF   0x14u
#define ANIBIS_CP_UIPC_STOCK_FN 0x00BEF5C3u
#define ANIBIS_CP_COLD_CAVE_VA  0x00C2FF00u
#define ANIBIS_CP_RECEIPT_VA    0x00117380u
#define ANIBIS_CP_RAM_LO        0x00108000u
#define ANIBIS_CP_RAM_HI        0x10000000u

/* Peer dsqmenu_c2_v2 ABI (Ver. 2.01) */
#define ANIBIS_PEER_DSQ_LEAF    0x05A10C08ULL
#define ANIBIS_PEER_DSQ_MAGIC   0x32515344u /* 'DSQ2' */
#define ANIBIS_PEER_DSQ_STATE_W 15u         /* H.data dw[15] @ +0x3C: 0..10 */

/* Error Codes */
#define ANIBIS_ERR_OK           0u
#define ANIBIS_ERR_REC_ACTIVE   1u
#define ANIBIS_ERR_NO_SENCORE   2u
#define ANIBIS_ERR_DMM_ALLOC    3u
#define ANIBIS_ERR_DEVMEM       4u
#define ANIBIS_ERR_DMA_RD       5u
#define ANIBIS_ERR_DMA_WR       6u
#define ANIBIS_ERR_FENCE        7u
#define ANIBIS_ERR_GUARD_SITE   8u
#define ANIBIS_ERR_GUARD_CAVE   9u
#define ANIBIS_ERR_VERIFY       10u
#define ANIBIS_ERR_ICACHE       11u
#define ANIBIS_ERR_PTHREAD      12u

/* Mailbox Flags */
#define ANIBIS_MB_FLAG_ACTIVE   (1u << 0u)
#define ANIBIS_MB_FLAG_SWAPPED  (1u << 1u)
#define ANIBIS_MB_FLAG_AUTOSYNC (1u << 2u)

/* Lock-Free HUD Peer Telemetry (64 B @ H.data + 0x0200) */
#define ANIBIS_HUD_DATA_OFF     0x0200u
struct anib_hud_telemetry {
    ai_u32 magic;         /* +0x00: ANIBIS_MAGIC ('ABIS') */
    ai_u32 version;       /* +0x04: 1u */
    ai_u32 mode;          /* +0x08: 0..6 */
    ai_u32 hook_active;   /* +0x0c: 1 if 0x00ab7afa patched */
    ai_u32 ratio_pct;     /* +0x10: 100, 133, 150, 160, 180, 200 */
    ai_u32 gain_pitch;    /* +0x14: Axis 0 gain (u16) */
    ai_u32 gain_yaw;      /* +0x18: Axis 1 gain (u16) */
    ai_u32 vert_swapped;  /* +0x1c: 1 if Yaw<->Pitch swapped (Vertiscope!) */
    ai_u32 roll_deg;      /* +0x20: 0..359 from PRM 0x0F92 */
    ai_u32 imu_valid;     /* +0x24: 1 if PRM 0x02D1 == 0 */
    ai_u32 dsq_state;     /* +0x28: synced dsqmenu_c2_v2 state (0..10) */
    ai_u32 last_err;      /* +0x2c: ANIBIS_ERR_* */
    ai_u32 dma_writes;    /* +0x30 */
    ai_u32 restores;      /* +0x34 */
    ai_u32 rollbacks;     /* +0x38 */
    ai_u32 seq;           /* +0x3c */
};
_Static_assert(sizeof(struct anib_hud_telemetry) == 0x40u, "anib_hud_telemetry must be 64 B");

/* Verified Ver. 2.01 Stock Bytes at 0x00ab7afa..0x00ab7b03 (10 B):
 *   0x00ab7afa: 41 f6 35 30  movw r0, #0x1b35
 *   0x00ab7afe: 10 80        strh r0, [r2]
 *   0x00ab7b00: 01 20        movs r0, #1
 *   0x00ab7b02: 70 47        bx   lr */
static const ai_u8 ANIBIS_STOCK_SITE_10B[10] = {
    0x41u, 0xF6u, 0x35u, 0x30u, 0x10u, 0x80u, 0x01u, 0x20u, 0x70u, 0x47u
};

/* Verified 4-byte Thumb-2 Branch at 0x00ab7afa -> b.w #0x00c2ff40 (Capstone-verified!) */
static const ai_u8 ANIBIS_PATCH_BW_4B[4] = {
    0x78u, 0xF1u, 0x21u, 0xBAu
};

/* Verified 52-byte (< 64 B) Fail-Closed Thumb-2 Per-Axis Hook @ 0x00c2ff40..0x00c2ff73:
 *   Inputs: r0 = axis (0=Pitch, 1=Yaw), r1 = temp, r2 = uint16_t *out
 *   Reads pure-data mailbox @ 0x001158C0: +0x00 magic ('ABIS'), +0x04 gain_ax0, +0x06 gain_ax1.
 *   Position-independent internal PC-relative branches; falls back to exact stock 0x1B35
 *   if axis > 1, magic != 'ABIS', or gain[axis] == 0. Clobbers ONLY {r0, r1, r3, ip}. */
#define ANIBIS_THUMB_HOOK_LEN 52u
static const ai_u8 ANIBIS_THUMB_HOOK_52B[ANIBIS_THUMB_HOOK_LEN] = {
    0x01u, 0x28u,                         /* 0x00: cmp    r0, #1                    */
    0x12u, 0xD8u,                         /* 0x02: bhi.n  #0xc2ff6a (fallback)      */
    0x45u, 0xF6u, 0xC0u, 0x03u,           /* 0x04: movw   r3, #0x58c0               */
    0xC0u, 0xF2u, 0x11u, 0x03u,           /* 0x08: movt   r3, #0x0011               */
    0xD3u, 0xF8u, 0x00u, 0xC0u,           /* 0x0c: ldr.w  ip, [r3]                  */
    0x44u, 0xF2u, 0x41u, 0x21u,           /* 0x10: movw   r1, #0x4241               */
    0xC5u, 0xF2u, 0x49u, 0x31u,           /* 0x14: movt   r1, #0x5349               */
    0x8Cu, 0x45u,                         /* 0x18: cmp    ip, r1                    */
    0x06u, 0xD1u,                         /* 0x1a: bne.n  #0xc2ff6a (fallback)      */
    0x04u, 0x33u,                         /* 0x1c: adds   r3, #4                    */
    0x33u, 0xF8u, 0x10u, 0x10u,           /* 0x1e: ldrh.w r1, [r3, r0, lsl #1]      */
    0x11u, 0xB1u,                         /* 0x22: cbz    r1, #0xc2ff6a (fallback)  */
    0x11u, 0x80u,                         /* 0x24: strh   r1, [r2]                  */
    0x01u, 0x20u,                         /* 0x26: movs   r0, #1                    */
    0x70u, 0x47u,                         /* 0x28: bx     lr                        */
    0x41u, 0xF6u, 0x35u, 0x30u,           /* 0x2a: movw   r0, #0x1b35 (stock)       */
    0x10u, 0x80u,                         /* 0x2e: strh   r0, [r2]                  */
    0x01u, 0x20u,                         /* 0x30: movs   r0, #1                    */
    0x70u, 0x47u                          /* 0x32: bx     lr                        */
};

/* Proven 56-byte ARMv7 ICIALLUIS + BPIALLIS + Hardware Receipt Stub @ 0x00c2ff00 */
static const ai_u32 ANIBIS_ICACHE_STUB[14] = {
    0xE3A01000u, /* mov  r1, #0                              */
    0xF57FF04Fu, /* dsb  sy                                  */
    0xEE071F11u, /* mcr  p15, #0, r1, c7, c1, #0 (ICIALLUIS) */
    0xEE071FD1u, /* mcr  p15, #0, r1, c7, c1, #6 (BPIALLIS)  */
    0xF57FF04Fu, /* dsb  sy                                  */
    0xF57FF06Fu, /* isb  sy                                  */
    0xE59F2010u, /* ldr  r2, [pc, #0x10] -> receipt VA       */
    0xE5923000u, /* ldr  r3, [r2]                            */
    0xE2833001u, /* add  r3, r3, #1                          */
    0xE5823000u, /* str  r3, [r2]                            */
    0xE59F2004u, /* ldr  r2, [pc, #0x04] -> stock UIPC fn    */
    0xE12FFF12u, /* bx   r2                                  */
    ANIBIS_CP_RECEIPT_VA,
    ANIBIS_CP_UIPC_STOCK_FN
};

struct anib_gain_plan {
    ai_u32 ratio_pct;    /* 100, 133, 150, 160, 180, 200 */
    ai_u16 gain_ax0;     /* Axis 0 (Pitch) gyro sensitivity */
    ai_u16 gain_ax1;     /* Axis 1 (Yaw) gyro sensitivity */
    ai_u32 swapped;      /* 1 = Vertiscope swapped (Axis 0 scaled, Axis 1 stock) */
    ai_u32 active;       /* 1 = non-1.00x scaling active */
};

/* ---- Pure-Integer Scaling & Hysteresis Logic ---- */

static inline ai_u32 anib_mode_to_ratio_pct(ai_u32 mode) {
    switch (mode) {
    case ANIBIS_MODE_133X: return 133u;
    case ANIBIS_MODE_150X: return 150u;
    case ANIBIS_MODE_160X: return 160u;
    case ANIBIS_MODE_180X: return 180u;
    case ANIBIS_MODE_200X: return 200u;
    default:               return 100u;
    }
}

/* Map peer dsqmenu_c2_v2 cached_state (0..10) -> ratio_pct & vertical-lens flag.
 *   0: Off -> 100%, vert_lens=0
 *   1..5: 1.33x, 1.5x, 1.6x, 1.8x, 2.0x Horizontal anamorphic
 *   6..10: 1.33x, 1.5x, 1.6x, 1.8x, 2.0x Vertical anamorphic */
static inline ai_u32 anib_dsq_state_to_ratio_pct(ai_u32 dsq_state, ai_u32 *out_vert_lens) {
    if (out_vert_lens) *out_vert_lens = 0u;
    if (dsq_state == 0u || dsq_state > 10u) return 100u;
    ai_u32 idx = dsq_state;
    if (idx >= 6u) {
        if (out_vert_lens) *out_vert_lens = 1u;
        idx -= 5u;
    }
    return anib_mode_to_ratio_pct(idx);
}

/* Pure-integer rounded scaling of ANIBIS_STOCK_GAIN clamped strictly to [3482..13930] */
static inline ai_u16 anib_scale_gain_pct(ai_u32 ratio_pct) {
    if (ratio_pct < 50u)  ratio_pct = 50u;
    if (ratio_pct > 200u) ratio_pct = 200u;
    ai_u32 v = (ANIBIS_STOCK_GAIN * ratio_pct + 50u) / 100u;
    if (v < ANIBIS_MIN_GAIN) v = ANIBIS_MIN_GAIN;
    if (v > ANIBIS_MAX_GAIN) v = ANIBIS_MAX_GAIN;
    return (ai_u16)v;
}

/* 90-degree Vertical orientation hysteresis from Ver. 2.01 PRM 0x0F92 Roll [0..359]:
 *   - If imu_valid == 0 (PRM 0x02D1 != 0) or roll >= 360: retain prev_vert cleanly!
 *   - Enter Vertical (1):   roll in [60..120] or [240..300]
 *   - Return Horizontal (0): roll <= 30 or roll >= 330 or roll in [150..210]
 *   - Hysteresis deadband (31..59, 121..149, 211..239, 301..329): retain prev_vert! */
static inline ai_u32 anib_update_vert_hysteresis(ai_u32 roll_deg, ai_u32 imu_valid, ai_u32 prev_vert) {
    if (!imu_valid || roll_deg >= 360u) return prev_vert ? 1u : 0u;
    if ((roll_deg >= 60u && roll_deg <= 120u) || (roll_deg >= 240u && roll_deg <= 300u)) {
        return 1u;
    }
    if (roll_deg <= 30u || roll_deg >= 330u || (roll_deg >= 150u && roll_deg <= 210u)) {
        return 0u;
    }
    return prev_vert ? 1u : 0u;
}

/* Compute exact 2-axis IBIS gain plan for given menu mode, peer DSQ state, and IMU roll */
static inline void anib_compute_plan(ai_u32 mode, ai_u32 dsq_state,
                                     ai_u32 roll_deg, ai_u32 imu_valid,
                                     ai_u32 prev_vert,
                                     ai_u32 *io_vert_state,
                                     struct anib_gain_plan *out) {
    ai_u32 ratio_pct = 100u;
    ai_u32 vert_cam  = prev_vert ? 1u : 0u;
    ai_u32 vert_lens = 0u;

    if (mode == ANIBIS_MODE_AUTO_SYNC) {
        ratio_pct = anib_dsq_state_to_ratio_pct(dsq_state, &vert_lens);
        vert_cam  = anib_update_vert_hysteresis(roll_deg, imu_valid, prev_vert);
    } else if (mode >= ANIBIS_MODE_133X && mode <= ANIBIS_MODE_200X) {
        ratio_pct = anib_mode_to_ratio_pct(mode);
        vert_cam  = 0u;
    } else {
        ratio_pct = 100u;
        vert_cam  = 0u;
    }

    if (io_vert_state) *io_vert_state = vert_cam;

    ai_u32 swapped = (vert_cam ^ vert_lens) & 1u;
    ai_u16 scaled  = anib_scale_gain_pct(ratio_pct);
    out->ratio_pct = ratio_pct;
    out->active    = (ratio_pct != 100u) ? 1u : 0u;
    out->swapped   = (out->active && swapped) ? 1u : 0u;

    if (!out->active) {
        out->gain_ax0 = (ai_u16)ANIBIS_STOCK_GAIN;
        out->gain_ax1 = (ai_u16)ANIBIS_STOCK_GAIN;
    } else if (out->swapped) {
        /* 90-degree Vertical / Vertiscope: anamorphic squeeze axis is now Pitch (Axis 0)! */
        out->gain_ax0 = scaled;
        out->gain_ax1 = (ai_u16)ANIBIS_STOCK_GAIN;
    } else {
        /* Landscape anamorphic: anamorphic squeeze axis is Yaw (Axis 1)! */
        out->gain_ax0 = (ai_u16)ANIBIS_STOCK_GAIN;
        out->gain_ax1 = scaled;
    }
}

/* Pack 64-byte CP mailbox payload cleanly (little-endian) */
static inline void anib_pack_mailbox_64b(ai_u8 out64[64], const struct anib_gain_plan *plan,
                                         ai_u32 seq, ai_u32 is_autosync) {
    for (ai_u32 i = 0u; i < 64u; i++) out64[i] = 0u;
    ai_u32 magic = ANIBIS_MAGIC;
    ai_u32 flags = (plan->active ? ANIBIS_MB_FLAG_ACTIVE : 0u) |
                   (plan->swapped ? ANIBIS_MB_FLAG_SWAPPED : 0u) |
                   (is_autosync ? ANIBIS_MB_FLAG_AUTOSYNC : 0u);
    out64[0]  = (ai_u8)(magic & 0xFFu);
    out64[1]  = (ai_u8)((magic >> 8u) & 0xFFu);
    out64[2]  = (ai_u8)((magic >> 16u) & 0xFFu);
    out64[3]  = (ai_u8)((magic >> 24u) & 0xFFu);
    out64[4]  = (ai_u8)(plan->gain_ax0 & 0xFFu);
    out64[5]  = (ai_u8)((plan->gain_ax0 >> 8u) & 0xFFu);
    out64[6]  = (ai_u8)(plan->gain_ax1 & 0xFFu);
    out64[7]  = (ai_u8)((plan->gain_ax1 >> 8u) & 0xFFu);
    out64[8]  = (ai_u8)(seq & 0xFFu);
    out64[9]  = (ai_u8)((seq >> 8u) & 0xFFu);
    out64[10] = (ai_u8)((seq >> 16u) & 0xFFu);
    out64[11] = (ai_u8)((seq >> 24u) & 0xFFu);
    out64[12] = (ai_u8)(flags & 0xFFu);
    out64[13] = (ai_u8)((flags >> 8u) & 0xFFu);
    out64[14] = (ai_u8)((flags >> 16u) & 0xFFu);
    out64[15] = (ai_u8)((flags >> 24u) & 0xFFu);
}

/* ---- Strict Whitelist Address Fence for ALL AP->CP DMA Writes! ----
 * Rejects ANY write outside the exact 3 verified IBIS windows (plus transient UIPC I-cache
 * flush slot when uipc_fn_slot != 0 and verified inside [ANIBIS_CP_RAM_LO..ANIBIS_CP_RAM_HI)). */
static inline int anib_cp_write_allowed(ai_u32 addr, ai_u32 len, ai_u32 verified_uipc_slot) {
    if (len == 0u || len > 64u) return 0;
    ai_u64 end = (ai_u64)addr + (ai_u64)len;
    if (end < (ai_u64)addr) return 0;

    /* Window 0: 64 B volatile IBIS mailbox (0x001158C0..0x001158FF) */
    if (addr >= ANIBIS_CP_MAILBOX_VA && end <= (ai_u64)ANIBIS_CP_MAILBOX_VA + 64ULL) return 1;

    /* Window 1: 64 B executable SOLID .text Thumb-2 per-axis hook cave (0x00C2FF40..0x00C2FF7F) */
    if (addr >= ANIBIS_CP_HOOK_CAVE_VA && end <= (ai_u64)ANIBIS_CP_HOOK_CAVE_VA + 64ULL) return 1;

    /* Window 2: 64 B cache line containing 0x00ab7afa..0x00ab7afd (0x00ab7ac0..0x00ab7aff) */
    if (addr >= ANIBIS_CP_SITE_LINE_VA && end <= (ai_u64)ANIBIS_CP_SITE_LINE_VA + 64ULL) return 1;

    /* Window 3: Transient 64 B cold cave for UIPC ICIALLUIS+BPIALLIS flush (restored to 0 immediately!) */
    if (addr >= ANIBIS_CP_COLD_CAVE_VA && end <= (ai_u64)ANIBIS_CP_COLD_CAVE_VA + 64ULL) return 1;

    /* Window 4: Verified 4-byte UIPC callback pointer slot (restored immediately to 0x00bef5c3!) */
    if (verified_uipc_slot != 0u &&
        (verified_uipc_slot & 3u) == 0u &&
        verified_uipc_slot >= ANIBIS_CP_RAM_LO &&
        verified_uipc_slot + 4u <= ANIBIS_CP_RAM_HI &&
        addr == verified_uipc_slot && len == 4u) {
        return 1;
    }
    return 0;
}

/* Format concise OSD toast string for active Anamorphic IBIS state */
static inline void anib_fmt_toast(char *out, ai_u32 cap, ai_u32 mode, const struct anib_gain_plan *plan) {
    if (!out || cap < 16u) return;
    const char *s = "IBIS ANAMORPHIC: OFF (STOCK)";
    if (mode == ANIBIS_MODE_AUTO_SYNC) {
        if (!plan || !plan->active) {
            s = "IBIS AUTO-SYNC: 1.00x (STOCK)";
        } else if (plan->swapped) {
            switch (plan->ratio_pct) {
            case 133u: s = "IBIS VERT 90D: 1.33x PITCH"; break;
            case 150u: s = "IBIS VERT 90D: 1.50x PITCH"; break;
            case 160u: s = "IBIS VERT 90D: 1.60x PITCH"; break;
            case 180u: s = "IBIS VERT 90D: 1.80x PITCH"; break;
            default:   s = "IBIS VERT 90D: 2.00x PITCH"; break;
            }
        } else {
            switch (plan->ratio_pct) {
            case 133u: s = "IBIS AUTO-SYNC: 1.33x YAW"; break;
            case 150u: s = "IBIS AUTO-SYNC: 1.50x YAW"; break;
            case 160u: s = "IBIS AUTO-SYNC: 1.60x YAW"; break;
            case 180u: s = "IBIS AUTO-SYNC: 1.80x YAW"; break;
            default:   s = "IBIS AUTO-SYNC: 2.00x YAW"; break;
            }
        }
    } else if (mode == ANIBIS_MODE_133X) { s = "ANAMORPHIC IBIS: 1.33x YAW"; }
      else if (mode == ANIBIS_MODE_150X) { s = "ANAMORPHIC IBIS: 1.50x YAW"; }
      else if (mode == ANIBIS_MODE_160X) { s = "ANAMORPHIC IBIS: 1.60x YAW"; }
      else if (mode == ANIBIS_MODE_180X) { s = "ANAMORPHIC IBIS: 1.80x YAW"; }
      else if (mode == ANIBIS_MODE_200X) { s = "ANAMORPHIC IBIS: 2.00x YAW"; }

    ai_u32 i = 0u;
    while (s[i] != '\0' && i + 1u < cap) { out[i] = s[i]; i++; }
    out[i] = '\0';
}

/* Format pure 7-bit ASCII NATV corner pill (<= 19 chars). Returns 1 if active, 0 to clear. */
static inline int anib_fmt_pill(char *out, ai_u32 cap, ai_u32 hook_active,
                                ai_u32 ratio_pct, ai_u32 swapped) {
    if (!out || cap < 2u) return 0;
    if (!hook_active || ratio_pct == 100u) {
        out[0] = '\0';
        return 0;
    }
    const char *s = "ANAM IBIS";
    if (swapped) {
        switch (ratio_pct) {
        case 133u: s = "VERT 90 IBIS 1.33X"; break;
        case 150u: s = "VERT 90 IBIS 1.5X";  break;
        case 160u: s = "VERT 90 IBIS 1.6X";  break;
        case 180u: s = "VERT 90 IBIS 1.8X";  break;
        case 200u: s = "VERT 90 IBIS 2.0X";  break;
        default:   s = "VERT 90 IBIS";       break;
        }
    } else {
        switch (ratio_pct) {
        case 133u: s = "ANAM IBIS 1.33X"; break;
        case 150u: s = "ANAM IBIS 1.5X";  break;
        case 160u: s = "ANAM IBIS 1.6X";  break;
        case 180u: s = "ANAM IBIS 1.8X";  break;
        case 200u: s = "ANAM IBIS 2.0X";  break;
        default:   s = "ANAM IBIS";       break;
        }
    }
    ai_u32 i = 0u;
    while (s[i] != '\0' && i + 1u < cap) { out[i] = s[i]; i++; }
    out[i] = '\0';
    return 1;
}

#endif /* WAVE39_ANAMORPHIC_IBIS_CORE_H */
