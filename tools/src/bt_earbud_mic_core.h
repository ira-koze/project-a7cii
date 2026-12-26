/*
 * bt_earbud_mic_core.h — Wave 36: Direct Bluetooth Earbuds / AirPods / Sony WF-1000XM5
 *                        Wireless Microphone (`bt_earbud_mic_c2_v1`, Approach B)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Binary-Proven Ver. 2.01 Architecture (100% Volatile RAM-Only, 0 NAND, 0 NVRAM):
 *   - Exclusive Donor Leaf : didx=0x01a7, LEAF_VA=0x05AE6118 (grp=414, sid=0x0635,
 *                            nrows=6 exact, iconless, en9=0->1, rows 0x05AC6858..0x05AC6CA7,
 *                            aliases 1442..1447, 0 leaks across 962 live leaves)
 *   - Live `bsa_server`    : Fixed non-PIE ET_EXEC (0x00400000, ZERO ASLR, stays 100% ALIVE!)
 *       * Dead Cave        : uipc_sv_sco_* @ 0x0040c424..0x0040cae0 (1,724 B max)
 *       * Dead .bss Slot   : uipc_sv_sco_cb @ 0x0065afe8 (holds mapped /tmp_bt/sco_rx.shm VA)
 *       * Hook 0 (SCO RX)  : 0x0047e180 (btu_task case 0x1200; prevents btu_hcif_process_event bug!)
 *       * Hook 1 (Evt Tap) : 0x0047cc78 (btu_hcif_process_event: 0x2C / 0x04 eSCO / 0x05 SCO disc)
 *       * Hook 2 (Doorbell): 0x0047e108 (btu_task GKI_wait: runs VSC/HCI/handle cmds on BTU_TASK)
 *       * Hook 3 (SDP 1.6) : 0x004908f4 (bta_ag_add_record: mov w2,#0x105 -> mov w2,#0x106)
 *   - Shared SHM Ring      : /tmp_bt/sco_rx.shm (16 KB tmpfs lock-free SPSC ring, 128 x 80 B slots)
 *   - Audio Bridge         : Existing silicon-proven `avcam_bt_audio_c2_v1` (BTAB v1 @ 0x46BF00)
 *
 * Every libbsa.so / bsa_server struct size, field offset, and IPC ID below was verified directly
 * by Capstone AArch64 disassembly of Ver. 2.01 libbsa.so (SHA256 4b59efa6...) and bsa_server
 * (SHA256 4e2c7517...) and locked with compile-time _Static_assert checks!
 */
#ifndef WAVE36_BT_EARBUD_MIC_CORE_H
#define WAVE36_BT_EARBUD_MIC_CORE_H

#include <stddef.h>
#include <stdint.h>

typedef uint8_t  be_u8;
typedef uint16_t be_u16;
typedef int16_t  be_i16;
typedef uint32_t be_u32;
typedef int32_t  be_i32;
typedef uint64_t be_u64;

/* =========================================================================
 * 1. Module Identity, 6-Row Menu Modes, States & HUD Telemetry ('BEMC' v1)
 * ========================================================================= */
#define BTEMIC_MAGIC               0x434D4542u /* 'BEMC' */
#define BTEMIC_VERSION             1u
#define BTEMIC_NROWS               6u
#define BTEMIC_HUD_DATA_OFF        0x0200u
#define UX_SRC_BTEMIC              36u

/* 6 Opt-In Menu Rows on exclusive Ver. 2.01 donor leaf 0x01a7 (0x05AE6118) */
#define BTEMIC_MODE_OFF            0u /* Row 0 (1442): Off */
#define BTEMIC_MODE_PROBE          1u /* Row 1 (1443): BCM4339 SCO Probe (5s) */
#define BTEMIC_MODE_PAIR           2u /* Row 2 (1444): Pair / Connect Earbuds */
#define BTEMIC_MODE_LIVE_MSBC      3u /* Row 3 (1445): Live Mic (16kHz mSBC) */
#define BTEMIC_MODE_LIVE_CVSD      4u /* Row 4 (1446): Live Mic (8kHz CVSD) */
#define BTEMIC_MODE_SELFTEST       5u /* Row 5 (1447): Loopback Self-Test */

/* Live states for HUD / L36 telemetry */
#define BTEMIC_STATE_OFF           0u
#define BTEMIC_STATE_INIT          1u
#define BTEMIC_STATE_PROBING       2u
#define BTEMIC_STATE_SCANNING      3u
#define BTEMIC_STATE_SLC_OPEN      4u
#define BTEMIC_STATE_STREAM_MSBC   5u
#define BTEMIC_STATE_STREAM_CVSD   6u
#define BTEMIC_STATE_SELFTEST      7u
#define BTEMIC_STATE_ERROR         8u

/* Diagnostic error codes */
#define BTEMIC_ERR_NONE            0u
#define BTEMIC_ERR_NO_DLSYM        1u
#define BTEMIC_ERR_NO_LIBBSA       2u
#define BTEMIC_ERR_BSA_SYM         3u
#define BTEMIC_ERR_MGT_OPEN        4u
#define BTEMIC_ERR_PROBE_1002      5u
#define BTEMIC_ERR_PROBE_1005      6u
#define BTEMIC_ERR_PROBE_FC1C      7u
#define BTEMIC_ERR_AG_ENABLE       8u
#define BTEMIC_ERR_AG_REG          9u
#define BTEMIC_ERR_DISC_START      10u
#define BTEMIC_ERR_NO_EARBUDS      11u
#define BTEMIC_ERR_AG_OPEN         12u
#define BTEMIC_ERR_BSA_PID         13u
#define BTEMIC_ERR_BSA_GUARD       14u
#define BTEMIC_ERR_BSA_PATCH       15u
#define BTEMIC_ERR_SHM_OPEN        16u
#define BTEMIC_ERR_SCO_SETUP       17u
#define BTEMIC_ERR_MMAP            18u
#define BTEMIC_ERR_PTHREAD         19u
#define BTEMIC_ERR_SELFTEST        20u

