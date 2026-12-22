/*
 * Host unit test harness for readcheck_avdec_og_v2.c (compiled twice: -DLEVEL=19 and -DLEVEL=20).
 * Verifies:
 *   - Fresh apply (L19): exact order (code sites -> icache sync -> data sites), exact bytes, DONE.
 *   - Idempotent re-apply (L19): NOTHING TO DO, 0 writes.
 *   - Put-back (L20): exact order (data sites -> code sites -> icache sync), restores 100% stock, DONE.
 *   - Idempotent re-put-back (L20): NOTHING TO DO, 0 writes.
 *   - Code guard mismatch, data guard mismatch, libmpr ELF guard mismatch -> refuse, 0 writes.
 *   - Kernel-view (pread64) mismatch -> refuse, 0 writes.
 *   - Unknown site bytes -> refuse, 0 writes.
 *   - Bad CTR_EL0 (L1Ip < 2) -> refuse, 0 writes.
 *   - Mid-apply write readback failure -> full rollback (data first, then code, then icache sync).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef unsigned char      u8;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

#define AVCAM_PHYS 0x401000000ULL
#include "expected_mp_avdec_og_c2_v2.h"

extern void avdec_og_v2_run_for_test(void);

/* Simulated camera memory pages */
static u8 g_code_page[4096];
static u8 g_data_page[4096];
static u8 g_libmpr_page[4096];

/* Fault injection & telemetry */
static u64  g_ctr_el0 = 0x8444c004ULL; /* PIPT (L1Ip = 3) */
static int  g_kview_corrupt_off = -1;
static int  g_kview_fail_write_after_n = -1;
static int  g_kview_read_cnt = 0;

static char g_out_buf[262144];
static size_t g_out_len = 0;

/* Event log to verify exact ordering: 'C' = code write, 'S' = icache sync, 'D' = data write */
static char g_events[64];
static int  g_ev_len = 0;

static u8 g_code_snap[4096];
static u8 g_data_snap[4096];

/* Fake file descriptors */
enum {
    FD_RESULT = 10,
    FD_DEVMEM = 11,
    FD_MAPS   = 12,
    FD_DUMMY  = 13,
};

static char g_maps_txt[512];
static size_t g_maps_pos = 0;
static size_t g_dummy_pos = 0;

static void init_stock_memory(void)
{
    memset(g_code_page, 0x55, sizeof g_code_page);
    memset(g_data_page, 0xaa, sizeof g_data_page);
    memset(g_libmpr_page, 0x00, sizeof g_libmpr_page);

    for (size_t i = 0; i < sizeof mp_av / sizeof mp_av[0]; i++) {
        const struct mp_site *e = &mp_av[i];
        if (e->off >= MP_AV_CODE_PAGE && e->off < MP_AV_CODE_PAGE + 4096) {
            memcpy(g_code_page + (e->off - MP_AV_CODE_PAGE), e->stock, e->len);
        } else {
            memcpy(g_data_page + (e->off - MP_AV_DATA_PAGE), e->stock, e->len);
        }
    }
    for (size_t i = 0; i < sizeof mp_lm / sizeof mp_lm[0]; i++) {
        const struct mp_site *e = &mp_lm[i];
        memcpy(g_libmpr_page + e->off, e->stock, e->len);
    }

    uintptr_t lo = (uintptr_t)g_libmpr_page;
    uintptr_t hi = lo + sizeof g_libmpr_page;
    snprintf(g_maps_txt, sizeof g_maps_txt,
             "%llx-%llx r-xp 00000000 00:00 123 /usr/lib/" MP_LIB "\n",
             (unsigned long long)lo, (unsigned long long)hi);
}

#if LEVEL == 20
static void init_applied_memory(void)
{
    init_stock_memory();
    for (size_t i = 0; i < sizeof mp_av / sizeof mp_av[0]; i++) {
        const struct mp_site *e = &mp_av[i];
        if (!e->kind) continue;
        if (e->off >= MP_AV_CODE_PAGE && e->off < MP_AV_CODE_PAGE + 4096) {
            memcpy(g_code_page + (e->off - MP_AV_CODE_PAGE), e->changed, e->len);
        } else {
            memcpy(g_data_page + (e->off - MP_AV_DATA_PAGE), e->changed, e->len);
        }
    }
}
#endif

