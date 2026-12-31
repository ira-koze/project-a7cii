/*
 * af_spot_custom_cp.S — Wave 24 G1: Real CP PDAF/CDAF Spot XS/XL & Custom Cinema Bars
 *                       (`af_spot_custom_cp_c2_v1`, ARMv7-R Thumb-2, Levels 16/17)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01, cpapp-b.bin)
 *
 * Strictly zero-filled XN=0 .text caves (ZERO write OR guard overlap across ALL active Wave 15-24
 * CP headers: cp_wake_heal 0x00c2ff00..0x00c2ff3f, xpan_cp, evffill, og_multi_cp_w15, ff60p_*,
 * scope120p_cp, og1080_hfr_cp, gate3_pal50_12b_cp, and 0x0165cf50!):
 *   - Slice A: 0x00c2f3e0..0x00c2f3ff (32 B) -> afbx_chk (14 B) + tramp_clamp_h (10 B) + literals (8 B) = 32 B
 *   - Slice B: 0x00c2ff40..0x00c2ffab (108 B) -> tramp_roi (52 B) + tramp_track_wh (24 B) + .Lshared_pop (2 B)
 *                                              + tramp_subj_wh (18 B) + ch_body (12 B) = 108 B
 *   - Slice C: 0x00c2fe20..0x00c2fe2f (16 B) -> tramp_clamp_w (16 B)
 *   - Slice D: 0x00c2fd98..0x00c2fd9f (8 B)  -> ch_mid (6 B)
 *   - Slice E: 0x00c2fdf8..0x00c2fdff (8 B)  -> cw_tail + cw_pop (8 B)
 *
 * Safety Invariants:
 *   - 0 bytes touched in 0x0165cf50!
 *   - 0 non-stack Thumb-2 ldrd/strd (only stock stack-relative `ldrd r2, r5, [sp, #0x30]`!).
 *   - All Strongly-Ordered BOOT RAM (0x00115840) loads are naturally aligned 32-bit ldr / 16-bit ldrh!
 */
.syntax unified
.thumb

/* ---------------- Slice A: 0x00c2f3e0..0x00c2f3ff (32 B exact) ---------------- */
.section .text.slice_a, "ax", %progbits
.balign 4
.global afbx_chk
.thumb_func
/* Preserves r0, r1, r3-r11; returns r2 = 0x00115840 (W23_AF_BOX_REG) and Z=1 if magic=='AFBX'. */
afbx_chk:
    push    {r3, r4}
    ldr     r2, .Lreg_va
    ldr     r4, [r2, #0]        /* aligned 32-bit load on BOOT RAM 0x00115840 */
    ldr     r3, .Lmagic
    cmp     r4, r3
    pop     {r3, r4}
    bx      lr

.global tramp_clamp_h
.thumb_func
/* Hook 2b @ 0x009a7330 (replaces `strh.w r0, [sb, #0xa]`, keeping 0x009a732e `ldrh r1,[r1,#0x32]` untouched!) */
tramp_clamp_h:
    strh.w  r0, [sb, #0xa]      /* stock 0x009a7330 (4 B) */
    push    {r2, lr}            /* 2 B */
    b.w     ch_mid              /* 4 B -> ends at +0x18 (4-byte aligned!) */
.balign 4
.Lreg_va:
    .word   0x00115840          /* W23_AF_BOX_REG */
.Lmagic:
    .word   0x58424641          /* 'AFBX' */

/* ---------------- Slice B: 0x00c2ff40..0x00c2ffab (108 B max) ---------------- */
.section .text.slice_b, "ax", %progbits
.balign 2
.global tramp_roi
.thumb_func
/* Hook 1 @ 0x003a26f6 (replaces `ldrb.w r0, [r6, #0x7e]`): updates all 6 ROI planes + Plane 6 copy.
 * P0 real-silicon crash fix (Wave 51A): compute &plane[0] strictly from sp (`sp_caller + 0x9c`) and
 * preserve caller r5 untouched! On live Spot/Tracking Path A (0x003a22c4: `ldrsh.w r5, [fp, #0x12]`),
 * incoming r5 is a small 16-bit pixel integer (~16..48), NOT a pointer; dereferencing r5 caused an
 * instant ARMv7-R Data Abort. `sp` is invariant across all 6 paths into 0x003a26f6 (`sl = sp + 0x18`,
 * `sb = sl + 0x84 = sp + 0x9c = &plane[0]`). Net size = 52 B exact (0 B growth inside Slice B!). */
tramp_roi:
    push    {r1, r2, r3, r5, lr} /* sp_caller = sp + 0x14 (5 regs = 20 B) */
    bl      afbx_chk
    bne     .Lroi_done
    add     r5, sp, #0xb0       /* 2 B Thumb-1: sp + 0x14 + 0x9c = sp_caller + 0x9c = &plane[0] */
    ldrh    r1, [r2, #4]        /* box_w */
    ldrh    r3, [r2, #6]        /* box_h */
    str     r1, [r5, #0]        /* Plane 0 primary W */
    str     r3, [r5, #4]        /* Plane 0 primary H */
    str     r1, [r5, #0x10]     /* Plane 0 copy W */
    str     r3, [r5, #0x14]     /* Plane 0 copy H */
    add     r0, sp, #0x1f0      /* 2 B Thumb-1: sp + 0x14 + 0x1dc = &plane[5] (&plane[0] + 0x140) */
    str     r1, [r0, #0x40]     /* Plane 6 copy W (sp_caller + 0x21c) */
    str     r3, [r0, #0x44]     /* Plane 6 copy H (sp_caller + 0x220) */
    ldrh    r1, [r2, #8]        /* sat_w */
    ldrh    r3, [r2, #10]       /* sat_h */
.Lroi_lp:
    str     r1, [r0, #0]
    str     r3, [r0, #4]
    str     r1, [r0, #0x10]
    str     r3, [r0, #0x14]
    subs    r0, #0x40
    cmp     r0, r5
    bne     .Lroi_lp
.Lroi_done:
    ldrb.w  r0, [r6, #0x7e]     /* stock 0x003a26f6 */
    pop     {r1, r2, r3, r5, pc} /* 16-bit Thumb pop+return; restores caller r5 untouched! */

.global tramp_track_wh
.thumb_func
/* Hook 4 @ 0x009fad92 (replaces `ldrh r1, [r1]; strh r1, [r0]`): overrides *out_w, *out_h for Spot (r4==3) */
tramp_track_wh:
    ldrh    r1, [r1]            /* stock 0x009fad92 */
    strh    r1, [r0]            /* stock 0x009fad94 */
    push    {r2, lr}
    cmp     r4, #3              /* Spot AF mode only! */
    bne     .Lshared_pop
    bl      afbx_chk
    itttt   eq
    ldrheq  r1, [r2, #4]        /* box_w */
    strheq  r1, [r5]            /* *out_w = box_w */
    ldrheq  r1, [r2, #6]        /* box_h */
    strheq  r1, [r0]            /* *out_h = box_h */
.global shared_pop_r2_pc
.Lshared_pop:
shared_pop_r2_pc:
    pop     {r2, pc}

.global tramp_subj_wh
.thumb_func
/* Hook 3 @ 0x009a2b1a (replaces `ldrd r2, r5, [sp, #0x30]`): overrides r4=box_w, r0=box_h */
tramp_subj_wh:
    ldrd    r2, r5, [sp, #0x30] /* stack-relative ldrd (100% legal, exact stock 0x009a2b1a!) */
    push    {r2, lr}
    bl      afbx_chk
    itt     eq
    ldrheq  r4, [r2, #4]        /* box_w */
    ldrheq  r0, [r2, #6]        /* box_h */
    pop     {r2, pc}

.global ch_body
.thumb_func
/* Body of Hook 2b (tramp_clamp_h): Z flag from afbx_chk preserved across 16-bit b! */
ch_body:
    bne     .Lshared_pop
    ldrh    r2, [r2, #6]        /* box_h */
    cmp     r2, r1
    it      hi
    movhi   r1, r2
    pop     {r2, pc}

/* ---------------- Slice C: 0x00c2fe20..0x00c2fe2f (16 B exact) ---------------- */
.section .text.slice_c, "ax", %progbits
.balign 2
.global tramp_clamp_w
.thumb_func
/* Hook 2a @ 0x009a72ee (replaces `ldrh r3, [r1, #0x30]; mov r4, r0`): r3 = max(stock L_W, box_w) */
tramp_clamp_w:
    ldrh    r3, [r1, #0x30]     /* stock 0x009a72ee */
    mov     r4, r0              /* stock 0x009a72f0 */
    push    {r2, lr}
    bl      afbx_chk
    .inst.n 0xd1e8              /* bne.n cw_pop (0x00c2fe2a + 4 - 48 = 0x00c2fdfe) */
    ldrh    r2, [r2, #4]        /* box_w */
    .inst.n 0xe7e3              /* b.n   cw_tail (0x00c2fe2e + 4 - 58 = 0x00c2fdf8) */

/* ---------------- Slice D: 0x00c2fd98..0x00c2fd9f (8 B exact) ---------------- */
.section .text.slice_d, "ax", %progbits
.balign 2
.global ch_mid
.thumb_func
ch_mid:
    bl      afbx_chk
    b.w     ch_body             /* 4 B -> 8/8 B exact; preserves Z flag into Slice B! */

/* ---------------- Slice E: 0x00c2fdf8..0x00c2fdff (8 B exact) ---------------- */
.section .text.slice_e, "ax", %progbits
.balign 2
.global cw_tail
.thumb_func
cw_tail:
    cmp     r2, r3
    it      hi
    movhi   r3, r2
.global cw_pop
cw_pop:
    pop     {r2, pc}