/* =========================================================================
 * 2. Ver. 2.01 `bsa_server` Fixed VAs (Non-PIE ET_EXEC, Zero ASLR)
 * ========================================================================= */
#define BSA_CAVE_VA                0x0040C424u /* uipc_sv_sco_read_task..uipc_sv_sco_send */
#define BSA_CAVE_END_VA            0x0040CAE0u
#define BSA_CAVE_MAX_BYTES         1724u       /* 0x0040cae0 - 0x0040c424 */
#define BSA_BSS_SHM_PTR_VA         0x0065AFE8u /* uipc_sv_sco_cb[0] dead 32 B .bss slot */

#define BSA_HOOK_SCO_RX_VA         0x0047E180u /* btu_task case 0x1200: b.eq #0x47e254 */
#define BSA_HOOK_EVT_TAP_VA        0x0047CC78u /* btu_hcif_process_event: stp x29,x30,[sp,#-0x80]! */
#define BSA_HOOK_DOORBELL_VA       0x0047E108u /* btu_task GKI_wait: bl #0x404e14 */
#define BSA_HOOK_SDP_VER_VA        0x004908F4u /* bta_ag_add_record: mov w2, #0x105 */

#define BSA_STOCK_SCO_RX_INSN      0x540006A0u /* b.eq #0x47e254 */
#define BSA_STOCK_EVT_TAP_INSN     0xA9B87BFDu /* stp x29, x30, [sp, #-0x80]! */
#define BSA_STOCK_DOORBELL_INSN    0x97FE1B43u /* bl #0x404e14 */
#define BSA_STOCK_SDP_VER_INSN     0x528020A2u /* mov w2, #0x105 */
#define BSA_PATCH_SDP_VER_INSN     0x528020C2u /* mov w2, #0x106 (HFP 1.6 WBS SDP) */

#define BSA_FN_GKI_GETPOOLBUF      0x00402FF4u
#define BSA_FN_GKI_FREEBUF         0x00403170u
#define BSA_FN_GKI_WAIT            0x00404E14u
#define BSA_FN_BTE_HCISU_SEND      0x004B51FCu
#define BSA_FN_BTU_HCIF_SEND_CMD   0x0047C9F4u
#define BSA_FN_BTM_VSC             0x0042D154u
#define BSA_FN_BTM_GET_HANDLE      0x00428D88u
#define BSA_VA_SCO_RX_RET          0x0047E1F0u
#define BSA_VA_EVT_STOCK_CONT      0x0047CC7Cu

/* =========================================================================
 * 3. Lock-Free `/tmp_bt/sco_rx.shm` Shared Memory ABI (16,384 B exact)
 * ========================================================================= */
#define BTEMIC_SHM_PATH            "/tmp_bt/sco_rx.shm"
#define BTEMIC_SHM_MAGIC           0x584F4353u /* 'SCOX' */
#define BTEMIC_SHM_VERSION         1u
#define BTEMIC_SHM_BYTES           16384u      /* 4 x 4 KB pages */
#define BTEMIC_SHM_RING_OFF        0x0200u
#define BTEMIC_SHM_RING_SLOTS      128u
#define BTEMIC_SHM_RING_MASK       (BTEMIC_SHM_RING_SLOTS - 1u)
#define BTEMIC_SHM_SLOT_BYTES      80u

/* Doorbell commands executed in real bsa_server BTU_TASK context */
#define BTEMIC_CMD_NOP             0u
#define BTEMIC_CMD_VSC             1u /* BTM_VendorSpecificCommand(opcode, len, payload, NULL) */
#define BTEMIC_CMD_RAW_HCI         2u /* GKI_getpoolbuf(2) + btu_hcif_send_cmd(0, p_buf) */
#define BTEMIC_CMD_GET_ACL_HANDLE  3u /* BTM_GetHCIConnHandle(bd_addr, transport) -> cmd_result */

/* Cave config literal table (11 x u64 = 88 B at cave + cfg_off) */
struct btemic_cave_cfg {
    be_u64 shm_ptr_slot_va;    /* +0x00: 0x0065afe8 in bsa_server */
    be_u64 fn_gki_getpoolbuf;  /* +0x08: 0x00402ff4 */
    be_u64 fn_gki_freebuf;     /* +0x10: 0x00403170 */
    be_u64 fn_gki_wait;        /* +0x18: 0x00404e14 */
    be_u64 fn_bte_hcisu_send;  /* +0x20: 0x004b51fc */
    be_u64 fn_btu_hcif_send;   /* +0x28: 0x0047c9f4 */
    be_u64 fn_btm_vsc;         /* +0x30: 0x0042d154 */
    be_u64 fn_btm_get_handle;  /* +0x38: 0x00428d88 */
    be_u64 va_sco_rx_ret;      /* +0x40: 0x0047e1f0 (0 in test -> ret) */
    be_u64 va_evt_stock_cont;  /* +0x48: 0x0047cc7c (0 in test -> mov w0,#0xbeef; ret) */
    be_u64 flags;              /* +0x50: bit0 = skip Linux openat/mmap/munmap syscalls (test) */
};
_Static_assert(sizeof(struct btemic_cave_cfg) == 88u, "btemic_cave_cfg must be 88 B");

struct btemic_sco_slot {
    be_u64 cntvct;             /* +0x00: ARM generic timer cntvct_el0 */
    be_u16 handle_flags;       /* +0x08: bits 11:0 = sco_handle, bits 13:12 = pkt_status_flag */
    be_u8  data_len;           /* +0x0a: payload bytes (0..64, typically 60) */
    be_u8  flags;              /* +0x0b */
    be_u32 seq;                /* +0x0c: monotonic packet sequence */
    be_u8  payload[64];        /* +0x10..+0x4f: raw SCO payload (H2+mSBC or CVSD) */
};
_Static_assert(sizeof(struct btemic_sco_slot) == BTEMIC_SHM_SLOT_BYTES, "btemic_sco_slot must be 80 B");

