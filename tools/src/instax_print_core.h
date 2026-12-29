/*
 * instax_print_core.h -- Wave 44: Direct Bluetooth Instax Link Instant Printer
 *                        Binary-Verified Ver. 2.01 Broadcom BSA BLE GATT Client ABI +
 *                        Fujifilm Instax Link Wire Protocol (Mini / Square / Wide) +
 *                        Pure-Integer Clean-Room Baseline JPEG Decoder / Resizer / Encoder
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, Cortex-A53 ARMv8.0-A)
 *
 * Every libbsa.so / bsa_server BLE GATT Client struct size, field offset, IPC ID,
 * and callback event ID below was verified by Capstone AArch64 disassembly of Ver. 2.01:
 *   - nflasha15_unpacked/lib/libbsa.so
 *     (SHA256 4b59efa6874e09c783bd4bca5a325253287ffd3a020a1e18bc14632e6ae30187)
 *   - nflasha15_unpacked/bin/bsa_server
 *     (SHA256 4e2c75171967ceaf99ddc5f63dde64a905035802c39da16d8b4f2cb560a230ea)
 *
 * Strictly volatile RAM-only: 0 NAND, 0 NVRAM, 0 float/SIMD (-mgeneral-regs-only),
 * 0 libc heap, 0 paid Sony commercial licenses.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef INSTAX_PRINT_CORE_H
#define INSTAX_PRINT_CORE_H

#if (defined(_WIN32) || defined(__x86_64__)) && !defined(HOST_TEST)
#define HOST_TEST 1
#include "fsys_sd_common.h"
#undef HOST_TEST
#else
#include "fsys_sd_common.h"
#endif

#include <stddef.h>
#include <stdint.h>

typedef uint8_t  ix_u8;
typedef uint16_t ix_u16;
typedef int16_t  ix_i16;
typedef uint32_t ix_u32;
typedef int32_t  ix_i32;
#ifndef HOST_TEST
typedef unsigned long      ix_u64;
typedef long               ix_i64;
#else
typedef unsigned long long ix_u64;
typedef long long          ix_i64;
#endif

/* =========================================================================
 * 1. Module Identity, Menu Modes, Link States & Lock-Free HUD ABI ('INST' v1)
 * ========================================================================= */
#define INSTAX_MAGIC              0x54534E49u /* 'INST' */
#define INSTAX_VERSION            1u
#define INSTAX_NROWS              6u
#define INSTAX_HUD_DATA_OFF       0x0200u

/* 6 Menu Rows on exclusive dead Ver. 2.01 donor leaf 0x0298 (0x05A7F580, G04 #18) */
#define INSTAX_MODE_OFF           0u /* Row 0 (alias 603): Off */
#define INSTAX_MODE_SCAN_PAIR     1u /* Row 1 (alias 604): Scan & Pair Instax */
#define INSTAX_MODE_PRINT_MINI    2u /* Row 2 (alias 605): Print Latest (Mini) */
#define INSTAX_MODE_PRINT_SQUARE  3u /* Row 3 (alias 606): Print Latest (Square) */
#define INSTAX_MODE_PRINT_WIDE    4u /* Row 4 (alias 607): Print Latest (Wide) */
#define INSTAX_MODE_DRY_RUN       5u /* Row 5 (alias 608): Dry-Run Test (0 Film) */

/* Printer model IDs */
#define INSTAX_MODEL_AUTO         0u
#define INSTAX_MODEL_MINI         1u /* Instax Mini Link 1/2/3: 600x800, chunk=900, max=105 KB */
#define INSTAX_MODEL_SQUARE       2u /* Instax Square Link:     800x800, chunk=1808, max=145 KB */
#define INSTAX_MODEL_WIDE         3u /* Instax Link Wide:      1260x840, chunk=900, max=337 KB */

/* Link / job states */
#define INSTAX_STATE_OFF          0u
#define INSTAX_STATE_INIT         1u
#define INSTAX_STATE_SCANNING     2u
#define INSTAX_STATE_CONNECTING   3u
#define INSTAX_STATE_DISCOVERING  4u
#define INSTAX_STATE_READY        5u
#define INSTAX_STATE_PREPARING    6u
#define INSTAX_STATE_SENDING      7u
#define INSTAX_STATE_PRINTING     8u
#define INSTAX_STATE_DONE         9u
#define INSTAX_STATE_ERROR        10u

/* Diagnostic error codes */
#define INSTAX_ERR_NONE           0u
#define INSTAX_ERR_NO_DLSYM       1u
#define INSTAX_ERR_NO_LIBBSA      2u
#define INSTAX_ERR_BSA_SYM        3u
#define INSTAX_ERR_MGT_OPEN       4u
#define INSTAX_ERR_BLE_REG        5u
#define INSTAX_ERR_DISC_START     6u
#define INSTAX_ERR_NO_PRINTER     7u
#define INSTAX_ERR_BLE_CONN       8u
#define INSTAX_ERR_BLE_SEARCH     9u
#define INSTAX_ERR_BLE_NOTIFY     10u
#define INSTAX_ERR_BLE_WRITE      11u
#define INSTAX_ERR_NO_SD_CARD     12u
#define INSTAX_ERR_NO_PHOTO       13u
#define INSTAX_ERR_JPEG_DECODE    14u
#define INSTAX_ERR_JPEG_ENCODE    15u
#define INSTAX_ERR_ACK_TIMEOUT    16u
#define INSTAX_ERR_NO_FILM        17u
#define INSTAX_ERR_MMAP           18u
#define INSTAX_ERR_PTHREAD        19u

/* =========================================================================
 * 2. Binary-Verified Ver. 2.01 Broadcom BSA BLE GATT Client ABI
 * ========================================================================= */
#define INSTAX_BSA_SUCCESS               0
#define INSTAX_BSA_ALREADY_CONNECTED     0x73
#define INSTAX_BSA_DISC_DEV_TYPE_BLE     2u /* BLE-only scan */
#define INSTAX_BSA_DISC_DEV_TYPE_DUAL    3u /* BR/EDR + BLE scan */
#define INSTAX_BSA_DISC_NEW_EVT          0u /* IPC 0x40cb (524 B) */
#define INSTAX_BSA_DISC_CMPL_EVT         1u /* IPC 0x40cc (0 B) */

/*
 * Exact libbsa.so jump table @ 0x01cd44 / 0x02594c (IPC 0x46bf..0x46cb):
 *   IPC 0x46bf -> evt 0  (DEREGISTER)
 *   IPC 0x46c0 -> evt 1  (OPEN, 12 B)
 *   IPC 0x46c1 -> evt 2  (CANCEL_OPEN, 2 B)
 *   IPC 0x46c3 -> evt 3  (READ, 184 B)
 *   IPC 0x46c4 -> evt 4  (WRITE, 80 B)
 *   IPC 0x46c5 -> evt 5  (CONGEST, 4 B)
 *   IPC 0x46c2 -> evt 6  (CLOSE, 14 B)
 *   IPC 0x46c7 -> evt 7  (SEARCH_CMPL, 4 B)
 *   IPC 0x46c6 -> evt 8  (SEARCH_RES, 32 B)
 *   IPC 0x46c8 -> evt 9  (NOTIF, 688 B, len @ +0x54, value[602] @ +0x56)
 */
#define INSTAX_BSA_BLE_CL_DEREG_EVT       0u
#define INSTAX_BSA_BLE_CL_OPEN_EVT        1u
#define INSTAX_BSA_BLE_CL_CANCEL_OPEN_EVT 2u
#define INSTAX_BSA_BLE_CL_READ_EVT        3u
#define INSTAX_BSA_BLE_CL_WRITE_EVT       4u
#define INSTAX_BSA_BLE_CL_CONGEST_EVT     5u
#define INSTAX_BSA_BLE_CL_CLOSE_EVT       6u
#define INSTAX_BSA_BLE_CL_SEARCH_CMPL_EVT 7u
#define INSTAX_BSA_BLE_CL_SEARCH_RES_EVT  8u
#define INSTAX_BSA_BLE_CL_NOTIF_EVT       9u

#define INSTAX_BSA_GATT_WRITE_NO_RSP      1u
#define INSTAX_BSA_GATT_WRITE_RSP         2u
#define INSTAX_BSA_BLE_CL_WRITE_MAX_VAL   100u /* value[100] @ +0x3e in 0xF4 B struct */
#define INSTAX_BSA_DEFAULT_ATT_SLICE      80u  /* Safe <= 100 B inside tBSA_BLE_CL_WRITE */
#define INSTAX_BSA_SAFE_ATT_SLICE_20      20u  /* BLE 4.0 default ATT MTU-3 fallback */

typedef void (*instax_mgt_cback_t)(ix_u32 evt, void *p_data);
typedef void (*instax_disc_cback_t)(ix_u32 evt, void *p_data);
typedef void (*instax_ble_cl_cback_t)(ix_u32 evt, void *p_data);

/* Broadcom tBT_UUID: 20 B (len=2 for 16-bit, len=16 for 128-bit LE) */
typedef struct {
    ix_u16 len;    /* +0x00 */
    ix_u16 pad0;   /* +0x02 */
    ix_u8  uu[16]; /* +0x04..+0x13 (uu16 at uu[0..1], uu128 LE at uu[0..15]) */
} instax_bt_uuid_t;
_Static_assert(sizeof(instax_bt_uuid_t) == 20u, "tBT_UUID == 20 B");

/* tBSA_BLE_ID (24 B): uuid(20) + inst_id(1) + pad(3) */
typedef struct {
    instax_bt_uuid_t uuid;    /* +0x00..+0x13 */
    ix_u8            inst_id; /* +0x14 */
    ix_u8            pad[3];  /* +0x15..+0x17 */
} instax_ble_id_t;
_Static_assert(sizeof(instax_ble_id_t) == 24u, "tBSA_BLE_ID == 24 B");

/* tBSA_BLE_SRVC_ID (28 B): id(24) + is_primary(1) + pad(3) */
typedef struct {
    instax_ble_id_t id;         /* +0x00..+0x17 */
    ix_u8           is_primary; /* +0x18 */
    ix_u8           pad[3];     /* +0x19..+0x1b */
} instax_ble_srvc_id_t;
_Static_assert(sizeof(instax_ble_srvc_id_t) == 28u, "tBSA_BLE_SRVC_ID == 28 B");

/* tBSA_BLE_CL_CHAR_ID (52 B = 0x34): srvc_id(28) + char_id(24) */
typedef struct {
    instax_ble_srvc_id_t srvc_id; /* +0x00..+0x1b */
    instax_ble_id_t      char_id; /* +0x1c..+0x33 */
} instax_ble_char_id_t;
_Static_assert(sizeof(instax_ble_char_id_t) == 52u, "tBSA_BLE_CL_CHAR_ID == 52 B");

/* tBSA_BLE_CL_CHAR_DESCR_ID (76 B = 0x4c): char_id(52) + descr_id(24) */
typedef struct {
    instax_ble_char_id_t char_id;  /* +0x00..+0x33 */
    instax_ble_id_t      descr_id; /* +0x34..+0x4b */
} instax_ble_descr_id_t;
_Static_assert(sizeof(instax_ble_descr_id_t) == 76u, "tBSA_BLE_CL_CHAR_DESCR_ID == 76 B");

