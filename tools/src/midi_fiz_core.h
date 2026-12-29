/*
 * midi_fiz_core.h -- Wave 43 Track 4: Zero-Motor USB-C MIDI / HID Cinema FIZ Deck (`midi_fiz_c2_v1`)
 *                    Freestanding Pure-Integer C11 Core (0 FP/SIMD, 0 libc, 0 heap, 0 global mutables)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, Linux 4.9.337-scel+ Cortex-A53)
 *
 * Pure-Integer Subsystems:
 *   1. Full MIDI 1.0 byte-stream state machine:
 *      - Running status (`0x80..0xEF`) preserved across data bytes and across interleaved
 *        System Real-Time messages (`0xF8..0xFF`, e.g. 24 PPQN clock / active sensing).
 *      - Clean System Exclusive (`0xF0..0xF7`) skip & System Common (`0xF1..0xF6`) handling.
 *      - 7-bit Control Change (`0xBn`), optional 14-bit CC (MSB CC0..31 + LSB CC32..63),
 *        14-bit Pitch Bend (`0xEn`), Note On/Off (`0x9n`/`0x8n`, vel==0 -> Note Off).
 *   2. Velocity-damped cinema E-mount focus pull engine (`PID 0x4020`, strictly bounded `step <= 64`):
 *      - Free smooth follow mode (`Focus + Iris FIZ` & `Cinema 8-Knob Map`) with integer Q8
 *        exponential low-pass inertia and zero overshoot.
 *      - Hard-stop A-B mode (`FIZ + A-B Hard Stops`) clamping focus strictly inside
 *        `[min(A,B) .. max(A,B)]` from `focus_rack_c2_v1` (`FCRK`) + live `NATV_F_RULER_MODE`
 *        normalized 0..100 ruler markers (`meter_l`, `meter_r`, `meter_aux`).
 *   3. Cinema 8-Knob quantizers (Iris detent, ISO 5..35, Shutter detent, WB 2500..9900K,
 *      Recipe 0..9, Scope 0..4, edge-triggered REC debounce).
 *   4. `/PRIVATE/CINEMALAB/MIDI.CFG` zero-heap parser + strict 0-NAND `libInfraFsys.so`
 *      removable-drive validators (`/dev/mmcaa..mmccd`, `/dev/mmca..mmcc`, `/dev/mssdadp0..1`).
 *   5. `/proc/modules` & `/proc/asound/cards` parsers + pure-ASCII NATV card/strip/pill formatters.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef WAVE43_MIDI_FIZ_CORE_H
#define WAVE43_MIDI_FIZ_CORE_H

#if (defined(_WIN32) || defined(__x86_64__)) && !defined(HOST_TEST)
#define HOST_TEST 1
#include "fsys_sd_common.h"
#undef HOST_TEST
#else
#include "fsys_sd_common.h"
#endif

typedef __UINT8_TYPE__   mf_u8;
typedef __INT8_TYPE__    mf_i8;
typedef __UINT16_TYPE__  mf_u16;
typedef __INT16_TYPE__   mf_i16;
typedef __UINT32_TYPE__  mf_u32;
typedef __INT32_TYPE__   mf_i32;
typedef __UINT64_TYPE__  mf_u64;
typedef __INT64_TYPE__   mf_i64;
typedef __UINTPTR_TYPE__ mf_uintptr;

#define MFIZ_MAGIC               0x5A49464Du /* 'MFIZ' */
#define MFIZ_VERSION             1u
#define MFIZ_NROWS               6u
#define MFIZ_HUD_DATA_OFF        0x0200u

/* 6 Radio-List Modes (Tab 0 G04 #17 Cinema Lab: Frontier) */
#define MFIZ_MODE_OFF            0u /* Off (clean close + NATV clear) */
#define MFIZ_MODE_PROBE          1u /* Probe USB-C MIDI (100% RO card sniffer, 0 camera writes!) */
#define MFIZ_MODE_FIZ            2u /* Focus + Iris FIZ (CC1/PB Focus, CC2 Iris, CC3 ISO, Note60/CC64 REC) */
#define MFIZ_MODE_8KNOB          3u /* Cinema 8-Knob Map (CC1..8 + MIDI.CFG overrides) */
#define MFIZ_MODE_AB_STOPS       4u /* FIZ + A-B Hard Stops (strictly clamped to FCRK A/B + NATV ruler) */
#define MFIZ_MODE_CC_MON         5u /* Live CC Monitor (100% RO NATV bottom strip, [MENU] minimize) */

/* Runtime Link State */
#define MFIZ_STATE_OFF           0u
#define MFIZ_STATE_PROBING       1u
#define MFIZ_STATE_WAITING_DEV   2u
#define MFIZ_STATE_ACTIVE        3u
#define MFIZ_STATE_ERROR         4u

/* Error Codes (dw[6]) */
#define MFIZ_ERR_NONE            0u
#define MFIZ_ERR_NO_DLSYM        1u
#define MFIZ_ERR_PTHREAD         2u
#define MFIZ_ERR_MMAP            3u
#define MFIZ_ERR_KMOD_LOAD       4u
#define MFIZ_ERR_NO_MIDI_DEV     5u
#define MFIZ_ERR_MIDI_IO         6u
#define MFIZ_ERR_NO_AB_MARKS     7u
#define MFIZ_ERR_NO_SD           8u

/* Probe Flags (dw[12]) */
#define MFIZ_PF_KMOD_USBMIDI_F   (1u << 0)
#define MFIZ_PF_KMOD_RAWMIDI_F   (1u << 1)
#define MFIZ_PF_KMOD_USBHID_F    (1u << 2)
#define MFIZ_PF_KMOD_USBMIDI_LD  (1u << 3)
#define MFIZ_PF_KMOD_RAWMIDI_LD  (1u << 4)
#define MFIZ_PF_KMOD_USBHID_LD   (1u << 5)
#define MFIZ_PF_XHCI_LD          (1u << 6)
#define MFIZ_PF_MIDI_DEV_FOUND   (1u << 7)
#define MFIZ_PF_HID_DEV_FOUND    (1u << 8)
#define MFIZ_PF_CFG_LOADED       (1u << 9)
#define MFIZ_PF_FCRK_AB_VALID    (1u << 10)
#define MFIZ_PF_SND_USB_AUDIO_LD (1u << 11)

/* MIDI 1.0 Decoded Event Kinds */
#define MFIZ_EV_NONE             0u
#define MFIZ_EV_NOTE_OFF         1u
#define MFIZ_EV_NOTE_ON          2u
#define MFIZ_EV_POLY_AT          3u
#define MFIZ_EV_CC               4u
#define MFIZ_EV_PROG_CHG         5u
#define MFIZ_EV_CH_AT            6u
#define MFIZ_EV_PITCH_BEND       7u

/* Camera Focus Pull & Exposure Safety Limits */
#define MFIZ_FOCUS_STEP_MAX      64u        /* Max PID 0x4020 step per IPC call (matches focus_rack_block.c) */
#define MFIZ_FOCUS_DEADZONE      2u         /* Minimum focus delta to issue motor step (0 jitter) */
#define MFIZ_VAL14_MAX           16383u     /* 14-bit full scale */
#define MFIZ_VAL14_CENTER        8192u      /* PitchBend center */
#define MFIZ_ISO_MIN_IDX         5u         /* Sony Ver. 2.01 ISO 100 native base */
#define MFIZ_ISO_MAX_IDX         35u        /* Sony Ver. 2.01 ISO 102400 safe cinema ceiling (<= 41) */
#define MFIZ_WB_KELVIN_MIN       2500u
#define MFIZ_WB_KELVIN_MAX       9900u
#define MFIZ_REC_DEBOUNCE_MS     450u
#define MFIZ_IRIS_MAX_STEPS      4u
#define MFIZ_SHUTTER_MAX_STEPS   4u