static void reset_run_state(void)
{
    g_out_len = 0;
    g_out_buf[0] = 0;
    g_ev_len = 0;
    g_events[0] = 0;
    g_ctr_el0 = 0x8444c004ULL;
    g_kview_corrupt_off = -1;
    g_kview_fail_write_after_n = -1;
    g_kview_read_cnt = 0;
    g_maps_pos = 0;
    g_dummy_pos = 0;
    memcpy(g_code_snap, g_code_page, 4096);
    memcpy(g_data_snap, g_data_page, 4096);
}

static void record_page_diff(void)
{
    if (memcmp(g_code_snap, g_code_page, 4096) != 0) {
        if (g_ev_len < 60) g_events[g_ev_len++] = 'C';
        memcpy(g_code_snap, g_code_page, 4096);
    }
    if (memcmp(g_data_snap, g_data_page, 4096) != 0) {
        if (g_ev_len < 60) g_events[g_ev_len++] = 'D';
        memcpy(g_data_snap, g_data_page, 4096);
    }
    g_events[g_ev_len] = 0;
}

i64 host_open(const char *p, int flags, int mode)
{
    (void)flags; (void)mode;
    if (strstr(p, "readcheck_result.txt")) return FD_RESULT;
    if (strstr(p, "/dev/mem")) return FD_DEVMEM;
    if (strstr(p, "/proc/self/maps")) { g_maps_pos = 0; return FD_MAPS; }
    g_dummy_pos = 0;
    return FD_DUMMY;
}

i64 host_read(int fd, void *b, u64 n)
{
    if (fd == FD_MAPS) {
        size_t len = strlen(g_maps_txt);
        if (g_maps_pos >= len) return 0;
        size_t take = len - g_maps_pos;
        if (take > (size_t)n) take = (size_t)n;
        memcpy(b, g_maps_txt + g_maps_pos, take);
        g_maps_pos += take;
        return (i64)take;
    }
    if (fd == FD_DUMMY) {
        const char *s = "Linux (host-test)\n";
        size_t len = strlen(s);
        if (g_dummy_pos >= len) return 0;
        size_t take = len - g_dummy_pos;
        if (take > (size_t)n) take = (size_t)n;
        memcpy(b, s + g_dummy_pos, take);
        g_dummy_pos += take;
        return (i64)take;
    }
    return 0;
}

i64 host_write(int fd, const void *b, u64 n)
{
    if (fd == FD_RESULT) {
        if (g_out_len + n < sizeof g_out_buf) {
            memcpy(g_out_buf + g_out_len, b, (size_t)n);
            g_out_len += (size_t)n;
            g_out_buf[g_out_len] = 0;
        }
        return (i64)n;
    }
    return -1;
}

i64 host_close(int fd) { (void)fd; return 0; }
i64 host_getdents64(int fd, void *b, u64 n) { (void)fd; (void)b; (void)n; return 0; }
i64 host_geteuid(void) { return 0; }

i64 host_mmap_rw(int fd, u64 len, u64 off)
{
    (void)fd; (void)len;
    if (off == AVCAM_PHYS + MP_AV_DATA_PAGE) return (i64)(uintptr_t)g_data_page;
    return -1;
}
i64 host_munmap(void *p, u64 len) { (void)p; (void)len; return 0; }

i64 host_map_code(int fd, u64 *res_out, u64 *va_out)
{
    (void)fd;
    *res_out = 1;
    *va_out = (u64)(uintptr_t)g_code_page;
    return 0;
}
void host_unmap_code(u64 res) { (void)res; }
u64 host_ctr_el0(void) { return g_ctr_el0; }

void host_icache_sync(volatile u8 *code, u32 off)
{
    (void)code; (void)off;
    record_page_diff();
    if (g_ev_len < 60 && (g_ev_len == 0 || g_events[g_ev_len - 1] != 'S')) {
        g_events[g_ev_len++] = 'S';
        g_events[g_ev_len] = 0;
    }
}

int host_kview(int fd, u64 phys, u8 *out, u32 len)
{
    (void)fd;
    record_page_diff();
    u64 off = phys - AVCAM_PHYS;
    g_kview_read_cnt++;
    if (g_kview_fail_write_after_n >= 0 && g_kview_read_cnt == g_kview_fail_write_after_n) {
        memset(out, 0xee, len);
        return 1;
    }
    if (off >= MP_AV_CODE_PAGE && off + len <= MP_AV_CODE_PAGE + 4096) {
        memcpy(out, g_code_page + (off - MP_AV_CODE_PAGE), len);
    } else if (off >= MP_AV_DATA_PAGE && off + len <= MP_AV_DATA_PAGE + 4096) {
        memcpy(out, g_data_page + (off - MP_AV_DATA_PAGE), len);
    } else {
        return 0;
    }
    if (g_kview_corrupt_off >= 0 && (u64)g_kview_corrupt_off == off) {
        out[0] ^= 0xff;
    }
    return 1;
}

