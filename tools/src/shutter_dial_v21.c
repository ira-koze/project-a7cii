/*
 * shutter_dial_v21.c — Complete Closed-Loop Shutter Angle <-> Shutter Speed Sync
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) appFw.so RX code cave (0x1656b00..0x16572ff)
 *
 * v21 FIXES ALL THREE LIVE SYNC BUGS FOUND IN v20:
 *   1. Touch/Fn/Big6/Remote Angle Picker fix (angle_step_hook @ 0x268448c):
 *      Sony's direct angle setters (0x1b1f3b4 Touch/Fn/Big6, 0x1b1abc8 UI/Remote, 0x2684520)
 *      write *0x2868e54 and call 0x268448c(ctx, delta=0). v20 dropped delta==0!
 *      v21 drives sync_shutter(-1, -1, 0) on delta==0 when in Angle mode & idle, and tracks
 *      was_busy across appfw_set_angle_tx so dial turns & menu picks drive EXACTLY ONCE (0 double-drive).
 *   2. Touch/Fn/Big6 Shutter Mode Switch fix (ui_set_mode_hook @ 0x1bfe194, MID 0x1b1 +0x80):
 *      0x1b1ab80 -> 0x1b6ec2c -> 0x1bfe194 previously wrote *0x2868e04 directly, bypassing
 *      switch_shutter_mode. v21 hooks 0x1bfe194 -> switch_shutter_mode (0 recursion since
 *      appfw_set_mode_tx calls 0x1bfe160, never 0x1bfe194).
 *   3. Auto-Resync Inhibit Bug + 24p Live-Table Graceful Probe (auto_resync_hook & sync_shutter):
 *      v20 checked *appfw_shut_inhibit() (0x28a9fa8) inside auto_resync_hook — but Sony sets
 *      0x28a9fa8 = 1 ("Shutter Speed dial inhibited") whenever mode_shutter == 1 (Angle mode!),
 *      which silenced auto_resync_hook 100% of the time in Angle mode!
 *      v21 replaces that with Sony's exact ExposureMode (0x287a4d0) manual-shutter bitmask
 *      (MOVIE_S=14, MOVIE_M=15, MOVIE_FLEX=27, SQ_S=19, SQ_M=20, SQ_FLEX=28, TL_S=24, TL_M=25,
 *      TL_FLEX=29 -> 0x3b18c000u), keeping P/A/iAuto/Stills 100% untouched while enabling
 *      live 24p<->60p/120p & HD<->4K auto-resync in Angle mode. Also probes non-cine standard
 *      1/25, 1/50, 1/100 cleanly if cpapp's live 24p table omits 1/24, 1/48, 1/96 (0 ping-pong).
 *
 * Hard invariants: ZERO mutable globals (.data = 0, .bss = 0) — cave is r-xp.
 */

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;
typedef unsigned long long u64;

extern u32 *appfw_system_mode(void);        /* 0x285f040 */
extern u32 *appfw_exp_mode(void);           /* 0x287a4d0: ExposureMode 0..29 */
extern u32 *appfw_mode_shutter(void);       /* 0x2868e04 */
extern u32 *appfw_shutter_angle(void);      /* 0x2868e54 */
extern u32 *appfw_shutter_speed(void);      /* 0x28636ac: { u32 num, u32 den, ... } */
extern u8  *appfw_shut_busy(void);          /* 0x28a4e44: 1 while SHUT_DRIVE in flight */
extern u32 *appfw_movie_fmt(void);          /* 0x286608c: mid 0x022 (5..11, 12='-') */
extern u32 *appfw_movie_fmt_bak(void);      /* 0x28660a0: backup mid 0x022 when fmt == 12 */
extern u32 *appfw_fps_fmt5(void);           /* 0x28660dc: normal-Movie fmt 5..11 fps slots */
extern u32  appfw_is_24p_a(void);           /* 0x2e052a8 -> 0x1b6d274 */
extern u32  appfw_is_24p_b(void);           /* 0x2e052ac -> 0x1b6d29c */
extern void appfw_ctx_init(void *ctx);      /* 0x251dd4c */
extern void appfw_ctx_fini(void *ctx);      /* 0x251dd5c */
extern void appfw_set_mode_tx(void *ctx, u32 mode);           /* 0x256e10c */
extern void appfw_set_angle_tx(void *ctx, u32 ang);           /* 0x26845ec */
extern u32  appfw_calc_shut_delta(void *ctx, u64 target_ss);  /* 0x2537a7c */
extern void appfw_shut_drive(void *ctx, int delta, int mode); /* 0x274b1f8: +delta=FASTER */

/* 13 cinema shutter angles: Sony enum codes (0x2dff730) & degrees * 100 (strictly descending) */
static const u8  ANG_ENUM[13] = {
    0x0A, 0x0B, 0x0E, 0x10, 0x13, 0x14, 0x15, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C
};
static const u16 ANG_DEG100[13] = {
    36000, 30000, 21600, 18000, 14400, 12000, 9000, 7200, 4500, 3000, 2250, 1125, 563
};
/* Base 24p/25p 1/3-EV index in standard 34-entry scale (exact EV match to 360*fps/deg) */
static const u8  ANG_STD_IDX[13] = { 8, 9, 10, 11, 12, 13, 14, 15, 17, 19, 20, 23, 26 };

/* Unified REC_FRAME_RATE enum (0..7) -> real numeric FPS & 1/3-EV shift from 24p/25p */
static const u8 FPS_NUM[8] = { 60, 50, 30, 25, 24, 120, 100, 24 };
static const u8 FPS_OFF[8] = {  4,  3,  1,  0,  0,   7,   6,  0 };

/* Full 37-entry Sony movie shutter table (0x4b84510): indices 8 (1/24), 12 (1/48), 16 (1/96)
   are active only when Sony's 24p cinema shutter table predicate (0x2e052a8 | 0x2e052ac) is non-zero. */
static const u16 SS[37] = {
    4, 5, 6, 8, 10, 13, 15, 20, 24, 25, 30, 40, 48, 50, 60, 80,
    96, 100, 125, 160, 200, 250, 320, 400, 500, 640, 800, 1000,
    1250, 1600, 2000, 2500, 3200, 4000, 5000, 6400, 8000
};

/* Manual shutter ExposureModes (0x287a4d0): Movie S(14)/M(15)/Flex(27), S&Q S(19)/M(20)/Flex(28),
   TimeLapse S(24)/M(25)/Flex(29). Strictly excludes P/A/Auto and Stills(0..11). */
static int is_manual_shutter_mode(void) {
    u32 em = *appfw_exp_mode();
    if (em >= 30u) return 0;
    return ((0x3b18c000u >> em) & 1u) != 0u;
}

__attribute__((noinline))
static int find_ang_idx(u32 ang) {
    for (int i = 0; i < 13; i++) {
        if ((u32)ANG_ENUM[i] >= ang) return i;
    }
    return 12;
}

__attribute__((noinline))
static u32 get_fps_enum(void) {
    u32 fmt = *appfw_movie_fmt();
    if (fmt == 12u) fmt = *appfw_movie_fmt_bak();
    u32 idx = fmt - 5u;
    u32 fps = 4u;
    if (idx < 7u) {
        u32 *slot = appfw_fps_fmt5() + idx * 10u;
        fps = slot[0];
        if (fps == 8u) fps = slot[2];
        if (fps >= 8u) fps = 4u;
    }
    return fps;
}

__attribute__((noinline))
static int nearest_ss_idx(u32 den, int cine) {
    if (den > 8000u) den = 8000u;
    u32 d2 = den * den;
    int prev = 0;
    for (int i = 1; i < 37; i++) {
        if (!cine && (i == 8 || i == 12 || i == 16)) continue;
        if (d2 < (u32)SS[prev] * (u32)SS[i]) return prev;
        prev = i;
    }
    return prev;
}

