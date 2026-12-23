/*
 * session_snap_core.h — Wave 31 Track 9: In-Camera SD-Card Session Snapshot
 *                       & Battery-Swap Auto-Restore (`session_snap_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Strictly freestanding pure-integer core:
 *   - 0 floating-point, 0 libc, 0 mutable globals, 0 NVRAM, 0 NAND!
 *   - Compiles identically for AArch64 PIC (-mgeneral-regs-only -mcmodel=tiny)
 *     and Host x86_64 / QEMU AArch64 unit tests.
 */
#ifndef WAVE31_SESSION_SNAP_CORE_H
#define WAVE31_SESSION_SNAP_CORE_H

typedef unsigned char      sn_u8;
typedef unsigned short     sn_u16;
typedef unsigned int       sn_u32;
typedef int                sn_i32;
typedef unsigned long long sn_u64;
typedef long long          sn_i64;

#define SNAP_MAGIC             0x504E5343u /* 'CSNP' */
#define SNAP_VERSION           1u
#define SNAP_NROWS             8u
#define SNAP_MAX_ENTRIES       24u
#define SNAP_NPEERS            20u
#define SNAP_JSON_MAX          2048u
#define SNAP_PATH_MAX          128u

/* UXMB v1 Toast Source ID for Session Snapshot (Track 9) */
#define UX_SRC_SESSION         30u

/* Menu row indices (8 contiguous native iconless rows @ 0x05A96198, aliases 1257..1264) */
#define SNAP_ROW_AUTO_TOGGLE   0u /* Auto-Save: ON (toggles ON <-> OFF & persists) */
#define SNAP_ROW_SAVE_NOW      1u /* Save Session   -> SESSION_STATE.BIN + .JSON */
#define SNAP_ROW_RESTORE_NOW   2u /* Restore Session <- SESSION_STATE.BIN */
#define SNAP_ROW_SAVE_SLOT_A   3u /* Save Slot A    -> SESSION_SLOT_A.BIN + .JSON */
#define SNAP_ROW_LOAD_SLOT_A   4u /* Load Slot A    <- SESSION_SLOT_A.BIN */
#define SNAP_ROW_SAVE_SLOT_B   5u /* Save Slot B    -> SESSION_SLOT_B.BIN + .JSON */
#define SNAP_ROW_LOAD_SLOT_B   6u /* Load Slot B    <- SESSION_SLOT_B.BIN */
#define SNAP_ROW_CLEAR_SAVED   7u /* Clear Saved    (unlinks SESSION_STATE.BIN + .JSON) */

/* Snapshot slot selectors */
#define SNAP_SLOT_MAIN         0u
#define SNAP_SLOT_A            1u
#define SNAP_SLOT_B            2u

/* Snapshot file flags */
#define SNAP_FLAG_AUTO_ON      (1u << 0) /* bit 0: Boot Auto-Restore & 3s Auto-Save enabled */
#define SNAP_FLAG_HAS_SLATE    (1u << 1) /* bit 1: Digital Slate metadata captured */
#define SNAP_FLAG_HAS_RACK     (1u << 2) /* bit 2: Focus Rack A-B metadata captured */

/* Entry flags */
#define SNAP_EF_VALID          (1u << 0)
#define SNAP_EF_STILLS_ONLY    (1u << 1)

/* Peer safety classification flags */
#define SNAP_PF_ANY_IDLE       0u        /* Safe in Stills (2) or Movie (3) while rec_stat == 0 */
#define SNAP_PF_STILLS_ONLY    (1u << 0) /* MUST ONLY replay when sysmode == 2 AND rec_stat == 0 */
#define SNAP_PF_SHOOT_IDLE     (1u << 1) /* Safe in Stills (2) or Movie (3) while rec_stat == 0 */

/* Stable Peer IDs (0..19) */
#define SNAP_PEER_OPEN_GATE    0u
#define SNAP_PEER_FF60P        1u
#define SNAP_PEER_DESQUEEZE    2u
#define SNAP_PEER_MLUT         3u
#define SNAP_PEER_SCOPES       4u
#define SNAP_PEER_FRAME_GUIDES 5u
#define SNAP_PEER_GUIDE_MATTE  6u
#define SNAP_PEER_COMP_GRID    7u
#define SNAP_PEER_CINEMA_HUD   8u
#define SNAP_PEER_EVF_DEBOUNCE 9u
#define SNAP_PEER_LCD_D65      10u
#define SNAP_PEER_FILM_ROLL    11u
#define SNAP_PEER_FILM_RECIPES 12u
#define SNAP_PEER_PANO_XPAN    13u
#define SNAP_PEER_STILLS_FX    14u
#define SNAP_PEER_LIVE_FILM_FX 15u
#define SNAP_PEER_TEXTURES     16u
#define SNAP_PEER_GHOST        17u
#define SNAP_PEER_PRO_AUDIO    18u
#define SNAP_PEER_VITALS       19u

/* Verified Ver. 2.01 Digital Slate (0x05AE6598) volatile struct slate_data offsets */
#define SNAP_SLATE_LEAF_VA     0x05AE6598u
#define SNAP_SLATE_MAGIC       0x54414C53u /* 'SLAT' */
#define SNAP_SLATE_OFF_INITED  0x24u
#define SNAP_SLATE_OFF_ROLL    0x28u
#define SNAP_SLATE_OFF_SCENE   0x2Cu
#define SNAP_SLATE_OFF_TAKE    0x30u
#define SNAP_SLATE_OFF_AUTOLOG 0x34u
#define SNAP_SLATE_MAX_ROLL    99u
#define SNAP_SLATE_MAX_SCENE   999u
#define SNAP_SLATE_MAX_TAKE    999u

/* Verified Ver. 2.01 Focus Rack A-B (0x05A7F400) volatile struct focus_data offsets */
#define SNAP_RACK_LEAF_VA      0x05A7F400u
#define SNAP_RACK_MAGIC        0x4B524346u /* 'FCRK' */
#define SNAP_RACK_OFF_ACTIVE   0x24u
#define SNAP_RACK_OFF_HAS_A    0x28u
#define SNAP_RACK_OFF_HAS_B    0x2Cu
#define SNAP_RACK_OFF_POS_A    0x30u
#define SNAP_RACK_OFF_POS_B    0x34u
#define SNAP_RACK_OFF_LENS_ID  0x38u
#define SNAP_RACK_OFF_SPEED    0x3Cu
#define SNAP_RACK_OFF_SPD_INIT 0x84u
#define SNAP_RACK_OFF_LIM_ACT  0x260u
#define SNAP_RACK_OFF_LIM_LO   0x264u
#define SNAP_RACK_OFF_LIM_HI   0x268u
#define SNAP_RACK_SPEED_COUNT  5u

/* Static descriptor for each of the 20 discoverable Cinema Lab menu peers */
struct snap_peer_desc {
    sn_u8  peer_id;
    sn_u8  flags;          /* SNAP_PF_* */
    sn_u8  max_rows;       /* sanity cap on leaf nrows */
    sn_u8  pad0;
    sn_u32 leaf_va;        /* Ver. 2.01 appFw.so leaf VA */
    sn_u32 hdr_leaf_va;    /* leaf VA whose +0xA8 sits in page 0 of pb_block */
    sn_u32 magic;          /* expected pb_block magic */
    sn_u32 magic2;         /* alternate magic (e.g. 'MOGP' PAL Open Gate) or 0 */
    sn_u32 safe_row_mask;  /* bit r == 1 -> row r is safe to snapshot & replay */
    char   key[16];        /* clean-room ASCII JSON key */
};

/*
 * Verified against all 20 Ver. 2.01 peer .c sources & expected_pb_*.h headers:
 *   - One-shot / destructive triggers are strictly masked OUT (bit == 0):
 *       * monitor_lut  : bits 0..9 only (excludes RAM slots 10..25 & row 26 SD Import)
 *       * cinema_scopes: bits 0..11 only (excludes row 12 WF_MODE_ETTR_SNAP)
 *       * stills_fx    : bits 0..8 only (excludes row 9 Stock Grain + & row 10 Clean Copy)
 *       * ghost_overlay: bits 0, 2..6 only (excludes row 1 Grab Ref Frame)
 *       * pro_audio_lab: bits 0..3 only (excludes row 4 1kHz WAV & row 5 SMPTE LTC WAV)
 *   - Stills-only peers strictly carry SNAP_PF_STILLS_ONLY (sysmode == 2 && rec_stat == 0):
 *       * open_gate, ff60p, desqueeze, film_roll, film_recipes, pano_xpan, stills_fx
 */
static const struct snap_peer_desc SNAP_PEERS[SNAP_NPEERS] = {
    { SNAP_PEER_OPEN_GATE,    SNAP_PF_STILLS_ONLY, 6u,  0u, 0x05A43BC8u, 0x05A43BC8u, 0x4E474F4Du, 0x50474F4Du, 0x0000003Fu, "open_gate"    },
    { SNAP_PEER_FF60P,        SNAP_PF_STILLS_ONLY, 4u,  0u, 0x05AA80B0u, 0x05AA80B0u, 0x50303646u, 0x00000000u, 0x0000000Fu, "ff60p"        },
    { SNAP_PEER_DESQUEEZE,    SNAP_PF_STILLS_ONLY, 11u, 0u, 0x05A10C08u, 0x05A10C08u, 0x32515344u, 0x00000000u, 0x000007FFu, "desqueeze"    },
    { SNAP_PEER_MLUT,         SNAP_PF_SHOOT_IDLE,  27u, 0u, 0x059ECA18u, 0x059ECA18u, 0x52544C4Du, 0x00000000u, 0x000003FFu, "monitor_lut"  },
    { SNAP_PEER_SCOPES,       SNAP_PF_SHOOT_IDLE,  13u, 0u, 0x05A196D0u, 0x05A196D0u, 0x504F4353u, 0x00000000u, 0x00000FFFu, "cinema_scopes"},
    { SNAP_PEER_FRAME_GUIDES, SNAP_PF_ANY_IDLE,    12u, 0u, 0x05A59068u, 0x05A59068u, 0x44474D46u, 0x00000000u, 0x00000FFFu, "frame_guides" },
    { SNAP_PEER_GUIDE_MATTE,  SNAP_PF_ANY_IDLE,    6u,  0u, 0x05A53430u, 0x05A59068u, 0x44474D46u, 0x00000000u, 0x0000003Fu, "guide_matte"  },
    { SNAP_PEER_COMP_GRID,    SNAP_PF_ANY_IDLE,    23u, 0u, 0x05A86B50u, 0x05A59068u, 0x44474D46u, 0x00000000u, 0x007FFFFFu, "comp_grid"    },
    { SNAP_PEER_CINEMA_HUD,   SNAP_PF_ANY_IDLE,    5u,  0u, 0x05AB8790u, 0x05A31D60u, 0x4E415058u, 0x00000000u, 0x0000001Fu, "cinema_hud"   },
    { SNAP_PEER_EVF_DEBOUNCE, SNAP_PF_ANY_IDLE,    5u,  0u, 0x05AE9440u, 0x05AE9440u, 0x46564557u, 0x00000000u, 0x0000001Fu, "evf_debounce" },
    { SNAP_PEER_LCD_D65,      SNAP_PF_SHOOT_IDLE,  3u,  0u, 0x05AADD50u, 0x05AADD50u, 0x3644434Cu, 0x00000000u, 0x00000007u, "lcd_d65_cal"  },
    { SNAP_PEER_FILM_ROLL,    SNAP_PF_STILLS_ONLY, 3u,  0u, 0x05A22440u, 0x05A22440u, 0x4D4C4946u, 0x00000000u, 0x00000007u, "film_roll"    },
    { SNAP_PEER_FILM_RECIPES, SNAP_PF_STILLS_ONLY, 10u, 0u, 0x05A534F0u, 0x05A534F0u, 0x50435246u, 0x00000000u, 0x000003FFu, "film_recipes" },
    { SNAP_PEER_PANO_XPAN,    SNAP_PF_STILLS_ONLY, 3u,  0u, 0x05A31D60u, 0x05A31D60u, 0x4E415058u, 0x00000000u, 0x00000007u, "pano_xpan"    },
    { SNAP_PEER_STILLS_FX,    SNAP_PF_STILLS_ONLY, 11u, 0u, 0x05A657A8u, 0x05A657A8u, 0x58465453u, 0x00000000u, 0x000001FFu, "stills_fx"    },
    { SNAP_PEER_LIVE_FILM_FX, SNAP_PF_ANY_IDLE,    7u,  0u, 0x05ADDAD8u, 0x05ADDAD8u, 0x4C584646u, 0x00000000u, 0x0000007Fu, "live_film_fx" },
    { SNAP_PEER_TEXTURES,     SNAP_PF_SHOOT_IDLE,  6u,  0u, 0x059C1C90u, 0x059C1C90u, 0x58455443u, 0x00000000u, 0x0000003Fu, "textures"     },
    { SNAP_PEER_GHOST,        SNAP_PF_ANY_IDLE,    7u,  0u, 0x05AB8C10u, 0x05AB8C10u, 0x54534847u, 0x00000000u, 0x0000007Du, "ghost_ire"    },
    { SNAP_PEER_PRO_AUDIO,    SNAP_PF_ANY_IDLE,    6u,  0u, 0x05AAEA10u, 0x05AAEA10u, 0x4C445541u, 0x00000000u, 0x0000000Fu, "pro_audio"    },
    { SNAP_PEER_VITALS,       SNAP_PF_ANY_IDLE,    6u,  0u, 0x05AAE590u, 0x05AAE590u, 0x4C544956u, 0x00000000u, 0x0000003Fu, "cinema_vitals"},
};

