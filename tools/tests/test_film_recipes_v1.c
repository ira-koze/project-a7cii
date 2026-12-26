/*
 * test_film_recipes_v1.c — Comprehensive Host C Unit Tests for `film_recipes_c2_v1`
 *
 * Tests:
 *   1. All 10 recipes (Off + 9 curated recipes) exact coupling & unified toast
 *   2. Strict execution ordering (Film Roll BEFORE Creative Look)
 *   3. Snapshot on first activation (0 -> A), preservation across A -> B -> C, exact restore on 0
 *   4. Idempotent Off -> Off (0 spurious peer commits)
 *   5. Stills (sm=2) vs Movie (sm=3) graceful degradation (FX/XPAN skipped in Movie)
 *   6. Playback (sm=4) & Active Recording (rec=1) safety guards
 *   7. Missing-peer resilience (--no-film-rolls, --no-stills-fx, --no-xpan, all absent)
 *   8. Creative Look inhibited (Picture Profile active) & Custom WB (mode 13..15) preservation
 *   9. WB Shift A-B/G-M clamping (±7000) & Sony UI step quantization (500 / 250)
 *  10. Atomic busy-lock contention, staged rec_set/rec_get, and invalid alias guard
 */
#define HOST_TEST 1
#define UXMB_HOST_HOOK 1

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned int g_checks = 0u;
#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)
#ifdef assert
#undef assert
#endif
#define assert(cond) CHECK(cond)

struct natv_bus;
static struct natv_bus *g_rec_natv_bus_ptr = NULL;
#define NATV_HOST_BUS_PTR (g_rec_natv_bus_ptr)

#include "film_recipes_block.c"

struct data g_host_data;
static struct natv_bus g_rec_natv_bus;

/* Wave 23 UXMB v1 test bus (enabled selectively in Wave 23 tests; disabled keeps legacy fallback tests 100% intact) */
static struct ux_toast_bus g_ux_bus;
static int g_uxmb_enabled = 0;

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return g_uxmb_enabled ? &g_ux_bus : NULL;
}

/* Optional real-appFw CL prologue backing for W23-P1 test */
static u8 *g_sim_appfw_cl = NULL;

/* Simulated camera & peer module state */
static u32 g_sm = 2u;
static u32 g_rec = 0u;

static int g_has_roll = 1;
static int g_has_sfx  = 1;
static int g_has_xpan = 1;
static int g_roll_fail = 0;

static u32 g_roll = 0u, g_roll_ok = 0u;
static u32 g_sfx  = 0u, g_sfx_commits = 0u;
static u32 g_xpan = 0u, g_xpan_ok = 0u;

static u32 g_cl = 0u, g_cl_inh = 0u;
static u32 g_log_movie = 0u, g_log_still = 0u;
static u32 g_cl_ipc_pushes = 0u;
static u32 g_wb_mode = 0u;
static u32 g_wb_kelvin = 5500u;
static s32 g_wb_per_ab[16];
static s32 g_wb_per_gm[16];
static s32 g_wb_act_ab = 0;
static s32 g_wb_act_gm = 0;
static u32 g_wb_writes = 0u;
static u32 g_wb_mk_writes = 0u;

static char g_last_toast[64];
static u32  g_last_toast_accent = 0u;
static u32  g_last_toast_dur = 0u;
static u32  g_toast_count = 0u;

/* Event sequence log to assert strict ordering */
static int g_seq = 0;
static int g_seq_roll = 0;
static int g_seq_cl   = 0;
static int g_seq_wb   = 0;
static int g_seq_sfx  = 0;
static int g_seq_xpan = 0;
static int g_seq_toast = 0;

