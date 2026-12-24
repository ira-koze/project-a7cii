/*
 * sq240p_file_tramps.S — Register-safe PIC AArch64 trampolines for Wave 32 sq240p_file_c2_v1
 * Target: libmpr.so RX cave 0x2e4700..0x2e4ab0 (0 B .data/.bss, 0 ADRP/ADR, 0 LSE, 0 FP/SIMD, stock elst!)
 *
 * Hooks ONLY 4 stock sites in libmpr.so (0x11e3b4 left 100% stock so [x1+#0x28] carries native sq_capture_fps!):
 *   - 0x0d2cbc: SetEncOpenParam  (main stream width/height for Normal 200p/239.76p & S&Q 8x/10x)
 *   - 0x0d2f9c: SetEncOpenParam2 (sub/proxy stream: always 100% stock!)
 *   - 0x21f2f8: MP4TrackMerge    (track width/height for Normal 200p/239.76p & S&Q 8x/10x)
 *   - 0x21f328: MP4TrackMerge    (Normal Movie fr 8->10 [200p] & 9->11 [239.76p]; S&Q playback rec_fps untouched!)
 */

.section .text.sq24_tramp_enc1, "ax", @progbits
.global sq24_tramp_enc1
.type sq24_tramp_enc1, %function
sq24_tramp_enc1:
    stp  x29, x30, [sp, #-16]!
    mov  w3, #0x770
    mov  w4, #0                /* is_sub = 0 (MAIN stream) */
    bl   sq24_tramp_enc_common
    ldp  x29, x30, [sp], #16
    b    libmpr_ret_enc1

.section .text.sq24_tramp_enc2, "ax", @progbits
.global sq24_tramp_enc2
.type sq24_tramp_enc2, %function
sq24_tramp_enc2:
    stp  x29, x30, [sp, #-16]!
    mov  w3, #0x78c
    mov  w4, #1                /* is_sub = 1 (SUB/PROXY stream: always stock!) */
    bl   sq24_tramp_enc_common
    ldp  x29, x30, [sp], #16
    b    libmpr_ret_enc2

sq24_tramp_enc_common:
    mov  x0, x19
    mov  x1, x20
    mov  w2, w25
    mov  w5, w22               /* sq_mode = [x20,#0x764] */
    b    sq24_apply_enc_open_param

.section .text.sq24_tramp_track, "ax", @progbits
.global sq24_tramp_track
.type sq24_tramp_track, %function
sq24_tramp_track:
    stp  x29, x30, [sp, #-96]!
    stp  x0,  x1,  [sp, #16]
    stp  x2,  x3,  [sp, #32]
    stp  x4,  x5,  [sp, #48]
    stp  x6,  x7,  [sp, #64]
    str  x8,       [sp, #80]
    ldr  w0, [x1, #0x0c]       /* case_id (0..14) */
    ldr  w2, [x1, #0x14]       /* br_enum (protects 1080p proxies!) */
    ldr  w3, [x1, #0x28]       /* stock sq_capture_fps from untouched 0x11e3b4 ([x21,#0x138]) */
    ldr  w1, [x1, #0x18]       /* DefStruct::FrameRate (0..11) — load LAST so x1 stays valid! */
    bl   sq24_resolve_track_packed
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

.section .text.sq24_tramp_fps, "ax", @progbits
.global sq24_tramp_fps
.type sq24_tramp_fps, %function
sq24_tramp_fps:
    stp  x29, x30, [sp, #-64]!
    stp  x0,  x1,  [sp, #16]
    stp  x2,  x4,  [sp, #32]
    stp  x5,  x6,  [sp, #48]
    ldr  w0, [x1, #0x0c]       /* case_id */
    ldr  w2, [x1, #0x14]       /* br_enum */
    ldr  w3, [x1, #0x28]       /* stock sq_capture_fps */
    ldr  w1, [x1, #0x18]       /* DefStruct::FrameRate (0..11) */
    bl   sq24_resolve_track_fr
    mov  w3, w0
    ldp  x5,  x6,  [sp, #48]
    ldp  x2,  x4,  [sp, #32]
    ldp  x0,  x1,  [sp, #16]
    ldp  x29, x30, [sp], #64
    b    libmpr_ret_fps
