/*
 * test_rec_mag_v1.c -- Exhaustive Host x86_64, Ubuntu GCC & WSL2 QEMU AArch64 Unit +
 *                      Real ARM64 Cave Execution Test Suite for `rec_mag_c2_v1`
 *                      (Live Focus Magnifier During Active Movie Recording, Wave 43 Track 1)
 *
 * Compiles cleanly with `-O2 -Wall -Wextra -Werror` on Host x86_64, Linux GCC,
 * macOS Apple Silicon Mach-O, and Cortex-A53 AArch64!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef HOST_TEST
#define HOST_TEST 1
#endif

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

struct natv_bus;
static struct natv_bus *rmag_host_natv_bus_ptr(void);
#define NATV_HOST_BUS_PTR (rmag_host_natv_bus_ptr())
#include "natv_card_bus.h"

static struct natv_bus g_mock_natv_bus;
static struct natv_bus *rmag_host_natv_bus_ptr(void) { return &g_mock_natv_bus; }

#include "rec_mag_core.h"
#include "rec_mag_block.c"

#ifdef RMAG_HAS_CAVE_BYTES
#include "rec_mag_cave_bytes.h"
#endif
#if defined(__aarch64__) && defined(__linux__) && defined(RMAG_HAS_CAVE_BYTES)
#include <sys/mman.h>
#endif

struct rmag_data g_rmag_host_data __attribute__((aligned(4096)));

/* Mock live camera AP + RO CP telemetry state */
static u32  g_mock_prologues_ok = 1u;
static u32  g_mock_sysmode      = RMAG_SYSMODE_MOVIE;
static u32  g_mock_rec_status   = 0u;
static u32  g_mock_smode        = 12u; /* Normal Movie P */
static u32  g_mock_uvc          = 0u;
static u32  g_mock_fmag         = RMAG_FMAG_OFF;
static u32  g_mock_prm697_inh   = 1u;
static u32  g_mock_prm604_inh   = 1u;
static u32  g_mock_sid          = 0x343u;
static u32  g_mock_cp_state     = RMAG_CP_ST_MOVIE_REC;
static int  g_mock_cp_ok        = 1;
static u32  g_mock_cp_reads     = 0u;
static u32  g_mock_spawns       = 0u;
static int  g_mock_spawn_ret    = 1;
static u32  g_mock_toasts       = 0u;
static char g_last_toast[64];

void rmag_host_capture_snap(volatile struct rmag_data *d, rmag_snap_t *out) {
    out->mode           = d->mode;
    out->shutdown       = d->shutdown;
    out->sysmode        = g_mock_sysmode;
    out->rec_status     = g_mock_rec_status;
    out->smode          = g_mock_smode;
    out->uvc_mode       = g_mock_uvc;
    out->focus_mag_mode = g_mock_fmag;
    out->prm697_inh     = g_mock_prm697_inh;
    out->prm604_inh     = g_mock_prm604_inh;
    out->active_sid     = g_mock_sid;
    out->cp_state       = d->last_cp_state;
    out->cp_valid       = d->probe_cp_ok;
    out->prologues_ok   = g_mock_prologues_ok;
}

int rmag_host_cp_read_state_ro(u32 *out_state) {
    g_mock_cp_reads++;
    if (!g_mock_cp_ok || !out_state) return 0;
    *out_state = g_mock_cp_state;
    return 1;
}

void rmag_host_toast(const char *msg, u32 accent, u32 dur_ms) {
    (void)accent;
    (void)dur_ms;
    g_mock_toasts++;
    snprintf(g_last_toast, sizeof(g_last_toast), "%s", msg ? msg : "");
}

int rmag_host_spawn_worker(void) {
    g_mock_spawns++;
    return g_mock_spawn_ret;
}

void rmag_host_sleep_ms(u32 ms) {
    (void)ms;
}

static int g_asserts = 0;
#define CHECK(cond) do { \
    g_asserts++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); \
        return 1; \
    } \
} while (0)

static void reset_env(void) {
    memset(&g_rmag_host_data, 0, sizeof(g_rmag_host_data));
    memset(&g_mock_natv_bus,  0, sizeof(g_mock_natv_bus));
    g_rmag_host_data.last_cp_state = RMAG_CP_ST_UNKNOWN;
    g_mock_prologues_ok = 1u;
    g_mock_sysmode      = RMAG_SYSMODE_MOVIE;
    g_mock_rec_status   = 0u;
    g_mock_smode        = 12u;
    g_mock_uvc          = 0u;
    g_mock_fmag         = RMAG_FMAG_OFF;
    g_mock_prm697_inh   = 1u;
    g_mock_prm604_inh   = 1u;
    g_mock_sid          = 0x343u;
    g_mock_cp_state     = RMAG_CP_ST_MOVIE_REC;
    g_mock_cp_ok        = 1;
    g_mock_cp_reads     = 0u;
    g_mock_spawns       = 0u;
    g_mock_spawn_ret    = 1;
    g_mock_toasts       = 0u;
    g_last_toast[0]     = '\0';
}

/* =========================================================================
 * Test 1: Exhaustive Normal Movie vs S&Q / HFR / Stills / Time-Lapse Matrix
 * ========================================================================= */
static int test_mode_bitmasks_and_haita_gate(void) {
    /* Verify Ver. 2.01 bitmask disjointness: Normal Movie (0x0801F000) & S&Q (0x103E0000) == 0 */
    CHECK((RMAG_NORMAL_MOVIE_MASK & RMAG_SQ_EXPOSURE_MASK) == 0u);

    for (u32 sm = 0u; sm <= 40u; sm++) {
        int is_mov = rmag_is_normal_movie_mode(sm);
        int is_sq  = rmag_is_sq_mode(sm);
        CHECK(!(is_mov && is_sq)); /* mutually exclusive across all values */

        if (sm == 12u || sm == 13u || sm == 14u || sm == 15u || sm == 16u || sm == 27u) {
            CHECK(is_mov == 1 && is_sq == 0);
        } else if (sm == 17u || sm == 18u || sm == 19u || sm == 20u || sm == 21u || sm == 28u) {
            CHECK(is_mov == 0 && is_sq == 1);
        } else {
            CHECK(is_mov == 0 && is_sq == 0);
        }

        /* Exhaustively evaluate HAITA gate under active REC (rec=1) in Row 1 (Auto) */
        u32 dec = rmag_eval_haita_gate(RMAG_ROW_AUTO, 0u, 1u, RMAG_SYSMODE_MOVIE, 1u, sm, 0u);
        if (is_mov) {
            CHECK(dec == RMAG_DEC_LIFT_ALLOW);
        } else {
            CHECK(dec == RMAG_DEC_STOCK_SQ_REFUSED);
        }
    }

    /* Check RecStatus values 0..6: ONLY 1 and 2 are active REC! */
    for (u32 rec = 0u; rec <= 6u; rec++) {
        u32 dec = rmag_eval_haita_gate(RMAG_ROW_AUTO, 0u, 1u, RMAG_SYSMODE_MOVIE, rec, 12u, 0u);
        if (rec == 1u || rec == 2u) {
            CHECK(dec == RMAG_DEC_LIFT_ALLOW);
        } else {
            CHECK(dec == RMAG_DEC_STOCK_NOT_REC);
        }
    }

    /* Stills (2), Playback (4), Boot (0/1) NEVER lift! */
    CHECK(rmag_eval_haita_gate(RMAG_ROW_AUTO, 0u, 1u, RMAG_SYSMODE_STILL,    1u, 12u, 0u) == RMAG_DEC_STOCK_NOT_MOVIE);
    CHECK(rmag_eval_haita_gate(RMAG_ROW_AUTO, 0u, 1u, RMAG_SYSMODE_PLAYBACK, 1u, 12u, 0u) == RMAG_DEC_STOCK_NOT_MOVIE);
    CHECK(rmag_eval_haita_gate(RMAG_ROW_AUTO, 0u, 1u, 0u,                    1u, 12u, 0u) == RMAG_DEC_STOCK_NOT_MOVIE);

    /* UVC Streaming active NEVER lifts! */
    CHECK(rmag_eval_haita_gate(RMAG_ROW_AUTO, 0u, 1u, RMAG_SYSMODE_MOVIE, 1u, 12u, 1u) == RMAG_DEC_STOCK_UVC_REFUSED);

    /* Off (0), Probe (3), Shutdown (1), Prologue mismatch (0) NEVER lift! */
    CHECK(rmag_eval_haita_gate(RMAG_ROW_OFF,   0u, 1u, RMAG_SYSMODE_MOVIE, 1u, 12u, 0u) == RMAG_DEC_STOCK_OFF);
    CHECK(rmag_eval_haita_gate(RMAG_ROW_PROBE, 0u, 1u, RMAG_SYSMODE_MOVIE, 1u, 12u, 0u) == RMAG_DEC_STOCK_OFF);
    CHECK(rmag_eval_haita_gate(RMAG_ROW_PILL,  1u, 1u, RMAG_SYSMODE_MOVIE, 1u, 12u, 0u) == RMAG_DEC_STOCK_OFF);
    CHECK(rmag_eval_haita_gate(RMAG_ROW_PILL,  0u, 0u, RMAG_SYSMODE_MOVIE, 1u, 12u, 0u) == RMAG_DEC_STOCK_OFF);

    /* Row 2 (HUD Pill) also lifts cleanly in Normal Movie REC! */
    CHECK(rmag_eval_haita_gate(RMAG_ROW_PILL,  0u, 1u, RMAG_SYSMODE_MOVIE, 1u, 27u, 0u) == RMAG_DEC_LIFT_ALLOW);
    return 0;
}