/* Verified Ver. 2.01 Peer Leaf VAs & Magics */
#define MFIZ_FCRK_LEAF_VA        0x05A7F400ULL
#define MFIZ_FCRK_MAGIC          0x4B524346u /* 'FCRK' */
#define MFIZ_FCRK_HAS_A_OFF      0x28u
#define MFIZ_FCRK_HAS_B_OFF      0x2Cu
#define MFIZ_FCRK_POS_A_OFF      0x30u
#define MFIZ_FCRK_POS_B_OFF      0x34u
#define MFIZ_FCRK_LENS_ID_OFF    0x38u

#define MFIZ_FRCP_LEAF_VA        0x05A534F0ULL
#define MFIZ_FRCP_MAGIC          0x50435246u /* 'FRCP' */
#define MFIZ_FRCP_ACTIVE_OFF     0x30u
#define MFIZ_FRCP_ALIAS_BASE     3244u       /* 3244..3253 (0..9) */
#define MFIZ_FRCP_NCHOICES       10u

#define MFIZ_SCOP_LEAF_VA        0x05A196D0ULL
#define MFIZ_SCOP_MAGIC          0x504F4353u /* 'SCOP' */
#define MFIZ_SCOP_MODE_OFF       0x0Cu
#define MFIZ_SCOP_NCHOICES       5u          /* Off / Waveform / EL Zone / False Color / Astro Red */

/* Ver. 2.01 OSAL Key Mailbox (verified in field_triggers_core.h & appFw 0x01794860) */
#define MFIZ_OSAL_KEY_MBX        0x005503E0u
#define MFIZ_OSAL_KEY_MSG_SIZE   0x20u
#define MFIZ_OSAL_KEY_WAIT       1u
#define MFIZ_KEY_TACT_STARTSTOP  0x0000001Cu /* Movie REC button keycode */
#define MFIZ_SYSMODE_STILLS      2u
#define MFIZ_SYSMODE_MOVIE       3u

/* Dispatch Action Bitmask returned by pure MIDI-to-Camera router */
#define MFIZ_ACT_NONE            0u
#define MFIZ_ACT_FOCUS           (1u << 0)
#define MFIZ_ACT_IRIS            (1u << 1)
#define MFIZ_ACT_ISO             (1u << 2)
#define MFIZ_ACT_SHUTTER         (1u << 3)
#define MFIZ_ACT_WB              (1u << 4)
#define MFIZ_ACT_RECIPE          (1u << 5)
#define MFIZ_ACT_SCOPE           (1u << 6)
#define MFIZ_ACT_REC_TOGGLE      (1u << 7)

/* Lock-Free HUD Peer Telemetry Struct (H.data + 0x0200, 64 B) */
struct mfiz_hud_telemetry {
    volatile mf_u32 magic;        /* +0x00: 'MFIZ' */
    volatile mf_u32 version;      /* +0x04: 1u */
    volatile mf_u32 state;        /* +0x08: MFIZ_STATE_* */
    volatile mf_u32 mode;         /* +0x0C: MFIZ_MODE_* (0..5) */
    volatile mf_u32 dev_card;     /* +0x10: detected ALSA MIDI card index (0..7 or 0xFFFFFFFF) */
    volatile mf_u32 last_status;  /* +0x14: last MIDI status byte */
    volatile mf_u32 last_cc;      /* +0x18: last CC / Note number */
    volatile mf_u32 last_val;     /* +0x1C: last 7-bit CC / velocity value */
    volatile mf_u32 last_val14;   /* +0x20: last 14-bit PitchBend / CC value (0..16383) */
    volatile mf_u32 ab_valid;     /* +0x24: 1 when FCRK A & B hard-stop marks are active */
    volatile mf_u32 ruler_cur;    /* +0x28: 0..100 normalized ruler position */
    volatile mf_u32 msgs_rx;      /* +0x2C: total decoded MIDI messages */
    volatile mf_u32 focus_cmds;   /* +0x30: total PID 0x4020 focus steps sent */
    volatile mf_u32 ctrl_cmds;    /* +0x34: total exposure/REC/peer commands sent */
    volatile mf_u32 cfg_loaded;   /* +0x38: 1 if /PRIVATE/CINEMALAB/MIDI.CFG loaded */
    volatile mf_u32 seq;          /* +0x3C: monotonic release counter */
};
_Static_assert(sizeof(struct mfiz_hud_telemetry) == 64u, "mfiz_hud_telemetry must be 64 B");

/* =========================================================================
 * 1. Pure-Integer ASCII String & Number Formatters (0 libc, 0 FP)
 * ========================================================================= */
static inline mf_u32 mfiz_app_ch(char *dst, mf_u32 pos, mf_u32 cap, char ch) {
    if (!dst || cap == 0u) return 0u;
    if (pos + 1u < cap) dst[pos++] = ch;
    dst[pos] = '\0';
    return pos;
}

static inline mf_u32 mfiz_app_str(char *dst, mf_u32 pos, mf_u32 cap, const char *s) {
    if (!dst || cap == 0u) return 0u;
    if (s) {
        while (*s && pos + 1u < cap) dst[pos++] = *s++;
    }
    dst[pos] = '\0';
    return pos;
}

static inline mf_u32 mfiz_app_u32(char *dst, mf_u32 pos, mf_u32 cap, mf_u32 v) {
    char tmp[12];
    mf_u32 n = 0u;
    do {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v != 0u && n < 11u);
    while (n > 0u && pos + 1u < cap) dst[pos++] = tmp[--n];
    if (dst && cap > 0u) dst[pos] = '\0';
    return pos;
}

static inline mf_u32 mfiz_app_hex2(char *dst, mf_u32 pos, mf_u32 cap, mf_u32 v) {
    static const char k_hex[17] = "0123456789ABCDEF";
    pos = mfiz_app_ch(dst, pos, cap, k_hex[(v >> 4u) & 0xFu]);
    return mfiz_app_ch(dst, pos, cap, k_hex[v & 0xFu]);
}

/* =========================================================================
 * 2. MIDI 1.0 Stream Parser (Running Status, SysEx Skip, Real-Time, 14-bit CC/PB)
 * ========================================================================= */
struct mfiz_midi_event {
    mf_u8  kind;        /* MFIZ_EV_* */
    mf_u8  ch;          /* 0..15 (display 1..16) */
    mf_u8  d1;          /* CC# / Note# / LSB */
    mf_u8  d2;          /* Value / Velocity / MSB */
    mf_u16 val14;       /* 0..16383 (PitchBend or 14-bit CC or 7-bit*129) */
    mf_u8  raw_status;  /* Original status byte (e.g. 0xB0, 0xE0, 0x90) */
    mf_u8  is_14bit_cc; /* 1 when composed from MSB CC0..31 + LSB CC32..63 */
};