struct btemic_sco_shm {
    /* 0x000..0x04f: Control & RX/TX counters */
    be_u32          magic;                  /* +0x000: 'SCOX' */
    be_u32          version;                /* +0x004: 1 */
    volatile be_u32 active;                 /* +0x008: 1 = active, 0 = disarmed */
    volatile be_u32 teardown_req;           /* +0x00c: 1 = cave unmaps shm & clears BSS slot */
    volatile be_u32 rx_wp;                  /* +0x010: cave write cursor (RELEASE) */
    volatile be_u32 rx_rp;                  /* +0x014: client read cursor (RELEASE) */
    volatile be_u32 rx_drops;               /* +0x018: ring-full drops */
    volatile be_u32 tx_keepalive_en;        /* +0x01c: 0=off, 1=mSBC H2 silence TX, 2=CVSD silence TX */
    volatile be_u32 tx_pkts_sent;           /* +0x020: TX keepalive SCO packets sent */
    volatile be_u32 rx_pkts_total;          /* +0x024: total RX SCO packets seen */
    volatile be_u32 active_sco_handle;      /* +0x028: 0xFFFF when idle, else 12-bit SCO handle */
    volatile be_u32 sync_conn_seq;          /* +0x02c: bumped on HCI 0x2C */
    volatile be_u8  sync_status;            /* +0x030 */
    volatile be_u8  sync_link_type;         /* +0x031: 0=SCO, 2=eSCO */
    volatile be_u8  sync_tx_interval;       /* +0x032 */
    volatile be_u8  sync_air_mode;          /* +0x033: 2=CVSD, 3=Transparent/mSBC */
    volatile be_u16 sync_rx_pkt_len;        /* +0x034 */
    volatile be_u16 sync_sco_handle;        /* +0x036 */
    volatile be_u8  sync_bd_addr[6];        /* +0x038 */
    volatile be_u8  auto_accept_esco;       /* +0x03e: 1 = auto-accept incoming 0x04 SCO/eSCO */
    volatile be_u8  tx_h2_seq;              /* +0x03f: 0..3 H2 TX counter */
    volatile be_u32 disc_seq;               /* +0x040: bumped on HCI 0x05 for active_sco_handle */
    volatile be_u16 disc_handle;            /* +0x044 */
    volatile be_u8  disc_reason;            /* +0x046 */
    volatile be_u8  pad0;                   /* +0x047 */
    volatile be_u32 evt_tapped_cnt;         /* +0x048 */
    volatile be_u32 doorbell_ticks;         /* +0x04c */

    /* 0x050..0x0af: BTU_TASK Doorbell RPC */
    volatile be_u32 cmd_seq;                /* +0x050: client bumps to invoke doorbell */
    volatile be_u32 cmd_ack;                /* +0x054: cave sets == cmd_seq when done */
    volatile be_u32 cmd_op;                 /* +0x058: BTEMIC_CMD_* */
    volatile be_u32 cmd_result;             /* +0x05c: return value (e.g. ACL handle) */
    volatile be_u16 cmd_vsc_opcode;         /* +0x060 */
    volatile be_u16 cmd_len;                /* +0x062: <= 64 */
    be_u8           cmd_bd_addr[6];         /* +0x064 */
    be_u8           cmd_transport;          /* +0x06a: 1 = BR/EDR */
    be_u8           pad1[5];                /* +0x06b..+0x06f */
    be_u8           cmd_payload[64];        /* +0x070..+0x0af */

    /* 0x0b0..0x0ef: Pre-encoded 60 B TX silence keepalive payload */
    be_u8           tx_silence_payload[64]; /* +0x0b0..+0x0ef */

    /* 0x0f0..0x137: Pre-built HCI 0x0429 / 0x043E auto-accept template (bd_addr patched @ +3) */
    be_u8           accept_hci_template[72];/* +0x0f0..+0x137 */

    be_u8           reserved_hdr[BTEMIC_SHM_RING_OFF - 0x138u]; /* +0x138..+0x1ff */

    /* 0x200..0x29ff: 128 x 80 B SPSC SCO RX packet ring (10,240 B) */
    struct btemic_sco_slot ring[BTEMIC_SHM_RING_SLOTS];

    /* 0x2a00..0x3fff: Padding to exact 16,384 B (4 pages) */
    be_u8           reserved_tail[BTEMIC_SHM_BYTES - BTEMIC_SHM_RING_OFF - (BTEMIC_SHM_RING_SLOTS * BTEMIC_SHM_SLOT_BYTES)];
};

_Static_assert(sizeof(struct btemic_sco_shm) == BTEMIC_SHM_BYTES, "btemic_sco_shm must be 16384 B");
_Static_assert(offsetof(struct btemic_sco_shm, active)              == 0x008u, "shm.active");
_Static_assert(offsetof(struct btemic_sco_shm, teardown_req)        == 0x00cu, "shm.teardown_req");
_Static_assert(offsetof(struct btemic_sco_shm, rx_wp)               == 0x010u, "shm.rx_wp");
_Static_assert(offsetof(struct btemic_sco_shm, rx_rp)               == 0x014u, "shm.rx_rp");
_Static_assert(offsetof(struct btemic_sco_shm, tx_keepalive_en)     == 0x01cu, "shm.tx_keepalive_en");
_Static_assert(offsetof(struct btemic_sco_shm, active_sco_handle)   == 0x028u, "shm.active_sco_handle");
_Static_assert(offsetof(struct btemic_sco_shm, sync_conn_seq)       == 0x02cu, "shm.sync_conn_seq");
_Static_assert(offsetof(struct btemic_sco_shm, auto_accept_esco)    == 0x03eu, "shm.auto_accept_esco");
_Static_assert(offsetof(struct btemic_sco_shm, disc_seq)            == 0x040u, "shm.disc_seq");
_Static_assert(offsetof(struct btemic_sco_shm, cmd_seq)             == 0x050u, "shm.cmd_seq");
_Static_assert(offsetof(struct btemic_sco_shm, cmd_ack)             == 0x054u, "shm.cmd_ack");
_Static_assert(offsetof(struct btemic_sco_shm, cmd_op)              == 0x058u, "shm.cmd_op");
_Static_assert(offsetof(struct btemic_sco_shm, cmd_result)          == 0x05cu, "shm.cmd_result");
_Static_assert(offsetof(struct btemic_sco_shm, cmd_payload)         == 0x070u, "shm.cmd_payload");
_Static_assert(offsetof(struct btemic_sco_shm, tx_silence_payload)  == 0x0b0u, "shm.tx_silence_payload");
_Static_assert(offsetof(struct btemic_sco_shm, accept_hci_template) == 0x0f0u, "shm.accept_hci_template");
_Static_assert(offsetof(struct btemic_sco_shm, ring)                == 0x200u, "shm.ring");

