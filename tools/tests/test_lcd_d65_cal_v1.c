/*
 * test_lcd_d65_cal_v1.c — Host & WSL2 QEMU AArch64 Unit Test Suite for `lcd_d65_cal_c2_v1`
 *
 * Models live CP RAM across BOTH Rear LCD (panel_idx=0 @ 0x0226a420..0x022728da) AND
 * OLED EVF (panel_idx=2 @ 0x0227ad94..0x0228324e), seeded with exact factory BK4 0x00660008
 * bytes + Gamma Display Assist (S-Log3) curve + EVF sentinel pattern.
 */
#define HOST_TEST 1
#define UXMB_HOST_HOOK 1

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "ux_toast_bus.h"

/* Simulated CP RAM window spanning panel_idx=0 (Rear LCD) through panel_idx=2 (OLED EVF) */
#define SIM_CP_BASE   0x0226A000ULL
#define SIM_CP_SIZE   0x0001C000u /* 0x0226a000..0x02286000 (112 KB) */
#define EVF_LO        0x0227AD94ULL
#define EVF_HI        0x0228324EULL

static uint8_t  g_cp_ram[SIM_CP_SIZE];
static uint8_t  g_evf_orig[EVF_HI - EVF_LO];
static uint32_t g_sysmode = 2u;
static uint32_t g_rec_status = 0u;
static int      g_dmm_fail_count = 0;
static int      g_dmm_allocs = 0;
static int      g_dmm_frees = 0;
static int      g_dma_reads = 0;
static int      g_dma_writes = 0;
static int      g_fail_write_at = -1;
static int      g_corrupt_readback_at = -1;
static int      g_redraws = 0;
static int      g_vop_reloads = 0;
static uint32_t g_vop_reload_mode = 2u; /* 2=CP VSync ACKed (1->0), 1=pending (EVF active), 0=preflight fail */
static struct ux_toast_bus g_toast_bus;

struct data;
/* Defined below via lcd_d65_cal_block.c */
uint32_t host_sysmode(void)       { return g_sysmode; }
uint32_t host_rec_status(void)    { return g_rec_status; }
uint32_t host_label_init(void)    { return 1u; }
void host_sleep_retry(void)   {}
void host_request_redraw(void){ g_redraws++; }

int host_dmm_alloc(void) {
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
    if (addr < SIM_CP_BASE || addr + len > SIM_CP_BASE + SIM_CP_SIZE) return 0;
    memcpy(dst, g_cp_ram + (addr - SIM_CP_BASE), len);
    if (g_corrupt_readback_at >= 0 && g_dma_reads == g_corrupt_readback_at) {
        dst[10] ^= 0x55u;
    }
    g_dma_reads++;
    return 1;
}

int host_cp_write(uint64_t addr, const uint8_t *src, uint32_t len) {
    if (addr < SIM_CP_BASE || addr + len > SIM_CP_BASE + SIM_CP_SIZE) return 0;
    /* HARD ASSERTION: NEVER write anywhere near OLED EVF panel_idx=2! */
    if (addr + len > EVF_LO && addr < EVF_HI) {
        fprintf(stderr, "FATAL: Attempted CP write into OLED EVF range 0x%llx!\n", (unsigned long long)addr);
        exit(99);
    }
    if (g_fail_write_at >= 0 && g_dma_writes == g_fail_write_at) {
        g_dma_writes++;
        return 0;
    }
    memcpy(g_cp_ram + (addr - SIM_CP_BASE), src, len);
    g_dma_writes++;
    return 1;
}

uint32_t host_cp_trigger_vop_reload(uint64_t addr) {
    /* HARD ASSERTION: MUST target Rear LCD panel_idx=0 dirty flag 0x0229BD10 ONLY (NEVER EVF 0x0229BEE0!) */
    if (addr != 0x0229BD10ULL) {
        fprintf(stderr, "FATAL: VOP reload touched wrong CP address 0x%llx (expected 0x0229BD10)!\n",
                (unsigned long long)addr);
        exit(98);
    }
    if (g_vop_reload_mode != 0u) g_vop_reloads++;
    return g_vop_reload_mode;
}

uint8_t g_host_snap_buf[16384];

#include "lcd_d65_cal_block.c"

struct data g_host_data;

static int g_checks = 0;
#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%d]: %s (line %d)\n", g_checks, msg, __LINE__); \
        return 1; \
    } \
} while (0)

static void seed_factory_lut_at(uint64_t addr) {
    uint8_t *p = g_cp_ram + (addr - SIM_CP_BASE);
    memset(p, 0, LCD_LUT_BYTES);
    static const uint32_t ch_off[3] = { 0x00u, 0x70u, 0xe0u };
    for (uint32_t c = 0; c < 3; c++) {
        for (uint32_t i = 0; i < LCD_NKNOTS; i++) {
            uint16_t v = LCD_STOCK_REF[c][i];
            p[ch_off[c] + 2u * i]     = (uint8_t)(v & 0xffu);
            p[ch_off[c] + 2u * i + 1] = (uint8_t)(v >> 8);
        }
    }
}

static void seed_slog_assist_lut_at(uint64_t addr) {
    /* Synthetic S-Log3 Gamma Display Assist LUT (bright midtones, anchored 0..1150) */
    uint8_t *p = g_cp_ram + (addr - SIM_CP_BASE);
    memset(p, 0, LCD_LUT_BYTES);
    static const uint32_t ch_off[3] = { 0x00u, 0x70u, 0xe0u };
    for (uint32_t c = 0; c < 3; c++) {
        for (uint32_t i = 0; i < LCD_NKNOTS; i++) {
            uint32_t base = LCD_STOCK_REF[c][i];
            /* S-Log3 assist lifts midtones by +140 while keeping monotonic & <= 1280 */
            uint32_t lift = (i > 0 && i < 40) ? (uint32_t)((i * (40u - i)) / 3u) : 0u;
            uint32_t v = base + lift;
            if (v > 1280u) v = 1280u;
            p[ch_off[c] + 2u * i]     = (uint8_t)(v & 0xffu);
            p[ch_off[c] + 2u * i + 1] = (uint8_t)(v >> 8);
        }
    }
}

static uint16_t read_cp_knot(uint64_t lut_addr, uint32_t ch, uint32_t k) {
    static const uint32_t ch_off[3] = { 0x00u, 0x70u, 0xe0u };
    const uint8_t *p = g_cp_ram + (lut_addr - SIM_CP_BASE) + ch_off[ch] + 2u * k;
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static void seed_factory_vph_rec_at(uint64_t addr, int is_cabc_variant) {
    /* Exact factory BK4 0x0066:0007 (standard) or 0x0066:0658 (CABC-active) 130-byte VPH-P1 record */
    static const uint8_t k_std_chroma[16] = {
        0x45, 0x40, 0x45, 0x40, 0x39, 0x3f, 0x3f, 0x39,
        0x00, 0xe8, 0xe8, 0x00, 0x01, 0xff, 0x01, 0xff
    };
    static const uint8_t k_cabc_chroma[16] = {
        0x3e, 0x54, 0x3e, 0x54, 0x3d, 0x42, 0x42, 0x3d,
        0xfe, 0x01, 0x01, 0xfe, 0x06, 0xfa, 0x06, 0xfa
    };
    static const uint8_t k_std_luma[14] = {
        0x01, 0x14, 0xec, 0x03, 0x10, 0x00, 0x00, 0x4a,
        0x4d, 0x00, 0x1f, 0x0a, 0x0a, 0x07
    };
    static const uint8_t k_cabc_luma[14] = {
        0x01, 0x13, 0xf0, 0x03, 0x08, 0x00, 0x00, 0x49,
        0x47, 0x00, 0x00, 0x10, 0x20, 0x00
    };
    uint8_t *p = g_cp_ram + (addr - SIM_CP_BASE);
    memset(p, 0, LCD_VPH_REC_BYTES);
    p[3] = 0x80u;
    memcpy(p + LCD_VPH_CHROMA_A_OFF, is_cabc_variant ? k_cabc_chroma : k_std_chroma, 16u);
    memcpy(p + LCD_VPH_LUMA_OFF,     is_cabc_variant ? k_cabc_luma   : k_std_luma,   14u);
    p[0x2d] = 0x02u; p[0x35] = 0x02u; p[0x3d] = 0x02u;
    p[0x53] = 0x01u; p[0x5b] = 0x01u; p[0x63] = 0x01u;
    memcpy(p + LCD_VPH_CHROMA_B_OFF, is_cabc_variant ? k_cabc_chroma : k_std_chroma, 16u);
}

static void reset_sim(void) {
    memset(g_cp_ram, 0xA5, sizeof(g_cp_ram));
    memset(&g_host_data, 0, sizeof(g_host_data));
    memset(g_host_snap_buf, 0, sizeof(g_host_snap_buf));
    memset(&g_toast_bus, 0, sizeof(g_toast_bus));
    g_sysmode = 2u;
    g_rec_status = 0u;
    g_dmm_fail_count = 0;
    g_dmm_allocs = g_dmm_frees = 0;
    g_dma_reads = g_dma_writes = 0;
    g_fail_write_at = -1;
    g_corrupt_readback_at = -1;
    g_redraws = 0;
    g_vop_reloads = 0;
    g_vop_reload_mode = 2u;

    /* Valid flag at 0x022726cd = 1 */
    g_cp_ram[LCD_VALID_FLAG_ADDR - SIM_CP_BASE] = 1u;

    /* Seed Rear LCD CABC master enables at 0x0226a496..98 = {1, 1, 1} */
    g_cp_ram[(LCD_CABC_HDR_ADDR - SIM_CP_BASE) + 0] = 1u;
    g_cp_ram[(LCD_CABC_HDR_ADDR - SIM_CP_BASE) + 1] = 1u;
    g_cp_ram[(LCD_CABC_HDR_ADDR - SIM_CP_BASE) + 2] = 1u;

    /* Seed Rear LCD VPH-P1 130B records (50 active + 4 zeroed slots) */
    seed_factory_vph_rec_at(lcd_vph_rec_addr(0u), 0);
    for (uint32_t v = 1u; v <= 15u; v++) seed_factory_vph_rec_at(lcd_vph_rec_addr(v), 0);
    memset(g_cp_ram + (lcd_vph_rec_addr(16u) - SIM_CP_BASE), 0, LCD_VPH_REC_BYTES);
    for (uint32_t v = 17u; v <= 31u; v++) seed_factory_vph_rec_at(lcd_vph_rec_addr(v), 1);
    memset(g_cp_ram + (lcd_vph_rec_addr(32u) - SIM_CP_BASE), 0, LCD_VPH_REC_BYTES);
    for (uint32_t v = 33u; v <= 51u; v++) seed_factory_vph_rec_at(lcd_vph_rec_addr(v), 0);
    memset(g_cp_ram + (lcd_vph_rec_addr(52u) - SIM_CP_BASE), 0, LCD_VPH_REC_BYTES);
    memset(g_cp_ram + (lcd_vph_rec_addr(53u) - SIM_CP_BASE), 0, LCD_VPH_REC_BYTES);

    /* Seed Rear LCD LUTs: slot 0 (boot), slot 1 (std), slots 2..19 (std), slot 20 (S-Log assist), slots 21..22 (zero/unused) */
    seed_factory_lut_at(lcd_slot_addr(0u));
    seed_factory_lut_at(lcd_slot_addr(1u));
    for (uint32_t s = 2u; s <= 19u; s++) seed_factory_lut_at(lcd_slot_addr(s));
    seed_slog_assist_lut_at(lcd_slot_addr(20u));
    memset(g_cp_ram + (lcd_slot_addr(21u) - SIM_CP_BASE), 0, LCD_LUT_BYTES);
    memset(g_cp_ram + (lcd_slot_addr(22u) - SIM_CP_BASE), 0, LCD_LUT_BYTES);

    /* Fill OLED EVF panel_idx=2 (0x0227ad94..0x0228324e) with unique deterministic sentinel bytes */
    for (size_t i = 0; i < sizeof(g_evf_orig); i++) {
        uint8_t v = (uint8_t)((i * 37u + 0x5Au) & 0xffu);
        g_evf_orig[i] = v;
        g_cp_ram[(EVF_LO - SIM_CP_BASE) + i] = v;
    }
}

static int evf_untouched(void) {
    return memcmp(g_cp_ram + (EVF_LO - SIM_CP_BASE), g_evf_orig, sizeof(g_evf_orig)) == 0;
}

int main(void) {
    reset_sim();

    /* Save full stock Rear LCD LUTs + CABC header + all 54 VPH-P1 records for bit-exact restore verification */
    uint8_t orig_slots[LCD_NLUTS][LCD_LUT_BYTES];
    for (uint32_t s = 0; s < LCD_NLUTS; s++) {
        memcpy(orig_slots[s], g_cp_ram + (lcd_slot_addr(s) - SIM_CP_BASE), LCD_LUT_BYTES);
    }
    uint8_t orig_cabc[LCD_CABC_HDR_BYTES];
    memcpy(orig_cabc, g_cp_ram + (LCD_CABC_HDR_ADDR - SIM_CP_BASE), LCD_CABC_HDR_BYTES);
    uint8_t orig_vph[LCD_NVPH_RECS][LCD_VPH_REC_BYTES];
    for (uint32_t v = 0; v < LCD_NVPH_RECS; v++) {
        memcpy(orig_vph[v], g_cp_ram + (lcd_vph_rec_addr(v) - SIM_CP_BASE), LCD_VPH_REC_BYTES);
    }

    /* 1. Verify avail / cond / get / set basics (appFw.so row+0x60 raw values 0..2!) */
    CHECK(lcd_cond() == 1u, "lcd_cond visible");
    CHECK(lcd_avail() == 0u, "lcd_avail enabled in Stills idle");
    CHECK(lcd_get() == 0u, "initial lcd_get == 0 (Off)");
    CHECK(lcd_set(2u) == 1u && lcd_get() == 2u, "lcd_set(2) stages raw 2");
    CHECK(lcd_set(0u) == 1u && lcd_get() == 0u, "lcd_set(0) stages raw 0");
    g_rec_status = 1u;
    CHECK(lcd_avail() == 1u, "lcd_avail inhibited while recording");
    CHECK(lcd_commit(LCD_ALIASES[1]) == 0u, "commit refused while recording");
    CHECK(g_host_data.err == LCD_ERR_RECORDING, "err == LCD_ERR_RECORDING");
    CHECK(g_toast_bus.write_seq == 1u, "warn toast emitted when recording");
    g_rec_status = 0u;

    /* 2. Preflight refuses valid_flag == 0 */
    g_cp_ram[LCD_VALID_FLAG_ADDR - SIM_CP_BASE] = 0u;
    CHECK(lcd_commit(LCD_ALIASES[1]) == 0u, "preflight refuses valid_flag == 0");
    CHECK(g_host_data.err == LCD_ERR_PREFLIGHT, "err == LCD_ERR_PREFLIGHT");
    CHECK(g_host_data.snap_valid == 0u, "no snapshot taken on preflight fail");
    g_cp_ram[LCD_VALID_FLAG_ADDR - SIM_CP_BASE] = 1u;

    /* 3. Apply Mode 1: D65 Studio (verifies DMM retry recovery too!) */
    g_dmm_fail_count = 2; /* Succeeds on 3rd attempt */
    CHECK(lcd_commit(LCD_ALIASES[1]) == 1u, "commit D65 Studio succeeds after DMM retry");
    CHECK(g_host_data.dmm_retry == 2u, "dmm_retry == 2");
    CHECK(g_host_data.active_mode == 1u, "active_mode == 1 (D65 Studio)");
    CHECK(g_host_data.snap_valid == 1u, "stock snapshot captured");
    CHECK(g_host_data.slots_written == 21u, "21 active Rear LCD LUTs patched (2 zero slots skipped)");
    CHECK(g_host_data.cabc_bypass_active == 1u, "DCL3 VPH-P1 CABC bypass active");
    CHECK(g_host_data.cabc_hdr_valid == 1u, "CABC master header captured");
    CHECK(g_host_data.vph_slots_written == 50u, "50 active VPH-P1 records bypassed (4 zero slots skipped)");
    CHECK(g_host_data.vop_reload_cnt == 1u && g_host_data.vop_reload_acked == 1u && g_vop_reloads == 1,
          "D65 Studio triggered CP Rear LCD VOP ch=1 reload (0x0229BD10) and received VSync ACK");
    CHECK(g_cp_ram[(LCD_CABC_HDR_ADDR - SIM_CP_BASE) + 0] == 0u &&
          g_cp_ram[(LCD_CABC_HDR_ADDR - SIM_CP_BASE) + 1] == 0u &&
          g_cp_ram[(LCD_CABC_HDR_ADDR - SIM_CP_BASE) + 2] == 0u,
          "Rear LCD CABC master enables 0x0226a496..98 disabled (0,0,0)");
    {
        static const uint8_t k_exp_chroma[16] = {
            0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
        };
        static const uint8_t k_exp_luma[14] = {
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x10, 0x20, 0x00
        };
        for (uint32_t v = 0; v < LCD_NVPH_RECS; v++) {
            const uint8_t *vp = g_cp_ram + (lcd_vph_rec_addr(v) - SIM_CP_BASE);
            if (v == 16u || v == 32u || v == 52u || v == 53u) {
                CHECK(memcmp(vp, orig_vph[v], LCD_VPH_REC_BYTES) == 0, "zero VPH-P1 slot untouched");
            } else {
                CHECK(memcmp(vp + LCD_VPH_CHROMA_A_OFF, k_exp_chroma, 16u) == 0, "VPH-P1 Chroma A neutralized");
                CHECK(memcmp(vp + LCD_VPH_LUMA_OFF,     k_exp_luma,   14u) == 0, "VPH-P1 Dynamic Luma/CABC bypassed");
                CHECK(memcmp(vp + LCD_VPH_CHROMA_B_OFF, k_exp_chroma, 16u) == 0, "VPH-P1 Chroma B neutralized");
                CHECK(vp[0x2d] == 0x02u && vp[0x53] == 0x01u, "VPH-P1 MTX1/MTX2 preserved intact");
            }
        }
    }
    CHECK(lcd_get() == 1u, "lcd_get reflects D65 Studio (raw 1)");
    CHECK(evf_untouched(), "OLED EVF 0x0227ad94..0x0228324e 100% untouched!");

    /* Verify UXMB toast payload */
    CHECK(g_toast_bus.magic == UXMB_MAGIC, "UXMB bus initialized");
    int found_studio_toast = 0;
    for (uint32_t k = 0; k < UXMB_NSLOTS; k++) {
        if (strcmp(g_toast_bus.slots[k].text, "LCD CAL * D65 STUDIO + CABC OFF") == 0) {
            found_studio_toast = 1;
            CHECK(g_toast_bus.slots[k].accent == UX_ACCENT_CYAN, "D65 Studio toast accent CYAN");
        }
    }
    CHECK(found_studio_toast, "D65 Studio toast text exact match");

    /* Verify D65 Studio optical corrections on standard LUT 0x0226f94a */
    uint16_t r4 = read_cp_knot(LCD_LUT_STD_ADDR, 0, 4);
    uint16_t g4 = read_cp_knot(LCD_LUT_STD_ADDR, 1, 4);
    uint16_t b4 = read_cp_knot(LCD_LUT_STD_ADDR, 2, 4);
    CHECK(r4 < 70u && g4 < 70u && b4 < 66u, "D65 Studio removes factory +43.8% shadow lift (92 -> ~64)");
    uint16_t r24 = read_cp_knot(LCD_LUT_STD_ADDR, 0, 24);
    uint16_t g24 = read_cp_knot(LCD_LUT_STD_ADDR, 1, 24);
    uint16_t b24 = read_cp_knot(LCD_LUT_STD_ADDR, 2, 24);
    CHECK(r24 >= g24 && g24 > b24, "D65 Studio fixes cool/magenta 50% gray (B < G <= R)");
    uint16_t r32 = read_cp_knot(LCD_LUT_STD_ADDR, 0, 32);
    uint16_t g32 = read_cp_knot(LCD_LUT_STD_ADDR, 1, 32);
    uint16_t b32 = read_cp_knot(LCD_LUT_STD_ADDR, 2, 32);
    CHECK(g32 >= 758u && (r32 - g32) <= 8u && g32 > b32, "D65 Studio eliminates -4.2% green 75% dip (736 -> ~763)");
    CHECK(read_cp_knot(LCD_LUT_STD_ADDR, 0, 0) == 0u, "knot[0] anchored at 0");
    CHECK(read_cp_knot(LCD_LUT_STD_ADDR, 0, 48) <= 1280u, "knot[48] <= 1280");

    /* Verify strict monotonicity and 11-bit bounds on ALL 21 patched slots (including S-Log3 assist slot 20!) */
    for (uint32_t s = 0; s <= 20u; s++) {
        uint64_t a = lcd_slot_addr(s);
        for (uint32_t c = 0; c < 3u; c++) {
            uint16_t prev = 0;
            for (uint32_t i = 0; i < LCD_NKNOTS; i++) {
                uint16_t v = read_cp_knot(a, c, i);
                CHECK(v <= LCD_MAX_11BIT, "11-bit max <= 2047");
                CHECK(v >= prev, "strictly monotonic LUT");
                prev = v;
            }
        }
    }
    /* Verify S-Log3 Gamma Display Assist slot 20 preserved its lifted midtone curve while applying D65 B-trim! */
    uint16_t slog_r20 = read_cp_knot(lcd_slot_addr(20u), 0, 20);
    uint16_t slog_b20 = read_cp_knot(lcd_slot_addr(20u), 2, 20);
    CHECK(slog_r20 > read_cp_knot(LCD_LUT_STD_ADDR, 0, 20) + 80u, "S-Log3 assist curve shape preserved");
    CHECK(slog_r20 > slog_b20, "S-Log3 assist received D65 warm white-point trim");
    /* Unused zero slots 21 & 22 remain strictly zero */
    for (uint32_t s = 21u; s <= 22u; s++) {
        CHECK(memcmp(g_cp_ram + (lcd_slot_addr(s) - SIM_CP_BASE), orig_slots[s], LCD_LUT_BYTES) == 0,
              "zero LUT slots skipped cleanly");
    }

    /* 4. Switch to Mode 2: D65 Warm Cinema (works in Movie sm=3 AND Playback sm=4!) */
    g_sysmode = 3u;
    CHECK(lcd_commit(LCD_ALIASES[2]) == 1u, "commit D65 Warm Cinema in Movie mode");
    CHECK(g_host_data.active_mode == 2u, "active_mode == 2");
    CHECK(read_cp_knot(LCD_LUT_STD_ADDR, 2, 40) < read_cp_knot(LCD_LUT_STD_ADDR, 1, 40), "Warm Cinema B40 < G40");
    CHECK(read_cp_knot(LCD_LUT_STD_ADDR, 2, 40) < 900u, "Warm Cinema warmer white point than D65 Studio");
    CHECK(g_host_data.vop_reload_cnt == 2u && g_host_data.vop_reload_acked == 1u,
          "Warm Cinema triggered CP Rear LCD VOP reload + ACK");
    CHECK(evf_untouched(), "EVF still untouched after Warm Cinema");

    /* 5. Mode 0: Off restores BIT-EXACT stock across all 23 LUTs + CABC header + all 54 VPH-P1 records */
    g_sysmode = 4u; /* Playback mode */
    CHECK(lcd_commit(LCD_ALIASES[0]) == 1u, "commit Off in Playback mode");
    CHECK(g_host_data.active_mode == 0u, "active_mode == 0");
    CHECK(g_host_data.cabc_bypass_active == 0u, "cabc_bypass_active == 0 on Off");
    CHECK(memcmp(g_cp_ram + (LCD_CABC_HDR_ADDR - SIM_CP_BASE), orig_cabc, LCD_CABC_HDR_BYTES) == 0,
          "Off restores bit-exact stock CABC master enables");
    for (uint32_t v = 0; v < LCD_NVPH_RECS; v++) {
        CHECK(memcmp(g_cp_ram + (lcd_vph_rec_addr(v) - SIM_CP_BASE), orig_vph[v], LCD_VPH_REC_BYTES) == 0,
              "Off restores bit-exact stock VPH-P1 record");
    }
    for (uint32_t s = 0; s < LCD_NLUTS; s++) {
        CHECK(memcmp(g_cp_ram + (lcd_slot_addr(s) - SIM_CP_BASE), orig_slots[s], LCD_LUT_BYTES) == 0,
              "Off restores bit-exact stock Rear LCD LUT");
    }
    CHECK(evf_untouched(), "EVF still untouched after Off");

    /* 6. DMA mid-write error DURING VPH-P1 phase triggers full rollback of LUTs + CABC + VPH-P1 to BIT-EXACT stock! */
    g_sysmode = 2u;
    g_fail_write_at = g_dma_writes + 25; /* Fails inside VPH-P1 writes after 21 LUTs + CABC header succeeded! */
    CHECK(lcd_commit(LCD_ALIASES[1]) == 0u, "mid-VPH-P1 DMA write error returns 0");
    CHECK(g_host_data.err == LCD_ERR_DMA_WRITE, "err == LCD_ERR_DMA_WRITE");
    CHECK(g_host_data.rollback_cnt == 1u, "rollback_cnt == 1");
    CHECK(g_host_data.active_mode == 0u && g_host_data.cabc_bypass_active == 0u, "rolled back active_mode == 0");
    g_fail_write_at = -1;
    CHECK(memcmp(g_cp_ram + (LCD_CABC_HDR_ADDR - SIM_CP_BASE), orig_cabc, LCD_CABC_HDR_BYTES) == 0,
          "DMA failure rollback restores bit-exact CABC header");
    for (uint32_t v = 0; v < LCD_NVPH_RECS; v++) {
        CHECK(memcmp(g_cp_ram + (lcd_vph_rec_addr(v) - SIM_CP_BASE), orig_vph[v], LCD_VPH_REC_BYTES) == 0,
              "DMA failure rollback restores bit-exact VPH-P1 records");
    }
    for (uint32_t s = 0; s < LCD_NLUTS; s++) {
        CHECK(memcmp(g_cp_ram + (lcd_slot_addr(s) - SIM_CP_BASE), orig_slots[s], LCD_LUT_BYTES) == 0,
              "DMA failure rollback restores bit-exact stock LUTs");
    }

    /* 7. Readback corruption triggers automatic rollback too! */
    g_corrupt_readback_at = g_dma_reads + 2;
    CHECK(lcd_commit(LCD_ALIASES[2]) == 0u, "readback mismatch returns 0");
    CHECK(g_host_data.err == LCD_ERR_VERIFY, "err == LCD_ERR_VERIFY");
    CHECK(g_host_data.rollback_cnt == 2u, "rollback_cnt == 2");
    g_corrupt_readback_at = -1;
    CHECK(memcmp(g_cp_ram + (LCD_CABC_HDR_ADDR - SIM_CP_BASE), orig_cabc, LCD_CABC_HDR_BYTES) == 0,
          "verify rollback restores CABC header");
    for (uint32_t v = 0; v < LCD_NVPH_RECS; v++) {
        CHECK(memcmp(g_cp_ram + (lcd_vph_rec_addr(v) - SIM_CP_BASE), orig_vph[v], LCD_VPH_REC_BYTES) == 0,
              "verify rollback restores VPH-P1 records");
    }
    for (uint32_t s = 0; s < LCD_NLUTS; s++) {
        CHECK(memcmp(g_cp_ram + (lcd_slot_addr(s) - SIM_CP_BASE), orig_slots[s], LCD_LUT_BYTES) == 0,
              "verify failure rollback restores bit-exact stock LUTs");
    }

    /* 8. Level 38 Put-Back automatic restore hook (`lcd_restore_stock`) restores active D65 + VPH-P1 CABC to BIT-EXACT stock! */
    CHECK(lcd_commit(LCD_ALIASES[1]) == 1u, "re-apply D65 Studio + CABC bypass before Put-Back");
    CHECK(memcmp(g_cp_ram + (LCD_LUT_STD_ADDR - SIM_CP_BASE), orig_slots[1], LCD_LUT_BYTES) != 0,
          "Rear LCD LUT actively calibrated before Put-Back");
    CHECK(memcmp(g_cp_ram + (LCD_CABC_HDR_ADDR - SIM_CP_BASE), orig_cabc, LCD_CABC_HDR_BYTES) != 0,
          "Rear LCD CABC actively bypassed before Put-Back");
    CHECK(lcd_restore_stock() == 1u, "lcd_restore_stock() succeeds on Put-Back");
    CHECK(g_host_data.putback_restored == 1u, "putback_restored == 1");
    CHECK(g_host_data.active_mode == 0u && g_host_data.cabc_bypass_active == 0u, "active_mode & cabc_bypass == 0 after Put-Back");
    CHECK(g_host_data.vop_reload_acked == 1u && g_vop_reloads >= 6,
          "Off, rollbacks, and Put-Back all flushed CP Rear LCD VOP ch=1 reload");
    CHECK(memcmp(g_cp_ram + (LCD_CABC_HDR_ADDR - SIM_CP_BASE), orig_cabc, LCD_CABC_HDR_BYTES) == 0,
          "Put-Back restores bit-exact stock CABC header");
    for (uint32_t v = 0; v < LCD_NVPH_RECS; v++) {
        CHECK(memcmp(g_cp_ram + (lcd_vph_rec_addr(v) - SIM_CP_BASE), orig_vph[v], LCD_VPH_REC_BYTES) == 0,
              "Put-Back restores bit-exact stock VPH-P1 records");
    }
    for (uint32_t s = 0; s < LCD_NLUTS; s++) {
        CHECK(memcmp(g_cp_ram + (lcd_slot_addr(s) - SIM_CP_BASE), orig_slots[s], LCD_LUT_BYTES) == 0,
              "Put-Back restores bit-exact stock Rear LCD LUT");
    }
    CHECK(evf_untouched(), "OLED EVF 100% untouched across all tests!");
    CHECK(g_dmm_allocs == g_dmm_frees && g_dmm_allocs > 0, "Zero DMM leaks (allocs == frees)");

    /* 8b. Pending VOP reload (e.g. EVF active while committing) is non-fatal and records acked==0 */
    g_vop_reload_mode = 1u;
    CHECK(lcd_commit(LCD_ALIASES[1]) == 1u && g_host_data.vop_reload_acked == 0u,
          "Pending VOP reload (EVF active) succeeds cleanly with acked==0");
    g_vop_reload_mode = 2u;
    CHECK(lcd_commit(LCD_ALIASES[0]) == 1u && g_host_data.vop_reload_acked == 1u,
          "Subsequent Off commit flushes stock LUTs with VOP ACK");

    /* 9. Bad alias & USB mode rejected cleanly */
    CHECK(lcd_commit(9999u) == 0u && g_host_data.err == LCD_ERR_BADARG, "bad alias rejected");
    g_sysmode = 5u;
    CHECK(lcd_commit(LCD_ALIASES[1]) == 0u && g_host_data.err == LCD_ERR_BADMODE, "USB/unsupported mode rejected");

    printf("lcd_d65_cal_c2_v1 unit tests: %d/%d PASS! (DMM allocs=%d frees=%d, EVF=0B touched)\n",
           g_checks, g_checks, g_dmm_allocs, g_dmm_frees);
    return 0;
}
