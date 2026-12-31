/*
 * usb_ssd_rec_core.h — Wave 47/48 Portable Core for Direct External USB-C SSD Movie Recording
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53 & Host Tests
 *
 * Pure freestanding C11 (0 libc, 0 FP/SIMD, 0 ADRP/ABS64, 0 NAND, 0 NVRAM, 0 /tmp/):
 *   - Movie-only Fsys path router: rewrites <sd_drv>:/PRIVATE/M4ROOT/... (and <sd_drv>:/M4ROOT/...)
 *     to <ssd_drv>:/... while strictly protecting DCIM stills, CINEMALAB configs, AVF_INFO,
 *     PRIVATE/SONY, PRIVATE/DATABASE, and /dev/nflash* NAND paths.
 *   - Verified Ver. 2.01 FSYSDRIVEINFO (+0x58 transfer rate Mbps, +0x5C fs_type == 4 exFAT)
 *     and FSYSFREESPACE (0x34 B) decoders matching libInfraFsys.so & libmpr.so RateCheck.
 *   - Verified Ver. 2.01 Cypress CCG3 ("Beets") USB-PD / VBUS Source role constants & line-by-line
 *     newest-snapshot-wins Beets status + OCP parser, /proc/modules whole-token parser, and
 *     /sys/bus/usb/devices + /sys/block/sd* parsers.
 *   - Anti-dedup deterministic sequential benchmark pattern + integer MB/s.tenths math
 *     + REC-active / Safe-Eject state guards + freestanding HUD string formatters.
 */
#ifndef A7CII_USB_SSD_REC_CORE_H
#define A7CII_USB_SSD_REC_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  ussd_u8;
typedef uint16_t ussd_u16;
typedef uint32_t ussd_u32;
typedef uint64_t ussd_u64;

/* Identity & Bus Constants */
#define USB_SSD_MAGIC               0x55535344u /* 'USSD' */
#define USB_SSD_VERSION             1u
#define USB_SSD_UX_SRC              62u         /* Strictly unused across all Waves 1..46 (RS Lab = 61u) */
#define USB_SSD_NROWS               5u

/* 5 Radio Choices (aliases 2299..2303 from sole-owned dead owner 0x0221 r[0..4]) */
#define USB_SSD_MODE_OFF            0u /* Off (Internal SD) */
#define USB_SSD_MODE_PROBE          1u /* Probe USB-C SSD */
#define USB_SSD_MODE_BENCH          2u /* Mount & Bench SSD */
#define USB_SSD_MODE_REC            3u /* Movie Rec -> SSD */
#define USB_SSD_MODE_EJECT          4u /* Safe Eject SSD */

/* Explicit Status & Error Codes */
#define USB_SSD_ERR_OK              0u
#define USB_SSD_ERR_REC_ACTIVE      1u
#define USB_SSD_ERR_BAD_SYSMODE     2u
#define USB_SSD_ERR_BAD_ALIAS       3u
#define USB_SSD_ERR_BUSY            4u
#define USB_SSD_ERR_NO_FSYS         5u
#define USB_SSD_ERR_NO_MPR          6u
#define USB_SSD_ERR_NO_SSD          7u
#define USB_SSD_ERR_MOUNT_FAIL      8u
#define USB_SSD_ERR_NOT_EXFAT       9u
#define USB_SSD_ERR_LOW_SPACE       10u
#define USB_SSD_ERR_RO_MEDIA        11u
#define USB_SSD_ERR_BENCH_IO        12u
#define USB_SSD_ERR_BENCH_VERIFY    13u
#define USB_SSD_ERR_HOOK_FAIL       14u
#define USB_SSD_ERR_UNMOUNT_FAIL    15u

/* Verified Ver. 2.01 PrFILE2 / libInfraFsys.so / libmpr.so Constants */
#define USB_SSD_FSYS_DRVINFO_BYTES  0x7Cu       /* libInfraFsys.so @ 0x31eb0 / 0x2d6e8 */
#define USB_SSD_FSYS_DRVINFO_RATE   0x58u       /* u32 Mbps at +0x58 (libmpr.so 0x1058bc) */
#define USB_SSD_FSYS_DRVINFO_FSTYPE 0x5Cu       /* u16 fs_type at +0x5C (4 = exFAT) */
#define USB_SSD_FS_EXFAT            4u
#define USB_SSD_FSYS_FREE_WORDS     14u         /* 0x34 B = 13 u32s -> 14 u32 safe buffer */
#define USB_SSD_RATE_FLOOR_MBPS     1024u       /* 0x400 > 600 Mbps All-I, 0 collision w/ sd_speed_unlock */
#define USB_SSD_MIN_FREE_MB         256u        /* Minimum 256 MiB free required to arm SSD movie rec */

/* Verified Ver. 2.01 usb_buspwr.ko & usb_beets.ko (Cypress CCG3 0x1D0711AD) Constants
 *   - /dev/usb/buspwr open/release return 0 unconditionally (concurrent-open safe).
 *   - ioctl 0xf20d (by-value arg 1 or 2) -> usb_buspwric_SetPortRole (mutex_lock g_beets+0x90):
 *       role=2 -> Beets HPI 0x0b(0), 0x0c({1,0,0,0} = Source 5V/900mA max w/ HW OCP), 0x0b(1)
 *       role=1 -> Beets HPI 0x0b(0), 0x0c({2,0,1,2} = stock DRP / default Sink), 0x0b(1)
 *   - ioctl 0xf20e (u32 *out via __arch_copy_to_user) -> usb_buspwric_GetTypeCCurrent (0..3).
 *   - NEVER call ioctl 0xf20a (raw kernel pointer write without copy_to_user!).
 */
#define USB_SSD_BUSPWR_IOCTL_SET_ROLE 0x0000F20Du
#define USB_SSD_BUSPWR_IOCTL_GET_CUR  0x0000F20Eu
#define USB_SSD_PORT_ROLE_RESTORE_DRP 1u
#define USB_SSD_PORT_ROLE_HOST_SOURCE 2u

#define USB_SSD_TYPEC_CUR_NONE        0u /* Disconnected */
#define USB_SSD_TYPEC_CUR_DEFAULT     1u /* Connected: Source 5V/900mA or Default USB */
#define USB_SSD_TYPEC_CUR_1500MA      2u /* Sink 1.5A */
#define USB_SSD_TYPEC_CUR_3000MA      3u /* Sink 3.0A */
#define USB_SSD_SOURCE_MAX_MA         900u /* fw2_normal_cfg.cyacd Source PDO[3] HW OCP cap */

/* Host / VBUS Activation Status */
#define USB_SSD_HOST_ACT_IDLE         0u /* Not attempted */
#define USB_SSD_HOST_ACT_OK           1u /* VBUS Source (0xf20d,2) + UsbIfWrapper::StartHost(0) OK */
#define USB_SSD_HOST_ACT_VBUS_ONLY    2u /* VBUS Source active (Host already active or PM fallback) */
#define USB_SSD_HOST_ACT_BUSY         3u /* OTG busy (active PC Gadget) — untouched */
#define USB_SSD_HOST_ACT_FAIL         4u /* /dev/usb/buspwr or Host activation failed */

/* Bounded USB-C Enumeration Poll Parameters (strictly bounded, zero watchdog risk) */
#define USB_SSD_ENUM_POLL_MS          100u
#define USB_SSD_ENUM_MAX_TICKS        25u  /* 25 x 100 ms = 2.5 s hard ceiling */
#define USB_SSD_ENUM_MAX_NS           2500000000ULL

/* Bounded Sequential Benchmark Parameters (4 MiB = 32 x 128 KiB, zero watchdog risk) */
#define USB_SSD_BENCH_CHUNK_BYTES   131072u     /* 128 KiB (256 x 512 B sectors) */
#define USB_SSD_BENCH_CHUNKS        32u         /* 4 MiB total */
#define USB_SSD_BENCH_TOTAL_BYTES   ((ussd_u64)USB_SSD_BENCH_CHUNK_BYTES * (ussd_u64)USB_SSD_BENCH_CHUNKS)

/* Kernel Module Bitmask (/proc/modules) */
#define USB_SSD_KMOD_XHCI           (1u << 0)
#define USB_SSD_KMOD_XHCI_PLAT      (1u << 1)
#define USB_SSD_KMOD_SCSI_MOD       (1u << 2)
#define USB_SSD_KMOD_SD_MOD         (1u << 3)
#define USB_SSD_KMOD_USB_STORAGE    (1u << 4)
#define USB_SSD_KMOD_USB_BEETS      (1u << 5)
#define USB_SSD_KMOD_ALL_MSC        (USB_SSD_KMOD_XHCI | USB_SSD_KMOD_SCSI_MOD | USB_SSD_KMOD_SD_MOD | USB_SSD_KMOD_USB_STORAGE)

/* USB-PD ("Beets") Role Enums */
#define USB_SSD_ROLE_UNKNOWN        0u
#define USB_SSD_ROLE_UFP_DEVICE     1u
#define USB_SSD_ROLE_DFP_HOST       2u

#define USB_SSD_PWR_UNKNOWN         0u
#define USB_SSD_PWR_SINK            1u
#define USB_SSD_PWR_SOURCE          2u

/* Benchmark Speed Tier Ratings */
#define USB_SSD_TIER_SLOW           0u /* < 20.0 MB/s */
#define USB_SSD_TIER_USB2_100M      1u /* >= 20.0 MB/s */
#define USB_SSD_TIER_4K60_200M      2u /* >= 40.0 MB/s */
#define USB_SSD_TIER_ALLI_600M      3u /* >= 100.0 MB/s */

#define USB_SSD_PATH_CAP            256u

struct usb_ssd_probe_info {
    ussd_u32 kmod_mask;
    ussd_u32 usb_speed_mbps;    /* 5000 = USB 3.2 Gen 1, 480 = USB 2.0, 12 = FS, 0 = none */
    ussd_u32 usb_vid;
    ussd_u32 usb_pid;
    ussd_u32 usb_msc_found;     /* 1 if bInterfaceClass == 08 detected */
    ussd_u32 usb_uas_cap;       /* 1 if bInterfaceProtocol == 62 detected */
    ussd_u32 usb_max_ma;        /* bMaxPower in mA */
    ussd_u32 blk_found;         /* 1 if /sys/block/sd[a-d] with size > 0 found */
    ussd_u32 blk_idx;           /* 0='a'..3='d' */
    ussd_u32 blk_ro;            /* 1 if /sys/block/sdX/ro != 0 */
    ussd_u32 blk_sec_sz;        /* queue/logical_block_size (usually 512 or 4096) */
    ussd_u64 blk_sectors;       /* /sys/block/sdX/size (Linux 512-byte sectors) */
    ussd_u32 blk_cap_gb;        /* Capacity in GiB */
    ussd_u32 beets_connected;
    ussd_u32 beets_role;        /* USB_SSD_ROLE_* */
    ussd_u32 beets_pwr;         /* USB_SSD_PWR_* */
    ussd_u32 beets_pd;          /* 1 if PowerDelivery -PD- */
    ussd_u32 beets_vbus_mv;
    ussd_u32 beets_vbus_ma;
    ussd_u32 beets_typec_cur;   /* ioctl 0xf20e: USB_SSD_TYPEC_CUR_* */
    ussd_u32 beets_ocp_trip;    /* 1 if Over Current / OCP/OVP Port Disable observed */
    ussd_u32 host_act_state;    /* USB_SSD_HOST_ACT_* */
    ussd_u32 vbus_source_on;    /* 1 if we currently hold 0xf20d role=2 (5V Source) active */
    char     blk_dev[16];       /* e.g. "/dev/sda" */
    char     blk_model[24];     /* Sanitized ASCII model string */
};