/* =========================================================================
 * 4. Binary-Proven Ver. 2.01 Broadcom BSA TM / AG / Disc / Sec ABI
 * ========================================================================= */
#define BTEMIC_BSA_SUCCESS             0
#define BTEMIC_BSA_ALREADY_CONNECTED   0x73
#define BTEMIC_BSA_DISC_DEV_BR_EDR     1u
#define BTEMIC_BSA_SVC_HFP_HSP         0x00000060u /* BSA_HSP_SERVICE_MASK | BSA_HFP_SERVICE_MASK */
#define BTEMIC_BSA_AG_FEAT_ECNR        0x0020u
#define BTEMIC_BSA_AG_FEAT_CODEC       0x0200u     /* HFP 1.6 WBS (+BRSF bit 9 & SDP bit 5!) */
#define BTEMIC_BSA_AG_SCO_ROUTE_PCM    0u          /* MUST be 0 to bypass bsa_sco_set_route 0xD2! */
#define BTEMIC_BSA_AG_RES_BCS          19u         /* +BCS: <codec> */
#define BTEMIC_BSA_AG_RES_UNAT         20u         /* Raw AT response / OK */

/* Verified in bsa_sv_bta_ag_evt_hdlr (0x4e3120..0x4e32fc) & libbsa.so bsa_ag_event_hdlr (0x1afc4) */
#define BTEMIC_AG_OPEN_EVT             0u          /* IPC 0x451d */
#define BTEMIC_AG_CLOSE_EVT            1u          /* IPC 0x451e */
#define BTEMIC_AG_CONN_EVT             2u          /* IPC 0x451f (SLC complete!) */
#define BTEMIC_AG_AUDIO_OPEN_EVT       3u          /* IPC 0x4520 */
#define BTEMIC_AG_AUDIO_CLOSE_EVT      4u          /* IPC 0x4521 */
#define BTEMIC_AG_AT_BCC_EVT           24u         /* IPC 0x4535 (BTA_AG_AT_BCC_EVT=25 -> client 24) */
#define BTEMIC_AG_AT_BAC_EVT           25u         /* IPC 0x4536 (BTA_AG_AT_BAC_EVT=26 -> client 25) */
#define BTEMIC_AG_AT_BCS_EVT           26u         /* IPC 0x4537 (BTA_AG_AT_BCS_EVT=27 -> client 26) */

#define BTEMIC_DISC_NEW_EVT            0u
#define BTEMIC_DISC_CMPL_EVT           1u
#define BTEMIC_MGT_STATUS_EVT          0u
#define BTEMIC_MGT_DISCONNECT_EVT      1u

typedef void (*btemic_mgt_cback_t)(be_u32 evt, void *p_data);
typedef void (*btemic_ag_cback_t)(be_u32 evt, void *p_data);
typedef void (*btemic_disc_cback_t)(be_u32 evt, void *p_data);

/* tBSA_MGT_OPEN (112 B, verified libbsa 0x10bd4/0x10c64) */
typedef struct {
    char               uipc_path[100]; /* +0x00 */
    be_u8              pad0[4];        /* +0x64 */
    btemic_mgt_cback_t callback;       /* +0x68 */
} btemic_bsa_mgt_open_t;
_Static_assert(sizeof(btemic_bsa_mgt_open_t) == 112u, "tBSA_MGT_OPEN == 112 B");

typedef struct { be_u32 dummy[2]; } btemic_bsa_mgt_close_t;

/*
 * tBSA_TM_VSC (0x106 = 262 B, verified libbsa 0x13dd0/0x13e2c & bsa_server 0x4d66d4/0x4d58c8)
 */
typedef struct {
    be_u16 opcode;     /* +0x00: e.g. 0xFC1C (Write_SCO_PCM_Int_Param) */
    be_u16 length;     /* +0x02: IN param len / OUT response len */
    be_u16 status;     /* +0x04: OUT BSA status */
    be_u8  data[256];  /* +0x06..+0x105: IN params / OUT response (data[0] = HCI status) */
} btemic_bsa_tm_vsc_t;
_Static_assert(sizeof(btemic_bsa_tm_vsc_t) == 0x106u, "tBSA_TM_VSC == 262 B");
_Static_assert(offsetof(btemic_bsa_tm_vsc_t, status) == 4u, "tm_vsc.status == +4");
_Static_assert(offsetof(btemic_bsa_tm_vsc_t, data) == 6u, "tm_vsc.data == +6");

/*
 * tBSA_TM_HCI_CMD (0x106 = 262 B, verified libbsa 0x13ed8/0x13f34 & bsa_server 0x4d6794/0x4d6044)
 *   CRITICAL Ver. 2.01 disassembly proof:
 *     - bsa_sv_tm_hci_hdlr @ 0x4d685c reads no_opcode_swap @ +0x06; when 1, keeps host LE opcode!
 *     - bsa_sv_tm_hci_cback @ 0x4d60b0 copies response payload (after status byte) to +0x07!
 */