/* =========================================================================
 * Test 2: Native Menu Callbacks, Hook Counters, S&Q Refusal & Fail-Closed
 * ========================================================================= */
static int test_callbacks_and_hook_logic(void) {
    reset_env();
    CHECK(rmag_avail() == 0u);
    CHECK(rmag_cond()  == 1u);
    CHECK(rmag_get()   == 0u);
    CHECK(g_rmag_host_data.label == 1u);

    /* Commit all 4 rows cleanly via native aliases 4742..4745 */
    for (u32 i = 0u; i < RMAG_NROWS; i++) {
        rmag_set(i);
        CHECK(rmag_get() == i);
        CHECK(rmag_commit(RMAG_ALIASES[i]) == 1u);
        CHECK(rmag_get() == i);
        CHECK(g_rmag_host_data.mode == i);
    }

    /* Row 1 (Auto): test hook across Standby -> Normal REC -> S&Q REC -> Stills -> UVC -> Fail-Closed */
    CHECK(rmag_commit(RMAG_ALIASES[RMAG_ROW_AUTO]) == 1u);
    g_mock_sysmode    = RMAG_SYSMODE_MOVIE;
    g_mock_smode      = 12u;
    g_mock_rec_status = 0u;
    CHECK(rmag_hook_avail_697() == 1u); /* Standby: stock HAITA */

    g_mock_rec_status = 1u;
    CHECK(rmag_hook_avail_697() == 0u); /* Normal Movie REC: LIFTED (0=AVAIL)! */
    g_mock_rec_status = 2u;
    CHECK(rmag_hook_avail_697() == 0u); /* RecStatus=2: LIFTED (0=AVAIL)! */
    CHECK(g_rmag_host_data.haita_lifts == 2u);

    /* S&Q / HFR (smode 17..21, 28) MUST refuse and bump sq_refusals! */
    static const u32 sq_modes[6] = { 17u, 18u, 19u, 20u, 21u, 28u };
    for (u32 k = 0u; k < 6u; k++) {
        g_mock_smode = sq_modes[k];
        CHECK(rmag_hook_avail_697() == 1u);
    }
    CHECK(g_rmag_host_data.sq_refusals == 6u);

    /* Stills (sysmode=2) & Playback (sysmode=4) NEVER lift */
    g_mock_smode   = 12u;
    g_mock_sysmode = RMAG_SYSMODE_STILL;
    CHECK(rmag_hook_avail_697() == 1u);
    g_mock_sysmode = RMAG_SYSMODE_PLAYBACK;
    CHECK(rmag_hook_avail_697() == 1u);

    /* Prologue mismatch fails closed */
    g_mock_sysmode      = RMAG_SYSMODE_MOVIE;
    g_mock_prologues_ok = 0u;
    CHECK(rmag_hook_avail_697() == 1u);

    /* Row 0 (Off) & Row 3 (Read-Only Probe) NEVER lift HAITA */
    g_mock_prologues_ok = 1u;
    CHECK(rmag_commit(RMAG_ALIASES[RMAG_ROW_PROBE]) == 1u);
    CHECK(rmag_hook_avail_697() == 1u);
    CHECK(rmag_commit(RMAG_ALIASES[RMAG_ROW_OFF]) == 1u);
    CHECK(rmag_hook_avail_697() == 1u);
    return 0;
}

