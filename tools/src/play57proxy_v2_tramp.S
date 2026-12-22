.section .text.entry, "ax"
.align 2

/* Hook 1: MoviePlayer::GetPbStartParam @ 0x0ff364 (stock: mov w0, #0x2313; x19 = &s_pbStartParam) */
.globl cave_hook_getpb
cave_hook_getpb:
    stp     x29, x30, [sp, #-16]!
    bl      og_proxy_redirect
    ldp     x29, x30, [sp], #16
    mov     w0, #0x2313
    ret

/* Hook 2: MoviePlayer::ChangeContents @ 0x100228 (stock: ldr w0, [x22]; x19 = &s_pbStartParam) */
.globl cave_hook_chg
cave_hook_chg:
    stp     x29, x30, [sp, #-16]!
    bl      og_proxy_redirect
    ldp     x29, x30, [sp], #16
    ldr     w0, [x22]
    ret

/* Hook 7: MoviePlayer::SetDecCloseParam @ 0x102b7c (stock: mov w0, #0x420; x1 live!)
 * Resets CPAPP PB_ASPECT_REG to 16:9 (0x50420000) on playback close so index/16:9 Stills never see stale aspect. */
.globl cave_hook_decclose
cave_hook_decclose:
    stp     x29, x30, [sp, #-32]!
    str     x1, [sp, #16]
    movz    w0, #0x5042, lsl #16
    bl      mpr_publish_pb_aspect
    ldr     x1, [sp, #16]
    ldp     x29, x30, [sp], #32
    mov     w0, #0x420
    ret

/* Zero-ADRP / Zero-ADR Playback Aspect Bridge caller -> dsq_set_pb_aspect(w0) @ libmpr_base + 0x459f10 */
.globl mpr_publish_pb_aspect
mpr_publish_pb_aspect:
    stp     x29, x30, [sp, #-16]!
    bl      1f
1:
    .set    pb_delta, (0x459f10 - 0x2e4ac0 - (1b - cave_hook_getpb))
    add     x9, x30, #(pb_delta >> 12), lsl #12
    add     x9, x9, #(pb_delta & 0xfff)
    ldar    x10, [x9]
    movz    x11, #0x4354
    movk    x11, #0x5045, lsl #16
    movk    x11, #0x4153, lsl #32
    movk    x11, #0x5042, lsl #48
    cmp     x10, x11
    b.ne    2f
    ldr     x10, [x9, #8]
    cbz     x10, 2f
    blr     x10
2:
    ldp     x29, x30, [sp], #16
    ret

/* Hook 3: MoviePlayer::SetDecStartParam @ 0x101be0 (stock: str x2, [x19, #0x10]) */
.globl cave_decstart_audio
cave_decstart_audio:
    str     x2, [x19, #0x10]
    cbnz    w1, 1f
    ldr     x16, [x21, #0x100]
    ldr     x16, [x16]
    cbz     x16, 1f
    ldrb    w17, [x16, #0x4a8]
    cbz     w17, 2f
    ldr     w17, [x16, #0x4ac]
    cbnz    w17, 1f
2:
    mov     w1, #1
1:
    ret

/* Hook 4: XavcsMovieReader::ExecOpen audio check @ 0x115988 (stock: cmp w0, #1) */
.globl cave_execopen_aac
cave_execopen_aac:
    cmp     w2, #1
    b.ne    1f
    b       execopen_pass
1:
    cmp     w0, #1
    b       execopen_cont

/* Hook 5: libXavcMp4::GetMediaInfo @ 0x224a14 (stock: strb w0, [x21, #0x9f]) */
.globl cave_mute_aac
cave_mute_aac:
    ldrb    w1, [x21, #0x38]
    cmp     w1, #1
    csel    w0, wzr, w0, eq
    strb    w0, [x21, #0x9f]
    ret

/* Hook 6a/6b/6c: PROF AVC / HEVC 4:2:2 / HEVC 4:2:0 width clamp (4097..7679 -> 3840; preserves 640..4096 & 7680!) */
.globl cave_prof_w3
cave_prof_w3:
    ldrh    w3, [x1, #0x2a]
    sub     w16, w3, #1, lsl #12
    sub     w16, w16, #1
    cmp     w16, #0xdff
    mov     w16, #0xf00
    csel    w3, w16, w3, lo
    b       prof_ret_w3

.globl cave_prof_w0_422
cave_prof_w0_422:
    ldrh    w0, [x1, #0x2a]
    sub     w16, w0, #1, lsl #12
    sub     w16, w16, #1
    cmp     w16, #0xdff
    mov     w16, #0xf00
    csel    w0, w16, w0, lo
    b       prof_ret_422

.globl cave_prof_w0_420
cave_prof_w0_420:
    ldrh    w0, [x1, #0x2a]
    sub     w16, w0, #1, lsl #12
    sub     w16, w16, #1
    cmp     w16, #0xdff
    mov     w16, #0xf00
    csel    w0, w16, w0, lo
    b       prof_ret_420

/* Wave 12 Shared 5.7K/6.9K Width Helper (w16 in {3840 [0xf00], 5760 [0x1680], 6912 [0x1b00]} -> Z=1)
 * ror w16, w16, #1 is a bijection on uint32_t: maps ONLY 0x1680->0xb40 and 0x1b00->0xd80 (odd -> bit 31 = 1)! */
.globl cave_chk_w3
cave_chk_w3:
    cmp     w16, #0xf00
    b.eq    1f
    ror     w16, w16, #1
    cmp     w16, #0xb40
    b.eq    1f
    cmp     w16, #0xd80
1:
    ret

/* Hook 8: ConvertLibSizeAndFrameRateToMprStreamProperty @ 0x10c9bc (stock: cmp w1, #0xf00)
 * Accepts 5760 & 6912 -> Z=1 (0x10c9c0 b.eq #0x10cac8), while preserving exact NZCV (b.hi/b.lo) for 1920/4096/7680! */
.globl cave_w_convlib
cave_w_convlib:
    mov     w16, w1
    mov     x17, x30
    bl      cave_chk_w3
    mov     x30, x17
    b.eq    1f
    cmp     w1, #0xf00
1:
    b       convlib_cont

/* Hooks 9-13: 5.7K/6.9K width gates (all verified x16/x17 dead, leaf-safe via x17=x30!) */
.globl cave_w_cmpres
cave_w_cmpres:
    mov     w16, w3
    mov     x17, x30
    bl      cave_chk_w3
    mov     x30, x17
    b       cmpres_w_cont

.globl cave_w_szenum
cave_w_szenum:
    mov     w16, w2
    mov     x17, x30
    bl      cave_chk_w3
    mov     x30, x17
    b       szenum_w_cont

.globl cave_w_xavckey1
cave_w_xavckey1:
    mov     w16, w0
    mov     x17, x30
    bl      cave_chk_w3
    mov     x30, x17
    b       xavckey1_w_cont

.globl cave_w_xavckey2
cave_w_xavckey2:
    mov     w16, w0
    mov     x17, x30
    bl      cave_chk_w3
    mov     x30, x17
    b       xavckey2_w_cont

.globl cave_w_xavckey3
cave_w_xavckey3:
    mov     w16, w1
    mov     x17, x30
    bl      cave_chk_w3
    mov     x30, x17
    b       xavckey3_w_cont

/* Compact AArch64 mp4_probe_video(x0=path) -> w0=((codec<<28)|(h<<14)|w), 0 on error.
 * Shared .Lseek_rd helper + 32-byte sliding overlap across partial reads, 0 ADRP/ADR/.rodata! */
.section .text.mp4_probe_video, "ax"
.align 2
.Lseek_rd:
    /* x22=fh, x19=off, w21=len -> reads into caller's [sp+16..], returns got in w0 (or -1 on seek fail).
     * Uses w21 (caller's res, always 0 until match!) to preserve len across mpr_fsys_seek with 0 stack spills! */
    stp     x29, x30, [sp, #-16]!
    mov     x0, x22
    mov     x1, x19
    mov     w2, #0
    add     x3, sp, #24            /* caller's cur @ old sp+8 */
    bl      mpr_fsys_seek
    cbnz    w0, 1f
    mov     x0, x22
    add     x1, sp, #32            /* caller's buf @ old sp+16 */
    mov     w2, w21
    bl      mpr_fsys_read
    b       2f
1:
    mov     w0, #-1
2:
    ldp     x29, x30, [sp], #16
    ret

.globl mp4_probe_video
mp4_probe_video:
    stp     x29, x30, [sp, #-48]!
    stp     x19, x20, [sp, #16]
    stp     x21, x22, [sp, #32]
    sub     sp, sp, #544           /* [sp+0]=fh, [sp+8]=cur, [sp+16..527]=buf[512] */
    cbz     x0, .Lmp4_ret0
    str     xzr, [sp]
    mov     x1, sp
    mov     w2, #1
    bl      mpr_fsys_open
    cbnz    w0, .Lmp4_ret0
    ldr     x22, [sp]              /* x22 = fh */
    mov     x19, #0                /* off = 0 */
    mov     w20, #32               /* box limit */
.Lmp4_box:
    mov     w21, #16
    bl      .Lseek_rd
    cmp     w0, #8
    b.lt    .Lmp4_close0
    ldr     w8, [sp, #16]
    rev     w8, w8                 /* x8 = sz */
    mov     w9, #8                 /* hl = 8 */
    cmp     w8, #1
    b.ne    .Lmp4_szok
    cmp     w0, #16
    b.lt    .Lmp4_close0
    ldr     x8, [sp, #24]
    rev     x8, x8                 /* x8 = 64-bit largesize */
    mov     w9, #16
.Lmp4_szok:
    cmp     x8, x9
    b.lo    .Lmp4_close0
    ldr     w10, [sp, #20]
    movz    w11, #0x6f6d           /* 'moov' LE */
    movk    w11, #0x766f, lsl #16
    cmp     w10, w11
    b.eq    .Lmp4_moov
    adds    x19, x19, x8
    b.cs    .Lmp4_close0
    subs    w20, w20, #1
    b.ne    .Lmp4_box
    b       .Lmp4_close0
.Lmp4_moov:
    sub     x8, x8, x9
    mov     w20, #0x40000
    cmp     x8, x20
    csel    w20, w8, w20, lo
    add     x19, x19, x9           /* off = moov body start */
.Lmp4_chunk:
    cmp     w20, #32
    b.lo    .Lmp4_close0
    mov     w21, #512
    cmp     w20, w21
    csel    w21, w20, w21, lo
    bl      .Lseek_rd
    subs    w9, w0, #32
    b.lt    .Lmp4_close0
    add     x8, sp, #16            /* scan q in [buf .. buf + got - 32] */
    add     x9, x8, w9, uxtw
    movz    w10, #0x7661           /* 'avc1' LE */
    movk    w10, #0x3163, lsl #16
    add     w11, w10, #7           /* 'hvc1' LE */
    movz    x12, #0x0100, lsl #48  /* reserved[6]=0 + data_ref_idx=1 */
.Lmp4_scan:
    ldr     w13, [x8]
    cmp     w13, w10
    ccmp    w13, w11, #4, ne
    b.ne    .Lmp4_next
    ldur    x14, [x8, #4]
    cmp     x14, x12
    b.ne    .Lmp4_next
    ldr     w14, [x8, #0x1c]
    rev     w14, w14               /* w14 = (w << 16) | h */
    lsr     w15, w14, #16          /* w15 = w */
    uxth    w14, w14               /* w14 = h */
    sub     w16, w15, #320
    sub     w17, w14, #240
    orr     w16, w16, w17
    cmp     w16, #0x2000
    b.hs    .Lmp4_next
    ubfx    w13, w13, #3, #1       /* codec: 0=avc1, 1=hvc1 */
    orr     w21, w15, w14, lsl #14
    orr     w21, w21, w13, lsl #28
    b       .Lmp4_close
.Lmp4_next:
    add     x8, x8, #1
    cmp     x8, x9
    b.ls    .Lmp4_scan
    cmp     w0, w20
    b.hs    .Lmp4_close0
    sub     w0, w0, #32            /* 32-byte sliding overlap */
    cbz     w0, .Lmp4_close0
    add     x19, x19, w0, uxtw
    sub     w20, w20, w0
    b       .Lmp4_chunk
.Lmp4_close0:
    mov     w21, #0
.Lmp4_close:
    mov     x0, x22
    bl      mpr_fsys_close
    mov     w0, w21
    b       .Lmp4_epil
.Lmp4_ret0:
    mov     w0, #0
.Lmp4_epil:
    add     sp, sp, #544
    ldp     x21, x22, [sp, #32]
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp], #48
    ret

/* Compact AArch64 og_proxy_redirect(x19=p) with inlined derive_proxy_path + PB aspect publisher + nrt_xml clear! */
.section .text.og_proxy_redirect, "ax"
.align 2
.globl og_proxy_redirect
og_proxy_redirect:
    stp     x29, x30, [sp, #-48]!
    stp     x19, x20, [sp, #16]
    stp     x21, x22, [sp, #32]
    sub     sp, sp, #272           /* [sp+0..263] = derived[264] */
    movz    w20, #0x5042, lsl #16  /* w20 = PB_ASPECT_16_9 */
    ldp     x0, x8, [x19]          /* main_path.ptr, main_path.len */
    cmp     x8, #8
    b.lo    .Log_pub
    bl      mp4_probe_video
    cbz     w0, .Log_pub
    ubfx    w8, w0, #0, #14        /* main_w */
    ubfx    w9, w0, #14, #14       /* main_h */
    add     w10, w9, w9, lsr #1    /* 1.5 * main_h */
    mov     w11, #0x0203
    cmp     w8, w10
    csel    w11, w11, wzr, ls      /* 3:2? */
    mov     w10, #0x050c
    cmp     w8, w9, lsl #1
    csel    w11, w10, w11, hs      /* 2.4:1? */
    orr     w20, w20, w11
    cmp     w8, #1, lsl #12        /* main_w <= 4096? */
    b.ls    .Log_pub

    /* >4096: try step 0 (p->proxy_path), step 1 (S03), step 2 (S01) */
    mov     w21, #0                /* step */
.Log_step:
    cbnz    w21, .Log_der
    ldrb    w8, [x19, #0x20]       /* has_proxy */
    cbz     w8, .Log_next
    ldp     x22, x8, [x19, #0x28]  /* proxy_path.ptr, proxy_path.len */
    cbz     x8, .Log_next
    b       .Log_try
.Log_der:
    /* Inline derive_proxy_path: "<prefix>/CLIP/<stem>.MP4" -> "<prefix>/SUB/<stem>S0<digit>.MP4" */
    ldp     x0, x1, [x19]          /* s, len */
    sub     x5, x1, #12
    cmp     x5, #243               /* 12 <= len <= 255 */
    b.hi    .Log_next
    add     x5, x0, x1
    sub     x5, x5, #4             /* stem_e */
    ldrb    w6, [x5]
    cmp     w6, #0x2e              /* '.' */
    b.ne    .Log_next
    movz    x7, #0x432f            /* "/CLIP/" LE (6 bytes) */
    movk    x7, #0x494c, lsl #16
    movk    x7, #0x2f50, lsl #32
    sub     x6, x5, #7             /* p = stem_e - 7 (stem_len >= 1) */
.Lder_find:
    cmp     x6, x0
    b.lo    .Log_next
    ldr     x8, [x6]
    ubfx    x8, x8, #0, #48
    cmp     x8, x7
    b.eq    .Lder_copy
    sub     x6, x6, #1
    b       .Lder_find
.Lder_copy:
    mov     x2, sp                 /* out = derived */
    mov     x9, x0
.Lder_cp1:
    cmp     x9, x6
    b.hs    .Lder_sub
    ldrb    w8, [x9], #1
    strb    w8, [x2], #1
    b       .Lder_cp1
.Lder_sub:
    movz    w8, #0x532f            /* "/SUB/" */
    movk    w8, #0x4255, lsl #16
    str     w8, [x2], #4
    mov     w8, #0x2f
    strb    w8, [x2], #1
    add     x9, x6, #6             /* x9 <= x5 - 1 < x5 guaranteed! */
.Lder_cp2:
    ldrb    w8, [x9], #1
    strb    w8, [x2], #1
    cmp     x9, x5
    b.lo    .Lder_cp2
.Lder_suf:
    movz    w8, #0x3053            /* "S0<5-2*step>." -> S03. / S01. */
    movk    w8, #0x2e35, lsl #16
    sub     w8, w8, w21, lsl #17
    movz    w9, #0x504d            /* "MP4\0" */
    movk    w9, #0x0034, lsl #16
    stp     w8, w9, [x2]
    mov     x22, sp
.Log_try:
    mov     x0, x22
    bl      mp4_probe_video
    cbz     w0, .Log_next
    ubfx    w8, w0, #0, #14
    cmp     w8, #1, lsl #12
    b.ls    .Log_found
.Log_next:
    add     w21, w21, #1
    cmp     w21, #3
    b.lo    .Log_step
    /* No playable <=4096 proxy: clean reject! */
    movz    w20, #0x5042, lsl #16
    strb    wzr, [sp]
    mov     x22, sp
    mov     w21, #2
    b       .Log_apply
.Log_found:
    lsr     w21, w0, #28
.Log_apply:
    mov     x0, x19                /* &p->main_path */
    mov     x1, x22
    bl      mpr_str_assign_cstr
    strb    wzr, [sp]              /* p->nrt_xml = "" (skip conflicting 5.7K/6.9K M01.XML!) */
    add     x0, x19, #0x48
    mov     x1, sp
    bl      mpr_str_assign_cstr
    strb    wzr, [x19, #0x20]      /* has_proxy = 0 */
    stp     w21, wzr, [x19, #0x70] /* video_codec = codec, gop_struct = 0 */
.Log_pub:
    mov     w0, w20
    add     sp, sp, #272
    ldp     x21, x22, [sp, #32]
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp], #48
    b       mpr_publish_pb_aspect
