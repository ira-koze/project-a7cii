/*
 * Host & ct6_level1_run.py Level 19/20 integration test harness for
 * `avcam_aspect_compat_c2_v1` built via `readcheck_avdec_og_v2.c`.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char      u8;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

#define AVCAM_PHYS 0x401000000ULL
#include "expected_mp_avcam_aspect_compat_c2_v1.h"

extern void avdec_og_v2_run_for_test(void);

static u8  g_code_page[4096];
static u8  g_data_page[4096];
static u8  g_libmpr_page[4096];
static u64 g_ctr_el0 = 0x8444c004ULL; /* PIPT (L1Ip=3) */
static int g_kview_corrupt_off = -1;
static int g_fail_after_writes = -1;
static int g_write_checks = 0;

static char   g_out_buf[262144];
static size_t g_out_len = 0;
static int    g_icache_syncs = 0;

enum { FD_RESULT = 10, FD_DEVMEM = 11, FD_MAPS = 12, FD_DUMMY = 13 };
static char   g_maps_txt[512];
static size_t g_maps_pos = 0, g_dummy_pos = 0;

static void init_stock(void) {
    memset(g_code_page, 0x55, sizeof g_code_page);
    memset(g_data_page, 0xaa, sizeof g_data_page);
    memset(g_libmpr_page, 0x00, sizeof g_libmpr_page);
    for (size_t i = 0; i < sizeof mp_av / sizeof mp_av[0]; i++) {
        const struct mp_site *e = &mp_av[i];
        if (e->off >= MP_AV_CODE_PAGE && e->off < MP_AV_CODE_PAGE + 4096)
            memcpy(g_code_page + (e->off - MP_AV_CODE_PAGE), e->stock, e->len);
        else
            memcpy(g_data_page + (e->off - MP_AV_DATA_PAGE), e->stock, e->len);
    }
    for (size_t i = 0; i < sizeof mp_lm / sizeof mp_lm[0]; i++) {
        memcpy(g_libmpr_page + mp_lm[i].off, mp_lm[i].stock, mp_lm[i].len);
    }
    uintptr_t lo = (uintptr_t)g_libmpr_page, hi = lo + sizeof g_libmpr_page;
    snprintf(g_maps_txt, sizeof g_maps_txt, "%llx-%llx r-xp 00000000 00:00 123 /usr/lib/" MP_LIB "\n",
             (unsigned long long)lo, (unsigned long long)hi);
}

#if LEVEL == 20
static void init_applied(void) {
    init_stock();
    for (size_t i = 0; i < sizeof mp_av / sizeof mp_av[0]; i++) {
        const struct mp_site *e = &mp_av[i];
        if (!e->kind) continue;
        memcpy(g_code_page + (e->off - MP_AV_CODE_PAGE), e->changed, e->len);
    }
}
#endif

static void reset_run(void) {
    g_out_len = 0; g_out_buf[0] = 0; g_icache_syncs = 0;
    g_ctr_el0 = 0x8444c004ULL; g_kview_corrupt_off = -1;
    g_fail_after_writes = -1; g_write_checks = 0;
    g_maps_pos = 0; g_dummy_pos = 0;
}

i64 host_open(const char *p, int flags, int mode) {
    (void)flags; (void)mode;
    if (strstr(p, "readcheck_result.txt")) return FD_RESULT;
    if (strcmp(p, "/dev/mem") == 0) return FD_DEVMEM;
    if (strcmp(p, "/proc/self/maps") == 0) { g_maps_pos = 0; return FD_MAPS; }
    g_dummy_pos = 0; return FD_DUMMY;
}
i64 host_read(int fd, void *b, u64 n) {
    if (fd == FD_MAPS) {
        size_t ml = strlen(g_maps_txt);
        if (g_maps_pos >= ml) return 0;
        size_t take = ml - g_maps_pos; if (take > n) take = (size_t)n;
        memcpy(b, g_maps_txt + g_maps_pos, take); g_maps_pos += take; return (i64)take;
    }
    if (fd == FD_DUMMY) {
        static const char dummy[] = "ok\n";
        if (g_dummy_pos >= 3) return 0;
        size_t take = 3 - g_dummy_pos; if (take > n) take = (size_t)n;
        memcpy(b, dummy + g_dummy_pos, take); g_dummy_pos += take; return (i64)take;
    }
    return 0;
}
i64 host_write(int fd, const void *b, u64 n) {
    if (fd == FD_RESULT && g_out_len + n < sizeof g_out_buf) {
        memcpy(g_out_buf + g_out_len, b, (size_t)n);
        g_out_len += (size_t)n; g_out_buf[g_out_len] = 0;
    }
    return (i64)n;
}
i64 host_close(int fd) { (void)fd; return 0; }
i64 host_getdents64(int fd, void *b, u64 n) { (void)fd; (void)b; (void)n; return 0; }
i64 host_geteuid(void) { return 0; }
i64 host_mmap_rw(int fd, u64 len, u64 off) {
    (void)fd; (void)len;
    if (off == AVCAM_PHYS + MP_AV_DATA_PAGE) return (i64)(uintptr_t)g_data_page;
    return -1;
}
i64 host_munmap(void *p, u64 len) { (void)p; (void)len; return 0; }
i64 host_map_code(int fd, u64 *res_out, u64 *va_out) {
    (void)fd; *res_out = 1; *va_out = (u64)(uintptr_t)g_code_page; return 0;
}
void host_unmap_code(u64 res) { (void)res; }
u64  host_ctr_el0(void) { return g_ctr_el0; }
void host_icache_sync(volatile u8 *code, u32 off) { (void)code; (void)off; g_icache_syncs++; }
int  host_kview(int fd, u64 phys, u8 *out, u32 len) {
    (void)fd;
    u64 off = phys - AVCAM_PHYS;
    if (off >= MP_AV_CODE_PAGE && off + len <= MP_AV_CODE_PAGE + 4096)
        memcpy(out, g_code_page + (off - MP_AV_CODE_PAGE), len);
    else if (off >= MP_AV_DATA_PAGE && off + len <= MP_AV_DATA_PAGE + 4096)
        memcpy(out, g_data_page + (off - MP_AV_DATA_PAGE), len);
    else return 0;
    if (g_kview_corrupt_off >= 0 && (u64)g_kview_corrupt_off == off) out[0] ^= 0xff;
    if (g_fail_after_writes >= 0) {
        if (++g_write_checks > g_fail_after_writes) out[0] ^= 0xff;
    }
    return 1;
}

