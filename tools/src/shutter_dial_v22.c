/*
 * shutter_dial_v22.c (Wave 19 F-01 Fixed) — Zero-Glitch Deterministic Shutter Angle <-> Speed Engine
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) appFw.so RX code cave (0x1656b00..0x16572ff)
 *
 * Wave 19 Critical Fix (F-01 — 180 deg -> 1/40 3-Stage Async Overwrite Race):
 *   - NEVER calls appfw_shut_drive while *appfw_shut_busy() != 0 (removed flush_busy=1 override completely!).
 *   - Uses verified 4-byte aligned .bss padding word at (appfw_shut_busy() + 4) (appFw + 0x804937c,
 *     zero callers in appFw.so, 0 ADRP, 0 .data/.bss!) as `pending_exit_ang` (0=inactive, else ang_i+1).
 *   - On Angle -> Speed (C2/UI/Menu): commits mode=0, arms pending_exit_ang, calls sync_shutter(-1):
 *     if shut_busy==0 drives once immediately (clearing pending on 0 clicks); if shut_busy!=0 emits
 *     ZERO busy drives and lets 0x2dbe9d4 auto_resync_hook converge cleanly from ground-truth ss!
 *   - In dial_mode_shutter_hook (0x1b08768, physical Speed dial) & Speed -> Angle: clears pending_exit_ang=0
 *     immediately so manual Speed dial turns always win!
 */

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;

typedef struct {
    u64 count0;
    u64 count;
    u32 disp[82];
    u64 keys[82];
} shut_table_out_t;

_Static_assert(sizeof(shut_table_out_t) == 0x3e8u, "shut_table_out_t must be 0x3e8 bytes");
_Static_assert(__builtin_offsetof(shut_table_out_t, keys) == 0x158u, "keys must be at +0x158");

extern u32 *appfw_system_mode(void);        /* 0x285f040: 2=Still, 3=Movie */
extern u32 *appfw_exp_mode(void);           /* 0x287a4d0: ExposureMode 0..29 */
extern u32 *appfw_flex_tv_mode(void);       /* 0x2869084: Flex Tv 0=Auto, 1=Manual */
extern u32 *appfw_var_shutter(void);        /* 0x286ecb0: Var. Shutter 1=Off, 0=On */
extern u32 *appfw_mode_shutter(void);       /* 0x2868e04: 0=Speed, 1=Angle */
extern u32 *appfw_shutter_angle(void);      /* 0x2868e54: 0x0A..0x1C */
extern u32 *appfw_shutter_speed(void);      /* 0x28636ac: 9 x u32 */
extern u32 *appfw_exp_step(void);           /* 0x2869174: 1=0.3EV, 0=0.5EV */
extern u32 *appfw_no_bulb(void);            /* 0x289000c: BULB suppress flag */
extern u8  *appfw_shut_busy(void);          /* 0x28a4e44: u8 @ 0x8049378; +4 @ 0x804937c is verified 4B pad */
extern int *appfw_shut_accum(void);         /* 0x285f130: in-flight signed SHUT_DRIVE clicks */
extern u32 *appfw_movie_fmt(void);          /* 0x286608c */
extern u32 *appfw_movie_fmt_bak(void);      /* 0x28660a0 */
extern u32 *appfw_fps_fmt5(void);           /* 0x28660dc */
extern u32 *appfw_sq_fps(void);             /* 0x286680c */
extern void appfw_lock(void *guard);        /* 0x2e06cc0 */
extern void appfw_unlock(void *guard);      /* 0x2e068cc */
extern void appfw_ctx_init(void *ctx);      /* 0x251dd4c */
extern void appfw_ctx_fini(void *ctx);      /* 0x251dd5c */
extern void appfw_set_mode_tx(void *ctx, u32 mode);           /* 0x256e10c */
extern void appfw_set_angle_tx(void *ctx, u32 ang);           /* 0x26845ec */
extern void appfw_set_flex_tv_tx(void *ctx, u32 mode);        /* 0x2608164 */
extern shut_table_out_t appfw_build_shut_table(
    const u32 *ss, u32 step_mode, u32 no_bulb, u32 is_24p_a, u32 is_24p_b); /* 0x2d4c500 */