/* =========================================================================
 * Test 3: Row 2 HUD Pill (NATV_PF_SHOW_REC) & MOVIE STOP Clean Exit Tracker
 * ========================================================================= */
static int test_hud_pill_and_movie_stop_tracker(void) {
    reset_env();
    g_mock_sysmode    = RMAG_SYSMODE_MOVIE;
    g_mock_smode      = 14u; /* Normal Movie S */
    g_mock_rec_status = 0u;
    g_mock_fmag       = RMAG_FMAG_OFF;
    g_mock_sid        = 0x343u;

    /* Select Row 2 (REC Mag + HUD Pill) -> publishes "REC MAG * READY" with NATV_PF_SHOW_REC */
    CHECK(rmag_commit(RMAG_ALIASES[RMAG_ROW_PILL]) == 1u);
    CHECK(rmag_host_worker_step() == 1);
    CHECK(g_mock_natv_bus.pills[0].seq != 0u);
    CHECK(g_mock_natv_bus.pills[0].src_id == NATV_SRC_REC_MAG);
    CHECK((g_mock_natv_bus.pills[0].flags & NATV_PF_SHOW_REC) != 0u);
    CHECK(strcmp(g_mock_natv_bus.pills[0].text, "REC MAG * READY") == 0);
    CHECK(g_mock_natv_bus.pills[0].accent == NATV_ACCENT_CYAN);

    /* Start Movie REC & punch in Focus Magnifier (MAG1 / SID 15) -> pill switches to "REC MAG * LIVE"! */
    g_mock_rec_status = 1u;
    g_mock_fmag       = RMAG_FMAG_MAG1;
    g_mock_sid        = 15u;
    CHECK(rmag_host_worker_step() == 1);
    CHECK(strcmp(g_mock_natv_bus.pills[0].text, "REC MAG * LIVE") == 0);
    CHECK(g_mock_natv_bus.pills[0].accent == NATV_ACCENT_TEAL);
    CHECK(g_rmag_host_data.sm.live_punch_ins == 1u);
    CHECK(g_rmag_host_data.sm.mag_active_during_rec == 1u);

    /* MOVIE STOP (RecStatus 1 -> 0, FocusMag closes to 0 / SID 0x343): clean auto-exit recorded & pill -> READY! */
    g_mock_rec_status = 0u;
    g_mock_fmag       = RMAG_FMAG_OFF;
    g_mock_sid        = 0x343u;
    CHECK(rmag_host_worker_step() == 1);
    CHECK(g_rmag_host_data.rec_stop_exits == 1u);
    CHECK(g_rmag_host_data.sm.mag_active_during_rec == 0u);
    CHECK(strcmp(g_mock_natv_bus.pills[0].text, "REC MAG * READY") == 0);

    /* Switch to S&Q mode -> pill displays safe refusal status "REC MAG * S&Q OFF"! */
    g_mock_smode = 18u;
    CHECK(rmag_host_worker_step() == 1);
    CHECK(strcmp(g_mock_natv_bus.pills[0].text, "REC MAG * S&Q OFF") == 0);
    CHECK(g_mock_natv_bus.pills[0].accent == NATV_ACCENT_GOLD);

    /* Select Row 0 (Off) -> pill cleared cleanly! */
    CHECK(rmag_commit(RMAG_ALIASES[RMAG_ROW_OFF]) == 1u);
    CHECK(g_mock_natv_bus.pills[0].seq == 0u);
    CHECK(rmag_host_worker_step() == 0);
    return 0;
}

/* =========================================================================
 * Test 4: Row 3 Read-Only CP 0x09->0x65 Probe Card & L38 Synchronous Teardown
 * ========================================================================= */
static int test_readonly_probe_card_and_teardown(void) {
    reset_env();
    g_mock_sysmode    = RMAG_SYSMODE_MOVIE;
    g_mock_smode      = 12u;
    g_mock_rec_status = 1u;
    g_mock_fmag       = RMAG_FMAG_OFF;
    g_mock_prm697_inh = 1u;
    g_mock_prm604_inh = 1u;
    g_mock_sid        = 0x343u;
    g_mock_cp_state   = RMAG_CP_ST_MOVIE_REC; /* 0x09 */

    CHECK(rmag_commit(RMAG_ALIASES[RMAG_ROW_PROBE]) == 1u);
    CHECK(rmag_host_worker_step() == 1);
    CHECK(g_mock_cp_reads == 1u);
    CHECK(g_rmag_host_data.probe_reads == 1u);
    CHECK(g_rmag_host_data.last_cp_state == RMAG_CP_ST_MOVIE_REC);
    CHECK(g_mock_natv_bus.card.seq != 0u);
    CHECK(g_mock_natv_bus.card.src_id == NATV_SRC_REC_MAG);
    CHECK(g_mock_natv_bus.card.kind == NATV_KIND_CARD_CENTER);
    CHECK(strstr(g_mock_natv_bus.card.title, "0x09->0x65 PROBE") != NULL);
    CHECK(strstr(g_mock_natv_bus.card.line1, "0x09 MOV REC 3019:OK") != NULL);
    CHECK(strstr(g_mock_natv_bus.card.line2, "MOV:OK") != NULL);
    CHECK(strstr(g_mock_natv_bus.card.line3, "H697=1 H604=1") != NULL);
    CHECK(strstr(g_mock_natv_bus.card.hints, "READ-ONLY") != NULL);

    /* Probe in S&Q (CP 0x6F) displays 3019:NO & SQ:BLOCKED */
    g_mock_smode    = 19u;
    g_mock_cp_state = RMAG_CP_ST_SQ_REC;
    g_rmag_host_data.probe_tick_div = 0u;
    CHECK(rmag_host_worker_step() == 1);
    CHECK(strstr(g_mock_natv_bus.card.line1, "0x6F SQ HFR 3019:NO") != NULL);
    CHECK(strstr(g_mock_natv_bus.card.line2, "SQ:BLOCKED") != NULL);

    /* Pressing [MENU] on NATV bus cleanly closes Probe card & returns to Off */
    CHECK(natv_push_action(&g_mock_natv_bus, NATV_SRC_REC_MAG, NATV_KEY_MENU) != 0u);
    CHECK(rmag_host_worker_step() == 0);
    CHECK(g_mock_natv_bus.card.seq == 0u);
    CHECK(g_rmag_host_data.mode == RMAG_ROW_OFF);

    /* Re-arm Row 2 + test synchronous L38 teardown clears BOTH pill and card & sets shutdown=1 */
    CHECK(rmag_commit(RMAG_ALIASES[RMAG_ROW_PILL]) == 1u);
    CHECK(rmag_host_worker_step() == 1);
    CHECK(g_mock_natv_bus.pills[0].seq != 0u);

    rmag_teardown_sync();
    CHECK(g_rmag_host_data.shutdown == 1u);
    CHECK(g_rmag_host_data.mode == RMAG_ROW_OFF);
    CHECK(g_rmag_host_data.teardown_done == 1u);
    CHECK(g_mock_natv_bus.pills[0].seq == 0u);
    CHECK(g_mock_natv_bus.card.seq == 0u);
    return 0;
}

/* =========================================================================
 * Test 5: ScreenManager Lock-Free Z-Order Resolver
 * ========================================================================= */
static int test_scrmgr_resolver(void) {
    rmag_u64 view9[9];
    rmag_u64 ctrl3[3];
    rmag_u32 sid3[3];
    memset(view9, 0, sizeof(view9));
    memset(ctrl3, 0, sizeof(ctrl3));
    memset(sid3,  0, sizeof(sid3));

    /* LiveView / FocusMag active on layer 0 */
    ctrl3[0] = 0x100000ULL;
    sid3[0]  = 15u; /* scr0033 FocusMag */
    CHECK(rmag_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 15u);
    CHECK(rmag_is_mag_sid(15u) == 1 && rmag_is_mag_sid(21u) == 1);
    CHECK(rmag_is_mag_sid(14u) == 0 && rmag_is_mag_sid(22u) == 0);

    /* Menu overlay on layer 1 */
    ctrl3[1] = 0x200000ULL;
    sid3[1]  = 0x2E1u;
    CHECK(rmag_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x2E1u);

    /* Null pointer safety */
    CHECK(rmag_resolve_scrmgr_top_sid(NULL, ctrl3, sid3) == 0x4B7u);
    return 0;
}

/* =========================================================================
 * Test 6 (AArch64 Linux / WSL2 QEMU): REAL Compiled AP RX Cave Execution!
 * ========================================================================= */
#if defined(__aarch64__) && defined(__linux__) && defined(RMAG_HAS_CAVE_BYTES)
static u32 g_a64_cave_hook_calls = 0u;

static u32 a64_fake_haita_hook(void) {
    g_a64_cave_hook_calls++;
    return rmag_hook_avail_697();
}

