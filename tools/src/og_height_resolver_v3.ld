ENTRY(og_tramp_enc1)
libmpr_ret_enc1  = 0x0d2ccc;
libmpr_ret_enc2  = 0x0d2fac;
libmpr_ret_track = 0x21f2fc;
SECTIONS {
    . = 0x2e4700;
    .text : {
        KEEP(*(.text.og_tramp_enc1))
        KEEP(*(.text.og_tramp_enc2))
        KEEP(*(.text.og_tramp_track))
        *(.text*)
    }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
