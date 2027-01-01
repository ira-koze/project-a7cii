/*
 * raw_video_core.h — Wave 34 Path A: True Continuous 24p Internal Bayer RAW Video
 *                    Shared Freestanding C Core Types, CP Mailbox ABI, /dev/pcidma ABI,
 *                    LJ92 12-Bit Bayer Lossless Codec, MLV v2.0 Block Writer,
 *                    Ring-Buffer Backpressure, and Strict 0-NAND Fsys Path Helpers
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53 NEON + Host x86_64
 *
 * Strictly Volatile RAM-Only (0 NAND, 0 NVRAM, 0 paid Sony licenses, 0 FP-arith, 0 ADRP, 0 LSE).
 */
#ifndef WAVE34_RAW_VIDEO_CORE_H
#define WAVE34_RAW_VIDEO_CORE_H

typedef __UINT8_TYPE__  rv_u8;
typedef __UINT16_TYPE__ rv_u16;
typedef __UINT32_TYPE__ rv_u32;
typedef __UINT64_TYPE__ rv_u64;
typedef __INT16_TYPE__  rv_i16;
typedef __INT32_TYPE__  rv_i32;
typedef __INT64_TYPE__  rv_i64;

/* =========================================================================
 * 1. Ver. 2.01 Shared CP <-> AP Volatile Control Mailbox ABI (128 B @ 0x00116900)
 *    Strictly disjoint from 0x00117000 (ff60p_menu), 0x00116000..0x00116820 (og_multi),
 *    0x00115780..0x001158C0 (menus), and 0x00117380..0x001173C0 (Wake-Heal).
 * ========================================================================= */
#define RAWV_MAGIC             0x56574152u  /* 'RAWV' */
#define RAWV_VERSION           1u
#define RAWV_CP_MBOX_VA        0x00116900u  /* 128 B Strongly-Ordered CP RW scratch */
#define RAWV_CP_MBOX_BYTES     128u
#define RAWV_CP_RX_BASE        0x00C2F5C0u  /* Disjoint CP .text tail (<= 768 B) */
#define RAWV_CP_RX_LIMIT       0x00C2F8C0u
#define RAWV_CP_DRAM_PHYS_HI   0x00000008u  /* PRC_ADDR_TBL[1]: 0x08_xxxxxxxx CP LPDDR4 */
#define RAWV_DMM_KEY_0047      0x00000047u  /* 333 MiB Primary Stills RAW pool (unsplit) */
#define RAWV_DMM_KEY_0039      0x00000039u  /* 102 MiB Stills RAW child pool (live Movie Ver. 2.01) */
#define RAWV_DMM_KEY_000F      0x0000000Fu  /*  80 MiB idle Bank-1 fallback pool */
#define RAWV_DMM_KEY_02AC      0x000002ACu  /*  27 MiB silicon-proven idle Bank-1 pool (0x08_36900000) */
#define RAWV_RING_SLOTS        8u           /* Max lock-free ring slots (auto-scales 8->4->2->1 to fit pool!) */

/* 5-state CP tap control modes + UI Row 5 (Probe Report Toast) */
#define RAWV_MODE_OFF          0u  /* 100% stock transparent passthrough (0 overhead) */
#define RAWV_MODE_PROBE_1F     1u  /* Safe Single-Frame Silicon Gate Probe (auto-disarms) */
#define RAWV_MODE_23K_OG_24P   2u  /* 2.3K 3:2 Open Gate 24p (0x5020 2334x1558, 12b 131 MB/s) */
#define RAWV_MODE_23K_169_24P  3u  /* 2.3K 16:9 Low-RS 24p (0x0b20/0x0ae0 2334x1314, 110 MB/s) */
#define RAWV_MODE_35K_LJ92_24P 4u  /* 3.5K 16:9 24p (0x5002 3504x1972 crop + NEON LJ92 ~175 MB/s) */
#define RAWV_ROW_PROBE_REPORT  5u  /* UI row 5: instant UXMB diagnostic toast (never changes mode) */
#define RAWV_NROWS             6u

/* Ver. 2.01 CamCore setAif_RawOut encType modes (verified 0x00264fe8) */
#define RAWV_ENC_16B_UNCOMP    0x00u /* w * 2 B/line, BYPASS_RDC */
#define RAWV_ENC_12B_PACKED    0x07u /* align16(w) * 3 / 2 B/line, RdcL0 */

/* CP mailbox flags & error codes */
#define RAWV_FLAG_BYPASS_DMM   0x01u
#define RAWV_FLAG_STILLS_INHIB 0x02u

#define RAWV_ERR_OK            0u
#define RAWV_ERR_POOL_BUSY     1u
#define RAWV_ERR_BAD_CFG       2u
#define RAWV_ERR_MEMOUT_CLASH  3u
#define RAWV_ERR_NO_SD         4u
#define RAWV_ERR_PCIDMA_FAIL   5u
#define RAWV_ERR_SD_WRITE_FAIL 6u
#define RAWV_ERR_NOT_MOVIE     7u
#define RAWV_ERR_SENSOR_BIG    8u           /* Active sensor frame exceeds continuous mode slot stride (switch to HD 60p/120p) */

/* Verified Ver. 2.01 IMX710 continuous sensor mode IDs (0x00de99d4) */
#define RAWV_SENS_0X5020       0x5020u /* 2334x1558 3:2 Open Gate, 16.68 ms */
#define RAWV_SENS_0X0B20       0x0B20u /* 2334x1314 16:9 12-bit,   16.68 ms */
#define RAWV_SENS_0X0AE0       0x0AE0u /* 2334x1314 16:9 11-bit,    8.34 ms low-RS */
#define RAWV_SENS_0X5002       0x5002u /* 3504x1972 16:9 V-crop,   16.68 ms */

struct rawv_cp_mbox {
    /* Cache line 0 (0x00..0x3F): AP->CP command & ring config */
    rv_u32 magic;           /* +0x00: 'RAWV' */
    rv_u32 version;         /* +0x04: 1u */
    rv_u32 mode;            /* +0x08: 0..4 */
    rv_u32 enc_type;        /* +0x0C: 0x00 or 0x07 */
    rv_u32 flags;           /* +0x10: RAWV_FLAG_* */
    rv_u32 slot_count;      /* +0x14: 1..8 (power of 2, default 8) */
    rv_u32 slot_stride;     /* +0x18: bytes per slot (e.g. 8 MiB / 16 MiB) */
    rv_u32 rd_seq;          /* +0x1C: AP consumer cursor */
    rv_u32 ring_phys_lo;    /* +0x20: CP LPDDR4 ring base low (0 = auto DmmCfg 0x0047) */
    rv_u32 ring_phys_hi;    /* +0x24: 0x00000008 */
    rv_u32 pool_bytes;      /* +0x28: resolved DmmCfg 0x0047 size */
    rv_u32 probe_done;      /* +0x2C: 1 after mode=1 captures 1 frame */
    rv_u32 active_slot;     /* +0x30: 0xFFFFFFFF when idle */
    rv_u32 target_sensor;   /* +0x34: advisory IMX710 mode ID */
    rv_u32 cooldown;        /* +0x38: CP passthrough VSYNC countdown (lets AIF30 stop cleanly!) */
    rv_u32 cooldown_reload; /* +0x3C: reload value (1 = interleave 1 stop-VSYNC between frames -> 0 0x2a06!) */

    /* Cache line 1 (0x40..0x7F): CP->AP telemetry & ring producer head */
    rv_u32 wr_seq;          /* +0x40: monotonic published frame counter */
    rv_u32 drop_cnt;        /* +0x44: ring-full drops (0 WDT stall!) */
    rv_u32 width;           /* +0x48: live Bayer width */
    rv_u32 height;          /* +0x4C: live Bayer height */
    rv_u32 bpp;             /* +0x50: 12 or 16 */
    rv_u32 line_stride;     /* +0x54: bytes per Bayer line */
    rv_u32 last_phys_lo;    /* +0x58: physical addr lo of latest slot */
    rv_u32 last_phys_hi;    /* +0x5C: physical addr hi */
    rv_u32 otf_ok;          /* +0x60: 1 if L0->L1 OTF + aif_id=30 returned 0 */
    rv_u32 otf_ret;         /* +0x64: raw EEController::SetParamL0 return */
    rv_u32 crc32;           /* +0x68: IEEE 802.3 CRC-32 of 24B descriptor */
    rv_u32 err;             /* +0x6C: RAWV_ERR_* */
    rv_u32 ts_ticks;        /* +0x70: CP monotonic timer snapshot */
    rv_u32 vsync_hits;      /* +0x74: armed SetParamL0 invocations */
    rv_u32 dmm_obj_va;      /* +0x78: resolved idle DmmCfg unit obj VA */
    rv_u32 dmm_key;         /* +0x7C: matched DMM pool key (0x47, 0x39, or 0x0f) */
};

_Static_assert(sizeof(struct rawv_cp_mbox) == RAWV_CP_MBOX_BYTES, "rawv_cp_mbox must be 128 B");
_Static_assert(__builtin_offsetof(struct rawv_cp_mbox, wr_seq) == 0x40u, "wr_seq @ +0x40");
_Static_assert(__builtin_offsetof(struct rawv_cp_mbox, crc32)  == 0x68u, "crc32 @ +0x68");

/* =========================================================================
 * 2. Verified Ver. 2.01 Linux Kernel /dev/pcidma ioctl 0x40185001 ABI
 *    Disassembled from vmlinux.bin 0x2a2f00..0x2a3088 -> pcidma_transfer_async
 * ========================================================================= */
#define RAWV_PCIDMA_IOCTL_XFER 0x40185001UL /* _IOW('P', 1, struct rawv_pcidma_req) */
#define RAWV_PCIDMA_PCI_CH_I   0u           /* pcie_i AP<->CP 4-lane fabric */
#define RAWV_PCIDMA_DMA_CH_DEF 5u           /* idle eDMA channel (validated <= 7) */
#define RAWV_PCIDMA_DIR_CP2AP  0u           /* CP -> AP read */
#define RAWV_PCIDMA_DIR_AP2CP  1u           /* AP -> CP write */

struct rawv_pcidma_req {
    rv_u8  pci_ch;    /* +0x00: validated <= 4 (0 = pcie_i) */
    rv_u8  dma_ch;    /* +0x01: validated <= 7 */
    rv_u8  dir;       /* +0x02: 0 = CP->AP, 1 = AP->CP */
    rv_u8  pad;       /* +0x03 */
    rv_u32 size;      /* +0x04: full 32-bit transfer size (ZERO 64 KB cap!) */
    rv_u64 src_phys;  /* +0x08: 36-bit source phys (e.g. 0x08_xxxxxxxx CP DRAM) */
    rv_u64 dst_phys;  /* +0x10: 36-bit dest phys (contiguous AP DMM bounce) */
};

_Static_assert(sizeof(struct rawv_pcidma_req) == 24u, "pcidma_req must be 24 B");

/* =========================================================================
 * 3. Pure-Integer Geometry, Stride, Ring-Buffer & IEEE CRC-32 Helpers
 * ========================================================================= */
static inline rv_u32 rawv_line_stride(rv_u32 width, rv_u32 enc_type) {
    if (enc_type == RAWV_ENC_12B_PACKED) {
        rv_u32 aligned = (width + 15u) & ~15u;
        return (aligned * 3u) >> 1;
    }
    return width << 1;
}

static inline rv_u32 rawv_frame_bytes(rv_u32 width, rv_u32 height, rv_u32 enc_type) {
    return rawv_line_stride(width, enc_type) * height;
}

static inline rv_u32 rawv_slot_count_for_mode(rv_u32 mode) {
    if (mode == RAWV_MODE_PROBE_1F)     return 1u;
    if (mode == RAWV_MODE_35K_LJ92_24P) return 4u; /* 4 x 16 MiB = 64 MiB (auto-scales to 1 x 16 MiB on 27 MiB 0x02ac!) */
    return RAWV_RING_SLOTS;                        /* 8 x  8 MiB = 64 MiB (auto-scales to 2 x  8 MiB on 27 MiB 0x02ac!) */
}

static inline rv_u32 rawv_slot_stride_for_mode(rv_u32 mode) {
    if (mode == RAWV_MODE_PROBE_1F)     return 64u * 1024u * 1024u; /* 1 x 64 MiB (auto-clamps on 12..63 MiB pools for <=3.5K!) */
    if (mode == RAWV_MODE_35K_LJ92_24P) return 16u * 1024u * 1024u; /* 16 MiB >= 13.82 MB (3504x1972 16b native AIF30!) */
    return 8u * 1024u * 1024u;                                      /*  8 MiB >=  7.42 MB (2368x1568 16b native AIF30!) */
}

static inline void rawv_mode_defaults(rv_u32 mode, rv_u32 *out_w, rv_u32 *out_h,
                                      rv_u32 *out_enc, rv_u32 *out_sens, rv_u32 *out_lj92) {
    /* Silicon-proven Ver. 2.01 AIF30 RawOut outputs native 16-bit linear RGGB (encType=0, 0..65535)!
     * AP NEON shifts >>4 to 12-bit packed (4.48 MiB) or 12-bit LJ92 lossless (2.33 MiB = 58.6 MB/s @ 24p). */
    if (mode == RAWV_MODE_PROBE_1F) {
        *out_w = 2368u; *out_h = 1322u; *out_enc = RAWV_ENC_16B_UNCOMP;
        *out_sens = RAWV_SENS_0X0B20; *out_lj92 = 0u;
    } else if (mode == RAWV_MODE_23K_OG_24P) {
        *out_w = 2368u; *out_h = 1558u; *out_enc = RAWV_ENC_16B_UNCOMP;
        *out_sens = RAWV_SENS_0X5020; *out_lj92 = 0u;
    } else if (mode == RAWV_MODE_23K_169_24P) {
        *out_w = 2368u; *out_h = 1322u; *out_enc = RAWV_ENC_16B_UNCOMP;
        *out_sens = RAWV_SENS_0X0B20; *out_lj92 = 0u;
    } else if (mode == RAWV_MODE_35K_LJ92_24P) {
        *out_w = 3504u; *out_h = 1972u; *out_enc = RAWV_ENC_16B_UNCOMP;
        *out_sens = RAWV_SENS_0X5002; *out_lj92 = 1u;
    } else {
        *out_w = 0u; *out_h = 0u; *out_enc = RAWV_ENC_16B_UNCOMP;
        *out_sens = 0u; *out_lj92 = 0u;
    }
}

