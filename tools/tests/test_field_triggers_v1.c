/*
 * test_field_triggers_v1.c — Host x86_64 & WSL2 QEMU AArch64 Unit Tests
 *                            for Wave 36 Module 1 (`field_triggers_c2_v1`)
 */
#ifndef HOST_TEST
#define HOST_TEST 1
#endif
#define UXMB_HOST_HOOK 1

#include <stdio.h>
#include <string.h>
#include <stdint.h>

struct natv_bus;
extern volatile struct natv_bus g_mock_natv;
#define NATV_HOST_BUS_PTR (&g_mock_natv)

#include "field_triggers_block.c"

/* Host mock state */
struct ftrig_data g_ftrig_host_data;
volatile struct natv_bus g_mock_natv;
static volatile struct ux_toast_bus g_mock_uxmb;
static struct ft_roi_scratch g_mock_scratch;

static u32  g_sid        = 4u;  /* LCD Live View */
static u32  g_sysmode    = FTRIG_SYSMODE_STILLS;
static u32  g_rec_active = 0u;
static u32  g_still_busy = 0u;
static u32  g_af_lock    = FTRIG_AF_CLEAR;
static u32  g_focus_mode = 0u;  /* AF-S */
static u32  g_mic[4]     = { 2u, 2u, 2u, 2u };
static u8   g_next_roi[FTRIG_ROI_PIXELS];
static int  g_roi_ok     = 1;
static u32  g_s2_fires   = 0u;
static u32  g_rec_fires  = 0u;
static u32  g_toast_cnt  = 0u;
static char g_last_toast[48];

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_mock_uxmb;
}
u32  ftrig_host_active_sid(void)   { return g_sid; }
u32  ftrig_host_sysmode(void)      { return g_sysmode; }
u32  ftrig_host_rec_active(void)   { return g_rec_active; }
u32  ftrig_host_still_busy(void)   { return g_still_busy; }
u32  ftrig_host_af_lock(void)      { return g_af_lock; }
u32  ftrig_host_focus_mode(void)   { return g_focus_mode; }
void ftrig_host_mic_meters(u32 *c1l, u32 *c2l, u32 *c1p, u32 *c2p) {
    *c1l = g_mic[0]; *c2l = g_mic[1]; *c1p = g_mic[2]; *c2p = g_mic[3];
}
int  ftrig_host_fire_s2(void)      { g_s2_fires++;  return 1; }
int  ftrig_host_toggle_rec(void)   { g_rec_fires++; return 1; }
int  ftrig_host_capture_roi(u8 *out) {
    if (!g_roi_ok) return 0;
    memcpy(out, g_next_roi, FTRIG_ROI_PIXELS);
    return 1;
}
void ftrig_host_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    (void)prio; (void)accent; (void)dur_ms;
    g_toast_cnt++;
    strncpy(g_last_toast, msg, sizeof(g_last_toast) - 1u);
    g_last_toast[sizeof(g_last_toast) - 1u] = '\0';
}
void ftrig_host_sleep_ms(u32 ms) { (void)ms; }

/* Mock Ver. 2.01 4-arg OSAL key mailbox ABI test hooks */
static u32   g_osal_buf[8];
static u32   g_osal_alloc_qid = 0u, g_osal_alloc_sz = 0u, g_osal_alloc_wait = 0u;
static u32   g_osal_snd_qid   = 0u, g_osal_free_qid = 0u;
static void *g_osal_snd_ptr   = NULL, *g_osal_free_ptr = NULL;
static u32   g_osal_free_cnt  = 0u;
static int   g_osal_snd_rc    = 0;

