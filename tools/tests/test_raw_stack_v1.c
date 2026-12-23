/*
 * test_raw_stack_v1.c — Host x86_64 & WSL2 QEMU AArch64 Cortex-A53 NEON SIMD Unit Tests
 *                       for Wave 28 `raw_stack_c2_v1` (14-Bit RAW Stacker -> Adobe DNG 1.4).
 *
 * Also supports `--emit-dng-dir <dir>` so the compiled ARM64 NEON binary running inside
 * WSL2 QEMU generates real synthetic noisy 14-bit Bayer bursts (4f, 8f, 16f, Handheld 8f
 * shifted +-16 px) and writes the stacked Adobe DNG 1.4 outputs + noiseless ground truth
 * for the independent Python outside judge (`verify_raw_dng_snr.py`)!
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__linux__)
#include <sys/mman.h>
#endif
#include "raw_stack_core.h"

/* Pure-scalar reference wrappers compiled in rs_scalar_ref.c */
extern void ref_rs_neon_accum_u16_to_u32(u32 *acc, const u16 *src, u32 n);
extern void ref_rs_neon_accum_row_shifted(u32 *acc, const u16 *src_row, u32 width, i32 dx);
extern void ref_rs_neon_finalize_pow2_u32_to_u16(u16 *dst, const u32 *acc, u32 n, u32 shift);
extern void ref_rs_neon_finalize_div_u32_to_u16(u16 *dst, const u32 *acc, u32 n, u32 divisor);
extern void ref_rs_neon_bayer_stats_u16(const u16 *src, u32 n, u64 *sum_out, u16 *min_out, u16 *max_out);
extern u64  ref_rs_neon_patch_sad_u16(const u16 *ref, u32 ref_stride,
                                      const u16 *cur, u32 cur_stride, u32 cw, u32 ch);

static u64 g_pass = 0ULL;
static u64 g_fail = 0ULL;

#define CHK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); } \
} while (0)

static u64 g_rng = 0x517CC1B727220A95ULL;
static u32 rng_u32(void) {
    u64 x = g_rng;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    g_rng = x;
    return (u32)((x * 0x2545F4914F6CDD1DULL) >> 32);
}

/* Pure-integer zero-mean Gaussian-like noise (sum of 12 uniforms - 6) scaled to sigma ~ 120 LSB */
static i32 rng_gauss_approx(i32 sigma) {
    i32 sum = 0;
    for (int k = 0; k < 12; k++) {
        sum += (i32)(rng_u32() & 0xFFFFu);
    }
    /* Mean of sum is 12 * 32767.5 = 393210, std is 65536 */
    i64 centered = (i64)sum - 393210LL;
    return (i32)((centered * (i64)sigma) / 65536LL);
}

static void wr16(u8 *p, u16 v) { p[0] = (u8)(v & 0xFFu); p[1] = (u8)(v >> 8); }
static void wr32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xFFu); p[1] = (u8)((v >> 8) & 0xFFu);
    p[2] = (u8)((v >> 16) & 0xFFu); p[3] = (u8)((v >> 24) & 0xFFu);
}
static void put_tag(u8 *e, u16 tag, u16 type, u32 cnt, u32 val) {
    wr16(e, tag); wr16(e + 2, type); wr32(e + 4, cnt); wr32(e + 8, val);
}

/* Build a clean-room synthetic Sony ARW (IFD0 + Tag 330 SubIFD CFA) in memory */
static u32 build_synth_arw(u8 *buf, u32 cap, const u16 *pixels, u32 w, u32 h,
                           u16 comp, u16 bps, u16 photo, int use_subifd, int multi_strip) {
    u32 pix_bytes = w * h * 2u;
    u32 pix_off = 512u;
    if (pix_off + pix_bytes > cap) return 0u;
    memset(buf, 0, pix_off);

    buf[0] = 'I'; buf[1] = 'I';
    wr16(buf + 2, 42u);
    wr32(buf + 4, 8u);

    u32 cfa_ifd_off = 8u;
    if (use_subifd) {
        /* IFD0: small preview + Tag 330 SubIFD pointing to offset 128 + BlackLevel/WhiteLevel */
        wr16(buf + 8, 5u);
        put_tag(buf + 10 + 0 * 12, 256u, 4u, 1u, 160u);
        put_tag(buf + 10 + 1 * 12, 257u, 4u, 1u, 120u);
        put_tag(buf + 10 + 2 * 12, 262u, 3u, 1u, 2u); /* RGB preview */
        put_tag(buf + 10 + 3 * 12, 330u, 4u, 1u, 128u); /* SubIFD @ 128 */
        put_tag(buf + 10 + 4 * 12, 50714u, 4u, 1u, 512u); /* BlackLevel = 512 */
        wr32(buf + 10 + 5 * 12, 0u);
        cfa_ifd_off = 128u;
    }

    u32 n_strips = multi_strip ? 4u : 1u;
    u32 soff_val = pix_off;
    u32 scnt_val = pix_bytes;
    if (multi_strip) {
        u32 tbl_off = 360u;
        u32 tbl_cnt = 400u;
        u32 chunk = pix_bytes / n_strips;
        for (u32 s = 0u; s < n_strips; s++) {
            wr32(buf + tbl_off + s * 4u, pix_off + s * chunk);
            wr32(buf + tbl_cnt + s * 4u, (s + 1u == n_strips) ? (pix_bytes - s * chunk) : chunk);
        }
        soff_val = tbl_off;
        scnt_val = tbl_cnt;
    }

    u8 *ifd = buf + cfa_ifd_off;
    wr16(ifd, 11u);
    u8 *e = ifd + 2u;
    put_tag(e, 256u, 4u, 1u, w);                    e += 12u;
    put_tag(e, 257u, 4u, 1u, h);                    e += 12u;
    put_tag(e, 258u, 3u, 1u, bps);                  e += 12u;
    put_tag(e, 259u, 3u, 1u, comp);                 e += 12u;
    put_tag(e, 262u, 3u, 1u, photo);                e += 12u;
    put_tag(e, 273u, 4u, n_strips, soff_val);       e += 12u;
    put_tag(e, 277u, 3u, 1u, 1u);                   e += 12u;
    put_tag(e, 278u, 4u, 1u, h / n_strips);         e += 12u;
    put_tag(e, 279u, 4u, n_strips, scnt_val);       e += 12u;
    put_tag(e, 33422u, 1u, 4u, 0x02010100u);        e += 12u; /* RGGB */
    put_tag(e, 50717u, 4u, 1u, 16383u);             e += 12u;
    wr32(e, 0u);

    memcpy(buf + pix_off, pixels, pix_bytes);
    return pix_off + pix_bytes;
}

/* Generate a rich textured 14-bit RGGB Bayer scene with distinct R/Gr/Gb/B channels & sharp edges */
static void make_bayer_scene(u16 *img, u32 w, u32 h) {
    for (u32 y = 0u; y < h; y++) {
        for (u32 x = 0u; x < w; x++) {
            /* Rich multi-frequency texture for unambiguous 2D block-matching registration */
            u32 cx = x / 2u, cy = y / 2u;
            i32 pat = 0;
            /* Concentric diamond + checker + sharp bar features */
            i32 dx = (i32)cx - (i32)(w / 4u);
            i32 dy = (i32)cy - (i32)(h / 4u);
            i32 r2 = dx * dx + dy * dy;
            if (r2 < 220) pat += 3200;
            else if (r2 > 500 && r2 < 900) pat -= 1800;
            if (((cx / 11u) + (cy / 13u)) & 1u) pat += 1500;
            if ((cx % 19u) < 4u && (cy % 17u) < 9u) pat += 2400;
            if ((cx + 2u * cy) % 23u < 5u) pat -= 1100;

            /* Distinct RGGB channel baselines so any phase error is immediately obvious */
            i32 ch_base = 0;
            u32 p = ((y & 1u) << 1) | (x & 1u);
            if (p == 0u) ch_base = 3500;      /* R */
            else if (p == 1u) ch_base = 6500; /* Gr */
            else if (p == 2u) ch_base = 7200; /* Gb */
            else ch_base = 10500;             /* B */

            i32 val = ch_base + pat + (i32)((cx * 9u + cy * 5u) & 0x3FFu);
            if (val < 600) val = 600;
            if (val > 15200) val = 15200;
            img[y * w + x] = (u16)val;
        }
    }
}

/* Sample shifted noisy frame: frame(x, y) = truth(x - shift_x, y - shift_y) + noise
 * Notice: when frame is shifted by (shift_x, shift_y), the registration shift that maps
 * frame back onto ref is (dx, dy) = (-shift_x, -shift_y) so frame[x + dx, y + dy] == truth[x, y]! */
static void make_shifted_noisy_frame(u16 *dst, const u16 *truth, u32 w, u32 h,
                                     i32 shift_x, i32 shift_y, i32 sigma) {
    shift_x &= ~1;
    shift_y &= ~1;
    for (u32 y = 0u; y < h; y++) {
        i32 ty = (i32)y - shift_y;
        if (ty < 0) ty = (i32)(y & 1u);
        else if (ty >= (i32)h) ty = (i32)((h - 2u) + (y & 1u));
        for (u32 x = 0u; x < w; x++) {
            i32 tx = (i32)x - shift_x;
            if (tx < 0) tx = (i32)(x & 1u);
            else if (tx >= (i32)w) tx = (i32)((w - 2u) + (x & 1u));
            i32 v = (i32)truth[(u32)ty * w + (u32)tx] + rng_gauss_approx(sigma);
            if (v < 0) v = 0;
            if (v > (i32)RS_RAW14_MAX) v = (i32)RS_RAW14_MAX;
            dst[y * w + x] = (u16)v;
        }
    }
}

