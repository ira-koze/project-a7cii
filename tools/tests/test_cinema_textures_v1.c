/*
 * test_cinema_textures_v1.c — Host & WSL2 QEMU AArch64 Unit Test Suite for `cinema_textures_c2_v1`
 *
 * Verifies:
 *   1. Hard DMA address fence strictly rejects MBL CCNR (0x018aa114) and OLED EVF (0x0227ad94)
 *      plus out-of-window addresses, leaving CCNR & EVF 0 B touched across all runs.
 *   2. REC-active guard (rec_status != 0) refuses write & emits exact UXMB warn toast
 *      "TEXTURE * STOP REC TO SWITCH" (UX_SRC_TEXTURE = 20u).
 *   3. All 6 ARRI-style rows (Stock (Off), G733 Organic 500T, P180 Soft Pro-Mist,
 *      D210 Deep Contrast shadow-weighted 80%->50%, S16 Fine Grain, Restore Stock Now).
 *   4. Exact scaling math on MBL YKNR, CAMNRS, CalcNrLfnr, YAP monotonic u32 LUT & u16 params.
 *   5. Live PID 0x40f3 refresh trigger count on every commit/restore.
 *   6. DMA write error & readback verification mismatch trigger automatic bit-exact rollback.
 *   7. Level 38 Put-Back automatic restore hook (`tex_restore_stock`) restores bit-exact stock.
 *   8. Zero DMM leaks (allocs == frees) + DMM retry recovery + bad alias/mode rejection.
 */
#define HOST_TEST 1
#define UXMB_HOST_HOOK 1
#define SCOPE_DMM_YIELD_HOST_HOOK 1

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

/* Simulated CP RAM covering 0x0189B000..0x02284000 (sparse virtual model via 6 regions) */
typedef struct {
    uint64_t base;
    uint32_t size;
    uint8_t *buf;
} sim_region_t;

static uint8_t g_reg_yap[0x1000];
static uint8_t g_reg_camnrs[0x2000];
static uint8_t g_reg_lfnr[0x2000];
static uint8_t g_reg_ccnr[0x3000];
static uint8_t g_reg_yknr[0x3000];
static uint8_t g_reg_evf[0xA000];

static uint8_t g_ccnr_orig[0x2A00];
static uint8_t g_evf_orig[0x84BA];

static sim_region_t g_regions[] = {
    { 0x0189B000ULL, sizeof(g_reg_yap),    g_reg_yap    },
    { 0x018A3000ULL, sizeof(g_reg_camnrs), g_reg_camnrs },
    { 0x018A8000ULL, sizeof(g_reg_lfnr),   g_reg_lfnr   },
    { 0x018AA000ULL, sizeof(g_reg_ccnr),   g_reg_ccnr   },
    { 0x01AB1000ULL, sizeof(g_reg_yknr),   g_reg_yknr   },
    { 0x0227A000ULL, sizeof(g_reg_evf),    g_reg_evf    },
};

static uint8_t *sim_ptr(uint64_t addr, uint32_t len) {
    for (size_t i = 0; i < sizeof(g_regions) / sizeof(g_regions[0]); i++) {
        if (addr >= g_regions[i].base && addr + len <= g_regions[i].base + g_regions[i].size) {
            return g_regions[i].buf + (addr - g_regions[i].base);
        }
    }
    return NULL;
}

static uint32_t g_sysmode = 3u; /* Movie mode */
static uint32_t g_rec_status = 0u;
static int      g_dmm_fail_count = 0;
static int      g_dmm_allocs = 0;
static int      g_dmm_frees = 0;
static int      g_dma_reads = 0;
static int      g_dma_writes = 0;
static int      g_fail_write_at = -1;
static int      g_corrupt_readback_at = -1;
static int      g_redraws = 0;
static int      g_ipc_40f3_host_cnt = 0;
static struct ux_toast_bus g_toast_bus;