/* BSA_MgtOpen: 112 B (verified libbsa.so @ 0x010bd4) */
typedef struct {
    char               uipc_path[100]; /* +0x00 */
    ix_u8              pad0[4];        /* +0x64 */
    instax_mgt_cback_t callback;       /* +0x68 */
} instax_bsa_mgt_open_t;
_Static_assert(sizeof(instax_bsa_mgt_open_t) == 112u, "tBSA_MGT_OPEN == 112 B");

typedef struct { ix_u32 dummy[2]; } instax_bsa_mgt_close_t;

/* BSA_DiscStart: 40 B (verified libbsa.so @ 0x011fbc) */
typedef struct {
    ix_u32              duration;    /* +0x00 */
    ix_u32              pad0;        /* +0x04 */
    instax_disc_cback_t p_cback;     /* +0x08 */
    ix_u32              services;    /* +0x10 */
    ix_u8               pad1[12];    /* +0x14..+0x1f */
    ix_u8               device_type; /* +0x20: 2=BLE, 3=Dual */
    ix_u8               pad2[7];     /* +0x21..+0x27 */
} instax_bsa_disc_start_t;
_Static_assert(sizeof(instax_bsa_disc_start_t) == 40u, "tBSA_DISC_START == 40 B");

typedef struct { ix_u32 dummy; } instax_bsa_disc_abort_t;

/* BSA_DISC_NEW_EVT message: 524 B (0x20c) */
typedef struct {
    ix_u8  bd_addr[6];         /* +0x000 */
    ix_u8  class_of_device[3]; /* +0x006 */
    char   name[249];          /* +0x009 */
    ix_u8  pad0[2];            /* +0x102 */
    ix_i32 rssi;               /* +0x104 */
    ix_u32 services;           /* +0x108 */
    ix_u8  eir_vid_pid[10];    /* +0x10c */
    ix_u8  eir_data[240];      /* +0x116 */
    ix_u8  inq_result_type;    /* +0x206 */
    ix_u8  ble_addr_type;      /* +0x207 */
    ix_u8  device_type;        /* +0x208 */
    ix_u8  pad1[3];            /* +0x209..+0x20b */
} instax_bsa_disc_new_msg_t;
_Static_assert(sizeof(instax_bsa_disc_new_msg_t) == 0x20cu, "tBSA_DISC_NEW_MSG == 524 B");

/* BSA_BleClAppRegister: 0x20 = 32 B (libbsa.so @ 0x1b3e8: w2=0x20, p_cback=+0x18, client_if=+0x14) */
typedef struct {
    instax_bt_uuid_t      uuid;      /* +0x00..+0x13 */
    ix_u8                 client_if; /* +0x14 OUT */
    ix_u8                 pad0[3];   /* +0x15..+0x17 */
    instax_ble_cl_cback_t p_cback;   /* +0x18 */
} instax_bsa_ble_cl_reg_t;
_Static_assert(sizeof(instax_bsa_ble_cl_reg_t) == 0x20u, "tBSA_BLE_CL_REGISTER == 32 B");
_Static_assert(offsetof(instax_bsa_ble_cl_reg_t, client_if) == 0x14u, "reg.client_if == +0x14");
_Static_assert(offsetof(instax_bsa_ble_cl_reg_t, p_cback)   == 0x18u, "reg.p_cback == +0x18");

typedef struct { ix_u8 client_if; ix_u8 pad[3]; } instax_bsa_ble_cl_dereg_t;

/* BSA_BleClConnect: 8 B (libbsa.so @ 0x1b578: w2=8; bsa_server @ 0x4e82fc: client_if=+0, bda=+1, is_direct=+7) */
typedef struct {
    ix_u8 client_if;  /* +0x00 */
    ix_u8 bd_addr[6]; /* +0x01..+0x06 */
    ix_u8 is_direct;  /* +0x07 */
} instax_bsa_ble_cl_open_t;
_Static_assert(sizeof(instax_bsa_ble_cl_open_t) == 8u, "tBSA_BLE_CL_OPEN == 8 B");

/* BSA_BleClClose: 2 B (libbsa.so @ 0x1b768: w2=2) */
typedef struct {
    ix_u16 conn_id; /* +0x00 */
} instax_bsa_ble_cl_close_t;
_Static_assert(sizeof(instax_bsa_ble_cl_close_t) == 2u, "tBSA_BLE_CL_CLOSE == 2 B");

/* BSA_BleClSearch: 0x18 = 24 B (libbsa.so @ 0x1b864: w2=0x18) */
typedef struct {
    ix_u16           conn_id; /* +0x00 */
    ix_u16           pad0;    /* +0x02 */
    instax_bt_uuid_t uuid;    /* +0x04..+0x17 */
} instax_bsa_ble_cl_search_t;
_Static_assert(sizeof(instax_bsa_ble_cl_search_t) == 0x18u, "tBSA_BLE_CL_SEARCH == 24 B");

/* BSA_BleClNotifRegister: 0x40 = 64 B (libbsa.so @ 0x1bd74: w2=0x40) */
typedef struct {
    ix_u8                client_if;  /* +0x00 */
    ix_u8                bd_addr[6]; /* +0x01..+0x06 */
    ix_u8                pad0;       /* +0x07 */
    instax_ble_char_id_t notif_id;   /* +0x08..+0x3b */
    ix_u8                pad1[4];    /* +0x3c..+0x3f */
} instax_bsa_ble_cl_notifreg_t;
_Static_assert(sizeof(instax_bsa_ble_cl_notifreg_t) == 0x40u, "tBSA_BLE_CL_NOTIFREG == 64 B");

/*
 * BSA_BleClWrite: 0xF4 = 244 B (libbsa.so @ 0x1ba74: w2=0xf4; bsa_server @ 0x4e7d4c):
 *   +0x00 conn_id(u16)
 *   +0x04 char_id(52 B)
 *   +0x38 write_type(u8: 1=NO_RSP, 2=RSP)
 *   +0x3a len(u16)
 *   +0x3c offset(u16)
 *   +0x3e value[100]
 *   +0xa2 auth_req(u8)
 *   +0xa4 descr_id(76 B)
 *   +0xf0 descr(u8: 0=char value, 1=char descriptor e.g. CCCD 0x2902)
 */
typedef struct {
    ix_u16                conn_id;    /* +0x00 */
    ix_u16                pad0;       /* +0x02 */
    instax_ble_char_id_t  char_id;    /* +0x04..+0x37 */
    ix_u8                 write_type; /* +0x38 */
    ix_u8                 pad1;       /* +0x39 */
    ix_u16                len;        /* +0x3a */
    ix_u16                offset;     /* +0x3c */
    ix_u8                 value[100]; /* +0x3e..+0xa1 */
    ix_u8                 auth_req;   /* +0xa2 */
    ix_u8                 pad2;       /* +0xa3 */
    instax_ble_descr_id_t descr_id;   /* +0xa4..+0xef */
    ix_u8                 descr;      /* +0xf0 */
    ix_u8                 pad3[3];    /* +0xf1..+0xf3 */
} instax_bsa_ble_cl_write_t;
_Static_assert(sizeof(instax_bsa_ble_cl_write_t) == 0xf4u, "tBSA_BLE_CL_WRITE == 244 B");
_Static_assert(offsetof(instax_bsa_ble_cl_write_t, char_id)    == 0x04u, "write.char_id == +0x04");
_Static_assert(offsetof(instax_bsa_ble_cl_write_t, write_type) == 0x38u, "write.write_type == +0x38");
_Static_assert(offsetof(instax_bsa_ble_cl_write_t, len)        == 0x3au, "write.len == +0x3a");
_Static_assert(offsetof(instax_bsa_ble_cl_write_t, value)      == 0x3eu, "write.value == +0x3e");
_Static_assert(offsetof(instax_bsa_ble_cl_write_t, auth_req)   == 0xa2u, "write.auth_req == +0xa2");
_Static_assert(offsetof(instax_bsa_ble_cl_write_t, descr_id)   == 0xa4u, "write.descr_id == +0xa4");
_Static_assert(offsetof(instax_bsa_ble_cl_write_t, descr)      == 0xf0u, "write.descr == +0xf0");

/* BLE Client Callback Event Payloads (verified bsa_server @ 0x4e88c0..0x4e9098) */
typedef struct {
    ix_u16 status;     /* +0x00 */
    ix_u16 conn_id;    /* +0x02 */
    ix_u8  client_if;  /* +0x04 */
    ix_u8  bd_addr[6]; /* +0x05..+0x0a */
    ix_u8  pad0;       /* +0x0b */
} instax_bsa_ble_cl_open_msg_t;
_Static_assert(sizeof(instax_bsa_ble_cl_open_msg_t) == 12u, "tBSA_BLE_CL_OPEN_MSG == 12 B");

typedef struct {
    ix_u16 status;  /* +0x00 */
    ix_u16 conn_id; /* +0x02 */
} instax_bsa_ble_cl_search_cmpl_msg_t;
_Static_assert(sizeof(instax_bsa_ble_cl_search_cmpl_msg_t) == 4u, "tBSA_BLE_CL_SEARCH_CMPL == 4 B");

typedef struct {
    ix_u16 conn_id; /* +0x00 */
    ix_u16 status;  /* +0x02 */
} instax_bsa_ble_cl_write_msg_t;

typedef struct {
    ix_u16 conn_id;    /* +0x00 */
    ix_u8  bda[6];     /* +0x02..+0x07 */
    ix_u8  char_id[76];/* +0x08..+0x53 */
    ix_u16 len;        /* +0x54 */
    ix_u8  value[602]; /* +0x56..+0x2af (exact bsa_server 0x4e9048: add x0,x20,#0x56; mov x3,#0x25a) */
} instax_bsa_ble_cl_notif_msg_t;
_Static_assert(sizeof(instax_bsa_ble_cl_notif_msg_t) == 0x2b0u, "tBSA_BLE_CL_NOTIF_MSG == 688 B");
_Static_assert(offsetof(instax_bsa_ble_cl_notif_msg_t, len)   == 0x54u, "notif.len == +0x54");
_Static_assert(offsetof(instax_bsa_ble_cl_notif_msg_t, value) == 0x56u, "notif.value == +0x56");

/* =========================================================================
 * 3. Lock-Free Peer HUD Telemetry ('INST' v1, 64 B @ H.data + 0x0200)
 * ========================================================================= */
struct instax_hud_telemetry {
    ix_u32 magic;           /* +0x00: INSTAX_MAGIC ('INST') */
    ix_u32 version;         /* +0x04: 1u */
    ix_u32 state;           /* +0x08: INSTAX_STATE_* */
    ix_u32 mode;            /* +0x0c: INSTAX_MODE_* (0..5) */
    ix_u32 model;           /* +0x10: INSTAX_MODEL_* (0..3) */
    ix_u32 battery_pct;     /* +0x14: 0..100 */
    ix_u32 photos_left;     /* +0x18: 0..10 */
    ix_u32 is_charging;     /* +0x1c: 0/1 */
    ix_u32 progress_pct;    /* +0x20: 0..100 */
    ix_u32 prints_done;     /* +0x24: completed prints / dry-runs */
    ix_u32 last_err;        /* +0x28: INSTAX_ERR_* */
    char   printer_name[20];/* +0x2c..+0x3f: e.g. "INSTAX-12345678" */
};
_Static_assert(sizeof(struct instax_hud_telemetry) == 64u, "instax_hud_telemetry == 64 B");

/* =========================================================================
 * 4. Fujifilm Instax Link BLE GATT Wire Protocol (Mini / Square / Wide)
 * ========================================================================= */