static int run_real_aarch64_cave_exec_test(void) {
    /* Map synthetic appFw arena containing:
     *   - Real compiled AP RX cave bytes @ +0x01654800 (RMAG_CAVE_VA)
     *   - Synthetic stock `avail_697 + 4` resume stub @ +0x01BB60A4 returning 1 (INHIBITED)
     *     and balancing `stp x29, x30, [sp, #-0x30]!` via `ldp x29, x30, [sp], #0x30; ret`
     *   - LEAF_VA + 0xA8 @ +0x05AB4C70 -> synthetic pb_block + 0x40
     * Executes REAL compiled ARM64 machine code on Cortex-A53 under WSL2 QEMU! */
    const size_t arena_sz = 0x05B00000UL;
    uint8_t *arena = (uint8_t *)mmap(NULL, arena_sz, PROT_READ | PROT_WRITE,
                                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (arena == MAP_FAILED) return 1;

    uint8_t *blk = (uint8_t *)mmap(NULL, 4096UL, PROT_READ | PROT_WRITE,
                                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (blk == MAP_FAILED) { munmap(arena, arena_sz); return 1; }

    /* Synthetic `avail_697 + 4` (0x01BB60A4): proves SP/FP/LR balanced & returns stock 1 (INHIBITED) */
    uint32_t stub_stock_resume[3] = {
        0x52800020u, /* mov w0, #1 */
        0xA8C37BFDu, /* ldp x29, x30, [sp], #0x30 */
        0xD65F03C0u, /* ret */
    };

    memcpy(arena + RMAG_CAVE_VA, RMAG_CAVE_BYTES, sizeof(RMAG_CAVE_BYTES));
    memcpy(arena + RMAG_RESUME_VA, stub_stock_resume, sizeof(stub_stock_resume));

    /* Populate synthetic pb_block header + 16-byte indirect jump stub at +0x80 -> a64_fake_haita_hook */
    struct rmag_hdr *hdr = (struct rmag_hdr *)blk;
    memset(blk, 0, 4096u);
    hdr->magic        = RMAG_MAGIC;
    hdr->version      = RMAG_VERSION;
    hdr->base         = (u64)(uintptr_t)arena;
    hdr->data         = (u64)(uintptr_t)&g_rmag_host_data;
    hdr->e_avail      = 0x40u;
    hdr->e_haita_hook = 0x80u;

    uint64_t target_fn = (uint64_t)(uintptr_t)a64_fake_haita_hook;
    uint32_t jump_stub[4] = {
        0x58000050u, /* ldr x16, #8 */
        0xD61F0200u, /* br  x16 */
        (uint32_t)(target_fn & 0xFFFFFFFFULL),
        (uint32_t)(target_fn >> 32u),
    };
    memcpy(blk + 0x80u, jump_stub, sizeof(jump_stub));

    /* Wire LEAF_VA(0x05AB4BC8) + 0xA8 = 0x05AB4C70 -> blk + 0x40 */
    uint64_t avail_ptr = (uint64_t)(uintptr_t)(blk + 0x40u);
    memcpy(arena + 0x05AB4C70UL, &avail_ptr, sizeof(avail_ptr));

    /* Make cave, resume stub, and blk RX and flush instruction caches */
    if (mprotect(arena + (RMAG_CAVE_VA & ~0xFFFUL), 4096UL, PROT_READ | PROT_EXEC) != 0 ||
        mprotect(arena + (RMAG_RESUME_VA & ~0xFFFUL), 4096UL, PROT_READ | PROT_EXEC) != 0 ||
        mprotect(blk, 4096UL, PROT_READ | PROT_EXEC) != 0) {
        munmap(blk, 4096UL);
        munmap(arena, arena_sz);
        return 1;
    }
    __builtin___clear_cache((char *)(arena + RMAG_CAVE_VA),
                            (char *)(arena + RMAG_CAVE_VA + sizeof(RMAG_CAVE_BYTES)));
    __builtin___clear_cache((char *)(arena + RMAG_RESUME_VA),
                            (char *)(arena + RMAG_RESUME_VA + sizeof(stub_stock_resume)));
    __builtin___clear_cache((char *)blk, (char *)(blk + 4096UL));

    typedef u32 (*tramp_fn_t)(void);
    tramp_fn_t tramp = (tramp_fn_t)(arena + RMAG_TRAMP_AVAIL_VA);

    reset_env();
    g_a64_cave_hook_calls = 0u;

    /* Case 1: Row 0 (Off) -> fast-path stock (0 calls to hook, returns 1!) */
    g_rmag_host_data.mode = RMAG_ROW_OFF;
    g_mock_rec_status = 1u;
    CHECK(tramp() == 1u);
    CHECK(g_a64_cave_hook_calls == 0u);

    /* Case 2: Row 3 (Read-Only Probe) -> fast-path stock (0 calls to hook, returns 1!) */
    g_rmag_host_data.mode = RMAG_ROW_PROBE;
    CHECK(tramp() == 1u);
    CHECK(g_a64_cave_hook_calls == 0u);

    /* Case 3: Row 1 (Auto) during Normal Movie REC -> LIFTS HAITA (returns 0 = AVAILABLE!) */
    g_rmag_host_data.mode = RMAG_ROW_AUTO;
    g_mock_sysmode        = RMAG_SYSMODE_MOVIE;
    g_mock_smode          = 12u;
    g_mock_rec_status     = 1u;
    g_mock_uvc            = 0u;
    CHECK(tramp() == 0u);
    CHECK(g_a64_cave_hook_calls == 1u);
    CHECK(g_rmag_host_data.haita_lifts == 1u);

    /* Case 4: Row 2 (HUD Pill) during Normal Movie REC (RecStatus=2) -> LIFTS HAITA (returns 0!) */
    g_rmag_host_data.mode = RMAG_ROW_PILL;
    g_mock_smode          = 27u;
    g_mock_rec_status     = 2u;
    CHECK(tramp() == 0u);
    CHECK(g_a64_cave_hook_calls == 2u);
    CHECK(g_rmag_host_data.haita_lifts == 2u);

    /* Case 5: S&Q / HFR (smode=17) -> hook refuses, cave falls back cleanly to stock (returns 1!) */
    g_mock_smode = 17u;
    CHECK(tramp() == 1u);
    CHECK(g_a64_cave_hook_calls == 3u);
    CHECK(g_rmag_host_data.sq_refusals == 1u);

    /* Case 6: Movie Standby (RecStatus=0) -> falls back to stock (returns 1!) */
    g_mock_smode      = 12u;
    g_mock_rec_status = 0u;
    CHECK(tramp() == 1u);
    CHECK(g_a64_cave_hook_calls == 4u);

    /* Case 7: Stills (sysmode=2) -> falls back to stock (returns 1!) */
    g_mock_sysmode    = RMAG_SYSMODE_STILL;
    g_mock_rec_status = 1u;
    CHECK(tramp() == 1u);
    CHECK(g_a64_cave_hook_calls == 5u);

    /* Case 8: Shutdown == 1 -> fast-path stock (0 calls to hook, returns 1!) */
    g_mock_sysmode            = RMAG_SYSMODE_MOVIE;
    g_rmag_host_data.shutdown = 1u;
    CHECK(tramp() == 1u);
    CHECK(g_a64_cave_hook_calls == 5u);

    /* Case 9: L38 torn down (LEAF_VA+0xA8 restored to stock inside appFw) -> fast-path stock! */
    g_rmag_host_data.shutdown = 0u;
    uint64_t stock_ptr = (uint64_t)(uintptr_t)(arena + 0x01BED528UL);
    memcpy(arena + 0x05AB4C70UL, &stock_ptr, sizeof(stock_ptr));
    CHECK(tramp() == 1u);
    CHECK(g_a64_cave_hook_calls == 5u);

    munmap(blk, 4096UL);
    munmap(arena, arena_sz);
    printf("REAL AArch64 CAVE EXEC VERIFIED (9/9 fast-path, lift, S&Q-refuse, standby, stills, shutdown & L38-torn-down paths PASS!)\n");
    return 0;
}
#endif

int main(void) {
    if (test_mode_bitmasks_and_haita_gate() != 0)     return 1;
    if (test_callbacks_and_hook_logic() != 0)         return 1;
    if (test_hud_pill_and_movie_stop_tracker() != 0)  return 1;
    if (test_readonly_probe_card_and_teardown() != 0) return 1;
    if (test_scrmgr_resolver() != 0)                  return 1;
#if defined(__aarch64__) && defined(__linux__) && defined(RMAG_HAS_CAVE_BYTES)
    if (run_real_aarch64_cave_exec_test() != 0)       return 1;
#endif
    printf("ALL %d UNIT ASSERTIONS PASSED (rec_mag_c2_v1: HAITA Gate + S&Q Refusal + MOVIE STOP Tracker + NATV HUD Pill + RO CP 0x09->0x65 Probe + L38 Teardown)\n",
           g_asserts);
    return 0;
}
