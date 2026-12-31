/*
 * bt_audio_bridge_abi.h — Shared Lock-Free Volatile Mailbox ABI (`BTAB` v1 + `BDSP` v1)
 *                         between `avcam_bt_audio_c2_v1` (av-cam.bin EL1 RTOS) and
 *                         AP Linux modules (`bt_mic_c2_v1`, `usb_audio_mic_c2_v1`,
 *                         `pro_audio_lab_c2_v1`, `tc_jamsync_c2_v1`, `bt_a2dp_mon_c2_v1`).
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Binary-Proven Ver. 2.01 av-cam.bin Layout (Wave 28 Real-Silicon Relocated — ZERO Page 0 touches!):
 *   - Physical base : 0x401000000ULL  (KVA 0xffffffc001000000ULL, memrsv=0x01000000@0x401000000:ex RWX)
 *   - Note: Page 0 (0x000000..0x000FFF) holds liro.ko's live runtime Function Table (0x1ec..0x883)
 *           populated at boot & restored on WBI resume — NEVER touch Page 0!
 *   - Code Cave (Page 0x089000, inside .text): 0x089020..0x0898FF (2,272 B inside 3,128 B standalone
 *     dead CdSeqCtrlEnc avsc_cmd debug printer 0x089018..0x089C50; 0 B/BL/ADR/LDR/ADRP/KVA xrefs!):
 *       * 0x089020..0x08909F : avcam_bt_open_hook (128 B exact, 0 ADRP, 0 LSE, 0 FP)
 *       * 0x0890A0..0x0898FF : avcam_bt_send_hook + C BT/USB/Safety/Limiter DSP (0 ADRP, 0 LSE, 0 FP)
 *   - Volatile BTAB + BDSP Mailbox (Page 0x46B000, end of .rodata alignment zero-padding 0x46BC70..0x46C000,
 *     strictly before ZI/BSS 0x46C000..0xBCC975, 0 ADRP/KVA/branch xrefs on entire 4KB page 0x46B000!):
 *       * 0x46BF00..0x46BF7F : struct btab_mailbox   (128 B = 2 x 64 B cachelines, phys 0x40146BF00)
 *       * 0x46BF80..0x46BFBF : struct btab_dsp_telem ( 64 B = 1 x 64 B cacheline,  phys 0x40146BF80)
 *                              (100% statically 0x00 on disk, zero I-cache/D-cache page sharing!)
 *   - Hook sites (2 aligned 4-byte instructions):
 *       * 0x083054 (OpenLpcmMemUnit): str w9, [x19, #0x50] -> bl #0x089020
 *       * 0x082e70 (SendLpcmPin)    : str x9, [x22, #0x20] -> bl #0x0890a0
 *   - Linear PA->KVA region table @ av-cam.bin + 0x3321d8 (4 x 32 B entries):
 *       * region[0]: phys 0x400000000..0x4ffffffff -> KVA 0xffffffc000000000
 *       * region[1]: phys 0x500000000..0x5ffffffff -> KVA 0xffffffc100000000
 *
 * 100% Volatile RAM-Only: 0 NAND/NVRAM writes, 0 paid-license touches, 0 CP footprint.
 */
#ifndef BT_AUDIO_BRIDGE_ABI_H
#define BT_AUDIO_BRIDGE_ABI_H

typedef unsigned char      btab_u8;
typedef unsigned short     btab_u16;
typedef short              btab_i16;
typedef unsigned int       btab_u32;
typedef int                btab_i32;
#ifndef HOST_TEST
typedef unsigned long      btab_u64;
#else
typedef unsigned long long btab_u64;
#endif

#define BTAB_AVCAM_PHYS_BASE    0x401000000ULL
#define BTAB_AVCAM_KVA_BASE     0xFFFFFFC001000000ULL
#define BTAB_REGION_TBL_OFF     0x003321D8u

#define BTAB_CAVE_PAGE          0x00089000u
#define BTAB_CAVE_OPEN_OFF      0x00089020u
#define BTAB_CAVE_SEND_OFF      0x000890A0u
#define BTAB_CAVE_CODE_END      0x00089900u

