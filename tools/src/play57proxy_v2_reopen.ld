ENTRY(reopen_rw_base)

/* libmpr.so AArch64 PLT & return addresses (a7C II Ver 2.01) for Cave 2 (0x09be00..0x09c340) */
PROVIDE(send_dec_stop = 0x07ece0);
PROVIDE(send_dec_open = 0x080d60);
PROVIDE(send_mr_stop  = 0x081480);
PROVIDE(send_mr_start = 0x07e080);
PROVIDE(mp_callback   = 0x080ab0);
PROVIDE(proc_int_stop = 0x07f4c0);
PROVIDE(update_mp_state = 0x080d30);

PROVIDE(playpb_cont   = 0x0fffd8);
PROVIDE(playpb_upd    = 0x0fffdc);
PROVIDE(decstop_cont  = 0x102df4);
PROVIDE(decstop_close = 0x102e00);
PROVIDE(decopen_cmp_cont  = 0x103744);
PROVIDE(decopen_cmp_start = 0x103748);

PROVIDE(mpr_str_assign_cstr = 0x0808c0);

/* Cave 1 entrypoints (verified by build_play57proxy_v2.py against play57proxy_v2.elf!) */
PROVIDE(mpr_publish_pb_aspect = 0x2e4ac0);
PROVIDE(mp4_probe_video       = 0x2e4c80);

SECTIONS {
    . = 0x09be00;
    .text : {
        *(.text.reopen)
        *(.text*)
        *(.rodata*)
    }
    .data : { *(.data*) }
    .bss  : { *(.bss*) *(COMMON) }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.ARM*) }
}

ASSERT(SIZEOF(.data) == 0, "play57proxy_v2_reopen cave must have 0 bytes of .data")
ASSERT(SIZEOF(.bss)  == 0, "play57proxy_v2_reopen cave must have 0 bytes of .bss")
ASSERT(ADDR(.text) + SIZEOF(.text) <= 0x09c340, "play57proxy_v2_reopen cave exceeds 0x09c340")