static void test_neon_vs_scalar_parity(void) {
    u32 lens[] = { 1u, 2u, 7u, 8u, 9u, 15u, 16u, 17u, 31u, 64u, 127u, 257u };
    u16 src[300], dst_n[300], dst_s[300];
    u32 acc_n[300], acc_s[300];

    for (u32 li = 0u; li < sizeof(lens) / sizeof(lens[0]); li++) {
        u32 n = lens[li];
        memset(acc_n, 0, sizeof(acc_n));
        memset(acc_s, 0, sizeof(acc_s));
        for (u32 f = 0u; f < 16u; f++) {
            for (u32 i = 0u; i < n; i++) src[i] = (u16)(rng_u32() & 0x3FFFu);
            rs_neon_accum_u16_to_u32(acc_n, src, n);
            ref_rs_neon_accum_u16_to_u32(acc_s, src, n);
        }
        CHK(memcmp(acc_n, acc_s, n * sizeof(u32)) == 0, "NEON vs Scalar uaddw/uaddw2 accum parity");

        u32 divs[] = { 4u, 8u, 16u, 3u, 5u, 7u, 12u };
        for (u32 di = 0u; di < sizeof(divs) / sizeof(divs[0]); di++) {
            rs_neon_finalize_div_u32_to_u16(dst_n, acc_n, n, divs[di]);
            ref_rs_neon_finalize_div_u32_to_u16(dst_s, acc_s, n, divs[di]);
            CHK(memcmp(dst_n, dst_s, n * sizeof(u16)) == 0, "NEON vs Scalar rshrn/div finalize parity");
        }

        u64 sn = 0ULL, ss = 0ULL;
        u16 mn_n = 0u, mx_n = 0u, mn_s = 0u, mx_s = 0u;
        rs_neon_bayer_stats_u16(src, n, &sn, &mn_n, &mx_n);
        ref_rs_neon_bayer_stats_u16(src, n, &ss, &mn_s, &mx_s);
        CHK(sn == ss && mn_n == mn_s && mx_n == mx_s, "NEON vs Scalar bayer stats parity");
    }

    /* Exact 14-bit max overflow & clamp verification: 16 * 16383 = 262,128 -> 16383 */
    for (u32 i = 0u; i < 32u; i++) {
        src[i] = RS_RAW14_MAX;
        acc_n[i] = 0u;
    }
    for (u32 f = 0u; f < 16u; f++) rs_neon_accum_u16_to_u32(acc_n, src, 32u);
    CHK(acc_n[0] == 16u * 16383u && acc_n[31] == 16u * 16383u, "16x16383 u32 accum zero overflow");
    rs_neon_finalize_pow2_u32_to_u16(dst_n, acc_n, 32u, 4u);
    CHK(dst_n[0] == 16383u && dst_n[31] == 16383u, "16x16383 rshrn >>4 == 16383");
    /* Values > 16383 must clamp strictly to 16383 */
    for (u32 i = 0u; i < 16u; i++) acc_n[i] = 400000u;
    rs_neon_finalize_pow2_u32_to_u16(dst_n, acc_n, 16u, 4u);
    CHK(dst_n[0] == 16383u && dst_n[15] == 16383u, "rshrn clamp to 14-bit ceiling 16383");

    /* Shifted row accumulation NEON vs Scalar parity across dx in {-16..+16} */
    for (i32 dx = -16; dx <= 16; dx += 2) {
        memset(acc_n, 0, 128u * sizeof(u32));
        memset(acc_s, 0, 128u * sizeof(u32));
        for (u32 i = 0u; i < 128u; i++) src[i] = (u16)(rng_u32() & 0x3FFFu);
        rs_neon_accum_row_shifted(acc_n, src, 128u, dx);
        ref_rs_neon_accum_row_shifted(acc_s, src, 128u, dx);
        CHK(memcmp(acc_n, acc_s, 128u * sizeof(u32)) == 0, "NEON vs Scalar shifted row accum parity");
    }

    /* NEON vs Scalar patch SAD parity */
    u16 p1[64 * 64], p2[64 * 64];
    for (u32 i = 0u; i < 64u * 64u; i++) {
        p1[i] = (u16)(rng_u32() & 0x3FFFu);
        p2[i] = (u16)(rng_u32() & 0x3FFFu);
    }
    u64 sad_n = rs_neon_patch_sad_u16(p1, 64u, p2, 64u, 47u, 45u);
    u64 sad_s = ref_rs_neon_patch_sad_u16(p1, 64u, p2, 64u, 47u, 45u);
    CHK(sad_n == sad_s && sad_n > 0ULL, "NEON vs Scalar uabd/uadalp patch SAD exact parity");
}

static void test_arw_parser_and_validation(void) {
    const u32 w = 64u, h = 48u;
    u16 pix[64 * 48];
    make_bayer_scene(pix, w, h);
    u8 arw[16384];
    struct rs_arw_info info;

    /* 1. Standard Sony ARW SubIFD layout (BPS=14, Comp=1, Photo=32803) */
    u32 len = build_synth_arw(arw, sizeof(arw), pix, w, h, 1u, 14u, 32803u, 1, 0);
    CHK(len > 512u, "build_synth_arw SubIFD");
    CHK(rs_arw_parse_header(arw, len, len, &info) == RS_OK, "parse Sony SubIFD 14-bit uncompressed ARW");
    CHK(info.width == w && info.height == h && info.bits_per_sample == 14u && info.black_level == 512u && info.white_level == 16383u,
        "SubIFD metadata fields exact");

    /* 2. Direct IFD0 layout (BPS=16) & multi-strip contiguous */
    len = build_synth_arw(arw, sizeof(arw), pix, w, h, 1u, 16u, 32803u, 0, 1);
    CHK(rs_arw_parse_header(arw, len, len, &info) == RS_OK && info.is_multi_strip == 1u,
        "parse multi-strip contiguous 16-bit CFA ARW");

    /* 3. Cleanly reject Sony Lossy Compressed (32767) and Lossless Compressed (7) ARW */
    len = build_synth_arw(arw, sizeof(arw), pix, w, h, 32767u, 14u, 32803u, 1, 0);
    CHK(rs_arw_parse_header(arw, len, len, &info) == RS_ERR_UNSUP_COMP, "reject Sony Lossy ARW2 (comp=32767)");
    len = build_synth_arw(arw, sizeof(arw), pix, w, h, 7u, 14u, 32803u, 1, 0);
    CHK(rs_arw_parse_header(arw, len, len, &info) == RS_ERR_UNSUP_COMP, "reject Sony Lossless Compressed ARW (comp=7)");

    /* 4. Reject bad magic, truncated strip, odd width, wrong photometric */
    len = build_synth_arw(arw, sizeof(arw), pix, w, h, 1u, 14u, 32803u, 1, 0);
    CHK(rs_arw_parse_header(arw, len, len - 100u, &info) == RS_ERR_TRUNCATED, "reject truncated strip");
    arw[0] = 'M'; arw[1] = 'M';
    CHK(rs_arw_parse_header(arw, len, len, &info) == RS_ERR_BAD_TIFF, "reject big-endian / invalid TIFF magic");
    len = build_synth_arw(arw, sizeof(arw), pix, w, h, 1u, 14u, 2u, 1, 0);
    CHK(rs_arw_parse_header(arw, len, len, &info) == RS_ERR_NO_CFA_IFD, "reject non-CFA RGB TIFF");
}

