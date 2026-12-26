/*
 * test_bt_earbud_mic_v1.c — Host x86_64 & WSL2 QEMU AArch64 Unit Tests for Wave 36
 *                           (`bt_earbud_mic_c2_v1`, Approach B Direct BT Earbuds Mic)
 *
 * Compiles with `-O2 -Wall -Wextra -Werror -std=gnu11` on both x86_64 host and
 * `aarch64-linux-musl -mcpu=cortex_a53 -static` under WSL2 QEMU!
 *
 * On AArch64 (`__aarch64__`), maps the REAL assembled `bt_earbud_mic_bsa_cave.S` machine code
 * into an executable RWX page and directly executes `btemic_cave_sco_rx`, `btemic_cave_evt_tap`,
 * and `btemic_cave_doorbell` on Cortex-A53 under QEMU!
 */
#ifndef HOST_TEST
#define HOST_TEST 1
#endif

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__aarch64__) && defined(__linux__)
#include <sys/mman.h>
#include "bt_earbud_mic_cave_test.h"
#endif

struct natv_bus;
extern volatile struct natv_bus g_mock_natv;
#define NATV_HOST_BUS_PTR (&g_mock_natv)

#include "../src/bt_earbud_mic_block.c"

volatile struct natv_bus g_mock_natv;

static int check_pure_ascii_v(const volatile char *s, size_t max_len) {
    size_t i = 0;
    while (i < max_len && s[i] != '\0') {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20u || c > 0x7Eu) return 0;
        i++;
    }
    return i < max_len;
}

static const volatile struct natv_pill *find_natv_pill(natv_u32 src_id) {
    for (natv_u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (g_mock_natv.pills[i].seq != 0u && g_mock_natv.pills[i].src_id == src_id) {
            return &g_mock_natv.pills[i];
        }
    }
    return NULL;
}

static int g_pass = 0;
static int g_fail = 0;

#define CHK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [line %d]: %s\n", __LINE__, (msg)); } \
} while (0)

/* ---- Mock BSA + BTAB + bsa_server SHM Harness ---- */
struct mock_env {
    int  mgt_open_rc;
    int  mgt_open_calls;
    int  mgt_close_calls;
    int  tm_hci_calls;
    int  tm_vsc_calls;
    int  ag_enable_calls;
    int  ag_disable_calls;
    int  ag_reg_calls;
    int  ag_dereg_calls;
    int  ag_open_calls;
    int  ag_close_calls;
    int  ag_result_calls;
    int  disc_start_calls;
    int  sec_bond_calls;

    int  probe_fail_fc1c;
    int  probe_has_043d;
    int  peer_supports_wbs;
    int  hook_install_calls;
    int  hook_remove_calls;
    int  hook_installed_before_ag_reg;
    int  doorbell_vsc_calls;
    int  doorbell_hci_calls;
    int  doorbell_hdl_calls;
    u16  last_hci_opcode;
    u8   last_vsc_byte0;
    u8   last_ag_reg_sco_route;
    u16  last_ag_reg_features;
    char last_unat_str[64];
    u8   last_unat_ok;

    btemic_ag_cback_t   ag_cb;
    btemic_disc_cback_t disc_cb;

    struct btab_mailbox  btab_mb;
    u8                   btab_ring[BTAB_RING_BYTES];
    struct btemic_sco_shm shm;

    u32  toast_cnt;
    char toasts[16][48];
    int  stop_after_slots;
    int  stop_after_sleeps;
    int  sleep_calls;
    void (*on_sleep)(int sleep_num);
};

static struct mock_env M;

static u64  be_read_cntvct(void) { return 12345678ULL; }
static __attribute__((unused)) u64  be_read_cntfrq(void) { return 24000000ULL; }
static void be_sleep_ms(u32 ms) {
    (void)ms;
    M.sleep_calls++;
    if (M.on_sleep) {
        M.on_sleep(M.sleep_calls);
    }
    if (M.stop_after_slots > 0 && g_host_d && (int)g_host_d->slots_pushed >= M.stop_after_slots) {
        __atomic_store_n(&g_host_d->shutdown, 1u, __ATOMIC_RELEASE);
    }
    if (M.stop_after_sleeps > 0 && g_host_d && M.sleep_calls >= M.stop_after_sleeps) {
        __atomic_store_n(&g_host_d->shutdown, 1u, __ATOMIC_RELEASE);
    }
}

static void be_post_toast(volatile struct btemic_data *d, u32 prio, u32 accent, const char *msg) {
    (void)prio; (void)accent;
    if (d) d->toasts_posted++;
    if (M.toast_cnt < 16u && msg) {
        be_copy_str(M.toasts[M.toast_cnt], 48u, msg);
        M.toast_cnt++;
    }
}

static int mock_has_toast(const char *exact) {
    for (u32 i = 0u; i < M.toast_cnt; ++i) {
        if (strcmp(M.toasts[i], exact) == 0) return 1;
    }
    return 0;
}

static int mock_mgt_open_init(btemic_bsa_mgt_open_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_mgt_open(btemic_bsa_mgt_open_t *p) {
    M.mgt_open_calls++;
    CHK(strcmp(p->uipc_path, "/tmp_bt/") == 0, "mgt uipc_path == /tmp_bt/");
    return M.mgt_open_rc;
}
static int mock_mgt_close_init(btemic_bsa_mgt_close_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_mgt_close(btemic_bsa_mgt_close_t *p) { (void)p; M.mgt_close_calls++; return 0; }

static int mock_tm_hci_init(btemic_bsa_tm_hci_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_tm_hci_cmd(btemic_bsa_tm_hci_t *p) {
    M.tm_hci_calls++;
    CHK(p->no_opcode_swap == 1u, "BSA_TmHciCmd MUST set no_opcode_swap=1!");
    p->status = 0u;
    if (p->opcode == 0x1002u) {
        p->length = 64u;
        memset(p->data, 0, 64u);
        p->data[9]  = 0x08u; /* BT Core Sec 6.27 Octet  9 bit 3: 0x0C26 Write_Voice_Setting */
        p->data[10] = 0x10u; /* BT Core Sec 6.27 Octet 10 bit 4: 0x0C2F Write_Sync_Flow_Ctrl */
        p->data[16] = 0x18u; /* BT Core Sec 6.27 Octet 16 bits 3..4: 0x0428 | 0x0429 */
        p->data[20] = 0x10u; /* BT Core Sec 6.27 Octet 20 bit 4: Read_Enc_Key_Size */
        p->data[29] = M.probe_has_043d ? 0x18u : 0x00u; /* Octet 29 bits 3..4: 0x043D | 0x043E */
    } else if (p->opcode == 0x1005u) {
        p->length = 7u;
        p->data[0] = 0xFDu; p->data[1] = 0x03u; /* ACL len = 1021 */
        p->data[2] = 60u;                       /* SCO pkt len = 60 */
        p->data[3] = 8u;    p->data[4] = 0u;    /* ACL num = 8 */
        p->data[5] = 8u;    p->data[6] = 0u;    /* SCO num = 8 */
    }
    return 0;
}

static int mock_tm_vsc_init(btemic_bsa_tm_vsc_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_tm_vsc(btemic_bsa_tm_vsc_t *p) {
    M.tm_vsc_calls++;
    M.last_vsc_byte0 = p->data[0];
    p->length = 1u;
    if (M.probe_fail_fc1c && M.last_vsc_byte0 == 0x01u) {
        /* Exact Ver. 2.01 bsa_sv_tm_vsc_cback @ 0x4d59b4 + BSA_TmVsc @ 0x13ed0 behavior:
         * returns 0x044D while placing the real BCM4339 HCI error byte in data[0]! */
        p->status  = 0x044Du;
        p->data[0] = 0x12u;
        return 0x044D;
    }
    p->status  = 0u;
    p->data[0] = 0x00u;
    return 0;
}

static int mock_tm_get_hdl_init(btemic_bsa_tm_get_handle_t *p) {
    memset(p, 0, sizeof(*p)); p->transport = 1u; return 0;
}
static int mock_tm_get_hdl(btemic_bsa_tm_get_handle_t *p) {
    p->status = 0u; p->handle = 0x000Cu; return 0;
}

static int mock_ag_enable_init(btemic_bsa_ag_enable_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_ag_enable(btemic_bsa_ag_enable_t *p) {
    M.ag_enable_calls++;
    M.ag_cb = p->p_cback;
    return 0;
}
static int mock_ag_disable_init(btemic_bsa_ag_disable_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_ag_disable(btemic_bsa_ag_disable_t *p) { (void)p; M.ag_disable_calls++; return 0; }
static int mock_ag_reg_init(btemic_bsa_ag_register_t *p) {
    memset(p, 0, sizeof(*p)); p->services = 0x60u; p->sco_route = 1u; return 0;
}
static int mock_ag_reg(btemic_bsa_ag_register_t *p) {
    M.ag_reg_calls++;
    M.hook_installed_before_ag_reg = (M.hook_install_calls > M.hook_remove_calls) ? 1 : 0;
    M.last_ag_reg_sco_route = p->sco_route;
    M.last_ag_reg_features  = p->features;
    if (p->sco_route != 0u) return 0xD2; /* Reproduces Ver. 2.01 bsa_sco_set_route trap! */
    p->hndl = 1u;
    return 0;
}
static int mock_ag_dereg_init(btemic_bsa_ag_deregister_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_ag_dereg(btemic_bsa_ag_deregister_t *p) { (void)p; M.ag_dereg_calls++; return 0; }
static int mock_ag_open_init(btemic_bsa_ag_open_t *p) { memset(p, 0, sizeof(*p)); p->services = 0x60u; return 0; }
static int mock_ag_open(btemic_bsa_ag_open_t *p) {
    M.ag_open_calls++;
    if (M.ag_cb) {
        btemic_bsa_ag_open_msg_t om; memset(&om, 0, sizeof(om));
        om.hndl = p->hndl; memcpy(om.bd_addr, p->bd_addr, 6u);
        M.ag_cb(BTEMIC_AG_OPEN_EVT, &om);

        btemic_bsa_ag_conn_msg_t cm; memset(&cm, 0, sizeof(cm));
        cm.hndl = p->hndl; memcpy(cm.bd_addr, p->bd_addr, 6u);
        M.ag_cb(BTEMIC_AG_CONN_EVT, &cm);

        if (M.peer_supports_wbs) {
            btemic_bsa_ag_val_msg_t bac; memset(&bac, 0, sizeof(bac));
            bac.hndl = p->hndl;
            strcpy(bac.str, "1,2");
            M.ag_cb(BTEMIC_AG_AT_BAC_EVT, &bac);
        }
    }
    return 0;
}
static int mock_ag_close_init(btemic_bsa_ag_close_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_ag_close(btemic_bsa_ag_close_t *p) { (void)p; M.ag_close_calls++; return 0; }
static int mock_ag_result_init(btemic_bsa_ag_result_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_ag_result(btemic_bsa_ag_result_t *p) {
    M.ag_result_calls++;
    be_copy_str(M.last_unat_str, sizeof(M.last_unat_str), p->str);
    M.last_unat_ok = p->ok_flag;
    if (strcmp(p->str, "+BCS: 2") == 0 && M.ag_cb) {
        btemic_bsa_ag_val_msg_t bcs; memset(&bcs, 0, sizeof(bcs));
        bcs.hndl = p->hndl; bcs.num = 2u;
        M.ag_cb(BTEMIC_AG_AT_BCS_EVT, &bcs);
    }
    return 0;
}

static int mock_disc_start_init(btemic_bsa_disc_start_t *p) { memset(p, 0, sizeof(*p)); p->device_type = 1u; return 0; }
static int mock_disc_start(btemic_bsa_disc_start_t *p) {
    M.disc_start_calls++;
    M.disc_cb = p->p_cback;
    if (M.disc_cb) {
        /* Phone must be rejected */
        btemic_bsa_disc_new_msg_t ph; memset(&ph, 0, sizeof(ph));
        const u8 b1[6] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66 };
        memcpy(ph.bd_addr, b1, 6u); ph.class_of_device[1] = 0x02u; ph.rssi = -30;
        strcpy(ph.name, "Phone");
        M.disc_cb(BTEMIC_DISC_NEW_EVT, &ph);

        /* Earbuds must be selected */
        btemic_bsa_disc_new_msg_t eb; memset(&eb, 0, sizeof(eb));
        const u8 b2[6] = { 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01 };
        memcpy(eb.bd_addr, b2, 6u);
        eb.class_of_device[0] = 0x24u; eb.class_of_device[1] = 0x04u; eb.class_of_device[2] = 0x04u;
        eb.services = BTEMIC_BSA_SVC_HFP_HSP; eb.rssi = -48;
        strcpy(eb.name, "WF-1000XM5");
        M.disc_cb(BTEMIC_DISC_NEW_EVT, &eb);

        M.disc_cb(BTEMIC_DISC_CMPL_EVT, NULL);
    }
    return 0;
}
static int mock_disc_abort_init(btemic_bsa_disc_abort_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_disc_abort(btemic_bsa_disc_abort_t *p) { (void)p; return 0; }
static int mock_sec_bond_init(btemic_bsa_sec_bond_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_sec_bond(btemic_bsa_sec_bond_t *p) { (void)p; M.sec_bond_calls++; return 0; }

static int be_host_resolve_bsa(struct btemic_bsa_api *api) {
    memset(api, 0, sizeof(*api));
    api->mgt_open_init   = mock_mgt_open_init;   api->mgt_open        = mock_mgt_open;
    api->mgt_close_init  = mock_mgt_close_init;  api->mgt_close       = mock_mgt_close;
    api->tm_vsc_init     = mock_tm_vsc_init;     api->tm_vsc          = mock_tm_vsc;
    api->tm_hci_init     = mock_tm_hci_init;     api->tm_hci_cmd      = mock_tm_hci_cmd;
    api->tm_get_hdl_init = mock_tm_get_hdl_init; api->tm_get_hdl      = mock_tm_get_hdl;
    api->ag_enable_init  = mock_ag_enable_init;  api->ag_enable       = mock_ag_enable;
    api->ag_disable_init = mock_ag_disable_init; api->ag_disable      = mock_ag_disable;
    api->ag_reg_init     = mock_ag_reg_init;     api->ag_reg          = mock_ag_reg;
    api->ag_dereg_init   = mock_ag_dereg_init;   api->ag_dereg        = mock_ag_dereg;
    api->ag_open_init    = mock_ag_open_init;    api->ag_open         = mock_ag_open;
    api->ag_close_init   = mock_ag_close_init;   api->ag_close        = mock_ag_close;
    api->ag_result_init  = mock_ag_result_init;  api->ag_result       = mock_ag_result;
    api->disc_start_init = mock_disc_start_init; api->disc_start      = mock_disc_start;
    api->disc_abort_init = mock_disc_abort_init; api->disc_abort      = mock_disc_abort;
    api->sec_bond_init   = mock_sec_bond_init;   api->sec_bond        = mock_sec_bond;
    return 1;
}

static int be_host_acquire_avcam(struct btemic_io *io) {
    memset(&M.btab_mb, 0, sizeof(M.btab_mb));
    memset(M.btab_ring, 0, sizeof(M.btab_ring));
    M.btab_mb.magic   = BTAB_MAGIC;
    M.btab_mb.version = BTAB_VERSION;
    io->mbox     = &M.btab_mb;
    io->ring_va  = M.btab_ring;
    io->avcam_wp = 0u;
    return 1;
}

static void be_host_release_avcam(struct btemic_io *io) {
    if (io->mbox) io->mbox->bt_enable = 0u;
    io->mbox = NULL; io->ring_va = NULL;
}

static int be_host_install_bsa_hook(struct btemic_io *io, struct btemic_scratch *sc) {
    (void)sc;
    M.hook_install_calls++;
    memset(&M.shm, 0, sizeof(M.shm));
    M.shm.magic             = BTEMIC_SHM_MAGIC;
    M.shm.version           = BTEMIC_SHM_VERSION;
    M.shm.active            = 1u;
    M.shm.active_sco_handle = 0x0042u;
    M.shm.doorbell_ticks    = 1u;
    io->shm        = &M.shm;
    io->bsa_hooked = 1;
    return 1;
}

static void be_host_remove_bsa_hook(struct btemic_io *io, struct btemic_scratch *sc) {
    (void)sc;
    if (io->bsa_hooked) { M.hook_remove_calls++; io->bsa_hooked = 0; }
    io->shm = NULL;
}

static void be_host_pump_doorbell(struct btemic_sco_shm *shm) {
    if (!shm || shm->cmd_seq == shm->cmd_ack) return;
    if (shm->cmd_op == BTEMIC_CMD_VSC) {
        M.doorbell_vsc_calls++;
        shm->cmd_result = 0u;
    } else if (shm->cmd_op == BTEMIC_CMD_RAW_HCI) {
        M.doorbell_hci_calls++;
        M.last_hci_opcode = btemic_get_le16(shm->cmd_payload);
        shm->cmd_result = 1u;
    } else if (shm->cmd_op == BTEMIC_CMD_GET_ACL_HANDLE) {
        M.doorbell_hdl_calls++;
        shm->cmd_result = 0x000Cu;
    }
    shm->cmd_ack = shm->cmd_seq;
}

/* =========================================================================
 * DSP & Codec Verification (mSBC 16 kHz + CVSD 8 kHz + 3x/6x 48 kHz SNR!)
 * ========================================================================= */
static double compute_best_snr_db(const i16 *ref, const i16 *got, u32 start, u32 end, int min_d, int max_d) {
    double best = -99.0;
    for (int d = min_d; d <= max_d; ++d) {
        double sig = 0.0, err = 0.0;
        for (u32 n = start; n < end; ++n) {
            double r = (double)ref[(int)n - d];
            double e = (double)got[n] - r;
            sig += r * r;
            err += e * e;
        }
        double snr = 10.0 * log10(sig / (err + 1e-9));
        if (snr > best) best = snr;
    }
    return best;
}

static void test_msbc_and_cvsd_dsp(void) {
    /* 1. Bit-exact Bluetooth SIG HFP 1.6 silent mSBC frame, CRC-8, AND encoder match */
    u8 sil60[60];
    btemic_msbc_fill_silence_60(sil60, 0u);
    CHK(sil60[0] == 0x01u && sil60[1] == 0x08u && sil60[2] == 0xADu && sil60[5] == 0xC5u,
        "H2 + official silent mSBC header & CRC-8 == 0xC5");
    CHK(btemic_msbc_crc8(sil60 + 2) == 0xC5u, "mSBC CRC-8 matches 0xC5");
    {
        struct btemic_msbc_enc zenc;
        i16 zeros[120];
        u8 enc57[57];
        memset(zeros, 0, sizeof(zeros));
        btemic_msbc_enc_init(&zenc);
        btemic_msbc_encode_frame(&zenc, zeros, enc57);
        CHK(memcmp(enc57, sil60 + 2, 57) == 0, "mSBC encoder produces bit-exact BT SIG HFP 1.6 silent frame (57/57 B)");
    }

    /* 2. Full 16 kHz 1 kHz sine -> mSBC encode -> 60 B H2 packet -> decode -> 3x 48 kHz SNR! */
    struct btemic_msbc_enc enc;
    struct btemic_msbc_dec dec;
    struct btemic_upsampler up3;
    btemic_msbc_enc_init(&enc);
    btemic_msbc_dec_init(&dec);
    btemic_upsampler_init(&up3, 3u);

    enum { NF = 10, N16 = NF * 120, N48 = N16 * 3 };
    static i16 ref16[N16], dec16[N16], ref48[N48], dec48_lr[N48 * 2], dec48_l[N48];
    for (u32 i = 0u; i < N16; ++i) {
        ref16[i] = (i16)(12000.0 * sin(2.0 * 3.14159265358979 * 1000.0 * (double)i / 16000.0));
    }
    for (u32 i = 0u; i < N48; ++i) {
        ref48[i] = (i16)(12000.0 * sin(2.0 * 3.14159265358979 * 1000.0 * (double)i / 48000.0));
    }
    for (u32 f = 0u; f < NF; ++f) {
        u8 pkt[60];
        btemic_msbc_fill_silence_60(pkt, (u8)(f & 3u));
        btemic_msbc_encode_frame(&enc, ref16 + f * 120u, pkt + 2);
        /* Test both aligned 60 B (even frames) and segmented 30+30 B (odd frames)! */
        int ok = 0;
        if ((f & 1u) == 0u) {
            ok = btemic_msbc_decode_esco_pkt(&dec, pkt, 60u, 0u, dec16 + f * 120u);
        } else {
            CHK(btemic_msbc_decode_esco_pkt(&dec, pkt, 30u, 0u, dec16 + f * 120u) == 0, "segmented half-1 waits");
            ok = btemic_msbc_decode_esco_pkt(&dec, pkt + 30, 30u, 0u, dec16 + f * 120u);
        }
        CHK(ok == 1, "mSBC H2 eSCO decode succeeded");
        u32 n48 = btemic_upsample_to_48k_stereo(&up3, dec16 + f * 120u, 120u, dec48_lr + f * 360u * 2u);
        CHK(n48 == 360u, "3x upsampler produced 360 stereo frames");
    }
    for (u32 i = 0u; i < N48; ++i) {
        CHK(dec48_lr[2u * i] == dec48_lr[2u * i + 1u], "dual-mono L==R");
        dec48_l[i] = dec48_lr[2u * i];
    }
    double snr16 = compute_best_snr_db(ref16, dec16, 240u, N16 - 40u, 60, 85);
    double snr48 = compute_best_snr_db(ref48, dec48_l, 720u, N48 - 120u, 180, 260);
    CHK(snr16 > 50.0, "16 kHz mSBC codec round-trip SNR > 50 dB");
    CHK(snr48 > 50.0, "16->48 kHz 3x polyphase upsampler SNR > 50 dB");

    /* Corrupt CRC triggers PLC without crashing */
    u8 bad_pkt[60];
    btemic_msbc_fill_silence_60(bad_pkt, 0u);
    bad_pkt[5] ^= 0xFFu;
    i16 plc_out[120];
    CHK(btemic_msbc_decode_esco_pkt(&dec, bad_pkt, 60u, 0u, plc_out) == 0, "bad CRC rejected");
    CHK(dec.frames_bad_crc == 1u && dec.frames_plc == 1u, "CRC error counted & PLC invoked");

    /* 3. Full 8 kHz 1 kHz sine -> CVSD 3-bit syllabic companding -> decode -> 6x 48 kHz SNR! */
    struct btemic_cvsd_state ce, cd;
    struct btemic_upsampler up6;
    btemic_cvsd_init(&ce);
    btemic_cvsd_init(&cd);
    btemic_upsampler_init(&up6, 6u);

    enum { N8 = NF * 60 };
    static i16 ref8[N8], dec8[N8], cv48_lr[N48 * 2], cv48_l[N48];
    for (u32 i = 0u; i < N8; ++i) {
        ref8[i] = (i16)(12000.0 * sin(2.0 * 3.14159265358979 * 1000.0 * (double)i / 8000.0));
    }
    for (u32 f = 0u; f < NF; ++f) {
        u8 pkt60[60];
        btemic_cvsd_encode_60(&ce, ref8 + f * 60u, pkt60);
        btemic_cvsd_decode_60(&cd, pkt60, 0u, dec8 + f * 60u);
        u32 n48 = btemic_upsample_to_48k_stereo(&up6, dec8 + f * 60u, 60u, cv48_lr + f * 360u * 2u);
        CHK(n48 == 360u, "6x upsampler produced 360 stereo frames");
    }
    for (u32 i = 0u; i < N48; ++i) cv48_l[i] = cv48_lr[2u * i];
    double snr8 = compute_best_snr_db(ref8, dec8, 120u, N8 - 20u, -6, 12);
    double snr8_48 = compute_best_snr_db(ref48, cv48_l, 720u, N48 - 120u, -30, 80);
    CHK(snr8 > 18.0, "8 kHz CVSD round-trip SNR > 18 dB");
    CHK(snr8_48 > 18.0, "8->48 kHz 6x polyphase upsampler SNR > 18 dB");
}

/* =========================================================================
 * Menu, Phase-0 Probe, Pair/HFP 1.6, Live SHM->BTAB & Self-Test Verification
 * ========================================================================= */
static void test_worker_and_menu(void) {
    struct btemic_data d;
    memset(&d, 0, sizeof(d));
    memset(&M, 0, sizeof(M));
    g_host_d = &d;

    CHK(btemic_avail() == 0u && btemic_cond() == 1u, "Sony ABI avail==0, cond==1");
    CHK(btemic_get() == 0u, "initial get()==0");

    /* Row 1: Phase-0 Silicon Probe (PASS with 0x043D!) */
    M.mgt_open_rc = BTEMIC_BSA_ALREADY_CONNECTED;
    M.probe_has_043d = 1;
    CHK(btemic_set(BTEMIC_MODE_PROBE) == 1u && btemic_get() == BTEMIC_MODE_PROBE, "stage Row 1");
    CHK(btemic_commit(BTEMIC_ALIASES[1]) == 1u, "commit Row 1 Probe");
    (void)btemic_worker_main(NULL);
    CHK((d.probe_flags & (BTEMIC_PROBE_F_1002_OK | BTEMIC_PROBE_F_0428 | BTEMIC_PROBE_F_043D |
                          BTEMIC_PROBE_F_1005_OK | BTEMIC_PROBE_F_FC1C_OK)) ==
        (BTEMIC_PROBE_F_1002_OK | BTEMIC_PROBE_F_0428 | BTEMIC_PROBE_F_043D |
         BTEMIC_PROBE_F_1005_OK | BTEMIC_PROBE_F_FC1C_OK), "Probe flags all set");
    CHK(M.tm_vsc_calls == 2 && M.last_vsc_byte0 == 0x00u, "Probe tested 0xFC1C=1 and restored 0xFC1C=0!");
    CHK(mock_has_toast("BT SCO PROBE \xc2\xb7 PASS (043D)"), "Probe PASS toast emitted");
    CHK(M.mgt_close_calls == 0, "ALREADY_CONNECTED MGT never closed");
    CHK(d.mmap_live == 0u && d.bsa_hooked == 0u && M.hook_install_calls == 0,
        "Row 1 Probe strictly left ZERO bsa_server hooks & mmap_live==0");

    /* Row 1: Probe failure hex status toast check (real Ver. 2.01 0x044D + data[0]=0x12) */
    M.probe_fail_fc1c = 1;
    M.toast_cnt = 0u;
    CHK(btemic_commit(BTEMIC_ALIASES[1]) == 1u, "commit Row 1 Probe fail case");
    (void)btemic_worker_main(NULL);
    CHK(d.err == BTEMIC_ERR_PROBE_FC1C && d.probe_fc1c_st == 0x12u, "FC1C 0x044D unmasked real HCI 0x12");
    CHK(mock_has_toast("BT SCO PROBE \xc2\xb7 FC1C 0x12"), "Probe exact real HCI hex status toast emitted");
    CHK(M.hook_install_calls == 0, "Failed Row 1 Probe installed ZERO hooks");
    M.probe_fail_fc1c = 0;

    /* Row 3: Live Mic (16 kHz mSBC) end-to-end SHM -> decode -> 3x upsample -> BTAB 0x46BF00! */
    M.peer_supports_wbs = 1;
    M.toast_cnt = 0u;
    M.stop_after_slots = 1;
    d.slots_pushed = 0u;
    d.sco_pkts_rx  = 0u;
    CHK(btemic_commit(BTEMIC_ALIASES[3]) == 1u, "commit Row 3 Live mSBC");

    /* Pre-populate 6 real mSBC packets in simulated /tmp_bt/sco_rx.shm once hook installs! */
    struct btemic_msbc_enc enc;
    btemic_msbc_enc_init(&enc);
    u8 pre_pkts[6][60];
    for (u32 f = 0u; f < 6u; ++f) {
        i16 s120[120];
        for (u32 i = 0u; i < 120u; ++i) s120[i] = (i16)(10000.0 * sin(2.0 * 3.14159265 * 1000.0 * (f * 120u + i) / 16000.0));
        btemic_msbc_fill_silence_60(pre_pkts[f], (u8)(f & 3u));
        btemic_msbc_encode_frame(&enc, s120, pre_pkts[f] + 2);
    }
    /* Inject into M.shm right after install by testing be_start_esco_stream + drain */
    {
        struct btemic_bsa_api api;
        struct btemic_io io;
        struct btemic_scratch sc;
        be_zero(&io, sizeof(io)); be_zero(&sc, sizeof(sc));
        be_host_resolve_bsa(&api);
        d.shutdown = 0u; d.probe_flags = 0u; /* Even WITHOUT prior Probe, Row 3 MUST use 0x043D! */
        CHK(be_start_esco_stream(&api, &io, &sc, &d, 1) == 1, "start mSBC eSCO stream without prior probe");
        CHK(M.hook_installed_before_ag_reg == 1, "Hook 3 (0x004908F4 HFP 1.6 SDP) installed BEFORE BSA_AgRegister!");
        CHK(M.last_ag_reg_sco_route == 0u, "BSA_AgRegister bypassed 0xD2 with sco_route==0");
        CHK(M.last_hci_opcode == 0x043Du, "Enhanced Setup Sync Conn 0x043D fired via doorbell");
        CHK(M.doorbell_vsc_calls >= 1 && M.doorbell_hdl_calls >= 1, "Doorbell VSC + ACL handle fired");

        for (u32 f = 0u; f < 6u; ++f) {
            struct btemic_sco_slot *sl = &io.shm->ring[f];
            sl->handle_flags = 0x0042u;
            sl->data_len = 60u;
            memcpy(sl->payload, pre_pkts[f], 60u);
        }
        io.shm->rx_wp = 6u;

        /* Drain 6 packets (6 * 360 = 2,160 stereo frames >= 1,536 BTAB slot -> 1 full BTAB slot!) */
        for (u32 f = 0u; f < 6u; ++f) {
            const struct btemic_sco_slot *sl = &io.shm->ring[f];
            CHK(btemic_msbc_decode_esco_pkt(&sc.msbc_dec, sl->payload, sl->data_len, 0u, sc.mono_tmp) == 1, "SHM mSBC decode");
            u32 n48 = btemic_upsample_to_48k_stereo(&sc.upsamp, sc.mono_tmp, 120u, sc.stereo_pkt);
            be_push_48k_to_btab(&io, &sc, &d, sc.stereo_pkt, n48);
        }
        CHK(d.slots_pushed == 1u, "BTAB 0x46BF00 received 1 full 0x1800-B 48 kHz slot!");
        CHK(M.btab_mb.bt_enable == 1u && M.btab_mb.bt_wp == BTAB_SLOT_BYTES, "BTAB bt_enable==1 & bt_wp==0x1800");
        CHK(d.peak_dbfs_abs < 24u, "BTAB slot carries live audio energy");

        be_teardown_sco_stream(&io, &sc, &d);
        CHK(M.last_hci_opcode == 0x0406u, "Teardown fired 0x0406 SCO disconnect");
        CHK(M.hook_remove_calls == 1 && d.bsa_hooked == 0u, "bsa_server hook cleanly restored");

        /* Row 4: Live Mic (8 kHz CVSD) universal fallback fires 0x0428 -> 6x upsample -> BTAB 0x46BF00! */
        d.slots_pushed = 0u;
        M.last_hci_opcode = 0u;
        CHK(be_start_esco_stream(&api, &io, &sc, &d, 0) == 1, "start CVSD eSCO stream");
        CHK(M.last_hci_opcode == 0x0428u, "Universal narrowband CVSD fired legacy 0x0428");
        {
            struct btemic_cvsd_state cenc;
            btemic_cvsd_init(&cenc);
            for (u32 f = 0u; f < 6u; ++f) {
                i16 s60[60];
                for (u32 i = 0u; i < 60u; ++i) s60[i] = (i16)(10000.0 * sin(2.0 * 3.14159265 * 1000.0 * (f * 60u + i) / 8000.0));
                u8 cpkt[60];
                btemic_cvsd_encode_60(&cenc, s60, cpkt);
                btemic_cvsd_decode_60(&sc.cvsd_dec, cpkt, 0u, sc.mono_tmp);
                u32 n48 = btemic_upsample_to_48k_stereo(&sc.upsamp, sc.mono_tmp, 60u, sc.stereo_pkt);
                be_push_48k_to_btab(&io, &sc, &d, sc.stereo_pkt, n48);
            }
        }
        CHK(d.slots_pushed == 1u && M.btab_mb.bt_enable == 1u, "Row 4 CVSD pushed full 48 kHz BTAB slot");
        be_teardown_sco_stream(&io, &sc, &d);
        be_host_release_avcam(&io);
        CHK(M.btab_mb.bt_enable == 0u, "BTAB cleanly disarmed on teardown");
        be_teardown_bsa(&api, &d);
    }

    /* Row 2: Pair / Connect Earbuds installs Hook 3 BEFORE BSA_AgRegister, connects ONCE, & restores on exit */
    M.toast_cnt = 0u;
    M.ag_open_calls = 0;
    M.ag_result_calls = 0;
    M.hook_installed_before_ag_reg = 0;
    M.sleep_calls = 0;
    M.stop_after_slots = 0;
    M.stop_after_sleeps = 4;
    CHK(btemic_commit(BTEMIC_ALIASES[2]) == 1u, "commit Row 2 Pair/Connect");
    (void)btemic_worker_main(NULL);
    CHK(M.hook_installed_before_ag_reg == 1, "Row 2 Pair installed Hook 3 (0x004908F4) BEFORE BSA_AgRegister!");
    CHK(M.hook_install_calls == M.hook_remove_calls && d.bsa_hooked == 0u, "Row 2 exit restored bsa_server hook");
    CHK(M.ag_open_calls == 1, "Row 2 Pair called BSA_AgOpen exactly once across 4 idle ticks");
    CHK(M.ag_result_calls == 2, "Row 2 Pair negotiated +BCS: 2 + OK once (0 spam)");
    M.stop_after_sleeps = 0;

    /* Row 5: Loopback Self-Test & L38 Put-Back */
    M.toast_cnt = 0u;
    M.stop_after_slots = 0;
    CHK(btemic_commit(BTEMIC_ALIASES[5]) == 1u, "commit Row 5 Loopback Self-Test");
    (void)btemic_worker_main(NULL);
    CHK(d.selftest_passes == 1u && mock_has_toast("BT MIC TEST \xc2\xb7 PASS"), "Row 5 Self-Test PASS");
    CHK(d.mmap_live == 0u, "mmap_live == 0 after exit");

    btemic_putback();
    CHK(d.ui_mode == BTEMIC_MODE_OFF && d.shutdown == 1u && d.hud.magic == BTEMIC_MAGIC, "L38 putback clean");
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_EARBUD) == NULL, "L38 putback cleared NATV");
}

static u8  g_natv_pre_msbc[6][60];
static int g_natv_be_saw_live = 0;
static int g_natv_be_saw_pill = 0;
static u32 g_natv_be_ml = 0u, g_natv_be_mr = 0u, g_natv_be_aux = 0u;

static void natv_be_on_sleep(int sleep_num) {
    if (sleep_num == 1 && M.shm.active) {
        /* Feed 6 live 16 kHz mSBC eSCO packets into simulated SHM ring */
        for (u32 f = 0u; f < 6u; ++f) {
            struct btemic_sco_slot *sl = &M.shm.ring[f];
            sl->handle_flags = 0x0042u;
            sl->data_len     = 60u;
            memcpy(sl->payload, g_natv_pre_msbc[f], 60u);
        }
        __atomic_store_n(&M.shm.rx_wp, 6u, __ATOMIC_RELEASE);
    } else if (sleep_num == 2) {
        if (g_mock_natv.card.seq > 0u &&
            g_mock_natv.card.src_id == NATV_SRC_BT_EARBUD &&
            g_mock_natv.card.kind == NATV_KIND_STRIP_BOTTOM &&
            g_mock_natv.card.accent == NATV_ACCENT_CYAN &&
            g_mock_natv.card.flags == (NATV_F_DUAL_METERS | NATV_F_DISMISS_MENU) &&
            strstr((const char *)g_mock_natv.card.line1, "BT SCO mSBC 16KHZ") != NULL &&
            strcmp((const char *)g_mock_natv.card.hints, "[MENU] MINIMIZE") == 0 &&
            check_pure_ascii_v(g_mock_natv.card.title, NATV_TITLE_CAP) &&
            check_pure_ascii_v(g_mock_natv.card.line1, NATV_LINE_CAP) &&
            check_pure_ascii_v(g_mock_natv.card.line2, NATV_LINE_CAP) &&
            check_pure_ascii_v(g_mock_natv.card.hints, NATV_HINTS_CAP)) {
            g_natv_be_saw_live = 1;
            g_natv_be_ml  = g_mock_natv.card.meter_l;
            g_natv_be_mr  = g_mock_natv.card.meter_r;
            g_natv_be_aux = g_mock_natv.card.meter_aux;
        }
        (void)natv_clear_card(&g_mock_natv, NATV_SRC_BT_EARBUD);
        (void)natv_push_action(&g_mock_natv, NATV_SRC_BT_EARBUD, NATV_KEY_MENU);
    } else if (sleep_num == 4) {
        const volatile struct natv_pill *p = find_natv_pill(NATV_SRC_BT_EARBUD);
        if (g_mock_natv.card.seq == 0u && p != NULL &&
            p->accent == NATV_ACCENT_CYAN && p->flags == NATV_PF_SHOW_REC &&
            strcmp((const char *)p->text, "BT MIC SCO") == 0 &&
            check_pure_ascii_v(p->text, NATV_PILL_TEXT_CAP)) {
            g_natv_be_saw_pill = 1;
        }
        __atomic_store_n(&g_host_d->shutdown, 1u, __ATOMIC_RELEASE);
    }
}

static void test_natv_card_pill_and_teardown(void) {
    struct btemic_data d;
    memset(&d, 0, sizeof(d));
    memset(&M, 0, sizeof(M));
    memset((void *)&g_mock_natv, 0, sizeof(g_mock_natv));
    g_host_d = &d;

    /* Prepare 6 encoded 1 kHz mSBC frames */
    struct btemic_msbc_enc enc;
    btemic_msbc_enc_init(&enc);
    for (u32 f = 0u; f < 6u; ++f) {
        i16 s120[120];
        for (u32 i = 0u; i < 120u; ++i) {
            s120[i] = (i16)(12000.0 * sin(2.0 * 3.14159265 * 1000.0 * (f * 120u + i) / 16000.0));
        }
        btemic_msbc_fill_silence_60(g_natv_pre_msbc[f], (u8)(f & 3u));
        btemic_msbc_encode_frame(&enc, s120, g_natv_pre_msbc[f] + 2);
    }

    /* 1. Row 3 Live mSBC -> live STRIP_BOTTOM card + meters -> [MENU] minimize to "BT MIC SCO" pill -> exit clear */
    g_natv_be_saw_live = g_natv_be_saw_pill = 0;
    g_natv_be_ml = g_natv_be_mr = g_natv_be_aux = 0u;
    M.mgt_open_rc       = BTEMIC_BSA_ALREADY_CONNECTED;
    M.peer_supports_wbs = 1;
    M.on_sleep          = natv_be_on_sleep;
    M.stop_after_sleeps = 12;
    CHK(btemic_commit(BTEMIC_ALIASES[3]) == 1u, "NATV commit Row 3 Live mSBC");
    CHK(g_mock_natv.card.seq > 0u && g_mock_natv.card.kind == NATV_KIND_STRIP_BOTTOM &&
        strstr((const char *)g_mock_natv.card.line1, "BT SCO mSBC 16KHZ") != NULL,
        "Row 3 commit immediately publishes mSBC 16KHZ strip card");
    (void)btemic_worker_main(NULL);

    CHK(g_natv_be_saw_live == 1, "Worker updated live BT SCO mSBC 16KHZ strip card");
    CHK(g_natv_be_ml > 50u && g_natv_be_ml == g_natv_be_mr && g_natv_be_aux == 90u,
        "Live dual meters (>50) & -6 dB headroom tick (90) verified");
    CHK(g_natv_be_saw_pill == 1, "NATV_KEY_MENU minimized to corner pill 'BT MIC SCO' (NATV_PF_SHOW_REC)");
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_EARBUD) == NULL,
        "Worker exit cleared both card & pill");

    /* 2. Row 4 Live CVSD route/rate/codec line & Row 0 Off / L38 putback clear of BOTH card & pill */
    M.on_sleep = NULL;
    CHK(btemic_commit(BTEMIC_ALIASES[4]) == 1u, "NATV commit Row 4 Live CVSD");
    CHK(g_mock_natv.card.seq > 0u && strstr((const char *)g_mock_natv.card.line1, "CVSD 8KHZ") != NULL &&
        check_pure_ascii_v(g_mock_natv.card.line1, NATV_LINE_CAP),
        "Row 4 publishes CVSD 8KHZ pure ASCII strip card");
    CHK(btemic_commit(BTEMIC_ALIASES[0]) == 1u, "Row 0 Off clears card");
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_EARBUD) == NULL, "Row 0 Off cleared card");

    CHK(btemic_commit(BTEMIC_ALIASES[4]) == 1u, "re-open Row 4 for pill clear test");
    (void)natv_push_action(&g_mock_natv, NATV_SRC_BT_EARBUD, NATV_KEY_MENU);
    be_natv_poll_keys(&d);
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_EARBUD) != NULL, "minimized to BT MIC SCO pill");
    CHK(btemic_commit(BTEMIC_ALIASES[0]) == 1u, "Row 0 Off from pill");
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_EARBUD) == NULL, "Row 0 Off cleared pill");

    /* L38 putback clears active card AND active pill */
    CHK(btemic_commit(BTEMIC_ALIASES[3]) == 1u, "open Row 3 before L38 putback");
    btemic_putback();
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_EARBUD) == NULL, "L38 putback cleared card");

    CHK(btemic_commit(BTEMIC_ALIASES[3]) == 1u, "open Row 3 for L38 pill test");
    (void)natv_push_action(&g_mock_natv, NATV_SRC_BT_EARBUD, NATV_KEY_MENU);
    be_natv_poll_keys(&d);
    CHK(find_natv_pill(NATV_SRC_BT_EARBUD) != NULL, "pill active before L38 putback");
    btemic_putback();
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_EARBUD) == NULL, "L38 putback cleared pill");
}

