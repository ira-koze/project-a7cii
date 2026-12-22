/*
 * cineei_stubs_v4.ld — Dual-cave linker script for Sony a7C II Ver. 2.01 appFw.so RX caves
 *   Cave 1: 0x1656900 .. 0x1656aff (512 B; owned by cineei)
 *   Cave 2: 0x1657700 .. 0x1657aff (1024 B; post-sleeper_pack free .rela.dyn RX cave, < 0x1657de0 .rela.plt)
 * ZERO .data, ZERO .bss, ZERO .rodata!
 */

SECTIONS {
  .text.cave1 0x1656900 : {
    KEEP(*(.text.c1_highbase))
    . = ALIGN(4);
    KEEP(*(.text.c1_thresh))
    . = ALIGN(4);
    KEEP(*(.text.c1_logshoot))
    . = ALIGN(4);
    KEEP(*(.text.c1_baseiso_val))
    . = ALIGN(4);
    KEEP(*(.text.c1_baseiso))
    . = ALIGN(4);
    KEEP(*(.text.c1_eiquick_val))
    . = ALIGN(4);
    KEEP(*(.text.c1_eilow_val))
    . = ALIGN(4);
    KEEP(*(.text.c1_eihigh_val))
    . = ALIGN(4);
    KEEP(*(.text.c1_eiactive_val))
    . = ALIGN(4);
    KEEP(*(.text.c1_eiquick))
    . = ALIGN(4);
    KEEP(*(.text.c1_eihigh))
  }

  .text.cave2 0x1657700 : {
    KEEP(*(.text.c2_core_stopev))
    . = ALIGN(4);
    KEEP(*(.text.c2_stopevq_val))
    . = ALIGN(4);
    KEEP(*(.text.c2_stopevl_val))
    . = ALIGN(4);
    KEEP(*(.text.c2_stopevh_val))
    . = ALIGN(4);
    KEEP(*(.text.c2_raw_baseiso))
    . = ALIGN(4);
    KEEP(*(.text.c2_raw_thresh))
    . = ALIGN(4);
    KEEP(*(.text.c2_raw_eiquick))
    . = ALIGN(4);
    KEEP(*(.text.c2_raw_explow))
    . = ALIGN(4);
    KEEP(*(.text.c2_raw_exphigh))
    . = ALIGN(4);
    KEEP(*(.text.c2_raw_eiactive))
    . = ALIGN(4);
    KEEP(*(.text.c2_raw_highbase))
    . = ALIGN(4);
    KEEP(*(.text.c2_raw_stopevq))
    . = ALIGN(4);
    KEEP(*(.text.c2_raw_stopevl))
    . = ALIGN(4);
    KEEP(*(.text.c2_raw_stopevh))
    . = ALIGN(4);
    KEEP(*(.text.c2_set_baseiso))
    . = ALIGN(4);
    KEEP(*(.text.c2_set_thresh))
    . = ALIGN(4);
    KEEP(*(.text.c2_set_eiquick))
    . = ALIGN(4);
    KEEP(*(.text.c2_set_explow))
    . = ALIGN(4);
    KEEP(*(.text.c2_set_exphigh))
    . = ALIGN(4);
    KEEP(*(.text.c1_eilow))
    *(.text*)
  }

  .rodata : { *(.rodata*) }
  .data   : { *(.data*) }
  .bss    : { *(.bss*) *(COMMON) }
  ASSERT(SIZEOF(.rodata) == 0, "FATAL: .rodata forbidden in r-xp code cave!")
  ASSERT(SIZEOF(.data)   == 0, "FATAL: mutable .data forbidden in r-xp code cave!")
  ASSERT(SIZEOF(.bss)    == 0, "FATAL: mutable .bss forbidden in r-xp code cave!")
  ASSERT(ADDR(.text.cave1) + SIZEOF(.text.cave1) <= 0x1656b00, "FATAL: Cave 1 (0x1656900..0x1656aff) overflow!")
  ASSERT(ADDR(.text.cave2) + SIZEOF(.text.cave2) <= 0x1657b00, "FATAL: Cave 2 (0x1657700..0x1657aff) overflow!")
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
