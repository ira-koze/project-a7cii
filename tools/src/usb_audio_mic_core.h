/*
 * usb_audio_mic_core.h -- Wave 39: USB-C UAC2 Digital Wireless Mic (`usb_audio_mic_c2_v1`)
 *                         Pure Freestanding Integer ALSA PCM ABI + UAC2 Frame Decoder +
 *                         Dual-Mono (-6 dB) Safety Track + Soft Peak Limiter + dBFS Meter
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, Linux 4.9.337-scel+ AArch64 Cortex-A53)
 *
 * Strictly freestanding integer C11:
 *   - 0 libc, 0 heap, 0 FP/SIMD, 0 ADRP, 0 ARMv8.1 LSE, 0 NAND, 0 NVRAM.
 *   - Every ALSA SNDRV_PCM_IOCTL_* constant & struct layout binary-verified against
 *     real Ver. 2.01 `/usr/kmod/snd-pcm.ko` (`4.9.337-scel+ SMP preempt mod_unload aarch64`).
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef WAVE39_USB_AUDIO_MIC_CORE_H
#define WAVE39_USB_AUDIO_MIC_CORE_H

#if (defined(_WIN32) || defined(__x86_64__)) && !defined(HOST_TEST)
#define HOST_TEST 1
#include "fsys_sd_common.h"
#undef HOST_TEST
#else
#include "fsys_sd_common.h"
#endif

#include "bt_audio_bridge_abi.h"

typedef unsigned char      um_u8;
typedef unsigned short     um_u16;
typedef short              um_i16;
typedef unsigned int       um_u32;
typedef int                um_i32;
#ifndef HOST_TEST
typedef unsigned long      um_u64;
typedef long               um_i64;
#else
typedef unsigned long long um_u64;
typedef long long          um_i64;
#endif

#define UMIC_MAGIC              0x43494D55u /* 'UMIC' */
#define UMIC_VERSION            1u
#define UMIC_NROWS              6u
#define UMIC_HUD_DATA_OFF       0x00000200u
#define UX_SRC_USBMIC           49u

/* Menu rows (exclusive dead-parent leaf 0x0269 @ 0x05AE9680 + orphan rows 5201..5206) */
#define UMIC_MODE_OFF           0u /* Row 0: Off (stops capture, drains worker, restores stock mic) */
#define UMIC_MODE_PROBE         1u /* Row 1: Probe USB-C Audio (100% RO non-invasive diagnostics)   */
#define UMIC_MODE_STEREO_48K    2u /* Row 2: USB Mic: 48kHz Stereo (0 dB -> BTAB 0x40146BF00)       */
#define UMIC_MODE_DUAL_SAFETY   3u /* Row 3: USB Mic: Dual-Mono Safety (-6dB) (L=0dB, R=-6dB)       */
#define UMIC_MODE_GAIN_6DB      4u /* Row 4: USB Mic Gain (+6 dB) (+6dB w/ integer soft limiter)    */
#define UMIC_MODE_TEST_METER    5u /* Row 5: USB Mic Test Meter (live UXMB dBFS + clip indicator)   */

/* Runtime link states */
#define UMIC_STATE_OFF          0u
#define UMIC_STATE_PROBING      1u
#define UMIC_STATE_WAITING_MIC  2u
#define UMIC_STATE_STREAMING    3u
#define UMIC_STATE_METERING     4u
#define UMIC_STATE_ERROR        5u

/* Diagnostic probe bitmask (stored in umic_data::probe_flags) */
#define UMIC_PF_KMOD_FILE       (1u << 0) /* /usr/kmod/snd-usb-audio.ko present */
#define UMIC_PF_KMOD_LOADED     (1u << 1) /* snd_usb_audio listed in /proc/modules */
#define UMIC_PF_XHCI_LOADED     (1u << 2) /* xhci_hcd listed in /proc/modules */
#define UMIC_PF_ASOUND_CARDS    (1u << 3) /* /proc/asound/cards readable */
#define UMIC_PF_USB_CARD_FOUND  (1u << 4) /* USB-Audio card discovered */
#define UMIC_PF_PCM_CAP_NODE    (1u << 5) /* /dev/snd/pcmC*D0c opened & PVERSION valid */
#define UMIC_PF_BTAB_READY      (1u << 6) /* av-cam.bin BTAB v1 mailbox verified */

/* Error codes */
#define UMIC_ERR_NONE           0u
#define UMIC_ERR_NO_DLSYM       1u
#define UMIC_ERR_PTHREAD        2u
#define UMIC_ERR_MMAP           3u
#define UMIC_ERR_KMOD_LOAD      4u
#define UMIC_ERR_NO_CARD        5u
#define UMIC_ERR_ALSA_OPEN      6u
#define UMIC_ERR_ALSA_HW        7u
#define UMIC_ERR_ALSA_SW        8u
#define UMIC_ERR_ALSA_PREPARE   9u
#define UMIC_ERR_ALSA_IO        10u
#define UMIC_ERR_BTAB_MISSING   11u

