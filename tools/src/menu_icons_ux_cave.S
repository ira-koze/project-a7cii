/*
 * menu_icons_ux_cave.S — Wave 33/41 AP RX Cave Trampolines for `menu_icons_ux_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 Cortex-A53
 * Cave VA: 0x01655C00..0x01655DFF (512 B budget inside .rela.dyn tail)
 *
 * Strictly 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD, 0 SVC, 0 NVRAM, 100% ASLR-safe:
 *   1. tramp_get_item_icon (hooked from appFw+0x01B638FC `MenuDataMgr::getItemIconId`):
 *        Validates LEAF_VA+0xA8 (0x05A980C0) -> pb_block magic=='UXER' & e_icon_hook!=0,
 *        calls uxer_hook_get_item_icon(mid=w1). Non-zero return -> crisp 70x60 Cinema Lab
 *        icon ID returned directly! Zero return -> executes stock prologue & jumps to 0x01B63900.
 *   2. tramp_iso_event (hooked from appFw+0x01E79E88 `bl #0x01791c38`):
 *        Fast-path filters to 0x02010000..0x021FFFFF (key/func events) -> validates pb_block
 *        -> enters uxer_hook_iso_event(x1) if event is ISO_ON (0x0216003E), C2/DELETE_ON
 *        (0x02030001), active NATV card (data + 0x0840 natv.card.seq != 0), OR active
 *        Cinema Command Deck (data + 0x0B20 deck_open != 0)!
 *        Strictly 0 collision with arcade_optin @ 0x0179A20C & 0 regression to 2x ISO.
 */
    .text
    .align 2

    .global cave_start
    .global cave_code_start
    .global cave_code_end
    .global tramp_get_item_icon
    .global tramp_iso_event

cave_start:
    .word 0x52455855            /* 'UXER' magic */
    .word 0x00000001            /* ABI version 1 */

cave_code_start:

/* =========================================================================
 * Trampoline 1: MenuDataMgr::getItemIconId(this=x0, mid=w1) @ 0x01B638FC
 * ========================================================================= */
tramp_get_item_icon:
    cbz     w1, .Licon_stock
    cmp     w1, #0x500
    b.hs    .Licon_stock

    stp     x29, x30, [sp, #-0x20]!
    stp     x0,  x1,  [sp, #0x10]

    /* Compute x9 = appFw_base PC-relatively (0 ADRP!) */
    adr     x9, cave_start
    movz    x10, #0x5C00
    movk    x10, #0x0165, lsl #16
    sub     x9, x9, x10

    /* Load fn_va = *(u64*)(appFw_base + LEAF_VA(0x05A98018) + 0xA8 = 0x05A980C0) */
    movz    x10, #0x80C0
    movk    x10, #0x05A9, lsl #16
    ldr     x11, [x9, x10]
    cmp     x11, #0x40
    b.ls    .Licon_restore
    sub     x11, x11, #0x40     /* x11 = pb_block */
    tst     x11, #0xFFF
    b.ne    .Licon_restore

    /* Verify pb_block hdr: magic == 'UXER', version == 1, base == appFw_base */
    ldr     w12, [x11, #0]
    movz    w13, #0x5855
    movk    w13, #0x5245, lsl #16
    cmp     w12, w13
    b.ne    .Licon_restore
    ldr     w12, [x11, #4]
    cmp     w12, #1
    b.ne    .Licon_restore
    ldr     x12, [x11, #8]
    cmp     x12, x9
    b.ne    .Licon_restore

    /* Load hdr.e_icon_hook (+0x30) and invoke uxer_hook_get_item_icon(w0 = mid) */
    ldr     w12, [x11, #0x30]
    cbz     w12, .Licon_restore
    add     x12, x11, w12, uxtw
    mov     w0, w1
    blr     x12
    cbz     w0, .Licon_restore

    /* Non-zero curated 70x60 icon ID returned directly to caller! */
    ldp     x29, x30, [sp], #0x20
    ret

.Licon_restore:
    ldp     x0,  x1,  [sp, #0x10]
    ldp     x29, x30, [sp], #0x20
.Licon_stock:
    stp     x29, x30, [sp, #-0x30]!     /* Stock instruction @ 0x01B638FC */
    b       target_icon_cont            /* -> appFw+0x01B63900 */

/* =========================================================================
 * Trampoline 2: EventDispatcher bl #0x01791c38 @ 0x01E79E88 (x1 = ev_ptr)
 * ========================================================================= */
tramp_iso_event:
    cbz     x1, .Liso_stock
    ldr     w9, [x1, #8]                /* *(u32*)(ev_ptr + 8) = logical event ID */
    /* Fast range check: 0x02010000 <= w9 < 0x02200000 covers all TACT/WHEEL/FUNC/ISO/MENU/DEL events */
    movz    w10, #0x0201, lsl #16
    sub     w10, w9, w10
    movz    w11, #0x001F, lsl #16
    cmp     w10, w11
    b.hs    .Liso_stock

    stp     x29, x30, [sp, #-0x20]!
    stp     x0,  x1,  [sp, #0x10]

    /* Compute x14 = appFw_base PC-relatively (0 ADRP!) */
    adr     x14, cave_start
    movz    x10, #0x5C00
    movk    x10, #0x0165, lsl #16
    sub     x14, x14, x10

    /* Load fn_va = *(u64*)(appFw_base + 0x05A980C0) */
    movz    x10, #0x80C0
    movk    x10, #0x05A9, lsl #16
    ldr     x11, [x14, x10]
    cmp     x11, #0x40
    b.ls    .Liso_restore
    sub     x11, x11, #0x40
    tst     x11, #0xFFF
    b.ne    .Liso_restore

    /* Verify pb_block hdr: magic == 'UXER', version == 1, base == appFw_base */
    ldr     w12, [x11, #0]
    movz    w13, #0x5855
    movk    w13, #0x5245, lsl #16
    cmp     w12, w13
    b.ne    .Liso_restore
    ldr     w12, [x11, #4]
    cmp     w12, #1
    b.ne    .Liso_restore
    ldr     x12, [x11, #8]
    cmp     x12, x14
    b.ne    .Liso_restore

    /* Enter hook if event is ISO_ON (0x0216003E) OR C2/DELETE_ON (0x02030001);
     * else enter ONLY if natv.card.seq (+0x840) != 0 OR deck_open (+0xB20) != 0! */
    movz    w10, #0x003E
    movk    w10, #0x0216, lsl #16
    cmp     w9, w10
    b.eq    .Liso_do_call
    movz    w10, #0x0001
    movk    w10, #0x0203, lsl #16
    cmp     w9, w10
    b.eq    .Liso_do_call
    ldr     x12, [x11, #0x10]           /* x12 = hdr.data (4 KB RW page) */
    cbz     x12, .Liso_restore
    ldr     w13, [x12, #0x840]          /* data + 0x0800 (natv) + 0x0040 (card.seq) */
    cbnz    w13, .Liso_do_call
    ldr     w13, [x12, #0xB20]          /* data + 0x0B20 (deck_open) */
    cbz     w13, .Liso_restore

.Liso_do_call:
    /* Load hdr.e_iso_hook (+0x38) and invoke uxer_hook_iso_event(x0 = ev_ptr) */
    ldr     w12, [x11, #0x38]
    cbz     w12, .Liso_restore
    add     x12, x11, w12, uxtw
    mov     x0, x1
    blr     x12

.Liso_restore:
    ldp     x0,  x1,  [sp, #0x10]
    ldp     x29, x30, [sp], #0x20
.Liso_stock:
    b       target_iso_stock            /* -> appFw+0x01791C38 */

cave_code_end:
