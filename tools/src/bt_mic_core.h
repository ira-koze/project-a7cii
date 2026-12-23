/*
 * bt_mic_core.h — Freestanding Pure-Integer Bluetooth Classic Wireless Mic Core
 *                 (BTM1/BTA1 Wire Protocol, IMA-ADPCM 4:1 Codec, 48 kHz SPSC Jitter
 *                 Ring Buffer + Micro-PLC + Zero-Crossing Drift Compensation,
 *                 CdLpcmPinSender 0x1800-Byte Slot Writer & Broadcom BSA Stale-Bond
 *                 Self-Heal FSM)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Strictly freestanding:
 *   - 0 floating-point, 0 libm, 0 libc heap, 0 mutable globals
 *   - 0 ADRP, 0 ARMv8.1 LSE, 0 NVRAM writes, 0 paid license touches
 *   - Compiles identically for AArch64 Cortex-A53 (-mgeneral-regs-only -mcmodel=tiny -fPIE)
 *     and x86_64/AArch64 unit test harnesses.
 */
#ifndef BT_MIC_CORE_H
#define BT_MIC_CORE_H

#ifndef HOST_TEST
typedef unsigned long      btm_u64;
typedef long               btm_i64;
#else
typedef unsigned long long btm_u64;
typedef long long          btm_i64;
#endif
typedef unsigned int       btm_u32;
typedef int                btm_i32;
typedef unsigned short     btm_u16;
typedef short              btm_i16;
typedef unsigned char      btm_u8;

/* Standard Bluetooth Classic RFCOMM SPP UUID: 00001101-0000-1000-8000-00805F9B34FB */
#define BTM_SPP_UUID_STR           "00001101-0000-1000-8000-00805F9B34FB"

/* Wire protocol framing constants (BTM1 uplink phone->camera, BTA1 downlink ack camera->phone) */
#define BTM_MAGIC_0                ((btm_u8)'B')
#define BTM_MAGIC_1                ((btm_u8)'T')
#define BTM_MAGIC_2                ((btm_u8)'M')
#define BTM_MAGIC_3                ((btm_u8)'1')

#define BTA_MAGIC_0                ((btm_u8)'B')
#define BTA_MAGIC_1                ((btm_u8)'T')
#define BTA_MAGIC_2                ((btm_u8)'A')
#define BTA_MAGIC_3                ((btm_u8)'1')

#define BTM_HEADER_BYTES           16u
#define BTA_ACK_BYTES              12u
#define BTM_MAX_PAYLOAD_BYTES      2048u
#define BTM_MAX_FRAME_BYTES        (BTM_HEADER_BYTES + BTM_MAX_PAYLOAD_BYTES)
#define BTM_MAX_FRAME_SAMPLES      1024u

/* Sample rate encoding: sample_rate_div100 = 480 => 48,000 Hz */
#define BTM_SAMPLE_RATE_HZ         48000u
#define BTM_SAMPLE_RATE_DIV100     480u
#define BTM_NOMINAL_PKT_SAMPLES    480u  /* 10 ms @ 48 kHz */

/* BTM1 header flags (u16 LE at offset 6) */
#define BTM_FLAG_STEREO            (1u << 0) /* 0=mono (expanded dual-mono), 1=interleaved stereo */
#define BTM_FLAG_MUTED             (1u << 1) /* 1=sender muted (fade to silence, keep link alive) */
#define BTM_FLAG_KEEPALIVE         (1u << 2) /* 1=heartbeat only (payload_bytes == 0) */
#define BTM_FLAG_REBIND_REQ        (1u << 3) /* 1=phone requests bond/SPP health refresh */
#define BTM_FLAG_IMA_ADPCM         (1u << 4) /* 0=raw PCM16 LE, 1=4-bit IMA-ADPCM block */

