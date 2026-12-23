/*
 * test_bt_mic_c2_v1.c — Comprehensive Host x86_64 & WSL2 QEMU AArch64 Unit + Integration Test
 *                       for Wave 27 `bt_mic_c2_v1` (Broadcom BSA SPP RFCOMM + Stale-Bond
 *                       Self-Heal + `BTAB` av-cam.bin 48 kHz LPCM Bridge + `BTMC` HUD + `UXMB` Toasts).
 */
#define HOST_TEST 1
#define UXMB_HOST_HOOK 1

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bt_mic_block.c"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [line %d]: %s\n", __LINE__, (msg)); } \
} while (0)

/* ---- Mock Environment State ---- */
struct bt_mic_hdr  g_test_bt_hdr;
struct bt_mic_data g_test_bt_data;
static struct ux_toast_bus  g_mock_uxmb;
static struct btab_mailbox  g_mock_mbox;
static u8                   g_mock_dmm_ring[BTAB_RING_BYTES];
static u64                  g_mock_cntvct = 100000000ULL;
static u32                  g_mock_now_ms = 1000u;
static int                  g_spawn_calls = 0;
static int                  g_scratch_allocs = 0;
static int                  g_scratch_frees  = 0;
static int                  g_dmm_allocs     = 0;
static int                  g_dmm_frees      = 0;

/* ---- Mock Ver. 2.01 Broadcom libbsa.so State ---- */
static bsa_status_t    g_mock_mgt_open_rc = BSA_SUCCESS;
static int             g_mock_mgt_open_calls = 0;
static int             g_mock_mgt_close_calls = 0;
static int             g_mock_dg_enable_calls = 0;
static int             g_mock_dg_disable_calls = 0;
static int             g_mock_dg_listen_calls = 0;
static int             g_mock_dg_close_calls = 0;
static int             g_mock_dg_shutdown_calls = 0;
static int             g_mock_sec_remove_calls = 0;
static u8              g_mock_sec_removed_addr[6];
static int             g_mock_uipc_open_calls = 0;
static int             g_mock_uipc_close_calls = 0;
static int             g_mock_uipc_ioctl_rx_arm = 0;
static int             g_mock_uipc_ioctl_tx_arm = 0;
static int             g_mock_gki_allocs = 0;
static int             g_mock_gki_frees = 0;
static char            g_mock_uipc_path[100];
static char            g_mock_srv_name[35];
static u8              g_mock_srv_sec_mask = 0;
static u16             g_mock_srv_uuid16 = 0;
static bsa_mgt_cback_t g_mock_mgt_cb = NULL;
static bsa_dg_cback_t  g_mock_dg_cb = NULL;
static bsa_uipc_cback_t g_mock_uipc_cb = NULL;

static u8              g_mock_rx_fifo[65536];
static u32             g_mock_rx_head = 0;
static u32             g_mock_rx_tail = 0;

static u8              g_mock_tx_acks[16][BTA_ACK_BYTES];
static u32             g_mock_tx_ack_cnt = 0;
static int             g_mock_uipc_send_fail_once = 0;

static void mock_rx_push(const u8 *buf, u32 len) {
    for (u32 i = 0; i < len; i++) {
        g_mock_rx_fifo[g_mock_rx_tail % sizeof(g_mock_rx_fifo)] = buf[i];
        g_mock_rx_tail++;
    }
}

/* ---- Host Hook Implementations ---- */
volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_mock_uxmb;
}
u64 bt_host_cntvct(void) { return g_mock_cntvct; }
u64 bt_host_cntfrq(void) { return 62500000ULL; }
u32 bt_host_now_ms(void) { return g_mock_now_ms; }
void bt_host_sleep_ms(u32 ms) {
    g_mock_now_ms += ms;
    g_mock_cntvct += (u64)ms * 62500ULL;
}
struct bt_mic_scratch *bt_host_alloc_scratch(void) {
    g_scratch_allocs++;
    return (struct bt_mic_scratch *)calloc(1u, sizeof(struct bt_mic_scratch));
}
void bt_host_free_scratch(struct bt_mic_scratch *sc) {
    if (sc) { g_scratch_frees++; free(sc); }
}
int bt_host_spawn_worker(void) { g_spawn_calls++; return 1; }