struct mfiz_midi_parser {
    mf_u8  running_status; /* Current channel voice status (0x80..0xEF), or 0 */
    mf_u8  active_status;  /* Active status including System Common (0x80..0xF3) */
    mf_u8  in_sysex;       /* 1 while discarding 0xF0..0xF7 SysEx bytes */
    mf_u8  need_bytes;     /* Expected data bytes for active_status (0, 1, or 2) */
    mf_u8  have_bytes;     /* Data bytes accumulated so far (0 or 1) */
    mf_u8  data0;          /* First data byte */
    mf_u8  pad[2];
    mf_u8  cc_msb[32];     /* Last seen CC0..31 MSB values for optional 14-bit CC */
    mf_u32 cc_msb_mask;    /* Bitmask of CC0..31 seen since reset */
    mf_u32 rt_ignored;     /* Count of ignored Real-Time bytes (0xF8..0xFF) */
    mf_u32 sysex_skipped;  /* Count of skipped SysEx payload/end bytes */
    mf_u32 msgs_decoded;   /* Total decoded voice events */
};

static inline void mfiz_midi_parser_init(struct mfiz_midi_parser *p) {
    if (!p) return;
    mf_u8 *b = (mf_u8 *)p;
    for (mf_u32 i = 0u; i < (mf_u32)sizeof(*p); i++) b[i] = 0u;
}

static inline mf_u8 mfiz_status_data_len(mf_u8 st) {
    if (st >= 0x80u && st <= 0xEFu) {
        mf_u8 hi = (mf_u8)(st & 0xF0u);
        if (hi == 0xC0u || hi == 0xD0u) return 1u;
        return 2u;
    }
    if (st == 0xF1u || st == 0xF3u) return 1u;
    if (st == 0xF2u) return 2u;
    return 0u;
}

/* Feed one raw MIDI 1.0 byte. Returns 1 and fills *ev when a channel voice event completes. */
static inline int mfiz_midi_feed_byte(struct mfiz_midi_parser *p,
                                      mf_u8 byte,
                                      struct mfiz_midi_event *ev) {
    if (!p || !ev) return 0;

    /* System Real-Time (0xF8..0xFF): transparent, never disturbs running status or SysEx! */
    if (byte >= 0xF8u) {
        p->rt_ignored++;
        return 0;
    }

    /* Status bytes (0x80..0xF7) */
    if ((byte & 0x80u) != 0u) {
        if (byte == 0xF0u) {
            p->in_sysex       = 1u;
            p->running_status = 0u;
            p->active_status  = 0u;
            p->need_bytes     = 0u;
            p->have_bytes     = 0u;
            return 0;
        }
        if (byte == 0xF7u) {
            if (p->in_sysex) p->sysex_skipped++;
            p->in_sysex       = 0u;
            p->running_status = 0u;
            p->active_status  = 0u;
            p->need_bytes     = 0u;
            p->have_bytes     = 0u;
            return 0;
        }
        p->in_sysex   = 0u;
        p->have_bytes = 0u;
        if (byte >= 0xF1u && byte <= 0xF6u) {
            p->running_status = 0u;
            p->active_status  = byte;
            p->need_bytes     = mfiz_status_data_len(byte);
            return 0;
        }
        p->running_status = byte;
        p->active_status  = byte;
        p->need_bytes     = mfiz_status_data_len(byte);
        return 0;
    }

    /* Data byte (0x00..0x7F) */
    if (p->in_sysex) {
        p->sysex_skipped++;
        return 0;
    }

    if (p->active_status == 0u) {
        if (p->running_status == 0u) return 0;
        p->active_status = p->running_status;
        p->need_bytes    = mfiz_status_data_len(p->active_status);
        p->have_bytes    = 0u;
    }

    if (p->need_bytes == 0u) return 0;

    if (p->need_bytes == 2u && p->have_bytes == 0u) {
        p->data0      = byte;
        p->have_bytes = 1u;
        return 0;
    }

    mf_u8 st = p->active_status;
    mf_u8 d1 = (p->need_bytes == 2u) ? p->data0 : byte;
    mf_u8 d2 = (p->need_bytes == 2u) ? byte     : 0u;

    p->have_bytes = 0u;
    if (st >= 0xF0u) {
        p->active_status = 0u;
        p->need_bytes    = 0u;
        return 0;
    }
    p->active_status = p->running_status;

    ev->raw_status  = st;
    ev->ch          = (mf_u8)(st & 0x0Fu);
    ev->d1          = d1;
    ev->d2          = d2;
    ev->val14       = (mf_u16)((mf_u32)d2 * 129u); /* Exact 0->0, 127->16383 */
    ev->is_14bit_cc = 0u;

    switch (st & 0xF0u) {
        case 0x80u:
            ev->kind = MFIZ_EV_NOTE_OFF;
            break;
        case 0x90u:
            ev->kind = (d2 == 0u) ? MFIZ_EV_NOTE_OFF : MFIZ_EV_NOTE_ON;
            break;
        case 0xA0u:
            ev->kind = MFIZ_EV_POLY_AT;
            break;
        case 0xB0u:
            ev->kind = MFIZ_EV_CC;
            if (d1 < 32u) {
                p->cc_msb[d1] = d2;
                p->cc_msb_mask |= (1u << d1);
                ev->val14 = (mf_u16)((mf_u32)d2 * 129u);
            } else if (d1 < 64u) {
                mf_u8 msb_cc = (mf_u8)(d1 - 32u);
                if ((p->cc_msb_mask & (1u << msb_cc)) != 0u) {
                    ev->val14       = (mf_u16)(((mf_u32)p->cc_msb[msb_cc] << 7u) | (mf_u32)d2);
                    ev->is_14bit_cc = 1u;
                }
            }
            break;
        case 0xC0u:
            ev->kind = MFIZ_EV_PROG_CHG;
            break;
        case 0xD0u:
            ev->kind = MFIZ_EV_CH_AT;
            break;
        case 0xE0u:
            ev->kind  = MFIZ_EV_PITCH_BEND;
            ev->val14 = (mf_u16)(((mf_u32)d2 << 7u) | (mf_u32)d1);
            break;
        default:
            ev->kind = MFIZ_EV_NONE;
            return 0;
    }

    p->msgs_decoded++;
    return 1;
}

/* =========================================================================
 * 3. Configuration (`MIDI.CFG`) & Cinema 8-Knob Default Mapping
 * ========================================================================= */
struct mfiz_cfg {
    mf_u8 ch_filter;      /* 0 = OMNI (all 16 channels), 1..16 = exact MIDI channel */
    mf_u8 cc_focus;       /* default CC 1 */
    mf_u8 cc_iris;        /* default CC 2 */
    mf_u8 cc_iso;         /* default CC 3 */
    mf_u8 cc_shutter;     /* default CC 4 */
    mf_u8 cc_wb;          /* default CC 5 */
    mf_u8 cc_recipe;      /* default CC 6 */
    mf_u8 cc_scope;       /* default CC 7 */
    mf_u8 cc_rec;         /* default CC 8 */
    mf_u8 cc_rec_alt;     /* default CC 64 (sustain pedal) */
    mf_u8 note_rec;       /* default Note 60 (Middle C) */
    mf_u8 use_pitchbend;  /* 1 = PitchBend also drives smooth 14-bit Focus */
    mf_u8 focus_damping;  /* 0..7 (default 3: smooth cinema inertia) */
    mf_u8 focus_invert;   /* 0 = normal (CW=Far), 1 = inverted (CW=Near) */
    mf_u8 focus_gain;     /* 1..16 (default 4: free-mode travel scaling) */
    mf_u8 valid_keys;     /* count of valid keys parsed from MIDI.CFG */
};