/* On-disk peer state entry (16 bytes, naturally aligned) */
struct snap_peer_entry {
    sn_u8  peer_id;    /* 0..19 */
    sn_u8  row_idx;    /* 0..31 */
    sn_u8  flags;      /* SNAP_EF_* */
    sn_u8  reserved;   /* 0 */
    sn_u32 raw_val;    /* exact Sony row+0x60 raw value */
    sn_u32 leaf_va;    /* Ver. 2.01 leaf VA cross-check */
    sn_u32 magic;      /* peer pb_block magic cross-check */
};

/*
 * Atomic Crash-Safe On-Disk Binary Format (`struct snap_file_v1`, EXACTLY 512 bytes = 1 SD sector).
 * Stored at /mnt/sd/PRIVATE/CINEMALAB/SESSION_STATE.BIN (and SESSION_SLOT_A/B.BIN).
 * Verified with IEEE 802.3 CRC-32 over bytes [0x000 .. 0x1FC) before any peer replay.
 */
struct snap_file_v1 {
    sn_u32 magic;          /* +0x000: 0x504E5343u ('CSNP') */
    sn_u32 version;        /* +0x004: 1u */
    sn_u32 flags;          /* +0x008: SNAP_FLAG_* (bit 0 = auto_restore_on) */
    sn_u32 entry_count;    /* +0x00c: 0..SNAP_MAX_ENTRIES */
    sn_u32 seq;            /* +0x010: monotonic snapshot counter */
    sn_u32 sysmode;        /* +0x014: sysmode at snapshot time */
    sn_u32 slate_roll;     /* +0x018: Digital Slate roll (1..99) */
    sn_u32 slate_scene;    /* +0x01c: Digital Slate scene (1..999) */
    sn_u32 slate_take;     /* +0x020: Digital Slate take (1..999) */
    sn_u32 slate_auto_log; /* +0x024: Digital Slate auto_log (0..1) */
    sn_u32 rack_has_a;     /* +0x028: Focus Rack has_a (0..1) */
    sn_u32 rack_has_b;     /* +0x02c: Focus Rack has_b (0..1) */
    sn_u32 rack_point_a;   /* +0x030: Focus Rack pos_a */
    sn_u32 rack_point_b;   /* +0x034: Focus Rack pos_b */
    sn_u32 rack_speed_idx; /* +0x038: Focus Rack speed_idx (0..4) */
    sn_u32 rack_lim_en;    /* +0x03c: Focus Rack lim_active (0..1) */
    sn_u32 rack_lens_id;   /* +0x040: Focus Rack stored_lens_id */
    sn_u32 reserved[3];    /* +0x044..+0x04f: 0 */
    struct snap_peer_entry entries[SNAP_MAX_ENTRIES]; /* +0x050..+0x1cf (384 B) */
    sn_u32 reserved_tail[11];                         /* +0x1d0..+0x1fb (44 B) */
    sn_u32 crc32;          /* +0x1fc: IEEE 802.3 CRC-32 over [0x000..0x1fc) */
};

