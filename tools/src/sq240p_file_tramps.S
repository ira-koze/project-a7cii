/*
 * sq240p_file_tramps.S — Register-safe PIC AArch64 trampolines for Wave 32/54.4 sq240p_file_c2_v1
 * Target: libmpr.so RX cave 0x2e4700..0x2e4ab0 (0 B .data/.bss, 0 LSE, 0 FP/SIMD, stock elst!)
 *
 * Wave 54.4 Live Toggle Gate:
 *   Reads intra-ELF RW .bss flag `libmpr_sq24_reg` (libmpr_base + 0x459f08) via ASLR-safe ADRP+LDR.
 *   - Default 0 (or 0x46460000 Off): 100% stock 1920x1080 120p/100p (Normal + S&Q)!
 *   - 0x53513234 ('SQ24' On):        239.76p NTSC (1280x544) / 200p PAL (1280x720) Normal + S&Q 120/100fps;
 *                                    S&Q 1..60fps stays 100% stock 1920x1080 (0 stock rows touched)!
 *
 * Hooks ONLY 5 stock sites in libmpr.so (0x11e3b4 left 100% stock so [x1+#0x28] carries native sq_capture_fps!):
 *   - 0x0cbff8: SetMainReadyParam (RecAttribute+0x11c fr 8->10 / 9->11 for Normal HD 1:1 A/V chunk sync!)
 *   - 0x0d2cbc: SetEncOpenParam   (main stream width/height)
 *   - 0x0d2f9c: SetEncOpenParam2  (sub/proxy stream: always 100% stock!)
 *   - 0x21f2f8: MP4TrackMerge     (track width/height)
 *   - 0x21f328: MP4TrackMerge     (Normal Movie fr 8->10 [200p] & 9->11 [239.76p]; S&Q playback rec_fps untouched!)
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
    adrp x9, libmpr_sq24_reg
    ldr  w9, [x9, :lo12:libmpr_sq24_reg]
    movz w10, #0x3234
    movk w10, #0x5351, lsl #16
    cmp  w9, w10
    cset w6, eq                /* enabled = (*(u32*)(libmpr+0x459f08) == 'SQ24') */
    b    sq24_apply_enc_open_param

.section .text.sq24_tramp_track, "ax", @progbits
.global sq24_tramp_track
.type sq24_tramp_track, %function
sq24_is_enabled:
    adrp x9, libmpr_sq24_reg
    ldr  w9, [x9, :lo12:libmpr_sq24_reg]
    movz w10, #0x3234
    movk w10, #0x5351, lsl #16
    cmp  w9, w10
    cset w9, eq
    ret

sq24_tramp_track:
    stp  x29, x30, [sp, #-96]!
    stp  x0,  x1,  [sp, #16]
    stp  x2,  x3,  [sp, #32]
    stp  x4,  x5,  [sp, #48]
    stp  x6,  x7,  [sp, #64]
    str  x8,       [sp, #80]
    bl   sq24_is_enabled
    mov  w4, w9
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
    bl   sq24_is_enabled
    mov  w4, w9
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

.section .text.sq24_tramp_ready_fr, "ax", @progbits
.global sq24_tramp_ready_fr
.type sq24_tramp_ready_fr, %function
sq24_tramp_ready_fr:
    stp  x29, x30, [sp, #-80]!
    stp  x1,  x2,  [sp, #16]
    stp  x3,  x4,  [sp, #32]
    stp  x5,  x6,  [sp, #48]
    stp  x7,  x8,  [sp, #64]
    bl   sq24_is_enabled
    mov  w5, w9                /* enabled = (*(u32*)(libmpr+0x459f08) == 'SQ24') */
    ldr  w0,  [x19, #0x824]    /* comb */
    ldr  w1,  [x19, #0x82c]    /* fr (DefStruct::FrameRate) */
    ldr  w2,  [x19, #0x828]    /* br_enum */
    ldr  w3,  [x19, #0x7ec]    /* sq_mode (0=Normal, 1=S&Q, 2=Time-Lapse) */
    ldrh w4,  [x19, #0x838]    /* sq_capture_fps */
    bl   sq24_resolve_ready_fr
    ldp  x7,  x8,  [sp, #64]
    ldp  x5,  x6,  [sp, #48]
    ldp  x3,  x4,  [sp, #32]
    ldp  x1,  x2,  [sp, #16]
    ldp  x29, x30, [sp], #80
    b    libmpr_ret_ready_fr
