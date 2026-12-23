/*
 * cineei_stubs_v1.ld — Linker script for Sony a7C II Ver. 2.01 appFw.so RX cave
 * Cave allocation: 0x1656900 .. 0x1656aff (512 B; disjoint from big6_home_v1 @ 0x1656800)
 */

SECTIONS {
  . = 0x1656900;
  .text : {
    KEEP(*(.text.ce_highbase))
    . = ALIGN(4);
    KEEP(*(.text.ce_thresh))
    . = ALIGN(4);
    KEEP(*(.text.ce_logshoot))
    . = ALIGN(4);
    KEEP(*(.text.ce_baseiso))
    . = ALIGN(4);
    KEEP(*(.text.ce_eiquick))
    . = ALIGN(4);
    KEEP(*(.text.ce_eilow))
    . = ALIGN(4);
    KEEP(*(.text.ce_eihigh))
    *(.text*)
    . = ALIGN(8);
    *(.rodata*)
  }
  .data : { *(.data*) }
  .bss  : { *(.bss*) *(COMMON) }
  ASSERT(SIZEOF(.data) == 0, "FATAL: mutable .data forbidden in r-xp code cave!")
  ASSERT(SIZEOF(.bss)  == 0, "FATAL: mutable .bss forbidden in r-xp code cave!")
  ASSERT(ADDR(.text) + SIZEOF(.text) <= 0x1656b00, "FATAL: cineei_stubs_v1 cave overflow!")
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
