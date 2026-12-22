/*
 * og_multi_trampolines_w15.S — Register-safe PIC AArch64 trampolines for Wave 15 Unified og_multi + High-FPS
 * Target: libmpr.so RX cave 0x2e4700..0x2e4ab0 (944 B budget, 0 B .data/.bss)
 *
 * Reads live 64-bit pair (mode_reg @ 0x459f00, ff60p_reg @ 0x459f04) with ONE ldr x7/x5 via adrp -> 0x459f00!
 * ZERO runtime code patching; 0 ADRP/ADR inside C resolver; 100% compatible with Wave 14 mode switching!
 *
 * Build macro:
 *   OG_BUILD_FAMILY: 0 = NTSC (23.98p fr=0, 59.94p fr=7), 1 = PAL (25p fr=2, 50p fr=6)
 */
#ifndef OG_BUILD_FAMILY
#define OG_BUILD_FAMILY 0
#endif

.section .text.og_tramp_enc1, "ax", @progbits
.global og_tramp_enc1
.type og_tramp_enc1, %function
og_tramp_enc1:
    stp  x29, x30, [sp, #-16]!
    mov  w3, #0x770
    mov  w4, #0                /* is_sub = 0 (MAIN stream) */
    bl   og_tramp_enc_common
    ldp  x29, x30, [sp], #16
    b    libmpr_ret_enc1

.section .text.og_tramp_enc2, "ax", @progbits
.global og_tramp_enc2
.type og_tramp_enc2, %function
og_tramp_enc2:
    stp  x29, x30, [sp, #-16]!
    mov  w3, #0x78c
    mov  w4, #1                /* is_sub = 1 (SUB/PROXY stream: always stock!) */
    bl   og_tramp_enc_common
    ldp  x29, x30, [sp], #16
    b    libmpr_ret_enc2

og_tramp_enc_common:
    mov  x0, x19
    mov  x1, x20
    mov  w2, w25
    mov  w5, w22               /* sq_mode = [x20,#0x764] */
    mov  w6, #OG_BUILD_FAMILY
    adrp x9, libmpr_og_mode_reg
    ldr  x7, [x9, #:lo12:libmpr_og_mode_reg] /* lo32=mode_reg(0x459f00), hi32=ff60p_reg(0x459f04) */
    b    og_apply_enc_open_param_w15

.section .text.og_tramp_track, "ax", @progbits
.global og_tramp_track
.type og_tramp_track, %function
og_tramp_track:
    stp  x29, x30, [sp, #-96]!
    stp  x0,  x1,  [sp, #16]
    stp  x2,  x3,  [sp, #32]
    stp  x4,  x5,  [sp, #48]
    stp  x6,  x7,  [sp, #64]
    str  x8,       [sp, #80]
    ldr  w0, [x1, #0x0c]       /* case_id (0..14) */
    ldr  w2, [x1, #0x14]       /* br_enum (0x2d5ca8 table) */
    ldr  w3, [x1, #0x28]       /* sq_mode (patched @ 0x11e3b4 from [x21,#0x134]) */
    ldr  w1, [x1, #0x18]       /* DefStruct::FrameRate (0..11) — MUST load LAST so x1 stays valid! */
    mov  w4, #OG_BUILD_FAMILY
    adrp x9, libmpr_og_mode_reg
    ldr  x5, [x9, #:lo12:libmpr_og_mode_reg] /* lo32=mode_reg, hi32=ff60p_reg */
    bl   og_resolve_track_packed_w15
    mov  w9, w0
    ldr  x8,       [sp, #80]
    ldp  x6,  x7,  [sp, #64]
    ldp  x4,  x5,  [sp, #48]
    ldp  x2,  x3,  [sp, #32]
    ldp  x0,  x1,  [sp, #16]
    ldp  x29, x30, [sp], #96
    cbz  w9, 1f
    uxth w7, w9
    lsr  w6, w9, #16
1:
    strh w7, [x0, #0x42]
    b    libmpr_ret_track

.section .text.og_tramp_elst, "ax", @progbits
.global og_tramp_elst
.type og_tramp_elst, %function
og_tramp_elst:
    csel w0, w1, w0, ls        /* execute stock instruction FIRST while NZCV flags are live! */
    stp  x29, x30, [sp, #-64]!
    stp  x1,  x2,  [sp, #16]
    stp  x3,  x4,  [sp, #32]
    str  x5,       [sp, #48]
    ldr  w1, [x29, #0xba4]     /* comb index stored at 0x11e3b8 */
    ldr  w2, [x29, #0xbb0]     /* FrameRate stored at 0x11e3f8 */
    ldr  w3, [x21, #0x134]     /* sq_mode */
    mov  w4, #OG_BUILD_FAMILY
    adrp x9, libmpr_og_mode_reg
    ldr  w5, [x9, #:lo12:libmpr_og_mode_reg]
    bl   og_resolve_elst_w15
    ldr  x5,       [sp, #48]
    ldp  x3,  x4,  [sp, #32]
    ldp  x1,  x2,  [sp, #16]
    ldp  x29, x30, [sp], #64
    b    libmpr_ret_elst

.section .text.og_tramp_stsd_w, "ax", @progbits
.global og_tramp_stsd_w
.type og_tramp_stsd_w, %function
og_tramp_stsd_w:
    mov  w1, #0x1e00
    cmp  w0, w1
    b.eq libmpr_stsd_accept
    mov  w1, #0x1b00
    cmp  w0, w1
    b.eq libmpr_stsd_accept
    mov  w1, #0x1680
    cmp  w0, w1
    b.eq libmpr_stsd_accept
    b    libmpr_stsd_reject

.section .text.og_tramp_prof_w, "ax", @progbits
.global og_tramp_prof_w
.type og_tramp_prof_w, %function
og_tramp_prof_w:
    mov  w0, #0x1e00
    cmp  w1, w0
    b.eq libmpr_prof_accept
    mov  w0, #0x1b00
    cmp  w1, w0
    b.eq libmpr_prof_accept
    mov  w0, #0x1680
    cmp  w1, w0
    b.eq libmpr_prof_accept
    b    libmpr_prof_reject