extern void appfw_shut_drive(void *ctx, int delta, int mode); /* 0x274b1f8 */

static const u8  ANG_ENUM[13] = {
    0x0A, 0x0B, 0x0E, 0x10, 0x13, 0x14, 0x15, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C
};
static const u16 ANG_DEG100[13] = {
    36000, 30000, 21600, 18000, 14400, 12000, 9000, 7200, 4500, 3000, 2250, 1125, 563
};
static const u8 MOVIE_FPS[8] = { 60, 50, 30, 25, 24, 120, 100, 24 };
static const u8 SQ_FPS[16] = {
    240, 200, 120, 100, 60, 50, 30, 25, 15, 12, 8, 6, 4, 3, 2, 1
};
static const u32 ZERO_U32 = 0u;

static inline volatile u32 *pending_exit_ang_ptr(void) {
    return (volatile u32 *)(void *)(appfw_shut_busy() + 4u);
}

__attribute__((noinline))
static int check_angle_mode(int allow_flex_auto) {
    if (*appfw_system_mode() != 3u) return 0;
    if (allow_flex_auto && *appfw_mode_shutter() == 1u) return 1;
    if (*appfw_var_shutter() == 0u) return 0;
    u32 em = *appfw_exp_mode();
    if ((em - 27u) < 3u) {
        if (*appfw_flex_tv_mode() == 1u) return 1;
        return allow_flex_auto ? 2 : 0;
    }
    if (em < 27u && ((0x06318000u >> em) & 1u) != 0u) return 1;
    return 0;
}

__attribute__((noinline))
static int is_angle_controllable(void) {
    return check_angle_mode(0);
}

__attribute__((noinline))
static int find_ang_idx(u32 ang) {
    for (int i = 0; i < 13; i++) {
        if ((u32)ANG_ENUM[i] >= ang) return i;
    }
    return 12;
}

__attribute__((noinline))
static u32 get_fps_num(void) {
    u32 em = *appfw_exp_mode();
    if (em == 20u || em == 21u || em == 28u) {
        u32 sq = *appfw_sq_fps();
        if (sq < 16u) return (u32)SQ_FPS[sq];
    }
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
    return (u32)MOVIE_FPS[fps];
}

static u64 key_to_100ns(u64 key) {
    u64 f4 = key & 0xffffffffULL;
    u64 f5 = key >> 32;
    if (f4 == 0ULL || f5 == 0ULL) return 0ULL;
    return (10000000ULL * f5 + (f4 >> 1)) / f4;
}

__attribute__((noinline))
static int nearest_key_idx(const u64 *keys, u64 count, u64 target_100ns) {
    if (target_100ns > 300000000ULL) target_100ns = 300000000ULL;
    u64 t2 = target_100ns * target_100ns;
    int prev = -1;
    u64 prev_t = 0ULL;
    for (u64 i = 0u; i < count; i++) {
        u64 t = key_to_100ns(keys[i]);
        if (t == 0ULL) continue;
        if (prev >= 0 && t2 >= prev_t * t) {
            return prev;
        }
        prev = (int)i;
        prev_t = t;
    }
    return prev;
}

/* Query Sony live filtered table (0x2d4c500).
   - want_key == 0 (sync_shutter): caller holds appfw_lock with shut_busy == 0 -> returns signed clicks!
   - want_key != 0 (Speed->Angle while shut_busy != 0): projects cur_idx + *appfw_shut_accum() -> returns key! */
__attribute__((noinline))
static u64 query_live_eff(u64 target_100ns, int want_key) {
    u32 *ss = appfw_shutter_speed();
    u32 n = ss[0], d = ss[1];
    if (n == 0u || d == 0u || n == 0xffffu || ss[4] == 0u || ss[5] == 0u) return 0ULL;
    shut_table_out_t tbl = appfw_build_shut_table(ss, *appfw_exp_step(), *appfw_no_bulb(), 0u, 0u);
    if (tbl.count == 0ULL || tbl.count > 82ULL) return 0ULL;
    int eff_idx = nearest_key_idx(tbl.keys, tbl.count, (10000000ULL * (u64)n + ((u64)d >> 1)) / (u64)d);
    if (eff_idx < 0) return 0ULL;
    if (want_key) {
        eff_idx += *appfw_shut_accum();
        int lo = (tbl.keys[0] == 0ULL) ? 1 : 0;
        if (eff_idx < lo) eff_idx = lo;
        if (eff_idx >= (int)tbl.count) eff_idx = (int)tbl.count - 1;
        return tbl.keys[eff_idx];
    }
    int tgt_idx = nearest_key_idx(tbl.keys, tbl.count, target_100ns);
    return (tgt_idx >= 0) ? (u64)(long long)(tgt_idx - eff_idx) : 0ULL;
}

/* Entry 5: Post-cpapp closed-loop auto-resync hook (0x2ded56c, 0x339703c, 0x2dbe9d4)
   STRICT INVARIANT: NEVER calls appfw_shut_drive while *appfw_shut_busy() != 0u! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_fps"), noinline))
#else
__attribute__((noinline))
#endif
void auto_resync_hook(void) {
    u8 *bp = appfw_shut_busy();
    volatile u32 *pp = (volatile u32 *)(void *)(bp + 4u);
    u32 mode = *appfw_mode_shutter();
    if (!mode && !*pp) return;
    if (!is_angle_controllable()) {
        if (!mode) *pp = 0u;
        return;
    }

    u64 lk[2];
    appfw_lock(lk);
    if (*bp == 0u) {
        int ang_i;
        if (!mode) {
            u32 p = *pp;
            if (!p) goto done;
            ang_i = (int)(p - 1u);
        } else {
            ang_i = find_ang_idx(*appfw_shutter_angle());
        }
        u32 fps = get_fps_num();
        u64 target_100ns = (2500ULL * (u64)ANG_DEG100[ang_i] + 4ULL * (u64)fps) / (9ULL * (u64)fps);
        int clicks = (int)query_live_eff(target_100ns, 0);
        if (clicks != 0) {
            u64 lctx[4];
            appfw_ctx_init(lctx);
            appfw_shut_drive(lctx, clicks, 0);
            appfw_ctx_fini(lctx);
        } else if (!mode) {
            *pp = 0u;
        }
    }
done:
    appfw_unlock(lk);
}

__attribute__((noinline))
static void switch_shutter_mode(void *ctx, u32 new_mode) {
    if (*appfw_mode_shutter() == new_mode) return;

    if (new_mode == 1u) {
        int elig = check_angle_mode(1);
        if (!elig) return;
        *pending_exit_ang_ptr() = 0u;
        if (elig == 2) appfw_set_flex_tv_tx(ctx, 1u);

        u32 ss_num, ss_den, fps_num;
        u64 lk[2];
        appfw_lock(lk);
        u32 *ss = appfw_shutter_speed();
        ss_num  = ss[0];
        ss_den  = ss[1];
        fps_num = get_fps_num();
        if (*appfw_shut_busy() != 0u) {
            u64 ek = query_live_eff(0ULL, 1);
            if (ek != 0ULL) {
                ss_num = (u32)(ek >> 32);
                ss_den = (u32)ek;
            }
        }
        appfw_unlock(lk);

        int ang_idx = -1;
        if (ss_num != 0u && ss_den != 0u && ss_num != 0xffffu) {
            u64 deg100 = (36000ULL * (u64)fps_num * (u64)ss_num + ((u64)ss_den >> 1)) / (u64)ss_den;
            if (deg100 > 36000ULL) deg100 = 36000ULL;
            u64 d2 = deg100 * deg100;
            ang_idx = 12;
            for (int i = 0; i < 12; i++) {
                if (d2 >= (u64)ANG_DEG100[i] * (u64)ANG_DEG100[i + 1]) {
                    ang_idx = i;
                    break;
                }
            }
            appfw_set_angle_tx(ctx, (u32)ANG_ENUM[ang_idx]);
        }
        appfw_set_mode_tx(ctx, 1u);
        auto_resync_hook();
        return;
    }

    appfw_set_mode_tx(ctx, 0u);
    if (is_angle_controllable()) {
        *pending_exit_ang_ptr() = (u32)(find_ang_idx(*appfw_shutter_angle()) + 1);
        auto_resync_hook();
    }
}

void ui_set_mode_hook(u32 new_mode);

/* Entry 1 (0x1656b00): C2/Trash button toggle in Movie mode */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_toggle")))
#endif
int toggle_shutter_mode(void) {
    if (!check_angle_mode(1)) return 0;
    ui_set_mode_hook((*appfw_mode_shutter()) ^ 1u);
    return 1;
}

