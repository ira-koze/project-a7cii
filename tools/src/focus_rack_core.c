/*
 * focus_rack_core.c — Pure Freestanding Fixed-Point Cinema Focus Rack S-Curve Controller,
 *                     Safety Guard Engine & 1-Press Custom Key State Machine
 *                     (focus_rack_c2_v1, Wave 15 Track 4)
 *
 * Included directly into both focus_rack_block.c (AArch64 PIC) and test_focus_rack_v1.c (host C).
 * ZERO floating-point, ZERO libc calls, ZERO mutable globals, ZERO NVRAM.
 */
#include "focus_rack_core.h"

/*
 * Fixed-point Q16 Hermite S-curve: s(u) = 3u^2 - 2u^3, u in [0..65536].
 * Single-rounding exact u64 proof:
 *   u <= 65536 -> u^2 <= 2^32
 *   term = 3*65536 - 2*u <= 196608 (< 2^18)
 *   u^2 * term <= 8.44e14 (< 2^50 << 2^64, zero overflow!)
 *   s = (u^2 * term + 2^31) >> 32  in [0..65536], exact symmetry s(u)+s(1-u)==65536!
 */
static u32 fr_hermite_q16(u32 u_q16) {
    if (u_q16 == 0u) return 0u;
    if (u_q16 >= 65536u) return 65536u;
    u64 u = (u64)u_q16;
    u64 num = u * u * (196608ULL - 2ULL * u);
    u64 s = (num + (1ULL << 31u)) >> 32u;
    if (s > 65536ULL) s = 65536ULL;
    return (u32)s;
}

static u32 fr_scurve_eval(u32 start_pos, u32 target_pos, u32 elapsed_ms, u32 duration_ms) {
    if (duration_ms == 0u || elapsed_ms >= duration_ms) return target_pos;
    if (elapsed_ms == 0u) return start_pos;
    u64 u64_q16 = ((u64)elapsed_ms * 65536ULL + (u64)(duration_ms >> 1u)) / (u64)duration_ms;
    u32 u_q16 = (u64_q16 >= 65536ULL) ? 65536u : (u32)u64_q16;
    u32 s_q16 = fr_hermite_q16(u_q16);
    i64 delta = (i64)target_pos - (i64)start_pos;
    i64 offset;
    if (delta >= 0) {
        offset = (i64)(((u64)delta * (u64)s_q16 + 32768ULL) >> 16u);
    } else {
        offset = -(i64)(((u64)(-delta) * (u64)s_q16 + 32768ULL) >> 16u);
    }
    i64 pos = (i64)start_pos + offset;
    if (pos < 0) pos = 0;
    if (pos > 0xFFFFFFFFLL) pos = 0xFFFFFFFFLL;
    return (u32)pos;
}

static void fr_ctrl_init(struct fr_ctrl *c, u32 start_pos, u32 target_pos,
                         u32 lens_id, u32 speed_idx) {
    c->start_pos        = start_pos;
    c->target_pos       = target_pos;
    c->expected_lens_id = lens_id;
    c->duration_ms      = fr_speed_duration_ms(speed_idx);
    c->total_dist       = fr_abs_u32_diff(target_pos, start_pos);
    c->travel_dir       = (target_pos > start_pos) ? 1 : ((target_pos < start_pos) ? -1 : 0);

    u32 tol = c->total_dist / 500u;
    if (tol < FR_MIN_SETTLE_TOL) tol = FR_MIN_SETTLE_TOL;
    if (tol > FR_MAX_SETTLE_TOL) tol = FR_MAX_SETTLE_TOL;
    c->settle_tol       = tol;

    c->use_native       = (speed_idx == FR_SPEED_SNAP) ? 1u : 0u;
    c->native_sent      = 0u;
    c->native_fallback  = 0u;

    c->elapsed_ms       = 0u;
    c->tick_count       = 0u;
    c->prev_pos         = start_pos;
    c->has_prev         = 1u;
    c->last_cmd_dir     = 0;
    c->last_cmd_kind    = FR_CMD_NONE;
    c->last_cmd_step    = 0u;
    c->cont_running     = 0u;

    /* Initial lens sensitivity estimate: ~2.0 counts/step (512 in Q8), refined online! */
    u32 init_cps = 512u;
    if (c->total_dist > 16000u)      init_cps = 2048u;
    else if (c->total_dist > 4000u)  init_cps = 1024u;
    else if (c->total_dist < 150u)   init_cps = 256u;
    c->cps_q8           = init_cps;
    c->peak_tick_delta  = 0u;

    c->opp_ticks        = 0u;
    c->stall_ticks      = 0u;
    c->settle_ticks     = 0u;
    c->best_rem         = c->total_dist;

    c->status           = FR_STEP_RUNNING;
    c->abort_reason     = FR_ERR_OK;
    c->last_ref_pos     = (i32)start_pos;
    c->last_err         = 0;
}

static void fr_emit_stop(struct fr_ctrl *c, struct fr_cmd *out, u32 status, u32 reason) {
    out->kind      = FR_CMD_STOP;
    out->dir       = 0;
    out->step      = 0u;
    out->speed     = 0u;
    out->stop_cont = c->cont_running;
    c->cont_running  = 0u;
    c->last_cmd_dir  = 0;
    c->last_cmd_kind = FR_CMD_STOP;
    c->last_cmd_step = 0u;
    c->status        = status;
    c->abort_reason  = reason;
}

