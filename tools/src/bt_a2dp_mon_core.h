/*
 * bt_a2dp_mon_core.h — Wave 35 Feature A: Wireless Bluetooth A2DP Headphone Monitoring
 *                      Binary-Verified Ver. 2.01 Broadcom BSA A2DP Source ABI +
 *                      Pure-Integer 1 kHz Monitor Test Tone + Audio Sink Discovery Filter
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, Cortex-A53 ARMv8.0-A)
 *
 * Every libbsa.so / bsa_server struct size, field offset, IPC ID, and callback event ID
 * below was verified directly by Capstone AArch64 disassembly of Ver. 2.01:
 *   - nflasha15_unpacked/lib/libbsa.so
 *     (SHA256 4b59efa6874e09c783bd4bca5a325253287ffd3a020a1e18bc14632e6ae30187)
 *   - nflasha15_unpacked/bin/bsa_server
 *     (SHA256 4e2c75171967ceaf99ddc5f63dde64a905035802c39da16d8b4f2cb560a230ea)
 *
 * Critical Ver. 2.01 Correction Confirmed via Disassembly:
 *   - BSA_AvStopInit (libbsa.so @ 0x01709c) & bsa_sv_av_stop_hdlr (bsa_server @ 0x004dbcc0)
 *     prove tBSA_AV_STOP is { u8 pause; u8 uipc_channel; } (+0x00=pause, +0x01=uipc_channel=5),
 *     NOT reversed!
 *
 * Strictly volatile RAM-only: 0 NAND, 0 NVRAM, 0 float/libm, 0 libc heap, 0 paid licenses.
 */
#ifndef BT_A2DP_MON_CORE_H
#define BT_A2DP_MON_CORE_H

#include <stddef.h>
#include <stdint.h>

typedef uint8_t  a2_u8;
typedef uint16_t a2_u16;
typedef int16_t  a2_i16;
typedef uint32_t a2_u32;
typedef int32_t  a2_i32;
#ifndef HOST_TEST
typedef unsigned long      a2_u64;
#else
typedef unsigned long long a2_u64;
#endif

/* =========================================================================
 * 1. Module Identity, Menu Modes & Lock-Free HUD Telemetry ABI ('A2DP' v1)
 * ========================================================================= */
#define BTA2DP_MAGIC              0x50443241u /* 'A2DP' */
#define BTA2DP_VERSION            1u
#define BTA2DP_NROWS              6u
#define BTA2DP_HUD_DATA_OFF       0x0200u

/* 6 Menu Rows on exclusive dead Ver. 2.01 donor leaf 0x00FC (0x05A19850) */
#define BTA2DP_MODE_OFF           0u /* Row 0 (alias 810): Off */
#define BTA2DP_MODE_SCAN_PAIR     1u /* Row 1 (alias 811): Scan & Pair Earbuds */
#define BTA2DP_MODE_MONITOR_LIVE  2u /* Row 2 (alias 812): Monitor Live (48kHz) */
#define BTA2DP_MODE_MONITOR_LOLAT 3u /* Row 3 (alias 813): Monitor + Low-Lat */
#define BTA2DP_MODE_RECONNECT     4u /* Row 4 (alias 814): Reconnect Last BT */
#define BTA2DP_MODE_TEST_TONE     5u /* Row 5 (alias 815): Test 1kHz Tone -> BT */

/* Live link states exposed to lock-free HUD / L36 telemetry */
#define BTA2DP_STATE_OFF          0u
#define BTA2DP_STATE_INIT         1u
#define BTA2DP_STATE_SCANNING     2u
#define BTA2DP_STATE_BONDING      3u
#define BTA2DP_STATE_OPENING      4u
#define BTA2DP_STATE_STREAMING    5u
#define BTA2DP_STATE_LOWLAT       6u
#define BTA2DP_STATE_TONE         7u
#define BTA2DP_STATE_ERROR        8u

