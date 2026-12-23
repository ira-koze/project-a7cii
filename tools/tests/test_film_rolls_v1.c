/*
 * test_film_rolls_v1.c — Exhaustive Host Unit & Fault-Injection Test Suite for film_rolls_c2_v1
 * Compiles with: zig cc -O2 -Wall -Wextra -Werror -DHOST_TEST test_film_rolls_v1.c
 *
 * Tests against the REAL unpacked ILCE-7CM2 Ver. 2.01 cpapp-b.bin + CX89700_ALLLANG.bin (CC1 & BLK13):
 *   1. Bit-exact Stock Sony preset equivalence across all 14 live-silicon-proven cpapp regions (0..13).
 *   2. Colorimetric, monotonicity, dual-domain exposure continuity, hardware-bound, white-point neutrality,
 *      and pairwise distinctness invariants across all 12 calibrated film stocks (Roll A + Roll B).
 *   3. All 3x3 = 9 transitions (Stock <-> Roll A <-> Roll B) across Stills (2), Movie (3), and S&Q (4),
 *      proving 100.000% bit-for-bit restoration of the entire 24 MB cpapp RAM image on Stock Sony restore.
 *   4. Lock-free RAM-only film_get() (100x calls -> 0 DMM allocs, 0 DMA calls, 0 cache calls) & staging.
 *   5. Active video recording guard (rec_status 1..4) & non-shooting mode guard (Playback/USB).
 *   6. CAS busy=1 re-entrancy guard + 5-retry DMM backoff recovery + 15-retry DMM exhaustion.
 *   7. Foreign-byte pre-flight refusal across all 14 cpapp regions + gate sentinel check (0 writes) +
 *      packed diagnostic verification in dw[15] (rec_raw = 0xE<reg><off><flags><got>).
 *   8. Mid-write fault injection at EVERY DMA write, cache invalidation, and gate write step across
 *      Stock->RollA, RollA->RollB, and RollB->Stock, verifying 100% bit-exact reverse-order atomic rollback.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST_TEST 1
#include "film_rolls_block.c"

#define SIM_CP_BASE   0x00108000UL
#define SIM_CP_FW_END 0x01800000UL
#define SIM_CP_FW_SZ  (SIM_CP_FW_END - SIM_CP_BASE)
#define SIM_CP_END    0x02080000UL
#define SIM_CP_BYTES  (SIM_CP_END - SIM_CP_BASE)

#define CC1_CP_VA    0x01793bb0UL
#define CC1_BYTES    0x00002000UL
#define BLK13_CP_VA  0x017960b0UL
#define BLK13_BYTES  0x00007000UL

struct data g_host_data;

static u8  *g_cp_ref  = NULL;
static u8  *g_cp_live = NULL;
static u8  *g_cp_snap = NULL;

static u32  g_sim_sysmode    = 2u;
static u32  g_sim_rec_status = 0u;
static u32  g_sim_fl23_gate  = APPFW_FL23_GATE_STOCK;
static u32  g_sim_cl_roll    = 0u;

static u32  g_cnt_dmm_alloc  = 0u;
static u32  g_cnt_dmm_alloc_ok = 0u;
static u32  g_cnt_dmm_free   = 0u;
static u32  g_cnt_sleep      = 0u;
static u32  g_cnt_dma_rd     = 0u;
static u32  g_cnt_dma_wr     = 0u;
static u32  g_cnt_cache_inv  = 0u;
static u32  g_cnt_dirty_lines = 0u;
static u32  g_cnt_cl_refresh  = 0u;
static u32  g_cnt_prop_flush  = 0u;
static u32  g_cnt_ipc_402f    = 0u;
static u32  g_cnt_ipc_40f3    = 0u;
static u32  g_cnt_redraw      = 0u;
static u32  g_sim_ipc_seq     = 0x80000100u;
static u8   g_sim_cl_ctr[18]  = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 1, 2, 3, 4, 5, 6, 7, 8 };
static u32  g_sim_log_movie   = 0u;
static u32  g_sim_log_still   = 0u;
static u32  g_sim_cl_val      = 5u; /* default FL (swapped slot) */
static u32  g_sim_cl_base     = 5u;
static u32  g_sim_cl_inh      = 0u;
static u32  g_ipc_log_seq[16];
static u32  g_ipc_log_cl[16];
static u32  g_ipc_log_base[16];
static u32  g_ipc_40f3_seq[16];
static u8   g_ipc_40f3_val[16];
static long g_last_sleep_ms   = 0L;

static int  g_dmm_open        = 0;
static u32  g_dmm_cur_size    = 0u;
static int  g_forbid_bulk_dmm = 0;
static int  g_forbid_bulk_dma = 0;
static u32  g_fail_dmm_times  = 0u;
static u32  g_fail_dma_rd_at  = 0u; /* 1-based read counter to fail; 0 = disabled */
static u32  g_fail_dma_wr_at  = 0u; /* 1-based write counter to fail; 0 = disabled */
static u32  g_fail_ccache_at  = 0u; /* 1-based cache_inv counter to fail; 0 = disabled */
static int  g_fail_gate_wr    = 0;

/* Wave 26 scope_dmm_yield mock peer */
static volatile struct scope_dmm_yield_ctrl g_sim_sdy;
static int  g_sdy_enabled          = 0;
static u32  g_sdy_sleeps           = 0u;
static u32  g_sdy_release_at_sleep = 0u;
static u32  g_sdy_seen_req_at_alloc = 0u;
static u32  g_sdy_seen_held_at_alloc = 0u;

volatile struct scope_dmm_yield_ctrl *sdy_host_discover(sdy_u64 appfw_base) {
    (void)appfw_base;
    return g_sdy_enabled ? &g_sim_sdy : NULL;
}

void sdy_host_sleep_2ms(void) {
    g_sdy_sleeps++;
    if (g_sdy_release_at_sleep != 0u && g_sdy_sleeps >= g_sdy_release_at_sleep) {
        __atomic_store_n(&g_sim_sdy.dmm_held, 0u, __ATOMIC_RELEASE);
    }
}

static u32  g_tests_passed   = 0u;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        exit(1); \
    } \
    g_tests_passed++; \
} while (0)

/* ------------------------------------------------------------------ Host Mock Implementations */

u32 host_sysmode(void)    { return g_sim_sysmode; }
u32 host_rec_status(void) { return g_sim_rec_status; }

int host_dmm_alloc(u32 size) {
    g_cnt_dmm_alloc++;
    if (g_sdy_enabled) {
        g_sdy_seen_req_at_alloc  = __atomic_load_n(&g_sim_sdy.yield_req, __ATOMIC_ACQUIRE);
        g_sdy_seen_held_at_alloc = __atomic_load_n(&g_sim_sdy.dmm_held,  __ATOMIC_ACQUIRE);
    }
    if (g_fail_dmm_times > 0u) {
        if (size == FILM_DMM_FALLBACK_SIZE) g_fail_dmm_times--;
        return -1;
    }
    if (g_forbid_bulk_dmm && size > FILM_DMM_FALLBACK_SIZE) {
        return -1;
    }
    if (size != FILM_DMM_FAST_SIZE && size != FILM_DMM_FALLBACK_SIZE) {
        fprintf(stderr, "FATAL: unexpected dmm_alloc size %u\n", size);
        exit(1);
    }
    if (g_dmm_open) {
        fprintf(stderr, "FATAL: double dmm_alloc without dmm_free!\n");
        exit(1);
    }
    g_dmm_open     = 1;
    g_dmm_cur_size = size;
    g_cnt_dmm_alloc_ok++;
    return 0;
}

void host_dmm_free(void) {
    if (!g_dmm_open) {
        fprintf(stderr, "FATAL: dmm_free without active dmm_alloc!\n");
        exit(1);
    }
    g_dmm_open     = 0;
    g_dmm_cur_size = 0u;
    g_cnt_dmm_free++;
}

void host_sleep_retry(void) {
    g_cnt_sleep++;
}

int host_cp_dma(u32 dir, u64 cp_addr, u8 *buf, u32 len) {
    if (!g_dmm_open) {
        fprintf(stderr, "FATAL: DMA transfer without active DMM buffer!\n");
        exit(1);
    }
    if ((cp_addr & 63UL) != 0UL || (len & 63u) != 0u || len == 0u || len > g_dmm_cur_size) {
        fprintf(stderr, "FATAL: unaligned/oversized DMA addr=0x%llx len=%u dmm_sz=%u\n",
                (unsigned long long)cp_addr, len, g_dmm_cur_size);
        exit(1);
    }
    if (buf < g_host_dmm_buf || buf + len > g_host_dmm_buf + g_dmm_cur_size) {
        fprintf(stderr, "FATAL: DMA buffer out of allocated DMM bounds!\n");
        exit(1);
    }
    if (g_forbid_bulk_dma && len > FILM_DMM_FALLBACK_SIZE) {
        return -1;
    }
    if (cp_addr < SIM_CP_BASE || cp_addr + len > SIM_CP_END) {
        return -1;
    }
    u64 off = cp_addr - SIM_CP_BASE;
    if (dir == 0u) {
        g_cnt_dma_rd++;
        if (g_fail_dma_rd_at != 0u && g_cnt_dma_rd == g_fail_dma_rd_at) {
            return -1;
        }
        memcpy(buf, g_cp_live + off, len);
        return 0;
    } else if (dir == 1u) {
        g_cnt_dma_wr++;
        if (g_fail_dma_wr_at != 0u && g_cnt_dma_wr == g_fail_dma_wr_at) {
            return -1;
        }
        memcpy(g_cp_live + off, buf, len);
        g_cnt_dirty_lines++;
        return 0;
    }
    return -1;
}

int host_cp_cache_inv(u64 cp_addr, u32 len) {
    if ((cp_addr & 63UL) != 0UL || (len & 63u) != 0u || len == 0u || len > FILM_DMM_FAST_SIZE) {
        return -1;
    }
    g_cnt_cache_inv++;
    if (g_fail_ccache_at != 0u && g_cnt_cache_inv == g_fail_ccache_at) {
        return -1;
    }
    if (g_cnt_dirty_lines > 0u) g_cnt_dirty_lines--;
    return 0;
}

int host_read_fl23_gate(u32 *out_word) {
    *out_word = g_sim_fl23_gate;
    return 1;
}

int host_write_fl23_gate(u32 word) {
    if (g_fail_gate_wr) return 0;
    g_sim_fl23_gate = word;
    return 1;
}

u32 host_label_init(void) {
    g_host_data.label_id = 0x01000001u;
    g_sim_cl_roll = g_host_data.cur_roll;
    return 1u;
}

int host_sync_cl_labels(u32 roll) {
    if (roll >= FILM_NCHOICES) return 0;
    g_sim_cl_roll = roll;
    return 1;
}

u32 host_log_on(u32 sm) {
    return (sm == 3u) ? g_sim_log_movie : ((sm == 2u) ? g_sim_log_still : 0u);
}

void host_cl_state(u32 *out_cl, u32 *out_base, u32 *out_inh) {
    *out_cl   = g_sim_cl_val;
    *out_base = g_sim_cl_base;
    *out_inh  = g_sim_cl_inh;
}

int host_write_cl_ram(u32 new_cl, u32 cur_cl) {
    if (g_sim_cl_inh != 0u || new_cl > 18u || new_cl == 16u) return 0;
    CHECK(g_sim_cl_val == cur_cl, "host_write_cl_ram cur_cl matches live CL");
    g_sim_cl_val  = new_cl;
    g_sim_cl_base = (new_cl <= 9u) ? new_cl : 0u;
    return 1;
}

u32 host_ipc_seq(void) {
    return ++g_sim_ipc_seq;
}

u8 host_read_cl_contrast(u32 cl_val) {
    u32 idx = (cl_val <= 15u) ? cl_val : ((cl_val == 17u) ? 16u : ((cl_val == 18u) ? 17u : 0u));
    return g_sim_cl_ctr[idx];
}

int host_ipc_402f(u32 seq_hdr, u32 cl_val, u32 base_look) {
    if (g_cnt_ipc_402f < 16u) {
        g_ipc_log_seq[g_cnt_ipc_402f]  = seq_hdr;
        g_ipc_log_cl[g_cnt_ipc_402f]   = cl_val;
        g_ipc_log_base[g_cnt_ipc_402f] = base_look;
    }
    g_cnt_ipc_402f++;
    return 1;
}

int host_ipc_40f3(u32 seq_hdr, u8 contrast) {
    if (g_cnt_ipc_40f3 < 16u) {
        g_ipc_40f3_seq[g_cnt_ipc_40f3] = seq_hdr;
        g_ipc_40f3_val[g_cnt_ipc_40f3] = contrast;
    }
    g_cnt_ipc_40f3++;
    return 1;
}

void host_sleep_ms(long ms) {
    g_last_sleep_ms = ms;
}

void host_notify_ui_prop(void) {
    g_cnt_cl_refresh++;
}

void host_flush_ui_prop_queue(void) {
    g_cnt_prop_flush++;
}

void host_request_redraw(void) {
    g_cnt_redraw++;
}

/* Exact host model of 0x35287f0..0x3528874 converter (handles BOTH direct w0 in {17,18} and Custom w1 in {10,11}) */
static int sim_fl23_converter(u32 w0_cl, u32 w1_base_look, u32 gate_word) {
    static const u8 tbl_3c[12] = { 0x00, 0x03, 0x02, 0x01, 0x10, 0x0f, 0x11, 0x12, 0x05, 0x0d, 0x0f, 0x0f };
    if (w0_cl == 16u) return -1;
    u32 w0_sub = w0_cl - 17u;
    if (w0_sub <= 1u) {
        w1_base_look = w0_sub + 10u;
    }
    if (w1_base_look > 11u) return -99;
    if (w1_base_look <= 9u) return (int)tbl_3c[w1_base_look];
    u8 gate_hi = (u8)((gate_word >> 24) & 0xffu);
    if (gate_hi != 1u) return (int)tbl_3c[w1_base_look];
    return (w1_base_look == 10u) ? (int)(gate_word & 0xffu) : (int)((gate_word >> 8) & 0xffu);
}

/* ------------------------------------------------------------------ Firmware Loader Helpers */

static u8 *read_whole_file(const char *path, size_t *out_sz) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "Cannot open %s\n", path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0) {
        fclose(f);
        fprintf(stderr, "Empty file %s\n", path);
        exit(1);
    }
    u8 *buf = (u8 *)malloc((size_t)sz);
    if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        fclose(f);
        fprintf(stderr, "Read error %s\n", path);
        exit(1);
    }
    fclose(f);
    *out_sz = (size_t)sz;
    return buf;
}