typedef struct {
    be_u16 opcode;          /* +0x00: e.g. 0x1002 / 0x1005 */
    be_u16 length;          /* +0x02: IN param len / OUT response payload len */
    be_u16 status;          /* +0x04: OUT HCI status byte */
    be_u8  no_opcode_swap;  /* +0x06: MUST set to 1 so 0x1002/0x1005 are NOT byte-swapped! */
    be_u8  data[255];       /* +0x07..+0x105: IN params / OUT response payload */
} btemic_bsa_tm_hci_t;
_Static_assert(sizeof(btemic_bsa_tm_hci_t) == 0x106u, "tBSA_TM_HCI_CMD == 262 B");
_Static_assert(offsetof(btemic_bsa_tm_hci_t, no_opcode_swap) == 6u, "tm_hci.no_opcode_swap == +6");
_Static_assert(offsetof(btemic_bsa_tm_hci_t, data) == 7u, "tm_hci.data == +7");

/* tBSA_TM_GET_HANDLE (12 B, verified libbsa 0x14724/0x14780 & bsa_server 0x4d6120) */
typedef struct {
    be_u16 status;     /* +0x00: OUT */
    be_u8  bd_addr[6]; /* +0x02..+0x07: IN */
    be_u8  transport;  /* +0x08: IN (1 = BR/EDR) */
    be_u8  pad0;       /* +0x09 */
    be_u16 handle;     /* +0x0a: OUT ACL HCI handle */
} btemic_bsa_tm_get_handle_t;
_Static_assert(sizeof(btemic_bsa_tm_get_handle_t) == 12u, "tBSA_TM_GET_HANDLE == 12 B");
_Static_assert(offsetof(btemic_bsa_tm_get_handle_t, handle) == 0x0au, "tm_get_handle.handle == +0x0a");

/* tBSA_AG_ENABLE (8 B, verified libbsa 0x1a6a8/0x1a720) */
typedef struct {
    btemic_ag_cback_t p_cback; /* +0x00 */
} btemic_bsa_ag_enable_t;
_Static_assert(sizeof(btemic_bsa_ag_enable_t) == 8u, "tBSA_AG_ENABLE == 8 B");

typedef struct { be_u16 dummy; } btemic_bsa_ag_disable_t;

/* tBSA_AG_REGISTER (0x138 = 312 B, verified libbsa 0x1a858/0x1a8ec & bsa_server 0x4e2714) */
typedef struct {
    be_u32 services;              /* +0x000: default 0x60 */
    be_u8  sec_mask;              /* +0x004 */
    be_u8  pad0;                  /* +0x005 */
    be_u16 features;              /* +0x006: BTEMIC_BSA_AG_FEAT_CODEC | ECNR */
    char   service_name[2][150];  /* +0x008..+0x133: 2 x 150 B (+0x08 & +0x9e) */
    be_u8  sco_route;             /* +0x134: SET TO 0 to bypass bsa_sco_set_route 0xD2! */
    be_u8  uipc_channel;          /* +0x135: OUT */
    be_u16 hndl;                  /* +0x136: OUT AG handle */
} btemic_bsa_ag_register_t;
_Static_assert(sizeof(btemic_bsa_ag_register_t) == 0x138u, "tBSA_AG_REGISTER == 312 B");
_Static_assert(offsetof(btemic_bsa_ag_register_t, features)  == 0x006u, "ag_reg.features == +6");
_Static_assert(offsetof(btemic_bsa_ag_register_t, sco_route) == 0x134u, "ag_reg.sco_route == +0x134");
_Static_assert(offsetof(btemic_bsa_ag_register_t, hndl)      == 0x136u, "ag_reg.hndl == +0x136");

typedef struct { be_u16 hndl; } btemic_bsa_ag_deregister_t;
typedef struct { be_u16 hndl; } btemic_bsa_ag_close_t;

/* tBSA_AG_OPEN (16 B, verified libbsa 0x1aa88/0x1ab08 & bsa_server 0x4e2994) */
typedef struct {
    be_u8  bd_addr[6]; /* +0x00 */
    be_u16 hndl;       /* +0x06 */
    be_u8  sec_mask;   /* +0x08 */
    be_u8  pad0[3];    /* +0x09..+0x0b */
    be_u32 services;   /* +0x0c: default 0x60 */
} btemic_bsa_ag_open_t;
_Static_assert(sizeof(btemic_bsa_ag_open_t) == 16u, "tBSA_AG_OPEN == 16 B");
_Static_assert(offsetof(btemic_bsa_ag_open_t, hndl)     == 6u,  "ag_open.hndl == +6");
_Static_assert(offsetof(btemic_bsa_ag_open_t, services) == 12u, "ag_open.services == +12");

/* tBSA_AG_RESULT (0x114 = 276 B, verified libbsa 0x1aec0/0x1af44 & bsa_server 0x48cfc8/0x48e598) */
typedef struct {
    be_u16 hndl;        /* +0x000 */
    be_u8  result;      /* +0x002: 19=BCS, 20=UNAT */
    be_u8  pad0;        /* +0x003 */
    char   str[256];    /* +0x004..+0x103: AT response string */
    be_u32 pad_num0;    /* +0x104 */
    be_u32 pad_num1;    /* +0x108 */
    be_u16 num;         /* +0x10c: maps to BTA msg +0x112 */
    be_u16 audio_hndl;  /* +0x10e: maps to BTA msg +0x114 */
    be_u16 errcode;     /* +0x110: maps to BTA msg +0x116 */
    be_u8  ok_flag;     /* +0x112: maps to BTA msg +0x118 (0=raw, 1=OK, 2=ERROR) */
    be_u8  pad1;        /* +0x113 */
} btemic_bsa_ag_result_t;
_Static_assert(sizeof(btemic_bsa_ag_result_t) == 0x114u, "tBSA_AG_RESULT == 276 B");
_Static_assert(offsetof(btemic_bsa_ag_result_t, str)     == 0x004u, "ag_res.str == +4");
_Static_assert(offsetof(btemic_bsa_ag_result_t, num)     == 0x10cu, "ag_res.num == +0x10c");
_Static_assert(offsetof(btemic_bsa_ag_result_t, ok_flag) == 0x112u, "ag_res.ok_flag == +0x112");

/* AG callback event payloads (verified in bsa_sv_bta_ag_evt_hdlr 0x4e3120..0x4e32fc) */
typedef struct {
    be_u16 hndl;       /* +0x00 */
    be_u8  bd_addr[6]; /* +0x02 */
    be_u16 status;     /* +0x08 */
    be_u8  service;    /* +0x0a */
    be_u8  pad0;       /* +0x0b */
} btemic_bsa_ag_open_msg_t;
_Static_assert(sizeof(btemic_bsa_ag_open_msg_t) == 12u, "tBSA_AG_OPEN_MSG == 12 B");

typedef struct {
    be_u16 hndl;       /* +0x00 */
    be_u8  bd_addr[6]; /* +0x02 */
    be_u16 service;    /* +0x08 */
    be_u8  extra[10];  /* +0x0a..+0x13 */
} btemic_bsa_ag_conn_msg_t;
_Static_assert(sizeof(btemic_bsa_ag_conn_msg_t) == 20u, "tBSA_AG_CONN_MSG == 20 B");

typedef struct {
    be_u16 hndl;       /* +0x000 */
    char   str[256];   /* +0x002..+0x101 (e.g. "1,2" for AT+BAC) */
    be_u16 pad0;       /* +0x102 */
    be_u16 num;        /* +0x104 (e.g. 2 for AT+BCS=2) */
    be_u8  idx;        /* +0x106 */
    be_u8  pad1;       /* +0x107 */
} btemic_bsa_ag_val_msg_t;
_Static_assert(sizeof(btemic_bsa_ag_val_msg_t) == 0x108u, "tBSA_AG_VAL_MSG == 264 B");
_Static_assert(offsetof(btemic_bsa_ag_val_msg_t, num) == 0x104u, "ag_val.num == +0x104");

/* Discovery & Bond structs */
typedef struct {
    be_u32              duration;    /* +0x00 */
    be_u32              pad0;        /* +0x04 */
    btemic_disc_cback_t p_cback;     /* +0x08 */
    be_u32              services;    /* +0x10 */
    be_u8               pad1[12];    /* +0x14..+0x1f */
    be_u8               device_type; /* +0x20: 1=BR/EDR */
    be_u8               pad2[7];     /* +0x21..+0x27 */
} btemic_bsa_disc_start_t;
_Static_assert(sizeof(btemic_bsa_disc_start_t) == 40u, "tBSA_DISC_START == 40 B");

typedef struct { be_u32 dummy; } btemic_bsa_disc_abort_t;
typedef struct { be_u8 bd_addr[6]; } btemic_bsa_sec_bond_t;
_Static_assert(sizeof(btemic_bsa_sec_bond_t) == 6u, "tBSA_SEC_BOND == 6 B");

typedef struct {
    be_u8  bd_addr[6];         /* +0x000 */
    be_u8  class_of_device[3]; /* +0x006 */
    char   name[249];          /* +0x009 */
    be_u8  pad0[2];            /* +0x102 */
    be_i32 rssi;               /* +0x104 */
    be_u32 services;           /* +0x108 */
    be_u8  eir_vid_pid[10];    /* +0x10c */
    be_u8  eir_data[240];      /* +0x116 */
    be_u8  inq_result_type;    /* +0x206 */
    be_u8  ble_addr_type;      /* +0x207 */
    be_u8  device_type;        /* +0x208 */
    be_u8  pad1[3];            /* +0x209..+0x20b */
} btemic_bsa_disc_new_msg_t;
_Static_assert(sizeof(btemic_bsa_disc_new_msg_t) == 0x20cu, "tBSA_DISC_NEW_MSG == 524 B");

/* =========================================================================
 * 5. Lock-Free Peer HUD Telemetry ('BEMC' v1, 64 B @ H.data + 0x0200)
 * ========================================================================= */
struct btemic_hud_telemetry {
    be_u32 magic;          /* +0x00: BTEMIC_MAGIC ('BEMC') */
    be_u32 version;        /* +0x04: 1u */
    be_u32 state;          /* +0x08: BTEMIC_STATE_* */
    be_u32 mode;           /* +0x0c: BTEMIC_MODE_* (0..5) */
    be_u32 codec;          /* +0x10: 0=none, 1=CVSD 8kHz, 2=mSBC 16kHz */
    be_u32 slots_pushed;   /* +0x14: 0x1800-B 48 kHz stereo slots written to BTAB */
    be_u32 peak_dbfs_abs;  /* +0x18: 0..96 (-dBFS) */
    be_u32 probe_flags;    /* +0x1c: BTEMIC_PROBE_F_* */
    be_u8  bd_addr[6];     /* +0x20: active/cached earbud BD_ADDR */
    be_u8  has_bd_addr;    /* +0x26 */
    be_u8  avcam_linked;   /* +0x27 */
    char   dev_name[24];   /* +0x28..+0x3f */
};
_Static_assert(sizeof(struct btemic_hud_telemetry) == 64u, "btemic_hud_telemetry == 64 B");

/* =========================================================================
 * 6. Pure-Integer HCI Builders, Probe Parsers & Codec API
 * ========================================================================= */
#define BTEMIC_PROBE_F_1002_OK     (1u << 0)
#define BTEMIC_PROBE_F_0428        (1u << 1)
#define BTEMIC_PROBE_F_043D        (1u << 2)
#define BTEMIC_PROBE_F_0C26        (1u << 3)
#define BTEMIC_PROBE_F_0C2F        (1u << 4)
#define BTEMIC_PROBE_F_1005_OK     (1u << 5)
#define BTEMIC_PROBE_F_FC1C_OK     (1u << 6)

struct btemic_probe_result {
    be_u32 flags;
    be_u16 sco_pkt_len;
    be_u16 sco_num_pkts;
    be_u16 fc1c_status;
    be_u16 hci_err_status;
};