/* BTA1 ack status flags (u16 LE at offset 4) */
#define BTA_STAT_CONNECTED         (1u << 0)
#define BTA_STAT_RECORDING         (1u << 1)
#define BTA_STAT_CLIPPING          (1u << 2)
#define BTA_STAT_STALE_BOND_HEALED (1u << 3)
#define BTA_STAT_MUTED             (1u << 4)
#define BTA_STAT_ADPCM_ACTIVE      (1u << 5)

/*
 * CdLpcmPinSender Ver. 2.01 (av-cam.bin 0x082ca0..0x082e74) ring geometry:
 *   8 ring slots (0..7) x 0x1800 B (6,144 B = 1,536 interleaved stereo 16-bit frames = 32 ms @ 48 kHz)
 *   Total capacity = 12,288 stereo frames = 256 ms = 49,152 B (0xC000 B).
 */
#define BTM_LPCM_SLOT_FRAMES       1536u
#define BTM_LPCM_SLOT_BYTES        0x1800u
#define BTM_RING_SLOTS             8u
#define BTM_RING_FRAMES            (BTM_LPCM_SLOT_FRAMES * BTM_RING_SLOTS) /* 12,288 frames = 256 ms */
#define BTM_DEFAULT_TARGET_FRAMES  1536u /* 32 ms target playout delay */
#define BTM_DRIFT_LOW_FRAMES       1152u /* 24 ms low watermark -> gentle +1 dup */
#define BTM_DRIFT_HIGH_FRAMES      3840u /* 80 ms high watermark -> gentle -1 drop */

/* Peak clip threshold: 32440 / 32767 ~= -0.09 dBFS */
#define BTM_CLIP_PEAK_Q15          32440u

/* Return codes */
#define BTM_OK                     0
#define BTM_ERR_INVALID_ARG        (-1)
#define BTM_ERR_BUFFER_TOO_SMALL   (-2)
#define BTM_ERR_BAD_FORMAT         (-3)
#define BTM_ERR_BAD_CRC            (-4)

/* Decoded header view */
typedef struct btm_frame_hdr {
    btm_u16 seq;
    btm_u16 flags;
    btm_u16 sample_rate_div100;
    btm_u16 payload_bytes;
    btm_u16 peak_q15;
    btm_u16 crc16;
} btm_frame_hdr_t;

/* Downlink BTA1 ack structure */
typedef struct btm_ack {
    btm_u16 status_flags;
    btm_u16 underrun_count;
    btm_u8  buffer_fill_ms;
    btm_u8  peak_dbfs_abs; /* 0..96 representing -0..-96 dBFS */
} btm_ack_t;

/* IMA-ADPCM channel state */
typedef struct btm_ima_state {
    btm_i32 predictor;
    btm_i32 step_index;
} btm_ima_state_t;

/* Streaming resynchronizing BTM1 parser */
typedef struct btm_parser {
    btm_u8  buf[BTM_MAX_FRAME_BYTES];
    btm_u32 fill;
    btm_u32 expected_total;
    btm_u32 frames_ok;
    btm_u32 crc_errors;
    btm_u32 header_errors;
    btm_u32 resync_bytes;
    btm_u32 seq_gaps;
    btm_u16 last_seq;
    btm_u8  has_seq;
    btm_u8  pad0;
} btm_parser_t;

typedef void (*btm_frame_cb_t)(
    const btm_frame_hdr_t *hdr,
    const btm_u8 *payload,
    void *ctx
);

/* Per-slot telemetry returned by btm_fill_lpcm_slot() for HUD / BTA1 ack */
typedef struct btm_slot_telemetry {
    btm_u16 peak_q15;        /* 0..32767 */
    btm_i16 peak_dbfs_q8;    /* Q8.8 dBFS: 0 = 0.00 dBFS, -24576 = -96.00 dBFS */
    btm_u8  peak_dbfs_abs;   /* 0..96 representing -0..-96 dBFS */
    btm_u8  clipping;        /* 1 if peak_q15 >= BTM_CLIP_PEAK_Q15 */
    btm_u8  buffer_fill_ms;  /* remaining buffer fill in ms (0..255) */
    btm_u8  plc_applied;     /* 1 if underrun/PLC engaged on this slot */
    btm_i32 drift_adj;       /* -1 = dropped 1 frame, +1 = duped 1 frame, 0 = none */
} btm_slot_telemetry_t;

/* SPSC 48 kHz stereo jitter ring buffer (12,288 stereo frames = 256 ms) */
typedef struct btm_ring {
    btm_i16 pcm[BTM_RING_FRAMES * 2u]; /* interleaved [L, R] */
    btm_u32 wr_total;                  /* producer monotonic frame counter */
    btm_u32 rd_total;                  /* consumer monotonic frame counter */
    btm_u32 target_delay_frames;       /* default 1536 (32 ms) */
    btm_u32 low_watermark_frames;      /* default 1152 (24 ms) */
    btm_u32 high_watermark_frames;     /* default 3840 (80 ms) */
    btm_u32 plc_frames;                /* total PLC-synthesized frames */
    btm_u32 overrun_frames;            /* total dropped input frames on full ring */
    btm_u32 drift_dropped;             /* total zero-crossing frames dropped */
    btm_u32 drift_duped;               /* total zero-crossing frames duplicated */
    btm_u16 underrun_count;            /* saturating slot underrun counter */
    btm_i16 last_l;                    /* last output L sample for click-free PLC fade */
    btm_i16 last_r;                    /* last output R sample for click-free PLC fade */
    btm_u8  primed;                    /* 1 once fill reached target_delay_frames */
    btm_u8  pad0;
} btm_ring_t;

/*
 * Pure-integer Broadcom BSA stale-pairing self-heal FSM.
 * Maps cleanly onto Ver. 2.01 /usr/lib/libbsa.so exports:
 *   BSA_DgEnable / BSA_DgListen / BSA_DgClose / BSA_DgDisable
 *   BSA_SecRemoveDevice / BSA_SecBond / BSA_SecSetSecurity
 */
#define BTM_FSM_IDLE                0u
#define BTM_FSM_LISTENING           1u
#define BTM_FSM_STREAMING           2u
#define BTM_FSM_STALE_PAIR_DETECTED 3u
#define BTM_FSM_BSA_SEC_REMOVE_DEV  4u
#define BTM_FSM_RE_LISTEN           5u

/* FSM input events */
#define BTM_EV_TICK                 0u
#define BTM_EV_START                1u
#define BTM_EV_STOP                 2u
#define BTM_EV_SPP_OPEN             3u
#define BTM_EV_SPP_CLOSE            4u
#define BTM_EV_AUTH_FAIL            5u /* HCI 0x05 Authentication Failure */
#define BTM_EV_KEY_MISSING          6u /* HCI 0x06 PIN or Key Missing */
#define BTM_EV_LMP_TIMEOUT          7u /* HCI 0x22 LMP Response Timeout */
#define BTM_EV_REBIND_REQ           8u /* Phone requested rebind via BTM_FLAG_REBIND_REQ */
#define BTM_EV_SEC_REMOVE_DONE      9u /* BSA_SecRemoveDevice() succeeded */
#define BTM_EV_SEC_REMOVE_FAIL      10u /* BSA_SecRemoveDevice() returned error */
#define BTM_EV_RX_ACTIVITY          11u /* Valid BTM1 frame/keepalive received */

/* FSM emitted actions (executed by live libbsa.so adapter) */
#define BTM_ACT_NONE                0u
#define BTM_ACT_DG_ENABLE_LISTEN    1u /* BSA_DgEnable + BSA_DgListen (SPP) */
#define BTM_ACT_DG_CLOSE_DISABLE    2u /* BSA_DgClose + BSA_DgDisable */
#define BTM_ACT_SEC_REMOVE_DEVICE   3u /* BSA_SecRemoveDevice(peer_bd_addr) */
#define BTM_ACT_DG_REOPEN_LISTEN    4u /* BSA_DgClose (if open) + BSA_DgListen */