static void reset_env(void) {
    memset(&g_host_data, 0, sizeof(g_host_data));
    g_sm = 2u;
    g_rec = 0u;
    g_has_roll = 1;
    g_has_sfx  = 1;
    g_has_xpan = 1;
    g_roll_fail = 0;
    g_roll = 0u; g_roll_ok = 0u;
    g_sfx  = 0u; g_sfx_commits = 0u;
    g_xpan = 0u; g_xpan_ok = 0u;
    g_cl = 0u; g_cl_inh = 0u;
    g_log_movie = 0u; g_log_still = 0u;
    g_cl_ipc_pushes = 0u;
    g_wb_mode = 0u;
    g_wb_kelvin = 5500u;
    memset(g_wb_per_ab, 0, sizeof(g_wb_per_ab));
    memset(g_wb_per_gm, 0, sizeof(g_wb_per_gm));
    g_wb_act_ab = 0;
    g_wb_act_gm = 0;
    g_wb_writes = 0u;
    g_wb_mk_writes = 0u;
    g_last_toast[0] = '\0';
    g_last_toast_accent = 0u;
    g_last_toast_dur = 0u;
    g_toast_count = 0u;
    memset(&g_ux_bus, 0, sizeof(g_ux_bus));
    g_uxmb_enabled = 0;
    memset(&g_rec_natv_bus, 0, sizeof(g_rec_natv_bus));
    g_rec_natv_bus_ptr = &g_rec_natv_bus;
    g_sim_appfw_cl = NULL;
    g_seq = g_seq_roll = g_seq_cl = g_seq_wb = g_seq_sfx = g_seq_xpan = g_seq_toast = 0;
}

u32 host_sysmode(void)    { return g_sm; }
u32 host_rec_status(void) { return g_rec; }
u32 host_log_on(u32 sm)   { return (sm == 3u) ? (g_log_movie != 0u ? 1u : 0u) : (sm == 2u ? (g_log_still != 0u ? 1u : 0u) : 0u); }
u32 host_label_init(void) { g_host_data.label_id = 0x01000100u; return 1u; }

int host_peer_roll_get(u32 *out_roll, u32 *out_ok_cnt) {
    if (!g_has_roll) return 0;
    *out_roll = g_roll;
    *out_ok_cnt = g_roll_ok;
    return 1;
}

u32 host_peer_roll_commit(u32 alias) {
    assert(g_has_roll);
    g_seq_roll = ++g_seq;
    if (g_roll_fail) return 0u;
    for (u32 i = 0u; i < 3u; i++) {
        if (PEER_FR_ALIASES[i] == alias) {
            g_roll = i;
            g_roll_ok++;
            return 1u;
        }
    }
    assert(0 && "invalid film roll alias");
    return 0u;
}

int host_peer_sfx_get(u32 *out_sfx, u32 *out_commits) {
    if (!g_has_sfx) return 0;
    *out_sfx = g_sfx;
    *out_commits = g_sfx_commits;
    return 1;
}

u32 host_peer_sfx_commit(u32 alias) {
    assert(g_has_sfx);
    assert(g_sm == 2u && "stills_fx must only be invoked in Stills mode!");
    g_seq_sfx = ++g_seq;
    for (u32 i = 0u; i < 7u; i++) {
        if (PEER_SFX_ALIASES[i] == alias) {
            g_sfx = i;
            g_sfx_commits++;
            return 1u;
        }
    }
    assert(0 && "invalid stills_fx alias");
    return 0u;
}

int host_peer_xpan_get(u32 *out_xpan, u32 *out_ok_cnt) {
    if (!g_has_xpan) return 0;
    *out_xpan = g_xpan;
    *out_ok_cnt = g_xpan_ok;
    return 1;
}

u32 host_peer_xpan_commit(u32 alias) {
    assert(g_has_xpan);
    assert(g_sm == 2u && "xpan_stills must only be invoked in Stills mode!");
    g_seq_xpan = ++g_seq;
    for (u32 i = 0u; i < 3u; i++) {
        if (PEER_XPAN_ALIASES[i] == alias) {
            g_xpan = i;
            g_xpan_ok++;
            return 1u;
        }
    }
    assert(0 && "invalid xpan alias");
    return 0u;
}

int host_cl_read(u32 *out_cl, u32 *out_inh) {
    if (g_sim_appfw_cl != NULL) {
        return cl_read_ram_at((u64)(uintptr_t)g_sim_appfw_cl, out_cl, out_inh);
    }
    *out_cl = g_cl;
    *out_inh = g_cl_inh;
    return 1;
}

int host_cl_write_ram(u32 cl_val, u32 log_on) {
    assert(g_cl_inh == 0u);
    assert(cl_val <= 18u && cl_val != 16u);
    g_seq_cl = ++g_seq;
    g_cl = cl_val;
    if (log_on == 0u) g_cl_ipc_pushes++;
    return 1;
}

int host_wb_read(u32 *out_mode, s32 *out_ab, s32 *out_gm, u32 *out_kelvin) {
    *out_mode = g_wb_mode;
    *out_kelvin = g_wb_kelvin;
    if (g_wb_mode > REC_WB_STD_MAX) return 0;
    *out_ab = g_wb_per_ab[g_wb_mode];
    *out_gm = g_wb_per_gm[g_wb_mode];
    return 1;
}

