/*
 * og_multi_trampolines_v1.S — Register-safe PIC AArch64 trampolines for Unified 5-Mode Open Gate
 * Target: libmpr.so RX cave 0x2e4700..0x2e4ab0 (944 B budget, 0 B .data/.bss)
 *
 * Reads live mode word at libmpr_og_mode_reg (libmpr_base + 0x459f00, verified RW .bss tail page)
 * via PC-relative adrp + ldr: ZERO runtime code patching!
 *
 * Build macro:
 *   OG_BUILD_FAMILY: 0 = NTSC (fr=0, 23.98p), 1 = PAL (fr=2, 25p)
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
    ldr  w7, [x9, #:lo12:libmpr_og_mode_reg]
    b    og_apply_enc_open_param_multi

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
    ldr  w5, [x9, #:lo12:libmpr_og_mode_reg]
    bl   og_resolve_track_packed_multi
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
    bl   og_resolve_elst_multi
    ldr  x5,       [sp, #48]
    ldp  x3,  x4,  [sp, #32]
    ldp  x1,  x2,  [sp, #16]
    ldp  x29, x30, [sp], #64
    b    libmpr_ret_elst

/*
 * Mode-independent MP4 stsd/PROF width-check leaf trampolines (Wave 12 Playback fix):
 *   Stock 0x1e00 (7680), 0x1b00 (6912), and 0x1680 (5760) are ALWAYS accepted regardless of
 *   the active LiveView og_menu mode, so 5.7K/6.9K clips recorded earlier parse & play back
 *   cleanly even when og_menu is currently in Mode 0 (Off), Mode 1 (4K 3:2), or Mode 5 (4K 2.4:1)!
 *   Preserves all live registers at both call sites (clobbers only stock scratch w1 / w0).
 */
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