int bt_host_avcam_acquire(struct bt_worker_io *io) {
    if (g_mock_mbox.magic != BTAB_MAGIC || g_mock_mbox.version != BTAB_VERSION) return 0;
    g_dmm_allocs++;
    io->mbox          = &g_mock_mbox;
    io->ring_va       = g_mock_dmm_ring;
    io->ring_phys     = 0x430000000ULL;
    io->dmm_handle    = 0x1920u;
    io->avcam_wp      = g_mock_mbox.bt_rp;
    memset(g_mock_dmm_ring, 0, sizeof(g_mock_dmm_ring));
    g_mock_mbox.bt_enable        = 0u;
    g_mock_mbox.bt_ring_phys     = io->ring_phys;
    g_mock_mbox.bt_ring_bytes    = BTAB_RING_BYTES;
    g_mock_mbox.bt_wp            = io->avcam_wp;
    g_mock_mbox.bt_max_age_ticks = io->max_age_ticks;
    g_mock_mbox.gain_q8          = BTAB_GAIN_0DB_Q8;
    g_mock_mbox.ap_magic         = BTAB_AP_MAGIC;
    return 1;
}

void bt_host_avcam_release(struct bt_worker_io *io) {
    if (io->mbox) {
        io->mbox->bt_enable     = 0u;
        io->mbox->bt_ring_phys  = 0ULL;
        io->mbox->bt_ring_bytes = 0u;
        io->mbox = NULL;
    }
    if (io->ring_va) {
        g_dmm_frees++;
        io->ring_va   = NULL;
        io->ring_phys = 0ULL;
    }
}

/* ---- Mock libbsa.so Functions (exact Ver. 2.01 signatures!) ---- */
static bsa_status_t m_mgt_open_init(struct bsa_mgt_open *p) { memset(p, 0, sizeof(*p)); return BSA_SUCCESS; }
static bsa_status_t m_mgt_open(struct bsa_mgt_open *p) {
    g_mock_mgt_open_calls++;
    memcpy(g_mock_uipc_path, p->uipc_path, sizeof(g_mock_uipc_path));
    g_mock_mgt_cb = p->callback;
    return g_mock_mgt_open_rc;
}
static bsa_status_t m_mgt_close_init(struct bsa_mgt_close *p) { p->dummy = 0; return BSA_SUCCESS; }
static bsa_status_t m_mgt_close(struct bsa_mgt_close *p) { (void)p; g_mock_mgt_close_calls++; return BSA_SUCCESS; }

static bsa_status_t m_dg_enable_init(struct bsa_dg_enable *p) { memset(p, 0, sizeof(*p)); return BSA_SUCCESS; }
static bsa_status_t m_dg_enable(struct bsa_dg_enable *p) {
    g_mock_dg_enable_calls++;
    g_mock_dg_cb = p->p_cback;
    return BSA_SUCCESS;
}
static bsa_status_t m_dg_disable_init(struct bsa_dg_disable *p) { p->dummy = 0; return BSA_SUCCESS; }
static bsa_status_t m_dg_disable(struct bsa_dg_disable *p) { (void)p; g_mock_dg_disable_calls++; return BSA_SUCCESS; }

static bsa_status_t m_dg_listen_init(struct bsa_dg_listen *p) {
    memset(p, 0, sizeof(*p));
    strcpy(p->service_name, "dg service name");
    return BSA_SUCCESS;
}
static bsa_status_t m_dg_listen(struct bsa_dg_listen *p) {
    g_mock_dg_listen_calls++;
    memcpy(g_mock_srv_name, p->service_name, sizeof(g_mock_srv_name));
    g_mock_srv_sec_mask = p->sec_mask;
    g_mock_srv_uuid16   = p->uuid.uu.uuid16;
    p->handle = (bsa_u16)(0x0100u + g_mock_dg_listen_calls);
    return BSA_SUCCESS;
}
static bsa_status_t m_dg_close_init(struct bsa_dg_close *p) { p->handle = 0; return BSA_SUCCESS; }
static bsa_status_t m_dg_close(struct bsa_dg_close *p) { (void)p; g_mock_dg_close_calls++; return BSA_SUCCESS; }
static bsa_status_t m_dg_shutdown_init(struct bsa_dg_shutdown *p) { p->handle = 0; return BSA_SUCCESS; }
static bsa_status_t m_dg_shutdown(struct bsa_dg_shutdown *p) { (void)p; g_mock_dg_shutdown_calls++; return BSA_SUCCESS; }

static bsa_status_t m_sec_remove_init(struct bsa_sec_remove_dev *p) { memset(p, 0, sizeof(*p)); return BSA_SUCCESS; }
static bsa_status_t m_sec_remove(struct bsa_sec_remove_dev *p) {
    g_mock_sec_remove_calls++;
    memcpy(g_mock_sec_removed_addr, p->bd_addr, 6);
    return BSA_SUCCESS;
}

static bsa_u8 m_uipc_open(bsa_u8 ch, bsa_uipc_cback_t cb) {
    (void)ch;
    g_mock_uipc_open_calls++;
    g_mock_uipc_cb = cb;
    return 1u;
}
static bsa_u32 m_uipc_read(bsa_u8 ch, bsa_u16 *p_evt, bsa_u8 *buf, bsa_u32 len) {
    (void)ch; (void)p_evt;
    u32 avail = g_mock_rx_tail - g_mock_rx_head;
    u32 take = (avail < len) ? avail : len;
    for (u32 i = 0; i < take; i++) {
        buf[i] = g_mock_rx_fifo[g_mock_rx_head % sizeof(g_mock_rx_fifo)];
        g_mock_rx_head++;
    }
    return take;
}
static bsa_u8 m_uipc_send_buf(bsa_u8 ch, struct bsa_bt_hdr *p) {
    (void)ch;
    if (g_mock_uipc_send_fail_once) {
        g_mock_uipc_send_fail_once = 0;
        p->layer_specific = 0u; /* simulate congestion */
        return 0u;
    }
    if (p->len == BTA_ACK_BYTES && g_mock_tx_ack_cnt < 16u) {
        memcpy(g_mock_tx_acks[g_mock_tx_ack_cnt++], (const u8 *)p + sizeof(*p), BTA_ACK_BYTES);
    }
    /* On success, libbsa.so owns & frees the GKI buffer */
    g_mock_gki_frees++;
    free(p);
    return 1u;
}
static void m_uipc_close(bsa_u8 ch) { (void)ch; g_mock_uipc_close_calls++; }
static bsa_u8 m_uipc_ioctl(bsa_u8 ch, bsa_u32 req, void *param) {
    (void)ch; (void)param;
    if (req == BSA_UIPC_REQ_RX_READY) g_mock_uipc_ioctl_rx_arm++;
    if (req == BSA_UIPC_REQ_TX_READY) g_mock_uipc_ioctl_tx_arm++;
    return 1u;
}
static void *m_gki_getbuf(bsa_u16 sz) {
    g_mock_gki_allocs++;
    return calloc(1u, sz);
}
static void m_gki_freebuf(void *p) {
    if (p) { g_mock_gki_frees++; free(p); }
}

