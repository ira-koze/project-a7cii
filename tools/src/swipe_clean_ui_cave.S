/*
 * swipe_clean_ui_cave.S — Wave 32.3 / v33.2 Round 3B: Smart Progressive Horizontal Touch-Swipe Clean UI
 *                         (`swipe_clean_ui_c2_v1`, Levels 18/19/20, appFw.so)
 *
 * Strictly inside appFw.so free dead .rela.dyn gap 0x01655500..0x016559FF (<= 1280 B max).
 * Strictly Volatile RAM-Only: 0 NAND, 0 NVRAM (0x02E06CC0/0x02E068CC/0x02506FF0/0x02506218 +
 * 0x017937FC/0x01793BB4 osd_transfer_sender::hideCpWidget async IPC 0x8280074D: 0 NVRAM!),
 * 0 paid licenses, 0 ADRP, 0 LSE, 0 FP/SIMD, 0 SVC, 0 BL.
 */
.text
.balign 4

.equ CAVE_VA_IMM,            0x01655500
.equ SWCU_MAGIC,             0x55435753  /* 'SWCU' */
.equ XPAN_MAGIC,             0x4E415058  /* 'XPAN' */
.equ UXMB_MAGIC,             0x424D5855  /* 'UXMB' */

.equ XPAN_LEAF_AVAIL_OFF,    (0x05A31D60 + 0xA8)
.equ APPFW_DSB_GOT_OFF,      0x05B884E0
.equ APPFW_DSB_OFF,          0x05C1EFE0
.equ APPFW_SYSMODE_OFF,      0x07E5D428  /* +0x000: system_mode, +0x228: guard_0x183 */
.equ APPFW_SW_RIGHT_OFF,     0x07E72E48  /* +0x000: sw_right_cfg, +0x020: sw_left_cfg */
.equ APPFW_DISP_MON_OFF,     0x07E76C90  /* +0x000: Unified (PRM 0x930), +0x0E0: Stills (0x937), +0x1C0: Movie (0x93E) */
.equ APPFW_ICON_LEFT_OFF,    0x07EF5E28  /* +0x000: left_vis, +0x020: right_vis */

.equ APPFW_PRM_LOCK_OFF,     0x02E06CC0  /* unlock = lock - 0x3F4 (0x02E068CC) */
.equ APPFW_PRM_NOTIFY_FF0,   0x02506FF0  /* notify_218 = ff0 - 0xDD8 (0x02506218) */
.equ APPFW_CPW_INST_OFF,     0x017937FC  /* osd_transfer_sender::getInstance(), hideCpWidget = +0x3B8 (0x01793BB4) */

.equ PRM_ID_DISP_MON,        0x0930
.equ PRM_ID_DISP_STILL_MON,  0x0937
.equ PRM_ID_DISP_MOVIE_MON,  0x093E
.equ DISP_NO_INFO,           1
.equ DISP_MON_OFF,           6

.equ XPAN_SAVED_DISP_OFF,    0x0114
.equ XPAN_SWIPE_MUTE_OFF,    0x0FE4
.equ XPAN_SWIPE_OV_OFF,      0x0FE8
.equ XPAN_SWIPE_CNT_OFF,     0x0FEC

.equ UX_SRC_SWIPE,           32
.equ UX_ACCENT_TEAL,         1
.equ UX_ACCENT_SLATE,        4
.equ UX_HINT_DUR_MS,         1400

.global cave_start
.global cave_code_start
.global cave_code_end
.global tramp_hide_right
.global tramp_hide_left
.global tramp_show_right
.global tramp_show_left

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

swipe_common:
    /* 1. Compute appFw_base PIC (0 ADRP) -> x12 */
    adr     x10, cave_start
    ldr     w11, lit_cave_va
    sub     x12, x10, x11

    /* 2. LiveView Guard (sm in {2,3}) + guard_0x183 != 1; pack (sm==3) in w17[10] */
    ldr     w11, lit_sysmode_off
    add     x13, x12, x11
    ldr     w9, [x13]
    sub     w10, w9, #2
    cmp     w10, #1
    b.hi    .Lpass_stock
    ldr     w9, [x13, #0x228]
    cmp     w9, #1
    b.eq    .Lpass_stock
    orr     w17, w17, w10, lsl #10

    /* 3. Lock-free xpan_stills_c2_v1 peer discovery + UXMB v1 validation */
    ldr     w11, lit_xpan_avail_off
    ldr     x13, [x12, x11]
    cmp     x13, #0x10, lsl #12
    b.lo    .Lpass_stock
    sub     x14, x13, x12
    lsr     x14, x14, #26
    cbz     x14, .Lpass_stock
    and     x14, x13, #~0xfff
    ldp     w9, w10, [x14, #0x00]
    ldr     w11, lit_xpan_magic
    cmp     w9, w11
    ccmp    w10, #1, #0, eq
    b.ne    .Lpass_stock
    ldp     x9, x15, [x14, #0x08]
    cmp     x9, x12
    b.ne    .Lpass_stock
    ldr     w9, [x14, #0x18]
    add     x9, x14, x9
    cmp     x9, x13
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

    /* Compute ONCE: x13 = &PRM 0x0930, x10 = &PRM 0x0937/0x093E, w11 = nibble shift (0=Stills, 4=Movie) */
    ldr     w9, lit_disp_mon_off
    add     x13, x12, x9
    lsr     w11, w17, #8
    add     x10, x13, #0xe0
    cbz     w11, .Ldisp_ok
    add     x10, x10, #0xe0
.Ldisp_ok:
    tbnz    w17, #1, .Lhandle_show

/* ==================== HIDE PATH (0=HIDE_RIGHT, 1=HIDE_LEFT) ==================== */
    /* Check BOTH unified PRM 0x0930 AND mode-specific PRM 0x0937/0x093E! */
    ldr     w9, [x13]
    cmp     w9, #DISP_NO_INFO
    ccmp    w9, #DISP_MON_OFF, #4, ne
    b.ne    .Lh_disp_vis
    ldr     w9, [x10]
    cmp     w9, #DISP_NO_INFO
    ccmp    w9, #DISP_MON_OFF, #4, ne
    b.eq    .Lh_chk_touch

.Lh_disp_vis:
    /* Sony DISP shooting icons visible -> save (cur_disp+1) & switch BOTH 0x0930 + 0x0937/0x093E to NO_INFO + hideCpWidget(1)! */
    and     w9, w9, #7
    add     w9, w9, #1
    lsl     w9, w9, w11
    mov     w16, #0x0f
    lsl     w16, w16, w11
    add     x10, x15, #XPAN_SAVED_DISP_OFF
    ldr     w11, [x10]
    bic     w11, w11, w16
    orr     w11, w11, w9
    stlr    w11, [x10]

    mov     w9, #DISP_NO_INFO
    adr     x16, .Lh_nat_vis_set
    b       volatile_set_disp_mode

.Lh_chk_touch:
    ldr     w11, lit_icon_left_off
    add     x13, x12, x11
    ldr     w10, [x13, #0x00]       /* left_vis  */
    ldr     w9,  [x13, #0x20]       /* right_vis */
    ldr     w11, lit_sw_right_off
    add     x13, x12, x11
    ldr     w16, [x13, #0x00]       /* sw_right_cfg */
    ldr     w11, [x13, #0x20]       /* sw_left_cfg */
    tst     w17, #1
    csel    w13, w10, w9,  ne
    csel    w10, w9,  w10, ne
    csel    w11, w16, w11, ne
    cmp     w13, #1
    b.eq    .Lh_nat_vis_set
    cmp     w11, #1
    ccmp    w10, #1, #0, eq
    cset    w16, eq
    b       .Lh_common
.Lh_nat_vis_set:
    mov     w16, #1
.Lh_common:
    add     x13, x15, #XPAN_SWIPE_MUTE_OFF
    ldar    w9, [x13]
    ldr     w10, [x15, #XPAN_SWIPE_OV_OFF]
    mov     w11, #UX_ACCENT_SLATE
    cbnz    w16, .Lh_vis_fin
    cbnz    w9, .Lconsume
    cbz     w10, .Lconsume
    mov     w9, #1
    stlr    w9, [x13]
    adr     x10, str_clean
    adr     x16, .Lconsume
    b       ux_publish_and_wake
.Lh_vis_fin:
    cbnz    w9, .Lpass_stock
    cbz     w10, .Lpass_stock
    adr     x10, str_again
    adr     x16, .Lpass_stock
    b       ux_publish_and_wake

/* ==================== SHOW PATH (2=SHOW_RIGHT, 3=SHOW_LEFT) ==================== */
.Lhandle_show:
    add     x16, x15, #XPAN_SWIPE_MUTE_OFF
    ldar    w9, [x16]
    cbz     w9, .Lshow_restore_sony

    /* In Full Clean View: 1st Swipe Left restores Cinema Lab overlays & blocks Sony icon restore */
    stlr    wzr, [x16]
    adr     x10, str_hud
    mov     w11, #UX_ACCENT_TEAL
    adr     x16, .Lconsume
    b       ux_publish_and_wake

.Lshow_restore_sony:
    add     x16, x15, #XPAN_SAVED_DISP_OFF
    ldar    w9, [x16]
    lsr     w15, w9, w11
    and     w15, w15, #0x0f
    cbz     w15, .Lpass_stock
    mov     w14, #0x0f
    lsl     w14, w14, w11
    bic     w9, w9, w14
    stlr    w9, [x16]
    ldr     w9, [x13]
    ldr     w10, [x10]
    cmp     w9, #DISP_NO_INFO
    ccmp    w10, #DISP_NO_INFO, #4, ne
    b.ne    .Lpass_stock
    sub     w9, w15, #1
    adr     x16, .Lpass_stock
    b       volatile_set_disp_mode

.Lconsume:
    mov     w0, #1
    ret

.Lpass_stock:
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

/*
 * Helper volatile_set_disp_mode (0 ADRP, 0 BL, 0 LSE, 0 FP/SIMD, 0 NVRAM, AAPCS64-safe):
 *   Updates BOTH unified PRM 0x0930 (0x07E76C90) AND mode-specific PRM 0x0937/0x093E (+0xE0/+0x1C0)
 *   + shadows + 0x02506FF0 + 0x02506218 notifications, AND calls osd_transfer_sender::hideCpWidget
 *   (0x017937FC / 0x01793BB4, async non-blocking OSAL IPC 0x8280074D) with 1 (NO_INFO) or 0 (restore)!
 *   In:  x12 = appFw_base, x13 = &PRM 0x0930, w9 = new_disp_val, w17[10] = (sm==3), x16 = ret_addr
 *   Preserves: x0..x7, x12, x14, x15, x16, x17, x18..x30, sp
 */
volatile_set_disp_mode:
    stp     x29, x30, [sp, #-0xa0]!
    mov     x29, sp
    stp     x0,  x1,  [sp, #0x10]
    stp     x2,  x3,  [sp, #0x20]
    stp     x4,  x5,  [sp, #0x30]
    stp     x6,  x7,  [sp, #0x40]
    stp     x12, x14, [sp, #0x50]
    stp     x15, x16, [sp, #0x60]
    stp     x17, x19, [sp, #0x70]
    stp     x20, x21, [sp, #0x80]

    mov     w10, #PRM_ID_DISP_STILL_MON
    tbz     w17, #10, .Lvdisp_idok
    add     w10, w10, #7            /* 0x093E (even; 0x0937 is odd!) */
.Lvdisp_idok:
    orr     w19, w9, w10, lsl #16   /* w19[7:0]=new_disp_val, w19[31:16]=mode_prm_id */

    ldr     w10, lit_prm_lock_off
    add     x20, x12, x10           /* PRM_LOCK (0x02E06CC0) */
    ldr     w10, lit_prm_ff0_off
    add     x21, x12, x10           /* PRM_FF0  (0x02506FF0) */

    ldr     w13, lit_prol_lock      /* 0xA9B97BFD */
    ldr     w11, [x20]
    ldr     w10, [x21]
    sub     w10, w10, #0x30, lsl #12
    cmp     w11, w13
    ccmp    w10, w13, #0, eq
    b.ne    .Lvdisp_cpw

    stp     xzr, xzr, [sp, #0x90]
    add     x0, sp, #0x90
    blr     x20                     /* PRM_LOCK */

    /* Write BOTH unified PRM 0x0930 + shadow AND mode PRM 0x0937/0x093E + shadow */
    ldr     x14, [sp, #0x50]
    ldr     w10, lit_disp_mon_off
    add     x14, x14, x10           /* &PRM 0x0930 */
    and     w9, w19, #0xff
    str     w9, [x14]
    ldr     x10, [x14, #0x10]
    cbz     x10, .Lvdisp_ns0
    str     w9, [x10]
.Lvdisp_ns0:
    add     x14, x14, #0xe0
    tbnz    w19, #16, .Lvdisp_m1    /* bit 16 == 1 for 0x0937 (Stills), 0 for 0x093E (Movie) */
    add     x14, x14, #0xe0
.Lvdisp_m1:
    str     w9, [x14]
    ldr     x10, [x14, #0x10]
    cbz     x10, .Lvdisp_ns1
    str     w9, [x10]
.Lvdisp_ns1:
    mov     w0, #PRM_ID_DISP_MON
    blr     x21                     /* PRM_FF0(0x930) */
    lsr     w0, w19, #16
    blr     x21                     /* PRM_FF0(0x937/0x93E) */

    add     x0, sp, #0x90
    sub     x9, x20, #0x3f4
    blr     x9                      /* PRM_UNLOCK before 0x02506218! */

    sub     x21, x21, #0xdd8        /* PRM_218 (0x02506218) */
    mov     w0, #PRM_ID_DISP_MON
    blr     x21
    lsr     w0, w19, #16
    blr     x21

.Lvdisp_cpw:
    /* Hide (1) / Show (0) CP hardware widgets (Shutter/F-stop/ISO bar) via async osd_transfer_sender! */
    ldr     x12, [sp, #0x50]
    ldr     w10, lit_cpw_inst_off
    add     x20, x12, x10           /* 0x017937FC getInstance (0xA9BD7BFD) */
    add     x21, x20, #0x3b8        /* 0x01793BB4 hideCpWidget (0xA9BE7BFD) */
    ldr     w13, lit_prol_lock
    add     w13, w13, #0x40, lsl #12
    ldr     w11, [x20]
    cmp     w11, w13
    b.ne    .Lvdisp_out
    blr     x20                     /* x0 = osd_transfer_sender* */
    cbz     x0, .Lvdisp_out
    and     w1, w19, #0xff
    cmp     w1, #DISP_NO_INFO
    cset    w1, eq                  /* 1 = HIDE CP widgets on Stage-1 NO_INFO, 0 = SHOW on restore! */
    blr     x21

.Lvdisp_out:
    ldp     x20, x21, [sp, #0x80]
    ldp     x17, x19, [sp, #0x70]
    ldp     x15, x16, [sp, #0x60]
    ldp     x12, x14, [sp, #0x50]
    ldp     x6,  x7,  [sp, #0x40]
    ldp     x4,  x5,  [sp, #0x30]
    ldp     x2,  x3,  [sp, #0x20]
    ldp     x0,  x1,  [sp, #0x10]
    ldp     x29, x30, [sp], #0xa0
    ret     x16

/*
 * Helper ux_publish_and_wake (0 stack, 0 ADRP, 0 LSE, bumps swipe_events @ x15+0xFEC):
 *   In: x12 = appFw_base, x14 = ux_bus, x15 = xpan_data, x10 = msg_ptr, w11 = accent, x16 = ret_addr
 */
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
    ret     x16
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
lit_sw_right_off:    .word APPFW_SW_RIGHT_OFF
lit_disp_mon_off:    .word APPFW_DISP_MON_OFF
lit_icon_left_off:   .word APPFW_ICON_LEFT_OFF
lit_prm_lock_off:    .word APPFW_PRM_LOCK_OFF
lit_prm_ff0_off:     .word APPFW_PRM_NOTIFY_FF0
lit_cpw_inst_off:    .word APPFW_CPW_INST_OFF
lit_prol_lock:       .word 0xA9B97BFD

str_again:           .asciz "SONY OFF \xC2\xB7 SWIPE 2X"
str_clean:           .asciz "CLEAN VIEW \xC2\xB7 SWIPE SHOW"
str_hud:             .asciz "HUD ON \xC2\xB7 SWIPE SONY"
.balign 4