int host_wb_write_ram(u32 wb_mode, s32 ab_val, s32 gm_val, u32 kelvin_val, int set_mode_kelvin) {
    g_seq_wb = ++g_seq;
    if (wb_mode > REC_WB_STD_MAX) {
        if (set_mode_kelvin && wb_mode >= 13u && wb_mode <= 15u) {
            g_wb_mode = wb_mode;
            if (kelvin_val >= REC_WB_KELVIN_MIN && kelvin_val <= REC_WB_KELVIN_MAX) g_wb_kelvin = kelvin_val;
            g_wb_writes++;
            g_wb_mk_writes++;
            return 1;
        }
        return 0;
    }
    assert(ab_val >= REC_WB_MIN && ab_val <= REC_WB_MAX && (ab_val % REC_WB_AB_STEP) == 0);
    assert(gm_val >= REC_WB_MIN && gm_val <= REC_WB_MAX && (gm_val % REC_WB_GM_STEP) == 0);
    if (set_mode_kelvin) {
        g_wb_mode = wb_mode;
        if (kelvin_val >= REC_WB_KELVIN_MIN && kelvin_val <= REC_WB_KELVIN_MAX) g_wb_kelvin = kelvin_val;
        g_wb_mk_writes++;
    }
    g_wb_per_ab[wb_mode] = ab_val;
    g_wb_per_gm[wb_mode] = gm_val;
    if (wb_mode == g_wb_mode) {
        g_wb_act_ab = ab_val;
        g_wb_act_gm = gm_val;
    }
    g_wb_writes++;
    return 1;
}

int host_push_recipe_toast(const char *msg, u32 accent, u32 dur_ms,
                           u32 xpan_mode, u32 xpan_ok, u32 film_ok, u32 cl_val, u32 sfx_commits) {
    (void)xpan_mode; (void)xpan_ok; (void)film_ok; (void)cl_val; (void)sfx_commits;
    g_seq_toast = ++g_seq;
    strncpy(g_last_toast, msg, sizeof(g_last_toast) - 1u);
    g_last_toast[sizeof(g_last_toast) - 1u] = '\0';
    g_last_toast_accent = accent;
    g_last_toast_dur = dur_ms;
    g_toast_count++;
    return 1;
}

/* ------------------------------------------------------------------ Test Cases */