/* ------------------------------------------------------------------ Character & String Helpers */

static inline char ussd_to_upper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

static inline int ussd_is_sep(char c) {
    return (c == '/' || c == '\\') ? 1 : 0;
}

static inline char ussd_norm_drv(int c) {
    char u = ussd_to_upper((char)(c & 0xFF));
    return (u >= 'A' && u <= 'Z') ? u : '\0';
}

static inline int ussd_ci_eq_n(const char *s, const char *lit, ussd_u32 n) {
    for (ussd_u32 i = 0u; i < n; i++) {
        if (s[i] == '\0') return 0;
        if (ussd_to_upper(s[i]) != ussd_to_upper(lit[i])) return 0;
    }
    return 1;
}

static inline int ussd_match_seg_ci(const char *p, const char *seg, ussd_u32 seg_len, const char **out_next) {
    if (!ussd_ci_eq_n(p, seg, seg_len)) return 0;
    char tail = p[seg_len];
    if (tail == '\0' || ussd_is_sep(tail)) {
        if (out_next) *out_next = p + seg_len;
        return 1;
    }
    return 0;
}

static inline ussd_u32 ussd_append_char(char *dst, ussd_u32 cap, ussd_u32 pos, char c) {
    if (!dst || cap == 0u) return 0u;
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos] = '\0';
    }
    return pos;
}

static inline ussd_u32 ussd_append_str(char *dst, ussd_u32 cap, ussd_u32 pos, const char *s) {
    if (!dst || cap == 0u || !s) return pos;
    while (*s != '\0' && pos + 1u < cap) {
        dst[pos++] = *s++;
    }
    if (pos < cap) dst[pos] = '\0';
    return pos;
}

static inline ussd_u32 ussd_append_u32(char *dst, ussd_u32 cap, ussd_u32 pos, ussd_u32 v) {
    char tmp[12];
    ussd_u32 n = 0u;
    do {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v != 0u && n < 12u);
    while (n > 0u) {
        pos = ussd_append_char(dst, cap, pos, tmp[--n]);
    }
    return pos;
}

static inline ussd_u32 ussd_append_hex4(char *dst, ussd_u32 cap, ussd_u32 pos, ussd_u32 v) {
    static const char k_hex[] = "0123456789ABCDEF";
    for (int sh = 12; sh >= 0; sh -= 4) {
        pos = ussd_append_char(dst, cap, pos, k_hex[(v >> (ussd_u32)sh) & 0xFu]);
    }
    return pos;
}

static inline ussd_u32 ussd_append_x10(char *dst, ussd_u32 cap, ussd_u32 pos, ussd_u32 v_x10) {
    pos = ussd_append_u32(dst, cap, pos, v_x10 / 10u);
    pos = ussd_append_char(dst, cap, pos, '.');
    pos = ussd_append_char(dst, cap, pos, (char)('0' + (v_x10 % 10u)));
    return pos;
}

static inline void ussd_sanitize_ascii(char *dst, ussd_u32 cap, const char *src, ussd_u32 src_len) {
    if (!dst || cap == 0u) return;
    ussd_u32 o = 0u;
    int last_sp = 1;
    for (ussd_u32 i = 0u; i < src_len && src[i] != '\0' && o + 1u < cap; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '\r' || c == '\n') break;
        if (c == ' ' || c == '\t') {
            if (!last_sp) { dst[o++] = ' '; last_sp = 1; }
        } else if (c >= 0x21u && c <= 0x7Eu) {
            dst[o++] = (char)c;
            last_sp = 0;
        }
    }
    while (o > 0u && dst[o - 1u] == ' ') o--;
    dst[o] = '\0';
}

/* ------------------------------------------------------------------ Strict Movie-Only Path Router */

/*
 * Rewrite ONLY Sony movie-recording paths on the internal SD drive to the mounted USB-C SSD drive:
 *   - <sd_drv>:/PRIVATE/M4ROOT[/...]   (XAVC S / HS / S-I MP4, XML, SUB proxies, THMBNL, GENERAL, MEDIAPRO.XML)
 *   - <sd_drv>:/M4ROOT[/...]           (legacy / relative M4ROOT prefix)
 *
 * Strictly NEVER rewrites:
 *   - <sd_drv>:/DCIM/...               (stills .ARW / .JPG remain safely on internal SD)
 *   - <sd_drv>:/PRIVATE/CINEMALAB/...  (user configs, LUTs, presets remain on internal SD)
 *   - <sd_drv>:/PRIVATE/SONY/...       (Sony SD metadata)
 *   - <sd_drv>:/PRIVATE/DATABASE/...   (Sony internal DB)
 *   - <sd_drv>:/AVF_INFO/...           (AVCHD / stills DB)
 *   - /dev/nflash* or any non-SD drive letter
 *
 * Returns 1 if rewritten into dst_buf (NUL-terminated), 0 if untouched (caller must use original path).
 */