static int mock_osal_valloc(ft_u32 qid, void **out_msg, ft_u32 size, ft_u32 wait) {
    g_osal_alloc_qid  = qid;
    g_osal_alloc_sz   = size;
    g_osal_alloc_wait = wait;
    if (!out_msg) return -1;
    memset(g_osal_buf, 0xAA, sizeof(g_osal_buf));
    *out_msg = (void *)g_osal_buf;
    return 0;
}
static int mock_osal_snd(ft_u32 qid, void *msg) {
    g_osal_snd_qid = qid;
    g_osal_snd_ptr = msg;
    return g_osal_snd_rc;
}
static int mock_osal_free(ft_u32 qid, void *msg) {
    g_osal_free_qid = qid;
    g_osal_free_ptr = msg;
    g_osal_free_cnt++;
    return 0;
}

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%d]: %s\n", __LINE__, (msg)); } \
} while (0)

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

static void reset_env(void) {
    memset(&g_ftrig_host_data, 0, sizeof(g_ftrig_host_data));
    memset((void *)&g_mock_natv, 0, sizeof(g_mock_natv));
    memset((void *)&g_mock_uxmb, 0, sizeof(g_mock_uxmb));
    memset(&g_mock_scratch, 0, sizeof(g_mock_scratch));
    memset(g_next_roi, 64, sizeof(g_next_roi));
    g_sid = 4u;
    g_sysmode = FTRIG_SYSMODE_STILLS;
    g_rec_active = 0u;
    g_still_busy = 0u;
    g_af_lock = FTRIG_AF_CLEAR;
    g_focus_mode = 0u;
    g_mic[0] = g_mic[1] = g_mic[2] = g_mic[3] = 2u;
    g_roi_ok = 1;
    g_s2_fires = 0u;
    g_rec_fires = 0u;
    g_toast_cnt = 0u;
    g_last_toast[0] = '\0';
}

static void fill_checker_roi(u8 *dst, u8 lo, u8 hi, u32 cell) {
    for (u32 y = 0u; y < FTRIG_ROI_H; y++) {
        for (u32 x = 0u; x < FTRIG_ROI_W; x++) {
            dst[y * FTRIG_ROI_W + x] = (((x / cell) + (y / cell)) & 1u) ? hi : lo;
        }
    }
}