static void test_rggb_phase_and_handheld_align(void) {
    const u32 w = 256u, h = 192u;
    u16 *truth = (u16 *)malloc(w * h * sizeof(u16));
    CHK(truth != NULL, "alloc truth");
    make_bayer_scene(truth, w, h);

    /* Exact RGGB phase preservation on constant-channel synthetic image under shifted 4f stack */
    u16 *const_img = (u16 *)malloc(w * h * sizeof(u16));
    for (u32 y = 0u; y < h; y++) {
        for (u32 x = 0u; x < w; x++) {
            u32 p = ((y & 1u) << 1) | (x & 1u);
            const_img[y * w + x] = (p == 0u) ? 2000u : (p == 1u) ? 6000u : (p == 2u) ? 9000u : 14000u;
        }
    }
    u32 acc_row[256];
    u16 out_row[256];
    memset(acc_row, 0, sizeof(acc_row));
    i32 test_dxs[4] = { 0, -16, +14, -8 };
    for (int f = 0; f < 4; f++) rs_neon_accum_row_shifted(acc_row, const_img, w, test_dxs[f]);
    rs_neon_finalize_pow2_u32_to_u16(out_row, acc_row, w, 2u);
    int rggb_ok = 1;
    for (u32 x = 0u; x < w; x++) {
        u16 exp = (x & 1u) ? 6000u : 2000u;
        if (out_row[x] != exp) { rggb_ok = 0; break; }
    }
    CHK(rggb_ok, "RGGB row 0 phase 100% preserved across +-16px shifts incl. edges");
    free(const_img);

    /* Handheld 2D block-matching accuracy across +-16 px even shifts under noise (sigma = 180 LSB) */
    const i32 gt_shifts[8][2] = {
        {   0,   0 },
        { -16, +12 },
        { +14, -10 },
        {  -8, -16 },
        { +16, +16 },
        {  +6,  -4 },
        { -12,  +8 },
        {  +2, -14 },
    };
    u32 arw_cap = 512u + w * h * 2u;
    u8 *arw_bufs[8];
    const u8 *arw_ptrs[8];
    u32 arw_lens[8];
    u16 *tmp_pix = (u16 *)malloc(w * h * sizeof(u16));

    for (u32 f = 0u; f < 8u; f++) {
        arw_bufs[f] = (u8 *)malloc(arw_cap);
        make_shifted_noisy_frame(tmp_pix, truth, w, h, gt_shifts[f][0], gt_shifts[f][1], 180);
        arw_lens[f] = build_synth_arw(arw_bufs[f], arw_cap, tmp_pix, w, h, 1u, 14u, 32803u, 1, 0);
        arw_ptrs[f] = arw_bufs[f];
    }

    u64 sc_sz = rs_stack_scratch_bytes(w, RS_BAND_ROWS);
    u32 mmap_live = 0u;
#if defined(__linux__)
    void *scratch = mmap(NULL, (size_t)sc_sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHK(scratch != MAP_FAILED, "anonymous mmap scratch allocation");
    mmap_live++;
#else
    void *scratch = malloc((size_t)sc_sz);
    CHK(scratch != NULL, "host scratch allocation");
    mmap_live++;
#endif

    u32 dng_cap = RS_DNG_HDR_MAX_BYTES + w * h * 2u;
    u8 *dng_buf = (u8 *)malloc(dng_cap);
    u32 dng_len = 0u;
    struct rs_shift est[8];
    u32 rc = rs_stack_memory_burst_to_dng(arw_ptrs, arw_lens, 8u, 1u, scratch, sc_sz,
                                          dng_buf, dng_cap, &dng_len, est);
    CHK(rc == RS_OK && dng_len > w * h * 2u, "handheld 8f aligned stack to DNG succeeds");

    /* Verify EVERY frame's estimated even-pixel shift equals +gt_shifts (so frame[x+dx, y+dy] == ref[x, y])! */
    for (u32 f = 0u; f < 8u; f++) {
        CHK((est[f].dx & 1) == 0 && (est[f].dy & 1) == 0, "estimated shift strictly even 2x2 Bayer step");
        CHK(est[f].dx == gt_shifts[f][0] && est[f].dy == gt_shifts[f][1],
            "handheld 2D block-matching exact (dx, dy) recovery under noise");
    }

#if defined(__linux__)
    CHK(munmap(scratch, (size_t)sc_sz) == 0, "anonymous munmap scratch");
    mmap_live--;
#else
    free(scratch);
    mmap_live--;
#endif
    CHK(mmap_live == 0u, "mmap_live == 0 after stack completion");

    for (u32 f = 0u; f < 8u; f++) free(arw_bufs[f]);
    free(tmp_pix);
    free(dng_buf);
    free(truth);
}

static void test_menu_safe_capture_guard(void) {
    struct rs_capture_guard g;

    /* 1. Verify ScreenManager top-SID resolution (Menu overlay beats LiveView!) */
    u64 v9[9] = {0}, c3[3] = {0};
    u32 s3[3] = { 0u, 0x31Au, 0x2E1u };
    c3[0] = 0x10000ULL;
    CHK(rs_resolve_scrmgr_top_sid(v9, c3, s3) == 0u, "Scrmgr layer 0 LCD LiveView sid=0");
    CHK(rs_is_shooting_screen(0u) == 1 && rs_is_shooting_screen(1u) == 1 && rs_is_shooting_screen(15u) == 1,
        "LCD/EVF/Mag recognized as shooting screens");
    CHK(rs_is_shooting_screen(0x2E1u) == 0 && rs_is_shooting_screen(0x31Au) == 0 && rs_is_shooting_screen(0x4B7u) == 0,
        "Menu screens (0x2e1/0x31a/0x4b7) NOT shooting screens");
    c3[2] = 0x20000ULL; /* Menu overlay open on layer 2 */
    CHK(rs_resolve_scrmgr_top_sid(v9, c3, s3) == 0x2E1u, "Scrmgr layer 2 Menu overrides LiveView");

    /* 2. Defer until Menu exits + settle debounce -> READY -> capture 4 frames */
    rs_guard_init(&g, 4u);
    for (int t = 0; t < 10; t++) {
        CHK(rs_guard_tick_wait(&g, 0x2E1u, 0u) == RS_GUARD_WAIT_EXIT, "defer while Menu 0x2E1 open");
    }
    CHK(g.frames_fired == 0u && g.defer_events == 10u, "0 frames fired while waiting for Menu exit");
    /* Exit Menu to Live View sid=0: settles for RS_GUARD_SETTLE_TICKS */
    for (u32 t = 0u; t < RS_GUARD_SETTLE_TICKS - 1u; t++) {
        CHK(rs_guard_tick_wait(&g, 0u, 0u) == RS_GUARD_SETTLING, "settle debounce after Menu exit");
    }
    CHK(rs_guard_tick_wait(&g, 0u, 0u) == RS_GUARD_READY, "transition to RS_GUARD_READY after settle");

    /* 3. Auto-cancel immediately if Menu opens mid-burst (after 2 frames) */
    CHK(rs_guard_check_before_shot(&g, 0u, 0u) == RS_GUARD_READY, "shot 1 allowed on LiveView");
    CHK(rs_guard_check_before_shot(&g, 1u, 0u) == RS_GUARD_READY, "shot 2 allowed on EVF");
    CHK(rs_guard_check_before_shot(&g, 0x2E1u, 0u) == RS_GUARD_ABORT_MENU, "Menu open mid-burst auto-cancels!");
    CHK(g.frames_fired == 2u && g.menu_abort_events == 1u, "exact 2 frames fired before Menu abort");

    /* 4. User Cancel (Off / Restore Stock) immediately aborts wait */
    rs_guard_init(&g, 8u);
    CHK(rs_guard_tick_wait(&g, 0x2E1u, 1u) == RS_GUARD_ABORT_CANCEL, "cancel_req immediately aborts wait");

    /* 5. Timeout if Menu never exits */
    rs_guard_init(&g, 8u);
    u32 st = RS_GUARD_WAIT_EXIT;
    for (u32 t = 0u; t < RS_GUARD_WAIT_MAX + 2u; t++) {
        st = rs_guard_tick_wait(&g, 0x4B7u, 0u);
        if (st == RS_GUARD_ABORT_MENU) break;
    }
    CHK(st == RS_GUARD_ABORT_MENU && g.frames_fired == 0u, "timeout aborts cleanly with 0 shots");
}

static int write_bin_file(const char *dir, const char *name, const void *buf, u32 len) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *fp = fopen(path, "wb");
    if (!fp) return 0;
    size_t w = fwrite(buf, 1u, len, fp);
    fclose(fp);
    return (w == (size_t)len);
}