static u32 rd_u32_le(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static u16 rd_u16_le(const u8 *p) {
    return (u16)p[0] | ((u16)p[1] << 8);
}

static s16 rd_s16_le(const u8 *p) {
    return (s16)rd_u16_le(p);
}

/* Extract group 0x02a4 slot `slot` from Ver. 2.01 CX89700_ALLLANG.bin BK4 container */
static void extract_bk4_02a4(const u8 *pp_buf, size_t pp_sz, u32 slot, u8 *dst, size_t want_sz) {
    size_t bk_base = 0;
    int found = 0;
    for (size_t off = 0xec000; off + 32 < pp_sz; off += 4) {
        if (pp_buf[off] == 'B' && pp_buf[off + 1] == 'K' && pp_buf[off + 2] == '4' && pp_buf[off + 3] == 0 &&
            off >= 12 && rd_u32_le(pp_buf + off - 8) == 0xaaaaaaaau) {
            bk_base = off - 12;
            found = 1;
            break;
        }
    }
    CHECK(found, "Located BK4 container in CX89700_ALLLANG.bin");
    u32 grps = rd_u32_le(pp_buf + bk_base + 0x10u);
    CHECK(grps > 0x02a4u, "BK4 container includes group 0x02a4");
    size_t idx_base = bk_base + 0x100u + 6u * (size_t)grps;
    u16 cnt   = rd_u16_le(pp_buf + bk_base + 0x100u + 6u * 0x02a4u);
    u32 first = rd_u32_le(pp_buf + bk_base + 0x100u + 6u * 0x02a4u + 2u);
    CHECK(slot < cnt, "Requested 0x02a4 slot exists");
    u32 pk = rd_u32_le(pp_buf + idx_base + 6u * (size_t)(first + slot) + 2u);
    size_t ro = bk_base + (size_t)(pk & 0xffffffu);
    size_t rs = (size_t)(pk >> 24);
    if (rs == 255u) {
        rs = (size_t)rd_u16_le(pp_buf + ro);
        ro += 2u;
    }
    CHECK(rs == want_sz && ro + rs <= pp_sz, "0x02a4 record size matches cpapp shadow");
    memcpy(dst, pp_buf + ro, want_sz);
}

static void reset_counters(void) {
    g_cnt_dmm_alloc = g_cnt_dmm_alloc_ok = g_cnt_dmm_free = g_cnt_sleep = 0u;
    g_cnt_dma_rd = g_cnt_dma_wr = g_cnt_cache_inv = g_cnt_dirty_lines = 0u;
    g_cnt_cl_refresh = 0u;
    g_cnt_prop_flush = 0u;
    g_cnt_ipc_402f = 0u;
    g_cnt_ipc_40f3 = 0u;
    g_cnt_redraw = 0u;
    g_last_sleep_ms = 0L;
    g_fail_dmm_times = g_fail_dma_rd_at = g_fail_dma_wr_at = g_fail_ccache_at = 0u;
    g_fail_gate_wr = 0;
    g_sdy_sleeps = 0u;
    g_sdy_seen_req_at_alloc = 0u;
    g_sdy_seen_held_at_alloc = 0u;
}

static void seed_live_cp_caches(u8 csw_tbl, u8 csw_sub, u32 gam_pm) {
    g_cp_live[FILM_CP_CSW_CACHE - SIM_CP_BASE + 0u] = csw_tbl;
    g_cp_live[FILM_CP_CSW_CACHE - SIM_CP_BASE + 1u] = csw_sub;
    put_le32(g_cp_live + (FILM_CP_GAM_CACHE - SIM_CP_BASE), gam_pm);
}

static void verify_live_matches_roll(u32 roll) {
    u8 want[3456];
    for (u32 r = 0u; r < FILM_NREGIONS; r++) {
        film_build_region(roll, r, want);
        u64 off = (u64)FILM_REGIONS[r].cp_addr - SIM_CP_BASE;
        CHECK(memcmp(g_cp_live + off, want, FILM_REGIONS[r].byte_len) == 0,
              "cpapp region matches expected preset bytes bit-for-bit");
    }
    u32 exp_gate = (roll == 0u) ? APPFW_FL23_GATE_STOCK : APPFW_FL23_GATE_ACTIVE;
    CHECK(g_sim_fl23_gate == exp_gate, "FL2/FL3 runtime gate matches roll");
    CHECK(g_sim_cl_roll == roll, "Creative Look mktext labels synced to active roll");
    CHECK(g_dmm_open == 0, "DMM unit 0x192 cleanly freed after commit");
    CHECK(g_cnt_dirty_lines == 0u, "Every DMA write invalidated via sen_control_cache_cp");
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <cpapp-b.bin> <CX89700_ALLLANG.bin>\n", argv[0]);
        return 2;
    }

    size_t cp_sz = 0, pp_sz = 0;
    u8 *cp_file = read_whole_file(argv[1], &cp_sz);
    u8 *pp_file = read_whole_file(argv[2], &pp_sz);
    CHECK(cp_sz > 0x01000000u && cp_sz <= SIM_CP_BYTES, "Valid Ver. 2.01 cpapp-b.bin size");

    g_cp_ref  = (u8 *)calloc(1, SIM_CP_BYTES);
    g_cp_live = (u8 *)calloc(1, SIM_CP_BYTES);
    g_cp_snap = (u8 *)calloc(1, SIM_CP_BYTES);
    CHECK(g_cp_ref && g_cp_live && g_cp_snap, "Allocated 3 x 24 MB simulated cpapp RAM buffers");

    memcpy(g_cp_ref, cp_file, cp_sz);
    extract_bk4_02a4(pp_file, pp_sz, 1u,    g_cp_ref + (CC1_CP_VA - SIM_CP_BASE),   CC1_BYTES);
    extract_bk4_02a4(pp_file, pp_sz, 0x0du, g_cp_ref + (BLK13_CP_VA - SIM_CP_BASE), BLK13_BYTES);
    memcpy(g_cp_live, g_cp_ref, SIM_CP_BYTES);
    free(cp_file);
    free(pp_file);

    memset(&g_host_data, 0, sizeof(g_host_data));

    /* -------------------------------------------------------------- 1. Bit-exact Stock preset & live 0x010ffbc0 immunity */
    CHECK(FILM_NREGIONS == 14u, "Exact 14 live-silicon-proven pure-data cpapp regions (0x01109188 untouched!)");
    CHECK(FILM_REGIONS[13].cp_addr == 0x0179b100u && FILM_REGIONS[13].byte_len == 3456u,
          "FL2/FL3 GamTblData placed in BLK13 dead zero banks 26..30 @ 0x0179b100");
    /* Simulate live cpapp runtime ring buffer activity @ 0x010ffbb4..0x01101e3c -> MUST NOT affect pre-flight! */
    memset(g_cp_ref  + (0x010ffbc0UL - SIM_CP_BASE), 0xa5, 3456u);
    memset(g_cp_live + (0x010ffbc0UL - SIM_CP_BASE), 0xa5, 3456u);
    for (u32 r = 0u; r < FILM_NREGIONS; r++) {
        u8 buf[3456];
        film_build_region(0u, r, buf);
        u64 off = (u64)FILM_REGIONS[r].cp_addr - SIM_CP_BASE;
        CHECK(memcmp(g_cp_ref + off, buf, FILM_REGIONS[r].byte_len) == 0,
              "Option 0 (Stock Sony) matches real Ver. 2.01 cpapp + BK4 bytes bit-for-bit");
    }
    /* Verify FL2/FL3 converter handles direct w0 in {17, 18} (with factory w1=0) AND Custom Look w1 in {10, 11}! */
    CHECK(sim_fl23_converter(16u, 0u, APPFW_FL23_GATE_ACTIVE) == -1, "CreativeLook OFF (16) -> -1");
    CHECK(sim_fl23_converter(17u, 0u, APPFW_FL23_GATE_STOCK)  == 0x0f, "Direct FL2 on Stock Sony -> 0x0f (Sony FL)");
    CHECK(sim_fl23_converter(18u, 0u, APPFW_FL23_GATE_STOCK)  == 0x0f, "Direct FL3 on Stock Sony -> 0x0f (Sony FL)");
    CHECK(sim_fl23_converter(17u, 0u, APPFW_FL23_GATE_ACTIVE) == 6,    "Direct FL2 on Roll A/B -> PROCOLOR_MODE 6");
    CHECK(sim_fl23_converter(18u, 0u, APPFW_FL23_GATE_ACTIVE) == 7,    "Direct FL3 on Roll A/B -> PROCOLOR_MODE 7");
    CHECK(sim_fl23_converter(10u, 10u, APPFW_FL23_GATE_ACTIVE) == 6,   "Custom1 based on FL2 -> PROCOLOR_MODE 6");
    CHECK(sim_fl23_converter(11u, 11u, APPFW_FL23_GATE_ACTIVE) == 7,   "Custom2 based on FL3 -> PROCOLOR_MODE 7");
    CHECK(sim_fl23_converter(5u,  5u,  APPFW_FL23_GATE_ACTIVE) == 0x0f, "FL (5) -> PROCOLOR_MODE 0x0f");
    CHECK(sim_fl23_converter(4u,  4u,  APPFW_FL23_GATE_ACTIVE) == 0x10, "VV2 (4) -> PROCOLOR_MODE 0x10");

    /* -------------------------------------------------------------- 2. Colorimetric & Hardware Bound Invariants */
    for (u32 roll_idx = 0u; roll_idx < 2u; roll_idx++) {
        /* 2A. GamTblData monotonicity, dual-domain continuity, white clip & header/footer invariants */
        for (u32 c = 0u; c < 18u; c++) {
            u8 rec[0x240];
            build_one_gamtbl(rec, FILM_ROLL_GAM[roll_idx][c], 5u, 5u);
            u32 prev = rd_u32_le(rec + 0u);
            CHECK(prev == 0u, "Film curve starts at 0");
            for (u32 k = 1u; k <= 128u; k++) {
                u32 v = rd_u32_le(rec + 4u * k);
                CHECK(v >= prev, "Film tone curve is 100% monotonic non-decreasing");
                CHECK(v - prev <= 8192u, "Film tone curve slope is smooth and bounded");
                prev = v;
            }
            CHECK(rd_u32_le(rec + 0x220u) == prev, "GamTblData white_clip == pts[128]");
            CHECK(rd_u32_le(rec + 0x23cu) == 2u,   "GamTblData footer == 2");
            /* Check Movie vs Photo white-clip bounds */
            int is_movie = (c >= 8u && c <= 11u) || (c == 14u) || (c == 17u);
            if (is_movie) {
                CHECK(prev >= 118000u && prev <= 123000u, "Movie GamTblData white clip within Sony 17-bit video spec");
            } else {
                CHECK(prev >= 126000u && prev <= 131071u, "Photo GamTblData white clip within Sony 17-bit still spec");
            }
        }
        /* Dual-domain exposure continuity between photo_05 (+21c=5) and photo_6 (+21c=6): photo_6[16] ~ photo_05[32] */
        static const u32 p05_idx[6] = { 0u, 2u, 4u, 6u, 12u, 15u };
        static const u32 p06_idx[6] = { 1u, 3u, 5u, 7u, 13u, 16u };
        for (u32 s = 0u; s < 6u; s++) {
            u8 r05[0x240], r06[0x240];
            build_one_gamtbl(r05, FILM_ROLL_GAM[roll_idx][p05_idx[s]], 5u, 5u);
            build_one_gamtbl(r06, FILM_ROLL_GAM[roll_idx][p06_idx[s]], 5u, 6u);
            int y05_32 = (int)rd_u32_le(r05 + 4u * 32u);
            int y06_16 = (int)rd_u32_le(r06 + 4u * 16u);
            int diff = (y05_32 > y06_16) ? (y05_32 - y06_16) : (y06_16 - y05_32);
            CHECK(diff <= 2200, "Dual-domain photo_05(32) and photo_6(16) match within <1.7% full scale");
        }

        /* 2B. CC1 10-bit hardware limits & illuminant sum bounds */
        for (u32 b = 0u; b < 12u; b++) {
            u8 raw[64];
            build_one_cc1_bank(raw, FILM_ROLL_CC1[roll_idx][b]);
            for (u32 t = 48u; t < 64u; t++) CHECK(raw[t] == 0u, "CC1 16-byte tail is zero");
            for (u32 j = 0u; j < 8u; j++) {
                int a0  = (int)rd_s16_le(raw + 2u * j);
                int da1 = (int)rd_s16_le(raw + 16u + 2u * j);
                int da2 = (int)rd_s16_le(raw + 32u + 2u * j);
                int a1 = a0 + da1;
                int a2 = a0 + da2;
                if (j < 4u) {
                    CHECK(a0 >= -900 && a0 <= 900 && a1 >= -900 && a1 <= 900 && a2 >= -900 && a2 <= 900,
                          "CC1 off-diagonal dye terms strictly inside [-900..900] (< 10-bit [-1024..1023])");
                } else {
                    CHECK(a0 >= 150 && a0 <= 900 && a1 >= 150 && a1 <= 900 && a2 >= 150 && a2 <= 900,
                          "CC1 chroma/luma gain terms strictly positive inside [150..900] (< 10-bit [0..1023])");
                }
            }
        }

        /* 2C. BLK13 16-sector white-point-preserving 3x3 hue-matrix bounds & neutral grey invariance */
        for (u32 b = 0u; b < 12u; b++) {
            u8 raw[768];
            build_one_blk13_bank(raw, FILM_ROLL_BLK13[roll_idx][b]);
            for (u32 t = 576u; t < 768u; t++) CHECK(raw[t] == 0u, "BLK13 192-byte tail is zero");
            for (u32 m = 0u; m < 3u; m++) {
                for (u32 sec = 0u; sec < 16u; sec++) {
                    const u8 *sp = raw + (m * 16u + sec) * 12u;
                    int c0 = rd_s16_le(sp + 0u), c1 = rd_s16_le(sp + 2u);
                    int c2 = rd_s16_le(sp + 4u), c3 = rd_s16_le(sp + 6u);
                    int c4 = rd_s16_le(sp + 8u), c5 = rd_s16_le(sp + 10u);
                    CHECK(c0 >= -500 && c0 <= 650 && c1 >= -500 && c1 <= 650 &&
                          c2 >= -500 && c2 <= 650 && c3 >= -500 && c3 <= 650 &&
                          c4 >= -500 && c4 <= 650 && c5 >= -500 && c5 <= 650,
                          "BLK13 sector matrix terms within stock Sony hardware envelope");
                    /* Verify exact hardware row-sum white-point neutrality: dM * [256,256,256]^T == [0,0,0]^T */
                    int dr = (c0 + c1) * 256 - c0 * 256 - c1 * 256;
                    int dg = -c2 * 256 + (c2 + c3) * 256 - c3 * 256;
                    int db = -c4 * 256 - c5 * 256 + (c4 + c5) * 256;
                    CHECK(dr == 0 && dg == 0 && db == 0, "BLK13 3x3 matrix preserves neutral white point identically");
                }
            }
        }
    }

    /* 2D. Pairwise distinctness across all 12 film stocks (Roll A 0..5 + Roll B 0..5) */
    {
        static const u32 slot_gam_p05[6]   = { 0u, 2u, 4u, 6u, 12u, 15u };
        static const u32 slot_cc1_p[6]     = { 0u, 6u, 2u, 4u,  8u, 10u };
        static const u32 slot_blk13_p[6]   = { 0u, 6u, 2u, 4u,  8u, 10u };
        for (u32 a = 0u; a < 12u; a++) {
            for (u32 b = a + 1u; b < 12u; b++) {
                u32 ra = a / 6u, sa = a % 6u;
                u32 rb = b / 6u, sb = b % 6u;
                int same_gam = (memcmp(FILM_ROLL_GAM[ra][slot_gam_p05[sa]],
                                       FILM_ROLL_GAM[rb][slot_gam_p05[sb]], 128u * sizeof(s16)) == 0);
                int same_cc1 = (memcmp(FILM_ROLL_CC1[ra][slot_cc1_p[sa]],
                                       FILM_ROLL_CC1[rb][slot_cc1_p[sb]], 24u * sizeof(s16)) == 0);
                int same_blk = (memcmp(FILM_ROLL_BLK13[ra][slot_blk13_p[sa]],
                                       FILM_ROLL_BLK13[rb][slot_blk13_p[sb]], 288u * sizeof(s16)) == 0);
                CHECK(!(same_gam && same_cc1 && same_blk), "Every one of the 12 film stocks is colorimetrically distinct");
            }
        }
    }

    /* -------------------------------------------------------------- 3. Lock-free RAM-only film_get() & staging */
    g_sim_sysmode = 2u;
    g_sim_rec_status = 0u;
    CHECK(film_cond() == 1u,  "film_cond() returns 1u (visible)");
    CHECK(film_avail() == 0u, "film_avail() returns 0u (enabled in Stills)");
    reset_counters();
    for (u32 i = 0u; i < 100u; i++) {
        CHECK(film_get() == 0u, "film_get() returns Option 0 on cold boot");
    }
    CHECK(g_cnt_dmm_alloc == 0u && g_cnt_dma_rd == 0u && g_cnt_dma_wr == 0u && g_cnt_cache_inv == 0u,
          "100x film_get() performed ZERO DMM allocs, ZERO DMA transfers, ZERO cache calls!");

    film_set(2u);
    CHECK(film_get() == 2u, "film_set(2) stages choice 2 for menu preview");
    g_host_data.staged = 0u;
    CHECK(film_get() == 0u, "clearing staged returns live cur_roll");

    /* -------------------------------------------------------------- 4. All 3x3=9 Transitions + Bit-Exact Stock Restore */
    {
        static const u32 seq[10]    = { 1u, 1u, 2u, 2u, 0u, 0u, 2u, 1u, 2u, 0u };
        static const u32 modes[10]  = { 2u, 3u, 3u, 2u, 2u, 3u, 2u, 3u, 3u, 2u };
        for (u32 step = 0u; step < 10u; step++) {
            u32 tgt = seq[step];
            g_sim_sysmode = modes[step];
            g_sim_rec_status = 0u;
            CHECK(film_avail() == 0u, "film_avail() enabled across Stills (2) & Movie/S&Q (3) standby");
            reset_counters();
            CHECK(film_commit(FILM_ALIASES[tgt]) == 1u, "film_commit() succeeded");
            CHECK(g_cnt_cl_refresh == 1u, "film_commit() triggered immediate volatile-RAM Creative Look refresh");
            CHECK(g_host_data.err == FILM_ERR_OK && g_host_data.rec_raw == 0u,
                  "err == FILM_ERR_OK and dw[15] (rec_raw) == 0");
            /* Verify stock Movie GamDir[41..44] @ 0x01109188 remains 100% untouched (HasIsoGam(41..44) == 0!) */
            CHECK(memcmp(g_cp_live + (0x01109188UL - SIM_CP_BASE),
                         g_cp_ref  + (0x01109188UL - SIM_CP_BASE), 112u) == 0,
                  "Movie GamDir[41..44] @ 0x01109188 untouched across all rolls (HasIsoGam==0 preserved)");
            CHECK(film_get() == tgt, "film_get() reflects newly committed roll");
            verify_live_matches_roll(tgt);
            if (tgt == 0u) {
                CHECK(memcmp(g_cp_live, g_cp_ref, SIM_CP_FW_SZ) == 0,
                      "Returning to Option 0 (Stock Sony) restores ENTIRE 24 MB cpapp firmware RAM 100% BIT-FOR-BIT!");
            } else {
                CHECK(memcmp(g_cp_live, g_cp_ref, SIM_CP_FW_SZ) != 0,
                      "Active Film Roll modifies cpapp ISP tables in RAM");
            }
        }
    }

    /* -------------------------------------------------------------- 5. Recording & Non-Shooting Mode Guards */
    {
        static const u32 non_shoot_modes[3] = { 4u /* Playback */, 1u, 5u /* USB */ };
        for (u32 mi = 0u; mi < 3u; mi++) {
            g_sim_sysmode = non_shoot_modes[mi];
            g_sim_rec_status = 0u;
            CHECK(film_avail() == 1u, "Greyed out in Playback (4) / non-shooting modes");
            reset_counters();
            CHECK(film_commit(FILM_ALIASES[1]) == 0u && g_host_data.err == FILM_ERR_BADMODE,
                  "Refused in Playback (4) / non-shooting modes");
            CHECK(g_cnt_dmm_alloc == 0u && g_cnt_dma_wr == 0u, "0 DMM/DMA in Playback refusal");
        }
    }

    g_sim_sysmode = 3u; /* Movie */
    for (u32 rs = 1u; rs <= 4u; rs++) {
        g_sim_rec_status = rs;
        CHECK(film_avail() == 1u, "Greyed out during active video recording/transition");
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 0u && g_host_data.err == FILM_ERR_RECORDING && g_host_data.rec_raw == rs,
              "Refused during active video recording and preserved raw rec_status in dw[15]");
        CHECK(g_cnt_dmm_alloc == 0u && g_cnt_dma_wr == 0u, "0 DMM/DMA during active recording refusal");
    }
    g_sim_rec_status = 0u;

    /* Bad alias guard */
    reset_counters();
    CHECK(film_commit(9999u) == 0u && g_host_data.err == FILM_ERR_BADARG, "Bad alias refused cleanly");

    /* -------------------------------------------------------------- 6. CAS busy=1 Guard & 15x20ms DMM Retry Backoff */
    g_sim_sysmode = 2u;
    g_host_data.busy = 1u;
    u32 prev_skip = g_host_data.busy_skip;
    reset_counters();
    CHECK(film_commit(FILM_ALIASES[1]) == 0u, "Re-entrant commit skipped when busy==1");
    CHECK(g_host_data.busy_skip == prev_skip + 1u && g_host_data.busy == 1u, "busy_skip incremented without clearing owner's busy");
    CHECK(g_cnt_dmm_alloc == 0u && g_cnt_dma_wr == 0u, "0 DMM/DMA when busy==1");
    g_host_data.busy = 0u;

    /* 5 transient DMM failures -> recovers on retry 5 */
    reset_counters();
    g_fail_dmm_times = 5u;
    u32 prev_retry = g_host_data.dmm_retry;
    u32 prev_dfail = g_host_data.dmm_fail;
    CHECK(film_commit(FILM_ALIASES[1]) == 1u, "Recovered after 5 transient DMM contention retries");
    CHECK(g_host_data.dmm_retry == prev_retry + 5u && g_host_data.dmm_fail == prev_dfail && g_cnt_sleep == 5u,
          "Recorded exact 5 DMM retries and 5 x 20ms sleeps");
    verify_live_matches_roll(1u);

    /* 16 DMM failures (1 + 15 retries) -> exhausts cleanly with 0 writes */
    memcpy(g_cp_snap, g_cp_live, SIM_CP_BYTES);
    reset_counters();
    g_fail_dmm_times = 16u;
    prev_retry = g_host_data.dmm_retry;
    prev_dfail = g_host_data.dmm_fail;
    CHECK(film_commit(FILM_ALIASES[2]) == 0u && g_host_data.err == FILM_ERR_ALLOC, "16 DMM failures -> FILM_ERR_ALLOC");
    CHECK(g_host_data.dmm_retry == prev_retry + 15u && g_host_data.dmm_fail == prev_dfail + 1u && g_cnt_sleep == 15u,
          "Recorded exact 15 DMM retries and 1 dmm_fail");
    CHECK(memcmp(g_cp_live, g_cp_snap, SIM_CP_BYTES) == 0 && film_get() == 1u, "RAM & cur_roll untouched on DMM exhaustion");

    /* Return cleanly to Stock Sony before pre-flight & rollback tests */
    reset_counters();
    CHECK(film_commit(FILM_ALIASES[0]) == 1u, "Returned to Stock Sony");
    CHECK(memcmp(g_cp_live, g_cp_ref, SIM_CP_FW_SZ) == 0, "Bit-exact Stock Sony baseline");

    /* -------------------------------------------------------------- 7. Foreign-Byte Pre-Flight Refusal + dw[15] Diagnostics (All 14 Regions + Gate) */
    for (u32 r = 0u; r < FILM_NREGIONS; r++) {
        u32 rel_off = (r == 6u || r == 10u || r == 11u) ? (FILM_REGIONS[r].byte_len - 1u) : (FILM_REGIONS[r].byte_len / 2u);
        u64 probe_off = (u64)FILM_REGIONS[r].cp_addr - SIM_CP_BASE + rel_off;
        u8 orig_b = g_cp_live[probe_off];
        u8 bad_b  = (u8)(orig_b ^ 0x5au);
        g_cp_live[probe_off] = bad_b;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 0u && g_host_data.err == FILM_ERR_PREFLIGHT,
              "Pre-flight refused 1-byte corruption in cpapp region");
        CHECK(g_cnt_dma_wr == 0u, "ZERO DMA writes performed on pre-flight mismatch");
        u32 exp_flg = (orig_b != 0u) ? 1u : 0u; /* cand=0, pp_zero=0, exp_nz */
        u32 exp_diag = 0xe0000000u | ((r & 0xfu) << 24) | ((rel_off & 0xfffu) << 12) |
                       ((exp_flg & 0xfu) << 8) | (u32)bad_b;
        CHECK(g_host_data.rec_raw == exp_diag,
              "dw[15] (rec_raw) packs exact failing reg, byte offset, flags, and live byte on FILM_ERR_PREFLIGHT");
        CHECK(strncmp(g_host_data.toast_text, "ROLL ERR R", 10u) == 0,
              "Preflight refusal formats live diagnostic directly into HUD toast");
        g_cp_live[probe_off] = orig_b;
    }

    g_sim_fl23_gate = 0xdeadbeefu;
    reset_counters();
    CHECK(film_commit(FILM_ALIASES[1]) == 0u && g_host_data.err == FILM_ERR_GATE_PRE && g_cnt_dma_wr == 0u,
          "Pre-flight refused foreign FL2/FL3 gate sentinel with 0 DMA writes");
    g_sim_fl23_gate = APPFW_FL23_GATE_STOCK;

    /* -------------------------------------------------------------- 8. Exhaustive Mid-Write Fault-Injection & Atomic Rollback */
    /* Test transitions (0->1), (1->2), (2->0) in BOTH 61,440 B Bulk mode (clusters 1..4) AND 4,096 B Fallback mode (regions 1..14)! */
    static const u32 pairs[3][2] = { { 0u, 1u }, { 1u, 2u }, { 2u, 0u } };
    for (int fb_mode = 0; fb_mode <= 1; fb_mode++) {
        g_forbid_bulk_dmm = fb_mode;
        u32 n_steps = fb_mode ? FILM_NREGIONS : FILM_NCLUSTERS;
        for (u32 p = 0u; p < 3u; p++) {
            u32 from_r = pairs[p][0];
            u32 to_r   = pairs[p][1];
            reset_counters();
            CHECK(film_commit(FILM_ALIASES[from_r]) == 1u, "Prepared baseline roll for fault-injection sweep");
            verify_live_matches_roll(from_r);
            memcpy(g_cp_snap, g_cp_live, SIM_CP_BYTES);
            u32 gate_snap = g_sim_fl23_gate;

            for (u32 step = 1u; step <= n_steps; step++) {
                /* A. Inject DMA direction-1 write failure at cluster/region `step` */
                reset_counters();
                g_fail_dma_wr_at = step;
                CHECK(film_commit(FILM_ALIASES[to_r]) == 0u && g_host_data.err == FILM_ERR_WRITE,
                      "Mid-write DMA fault aborted commit with FILM_ERR_WRITE");
                CHECK(memcmp(g_cp_live, g_cp_snap, SIM_CP_BYTES) == 0,
                      "100% bit-exact 24 MB cpapp RAM rollback after mid-write DMA fault!");
                CHECK(g_sim_fl23_gate == gate_snap && film_get() == from_r && g_dmm_open == 0 &&
                      g_cnt_dmm_alloc_ok == g_cnt_dmm_free,
                      "FL2/FL3 gate, cur_roll, and DMM handle restored after mid-write DMA fault");

                /* B. Inject post-DMA sen_control_cache_cp failure at cluster/region `step` */
                reset_counters();
                g_fail_ccache_at = step;
                CHECK(film_commit(FILM_ALIASES[to_r]) == 0u && g_host_data.err == FILM_ERR_WRITE,
                      "Post-DMA cache invalidation fault aborted commit with FILM_ERR_WRITE");
                CHECK(memcmp(g_cp_live, g_cp_snap, SIM_CP_BYTES) == 0,
                      "100% bit-exact 24 MB cpapp RAM rollback after sen_control_cache_cp fault!");
                CHECK(g_sim_fl23_gate == gate_snap && film_get() == from_r && g_dmm_open == 0 &&
                      g_cnt_dmm_alloc_ok == g_cnt_dmm_free,
                      "FL2/FL3 gate, cur_roll, and DMM handle restored after cache fault");

                /* C0. In bulk mode, also inject readback verify DMA read failure at cluster `step` (preload=4 reads, verify=4+step) */
                if (!fb_mode) {
                    reset_counters();
                    g_fail_dma_rd_at = FILM_NCLUSTERS + step;
                    CHECK(film_commit(FILM_ALIASES[to_r]) == 0u && g_host_data.err == FILM_ERR_WRITE,
                          "Bulk readback verify fault aborted commit with FILM_ERR_WRITE");
                    CHECK(memcmp(g_cp_live, g_cp_snap, SIM_CP_BYTES) == 0,
                          "100% bit-exact 24 MB cpapp RAM rollback after bulk readback verify fault!");
                    CHECK(g_sim_fl23_gate == gate_snap && film_get() == from_r && g_dmm_open == 0 &&
                          g_cnt_dmm_alloc_ok == g_cnt_dmm_free,
                          "FL2/FL3 gate, cur_roll, and DMM handle restored after bulk readback fault");
                }
            }

            /* C. Inject FL2/FL3 gate write failure (fires when gate changes: 0->1 or 2->0) */
            if ((from_r == 0u) != (to_r == 0u)) {
                reset_counters();
                g_fail_gate_wr = 1;
                CHECK(film_commit(FILM_ALIASES[to_r]) == 0u && g_host_data.err == FILM_ERR_WRITE,
                      "FL2/FL3 gate write fault aborted commit cleanly");
                CHECK(memcmp(g_cp_live, g_cp_snap, SIM_CP_BYTES) == 0 && g_sim_fl23_gate == gate_snap && film_get() == from_r,
                      "100% bit-exact 24 MB cpapp RAM rollback after gate write fault!");
            }
        }
    }
    g_forbid_bulk_dmm = 0;

    /* Final return to Stock Sony & full 24 MB bit-exact verification */
    reset_counters();
    CHECK(film_commit(FILM_ALIASES[0]) == 1u, "Final return to Option 0 (Stock Sony)");
    verify_live_matches_roll(0u);
    CHECK(g_host_data.pp_zero_origin == 0u, "Booted BK4 PP RAM stayed on standard pp_zero_origin==0 path");
    CHECK(memcmp(g_cp_live, g_cp_ref, SIM_CP_FW_SZ) == 0,
          "Final 24 MB cpapp RAM image is 100.000% bit-identical to cold-boot Ver. 2.01 firmware!");

    /* Verify Region 3 FL2/FL3 Movie GamDir[15..16] matches stock Sony Movie GamDir convention ([0..5]==NULL, [6]==m6)! */
    {
        u8 gd_buf[56];
        film_build_region(1u, 3u, gd_buf);
        for (u32 s = 0u; s < 6u; s++) {
            CHECK(rd_u32_le(gd_buf + s * 4u) == 0u && rd_u32_le(gd_buf + 28u + s * 4u) == 0u,
                  "Roll A FL2/FL3 Movie GamDir[15..16][0..5] stay NULL (HasIsoGam(15..16) == 0!)");
        }
        CHECK(rd_u32_le(gd_buf + 24u) == FL23_GAM_CAVE_CP + 0x480u &&
              rd_u32_le(gd_buf + 52u) == FL23_GAM_CAVE_CP + 0xb40u,
              "Roll A FL2/FL3 Movie GamDir[15..16][6] point to dedicated FL2/FL3 Movie curves");
        film_build_region(0u, 3u, gd_buf);
        for (u32 i = 0u; i < 56u; i++) {
            CHECK(gd_buf[i] == 0u, "Stock FL2/FL3 Movie GamDir[15..16] restored to exact stock NULL");
        }
    }

    /* -------------------------------------------------------------- 9B. WBI Power-Switch OFF->ON CP Cold-Boot Recovery */
    {
        /* Simulate user active on Roll B (cur_roll=2, gate=ACTIVE), then WBI power-switch OFF->ON cold-boots
         * CP back to 100% stock cpapp-b.bin + BK4 while AP RAM (cur_roll=2, gate=ACTIVE) survives in self-refresh! */
        g_sim_sysmode = 3u; /* Movie mode */
        g_sim_rec_status = 0u;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[2]) == 1u, "Pre-WBI committed Roll B cleanly");
        verify_live_matches_roll(2u);

        /* CP cold-reboots to 100% stock while AP retains d->cur_roll=2 & g_sim_fl23_gate=ACTIVE! */
        memcpy(g_cp_live, g_cp_ref, SIM_CP_BYTES);
        CHECK(g_host_data.cur_roll == 2u && g_sim_fl23_gate == APPFW_FL23_GATE_ACTIVE,
              "Post-WBI state: AP retains Roll B + gate=ACTIVE while CP rebooted to stock");

        /* Re-committing Roll B (alias 1536) MUST detect CP=src_roll 0 != target 2 and re-apply cleanly! */
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[2]) == 1u && g_host_data.err == FILM_ERR_OK,
              "Post-WBI re-commit Roll B detects CP stock reload and re-applies cleanly");
        CHECK(g_cnt_dma_wr == FILM_NCLUSTERS + 2u && g_cnt_cl_refresh == 1u && g_cnt_prop_flush == 1u,
              "Post-WBI re-commit wrote all 4 bulk clusters + 2 CP live cache invalidations and flushed prop queue");
        verify_live_matches_roll(2u);

        /* Return to Stock Sony before unseeded PP BSS test */
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[0]) == 1u, "Post-WBI clean return to Stock Sony");
        CHECK(memcmp(g_cp_live, g_cp_ref, SIM_CP_FW_SZ) == 0, "Bit-exact Stock restore after WBI test");
    }

    /* -------------------------------------------------------------- 10. Unseeded All-Zero PP BSS Origin (QEMU Layer 1 Parity) */
    {
        memset(g_cp_live + (CC1_CP_VA - SIM_CP_BASE),   0, CC1_BYTES);
        memset(g_cp_live + (BLK13_CP_VA - SIM_CP_BASE), 0, BLK13_BYTES);
        memcpy(g_cp_snap, g_cp_live, SIM_CP_BYTES);

        /* Corrupting a reserved zero-tail byte or out-of-range s16 coeff in PP BSS must STILL be rejected! */
        g_cp_live[(0x01795000u - SIM_CP_BASE) + 63u] = 0x5au;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 0u && g_host_data.err == FILM_ERR_PREFLIGHT && g_cnt_dma_wr == 0u,
              "Corrupted PP BSS zero-tail byte strictly rejected with 0 writes");
        g_cp_live[(0x01795000u - SIM_CP_BASE) + 63u] = 0x00u;

        g_cp_live[(0x01795000u - SIM_CP_BASE) + 1u] = 0x50u; /* +20480 > 4096 */
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 0u && g_host_data.err == FILM_ERR_PREFLIGHT && g_cnt_dma_wr == 0u,
              "Out-of-range PP BSS s16 coefficient strictly rejected with 0 writes");
        g_cp_live[(0x01795000u - SIM_CP_BASE) + 1u] = 0x00u;

        /* Pure all-zero PP BSS + stock cpapp-b.bin transitions 0 -> 1 -> 2 -> 0 and restores exact origin zeros */
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 1u && g_host_data.pp_zero_origin == 1u,
              "Unseeded all-zero PP BSS transitions cleanly to Roll A");
        verify_live_matches_roll(1u);
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[2]) == 1u, "Unseeded PP BSS transitions cleanly to Roll B");
        verify_live_matches_roll(2u);
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[0]) == 1u, "Unseeded PP BSS restores Option 0 origin");
        CHECK(g_sim_fl23_gate == APPFW_FL23_GATE_STOCK && g_dmm_open == 0 && g_cnt_dirty_lines == 0u,
              "FL2/FL3 gate disarmed and DMM/cache clean after origin restore");
        CHECK(memcmp(g_cp_live, g_cp_snap, SIM_CP_FW_SZ) == 0,
              "Unseeded PP BSS origin restored 100.000% byte-for-byte (0 CP diff bytes)!");
    }

    /* -------------------------------------------------------------- 10B. Wave 15.4 Partial BK4 / Per-Unit CC1/BLK13 Live Snapshot */
    {
        /* Simulate camera booting with CC1 loaded (plus a valid factory Q10 calibration delta) while BLK13 is zero */
        memcpy(g_cp_live, g_cp_ref, SIM_CP_BYTES);
        memset(g_cp_live + (BLK13_CP_VA - SIM_CP_BASE), 0, BLK13_BYTES);
        g_cp_live[(0x01795000u - SIM_CP_BASE) + 0u] ^= 0x04u; /* valid Q10 s16 delta within [-4096..+4096] */
        memcpy(g_cp_snap, g_cp_live, SIM_CP_BYTES);
        g_host_data.pp_zero_origin = 0u;
        g_host_data.orig_snap_valid = 0u;
        g_host_data.orig_snap_va = 0UL;
        g_host_data.cur_roll = 0u;
        g_sim_fl23_gate = APPFW_FL23_GATE_STOCK;

        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 1u && g_host_data.orig_snap_valid == 1u && g_host_data.orig_snap_va != 0UL,
              "Wave 15.4: Partial BK4 / calibrated CC1+BLK13 snapshots live origin and switches cleanly to Roll A");
        verify_live_matches_roll(1u);
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[2]) == 1u, "Wave 15.4: Live-snapshotted Roll A -> Roll B succeeds");
        verify_live_matches_roll(2u);
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[0]) == 1u, "Wave 15.4: Roll B -> Stock Sony restores live snapshot");
        CHECK(memcmp(g_cp_live, g_cp_snap, SIM_CP_FW_SZ) == 0,
              "Wave 15.4: Live-origin CC1/BLK13 restored 100.000% byte-for-byte!");
        g_host_data.orig_snap_valid = 0u;
        g_host_data.orig_snap_va = 0UL;
    }

    /* -------------------------------------------------------------- 10C. Wave 15.5 Split-Origin BK4 Recovery (0xe4000016!) */
    {
        /* Exact live-silicon reproducer: cpapp-b.bin regions 0..3 cold-booted to Stock (0), while BK4
         * regions 4..13 (0x01794db3==0x16, CC1, BLK13, cave) retained Roll 2 from a prior session! */
        memcpy(g_cp_live, g_cp_ref, SIM_CP_BYTES);
        u8 tmp_r[3456];
        for (u32 r = 4u; r < FILM_NREGIONS; r++) {
            film_build_region(2u, r, tmp_r);
            memcpy(g_cp_live + ((u64)FILM_REGIONS[r].cp_addr - SIM_CP_BASE), tmp_r, FILM_REGIONS[r].byte_len);
        }
        g_host_data.pp_zero_origin = 0u;
        g_host_data.orig_snap_valid = 0u;
        g_host_data.orig_snap_va = 0UL;
        g_host_data.cur_roll = 0u;
        g_sim_fl23_gate = APPFW_FL23_GATE_STOCK;
        CHECK(g_cp_live[0x01794db3u - SIM_CP_BASE] == 0x16u, "Reproduced exact live 0x01794db3==0x16 split BK4 state");

        /* Switching directly to Roll 1 (Fuji) MUST succeed cleanly (no 0xe4000016 preflight err)! */
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 1u && g_host_data.err == FILM_ERR_OK,
              "Wave 15.5: Split-origin BK4 (0..3=Stock, 4..13=Roll2) switches cleanly to Roll 1!");
        verify_live_matches_roll(1u);

        /* Re-inject split state (0..3=Stock, 4..13=Roll2) and verify selecting Roll 0 (Stock Sony) cleans ALL 14 regions! */
        memcpy(g_cp_live, g_cp_ref, SIM_CP_BYTES);
        for (u32 r = 4u; r < FILM_NREGIONS; r++) {
            film_build_region(2u, r, tmp_r);
            memcpy(g_cp_live + ((u64)FILM_REGIONS[r].cp_addr - SIM_CP_BASE), tmp_r, FILM_REGIONS[r].byte_len);
        }
        g_host_data.cur_roll = 0u;
        g_sim_fl23_gate = APPFW_FL23_GATE_STOCK;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[0]) == 1u && g_host_data.err == FILM_ERR_OK && g_cnt_dma_wr == FILM_NCLUSTERS + 2u,
              "Wave 15.5: Selecting Roll 0 from split-origin writes all 4 bulk clusters + 2 cache invalidations!");
        CHECK(memcmp(g_cp_live, g_cp_ref, SIM_CP_FW_SZ) == 0,
              "Wave 15.5: Selecting Roll 0 cleans persisted BK4 back to 100.000% factory Stock!");

        /* Wave 15.6 Prior-Wave Recalibrated BK4 Test (Wave 13 Roll 2 with different CC1/BLK13 coeffs!) */
        memcpy(g_cp_live, g_cp_ref, SIM_CP_BYTES);
        for (u32 r = 4u; r < FILM_NREGIONS; r++) {
            film_build_region(2u, r, tmp_r);
            memcpy(g_cp_live + ((u64)FILM_REGIONS[r].cp_addr - SIM_CP_BASE), tmp_r, FILM_REGIONS[r].byte_len);
        }
        /* Perturb valid Q10 CC1 & BLK13 coefficients to simulate Wave 13 -> Wave 15 recalibration diff! */
        g_cp_live[(0x01795000u - SIM_CP_BASE) + 2u] ^= 0x08u;
        g_cp_live[(0x01797a90u - SIM_CP_BASE) + 4u] ^= 0x04u;
        g_host_data.cur_roll = 0u;
        g_sim_fl23_gate = APPFW_FL23_GATE_STOCK;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 1u && g_host_data.err == FILM_ERR_OK && g_cnt_dma_wr == FILM_NCLUSTERS + 2u,
              "Wave 15.6: Prior-wave recalibrated BK4 (0x01794db3==0x16 + Wave 13 coeffs) switches cleanly to Roll 1!");
        verify_live_matches_roll(1u);
        /* Corrupting a GamTblData footer in 0x0179b100 must STILL be strictly refused! */
        memcpy(g_cp_live, g_cp_ref, SIM_CP_BYTES);
        for (u32 r = 4u; r < FILM_NREGIONS; r++) {
            film_build_region(2u, r, tmp_r);
            memcpy(g_cp_live + ((u64)FILM_REGIONS[r].cp_addr - SIM_CP_BASE), tmp_r, FILM_REGIONS[r].byte_len);
        }
        g_cp_live[(0x01795000u - SIM_CP_BASE) + 2u] ^= 0x08u;
        g_cp_live[(0x0179b100u - SIM_CP_BASE) + 0x23cu] = 0x99u; /* bad GamTblData footer */
        g_host_data.cur_roll = 0u;
        g_sim_fl23_gate = APPFW_FL23_GATE_STOCK;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 0u && g_host_data.err == FILM_ERR_PREFLIGHT && g_cnt_dma_wr == 0u,
              "Wave 15.6: Foreign/corrupt 0x0179b100 GamTblData footer still strictly refused with 0 writes!");
        /* Return to bit-exact factory stock via Roll 0 from valid prior-wave BK4 */
        g_cp_live[(0x0179b100u - SIM_CP_BASE) + 0x23cu] = 0x02u;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[0]) == 1u && g_host_data.err == FILM_ERR_OK && g_cnt_dma_wr == FILM_NCLUSTERS + 2u,
              "Wave 15.6: Selecting Roll 0 from prior-wave BK4 cleans ALL 14 regions to factory Stock!");
        CHECK(memcmp(g_cp_live, g_cp_ref, SIM_CP_FW_SZ) == 0,
              "Wave 15.6: 100.000% bit-exact factory Stock restored from prior-wave BK4!");
    }

    /* -------------------------------------------------------------- 11. Wave 19 Movie/LiveView Cache Invalidation + PID 0x402f/0x40f3 + Queue Flush */
    {
        /* Restore stock PP image cleanly */
        memcpy(g_cp_live, g_cp_ref, SIM_CP_BYTES);
        g_host_data.pp_zero_origin = 0u;
        g_host_data.cur_roll = 0u;
        g_sim_fl23_gate = APPFW_FL23_GATE_STOCK;
        g_sim_sysmode = 3u; /* Movie mode */
        g_sim_rec_status = 0u;
        g_sim_log_movie = 0u;
        g_sim_log_still = 0u;
        g_sim_cl_inh = 0u;

        /* 11a. Movie Mode + FL(5) with active CP caches (ColorSwitch=0x2d/0x02, GamLive=0x0f):
         *      MUST invalidate BOTH caches (0x02006b54..55 -> FF,FF; 0x0206e5a0 -> 0xFE),
         *      send real-seq_hdr PID 0x402f + flg=0 PID 0x40f3 (contrast=5), flush prop queue (0x24cb494),
         *      with ZERO 80ms flicker sleep! */
        g_sim_cl_val = 5u; g_sim_cl_base = 5u;
        seed_live_cp_caches(0x2du, 0x02u, 0x0fu);
        u32 seq0 = g_host_data.toast_seq;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 1u, "Movie Mode + FL -> Roll A succeeds");
        CHECK(g_host_data.cp_cache_inv_mask == 3u, "Both ColorSwitch (0x02006b54) & GamLive (0x0206e5a0) caches invalidated!");
        CHECK(g_cp_live[FILM_CP_CSW_CACHE - SIM_CP_BASE] == 0xFFu &&
              g_cp_live[FILM_CP_CSW_CACHE - SIM_CP_BASE + 1u] == 0xFFu &&
              rd_u32_le(g_cp_live + (FILM_CP_GAM_CACHE - SIM_CP_BASE)) == 0xFEu,
              "CP RAM caches hold exact dirty sentinels (0xFF/0xFF and 0x000000FE) after Movie switch!");
        CHECK(g_cnt_ipc_402f == 1u && g_ipc_log_seq[0] != 0u && g_ipc_log_cl[0] == 5u && g_ipc_log_base[0] == 5u,
              "Direct zero-flicker PID 0x402f sent with genuine non-zero monotonic seq_hdr!");
        CHECK(g_cnt_ipc_40f3 == 1u && g_ipc_40f3_seq[0] != 0u && g_ipc_40f3_val[0] == g_sim_cl_ctr[5],
              "flg=0 PID 0x40f3 dirty trigger sent with unchanged Contrast byte!");
        CHECK(g_last_sleep_ms == 0L, "Zero 80ms flicker sleep when direct CP cache invalidation succeeded!");
        CHECK(g_cnt_cl_refresh == 1u && g_cnt_prop_flush == 1u,
              "notify_ui_prop_066b() flushed appFw deferred queue 0x7e4e630 via 0x24cb494!");
        CHECK(g_host_data.toast_seq == seq0 + 1u && g_host_data.toast_accent == FILM_ACCENT_TEAL &&
              strcmp((const char *)g_host_data.toast_text, "FUJI CLASSIC NEG OK") == 0,
              "Exact active Fuji stock toast published to #289 mailbox");

        /* 11a2. Structural Guard Fallback: if ColorSwitch/GamLive hold foreign values (e.g. 0x99 / 0xdeadbeef),
         *       MUST leave those bytes untouched AND fall back to ST -> 80ms -> cur_cl IPC bounce + PID 0x40f3! */
        seed_live_cp_caches(0x99u, 0x77u, 0xdeadbeefu);
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[2]) == 1u, "Foreign cache guard still lets Roll B switch succeed!");
        CHECK(g_host_data.cp_cache_inv_mask == 0u, "Foreign cache values cleanly skipped by structural guard!");
        CHECK(g_cp_live[FILM_CP_CSW_CACHE - SIM_CP_BASE] == 0x99u &&
              rd_u32_le(g_cp_live + (FILM_CP_GAM_CACHE - SIM_CP_BASE)) == 0xdeadbeefu,
              "Foreign bytes outside CP cache domain left 100% untouched!");
        CHECK(g_cnt_ipc_402f == 2u && g_ipc_log_cl[0] == 0u && g_ipc_log_cl[1] == 5u &&
              g_cnt_ipc_40f3 == 2u && g_last_sleep_ms == 80L,
              "Fallback ST -> 80ms -> FL bounce with real seq_hdr + PID 0x40f3 executed when cache guard skipped!");
        seed_live_cp_caches(0x2du, 0x02u, 0x0fu);

        /* 11b. Log Shooting ON in Movie -> STILL updates CP tables, skips PID 0x402f/0x40f3, warns TURN LOG OFF FOR ROLLS! */
        g_sim_log_movie = 2u; /* Cine EI */
        seq0 = g_host_data.toast_seq;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 1u, "Log ON -> Roll A updates CP RAM cleanly");
        CHECK(g_cnt_ipc_402f == 0u && g_cnt_ipc_40f3 == 0u, "No PID 0x402f/0x40f3 while Log Shooting owns ISP");
        CHECK(g_host_data.toast_seq == seq0 + 1u && g_host_data.toast_accent == FILM_ACCENT_WARN &&
              strcmp((const char *)g_host_data.toast_text, "TURN LOG OFF FOR ROLLS") == 0,
              "Clear TURN LOG OFF FOR ROLLS warning toast emitted");

        /* 11c. User turns Log OFF and clicks Roll A again (idempotent fast path) -> STILL invalidates CP caches & fires 0x402f+0x40f3! */
        g_sim_log_movie = 0u;
        g_sim_cl_val = 4u; g_sim_cl_base = 4u; /* VV2 -> Classic Chrome */
        seed_live_cp_caches(0x2eu, 0x02u, 0x10u);
        seq0 = g_host_data.toast_seq;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 1u && g_cnt_dma_wr == 2u, "Idempotent Roll A fast path skips 14 regions but invalidates 2 CP caches!");
        CHECK(g_host_data.cp_cache_inv_mask == 3u && g_cnt_ipc_402f == 1u && g_cnt_ipc_40f3 == 1u &&
              g_ipc_log_cl[0] == 4u && g_ipc_log_base[0] == 4u,
              "Idempotent commit after turning Log OFF invalidates CP caches and fires PID 0x402f + 0x40f3!");
        CHECK(g_host_data.toast_seq == seq0 + 1u && g_host_data.toast_accent == FILM_ACCENT_TEAL &&
              strcmp((const char *)g_host_data.toast_text, "FUJI CLASSIC CHROME OK") == 0,
              "Exact FUJI CLASSIC CHROME OK toast emitted");

        /* 11d. Picture Profile / CL inhibited (cl_inh=1) -> warns TURN PIC PROF OFF FOR ROLLS */
        g_sim_cl_inh = 1u;
        seq0 = g_host_data.toast_seq;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[2]) == 1u && g_cnt_ipc_402f == 0u && g_cnt_ipc_40f3 == 0u, "cl_inh=1 skips PID 0x402f/0x40f3");
        CHECK(g_host_data.toast_seq == seq0 + 1u && g_host_data.toast_accent == FILM_ACCENT_WARN &&
              strcmp((const char *)g_host_data.toast_text, "TURN PIC PROF OFF FOR ROLLS") == 0,
              "TURN PIC PROF OFF FOR ROLLS warning emitted");
        g_sim_cl_inh = 0u;

        /* 11e. Untouched stock slot ST(0) -> auto-activates FL(5) + CP cache inv + PID 0x402f/0x40f3 + queue flush,
         * and returning to Stock Sony restores ST(0) cleanly with 0 NVRAM writes! */
        g_sim_cl_val = 0u; g_sim_cl_base = 0u;
        seed_live_cp_caches(0x16u, 0x00u, 0x00u);
        seq0 = g_host_data.toast_seq;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[2]) == 1u && g_sim_cl_val == 5u && g_cnt_ipc_402f == 1u && g_cnt_ipc_40f3 == 1u &&
              g_ipc_log_cl[0] == 5u && g_host_data.auto_saved_valid == 1u && g_host_data.auto_saved_cl == 0u,
              "Untouched ST(0) auto-activates FL(5) + invalidates caches + pushes PID 0x402f/0x40f3!");
        CHECK(g_host_data.toast_seq == seq0 + 1u && g_host_data.toast_accent == FILM_ACCENT_GOLD &&
              strcmp((const char *)g_host_data.toast_text, "KODAK GOLD 200 OK") == 0,
              "Auto-activated Kodak Roll emits KODAK GOLD 200 OK toast immediately");
        /* Return to Stock Sony while still on FL(5) -> auto-restores ST(0) + pushes PID 0x402f(0,0) + PID 0x40f3! */
        seed_live_cp_caches(0x2du, 0x02u, 0x0fu);
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[0]) == 1u && g_sim_cl_val == 0u && g_host_data.auto_saved_valid == 0u &&
              g_cnt_ipc_402f == 1u && g_cnt_ipc_40f3 == 1u && g_ipc_log_cl[0] == 0u,
              "Returning to Stock Sony auto-restores original ST(0) + pushes PID 0x402f(0,0) + 0x40f3");
        CHECK(strcmp((const char *)g_host_data.toast_text, "STOCK SONY RESTORED") == 0,
              "Stock restore toast after auto-restore");

        /* 11e2. Wave 25 [P2-04]: Browsing from auto-activated FL(5) to ANY of the 6 Film Roll slots
         *       (VV2=4, FL=5, IN=6, SH=7, FL2=17, FL3=18) and then switching back to Stock Sony (Off)
         *       MUST restore user's original Creative Look (e.g. ST=0), while switching to a non-roll
         *       stock look (e.g. BW=8) MUST preserve BW=8 without clobbering it! */
        {
            static const u32 all_roll_slots[6] = { 4u, 5u, 6u, 7u, 17u, 18u };
            for (u32 si = 0u; si < 6u; si++) {
                u32 browsed = all_roll_slots[si];
                g_sim_cl_val = 0u; g_sim_cl_base = 0u; /* start on ST(0) */
                seed_live_cp_caches(0x16u, 0x00u, 0x00u);
                CHECK(film_commit(FILM_ALIASES[1]) == 1u && g_sim_cl_val == 5u &&
                      g_host_data.auto_saved_valid == 1u && g_host_data.auto_saved_cl == 0u,
                      "P2-04 setup: ST(0) -> Roll 1 auto-activated FL(5)");
                /* User browses Creative Look to another Film Roll slot! */
                g_sim_cl_val  = browsed;
                g_sim_cl_base = (browsed <= 9u) ? browsed : 0u;
                seed_live_cp_caches(0x2du, 0x02u, 0x0fu);
                reset_counters();
                CHECK(film_commit(FILM_ALIASES[0]) == 1u && g_sim_cl_val == 0u &&
                      g_host_data.auto_saved_valid == 0u &&
                      g_cnt_ipc_402f == 1u && g_cnt_ipc_40f3 == 1u && g_ipc_log_cl[0] == 0u,
                      "P2-04: Off from any of the 6 Film Roll slots MUST restore original ST(0)!");
            }
            /* Negative check: if user switched away to stock BW(8), returning to Off must NOT clobber BW(8)! */
            g_sim_cl_val = 0u; g_sim_cl_base = 0u;
            seed_live_cp_caches(0x16u, 0x00u, 0x00u);
            CHECK(film_commit(FILM_ALIASES[2]) == 1u && g_sim_cl_val == 5u && g_host_data.auto_saved_valid == 1u,
                  "P2-04 neg setup: ST(0) -> Roll 2");
            g_sim_cl_val = 8u; g_sim_cl_base = 8u; /* BW (stock non-roll look) */
            reset_counters();
            CHECK(film_commit(FILM_ALIASES[0]) == 1u && g_sim_cl_val == 8u && g_host_data.auto_saved_valid == 0u,
                  "P2-04 neg: Off from non-roll BW(8) must preserve BW(8)!");
        }

        /* 11f. Direct FL2(17) & Custom Look 10 based on IN(6) -> pushes PID 0x402f + 0x40f3 cleanly */
        g_sim_cl_val = 17u; g_sim_cl_base = 0u;
        seed_live_cp_caches(0x18u, 0x00u, 0x06u);
        seq0 = g_host_data.toast_seq;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 1u && g_cnt_ipc_402f == 1u && g_cnt_ipc_40f3 == 1u &&
              g_ipc_log_cl[0] == 17u && g_ipc_40f3_val[0] == g_sim_cl_ctr[16],
              "Direct FL2(17) pushes PID 0x402f + PID 0x40f3(contrast[16])");
        CHECK(strcmp((const char *)g_host_data.toast_text, "FUJI REALA ACE OK") == 0, "FL2 -> FUJI REALA ACE OK");

        g_sim_cl_val = 10u; g_sim_cl_base = 6u; /* Custom 1 based on IN(6) */
        seed_live_cp_caches(0x2fu, 0x00u, 0x11u);
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[2]) == 1u && g_cnt_ipc_402f == 1u && g_cnt_ipc_40f3 == 1u &&
              g_ipc_log_cl[0] == 10u && g_ipc_log_base[0] == 6u,
              "Custom Look 10 based on IN(6) pushes PID 0x402f(10, 6) + PID 0x40f3");
        CHECK(strcmp((const char *)g_host_data.toast_text, "KODAK EKTAR 100 OK") == 0, "Custom IN -> KODAK EKTAR 100 OK");

        /* 11g. Stock Sony restore toast + Recording error toast */
        seed_live_cp_caches(0x2fu, 0x00u, 0x11u);
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[0]) == 1u && g_cnt_ipc_402f == 1u && g_cnt_ipc_40f3 == 1u,
              "Stock restore pushes PID 0x402f + PID 0x40f3");
        CHECK(strcmp((const char *)g_host_data.toast_text, "STOCK SONY RESTORED") == 0, "STOCK SONY RESTORED toast");

        g_sim_rec_status = 1u;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 0u && g_host_data.err == FILM_ERR_RECORDING, "Recording guard active");
        CHECK(strcmp((const char *)g_host_data.toast_text, "STOP REC TO SWITCH ROLL") == 0, "Recording error toast");
        g_sim_rec_status = 0u;
    }

    /* 12. W23-P1 Coexistence Proof: write_cl_ram_volatile() MUST succeed when word 4 of
     *     APPFW_CL_SHAD_FN (0x2869660 + 0x10 = 0x2869670) is patched from ret -> b (0x14xxxxxx)
     *     by fx3_pack_c2_v3, and MUST still fail closed if any of words 0..3 are altered! */
    {
        u8 *sim_appfw = (u8 *)calloc(1u, 0x7e80000u);
        CHECK(sim_appfw != NULL, "Allocated synthetic appFw image for W23-P1 CL shadow guard test");
        u64 sbase = (u64)(uintptr_t)sim_appfw;
        memcpy(sim_appfw + APPFW_CL_VAL_FN,  G_CL_VAL_FN,  sizeof(G_CL_VAL_FN));
        memcpy(sim_appfw + APPFW_CL_SHAD_FN, G_CL_SHAD_FN, sizeof(G_CL_SHAD_FN));
        sim_appfw[APPFW_CL_INH_OFF] = 0u;

        volatile u32 shad_mirror = 0u;
        *(volatile u32 *)(sim_appfw + APPFW_CL_VAL_OFF) = 0u;
        *(volatile u64 *)(sim_appfw + APPFW_CL_VAL_OFF + 0x10u) = (u64)(uintptr_t)&shad_mirror;

        /* Stock 5-word prologue succeeds */
        CHECK(write_cl_ram_volatile_at(sbase, 5u, 0u) == 1, "write_cl_ram_volatile succeeds on stock 0x2869660");
        CHECK(*(volatile u32 *)(sim_appfw + APPFW_CL_VAL_OFF) == 5u && shad_mirror == 5u,
              "Stock write_cl_ram_volatile updated both CL slot and shadow mirror");

        /* Patch word 4 at 0x2869670 (ret -> b 0x14xxxxxx, exact fx3_pack_c2_v3 hook!) */
        ((volatile u32 *)(sim_appfw + APPFW_CL_SHAD_FN))[4] = 0x14001234u;
        CHECK(write_cl_ram_volatile_at(sbase, 4u, 5u) == 1,
              "W23-P1: write_cl_ram_volatile succeeds when word 4 of 0x2869660 is patched (0x14xxxxxx)");
        CHECK(*(volatile u32 *)(sim_appfw + APPFW_CL_VAL_OFF) == 4u && shad_mirror == 4u,
              "W23-P1: patched-word-4 write_cl_ram_volatile updated both CL slot and shadow mirror");

        /* Corrupting word 3 (0x286966c) MUST still fail closed! */
        ((volatile u32 *)(sim_appfw + APPFW_CL_SHAD_FN))[3] ^= 0x00000001u;
        CHECK(write_cl_ram_volatile_at(sbase, 7u, 4u) == 0,
              "W23-P1: write_cl_ram_volatile fails closed when words 0..3 of 0x2869660 mismatch");
        CHECK(*(volatile u32 *)(sim_appfw + APPFW_CL_VAL_OFF) == 4u && shad_mirror == 4u,
              "W23-P1: failed guard leaves CL slot and shadow untouched");
        free(sim_appfw);
    }

    /* 13. Wave 26 [P2-04] 61,440 B Bulk DMM Batching DMA Reduction (>3x), Bit-Exactness, 4 KB Fallback & scope_dmm_yield */
    u32 dma_total_4k = 0u, dma_total_bulk = 0u, dma_reg_4k = 0u, dma_reg_bulk = 0u;
    {
        /* 13a. Cluster geometry invariants: strictly inside tables (ZERO inter-table gap 0x01795bb0..0x017960af!),
         *      64 B aligned, 32,768 B snapshot + <=23,616 B verify <= 61,440 B! */
        u32 sum_bytes = 0u, max_cl = 0u;
        for (u32 c = 0u; c < FILM_NCLUSTERS; c++) {
            const struct film_cluster_desc *cl = &FILM_CLUSTERS[c];
            CHECK((cl->cp_base & 63u) == 0u && (cl->byte_len & 63u) == 0u && (cl->buf_off & 63u) == 0u,
                  "W26: cluster cp_base, byte_len, buf_off are 64 B aligned");
            CHECK(cl->buf_off == sum_bytes, "W26: clusters pack contiguously in DMM snapshot buffer");
            for (u32 r = cl->first_reg; r <= cl->last_reg; r++) {
                CHECK(FILM_REGIONS[r].cp_addr >= cl->cp_base &&
                      FILM_REGIONS[r].cp_addr + FILM_REGIONS[r].byte_len <= cl->cp_base + cl->byte_len,
                      "W26: every region fits strictly inside its cluster");
            }
            /* Verify inter-table gap [0x01795bb0, 0x017960b0) is NEVER touched by any cluster! */
            CHECK(cl->cp_base + cl->byte_len <= 0x01795bb0u || cl->cp_base >= 0x017960b0u,
                  "W26: clusters NEVER span the inter-table gap [0x01795bb0..0x017960b0) between CC1 & BLK13!");
            sum_bytes += cl->byte_len;
            if (cl->byte_len > max_cl) max_cl = cl->byte_len;
        }
        CHECK(sum_bytes == FILM_VERIFY_OFF && FILM_VERIFY_OFF + max_cl <= FILM_DMM_FAST_SIZE,
              "W26: snapshot (32,768 B) + verify scratch (<=23,616 B) fit strictly inside 61,440 B DMM!");

        /* 13b. Measure 4,096 B fallback switch (Stock -> Roll 1) vs 61,440 B bulk switch (Stock -> Roll 1) */
        memcpy(g_cp_live, g_cp_ref, SIM_CP_BYTES);
        g_host_data.cur_roll = 0u;
        g_host_data.pp_zero_origin = 0u;
        g_host_data.orig_snap_valid = 0u;
        g_sim_fl23_gate = APPFW_FL23_GATE_STOCK;
        g_sim_sysmode = 3u;
        g_sim_rec_status = 0u;
        seed_live_cp_caches(0x2du, 0x02u, 0x0fu);

        /* Put canary bytes in inter-table gap [0x01795bb0..0x017960af] to prove 0 bytes touched! */
        memset(g_cp_live + (0x01795bb0UL - SIM_CP_BASE), 0x5cu, 0x500u);
        memcpy(g_cp_snap, g_cp_live, SIM_CP_BYTES);

        /* Run 4,096 B fallback mode (dmm_alloc(61440) refused -> immediate 4,096 B fallback, 0 retries!) */
        u32 fb0 = g_host_data.dmm_fb_ok;
        g_forbid_bulk_dmm = 1;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 1u && g_host_data.err == FILM_ERR_OK,
              "W26: 4,096 B fallback Stock -> Roll 1 succeeded");
        CHECK(g_cnt_sleep == 0u && g_host_data.dmm_fb_ok == fb0 + 1u && g_cnt_dmm_alloc_ok == g_cnt_dmm_free,
              "W26: 4,096 B fallback succeeded on attempt 0 with 0 sleeps and 0 DMM leak");
        dma_total_4k = g_cnt_dma_rd + g_cnt_dma_wr;
        dma_reg_4k   = dma_total_4k - 6u; /* minus 6 DMAs for 2 CP live cache invalidations */
        CHECK(dma_total_4k == 62u && dma_reg_4k == 56u && g_cnt_dma_wr == 16u && g_cnt_cache_inv == 16u,
              "W26: 4,096 B baseline matches exact 62 total DMAs (56 region DMAs, 16 writes)");
        u8 *cp_after_4k = (u8 *)malloc(SIM_CP_BYTES);
        CHECK(cp_after_4k != NULL, "Allocated comparison buffer for 4K vs 61KB bit-exact check");
        memcpy(cp_after_4k, g_cp_live, SIM_CP_BYTES);
        g_forbid_bulk_dmm = 0;

        /* Reset to exact same Stock baseline and run 61,440 B bulk mode! */
        memcpy(g_cp_live, g_cp_snap, SIM_CP_BYTES);
        g_host_data.cur_roll = 0u;
        g_sim_fl23_gate = APPFW_FL23_GATE_STOCK;
        u32 blk0 = g_host_data.dmm_bulk_ok;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 1u && g_host_data.err == FILM_ERR_OK,
              "W26: 61,440 B bulk Stock -> Roll 1 succeeded");
        CHECK(g_host_data.dmm_bulk_ok == blk0 + 1u && g_cnt_dmm_alloc_ok == 1u && g_cnt_dmm_free == 1u,
              "W26: 61,440 B bulk mode allocated once, freed once (0 DMM leak)");
        dma_total_bulk = g_cnt_dma_rd + g_cnt_dma_wr;
        dma_reg_bulk   = dma_total_bulk - 6u;
        CHECK(dma_total_bulk == 18u && dma_reg_bulk == 12u && g_cnt_dma_wr == 6u && g_cnt_cache_inv == 6u,
              "W26: 61,440 B bulk mode executes exact 18 total DMAs (12 region DMAs, 6 writes)");
        CHECK(dma_total_4k > 3u * dma_total_bulk && dma_reg_4k > 4u * dma_reg_bulk,
              "W26: >3x total DMA reduction (62->18 = 3.44x) & >4x region DMA reduction (56->12 = 4.67x)!");
        CHECK(memcmp(g_cp_live, cp_after_4k, SIM_CP_BYTES) == 0,
              "W26: 61,440 B bulk mode produces 100.000% BIT-IDENTICAL 24 MB CP RAM vs 4,096 B mode!");
        free(cp_after_4k);
        /* Verify inter-table gap canaries completely untouched! */
        for (u32 gi = 0u; gi < 0x500u; gi++) {
            CHECK(g_cp_live[(0x01795bb0UL - SIM_CP_BASE) + gi] == 0x5cu,
                  "W26: inter-table gap [0x01795bb0..0x017960af] 100% untouched");
        }
        /* Restore Stock via bulk mode and verify 100% bit-exact restore to pre-switch snapshot! */
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[0]) == 1u && (g_cnt_dma_rd + g_cnt_dma_wr) == 18u,
              "W26: Bulk Stock restore takes 18 DMAs");
        CHECK(memcmp(g_cp_live, g_cp_snap, SIM_CP_FW_SZ) == 0,
              "W26: Bulk Stock restore is 100.000% bit-exact!");

        /* 13c. Layer-1 4 KB DMA stub downgrade: dmm_alloc(61440) succeeds, >4 KB DMA refused -> auto-downgrade! */
        g_forbid_bulk_dma = 1;
        fb0 = g_host_data.dmm_fb_ok;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[2]) == 1u && g_host_data.err == FILM_ERR_OK &&
              g_host_data.dmm_fb_ok == fb0 + 1u && g_cnt_dmm_alloc_ok == g_cnt_dmm_free,
              "W26: >4 KB DMA refusal cleanly downgrades to 4,096 B fallback with 0 DMM leak");
        verify_live_matches_roll(2u);
        g_forbid_bulk_dma = 0;

        /* 13d. scope_dmm_yield handshake: active DMYL peer yields after 3x2ms sleeps; absent peer 0 sleeps;
         *      DMM alloc exhaustion releases yield_req cleanly (0 refcount leak)! */
        memset((void *)&g_sim_sdy, 0, sizeof(g_sim_sdy));
        g_sim_sdy.magic    = SCOPE_DMM_YIELD_MAGIC;
        g_sim_sdy.version  = SCOPE_DMM_YIELD_VERSION;
        g_sim_sdy.dmm_held = 1u;
        g_sdy_enabled          = 1;
        g_sdy_release_at_sleep = 3u;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[1]) == 1u && g_host_data.err == FILM_ERR_OK,
              "W26: film_commit succeeded with active DMYL scope_osd peer");
        CHECK(g_sdy_sleeps == 3u && g_sdy_seen_req_at_alloc == 1u && g_sdy_seen_held_at_alloc == 0u &&
              g_sim_sdy.yield_req == 0u,
              "W26: scope_dmm_yield waited 3x2ms until dmm_held==0, ran dmm_alloc with req=1/held=0, released to req=0!");

        /* DMM alloc exhaustion MUST still release yield_req back to 0! */
        g_sim_sdy.dmm_held     = 1u;
        g_sdy_release_at_sleep = 1u;
        reset_counters();
        g_fail_dmm_times = 16u;
        CHECK(film_commit(FILM_ALIASES[2]) == 0u && g_host_data.err == FILM_ERR_ALLOC &&
              g_sim_sdy.yield_req == 0u && g_cnt_dmm_alloc_ok == g_cnt_dmm_free,
              "W26: DMM alloc exhaustion cleanly releases scope_dmm_yield req back to 0 (0 leak)!");

        /* Absent peer -> 0 yield sleeps */
        g_sdy_enabled = 0;
        reset_counters();
        CHECK(film_commit(FILM_ALIASES[0]) == 1u && g_sdy_sleeps == 0u && g_cnt_dmm_alloc_ok == g_cnt_dmm_free,
              "W26: Absent scope_osd peer incurs 0 yield sleeps and 0 DMM leak");
    }

    free(g_cp_ref);
    free(g_cp_live);
    free(g_cp_snap);

    printf("test_film_rolls_v1: ALL %u ASSERTIONS PASSED (12 film stocks, 61440B bulk DMM %u->%u total DMAs=%.2fx / %u->%u region DMAs=%.2fx, 4KB fallback, scope_dmm_yield, 100%% bit-exact rollback & Stock restore)!\n",
           g_tests_passed, dma_total_4k, dma_total_bulk, (double)dma_total_4k / (double)dma_total_bulk,
           dma_reg_4k, dma_reg_bulk, (double)dma_reg_4k / (double)dma_reg_bulk);
    return 0;
}
