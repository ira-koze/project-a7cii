.section .text.reopen, "ax"
.align 2

/* Wave 14 Cross-Codec Reopen & No-Proxy Clean-Recovery Cave (Cave 2 @ 0x09be00..0x09c340)
 * Lives inside dead factory benchmark _ZN3mpr3dbg31ProssecingTimeMeasurmentForSiDBEjj (0 retail callers, 0 .rela.dyn).
 * Strict invariants: 0 ADRP, 0 ADR, 0 ARMv8.1 LSE, 0 B .data/.bss, 100% PIC via bl+add+add.
 *
 * Shared libmpr.so .bss tail state @ libmpr_base + 0x459f20:
 *   [+0x00] u32 open_fmt            : FileFormat currently open in av-cam.bin (0=closed, 5=AVC Long, 0x14=AVC Intra, 0xf=HEVC)
 *   [+0x04] u32 reopen_flag         : 0=normal, 1=reopen from ProcInPlayPbStart, 2=reopen from ChangeContents
 *   [+0x08] u32 reopen_open_pending : 0=cold open, 1/2=cross-codec reopen DecOpen in flight -> Start(0) even if s_state != 1
 */

/* Leaf-safe RW-tail resolver: returns x9 = libmpr_base + 0x459f20.
 * Clobbers ONLY x9, x17, x30 (caller invokes via bl). ZERO ADRP / ZERO ADR! */
.globl reopen_rw_base
reopen_rw_base:
    mov     x17, x30
    bl      1f
1:
    .set    rw2_delta, (0x459f20 - 0x09be00 - (1b - reopen_rw_base))
    add     x9, x30, #(rw2_delta >> 12), lsl #12
    add     x9, x9, #(rw2_delta & 0xfff)
    mov     x30, x17
    ret

/* Compute MoviePlayer FileFormat from s_pbStartParam (x19):
 *   video_codec==0, gop==0 -> 5 (AVC Long)
 *   video_codec==0, gop==1 -> 0x14 (AVC Intra)
 *   video_codec==1         -> 0xf (HEVC)
 *   video_codec>=2         -> 0 (No-Proxy reject)
 * Output: w10. Clobbers ONLY w10, w11, NZCV. */
