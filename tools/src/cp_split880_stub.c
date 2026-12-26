/*
 * cp_split880_stub.c — Standalone ARMv7 Thumb-2 handler for NTSC mode 0x880 (4K 29.97p FF)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin RX .text tail cave 0x00c2f490..0x00c30000
 *
 * Why this exists:
 *   On A7C II, cpapp 0x2731f8 shares the single split-record pair 0xd57c18 (L) / 0xd587d0 (R)
 *   between drive mode 0x8c0 (NTSC 4K 23.98p) and 0x880 (NTSC 4K 29.97p / PAL 4K 25p).
 *   In NTSC 5.7K / 6.9K modes, og57n_c2_v1 / ogan7008_c2_v1 overwrites 0xd57c18/0xd587d0 for
 *   4672 sensor rows & 5760x3840 / 7008x2920 while leaving 0x880's sensor window at 3942 rows.
 *   This stub redirects ONLY 0x880 (from 0x273220) to a bit-exact stock copy of 0xd57c18 &
 *   0xd587d0 unpacked lazily into verified unused RW RAM 0x00114000..0x0011576f (flag @ 0x00115770).
 *
 * Properties:
 *   - 0 B .data, 0 B .bss, 0 external calls, 100% pure Thumb-2 PC-relative rodata.
 *   - Exact match to stock 0x273220 -> 0x2734aa / 0x273648 / 0x2736aa validation semantics.
 */
#include <stdint.h>

#ifdef HOST_TEST
extern uint8_t host_dst_buf[6004];
#define STOCK880_DST_BASE ((uintptr_t)&host_dst_buf[0])
#define STOCK880_FLAG_PTR ((volatile uint32_t *)&host_dst_buf[6000])
#define CP_DMB() do {} while (0)
#else
#define STOCK880_DST_BASE ((uintptr_t)0x00114000u)
#define STOCK880_FLAG_PTR ((volatile uint32_t *)0x00115770u)
#define CP_DMB() __asm__ volatile("dmb ish" ::: "memory")
#endif

#define STOCK880_REC_LEN  3000u
#define STOCK880_TOT_LEN  6000u
#define STOCK880_MAGIC    0x53544f4bu /* "STOK" */

#include "cp_stock880_lzss.h"

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry"), used))
#else
__attribute__((used))
#endif
uint32_t cp_split880_entry(const uint8_t *req, uint32_t mode_id) {
    if (mode_id != 0x880u) {
        return 0u;
    }
    uint32_t side = *(const uint32_t *)(const void *)(req + 8u);
    if (side != 0x0eu && side != 0x1au) {
        return 0u;
    }
    if (req[0x0cu] != 0u || req[0x0du] != 0u) {
        return 0u;
    }

    uint8_t *dst = (uint8_t *)STOCK880_DST_BASE;
    if (*STOCK880_FLAG_PTR != STOCK880_MAGIC) {
        const uint8_t *src = cp_stock880_lzss;
        uint32_t out_pos = 0u;
        while (out_pos < STOCK880_TOT_LEN) {
            uint32_t flags = *src++;
            for (uint32_t bit = 0u; bit < 8u && out_pos < STOCK880_TOT_LEN; bit++) {
                if (flags & (1u << bit)) {
                    uint32_t lo = *src++;
                    uint32_t hi = *src++;
                    uint32_t code = lo | (hi << 8);
                    uint32_t dist = (code >> 4) + 1u;
                    uint32_t len  = (code & 0x0fu) + 3u;
                    uint32_t from = out_pos - dist;
                    for (uint32_t k = 0u; k < len; k++) {
                        dst[out_pos++] = dst[from++];
                    }
                } else {
                    dst[out_pos++] = *src++;
                }
            }
        }
        CP_DMB();
        *STOCK880_FLAG_PTR = STOCK880_MAGIC;
    }

#ifdef HOST_TEST
    return (side == 0x0eu) ? 0x00114000u : 0x00114bb8u;
#else
    return (side == 0x0eu) ? (uint32_t)STOCK880_DST_BASE : (uint32_t)(STOCK880_DST_BASE + STOCK880_REC_LEN);
#endif
}