/* Wave 26 scope_dmm_yield mock peer */
static volatile struct scope_dmm_yield_ctrl g_sim_sdy;
static int      g_sdy_enabled            = 0;
static uint32_t g_sdy_sleeps             = 0u;
static uint32_t g_sdy_release_at_sleep   = 0u;
static uint32_t g_sdy_seen_req_at_alloc  = 0u;
static uint32_t g_sdy_seen_held_at_alloc = 0u;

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

uint32_t host_sysmode(void)         { return g_sysmode; }
uint32_t host_rec_status(void)      { return g_rec_status; }
uint32_t host_label_init(void)      { return 1u; }
void     host_sleep_retry(void)     {}
void     host_request_redraw(void)  { g_redraws++; }
int      host_ipc_40f3_refresh(void){ g_ipc_40f3_host_cnt++; return 1; }

int host_dmm_alloc(void) {
    if (g_sdy_enabled) {
        g_sdy_seen_req_at_alloc  = __atomic_load_n(&g_sim_sdy.yield_req, __ATOMIC_ACQUIRE);
        g_sdy_seen_held_at_alloc = __atomic_load_n(&g_sim_sdy.dmm_held,  __ATOMIC_ACQUIRE);
    }
    if (g_dmm_fail_count > 0) { g_dmm_fail_count--; return -1; }
    g_dmm_allocs++;
    return 0;
}
void host_dmm_free(void) { g_dmm_frees++; }

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_toast_bus;
}

int host_cp_read(uint64_t addr, uint8_t *dst, uint32_t len) {
    uint8_t *p = sim_ptr(addr, len);
    if (!p) return 0;
    memcpy(dst, p, len);
    if (g_corrupt_readback_at >= 0 && g_dma_reads == g_corrupt_readback_at) {
        dst[0] ^= 0x5Au;
    }
    g_dma_reads++;
    return 1;
}

int host_cp_write(uint64_t addr, const uint8_t *src, uint32_t len) {
    /* HARD ASSERTION: host layer MUST NEVER see a write to CCNR or EVF! */
    if (addr + len > 0x018AA114ULL && addr < 0x018ACB14ULL) {
        fprintf(stderr, "FATAL: Attempted CP write into MBL CCNR 0x%llx!\n", (unsigned long long)addr);
        exit(98);
    }
    if (addr + len > 0x0227AD94ULL && addr < 0x0228324EULL) {
        fprintf(stderr, "FATAL: Attempted CP write into OLED EVF 0x%llx!\n", (unsigned long long)addr);
        exit(99);
    }
    uint8_t *p = sim_ptr(addr, len);
    if (!p) return 0;
    if (g_fail_write_at >= 0 && g_dma_writes == g_fail_write_at) {
        g_dma_writes++;
        return 0;
    }
    memcpy(p, src, len);
    g_dma_writes++;
    return 1;
}

uint8_t g_host_snap_buf[8192];

#include "cinema_textures_block.c"

struct data g_host_data;

static int g_checks = 0;
#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%d]: %s (line %d)\n", g_checks, msg, __LINE__); \
        return 1; \
    } \
} while (0)

static void seed_sim(void) {
    memset(g_reg_yap,    0xA5, sizeof(g_reg_yap));
    memset(g_reg_camnrs, 0xA5, sizeof(g_reg_camnrs));
    memset(g_reg_lfnr,   0xA5, sizeof(g_reg_lfnr));
    memset(g_reg_ccnr,   0xA5, sizeof(g_reg_ccnr));
    memset(g_reg_yknr,   0xA5, sizeof(g_reg_yknr));
    memset(g_reg_evf,    0xA5, sizeof(g_reg_evf));
    memset(&g_host_data, 0, sizeof(g_host_data));
    memset(g_host_snap_buf, 0, sizeof(g_host_snap_buf));
    memset(&g_toast_bus, 0, sizeof(g_toast_bus));

    g_sysmode = 3u;
    g_rec_status = 0u;
    g_dmm_fail_count = 0;
    g_dmm_allocs = g_dmm_frees = 0;
    g_dma_reads = g_dma_writes = 0;
    g_fail_write_at = -1;
    g_corrupt_readback_at = -1;
    g_redraws = 0;
    g_ipc_40f3_host_cnt = 0;

    /* Seed realistic deterministic stock values in all 14 decoupled sub-spans */
    for (uint32_t s = 0; s < TEX_NSPANS; s++) {
        const struct tex_span *sp = &TEX_SPANS[s];
        uint8_t *p = sim_ptr((uint64_t)sp->cp_addr, sp->len);
        if (sp->kind == SPAN_YKNR_U16) {
            uint32_t nw = sp->len / 2u;
            for (uint32_t i = 0; i < nw; i++) {
                uint16_t v = (uint16_t)(1000u + (i % 96u) * 10u);
                wr_u16_le(p + 2u * i, v);
            }
        } else if (sp->kind == SPAN_CAMNRS_U16) {
            uint32_t nw = sp->len / 2u;
            for (uint32_t i = 0; i < nw; i++) {
                uint16_t v = (uint16_t)(400u + (i % 32u) * 20u);
                wr_u16_le(p + 2u * i, v);
            }
        } else if (sp->kind == SPAN_YAP_LUT_U32) {
            uint32_t nw = sp->len / 4u;
            for (uint32_t i = 0; i < nw; i++) {
                uint32_t v = i * 400u; /* Monotonic 0..12400 <= 0x3fff */
                wr_u32_le(p + 4u * i, v);
            }
        } else {
            uint32_t nw = sp->len / 2u;
            for (uint32_t i = 0; i < nw; i++) {
                uint16_t v = (uint16_t)(200u + i * 100u);
                wr_u16_le(p + 2u * i, v);
            }
        }
    }

    /* Seed unique sentinel patterns in MBL CCNR (0x018aa114) and OLED EVF (0x0227ad94) */
    uint8_t *p_ccnr = sim_ptr(TEX_CCNR_DENY_LO, sizeof(g_ccnr_orig));
    for (size_t i = 0; i < sizeof(g_ccnr_orig); i++) {
        uint8_t v = (uint8_t)((i * 29u + 0x3Cu) & 0xffu);
        g_ccnr_orig[i] = v;
        p_ccnr[i] = v;
    }
    uint8_t *p_evf = sim_ptr(TEX_EVF_DENY_LO, sizeof(g_evf_orig));
    for (size_t i = 0; i < sizeof(g_evf_orig); i++) {
        uint8_t v = (uint8_t)((i * 41u + 0x71u) & 0xffu);
        g_evf_orig[i] = v;
        p_evf[i] = v;
    }
}

static int ccnr_and_evf_untouched(void) {
    uint8_t *p_ccnr = sim_ptr(TEX_CCNR_DENY_LO, sizeof(g_ccnr_orig));
    uint8_t *p_evf  = sim_ptr(TEX_EVF_DENY_LO,  sizeof(g_evf_orig));
    return (memcmp(p_ccnr, g_ccnr_orig, sizeof(g_ccnr_orig)) == 0) &&
           (memcmp(p_evf,  g_evf_orig,  sizeof(g_evf_orig))  == 0);
}

static int all_spans_match_orig(const uint8_t *orig_snap) {
    for (uint32_t s = 0; s < TEX_NSPANS; s++) {
        const struct tex_span *sp = &TEX_SPANS[s];
        uint8_t *p = sim_ptr((uint64_t)sp->cp_addr, sp->len);
        if (memcmp(p, orig_snap + sp->snap_off, sp->len) != 0) return 0;
    }
    return 1;
}