__attribute__((noinline))
static int angle_to_ss_idx(int ang_idx, u32 fps_enum, int cine) {
    int s = (int)ANG_STD_IDX[ang_idx] + (int)FPS_OFF[fps_enum];
    if (s > 33) s = 33;
    int t = s - ((cine && FPS_NUM[fps_enum] == 24u) ? 1 : 0);
    return s + (t >= 8) + (t >= 11) + (t >= 14);
}

static int ss_rank(int i, int cine) {
    return cine ? i : (i - (i > 8) - (i > 12) - (i > 16));
}

/* Unified shutter driver (Movie mode only: *appfw_system_mode() == 3u):
   old_ang_i >= 0 => fast-dial relative step (shut_busy != 0): exact live-table rank delta.
   old_ang_i < 0, strict == 0 => user action: live calc_shut_delta (with 24p std probe) + 37-entry fallback.
   old_ang_i < 0, strict != 0 => automatic closed-loop sync: live calc_shut_delta ONLY
                                 (manual shutter ExposureModes only; waits for cpapp table/bounds; 0 loops). */
__attribute__((noinline))
static void sync_shutter(int old_ang_i, int new_ang_i, int strict) {
    if (*appfw_system_mode() != 3u) return;
    if (strict && (!is_manual_shutter_mode() || *appfw_shut_busy() != 0u)) return;
    if (new_ang_i < 0) new_ang_i = find_ang_idx(*appfw_shutter_angle());
    int cine = (((appfw_is_24p_a() | appfw_is_24p_b()) & 0xffu) != 0u) ? 1 : 0;
    u32 fps_enum = get_fps_enum();
    int tgt_i = angle_to_ss_idx(new_ang_i, fps_enum, cine);
    u32 tgt_den = (u32)SS[tgt_i];

    u32 cur_d = 0u;
    if (old_ang_i < 0) {
        u32 *ss = appfw_shutter_speed();
        if (ss[0] == 1u) cur_d = ss[1];
        if (cur_d == tgt_den) return;
    }

    u64 lctx[4];
    appfw_ctx_init(lctx);

    int clicks = 0;
    int from_i = -1;
    if (old_ang_i >= 0) {
        from_i = angle_to_ss_idx(old_ang_i, fps_enum, cine);
    } else {
        clicks = (int)(signed char)appfw_calc_shut_delta(lctx, (1ULL << 32) | (u64)tgt_den);
        if (clicks == 0 && cine != 0) {
            /* Graceful probe when cpapp's live 24p table uses 1/25, 1/50, 1/100 instead of 1/24, 1/48, 1/96 */
            int std_i = angle_to_ss_idx(new_ang_i, fps_enum, 0);
            u32 std_den = (u32)SS[std_i];
            if (std_den != tgt_den) {
                if (cur_d == std_den) { appfw_ctx_fini(lctx); return; }
                clicks = (int)(signed char)appfw_calc_shut_delta(lctx, (1ULL << 32) | (u64)std_den);
                if (clicks != 0) { tgt_i = std_i; cine = 0; }
            }
        }
        if (clicks == 0 && !strict) from_i = nearest_ss_idx(cur_d, cine);
    }

    if (from_i >= 0) {
        clicks = ss_rank(tgt_i, cine) - ss_rank(from_i, cine);
    }
    if (clicks > 36)  clicks = 36;
    if (clicks < -36) clicks = -36;
    if (clicks != 0) appfw_shut_drive(lctx, clicks, 0);
    appfw_ctx_fini(lctx);
}

__attribute__((noinline))
static void switch_shutter_mode(void *ctx, u32 new_mode) {
    u32 old_mode = *appfw_mode_shutter();
    if (*appfw_system_mode() == 3u && (old_mode | new_mode) != 0u) {
        if (old_mode == 0u) {
            /* Speed -> Angle: snap angle to current speed while mode==0 (so set_angle_tx's inner
               angle_step_hook(0) is a no-op), commit mode=1, then drive ONCE. */
            u32 *ss = appfw_shutter_speed();
            int ang_idx = 0;
            if (ss[0] == 1u && ss[1] != 0u) {
                u32 fps_num = (u32)FPS_NUM[get_fps_enum()];
                u32 deg100 = (36000u * fps_num + ss[1] / 2u) / ss[1];
                if (deg100 < 36000u) {
                    u32 d2 = deg100 * deg100;
                    ang_idx = 12;
                    for (int i = 0; i < 12; i++) {
                        if (d2 >= (u32)ANG_DEG100[i] * (u32)ANG_DEG100[i + 1]) { ang_idx = i; break; }
                    }
                }
            }
            appfw_set_angle_tx(ctx, (u32)ANG_ENUM[ang_idx]);
            appfw_set_mode_tx(ctx, new_mode);
            sync_shutter(-1, ang_idx, 0);
            return;
        }
        /* Angle -> Speed (or Angle -> Angle): converge shutter BEFORE leaving Angle mode. */
        sync_shutter(-1, -1, 0);
    }
    appfw_set_mode_tx(ctx, new_mode);
}

/* Entry 1 (0x1656b00): C2/Trash button toggle in Movie mode */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_toggle")))
#endif
int toggle_shutter_mode(void) {
    if (*appfw_system_mode() != 3u) return 0;
    u64 ctx[4];
    appfw_ctx_init(ctx);
    switch_shutter_mode(ctx, (*appfw_mode_shutter()) ^ 1u);
    appfw_ctx_fini(ctx);
    return 1;
}

/* Entry 2: Replaces 0x268448c (step_shutter_angle) -> dial, touch +/-, touch/Fn/Big6 picker (delta=0), remote */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_step")))
#endif
void angle_step_hook(void *ctx, int delta) {
    if (delta == 0) {
        if (*appfw_mode_shutter() == 1u && *appfw_shut_busy() == 0u) {
            sync_shutter(-1, -1, 0);
        }
        return;
    }

    int old_i = find_ang_idx(*appfw_shutter_angle());
    int new_i = old_i + delta;
    if (new_i < 0)  new_i = 0;
    if (new_i > 12) new_i = 12;

    u8 was_busy = *appfw_shut_busy();
    if (new_i != old_i) {
        /* appfw_set_angle_tx -> 0x2684520 invokes angle_step_hook(ctx, 0) internally!
           If idle in Angle mode, that inner call already synced once -> 0 double-drive. */
        appfw_set_angle_tx(ctx, (u32)ANG_ENUM[new_i]);
        if (was_busy != 0u || *appfw_mode_shutter() != 1u) {
            sync_shutter((was_busy != 0u) ? old_i : -1, new_i, 0);
        }
    } else if (was_busy == 0u) {
        sync_shutter(-1, new_i, 0);
    }
}

/* Entry 3: Hooked at 0x1c25654 (native MENU -> Shutter Mode setter) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_mode")))
#endif
void menu_set_mode_hook(void *ctx, u32 new_mode) {
    switch_shutter_mode(ctx, new_mode);
}

/* Entry 4: Hooked at 0x1c25694 (native MENU -> Shutter Angle setter) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_angle")))
#endif
void menu_set_angle_hook(void *ctx, u32 new_ang) {
    u8 was_busy = *appfw_shut_busy();
    appfw_set_angle_tx(ctx, new_ang);
    if (was_busy != 0u || *appfw_mode_shutter() != 1u) {
        sync_shutter(-1, find_ang_idx(new_ang), 0);
    }
}

/* Entry 5: Closed-loop post-commit & post-cpapp auto-resync hook (0x2d9e568 & 0x2ded56c) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_fps")))
#endif
void auto_resync_hook(void) {
    if (*appfw_mode_shutter() == 1u) {
        sync_shutter(-1, -1, 1);
    }
}

/* Entry 6: Hooked at 0x1bfe194 (MID 0x1b1 +0x80: Touch / Fn / Big6 Shutter Mode setter) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_ui_mode")))
#endif
void ui_set_mode_hook(u32 new_mode) {
    u64 ctx[4];
    appfw_ctx_init(ctx);
    switch_shutter_mode(ctx, new_mode);
    appfw_ctx_fini(ctx);
}
