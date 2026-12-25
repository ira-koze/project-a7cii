/*
 * SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * AP-only stub for Pilot's CP memory API.
 *
 * project-a7cii-pilot-ap intentionally excludes CP NAND firmware patching
 * (cpapp-b.bin / UIPC v4 receiver). Pilot's built-in CP UIPC/pcidma patcher is
 * therefore disabled at compile time and returns PILOT_STATUS_UNSUPPORTED while
 * keeping PilotApi binary-compatible for AP-only modules.
 *
 * Volatile RAM-only CP cinema modes (Open Gate, FF 4K 60p, De-Squeeze, Shutter
 * Angle) are instead applied strictly from AP RAM via Project a7C II's 0-CP-NAND
 * libsencore DMM / Wake-Heal bridge, so removing the SD card or creating
 * /pilot/disable reverts 100% of AP and CP behavior cleanly on next boot.
 */
#include "pilot_internal.h"

PilotStatus pilot_cp_mem_read_impl(uint64_t cp_address,
                                   void *output,
                                   size_t length)
{
    (void)cp_address;
    (void)output;
    (void)length;
    return PILOT_STATUS_UNSUPPORTED;
}

PilotStatus pilot_cp_mem_write_impl(uint64_t cp_address,
                                    const void *input,
                                    size_t length)
{
    (void)cp_address;
    (void)input;
    (void)length;
    return PILOT_STATUS_UNSUPPORTED;
}

PilotStatus pilot_cp_mem_patch_impl(uint64_t cp_address,
                                    const void *expected,
                                    const void *replacement,
                                    size_t length)
{
    (void)cp_address;
    (void)expected;
    (void)replacement;
    (void)length;
    return PILOT_STATUS_UNSUPPORTED;
}

PilotStatus pilot_cp_mem_write_async_impl(uint64_t cp_address,
                                          const void *input,
                                          size_t length,
                                          PilotCpMemCallback callback,
                                          void *user_data)
{
    (void)cp_address;
    (void)input;
    (void)length;
    (void)callback;
    (void)user_data;
    return PILOT_STATUS_UNSUPPORTED;
}

PilotStatus pilot_cp_mem_patch_async_impl(uint64_t cp_address,
                                          const void *expected,
                                          const void *replacement,
                                          size_t length,
                                          PilotCpMemCallback callback,
                                          void *user_data)
{
    (void)cp_address;
    (void)expected;
    (void)replacement;
    (void)length;
    (void)callback;
    (void)user_data;
    return PILOT_STATUS_UNSUPPORTED;
}

PilotCpUipcProbeResult pilot_cp_uipc_probe_impl(void)
{
    return PILOT_CP_UIPC_DISABLED;
}
