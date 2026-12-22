ENTRY(mpr_publish_pb_aspect)

/* libmpr.so AArch64 PLT & return addresses (a7C II Ver 2.01) */
PROVIDE(mpr_fsys_stat       = 0x07bd00);
PROVIDE(mpr_fsys_open       = 0x07cdc0);
PROVIDE(mpr_fsys_seek       = 0x07f550);
PROVIDE(mpr_fsys_read       = 0x07eb30);
PROVIDE(mpr_fsys_close      = 0x07e150);
PROVIDE(mpr_str_assign      = 0x07d180);
PROVIDE(mpr_str_assign_cstr = 0x0808c0);

PROVIDE(execopen_pass       = 0x1159c0);
PROVIDE(execopen_cont       = 0x11598c);

PROVIDE(prof_ret_w3         = 0x221e20);
PROVIDE(prof_ret_422        = 0x22225c);
PROVIDE(prof_ret_420        = 0x2222a0);

PROVIDE(convlib_4k          = 0x10cac8);
PROVIDE(convlib_cont        = 0x10c9c0);
PROVIDE(cmpres_w_cont       = 0x1811b0);
PROVIDE(szenum_w_cont       = 0x21ead8);
PROVIDE(xavckey1_w_cont     = 0x241ec8);
PROVIDE(xavckey2_w_cont     = 0x241fa8);
PROVIDE(xavckey3_w_cont     = 0x2421a4);

SECTIONS {
    . = 0x2e4ac0;
    .text : {
        *(.text.entry)
        *(.text*)
        *(.rodata*)
    }
    .data : { *(.data*) }
    .bss  : { *(.bss*) *(COMMON) }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.ARM*) }
}

ASSERT(SIZEOF(.data) == 0, "play57proxy_v2 cave must have 0 bytes of .data")
ASSERT(SIZEOF(.bss)  == 0, "play57proxy_v2 cave must have 0 bytes of .bss")
ASSERT(ADDR(.text) + SIZEOF(.text) <= 0x2e5000, "play57proxy_v2 cave exceeds 0x2e5000")
