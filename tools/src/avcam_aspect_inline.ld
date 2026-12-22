AV_RET2 = 0x23c650; AV_RET6 = 0x23c6cc;
SECTIONS { . = 0x23c688; .text : { *(.text.inline) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }
