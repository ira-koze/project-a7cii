/*
 * w15_syncrc_stubs.S — ARMv7-R Thumb-2 SyncRCCalc stubs (Wave 15.1 Fix)
 *   1. Standalone Mode A (highfps_scope_cp_c2_v1): 4K 50p/60p -> 3840x1600, centered 12:5 crop
 *   2. Wave 15.1 Unified og_multi (og_multi_cp_w15_c2_v1 NTSC / PAL):
 *      - All 6 Wave 14 24p/25p modes via 0x00115780 (OG_MODE_REG)
 *      - Fr<=1 (Fr==0 50p/60p progressive, Fr==1 50i/60i) stays stock 3840x2160 (matching stock 2160 av-cam.bin 60p/50p!) unless
 *        W15_FF60P_REG @ 0x00117000 explicitly selects 0x46460002 (3:2 3840x2560) or 0x46460003 (2.4:1 3840x1600)!
 *      - Frees 0x00c2f5c0..0x00c2fc40 (1664 B) RX cave in BOTH NTSC & PAL!
 */
    .syntax unified
    .thumb
    .cpu cortex-r5

#ifndef W15_TARGET_FR
#define W15_TARGET_FR 3
#endif

#ifdef BUILD_STANDALONE_MODE_A

.section .text.rc4k_mode_a, "ax", %progbits
.global rc4k_mode_a
.thumb_func
rc4k_mode_a:
    ldr.w   r0, [r6, #0x88]     /* Fr: 0=50p/60p progressive, 1=50i/60i */
    cmp     r0, #1              /* 50p / 60p ONLY (Fr <= 1) */
    bhi     1f
    ldr.w   r1, [r8, #0x0c]
    ldr.w   r0, [r1, #0xb98]
    and     r0, r0, #7
    cmp     r0, #2              /* S&Q */
    beq     1f
    cmp     r0, #4              /* Time-Lapse */
    beq     1f
    cmp     r0, #6              /* S&Q variant */
    beq     1f
    movw    r0, #3840
    movt    r0, #1600
    b.w     cp_ret_rc4k
1:
    movw    r0, #3840
    movt    r0, #2160
    b.w     cp_ret_rc4k

.section .text.aspect_mode_a, "ax", %progbits
.global aspect_mode_a
.thumb_func
aspect_mode_a:
    ldr.w   r0, [fp, #0x88]     /* Fr: 0=50p/60p progressive, 1=50i/60i */
    cmp     r0, #1
    bhi     9f
    ldr.w   r0, [fp, #0x94]     /* size_enum == 3 (4K) */
    cmp     r0, #3
    bne     9f
    ldr.w   r0, [fp, #0x9c]     /* aspect_enum == 0 (16:9 Movie) */
    cmp     r0, #0
    bne     9f
    ldr     r1, [sp, #0x1c]
    ldr     r1, [r1, #0x0c]
    ldr.w   r0, [r1, #0xb98]
    and     r0, r0, #7
    cmp     r0, #2
    beq     9f
    cmp     r0, #4
    beq     9f
    cmp     r0, #6
    beq     9f
    ldrh.w  r0, [sp, #0xc8]
    cmp     r0, #16
    bne     2f
    movs    r1, #12
    movs    r0, #5
    strh.w  r1, [sp, #0xc8]
    strh.w  r0, [sp, #0xca]
    b       9f
2:
    ldrh.w  r0, [sp, #0xca]
    movs    r1, #20
    muls    r0, r1, r0
    adds    r0, #13
    movs    r1, #27
    udiv    r0, r0, r1
    strh.w  r0, [sp, #0xca]
9:
    add     r0, sp, #0x138
    add     r1, sp, #0x98
    mov     r2, sl
    b.w     cp_ret_aspect

#else /* BUILD_OG_MULTI_W15 */

.section .text.rc4k_w15, "ax", %progbits
.global rc4k_w15
.thumb_func
rc4k_w15:
    ldr.w   r1, [r8, #0x0c]
    ldr.w   r0, [r1, #0xb98]
    and     r0, r0, #7
    cmp     r0, #2
    beq     .L_stock
    cmp     r0, #4
    beq     .L_stock
    cmp     r0, #6
    beq     .L_stock

    ldr.w   r0, [r6, #0x88]     /* Fr: 0=50p/60p progressive, 1=50i/60i, 2=25p/30p, 3=24p */
    cmp     r0, #1
    bls     .L_fr_highfps
    cmp     r0, #W15_TARGET_FR
    bne     .L_stock

    /* Wave 14 24p/25p 6-mode decode @ 0x00115780 */
    movw    r1, #0x5780
    movt    r1, #0x0011
    ldr     r0, [r1]
    cmp     r0, #0
    beq     .L_m4k_32
    movw    r1, #0x0001
    movt    r1, #0x4f47
    subs    r0, r0, r1
    beq     .L_m4k_32           /* 0x4f470001: 4K 3:2 */
    cmp     r0, #1
    beq     .L_m57k_32          /* 0x4f470002: 5.7K 3:2 */
    cmp     r0, #2
    beq     .L_m69k_241         /* 0x4f470003: 6.9K 2.4:1 */
    cmp     r0, #3
    beq     .L_m57k_241         /* 0x4f470004: 5.7K 2.4:1 */
    cmp     r0, #4
    beq     .L_m4k_241          /* 0x4f470005: 4K 2.4:1 */
    b       .L_stock

.L_fr_highfps:
    /* Wave 15.1 Fix (#308): keep 50p/60p stock 3840x2160 unless W15_FF60P_REG explicitly selects 3:2 or 2.4:1! */
    movw    r1, #0x7000
    movt    r1, #0x0011
    ldr     r0, [r1]
    movw    r1, #0x0002
    movt    r1, #0x4646
    subs    r0, r0, r1
    beq     .L_m4k_32           /* 0x46460002: Mode C 3:2 OG -> 3840x2560 */
    cmp     r0, #1
    beq     .L_m4k_241          /* 0x46460003: Mode C 2.4:1 -> 3840x1600 */
.L_stock:
    movw    r0, #3840
    movt    r0, #2160
    b.w     cp_ret_rc4k
.L_m4k_32:
    movw    r0, #3840
    movt    r0, #2560
    b.w     cp_ret_rc4k
.L_m57k_32:
    movw    r0, #5760
    movt    r0, #3840
    b.w     cp_ret_rc4k
.L_m69k_241:
    movw    r0, #6912
    movt    r0, #2880
    b.w     cp_ret_rc4k
.L_m57k_241:
    movw    r0, #5760
    movt    r0, #2400
    b.w     cp_ret_rc4k
.L_m4k_241:
    movw    r0, #3840
    movt    r0, #1600
    b.w     cp_ret_rc4k

.section .text.aspect_w15, "ax", %progbits
.global aspect_w15
.thumb_func
aspect_w15:
    ldr.w   r0, [fp, #0x94]     /* size_enum == 3 (4K) */
    cmp     r0, #3
    bne     .La_done
    ldr.w   r0, [fp, #0x9c]     /* aspect_enum == 0 (16:9 Movie) */
    cmp     r0, #0
    bne     .La_done
    ldr     r1, [sp, #0x1c]
    ldr     r1, [r1, #0x0c]
    ldr.w   r0, [r1, #0xb98]
    ands    r0, r0, #7
    beq     .La_not_sq
    lsls    r0, r0, #31
    bpl     .La_done
.La_not_sq:
    ldr.w   r0, [fp, #0x88]     /* Fr: 0=50p/60p progressive, 1=50i/60i, 2=25p/30p, 3=24p */
    cmp     r0, #1
    bls     .La_highfps
    cmp     r0, #W15_TARGET_FR
    bne     .La_done
    /* Wave 14 24p/25p: Modes 3..5 (0x4f470003..0x4f470005) */
    movw    r1, #0x5780
    movt    r1, #0x0011
    ldr     r0, [r1]
    movw    r1, #0x0003
    movt    r1, #0x4f47
    subs    r0, r0, r1
    cmp     r0, #2
    bhi     .La_done
    ldrb.w  r1, [fp, #4]        /* is_apsc */
    cbnz    r1, .La_sq241
    /* FF 3:2 0x0880 (27/32 DrvParam): (128, 45) or H = (H*5+4)>>3 */
    ldrh.w  r0, [sp, #0xc8]
    cmp     r0, #16
    bne     .La_ff_act
    movs    r1, #128
    movs    r0, #45
    b       .La_store_wh
.La_ff_act:
    ldrh.w  r0, [sp, #0xca]
    add.w   r0, r0, r0, lsl #2
    adds    r0, #4
    lsrs    r0, r0, #3
    b       .La_store_h

.La_highfps:
    /* Wave 20 Gate 2F v2:
     *   - 0x00000000 / 0x46460000 (Off) / 0x46460001 (16:9) -> stock (16,9)
     *   - 0x46460002 (P1A 3:2 OG: 3328x2218 squeezed 32/27 into 4336x2438 CamDev) -> keep (16,9), NO pillarbox crop!
     *   - 0x46460003 (P2A 2.40:1: 3328x1872 16:9 CamDev cropped by SyncRCCalc) -> (12,5) or Active H*20/27!
     */
    movw    r1, #0x7000
    movt    r1, #0x0011
    ldr     r0, [r1]
    movw    r1, #0x0003
    movt    r1, #0x4646
    cmp     r0, r1
    bne     .La_done

.La_sq241:
    ldrh.w  r0, [sp, #0xc8]
    cmp     r0, #16
    mov.w   r1, #20
    bne     .La_div27
    movs    r1, #12
    movs    r0, #5
    b       .La_store_wh

.La_div27:
    ldrh.w  r0, [sp, #0xca]
    muls    r0, r1, r0
    adds    r0, #13
    movs    r1, #27
    udiv    r0, r0, r1
    b       .La_store_h

.La_store_wh:
    strh.w  r1, [sp, #0xc8]
.La_store_h:
    strh.w  r0, [sp, #0xca]
.La_done:
    add     r0, sp, #0x138
    add     r1, sp, #0x98
    mov     r2, sl
    b.w     cp_ret_aspect

#endif