int bt_host_resolve_bsa(struct bt_bsa_api *api) {
    api->mgt_open_init    = m_mgt_open_init;
    api->mgt_open         = m_mgt_open;
    api->mgt_close_init   = m_mgt_close_init;
    api->mgt_close        = m_mgt_close;
    api->dg_enable_init   = m_dg_enable_init;
    api->dg_enable        = m_dg_enable;
    api->dg_disable_init  = m_dg_disable_init;
    api->dg_disable       = m_dg_disable;
    api->dg_listen_init   = m_dg_listen_init;
    api->dg_listen        = m_dg_listen;
    api->dg_close_init    = m_dg_close_init;
    api->dg_close         = m_dg_close;
    api->dg_shutdown_init = m_dg_shutdown_init;
    api->dg_shutdown      = m_dg_shutdown;
    api->sec_remove_init  = m_sec_remove_init;
    api->sec_remove       = m_sec_remove;
    api->uipc_open        = m_uipc_open;
    api->uipc_read        = m_uipc_read;
    api->uipc_send_buf    = m_uipc_send_buf;
    api->uipc_close       = m_uipc_close;
    api->uipc_ioctl       = m_uipc_ioctl;
    api->gki_getbuf       = m_gki_getbuf;
    api->gki_freebuf      = m_gki_freebuf;
    return 1;
}

static void reset_env(void) {
    memset(&g_test_bt_hdr, 0, sizeof(g_test_bt_hdr));
    memset(&g_test_bt_data, 0, sizeof(g_test_bt_data));
    memset(&g_mock_uxmb, 0, sizeof(g_mock_uxmb));
    memset(&g_mock_mbox, 0, sizeof(g_mock_mbox));
    memset(g_mock_dmm_ring, 0, sizeof(g_mock_dmm_ring));
    memset(g_mock_sec_removed_addr, 0, sizeof(g_mock_sec_removed_addr));

    g_test_bt_hdr.magic        = BTMC_MAGIC;
    g_test_bt_hdr.version      = BTMC_VERSION;
    g_test_bt_hdr.base         = 0x7000000000ULL;
    g_test_bt_hdr.data         = (u64)(uintptr_t)&g_test_bt_data;
    g_test_bt_hdr.e_avail      = 0x40u;
    g_test_bt_hdr.nrows        = BTMC_NROWS;
    g_test_bt_hdr.hud_magic    = BTMC_HUD_MAGIC;
    g_test_bt_hdr.hud_data_off = BTMC_HUD_DATA_OFF;

    g_mock_mbox.magic          = BTAB_MAGIC;
    g_mock_mbox.version        = BTAB_VERSION;

    g_mock_cntvct = 100000000ULL;
    g_mock_now_ms = 1000u;
    g_spawn_calls = 0;
    g_scratch_allocs = g_scratch_frees = 0;
    g_dmm_allocs = g_dmm_frees = 0;

    g_mock_mgt_open_rc = BSA_SUCCESS;
    g_mock_mgt_open_calls = g_mock_mgt_close_calls = 0;
    g_mock_dg_enable_calls = g_mock_dg_disable_calls = 0;
    g_mock_dg_listen_calls = g_mock_dg_close_calls = g_mock_dg_shutdown_calls = 0;
    g_mock_sec_remove_calls = 0;
    g_mock_uipc_open_calls = g_mock_uipc_close_calls = 0;
    g_mock_uipc_ioctl_rx_arm = g_mock_uipc_ioctl_tx_arm = 0;
    g_mock_gki_allocs = g_mock_gki_frees = 0;
    g_mock_rx_head = g_mock_rx_tail = 0;
    g_mock_tx_ack_cnt = 0;
    g_mock_uipc_send_fail_once = 0;
}

static void push_pcm16_packets(u32 num_pkts, u16 *seq_io, u16 flags, int16_t amp) {
    for (u32 p = 0; p < num_pkts; p++) {
        btm_i16 mono[480];
        u8 payload[960];
        u8 wire[BTM_MAX_FRAME_BYTES];
        for (u32 i = 0; i < 480u; i++) {
            int16_t s = ((i & 32u) == 0u) ? amp : (int16_t)(-amp);
            mono[i] = s;
            payload[i * 2u]      = (u8)((u16)s & 0xFFu);
            payload[i * 2u + 1u] = (u8)(((u16)s >> 8) & 0xFFu);
        }
        btm_i32 n = btm_encode_frame((*seq_io)++, flags, BTM_SAMPLE_RATE_DIV100, (u16)amp,
                                     payload, 960u, wire, sizeof(wire));
        CHECK(n == (btm_i32)(BTM_HEADER_BYTES + 960u), "encode BTM1 PCM16 frame");
        mock_rx_push(wire, (u32)n);
    }
}

static void push_ima_adpcm_packets(u32 num_pkts, u16 *seq_io, u16 extra_flags) {
    btm_ima_state_t enc;
    btm_ima_init(&enc, 0, 0);
    for (u32 p = 0; p < num_pkts; p++) {
        btm_i16 mono[480];
        u8 payload[244];
        u8 wire[BTM_MAX_FRAME_BYTES];
        for (u32 i = 0; i < 480u; i++) {
            mono[i] = (btm_i16)(((i & 16u) ? 10000 : -10000));
        }
        btm_i32 plen = btm_ima_encode_mono_block(&enc, mono, 480u, payload, sizeof(payload));
        CHECK(plen == 244, "encode 480-sample IMA-ADPCM mono block = 244 B");
        btm_i32 n = btm_encode_frame((*seq_io)++, (u16)(BTM_FLAG_IMA_ADPCM | extra_flags),
                                     BTM_SAMPLE_RATE_DIV100, 10000u,
                                     payload, (u16)plen, wire, sizeof(wire));
        CHECK(n == (btm_i32)(BTM_HEADER_BYTES + 244u), "encode BTM1 IMA-ADPCM frame");
        mock_rx_push(wire, (u32)n);
    }
}

int main(void) {
    /* 1. Verify Menu Callbacks (avail/cond/get/set/commit 0..4) + UXMB Toasts */
    reset_env();
    CHECK(bt_avail() == 0u, "bt_avail() == 0 (available)");
    CHECK(bt_cond() == 1u,  "bt_cond() == 1");
    CHECK(bt_get() == 0u,   "initial bt_get() == 0 (Off)");
    for (u32 r = 0u; r < BTMC_NROWS; r++) {
        bt_set(r);
        CHECK(bt_get() == r, "bt_get reflects staged row");
        CHECK(bt_commit(BTM_ALIASES[r]) == 1u, "bt_commit returns 1");
        CHECK(bt_get() == r, "bt_get matches committed row");
    }
    CHECK(g_test_bt_data.commits == 5u, "5 menu commits recorded");
    CHECK(g_test_bt_data.force_heal_seq == 1u, "Row 4 bumped force_heal_seq");
    CHECK(g_mock_uxmb.magic == UXMB_MAGIC && g_mock_uxmb.write_seq == 5u, "UXMB toasts emitted for all 5 rows");

    /* 2. Full End-to-End BSA SPP + IMA-ADPCM + PCM16 + av-cam.bin BTAB Bridge + BTA1 Ack + HUD */
    reset_env();
    bt_set(BT_MODE_ON_6DB);
    bt_commit(BTM_ALIASES[BT_MODE_ON_6DB]);
    struct bt_mic_scratch *sc = bt_host_alloc_scratch();
    btm_receiver_init(&sc->rx, BTM_DEFAULT_TARGET_FRAMES);
    struct bt_worker_io io;
    memset(&io, 0, sizeof(io));
    io.devmem_fd     = -1;
    io.cntfrq_hz     = bt_host_cntfrq();
    io.max_age_ticks = io.cntfrq_hz / 4ULL;
    g_test_bt_data.avcam_linked = bt_host_avcam_acquire(&io) ? 1u : 0u;
    CHECK(g_test_bt_data.avcam_linked == 1u, "av-cam.bin BTAB mailbox linked");

    /* Step 1: BSA_MgtOpen("/tmp_bt/") + BSA_DgEnable + BSA_DgListen(SPP 0x1101, sec_mask=0x12) */
    CHECK(bt_mic_worker_step(&io, sc) == 1, "worker step 1 runs");
    CHECK(g_mock_mgt_open_calls == 1 && strcmp(g_mock_uipc_path, "/tmp_bt/") == 0, "BSA_MgtOpen(/tmp_bt/)");
    CHECK(g_mock_dg_enable_calls == 1 && g_mock_dg_listen_calls == 1, "BSA_DgEnable + BSA_DgListen");
    CHECK(strcmp(g_mock_srv_name, "A7C2 BT Mic") == 0 && g_mock_srv_sec_mask == 0x12u && g_mock_srv_uuid16 == 0x1101u,
          "SPP service name, sec_mask=0x12, UUID=0x1101");
    CHECK(g_mock_mbox.bt_enable == 0u, "bt_enable stays 0 while listening (100% stock mic)");
    CHECK(g_test_bt_data.hud.magic == BTMC_HUD_MAGIC && g_test_bt_data.hud.state == BTMC_STATE_LISTENING,
          "HUD reports LISTENING");

    /* Step 2: Simulate stale-bond auth failure on first connect -> automatic BSA_SecRemoveDevice! */
    static const u8 peer_mac[6] = { 0xAA, 0xBB, 0xCC, 0x11, 0x22, 0x33 };
    {
        struct bsa_dg_open_msg fail_ev;
        memset(&fail_ev, 0, sizeof(fail_ev));
        fail_ev.status = 0x05u; /* auth failure */
        memcpy(fail_ev.bd_addr, peer_mac, 6);
        fail_ev.service = BSA_SPP_SERVICE_ID;
        g_mock_dg_cb(BSA_DG_OPEN_EVT, &fail_ev);
    }
    CHECK(bt_mic_worker_step(&io, sc) == 1, "worker handles auth-fail DG_OPEN_EVT");
    CHECK(g_mock_sec_remove_calls == 1, "automatic BSA_SecRemoveDevice called on auth fail");
    CHECK(memcmp(g_mock_sec_removed_addr, peer_mac, 6) == 0, "exact peer BD_ADDR passed to BSA_SecRemoveDevice");
    CHECK(g_test_bt_data.heals_total == 1u, "heals_total incremented to 1");
    CHECK(sc->rx.fsm.state == BTM_FSM_RE_LISTEN && g_mock_dg_listen_calls == 1,
          "FSM enters 500ms RE_LISTEN settle window before reopening SPP");
    g_mock_now_ms += BTM_BACKOFF_INITIAL_MS;
    CHECK(bt_mic_worker_step(&io, sc) == 1, "worker tick after 500ms settle window");
    CHECK(g_mock_dg_listen_calls == 2 && sc->rx.fsm.state == BTM_FSM_LISTENING,
          "SPP listen automatically re-armed after 500ms heal settle window");

    /* Step 3: Clean phone reconnect -> UIPC_Open(11) + UIPC_Ioctl(11, 8) + stream IMA-ADPCM + PCM16! */
    {
        struct bsa_dg_open_msg ok_ev;
        memset(&ok_ev, 0, sizeof(ok_ev));
        ok_ev.status = BSA_SUCCESS;
        memcpy(ok_ev.bd_addr, peer_mac, 6);
        ok_ev.service      = BSA_SPP_SERVICE_ID;
        ok_ev.handle       = 0x0201u;
        ok_ev.uipc_channel = 11u; /* BSA_UIPC_CH_DG_FIRST */
        g_mock_dg_cb(BSA_DG_OPEN_EVT, &ok_ev);
    }
    CHECK(bt_mic_worker_step(&io, sc) == 1, "worker accepts clean SPP connect");
    CHECK(g_mock_uipc_open_calls == 1 && g_mock_uipc_ioctl_rx_arm >= 1, "UIPC_Open(11) + RX_READY armed");
    CHECK(g_test_bt_data.spp_connected == 1u, "spp_connected == 1");

    /* Test UIPC callback frees incoming BT_HDR cleanly! */
    {
        struct bsa_bt_hdr *ev = (struct bsa_bt_hdr *)m_gki_getbuf(sizeof(struct bsa_bt_hdr));
        ev->event = BSA_UIPC_RX_DATA_READY_EVT;
        g_mock_uipc_cb(ev);
        CHECK(g_test_bt_data.uipc_rx_notify_seq == 1u, "UIPC RX notify counted");
        CHECK(g_mock_gki_allocs == g_mock_gki_frees, "UIPC callback freed incoming BT_HDR via GKI_freebuf");
    }

    /* Stream 8 x 10ms IMA-ADPCM packets (3,840 frames = 80 ms -> 2 full 0x1800-B slots!) */
    u16 seq = 1u;
    push_ima_adpcm_packets(8u, &seq, 0u);
    g_mock_now_ms += 120u; /* trigger BTA1 ack */
    CHECK(bt_mic_worker_step(&io, sc) == 1, "worker decodes IMA-ADPCM and bridges slots");
    CHECK(g_test_bt_data.slots_pushed >= 2u, "at least 2 x 0x1800 B slots pushed to 48 KB DMM ring");
    CHECK(g_mock_mbox.bt_enable == 1u, "bt_enable armed to 1 once primed");
    CHECK(g_mock_mbox.gain_q8 == BTAB_GAIN_6DB_Q8, "gain_q8 == +6 dB (512)");
    CHECK(g_mock_mbox.bt_wp >= 2u * BTAB_SLOT_BYTES, "mailbox bt_wp advanced by >= 2 slots");
    CHECK(g_mock_mbox.bt_heartbeat_cnt == g_mock_cntvct - 4ULL * 62500ULL, "fresh cntvct_el0 heartbeat stamped");
    CHECK(g_mock_tx_ack_cnt == 1u, "12-byte BTA1 downlink ack transmitted via GKI_getbuf + UIPC_SendBuf");
    {
        btm_ack_t dec;
        CHECK(btm_decode_ack(g_mock_tx_acks[0], &dec) == BTM_OK, "BTA1 ack CRC-16 valid");
        CHECK((dec.status_flags & BTA_STAT_CONNECTED) != 0u, "BTA1 CONNECTED flag set");
        CHECK((dec.status_flags & BTA_STAT_ADPCM_ACTIVE) != 0u, "BTA1 ADPCM_ACTIVE flag set");
        CHECK((dec.status_flags & BTA_STAT_STALE_BOND_HEALED) != 0u, "BTA1 STALE_BOND_HEALED flag reported to phone");
    }
    CHECK(g_mock_gki_allocs == g_mock_gki_frees, "0 leaked GKI buffers after BTA1 TX");

    /* Verify TX congestion recovery (UIPC_SendBuf returns 0 -> UIPC_Ioctl(REQ_TX_READY) + GKI_freebuf!) */
    g_mock_uipc_send_fail_once = 1;
    g_mock_now_ms += 120u;
    push_pcm16_packets(4u, &seq, 0u, 8192);
    CHECK(bt_mic_worker_step(&io, sc) == 1, "worker handles PCM16 + TX congestion cleanly");
    CHECK(g_mock_uipc_ioctl_tx_arm == 1, "UIPC_Ioctl(REQ_TX_READY=7) called on congestion");
    CHECK(g_mock_gki_allocs == g_mock_gki_frees, "0 leaked GKI buffers after congested TX");

    /* Simulate av-cam.bin consuming slots + check HUD mirrors slots_injected & live peak! */
    g_mock_mbox.bt_rp = g_mock_mbox.bt_wp;
    g_mock_mbox.slots_injected = 42u;
    bt_set(BT_MODE_ON_12DB);
    bt_commit(BTM_ALIASES[BT_MODE_ON_12DB]);
    push_pcm16_packets(4u, &seq, 0u, 16384);
    CHECK(bt_mic_worker_step(&io, sc) == 1, "worker switches cleanly to +12dB live");
    CHECK(g_mock_mbox.gain_q8 == BTAB_GAIN_12DB_Q8, "live gain switch to +12 dB (1024)");
    CHECK(g_test_bt_data.hud.state == BTMC_STATE_STREAMING && g_test_bt_data.hud.gain_db == 12u,
          "HUD reports STREAMING +12 dB");
    CHECK(g_test_bt_data.hud.slots_injected == 42u && g_test_bt_data.hud.peak_q15 >= 16000u,
          "HUD mirrors av-cam.bin slots_injected & live peak_q15");

    /* Step 4: Explicit Row 4 ("Force Unpair & Heal") while streaming -> immediate BSA_SecRemoveDevice! */
    bt_set(BT_MODE_FORCE_HEAL);
    bt_commit(BTM_ALIASES[BT_MODE_FORCE_HEAL]);
    CHECK(bt_mic_worker_step(&io, sc) == 1, "worker executes Row 4 Force Unpair & Heal");
    CHECK(g_mock_sec_remove_calls == 2, "Row 4 invoked BSA_SecRemoveDevice immediately");
    CHECK(g_mock_mbox.bt_enable == 0u, "bt_enable disarmed during force heal (zero-glitch stock fallback)");
    CHECK(g_test_bt_data.heals_total == 2u, "heals_total == 2");

    /* Step 5: Clean Off / L38 shutdown -> bt_enable==0, BSA teardown, DMM freed, scratch freed! */
    bt_set(BT_MODE_OFF);
    bt_commit(BTM_ALIASES[BT_MODE_OFF]);
    CHECK(bt_mic_worker_step(&io, sc) == 0, "worker exits cleanly on Off");
    bt_bsa_teardown_all(&io);
    bt_avcam_release(&io);
    bt_publish_hud_telemetry(&io, sc, BT_MODE_OFF);
    bt_host_free_scratch(sc);

    CHECK(g_mock_mbox.bt_enable == 0u && g_mock_mbox.bt_ring_phys == 0ULL, "av-cam mailbox cleanly disarmed");
    CHECK(g_mock_dg_disable_calls == 1 && g_mock_mgt_close_calls == 1, "BSA DG disabled & owned MGT closed");
    CHECK(g_dmm_allocs == g_dmm_frees && g_dmm_allocs == 1, "DMM alloc == free (0 leak!)");
    CHECK(g_scratch_allocs == g_scratch_frees && g_scratch_allocs == 1, "Scratch alloc == free (0 leak!)");
    CHECK(g_test_bt_data.hud.state == BTMC_STATE_OFF, "HUD reset cleanly to OFF");

    /* 3. Verify BSA_ERR_ALREADY_CONNECTED (0x73) reuses Sony's shared MGT session & NEVER closes it! */
    reset_env();
    g_mock_mgt_open_rc = BSA_ERR_ALREADY_CONNECTED;
    bt_set(BT_MODE_ON_0DB);
    bt_commit(BTM_ALIASES[BT_MODE_ON_0DB]);
    sc = bt_host_alloc_scratch();
    btm_receiver_init(&sc->rx, BTM_DEFAULT_TARGET_FRAMES);
    memset(&io, 0, sizeof(io));
    io.devmem_fd = -1;
    CHECK(bt_mic_worker_step(&io, sc) == 1, "worker reuses existing Sony MGT session on 0x73");
    CHECK(io.mgt_open == 1 && io.mgt_owned == 0 && io.dg_listening == 1, "mgt_owned==0, SPP listening");
    bt_bsa_teardown_all(&io);
    bt_host_free_scratch(sc);
    CHECK(g_mock_mgt_close_calls == 0 && g_mock_dg_disable_calls == 1,
          "0x73 shared MGT session NOT closed on teardown (Sony Creators App / RMT-P1BT preserved!)");

    printf("ALL %d/%d BT_MIC_C2_V1 UNIT & INTEGRATION ASSERTIONS PASSED (%d failed)\n",
           g_pass, g_pass + g_fail, g_fail);
    return g_fail ? 1 : 0;
}
