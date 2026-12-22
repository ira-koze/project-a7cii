/*
 * og_57_69_trampolines_v2.S — Register-safe, 0-ADRP AArch64 trampolines for Wave 3 Auto-Safe 5.7K & 6.9K
 * Target: libmpr.so RX cave 0x2e4700..0x2e4ab0 (944 B budget, 0 B .data/.bss)
 *
 * Build macros:
 *   OG_BUILD_FAMILY: 0 = NTSC (fr=0, 23.98p), 1 = PAL (fr=2, 25p)
 *   OG_BUILD_MODE:   0 = 5.7K (5760x3840 + 1920x1280), 1 = 6.9K (6912x2880 + stock 1080p)
 */

#ifndef OG_BUILD_FAMILY
#define OG_BUILD_FAMILY 0
#endif
#ifndef OG_BUILD_MODE
#define OG_BUILD_MODE 0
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
    mov w7, #OG_BUILD_MODE
    bl  og_apply_enc_open_param_v2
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
    mov w7, #OG_BUILD_MODE
    bl  og_apply_enc_open_param_v2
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
    mov w5, #OG_BUILD_MODE
    bl  og_resolve_track_packed_v2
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

.section .text.og_tramp_elst, "ax", @progbits
.global og_tramp_elst
.type og_tramp_elst, %function
og_tramp_elst:
    csel w0, w1, w0, ls      /* execute stock instruction FIRST while NZCV flags are live! */
    stp x29, x30, [sp, #-48]!
    stp x1,  x2,  [sp, #16]
    stp x3,  x4,  [sp, #32]
    ldr w1, [x29, #0xba4]    /* comb index stored at 0x11e3b8 */
    ldr w2, [x29, #0xbb0]    /* FrameRate stored at 0x11e3f8 */
    ldr w3, [x21, #0x134]    /* sq_mode = [x27,#0x574] (0=Movie, 1=S&Q, 2=Time-Lapse) */
    mov w4, #OG_BUILD_FAMILY
    bl  og_resolve_elst_v2
    ldp x3,  x4,  [sp, #32]
    ldp x1,  x2,  [sp, #16]
    ldp x29, x30, [sp], #48
    b   libmpr_ret_elst
