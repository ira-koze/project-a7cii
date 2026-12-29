/*
 * precap_timeshift_cp.S — Wave 45 Companion Level 16/17 CP .text Hook (`precap_cp_c2_v1`)
 *                         for `precap_timeshift_c2_v1` (Sony ILCE-7CM2 / a7C II, Ver. 2.01)
 *
 * Eliminates all reads/writes to User-Backup BKID 0x00030072 / 0x000300af
 * (`0x01a53494..0x01a53497`, i.e. `[0x01a533a4 + 0xf0..0xf3]`) by redirecting
 * CP's four Timeshift configuration readers to `precap_timeshift`'s unbacked
 * volatile 64-byte CP BOOT RAM mailbox at `0x00115880` (`W23_TIMESHIFT_REG`),
 * strictly gated by `'TSFT'` magic (`0x54465354` @ `0x00115880`):
 *
 *   Mailbox layout (`0x00115880..0x001158bf`, unbacked volatile CP RAM):
 *     +0x00 (u32): magic    = 0x54465354 ('TSFT') when armed; 0 on cold boot / disarmed
 *     +0x04 (u32): hw_mode  = 1..4 when armed; 0 when disarmed
 *     +0x08 (u32): packed   = en | (trig_95 << 8) | (mode_96 << 16) | (dur_97 << 24)
 *     +0x0c (u32): seq      = monotonic commit sequence
 *     +0x10 (u8) : gate_94  = 0x10 (bit 4 queue-routing gate; bits 0/1/7 = 0)
 *     +0x11 (u8) : trig_95  = 0x11 (S1) or 0x21 (AF-ON)
 *     +0x12 (u8) : mode_96  = 0x01 (time-window mode)
 *     +0x13 (u8) : dur_97   = 30 (300 ms), 50 (500 ms), or 100 (1000 ms)
 *
 *   When `*(u32*)0x00115880 != 0x54465354` (cold boot, uninitialized RAM, Off, or L38):
 *     - Every redirected reader evaluates to 100% stock `0` (`gate_94=0, trig_95=0,
 *       mode_96=0, dur_97=0`) without ever reading `0x01a53494..0x01a53497`!
 *
 *   Sections compiled & verified at exact VAs by `build_precap_timeshift_v1.py`:
 *     1. `.text.tsft_cave` @ `0x00522370..0x00522398` (40 B pure-zero RX `.text`
 *        linker interworking-veneer alignment padding, 0 cross-profile collisions):
 *          - `tsft_get_f1_r2` @ `0x00522370`: loads `r2 = (magic=='TSFT') ? trig_95 : 0`
 *            while preserving `r0, r1, r3..r12` (incl. `r0, r1, r5, r6, r8, sb, sl` @ `0x004b5304`).
 *          - `tsft_get_f1_r0` @ `0x0052237a`: loads `r0 = (magic=='TSFT') ? trig_95 : 0`
 *            while preserving `r1..r12` (incl. `r6` @ `0x004b51d8` and `r5..sl` @ `0x004b555a`).
 *     2. `.text.tsft_is_cap` @ `0x00b370fa..0x00b37128` (46 B in-place replacement up to
 *        stock `0x00b37128: bx lr`): `'TSFT'`-gated `is_timeshift_capture(cap_mode)`.
 *     3. `.text.tsft_qcfg` @ `0x00b11d4c..0x00b11d78` (44 B in-place replacement of
 *        `TimeshiftQueueCfg` tail): `'TSFT'`-gated `[r0,#0x14]` / `[r0,#0x18]` setup.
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

#ifdef BUILD_TSFT_IS_CAP
    /* Assembled @ 0x00b370fa (46 B, falling into stock `0x00b37128: bx lr`).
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
    bx      lr                      /* +0x22 (2 B) */
    .balign 4
.L_q_mb:
    .word   0x00115880              /* +0x24 (4 B @ 0x00b11d70) */
.L_q_magic:
    .word   0x54465354              /* +0x28 (4 B @ 0x00b11d74) */
#endif