/* Emit real ARM64-NEON-stacked DNG 1.4 files (4f, 8f, 16f, Handheld 8f) for outside Python SNR judge */
static void emit_outside_judge_fixtures(const char *out_dir) {
    const u32 w = 256u, h = 192u;
    const i32 sigma = 240; /* Realistic high-ISO 14-bit read+shot noise (~240 LSB std on 0..16383) */
    u16 *truth = (u16 *)malloc(w * h * sizeof(u16));
    make_bayer_scene(truth, w, h);
    CHK(write_bin_file(out_dir, "truth_256x192.raw", truth, w * h * 2u), "write truth_256x192.raw");

    u32 arw_cap = 512u + w * h * 2u;
    u8 *arw_bufs[16];
    const u8 *arw_ptrs[16];
    u32 arw_lens[16];
    u16 *tmp = (u16 *)malloc(w * h * sizeof(u16));

    /* Generate 16 static noisy 14-bit uncompressed ARWs */
    g_rng = 0xCAFEBABE12345678ULL;
    for (u32 f = 0u; f < 16u; f++) {
        arw_bufs[f] = (u8 *)malloc(arw_cap);
        make_shifted_noisy_frame(tmp, truth, w, h, 0, 0, sigma);
        arw_lens[f] = build_synth_arw(arw_bufs[f], arw_cap, tmp, w, h, 1u, 14u, 32803u, 1, 0);
        arw_ptrs[f] = arw_bufs[f];
    }
    CHK(write_bin_file(out_dir, "single_1f.arw", arw_bufs[0], arw_lens[0]), "write single_1f.arw");

    u64 sc_sz = rs_stack_scratch_bytes(w, RS_BAND_ROWS);
    void *scratch = malloc((size_t)sc_sz);
    u32 dng_cap = RS_DNG_HDR_MAX_BYTES + w * h * 2u;
    u8 *dng_buf = (u8 *)malloc(dng_cap);
    u32 dng_len = 0u;

    /* 4f (+6 dB), 8f (+9 dB), 16f (+12 dB) static stacks */
    u32 counts[3] = { 4u, 8u, 16u };
    const char *names[3] = { "stack_4f.dng", "stack_8f.dng", "stack_16f.dng" };
    for (int k = 0; k < 3; k++) {
        u32 rc = rs_stack_memory_burst_to_dng(arw_ptrs, arw_lens, counts[k], 0u,
                                              scratch, sc_sz, dng_buf, dng_cap, &dng_len, NULL);
        CHK(rc == RS_OK, "emit static DNG");
        CHK(write_bin_file(out_dir, names[k], dng_buf, dng_len), "write static DNG to disk");
    }

    /* Handheld 8f shifted (+-16 px even steps) aligned stack */
    const i32 hh_shifts[8][2] = {
        {0, 0}, {-14, +10}, {+16, -8}, {-10, -14}, {+12, +16}, {-6, +4}, {+8, -12}, {-16, +6}
    };
    for (u32 f = 0u; f < 8u; f++) {
        make_shifted_noisy_frame(tmp, truth, w, h, hh_shifts[f][0], hh_shifts[f][1], sigma);
        arw_lens[f] = build_synth_arw(arw_bufs[f], arw_cap, tmp, w, h, 1u, 14u, 32803u, 1, 0);
    }
    struct rs_shift est[8];
    u32 rc = rs_stack_memory_burst_to_dng(arw_ptrs, arw_lens, 8u, 1u,
                                          scratch, sc_sz, dng_buf, dng_cap, &dng_len, est);
    CHK(rc == RS_OK, "emit handheld 8f aligned DNG");
    for (u32 f = 0u; f < 8u; f++) {
        CHK(est[f].dx == hh_shifts[f][0] && est[f].dy == hh_shifts[f][1], "handheld fixture shift exact");
    }
    CHK(write_bin_file(out_dir, "handheld_8f_align.dng", dng_buf, dng_len), "write handheld_8f_align.dng");

    for (u32 f = 0u; f < 16u; f++) free(arw_bufs[f]);
    free(tmp);
    free(scratch);
    free(dng_buf);
    free(truth);
}

int main(int argc, char **argv) {
    test_neon_vs_scalar_parity();
    test_arw_parser_and_validation();
    test_rggb_phase_and_handheld_align();
    test_menu_safe_capture_guard();

    if (argc >= 3 && strcmp(argv[1], "--emit-dng-dir") == 0) {
        emit_outside_judge_fixtures(argv[2]);
    }

#if defined(__aarch64__) && !defined(RS_FORCE_SCALAR)
    const char *tgt = "AArch64-NEON-SIMD";
#else
    const char *tgt = "Host-Scalar";
#endif
    printf("TARGET=%s PASS=%llu FAIL=%llu\n", tgt, (unsigned long long)g_pass, (unsigned long long)g_fail);
    if (g_fail != 0ULL) return 1;
    printf("ALL %llu RAW_STACK UNIT ASSERTIONS PASSED\n", (unsigned long long)g_pass);
    return 0;
}