static inline int usb_ssd_route_movie_path(const char *src_path,
                                           char sd_drv,
                                           char ssd_drv,
                                           int active,
                                           char *dst_buf,
                                           ussd_u32 dst_cap) {
    if (!active || !src_path || !dst_buf || dst_cap < 10u) return 0;
    char sd  = ussd_norm_drv((int)sd_drv);
    char ssd = ussd_norm_drv((int)ssd_drv);
    if (sd == '\0' || ssd == '\0' || sd == ssd) return 0;

    if (ussd_to_upper(src_path[0]) != sd || src_path[1] != ':' || !ussd_is_sep(src_path[2])) {
        return 0;
    }

    /* Skip leading separator(s) after "X:" */
    const char *p = src_path + 3;
    while (ussd_is_sep(*p)) p++;

    int matched = 0;
    const char *after = (const char *)0;
    if (ussd_match_seg_ci(p, "M4ROOT", 6u, &after)) {
        matched = 1;
    } else if (ussd_match_seg_ci(p, "PRIVATE", 7u, &after)) {
        const char *q = after;
        while (ussd_is_sep(*q)) q++;
        if (ussd_match_seg_ci(q, "M4ROOT", 6u, (const char **)0)) {
            matched = 1;
        }
    }

    if (!matched) return 0;

    /* Reject any ".." path traversal component anywhere after "X:/" (fail-closed!) */
    for (const char *s = src_path + 3; *s != '\0'; ) {
        while (ussd_is_sep(*s)) s++;
        if (*s == '\0') break;
        const char *seg = s;
        while (*s != '\0' && !ussd_is_sep(*s)) s++;
        if ((s - seg) == 2 && seg[0] == '.' && seg[1] == '.') {
            return 0;
        }
    }

    /* Copy full path safely with only drive letter swapped to ssd */
    ussd_u32 len = 0u;
    while (src_path[len] != '\0') {
        if (len + 1u >= dst_cap) {
            dst_buf[0] = '\0';
            return 0; /* Fail-closed on path overflow */
        }
        dst_buf[len] = src_path[len];
        len++;
    }
    dst_buf[0] = ssd;
    dst_buf[len] = '\0';
    return 1;
}

static inline ussd_u8 usb_ssd_route_drive_letter(ussd_u8 req_drv, char sd_drv, char ssd_drv, int active) {
    if (!active) return req_drv;
    char sd  = ussd_norm_drv((int)sd_drv);
    char ssd = ussd_norm_drv((int)ssd_drv);
    if (sd == '\0' || ssd == '\0' || sd == ssd) return req_drv;
    if (ussd_norm_drv((int)req_drv) == sd) return (ussd_u8)ssd;
    return req_drv;
}

/* ------------------------------------------------------------------ Ver. 2.01 PrFILE2 Struct Decoders */

static inline ussd_u16 ussd_rd_le16(const ussd_u8 *p) {
    return (ussd_u16)((ussd_u16)p[0] | ((ussd_u16)p[1] << 8u));
}

static inline ussd_u32 ussd_rd_le32(const ussd_u8 *p) {
    return (ussd_u32)p[0] |
           ((ussd_u32)p[1] << 8u) |
           ((ussd_u32)p[2] << 16u) |
           ((ussd_u32)p[3] << 24u);
}

static inline void ussd_wr_le32(ussd_u8 *p, ussd_u32 v) {
    p[0] = (ussd_u8)(v & 0xFFu);
    p[1] = (ussd_u8)((v >> 8u) & 0xFFu);
    p[2] = (ussd_u8)((v >> 16u) & 0xFFu);
    p[3] = (ussd_u8)((v >> 24u) & 0xFFu);
}

static inline ussd_u16 usb_ssd_drvinfo_fstype(const ussd_u8 *drvinfo_7c) {
    if (!drvinfo_7c) return 0u;
    return ussd_rd_le16(drvinfo_7c + USB_SSD_FSYS_DRVINFO_FSTYPE);
}

static inline ussd_u32 usb_ssd_drvinfo_rate(const ussd_u8 *drvinfo_7c) {
    if (!drvinfo_7c) return 0u;
    return ussd_rd_le32(drvinfo_7c + USB_SSD_FSYS_DRVINFO_RATE);
}

/*
 * Ensure verified exFAT writable USB-C SSD passes Sony's RateCheck::GetMediaTransferRateInh
 * (libmpr.so @ 0x1056d0) and appFw Gate 2 (0x3551a9c) cleanly without touching sd_speed_unlock sites.
 * Returns 1 if fs_type == exFAT (4) and writable, 0 otherwise.
 */
static inline int usb_ssd_patch_drive_info(ussd_u8 *drvinfo_7c, ussd_u32 rate_floor_mbps, int ssd_is_ro) {
    if (!drvinfo_7c) return 0;
    ussd_u16 fstype = usb_ssd_drvinfo_fstype(drvinfo_7c);
    if (fstype != USB_SSD_FS_EXFAT || ssd_is_ro) {
        return 0;
    }
    ussd_u32 cur_rate = usb_ssd_drvinfo_rate(drvinfo_7c);
    if (cur_rate < rate_floor_mbps) {
        ussd_wr_le32(drvinfo_7c + USB_SSD_FSYS_DRVINFO_RATE, rate_floor_mbps);
    }
    return 1;
}