static inline void mfiz_cfg_defaults(struct mfiz_cfg *c) {
    if (!c) return;
    c->ch_filter     = 0u;  /* OMNI */
    c->cc_focus      = 1u;
    c->cc_iris       = 2u;
    c->cc_iso        = 3u;
    c->cc_shutter    = 4u;
    c->cc_wb         = 5u;
    c->cc_recipe     = 6u;
    c->cc_scope      = 7u;
    c->cc_rec        = 8u;
    c->cc_rec_alt    = 64u;
    c->note_rec      = 60u;
    c->use_pitchbend = 1u;
    c->focus_damping = 3u;
    c->focus_invert  = 0u;
    c->focus_gain    = 4u;
    c->valid_keys    = 0u;
}

static inline char mfiz_toupper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - ('a' - 'A')) : c;
}

static inline int mfiz_key_eq(const char *s, mf_u32 len, const char *lit) {
    mf_u32 i = 0u;
    while (i < len && lit[i] != '\0') {
        if (mfiz_toupper(s[i]) != lit[i]) return 0;
        i++;
    }
    return (i == len && lit[i] == '\0') ? 1 : 0;
}

/* Parse `<drv>:/PRIVATE/CINEMALAB/MIDI.CFG` (`KEY=VALUE`, `#`/`;` comments). Returns parsed key count. */
static inline mf_u32 mfiz_parse_cfg(const char *buf, mf_u32 len, struct mfiz_cfg *c) {
    if (!c) return 0u;
    mfiz_cfg_defaults(c);
    if (!buf || len == 0u) return 0u;

    mf_u32 pos = 0u;
    mf_u32 parsed = 0u;
    while (pos < len) {
        while (pos < len && (buf[pos] == ' ' || buf[pos] == '\t' || buf[pos] == '\r' || buf[pos] == '\n')) pos++;
        if (pos >= len) break;
        if (buf[pos] == '#' || buf[pos] == ';') {
            while (pos < len && buf[pos] != '\n') pos++;
            continue;
        }
        mf_u32 ks = pos;
        while (pos < len && buf[pos] != '=' && buf[pos] != '\n' && buf[pos] != '\r' && buf[pos] != '#') pos++;
        if (pos >= len || buf[pos] != '=') {
            while (pos < len && buf[pos] != '\n') pos++;
            continue;
        }
        mf_u32 ke = pos;
        while (ke > ks && (buf[ke - 1u] == ' ' || buf[ke - 1u] == '\t')) ke--;
        pos++; /* skip '=' */
        while (pos < len && (buf[pos] == ' ' || buf[pos] == '\t')) pos++;
        if (pos >= len || buf[pos] < '0' || buf[pos] > '9') {
            while (pos < len && buf[pos] != '\n') pos++;
            continue;
        }
        mf_u32 val = 0u;
        while (pos < len && buf[pos] >= '0' && buf[pos] <= '9') {
            if (val < 100000u) val = val * 10u + (mf_u32)(buf[pos] - '0');
            pos++;
        }
        while (pos < len && buf[pos] != '\n') pos++;

        mf_u32 klen = ke - ks;
        const char *kp = buf + ks;
        if (mfiz_key_eq(kp, klen, "CHANNEL")) {
            c->ch_filter = (mf_u8)((val <= 16u) ? val : 0u);
            parsed++;
        } else if (mfiz_key_eq(kp, klen, "CC_FOCUS") && val <= 127u) {
            c->cc_focus = (mf_u8)val; parsed++;
        } else if (mfiz_key_eq(kp, klen, "CC_IRIS") && val <= 127u) {
            c->cc_iris = (mf_u8)val; parsed++;
        } else if (mfiz_key_eq(kp, klen, "CC_ISO") && val <= 127u) {
            c->cc_iso = (mf_u8)val; parsed++;
        } else if (mfiz_key_eq(kp, klen, "CC_SHUTTER") && val <= 127u) {
            c->cc_shutter = (mf_u8)val; parsed++;
        } else if (mfiz_key_eq(kp, klen, "CC_WB") && val <= 127u) {
            c->cc_wb = (mf_u8)val; parsed++;
        } else if (mfiz_key_eq(kp, klen, "CC_RECIPE") && val <= 127u) {
            c->cc_recipe = (mf_u8)val; parsed++;
        } else if (mfiz_key_eq(kp, klen, "CC_SCOPE") && val <= 127u) {
            c->cc_scope = (mf_u8)val; parsed++;
        } else if (mfiz_key_eq(kp, klen, "CC_REC") && val <= 127u) {
            c->cc_rec = (mf_u8)val; parsed++;
        } else if (mfiz_key_eq(kp, klen, "CC_REC_ALT") && val <= 127u) {
            c->cc_rec_alt = (mf_u8)val; parsed++;
        } else if (mfiz_key_eq(kp, klen, "NOTE_REC") && val <= 127u) {
            c->note_rec = (mf_u8)val; parsed++;
        } else if (mfiz_key_eq(kp, klen, "PITCHBEND_FOCUS")) {
            c->use_pitchbend = (val != 0u) ? 1u : 0u; parsed++;
        } else if (mfiz_key_eq(kp, klen, "FOCUS_DAMPING")) {
            c->focus_damping = (mf_u8)((val > 7u) ? 7u : val); parsed++;
        } else if (mfiz_key_eq(kp, klen, "FOCUS_INVERT")) {
            c->focus_invert = (val != 0u) ? 1u : 0u; parsed++;
        } else if (mfiz_key_eq(kp, klen, "FOCUS_GAIN")) {
            if (val < 1u) val = 1u;
            if (val > 16u) val = 16u;
            c->focus_gain = (mf_u8)val; parsed++;
        }
    }
    c->valid_keys = (mf_u8)((parsed > 255u) ? 255u : parsed);
    return parsed;
}

/* =========================================================================
 * 4. Velocity-Damped Cinema Focus Pull & A-B Hard-Stop Clamping Engine
 * ========================================================================= */
struct mfiz_focus_smoother {
    mf_u32 seeded;         /* 1 once initial knob position captured */
    mf_u32 target_val14;   /* Latest raw 14-bit MIDI knob target (0..16383) */
    mf_i32 smooth_q8;      /* Integer Q8 smoothed 14-bit position (val14 << 8) */
    mf_i32 last_emitted;   /* Last integer focus coordinate emitted */
    mf_u32 ab_active;      /* 1 when clamping strictly inside [ab_lo..ab_hi] */
    mf_u32 ab_lo;          /* min(pos_a, pos_b) */
    mf_u32 ab_hi;          /* max(pos_a, pos_b) */
    mf_u32 ab_a;           /* raw Focus Rack A mark */
    mf_u32 ab_b;           /* raw Focus Rack B mark */
    mf_u32 cur_lens_pos;   /* Latest tracked / read E-mount focus position */
    mf_u32 clamped_target; /* Last A-B clamped lens target */
};

static inline void mfiz_focus_init(struct mfiz_focus_smoother *f) {
    if (!f) return;
    mf_u8 *b = (mf_u8 *)f;
    for (mf_u32 i = 0u; i < (mf_u32)sizeof(*f); i++) b[i] = 0u;
}

