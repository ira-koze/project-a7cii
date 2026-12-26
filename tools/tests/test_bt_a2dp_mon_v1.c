/*
 * test_bt_a2dp_mon_v1.c — Host x86_64 & QEMU AArch64 Unit Tests for Wave 35 Feature A
 *                         (`bt_a2dp_mon_c2_v1`: Wireless Bluetooth A2DP Headphone Monitoring)
 *
 * Compiles with `-O2 -Wall -Wextra -Werror -std=gnu11` on both x86_64 host and
 * `aarch64-linux-musl -mcpu=cortex_a53 -static` under WSL2 QEMU!
 */
#ifndef HOST_TEST
#define HOST_TEST 1
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct natv_bus;
extern volatile struct natv_bus g_mock_natv;
#define NATV_HOST_BUS_PTR (&g_mock_natv)

#include "../src/bt_a2dp_mon_block.c"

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

/* ---- Mock BSA + BTAB + UXMB Harness ---- */
struct mock_state {
    int  mgt_open_rc;
    int  mgt_open_calls;
    int  mgt_close_calls;
    int  av_enable_calls;
    int  av_disable_calls;
    int  av_reg_calls;
    int  av_dereg_calls;
    int  av_open_calls;
    int  av_close_calls;
    int  av_start_calls;
    int  av_stop_calls;
    int  disc_start_calls;
    int  disc_abort_calls;
    int  sec_bond_calls;
    int  uipc_open_calls;
    int  uipc_send_calls;
    int  uipc_close_calls;

    bta2dp_av_cback_t   av_cb;
    bta2dp_disc_cback_t disc_cb;
    u8   last_open_bd[6];
    u8   last_bond_bd[6];
    u8   last_start_fmt;
    u16  last_start_sr;
    u16  last_start_ch;
    u8   last_start_bps;
    u8   last_start_fmode;
    u32  last_start_lat;
    u8   last_start_uipc;
    u8   last_stop_pause;
    u8   last_stop_uipc;
    u8   last_uipc_open_ch;
    u8   last_uipc_send_ch;
    u32  last_uipc_send_len;
    i16  last_sent_pcm[BTA2DP_SLOT_FRAMES * 2u];
    int  btab_live;
    u32  btab_ticks;
    i16  btab_pattern_amp;
    i16  btab_pattern_amp_r;
    int  stop_after_sends;
    int  inject_no_earbuds;
    void (*on_sleep)(int sends_so_far);

    u32  toast_cnt;
    char toasts[16][48];
};

static struct mock_state M;

static void a2_sleep_ms(u32 ms) {
    (void)ms;
    if (M.on_sleep) {
        M.on_sleep(M.uipc_send_calls);
    }
}

static void a2_post_toast(volatile struct bta2dp_data *d, u32 prio, u32 accent, const char *msg) {
    (void)prio; (void)accent;
    if (d) d->toasts_posted++;
    if (M.toast_cnt < 16u && msg) {
        a2_copy_str(M.toasts[M.toast_cnt], 48u, msg);
        M.toast_cnt++;
    }
}

static int mock_has_toast(const char *needle) {
    for (u32 i = 0u; i < M.toast_cnt; ++i) {
        if (strcmp(M.toasts[i], needle) == 0) return 1;
    }
    return 0;
}

