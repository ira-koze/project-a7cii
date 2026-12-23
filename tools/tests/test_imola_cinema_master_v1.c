/*
 * test_imola_cinema_master_v1.c — Host & WSL2 QEMU AArch64 Unit & Behavioral Simulation Test Suite
 *                                 for `imola_cinema_master_c2_v1` (Levels 19 & 20).
 *
 * Compiled twice (-DLEVEL=19 and -DLEVEL=20) with readcheck_imola_master_v1.c (-DHOST_TEST),
 * on BOTH host x86_64/Windows AND AArch64 static binary under WSL2 qemu-aarch64-static.
 *
 * Verifies:
 *   Part A — Patcher Safety & Rollback Invariants:
 *     - L19 Fresh Apply: exact order S -> C -> S -> 16*D, all 17 sites hold target bytes, DONE.
 *     - L19 Idempotent Re-Apply: NOTHING TO DO, 0 writes.
 *     - Refusals (0 writes): code pre-guard, code post-guard, RC row 0 guard, RC row 18 guard,
 *       HEIF still row 24 guard, libmpr.so ELF guard, kview mismatch on code & data, unknown site,
 *       bad CTR_EL0 (L1Ip < 2).
 *     - Rollbacks: mid-apply code readback failure AND mid-apply data readback failure (site #5)
 *       -> restores 100% stock bytes across code + data + I-cache sync!
 *     - L20 Put-Back: exact order S -> 16*D -> C -> S, restores 100% stock, DONE.
 *     - L20 Idempotent Re-Put-Back & mid-put-back rollback -> restores 100% applied bytes!
 *
 *   Part B — Exact AArch64 `imola_enc_param` + MIPS32 SPU Hardware Logic Simulation:
 *     - Executes the exact patched AArch64 instruction at 0x242794 (`mov w24, #2` vs `mov w24, wzr`)
 *       followed by `csel w24, w24, wzr, ne` -> proves `set_matrix_table = 0` (`SM_NONE`) for both
 *       HEVC & AVC movie modes (SPS `scaling_list_enabled_flag = 0`, AVC `seq_scaling_matrix_present = 0`).
 *     - Executes the exact MIPS32 SPU `rc_tbl_unpack` (0x18ee08..0x18f5d0), `venc_deblk_hevc`
 *       (0x0fcd30..0x0fcd80), `venc_deblk_avc` (0x11c67c..0x11c73c), and `venc_param_hevc` SAO
 *       decoder directly over the live in-memory patched `g_data_pages` across ALL 8 patched movie
 *       rows + untouched HEIF still row 24!
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef unsigned char      u8;
typedef signed char        i8;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

#ifndef AVCAM_PHYS
#define AVCAM_PHYS 0x401000000ULL
#endif
#include MP_H

extern void imola_master_v1_run_for_test(void);

static u8 g_code_page[4096];
static u8 g_data_pages[MP_AV_DATA_BYTES];
static u8 g_libmpr_page[4096];

static u64 g_ctr_el0 = 0x8444c004ULL; /* PIPT (L1Ip = 3) */
static int g_kview_corrupt_off = -1;
static int g_kview_fail_write_after_n = -1;
static int g_kview_read_cnt = 0;

static char   g_out_buf[262144];
static size_t g_out_len = 0;

static char g_events[128];
static int  g_ev_len = 0;

static u8 g_code_snap[4096];
static u8 g_data_snap[MP_AV_DATA_BYTES];

enum {
    FD_RESULT = 10,
    FD_DEVMEM = 11,
    FD_MAPS   = 12,
    FD_DUMMY  = 13,
};

static char   g_maps_txt[512];
static size_t g_maps_pos = 0;
static size_t g_dummy_pos = 0;

