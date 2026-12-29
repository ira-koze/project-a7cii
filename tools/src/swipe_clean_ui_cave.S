/*
 * swipe_clean_ui_cave.S — Wave 40: Smart Progressive Horizontal Touch-Swipe Clean UI
 *                         (`swipe_clean_ui_c2_v1`, Levels 18/19/20, appFw.so)
 *
 * Strictly inside appFw.so free dead .rela.dyn gap 0x01654C00..0x016553FF (<= 2048 B max, strictly below arcade_optin @ 0x01655400).
 * Strictly Volatile RAM-Only: 0 NAND, 0 NVRAM!
 *   - Updates ALL 5 synchronized Sony LiveView Monitor DISP PRMs (Ver. 2.01 verified):
 *       0x0F3B (0x07E81B50), 0x3552/0x3553 (0x0802B428/+0x28), 0x0930 (0x07E76C90),
 *       0x0937/0x093E (0x07E76D70/+0xE0), 0x1A61 (0x07EDA5C0, Sony 0x02D99664 table [1,3,5,4,6,7])
 *     + BOTH touch-icon PRMs 0x22F4 (0x07EF5E28) & 0x22F5 (0x07EF5E48) regardless of sw_*_cfg!
 *   - Writes ONLY [+0x00], [+0x08], *[+0x10] (NEVER clobbering [+0x18] PrmMeta flags!),
 *     notifies PRM_FF0 (0x02506FF0) + PRM_218 (0x02506218) + PROP_FLUSH (0x024CB494, sync
 *     UI widget broadcast, 0 NVRAM!) + osd_transfer_sender::hideCpWidget (0x017937FC/+0x3B8).
 *   - 0 paid licenses, 0 ADRP, 0 LSE, 0 FP/SIMD, 0 SVC, 0 BL.
 */
.text
.balign 4

.equ CAVE_VA_IMM,            0x01654C00
.equ SWCU_MAGIC,             0x55435753  /* 'SWCU' */
.equ XPAN_MAGIC,             0x4E415058  /* 'XPAN' */
.equ UXMB_MAGIC,             0x424D5855  /* 'UXMB' */

.equ XPAN_LEAF_AVAIL_OFF,    (0x05A31D60 + 0xA8)
.equ APPFW_DSB_GOT_OFF,      0x05B884E0
.equ APPFW_DSB_OFF,          0x05C1EFE0
.equ APPFW_SYSMODE_OFF,      0x07E5D428  /* +0x000: system_mode, +0x228: guard_0x183 */

.equ APPFW_PRM_LOCK_OFF,     0x02E06CC0  /* unlock = lock - 0x3F4 (0x02E068CC) */
.equ APPFW_PRM_NOTIFY_FF0,   0x02506FF0  /* notify_218 = ff0 - 0xDD8 (0x02506218) */
.equ APPFW_PROP_FLUSH_OFF,   0x024CB494  /* synchronous observer broadcast (0 NVRAM!) */
.equ APPFW_CPW_INST_OFF,     0x017937FC  /* getInstance(), hideCpWidget = +0x3B8 */

.equ DISP_NO_INFO,           1
.equ XPAN_SAVED_DISP_OFF,    0x0114      /* [3:0]=Stills, [7:4]=Movie, bit8=left_icon, bit9=right_icon */
.equ XPAN_SWIPE_MUTE_OFF,    0x0FE4
.equ XPAN_SWIPE_OV_OFF,      0x0FE8
.equ XPAN_SWIPE_CNT_OFF,     0x0FEC

.equ UX_SRC_SWIPE,           32
.equ UX_ACCENT_TEAL,         1
.equ UX_ACCENT_SLATE,        4
.equ UX_HINT_DUR_MS,         1400
.equ EV_SHOW_LEFT_020F,      0x020F010A

.global cave_start
.global cave_code_start
.global cave_code_end
.global tramp_hide_right
.global tramp_hide_left
.global tramp_show_right
.global tramp_show_left
.global tramp_movie_020f

cave_start:
    .word   SWCU_MAGIC
    .word   0x00000001

cave_code_start:
tramp_hide_right:
    mov     w17, #0
    b       swipe_common
tramp_hide_left:
    mov     w17, #1
    b       swipe_common
tramp_show_right:
    mov     w17, #2
    b       swipe_common
tramp_show_left:
    mov     w17, #3
    b       swipe_common

/* Movie (scr0132_0002), S&Q (scr0132_0003) & EVF (scr7151_0002) shared 0x01AC66F0
 * base-controller 0x020F0000 dispatch @ 0x01AC6A7C (frame=[sp,#0x30], x19=this, x1=&ev, w2=ev_id) */
tramp_movie_020f:
    ldr     w9, lit_ev_020f010a
    sub     w9, w2, w9
    cmp     w9, #3
    b.hi    .Lpass_base_020f
    adr     x10, tbl_020f_map
    ldrb    w17, [x10, w9, uxtw]
    orr     w17, w17, #0x8000

swipe_common:
    /* 1. PIC appFw_base -> x12 (0 ADRP) */
    adr     x10, cave_start
    ldr     w11, lit_cave_va
    sub     x12, x10, x11

    /* 2. LiveView Guard (sm in {2,3}) + guard_0x183 != 1; w17[10] = (sm==3) */
    ldr     w11, lit_sysmode_off
    add     x13, x12, x11
    ldr     w9, [x13]
    sub     w10, w9, #2
    ldr     w9, [x13, #0x228]
    cmp     w9, #1
    ccmp    w10, #1, #2, ne
    b.hi    .Lpass_stock
    orr     w17, w17, w10, lsl #10

    /* 3. Lock-free xpan_stills_c2_v1 peer discovery + UXMB v1 validation */
    ldr     w11, lit_xpan_avail_off
    ldr     x13, [x12, x11]
    sub     x14, x13, x12
    lsr     x14, x14, #26
    cmp     x13, #0x10, lsl #12
    ccmp    x14, #0, #4, hs
    b.eq    .Lpass_stock
    and     x14, x13, #~0xfff
    ldp     w9, w10, [x14, #0x00]
    ldr     w11, lit_xpan_magic
    cmp     w9, w11
    ccmp    w10, #1, #0, eq
    b.ne    .Lpass_stock
    ldp     x9, x15, [x14, #0x08]
    cmp     x9, x12
    ldr     w9, [x14, #0x18]
    add     x9, x14, x9
    ccmp    x9, x13, #0, eq
    b.ne    .Lpass_stock
    cmp     x15, #0x10, lsl #12
    b.lo    .Lpass_stock
    tst     x15, #0xfff
    b.ne    .Lpass_stock
    ldp     w9, w10, [x14, #0x38]
    ldr     w11, lit_uxmb_magic
    cmp     w9, w11
    b.ne    .Lpass_stock
    cmp     w10, #0xec0
    b.hi    .Lpass_stock
    add     x14, x15, x10           /* x14 = struct ux_toast_bus * */

    /* x13 = &PRM 0x0F3B, x10 = &PRM 0x3552/0x3553, w11 = nibble shift (0=Stills, 4=Movie) */
    adr     x16, prm_tbl
    ldr     w9, [x16, #0]
    add     x13, x12, x9
    ldr     w9, [x16, #8]
    add     x10, x12, x9
    ubfx    w11, w17, #8, #3
    cbz     w11, .Ldisp_ok
    add     x10, x10, #0x28
.Ldisp_ok:
    tbnz    w17, #1, .Lhandle_show

/* ==================== HIDE PATH (0=HIDE_RIGHT, 1=HIDE_LEFT) ====================
 * w9 command word passed to volatile_set_disp_mode:
 *   [7:0]   = disp_val (or hide flag 0/1 when mask[4:0]==0)
 *   [12]    = touch_val (0=hide, 1=show)
 *   [15]    = is_movie (set inside helper from w17[10])
 *   [22:16] = 7-bit prm_tbl active mask (0x1F=5 DISP PRMs, 0x20=0x22F4, 0x40=0x22F5) */
    /* Snapshot BOTH touch icons (0x22F4 left, 0x22F5 right) -> w17[13:12] = live mask (0..3) */
    ldr     w9, [x16, #40]          /* prm_tbl[5].off = 0x07EF5E28 (&left_vis) */
    add     x16, x12, x9
    ldr     w9,  [x16, #0x00]
    ldr     w16, [x16, #0x20]
    and     w9,  w9,  #1
    and     w16, w16, #1
    orr     w9,  w9,  w16, lsl #1   /* bit0=left_vis, bit1=right_vis */
    orr     w17, w17, w9,  lsl #12  /* w17[13:12] = active touch icon mask */

    /* Check mode-specific 0x3552/0x3553 FIRST (saves true Movie/Stills DISP!), then unified 0x0F3B */
    mov     w16, #6
    sub     w16, w16, w11, lsr #2   /* Stills MON_OFF=6, Movie MON_OFF=5 */
    ldr     w9, [x10]
    cmp     w9, #DISP_NO_INFO
    ccmp    w9, w16, #4, ne
    b.ne    .Lh_disp_vis
    ldr     w9, [x13]
    cmp     w9, #DISP_NO_INFO
    ccmp    w9, w16, #4, ne
    b.ne    .Lh_disp_vis

    /* DISP already NO_INFO/MON_OFF: check if either touch icon is visible */
    ubfx    w16, w17, #12, #2
    cbz     w16, .Lh_stage2
    add     x13, x15, #XPAN_SAVED_DISP_OFF
    ldr     w11, [x13]
    orr     w11, w11, w16, lsl #8
    stlr    w11, [x13]
    mov     w9, #1                  /* hideCpWidget(1), DISP mask=0 */
    orr     w9, w9, w16, lsl #21    /* mask[6:5] = visible touch icon(s) -> hide(0) */
    b       .Lh_call_vis

.Lh_disp_vis:
    and     w9, w9, #7
    add     w9, w9, #1
    lsl     w9, w9, w11
    mov     w16, #0x0f
    lsl     w16, w16, w11
    add     x13, x15, #XPAN_SAVED_DISP_OFF
    ldr     w11, [x13]
    bic     w11, w11, w16
    orr     w11, w11, w9
    ubfx    w16, w17, #12, #2
    orr     w11, w11, w16, lsl #8
    stlr    w11, [x13]
    mov     w9, #0x1f0000           /* mask[4:0]=0x1F (all 5 DISP PRMs) */
    orr     w9, w9, #DISP_NO_INFO   /* val=1 (NO_INFO) + hideCpWidget(1) */
    orr     w9, w9, w16, lsl #21    /* mask[6:5] = visible touch icon(s) -> hide(0) */
.Lh_call_vis:
    adr     x16, .Lh_vis_fin
    b       volatile_set_disp_mode
.Lh_vis_fin:
    add     x13, x15, #XPAN_SWIPE_MUTE_OFF
    ldar    w9, [x13]
    cbnz    w9, .Lpass_stock
    /* Wave 41: Always offer Stage-2 Clean Glass Wipe even when XPAN_SWIPE_OV_OFF == 0! */
    adr     x10, str_again
    adr     x16, .Lpass_stock
    b       .Lu_slate
.Lh_stage2:
    add     x13, x15, #XPAN_SWIPE_MUTE_OFF
    ldar    w9, [x13]
    cbnz    w9, .Lconsume
    /* Wave 41: Allow Stage-2 Clean Glass (swipe_mute = 1) even with 0 Cinema Lab overlays! */
    mov     w9, #1
    stlr    w9, [x13]               /* w9=1: CPW-only hideCpWidget(1), mask=0 */
    adr     x16, .Lh_clean_toast
    b       volatile_set_disp_mode


/* ==================== SHOW PATH (2=SHOW_RIGHT, 3=SHOW_LEFT) ==================== */
.Lhandle_show:
    add     x16, x15, #XPAN_SWIPE_MUTE_OFF
    ldar    w9, [x16]
    cbz     w9, .Lshow_restore_sony

    stlr    wzr, [x16]
    adr     x10, str_hud
    mov     w11, #UX_ACCENT_TEAL
    adr     x16, .Lconsume
    b       ux_publish_and_wake

.Lshow_restore_sony:
    add     x16, x15, #XPAN_SAVED_DISP_OFF
    ldar    w9, [x16]
    ubfx    w14, w9, #8, #2         /* saved touch-icon restore mask */
    lsr     w15, w9, w11
    and     w15, w15, #0x0f
    orr     w17, w17, w14, lsl #12
    orr     w14, w14, w15
    cbz     w14, .Lshow_cpw_only
    mov     w14, #0x0f
    lsl     w14, w14, w11
    orr     w14, w14, #0x300
    bic     w9, w9, w14
    stlr    w9, [x16]
    cbz     w15, .Lshow_cpw_only
    ldr     w9, [x13]
    ldr     w14, [x10]
    cmp     w9, #DISP_NO_INFO
    ccmp    w14, #DISP_NO_INFO, #4, ne
    b.ne    .Lshow_cpw_only
    sub     w9, w15, #1
    orr     w9, w9, #0x1f0000
    b       .Lshow_touch_or
.Lshow_cpw_only:
    mov     w9, #0
.Lshow_touch_or:
    ubfx    w14, w17, #12, #2
    cbz     w14, .Lshow_go
    orr     w9, w9, w14, lsl #21
    orr     w9, w9, #0x1000         /* touch_val = 1 (SHOW) */
.Lshow_go:
    adr     x16, .Lpass_stock
    /* fall through into volatile_set_disp_mode */

volatile_set_disp_mode:
    stp     x29, x30, [sp, #-0xb0]!
    stp     x0,  x1,  [sp, #0x10]
    stp     x2,  x3,  [sp, #0x20]
    stp     x4,  x5,  [sp, #0x30]
    stp     x6,  x7,  [sp, #0x40]
    stp     x12, x14, [sp, #0x50]
    stp     x15, x16, [sp, #0x60]
    stp     x17, x19, [sp, #0x70]
    stp     x20, x21, [sp, #0x80]
    stp     x22, x23, [sp, #0x90]

    mov     x22, x12
    ubfx    w10, w17, #10, #1
    orr     w19, w9, w10, lsl #15
    lsr     w10, w19, #16
    cbz     w10, .Lvdisp_cpw

    ldr     w10, lit_prm_lock_off
    add     x20, x22, x10
    ldr     w10, lit_prm_ff0_off
    add     x21, x22, x10
    ldr     w13, lit_prol_lock
    ldr     w11, [x20]
    ldr     w10, [x21]
    sub     w10, w10, #0x30, lsl #12
    cmp     w11, w13
    ccmp    w10, w13, #0, eq
    b.ne    .Lvdisp_cpw

    stp     xzr, xzr, [sp, #0xa0]
    add     x0, sp, #0xa0
    blr     x20                     /* PRM_LOCK */

    mov     w23, #0                 /* pass 0 (bit3=0), idx 0..6 */
.Lv_loop:
    and     w15, w23, #7
    lsr     w10, w19, #16
    lsr     w10, w10, w15
    tbz     w10, #0, .Lv_next

    adr     x14, prm_tbl
    add     x14, x14, w15, uxtw #3
    ldr     w10, [x14, #0]
    ldrh    w0,  [x14, #4]
    ldrb    w11, [x14, #6]
    ldrb    w13, [x14, #7]
    tbz     w19, #15, .Lv_no_mv
    add     w10, w10, w11
    add     w0,  w0,  w13
.Lv_no_mv:
    tbnz    w23, #3, .Lv_call
    and     w9, w19, #0xff
    cmp     w15, #4
    b.lo    .Lv_wr
    b.eq    .Lv_map1a61
    ubfx    w9, w19, #12, #1
    b       .Lv_wr
.Lv_map1a61:
    mov     w11, #5
    cmp     w9, #5
    csel    w9, w9, w11, ls
    adr     x11, tbl_1a61
    ldrb    w9, [x11, w9, uxtw]
.Lv_wr:
    add     x13, x22, w10, uxtw
    str     w9, [x13, #0x00]
    str     w9, [x13, #0x08]
    ldr     x11, [x13, #0x10]
    cbz     x11, .Lv_call
    str     w9, [x11]
.Lv_call:
    blr     x21
.Lv_next:
    add     w23, w23, #1
    and     w15, w23, #7
    cmp     w15, #7
    b.lo    .Lv_loop

    tbnz    w23, #3, .Lv_flush
    add     x0, sp, #0xa0
    sub     x9, x20, #0x3f4
    blr     x9                      /* PRM_UNLOCK */
    sub     x21, x21, #0xdd8        /* PRM_218 */
    mov     w23, #8
    b       .Lv_loop

.Lv_flush:
    /* PROP_FLUSH (0x024CB494, prologue 0xA9BD7BFD) -> sync UI broadcast (0 NVRAM!) */
    ldr     w10, lit_prop_flush_off
    add     x20, x22, x10
    ldr     w13, lit_prol_lock
    add     w13, w13, #0x40, lsl #12
    ldr     w11, [x20]
    cmp     w11, w13
    b.ne    .Lvdisp_cpw
    blr     x20

.Lvdisp_cpw:
    ldr     w10, lit_cpw_inst_off
    add     x20, x22, x10
    add     x21, x20, #0x3b8
    ldr     w13, lit_prol_lock
    add     w13, w13, #0x40, lsl #12
    ldr     w11, [x20]
    cmp     w11, w13
    b.ne    .Lvdisp_out
    blr     x20
    cbz     x0, .Lvdisp_out
    and     w1, w19, #0xff
    cmp     w1, #DISP_NO_INFO
    cset    w1, eq
    blr     x21

.Lvdisp_out:
    ldp     x22, x23, [sp, #0x90]
    ldp     x20, x21, [sp, #0x80]
    ldp     x17, x19, [sp, #0x70]
    ldp     x15, x16, [sp, #0x60]
    ldp     x12, x14, [sp, #0x50]
    ldp     x6,  x7,  [sp, #0x40]
    ldp     x4,  x5,  [sp, #0x30]
    ldp     x2,  x3,  [sp, #0x20]
    ldp     x0,  x1,  [sp, #0x10]
    ldp     x29, x30, [sp], #0xb0
    ret     x16

.Lconsume:
    tbz     w17, #15, .Lconsume_direct
    ldr     x19, [sp, #0x10]
    ldp     x29, x30, [sp], #0x30
.Lconsume_direct:
    mov     w0, #1
    ret

.Lpass_stock:
    tbnz    w17, #15, .Lpass_base_020f
    stp     x29, x30, [sp, #-0x40]!
    and     w9, w17, #3
    adr     x10, .Lps_tbl
    add     x10, x10, x9, lsl #2
    br      x10
.Lps_tbl:
    b       target_hide_right_cont
    b       target_hide_left_cont
    b       target_show_right_cont
    b       target_show_left_cont

.Lpass_base_020f:
    ldr     x0, [x19, #0x80]
    cbz     x0, .Lbase_020f_null
    b       target_base_020f_cont
.Lbase_020f_null:
    ldr     x19, [sp, #0x10]
    mov     w0, #0
    ldp     x29, x30, [sp], #0x30
    ret

.Lh_clean_toast:
    adr     x10, str_clean
    adr     x16, .Lconsume
.Lu_slate:
    mov     w11, #UX_ACCENT_SLATE

ux_publish_and_wake:
    ldr     w9, [x15, #XPAN_SWIPE_CNT_OFF]
    add     w9, w9, #1
    str     w9, [x15, #XPAN_SWIPE_CNT_OFF]

    lsl     w11, w11, #16
    orr     w11, w11, #64
    add     x13, x14, #8
.Lu_spin:
    ldaxr   w9, [x13]
    cbnz    w9, .Lu_spn
    mov     w9, #1
    stlxr   w15, w9, [x13]
    cbz     w15, .Lu_locked
.Lu_spn:
    sub     w11, w11, #1
    tst     w11, #0xffff
    b.ne    .Lu_spin
    clrex
    b       .Lu_wake_only

.Lu_locked:
    lsr     w11, w11, #16
    ldr     w9, [x14, #0x0c]
    and     w15, w9, #3
    add     w15, w15, w15, lsl #3
    add     x13, x14, #0x20
    add     x13, x13, w15, uxtw #3

    stp     wzr, w11, [x13, #0x04]
    mov     w15, #UX_HINT_DUR_MS
    mov     w11, #UX_SRC_SWIPE
    stp     w15, w11, [x13, #0x0c]
    mov     w15, #1
    str     w15, [x13, #0x14]
    add     x15, x13, #0x18
.Lu_cpy:
    ldrb    w11, [x10], #1
    strb    w11, [x15], #1
    cbnz    w11, .Lu_cpy
    adds    w9, w9, #1
    cinc    w9, w9, eq
    str     w9, [x13]
    add     x15, x14, #0x0c
    stlr    w9, [x15]
    sub     x15, x15, #4
    stlr    wzr, [x15]

.Lu_wake_only:
    ldr     w11, lit_dsb_got_off
    ldr     x9, [x12, x11]
    ldr     w11, lit_dsb_off
    add     x13, x12, x11
    cmp     x9, x13
    b.ne    .Lu_ret
.Lu_cas:
    ldaxr   w9, [x13]
    sub     w10, w9, #2
    cmp     w10, #1
    b.hi    .Lu_clrex
    mov     w10, #1
    stlxr   w15, w10, [x13]
    cbnz    w15, .Lu_cas
.Lu_clrex:
    clrex
.Lu_ret:
    ret     x16

cave_code_end:
.balign 4
lit_cave_va:         .word CAVE_VA_IMM
lit_xpan_avail_off:  .word XPAN_LEAF_AVAIL_OFF
lit_xpan_magic:      .word XPAN_MAGIC
lit_uxmb_magic:      .word UXMB_MAGIC
lit_dsb_got_off:     .word APPFW_DSB_GOT_OFF
lit_dsb_off:         .word APPFW_DSB_OFF
lit_sysmode_off:     .word APPFW_SYSMODE_OFF
lit_prm_lock_off:    .word APPFW_PRM_LOCK_OFF
lit_prm_ff0_off:     .word APPFW_PRM_NOTIFY_FF0
lit_prop_flush_off:  .word APPFW_PROP_FLUSH_OFF
lit_cpw_inst_off:    .word APPFW_CPW_INST_OFF
lit_prol_lock:       .word 0xA9B97BFD
lit_ev_020f010a:     .word EV_SHOW_LEFT_020F

prm_tbl:
    .word 0x07E81B50; .hword 0x0F3B; .byte 0x00, 0x00
    .word 0x0802B428; .hword 0x3552; .byte 0x28, 0x01
    .word 0x07E76C90; .hword 0x0930; .byte 0x00, 0x00
    .word 0x07E76D70; .hword 0x0937; .byte 0xE0, 0x07
    .word 0x07EDA5C0; .hword 0x1A61; .byte 0x00, 0x00
    .word 0x07EF5E28; .hword 0x22F4; .byte 0x00, 0x00
    .word 0x07EF5E48; .hword 0x22F5; .byte 0x00, 0x00

tbl_1a61:            .byte 1, 3, 5, 4, 6, 7, 7, 7
tbl_020f_map:        .byte 3, 1, 2, 0
str_again:           .asciz "SONY OFF \xC2\xB7 SWIPE 2X"
str_clean:           .asciz "CLEAN VIEW \xC2\xB7 SWIPE SHOW"
str_hud:             .asciz "HUD ON \xC2\xB7 SWIPE SONY"
.balign 4
