/*
 * scope120p_file_tramps.S — Register-safe PIC AArch64 trampolines for Wave 22 2.40:1 CinemaScope @ 119.88p / 100p
 * Target: libmpr.so RX cave 0x2e4700..0x2e4ab0 (0 B .data/.bss, 0 ADRP/ADR, stock elst!)
 */

.section .text.s120_tramp_enc1, "ax", @progbits
.global s120_tramp_enc1
.type s120_tramp_enc1, %function
s120_tramp_enc1:
    stp  x29, x30, [sp, #-16]!
    mov  w3, #0x770
    mov  w4, #0                /* is_sub = 0 (MAIN stream) */
    bl   s120_tramp_enc_common
    ldp  x29, x30, [sp], #16
    b    libmpr_ret_enc1

.section .text.s120_tramp_enc2, "ax", @progbits
.global s120_tramp_enc2
.type s120_tramp_enc2, %function
s120_tramp_enc2:
    stp  x29, x30, [sp, #-16]!
    mov  w3, #0x78c
    mov  w4, #1                /* is_sub = 1 (SUB/PROXY stream: always stock!) */
    bl   s120_tramp_enc_common
    ldp  x29, x30, [sp], #16
    b    libmpr_ret_enc2

s120_tramp_enc_common:
    mov  x0, x19
    mov  x1, x20
    mov  w2, w25
    mov  w5, w22               /* sq_mode = [x20,#0x764] */
    b    s120_apply_enc_open_param

.section .text.s120_tramp_track, "ax", @progbits
.global s120_tramp_track
.type s120_tramp_track, %function
s120_tramp_track:
    stp  x29, x30, [sp, #-96]!
    stp  x0,  x1,  [sp, #16]
    stp  x2,  x3,  [sp, #32]
    stp  x4,  x5,  [sp, #48]
    stp  x6,  x7,  [sp, #64]
    str  x8,       [sp, #80]
    ldr  w0, [x1, #0x0c]       /* case_id (0..14) */
    ldr  w2, [x1, #0x14]       /* br_enum (0x2d5ca8 table; protects 1080p proxies!) */
    ldr  w3, [x1, #0x28]       /* sq_mode (patched @ 0x11e3b4 from [x21,#0x134]) */
    ldr  w1, [x1, #0x18]       /* DefStruct::FrameRate (0..11) — load LAST so x1 stays valid! */
    bl   s120_resolve_track_packed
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