/* FSM timing defaults (milliseconds) */
#define BTM_BACKOFF_INITIAL_MS      500u
#define BTM_BACKOFF_MAX_MS          8000u
#define BTM_STREAM_TIMEOUT_MS       3000u
#define BTM_HEAL_COOLDOWN_MS        15000u
#define BTM_MAX_CONSECUTIVE_HEALS   2u

typedef struct btm_bt_fsm {
    btm_u32 state;
    btm_u32 backoff_ms;
    btm_u32 retry_deadline_ms;
    btm_u32 last_rx_ms;
    btm_u32 last_heal_ms;
    btm_u32 stale_bonds_healed_total;
    btm_u32 listen_reopens_total;
    btm_u8  peer_bd_addr[6];
    btm_u8  has_peer_addr;
    btm_u8  stale_bond_healed_flag;   /* sticky for next BTA1 ack until cleared */
    btm_u8  consecutive_heals;
    btm_u8  last_error_event;
    btm_u8  pad[2];
} btm_bt_fsm_t;

/* Complete camera-side receiver aggregate (parser + ring + FSM + decode scratch) */
typedef struct btm_receiver {
    btm_parser_t         parser;
    btm_ring_t           ring;
    btm_bt_fsm_t         fsm;
    btm_slot_telemetry_t last_slot;
    btm_i16              decode_scratch[BTM_MAX_FRAME_SAMPLES * 2u];
    btm_u32              rx_frames_decoded;
    btm_u32              rx_keepalives;
    btm_u32              rx_muted_frames;
    btm_u32              rx_rebind_reqs;
    btm_u16              last_rx_flags;
    btm_u16              last_rx_peak_q15;
    btm_u8               recording;
    btm_u8               pad[3];
} btm_receiver_t;

/* ---- CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF, no reflect, xorout 0x0000) ---- */
btm_u16 btm_crc16_update(btm_u16 crc, const btm_u8 *data, btm_u32 len);
btm_u16 btm_crc16_ccitt(const btm_u8 *data, btm_u32 len);

/* ---- Pure-integer peak Q15 -> dBFS Q8.8 meter ---- */
btm_i16 btm_peak_q15_to_dbfs_q8(btm_u16 peak_q15);
btm_u8  btm_dbfs_q8_to_abs_u8(btm_i16 dbfs_q8);

/* ---- IMA-ADPCM 4:1 pure-integer codec (bit-exact with Android BtmProtocol.kt) ---- */
void    btm_ima_init(btm_ima_state_t *st, btm_i16 predictor, btm_u8 step_index);
btm_u8  btm_ima_encode_sample(btm_ima_state_t *st, btm_i16 sample);
btm_i16 btm_ima_decode_nibble(btm_ima_state_t *st, btm_u8 nibble);

/*
 * Mono IMA-ADPCM block format:
 *   4-byte header: [s16 predictor LE, u8 step_index (0..88), u8 reserved (0)]
 *   followed by (num_samples / 2) bytes of packed nibbles:
 *     low nibble (bits 0..3) = even sample 2*i
 *     high nibble (bits 4..7) = odd sample 2*i + 1
 * For num_samples = 480 (10 ms @ 48 kHz), payload_bytes = 244 B (195.2 kbps).
 */
btm_i32 btm_ima_encode_mono_block(
    btm_ima_state_t *st,
    const btm_i16 *in_mono,
    btm_u32 num_samples,
    btm_u8 *out_payload,
    btm_u32 out_cap
);

btm_i32 btm_ima_decode_mono_block_to_stereo(
    const btm_u8 *payload,
    btm_u32 payload_bytes,
    btm_i16 *out_stereo,
    btm_u32 max_frames
);

/*
 * Stereo IMA-ADPCM block format:
 *   8-byte header: L[s16 pred, u8 idx, u8 0] + R[s16 pred, u8 idx, u8 0]
 *   followed by num_frames bytes: low nibble = L sample, high nibble = R sample.
 * For num_frames = 480 (10 ms @ 48 kHz), payload_bytes = 488 B (390.4 kbps).
 */
btm_i32 btm_ima_encode_stereo_block(
    btm_ima_state_t *st_l,
    btm_ima_state_t *st_r,
    const btm_i16 *in_stereo,
    btm_u32 num_frames,
    btm_u8 *out_payload,
    btm_u32 out_cap
);

btm_i32 btm_ima_decode_stereo_block(
    const btm_u8 *payload,
    btm_u32 payload_bytes,
    btm_i16 *out_stereo,
    btm_u32 max_frames
);

/* ---- BTM1 / BTA1 framing & parsing ---- */
btm_i32 btm_encode_frame(
    btm_u16 seq,
    btm_u16 flags,
    btm_u16 sample_rate_div100,
    btm_u16 peak_q15,
    const btm_u8 *payload,
    btm_u16 payload_bytes,
    btm_u8 *out_frame,
    btm_u32 out_cap
);

void    btm_parser_init(btm_parser_t *p);
btm_u32 btm_parser_feed(
    btm_parser_t *p,
    const btm_u8 *data,
    btm_u32 len,
    btm_frame_cb_t cb,
    void *ctx
);

btm_i32 btm_encode_ack(const btm_ack_t *ack, btm_u8 out_ack[BTA_ACK_BYTES]);
btm_i32 btm_decode_ack(const btm_u8 in_ack[BTA_ACK_BYTES], btm_ack_t *out_ack);

/* ---- SPSC 48 kHz jitter ring buffer + CdLpcmPinSender slot writer ---- */
void    btm_ring_init(btm_ring_t *r, btm_u32 target_delay_frames);
void    btm_ring_reset(btm_ring_t *r);
btm_u32 btm_ring_avail_frames(const btm_ring_t *r);
btm_u32 btm_ring_free_frames(const btm_ring_t *r);
btm_u8  btm_ring_fill_ms(const btm_ring_t *r);

btm_u32 btm_ring_push_stereo(btm_ring_t *r, const btm_i16 *in_stereo, btm_u32 num_frames);
btm_u32 btm_ring_push_mono_as_stereo(btm_ring_t *r, const btm_i16 *in_mono, btm_u32 num_samples);
btm_u32 btm_ring_push_silence(btm_ring_t *r, btm_u32 num_frames);

/*
 * Outputs exact `frames` interleaved stereo s16 samples (e.g., 1536 frames = 0x1800 B
 * matching Ver. 2.01 CdLpcmPinSender 32 ms @ 48 kHz slot) with micro-PLC and gentle
 * zero-crossing drift compensation. Returns number of real (non-PLC) frames consumed.
 */
btm_u32 btm_fill_lpcm_slot(
    btm_ring_t *r,
    btm_i16 *out_s16_stereo,
    btm_u32 frames,
    btm_slot_telemetry_t *telem_out
);

/* ---- Broadcom BSA stale-pairing self-heal FSM ---- */
void    btm_fsm_init(btm_bt_fsm_t *fsm);
btm_u32 btm_fsm_step(
    btm_bt_fsm_t *fsm,
    btm_u32 event,
    btm_u32 now_ms,
    const btm_u8 *peer_bd_addr /* optional 6-byte BD_ADDR, NULL if unchanged */
);

/* ---- Integrated receiver pipeline ---- */
void    btm_receiver_init(btm_receiver_t *rx, btm_u32 target_delay_frames);
btm_u32 btm_receiver_ingest(
    btm_receiver_t *rx,
    const btm_u8 *bytes,
    btm_u32 len,
    btm_u32 now_ms,
    btm_u32 *fsm_action_out
);
btm_u32 btm_receiver_pull_lpcm_slot(
    btm_receiver_t *rx,
    btm_i16 *out_s16_stereo,
    btm_u32 frames,
    btm_slot_telemetry_t *telem_out
);
void    btm_receiver_build_ack(const btm_receiver_t *rx, btm_ack_t *out_ack);

#endif /* BT_MIC_CORE_H */
