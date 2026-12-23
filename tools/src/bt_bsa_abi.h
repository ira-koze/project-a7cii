/*
 * bt_bsa_abi.h — Binary-Proven Ver. 2.01 Broadcom BSA (`/usr/lib/libbsa.so`) AArch64 ABI
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 * Verified directly by disassembling Ver. 2.01:
 *   - libbsa.so                 (SHA-256 4b59efa6874e09c7...)
 *   - libInfraBluetoothClassic.so (Spp::pvtCoreDgListen, Spp::recv_spp_callback, SppUipc::*)
 *   - libInfraBluetoothCore.so    (sony_mgt_open*, sony_sec_remove_device*)
 *
 * ZERO guessed Broadcom SDK offsets: EVERY struct size & field offset below is proven from
 * AArch64 instructions and locked with compile-time _Static_assert checks!
 */
#ifndef WAVE27_BT_BSA_ABI_H
#define WAVE27_BT_BSA_ABI_H

typedef unsigned char      bsa_u8;
typedef unsigned short     bsa_u16;
typedef unsigned int       bsa_u32;
typedef int                bsa_status_t;

/* Socket directory used by Sony's Ver. 2.01 BSA server */
#define BSA_UIPC_PATH_DEFAULT          "/tmp_bt/"
#define BT_MIC_SPP_SERVICE_NAME        "A7C2 BT Mic"
#define BT_MIC_SPP_UUID16              0x1101u

/* BSA status codes verified in BSA_MgtOpen (0x010c64) */
#define BSA_SUCCESS                    0
#define BSA_ERR_BAD_ARG                0x68
#define BSA_ERR_UIPC_FAIL              0x6b
#define BSA_ERR_ALREADY_CONNECTED      0x73 /* Reuse existing Sony MGT session; do NOT close on exit! */

/* BSA MGT events */
#define BSA_MGT_STATUS_EVT             0u
#define BSA_MGT_DISCONNECT_EVT         1u

/* BSA DG service IDs & security masks (verified in Spp::startServer 0x018290) */
#define BSA_SPP_SERVICE_ID             1u
#define BSA_SEC_NONE                   0x00u
#define BSA_SEC_AUTHENTICATION         0x02u
#define BSA_SEC_ENCRYPTION             0x10u
#define BSA_SEC_AUTH_ENC               0x12u /* Matches Sony Spp::startServer */

/* BSA DG callback events (verified in bsa_dg_event_hdlr 0x01a5b8 & Spp::recv_spp_callback 0x01924c) */
#define BSA_DG_OPEN_EVT                0u
#define BSA_DG_CLOSE_EVT               1u
#define BSA_DG_FIND_SERVICE_EVT        2u

/* UIPC DG channel bounds & events (verified in uipc_cl_dg_open / uipc_cl_dg_ioctl 0x010970) */
#define BSA_UIPC_CH_DG_FIRST           0x0Bu /* 11 */
#define BSA_UIPC_CH_DG_LAST            0x11u /* 17 */
#define BSA_UIPC_OPEN_EVT              2u
#define BSA_UIPC_CLOSE_EVT             3u
#define BSA_UIPC_RX_DATA_READY_EVT     4u
#define BSA_UIPC_TX_DATA_READY_EVT     5u
#define BSA_UIPC_REQ_TX_READY          7u    /* UIPC_Ioctl cmd 7 -> re-arm TX ready */
#define BSA_UIPC_REQ_RX_READY          8u    /* UIPC_Ioctl cmd 8 -> re-arm RX ready after drain! */

typedef void (*bsa_mgt_cback_t)(bsa_u8 event, void *p_data);
typedef void (*bsa_dg_cback_t)(bsa_u8 event, void *p_data);
typedef void (*bsa_uipc_cback_t)(void *p_bt_hdr);