static u32 fr_ctrl_step(struct fr_ctrl *c, u32 meas_pos, u32 meas_lens_id,
                        u32 read_err, u32 cancel_or_shutdown, u32 dt_ms,
                        struct fr_cmd *out_cmd) {
    out_cmd->kind      = FR_CMD_NONE;
    out_cmd->dir       = 0;
    out_cmd->step      = 0u;
    out_cmd->speed     = 0u;
    out_cmd->stop_cont = 0u;

    /* 1. Cancel / shutdown guard (highest priority) */
    if (cancel_or_shutdown != 0u) {
        fr_emit_stop(c, out_cmd, FR_STEP_ABORT, cancel_or_shutdown);
        return FR_STEP_ABORT;
    }

    /* 2. Non-AF / manual lens / IPC readback error guard */
    if (read_err != 0u || meas_lens_id == 0u) {
        fr_emit_stop(c, out_cmd, FR_STEP_ABORT, FR_ERR_NO_LENS);
        return FR_STEP_ABORT;
    }

    /* 3. Lens swap / detach guard via us_LensID */
    if (c->expected_lens_id != 0u && meas_lens_id != c->expected_lens_id) {
        fr_emit_stop(c, out_cmd, FR_STEP_ABORT, FR_ERR_LENS_SWAP);
        return FR_STEP_ABORT;
    }

    /* 4. Zero-distance trivial completion */
    if (c->total_dist <= c->settle_tol || c->travel_dir == 0) {
        fr_emit_stop(c, out_cmd, FR_STEP_DONE, FR_ERR_OK);
        return FR_STEP_DONE;
    }

    /* Advance clock & compute measured single-tick delta */
    if (dt_ms == 0u) dt_ms = FR_TICK_MS;
    if (dt_ms > 250u) dt_ms = 250u;
    c->elapsed_ms += dt_ms;
    c->tick_count++;

    i64 tick_delta = c->has_prev ? ((i64)meas_pos - (i64)c->prev_pos) : 0;
    u64 abs_delta  = (u64)fr_abs_i64(tick_delta);

    /*
     * 5. Ironclad Manual Focus Ring Touch Detection:
     *    - Case A: Motor commanded in direction d != 0, yet lens moved strongly OPPOSITE (-d)
     *      (immune to 1-2 count encoder jitter; catches immediate human twist in 20-40 ms!).
     *    - Case B: Motor coasting/idle (last_cmd_dir == 0, not native preset in flight),
     *      yet lens moved significantly (>= coast_thresh) -> human twisted ring!
     *    - Case C: Sudden huge single-tick velocity spike far above what our commanded step
     *      can produce (ring spun fast in same direction!).
     */
    u32 soft_opp_thresh = c->total_dist / 80u;
    if (soft_opp_thresh < 6u)  soft_opp_thresh = 6u;
    if (soft_opp_thresh > 40u) soft_opp_thresh = 40u;

    u32 hard_opp_thresh = c->total_dist / 32u;
    if (hard_opp_thresh < 18u)  hard_opp_thresh = 18u;
    if (hard_opp_thresh > 120u) hard_opp_thresh = 120u;

    u32 coast_thresh = c->total_dist / 40u;
    if (coast_thresh < 14u)  coast_thresh = 14u;
    if (coast_thresh > 90u)  coast_thresh = 90u;

    if (c->tick_count > 1u && c->has_prev) {
        if (c->last_cmd_dir != 0) {
            i64 along_cmd = tick_delta * (i64)c->last_cmd_dir;
            if (along_cmd < -(i64)hard_opp_thresh) {
                fr_emit_stop(c, out_cmd, FR_STEP_ABORT, FR_ERR_RING_TOUCH);
                return FR_STEP_ABORT;
            }
            if (along_cmd < -(i64)soft_opp_thresh) {
                c->opp_ticks++;
                if (c->opp_ticks >= 2u) {
                    fr_emit_stop(c, out_cmd, FR_STEP_ABORT, FR_ERR_RING_TOUCH);
                    return FR_STEP_ABORT;
                }
            } else {
                c->opp_ticks = 0u;
            }

            /* Velocity spike guard for non-native bounded steps */
            if (!c->use_native && c->last_cmd_kind == FR_CMD_MF_STEP && c->last_cmd_step > 0u) {
                u64 expected = ((u64)c->last_cmd_step * (u64)c->cps_q8) >> 8u;
                u64 bound = expected * 5u;
                if (c->peak_tick_delta > 0u && (u64)c->peak_tick_delta * 4u > bound) {
                    bound = (u64)c->peak_tick_delta * 4u;
                }
                u64 min_bound = (u64)hard_opp_thresh * 3u;
                if (min_bound < 120u) min_bound = 120u;
                if (bound < min_bound) bound = min_bound;
                /* Only trigger same-dir runaway after sensitivity has warmed up (>= 4 ticks) */
                if (c->tick_count >= 5u && abs_delta > bound) {
                    fr_emit_stop(c, out_cmd, FR_STEP_ABORT, FR_ERR_RING_TOUCH);
                    return FR_STEP_ABORT;
                }
            }
        } else if (!c->use_native || !c->native_sent) {
            /* Idle/coast tick (between steps on slow/ultra pulls): any sudden move = ring touch! */
            if (abs_delta >= (u64)coast_thresh) {
                fr_emit_stop(c, out_cmd, FR_STEP_ABORT, FR_ERR_RING_TOUCH);
                return FR_STEP_ABORT;
            }
            c->opp_ticks = 0u;
        }
    }

    /* Update online lens sensitivity (EMA) when a normal MF_STEP produced forward motion */
    if (!c->use_native && c->last_cmd_kind == FR_CMD_MF_STEP &&
        c->last_cmd_step > 0u && c->last_cmd_dir != 0) {
        i64 along = tick_delta * (i64)c->last_cmd_dir;
        if (along > 0) {
            u64 obs_q8 = ((u64)along << 8u) / (u64)c->last_cmd_step;
            if (obs_q8 < 32ULL)     obs_q8 = 32ULL;      /* 0.125 counts/step floor */
            if (obs_q8 > 262144ULL) obs_q8 = 262144ULL;  /* 1024 counts/step ceiling */
            /* 3/4 old + 1/4 new EMA */
            c->cps_q8 = (u32)(((u64)c->cps_q8 * 3ULL + obs_q8 + 2ULL) >> 2u);
            if ((u32)along > c->peak_tick_delta) c->peak_tick_delta = (u32)along;
        }
    } else if (c->last_cmd_kind == FR_CMD_CONTINUOUS && c->last_cmd_dir != 0) {
        i64 along = tick_delta * (i64)c->last_cmd_dir;
        if (along > 0 && (u32)along > c->peak_tick_delta) {
            c->peak_tick_delta = (u32)along;
        }
    }

    c->prev_pos = meas_pos;
    c->has_prev = 1u;

    /* Remaining distance to final target */
    i64 rem_signed = (i64)c->target_pos - (i64)meas_pos;
    u32 rem_abs    = (u32)fr_abs_i64(rem_signed);

    /* Progress / stall tracking */
    if (rem_abs + 1u < c->best_rem) {
        c->best_rem = rem_abs;
        c->stall_ticks = 0u;
    } else if (c->last_cmd_dir != 0 || (c->use_native && c->native_sent)) {
        if (rem_abs > c->settle_tol) {
            c->stall_ticks++;
        }
    }

    /* 6. Native Sony PID 0x4175 Direct Preset Mode (SPEED_SNAP) with Automatic Universal Fallback */
    if (c->use_native) {
        if (!c->native_sent) {
            c->native_sent   = 1u;
            c->last_cmd_dir  = c->travel_dir;
            c->last_cmd_kind = FR_CMD_NATIVE_PRESET;
            c->last_cmd_step = 0u;
            out_cmd->kind    = FR_CMD_NATIVE_PRESET;
            out_cmd->dir     = c->travel_dir;
            out_cmd->step    = c->target_pos;
            out_cmd->speed   = 7u; /* fast native cinema preset */
            return FR_STEP_RUNNING;
        }
        /* Settled at target? */
        if (rem_abs <= c->settle_tol) {
            c->settle_ticks++;
            if (c->settle_ticks >= 2u || rem_abs == 0u) {
                fr_emit_stop(c, out_cmd, FR_STEP_DONE, FR_ERR_OK);
                return FR_STEP_DONE;
            }
            out_cmd->kind = FR_CMD_NONE;
            return FR_STEP_RUNNING;
        }
        c->settle_ticks = 0u;
        /* If 3rd-party lens ignored PID 0x4175 (no motion after FR_NATIVE_FALLBACK_MS),
           seamlessly fall back to universal closed-loop S-curve! */
        if (c->elapsed_ms >= FR_NATIVE_FALLBACK_MS &&
            fr_abs_u32_diff(meas_pos, c->start_pos) <= c->settle_tol) {
            c->use_native      = 0u;
            c->native_fallback = 1u;
            c->elapsed_ms      = 0u; /* restart smooth S-curve clock cleanly */
            c->stall_ticks     = 0u;
            c->start_pos       = meas_pos;
            c->last_cmd_dir    = 0;
            c->last_cmd_kind   = FR_CMD_NONE;
            /* Fall through directly into universal S-curve below! */
        } else if (c->stall_ticks >= FR_STALL_LIMIT_TICKS) {
            fr_emit_stop(c, out_cmd, FR_STEP_ABORT, FR_ERR_STALL);
            return FR_STEP_ABORT;
        } else if (c->elapsed_ms >= c->duration_ms + FR_HARD_TIMEOUT_PAD) {
            fr_emit_stop(c, out_cmd, FR_STEP_ABORT, FR_ERR_TIMEOUT);
            return FR_STEP_ABORT;
        } else {
            out_cmd->kind = FR_CMD_NONE;
            return FR_STEP_RUNNING;
        }
    }

    /* 7. Hard Timeout & Stall Guards (Universal Closed-Loop S-Curve) */
    if (c->elapsed_ms >= c->duration_ms + FR_HARD_TIMEOUT_PAD) {
        if (rem_abs <= c->settle_tol * 2u) {
            fr_emit_stop(c, out_cmd, FR_STEP_DONE, FR_ERR_OK);
            return FR_STEP_DONE;
        }
        fr_emit_stop(c, out_cmd, FR_STEP_ABORT, FR_ERR_TIMEOUT);
        return FR_STEP_ABORT;
    }
    if (c->stall_ticks >= FR_STALL_LIMIT_TICKS) {
        fr_emit_stop(c, out_cmd, FR_STEP_ABORT, FR_ERR_STALL);
        return FR_STEP_ABORT;
    }

    /* 8. Compute Hermite S-Curve Reference Position p_ref(t) */
    u32 ref_pos = fr_scurve_eval(c->start_pos, c->target_pos, c->elapsed_ms, c->duration_ms);
    c->last_ref_pos = (i32)ref_pos;

    /* Check completion once trajectory reached end AND lens is within settle_tol */
    if (c->elapsed_ms >= c->duration_ms && rem_abs <= c->settle_tol) {
        c->settle_ticks++;
        if (c->settle_ticks >= 2u || rem_abs <= FR_MIN_SETTLE_TOL) {
            fr_emit_stop(c, out_cmd, FR_STEP_DONE, FR_ERR_OK);
            return FR_STEP_DONE;
        }
        /* Hold position while settling */
        if (c->cont_running) {
            out_cmd->kind      = FR_CMD_STOP;
            out_cmd->stop_cont = 1u;
            c->cont_running    = 0u;
        }
        c->last_cmd_dir  = 0;
        c->last_cmd_kind = FR_CMD_NONE;
        c->last_cmd_step = 0u;
        return FR_STEP_RUNNING;
    }
    c->settle_ticks = 0u;

    /* Tracking error toward p_ref(t) (clamped never to overshoot target_pos!) */
    i64 track_err = (i64)ref_pos - (i64)meas_pos;
    c->last_err   = (track_err > 0x7FFFFFFFLL) ? 0x7FFFFFFF :
                    ((track_err < -0x7FFFFFFFLL) ? -0x7FFFFFFF : (i32)track_err);

    u32 abs_err = (u32)fr_abs_i64(track_err);
    i32 err_dir = (track_err > 0) ? 1 : ((track_err < 0) ? -1 : 0);

    /* Wait/coast cleanly if ahead of the S-curve (only correct overshoot if past target_pos!) */
    if (err_dir == 0) {
        if (c->cont_running) {
            out_cmd->kind      = FR_CMD_STOP;
            out_cmd->stop_cont = 1u;
            c->cont_running    = 0u;
        }
        c->last_cmd_dir  = 0;
        c->last_cmd_kind = FR_CMD_NONE;
        c->last_cmd_step = 0u;
        return FR_STEP_RUNNING;
    }

    /* If we are slightly ahead of p_ref(t) along travel_dir (not yet past target_pos),
       coast peacefully instead of reversing backwards (eliminates cinema focus jitter!). */
    if (err_dir != c->travel_dir && (rem_signed * (i64)c->travel_dir) >= 0) {
        if (c->cont_running) {
            out_cmd->kind      = FR_CMD_STOP;
            out_cmd->stop_cont = 1u;
            c->cont_running    = 0u;
        }
        c->last_cmd_dir  = 0;
        c->last_cmd_kind = FR_CMD_NONE;
        c->last_cmd_step = 0u;
        return FR_STEP_RUNNING;
    }

    /* Small mid-trajectory deadband so ultra-slow curves pulse smoothly without chatter */
    u32 step_one_counts = (c->cps_q8 + 128u) >> 8u;
    if (step_one_counts < 1u) step_one_counts = 1u;
    u32 micro_thresh = step_one_counts * 2u;
    if (micro_thresh < c->settle_tol * 2u) micro_thresh = c->settle_tol * 2u;
    if (micro_thresh < 6u) micro_thresh = 6u;

    /* If mid-pull error is smaller than half a step and we haven't finished the curve yet, coast! */
    if (c->elapsed_ms < c->duration_ms && abs_err < (c->settle_tol > 1u ? c->settle_tol : 1u)) {
        if (c->cont_running) {
            out_cmd->kind      = FR_CMD_STOP;
            out_cmd->stop_cont = 1u;
            c->cont_running    = 0u;
        }
        c->last_cmd_dir  = 0;
        c->last_cmd_kind = FR_CMD_NONE;
        c->last_cmd_step = 0u;
        return FR_STEP_RUNNING;
    }

    /* 9. 3-Tier Velocity-Bounded Drive Allocation:
     *    Tier 1 (Fine Settle -> PID 0x40dd micro-step): near target or small error <= micro_thresh
     *    Tier 2 (Proportional S-curve -> PID 0x4020 bounded step 1..FR_MAX_MF_STEP)
     *    Tier 3 (Fast Long-Pull Cruise -> PID 0x4069 continuous drive when required step > FR_MAX_MF_STEP
     *            and plenty of braking distance remains: rem_abs > 3 * step_one_counts * 16)
     */
    if (abs_err <= micro_thresh && rem_abs <= micro_thresh * 2u) {
        out_cmd->stop_cont = c->cont_running;
        c->cont_running    = 0u;
        out_cmd->kind      = FR_CMD_MICRO_STEP;
        out_cmd->dir       = err_dir;
        out_cmd->step      = 1u;
        c->last_cmd_dir    = err_dir;
        c->last_cmd_kind   = FR_CMD_MICRO_STEP;
        c->last_cmd_step   = 1u;
        return FR_STEP_RUNNING;
    }

    /* Compute proportional step count from estimated lens sensitivity cps_q8 */
    u64 req_steps = (((u64)abs_err << 8u) + (u64)(c->cps_q8 >> 1u)) / (u64)c->cps_q8;
    if (req_steps < 1ULL) req_steps = 1ULL;

    /* Velocity clamp: never exceed peak S-curve slope * 2.0 per tick (prevents slamming!) */
    u32 total_ticks = c->duration_ms / FR_TICK_MS;
    if (total_ticks < 10u) total_ticks = 10u;
    /* Peak Hermite slope = 1.5 * total_dist / total_ticks; allow 2x headroom for catch-up */
    u64 max_counts_tick = ((u64)c->total_dist * 3ULL) / (u64)total_ticks + (u64)step_one_counts * 2u + 8ULL;
    u64 max_steps_vel   = ((max_counts_tick << 8u) + (u64)(c->cps_q8 - 1u)) / (u64)c->cps_q8;
    if (max_steps_vel < 2ULL) max_steps_vel = 2ULL;
    if (max_steps_vel > (u64)FR_MAX_MF_STEP) max_steps_vel = (u64)FR_MAX_MF_STEP;

    /* Use PID 0x4069 continuous cruise ONLY when error demands > FR_MAX_MF_STEP AND far from target */
    u64 cont_brake_dist = (u64)step_one_counts * 48ULL;
    if (cont_brake_dist < (u64)c->settle_tol * 12ULL) cont_brake_dist = (u64)c->settle_tol * 12ULL;

    if (req_steps > (u64)FR_MAX_MF_STEP && (u64)rem_abs > cont_brake_dist &&
        c->elapsed_ms + 160u < c->duration_ms) {
        out_cmd->kind      = FR_CMD_CONTINUOUS;
        out_cmd->dir       = err_dir;
        out_cmd->step      = 0u;
        out_cmd->stop_cont = (c->cont_running && c->last_cmd_dir != err_dir) ? 1u : 0u;
        c->cont_running    = 1u;
        c->last_cmd_dir    = err_dir;
        c->last_cmd_kind   = FR_CMD_CONTINUOUS;
        c->last_cmd_step   = FR_MAX_MF_STEP;
        return FR_STEP_RUNNING;
    }

    /* Standard proportional bounded PID 0x4020 MF step */
    if (req_steps > max_steps_vel) req_steps = max_steps_vel;
    if (req_steps > (u64)FR_MAX_MF_STEP) req_steps = (u64)FR_MAX_MF_STEP;
    if (req_steps < 1ULL) req_steps = 1ULL;

    out_cmd->stop_cont = c->cont_running;
    c->cont_running    = 0u;
    out_cmd->kind      = FR_CMD_MF_STEP;
    out_cmd->dir       = err_dir;
    out_cmd->step      = (u32)req_steps;
    c->last_cmd_dir    = err_dir;
    c->last_cmd_kind   = FR_CMD_MF_STEP;
    c->last_cmd_step   = (u32)req_steps;
    return FR_STEP_RUNNING;
}