/* Diagnostic error codes */
#define BTA2DP_ERR_NONE           0u
#define BTA2DP_ERR_NO_DLSYM       1u
#define BTA2DP_ERR_NO_LIBBSA      2u
#define BTA2DP_ERR_BSA_SYM        3u
#define BTA2DP_ERR_MGT_OPEN       4u
#define BTA2DP_ERR_AV_ENABLE      5u
#define BTA2DP_ERR_AV_REG         6u
#define BTA2DP_ERR_DISC_START     7u
#define BTA2DP_ERR_NO_EARBUDS     8u
#define BTA2DP_ERR_NO_CACHED      9u
#define BTA2DP_ERR_AV_OPEN        10u
#define BTA2DP_ERR_AV_START       11u
#define BTA2DP_ERR_UIPC_OPEN      12u
#define BTA2DP_ERR_UIPC_SEND      13u
#define BTA2DP_ERR_MMAP           14u
#define BTA2DP_ERR_PTHREAD        15u

/* Audio & Timing Constants (exact 48 kHz 16-bit stereo PCM -> bsa_server SBC_Encoder) */
#define BTA2DP_SAMPLE_RATE        48000u
#define BTA2DP_CHANNELS           2u
#define BTA2DP_BITS_PER_SAMPLE    16u
#define BTA2DP_SLOT_FRAMES        1536u       /* 32.000 ms = exact CdLpcmPinSender slot */
#define BTA2DP_SLOT_BYTES         6144u       /* 0x1800 B = 1536 * 2ch * 2B */
#define BTA2DP_LOWLAT_MS          20u         /* Validated 4 <= 20 <= 80 ms in BSA_AvStart @ 0x16fd8 */
#define BTA2DP_SCAN_DURATION_S    8u          /* Standard 8 * 1.28s inquiry window */
#define BTA2DP_TONE_SLOTS         64u         /* 64 * 32 ms = 2.048 s clean 1 kHz test tone */

/* =========================================================================
 * 2. Binary-Verified Ver. 2.01 Broadcom BSA A2DP / Disc / Sec / UIPC ABI
 * ========================================================================= */
#define BTA2DP_BSA_SUCCESS               0
#define BTA2DP_BSA_ALREADY_CONNECTED     0x73 /* bsa_server MGT already open in appFw.so */
#define BTA2DP_BSA_UIPC_CH_AV_0          5u   /* Verified in BSA_AvStartInit/StopInit & uipc_cl_av_* */
#define BTA2DP_BSA_AV_CH_AUDIO           0x40u /* BSA_AvRegisterInit @ 0x16ac8 default channel */
#define BTA2DP_BSA_AV_FEEDING_PCM        5u   /* BSA_AV_MEDIA_FEEDING_PCM (48kHz 16b stereo -> SBC) */
#define BTA2DP_BSA_AV_FEEDING_SYNC       0u   /* Synchronous UIPC pull */
#define BTA2DP_BSA_AV_FEEDING_ASYNC      1u   /* Asynchronous timed feeding (4..80 ms latency) */
#define BTA2DP_BSA_AV_CP_SCMS_DEFAULT    2u   /* BSA_AvStartInit @ 0x16f48 default +0x1a */
#define BTA2DP_BSA_DISC_DEV_TYPE_BR_EDR  1u   /* BSA_DiscStartInit @ 0x11fbc default +0x20 */
#define BTA2DP_BSA_SERVICE_A2DP_SNK      0x00000010u /* BSA_A2DP_SERVICE_MASK */

/* Callback event IDs verified from libbsa.so jump tables (0x23194 & 0x20db0) */
#define BTA2DP_AV_OPEN_EVT        0u  /* IPC 0x4266 (14 B) */
#define BTA2DP_AV_CLOSE_EVT       1u  /* IPC 0x4267 (4 B)  */
#define BTA2DP_AV_START_EVT       2u  /* IPC 0x426b (24 B) */
#define BTA2DP_AV_STOP_EVT        3u  /* IPC 0x426c (6 B)  */
#define BTA2DP_AV_RC_OPEN_EVT     4u  /* IPC 0x4268 */
#define BTA2DP_AV_RC_CLOSE_EVT    5u  /* IPC 0x4269 */
#define BTA2DP_AV_DELAY_RPT_EVT   20u /* IPC 0x426a */

