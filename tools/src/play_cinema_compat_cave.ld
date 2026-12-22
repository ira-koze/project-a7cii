LIBMPR_PROF = 0x221df0;
LIBMPR_STRCPY = 0x07d180;
LIBMPR_LOGFN = 0x0fe4b0;
LIBMPR_CHGFN = 0x07ece0;
LIBMPR_QRET = 0x288524;
LIBMPR_VPCFN = 0x07c040;
SECTIONS { . = 0x9e4c8; .text.cave_a : { *(.text.cave_a) } . = 0x9ecd8; .text.cave_b : { *(.text.cave_b) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }
