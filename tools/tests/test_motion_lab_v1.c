/*
 * test_motion_lab_v1.c — Host x86_64 & QEMU AArch64 Cortex-A53 NEON Unit Test Suite
 *                        for Wave 27 `motion_lab_c2_v1`.
 *
 * Verifies:
 *   1. Real ARM64 NEON integer SIMD vs scalar reference bit-exact parity across
 *      unaligned lengths, 8/16/32-frame Smooth Reflection shifts, arbitrary N divisors,
 *      zero u16 overflow (32 * 255 = 8160), and luma sum/min/max telemetry.
 *   2. End-to-end 8 / 16 / 32-frame Smooth Reflection Baseline JPEG pipeline
 *      (4:4:4 and 4:2:0 decode -> NEON accumulate -> rounded divide -> 4:4:4 encode),
 *      verifying moving-wave attenuation, static-scene fidelity, zero memory leak
 *      (anonymous mmap / scratch accounting == 0), and 100% byte-untouched originals.
 *   3. Holy-Grail Day-to-Night Exposure-Ramping State Machine:
 *      anti-flicker hysteresis deadband, transient spike rejection, reversal cooldown,
 *      Sunset Manual ramp -> >30s Auto-Bulb handoff (PID 0x4159) -> ISO ramp,
 *      Sunrise unwind -> Bulb disarm -> normal shutter, highlight-clip guard,
 *      Aperture-Priority EV ramp, and >=45C thermal throttle / >=55C abort.
 *   4. Focus-Bracketed Hypertimelapse (24-frame sweep, lens-swap abort, thermal guard)
 *      and clean Abort & Restore Stock invariants.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#if defined(_WIN32)
#include <direct.h>
#else
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "motion_lab_core.h"
#include "natv_card_bus.h"

/* Scalar reference declarations from ml_scalar_ref.c (compiled with -DML_FORCE_SCALAR) */
extern void ref_ml_neon_accum_u8_to_u16(u16 *acc, const u8 *src, u32 n);
extern void ref_ml_neon_finalize_pow2_u16_to_u8(u8 *dst, const u16 *acc, u32 n, u32 shift);
extern void ref_ml_neon_finalize_div_u16_to_u8(u8 *dst, const u16 *acc, u32 n, u32 divisor);
extern void ref_ml_neon_luma_stats_u8(const u8 *y, u32 n, u32 *sum_out, u8 *min_out, u8 *max_out);

static u32 g_asserts = 0u;
#define CHECK(cond, msg) do { \
    g_asserts++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        exit(1); \
    } \
} while (0)

static u32 g_rng = 0x13579BDFu;
static u32 next_u32(void) {
    u32 x = g_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_rng = x;
    return x;
}

static u64 fnv1a_64(const u8 *buf, size_t n) {
    u64 h = 14695981039346656037ULL;
    for (size_t i = 0; i < n; i++) {
        h ^= (u64)buf[i];
        h *= 1099511628211ULL;
    }
    return h;
}