#define BTA2DP_DISC_NEW_EVT       0u  /* IPC 0x40cb (0x20c = 524 B) */
#define BTA2DP_DISC_CMPL_EVT      1u  /* IPC 0x40cc (0 B, p_data == NULL) */

#define BTA2DP_MGT_STATUS_EVT     0u
#define BTA2DP_MGT_DISCONNECT_EVT 1u

typedef void (*bta2dp_mgt_cback_t)(a2_u32 evt, void *p_data);
typedef void (*bta2dp_av_cback_t)(a2_u32 evt, void *p_data);
typedef void (*bta2dp_disc_cback_t)(a2_u32 evt, void *p_data);
typedef void (*bta2dp_uipc_cback_t)(void *p_buf);

/* BSA_MgtOpenInit (0x010bd4) / BSA_MgtOpen (0x010c64): 112 B */
typedef struct {
    char               uipc_path[100]; /* +0x00: "/tmp_bt/" */
    a2_u8              pad0[4];        /* +0x64 */
    bta2dp_mgt_cback_t callback;       /* +0x68 */
} bta2dp_bsa_mgt_open_t;

_Static_assert(sizeof(bta2dp_bsa_mgt_open_t) == 112u, "tBSA_MGT_OPEN == 112 B");
_Static_assert(offsetof(bta2dp_bsa_mgt_open_t, callback) == 104u, "tBSA_MGT_OPEN.callback == +104");

typedef struct {
    a2_u32 dummy[2];
} bta2dp_bsa_mgt_close_t;

/* BSA_AvEnableInit (0x016824) / BSA_AvEnable (0x0168a4): IPC 0x258, 40 B */
typedef struct {
    a2_u8             sec_mask;      /* +0x00 */
    a2_u8             pad0;          /* +0x01 */
    a2_u16            features;      /* +0x02 */
    a2_u8             aptx_caps[11]; /* +0x04 */
    a2_u8             sec_caps[11];  /* +0x0f */
    a2_u8             pad1[6];       /* +0x1a */
    bta2dp_av_cback_t p_cback;       /* +0x20 (MUST be non-NULL!) */
} bta2dp_bsa_av_enable_t;

_Static_assert(sizeof(bta2dp_bsa_av_enable_t) == 40u, "tBSA_AV_ENABLE == 40 B");
_Static_assert(offsetof(bta2dp_bsa_av_enable_t, features) == 2u, "tBSA_AV_ENABLE.features == +0x02");
_Static_assert(offsetof(bta2dp_bsa_av_enable_t, p_cback) == 0x20u, "tBSA_AV_ENABLE.p_cback == +0x20");

/* BSA_AvDisableInit (0x0169c4) / BSA_AvDisable (0x016a3c): IPC 0x259 */
typedef struct {
    a2_u16 dummy;
    a2_u16 pad0;
} bta2dp_bsa_av_disable_t;

/* BSA_AvRegisterInit (0x016ac8) / BSA_AvRegister (0x016b68): IPC 0x25a, 132 B */
typedef struct {
    a2_u8 channel;           /* +0x00: 0x40 (audio) */
    a2_u8 lt_addr;           /* +0x01 */
    a2_u8 handle;            /* +0x02: OUT handle */
    a2_u8 uipc_channel;      /* +0x03: OUT uipc_channel (5 = UIPC_CH_ID_AV_0) */
    char  service_name[128]; /* +0x04 */
} bta2dp_bsa_av_register_t;

_Static_assert(sizeof(bta2dp_bsa_av_register_t) == 132u, "tBSA_AV_REGISTER == 132 B");
_Static_assert(offsetof(bta2dp_bsa_av_register_t, handle) == 2u, "tBSA_AV_REGISTER.handle == +0x02");
_Static_assert(offsetof(bta2dp_bsa_av_register_t, uipc_channel) == 3u, "tBSA_AV_REGISTER.uipc_channel == +0x03");
_Static_assert(offsetof(bta2dp_bsa_av_register_t, service_name) == 4u, "tBSA_AV_REGISTER.service_name == +0x04");