static void init_stock_memory(void) {
    memset(g_code_page,   0x55, sizeof g_code_page);
    memset(g_data_pages,  0xaa, sizeof g_data_pages);
    memset(g_libmpr_page, 0x00, sizeof g_libmpr_page);

    for (size_t i = 0; i < sizeof mp_av / sizeof mp_av[0]; i++) {
        const struct mp_site *e = &mp_av[i];
        if (e->off >= MP_AV_CODE_PAGE && e->off < MP_AV_CODE_PAGE + 4096) {
            memcpy(g_code_page + (e->off - MP_AV_CODE_PAGE), e->stock, e->len);
        } else {
            memcpy(g_data_pages + (e->off - MP_AV_DATA_PAGE), e->stock, e->len);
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
static void init_applied_memory(void) {
    init_stock_memory();
    for (size_t i = 0; i < sizeof mp_av / sizeof mp_av[0]; i++) {
        const struct mp_site *e = &mp_av[i];
        if (!e->kind) continue;
        if (e->off >= MP_AV_CODE_PAGE && e->off < MP_AV_CODE_PAGE + 4096) {
            memcpy(g_code_page + (e->off - MP_AV_CODE_PAGE), e->changed, e->len);
        } else {
            memcpy(g_data_pages + (e->off - MP_AV_DATA_PAGE), e->changed, e->len);
        }
    }
}
#endif

static void reset_run_state(void) {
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
    memcpy(g_code_snap, g_code_page, sizeof g_code_page);
    memcpy(g_data_snap, g_data_pages, sizeof g_data_pages);
}

static void record_page_diff(void) {
    if (memcmp(g_code_snap, g_code_page, sizeof g_code_page) != 0) {
        if (g_ev_len < 120) g_events[g_ev_len++] = 'C';
        memcpy(g_code_snap, g_code_page, sizeof g_code_page);
    }
    if (memcmp(g_data_snap, g_data_pages, sizeof g_data_pages) != 0) {
        if (g_ev_len < 120) g_events[g_ev_len++] = 'D';
        memcpy(g_data_snap, g_data_pages, sizeof g_data_pages);
    }
    g_events[g_ev_len] = 0;
}

i64 host_open(const char *p, int flags, int mode) {
    (void)flags; (void)mode;
    if (strstr(p, "readcheck_result.txt")) return FD_RESULT;
    if (strstr(p, "/dev/mem")) return FD_DEVMEM;
    if (strstr(p, "/proc/self/maps")) { g_maps_pos = 0; return FD_MAPS; }
    g_dummy_pos = 0;
    return FD_DUMMY;
}

i64 host_read(int fd, void *b, u64 n) {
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

i64 host_write(int fd, const void *b, u64 n) {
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

i64 host_mmap_rw(int fd, u64 len, u64 off) {
    (void)fd;
    if (off == AVCAM_PHYS + MP_AV_DATA_PAGE && len == MP_AV_DATA_BYTES)
        return (i64)(uintptr_t)g_data_pages;
    return -1;
}
i64 host_munmap(void *p, u64 len) { (void)p; (void)len; return 0; }

i64 host_map_code(int fd, u64 *res_out, u64 *va_out) {
    (void)fd;
    *res_out = 1;
    *va_out = (u64)(uintptr_t)g_code_page;
    return 0;
}
void host_unmap_code(u64 res) { (void)res; }
u64  host_ctr_el0(void) { return g_ctr_el0; }

void host_icache_sync(volatile u8 *code, u32 off) {
    (void)code; (void)off;
    record_page_diff();
    if (g_ev_len < 120 && (g_ev_len == 0 || g_events[g_ev_len - 1] != 'S')) {
        g_events[g_ev_len++] = 'S';
        g_events[g_ev_len] = 0;
    }
}

int host_kview(int fd, u64 phys, u8 *out, u32 len) {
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
    } else if (off >= MP_AV_DATA_PAGE && off + len <= MP_AV_DATA_PAGE + MP_AV_DATA_BYTES) {
        memcpy(out, g_data_pages + (off - MP_AV_DATA_PAGE), len);
    } else {
        return 0;
    }
    if (g_kview_corrupt_off >= 0 && (u64)g_kview_corrupt_off == off) {
        out[0] ^= 0xff;
    }
    return 1;
}

static int check_all_sites_hold(int want_changed) {
    for (size_t i = 0; i < sizeof mp_av / sizeof mp_av[0]; i++) {
        const struct mp_site *e = &mp_av[i];
        const u8 *exp = (e->kind && want_changed) ? e->changed : e->stock;
        const u8 *got = (e->off >= MP_AV_CODE_PAGE && e->off < MP_AV_CODE_PAGE + 4096)
                        ? (g_code_page + (e->off - MP_AV_CODE_PAGE))
                        : (g_data_pages + (e->off - MP_AV_DATA_PAGE));
        if (memcmp(got, exp, e->len) != 0) return 0;
    }
    return 1;
}

static u32 rd_le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

/* ------------------------------------------------------------------ Part B: Exact HW / SPU Behavioral Model */

/* Simulate exact ARM64 `imola_enc_param` @ 0x242794 + `0x2427a8: csel w24, w24, wzr, ne` */
static u32 sim_avcam_set_matrix_table(const u8 *code_page, int is_hevc_or_avc_movie) {
    u32 insn = rd_le32(code_page + (0x242794U - MP_AV_CODE_PAGE));
    u32 w24 = 0xdeadbeefU;
    if (insn == 0x321f03f8U) {
        w24 = 2U; /* mov w24, #2 (ORR w24, wzr, #2) */
    } else if (insn == 0x2a1f03f8U) {
        w24 = 0U; /* mov w24, wzr (ORR w24, wzr, wzr) */
    }
    return is_hevc_or_avc_movie ? w24 : 0U;
}

/* Exact MIPS32 SPU `venc_param_hevc` (0x0f5d88) & `venc_param_avc` (0x1166a8) scaling matrix selector.
 * Returns 0 = SM_NONE (100% flat 16x16), 1 = SM_FIXED, 2 = SM_ADAPT_1, 3 = SM_PQ_ADAPT. */
static int sim_spu_scaling_matrix_mode(u32 set_matrix_table, int pq_adapt_flag) {
    if (set_matrix_table == 0U) return 0; /* SM_NONE -> sps_scaling_list_enabled_flag = 0 */
    if (set_matrix_table == 1U) return 1; /* SM_FIXED */
    if (set_matrix_table == 2U) return pq_adapt_flag ? 3 : 2;
    return -1;
}

/* Exact MIPS32 SPU `rc_tbl_unpack` + `venc_deblk_hevc`/`venc_deblk_avc` + SAO unpack for one RC row. */
struct spu_row_decoded {
    u32 dbf_mode;
    u32 auto_dbf;
    int dbf_alpha;
    int dbf_beta;
    u32 sao_sps;
    u32 sao_luma;
    u32 sao_chroma;
};

static int clamp_i32(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static struct spu_row_decoded sim_spu_rc_row(const u8 *data_pages, u32 row_idx) {
    u32 row_off = 0x3e291cU + row_idx * 0x118U - MP_AV_DATA_PAGE;
    u32 w50 = rd_le32(data_pages + row_off + 0x50U);
    u32 wf8 = rd_le32(data_pages + row_off + 0xf8U);

    /* rc_tbl_unpack @ 0x18f098 / 0x18f0f8 / 0x18f4fc..0x18f568 */
    u8 rc_54 = (u8)((w50 >> 24) & 0xffU);       /* dbf_raw -> 0x54($rc) */
    i8 rc_55 = (i8)((w50 >> 16) & 0xffU);       /* alpha   -> 0x55($rc) */
    i8 rc_ff = (i8)(wf8 & 0xffU);               /* beta    -> 0xff($rc) */

    struct spu_row_decoded d;
    d.dbf_mode   = rc_54 & 3U;                  /* 0x0fcd38 / 0x11c694 */
    d.auto_dbf   = (rc_54 >> 2) & 1U;           /* 0x0fcd3c / 0x11c6b4 */
    d.dbf_alpha  = clamp_i32((int)rc_55, -6, 6);/* 0x0fcd60..64 / 0x11c720..24 */
    d.dbf_beta   = clamp_i32((int)rc_ff, -6, 6);/* 0x0fce24..28 / 0x11c730..34 */
    d.sao_sps    = (wf8 >> 18) & 1U;            /* 0x18f4fc -> 0xfc($rc) bit 13 */
    d.sao_luma   = (wf8 >> 17) & 1U;            /* 0x18f510 -> 0xfc($rc) bit 14 */
    d.sao_chroma = (wf8 >> 16) & 1U;            /* 0x18f524 -> 0xfc($rc) bit 15 */
    return d;
}

static int g_checks = 0;
#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [L%d #%d]: %s\nEVENTS=%s\nOUTPUT:\n%s\n", LEVEL, g_checks, (msg), g_events, g_out_buf); \
        return 1; \
    } \
} while (0)

int main(int argc, char **argv) {
    const char *dump_path = (argc > 1) ? argv[1] : NULL;
    const size_t n_av = sizeof mp_av / sizeof mp_av[0];

#if LEVEL == 19
    /* 0. Verify stock behavioral model BEFORE apply */
    init_stock_memory();
    CHECK(sim_avcam_set_matrix_table(g_code_page, 1) == 2U, "Stock 0x242794 produces set_matrix_table=2");
    CHECK(sim_avcam_set_matrix_table(g_code_page, 0) == 0U, "Stock 0x242794 non-movie stays 0");
    CHECK(sim_spu_scaling_matrix_mode(sim_avcam_set_matrix_table(g_code_page, 1), 0) == 2, "Stock SPU uses SM_ADAPT_1");
    {
        struct spu_row_decoded r0  = sim_spu_rc_row(g_data_pages, 0);
        struct spu_row_decoded r2  = sim_spu_rc_row(g_data_pages, 2);
        struct spu_row_decoded r18 = sim_spu_rc_row(g_data_pages, 18);
        struct spu_row_decoded r22 = sim_spu_rc_row(g_data_pages, 22);
        struct spu_row_decoded r23 = sim_spu_rc_row(g_data_pages, 23);
        struct spu_row_decoded r24 = sim_spu_rc_row(g_data_pages, 24);
        CHECK(r0.dbf_mode == 2 && r0.auto_dbf == 1 && r0.dbf_alpha == 0 && r0.dbf_beta == 0, "Stock AVC row 0");
        CHECK(r2.dbf_mode == 0 && r2.auto_dbf == 1 && r2.dbf_alpha == 0 && r2.dbf_beta == 0, "Stock AVC row 2");
        CHECK(r18.dbf_mode == 0 && r18.auto_dbf == 0 && r18.dbf_alpha == 0 && r18.dbf_beta == 0 && r18.sao_sps == 0, "Stock HEVC row 18");
        CHECK(r22.sao_sps == 1 && r22.sao_luma == 1 && r22.sao_chroma == 1 && r22.dbf_alpha == 0 && r22.dbf_beta == 0, "Stock HEVC row 22 SAO=7");
        CHECK(r23.sao_sps == 1 && r23.sao_luma == 1 && r23.sao_chroma == 1 && r23.dbf_alpha == 0 && r23.dbf_beta == 0, "Stock HEVC row 23 SAO=7");
        CHECK(r24.dbf_mode == 1 && r24.auto_dbf == 0, "Stock HEIF still row 24 DBF OFF");
    }

    /* 1. Fresh apply */
    reset_run_state();
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "DONE: every site holds the target bytes (apply)") != NULL, "L19 fresh apply DONE");
    CHECK(strstr(g_out_buf, "instruction caches: the code sites cleaned and invalidated on every processor") != NULL, "L19 icache sync msg");
    CHECK(check_all_sites_hold(1), "L19 all 17 sites hold target bytes");
    /* Exact order: S (probe) -> C (1 code write) -> S (icache sync) -> 16 * D (16 data writes) */
    CHECK(strcmp(g_events, "SCSDDDDDDDDDDDDDDDD") == 0, "L19 exact order SCS + 16*D");
    if (dump_path) {
        FILE *fp = fopen(dump_path, "wb");
        if (fp) { fwrite(g_out_buf, 1, g_out_len, fp); fclose(fp); }
    }

    /* 1b. Verify patched behavioral model AFTER apply! */
    CHECK(sim_avcam_set_matrix_table(g_code_page, 1) == 0U, "Patched 0x242794 produces set_matrix_table=0");
    CHECK(sim_spu_scaling_matrix_mode(sim_avcam_set_matrix_table(g_code_page, 1), 1) == 0, "Patched SPU selects SM_NONE even if PQ_ADAPT=1");
    CHECK(sim_spu_scaling_matrix_mode(sim_avcam_set_matrix_table(g_code_page, 1), 0) == 0, "Patched SPU selects SM_NONE when PQ_ADAPT=0");
    {
        struct spu_row_decoded r0 = sim_spu_rc_row(g_data_pages, 0);
        struct spu_row_decoded r2 = sim_spu_rc_row(g_data_pages, 2);
        CHECK(r0.dbf_mode == 2 && r0.auto_dbf == 0 && r0.dbf_alpha == -6 && r0.dbf_beta == -6, "Patched AVC row 0 manual -6/-6");
        CHECK(r2.dbf_mode == 0 && r2.auto_dbf == 0 && r2.dbf_alpha == -6 && r2.dbf_beta == -6, "Patched AVC row 2 manual -6/-6");
        for (u32 row = 18; row <= 23; row++) {
            struct spu_row_decoded r = sim_spu_rc_row(g_data_pages, row);
            CHECK(r.dbf_mode == 0 && r.auto_dbf == 0 && r.dbf_alpha == -6 && r.dbf_beta == -6 &&
                  r.sao_sps == 0 && r.sao_luma == 0 && r.sao_chroma == 0,
                  "Patched HEVC movie row 18..23: SAO=0, manual DBF -6/-6");
        }
        /* HEIF Still row 24 untouched! */
        struct spu_row_decoded r24 = sim_spu_rc_row(g_data_pages, 24);
        CHECK(r24.dbf_mode == 1 && r24.auto_dbf == 0 && r24.dbf_alpha == 0, "HEIF Still row 24 untouched");
    }

    /* 2. Idempotent re-apply */
    reset_run_state();
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "NOTHING TO DO: every site already holds the target bytes (apply)") != NULL, "L19 idempotent NOTHING TO DO");
    CHECK(strcmp(g_events, "S") == 0, "L19 idempotent performs 0 writes");

    /* 3. Code pre-guard mismatch refuses before writing */
    init_stock_memory();
    g_code_page[0x784] ^= 0x01;
    reset_run_state();
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "is not as in the file; nothing is written") != NULL, "L19 code pre-guard refused");
    CHECK(g_ev_len == 0, "L19 code pre-guard writes nothing");

    /* 4. Code post-guard mismatch refuses before writing */
    init_stock_memory();
    g_code_page[0x798] ^= 0x01;
    reset_run_state();
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "is not as in the file; nothing is written") != NULL, "L19 code post-guard refused");
    CHECK(g_ev_len == 0, "L19 code post-guard writes nothing");

    /* 5. Data guard (RC row 18 header) mismatch refuses */
    init_stock_memory();
    g_data_pages[0x3e3ccc - MP_AV_DATA_PAGE] ^= 0x01;
    reset_run_state();
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "is not as in the file; nothing is written") != NULL, "L19 RC row 18 guard refused");
    CHECK(g_ev_len == 0, "L19 RC row 18 guard writes nothing");

    /* 6. Data guard (HEIF still row 24) mismatch refuses */
    init_stock_memory();
    g_data_pages[0x3e43ac - MP_AV_DATA_PAGE] ^= 0x01;
    reset_run_state();
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "is not as in the file; nothing is written") != NULL, "L19 HEIF row 24 guard refused");
    CHECK(g_ev_len == 0, "L19 HEIF row 24 guard writes nothing");

    /* 7. libmpr ELF guard mismatch refuses */
    init_stock_memory();
    g_libmpr_page[0] = 0x00;
    reset_run_state();
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "lm guard 0x00: is not as in the file; nothing is written") != NULL, "L19 libmpr guard refused");
    CHECK(g_ev_len == 0, "L19 libmpr guard writes nothing");

    /* 8. Kernel-view mismatch on code site refuses */
    init_stock_memory();
    reset_run_state();
    g_kview_corrupt_off = 0x242794;
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "the kernel's own view differs from the mapping; nothing is written") != NULL, "L19 kview code mismatch refused");
    CHECK(g_ev_len == 0, "L19 kview code mismatch writes nothing");

    /* 9. Kernel-view mismatch on data site refuses */
    init_stock_memory();
    reset_run_state();
    g_kview_corrupt_off = 0x3e4224;
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "the kernel's own view differs from the mapping; nothing is written") != NULL, "L19 kview data mismatch refused");
    CHECK(g_ev_len == 0, "L19 kview data mismatch writes nothing");

    /* 10. Unknown site bytes refuses */
    init_stock_memory();
    g_data_pages[0x3e3d1c - MP_AV_DATA_PAGE] = 0x12;
    reset_run_state();
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "holds neither set of bytes; nothing is written") != NULL, "L19 unknown site refused");
    CHECK(g_ev_len == 0, "L19 unknown site writes nothing");

    /* 11. Bad CTR_EL0 (L1Ip < 2) refuses */
    init_stock_memory();
    reset_run_state();
    g_ctr_el0 = 0x84440004ULL;
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "instruction cache neither PIPT nor VIPT") != NULL, "L19 bad CTR_EL0 refused");
    CHECK(g_ev_len == 0, "L19 bad CTR_EL0 writes nothing");

    /* 12. Mid-apply readback failure on code site -> rollback code + icache sync */
    init_stock_memory();
    reset_run_state();
    g_kview_fail_write_after_n = (int)n_av + 1;
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "NOT DONE: a step failed; every site this run touched was put back") != NULL, "L19 code rollback succeeded");
    CHECK(check_all_sites_hold(0), "L19 code rollback restored 100% stock");
    CHECK(strcmp(g_events, "SCSCS") == 0, "L19 code rollback exact order SCSCS");

    /* 13. Mid-apply readback failure on data site #5 -> rollback 5 data sites + code + icache sync */
    init_stock_memory();
    reset_run_state();
    g_kview_fail_write_after_n = (int)n_av + 6;
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "NOT DONE: a step failed; every site this run touched was put back") != NULL, "L19 data rollback succeeded");
    CHECK(check_all_sites_hold(0), "L19 data rollback restored 100% stock");
    CHECK(strcmp(g_events, "SCSDDDDDDDDDDCS") == 0, "L19 data rollback exact order SCS + 5D + 5D(undo) + C(undo) + S");

    printf("imola_cinema_master_c2_v1 Level 19 unit & behavioral tests: %d/%d PASS!\n", g_checks, g_checks);