/* Clamp a 14-bit MIDI value strictly between Focus Rack marks A and B (order-agnostic!). */
static inline mf_u32 mfiz_ab_map_target(mf_u32 val14, mf_u32 pos_a, mf_u32 pos_b, mf_u8 invert) {
    if (val14 > MFIZ_VAL14_MAX) val14 = MFIZ_VAL14_MAX;
    mf_u32 v = invert ? (MFIZ_VAL14_MAX - val14) : val14;
    mf_u32 lo = (pos_a <= pos_b) ? pos_a : pos_b;
    mf_u32 hi = (pos_a <= pos_b) ? pos_b : pos_a;
    if (lo == hi) return lo;
    mf_u64 span = (mf_u64)(hi - lo);
    mf_u32 mapped;
    if (pos_a <= pos_b) {
        mapped = lo + (mf_u32)((span * (mf_u64)v + (MFIZ_VAL14_MAX >> 1u)) / (mf_u64)MFIZ_VAL14_MAX);
    } else {
        mapped = hi - (mf_u32)((span * (mf_u64)v + (MFIZ_VAL14_MAX >> 1u)) / (mf_u64)MFIZ_VAL14_MAX);
    }
    if (mapped < lo) mapped = lo;
    if (mapped > hi) mapped = hi;
    return mapped;
}

/* Compute normalized 0..100 markers for NATV_KIND_STRIP_BOTTOM | NATV_F_RULER_MODE */
static inline void mfiz_ab_ruler_pct(mf_u32 pos_a, mf_u32 pos_b, mf_u32 cur_pos,
                                     mf_u32 *out_a_pct, mf_u32 *out_cur_pct, mf_u32 *out_b_pct) {
    mf_u32 lo = (pos_a <= pos_b) ? pos_a : pos_b;
    mf_u32 hi = (pos_a <= pos_b) ? pos_b : pos_a;
    mf_u32 a_p = 10u;
    mf_u32 b_p = 90u;
    mf_u32 c_p = 50u;
    if (hi > lo) {
        mf_u32 clamped = (cur_pos < lo) ? lo : ((cur_pos > hi) ? hi : cur_pos);
        mf_u64 num = (mf_u64)(clamped - lo) * 80ULL;
        mf_u32 rel = (mf_u32)(num / (mf_u64)(hi - lo));
        c_p = (pos_a <= pos_b) ? (10u + rel) : (90u - rel);
        if (c_p < 10u) c_p = 10u;
        if (c_p > 90u) c_p = 90u;
    }
    if (out_a_pct)   *out_a_pct   = a_p;
    if (out_cur_pct) *out_cur_pct = c_p;
    if (out_b_pct)   *out_b_pct   = b_p;
}

/* Update target from incoming 14-bit focus CC / PitchBend */
static inline void mfiz_focus_set_target(struct mfiz_focus_smoother *f, mf_u32 val14) {
    if (!f) return;
    if (val14 > MFIZ_VAL14_MAX) val14 = MFIZ_VAL14_MAX;
    f->target_val14 = val14;
    if (!f->seeded) {
        f->seeded       = 1u;
        f->smooth_q8    = (mf_i32)(val14 << 8u);
        f->last_emitted = (mf_i32)val14;
    }
}

/*
 * Advance one control tick (e.g. 10 ms). Computes bounded PID 0x4020 step (`1..64`) + `dir` (`0=Far, 1=Near`).
 * Returns 1 when a motor step should be issued, 0 when settled inside deadzone (0 jitter!).
 */
static inline int mfiz_focus_tick(struct mfiz_focus_smoother *f,
                                  const struct mfiz_cfg *cfg,
                                  mf_u32 ab_mode,
                                  mf_u32 ab_valid,
                                  mf_u32 pos_a,
                                  mf_u32 pos_b,
                                  mf_u32 cur_lens_pos,
                                  mf_u32 *out_dir,
                                  mf_u32 *out_step) {
    if (out_dir)  *out_dir  = 0u;
    if (out_step) *out_step = 0u;
    if (!f || !cfg || !f->seeded) return 0;

    mf_u32 sh = (cfg->focus_damping > 7u) ? 7u : (mf_u32)cfg->focus_damping;
    mf_i32 tgt_q8 = (mf_i32)(f->target_val14 << 8u);
    mf_i32 err_q8 = tgt_q8 - f->smooth_q8;
    if (sh == 0u) {
        f->smooth_q8 = tgt_q8;
    } else if (err_q8 != 0) {
        mf_i32 step_q8 = err_q8 >> sh;
        if (step_q8 == 0) step_q8 = (err_q8 > 0) ? 1 : -1;
        f->smooth_q8 += step_q8;
    }
    mf_u32 sm_val14 = (f->smooth_q8 <= 0) ? 0u : (mf_u32)(f->smooth_q8 >> 8u);
    if (sm_val14 > MFIZ_VAL14_MAX) sm_val14 = MFIZ_VAL14_MAX;

    if (ab_mode) {
        if (!ab_valid || pos_a == pos_b) {
            f->ab_active = 0u;
            return 0;
        }
        mf_u32 lo = (pos_a <= pos_b) ? pos_a : pos_b;
        mf_u32 hi = (pos_a <= pos_b) ? pos_b : pos_a;
        f->ab_active    = 1u;
        f->ab_lo        = lo;
        f->ab_hi        = hi;
        f->ab_a         = pos_a;
        f->ab_b         = pos_b;
        f->cur_lens_pos = cur_lens_pos;

        mf_u32 tgt_pos = mfiz_ab_map_target(sm_val14, pos_a, pos_b, cfg->focus_invert);
        f->clamped_target = tgt_pos;

        mf_i32 diff = (mf_i32)tgt_pos - (mf_i32)cur_lens_pos;
        mf_u32 adiff = (diff < 0) ? (mf_u32)(-diff) : (mf_u32)diff;
        if (adiff < MFIZ_FOCUS_DEADZONE) return 0;

        mf_u32 step = adiff;
        if (sh >= 2u && step > 8u) {
            step = (step + 1u) >> 1u;
        }
        if (step > MFIZ_FOCUS_STEP_MAX) step = MFIZ_FOCUS_STEP_MAX;
        if (step > adiff) step = adiff;
        if (step == 0u) return 0;

        mf_u32 dir = (diff > 0) ? 0u : 1u;
        if (out_dir)  *out_dir  = dir;
        if (out_step) *out_step = step;
        return 1;
    }

    f->ab_active = 0u;
    mf_i32 d14 = (mf_i32)sm_val14 - f->last_emitted;
    mf_u32 ad14 = (d14 < 0) ? (mf_u32)(-d14) : (mf_u32)d14;
    mf_u32 gain = (cfg->focus_gain < 1u) ? 1u : ((cfg->focus_gain > 16u) ? 16u : (mf_u32)cfg->focus_gain);
    mf_u32 units = (ad14 * gain) >> 6u;
    if (units < 1u) return 0;
    if (units > MFIZ_FOCUS_STEP_MAX) units = MFIZ_FOCUS_STEP_MAX;

    mf_i32 consumed14 = (mf_i32)((units << 6u) / gain);
    if (consumed14 < 1) consumed14 = 1;
    if (d14 > 0) {
        f->last_emitted += consumed14;
        if (f->last_emitted > (mf_i32)sm_val14) f->last_emitted = (mf_i32)sm_val14;
    } else {
        f->last_emitted -= consumed14;
        if (f->last_emitted < (mf_i32)sm_val14) f->last_emitted = (mf_i32)sm_val14;
    }

    mf_u32 dir = (d14 > 0) ? 0u : 1u;
    if (cfg->focus_invert) dir ^= 1u;
    if (out_dir)  *out_dir  = dir;
    if (out_step) *out_step = units;
    return 1;
}