/* =========================================================================
 * Ver. 2.01 Binary-Verified Linux 4.9.337-scel+ AArch64 ALSA PCM IOCTL ABI
 * (100% verified against `/usr/kmod/snd-pcm.ko` disassembly & LP64 asound.h)
 * ========================================================================= */
#define UMIC_SNDRV_PCM_IOCTL_PVERSION     0x80044100UL
#define UMIC_SNDRV_PCM_IOCTL_INFO         0x81204101UL
#define UMIC_SNDRV_PCM_IOCTL_HW_REFINE    0xC2604110UL
#define UMIC_SNDRV_PCM_IOCTL_HW_PARAMS    0xC2604111UL
#define UMIC_SNDRV_PCM_IOCTL_HW_FREE      0x00004112UL
#define UMIC_SNDRV_PCM_IOCTL_SW_PARAMS    0xC0884113UL
#define UMIC_SNDRV_PCM_IOCTL_PREPARE      0x00004140UL
#define UMIC_SNDRV_PCM_IOCTL_START        0x00004142UL
#define UMIC_SNDRV_PCM_IOCTL_DROP         0x00004143UL
#define UMIC_SNDRV_PCM_IOCTL_READI_FRAMES 0x80184151UL

/* ALSA PCM access & format identifiers */
#define UMIC_PCM_ACCESS_RW_INTERLEAVED    3u
#define UMIC_PCM_FORMAT_S16_LE            2u
#define UMIC_PCM_FORMAT_S24_LE            6u
#define UMIC_PCM_FORMAT_S32_LE            10u
#define UMIC_PCM_FORMAT_S24_3LE           32u
#define UMIC_PCM_SUBFORMAT_STD            0u

/* ALSA hw_param indices */
#define UMIC_HW_PARAM_ACCESS              0u  /* mask 0 */
#define UMIC_HW_PARAM_FORMAT              1u  /* mask 1 */
#define UMIC_HW_PARAM_SUBFORMAT           2u  /* mask 2 */
#define UMIC_HW_PARAM_FIRST_MASK          0u
#define UMIC_HW_PARAM_LAST_MASK           2u
#define UMIC_HW_PARAM_FIRST_INTERVAL      8u
#define UMIC_HW_PARAM_SAMPLE_BITS         8u
#define UMIC_HW_PARAM_FRAME_BITS          9u
#define UMIC_HW_PARAM_CHANNELS            10u
#define UMIC_HW_PARAM_RATE                11u
#define UMIC_HW_PARAM_PERIOD_TIME         12u
#define UMIC_HW_PARAM_PERIOD_SIZE         13u
#define UMIC_HW_PARAM_PERIOD_BYTES        14u
#define UMIC_HW_PARAM_PERIODS             15u
#define UMIC_HW_PARAM_BUFFER_TIME         16u
#define UMIC_HW_PARAM_BUFFER_SIZE         17u
#define UMIC_HW_PARAM_BUFFER_BYTES        18u
#define UMIC_HW_PARAM_TICK_TIME           19u
#define UMIC_HW_PARAM_LAST_INTERVAL       19u

#define UMIC_PCM_TARGET_RATE              48000u
#define UMIC_PCM_ALT_RATE                 44100u
#define UMIC_PCM_PERIOD_FRAMES            256u
#define UMIC_PCM_MAX_PERIOD_FRAMES        512u
#define UMIC_PCM_BUFFER_PERIODS           8u

struct umic_snd_mask {
    um_u32 bits[8];
};
_Static_assert(sizeof(struct umic_snd_mask) == 32u, "snd_mask must be 32 B");

struct umic_snd_interval {
    um_u32 min;
    um_u32 max;
    um_u32 flags;
};
_Static_assert(sizeof(struct umic_snd_interval) == 12u, "snd_interval must be 12 B");

struct umic_snd_pcm_hw_params {
    um_u32                   flags;          /* +0x000 (0)   */
    struct umic_snd_mask     masks[3];       /* +0x004 (4)   */
    struct umic_snd_mask     mres[5];        /* +0x064 (100) */
    struct umic_snd_interval intervals[12];  /* +0x104 (260) */
    struct umic_snd_interval ires[9];        /* +0x194 (404) */
    um_u32                   rmask;          /* +0x200 (512) */
    um_u32                   cmask;          /* +0x204 (516) */
    um_u32                   info;           /* +0x208 (520) */
    um_u32                   msbits;         /* +0x20c (524) */
    um_u32                   rate_num;       /* +0x210 (528) */
    um_u32                   rate_den;       /* +0x214 (532) */
    um_u64                   fifo_size;      /* +0x218 (536) */
    um_u8                    reserved[64];   /* +0x220 (544..607) */
};
_Static_assert(sizeof(struct umic_snd_pcm_hw_params) == 608u, "snd_pcm_hw_params must be 608 B");
_Static_assert(__builtin_offsetof(struct umic_snd_pcm_hw_params, masks)     == 4u,   "hw_params.masks");
_Static_assert(__builtin_offsetof(struct umic_snd_pcm_hw_params, intervals) == 260u, "hw_params.intervals");
_Static_assert(__builtin_offsetof(struct umic_snd_pcm_hw_params, rmask)     == 512u, "hw_params.rmask");
_Static_assert(__builtin_offsetof(struct umic_snd_pcm_hw_params, rate_num)  == 528u, "hw_params.rate_num");
_Static_assert(__builtin_offsetof(struct umic_snd_pcm_hw_params, fifo_size) == 536u, "hw_params.fifo_size");

struct umic_snd_pcm_sw_params {
    um_i32 tstamp_mode;       /* +0x00 (0)   */
    um_u32 period_step;       /* +0x04 (4)   */
    um_u32 sleep_min;         /* +0x08 (8)   */
    um_u32 pad0;              /* +0x0c (12)  */
    um_u64 avail_min;         /* +0x10 (16)  */
    um_u64 xfer_align;        /* +0x18 (24)  */
    um_u64 start_threshold;   /* +0x20 (32)  */
    um_u64 stop_threshold;    /* +0x28 (40)  */
    um_u64 silence_threshold; /* +0x30 (48)  */
    um_u64 silence_size;      /* +0x38 (56)  */
    um_u64 boundary;          /* +0x40 (64)  */
    um_u32 proto;             /* +0x48 (72)  */
    um_u32 tstamp_type;       /* +0x4c (76)  */
    um_u8  reserved[56];      /* +0x50 (80..135) */
};
_Static_assert(sizeof(struct umic_snd_pcm_sw_params) == 136u, "snd_pcm_sw_params must be 136 B");
_Static_assert(__builtin_offsetof(struct umic_snd_pcm_sw_params, avail_min)       == 16u, "sw_params.avail_min");
_Static_assert(__builtin_offsetof(struct umic_snd_pcm_sw_params, start_threshold) == 32u, "sw_params.start_threshold");
_Static_assert(__builtin_offsetof(struct umic_snd_pcm_sw_params, boundary)        == 64u, "sw_params.boundary");

struct umic_snd_xferi {
    um_i64 result; /* +0x00: frames transferred (out) */
    void  *buf;    /* +0x08: interleaved PCM buffer */
    um_u64 frames; /* +0x10: frames requested */
};
_Static_assert(sizeof(struct umic_snd_xferi) == 24u, "snd_xferi must be 24 B");

/* Lock-free peer HUD telemetry struct exposed by usb_audio_mic_c2_v1 at H.data + 0x0200 */
struct umic_hud_telemetry {
    um_u32 magic;          /* +0x00: UMIC_MAGIC ('UMIC') */
    um_u32 version;        /* +0x04: UMIC_VERSION (1) */
    um_u32 state;          /* +0x08: UMIC_STATE_* */
    um_u32 mode;           /* +0x0c: UMIC_MODE_* (0..5) */
    um_u32 card_idx;       /* +0x10: 0..7 or 0xFFFFFFFF if none */
    um_u32 sample_rate;    /* +0x14: negotiated Hz (48000 / 44100) */
    um_u32 channels;       /* +0x18: negotiated channels (1 or 2) */
    um_u32 alsa_fmt;       /* +0x1c: UMIC_PCM_FORMAT_* */
    um_u32 peak_l_q15;     /* +0x20: 0..32767 */
    um_u32 peak_r_q15;     /* +0x24: 0..32767 */
    um_u32 peak_dbfs_abs;  /* +0x28: 0..96 (-0..-96 dBFS) */
    um_u32 flags;          /* +0x2c: bit0=connected, bit1=clip, bit2=safety_6db, bit3=gain_6db, bit4=btab_live */
    um_u32 slots_pushed;   /* +0x30: 0x1800-B 48kHz slots pushed to BTAB */
    um_u32 xrun_count;     /* +0x34: ALSA EPIPE recoveries */
    um_u32 seq;            /* +0x38: monotonic update sequence */
    um_u32 reserved;       /* +0x3c */
};
_Static_assert(sizeof(struct umic_hud_telemetry) == 64u, "umic_hud_telemetry must be 64 B");

#define UMIC_HUD_F_CONNECTED    (1u << 0)
#define UMIC_HUD_F_CLIPPING     (1u << 1)
#define UMIC_HUD_F_SAFETY_6DB   (1u << 2)
#define UMIC_HUD_F_GAIN_6DB     (1u << 3)
#define UMIC_HUD_F_BTAB_LIVE    (1u << 4)

/* =========================================================================
 * Pure-Integer Helpers (0 libc, 0 FP/SIMD)
 * ========================================================================= */
static inline void umic_zero(void *p, um_u32 n) {
    um_u8 *b = (um_u8 *)p;
    for (um_u32 i = 0u; i < n; i++) b[i] = 0u;
}

static inline void umic_copy(void *dst, const void *src, um_u32 n) {
    um_u8 *d = (um_u8 *)dst;
    const um_u8 *s = (const um_u8 *)src;
    for (um_u32 i = 0u; i < n; i++) d[i] = s[i];
}

static inline um_u32 umic_app_ch(char *dst, um_u32 pos, um_u32 cap, char c) {
    if (cap == 0u) return 0u;
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos] = '\0';
    } else {
        dst[cap - 1u] = '\0';
    }
    return pos;
}

static inline um_u32 umic_app_str(char *dst, um_u32 pos, um_u32 cap, const char *s) {
    if (!s || cap == 0u) return pos;
    while (*s != '\0' && pos + 1u < cap) {
        dst[pos++] = *s++;
    }
    dst[(pos < cap) ? pos : (cap - 1u)] = '\0';
    return pos;
}