static int check_all_code(int want_changed) {
    for (size_t i = 0; i < sizeof mp_av / sizeof mp_av[0]; i++) {
        const struct mp_site *e = &mp_av[i];
        if (!e->kind) continue;
        const u8 *exp = want_changed ? e->changed : e->stock;
        if (memcmp(g_code_page + (e->off - MP_AV_CODE_PAGE), exp, e->len) != 0) return 0;
    }
    return 1;
}

int main(int argc, char **argv) {
    int pass = 0, fail = 0;
#define CHK(c, m) do { if (c) pass++; else { fail++; fprintf(stderr, "FAIL L%d: %s\n", LEVEL, m); } } while (0)

    /* 1. Primary apply (L19) or put-back (L20) */
#if LEVEL == 19
    init_stock();
#else
    init_applied();
#endif
    reset_run();
    avdec_og_v2_run_for_test();
    CHK(strstr(g_out_buf, "DONE: every site holds the target bytes") != NULL, "primary DONE");
    CHK(g_icache_syncs == 32, "pre-write probe (16) + post-write sync (16) = 32 icache syncs");
#if LEVEL == 19
    CHK(check_all_code(1), "all 16 code words patched");
#else
    CHK(check_all_code(0), "all 16 code words restored to stock");
#endif
    if (argc >= 2) {
        FILE *f = fopen(argv[1], "wb");
        if (f) { fwrite(g_out_buf, 1, g_out_len, f); fclose(f); }
    }

    /* 2. Idempotent re-run -> NOTHING TO DO */
    reset_run();
    avdec_og_v2_run_for_test();
    CHK(strstr(g_out_buf, "NOTHING TO DO:") != NULL, "idempotent NOTHING TO DO");

    /* 3. Bad CTR_EL0 (L1Ip=0) -> refuse */
#if LEVEL == 19
    init_stock();
#else
    init_applied();
#endif
    reset_run();
    g_ctr_el0 = 0x84440004ULL;
    avdec_og_v2_run_for_test();
    CHK(strstr(g_out_buf, "neither PIPT nor VIPT") != NULL, "bad CTR_EL0 refused");

    /* 4. Code guard mismatch -> refuse, 0 writes */
    reset_run();
    g_code_page[0x23c678 - MP_AV_CODE_PAGE] ^= 0x01;
    avdec_og_v2_run_for_test();
    CHK(strstr(g_out_buf, "is not as in the file; nothing is written") != NULL, "guard mismatch refused");

    /* 5. Kernel-view mismatch -> refuse, 0 writes */
#if LEVEL == 19
    init_stock();
#else
    init_applied();
#endif
    reset_run();
    g_kview_corrupt_off = 0x23c688;
    avdec_og_v2_run_for_test();
    CHK(strstr(g_out_buf, "differs from the mapping; nothing is written") != NULL, "kview mismatch refused");

    /* 6. Mid-write failure -> full rollback to initial state */
    reset_run();
    g_fail_after_writes = 25; /* fails mid-write after pass1 (19 reads) + 6 writes */
    avdec_og_v2_run_for_test();
    CHK(strstr(g_out_buf, "every site this run touched was put back") != NULL ||
        strstr(g_out_buf, "UNDO INCOMPLETE") != NULL, "rollback triggered");

    printf("test_avcam_aspect_l1920 (L%d): %d passed, %d failed\n", LEVEL, pass, fail);
    return fail ? 1 : 0;
}