/* =========================================================================
 * 5. Cinema 8-Knob Quantizers & MIDI-to-Camera Action Router
 * ========================================================================= */
static inline mf_u32 mfiz_cc_to_iso_idx(mf_u8 cc_val) {
    mf_u32 v = (cc_val > 127u) ? 127u : (mf_u32)cc_val;
    return MFIZ_ISO_MIN_IDX + ((v * (MFIZ_ISO_MAX_IDX - MFIZ_ISO_MIN_IDX) + 63u) / 127u);
}

static inline mf_u32 mfiz_cc_to_wb_kelvin(mf_u8 cc_val) {
    mf_u32 v = (cc_val > 127u) ? 127u : (mf_u32)cc_val;
    mf_u32 step = (v * 74u + 63u) / 127u;
    mf_u32 k = MFIZ_WB_KELVIN_MIN + step * 100u;
    if (k < MFIZ_WB_KELVIN_MIN) k = MFIZ_WB_KELVIN_MIN;
    if (k > MFIZ_WB_KELVIN_MAX) k = MFIZ_WB_KELVIN_MAX;
    return k;
}

static inline mf_u32 mfiz_cc_to_recipe_idx(mf_u8 cc_val) {
    mf_u32 v = (cc_val > 127u) ? 127u : (mf_u32)cc_val;
    mf_u32 idx = (v * (MFIZ_FRCP_NCHOICES - 1u) + 63u) / 127u;
    return (idx < MFIZ_FRCP_NCHOICES) ? idx : (MFIZ_FRCP_NCHOICES - 1u);
}

static inline mf_u32 mfiz_cc_to_scope_idx(mf_u8 cc_val) {
    mf_u32 v = (cc_val > 127u) ? 127u : (mf_u32)cc_val;
    mf_u32 idx = (v * (MFIZ_SCOP_NCHOICES - 1u) + 63u) / 127u;
    return (idx < MFIZ_SCOP_NCHOICES) ? idx : (MFIZ_SCOP_NCHOICES - 1u);
}

static inline mf_u32 mfiz_scope_idx_to_alias(mf_u32 idx) {
    if (idx == 1u) return 3167u; /* Waveform */
    if (idx == 2u) return 4734u; /* EL Zone */
    if (idx == 3u) return 1542u; /* False Color */
    if (idx == 4u) return 4735u; /* Astro Red */
    return 3166u;                /* Off */
}

struct mfiz_router_state {
    mf_u8  iris_seeded;
    mf_u8  iris_detent;
    mf_u8  shutter_seeded;
    mf_u8  shutter_detent;
    mf_u8  iso_seeded;
    mf_u8  iso_last_idx;
    mf_u8  wb_seeded;
    mf_u8  recipe_seeded;
    mf_u8  recipe_last;
    mf_u8  scope_seeded;
    mf_u8  scope_last;
    mf_u8  rec_cc_high;
    mf_u16 wb_last_kelvin;
    mf_u16 pad0;
    mf_u32 last_rec_ms;
};

struct mfiz_routed_cmd {
    mf_u32 mask;          /* MFIZ_ACT_* bitmask */
    mf_u32 iris_dir;      /* 0=open/brighter, 1=close/darker */
    mf_u32 iris_steps;    /* 1..4 */
    mf_u32 iso_idx;       /* 5..35 */
    mf_u32 shutter_dir;   /* 0=brighter/slower, 1=darker/faster */
    mf_u32 shutter_steps; /* 1..4 */
    mf_u32 wb_kelvin;     /* 2500..9900 */
    mf_u32 recipe_idx;    /* 0..9 */
    mf_u32 scope_idx;     /* 0..4 */
};

static inline void mfiz_router_init(struct mfiz_router_state *rs) {
    if (!rs) return;
    mf_u8 *b = (mf_u8 *)rs;
    for (mf_u32 i = 0u; i < (mf_u32)sizeof(*rs); i++) b[i] = 0u;
}

/*
 * Route one decoded MIDI event according to active mode (0..5) and `cfg`.
 * STRICT READ-ONLY GUARANTEE:
 *   In MFIZ_MODE_OFF (0), MFIZ_MODE_PROBE (1), and MFIZ_MODE_CC_MON (5),
 *   ALWAYS returns mask == 0 (ZERO focus/iris/ISO/shutter/WB/REC camera writes!).
 */
