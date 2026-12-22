/*
 * big6_home_v1.ld — Linker script for Sony a7C II Ver. 2.01 appFw.so RX cave
 * Cave allocation: 0x1656880 .. 0x16568ff (128 B; strictly disjoint from shutter v19, fx3_pack, precap_ui, cineei)
 */

SECTIONS {
  . = 0x1656880;
  .text : {
    KEEP(*(.text.big6_home))
    . = ALIGN(4);
    KEEP(*(.text.big6_swipe))
    *(.text*)
    . = ALIGN(8);
    *(.rodata*)
  }
  .data : { *(.data*) }
  .bss  : { *(.bss*) *(COMMON) }
  ASSERT(SIZEOF(.data) == 0, "FATAL: mutable .data forbidden in r-xp code cave!")
  ASSERT(SIZEOF(.bss)  == 0, "FATAL: mutable .bss forbidden in r-xp code cave!")
  ASSERT(ADDR(.text) + SIZEOF(.text) <= 0x1656900, "FATAL: big6_home_v1 cave overflow!")
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
