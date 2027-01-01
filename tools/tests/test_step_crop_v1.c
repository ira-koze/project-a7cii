/*
 * test_step_crop_v1.c — Exhaustive Host x86_64, WSL2 GCC & WSL2 QEMU AArch64 Unit Suite
 *                       for Wave 50C: Digital Teleconverter (`step_crop_c2_v1`, 1.0x/1.4x/2.0x)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Verifies:
 *   1. Exact 16-px MCU-aligned crop dimensions:
 *        - 7008x4672 @ 1.4x -> 4992x3328 (x0=1008, y0=672)
 *        - 7008x4672 @ 2.0x -> 3504x2336 (x0=1744, y0=1168)
 *        - 4608x3072, 3504x2336, 640x480, 320x240, 4:2:0/4:2:2/4:4:4/Grayscale, invalid rejection.
 *   2. Real Baseline JPEG encoding -> lossless center crop -> full Huffman/DCT decode verification:
 *        - 0-error bit-exact quantized DCT coefficient parity on EVERY kept MCU block!
 *        - 4:2:0 with DRI restart markers (FF D0..D7), 4:2:2 without DRI, 4:4:4, Grayscale (1 comp)
 *        - Custom/incomplete DHT fallback -> valid complete Annex K output DHT
 *        - Stale Sony MPF APP2 ("MPF\0") stripping + APP0/XMP preservation
 *        - Real 7008x4672 full-frame a7C II Baseline JPEG cropped -> exact 4992x3328 (1.4x)
 *          & 3504x2336 (2.0x), re-decoded cleanly & optionally dumped to disk for Python PIL check!
 *   3. EXIF APP1 TIFF II (Little-Endian) & MM (Big-Endian) in-place tag patching:
 *        - IFD0 0x0100/0x0101 + ExifIFD 0xA002/0xA003/0xA405 (both SHORT & LONG!)
 *        - Exact FocalLengthIn35mmFilm rounding: 35mm -> 49mm (1.4x) / 70mm (2.0x),
 *          50mm -> 71mm (1.4x) / 100mm (2.0x), manual lens fallback
 *        - IFD1 thumbnail 0x0100/0x0101 untouched!
 *   4. Leica-Q3 / RX1R-III Frameline Matte & Safe-Zone Invariants:
 *        - 640x480 LCD: 0 modified pixels in y=0..41 and y=432..479 (bottom bar 100% clean!)
 *        - 1024x768 EVF: strictly within y=68..689
 *        - Exact 70.7% (1.4x) & 50.0% (2.0x) boxes, RGBA4444 (fmt=1) & ABGR8888 (fmt=2)
 *        - Porter-Duff UNDER preserves opaque Sony HUD pixels (alpha=0xF / 0xFF) verbatim!
 *   5. Full `step_crop_block.c` runtime state machine (under `-DHOST_TEST`):
 *        - avail/cond/get/set/commit, Stills-only guard, NATV pill & UXMB toast text
 *        - Dynamic libObj ops attach/2-FB wipe/CAS-detach on Off & step_crop_putback()
 *        - mmap_live == 0 when idle/Off/L38, open_fds == 0 & peak_open_fds <= 3
 *        - xpan_stills peer yield, 0 ms Playback/Menu preemption, DCIM dir filter & barrier!
 */
#ifndef HOST_TEST
#define HOST_TEST 1
#endif

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "step_crop_core.h"

/* =========================================================================
 * Test Harness Accounting
 * ========================================================================= */
static unsigned g_checks = 0u;
static unsigned g_fails  = 0u;

#define CHK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_fails++; \
    } \
} while (0)

#define CHKEQ(a, b) do { \
    unsigned long long _va = (unsigned long long)(a); \
    unsigned long long _vb = (unsigned long long)(b); \
    g_checks++; \
    if (_va != _vb) { \
        fprintf(stderr, "FAIL [%s:%d]: %s (%llu / 0x%llx) != %s (%llu / 0x%llx)\n", \
                __FILE__, __LINE__, #a, _va, _va, #b, _vb, _vb); \
        g_fails++; \
    } \
} while (0)

/* =========================================================================
 * Host Stubs for `step_crop_block.c` Direct Runtime State-Machine Testing
 * ========================================================================= */
struct scrp_data g_host_scrp_data;

static sc_u32 g_h_sysmode     = 2u; /* Stills */
static sc_u32 g_h_top_sid     = 0u; /* LCD LiveView */
static sc_u32 g_h_rec_status  = 0u;
static sc_u32 g_h_still_stat  = 0u;
static sc_u32 g_h_focal_x10   = 350u; /* 35.0 mm */
static sc_u32 g_h_xpan_active = 0u;
static sc_u32 g_h_sleeps      = 0u;
static sc_u32 g_h_redraws     = 0u;
static sc_u32 g_h_spawns      = 0u;
static sc_u32 g_h_ops_attached = 0u;
static sc_u32 g_h_prev_dirty  = 0u;
static sc_u32 g_h_prev_dirty_calls   = 0u;
static sc_u32 g_h_prev_preswap_calls = 0u;
static sc_u32 g_h_partial_flag       = 0u;
static sc_u32 g_h_full_clear_flag    = 1u;
static sc_u64 g_h_now_ms      = 1000ULL;
static sc_u32 g_h_c2_held     = 0u;
static sc_u32 g_h_natv_card   = 0u;
static sc_u32 g_h_toast_cnt   = 0u;
static sc_u32 g_h_toast_acc   = 0u;
static sc_u32 g_h_toast_ms    = 0u;
static char   g_h_last_toast[64];
static sc_u32 g_h_pill_clears = 0u;

static sc_u16 g_h_fb4444[640u * 480u];
static sc_u32 g_h_fb8888[1024u * 768u];
static void  *g_h_fb_ptr   = (void *)0;
static sc_u32 g_h_fb_w     = 640u;
static sc_u32 g_h_fb_h     = 480u;
static sc_u32 g_h_fb_rowpx = 640u;
static sc_u32 g_h_fb_fmt   = 1u;
static int    g_h_poll_crops = 0;

sc_u32 host_scrp_sysmode(void)    { return g_h_sysmode; }
sc_u32 host_scrp_top_sid(void)    { return g_h_top_sid; }
sc_u32 host_scrp_rec_status(void) { return g_h_rec_status; }
sc_u32 host_scrp_still_stat(void) { return g_h_still_stat; }
sc_u32 host_scrp_focal_x10(void)  { return g_h_focal_x10; }
sc_u32 host_scrp_xpan_active(void){ return g_h_xpan_active; }
void   host_scrp_sleep_ms(sc_u32 ms) { g_h_now_ms += ms; g_h_sleeps++; }
sc_u64 host_scrp_mono_ms(void)       { return g_h_now_ms; }
sc_u32 host_scrp_c2_held(void)       { return g_h_c2_held; }
sc_u32 host_scrp_natv_card_open(void){ return g_h_natv_card; }
sc_u32 host_scrp_label_make(void) { g_host_scrp_data.label_id = 0x01000201u; return 1u; }
void   host_scrp_request_redraw(void) { g_h_redraws++; }
int    host_scrp_spawn_worker(void *(*fn)(void *)) {
    (void)fn;
    g_h_spawns++;
    /* Leave worker_state STOPPED on synchronous host test unless explicitly stepped */
    __atomic_store_n(&g_host_scrp_data.worker_state, SCRP_WORKER_STOPPED, __ATOMIC_RELEASE);
    return 0;
}
void  *host_scrp_alloc_scratch(void) { return calloc(1u, sizeof(struct scrp_scratch)); }
void   host_scrp_free_scratch(void *p) { free(p); }
void   host_scrp_emit_toast(sc_u32 prio, sc_u32 accent, sc_u32 dur_ms, const char *msg) {
    (void)prio;
    g_h_toast_cnt++;
    g_h_toast_acc = accent;
    g_h_toast_ms  = dur_ms;
    sc_copy_cstr(g_h_last_toast, (sc_u32)sizeof(g_h_last_toast), msg ? msg : "");
}
void host_scrp_clear_pill(void) {
    g_h_pill_clears++;
}
int host_scrp_ops_attach(volatile struct scrp_data *d) {
    g_h_ops_attached = 1u;
    __atomic_store_n(&d->ops_hooked, 1u, __ATOMIC_RELEASE);
    return 1;
}
void host_scrp_ops_detach(volatile struct scrp_data *d) {
    g_h_ops_attached = 0u;
    __atomic_store_n(&d->ops_hooked, 0u, __ATOMIC_RELEASE);
}
sc_u32 host_scrp_prev_is_dirty(void) { g_h_prev_dirty_calls++; return g_h_prev_dirty; }
void   host_scrp_prev_preswap(void)  { g_h_prev_preswap_calls++; }
sc_u32 host_scrp_gfxeng_has_partial(void) { return g_h_partial_flag; }
void   host_scrp_gfxeng_prepare_full(sc_u32 prev_dirty) { (void)prev_dirty; g_h_full_clear_flag = 1u; }
sc_u32 host_scrp_gfxeng_was_full_clear(void) { return g_h_full_clear_flag; }
int host_scrp_get_offbitmap(void **virt, sc_u32 *w, sc_u32 *h, sc_u32 *rowpx, sc_u32 *fmt) {
    if (!g_h_fb_ptr) return -1;
    *virt = g_h_fb_ptr; *w = g_h_fb_w; *h = g_h_fb_h; *rowpx = g_h_fb_rowpx; *fmt = g_h_fb_fmt;
    return 0;
}
/* Pull the exact production runtime C unit under HOST_TEST! */
#include "step_crop_block.c"

int host_scrp_poll_and_crop(volatile struct scrp_data *d, sc_u32 mode) {
    (void)mode;
    if (g_h_poll_crops > 0) {
        g_h_poll_crops--;
        struct scrp_scratch *sc = scrp_alloc_scratch(d);
        CHK(sc != NULL);
        CHKEQ(d->mmap_live, 1u);
        CHK(scrp_fd_acquire(d) == 1);
        CHK(scrp_fd_acquire(d) == 1);
        CHKEQ(d->open_fds, 2u);
        scrp_fd_release(d);
        scrp_fd_release(d);
        scrp_free_scratch(d, sc);
        CHKEQ(d->mmap_live, 0u);
        CHKEQ(d->open_fds, 0u);
        d->cropped_cnt++;
        return 1;
    }
    return 0;
}

/* =========================================================================
 * Synthetic Valid Baseline JPEG Builder & Full DCT Verifier
 * ========================================================================= */

typedef struct {
    sc_u8 *buf;
    sc_u32 cap;
    sc_u32 pos;
    sc_u64 bbuf;
    sc_u32 bcnt;
} syn_jpg_t;

static void syn_put_u8(syn_jpg_t *j, sc_u8 b) {
    if (j->pos < j->cap) j->buf[j->pos++] = b;
}
static void syn_put_be16(syn_jpg_t *j, sc_u16 v) {
    syn_put_u8(j, (sc_u8)(v >> 8u));
    syn_put_u8(j, (sc_u8)(v & 0xFFu));
}
static void syn_put_bytes(syn_jpg_t *j, const sc_u8 *p, sc_u32 n) {
    if (j->pos + n <= j->cap) {
        memcpy(j->buf + j->pos, p, n);
        j->pos += n;
    }
}
static void syn_put_bits(syn_jpg_t *j, sc_u32 bits, sc_u32 nbits) {
    if (nbits == 0u) return;
    j->bbuf = (j->bbuf << nbits) | ((sc_u64)bits & ((1ULL << nbits) - 1ULL));
    j->bcnt += nbits;
    while (j->bcnt >= 8u) {
        j->bcnt -= 8u;
        sc_u8 b = (sc_u8)((j->bbuf >> j->bcnt) & 0xFFULL);
        syn_put_u8(j, b);
        if (b == 0xFFu) syn_put_u8(j, 0x00u);
    }
}
static void syn_flush_bits(syn_jpg_t *j) {
    while (j->bcnt >= 8u) {
        j->bcnt -= 8u;
        sc_u8 b = (sc_u8)((j->bbuf >> j->bcnt) & 0xFFULL);
        syn_put_u8(j, b);
        if (b == 0xFFu) syn_put_u8(j, 0x00u);
    }
    if (j->bcnt > 0u) {
        sc_u32 pad = 8u - j->bcnt;
        sc_u8 b = (sc_u8)(((j->bbuf << pad) | ((1ULL << pad) - 1ULL)) & 0xFFULL);
        syn_put_u8(j, b);
        if (b == 0xFFu) syn_put_u8(j, 0x00u);
    }
    j->bbuf = 0ULL;
    j->bcnt = 0u;
}

static void syn_emit_dht(syn_jpg_t *j, sc_u8 tc_th, const sc_u8 bits[17], const sc_u8 *vals, sc_u32 nvals) {
    syn_put_be16(j, 0xFFC4u);
    syn_put_be16(j, (sc_u16)(19u + nvals));
    syn_put_u8(j, tc_th);
    syn_put_bytes(j, &bits[1], 16u);
    syn_put_bytes(j, vals, nvals);
}

/* Deterministic per-(mx,my,comp,sub) quantized DCT coefficients for exact lossless parity checks */
static void syn_make_block_zz(sc_u32 mx, sc_u32 my, sc_u32 cidx, sc_u32 sub,
                              int sparse_fast, sc_i16 zz[64]) {
    memset(zz, 0, 64u * sizeof(sc_i16));
    sc_u32 h = (mx * 73856093u) ^ (my * 19349663u) ^ ((cidx * 8u + sub) * 83492791u);
    /* Realistic 8-bit Baseline DC range [-400..+400] */
    zz[0] = (sc_i16)(((int)(h % 801u)) - 400);
    if (sparse_fast) {
        /* Compact realistic AC pattern (fast for 7008x4672 = 127,896 MCUs!) */
        zz[1] = (sc_i16)(((int)((h >> 5u) % 31u)) - 15);
        zz[2] = (sc_i16)(((int)((h >> 11u) % 19u)) - 9);
        if ((h & 7u) == 0u) zz[18] = (sc_i16)(((int)((h >> 17u) % 7u)) - 3);
    } else {
        /* Rich multi-AC pattern including ZRL (run >= 16) and high-index coefficients! */
        zz[1]  = (sc_i16)(((int)((h >> 3u) % 63u)) - 31);
        zz[2]  = (sc_i16)(((int)((h >> 9u) % 41u)) - 20);
        zz[5]  = (sc_i16)(((int)((h >> 14u) % 25u)) - 12);
        zz[24] = (sc_i16)(((int)((h >> 19u) % 15u)) - 7); /* Forces ZRL 0xF0! */
        zz[45] = (sc_i16)(((int)((h >> 23u) % 9u)) - 4);  /* Forces second ZRL! */
        if ((h & 3u) == 0u) zz[63] = (sc_i16)((h & 4u) ? 3 : -3); /* Last coeff (no EOB!) */
    }
}

/* Build a valid EXIF APP1 segment (TIFF II or MM, SHORT or LONG, plus IFD1 thumbnail) */
static sc_u32 build_test_exif_app1(sc_u8 *out, sc_u32 cap, int le, int use_long,
                                   sc_u32 img_w, sc_u32 img_h, sc_u32 fl35,
                                   sc_u32 thumb_w, sc_u32 thumb_h) {
    /* Layout inside TIFF (starts at out + 10):
     *   0x00..0x07 : Header ("II*\0" or "MM\0*", IFD0 offset = 8)
     *   0x08..0x33 : IFD0 (3 entries: 0x0100, 0x0101, 0x8769 -> ExifIFD @ 0x40; next_ifd = 0x70)
     *   0x40..0x6B : ExifIFD (3 entries: 0xA002, 0xA003, 0xA405; next_ifd = 0)
     *   0x70..0x8F : IFD1 Thumbnail (2 entries: 0x0100=thumb_w, 0x0101=thumb_h; next_ifd = 0)
     */
    const sc_u32 tiff_len = 0x94u;
    const sc_u32 seg_len  = 2u + 6u + tiff_len; /* len field + "Exif\0\0" + TIFF */
    if (2u + seg_len > cap) return 0u;

    memset(out, 0, 2u + seg_len);
    out[0] = 0xFFu; out[1] = 0xE1u;
    out[2] = (sc_u8)(seg_len >> 8u); out[3] = (sc_u8)(seg_len & 0xFFu);
    out[4] = 'E'; out[5] = 'x'; out[6] = 'i'; out[7] = 'f'; out[8] = 0u; out[9] = 0u;

    sc_u8 *t = out + 10u;
    if (le) { t[0]='I'; t[1]='I'; t[2]=0x2Au; t[3]=0x00u; }
    else    { t[0]='M'; t[1]='M'; t[2]=0x00u; t[3]=0x2Au; }
    scrp_exif_wr(t + 4u, le, 4u, 8u);

    sc_u32 typ = use_long ? 4u : 3u;
    sc_u32 vsz = use_long ? 4u : 2u;

    /* IFD0 @ 0x08 */
    scrp_exif_wr(t + 0x08u, le, 2u, 3u);
    /* Entry 0: 0x0100 ImageWidth */
    scrp_exif_wr(t + 0x0Au + 0u, le, 2u, 0x0100u);
    scrp_exif_wr(t + 0x0Au + 2u, le, 2u, typ);
    scrp_exif_wr(t + 0x0Au + 4u, le, 4u, 1u);
    scrp_exif_wr(t + 0x0Au + 8u, le, vsz, img_w);
    /* Entry 1: 0x0101 ImageLength */
    scrp_exif_wr(t + 0x16u + 0u, le, 2u, 0x0101u);
    scrp_exif_wr(t + 0x16u + 2u, le, 2u, typ);
    scrp_exif_wr(t + 0x16u + 4u, le, 4u, 1u);
    scrp_exif_wr(t + 0x16u + 8u, le, vsz, img_h);
    /* Entry 2: 0x8769 ExifIFDPointer = 0x40 */
    scrp_exif_wr(t + 0x22u + 0u, le, 2u, 0x8769u);
    scrp_exif_wr(t + 0x22u + 2u, le, 2u, 4u);
    scrp_exif_wr(t + 0x22u + 4u, le, 4u, 1u);
    scrp_exif_wr(t + 0x22u + 8u, le, 4u, 0x40u);
    /* Next IFD -> IFD1 @ 0x70 */
    scrp_exif_wr(t + 0x2Eu, le, 4u, 0x70u);

    /* ExifIFD @ 0x40 */
    scrp_exif_wr(t + 0x40u, le, 2u, 3u);
    /* Entry 0: 0xA002 PixelXDimension */
    scrp_exif_wr(t + 0x42u + 0u, le, 2u, 0xA002u);
    scrp_exif_wr(t + 0x42u + 2u, le, 2u, typ);
    scrp_exif_wr(t + 0x42u + 4u, le, 4u, 1u);
    scrp_exif_wr(t + 0x42u + 8u, le, vsz, img_w);
    /* Entry 1: 0xA003 PixelYDimension */
    scrp_exif_wr(t + 0x4Eu + 0u, le, 2u, 0xA003u);
    scrp_exif_wr(t + 0x4Eu + 2u, le, 2u, typ);
    scrp_exif_wr(t + 0x4Eu + 4u, le, 4u, 1u);
    scrp_exif_wr(t + 0x4Eu + 8u, le, vsz, img_h);
    /* Entry 2: 0xA405 FocalLengthIn35mmFilm (SHORT per EXIF 2.32 spec) */
    scrp_exif_wr(t + 0x5Au + 0u, le, 2u, 0xA405u);
    scrp_exif_wr(t + 0x5Au + 2u, le, 2u, 3u);
    scrp_exif_wr(t + 0x5Au + 4u, le, 4u, 1u);
    scrp_exif_wr(t + 0x5Au + 8u, le, 2u, fl35);
    scrp_exif_wr(t + 0x66u, le, 4u, 0u);

    /* IFD1 Thumbnail @ 0x70 (MUST stay untouched!) */
    scrp_exif_wr(t + 0x70u, le, 2u, 2u);
    scrp_exif_wr(t + 0x72u + 0u, le, 2u, 0x0100u);
    scrp_exif_wr(t + 0x72u + 2u, le, 2u, 3u);
    scrp_exif_wr(t + 0x72u + 4u, le, 4u, 1u);
    scrp_exif_wr(t + 0x72u + 8u, le, 2u, thumb_w);
    scrp_exif_wr(t + 0x7Eu + 0u, le, 2u, 0x0101u);
    scrp_exif_wr(t + 0x7Eu + 2u, le, 2u, 3u);
    scrp_exif_wr(t + 0x7Eu + 4u, le, 4u, 1u);
    scrp_exif_wr(t + 0x7Eu + 8u, le, 2u, thumb_h);
    scrp_exif_wr(t + 0x8Au, le, 4u, 0u);

    return 2u + seg_len;
}

typedef struct {
    sc_u32 w, h;
    sc_u8  ncomp, hs0, vs0;
    sc_u16 dri;
    int    exif_le;
    int    exif_long;
    sc_u32 fl35;
    int    include_mpf;
    int    include_xmp;
    int    sparse_fast;
    int    incomplete_dc_dht; /* Omit DC cat 10/11 to test Annex K fallback! */
} syn_spec_t;

static void syn_encode_block(syn_jpg_t *j, const struct scrp_huff_enc *he_dc,
                             const struct scrp_huff_enc *he_ac,
                             sc_i32 *dc_pred, const sc_i16 zz[64]) {
    sc_i32 diff = (sc_i32)zz[0] - *dc_pred;
    *dc_pred = (sc_i32)zz[0];
    sc_u32 cat = scrp_bit_cat(diff);
    syn_put_bits(j, he_dc->code[cat], he_dc->size[cat]);
    if (cat > 0u) {
        sc_u32 mag = (diff < 0) ? (sc_u32)(diff + ((1 << cat) - 1)) : (sc_u32)diff;
        syn_put_bits(j, mag, cat);
    }
    sc_u32 run = 0u;
    for (sc_u32 k = 1u; k < 64u; k++) {
        sc_i32 v = (sc_i32)zz[k];
        if (v == 0) { run++; continue; }
        while (run >= 16u) {
            syn_put_bits(j, he_ac->code[0xF0u], he_ac->size[0xF0u]);
            run -= 16u;
        }
        sc_u32 ac_cat = scrp_bit_cat(v);
        sc_u8 sym = (sc_u8)((run << 4u) | ac_cat);
        syn_put_bits(j, he_ac->code[sym], he_ac->size[sym]);
        sc_u32 mag = (v < 0) ? (sc_u32)(v + ((1 << ac_cat) - 1)) : (sc_u32)v;
        syn_put_bits(j, mag, ac_cat);
        run = 0u;
    }
    if (run > 0u) syn_put_bits(j, he_ac->code[0x00u], he_ac->size[0x00u]);
}