static inline void btemic_put_le16(be_u8 *p, be_u16 v) {
    p[0] = (be_u8)(v & 0xFFu);
    p[1] = (be_u8)((v >> 8) & 0xFFu);
}

static inline void btemic_put_le32(be_u8 *p, be_u32 v) {
    p[0] = (be_u8)(v & 0xFFu);
    p[1] = (be_u8)((v >> 8) & 0xFFu);
    p[2] = (be_u8)((v >> 16) & 0xFFu);
    p[3] = (be_u8)((v >> 24) & 0xFFu);
}

static inline be_u16 btemic_get_le16(const be_u8 *p) {
    return (be_u16)((be_u16)p[0] | ((be_u16)p[1] << 8));
}

static inline be_u32 btemic_probe_parse_1002(const be_u8 *cmd_mask, be_u32 len) {
    /* Bluetooth Core Spec Vol 4 Part E Sec 6.27 (0-indexed 64-octet Supported_Commands bitmask):
     *   Octet  9 bit 3 (0x08): HCI_Write_Voice_Setting (0x0C26)
     *   Octet 10 bit 4 (0x10): HCI_Write_Synchronous_Flow_Control_Enable (0x0C2F)
     *   Octet 16 bits 3..4 (0x18): HCI_Setup/Accept_Synchronous_Connection (0x0428/0x0429)
     *   Octet 29 bits 3..4 (0x18): HCI_Enhanced_Setup/Accept_Synchronous_Connection (0x043D/0x043E)
     */
    if (!cmd_mask || len < 30u) return 0u;
    be_u32 f = BTEMIC_PROBE_F_1002_OK;
    if ((cmd_mask[9]  & 0x08u) != 0u)    f |= BTEMIC_PROBE_F_0C26;
    if ((cmd_mask[10] & 0x10u) != 0u)    f |= BTEMIC_PROBE_F_0C2F;
    if ((cmd_mask[16] & 0x18u) == 0x18u) f |= BTEMIC_PROBE_F_0428;
    if ((cmd_mask[29] & 0x18u) == 0x18u) f |= BTEMIC_PROBE_F_043D;
    return f;
}

static inline int btemic_probe_parse_1005(const be_u8 *pl, be_u32 len,
                                          be_u16 *out_sco_len, be_u16 *out_sco_num) {
    if (!pl || len < 7u) return 0;
    be_u16 sl = (be_u16)pl[2];
    be_u16 sn = btemic_get_le16(pl + 5);
    if (out_sco_len) *out_sco_len = sl;
    if (out_sco_num) *out_sco_num = sn;
    return (sl >= 60u && sn >= 2u) ? 1 : 0;
}

static inline be_u16 btemic_build_hci_0c26(be_u8 out[8], be_u16 voice_setting) {
    out[0] = 0x26u; out[1] = 0x0Cu; out[2] = 0x02u;
    btemic_put_le16(out + 3, voice_setting);
    return 5u;
}

static inline be_u16 btemic_build_hci_0c2f(be_u8 out[8], be_u8 enable) {
    out[0] = 0x2Fu; out[1] = 0x0Cu; out[2] = 0x01u; out[3] = enable ? 1u : 0u;
    return 4u;
}

static inline be_u16 btemic_build_hci_0406(be_u8 out[8], be_u16 sco_handle, be_u8 reason) {
    out[0] = 0x06u; out[1] = 0x04u; out[2] = 0x03u;
    btemic_put_le16(out + 3, (be_u16)(sco_handle & 0x0FFFu));
    out[5] = reason;
    return 6u;
}

static inline be_u16 btemic_build_hci_0428(be_u8 out[24], be_u16 acl_handle, int is_msbc) {
    out[0] = 0x28u; out[1] = 0x04u; out[2] = 17u;
    btemic_put_le16(out + 3,  (be_u16)(acl_handle & 0x0FFFu));
    btemic_put_le32(out + 5,  8000u);
    btemic_put_le32(out + 9,  8000u);
    btemic_put_le16(out + 13, is_msbc ? 13u : 10u);
    btemic_put_le16(out + 15, is_msbc ? 0x0063u : 0x0060u);
    out[17] = is_msbc ? 2u : 1u;
    btemic_put_le16(out + 18, is_msbc ? 0x0380u : 0x038Fu);
    return 20u;
}

static inline be_u16 btemic_build_hci_0429_tpl(be_u8 out[32], int is_msbc) {
    out[0] = 0x29u; out[1] = 0x04u; out[2] = 21u;
    for (be_u32 i = 0u; i < 6u; ++i) out[3u + i] = 0u;
    btemic_put_le32(out + 9,  8000u);
    btemic_put_le32(out + 13, 8000u);
    btemic_put_le16(out + 17, is_msbc ? 13u : 10u);
    btemic_put_le16(out + 19, is_msbc ? 0x0063u : 0x0060u);
    out[21] = is_msbc ? 2u : 1u;
    btemic_put_le16(out + 22, is_msbc ? 0x0380u : 0x038Fu);
    return 24u;
}

static inline be_u16 btemic_build_hci_043d(be_u8 out[64], be_u16 acl_handle, int is_msbc) {
    for (be_u32 i = 0u; i < 64u; ++i) out[i] = 0u;
    out[0] = 0x3Du; out[1] = 0x04u; out[2] = 59u;
    btemic_put_le16(out + 3,  (be_u16)(acl_handle & 0x0FFFu));
    btemic_put_le32(out + 5,  8000u);
    btemic_put_le32(out + 9,  8000u);
    out[13] = is_msbc ? 0x03u : 0x02u;
    out[18] = is_msbc ? 0x03u : 0x02u;
    btemic_put_le16(out + 23, 60u);
    btemic_put_le16(out + 25, 60u);
    btemic_put_le32(out + 27, 8000u);
    btemic_put_le32(out + 31, 8000u);
    out[35] = is_msbc ? 0x03u : 0x02u;
    out[40] = is_msbc ? 0x03u : 0x02u;
    btemic_put_le16(out + 45, 8u);
    btemic_put_le16(out + 47, 8u);
    out[53] = 0x00u; /* Input_Data_Path  = HCI */
    out[54] = 0x00u; /* Output_Data_Path = HCI */
    btemic_put_le16(out + 57, is_msbc ? 13u : 10u);
    btemic_put_le16(out + 59, is_msbc ? 0x0380u : 0x038Fu);
    out[61] = is_msbc ? 2u : 1u;
    return 62u;
}