static void test_all_recipes_and_ordering(void) {
    reset_env();
    /* Set distinctive pre-recipe user state */
    g_roll = 0u;
    g_cl = 1u; /* PT */
    g_wb_mode = 1u; /* Daylight */
    g_wb_per_ab[1] = -500;
    g_wb_per_gm[1] = 250;
    g_wb_act_ab = -500;
    g_wb_act_gm = 250;
    g_sfx = 0u;
    g_xpan = 0u;

    /* Activate Recipe 4: XPAN Classic Neg (Roll 1, FL=5, A0.5/+500, G0.75/+750, 35mm Classic=2, 65:24=1) */
    assert(rec_avail() == 0u);
    assert(rec_cond() == 1u);
    assert(rec_get() == 0u);
    assert(rec_commit(3248u) == 1u);
    assert(g_host_data.err == REC_ERR_OK);
    assert(g_host_data.active_recipe == 4u);
    assert(rec_get() == 4u);
    assert(g_host_data.snap_valid == 1u);

    /* Verify strict atomic ordering: Roll < CL < WB < SFX < XPAN < Toast */
    assert(g_seq_roll > 0 && g_seq_cl > g_seq_roll);
    assert(g_seq_wb > g_seq_cl);
    assert(g_seq_sfx > g_seq_wb);
    assert(g_seq_xpan > g_seq_sfx);
    assert(g_seq_toast > g_seq_xpan);

    assert(g_roll == 1u);
    assert(g_cl == 5u);
    assert(g_wb_per_ab[1] == 500 && g_wb_act_ab == 500);
    assert(g_wb_per_gm[1] == 750 && g_wb_act_gm == 750);
    assert(g_sfx == 2u);
    assert(g_xpan == 1u);
    assert(strcmp(g_last_toast, "RECIPE * XPAN CLASSIC NEG") == 0);

    /* Cycle through ALL 9 recipes (1..9), verifying every field and preserving original snapshot! */
    for (u32 i = 1u; i < REC_NCHOICES; i++) {
        assert(rec_commit(REC_ALIASES[i]) == 1u);
        assert(g_host_data.active_recipe == i);
        assert(rec_get() == i);
        assert(g_roll == REC_TABLE[i].roll);
        assert(g_cl == REC_TABLE[i].cl_val);
        if (REC_TABLE[i].wb_mode_ov != REC_WB_MODE_KEEP) {
            assert(g_wb_mode == REC_TABLE[i].wb_mode_ov);
            assert(g_wb_kelvin == REC_TABLE[i].wb_kelvin);
            assert(g_wb_per_ab[REC_TABLE[i].wb_mode_ov] == REC_TABLE[i].wb_ab);
            assert(g_wb_per_gm[REC_TABLE[i].wb_mode_ov] == REC_TABLE[i].wb_gm);
        } else {
            assert(g_wb_mode == 1u);
            assert(g_wb_kelvin == 5500u);
            assert(g_wb_per_ab[1] == REC_TABLE[i].wb_ab);
            assert(g_wb_per_gm[1] == REC_TABLE[i].wb_gm);
        }
        assert(g_sfx == REC_TABLE[i].sfx_mode);
        assert(g_xpan == REC_TABLE[i].xpan_mode);
        assert(strcmp(g_last_toast, REC_TABLE[i].toast) == 0);
        /* Original snapshot must remain untouched across A -> B -> C switches! */
        assert(g_host_data.snap_valid == 1u);
        assert(g_host_data.snap_roll == 0u);
        assert(g_host_data.snap_cl == 1u);
        assert(g_host_data.snap_wb_mode == 1u);
        assert(g_host_data.snap_ab == -500);
        assert(g_host_data.snap_gm == 250);
    }

    /* Select 0: Off (Restore) -> exact bit-for-bit pre-recipe restoration! */
    assert(rec_commit(3244u) == 1u);
    assert(g_host_data.active_recipe == 0u);
    assert(g_host_data.snap_valid == 0u);
    assert(g_roll == 0u);
    assert(g_cl == 1u);
    assert(g_wb_per_ab[1] == -500 && g_wb_act_ab == -500);
    assert(g_wb_per_gm[1] == 250 && g_wb_act_gm == 250);
    assert(g_sfx == 0u);
    assert(g_xpan == 0u);
    assert(strcmp(g_last_toast, "RECIPE * OFF (RESTORED)") == 0);

    /* Idempotent Off -> Off with no snapshot must perform 0 peer writes */
    u32 wb_before = g_wb_writes;
    u32 roll_before = g_roll_ok;
    u32 toast_before = g_toast_count;
    assert(rec_commit(3244u) == 1u);
    assert(g_wb_writes == wb_before);
    assert(g_roll_ok == roll_before);
    assert(g_toast_count == toast_before);
}

static void test_movie_graceful_degradation(void) {
    reset_env();
    g_sm = 3u; /* Movie mode */
    g_wb_mode = 0u; /* AWB */
    g_cl = 0u;

    assert(rec_avail() == 0u);
    /* Recipe 4 requests SFX=2 and XPAN=1, both MUST be skipped cleanly in Movie mode! */
    assert(rec_commit(3248u) == 1u);
    assert(g_host_data.err == REC_ERR_OK);
    assert(g_roll == 1u);
    assert(g_cl == 5u);
    assert(g_wb_per_ab[0] == 500 && g_wb_per_gm[0] == 750);
    assert(g_sfx == 0u && g_sfx_commits == 0u);
    assert(g_xpan == 0u && g_xpan_ok == 0u);

    /* Restore in Movie mode */
    assert(rec_commit(3244u) == 1u);
    assert(g_roll == 0u && g_cl == 0u && g_wb_per_ab[0] == 0 && g_wb_per_gm[0] == 0);
}

