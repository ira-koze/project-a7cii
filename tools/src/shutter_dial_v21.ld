/*
 * shutter_dial_v21.ld — Linker script for Sony a7C II Ver. 2.01 appFw.so RX code cave
 * Cave range: 0x1656b00 .. 0x16572ff (2048 B; strictly disjoint from all other caves)
 * Enforces ZERO .data / .bss so no mutable global can ever link into the r-xp cave.
 */

PROVIDE(appfw_system_mode     = 0x285f040);
PROVIDE(appfw_exp_mode        = 0x287a4d0); /* ExposureMode 0..29 (replaces 0x28a9fa8!) */
PROVIDE(appfw_mode_shutter    = 0x2868e04);
PROVIDE(appfw_shutter_angle   = 0x2868e54);
PROVIDE(appfw_shutter_speed   = 0x28636ac);
PROVIDE(appfw_shut_busy       = 0x28a4e44);
PROVIDE(appfw_movie_fmt       = 0x286608c);
PROVIDE(appfw_movie_fmt_bak   = 0x28660a0);
PROVIDE(appfw_fps_fmt5        = 0x28660dc);
PROVIDE(appfw_is_24p_a        = 0x2e052a8);
PROVIDE(appfw_is_24p_b        = 0x2e052ac);
PROVIDE(appfw_ctx_init        = 0x251dd4c);
PROVIDE(appfw_ctx_fini        = 0x251dd5c);
PROVIDE(appfw_set_mode_tx     = 0x256e10c);
PROVIDE(appfw_set_angle_tx    = 0x26845ec);
PROVIDE(appfw_calc_shut_delta = 0x2537a7c);
PROVIDE(appfw_shut_drive      = 0x274b1f8);

SECTIONS {
  . = 0x1656b00;
  .text : {
    KEEP(*(.text.entry_toggle))
    . = ALIGN(4);
    KEEP(*(.text.entry_step))
    . = ALIGN(4);
    KEEP(*(.text.entry_mode))
    . = ALIGN(4);
    KEEP(*(.text.entry_angle))
    . = ALIGN(4);
    KEEP(*(.text.entry_fps))
    . = ALIGN(4);
    KEEP(*(.text.entry_ui_mode))
    *(.text*)
    . = ALIGN(8);
    *(.rodata*)
  }
  .data : { *(.data*) }
  .bss  : { *(.bss*) *(COMMON) }
  ASSERT(SIZEOF(.data) == 0, "FATAL: mutable .data forbidden in r-xp code cave!")
  ASSERT(SIZEOF(.bss)  == 0, "FATAL: mutable .bss forbidden in r-xp code cave!")
  ASSERT(ADDR(.text) + SIZEOF(.text) <= 0x16572c0, "FATAL: code cave overflow past 0x16572c0!")
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
