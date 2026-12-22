/*
 * og_libmpr_trampolines_v3.S — Register-safe, 0-ADRP AArch64 trampolines for Dual-Res 4K+1080p Open Gate (v3)
 * Target: libmpr.so RX cave 0x2e4700..0x2e4ab0 (944 B budget, 0 B .data/.bss)
 */

#ifndef OG_BUILD_FAMILY
#define OG_BUILD_FAMILY 0
#endif

.section .text.og_tramp_enc1, "ax", @progbits
.global og_tramp_enc1
.type og_tramp_enc1, %function
og_tramp_enc1:
    stp x29, x30, [sp, #-16]!
    mov x0, x19
    mov x1, x20
    mov w2, w25
    mov w3, #0x770
    mov w4, #0               /* is_sub = 0 (MAIN stream) */
    mov w5, w22              /* sq_mode = [x20,#0x764] (0=Movie, 1=S&Q, 2=Time-Lapse) */
    mov w6, #OG_BUILD_FAMILY
    bl  og_apply_enc_open_param_v3
    ldp x29, x30, [sp], #16
    b   libmpr_ret_enc1

.section .text.og_tramp_enc2, "ax", @progbits
.global og_tramp_enc2
.type og_tramp_enc2, %function
og_tramp_enc2:
    stp x29, x30, [sp, #-16]!
    mov x0, x19
    mov x1, x20
    mov w2, w25
    mov w3, #0x78c
    mov w4, #1               /* is_sub = 1 (SUB/PROXY stream: always stock!) */
    mov w5, w22              /* sq_mode */
    mov w6, #OG_BUILD_FAMILY
    bl  og_apply_enc_open_param_v3
    ldp x29, x30, [sp], #16
    b   libmpr_ret_enc2

.section .text.og_tramp_track, "ax", @progbits
.global og_tramp_track
.type og_tramp_track, %function
og_tramp_track:
    stp x29, x30, [sp, #-96]!
    stp x0,  x1,  [sp, #16]
    stp x2,  x3,  [sp, #32]
    stp x4,  x5,  [sp, #48]
    stp x6,  x7,  [sp, #64]
    str x8,       [sp, #80]
    ldr w0, [x1, #0x0c]      /* case_id (0..14) */
    ldr w2, [x1, #0x14]      /* br_enum (0x2d5ca8 table) */
    ldr w3, [x1, #0x28]      /* sq_mode (patched @ 0x11e3b4 from [x21,#0x134]) */
    ldr w1, [x1, #0x18]      /* DefStruct::FrameRate (0..11) — MUST load LAST so x1 stays valid! */
    mov w4, #OG_BUILD_FAMILY
    bl  og_resolve_track_packed_v3
    mov w9, w0
    ldr x8,       [sp, #80]
    ldp x6,  x7,  [sp, #64]
    ldp x4,  x5,  [sp, #48]
    ldp x2,  x3,  [sp, #32]
    ldp x0,  x1,  [sp, #16]
    ldp x29, x30, [sp], #96
    cbz w9, 1f
    uxth w7, w9
    lsr  w6, w9, #16
1:
    strh w7, [x0, #0x42]
    b   libmpr_ret_track