static void test_missing_peer_resilience(void) {
    /* Case A: --no-xpan & --no-stills-fx (only film_rolls + CL + WB) */
    reset_env();
    g_has_xpan = 0;
    g_has_sfx = 0;
    assert(rec_commit(3247u) == 1u); /* CineStill 800T */
    assert(g_host_data.err == REC_ERR_OK);
    assert(g_host_data.peer_mask == (1u | 8u | 16u));
    assert(g_roll == 2u && g_cl == 18u);
    assert(g_wb_mode == 11u && g_wb_kelvin == 3200u);
    assert(g_wb_per_ab[11] == -1500 && g_wb_per_gm[11] == 500);
    assert(g_toast_count == 0u);

    /* Case B: ALL 3 peer modules absent (--no-film-rolls --no-stills-fx --no-xpan) */
    reset_env();
    g_has_roll = 0;
    g_has_sfx = 0;
    g_has_xpan = 0;
    assert(rec_commit(3246u) == 1u); /* Kodak Portra 400 */
    assert(g_host_data.err == REC_ERR_OK);
    assert(g_host_data.peer_mask == (8u | 16u));
    assert(g_cl == 4u && g_wb_per_ab[0] == 1500 && g_wb_per_gm[0] == -500);
    assert(rec_commit(3244u) == 1u);
    assert(g_cl == 0u && g_wb_per_ab[0] == 0 && g_wb_per_gm[0] == 0);

    /* Case C: Peer commit returns failure -> sets REC_ERR_PEER_FAIL without crashing */
    reset_env();
    g_roll_fail = 1;
    assert(rec_commit(3245u) == 1u);
    assert(g_host_data.err == REC_ERR_PEER_FAIL);
    assert(g_cl == 4u && g_wb_per_ab[0] == 1000 && g_sfx == 1u);
}

static void test_guards_inhibit_custom_wb_and_clamping(void) {
    /* 1. Playback & Recording guards */
    reset_env();
    g_sm = 4u; /* Playback */
    assert(rec_avail() == 1u);
    assert(rec_commit(3245u) == 0u);
    assert(g_host_data.err == REC_ERR_BADMODE);
    assert(g_host_data.active_recipe == 0u && g_host_data.snap_valid == 0u);

    g_sm = 3u;
    g_rec = 1u; /* Recording active */
    assert(rec_avail() == 1u);
    assert(rec_commit(3245u) == 0u);
    assert(g_host_data.err == REC_ERR_RECORDING);

    /* 2. Invalid alias guard */
    g_rec = 0u;
    assert(rec_commit(9999u) == 0u);
    assert(g_host_data.err == REC_ERR_BADARG);

    /* 3. Creative Look inhibited (Picture Profile active) + Custom WB mode 13 preserved */
    reset_env();
    g_cl = 16u; /* OFF / inhibited */
    g_cl_inh = 1u;
    g_wb_mode = 13u; /* Custom WB 1 */
    g_wb_per_ab[13] = 3500;
    g_wb_per_gm[13] = -1250;
    assert(rec_commit(3245u) == 1u);
    assert(g_cl == 16u); /* Untouched! */
    assert(g_wb_per_ab[13] == 3500 && g_wb_per_gm[13] == -1250); /* Untouched! */
    assert(g_host_data.wb_skipped == 1u);
    assert(g_roll == 1u && g_sfx == 1u);
    assert(g_last_toast_accent == REC_ACCENT_WARN);
    assert(strcmp(g_last_toast, "TURN PIC PROF OFF FOR LOOKS") == 0);

    /* 3b. Log Shooting ON in Movie mode -> emits clear TURN LOG OFF FOR FILM LOOKS WARN toast & skips CL IPC push! */
    reset_env();
    g_sm = 3u;
    g_log_movie = 2u; /* Cine EI Log ON */
    assert(rec_commit(3246u) == 1u); /* Kodak Portra 400 */
    assert(g_host_data.last_log_on == 1u);
    assert(g_cl == 4u && g_cl_ipc_pushes == 0u);
    assert(g_last_toast_accent == REC_ACCENT_WARN && g_last_toast_dur == REC_TOAST_WARN_MS);
    assert(strcmp(g_last_toast, "TURN LOG OFF FOR FILM LOOKS") == 0);

    /* 3c. Turn Log OFF in Movie -> CineStill 800T pushes live CL IPC + 3200K Tungsten WB IPC + updated toast! */
    g_log_movie = 0u;
    assert(rec_commit(3247u) == 1u); /* CineStill 800T (same Roll 2!) */
    assert(g_host_data.last_log_on == 0u);
    assert(g_cl == 18u && g_cl_ipc_pushes == 1u);
    assert(g_wb_mode == 11u && g_wb_kelvin == 3200u);
    assert(g_wb_per_ab[11] == -1500 && g_wb_per_gm[11] == 500);
    assert(strcmp(g_last_toast, "RECIPE * CINESTILL 800T 3200K") == 0);

    /* 4. WB clamping & step quantization helper */
    assert(clamp_wb_step(9999, 500) == 7000);
    assert(clamp_wb_step(-9999, 500) == -7000);
    assert(clamp_wb_step(1234, 500) == 1000);
    assert(clamp_wb_step(-1234, 500) == -1000);
    assert(clamp_wb_step(600, 250) == 500);
    assert(clamp_wb_step(-600, 250) == -500);

    /* 5. Staged rec_set/rec_get + busy CAS contention */
    reset_env();
    rec_set(7u);
    assert(rec_get() == 7u);
    rec_set(99u); /* Out of range ignored */
    assert(rec_get() == 7u);
    g_host_data.busy = 1u;
    assert(rec_commit(3245u) == 0u);
    assert(g_host_data.busy_skip == 1u);
}