static int find_toast(const char *needle, uint32_t want_prio, uint32_t want_accent) {
    for (uint32_t k = 0; k < UXMB_NSLOTS; k++) {
        if (g_toast_bus.slots[k].seq > 0u &&
            g_toast_bus.slots[k].source_id == UX_SRC_TEXTURE &&
            strcmp(g_toast_bus.slots[k].text, needle) == 0 &&
            g_toast_bus.slots[k].prio == want_prio &&
            g_toast_bus.slots[k].accent == want_accent) {
            return 1;
        }
    }
    return 0;
}

int main(void) {
    seed_sim();

    /* Capture independent reference copy of all 14 stock spans */
    uint8_t orig_snap[TEX_SNAP_BYTES];
    memset(orig_snap, 0, sizeof(orig_snap));
    for (uint32_t s = 0; s < TEX_NSPANS; s++) {
        const struct tex_span *sp = &TEX_SPANS[s];
        memcpy(orig_snap + sp->snap_off, sim_ptr((uint64_t)sp->cp_addr, sp->len), sp->len);
    }

    /* 1. HARD DMA FENCE TESTS (MBL CCNR, EVF, boundary crossings, zero-len) */
    struct tex_io dummy_io = { 0, 0, 0ULL, 0 };
    uint8_t junk[64];
    memset(junk, 0x42, sizeof(junk));
    CHECK(tex_addr_allowed(0x018AA114ULL, 16u) == 0, "fence rejects MBL CCNR base 0x018aa114");
    CHECK(tex_addr_allowed(0x018AB000ULL, 64u) == 0, "fence rejects MBL CCNR interior");
    CHECK(tex_addr_allowed(0x0227AD94ULL, 16u) == 0, "fence rejects OLED EVF base 0x0227ad94");
    CHECK(tex_addr_allowed(0x0227C000ULL, 64u) == 0, "fence rejects OLED EVF interior");
    CHECK(tex_addr_allowed(0x018A9200ULL, 64u) == 0, "fence rejects CalcNrLfnr overflow past 0x018a9214");
    CHECK(tex_addr_allowed(0x01AB1500ULL, 64u) == 0, "fence rejects MBL YKNR underflow before 0x01ab153e");
    CHECK(tex_addr_allowed(0x01AB16BEULL, 0u)  == 0, "fence rejects zero length");
    CHECK(cp_write_exact(&dummy_io, 0x018AA114ULL, junk, 16u) == 0, "cp_write_exact blocks MBL CCNR 0x018aa114");
    CHECK(cp_read_exact(&dummy_io,  0x018AA114ULL, junk, 16u) == 0, "cp_read_exact blocks MBL CCNR 0x018aa114");
    CHECK(cp_write_exact(&dummy_io, 0x0227AD94ULL, junk, 16u) == 0, "cp_write_exact blocks EVF 0x0227ad94");
    CHECK(cp_read_exact(&dummy_io,  0x0227AD94ULL, junk, 16u) == 0, "cp_read_exact blocks EVF 0x0227ad94");
    CHECK(g_host_data.fence_rejects == 4u, "fence_rejects telemetry == 4");
    CHECK(ccnr_and_evf_untouched(), "CCNR & EVF 100% untouched after fence probes");

    /* 2. Menu callbacks & REC-active guard */
    CHECK(tex_cond() == 1u, "tex_cond visible");
    CHECK(tex_avail() == 0u, "tex_avail enabled in Movie standby");
    CHECK(tex_get() == 0u, "initial tex_get == 0 (Stock (Off))");
    CHECK(strcmp(TEX_LABELS[1].text, "Off") == 0, "Row 0 label == Off");
    CHECK(tex_set(3u) == 1u && tex_get() == 3u, "tex_set(3) stages raw 3");
    CHECK(tex_set(0u) == 1u && tex_get() == 0u, "tex_set(0) stages raw 0");
    CHECK(tex_set(6u) == 0u, "tex_set(6) out of range rejected");

    g_rec_status = 2u; /* Recording active */
    CHECK(tex_avail() == 1u, "tex_avail inhibited while recording");
    CHECK(tex_commit(TEX_ALIASES[1]) == 0u, "commit refused while recording");
    CHECK(g_host_data.err == TEX_ERR_RECORDING, "err == TEX_ERR_RECORDING");
    CHECK(g_dma_writes == 0 && g_dma_reads == 0, "0 DMA calls while recording");
    CHECK(find_toast("TEXTURE * STOP REC TO SWITCH", UX_PRIO_WARN, UX_ACCENT_WARN),
          "exact REC-active UXMB warn toast emitted on UX_SRC_TEXTURE=20");
    g_rec_status = 0u;

    /* 3. Row 1: G733 Organic 500T (10% YKNR, 15% CAMNRS/LFNR, 70% YAP, 100% CCNR untouched, DMM retry) */
    g_dmm_fail_count = 2;
    CHECK(tex_commit(TEX_ALIASES[1]) == 1u, "Row 1 G733 Organic 500T succeeds after DMM retry");
    CHECK(g_host_data.dmm_retry == 2u, "dmm_retry == 2");
    CHECK(g_host_data.snap_valid == 1u, "stock snapshot captured");
    CHECK(g_host_data.cp_patched == 1u, "cp_patched == 1");
    CHECK(g_host_data.active_mode == 1u && tex_get() == 1u, "active_mode == 1");
    CHECK(g_host_data.spans_written == TEX_NSPANS, "all 14 spans written");
    CHECK(g_host_data.ipc_40f3_calls == 1u && g_ipc_40f3_host_cnt == 1, "PID 0x40f3 refresh triggered");
    CHECK(find_toast("TEXTURE * G733 ORGANIC 500T", UX_PRIO_ACTION, UX_ACCENT_GOLD), "G733 toast exact");
    CHECK(rd_u16_le(sim_ptr(0x01AB16BEULL, 2u)) == 100u, "G733 YKNR[0]: 1000 * 10% == 100");
    CHECK(rd_u16_le(sim_ptr(0x018A3A04ULL, 2u)) == 60u,  "G733 CAMNRS[0]: 400 * 15% == 60");
    CHECK(rd_u16_le(sim_ptr(0x018A8A40ULL, 2u)) == 60u,  "G733 CalcNrLfnr[0]: 400 * 15% == 60");
    CHECK(rd_u32_le(sim_ptr(0x0189B894ULL + 4u * 10u, 4u)) == 2800u, "G733 YAP LUT[10]: 4000 * 70% == 2800");
    CHECK(rd_u16_le(sim_ptr(0x0189B934ULL, 2u)) == 140u, "G733 YAP param[0]: 200 * 70% == 140");
    CHECK(ccnr_and_evf_untouched(), "CCNR & EVF 100% untouched after G733");

    /* 4. Row 2: P180 Soft Pro-Mist (35% YKNR, 40% CAMNRS, 55% YAP) */
    CHECK(tex_commit(TEX_ALIASES[2]) == 1u, "Row 2 P180 Soft Pro-Mist succeeds");
    CHECK(g_host_data.active_mode == 2u && tex_get() == 2u, "active_mode == 2");
    CHECK(rd_u16_le(sim_ptr(0x01AB16BEULL, 2u)) == 350u, "P180 YKNR[0]: 1000 * 35% == 350");
    CHECK(rd_u16_le(sim_ptr(0x018A3A04ULL, 2u)) == 160u, "P180 CAMNRS[0]: 400 * 40% == 160");
    CHECK(rd_u32_le(sim_ptr(0x0189B894ULL + 4u * 10u, 4u)) == 2200u, "P180 YAP LUT[10]: 4000 * 55% == 2200");
    CHECK(find_toast("TEXTURE * P180 SOFT PRO-MIST", UX_PRIO_ACTION, UX_ACCENT_CYAN), "P180 toast exact");

    /* 5. Row 3: D210 Deep Contrast (65% YKNR shadow-weighted 80%->50%, 80% CAMNRS, 115% crisp YAP) */
    CHECK(tex_commit(TEX_ALIASES[3]) == 1u, "Row 3 D210 Deep Contrast succeeds");
    CHECK(g_host_data.active_mode == 3u && tex_get() == 3u, "active_mode == 3");
    CHECK(rd_u16_le(sim_ptr(0x01AB16BEULL, 2u)) == 800u, "D210 YKNR shadow idx=0: 1000 * 80% == 800");
    CHECK(rd_u16_le(sim_ptr(0x01AB16BEULL + 2u * 95u, 2u)) == 975u, "D210 YKNR highlight idx=95: 1950 * 50% == 975");
    CHECK(rd_u16_le(sim_ptr(0x018A3A04ULL, 2u)) == 320u, "D210 CAMNRS[0]: 400 * 80% == 320");
    CHECK(rd_u32_le(sim_ptr(0x0189B894ULL + 4u * 10u, 4u)) == 4600u, "D210 YAP LUT[10]: 4000 * 115% == 4600");
    /* Verify monotonicity & 14-bit ceiling on boosted YAP LUT */
    uint32_t prev_yap = 0u;
    for (uint32_t i = 0; i < 32u; i++) {
        uint32_t yv = rd_u32_le(sim_ptr(0x0189B894ULL + 4u * i, 4u));
        CHECK(yv <= 0x3FFFu && yv >= prev_yap, "D210 YAP LUT monotonic & <= 0x3fff");
        prev_yap = yv;
    }

    /* 6. Row 4: S16 Fine Grain (20% YKNR, 25% CAMNRS, 85% YAP) in Stills mode sm=2 */
    g_sysmode = 2u;
    CHECK(tex_commit(TEX_ALIASES[4]) == 1u, "Row 4 S16 Fine Grain succeeds in Stills mode");
    CHECK(g_host_data.active_mode == 4u && tex_get() == 4u, "active_mode == 4");
    CHECK(rd_u16_le(sim_ptr(0x01AB16BEULL, 2u)) == 200u, "S16 YKNR[0]: 1000 * 20% == 200");
    CHECK(rd_u16_le(sim_ptr(0x018A3A04ULL, 2u)) == 100u, "S16 CAMNRS[0]: 400 * 25% == 100");
    CHECK(rd_u32_le(sim_ptr(0x0189B894ULL + 4u * 10u, 4u)) == 3400u, "S16 YAP LUT[10]: 4000 * 85% == 3400");

    /* 7. Row 0: Stock (Off) restores BIT-EXACT stock across all 14 spans */
    g_sysmode = 3u;
    CHECK(tex_commit(TEX_ALIASES[0]) == 1u, "Row 0 Stock (Off) restore succeeds");
    CHECK(g_host_data.active_mode == 0u && g_host_data.last == 0u && tex_get() == 0u, "active_mode == 0");
    CHECK(g_host_data.cp_patched == 0u, "cp_patched == 0");
    CHECK(all_spans_match_orig(orig_snap), "Row 0 Stock (Off) restores 100% bit-exact CP RAM");
    CHECK(find_toast("TEXTURE \xC2\xB7 OFF", UX_PRIO_ACTION, UX_ACCENT_SLATE), "Off toast exact");

    /* 8. Row 5: Restore Stock Now restores BIT-EXACT stock from active G733 + resets highlight to Row 0 + emits toast */
    CHECK(tex_commit(TEX_ALIASES[1]) == 1u && g_host_data.cp_patched == 1u, "re-apply G733 before Row 5 restore");
    CHECK(!all_spans_match_orig(orig_snap), "CP RAM differs from stock while G733 active");
    CHECK(tex_commit(TEX_ALIASES[5]) == 1u, "Row 5 Restore Stock Now succeeds");
    CHECK(g_host_data.active_mode == 0u && g_host_data.last == 0u && tex_get() == 0u,
          "Row 5 resets active_mode, last, and tex_get() cleanly to Row 0 Stock (Off)");
    CHECK(g_host_data.cp_patched == 0u, "cp_patched == 0 after Row 5 restore");
    CHECK(all_spans_match_orig(orig_snap), "Row 5 restores 100% bit-exact CP RAM");
    CHECK(find_toast("TEXTURE * STOCK RESTORED BIT-EXACT", UX_PRIO_ACTION, UX_ACCENT_TEAL), "Row 5 restore toast exact");

    /* 9. Mid-DMA write failure triggers automatic bit-exact rollback */
    g_fail_write_at = g_dma_writes + 4;
    CHECK(tex_commit(TEX_ALIASES[1]) == 0u, "mid-DMA write error returns 0");
    CHECK(g_host_data.err == TEX_ERR_DMA_WRITE, "err == TEX_ERR_DMA_WRITE");
    CHECK(g_host_data.rollback_cnt == 1u, "rollback_cnt == 1");
    CHECK(g_host_data.cp_patched == 0u && g_host_data.active_mode == 0u, "state rolled back to stock");
    g_fail_write_at = -1;
    CHECK(all_spans_match_orig(orig_snap), "DMA failure rollback restores bit-exact stock CP RAM");

    /* 10. Readback verification mismatch triggers automatic bit-exact rollback */
    g_corrupt_readback_at = g_dma_reads + 2;
    CHECK(tex_commit(TEX_ALIASES[2]) == 0u, "readback verify failure returns 0");
    CHECK(g_host_data.err == TEX_ERR_VERIFY, "err == TEX_ERR_VERIFY");
    CHECK(g_host_data.rollback_cnt == 2u, "rollback_cnt == 2");
    g_corrupt_readback_at = -1;
    CHECK(all_spans_match_orig(orig_snap), "verify failure rollback restores bit-exact stock CP RAM");

    /* 11. Level 38 Put-Back automatic restore hook (`tex_restore_stock`) restores active D210 to bit-exact stock */
    CHECK(tex_commit(TEX_ALIASES[3]) == 1u && g_host_data.cp_patched == 1u, "apply D210 before Put-Back");
    CHECK(!all_spans_match_orig(orig_snap), "CP RAM actively patched before Put-Back");
    CHECK(tex_restore_stock() == 1u, "tex_restore_stock() succeeds on Level 38 Put-Back");
    CHECK(g_host_data.putback_restored == 1u, "putback_restored == 1");
    CHECK(g_host_data.cp_patched == 0u && g_host_data.active_mode == 0u, "state reset to stock after Put-Back");
    CHECK(all_spans_match_orig(orig_snap), "Level 38 Put-Back restores 100% bit-exact stock CP RAM");
    CHECK(ccnr_and_evf_untouched(), "MBL CCNR & OLED EVF 100% untouched across ALL tests!");
    CHECK(g_dmm_allocs == g_dmm_frees && g_dmm_allocs > 0, "Zero DMM leaks (allocs == frees)");

    /* 12. Bad alias & Playback/USB mode rejection */
    CHECK(tex_commit(9999u) == 0u && g_host_data.err == TEX_ERR_BADARG, "bad alias rejected");
    g_sysmode = 4u; /* Playback */
    CHECK(tex_avail() == 1u, "tex_avail inhibited in Playback");
    CHECK(tex_commit(TEX_ALIASES[1]) == 0u && g_host_data.err == TEX_ERR_BADMODE, "Playback mode rejected");

    /* 13. Wave 26 scope_dmm_yield handshake (tex_commit + Level 38 tex_restore_stock + DMM exhaustion!) */
    g_sysmode = 3u;
    memset((void *)&g_sim_sdy, 0, sizeof(g_sim_sdy));
    g_sim_sdy.magic    = SCOPE_DMM_YIELD_MAGIC;
    g_sim_sdy.version  = SCOPE_DMM_YIELD_VERSION;
    g_sim_sdy.dmm_held = 1u;
    g_sdy_enabled          = 1;
    g_sdy_sleeps           = 0u;
    g_sdy_release_at_sleep = 2u;
    uint32_t ret0 = g_host_data.dmm_retry;
    CHECK(tex_commit(TEX_ALIASES[1]) == 1u, "W26: tex_commit succeeds with active DMYL scope_osd peer");
    CHECK(g_sdy_sleeps == 2u && g_sdy_seen_req_at_alloc == 1u && g_sdy_seen_held_at_alloc == 0u,
          "W26: tex_commit waited 2x2ms for dmm_held==0 and held yield_req==1 during dmm_alloc");
    CHECK(g_sim_sdy.yield_req == 0u && g_host_data.dmm_retry == ret0,
          "W26: tex_commit released yield_req to 0 with 0 DMM retries");

    /* Level 38 Put-Back tex_restore_stock() ALSO yields cleanly! */
    g_sim_sdy.dmm_held     = 1u;
    g_sdy_sleeps           = 0u;
    g_sdy_release_at_sleep = 1u;
    CHECK(tex_restore_stock() == 1u, "W26: tex_restore_stock succeeds with active DMYL peer");
    CHECK(g_sdy_sleeps == 1u && g_sdy_seen_req_at_alloc == 1u && g_sdy_seen_held_at_alloc == 0u &&
          g_sim_sdy.yield_req == 0u,
          "W26: tex_restore_stock yielded cleanly and released yield_req back to 0");

    /* DMM alloc exhaustion MUST still release yield_req back to 0! */
    g_sim_sdy.dmm_held     = 1u;
    g_sdy_sleeps           = 0u;
    g_sdy_release_at_sleep = 1u;
    g_dmm_fail_count       = (int)(TEX_DMM_MAX_RETRIES + 1u);
    CHECK(tex_commit(TEX_ALIASES[2]) == 0u && g_host_data.err == TEX_ERR_ALLOC,
          "W26: DMM exhaustion fails cleanly with TEX_ERR_ALLOC");
    CHECK(g_sim_sdy.yield_req == 0u && g_dmm_allocs == g_dmm_frees,
          "W26: DMM exhaustion releases yield_req to 0 with 0 DMM leak");
    g_dmm_fail_count = 0;

    /* Absent peer -> 0 yield sleeps */
    g_sdy_enabled = 0;
    g_sdy_sleeps  = 0u;
    CHECK(tex_commit(TEX_ALIASES[0]) == 1u && g_sdy_sleeps == 0u && g_dmm_allocs == g_dmm_frees,
          "W26: absent scope_osd peer incurs 0 yield sleeps and 0 DMM leak");
    CHECK(ccnr_and_evf_untouched() && all_spans_match_orig(orig_snap),
          "W26: final CCNR/EVF untouched and CP RAM bit-exact stock");

    /* 14. Cold-start Row 5 Restore Stock Now (snap_valid == 0) cleanly resets highlight to Row 0 Stock (Off) */
    seed_sim();
    CHECK(tex_commit(TEX_ALIASES[5]) == 1u && g_host_data.active_mode == 0u &&
          g_host_data.last == 0u && tex_get() == 0u && g_host_data.cp_patched == 0u,
          "Cold-start Row 5 Restore Stock Now returns menu highlight cleanly to Row 0 Stock (Off)");
    CHECK(g_dmm_allocs == g_dmm_frees && ccnr_and_evf_untouched(),
          "Cold-start Row 5 leaves 0 DMM leaks and CCNR/EVF untouched");

    printf("cinema_textures_c2_v1 unit tests: %d/%d PASS! (DMM allocs=%d frees=%d, 40f3=%u, CCNR=0B, EVF=0B)\n",
           g_checks, g_checks, g_dmm_allocs, g_dmm_frees, g_host_data.ipc_40f3_calls);
    return 0;
}