/* =========================================================================
 * REAL AArch64 QEMU Execution of Assembled `bt_earbud_mic_bsa_cave.S`!
 * ========================================================================= */
#if defined(__aarch64__) && defined(__linux__)
struct mock_bt_hdr {
    u16 event, len, offset, layer_specific;
    u8  data[256];
};

static struct mock_bt_hdr g_pool_bufs[8];
static u32 g_pool_idx = 0u;
static void *g_last_freed = NULL;
static u32 g_free_cnt = 0u;
static void *g_last_tx_sco = NULL;
static u16 g_last_tx_evt = 0u;
static u32 g_tx_sco_cnt = 0u;
static struct mock_bt_hdr *g_last_hci_cmd = NULL;
static u32 g_hci_cmd_cnt = 0u;
static u16 g_last_vsc_op = 0u;
static u8  g_last_vsc_len = 0u;
static u8  g_last_vsc_b0 = 0u;
static u32 g_vsc_cnt = 0u;
static u32 g_get_hdl_cnt = 0u;
static u32 g_gki_wait_cnt = 0u;
static u32 g_gki_wait_last_to = 0u;

static void *cave_mock_getpoolbuf(u8 pool_id) {
    (void)pool_id;
    struct mock_bt_hdr *b = &g_pool_bufs[g_pool_idx++ & 7u];
    /* Pre-poison recycled GKI buffer with 0xAA to prove cave deterministically zeroes BT_HDR[0..7]! */
    memset(b, 0xAA, sizeof(*b));
    return b;
}
static void cave_mock_freebuf(void *p) { g_last_freed = p; g_free_cnt++; }
static u16  cave_mock_gki_wait(u16 flag, u32 timeout) {
    (void)flag; g_gki_wait_cnt++; g_gki_wait_last_to = timeout; return 0x0010u;
}
static void cave_mock_hcisu_send(void *p_buf, u16 evt) {
    g_last_tx_sco = p_buf; g_last_tx_evt = evt; g_tx_sco_cnt++;
}
static void cave_mock_hcif_send(u8 ctrl, void *p_buf) {
    (void)ctrl; g_last_hci_cmd = (struct mock_bt_hdr *)p_buf; g_hci_cmd_cnt++;
}
static u8 cave_mock_btm_vsc(u16 op, u8 len, u8 *pl, void *cb) {
    (void)cb; g_vsc_cnt++; g_last_vsc_op = op; g_last_vsc_len = len;
    if (pl && len > 0u) g_last_vsc_b0 = pl[0];
    return 0u;
}
static u16 cave_mock_btm_get_hdl(const u8 *bd, u8 tr) {
    (void)bd; g_get_hdl_cnt++; return (tr == 1u) ? 0x000Bu : 0xFFFFu;
}

