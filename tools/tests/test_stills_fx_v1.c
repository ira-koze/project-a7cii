/*
 * test_stills_fx_v1.c — Comprehensive Pure-C Host Verification Suite for
 *                       `stills_fx_c2_v1` (`stills_fx_core.c` + `stills_fx_block.c`).
 *
 * Compile & run:
 *   python -B -m ziglang cc -O2 -Wall -Wextra -Werror -DHOST_TEST \
 *       test_stills_fx_v1.c stills_fx_core.c -lm -o test_stills_fx_v1.exe
 *
 * Verifies:
 *   1. Baseline JPEG codec fidelity across 4:2:2, 4:2:0, 4:4:4, 1-comp Grayscale,
 *      DRI restart markers (FFD0..FFD7), APP1 EXIF preservation, Sony 0xa4
 *      screenNail prefix preservation, and non-multiple-of-16 odd dimensions.
 *   2. 35mm Film Grain statistical distribution:
 *        - Strict RMS ordering: Fine < Classic < 800T
 *        - Zero mean exposure drift (|mean_delta| < 0.75)
 *        - Midtone-weighted H&D curve: Var(midtone) > 1.8*Var(shadow) & > 2.2*Var(highlight)
 *        - Organic multi-scale spatial correlation & seamless 16-row MCU strip boundaries
 *   3. ISO 800T Warm Red Highlight Halation:
 *        - 2D warm red-orange bloom (Cr > 133, Cb < 127) around bright highlights,
 *          including seamlessly across 16-row MCU strip boundaries, while dark regions
 *          far from highlights remain neutral.
 *   4. 33 MP-style 2-Frame Double Exposure State Machine & Blend:
 *        - Shot 1 arms Frame 1 (mainJpg + screenNail + thumJpg) in bounded RAM while
 *          passing Shot 1 unmodified to SD.
 *        - Shot 2 blends Frame 1 + Frame 2 across mainJpg, screenNail (0xa4 prefix!),
 *          and thumJpg, then immediately disarms & munmaps (0 leaked mappings).
 *        - Resolution change between Shot 1 & Shot 2 safely resets & re-arms without
 *          crashing; switching menu to Off immediately munmaps armed RAM.
 *   5. Anamorphic 1.33x & 1.6x Stills De-Squeeze:
 *        - Vertically squeezed ellipses de-squeeze to true 1:1 geometric circles
 *          with clean studio black cinema matte bars (Y~0, Cb~128, Cr~128).
 *   6. Hardened Hook Safety & Non-Interference:
 *        - Off pass-through (0 mmaps, bit-exact), Movie/REC bypass, dual-slot SD
 *          handle deduplication, tight-capacity quantization fallback, and corrupt /
 *          progressive (SOF2) safe pass-through with 0 leaked allocations.
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <pthread.h>
#include <sched.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#include <linux/futex.h>
#endif
#endif
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <malloc.h>
#endif

#define HOST_TEST 1
#define UXMB_HOST_HOOK 1
#define SFX_INLINE_HOST_POOL 1

#include "stills_fx_core.h"

/* Inline host pool constants matching Ver. 2.01 leaf 0x5a657a8 & rows 1034..1000 */
#define SFX_MAGIC               0x58465453u
#define SFX_NLABELS             14u
#define APPFW_DLSYM             0x165e810UL
#define APPFW_DLSYM_GOT         0x5bc1c10UL
#define APPFW_MPR_RECORD_STILL  0x357c9f0UL
#define APPFW_SYSTEM_MODE       0x285f040UL
#define APPFW_SYSMODE_OFF       0x7e5d428UL
#define APPFW_REC_STATUS_FN     0x285c1e0UL
#define APPFW_REC_STATUS_OFF    0x7e54c38UL
#define APPFW_CL_VAL_FN         0x286964cUL
#define APPFW_CL_VAL_OFF        0x7e70598UL
#define PEER_FILM_LEAF_VA       0x05a22440UL
#define PEER_FILM_MAGIC         0x4d4c4946u
#define LIBOBJ_INST             0x174f78UL
#define LIBOBJ_MKTEXT           0x12459cUL
#define LIBOBJ_IMPL             0x2ec9b8UL
#define LIBMPR_GET_UNIT         0x2b21e8UL
#define LIBMPR_DMM_DISP         0x2b1d78UL
#define LIBMPR_STREAM_GOT       0x2fda00UL

static const sfx_u32 SFX_ALIASES[13] = { 1034u, 1035u, 1525u, 1526u, 1527u, 1528u, 1529u, 997u, 998u, 999u, 1000u, 1001u, 298u };

#include "stills_fx_block.c"

static struct ux_toast_bus g_sfx_ux_bus;
static u32 g_mock_roll = 0u;
static u32 g_mock_cl   = 0u;
static u32 g_mock_dsq_state = 0u;
static u8 *g_clean_file_buf = NULL;
static u32 g_clean_file_len = 0u;
static u32 g_clean_file_seq = 0u;
static u32 g_clean_file_writes = 0u;
static int g_clean_write_to_disk = 0;

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_sfx_ux_bus;
}
void sfx_host_get_active_stock(u32 *out_roll, u32 *out_cl) {
    *out_roll = g_mock_roll;
    *out_cl   = g_mock_cl;
}
u32 sfx_host_get_dsq_state(void) {
    return g_mock_dsq_state;
}
int sfx_host_write_clean_file(u32 seq, const u8 *buf, u32 len) {
    g_clean_file_writes++;
    g_clean_file_seq = seq;
    free(g_clean_file_buf);
    g_clean_file_buf = (u8 *)malloc(len);
    if (!g_clean_file_buf) return 0;
    memcpy(g_clean_file_buf, buf, len);
    g_clean_file_len = len;
    if (g_clean_write_to_disk) {
        char fname[64];
        snprintf(fname, sizeof(fname), "CLN0%04u.JPG", seq % 10000u);
        FILE *fp = fopen(fname, "wb");
        if (!fp) return 0;
        size_t nw = fwrite(buf, 1, len, fp);
        fclose(fp);
        if (nw != len) return 0;
    }
    return 1;
}

/* =========================================================================
 * Host Mock Runtime (Tracks Every Single mmap/munmap & DMM Handle!)
 * ========================================================================= */

struct mock_mmap_slot {
    void *ptr;
    u64   cap;
    int   active;
};

#define MAX_MOCK_MMAPS 64
static struct mock_mmap_slot g_mmaps[MAX_MOCK_MMAPS];
static int g_live_mmaps = 0;
static int g_total_mmaps = 0;
static u64 g_live_mmap_bytes = 0;
static u64 g_peak_mmap_bytes = 0;

static u32 g_mock_sysmode = 2u;    /* 2 = Stills, 3 = Movie */
static u32 g_mock_rec_status = 0u; /* 0 = idle, 2 = recording */
static u64 g_mock_clock_ms = 1000ULL;
static int g_record_still_calls = 0;
static u32 g_sleep_calls = 0u;
static u32 g_sleep_ms_total = 0u;
static u32 g_unlock_after_sleeps = 0u; /* If >0, unlock DATA()->hook_lock on the Nth sleep! */

struct mock_dmm_unit {
    u32  handle;
    u8  *buf;
    u32  cap;
};

#define MAX_MOCK_DMM 16
static struct mock_dmm_unit g_dmm[MAX_MOCK_DMM];

static void *sfx_host_aligned_calloc(size_t align, size_t bytes) {
    if (bytes == 0u) bytes = align;
#ifdef _WIN32
    void *p = _aligned_malloc(bytes, align);
    if (p) memset(p, 0, bytes);
    return p;
#else
    void *p = NULL;
    if (posix_memalign(&p, align, bytes) != 0) return NULL;
    if (p) memset(p, 0, bytes);
    return p;
#endif
}

static void sfx_host_aligned_free(void *p) {
    if (!p) return;
#ifdef _WIN32
    _aligned_free(p);
#else
    free(p);
#endif
}

void *sfx_host_anon_mmap(u64 bytes, u64 *out_aligned_cap) {
    u64 cap = (bytes + 0xFFFULL) & ~0xFFFULL;
    if (cap == 0ULL) cap = 0x1000ULL;
    for (int i = 0; i < MAX_MOCK_MMAPS; i++) {
        if (!g_mmaps[i].active) {
            void *p = sfx_host_aligned_calloc(4096u, (size_t)cap);
            if (!p) return NULL;
            g_mmaps[i].ptr = p;
            g_mmaps[i].cap = cap;
            g_mmaps[i].active = 1;
            g_live_mmaps++;
            g_total_mmaps++;
            g_live_mmap_bytes += cap;
            if (g_live_mmap_bytes > g_peak_mmap_bytes)
                g_peak_mmap_bytes = g_live_mmap_bytes;
            *out_aligned_cap = cap;
            return p;
        }
    }
    return NULL;
}

void sfx_host_anon_munmap(void *va, u64 cap) {
    if (!va) return;
    for (int i = 0; i < MAX_MOCK_MMAPS; i++) {
        if (g_mmaps[i].active && g_mmaps[i].ptr == va && g_mmaps[i].cap == cap) {
            sfx_host_aligned_free(g_mmaps[i].ptr);
            g_mmaps[i].ptr = NULL;
            g_mmaps[i].active = 0;
            g_live_mmaps--;
            g_live_mmap_bytes -= cap;
            return;
        }
    }
    fprintf(stderr, "FATAL: mismatched munmap(%p, %llu)\n", va, (unsigned long long)cap);
    exit(2);
}

u64 sfx_host_now_ms(void) {
    g_mock_clock_ms += 17ULL;
    return g_mock_clock_ms;
}

void sfx_host_sleep_ms(u32 ms) {
    g_sleep_calls++;
    g_sleep_ms_total += ms;
    if (g_unlock_after_sleeps > 0u && g_sleep_calls == g_unlock_after_sleeps && DATA()) {
        __atomic_store_n(&DATA()->hook_lock, 0u, __ATOMIC_RELEASE);
    }
}

u32 sfx_host_sysmode(void) { return g_mock_sysmode; }
u32 sfx_host_rec_status(void) { return g_mock_rec_status; }
u32 sfx_host_label_make(void) {
    DATA()->label_id = 0x01004200u;
    return 1u;
}

int sfx_host_dmm_resolve(u32 handle, u8 **out_base, u32 *out_cap) {
    for (int i = 0; i < MAX_MOCK_DMM; i++) {
        if (g_dmm[i].handle == handle && g_dmm[i].buf != NULL) {
            *out_base = g_dmm[i].buf;
            *out_cap  = g_dmm[i].cap;
            return 1;
        }
    }
    return 0;
}

u32 sfx_host_stock_record_still(void *in_param, void *out_param) {
    (void)in_param;
    (void)out_param;
    g_record_still_calls++;
    return 0u;
}

/* Cross-platform host multi-core test harness (tracks thread leaks & fault injection!) */
static int g_mt_enabled     = 1;
static int g_mt_fail_after  = -1; /* -1 = no spawn failure; >=0 = fail after N spawns in current call */
static int g_mt_fail_alloc  = 0;
static volatile s32 g_mt_live_threads  = 0;
static volatile s32 g_mt_total_spawns  = 0;
static volatile s32 g_mt_batch_spawns  = 0;

#ifdef _WIN32
static DWORD WINAPI sfx_win_worker_entry(LPVOID arg) {
    (void)sfx_worker_entry(arg);
    return 0;
}
#endif

static int sfx_host_mt_spawn(u64 *out_tid, void *arg, void *ctx) {
    (void)ctx;
    s32 n = __atomic_fetch_add(&g_mt_batch_spawns, 1, __ATOMIC_ACQ_REL);
    if (g_mt_fail_after >= 0 && n >= g_mt_fail_after) return -1;
#ifdef _WIN32
    HANDLE h = CreateThread(NULL, 256 * 1024, sfx_win_worker_entry, arg, 0, NULL);
    if (!h) return -1;
    *out_tid = (u64)(uintptr_t)h;
#else
    pthread_t pt;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    int rc = pthread_create(&pt, &attr, sfx_worker_entry, arg);
    pthread_attr_destroy(&attr);
    if (rc != 0) return -1;
    *out_tid = (u64)(uintptr_t)pt;
#endif
    __atomic_fetch_add(&g_mt_live_threads, 1, __ATOMIC_ACQ_REL);
    __atomic_fetch_add(&g_mt_total_spawns, 1, __ATOMIC_ACQ_REL);
    return 0;
}

static void sfx_host_mt_join(u64 tid, void *ctx) {
    (void)ctx;
#ifdef _WIN32
    HANDLE h = (HANDLE)(uintptr_t)tid;
    WaitForSingleObject(h, INFINITE);
    CloseHandle(h);
#else
    pthread_join((pthread_t)(uintptr_t)tid, NULL);
#endif
    __atomic_fetch_sub(&g_mt_live_threads, 1, __ATOMIC_ACQ_REL);
}

static void *sfx_host_mt_alloc(u64 bytes, u64 *out_cap, void *ctx) {
    if (g_mt_fail_alloc) return NULL;
    struct sfx_data *d = (struct sfx_data *)ctx;
    void *p = sfx_host_anon_mmap(bytes, out_cap);
    if (p && d) __atomic_fetch_add(&d->mmap_active, 1u, __ATOMIC_RELAXED);
    return p;
}

static void sfx_host_mt_free(void *va, u64 cap, void *ctx) {
    struct sfx_data *d = (struct sfx_data *)ctx;
    if (va && cap) {
        sfx_host_anon_munmap(va, cap);
        if (d) __atomic_fetch_sub(&d->mmap_active, 1u, __ATOMIC_RELAXED);
    }
}

static void sfx_host_mt_wait(volatile u32 *addr, u32 expected, void *ctx) {
    (void)ctx;
#ifdef _WIN32
    (void)addr; (void)expected;
    SwitchToThread();
#elif defined(__linux__)
    (void)syscall(SYS_futex, (void *)addr, FUTEX_WAIT_PRIVATE, expected, NULL, NULL, 0);
#else
    (void)addr; (void)expected;
    sched_yield();
#endif
}

static void sfx_host_mt_wake(volatile u32 *addr, void *ctx) {
    (void)ctx;
#ifdef _WIN32
    (void)addr;
#elif defined(__linux__)
    (void)syscall(SYS_futex, (void *)addr, FUTEX_WAKE_PRIVATE, 0x7fffffff, NULL, NULL, 0);
#else
    (void)addr;
#endif
}

void sfx_host_setup_mt(struct sfx_workspace *ws, struct sfx_data *d) {
    __atomic_store_n(&g_mt_batch_spawns, 0, __ATOMIC_RELEASE);
    if (!g_mt_enabled) {
        memset(&ws->mt, 0, sizeof(ws->mt));
        return;
    }
    ws->mt.spawn       = sfx_host_mt_spawn;
    ws->mt.join        = sfx_host_mt_join;
    ws->mt.alloc       = sfx_host_mt_alloc;
    ws->mt.free_fn     = sfx_host_mt_free;
    ws->mt.wait_u32    = sfx_host_mt_wait;
    ws->mt.wake_u32    = sfx_host_mt_wake;
    ws->mt.ctx         = (void *)d;
    ws->mt.max_workers = 2u; /* Wave 19 F-12: 2 workers + main = 3 cores matching Cpus_allowed=7! */
}

/* =========================================================================
 * Test Helpers: Planar YCbCr Image Builder, Baseline JPEG Encoder & Decoder
 * ========================================================================= */

#define CHECK(cond, msg, ...) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: " msg "\n", __FILE__, __LINE__, ##__VA_ARGS__); \
        exit(1); \
    } \
} while (0)

struct test_img {
    u16 w, h;
    u8  ncomp;
    u8 *y;
    u8 *cb;
    u8 *cr;
};

static struct test_img img_alloc(u16 w, u16 h, u8 ncomp) {
    struct test_img im;
    im.w = w; im.h = h; im.ncomp = ncomp;
    size_t n = (size_t)w * (size_t)h;
    im.y  = (u8 *)calloc(n, 1);
    im.cb = (u8 *)calloc(n, 1);
    im.cr = (u8 *)calloc(n, 1);
    memset(im.cb, 128, n);
    memset(im.cr, 128, n);
    return im;
}

static void img_free(struct test_img *im) {
    free(im->y); free(im->cb); free(im->cr);
    im->y = im->cb = im->cr = NULL;
}

/* Encode planar test_img into a real Baseline JPEG using our freestanding encoder
   (with configurable 4:2:2 / 4:2:0 / 4:4:4 / 1-comp, DRI, APP1, and prefix!). */
static u32 encode_test_jpeg(struct sfx_workspace *ws, const struct test_img *im,
                            u8 h_samp, u8 v_samp, u8 qval, u16 dri,
                            u32 prefix_bytes, int add_app1,
                            u8 *out_buf, u32 out_cap) {
    struct sfx_jpeg_dec fake_d;
    memset(&fake_d, 0, sizeof(fake_d));

    u8 hdr_src[512];
    memset(hdr_src, 0x5A, sizeof(hdr_src));
    u32 meta_pos = prefix_bytes + 2u;
    if (add_app1) {
        static const u8 app1[16] = {
            0xFF, 0xE1, 0x00, 0x0E, 'E', 'x', 'i', 'f', 0, 0, 'S', 'O', 'N', 'Y', 0x12, 0x34
        };
        memcpy(hdr_src + meta_pos, app1, sizeof(app1));
        fake_d.n_meta = 1u;
        fake_d.meta_off[0] = meta_pos;
        fake_d.meta_len[0] = sizeof(app1);
    }

    fake_d.data = hdr_src;
    fake_d.soi_off = prefix_bytes;
    fake_d.width = im->w;
    fake_d.height = im->h;
    fake_d.ncomp = im->ncomp;
    fake_d.h_max = (im->ncomp == 1u) ? 1u : h_samp;
    fake_d.v_max = (im->ncomp == 1u) ? 1u : v_samp;
    fake_d.mcu_w = (u16)(fake_d.h_max * 8u);
    fake_d.mcu_h = (u16)(fake_d.v_max * 8u);
    fake_d.mcus_x = ((u32)im->w + fake_d.mcu_w - 1u) / fake_d.mcu_w;
    fake_d.mcus_y = ((u32)im->h + fake_d.mcu_h - 1u) / fake_d.mcu_h;
    fake_d.restart_interval = dri;

    for (u32 c = 0u; c < im->ncomp; c++) {
        fake_d.comp[c].id = (u8)(c + 1u);
        fake_d.comp[c].h_samp = (c == 0u) ? fake_d.h_max : 1u;
        fake_d.comp[c].v_samp = (c == 0u) ? fake_d.v_max : 1u;
        fake_d.comp[c].qt_id  = (c == 0u) ? 0u : 1u;
    }
    for (u32 i = 0u; i < 64u; i++) {
        fake_d.qt[0][i] = qval;
        fake_d.qt[1][i] = qval;
    }
    fake_d.qt_valid[0] = fake_d.qt_valid[1] = 1u;

    /* Reuse sfx_process_jpeg's exact internal encoder via sfx_parse_jpeg decode verification!
       First build header + strips into out_buf via a clean helper: */
    /* Since sfx_enc_* are static in stills_fx_core.c, let's build a minimal valid uncompressed-style
       qt=qval Baseline JPEG OR include a tiny 50-line standalone reference encoder here so our test
       independently cross-checks stills_fx_core.c against an independent encoder/decoder! */
    (void)ws;
    /* Independent reference Baseline JPEG encoder (cross-validates stills_fx_core.c!) */
    u32 pos = 0u;
    if (prefix_bytes > 0u) {
        memcpy(out_buf, hdr_src, prefix_bytes);
        pos += prefix_bytes;
    }
    out_buf[pos++] = 0xFF; out_buf[pos++] = 0xD8;
    if (add_app1) {
        memcpy(out_buf + pos, hdr_src + meta_pos, 16u);
        pos += 16u;
    }
    /* DQT 0 (and 1 if 3-comp) */
    u32 nqt = (im->ncomp > 1u) ? 2u : 1u;
    for (u32 t = 0u; t < nqt; t++) {
        out_buf[pos++] = 0xFF; out_buf[pos++] = 0xDB;
        out_buf[pos++] = 0x00; out_buf[pos++] = 67u;
        out_buf[pos++] = (u8)t;
        for (u32 z = 0u; z < 64u; z++) out_buf[pos++] = qval;
    }
    /* SOF0 */
    out_buf[pos++] = 0xFF; out_buf[pos++] = 0xC0;
    u16 sof_len = (u16)(8u + 3u * im->ncomp);
    out_buf[pos++] = (u8)(sof_len >> 8); out_buf[pos++] = (u8)sof_len;
    out_buf[pos++] = 8u;
    out_buf[pos++] = (u8)(im->h >> 8); out_buf[pos++] = (u8)im->h;
    out_buf[pos++] = (u8)(im->w >> 8); out_buf[pos++] = (u8)im->w;
    out_buf[pos++] = im->ncomp;
    for (u32 c = 0u; c < im->ncomp; c++) {
        out_buf[pos++] = (u8)(c + 1u);
        u8 hs = (c == 0u) ? fake_d.h_max : 1u;
        u8 vs = (c == 0u) ? fake_d.v_max : 1u;
        out_buf[pos++] = (u8)((hs << 4) | vs);
        out_buf[pos++] = (u8)((c == 0u) ? 0u : 1u);
    }
    /* Standard Annex K DHT (table 0 DC & AC; sufficient for all components) */
    static const u8 std_dc_bits[16] = { 0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0 };
    static const u8 std_dc_vals[12] = { 0,1,2,3,4,5,6,7,8,9,10,11 };
    static const u8 std_ac_bits[16] = { 0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,0x7d };
    static const u8 std_ac_vals[162] = {
        0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,
        0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,
        0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,
        0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
        0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
        0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
        0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,
        0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,
        0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,
        0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
        0xf9,0xfa
    };
    out_buf[pos++] = 0xFF; out_buf[pos++] = 0xC4;
    out_buf[pos++] = 0x00; out_buf[pos++] = 31u;
    out_buf[pos++] = 0x00;
    memcpy(out_buf + pos, std_dc_bits, 16u); pos += 16u;
    memcpy(out_buf + pos, std_dc_vals, 12u); pos += 12u;

    out_buf[pos++] = 0xFF; out_buf[pos++] = 0xC4;
    out_buf[pos++] = 0x00; out_buf[pos++] = 181u;
    out_buf[pos++] = 0x10;
    memcpy(out_buf + pos, std_ac_bits, 16u); pos += 16u;
    memcpy(out_buf + pos, std_ac_vals, 162u); pos += 162u;

    if (dri > 0u) {
        out_buf[pos++] = 0xFF; out_buf[pos++] = 0xDD;
        out_buf[pos++] = 0x00; out_buf[pos++] = 0x04;
        out_buf[pos++] = (u8)(dri >> 8); out_buf[pos++] = (u8)dri;
    }

    /* SOS */
    out_buf[pos++] = 0xFF; out_buf[pos++] = 0xDA;
    u16 sos_len = (u16)(6u + 2u * im->ncomp);
    out_buf[pos++] = (u8)(sos_len >> 8); out_buf[pos++] = (u8)sos_len;
    out_buf[pos++] = im->ncomp;
    for (u32 c = 0u; c < im->ncomp; c++) {
        out_buf[pos++] = (u8)(c + 1u);
        out_buf[pos++] = 0x00u; /* Table 0 DC & AC */
    }
    out_buf[pos++] = 0u; out_buf[pos++] = 63u; out_buf[pos++] = 0u;

    /* Build canonical codes from std_dc / std_ac */
    u16 dc_code[256] = {0}, ac_code[256] = {0};
    u8  dc_sz[256] = {0},   ac_sz[256] = {0};
    {
        u32 code = 0u, p = 0u;
        for (u32 l = 1u; l <= 16u; l++) {
            for (u32 i = 0u; i < std_dc_bits[l - 1u]; i++, p++) {
                dc_code[std_dc_vals[p]] = (u16)code++;
                dc_sz[std_dc_vals[p]]   = (u8)l;
            }
            code <<= 1;
        }
        code = 0u; p = 0u;
        for (u32 l = 1u; l <= 16u; l++) {
            for (u32 i = 0u; i < std_ac_bits[l - 1u]; i++, p++) {
                ac_code[std_ac_vals[p]] = (u16)code++;
                ac_sz[std_ac_vals[p]]   = (u8)l;
            }
            code <<= 1;
        }
    }

    static const u8 zz[64] = {
         0, 1, 8,16, 9, 2, 3,10,17,24,32,25,18,11, 4, 5,
        12,19,26,33,40,48,41,34,27,20,13, 6, 7,14,21,28,
        35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,
        58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63
    };
    double cos_t[8][8];
    const double pi = 3.14159265358979323846;
    for (int u = 0; u < 8; u++)
        for (int x = 0; x < 8; x++)
            cos_t[u][x] = cos(((2.0 * x + 1.0) * u * pi) / 16.0);

    u64 bbuf = 0ULL;
    u32 bcnt = 0u;
    s32 dc_pred[3] = {0, 0, 0};
    u32 mcu_rst = 0u, rst_idx = 0u;

    #define PUT_BITS(bits_, nb_) do { \
        u32 _nb = (nb_); \
        bbuf = (bbuf << _nb) | ((u64)(bits_) & ((1ULL << _nb) - 1ULL)); \
        bcnt += _nb; \
        while (bcnt >= 8u) { \
            bcnt -= 8u; \
            u8 _b = (u8)((bbuf >> bcnt) & 0xFFULL); \
            CHECK(pos + 4u < out_cap, "test encoder overflow"); \
            out_buf[pos++] = _b; \
            if (_b == 0xFFu) out_buf[pos++] = 0x00u; \
        } \
    } while (0)

    for (u32 my = 0u; my < fake_d.mcus_y; my++) {
        for (u32 mx = 0u; mx < fake_d.mcus_x; mx++) {
            if (dri > 0u && mcu_rst == dri) {
                if (bcnt > 0u) {
                    u32 pad = 8u - bcnt;
                    PUT_BITS((1u << pad) - 1u, pad);
                }
                out_buf[pos++] = 0xFFu;
                out_buf[pos++] = (u8)(0xD0u + rst_idx);
                rst_idx = (rst_idx + 1u) & 7u;
                dc_pred[0] = dc_pred[1] = dc_pred[2] = 0;
                mcu_rst = 0u;
            }

            for (u32 c = 0u; c < im->ncomp; c++) {
                const u8 *pl = (c == 0u) ? im->y : (c == 1u) ? im->cb : im->cr;
                u32 hs = fake_d.comp[c].h_samp, vs = fake_d.comp[c].v_samp;
                u32 sx_step = fake_d.h_max / hs;
                u32 sy_step = fake_d.v_max / vs;

                for (u32 vy = 0u; vy < vs; vy++) {
                    for (u32 hx = 0u; hx < hs; hx++) {
                        double blk[8][8];
                        for (u32 r = 0u; r < 8u; r++) {
                            for (u32 k = 0u; k < 8u; k++) {
                                double sum = 0.0;
                                for (u32 dy = 0u; dy < sy_step; dy++) {
                                    for (u32 dx = 0u; dx < sx_step; dx++) {
                                        u32 px = mx * fake_d.mcu_w + (hx * 8u + k) * sx_step + dx;
                                        u32 py = my * fake_d.mcu_h + (vy * 8u + r) * sy_step + dy;
                                        if (px >= im->w) px = im->w - 1u;
                                        if (py >= im->h) py = im->h - 1u;
                                        sum += (double)pl[py * im->w + px];
                                    }
                                }
                                blk[r][k] = sum / (double)(sx_step * sy_step) - 128.0;
                            }
                        }
                        /* Exact floating-point reference 2D DCT-II! */
                        s32 q[64];
                        for (int u = 0; u < 8; u++) {
                            double cu = (u == 0) ? (1.0 / sqrt(2.0)) : 1.0;
                            for (int v = 0; v < 8; v++) {
                                double cv = (v == 0) ? (1.0 / sqrt(2.0)) : 1.0;
                                double s = 0.0;
                                for (int y = 0; y < 8; y++)
                                    for (int x = 0; x < 8; x++)
                                        s += blk[y][x] * cos_t[u][y] * cos_t[v][x];
                                double dct = 0.25 * cu * cv * s;
                                q[u * 8 + v] = (s32)lrint(dct / (double)qval);
                            }
                        }

                        s32 diff = q[0] - dc_pred[c];
                        dc_pred[c] = q[0];
                        u32 ad = (diff < 0) ? (u32)(-diff) : (u32)diff;
                        u32 cat = 0u; while (ad) { ad >>= 1; cat++; }
                        PUT_BITS(dc_code[cat], dc_sz[cat]);
                        if (cat > 0u) {
                            u32 mag = (diff < 0) ? (u32)(diff + (1 << cat) - 1) : (u32)diff;
                            PUT_BITS(mag, cat);
                        }
                        u32 run = 0u;
                        for (u32 z = 1u; z < 64u; z++) {
                            s32 ac = q[zz[z]];
                            if (ac == 0) run++;
                            else {
                                while (run >= 16u) {
                                    PUT_BITS(ac_code[0xF0], ac_sz[0xF0]);
                                    run -= 16u;
                                }
                                u32 aa = (ac < 0) ? (u32)(-ac) : (u32)ac;
                                u32 acat = 0u; while (aa) { aa >>= 1; acat++; }
                                u32 sym = (run << 4) | acat;
                                PUT_BITS(ac_code[sym], ac_sz[sym]);
                                u32 mag = (ac < 0) ? (u32)(ac + (1 << acat) - 1) : (u32)ac;
                                PUT_BITS(mag, acat);
                                run = 0u;
                            }
                        }
                        if (run > 0u) PUT_BITS(ac_code[0x00], ac_sz[0x00]);
                    }
                }
            }
            mcu_rst++;
        }
    }
    if (bcnt > 0u) {
        u32 pad = 8u - bcnt;
        PUT_BITS((1u << pad) - 1u, pad);
    }
    #undef PUT_BITS
    out_buf[pos++] = 0xFFu; out_buf[pos++] = 0xD9u;
    return pos;
}

