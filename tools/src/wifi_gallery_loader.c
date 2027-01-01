/*
 * wifi_gallery_loader.c — Lean Freestanding Levels 36/37/38 Loader for `wifi_gallery_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 im.elf (euid 0)
 *
 * Uses shared `pb_loader_packed_common.h` with packed Level 37 site tables (`pb_s0_pk`/`pb_ds_pk`,
 * packed `pb_ptr`/`pb_treev`) to reclaim >= 1.5 KB headroom while keeping standard
 * `expected_pb_wifi_gallery_c2_v1.h` 100% compatible for Levels 36/38 & readback expectations.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef PB_L38_PUTBACK_OFF
#define PB_L38_PUTBACK_OFF 0x34UL
#endif
#ifndef PB_L38_PUTBACK_LOG
#define PB_L38_PUTBACK_LOG "wifi_gallery_putback cleanup hook invoked at +"
#endif
#include "pb_loader_packed_common.h"
