/*
 * freed_vp_core.h — Wave 43 Track 3: Native FreeD D1 60 Hz Virtual Production Camera Tracker
 *                   + SMPTE RIS camdkit Live Lens Metadata Pure-Integer Core
 *                   (`freed_vp_c2_v1`, Tab 0 G04 #16 Cinema Lab: Frontier)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Strictly freestanding C11:
 *   - 100% pure integer math (0 FP/SIMD instructions or registers)
 *   - 0 libc, 0 dynamic heap, 0 ADRP, 0 ARMv8.1 LSE
 *   - 0 NVRAM, 0 NAND, 0 /tmp/, 0 paid Sony licenses, 0 PII / camera serials
 *   - Shared verbatim between Ver. 2.01 PIC block and Host/Ubuntu/QEMU AArch64 unit tests!
 */
#ifndef WAVE43_FREED_VP_CORE_H
#define WAVE43_FREED_VP_CORE_H

#if (defined(_WIN32) || defined(__x86_64__)) && !defined(HOST_TEST)
#define HOST_TEST 1
#include "fsys_sd_common.h"
#undef HOST_TEST
#else
#include "fsys_sd_common.h"
#endif

#include "natv_card_bus.h"

typedef __UINT8_TYPE__   fvp_u8;
typedef __UINT16_TYPE__  fvp_u16;
typedef __INT16_TYPE__   fvp_i16;
typedef __UINT32_TYPE__  fvp_u32;
typedef __INT32_TYPE__   fvp_i32;
#ifndef HOST_TEST
typedef unsigned long      fvp_u64;
typedef long               fvp_i64;
#else
typedef unsigned long long fvp_u64;
typedef long long          fvp_i64;
#endif

/* Module Identity & NATV/UX Bus Source IDs */
#define FVP_MAGIC                 0x50565246u /* 'FRVP' */
#define FVP_VERSION               1u
#define FVP_NROWS                 6u
#define FVP_HUD_DATA_OFF          0x0200u

#ifndef NATV_SRC_FREED_VP
#define NATV_SRC_FREED_VP         58u
#endif
#ifndef UX_SRC_FREED_VP
#define UX_SRC_FREED_VP           58u
#endif

/* Peer Vintage Lens Bank ('VLNS') Wave 40 verified donor leaf VA (0x0440 @ 0x05A87150) */
#define FVP_VLENS_LEAF_VA         0x05A87150ULL
#define FVP_VLENS_MAGIC           0x534E4C56u /* 'VLNS' */
#define FVP_VLENS_HUD_OFF         0x0200u

/* Menu Radio-List Modes (6 clean rows on donor leaf 0x03F9, orphan rows 0x05F7 r[33..38]) */
#define FVP_MODE_OFF              0u /* Stop UDP/worker, flush pending log, clear NATV */
#define FVP_MODE_FREED_LAN        1u /* 60 Hz FreeD D1 UDP stream to RFC1918 LAN target */
#define FVP_MODE_FREED_AND_LOG    2u /* Simultaneous 60 Hz FreeD D1 UDP + REC camdkit JSON */
#define FVP_MODE_CAMDKIT_ONLY     3u /* Offline REC camdkit JSON sidecar (0 Wi-Fi/UDP) */
#define FVP_MODE_TARE_ORIGIN      4u /* 1-tap Zero/Tare current P/Y/R origin */
#define FVP_MODE_TELEMETRY_RO     5u /* 100% read-only NATV live VP telemetry card */

/* FreeD D1 Standard Wire Protocol Constants (BBC / Unreal Engine 5 LiveLink) */
#define FVP_FREED_TYPE_D1         0xD1u
#define FVP_FREED_PKT_LEN         29u
#define FVP_FREED_CKSUM_BASE      0x40u
#define FVP_FREED_DEFAULT_PORT    40000u
#define FVP_FREED_MIN_PORT        1024u
#define FVP_FREED_DEFAULT_HZ      60u
#define FVP_FREED_MIN_HZ          10u
#define FVP_FREED_MAX_HZ          60u
#define FVP_FREED_ANGLE_SCALE     32768LL  /* 1/32768 deg per LSB (s24 BE) */
#define FVP_FREED_POS_SCALE       64LL     /* 1/64 mm per LSB (s24 BE) */
#define FVP_S24_MIN               (-8388608)
#define FVP_S24_MAX               8388607
#define FVP_U24_MAX               16777215u
#define FVP_DIST_INF_MM           0x7FFFFFFFu

/* Focus Encoding Modes for FreeD D1 bytes [23..25] */
#define FVP_FOCUS_UNIT_MM         0u /* Focus distance in mm (INF -> 0xFFFFFF) */
#define FVP_FOCUS_UNIT_ENC        1u /* Raw E-mount focus encoder ticks */

/* Lens Source Identifiers */
#define FVP_LENS_SRC_NONE         0u
#define FVP_LENS_SRC_EMOUNT       1u
#define FVP_LENS_SRC_VINTAGE      2u

/* Config & Sidecar Limits */
#define FVP_CFG_MAX_BYTES         2048u
#define FVP_LOG_RING_CAP          1536u /* 1536 * 36 B = 55,296 B inside 64 KB lazy scratch */
#define FVP_CLIP_STEM_CAP         24u
#define FVP_LENS_NAME_CAP         16u

/* Error Codes */
#define FVP_ERR_OK                0u
#define FVP_ERR_NO_DLSYM          1u
#define FVP_ERR_PTHREAD           2u
#define FVP_ERR_MMAP              3u
#define FVP_ERR_PUBLIC_IP         4u /* Fail-closed: FREED.CFG destination is non-LAN/public IP! */
#define FVP_ERR_UDP_SOCK          5u
#define FVP_ERR_UDP_SEND          6u
#define FVP_ERR_NO_SD             7u /* Fail-closed: no removable SD mounted (0 NAND!) */
#define FVP_ERR_SD_IO             8u

/* Runtime Configuration (defaults + optional /PRIVATE/CINEMALAB/FREED.CFG override) */
struct fvp_config {
    fvp_u32 dst_ip_be32;    /* Network-order IPv4 (0 = auto LAN /24 broadcast from Wi-Fi IP) */
    fvp_u16 dst_port;       /* UDP destination port (default 40000) */
    fvp_u8  cam_id;         /* FreeD camera ID (0..255, default 0) */
    fvp_u8  tx_hz;          /* Target packet rate 10..60 Hz (default 60) */
    fvp_i32 origin_x_mm;    /* Static rig/tripod X origin in mm */
    fvp_i32 origin_y_mm;    /* Static rig/tripod Y origin in mm */
    fvp_i32 origin_z_mm;    /* Static rig/tripod Z origin in mm */
    fvp_i32 yaw_offset_mdeg;/* Static yaw heading offset in millidegrees */
    fvp_u16 smooth_q8;      /* Q8 EMA smoothing alpha (16..256; 256 = raw unfiltered) */
    fvp_u8  focus_unit;     /* 0 = focus distance mm, 1 = raw encoder ticks */
    fvp_u8  allow_bcast;    /* 1 if SO_BROADCAST permitted (auto for .255 LAN subnet) */
    fvp_u8  has_explicit_ip;/* 1 if FREED.CFG explicitly set ip= */
    fvp_u8  ip_rejected;    /* 1 if FREED.CFG specified a non-LAN/invalid IP (FAIL CLOSED!) */
    fvp_u8  cfg_loaded;     /* 1 if FREED.CFG was found & parsed */
    fvp_u8  pad;
};

/* Live Camera + Lens Pose Sample (100% pure integer fixed-point) */
struct fvp_pose {
    fvp_i32 pitch_mdeg;     /* Pitch in millidegrees [-180000..+180000] */
    fvp_i32 yaw_mdeg;       /* Yaw   in millidegrees [-180000..+180000] */
    fvp_i32 roll_mdeg;      /* Roll  in millidegrees [-180000..+180000] */
    fvp_i32 x_mm;           /* World X in mm */
    fvp_i32 y_mm;           /* World Y in mm */
    fvp_i32 z_mm;           /* World Z in mm */
    fvp_u32 focal_x10;      /* Focal length in 0.1 mm (e.g. 350 = 35.0 mm) */
    fvp_u32 focus_mm;       /* Focus distance in mm (FVP_DIST_INF_MM = INF, 0 = unavail) */
    fvp_u32 focus_enc;      /* Raw E-mount focus encoder position */
    fvp_u32 focus_enc_max;  /* Raw E-mount focus encoder max */
    fvp_u16 fno_x10;        /* Aperture f-number * 10 (e.g. 28 = f/2.8, 0 = unavail) */
    fvp_u16 shutter_num;    /* Shutter speed numerator (e.g. 1) */
    fvp_u16 shutter_den;    /* Shutter speed denominator (e.g. 48) */
    fvp_u8  apsc_mode;      /* 0 = Full-Frame (35.6x23.8 mm), 1 = APS-C/S35 (23.5x15.6 mm) */
    fvp_u8  imu_valid;      /* 1 when Ver. 2.01 PRM 0x02D1 == 0 */
    fvp_u8  lens_src;       /* FVP_LENS_SRC_* */
    fvp_u8  rec_active;     /* 1 when Movie REC active */
    fvp_u8  tc_hh;
    fvp_u8  tc_mm;
    fvp_u8  tc_ss;
    fvp_u8  tc_ff;
    fvp_u8  tc_drop;
    fvp_u8  fps_code;       /* Encoded FPS index -> fps_num/fps_den */
    char    lens_name[FVP_LENS_NAME_CAP];
};

/* Decoded FreeD D1 Packet (exact raw 24-bit wire values) */
struct fvp_freed_decoded {
    fvp_u8  msg_type;       /* Must be 0xD1 */
    fvp_u8  cam_id;
    fvp_u16 spare;
    fvp_i32 pitch_raw;      /* s24 in 1/32768 deg */
    fvp_i32 yaw_raw;        /* s24 in 1/32768 deg */
    fvp_i32 roll_raw;       /* s24 in 1/32768 deg */
    fvp_i32 x_raw;          /* s24 in 1/64 mm */
    fvp_i32 y_raw;          /* s24 in 1/64 mm */
    fvp_i32 z_raw;          /* s24 in 1/64 mm */
    fvp_u32 zoom_raw;       /* u24 */
    fvp_u32 focus_raw;      /* u24 */
    fvp_u8  checksum;
    fvp_u8  pad[3];
};

/* Tare / World Origin State */
struct fvp_tare_state {
    fvp_u32 active;
    fvp_i32 pitch_mdeg;
    fvp_i32 yaw_mdeg;
    fvp_i32 roll_mdeg;
};

/* Pure-Integer Q8 Smoothing & Yaw Rate Integrator */
struct fvp_imu_filter {
    fvp_u32 inited;
    fvp_i32 pitch_mdeg;
    fvp_i32 roll_mdeg;
    fvp_i64 yaw_udeg;       /* Microdegrees for drift-free sub-mdeg integration */
};

/* Compact Frame-Stamped REC Log Entry (36 B -> 1536 entries = 55,296 B) */
struct fvp_log_sample {
    fvp_u32 frame_idx;
    fvp_u32 t_ms;
    fvp_i32 pitch_mdeg;
    fvp_i32 yaw_mdeg;
    fvp_i32 roll_mdeg;
    fvp_u16 focal_x10;
    fvp_u16 fno_x10;
    fvp_u32 focus_mm;
    fvp_u16 shutter_num;
    fvp_u16 shutter_den;
    fvp_u8  tc_hh;
    fvp_u8  tc_mm;
    fvp_u8  tc_ss;
    fvp_u8  tc_ff;
};
_Static_assert(sizeof(struct fvp_log_sample) == 36u, "fvp_log_sample must be 36 B");

/* Lock-Free 64-Byte Peer Telemetry Struct (H.data + FVP_HUD_DATA_OFF = +0x0200) */
struct fvp_hud_telemetry {
    volatile fvp_u32 magic;       /* +0x00: FVP_MAGIC ('FRVP') */
    volatile fvp_u32 version;     /* +0x04: 1u */
    volatile fvp_u32 mode;        /* +0x08: active FVP_MODE_* */
    volatile fvp_u32 tx_hz;       /* +0x0C: configured/measured Hz */
    volatile fvp_u32 dst_ip_be32; /* +0x10: active UDP destination IPv4 */
    volatile fvp_u32 dst_port;    /* +0x14: active UDP port */
    volatile fvp_u32 pkts_sent;   /* +0x18: monotonic UDP FreeD D1 packets sent */
    volatile fvp_u32 log_samples; /* +0x1C: recorded samples in active/last take */
    volatile fvp_i32 pitch_mdeg;  /* +0x20: live tared pitch (mdeg) */
    volatile fvp_i32 yaw_mdeg;    /* +0x24: live tared yaw (mdeg) */
    volatile fvp_i32 roll_mdeg;   /* +0x28: live tared roll (mdeg) */
    volatile fvp_u32 focal_x10;   /* +0x2C: live focal (0.1 mm) */
    volatile fvp_u32 focus_mm;    /* +0x30: live focus distance (mm) */
    volatile fvp_u32 fno_x10;     /* +0x34: live f-stop * 10 */
    volatile fvp_u32 tared;       /* +0x38: 1 if origin tared */
    volatile fvp_u32 sidecars_ok; /* +0x3C: camdkit JSON files written */
};
_Static_assert(sizeof(struct fvp_hud_telemetry) == 64u, "fvp_hud_telemetry must be 64 B");

/* =========================================================================
 * 1. Pure Freestanding String & Fixed-Point Formatting Helpers
 * ========================================================================= */
static inline fvp_u32 fvp_strlen(const char *s) {
    fvp_u32 n = 0u;
    if (!s) return 0u;
    while (s[n] != '\0') n++;
    return n;
}

static inline fvp_u32 fvp_append_ch(char *dst, fvp_u32 pos, fvp_u32 cap, char c) {
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos] = '\0';
    }
    return pos;
}

static __attribute__((noinline, unused)) fvp_u32 fvp_append_str(char *dst, fvp_u32 pos, fvp_u32 cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) {
        dst[pos++] = *s++;
    }
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

/* JSON-safe ASCII string append (strips control chars, quotes, backslashes) */
static __attribute__((noinline, unused)) fvp_u32 fvp_append_json_safe(char *dst, fvp_u32 pos, fvp_u32 cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) {
        fvp_u8 c = (fvp_u8)*s++;
        if (c >= 0x20u && c <= 0x7Eu && c != '"' && c != '\\') {
            dst[pos++] = (char)c;
        } else if (c == '"' || c == '\\') {
            dst[pos++] = '_';
        }
    }
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static __attribute__((noinline, unused)) fvp_u32 fvp_append_u32(char *dst, fvp_u32 pos, fvp_u32 cap, fvp_u32 v) {
    char tmp[12];
    fvp_u32 n = 0u;
    if (v == 0u) return fvp_append_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) pos = fvp_append_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static inline fvp_u32 fvp_append_i32(char *dst, fvp_u32 pos, fvp_u32 cap, fvp_i32 v) {
    if (v < 0) {
        pos = fvp_append_ch(dst, pos, cap, '-');
        fvp_u32 mag = (fvp_u32)(-(v + 1)) + 1u;
        return fvp_append_u32(dst, pos, cap, mag);
    }
    return fvp_append_u32(dst, pos, cap, (fvp_u32)v);
}

static inline fvp_u32 fvp_append_u2(char *dst, fvp_u32 pos, fvp_u32 cap, fvp_u32 v) {
    if (v > 99u) v %= 100u;
    pos = fvp_append_ch(dst, pos, cap, (char)('0' + (v / 10u)));
    pos = fvp_append_ch(dst, pos, cap, (char)('0' + (v % 10u)));
    return pos;
}

static __attribute__((noinline, unused)) fvp_u32 fvp_append_fixed1(char *dst, fvp_u32 pos, fvp_u32 cap, fvp_i32 val_x10, int force_plus) {
    fvp_u32 mag;
    if (val_x10 < 0) {
        pos = fvp_append_ch(dst, pos, cap, '-');
        mag = (fvp_u32)(-(val_x10 + 1)) + 1u;
    } else {
        if (force_plus) pos = fvp_append_ch(dst, pos, cap, '+');
        mag = (fvp_u32)val_x10;
    }
    pos = fvp_append_u32(dst, pos, cap, mag / 10u);
    pos = fvp_append_ch(dst, pos, cap, '.');
    pos = fvp_append_ch(dst, pos, cap, (char)('0' + (mag % 10u)));
    return pos;
}

static __attribute__((noinline, unused)) fvp_u32 fvp_append_fixed3(char *dst, fvp_u32 pos, fvp_u32 cap, fvp_i32 val_x1000) {
    fvp_u32 mag;
    if (val_x1000 < 0) {
        pos = fvp_append_ch(dst, pos, cap, '-');
        mag = (fvp_u32)(-(val_x1000 + 1)) + 1u;
    } else {
        mag = (fvp_u32)val_x1000;
    }
    fvp_u32 frac = mag % 1000u;
    pos = fvp_append_u32(dst, pos, cap, mag / 1000u);
    pos = fvp_append_ch(dst, pos, cap, '.');
    pos = fvp_append_ch(dst, pos, cap, (char)('0' + (frac / 100u)));
    pos = fvp_append_ch(dst, pos, cap, (char)('0' + ((frac / 10u) % 10u)));
    pos = fvp_append_ch(dst, pos, cap, (char)('0' + (frac % 10u)));
    return pos;
}

static inline fvp_u32 fvp_append_ipv4(char *dst, fvp_u32 pos, fvp_u32 cap, fvp_u32 ip_be32) {
    for (fvp_u32 i = 0u; i < 4u; i++) {
        if (i > 0u) pos = fvp_append_ch(dst, pos, cap, '.');
        pos = fvp_append_u32(dst, pos, cap, (ip_be32 >> (i * 8u)) & 0xFFu);
    }
    return pos;
}

static inline char fvp_tolower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static inline int fvp_streq_ci(const char *a, fvp_u32 alen, const char *lit) {
    fvp_u32 i = 0u;
    while (i < alen && lit[i] != '\0') {
        if (fvp_tolower(a[i]) != fvp_tolower(lit[i])) return 0;
        i++;
    }
    return (i == alen && lit[i] == '\0') ? 1 : 0;
}

/* =========================================================================
 * 2. IPv4 Packing & Strict RFC1918 / Link-Local / Loopback LAN-Only Guard
 *    (Network byte order on little-endian: byte 0 = octet a, byte 3 = octet d)
 * ========================================================================= */
static inline fvp_u32 fvp_ipv4_pack_be(fvp_u8 a, fvp_u8 b, fvp_u8 c, fvp_u8 d) {
    return ((fvp_u32)a) | ((fvp_u32)b << 8u) | ((fvp_u32)c << 16u) | ((fvp_u32)d << 24u);
}

static inline fvp_u16 fvp_htons(fvp_u16 v) {
    return (fvp_u16)(((v & 0xFFu) << 8u) | ((v >> 8u) & 0xFFu));
}

/* Strict Fail-Closed LAN-Only Destination Guard:
 *   Permits ONLY:
 *     - 10.0.0.0/8         (RFC1918)
 *     - 172.16.0.0/12      (RFC1918: 172.16..172.31)
 *     - 192.168.0.0/16     (RFC1918)
 *     - 169.254.0.0/16     (RFC3927 Link-Local)
 *     - 127.0.0.0/8        (Loopback)
 *   Explicitly rejects 0.0.0.0/8, 255.255.255.255, multicast 224/4, CGNAT 100.64/10,
 *   and ALL routable public internet IPs! */
static inline int fvp_ip_is_lan_only(fvp_u32 ip_be32) {
    fvp_u8 a = (fvp_u8)(ip_be32 & 0xFFu);
    fvp_u8 b = (fvp_u8)((ip_be32 >> 8u) & 0xFFu);
    fvp_u8 c = (fvp_u8)((ip_be32 >> 16u) & 0xFFu);
    fvp_u8 d = (fvp_u8)((ip_be32 >> 24u) & 0xFFu);
    if (ip_be32 == 0u || ip_be32 == 0xFFFFFFFFu) return 0;
    if (a == 10u) return 1;
    if (a == 172u && b >= 16u && b <= 31u) return 1;
    if (a == 192u && b == 168u) return 1;
    if (a == 169u && b == 254u) return 1;
    if (a == 127u && (d != 0u || b != 0u || c != 0u)) return 1;
    return 0;
}

static inline int fvp_ip_is_subnet_bcast(fvp_u32 ip_be32) {
    return (((ip_be32 >> 24u) & 0xFFu) == 255u) ? 1 : 0;
}

/* Compute default RFC1918 /24 broadcast target from camera's active LAN IPv4 (or Sony AP 192.168.122.255). */
static inline fvp_u32 fvp_default_lan_target(fvp_u32 cam_ip_be32) {
    if (cam_ip_be32 != 0u && fvp_ip_is_lan_only(cam_ip_be32)) {
        fvp_u8 a = (fvp_u8)(cam_ip_be32 & 0xFFu);
        if (a == 127u) return fvp_ipv4_pack_be(127u, 0u, 0u, 1u);
        fvp_u32 bcast = (cam_ip_be32 & 0x00FFFFFFu) | 0xFF000000u;
        if (fvp_ip_is_lan_only(bcast)) return bcast;
    }
    return fvp_ipv4_pack_be(192u, 168u, 122u, 255u);
}

/* Strict dotted-decimal IPv4 parser (rejects malformed octets, >255, extra chars). */
static inline int fvp_parse_ipv4(const char *s, fvp_u32 len, fvp_u32 *out_be32) {
    if (!s || len < 7u || len > 15u || !out_be32) return 0;
    fvp_u8 oct[4] = { 0u, 0u, 0u, 0u };
    fvp_u32 idx = 0u, p = 0u;
    while (idx < 4u) {
        if (p >= len || s[p] < '0' || s[p] > '9') return 0;
        fvp_u32 val = 0u, digits = 0u;
        while (p < len && s[p] >= '0' && s[p] <= '9') {
            val = val * 10u + (fvp_u32)(s[p] - '0');
            if (val > 255u) return 0;
            digits++;
            p++;
            if (digits > 3u) return 0;
        }
        oct[idx++] = (fvp_u8)val;
        if (idx < 4u) {
            if (p >= len || s[p] != '.') return 0;
            p++;
        }
    }
    if (p != len) return 0;
    *out_be32 = fvp_ipv4_pack_be(oct[0], oct[1], oct[2], oct[3]);
    return 1;
}

/* =========================================================================
 * 3. Exact 29-Byte BBC / Unreal Engine 5 FreeD D1 Wire Codec (0 FP!)
 *    [0]      = 0xD1
 *    [1]      = cam_id (u8)
 *    [2..4]   = Pitch  (s24 BE, 1/32768 deg)
 *    [5..7]   = Yaw    (s24 BE, 1/32768 deg)
 *    [8..10]  = Roll   (s24 BE, 1/32768 deg)
 *    [11..13] = X      (s24 BE, 1/64 mm)
 *    [14..16] = Y      (s24 BE, 1/64 mm)
 *    [17..19] = Z      (s24 BE, 1/64 mm)
 *    [20..22] = Zoom   (u24 BE, 0.1 mm focal length or encoder)
 *    [23..25] = Focus  (u24 BE, focus mm or encoder)
 *    [26..27] = Spare  (u16 BE, 0x0000)
 *    [28]     = (0x40 - sum(bytes[0..27])) & 0xFF
 * ========================================================================= */
static inline fvp_i32 fvp_clamp_s24(fvp_i64 v) {
    if (v < (fvp_i64)FVP_S24_MIN) return FVP_S24_MIN;
    if (v > (fvp_i64)FVP_S24_MAX) return FVP_S24_MAX;
    return (fvp_i32)v;
}

static inline fvp_u32 fvp_clamp_u24(fvp_u64 v) {
    if (v > (fvp_u64)FVP_U24_MAX) return FVP_U24_MAX;
    return (fvp_u32)v;
}

/* Wrap millidegrees strictly into (-180000, +180000] */
static inline fvp_i32 fvp_wrap_mdeg(fvp_i32 mdeg) {
    fvp_i64 v = (fvp_i64)mdeg;
    v %= 360000LL;
    if (v > 180000LL)   v -= 360000LL;
    if (v <= -180000LL) v += 360000LL;
    return (fvp_i32)v;
}

/* Convert millidegrees -> exact FreeD D1 s24 (1/32768 deg) with nearest-integer rounding */
static inline fvp_i32 fvp_mdeg_to_freed_s24(fvp_i32 mdeg) {
    fvp_i64 w = (fvp_i64)fvp_wrap_mdeg(mdeg);
    fvp_i64 prod = w * FVP_FREED_ANGLE_SCALE;
    fvp_i64 q = (prod >= 0LL) ? ((prod + 500LL) / 1000LL) : -(((-prod) + 500LL) / 1000LL);
    return fvp_clamp_s24(q);
}

/* Convert FreeD D1 s24 (1/32768 deg) -> millidegrees with nearest-integer rounding */
static inline fvp_i32 fvp_freed_s24_to_mdeg(fvp_i32 raw_s24) {
    fvp_i64 prod = (fvp_i64)raw_s24 * 1000LL;
    fvp_i64 q = (prod >= 0LL) ? ((prod + 16384LL) >> 15u) : -(((-prod) + 16384LL) >> 15u);
    return (fvp_i32)q;
}

/* Convert millimeters -> FreeD D1 s24 (1/64 mm) with saturation */
static inline fvp_i32 fvp_mm_to_freed_s24(fvp_i32 mm) {
    return fvp_clamp_s24((fvp_i64)mm * FVP_FREED_POS_SCALE);
}

static inline void fvp_put_s24_be(fvp_u8 *dst, fvp_i32 v) {
    fvp_u32 u = (fvp_u32)fvp_clamp_s24((fvp_i64)v) & 0x00FFFFFFu;
    dst[0] = (fvp_u8)((u >> 16u) & 0xFFu);
    dst[1] = (fvp_u8)((u >> 8u)  & 0xFFu);
    dst[2] = (fvp_u8)(u & 0xFFu);
}

static inline void fvp_put_u24_be(fvp_u8 *dst, fvp_u32 v) {
    fvp_u32 u = (v > FVP_U24_MAX) ? FVP_U24_MAX : v;
    dst[0] = (fvp_u8)((u >> 16u) & 0xFFu);
    dst[1] = (fvp_u8)((u >> 8u)  & 0xFFu);
    dst[2] = (fvp_u8)(u & 0xFFu);
}

static inline fvp_i32 fvp_get_s24_be(const fvp_u8 *src) {
    fvp_u32 u = ((fvp_u32)src[0] << 16u) | ((fvp_u32)src[1] << 8u) | (fvp_u32)src[2];
    if ((u & 0x00800000u) != 0u) u |= 0xFF000000u;
    return (fvp_i32)u;
}

static inline fvp_u32 fvp_get_u24_be(const fvp_u8 *src) {
    return ((fvp_u32)src[0] << 16u) | ((fvp_u32)src[1] << 8u) | (fvp_u32)src[2];
}

static inline fvp_u8 fvp_freed_checksum(const fvp_u8 pkt[FVP_FREED_PKT_LEN]) {
    fvp_u32 sum = 0u;
    for (fvp_u32 i = 0u; i < 28u; i++) sum += (fvp_u32)pkt[i];
    return (fvp_u8)((FVP_FREED_CKSUM_BASE - sum) & 0xFFu);
}

static inline void fvp_freed_encode_raw(fvp_u8 out[FVP_FREED_PKT_LEN], fvp_u8 cam_id,
                                        fvp_i32 pitch_s24, fvp_i32 yaw_s24, fvp_i32 roll_s24,
                                        fvp_i32 x_s24, fvp_i32 y_s24, fvp_i32 z_s24,
                                        fvp_u32 zoom_u24, fvp_u32 focus_u24, fvp_u16 spare) {
    out[0] = FVP_FREED_TYPE_D1;
    out[1] = cam_id;
    fvp_put_s24_be(out + 2u,  pitch_s24);
    fvp_put_s24_be(out + 5u,  yaw_s24);
    fvp_put_s24_be(out + 8u,  roll_s24);
    fvp_put_s24_be(out + 11u, x_s24);
    fvp_put_s24_be(out + 14u, y_s24);
    fvp_put_s24_be(out + 17u, z_s24);
    fvp_put_u24_be(out + 20u, zoom_u24);
    fvp_put_u24_be(out + 23u, focus_u24);
    out[26] = (fvp_u8)((spare >> 8u) & 0xFFu);
    out[27] = (fvp_u8)(spare & 0xFFu);
    out[28] = fvp_freed_checksum(out);
}

static inline void fvp_freed_encode_pose(fvp_u8 out[FVP_FREED_PKT_LEN], fvp_u8 cam_id,
                                         fvp_u8 focus_unit, const struct fvp_pose *p) {
    fvp_u32 foc_val = 0u;
    if (focus_unit == FVP_FOCUS_UNIT_ENC) {
        foc_val = p->focus_enc;
    } else if (p->focus_mm == FVP_DIST_INF_MM) {
        foc_val = FVP_U24_MAX;
    } else if (p->focus_mm > 0u) {
        foc_val = (p->focus_mm > FVP_U24_MAX) ? FVP_U24_MAX : p->focus_mm;
    } else if (p->focus_enc > 0u) {
        foc_val = p->focus_enc;
    }
    fvp_freed_encode_raw(
        out, cam_id,
        fvp_mdeg_to_freed_s24(p->pitch_mdeg),
        fvp_mdeg_to_freed_s24(p->yaw_mdeg),
        fvp_mdeg_to_freed_s24(p->roll_mdeg),
        fvp_mm_to_freed_s24(p->x_mm),
        fvp_mm_to_freed_s24(p->y_mm),
        fvp_mm_to_freed_s24(p->z_mm),
        fvp_clamp_u24((fvp_u64)p->focal_x10),
        fvp_clamp_u24((fvp_u64)foc_val),
        0u);
}

static inline int fvp_freed_decode(const fvp_u8 pkt[FVP_FREED_PKT_LEN], struct fvp_freed_decoded *out) {
    if (!pkt || !out) return 0;
    if (pkt[0] != FVP_FREED_TYPE_D1) return 0;
    if (fvp_freed_checksum(pkt) != pkt[28]) return 0;
    out->msg_type  = pkt[0];
    out->cam_id    = pkt[1];
    out->pitch_raw = fvp_get_s24_be(pkt + 2u);
    out->yaw_raw   = fvp_get_s24_be(pkt + 5u);
    out->roll_raw  = fvp_get_s24_be(pkt + 8u);
    out->x_raw     = fvp_get_s24_be(pkt + 11u);
    out->y_raw     = fvp_get_s24_be(pkt + 14u);
    out->z_raw     = fvp_get_s24_be(pkt + 17u);
    out->zoom_raw  = fvp_get_u24_be(pkt + 20u);
    out->focus_raw = fvp_get_u24_be(pkt + 23u);
    out->spare     = (fvp_u16)(((fvp_u16)pkt[26] << 8u) | (fvp_u16)pkt[27]);
    out->checksum  = pkt[28];
    return 1;
}

/* =========================================================================
 * 4. Tare Origin, IMU Normalization, Pure-Integer Smoothing & Yaw Integration
 * ========================================================================= */
static inline void fvp_tare_set(struct fvp_tare_state *t, fvp_i32 p_mdeg, fvp_i32 y_mdeg, fvp_i32 r_mdeg) {
    if (!t) return;
    t->pitch_mdeg = fvp_wrap_mdeg(p_mdeg);
    t->yaw_mdeg   = fvp_wrap_mdeg(y_mdeg);
    t->roll_mdeg  = fvp_wrap_mdeg(r_mdeg);
    t->active     = 1u;
}

static inline void fvp_tare_apply(const struct fvp_tare_state *t,
                                  fvp_i32 raw_p, fvp_i32 raw_y, fvp_i32 raw_r,
                                  fvp_i32 *out_p, fvp_i32 *out_y, fvp_i32 *out_r) {
    if (t && t->active) {
        if (out_p) *out_p = fvp_wrap_mdeg(raw_p - t->pitch_mdeg);
        if (out_y) *out_y = fvp_wrap_mdeg(raw_y - t->yaw_mdeg);
        if (out_r) *out_r = fvp_wrap_mdeg(raw_r - t->roll_mdeg);
    } else {
        if (out_p) *out_p = fvp_wrap_mdeg(raw_p);
        if (out_y) *out_y = fvp_wrap_mdeg(raw_y);
        if (out_r) *out_r = fvp_wrap_mdeg(raw_r);
    }
}

/* Normalize Ver. 2.01 appFw.so IMU PRM 0x02D1 (inv), 0x0F92 (roll 0..359 deg), 0x0F93 (pitch -90..+90 deg)
 * into millidegrees ([-180000..+180000]). Returns 1 if valid, 0 if invalid. */
static inline int fvp_normalize_imu_201(fvp_u32 imu_inv, fvp_u32 raw_roll, fvp_i32 raw_pitch,
                                        fvp_i32 *out_pitch_mdeg, fvp_i32 *out_roll_mdeg) {
    if (imu_inv != 0u) return 0;
    if (raw_roll >= 360u || raw_pitch < -180 || raw_pitch > 180) return 0;
    fvp_i32 rdeg = (raw_roll > 180u) ? ((fvp_i32)raw_roll - 360) : (fvp_i32)raw_roll;
    fvp_i32 pdeg = (raw_pitch > 90) ? 90 : ((raw_pitch < -90) ? -90 : raw_pitch);
    if (out_pitch_mdeg) *out_pitch_mdeg = pdeg * 1000;
    if (out_roll_mdeg)  *out_roll_mdeg  = rdeg * 1000;
    return 1;
}

/* Pure-integer shortest-arc Q8 EMA filter (alpha_q8 in 16..256; 256 = pass-through). */
static inline fvp_i32 fvp_ema_angle_mdeg(fvp_i32 prev, fvp_i32 target, fvp_u16 alpha_q8) {
    if (alpha_q8 >= 256u) return fvp_wrap_mdeg(target);
    if (alpha_q8 < 16u) alpha_q8 = 16u;
    fvp_i32 diff = fvp_wrap_mdeg(target - prev);
    fvp_i64 step = ((fvp_i64)diff * (fvp_i64)alpha_q8);
    fvp_i32 delta = (step >= 0LL) ? (fvp_i32)((step + 128LL) >> 8u) : -(fvp_i32)(((-step) + 128LL) >> 8u);
    return fvp_wrap_mdeg(prev + delta);
}

static inline void fvp_imu_filter_step(struct fvp_imu_filter *f, fvp_i32 raw_p_mdeg, fvp_i32 raw_r_mdeg,
                                       fvp_i32 yaw_rate_mdeg_s, fvp_u32 dt_ms, fvp_u16 alpha_q8,
                                       fvp_i32 yaw_offset_mdeg,
                                       fvp_i32 *out_p, fvp_i32 *out_y, fvp_i32 *out_r) {
    if (!f->inited) {
        f->pitch_mdeg = fvp_wrap_mdeg(raw_p_mdeg);
        f->roll_mdeg  = fvp_wrap_mdeg(raw_r_mdeg);
        f->yaw_udeg   = 0LL;
        f->inited     = 1u;
    } else {
        f->pitch_mdeg = fvp_ema_angle_mdeg(f->pitch_mdeg, raw_p_mdeg, alpha_q8);
        f->roll_mdeg  = fvp_ema_angle_mdeg(f->roll_mdeg, raw_r_mdeg, alpha_q8);
        /* Deadband +/- 150 mdeg/s (0.15 deg/s) suppresses stationary gyro bias drift */
        if (dt_ms > 0u && dt_ms <= 500u && (yaw_rate_mdeg_s > 150 || yaw_rate_mdeg_s < -150)) {
            f->yaw_udeg += (fvp_i64)yaw_rate_mdeg_s * (fvp_i64)dt_ms; /* mdeg/s * ms = udeg */
            f->yaw_udeg %= 360000000LL;
        }
    }
    fvp_i32 y_mdeg = (fvp_i32)(f->yaw_udeg / 1000LL);
    if (out_p) *out_p = f->pitch_mdeg;
    if (out_y) *out_y = fvp_wrap_mdeg(y_mdeg + yaw_offset_mdeg);
    if (out_r) *out_r = f->roll_mdeg;
}

/* Normalize Ver. 2.01 optics (E-mount PRM 0x07EAF728 in 0.1mm + 0x07E69DB8 in f*100 + Cine Iris) */
static inline void fvp_normalize_optics(fvp_u32 raw_focal_x10, fvp_u16 raw_fno_x100,
                                        fvp_u32 cine_num, fvp_u32 cine_den,
                                        fvp_u32 *out_focal_x10, fvp_u16 *out_fno_x10) {
    fvp_u32 fx10 = 0u;
    if (raw_focal_x10 >= 40u && raw_focal_x10 <= 20000u) {
        fx10 = raw_focal_x10;
    } else if (raw_focal_x10 >= 4u && raw_focal_x10 < 40u) {
        fx10 = raw_focal_x10 * 10u;
    }
    fvp_u16 ax10 = 0u;
    if (raw_fno_x100 >= 50u && raw_fno_x100 <= 6400u) {
        ax10 = (fvp_u16)((raw_fno_x100 + 5u) / 10u);
    } else if (raw_fno_x100 == 0u && cine_num > 0u && cine_den > 0u && cine_den <= 10000u) {
        fvp_u64 sc = ((fvp_u64)cine_num * 10ULL + ((fvp_u64)cine_den >> 1u)) / (fvp_u64)cine_den;
        if (sc >= 5ULL && sc <= 640ULL) ax10 = (fvp_u16)sc;
    }
    if (out_focal_x10) *out_focal_x10 = fx10;
    if (out_fno_x10)   *out_fno_x10   = ax10;
}

/* =========================================================================
 * 5. `/PRIVATE/CINEMALAB/FREED.CFG` Pure-Integer Parser (Fail-Closed RFC1918!)
 * ========================================================================= */
static inline void fvp_config_init_defaults(struct fvp_config *cfg) {
    if (!cfg) return;
    fvp_u8 *p = (fvp_u8 *)cfg;
    for (fvp_u32 i = 0u; i < (fvp_u32)sizeof(*cfg); i++) p[i] = 0u;
    cfg->dst_port  = FVP_FREED_DEFAULT_PORT;
    cfg->cam_id    = 0u;
    cfg->tx_hz     = FVP_FREED_DEFAULT_HZ;
    cfg->smooth_q8 = 256u; /* 256 = raw lowest-latency 60 Hz */
}

static inline int fvp_parse_i32_exact(const char *s, fvp_u32 len, fvp_i32 *out) {
    if (!s || len == 0u || !out) return 0;
    fvp_u32 i = 0u;
    int neg = 0;
    if (s[i] == '-') { neg = 1; i++; }
    else if (s[i] == '+') { i++; }
    if (i >= len || s[i] < '0' || s[i] > '9') return 0;
    fvp_i64 acc = 0LL;
    while (i < len) {
        if (s[i] < '0' || s[i] > '9') return 0;
        acc = acc * 10LL + (fvp_i64)(s[i] - '0');
        if (acc > 2000000000LL) return 0;
        i++;
    }
    *out = (fvp_i32)(neg ? -acc : acc);
    return 1;
}

/* Parse optional decimal degrees (e.g. "-45.25" -> -45250 mdeg) */
static inline int fvp_parse_deg_to_mdeg(const char *s, fvp_u32 len, fvp_i32 *out_mdeg) {
    if (!s || len == 0u || !out_mdeg) return 0;
    fvp_u32 i = 0u;
    int neg = 0;
    if (s[i] == '-') { neg = 1; i++; }
    else if (s[i] == '+') { i++; }
    if (i >= len || s[i] < '0' || s[i] > '9') return 0;
    fvp_i64 whole = 0LL;
    while (i < len && s[i] >= '0' && s[i] <= '9') {
        whole = whole * 10LL + (fvp_i64)(s[i] - '0');
        if (whole > 3600LL) return 0;
        i++;
    }
    fvp_i64 frac = 0LL;
    fvp_i64 scale = 100LL;
    if (i < len && s[i] == '.') {
        i++;
        while (i < len && s[i] >= '0' && s[i] <= '9') {
            if (scale > 0LL) {
                frac += (fvp_i64)(s[i] - '0') * scale;
                scale /= 10LL;
            }
            i++;
        }
    }
    if (i != len) return 0;
    fvp_i64 total = whole * 1000LL + frac;
    *out_mdeg = fvp_wrap_mdeg((fvp_i32)(neg ? -total : total));
    return 1;
}

/* Parse FREED.CFG buffer into cfg. Returns 1 if parsed without rejected IP, 0 if ip_rejected! */
static inline int fvp_parse_cfg(const char *buf, fvp_u32 len, struct fvp_config *cfg) {
    if (!cfg) return 0;
    fvp_config_init_defaults(cfg);
    if (!buf || len == 0u) return 1;
    if (len > FVP_CFG_MAX_BYTES) len = FVP_CFG_MAX_BYTES;
    cfg->cfg_loaded = 1u;

    const char *p = buf;
    const char *end = buf + len;
    while (p < end) {
        const char *eol = p;
        while (eol < end && *eol != '\n' && *eol != '\r') eol++;

        const char *ls = p;
        while (ls < eol && (*ls == ' ' || *ls == '\t')) ls++;
        if (ls < eol && *ls != '#' && *ls != ';') {
            const char *eq = ls;
            while (eq < eol && *eq != '=' && *eq != ':') eq++;
            if (eq < eol) {
                const char *ke = eq;
                while (ke > ls && (ke[-1] == ' ' || ke[-1] == '\t')) ke--;
                const char *vs = eq + 1;
                while (vs < eol && (*vs == ' ' || *vs == '\t')) vs++;
                const char *ve = vs;
                while (ve < eol && *ve != '#' && *ve != ';') ve++;
                while (ve > vs && (ve[-1] == ' ' || ve[-1] == '\t')) ve--;

                fvp_u32 klen = (fvp_u32)(ke - ls);
                fvp_u32 vlen = (fvp_u32)(ve - vs);
                fvp_i32 iv = 0;

                if (fvp_streq_ci(ls, klen, "ip") || fvp_streq_ci(ls, klen, "host") || fvp_streq_ci(ls, klen, "dst")) {
                    fvp_u32 ip_be = 0u;
                    cfg->has_explicit_ip = 1u;
                    if (fvp_parse_ipv4(vs, vlen, &ip_be) && fvp_ip_is_lan_only(ip_be)) {
                        cfg->dst_ip_be32 = ip_be;
                        cfg->ip_rejected = 0u;
                        if (fvp_ip_is_subnet_bcast(ip_be)) cfg->allow_bcast = 1u;
                    } else {
                        /* FAIL CLOSED: never silently redirect a public/malformed IP! */
                        cfg->dst_ip_be32 = 0u;
                        cfg->ip_rejected = 1u;
                    }
                } else if (fvp_streq_ci(ls, klen, "port")) {
                    if (fvp_parse_i32_exact(vs, vlen, &iv) && iv >= (fvp_i32)FVP_FREED_MIN_PORT && iv <= 65535) {
                        cfg->dst_port = (fvp_u16)iv;
                    }
                } else if (fvp_streq_ci(ls, klen, "cam_id") || fvp_streq_ci(ls, klen, "id")) {
                    if (fvp_parse_i32_exact(vs, vlen, &iv) && iv >= 0 && iv <= 255) {
                        cfg->cam_id = (fvp_u8)iv;
                    }
                } else if (fvp_streq_ci(ls, klen, "hz") || fvp_streq_ci(ls, klen, "rate")) {
                    if (fvp_parse_i32_exact(vs, vlen, &iv)) {
                        if (iv < (fvp_i32)FVP_FREED_MIN_HZ) iv = (fvp_i32)FVP_FREED_MIN_HZ;
                        if (iv > (fvp_i32)FVP_FREED_MAX_HZ) iv = (fvp_i32)FVP_FREED_MAX_HZ;
                        cfg->tx_hz = (fvp_u8)iv;
                    }
                } else if (fvp_streq_ci(ls, klen, "x_mm")) {
                    if (fvp_parse_i32_exact(vs, vlen, &iv) && iv >= -100000 && iv <= 100000) cfg->origin_x_mm = iv;
                } else if (fvp_streq_ci(ls, klen, "y_mm")) {
                    if (fvp_parse_i32_exact(vs, vlen, &iv) && iv >= -100000 && iv <= 100000) cfg->origin_y_mm = iv;
                } else if (fvp_streq_ci(ls, klen, "z_mm")) {
                    if (fvp_parse_i32_exact(vs, vlen, &iv) && iv >= -100000 && iv <= 100000) cfg->origin_z_mm = iv;
                } else if (fvp_streq_ci(ls, klen, "yaw_deg")) {
                    fvp_i32 ym = 0;
                    if (fvp_parse_deg_to_mdeg(vs, vlen, &ym)) cfg->yaw_offset_mdeg = ym;
                } else if (fvp_streq_ci(ls, klen, "smooth")) {
                    if (fvp_parse_i32_exact(vs, vlen, &iv)) {
                        if (iv < 16) iv = 16;
                        if (iv > 256) iv = 256;
                        cfg->smooth_q8 = (fvp_u16)iv;
                    }
                } else if (fvp_streq_ci(ls, klen, "focus_unit")) {
                    if (fvp_streq_ci(vs, vlen, "enc") || fvp_streq_ci(vs, vlen, "encoder") || fvp_streq_ci(vs, vlen, "1")) {
                        cfg->focus_unit = FVP_FOCUS_UNIT_ENC;
                    } else if (fvp_streq_ci(vs, vlen, "mm") || fvp_streq_ci(vs, vlen, "0")) {
                        cfg->focus_unit = FVP_FOCUS_UNIT_MM;
                    }
                } else if (fvp_streq_ci(ls, klen, "broadcast")) {
                    if (fvp_parse_i32_exact(vs, vlen, &iv)) cfg->allow_bcast = (iv != 0) ? 1u : 0u;
                }
            }
        }
        p = eol;
        while (p < end && (*p == '\n' || *p == '\r')) p++;
    }
    return cfg->ip_rejected ? 0 : 1;
}

/* =========================================================================
 * 6. Strict 0-NAND libInfraFsys.so Removable-SD Validation Helpers
 * ========================================================================= */
static inline int fvp_fsys_is_removable_dev(const char *dev) {
    if (!dev) return 0;
    /* Sony Ver. 2.01 libInfraFsys.so m_deviceFileInfo: /nondev/rm1..3 (a7C II SD = /nondev/rm2) */
    static const char p_rm[]  = "/nondev/rm";
    static const char p_mmc[] = "/dev/mmc";
    static const char p_msd[] = "/dev/mssdadp";
    int ok_rm = 1;
    for (fvp_u32 i = 0u; i < 10u; i++) {
        if (dev[i] != p_rm[i]) { ok_rm = 0; break; }
    }
    if (ok_rm && (dev[10] >= '0' && dev[10] <= '3') && dev[11] == '\0') return 1;
    int ok_mmc = 1;
    for (fvp_u32 i = 0u; i < 8u; i++) {
        if (dev[i] != p_mmc[i]) { ok_mmc = 0; break; }
    }
    if (ok_mmc && (dev[8] == 'a' || dev[8] == 'b' || dev[8] == 'c')) {
        if (dev[9] == '\0') return 1;
        if (dev[9] >= 'a' && dev[9] <= 'd' && dev[10] == '\0') return 1;
    }
    int ok_msd = 1;
    for (fvp_u32 i = 0u; i < 12u; i++) {
        if (dev[i] != p_msd[i]) { ok_msd = 0; break; }
    }
    if (ok_msd && (dev[12] == '0' || dev[12] == '1') && dev[13] == '\0') return 1;
    return 0;
}

static inline char fvp_fsys_validate_one(int raw_ch, fvp_u32 mount_mask, int have_mask) {
    int ch = raw_ch;
    if (ch >= 'a' && ch <= 'z') ch -= ('a' - 'A');
    if (ch >= 'A' && ch <= 'Z') {
        if (!have_mask || (((mount_mask >> (fvp_u32)(ch - 'A')) & 1u) != 0u)) return (char)ch;
    }
    return 0;
}

static inline char fvp_fsys_probe_removable(int (*gdl)(const char *), fvp_u32 mount_mask, int have_mask) {
    if (!gdl) return 0;
    static const char devs_z[] =
        "/nondev/rm2\0/nondev/rm1\0/nondev/rm3\0"
        "/dev/mmcaa\0/dev/mmca\0/dev/mmcab\0/dev/mmcac\0/dev/mmcad\0"
        "/dev/mmcba\0/dev/mmcb\0/dev/mmcbb\0/dev/mmcbc\0/dev/mmcbd\0"
        "/dev/mmcca\0/dev/mmcc\0/dev/mssdadp0\0/dev/mssdadp1\0";
    const char *p = devs_z;
    while (*p != '\0') {
        char c = fvp_fsys_validate_one(gdl(p), mount_mask, have_mask);
        if (c != 0) return c;
        while (*p != '\0') p++;
        p++;
    }
    return 0;
}

/* =========================================================================
 * 7. Clip Stem Sanitizer, SMPTE TC Decoder & FPS Rational Helper
 * ========================================================================= */
static inline void fvp_sanitize_clip_stem(const char *raw, fvp_u32 take_seq, char out[FVP_CLIP_STEM_CAP]) {
    fvp_u32 o = 0u;
    if (raw && raw[0] != '\0') {
        const char *base = raw;
        for (fvp_u32 i = 0u; i < 63u && raw[i] != '\0'; i++) {
            if (raw[i] == '/' || raw[i] == '\\' || raw[i] == ':') base = raw + i + 1u;
        }
        for (fvp_u32 i = 0u; i < 63u && base[i] != '\0' && base[i] != '.' && o + 1u < FVP_CLIP_STEM_CAP; i++) {
            char c = base[i];
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-') {
                out[o++] = c;
            }
        }
    }
    if (o == 0u) {
        fvp_u32 seq = (take_seq == 0u) ? 1u : (take_seq % 10000u);
        out[0] = 'T'; out[1] = 'A'; out[2] = 'K'; out[3] = 'E'; out[4] = '_';
        out[5] = (char)('0' + ((seq / 1000u) % 10u));
        out[6] = (char)('0' + ((seq / 100u)  % 10u));
        out[7] = (char)('0' + ((seq / 10u)   % 10u));
        out[8] = (char)('0' + (seq % 10u));
        o = 9u;
    }
    out[o] = '\0';
}

static inline void fvp_decode_smpte_tc(fvp_u32 w0, fvp_u32 w1, fvp_u32 w2, fvp_u32 w3,
                                       fvp_u8 *oh, fvp_u8 *om, fvp_u8 *os, fvp_u8 *of, fvp_u8 *od) {
    fvp_u32 hh = 0u, mm = 0u, ss = 0u, ff = 0u;
    fvp_u8 drop = 0u;
    if (w0 <= 23u && w1 <= 59u && w2 <= 59u && w3 <= 59u && (w0 | w1 | w2 | w3) != 0u) {
        hh = w0; mm = w1; ss = w2; ff = w3;
    } else if (w0 != 0u) {
        fvp_u32 b0 = w0 & 0xFFu, b1 = (w0 >> 8u) & 0xFFu, b2 = (w0 >> 16u) & 0xFFu, b3 = (w0 >> 24u) & 0xFFu;
        fvp_u32 nh = (b3 >> 4u), nl = b3 & 0xFu;
        fvp_u32 mh = (b2 >> 4u), ml = b2 & 0xFu;
        fvp_u32 sh = (b1 >> 4u), sl = b1 & 0xFu;
        fvp_u32 fh = (b0 >> 4u), fl = b0 & 0xFu;
        if (nh <= 2u && nl <= 9u && mh <= 5u && ml <= 9u &&
            sh <= 5u && sl <= 9u && fh <= 5u && fl <= 9u && b3 <= 0x23u) {
            hh = nh * 10u + nl; mm = mh * 10u + ml; ss = sh * 10u + sl; ff = fh * 10u + fl;
            if (hh > 23u || mm > 59u || ss > 59u || ff > 59u) hh = mm = ss = ff = 0u;
        } else if (b0 <= 23u && b1 <= 59u && b2 <= 59u && b3 <= 59u) {
            hh = b0; mm = b1; ss = b2; ff = b3;
        }
        if ((w1 & 1u) != 0u && w2 == 0u && w3 == 0u) drop = 1u;
    }
    if (oh) *oh = (fvp_u8)hh;
    if (om) *om = (fvp_u8)mm;
    if (os) *os = (fvp_u8)ss;
    if (of) *of = (fvp_u8)ff;
    if (od) *od = drop;
}

static inline void fvp_fps_code_to_rational(fvp_u8 fps_code, fvp_u32 *out_num, fvp_u32 *out_den) {
    /* Exact Sony Ver. 2.01 PRM movie FPS table (0..7) -> NTSC/PAL rational frame rates */
    static const fvp_u32 k_num[8] = { 24000u, 24000u, 30000u, 60000u, 50u, 120000u, 100u, 25u };
    static const fvp_u32 k_den[8] = {  1001u,  1001u,  1001u,  1001u,  1u,   1001u,   1u,  1u };
    fvp_u8 idx = (fps_code < 8u) ? fps_code : 0u;
    if (out_num) *out_num = k_num[idx];
    if (out_den) *out_den = k_den[idx];
}

/* =========================================================================
 * 8. SMPTE RIS camdkit + Blender Matchmove JSON Sidecar Formatter (0 FP, 0 Heap!)
 * ========================================================================= */
static inline fvp_u32 fvp_camdkit_fmt_header(char *dst, fvp_u32 cap,
                                             const struct fvp_config *cfg,
                                             const struct fvp_tare_state *tare,
                                             const struct fvp_pose *meta,
                                             const char *clip_stem,
                                             fvp_u32 sample_count) {
    fvp_u32 p = 0u;
    fvp_u32 fps_num = 24000u, fps_den = 1001u;
    fvp_fps_code_to_rational(meta ? meta->fps_code : 0u, &fps_num, &fps_den);
    int apsc = (meta && meta->apsc_mode != 0u) ? 1 : 0;
    const char *src_str = (meta && meta->lens_src == FVP_LENS_SRC_VINTAGE) ? "VintageLensBank"
                        : (meta && meta->lens_src == FVP_LENS_SRC_EMOUNT)  ? "E-mount" : "Manual";
    const char *lmodel  = (meta && meta->lens_name[0] != '\0') ? meta->lens_name : src_str;

    p = fvp_append_str(dst, p, cap, "{\n  \"schema\": \"smpte.ris.camdkit.freed.v1\",\n  \"protocol\": \"FreeD-D1\",\n  \"privacy_redacted\": true,\n  \"static\": {\n");
    p = fvp_append_str(dst, p, cap, "    \"camera\": {\"make\": \"Sony\", \"model\": \"ILCE-7CM2\", \"firmware\": \"2.01\", \"camera_id\": ");
    p = fvp_append_u32(dst, p, cap, cfg ? (fvp_u32)cfg->cam_id : 0u);
    p = fvp_append_str(dst, p, cap, ", \"active_sensor_physical_dimensions\": {\"width_mm\": ");
    p = fvp_append_str(dst, p, cap, apsc ? "23.5, \"height_mm\": 15.6}, \"sensor_mode\": \"APS-C/S35\"},\n"
                                         : "35.6, \"height_mm\": 23.8}, \"sensor_mode\": \"Full-Frame\"},\n");
    p = fvp_append_str(dst, p, cap, "    \"lens\": {\"source\": \"");
    p = fvp_append_json_safe(dst, p, cap, src_str);
    p = fvp_append_str(dst, p, cap, "\", \"model\": \"");
    p = fvp_append_json_safe(dst, p, cap, lmodel);
    p = fvp_append_str(dst, p, cap, "\"},\n    \"clip\": \"");
    p = fvp_append_json_safe(dst, p, cap, (clip_stem && clip_stem[0]) ? clip_stem : "TAKE_0001");
    p = fvp_append_str(dst, p, cap, "\",\n    \"capture_frame_rate\": {\"num\": ");
    p = fvp_append_u32(dst, p, cap, fps_num);
    p = fvp_append_str(dst, p, cap, ", \"den\": ");
    p = fvp_append_u32(dst, p, cap, fps_den);
    p = fvp_append_str(dst, p, cap, "},\n    \"origin_mm\": {\"x\": ");
    p = fvp_append_i32(dst, p, cap, cfg ? cfg->origin_x_mm : 0);
    p = fvp_append_str(dst, p, cap, ", \"y\": ");
    p = fvp_append_i32(dst, p, cap, cfg ? cfg->origin_y_mm : 0);
    p = fvp_append_str(dst, p, cap, ", \"z\": ");
    p = fvp_append_i32(dst, p, cap, cfg ? cfg->origin_z_mm : 0);
    p = fvp_append_str(dst, p, cap, "},\n    \"tare_deg\": {\"pitch\": ");
    p = fvp_append_fixed3(dst, p, cap, (tare && tare->active) ? tare->pitch_mdeg : 0);
    p = fvp_append_str(dst, p, cap, ", \"yaw\": ");
    p = fvp_append_fixed3(dst, p, cap, (tare && tare->active) ? tare->yaw_mdeg : 0);
    p = fvp_append_str(dst, p, cap, ", \"roll\": ");
    p = fvp_append_fixed3(dst, p, cap, (tare && tare->active) ? tare->roll_mdeg : 0);
    p = fvp_append_str(dst, p, cap, "}\n  },\n  \"sample_count\": ");
    p = fvp_append_u32(dst, p, cap, sample_count);
    p = fvp_append_str(dst, p, cap, ",\n  \"samples\": [\n");
    return p;
}

static inline fvp_u32 fvp_camdkit_fmt_sample(char *dst, fvp_u32 cap,
                                             const struct fvp_log_sample *s,
                                             const struct fvp_config *cfg,
                                             int is_last) {
    fvp_u32 p = 0u;
    p = fvp_append_str(dst, p, cap, "    {\"frame\": ");
    p = fvp_append_u32(dst, p, cap, s->frame_idx);
    p = fvp_append_str(dst, p, cap, ", \"t_ms\": ");
    p = fvp_append_u32(dst, p, cap, s->t_ms);
    p = fvp_append_str(dst, p, cap, ", \"tc\": \"");
    p = fvp_append_u2(dst, p, cap, s->tc_hh);
    p = fvp_append_ch(dst, p, cap, ':');
    p = fvp_append_u2(dst, p, cap, s->tc_mm);
    p = fvp_append_ch(dst, p, cap, ':');
    p = fvp_append_u2(dst, p, cap, s->tc_ss);
    p = fvp_append_ch(dst, p, cap, ':');
    p = fvp_append_u2(dst, p, cap, s->tc_ff);
    p = fvp_append_str(dst, p, cap, "\", \"tracker\": {\"rotation_deg\": {\"pitch\": ");
    p = fvp_append_fixed3(dst, p, cap, s->pitch_mdeg);
    p = fvp_append_str(dst, p, cap, ", \"yaw\": ");
    p = fvp_append_fixed3(dst, p, cap, s->yaw_mdeg);
    p = fvp_append_str(dst, p, cap, ", \"roll\": ");
    p = fvp_append_fixed3(dst, p, cap, s->roll_mdeg);
    p = fvp_append_str(dst, p, cap, "}, \"translation_mm\": {\"x\": ");
    p = fvp_append_i32(dst, p, cap, cfg ? cfg->origin_x_mm : 0);
    p = fvp_append_str(dst, p, cap, ", \"y\": ");
    p = fvp_append_i32(dst, p, cap, cfg ? cfg->origin_y_mm : 0);
    p = fvp_append_str(dst, p, cap, ", \"z\": ");
    p = fvp_append_i32(dst, p, cap, cfg ? cfg->origin_z_mm : 0);
    p = fvp_append_str(dst, p, cap, "}}, \"lens\": {\"pinhole_focal_length_mm\": ");
    p = fvp_append_fixed1(dst, p, cap, (fvp_i32)s->focal_x10, 0);
    p = fvp_append_str(dst, p, cap, ", \"focus_distance_m\": ");
    if (s->focus_mm == FVP_DIST_INF_MM) {
        p = fvp_append_str(dst, p, cap, "null");
    } else {
        fvp_u32 fmm = (s->focus_mm > 1000000u) ? 1000000u : s->focus_mm;
        p = fvp_append_fixed3(dst, p, cap, (fvp_i32)fmm);
    }
    p = fvp_append_str(dst, p, cap, ", \"f_number\": ");
    p = fvp_append_fixed1(dst, p, cap, (fvp_i32)s->fno_x10, 0);
    p = fvp_append_str(dst, p, cap, ", \"shutter\": {\"num\": ");
    p = fvp_append_u32(dst, p, cap, s->shutter_num ? (fvp_u32)s->shutter_num : 1u);
    p = fvp_append_str(dst, p, cap, ", \"den\": ");
    p = fvp_append_u32(dst, p, cap, s->shutter_den ? (fvp_u32)s->shutter_den : 48u);
    p = fvp_append_str(dst, p, cap, is_last ? "}}}\n" : "}}},\n");
    return p;
}

static inline fvp_u32 fvp_camdkit_fmt_footer(char *dst, fvp_u32 cap) {
    return fvp_append_str(dst, 0u, cap, "  ]\n}\n");
}

/* =========================================================================
 * 9. NATV Interactive Live Telemetry Card & Corner Pill Formatting
 * ========================================================================= */
static inline void fvp_build_natv_card(struct natv_card *c, fvp_u32 mode,
                                       const struct fvp_pose *pose,
                                       const struct fvp_config *cfg,
                                       fvp_u32 active_ip_be32, fvp_u32 pkts_sent,
                                       fvp_u32 log_count, fvp_u32 tared) {
    natv_zero_card(c);
    c->src_id = NATV_SRC_FREED_VP;
    c->kind   = NATV_KIND_CARD_CENTER;
    c->accent = (mode == FVP_MODE_TELEMETRY_RO) ? NATV_ACCENT_CYAN : NATV_ACCENT_TEAL;
    c->flags  = NATV_F_DISMISS_MENU | NATV_F_CAPTURE_CENTER |
                NATV_F_AUTO_HIDE_REC | NATV_F_HOLD_IN_CLEAN;
    c->ttl_ms = 0u;

    if (mode == FVP_MODE_FREED_LAN)          natv_copy_str(c->title, NATV_TITLE_CAP, "FREED D1 60HZ (LAN)");
    else if (mode == FVP_MODE_FREED_AND_LOG) natv_copy_str(c->title, NATV_TITLE_CAP, "FREED + CAMDKIT LOG");
    else if (mode == FVP_MODE_CAMDKIT_ONLY)  natv_copy_str(c->title, NATV_TITLE_CAP, "CAMDKIT SIDECAR LOG");
    else                                     natv_copy_str(c->title, NATV_TITLE_CAP, "LIVE VP TELEMETRY (RO)");

    /* line1: P +1.2  Y +0.0  R -0.5 */
    fvp_u32 p1 = 0u;
    fvp_i32 p_d10 = (pose->pitch_mdeg >= 0) ? ((pose->pitch_mdeg + 50) / 100) : ((pose->pitch_mdeg - 50) / 100);
    fvp_i32 y_d10 = (pose->yaw_mdeg   >= 0) ? ((pose->yaw_mdeg   + 50) / 100) : ((pose->yaw_mdeg   - 50) / 100);
    fvp_i32 r_d10 = (pose->roll_mdeg  >= 0) ? ((pose->roll_mdeg  + 50) / 100) : ((pose->roll_mdeg  - 50) / 100);
    p1 = fvp_append_str(c->line1, p1, NATV_LINE_CAP, "P ");
    p1 = fvp_append_fixed1(c->line1, p1, NATV_LINE_CAP, p_d10, 1);
    p1 = fvp_append_str(c->line1, p1, NATV_LINE_CAP, "  Y ");
    p1 = fvp_append_fixed1(c->line1, p1, NATV_LINE_CAP, y_d10, 1);
    p1 = fvp_append_str(c->line1, p1, NATV_LINE_CAP, "  R ");
    p1 = fvp_append_fixed1(c->line1, p1, NATV_LINE_CAP, r_d10, 1);
    if (tared) (void)fvp_append_str(c->line1, p1, NATV_LINE_CAP, " *T");

    /* line2: 35.0MM  2.4M  F/2.0 (or INF / VL fallback) */
    fvp_u32 p2 = 0u;
    if (pose->focal_x10 > 0u) {
        p2 = fvp_append_fixed1(c->line2, p2, NATV_LINE_CAP, (fvp_i32)pose->focal_x10, 0);
        p2 = fvp_append_str(c->line2, p2, NATV_LINE_CAP, "MM  ");
    } else {
        p2 = fvp_append_str(c->line2, p2, NATV_LINE_CAP, "--MM  ");
    }
    if (pose->focus_mm == FVP_DIST_INF_MM) {
        p2 = fvp_append_str(c->line2, p2, NATV_LINE_CAP, "INF  ");
    } else if (pose->focus_mm > 0u) {
        fvp_u32 dm = (pose->focus_mm + 50u) / 100u; /* decimeters -> 0.1 m */
        p2 = fvp_append_fixed1(c->line2, p2, NATV_LINE_CAP, (fvp_i32)dm, 0);
        p2 = fvp_append_str(c->line2, p2, NATV_LINE_CAP, "M  ");
    } else {
        p2 = fvp_append_str(c->line2, p2, NATV_LINE_CAP, "--M  ");
    }
    if (pose->fno_x10 > 0u) {
        p2 = fvp_append_str(c->line2, p2, NATV_LINE_CAP, "F/");
        p2 = fvp_append_fixed1(c->line2, p2, NATV_LINE_CAP, (fvp_i32)pose->fno_x10, 0);
    } else {
        p2 = fvp_append_str(c->line2, p2, NATV_LINE_CAP, "F/--");
    }
    if (pose->lens_src == FVP_LENS_SRC_VINTAGE) {
        (void)fvp_append_str(c->line2, p2, NATV_LINE_CAP, " *VL");
    }

    /* line3: Destination IP:PORT + TX Hz (or RO/Log status) */
    fvp_u32 p3 = 0u;
    if (mode == FVP_MODE_FREED_LAN || mode == FVP_MODE_FREED_AND_LOG) {
        p3 = fvp_append_ipv4(c->line3, p3, NATV_LINE_CAP, active_ip_be32);
        p3 = fvp_append_ch(c->line3, p3, NATV_LINE_CAP, ':');
        p3 = fvp_append_u32(c->line3, p3, NATV_LINE_CAP, cfg ? (fvp_u32)cfg->dst_port : FVP_FREED_DEFAULT_PORT);
        p3 = fvp_append_ch(c->line3, p3, NATV_LINE_CAP, ' ');
        p3 = fvp_append_u32(c->line3, p3, NATV_LINE_CAP, cfg ? (fvp_u32)cfg->tx_hz : FVP_FREED_DEFAULT_HZ);
        (void)fvp_append_str(c->line3, p3, NATV_LINE_CAP, "HZ");
    } else if (mode == FVP_MODE_CAMDKIT_ONLY) {
        p3 = fvp_append_str(c->line3, p3, NATV_LINE_CAP, pose->rec_active ? "REC LOG " : "ARMED * LOG ");
        p3 = fvp_append_u32(c->line3, p3, NATV_LINE_CAP, log_count);
        (void)fvp_append_str(c->line3, p3, NATV_LINE_CAP, "F * 0 WIFI");
    } else {
        p3 = fvp_append_str(c->line3, p3, NATV_LINE_CAP, "CAM ");
        p3 = fvp_append_u32(c->line3, p3, NATV_LINE_CAP, cfg ? (fvp_u32)cfg->cam_id : 0u);
        p3 = fvp_append_str(c->line3, p3, NATV_LINE_CAP, " * RO * TX ");
        (void)fvp_append_u32(c->line3, p3, NATV_LINE_CAP, pkts_sent);
    }

    natv_copy_str(c->hints, NATV_HINTS_CAP, "[CTR] TARE  [MENU] PILL");
    c->prog_cur = pkts_sent;
    c->prog_max = log_count;
}

static inline void fvp_build_pill_text(char out[NATV_PILL_TEXT_CAP], fvp_u32 mode,
                                       const struct fvp_config *cfg, fvp_u32 rec_active) {
    fvp_u32 p = 0u;
    if (mode == FVP_MODE_FREED_LAN || mode == FVP_MODE_FREED_AND_LOG) {
        p = fvp_append_str(out, p, NATV_PILL_TEXT_CAP, "FREED ");
        p = fvp_append_u32(out, p, NATV_PILL_TEXT_CAP, cfg ? (fvp_u32)cfg->tx_hz : FVP_FREED_DEFAULT_HZ);
        p = fvp_append_str(out, p, NATV_PILL_TEXT_CAP, "HZ :");
        (void)fvp_append_u32(out, p, NATV_PILL_TEXT_CAP, cfg ? (fvp_u32)cfg->dst_port : FVP_FREED_DEFAULT_PORT);
    } else if (mode == FVP_MODE_CAMDKIT_ONLY) {
        (void)fvp_append_str(out, 0u, NATV_PILL_TEXT_CAP, rec_active ? "CAMDKIT * REC" : "CAMDKIT * ARMED");
    } else {
        (void)fvp_append_str(out, 0u, NATV_PILL_TEXT_CAP, "VP TELEM * RO");
    }
}

#endif /* WAVE43_FREED_VP_CORE_H */