#define INSTAX_PKT_HDR_TX_0       0x41u /* 'A' host -> printer */
#define INSTAX_PKT_HDR_TX_1       0x62u /* 'b' */
#define INSTAX_PKT_HDR_RX_0       0x61u /* 'a' printer -> host */
#define INSTAX_PKT_HDR_RX_1       0x42u /* 'B' */

/* Exact Instax Link Opcodes (op1, op2) */
#define INSTAX_OP_INFO_G          0x00u
#define INSTAX_OP_SUPPORT_INFO    0x02u /* (0x00, 0x02): payload [0]=ImageSupport, [1]=Battery, [2]=Func/Film */
#define INSTAX_INFO_IMAGE_SUPPORT 0x00u
#define INSTAX_INFO_BATTERY       0x01u
#define INSTAX_INFO_PRINTER_FUNC  0x02u

#define INSTAX_OP_PRINT_G         0x10u
#define INSTAX_OP_DL_START        0x00u /* (0x10, 0x00): payload 02 00 00 00 <u32_be len> */
#define INSTAX_OP_DL_DATA         0x01u /* (0x10, 0x01): payload <u32_be idx> <chunk[chunk_size]> */
#define INSTAX_OP_DL_END          0x02u /* (0x10, 0x02): payload empty */
#define INSTAX_OP_DL_CANCEL       0x03u /* (0x10, 0x03): payload empty */
#define INSTAX_OP_PRINT_EXEC      0x80u /* (0x10, 0x80): physical print motor trigger */

#define INSTAX_OP_MISC_G          0x30u
#define INSTAX_OP_LED_PATTERN     0x01u /* (0x30, 0x01): RGB LED feedback pattern */

/* Exact per-model profiles */
#define INSTAX_MINI_W             600u
#define INSTAX_MINI_H             800u
#define INSTAX_MINI_CHUNK         900u
#define INSTAX_MINI_MAX_BYTES     105000u

#define INSTAX_SQUARE_W           800u
#define INSTAX_SQUARE_H           800u
#define INSTAX_SQUARE_CHUNK       1808u
#define INSTAX_SQUARE_MAX_BYTES   145000u

#define INSTAX_WIDE_W             1260u
#define INSTAX_WIDE_H             840u
#define INSTAX_WIDE_CHUNK         900u
#define INSTAX_WIDE_MAX_BYTES     337000u

#define INSTAX_MAX_CHUNK_BYTES    1808u
#define INSTAX_MAX_PKT_BYTES      (7u + 4u + INSTAX_MAX_CHUNK_BYTES) /* 1819 B */

/*
 * 128-bit Instax Link BLE UUIDs (little-endian 16-byte arrays for Broadcom BSA tBT_UUID):
 *   Service: 70954782-2d83-473d-9e5f-81e1d02d5273
 *   Write:   70954783-2d83-473d-9e5f-81e1d02d5273
 *   Notify:  70954784-2d83-473d-9e5f-81e1d02d5273
 */
static inline void instax_fill_uuid128(instax_bt_uuid_t *u, ix_u8 byte12) {
    static const ix_u8 base_le[16] = {
        0x73u, 0x52u, 0x2du, 0xd0u, 0xe1u, 0x81u, 0x5fu, 0x9eu,
        0x3du, 0x47u, 0x83u, 0x2du, 0x82u, 0x47u, 0x95u, 0x70u
    };
    u->len  = 16u;
    u->pad0 = 0u;
    for (ix_u32 i = 0u; i < 16u; i++) u->uu[i] = base_le[i];
    u->uu[12] = byte12; /* 0x82=Service, 0x83=Write, 0x84=Notify */
}

static inline void instax_fill_uuid16(instax_bt_uuid_t *u, ix_u16 uuid16) {
    u->len  = 2u;
    u->pad0 = 0u;
    for (ix_u32 i = 0u; i < 16u; i++) u->uu[i] = 0u;
    u->uu[0] = (ix_u8)(uuid16 & 0xFFu);
    u->uu[1] = (ix_u8)((uuid16 >> 8) & 0xFFu);
}

typedef struct {
    ix_u16 width;
    ix_u16 height;
    ix_u16 chunk_size;
    ix_u16 pad0;
    ix_u32 max_jpeg_bytes;
    ix_u32 model_id;
} instax_model_spec_t;

static inline instax_model_spec_t instax_model_spec(ix_u32 model_id) {
    instax_model_spec_t s;
    s.pad0 = 0u;
    if (model_id == INSTAX_MODEL_SQUARE) {
        s.width = INSTAX_SQUARE_W; s.height = INSTAX_SQUARE_H;
        s.chunk_size = INSTAX_SQUARE_CHUNK; s.max_jpeg_bytes = INSTAX_SQUARE_MAX_BYTES;
        s.model_id = INSTAX_MODEL_SQUARE;
    } else if (model_id == INSTAX_MODEL_WIDE) {
        s.width = INSTAX_WIDE_W; s.height = INSTAX_WIDE_H;
        s.chunk_size = INSTAX_WIDE_CHUNK; s.max_jpeg_bytes = INSTAX_WIDE_MAX_BYTES;
        s.model_id = INSTAX_MODEL_WIDE;
    } else {
        s.width = INSTAX_MINI_W; s.height = INSTAX_MINI_H;
        s.chunk_size = INSTAX_MINI_CHUNK; s.max_jpeg_bytes = INSTAX_MINI_MAX_BYTES;
        s.model_id = INSTAX_MODEL_MINI;
    }
    return s;
}

/* Exact Instax BLE one's-complement sum checksum: (255 - (sum & 255)) & 255 */
static inline ix_u8 instax_checksum(const ix_u8 *buf, ix_u32 len) {
    ix_u32 s = 0u;
    for (ix_u32 i = 0u; i < len; i++) s += (ix_u32)buf[i];
    return (ix_u8)((255u - (s & 255u)) & 255u);
}

static inline int instax_validate_checksum(const ix_u8 *pkt, ix_u32 len) {
    if (!pkt || len < 7u) return 0;
    ix_u32 s = 0u;
    for (ix_u32 i = 0u; i < len; i++) s += (ix_u32)pkt[i];
    return ((s & 255u) == 255u) ? 1 : 0;
}

static inline ix_u32 instax_build_packet(
    ix_u8 op1, ix_u8 op2,
    const ix_u8 *payload, ix_u32 payload_len,
    ix_u8 *out, ix_u32 out_cap
) {
    ix_u32 total = 7u + payload_len;
    if (!out || total > out_cap || total > 0xFFFFu) return 0u;
    out[0] = INSTAX_PKT_HDR_TX_0;
    out[1] = INSTAX_PKT_HDR_TX_1;
    out[2] = (ix_u8)((total >> 8) & 0xFFu);
    out[3] = (ix_u8)(total & 0xFFu);
    out[4] = op1;
    out[5] = op2;
    for (ix_u32 i = 0u; i < payload_len; i++) out[6u + i] = payload[i];
    out[6u + payload_len] = instax_checksum(out, 6u + payload_len);
    return total;
}

typedef struct {
    ix_u8  valid;
    ix_u8  op1;
    ix_u8  op2;
    ix_u8  status;
    ix_u8  info_type;
    ix_u8  battery_state;
    ix_u8  battery_pct;
    ix_u8  photos_left;
    ix_u8  is_charging;
    ix_u8  pad0;
    ix_u16 img_w;
    ix_u16 img_h;
    ix_u16 pad1;
    ix_u32 detected_model;
} instax_resp_t;

static inline int instax_parse_response(const ix_u8 *pkt, ix_u32 len, instax_resp_t *out) {
    if (!out) return 0;
    for (ix_u32 i = 0u; i < (ix_u32)sizeof(*out); i++) ((ix_u8 *)out)[i] = 0u;
    if (!pkt || len < 8u) return 0;
    if (pkt[0] != INSTAX_PKT_HDR_RX_0 || pkt[1] != INSTAX_PKT_HDR_RX_1) return 0;
    ix_u32 declared = ((ix_u32)pkt[2] << 8) | (ix_u32)pkt[3];
    if (declared < 8u || declared > len) return 0;
    if (!instax_validate_checksum(pkt, declared)) return 0;

    out->valid  = 1u;
    out->op1    = pkt[4];
    out->op2    = pkt[5];
    out->status = pkt[6];

    if (out->op1 == INSTAX_OP_INFO_G && out->op2 == INSTAX_OP_SUPPORT_INFO && declared >= 9u) {
        out->info_type = pkt[7];
        if (out->info_type == INSTAX_INFO_IMAGE_SUPPORT && declared >= 13u) {
            out->img_w = (ix_u16)(((ix_u16)pkt[8] << 8) | pkt[9]);
            out->img_h = (ix_u16)(((ix_u16)pkt[10] << 8) | pkt[11]);
            if (out->img_w == INSTAX_MINI_W && out->img_h == INSTAX_MINI_H) {
                out->detected_model = INSTAX_MODEL_MINI;
            } else if (out->img_w == INSTAX_SQUARE_W && out->img_h == INSTAX_SQUARE_H) {
                out->detected_model = INSTAX_MODEL_SQUARE;
            } else if (out->img_w == INSTAX_WIDE_W && out->img_h == INSTAX_WIDE_H) {
                out->detected_model = INSTAX_MODEL_WIDE;
            }
        } else if (out->info_type == INSTAX_INFO_BATTERY && declared >= 11u) {
            out->battery_state = pkt[8];
            out->battery_pct   = (pkt[9] <= 100u) ? pkt[9] : 100u;
        } else if (out->info_type == INSTAX_INFO_PRINTER_FUNC && declared >= 10u) {
            ix_u8 b = pkt[8];
            out->photos_left = (ix_u8)(b & 0x0Fu);
            out->is_charging = (ix_u8)((b >> 7) & 1u);
        }
    }
    return 1;
}

/* Match BLE discovery result against Fujifilm Instax Link printers (name OR 128-bit UUID in EIR) */
static inline int instax_is_printer_adv(const char *name, const ix_u8 *eir, ix_u32 eir_len, char *out_name, ix_u32 out_cap) {
    int matched = 0;
    char found_nm[24];
    found_nm[0] = '\0';

    if (name && name[0] != '\0') {
        ix_u32 n = 0u;
        while (name[n] != '\0' && n < 23u) { found_nm[n] = name[n]; n++; }
        found_nm[n] = '\0';
        if (n >= 6u) {
            static const char want[6] = { 'I', 'N', 'S', 'T', 'A', 'X' };
            int eq = 1;
            for (ix_u32 i = 0u; i < 6u; i++) {
                char c = found_nm[i];
                if (c >= 'a' && c <= 'z') c = (char)(c - 32);
                if (c != want[i]) { eq = 0; break; }
            }
            if (eq) matched = 1;
        }
    }

    if (eir && eir_len >= 2u) {
        instax_bt_uuid_t svc;
        instax_fill_uuid128(&svc, 0x82u);
        ix_u32 pos = 0u;
        while (pos + 2u <= eir_len) {
            ix_u8 flen = eir[pos];
            if (flen == 0u || pos + 1u + (ix_u32)flen > eir_len) break;
            ix_u8 ftype = eir[pos + 1u];
            const ix_u8 *fdata = &eir[pos + 2u];
            ix_u32 dlen = (ix_u32)flen - 1u;

            if ((ftype == 0x08u || ftype == 0x09u) && dlen >= 6u) {
                if (found_nm[0] == '\0') {
                    ix_u32 cp = (dlen < 23u) ? dlen : 23u;
                    for (ix_u32 i = 0u; i < cp; i++) found_nm[i] = (char)fdata[i];
                    found_nm[cp] = '\0';
                }
                static const char want[6] = { 'I', 'N', 'S', 'T', 'A', 'X' };
                int eq = 1;
                for (ix_u32 i = 0u; i < 6u; i++) {
                    char c = (char)fdata[i];
                    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
                    if (c != want[i]) { eq = 0; break; }
                }
                if (eq) matched = 1;
            } else if ((ftype == 0x06u || ftype == 0x07u) && dlen >= 16u) {
                for (ix_u32 off = 0u; off + 16u <= dlen; off += 16u) {
                    int eq = 1;
                    for (ix_u32 b = 0u; b < 16u; b++) {
                        if (fdata[off + b] != svc.uu[b]) { eq = 0; break; }
                    }
                    if (eq) { matched = 1; break; }
                }
            }
            pos += 1u + (ix_u32)flen;
        }
    }

    if (matched && out_name && out_cap > 0u) {
        const char *src = (found_nm[0] != '\0') ? found_nm : "INSTAX-LINK";
        ix_u32 i = 0u;
        while (src[i] != '\0' && i + 1u < out_cap) { out_name[i] = src[i]; i++; }
        out_name[i] = '\0';
    }
    return matched;
}

/* =========================================================================
 * 5. Instax Print Transfer State Machine + BLE ATT Sub-Packet Slicer
 * ========================================================================= */
#define INSTAX_TX_PHASE_START     0u
#define INSTAX_TX_PHASE_DATA      1u
#define INSTAX_TX_PHASE_END       2u
#define INSTAX_TX_PHASE_PRINT     3u
#define INSTAX_TX_PHASE_STATUS    4u
#define INSTAX_TX_PHASE_DONE      5u

typedef struct {
    const ix_u8 *jpeg;
    ix_u32       jpeg_len;
    ix_u32       chunk_size;
    ix_u32       total_chunks;
    ix_u32       cur_chunk;
    ix_u32       phase;
    ix_u32       dry_run;
    ix_u32       att_mtu_slice; /* 20..100 B */
    ix_u32       cur_pkt_len;
    ix_u32       cur_pkt_off;
    ix_u8        cur_pkt[INSTAX_MAX_PKT_BYTES];
} instax_tx_ctx_t;

static inline ix_u32 instax_tx_build_current_packet(instax_tx_ctx_t *tx) {
    tx->cur_pkt_len = 0u;
    tx->cur_pkt_off = 0u;
    if (tx->phase == INSTAX_TX_PHASE_START) {
        ix_u8 pl[8];
        pl[0] = 0x02u; pl[1] = 0x00u; pl[2] = 0x00u; pl[3] = 0x00u;
        pl[4] = (ix_u8)((tx->jpeg_len >> 24) & 0xFFu);
        pl[5] = (ix_u8)((tx->jpeg_len >> 16) & 0xFFu);
        pl[6] = (ix_u8)((tx->jpeg_len >> 8)  & 0xFFu);
        pl[7] = (ix_u8)(tx->jpeg_len & 0xFFu);
        tx->cur_pkt_len = instax_build_packet(INSTAX_OP_PRINT_G, INSTAX_OP_DL_START, pl, 8u, tx->cur_pkt, sizeof(tx->cur_pkt));
    } else if (tx->phase == INSTAX_TX_PHASE_DATA) {
        ix_u32 cs = tx->chunk_size;
        if (cs == 0u || cs > INSTAX_MAX_CHUNK_BYTES) return 0u;
        ix_u8 pl[4u + INSTAX_MAX_CHUNK_BYTES];
        ix_u32 idx = tx->cur_chunk;
        pl[0] = (ix_u8)((idx >> 24) & 0xFFu);
        pl[1] = (ix_u8)((idx >> 16) & 0xFFu);
        pl[2] = (ix_u8)((idx >> 8)  & 0xFFu);
        pl[3] = (ix_u8)(idx & 0xFFu);
        ix_u32 off = idx * cs;
        for (ix_u32 i = 0u; i < cs; i++) {
            pl[4u + i] = (off + i < tx->jpeg_len) ? tx->jpeg[off + i] : 0u;
        }
        tx->cur_pkt_len = instax_build_packet(INSTAX_OP_PRINT_G, INSTAX_OP_DL_DATA, pl, 4u + cs, tx->cur_pkt, sizeof(tx->cur_pkt));
    } else if (tx->phase == INSTAX_TX_PHASE_END) {
        tx->cur_pkt_len = instax_build_packet(INSTAX_OP_PRINT_G, INSTAX_OP_DL_END, (const ix_u8 *)0, 0u, tx->cur_pkt, sizeof(tx->cur_pkt));
    } else if (tx->phase == INSTAX_TX_PHASE_PRINT) {
        tx->cur_pkt_len = instax_build_packet(INSTAX_OP_PRINT_G, INSTAX_OP_PRINT_EXEC, (const ix_u8 *)0, 0u, tx->cur_pkt, sizeof(tx->cur_pkt));
    } else if (tx->phase == INSTAX_TX_PHASE_STATUS) {
        ix_u8 info_arg = INSTAX_INFO_PRINTER_FUNC;
        tx->cur_pkt_len = instax_build_packet(INSTAX_OP_INFO_G, INSTAX_OP_SUPPORT_INFO, &info_arg, 1u, tx->cur_pkt, sizeof(tx->cur_pkt));
    }
    return tx->cur_pkt_len;
}

static inline int instax_tx_init(
    instax_tx_ctx_t *tx,
    const ix_u8 *jpeg, ix_u32 jpeg_len,
    ix_u32 chunk_size, ix_u32 dry_run, ix_u32 att_slice
) {
    if (!tx || !jpeg || jpeg_len < 64u || chunk_size == 0u || chunk_size > INSTAX_MAX_CHUNK_BYTES) return 0;
    tx->jpeg          = jpeg;
    tx->jpeg_len      = jpeg_len;
    tx->chunk_size    = chunk_size;
    tx->total_chunks  = (jpeg_len + chunk_size - 1u) / chunk_size;
    tx->cur_chunk     = 0u;
    tx->phase         = INSTAX_TX_PHASE_START;
    tx->dry_run       = dry_run ? 1u : 0u;
    tx->att_mtu_slice = (att_slice >= 20u && att_slice <= INSTAX_BSA_BLE_CL_WRITE_MAX_VAL)
                        ? att_slice : INSTAX_BSA_DEFAULT_ATT_SLICE;
    return (instax_tx_build_current_packet(tx) > 0u) ? 1 : 0;
}

/* Return next <= att_mtu_slice byte slice for BSA_BleClWrite; 0 when current packet is fully sent */
static inline ix_u32 instax_tx_next_ble_slice(instax_tx_ctx_t *tx, ix_u8 *out_slice, ix_u32 cap) {
    if (!tx || !out_slice || tx->cur_pkt_off >= tx->cur_pkt_len) return 0u;
    ix_u32 rem = tx->cur_pkt_len - tx->cur_pkt_off;
    ix_u32 n   = tx->att_mtu_slice;
    if (n > cap) n = cap;
    if (n > rem) n = rem;
    for (ix_u32 i = 0u; i < n; i++) out_slice[i] = tx->cur_pkt[tx->cur_pkt_off + i];
    tx->cur_pkt_off += n;
    return n;
}

/* Advance transfer state machine after printer ACK notification; returns 1 if more packets remain */
static inline int instax_tx_advance_on_ack(instax_tx_ctx_t *tx) {
    if (!tx) return 0;
    if (tx->phase == INSTAX_TX_PHASE_START) {
        tx->phase     = INSTAX_TX_PHASE_DATA;
        tx->cur_chunk = 0u;
    } else if (tx->phase == INSTAX_TX_PHASE_DATA) {
        tx->cur_chunk++;
        if (tx->cur_chunk >= tx->total_chunks) tx->phase = INSTAX_TX_PHASE_END;
    } else if (tx->phase == INSTAX_TX_PHASE_END) {
        tx->phase = tx->dry_run ? INSTAX_TX_PHASE_DONE : INSTAX_TX_PHASE_PRINT;
    } else if (tx->phase == INSTAX_TX_PHASE_PRINT) {
        tx->phase = INSTAX_TX_PHASE_STATUS;
    } else {
        tx->phase = INSTAX_TX_PHASE_DONE;
    }
    if (tx->phase == INSTAX_TX_PHASE_DONE) {
        tx->cur_pkt_len = 0u;
        tx->cur_pkt_off = 0u;
        return 0;
    }
    return (instax_tx_build_current_packet(tx) > 0u) ? 1 : 0;
}

static inline ix_u32 instax_tx_progress_pct(const instax_tx_ctx_t *tx) {
    if (!tx || tx->total_chunks == 0u) return 0u;
    if (tx->phase == INSTAX_TX_PHASE_START) return 2u;
    if (tx->phase == INSTAX_TX_PHASE_DATA) {
        ix_u32 p = 4u + (tx->cur_chunk * 90u) / tx->total_chunks;
        return (p > 94u) ? 94u : p;
    }
    if (tx->phase == INSTAX_TX_PHASE_END)    return 96u;
    if (tx->phase == INSTAX_TX_PHASE_PRINT)  return 98u;
    if (tx->phase == INSTAX_TX_PHASE_STATUS) return 99u;
    return 100u;
}

/* Build green/gold LED completion confirmation packet */
static inline ix_u32 instax_build_led_confirm(ix_u8 r, ix_u8 g, ix_u8 b, ix_u8 *out, ix_u32 cap) {
    ix_u8 pl[7];
    pl[0] = 0u; /* when = immediate */
    pl[1] = 1u; /* 1 color */
    pl[2] = 6u; /* speed */
    pl[3] = 2u; /* repeat */
    pl[4] = r; pl[5] = g; pl[6] = b;
    return instax_build_packet(INSTAX_OP_MISC_G, INSTAX_OP_LED_PATTERN, pl, 7u, out, cap);
}

/* =========================================================================
 * 6. SD Card Config Parser (`/PRIVATE/CINEMALAB/INSTAX.CFG`)
 * ========================================================================= */
typedef struct {
    ix_u8  has_mac;
    ix_u8  mac[6];
    ix_u8  pad0;
    ix_u32 model_pref;  /* INSTAX_MODEL_AUTO..WIDE */
    ix_u32 rotate_mode; /* 0=auto, 1=force_0, 2=force_90 */
    ix_u32 dry_run;     /* 0=real print, 1=dry-run (0 film) */
    ix_u32 att_slice;   /* 20..100 B */
} instax_cfg_t;

static inline void instax_cfg_default(instax_cfg_t *c) {
    for (ix_u32 i = 0u; i < (ix_u32)sizeof(*c); i++) ((ix_u8 *)c)[i] = 0u;
    c->model_pref  = INSTAX_MODEL_AUTO;
    c->rotate_mode = 0u;
    c->dry_run     = 0u;
    c->att_slice   = INSTAX_BSA_DEFAULT_ATT_SLICE;
}

static inline int instax_hex_nib(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static inline int instax_parse_mac(const char *s, ix_u8 out[6]) {
    ix_u32 idx = 0u;
    for (ix_u32 i = 0u; i < 6u; i++) {
        int hi = instax_hex_nib(s[idx]);
        int lo = instax_hex_nib(s[idx + 1u]);
        if (hi < 0 || lo < 0) return 0;
        out[i] = (ix_u8)((hi << 4) | lo);
        idx += 2u;
        if (i < 5u) {
            if (s[idx] == ':' || s[idx] == '-') idx++;
        }
    }
    return 1;
}

static inline ix_u32 instax_parse_cfg(const char *buf, ix_u32 len, instax_cfg_t *c) {
    instax_cfg_default(c);
    if (!buf || len == 0u) return 0u;
    ix_u32 keys = 0u, pos = 0u;
    while (pos < len) {
        while (pos < len && (buf[pos] == ' ' || buf[pos] == '\t' || buf[pos] == '\r' || buf[pos] == '\n')) pos++;
        if (pos >= len) break;
        ix_u32 ls = pos;
        while (pos < len && buf[pos] != '\n' && buf[pos] != '\r') pos++;
        ix_u32 le = pos;
        if (ls < le && buf[ls] == '#') continue;
        ix_u32 eq = ls;
        while (eq < le && buf[eq] != '=') eq++;
        if (eq >= le) continue;
        ix_u32 kl = eq - ls;
        ix_u32 vs = eq + 1u;
        while (vs < le && (buf[vs] == ' ' || buf[vs] == '\t')) vs++;
        ix_u32 vl = le - vs;
        while (vl > 0u && (buf[vs + vl - 1u] == ' ' || buf[vs + vl - 1u] == '\t')) vl--;
        if (kl == 3u && buf[ls] == 'm' && buf[ls+1u] == 'a' && buf[ls+2u] == 'c' && vl >= 12u) {
            if (instax_parse_mac(&buf[vs], c->mac)) { c->has_mac = 1u; keys++; }
        } else if (kl == 5u && buf[ls] == 'm' && buf[ls+1u] == 'o' && buf[ls+2u] == 'd' && buf[ls+3u] == 'e' && buf[ls+4u] == 'l' && vl >= 4u) {
            if (buf[vs] == 'm' || buf[vs] == 'M') { c->model_pref = INSTAX_MODEL_MINI; keys++; }
            else if (buf[vs] == 's' || buf[vs] == 'S') { c->model_pref = INSTAX_MODEL_SQUARE; keys++; }
            else if (buf[vs] == 'w' || buf[vs] == 'W') { c->model_pref = INSTAX_MODEL_WIDE; keys++; }
            else if (buf[vs] == 'a' || buf[vs] == 'A') { c->model_pref = INSTAX_MODEL_AUTO; keys++; }
        } else if (kl == 7u && buf[ls] == 'd' && buf[ls+1u] == 'r' && buf[ls+2u] == 'y' && buf[ls+3u] == '_' && vl >= 1u) {
            c->dry_run = (buf[vs] == '1' || buf[vs] == 't' || buf[vs] == 'T') ? 1u : 0u;
            keys++;
        } else if (kl == 7u && buf[ls] == 'a' && buf[ls+1u] == 't' && buf[ls+2u] == 't' && buf[ls+3u] == '_' && vl >= 2u) {
            ix_u32 v = 0u;
            for (ix_u32 j = 0u; j < vl; j++) {
                if (buf[vs+j] >= '0' && buf[vs+j] <= '9') v = v * 10u + (ix_u32)(buf[vs+j] - '0');
            }
            if (v >= 20u && v <= INSTAX_BSA_BLE_CL_WRITE_MAX_VAL) { c->att_slice = v; keys++; }
        } else if (kl == 6u && buf[ls] == 'r' && buf[ls+1u] == 'o' && buf[ls+2u] == 't' && buf[ls+3u] == 'a' && vl >= 1u) {
            if (buf[vs] == '0') { c->rotate_mode = 1u; keys++; }
            else if (buf[vs] == '9') { c->rotate_mode = 2u; keys++; }
            else { c->rotate_mode = 0u; keys++; }
        }
    }
    return keys;
}

/* =========================================================================
 * 7. Clean-Room Pure-Integer JPEG Preview Extractor + Baseline Decoder +
 *    Smart Rotate/Crop/Bilinear Resizer + Baseline JPEG Encoder (0 FP!)
 * ========================================================================= */

static inline ix_u16 ix_be16(const ix_u8 *p) { return (ix_u16)(((ix_u16)p[0] << 8) | p[1]); }
static inline ix_u8  ix_clamp8(ix_i32 v) { return (v < 0) ? 0u : ((v > 255) ? 255u : (ix_u8)v); }

/* Parse SOF0 dimensions from a JPEG stream without decoding pixels */
static inline int instax_jpeg_probe_dims(const ix_u8 *jpg, ix_u32 len, ix_u32 *out_w, ix_u32 *out_h) {
    if (!jpg || len < 16u || jpg[0] != 0xFFu || jpg[1] != 0xD8u) return 0;
    ix_u32 pos = 2u;
    while (pos + 4u <= len) {
        if (jpg[pos] != 0xFFu) { pos++; continue; }
        while (pos < len && jpg[pos] == 0xFFu) pos++;
        if (pos >= len) break;
        ix_u8 mk = jpg[pos++];
        if (mk == 0xD9u || mk == 0xDAu) break;
        if (mk == 0x01u || (mk >= 0xD0u && mk <= 0xD7u)) continue;
        if (pos + 2u > len) break;
        ix_u32 seg_len = ix_be16(&jpg[pos]);
        if (seg_len < 2u || pos + seg_len > len) break;
        if (mk == 0xC0u && seg_len >= 9u) {
            *out_h = ix_be16(&jpg[pos + 3u]);
            *out_w = ix_be16(&jpg[pos + 5u]);
            return (*out_w >= 16u && *out_h >= 16u) ? 1 : 0;
        }
        pos += seg_len;
    }
    return 0;
}

/*
 * Extract best baseline JPEG from either a raw .JPG file OR a Sony .ARW container
 * (Sony .ARW embeds both a 160x120 EXIF thumbnail AND a crisp 1616x1080 screennail JPEG!).
 * Selects the best baseline SOF0 JPEG (preferring 600..2400 px screennails if available).
 */
static inline int instax_extract_source_jpeg(
    const ix_u8 *file_buf, ix_u32 file_len,
    ix_u32 *out_off, ix_u32 *out_len, ix_u32 *out_w, ix_u32 *out_h
) {
    if (!file_buf || file_len < 64u) return 0;
    if (file_buf[0] == 0xFFu && file_buf[1] == 0xD8u) {
        ix_u32 w = 0u, h = 0u;
        if (instax_jpeg_probe_dims(file_buf, file_len, &w, &h)) {
            *out_off = 0u; *out_len = file_len; *out_w = w; *out_h = h;
            return 1;
        }
    }
    ix_u32 best_off = 0u, best_len = 0u, best_w = 0u, best_h = 0u;
    ix_u32 best_score = 0u;
    for (ix_u32 i = 0u; i + 16u < file_len; i++) {
        if (file_buf[i] != 0xFFu || file_buf[i + 1u] != 0xD8u || file_buf[i + 2u] != 0xFFu) continue;
        ix_u32 w = 0u, h = 0u;
        ix_u32 rem = file_len - i;
        if (!instax_jpeg_probe_dims(&file_buf[i], rem, &w, &h)) continue;
        ix_u32 eoi = 0u;
        for (ix_u32 j = i + 16u; j + 1u < file_len; j++) {
            if (file_buf[j] == 0xFFu && file_buf[j + 1u] == 0xD9u) { eoi = j + 2u; break; }
        }
        if (eoi <= i + 32u) continue;
        ix_u32 score = w * h;
        if (w >= 600u && w <= 2400u) score += 0x40000000u; /* Prefer Sony 1616x1080 screennail! */
        if (score > best_score) {
            best_score = score; best_off = i; best_len = eoi - i; best_w = w; best_h = h;
        }
        i = eoi - 1u;
    }
    if (best_len == 0u) return 0;
    *out_off = best_off; *out_len = best_len; *out_w = best_w; *out_h = best_h;
    return 1;
}

/* ---- Standard Annex K zigzag & base quantization tables (integer-only) ---- */
static const ix_u8 IX_ZZ[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

static const ix_u8 IX_Q_LUMA[64] = {
    16, 11, 10, 16, 24, 40, 51, 61,
    12, 12, 14, 19, 26, 58, 60, 55,
    14, 13, 16, 24, 40, 57, 69, 56,
    14, 17, 22, 29, 51, 87, 80, 62,
    18, 22, 37, 56, 68,109,103, 77,
    24, 35, 55, 64, 81,104,113, 92,
    49, 64, 78, 87,103,121,120,101,
    72, 92, 95, 98,112,100,103, 99
};

static const ix_u8 IX_Q_CHROMA[64] = {
    17, 18, 24, 47, 99, 99, 99, 99,
    18, 21, 26, 66, 99, 99, 99, 99,
    24, 26, 56, 99, 99, 99, 99, 99,
    47, 66, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99
};

/* Standard JPEG Annex K Huffman tables (DC/AC Luma + Chroma) */
static const ix_u8 IX_DC_Y_BITS[16] = {0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0};
static const ix_u8 IX_DC_Y_VALS[12] = {0,1,2,3,4,5,6,7,8,9,10,11};
static const ix_u8 IX_DC_C_BITS[16] = {0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0};
static const ix_u8 IX_DC_C_VALS[12] = {0,1,2,3,4,5,6,7,8,9,10,11};
static const ix_u8 IX_AC_Y_BITS[16] = {0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,125};
static const ix_u8 IX_AC_Y_VALS[162] = {
    0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,
    0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,
    0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,
    0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
    0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
    0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
    0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,
    0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,
    0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,
    0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa
};
static const ix_u8 IX_AC_C_BITS[16] = {0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,119};
static const ix_u8 IX_AC_C_VALS[162] = {
    0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,
    0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xa1,0xb1,0xc1,0x09,0x23,0x33,0x52,0xf0,
    0x15,0x62,0x72,0xd1,0x0a,0x16,0x24,0x34,0xe1,0x25,0xf1,0x17,0x18,0x19,0x1a,0x26,
    0x27,0x28,0x29,0x2a,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,
    0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,
    0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x82,0x83,0x84,0x85,0x86,0x87,
    0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,
    0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,
    0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,
    0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa
};

/* Exact orthonormal 8-point integer IDCT & FDCT (Q14 fixed-point, 0 FP!) */
static inline void ix_idct_1d(const ix_i32 *in, ix_i32 *out, ix_i32 stride) {
    static const ix_i16 M[8][8] = {
        { 5793,  8035,  7568,  6811,  5793,  4551,  3135,  1598 },
        { 5793,  6811,  3135, -1598, -5793, -8035, -7568, -4551 },
        { 5793,  4551, -3135, -8035, -5793,  1598,  7568,  6811 },
        { 5793,  1598, -7568, -4551,  5793,  6811, -3135, -8035 },
        { 5793, -1598, -7568,  4551,  5793, -6811, -3135,  8035 },
        { 5793, -4551, -3135,  8035, -5793, -1598,  7568, -6811 },
        { 5793, -6811,  3135,  1598, -5793,  8035, -7568,  4551 },
        { 5793, -8035,  7568, -6811,  5793, -4551,  3135, -1598 }
    };
    for (ix_i32 x = 0; x < 8; x++) {
        ix_i32 s = 0;
        for (ix_i32 u = 0; u < 8; u++) s += in[u * stride] * (ix_i32)M[x][u];
        out[x * stride] = (s + 8192) >> 14;
    }
}

static inline void ix_idct_8x8(const ix_i32 coef[64], ix_u8 out[64]) {
    ix_i32 tmp[64], blk[64];
    for (ix_i32 r = 0; r < 8; r++) ix_idct_1d(&coef[r * 8], &tmp[r * 8], 1);
    for (ix_i32 c = 0; c < 8; c++) ix_idct_1d(&tmp[c], &blk[c], 8);
    for (ix_i32 i = 0; i < 64; i++) out[i] = ix_clamp8(blk[i] + 128);
}

static inline void ix_fdct_1d(const ix_i32 *in, ix_i32 *out, ix_i32 stride) {
    static const ix_i16 M[8][8] = {
        { 5793,  5793,  5793,  5793,  5793,  5793,  5793,  5793 },
        { 8035,  6811,  4551,  1598, -1598, -4551, -6811, -8035 },
        { 7568,  3135, -3135, -7568, -7568, -3135,  3135,  7568 },
        { 6811, -1598, -8035, -4551,  4551,  8035,  1598, -6811 },
        { 5793, -5793, -5793,  5793,  5793, -5793, -5793,  5793 },
        { 4551, -8035,  1598,  6811, -6811, -1598,  8035, -4551 },
        { 3135, -7568,  7568, -3135, -3135,  7568, -7568,  3135 },
        { 1598, -4551,  6811, -8035,  8035, -6811,  4551, -1598 }
    };
    for (ix_i32 u = 0; u < 8; u++) {
        ix_i32 s = 0;
        for (ix_i32 x = 0; x < 8; x++) s += in[x * stride] * (ix_i32)M[u][x];
        out[u * stride] = (s + (s >= 0 ? 8192 : -8192)) / 16384;
    }
}

static inline void ix_fdct_8x8(const ix_i32 in[64], ix_i32 out[64]) {
    ix_i32 tmp[64];
    for (ix_i32 r = 0; r < 8; r++) ix_fdct_1d(&in[r * 8], &tmp[r * 8], 1);
    for (ix_i32 c = 0; c < 8; c++) ix_fdct_1d(&tmp[c], &out[c], 8);
}

/* ---- Minimal Clean-Room Baseline JPEG Decoder (SOF0 YCbCr 4:4:4 / 4:2:2 / 4:2:0 / Gray) ---- */
typedef struct {
    ix_u8  counts[16];
    ix_u8  syms[256];
    ix_i32 maxcode[17];
    ix_i32 valoffset[17];
    ix_u8  valid;
} ix_huff_dec_t;

typedef struct {
    const ix_u8  *data;
    ix_u32        len;
    ix_u32        pos;
    ix_u32        bitbuf;
    ix_i32        bitcnt;
    ix_u32        w, h, ncomp;
    ix_u32        hmax, vmax;
    ix_u32        dri;
    ix_u8         cid[3], hs[3], vs[3], qt_id[3], dc_id[3], ac_id[3];
    ix_u16        qt[4][64];
    ix_u8         qt_valid[4];
    ix_huff_dec_t h_dc[4];
    ix_huff_dec_t h_ac[4];
    ix_i32        dc_pred[3];
    ix_u8         eof;
} ix_jpg_dec_t;

static inline void ix_huff_dec_build(ix_huff_dec_t *ht) {
    ix_i32 code = 0, idx = 0;
    ht->maxcode[0] = -1;
    ht->valoffset[0] = 0;
    for (ix_i32 bits = 1; bits <= 16; bits++) {
        ix_i32 cnt = (ix_i32)ht->counts[bits - 1];
        if (cnt > 0) {
            ht->valoffset[bits] = idx - code;
            idx += cnt;
            code += cnt;
            ht->maxcode[bits] = code - 1;
        } else {
            ht->maxcode[bits] = -1;
            ht->valoffset[bits] = 0;
        }
        code <<= 1;
    }
    ht->valid = 1u;
}

static inline ix_i32 ix_dec_get_bit(ix_jpg_dec_t *d) {
    if (d->bitcnt == 0) {
        if (d->pos >= d->len) { d->eof = 1u; return 0; }
        ix_u8 b = d->data[d->pos++];
        if (b == 0xFFu) {
            while (d->pos < d->len && d->data[d->pos] == 0xFFu) d->pos++;
            if (d->pos >= d->len) { d->eof = 1u; return 0; }
            ix_u8 nxt = d->data[d->pos++];
            if (nxt != 0x00u) {
                d->pos -= 2u;
                b = 0u;
            }
        }
        d->bitbuf = b;
        d->bitcnt = 8;
    }
    d->bitcnt--;
    return (ix_i32)((d->bitbuf >> d->bitcnt) & 1u);
}

static inline ix_i32 ix_dec_get_bits(ix_jpg_dec_t *d, ix_i32 n) {
    ix_i32 v = 0;
    for (ix_i32 i = 0; i < n; i++) v = (v << 1) | ix_dec_get_bit(d);
    return v;
}

static inline ix_i32 ix_dec_extend(ix_i32 v, ix_i32 t) {
    if (t <= 0) return 0;
    ix_i32 vt = 1 << (t - 1);
    return (v < vt) ? (v - (1 << t) + 1) : v;
}

static inline ix_i32 ix_dec_huff(ix_jpg_dec_t *d, const ix_huff_dec_t *ht) {
    ix_i32 code = 0;
    for (ix_i32 bits = 1; bits <= 16; bits++) {
        code = (code << 1) | ix_dec_get_bit(d);
        if (ht->maxcode[bits] >= 0 && code <= ht->maxcode[bits]) {
            ix_i32 idx = code + ht->valoffset[bits];
            if (idx >= 0 && idx < 256) return (ix_i32)ht->syms[idx];
            return -1;
        }
    }
    return -1;
}

static inline int ix_dec_block(ix_jpg_dec_t *d, ix_u32 ci, ix_u8 out64[64]) {
    const ix_huff_dec_t *hdc = &d->h_dc[d->dc_id[ci]];
    const ix_huff_dec_t *hac = &d->h_ac[d->ac_id[ci]];
    const ix_u16 *qt = d->qt[d->qt_id[ci]];
    if (!hdc->valid || !hac->valid) return 0;

    ix_i32 coef[64];
    for (ix_i32 i = 0; i < 64; i++) coef[i] = 0;

    ix_i32 t = ix_dec_huff(d, hdc);
    if (t < 0 || t > 15) return 0;
    ix_i32 diff = ix_dec_extend(ix_dec_get_bits(d, t), t);
    d->dc_pred[ci] += diff;
    coef[0] = d->dc_pred[ci] * (ix_i32)qt[0];

    for (ix_i32 k = 1; k < 64; ) {
        ix_i32 rs = ix_dec_huff(d, hac);
        if (rs < 0) return 0;
        ix_i32 s = rs & 15;
        ix_i32 r = (rs >> 4) & 15;
        if (s == 0) {
            if (r == 15) { k += 16; continue; }
            break;
        }
        k += r;
        if (k >= 64) break;
        ix_i32 val = ix_dec_extend(ix_dec_get_bits(d, s), s);
        coef[IX_ZZ[k]] = val * (ix_i32)qt[k];
        k++;
    }
    ix_idct_8x8(coef, out64);
    return 1;
}

static inline int instax_jpeg_decode_resize_rgb(
    const ix_u8 *jpg, ix_u32 jpg_len,
    ix_u8 *dst_rgb, ix_u32 dst_w, ix_u32 dst_h,
    ix_u32 rotate_mode,
    ix_jpg_dec_t *d
) {
    if (!jpg || jpg_len < 32u || !dst_rgb || !d || dst_w == 0u || dst_h == 0u) return 0;
    for (ix_u32 i = 0u; i < (ix_u32)sizeof(*d); i++) ((ix_u8 *)d)[i] = 0u;
    d->data = jpg; d->len = jpg_len;
    if (jpg[0] != 0xFFu || jpg[1] != 0xD8u) return 0;

    ix_u32 pos = 2u;
    int got_sof = 0, got_sos = 0;
    while (pos + 4u <= jpg_len) {
        if (jpg[pos] != 0xFFu) { pos++; continue; }
        while (pos < jpg_len && jpg[pos] == 0xFFu) pos++;
        if (pos >= jpg_len) break;
        ix_u8 mk = jpg[pos++];
        if (mk == 0xD9u) break;
        if (mk == 0x01u || (mk >= 0xD0u && mk <= 0xD7u)) continue;
        if (pos + 2u > jpg_len) break;
        ix_u32 slen = ix_be16(&jpg[pos]);
        if (slen < 2u || pos + slen > jpg_len) break;
        const ix_u8 *seg = &jpg[pos + 2u];
        ix_u32 dlen = slen - 2u;

        if (mk == 0xDBu) {
            ix_u32 p = 0u;
            while (p < dlen) {
                ix_u8 pq_tq = seg[p++];
                ix_u32 prec = (pq_tq >> 4) & 0xFu;
                ix_u32 tq   = pq_tq & 0xFu;
                ix_u32 need = prec ? 128u : 64u;
                if (tq >= 4u || p + need > dlen) break;
                for (ix_u32 k = 0u; k < 64u; k++) {
                    d->qt[tq][k] = prec ? ix_be16(&seg[p + k * 2u]) : (ix_u16)seg[p + k];
                }
                d->qt_valid[tq] = 1u;
                p += need;
            }
        } else if (mk == 0xC4u) {
            ix_u32 p = 0u;
            while (p + 17u <= dlen) {
                ix_u8 tc_th = seg[p++];
                ix_u32 tc = (tc_th >> 4) & 0xFu;
                ix_u32 th = tc_th & 0xFu;
                if (tc > 1u || th >= 4u) break;
                ix_huff_dec_t *ht = (tc == 0u) ? &d->h_dc[th] : &d->h_ac[th];
                ix_u32 tot = 0u;
                for (ix_u32 i = 0u; i < 16u; i++) { ht->counts[i] = seg[p++]; tot += ht->counts[i]; }
                if (tot > 256u || p + tot > dlen) break;
                for (ix_u32 i = 0u; i < tot; i++) ht->syms[i] = seg[p++];
                ix_huff_dec_build(ht);
            }
        } else if (mk == 0xDDu && dlen >= 2u) {
            d->dri = ix_be16(seg);
        } else if (mk == 0xC0u && dlen >= 6u) {
            if (seg[0] != 8u) return 0;
            d->h = ix_be16(&seg[1]);
            d->w = ix_be16(&seg[3]);
            d->ncomp = seg[5];
            if (d->w < 8u || d->h < 8u || (d->ncomp != 1u && d->ncomp != 3u)) return 0;
            if (dlen < 6u + d->ncomp * 3u) return 0;
            d->hmax = 1u; d->vmax = 1u;
            for (ix_u32 c = 0u; c < d->ncomp; c++) {
                d->cid[c]   = seg[6u + c * 3u];
                ix_u8 hv    = seg[6u + c * 3u + 1u];
                d->hs[c]    = (ix_u8)((hv >> 4) & 0xFu);
                d->vs[c]    = (ix_u8)(hv & 0xFu);
                d->qt_id[c] = seg[6u + c * 3u + 2u] & 3u;
                if (d->hs[c] == 0u || d->hs[c] > 2u || d->vs[c] == 0u || d->vs[c] > 2u) return 0;
                if (d->hs[c] > d->hmax) d->hmax = d->hs[c];
                if (d->vs[c] > d->vmax) d->vmax = d->vs[c];
            }
            got_sof = 1;
        } else if (mk == 0xDAu && got_sof && dlen >= 1u) {
            ix_u32 ns = seg[0];
            if (ns != d->ncomp || dlen < 1u + ns * 2u + 3u) return 0;
            for (ix_u32 i = 0u; i < ns; i++) {
                ix_u8 cs = seg[1u + i * 2u];
                ix_u8 td_ta = seg[1u + i * 2u + 1u];
                for (ix_u32 c = 0u; c < d->ncomp; c++) {
                    if (d->cid[c] == cs) {
                        d->dc_id[c] = (ix_u8)((td_ta >> 4) & 3u);
                        d->ac_id[c] = (ix_u8)(td_ta & 3u);
                    }
                }
            }
            d->pos = pos + slen;
            got_sos = 1;
            break;
        }
        pos += slen;
    }
    if (!got_sof || !got_sos) return 0;

    int rot90 = 0;
    if (rotate_mode == 2u) rot90 = 1;
    else if (rotate_mode == 0u && d->w > d->h && dst_h > dst_w) rot90 = 1;

    ix_u32 ow = rot90 ? d->h : d->w;
    ix_u32 oh = rot90 ? d->w : d->h;
    ix_u32 crop_w = ow, crop_h = oh, crop_x0 = 0u, crop_y0 = 0u;
    if ((ix_u64)ow * (ix_u64)dst_h > (ix_u64)oh * (ix_u64)dst_w) {
        crop_w  = (ix_u32)(((ix_u64)oh * (ix_u64)dst_w) / (ix_u64)dst_h);
        if (crop_w < 1u) crop_w = 1u;
        crop_x0 = (ow - crop_w) / 2u;
    } else if ((ix_u64)oh * (ix_u64)dst_w > (ix_u64)ow * (ix_u64)dst_h) {
        crop_h  = (ix_u32)(((ix_u64)ow * (ix_u64)dst_h) / (ix_u64)dst_w);
        if (crop_h < 1u) crop_h = 1u;
        crop_y0 = (oh - crop_h) / 2u;
    }

    ix_u32 mcu_w = d->hmax * 8u;
    ix_u32 mcu_h = d->vmax * 8u;
    ix_u32 mcus_x = (d->w + mcu_w - 1u) / mcu_w;
    ix_u32 mcus_y = (d->h + mcu_h - 1u) / mcu_h;
    ix_u32 mcu_cnt = 0u;

    ix_u8 y_blk[4][64], cb_blk[4][64], cr_blk[4][64];
    ix_u8 mcu_rgb[16u * 16u * 3u];

    for (ix_u32 my = 0u; my < mcus_y; my++) {
        for (ix_u32 mx = 0u; mx < mcus_x; mx++) {
            if (d->dri > 0u && mcu_cnt > 0u && (mcu_cnt % d->dri) == 0u) {
                d->bitcnt = 0;
                d->dc_pred[0] = d->dc_pred[1] = d->dc_pred[2] = 0;
                while (d->pos + 1u < d->len && !(d->data[d->pos] == 0xFFu && d->data[d->pos + 1u] >= 0xD0u && d->data[d->pos + 1u] <= 0xD7u)) {
                    d->pos++;
                }
                if (d->pos + 1u < d->len) d->pos += 2u;
            }
            mcu_cnt++;

            ix_u32 ny = (ix_u32)d->hs[0] * (ix_u32)d->vs[0];
            for (ix_u32 b = 0u; b < ny; b++) {
                if (!ix_dec_block(d, 0u, y_blk[b])) return 0;
            }
            if (d->ncomp == 3u) {
                ix_u32 ncb = (ix_u32)d->hs[1] * (ix_u32)d->vs[1];
                ix_u32 ncr = (ix_u32)d->hs[2] * (ix_u32)d->vs[2];
                for (ix_u32 b = 0u; b < ncb; b++) if (!ix_dec_block(d, 1u, cb_blk[b])) return 0;
                for (ix_u32 b = 0u; b < ncr; b++) if (!ix_dec_block(d, 2u, cr_blk[b])) return 0;
            }

            for (ix_u32 py = 0u; py < mcu_h; py++) {
                ix_u32 by = (py >> 3) * (ix_u32)d->hs[0];
                ix_u32 cy = (py * (ix_u32)d->vs[1]) / d->vmax;
                for (ix_u32 px = 0u; px < mcu_w; px++) {
                    ix_u32 bi = by + (px >> 3);
                    ix_i32 Y  = (ix_i32)y_blk[bi][(py & 7u) * 8u + (px & 7u)];
                    ix_i32 R = Y, G = Y, B = Y;
                    if (d->ncomp == 3u) {
                        ix_u32 cx = (px * (ix_u32)d->hs[1]) / d->hmax;
                        ix_u32 cbi = (cy >> 3) * (ix_u32)d->hs[1] + (cx >> 3);
                        ix_u32 coff = (cy & 7u) * 8u + (cx & 7u);
                        ix_i32 Cb = (ix_i32)cb_blk[cbi][coff] - 128;
                        ix_i32 Cr = (ix_i32)cr_blk[cbi][coff] - 128;
                        R = Y + ((1436 * Cr + 512) >> 10);
                        G = Y - ((352 * Cb + 731 * Cr + 512) >> 10);
                        B = Y + ((1815 * Cb + 512) >> 10);
                    }
                    ix_u32 mo = (py * mcu_w + px) * 3u;
                    mcu_rgb[mo]     = ix_clamp8(R);
                    mcu_rgb[mo + 1] = ix_clamp8(G);
                    mcu_rgb[mo + 2] = ix_clamp8(B);
                }
            }

            ix_u32 sx0 = mx * mcu_w;
            ix_u32 sy0 = my * mcu_h;
            ix_u32 sx1 = sx0 + mcu_w; if (sx1 > d->w) sx1 = d->w;
            ix_u32 sy1 = sy0 + mcu_h; if (sy1 > d->h) sy1 = d->h;

            ix_u32 ox0 = rot90 ? (d->h - sy1) : sx0;
            ix_u32 ox1 = rot90 ? (d->h - sy0) : sx1;
            ix_u32 oy0 = rot90 ? sx0 : sy0;
            ix_u32 oy1 = rot90 ? sx1 : sy1;

            if (ox1 <= crop_x0 || ox0 >= crop_x0 + crop_w) continue;
            if (oy1 <= crop_y0 || oy0 >= crop_y0 + crop_h) continue;

            ix_u32 cox0 = (ox0 > crop_x0) ? (ox0 - crop_x0) : 0u;
            ix_u32 cox1 = (ox1 < crop_x0 + crop_w) ? (ox1 - crop_x0) : crop_w;
            ix_u32 coy0 = (oy0 > crop_y0) ? (oy0 - crop_y0) : 0u;
            ix_u32 coy1 = (oy1 < crop_y0 + crop_h) ? (oy1 - crop_y0) : crop_h;

            ix_u32 dx0 = (ix_u32)(((ix_u64)cox0 * (ix_u64)dst_w) / (ix_u64)crop_w);
            ix_u32 dx1 = (ix_u32)(((ix_u64)cox1 * (ix_u64)dst_w + crop_w - 1u) / (ix_u64)crop_w);
            ix_u32 dy0 = (ix_u32)(((ix_u64)coy0 * (ix_u64)dst_h) / (ix_u64)crop_h);
            ix_u32 dy1 = (ix_u32)(((ix_u64)coy1 * (ix_u64)dst_h + crop_h - 1u) / (ix_u64)crop_h);
            if (dx1 > dst_w) dx1 = dst_w;
            if (dy1 > dst_h) dy1 = dst_h;

            for (ix_u32 dy = dy0; dy < dy1; dy++) {
                ix_u32 oy = crop_y0 + (ix_u32)(((ix_u64)dy * (ix_u64)crop_h) / (ix_u64)dst_h);
                for (ix_u32 dx = dx0; dx < dx1; dx++) {
                    ix_u32 ox = crop_x0 + (ix_u32)(((ix_u64)dx * (ix_u64)crop_w) / (ix_u64)dst_w);
                    ix_u32 sx = rot90 ? oy : ox;
                    ix_u32 sy = rot90 ? (d->h - 1u - ox) : oy;
                    if (sx < sx0 || sx >= sx1 || sy < sy0 || sy >= sy1) continue;
                    ix_u32 mo = ((sy - sy0) * mcu_w + (sx - sx0)) * 3u;
                    ix_u32 doff = (dy * dst_w + dx) * 3u;
                    dst_rgb[doff]     = mcu_rgb[mo];
                    dst_rgb[doff + 1] = mcu_rgb[mo + 1];
                    dst_rgb[doff + 2] = mcu_rgb[mo + 2];
                }
            }
        }
    }
    return 1;
}

/* ---- Minimal Clean-Room Pure-Integer Baseline JPEG Encoder (YCbCr 4:2:0, Annex K) ---- */
typedef struct {
    ix_u16 code[256];
    ix_u8  size[256];
} ix_huff_enc_t;

typedef struct {
    ix_u8        *out;
    ix_u32        cap;
    ix_u32        pos;
    ix_u32        bitbuf;
    ix_u32        bitcnt;
    ix_u8         overflow;
    ix_u8         qluma[64];
    ix_u8         qchroma[64];
    ix_huff_enc_t hdc_y, hdc_c, hac_y, hac_c;
} ix_jpg_enc_t;

static inline void ix_huff_enc_build(const ix_u8 bits[16], const ix_u8 *vals, ix_huff_enc_t *he) {
    for (ix_u32 i = 0u; i < 256u; i++) { he->code[i] = 0u; he->size[i] = 0u; }
    ix_u32 code = 0u, k = 0u;
    for (ix_u32 b = 1u; b <= 16u; b++) {
        for (ix_u32 i = 0u; i < bits[b - 1u]; i++) {
            ix_u8 sym = vals[k++];
            he->code[sym] = (ix_u16)code;
            he->size[sym] = (ix_u8)b;
            code++;
        }
        code <<= 1;
    }
}

static inline void ix_enc_put_byte(ix_jpg_enc_t *e, ix_u8 b) {
    if (e->pos < e->cap) e->out[e->pos++] = b;
    else e->overflow = 1u;
}

static inline void ix_enc_put_be16(ix_jpg_enc_t *e, ix_u16 v) {
    ix_enc_put_byte(e, (ix_u8)(v >> 8));
    ix_enc_put_byte(e, (ix_u8)(v & 0xFFu));
}

static inline void ix_enc_put_bits(ix_jpg_enc_t *e, ix_u32 val, ix_u32 nbits) {
    for (ix_i32 i = (ix_i32)nbits - 1; i >= 0; i--) {
        e->bitbuf = (e->bitbuf << 1) | ((val >> i) & 1u);
        e->bitcnt++;
        if (e->bitcnt == 8u) {
            ix_u8 b = (ix_u8)(e->bitbuf & 0xFFu);
            ix_enc_put_byte(e, b);
            if (b == 0xFFu) ix_enc_put_byte(e, 0x00u);
            e->bitbuf = 0u;
            e->bitcnt = 0u;
        }
    }
}

static inline void ix_enc_flush_bits(ix_jpg_enc_t *e) {
    if (e->bitcnt > 0u) ix_enc_put_bits(e, 0x7Fu, 8u - e->bitcnt);
}

static inline ix_u32 ix_enc_cat(ix_i32 v, ix_u32 *out_bits) {
    ix_i32 av = (v < 0) ? -v : v;
    ix_u32 cat = 0u;
    while (av > 0) { av >>= 1; cat++; }
    *out_bits = (v < 0) ? (ix_u32)((v + (1 << cat) - 1) & ((1 << cat) - 1)) : (ix_u32)v;
    return cat;
}

static inline void ix_enc_block(
    ix_jpg_enc_t *e, const ix_i32 px[64], const ix_u8 qtbl[64],
    const ix_huff_enc_t *hdc, const ix_huff_enc_t *hac, ix_i32 *dc_pred
) {
    ix_i32 dct[64], qz[64];
    ix_fdct_8x8(px, dct);
    for (ix_u32 k = 0u; k < 64u; k++) {
        ix_i32 v = dct[IX_ZZ[k]];
        ix_i32 q = (ix_i32)qtbl[k];
        qz[k] = (v >= 0) ? ((v + (q >> 1)) / q) : ((v - (q >> 1)) / q);
    }
    ix_i32 diff = qz[0] - *dc_pred;
    *dc_pred = qz[0];
    ix_u32 bits = 0u;
    ix_u32 cat = ix_enc_cat(diff, &bits);
    if (cat > 11u) cat = 11u;
    ix_enc_put_bits(e, hdc->code[cat], hdc->size[cat]);
    if (cat > 0u) ix_enc_put_bits(e, bits, cat);

    ix_u32 last_nz = 63u;
    while (last_nz > 0u && qz[last_nz] == 0) last_nz--;
    ix_u32 run = 0u;
    for (ix_u32 k = 1u; k <= last_nz; k++) {
        if (qz[k] == 0) {
            run++;
            if (run == 16u) {
                ix_enc_put_bits(e, hac->code[0xF0u], hac->size[0xF0u]);
                run = 0u;
            }
        } else {
            cat = ix_enc_cat(qz[k], &bits);
            if (cat > 10u) cat = 10u;
            ix_u8 sym = (ix_u8)((run << 4) | cat);
            ix_enc_put_bits(e, hac->code[sym], hac->size[sym]);
            ix_enc_put_bits(e, bits, cat);
            run = 0u;
        }
    }
    if (last_nz < 63u) ix_enc_put_bits(e, hac->code[0x00u], hac->size[0x00u]);
}

static inline void ix_enc_write_dht(ix_jpg_enc_t *e, ix_u8 id, const ix_u8 bits[16], const ix_u8 *vals, ix_u32 nvals) {
    ix_enc_put_byte(e, 0xFFu); ix_enc_put_byte(e, 0xC4u);
    ix_enc_put_be16(e, (ix_u16)(2u + 1u + 16u + nvals));
    ix_enc_put_byte(e, id);
    for (ix_u32 i = 0u; i < 16u; i++) ix_enc_put_byte(e, bits[i]);
    for (ix_u32 i = 0u; i < nvals; i++) ix_enc_put_byte(e, vals[i]);
}

static inline ix_u32 instax_jpeg_encode_rgb(
    const ix_u8 *rgb, ix_u32 w, ix_u32 h, ix_u32 quality,
    ix_u8 *out_jpg, ix_u32 out_cap, ix_jpg_enc_t *e
) {
    if (!rgb || !out_jpg || !e || w < 8u || h < 8u || out_cap < 1024u) return 0u;
    for (ix_u32 i = 0u; i < (ix_u32)sizeof(*e); i++) ((ix_u8 *)e)[i] = 0u;
    e->out = out_jpg; e->cap = out_cap;

    if (quality < 10u) quality = 10u;
    if (quality > 98u) quality = 98u;
    ix_u32 scale = (quality < 50u) ? (5000u / quality) : (200u - 2u * quality);
    for (ix_u32 k = 0u; k < 64u; k++) {
        ix_u32 ql = ((ix_u32)IX_Q_LUMA[IX_ZZ[k]] * scale + 50u) / 100u;
        ix_u32 qc = ((ix_u32)IX_Q_CHROMA[IX_ZZ[k]] * scale + 50u) / 100u;
        e->qluma[k]   = (ix_u8)((ql < 1u) ? 1u : ((ql > 255u) ? 255u : ql));
        e->qchroma[k] = (ix_u8)((qc < 1u) ? 1u : ((qc > 255u) ? 255u : qc));
    }
    ix_huff_enc_build(IX_DC_Y_BITS, IX_DC_Y_VALS, &e->hdc_y);
    ix_huff_enc_build(IX_DC_C_BITS, IX_DC_C_VALS, &e->hdc_c);
    ix_huff_enc_build(IX_AC_Y_BITS, IX_AC_Y_VALS, &e->hac_y);
    ix_huff_enc_build(IX_AC_C_BITS, IX_AC_C_VALS, &e->hac_c);

    static const ix_u8 jfif_hdr[20] = {
        0xFF,0xD8, 0xFF,0xE0, 0x00,0x10, 'J','F','I','F',0x00,
        0x01,0x01, 0x00, 0x00,0x01, 0x00,0x01, 0x00,0x00
    };
    for (ix_u32 i = 0u; i < 20u; i++) ix_enc_put_byte(e, jfif_hdr[i]);

    ix_enc_put_byte(e, 0xFFu); ix_enc_put_byte(e, 0xDBu); ix_enc_put_be16(e, 67u);
    ix_enc_put_byte(e, 0x00u);
    for (ix_u32 k = 0u; k < 64u; k++) ix_enc_put_byte(e, e->qluma[k]);
    ix_enc_put_byte(e, 0xFFu); ix_enc_put_byte(e, 0xDBu); ix_enc_put_be16(e, 67u);
    ix_enc_put_byte(e, 0x01u);
    for (ix_u32 k = 0u; k < 64u; k++) ix_enc_put_byte(e, e->qchroma[k]);

    ix_enc_put_byte(e, 0xFFu); ix_enc_put_byte(e, 0xC0u); ix_enc_put_be16(e, 17u);
    ix_enc_put_byte(e, 8u);
    ix_enc_put_be16(e, (ix_u16)h);
    ix_enc_put_be16(e, (ix_u16)w);
    ix_enc_put_byte(e, 3u);
    ix_enc_put_byte(e, 1u); ix_enc_put_byte(e, 0x22u); ix_enc_put_byte(e, 0u);
    ix_enc_put_byte(e, 2u); ix_enc_put_byte(e, 0x11u); ix_enc_put_byte(e, 1u);
    ix_enc_put_byte(e, 3u); ix_enc_put_byte(e, 0x11u); ix_enc_put_byte(e, 1u);

    ix_enc_write_dht(e, 0x00u, IX_DC_Y_BITS, IX_DC_Y_VALS, 12u);
    ix_enc_write_dht(e, 0x10u, IX_AC_Y_BITS, IX_AC_Y_VALS, 162u);
    ix_enc_write_dht(e, 0x01u, IX_DC_C_BITS, IX_DC_C_VALS, 12u);
    ix_enc_write_dht(e, 0x11u, IX_AC_C_BITS, IX_AC_C_VALS, 162u);

    static const ix_u8 sos_hdr[14] = {
        0xFF,0xDA, 0x00,0x0C, 0x03,
        0x01,0x00, 0x02,0x11, 0x03,0x11,
        0x00,0x3F,0x00
    };
    for (ix_u32 i = 0u; i < 14u; i++) ix_enc_put_byte(e, sos_hdr[i]);

    ix_i32 dc_y = 0, dc_cb = 0, dc_cr = 0;
    ix_i32 yb[4][64], cbb[64], crb[64];

    for (ix_u32 my = 0u; my < h; my += 16u) {
        for (ix_u32 mx = 0u; mx < w; mx += 16u) {
            for (ix_u32 i = 0u; i < 64u; i++) { cbb[i] = 0; crb[i] = 0; }
            for (ix_u32 py = 0u; py < 16u; py++) {
                ix_u32 sy = (my + py < h) ? (my + py) : (h - 1u);
                for (ix_u32 px = 0u; px < 16u; px++) {
                    ix_u32 sx = (mx + px < w) ? (mx + px) : (w - 1u);
                    const ix_u8 *p = &rgb[(sy * w + sx) * 3u];
                    ix_i32 R = (ix_i32)p[0], G = (ix_i32)p[1], B = (ix_i32)p[2];
                    ix_i32 Y  = ((306 * R + 601 * G + 117 * B + 512) >> 10) - 128;
                    ix_i32 Cb = ((-173 * R - 339 * G + 512 * B + 512) >> 10);
                    ix_i32 Cr = ((512 * R - 429 * G - 83 * B + 512) >> 10);
                    ix_u32 bi = (py >> 3) * 2u + (px >> 3);
                    yb[bi][(py & 7u) * 8u + (px & 7u)] = Y;
                    ix_u32 ci = (py >> 1) * 8u + (px >> 1);
                    cbb[ci] += Cb;
                    crb[ci] += Cr;
                }
            }
            for (ix_u32 i = 0u; i < 64u; i++) {
                cbb[i] = (cbb[i] >= 0) ? ((cbb[i] + 2) >> 2) : -(((-cbb[i]) + 2) >> 2);
                crb[i] = (crb[i] >= 0) ? ((crb[i] + 2) >> 2) : -(((-crb[i]) + 2) >> 2);
            }
            for (ix_u32 b = 0u; b < 4u; b++) ix_enc_block(e, yb[b], e->qluma, &e->hdc_y, &e->hac_y, &dc_y);
            ix_enc_block(e, cbb, e->qchroma, &e->hdc_c, &e->hac_c, &dc_cb);
            ix_enc_block(e, crb, e->qchroma, &e->hdc_c, &e->hac_c, &dc_cr);
            if (e->overflow) return 0u;
        }
    }

    ix_enc_flush_bits(e);
    ix_enc_put_byte(e, 0xFFu); ix_enc_put_byte(e, 0xD9u);
    return e->overflow ? 0u : e->pos;
}

static inline ix_u32 instax_prepare_print_jpeg(
    const ix_u8 *src_file, ix_u32 src_len,
    ix_u32 model_id, ix_u32 rotate_mode,
    ix_u8 *rgb_scratch, ix_u32 rgb_cap,
    ix_u8 *out_jpg, ix_u32 out_cap,
    ix_jpg_dec_t *dec_ctx, ix_jpg_enc_t *enc_ctx,
    ix_u32 *out_quality
) {
    instax_model_spec_t sp = instax_model_spec(model_id);
    if ((ix_u32)sp.width * (ix_u32)sp.height * 3u > rgb_cap) return 0u;
    ix_u32 joff = 0u, jlen = 0u, sw = 0u, sh = 0u;
    if (!instax_extract_source_jpeg(src_file, src_len, &joff, &jlen, &sw, &sh)) return 0u;
    if (!instax_jpeg_decode_resize_rgb(&src_file[joff], jlen, rgb_scratch, sp.width, sp.height, rotate_mode, dec_ctx)) {
        return 0u;
    }
    static const ix_u8 quals[7] = { 86u, 78u, 70u, 62u, 54u, 45u, 36u };
    ix_u32 limit = sp.max_jpeg_bytes;
    if (limit > out_cap) limit = out_cap;
    for (ix_u32 i = 0u; i < 7u; i++) {
        ix_u32 sz = instax_jpeg_encode_rgb(rgb_scratch, sp.width, sp.height, quals[i], out_jpg, limit, enc_ctx);
        if (sz > 0u && sz <= limit) {
            if (out_quality) *out_quality = quals[i];
            return sz;
        }
    }
    return 0u;
}

#endif /* INSTAX_PRINT_CORE_H */