.globl reopen_calc_fmt
reopen_calc_fmt:
    ldp     w10, w11, [x19, #0x70]
    cbnz    w10, 1f
    cmp     w11, #1
    mov     w10, #5
    mov     w11, #0x14
    csel    w10, w11, w10, eq
    ret
1:
    cmp     w10, #1
    mov     w11, #0xf
    csel    w10, w11, wzr, eq
    ret

/* Helper: sets reopen_flag = (open_fmt != 0 && new_fmt != open_fmt) ? w12 : 0.
 * Input: x19 = &s_pbStartParam, w12 = flag (1=ProcInPlayPbStart, 2=ChangeContents). */
reopen_mark_if_diff:
    stp     x29, x30, [sp, #-16]!
    bl      reopen_rw_base
    bl      reopen_calc_fmt
    ldr     w13, [x9]              /* open_fmt */
    cbz     w13, 1f
    cmp     w10, w13
    b.ne    2f
1:
    mov     w12, #0
2:
    stp     w12, wzr, [x9, #4]     /* reopen_flag = w12, reopen_open_pending = 0 */
    ldp     x29, x30, [sp], #16
    ret

/* Hook 1: MoviePlayer::GetPbStartParam @ 0x0ff364 (stock: mov w0, #0x2313; x19 = &s_pbStartParam) */
.globl cave2_hook_getpb
cave2_hook_getpb:
    stp     x29, x30, [sp, #-16]!
    bl      og_proxy_redirect
    mov     w12, #1
    bl      reopen_mark_if_diff
    ldp     x29, x30, [sp], #16
    mov     w0, #0x2313
    ret

/* Hook 2: MoviePlayer::ChangeContents @ 0x100228 (stock: ldr w0, [x22]; x19 = &s_pbStartParam, x22 = &s_state) */
.globl cave2_hook_chg
cave2_hook_chg:
    stp     x29, x30, [sp, #-16]!
    bl      og_proxy_redirect
    ldr     w0, [x22]
    cmp     w0, #8
    b.hi    1f
    mov     x10, #1
    lsl     x10, x10, x0
    mov     x11, #0x134            /* states {2=PLAY, 4=PAUSE, 5=FRAME, 8=ERR} */
    tst     x10, x11
    b.eq    1f
    mov     w12, #2
    bl      reopen_mark_if_diff
1:
    ldp     x29, x30, [sp], #16
    ldr     w0, [x22]
    ret

/* Hook 7: MoviePlayer::SetDecCloseParam @ 0x102b7c (stock: mov w0, #0x420; x1 live!)
 * Resets CPAPP PB_ASPECT_REG to 16:9 ONLY on real playback close (reopen_flag == 0),
 * preventing aspect flicker during seamless cross-codec reopen! */
.globl cave2_hook_decclose
cave2_hook_decclose:
    stp     x29, x30, [sp, #-32]!
    str     x1, [sp, #16]
    bl      reopen_rw_base
    ldr     w10, [x9, #4]          /* reopen_flag */
    cbnz    w10, 1f
    movz    w0, #0x5042, lsl #16
    bl      mpr_publish_pb_aspect
1:
    ldr     x1, [sp, #16]
    ldp     x29, x30, [sp], #32
    mov     w0, #0x420
    ret

/* Hook 16: MoviePlayer::SendCodecDecOpen @ 0x101624 (stock: mov w0, #4, ONLY on Codec::DecOpen success; w19 = FileFormat) */
.globl cave2_hook_decopen
cave2_hook_decopen:
    stp     x29, x30, [sp, #-16]!
    bl      reopen_rw_base
    stp     w19, wzr, [x9]         /* open_fmt = w19, reopen_flag = 0 */
    ldp     x29, x30, [sp], #16
    mov     w0, #4
    ret

/* Hook 17: MoviePlayer::SendCodecDecStop @ 0x100084 (stock: mov x3, #0; w1 = computed FileFormat)
 * Always sends DecStop to the ACTUALLY OPEN av-cam.bin codec channel (open_fmt)! */
.globl cave2_hook_decstop
cave2_hook_decstop:
    stp     x29, x30, [sp, #-16]!
    bl      reopen_rw_base
    ldr     w10, [x9]              /* open_fmt */
    cmp     w10, #0
    csel    w1, w10, w1, ne
    ldp     x29, x30, [sp], #16
    mov     x3, #0
    ret

/* Hook 18: MoviePlayer::SendCodecDecClose @ 0x102c84 (stock: mov x0, x21; w19 = computed FileFormat)
 * Always closes the ACTUALLY OPEN av-cam.bin codec channel (open_fmt) and clears open_fmt = 0! */
.globl cave2_hook_decclose_fmt
cave2_hook_decclose_fmt:
    stp     x29, x30, [sp, #-16]!
    bl      reopen_rw_base
    ldr     w10, [x9]              /* open_fmt */
    cmp     w10, #0
    csel    w19, w10, w19, ne
    str     wzr, [x9]              /* open_fmt = 0 */
    str     wzr, [x9, #8]          /* reopen_open_pending = 0 (preserve reopen_flag @ [x9, #4]) */
    ldp     x29, x30, [sp], #16
    mov     x0, x21
    ret

/* Hook 19: MoviePlayer::ProcInPlayPbStart @ 0x0fffd4 (stock: bl #0x81480 SendMovieReaderStop; x30 dead)
 * Same-codec (reopen_flag == 0): stock SendMovieReaderStop + state = 3 (NEXT).
 * Cross-codec / No-Proxy (reopen_flag != 0): SendCodecDecStop(open_fmt) + state = 1 (PREPARATION) -> full reopen! */
.globl cave2_hook_playpb
cave2_hook_playpb:
    bl      reopen_rw_base
    ldr     w10, [x9, #4]          /* reopen_flag */
    cbnz    w10, 1f
    bl      send_mr_stop           /* 0x081480 */
    b       playpb_cont            /* 0x0fffd8 */
1:
    bl      send_dec_stop          /* 0x07ece0 */
    mov     w0, #1                 /* PREPARATION */
    b       playpb_upd             /* 0x0fffdc */

/* Hook 20: MoviePlayer::RecvCallbackDecStopComplete @ 0x102df0 (stock: tst x0, x1; x0 = 1<<state, x1 = 0x36; x30 dead)
 * - States {1=PREP, 2=PLAY, 4=PAUSE, 5=FRAME} (mask 0x36): if reopen_flag != 0 -> SendCodecDecClose (0x102e00);
 *   else stock 0x102df4 (SendMovieReaderStop).
 * - State 8 (INTERNAL_PAUSE / StreamEnd, bit 8): if reopen_flag != 0 (ChangeContents/PbStart reopen raced before
 *   UpdateMoviePlayerState(1)), keep reopen_flag, promote s_state = 1 (so RecvCallbackStopCmp routes to ProcInPlayStopCmp
 *   instead of dropping state 8!), and branch to SendCodecDecClose (0x102e00)!
 * - States {0, 3, 6=STOP, 7=INT_STOP} or State 8 with reopen_flag == 0: clear reopen_flag & reopen_open_pending,
 *   restore Z=1 -> stock 0x102df4 (tst x0, #0x1c0 -> SendCodecDecClose for {6, 7, 8}). */
.globl cave2_hook_decstop_cmp
cave2_hook_decstop_cmp:
    bl      reopen_rw_base         /* preserves x0, x1 */
    ldr     w10, [x9, #4]          /* reopen_flag */
    tst     x0, x1                 /* {1,2,4,5}? */
    b.ne    1f
    tbz     x0, #8, 2f             /* state 8 (INTERNAL_PAUSE)? */
    cbz     w10, 2f                /* state 8 with reopen_flag == 0 -> stock PbStop/close */
    mov     w0, #1                 /* promote state 8 -> PREPARATION so StopCmp hits ProcInPlayStopCmp */
    bl      update_mp_state        /* 0x080d30 */
    b       decstop_close          /* 0x102e00 SendCodecDecClose() */
1:
    cbz     w10, 3f                /* Z=0 preserved -> stock 0x102df4 b.ne #0x102e54 */
    b       decstop_close          /* 0x102e00 SendCodecDecClose() */
2:
    stp     wzr, wzr, [x9, #4]     /* PbStop / IntStop: clear reopen_flag & reopen_open_pending */
    tst     x0, x1                 /* Z=1 -> fall through to 0x102df8 tst x0, #0x1c0 */
3:
    b       decstop_cont           /* 0x102df4 */

/* Hook 23: MoviePlayer::RecvCallbackDecOpenComplete @ 0x103740 (stock: cmp w0, #1; w0 = s_state, x30 dead)
 * Normal cold open (reopen_open_pending == 0): 100% stock cmp w0, #1 -> 0x103744.
 * Cross-codec reopen (reopen_open_pending != 0): clears one-shot flag; for active/reopen states
 * {1=PREP, 2=PLAY, 4=PAUSE, 5=FRAME, 8=INTERNAL_PAUSE}, guarantees s_state = 1 (PREPARATION) so downstream
 * RecvCallbackStartCmp & RecvCallbackHideToShowFrame complete cleanly, and branches to 0x103748 ->
 * SendMovieReaderStart(0) (reads NEW s_pbStartParam, startPts=0x15f90, isFirstStart=1)!
 * If interrupted by PbStop / IntStop (state in {0, 3, 6, 7}), falls through cleanly without starting reader! */
.globl cave2_hook_decopen_cmp
cave2_hook_decopen_cmp:
    bl      reopen_rw_base         /* preserves w0 (s_state) */
    ldr     w10, [x9, #8]          /* reopen_open_pending (0, 1, or 2) */
    cbz     w10, 2f
    str     wzr, [x9, #8]          /* one-shot clear */
    cmp     w0, #1
    b.eq    1f                     /* already PREPARATION -> SendMovieReaderStart(0) */
    cmp     w0, #8
    b.hi    2f
    mov     x11, #1
    lsl     x11, x11, x0
    mov     x12, #0x134            /* {2=PLAY, 4=PAUSE, 5=FRAME, 8=INTERNAL_PAUSE} */
    tst     x11, x12
    b.eq    2f                     /* STOP / INT_STOP / IDLE / NEXT -> drop cleanly */
    mov     w0, #1                 /* promote to PREPARATION so StartCmp & HideToShowFrame succeed */
    bl      update_mp_state        /* 0x080d30 */
1:
    b       decopen_cmp_start      /* 0x103748: mov w0, #0; bl SendMovieReaderStart(0) */
2:
    cmp     w0, #1                 /* restore exact stock NZCV for 0x103744 b.ne #0x1037e4 */
    b       decopen_cmp_cont       /* 0x103744 */

/* Hook 21: MoviePlayer::ProcInPlayStopCmp @ 0x1038d4 (stock: bl #0x7e080 SendMovieReaderStart(w0))
 * Normal (reopen_flag == 0): stock tail-call SendMovieReaderStart(w0).
 * Cross-codec reopen (reopen_flag != 0): atomically clears reopen_flag and sets reopen_open_pending = old_reopen
 * BEFORE SendCodecDecOpen() (race-free against async DecOpenComplete IRQ):
 *   - w0 == 0: valid new codec opened -> RecvCallbackDecOpenComplete will call SendMovieReaderStart(0) even if s_state != 1!
 *   - w0 != 0 (e.g. No-Proxy video_codec==2): clears reopen_open_pending, resets 16:9, clears sb_changeContents,
 *     fires MoviePlayer::Callback(3/0, 2) to unlock IntegPlay ("Unable to display."), and calls
 *     ProcInInternalStopStopCmp -> frees DMM + returns cleanly to IDLE! */
.globl cave2_hook_playstop_cmp
cave2_hook_playstop_cmp:
    stp     x29, x30, [sp, #-32]!
    stp     x19, x20, [sp, #16]
    mov     w19, w0
    bl      reopen_rw_base
    ldr     w20, [x9, #4]          /* old_reopen (0, 1, or 2) */
    cbnz    w20, 1f
    mov     w0, w19
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp], #32
    b       send_mr_start          /* 0x07e080 */
1:
    stp     wzr, w20, [x9, #4]     /* reopen_flag = 0, reopen_open_pending = old_reopen (1 or 2) */
    bl      send_dec_open          /* 0x080d60 */
    cbz     w0, 2f
    mov     w19, w0                /* save error code */
    movz    w0, #0x5042, lsl #16   /* PB_ASPECT_16_9 */
    bl      mpr_publish_pb_aspect
    bl      reopen_rw_base         /* x9 = libmpr_base + 0x459f20 */
    str     wzr, [x9, #8]          /* clear reopen_open_pending on DecOpen error */
    sub     x10, x9, #0xc8, lsl #12
    sub     x10, x10, #0xc0        /* x10 = libmpr_base + 0x391e60 (&sb_changeContents) */
    strb    wzr, [x10]
    cmp     w20, #2
    mov     w0, #3                 /* CHANGE_CONTENTS_CMP */
    csel    w0, w0, wzr, eq        /* else 0 = PB_START_CMP */
    mov     w1, #2                 /* error status */
    mov     x2, sp                 /* readable 1-byte stack slot */
    mov     w3, #1
    bl      mp_callback            /* 0x080ab0 MoviePlayer::Callback */
    mov     w0, #0
    mov     w1, #0
    mov     x2, #0
    mov     w3, #0
    mov     x4, #0
    bl      proc_int_stop          /* 0x07f4c0 ProcInInternalStopStopCmp -> IDLE + FreeDmm(0x11) */
    mov     w0, w19
2:
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp], #32
    ret