static inline um_u32 umic_app_u32(char *dst, um_u32 pos, um_u32 cap, um_u32 v) {
    char tmp[12];
    um_u32 n = 0u;
    do {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v != 0u && n < 12u);
    while (n > 0u) pos = umic_app_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static inline int umic_contains_ci(const char *hay, um_u32 hay_len, const char *needle) {
    if (!hay || !needle || needle[0] == '\0') return 0;
    um_u32 nlen = 0u;
    while (needle[nlen] != '\0') nlen++;
    if (nlen > hay_len) return 0;
    for (um_u32 i = 0u; i + nlen <= hay_len; i++) {
        um_u32 ok = 1u;
        for (um_u32 j = 0u; j < nlen; j++) {
            char a = hay[i + j];
            char b = needle[j];
            if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
            if (a != b) { ok = 0u; break; }
        }
        if (ok) return 1;
    }
    return 0;
}

static inline int umic_proc_modules_has(const char *buf, um_u32 len, const char *mod_name) {
    if (!buf || !mod_name || mod_name[0] == '\0') return 0;
    um_u32 mlen = 0u;
    while (mod_name[mlen] != '\0') mlen++;
    um_u32 i = 0u;
    while (i < len) {
        if (i + mlen < len) {
            um_u32 match = 1u;
            for (um_u32 j = 0u; j < mlen; j++) {
                char a = buf[i + j];
                char b = mod_name[j];
                if (a == '-') a = '_';
                if (b == '-') b = '_';
                if (a != b) { match = 0u; break; }
            }
            if (match && (buf[i + mlen] == ' ' || buf[i + mlen] == '\t')) {
                return 1;
            }
        }
        while (i < len && buf[i] != '\n') i++;
        if (i < len) i++;
    }
    return 0;
}

static inline um_u32 umic_parse_asound_cards(const char *buf, um_u32 len,
                                             um_u32 *out_best_card, um_u32 *out_is_usb,
                                             char out_name[20]) {
    if (out_best_card) *out_best_card = 0xFFFFFFFFu;
    if (out_is_usb)    *out_is_usb    = 0u;
    if (out_name)      out_name[0]    = '\0';
    if (!buf || len == 0u) return 0u;

    um_u32 count = 0u;
    um_u32 fallback_card = 0xFFFFFFFFu;
    char   fallback_name[20];
    fallback_name[0] = '\0';

    um_u32 i = 0u;
    while (i < len) {
        um_u32 line_start = i;
        while (i < len && buf[i] != '\n') i++;
        um_u32 line_end = i;
        if (i < len) i++;

        um_u32 p = line_start;
        while (p < line_end && (buf[p] == ' ' || buf[p] == '\t')) p++;
        if (p >= line_end || buf[p] < '0' || buf[p] > '9') continue;

        um_u32 card_id = 0u;
        while (p < line_end && buf[p] >= '0' && buf[p] <= '9') {
            card_id = card_id * 10u + (um_u32)(buf[p] - '0');
            p++;
        }
        if (card_id > 7u) continue;
        while (p < line_end && (buf[p] == ' ' || buf[p] == '\t')) p++;
        if (p >= line_end || buf[p] != '[') continue;
        p++;

        char short_nm[20];
        um_u32 sn = 0u;
        while (p < line_end && buf[p] != ']') {
            if (sn + 1u < 20u && (buf[p] != ' ' || sn > 0u)) {
                short_nm[sn++] = buf[p];
            }
            p++;
        }
        while (sn > 0u && short_nm[sn - 1u] == ' ') sn--;
        short_nm[sn] = '\0';
        if (p >= line_end || buf[p] != ']') continue;
        p++;
        if (p + 1u >= line_end || buf[p] != ':') continue;
        p++;
        while (p < line_end && buf[p] == ' ') p++;

        const char *rest = buf + p;
        um_u32 rest_len  = line_end - p;
        int is_dummy = umic_contains_ci(rest, rest_len, "dummy") ||
                       umic_contains_ci(rest, rest_len, "loopback");
        int is_usb   = umic_contains_ci(rest, rest_len, "usb-audio") ||
                       umic_contains_ci(rest, rest_len, "usb audio") ||
                       umic_contains_ci(rest, rest_len, "dji") ||
                       umic_contains_ci(rest, rest_len, "rode") ||
                       umic_contains_ci(rest, rest_len, "zoom") ||
                       umic_contains_ci(rest, rest_len, "shure") ||
                       umic_contains_ci(rest, rest_len, "uac");
        count++;

        if (is_usb && out_is_usb && *out_is_usb == 0u) {
            if (out_best_card) *out_best_card = card_id;
            *out_is_usb = 1u;
            if (out_name) umic_copy(out_name, short_nm, sn + 1u);
        } else if (!is_dummy && fallback_card == 0xFFFFFFFFu) {
            fallback_card = card_id;
            umic_copy(fallback_name, short_nm, sn + 1u);
        }
    }

    if (out_best_card && *out_best_card == 0xFFFFFFFFu && fallback_card != 0xFFFFFFFFu) {
        *out_best_card = fallback_card;
        if (out_name) {
            um_u32 k = 0u;
            while (fallback_name[k] != '\0' && k < 19u) { out_name[k] = fallback_name[k]; k++; }
            out_name[k] = '\0';
        }
    }
    return count;
}

static inline void umic_hw_params_init_any(struct umic_snd_pcm_hw_params *p) {
    umic_zero(p, (um_u32)sizeof(*p));
    for (um_u32 m = 0u; m < 3u; m++) {
        for (um_u32 w = 0u; w < 8u; w++) p->masks[m].bits[w] = 0xFFFFFFFFu;
    }
    for (um_u32 k = 0u; k < 12u; k++) {
        p->intervals[k].min   = 0u;
        p->intervals[k].max   = 0xFFFFFFFFu;
        p->intervals[k].flags = 0u;
    }
    p->rmask = 0xFFFFFFFFu;
    p->cmask = 0u;
    p->info  = 0xFFFFFFFFu;
}

static inline void umic_hw_params_set_mask(struct umic_snd_pcm_hw_params *p,
                                           um_u32 param, um_u32 val) {
    if (param > UMIC_HW_PARAM_LAST_MASK || val >= 256u) return;
    struct umic_snd_mask *m = &p->masks[param];
    for (um_u32 w = 0u; w < 8u; w++) m->bits[w] = 0u;
    m->bits[val >> 5u] = (1u << (val & 31u));
}

static inline void umic_hw_params_set_interval(struct umic_snd_pcm_hw_params *p,
                                               um_u32 param, um_u32 lo, um_u32 hi) {
    if (param < UMIC_HW_PARAM_FIRST_INTERVAL || param > UMIC_HW_PARAM_LAST_INTERVAL) return;
    struct umic_snd_interval *iv = &p->intervals[param - UMIC_HW_PARAM_FIRST_INTERVAL];
    iv->min   = lo;
    iv->max   = hi;
    iv->flags = (lo == hi) ? 4u : 0u;
}

static inline um_u32 umic_hw_params_get_min(const struct umic_snd_pcm_hw_params *p, um_u32 param) {
    if (param < UMIC_HW_PARAM_FIRST_INTERVAL || param > UMIC_HW_PARAM_LAST_INTERVAL) return 0u;
    return p->intervals[param - UMIC_HW_PARAM_FIRST_INTERVAL].min;
}

static inline void umic_hw_params_configure(struct umic_snd_pcm_hw_params *p,
                                            um_u32 alsa_fmt, um_u32 channels,
                                            um_u32 rate_hz, um_u32 period_frames) {
    umic_hw_params_init_any(p);
    umic_hw_params_set_mask(p, UMIC_HW_PARAM_ACCESS, UMIC_PCM_ACCESS_RW_INTERLEAVED);
    umic_hw_params_set_mask(p, UMIC_HW_PARAM_FORMAT, alsa_fmt);
    umic_hw_params_set_mask(p, UMIC_HW_PARAM_SUBFORMAT, UMIC_PCM_SUBFORMAT_STD);
    umic_hw_params_set_interval(p, UMIC_HW_PARAM_CHANNELS, channels, channels);
    umic_hw_params_set_interval(p, UMIC_HW_PARAM_RATE, rate_hz, rate_hz);
    umic_hw_params_set_interval(p, UMIC_HW_PARAM_PERIOD_SIZE, period_frames, period_frames * 2u);
    umic_hw_params_set_interval(p, UMIC_HW_PARAM_PERIODS, 4u, 16u);
}

static inline void umic_sw_params_configure(struct umic_snd_pcm_sw_params *sw,
                                            um_u32 period_frames, um_u32 buffer_frames) {
    umic_zero(sw, (um_u32)sizeof(*sw));
    sw->tstamp_mode       = 0;
    sw->period_step       = 1u;
    sw->sleep_min         = 0u;
    sw->avail_min         = (um_u64)period_frames;
    sw->xfer_align        = 1u;
    sw->start_threshold   = (um_u64)period_frames;
    sw->stop_threshold    = (um_u64)((buffer_frames >= period_frames * 2u) ? buffer_frames : (period_frames * 4u));
    sw->silence_threshold = 0ULL;
    sw->silence_size      = 0ULL;
    sw->boundary          = 0x40000000ULL;
}

static inline um_u32 umic_format_bytes_per_sample(um_u32 alsa_fmt) {
    if (alsa_fmt == UMIC_PCM_FORMAT_S16_LE)  return 2u;
    if (alsa_fmt == UMIC_PCM_FORMAT_S24_3LE) return 3u;
    if (alsa_fmt == UMIC_PCM_FORMAT_S24_LE || alsa_fmt == UMIC_PCM_FORMAT_S32_LE) return 4u;
    return 0u;
}

/*
 * Pure-integer soft peak limiter:
 *   - Bit-exact passthrough for |x| <= 28672 (-1.16 dBFS)
 *   - Smooth rational saturation knee above 28672 asymptoting cleanly to +-32767
 */
static inline um_i16 umic_soft_limit_s16(um_i32 x) {
    um_i32 neg = (x < 0) ? 1 : 0;
    um_u32 ax;
    if (neg) {
        ax = (x == (-2147483647 - 1)) ? 2147483648u : (um_u32)(-x);
    } else {
        ax = (um_u32)x;
    }
    if (ax <= 28672u) {
        return (um_i16)x;
    }
    um_u32 over = ax - 28672u;
    if (over > 524288u) over = 524288u;
    um_u32 comp = (over * 4095u) / (over + 4095u);
    um_u32 mag  = 28672u + comp;
    if (mag > 32767u) mag = 32767u;
    return neg ? (um_i16)(-(um_i32)mag) : (um_i16)mag;
}

#define UMIC_METER_HEADROOM_6DB 90u /* Exact -6 dBFS mark on -60..0 dBFS meter bar */

static inline um_u32 umic_dbfs_to_meter(um_u32 dbfs_abs) {
    if (dbfs_abs >= 60u) return 0u;
    return ((60u - dbfs_abs) * 100u) / 60u;
}

static inline um_u32 umic_peak_to_dbfs_abs(um_u32 peak_q15) {
    if (peak_q15 == 0u) return 96u;
    if (peak_q15 >= 32767u) return 0u;
    um_u32 b = 0u;
    um_u32 tmp = peak_q15;
    while (tmp > 1u) {
        tmp >>= 1u;
        b++;
    }
    um_u32 frac_q8 = (b >= 8u)
        ? ((peak_q15 >> (b - 8u)) - 256u)
        : ((peak_q15 << (8u - b)) - 256u);
    um_u32 log2_q8 = (b << 8u) + frac_q8 + ((frac_q8 * (256u - frac_q8)) / 768u);
    if (log2_q8 >= 3840u) return 0u;
    um_u32 octaves_below_q8 = 3840u - log2_q8;
    um_u32 db = (octaves_below_q8 * 1541u + 32768u) >> 16u;
    if (db > 96u) db = 96u;
    return db;
}

static inline um_i32 umic_read_sample_s16_range(const um_u8 *p, um_u32 alsa_fmt) {
    if (alsa_fmt == UMIC_PCM_FORMAT_S16_LE) {
        um_u16 u = (um_u16)p[0] | ((um_u16)p[1] << 8u);
        return (um_i32)(um_i16)u;
    }
    if (alsa_fmt == UMIC_PCM_FORMAT_S24_3LE || alsa_fmt == UMIC_PCM_FORMAT_S24_LE) {
        um_u32 u = (um_u32)p[0] | ((um_u32)p[1] << 8u) | ((um_u32)p[2] << 16u);
        if (u & 0x800000u) u |= 0xFF000000u;
        um_i32 s24 = (um_i32)u;
        return (s24 >= 0) ? ((s24 + 128) >> 8) : (-(((-s24) + 128) >> 8));
    }
    if (alsa_fmt == UMIC_PCM_FORMAT_S32_LE) {
        um_u32 u = (um_u32)p[0] | ((um_u32)p[1] << 8u) | ((um_u32)p[2] << 16u) | ((um_u32)p[3] << 24u);
        um_i32 s32 = (um_i32)u;
        if (s32 == (-2147483647 - 1)) return -32768;
        return (s32 >= 0) ? ((s32 + 32768) >> 16) : (-(((-s32) + 32768) >> 16));
    }
    return 0;
}

struct umic_dsp_stats {
    um_u32 peak_l;
    um_u32 peak_r;
    um_u32 clip_samples;
};

static inline um_u32 umic_decode_and_process_frames(const um_u8 *in_raw,
                                                    um_u32 nframes,
                                                    um_u32 alsa_fmt,
                                                    um_u32 in_channels,
                                                    um_u32 mode,
                                                    um_i16 *out_stereo,
                                                    struct umic_dsp_stats *st) {
    um_u32 bps = umic_format_bytes_per_sample(alsa_fmt);
    if (!in_raw || !out_stereo || bps == 0u || (in_channels != 1u && in_channels != 2u)) return 0u;
    um_u32 stride = bps * in_channels;
    um_u32 pk_l = 0u, pk_r = 0u, clips = 0u;

    for (um_u32 f = 0u; f < nframes; f++) {
        const um_u8 *fp = in_raw + f * stride;
        um_i32 sl = umic_read_sample_s16_range(fp, alsa_fmt);
        um_i32 sr = (in_channels == 2u) ? umic_read_sample_s16_range(fp + bps, alsa_fmt) : sl;

        um_i32 ol = sl;
        um_i32 or_ = sr;

        if (mode == UMIC_MODE_DUAL_SAFETY) {
            um_i32 mono = (in_channels == 2u) ? ((sl + sr) >> 1) : sl;
            ol  = mono;
            or_ = (mono >= 0) ? ((mono + 1) >> 1) : (-(((-mono) + 1) >> 1));
        } else if (mode == UMIC_MODE_GAIN_6DB) {
            ol  = sl * 2;
            or_ = sr * 2;
        }

        um_u32 raw_al = (ol  < 0) ? (um_u32)(-ol)  : (um_u32)ol;
        um_u32 raw_ar = (or_ < 0) ? (um_u32)(-or_) : (um_u32)or_;
        if (raw_al >= 32400u || raw_ar >= 32400u) clips++;

        um_i16 fl = (mode == UMIC_MODE_TEST_METER)
            ? (um_i16)((ol > 32767) ? 32767 : ((ol < -32768) ? -32768 : ol))
            : umic_soft_limit_s16(ol);
        um_i16 fr = (mode == UMIC_MODE_TEST_METER)
            ? (um_i16)((or_ > 32767) ? 32767 : ((or_ < -32768) ? -32768 : or_))
            : umic_soft_limit_s16(or_);
        out_stereo[f * 2u + 0u] = fl;
        out_stereo[f * 2u + 1u] = fr;

        um_u32 al = (fl < 0) ? (um_u32)(-(um_i32)fl) : (um_u32)fl;
        um_u32 ar = (fr < 0) ? (um_u32)(-(um_i32)fr) : (um_u32)fr;
        if (al > pk_l) pk_l = al;
        if (ar > pk_r) pk_r = ar;
    }

    if (st) {
        st->peak_l       = pk_l;
        st->peak_r       = pk_r;
        st->clip_samples = clips;
    }
    return nframes;
}

struct umic_resamp_44_48 {
    um_u32 phase_q16;
    um_i16 prev_l;
    um_i16 prev_r;
};

static inline um_u32 umic_resample_44k_to_48k(struct umic_resamp_44_48 *rs,
                                              const um_i16 *in_st, um_u32 in_frames,
                                              um_i16 *out_st, um_u32 out_cap) {
    if (!rs || !in_st || !out_st || in_frames == 0u || out_cap == 0u) return 0u;
    const um_u32 step_q16 = 60211u;
    um_u32 out_n = 0u;
    um_u32 ph = rs->phase_q16;
    while (out_n < out_cap) {
        um_u32 idx = ph >> 16u;
        if (idx >= in_frames) break;
        um_u32 frac = ph & 0xFFFFu;
        um_i32 l0 = (idx == 0u) ? (um_i32)rs->prev_l : (um_i32)in_st[(idx - 1u) * 2u + 0u];
        um_i32 r0 = (idx == 0u) ? (um_i32)rs->prev_r : (um_i32)in_st[(idx - 1u) * 2u + 1u];
        um_i32 l1 = (um_i32)in_st[idx * 2u + 0u];
        um_i32 r1 = (um_i32)in_st[idx * 2u + 1u];
        um_i32 ol = l0 + (((l1 - l0) * (um_i32)frac) >> 16);
        um_i32 or_ = r0 + (((r1 - r0) * (um_i32)frac) >> 16);
        out_st[out_n * 2u + 0u] = (um_i16)ol;
        out_st[out_n * 2u + 1u] = (um_i16)or_;
        out_n++;
        ph += step_q16;
    }
    rs->prev_l    = in_st[(in_frames - 1u) * 2u + 0u];
    rs->prev_r    = in_st[(in_frames - 1u) * 2u + 1u];
    rs->phase_q16 = ph - (in_frames << 16u);
    return out_n;
}

struct umic_btab_feeder {
    um_i16 accum[BTAB_SLOT_FRAMES * 2u]; /* 6,144 B = 0x1800 B */
    um_u32 fill_frames;
    um_u32 slots_pushed;
    um_u32 avcam_wp;
    um_u32 primed_slots;
};

static inline um_u32 umic_btab_push_frames(struct umic_btab_feeder *fd,
                                           volatile struct btab_mailbox *mbox,
                                           volatile um_u8 *ring_va,
                                           const um_i16 *stereo_48k,
                                           um_u32 nframes,
                                           um_u64 now_cntvct,
                                           um_u32 ap_flags) {
    if (!fd || !stereo_48k || nframes == 0u) return 0u;
    um_u32 pushed_now = 0u;
    um_u32 off = 0u;
    while (off < nframes) {
        um_u32 space = BTAB_SLOT_FRAMES - fd->fill_frames;
        um_u32 take  = nframes - off;
        if (take > space) take = space;
        umic_copy(&fd->accum[fd->fill_frames * 2u], &stereo_48k[off * 2u], take * 4u);
        fd->fill_frames += take;
        off             += take;

        if (fd->fill_frames == BTAB_SLOT_FRAMES) {
            if (mbox && ring_va) {
                um_u32 rp   = __atomic_load_n(&mbox->bt_rp, __ATOMIC_ACQUIRE);
                um_u32 used = fd->avcam_wp - rp;
                if (used >= BTAB_RING_BYTES - BTAB_SLOT_BYTES) {
                    fd->avcam_wp = rp + (BTAB_SLOT_BYTES * 2u);
                }
                um_u32 ring_off = fd->avcam_wp % BTAB_RING_BYTES;
                const um_u8 *src = (const um_u8 *)fd->accum;
                for (um_u32 b = 0u; b < BTAB_SLOT_BYTES; b++) {
                    ring_va[(ring_off + b) % BTAB_RING_BYTES] = src[b];
                }
                fd->avcam_wp += BTAB_SLOT_BYTES;
                __atomic_store_n(&mbox->bt_wp,            fd->avcam_wp,     __ATOMIC_RELEASE);
                __atomic_store_n(&mbox->bt_heartbeat_cnt, now_cntvct,       __ATOMIC_RELEASE);
                __atomic_store_n(&mbox->gain_q8,          BTAB_GAIN_0DB_Q8, __ATOMIC_RELEASE);
                __atomic_store_n(&mbox->ap_flags,         ap_flags | BTAB_APF_CONNECTED, __ATOMIC_RELEASE);
                if (fd->primed_slots < 2u) {
                    fd->primed_slots++;
                }
                if (fd->primed_slots >= 2u) {
                    __atomic_store_n(&mbox->bt_enable, 1u, __ATOMIC_RELEASE);
                }
            }
            fd->fill_frames = 0u;
            fd->slots_pushed++;
            pushed_now++;
        }
    }
    return pushed_now;
}

static inline void umic_format_meter_toast(char *out, um_u32 cap,
                                           um_u32 peak_l, um_u32 peak_r,
                                           um_u32 is_clip, um_u32 safety_mode) {
    um_u32 dbl = umic_peak_to_dbfs_abs(peak_l);
    um_u32 dbr = umic_peak_to_dbfs_abs(peak_r);
    um_u32 pos = 0u;
    pos = umic_app_str(out, pos, cap, "USB MIC L-");
    pos = umic_app_u32(out, pos, cap, dbl);
    pos = umic_app_str(out, pos, cap, " R-");
    pos = umic_app_u32(out, pos, cap, dbr);
    pos = umic_app_str(out, pos, cap, " dBFS");
    if (is_clip) {
        pos = umic_app_str(out, pos, cap, " CLIP!");
    } else if (safety_mode) {
        pos = umic_app_str(out, pos, cap, " SAFE-6");
    }
    (void)pos;
}

#endif /* WAVE39_USB_AUDIO_MIC_CORE_H */
