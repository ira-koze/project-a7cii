/*
 * markers_og_cave.S — Wave 14 Full-Open-Gate & CinemaScope Shooting Markers & Grid Lines Engine
 *                     (`markers_og_c2_v1`, pure Level 19/20 appFw.so RX cave, 0 B .data/.bss)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), appFw.so + libmpr.so (100% volatile RAM-only).
 *
 * Invariants:
 *   - 0 ADRP (strict PC-relative ADR + LDR literal pool only -> 100% ASLR-safe!)
 *   - 0 ARMv8.1 LSE (Cortex-A53 ARMv8.0 only)
 *   - 0 NVRAM writes, 0 syscalls, 0 DMA, 0 locks, 0 stack spills, 0 FP/NEON clobbers
 *   - Strictly Movie-only (SYSTEM_MODE_REC_MOVIE == 3): Stills (2) & Playback (4/5/6) 100% untouched!
 *   - Mode 0 (Off 16:9) + De-Squeeze Off: 100% bit-for-bit stock pass-through!
 *   - STRICTLY NEVER touches paid Custom Grid Lines 1-4 (grid_type 5..8 / LICENSE_TYPE_GRIDLINE)!
 *
 * Cave Placement (both slices 100% unreserved across ALL historical & active headers, strictly < .rela.plt 0x01657de0):
 *   - Slice A: 0x016573e0..0x01657600 (544 B budget): resolve_og_dsq + compute_vp + tables + literals
 *   - Slice B: 0x01657c10..0x01657dd0 (448 B budget): hook_yuv_layout, hook_grid_line, hook_marker_display + aid table
 *
 * Hook Sites (all 3 are 4-byte tail/epilogue branches; MP_LM_ORDERED writes caves strictly before hooks):
 *   - Hook 1 @ 0x02d4557c (model::get_yuv_layout_for_shooting, stock `mov w0, #1`, returns to 0x02d45580)
 *   - Hook 2 @ 0x023d3aa8 (translator_grid_line::translate,    stock `str w1, [x19, #0x50]`, returns to 0x023d36a8)
 *   - Hook 3 @ 0x023d5c50 (translator_marker_display::translate, stock `str w0, [x19, #0x3c]`, returns to 0x023d5c54)
 */

    .arch armv8-a
    .equ SLICE_A_VA,        0x016573e0
    /* External return targets resolved via linker script (R_AARCH64_JUMP26 -> exact PC-relative b):
     *   RET_YUV_EPILOGUE  = 0x02d45580
     *   RET_GRID_EPILOGUE = 0x023d36a8
     *   RET_MK_CONT       = 0x023d5c54
     */

/* ============================================================================
 * SLICE A (0x016573e0..0x01657600, max 544 B):
 *   resolve_og_dsq, compute_vp, compact lookup tables, 32-bit literal pool
 * ============================================================================ */
    .section .text.slice_a, "ax", @progbits
    .balign 4
    .global resolve_og_dsq
    .global compute_vp

/*
 * resolve_og_dsq() — Lock-free, 0-DMA, 0-syscall resolver for live Open Gate & De-Squeeze state.
 *   Clobbers: x9..x15, flags
 *   Returns:
 *     w9  = og_mode   (0=Off 16:9, 1=4K 3:2, 2=5.7K 3:2, 3=6.9K 2.4:1, 4=5.7K 2.4:1, 5=4K 2.4:1)
 *     w10 = dsq_state (0=Off, 1..5=1.33x..2.0x H, 6..10=1.33x..2.0x V)
 *     x11 = runtime appFw.so load base
 */