static void invoke_cave_sco_rx(void *fn, void *p_msg) {
    register void *x19 __asm__("x19") = p_msg;
    register void *x16 __asm__("x16") = fn;
    __asm__ volatile("blr %1" : "+r"(x19) : "r"(x16) : "x0","x1","x2","x3","x4","x5","x6","x7","x8","x9","x10","x11","x12","x13","x14","x15","x30","memory","cc");
}

static void test_real_aarch64_cave_exec(void) {
    u8 *mem = (u8 *)mmap(NULL, 4096u, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHK(mem != MAP_FAILED, "mmap RWX page for real AArch64 cave exec");
    if (mem == MAP_FAILED) return;

    memcpy(mem, BTEMIC_CAVE_TEST_BIN, BTEMIC_CAVE_TEST_BYTES);

    static struct btemic_sco_shm shm;
    static u64 shm_slot_va = 0ULL;
    memset(&shm, 0, sizeof(shm));
    shm.magic             = BTEMIC_SHM_MAGIC;
    shm.version           = BTEMIC_SHM_VERSION;
    shm.active            = 1u;
    shm.active_sco_handle = 0xFFFFu;
    shm.tx_keepalive_en   = 1u;
    btemic_msbc_fill_silence_60(shm.tx_silence_payload, 0u);
    (void)btemic_build_hci_043e_tpl(shm.accept_hci_template, 1);
    shm.auto_accept_esco  = 1u;
    shm_slot_va = (u64)(uintptr_t)&shm;

    struct btemic_cave_cfg *cfg = (struct btemic_cave_cfg *)(mem + BTEMIC_CAVE_OFF_CFG);
    cfg->shm_ptr_slot_va   = (u64)(uintptr_t)&shm_slot_va;
    cfg->fn_gki_getpoolbuf = (u64)(uintptr_t)cave_mock_getpoolbuf;
    cfg->fn_gki_freebuf    = (u64)(uintptr_t)cave_mock_freebuf;
    cfg->fn_gki_wait       = (u64)(uintptr_t)cave_mock_gki_wait;
    cfg->fn_bte_hcisu_send = (u64)(uintptr_t)cave_mock_hcisu_send;
    cfg->fn_btu_hcif_send  = (u64)(uintptr_t)cave_mock_hcif_send;
    cfg->fn_btm_vsc        = (u64)(uintptr_t)cave_mock_btm_vsc;
    cfg->fn_btm_get_handle = (u64)(uintptr_t)cave_mock_btm_get_hdl;
    cfg->va_sco_rx_ret     = 0ULL; /* Test mode: ret */
    cfg->va_evt_stock_cont = 0ULL; /* Test mode: return 0xBEEF on passthrough */
    cfg->flags             = 1ULL; /* Test mode: skip Linux openat/mmap/munmap */
    __builtin___clear_cache((char *)mem, (char *)(mem + BTEMIC_CAVE_TEST_BYTES));

    typedef u32 (*evt_fn_t)(u32 evt, void *p_msg);
    typedef u16 (*db_fn_t)(u16 flag, u32 to);
    void    *fn_sco_rx = (void *)(mem + BTEMIC_CAVE_OFF_SCO_RX);
    evt_fn_t fn_evt    = (evt_fn_t)(mem + BTEMIC_CAVE_OFF_EVT_TAP);
    db_fn_t  fn_db     = (db_fn_t)(mem + BTEMIC_CAVE_OFF_DOORBELL);

    /* 1. Test Doorbell: VSC 0xFC1C, RAW_HCI 0x043D, GET_ACL_HANDLE */
    shm.cmd_op = BTEMIC_CMD_VSC; shm.cmd_vsc_opcode = 0xFC1Cu; shm.cmd_len = 5u; shm.cmd_payload[0] = 0x01u;
    shm.cmd_seq = 1u;
    u16 wres = fn_db(0xFFFFu, 0u);
    CHK(wres == 0x0010u && g_gki_wait_last_to == 2u, "cave doorbell polls GKI_wait(to=2) and preserves return");
    CHK(shm.cmd_ack == 1u && g_vsc_cnt == 1u && g_last_vsc_op == 0xFC1Cu && g_last_vsc_b0 == 0x01u,
        "cave doorbell executed BTM_VendorSpecificCommand(0xFC1C, [1])");

    shm.cmd_op = BTEMIC_CMD_GET_ACL_HANDLE; shm.cmd_transport = 1u; shm.cmd_seq = 2u;
    (void)fn_db(0xFFFFu, 0u);
    CHK(shm.cmd_ack == 2u && g_get_hdl_cnt == 1u && shm.cmd_result == 0x000Bu,
        "cave doorbell executed BTM_GetHCIConnHandle -> 0x000B");

    shm.cmd_op = BTEMIC_CMD_RAW_HCI; shm.cmd_len = btemic_build_hci_043d(shm.cmd_payload, 0x000Bu, 1);
    shm.cmd_seq = 3u;
    (void)fn_db(0xFFFFu, 0u);
    CHK(shm.cmd_ack == 3u && g_hci_cmd_cnt == 1u && g_last_hci_cmd->len == 62u &&
        g_last_hci_cmd->event == 0u && g_last_hci_cmd->offset == 0u && g_last_hci_cmd->layer_specific == 0u &&
        g_last_hci_cmd->data[0] == 0x3Du && g_last_hci_cmd->data[1] == 0x04u,
        "cave doorbell zeroed dirty BT_HDR & sent 62 B 0x043D via GKI_getpoolbuf(2) + btu_hcif_send_cmd");

    /* 2. Test Event Tap: 0x0E passthrough, 0x04 ACL passthrough, 0x04 eSCO auto-accept, 0x2C capture, 0x05 SCO disc */
    struct mock_bt_hdr ev;
    memset(&ev, 0, sizeof(ev)); ev.data[0] = 0x0Eu; ev.data[1] = 4u;
    CHK(fn_evt(0x1000u, &ev) == 0xBEEFu, "cave evt_tap passes stock HCI 0x0E untouched");

    memset(&ev, 0, sizeof(ev)); ev.data[0] = 0x04u; ev.data[1] = 10u; ev.data[11] = 1u; /* ACL */
    CHK(fn_evt(0x1000u, &ev) == 0xBEEFu, "cave evt_tap passes ACL 0x04 untouched");

    memset(&ev, 0, sizeof(ev)); ev.data[0] = 0x04u; ev.data[1] = 10u; ev.data[11] = 2u; /* eSCO! */
    const u8 peer_bd[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x60 };
    memcpy(ev.data + 2, peer_bd, 6u);
    CHK(fn_evt(0x1000u, &ev) == 0u, "cave evt_tap intercepted eSCO 0x04");
    CHK(g_hci_cmd_cnt == 2u && g_last_hci_cmd->data[0] == 0x3Eu &&
        g_last_hci_cmd->event == 0u && g_last_hci_cmd->offset == 0u && g_last_hci_cmd->layer_specific == 0u &&
        memcmp(g_last_hci_cmd->data + 3, peer_bd, 6u) == 0,
        "cave evt_tap zeroed dirty BT_HDR & auto-accepted eSCO 0x04 with 0x043E & live BD_ADDR");

    memset(&ev, 0, sizeof(ev));
    ev.data[0] = 0x2Cu; ev.data[1] = 17u; ev.data[2] = 0u;
    ev.data[3] = 0x42u; ev.data[4] = 0x00u; /* sco_handle = 0x0042 */
    memcpy(ev.data + 5, peer_bd, 6u);
    ev.data[11] = 2u; ev.data[12] = 12u; ev.data[14] = 60u; ev.data[18] = 3u;
    CHK(fn_evt(0x1000u, &ev) == 0u, "cave evt_tap intercepted 0x2C");
    CHK(shm.active_sco_handle == 0x0042u && shm.sync_rx_pkt_len == 60u && shm.sync_air_mode == 3u && shm.sync_conn_seq == 1u,
        "cave evt_tap populated shm 0x2C fields");

    /* 3. Test SCO RX Hook + 1:1 Silent TX Keepalive + GKI_freebuf! */
    struct mock_bt_hdr sco;
    memset(&sco, 0, sizeof(sco));
    sco.event = 0x1200u; sco.len = 63u; sco.offset = 0u;
    sco.data[0] = 0x42u; sco.data[1] = 0x00u; sco.data[2] = 60u;
    btemic_msbc_fill_silence_60(sco.data + 3, 2u);
    invoke_cave_sco_rx(fn_sco_rx, &sco);
    CHK(shm.rx_wp == 1u && shm.rx_pkts_total == 1u, "cave sco_rx pushed 1 packet to SPSC ring");
    CHK(shm.ring[0].handle_flags == 0x0042u && shm.ring[0].data_len == 60u && shm.ring[0].cntvct != 0ULL,
        "cave sco_rx stamped cntvct, handle_flags, data_len");
    CHK(memcmp(shm.ring[0].payload, sco.data + 3, 60u) == 0, "cave sco_rx copied exact 60 B mSBC payload");
    CHK(g_free_cnt == 1u && g_last_freed == &sco, "cave sco_rx freed p_msg via GKI_freebuf!");
    CHK(g_tx_sco_cnt == 1u && g_last_tx_evt == 0x2200u, "cave sco_rx sent 1:1 silent TX via bte_hcisu_send(buf, 0x2200)");
    {
        const struct mock_bt_hdr *tx = (const struct mock_bt_hdr *)g_last_tx_sco;
        CHK(tx->len == 63u && tx->event == 0u && tx->offset == 0u && tx->layer_specific == 0u &&
            tx->data[0] == 0x42u && tx->data[2] == 60u && tx->data[3] == 0x01u && tx->data[4] == 0x08u,
            "cave TX keepalive zeroed dirty BT_HDR & formatted H2 seq 0x08 + 57 B silent mSBC");
    }

    /* 4. Test 0x05 ACL disconnect passthrough vs SCO handle disconnect intercept */
    memset(&ev, 0, sizeof(ev)); ev.data[0] = 0x05u; ev.data[1] = 4u; ev.data[3] = 0x0Bu; /* ACL handle */
    CHK(fn_evt(0x1000u, &ev) == 0xBEEFu, "cave evt_tap passes ACL 0x05 disconnect untouched");
    ev.data[3] = 0x42u; ev.data[5] = 0x13u; /* SCO handle */
    CHK(fn_evt(0x1000u, &ev) == 0u && shm.active_sco_handle == 0xFFFFu && shm.disc_seq == 1u,
        "cave evt_tap clears active_sco_handle on SCO 0x05 disconnect");

    /* 5. Test Doorbell teardown_req clears BSS shm_slot_va -> 0 */
    shm.teardown_req = 1u; shm.cmd_seq = 4u;
    (void)fn_db(0xFFFFu, 0u);
    CHK(shm_slot_va == 0ULL && shm.cmd_ack == 4u, "cave doorbell teardown_req cleared BSS shm slot");

    munmap(mem, 4096u);
    printf("CAVE_EXEC=PASS ");
}
#endif

int main(void) {
    (void)H;
    test_msbc_and_cvsd_dsp();
    test_worker_and_menu();
    test_natv_card_pill_and_teardown();
#if defined(__aarch64__) && defined(__linux__)
    test_real_aarch64_cave_exec();
    printf("TARGET=AArch64 ");
#else
    printf("TARGET=x86_64 ");
#endif
    printf("bt_earbud_mic_c2_v1: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
