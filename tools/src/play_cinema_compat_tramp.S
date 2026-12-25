/*
 * play_cinema_compat_tramp.S — 100% PIC, 0-ADRP, 0-ADR, 0-LSE AArch64 Cortex-A53 Cave
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) libmpr.so
 *
 * Placement: Dead debug function _ZN3mpr3dbg11RecordStillEiPPc (0x09ecd8..0x09f494 = 1,980 B)
 *            Verified 0 .rela.dyn hits, 0 retail BL callers, 0 collisions with ALL peer modules!
 *
 * Zero-Collision Hook Sites in libmpr.so:
 *   H1: 0x225574 (IntegPlayGetRecordInfoFromMp4: bl #0x221df0 -> bl cave_prof_compat)
 *   H2: 0x22584c (GetRecordInfoFromMp4 / ExecOpen: bl #0x221df0 -> bl cave_prof_compat)
 *   H3: 0x288568 (sidb::ConvVideoParamToQualityLevel error fallback -> b cave_qlevel_compat)
 *   H4: 0x0ff2f4 (MoviePlayer::GetPbStartParam pre-play57proxy: bl #0x7d180 -> bl cave_pre_pb_resolve)
 *   H5: 0x0ff38c (MoviePlayer::GetPbStartParam post-play57proxy: bl #0xfe4b0 -> bl cave_post_pb_aspect_start)
 *   H6: 0x1001f4 (MoviePlayer::ChangeContents pre-play57proxy: bl #0x7d180 -> bl cave_pre_pb_resolve)
 *   H7: 0x100268 (MoviePlayer::ChangeContents post-play57proxy: bl #0x7ece0 -> bl cave_post_pb_aspect_chg)
 *
 * Dedicated volatile .bss scratch word (libmpr_base + 0x459f30):
 *   Stores pending Cinema aspect word (0x50420001 / 0x50420002) between pre-hook (H4/H6) and
 *   post-hook (H5/H7) so play57proxy_c2_v2 never clobbers 2.40:1/3:2 aspect with 16:9!
 */
.section .text.cave_a, "ax"
.align 2

.equ CAVE_A_VA,     0x09e4c8
.equ CAVE_B_VA,     0x09ecd8
/* External libmpr.so branch targets MUST be linker symbols (in play_cinema_compat_cave.ld),
 * NEVER .equ constants — LLVM assembles `bl <.equ>` as a literal PC-relative offset! */
.extern LIBMPR_PROF
.extern LIBMPR_STRCPY
.extern LIBMPR_LOGFN
.extern LIBMPR_CHGFN
.extern LIBMPR_QRET
.extern LIBMPR_VPCFN
.equ BSS_PB_ASPECT, 0x459f10
.equ BSS_PEND_ASP,  0x459f30

/* =========================================================================
 * H1 & H2: Read-Side libXavcMp4::PROF Compatibility Wrapper (0x225574 & 0x22584c)
 *   ABI: x0 = this, x1 = pcc_prof_in*, x2 = u32 *prof_out -> w0 = 0 (OK) / 3 (ERR)
 *   Preserves all callee-saved registers; stock success passes through untouched
 *   except preventing silent 8-bit 4:2:0 downgrade on 4:2:2 10-bit Pro Bitrate AVC.
 * ========================================================================= */
