/*
 * cineei_stubs_v3.ld — Linker script for Sony a7C II Ver. 2.01 appFw.so RX cave
 * Primary cave: 0x1656900 .. 0x1656aff (512 B; disjoint from big6_home_v1 @ 0x1656800)
 * Note: build_cineei_v3.py appends the 2 wire-ISO trampolines (104 B) either right after
 * these stubs inside 0x1656900..0x1656aff if total <= 512 B, or in our secondary reserved
 * cave 0x1656060..0x16562ff (672 B) if > 512 B.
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
    KEEP(*(.text.ce_baseiso_val))
    . = ALIGN(4);
    KEEP(*(.text.ce_baseiso))
    . = ALIGN(4);
    KEEP(*(.text.ce_eiquick_val))
    . = ALIGN(4);
    KEEP(*(.text.ce_eilow_val))
    . = ALIGN(4);
    KEEP(*(.text.ce_eihigh_val))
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
  ASSERT(ADDR(.text) + SIZEOF(.text) <= 0x1656b00, "FATAL: cineei_stubs_v3 cave overflow!")
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
