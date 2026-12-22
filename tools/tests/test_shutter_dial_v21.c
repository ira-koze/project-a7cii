/* Host unit test for shutter_dial_v21.c — models REAL appFw.so 0x2684520 (set_angle_tx calls
   angle_step_hook(0) internally!), Touch/Fn/Big6 direct angle picker (0x1b1f3b4), Touch/Fn/Big6
   mode switch (0x1bfe194), Angle-mode auto_resync with ExposureMode P/A/S/M/Flex, 24p std-table
   probe (1/25->1/50 when cpapp omits 1/24/1/48), and exact user-reported regression sequence! */
#include <stdio.h>
#include <stdlib.h>

#include "shutter_dial_v21.c"

static u32 g_sys = 3u, g_exp = 15u /* MOVIE_M */, g_mode = 1u, g_ang = 0x10u;
static u32 g_ss[2] = { 1u, 48u };
static u8  g_busy = 0u;
static u32 g_fmt = 7u, g_fmt_bak = 7u; /* XAVC S 4K */
static u32 g_fps_slots[7 * 10];
static u32 g_cine_a = 1u, g_cine_b = 0u;
static u32 g_live_min_den = 4u, g_live_max_den = 8000u;
static int g_live_cine = 1;
static int g_appfw_has_cine = 1; /* whether 0x2d4c500 table includes 1/24, 1/48, 1/96 */
static int g_drives = 0, g_last_delta = 0;
static u32 g_mode_at_drive = 99u;

u32 *appfw_system_mode(void)   { return &g_sys; }
u32 *appfw_exp_mode(void)      { return &g_exp; }
u32 *appfw_mode_shutter(void)  { return &g_mode; }
u32 *appfw_shutter_angle(void) { return &g_ang; }
u32 *appfw_shutter_speed(void) { return g_ss; }
u8  *appfw_shut_busy(void)     { return &g_busy; }
u32 *appfw_movie_fmt(void)     { return &g_fmt; }
u32 *appfw_movie_fmt_bak(void) { return &g_fmt_bak; }
u32 *appfw_fps_fmt5(void)      { return g_fps_slots; }
u32  appfw_is_24p_a(void)      { return g_cine_a; }
u32  appfw_is_24p_b(void)      { return g_cine_b; }
void appfw_ctx_init(void *c)   { (void)c; }
void appfw_ctx_fini(void *c)   { (void)c; }
void appfw_set_mode_tx(void *c, u32 m)  { (void)c; g_mode = m; }

/* REAL appFw.so 0x2684520 behavior: writes *0x2868e54 AND invokes 0x268448c(ctx, 0)! */
void appfw_set_angle_tx(void *c, u32 a) {
    g_ang = a;
    angle_step_hook(c, 0);
}

static int idx_in_live_table(u32 den, int cine, u32 lo, u32 hi) {
    int rank = 0;
    for (int i = 0; i < 37; i++) {
        if (!cine && (i == 8 || i == 12 || i == 16)) continue;
        if (SS[i] < lo || SS[i] > hi) continue;
        if (SS[i] == den) return rank;
        rank++;
    }
    return -1;
}

u32 appfw_calc_shut_delta(void *c, u64 target_ss) {
    (void)c;
    u32 tgt_den = (u32)(target_ss & 0xffffffffULL);
    int cine = ((g_cine_a | g_cine_b) && g_appfw_has_cine) ? 1 : 0;
    int t = idx_in_live_table(tgt_den, cine, g_live_min_den, g_live_max_den);
    int cur = (g_ss[0] == 1u) ? idx_in_live_table(g_ss[1], cine, g_live_min_den, g_live_max_den) : -1;
    if (t < 0 || cur < 0) return 0u;
    return (u32)((u8)(t - cur));
}

void appfw_shut_drive(void *c, int delta, int mode) {
    (void)c; (void)mode;
    g_drives++;
    g_last_delta = delta;
    g_mode_at_drive = g_mode;
    u16 tbl[37]; int n = 0, ci = -1;
    for (int i = 0; i < 37; i++) {
        if (!g_live_cine && (i == 8 || i == 12 || i == 16)) continue;
        if (SS[i] < g_live_min_den || SS[i] > g_live_max_den) continue;
        if (g_ss[0] == 1u && SS[i] == g_ss[1]) ci = n;
        tbl[n++] = SS[i];
    }
    if (ci >= 0) {
        int ni = ci + delta;
        if (ni < 0) ni = 0;
        if (ni >= n) ni = n - 1;
        g_ss[0] = 1u; g_ss[1] = tbl[ni];
    }
}

/* Simulates Touch / Fn / Big6 direct angle picker (0x1b1f3b4): writes g_ang, calls 0x268448c(ctx, 0) */
static void sim_touch_pick_angle(u32 ang_enum) {
    g_ang = ang_enum;
    angle_step_hook(0, 0);
}

static int fails = 0;
#define CHK(cond, msg) do { if (!(cond)) { printf("FAIL: %s (mode=%u ang=0x%x ss=1/%u drives=%d delta=%d)\n", msg, g_mode, g_ang, g_ss[1], g_drives, g_last_delta); fails++; } } while (0)