static inline be_u16 btemic_build_hci_043e_tpl(be_u8 out[72], int is_msbc) {
    be_u8 tmp[64];
    (void)btemic_build_hci_043d(tmp, 0u, is_msbc);
    for (be_u32 i = 0u; i < 72u; ++i) out[i] = 0u;
    out[0] = 0x3Eu; out[1] = 0x04u; out[2] = 63u;
    for (be_u32 i = 0u; i < 57u; ++i) out[9u + i] = tmp[5u + i];
    return 66u;
}

static inline int btemic_bd_nonzero(const be_u8 bd[6]) {
    if (!bd) return 0;
    return (bd[0] | bd[1] | bd[2] | bd[3] | bd[4] | bd[5]) != 0u;
}

static inline int btemic_cod_is_earbud_hfp(const be_u8 cod[3], be_u32 services) {
    if ((services & BTEMIC_BSA_SVC_HFP_HSP) != 0u) return 1;
    if (!cod) return 0;
    be_u32 major = (be_u32)(cod[1] & 0x1Fu);
    if (major != 0x04u) return 0;
    be_u32 minor = (be_u32)((cod[2] >> 2) & 0x3Fu);
    if (minor == 1u || minor == 2u || minor == 6u || minor == 7u) return 1;
    return ((cod[0] & 0x20u) != 0u && minor <= 10u) ? 1 : 0;
}

static inline int btemic_bac_supports_msbc(const char *s) {
    if (!s) return 0;
    be_u32 cur = 0u;
    int in_num = 0;
    for (be_u32 i = 0u; i < 64u && s[i] != '\0'; ++i) {
        char c = s[i];
        if (c >= '0' && c <= '9') {
            cur = cur * 10u + (be_u32)(c - '0');
            in_num = 1;
        } else {
            if (in_num && cur == 2u) return 1;
            cur = 0u;
            in_num = 0;
        }
    }
    return (in_num && cur == 2u) ? 1 : 0;
}

/* =========================================================================
 * 7. Pure-Integer mSBC (16 kHz) + CVSD (8 kHz) + 3x/6x 48 kHz Upsampler ABI
 * ========================================================================= */
#define BTEMIC_MSBC_FRAME_BYTES    57u
#define BTEMIC_ESCO_PKT_BYTES      60u
#define BTEMIC_MSBC_PCM_SAMPLES    120u
#define BTEMIC_CVSD_PCM_SAMPLES    60u
#define BTEMIC_OUT_48K_FRAMES      360u

struct btemic_msbc_dec {
    be_i32 synth_v[160];
    be_u8  reasm[128];
    be_u32 reasm_len;
    be_u8  expect_h2_seq;
    be_u8  h2_synced;
    be_i16 last_sample;
    be_u32 frames_ok;
    be_u32 frames_bad_crc;
    be_u32 frames_plc;
};

struct btemic_msbc_enc {
    be_i32 anal_x[80];
};

struct btemic_cvsd_state {
    be_i32 accum;
    be_i32 delta;
    be_u32 run_reg;
    be_i32 dec_hist[8];
    be_i16 last_sample;
    be_u32 pkts_ok;
    be_u32 pkts_plc;
};

struct btemic_upsampler {
    be_i16 hist[8];
    be_u32 mode; /* 3 = 16->48 kHz, 6 = 8->48 kHz */
};

void   btemic_msbc_dec_init(struct btemic_msbc_dec *dec);
void   btemic_msbc_enc_init(struct btemic_msbc_enc *enc);
be_u8  btemic_msbc_crc8(const be_u8 frame57[57]);
void   btemic_msbc_calc_bits(const be_u8 sf[8], be_u8 bits_out[8]);
void   btemic_msbc_fill_silence_60(be_u8 pkt60[60], be_u8 h2_seq_0_3);
int    btemic_msbc_decode_frame(struct btemic_msbc_dec *dec, const be_u8 frame57[57], be_i16 out120[120]);
void   btemic_msbc_encode_frame(struct btemic_msbc_enc *enc, const be_i16 in120[120], be_u8 out57[57]);
int    btemic_msbc_decode_esco_pkt(struct btemic_msbc_dec *dec, const be_u8 *pkt, be_u32 len,
                                   be_u32 pkt_status_flag, be_i16 out120[120]);

void   btemic_cvsd_init(struct btemic_cvsd_state *st);
void   btemic_cvsd_encode_60(struct btemic_cvsd_state *st, const be_i16 in60[60], be_u8 out60[60]);
void   btemic_cvsd_decode_60(struct btemic_cvsd_state *st, const be_u8 in60[60],
                             be_u32 pkt_status_flag, be_i16 out60[60]);

void   btemic_upsampler_init(struct btemic_upsampler *up, be_u32 factor_3_or_6);
be_u32 btemic_upsample_to_48k_stereo(struct btemic_upsampler *up, const be_i16 *in_mono,
                                     be_u32 n_in, be_i16 *out_lr);
#define BTEMIC_METER_HEADROOM_6DB  90u /* Exact -6 dBFS mark on -60..0 dBFS meter bar */

static inline be_u32 btemic_dbfs_to_meter(be_u32 dbfs_abs) {
    if (dbfs_abs >= 60u) return 0u;
    return ((60u - dbfs_abs) * 100u) / 60u;
}

be_u32 btemic_pcm_peak_dbfs_abs(const be_i16 *lr, be_u32 nframes);

#endif /* WAVE36_BT_EARBUD_MIC_CORE_H */