/* Independent floating-point reference Baseline JPEG decoder (verifies output bitstream
   is 100% ISO/IEC 10918-1 compliant and decodable by third-party & Sony Playback decoders!). */
static struct test_img decode_verify_jpeg(const u8 *jpg, u32 len, u32 expected_soi_off) {
    u16 w = 0, h = 0;
    u32 soi = 9999u;
    CHECK(sfx_jpeg_probe(jpg, len, &w, &h, &soi) == SFX_OK, "probe failed on output JPEG");
    CHECK(soi == expected_soi_off, "SOI offset mismatch: got %u want %u", soi, expected_soi_off);
    CHECK(jpg[len - 2u] == 0xFFu && jpg[len - 1u] == 0xD9u, "missing EOI FFD9");

    /* Use a fresh workspace to decode strips via sfx_jpeg_dec + floating-point IDCT cross-check */
    struct sfx_workspace *ws = (struct sfx_workspace *)sfx_host_aligned_calloc(4096u, sizeof(*ws));
    CHECK(ws != NULL, "oom");
    /* Run a zero-grain identity decode by parsing and decoding strips */
    struct test_img out = img_alloc(w, h, 3u);

    /* Parse via core's parser by running SFX_MODE_GRAIN_FINE? No, let's inspect raw decoded pixels
       using a minimal independent Baseline Huffman + floating-point IDCT reader! */
    u16 qt[4][64];
    memset(qt, 0, sizeof(qt));
    struct { u8 id, hs, vs, tq, td, ta; } comp[3];
    memset(comp, 0, sizeof(comp));
    u8 ncomp = 0, hmax = 1, vmax = 1;
    u16 dri = 0;

    struct hdec {
        u8 bits[17];
        u8 val[256];
        s32 maxcode[18];
        s32 valoff[18];
    } dch[4], ach[4];
    memset(dch, 0, sizeof(dch));
    memset(ach, 0, sizeof(ach));

    static const u8 zz[64] = {
         0, 1, 8,16, 9, 2, 3,10,17,24,32,25,18,11, 4, 5,
        12,19,26,33,40,48,41,34,27,20,13, 6, 7,14,21,28,
        35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,
        58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63
    };

    u32 pos = soi + 2u;
    u32 scan_pos = 0u;
    while (pos + 2u <= len) {
        CHECK(jpg[pos] == 0xFFu, "bad marker prefix at %u", pos);
        while (pos < len && jpg[pos] == 0xFFu) pos++;
        u8 mk = jpg[pos++];
        u32 sl = ((u32)jpg[pos] << 8) | jpg[pos + 1u];
        const u8 *seg = jpg + pos + 2u;
        u32 pl = sl - 2u;
        if (mk == 0xDBu) {
            u32 o = 0;
            while (o < pl) {
                u8 tq = seg[o++] & 0x0Fu;
                for (u32 z = 0; z < 64u; z++) qt[tq][zz[z]] = seg[o + z];
                o += 64u;
            }
        } else if (mk == 0xC0u) {
            ncomp = seg[5];
            out.ncomp = ncomp;
            for (u32 c = 0; c < ncomp; c++) {
                comp[c].id = seg[6u + 3u * c];
                comp[c].hs = seg[7u + 3u * c] >> 4;
                comp[c].vs = seg[7u + 3u * c] & 0x0Fu;
                comp[c].tq = seg[8u + 3u * c];
                if (comp[c].hs > hmax) hmax = comp[c].hs;
                if (comp[c].vs > vmax) vmax = comp[c].vs;
            }
            if (ncomp == 1u) { hmax = 1u; vmax = 1u; }
        } else if (mk == 0xC4u) {
            u32 o = 0;
            while (o < pl) {
                u8 info = seg[o++];
                struct hdec *hd = ((info >> 4) == 0) ? &dch[info & 3u] : &ach[info & 3u];
                u32 sum = 0;
                for (u32 l = 1; l <= 16u; l++) { hd->bits[l] = seg[o++]; sum += hd->bits[l]; }
                memcpy(hd->val, seg + o, sum);
                o += sum;
                u16 hcode[256]; u8 hsz[256]; u32 k = 0;
                for (u32 l = 1; l <= 16u; l++)
                    for (u32 i = 0; i < hd->bits[l]; i++) hsz[k++] = (u8)l;
                u32 code = 0, si = 1, idx = 0;
                while (idx < k) {
                    while (idx < k && hsz[idx] == si) hcode[idx++] = (u16)code++;
                    code <<= 1; si++;
                }
                u32 p = 0;
                for (u32 l = 1; l <= 16u; l++) {
                    if (hd->bits[l]) {
                        hd->valoff[l] = (s32)p - (s32)hcode[p];
                        p += hd->bits[l];
                        hd->maxcode[l] = (s32)hcode[p - 1u];
                    } else hd->maxcode[l] = -1;
                }
            }
        } else if (mk == 0xDDu) {
            dri = (u16)(((u32)seg[0] << 8) | seg[1]);
        } else if (mk == 0xDAu) {
            u8 ns = seg[0];
            for (u32 j = 0; j < ns; j++) {
                u8 cid = seg[1u + 2u * j];
                u8 tdta = seg[2u + 2u * j];
                for (u32 c = 0; c < ncomp; c++) {
                    if (comp[c].id == cid) {
                        comp[c].td = tdta >> 4;
                        comp[c].ta = tdta & 0x0Fu;
                    }
                }
            }
            scan_pos = pos + sl;
            break;
        }
        pos += sl;
    }
    CHECK(scan_pos > 0u, "missing SOS in output JPEG");

    double cos_t[8][8];
    const double pi = 3.14159265358979323846;
    for (int u = 0; u < 8; u++)
        for (int x = 0; x < 8; x++)
            cos_t[u][x] = cos(((2.0 * x + 1.0) * u * pi) / 16.0);

    u32 bp = scan_pos;
    u64 bbuf = 0ULL;
    u32 bcnt = 0u;
    int hit_mk = 0;
    s32 dcp[3] = {0, 0, 0};
    u32 mcu_rst = 0u;