/* BSA_AvDeregisterInit (0x016c5c) / BSA_AvDeregister (0x016cd4): IPC 0x25b */
typedef struct {
    a2_u8 handle;
    a2_u8 pad[3];
} bta2dp_bsa_av_deregister_t;

/* BSA_AvOpenInit (0x016d54) / BSA_AvOpen (0x016dd0): IPC 0x25c, wire 9 B */
typedef struct {
    a2_u8 bd_addr[6]; /* +0x00 */
    a2_u8 handle;     /* +0x06 */
    a2_u8 use_rc;     /* +0x07 */
    a2_u8 sec_mask;   /* +0x08 */
} bta2dp_bsa_av_open_t;

_Static_assert(sizeof(bta2dp_bsa_av_open_t) == 9u, "tBSA_AV_OPEN == 9 B");
_Static_assert(offsetof(bta2dp_bsa_av_open_t, handle) == 6u, "tBSA_AV_OPEN.handle == +0x06");
_Static_assert(offsetof(bta2dp_bsa_av_open_t, use_rc) == 7u, "tBSA_AV_OPEN.use_rc == +0x07");
_Static_assert(offsetof(bta2dp_bsa_av_open_t, sec_mask) == 8u, "tBSA_AV_OPEN.sec_mask == +0x08");

/* BSA_AvCloseInit (0x016e50) / BSA_AvClose (0x016ec8): IPC 0x25d */
typedef struct {
    a2_u8 handle;
    a2_u8 pad[3];
} bta2dp_bsa_av_close_t;

/* BSA_AvStartInit (0x016f48) / BSA_AvStart (0x016fd8): IPC 0x25e, 28 B */
typedef struct {
    a2_u8  format;          /* +0x00: 5 = BSA_AV_MEDIA_FEEDING_PCM */
    a2_u8  pad0[3];         /* +0x01..+0x03 */
    a2_u16 sampling_freq;   /* +0x04: 48000 */
    a2_u16 num_channel;     /* +0x06: 2 */
    a2_u8  bit_per_sample;  /* +0x08: 16 */
    a2_u8  pad1[7];         /* +0x09..+0x0f */
    a2_u8  feeding_mode;    /* +0x10: 0=sync, 1=async */
    a2_u8  pad2[3];         /* +0x11..+0x13 */
    a2_u32 latency;         /* +0x14: ms (4..80 when feeding_mode==1) */
    a2_u16 cp_id;           /* +0x18 */
    a2_u8  cp_scms_flag;    /* +0x1a: default 2 */
    a2_u8  uipc_channel;    /* +0x1b: 5 = UIPC_CH_ID_AV_0 */
} bta2dp_bsa_av_start_t;

_Static_assert(sizeof(bta2dp_bsa_av_start_t) == 28u, "tBSA_AV_START == 28 B");
_Static_assert(offsetof(bta2dp_bsa_av_start_t, sampling_freq) == 0x04u, "start.sampling_freq == +0x04");
_Static_assert(offsetof(bta2dp_bsa_av_start_t, num_channel) == 0x06u, "start.num_channel == +0x06");
_Static_assert(offsetof(bta2dp_bsa_av_start_t, bit_per_sample) == 0x08u, "start.bit_per_sample == +0x08");
_Static_assert(offsetof(bta2dp_bsa_av_start_t, feeding_mode) == 0x10u, "start.feeding_mode == +0x10");
_Static_assert(offsetof(bta2dp_bsa_av_start_t, latency) == 0x14u, "start.latency == +0x14");
_Static_assert(offsetof(bta2dp_bsa_av_start_t, uipc_channel) == 0x1bu, "start.uipc_channel == +0x1b");