/* =========================================================================
 * Custom Key 1-Press State Machine & Mark Target Selector
 * ========================================================================= */

/* Decode live hold-progress stage: 0 = short tap (<600ms), 1 = 1:1 Punch-In (0.6..1.8s), 2 = Clear A/B (>=1.8s) */
static u32 fr_ck_hold_stage(u64 held_ms) {
    if (held_ms >= (u64)FR_CK_PUNCH_MAX_MS) return 2u;
    if (held_ms >= (u64)FR_CK_TAP_MAX_MS)   return 1u;
    return 0u;
}

static u32 fr_ck_on_press(struct fr_ck_state *ck, u64 now_ms, u32 rack_active) {
    if (rack_active != 0u) {
        ck->pressed         = 1u;
        ck->press_ms        = now_ms;
        ck->consumed_cancel = 1u;
        return FR_CK_ACT_CANCEL_RACK;
    }
    /* Defensive auto-reset if a prior release event was ever dropped */
    if (ck->pressed && now_ms >= ck->press_ms && (now_ms - ck->press_ms) > FR_CK_STALE_PRESS_MS) {
        ck->pressed = 0u;
    }
    ck->pressed         = 1u;
    ck->press_ms        = now_ms;
    ck->consumed_cancel = 0u;
    return FR_CK_ACT_NONE;
}