/*
 * Exact Ver. 2.01 libInfraFsys.so @ 0x34f64..0x34f88 FSYSFREESPACE (0x34 B) byte calculation:
 *   info[3] (+0x0C) = free clusters low
 *   info[4] (+0x10) = extra free clusters when info[5] (+0x14) > 1
 *   info[6] (+0x18) = sectors per cluster
 *   info[7] (+0x1C) = bytes per sector
 */
static inline ussd_u64 usb_ssd_calc_free_bytes(const ussd_u32 info[USB_SSD_FSYS_FREE_WORDS]) {
    if (!info) return 0ULL;
    ussd_u32 spc = info[6];
    ussd_u32 bps = info[7];
    if (spc == 0u || bps == 0u || bps > 65536u || spc > 65536u) return 0ULL;
    ussd_u64 cl_bytes = (ussd_u64)spc * (ussd_u64)bps;
    ussd_u64 free_cl  = (ussd_u64)info[3] + ((info[5] > 1u) ? (ussd_u64)info[4] : 0ULL);
    if (cl_bytes != 0ULL && free_cl > (0xFFFFFFFFFFFFFFFFULL / cl_bytes)) {
        return 0xFFFFFFFFFFFFFFFFULL;
    }
    return free_cl * cl_bytes;
}

static inline ussd_u32 usb_ssd_bytes_to_mb(ussd_u64 bytes) {
    ussd_u64 mb = bytes >> 20u;
    return (mb > 0xFFFFFFFFULL) ? 0xFFFFFFFFu : (ussd_u32)mb;
}

static inline ussd_u32 usb_ssd_bytes_to_gb(ussd_u64 bytes) {
    ussd_u64 gb = bytes >> 30u;
    return (gb > 0xFFFFFFFFULL) ? 0xFFFFFFFFu : (ussd_u32)gb;
}

static inline ussd_u32 usb_ssd_sectors_to_gb(ussd_u64 sectors_512b) {
    /* Linux /sys/block/sdX/size is ALWAYS in 512-byte sectors -> GiB = sectors >> 21 */
    ussd_u64 gb = sectors_512b >> 21u;
    return (gb > 0xFFFFFFFFULL) ? 0xFFFFFFFFu : (ussd_u32)gb;
}

/* ------------------------------------------------------------------ Numeric & Sysfs/Proc Parsers */

static inline ussd_u64 usb_ssd_parse_u64_dec(const char *s, ussd_u32 len) {
    if (!s) return 0ULL;
    ussd_u32 i = 0u;
    while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
    ussd_u64 v = 0ULL;
    while (i < len && s[i] >= '0' && s[i] <= '9') {
        ussd_u32 d = (ussd_u32)(s[i] - '0');
        if (v > (0xFFFFFFFFFFFFFFFFULL - (ussd_u64)d) / 10ULL) {
            return 0xFFFFFFFFFFFFFFFFULL;
        }
        v = v * 10ULL + (ussd_u64)d;
        i++;
    }
    return v;
}

static inline ussd_u32 usb_ssd_parse_u32_dec(const char *s, ussd_u32 len) {
    ussd_u64 v = usb_ssd_parse_u64_dec(s, len);
    return (v > 0xFFFFFFFFULL) ? 0xFFFFFFFFu : (ussd_u32)v;
}