/*
 * BSA_AvStopInit (0x01709c) / BSA_AvStop (0x01711c): IPC 0x25f, 2 B
 * Disassembly-verified:
 *   libbsa.so @ 0x017108: strh wzr, [x20]; mov w0, #5; strb w0, [x20, #1]
 *   bsa_server @ 0x4dbd38: ldrb w1, [x20, #1]; cmp w1, #5 (uipc_channel)
 *   bsa_server @ 0x4dbdbc: ldrb w1, [x20]                 (pause)
 */
typedef struct {
    a2_u8 pause;        /* +0x00: 0 = stop, 1 = pause */
    a2_u8 uipc_channel; /* +0x01: 5 = UIPC_CH_ID_AV_0 */
} bta2dp_bsa_av_stop_t;

_Static_assert(sizeof(bta2dp_bsa_av_stop_t) == 2u, "tBSA_AV_STOP == 2 B");
_Static_assert(offsetof(bta2dp_bsa_av_stop_t, pause) == 0u, "tBSA_AV_STOP.pause == +0x00");
_Static_assert(offsetof(bta2dp_bsa_av_stop_t, uipc_channel) == 1u, "tBSA_AV_STOP.uipc_channel == +0x01");

/* BSA_DiscStartInit (0x011fbc) / BSA_DiscStart (0x01204c): IPC 0x0c8, 40 B */
typedef struct {
    a2_u32              duration;    /* +0x00: default 8 */
    a2_u32              pad0;        /* +0x04 */
    bta2dp_disc_cback_t p_cback;     /* +0x08 (MUST be non-NULL!) */
    a2_u32              services;    /* +0x10 */
    a2_u8               pad1[12];    /* +0x14..+0x1f */
    a2_u8               device_type; /* +0x20: 1 = BR/EDR */
    a2_u8               pad2[7];     /* +0x21..+0x27 */
} bta2dp_bsa_disc_start_t;

_Static_assert(sizeof(bta2dp_bsa_disc_start_t) == 40u, "tBSA_DISC_START == 40 B");
_Static_assert(offsetof(bta2dp_bsa_disc_start_t, p_cback) == 0x08u, "disc.p_cback == +0x08");
_Static_assert(offsetof(bta2dp_bsa_disc_start_t, services) == 0x10u, "disc.services == +0x10");
_Static_assert(offsetof(bta2dp_bsa_disc_start_t, device_type) == 0x20u, "disc.device_type == +0x20");

/* BSA_DiscAbortInit (0x012128) / BSA_DiscAbort (0x0121a0): IPC 0x0c9 */
typedef struct {
    a2_u32 dummy;
} bta2dp_bsa_disc_abort_t;

/* BSA_SecBondInit (0x012888) / BSA_SecBond (0x012904): IPC 0x12d, 6 B */
typedef struct {
    a2_u8 bd_addr[6];
} bta2dp_bsa_sec_bond_t;

_Static_assert(sizeof(bta2dp_bsa_sec_bond_t) == 6u, "tBSA_SEC_BOND == 6 B");

/* Callback message layouts (verified in bsa_server & libbsa.so) */
typedef struct {
    a2_u16 status;      /* +0x00 */
    a2_u8  channel;     /* +0x02 */
    a2_u8  handle;      /* +0x03 */
    a2_u8  bd_addr[6];  /* +0x04..+0x09 */
    a2_u8  flags[4];    /* +0x0a..+0x0d */
} bta2dp_bsa_av_open_msg_t;

_Static_assert(sizeof(bta2dp_bsa_av_open_msg_t) == 14u, "tBSA_AV_OPEN_MSG == 14 B");
_Static_assert(offsetof(bta2dp_bsa_av_open_msg_t, handle) == 3u, "open_msg.handle == +0x03");
_Static_assert(offsetof(bta2dp_bsa_av_open_msg_t, bd_addr) == 4u, "open_msg.bd_addr == +0x04");

typedef struct {
    a2_u16 status;  /* +0x00 */
    a2_u8  channel; /* +0x02 */
    a2_u8  handle;  /* +0x03 */
} bta2dp_bsa_av_close_msg_t;