#define BTAB_MBOX_PAGE          0x0046B000u
#define BTAB_MBOX_OFF           0x0046BF00u
#define BTAB_MBOX_PAGE_REL      (BTAB_MBOX_OFF - BTAB_MBOX_PAGE) /* 0x0F00u */
#define BTAB_MBOX_BYTES         128u
#define BTAB_MBOX_PHYS          (BTAB_AVCAM_PHYS_BASE + (btab_u64)BTAB_MBOX_OFF) /* 0x40146BF00ULL */

/* Cacheline 2 (EL1 writer only): Real-Time Safety Track & Peak Limiter Telemetry ('BDSP' v1) */
#define BTAB_DSP_TELEM_OFF      0x0046BF80u
#define BTAB_DSP_PAGE_REL       (BTAB_DSP_TELEM_OFF - BTAB_MBOX_PAGE) /* 0x0F80u */
#define BTAB_DSP_TELEM_BYTES    64u
#define BTAB_TOTAL_MBOX_BYTES   192u
#define BTAB_DSP_TELEM_PHYS     (BTAB_AVCAM_PHYS_BASE + (btab_u64)BTAB_DSP_TELEM_OFF) /* 0x40146BF80ULL */

_Static_assert((BTAB_CAVE_PAGE & 0xFFFu) == 0u, "cave page must be 4KB aligned");
_Static_assert((BTAB_MBOX_PAGE & 0xFFFu) == 0u, "mbox page must be 4KB aligned");
_Static_assert((BTAB_MBOX_OFF & 63u) == 0u, "mbox must be 64-byte cacheline aligned");
_Static_assert((BTAB_DSP_TELEM_OFF & 63u) == 0u, "dsp_telem must be 64-byte cacheline aligned");
_Static_assert(BTAB_MBOX_PAGE_REL + BTAB_TOTAL_MBOX_BYTES <= 0x1000u, "mbox+dsp must fit inside 4KB page");

#define BTAB_HOOK_OPEN_OFF      0x00083054u /* CdLpcmPinSender::OpenLpcmMemUnit: str w9, [x19, #0x50] */
#define BTAB_HOOK_SEND_OFF      0x00082E70u /* CdLpcmPinSender::SendLpcmPin:     str x9, [x22, #0x20] */

#define BTAB_MAGIC              0x42415442u /* 'BTAB' */
#define BTAB_VERSION            1u
#define BTAB_AP_MAGIC           0x434D5442u /* 'BTMC' */
#define BTAB_DSP_MAGIC          0x50534442u /* 'BDSP' */
#define BTAB_DSP_VERSION        1u

/* Real-time live recorded PCM DSP modes (btab_mailbox.dsp_mode @ +0x70, volatile RAM only) */
#define BTAB_DSP_OFF            0u /* 100% stock passthrough (0 writes when bt_enable==0) */
#define BTAB_DSP_SAFETY_12      1u /* Mode 1: Ch 2 (R) = Ch 1 (L) attenuated by -12.04 dB (round(L/4)) */
#define BTAB_DSP_LIMITER        2u /* Mode 2: Soft-Knee Peak Limiter (-3 dBFS knee @ 23197) on L & R */
#define BTAB_DSP_SAFE_LIM       3u /* Mode 3: Ch 1 soft-limited + Ch 2 unclipped -12.04 dB backup of raw L */
#define BTAB_DSP_MODE_MAX       3u

/* Pure-integer C1-smooth hyperbolic soft-knee peak limiter parameters (0 FP, 0 SIMD):
 *   - Unity 1:1 bit-exact passthrough for |x| <= 23197 (-3.000 dBFS)
 *   - Above 23197: y = KNEE + round(H * d / (H + d)), H = 6144
 *     * Exact slope = 1.000 at knee (zero click, ultra-low harmonic onset)
 *     * Odd-symmetric f(-x) = -f(x) (zero DC offset, zero even harmonics)
 *     * Strictly monotonic non-decreasing across all [-32768..+32767]
 *     * Peak ceiling at INT16_MIN/MAX = +/-26939 (-1.70 dBFS, 0 wraparound!) */
#define BTAB_LIM_KNEE           23197u
#define BTAB_LIM_HEADROOM       6144u

