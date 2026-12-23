/*
 * evf_cave.S — Wave 24 G2: EVF Auto:1/Auto:2 + 500ms Anti-Chest Debounce AP RX Cave
 * Placed strictly inside appFw.so free dead .rela.dyn cave 0x1655e00..0x1655e9f (148 B <= 160 B).
 * (Avoids retired shutter_dial_c2_v19 / lcdcycle_c2_v1 at 0x1656550 -> 0 collisions across ALL 122+ headers!)
 *
 * Invariants:
 *   - 0 ADRP, 0 ARMv8.1 LSE, 0 stack traffic in trampolines.
 *   - 100% fallback-safe when L37 PB block is absent or put back (executes exact stock path).
 *   - Leaf discovery via donor leaf 0x05AE9440 + 0xA8 (fn_avail = blk + 0x40).
 */
.text
.balign 4

.equ LEAF_AVAIL_DELTA, (0x05AE9440 + 0xA8 - 0x1655E00)
.equ EVF_MAGIC,        0x46564557   /* 'WEVF' */

.global find_evf_blk
.global tramp_decider
.global tramp_eye_on
.global tramp_eye_off
.global orig_eye_on
.global orig_eye_off

/* find_evf_blk: clobbers x15, x16, x17, flags; returns via x14 with x16 = blk or 0 */
find_evf_blk:
    adr     x16, .
    ldr     w17, lit_delta
    ldr     x16, [x16, x17]
    sub     x16, x16, #0x40
    tst     x16, #0xfff
    b.ne    .Lfail
    ldr     w17, [x16]
    ldr     w15, lit_magic
    cmp     w17, w15
    b.eq    .Lok
.Lfail:
    mov     x16, xzr
.Lok:
    ret     x14

/* Hook A @ 0x25fbaf4 (replaces `cmp w25, #7`): overrides w25 if L37 H.data->w25_override != 0 */
tramp_decider:
    adr     x14, .+8
    b       find_evf_blk
    cbz     x16, .Ldec_ret
    ldr     x16, [x16, #0x10]       /* H.data */
    ldr     w17, [x16, #0x18]       /* w25_override: 0=Auto:1/Stock, 2=Auto:2, 7=LCD-Only */
    cmp     w17, #0
    csel    w25, w17, w25, ne
.Ldec_ret:
    cmp     w25, #7                 /* stock 0x25fbaf4 */
    b       target_decider_ret      /* 0x25fbaf8 */

/* Hook B1 @ 0x268cd88 (EYE_CONTACT_ON): dispatches to L37 H.e_eye_on (+0x38) if loaded */
tramp_eye_on:
    mov     w13, #0x38
    b       common_eye

/* Hook B2 @ 0x268cf14 (EYE_CONTACT_OFF): dispatches to L37 H.e_eye_off (+0x3c) if loaded */
tramp_eye_off:
    mov     w13, #0x3c
common_eye:
    adr     x14, .+8
    b       find_evf_blk
    cbz     x16, .Leye_fb
    ldr     w17, [x16, x13]
    add     x16, x16, x17
    br      x16
.Leye_fb:
    tbnz    w13, #2, orig_eye_off   /* 0x38 bit2=0 -> ON; 0x3c bit2=1 -> OFF */

/* Callable original-entry thunks invoked by L37 hooks & debounce worker */
orig_eye_on:
    stp     x29, x30, [sp, #-0x70]! /* stock 0x268cd88 */
    b       target_eye_on_ret       /* 0x268cd8c */

orig_eye_off:
    stp     x29, x30, [sp, #-0x80]! /* stock 0x268cf14 */
    b       target_eye_off_ret      /* 0x268cf18 */

lit_delta:
    .word   LEAF_AVAIL_DELTA
lit_magic:
    .word   EVF_MAGIC