static void set_fmt_fps(u32 fmt, u32 fps) {
    g_fmt = fmt;
    g_fps_slots[(fmt - 5u) * 10u] = fps;
    g_cine_a = (fps == 4u) ? 1u : 0u;
    g_cine_b = (fps == 7u) ? 1u : 0u;
}

int main(void) {
    /* =========================================================================
       TEST 1: EXACT USER BUG REPRO (24p 1/25 -> C2 360 -> Touch 180 -> Speed -> Angle)
       Both with cpapp 37-entry (1/24, 1/48) AND cpapp 34-entry (1/25, 1/50)!
       ========================================================================= */
    for (int has_cine = 1; has_cine >= 0; has_cine--) {
        g_sys = 3u; g_exp = 15u; g_mode = 0u; g_busy = 0u;
        set_fmt_fps(7u, 4u); /* 4K 24p */
        g_live_min_den = 4u; g_live_cine = has_cine; g_appfw_has_cine = has_cine;
        g_ss[0] = 1u; g_ss[1] = 25u; g_drives = 0;

        /* Step A: Press C2 at 1/25 -> enters Angle mode at 360 deg */
        toggle_shutter_mode();
        CHK(g_mode == 1u && g_ang == 0x0Au, "Repro A: 1/25 -> C2 = 360 deg");
        CHK(g_ss[1] == (has_cine ? 24u : 25u), "Repro A: shutter 1/24 (cine) or calm 1/25 (std, 0 ping-pong)");
        CHK(g_drives == (has_cine ? 1 : 0), "Repro A: exact drive count (0 double-drive!)");

        /* Step B: User changes 360 -> 180 via Touch/Fn/Big6 (0x1b1f3b4 -> angle_step_hook(0))! */
        g_drives = 0;
        sim_touch_pick_angle(0x10u); /* 180 deg */
        CHK(g_ang == 0x10u && g_drives == 1 && g_ss[1] == (has_cine ? 48u : 50u),
            "Repro B: Touch/Big6 180 deg IMMEDIATELY drives shutter to 1/48 or 1/50!");

        /* Step C: Switch back to Shutter Speed via Touch/Fn/Big6 (0x1bfe194) OR C2 */
        g_drives = 0;
        ui_set_mode_hook(0u); /* Touch/Big6 Speed */
        CHK(g_mode == 0u && g_ss[1] == (has_cine ? 48u : 50u) && g_drives == 0,
            "Repro C: Back to Speed ALREADY shows 1/48 or 1/50 (0 extra drive needed!)");

        /* Step D: Switch back to Angle via C2 -> stays 180 deg (NEVER snaps back to 360!) */
        g_drives = 0;
        toggle_shutter_mode();
        CHK(g_mode == 1u && g_ang == 0x10u && g_ss[1] == (has_cine ? 48u : 50u) && g_drives == 0,
            "Repro D: Back to Angle stays exact 180 deg!");
    }

    /* =========================================================================
       TEST 2: User switches 24p (180 deg) -> 60p in Angle mode -> auto-resyncs
       IMMEDIATELY to 1/125 WITHOUT needing to press C2 first!
       ========================================================================= */
    g_sys = 3u; g_exp = 15u /* MOVIE_M */; g_mode = 1u; g_ang = 0x10u; g_busy = 0u;
    g_appfw_has_cine = 1; g_live_cine = 1; g_live_min_den = 4u;
    set_fmt_fps(7u, 4u); g_ss[0] = 1u; g_ss[1] = 48u;
    /* Switch to 60p: cpapp clamps 1/48->1/60 & switches to 34-entry table -> 0x2ded56c fires */
    set_fmt_fps(7u, 0u); g_ss[1] = 60u; g_live_min_den = 60u; g_live_cine = 0;
    g_drives = 0;
    auto_resync_hook();
    CHK(g_drives == 1 && g_ss[1] == 125u, "24p->60p in Angle mode auto-resyncs 1/60 -> 1/125 immediately!");
    /* Press C2 -> Speed (already 1/125!), push dial to 1/250, press C2 -> Angle = 90 deg */
    g_drives = 0;
    toggle_shutter_mode();
    CHK(g_mode == 0u && g_ss[1] == 125u && g_drives == 0, "60p Angle->Speed already at 1/125");
    g_ss[1] = 250u;
    toggle_shutter_mode();
    CHK(g_mode == 1u && g_ang == 0x15u && g_ss[1] == 250u && g_drives == 0, "60p 1/250 -> C2 = 90 deg");

    /* =========================================================================
       TEST 3: Physical Dial (0x268448c delta=+/-1) -> ZERO double-drive when idle,
       AND exact fast-dial relative step when busy!
       ========================================================================= */
    g_sys = 3u; g_exp = 15u; g_mode = 1u; g_ang = 0x10u; g_busy = 0u;
    set_fmt_fps(7u, 4u); g_live_min_den = 4u; g_live_cine = 1; g_appfw_has_cine = 1; g_ss[1] = 48u;
    g_drives = 0;
    angle_step_hook(0, +1); /* 180 -> 144 (1/60): must drive ONCE, NOT TWICE! */
    CHK(g_ang == 0x13u && g_ss[1] == 60u && g_drives == 1, "Dial +1 idle drives EXACTLY ONCE -> 1/60");
    g_drives = 0;
    angle_step_hook(0, -1); /* 144 -> 180 (1/48): must drive ONCE! */
    CHK(g_ang == 0x10u && g_ss[1] == 48u && g_drives == 1, "Dial -1 idle drives EXACTLY ONCE -> 1/48");
    /* Fast dial spin (shut_busy == 1): 180 -> 144 -> 120 */
    g_busy = 1u; g_drives = 0;
    angle_step_hook(0, +1); /* old=180(1/48), new=144(1/60): +2 clicks */
    CHK(g_ang == 0x13u && g_drives == 1 && g_last_delta == 2, "Fast dial busy drives ONCE relative +2");
    g_busy = 0u;

    /* =========================================================================
       TEST 4: Menu angle picker (0x1c25694) drives EXACTLY ONCE (no double-drive!)
       ========================================================================= */
    g_ang = 0x0Au; g_ss[1] = 24u; g_drives = 0;
    menu_set_angle_hook(0, 0x10u); /* 360 -> 180 (1/48) */
    CHK(g_ang == 0x10u && g_ss[1] == 48u && g_drives == 1, "Menu angle picker drives EXACTLY ONCE -> 1/48");

    /* =========================================================================
       TEST 5: ExposureMode guard (P/A/iAuto/Stills NEVER driven; S/M/Flex driven!)
       ========================================================================= */
    const u32 auto_modes[] = { 0u, 1u, 2u, 3u, 4u, 12u /*MOVIE_P*/, 13u /*MOVIE_A*/, 16u /*MOVIE_AUTO*/, 17u, 18u, 21u, 22u, 23u, 26u };
    for (unsigned i = 0; i < sizeof(auto_modes)/sizeof(auto_modes[0]); i++) {
        g_exp = auto_modes[i]; g_ss[1] = 500u; g_drives = 0;
        auto_resync_hook();
        CHK(g_drives == 0 && g_ss[1] == 500u, "Auto/Stills ExposureMode never driven by auto_resync");
    }
    const u32 manual_modes[] = { 14u /*MOVIE_S*/, 15u /*MOVIE_M*/, 27u /*MOVIE_FLEX*/, 19u /*SQ_S*/, 20u /*SQ_M*/, 28u /*SQ_FLEX*/ };
    for (unsigned i = 0; i < sizeof(manual_modes)/sizeof(manual_modes[0]); i++) {
        g_exp = manual_modes[i]; g_ss[1] = 500u; g_drives = 0;
        auto_resync_hook();
        CHK(g_drives == 1 && g_ss[1] == 48u, "Manual ExposureMode auto-resyncs to 1/48");
    }

    /* =========================================================================
       TEST 6: All 5 visible formats x 6 FPS rates @ 180 deg + HD 60p <-> 4K 24p races
       ========================================================================= */
    g_exp = 15u; g_mode = 1u; g_busy = 0u; g_appfw_has_cine = 1;
    const u32 fmts[5] = { 6u, 7u, 8u, 9u, 10u };
    const u32 fps_arr[6] = { 4u, 3u, 2u, 1u, 0u, 5u };
    const u32 exp180[6]  = { 48u, 50u, 60u, 100u, 125u, 250u };
    for (int f = 0; f < 5; f++) {
        for (int r = 0; r < 6; r++) {
            set_fmt_fps(fmts[f], fps_arr[r]);
            g_live_cine = (fps_arr[r] == 4u) ? 1 : 0;
            g_live_min_den = 4u;
            g_ang = 0x10u; g_ss[0] = 1u; g_ss[1] = 1000u; g_drives = 0;
            auto_resync_hook();
            CHK(g_ss[1] == exp180[r] && g_drives == 1, "Format x FPS 180 deg exact match");
        }
    }

    /* HD 60p (min=1/60) -> 4K 24p pre-cpapp waits cleanly even with 24p std probe (both 1/48 & 1/50 < 1/60!) */
    set_fmt_fps(7u, 4u); g_ss[1] = 125u; g_live_min_den = 60u; g_live_cine = 0; g_drives = 0;
    auto_resync_hook();
    CHK(g_drives == 0 && g_ss[1] == 125u, "HD60p->4K24p pre-cpapp waits cleanly (both 1/48 & 1/50 < min=1/60)");
    g_live_min_den = 4u; g_live_cine = 1;
    auto_resync_hook();
    CHK(g_drives == 1 && g_ss[1] == 48u, "HD60p->4K24p post-cpapp lands exact 1/48");

    if (fails == 0) printf("ALL SHUTTER_DIAL_V21 HOST TESTS PASSED (0 failures)\n");
    return fails ? 1 : 0;
}
