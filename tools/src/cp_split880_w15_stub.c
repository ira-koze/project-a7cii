/*
 * cp_split880_w15_stub.c — Compact Wave 15 NTSC 0x880 split-record un-sharer (~180 B RX code only!)
 * Target: cpapp-b.bin RX cave 0x00c2f4f0..0x00c2f5bf (frees 0x00c2f5c0..0x00c2fd4f = 1936 B for 0x0820 driver!)
 *
 * Reads cp_stock880_lzss (2050 B) from RW BOOT RAM 0x00116000..0x00116807 (loaded by Level 16 ram_words),
 * unpacks lazily into 0x00114000..0x0011576f with magic flag at 0x00115770 (exact Wave 14 contract!).
 *
 * Hooked at 0x00273220 (stock: cmp.w r1, #0x880):
 *   - If r1 != 0x880: executes displaced `cmp.w r1, #0x880` fallthrough -> branches back to 0x00273226!
 *   - If r1 == 0x880: unpacks stock 0x0880 L/R CamCore Head and returns 0x00114000 / 0x00114bb8 directly to caller!
 */
#include <stdint.h>

#ifdef HOST_TEST
extern uint8_t host_dst_buf[6004];
extern const uint8_t *host_lzss_src;
#define STOCK880_SRC_PTR  (host_lzss_src)
#define STOCK880_DST_BASE ((uintptr_t)&host_dst_buf[0])
#define STOCK880_FLAG_PTR ((volatile uint32_t *)&host_dst_buf[6000])
#define CP_DMB() do {} while (0)
#else
#define STOCK880_SRC_PTR  ((const uint8_t *)0x00116000u)
#define STOCK880_DST_BASE ((uintptr_t)0x00114000u)
#define STOCK880_FLAG_PTR ((volatile uint32_t *)0x00115770u)
#define CP_DMB() __asm__ volatile("dmb ish" ::: "memory")
#endif

#define STOCK880_REC_LEN  3000u
#define STOCK880_TOT_LEN  6000u
#define STOCK880_MAGIC    0x53544f4bu /* "STOK" */

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.cp_split880_c"), used))
#else
__attribute__((used))
#endif
uint32_t cp_split880_w15_entry(const uint8_t *req, uint32_t mode_id) {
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
        const uint8_t *src = STOCK880_SRC_PTR;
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