/* Ver. 2.01 CdLpcmPinSender 2ch/16-bit 48 kHz geometry (32.000 ms slots, 8-slot ring) */
#define BTAB_SLOT_FRAMES        1536u
#define BTAB_SLOT_BYTES         0x1800u     /* 6,144 B = 1,536 stereo s16 frames */
#define BTAB_RING_SLOTS         8u
#define BTAB_RING_BYTES         0xC000u     /* 49,152 B = 8 x 0x1800 B = 256 ms */
#define BTAB_XFADE_FRAMES       256u        /* 5.333 ms click-free linear crossfade */

/* Pure-integer gain in Q8 (256 = 0 dB, 512 = +6 dB, 1024 = +12 dB) */
#define BTAB_GAIN_MIN_Q8        64u
#define BTAB_GAIN_0DB_Q8        256u
#define BTAB_GAIN_6DB_Q8        512u
#define BTAB_GAIN_12DB_Q8       1024u
#define BTAB_GAIN_MAX_Q8        1024u

/* Reject / fallback diagnostic reason codes */
#define BTAB_REJ_NONE           0u
#define BTAB_REJ_CHUNK_FMT      1u /* chunk_bytes != 0x1800 (e.g. 4ch/24-bit 0x6000) */
#define BTAB_REJ_BAD_SLOT_PA    2u /* slot_addr outside linear region table or unaligned */
#define BTAB_REJ_BAD_RING_PA    3u /* bt_ring_phys invalid / unaligned / ring_bytes != 0xC000 */
#define BTAB_REJ_STALE_HB       4u /* AP heartbeat older than 250 ms (bt_max_age_ticks) */
#define BTAB_REJ_UNDERRUN       5u /* fewer than 0x1800 fresh bytes in bt_ring */

/* AP status flags (ap_flags) */
#define BTAB_APF_CONNECTED      (1u << 0)
#define BTAB_APF_MUTED          (1u << 1)
#define BTAB_APF_ADPCM          (1u << 2)
#define BTAB_APF_HEALING        (1u << 3)

/*
 * Two 64-byte cachelines (128 B total) at av-cam.bin + 0x46BF00 (phys 0x40146BF00):
 *   - Cacheline 0 (+0x00..+0x3F): Written ONLY by av-cam.bin (EL1), read by AP Linux (EL0).
 *   - Cacheline 1 (+0x40..+0x7F): Written ONLY by AP Linux (EL0), read by av-cam.bin (EL1).
 */
struct btab_mailbox {
    /* --- Cacheline 0: av-cam.bin writer (0x00..0x3F) --- */
    btab_u32 magic;              /* +0x00: BTAB_MAGIC ('BTAB') */
    btab_u32 version;            /* +0x04: BTAB_VERSION (1) */
    btab_u64 lpcm_phys;          /* +0x08: [x19 + 0x58] DMM LPCM ring base */
    btab_u32 lpcm_size;          /* +0x10: [x19 + 0x60] DMM LPCM ring byte size */
    btab_u32 active_slot;        /* +0x14: [x19 + 0x18] 0..7 current outgoing slot */
    btab_u32 chunk_bytes;        /* +0x18: w26 (0x1800 for 2ch/16b, 0x6000 for 4ch/24b) */
    btab_u32 bt_rp;              /* +0x1c: consumer monotonic byte counter (RELEASE) */
    btab_u32 avcam_ticks;        /* +0x20: incremented on every SendLpcmPin (32 ms) */
    btab_u32 open_count;         /* +0x24: incremented on every OpenLpcmMemUnit */
    btab_u32 slots_injected;     /* +0x28: total BT mic 0x1800-byte slots injected */
    btab_u32 slots_passthrough;  /* +0x2c: total stock mic slots passed untouched (Off) */
    btab_u32 slots_underrun;     /* +0x30: total fallbacks while bt_enable==1 */
    btab_u32 xfade_engaged;      /* +0x34: 0=stock mic, 1=BT mic engaged */
    btab_i16 last_bt_l;          /* +0x38: last BT L sample for click-free fade-out */
    btab_i16 last_bt_r;          /* +0x3a: last BT R sample for click-free fade-out */
    btab_u32 last_reject_reason; /* +0x3c: BTAB_REJ_* */

    /* --- Cacheline 1: AP Linux writer (0x40..0x7F) --- */
    btab_u32 bt_enable;          /* +0x40: 0=Off (100% stock mic), 1=BT mic active */
    btab_u32 bt_ring_bytes;      /* +0x44: must equal BTAB_RING_BYTES (0xC000) */
    btab_u64 bt_ring_phys;       /* +0x48: 48 KB DMM physical ring base (4 KB aligned) */
    btab_u32 bt_wp;              /* +0x50: producer monotonic byte counter (RELEASE) */
    btab_u32 gain_q8;            /* +0x54: Q8 gain (256=0dB, 512=+6dB, 1024=+12dB) */
    btab_u64 bt_heartbeat_cnt;   /* +0x58: cntvct_el0 timestamp stamped by AP */
    btab_u64 bt_max_age_ticks;   /* +0x60: cntfrq_el0 / 4 (250 ms freshness budget) */
    btab_u32 ap_magic;           /* +0x68: BTAB_AP_MAGIC ('BTMC') */
    btab_u32 ap_flags;           /* +0x6c: BTAB_APF_* */
    btab_u32 dsp_mode;           /* +0x70: BTAB_DSP_* (0=Off, 1=Safe -12dB, 2=Lim -3dB, 3=Safe+Lim) */
    btab_u32 dsp_flags;          /* +0x74: reserved DSP flags (0) */
    btab_u32 reserved[2];        /* +0x78..+0x7f: 0 */
};

_Static_assert(sizeof(struct btab_mailbox) == BTAB_MBOX_BYTES, "btab_mailbox must be 128 B");
_Static_assert(__builtin_offsetof(struct btab_mailbox, magic)            == 0x00u, "magic");
_Static_assert(__builtin_offsetof(struct btab_mailbox, lpcm_phys)        == 0x08u, "lpcm_phys");
_Static_assert(__builtin_offsetof(struct btab_mailbox, bt_rp)            == 0x1cu, "bt_rp");
_Static_assert(__builtin_offsetof(struct btab_mailbox, bt_enable)        == 0x40u, "bt_enable");
_Static_assert(__builtin_offsetof(struct btab_mailbox, bt_ring_phys)     == 0x48u, "bt_ring_phys");
_Static_assert(__builtin_offsetof(struct btab_mailbox, bt_wp)            == 0x50u, "bt_wp");
_Static_assert(__builtin_offsetof(struct btab_mailbox, bt_heartbeat_cnt) == 0x58u, "bt_heartbeat_cnt");
_Static_assert(__builtin_offsetof(struct btab_mailbox, bt_max_age_ticks) == 0x60u, "bt_max_age_ticks");
_Static_assert(__builtin_offsetof(struct btab_mailbox, dsp_mode)         == 0x70u, "dsp_mode");

/*
 * Cacheline 2 (64 B) at av-cam.bin + 0x46BF80 (phys 0x40146BF80):
 * Written ONLY by av-cam.bin (EL1), read-only by AP Linux (EL0).
 * Presence of magic == 'BDSP' & version == 1 proves live Safety Track + Peak Limiter support!
 */
struct btab_dsp_telem {
    btab_u32 magic;              /* +0x00: BTAB_DSP_MAGIC ('BDSP') */
    btab_u32 version;            /* +0x04: BTAB_DSP_VERSION (1) */
    btab_u32 active_mode;        /* +0x08: last applied BTAB_DSP_* mode (0..3) */
    btab_u32 slots_processed;    /* +0x0c: total 0x1800 slots DSP-processed */
    btab_u32 lim_slots;          /* +0x10: slots where soft-knee limiter attenuated >= 1 sample */
    btab_u32 lim_samples;        /* +0x14: total soft-limited samples */
    btab_u32 peak_in_l;          /* +0x18: max |L| pre-DSP in last processed slot (0..32768) */
    btab_u32 peak_in_r;          /* +0x1c: max |R| pre-DSP in last processed slot (0..32768) */
    btab_u32 peak_out_l;         /* +0x20: max |L| post-DSP in last processed slot (0..32768) */
    btab_u32 peak_out_r;         /* +0x24: max |R| post-DSP in last processed slot (0..32768) */
    btab_u32 reserved[6];        /* +0x28..+0x3f: 0 */
};

_Static_assert(sizeof(struct btab_dsp_telem) == BTAB_DSP_TELEM_BYTES, "btab_dsp_telem must be 64 B");