_Static_assert(sizeof(bta2dp_bsa_av_close_msg_t) == 4u, "tBSA_AV_CLOSE_MSG == 4 B");

typedef struct {
    a2_u16 status;                  /* +0x00 */
    a2_u8  channel;                 /* +0x02 */
    a2_u8  uipc_channel;            /* +0x03 */
    a2_u8  media_feeding[16];       /* +0x04..+0x13 */
    a2_u8  media_receiving_started; /* +0x14 */
    a2_u8  label;                   /* +0x15 */
    a2_u8  pad[2];                  /* +0x16..+0x17 */
} bta2dp_bsa_av_start_msg_t;

_Static_assert(sizeof(bta2dp_bsa_av_start_msg_t) == 24u, "tBSA_AV_START_MSG == 24 B");
_Static_assert(offsetof(bta2dp_bsa_av_start_msg_t, uipc_channel) == 3u, "start_msg.uipc_channel == +0x03");
_Static_assert(offsetof(bta2dp_bsa_av_start_msg_t, media_receiving_started) == 0x14u, "start_msg.media_rx == +0x14");

typedef struct {
    a2_u16 status;       /* +0x00 */
    a2_u8  channel;      /* +0x02 */
    a2_u8  pause;        /* +0x03 */
    a2_u8  uipc_channel; /* +0x04 */
    a2_u8  pad;          /* +0x05 */
} bta2dp_bsa_av_stop_msg_t;

_Static_assert(sizeof(bta2dp_bsa_av_stop_msg_t) == 6u, "tBSA_AV_STOP_MSG == 6 B");
_Static_assert(offsetof(bta2dp_bsa_av_stop_msg_t, pause) == 3u, "stop_msg.pause == +0x03");
_Static_assert(offsetof(bta2dp_bsa_av_stop_msg_t, uipc_channel) == 4u, "stop_msg.uipc_channel == +0x04");

/*
 * bsa_sv_bta_disc_evt_hdlr (bsa_server @ 0x4c16e0..0x4c196c):
 * Wire IPC 0x40cb sends x24 (= x21 + 4), size 0x20c (524 B).
 */
typedef struct {
    a2_u8  bd_addr[6];         /* +0x000 */
    a2_u8  class_of_device[3]; /* +0x006 */
    char   name[249];          /* +0x009 */
    a2_u8  pad0[2];            /* +0x102 */
    a2_i32 rssi;               /* +0x104 */
    a2_u32 services;           /* +0x108 */
    a2_u8  eir_vid_pid[10];    /* +0x10c */
    a2_u8  eir_data[240];      /* +0x116 */
    a2_u8  inq_result_type;    /* +0x206 */
    a2_u8  ble_addr_type;      /* +0x207 */
    a2_u8  device_type;        /* +0x208 */
    a2_u8  pad1[3];            /* +0x209..+0x20b */
} bta2dp_bsa_disc_new_msg_t;

_Static_assert(sizeof(bta2dp_bsa_disc_new_msg_t) == 0x20cu, "tBSA_DISC_NEW_MSG == 524 B");
_Static_assert(offsetof(bta2dp_bsa_disc_new_msg_t, class_of_device) == 0x06u, "disc_new.cod == +0x06");
_Static_assert(offsetof(bta2dp_bsa_disc_new_msg_t, name) == 0x09u, "disc_new.name == +0x09");
_Static_assert(offsetof(bta2dp_bsa_disc_new_msg_t, rssi) == 0x104u, "disc_new.rssi == +0x104");
_Static_assert(offsetof(bta2dp_bsa_disc_new_msg_t, services) == 0x108u, "disc_new.services == +0x108");

/* =========================================================================
 * 3. Lock-Free Peer HUD Telemetry ('A2DP' v1, 64 B @ H.data + 0x0200)
 * ========================================================================= */
struct bta2dp_hud_telemetry {
    a2_u32 magic;          /* +0x00: BTA2DP_MAGIC ('A2DP') */
    a2_u32 version;        /* +0x04: 1u */
    a2_u32 state;          /* +0x08: BTA2DP_STATE_* */
    a2_u32 mode;           /* +0x0c: BTA2DP_MODE_* (0..5) */
    a2_u32 low_latency_ms; /* +0x10: 0 (sync) or 20 (low-lat async) */
    a2_u32 slots_sent;     /* +0x14: total 32ms stereo 48kHz PCM slots pushed to UIPC ch 5 */
    a2_u32 peak_dbfs_abs;  /* +0x18: 0..96 representing -0..-96 dBFS */
    a2_u32 btab_tapped;    /* +0x1c: 1 when tapping live av-cam.bin BTAB v1 LPCM ring */
    a2_u8  bd_addr[6];     /* +0x20: active/cached earbud BD_ADDR */
    a2_u8  has_bd_addr;    /* +0x26 */
    a2_u8  pad0;           /* +0x27 */
    char   dev_name[24];   /* +0x28..+0x3f: NUL-terminated short device name */
};

_Static_assert(sizeof(struct bta2dp_hud_telemetry) == 64u, "bta2dp_hud_telemetry == 64 B");

/* =========================================================================
 * 4. Pure-Integer Helpers (0 float, 0 libc, 0 static mutable globals)
 * ========================================================================= */
static inline int bta2dp_bd_nonzero(const a2_u8 bd[6]) {
    if (!bd) return 0;
    return (bd[0] | bd[1] | bd[2] | bd[3] | bd[4] | bd[5]) != 0u;
}

static inline void bta2dp_bd_copy(a2_u8 dst[6], const a2_u8 src[6]) {
    for (a2_u32 i = 0u; i < 6u; ++i) dst[i] = src[i];
}

/*
 * Bluetooth Class of Device (CoD, 3-byte big-endian in BSA: cod[0]=Service[23:16],
 * cod[1]=MajorDev[12:8], cod[2]=MinorDev[7:2]):
 *   - Major Device Class Audio/Video: (cod[1] & 0x1F) == 0x04
 *   - Minor Device Class (cod[2] >> 2):
 *       1=Wearable Headset, 2=Hands-Free, 5=Loudspeaker, 6=Headphones,
 *       7=Portable Audio, 8=Car Audio, 10=HiFi Audio
 *   - Major Service Class Rendering bit: (cod[0] & 0x04) != 0 (0x040000)
 *   - Major Service Class Audio bit:     (cod[0] & 0x20) != 0 (0x200000)
 * Rejects phones (major=2), computers (major=1), peripherals (major=5), cameras (major=6).
 */
static inline int bta2dp_cod_is_audio_sink(const a2_u8 cod[3], a2_u32 services) {
    if ((services & BTA2DP_BSA_SERVICE_A2DP_SNK) != 0u) return 1;
    if (!cod) return 0;
    a2_u32 major_dev = (a2_u32)(cod[1] & 0x1Fu);
    if (major_dev != 0x04u) return 0;
    a2_u32 minor_dev = (a2_u32)((cod[2] >> 2) & 0x3Fu);
    if (minor_dev == 4u || minor_dev >= 11u) return 0;
    if ((cod[0] & 0x24u) != 0u) return 1;
    if (minor_dev == 1u || minor_dev == 2u || minor_dev == 5u ||
        minor_dev == 6u || minor_dev == 7u || minor_dev == 10u) {
        return 1;
    }
    return 0;
}

/*
 * Exact 48-sample 1 kHz pure sine LUT at 48,000 Hz sample rate (-18.0 dBFS, peak = 4125):
 *   48000 / 1000 = 48 exact samples/cycle -> 0.000 Hz frequency error, 0.0 DC offset!
 *   Zero floating-point instructions!
 */
static inline a2_i16 bta2dp_tone_1khz_sample(a2_u32 idx_mod_48) {
    static const a2_i16 Q[13] = {
           0,  538, 1068, 1579, 2063, 2511,
        2917, 3273, 3572, 3811, 3984, 4090, 4125
    };
    a2_u32 k = idx_mod_48 % 48u;
    if (k <= 12u) return Q[k];
    if (k <= 24u) return Q[24u - k];
    if (k <= 36u) return (a2_i16)(-Q[k - 24u]);
    return (a2_i16)(-Q[48u - k]);
}

static inline void bta2dp_fill_tone_1khz_stereo(a2_i16 *out_lr, a2_u32 nframes,
                                                a2_u32 *io_phase, int fade_in, int fade_out) {
    a2_u32 ph = io_phase ? (*io_phase % 48u) : 0u;
    for (a2_u32 i = 0u; i < nframes; ++i) {
        a2_i32 s = (a2_i32)bta2dp_tone_1khz_sample(ph);
        if (fade_in && i < 16u) {
            s = (s * (a2_i32)(i + 1u)) / 16;
        }
        if (fade_out && nframes >= 16u && i >= (nframes - 16u)) {
            a2_u32 rem = nframes - i;
            s = (s * (a2_i32)rem) / 16;
        }
        out_lr[2u * i + 0u] = (a2_i16)s;
        out_lr[2u * i + 1u] = (a2_i16)s;
        ph++;
        if (ph >= 48u) ph = 0u;
    }
    if (io_phase) *io_phase = ph;
}

#define BTA2DP_METER_HEADROOM_6DB 90u /* Exact -6 dBFS mark on -60..0 dBFS meter bar */

static inline a2_u32 bta2dp_dbfs_to_meter(a2_u32 dbfs_abs) {
    if (dbfs_abs >= 60u) return 0u;
    return ((60u - dbfs_abs) * 100u) / 60u;
}

static inline a2_u32 bta2dp_peak_to_dbfs_abs(a2_u32 pk) {
    if (pk == 0u) return 96u;
    if (pk >= 32767u) return 0u;
    /* Normalize pk into [16384..32767] by 6.02 dB octaves, then 1 dB LUT refinement */
    a2_u32 db = 0u;
    while (pk < 16384u && db < 90u) {
        pk <<= 1;
        db += 6u;
    }
    /* Midpoint thresholds for -0.5, -1.5, -2.5, -3.5, -4.5, -5.5 dB below 32768 */
    static const a2_u16 SUB[6] = { 30934u, 27571u, 24573u, 21901u, 19519u, 17396u };
    for (a2_u32 j = 0u; j < 6u; ++j) {
        if (pk < (a2_u32)SUB[j]) db++;
    }
    return (db > 96u) ? 96u : db;
}

static inline void bta2dp_pcm_peak_lr_dbfs_abs(const a2_i16 *lr, a2_u32 nframes,
                                               a2_u32 *out_l_db, a2_u32 *out_r_db) {
    if (!lr || nframes == 0u) {
        if (out_l_db) *out_l_db = 96u;
        if (out_r_db) *out_r_db = 96u;
        return;
    }
    a2_u32 pkl = 0u, pkr = 0u;
    for (a2_u32 i = 0u; i < nframes; ++i) {
        a2_i32 vl = (a2_i32)lr[2u * i + 0u];
        a2_i32 vr = (a2_i32)lr[2u * i + 1u];
        a2_u32 al = (vl < 0) ? (a2_u32)(-vl) : (a2_u32)vl;
        a2_u32 ar = (vr < 0) ? (a2_u32)(-vr) : (a2_u32)vr;
        if (al > pkl) pkl = al;
        if (ar > pkr) pkr = ar;
    }
    if (out_l_db) *out_l_db = bta2dp_peak_to_dbfs_abs(pkl);
    if (out_r_db) *out_r_db = bta2dp_peak_to_dbfs_abs(pkr);
}

static inline a2_u32 bta2dp_pcm_peak_dbfs_abs(const a2_i16 *lr, a2_u32 nframes) {
    a2_u32 dbl = 96u, dbr = 96u;
    bta2dp_pcm_peak_lr_dbfs_abs(lr, nframes, &dbl, &dbr);
    return (dbl <= dbr) ? dbl : dbr;
}

#endif /* BT_A2DP_MON_CORE_H */