/*
 * tBSA_MGT_OPEN (sizeof = 0x70 = 112 B)
 *   - BSA_MgtOpenInit (0x010bd4): zeroes 0x70 B (7 x stp xzr, xzr)
 *   - UIPC_Init (0x00b450): memcpy(uipc_cb.path, p, 0x64) -> char uipc_path[100]
 *   - BSA_MgtOpen (0x010cd8): ldr x0, [x20, #0x68] -> callback
 */
struct bsa_mgt_open {
    char            uipc_path[100]; /* +0x00..+0x63 */
    bsa_u8          pad0[4];        /* +0x64..+0x67 */
    bsa_mgt_cback_t callback;       /* +0x68..+0x6f */
};
_Static_assert(sizeof(struct bsa_mgt_open) == 0x70u, "tBSA_MGT_OPEN must be 112 B");
_Static_assert(__builtin_offsetof(struct bsa_mgt_open, callback) == 0x68u, "mgt_open.callback @ +0x68");

/* tBSA_MGT_CLOSE (sizeof = 4 B, verified BSA_MgtCloseInit 0x010f0c: str wzr, [x20]) */
struct bsa_mgt_close {
    bsa_u32 dummy;
};
_Static_assert(sizeof(struct bsa_mgt_close) == 4u, "tBSA_MGT_CLOSE must be 4 B");

/* tBSA_DG_ENABLE (sizeof = 8 B, verified BSA_DgEnable 0x019ffc: cmd=0x4b0, len=8) */
struct bsa_dg_enable {
    bsa_dg_cback_t p_cback;
};
_Static_assert(sizeof(struct bsa_dg_enable) == 8u, "tBSA_DG_ENABLE must be 8 B");

/* tBSA_DG_DISABLE (sizeof = 1 B, verified BSA_DgDisable 0x01a0e8: cmd=0x4b1, len=1) */
struct bsa_dg_disable {
    bsa_u8 dummy;
};
_Static_assert(sizeof(struct bsa_dg_disable) == 1u, "tBSA_DG_DISABLE must be 1 B");

/* tBT_UUID (sizeof = 20 B, embedded at +0x28 inside tBSA_DG_LISTEN) */
struct bsa_bt_uuid {
    bsa_u16 len;    /* +0x00: 2 for 16-bit UUID (0x1101), 16 for 128-bit UUID */
    bsa_u16 pad0;   /* +0x02 */
    union {
        bsa_u16 uuid16;
        bsa_u8  uuid128[16];
    } uu;           /* +0x04..+0x13 */
};
_Static_assert(sizeof(struct bsa_bt_uuid) == 20u, "tBT_UUID must be 20 B");

/*
 * tBSA_DG_LISTEN (sizeof = 0x3C = 60 B)
 *   - Verified in BSA_DgListen (0x01a1c8): mov w2, #0x3c; strh w0, [x21, #0x26] (OUT handle!)
 *   - Verified in Spp::pvtCoreDgListen (0x018090): service@0, sec_mask@1, name[35]@2, uuid@0x28
 */
struct bsa_dg_listen {
    bsa_u8             service;          /* +0x00: 1 (BSA_SPP_SERVICE_ID) */
    bsa_u8             sec_mask;         /* +0x01: 0x12 (Auth+Enc) or 0x00 */
    char               service_name[35]; /* +0x02..+0x24: NUL-terminated ASCII */
    bsa_u8             pad0;             /* +0x25 */
    bsa_u16            handle;           /* +0x26..+0x27: OUT handle populated by BSA_DgListen */
    struct bsa_bt_uuid uuid;             /* +0x28..+0x3b */
};
_Static_assert(sizeof(struct bsa_dg_listen) == 0x3Cu, "tBSA_DG_LISTEN must be 60 B");
_Static_assert(__builtin_offsetof(struct bsa_dg_listen, service_name) == 0x02u, "dg_listen.service_name @ +0x02");
_Static_assert(__builtin_offsetof(struct bsa_dg_listen, handle)       == 0x26u, "dg_listen.handle @ +0x26");
_Static_assert(__builtin_offsetof(struct bsa_dg_listen, uuid)         == 0x28u, "dg_listen.uuid @ +0x28");