static int check_all_sites_hold(int want_changed)
{
    for (size_t i = 0; i < sizeof mp_av / sizeof mp_av[0]; i++) {
        const struct mp_site *e = &mp_av[i];
        const u8 *exp = (e->kind && want_changed) ? e->changed : e->stock;
        const u8 *got = (e->off >= MP_AV_CODE_PAGE && e->off < MP_AV_CODE_PAGE + 4096)
                        ? (g_code_page + (e->off - MP_AV_CODE_PAGE))
                        : (g_data_page + (e->off - MP_AV_DATA_PAGE));
        if (memcmp(got, exp, e->len) != 0) return 0;
    }
    return 1;
}

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [L%d]: %s\nEVENTS=%s\nOUTPUT:\n%s\n", LEVEL, (msg), g_events, g_out_buf); \
        return 1; \
    } \
} while (0)

int main(int argc, char **argv)
{
    const char *dump_path = (argc > 1) ? argv[1] : NULL;

#if LEVEL == 19
    /* 1. Fresh apply */
    init_stock_memory();
    reset_run_state();
    avdec_og_v2_run_for_test();
    CHECK(strstr(g_out_buf, "DONE: every site holds the target bytes (apply)") != NULL, "L19 fresh apply DONE");
    CHECK(strstr(g_out_buf, "instruction caches: the code sites cleaned and invalidated on every processor") != NULL, "L19 icache sync msg");
    CHECK(check_all_sites_hold(1), "L19 all 6 sites hold changed bytes");
    /* Order must be: S (probe), C, C (2 code sites), S (icache sync), D, D, D, D (4 data sites) */
    CHECK(strcmp(g_events, "SCCSDDDD") == 0, "L19 exact order SCCSDDDD (probe -> code -> sync -> data)");
    if (dump_path) {
        FILE *fp = fopen(dump_path, "wb");
        if (fp) { fwrite(g_out_buf, 1, g_out_len, fp); fclose(fp); }
    }

    /* 2. Idempotent re-apply */
    reset_run_state();
    avdec_og_v2_run_for_test();
    CHECK(strstr(g_out_buf, "NOTHING TO DO: every site already holds the target bytes (apply)") != NULL, "L19 idempotent NOTHING TO DO");
    CHECK(strcmp(g_events, "S") == 0, "L19 idempotent performs 0 writes");

    /* 3. Code guard mismatch refuses before writing */
    init_stock_memory();
    g_code_page[0x8b8] ^= 0x01;
    reset_run_state();
    avdec_og_v2_run_for_test();
    CHECK(strstr(g_out_buf, "is not as in the file; nothing is written") != NULL, "L19 code guard mismatch refused");
    CHECK(g_ev_len == 0, "L19 code guard mismatch writes nothing");

    /* 4. Data guard mismatch refuses before writing */
    init_stock_memory();
    g_data_page[0x2b8] ^= 0x01;
    reset_run_state();
    avdec_og_v2_run_for_test();
    CHECK(strstr(g_out_buf, "is not as in the file; nothing is written") != NULL, "L19 data guard mismatch refused");
    CHECK(g_ev_len == 0, "L19 data guard mismatch writes nothing");

    /* 5. libmpr ELF guard mismatch refuses */
    init_stock_memory();
    g_libmpr_page[0] = 0x00;
    reset_run_state();
    avdec_og_v2_run_for_test();
    CHECK(strstr(g_out_buf, "lm guard 0x00: is not as in the file; nothing is written") != NULL, "L19 libmpr guard mismatch refused");
    CHECK(g_ev_len == 0, "L19 libmpr guard mismatch writes nothing");

    /* 6. Kernel-view mismatch refuses */
    init_stock_memory();
    reset_run_state();
    g_kview_corrupt_off = 0x0fd8c8;
    avdec_og_v2_run_for_test();
    CHECK(strstr(g_out_buf, "the kernel's own view differs from the mapping; nothing is written") != NULL, "L19 kview mismatch refused");
    CHECK(g_ev_len == 0, "L19 kview mismatch writes nothing");

    /* 7. Unknown site bytes refuses */
    init_stock_memory();
    g_code_page[0x8c8] = 0x12;
    reset_run_state();
    avdec_og_v2_run_for_test();
    CHECK(strstr(g_out_buf, "holds neither set of bytes; nothing is written") != NULL, "L19 unknown site refused");
    CHECK(g_ev_len == 0, "L19 unknown site writes nothing");

    /* 8. Bad CTR_EL0 (L1Ip < 2) refuses */
    init_stock_memory();
    reset_run_state();
    g_ctr_el0 = 0x84440004ULL; /* L1Ip = 0 */
    avdec_og_v2_run_for_test();
    CHECK(strstr(g_out_buf, "instruction cache neither PIPT nor VIPT") != NULL, "L19 bad CTR_EL0 refused");
    CHECK(g_ev_len == 0, "L19 bad CTR_EL0 writes nothing");

    /* 9. Mid-apply write readback failure triggers full rollback (data first, then code, then sync)! */
    init_stock_memory();
    reset_run_state();
    /* Pass 1 does N_AV (=15) kview reads; then code writes do 2 reads (16, 17); data write #1 does read #18 -> fail #18! */
    g_kview_fail_write_after_n = (int)(sizeof mp_av / sizeof mp_av[0]) + 3;
    avdec_og_v2_run_for_test();
    CHECK(strstr(g_out_buf, "NOT DONE: a step failed; every site this run touched was put back") != NULL, "L19 rollback succeeded");
    CHECK(check_all_sites_hold(0), "L19 rollback restored 100% stock bytes");
    /* Order: S(probe), C, C, S(sync), D(failed), D(undo), C(undo), C(undo), S(sync) */
    CHECK(strcmp(g_events, "SCCSDDCCS") == 0, "L19 rollback exact order SCCSDDCCS");

    printf("ALL 9 LEVEL 19 HOST UNIT TESTS PASSED!\n");
#else
    /* 1. Put-back from applied state */
    init_applied_memory();
    reset_run_state();
    avdec_og_v2_run_for_test();
    CHECK(strstr(g_out_buf, "DONE: every site holds the target bytes (put back)") != NULL, "L20 put-back DONE");
    CHECK(strstr(g_out_buf, "instruction caches: the code sites cleaned and invalidated on every processor") != NULL, "L20 icache sync msg");
    CHECK(check_all_sites_hold(0), "L20 all 6 sites restored to stock");
    /* Order must be: S(probe), D, D, D, D (data first), C, C (code last), S (icache sync) */
    CHECK(strcmp(g_events, "SDDDDCCS") == 0, "L20 exact order SDDDDCCS (probe -> data -> code -> sync)");
    if (dump_path) {
        FILE *fp = fopen(dump_path, "wb");
        if (fp) { fwrite(g_out_buf, 1, g_out_len, fp); fclose(fp); }
    }

    /* 2. Idempotent re-put-back */
    reset_run_state();
    avdec_og_v2_run_for_test();
    CHECK(strstr(g_out_buf, "NOTHING TO DO: every site already holds the target bytes (put back)") != NULL, "L20 idempotent NOTHING TO DO");
    CHECK(strcmp(g_events, "S") == 0, "L20 idempotent performs 0 writes");

    /* 3. Mid-put-back readback failure triggers full rollback back to applied state! */
    init_applied_memory();
    reset_run_state();
    /* Pass 1: 15 kview reads; data writes: 4 reads (16..19); code write #1: read #20 -> fail #20! */
    g_kview_fail_write_after_n = (int)(sizeof mp_av / sizeof mp_av[0]) + 5;
    avdec_og_v2_run_for_test();
    CHECK(strstr(g_out_buf, "NOT DONE: a step failed; every site this run touched was put back") != NULL, "L20 rollback succeeded");
    CHECK(check_all_sites_hold(1), "L20 rollback restored 100% applied bytes");
    /* Order: S(probe), D, D, D, D, C(failed), S(post-code sync), D*4(undo), C(undo), S(undo sync) */
    CHECK(strcmp(g_events, "SDDDDCSDDDDCS") == 0, "L20 rollback exact order SDDDDCSDDDDCS");

    printf("ALL 3 LEVEL 20 HOST UNIT TESTS PASSED!\n");
#endif
    return 0;
}