resolve_og_dsq:
    adr     x11, resolve_og_dsq
    ldr     w12, .L_slice_a_va          /* 0x016573e0 */
    sub     x11, x11, x12               /* x11 = appfw_base (0 ADRP!) */
    mov     w9,  #0                     /* og_mode = 0 */
    mov     w10, #0                     /* dsq_state = 0 */

    /* 1. Locate libmpr.so via EAGER R_AARCH64_GLOB_DAT @ appFw+0x05b5e5d0 (mpr+0x003d6a78) */
    ldr     w12, .L_got_mpr_off         /* 0x05b5e5d0 */
    ldr     x12, [x11, x12]             /* x12 = libmpr_base + 0x003d6a78 */
    ldr     w13, .L_mpr_sym_off         /* 0x003d6a78 */
    cmp     x12, x13
    b.lo    .L_check_dsq
    sub     x12, x12, x13               /* x12 = libmpr_base */
    tst     x12, #0xfff                 /* must be 4KB page-aligned */
    b.ne    .L_check_dsq
    ldr     w13, [x12]                  /* verify ELF magic 0x464c457f */
    ldr     w14, .L_elf_magic
    cmp     w13, w14
    b.ne    .L_check_dsq

    /* Read OG_MODE_REG_LM @ libmpr_base + 0x00459f00 (always mapped RW in .bss tail page) */
    ldr     w13, .L_og_reg_off          /* 0x00459f00 */
    ldr     w13, [x12, x13]
    cbz     w13, .L_single_og           /* 0 -> cold-boot multi OR single-mode profile */
    lsr     w14, w13, #16
    movz    w15, #0x4f47                /* 'OG' magic prefix */
    cmp     w14, w15
    b.ne    .L_check_dsq
    and     w13, w13, #0xffff
    cmp     w13, #5
    csel    w9,  w13, wzr, ls           /* og_mode = (idx <= 5) ? idx : 0 */
    b       .L_check_dsq

.L_single_og:
    /* Single-mode OG profiles & cold-boot multi default: check libmpr RX fingerprints */
    ldr     w13, .L_mpr_safe_off        /* 0x002e4720: stock 0, patched in 4k/5.7k/6.9k/multi */
    ldr     w13, [x12, x13]
    cbnz    w13, .L_set_og1
    ldr     w13, .L_mpr_proxy_off       /* 0x0021f284: stock 0x52810e06, patched in proxy OG */
    ldr     w13, [x12, x13]
    ldr     w14, .L_mpr_proxy_stock     /* 0x52810e06 */
    cmp     w13, w14
    b.eq    .L_check_dsq
.L_set_og1:
    mov     w9,  #1                     /* 3:2 Open Gate active (matches lcdfill_c2_v2 + evffill_c2_v1) */