static inline rv_u32 rawv_crc32_bytes(const rv_u8 *data, rv_u32 len) {
    rv_u32 crc = 0xFFFFFFFFu;
    for (rv_u32 i = 0u; i < len; ++i) {
        crc ^= (rv_u32)data[i];
        for (rv_u32 b = 0u; b < 8u; ++b) {
            rv_u32 mask = (rv_u32)(-(rv_i32)(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static inline rv_u32 rawv_mbox_desc_crc32(rv_u32 w, rv_u32 h, rv_u32 bpp,
                                          rv_u32 stride, rv_u32 phys_lo, rv_u32 seq) {
    rv_u8 buf[24];
    rv_u32 vals[6] = { w, h, bpp, stride, phys_lo, seq };
    for (rv_u32 i = 0u; i < 6u; ++i) {
        buf[i * 4u + 0u] = (rv_u8)(vals[i] & 0xFFu);
        buf[i * 4u + 1u] = (rv_u8)((vals[i] >> 8) & 0xFFu);
        buf[i * 4u + 2u] = (rv_u8)((vals[i] >> 16) & 0xFFu);
        buf[i * 4u + 3u] = (rv_u8)((vals[i] >> 24) & 0xFFu);
    }
    return rawv_crc32_bytes(buf, 24u);
}

static inline rv_u32 rawv_ring_in_flight(rv_u32 wr_seq, rv_u32 rd_seq) {
    return wr_seq - rd_seq;
}

static inline int rawv_ring_try_produce(rv_u32 *wr_seq, rv_u32 rd_seq,
                                        rv_u32 slot_count, rv_u32 *drop_cnt,
                                        rv_u32 *out_slot_idx) {
    if (slot_count < 1u || slot_count > RAWV_RING_SLOTS || (slot_count & (slot_count - 1u)) != 0u) {
        return 0;
    }
    rv_u32 in_flight = (*wr_seq) - rd_seq;
    if (in_flight >= slot_count) {
        if (drop_cnt) (*drop_cnt)++;
        return 0;
    }
    if (out_slot_idx) *out_slot_idx = (*wr_seq) & (slot_count - 1u);
    (*wr_seq)++;
    return 1;
}

static inline int rawv_ring_try_consume(rv_u32 wr_seq, rv_u32 *rd_seq,
                                        rv_u32 slot_count, rv_u32 *out_slot_idx) {
    if (slot_count < 1u || slot_count > RAWV_RING_SLOTS || (slot_count & (slot_count - 1u)) != 0u) {
        return 0;
    }
    if (wr_seq == *rd_seq) return 0;
    if (out_slot_idx) *out_slot_idx = (*rd_seq) & (slot_count - 1u);
    (*rd_seq)++;
    return 1;
}

/* =========================================================================
 * 4. Pure-Integer Little-Endian Serialization & Strict 0-NAND Fsys Path Helpers
 * ========================================================================= */
static inline void rawv_wr_u16(rv_u8 *p, rv_u16 v) {
    p[0] = (rv_u8)(v & 0xFFu);
    p[1] = (rv_u8)((v >> 8) & 0xFFu);
}

static inline void rawv_wr_u32(rv_u8 *p, rv_u32 v) {
    p[0] = (rv_u8)(v & 0xFFu);
    p[1] = (rv_u8)((v >> 8) & 0xFFu);
    p[2] = (rv_u8)((v >> 16) & 0xFFu);
    p[3] = (rv_u8)((v >> 24) & 0xFFu);
}

static inline void rawv_wr_u64(rv_u8 *p, rv_u64 v) {
    rawv_wr_u32(p, (rv_u32)(v & 0xFFFFFFFFu));
    rawv_wr_u32(p + 4, (rv_u32)(v >> 32));
}

static inline void rawv_wr_tag(rv_u8 *p, char a, char b, char c, char d) {
    p[0] = (rv_u8)a; p[1] = (rv_u8)b; p[2] = (rv_u8)c; p[3] = (rv_u8)d;
}

static inline void rawv_zero(void *dst, rv_u32 n) {
    rv_u8 *p = (rv_u8 *)dst;
    for (rv_u32 i = 0u; i < n; ++i) p[i] = 0u;
}

static inline rv_u32 rawv_app_ch(char *dst, rv_u32 pos, rv_u32 cap, char ch) {
    if (pos + 1u < cap) { dst[pos++] = ch; dst[pos] = '\0'; }
    return pos;
}

static inline rv_u32 rawv_app_str(char *dst, rv_u32 pos, rv_u32 cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) { dst[pos++] = *s++; }
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static inline rv_u32 rawv_app_u32(char *dst, rv_u32 pos, rv_u32 cap, rv_u32 v) {
    char tmp[12];
    rv_u32 n = 0u;
    if (v == 0u) return rawv_app_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n > 0u) pos = rawv_app_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static inline rv_u32 rawv_app_hex(char *dst, rv_u32 pos, rv_u32 cap, rv_u32 v) {
    static const char H[] = "0123456789ABCDEF";
    char tmp[8];
    rv_u32 n = 0u;
    if (v == 0u) return rawv_app_ch(dst, pos, cap, '0');
    while (v > 0u && n < 8u) { tmp[n++] = H[v & 15u]; v >>= 4; }
    while (n > 0u) pos = rawv_app_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

/* Strict 0-NAND removable-SD-only drive validation (MBR /dev/mmcaa..mmccd + /dev/mmca..mmcc + /dev/mssdadp0..1; 0 NAND!) */
static inline int rawv_fsys_is_removable_dev(const char *dev) {
    if (!dev) return 0;
    static const char p_rm[]  = "/nondev/rm";
    static const char p_mmc[] = "/dev/mmc";
    static const char p_msd[] = "/dev/mssdadp";
    int ok_rm = 1;
    for (rv_u32 i = 0u; i < 10u; ++i) { if (dev[i] != p_rm[i]) { ok_rm = 0; break; } }
    if (ok_rm && dev[10] >= '0' && dev[10] <= '3' && dev[11] == '\0') return 1;
    int ok_mmc = 1;
    for (rv_u32 i = 0u; i < 8u; ++i) { if (dev[i] != p_mmc[i]) { ok_mmc = 0; break; } }
    if (ok_mmc && (dev[8] == 'a' || dev[8] == 'b' || dev[8] == 'c')) {
        if (dev[9] == '\0') return 1;
        if (dev[9] >= 'a' && dev[9] <= 'd' && dev[10] == '\0') return 1;
    }
    int ok_msd = 1;
    for (rv_u32 i = 0u; i < 12u; ++i) { if (dev[i] != p_msd[i]) { ok_msd = 0; break; } }
    if (ok_msd && (dev[12] == '0' || dev[12] == '1') && dev[13] == '\0') return 1;
    return 0;
}

static inline char rawv_fsys_validate_sd_drive(int raw_letter, rv_u32 mount_mask, int have_mask) {
    char c = (char)(raw_letter & 0xFF);
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c < 'A' || c > 'Z') return '\0';
    if (have_mask && ((mount_mask >> (rv_u32)(c - 'A')) & 1u) == 0u) return '\0';
    return c;
}

static inline char rawv_fsys_probe_removable(int (*gdl)(const char *), rv_u32 mount_mask, int have_mask) {
    if (!gdl) return '\0';
    static const char devs[17][16] = {
        "/nondev/rm2", "/nondev/rm1", "/nondev/rm3",
        "/dev/mmcaa", "/dev/mmca", "/dev/mmcab", "/dev/mmcac", "/dev/mmcad",
        "/dev/mmcba", "/dev/mmcb", "/dev/mmcbb", "/dev/mmcbc", "/dev/mmcbd",
        "/dev/mmcca", "/dev/mmcc", "/dev/mssdadp0", "/dev/mssdadp1"
    };
    for (rv_u32 i = 0u; i < 17u; ++i) {
        char c = rawv_fsys_validate_sd_drive(gdl(devs[i]), mount_mask, have_mask);
        if (c != '\0') return c;
    }
    return '\0';
}

static inline rv_u32 rawv_fsys_build_path(char *dst, rv_u32 cap, char drv,
                                          const char *sub, const char *leaf) {
    if (cap < 4u || drv < 'A' || drv > 'Z') { if (cap > 0u) dst[0] = '\0'; return 0u; }
    rv_u32 sub_len = 0u, leaf_len = 0u;
    while (sub && sub[sub_len]) sub_len++;
    while (leaf && leaf[leaf_len]) leaf_len++;
    rv_u32 need_slash = (leaf_len > 0u && (sub_len == 0u || sub[sub_len - 1u] != '/')) ? 1u : 0u;
    rv_u32 total = 2u + sub_len + need_slash + leaf_len;
    if (total + 1u > cap) { dst[0] = '\0'; return 0u; }
    rv_u32 p = 0u;
    p = rawv_app_ch(dst, p, cap, drv);
    p = rawv_app_ch(dst, p, cap, ':');
    if (sub_len > 0u) p = rawv_app_str(dst, p, cap, sub);
    if (leaf_len > 0u) {
        if (need_slash) p = rawv_app_ch(dst, p, cap, '/');
        p = rawv_app_str(dst, p, cap, leaf);
    }
    return p;
}

static inline void rawv_fmt_mlv_name(rv_u32 seq, char out[16]) {
    rv_u32 n = (seq == 0u) ? 1u : (seq % 10000u);
    if (n == 0u) n = 1u;
    out[0] = 'R'; out[1] = 'A'; out[2] = 'W'; out[3] = 'V';
    out[4] = (char)('0' + ((n / 1000u) % 10u));
    out[5] = (char)('0' + ((n / 100u)  % 10u));
    out[6] = (char)('0' + ((n / 10u)   % 10u));
    out[7] = (char)('0' + (n % 10u));
    out[8] = '.'; out[9] = 'M'; out[10] = 'L'; out[11] = 'V'; out[12] = '\0';
}

/* =========================================================================
 * 5. Magic Lantern Video (.MLV v2.0) Block Writers
 *    Blocks: MLVI, RAWI, VIDF, WAVI, INFO, RTCI, EXPO, LENS (all little-endian)
 * ========================================================================= */
#define MLV_CLASS_RAW_UNCOMP   0x01u /* 12-bit packed or 16-bit uncompressed Bayer */
#define MLV_CLASS_FLAG_LJ92    0x20u /* Lossless JPEG-92 (ITU-T T.81 SOF3 12-bit 2-comp) */
#define MLV_CLASS_RAW_LJ92     (MLV_CLASS_RAW_UNCOMP | MLV_CLASS_FLAG_LJ92) /* 0x21 */

#define MLV_SIZE_MLVI          52u
#define MLV_SIZE_RAWI          164u
#define MLV_SIZE_VIDF_HDR      32u
#define MLV_SIZE_WAVI          40u
#define MLV_SIZE_RTCI          36u
#define MLV_SIZE_EXPO          40u
#define MLV_SIZE_LENS          72u

/* Verified Sony IMX710 D65 ColorMatrix1 (scaled x10000 rational pairs for RAWI/DNG) */
static inline void rawv_imx710_cm1(rv_i32 cm[9]) {
    cm[0] =  6942; cm[1] = -2058; cm[2] =  -612;
    cm[3] = -4712; cm[4] = 12584; cm[5] =  2358;
    cm[6] =  -842; cm[7] =  1764; cm[8] =  6420;
}

static inline rv_u32 rawv_mlv_write_mlvi(rv_u8 out[MLV_SIZE_MLVI], rv_u64 guid,
                                         rv_u32 video_class, rv_u32 audio_class,
                                         rv_u32 video_frames, rv_u32 audio_frames,
                                         rv_u32 fps_num, rv_u32 fps_den) {
    rawv_zero(out, MLV_SIZE_MLVI);
    rawv_wr_tag(out + 0, 'M', 'L', 'V', 'I');
    rawv_wr_u32(out + 4, MLV_SIZE_MLVI);
    out[8] = 'v'; out[9] = '2'; out[10] = '.'; out[11] = '0';
    rawv_wr_u64(out + 16, guid);
    rawv_wr_u16(out + 24, 0u);
    rawv_wr_u16(out + 26, 1u);
    rawv_wr_u32(out + 28, 1u);
    rawv_wr_u16(out + 32, (rv_u16)video_class);
    rawv_wr_u16(out + 34, (rv_u16)audio_class);
    rawv_wr_u32(out + 36, video_frames);
    rawv_wr_u32(out + 40, audio_frames);
    rawv_wr_u32(out + 44, fps_num);
    rawv_wr_u32(out + 48, fps_den);
    return MLV_SIZE_MLVI;
}

static inline rv_u32 rawv_mlv_write_rawi(rv_u8 out[MLV_SIZE_RAWI], rv_u64 ts_us,
                                         rv_u32 width, rv_u32 height, rv_u32 bpp,
                                         rv_u32 pitch, rv_u32 frame_size,
                                         rv_u32 black_lvl, rv_u32 white_lvl) {
    rawv_zero(out, MLV_SIZE_RAWI);
    rawv_wr_tag(out + 0, 'R', 'A', 'W', 'I');
    rawv_wr_u32(out + 4, MLV_SIZE_RAWI);
    rawv_wr_u64(out + 8, ts_us);
    rawv_wr_u16(out + 16, (rv_u16)width);
    rawv_wr_u16(out + 18, (rv_u16)height);
    rawv_wr_u32(out + 20, 1u);
    rawv_wr_u32(out + 24, width);
    rawv_wr_u32(out + 28, height);
    rawv_wr_u32(out + 32, pitch);
    rawv_wr_u32(out + 36, frame_size);
    rawv_wr_u32(out + 40, bpp);
    rawv_wr_u32(out + 44, black_lvl);
    rawv_wr_u32(out + 48, white_lvl);
    rawv_wr_u32(out + 52, 0u);
    rawv_wr_u32(out + 56, 0u);
    rawv_wr_u32(out + 60, 0u);
    rawv_wr_u32(out + 64, 0u);
    rawv_wr_u32(out + 68, height);
    rawv_wr_u32(out + 72, width);
    rawv_wr_u32(out + 76, 0x02010100u); /* RGGB */
    rawv_wr_u32(out + 80, 21u);         /* D65 */
    rv_i32 cm[9];
    rawv_imx710_cm1(cm);
    for (rv_u32 i = 0u; i < 9u; ++i) {
        rawv_wr_u32(out + 84u + i * 8u,      (rv_u32)cm[i]);
        rawv_wr_u32(out + 84u + i * 8u + 4u, 10000u);
    }
    rawv_wr_u32(out + 156, 1200u);
    rawv_wr_u32(out + 160, 0u);
    return MLV_SIZE_RAWI;
}

static inline rv_u32 rawv_mlv_write_vidf_hdr(rv_u8 out[MLV_SIZE_VIDF_HDR], rv_u64 ts_us,
                                             rv_u32 frame_num, rv_u32 payload_bytes,
                                             rv_u32 *out_pad_bytes) {
    rv_u32 pad = (4u - (payload_bytes & 3u)) & 3u;
    rv_u32 total = MLV_SIZE_VIDF_HDR + payload_bytes + pad;
    rawv_zero(out, MLV_SIZE_VIDF_HDR);
    rawv_wr_tag(out + 0, 'V', 'I', 'D', 'F');
    rawv_wr_u32(out + 4, total);
    rawv_wr_u64(out + 8, ts_us);
    rawv_wr_u32(out + 16, frame_num);
    rawv_wr_u16(out + 20, 0u);
    rawv_wr_u16(out + 22, 0u);
    rawv_wr_u16(out + 24, 0u);
    rawv_wr_u16(out + 26, 0u);
    rawv_wr_u32(out + 28, 0u);
    if (out_pad_bytes) *out_pad_bytes = pad;
    return MLV_SIZE_VIDF_HDR;
}

static inline rv_u32 rawv_mlv_write_wavi(rv_u8 out[MLV_SIZE_WAVI], rv_u64 ts_us,
                                         rv_u32 rate, rv_u16 bits, rv_u16 ch) {
    rawv_zero(out, MLV_SIZE_WAVI);
    rawv_wr_tag(out + 0, 'W', 'A', 'V', 'I');
    rawv_wr_u32(out + 4, MLV_SIZE_WAVI);
    rawv_wr_u64(out + 8, ts_us);
    rawv_wr_u16(out + 16, 1u);
    rawv_wr_u16(out + 18, ch);
    rawv_wr_u32(out + 20, rate);
    rv_u16 align = (rv_u16)(ch * (bits / 8u));
    rawv_wr_u32(out + 24, rate * (rv_u32)align);
    rawv_wr_u16(out + 28, align);
    rawv_wr_u16(out + 30, bits);
    return MLV_SIZE_WAVI;
}

static inline rv_u32 rawv_mlv_write_info(rv_u8 *out, rv_u32 cap, rv_u64 ts_us, const char *str) {
    rv_u32 slen = 0u;
    while (str && str[slen] && slen < 96u) slen++;
    rv_u32 body = (slen + 1u + 3u) & ~3u;
    rv_u32 total = 16u + body;
    if (total > cap) return 0u;
    rawv_zero(out, total);
    rawv_wr_tag(out + 0, 'I', 'N', 'F', 'O');
    rawv_wr_u32(out + 4, total);
    rawv_wr_u64(out + 8, ts_us);
    for (rv_u32 i = 0u; i < slen; ++i) out[16u + i] = (rv_u8)str[i];
    return total;
}

static inline rv_u32 rawv_mlv_write_rtci(rv_u8 out[MLV_SIZE_RTCI], rv_u64 ts_us,
                                         rv_u16 year_since_1900, rv_u16 mon0, rv_u16 mday,
                                         rv_u16 hour, rv_u16 min, rv_u16 sec) {
    rawv_zero(out, MLV_SIZE_RTCI);
    rawv_wr_tag(out + 0, 'R', 'T', 'C', 'I');
    rawv_wr_u32(out + 4, MLV_SIZE_RTCI);
    rawv_wr_u64(out + 8, ts_us);
    rawv_wr_u16(out + 16, sec);
    rawv_wr_u16(out + 18, min);
    rawv_wr_u16(out + 20, hour);
    rawv_wr_u16(out + 22, mday);
    rawv_wr_u16(out + 24, mon0);
    rawv_wr_u16(out + 26, year_since_1900);
    return MLV_SIZE_RTCI;
}

static inline rv_u32 rawv_mlv_write_expo(rv_u8 out[MLV_SIZE_EXPO], rv_u64 ts_us,
                                         rv_u32 iso_val, rv_u64 shutter_us) {
    rawv_zero(out, MLV_SIZE_EXPO);
    rawv_wr_tag(out + 0, 'E', 'X', 'P', 'O');
    rawv_wr_u32(out + 4, MLV_SIZE_EXPO);
    rawv_wr_u64(out + 8, ts_us);
    rawv_wr_u32(out + 16, 0u);
    rawv_wr_u32(out + 20, iso_val);
    rawv_wr_u32(out + 24, iso_val);
    rawv_wr_u32(out + 28, 0u);
    rawv_wr_u64(out + 32, shutter_us);
    return MLV_SIZE_EXPO;
}

static inline rv_u32 rawv_mlv_write_lens(rv_u8 out[MLV_SIZE_LENS], rv_u64 ts_us,
                                         rv_u16 focal_mm, rv_u16 aperture_x100,
                                         const char *lens_name) {
    rawv_zero(out, MLV_SIZE_LENS);
    rawv_wr_tag(out + 0, 'L', 'E', 'N', 'S');
    rawv_wr_u32(out + 4, MLV_SIZE_LENS);
    rawv_wr_u64(out + 8, ts_us);
    rawv_wr_u16(out + 16, focal_mm);
    rawv_wr_u16(out + 18, 0u);
    rawv_wr_u16(out + 20, aperture_x100);
    rawv_wr_u16(out + 22, 0u);
    rawv_wr_u16(out + 24, 0u);
    rawv_wr_u32(out + 28, 0u);
    rawv_wr_u32(out + 32, 0u);
    for (rv_u32 i = 0u; i < 31u && lens_name && lens_name[i]; ++i) {
        out[40u + i] = (rv_u8)lens_name[i];
    }
    return MLV_SIZE_LENS;
}

/* =========================================================================
 * 6. NEON / Scalar Pure-Integer LJ92 12-Bit Bayer Codec & Pack12 Declarations
 * ========================================================================= */
struct rawv_bayer_stats {
    rv_u16 min_val;
    rv_u16 max_val;
    rv_u32 mean_val;
    rv_u32 nonzero_px;
    rv_u32 crc32;
};

static __attribute__((unused)) rv_u32 rawv_pack12_line_scalar(const rv_u16 *src, rv_u8 *dst, rv_u32 width);
static __attribute__((unused)) rv_u32 rawv_unpack12_line_scalar(const rv_u8 *src, rv_u16 *dst, rv_u32 width);
static rv_u32 rawv_unpack12_line_neon(const rv_u8 *src, rv_u16 *dst, rv_u32 width);
static __attribute__((unused)) rv_u32 rawv_lj92_encode_scalar(const rv_u16 *bayer, rv_u32 width, rv_u32 height,
                                      rv_u8 *out, rv_u32 out_cap);
static rv_u32 rawv_lj92_encode_neon(const rv_u16 *bayer, rv_u32 width, rv_u32 height,
                                    rv_u8 *out, rv_u32 out_cap);
static __attribute__((unused)) int    rawv_lj92_decode_scalar(const rv_u8 *in, rv_u32 in_len,
                                      rv_u16 *out_bayer, rv_u32 *out_w, rv_u32 *out_h,
                                      rv_u32 max_pixels);
static void   rawv_compute_bayer_stats(const rv_u16 *bayer, rv_u32 n_pixels,
                                       struct rawv_bayer_stats *st);

#endif /* WAVE34_RAW_VIDEO_CORE_H */