int main(void) {
    /* 1. Donor leaf 0x007F raw idx60 mapping & menu callback transitions (6/6 rows!) */
    reset_env();
    CHECK(ftrig_avail() == 0u, "avail == 0 (ENABLED)");
    CHECK(ftrig_cond() == 1u,  "cond == 1 (VISIBLE)");
    CHECK(ftrig_get() == 0u,   "initial get == 0");
    static const u32 exp_raw[6] = { 0u, 1u, 2u, 3u, 4u, 6u };
    for (u32 r = 0u; r < FTRIG_NROWS; r++) {
        CHECK(ftrig_mode_to_raw(r) == exp_raw[r], "mode_to_raw");
        CHECK(ftrig_raw_to_mode(exp_raw[r]) == r, "raw_to_mode");
        CHECK(ftrig_set(exp_raw[r]) == 1u,        "set returns 1");
        CHECK(ftrig_get() == exp_raw[r],          "staged get matches raw");
        CHECK(ftrig_commit(FTRIG_ALIASES[r]) == 1u, "commit returns 1");
        CHECK(ftrig_get() == exp_raw[r],          "committed get matches raw");
    }
    CHECK(g_mock_uxmb.magic == UXMB_MAGIC && g_mock_uxmb.write_seq >= 6u, "UXMB toasts posted");

    /* 2. Trap Focus Single: ONLY PRM 0x252 == 1 (CMP) fires; NEVER 4=UNFOCUSING, 2, 3, 0! */
    reset_env();
    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_TRAP_SINGLE]) == 1u, "arm Trap Single");
    static const u32 bad_af[4] = { FTRIG_AF_CLEAR, FTRIG_AF_ALERT, FTRIG_AF_FOCUSING, FTRIG_AF_UNFOCUSING };
    for (u32 i = 0u; i < 4u; i++) {
        g_af_lock = bad_af[i];
        CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_NONE,
              "non-CMP AF states NEVER trigger (incl. 4=UNFOCUSING)");
    }
    CHECK(g_s2_fires == 0u, "0 shots on non-CMP");

    /* Lock CMP (1) -> fires exactly 1 shot, does NOT re-fire while held! */
    g_af_lock = FTRIG_AF_LOCKED_CMP;
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_FIRE_S2, "CMP fires 1st shot");
    CHECK(g_s2_fires == 1u, "s2_fires == 1");
    for (int k = 0; k < 10; k++) {
        CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_NONE, "single holds after 1 shot");
    }
    /* Brief defocus (< 150 ms) must NOT re-arm! */
    g_af_lock = FTRIG_AF_UNFOCUSING;
    for (int k = 0; k < 10; k++) (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u); /* 100 ms */
    g_af_lock = FTRIG_AF_LOCKED_CMP;
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_NONE, "<150ms defocus does NOT re-arm");
    /* Full >= 150 ms defocus DOES re-arm! */
    g_af_lock = FTRIG_AF_CLEAR;
    for (int k = 0; k < 15; k++) (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u); /* 150 ms */
    g_af_lock = FTRIG_AF_LOCKED_CMP;
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_FIRE_S2, ">=150ms defocus re-arms cleanly");
    CHECK(g_s2_fires == 2u, "s2_fires == 2");

    /* 3. Menu / Playback / Movie REC strict disarm interlock! */
    g_af_lock = FTRIG_AF_CLEAR;
    for (int k = 0; k < 16; k++) (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u);
    g_af_lock = FTRIG_AF_LOCKED_CMP;
    g_sid = 0x02E1u; /* Menu open */
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_NONE, "blocked while Menu open");
    CHECK(g_ftrig_host_data.disarmed_why == FTRIG_DISARM_MENU, "disarmed_why == MENU");
    g_sid = 4u; g_sysmode = FTRIG_SYSMODE_PLAYBACK;
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_NONE, "blocked in Playback");
    g_sysmode = FTRIG_SYSMODE_STILLS; g_rec_active = 1u;
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_NONE, "blocked in Movie REC");
    CHECK(g_s2_fires == 2u, "0 accidental fires under Menu/Playback/REC");

    /* 4. Trap Focus Burst: fires continuously while locked, strictly capped at <= 20 shots! */
    reset_env();
    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_TRAP_BURST]) == 1u, "arm Trap Burst");
    g_af_lock = FTRIG_AF_LOCKED_CMP;
    for (int k = 0; k < 35; k++) {
        (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u);
    }
    CHECK(g_s2_fires == FTRIG_TRAP_BURST_MAX, "Trap Burst capped strictly at 20 shots");

    /* 5. Optional MF Sharpness Peak Trap Focus */
    reset_env();
    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_TRAP_SINGLE]) == 1u, "arm MF Trap");
    g_focus_mode = FTRIG_FMODE_MF;
    g_af_lock = FTRIG_AF_CLEAR;
    memset(g_next_roi, 100, sizeof(g_next_roi)); /* soft/flat */
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_NONE, "MF flat no fire");
    fill_checker_roi(g_next_roi, 30u, 220u, 2u); /* crisp focus peak */
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_FIRE_S2, "MF sharp peak fires S2");

    /* 6. Motion Auto-Capture: settles on tripod, fires when subject enters, honors 1.0 s cooldown */
    reset_env();
    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_MOTION]) == 1u, "arm Motion");
    memset(g_next_roi, 80, sizeof(g_next_roi));
    for (int k = 0; k < 12; k++) {
        CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 25u) == FTRIG_ACT_NONE, "static tripod 0 fires");
    }
    fill_checker_roi(g_next_roi, 20u, 210u, 4u); /* subject enters frame */
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 25u) == FTRIG_ACT_FIRE_S2, "motion triggers S2");
    CHECK(g_s2_fires == 1u, "motion shot 1");
    /* Immediate frame change within 1.0 s cooldown must NOT re-fire! */
    memset(g_next_roi, 200, sizeof(g_next_roi));
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 25u) == FTRIG_ACT_NONE, "1.0s cooldown suppresses");
    for (int k = 0; k < 40; k++) {
        (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 25u); /* advance 1000 ms */
    }
    fill_checker_roi(g_next_roi, 10u, 230u, 4u);
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 25u) == FTRIG_ACT_FIRE_S2, "post-cooldown motion fires");
    CHECK(g_s2_fires == 2u, "motion shot 2");

    /* 7. Lightning Flash-Spike Trigger (delta >= +48 over adaptive baseline) */
    reset_env();
    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_LIGHTNING]) == 1u, "arm Lightning");
    memset(g_next_roi, 30, sizeof(g_next_roi)); /* dark night sky */
    for (int k = 0; k < 8; k++) {
        CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_NONE, "night baseline 0 fires");
    }
    /* Sub-threshold +30 drift must NOT fire */
    memset(g_next_roi, 60, sizeof(g_next_roi));
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_NONE, "+30 luma < +48 no fire");
    /* Lightning strike (+120 spike!) fires instantly without polluting baseline */
    memset(g_next_roi, 160, sizeof(g_next_roi));
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_FIRE_S2, "lightning >= +48 fires instant S2");
    CHECK(g_ftrig_host_data.lightning.base_q8 >> 8u < 45u, "flash frame did not contaminate baseline");

    /* 8. Audio Clap Trigger: Stills S2 + 1.5 s debounce + Movie REC toggle */
    reset_env();
    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_AUDIO_CLAP]) == 1u, "arm Audio Clap");
    g_mic[0] = g_mic[1] = g_mic[2] = g_mic[3] = 3u; /* quiet room (-39 dBFS) */
    for (int k = 0; k < 25; k++) {
        CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_NONE, "ambient floor no fire");
    }
    /* Hand clap spike to step 14 (-6 dBFS) in Stills -> fires S2! */
    g_mic[0] = 14u; g_mic[2] = 15u;
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_FIRE_S2, "clap fires Stills S2");
    CHECK(g_s2_fires == 1u, "clap S2 == 1");
    /* Echo clap within 1.5 s debounce must NOT re-fire! */
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_NONE, "1.5s debounce blocks echo");
    /* Switch to Movie mode, wait 1.5 s, clap -> toggles Movie REC! */
    g_sysmode = FTRIG_SYSMODE_MOVIE;
    g_mic[0] = g_mic[1] = g_mic[2] = g_mic[3] = 3u;
    for (int k = 0; k < 155; k++) (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u);
    g_mic[1] = 15u; g_mic[3] = 15u;
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_TOGGLE_REC, "clap toggles Movie REC");
    CHECK(g_rec_fires == 1u, "rec_fires == 1");

    /* 9. Exact Ver. 2.01 4-arg OSAL key mailbox ABI + leak-free error path verification */
    g_osal_free_cnt = 0u; g_osal_snd_rc = 0; g_osal_snd_ptr = NULL; g_osal_free_ptr = NULL;
    CHECK(ftrig_osal_send_key_pulse(mock_osal_valloc, mock_osal_snd, mock_osal_free,
                                    FTRIG_KEY_TACT_STARTSTOP, 1u) == 1, "OSAL key press succeeds");
    CHECK(g_osal_alloc_qid  == FTRIG_OSAL_KEY_MBX, "osal_valloc arg0 qid == 0x005503E0");
    CHECK(g_osal_alloc_sz   == 0x20u,              "osal_valloc arg2 size == 0x20");
    CHECK(g_osal_alloc_wait == 1u,                 "osal_valloc arg3 wait == 1");
    CHECK(g_osal_snd_qid    == FTRIG_OSAL_KEY_MBX && g_osal_snd_ptr == (void *)g_osal_buf, "osal_snd_msg args exact");
    CHECK(g_osal_buf[0] == FTRIG_KEY_TACT_STARTSTOP && g_osal_buf[2] == 1u && g_osal_buf[1] == 0u, "OSAL msg payload press");
    CHECK(g_osal_free_cnt == 0u, "no premature free on snd success");

    /* Send error MUST call osal_free_msg(FTRIG_OSAL_KEY_MBX, msg) so zero OSAL blocks leak! */
    g_osal_snd_rc = -1;
    CHECK(ftrig_osal_send_key_pulse(mock_osal_valloc, mock_osal_snd, mock_osal_free,
                                    FTRIG_KEY_TACT_STARTSTOP, 0u) == 0, "OSAL send error returns 0");
    CHECK(g_osal_free_cnt == 1u && g_osal_free_qid == FTRIG_OSAL_KEY_MBX && g_osal_free_ptr == (void *)g_osal_buf,
          "osal_free_msg called on send error (0 leaks!)");
    CHECK(g_osal_buf[0] == FTRIG_KEY_TACT_STARTSTOP && g_osal_buf[2] == 0u, "OSAL msg payload release");

    /* 10. Clean L38 Put-Back Teardown */
    ftrig_putback();
    CHECK(g_ftrig_host_data.shutdown == 1u && g_ftrig_host_data.ui_mode == FTRIG_MODE_OFF, "putback cleanly disarms");
    CHECK(g_ftrig_host_data.hud.magic == FTRIG_MAGIC && g_ftrig_host_data.hud.armed == 0u, "HUD synced off");
    CHECK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_FIELD_TRIG) == NULL, "putback cleared NATV card & pill");

    /* 11. Wave 41 NATV Unified Reticle Card, Live Meter/Threshold, [L/R] Sens, [MENU] BG Pill & Teardown */
    reset_env();
    static const char *const k_mode_tags[5] = { "TRAP", "TRAP", "MOTION", "LIGHTNING", "CLAP" };
    for (u32 m = 1u; m < FTRIG_NROWS; m++) {
        CHECK(ftrig_commit(FTRIG_ALIASES[m]) == 1u, "NATV commit armed mode");
        CHECK(g_mock_natv.magic == NATV_MAGIC && g_mock_natv.card.seq > 0u, "NATV reticle card published");
        CHECK(g_mock_natv.card.src_id == NATV_SRC_FIELD_TRIG, "NATV src_id == NATV_SRC_FIELD_TRIG");
        CHECK(g_mock_natv.card.kind == NATV_KIND_RETICLE_METER, "NATV kind == NATV_KIND_RETICLE_METER");
        CHECK(g_mock_natv.card.accent == NATV_ACCENT_GOLD, "NATV accent == GOLD");
        CHECK(g_mock_natv.card.flags == (NATV_F_DISMISS_MENU | NATV_F_CAPTURE_LR | NATV_F_AUTO_HIDE_REC),
              "NATV flags match reticle contract");
        CHECK(strstr((const char *)g_mock_natv.card.title, k_mode_tags[m - 1u]) != NULL, "NATV title has active mode");
        CHECK(strcmp((const char *)g_mock_natv.card.hints, "[L/R] SENS  [MENU] BG") == 0, "NATV hints exact");
        CHECK(check_pure_ascii_v(g_mock_natv.card.title, NATV_TITLE_CAP) &&
              check_pure_ascii_v(g_mock_natv.card.line1, NATV_LINE_CAP) &&
              check_pure_ascii_v(g_mock_natv.card.line2, NATV_LINE_CAP) &&
              check_pure_ascii_v(g_mock_natv.card.line3, NATV_LINE_CAP) &&
              check_pure_ascii_v(g_mock_natv.card.hints, NATV_HINTS_CAP), "NATV card strings pure 7-bit ASCII");
    }

    /* Live Motion signal meter, threshold tick, [LEFT]/[RIGHT] sensitivity clamp & shot counter */
    reset_env();
    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_MOTION]) == 1u, "NATV arm Motion");
    memset(g_next_roi, 80, sizeof(g_next_roi));
    for (int k = 0; k < 10; k++) (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 25u);
    u32 thr_def = g_mock_natv.card.meter_aux;
    CHECK(g_ftrig_host_data.sens_level == FTRIG_SENS_DEFAULT && thr_def == 43u, "Motion default sens=5 -> thr=43");
    CHECK(g_mock_natv.card.meter_l == 0u && g_mock_natv.card.prog_cur == 0u, "Static motion meter_l=0, shots=0");

    /* [RIGHT] increases sensitivity (lowers threshold tick meter_aux immediately) */
    CHECK(natv_push_action(&g_mock_natv, NATV_SRC_FIELD_TRIG, NATV_KEY_RIGHT) > 0u, "push RIGHT");
    (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 25u);
    CHECK(g_ftrig_host_data.sens_level == 6u && g_mock_natv.card.meter_aux < thr_def,
          "RIGHT increases sens & lowers meter_aux threshold");
    CHECK(strstr((const char *)g_mock_natv.card.line2, "SENS 6/10") != NULL, "line2 shows SENS 6/10");

    /* Repeated [RIGHT] clamps cleanly at FTRIG_SENS_MAX (10) */
    for (int k = 0; k < 8; k++) {
        (void)natv_push_action(&g_mock_natv, NATV_SRC_FIELD_TRIG, NATV_KEY_RIGHT);
        (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 25u);
    }
    CHECK(g_ftrig_host_data.sens_level == FTRIG_SENS_MAX && g_mock_natv.card.meter_aux == 12u,
          "RIGHT clamped at sens=10 (thr=12)");

    /* Repeated [LEFT] clamps cleanly at FTRIG_SENS_MIN (1) */
    for (int k = 0; k < 12; k++) {
        (void)natv_push_action(&g_mock_natv, NATV_SRC_FIELD_TRIG, NATV_KEY_LEFT);
        (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 25u);
    }
    CHECK(g_ftrig_host_data.sens_level == FTRIG_SENS_MIN && g_mock_natv.card.meter_aux == 68u,
          "LEFT clamped at sens=1 (thr=68)");
    CHECK(strstr((const char *)g_mock_natv.card.line2, "SENS 1/10") != NULL, "line2 shows SENS 1/10");

    /* High-sensitivity Lightning test: +25 spike fires at sens=10 (thr=18) */
    reset_env();
    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_LIGHTNING]) == 1u, "NATV arm Lightning");
    memset(g_next_roi, 30, sizeof(g_next_roi));
    for (int k = 0; k < 6; k++) (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u);
    for (int k = 0; k < 5; k++) {
        (void)natv_push_action(&g_mock_natv, NATV_SRC_FIELD_TRIG, NATV_KEY_RIGHT);
        (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u);
    }
    CHECK(g_ftrig_host_data.sens_level == 10u && g_mock_natv.card.meter_aux == 18u, "Lightning sens=10 -> thr=18");
    memset(g_next_roi, 55, sizeof(g_next_roi)); /* +25 delta >= 18 at sens=10 */
    CHECK(ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u) == FTRIG_ACT_FIRE_S2,
          "Lightning +25 fires S2 at live high sensitivity");
    CHECK(g_mock_natv.card.prog_cur == 1u && g_mock_natv.card.meter_l >= g_mock_natv.card.meter_aux &&
          strstr((const char *)g_mock_natv.card.line3, "SHOTS: 1") != NULL,
          "NATV card updated live meter_l & shot counter");

    /* [MENU] minimizes reticle card to corner pill "TRIG ARMED" (NATV_PF_SHOW_REC) */
    (void)natv_clear_card(&g_mock_natv, NATV_SRC_FIELD_TRIG); /* menu_icons_ux NATV_F_DISMISS_MENU contract */
    CHECK(natv_push_action(&g_mock_natv, NATV_SRC_FIELD_TRIG, NATV_KEY_MENU) > 0u, "push MENU");
    memset(g_next_roi, 30, sizeof(g_next_roi));
    (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u);
    CHECK(g_mock_natv.card.seq == 0u, "MENU leaves reticle card closed");
    const volatile struct natv_pill *fp = find_natv_pill(NATV_SRC_FIELD_TRIG);
    CHECK(fp != NULL && fp->accent == NATV_ACCENT_GOLD && fp->flags == NATV_PF_SHOW_REC &&
          strcmp((const char *)fp->text, "TRIG ARMED") == 0 && check_pure_ascii_v(fp->text, NATV_PILL_TEXT_CAP),
          "MENU published GOLD corner pill 'TRIG ARMED' with NATV_PF_SHOW_REC");

    /* Subsequent background ticks keep card hidden and pill active */
    (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u);
    CHECK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_FIELD_TRIG) != NULL,
          "BG armed tick preserves pill and does not re-open card");

    /* Re-selecting a non-Off row re-opens reticle card and clears corner pill (no stale MENU replay!) */
    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_AUDIO_CLAP]) == 1u, "re-select Audio Clap");
    CHECK(g_mock_natv.card.seq > 0u && g_mock_natv.card.kind == NATV_KIND_RETICLE_METER &&
          strstr((const char *)g_mock_natv.card.title, "CLAP") != NULL &&
          find_natv_pill(NATV_SRC_FIELD_TRIG) == NULL,
          "re-selecting non-Off row re-opens reticle card & clears pill");
    (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u);
    CHECK(g_mock_natv.card.seq > 0u && find_natv_pill(NATV_SRC_FIELD_TRIG) == NULL,
          "stale MENU action is NOT replayed after re-open");

    /* Row 0 Off clears BOTH active card AND active pill */
    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_OFF]) == 1u, "Row 0 Off from card");
    CHECK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_FIELD_TRIG) == NULL, "Row 0 Off cleared card");

    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_TRAP_SINGLE]) == 1u, "re-arm Trap Single for pill clear test");
    (void)natv_push_action(&g_mock_natv, NATV_SRC_FIELD_TRIG, NATV_KEY_MENU);
    (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 10u);
    CHECK(find_natv_pill(NATV_SRC_FIELD_TRIG) != NULL && g_mock_natv.card.seq == 0u, "minimized to pill");
    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_OFF]) == 1u, "Row 0 Off from pill");
    CHECK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_FIELD_TRIG) == NULL, "Row 0 Off cleared pill");

    /* L38 ftrig_putback() clears BOTH active card AND active pill */
    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_TRAP_BURST]) == 1u, "re-arm Trap Burst for L38 card clear");
    CHECK(g_mock_natv.card.seq > 0u, "card open before putback");
    ftrig_putback();
    CHECK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_FIELD_TRIG) == NULL, "L38 putback cleared card");

    CHECK(ftrig_commit(FTRIG_ALIASES[FTRIG_MODE_MOTION]) == 1u, "re-arm Motion for L38 pill clear");
    (void)natv_push_action(&g_mock_natv, NATV_SRC_FIELD_TRIG, NATV_KEY_MENU);
    (void)ft_worker_step_once(&g_ftrig_host_data, &g_mock_scratch, 25u);
    CHECK(find_natv_pill(NATV_SRC_FIELD_TRIG) != NULL, "pill active before putback");
    ftrig_putback();
    CHECK(g_mock_natv.card.seq == 0u && find_natv_pill(NATV_SRC_FIELD_TRIG) == NULL, "L38 putback cleared pill");

#if defined(__aarch64__)
    printf("TARGET=AArch64 field_triggers_v1: %d passed, %d failed\n", g_pass, g_fail);
#else
    printf("TARGET=x86_64 field_triggers_v1: %d passed, %d failed\n", g_pass, g_fail);
#endif
    return (g_fail == 0) ? 0 : 1;
}