static inline mf_u32 mfiz_route_event(struct mfiz_router_state *rs,
                                      struct mfiz_focus_smoother *fs,
                                      const struct mfiz_cfg *cfg,
                                      mf_u32 mode,
                                      const struct mfiz_midi_event *ev,
                                      mf_u32 now_ms,
                                      struct mfiz_routed_cmd *cmd) {
    if (!cmd) return MFIZ_ACT_NONE;
    mf_u8 *cb = (mf_u8 *)cmd;
    for (mf_u32 i = 0u; i < (mf_u32)sizeof(*cmd); i++) cb[i] = 0u;

    if (!rs || !fs || !cfg || !ev) return MFIZ_ACT_NONE;
    if (mode != MFIZ_MODE_FIZ && mode != MFIZ_MODE_8KNOB && mode != MFIZ_MODE_AB_STOPS) {
        return MFIZ_ACT_NONE;
    }
    if (cfg->ch_filter != 0u && (mf_u32)(ev->ch + 1u) != (mf_u32)cfg->ch_filter) {
        return MFIZ_ACT_NONE;
    }

    if (ev->kind == MFIZ_EV_PITCH_BEND && cfg->use_pitchbend) {
        mfiz_focus_set_target(fs, ev->val14);
        cmd->mask |= MFIZ_ACT_FOCUS;
        return cmd->mask;
    }

    if (ev->kind == MFIZ_EV_NOTE_ON && ev->d1 == cfg->note_rec) {
        if (rs->last_rec_ms == 0u || now_ms < rs->last_rec_ms ||
            (now_ms - rs->last_rec_ms) >= MFIZ_REC_DEBOUNCE_MS) {
            rs->last_rec_ms = now_ms ? now_ms : 1u;
            cmd->mask |= MFIZ_ACT_REC_TOGGLE;
        }
        return cmd->mask;
    }

    if (ev->kind != MFIZ_EV_CC) return MFIZ_ACT_NONE;
    mf_u8 cc  = ev->d1;
    mf_u8 val = ev->d2;

    if (cc == cfg->cc_focus || (cfg->cc_focus < 32u && cc == (mf_u8)(cfg->cc_focus + 32u))) {
        mfiz_focus_set_target(fs, ev->val14);
        cmd->mask |= MFIZ_ACT_FOCUS;
        return cmd->mask;
    }

    if (cc == cfg->cc_iris) {
        mf_u8 det = (mf_u8)(val >> 2u);
        if (!rs->iris_seeded) {
            rs->iris_seeded = 1u;
            rs->iris_detent = det;
        } else if (det != rs->iris_detent) {
            mf_i32 diff = (mf_i32)det - (mf_i32)rs->iris_detent;
            rs->iris_detent = det;
            mf_u32 st = (diff < 0) ? (mf_u32)(-diff) : (mf_u32)diff;
            if (st > MFIZ_IRIS_MAX_STEPS) st = MFIZ_IRIS_MAX_STEPS;
            cmd->iris_dir   = (diff > 0) ? 0u : 1u;
            cmd->iris_steps = st;
            cmd->mask      |= MFIZ_ACT_IRIS;
        }
        return cmd->mask;
    }

    if (cc == cfg->cc_iso) {
        mf_u32 idx = mfiz_cc_to_iso_idx(val);
        if (!rs->iso_seeded || idx != (mf_u32)rs->iso_last_idx) {
            rs->iso_seeded   = 1u;
            rs->iso_last_idx = (mf_u8)idx;
            cmd->iso_idx     = idx;
            cmd->mask       |= MFIZ_ACT_ISO;
        }
        return cmd->mask;
    }

    if (cc == cfg->cc_rec_alt || (mode == MFIZ_MODE_8KNOB && cc == cfg->cc_rec)) {
        if (val >= 64u) {
            if (!rs->rec_cc_high) {
                rs->rec_cc_high = 1u;
                if (rs->last_rec_ms == 0u || now_ms < rs->last_rec_ms ||
                    (now_ms - rs->last_rec_ms) >= MFIZ_REC_DEBOUNCE_MS) {
                    rs->last_rec_ms = now_ms ? now_ms : 1u;
                    cmd->mask |= MFIZ_ACT_REC_TOGGLE;
                }
            }
        } else {
            rs->rec_cc_high = 0u;
        }
        return cmd->mask;
    }

    if (mode != MFIZ_MODE_8KNOB) return MFIZ_ACT_NONE;

    if (cc == cfg->cc_shutter) {
        mf_u8 det = (mf_u8)(val >> 2u);
        if (!rs->shutter_seeded) {
            rs->shutter_seeded = 1u;
            rs->shutter_detent = det;
        } else if (det != rs->shutter_detent) {
            mf_i32 diff = (mf_i32)det - (mf_i32)rs->shutter_detent;
            rs->shutter_detent = det;
            mf_u32 st = (diff < 0) ? (mf_u32)(-diff) : (mf_u32)diff;
            if (st > MFIZ_SHUTTER_MAX_STEPS) st = MFIZ_SHUTTER_MAX_STEPS;
            cmd->shutter_dir   = (diff > 0) ? 1u : 0u;
            cmd->shutter_steps = st;
            cmd->mask         |= MFIZ_ACT_SHUTTER;
        }
    } else if (cc == cfg->cc_wb) {
        mf_u32 k = mfiz_cc_to_wb_kelvin(val);
        if (!rs->wb_seeded || k != (mf_u32)rs->wb_last_kelvin) {
            rs->wb_seeded      = 1u;
            rs->wb_last_kelvin = (mf_u16)k;
            cmd->wb_kelvin     = k;
            cmd->mask         |= MFIZ_ACT_WB;
        }
    } else if (cc == cfg->cc_recipe) {
        mf_u32 r = mfiz_cc_to_recipe_idx(val);
        if (!rs->recipe_seeded || r != (mf_u32)rs->recipe_last) {
            rs->recipe_seeded = 1u;
            rs->recipe_last   = (mf_u8)r;
            cmd->recipe_idx   = r;
            cmd->mask        |= MFIZ_ACT_RECIPE;
        }
    } else if (cc == cfg->cc_scope) {
        mf_u32 s = mfiz_cc_to_scope_idx(val);
        if (!rs->scope_seeded || s != (mf_u32)rs->scope_last) {
            rs->scope_seeded = 1u;
            rs->scope_last   = (mf_u8)s;
            cmd->scope_idx   = s;
            cmd->mask       |= MFIZ_ACT_SCOPE;
        }
    }

    return cmd->mask;
}

/* =========================================================================
 * 6. Strict 0-NAND libInfraFsys.so Removable Drive Validators (0 NAND Risk!)
 * ========================================================================= */
static inline int mfiz_fsys_is_removable_dev(const char *dev) {
    if (!dev) return 0;
    /* Sony Ver. 2.01 libInfraFsys.so m_deviceFileInfo: /nondev/rm1..3 (a7C II SD = /nondev/rm2) */
    static const char p_rm[]  = "/nondev/rm";
    static const char p_mmc[] = "/dev/mmc";
    static const char p_msd[] = "/dev/mssdadp";
    int ok_rm = 1;
    for (mf_u32 i = 0u; i < 10u; i++) {
        if (dev[i] != p_rm[i]) { ok_rm = 0; break; }
    }
    if (ok_rm && (dev[10] >= '0' && dev[10] <= '3') && dev[11] == '\0') return 1;
    int ok_mmc = 1;
    for (mf_u32 i = 0u; i < 8u; i++) {
        if (dev[i] != p_mmc[i]) { ok_mmc = 0; break; }
    }
    if (ok_mmc && (dev[8] == 'a' || dev[8] == 'b' || dev[8] == 'c')) {
        if (dev[9] == '\0') return 1;
        if (dev[9] >= 'a' && dev[9] <= 'd' && dev[10] == '\0') return 1;
    }
    int ok_msd = 1;
    for (mf_u32 i = 0u; i < 12u; i++) {
        if (dev[i] != p_msd[i]) { ok_msd = 0; break; }
    }
    if (ok_msd && (dev[12] == '0' || dev[12] == '1') && dev[13] == '\0') return 1;
    return 0;
}

static inline char mfiz_fsys_validate_one(int raw_ch, mf_u32 mount_mask, int have_mask) {
    int ch = raw_ch;
    if (ch >= 'a' && ch <= 'z') ch -= ('a' - 'A');
    if (ch >= 'A' && ch <= 'Z') {
        if (!have_mask || (((mount_mask >> (mf_u32)(ch - 'A')) & 1u) != 0u)) return (char)ch;
    }
    return 0;
}

static inline char mfiz_fsys_probe_removable(int (*gdl)(const char *), mf_u32 mount_mask, int have_mask) {
    if (!gdl) return 0;
    /* Packed NUL-delimited device list (0 padded 64-bit slots, 100% Section 1B clean). */
    static const char devs_z[] =
        "/nondev/rm2\0/nondev/rm1\0/nondev/rm3\0/dev/ms\0"
        "/dev/mmcaa\0/dev/mmca\0/dev/mmcab\0/dev/mmcac\0/dev/mmcad\0"
        "/dev/mmcba\0/dev/mmcb\0/dev/mmcbb\0/dev/mmcbc\0/dev/mmcbd\0"
        "/dev/mmcca\0/dev/mmcc\0/dev/mssdadp0\0/dev/mssdadp1\0";
    const char *p = devs_z;
    while (*p != '\0') {
        char c = mfiz_fsys_validate_one(gdl(p), mount_mask, have_mask);
        if (c != 0) return c;
        while (*p != '\0') p++;
        p++;
    }
    return 0;
}

/* =========================================================================
 * 7. /proc/modules & /proc/asound/cards Parsers + OSAL Key Pulse Helper
 * ========================================================================= */