/* Pure-integer DSP primitives shared between av-cam.bin EL1 cave & Host/QEMU tests (0 FP, 0 SIMD!) */
static inline btab_i16 btab_atten_12db(btab_i16 s) {
    btab_i32 v = (btab_i32)s;
    /* Exact symmetric round-to-nearest / 4 (-12.0412 dB, 0 DC offset, odd-symmetric, safe on INT16_MIN) */
    btab_i32 out = (v >= 0) ? ((v + 2) >> 2) : -(((-v) + 2) >> 2);
    return (btab_i16)out;
}

static inline btab_i16 btab_soft_limit_s16(btab_i16 s, btab_u32 *lim_hits) {
    btab_i32 v = (btab_i32)s;
    btab_u32 mag = (v < 0) ? (btab_u32)(-v) : (btab_u32)v;
    if (mag <= BTAB_LIM_KNEE) return s;
    btab_u32 d = mag - BTAB_LIM_KNEE;
    btab_u32 denom = BTAB_LIM_HEADROOM + d;
    btab_u32 comp  = (BTAB_LIM_HEADROOM * d + (denom >> 1u)) / denom;
    btab_i32 out   = (btab_i32)(BTAB_LIM_KNEE + comp);
    if (out > 32767) out = 32767;
    if (lim_hits) (*lim_hits)++;
    return (v < 0) ? (btab_i16)(-out) : (btab_i16)out;
}

/* Ver. 2.01 av-cam.bin PA->KVA region table entry @ av-cam.bin + 0x3321d8 (32 B) */
struct btab_avcam_region {
    btab_u64 phys_start;
    btab_u64 phys_start_dup;
    btab_u64 kva_start;
    btab_u64 size;
};

_Static_assert(sizeof(struct btab_avcam_region) == 32u, "avcam region entry must be 32 B");

/* Lock-free peer HUD telemetry struct exposed by bt_mic_c2_v1 at H.data + 0x0200 */
#define BTMC_HUD_MAGIC          0x434D5442u /* 'BTMC' */
#define BTMC_HUD_VERSION        1u
#define BTMC_HUD_DATA_OFF       0x00000200u

#define BTMC_STATE_OFF          0u
#define BTMC_STATE_LISTENING    1u
#define BTMC_STATE_STREAMING    2u
#define BTMC_STATE_HEALING      3u
#define BTMC_STATE_ERROR        4u

struct btmc_hud_telemetry {
    btab_u32 magic;              /* +0x00: BTMC_HUD_MAGIC ('BTMC') */
    btab_u32 version;            /* +0x04: BTMC_HUD_VERSION (1) */
    btab_u32 state;              /* +0x08: BTMC_STATE_* */
    btab_u32 mode;               /* +0x0c: 0=Off, 1=On(0dB), 2=+6dB, 3=+12dB, 4=Heal+On */
    btab_u32 gain_db;            /* +0x10: 0, 6, or 12 */
    btab_u32 peak_q15;           /* +0x14: 0..32767 */
    btab_i32 peak_dbfs_q8;       /* +0x18: Q8.8 dBFS (0..-24576) */
    btab_u32 peak_dbfs_abs;      /* +0x1c: 0..96 representing -0..-96 dBFS */
    btab_u32 buffer_fill_ms;     /* +0x20: 0..255 ms */
    btab_u32 flags;              /* +0x24: bit0=connected, bit1=clipping, bit2=muted, bit3=adpcm, bit4=avcam_live, bit5=healed */
    btab_u32 underrun_count;     /* +0x28: saturating underrun count */
    btab_u32 heals_total;        /* +0x2c: BSA_SecRemoveDevice heals completed */
    btab_u32 slots_injected;     /* +0x30: mirrored from av-cam.bin BTAB mailbox */
    btab_u32 seq;                /* +0x34: monotonic telemetry sequence counter */
    btab_u8  peer_bd_addr[6];    /* +0x38..+0x3d: connected/last peer BD_ADDR */
    btab_u8  has_peer_addr;      /* +0x3e */
    btab_u8  pad0;               /* +0x3f */
}; /* 64 bytes */

_Static_assert(sizeof(struct btmc_hud_telemetry) == 64u, "btmc_hud_telemetry must be 64 B");

#endif /* BT_AUDIO_BRIDGE_ABI_H */