static u32 fr_ck_on_release(struct fr_ck_state *ck, u64 now_ms,
                            u32 has_a, u32 has_b) {
    if (!ck->pressed) return FR_CK_ACT_NONE;
    ck->pressed = 0u;
    if (ck->consumed_cancel) {
        ck->consumed_cancel = 0u;
        return FR_CK_ACT_NONE;
    }
    u64 held_ms = (now_ms >= ck->press_ms) ? (now_ms - ck->press_ms) : 0ULL;
    u32 stage = fr_ck_hold_stage(held_ms);
    if (stage == 2u) {
        return FR_CK_ACT_CLEAR_AB;
    }
    if (stage == 1u) {
        return FR_CK_ACT_PUNCH_IN;
    }
    /* Short tap: Set A -> Set B -> Rack A<->B */
    if (!has_a) return FR_CK_ACT_SET_A;
    if (!has_b) return FR_CK_ACT_SET_B;
    return FR_CK_ACT_RACK_AB;
}

static u32 fr_choose_rack_target(u32 cur_pos, u32 pos_a, u32 pos_b, u32 last_target_mark) {
    u32 da = fr_abs_u32_diff(cur_pos, pos_a);
    u32 db = fr_abs_u32_diff(cur_pos, pos_b);
    /* If clearly closer to A, rack to B; if clearly closer to B, rack to A */
    if (da + 4u < db) return 2u; /* B */
    if (db + 4u < da) return 1u; /* A */
    /* Equidistant or identical marks: alternate from last_target_mark */
    return (last_target_mark == 2u) ? 1u : 2u;
}