/* tBSA_DG_CLOSE / tBSA_DG_SHUTDOWN (sizeof = 2 B, cmd=0x4b4 / 0x4b5, len=2) */
struct bsa_dg_close {
    bsa_u16 handle;
};
struct bsa_dg_shutdown {
    bsa_u16 handle;
};
_Static_assert(sizeof(struct bsa_dg_close) == 2u, "tBSA_DG_CLOSE must be 2 B");
_Static_assert(sizeof(struct bsa_dg_shutdown) == 2u, "tBSA_DG_SHUTDOWN must be 2 B");

/*
 * tBSA_DG_OPEN_MSG (sizeof = 0x0E = 14 B)
 *   - Verified in bsa_dg_event_hdlr (0x01a5b8) & Spp::openSessionEvent (0x018bd4):
 *       status @ +0x00 (u16), bd_addr[6] @ +0x02, service @ +0x08, handle @ +0x0A, uipc_channel @ +0x0C
 */
struct bsa_dg_open_msg {
    bsa_u16 status;       /* +0x00: 0 == BSA_SUCCESS */
    bsa_u8  bd_addr[6];   /* +0x02..+0x07 */
    bsa_u8  service;      /* +0x08 */
    bsa_u8  pad0;         /* +0x09 */
    bsa_u16 handle;       /* +0x0a..+0x0b */
    bsa_u8  uipc_channel; /* +0x0c: 0x0B..0x11 */
    bsa_u8  pad1;         /* +0x0d */
};
_Static_assert(sizeof(struct bsa_dg_open_msg) == 0x0Eu, "tBSA_DG_OPEN_MSG must be 14 B");
_Static_assert(__builtin_offsetof(struct bsa_dg_open_msg, bd_addr)      == 0x02u, "open_msg.bd_addr @ +0x02");
_Static_assert(__builtin_offsetof(struct bsa_dg_open_msg, handle)       == 0x0Au, "open_msg.handle @ +0x0A");
_Static_assert(__builtin_offsetof(struct bsa_dg_open_msg, uipc_channel) == 0x0Cu, "open_msg.uipc_channel @ +0x0C");

struct bsa_dg_close_msg {
    bsa_u16 handle;       /* +0x00 */
};
_Static_assert(sizeof(struct bsa_dg_close_msg) == 2u, "tBSA_DG_CLOSE_MSG must be 2 B");

/*
 * tBSA_SEC_REMOVE_DEV (sizeof = 6 B)
 *   - Verified in BSA_SecRemoveDeviceInit (0x012bec) & BSA_SecRemoveDevice (0x012c68, cmd=0x134, len=6)
 */
struct bsa_sec_remove_dev {
    bsa_u8 bd_addr[6];
};
_Static_assert(sizeof(struct bsa_sec_remove_dev) == 6u, "tBSA_SEC_REMOVE_DEV must be 6 B");

/*
 * Broadcom GKI BT_HDR (sizeof = 8 B)
 *   - Required by UIPC_SendBuf (0x00b664 -> uipc_cl_dg_send_buf 0x0107e8) because
 *     UIPC_Send (0x00b6e8) REJECTS DG channels 0x0B..0x11!
 *   - Allocate with GKI_getbuf(sizeof(struct bsa_bt_hdr) + payload_len), write payload at +8.
 *   - Received in UIPC callback; MUST free via GKI_freebuf(p_msg).
 */
struct bsa_bt_hdr {
    bsa_u16 event;          /* +0x00 */
    bsa_u16 len;            /* +0x02: payload byte length */
    bsa_u16 offset;         /* +0x04: 0 */
    bsa_u16 layer_specific; /* +0x06: 0 */
};
_Static_assert(sizeof(struct bsa_bt_hdr) == 8u, "BT_HDR must be 8 B");

/* Runtime-resolved Ver. 2.01 /usr/lib/libbsa.so function table (all 23 verified exports!) */
typedef bsa_status_t (*bsa_mgt_open_init_fn)(struct bsa_mgt_open *p);
typedef bsa_status_t (*bsa_mgt_open_fn)(struct bsa_mgt_open *p);
typedef bsa_status_t (*bsa_mgt_close_init_fn)(struct bsa_mgt_close *p);
typedef bsa_status_t (*bsa_mgt_close_fn)(struct bsa_mgt_close *p);

typedef bsa_status_t (*bsa_dg_enable_init_fn)(struct bsa_dg_enable *p);
typedef bsa_status_t (*bsa_dg_enable_fn)(struct bsa_dg_enable *p);
typedef bsa_status_t (*bsa_dg_disable_init_fn)(struct bsa_dg_disable *p);
typedef bsa_status_t (*bsa_dg_disable_fn)(struct bsa_dg_disable *p);
typedef bsa_status_t (*bsa_dg_listen_init_fn)(struct bsa_dg_listen *p);
typedef bsa_status_t (*bsa_dg_listen_fn)(struct bsa_dg_listen *p);
typedef bsa_status_t (*bsa_dg_close_init_fn)(struct bsa_dg_close *p);
typedef bsa_status_t (*bsa_dg_close_fn)(struct bsa_dg_close *p);
typedef bsa_status_t (*bsa_dg_shutdown_init_fn)(struct bsa_dg_shutdown *p);
typedef bsa_status_t (*bsa_dg_shutdown_fn)(struct bsa_dg_shutdown *p);

typedef bsa_status_t (*bsa_sec_remove_init_fn)(struct bsa_sec_remove_dev *p);
typedef bsa_status_t (*bsa_sec_remove_fn)(struct bsa_sec_remove_dev *p);

typedef bsa_u8       (*bsa_uipc_open_fn)(bsa_u8 ch_id, bsa_uipc_cback_t p_cback);
typedef bsa_u32      (*bsa_uipc_read_fn)(bsa_u8 ch_id, bsa_u16 *p_msg_evt, bsa_u8 *p_buf, bsa_u32 len);
typedef bsa_u8       (*bsa_uipc_send_buf_fn)(bsa_u8 ch_id, struct bsa_bt_hdr *p_msg);
typedef void         (*bsa_uipc_close_fn)(bsa_u8 ch_id);
typedef bsa_u8       (*bsa_uipc_ioctl_fn)(bsa_u8 ch_id, bsa_u32 req, void *param);

typedef void        *(*bsa_gki_getbuf_fn)(bsa_u16 size);
typedef void         (*bsa_gki_freebuf_fn)(void *p_buf);

struct bt_bsa_api {
    bsa_mgt_open_init_fn    mgt_open_init;
    bsa_mgt_open_fn         mgt_open;
    bsa_mgt_close_init_fn   mgt_close_init;
    bsa_mgt_close_fn        mgt_close;

    bsa_dg_enable_init_fn   dg_enable_init;
    bsa_dg_enable_fn        dg_enable;
    bsa_dg_disable_init_fn  dg_disable_init;
    bsa_dg_disable_fn       dg_disable;
    bsa_dg_listen_init_fn   dg_listen_init;
    bsa_dg_listen_fn        dg_listen;
    bsa_dg_close_init_fn    dg_close_init;
    bsa_dg_close_fn         dg_close;
    bsa_dg_shutdown_init_fn dg_shutdown_init;
    bsa_dg_shutdown_fn      dg_shutdown;

    bsa_sec_remove_init_fn  sec_remove_init;
    bsa_sec_remove_fn       sec_remove;

    bsa_uipc_open_fn        uipc_open;
    bsa_uipc_read_fn        uipc_read;
    bsa_uipc_send_buf_fn    uipc_send_buf;
    bsa_uipc_close_fn       uipc_close;
    bsa_uipc_ioctl_fn       uipc_ioctl;

    bsa_gki_getbuf_fn       gki_getbuf;
    bsa_gki_freebuf_fn      gki_freebuf;
};

#endif /* WAVE27_BT_BSA_ABI_H */
