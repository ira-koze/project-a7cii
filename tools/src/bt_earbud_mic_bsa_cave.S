/*
 * bt_earbud_mic_bsa_cave.S — Wave 36 Approach B AArch64 Sidecar Cave for Ver. 2.01 `bsa_server`
 *
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01 `bsa_server`, non-PIE ET_EXEC @ 0x00400000, ZERO ASLR)
 * Dead Cave Range : uipc_sv_sco_* @ 0x0040C424..0x0040CAE0 (1,724 B max)
 * Dead .bss Slot  : uipc_sv_sco_cb @ 0x0065AFE8 (holds mapped `/tmp_bt/sco_rx.shm` pointer)
 *
 * Strictly ARMv8.0-A Pure General-Purpose PIC:
 *   - 0 ADRP (uses PC-relative LDR literal + ADR only — runnable at 0x0040C424 AND in QEMU!)
 *   - 0 ARMv8.1 LSE (uses ARMv8.0 LDAR/STLR)
 *   - 0 FP / NEON instructions
 */
    .text
    .align 2

    .equ SHM_MAGIC,             0x000
    .equ SHM_ACTIVE,            0x008
    .equ SHM_TEARDOWN_REQ,      0x00c
    .equ SHM_RX_WP,             0x010
    .equ SHM_RX_RP,             0x014
    .equ SHM_RX_DROPS,          0x018
    .equ SHM_TX_KA_EN,          0x01c
    .equ SHM_TX_PKTS,           0x020
    .equ SHM_RX_PKTS,           0x024
    .equ SHM_SCO_HANDLE,        0x028
    .equ SHM_SYNC_SEQ,          0x02c
    .equ SHM_SYNC_STATUS,       0x030
    .equ SHM_SYNC_LINK_TYPE,    0x031
    .equ SHM_SYNC_TX_INT,       0x032
    .equ SHM_SYNC_AIR_MODE,     0x033
    .equ SHM_SYNC_RX_LEN,       0x034
    .equ SHM_SYNC_HDL,          0x036
    .equ SHM_SYNC_BD,           0x038
    .equ SHM_AUTO_ACCEPT,       0x03e
    .equ SHM_TX_H2_SEQ,         0x03f
    .equ SHM_DISC_SEQ,          0x040
    .equ SHM_DISC_HDL,          0x044
    .equ SHM_DISC_REASON,       0x046
    .equ SHM_EVT_CNT,           0x048
    .equ SHM_DB_TICKS,          0x04c
    .equ SHM_CMD_SEQ,           0x050
    .equ SHM_CMD_ACK,           0x054
    .equ SHM_CMD_OP,            0x058
    .equ SHM_CMD_RESULT,        0x05c
    .equ SHM_CMD_VSC_OP,        0x060
    .equ SHM_CMD_LEN,           0x062
    .equ SHM_CMD_BD,            0x064
    .equ SHM_CMD_TRANS,         0x06a
    .equ SHM_CMD_PAYLOAD,       0x070
    .equ SHM_TX_SILENCE,        0x0b0
    .equ SHM_ACCEPT_TPL,        0x0f0
    .equ SHM_RING_BASE,         0x200
    .equ SHM_TOTAL_BYTES,       16384

    .equ SYS_OPENAT,            56
    .equ SYS_CLOSE,             57
    .equ SYS_MUNMAP,            215
    .equ SYS_MMAP,              222
    .equ AT_FDCWD,              -100

/* =========================================================================
 * ENTRY 1: btemic_cave_sco_rx (pinned at cave + 0x00 = 0x0040C424)
 *   Entered from btu_task @ 0x0047E180: b.eq btemic_cave_sco_rx
 *   x19 = BT_HDR* p_msg
 * ========================================================================= */
    .section .text.0sco_rx, "ax"
    .global btemic_cave_sco_rx
    .type   btemic_cave_sco_rx, %function
btemic_cave_sco_rx:
    stp     x29, x30, [sp, #-0x30]!
    mov     x29, sp
    stp     x20, x21, [sp, #0x10]
    stp     x22, x23, [sp, #0x20]

    bl      btemic_cave_get_shm_fast
    cbz     x0, .Lrx_free
    mov     x20, x0

    ldr     w1, [x20, #SHM_ACTIVE]
    cbz     w1, .Lrx_free

    ldrh    w2, [x19, #4]
    add     x21, x19, #8
    add     x21, x21, x2

    ldrh    w22, [x21, #0]
    ldrb    w23, [x21, #2]

    ldr     w3, [x20, #SHM_RX_WP]
    add     x4, x20, #SHM_RX_RP
    ldar    w4, [x4]
    sub     w5, w3, w4
    cmp     w5, #128
    b.hs    .Lrx_drop

    and     w6, w3, #127
    mov     w7, #80
    umull   x6, w6, w7
    add     x8, x20, #SHM_RING_BASE
    add     x8, x8, x6

    mrs     x9, cntvct_el0
    str     x9, [x8, #0x00]
    strh    w22, [x8, #0x08]
    strb    w23, [x8, #0x0a]
    strb    wzr, [x8, #0x0b]
    str     w3, [x8, #0x0c]

    cmp     w23, #64
    mov     w10, #64
    csel    w10, w23, w10, ls
    add     x11, x21, #3
    add     x12, x8, #0x10
    mov     x13, #0
.Lrx_cpy:
    cmp     w13, w10
    b.hs    .Lrx_cpy_done
    ldrb    w14, [x11, x13]
    strb    w14, [x12, x13]
    add     x13, x13, #1
    b       .Lrx_cpy
.Lrx_cpy_done:
    add     w3, w3, #1
    add     x4, x20, #SHM_RX_WP
    stlr    w3, [x4]
    b       .Lrx_cnt

.Lrx_drop:
    ldr     w3, [x20, #SHM_RX_DROPS]
    add     w3, w3, #1
    str     w3, [x20, #SHM_RX_DROPS]

.Lrx_cnt:
    ldr     w3, [x20, #SHM_RX_PKTS]
    add     w3, w3, #1
    str     w3, [x20, #SHM_RX_PKTS]

    ldr     w1, [x20, #SHM_TX_KA_EN]
    cbz     w1, .Lrx_free
    ldr     w2, [x20, #SHM_SCO_HANDLE]
    cmp     w2, #0x1000
    b.hs    .Lrx_free

    mov     w22, w1
    mov     w23, w2
    mov     w0, #6
    ldr     x9, .Lcfg_gki_getpoolbuf
    blr     x9
    cbz     x0, .Lrx_free
    mov     x21, x0

    str     xzr, [x21]
    mov     w1, #63
    strh    w1, [x21, #2]
    strh    w23, [x21, #8]
    mov     w1, #60
    strb    w1, [x21, #10]

    add     x11, x20, #SHM_TX_SILENCE
    add     x12, x21, #11
    mov     x13, #0
.Ltx_cpy:
    cmp     w13, #60
    b.hs    .Ltx_cpy_done
    ldrb    w14, [x11, x13]
    strb    w14, [x12, x13]
    add     x13, x13, #1
    b       .Ltx_cpy
.Ltx_cpy_done:
    cmp     w22, #1
    b.ne    .Ltx_send
    ldrb    w4, [x20, #SHM_TX_H2_SEQ]
    and     x5, x4, #3
    adr     x6, .Lh2_seq_tbl
    ldrb    w7, [x6, x5]
    strb    w7, [x21, #12]
    add     w4, w4, #1
    and     w4, w4, #3
    strb    w4, [x20, #SHM_TX_H2_SEQ]

.Ltx_send:
    mov     x0, x21
    mov     w1, #0x2200
    ldr     x9, .Lcfg_bte_hcisu_send
    blr     x9
    ldr     w3, [x20, #SHM_TX_PKTS]
    add     w3, w3, #1
    str     w3, [x20, #SHM_TX_PKTS]

.Lrx_free:
    mov     x0, x19
    ldr     x9, .Lcfg_gki_freebuf
    blr     x9

    ldp     x22, x23, [sp, #0x20]
    ldp     x20, x21, [sp, #0x10]
    ldp     x29, x30, [sp], #0x30

    ldr     x9, .Lcfg_va_sco_rx_ret
    cbz     x9, .Lrx_test_ret
    br      x9
.Lrx_test_ret:
    ret
    .size btemic_cave_sco_rx, . - btemic_cave_sco_rx

/* =========================================================================
 * ENTRY 2: btemic_cave_evt_tap
 *   Hooked at 0x0047CC78 (btu_hcif_process_event prologue): b btemic_cave_evt_tap
 * ========================================================================= */
    .section .text.1evt_tap, "ax"
    .align 2
    .global btemic_cave_evt_tap
    .type   btemic_cave_evt_tap, %function
btemic_cave_evt_tap:
    ldrh    w9, [x1, #4]
    add     x10, x1, #8
    add     x10, x10, x9
    ldrb    w11, [x10, #0]
    cmp     w11, #0x2c
    b.eq    .Levt_slow
    cmp     w11, #0x04
    b.eq    .Levt_slow
    cmp     w11, #0x05
    b.eq    .Levt_slow

.Levt_passthrough:
    ldr     x16, .Lcfg_va_evt_stock_cont
    cbz     x16, .Levt_test_pass
    stp     x29, x30, [sp, #-0x80]!
    br      x16
.Levt_test_pass:
    mov     w0, #0xBEEF
    ret

.Levt_slow:
    stp     x29, x30, [sp, #-0x30]!
    mov     x29, sp
    stp     x0, x1, [sp, #0x10]
    stp     x19, x20, [sp, #0x20]
    mov     x19, x10

    bl      btemic_cave_get_shm_fast
    cbz     x0, .Levt_restore_pass
    mov     x20, x0
    ldr     w2, [x20, #SHM_ACTIVE]
    cbz     w2, .Levt_restore_pass

    ldrb    w3, [x19, #0]
    ldrb    w4, [x19, #1]

    cmp     w3, #0x2c
    b.ne    .Levt_chk_04
    cmp     w4, #17
    b.lo    .Levt_handled

    ldrb    w5, [x19, #2]
    strb    w5, [x20, #SHM_SYNC_STATUS]
    ldrb    w6, [x19, #3]
    ldrb    w7, [x19, #4]
    orr     w6, w6, w7, lsl #8
    and     w6, w6, #0x0fff
    strh    w6, [x20, #SHM_SYNC_HDL]
    mov     w8, #0xffff
    cmp     w5, #0
    csel    w8, w6, w8, eq
    str     w8, [x20, #SHM_SCO_HANDLE]

    mov     x9, #0
.L2c_bd:
    cmp     x9, #6
    b.hs    .L2c_bd_done
    add     x11, x19, #5
    ldrb    w12, [x11, x9]
    add     x13, x20, #SHM_SYNC_BD
    strb    w12, [x13, x9]
    add     x9, x9, #1
    b       .L2c_bd
.L2c_bd_done:
    ldrb    w5, [x19, #11]
    strb    w5, [x20, #SHM_SYNC_LINK_TYPE]
    ldrb    w5, [x19, #12]
    strb    w5, [x20, #SHM_SYNC_TX_INT]
    ldrb    w6, [x19, #14]
    ldrb    w7, [x19, #15]
    orr     w6, w6, w7, lsl #8
    strh    w6, [x20, #SHM_SYNC_RX_LEN]
    ldrb    w5, [x19, #18]
    strb    w5, [x20, #SHM_SYNC_AIR_MODE]

    ldr     w5, [x20, #SHM_SYNC_SEQ]
    add     w5, w5, #1
    add     x6, x20, #SHM_SYNC_SEQ
    stlr    w5, [x6]
    b       .Levt_handled

.Levt_chk_04:
    cmp     w3, #0x04
    b.ne    .Levt_chk_05
    cmp     w4, #10
    b.lo    .Levt_restore_pass
    ldrb    w5, [x19, #11]
    cmp     w5, #1
    b.eq    .Levt_restore_pass

    ldrb    w6, [x20, #SHM_AUTO_ACCEPT]
    cbz     w6, .Levt_restore_pass
    add     x7, x20, #SHM_ACCEPT_TPL
    ldrb    w8, [x7, #2]
    cbz     w8, .Levt_restore_pass
    add     w8, w8, #3
    cmp     w8, #72
    b.hi    .Levt_restore_pass

    mov     w0, #2
    ldr     x9, .Lcfg_gki_getpoolbuf
    blr     x9
    cbz     x0, .Levt_handled
    add     x7, x20, #SHM_ACCEPT_TPL
    ldrb    w8, [x7, #2]
    add     w8, w8, #3
    str     xzr, [x0]
    strh    w8, [x0, #2]
    add     x11, x0, #8
    mov     x12, #0
.L04_cpy:
    cmp     w12, w8
    b.hs    .L04_bd
    ldrb    w13, [x7, x12]
    strb    w13, [x11, x12]
    add     x12, x12, #1
    b       .L04_cpy
.L04_bd:
    mov     x12, #0
.L04_bd_loop:
    cmp     x12, #6
    b.hs    .L04_send
    add     x13, x19, #2
    ldrb    w14, [x13, x12]
    add     x15, x11, #3
    strb    w14, [x15, x12]
    add     x12, x12, #1
    b       .L04_bd_loop
.L04_send:
    mov     x1, x0
    mov     w0, #0
    ldr     x9, .Lcfg_btu_hcif_send
    blr     x9
    b       .Levt_handled

.Levt_chk_05:
    cmp     w4, #4
    b.lo    .Levt_restore_pass
    ldrb    w5, [x19, #3]
    ldrb    w6, [x19, #4]
    orr     w5, w5, w6, lsl #8
    and     w5, w5, #0x0fff
    ldr     w7, [x20, #SHM_SCO_HANDLE]
    cmp     w5, w7
    b.ne    .Levt_restore_pass

    strh    w5, [x20, #SHM_DISC_HDL]
    ldrb    w8, [x19, #5]
    strb    w8, [x20, #SHM_DISC_REASON]
    mov     w9, #0xffff
    str     w9, [x20, #SHM_SCO_HANDLE]
    ldr     w10, [x20, #SHM_DISC_SEQ]
    add     w10, w10, #1
    add     x11, x20, #SHM_DISC_SEQ
    stlr    w10, [x11]

.Levt_handled:
    ldr     w5, [x20, #SHM_EVT_CNT]
    add     w5, w5, #1
    str     w5, [x20, #SHM_EVT_CNT]
    ldp     x19, x20, [sp, #0x20]
    ldp     x0, x1, [sp, #0x10]
    ldp     x29, x30, [sp], #0x30
    mov     w0, #0
    ret

.Levt_restore_pass:
    ldp     x19, x20, [sp, #0x20]
    ldp     x0, x1, [sp, #0x10]
    ldp     x29, x30, [sp], #0x30
    b       .Levt_passthrough
    .size btemic_cave_evt_tap, . - btemic_cave_evt_tap

/* =========================================================================
 * ENTRY 3: btemic_cave_doorbell
 *   Hooked at 0x0047E108 (btu_task `bl GKI_wait`): bl btemic_cave_doorbell
 * ========================================================================= */
    .section .text.2doorbell, "ax"
    .align 2
    .global btemic_cave_doorbell
    .type   btemic_cave_doorbell, %function
btemic_cave_doorbell:
    stp     x29, x30, [sp, #-0x30]!
    mov     x29, sp
    stp     x19, x20, [sp, #0x10]
    stp     x21, x22, [sp, #0x20]

    mov     w1, #2
    ldr     x9, .Lcfg_gki_wait
    blr     x9
    mov     w19, w0

    bl      btemic_cave_get_shm_or_map
    cbz     x0, .Ldb_ret
    mov     x20, x0

    ldr     w1, [x20, #SHM_DB_TICKS]
    add     w1, w1, #1
    str     w1, [x20, #SHM_DB_TICKS]

    add     x2, x20, #SHM_TEARDOWN_REQ
    ldar    w2, [x2]
    cbz     w2, .Ldb_chk_cmd

    ldr     x3, .Lcfg_shm_ptr_slot
    str     xzr, [x3]
    ldr     w4, [x20, #SHM_CMD_SEQ]
    add     x5, x20, #SHM_CMD_ACK
    stlr    w4, [x5]

    ldr     x6, .Lcfg_flags
    tbnz    x6, #0, .Ldb_ret
    mov     x0, x20
    mov     x1, #SHM_TOTAL_BYTES
    mov     x8, #SYS_MUNMAP
    svc     #0
    b       .Ldb_ret

.Ldb_chk_cmd:
    add     x2, x20, #SHM_CMD_SEQ
    ldar    w21, [x2]
    ldr     w22, [x20, #SHM_CMD_ACK]
    cmp     w21, w22
    b.eq    .Ldb_ret

    ldr     w3, [x20, #SHM_CMD_OP]
    cmp     w3, #1
    b.eq    .Ldb_vsc
    cmp     w3, #2
    b.eq    .Ldb_raw_hci
    cmp     w3, #3
    b.eq    .Ldb_get_hdl
    b       .Ldb_ack

.Ldb_vsc:
    ldrh    w0, [x20, #SHM_CMD_VSC_OP]
    ldrh    w1, [x20, #SHM_CMD_LEN]
    add     x2, x20, #SHM_CMD_PAYLOAD
    mov     x3, #0
    ldr     x9, .Lcfg_btm_vsc
    blr     x9
    str     w0, [x20, #SHM_CMD_RESULT]
    b       .Ldb_ack

.Ldb_raw_hci:
    ldrh    w22, [x20, #SHM_CMD_LEN]
    cbz     w22, .Ldb_ack
    cmp     w22, #64
    b.hi    .Ldb_ack
    mov     w0, #2
    ldr     x9, .Lcfg_gki_getpoolbuf
    blr     x9
    cbz     x0, .Ldb_ack
    str     xzr, [x0]
    strh    w22, [x0, #2]
    add     x11, x20, #SHM_CMD_PAYLOAD
    add     x12, x0, #8
    mov     x13, #0
.Ldb_cpy:
    cmp     w13, w22
    b.hs    .Ldb_send_hci
    ldrb    w14, [x11, x13]
    strb    w14, [x12, x13]
    add     x13, x13, #1
    b       .Ldb_cpy
.Ldb_send_hci:
    mov     x1, x0
    mov     w0, #0
    ldr     x9, .Lcfg_btu_hcif_send
    blr     x9
    mov     w0, #1
    str     w0, [x20, #SHM_CMD_RESULT]
    b       .Ldb_ack

.Ldb_get_hdl:
    add     x0, x20, #SHM_CMD_BD
    ldrb    w1, [x20, #SHM_CMD_TRANS]
    ldr     x9, .Lcfg_btm_get_handle
    blr     x9
    str     w0, [x20, #SHM_CMD_RESULT]

.Ldb_ack:
    add     x5, x20, #SHM_CMD_ACK
    stlr    w21, [x5]

.Ldb_ret:
    mov     w0, w19
    ldp     x21, x22, [sp, #0x20]
    ldp     x19, x20, [sp, #0x10]
    ldp     x29, x30, [sp], #0x30
    ret
    .size btemic_cave_doorbell, . - btemic_cave_doorbell

/* =========================================================================
 * Internal Helpers & Literal Config Table (0 ADRP!)
 * ========================================================================= */
    .section .text.3helpers, "ax"
    .align 2
btemic_cave_get_shm_fast:
    ldr     x9, .Lcfg_shm_ptr_slot
    ldr     x0, [x9]
    cbz     x0, .Lgshm_none
    ldr     w1, [x0, #SHM_MAGIC]
    ldr     w2, .Lshm_magic_val
    cmp     w1, w2
    b.ne    .Lgshm_none
    ret
.Lgshm_none:
    mov     x0, #0
    ret

btemic_cave_get_shm_or_map:
    stp     x29, x30, [sp, #-0x20]!
    mov     x29, sp
    str     x19, [sp, #0x10]

    bl      btemic_cave_get_shm_fast
    cbnz    x0, .Lgom_done

    ldr     x6, .Lcfg_flags
    tbnz    x6, #0, .Lgom_fail

    mov     x0, #AT_FDCWD
    adr     x1, .Lshm_path
    mov     x2, #2
    mov     x3, #0
    mov     x8, #SYS_OPENAT
    svc     #0
    cmp     x0, #0
    b.lt    .Lgom_fail
    mov     x19, x0

    mov     x0, #0
    mov     x1, #SHM_TOTAL_BYTES
    mov     x2, #3
    mov     x3, #1
    mov     x4, x19
    mov     x5, #0
    mov     x8, #SYS_MMAP
    svc     #0
    mov     x9, x0

    mov     x0, x19
    mov     x8, #SYS_CLOSE
    svc     #0

    cmn     x9, #4095
    b.hi    .Lgom_fail
    cbz     x9, .Lgom_fail

    ldr     w1, [x9, #SHM_MAGIC]
    ldr     w2, .Lshm_magic_val
    cmp     w1, w2
    b.ne    .Lgom_unmap_fail

    ldr     x10, .Lcfg_shm_ptr_slot
    str     x9, [x10]
    mov     x0, x9
    b       .Lgom_done

.Lgom_unmap_fail:
    mov     x0, x9
    mov     x1, #SHM_TOTAL_BYTES
    mov     x8, #SYS_MUNMAP
    svc     #0
.Lgom_fail:
    mov     x0, #0
.Lgom_done:
    ldr     x19, [sp, #0x10]
    ldp     x29, x30, [sp], #0x20
    ret

    .section .rodata.cave, "a"
    .align 3
    .global btemic_cave_cfg
btemic_cave_cfg:
.Lcfg_shm_ptr_slot:     .quad 0x000000000065AFE8
.Lcfg_gki_getpoolbuf:   .quad 0x0000000000402FF4
.Lcfg_gki_freebuf:      .quad 0x0000000000403170
.Lcfg_gki_wait:         .quad 0x0000000000404E14
.Lcfg_bte_hcisu_send:   .quad 0x00000000004B51FC
.Lcfg_btu_hcif_send:    .quad 0x000000000047C9F4
.Lcfg_btm_vsc:          .quad 0x000000000042D154
.Lcfg_btm_get_handle:   .quad 0x0000000000428D88
.Lcfg_va_sco_rx_ret:    .quad 0x000000000047E1F0
.Lcfg_va_evt_stock_cont:.quad 0x000000000047CC7C
.Lcfg_flags:            .quad 0x0000000000000000

.Lshm_magic_val:        .word 0x584F4353
.Lh2_seq_tbl:           .byte 0x08, 0x38, 0xC8, 0xF8
.Lshm_path:             .asciz "/tmp_bt/sco_rx.shm"
    .align 2
    .global btemic_cave_end
btemic_cave_end:
