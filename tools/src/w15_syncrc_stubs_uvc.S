/*
 * w15_syncrc_stubs_uvc.S — Wave 24 ARMv7-R Thumb-2 SyncRCCalc stubs with 12-Byte USB-C Webcam Guard
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, cpapp-b.bin)
 * Guard : Checks live cpapp-b.bin UVC Streaming active flag `*(u32 *)(0x0165a894)`
 *         (written by PID 0x414f @ 0x00358a20 into [0x0165a720 + 0x174]).
 *         Exact 12-byte Thumb-2 sequence:
 *           movw r1, #0xa894   (4 B)
 *           movt r1, #0x0165   (4 B)
 *           ldr  r0, [r1]      (2 B)
 *           cbnz r0, .L_stock  (2 B)
 *         Forces 100% stock 16:9 (3840x2160, 16:9 aspect) whenever USB-C UVC Streaming is active,
 *         fixing BOTH PAL Open Gate (`W15_TARGET_FR=2` colliding with UVC 30p `Fr=2`) AND
 *         FF 60p Mode C (`Fr<=1` colliding with UVC 60p `Fr=0`)!
 */
    .syntax unified
    .thumb
    .cpu cortex-r5

#ifndef W15_TARGET_FR
#define W15_TARGET_FR 2
#endif

.section .text.rc4k_w15, "ax", %progbits
.global rc4k_w15
.thumb_func
rc4k_w15:
    /* === EXACT 12-BYTE USB-C WEBCAM (UVC) GUARD (PID 0x414f -> 0x0165a894) === */
    movw    r1, #0xa894         /* 4 B: f24a 0194 */
    movt    r1, #0x0165         /* 4 B: f2c0 1165 */
    ldr     r0, [r1]            /* 2 B: 6808      */
    cbnz    r0, .L_stock        /* 2 B: b9xx      -> force stock 3840x2160 during UVC! */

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
    /* === EXACT 12-BYTE USB-C WEBCAM (UVC) GUARD (PID 0x414f -> 0x0165a894) === */
    movw    r1, #0xa894         /* 4 B: f24a 0194 */
    movt    r1, #0x0165         /* 4 B: f2c0 1165 */
    ldr     r0, [r1]            /* 2 B: 6808      */
    cbnz    r0, .La_done        /* 2 B: b9xx      -> keep stock 16:9 aspect during UVC! */

    ldr.w   r0, [fp, #0x88]     /* Fr: 0=50p/60p progressive, 1=50i/60i, 2=25p/30p, 3=24p */
    cmp     r0, #1
    bls     .La_highfps
    cmp     r0, #W15_TARGET_FR
    bne     .La_done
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

.La_done:
    add     r0, sp, #0x138
    add     r1, sp, #0x98
    mov     r2, sl
    b.w     cp_ret_aspect

.La_highfps:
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
    b       .La_done