_Static_assert(sizeof(struct snap_peer_entry) == 16u,  "snap_peer_entry must be 16 B");
_Static_assert(sizeof(struct snap_file_v1)    == 512u, "snap_file_v1 must be exactly 512 B");
_Static_assert(__builtin_offsetof(struct snap_file_v1, entries) == 0x50u,  "entries offset");
_Static_assert(__builtin_offsetof(struct snap_file_v1, crc32)   == 0x1FCu, "crc32 offset");

/* Freestanding byte zero/copy helpers (immune to compiler libc synthesis) */
static inline void snap_zero_bytes(void *dst, sn_u32 n) {
    volatile sn_u8 *p = (volatile sn_u8 *)dst;
    for (sn_u32 i = 0u; i < n; i++) p[i] = 0u;
}

static inline void snap_copy_bytes(void *dst, const void *src, sn_u32 n) {
    volatile sn_u8 *d = (volatile sn_u8 *)dst;
    const volatile sn_u8 *s = (const volatile sn_u8 *)src;
    for (sn_u32 i = 0u; i < n; i++) d[i] = s[i];
}

/* Standard IEEE 802.3 CRC-32 (reflected polynomial 0xEDB88320, bit-exact with zlib.crc32) */
static inline sn_u32 snap_crc32_update(sn_u32 crc, const sn_u8 *data, sn_u32 len) {
    sn_u32 c = ~crc;
    for (sn_u32 i = 0u; i < len; i++) {
        c ^= (sn_u32)data[i];
        for (sn_u32 b = 0u; b < 8u; b++) {
            sn_u32 mask = (sn_u32)(-(sn_i32)(c & 1u));
            c = (c >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~c;
}

static inline sn_u32 snap_crc32_buf(const void *data, sn_u32 len) {
    return snap_crc32_update(0u, (const sn_u8 *)data, len);
}

/* Compute and stamp full file CRC-32 over bytes [0x000 .. 0x1FC) */
static inline void snap_file_seal(struct snap_file_v1 *f) {
    f->magic   = SNAP_MAGIC;
    f->version = SNAP_VERSION;
    f->crc32   = snap_crc32_buf((const void *)f, (sn_u32)__builtin_offsetof(struct snap_file_v1, crc32));
}

/* Verify header magic, version, bounds, and IEEE 802.3 CRC-32 */
static inline int snap_file_verify(const struct snap_file_v1 *f) {
    if (!f) return 0;
    if (f->magic != SNAP_MAGIC || f->version != SNAP_VERSION) return 0;
    if (f->entry_count > SNAP_MAX_ENTRIES) return 0;
    sn_u32 calc = snap_crc32_buf((const void *)f, (sn_u32)__builtin_offsetof(struct snap_file_v1, crc32));
    return (calc == f->crc32) ? 1 : 0;
}

/*
 * Zero-Wear Auto-Save Fingerprint: CRC-32 over durable user state ONLY
 * (flags, entry_count, slate_*, rack_*, and entries[] — excludes seq & sysmode).
 * Guarantees 0 SD writes while camera settings remain unchanged!
 */
static inline sn_u32 snap_compute_state_crc(const struct snap_file_v1 *f) {
    sn_u32 crc = 0u;
    sn_u32 hdr_meta[2];
    hdr_meta[0] = f->flags;
    hdr_meta[1] = f->entry_count;
    crc = snap_crc32_update(crc, (const sn_u8 *)hdr_meta, (sn_u32)sizeof(hdr_meta));
    crc = snap_crc32_update(crc, (const sn_u8 *)&f->slate_roll, 11u * 4u); /* slate_* + rack_* */
    sn_u32 cnt = (f->entry_count <= SNAP_MAX_ENTRIES) ? f->entry_count : SNAP_MAX_ENTRIES;
    if (cnt > 0u) {
        crc = snap_crc32_update(crc, (const sn_u8 *)f->entries, cnt * (sn_u32)sizeof(struct snap_peer_entry));
    }
    return crc;
}

/* Check whether a peer's row index is explicitly allowed by SNAP_PEERS[pid].safe_row_mask */
static inline int snap_peer_row_safe(sn_u32 peer_id, sn_u32 row_idx) {
    if (peer_id >= SNAP_NPEERS || row_idx >= 32u) return 0;
    return (((SNAP_PEERS[peer_id].safe_row_mask >> row_idx) & 1u) != 0u) ? 1 : 0;
}

/* Check whether a peer is permitted to replay in the current (sysmode, rec_stat) state */
static inline int snap_peer_mode_allowed(sn_u32 peer_id, sn_u32 sysmode, sn_u32 rec_stat) {
    if (peer_id >= SNAP_NPEERS || rec_stat != 0u) return 0;
    if ((SNAP_PEERS[peer_id].flags & SNAP_PF_STILLS_ONLY) != 0u) {
        return (sysmode == 2u) ? 1 : 0; /* STILLS ONLY */
    }
    return (sysmode == 2u || sysmode == 3u) ? 1 : 0; /* STILLS or MOVIE standby */
}

/* Freestanding string formatting helpers (0 libc) */
static inline sn_u32 sn_app_ch(char *dst, sn_u32 p, sn_u32 cap, char c) {
    if (p + 1u < cap) {
        dst[p++] = c;
        dst[p] = '\0';
    }
    return p;
}

static inline sn_u32 sn_app_str(char *dst, sn_u32 p, sn_u32 cap, const char *s) {
    if (!s) return p;
    while (*s && p + 1u < cap) {
        dst[p++] = *s++;
    }
    if (p < cap) dst[p] = '\0';
    return p;
}

static inline sn_u32 sn_app_u32(char *dst, sn_u32 p, sn_u32 cap, sn_u32 v) {
    char tmp[12];
    sn_u32 n = 0u;
    if (v == 0u) return sn_app_ch(dst, p, cap, '0');
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) {
        p = sn_app_ch(dst, p, cap, tmp[--n]);
    }
    return p;
}

static inline sn_u32 sn_app_hex8(char *dst, sn_u32 p, sn_u32 cap, sn_u32 v) {
    static const char HEX[] = "0123456789abcdef";
    p = sn_app_str(dst, p, cap, "0x");
    for (sn_i32 sh = 28; sh >= 0; sh -= 4) {
        p = sn_app_ch(dst, p, cap, HEX[(v >> (sn_u32)sh) & 0xFu]);
    }
    return p;
}

/* Format toast messages like "SESSION RESTORED (12 MODS)" */
static inline void snap_format_count_toast(char out[48], const char *verb, sn_u32 n_mods) {
    sn_u32 p = 0u;
    out[0] = '\0';
    p = sn_app_str(out, p, 48u, verb);
    p = sn_app_str(out, p, 48u, " (");
    p = sn_app_u32(out, p, 48u, n_mods);
    p = sn_app_str(out, p, 48u, (n_mods == 1u) ? " MOD)" : " MODS)");
    (void)p;
}

/*
 * Format privacy-redacted human-readable JSON snapshot (0 PII, 0 serial numbers).
 * Returns byte length written (excluding NUL), or 0 on error.
 */
static inline sn_u32 snap_format_json(char *out, sn_u32 cap, const struct snap_file_v1 *f, sn_u32 slot) {
    if (!out || cap < 256u || !f) return 0u;
    static const char slot_names[3][8] = { "session", "slot_a", "slot_b" };
    sn_u32 sl = (slot <= SNAP_SLOT_B) ? slot : SNAP_SLOT_MAIN;
    sn_u32 p = 0u;
    out[0] = '\0';

    p = sn_app_str(out, p, cap, "{\n");
    p = sn_app_str(out, p, cap, "  \"schema\": \"a7cii.session_snapshot.v1\",\n");
    p = sn_app_str(out, p, cap, "  \"camera\": \"ILCE-7CM2\",\n");
    p = sn_app_str(out, p, cap, "  \"firmware\": \"2.01\",\n");
    p = sn_app_str(out, p, cap, "  \"privacy_redacted\": true,\n");
    p = sn_app_str(out, p, cap, "  \"slot\": \"");
    p = sn_app_str(out, p, cap, slot_names[sl]);
    p = sn_app_str(out, p, cap, "\",\n");
    p = sn_app_str(out, p, cap, "  \"version\": ");
    p = sn_app_u32(out, p, cap, f->version);
    p = sn_app_str(out, p, cap, ",\n  \"seq\": ");
    p = sn_app_u32(out, p, cap, f->seq);
    p = sn_app_str(out, p, cap, ",\n  \"auto_save_restore\": ");
    p = sn_app_str(out, p, cap, ((f->flags & SNAP_FLAG_AUTO_ON) != 0u) ? "true" : "false");
    p = sn_app_str(out, p, cap, ",\n  \"sysmode\": ");
    p = sn_app_u32(out, p, cap, f->sysmode);
    p = sn_app_str(out, p, cap, ",\n  \"crc32\": \"");
    p = sn_app_hex8(out, p, cap, f->crc32);
    p = sn_app_str(out, p, cap, "\",\n  \"entry_count\": ");
    p = sn_app_u32(out, p, cap, f->entry_count);
    p = sn_app_str(out, p, cap, ",\n  \"peers\": {");

    sn_u32 cnt = (f->entry_count <= SNAP_MAX_ENTRIES) ? f->entry_count : SNAP_MAX_ENTRIES;
    sn_u32 printed = 0u;
    for (sn_u32 i = 0u; i < cnt; i++) {
        const struct snap_peer_entry *e = &f->entries[i];
        if ((e->flags & SNAP_EF_VALID) == 0u || e->peer_id >= SNAP_NPEERS) continue;
        if (printed > 0u) p = sn_app_str(out, p, cap, ",");
        p = sn_app_str(out, p, cap, "\n    \"");
        p = sn_app_str(out, p, cap, SNAP_PEERS[e->peer_id].key);
        p = sn_app_str(out, p, cap, "\": {\"row\": ");
        p = sn_app_u32(out, p, cap, (sn_u32)e->row_idx);
        p = sn_app_str(out, p, cap, ", \"raw\": ");
        p = sn_app_u32(out, p, cap, e->raw_val);
        p = sn_app_str(out, p, cap, "}");
        printed++;
    }
    if (printed > 0u) p = sn_app_str(out, p, cap, "\n  ");
    p = sn_app_str(out, p, cap, "},\n");

    p = sn_app_str(out, p, cap, "  \"digital_slate\": {\"present\": ");
    p = sn_app_str(out, p, cap, ((f->flags & SNAP_FLAG_HAS_SLATE) != 0u) ? "true" : "false");
    p = sn_app_str(out, p, cap, ", \"roll\": ");
    p = sn_app_u32(out, p, cap, f->slate_roll);
    p = sn_app_str(out, p, cap, ", \"scene\": ");
    p = sn_app_u32(out, p, cap, f->slate_scene);
    p = sn_app_str(out, p, cap, ", \"take\": ");
    p = sn_app_u32(out, p, cap, f->slate_take);
    p = sn_app_str(out, p, cap, ", \"auto_log\": ");
    p = sn_app_u32(out, p, cap, f->slate_auto_log);
    p = sn_app_str(out, p, cap, "},\n");

    p = sn_app_str(out, p, cap, "  \"focus_rack\": {\"present\": ");
    p = sn_app_str(out, p, cap, ((f->flags & SNAP_FLAG_HAS_RACK) != 0u) ? "true" : "false");
    p = sn_app_str(out, p, cap, ", \"has_a\": ");
    p = sn_app_u32(out, p, cap, f->rack_has_a);
    p = sn_app_str(out, p, cap, ", \"has_b\": ");
    p = sn_app_u32(out, p, cap, f->rack_has_b);
    p = sn_app_str(out, p, cap, ", \"point_a\": ");
    p = sn_app_u32(out, p, cap, f->rack_point_a);
    p = sn_app_str(out, p, cap, ", \"point_b\": ");
    p = sn_app_u32(out, p, cap, f->rack_point_b);
    p = sn_app_str(out, p, cap, ", \"speed_idx\": ");
    p = sn_app_u32(out, p, cap, f->rack_speed_idx);
    p = sn_app_str(out, p, cap, ", \"lim_enabled\": ");
    p = sn_app_u32(out, p, cap, f->rack_lim_en);
    p = sn_app_str(out, p, cap, "}\n}\n");
    return p;
}

#endif /* WAVE31_SESSION_SNAP_CORE_H */