/* Entry 2: Hooked at 0x268448c (step_shutter_angle) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_step")))
#endif
void angle_step_hook(void *ctx, int delta) {
    if (!is_angle_controllable()) return;
    if (delta != 0) {
        int old_i = find_ang_idx(*appfw_shutter_angle());
        int new_i = old_i + delta;
        if (new_i < 0)  new_i = 0;
        if (new_i > 12) new_i = 12;
        if (new_i != old_i) {
            appfw_set_angle_tx(ctx, (u32)ANG_ENUM[new_i]);
            return;
        }
    }
    auto_resync_hook();
}

/* Entry 3: Hooked at 0x1c25654 (native MENU -> Shutter Mode) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_mode")))
#endif
void menu_set_mode_hook(void *ctx, u32 new_mode) {
    switch_shutter_mode(ctx, new_mode);
}

/* Entry 4: Hooked at 0x1c25694 (native MENU -> Shutter Angle) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_angle")))
#endif
void menu_set_angle_hook(void *ctx, u32 new_ang) {
    if (is_angle_controllable()) appfw_set_angle_tx(ctx, new_ang);
}

/* Entry 6: Hooked at 0x1bfe194 (Touch / Fn / Big6 / Main1 Shutter Mode) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_ui_mode")))
#endif
void ui_set_mode_hook(u32 new_mode) {
    u64 ctx[4];
    appfw_ctx_init(ctx);
    switch_shutter_mode(ctx, new_mode);
    appfw_ctx_fini(ctx);
}

/* Entry 7: Hooked at 0x28a9fbc (angle_inhibit getter) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_ang_inh")))
#endif
const u8 *angle_inhibit_hook(void) {
    return is_angle_controllable() ? (const u8 *)&ZERO_U32 : &SQ_FPS[15];
}

/* Entry 8: Hooked at 0x1b08768 (physical shutter dial handler 0x1b08738, under appfw_lock).
   Gates returning Angle (*mp) on is_angle_controllable() so switching Movie M/S -> P/A/iAuto/Flex-Auto
   cleanly returns Speed (&ZERO_U32) instead of leaving a frozen stale 180.0 deg readout & dead dial.
   Clears pending_exit_ang=0 immediately whenever manual Speed dial runs, so manual Speed turns always win! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_dial_mode")))
#endif
const u32 *dial_mode_shutter_hook(void) {
    if (is_angle_controllable()) {
        const u32 *mp = appfw_mode_shutter();
        if (*mp != 0u) return mp;
    }
    *pending_exit_ang_ptr() = 0u;
    return &ZERO_U32;
}

/* Entry 9: Hooked at 0x2868e28 (RET of mode_shutter meta getter 0x2868e18) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_clr_mode")))
#endif
u8 *clr_mode_hook(u8 *meta) {
    if (check_angle_mode(1)) {
        meta[0x14] = 0u;
        meta[0x15] = 0u;
        meta[0x16] = 0u;
    }
    return meta;
}

/* Entry 10: Hooked at 0x2868e78 (RET of shutter_angle meta getter 0x2868e68) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_clr_ang")))
#endif
u8 *clr_ang_hook(u8 *meta) {
    if (is_angle_controllable()) {
#pragma clang loop unroll(disable)
        for (u32 i = 5u; i < 14u; i++) {
            ((u32 *)meta)[i] = 0u;
        }
    }
    return meta;
}