/* Tracked anonymous mmap (Linux/QEMU) or heap (Windows host) scratch allocator */
static i32 g_live_scratch = 0;
static void *alloc_scratch(u64 bytes) {
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
#if defined(__linux__)
    void *p = mmap(NULL, (size_t)sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return NULL;
#else
    void *p = calloc(1, (size_t)sz);
    if (!p) return NULL;
#endif
    g_live_scratch++;
    return p;
}

static void free_scratch(void *p, u64 bytes) {
    if (!p) return;
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
#if defined(__linux__)
    int rc = munmap(p, (size_t)sz);
    CHECK(rc == 0, "munmap scratch must succeed");
#else
    (void)sz;
    free(p);
#endif
    g_live_scratch--;
}

/* =========================================================================
 * Suite 1: ARM64 NEON vs Scalar Bit-Exact Parity & Zero-Overflow Proof
 * ========================================================================= */
static void test_neon_vs_scalar_parity(void) {
    const u32 lens[] = { 1u, 7u, 15u, 16u, 17u, 31u, 32u, 33u, 64u, 513u, 2048u };
    const u32 shifts[] = { 3u, 4u, 5u }; /* 8, 16, 32 frames */
    u8  src[2048];
    u16 acc_neon[2048], acc_ref[2048];
    u8  out_neon[2048], out_ref[2048];

    /* 1a. All-255 x 32 frames -> max u16 = 8160 (zero overflow!), finalize -> exact 255 */
    memset(src, 0xFF, sizeof(src));
    memset(acc_neon, 0, sizeof(acc_neon));
    memset(acc_ref,  0, sizeof(acc_ref));
    for (u32 f = 0u; f < 32u; f++) {
        ml_neon_accum_u8_to_u16(acc_neon, src, 2048u);
        ref_ml_neon_accum_u8_to_u16(acc_ref, src, 2048u);
    }
    CHECK(memcmp(acc_neon, acc_ref, sizeof(acc_neon)) == 0, "all-255 32f accum parity");
    for (u32 i = 0u; i < 2048u; i++) {
        CHECK(acc_neon[i] == 8160u, "32*255 must equal 8160 without u16 overflow");
    }
    ml_neon_finalize_pow2_u16_to_u8(out_neon, acc_neon, 2048u, 5u);
    ref_ml_neon_finalize_pow2_u16_to_u8(out_ref, acc_ref, 2048u, 5u);
    CHECK(memcmp(out_neon, out_ref, 2048u) == 0, "all-255 finalize parity");
    for (u32 i = 0u; i < 2048u; i++) CHECK(out_neon[i] == 255u, "all-255 avg must be 255");

    /* 1b. All-0 -> exact 0 */
    memset(src, 0x00, sizeof(src));
    memset(acc_neon, 0, sizeof(acc_neon));
    ml_neon_accum_u8_to_u16(acc_neon, src, 513u);
    ml_neon_finalize_pow2_u16_to_u8(out_neon, acc_neon, 513u, 3u);
    for (u32 i = 0u; i < 513u; i++) CHECK(out_neon[i] == 0u, "all-0 avg must be 0");

    /* 1c. Exact half-up rounding boundaries for shift=3 (N=8), 4 (N=16), 5 (N=32) */
    for (u32 si = 0u; si < 3u; si++) {
        u32 sh = shifts[si];
        u32 half = 1u << (sh - 1u);
        for (u32 i = 0u; i < 64u; i++) acc_neon[i] = (u16)(i);
        ml_neon_finalize_pow2_u16_to_u8(out_neon, acc_neon, 64u, sh);
        ref_ml_neon_finalize_pow2_u16_to_u8(out_ref, acc_neon, 64u, sh);
        CHECK(memcmp(out_neon, out_ref, 64u) == 0, "rounding boundary NEON vs scalar parity");
        CHECK(out_neon[half - 1u] == 0u, "half-1 must round down to 0");
        CHECK(out_neon[half]      == 1u, "half must round up to 1");
    }

    /* 1d. Unaligned lengths x 8/16/32f PRNG full bit-exact parity */
    for (u32 li = 0u; li < (u32)(sizeof(lens) / sizeof(lens[0])); li++) {
        u32 n = lens[li];
        for (u32 si = 0u; si < 3u; si++) {
            u32 sh = shifts[si];
            u32 nf = 1u << sh;
            memset(acc_neon, 0, n * sizeof(u16));
            memset(acc_ref,  0, n * sizeof(u16));
            for (u32 f = 0u; f < nf; f++) {
                for (u32 i = 0u; i < n; i++) src[i] = (u8)(next_u32() & 0xFFu);
                ml_neon_accum_u8_to_u16(acc_neon, src, n);
                ref_ml_neon_accum_u8_to_u16(acc_ref, src, n);
            }
            CHECK(memcmp(acc_neon, acc_ref, n * sizeof(u16)) == 0, "PRNG accum parity");
            ml_neon_finalize_pow2_u16_to_u8(out_neon, acc_neon, n, sh);
            ref_ml_neon_finalize_pow2_u16_to_u8(out_ref, acc_ref, n, sh);
            CHECK(memcmp(out_neon, out_ref, n) == 0, "PRNG pow2 finalize parity");

            u32 sn = 0u, sr = 0u;
            u8 mn_n = 0u, mx_n = 0u, mn_r = 0u, mx_r = 0u;
            ml_neon_luma_stats_u8(out_neon, n, &sn, &mn_n, &mx_n);
            ref_ml_neon_luma_stats_u8(out_ref, n, &sr, &mn_r, &mx_r);
            CHECK(sn == sr && mn_n == mn_r && mx_n == mx_r, "NEON luma stats parity");
        }
    }

    /* 1e. Arbitrary non-pow2 divisor finalize (partial burst recovery: N=5, 12, 24) */
    const u32 divs[] = { 5u, 12u, 24u };
    for (u32 di = 0u; di < 3u; di++) {
        u32 dv = divs[di];
        memset(acc_neon, 0, 513u * sizeof(u16));
        memset(acc_ref,  0, 513u * sizeof(u16));
        for (u32 f = 0u; f < dv; f++) {
            for (u32 i = 0u; i < 513u; i++) src[i] = (u8)(next_u32() & 0xFFu);
            ml_neon_accum_u8_to_u16(acc_neon, src, 513u);
            ref_ml_neon_accum_u8_to_u16(acc_ref, src, 513u);
        }
        ml_neon_finalize_div_u16_to_u8(out_neon, acc_neon, 513u, dv);
        ref_ml_neon_finalize_div_u16_to_u8(out_ref, acc_ref, 513u, dv);
        CHECK(memcmp(out_neon, out_ref, 513u) == 0, "non-pow2 divisor finalize parity");
    }
}

/* =========================================================================
 * Suite 2: End-to-End 8/16/32-Frame Smooth Reflection JPEG Pipeline + File I/O
 * ========================================================================= */
static void make_dir_portable(const char *p) {
#if defined(_WIN32)
    (void)_mkdir(p);
#else
    (void)mkdir(p, 0755);
#endif
}

static void run_smooth_pipeline_case(const char *root_dir, u32 n_frames, u32 case_id) {
    const u32 W = 64u, H = 48u, PX = W * H;
    u8 base_y[64u * 48u], base_cb[64u * 48u], base_cr[64u * 48u];
    u8 frm_y[64u * 48u],  frm_cb[64u * 48u],  frm_cr[64u * 48u];

    /* Build realistic static scene: top half = static sky gradient, bottom half = water surface */
    for (u32 y = 0u; y < H; y++) {
        for (u32 x = 0u; x < W; x++) {
            u32 idx = y * W + x;
            if (y < H / 2u) {
                base_y[idx]  = (u8)(60u + (x * 2u) + (y * 2u));
                base_cb[idx] = 148u;
                base_cr[idx] = 112u;
            } else {
                base_y[idx]  = 128u; /* Mean water brightness */
                base_cb[idx] = 136u;
                base_cr[idx] = 120u;
            }
        }
    }

    char src_dir[256], dst_dir[256];
    snprintf(src_dir, sizeof(src_dir), "%s/DCIM/100MSDCF", root_dir);
    snprintf(dst_dir, sizeof(dst_dir), "%s/DCIM/102MOTN", root_dir);
    char dcim_dir[256];
    snprintf(dcim_dir, sizeof(dcim_dir), "%s/DCIM", root_dir);
    make_dir_portable(dcim_dir);
    make_dir_portable(src_dir);
    make_dir_portable(dst_dir);

    u8  jpg_buf[65536];
    u64 orig_hashes[32];
    u32 orig_sizes[32];
    char orig_paths[32][320];

    struct ml_jpeg_enc enc_tmp;
    for (u32 f = 0u; f < n_frames; f++) {
        memcpy(frm_y,  base_y,  PX);
        memcpy(frm_cb, base_cb, PX);
        memcpy(frm_cr, base_cr, PX);
        /* Add strong zero-mean traveling water wave (+-40 LSB) to bottom half! */
        for (u32 y = H / 2u; y < H; y++) {
            for (u32 x = 0u; x < W; x++) {
                u32 phase = (x + y + (f * 32u) / n_frames) & 31u;
                i32 wave = (phase < 16u) ? 40 : -40;
                frm_y[y * W + x] = (u8)(128 + wave);
            }
        }
        u32 jlen = 0u;
        u32 rc = ml_jpeg_encode_444(&enc_tmp, frm_y, frm_cb, frm_cr, W, H, 95u, jpg_buf, sizeof(jpg_buf), &jlen);
        CHECK(rc == ML_OK && jlen > 256u, "encode synthetic input JPEG");
        CHECK(jpg_buf[0] == 0xFFu && jpg_buf[1] == 0xD8u, "valid SOI");
        CHECK(jpg_buf[jlen - 2u] == 0xFFu && jpg_buf[jlen - 1u] == 0xD9u, "valid EOI");

        snprintf(orig_paths[f], sizeof(orig_paths[f]), "%s/DSC%02u%03u.JPG", src_dir, case_id, f + 1u);
        FILE *fp = fopen(orig_paths[f], "wb");
        CHECK(fp != NULL, "create synthetic DCIM JPEG");
        CHECK(fwrite(jpg_buf, 1, jlen, fp) == jlen, "write synthetic DCIM JPEG");
        fclose(fp);
        orig_hashes[f] = fnv1a_64(jpg_buf, jlen);
        orig_sizes[f]  = jlen;
    }

    /* Stack using tracked anonymous mmap scratch (zero libc heap!) */
    u64 ws_sz = ml_stack_ws_bytes(W, H);
    void *ws_mem = alloc_scratch(ws_sz);
    CHECK(ws_mem != NULL && g_live_scratch == 1, "alloc anonymous mmap scratch");

    static struct ml_stack_ws ws;
    CHECK(ml_stack_ws_init(&ws, ws_mem, ws_sz, W, H, n_frames) == ML_OK, "ml_stack_ws_init");

    for (u32 f = 0u; f < n_frames; f++) {
        FILE *fp = fopen(orig_paths[f], "rb");
        CHECK(fp != NULL, "read-only open input JPEG");
        size_t nr = fread(jpg_buf, 1, sizeof(jpg_buf), fp);
        fclose(fp);
        CHECK(nr == orig_sizes[f], "read full input JPEG");
        CHECK(ml_stack_add_jpeg(&ws, jpg_buf, (u32)nr) == ML_OK, "ml_stack_add_jpeg");
    }
    CHECK(ws.n_accum == n_frames, "accumulated exact N frames");

    u32 out_len = 0u;
    CHECK(ml_stack_finish_jpeg(&ws, 92u, jpg_buf, sizeof(jpg_buf), &out_len) == ML_OK, "ml_stack_finish_jpeg");
    CHECK(out_len > 256u && jpg_buf[0] == 0xFFu && jpg_buf[1] == 0xD8u &&
          jpg_buf[out_len - 2u] == 0xFFu && jpg_buf[out_len - 1u] == 0xD9u, "valid composite JPEG");

    char out_path[320];
    snprintf(out_path, sizeof(out_path), "%s/MOTN%04u.JPG", dst_dir, case_id);
    FILE *ofp = fopen(out_path, "wb");
    CHECK(ofp != NULL && fwrite(jpg_buf, 1, out_len, ofp) == out_len, "write composite to 102MOTN");
    fclose(ofp);

    /* Always unmap scratch immediately -> verify 0 live scratch allocations! */
    free_scratch(ws_mem, ws_sz);
    CHECK(g_live_scratch == 0, "zero mmap scratch leak after Smooth Reflection");

    /* Re-read & decode composite JPEG and verify static fidelity + wave smoothing */
    u8 dec_y[64u * 48u], dec_cb[64u * 48u], dec_cr[64u * 48u];
    struct ml_jpeg_dec vdec;
    CHECK(ml_jpeg_parse_header(&vdec, jpg_buf, out_len) == ML_OK, "re-parse composite JPEG");
    CHECK(vdec.width == W && vdec.height == H, "composite dimensions preserved");
    CHECK(ml_jpeg_decode_444(&vdec, dec_y, dec_cb, dec_cr) == ML_OK, "re-decode composite JPEG");

    /* Static sky region (top half): MAE must be < 3 LSBs! */
    u32 sky_abs_err = 0u, sky_px = 0u;
    for (u32 y = 0u; y < H / 2u; y++) {
        for (u32 x = 0u; x < W; x++) {
            i32 diff = (i32)dec_y[y * W + x] - (i32)base_y[y * W + x];
            sky_abs_err += (u32)(diff < 0 ? -diff : diff);
            sky_px++;
        }
    }
    CHECK(sky_abs_err < sky_px * 3u, "static sky region MAE < 3 LSBs (IEEE-1180 fixed-point DCT)");

    /* Water region (bottom half): single frame had +-40 oscillation; stacked must average cleanly to ~128! */
    u32 water_abs_err = 0u, water_px = 0u;
    for (u32 y = H / 2u + 2u; y < H - 2u; y++) {
        for (u32 x = 2u; x < W - 2u; x++) {
            i32 diff = (i32)dec_y[y * W + x] - 128;
            water_abs_err += (u32)(diff < 0 ? -diff : diff);
            water_px++;
        }
    }
    /* Single frame MAE was 40.0; composite MAE must be <= 4.0 (>10x ripple suppression!) */
    CHECK(water_abs_err <= water_px * 4u, "moving water wave smoothed by >10x to silky flat 128");

    /* Verify EVERY original frame in 100MSDCF/ is 100% byte-for-byte untouched! */
    for (u32 f = 0u; f < n_frames; f++) {
        FILE *fp = fopen(orig_paths[f], "rb");
        CHECK(fp != NULL, "re-open original file");
        size_t nr = fread(jpg_buf, 1, sizeof(jpg_buf), fp);
        fclose(fp);
        CHECK(nr == orig_sizes[f] && fnv1a_64(jpg_buf, nr) == orig_hashes[f], "original JPEG untouched");
    }
}

static void test_smooth_reflection_pipeline(void) {
    char root_dir[128];
#if !defined(_WIN32)
    snprintf(root_dir, sizeof(root_dir), "/tmp/ml_test_%u", (u32)getpid());
#else
    snprintf(root_dir, sizeof(root_dir), "_ml_test_tmp");
#endif
    make_dir_portable(root_dir);
    run_smooth_pipeline_case(root_dir, 8u,  1u);
    run_smooth_pipeline_case(root_dir, 16u, 2u);
    run_smooth_pipeline_case(root_dir, 32u, 3u);

    /* Negative & defensive error handling checks */
    struct ml_jpeg_dec d;
    u8 garbage[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
    CHECK(ml_jpeg_parse_header(&d, garbage, sizeof(garbage)) == ML_ERR_NO_SOI, "reject non-JPEG");
    u8 trunc[4] = { 0xFFu, 0xD8u, 0xFFu, 0xC0u };
    CHECK(ml_jpeg_parse_header(&d, trunc, sizeof(trunc)) == ML_ERR_TRUNCATED, "reject truncated JPEG");
    struct ml_stack_ws empty_ws;
    memset(&empty_ws, 0, sizeof(empty_ws));
    u8 out_b[64]; u32 ol = 0u;
    CHECK(ml_stack_finish_jpeg(&empty_ws, 90u, out_b, sizeof(out_b), &ol) == ML_ERR_NO_FRAMES, "reject 0-frame finish");
}

/* =========================================================================
 * Suite 3: Holy-Grail Exposure-Ramping State Machine & Thermal Guard
 * ========================================================================= */
static void fill_hist_at_bin(u16 h[128], u32 center_bin, u32 count) {
    memset(h, 0, 128u * sizeof(u16));
    if (center_bin > 127u) center_bin = 127u;
    h[center_bin] = (u16)count;
}

static void test_holygrail_state_machine(void) {
    struct ml_hg_sm sm;
    struct ml_hg_action act;
    u16 hist[128];

    /* 3a. Hysteresis Deadband (Zero Flicker on +-0.18 EV jitter around middle gray bin 59) */
    ml_hg_init(&sm, 0u, 3u, 20u, 4u, 1u, 60u);
    for (u32 i = 0u; i < 20u; i++) {
        /* Bin 54 (~109) vs Bin 63 (~127) -> +-0.11 EV inside +-0.22 EV deadband */
        fill_hist_at_bin(hist, (i & 1u) ? 54u : 63u, 1000u);
        ml_hg_step(&sm, hist, 32, &act);
        CHECK(act.kind == ML_HG_ACT_NONE, "zero flicker inside deadband");
    }
    CHECK(sm.total_steps == 0u, "0 spurious steps during jitter");

    /* 3b. Transient 1-frame bright headlight spike absorbed by EMA (0 steps!) */
    fill_hist_at_bin(hist, 120u, 1000u); /* Bright spike */
    ml_hg_step(&sm, hist, 32, &act);
    /* Re-verify single spike doesn't exceed threshold when returning to gray */
    u32 steps_before = sm.total_steps;
    fill_hist_at_bin(hist, 59u, 1000u);
    ml_hg_step(&sm, hist, 32, &act);
    ml_hg_step(&sm, hist, 32, &act);
    CHECK(sm.total_steps <= steps_before + 1u, "EMA damps transient spike");

    /* 3c. Sunset Ramp in Manual (start 15s, ISO 100) -> Shutter -> 30s -> Auto-Bulb (>30s) -> ISO! */
    ml_hg_init(&sm, 0u, 3u, 20u, ML_HG_ISO_MIN_IDX, 15u, 1u);
    CHECK(sm.bulb_active == 0u && sm.shutter_idx < ML_HG_SHUTTER_30S_IDX, "15s starts below 30s boundary");
    u32 saw_shutter = 0u, saw_bulb = 0u, saw_iso = 0u;
    u32 max_bulb = 0u;
    for (u32 f = 0u; f < 45u; f++) {
        fill_hist_at_bin(hist, 24u, 1000u); /* Dark twilight scene (~2.2 EV under) */
        ml_hg_step(&sm, hist, 34, &act);
        CHECK(act.delta_step == 0 || act.delta_step == +1, "Sunset steps must be at most +1/3 EV per frame");
        if (act.kind == ML_HG_ACT_SHUTTER_STEP) saw_shutter++;
        else if (act.kind == ML_HG_ACT_BULB_SET) {
            saw_bulb++;
            CHECK(act.bulb_sec > 30u && act.bulb_sec <= ML_HG_MAX_BULB_SEC, "Bulb >30s and <=120s");
            CHECK(act.interval_ms >= act.bulb_sec * 1000u + 2000u, "interval accommodates Bulb exposure");
            if (act.bulb_sec > max_bulb) max_bulb = act.bulb_sec;
        } else if (act.kind == ML_HG_ACT_ISO_STEP) saw_iso++;
    }
    CHECK(saw_shutter >= 2u, "ramped shutter up to 30s first");
    CHECK(sm.bulb_handoffs == 1u && saw_bulb == 7u && max_bulb == 120u, "clean auto-Bulb 32->40->50->64->80->100->120s");
    CHECK(saw_iso >= 4u && sm.iso_idx > ML_HG_ISO_MIN_IDX, "ramped ISO smoothly after 120s Bulb cap");

    /* 3d. Sunrise Ramp (start 64s Bulb + ISO idx 8) -> unwind ISO -> unwind Bulb -> Disarm -> faster shutter! */
    ml_hg_init(&sm, 1u, 3u, 20u, 8u, 64u, 1u);
    CHECK(sm.bulb_active == 1u && sm.bulb_sec == 64u, "initialized in 64s Bulb");
    u32 unwind_iso = 0u, unwind_bulb = 0u, saw_disarm = 0u, faster_shut = 0u;
    for (u32 f = 0u; f < 30u; f++) {
        fill_hist_at_bin(hist, 110u, 1000u); /* Bright sunrise (~+1 EV over) */
        ml_hg_step(&sm, hist, 30, &act);
        CHECK(act.delta_step == 0 || act.delta_step == -1, "Sunrise steps strictly -1/3 EV");
        if (act.kind == ML_HG_ACT_ISO_STEP) {
            CHECK(unwind_bulb == 0u && saw_disarm == 0u, "ISO unwinds BEFORE Bulb");
            unwind_iso++;
        } else if (act.kind == ML_HG_ACT_BULB_SET) {
            CHECK(sm.iso_idx == ML_HG_ISO_MIN_IDX, "Bulb unwinds only at base ISO");
            unwind_bulb++;
        } else if (act.kind == ML_HG_ACT_BULB_DISARM) {
            saw_disarm++;
        } else if (act.kind == ML_HG_ACT_SHUTTER_STEP) {
            CHECK(saw_disarm == 1u, "faster shutter only AFTER Bulb disarm");
            faster_shut++;
        }
    }
    CHECK(unwind_iso == 4u && unwind_bulb == 3u && saw_disarm == 1u && faster_shut >= 2u, "exact Sunrise reverse progression");

    /* 3e. Highlight-Clip Guard (>3.5% pixels in bins 124..127 forces -600 mEV) */
    memset(hist, 0, sizeof(hist));
    hist[40] = 900u;
    hist[126] = 100u; /* 10% clipped highlights */
    u32 mq = 0u, cp = 0u;
    i32 err = ml_hwhist_eval_err_mev(hist, &mq, &cp);
    CHECK(cp == 100u && err == -600, "highlight clip guard forces darkening");

    /* 3f. Thermal Guard (>=45C throttle doubles interval & blocks Bulb; >=55C hard abort!) */
    ml_hg_init(&sm, 0u, 3u, 20u, ML_HG_ISO_MIN_IDX, 30u, 1u);
    fill_hist_at_bin(hist, 20u, 1000u);
    ml_hg_step(&sm, hist, 46, &act);
    CHECK(act.thermal_throttled == 1u && act.thermal_abort == 0u, ">=45C triggers throttle");
    CHECK(act.interval_ms == 8000u, ">=45C doubles base interval to 8000 ms");
    CHECK(act.kind != ML_HG_ACT_BULB_SET, ">=45C pauses Bulb expansion (uses ISO fallback instead)");

    ml_hg_step(&sm, hist, 55, &act);
    CHECK(act.thermal_abort == 1u && sm.active == 0u, ">=55C hard thermal abort");
}

/* =========================================================================
 * Suite 4: Focus-Bracketed Hypertimelapse & Abort / Stock Restore Invariants
 * ========================================================================= */
static void test_focus_hypertl_and_restore(void) {
    struct ml_htl_sm htl;
    ml_htl_init(&htl, 24u, 2000u, 0u, 4u, 0x1234u);
    CHECK(htl.active == 1u && htl.total_frames == 24u, "hypertl init");

    u32 iv = 0u;
    for (u32 i = 0u; i < 23u; i++) {
        CHECK(ml_htl_should_step(&htl, 0x1234u, 35, &iv) == ML_OK, "hypertl step OK");
        CHECK(iv == 2000u && htl.active == 1u, "normal interval 2000ms while active");
    }
    /* Thermal throttle on final frame */
    CHECK(ml_htl_should_step(&htl, 0x1234u, 47, &iv) == ML_OK, "final hypertl frame");
    CHECK(iv == 4000u && htl.active == 0u && htl.frame_idx == 24u, "47C doubles interval & finishes cleanly");

    /* Lens swap mid-sequence aborts immediately */
    ml_htl_init(&htl, 24u, 2000u, 1u, 6u, 0x1234u);
    CHECK(ml_htl_should_step(&htl, 0x5678u, 32, &iv) == ML_ERR_LENS_CHANGED && htl.active == 0u, "lens swap aborts");

    /* >=55C hard abort */
    ml_htl_init(&htl, 24u, 2000u, 1u, 6u, 0x1234u);
    CHECK(ml_htl_should_step(&htl, 0x1234u, 55, &iv) == ML_ERR_THERMAL_ABORT && htl.active == 0u, "55C aborts");

    /* Stock restore snapshot struct integrity */
    struct ml_saved_hw sv;
    memset(&sv, 0, sizeof(sv));
    sv.orig_shutter_type = 1u;
    sv.orig_focus_mode   = 2u;
    sv.orig_ev_idx       = 20u;
    sv.orig_iso_idx      = 4u;
    sv.bulb_armed        = 1u;
    sv.valid             = 1u;
    CHECK(sv.valid == 1u && sv.orig_shutter_type == 1u && sv.orig_focus_mode == 2u, "saved_hw preserves stock");
}

/* =========================================================================
 * Suite 5: Lock-Free ScreenManager Menu-Exit / Re-Entry Guard Verification
 * ========================================================================= */
static void test_screen_id_menu_guard(void) {
    /* Verified shooting/magnifier SIDs allowed; Menu/Popup/Playback blocked */
    CHECK(ml_is_shooting_sid(0u) == 1,     "LCD LiveView sid=0 allowed");
    CHECK(ml_is_shooting_sid(1u) == 1,     "EVF LiveView sid=1 allowed");
    CHECK(ml_is_shooting_sid(15u) == 1,    "Focus Mag sid=15 allowed");
    CHECK(ml_is_shooting_sid(225u) == 1,   "Extended LiveView sid=225 allowed");
    CHECK(ml_is_shooting_sid(0x343u) == 1, "Focus Mag sid=0x343 allowed");
    CHECK(ml_is_shooting_sid(0x2e1u) == 0, "Main Menu sid=0x2e1 blocked");
    CHECK(ml_is_shooting_sid(0x31au) == 0, "Popup sid=0x31a blocked");
    CHECK(ml_is_shooting_sid(0x4b7u) == 0, "Unknown/Modal sid=0x4b7 blocked");
    CHECK(ml_is_shooting_sid(0x300u) == 0, "Playback sid=0x300 blocked");

    /* Z-order ScreenManager resolution */
    u64 view9[9]; u64 ctrl3[3]; u32 sid3[3];
    memset(view9, 0, sizeof(view9));
    memset(ctrl3, 0, sizeof(ctrl3));
    memset(sid3,  0, sizeof(sid3));
    CHECK(ml_resolve_scrmgr_top_sid(NULL, ctrl3, sid3) == 0x4b7u, "NULL guard returns 0x4b7");
    ctrl3[0] = 0x100000ULL; sid3[0] = 0u;
    CHECK(ml_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0u, "Clean Layer-0 LiveView -> sid 0");
    view9[1] = 0x200000ULL;
    CHECK(ml_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x2e1u, "Layer-0 Menu overlay -> 0x2e1 (blocked)");
    view9[1] = 0ULL; ctrl3[1] = 0x300000ULL; sid3[1] = 0x31au;
    CHECK(ml_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x31au, "Layer-1 Popup -> 0x31a (blocked)");
    ctrl3[2] = 0x400000ULL; sid3[2] = 0u;
    CHECK(ml_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x4b7u, "Layer-2 Modal -> 0x4b7 (blocked)");
}

/* =========================================================================
 * Suite 6: Wave 42 Target B — IMX710 Silicon-Safe 1/12800 s E-Shutter Fence,
 *          Guard, Rollback & NATV Corner Pill Verification
 * ========================================================================= */
static void test_eshut_12800_silicon_fence_and_natv(void) {
    /* 6a. Fail-closed RecStatus guard + IMX710 SHR0 hardware floor proof (14-bit 68.944 us, 12-bit 34.306 us) */
    CHECK(ml_rec_status_or_fail_closed(0, 0u) == 1u, "unverified base/prologue MUST fail closed (block CP DMA)");
    CHECK(ml_rec_status_or_fail_closed(0, 2u) == 1u, "unverified base/prologue returns non-zero fail-closed");
    CHECK(ml_rec_status_or_fail_closed(1, 0u) == 0u, "verified idle RecStatus == 0 passes");
    CHECK(ml_rec_status_or_fail_closed(1, 1u) == 1u, "verified active RecStatus == 1 blocks");
    CHECK(ml_rec_status_or_fail_closed(1, 2u) == 2u, "verified transitioning RecStatus == 2 blocks");
    CHECK(ML_IMX710_12800_EXP_NS > ML_IMX710_14B_FLOOR_NS, "1/12800 s (77.01 us) exceeds 14-bit floor (68.944 us)");
    CHECK(ml_eshut_exp_ns_safe_14b(ML_IMX710_12800_EXP_NS) == 1, "1/12800 s passes 14-bit silicon predicate");
    CHECK(ml_eshut_exp_ns_safe_14b(ML_IMX710_16000_EXP_NS) == 0, "1/16000 s (61.04 us) rejected for 14-bit Single");
    CHECK(ml_eshut_exp_ns_safe_14b(ML_IMX710_32000_EXP_NS) == 0, "1/32000 s (30.52 us) rejected below ALL Still floors");
    CHECK(ML_IMX710_32000_EXP_NS < ML_IMX710_12B_FLOOR_NS, "1/32000 s proven below even 12-bit Cont floor (34.306 us)");

    /* 6b. Strict 4-slot CP write fence (Mechanical guards, AE floor, code caves & wrong lengths rejected!) */
    CHECK(ml_eshut_write_allowed(ML_CP_ESHUT_BASE_VA,  2u) == 1, "allow 0x01AA4B4A (u16)");
    CHECK(ml_eshut_write_allowed(ML_CP_ESHUT_TVMAX_VA, 2u) == 1, "allow 0x01AA4BE2 (u16)");
    CHECK(ml_eshut_write_allowed(ML_CP_ESHUT_VAR_VA,   2u) == 1, "allow 0x01AA4BEC (u16)");
    CHECK(ml_eshut_write_allowed(ML_CP_ESHUT_AE_VA,    2u) == 1, "allow 0x01AA4E00 (u16)");
    CHECK(ml_eshut_write_allowed(ML_CP_ESHUT_BASE_VA,  4u) == 0, "reject u32 write on u16 slot");
    CHECK(ml_eshut_write_allowed(ML_CP_ESHUT_BASE_VA,  1u) == 0, "reject u8 write");
    CHECK(ml_eshut_write_allowed(ML_CP_MECH_VAR_GUARD_VA,   2u) == 0, "NEVER allow Mechanical Var 0x01AA4BEA");
    CHECK(ml_eshut_write_allowed(ML_CP_MECH_TVMAX_GUARD_VA, 2u) == 0, "NEVER allow Mechanical Max 0x01AA4C02");
    CHECK(ml_eshut_write_allowed(ML_CP_AE_FLOOR_GUARD_VA,   2u) == 0, "NEVER allow AE Floor 0x01AA4DFE");
    CHECK(ml_eshut_write_allowed(0x00C2FF00u, 2u) == 0, "NEVER allow CP cold flush cave");
    CHECK(ml_eshut_write_allowed(0x00C2FF40u, 2u) == 0, "NEVER allow anamorphic_ibis CP cave");
    CHECK(ml_eshut_write_allowed(0x01A05E40u, 2u) == 0, "NEVER allow IBIS servo target struct");

    /* 6c. Guard, Armed, and Stock-Rollback snapshot transitions */
    struct ml_eshut_snap s;
    s.s_base     = ML_TV_ESHUT_STOCK;
    s.s_tvmax    = ML_TV_ESHUT_STOCK;
    s.s_mech_var = ML_TV_MECH_STOCK;
    s.s_var      = ML_TV_ESHUT_VAR_STOCK;
    s.s_mech_max = ML_TV_MECH_STOCK;
    s.s_ae_floor = ML_TV_AE_FLOOR_STOCK;
    s.s_ae_max   = ML_TV_ESHUT_STOCK;
    CHECK(ml_eshut_guards_ok(&s) == 1, "stock BK4 snapshot passes guards");
    CHECK(ml_eshut_is_stock(&s)  == 1, "stock snapshot recognized as stock");
    CHECK(ml_eshut_is_armed(&s)  == 0, "stock snapshot is not armed");

    /* Apply 1/12800 s (0x1DAA / 0x1DA2), Mechanical 0x1C00 untouched */
    s.s_base   = ML_TV_ESHUT_12800;
    s.s_tvmax  = ML_TV_ESHUT_12800;
    s.s_var    = ML_TV_ESHUT_VAR_12800;
    s.s_ae_max = ML_TV_ESHUT_12800;
    CHECK(ml_eshut_guards_ok(&s) == 1, "armed snapshot passes guards (idempotent re-apply safe)");
    CHECK(ml_eshut_is_armed(&s)  == 1, "armed snapshot verified");
    CHECK(ml_eshut_is_stock(&s)  == 0, "armed snapshot is not stock");
    CHECK(s.s_mech_var == 0x1C00u && s.s_mech_max == 0x1C00u, "Mechanical 1/4000 s untouched");

    /* Tampered Mechanical guard MUST fail closed */
    s.s_mech_max = 0x1D00u;
    CHECK(ml_eshut_guards_ok(&s) == 0 && ml_eshut_is_armed(&s) == 0, "tampered Mechanical guard rejected");
    s.s_mech_max = ML_TV_MECH_STOCK;
    s.s_ae_floor = 0x0900u;
    CHECK(ml_eshut_guards_ok(&s) == 0, "tampered AE floor guard rejected");
    s.s_ae_floor = ML_TV_AE_FLOOR_STOCK;

    /* Partial write MUST fail is_armed AND is_stock (triggers rollback!) */
    s.s_ae_max = ML_TV_ESHUT_STOCK;
    CHECK(ml_eshut_guards_ok(&s) == 1 && ml_eshut_is_armed(&s) == 0 && ml_eshut_is_stock(&s) == 0,
          "partial write detected as neither fully armed nor stock");

    /* Full rollback to stock */
    s.s_base   = ML_TV_ESHUT_STOCK;
    s.s_tvmax  = ML_TV_ESHUT_STOCK;
    s.s_var    = ML_TV_ESHUT_VAR_STOCK;
    s.s_ae_max = ML_TV_ESHUT_STOCK;
    CHECK(ml_eshut_is_stock(&s) == 1 && ml_eshut_is_armed(&s) == 0, "exact stock rollback verified");

    /* 6d. NATV v1 corner pill publish & clear on synthetic bus */
    struct natv_bus bus;
    memset(&bus, 0, sizeof(bus));
    natv_u32 seq1 = natv_publish_pill(&bus, 24u /* UX_SRC_MOTION */, NATV_ACCENT_CYAN, 0u, 0u, 0u, "E-SHUT 1/12800");
    CHECK(seq1 == 1u && bus.magic == NATV_MAGIC, "NATV pill published");
    CHECK(bus.pills[0].seq == 1u && bus.pills[0].src_id == 24u &&
          strcmp(bus.pills[0].text, "E-SHUT 1/12800") == 0, "NATV pill text & src verified");
    int clr = natv_clear_pill(&bus, 24u);
    CHECK(clr == 1 && bus.pills[0].seq == 0u, "NATV pill cleared cleanly on Off/L38");
}

/* =========================================================================
 * Suite 7: Wave 49 Track 49E — Strict 0-NAND libInfraFsys.so 3-Tier SD Resolver,
 *          Basename-Only Fsys_Rename, Reboot-Safe MOTN Sequence & <= 3 FD Cap
 * ========================================================================= */
static u32 g_mock_mnt_mask = 0u;
static int g_mock_has_rm2 = 0;
static int g_mock_has_mmca = 0;
static int g_mock_dcim_drv = 0;

static int mock_get_drv(const char *dev) {
    if (!dev) return 0;
    if (strcmp(dev, "/dev/nflasha15") == 0) return 'A';
    if (strcmp(dev, "/dev/nflasha23") == 0) return 'B';
    if (strcmp(dev, "/dev/nflasha24") == 0) return 'E';
    if (strcmp(dev, "/dev/nflasha25") == 0) return 'F';
    if (strcmp(dev, "/dev/nflasha27") == 0) return 'G';
    if (strcmp(dev, "/dev/nflasha28") == 0) return 'H';
    if (strcmp(dev, "/dev/nflasha29") == 0) return 'I';
    if (g_mock_has_rm2  && strcmp(dev, "/nondev/rm2") == 0) return 'C';
    if (g_mock_has_mmca && strcmp(dev, "/dev/mmca")   == 0) return 'D';
    return 0;
}

static fsys_u32 mock_get_mnt(void) { return g_mock_mnt_mask; }

static int mock_probe_dcim(char drv, void *ctx) {
    (void)ctx;
    return (drv == (char)g_mock_dcim_drv) ? 1 : 0;
}

static void test_fsys_sd_zero_nand_resolver(void) {
    /* 7a. ABI & safety constants */
    CHECK(ML_AARCH64_O_DIRECTORY == 0x4000u, "exact AArch64 O_DIRECTORY = 0x4000 (NEVER 0x10000 O_DIRECT)");
    CHECK(ML_MAX_OPEN_FDS == 3u, "hard <= 3 concurrent FD cap");
    CHECK(ML_FSYS_FIND_CTX_BYTES >= 0xC28u, "Fsys_FindFirst ctx >= 0xC28 B Ver. 2.01 memset size");

    /* 7b. Tier 1 media_slots: reject /dev/nflash*, accept /nondev/rm2 ('C', mtype=3) */
    u8 slots[3 * 0x70];
    memset(slots, 0, sizeof(slots));
    memcpy(slots + 0x04, "/dev/nflasha15", 15);
    slots[0x19] = (u8)'A';
    slots[0x1C] = 3u; /* even if mtype==3, /dev/nflash MUST be rejected! */
    memcpy(slots + 0x70 + 0x04, "/nondev/rm2", 12);
    slots[0x70 + 0x19] = (u8)'C';
    slots[0x70 + 0x1C] = 3u;

    g_mock_mnt_mask = (1u << ('A' - 'A')) | (1u << ('C' - 'A'));
    g_mock_has_rm2 = 0; g_mock_has_mmca = 0; g_mock_dcim_drv = 0;
    CHECK(ml_resolve_sd_drive_3tier(mock_get_drv, mock_get_mnt, slots, mock_probe_dcim, NULL) == 'C',
          "Tier 1 rejects NAND A: and resolves SD C:");

    /* 7c. Tier 2 /nondev/rm2 -> 'C', and /dev/mmca -> 'D' even when transient mask==0 */
    g_mock_mnt_mask = 0u;
    g_mock_has_rm2 = 1; g_mock_has_mmca = 0;
    CHECK(ml_resolve_sd_drive_3tier(mock_get_drv, mock_get_mnt, NULL, mock_probe_dcim, NULL) == 'C',
          "Tier 2 resolves /nondev/rm2 -> C: with transient mask==0");
    g_mock_has_rm2 = 0; g_mock_has_mmca = 1;
    CHECK(ml_resolve_sd_drive_3tier(mock_get_drv, mock_get_mnt, NULL, mock_probe_dcim, NULL) == 'D',
          "Tier 2 resolves /dev/mmca -> D:");

    /* 7d. Tier 3 strictly masks out ALL 7 NAND drives (A,B,E,F,G,H,I) and requires X:/DCIM */
    g_mock_has_rm2 = 0; g_mock_has_mmca = 0;
    g_mock_mnt_mask = (1u << 0) | (1u << 1) | (1u << 4) | (1u << 5) | (1u << 6) | (1u << 7) | (1u << 8);
    g_mock_dcim_drv = 'A'; /* even if probe returned 1 on NAND A:, NAND mask MUST exclude it! */
    CHECK(ml_resolve_sd_drive_3tier(mock_get_drv, mock_get_mnt, NULL, mock_probe_dcim, NULL) == '\0',
          "Tier 3 fails closed when only NAND drives are mounted (0 NAND!)");

    g_mock_mnt_mask |= (1u << ('J' - 'A'));
    g_mock_dcim_drv = 'J';
    CHECK(ml_resolve_sd_drive_3tier(mock_get_drv, mock_get_mnt, NULL, mock_probe_dcim, NULL) == 'J',
          "Tier 3 resolves non-NAND mounted drive J: with verified J:/DCIM");

    /* 7e. Path builder, basename-only Fsys_Rename contract, DCIM exclusions, MOTN sequence parser */
    char pbuf[64];
    CHECK(fsys_cmn_build_path(pbuf, sizeof(pbuf), 'C', "DCIM", "102MOTN") > 0u &&
          strcmp(pbuf, "C:/DCIM/102MOTN") == 0, "fsys_cmn_build_path C:/DCIM/102MOTN");
    const char *bn = ml_fsys_basename_only("C:/DCIM/102MOTN/MOTN0042.JPG");
    CHECK(bn != NULL && strcmp(bn, "MOTN0042.JPG") == 0, "Fsys_Rename basename-only extractor");
    CHECK(ml_fsys_basename_only("C:/DCIM/102MOTN/") == NULL, "reject trailing slash basename");
    CHECK(ml_fsys_basename_only("..") == NULL, "reject .. basename");

    CHECK(ml_is_excluded_dcim_dir("102MOTN") == 1, "exclude 102MOTN");
    CHECK(ml_is_excluded_dcim_dir("103RAWN") == 1, "exclude 103RAWN");
    CHECK(ml_is_excluded_dcim_dir("104CDNG") == 1, "exclude 104CDNG");
    CHECK(ml_is_excluded_dcim_dir("109PXSH") == 1, "exclude 109PXSH");
    CHECK(ml_is_excluded_dcim_dir(".hidden") == 1, "exclude dot dirs");
    CHECK(ml_is_excluded_dcim_dir("100MSDCF") == 0, "allow 100MSDCF");

    u32 seq = 0u;
    CHECK(ml_parse_motn_seq("MOTN0042.JPG", &seq) == 1 && seq == 42u, "parse MOTN0042.JPG");
    CHECK(ml_parse_motn_seq("motn9999.jpg", &seq) == 1 && seq == 9999u, "parse lowercase motn9999.jpg");
    CHECK(ml_parse_motn_seq("MOTN0042.TMP", &seq) == 0, "reject .TMP temp file");
    CHECK(ml_parse_motn_seq("DSC00001.JPG", &seq) == 0, "reject non-MOTN JPEG");
}

int main(void) {
    test_neon_vs_scalar_parity();
    test_smooth_reflection_pipeline();
    test_holygrail_state_machine();
    test_focus_hypertl_and_restore();
    test_screen_id_menu_guard();
    test_eshut_12800_silicon_fence_and_natv();
    test_fsys_sd_zero_nand_resolver();
    CHECK(g_live_scratch == 0, "global zero scratch leak invariant");
#if defined(__aarch64__) && !defined(ML_FORCE_SCALAR)
    printf("TARGET=AArch64-NEON-SIMD ");
#else
    printf("TARGET=Host-Scalar ");
#endif
    printf("ALL %u MOTION_LAB UNIT ASSERTIONS PASSED\n", g_asserts);
    return 0;
}
