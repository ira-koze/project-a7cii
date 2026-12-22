ENTRY(og_tramp_enc1)
libmpr_og_mode_reg = 0x459f00;
libmpr_ret_enc1    = 0x0d2ccc;
libmpr_ret_enc2    = 0x0d2fac;
libmpr_ret_track   = 0x21f2fc;
libmpr_ret_elst    = 0x11e424;
libmpr_stsd_accept = 0x2208bc;
libmpr_stsd_reject = 0x22082c;
libmpr_prof_accept = 0x222488;
libmpr_prof_reject = 0x222448;
SECTIONS {
    . = 0x2e4700;
    .text : {
        KEEP(*(.text.og_tramp_enc1))
        KEEP(*(.text.og_tramp_enc2))
        KEEP(*(.text.og_tramp_track))
        KEEP(*(.text.og_tramp_elst))
        KEEP(*(.text.og_tramp_stsd_w))
        KEEP(*(.text.og_tramp_prof_w))
        *(.text*)
    }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
