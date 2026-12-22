/*
 * main_control_v2.ld — Linker script for Sony a7C II Ver. 2.01 appFw.so RX code cave
 * Cave range: 0x1657300 .. 0x16573df (224 B; strictly disjoint from shutter_dial
 * 0x1656b00..0x16572ff, markers_og Slice A 0x16573e0..0x16575ff, sleeper_pack 0x1657600+)
 * Enforces ZERO .data / .bss so no mutable global can ever link into the r-xp cave.
 */

PROVIDE(appfw_cond_flex         = 0x1be2d88); /* Movie Flex Exposure cond (0 args -> u8)            */
PROVIDE(appfw_cond_gamma_assist = 0x1be3258); /* Gamma Disp. Assist Typ. [57] cond (0 args -> u8)   */
PROVIDE(appfw_orig_ev_to_mid    = 0x1b5edc0); /* Original event_code -> menu_id lookup              */

SECTIONS {
  . = 0x1657300;
  .text : {
    KEEP(*(.text.entry_cond_tramp))
    . = ALIGN(4);
    KEEP(*(.text.entry_cond_hook))
    . = ALIGN(4);
    KEEP(*(.text.entry_ev_to_mid))
    . = ALIGN(4);
    KEEP(*(.text.entry_icon_tramp))
    . = ALIGN(4);
    KEEP(*(.text.entry_icon_hook))
    *(.text*)
    . = ALIGN(4);
    *(.rodata*)
  }
  .data : { *(.data*) }
  .bss  : { *(.bss*) *(COMMON) }
  ASSERT(SIZEOF(.data) == 0, "FATAL: mutable .data forbidden in r-xp code cave!")
  ASSERT(SIZEOF(.bss)  == 0, "FATAL: mutable .bss forbidden in r-xp code cave!")
  ASSERT(ADDR(.text) + SIZEOF(.text) <= 0x16573e0, "FATAL: code cave overflow past 0x16573df (markers_og Slice A @ 0x16573e0)!")
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
