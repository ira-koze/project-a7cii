/*
 * precap_timeshift_cp.S — Wave 45.1 Companion Level 16/17 CP .text Hook (`precap_ts_cp_c2_v1`)
 *                         for `precap_timeshift_c2_v1` (Sony ILCE-7CM2 / a7C II, Ver. 2.01)
 *
 * Eliminates all functional reads/writes to User-Backup BKID 0x00030072 / 0x000300af
 * (`0x01a53494..0x01a53497`, i.e. `[0x01a533a4 + 0xf0..0xf3]`) AND adapts Sony's native
 * 500-node `TimeshiftQueueController` (`0x01a45c70` / `0x01a444f4`) for non-stacked IMX410
 * (`[ctx + 0xbb4] == 0 != 4`), strictly gated by `'TSFT'` magic (`0x54465354` @ `0x00115880`):
 *
 *   - Stages 0..4 remain 100% non-stacked IMX410 (`S3[6]` + `S4[16/30/45]`, NEVER entering
 *     stacked dual-stream `S4[21/35/51]` `0x00496eec -> Stage 18[2]`), eliminating the LiveView
 *     display-buffer black-screen freeze.
 *   - Within non-stacked Stage 4 (`[task + 0x20] == 4`), `#0xb17422` and `#0xb15ea0` are
 *     deferred on `'TSFT'` pre-capture frames (`[ctx + 0x66e8] == 2`) so they run once in
 *     `Stage 6` (`Stage6[4/6]` on S2 commit, or `Stage6[8]` for `#0xb15ea0` on S1/ring discard).
 *   - Stage 5 (`0x00481972`) routes `'TSFT'` pre-capture frames (`[ctx + 0x66e8] == 2`) to
 *     `S5[9]` (`TimeshiftQueueController::Push`), and `S5[9]` Step 0 (`0x00481c2c`) chains
 *     non-stacked PreReview display handoff `#0x496d48` (`Stage 18[0]`) after `#0x49b67c` so
 *     EVF/LCD stays live and PreReview DMM buffers are recycled during continuous S1 buffering.
 *   - Stage 6..17 (`0x00485f00`) routes `cap_mode == 0x1a` (`TBB1[7]`) with `[ctx + 0x66e8]`
 *     in `{2, 3}` to `0x00485f9e` (`S6_tbl[6]`/`Stage6[8]` discard on S1 release or window trim,
 *     `S6_tbl[4]`/`Stage6[4]` on 1st S2 commit, `S6_tbl[5]`/`Stage6[6]` on 2nd..Nth S2 commit).
 *
 * Every instruction resides strictly inside CP's MMU RX `.text` segment (`0x00128000..0x00c30000`,
 * `attr = 0xf`, Normal WB Cached `XN = 0`), never executing from `0x00109000..0x00127fff` (`XN = 1`):
 *   1. `.text.tsft_cave`   @ `0x00522370..0x00522398` (40 B interworking-veneer zero padding)
 *   2. `.text.tsft_bb4`    @ `0x00485fe8..0x00486000` (24 B vacated logger in `0x00485f00`, Stage 5 gate)
 *   3. `.text.tsft_s6`     @ `0x0048602c..0x00486042` (22 B vacated logger in `0x00485f00`, `0x1a` router)
 *   4. `.text.tsft_s4pred` @ `0x00b1db40..0x00b1db5c` (28 B vacated logger in `0x00b1db2a`, Stage 4 defer pred)
 *   5. `.text.tsft_db15`   @ `0x00b11d38..0x00b11d4c` (20 B vacated logger in `0x00b11d32`, `#0xb15ea0` defer)
 *   6. `.text.tsft_db17`   @ `0x00b11df8..0x00b11e10` (24 B vacated logger in `0x00b11dd6`, `#0xb17422` defer)
 *   7. `.text.tsft_s5s0`   @ `0x00b164bc..0x00b164d8` (28 B vacated logger in `0x00b164b0`, `S5[9]` Step 0)
 *   8. `.text.tsft_is_cap` @ `0x00b370fa..0x00b3712a` (48 B in-place `is_timeshift_capture`)
 *   9. `.text.tsft_qcfg`   @ `0x00b11d4c..0x00b11d78` (44 B in-place `TimeshiftQueueController::SetConfig` tail)
 */
    .syntax unified
    .cpu cortex-r5
    .thumb

#ifdef BUILD_TSFT_CAVE
    .section .text.tsft_cave, "ax", %progbits
    .global tsft_get_f1_r2
    .type   tsft_get_f1_r2, %function
tsft_get_f1_r2:
    push    {r0, lr}
    bl      tsft_get_f1_r0
    mov     r2, r0
    pop     {r0, pc}

    .global tsft_get_f1_r0
    .type   tsft_get_f1_r0, %function
tsft_get_f1_r0:
    push    {r1, r2}
    ldr     r1, .L_tsft_mb
    ldr     r0, [r1, #0]
    ldr     r2, .L_tsft_magic
    cmp     r0, r2
    ite     eq
    ldrbeq  r0, [r1, #17]
    movne   r0, #0
    pop     {r1, r2}
    bx      lr
    nop
    .balign 4
.L_tsft_mb:
    .word   0x00115880
.L_tsft_magic:
    .word   0x54465354
#endif

#ifdef BUILD_TSFT_BB4
    /* Assembled @ 0x00485fe8 (24 B exact: 0x00485fe8..0x00486000, RX .text XN=0).
     * Called via `bl` ONLY from Stage 5 (`0x00481972`), where `r5 = ctx` and `r6 = 0x66e8`
     * (established at `0x004818de`). Stage 4 (`0x0048461c`) stays 100% stock non-stacked! */
    .section .text.tsft_bb4, "ax", %progbits
    .global tsft_bb4_r5
    .type   tsft_bb4_r5, %function
tsft_bb4_r5:
    push    {r1, lr}                /* +0x00 (2 B) */
    bl      tsft_get_f1_r0          /* +0x02 (4 B): r0 = (magic=='TSFT') ? trig_95 : 0 (preserves r1..fp) */
    cbz     r0, .L_bb4_stk          /* +0x06 (2 B): cold boot / disarmed -> stock [r5 + 0xbb4] */
    ldr     r0, [r5, r6]            /* +0x08 (2 B): r0 = [r5 + 0x66e8] */
    cmp     r0, #2                  /* +0x0a (2 B): Timeshift pre-capture frame? */
    bne     .L_bb4_stk              /* +0x0c (2 B) */
    movs    r0, #4                  /* +0x0e (2 B): select S5[9] TimeshiftQueue Push! */
    pop     {r1, pc}                /* +0x10 (2 B) */
.L_bb4_stk:
    ldr.w   r0, [r5, #0xbb4]        /* +0x12 (4 B): stock [r5 + 0xbb4] (never modified in RAM!) */
    pop     {r1, pc}                /* +0x16 (2 B) -> +0x18 = 24 B exact */
#endif

#ifdef BUILD_TSFT_S6
    /* Assembled @ 0x0048602c (22 B exact: 0x0048602c..0x00486042, RX .text XN=0).
     * Entered via TBB1[7] (`cap_mode == 0x1a`) inside 0x00485f00 (`push {r4, r5, r7, lr}`, lr is scratch). */
    .section .text.tsft_s6, "ax", %progbits
    .global tsft_s6_mode1a
    .type   tsft_s6_mode1a, %function
tsft_s6_mode1a:
    bl      tsft_get_f1_r0          /* +0x00 (4 B): r0 = (magic=='TSFT') ? trig_95 : 0 */
    cbz     r0, .L_s6_stk           /* +0x04 (2 B): disarmed -> stock 0x00485fd8 */
    movw    r0, #0x66e8             /* +0x06 (4 B) */
    ldr     r0, [r4, r0]            /* +0x0a (2 B): r0 = [r4 + 0x66e8] */
    lsrs    r1, r0, #1              /* +0x0c (2 B): (r0 >> 1) == 1 iff r0 in {2, 3} */
    cmp     r1, #1                  /* +0x0e (2 B) */
    .short  0xd0af                  /* +0x10 (2 B @ 0x48603c): beq #0x00485f9e (Capstone+Oracle verified) */
.L_s6_stk:
    .short  0xe7cb                  /* +0x12 (2 B @ 0x48603e): b   #0x00485fd8 (Capstone+Oracle verified) */
    nop                             /* +0x14 (2 B) -> +0x16 = 22 B exact */
#endif

#ifdef BUILD_TSFT_S4PRED
    /* Assembled @ 0x00b1db40 (28 B exact: 0x00b1db40..0x00b1db5c, RX .text XN=0).
     * Shared predicate for Stage 4 deferral of #0xb15ea0 & #0xb17422 on non-stacked IMX410.
     * Input : r0 = task
     * Output: r0 = task (preserved!), Z=1 (`eq`) iff [task+0x20]==4 && 'TSFT' armed && [[task]+0x66e8]==2.
     * Clobbers ONLY r1, r2, r3 (never touches sp, ip, or r4..fp). */
    .section .text.tsft_s4pred, "ax", %progbits
    .global tsft_is_s4_defer
    .type   tsft_is_s4_defer, %function
tsft_is_s4_defer:
    ldr     r1, [r0, #0x20]         /* +0x00 (2 B): r1 = task->stage_id */
    cmp     r1, #4                  /* +0x02 (2 B): Stage 4? (if != 4, Z=0 / ne!) */
    bne     .L_def_ret              /* +0x04 (2 B) */
    mov     r3, lr                  /* +0x06 (2 B): save caller lr (`tsft_get_f1_r2` preserves r0, r1, r3) */
    bl      tsft_get_f1_r2          /* +0x08 (4 B): r2 = (magic=='TSFT') ? trig_95 : 0; r0 = task */
    mov     lr, r3                  /* +0x0c (2 B): restore caller lr */
    cbz     r2, .L_def_cmp          /* +0x0e (2 B): disarmed (r2==0) -> `cmp r2, #2` sets Z=0 (ne)! */
    ldr     r3, [r0, #0]            /* +0x10 (2 B): r3 = [task] = ctx */
    movw    r1, #0x66e8             /* +0x12 (4 B) */
    ldr     r2, [r3, r1]            /* +0x16 (2 B): r2 = [ctx + 0x66e8] */
.L_def_cmp:
    cmp     r2, #2                  /* +0x18 (2 B): Z=1 (eq) iff armed && [ctx + 0x66e8] == 2 */
.L_def_ret:
    bx      lr                      /* +0x1a (2 B) -> +0x1c = 28 B exact */
#endif

#ifdef BUILD_TSFT_DB15
    /* Assembled @ 0x00b11d38 (20 B exact: 0x00b11d38..0x00b11d4c, RX .text XN=0).
     * Called via `bl` from `0x00b15ea4` (replacing `sub sp, #0x18; mov r4, r0`).
     * Defers `0x00b15ea0` (`[0x01a3ab10]` decrement + NID 0x1015/101e) from Stage 4 to Stage 6! */
    .section .text.tsft_db15, "ax", %progbits
    .global tsft_defer_b15ea0
    .type   tsft_defer_b15ea0, %function
tsft_defer_b15ea0:
    mov     ip, lr                  /* +0x00 (2 B): save return addr 0x00b15ea9 in ip */
    bl      tsft_is_s4_defer        /* +0x02 (4 B): r0 = task preserved; Z=1 (eq) -> defer */
    bne     .L_db15_stk             /* +0x06 (2 B) */
    movs    r0, #0                  /* +0x08 (2 B): return 0 in Stage 4 (Stage 6[4/6/8] will run it once!) */
    pop     {r4, r6, r7, pc}        /* +0x0a (2 B) */
.L_db15_stk:
    sub     sp, #0x18               /* +0x0c (2 B): displaced 0x00b15ea4 */
    mov     r4, r0                  /* +0x0e (2 B): displaced 0x00b15ea6 */
    bx      ip                      /* +0x10 (2 B): resume 0x00b15ea8 */
    nop                             /* +0x12 (2 B) -> +0x14 = 20 B exact */
#endif

#ifdef BUILD_TSFT_DB17
    /* Assembled @ 0x00b11df8 (24 B exact: 0x00b11df8..0x00b11e10, RX .text XN=0).
     * Called via `bl` from `0x00b1742a` (replacing `sub sp, #4; ldr r4, [r0]`).
     * Defers `0x00b17422` from Stage 4 to `Stage6[4/6]` Step 2 (and skips it on S1 discard `Stage6[8]`)! */
    .section .text.tsft_db17, "ax", %progbits
    .global tsft_defer_b17422
    .type   tsft_defer_b17422, %function
tsft_defer_b17422:
    mov     ip, lr                  /* +0x00 (2 B): save return addr 0x00b1742f in ip */
    bl      tsft_is_s4_defer        /* +0x02 (4 B): r0 = task preserved; Z=1 (eq) -> defer */
    bne     .L_db17_stk             /* +0x06 (2 B) */
    movs    r0, #0                  /* +0x08 (2 B): return 0 in Stage 4 */
    pop.w   {r8, sb, sl, fp}        /* +0x0a (4 B): pop 0x00b17426 high registers */
    pop     {r4, r5, r6, r7, pc}    /* +0x0e (2 B): pop 0x00b17422 frame */
.L_db17_stk:
    sub     sp, #4                  /* +0x10 (2 B): displaced 0x00b1742a */
    ldr     r4, [r0, #0]            /* +0x12 (2 B): displaced 0x00b1742c */
    bx      ip                      /* +0x14 (2 B): resume 0x00b1742e */
    nop                             /* +0x16 (2 B) -> +0x18 = 24 B exact */
#endif

#ifdef BUILD_TSFT_S5S0
    /* Assembled @ 0x00b164bc (28 B exact: 0x00b164bc..0x00b164d8, RX .text XN=0).
     * Entered via `b.w` from `S5[9]` Step 0 (`0x00481c2c`, replacing `b.w #0x49b67c`).
     * Runs stock `#0x49b67c(task)` first, then on non-stacked sensor (`[ctx + 0xbb4] != 4`) runs
     * stock non-stacked PreReview handoff `#0x496d48(task)` (`Stage 18[0]`) so EVF/LCD stays live
     * and PreReview display handles are recycled across arbitrary S1 pre-capture hold durations! */
    .section .text.tsft_s5s0, "ax", %progbits
    .global tsft_s5_step0
    .type   tsft_s5_step0, %function
tsft_s5_step0:
    push    {r4, lr}                /* +0x00 (2 B): 8-byte AAPCS stack aligned! */
    mov     r4, r0                  /* +0x02 (2 B): r4 = task */
    bl      stock_s5_49b67c         /* +0x04 (4 B): r0 = 0x0049b67c(task) */
    cbnz    r0, .L_s5s0_ret         /* +0x08 (2 B): propagate non-zero retry/error code */
    ldr     r1, [r4, #0]            /* +0x0a (2 B): r1 = [task] = ctx */
    ldr.w   r1, [r1, #0xbb4]        /* +0x0c (4 B): r1 = [ctx + 0xbb4] */
    cmp     r1, #4                  /* +0x10 (2 B): stacked sensor? */
    beq     .L_s5s0_ret             /* +0x12 (2 B): if stacked, r0 == 0 -> done */
    mov     r0, r4                  /* +0x14 (2 B): r0 = task */
    bl      stock_s5_496d48         /* +0x16 (4 B): r0 = 0x00496d48(task) -> Stage 18[0] LiveView! */
.L_s5s0_ret:
    pop     {r4, pc}                /* +0x1a (2 B) -> +0x1c = 28 B exact */
#endif

#ifdef BUILD_TSFT_IS_CAP
    /* Assembled @ 0x00b370fa (48 B, ending with stock `0x00b37128: bx lr`).
     * `tsft_get_f1_r0` is provided via linker symbol = 0x0052237a | 1. */
    .section .text.tsft_is_cap, "ax", %progbits
    .global tsft_is_timeshift_capture
    .type   tsft_is_timeshift_capture, %function
tsft_is_timeshift_capture:
    mov     r1, r0                  /* +0x00 (2 B): r1 = cap_mode */
    mov     r3, lr                  /* +0x02 (2 B): preserve caller lr without touching stack */
    bl      tsft_get_f1_r0          /* +0x04 (4 B): r0 = (magic=='TSFT') ? trig_95 : 0 */
    mov     lr, r3                  /* +0x08 (2 B): restore caller lr */
    mov     r2, r0                  /* +0x0a (2 B): r2 = trig_95 */
    movs    r0, #0                  /* +0x0c (2 B): default return = 0 */
    cbz     r2, .L_iscap_ret        /* +0x0e (2 B): cold boot / disarmed / trig==0 -> ret 0 */
    cmp     r2, #0xff               /* +0x10 (2 B): trig == 0xff -> ret 0 */
    beq     .L_iscap_ret            /* +0x12 (2 B) */
    movw    r3, #0x5880             /* +0x14 (4 B): r3 = 0x00115880 */
    movt    r3, #0x0011             /* +0x18 (4 B) */
    ldrb    r3, [r3, #16]           /* +0x1c (2 B): r3 = gate_94 @ 0x00115890 */
    lsls    r3, r3, #27             /* +0x1e (2 B): bit 4 (0x10) -> N */
    bpl     .L_iscap_ret            /* +0x20 (2 B): bit 4 == 0 -> ret 0 */
    cmp     r1, #1                  /* +0x22 (2 B): Cont E-Shutter mode 1 */
    itt     ne                      /* +0x24 (2 B) */
    cmpne   r1, #0x21               /* +0x26 (2 B): Cont E-Shutter mode 0x21 */
    cmpne   r1, #0x1a               /* +0x28 (2 B): Cont E-Shutter mode 0x1a */
    it      eq                      /* +0x2a (2 B) */
    moveq   r0, #1                  /* +0x2c (2 B) */
.L_iscap_ret:
    bx      lr                      /* +0x2e (2 B) == stock 0x00b37128: 70 47 */
#endif

#ifdef BUILD_TSFT_QCFG
    /* Assembled @ 0x00b11d4c (44 B exact: 0x00b11d4c..0x00b11d78). */
    .section .text.tsft_qcfg, "ax", %progbits
    .global tsft_queue_cfg
    .type   tsft_queue_cfg, %function
tsft_queue_cfg:
    ldr     r1, .L_q_mb             /* +0x00 (2 B): r1 = 0x00115880 */
    ldr     r3, .L_q_magic          /* +0x02 (2 B): r3 = 0x54465354 */
    ldr     r2, [r1, #0]            /* +0x04 (2 B): r2 = sh32[0] */
    cmp     r2, r3                  /* +0x06 (2 B) */
    ittee   eq                      /* +0x08 (2 B) */
    ldrbeq  r2, [r1, #18]           /* +0x0a (2 B): mode_96 @ 0x00115892 */
    ldrbeq  r1, [r1, #19]           /* +0x0c (2 B): dur_97  @ 0x00115893 */
    movne   r2, #0                  /* +0x0e (2 B) */
    movne   r1, #0                  /* +0x10 (2 B) */
    movs    r3, #10                 /* +0x12 (2 B) */
    cmp     r2, #1                  /* +0x14 (2 B) */
    itte    eq                      /* +0x16 (2 B) */
    moveq   r2, #0                  /* +0x18 (2 B): [r0,#0x14] = 0 (time-window mode) */
    muleq   r1, r3, r1              /* +0x1a (2 B): [r0,#0x18] = dur_97 * 10 ms */
    movne   r2, #1                  /* +0x1c (2 B): [r0,#0x14] = 1 (stock frame-count mode) */
    str     r2, [r0, #0x14]         /* +0x1e (2 B) */
    str     r1, [r0, #0x18]         /* +0x20 (2 B) */
    bx      lr                      /* +0x22 (2 B @ 0x00b11d6e) */
    .balign 4
.L_q_mb:
    .word   0x00115880              /* +0x24 (4 B @ 0x00b11d70) */
.L_q_magic:
    .word   0x54465354              /* +0x28 (4 B @ 0x00b11d74) */
#endif