static const struct ux_toast_slot *find_latest_ux_slot(const struct ux_toast_bus *bus) {
    const struct ux_toast_slot *best = NULL;
    for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
        if (bus->slots[k].seq > 0u && (!best || bus->slots[k].seq > best->seq)) {
            best = &bus->slots[k];
        }
    }
    return best;
}

static void test_w23_p1_and_uxmb_toasts(void) {
    /* 1. W23-P1: cl_read_ram_at() + rec_commit() MUST succeed when word 4 of 0x2869660 (0x2869670)
     *    is patched from ret -> b (0x14xxxxxx) by fx3_pack_c2_v3, and fail closed if words 0..3 differ! */
    reset_env();
    u8 *sim_appfw = (u8 *)calloc(1u, 0x7e80000u);
    assert(sim_appfw != NULL);
    memcpy(sim_appfw + APPFW_CL_VAL_FN,  G_CL_VAL_FN,  sizeof(G_CL_VAL_FN));
    memcpy(sim_appfw + APPFW_CL_SHAD_FN, G_CL_SHAD_FN, sizeof(G_CL_SHAD_FN));
    sim_appfw[APPFW_CL_INH_OFF] = 0u;
    *(volatile u32 *)(sim_appfw + APPFW_CL_VAL_OFF) = 1u; /* PT */

    /* Patch word 4 of 0x2869660 -> branch instruction 0x14002345 (fx3_pack_c2_v3 hook) */
    ((volatile u32 *)(sim_appfw + APPFW_CL_SHAD_FN))[4] = 0x14002345u;

    u32 cl_out = 99u, inh_out = 99u;
    assert(cl_read_ram_at((u64)(uintptr_t)sim_appfw, &cl_out, &inh_out) == 1);
    assert(cl_out == 1u && inh_out == 0u);

    /* Wire synthetic patched appFw into recipe apply + enable UXMB v1 bus! */
    g_sim_appfw_cl = sim_appfw;
    g_uxmb_enabled = 1;

    /* Leica Chrome -> UX_ACCENT_GOLD, UX_SRC_RECIPE, UX_PRIO_ACTION, 1500 ms */
    assert(rec_commit(3245u) == 1u);
    assert((g_host_data.peer_mask & 8u) != 0u && g_cl == 4u);
    assert(g_toast_count == 0u); /* Legacy fallback NOT called when UXMB succeeded! */
    assert(g_host_data.toast_sent == 1u);
    assert(g_ux_bus.magic == UXMB_MAGIC && g_ux_bus.version == UXMB_VERSION && g_ux_bus.write_seq == 1u);
    const struct ux_toast_slot *s = find_latest_ux_slot(&g_ux_bus);
    assert(s != NULL && s->source_id == UX_SRC_RECIPE && s->prio == UX_PRIO_ACTION);
    assert(s->accent == UX_ACCENT_GOLD && s->dur_ms == 1500u);
    assert(s->flags == (UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG));
    assert(strcmp(s->text, "RECIPE * LEICA CHROME") == 0);

    /* Kodak Portra 400 -> UX_ACCENT_GOLD, coalesces same UX_SRC_RECIPE slot */
    assert(rec_commit(3246u) == 1u);
    assert(g_ux_bus.write_seq == 2u);
    s = find_latest_ux_slot(&g_ux_bus);
    assert(s != NULL && s->accent == UX_ACCENT_GOLD && strcmp(s->text, "RECIPE * KODAK PORTRA 400") == 0);

    /* Velvia 50 (Fuji) -> UX_ACCENT_TEAL */
    assert(rec_commit(3250u) == 1u);
    s = find_latest_ux_slot(&g_ux_bus);
    assert(s != NULL && s->accent == UX_ACCENT_TEAL && strcmp(s->text, "RECIPE * VELVIA 50 SCOPE") == 0);

    /* Ricoh Positive -> UX_ACCENT_TEAL */
    assert(rec_commit(3252u) == 1u);
    s = find_latest_ux_slot(&g_ux_bus);
    assert(s != NULL && s->accent == UX_ACCENT_TEAL && strcmp(s->text, "RECIPE * RICOH POSITIVE") == 0);

    /* Off (Restore) -> UX_ACCENT_SLATE */
    assert(rec_commit(3244u) == 1u);
    s = find_latest_ux_slot(&g_ux_bus);
    assert(s != NULL && s->accent == UX_ACCENT_SLATE && s->dur_ms == 1500u &&
           strcmp(s->text, "RECIPE * OFF (RESTORED)") == 0);
    assert(g_cl == 1u); /* Restored exact pre-recipe CL read from patched 0x2869660! */

    /* Direct ux_post_toast_bus verification */
    struct ux_toast_bus direct_bus;
    memset(&direct_bus, 0, sizeof(direct_bus));
    assert(ux_post_toast_bus(&direct_bus, UX_SRC_RECIPE, UX_PRIO_ACTION, UX_ACCENT_GOLD, 1500u,
                             UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, "RECIPE * KODAK PORTRA 400") == 1);
    assert(direct_bus.magic == UXMB_MAGIC && direct_bus.write_seq == 1u);
    assert(strcmp(direct_bus.slots[0].text, "RECIPE * KODAK PORTRA 400") == 0);

    /* Corrupting word 3 of 0x2869660 MUST fail closed in cl_read_ram_at()! */
    ((volatile u32 *)(sim_appfw + APPFW_CL_SHAD_FN))[3] ^= 1u;
    assert(cl_read_ram_at((u64)(uintptr_t)sim_appfw, &cl_out, &inh_out) == 0);
    g_sim_appfw_cl = NULL;
    free(sim_appfw);
}