/* =========================================================================
 * Wave 24: Thin-Lens Hyperfocal & Live Near/Far DoF + Closed-Loop Diopter Servo
 * ========================================================================= */

static void fr_normalize_optics(u32 raw_focal_x10, u16 raw_fno_x100,
                                u32 raw_cine_num, u32 raw_cine_den,
                                u32 *out_focal_mm, u16 *out_fno_x10) {
    u32 focal_mm = 0u;
    if (raw_focal_x10 >= 40u && raw_focal_x10 <= 20000u) {
        focal_mm = (raw_focal_x10 + 5u) / 10u;
    }
    u16 fno_x10 = 0u;
    if (raw_fno_x100 >= 50u && raw_fno_x100 <= 6400u) {
        fno_x10 = (u16)((raw_fno_x100 + 5u) / 10u);
    } else if (raw_fno_x100 == 0u && raw_cine_num > 0u && raw_cine_den > 0u && raw_cine_den <= 10000u) {
        u64 scaled = ((u64)raw_cine_num * 10ULL + ((u64)raw_cine_den >> 1u)) / (u64)raw_cine_den;
        if (scaled >= 5ULL && scaled <= 640ULL) fno_x10 = (u16)scaled;
    }
    if (out_focal_mm) *out_focal_mm = focal_mm;
    if (out_fno_x10)  *out_fno_x10  = fno_x10;
}

static int fr_calc_dof_mm(u32 focal_mm, u16 fno_x10, u32 focus_dist_mm, u32 apsc_mode,
                          u32 *out_h_mm, u32 *out_near_mm, u32 *out_far_mm) {
    if (focal_mm < 4u || focal_mm > 2000u || fno_x10 < 5u || fno_x10 > 640u) {
        if (out_h_mm)    *out_h_mm    = 0u;
        if (out_near_mm) *out_near_mm = 0u;
        if (out_far_mm)  *out_far_mm  = 0u;
        return 0;
    }
    u32 coc_um = (apsc_mode != 0u) ? FR_HYP_COC_APSC_UM : FR_HYP_COC_FF_UM;
    u64 f   = (u64)focal_mm;
    u64 num = f * f * 10000ULL;
    u64 den = (u64)fno_x10 * (u64)coc_um;
    u64 h   = (num + (den >> 1u)) / den + f;
    if (h >= (u64)FR_HYP_DIST_INF_MM) h = (u64)FR_HYP_DIST_INF_MM - 1ULL;
    if (out_h_mm) *out_h_mm = (u32)h;

    if (focus_dist_mm == 0u) {
        if (out_near_mm) *out_near_mm = 0u;
        if (out_far_mm)  *out_far_mm  = 0u;
        return 1;
    }
    if (focus_dist_mm >= FR_HYP_DIST_INF_MM) {
        if (out_near_mm) *out_near_mm = (u32)h;
        if (out_far_mm)  *out_far_mm  = FR_HYP_DIST_INF_MM;
        return 1;
    }
    u64 s = (u64)focus_dist_mm;
    if (s <= f) s = f + 1ULL;
    u64 hmf = (h > f) ? (h - f) : 1ULL;
    u64 near_den = h + s - (f << 1u);
    if (near_den == 0ULL) near_den = 1ULL;
    u64 near_v = (s * hmf + (near_den >> 1u)) / near_den;
    if (near_v > s) near_v = s;
    if (out_near_mm) *out_near_mm = (u32)near_v;
    if (s >= h) {
        if (out_far_mm) *out_far_mm = FR_HYP_DIST_INF_MM;
    } else {
        u64 far_den = h - s;
        u64 far_v = (s * hmf + (far_den >> 1u)) / far_den;
        if (out_far_mm) *out_far_mm = (far_v >= (u64)FR_HYP_DIST_INF_MM) ? FR_HYP_DIST_INF_MM : (u32)far_v;
    }
    return 1;
}

static u32 fr_dist_to_udiopter(u32 dist_mm) {
    if (dist_mm == 0u || dist_mm >= FR_HYP_DIST_INF_MM) return 0u;
    if (dist_mm < 50u) dist_mm = 50u;
    return (u32)(1000000000ULL / (u64)dist_mm);
}

static void fr_hyp_ctrl_init(struct fr_hyp_ctrl *c, u32 h_mm, u32 start_pos,
                             u32 start_dist_mm, u32 lens_id) {
    u64 aim = (u64)h_mm + ((u64)h_mm + 12ULL) / 25ULL; /* 1.04 * H -> guarantees far == INF! */
    u64 hi  = (u64)h_mm + ((u64)h_mm + 4ULL) / 8ULL;   /* 1.125 * H upper band */
    if (aim >= (u64)FR_HYP_DIST_INF_MM - 1ULL) aim = (u64)FR_HYP_DIST_INF_MM - 2ULL;
    if (hi  >= (u64)FR_HYP_DIST_INF_MM - 1ULL) hi  = (u64)FR_HYP_DIST_INF_MM - 1ULL;
    if (hi < aim) hi = aim;

    if (start_dist_mm != FR_HYP_DIST_INF_MM && (i32)start_dist_mm <= 0) {
        start_dist_mm = 0u;
    }

    c->target_h_mm      = h_mm;
    c->aim_mm           = (u32)aim;
    c->hi_band_mm       = (u32)hi;
    c->aim_ud           = fr_dist_to_udiopter((u32)aim);
    c->expected_lens_id = lens_id;
    c->elapsed_ms       = 0u;
    c->tick_count       = 0u;
    c->prev_pos         = start_pos;
    c->prev_dist_mm     = start_dist_mm;
    c->has_prev         = 1u;
    c->last_cmd_dir     = 0;
    c->last_cmd_step    = 0u;
    c->best_err_ud      = 0xFFFFFFFFu;
    c->stall_ticks      = 0u;
    c->opp_ticks        = 0u;
    c->settle_ticks     = 0u;
    c->dist_wait_ticks  = 0u;
    c->wake_nudges      = 0u;
    c->cooldown_ticks   = 0u;
    c->cmd_age_ticks    = 0u;
    c->lagged_pipeline  = 0u;
    c->cmd_origin_dist  = start_dist_mm;
    c->drive_origin_pos = start_pos;
    c->zero_move_drives = 0u;
    c->prev_ud          = fr_dist_to_udiopter(start_dist_mm);
    c->ud_per_step      = 0u;
    c->last_travel_dir  = 0;
    c->crossings        = 0u;
    c->status           = FR_STEP_RUNNING;
    c->abort_reason     = FR_ERR_OK;
}

static u32 fr_hyp_ctrl_step(struct fr_hyp_ctrl *c, u32 meas_pos, u32 meas_dist_mm,
                            u32 meas_lens_id, u32 read_err, u32 cancel_or_shutdown,
                            u32 dt_ms, struct fr_cmd *out_cmd) {
    out_cmd->kind      = FR_CMD_NONE;
    out_cmd->dir       = 0;
    out_cmd->step      = 0u;
    out_cmd->speed     = 0u;
    out_cmd->stop_cont = 0u;

    if (cancel_or_shutdown != 0u) {
        out_cmd->kind = FR_CMD_STOP;
        c->status = FR_STEP_ABORT;
        c->abort_reason = cancel_or_shutdown;
        return FR_STEP_ABORT;
    }
    if (read_err != 0u || meas_lens_id == 0u) {
        out_cmd->kind = FR_CMD_STOP;
        c->status = FR_STEP_ABORT;
        c->abort_reason = FR_ERR_NO_LENS;
        return FR_STEP_ABORT;
    }
    if (c->expected_lens_id != 0u && meas_lens_id != c->expected_lens_id) {
        out_cmd->kind = FR_CMD_STOP;
        c->status = FR_STEP_ABORT;
        c->abort_reason = FR_ERR_LENS_SWAP;
        return FR_STEP_ABORT;
    }

    if (dt_ms == 0u) dt_ms = FR_TICK_MS;
    if (dt_ms > 250u) dt_ms = 250u;
    c->elapsed_ms += dt_ms;

    /* Sanitize raw 0xFFFFFFFF (-1 in AF-C before Event 0x1D5 arrives) -> 0u and wake gently */
    if (meas_dist_mm != FR_HYP_DIST_INF_MM && (i32)meas_dist_mm <= 0) {
        meas_dist_mm = 0u;
    }
    if (meas_dist_mm == 0u) {
        c->dist_wait_ticks++;
        c->prev_pos = meas_pos;
        c->has_prev = 1u;
        c->last_cmd_dir  = 0;
        c->last_cmd_step = 0u;
        if (c->dist_wait_ticks > FR_HYP_DIST_WAIT_LIM || c->elapsed_ms >= FR_HYP_MAX_TIMEOUT_MS) {
            out_cmd->kind = FR_CMD_STOP;
            c->status = FR_STEP_ABORT;
            c->abort_reason = FR_ERR_UNENCODED_LENS;
            return FR_STEP_ABORT;
        }
        if (c->dist_wait_ticks >= FR_HYP_WAKE_START &&
            (c->dist_wait_ticks & 1u) == 0u &&
            c->wake_nudges < 4u) {
            out_cmd->kind = FR_CMD_MF_STEP;
            out_cmd->dir  = (c->wake_nudges & 1u) ? -1 : 1;
            out_cmd->step = 2u;
            c->wake_nudges++;
        }
        return FR_STEP_RUNNING;
    }
    if (c->dist_wait_ticks > 0u && c->wake_nudges > 0u) {
        /* Drain any in-flight wake nudges through CP's Event 0x1D5 pipeline before seeking */
        c->cooldown_ticks  = 3u;
        c->lagged_pipeline = 1u;
        c->cmd_origin_dist = meas_dist_mm;
    }
    c->dist_wait_ticks = 0u;
    c->tick_count++;

    /* Ring touch guard via encoder position vs commanded direction (active during coast too!) */
    if (c->tick_count > 1u && c->has_prev && c->last_cmd_dir != 0) {
        i64 dpos = (i64)meas_pos - (i64)c->prev_pos;
        i64 along = dpos * (i64)c->last_cmd_dir;
        if (along < -24) {
            out_cmd->kind = FR_CMD_STOP;
            c->status = FR_STEP_ABORT;
            c->abort_reason = FR_ERR_RING_TOUCH;
            return FR_STEP_ABORT;
        }
        if (along < -6) {
            c->opp_ticks++;
            if (c->opp_ticks >= 2u) {
                out_cmd->kind = FR_CMD_STOP;
                c->status = FR_STEP_ABORT;
                c->abort_reason = FR_ERR_RING_TOUCH;
                return FR_STEP_ABORT;
            }
        } else {
            c->opp_ticks = 0u;
        }
    }

    /* Check primary acceptance band: [H .. 1.125 * H] -> strictly sharp to INF while maximizing near DoF! */
    if (meas_dist_mm >= c->target_h_mm && meas_dist_mm <= c->hi_band_mm &&
        meas_dist_mm < FR_HYP_DIST_INF_MM) {
        c->settle_ticks++;
        c->prev_pos     = meas_pos;
        c->prev_dist_mm = meas_dist_mm;
        c->prev_ud      = fr_dist_to_udiopter(meas_dist_mm);
        if (c->settle_ticks >= 2u || c->tick_count == 1u) {
            out_cmd->kind = FR_CMD_STOP;
            c->status = FR_STEP_DONE;
            c->abort_reason = FR_ERR_OK;
            return FR_STEP_DONE;
        }
        c->last_cmd_dir  = 0;
        c->last_cmd_step = 0u;
        return FR_STEP_RUNNING;
    }

    /* Event 0x1D5 latency coast guard:
     *   - On tick 1 after a drive, if meas_pos already moved while meas_dist_mm has NOT yet
     *     changed, CP's Event 0x1D5 pipeline is asynchronous/lagged -> latch lagged_pipeline=1
     *     and wait the full settle window so in-flight steps never corrupt ud_per_step!
     *   - If synchronous (meas_dist_mm updated on tick 1 and !lagged_pipeline), clear cooldown! */
    if (c->cooldown_ticks > 0u) {
        c->cmd_age_ticks++;
        if (c->cmd_age_ticks == 1u &&
            fr_abs_u32_diff(meas_pos, c->drive_origin_pos) >= 1u &&
            meas_dist_mm == c->cmd_origin_dist) {
            c->lagged_pipeline = 1u;
        }
        if (!c->lagged_pipeline && meas_dist_mm != c->cmd_origin_dist) {
            c->cooldown_ticks = 0u;
        } else {
            c->cooldown_ticks--;
            c->prev_pos = meas_pos;
            return FR_STEP_RUNNING;
        }
    }
    c->settle_ticks = 0u;

    u32 cur_ud = fr_dist_to_udiopter(meas_dist_mm);

    /* Calibrate live lens diopter-per-step gain & detect physical end-stop rail contact */
    if (c->last_cmd_step > 0u) {
        if (fr_abs_u32_diff(meas_pos, c->drive_origin_pos) == 0u) {
            c->zero_move_drives++;
            /* Optical infinity soft-stop brake: if driving Far (+1) near H hits the lens's
             * infinity stop (0 encoder delta across 2 settled drives), lock immediately! */
            if (c->zero_move_drives >= 2u && c->last_cmd_dir > 0 &&
                (meas_dist_mm == FR_HYP_DIST_INF_MM ||
                 meas_dist_mm >= (u32)(((u64)c->target_h_mm * 3ULL) / 4ULL))) {
                out_cmd->kind = FR_CMD_STOP;
                c->status = FR_STEP_DONE;
                c->abort_reason = FR_ERR_OK;
                return FR_STEP_DONE;
            }
        } else {
            c->zero_move_drives = 0u;
        }

        if (c->prev_dist_mm != 0u && meas_dist_mm != c->prev_dist_mm) {
            u32 dud = fr_abs_u32_diff(cur_ud, c->prev_ud);
            if (dud > 0u) {
                u32 obs = dud / c->last_cmd_step;
                if (obs < 50u) obs = 50u;
                c->ud_per_step = (c->ud_per_step == 0u)
                    ? obs
                    : ((c->ud_per_step * 3u + obs) >> 2u);
            }
        }
    }

    /* Compute diopter error: cur_ud > aim_ud => focused too close => drive Far (+1);
     * cur_ud < aim_ud (e.g. at INF where cur_ud==0) => focused too far => drive Near (-1)! */
    i64 err_ud = (i64)cur_ud - (i64)c->aim_ud;
    u32 abs_ud = (u32)fr_abs_i64(err_ud);
    i32 dir    = (err_ud > 0) ? 1 : ((err_ud < 0) ? -1 : 0);
    if (dir == 0) {
        dir = (meas_dist_mm < c->target_h_mm) ? 1 : -1;
    }

    if (c->last_travel_dir != 0 && dir != c->last_travel_dir) {
        c->crossings++;
    }
    c->last_travel_dir = dir;

    /* Coarse E-mount LUT quantization bracket lock (e.g. 24mm f/1.4 jumping 10m -> INF or 12m -> 18m
     * with no bucket inside [14.2m .. 16.0m]): once bracketed across H (crossings >= 2), lock on >= H! */
    if (c->crossings >= 2u && meas_dist_mm >= c->target_h_mm) {
        if ((meas_dist_mm < FR_HYP_DIST_INF_MM && meas_dist_mm <= (c->target_h_mm * 2u)) ||
            (meas_dist_mm == FR_HYP_DIST_INF_MM)) {
            out_cmd->kind = FR_CMD_STOP;
            c->status = FR_STEP_DONE;
            c->abort_reason = FR_ERR_OK;
            return FR_STEP_DONE;
        }
    }

    int moved_pos = (c->has_prev && fr_abs_u32_diff(meas_pos, c->drive_origin_pos) >= 1u);
    if (abs_ud + 500u < c->best_err_ud || moved_pos) {
        if (abs_ud < c->best_err_ud) c->best_err_ud = abs_ud;
        c->stall_ticks = 0u;
    } else if (c->last_cmd_dir != 0) {
        c->stall_ticks++;
    }

    c->prev_pos     = meas_pos;
    c->prev_dist_mm = meas_dist_mm;
    c->prev_ud      = cur_ud;
    c->has_prev     = 1u;

    if (c->elapsed_ms >= FR_HYP_MAX_TIMEOUT_MS) {
        if (meas_dist_mm >= c->target_h_mm &&
            (meas_dist_mm < FR_HYP_DIST_INF_MM || c->crossings >= 1u)) {
            out_cmd->kind = FR_CMD_STOP;
            c->status = FR_STEP_DONE;
            c->abort_reason = FR_ERR_OK;
            return FR_STEP_DONE;
        }
        out_cmd->kind = FR_CMD_STOP;
        c->status = FR_STEP_ABORT;
        c->abort_reason = FR_ERR_TIMEOUT;
        return FR_STEP_ABORT;
    }
    if (c->stall_ticks >= FR_HYP_STALL_LIMIT) {
        out_cmd->kind = FR_CMD_STOP;
        c->status = FR_STEP_ABORT;
        c->abort_reason = FR_ERR_STALL;
        return FR_STEP_ABORT;
    }

    /* Fine zone & post-crossing micro-stepping (with automatic 1-step deadband escape if micro stalls) */
    u32 fine_ud = c->aim_ud / 12u;
    if (fine_ud < 6000u) fine_ud = 6000u;
    if (abs_ud <= fine_ud || (c->crossings >= 1u && abs_ud <= (c->aim_ud / 3u + 12000u))) {
        if (c->zero_move_drives >= 2u) {
            out_cmd->kind = FR_CMD_MF_STEP;
            out_cmd->dir  = dir;
            out_cmd->step = 1u;
        } else {
            out_cmd->kind = FR_CMD_MICRO_STEP;
            out_cmd->dir  = dir;
            out_cmd->step = 1u;
        }
        c->last_cmd_dir     = dir;
        c->last_cmd_step    = 1u;
        c->cmd_origin_dist  = meas_dist_mm;
        c->drive_origin_pos = meas_pos;
        c->cmd_age_ticks    = 0u;
        c->cooldown_ticks   = c->lagged_pipeline ? 3u : 1u;
        return FR_STEP_RUNNING;
    }

    /* Adaptive closed-loop step sizing:
     *   - Before ud_per_step is calibrated on the current lens: probe gently (1..6 steps max!)
     *     so high-gain XD Linear Motor primes (FE 24mm F1.4 GM) NEVER slam into infinity!
     *   - Once calibrated: step <= 1/3 of remaining error, bounded to 1..24 (<= 2 after crossing). */
    u32 max_cap = c->lagged_pipeline ? ((c->ud_per_step > 0u && c->ud_per_step < 10000u) ? 14u : 8u) : 18u;
    u32 step;
    if (c->ud_per_step > 0u) {
        u64 denom = (u64)c->ud_per_step * (c->lagged_pipeline ? 4ULL : 3ULL);
        if (denom == 0ULL) denom = 1ULL;
        step = (u32)((u64)abs_ud / denom);
        if (step < 1u)      step = 1u;
        if (step > max_cap) step = max_cap;
    } else {
        step = abs_ud / 120000u;
        if (step < 1u) step = 1u;
        if (step > 4u) step = 4u;
    }
    if (c->crossings >= 1u && step > 2u) {
        step = 2u;
    }
    if (c->last_cmd_dir != 0 && c->last_cmd_dir != dir && step > 1u) {
        step = (c->last_cmd_step > 1u) ? (c->last_cmd_step >> 1u) : 1u;
        if (step < 1u) step = 1u;
        if (step > 2u) step = 2u;
    }

    out_cmd->kind       = FR_CMD_MF_STEP;
    out_cmd->dir        = dir;
    out_cmd->step       = step;
    c->last_cmd_dir     = dir;
    c->last_cmd_step    = step;
    c->cmd_origin_dist  = meas_dist_mm;
    c->drive_origin_pos = meas_pos;
    c->cmd_age_ticks    = 0u;
    c->cooldown_ticks   = c->lagged_pipeline ? 3u : 2u;
    return FR_STEP_RUNNING;
}

/* =========================================================================
 * Wave 25: Universal In-Body Software AF Focus Range Limiter [pos_A .. pos_B]
 * ========================================================================= */

static u16 fr_mm_to_dm_u16(u32 dist_mm) {
    if (dist_mm == 0u) return 0u;
    if (dist_mm >= FR_HYP_DIST_INF_MM) return 0xFFFFu;
    u32 dm = (dist_mm + 50u) / 100u;
    if (dm == 0u) dm = 1u;
    if (dm > 65534u) dm = 65534u;
    return (u16)dm;
}

static void fr_lim_ctrl_init(struct fr_lim_ctrl *c, u32 pos_a, u32 pos_b, u32 lens_id) {
    c->pos_lo            = (pos_a <= pos_b) ? pos_a : pos_b;
    c->pos_hi            = (pos_a <= pos_b) ? pos_b : pos_a;
    c->expected_lens_id  = lens_id;
    c->margin            = FR_LIM_HYST_TICKS;
    c->cooldown          = 0u;
    c->ring_pause        = 0u;
    c->prev_pos          = 0u;
    c->has_prev          = 0u;
    c->last_clamp_dir    = 0;
    c->last_clamp_target = 0u;
}

static u32 fr_lim_ctrl_step(struct fr_lim_ctrl *c, u32 meas_pos, u32 meas_lens_id,
                            u32 read_err, u32 focus_mode, u32 *out_target) {
    if (out_target) *out_target = 0u;

    if (read_err != 0u || meas_lens_id == 0u) {
        c->last_clamp_dir = 0;
        return FR_LIM_ACT_NO_LENS;
    }
    if (c->expected_lens_id != 0u && meas_lens_id != c->expected_lens_id) {
        c->last_clamp_dir = 0;
        return FR_LIM_ACT_LENS_SWAP;
    }

    /* Yield immediately when camera/lens is in Manual Focus (mode 6) — never fight manual ring! */
    if (focus_mode == 6u) {
        c->prev_pos = meas_pos;
        c->has_prev = 1u;
        c->last_clamp_dir = 0;
        c->cooldown = 0u;
        return FR_LIM_ACT_RING_PAUSE;
    }

    /* Detect deliberate DMF / AF manual focus ring override against our last clamp direction */
    if (c->has_prev && c->last_clamp_dir != 0) {
        i64 dpos  = (i64)meas_pos - (i64)c->prev_pos;
        i64 along = dpos * (i64)c->last_clamp_dir;
        if (along < -24) {
            c->ring_pause     = FR_LIM_RING_PAUSE_TICKS;
            c->last_clamp_dir = 0;
            c->cooldown       = 0u;
            c->prev_pos       = meas_pos;
            return FR_LIM_ACT_RING_PAUSE;
        }
    }

    c->prev_pos = meas_pos;
    c->has_prev = 1u;

    if (c->ring_pause > 0u) {
        c->ring_pause--;
        return FR_LIM_ACT_RING_PAUSE;
    }

    u32 lo_bound = (c->pos_lo > c->margin) ? (c->pos_lo - c->margin) : 0u;
    u32 hi_bound = (c->pos_hi <= (0xFFFFFFFFu - c->margin)) ? (c->pos_hi + c->margin) : 0xFFFFFFFFu;

    if (meas_pos >= lo_bound && meas_pos <= hi_bound) {
        c->cooldown       = 0u;
        c->last_clamp_dir = 0;
        return FR_LIM_ACT_INSIDE;
    }

    if (c->cooldown > 0u) {
        c->cooldown--;
        return FR_LIM_ACT_INSIDE;
    }

    if (meas_pos < lo_bound) {
        if (out_target) *out_target = c->pos_lo;
        c->last_clamp_dir    = +1;
        c->last_clamp_target = c->pos_lo;
        c->cooldown          = FR_LIM_COOLDOWN_TICKS;
        return FR_LIM_ACT_CLAMP;
    }

    if (out_target) *out_target = c->pos_hi;
    c->last_clamp_dir    = -1;
    c->last_clamp_target = c->pos_hi;
    c->cooldown          = FR_LIM_COOLDOWN_TICKS;
    return FR_LIM_ACT_CLAMP;
}
