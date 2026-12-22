ENTRY(cp_split880_entry)
SECTIONS {
    . = 0x00c2f490;
    .text : {
        KEEP(*(.text.entry))
        *(.text*)
        *(.rodata*)
    }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.ARM.*) }
}
