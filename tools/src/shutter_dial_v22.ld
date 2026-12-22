/*
 * shutter_dial_v22.ld — Linker script for Sony ILCE-7CM2 (a7C II, Ver. 2.01) appFw.so RX code cave
 * Cave range: 0x1656b00 .. 0x16572ff (2048 B; strictly disjoint from all peer caves)
 * Enforces ZERO .data / .bss / .got / .plt so no mutable global can ever link into the r-xp cave.
 */

PROVIDE(appfw_system_mode      = 0x285f040);
PROVIDE(appfw_exp_mode         = 0x287a4d0);
PROVIDE(appfw_flex_tv_mode     = 0x2869084);
PROVIDE(appfw_var_shutter      = 0x286ecb0);
PROVIDE(appfw_mode_shutter     = 0x2868e04);
PROVIDE(appfw_shutter_angle    = 0x2868e54);
PROVIDE(appfw_shutter_speed    = 0x28636ac);
PROVIDE(appfw_exp_step         = 0x2869174);
PROVIDE(appfw_no_bulb          = 0x289000c);
PROVIDE(appfw_shut_busy        = 0x28a4e44);
PROVIDE(appfw_shut_accum       = 0x285f130);
PROVIDE(appfw_movie_fmt        = 0x286608c);
PROVIDE(appfw_movie_fmt_bak    = 0x28660a0);
PROVIDE(appfw_fps_fmt5         = 0x28660dc);
PROVIDE(appfw_sq_fps           = 0x286680c);
PROVIDE(appfw_is_24p_a         = 0x2e052a8);
PROVIDE(appfw_is_24p_b         = 0x2e052ac);
PROVIDE(appfw_lock             = 0x2e06cc0);
PROVIDE(appfw_unlock           = 0x2e068cc);
PROVIDE(appfw_ctx_init         = 0x251dd4c);
PROVIDE(appfw_ctx_fini         = 0x251dd5c);
PROVIDE(appfw_set_mode_tx      = 0x256e10c);
PROVIDE(appfw_set_angle_tx     = 0x26845ec);
PROVIDE(appfw_set_flex_tv_tx   = 0x2608164);
PROVIDE(appfw_build_shut_table = 0x2d4c500);
PROVIDE(appfw_shut_drive       = 0x274b1f8);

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
    . = ALIGN(4);
    KEEP(*(.text.entry_ang_inh))
    . = ALIGN(4);
    KEEP(*(.text.entry_dial_mode))
    . = ALIGN(4);
    KEEP(*(.text.entry_clr_mode))
    . = ALIGN(4);
    KEEP(*(.text.entry_clr_ang))
    *(.text*)
    . = ALIGN(8);
    *(.rodata*)
  }
  .data : { *(.data*) }
  .bss  : { *(.bss*) *(COMMON) }
  .got  : { *(.got*) }
  .plt  : { *(.plt*) }
  ASSERT(SIZEOF(.data) == 0, "FATAL: mutable .data forbidden in r-xp code cave!")
  ASSERT(SIZEOF(.bss)  == 0, "FATAL: mutable .bss forbidden in r-xp code cave!")
  ASSERT(SIZEOF(.got)  == 0, "FATAL: .got forbidden in r-xp code cave!")
  ASSERT(SIZEOF(.plt)  == 0, "FATAL: .plt forbidden in r-xp code cave!")
  ASSERT(ADDR(.text) + SIZEOF(.text) <= 0x16572e0, "FATAL: code cave overflow past 0x16572e0!")
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