static sc_u32 syn_build_jpeg(const syn_spec_t *sp, sc_u8 *out, sc_u32 cap) {
    syn_jpg_t j;
    memset(&j, 0, sizeof(j));
    j.buf = out; j.cap = cap;

    syn_put_be16(&j, 0xFFD8u); /* SOI */

    /* Optional APP1 XMP BEFORE APP1 EXIF to prove XMP doesn't block EXIF capture! */
    if (sp->include_xmp) {
        static const char xmp[] = "http://ns.adobe.com/xap/1.0/";
        sc_u32 xl = (sc_u32)sizeof(xmp);
        syn_put_be16(&j, 0xFFE1u);
        syn_put_be16(&j, (sc_u16)(2u + xl));
        syn_put_bytes(&j, (const sc_u8 *)xmp, xl);
    }

    /* APP1 EXIF */
    sc_u8 exif_buf[256];
    sc_u32 elen = build_test_exif_app1(exif_buf, (sc_u32)sizeof(exif_buf),
                                       sp->exif_le, sp->exif_long,
                                       sp->w, sp->h, sp->fl35, 160u, 120u);
    syn_put_bytes(&j, exif_buf, elen);

    /* Optional Sony APP2 MPF segment (MUST be stripped in cropped output!) */
    if (sp->include_mpf) {
        static const sc_u8 mpf[] = { 'M','P','F',0, 0x49,0x49,0x2A,0x00, 0x08,0x00,0x00,0x00 };
        syn_put_be16(&j, 0xFFE2u);
        syn_put_be16(&j, (sc_u16)(2u + sizeof(mpf)));
        syn_put_bytes(&j, mpf, (sc_u32)sizeof(mpf));
    }

    /* DQT: table 0 (luma) and table 1 (chroma) with distinct traceable patterns */
    sc_u8 q0[64], q1[64];
    for (sc_u32 i = 0u; i < 64u; i++) {
        q0[i] = (sc_u8)(2u + (i % 13u));
        q1[i] = (sc_u8)(3u + (i % 17u));
    }
    syn_put_be16(&j, 0xFFDBu); syn_put_be16(&j, 67u); syn_put_u8(&j, 0u); syn_put_bytes(&j, q0, 64u);
    if (sp->ncomp > 1u) {
        syn_put_be16(&j, 0xFFDBu); syn_put_be16(&j, 67u); syn_put_u8(&j, 1u); syn_put_bytes(&j, q1, 64u);
    }

    /* SOF0 */
    syn_put_be16(&j, 0xFFC0u);
    syn_put_be16(&j, (sc_u16)(8u + 3u * sp->ncomp));
    syn_put_u8(&j, 8u);
    syn_put_be16(&j, (sc_u16)sp->h);
    syn_put_be16(&j, (sc_u16)sp->w);
    syn_put_u8(&j, sp->ncomp);
    syn_put_u8(&j, 1u); syn_put_u8(&j, (sc_u8)((sp->hs0 << 4u) | sp->vs0)); syn_put_u8(&j, 0u);
    if (sp->ncomp > 1u) {
        syn_put_u8(&j, 2u); syn_put_u8(&j, 0x11u); syn_put_u8(&j, 1u);
        syn_put_u8(&j, 3u); syn_put_u8(&j, 0x11u); syn_put_u8(&j, 1u);
    }

    /* DHT */
    static const sc_u8 inc_dc_bits[17] = { 0, 0, 1, 5, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0 }; /* 10 syms: 0..9 */
    static const sc_u8 inc_dc_vals[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    struct scrp_huff_enc dc0, dc1, ac0, ac1;
    if (sp->incomplete_dc_dht) {
        syn_emit_dht(&j, 0x00u, inc_dc_bits, inc_dc_vals, 10u);
        scrp_build_huff_enc(&dc0, inc_dc_bits, inc_dc_vals);
    } else {
        syn_emit_dht(&j, 0x00u, SCRP_STD_DC_LUMA_BITS, SCRP_STD_DC_VALS, 12u);
        scrp_build_huff_enc(&dc0, SCRP_STD_DC_LUMA_BITS, SCRP_STD_DC_VALS);
    }
    syn_emit_dht(&j, 0x10u, SCRP_STD_AC_LUMA_BITS, SCRP_STD_AC_LUMA_VAL, 162u);
    scrp_build_huff_enc(&ac0, SCRP_STD_AC_LUMA_BITS, SCRP_STD_AC_LUMA_VAL);
    if (sp->ncomp > 1u) {
        syn_emit_dht(&j, 0x01u, SCRP_STD_DC_CHROMA_BITS, SCRP_STD_DC_VALS, 12u);
        syn_emit_dht(&j, 0x11u, SCRP_STD_AC_CHROMA_BITS, SCRP_STD_AC_CHROMA_VAL, 162u);
        scrp_build_huff_enc(&dc1, SCRP_STD_DC_CHROMA_BITS, SCRP_STD_DC_VALS);
        scrp_build_huff_enc(&ac1, SCRP_STD_AC_CHROMA_BITS, SCRP_STD_AC_CHROMA_VAL);
    }

    /* Optional DRI */
    if (sp->dri > 0u) {
        syn_put_be16(&j, 0xFFDDu);
        syn_put_be16(&j, 4u);
        syn_put_be16(&j, sp->dri);
    }

    /* SOS */
    syn_put_be16(&j, 0xFFDAu);
    syn_put_be16(&j, (sc_u16)(6u + 2u * sp->ncomp));
    syn_put_u8(&j, sp->ncomp);
    syn_put_u8(&j, 1u); syn_put_u8(&j, 0x00u);
    if (sp->ncomp > 1u) {
        syn_put_u8(&j, 2u); syn_put_u8(&j, 0x11u);
        syn_put_u8(&j, 3u); syn_put_u8(&j, 0x11u);
    }
    syn_put_u8(&j, 0u); syn_put_u8(&j, 63u); syn_put_u8(&j, 0u);

    sc_u32 mcu_w = (sc_u32)sp->hs0 * 8u, mcu_h = (sc_u32)sp->vs0 * 8u;
    sc_u32 mcus_x = (sp->w + mcu_w - 1u) / mcu_w;
    sc_u32 mcus_y = (sp->h + mcu_h - 1u) / mcu_h;
    sc_u32 y_cnt  = (sc_u32)sp->hs0 * (sc_u32)sp->vs0;
    sc_i32 pred[3] = { 0, 0, 0 };
    sc_u32 mcu_idx = 0u, rst_idx = 0u;
    sc_i16 zz[64];

    for (sc_u32 my = 0u; my < mcus_y; my++) {
        for (sc_u32 mx = 0u; mx < mcus_x; mx++) {
            if (sp->dri > 0u && mcu_idx > 0u && (mcu_idx % sp->dri) == 0u) {
                syn_flush_bits(&j);
                syn_put_u8(&j, 0xFFu);
                syn_put_u8(&j, (sc_u8)(0xD0u + (rst_idx & 7u)));
                rst_idx++;
                pred[0] = pred[1] = pred[2] = 0;
            }
            for (sc_u32 yk = 0u; yk < y_cnt; yk++) {
                syn_make_block_zz(mx, my, 0u, yk, sp->sparse_fast, zz);
                if (sp->incomplete_dc_dht) {
                    /* Clamp source DC so diff stays inside cat 0..9 in source scan */
                    zz[0] = (sc_i16)(zz[0] / 4);
                }
                syn_encode_block(&j, &dc0, &ac0, &pred[0], zz);
            }
            if (sp->ncomp > 1u) {
                syn_make_block_zz(mx, my, 1u, 0u, sp->sparse_fast, zz);
                syn_encode_block(&j, &dc1, &ac1, &pred[1], zz);
                syn_make_block_zz(mx, my, 2u, 0u, sp->sparse_fast, zz);
                syn_encode_block(&j, &dc1, &ac1, &pred[2], zz);
            }
            mcu_idx++;
        }
    }
    syn_flush_bits(&j);
    syn_put_be16(&j, 0xFFD9u); /* EOI */
    return j.pos;
}

/* Independent Baseline JPEG parser + full DCT coefficient parity verifier on cropped output! */
static void verify_cropped_jpeg_lossless(struct scrp_scratch *vsc,
                                         const sc_u8 *jpg, sc_u32 len,
                                         const syn_spec_t *sp, sc_u32 mode,
                                         sc_u32 exp_w, sc_u32 exp_h,
                                         sc_u32 exp_mx0, sc_u32 exp_my0,
                                         sc_u32 exp_fl35) {
    CHK(len >= 64u);
    CHKEQ(jpg[0], 0xFFu); CHKEQ(jpg[1], 0xD8u);
    CHKEQ(jpg[len - 2u], 0xFFu); CHKEQ(jpg[len - 1u], 0xD9u);

    /* Walk markers: verify EXIF tags, 0 MPF APP2, XMP preserved, DQT exact, SOF0 exact, complete DHT! */
    sc_u32 pos = 2u;
    int saw_exif = 0, saw_mpf = 0, saw_xmp = 0, saw_sof = 0, saw_sos = 0;
    sc_u32 got_w = 0u, got_h = 0u, got_nc = 0u;

    memset(vsc, 0, sizeof(*vsc));
    while (pos + 4u <= len) {
        CHKEQ(jpg[pos], 0xFFu);
        pos++;
        while (pos < len && jpg[pos] == 0xFFu) pos++;
        sc_u8 mk = jpg[pos++];
        if (mk == 0xD9u) break;
        sc_u16 seglen = sc_rd16_be(jpg + pos);
        sc_u32 pay_off = pos + 2u;
        sc_u32 pay_len = (sc_u32)seglen - 2u;
        CHK(pay_off + pay_len <= len);

        if (mk == 0xE1u && pay_len >= 6u && sc_rd32_be(jpg + pay_off) == 0x45786966u) {
            saw_exif = 1;
            const sc_u8 *t = jpg + pay_off + 6u;
            int le = (sc_rd32_be(t) == 0x49492A00u) ? 1 : 0;
            CHKEQ(le, sp->exif_le);
            sc_u32 vsz = sp->exif_long ? 4u : 2u;
            /* Check IFD0 0x0100 & 0x0101 */
            CHKEQ(scrp_exif_rd(t + 0x0Au + 8u, le, vsz), exp_w);
            CHKEQ(scrp_exif_rd(t + 0x16u + 8u, le, vsz), exp_h);
            /* Check ExifIFD 0xA002, 0xA003, 0xA405 */
            CHKEQ(scrp_exif_rd(t + 0x42u + 8u, le, vsz), exp_w);
            CHKEQ(scrp_exif_rd(t + 0x4Eu + 8u, le, vsz), exp_h);
            CHKEQ(scrp_exif_rd(t + 0x5Au + 8u, le, 2u),  exp_fl35);
            /* Check IFD1 thumbnail 0x0100/0x0101 MUST remain 160x120! */
            CHKEQ(scrp_exif_rd(t + 0x72u + 8u, le, 2u),  160u);
            CHKEQ(scrp_exif_rd(t + 0x7Eu + 8u, le, 2u),  120u);
        } else if (mk == 0xE1u && pay_len >= 12u && memcmp(jpg + pay_off, "http://ns.", 10u) == 0) {
            saw_xmp = 1;
        } else if (mk == 0xE2u && pay_len >= 4u && memcmp(jpg + pay_off, "MPF\0", 4u) == 0) {
            saw_mpf = 1;
        } else if (mk == 0xDBu) {
            sc_u8 tq = jpg[pay_off] & 0x0Fu;
            CHK(tq <= 1u);
            for (sc_u32 z = 0u; z < 64u; z++) {
                sc_u8 exp_q = (tq == 0u) ? (sc_u8)(2u + (z % 13u)) : (sc_u8)(3u + (z % 17u));
                CHKEQ(jpg[pay_off + 1u + z], exp_q);
            }
        } else if (mk == 0xC0u) {
            saw_sof = 1;
            got_h  = sc_rd16_be(jpg + pay_off + 1u);
            got_w  = sc_rd16_be(jpg + pay_off + 3u);
            got_nc = jpg[pay_off + 5u];
            CHKEQ(got_w, exp_w);
            CHKEQ(got_h, exp_h);
            CHKEQ(got_nc, sp->ncomp);
        } else if (mk == 0xC4u) {
            sc_u32 o = 0u;
            while (o < pay_len) {
                sc_u8 info = jpg[pay_off + o++];
                sc_u8 tc = info >> 4u, th = info & 0x0Fu;
                struct scrp_huff_dec *hd = (tc == 0u) ? &vsc->dc_dec[th] : &vsc->ac_dec[th];
                sc_u32 sum = 0u;
                for (sc_u32 l = 1u; l <= 16u; l++) { hd->bits[l] = jpg[pay_off + o++]; sum += hd->bits[l]; }
                memcpy(hd->huffval, jpg + pay_off + o, sum);
                o += sum;
                CHKEQ(scrp_build_huff_dec(hd), SCRP_OK);
                /* Verify output DHT is 100% complete! */
                CHK(scrp_dht_complete_nvals(hd, tc != 0u) > 0u);
            }
        } else if (mk == 0xDAu) {
            saw_sos = 1;
            vsc->ncomp = (sc_u8)got_nc;
            for (sc_u32 c = 0u; c < got_nc; c++) {
                sc_u8 tdta = jpg[pay_off + 2u + 2u * c];
                vsc->comp[c].dc_tbl = tdta >> 4u;
                vsc->comp[c].ac_tbl = tdta & 0x0Fu;
            }
            pos = pay_off + pay_len;
            break;
        }
        pos = pay_off + pay_len;
    }

    CHKEQ(saw_exif, 1);
    CHKEQ(saw_mpf, 0); /* Stale Sony MPF MUST be stripped! */
    if (sp->include_xmp) CHKEQ(saw_xmp, 1);
    CHKEQ(saw_sof, 1);
    CHKEQ(saw_sos, 1);

    /* Decode EVERY MCU block from the cropped output bitstream and assert 0-error DCT parity! */
    struct scrp_mem_io mio;
    memset(&mio, 0, sizeof(mio));
    mio.src = jpg + pos;
    mio.src_len = len - pos;
    vsc->read_cb = scrp_mem_read_cb;
    vsc->cb_ctx  = &mio;

    sc_u32 mcu_w = (sc_u32)sp->hs0 * 8u, mcu_h = (sc_u32)sp->vs0 * 8u;
    sc_u32 out_mx = exp_w / mcu_w, out_my = exp_h / mcu_h;
    sc_u32 y_cnt  = (sc_u32)sp->hs0 * (sc_u32)sp->vs0;
    sc_i16 got_zz[64], exp_zz[64];
    sc_u32 blocks_checked = 0u, mismatches = 0u;

    for (sc_u32 my = 0u; my < out_my; my++) {
        for (sc_u32 mx = 0u; mx < out_mx; mx++) {
            for (sc_u32 yk = 0u; yk < y_cnt; yk++) {
                if (!scrp_decode_block_zz(vsc, 0u, 1, got_zz)) { mismatches++; break; }
                syn_make_block_zz(exp_mx0 + mx, exp_my0 + my, 0u, yk, sp->sparse_fast, exp_zz);
                if (sp->incomplete_dc_dht) exp_zz[0] = (sc_i16)(exp_zz[0] / 4);
                if (memcmp(got_zz, exp_zz, sizeof(got_zz)) != 0) mismatches++;
                blocks_checked++;
            }
            if (sp->ncomp > 1u) {
                for (sc_u32 c = 1u; c <= 2u; c++) {
                    if (!scrp_decode_block_zz(vsc, c, 1, got_zz)) { mismatches++; break; }
                    syn_make_block_zz(exp_mx0 + mx, exp_my0 + my, c, 0u, sp->sparse_fast, exp_zz);
                    if (memcmp(got_zz, exp_zz, sizeof(got_zz)) != 0) mismatches++;
                    blocks_checked++;
                }
            }
        }
    }
    CHKEQ(mismatches, 0u);
    CHK(blocks_checked == out_mx * out_my * (y_cnt + ((sp->ncomp > 1u) ? 2u : 0u)));
    vsc->cb_ctx = NULL;
    (void)mode;
}

/* =========================================================================
 * Test 1: Crop Dimensions, Focal Length, Labels, Toasts & DCIM Path Helpers
 * ========================================================================= */
static void test_math_and_strings(void) {
    sc_u32 cw = 0u, ch = 0u, mx0 = 0u, my0 = 0u;

    /* Exact Sony a7C II 33 MP 7008x4672 (4:2:0 / 4:2:2 / 4:4:4) */
    CHK(scrp_calc_crop_dims(7008u, 4672u, SCRP_MODE_14X, 16u, 16u, &cw, &ch, &mx0, &my0) == 1);
    CHKEQ(cw, 4992u); CHKEQ(ch, 3328u); CHKEQ(mx0 * 16u, 1008u); CHKEQ(my0 * 16u, 672u);
    CHKEQ(cw % 16u, 0u); CHKEQ(ch % 16u, 0u);

    CHK(scrp_calc_crop_dims(7008u, 4672u, SCRP_MODE_20X, 16u, 16u, &cw, &ch, &mx0, &my0) == 1);
    CHKEQ(cw, 3504u); CHKEQ(ch, 2336u); CHKEQ(mx0 * 16u, 1744u); CHKEQ(my0 * 16u, 1168u);
    CHKEQ(cw % 16u, 0u); CHKEQ(ch % 16u, 0u);

    /* 4:2:2 (16x8 MCU) & 4:4:4 (8x8 MCU) also stay strictly 16-px aligned! */
    CHK(scrp_calc_crop_dims(7008u, 4672u, SCRP_MODE_14X, 16u, 8u, &cw, &ch, &mx0, &my0) == 1);
    CHKEQ(cw, 4992u); CHKEQ(ch, 3328u);
    CHK(scrp_calc_crop_dims(7008u, 4672u, SCRP_MODE_20X, 8u, 8u, &cw, &ch, &mx0, &my0) == 1);
    CHKEQ(cw, 3504u); CHKEQ(ch, 2336u);

    /* Sony M (4608x3072) & S (3504x2336) & small (640x480) */
    CHK(scrp_calc_crop_dims(4608u, 3072u, SCRP_MODE_14X, 16u, 16u, &cw, &ch, &mx0, &my0) == 1);
    CHKEQ(cw, 3280u); CHKEQ(ch, 2192u);
    CHK(scrp_calc_crop_dims(3504u, 2336u, SCRP_MODE_20X, 16u, 16u, &cw, &ch, &mx0, &my0) == 1);
    CHKEQ(cw, 1744u); CHKEQ(ch, 1168u);
    CHK(scrp_calc_crop_dims(640u, 480u, SCRP_MODE_14X, 16u, 16u, &cw, &ch, &mx0, &my0) == 1);
    CHKEQ(cw, 448u); CHKEQ(ch, 336u);

    /* Reject Off, invalid mode, too small, too large, invalid MCU */
    CHKEQ(scrp_calc_crop_dims(7008u, 4672u, SCRP_MODE_OFF, 16u, 16u, &cw, &ch, &mx0, &my0), 0);
    CHKEQ(scrp_calc_crop_dims(7008u, 4672u, 9u, 16u, 16u, &cw, &ch, &mx0, &my0), 0);
    CHKEQ(scrp_calc_crop_dims(48u, 48u, SCRP_MODE_14X, 16u, 16u, &cw, &ch, &mx0, &my0), 0);
    CHKEQ(scrp_calc_crop_dims(20000u, 10000u, SCRP_MODE_14X, 16u, 16u, &cw, &ch, &mx0, &my0), 0);
    CHKEQ(scrp_calc_crop_dims(7008u, 4672u, SCRP_MODE_14X, 32u, 16u, &cw, &ch, &mx0, &my0), 0);

    /* Focal length normalization & 35mm-eq rounding */
    CHKEQ(scrp_normalize_focal_x10(0u), 0u);
    CHKEQ(scrp_normalize_focal_x10(350u), 35u);
    CHKEQ(scrp_normalize_focal_x10(496u), 50u);
    CHKEQ(scrp_normalize_focal_x10(240u), 24u);
    CHKEQ(scrp_normalize_focal_x10(99999u), 0u);

    CHKEQ(scrp_calc_equiv_focal_mm(35u, SCRP_MODE_14X), 49u);
    CHKEQ(scrp_calc_equiv_focal_mm(35u, SCRP_MODE_20X), 70u);
    CHKEQ(scrp_calc_equiv_focal_mm(50u, SCRP_MODE_14X), 71u);
    CHKEQ(scrp_calc_equiv_focal_mm(50u, SCRP_MODE_20X), 100u);
    CHKEQ(scrp_calc_equiv_focal_mm(28u, SCRP_MODE_14X), 40u);
    CHKEQ(scrp_calc_equiv_focal_mm(0u,  SCRP_MODE_14X), 0u);

    /* Concise in-frame optical focal tag ("49MM"/"70MM"/"1.4X"/"2.0X") + toast formatting */
    char ftag[12];
    CHK(scrp_format_frame_tag(ftag, SCRP_MODE_14X, 35u) > 0u);
    CHK(strcmp(ftag, "49MM") == 0);
    CHK(scrp_format_frame_tag(ftag, SCRP_MODE_20X, 35u) > 0u);
    CHK(strcmp(ftag, "70MM") == 0);
    CHK(scrp_format_frame_tag(ftag, SCRP_MODE_14X, 0u) > 0u);
    CHK(strcmp(ftag, "1.4X") == 0);
    CHK(scrp_format_frame_tag(ftag, SCRP_MODE_20X, 0u) > 0u);
    CHK(strcmp(ftag, "2.0X") == 0);

    char pill[20], toast[48];
    CHK(scrp_format_pill_text(pill, SCRP_MODE_14X, 35u) > 0u);
    CHK(strcmp(pill, "1.4X * 49MM") == 0);
    CHK(scrp_format_pill_text(pill, SCRP_MODE_20X, 35u) > 0u);
    CHK(strcmp(pill, "2.0X * 70MM") == 0);
    CHK(scrp_format_pill_text(pill, SCRP_MODE_14X, 0u) > 0u);
    CHK(strcmp(pill, "1.4X CROP") == 0);
    CHK(scrp_format_pill_text(pill, SCRP_MODE_20X, 0u) > 0u);
    CHK(strcmp(pill, "2.0X CROP") == 0);

    CHK(scrp_format_mode_toast(toast, SCRP_MODE_OFF, 35u) > 0u);
    CHK(strcmp(toast, "STEP CROP * OFF (1.0X FULL)") == 0);
    CHK(scrp_format_mode_toast(toast, SCRP_MODE_14X, 35u) > 0u);
    CHK(strcmp(toast, "STEP CROP 1.4X * 16.8MP (49MM EQ)") == 0);
    CHK(scrp_format_mode_toast(toast, SCRP_MODE_20X, 35u) > 0u);
    CHK(strcmp(toast, "STEP CROP 2.0X * 8.3MP (70MM EQ)") == 0);
    CHK(scrp_format_save_toast(toast, 42u, SCRP_MODE_14X) > 0u);
    CHK(strcmp(toast, "1.4X SAVED * 104CROP/CROP_0042") == 0);

    /* DCIM dir filter & sequence parser */
    CHKEQ(scrp_is_camera_dcim_dir("100MSDCF"), 1);
    CHKEQ(scrp_is_camera_dcim_dir("10050829"), 1);
    CHKEQ(scrp_is_camera_dcim_dir("104CROP"),  0);
    CHKEQ(scrp_is_camera_dcim_dir("105UHDR"),  0);
    CHKEQ(scrp_is_camera_dcim_dir("104CDNG"),  0);
    CHKEQ(scrp_is_camera_dcim_dir("103RAWN"),  0);
    CHKEQ(scrp_is_camera_dcim_dir("102MOTN"),  0);
    CHKEQ(scrp_is_camera_dcim_dir("101CLEAN"), 0);
    CHKEQ(scrp_is_camera_dcim_dir(".."),       0);

    sc_u32 seq = 0u;
    CHKEQ(scrp_parse_out_seq("CROP_0001.JPG", &seq), 1); CHKEQ(seq, 1u);
    CHKEQ(scrp_parse_out_seq("crop_0123.jpg", &seq), 1); CHKEQ(seq, 123u);
    CHKEQ(scrp_parse_out_seq("CROP_0001.TMP", &seq), 0);
    CHKEQ(scrp_parse_out_seq("DSC00001.JPG",  &seq), 0);

    char outn[24];
    CHK(scrp_format_out_name(outn, (sc_u32)sizeof(outn), 7u, ".JPG") > 0u);
    CHK(strcmp(outn, "CROP_0007.JPG") == 0);
    CHK(strcmp(scrp_path_basename("C:/DCIM/104CROP/CROP_0007.JPG"), "CROP_0007.JPG") == 0);

    /* SD Flush Stability Barrier */
    scrp_size_barrier_t bar;
    memset(&bar, 0, sizeof(bar));
    CHKEQ(scrp_barrier_step(&bar, 1u, 111u, 5000000ULL), 0); /* STILL_STAT busy -> reset */
    CHKEQ(scrp_barrier_step(&bar, 0u, 111u, 5000000ULL), 0); /* Poll 1 */
    CHKEQ(scrp_barrier_step(&bar, 0u, 111u, 5000512ULL), 0); /* Still growing -> reset to 1 */
    CHKEQ(scrp_barrier_step(&bar, 0u, 111u, 5000512ULL), 1); /* Poll 2 unchanged -> READY! */
}

/* =========================================================================
 * Test 2: Lossless Streaming JPEG Crop + EXIF II/MM + Real 7008x4672 Bitstream!
 * ========================================================================= */
static void test_lossless_jpeg_crop_and_exif(const char *dump_dir) {
    struct scrp_scratch *sc  = (struct scrp_scratch *)calloc(1u, sizeof(struct scrp_scratch));
    struct scrp_scratch *vsc = (struct scrp_scratch *)calloc(1u, sizeof(struct scrp_scratch));
    sc_u32 buf_cap = 2u * 1024u * 1024u;
    sc_u8 *src_buf = (sc_u8 *)malloc(buf_cap);
    sc_u8 *dst_buf = (sc_u8 *)malloc(buf_cap);
    CHK(sc && vsc && src_buf && dst_buf);

    /* Case A: 4:2:0 with DRI=7, TIFF II (LE) SHORT, MPF + XMP -> 1.4x & 2.0x */
    {
        syn_spec_t sp = { 320u, 240u, 3u, 2u, 2u, 7u, 1, 0, 35u, 1, 1, 0, 0 };
        sc_u32 slen = syn_build_jpeg(&sp, src_buf, buf_cap);
        CHK(slen > 1000u);

        sc_u32 dlen = 0u, ow = 0u, oh = 0u;
        CHKEQ(scrp_crop_jpeg_mem(sc, src_buf, slen, dst_buf, buf_cap, &dlen,
                                 SCRP_MODE_14X, 50u, &ow, &oh), SCRP_OK);
        sc_u32 ew = 0u, eh = 0u, mx0 = 0u, my0 = 0u;
        CHK(scrp_calc_crop_dims(320u, 240u, SCRP_MODE_14X, 16u, 16u, &ew, &eh, &mx0, &my0) == 1);
        CHKEQ(ow, ew); CHKEQ(oh, eh);
        CHKEQ(sc->exif_stats.patched_0100, 1u);
        CHKEQ(sc->exif_stats.patched_0101, 1u);
        CHKEQ(sc->exif_stats.patched_a002, 1u);
        CHKEQ(sc->exif_stats.patched_a003, 1u);
        CHKEQ(sc->exif_stats.patched_a405, 1u);
        CHKEQ(sc->exif_stats.new_fl35, 49u);
        verify_cropped_jpeg_lossless(vsc, dst_buf, dlen, &sp, SCRP_MODE_14X, ew, eh, mx0, my0, 49u);

        /* Same source @ 2.0x */
        CHKEQ(scrp_crop_jpeg_mem(sc, src_buf, slen, dst_buf, buf_cap, &dlen,
                                 SCRP_MODE_20X, 50u, &ow, &oh), SCRP_OK);
        CHK(scrp_calc_crop_dims(320u, 240u, SCRP_MODE_20X, 16u, 16u, &ew, &eh, &mx0, &my0) == 1);
        CHKEQ(ow, ew); CHKEQ(oh, eh);
        verify_cropped_jpeg_lossless(vsc, dst_buf, dlen, &sp, SCRP_MODE_20X, ew, eh, mx0, my0, 70u);
    }

    /* Case B: 4:2:2 without DRI, TIFF MM (Big-Endian) LONG, 50mm -> 71mm (1.4x) / 100mm (2.0x) */
    {
        syn_spec_t sp = { 384u, 256u, 3u, 2u, 1u, 0u, 0, 1, 50u, 1, 0, 0, 0 };
        sc_u32 slen = syn_build_jpeg(&sp, src_buf, buf_cap);
        sc_u32 dlen = 0u, ow = 0u, oh = 0u, ew = 0u, eh = 0u, mx0 = 0u, my0 = 0u;
        CHKEQ(scrp_crop_jpeg_mem(sc, src_buf, slen, dst_buf, buf_cap, &dlen,
                                 SCRP_MODE_14X, 0u, &ow, &oh), SCRP_OK);
        CHK(scrp_calc_crop_dims(384u, 256u, SCRP_MODE_14X, 16u, 8u, &ew, &eh, &mx0, &my0) == 1);
        CHKEQ(ow, ew); CHKEQ(oh, eh);
        verify_cropped_jpeg_lossless(vsc, dst_buf, dlen, &sp, SCRP_MODE_14X, ew, eh, mx0, my0, 71u);
    }

    /* Case C: 4:4:4 with DRI=5, manual lens (EXIF fl35=0 -> fallback_fl=28mm -> 56mm @ 2.0x) */
    {
        syn_spec_t sp = { 256u, 192u, 3u, 1u, 1u, 5u, 1, 0, 0u, 0, 0, 0, 0 };
        sc_u32 slen = syn_build_jpeg(&sp, src_buf, buf_cap);
        sc_u32 dlen = 0u, ow = 0u, oh = 0u, ew = 0u, eh = 0u, mx0 = 0u, my0 = 0u;
        CHKEQ(scrp_crop_jpeg_mem(sc, src_buf, slen, dst_buf, buf_cap, &dlen,
                                 SCRP_MODE_20X, 28u, &ow, &oh), SCRP_OK);
        CHK(scrp_calc_crop_dims(256u, 192u, SCRP_MODE_20X, 8u, 8u, &ew, &eh, &mx0, &my0) == 1);
        verify_cropped_jpeg_lossless(vsc, dst_buf, dlen, &sp, SCRP_MODE_20X, ew, eh, mx0, my0, 56u);
    }

    /* Case D: Grayscale (1 comp) + Incomplete custom DC DHT (tests Annex K auto-upgrade!) */
    {
        syn_spec_t sp = { 240u, 160u, 1u, 1u, 1u, 0u, 0, 0, 85u, 0, 0, 0, 1 };
        sc_u32 slen = syn_build_jpeg(&sp, src_buf, buf_cap);
        sc_u32 dlen = 0u, ow = 0u, oh = 0u, ew = 0u, eh = 0u, mx0 = 0u, my0 = 0u;
        CHKEQ(scrp_crop_jpeg_mem(sc, src_buf, slen, dst_buf, buf_cap, &dlen,
                                 SCRP_MODE_14X, 0u, &ow, &oh), SCRP_OK);
        CHK(scrp_calc_crop_dims(240u, 160u, SCRP_MODE_14X, 8u, 8u, &ew, &eh, &mx0, &my0) == 1);
        verify_cropped_jpeg_lossless(vsc, dst_buf, dlen, &sp, SCRP_MODE_14X, ew, eh, mx0, my0, 120u);
    }

    /* Case E: FULL 33 MP Sony a7C II 7008x4672 Baseline JPEG (4:2:0 + DRI=438 + Sony MPF)!
     * Verifies EXACT 4992x3328 (1.4x) & 3504x2336 (2.0x) lossless cropped bitstreams! */
    {
        sc_u32 big_cap = 8u * 1024u * 1024u;
        sc_u8 *big_src = (sc_u8 *)malloc(big_cap);
        sc_u8 *big_dst = (sc_u8 *)malloc(big_cap);
        CHK(big_src && big_dst);

        syn_spec_t sp = { 7008u, 4672u, 3u, 2u, 2u, 438u, 1, 0, 35u, 1, 0, 1, 0 };
        sc_u32 slen = syn_build_jpeg(&sp, big_src, big_cap);
        CHK(slen > 500000u && slen < big_cap);

        /* 1.4x -> 4992x3328 (49mm eq) */
        sc_u32 dlen = 0u, ow = 0u, oh = 0u;
        CHKEQ(scrp_crop_jpeg_mem(sc, big_src, slen, big_dst, big_cap, &dlen,
                                 SCRP_MODE_14X, 35u, &ow, &oh), SCRP_OK);
        CHKEQ(ow, 4992u); CHKEQ(oh, 3328u);
        verify_cropped_jpeg_lossless(vsc, big_dst, dlen, &sp, SCRP_MODE_14X, 4992u, 3328u, 63u, 42u, 49u);
        if (dump_dir && dump_dir[0]) {
            char p[512];
            snprintf(p, sizeof(p), "%s/sample_crop_14x.jpg", dump_dir);
            FILE *fp = fopen(p, "wb");
            CHK(fp != NULL);
            if (fp) { CHKEQ(fwrite(big_dst, 1u, dlen, fp), dlen); fclose(fp); }
        }

        /* 2.0x -> 3504x2336 (70mm eq) */
        CHKEQ(scrp_crop_jpeg_mem(sc, big_src, slen, big_dst, big_cap, &dlen,
                                 SCRP_MODE_20X, 35u, &ow, &oh), SCRP_OK);
        CHKEQ(ow, 3504u); CHKEQ(oh, 2336u);
        verify_cropped_jpeg_lossless(vsc, big_dst, dlen, &sp, SCRP_MODE_20X, 3504u, 2336u, 109u, 73u, 70u);
        if (dump_dir && dump_dir[0]) {
            char p[512];
            snprintf(p, sizeof(p), "%s/sample_crop_20x.jpg", dump_dir);
            FILE *fp = fopen(p, "wb");
            CHK(fp != NULL);
            if (fp) { CHKEQ(fwrite(big_dst, 1u, dlen, fp), dlen); fclose(fp); }
        }

        free(big_src);
        free(big_dst);
    }

    /* Case E2: Wave 52D Native BIONZ XR mpr::RecordStill buffers (headerless FFDB main_jpg + 0xA4-prefixed screen_nail + standalone exif_src)! */
    {
        syn_spec_t sp = { 320u, 240u, 3u, 2u, 2u, 0u, 1, 0, 35u, 0, 0, 0, 0 };
        sc_u32 slen = syn_build_jpeg(&sp, src_buf, buf_cap);
        /* Find FF DB offset inside standard JPEG to build a headerless BIONZ XR main_jpg buffer */
        sc_u32 dqt_off = 0u;
        for (sc_u32 i = 2u; i + 4u < slen; i++) {
            if (src_buf[i] == 0xFFu && src_buf[i + 1u] == 0xDBu) { dqt_off = i; break; }
        }
        CHK(dqt_off > 2u);
        sc_u32 dlen = 0u, ow = 0u, oh = 0u;
        CHKEQ(scrp_crop_jpeg_mem_ex(sc, src_buf + dqt_off, slen - dqt_off, dst_buf, buf_cap, &dlen,
                                    SCRP_MODE_14X, 35u, &ow, &oh), SCRP_OK);
        CHKEQ(ow, 224u); CHKEQ(oh, 160u);
        /* Output MUST stay headerless (starts with FF DB, NOT FF D8)! */
        CHK(dlen > 64u && dst_buf[0] == 0xFFu && dst_buf[1] == 0xDBu);
        /* Patch standalone exif_src and prepend it onto headerless cropped main_jpg (exact Sony mpr::RecordStill concat)! */
        sc_u8 exif_hdr[256];
        CHK(dqt_off <= sizeof(exif_hdr));
        memcpy(exif_hdr, src_buf, dqt_off);
        scrp_exif_patch_stats_t est0;
        CHKEQ(scrp_patch_exif_buf_in_place(exif_hdr, dqt_off, 224u, 160u, SCRP_MODE_14X, 35u, &est0), 1);
        memmove(dst_buf + dqt_off, dst_buf, dlen);
        memcpy(dst_buf, exif_hdr, dqt_off);
        verify_cropped_jpeg_lossless(vsc, dst_buf, dlen + dqt_off, &sp, SCRP_MODE_14X, 224u, 160u, 3u, 2u, 49u);

        /* 0xA4-prefixed Sony screen_nail buffer */
        sc_u8 *scn_in = (sc_u8 *)malloc(SCRP_SCN_PREFIX_LEN + slen);
        CHK(scn_in != NULL);
        for (sc_u32 k = 0u; k < SCRP_SCN_PREFIX_LEN; k++) scn_in[k] = (sc_u8)(k ^ 0x5Au);
        memcpy(scn_in + SCRP_SCN_PREFIX_LEN, src_buf, slen);
        CHKEQ(scrp_crop_jpeg_mem_ex(sc, scn_in, SCRP_SCN_PREFIX_LEN + slen, dst_buf, buf_cap, &dlen,
                                    SCRP_MODE_20X, 35u, &ow, &oh), SCRP_OK);
        CHKEQ(ow, 160u); CHKEQ(oh, 112u);
        CHK(memcmp(dst_buf, scn_in, SCRP_SCN_PREFIX_LEN) == 0);
        CHK(dst_buf[SCRP_SCN_PREFIX_LEN] == 0xFFu && dst_buf[SCRP_SCN_PREFIX_LEN + 1u] == 0xD8u);
        free(scn_in);

        /* Standalone exif_src in-place patcher */
        sc_u8 exif_copy[256];
        CHK(dqt_off <= sizeof(exif_copy));
        memcpy(exif_copy, src_buf, dqt_off);
        scrp_exif_patch_stats_t est;
        CHKEQ(scrp_patch_exif_buf_in_place(exif_copy, dqt_off, 4992u, 3328u, SCRP_MODE_14X, 35u, &est), 1);
        CHKEQ(est.patched_0100, 1u); CHKEQ(est.patched_0101, 1u);
        CHKEQ(est.patched_a002, 1u); CHKEQ(est.patched_a003, 1u);
        CHKEQ(est.patched_a405, 1u); CHKEQ(est.new_fl35, 49u);
    }

    /* Case F: Error rejection (bad SOI, progressive SOF2, tiny buffer overflow) */
    {
        sc_u8 bad_soi[8] = { 0x00, 0x00, 0xFF, 0xD9, 0, 0, 0, 0 };
        sc_u32 dlen = 0u;
        CHKEQ(scrp_crop_jpeg_mem(sc, bad_soi, 8u, dst_buf, buf_cap, &dlen, SCRP_MODE_14X, 0u, NULL, NULL), SCRP_ERR_NO_SOI);
        sc_u8 prog_sof2[16] = { 0xFF, 0xD8, 0xFF, 0xC2, 0x00, 0x08, 8, 0x01, 0x00, 0x01, 0x00, 1, 0xFF, 0xD9, 0, 0 };
        CHKEQ(scrp_crop_jpeg_mem(sc, prog_sof2, 14u, dst_buf, buf_cap, &dlen, SCRP_MODE_14X, 0u, NULL, NULL), SCRP_ERR_UNSUP_SOF);
    }

    free(sc); free(vsc); free(src_buf); free(dst_buf);
}

/* =========================================================================
 * Test 3: Frameline Matte Geometry, Safe-Zone (0 px Bottom Bar) & UNDER Blend
 * ========================================================================= */
static void test_frameline_and_safe_zone(void) {
    scrp_frame_rect_t fr;

    /* 640x480 LCD @ 1.4x (70.7%) and 2.0x (50.0%) */
    CHK(scrp_calc_frameline_rect(640u, 480u, 1u, SCRP_MODE_14X, &fr) == 1);
    CHKEQ(fr.safe_y0, 42u); CHKEQ(fr.safe_y1, 431u);
    CHKEQ(fr.box_w, 452u);  CHKEQ(fr.box_h, 338u);
    CHK(fr.ry0 > fr.safe_y0 && fr.ry1 < fr.safe_y1);

    CHK(scrp_calc_frameline_rect(640u, 480u, 1u, SCRP_MODE_20X, &fr) == 1);
    CHKEQ(fr.safe_y0, 42u); CHKEQ(fr.safe_y1, 431u);
    CHKEQ(fr.box_w, 320u);  CHKEQ(fr.box_h, 240u);
    CHKEQ(fr.rx0, 160u);    CHKEQ(fr.ry0, 120u);
    CHKEQ(fr.rx1, 479u);    CHKEQ(fr.ry1, 359u);

    /* Render RGBA4444 (fmt=1) on 640x480 LCD with sentinel HUD pixels */
    memset(g_h_fb4444, 0, sizeof(g_h_fb4444));
    /* Place opaque Sony HUD sentinels across top bar, matte area, box corner, and bottom bar */
    g_h_fb4444[10u * 640u + 10u]  = 0x123Fu; /* Opaque Sony top HUD -> MUST stay 0x123F! */
    g_h_fb4444[50u * 640u + 10u]  = 0xF00Fu; /* Opaque red HUD in matte -> MUST stay 0xF00F! */
    g_h_fb4444[120u * 640u + 160u]= 0x0F0Fu; /* Opaque green HUD on box corner -> MUST stay 0x0F0F! */
    g_h_fb4444[440u * 640u + 320u]= 0x456Fu; /* Opaque Sony bottom HUD -> MUST stay 0x456F! */

    CHKEQ(scrp_draw_frameline_offbitmap(g_h_fb4444, 640u, 480u, 640u, 1u, 1u, SCRP_MODE_20X, 35u, 1), 1u);

    /* Strict [42..431] HUD safe zone: ZERO modified pixels in y < 42 or y > 431 (Sony HUD untouched)! */
    CHKEQ(g_h_fb4444[10u * 640u + 10u], 0x123Fu);
    CHKEQ(g_h_fb4444[440u * 640u + 320u], 0x456Fu);
    CHKEQ(g_h_fb4444[10u * 640u + 20u], 0x0000u);
    CHKEQ(g_h_fb4444[41u * 640u + 320u], 0x0000u);
    CHKEQ(g_h_fb4444[432u * 640u + 320u], 0x0000u);
    CHKEQ(g_h_fb4444[450u * 640u + 20u], 0x0000u);

    /* Opaque Sony HUD pixels inside safe zone preserved verbatim via Porter-Duff UNDER! */
    CHKEQ(g_h_fb4444[50u * 640u + 10u], 0xF00Fu);
    CHKEQ(g_h_fb4444[120u * 640u + 160u], 0x0F0Fu);
    /* GFX100RF Surround View outer scrim inside [42..431] is semi-transparent 0x0007, interior is 100% transparent! */
    CHKEQ(g_h_fb4444[42u * 640u + 320u], SCRP_SURROUND_RGBA4444);
    CHKEQ(g_h_fb4444[431u * 640u + 320u], SCRP_SURROUND_RGBA4444);
    CHKEQ(g_h_fb4444[50u * 640u + 11u], SCRP_SURROUND_RGBA4444);
    CHKEQ(g_h_fb4444[240u * 640u + 50u], SCRP_SURROUND_RGBA4444);
    CHKEQ(g_h_fb4444[240u * 640u + 590u], SCRP_SURROUND_RGBA4444);
    CHKEQ(g_h_fb4444[240u * 640u + 320u], 0x0000u);
    CHKEQ(g_h_fb4444[150u * 640u + 200u], 0x0000u);
    CHKEQ(g_h_fb4444[330u * 640u + 420u], 0x0000u);
    /* Precision frameline: gold L-bracket at corner (161, 120), white line at midpoint (320, 120)! */
    CHKEQ(g_h_fb4444[120u * 640u + 161u], 0xFA2Fu);
    CHKEQ(g_h_fb4444[120u * 640u + 320u], 0xFFFEu);
    /* Verify ZERO bulky top-left pill box outside crop rect (pure scrim 0x0007 above fr.ry0!) */
    CHKEQ(g_h_fb4444[110u * 640u + 165u], SCRP_SURROUND_RGBA4444);
    /* Verify subtle focal tag ("70MM") is rendered neatly INSIDE top-right corner of crop box [445..475, 124..134]! */
    sc_u32 tag_lit = 0u;
    for (sc_u32 y = 124u; y <= 134u; y++) {
        for (sc_u32 x = 445u; x <= 475u; x++) {
            if (g_h_fb4444[y * 640u + x] == 0xFFFEu) tag_lit++;
        }
    }
    CHK(tag_lit >= 20u);
    /* Verify idempotency: second draw over scrim MUST NOT darken alpha past 0x0007! */
    CHKEQ(scrp_draw_frameline_offbitmap_ex(g_h_fb4444, 640u, 480u, 640u, 1u, 1u, SCRP_MODE_20X, 35u, 1, 1), 1u);
    CHKEQ(g_h_fb4444[50u * 640u + 11u], SCRP_SURROUND_RGBA4444);
    CHKEQ(g_h_fb4444[10u * 640u + 20u], 0x0000u);

    /* Surround View OFF (surround_view=0): outer region stays 100% transparent, framelines stay crisp! */
    memset(g_h_fb4444, 0, sizeof(g_h_fb4444));
    CHKEQ(scrp_draw_frameline_offbitmap_ex(g_h_fb4444, 640u, 480u, 640u, 1u, 1u, SCRP_MODE_20X, 35u, 1, 0), 1u);
    CHKEQ(g_h_fb4444[50u * 640u + 11u], 0x0000u);
    CHKEQ(g_h_fb4444[240u * 640u + 50u], 0x0000u);
    CHKEQ(g_h_fb4444[240u * 640u + 320u], 0x0000u);
    CHKEQ(g_h_fb4444[120u * 640u + 161u], 0xFA2Fu);
    CHKEQ(g_h_fb4444[120u * 640u + 320u], 0xFFFEu);

    /* 1024x768 EVF ABGR8888 (fmt=2): strict safe-zone [68..689] + 0x78000000 outer scrim + 0x00000000 interior! */
    memset(g_h_fb8888, 0, sizeof(g_h_fb8888));
    g_h_fb8888[12u * 1024u + 12u]  = 0xFF112233u; /* Opaque EVF top HUD */
    g_h_fb8888[720u * 1024u + 50u] = 0xFF445566u; /* Opaque EVF bottom HUD */
    g_h_fb8888[80u * 1024u + 20u]  = 0xFFAA5511u; /* Opaque EVF HUD inside safe zone */
    CHKEQ(scrp_draw_frameline_offbitmap_ex(g_h_fb8888, 1024u, 768u, 1024u, 2u, 2u, SCRP_MODE_14X, 50u, 1, 1), 1u);
    CHKEQ(g_h_fb8888[12u * 1024u + 12u], 0xFF112233u);
    CHKEQ(g_h_fb8888[720u * 1024u + 50u], 0xFF445566u);
    CHKEQ(g_h_fb8888[12u * 1024u + 100u], 0x00000000u);  /* Outside safe zone top -> untouched! */
    CHKEQ(g_h_fb8888[720u * 1024u + 100u], 0x00000000u); /* Outside safe zone bottom -> untouched! */
    CHKEQ(g_h_fb8888[80u * 1024u + 20u], 0xFFAA5511u);   /* Opaque HUD preserved verbatim */
    CHKEQ(g_h_fb8888[80u * 1024u + 100u], SCRP_SURROUND_ABGR8888);  /* Outer safe-zone dark scrim */
    CHKEQ(g_h_fb8888[680u * 1024u + 100u], SCRP_SURROUND_ABGR8888); /* Outer safe-zone dark scrim */
    CHKEQ(g_h_fb8888[384u * 1024u + 512u], 0x00000000u); /* Interior crop 100% transparent! */
}

/* =========================================================================
 * Test 4: Full Runtime State Machine (`step_crop_block.c` Callbacks & Hooks)
 * ========================================================================= */
static void test_runtime_state_machine(void) {
    memset(&g_host_scrp_data, 0, sizeof(g_host_scrp_data));
    g_h_sysmode = 2u; g_h_top_sid = 0u; g_h_rec_status = 0u; g_h_still_stat = 0u;
    g_h_focal_x10 = 350u; g_h_xpan_active = 0u; g_h_ops_attached = 0u;
    g_h_now_ms = 1000ULL; g_h_c2_held = 0u; g_h_natv_card = 0u;
    g_h_pill_clears = 0u; g_h_toast_cnt = 0u; g_h_toast_ms = 0u;
    g_h_fb_ptr = g_h_fb4444; g_h_fb_w = 640u; g_h_fb_h = 480u; g_h_fb_rowpx = 640u; g_h_fb_fmt = 1u;

    /* 1. Initial Off state: avail=0 in Stills, 1 in Movie/Playback; mmap_live==0; ops_hooked==0 */
    CHKEQ(step_crop_cond(), 1u);
    CHKEQ(step_crop_avail(), 0u);
    CHKEQ(g_host_scrp_data.label, 1u);
    CHKEQ(step_crop_get(), 0u);
    CHKEQ(g_host_scrp_data.mmap_live, 0u);
    CHKEQ(g_host_scrp_data.ops_hooked, 0u);

    g_h_sysmode = 3u; CHKEQ(step_crop_avail(), 1u);
    CHKEQ(step_crop_commit(637u), 0u); /* Refused in Movie! */
    CHKEQ(step_crop_get(), 0u);
    g_h_sysmode = 4u; CHKEQ(step_crop_avail(), 1u);
    g_h_sysmode = 2u;

    /* 2. Commit 1.4x (alias 637) -> attaches ops, publishes NATV pill "1.4X * 49MM", emits toast */
    step_crop_set(1u);
    CHKEQ(step_crop_get(), 1u);
    CHKEQ(step_crop_commit(637u), 1u);
    CHKEQ(step_crop_get(), 1u);
    CHKEQ(g_host_scrp_data.mode, 1u);
    CHKEQ(g_host_scrp_data.ops_hooked, 1u);
    CHKEQ(g_h_ops_attached, 1u);
    CHK(g_h_pill_clears >= 1u); /* Zero permanent bulky NATV corner pill! */
    CHKEQ(g_h_toast_ms, SCRP_TOAST_MS); /* Crisp 2.5 s UXMB toast */
    CHK(strcmp(g_h_last_toast, "STEP CROP 1.4X * 16.8MP (49MM EQ)") == 0);

    /* 3. Exercise dynamic is_dirty + preswap hooks in LiveView */
    memset(g_h_fb4444, 0, sizeof(g_h_fb4444));
    CHKEQ(step_crop_hook_is_dirty(), 1u);
    step_crop_hook_preswap();
    CHKEQ(g_host_scrp_data.was_drawn, 1u);
    CHKEQ(g_host_scrp_data.frames_blitted, 1u);

    /* 4. 0 ms Menu & Playback preemption (sid=0x2e1 Menu or sm=4 Playback draws 0 px!) */
    g_h_top_sid = 0x2e1u;
    CHKEQ(step_crop_render_offbitmap(g_h_fb4444, 640u, 480u, 640u, 1u, 2u), 0u);
    g_h_top_sid = 0u;
    CHKEQ(step_crop_render_offbitmap(g_h_fb4444, 640u, 480u, 640u, 1u, 4u), 0u);

    /* 5. Peer yield when xpan_stills is active */
    g_h_xpan_active = 1u;
    CHKEQ(step_crop_render_offbitmap(g_h_fb4444, 640u, 480u, 640u, 1u, 2u), 0u);
    CHKEQ(g_host_scrp_data.xpan_yields, 1u);
    g_h_xpan_active = 0u;

    /* 6. Worker step updates focal length dynamically (35mm -> 50mm) & crops with <= 3 FDs & mmap_live==0! */
    g_h_focal_x10 = 500u;
    g_h_poll_crops = 1;
    CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
    CHKEQ(g_host_scrp_data.focal_mm, 50u);
    CHKEQ(g_host_scrp_data.equiv_focal_mm, 71u);
    CHKEQ(g_host_scrp_data.cropped_cnt, 1u);
    CHKEQ(g_host_scrp_data.mmap_live, 0u);
    CHKEQ(g_host_scrp_data.open_fds, 0u);
    CHK(g_host_scrp_data.peak_open_fds <= SCRP_MAX_OPEN_FDS);

    /* 6B. Physical C2/Delete gestures: quick double-tap -> Surround View ON/OFF; 600 ms hold -> 1.4x <-> 2.0x! */
    {
        /* Single quick tap + 500 ms idle MUST NOT trigger either action! */
        CHKEQ(g_host_scrp_data.surround_off, 0u); /* Default-friendly: Surround View ON */
        g_h_c2_held = 1u;
        for (int k = 0; k < 2; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
        g_h_c2_held = 0u;
        for (int k = 0; k < 10; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
        CHKEQ(g_host_scrp_data.surround_off, 0u);
        CHKEQ(g_host_scrp_data.surround_toggles, 0u);
        CHKEQ(g_host_scrp_data.key_cycles, 0u);

        /* Quick double-tap (100 ms down -> 100 ms up -> 100 ms down -> up) toggles Surround View OFF (NOT 1.4x/2.0x)! */
        g_h_c2_held = 1u;
        for (int k = 0; k < 2; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1); /* 100 ms */
        g_h_c2_held = 0u;
        for (int k = 0; k < 2; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1); /* 100 ms */
        g_h_c2_held = 1u;
        for (int k = 0; k < 2; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1); /* 100 ms */
        g_h_c2_held = 0u;
        CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
        CHKEQ(g_host_scrp_data.mode, (sc_u32)SCRP_MODE_14X);
        CHKEQ(g_host_scrp_data.key_cycles, 0u);
        CHKEQ(g_host_scrp_data.surround_off, 1u);
        CHKEQ(g_host_scrp_data.surround_toggles, 1u);
        CHKEQ(g_host_scrp_data.clear_ticks, 2u);
        CHK(strcmp(g_h_last_toast, "STEP CROP \xC2\xB7 SURROUND VIEW OFF") == 0);
        /* Verify OffBitmap redraw with Surround View OFF clears outer scrim! */
        memset(g_h_fb4444, 0, sizeof(g_h_fb4444));
        CHKEQ(step_crop_hook_is_dirty(), 1u);
        step_crop_hook_preswap();
        CHKEQ(g_h_fb4444[50u * 640u + 11u], 0x0000u);
        CHKEQ(g_host_scrp_data.last_drawn_surround, 1u);

        /* Wait past 350 ms cooldown and double-tap again -> Surround View ON! */
        for (int k = 0; k < 8; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
        g_h_c2_held = 1u;
        for (int k = 0; k < 2; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
        g_h_c2_held = 0u;
        for (int k = 0; k < 2; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
        g_h_c2_held = 1u;
        for (int k = 0; k < 2; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
        g_h_c2_held = 0u;
        CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
        CHKEQ(g_host_scrp_data.surround_off, 0u);
        CHKEQ(g_host_scrp_data.surround_toggles, 2u);
        CHK(strcmp(g_h_last_toast, "STEP CROP \xC2\xB7 SURROUND VIEW ON") == 0);
        memset(g_h_fb4444, 0, sizeof(g_h_fb4444));
        CHKEQ(step_crop_hook_is_dirty(), 1u);
        step_crop_hook_preswap();
        CHKEQ(g_h_fb4444[50u * 640u + 11u], SCRP_SURROUND_RGBA4444);
        CHKEQ(g_h_fb4444[10u * 640u + 20u], 0x0000u);  /* Outside safe zone untouched! */
        CHKEQ(g_h_fb4444[240u * 640u + 320u], 0x0000u); /* Interior crop 100% transparent! */
        CHKEQ(g_host_scrp_data.last_drawn_surround, 0u);

        /* Wait past cooldown, then continuous 600 ms hold in Stills LiveView -> cycles ONCE: 1.4x -> 2.0x! */
        for (int k = 0; k < 8; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
        g_h_c2_held = 1u;
        for (int k = 0; k < 16; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1); /* 800 ms */
        CHKEQ(g_host_scrp_data.mode, (sc_u32)SCRP_MODE_20X);
        CHKEQ(g_host_scrp_data.key_cycles, 1u);
        CHKEQ(g_host_scrp_data.equiv_focal_mm, 100u);
        CHKEQ(g_h_toast_ms, SCRP_TOAST_MS);
        CHK(strcmp(g_h_last_toast, "STEP CROP 2.0X * 8.3MP (100MM EQ)") == 0);

        /* Release & hold another 650 ms -> cycles cleanly 2.0x -> 1.4x! */
        g_h_c2_held = 0u;
        CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
        g_h_c2_held = 1u;
        for (int k = 0; k < 14; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1); /* 700 ms */
        CHKEQ(g_host_scrp_data.mode, (sc_u32)SCRP_MODE_14X);
        CHKEQ(g_host_scrp_data.key_cycles, 2u);
        g_h_c2_held = 0u;
        CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);

        /* Suppressed cleanly during Menu, Playback, xpan_stills, or open NATV modal card! */
        g_h_c2_held = 1u; g_h_top_sid = 0x2e1u;
        for (int k = 0; k < 15; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
        CHKEQ(g_host_scrp_data.key_cycles, 2u);
        g_h_top_sid = 0u; g_h_natv_card = 1u;
        for (int k = 0; k < 15; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
        CHKEQ(g_host_scrp_data.key_cycles, 2u);
        g_h_natv_card = 0u; g_h_xpan_active = 1u;
        for (int k = 0; k < 15; k++) CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
        CHKEQ(g_host_scrp_data.key_cycles, 2u);
        g_h_xpan_active = 0u; g_h_c2_held = 0u;
        CHKEQ(scrp_worker_step(&g_host_scrp_data), 1);
    }

    /* 7. Commit 2.0x (alias 638) -> "STEP CROP 2.0X * 8.3MP (100MM EQ)" */
    step_crop_set(2u);
    CHKEQ(step_crop_commit(638u), 1u);
    CHKEQ(step_crop_get(), 2u);
    CHK(strcmp(g_h_last_toast, "STEP CROP 2.0X * 8.3MP (100MM EQ)") == 0);

    /* 8. Return to Off (alias 636) -> clears pill, triggers 2-FB clean wipe, stops worker */
    step_crop_set(0u);
    CHKEQ(step_crop_commit(636u), 1u);
    CHKEQ(step_crop_get(), 0u);
    CHKEQ(g_host_scrp_data.clear_ticks, 2u);
    /* Run 2 preswap wipe ticks */
    CHKEQ(step_crop_hook_is_dirty(), 1u); step_crop_hook_preswap();
    CHKEQ(step_crop_hook_is_dirty(), 1u); step_crop_hook_preswap();
    CHKEQ(g_host_scrp_data.clear_ticks, 0u);
    CHKEQ(g_host_scrp_data.was_drawn, 0u);

    /* 9. Level 38 Put-Back: detaches ops, shutdown=1, mmap_live==0, open_fds==0! */
    step_crop_set(1u); CHKEQ(step_crop_commit(637u), 1u);
    CHKEQ(g_host_scrp_data.ops_hooked, 1u);
    step_crop_putback();
    CHKEQ(g_host_scrp_data.shutdown, 1u);
    CHKEQ(g_host_scrp_data.mode, 0u);
    CHKEQ(g_host_scrp_data.ops_hooked, 0u);
    CHKEQ(g_h_ops_attached, 0u);
    CHKEQ(g_host_scrp_data.mmap_live, 0u);
    CHKEQ(g_host_scrp_data.open_fds, 0u);
    CHK(g_h_pill_clears >= 3u);

    /* 10. FD cap hard enforcement (blocks 4th simultaneous handle!) */
    CHKEQ(scrp_fd_acquire(&g_host_scrp_data), 1);
    CHKEQ(scrp_fd_acquire(&g_host_scrp_data), 1);
    CHKEQ(scrp_fd_acquire(&g_host_scrp_data), 1);
    CHKEQ(scrp_fd_acquire(&g_host_scrp_data), 0); /* 4th blocked! */
    CHKEQ(g_host_scrp_data.fd_cap_blocks, 1u);
    CHKEQ(g_host_scrp_data.peak_open_fds, 3u);
    scrp_fd_release(&g_host_scrp_data);
    scrp_fd_release(&g_host_scrp_data);
    scrp_fd_release(&g_host_scrp_data);
    CHKEQ(g_host_scrp_data.open_fds, 0u);
}

int main(int argc, char **argv) {
    const char *dump_dir = (argc >= 2) ? argv[1] : NULL;
    test_math_and_strings();
    test_lossless_jpeg_crop_and_exif(dump_dir);
    test_frameline_and_safe_zone();
    test_runtime_state_machine();

    if (g_fails != 0u) {
        fprintf(stderr, "FAILED: %u / %u assertions failed!\n", g_fails, g_checks);
        return 1;
    }
    printf("TARGET=%s ALL %u STEP_CROP UNIT ASSERTIONS PASSED\n",
#if defined(__aarch64__)
           "AArch64",
#else
           "x86_64",
#endif
           g_checks);
    return 0;
}