static inline ussd_u32 usb_ssd_parse_u32_hex(const char *s, ussd_u32 len) {
    if (!s) return 0u;
    ussd_u32 i = 0u;
    while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
    if (i + 1u < len && s[i] == '0' && (s[i + 1u] == 'x' || s[i + 1u] == 'X')) i += 2u;
    ussd_u32 v = 0u;
    while (i < len) {
        char c = s[i];
        ussd_u32 d;
        if (c >= '0' && c <= '9') d = (ussd_u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (ussd_u32)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (ussd_u32)(c - 'A' + 10);
        else break;
        v = (v << 4u) | d;
        i++;
    }
    return v;
}

/* Parse /proc/modules using strict line-start whole-token matching (usb_storage != usbg_storage!) */
static inline ussd_u32 usb_ssd_parse_proc_modules(const char *buf, ussd_u32 len) {
    if (!buf || len == 0u) return 0u;
    ussd_u32 mask = 0u;
    ussd_u32 i = 0u;
    while (i < len) {
        ussd_u32 start = i;
        while (i < len && buf[i] != ' ' && buf[i] != '\t' && buf[i] != '\n' && buf[i] != '\r') i++;
        ussd_u32 tok_len = i - start;
        const char *tok = buf + start;
        if (tok_len == 8u  && ussd_ci_eq_n(tok, "xhci_hcd", 8u))            mask |= USB_SSD_KMOD_XHCI;
        else if (tok_len == 13u && ussd_ci_eq_n(tok, "xhci_plat_hcd", 13u)) mask |= USB_SSD_KMOD_XHCI_PLAT;
        else if (tok_len == 8u  && ussd_ci_eq_n(tok, "scsi_mod", 8u))       mask |= USB_SSD_KMOD_SCSI_MOD;
        else if (tok_len == 6u  && ussd_ci_eq_n(tok, "sd_mod", 6u))         mask |= USB_SSD_KMOD_SD_MOD;
        else if (tok_len == 11u && ussd_ci_eq_n(tok, "usb_storage", 11u))   mask |= USB_SSD_KMOD_USB_STORAGE;
        else if (tok_len == 9u  && ussd_ci_eq_n(tok, "usb_beets", 9u))      mask |= USB_SSD_KMOD_USB_BEETS;
        while (i < len && buf[i] != '\n') i++;
        if (i < len && buf[i] == '\n') i++;
    }
    return mask;
}

static inline int ussd_find_sub(const char *buf, ussd_u32 len, const char *needle, ussd_u32 nlen, ussd_u32 *out_pos) {
    if (!buf || !needle || nlen == 0u || len < nlen) return 0;
    for (ussd_u32 i = 0u; i + nlen <= len; i++) {
        ussd_u32 j = 0u;
        while (j < nlen && buf[i + j] == needle[j]) j++;
        if (j == nlen) {
            if (out_pos) *out_pos = i;
            return 1;
        }
    }
    return 0;
}

/*
 * Parse "USB Beets IF Driver:" status lines from kernel log tail (after writing '3' & '4'
 * to /proc/udm/usb_beets). Scans line-by-line chronologically so the NEWEST snapshot wins,
 * resets stale fields on new "Connected with " / "Disconnected" markers, detects HW OCP/OVP
 * trips, and avoids clobbering Source 5000mV/900mA with cmd '4' GetReceivingPower 0mV/0mA.
 */
static inline void usb_ssd_parse_beets_text(const char *buf, ussd_u32 len, struct usb_ssd_probe_info *out) {
    if (!buf || len == 0u || !out) return;
    ussd_u32 i = 0u;
    while (i < len) {
        ussd_u32 ls = i;
        while (i < len && buf[i] != '\n' && buf[i] != '\r') i++;
        ussd_u32 ll = i - ls;
        const char *ln = buf + ls;
        ussd_u32 pos = 0u;

        if (ll > 0u) {
            if (ussd_find_sub(ln, ll, "Over Current Detected", 21u, &pos) ||
                ussd_find_sub(ln, ll, "OCP/OVP Port Disable", 20u, &pos)) {
                out->beets_ocp_trip = 1u;
            }
            if (ussd_find_sub(ln, ll, "Connected with ", 15u, &pos)) {
                out->beets_connected = 1u;
                out->beets_role      = USB_SSD_ROLE_UNKNOWN;
                out->beets_pwr       = USB_SSD_PWR_UNKNOWN;
                out->beets_pd        = 0u;
                out->beets_vbus_mv   = 0u;
                out->beets_vbus_ma   = 0u;
                out->beets_ocp_trip  = 0u;
            } else if (ussd_find_sub(ln, ll, "USB Beets IF Driver: Disconnected", 33u, &pos) ||
                       ussd_find_sub(ln, ll, "Disconnected", 12u, &pos)) {
                out->beets_connected = 0u;
                out->beets_role      = USB_SSD_ROLE_UNKNOWN;
                out->beets_pwr       = USB_SSD_PWR_UNKNOWN;
                out->beets_pd        = 0u;
                out->beets_vbus_mv   = 0u;
                out->beets_vbus_ma   = 0u;
            }
            if (ussd_find_sub(ln, ll, "Data Role : DFP", 15u, &pos)) {
                out->beets_role      = USB_SSD_ROLE_DFP_HOST;
                out->beets_connected = 1u;
            } else if (ussd_find_sub(ln, ll, "Data Role : UFP", 15u, &pos)) {
                out->beets_role      = USB_SSD_ROLE_UFP_DEVICE;
                out->beets_connected = 1u;
            }
            if (ussd_find_sub(ln, ll, "Power Role : Source (", 21u, &pos)) {
                out->beets_pwr       = USB_SSD_PWR_SOURCE;
                out->beets_connected = 1u;
                ussd_u32 p = pos + 21u;
                out->beets_vbus_mv = usb_ssd_parse_u32_dec(ln + p, ll - p);
                ussd_u32 slash = 0u;
                if (ussd_find_sub(ln + p, ll - p, "/", 1u, &slash)) {
                    ussd_u32 p2 = p + slash + 1u;
                    out->beets_vbus_ma = usb_ssd_parse_u32_dec(ln + p2, ll - p2);
                }
            } else if (ussd_find_sub(ln, ll, "Power Role : Sink (", 19u, &pos)) {
                out->beets_pwr       = USB_SSD_PWR_SINK;
                out->beets_connected = 1u;
                ussd_u32 p = pos + 19u;
                out->beets_vbus_mv = usb_ssd_parse_u32_dec(ln + p, ll - p);
                ussd_u32 slash = 0u;
                if (ussd_find_sub(ln + p, ll - p, "/", 1u, &slash)) {
                    ussd_u32 p2 = p + slash + 1u;
                    out->beets_vbus_ma = usb_ssd_parse_u32_dec(ln + p2, ll - p2);
                }
            }
            if (ussd_find_sub(ln, ll, "PowerDelivery -PD-", 18u, &pos)) {
                out->beets_pd = 1u;
            }
            if (ussd_find_sub(ln, ll, "VBUS voltage = ", 15u, &pos)) {
                ussd_u32 p = pos + 15u;
                ussd_u32 mv = usb_ssd_parse_u32_dec(ln + p, ll - p);
                if (mv > 0u) {
                    out->beets_vbus_mv = mv;
                    ussd_u32 curp = 0u;
                    if (ussd_find_sub(ln + p, ll - p, "current = ", 10u, &curp)) {
                        ussd_u32 p2 = p + curp + 10u;
                        out->beets_vbus_ma = usb_ssd_parse_u32_dec(ln + p2, ll - p2);
                    }
                }
            }
        }
        while (i < len && (buf[i] == '\n' || buf[i] == '\r')) i++;
    }
}

/* ------------------------------------------------------------------ Sequential Benchmark & Math */

/* Deterministic non-zero anti-deduplication payload for sequential write/verify benchmark */
static inline void usb_ssd_bench_fill_pattern(ussd_u8 *buf, ussd_u32 len, ussd_u32 chunk_idx) {
    if (!buf || len == 0u) return;
    ussd_u32 state = 0x55535344u ^ (chunk_idx * 0x9E3779B1u);
    ussd_u32 i = 0u;
    while (i + 4u <= len) {
        state ^= (state << 13u);
        state ^= (state >> 17u);
        state ^= (state << 5u);
        ussd_u32 word = state ^ (i * 0x01010101u) ^ 0xA55A3CC3u;
        buf[i + 0u] = (ussd_u8)(word & 0xFFu);
        buf[i + 1u] = (ussd_u8)((word >> 8u) & 0xFFu);
        buf[i + 2u] = (ussd_u8)((word >> 16u) & 0xFFu);
        buf[i + 3u] = (ussd_u8)((word >> 24u) & 0xFFu);
        i += 4u;
    }
    while (i < len) {
        buf[i] = (ussd_u8)((chunk_idx + i) ^ 0x5Au);
        i++;
    }
}

static inline int usb_ssd_bench_verify_pattern(const ussd_u8 *buf, ussd_u32 len, ussd_u32 chunk_idx) {
    if (!buf || len == 0u) return 0;
    ussd_u32 state = 0x55535344u ^ (chunk_idx * 0x9E3779B1u);
    ussd_u32 i = 0u;
    while (i + 4u <= len) {
        state ^= (state << 13u);
        state ^= (state >> 17u);
        state ^= (state << 5u);
        ussd_u32 word = state ^ (i * 0x01010101u) ^ 0xA55A3CC3u;
        if (buf[i + 0u] != (ussd_u8)(word & 0xFFu) ||
            buf[i + 1u] != (ussd_u8)((word >> 8u) & 0xFFu) ||
            buf[i + 2u] != (ussd_u8)((word >> 16u) & 0xFFu) ||
            buf[i + 3u] != (ussd_u8)((word >> 24u) & 0xFFu)) {
            return 0;
        }
        i += 4u;
    }
    while (i < len) {
        if (buf[i] != (ussd_u8)((chunk_idx + i) ^ 0x5Au)) return 0;
        i++;
    }
    return 1;
}

/*
 * Pure-integer throughput in tenths of decimal MB/s (e.g. 2453 == 245.3 MB/s):
 *   MB/s = bytes / (elapsed_ns * 1e-9) / 1e6 = (bytes * 1000) / elapsed_ns
 *   MB/s * 10 = (bytes * 10000) / elapsed_ns
 */
static inline ussd_u32 usb_ssd_bench_mbps_x10(ussd_u64 total_bytes, ussd_u64 elapsed_ns) {
    if (total_bytes == 0ULL || elapsed_ns == 0ULL) return 0u;
    ussd_u64 num;
    if (total_bytes > (0xFFFFFFFFFFFFFFFFULL / 10000ULL)) {
        num = (total_bytes / elapsed_ns) * 10000ULL;
    } else {
        num = (total_bytes * 10000ULL) / elapsed_ns;
    }
    return (num > 0xFFFFFFFFULL) ? 0xFFFFFFFFu : (ussd_u32)num;
}

static inline ussd_u32 usb_ssd_bench_tier(ussd_u32 mbps_x10) {
    if (mbps_x10 >= 1000u) return USB_SSD_TIER_ALLI_600M; /* >= 100.0 MB/s (75 MB/s All-I + headroom) */
    if (mbps_x10 >= 400u)  return USB_SSD_TIER_4K60_200M; /* >= 40.0 MB/s (25 MB/s 4K60 + headroom) */
    if (mbps_x10 >= 200u)  return USB_SSD_TIER_USB2_100M; /* >= 20.0 MB/s (12.5 MB/s 100M) */
    return USB_SSD_TIER_SLOW;
}

/* ------------------------------------------------------------------ Safety Guards & HUD Formatting */

/* Strictly block mode switching, disarm, or Safe Eject while any recording is active or unflushed! */
static inline ussd_u32 usb_ssd_check_transition_safe(ussd_u32 target_mode,
                                                     ussd_u32 rec_status,
                                                     ussd_u32 rec_in_flight,
                                                     ussd_u32 sysmode) {
    if (target_mode >= USB_SSD_NROWS) return USB_SSD_ERR_BAD_ALIAS;
    if (rec_status != 0u || rec_in_flight != 0u) return USB_SSD_ERR_REC_ACTIVE;
    if ((target_mode == USB_SSD_MODE_BENCH || target_mode == USB_SSD_MODE_REC) &&
        sysmode != 2u && sysmode != 3u) {
        return USB_SSD_ERR_BAD_SYSMODE;
    }
    return USB_SSD_ERR_OK;
}

/* Format concise persistent NATV corner pill (<= 23 chars, e.g. "SSD 5G 412GB" or "SSD 2.0 412GB") */
static inline void usb_ssd_format_pill(char *dst, ussd_u32 cap, ussd_u32 usb_speed_mbps, ussd_u32 free_gb) {
    if (!dst || cap == 0u) return;
    ussd_u32 p = 0u;
    dst[0] = '\0';
    p = ussd_append_str(dst, cap, p, "SSD ");
    if (usb_speed_mbps >= 5000u)      p = ussd_append_str(dst, cap, p, "5G ");
    else if (usb_speed_mbps >= 480u)  p = ussd_append_str(dst, cap, p, "2.0 ");
    else                              p = ussd_append_str(dst, cap, p, "REC ");
    p = ussd_append_u32(dst, cap, p, free_gb);
    (void)ussd_append_str(dst, cap, p, "GB");
}

/* Format concise benchmark toast (<= 47 chars, e.g. "SSD 248.5MB/s 412GB ALL-I OK") */
static inline void usb_ssd_format_bench_toast(char *dst, ussd_u32 cap, ussd_u32 mbps_x10, ussd_u32 free_gb) {
    if (!dst || cap == 0u) return;
    ussd_u32 p = 0u;
    dst[0] = '\0';
    p = ussd_append_str(dst, cap, p, "SSD ");
    p = ussd_append_x10(dst, cap, p, mbps_x10);
    p = ussd_append_str(dst, cap, p, "MB/s ");
    p = ussd_append_u32(dst, cap, p, free_gb);
    p = ussd_append_str(dst, cap, p, "GB ");
    ussd_u32 tier = usb_ssd_bench_tier(mbps_x10);
    if (tier == USB_SSD_TIER_ALLI_600M)      (void)ussd_append_str(dst, cap, p, "ALL-I OK");
    else if (tier == USB_SSD_TIER_4K60_200M) (void)ussd_append_str(dst, cap, p, "4K60 OK");
    else if (tier == USB_SSD_TIER_USB2_100M) (void)ussd_append_str(dst, cap, p, "USB2 100M");
    else                                     (void)ussd_append_str(dst, cap, p, "SLOW!");
}

/* Format concise live Beets USB-PD / VBUS telemetry line for NATV Probe Card (<= 47 chars) */
static inline void usb_ssd_format_beets_line(char *dst, ussd_u32 cap, const struct usb_ssd_probe_info *pr) {
    if (!dst || cap == 0u) return;
    dst[0] = '\0';
    if (!pr) return;

    ussd_u32 p = 0u;
    if (pr->beets_ocp_trip) {
        (void)ussd_append_str(dst, cap, 0u, "OCP >900MA TRIP! USE PD HUB");
        return;
    }
    if (pr->host_act_state == USB_SSD_HOST_ACT_BUSY) {
        (void)ussd_append_str(dst, cap, 0u, "USB BUSY * UNPLUG PC FIRST");
        return;
    }
    if (pr->beets_pwr == USB_SSD_PWR_SOURCE || pr->beets_pwr == USB_SSD_PWR_SINK) {
        if (pr->beets_role == USB_SSD_ROLE_DFP_HOST)        p = ussd_append_str(dst, cap, p, "DFP ");
        else if (pr->beets_role == USB_SSD_ROLE_UFP_DEVICE) p = ussd_append_str(dst, cap, p, "UFP ");
        p = ussd_append_str(dst, cap, p, (pr->beets_pwr == USB_SSD_PWR_SOURCE) ? "SRC " : "SNK ");
        if (pr->beets_vbus_mv > 0u) {
            p = ussd_append_u32(dst, cap, p, pr->beets_vbus_mv);
            p = ussd_append_str(dst, cap, p, "mV/");
            p = ussd_append_u32(dst, cap, p, pr->beets_vbus_ma);
            p = ussd_append_str(dst, cap, p, "mA");
        } else {
            p = ussd_append_str(dst, cap, p, (pr->beets_pwr == USB_SSD_PWR_SOURCE) ? "5V/900mA" : "5V");
        }
        if (pr->beets_pd) (void)ussd_append_str(dst, cap, p, " PD");
        return;
    }
    if (pr->vbus_source_on) {
        (void)ussd_append_str(dst, cap, 0u, "HOST VBUS 5V/900mA SRC ON");
        return;
    }
    if (pr->beets_typec_cur == USB_SSD_TYPEC_CUR_3000MA) {
        (void)ussd_append_str(dst, cap, 0u, "TYPE-C 5V/3000mA SINK");
        return;
    }
    if (pr->beets_typec_cur == USB_SSD_TYPEC_CUR_1500MA) {
        (void)ussd_append_str(dst, cap, 0u, "TYPE-C 5V/1500mA SINK");
        return;
    }
    if (pr->beets_typec_cur == USB_SSD_TYPEC_CUR_DEFAULT) {
        (void)ussd_append_str(dst, cap, 0u, "TYPE-C 5V CONNECTED");
        return;
    }
    (void)ussd_append_str(dst, cap, 0u, "PD IDLE * NEED PD HUB >900MA");
}

/* Format explicit actionable toast when no /dev/sd* enumerated after Host/VBUS activation */
static inline void usb_ssd_format_no_ssd_toast(char *dst, ussd_u32 cap, const struct usb_ssd_probe_info *pr) {
    if (!dst || cap == 0u) return;
    dst[0] = '\0';
    if (pr && pr->beets_ocp_trip) {
        (void)ussd_append_str(dst, cap, 0u, "OCP >900MA! USE POWERED PD HUB");
    } else if (pr && pr->host_act_state == USB_SSD_HOST_ACT_BUSY) {
        (void)ussd_append_str(dst, cap, 0u, "USB BUSY * UNPLUG PC CABLE");
    } else {
        (void)ussd_append_str(dst, cap, 0u, "NO SSD * NEED PD HUB FOR >900MA NVME");
    }
}

#ifdef __cplusplus
}
#endif

#endif /* A7CII_USB_SSD_REC_CORE_H */