.globl cave_prof_compat
cave_prof_compat:
    stp     x29, x30, [sp, #-32]!
    stp     x19, x20, [sp, #16]
    mov     x19, x1                /* save prof_in* */
    mov     x20, x2                /* save prof_out* */
    bl      LIBMPR_PROF
    cbnz    w0, .Lprof_synth

    /* Stock succeeded: check for silent 4:2:2 10-bit AVC -> 8-bit 4:2:0 downgrade */
    ldr     w3, [x19, #0x0c]       /* fourcc */
    movz    w4, #0x6331
    movk    w4, #0x6176, lsl #16   /* 'avc1' */
    cmp     w3, w4
    b.ne    .Lprof_ret0
    ldr     w3, [x19, #0x34]       /* all_intra */
    cbnz    w3, .Lprof_ret0
    ldr     x3, [x19, #0x18]       /* chroma(lo32) | bit_depth(hi32) */
    movz    x4, #2
    movk    x4, #10, lsl #32       /* chroma==2 && bit_depth==10 */
    cmp     x3, x4
    b.ne    .Lprof_ret0
    ldr     w3, [x20]
    lsr     w4, w3, #16
    cmp     w4, #0x0164
    b.ne    .Lprof_ret0
    movk    w3, #0x017a, lsl #16
    str     w3, [x20]
.Lprof_ret0:
    mov     w0, #0
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp], #32
    ret

.Lprof_synth:
    /* Synthesize valid Sony CodecSpecificInfo for 5.7K/6.9K 2.40:1 & 3:2, 24.000p HEVC,
     * 1280x720 HEVC proxy, 1080p 4:2:2 HEVC, and non-stock AVC / All-Intra bitrates. */
    ldrh    w5, [x19, #0x2a]       /* width */
    sub     w6, w5, #320
    mov     w7, #7872
    cmp     w6, w7                 /* 320 <= w <= 8192 */
    b.hi    .Lprof_err
    ldr     w6, [x19, #0x24]       /* fps_q16 */
    ldr     w3, [x19, #0x0c]       /* fourcc */

    movz    w4, #0x6331
    movk    w4, #0x6176, lsl #16   /* 'avc1' */
    cmp     w3, w4
    b.eq    .Lprof_avc

    movz    w4, #0x6331
    movk    w4, #0x6876, lsl #16   /* 'hvc1' */
    cmp     w3, w4
    b.ne    .Lprof_err

    /* HEVC ('hvc1') */
    ldr     w7, [x19, #0x18]       /* chroma: 1=4:2:0, 2=4:2:2 */
    cmp     w7, #2
    mov     w8, #0x0200
    mov     w9, #0x0400
    csel    w8, w9, w8, eq         /* base nibble: 0x0400 (4:2:2) or 0x0200 (4:2:0) */
    cmp     w5, #2048
    b.ls    .Lhevc_hd
    orr     w8, w8, #0x2000        /* 4K / >4K flag */
    cmp     w5, #4096
    b.hi    .Lhevc_gt4k
    /* 4K HEVC: <=30p -> 0x96, <=60p -> 0x99, >60p -> 0x9c */
    mov     w9, #0x96
    movz    w10, #0x31, lsl #16
    cmp     w6, w10
    mov     w11, #0x99
    csel    w9, w11, w9, hs
    movz    w10, #0x60, lsl #16
    cmp     w6, w10
    mov     w11, #0x9c
    csel    w9, w11, w9, hs
    orr     w0, w8, w9
    str     w0, [x20]
    b       .Lprof_ret0
.Lhevc_gt4k:
    /* 5.7K / 6.9K / 8K HEVC: L6.0 (0xb4) or L6.1 (0xb7) */
    movz    w10, #0x31, lsl #16
    cmp     w6, w10
    mov     w9, #0xb4
    mov     w11, #0xb7
    csel    w9, w11, w9, hs
    orr     w0, w8, w9
    str     w0, [x20]
    b       .Lprof_ret0
.Lhevc_hd:
    /* 720p / 1080p HEVC proxy: L4.0 (0x78) or L4.1 (0x7b) */
    movz    w10, #0x31, lsl #16
    cmp     w6, w10
    mov     w9, #0x78
    mov     w11, #0x7b
    csel    w9, w11, w9, hs
    orr     w0, w8, w9
    str     w0, [x20]
    b       .Lprof_ret0

.Lprof_avc:
    /* AVC ('avc1') level selection */
    movz    w10, #0x31, lsl #16
    cmp     w5, #1280
    b.ls    .Lavc_720
    cmp     w5, #2048
    b.ls    .Lavc_1080
    /* 4K / 5.7K / 6.9K AVC */
    mov     w9, #0x33
    cmp     w6, w10
    mov     w11, #0x34
    csel    w9, w11, w9, hs
    movz    w10, #0x60, lsl #16
    cmp     w6, w10
    mov     w11, #0x3c
    csel    w9, w11, w9, hs
    b       .Lavc_pack
.Lavc_720:
    cmp     w6, w10
    mov     w9, #0x1f
    mov     w11, #0x20
    csel    w9, w11, w9, hs
    b       .Lavc_pack
.Lavc_1080:
    cmp     w6, w10
    mov     w9, #0x29
    mov     w11, #0x2a
    csel    w9, w11, w9, hs
.Lavc_pack:
    ldr     w7, [x19, #0x34]       /* all_intra */
    cbnz    w7, .Lavc_intra
    ldr     x7, [x19, #0x18]       /* chroma | bit_depth */
    movz    x8, #2
    movk    x8, #10, lsl #32
    cmp     x7, x8
    movk    w9, #0x0164, lsl #16
    mov     w11, w9
    movk    w11, #0x017a, lsl #16
    csel    w0, w11, w9, eq
    str     w0, [x20]
    b       .Lprof_ret0
.Lavc_intra:
    orr     w9, w9, #0x1000
    movk    w9, #0x007a, lsl #16
    str     w9, [x20]
    b       .Lprof_ret0

.Lprof_err:
    mov     w0, #3
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp], #32
    ret

/* =========================================================================
 * H3: sidb::ConvVideoParamToQualityLevel Fallback (0x288568 -> b cave_qlevel_compat)
 *   At 0x288568: x19 = VideoParam*, [x19, #0x1c] = bitrate_mbps (u16).
 *   Returns valid QualityLevel in w0 and branches directly to 0x288524 epilogue!
 * ========================================================================= */
.globl cave_qlevel_compat
cave_qlevel_compat:
    ldrh    w1, [x19, #0x1c]       /* bitrate_mbps */
    sub     w3, w1, #1
    uxth    w3, w3
    cmp     w3, #0x0ffe
    b.hi    .Lql_inv
    cmp     w1, #300
    b.hs    .Lql_3d
    cmp     w1, #200
    b.hs    .Lql_200
    cmp     w1, #100
    b.hs    .Lql_33
    cmp     w1, #60
    b.hs    .Lql_32
    cmp     w1, #20
    b.hs    .Lql_29
    mov     w0, #0x28
    b       LIBMPR_QRET
.Lql_200:
    mov     x0, x19
    bl      LIBMPR_VPCFN
    cmp     w0, #0x0b
    ccmp    w0, #0x0d, #4, ne
    mov     w0, #0x33
    mov     w1, #0x3c
    csel    w0, w1, w0, eq
    b       LIBMPR_QRET
.Lql_3d:
    mov     w0, #0x3d
    b       LIBMPR_QRET
.Lql_33:
    mov     w0, #0x33
    b       LIBMPR_QRET
.Lql_32:
    mov     w0, #0x32
    b       LIBMPR_QRET
.Lql_29:
    mov     w0, #0x29
    b       LIBMPR_QRET
.Lql_inv:
    mov     w0, #0xff
    b       LIBMPR_QRET

/* =========================================================================
 * Cave B (0x09ecd8..0x09f494, _ZN3mpr3dbg11RecordStillEiPPc):
 * Helper: Zero-ADRP/ADR pointer to libmpr_base + 0x459f10 (PB_ASPECT)
 *   Returns x9 = &libmpr_base[0x459f10]; [x9+0x20] = pending Cinema aspect word!
 * ========================================================================= */
.section .text.cave_b, "ax"
.align 2
cave_b_start:
get_bss_bridge:
    mov     x12, x30
    bl      1f
1:
    .set    bss_delta, (BSS_PB_ASPECT - CAVE_B_VA - (1b - cave_b_start))
    add     x9, x30, #(bss_delta >> 12), lsl #12
    add     x9, x9, #(bss_delta & 0xfff)
    ret     x12

/* Publish w0 to dsq_set_pb_aspect bridge @ libmpr + 0x459f10 (magic-checked) */
publish_pb_aspect:
    stp     x29, x30, [sp, #-16]!
    bl      get_bss_bridge
    ldar    x10, [x9]
    movz    x11, #0x4354
    movk    x11, #0x5045, lsl #16
    movk    x11, #0x4153, lsl #32
    movk    x11, #0x5042, lsl #48
    cmp     x10, x11
    b.ne    1f
    ldr     x10, [x9, #8]
    cbz     x10, 1f
    blr     x10
1:
    ldp     x29, x30, [sp], #16
    ret

/* =========================================================================
 * H5 & H7: Post-play57proxy Aspect Restore (0x0ff38c & 0x100268)
 *   If H4/H6 redirected a >4096 clip (e.g. >256KB moov / S02/S04 / lowercase /clip/),
 *   re-publishes the saved 2.40:1 / 3:2 aspect AFTER play57proxy_c2_v2 runs!
 * ========================================================================= */
.globl cave_post_pb_aspect_start
cave_post_pb_aspect_start:
    stp     x29, x30, [sp, #-32]!
    stp     x0, x1, [sp, #16]
    bl      restore_pending_aspect
    ldp     x0, x1, [sp, #16]
    ldp     x29, x30, [sp], #32
    b       LIBMPR_LOGFN

.globl cave_post_pb_aspect_chg
cave_post_pb_aspect_chg:
    stp     x29, x30, [sp, #-32]!
    stp     x0, x1, [sp, #16]
    bl      restore_pending_aspect
    ldp     x0, x1, [sp, #16]
    ldp     x29, x30, [sp], #32
    b       LIBMPR_CHGFN

restore_pending_aspect:
    stp     x29, x30, [sp, #-16]!
    bl      get_bss_bridge
    ldr     w0, [x9, #0x20]        /* BSS_PEND_ASP (0x459f30) */
    cbz     w0, 1f
    ldr     w1, [x9, #0x24]        /* BSS_PEND_CODEC (0x459f34) */
    stp     wzr, wzr, [x9, #0x20]  /* clear pending aspect + codec */
    cbz     w1, 2f
    stp     w1, wzr, [x19, #0x70]  /* enforce proxy video_codec & gop_struct=0 AFTER stock copy + play57proxy */
2:
    bl      publish_pb_aspect
1:
    ldp     x29, x30, [sp], #16
    ret

/* =========================================================================
 * H4 & H6: Pre-play57proxy Box-Aware MP4 Prober & Proxy Resolver (0x0ff2f4 & 0x1001f4)
 *   Displaced instruction: bl #0x7d180 (copy x20+0x48 -> x19+0x48).
 *   x19 = PbStartParam*: [0]=main_path (std::string), [0x20]=has_proxy, [0x28]=proxy_path,
 *                        [0x48]=nrt_xml, [0x70]=video_codec, [0x74]=gop_struct.
 * ========================================================================= */
.globl cave_pre_pb_resolve
cave_pre_pb_resolve:
    stp     x29, x30, [sp, #-64]!
    stp     x19, x20, [sp, #16]
    stp     x21, x22, [sp, #32]
    stp     x23, x24, [sp, #48]
    bl      LIBMPR_STRCPY          /* displaced bl #0x7d180 */

    /* Clear pending aspect + codec */
    bl      get_bss_bridge
    stp     wzr, wzr, [x9, #0x20]

    /* Probe main_path with box-aware hierarchical MP4 parser (ZERO 256 KB moov cap!) */
    ldp     x0, x1, [x19]          /* main_path.ptr, main_path.len */
    cbz     x1, .Lpre_done
    bl      mp4_probe_boxaware_fd
    cbz     w0, .Lpre_done

    ubfx    w20, w0, #0, #14       /* w */
    ubfx    w21, w0, #14, #14      /* h */
    cmp     w20, #1, lsl #12       /* w <= 4096? */
    b.ls    .Lpre_done             /* <= 4K: let stock / play2560 / play57proxy handle! */

    /* > 4K clip (5.7K / 6.9K): compute true aspect (2.40:1 or 3:2 or 16:9) */
    movz    w23, #0x5042, lsl #16  /* 16:9 default */
    lsl     w8, w21, #1
    cmp     w20, w8
    b.ls    1f
    movk    w23, #0x050c           /* 2.40:1 -> 0x5042050c (evf_dsq_block.c ABI) */
    b       2f
1:
    mov     w8, #20
    mul     w8, w20, w8
    mov     w9, #33
    mul     w9, w21, w9
    cmp     w8, w9
    b.hs    2f
    movk    w23, #0x0203           /* 3:2 -> 0x50420203 (evf_dsq_block.c ABI) */
2:
    /* Try candidate proxies: step 0 = p->proxy_path, steps 1..4 = S03/S01/S02/S04 (case-insensitive /CLIP/) */
    sub     sp, sp, #272
    mov     w22, #0
.Ltry_loop:
    cbnz    w22, .Ltry_derive
    ldrb    w8, [x19, #0x20]
    cbz     w8, .Ltry_next
    ldp     x24, x8, [x19, #0x28]
    cbz     x8, .Ltry_next
    b       .Ltry_probe
.Ltry_derive:
    ldp     x0, x1, [x19]
    mov     x2, sp
    sub     w3, w22, #1            /* 0=S03, 1=S01, 2=S02, 3=S04 */
    bl      derive_proxy_ci
    cbz     w0, .Ltry_next
    mov     x24, sp
.Ltry_probe:
    mov     x0, x24
    bl      mp4_probe_boxaware_fd
    cbz     w0, .Ltry_next
    ubfx    w8, w0, #0, #14
    cmp     w8, #1, lsl #12
    b.ls    .Ltry_hit
.Ltry_next:
    add     w22, w22, #1
    cmp     w22, #5
    b.lo    .Ltry_loop
    /* No <=4096 proxy found: let play57proxy handle clean reject (do not clobber) */
    add     sp, sp, #272
    b       .Lpre_done

.Ltry_hit:
    /* Found playable <=4096 proxy! Swap p->main_path, clear nrt_xml & has_proxy, save aspect! */
    lsr     w21, w0, #28           /* proxy codec (1=avc1, 2=hvc1) */
    mov     x0, x19                /* &p->main_path */
    mov     x1, x24
    bl      str_assign_cstr
    strb    wzr, [sp]
    add     x0, x19, #0x48         /* &p->nrt_xml = "" */
    mov     x1, sp
    bl      str_assign_cstr
    strb    wzr, [x19, #0x20]      /* has_proxy = 0 */
    stp     w21, wzr, [x19, #0x70] /* video_codec, gop_struct = 0 */
    bl      get_bss_bridge
    stp     w23, w21, [x9, #0x20]  /* save aspect (0x459f30) + proxy codec (0x459f34) for post-hook */
    mov     w0, w23
    bl      publish_pb_aspect
    add     sp, sp, #272

.Lpre_done:
    ldp     x23, x24, [sp, #48]
    ldp     x21, x22, [sp, #32]
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp], #64
    ret

/* Safe in-place C-string assign to libstdc++ std::string (SSO or existing heap buffer <= cap) */
str_assign_cstr:
    mov     x2, #0
1:  ldrb    w3, [x1, x2]
    cbz     w3, 2f
    add     x2, x2, #1
    cmp     x2, #255
    b.lo    1b
2:
    ldr     x4, [x0]               /* data ptr */
    add     x5, x0, #16            /* SSO inline buf */
    cmp     x4, x5
    b.ne    3f
    mov     x6, #15                /* SSO capacity */
    b       4f
3:  ldr     x6, [x0, #16]          /* heap capacity */
4:  cmp     x2, x6
    b.hi    6f                     /* never overflow existing buffer; keep safe */
    mov     x7, #0
5:  cmp     x7, x2
    b.hs    51f
    ldrb    w3, [x1, x7]
    strb    w3, [x4, x7]
    add     x7, x7, #1
    b       5b
51: strb    wzr, [x4, x2]
    str     x2, [x0, #8]
6:  ret

/* =========================================================================
 * Case-insensitive /CLIP/ -> /SUB/ + S0{3,1,2,4}.MP4 deriver (0 ADRP/ADR!)
 *   x0 = main_path, x1 = len, x2 = out_buf (272 B), w3 = idx (0..3) -> w0 = 1/0
 * ========================================================================= */
derive_proxy_ci:
    sub     x5, x1, #12
    cmp     x5, #243
    b.hi    .Ldc_fail
    add     x5, x0, x1
    sub     x5, x5, #4             /* stem_end */
    ldrb    w6, [x5]
    cmp     w6, #0x2e              /* '.' */
    b.ne    .Ldc_fail
    sub     x6, x5, #7             /* scan backwards for "/CLIP/" case-insensitive */
.Ldc_scan:
    cmp     x6, x0
    b.lo    .Ldc_fail
    ldrb    w8, [x6, #0]
    cmp     w8, #0x2f              /* '/' */
    b.ne    .Ldc_next
    ldrb    w8, [x6, #5]
    cmp     w8, #0x2f              /* '/' */
    b.ne    .Ldc_next
    ldrb    w8, [x6, #1]
    and     w8, w8, #0xffffffdf
    cmp     w8, #0x43              /* 'C' */
    b.ne    .Ldc_next
    ldrb    w8, [x6, #2]
    and     w8, w8, #0xffffffdf
    cmp     w8, #0x4c              /* 'L' */
    b.ne    .Ldc_next
    ldrb    w8, [x6, #3]
    and     w8, w8, #0xffffffdf
    cmp     w8, #0x49              /* 'I' */
    b.ne    .Ldc_next
    ldrb    w8, [x6, #4]
    and     w8, w8, #0xffffffdf
    cmp     w8, #0x50              /* 'P' */
    b.eq    .Ldc_copy
.Ldc_next:
    sub     x6, x6, #1
    b       .Ldc_scan
.Ldc_copy:
    mov     x9, x0
1:  cmp     x9, x6
    b.hs    2f
    ldrb    w8, [x9], #1
    strb    w8, [x2], #1
    b       1b
2:  movz    w8, #0x532f            /* "/SUB/" */
    movk    w8, #0x4255, lsl #16
    str     w8, [x2], #4
    mov     w8, #0x2f
    strb    w8, [x2], #1
    add     x9, x6, #6
3:  cmp     x9, x5
    b.hs    4f
    ldrb    w8, [x9], #1
    strb    w8, [x2], #1
    b       3b
4:  /* Digit table in register: 0x34323133 -> idx 0:'3', 1:'1', 2:'2', 3:'4' */
    movz    w10, #0x3133
    movk    w10, #0x3432, lsl #16
    lsl     w11, w3, #3
    lsr     w10, w10, w11
    and     w10, w10, #0xff
    movz    w8, #0x3053            /* "S0" */
    movk    w8, #0x2e00, lsl #16   /* "S0\0." */
    orr     w8, w8, w10, lsl #16   /* "S0<d>." */
    movz    w9, #0x504d            /* "MP4\0" */
    movk    w9, #0x0034, lsl #16
    stp     w8, w9, [x2]
    mov     w0, #1
    ret
.Ldc_fail:
    mov     w0, #0
    ret

/* =========================================================================
 * Box-Aware Hierarchical MP4 Video Prober via Linux AArch64 Raw Syscalls
 *   openat(AT_FDCWD=-100, path, O_RDONLY=0, 0) [x8=56]
 *   lseek(fd, off, whence)                     [x8=62]
 *   read(fd, buf, len)                         [x8=63]
 *   close(fd)                                  [x8=57]
 *   Walks moov -> trak -> mdia -> minf -> stbl -> stsd -> avc1/hvc1 with
 *   64-bit largesize box support and ZERO 256 KB moov scan limit!
 * ========================================================================= */
mp4_probe_boxaware_fd:
    stp     x29, x30, [sp, #-80]!
    stp     x19, x20, [sp, #16]
    stp     x21, x22, [sp, #32]
    stp     x23, x24, [sp, #48]
    stp     x25, x26, [sp, #64]
    sub     sp, sp, #80            /* 80 B read scratch buffer */

    /* fd = openat(-100, path, 0, 0) */
    mov     x1, x0
    mov     x0, #-100
    mov     x2, #0
    mov     x3, #0
    mov     x8, #56
    svc     #0
    cmp     x0, #0
    b.lt    .Lmp_fail
    mov     x19, x0                /* x19 = fd */

    /* file_size = lseek(fd, 0, SEEK_END=2) */
    mov     x1, #0
    mov     x2, #2
    mov     x8, #62
    svc     #0
    cmp     x0, #16
    b.lt    .Lmp_close_fail
    mov     x20, x0                /* x20 = file_size */

    /* Find top-level 'moov' (0x6d6f6f76) */
    mov     x0, x19
    mov     x1, #0
    mov     x2, x20
    movz    w3, #0x6f76
    movk    w3, #0x6d6f, lsl #16
    bl      mp4_find_child
    cbz     x0, .Lmp_close_fail
    mov     x21, x0                /* moov_pos */
    mov     x22, x1                /* moov_end */
    mov     w23, #0                /* trak iter */

.Lmp_trak:
    cmp     w23, #32
    b.hs    .Lmp_close_fail
    add     x8, x21, #8
    cmp     x8, x22
    b.hi    .Lmp_close_fail
    add     w23, w23, #1

    mov     x0, x19
    mov     x1, x21
    mov     x2, x22
    bl      mp4_read_hdr           /* x0=body (0 fail), x1=next, w2=type */
    cbz     x0, .Lmp_close_fail
    mov     x21, x1                /* advance to next child of moov */
    movz    w8, #0x616b
    movk    w8, #0x7472, lsl #16   /* 'trak' */
    cmp     w2, w8
    b.ne    .Lmp_trak

    /* trak -> mdia -> minf -> stbl -> stsd */
    mov     x24, x0                /* cur_b */
    mov     x25, x1                /* cur_e */

    mov     x0, x19
    mov     x1, x24
    mov     x2, x25
    movz    w3, #0x6961
    movk    w3, #0x6d64, lsl #16   /* 'mdia' */
    bl      mp4_find_child
    cbz     x0, .Lmp_trak

    mov     x2, x1
    mov     x1, x0
    mov     x0, x19
    movz    w3, #0x6e66
    movk    w3, #0x6d69, lsl #16   /* 'minf' */
    bl      mp4_find_child
    cbz     x0, .Lmp_trak

    mov     x2, x1
    mov     x1, x0
    mov     x0, x19
    movz    w3, #0x626c
    movk    w3, #0x7374, lsl #16   /* 'stbl' */
    bl      mp4_find_child
    cbz     x0, .Lmp_trak

    mov     x2, x1
    mov     x1, x0
    mov     x0, x19
    movz    w3, #0x7364
    movk    w3, #0x7374, lsl #16   /* 'stsd' */
    bl      mp4_find_child
    cbz     x0, .Lmp_trak

    /* Probe stsd entry: need >= 44 bytes */
    sub     x8, x1, x0
    cmp     x8, #44
    b.lo    .Lmp_trak
    /* lseek(fd, stsd_body, SEEK_SET=0) + read 48 B into sp */
    mov     x1, x0
    mov     x0, x19
    mov     x2, #0
    mov     x8, #62
    svc     #0
    mov     x0, x19
    mov     x1, sp
    mov     x2, #48
    mov     x8, #63
    svc     #0
    cmp     x0, #44
    b.lt    .Lmp_trak

    ldr     w8, [sp, #12]          /* sample entry fourcc (BE in memory) */
    rev     w8, w8
    mov     w26, #1
    movz    w9, #0x6331
    movk    w9, #0x6176, lsl #16   /* 'avc1' */
    cmp     w8, w9
    b.eq    .Lmp_dims
    mov     w26, #2
    movz    w9, #0x6331
    movk    w9, #0x6876, lsl #16   /* 'hvc1' */
    cmp     w8, w9
    b.ne    .Lmp_trak
.Lmp_dims:
    ldrh    w8, [sp, #40]          /* width (BE @ +8+32) */
    rev16   w8, w8
    ldrh    w9, [sp, #42]          /* height (BE @ +8+34) */
    rev16   w9, w9
    cmp     w8, #64
    b.lo    .Lmp_trak
    cmp     w9, #64
    b.lo    .Lmp_trak
    and     w8, w8, #0x3fff
    and     w9, w9, #0x3fff
    orr     w0, w8, w9, lsl #14
    orr     w26, w0, w26, lsl #28  /* packed result! */

    /* close(fd) and return w26 */
    mov     x0, x19
    mov     x8, #57
    svc     #0
    mov     w0, w26
    b       .Lmp_ret

.Lmp_close_fail:
    mov     x0, x19
    mov     x8, #57
    svc     #0
.Lmp_fail:
    mov     w0, #0
.Lmp_ret:
    add     sp, sp, #80
    ldp     x25, x26, [sp, #64]
    ldp     x23, x24, [sp, #48]
    ldp     x21, x22, [sp, #32]
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp], #80
    ret

/* mp4_read_hdr(x0=fd, x1=pos, x2=end) -> x0=body (0=err), x1=next, w2=type(host order) */
mp4_read_hdr:
    stp     x29, x30, [sp, #-48]!
    stp     x19, x20, [sp, #16]
    str     x21, [sp, #32]
    sub     sp, sp, #16
    mov     x19, x0                /* fd */
    mov     x20, x1                /* pos */
    mov     x21, x2                /* end */
    add     x8, x20, #8
    cmp     x8, x21
    b.hi    .Lrh_err

    /* lseek(fd, pos, SEEK_SET) + read(fd, sp, 16 or 8) */
    mov     x0, x19
    mov     x1, x20
    mov     x2, #0
    mov     x8, #62
    svc     #0
    cmp     x0, #0
    b.lt    .Lrh_err

    sub     x2, x21, x20
    cmp     x2, #16
    mov     x8, #16
    csel    x2, x8, x2, hi
    mov     x0, x19
    mov     x1, sp
    mov     x8, #63
    svc     #0
    cmp     x0, #8
    b.lt    .Lrh_err

    ldr     w8, [sp, #0]
    rev     w8, w8                 /* size32 */
    ldr     w2, [sp, #4]
    rev     w2, w2                 /* type */
    cmp     w8, #1
    b.eq    .Lrh_large
    cbz     w8, .Lrh_toeof
    cmp     w8, #8
    b.lo    .Lrh_err
    uxtw    x9, w8
    add     x1, x20, x9            /* next */
    add     x0, x20, #8            /* body */
    b       .Lrh_chk
.Lrh_toeof:
    mov     x1, x21
    add     x0, x20, #8
    b       .Lrh_chk
.Lrh_large:
    cmp     x0, #16
    b.lt    .Lrh_err
    ldr     x9, [sp, #8]
    rev     x9, x9                 /* size64 */
    cmp     x9, #16
    b.lo    .Lrh_err
    add     x1, x20, x9
    add     x0, x20, #16
.Lrh_chk:
    cmp     x1, x21
    b.hi    .Lrh_err
    cmp     x1, x0
    b.lo    .Lrh_err
    b       .Lrh_ret
.Lrh_err:
    mov     x0, #0
    mov     x1, #0
    mov     w2, #0
.Lrh_ret:
    add     sp, sp, #16
    ldr     x21, [sp, #32]
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp], #48
    ret

/* mp4_find_child(x0=fd, x1=start, x2=end, w3=want_type) -> x0=body (0=not found), x1=next */
mp4_find_child:
    stp     x29, x30, [sp, #-48]!
    stp     x19, x20, [sp, #16]
    stp     x21, x22, [sp, #32]
    mov     x19, x0                /* fd */
    mov     x20, x1                /* pos */
    mov     x21, x2                /* end */
    mov     w22, w3                /* want */
    /* Avoid clobbering x23: store iter on stack! */
    sub     sp, sp, #16
    str     wzr, [sp]
.Lfc_loop:
    ldr     w8, [sp]
    cmp     w8, #48
    b.hs    .Lfc_none
    add     w8, w8, #1
    str     w8, [sp]
    mov     x0, x19
    mov     x1, x20
    mov     x2, x21
    bl      mp4_read_hdr
    cbz     x0, .Lfc_none
    cmp     w2, w22
    b.eq    .Lfc_ret
    mov     x20, x1
    b       .Lfc_loop
.Lfc_none:
    mov     x0, #0
    mov     x1, #0
.Lfc_ret:
    add     sp, sp, #16
    ldp     x21, x22, [sp, #32]
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp], #48
    ret