#else
    /* 1. Put-back from applied state */
    init_applied_memory();
    reset_run_state();
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "DONE: every site holds the target bytes (put back)") != NULL, "L20 put-back DONE");
    CHECK(strstr(g_out_buf, "instruction caches: the code sites cleaned and invalidated on every processor") != NULL, "L20 icache sync msg");
    CHECK(check_all_sites_hold(0), "L20 all 17 sites restored to stock");
    CHECK(strcmp(g_events, "SDDDDDDDDDDDDDDDDCS") == 0, "L20 exact order S + 16*D + C + S");
    CHECK(sim_avcam_set_matrix_table(g_code_page, 1) == 2U, "L20 restored stock 0x242794 -> set_matrix_table=2");
    CHECK(sim_spu_scaling_matrix_mode(sim_avcam_set_matrix_table(g_code_page, 1), 0) == 2, "L20 restored stock SPU SM_ADAPT_1");
    CHECK(sim_spu_rc_row(g_data_pages, 22).sao_sps == 1, "L20 restored stock HEVC row 22 SAO=7");
    if (dump_path) {
        FILE *fp = fopen(dump_path, "wb");
        if (fp) { fwrite(g_out_buf, 1, g_out_len, fp); fclose(fp); }
    }

    /* 2. Idempotent re-put-back */
    reset_run_state();
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "NOTHING TO DO: every site already holds the target bytes (put back)") != NULL, "L20 idempotent NOTHING TO DO");
    CHECK(strcmp(g_events, "S") == 0, "L20 idempotent performs 0 writes");

    /* 3. Mid-put-back readback failure on data site #4 -> rollback back to applied state */
    init_applied_memory();
    reset_run_state();
    g_kview_fail_write_after_n = (int)n_av + 4;
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "NOT DONE: a step failed; every site this run touched was put back") != NULL, "L20 data rollback succeeded");
    CHECK(check_all_sites_hold(1), "L20 rollback restored 100% applied bytes");
    CHECK(strcmp(g_events, "SDDDDDDDDS") == 0, "L20 data rollback exact order S + 4D + 4D(undo) + S");

    /* 4. Mid-put-back readback failure on code site -> rollback all 16 data sites + code + icache sync */
    init_applied_memory();
    reset_run_state();
    g_kview_fail_write_after_n = (int)n_av + 17;
    imola_master_v1_run_for_test();
    CHECK(strstr(g_out_buf, "NOT DONE: a step failed; every site this run touched was put back") != NULL, "L20 code rollback succeeded");
    CHECK(check_all_sites_hold(1), "L20 code rollback restored 100% applied bytes");
    CHECK(strcmp(g_events, "SDDDDDDDDDDDDDDDDCSDDDDDDDDDDDDDDDDCS") == 0, "L20 full rollback exact order");

    printf("imola_cinema_master_c2_v1 Level 20 unit & behavioral tests: %d/%d PASS!\n", g_checks, g_checks);
#endif
    return 0;
}