static int mock_mgt_open_init(bta2dp_bsa_mgt_open_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_mgt_open(bta2dp_bsa_mgt_open_t *p) {
    M.mgt_open_calls++;
    CHK(strcmp(p->uipc_path, "/tmp_bt/") == 0, "BSA_MgtOpen uipc_path == /tmp_bt/");
    CHK(p->callback != NULL, "BSA_MgtOpen callback non-NULL");
    return M.mgt_open_rc;
}
static int mock_mgt_close_init(bta2dp_bsa_mgt_close_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_mgt_close(bta2dp_bsa_mgt_close_t *p) { (void)p; M.mgt_close_calls++; return 0; }

static int mock_av_enable_init(bta2dp_bsa_av_enable_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_av_enable(bta2dp_bsa_av_enable_t *p) {
    M.av_enable_calls++;
    CHK(p->p_cback != NULL, "BSA_AvEnable p_cback non-NULL");
    M.av_cb = p->p_cback;
    return 0;
}
static int mock_av_disable_init(bta2dp_bsa_av_disable_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_av_disable(bta2dp_bsa_av_disable_t *p) { (void)p; M.av_disable_calls++; return 0; }

static int mock_av_reg_init(bta2dp_bsa_av_register_t *p) {
    memset(p, 0, sizeof(*p));
    p->channel = BTA2DP_BSA_AV_CH_AUDIO;
    return 0;
}
static int mock_av_reg(bta2dp_bsa_av_register_t *p) {
    M.av_reg_calls++;
    CHK(p->channel == BTA2DP_BSA_AV_CH_AUDIO, "BSA_AvRegister channel == 0x40");
    p->handle = 1u;
    p->uipc_channel = BTA2DP_BSA_UIPC_CH_AV_0;
    return 0;
}
static int mock_av_dereg_init(bta2dp_bsa_av_deregister_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_av_dereg(bta2dp_bsa_av_deregister_t *p) { (void)p; M.av_dereg_calls++; return 0; }

static int mock_av_open_init(bta2dp_bsa_av_open_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_av_open(bta2dp_bsa_av_open_t *p) {
    M.av_open_calls++;
    memcpy(M.last_open_bd, p->bd_addr, 6u);
    if (M.av_cb) {
        bta2dp_bsa_av_open_msg_t msg;
        memset(&msg, 0, sizeof(msg));
        msg.status = 0u;
        msg.channel = BTA2DP_BSA_AV_CH_AUDIO;
        msg.handle = p->handle;
        memcpy(msg.bd_addr, p->bd_addr, 6u);
        M.av_cb(BTA2DP_AV_OPEN_EVT, &msg);
    }
    return 0;
}
static int mock_av_close_init(bta2dp_bsa_av_close_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_av_close(bta2dp_bsa_av_close_t *p) { (void)p; M.av_close_calls++; return 0; }

static int mock_av_start_init(bta2dp_bsa_av_start_t *p) {
    memset(p, 0, sizeof(*p));
    p->cp_scms_flag = BTA2DP_BSA_AV_CP_SCMS_DEFAULT;
    p->uipc_channel = BTA2DP_BSA_UIPC_CH_AV_0;
    return 0;
}
static int mock_av_start(bta2dp_bsa_av_start_t *p) {
    M.av_start_calls++;
    M.last_start_fmt   = p->format;
    M.last_start_sr    = p->sampling_freq;
    M.last_start_ch    = p->num_channel;
    M.last_start_bps   = p->bit_per_sample;
    M.last_start_fmode = p->feeding_mode;
    M.last_start_lat   = p->latency;
    M.last_start_uipc  = p->uipc_channel;
    if (M.av_cb) {
        bta2dp_bsa_av_start_msg_t msg;
        memset(&msg, 0, sizeof(msg));
        msg.status = 0u;
        msg.channel = BTA2DP_BSA_AV_CH_AUDIO;
        msg.uipc_channel = p->uipc_channel;
        msg.media_receiving_started = 1u;
        M.av_cb(BTA2DP_AV_START_EVT, &msg);
    }
    return 0;
}
static int mock_av_stop_init(bta2dp_bsa_av_stop_t *p) {
    p->pause = 0u;
    p->uipc_channel = BTA2DP_BSA_UIPC_CH_AV_0;
    return 0;
}
static int mock_av_stop(bta2dp_bsa_av_stop_t *p) {
    M.av_stop_calls++;
    M.last_stop_pause = p->pause;
    M.last_stop_uipc  = p->uipc_channel;
    return 0;
}

static int mock_disc_start_init(bta2dp_bsa_disc_start_t *p) {
    memset(p, 0, sizeof(*p));
    p->duration = BTA2DP_SCAN_DURATION_S;
    p->device_type = BTA2DP_BSA_DISC_DEV_TYPE_BR_EDR;
    return 0;
}
static int mock_disc_start(bta2dp_bsa_disc_start_t *p) {
    M.disc_start_calls++;
    M.disc_cb = p->p_cback;
    if (M.disc_cb && !M.inject_no_earbuds) {
        /* 1. Phone (MUST be rejected by CoD filter!) */
        bta2dp_bsa_disc_new_msg_t phone;
        memset(&phone, 0, sizeof(phone));
        const u8 pbd[6] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66 };
        memcpy(phone.bd_addr, pbd, 6u);
        phone.class_of_device[0] = 0x5Au;
        phone.class_of_device[1] = 0x02u; /* Phone */
        phone.class_of_device[2] = 0x0Cu;
        strcpy(phone.name, "Pixel Phone");
        phone.rssi = -30; /* Closer than earbuds, but NOT audio sink! */
        M.disc_cb(BTA2DP_DISC_NEW_EVT, &phone);

        /* 2. Farther earbuds (RSSI -72) */
        bta2dp_bsa_disc_new_msg_t eb1;
        memset(&eb1, 0, sizeof(eb1));
        const u8 b1[6] = { 0xAA, 0xBB, 0xCC, 0x01, 0x02, 0x03 };
        memcpy(eb1.bd_addr, b1, 6u);
        eb1.class_of_device[0] = 0x24u;
        eb1.class_of_device[1] = 0x04u;
        eb1.class_of_device[2] = 0x18u; /* Headphones */
        strcpy(eb1.name, "WF-1000XM4");
        eb1.rssi = -72;
        M.disc_cb(BTA2DP_DISC_NEW_EVT, &eb1);

        /* 3. Closest earbuds (RSSI -48 -> MUST win!) */
        bta2dp_bsa_disc_new_msg_t eb2;
        memset(&eb2, 0, sizeof(eb2));
        const u8 b2[6] = { 0xDE, 0xAD, 0xBE, 0xEF, 0x10, 0x05 };
        memcpy(eb2.bd_addr, b2, 6u);
        eb2.class_of_device[0] = 0x24u;
        eb2.class_of_device[1] = 0x04u;
        eb2.class_of_device[2] = 0x04u; /* Wearable headset */
        strcpy(eb2.name, "WF-1000XM5");
        eb2.rssi = -48;
        M.disc_cb(BTA2DP_DISC_NEW_EVT, &eb2);
    }
    if (M.disc_cb) M.disc_cb(BTA2DP_DISC_CMPL_EVT, NULL);
    return 0;
}
static int mock_disc_abort_init(bta2dp_bsa_disc_abort_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_disc_abort(bta2dp_bsa_disc_abort_t *p) { (void)p; M.disc_abort_calls++; return 0; }

static int mock_sec_bond_init(bta2dp_bsa_sec_bond_t *p) { memset(p, 0, sizeof(*p)); return 0; }
static int mock_sec_bond(bta2dp_bsa_sec_bond_t *p) {
    M.sec_bond_calls++;
    memcpy(M.last_bond_bd, p->bd_addr, 6u);
    return 0;
}

static u8 mock_uipc_open(u8 ch_id, bta2dp_uipc_cback_t p_cback) {
    (void)p_cback;
    M.uipc_open_calls++;
    M.last_uipc_open_ch = ch_id;
    return 1u;
}
static u8 mock_uipc_send(u8 ch_id, u16 msg_evt, const u8 *p_buf, u32 msglen) {
    (void)msg_evt;
    M.uipc_send_calls++;
    M.last_uipc_send_ch  = ch_id;
    M.last_uipc_send_len = msglen;
    if (msglen == BTA2DP_SLOT_BYTES) {
        memcpy(M.last_sent_pcm, p_buf, msglen);
    }
    if (M.stop_after_sends > 0 && M.uipc_send_calls >= M.stop_after_sends) {
        g_host_d->req_mode = BTA2DP_MODE_OFF;
        g_host_d->shutdown = 1u;
    }
    return 1u;
}
static void mock_uipc_close(u8 ch_id) {
    (void)ch_id;
    M.uipc_close_calls++;
}

static int a2_host_resolve_bsa(struct bta2dp_bsa_api *api) {
    api->mgt_open_init   = mock_mgt_open_init;
    api->mgt_open        = mock_mgt_open;
    api->mgt_close_init  = mock_mgt_close_init;
    api->mgt_close       = mock_mgt_close;
    api->av_enable_init  = mock_av_enable_init;
    api->av_enable       = mock_av_enable;
    api->av_disable_init = mock_av_disable_init;
    api->av_disable      = mock_av_disable;
    api->av_reg_init     = mock_av_reg_init;
    api->av_reg          = mock_av_reg;
    api->av_dereg_init   = mock_av_dereg_init;
    api->av_dereg        = mock_av_dereg;
    api->av_open_init    = mock_av_open_init;
    api->av_open         = mock_av_open;
    api->av_close_init   = mock_av_close_init;
    api->av_close        = mock_av_close;
    api->av_start_init   = mock_av_start_init;
    api->av_start        = mock_av_start;
    api->av_stop_init    = mock_av_stop_init;
    api->av_stop         = mock_av_stop;
    api->disc_start_init = mock_disc_start_init;
    api->disc_start      = mock_disc_start;
    api->disc_abort_init = mock_disc_abort_init;
    api->disc_abort      = mock_disc_abort;
    api->sec_bond_init   = mock_sec_bond_init;
    api->sec_bond        = mock_sec_bond;
    api->uipc_open       = mock_uipc_open;
    api->uipc_send       = mock_uipc_send;
    api->uipc_close      = mock_uipc_close;
    return 1;
}

static int a2_host_tap_btab_pcm(i16 *out_lr, u32 *io_last_ticks) {
    if (!M.btab_live) return 0;
    M.btab_ticks++;
    *io_last_ticks = M.btab_ticks;
    i16 amp_r = (M.btab_pattern_amp_r != 0) ? M.btab_pattern_amp_r : M.btab_pattern_amp;
    for (u32 i = 0u; i < BTA2DP_SLOT_FRAMES; ++i) {
        out_lr[2u * i + 0u] = (i & 1u) ? M.btab_pattern_amp : (i16)(-M.btab_pattern_amp);
        out_lr[2u * i + 1u] = (i & 1u) ? amp_r : (i16)(-amp_r);
    }
    return 1;
}

/* ---- Test Suites ---- */
static void test_abi_and_tone(void) {
    /* 1. Verify exact Ver. 2.01 tBSA_AV_STOP layout */
    bta2dp_bsa_av_stop_t stop_s;
    stop_s.pause = 0u;
    stop_s.uipc_channel = BTA2DP_BSA_UIPC_CH_AV_0;
    const u8 *raw = (const u8 *)&stop_s;
    CHK(raw[0] == 0u && raw[1] == 5u, "tBSA_AV_STOP wire bytes == {0x00 (pause), 0x05 (uipc_ch)}");

    /* 2. Verify 1 kHz pure-integer stereo 48 kHz tone generator */
    i16 buf[BTA2DP_SLOT_FRAMES * 2u];
    u32 phase = 0u;
    bta2dp_fill_tone_1khz_stereo(buf, BTA2DP_SLOT_FRAMES, &phase, 0, 0);
    CHK(phase == 0u, "1536 frames == exact 32 cycles of 48 samples (phase wraps to 0)");

    i64 sum_l = 0, sum_r = 0;
    i32 peak = 0;
    u32 pos_zc = 0u;
    int stereo_eq = 1;
    for (u32 i = 0u; i < BTA2DP_SLOT_FRAMES; ++i) {
        i16 l = buf[2u * i + 0u];
        i16 r = buf[2u * i + 1u];
        if (l != r) stereo_eq = 0;
        sum_l += l;
        sum_r += r;
        i32 a = l < 0 ? -l : l;
        if (a > peak) peak = a;
        if (i > 0u && buf[2u * (i - 1u)] <= 0 && l > 0) pos_zc++;
    }
    CHK(stereo_eq, "1 kHz tone stereo L == R bit-identical");
    CHK(sum_l == 0 && sum_r == 0, "1 kHz tone exact zero DC offset");
    CHK(peak == 4125, "1 kHz tone peak == 4125 (-18.0 dBFS)");
    CHK(pos_zc == 32u, "1 kHz tone has exact 32 rising zero-crossings in 32 ms (= 1000.00 Hz)");
    CHK(bta2dp_pcm_peak_dbfs_abs(buf, BTA2DP_SLOT_FRAMES) == 18u, "peak meter reports -18 dBFS");

    /* Fade-in/fade-out check */
    bta2dp_fill_tone_1khz_stereo(buf, BTA2DP_SLOT_FRAMES, &phase, 1, 1);
    CHK(buf[0] == 0 && abs(buf[2u * (BTA2DP_SLOT_FRAMES - 1u)]) < 100, "tone fade-in/out avoids click");

    /* 3. CoD Audio Sink filter matrix */
    const u8 cod_xm5[3]    = { 0x24u, 0x04u, 0x04u }; /* Sony WF-1000XM5 headset */
    const u8 cod_hp[3]     = { 0x24u, 0x04u, 0x18u }; /* Headphones */
    const u8 cod_spkr[3]   = { 0x20u, 0x04u, 0x14u }; /* Loudspeaker */
    const u8 cod_phone[3]  = { 0x5Au, 0x02u, 0x0Cu }; /* Smartphone */
    const u8 cod_laptop[3] = { 0x1Au, 0x01u, 0x0Cu }; /* Laptop */
    const u8 cod_mic[3]    = { 0x00u, 0x04u, 0x10u }; /* Pure microphone (minor=4) */
    const u8 cod_cam[3]    = { 0x06u, 0x06u, 0x20u }; /* Camera */
    CHK(bta2dp_cod_is_audio_sink(cod_xm5, 0u) == 1, "CoD accepts headset");
    CHK(bta2dp_cod_is_audio_sink(cod_hp, 0u) == 1, "CoD accepts headphones");
    CHK(bta2dp_cod_is_audio_sink(cod_spkr, 0u) == 1, "CoD accepts speaker");
    CHK(bta2dp_cod_is_audio_sink(cod_phone, 0u) == 0, "CoD rejects smartphone");
    CHK(bta2dp_cod_is_audio_sink(cod_laptop, 0u) == 0, "CoD rejects laptop");
    CHK(bta2dp_cod_is_audio_sink(cod_mic, 0u) == 0, "CoD rejects pure mic");
    CHK(bta2dp_cod_is_audio_sink(cod_cam, 0u) == 0, "CoD rejects camera");
    CHK(bta2dp_cod_is_audio_sink(cod_phone, BTA2DP_BSA_SERVICE_A2DP_SNK) == 1, "Explicit A2DP service mask accepted");
}

static void reset_env(struct bta2dp_data *d, int mgt_rc) {
    memset(d, 0, sizeof(*d));
    memset(&M, 0, sizeof(M));
    memset((void *)&g_mock_natv, 0, sizeof(g_mock_natv));
    M.mgt_open_rc = mgt_rc;
    g_host_d = d;
}

static void test_lifecycle_all_6_rows(void) {
    struct bta2dp_data d;

    /* Test A: Row 1 (Scan & Pair Earbuds) with 0x73 ALREADY_CONNECTED + Live BTAB Tap */
    reset_env(&d, BTA2DP_BSA_ALREADY_CONNECTED);
    M.btab_live = 1;
    M.btab_pattern_amp = 8192;
    M.stop_after_sends = 3;
    CHK(bta2dp_avail() == 0u && bta2dp_cond() == 1u, "Sony ABI: avail==0 (enabled), cond==1 (visible)");
    CHK(bta2dp_get() == 0u, "Default lock-free get() == 0 (Row 0 Off)");
    CHK(bta2dp_set(1u) == 1u && bta2dp_get() == 1u, "set(1) stages Row 1");
    CHK(bta2dp_commit(BTA2DP_ALIASES[1]) == 1u && bta2dp_get() == 1u, "After commit Row 1, get() == 1");
    bta2dp_worker_main(NULL);

    CHK(M.mgt_open_calls == 1 && M.mgt_close_calls == 0, "0x73 ALREADY_CONNECTED does NOT call BSA_MgtClose");
    CHK(M.av_enable_calls == 1 && M.av_disable_calls == 1, "AvEnable/AvDisable balanced");
    CHK(M.av_reg_calls == 1 && M.av_dereg_calls == 1, "AvRegister/AvDeregister balanced");
    CHK(M.disc_start_calls == 1 && M.sec_bond_calls == 1, "DiscStart & SecBond invoked");
    const u8 exp_xm5[6] = { 0xDE, 0xAD, 0xBE, 0xEF, 0x10, 0x05 };
    CHK(memcmp(M.last_bond_bd, exp_xm5, 6u) == 0, "Strongest-RSSI WF-1000XM5 selected over phone & XM4");
    CHK(memcmp(M.last_open_bd, exp_xm5, 6u) == 0, "BSA_AvOpen targeted WF-1000XM5");
    CHK(M.last_start_fmt == 5u && M.last_start_sr == 48000u && M.last_start_ch == 2u &&
        M.last_start_bps == 16u && M.last_start_fmode == 0u && M.last_start_uipc == 5u,
        "Row 2 Monitor Live uses 48kHz 16-bit stereo PCM sync on UIPC ch 5");
    CHK(M.uipc_open_calls == 1 && M.uipc_close_calls == 1 && M.last_uipc_open_ch == 5u, "UIPC ch 5 opened & closed");
    CHK(M.uipc_send_calls == 3 && M.last_uipc_send_len == BTA2DP_SLOT_BYTES, "3 live BTAB slots pushed");
    CHK(M.last_sent_pcm[0] == -8192 && M.last_sent_pcm[2] == 8192, "Live BTAB PCM payload intact");
    CHK(M.av_stop_calls == 1 && M.last_stop_pause == 0u && M.last_stop_uipc == 5u, "BSA_AvStop(pause=0, ch=5) clean");
    CHK(mock_has_toast("A2DP \xc2\xb7 SCANNING EARBUDS"), "Toast 'A2DP · SCANNING EARBUDS' posted");
    CHK(mock_has_toast("A2DP \xc2\xb7 CONNECTED"), "Toast 'A2DP · CONNECTED' posted");
    CHK(d.worker_state == A2_WORKER_STOPPED && d.mmap_live == 0u, "Clean teardown state");
    CHK(d.hud.magic == BTA2DP_MAGIC && d.hud.has_bd_addr == 1u && strcmp(d.hud.dev_name, "WF-1000XM5") == 0,
        "HUD telemetry 'A2DP' v1 populated");

    /* Test B: Row 3 (Monitor + Low-Lat 20 ms) with cached earbud + MGT owned (rc=0) */
    M.mgt_open_rc = 0;
    M.mgt_open_calls = M.mgt_close_calls = M.av_start_calls = M.uipc_send_calls = M.disc_start_calls = 0;
    M.toast_cnt = 0u;
    M.stop_after_sends = 2;
    bta2dp_commit(BTA2DP_ALIASES[3]); /* Row 3: Monitor + Low-Lat */
    bta2dp_worker_main(NULL);
    CHK(M.mgt_open_calls == 1 && M.mgt_close_calls == 1, "Owned MGT calls BSA_MgtClose on teardown");
    CHK(M.disc_start_calls == 0, "Cached earbud skips re-scan on Row 3");
    CHK(M.last_start_fmode == BTA2DP_BSA_AV_FEEDING_ASYNC && M.last_start_lat == 20u,
        "Row 3 uses ASYNC feeding_mode=1 latency=20 ms");
    CHK(mock_has_toast("A2DP \xc2\xb7 LOW-LAT 20MS"), "Toast 'A2DP · LOW-LAT 20MS' posted");

    /* Test C: Row 4 (Reconnect Last BT) with empty cache fails gracefully, then succeeds with cache */
    reset_env(&d, 0);
    bta2dp_commit(BTA2DP_ALIASES[4]);
    bta2dp_worker_main(NULL);
    CHK(d.err == BTA2DP_ERR_NO_CACHED && mock_has_toast("A2DP \xc2\xb7 NO CACHED BT"),
        "Row 4 empty cache fails gracefully with toast");

    memcpy(d.cached_bd, exp_xm5, 6u);
    d.cached_valid = 1u;
    M.toast_cnt = 0u;
    M.stop_after_sends = 2;
    bta2dp_commit(BTA2DP_ALIASES[4]);
    bta2dp_worker_main(NULL);
    CHK(M.disc_start_calls == 0 && M.av_open_calls == 1 && mock_has_toast("A2DP \xc2\xb7 CONNECTED"),
        "Row 4 fast reconnect connects cached earbud with 0 scan");

    /* Test D: Row 5 (Test 1kHz Tone -> BT) */
    M.uipc_send_calls = M.av_stop_calls = 0;
    M.toast_cnt = 0u;
    M.stop_after_sends = (int)BTA2DP_TONE_SLOTS;
    bta2dp_commit(BTA2DP_ALIASES[5]);
    bta2dp_worker_main(NULL);
    CHK(M.uipc_send_calls == (int)BTA2DP_TONE_SLOTS, "Row 5 pushed all 64 1 kHz tone slots");
    CHK(d.tone_runs == 1u && mock_has_toast("A2DP \xc2\xb7 TONE SENT"), "Toast 'A2DP · TONE SENT' posted");
    CHK(bta2dp_pcm_peak_dbfs_abs(M.last_sent_pcm, BTA2DP_SLOT_FRAMES) == 18u, "Sent tone slot is -18 dBFS");

    /* Test E: Row 0 (Off) & Level 38 Put-Back */
    bta2dp_commit(BTA2DP_ALIASES[0]);
    CHK(bta2dp_get() == 0u && d.shutdown == 1u && mock_has_toast("A2DP \xc2\xb7 OFF"), "Row 0 Off clean");
    bta2dp_putback();
    CHK(d.link_state == BTA2DP_STATE_OFF && d.worker_state == A2_WORKER_STOPPED, "L38 Put-Back clean");
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_A2DP) == NULL, "L38 Put-Back cleared NATV");
}

static int g_natv_a2_saw_live = 0;
static int g_natv_a2_saw_pill = 0;
static u32 g_natv_a2_ml = 0u, g_natv_a2_mr = 0u, g_natv_a2_aux = 0u;

static void natv_a2_on_sleep(int sends) {
    if (sends == 1 && !g_natv_a2_saw_live) {
        if (g_mock_natv.card.seq > 0u &&
            g_mock_natv.card.src_id == NATV_SRC_BT_A2DP &&
            g_mock_natv.card.kind == NATV_KIND_STRIP_BOTTOM &&
            g_mock_natv.card.accent == NATV_ACCENT_CYAN &&
            g_mock_natv.card.flags == (NATV_F_DUAL_METERS | NATV_F_DISMISS_MENU) &&
            strstr((const char *)g_mock_natv.card.line1, "BT A2DP SBC 48KHZ") != NULL &&
            strcmp((const char *)g_mock_natv.card.hints, "[MENU] MINIMIZE") == 0 &&
            check_pure_ascii_v(g_mock_natv.card.title, NATV_TITLE_CAP) &&
            check_pure_ascii_v(g_mock_natv.card.line1, NATV_LINE_CAP) &&
            check_pure_ascii_v(g_mock_natv.card.line2, NATV_LINE_CAP) &&
            check_pure_ascii_v(g_mock_natv.card.hints, NATV_HINTS_CAP)) {
            g_natv_a2_saw_live = 1;
            g_natv_a2_ml  = g_mock_natv.card.meter_l;
            g_natv_a2_mr  = g_mock_natv.card.meter_r;
            g_natv_a2_aux = g_mock_natv.card.meter_aux;
        }
        (void)natv_clear_card(&g_mock_natv, NATV_SRC_BT_A2DP);
        (void)natv_push_action(&g_mock_natv, NATV_SRC_BT_A2DP, NATV_KEY_MENU);
    } else if (sends == 3) {
        const volatile struct natv_pill *p = find_natv_pill(NATV_SRC_BT_A2DP);
        if (g_mock_natv.card.seq == 0u && p != NULL &&
            p->accent == NATV_ACCENT_CYAN && p->flags == NATV_PF_SHOW_REC &&
            strcmp((const char *)p->text, "BT A2DP") == 0 &&
            check_pure_ascii_v(p->text, NATV_PILL_TEXT_CAP)) {
            g_natv_a2_saw_pill = 1;
        }
    }
}

static void test_natv_card_pill_and_teardown(void) {
    struct bta2dp_data d;
    reset_env(&d, BTA2DP_BSA_ALREADY_CONNECTED);
    const u8 exp_xm5[6] = { 0xDE, 0xAD, 0xBE, 0xEF, 0x10, 0x05 };
    memcpy(d.cached_bd, exp_xm5, 6u);
    strcpy(d.cached_name, "WF-1000XM5");
    d.cached_valid = 1u;

    /* 1. Live streaming stereo L=-6dBFS (90), R=-12dBFS (80) -> [MENU] minimize to "BT A2DP" pill -> exit clear */
    g_natv_a2_saw_live = g_natv_a2_saw_pill = 0;
    g_natv_a2_ml = g_natv_a2_mr = g_natv_a2_aux = 0u;
    M.btab_live          = 1;
    M.btab_pattern_amp   = 16384; /* -6 dBFS -> 90 */
    M.btab_pattern_amp_r = 8192;  /* -12 dBFS -> 80 */
    M.stop_after_sends   = 4;
    M.on_sleep           = natv_a2_on_sleep;

    CHK(bta2dp_commit(BTA2DP_ALIASES[2]) == 1u, "NATV commit Row 2 Monitor Live");
    CHK(g_mock_natv.card.seq > 0u && g_mock_natv.card.kind == NATV_KIND_STRIP_BOTTOM &&
        strstr((const char *)g_mock_natv.card.line1, "BT A2DP SBC 48KHZ") != NULL,
        "Row 2 commit immediately publishes BT A2DP SBC 48KHZ strip card");
    bta2dp_worker_main(NULL);

    CHK(g_natv_a2_saw_live == 1, "Worker updated live BT A2DP SBC 48KHZ strip card");
    CHK(g_natv_a2_ml == 90u && g_natv_a2_mr == 80u && g_natv_a2_aux == 90u,
        "Live independent stereo L/R meters (90/80) & -6 dB headroom tick (90) verified");
    CHK(g_natv_a2_saw_pill == 1, "NATV_KEY_MENU minimized to corner pill 'BT A2DP' (NATV_PF_SHOW_REC)");
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_A2DP) == NULL,
        "Worker exit cleared both card & pill");

    /* 2. Row 0 Off clears BOTH active card AND active pill */
    M.on_sleep = NULL;
    CHK(bta2dp_commit(BTA2DP_ALIASES[3]) == 1u, "commit Row 3 opens card");
    CHK(g_mock_natv.card.seq > 0u && strstr((const char *)g_mock_natv.card.line1, "BT A2DP SBC 48KHZ") != NULL,
        "Row 3 Low-Lat publishes BT A2DP SBC 48KHZ card");
    CHK(bta2dp_commit(BTA2DP_ALIASES[0]) == 1u, "Row 0 Off clears card");
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_A2DP) == NULL, "Row 0 Off cleared card");

    CHK(bta2dp_commit(BTA2DP_ALIASES[2]) == 1u, "re-open Row 2 for pill clear test");
    (void)natv_push_action(&g_mock_natv, NATV_SRC_BT_A2DP, NATV_KEY_MENU);
    a2_natv_poll_keys(&d);
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_A2DP) != NULL, "minimized to BT A2DP pill");
    CHK(bta2dp_commit(BTA2DP_ALIASES[0]) == 1u, "Row 0 Off from pill");
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_A2DP) == NULL, "Row 0 Off cleared pill");

    /* 3. L38 bta2dp_putback() clears BOTH active card AND active pill */
    CHK(bta2dp_commit(BTA2DP_ALIASES[5]) == 1u, "open Row 5 Test Tone before L38 putback");
    bta2dp_putback();
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_A2DP) == NULL, "L38 putback cleared card");

    CHK(bta2dp_commit(BTA2DP_ALIASES[2]) == 1u, "open Row 2 for L38 pill test");
    (void)natv_push_action(&g_mock_natv, NATV_SRC_BT_A2DP, NATV_KEY_MENU);
    a2_natv_poll_keys(&d);
    CHK(find_natv_pill(NATV_SRC_BT_A2DP) != NULL, "pill active before L38 putback");
    bta2dp_putback();
    CHK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_BT_A2DP) == NULL, "L38 putback cleared pill");
}

int main(void) {
    (void)H;
    test_abi_and_tone();
    test_lifecycle_all_6_rows();
    test_natv_card_pill_and_teardown();
#if defined(__aarch64__)
    printf("TARGET=AArch64 ");
#else
    printf("TARGET=Host-x86_64 ");
#endif
    printf("bt_a2dp_mon_v1 tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