static void test_w24_cinestill_800t_3200k_wb(void) {
    /* 1. Start in Auto WB (0) @ 5600K -> CineStill 800T sets Color Temp (11) @ 3200K -> Off restores Auto WB @ 5600K! */
    reset_env();
    g_uxmb_enabled = 1;
    g_wb_mode = 0u;
    g_wb_kelvin = 5600u;
    g_wb_per_ab[0] = 500;
    g_wb_per_gm[0] = -250;
    g_wb_act_ab = 500;
    g_wb_act_gm = -250;

    assert(rec_commit(3247u) == 1u); /* CineStill 800T */
    assert(g_wb_mode == 11u && g_wb_kelvin == 3200u);
    assert(g_wb_per_ab[11] == -1500 && g_wb_per_gm[11] == 500);
    assert(g_wb_act_ab == -1500 && g_wb_act_gm == 500);
    assert(g_host_data.cur_wb_mode == 11u && g_host_data.cur_kelvin == 3200u);
    assert(g_host_data.wb_overridden == 1u);
    const struct ux_toast_slot *s = find_latest_ux_slot(&g_ux_bus);
    assert(s != NULL && strcmp(s->text, "RECIPE * CINESTILL 800T 3200K") == 0);

    /* Direct switch 800T (11, 3200K) -> Kodak Portra 400 (preserve WB mode!) restores AWB (0) @ 5600K + Portra shift! */
    assert(rec_commit(3246u) == 1u);
    assert(g_wb_mode == 0u && g_wb_kelvin == 5600u);
    assert(g_wb_per_ab[0] == 1500 && g_wb_per_gm[0] == -500);
    assert(g_host_data.wb_overridden == 0u);

    /* Back to 800T (11, 3200K), then Off (Restore) -> restores exact AWB (0) @ 5600K + original A0.5 M0.25! */
    assert(rec_commit(3247u) == 1u);
    assert(g_wb_mode == 11u && g_wb_kelvin == 3200u);
    assert(rec_commit(3244u) == 1u);
    assert(g_wb_mode == 0u && g_wb_kelvin == 5600u);
    assert(g_wb_per_ab[0] == 500 && g_wb_per_gm[0] == -250);
    assert(g_wb_act_ab == 500 && g_wb_act_gm == -250);
    assert(g_host_data.snap_valid == 0u && g_host_data.wb_overridden == 0u);

    /* 2. Start in Custom WB (13) @ 6100K -> CineStill 800T overrides to 11 @ 3200K -> Off restores Custom WB (13) @ 6100K! */
    reset_env();
    g_wb_mode = 13u;
    g_wb_kelvin = 6100u;
    assert(rec_commit(3247u) == 1u);
    assert(g_wb_mode == 11u && g_wb_kelvin == 3200u);
    assert(rec_commit(3244u) == 1u);
    assert(g_wb_mode == 13u && g_wb_kelvin == 6100u);
}

int main(void) {
    test_all_recipes_and_ordering();
    test_movie_graceful_degradation();
    test_missing_peer_resilience();
    test_guards_inhibit_custom_wb_and_clamping();
    test_w23_p1_and_uxmb_toasts();
    test_w24_cinestill_800t_3200k_wb();
    /* Wave 41 (Option A — 0-thread non-capturing 3s confirmation strip + persistent corner pill + Off clear) */
    {
        reset_env();
        g_uxmb_enabled = 1;
        assert(rec_commit(REC_ALIASES[2]) == 1u); /* Kodak Portra 400 (row 2/9) */
        assert(g_rec_natv_bus.card.seq > 0u && g_rec_natv_bus.card.src_id == NATV_SRC_RECIPE);
        assert(g_rec_natv_bus.card.kind == NATV_KIND_STRIP_BOTTOM && g_rec_natv_bus.card.accent == NATV_ACCENT_GOLD);
        assert(g_rec_natv_bus.card.ttl_ms == 3000u);
        /* BLOCKER-2 regression: MUST NOT set NATV_F_CAPTURE_LR (0-thread module must never swallow LiveView L/R!) */
        assert((g_rec_natv_bus.card.flags & NATV_F_CAPTURE_LR) == 0u);
        assert(g_rec_natv_bus.card.flags == (NATV_F_DISMISS_MENU | NATV_F_AUTO_HIDE_REC));
        assert(g_rec_natv_bus.card.prog_cur == 2u && g_rec_natv_bus.card.prog_max == 9u);
        assert(strcmp(g_rec_natv_bus.card.title, "FILM RECIPE * KODAK PORTRA") == 0);
        assert(strcmp(g_rec_natv_bus.card.hints, "ACTIVE * 9 FILM LOOKS  [MENU] OK") == 0);
        assert(g_rec_natv_bus.pills[0].seq > 0u && g_rec_natv_bus.pills[0].src_id == NATV_SRC_RECIPE);
        assert((g_rec_natv_bus.pills[0].flags & NATV_PF_SHOW_REC) != 0u);
        assert(strcmp(g_rec_natv_bus.pills[0].text, "KODAK PORTRA") == 0);

        /* BLOCKER-2 regression: rec_avail()/rec_cond() MUST NEVER trigger delayed surprise commits in Menu! */
        u32 commits_before = g_host_data.commits;
        assert(natv_push_action(&g_rec_natv_bus, NATV_SRC_RECIPE, NATV_KEY_RIGHT) > 0u);
        assert(rec_avail() == 0u);
        assert(rec_cond() == 1u);
        assert(g_host_data.active_recipe == 2u && g_host_data.commits == commits_before);

        /* Menu switching to CineStill 800T (row 3/9) updates strip + persistent corner pill cleanly */
        assert(rec_commit(REC_ALIASES[3]) == 1u);
        assert(g_host_data.active_recipe == 3u && g_rec_natv_bus.card.prog_cur == 3u && g_rec_natv_bus.card.prog_max == 9u);
        assert((g_rec_natv_bus.card.flags & NATV_F_CAPTURE_LR) == 0u);
        assert(strcmp(g_rec_natv_bus.card.title, "FILM RECIPE * CINESTILL 800T") == 0);
        assert(strcmp(g_rec_natv_bus.pills[0].text, "CINESTILL 800T") == 0);

        /* Row 0 Off -> clears BOTH confirmation strip and persistent corner pill cleanly! */
        assert(rec_commit(REC_ALIASES[0]) == 1u);
        assert(g_rec_natv_bus.card.seq == 0u && g_rec_natv_bus.pills[0].seq == 0u);
    }
    printf("PASS: test_film_recipes_v1 (%u/%u assertions: all 10 recipes, CineStill 800T 3200K Tungsten WB auto-set/restore, W23-P1 4-word CL guard, UXMB v1 bus = 100%%)\n", g_checks, g_checks);
    return 0;
}