    #define NEXT_BIT(b_out_) do { \
        if (bcnt == 0u) { \
            CHECK(!hit_mk && bp < len, "unexpected scan EOF"); \
            u8 _b = jpg[bp++]; \
            if (_b == 0xFFu) { \
                u8 _m = jpg[bp++]; \
                CHECK(_m == 0x00u, "unexpected unstuffed marker 0xFF%02X", _m); \
            } \
            bbuf = _b; bcnt = 8u; \
        } \
        bcnt--; \
        (b_out_) = (s32)((bbuf >> bcnt) & 1ULL); \
    } while (0)

    u32 mcu_w = (u32)hmax * 8u, mcu_h = (u32)vmax * 8u;
    u32 mcus_x = (w + mcu_w - 1u) / mcu_w;
    u32 mcus_y = (h + mcu_h - 1u) / mcu_h;

    for (u32 my = 0; my < mcus_y; my++) {
        for (u32 mx = 0; mx < mcus_x; mx++) {
            if (dri > 0u && mcu_rst == dri) {
                bcnt = 0u; bbuf = 0ULL;
                CHECK(bp + 2u <= len && jpg[bp] == 0xFFu &&
                      jpg[bp + 1u] >= 0xD0u && jpg[bp + 1u] <= 0xD7u,
                      "missing expected RST marker");
                bp += 2u;
                dcp[0] = dcp[1] = dcp[2] = 0;
                mcu_rst = 0u;
            }
            for (u32 c = 0; c < ncomp; c++) {
                u8 *pl = (c == 0u) ? out.y : (c == 1u) ? out.cb : out.cr;
                u32 hs = comp[c].hs, vs = comp[c].vs;
                u32 sx = hmax / hs, sy = vmax / vs;
                for (u32 vy = 0; vy < vs; vy++) {
                    for (u32 hx = 0; hx < hs; hx++) {
                        s32 coef[64] = {0};
                        const struct hdec *hd = &dch[comp[c].td];
                        s32 code = 0; int sym = -1;
                        for (u32 l = 1; l <= 16u; l++) {
                            s32 bit; NEXT_BIT(bit);
                            code = (code << 1) | bit;
                            if (code <= hd->maxcode[l]) { sym = hd->val[code + hd->valoff[l]]; break; }
                        }
                        CHECK(sym >= 0 && sym <= 11, "bad DC sym");
                        s32 dv = 0;
                        for (int b = 0; b < sym; b++) { s32 bit; NEXT_BIT(bit); dv = (dv << 1) | bit; }
                        if (sym > 0 && dv < (1 << (sym - 1))) dv += -(1 << sym) + 1;
                        dcp[c] += dv;
                        coef[0] = dcp[c];

                        const struct hdec *ha = &ach[comp[c].ta];
                        u32 k = 1u;
                        while (k < 64u) {
                            code = 0; sym = -1;
                            for (u32 l = 1; l <= 16u; l++) {
                                s32 bit; NEXT_BIT(bit);
                                code = (code << 1) | bit;
                                if (code <= ha->maxcode[l]) { sym = ha->val[code + ha->valoff[l]]; break; }
                            }
                            CHECK(sym >= 0, "bad AC sym");
                            u32 r = (u32)(sym >> 4), s = (u32)(sym & 0x0Fu);
                            if (s == 0u) {
                                if (r == 15u) { k += 16u; continue; }
                                break;
                            }
                            k += r;
                            CHECK(k < 64u, "AC run overflow");
                            s32 av = 0;
                            for (u32 b = 0; b < s; b++) { s32 bit; NEXT_BIT(bit); av = (av << 1) | bit; }
                            if (av < (1 << (s - 1u))) av += -(1 << s) + 1;
                            coef[zz[k++]] = av;
                        }

                        double deq[8][8];
                        for (int u = 0; u < 8; u++)
                            for (int v = 0; v < 8; v++)
                                deq[u][v] = (double)coef[u * 8 + v] * (double)qt[comp[c].tq][u * 8 + v];

                        for (u32 r = 0; r < 8u; r++) {
                            for (u32 col = 0; col < 8u; col++) {
                                double s = 0.0;
                                for (int u = 0; u < 8; u++) {
                                    double cu = (u == 0) ? (1.0 / sqrt(2.0)) : 1.0;
                                    for (int v = 0; v < 8; v++) {
                                        double cv = (v == 0) ? (1.0 / sqrt(2.0)) : 1.0;
                                        s += cu * cv * deq[u][v] * cos_t[u][r] * cos_t[v][col];
                                    }
                                }
                                int pv = (int)lrint(0.25 * s + 128.0);
                                if (pv < 0) pv = 0;
                                if (pv > 255) pv = 255;
                                for (u32 dy = 0; dy < sy; dy++) {
                                    for (u32 dx = 0; dx < sx; dx++) {
                                        u32 px = mx * mcu_w + (hx * 8u + col) * sx + dx;
                                        u32 py = my * mcu_h + (vy * 8u + r) * sy + dy;
                                        if (px < w && py < h) pl[py * w + px] = (u8)pv;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            mcu_rst++;
        }
    }
    #undef NEXT_BIT
    sfx_host_aligned_free(ws);
    return out;
}

/* =========================================================================
 * Individual Test Suites
 * ========================================================================= */

static void test_codec_formats_and_prefixes(struct sfx_workspace *ws) {
    printf("[1/7] Testing Baseline JPEG codec (4:2:2, 4:2:0, 4:4:4, Gray, DRI, APP1, 0xa4 prefix, odd dims)...\n");
    u8 *in_jpg  = (u8 *)malloc(2 * 1024 * 1024);
    u8 *out_jpg = (u8 *)malloc(2 * 1024 * 1024);
    CHECK(in_jpg && out_jpg, "oom");

    struct {
        u16 w, h; u8 nc, hs, vs; u16 dri; u32 pfx; int app1;
    } cases[] = {
        { 320, 240, 3, 2, 1, 0,  0,    1 }, /* Sony mainJpg 4:2:2 + APP1 */
        { 320, 240, 3, 2, 1, 7,  0xa4, 1 }, /* Sony screenNail 0xa4 prefix + 4:2:2 + DRI=7 */
        { 160, 120, 3, 2, 2, 5,  0,    0 }, /* Sony thumJpg 4:2:0 + DRI=5 */
        { 192, 144, 3, 1, 1, 0,  0,    1 }, /* 4:4:4 */
        { 128,  96, 1, 1, 1, 4,  0,    0 }, /* 1-comp Grayscale + DRI=4 */
        { 259, 195, 3, 2, 2, 11, 0,    1 }, /* Non-multiple-of-16 odd dimensions */
    };

    for (size_t ci = 0; ci < sizeof(cases) / sizeof(cases[0]); ci++) {
        struct test_img src = img_alloc(cases[ci].w, cases[ci].h, cases[ci].nc);
        for (u32 y = 0; y < src.h; y++) {
            for (u32 x = 0; x < src.w; x++) {
                src.y[y * src.w + x]  = (u8)((x * 190u) / src.w + (y * 50u) / src.h + 10u);
                if (src.ncomp > 1u) {
                    src.cb[y * src.w + x] = (u8)(96u + (x * 64u) / src.w);
                    src.cr[y * src.w + x] = (u8)(160u - (y * 64u) / src.h);
                }
            }
        }
        u32 in_len = encode_test_jpeg(ws, &src, cases[ci].hs, cases[ci].vs, 2u,
                                      cases[ci].dri, cases[ci].pfx, cases[ci].app1,
                                      in_jpg, 2 * 1024 * 1024);
        u32 out_len = 0u;
        u16 ow = 0, oh = 0;
        sfx_err_t er = sfx_process_jpeg(ws, in_jpg, in_len, NULL, 0u,
                                        out_jpg, 2 * 1024 * 1024, &out_len,
                                        SFX_MODE_GRAIN_FINE, 0x12345678u, &ow, &oh);
        CHECK(er == SFX_OK, "case %zu failed: err=%d", ci, (int)er);
        CHECK(ow == src.w && oh == src.h, "dims mismatch");
        if (cases[ci].pfx > 0u) {
            CHECK(memcmp(in_jpg, out_jpg, cases[ci].pfx) == 0, "0xa4 screenNail prefix corrupted!");
        }
        struct test_img dec = decode_verify_jpeg(out_jpg, out_len, cases[ci].pfx);
        double mse = 0.0;
        for (size_t i = 0; i < (size_t)src.w * src.h; i++) {
            double d = (double)dec.y[i] - (double)src.y[i];
            mse += d * d;
        }
        mse /= (double)((size_t)src.w * src.h);
        /* With Fine grain (RMS ~ 3..4.5), RMSE against clean ramp should stay bounded [1.5 .. 8.0] */
        double rmse = sqrt(mse);
        CHECK(rmse >= 1.2 && rmse <= 8.5, "case %zu unexpected RMSE %.3f", ci, rmse);
        img_free(&dec);
        img_free(&src);
    }

    free(in_jpg);
    free(out_jpg);
}

static void test_grain_statistics_and_midtone_curve(struct sfx_workspace *ws) {
    printf("[2/7] Testing 35mm Film Grain RMS hierarchy, zero mean drift, midtone H&D curve & clump correlation...\n");
    const u16 W = 384u, H_IMG = 128u; /* 3 horizontal zones of 128x128: Shadow=12, Mid=122, High=246 */
    struct test_img src = img_alloc(W, H_IMG, 3u);
    for (u32 y = 0; y < H_IMG; y++) {
        for (u32 x = 0; x < W; x++) {
            src.y[y * W + x] = (x < 128u) ? 12u : (x < 256u) ? 122u : 246u;
        }
    }

    u8 *in_jpg  = (u8 *)malloc(1024 * 1024);
    u8 *out_jpg = (u8 *)malloc(1024 * 1024);
    u32 in_len = encode_test_jpeg(ws, &src, 1u, 1u, 1u /* qt=1 lossless-ish */, 0u, 0u, 0,
                                  in_jpg, 1024 * 1024);

    sfx_mode_t modes[3] = { SFX_MODE_GRAIN_FINE, SFX_MODE_GRAIN_CLASSIC, SFX_MODE_GRAIN_800T };
    double rms_mid[3] = {0, 0, 0};

    for (int mi = 0; mi < 3; mi++) {
        u32 out_len = 0u;
        CHECK(sfx_process_jpeg(ws, in_jpg, in_len, NULL, 0u,
                               out_jpg, 1024 * 1024, &out_len,
                               modes[mi], 0xCAFE1234u + (u32)mi, NULL, NULL) == SFX_OK,
              "grain mode %d failed", mi);
        struct test_img dec = decode_verify_jpeg(out_jpg, out_len, 0u);

        /* Measure mean & variance inside interior of each tonal zone (avoiding 8px zone border) */
        double mean_z[3] = {0}, var_z[3] = {0};
        u32 x_starts[3] = { 16u, 144u, 272u };
        double targets[3] = { 12.0, 122.0, 246.0 };

        for (int z = 0; z < 3; z++) {
            u32 cnt = 0u;
            for (u32 y = 8u; y < H_IMG - 8u; y++) {
                for (u32 x = x_starts[z]; x < x_starts[z] + 96u; x++) {
                    mean_z[z] += dec.y[y * W + x];
                    cnt++;
                }
            }
            mean_z[z] /= (double)cnt;
            for (u32 y = 8u; y < H_IMG - 8u; y++) {
                for (u32 x = x_starts[z]; x < x_starts[z] + 96u; x++) {
                    double d = (double)dec.y[y * W + x] - mean_z[z];
                    var_z[z] += d * d;
                }
            }
            var_z[z] /= (double)cnt;
            if (z == 1) {
                CHECK(fabs(mean_z[1] - targets[1]) < 0.75,
                      "mode %d midtone mean drift %.3f vs %.1f", mi, mean_z[1], targets[1]);
            }
        }

        rms_mid[mi] = sqrt(var_z[1]);
        printf("      mode=%d: RMS_shadow=%.2f  RMS_mid=%.2f  RMS_high=%.2f  mean_mid=%.2f\n",
               (int)modes[mi], sqrt(var_z[0]), rms_mid[mi], sqrt(var_z[2]), mean_z[1]);

        /* Verify authentic H&D film grain response: midtone variance >> shadow & highlight,
           and highlight texture is never clipped flat to 0! */
        CHECK(sqrt(var_z[2]) > 0.35, "mode %d clipped highlight grain to %.3f", mi, sqrt(var_z[2]));
        CHECK(var_z[1] > 1.8 * var_z[0], "mode %d midtone var %.2f not > 1.8x shadow var %.2f",
              mi, var_z[1], var_z[0]);
        CHECK(var_z[1] > 2.2 * var_z[2], "mode %d midtone var %.2f not > 2.2x highlight var %.2f",
              mi, var_z[1], var_z[2]);

        /* Verify positive spatial clump correlation & seamless 16-row MCU strip boundary (y=15..16) */
        if (mi >= 1) {
            double cov_adj = 0.0, cov_seam = 0.0;
            u32 n_adj = 0u, n_seam = 0u;
            for (u32 y = 8u; y < H_IMG - 9u; y++) {
                for (u32 x = 144u; x < 240u; x++) {
                    double a = (double)dec.y[y * W + x] - mean_z[1];
                    double b = (double)dec.y[(y + 1u) * W + x] - mean_z[1];
                    if ((y & 15u) == 15u) { cov_seam += a * b; n_seam++; }
                    else                  { cov_adj  += a * b; n_adj++;  }
                }
            }
            double corr_adj  = (cov_adj / n_adj) / var_z[1];
            double corr_seam = (cov_seam / n_seam) / var_z[1];
            CHECK(corr_adj > 0.12 && corr_seam > 0.10,
                  "clump correlation broken: adj=%.3f seam=%.3f", corr_adj, corr_seam);
        }

        img_free(&dec);
    }

    CHECK(rms_mid[0] >= 2.0 && rms_mid[0] < rms_mid[1] && rms_mid[1] < rms_mid[2] && rms_mid[2] <= 20.0,
          "grain RMS hierarchy violated: %.2f, %.2f, %.2f", rms_mid[0], rms_mid[1], rms_mid[2]);

    free(in_jpg);
    free(out_jpg);
    img_free(&src);
}

static void test_800t_highlight_halation(struct sfx_workspace *ws) {
    printf("[3/7] Testing ISO 800T 2D Warm Red Highlight Halation across 16-row strip seams...\n");
    const u16 W = 256u, H_IMG = 128u;
    struct test_img src = img_alloc(W, H_IMG, 3u);
    /* Dark night scene (Y=26) with bright lamp centered at (128, 32) — straddling strip seam y=32! */
    for (u32 y = 0; y < H_IMG; y++) {
        for (u32 x = 0; x < W; x++) {
            int dx = (int)x - 128;
            int dy = (int)y - 32;
            int r2 = dx * dx + dy * dy;
            src.y[y * W + x] = (r2 <= 64) ? 250u : 26u; /* Lamp radius = 8 px */
        }
    }

    u8 *in_jpg  = (u8 *)malloc(1024 * 1024);
    u8 *out_jpg = (u8 *)malloc(1024 * 1024);
    u32 in_len = encode_test_jpeg(ws, &src, 1u, 1u, 1u, 0u, 0u, 0, in_jpg, 1024 * 1024);
    u32 out_len = 0u;
    CHECK(sfx_process_jpeg(ws, in_jpg, in_len, NULL, 0u,
                           out_jpg, 1024 * 1024, &out_len,
                           SFX_MODE_GRAIN_800T, 0x80074A10u, NULL, NULL) == SFX_OK,
          "800T halation failed");

    struct test_img dec = decode_verify_jpeg(out_jpg, out_len, 0u);

    /* Annulus [9..14 px] around lamp (both above y<32 in strip 1 and below y>=32 in strip 2!) */
    double cr_halo_up = 0, cr_halo_dn = 0, cb_halo = 0, y_halo = 0;
    u32 n_up = 0, n_dn = 0;
    double cr_far = 0, y_far = 0;
    u32 n_far = 0;

    for (u32 y = 0; y < H_IMG; y++) {
        for (u32 x = 0; x < W; x++) {
            int dx = (int)x - 128, dy = (int)y - 32;
            int r2 = dx * dx + dy * dy;
            if (r2 >= 81 && r2 <= 196) {
                cb_halo += dec.cb[y * W + x];
                y_halo  += dec.y[y * W + x];
                if (y < 32u) { cr_halo_up += dec.cr[y * W + x]; n_up++; }
                else         { cr_halo_dn += dec.cr[y * W + x]; n_dn++; }
            } else if (r2 >= 3600) {
                cr_far += dec.cr[y * W + x];
                y_far  += dec.y[y * W + x];
                n_far++;
            }
        }
    }
    cr_halo_up /= n_up;
    cr_halo_dn /= n_dn;
    cb_halo /= (n_up + n_dn);
    y_halo  /= (n_up + n_dn);
    cr_far  /= n_far;
    y_far   /= n_far;

    printf("      halo Cr(up/dn)=%.2f/%.2f  Cb=%.2f  Y=%.2f  (far Cr=%.2f Y=%.2f)\n",
           cr_halo_up, cr_halo_dn, cb_halo, y_halo, cr_far, y_far);

    CHECK(cr_halo_up >= 133.0 && cr_halo_dn >= 133.0, "warm red halation missing across strip seam!");
    CHECK(cb_halo <= 127.0, "halation amber Cb shift missing: %.2f", cb_halo);
    CHECK(y_halo > y_far + 2.5, "halation luminance bloom missing");
    CHECK(fabs(cr_far - 128.0) < 1.5, "far background tinted by halation: %.2f", cr_far);

    img_free(&dec);
    img_free(&src);
    free(in_jpg);
    free(out_jpg);
}

static void test_anamorphic_desqueeze(struct sfx_workspace *ws) {
    printf("[4/7] Testing Anamorphic 1.33x & 1.6x Stills De-Squeeze geometry & cinema matte...\n");
    const u16 W = 320u, H_IMG = 240u;
    u8 *in_jpg  = (u8 *)malloc(1024 * 1024);
    u8 *out_jpg = (u8 *)malloc(1024 * 1024);

    struct { sfx_mode_t mode; double ratio; int rx, ry; } acases[2] = {
        { SFX_MODE_ANAMORPH_133, 4.0 / 3.0, 42, 56 }, /* 56 / 1.3333 = 42 -> 1:1 circle! */
        { SFX_MODE_ANAMORPH_160, 1.6,       40, 64 }, /* 64 / 1.6000 = 40 -> 1:1 circle! */
    };

    for (int ci = 0; ci < 2; ci++) {
        struct test_img src = img_alloc(W, H_IMG, 3u);
        for (u32 y = 0; y < H_IMG; y++) {
            for (u32 x = 0; x < W; x++) {
                double nx = ((double)x - 160.0) / (double)acases[ci].rx;
                double ny = ((double)y - 120.0) / (double)acases[ci].ry;
                src.y[y * W + x] = (nx * nx + ny * ny <= 1.0) ? 220u : 40u;
            }
        }
        u32 in_len = encode_test_jpeg(ws, &src, 2u, 1u, 2u, 0u, 0u, 0, in_jpg, 1024 * 1024);
        u32 out_len = 0u;
        CHECK(sfx_process_jpeg(ws, in_jpg, in_len, NULL, 0u,
                               out_jpg, 1024 * 1024, &out_len,
                               acases[ci].mode, 0u, NULL, NULL) == SFX_OK,
              "anamorphic mode %d failed", (int)acases[ci].mode);

        struct test_img dec = decode_verify_jpeg(out_jpg, out_len, 0u);
        CHECK(dec.w == W && dec.h == H_IMG, "canvas dimensions altered");

        /* Top & bottom matte bars (y=4 and y=H_IMG-5) must be pure black (Y<=2, Cb/Cr~128) */
        for (u32 x = 16; x < W - 16; x++) {
            CHECK(dec.y[4u * W + x] <= 2u && dec.y[(H_IMG - 5u) * W + x] <= 2u,
                  "matte bar not black");
            CHECK(abs((int)dec.cb[4u * W + x] - 128) <= 2 &&
                  abs((int)dec.cr[4u * W + x] - 128) <= 2, "matte bar chroma not neutral");
        }

        /* Measure de-squeezed bright circle horizontal & vertical diameters through (160, 120) */
        int x_min = W, x_max = 0, y_min = H_IMG, y_max = 0;
        for (int x = 0; x < (int)W; x++) {
            if (dec.y[120u * W + (u32)x] > 130u) {
                if (x < x_min) x_min = x;
                if (x > x_max) x_max = x;
            }
        }
        for (int y = 0; y < (int)H_IMG; y++) {
            if (dec.y[(u32)y * W + 160u] > 130u) {
                if (y < y_min) y_min = y;
                if (y > y_max) y_max = y;
            }
        }
        int diam_x = x_max - x_min + 1;
        int diam_y = y_max - y_min + 1;
        printf("      mode=%d: de-squeezed diam_x=%d  diam_y=%d  (target=%d)\n",
               (int)acases[ci].mode, diam_x, diam_y, acases[ci].rx * 2);
        CHECK(abs(diam_x - diam_y) <= 3,
              "de-squeezed aspect not 1:1 circle: dx=%d dy=%d", diam_x, diam_y);

        img_free(&dec);
        img_free(&src);
    }

    free(in_jpg);
    free(out_jpg);
}

static void test_block_double_exposure_and_lifecycle(struct sfx_workspace *ws) {
    printf("[5/7] Testing Level 37 Block: Menu callbacks, 2-Frame Double Exposure (main+scn+thm) & 0-leak munmap...\n");
    struct sfx_data *d = (struct sfx_data *)calloc(1, 0x1000);
    H.data = (u64)d;
    g_mock_sysmode = 2u;
    g_mock_rec_status = 0u;

    /* Verify menu callbacks: avail, cond, get (lock-free), set, commit across all 7 aliases */
    CHECK(sfx_avail() == 0u, "Stills mode should enable menu");
    g_mock_sysmode = 3u;
    CHECK(sfx_avail() == 1u, "Movie mode should grey out Stills Film FX menu");
    g_mock_sysmode = 2u;
    CHECK(sfx_cond() == 1u && d->label == 1u, "cond/label init failed");

    for (u32 m = 0u; m < SFX_MODE_COUNT; m++) {
        sfx_set(m);
        CHECK(sfx_get() == m, "staged get mismatch");
        CHECK(sfx_commit(SFX_ALIASES[m]) == 1u, "commit alias %u failed", SFX_ALIASES[m]);
        CHECK(sfx_get() == m && d->mode == m, "committed mode mismatch");
    }

    /* QEMU invariant #2 (#195): Movie (3) / Playback (4) commits are refused & never mutate d->mode */
    {
        CHECK(sfx_commit(SFX_ALIASES[1]) == 1u && d->mode == 1u, "pre-guard commit failed");
        u32 sw0 = d->mode_switches;
        for (u32 sm = 3u; sm <= 4u; sm++) {
            g_mock_sysmode = sm;
            for (u32 m = 0u; m < SFX_MODE_COUNT; m++) {
                sfx_set(m);
                CHECK(sfx_commit(SFX_ALIASES[m]) == 0u, "sysmode %u commit alias %u must be refused", sm, SFX_ALIASES[m]);
                CHECK(d->mode == 1u && d->mode_switches == sw0 && sfx_get() == 1u,
                      "sysmode %u commit mutated mode (%u)", sm, d->mode);
            }
        }
        g_mock_sysmode = 2u;
        CHECK(sfx_commit(SFX_ALIASES[0]) == 1u && d->mode == 0u, "post-guard Stills commit failed");
        printf("  mode_guard=OK: 14/14 Movie/Playback commits refused, d->mode untouched\n");
    }

    /* QEMU invariant #1 (#195): label synthesis / menu callbacks never mutate pb_block outside [8..24) */
    {
        struct sfx_hdr snap;
        memcpy(&snap, &H, sizeof(snap));
        d->label = 0u;
        (void)sfx_cond();
        (void)sfx_avail();
        sfx_set(2u);
        (void)sfx_commit(SFX_ALIASES[2]);
        (void)sfx_commit(SFX_ALIASES[0]);
        CHECK(d->label == 1u, "label re-synthesis failed");
        CHECK(memcmp(&snap, &H, 8) == 0 &&
              memcmp((const u8 *)&snap + 24, (const u8 *)&H + 24, sizeof(snap) - 24) == 0,
              "pb_block header mutated outside [8..24) by label/menu path");
        printf("  pb_block_ok invariant: header bytes outside [8..24) unchanged after ensure_labels()\n");
    }

    /* Switch to Double Exp (alias 1527 -> mode 4) */
    CHECK(sfx_commit(1527u) == 1u && d->mode == SFX_MODE_DOUBLE_EXP, "set double exp");

    /* Allocate 3 mock DMM buffers for mainJpg (320x240), screenNail (160x120 + 0xa4), thumJpg (80x64) */
    g_dmm[0].handle = 0x101u; g_dmm[0].cap = 256 * 1024u; g_dmm[0].buf = (u8 *)calloc(1, g_dmm[0].cap);
    g_dmm[1].handle = 0x102u; g_dmm[1].cap = 128 * 1024u; g_dmm[1].buf = (u8 *)calloc(1, g_dmm[1].cap);
    g_dmm[2].handle = 0x103u; g_dmm[2].cap =  64 * 1024u; g_dmm[2].buf = (u8 *)calloc(1, g_dmm[2].cap);

    /* Build Frame 1: bright vertical pillar x in [64..128) (Y=210, Cr=180), dark background Y=16 */
    struct test_img f1_m = img_alloc(320, 240, 3), f1_s = img_alloc(160, 120, 3), f1_t = img_alloc(80, 64, 3);
    for (u32 y = 0; y < 240; y++)
        for (u32 x = 0; x < 320; x++) {
            int on = (x >= 64u && x < 128u);
            f1_m.y[y * 320 + x]  = on ? 210u : 16u;
            f1_m.cr[y * 320 + x] = on ? 180u : 128u;
        }
    for (u32 y = 0; y < 120; y++)
        for (u32 x = 0; x < 160; x++) f1_s.y[y * 160 + x] = (x >= 32u && x < 64u) ? 210u : 16u;
    for (u32 y = 0; y < 64; y++)
        for (u32 x = 0; x < 80; x++)  f1_t.y[y * 80 + x]  = (x >= 16u && x < 32u) ? 210u : 16u;

    u32 f1_mlen = encode_test_jpeg(ws, &f1_m, 2, 1, 2, 0, 0,    1, g_dmm[0].buf, g_dmm[0].cap);
    u32 f1_slen = encode_test_jpeg(ws, &f1_s, 2, 1, 2, 0, 0xa4, 0, g_dmm[1].buf, g_dmm[1].cap);
    u32 f1_tlen = encode_test_jpeg(ws, &f1_t, 2, 2, 2, 0, 0,    0, g_dmm[2].buf, g_dmm[2].cap);

    u8 *f1_copy = (u8 *)malloc(f1_mlen);
    memcpy(f1_copy, g_dmm[0].buf, f1_mlen);

    struct sfx_jpg_info ji;
    memset(&ji, 0, sizeof(ji));
    ji.main_jpg.mem_handle    = 0x101u; ji.main_jpg.valid_size    = f1_mlen; ji.main_jpg.unit_id    = 0x676u;
    ji.screen_nail.mem_handle = 0x102u; ji.screen_nail.valid_size = f1_slen; ji.screen_nail.unit_id = 0x675u;
    ji.thum_jpg.mem_handle    = 0x103u; ji.thum_jpg.valid_size    = f1_tlen; ji.thum_jpg.unit_id    = 0x674u;

    struct sfx_record_still_in rin;
    memset(&rin, 0, sizeof(rin));
    rin.jpg0 = &ji;

    /* SHOT 1: Arm Frame 1! */
    sfx_hook_record_still(&rin, NULL);
    CHECK(d->double_exp_armed == 1u && d->mmap_active == 1u && g_live_mmaps == 1,
          "Shot 1 did not arm cleanly: armed=%u mmap=%u live=%d",
          d->double_exp_armed, d->mmap_active, g_live_mmaps);
    CHECK(ji.main_jpg.valid_size == f1_mlen && memcmp(g_dmm[0].buf, f1_copy, f1_mlen) == 0,
          "Shot 1 mainJpg should save unmodified to SD!");
    free(f1_copy);

    /* SHOT 2: Bright horizontal beam y in [48..112) (Y=200, Cb=185), dark background Y=16 */
    struct test_img f2_m = img_alloc(320, 240, 3), f2_s = img_alloc(160, 120, 3), f2_t = img_alloc(80, 64, 3);
    for (u32 y = 0; y < 240; y++)
        for (u32 x = 0; x < 320; x++) {
            int on = (y >= 48u && y < 112u);
            f2_m.y[y * 320 + x]  = on ? 200u : 16u;
            f2_m.cb[y * 320 + x] = on ? 185u : 128u;
        }
    for (u32 y = 0; y < 120; y++)
        for (u32 x = 0; x < 160; x++) f2_s.y[y * 160 + x] = (y >= 24u && y < 56u) ? 200u : 16u;
    for (u32 y = 0; y < 64; y++)
        for (u32 x = 0; x < 80; x++)  f2_t.y[y * 80 + x]  = (y >= 12u && y < 28u) ? 200u : 16u;

    ji.main_jpg.valid_size    = encode_test_jpeg(ws, &f2_m, 2, 1, 2, 0, 0,    1, g_dmm[0].buf, g_dmm[0].cap);
    ji.screen_nail.valid_size = encode_test_jpeg(ws, &f2_s, 2, 1, 2, 0, 0xa4, 0, g_dmm[1].buf, g_dmm[1].cap);
    ji.thum_jpg.valid_size    = encode_test_jpeg(ws, &f2_t, 2, 2, 2, 0, 0,    0, g_dmm[2].buf, g_dmm[2].cap);

    sfx_hook_record_still(&rin, NULL);
    CHECK(d->last_err == SFX_OK && d->shots_processed == 1u, "Shot 2 blend failed: err=%u", d->last_err);
    CHECK(d->double_exp_armed == 0u && d->mmap_active == 0u && d->dexp_buf_bytes == 0u && g_live_mmaps == 0,
          "Shot 2 leaked RAM: armed=%u mmap=%u live=%d", d->double_exp_armed, d->mmap_active, g_live_mmaps);

    struct test_img b_m = decode_verify_jpeg(g_dmm[0].buf, ji.main_jpg.valid_size, 0u);
    struct test_img b_s = decode_verify_jpeg(g_dmm[1].buf, ji.screen_nail.valid_size, 0xa4u);
    struct test_img b_t = decode_verify_jpeg(g_dmm[2].buf, ji.thum_jpg.valid_size, 0u);

    u8 y_dark = b_m.y[200u * 320u + 240u]; /* Neither bar */
    u8 y_f1   = b_m.y[200u * 320u +  96u]; /* Frame 1 pillar only */
    u8 y_f2   = b_m.y[ 80u * 320u + 240u]; /* Frame 2 beam only */
    u8 y_both = b_m.y[ 80u * 320u +  96u]; /* Overlap intersection */
    printf("      Double Exp Y: dark=%u  f1_only=%u  f2_only=%u  overlap=%u\n",
           y_dark, y_f1, y_f2, y_both);
    CHECK(y_dark < 30u && y_f1 > 125u && y_f2 > 120u && y_both > y_f1 + 15u && y_both < 252u,
          "Double Exposure photographic curve invalid");
    /* Verify screenNail & thumJpg were ALSO blended! */
    CHECK(b_s.y[100u * 160u + 48u] > 120u && b_s.y[40u * 160u + 120u] > 115u,
          "screenNail not blended!");
    CHECK(b_t.y[50u * 80u + 24u] > 115u && b_t.y[20u * 80u + 60u] > 110u,
          "thumJpg not blended!");

    /* Test resolution change between Shot 1 (320x240) and Shot 2 (160x120) + Off disarm */
    ji.main_jpg.valid_size = encode_test_jpeg(ws, &f2_m, 2, 1, 2, 0, 0, 0, g_dmm[0].buf, g_dmm[0].cap);
    sfx_hook_record_still(&rin, NULL); /* Arm 320x240 */
    CHECK(d->double_exp_armed == 1u && g_live_mmaps == 1, "re-arm failed");

    ji.main_jpg.valid_size = encode_test_jpeg(ws, &f2_s, 2, 1, 2, 0, 0, 0, g_dmm[0].buf, g_dmm[0].cap);
    ji.screen_nail.mem_handle = 0u;
    ji.thum_jpg.mem_handle = 0u;
    sfx_hook_record_still(&rin, NULL); /* Mismatched 160x120 -> re-arms 160x120 cleanly */
    CHECK(d->last_err == SFX_ERR_DEXP_MISMATCH && d->double_exp_armed == 1u && g_live_mmaps == 1,
          "dim mismatch recovery failed: err=%u armed=%u live=%d",
          d->last_err, d->double_exp_armed, g_live_mmaps);

    /* Switching menu mode to Off (1034) must immediately munmap armed Frame 1! */
    CHECK(sfx_commit(1034u) == 1u, "commit Off failed");
    CHECK(d->double_exp_armed == 0u && d->mmap_active == 0u && g_live_mmaps == 0,
          "commit Off leaked armed Double Exposure buffer!");

    img_free(&b_m); img_free(&b_s); img_free(&b_t);
    img_free(&f1_m); img_free(&f1_s); img_free(&f1_t);
    img_free(&f2_m); img_free(&f2_s); img_free(&f2_t);
    for (int i = 0; i < 3; i++) { free(g_dmm[i].buf); g_dmm[i].buf = NULL; g_dmm[i].handle = 0u; }
    free(d);
}

static void test_hook_safety_bounds_and_passthrough(struct sfx_workspace *ws) {
    printf("[6/7] Testing Off zero-overhead, Movie/REC bypass, dual-slot dedup, tight cap & corrupt pass-through...\n");
    struct sfx_data *d = (struct sfx_data *)calloc(1, 0x1000);
    H.data = (u64)d;
    g_mock_sysmode = 2u;
    g_mock_rec_status = 0u;

    struct test_img src = img_alloc(192, 128, 3);
    for (u32 i = 0; i < 192u * 128u; i++) src.y[i] = (u8)(40u + (i % 160u));

    g_dmm[0].handle = 0x201u; g_dmm[0].cap = 256 * 1024u; g_dmm[0].buf = (u8 *)calloc(1, g_dmm[0].cap);
    u32 orig_len = encode_test_jpeg(ws, &src, 2, 1, 3, 0, 0, 1, g_dmm[0].buf, g_dmm[0].cap);
    u8 *orig_copy = (u8 *)malloc(orig_len);
    memcpy(orig_copy, g_dmm[0].buf, orig_len);

    struct sfx_jpg_info j0, j1;
    memset(&j0, 0, sizeof(j0));
    j0.main_jpg.mem_handle = 0x201u;
    j0.main_jpg.valid_size = orig_len;
    j1 = j0; /* Shared handle dual-slot */

    struct sfx_record_still_in rin;
    memset(&rin, 0, sizeof(rin));
    rin.jpg0 = &j0;
    rin.jpg1 = &j1;

    /* 1. Mode Off: 0 mmaps, bit-exact */
    int mmaps_before = g_total_mmaps;
    sfx_commit(1034u);
    sfx_hook_record_still(&rin, NULL);
    CHECK(g_total_mmaps == mmaps_before && memcmp(g_dmm[0].buf, orig_copy, orig_len) == 0,
          "Mode Off allocated or touched buffer!");

    /* 2. Movie mode (sysmode=3) & REC active (rec_status=2): strict non-interference! */
    sfx_commit(1525u); /* 35mm Classic */
    g_mock_sysmode = 3u;
    sfx_hook_record_still(&rin, NULL);
    CHECK(g_total_mmaps == mmaps_before && memcmp(g_dmm[0].buf, orig_copy, orig_len) == 0,
          "Movie mode touched Stills buffer!");

    g_mock_sysmode = 2u;
    g_mock_rec_status = 2u;
    sfx_hook_record_still(&rin, NULL);
    CHECK(g_total_mmaps == mmaps_before && memcmp(g_dmm[0].buf, orig_copy, orig_len) == 0,
          "Active REC touched buffer!");
    g_mock_rec_status = 0u;

    /* 3. Dual-slot shared handle deduplication */
    sfx_hook_record_still(&rin, NULL);
    CHECK(d->shots_processed == 1u && j1.main_jpg.valid_size == j0.main_jpg.valid_size,
          "Dual-slot shared handle validSize not synced");

    /* 4. Tight capacity fallback (cap == orig_len + 16 with heavy 800T grain -> Q_SCALES retry!) */
    memcpy(g_dmm[0].buf, orig_copy, orig_len);
    g_dmm[0].cap = orig_len + 16u;
    j0.main_jpg.valid_size = orig_len;
    rin.jpg1 = NULL;
    sfx_commit(1526u); /* 800T */
    sfx_hook_record_still(&rin, NULL);
    CHECK(j0.main_jpg.valid_size <= g_dmm[0].cap && g_live_mmaps == 0, "tight cap overflowed!");
    /* Output must still be a valid Baseline JPEG (either re-quantized or safely untouched) */
    struct test_img dec_tight = decode_verify_jpeg(g_dmm[0].buf, j0.main_jpg.valid_size, 0u);
    img_free(&dec_tight);

    /* 5. Unsupported Progressive JPEG (SOF2 0xFFC2) -> 100% untouched safe pass-through! */
    g_dmm[0].cap = 256 * 1024u;
    memcpy(g_dmm[0].buf, orig_copy, orig_len);
    /* Flip SOF0 (0xFFC0) in buffer to SOF2 (0xFFC2) */
    for (u32 i = 2; i + 1 < orig_len; i++) {
        if (g_dmm[0].buf[i] == 0xFFu && g_dmm[0].buf[i + 1u] == 0xC0u) {
            g_dmm[0].buf[i + 1u] = 0xC2u;
            break;
        }
    }
    u8 *sof2_copy = (u8 *)malloc(orig_len);
    memcpy(sof2_copy, g_dmm[0].buf, orig_len);
    j0.main_jpg.valid_size = orig_len;

    sfx_hook_record_still(&rin, NULL);
    CHECK(d->last_err == SFX_ERR_UNSUP_SOF, "expected SFX_ERR_UNSUP_SOF, got %u", d->last_err);
    CHECK(j0.main_jpg.valid_size == orig_len && memcmp(g_dmm[0].buf, sof2_copy, orig_len) == 0,
          "Unsupported SOF2 buffer was modified!");
    CHECK(g_live_mmaps == 0 && g_live_mmap_bytes == 0ULL, "leaked mmap on error path!");

    free(sof2_copy);
    free(orig_copy);
    free(g_dmm[0].buf); g_dmm[0].buf = NULL; g_dmm[0].handle = 0u;
    img_free(&src);
    free(d);
}

/* Convert a standard FFD8 JPEG (without APPn) into Sony BIONZ XR headerless-SOI (`FF DB ...`)
 * and optionally inject 0xFF fill bytes before every RST0..RST7 marker! */
static u32 make_bionz_headerless_jpeg(const u8 *std_jpg, u32 std_len, u32 prefix_len,
                                      int inject_ff_fill_on_rst, u8 *dst, u32 dst_cap) {
    CHECK(std_len > prefix_len + 4u, "short std_jpg");
    CHECK(std_jpg[prefix_len] == 0xFFu && std_jpg[prefix_len + 1u] == 0xD8u &&
          std_jpg[prefix_len + 2u] == 0xFFu && std_jpg[prefix_len + 3u] == 0xDBu,
          "expected FFD8FFDB at prefix_len");
    u32 out = 0u;
    if (prefix_len > 0u) {
        memcpy(dst, std_jpg, prefix_len);
        out += prefix_len;
    }
    /* Locate SOS end so we only inject fill 0xFF inside entropy scan */
    u32 pos = prefix_len + 2u;
    u32 scan_start = std_len;
    while (pos + 4u <= std_len && std_jpg[pos] == 0xFFu) {
        u8 mk = std_jpg[pos + 1u];
        u32 sl = ((u32)std_jpg[pos + 2u] << 8) | std_jpg[pos + 3u];
        pos += 2u + sl;
        if (mk == 0xDAu) { scan_start = pos; break; }
    }
    /* Copy header from FFDB (skipping FFD8!) up to scan_start */
    u32 hdr_len = scan_start - (prefix_len + 2u);
    CHECK(out + hdr_len < dst_cap, "dst_cap hdr");
    memcpy(dst + out, std_jpg + prefix_len + 2u, hdr_len);
    out += hdr_len;

    for (u32 i = scan_start; i < std_len; i++) {
        if (inject_ff_fill_on_rst && i + 1u < std_len &&
            std_jpg[i] == 0xFFu && std_jpg[i + 1u] >= 0xD0u && std_jpg[i + 1u] <= 0xD7u) {
            CHECK(out + 4u < dst_cap, "dst_cap rst fill");
            dst[out++] = 0xFFu;
            dst[out++] = 0xFFu; /* Extra ISO 10918-1 fill 0xFF bytes before RSTm! */
        }
        CHECK(out + 1u <= dst_cap, "dst_cap body");
        dst[out++] = std_jpg[i];
    }
    return out;
}

static u64 elf64_va_to_off(const u8 *elf, size_t elf_len, u64 va) {
    CHECK(elf_len > 0x40 && memcmp(elf, "\x7f""ELF\x02\x01", 6) == 0, "not ELF64 LE");
    u64 e_phoff = 0;
    u16 e_phent = 0, e_phnum = 0;
    memcpy(&e_phoff, elf + 0x20, 8);
    memcpy(&e_phent, elf + 0x36, 2);
    memcpy(&e_phnum, elf + 0x38, 2);
    for (u16 i = 0; i < e_phnum; i++) {
        const u8 *ph = elf + e_phoff + (size_t)i * e_phent;
        u32 p_type = 0;
        u64 p_offset = 0, p_vaddr = 0, p_filesz = 0;
        memcpy(&p_type, ph + 0x00, 4);
        memcpy(&p_offset, ph + 0x08, 8);
        memcpy(&p_vaddr, ph + 0x10, 8);
        memcpy(&p_filesz, ph + 0x20, 8);
        if (p_type == 1u && va >= p_vaddr && va < p_vaddr + p_filesz) {
            return p_offset + (va - p_vaddr);
        }
    }
    CHECK(0, "VA 0x%llx not found in ELF", (unsigned long long)va);
    return 0;
}

static void test_sony_bionz_xr_headerless_multi_mb_and_mpf(struct sfx_workspace *ws,
                                                           const char *libmpr_path) {
    printf("[7/7] Testing Real Sony BIONZ XR Headerless-SOI (FFDB) Multi-MB 4:2:2 + APP1/APP2 MPF + DRI/RSTm + >24MB DEXP...\n");

    /* Simulated libjpeg::add_if (0x26e898) scatter-gather SD prefix: [FFD8][APP1 EXIF][APP2 MPF] */
    static const u8 sg_hdr[] = {
        0xFF, 0xD8,
        0xFF, 0xE1, 0x00, 0x12, 'E','x','i','f', 0,0, 'I','I', 0x2A,0x00, 0x08,0,0,0, 'S','N',
        0xFF, 0xE2, 0x00, 0x10, 'M','P','F', 0, 'I','I', 0x2A,0x00, 0x08,0,0,0, 0x01,0xB0
    };

    /* 7A. Real Sony Ver. 2.01 libmpr.so embedded hardware JPEG templates (0x314618 & 0x317a88) */
    if (libmpr_path && libmpr_path[0]) {
        FILE *fp = fopen(libmpr_path, "rb");
        CHECK(fp != NULL, "failed to open libmpr.so: %s", libmpr_path);
        fseek(fp, 0, SEEK_END);
        long fsz = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        CHECK(fsz > 0x320000L, "unexpected libmpr.so size %ld", fsz);
        u8 *mpr = (u8 *)malloc((size_t)fsz);
        CHECK(mpr && fread(mpr, 1, (size_t)fsz, fp) == (size_t)fsz, "fread libmpr.so");
        fclose(fp);

        u64 main_off = elf64_va_to_off(mpr, (size_t)fsz, 0x314618ULL);
        u64 thum_off = elf64_va_to_off(mpr, (size_t)fsz, 0x317a88ULL);
        const u32 main_sz = 0x3468u; /* 13,416 B headerless FFDB 4:2:2 320x240 */
        const u32 thum_sz = 0x0a5du; /*  2,653 B standard FFD8 4:2:2 160x120 */
        const u8 *sony_main = mpr + main_off;
        const u8 *sony_thum = mpr + thum_off;

        CHECK(sony_main[0] == 0xFFu && sony_main[1] == 0xDBu, "expected Sony main_jpg FFDB at +0");
        CHECK(sony_thum[0] == 0xFFu && sony_thum[1] == 0xD8u, "expected Sony thum_jpg FFD8 at +0");

        u16 exp_mw = 0, exp_mh = 0, exp_tw = 0, exp_th = 0;
        u32 exp_msoi = 99u, exp_tsoi = 99u;
        CHECK(sfx_jpeg_probe(sony_main, main_sz, &exp_mw, &exp_mh, &exp_msoi) == SFX_OK && exp_msoi == 0u,
              "probe real Sony headerless main_jpg");
        CHECK(sfx_jpeg_probe(sony_thum, thum_sz, &exp_tw, &exp_th, &exp_tsoi) == SFX_OK && exp_tsoi == 0u,
              "probe real Sony FFD8 thum_jpg");

        struct sfx_data *d = (struct sfx_data *)calloc(1, 0x1000);
        H.data = (u64)d;
        g_mock_sysmode = 2u;
        g_mock_rec_status = 0u;

        g_dmm[0].handle = 0x701u; g_dmm[0].cap = 256 * 1024u; g_dmm[0].buf = (u8 *)calloc(1, g_dmm[0].cap);
        g_dmm[1].handle = 0x702u; g_dmm[1].cap = 256 * 1024u; g_dmm[1].buf = (u8 *)calloc(1, g_dmm[1].cap);
        g_dmm[2].handle = 0x703u; g_dmm[2].cap =  64 * 1024u; g_dmm[2].buf = (u8 *)calloc(1, g_dmm[2].cap);
        u8 *sd_file = (u8 *)malloc(256 * 1024u);

        u8 scn_pfx[SFX_SCN_PREFIX_LEN];
        for (u32 i = 0; i < SFX_SCN_PREFIX_LEN; i++) scn_pfx[i] = (u8)(0xA0u ^ (i * 7u));

        const u32 active_aliases[6] = { 1035u, 1525u, 1526u, 1527u, 1528u, 1529u };
        for (int ai = 0; ai < 6; ai++) {
            CHECK(sfx_commit(active_aliases[ai]) == 1u, "commit alias %u", active_aliases[ai]);
            int shots = (active_aliases[ai] == 1527u) ? 2 : 1;
            for (int sh = 0; sh < shots; sh++) {
                memcpy(g_dmm[0].buf, sony_main, main_sz);
                memcpy(g_dmm[1].buf, scn_pfx, SFX_SCN_PREFIX_LEN);
                memcpy(g_dmm[1].buf + SFX_SCN_PREFIX_LEN, sony_main, main_sz);
                memcpy(g_dmm[2].buf, sony_thum, thum_sz);

                struct sfx_jpg_info ji;
                memset(&ji, 0, sizeof(ji));
                ji.main_jpg.mem_handle    = 0x701u; ji.main_jpg.valid_size    = main_sz;
                ji.screen_nail.mem_handle = 0x702u; ji.screen_nail.valid_size = SFX_SCN_PREFIX_LEN + main_sz;
                ji.thum_jpg.mem_handle    = 0x703u; ji.thum_jpg.valid_size    = thum_sz;
                struct sfx_record_still_in rin;
                memset(&rin, 0, sizeof(rin));
                rin.jpg0 = &ji;

                u32 prev_proc = d->shots_processed;
                sfx_hook_record_still(&rin, NULL);
                CHECK(d->last_err == SFX_OK, "real Sony template alias %u shot %d err=%u",
                      active_aliases[ai], sh, d->last_err);

                if (active_aliases[ai] == 1527u && sh == 0) {
                    CHECK(d->double_exp_armed == 1u, "Sony template Shot 1 failed to arm!");
                    continue;
                }
                CHECK(d->shots_processed == prev_proc + 1u, "Sony template shot not processed!");

                /* CRITICAL: main_jpg MUST stay headerless FFDB (no FFD8!) for scatter-gather DMA! */
                CHECK(g_dmm[0].buf[0] == 0xFFu && g_dmm[0].buf[1] == 0xDBu,
                      "main_jpg emitted FFD8 instead of headerless FFDB: %02X %02X!",
                      g_dmm[0].buf[0], g_dmm[0].buf[1]);
                /* screen_nail MUST preserve 0xa4 prefix AND stay headerless FFDB at +0xa4! */
                CHECK(memcmp(g_dmm[1].buf, scn_pfx, SFX_SCN_PREFIX_LEN) == 0, "scn prefix altered");
                CHECK(g_dmm[1].buf[SFX_SCN_PREFIX_LEN] == 0xFFu &&
                      g_dmm[1].buf[SFX_SCN_PREFIX_LEN + 1u] == 0xDBu,
                      "screen_nail+0xa4 emitted FFD8 instead of headerless FFDB!");
                /* thum_jpg MUST keep its FFD8 SOI at +0! */
                CHECK(g_dmm[2].buf[0] == 0xFFu && g_dmm[2].buf[1] == 0xD8u,
                      "thum_jpg lost FFD8 SOI!");

                /* Simulate libjpeg::add_if scatter-gather SD write: [FFD8+APP1+APP2] + main_jpg */
                memcpy(sd_file, sg_hdr, sizeof(sg_hdr));
                memcpy(sd_file + sizeof(sg_hdr), g_dmm[0].buf, ji.main_jpg.valid_size);
                struct test_img sd_dec = decode_verify_jpeg(sd_file,
                                                            (u32)sizeof(sg_hdr) + ji.main_jpg.valid_size, 0u);
                CHECK(sd_dec.w == exp_mw && sd_dec.h == exp_mh,
                      "Sony main_jpg dims got %ux%u want %ux%u", sd_dec.w, sd_dec.h, exp_mw, exp_mh);
                img_free(&sd_dec);

                struct test_img th_dec = decode_verify_jpeg(g_dmm[2].buf, ji.thum_jpg.valid_size, 0u);
                CHECK(th_dec.w == exp_tw && th_dec.h == exp_th,
                      "Sony thum_jpg dims got %ux%u want %ux%u", th_dec.w, th_dec.h, exp_tw, exp_th);
                img_free(&th_dec);
            }
        }
        printf("      libmpr.so Ver. 2.01 real templates (0x314618 %ux%u FFDB + 0xa4 scn + 0x317a88 %ux%u FFD8): 6/6 FX modes PASS!\n",
               exp_mw, exp_mh, exp_tw, exp_th);

        free(sd_file);
        for (int i = 0; i < 3; i++) { free(g_dmm[i].buf); g_dmm[i].buf = NULL; g_dmm[i].handle = 0u; }
        free(d);
        free(mpr);
    }

    /* 7B. Multi-MB (>2.0 MB) Sony-style headerless-SOI 4:2:2 JPEG with DRI/RST0..RST7 + 0xFF fill bytes */
    {
        const u16 W = 1536u, H_IMG = 1024u;
        struct test_img big = img_alloc(W, H_IMG, 3u);
        u32 rng = 0x534F4E59u;
        for (u32 y = 0; y < H_IMG; y++) {
            for (u32 x = 0; x < W; x++) {
                rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
                big.y[y * W + x]  = (u8)(((x * 180u) / W + (y * 50u) / H_IMG + (rng & 31u)) & 0xFFu);
                big.cb[y * W + x] = (u8)(112u + ((rng >> 8) & 31u));
                big.cr[y * W + x] = (u8)(112u + ((rng >> 16) & 31u));
            }
        }
        const u32 CAP = 6u * 1024u * 1024u;
        u8 *std_buf = (u8 *)malloc(CAP);
        u8 *hdrless = (u8 *)malloc(CAP);
        u8 *out_buf = (u8 *)malloc(CAP);
        u8 *sd_buf  = (u8 *)malloc(CAP);
        CHECK(std_buf && hdrless && out_buf && sd_buf, "oom multi-MB");

        u32 std_len = encode_test_jpeg(ws, &big, 2u, 1u, 1u /* q=1 -> >2 MB! */,
                                       16u /* DRI=16 -> ~384 RST0..RST7 markers! */,
                                       0u, 0, std_buf, CAP);
        u32 hl_len = make_bionz_headerless_jpeg(std_buf, std_len, 0u, 1 /* inject 0xFF fill before RSTm! */,
                                                hdrless, CAP);
        CHECK(hl_len > 1500u * 1024u, "expected multi-MB JPEG, got %u B", hl_len);
        CHECK(hdrless[0] == 0xFFu && hdrless[1] == 0xDBu, "headerless start");

        u32 out_len = 0u;
        u16 ow = 0, oh = 0;
        CHECK(sfx_process_jpeg(ws, hdrless, hl_len, NULL, 0u, out_buf, CAP, &out_len,
                               SFX_MODE_GRAIN_CLASSIC, 0x201A7C22u, &ow, &oh) == SFX_OK,
              "multi-MB headerless 4:2:2 DRI+RST failed");
        CHECK(ow == W && oh == H_IMG, "multi-MB dims");
        CHECK(out_buf[0] == 0xFFu && out_buf[1] == 0xDBu, "multi-MB output must stay headerless FFDB");

        memcpy(sd_buf, sg_hdr, sizeof(sg_hdr));
        memcpy(sd_buf + sizeof(sg_hdr), out_buf, out_len);
        struct test_img dec = decode_verify_jpeg(sd_buf, (u32)sizeof(sg_hdr) + out_len, 0u);
        CHECK(dec.w == W && dec.h == H_IMG, "multi-MB SD decode dims");
        printf("      Multi-MB headerless 4:2:2 + DRI/RST0..7 + 0xFF fill: in=%.2f MB -> out=%.2f MB PASS!\n",
               (double)hl_len / (1024.0 * 1024.0), (double)out_len / (1024.0 * 1024.0));

        img_free(&dec);
        img_free(&big);
        free(sd_buf); free(out_buf); free(hdrless); free(std_buf);
    }

    /* 7C. >8 (12) APPn/COM metadata segments preserved verbatim + >64 MB DMM ring-buffer & >24 MB DEXP bundle */
    {
        struct test_img sm = img_alloc(64, 64, 3);
        for (u32 i = 0; i < 64u * 64u; i++) sm.y[i] = (u8)(60u + (i & 63u));
        u8 *base_jpg = (u8 *)malloc(128 * 1024u);
        u8 *meta_jpg = (u8 *)malloc(128 * 1024u);
        u8 *out_jpg  = (u8 *)malloc(128 * 1024u);
        u32 blen = encode_test_jpeg(ws, &sm, 2u, 1u, 2u, 0u, 0u, 0, base_jpg, 128 * 1024u);

        u32 mp = 0u;
        meta_jpg[mp++] = 0xFFu; meta_jpg[mp++] = 0xD8u;
        u8 expect_meta[12 * 12];
        for (u32 k = 0; k < 12u; k++) {
            u8 seg[12] = { 0xFFu, (u8)(0xE1u + (k % 14u)), 0x00u, 0x0Au,
                           'M', 'E', 'T', 'A', (u8)('A' + k), (u8)(k * 17u), 0x55u, 0xAAu };
            memcpy(expect_meta + k * 12u, seg, 12u);
            memcpy(meta_jpg + mp, seg, 12u);
            mp += 12u;
        }
        memcpy(meta_jpg + mp, base_jpg + 2u, blen - 2u);
        mp += blen - 2u;

        u32 olen = 0u;
        CHECK(sfx_process_jpeg(ws, meta_jpg, mp, NULL, 0u, out_jpg, 128 * 1024u, &olen,
                               SFX_MODE_GRAIN_FINE, 0x7777u, NULL, NULL) == SFX_OK,
              "12-APPn JPEG failed");
        CHECK(memcmp(out_jpg + 2u, expect_meta, sizeof(expect_meta)) == 0,
              "12 APPn metadata segments were not all preserved verbatim!");

        /* Verify >64 MB DMM ring-buffer sub-allocation (100 MB unit_cap, data_offset=68 MB)
         * AND >24 MB (26 MB) 33 MP Extra Fine Double Exposure Frame 1 arm + Shot 2 blend! */
        struct sfx_data *d = (struct sfx_data *)calloc(1, 0x1000);
        H.data = (u64)d;
        g_mock_sysmode = 2u;
        g_mock_rec_status = 0u;

        const u32 RING_CAP   = 100u * 1024u * 1024u; /* 100 MB (> old 64 MB limit!) */
        const u32 RING_OFF   =  68u * 1024u * 1024u; /* Sub-allocated at +68 MB */
        const u32 EXTRA_PAD  =  26u * 1024u * 1024u; /* 26 MB valid_size (> old 24 MB DEXP cap!) */
        g_dmm[0].handle = 0x801u;
        g_dmm[0].cap    = RING_CAP;
        g_dmm[0].buf    = (u8 *)calloc(1, RING_CAP);
        CHECK(g_dmm[0].buf != NULL, "oom 100MB ring");

        u8 *hl_sm = (u8 *)malloc(64 * 1024u);
        u32 hl_sm_len = make_bionz_headerless_jpeg(base_jpg, blen, 0u, 0, hl_sm, 64 * 1024u);
        memcpy(g_dmm[0].buf + RING_OFF, hl_sm, hl_sm_len);

        struct sfx_jpg_info ji;
        memset(&ji, 0, sizeof(ji));
        ji.main_jpg.mem_handle  = 0x801u;
        ji.main_jpg.data_offset = RING_OFF;
        ji.main_jpg.valid_size  = EXTRA_PAD; /* Trailing BIONZ DMA padding after FF D9! */
        struct sfx_record_still_in rin;
        memset(&rin, 0, sizeof(rin));
        rin.jpg0 = &ji;

        CHECK(sfx_commit(1527u) == 1u, "commit Double Exp");
        sfx_hook_record_still(&rin, NULL); /* Shot 1: arm 26 MB Frame 1 from +68 MB in 100 MB DMM unit! */
        CHECK(d->last_err == SFX_OK && d->double_exp_armed == 1u && d->dexp_main_len == EXTRA_PAD,
              "26 MB Double Exp Shot 1 in 100 MB DMM ring failed: err=%u armed=%u",
              d->last_err, d->double_exp_armed);

        ji.main_jpg.valid_size = hl_sm_len;
        sfx_hook_record_still(&rin, NULL); /* Shot 2: blend & disarm! */
        CHECK(d->last_err == SFX_OK && d->shots_processed == 1u && d->double_exp_armed == 0u && g_live_mmaps == 0,
              "26 MB Double Exp Shot 2 blend failed: err=%u armed=%u live=%d",
              d->last_err, d->double_exp_armed, g_live_mmaps);
        CHECK(g_dmm[0].buf[RING_OFF] == 0xFFu && g_dmm[0].buf[RING_OFF + 1u] == 0xDBu,
              "ring-buffer output headerless FFDB");
        printf("      12-APPn preservation + 100 MB DMM ring (+68 MB off) + 26 MB Double Exposure arm/blend: PASS!\n");

        free(hl_sm);
        free(g_dmm[0].buf); g_dmm[0].buf = NULL; g_dmm[0].handle = 0u;
        free(d);
        free(out_jpg); free(meta_jpg); free(base_jpg);
        img_free(&sm);
    }
}

static void test_quadcore_bitexact_and_fault_injection(struct sfx_workspace *ws) {
    printf("[8/8] Testing Quad-Core MT bit-exactness (6/6 modes), pthread_create/mmap fallbacks & abort safety...\n");
    const u16 W = 384u, H_IMG = 288u; /* 18 strips, 720 MCUs (4:2:2) -> triggers can_mt == 1! */
    struct test_img im1 = img_alloc(W, H_IMG, 3u);
    struct test_img im2 = img_alloc(W, H_IMG, 3u);
    u32 rng = 0x1337C0DEu;
    for (u32 y = 0; y < H_IMG; y++) {
        for (u32 x = 0; x < W; x++) {
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            /* Include bright highlight hotspots for 800T halation + rich textures */
            int lamp = (((int)x - 192) * ((int)x - 192) + ((int)y - 128) * ((int)y - 128)) <= 100;
            im1.y[y * W + x]  = lamp ? 252u : (u8)(24u + ((x * 160u) / W) + (rng & 31u));
            im1.cb[y * W + x] = (u8)(104u + ((rng >> 8) & 47u));
            im1.cr[y * W + x] = (u8)(104u + ((rng >> 16) & 47u));
            im2.y[y * W + x]  = (u8)(30u + ((y * 170u) / H_IMG) + ((rng >> 4) & 31u));
            im2.cb[y * W + x] = (u8)(152u - ((x * 48u) / W));
            im2.cr[y * W + x] = (u8)(100u + ((y * 56u) / H_IMG));
        }
    }

    const u32 CAP = 2u * 1024u * 1024u;
    u8 *jpg1   = (u8 *)malloc(CAP);
    u8 *jpg2   = (u8 *)malloc(CAP);
    u8 *jpg1_d = (u8 *)malloc(CAP);
    u8 *out_1c = (u8 *)malloc(CAP);
    u8 *out_4c = (u8 *)malloc(CAP);
    CHECK(jpg1 && jpg2 && jpg1_d && out_1c && out_4c, "oom mt test");

    u32 len1   = encode_test_jpeg(ws, &im1, 2u, 1u, 2u, 0u,  0u, 1, jpg1,   CAP);
    u32 len2   = encode_test_jpeg(ws, &im2, 2u, 1u, 2u, 0u,  0u, 1, jpg2,   CAP);
    u32 len1_d = encode_test_jpeg(ws, &im1, 2u, 1u, 2u, 17u, 0u, 0, jpg1_d, CAP);

    const sfx_mode_t modes[8] = {
        SFX_MODE_GRAIN_FINE, SFX_MODE_GRAIN_CLASSIC, SFX_MODE_GRAIN_800T,
        SFX_MODE_DOUBLE_EXP, SFX_MODE_ANAMORPH_133,  SFX_MODE_ANAMORPH_160,
        SFX_MODE_LIVE_COMP,  SFX_MODE_GALLERY_FRAME,
    };

    /* 8A. Verify 1-core vs 4-core BIT-EXACT across ALL 8 modes (no-DRI & DRI=17!) */
    for (int mi = 0; mi < 8; mi++) {
        u32 o1 = 0u, o4 = 0u;
        int is_dual = (modes[mi] == SFX_MODE_DOUBLE_EXP || modes[mi] == SFX_MODE_LIVE_COMP);
        const u8 *f1p = is_dual ? jpg2 : NULL;
        u32 f1l       = is_dual ? len2 : 0u;

        /* 1-Core baseline */
        memset(&ws->mt, 0, sizeof(ws->mt));
        CHECK(sfx_process_jpeg(ws, jpg1, len1, f1p, f1l, out_1c, CAP, &o1,
                               modes[mi], 0xABCD0000u + (u32)mi, NULL, NULL) == SFX_OK,
              "1c mode %d failed", (int)modes[mi]);

        /* 4-Core parallel */
        g_mt_enabled = 1; g_mt_fail_after = -1; g_mt_fail_alloc = 0;
        sfx_host_setup_mt(ws, NULL);
        s32 sp_before = g_mt_total_spawns;
        CHECK(sfx_process_jpeg(ws, jpg1, len1, f1p, f1l, out_4c, CAP, &o4,
                               modes[mi], 0xABCD0000u + (u32)mi, NULL, NULL) == SFX_OK,
              "4c mode %d failed", (int)modes[mi]);
        CHECK(g_mt_total_spawns == sp_before + 2, "mode %d did not spawn 2 workers!", (int)modes[mi]);
        CHECK(g_mt_live_threads == 0, "mode %d leaked worker thread!", (int)modes[mi]);
        CHECK(o1 == o4 && memcmp(out_1c, out_4c, o1) == 0,
              "mode %d 4c != 1c bit-exact mismatch! (len %u vs %u)", (int)modes[mi], o1, o4);

        /* Also verify DRI=17 bitstream on single-frame modes (Fine/Classic/800T/Anam/GalleryFrame) */
        if (!is_dual) {
            memset(&ws->mt, 0, sizeof(ws->mt));
            CHECK(sfx_process_jpeg(ws, jpg1_d, len1_d, NULL, 0u, out_1c, CAP, &o1,
                                   modes[mi], 0x55550000u + (u32)mi, NULL, NULL) == SFX_OK,
                  "1c DRI mode %d failed", (int)modes[mi]);
            sfx_host_setup_mt(ws, NULL);
            CHECK(sfx_process_jpeg(ws, jpg1_d, len1_d, NULL, 0u, out_4c, CAP, &o4,
                                   modes[mi], 0x55550000u + (u32)mi, NULL, NULL) == SFX_OK,
                  "4c DRI mode %d failed", (int)modes[mi]);
            CHECK(o1 == o4 && memcmp(out_1c, out_4c, o1) == 0,
                  "DRI mode %d 4c != 1c mismatch!", (int)modes[mi]);
        }
    }

    /* 8B. Simulated pthread_create failure (0-of-3 AND 1-of-3) + ring mmap failure fallback! */
    {
        u32 o_ref = 0u, o_test = 0u;
        memset(&ws->mt, 0, sizeof(ws->mt));
        CHECK(sfx_process_jpeg(ws, jpg1, len1, jpg2, len2, out_1c, CAP, &o_ref,
                               SFX_MODE_DOUBLE_EXP, 0x9999u, NULL, NULL) == SFX_OK, "ref");

        /* 0-of-3 workers spawned (total pthread_create failure -> main thread completes cleanly!) */
        g_mt_fail_after = 0; g_mt_fail_alloc = 0;
        sfx_host_setup_mt(ws, NULL);
        CHECK(sfx_process_jpeg(ws, jpg1, len1, jpg2, len2, out_4c, CAP, &o_test,
                               SFX_MODE_DOUBLE_EXP, 0x9999u, NULL, NULL) == SFX_OK, "0-of-3 fallback failed");
        CHECK(o_test == o_ref && memcmp(out_1c, out_4c, o_ref) == 0 && g_mt_live_threads == 0,
              "0-of-3 fallback mismatch or leak");

        /* 1-of-3 workers spawned (partial pthread_create failure -> 2 cores complete cleanly!) */
        g_mt_fail_after = 1; g_mt_fail_alloc = 0;
        sfx_host_setup_mt(ws, NULL);
        CHECK(sfx_process_jpeg(ws, jpg1, len1, jpg2, len2, out_4c, CAP, &o_test,
                               SFX_MODE_DOUBLE_EXP, 0x9999u, NULL, NULL) == SFX_OK, "1-of-3 fallback failed");
        CHECK(o_test == o_ref && memcmp(out_1c, out_4c, o_ref) == 0 && g_mt_live_threads == 0,
              "1-of-3 fallback mismatch or leak");

        /* Ring mmap failure -> transparent single-threaded fallback! */
        g_mt_fail_after = -1; g_mt_fail_alloc = 1;
        sfx_host_setup_mt(ws, NULL);
        CHECK(sfx_process_jpeg(ws, jpg1, len1, jpg2, len2, out_4c, CAP, &o_test,
                               SFX_MODE_DOUBLE_EXP, 0x9999u, NULL, NULL) == SFX_OK, "alloc fallback failed");
        CHECK(o_test == o_ref && memcmp(out_1c, out_4c, o_ref) == 0 && g_mt_live_threads == 0,
              "alloc fallback mismatch or leak");

        g_mt_fail_after = -1; g_mt_fail_alloc = 0;
    }

    /* 8C. Multi-core tight-capacity overflow abort + Q_SCALES retry AND corrupt-scan abort! */
    {
        /* Tight cap: force overflow on attempt 0 (Q=145%), succeed or cleanly abort on retry, 0 leaks! */
        u32 o_tight = 0u;
        sfx_host_setup_mt(ws, NULL);
        sfx_err_t er = sfx_process_jpeg(ws, jpg1, len1, NULL, 0u, out_4c, len1 / 2u, &o_tight,
                                        SFX_MODE_GRAIN_800T, 0x1234u, NULL, NULL);
        CHECK(er == SFX_OK || er == SFX_ERR_OUT_OVERFLOW, "unexpected tight err %d", (int)er);
        CHECK(g_mt_live_threads == 0 && g_live_mmaps == 0, "leak after MT tight-cap abort!");

        /* Corrupt scan truncated mid-stream -> workers abort cleanly with SFX_ERR_DECODE_SCAN! */
        u32 trunc_len = len1 / 2u;
        sfx_host_setup_mt(ws, NULL);
        er = sfx_process_jpeg(ws, jpg1, trunc_len, NULL, 0u, out_4c, CAP, &o_tight,
                              SFX_MODE_GRAIN_CLASSIC, 0x5678u, NULL, NULL);
        CHECK(er == SFX_ERR_DECODE_SCAN || er == SFX_ERR_TRUNCATED,
              "expected decode error on truncated scan, got %d", (int)er);
        CHECK(g_mt_live_threads == 0 && g_live_mmaps == 0, "leak after MT corrupt-scan abort!");
    }

    printf("      Quad-Core 8/8 bit-exact (no-DRI + DRI=17), 0-of-3/1-of-3 pthread fail, OOM fallback, tight-cap & corrupt abort: PASS (total spawns=%d, live=0)!\n",
           (int)g_mt_total_spawns);

    memset(&ws->mt, 0, sizeof(ws->mt));
    free(out_4c); free(out_1c); free(jpg1_d); free(jpg2); free(jpg1);
    img_free(&im2); img_free(&im1);
}

static void test_wave17_live_composite_and_gallery_frame(struct sfx_workspace *ws) {
    printf("[9/9] Testing Wave 17 3-Shot MAX-LUMA Live Composite & Lossless-Interior Gallery Frame...\n");
    const u16 W = 320u, H_IMG = 240u;
    const u32 CAP = 1024u * 1024u;
    u8 *b1 = (u8 *)malloc(CAP), *b2 = (u8 *)malloc(CAP), *b3 = (u8 *)malloc(CAP), *out = (u8 *)malloc(CAP);
    CHECK(b1 && b2 && b3 && out, "oom w17");

    /* 1. Live Composite MAX-LUMA: 3 night-sky shots (bg Y=12) with 3 moving bright stars (Y=240) at x=64, 160, 256! */
    struct test_img s1 = img_alloc(W, H_IMG, 3u);
    struct test_img s2 = img_alloc(W, H_IMG, 3u);
    struct test_img s3 = img_alloc(W, H_IMG, 3u);
    for (u32 y = 0u; y < H_IMG; y++) {
        for (u32 x = 0u; x < W; x++) {
            s1.y[y * W + x] = (x >= 56u && x < 72u && y >= 104u && y < 136u) ? 240u : 12u;
            s2.y[y * W + x] = (x >= 152u && x < 168u && y >= 104u && y < 136u) ? 235u : 12u;
            s3.y[y * W + x] = (x >= 248u && x < 264u && y >= 104u && y < 136u) ? 230u : 12u;
            s2.cr[y * W + x] = (x >= 152u && x < 168u && y >= 104u && y < 136u) ? 200u : 128u;
        }
    }
    u32 l1 = encode_test_jpeg(ws, &s1, 2u, 1u, 1u, 0u, 0u, 0, b1, CAP);
    u32 l2 = encode_test_jpeg(ws, &s2, 2u, 1u, 1u, 0u, 0u, 0, b2, CAP);
    u32 l3 = encode_test_jpeg(ws, &s3, 2u, 1u, 1u, 0u, 0u, 0, b3, CAP);

    /* Exercise full sfx_hook_record_still 3-shot Live Composite stack lifecycle (double_exp_armed: 0 -> 1 -> 2 -> 3 -> 0)! */
    struct sfx_data *d = (struct sfx_data *)calloc(1, 0x1000);
    H.data = (u64)d;
    g_mock_sysmode = 2u; g_mock_rec_status = 0u;
    CHECK(sfx_commit(997u) == 1u && d->mode == SFX_MODE_LIVE_COMP, "commit Live Composite (alias 997)");

    g_dmm[0].handle = 0x201u; g_dmm[0].cap = CAP; g_dmm[0].buf = (u8 *)calloc(1, CAP);
    g_dmm[1].handle = 0u;     g_dmm[2].handle = 0u;
    struct sfx_jpg_info ji;
    struct sfx_record_still_in rec_in;
    memset(&ji, 0, sizeof(ji)); memset(&rec_in, 0, sizeof(rec_in));
    rec_in.jpg0 = &ji;
    ji.main_jpg.mem_handle = 0x201u;

    /* Shot 1: arms accumulator (double_exp_armed == 1) */
    memcpy(g_dmm[0].buf, b1, l1); ji.main_jpg.valid_size = l1;
    (void)sfx_hook_record_still(&rec_in, NULL);
    CHECK(d->double_exp_armed == 1u && d->last_err == SFX_OK, "Live Comp Shot 1 armed == 1");

    /* Shot 2: MAX-LUMA(s1, s2) + continuously re-arms (double_exp_armed == 2!) */
    memcpy(g_dmm[0].buf, b2, l2); ji.main_jpg.valid_size = l2;
    (void)sfx_hook_record_still(&rec_in, NULL);
    CHECK(d->double_exp_armed == 2u && d->last_err == SFX_OK, "Live Comp Shot 2 stacked & re-armed == 2");

    /* Shot 3: MAX-LUMA(acc12, s3) + continuously re-arms (double_exp_armed == 3!) */
    memcpy(g_dmm[0].buf, b3, l3); ji.main_jpg.valid_size = l3;
    (void)sfx_hook_record_still(&rec_in, NULL);
    CHECK(d->double_exp_armed == 3u && d->last_err == SFX_OK, "Live Comp Shot 3 stacked & re-armed == 3");

    struct test_img comp = decode_verify_jpeg(g_dmm[0].buf, ji.main_jpg.valid_size, 0u);
    CHECK(comp.y[120u * W + 64u]  >= 225u, "Live Comp preserves Star #1 (x=64) at full brightness");
    CHECK(comp.y[120u * W + 160u] >= 220u && comp.cr[120u * W + 160u] >= 185u,
          "Live Comp preserves Star #2 (x=160) luma + warm red color");
    CHECK(comp.y[120u * W + 256u] >= 215u, "Live Comp preserves Star #3 (x=256) at full brightness");
    CHECK(comp.y[120u * W + 112u] <= 18u,  "Live Comp keeps dark night sky (x=112) un-elevated (0 exposure washout!)");
    img_free(&comp);

    /* Switching mode to Gallery Frame (alias 998) immediately disarms & munmaps Live Comp RAM (0 leaks!) */
    CHECK(d->ghost_magic == SFX_GHOST_MAGIC && d->ghost_ready == 1u && d->ghost_seq >= 1u,
          "Wave 18 Live Composite populates inline 64x48 Y8 Onion-Skin Ghost while armed");
    CHECK(sfx_commit(998u) == 1u && d->mode == SFX_MODE_GALLERY_FRAME && d->double_exp_armed == 0u &&
          d->ghost_ready == 0u && d->mmap_active == 0u,
          "Switching away from Live Composite immediately disarms, clears ghost_ready & frees RAM");

    /* 2. Gallery Frame: warm archival paper border + dark hairline + LOSSLESS inner photo pixels! */
    struct test_img gf_src = img_alloc(W, H_IMG, 3u);
    for (u32 y = 0u; y < H_IMG; y++) {
        for (u32 x = 0u; x < W; x++) {
            gf_src.y[y * W + x]  = (u8)(40u + ((x * 140u) / W));
            gf_src.cb[y * W + x] = 110u;
            gf_src.cr[y * W + x] = 150u;
        }
    }
    u32 lgf = encode_test_jpeg(ws, &gf_src, 2u, 1u, 2u, 0u, 0u, 0, b1, CAP);
    u32 ogf = 0u;
    CHECK(sfx_process_jpeg(ws, b1, lgf, NULL, 0u, out, CAP, &ogf, SFX_MODE_GALLERY_FRAME, 0u, NULL, NULL) == SFX_OK,
          "Gallery Frame encode succeeded");
    struct test_img orig_dec = decode_verify_jpeg(b1, lgf, 0u);
    struct test_img gf_dec   = decode_verify_jpeg(out, ogf, 0u);
    /* Outer archival warm paper: (x=2, y=2) top-left & (x=160, y=236) wider bottom margin */
    CHECK(gf_dec.y[2u * W + 2u] >= 242u && gf_dec.y[236u * W + 160u] >= 242u,
          "Gallery Frame paints bright warm archival paper border (top & wider bottom)");
    /* Inner charcoal hairline: bx=(320*35)/1000=11, bt=(240*45)/1000=10 -> hairline at (x=11, y=120) and (x=160, y=10) */
    CHECK(gf_dec.y[120u * W + 11u] <= 72u && gf_dec.y[10u * W + 160u] <= 72u,
          "Gallery Frame draws crisp inner dark charcoal hairline");
    /* Interior photo region (x=64..255, y=48..191): BIT-EXACT ZERO-LOSS preservation vs original JPEG! */
    u32 inner_diffs = 0u;
    for (u32 y = 48u; y < 192u; y++) {
        for (u32 x = 64u; x < 256u; x++) {
            if (gf_dec.y[y * W + x] != orig_dec.y[y * W + x]) inner_diffs++;
        }
    }
    CHECK(inner_diffs == 0u, "Gallery Frame interior photograph is 100%% LOSSLESS (0 pixel diffs vs source JPEG!)");
    printf("      Live Composite 3-shot MAX-LUMA stack + Lossless-Interior Gallery Frame (0 inner diffs): PASS!\n");

    img_free(&gf_dec); img_free(&orig_dec); img_free(&gf_src);
    free(g_dmm[0].buf); g_dmm[0].buf = NULL; g_dmm[0].handle = 0u;
    free(d); H.data = 0ULL;
    img_free(&s3); img_free(&s2); img_free(&s1);
    free(out); free(b3); free(b2); free(b1);
}

static void test_wave19_perf_and_safety_fixes(struct sfx_workspace *ws) {
    printf("[10/10] Testing Wave 19 Fixes: 16-bit IDCT/FDCT +-1 LSB, Box-Filter Ghost, Seqlock/No-Flicker, F-16 & Stage Reuse...\n");

    /* 10A. 16-bit Loeffler IDCT/FDCT IEEE-1180 +-1 LSB verification across extremal + random blocks */
    {
        double cos_t[8][8];
        const double pi = 3.14159265358979323846;
        for (int u = 0; u < 8; u++)
            for (int x = 0; x < 8; x++)
                cos_t[u][x] = cos(((2.0 * x + 1.0) * u * pi) / 16.0);

        u16 qt[64]; u32 qrec[64];
        for (int i = 0; i < 64; i++) { qt[i] = 1u; qrec[i] = 1u << 20; }
        static const u8 zz_map[64] = {
             0, 1, 8,16, 9, 2, 3,10,17,24,32,25,18,11, 4, 5,
            12,19,26,33,40,48,41,34,27,20,13, 6, 7,14,21,28,
            35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,
            58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63
        };

        u32 rng = 0x19C0FFEEu;
        int max_err = 0;
        for (int bi = 0; bi < 128; bi++) {
            u8 src[8][8], dst[8][8];
            for (int r = 0; r < 8; r++) {
                for (int c = 0; c < 8; c++) {
                    if (bi == 0) src[r][c] = 0u;
                    else if (bi == 1) src[r][c] = 255u;
                    else if (bi == 2) src[r][c] = ((r ^ c) & 1) ? 255u : 0u;
                    else if (bi == 3) src[r][c] = (c < 4) ? 255u : 0u;
                    else { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; src[r][c] = (u8)(rng & 0xFFu); }
                }
            }
            sfx_s16 out_zz[64], nat[64];
            (void)sfx_fdct_quant_8x8_zz(&src[0][0], 8u, qt, qrec, out_zz);
            for (int z = 0; z < 64; z++) nat[zz_map[z]] = out_zz[z];
            sfx_idct_8x8(nat, qt, &dst[0][0], 8u);
            for (int r = 0; r < 8; r++) {
                for (int c = 0; c < 8; c++) {
                    int e = abs((int)dst[r][c] - (int)src[r][c]);
                    if (e > max_err) max_err = e;
                }
            }
            /* Also check FDCT vs double-precision float reference! */
            for (int u = 0; u < 8; u++) {
                double cu = (u == 0) ? (1.0 / sqrt(2.0)) : 1.0;
                for (int v = 0; v < 8; v++) {
                    double cv = (v == 0) ? (1.0 / sqrt(2.0)) : 1.0;
                    double s = 0.0;
                    for (int y = 0; y < 8; y++)
                        for (int x = 0; x < 8; x++)
                            s += ((double)src[y][x] - 128.0) * cos_t[u][y] * cos_t[v][x];
                    int ref_c = (int)lrint(0.25 * cu * cv * s);
                    CHECK(abs((int)nat[u * 8 + v] - ref_c) <= 1,
                          "16-bit FDCT coef err > 1 at blk=%d (%d,%d): got=%d ref=%d",
                          bi, u, v, (int)nat[u * 8 + v], ref_c);
                }
            }
        }
        CHECK(max_err <= 2, "16-bit FDCT->IDCT roundtrip max_err=%d > 2", max_err);
        printf("      10A. 16-bit Loeffler FDCT/IDCT: 128 extremal+random blocks, coef err<=1, roundtrip max_err=%d PASS!\n", max_err);
    }

    /* 10B. F-15 Exact Box-Filter 64x48 Ghost (1024x768 = 128x96 blocks -> 2x2 blocks per ghost cell!) */
    {
        const u16 W = 1024u, H_IMG = 768u;
        struct test_img cb = img_alloc(W, H_IMG, 3u);
        for (u32 y = 0; y < H_IMG; y++) {
            for (u32 x = 0; x < W; x++) {
                u32 bx = x / 8u, by = y / 8u;
                cb.y[y * W + x] = ((bx ^ by) & 1u) ? 200u : 40u; /* Exact 2x2 block mean == 120! */
            }
        }
        u32 cap = 2u * 1024u * 1024u;
        u8 *jpg = (u8 *)malloc(cap);
        u32 len = encode_test_jpeg(ws, &cb, 2u, 1u, 1u, 0u, 0u, 0, jpg, cap);
        u8 ghost[SFX_GHOST_W * SFX_GHOST_H];
        struct sfx_jpeg_dec *gdec = (struct sfx_jpeg_dec *)calloc(1, sizeof(*gdec));
        CHECK(sfx_extract_ghost_64x48(gdec, jpg, len, ghost) == SFX_OK, "box-filter ghost extract failed");
        int max_dev = 0;
        for (u32 i = 0; i < SFX_GHOST_W * SFX_GHOST_H; i++) {
            int dev = abs((int)ghost[i] - 120);
            if (dev > max_dev) max_dev = dev;
        }
        CHECK(max_dev <= 2, "Box-filter ghost aliased (max_dev=%d vs expected 120)!", max_dev);
        printf("      10B. F-15 Streaming Box-Filter 64x48 Ghost on 1024x768 2x2 checkerboard: max_dev=%d/120 PASS!\n", max_dev);
        free(gdec); free(jpg); img_free(&cb);
    }

    /* 10C. F-15 Seqlock (even ghost_seq) + Zero N->0->N+1 Flicker + Stage Buffer Reuse in Live Comp! */
    {
        const u16 W = 320u, H_IMG = 240u;
        const u32 CAP = 512u * 1024u;
        struct test_img s1 = img_alloc(W, H_IMG, 3u), s2 = img_alloc(W, H_IMG, 3u);
        for (u32 i = 0; i < (u32)W * H_IMG; i++) { s1.y[i] = 40u; s2.y[i] = 180u; }
        u8 *b1 = (u8 *)malloc(CAP), *b2 = (u8 *)malloc(CAP);
        u32 l1 = encode_test_jpeg(ws, &s1, 2u, 1u, 2u, 0u, 0u, 0, b1, CAP);
        u32 l2 = encode_test_jpeg(ws, &s2, 2u, 1u, 2u, 0u, 0u, 0, b2, CAP);

        struct sfx_data *d = (struct sfx_data *)calloc(1, 0x1000);
        H.data = (u64)d;
        g_mock_sysmode = 2u; g_mock_rec_status = 0u;
        CHECK(sfx_commit(997u) == 1u, "commit Live Comp");

        g_dmm[0].handle = 0x901u; g_dmm[0].cap = CAP; g_dmm[0].buf = (u8 *)calloc(1, CAP);
        g_dmm[1].handle = 0x902u; g_dmm[1].cap = CAP; g_dmm[1].buf = (u8 *)calloc(1, CAP);
        g_dmm[2].handle = 0x903u; g_dmm[2].cap = CAP; g_dmm[2].buf = (u8 *)calloc(1, CAP);

        struct sfx_jpg_info ji;
        struct sfx_record_still_in rin;
        memset(&ji, 0, sizeof(ji)); memset(&rin, 0, sizeof(rin));
        rin.jpg0 = &ji;
        ji.main_jpg.mem_handle = 0x901u;
        ji.screen_nail.mem_handle = 0x902u;
        ji.thum_jpg.mem_handle = 0x903u;

        /* Shot 1: arm Live Comp -> ghost_seq must be EVEN and >= 2 */
        memcpy(g_dmm[0].buf, b1, l1); ji.main_jpg.valid_size = l1;
        memcpy(g_dmm[1].buf, b1, l1); ji.screen_nail.valid_size = l1;
        memcpy(g_dmm[2].buf, b1, l1); ji.thum_jpg.valid_size = l1;
        sfx_hook_record_still(&rin, NULL);
        CHECK(d->double_exp_armed == 1u && d->ghost_ready == 1u &&
              d->ghost_seq == 2u && (d->ghost_seq & 1u) == 0u,
              "Shot 1 seqlock state invalid: armed=%u ready=%u seq=%u",
              d->double_exp_armed, d->ghost_ready, d->ghost_seq);

        /* Shot 2: check stage reuse + Live Comp direct RAM snapshot (no 2nd DMM map!) + even seqlock! */
        u32 dmm_ok_before = d->dmm_map_ok;
        int mmaps_before  = g_total_mmaps;
        memcpy(g_dmm[0].buf, b2, l2); ji.main_jpg.valid_size = l2;
        memcpy(g_dmm[1].buf, b2, l2); ji.screen_nail.valid_size = l2;
        memcpy(g_dmm[2].buf, b2, l2); ji.thum_jpg.valid_size = l2;
        sfx_hook_record_still(&rin, NULL);
        u32 dmm_ok_delta = d->dmm_map_ok - dmm_ok_before;
        int mmaps_delta  = g_total_mmaps - mmaps_before;
        CHECK(d->double_exp_armed == 2u && d->ghost_ready == 1u &&
              d->ghost_seq == 4u && (d->ghost_seq & 1u) == 0u && d->mmap_active == 1u,
              "Shot 2 Live Comp seqlock/arm invalid: armed=%u seq=%u mmap=%u",
              d->double_exp_armed, d->ghost_seq, d->mmap_active);
        /* Direct RAM snapshot skips sfx_arm_double_exp_cnt -> only 3 DMM maps (main+scn+thm), NOT 6! */
        CHECK(dmm_ok_delta == 3u, "Live Comp did redundant DMM readback! dmm_ok_delta=%u (want 3)", dmm_ok_delta);
        /* Stage reuse: only 1 ws + 1 stage + 1 lc_snap = 3 mmaps total (no MT for 320x240 < 16 strips)! */
        CHECK(mmaps_delta <= 4, "Stage buffer was not reused across main/scn/thm! mmaps_delta=%d", mmaps_delta);
        CHECK(d->ghost_y[0] >= 170u, "Live Comp Shot 2 ghost did not update to brighter Shot 2 (got %u)", d->ghost_y[0]);
        printf("      10C. F-15 Seqlock (seq=2->4 even) + Live Comp direct RAM snap (dmm_maps=%u, mmaps=%d): PASS!\n",
               dmm_ok_delta, mmaps_delta);

        CHECK(sfx_commit(1034u) == 1u && d->mmap_active == 0u && g_live_mmaps == 0, "disarm leak");
        for (int i = 0; i < 3; i++) { free(g_dmm[i].buf); g_dmm[i].buf = NULL; g_dmm[i].handle = 0u; }
        free(d); H.data = 0ULL;
        free(b2); free(b1); img_free(&s2); img_free(&s1);
    }

    /* 10D. F-16 Adversarial fast_room=512 & overflow-proof bounds test */
    {
        struct sfx_jpeg_enc e2;
        u8 guard_buf[640];
        memset(guard_buf, 0xA5, sizeof(guard_buf));
        memset(&e2, 0, sizeof(e2));
        e2.out = guard_buf;
        e2.cap = 384u; /* Below 512 -> forces safe slow path on EVERY 32-bit flush! */
        e2.pos = 0u;
        /* Build standard Annex K enc table for slot 0 */
        u32 code = 0u, p = 0u;
        static const u8 dcb[17] = { 0,0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0 };
        static const u8 dcv[12] = { 0,1,2,3,4,5,6,7,8,9,10,11 };
        static const u8 acb[17] = { 0,0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,0x7d };
        static const u8 acv[162] = {
            0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,
            0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,
            0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,
            0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
            0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
            0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
            0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,
            0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,
            0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,
            0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
            0xf9,0xfa
        };
        for (u32 l = 1; l <= 16; l++) { for (u32 i = 0; i < dcb[l]; i++, p++) { e2.dc_enc[0].code[dcv[p]] = (u16)code++; e2.dc_enc[0].size[dcv[p]] = (u8)l; } code <<= 1; }
        code = 0; p = 0;
        for (u32 l = 1; l <= 16; l++) { for (u32 i = 0; i < acb[l]; i++, p++) { e2.ac_enc[0].code[acv[p]] = (u16)code++; e2.ac_enc[0].size[acv[p]] = (u8)l; } code <<= 1; }
        sfx_s16 adv[64];
        for (int z = 0; z < 64; z++) adv[z] = 1023;
        sfx_encode_block_zz(&e2, 0u, adv, ~0ULL, 0u);
        for (int i = 384; i < 640; i++) CHECK(guard_buf[i] == 0xA5u, "OOB write past cap=384 at %d", i);
        printf("      10D. F-16 fast_room=512 adversarial all-1023 stuffing test (pos=%u/384, 0 OOB): PASS!\n", e2.pos);
    }
}

static void test_wave24_per_stock_grain_and_clean_copy(struct sfx_workspace *ws) {
    printf("[11/11] Testing Wave 24 Composable Per-Stock Grain (0..9) + Side-by-Side Clean Copy (/DCIM/101CLEAN/)...\n");
    const u16 W = 256u, H_IMG = 192u;
    const u32 CAP = 512u * 1024u;
    struct test_img flat = img_alloc(W, H_IMG, 3u);
    for (u32 i = 0; i < (u32)W * H_IMG; i++) {
        flat.y[i]  = 128u;
        flat.cb[i] = 128u;
        flat.cr[i] = 128u;
    }
    u8 *in_jpg  = (u8 *)malloc(CAP);
    u8 *out_jpg = (u8 *)malloc(CAP);
    CHECK(in_jpg && out_jpg, "oom");
    u32 in_len = encode_test_jpeg(ws, &flat, 2u, 1u, 2u, 0u, 0u, 1, in_jpg, CAP);

    /* 11A. Monotonic RMS hierarchy across Per-Stock Grain Levels 1, 3, 5, 7, 9 (standalone mode=OFF!) */
    double prev_rms = 0.0;
    const u8 test_lvls[5] = { 1u, 3u, 5u, 7u, 9u };
    for (int li = 0; li < 5; li++) {
        ws->grain_level = test_lvls[li];
        ws->grain_halation = 0u;
        u32 olen = 0u; u16 ow = 0, oh = 0;
        sfx_err_t er = sfx_process_jpeg(ws, in_jpg, in_len, NULL, 0u, out_jpg, CAP, &olen,
                                        SFX_MODE_OFF, 0x24A10000u + (u32)li, &ow, &oh);
        CHECK(er == SFX_OK && ow == W && oh == H_IMG, "standalone grain lvl %u failed (%d)", test_lvls[li], (int)er);
        struct test_img dec = decode_verify_jpeg(out_jpg, olen, 0u);
        double mse = 0.0;
        for (size_t i = 0; i < (size_t)W * H_IMG; i++) {
            double dv = (double)dec.y[i] - 128.0;
            mse += dv * dv;
        }
        double rms = sqrt(mse / (double)((size_t)W * H_IMG));
        CHECK(rms > prev_rms + 0.4, "grain lvl %u RMS %.3f not strictly > prev %.3f", test_lvls[li], rms, prev_rms);
        prev_rms = rms;
        img_free(&dec);
    }
    ws->grain_level = 0u; ws->grain_halation = 0u;
    printf("      11A. Per-Stock Grain Levels 1<3<5<7<9 strictly monotonic RMS (top=%.2f): PASS!\n", prev_rms);

    /* 11B. Composable 2-Stage Single-Pass: Anamorphic 1.6x + Per-Stock Grain L6!
     *      Letterbox matte bars MUST remain pure studio black while cinema interior carries grain! */
    ws->grain_level = 6u;
    ws->grain_halation = 0u;
    u32 alen = 0u; u16 aow = 0, aoh = 0;
    CHECK(sfx_process_jpeg(ws, in_jpg, in_len, NULL, 0u, out_jpg, CAP, &alen,
                           SFX_MODE_ANAMORPH_160, 0x24B20001u, &aow, &aoh) == SFX_OK,
          "composable Anamorphic 1.6x + Grain L6 failed");
    ws->grain_level = 0u;
    {
        struct test_img dec = decode_verify_jpeg(out_jpg, alen, 0u);
        /* Top 16 rows are pure black matte bar (y_top = (192 - 120)/2 = 36) */
        double top_max = 0.0, mid_mse = 0.0;
        for (u32 y = 0; y < 16u; y++)
            for (u32 x = 0; x < W; x++)
                if (dec.y[y * W + x] > top_max) top_max = dec.y[y * W + x];
        for (u32 y = 64u; y < 128u; y++)
            for (u32 x = 0; x < W; x++) {
                double dv = (double)dec.y[y * W + x] - 128.0;
                mid_mse += dv * dv;
            }
        double mid_rms = sqrt(mid_mse / (double)(64u * W));
        CHECK(top_max <= 3.0, "Anamorphic+Grain corrupted black matte bar (max=%f)!", top_max);
        CHECK(mid_rms >= 3.0, "Anamorphic+Grain missing grain in active cinema area (rms=%.2f)!", mid_rms);
        printf("      11B. Composable Anamorphic 1.6x + Grain L6 (matte_max=%.1f, interior_rms=%.2f): PASS!\n", top_max, mid_rms);
        img_free(&dec);
    }

    /* 11C. Full Hook + Per-Stock Persistence + Side-by-Side Clean Copy + RecordStill Called STRICTLY ONCE! */
    struct sfx_data *d = (struct sfx_data *)calloc(1, 0x1000);
    H.data = (u64)d;
    memset(&g_sfx_ux_bus, 0, sizeof(g_sfx_ux_bus));
    g_mock_sysmode = 2u; g_mock_rec_status = 0u;
    g_clean_write_to_disk = 1;
    g_clean_file_writes = 0u;

    /* Select Roll 2 + FL3 (CineStill 800T = stock 10) -> cycle grain to Level 6! */
    g_mock_roll = 2u; g_mock_cl = 18u;
    for (int k = 0; k < 6; k++) CHECK(sfx_commit(SFX_ALIAS_GRAIN) == 1u, "cycle 800T grain");
    CHECK(d->stock_grain_lvl[10] == 6u && d->active_stock_idx == 10u, "800T per-stock grain == 6");
    CHECK(d->mode == SFX_MODE_OFF, "cycling grain preserves mode (non-destructive!)");
    CHECK(g_sfx_ux_bus.magic == UXMB_MAGIC && d->toast_sent == 6u, "UXMB toasts emitted on grain cycle");

    /* Switch to Roll 2 + VV2 (Portra 400 = stock 7) -> independent level 3! */
    g_mock_roll = 2u; g_mock_cl = 4u;
    for (int k = 0; k < 3; k++) CHECK(sfx_commit(SFX_ALIAS_GRAIN) == 1u, "cycle Portra grain");
    CHECK(d->stock_grain_lvl[7] == 3u && d->stock_grain_lvl[10] == 6u, "per-stock grain levels independent!");

    /* Enable Gallery Frame (mode 8) + Clean Copy toggle (row 10, alias 1000)! */
    CHECK(sfx_commit(998u) == 1u && d->mode == SFX_MODE_GALLERY_FRAME, "commit Gallery Frame");
    CHECK(sfx_commit(SFX_ALIAS_CLEAN) == 1u && d->dual_save_clean == 1u, "toggle Clean Copy ON");
    CHECK(d->mode == SFX_MODE_GALLERY_FRAME, "Clean Copy toggle preserves Gallery Frame mode!");

    /* Test BOTH standard SOI JPEG AND Sony BIONZ XR headerless FFDB + exif_src JPEG! */
    g_dmm[0].handle = 0xA01u; g_dmm[0].cap = CAP; g_dmm[0].buf = (u8 *)calloc(1, CAP);
    g_dmm[1].handle = 0xA02u; g_dmm[1].cap = 4096u; g_dmm[1].buf = (u8 *)calloc(1, 4096u);

    /* Shot 1: BIONZ XR headerless main_jpg (strip FF D8 + APP1 into exif_src, leave FF DB.. in main_jpg!) */
    u32 ffdb_pos = 0u;
    for (u32 p = 2u; p + 1u < in_len; p++) {
        if (in_jpg[p] == 0xFFu && in_jpg[p + 1u] == 0xDBu) { ffdb_pos = p; break; }
    }
    CHECK(ffdb_pos > 2u && ffdb_pos < 4000u, "found FFDB split for headerless BIONZ XR test");
    memcpy(g_dmm[1].buf, in_jpg, ffdb_pos); /* exif_src starts with FF D8 + APP1 */
    memcpy(g_dmm[0].buf, in_jpg + ffdb_pos, in_len - ffdb_pos); /* headerless main_jpg starts with FF DB */

    struct sfx_jpg_info ji;
    struct sfx_record_still_in rin;
    memset(&ji, 0, sizeof(ji)); memset(&rin, 0, sizeof(rin));
    rin.jpg0 = &ji;
    ji.exif_src.mem_handle = 0xA02u; ji.exif_src.valid_size = ffdb_pos;
    ji.main_jpg.mem_handle = 0xA01u; ji.main_jpg.valid_size = in_len - ffdb_pos;

    int rs_before = g_record_still_calls;
    sfx_hook_record_still(&rin, NULL);
    int rs_delta = g_record_still_calls - rs_before;
    CHECK(rs_delta == 1, "mpr::RecordStill MUST be called STRICTLY ONCE (got %d)!", rs_delta);
    CHECK(d->clean_saved_cnt == 1u && d->clean_err_cnt == 0u, "clean backup saved cleanly");
    CHECK(g_clean_file_writes == 1u && g_clean_file_len == in_len, "clean backup length exact");
    CHECK(memcmp(g_clean_file_buf, in_jpg, in_len) == 0, "clean backup is BIT-EXACT original JPEG with SOI+EXIF!");

    /* Verify clean backup JPEG decodes cleanly to RMSE == 0.0 vs original AND primary has Gallery Frame + Grain! */
    struct test_img cln_dec = decode_verify_jpeg(g_clean_file_buf, g_clean_file_len, 0u);
    CHECK(cln_dec.y[0] == 128u && cln_dec.y[(H_IMG / 2) * W + W / 2] == 128u, "clean backup decoded clean!");
    img_free(&cln_dec);

    /* Primary main_jpg (headerless) + SOI decodes cleanly with warm paper border (Y>220 at [0,0]) + grain interior! */
    u8 *prim_full = (u8 *)malloc(ji.main_jpg.valid_size + 2u);
    prim_full[0] = 0xFFu; prim_full[1] = 0xD8u;
    memcpy(prim_full + 2u, g_dmm[0].buf, ji.main_jpg.valid_size);
    struct test_img prm_dec = decode_verify_jpeg(prim_full, ji.main_jpg.valid_size + 2u, 0u);
    CHECK(prm_dec.y[0] >= 220u, "primary received Gallery Frame archival border");
    double p_mse = 0.0;
    for (u32 y = 48u; y < 144u; y++)
        for (u32 x = 48u; x < 208u; x++) {
            double dv = (double)prm_dec.y[y * W + x] - 128.0;
            p_mse += dv * dv;
        }
    double p_rms = sqrt(p_mse / (double)(96u * 160u));
    CHECK(p_rms >= 1.5, "primary Gallery Frame interior received composable Portra L3 grain (rms=%.2f)!", p_rms);
    printf("      11C. Headerless BIONZ XR + Clean Copy (/DCIM/101CLEAN/CLN00001.JPG bit-exact, RecordStill=%d, primary border=%u grain_rms=%.2f): PASS!\n",
           rs_delta, (unsigned)prm_dec.y[0], p_rms);
    img_free(&prm_dec);
    free(prim_full);

    /* Clean up temp disk file & mocks */
    remove("CLN00001.JPG");
    g_clean_write_to_disk = 0;
    free(g_clean_file_buf); g_clean_file_buf = NULL;
    free(g_dmm[0].buf); g_dmm[0].buf = NULL; g_dmm[0].handle = 0u;
    free(g_dmm[1].buf); g_dmm[1].buf = NULL; g_dmm[1].handle = 0u;
    free(d); H.data = 0ULL;
    free(in_jpg); free(out_jpg); img_free(&flat);
}

static const struct ux_toast_slot *sfx_latest_toast(const struct ux_toast_bus *b) {
    const struct ux_toast_slot *best = NULL;
    for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
        if (b->slots[k].seq > 0u && (!best || b->slots[k].seq > best->seq)) {
            best = &b->slots[k];
        }
    }
    return best;
}

static void test_wave25_p2_03_burst_retry_deferred_disarm_and_toasts(struct sfx_workspace *ws) {
    printf("[12/12] Testing Wave 25 [P2-03] 250ms burst lock retry, deferred disarm_pending, & UXMB toasts...\n");
    const u16 W = 192u, H_IMG = 128u;
    const u32 CAP = 256u * 1024u;
    struct test_img src = img_alloc(W, H_IMG, 3u);
    for (u32 i = 0; i < (u32)W * H_IMG; i++) src.y[i] = (u8)(64u + (i % 120u));
    u8 *in_jpg = (u8 *)malloc(CAP);
    CHECK(in_jpg != NULL, "oom");
    u32 in_len = encode_test_jpeg(ws, &src, 2u, 1u, 2u, 0u, 0u, 1, in_jpg, CAP);

    struct sfx_data *d = (struct sfx_data *)calloc(1, 0x1000);
    H.data = (u64)d;
    memset(&g_sfx_ux_bus, 0, sizeof(g_sfx_ux_bus));
    g_mock_sysmode = 2u; g_mock_rec_status = 0u;
    g_mock_roll = 0u; g_mock_cl = 0u;

    g_dmm[0].handle = 0xB01u; g_dmm[0].cap = CAP; g_dmm[0].buf = (u8 *)calloc(1, CAP);
    struct sfx_jpg_info ji;
    struct sfx_record_still_in rin;
    memset(&ji, 0, sizeof(ji)); memset(&rin, 0, sizeof(rin));
    rin.jpg0 = &ji;
    ji.main_jpg.mem_handle = 0xB01u;

    /* 12A. FX mode switch emits UXMB toast ("STILLS FX * 35MM FINE" / "STILLS FX * DOUBLE EXP" / "STILLS FX * OFF") */
    CHECK(sfx_commit(1035u) == 1u && d->mode == SFX_MODE_GRAIN_FINE, "commit 35mm Fine");
    const struct ux_toast_slot *ts = sfx_latest_toast(&g_sfx_ux_bus);
    CHECK(ts && ts->source_id == UX_SRC_SFX && ts->accent == UX_ACCENT_GOLD &&
          strcmp(ts->text, "STILLS FX * 35MM FINE") == 0,
          "expected STILLS FX * 35MM FINE toast, got '%s'", ts ? ts->text : "(null)");

    /* 12B. Burst lock contention: hook_lock held transiently for 6 x 5ms = 30ms -> RECOVERS & processes shot! */
    memcpy(g_dmm[0].buf, in_jpg, in_len);
    ji.main_jpg.valid_size = in_len;
    d->hook_lock = 1u;
    g_sleep_calls = 0u; g_sleep_ms_total = 0u; g_unlock_after_sleeps = 6u;
    sfx_hook_record_still(&rin, NULL);
    g_unlock_after_sleeps = 0u;
    CHECK(g_sleep_calls == 6u && g_sleep_ms_total == 30u,
          "expected 6 x 5ms = 30ms sleeps, got %u (%u ms)", g_sleep_calls, g_sleep_ms_total);
    CHECK(d->shots_processed == 1u && d->busy_skips == 0u && d->hook_lock == 0u,
          "burst shot should have processed after transient lock release!");

    /* 12C. Persistent hook_lock held > 250ms -> retries 50 x 5ms = 250ms, then safely falls through (busy_skips++)! */
    memcpy(g_dmm[0].buf, in_jpg, in_len);
    ji.main_jpg.valid_size = in_len;
    d->hook_lock = 1u;
    g_sleep_calls = 0u; g_sleep_ms_total = 0u; g_unlock_after_sleeps = 0u;
    sfx_hook_record_still(&rin, NULL);
    CHECK(g_sleep_calls == 50u && g_sleep_ms_total == 250u,
          "expected 50 x 5ms = 250ms exhaustion, got %u (%u ms)", g_sleep_calls, g_sleep_ms_total);
    CHECK(d->busy_skips == 1u && d->shots_processed == 1u &&
          memcmp(g_dmm[0].buf, in_jpg, in_len) == 0,
          "exhausted busy fallback must leave JPEG untouched and bump busy_skips!");
    d->hook_lock = 0u;

    /* 12D. Double Exposure Frame 1 arm emits "DBL EXP * FRAME 1 ARMED" toast! */
    CHECK(sfx_commit(1527u) == 1u && d->mode == SFX_MODE_DOUBLE_EXP, "commit Double Exp");
    ts = sfx_latest_toast(&g_sfx_ux_bus);
    CHECK(ts && strcmp(ts->text, "STILLS FX * DOUBLE EXP") == 0,
          "expected STILLS FX * DOUBLE EXP toast, got '%s'", ts ? ts->text : "(null)");
    memcpy(g_dmm[0].buf, in_jpg, in_len);
    ji.main_jpg.valid_size = in_len;
    sfx_hook_record_still(&rin, NULL);
    CHECK(d->double_exp_armed == 1u && d->mmap_active == 1u && g_live_mmaps == 1,
          "Double Exp Frame 1 must be armed with 1 mmap!");
    ts = sfx_latest_toast(&g_sfx_ux_bus);
    CHECK(ts && ts->source_id == UX_SRC_SFX && ts->accent == UX_ACCENT_TEAL &&
          strcmp(ts->text, "DBL EXP * FRAME 1 ARMED") == 0,
          "expected DBL EXP * FRAME 1 ARMED toast, got '%s'", ts ? ts->text : "(null)");

    /* 12E. Deferred disarm_pending race fix: mode switch to Off while hook_lock is held!
     *      sfx_commit MUST NOT stall or lose the disarm; it sets disarm_pending=1, and the
     *      holder's sfx_unlock_and_drain() MUST munmap the armed buffer cleanly (0 leaks)! */
    d->hook_lock = 1u;
    CHECK(sfx_commit(1034u) == 1u && d->mode == SFX_MODE_OFF, "commit Off while hook_lock held");
    CHECK(d->disarm_pending == 1u && d->double_exp_armed == 1u && g_live_mmaps == 1,
          "disarm_pending must be queued while hook_lock is held!");
    ts = sfx_latest_toast(&g_sfx_ux_bus);
    CHECK(ts && ts->accent == UX_ACCENT_SLATE && strcmp(ts->text, "STILLS FX * OFF") == 0,
          "expected STILLS FX * OFF slate toast, got '%s'", ts ? ts->text : "(null)");
    sfx_unlock_and_drain(d);
    CHECK(d->hook_lock == 0u && d->disarm_pending == 0u &&
          d->double_exp_armed == 0u && d->dexp_va == 0ULL &&
          d->mmap_active == 0u && g_live_mmaps == 0,
          "sfx_unlock_and_drain MUST disarm & munmap armed buffer with 0 leaks!");

    printf("      12A-E. [P2-03] 250ms burst retry (6x5ms recover + 50x5ms timeout) + deferred disarm_pending (0 leaks) + UXMB toasts: PASS!\n");

    free(g_dmm[0].buf); g_dmm[0].buf = NULL; g_dmm[0].handle = 0u;
    free(d); H.data = 0ULL;
    free(in_jpg); img_free(&src);
}

static void test_wave33_2_optical_mist_hdf_and_color_chrome(struct sfx_workspace *ws) {
    printf("[13/13] Testing Wave 33.2 Beat-Fuji SOOC: Optical Mist HDF (Black 1/8, 1/4, White HDF) + Fuji Color Chrome...\n");
    const u16 W = 256u, H_IMG = 160u;
    const u32 CAP = 512u * 1024u;

    /* 13A. Optical Black Mist 1/8, Black Mist 1/4, & White Mist HDF across 16-row MCU strip boundary!
     *      Bright neutral white highlight box (Y=252, Cb=128, Cr=128) at y=64..95, x=96..159 on dark neutral bg (Y=36).
     *      Verify strictly NEUTRAL bloom (|Cb-128| <= 3, |Cr-128| <= 3) and monotonic bloom strength:
     *      Off < Black 1/8 < Black 1/4 < White HDF, seamlessly across the y=64 MCU boundary! */
    struct test_img hi = img_alloc(W, H_IMG, 3u);
    for (u32 y = 0u; y < H_IMG; y++) {
        for (u32 x = 0u; x < W; x++) {
            int in_box = (y >= 64u && y < 96u && x >= 96u && x < 160u);
            hi.y[y * W + x]  = in_box ? 252u : 36u;
            hi.cb[y * W + x] = 128u;
            hi.cr[y * W + x] = 128u;
        }
    }
    u8 *hi_jpg = (u8 *)malloc(CAP);
    u8 *out_jpg = (u8 *)malloc(CAP);
    CHECK(hi_jpg && out_jpg, "oom");
    u32 hi_len = encode_test_jpeg(ws, &hi, 2u, 1u, 2u, 0u, 0u, 1, hi_jpg, CAP);

    double mist_halo_y[4] = { 0.0, 0.0, 0.0, 0.0 };
    double mist_far_y[4]  = { 0.0, 0.0, 0.0, 0.0 };
    for (u32 m = 0u; m < 4u; m++) {
        ws->grain_level = 0u;
        ws->grain_halation = 0u;
        ws->mist_mode = (sfx_u8)m;
        ws->color_chrome = 0u;
        u32 olen = 0u;
        sfx_err_t er = sfx_process_jpeg(ws, hi_jpg, hi_len, NULL, 0u, out_jpg, CAP, &olen, SFX_MODE_OFF, 0x3321u + m, NULL, NULL);
        CHECK(er == SFX_OK && olen > 0u, "mist mode %u failed er=%d", m, (int)er);
        if (m == 0u) {
            CHECK(olen == hi_len && memcmp(out_jpg, hi_jpg, hi_len) == 0, "mist=0 + Off must be bit-exact pass-through!");
        }
        struct test_img dec = decode_verify_jpeg(out_jpg, olen, 0u);
        /* Measure halo zone just ABOVE y=64 MCU boundary (y=59..62, x=104..152) */
        double sy = 0.0, scb = 0.0, scr = 0.0;
        u32 cnt = 0u;
        for (u32 y = 59u; y <= 62u; y++) {
            for (u32 x = 104u; x < 152u; x++) {
                sy  += (double)dec.y[y * W + x];
                scb += (double)dec.cb[y * W + x];
                scr += (double)dec.cr[y * W + x];
                cnt++;
            }
        }
        mist_halo_y[m] = sy / (double)cnt;
        double mean_cb = scb / (double)cnt;
        double mean_cr = scr / (double)cnt;
        CHECK(fabs(mean_cb - 128.0) <= 3.0 && fabs(mean_cr - 128.0) <= 3.0,
              "Optical Mist mode %u must stay chroma-neutral on white light (Cb=%.2f Cr=%.2f)", m, mean_cb, mean_cr);

        /* Far dark region (y=4..20, x=4..40) must remain unpolluted! */
        double fy = 0.0;
        u32 fcnt = 0u;
        for (u32 y = 4u; y < 20u; y++)
            for (u32 x = 4u; x < 40u; x++) { fy += (double)dec.y[y * W + x]; fcnt++; }
        mist_far_y[m] = fy / (double)fcnt;
        CHECK(fabs(mist_far_y[m] - 36.0) <= 2.0, "mist %u far dark drifted to %.2f", m, mist_far_y[m]);
        img_free(&dec);
    }
    CHECK(mist_halo_y[1] > mist_halo_y[0] + 4.0,
          "Black Mist 1/8 must lift halo above Off (%.2f vs %.2f)", mist_halo_y[1], mist_halo_y[0]);
    CHECK(mist_halo_y[2] > mist_halo_y[1] + 4.0,
          "Black Mist 1/4 must lift halo above 1/8 (%.2f vs %.2f)", mist_halo_y[2], mist_halo_y[1]);
    CHECK(mist_halo_y[3] > mist_halo_y[2] + 4.0,
          "White Mist HDF must lift halo above Black 1/4 (%.2f vs %.2f)", mist_halo_y[3], mist_halo_y[2]);
    printf("      13A. Optical Mist HDF monotonic neutral cross-MCU bloom (Off=%.1f < 1/8=%.1f < 1/4=%.1f < HDF=%.1f): PASS!\n",
           mist_halo_y[0], mist_halo_y[1], mist_halo_y[2], mist_halo_y[3]);

    /* 13B. Fuji-style Color Chrome (Off / Weak / Strong):
     *      4 quadrants:
     *        TL: Neutral gray (Y=136, Cb=128, Cr=128)         -> MUST stay untouched!
     *        TR: Warm skin tone (Y=160, Cb=114, Cr=142)       -> sat2=392 <= 625 -> MUST stay untouched!
     *        BL: Deep Fuji blue sky (Y=140, Cb=204, Cr=106)   -> MUST deepen monotonically: Off > Weak > Strong!
     *        BR: Vivid crimson petal (Y=124, Cb=104, Cr=212)  -> MUST deepen monotonically: Off > Weak > Strong! */
    struct test_img cc = img_alloc(W, H_IMG, 3u);
    for (u32 y = 0u; y < H_IMG; y++) {
        for (u32 x = 0u; x < W; x++) {
            u32 idx = y * W + x;
            if (y < H_IMG / 2u && x < W / 2u) {
                cc.y[idx] = 136u; cc.cb[idx] = 128u; cc.cr[idx] = 128u;
            } else if (y < H_IMG / 2u) {
                cc.y[idx] = 160u; cc.cb[idx] = 114u; cc.cr[idx] = 142u;
            } else if (x < W / 2u) {
                cc.y[idx] = 140u; cc.cb[idx] = 204u; cc.cr[idx] = 106u;
            } else {
                cc.y[idx] = 124u; cc.cb[idx] = 104u; cc.cr[idx] = 212u;
            }
        }
    }
    u32 cc_len = encode_test_jpeg(ws, &cc, 2u, 1u, 2u, 0u, 0u, 1, hi_jpg, CAP);
    double y_gray[3], y_skin[3], y_blue[3], y_red[3];
    for (u32 ch = 0u; ch < 3u; ch++) {
        ws->grain_level = 0u;
        ws->grain_halation = 0u;
        ws->mist_mode = 0u;
        ws->color_chrome = (sfx_u8)ch;
        u32 olen = 0u;
        sfx_err_t er = sfx_process_jpeg(ws, hi_jpg, cc_len, NULL, 0u, out_jpg, CAP, &olen, SFX_MODE_OFF, 0x3329u + ch, NULL, NULL);
        CHECK(er == SFX_OK && olen > 0u, "color_chrome %u failed er=%d", ch, (int)er);
        struct test_img dec = decode_verify_jpeg(out_jpg, olen, 0u);
        double sg = 0, ss = 0, sb = 0, sr = 0;
        u32 cg = 0, cs = 0, cb = 0, cr = 0;
        for (u32 y = 16u; y < 64u; y++)
            for (u32 x = 16u; x < 112u; x++) { sg += dec.y[y * W + x]; cg++; }
        for (u32 y = 16u; y < 64u; y++)
            for (u32 x = 144u; x < 240u; x++) { ss += dec.y[y * W + x]; cs++; }
        for (u32 y = 96u; y < 144u; y++)
            for (u32 x = 16u; x < 112u; x++) { sb += dec.y[y * W + x]; cb++; }
        for (u32 y = 96u; y < 144u; y++)
            for (u32 x = 144u; x < 240u; x++) { sr += dec.y[y * W + x]; cr++; }
        y_gray[ch] = sg / (double)cg;
        y_skin[ch] = ss / (double)cs;
        y_blue[ch] = sb / (double)cb;
        y_red[ch]  = sr / (double)cr;
        img_free(&dec);
    }
    CHECK(fabs(y_gray[2] - y_gray[0]) <= 1.5 && fabs(y_skin[2] - y_skin[0]) <= 1.5,
          "Color Chrome must protect neutral gray (%.1f->%.1f) & skin tones (%.1f->%.1f)!",
          y_gray[0], y_gray[2], y_skin[0], y_skin[2]);
    CHECK(y_blue[0] - y_blue[1] >= 8.0 && y_blue[1] - y_blue[2] >= 6.0,
          "Color Chrome deep blue rolloff must be monotonic (Off=%.1f > Weak=%.1f > Strong=%.1f)",
          y_blue[0], y_blue[1], y_blue[2]);
    CHECK(y_red[0] - y_red[1] >= 8.0 && y_red[1] - y_red[2] >= 6.0,
          "Color Chrome deep red rolloff must be monotonic (Off=%.1f > Weak=%.1f > Strong=%.1f)",
          y_red[0], y_red[1], y_red[2]);
    printf("      13B. Color Chrome (Neutral %.1f->%.1f, Skin %.1f->%.1f untouched; Blue %.1f>%.1f>%.1f; Red %.1f>%.1f>%.1f): PASS!\n",
           y_gray[0], y_gray[2], y_skin[0], y_skin[2], y_blue[0], y_blue[1], y_blue[2], y_red[0], y_red[1], y_red[2]);

    /* 13C. Menu Rows 11 (Optical Mist alias 1001) & 12 (Color Chrome alias 298) non-destructive toggles,
     *      UXMB toasts, & full SOOC hook composition (Mode=Off + Black Mist 1/4 + Color Chrome Strong + Clean Copy)! */
    struct sfx_data *d = (struct sfx_data *)calloc(1, 0x1000);
    H.data = (u64)d;
    memset(&g_sfx_ux_bus, 0, sizeof(g_sfx_ux_bus));
    g_mock_sysmode = 2u; g_mock_rec_status = 0u;
    g_mock_roll = 1u; g_mock_cl = 5u; /* Fuji Classic Neg */

    CHECK(sfx_commit(1035u) == 1u && d->mode == SFX_MODE_GRAIN_FINE, "set base mode 35mm Fine");
    /* Cycle Row 11 (Optical Mist): 0->1->2->3->0 while preserving d->mode! */
    const char *exp_mt[4] = { "MIST * BLACK 1/8", "MIST * BLACK 1/4", "MIST * WHITE HDF", "MIST * OFF" };
    for (u32 step = 0u; step < 4u; step++) {
        CHECK(sfx_commit(SFX_ALIAS_MIST) == 1u, "mist toggle step %u", step);
        CHECK(d->mode == SFX_MODE_GRAIN_FINE, "Row 11 must preserve d->mode!");
        CHECK(d->mist_mode == ((step + 1u) % 4u), "mist_mode expected %u got %u", (step + 1u) % 4u, d->mist_mode);
        const struct ux_toast_slot *ts = sfx_latest_toast(&g_sfx_ux_bus);
        CHECK(ts && strcmp(ts->text, exp_mt[step]) == 0, "mist toast expected '%s' got '%s'", exp_mt[step], ts ? ts->text : "(null)");
    }
    /* Cycle Row 12 (Color Chrome): 0->1->2->0 while preserving d->mode! */
    const char *exp_ct[3] = { "CHROME * WEAK", "CHROME * STRONG", "CHROME * OFF" };
    for (u32 step = 0u; step < 3u; step++) {
        CHECK(sfx_commit(SFX_ALIAS_CHROME) == 1u, "chrome toggle step %u", step);
        CHECK(d->mode == SFX_MODE_GRAIN_FINE, "Row 12 must preserve d->mode!");
        CHECK(d->color_chrome == ((step + 1u) % 3u), "color_chrome expected %u got %u", (step + 1u) % 3u, d->color_chrome);
        const struct ux_toast_slot *ts = sfx_latest_toast(&g_sfx_ux_bus);
        CHECK(ts && strcmp(ts->text, exp_ct[step]) == 0, "chrome toast expected '%s' got '%s'", exp_ct[step], ts ? ts->text : "(null)");
    }

    /* Full Beat-Fuji SOOC shot with Mode=Off + Mist=Black 1/4 + Color Chrome=Strong + Clean Copy ON! */
    CHECK(sfx_commit(1034u) == 1u && d->mode == SFX_MODE_OFF, "set mode Off");
    CHECK(sfx_commit(SFX_ALIAS_MIST) == 1u && sfx_commit(SFX_ALIAS_MIST) == 1u && d->mist_mode == SFX_MIST_BLACK_1_4, "arm Black 1/4");
    CHECK(sfx_commit(SFX_ALIAS_CHROME) == 1u && sfx_commit(SFX_ALIAS_CHROME) == 1u && d->color_chrome == SFX_CHROME_STRONG, "arm Chrome Strong");
    CHECK(sfx_commit(SFX_ALIAS_CLEAN) == 1u && d->dual_save_clean == 1u, "arm Clean Copy");

    g_dmm[0].handle = 0xC01u; g_dmm[0].cap = CAP; g_dmm[0].buf = (u8 *)calloc(1, CAP);
    memcpy(g_dmm[0].buf, hi_jpg, cc_len);
    struct sfx_jpg_info ji;
    struct sfx_record_still_in rin;
    memset(&ji, 0, sizeof(ji)); memset(&rin, 0, sizeof(rin));
    rin.jpg0 = &ji;
    ji.main_jpg.mem_handle = 0xC01u;
    ji.main_jpg.valid_size = cc_len;
    g_clean_file_writes = 0u;
    int rs0 = g_record_still_calls;
    sfx_hook_record_still(&rin, NULL);
    CHECK(g_record_still_calls == rs0 + 1, "RecordStill called strictly once");
    CHECK(d->shots_processed == 1u && d->pass_thru_cnt == 0u && d->last_err == SFX_OK,
          "SOOC shot processed even with mode=Off when Mist+Chrome active!");
    CHECK(d->clean_saved_cnt == 1u && g_clean_file_writes == 1u && g_clean_file_len == cc_len &&
          memcmp(g_clean_file_buf, hi_jpg, cc_len) == 0,
          "Clean Copy preserved untouched original!");
    struct test_img dec_sooc = decode_verify_jpeg(g_dmm[0].buf, ji.main_jpg.valid_size, 0u);
    double blue_sooc = 0.0;
    for (u32 y = 96u; y < 144u; y++)
        for (u32 x = 16u; x < 112u; x++) blue_sooc += dec_sooc.y[y * W + x];
    blue_sooc /= (double)(48u * 96u);
    CHECK(y_blue[0] - blue_sooc >= 14.0, "Hook applied Color Chrome Strong on primary SOOC JPEG (%.1f -> %.1f)", y_blue[0], blue_sooc);
    printf("      13C. Menu Rows 11/12 toggles + UXMB toasts + Composable SOOC hook (Blue %.1f->%.1f + Clean Copy bit-exact): PASS!\n",
           y_blue[0], blue_sooc);

    ws->mist_mode = 0u; ws->color_chrome = 0u;
    img_free(&dec_sooc);
    free(g_clean_file_buf); g_clean_file_buf = NULL;
    free(g_dmm[0].buf); g_dmm[0].buf = NULL; g_dmm[0].handle = 0u;
    free(d); H.data = 0ULL;
    free(hi_jpg); free(out_jpg); img_free(&hi); img_free(&cc);
}

static int g_w40_fsys_scenario = 0;
static u32 g_w40_fsys_probes = 0u;
static u32 g_w40_fsys_nand_probes = 0u;
static u32 g_w40_fsys_mount_mask = 0u;

static int w40_mock_gdl(const char *dev) {
    g_w40_fsys_probes++;
    if (dev && strstr(dev, "nflash") != NULL) g_w40_fsys_nand_probes++;
    if (g_w40_fsys_scenario == 1) {
        if (dev && strcmp(dev, "/dev/mmca") == 0)  return 0;
        if (dev && strcmp(dev, "/dev/mmcaa") == 0) return 'A';
        return 0;
    }
    if (g_w40_fsys_scenario == 2) {
        if (dev && strcmp(dev, "/dev/mmcba") == 0) return 'b';
        return 0;
    }
    if (g_w40_fsys_scenario == 3) {
        if (dev && strcmp(dev, "/dev/nflasha15") == 0) return 'Z';
        return 0;
    }
    return 0;
}

static u32 w40_mock_gmd(void) { return g_w40_fsys_mount_mask; }

static void test_wave40_fsys_mmcaa_and_zero_nand(void) {
    g_w40_fsys_scenario = 1; g_w40_fsys_probes = 0u; g_w40_fsys_nand_probes = 0u;
    g_w40_fsys_mount_mask = (1u << ('A' - 'A'));
    CHECK(sfx_probe_sd_drive(w40_mock_gdl, w40_mock_gmd) == 'A' &&
          g_w40_fsys_probes == 4u && g_w40_fsys_nand_probes == 0u,
          "W40 /dev/mmca==0 & /dev/mmcaa=='A' must resolve 'A' cleanly (0 NAND probes)!");
    CHECK(sfx_probe_sd_drive(w40_mock_gdl, NULL) == 'A',
          "W40 optional Fsys_GetMountDrives==NULL must still resolve /dev/mmcaa -> 'A'!");
    g_w40_fsys_mount_mask = (1u << ('B' - 'A'));
    CHECK(sfx_probe_sd_drive(w40_mock_gdl, w40_mock_gmd) == 0,
          "W40 cross-check must reject 'A' when mount bit 'A' is 0!");

    g_w40_fsys_scenario = 2; g_w40_fsys_probes = 0u; g_w40_fsys_nand_probes = 0u;
    g_w40_fsys_mount_mask = (1u << ('B' - 'A'));
    CHECK(sfx_probe_sd_drive(w40_mock_gdl, w40_mock_gmd) == 'B' && g_w40_fsys_nand_probes == 0u,
          "W40 Slot 2 /dev/mmcba lowercase 'b' must resolve 'B'!");

    g_w40_fsys_scenario = 3; g_w40_fsys_probes = 0u; g_w40_fsys_nand_probes = 0u;
    g_w40_fsys_mount_mask = 0xFFFFFFFFu;
    CHECK(sfx_probe_sd_drive(w40_mock_gdl, w40_mock_gmd) == 0 &&
          g_w40_fsys_probes == 11u && g_w40_fsys_nand_probes == 0u,
          "W40 NAND-only (/dev/nflasha15 mounted) must fail closed (drv==0, 0 NAND probes!)");
    printf("      14. [Wave 40 #339] Ver. 2.01 /dev/mmcaa MBR-SDHC/SDXC probe + 0-NAND fail-closed: PASS!\n");
}

static u32 build_mock_exif_app1(u8 *dst, int le, u16 w, u16 h) {
    /* Build valid [FFD8][FFE1 APP1 Exif\0\0][TIFF II/MM + IFD0 (0x0100,0x0101,0x8769) + ExifIFD (0xA002,0xA003)] */
    u32 pos = 0u;
    dst[pos++] = 0xFFu; dst[pos++] = 0xD8u;
    dst[pos++] = 0xFFu; dst[pos++] = 0xE1u;
    u32 tiff_sz = 8u + (2u + 3u * 12u + 4u) + (2u + 2u * 12u + 4u); /* 8 + 42 + 30 = 80 B */
    u32 slen = 2u + 6u + tiff_sz;
    dst[pos++] = (u8)(slen >> 8); dst[pos++] = (u8)(slen & 0xFFu);
    memcpy(dst + pos, "Exif\0\0", 6); pos += 6u;
    u8 *t = dst + pos;
    memset(t, 0, tiff_sz);
    if (le) { t[0]='I'; t[1]='I'; t[2]=0x2Au; t[3]=0u; t[4]=8u; } else { t[0]='M'; t[1]='M'; t[2]=0u; t[3]=0x2Au; t[7]=8u; }
    #define W16(o,v) do { if (le) { t[o]=(u8)(v); t[(o)+1]=(u8)((v)>>8); } else { t[o]=(u8)((v)>>8); t[(o)+1]=(u8)(v); } } while(0)
    #define W32(o,v) do { if (le) { t[o]=(u8)(v); t[(o)+1]=(u8)((v)>>8); t[(o)+2]=(u8)((v)>>16); t[(o)+3]=(u8)((v)>>24); } \
                          else    { t[o]=(u8)((v)>>24); t[(o)+1]=(u8)((v)>>16); t[(o)+2]=(u8)((v)>>8); t[(o)+3]=(u8)(v); } } while(0)
    /* IFD0 @ 8: 3 entries */
    W16(8, 3u);
    W16(10, 0x0100u); W16(12, 3u); W32(14, 1u); W16(18, w);
    W16(22, 0x0101u); W16(24, 3u); W32(26, 1u); W16(30, h);
    W16(34, 0x8769u); W16(36, 4u); W32(38, 1u); W32(42, 50u);
    /* ExifIFD @ 50: 2 entries */
    W16(50, 2u);
    W16(52, 0xA002u); W16(54, 4u); W32(56, 1u); W32(60, w);
    W16(64, 0xA003u); W16(66, 4u); W32(68, 1u); W32(72, h);
    #undef W16
    #undef W32
    return pos + tiff_sz;
}

static void read_mock_exif_heights(const u8 *buf, int le, u16 *out_0101, u32 *out_a003) {
    const u8 *t = buf + 12u;
    if (le) {
        *out_0101 = (u16)((u32)t[30] | ((u32)t[31] << 8));
        *out_a003 = (u32)t[72] | ((u32)t[73] << 8) | ((u32)t[74] << 16) | ((u32)t[75] << 24);
    } else {
        *out_0101 = (u16)(((u32)t[30] << 8) | (u32)t[31]);
        *out_a003 = ((u32)t[72] << 24) | ((u32)t[73] << 16) | ((u32)t[74] << 8) | (u32)t[75];
    }
}

static void test_wave46_anamorphic_stills_desqueeze_all_ratios(struct sfx_workspace *ws) {
    printf("[15/15] Testing Wave 46 Anamorphic Stills Instant De-Squeezed JPEG Export (1.33x..2.0x + Double Exp + Live Comp + EXIF)...\n");
    /* 1. Exact 33 MP (7008x4672) 16-px MCU-aligned height verification across all 5 ratios */
    static const u16 k_exp_33mp[5] = { 3504u, 3104u, 2912u, 2592u, 2336u };
    for (u8 st = 1u; st <= 5u; st++) {
        u16 gh = sfx_anam_desq_height(4672u, st);
        CHECK(gh == k_exp_33mp[st - 1u] && (gh & 15u) == 0u,
              "33MP dsq=%u got %u expected %u", (unsigned)st, (unsigned)gh, (unsigned)k_exp_33mp[st - 1u]);
    }
    CHECK(sfx_anam_desq_height(4672u, 0u) == 4672u && sfx_anam_desq_height(4672u, 6u) == 4672u,
          "non-horizontal dsq must preserve height");

    /* 2. Direct codec verification across ALL 5 squeeze ratios: exact cropped SOF0 dims, 1:1 circle, 0 matte bars, EXIF sync! */
    const u16 W = 320u, H_IMG = 240u;
    u8 *in_jpg  = (u8 *)malloc(1024 * 1024);
    u8 *out_jpg = (u8 *)malloc(1024 * 1024);
    struct { u8 st; u16 exp_h; int rx, ry; } cases[5] = {
        { 1u, 176u, 36, 49 }, /* 1.33x: 240->176 (scale 0.7333), 49*0.7333=36 -> 1:1 circle */
        { 2u, 160u, 36, 54 }, /* 1.5x : 240->160 (scale 0.6667), 54*0.6667=36 -> 1:1 circle */
        { 3u, 144u, 36, 60 }, /* 1.6x : 240->144 (scale 0.6000), 60*0.6000=36 -> 1:1 circle */
        { 4u, 128u, 36, 68 }, /* 1.8x : 240->128 (scale 0.5333), 68*0.5333=36 -> 1:1 circle */
        { 5u, 112u, 36, 77 }, /* 2.0x : 240->112 (scale 0.4667), 77*0.4667=36 -> 1:1 circle */
    };
    for (int ci = 0; ci < 5; ci++) {
        struct test_img src = img_alloc(W, H_IMG, 3u);
        for (u32 y = 0; y < H_IMG; y++) {
            for (u32 x = 0; x < W; x++) {
                double nx = ((double)x - 160.0) / (double)cases[ci].rx;
                double ny = ((double)y - 120.0) / (double)cases[ci].ry;
                src.y[y * W + x] = (nx * nx + ny * ny <= 1.0) ? 220u : 90u;
            }
        }
        u32 in_len = encode_test_jpeg(ws, &src, 2u, 1u, 2u, 0u, 0u, 0, in_jpg, 1024 * 1024);
        /* Test EXIF patcher on both II (ci even) and MM (ci odd) APP1 segments */
        u8 exif_buf[128];
        u32 exif_len = build_mock_exif_app1(exif_buf, (ci & 1) == 0, W, H_IMG);
        u8 *with_exif = (u8 *)malloc(in_len + exif_len);
        memcpy(with_exif, exif_buf, exif_len);
        memcpy(with_exif + exif_len, in_jpg + 2u, in_len - 2u);
        u32 we_len = exif_len + in_len - 2u;

        ws->dsq_state = cases[ci].st;
        u16 ow = 0u, oh = 0u; u32 out_len = 0u;
        CHECK(sfx_process_jpeg(ws, with_exif, we_len, NULL, 0u, out_jpg, 1024 * 1024, &out_len,
                               SFX_MODE_OFF, 0u, &ow, &oh) == SFX_OK,
              "dsq_state=%u failed", (unsigned)cases[ci].st);
        CHECK(ow == W && oh == cases[ci].exp_h && (oh & 15u) == 0u,
              "dsq_state=%u dims %ux%u != %ux%u", (unsigned)cases[ci].st, ow, oh, W, cases[ci].exp_h);
        u16 e0101 = 0u; u32 ea003 = 0u;
        read_mock_exif_heights(out_jpg, (ci & 1) == 0, &e0101, &ea003);
        CHECK(e0101 == cases[ci].exp_h && ea003 == cases[ci].exp_h,
              "dsq=%u EXIF height mismatch: 0x0101=%u 0xA003=%u exp=%u",
              (unsigned)cases[ci].st, e0101, ea003, cases[ci].exp_h);
        struct test_img dec = decode_verify_jpeg(out_jpg, out_len, 0u);
        CHECK(dec.w == W && dec.h == cases[ci].exp_h, "decoded SOF0 mismatch");
        /* Edge rows MUST contain real background (Y~90), NOT black letterbox bars! */
        CHECK(dec.y[2u * W + 16u] >= 75u && dec.y[(dec.h - 3u) * W + 16u] >= 75u,
              "unexpected black letterbox bar in true de-squeeze mode!");
        u32 cy = dec.h / 2u;
        int x_min = W, x_max = 0, y_min = dec.h, y_max = 0;
        for (int x = 0; x < (int)W; x++) if (dec.y[cy * W + (u32)x] > 155u) { if (x < x_min) x_min = x; if (x > x_max) x_max = x; }
        for (int y = 0; y < (int)dec.h; y++) if (dec.y[(u32)y * W + 160u] > 155u) { if (y < y_min) y_min = y; if (y > y_max) y_max = y; }
        int dx = x_max - x_min + 1, dy = y_max - y_min + 1;
        CHECK(abs(dx - dy) <= 4, "dsq=%u circle skew dx=%d dy=%d", (unsigned)cases[ci].st, dx, dy);
        printf("      dsq=%u -> %ux%u (MCU16, 0 bars, EXIF synced, circle %dx%d): PASS\n",
               (unsigned)cases[ci].st, dec.w, dec.h, dx, dy);
        free(with_exif); img_free(&dec); img_free(&src);
    }
    ws->dsq_state = 0u;

    /* 3. Hook-level BIONZ XR headerless + exif_src + Clean Copy + Anamorphic Double Exposure + Live Composite! */
    struct sfx_data *d = (struct sfx_data *)calloc(1, 0x1000);
    H.data = (u64)d; g_mock_sysmode = 2u; g_mock_rec_status = 0u; g_mock_roll = 0u; g_mock_cl = 0u;
    g_mock_dsq_state = 3u; /* 1.6x horizontal anamorphic */
    g_clean_file_writes = 0u; d->dual_save_clean = 1u;

    u32 cap_m = 512u * 1024u, cap_s = 256u * 1024u, cap_t = 64u * 1024u, cap_e = 4096u;
    g_dmm[0].handle = 0xE01u; g_dmm[0].buf = (u8 *)malloc(cap_m); g_dmm[0].cap = cap_m;
    g_dmm[1].handle = 0xE02u; g_dmm[1].buf = (u8 *)malloc(cap_s); g_dmm[1].cap = cap_s;
    g_dmm[2].handle = 0xE03u; g_dmm[2].buf = (u8 *)malloc(cap_t); g_dmm[2].cap = cap_t;
    g_dmm[3].handle = 0xE04u; g_dmm[3].buf = (u8 *)malloc(cap_e); g_dmm[3].cap = cap_e;
    /* 4 DMM slots armed */

    /* 3a. Standalone Mode=Off + dsq=1.6x (headerless main_jpg + 0xa4 scn + thm + separate exif_src + Clean Copy) */
    struct test_img f1 = img_alloc(W, H_IMG, 3u), f2 = img_alloc(W, H_IMG, 3u), f3 = img_alloc(W, H_IMG, 3u);
    struct test_img s1 = img_alloc(160u, 120u, 3u), t1 = img_alloc(80u, 64u, 3u);
    for (u32 y = 0; y < H_IMG; y++) for (u32 x = 0; x < W; x++) {
        f1.y[y*W+x] = (x < 100u) ? 230u : 40u;
        f2.y[y*W+x] = (x > 220u) ? 230u : 40u;
        f3.y[y*W+x] = (x >= 130u && x <= 190u) ? 230u : 40u;
    }
    u32 raw_len = encode_test_jpeg(ws, &f1, 2u, 1u, 2u, 0u, 0u, 0, in_jpg, 1024 * 1024);
    /* Strip SOI to simulate BIONZ XR headerless FFDB main_jpg + separate exif_src */
    u32 ffdb_off = 2u;
    while (ffdb_off + 2u < raw_len && !(in_jpg[ffdb_off] == 0xFFu && in_jpg[ffdb_off+1u] == 0xDBu)) ffdb_off++;
    u32 main_sz = raw_len - ffdb_off;
    memcpy(g_dmm[0].buf, in_jpg + ffdb_off, main_sz);
    u32 scn_sz = encode_test_jpeg(ws, &s1, 2u, 1u, 2u, 0u, 0xa4u, 0, g_dmm[1].buf, cap_s);
    u32 thm_sz = encode_test_jpeg(ws, &t1, 2u, 1u, 2u, 0u, 0u, 0, g_dmm[2].buf, cap_t);
    u32 ex_sz  = build_mock_exif_app1(g_dmm[3].buf, 1, W, H_IMG);
    struct sfx_jpg_info ji; memset(&ji, 0, sizeof(ji));
    ji.exif_src.mem_handle = 0xE04u; ji.exif_src.valid_size = ex_sz;
    ji.main_jpg.mem_handle = 0xE01u; ji.main_jpg.valid_size = main_sz;
    ji.screen_nail.mem_handle = 0xE02u; ji.screen_nail.valid_size = scn_sz;
    ji.thum_jpg.mem_handle = 0xE03u; ji.thum_jpg.valid_size = thm_sz;
    struct sfx_record_still_in rin; memset(&rin, 0, sizeof(rin)); rin.jpg0 = &ji;
    CHECK(sfx_hook_record_still(&rin, NULL) == 0u && d->last_err == (u32)SFX_OK, "standalone 1.6x hook failed");
    CHECK(d->last_wh == (((u32)W << 16) | 144u), "standalone 1.6x last_wh mismatch: 0x%x", d->last_wh);
    u16 e01 = 0u; u32 ea3 = 0u;
    read_mock_exif_heights(g_dmm[3].buf, 1, &e01, &ea3);
    CHECK(e01 == 144u && ea3 == 144u, "separate exif_src not synced to 144: %u/%u", e01, ea3);
    CHECK(g_clean_file_writes == 1u && g_clean_file_len == ex_sz + main_sz, "clean copy missing");
    u16 ce01 = 0u; u32 cea3 = 0u;
    read_mock_exif_heights(g_clean_file_buf, 1, &ce01, &cea3);
    CHECK(ce01 == H_IMG && cea3 == H_IMG, "clean copy EXIF must stay original 240!");
    struct test_img d_scn = decode_verify_jpeg(g_dmm[1].buf, ji.screen_nail.valid_size, 0xa4u);
    struct test_img d_thm = decode_verify_jpeg(g_dmm[2].buf, ji.thum_jpg.valid_size, 0u);
    CHECK(d_scn.w == 160u && d_scn.h == 64u && d_thm.w == 80u && d_thm.h == 32u,
          "scn/thm 1.6x dims wrong: %ux%u / %ux%u", d_scn.w, d_scn.h, d_thm.w, d_thm.h);
    img_free(&d_scn); img_free(&d_thm);

    /* 3b. Anamorphic 1.6x Double Exposure (Shot 1 de-squeezed SD + full-res armed -> Shot 2 single-pass blend+desq!) */
    d->dual_save_clean = 0u;
    CHECK(sfx_commit(1527u) == 1u && d->mode == (u32)SFX_MODE_DOUBLE_EXP, "select Double Exp failed");
    ji.main_jpg.valid_size = encode_test_jpeg(ws, &f1, 2u, 1u, 2u, 0u, 0u, 0, g_dmm[0].buf, cap_m);
    ji.screen_nail.valid_size = encode_test_jpeg(ws, &s1, 2u, 1u, 2u, 0u, 0xa4u, 0, g_dmm[1].buf, cap_s);
    ji.thum_jpg.valid_size = encode_test_jpeg(ws, &t1, 2u, 1u, 2u, 0u, 0u, 0, g_dmm[2].buf, cap_t);
    ji.exif_src.valid_size = build_mock_exif_app1(g_dmm[3].buf, 1, W, H_IMG);
    CHECK(sfx_hook_record_still(&rin, NULL) == 0u && d->double_exp_armed == 1u && d->dexp_main_h == H_IMG,
          "Anam Double Exp Shot 1 failed: armed=%u dexp_h=%u", d->double_exp_armed, d->dexp_main_h);
    struct test_img de1 = decode_verify_jpeg(g_dmm[0].buf, ji.main_jpg.valid_size, 0u);
    CHECK(de1.w == W && de1.h == 144u, "Anam Double Exp Shot 1 SD copy not 320x144: %ux%u", de1.w, de1.h);
    img_free(&de1);
    /* Shot 2 */
    ji.main_jpg.valid_size = encode_test_jpeg(ws, &f2, 2u, 1u, 2u, 0u, 0u, 0, g_dmm[0].buf, cap_m);
    ji.screen_nail.valid_size = encode_test_jpeg(ws, &s1, 2u, 1u, 2u, 0u, 0xa4u, 0, g_dmm[1].buf, cap_s);
    ji.thum_jpg.valid_size = encode_test_jpeg(ws, &t1, 2u, 1u, 2u, 0u, 0u, 0, g_dmm[2].buf, cap_t);
    ji.exif_src.valid_size = build_mock_exif_app1(g_dmm[3].buf, 1, W, H_IMG);
    CHECK(sfx_hook_record_still(&rin, NULL) == 0u && d->last_err == (u32)SFX_OK && d->double_exp_armed == 0u,
          "Anam Double Exp Shot 2 failed: err=%u armed=%u", d->last_err, d->double_exp_armed);
    struct test_img de2 = decode_verify_jpeg(g_dmm[0].buf, ji.main_jpg.valid_size, 0u);
    CHECK(de2.w == W && de2.h == 144u, "Anam Double Exp Shot 2 dims wrong: %ux%u", de2.w, de2.h);
    /* Both left stripe (Frame 1) and right stripe (Frame 2) must be bright (>120) while center stays dark (<75)! */
    CHECK(de2.y[72u * W + 40u] > 120u && de2.y[72u * W + 280u] > 120u && de2.y[72u * W + 160u] < 75u,
          "Anam Double Exp blend wrong: L=%u C=%u R=%u",
          de2.y[72u*W+40u], de2.y[72u*W+160u], de2.y[72u*W+280u]);
    img_free(&de2);

    /* 3c. Anamorphic 1.5x Live Composite (3 shots -> MAX-LUMA across all 3 de-squeezed 320x160 shots!) */
    g_mock_dsq_state = 2u; /* 1.5x -> 320x160 */
    CHECK(sfx_commit(997u) == 1u && d->mode == (u32)SFX_MODE_LIVE_COMP, "select Live Comp failed");
    struct test_img *lc_frames[3] = { &f1, &f2, &f3 };
    for (u32 sh = 0u; sh < 3u; sh++) {
        ji.main_jpg.valid_size = encode_test_jpeg(ws, lc_frames[sh], 2u, 1u, 2u, 0u, 0u, 0, g_dmm[0].buf, cap_m);
        ji.screen_nail.valid_size = encode_test_jpeg(ws, &s1, 2u, 1u, 2u, 0u, 0xa4u, 0, g_dmm[1].buf, cap_s);
        ji.thum_jpg.valid_size = encode_test_jpeg(ws, &t1, 2u, 1u, 2u, 0u, 0u, 0, g_dmm[2].buf, cap_t);
        CHECK(sfx_hook_record_still(&rin, NULL) == 0u && d->last_err == (u32)SFX_OK && d->double_exp_armed == sh + 1u,
              "Anam Live Comp shot %u failed: err=%u armed=%u", sh + 1u, d->last_err, d->double_exp_armed);
    }
    struct test_img lc3 = decode_verify_jpeg(g_dmm[0].buf, ji.main_jpg.valid_size, 0u);
    CHECK(lc3.w == W && lc3.h == 160u, "Anam Live Comp dims wrong: %ux%u", lc3.w, lc3.h);
    CHECK(lc3.y[80u * W + 40u] > 200u && lc3.y[80u * W + 160u] > 200u && lc3.y[80u * W + 280u] > 200u,
          "Anam Live Comp 3-shot MAX-LUMA wrong: L=%u C=%u R=%u",
          lc3.y[80u*W+40u], lc3.y[80u*W+160u], lc3.y[80u*W+280u]);
    img_free(&lc3);
    CHECK(sfx_commit(1034u) == 1u && d->double_exp_armed == 0u && d->mmap_active == 0u, "disarm leak!");

    g_mock_dsq_state = 0u;
    free(g_dmm[0].buf); free(g_dmm[1].buf); free(g_dmm[2].buf); free(g_dmm[3].buf);
    memset(g_dmm, 0, sizeof(g_dmm));
    free(d); H.data = 0ULL; free(in_jpg); free(out_jpg);
    img_free(&f1); img_free(&f2); img_free(&f3); img_free(&s1); img_free(&t1);
    printf("      15. [Wave 46] Anamorphic Stills Instant De-Squeezed JPEG Export (1.33x..2.0x + Double Exp + Live Comp + EXIF): PASS!\n");
}

int main(int argc, char **argv) {
    const char *libmpr_path = (argc > 1) ? argv[1] : NULL;
    printf("=== stills_fx_c2_v1 Pure-C Host Verification Suite (Wave 25 [P2-03]) ===\n");
    printf("    sizeof(sfx_workspace) = %zu B (%.2f MB)\n",
           sizeof(struct sfx_workspace), (double)sizeof(struct sfx_workspace) / (1024.0 * 1024.0));
    printf("    sizeof(sfx_data)      = %zu B (<= 4096 B data page)\n",
           sizeof(struct sfx_data));

    struct sfx_workspace *ws = (struct sfx_workspace *)sfx_host_aligned_calloc(4096u, sizeof(*ws));
    CHECK(ws != NULL, "workspace alloc failed");

    test_codec_formats_and_prefixes(ws);
    test_grain_statistics_and_midtone_curve(ws);
    test_800t_highlight_halation(ws);
    test_anamorphic_desqueeze(ws);
    test_block_double_exposure_and_lifecycle(ws);
    test_hook_safety_bounds_and_passthrough(ws);
    test_sony_bionz_xr_headerless_multi_mb_and_mpf(ws, libmpr_path);
    test_quadcore_bitexact_and_fault_injection(ws);
    test_wave17_live_composite_and_gallery_frame(ws);
    test_wave19_perf_and_safety_fixes(ws);
    test_wave24_per_stock_grain_and_clean_copy(ws);
    test_wave25_p2_03_burst_retry_deferred_disarm_and_toasts(ws);
    test_wave33_2_optical_mist_hdf_and_color_chrome(ws);
    test_wave40_fsys_mmcaa_and_zero_nand();
    test_wave46_anamorphic_stills_desqueeze_all_ratios(ws);

    sfx_host_aligned_free(ws);
    CHECK(g_live_mmaps == 0 && g_live_mmap_bytes == 0ULL && g_mt_live_threads == 0,
          "final leak check failed: live_mmaps=%d bytes=%llu live_threads=%d",
          g_live_mmaps, (unsigned long long)g_live_mmap_bytes, (int)g_mt_live_threads);
    printf("=== ALL 15/15 STILLS FX HOST TEST SUITES PASSED (peak transient mmap = %.2f MB, 0 leaks) ===\n",
           (double)g_peak_mmap_bytes / (1024.0 * 1024.0));
    return 0;
}