.L_check_dsq:
    /* 2. Read dsqmenu_c2_v2 cached_state (0..10) from leaf 0x5a10c08 + 0x70 = 0x5a10c78 */
    ldr     w12, .L_dsq_cond_off        /* 0x05a10c78 */
    ldr     x12, [x11, x12]             /* fn = leaf->cond_fn */
    sub     x13, x12, x11               /* unsigned delta from appfw_base */
    movz    w14, #0x0990, lsl #16       /* 0x09900000 (entire appFw.so RX+RW range) */
    cmp     x13, x14
    b.lo    .L_resolve_done             /* inside appFw.so -> stock (dsqmenu not loaded) */
    cmp     x12, #0x10, lsl #12         /* fn >= 0x10000? */
    b.lo    .L_resolve_done
    and     x12, x12, #0xfffffffffffff000 /* page-aligned struct hdr* */
    ldr     w13, [x12]                  /* hdr->magic */
    ldr     w14, .L_dsq_magic           /* 0x32515344 ('DSQ2') */
    cmp     w13, w14
    b.ne    .L_resolve_done
    ldr     x12, [x12, #0x10]           /* hdr->data */
    cmp     x12, #0x10, lsl #12         /* data >= 0x10000? */
    b.lo    .L_resolve_done
    ldr     w13, [x12, #0x3c]           /* data->cached_state (0..10) */
    cmp     w13, #10
    csel    w10, w13, wzr, ls
.L_resolve_done:
    ret

/*
 * compute_vp(w9=og_mode, w10=dsq_state, w8=panel)
 *   panel: 0 = LCD (1024:684 3:2), 1 = EVF (4:3), 2 = HDMI (16:9)
 *   Returns:
 *     w11 = x, w12 = y, w13 = w, w14 = h  (inside 640x480 virtual OSD canvas)
 *     w9  = n_eff, w10 = d_eff            (effective aspect height/width ratio for Diag+Square)
 *   Clobbers: w8..w15, x13, flags
 */
compute_vp:
    /* Base (n_base, d_base) from 6-entry table indexed by og_mode (w9 in 0..5) */
    adr     x13, .L_og_base_tbl
    add     x13, x13, w9,  uxtw #1
    ldrb    w11, [x13, #0]              /* n_base: 9 / 2 / 5 */
    ldrb    w12, [x13, #1]              /* d_base: 16 / 3 / 12 */

    /* Multiply by (mul_n, mul_d) from 11-entry DSQ table (w10 in 0..10) */
    adr     x13, .L_dsq_mul_tbl
    add     x13, x13, w10, uxtw #1
    ldrb    w14, [x13, #0]              /* mul_n */
    ldrb    w15, [x13, #1]              /* mul_d */
    mul     w9,  w11, w14               /* n_eff (<= 81) */
    mul     w10, w12, w15               /* d_eff (<= 144) */

    /* Physical panel aspect (pa_w, pa_h) from 3-entry halfword table (w8 in 0..2) */
    adr     x13, .L_panel_tbl
    add     x13, x13, w8,  uxtw #2
    ldrh    w11, [x13, #0]              /* pa_w: 1024 (LCD), 4 (EVF), 16 (HDMI) */
    ldrh    w12, [x13, #2]              /* pa_h:  684 (LCD), 3 (EVF),  9 (HDMI) */
    mul     w11, w11, w9                /* lhs = pa_w * n_eff */
    mul     w12, w12, w10               /* rhs = pa_h * d_eff */
    mov     w13, #640                   /* default w = 640 */
    mov     w14, #480                   /* default h = 480 */
    cmp     w12, w11                    /* rhs vs lhs */
    b.eq    .L_full_bleed
    b.lo    .L_pillarbox

    /* Letterbox (rhs > lhs): snap <= 1% match to full-bleed */
    sub     w15, w12, w11               /* diff = rhs - lhs */
    mov     w8,  #100
    mul     w8,  w15, w8
    cmp     w8,  w12
    b.ls    .L_full_bleed
    mul     w15, w14, w15               /* 480 * diff */
    add     w15, w15, w12, lsr #1       /* + (rhs >> 1) */
    lsl     w12, w12, #1                /* 2 * rhs */
    udiv    w12, w15, w12               /* vy */
    mov     w8,  #239
    cmp     w12, w8
    csel    w12, w8,  w12, hi           /* vy <= 239 */
    mov     w11, #0                     /* x = 0 */
    sub     w14, w14, w12, lsl #1       /* vh = 480 - 2 * vy */
    ret

.L_pillarbox:
    /* Pillarbox (lhs > rhs): snap <= 1% match to full-bleed */
    sub     w15, w11, w12               /* diff = lhs - rhs */
    mov     w8,  #100
    mul     w8,  w15, w8
    cmp     w8,  w11
    b.ls    .L_full_bleed
    mul     w15, w13, w15               /* 640 * diff */
    add     w15, w15, w11, lsr #1       /* + (lhs >> 1) */
    lsl     w11, w11, #1                /* 2 * lhs */
    udiv    w11, w15, w11               /* vx */
    mov     w8,  #319
    cmp     w11, w8
    csel    w11, w8,  w11, hi           /* vx <= 319 */
    mov     w12, #0                     /* y = 0 */
    sub     w13, w13, w11, lsl #1       /* vw = 640 - 2 * vx */
    ret

.L_full_bleed:
    mov     w11, #0
    mov     w12, #0
    ret

    .balign 4
.L_panel_tbl:
    /* 3 (u16 pa_w, u16 pa_h) physical panel aspect pairs (12 B) */
    .hword  1024, 684                   /* 0: Rear LCD (3:2 physical) */
    .hword  4,    3                     /* 1: OLED EVF (4:3 physical) */
    .hword  16,   9                     /* 2: HDMI Out (16:9 physical) */

.L_og_base_tbl:
    /* 6 (u8 n_base, u8 d_base) Open Gate aspect pairs (12 B) */
    .byte   9, 16                       /* 0: Off 16:9       */
    .byte   2, 3                        /* 1: 4K 3:2 OG      */
    .byte   2, 3                        /* 2: 5.7K 3:2 OG    */
    .byte   5, 12                       /* 3: 6.9K 2.4:1     */
    .byte   5, 12                       /* 4: 5.7K 2.4:1     */
    .byte   5, 12                       /* 5: 4K 2.4:1       */

.L_dsq_mul_tbl:
    /* 11 (u8 mul_n, u8 mul_d) pairs matching evffill_c2_v1 / dsqmenu_c2_v2 states 0..10 (22 B + 2 B pad) */
    .byte   1, 1                        /* 0: Off     */
    .byte   3, 4                        /* 1: 1.33x   */
    .byte   2, 3                        /* 2: 1.5x    */
    .byte   5, 8                        /* 3: 1.6x    */
    .byte   5, 9                        /* 4: 1.8x    */
    .byte   1, 2                        /* 5: 2.0x    */
    .byte   4, 3                        /* 6: 1.33x V */
    .byte   3, 2                        /* 7: 1.5x V  */
    .byte   8, 5                        /* 8: 1.6x V  */
    .byte   9, 5                        /* 9: 1.8x V  */
    .byte   2, 1                        /* 10: 2.0x V */
    .byte   0, 0                        /* 4B pad     */

    .balign 4
.L_slice_a_va:      .word SLICE_A_VA
.L_got_mpr_off:     .word 0x05b5e5d0
.L_mpr_sym_off:     .word 0x003d6a78
.L_elf_magic:       .word 0x464c457f
.L_og_reg_off:      .word 0x00459f00
.L_mpr_safe_off:    .word 0x002e4720
.L_mpr_proxy_off:   .word 0x0021f284
.L_mpr_proxy_stock: .word 0x52810e06
.L_dsq_cond_off:    .word 0x05a10c78
.L_dsq_magic:       .word 0x32515344


/* ============================================================================
 * SLICE B (0x01657c10..0x01657dd0, max 448 B):
 *   Hook 1 (hook_yuv_layout), Hook 2 (hook_grid_line), Hook 3 (hook_marker_display)
 * ============================================================================ */
    .section .text.slice_b, "ax", @progbits
    .balign 4
    .global hook_yuv_layout
    .global hook_grid_line
    .global hook_marker_display

/*
 * Hook 1 @ 0x02d4557c (model::get_yuv_layout_for_shooting, replaces `mov w0, #1`)
 *   Live on entry: x19=&x, x20=&y, x21=&w, x22=&h, w24=aspect1, w28=out_dev (0=LCD,1=EVF,2=HDMI),
 *                  [x29, #0x60]=sysmode. Epilogue @ 0x02d45580 reloads x19..x30 from stack.
 */
hook_yuv_layout:
    ldr     w9,  [x29, #0x60]           /* sysmode */
    cmp     w9,  #3                     /* STRICTLY REC_MOVIE == 3 ONLY (Stills 2 & Play 4/5/6 untouched!) */
    b.ne    .L_yuv_ret
    cmp     w24, #2                     /* Movie 16:9-class aspect only */
    b.ne    .L_yuv_ret
    cmp     w28, #2                     /* 0=LCD, 1=EVF, 2=HDMI */
    b.hi    .L_yuv_ret
    bl      resolve_og_dsq
    orr     w12, w9,  w10
    cbz     w12, .L_yuv_ret             /* Mode 0 + DSQ Off -> 100% bit-for-bit stock! */
    mov     w8,  w28
    bl      compute_vp
    strh    w11, [x19]
    strh    w12, [x20]
    strh    w13, [x21]
    strh    w14, [x22]
.L_yuv_ret:
    mov     w0,  #1
    b       RET_YUV_EPILOGUE

/*
 * Hook 2 @ 0x023d3aa8 (translator_grid_line::translate, replaces `str w1, [x19, #0x50]`)
 *   Live on entry: w1 (stored to [x19,#0x50]), x19=param_t*, x20=model_snapshot*.
 *   Epilogue @ 0x023d36a8 reloads x19..x30 from stack.
 *   STRICT LICENSE GUARD: grid_type ([x19,#0x30]) MUST be 1..4 (stock free grids ONLY; NEVER 5..8!).
 */
hook_grid_line:
    str     w1,  [x19, #0x50]           /* replaced stock instruction */
    ldr     w9,  [x19, #0x30]           /* grid_type: 0=Off, 1..4=free stock, 5..8=PAID Custom */
    sub     w9,  w9,  #1
    cmp     w9,  #3
    b.hi    .L_gl_ret                   /* 0 or 5..8 -> exit immediately (0 touch to paid Custom Grids!) */
    ldr     w9,  [x20, #0x100]          /* is_movie_mode == 1? */
    cmp     w9,  #1
    b.ne    .L_gl_ret                   /* Stills -> 100% untouched stock! */
    bl      resolve_og_dsq
    orr     w12, w9,  w10
    cbz     w12, .L_gl_ret              /* Mode 0 + DSQ Off -> 100% bit-for-bit stock! */
    ldr     w8,  [x20, #0x1e0]          /* PRM_display_output: 0=EVF, 1=LCD, 2=HDMI */
    cmp     w8,  #2
    b.hi    .L_gl_ret
    b.eq    .L_gl_vp
    eor     w8,  w8,  #1                /* 0(EVF)->1, 1(LCD)->0 */
.L_gl_vp:
    bl      compute_vp
    stp     w11, w12, [x19, #0x40]      /* param->x, param->y */
    stp     w13, w14, [x19, #0x48]      /* param->w, param->h */

    /* Select matching native ROM Diag+Square aspect_id (0x0375e3a8) from (d_eff=w10, n_eff=w9) */
    adr     x11, .L_aid_tbl
    mov     w12, #6
    mov     w15, #10                    /* default >= 2.60:1 -> aspect_id 10 (2.0x DSQ) */
.L_aid_loop:
    ldrb    w13, [x11], #1              /* mul_d */
    ldrb    w14, [x11], #1              /* mul_n */
    ldrb    w8,  [x11], #1              /* aspect_id */
    mul     w13, w10, w13               /* d_eff * mul_d */
    mul     w14, w9,  w14               /* n_eff * mul_n */
    cmp     w13, w14
    b.lo    .L_aid_hit
    subs    w12, w12, #1
    b.ne    .L_aid_loop
    b       .L_aid_store
.L_aid_hit:
    mov     w15, w8
.L_aid_store:
    str     w15, [x19, #0x34]           /* param->aspect_id */
.L_gl_ret:
    b       RET_GRID_EPILOGUE

/*
 * Hook 3 @ 0x023d5c50 (translator_marker_display::translate, replaces `str w0, [x19, #0x3c]`)
 *   Live on entry: w0 (stored to [x19,#0x3c]), x19=param_t*, x20=model_snapshot*.
 *   Continues at 0x023d5c54; epilogue @ 0x023d5c64 reloads x19..x30 from stack.
 */
hook_marker_display:
    str     w0,  [x19, #0x3c]           /* replaced stock instruction */
    bl      resolve_og_dsq              /* w9=og_mode, w10=dsq_state, x11=appfw_base */
    ldr     w12, .L_sysmode_off         /* 0x07e5d428 */
    ldr     w12, [x11, x12]             /* *APPFW_SYSMODE_OFF */
    cmp     w12, #3                     /* STRICTLY REC_MOVIE == 3 ONLY */
    b.ne    .L_md_ret
    orr     w12, w9,  w10
    cbz     w12, .L_md_ret              /* Mode 0 + DSQ Off -> 100% bit-for-bit stock! */
    ldr     w8,  [x20, #0xc0]           /* PRM_display_output: 0=EVF, 1=LCD, 2=HDMI */
    cmp     w8,  #2
    b.hi    .L_md_ret
    b.eq    .L_md_hdmi
    eor     w8,  w8,  #1                /* 0(EVF)->1, 1(LCD)->0 */
    b       .L_md_vp
.L_md_hdmi:
    mov     w12, #1                     /* panel_aspect = 1 (16:9 HDMI) */
    str     w12, [x19, #0x50]
.L_md_vp:
    bl      compute_vp
    stp     w11, w12, [x19, #0x30]      /* param->x, param->y */
    stp     w13, w14, [x19, #0x38]      /* param->w, param->h */
.L_md_ret:
    b       RET_MK_CONT

    .balign 4
.L_aid_tbl:
    /* 6 (mul_d, mul_n, aspect_id) threshold triples: match if d_eff*mul_d < n_eff*mul_n */
    .byte   6,  7,  0                   /* < 1.167 : 1:1    (aspect_id 0) */
    .byte   12, 17, 2                   /* < 1.417 : 4:3    (aspect_id 2) */
    .byte   11, 18, 1                   /* < 1.636 : 3:2    (aspect_id 1 -> Modes 1-2 3:2 OG!) */
    .byte   25, 46, 4                   /* < 1.840 : 16:9   (aspect_id 4) */
    .byte   20, 43, 5                   /* < 2.150 : 17:9   (aspect_id 5) */
    .byte   5,  13, 8                   /* < 2.600 : 2.35:1 (aspect_id 8 -> Modes 3-5 2.4:1 CinemaScope!) */
    .byte   0,  0                       /* 4B pad */

    .balign 4
.L_sysmode_off:     .word 0x07e5d428