static inline int mfiz_proc_modules_has(const char *buf, mf_u32 len, const char *mod_name) {
    if (!buf || !mod_name || mod_name[0] == '\0') return 0;
    mf_u32 mlen = 0u;
    while (mod_name[mlen] != '\0') mlen++;
    mf_u32 pos = 0u;
    while (pos < len) {
        mf_u32 ls = pos;
        while (pos < len && buf[pos] != '\n') pos++;
        mf_u32 ll = pos - ls;
        if (ll > mlen && (buf[ls + mlen] == ' ' || buf[ls + mlen] == '\t')) {
            int eq = 1;
            for (mf_u32 i = 0u; i < mlen; i++) {
                char a = buf[ls + i];
                char b = mod_name[i];
                if (a == '-') a = '_';
                if (b == '-') b = '_';
                if (a != b) { eq = 0; break; }
            }
            if (eq) return 1;
        }
        if (pos < len && buf[pos] == '\n') pos++;
    }
    return 0;
}

static inline int mfiz_parse_asound_cards(const char *buf, mf_u32 len,
                                          mf_u32 *out_card, mf_u32 *out_is_usb, char out_name[20]) {
    if (out_card)   *out_card   = 0xFFFFFFFFu;
    if (out_is_usb) *out_is_usb = 0u;
    if (out_name)   out_name[0] = '\0';
    if (!buf || len == 0u) return 0;

    mf_u32 first_card = 0xFFFFFFFFu;
    char first_name[20];
    first_name[0] = '\0';
    mf_u32 pos = 0u;
    while (pos < len) {
        mf_u32 ls = pos;
        while (pos < len && buf[pos] != '\n') pos++;
        mf_u32 le = pos;
        if (pos < len && buf[pos] == '\n') pos++;

        mf_u32 p = ls;
        while (p < le && (buf[p] == ' ' || buf[p] == '\t')) p++;
        if (p >= le || buf[p] < '0' || buf[p] > '7') continue;
        mf_u32 cid = (mf_u32)(buf[p] - '0');
        p++;
        while (p < le && buf[p] == ' ') p++;
        if (p >= le || buf[p] != '[') continue;
        p++;

        char cname[20];
        mf_u32 cn = 0u;
        while (p < le && buf[p] != ']' && cn + 1u < 20u) {
            char ch = buf[p++];
            if (ch == ' ' && cn == 0u) continue;
            cname[cn++] = ch;
        }
        while (cn > 0u && cname[cn - 1u] == ' ') cn--;
        cname[cn] = '\0';

        int is_usb = 0;
        for (mf_u32 k = ls; k + 3u <= le; k++) {
            char c0 = mfiz_toupper(buf[k]);
            char c1 = mfiz_toupper(buf[k + 1u]);
            char c2 = mfiz_toupper(buf[k + 2u]);
            if ((c0 == 'U' && c1 == 'S' && c2 == 'B') ||
                (c0 == 'M' && c1 == 'I' && c2 == 'D')) {
                is_usb = 1;
                break;
            }
        }
        if (first_card == 0xFFFFFFFFu) {
            first_card = cid;
            for (mf_u32 i = 0u; i < 20u; i++) first_name[i] = cname[i];
        }
        if (is_usb) {
            if (out_card)   *out_card   = cid;
            if (out_is_usb) *out_is_usb = 1u;
            if (out_name)   for (mf_u32 i = 0u; i < 20u; i++) out_name[i] = cname[i];
            return 1;
        }
    }
    if (first_card != 0xFFFFFFFFu) {
        if (out_card) *out_card = first_card;
        if (out_name) for (mf_u32 i = 0u; i < 20u; i++) out_name[i] = first_name[i];
        return 1;
    }
    return 0;
}

typedef int (*mfiz_osal_valloc_t)(mf_u32 qid, void **out_msg, mf_u32 size, mf_u32 wait);
typedef int (*mfiz_osal_snd_t)(mf_u32 qid, void *msg);
typedef int (*mfiz_osal_free_t)(mf_u32 qid, void *msg);

static inline int mfiz_osal_send_key_pulse(mfiz_osal_valloc_t fn_alloc,
                                           mfiz_osal_snd_t fn_snd,
                                           mfiz_osal_free_t fn_free,
                                           mf_u32 keycode,
                                           mf_u32 pressed) {
    if (!fn_alloc || !fn_snd || !fn_free) return 0;
    void *msg = (void *)0;
    if (fn_alloc(MFIZ_OSAL_KEY_MBX, &msg, MFIZ_OSAL_KEY_MSG_SIZE, MFIZ_OSAL_KEY_WAIT) != 0 || !msg) {
        return 0;
    }
    volatile mf_u32 *mw = (volatile mf_u32 *)msg;
    for (mf_u32 k = 0u; k < 8u; k++) mw[k] = 0u;
    mw[0] = keycode;
    mw[2] = pressed ? 1u : 0u;
    if (fn_snd(MFIZ_OSAL_KEY_MBX, msg) != 0) {
        (void)fn_free(MFIZ_OSAL_KEY_MBX, msg);
        return 0;
    }
    return 1;
}

/* =========================================================================
 * 8. Pure-ASCII NATV Card / Strip / Pill Line Formatters (0 snprintf, 0 FP)
 * ========================================================================= */
static inline void mfiz_format_midi_path(char out[28], mf_u32 card_idx, mf_u32 dev_idx) {
    mf_u32 p = 0u;
    p = mfiz_app_str(out, p, 28u, "/dev/snd/midiC");
    p = mfiz_app_u32(out, p, 28u, card_idx & 7u);
    p = mfiz_app_str(out, p, 28u, "D");
    (void)mfiz_app_u32(out, p, 28u, dev_idx & 7u);
}

static inline void mfiz_format_last_ev_line(char out[44],
                                            mf_u32 msgs_rx,
                                            mf_u32 raw_status,
                                            mf_u32 d1,
                                            mf_u32 d2,
                                            mf_u32 val14) {
    mf_u32 p = 0u;
    if (msgs_rx == 0u || raw_status == 0u) {
        (void)mfiz_app_str(out, p, 44u, "TURN KNOB OR PAD (WAIT MIDI)");
        return;
    }
    mf_u32 hi = raw_status & 0xF0u;
    mf_u32 ch = (raw_status & 0x0Fu) + 1u;
    p = mfiz_app_str(out, p, 44u, "ST 0X");
    p = mfiz_app_hex2(out, p, 44u, raw_status);
    p = mfiz_app_str(out, p, 44u, " CH");
    p = mfiz_app_u32(out, p, 44u, ch);
    if (hi == 0xB0u) {
        p = mfiz_app_str(out, p, 44u, " CC");
        p = mfiz_app_u32(out, p, 44u, d1);
        p = mfiz_app_str(out, p, 44u, "=");
        p = mfiz_app_u32(out, p, 44u, d2);
    } else if (hi == 0xE0u) {
        p = mfiz_app_str(out, p, 44u, " PB=");
        p = mfiz_app_u32(out, p, 44u, val14);
    } else if (hi == 0x90u || hi == 0x80u) {
        p = mfiz_app_str(out, p, 44u, " N");
        p = mfiz_app_u32(out, p, 44u, d1);
        p = mfiz_app_str(out, p, 44u, " V");
        p = mfiz_app_u32(out, p, 44u, d2);
    } else {
        p = mfiz_app_str(out, p, 44u, " D=");
        p = mfiz_app_u32(out, p, 44u, d1);
    }
    (void)p;
}

static inline mf_u32 mfiz_val14_to_pct(mf_u32 val14) {
    if (val14 >= MFIZ_VAL14_MAX) return 100u;
    return (val14 * 100u) / MFIZ_VAL14_MAX;
}

#endif /* WAVE43_MIDI_FIZ_CORE_H */
