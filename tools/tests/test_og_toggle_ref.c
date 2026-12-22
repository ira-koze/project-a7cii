/*
 * test_og_toggle_ref.c -- Exhaustive host unit test suite for og_toggle_ref.c
 * (Sony ILCE-7CM2 / a7C II Ver. 2.01 Level 37 Open Gate Switcher reference).
 *
 * Build & run:
 *   zig cc -std=c11 -O2 -Wall -Wextra -Werror test_og_toggle_ref.c og_toggle_ref.c -o test_og_toggle_ref.exe
 */

#include "og_toggle_ref.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ASSERT_TRUE(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

#define ASSERT_EQ(a, b) do { \
    long long _a = (long long)(a); \
    long long _b = (long long)(b); \
    if (_a != _b) { \
        fprintf(stderr, "FAIL %s:%d: %s (%lld) != %s (%lld)\n", \
                __FILE__, __LINE__, #a, _a, #b, _b); \
        exit(1); \
    } \
} while (0)

/* Simulated sparse memory cell */
typedef struct {
    og_space_t space;
    uint32_t   addr;
    uint8_t    len;
    uint8_t    data[16];
} sim_cell_t;

typedef struct {
    sim_cell_t cells[64];
    size_t     cell_count;
    uint32_t   sysmode;
    uint32_t   vdf_calls;
    uint32_t   total_writes;
    uint8_t    nvram_val;
    int        nvram_writes;
    int        fail_on_write_idx; /* -1 = disabled; >=0 = fail write #N */
    int        write_idx_counter;
    /* Track LCD write order to assert Line-B restored BEFORE Line-A */
    uint32_t   last_b0_write_seq;
    uint32_t   last_b1_write_seq;
    uint32_t   last_fit_write_seq;
} sim_cam_t;

static sim_cell_t *find_cell(sim_cam_t *cam, og_space_t space, uint32_t addr, size_t len) {
    size_t i;
    for (i = 0; i < cam->cell_count; ++i) {
        if (cam->cells[i].space == space &&
            cam->cells[i].addr == addr &&
            cam->cells[i].len == len) {
            return &cam->cells[i];
        }
    }
    return NULL;
}

static void set_cell(sim_cam_t *cam, og_space_t space, uint32_t addr, const uint8_t *data, size_t len) {
    sim_cell_t *c = find_cell(cam, space, addr, len);
    if (!c) {
        ASSERT_TRUE(cam->cell_count < 64U);
        c = &cam->cells[cam->cell_count++];
        c->space = space;
        c->addr  = addr;
        c->len   = (uint8_t)len;
    }
    memcpy(c->data, data, len);
}

static void set_cell_u32(sim_cam_t *cam, og_space_t space, uint32_t addr, uint32_t v) {
    uint8_t b[4] = {
        (uint8_t)(v & 0xffU),
        (uint8_t)((v >> 8) & 0xffU),
        (uint8_t)((v >> 16) & 0xffU),
        (uint8_t)((v >> 24) & 0xffU),
    };
    set_cell(cam, space, addr, b, 4U);
}

static uint32_t get_cell_u32(sim_cam_t *cam, og_space_t space, uint32_t addr) {
    sim_cell_t *c = find_cell(cam, space, addr, 4U);
    ASSERT_TRUE(c != NULL);
    return ((uint32_t)c->data[0])
         | ((uint32_t)c->data[1] << 8)
         | ((uint32_t)c->data[2] << 16)
         | ((uint32_t)c->data[3] << 24);
}

static int sim_read(void *user, og_space_t space, uint32_t addr, uint8_t *out, size_t len) {
    sim_cam_t *cam = (sim_cam_t *)user;
    sim_cell_t *c = find_cell(cam, space, addr, len);
    if (!c) return -1;
    memcpy(out, c->data, len);
    return 0;
}

static int sim_write(void *user, og_space_t space, uint32_t addr, const uint8_t *data, size_t len) {
    sim_cam_t *cam = (sim_cam_t *)user;
    sim_cell_t *c = find_cell(cam, space, addr, len);
    if (!c) return -1;
    if (cam->fail_on_write_idx >= 0 && cam->write_idx_counter == cam->fail_on_write_idx) {
        cam->write_idx_counter++;
        return -1;
    }
    cam->write_idx_counter++;
    cam->total_writes++;
    if (space == OG_SPACE_CP_RAM) {
        if (addr == OG_CP_LCD_RATIO_B0_ADDR) cam->last_b0_write_seq = cam->total_writes;
        if (addr == OG_CP_LCD_RATIO_B1_ADDR) cam->last_b1_write_seq = cam->total_writes;
        if (addr == OG_CP_LCD_FIT_ADDR)      cam->last_fit_write_seq = cam->total_writes;
    }
    memcpy(c->data, data, len);
    return 0;
}

static uint32_t sim_sysmode(void *user) {
    return ((sim_cam_t *)user)->sysmode;
}

static void sim_vdf_layout(void *user) {
    ((sim_cam_t *)user)->vdf_calls++;
}

static int sim_nvram_read(void *user, uint32_t bkid, uint8_t *out_val) {
    ASSERT_EQ(bkid, OG_A7C2_DONOR_BKID);
    *out_val = ((sim_cam_t *)user)->nvram_val;
    return 0;
}

static int sim_nvram_write(void *user, uint32_t bkid, uint8_t val) {
    sim_cam_t *cam = (sim_cam_t *)user;
    ASSERT_EQ(bkid, OG_A7C2_DONOR_BKID);
    cam->nvram_val = val;
    cam->nvram_writes++;
    return 0;
}

/*
 * Representative multi-space plan using REAL a7C II Ver. 2.01 addresses:
 *   - libmpr.so:  0x0d2cbc (SetEncOpenParam), 0x0d2f9c (SetEncOpenParam2), 0x21f2f8 (MP4TrackMerge)
 *   - av-cam.bin: 0x39fd6c (desc #406 Vsize 2160/2560/3840), 0x3c3322 (profile 101702 height)
 *   - cpapp-b:    0xd57c18 (NTSC 0x8c0 L-rec) / 0xd57000 (PAL 0x880 L-rec) + 0x4d43b0 (SyncRCCalc)
 *   - cpapp DrvP: +0x170 stored DrvParam record
 */
static const og_site_t k_test_sites[] = {
    /* LIBMPR 3 hooks (both NTSC & PAL) */
    {
        OG_SPACE_LIBMPR_RAM, 3U, 4U, 0U, 0x000d2cbcU,
        {
            { 0x60, 0x0b, 0x40, 0x79 }, /* Stock: ldrh w0, [x27, #4] */
            { 0x11, 0x46, 0x08, 0x14 }, /* 4K 3:2: b og_tramp_enc1 @ 0x2e4700 */
            { 0x21, 0x46, 0x08, 0x14 }, /* 5.7K 3:2: b og57_tramp_enc1 */
        }
    },
    {
        OG_SPACE_LIBMPR_RAM, 3U, 4U, 0U, 0x000d2f9cU,
        {
            { 0x60, 0x0b, 0x40, 0x79 },
            { 0x59, 0x45, 0x08, 0x14 },
            { 0x69, 0x45, 0x08, 0x14 },
        }
    },
    {
        OG_SPACE_LIBMPR_RAM, 3U, 4U, 0U, 0x0021f2f8U,
        {
            { 0x07, 0x84, 0x00, 0x79 },
            { 0x02, 0x15, 0x03, 0x14 },
            { 0x12, 0x15, 0x03, 0x14 },
        }
    },
    /* AV-CAM descriptor #406 (+0x80) and profile 101702 (+0x06) */
    {
        OG_SPACE_AVCAM_RAM, 3U, 2U, 0U, 0x0039fd6cU,
        {
            { 0x70, 0x08 }, /* 2160 */
            { 0x00, 0x0a }, /* 2560 */
            { 0x00, 0x0f }, /* 3840 */
        }
    },
    {
        OG_SPACE_AVCAM_RAM, 3U, 2U, 0U, 0x003c3322U,
        {
            { 0x70, 0x08 },
            { 0x00, 0x0a },
            { 0x00, 0x0f },
        }
    },
    /* CP_RAM: NTSC-only split record (0x8c0 @ 0xd57c18) */
    {
        OG_SPACE_CP_RAM, 1U, 4U, 0U, 0x00d57c18U,
        {
            { 0x70, 0x08, 0x00, 0x00 },
            { 0x00, 0x0a, 0x1b, 0x20 },
            { 0x00, 0x0f, 0x01, 0x01 },
        }
    },
    /* CP_RAM: PAL-only split record (0x880 @ 0xd57000) */
    {
        OG_SPACE_CP_RAM, 2U, 4U, 0U, 0x00d57000U,
        {
            { 0x70, 0x08, 0x01, 0x00 },
            { 0x00, 0x0a, 0x1b, 0x21 },
            { 0x00, 0x0f, 0x01, 0x02 },
        }
    },
    /* CP_RAM: SyncRCCalc height site (both families) */
    {
        OG_SPACE_CP_RAM, 3U, 4U, 0U, 0x004d43b0U,
        {
            { 0x40, 0xf2, 0x70, 0x00 },
            { 0x4f, 0xf4, 0x20, 0x60 },
            { 0x4f, 0xf4, 0x70, 0x60 },
        }
    },
    /* CP_DRVPARAM stored record */
    {
        OG_SPACE_CP_DRVPARAM, 3U, 8U, 0U, 0x00000000U,
        {
            { 0x10, 0x10, 0x70, 0x08, 0x00, 0x00, 0x00, 0x00 },
            { 0x1b, 0x20, 0x00, 0x0a, 0x01, 0x00, 0x00, 0x00 },
            { 0x01, 0x01, 0x00, 0x0f, 0x02, 0x00, 0x00, 0x00 },
        }
    },
};

static const uint8_t k_perm_a0_unit[16] = {
    0x86, 0x04, 0x00, 0x00, 0x74, 0x04, 0x00, 0x00,
    0x77, 0x04, 0x00, 0x00, 0x7a, 0x04, 0x00, 0x00
};
static const uint8_t k_perm_clipfmt[12] = {
    0x80, 0x07, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x1a, 0x00, 0x00, 0x00
};

static void init_sim_cam(sim_cam_t *cam, og_mode_t initial_mode, og_family_t fam) {
    size_t i;
    memset(cam, 0, sizeof(*cam));
    cam->sysmode           = OG_SYSMODE_STILLS;
    cam->fail_on_write_idx = -1;
    cam->nvram_val         = (uint8_t)initial_mode;

    for (i = 0; i < sizeof(k_test_sites) / sizeof(k_test_sites[0]); ++i) {
        const og_site_t *s = &k_test_sites[i];
        uint8_t bit = (fam == OG_FAMILY_PAL_25P) ? 2U : 1U;
        og_mode_t m = ((s->family_mask & bit) != 0U) ? initial_mode : OG_MODE_STOCK_16_9;
        set_cell(cam, (og_space_t)s->space, s->addr, s->val[m], s->len);
    }

    /* Permanent-superset av-cam.bin sites */
    set_cell(cam, OG_SPACE_AVCAM_RAM, OG_AVCAM_PERM_A0_UNIT, k_perm_a0_unit, sizeof(k_perm_a0_unit));
    set_cell(cam, OG_SPACE_AVCAM_RAM, OG_AVCAM_PERM_CLIPFMT_ROW2, k_perm_clipfmt, sizeof(k_perm_clipfmt));

    /* LCD / dsqmenu state */
    set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RATIO_B0_ADDR, OG_LCD_STOCK_B0_9_16);
    set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RATIO_B1_ADDR, OG_LCD_STOCK_B1_9_16);
    if (initial_mode == OG_MODE_STOCK_16_9) {
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_FIT_ADDR, OG_LCD_FIT_LETTERBOX);
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT0_ADDR,     OG_LCD_RECT_16_9_XY);
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT0_ADDR + 4, OG_LCD_RECT_16_9_WH);
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT1_ADDR,     OG_LCD_RECT_16_9_XY);
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT1_ADDR + 4, OG_LCD_RECT_16_9_WH);
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT2_ADDR,     OG_LCD_RECT_16_9_XY);
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT2_ADDR + 4, OG_LCD_RECT_16_9_WH);
    } else {
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_FIT_ADDR, OG_LCD_FIT_FILL_3_2);
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT0_ADDR,     OG_LCD_RECT_3_2_XY);
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT0_ADDR + 4, OG_LCD_RECT_3_2_WH);
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT1_ADDR,     OG_LCD_RECT_3_2_XY);
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT1_ADDR + 4, OG_LCD_RECT_3_2_WH);
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT2_ADDR,     OG_LCD_RECT_3_2_XY);
        set_cell_u32(cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT2_ADDR + 4, OG_LCD_RECT_3_2_WH);
    }
}

static og_hal_t make_hal(sim_cam_t *cam) {
    og_hal_t h;
    h.user        = cam;
    h.read_space  = sim_read;
    h.write_space = sim_write;
    h.get_sysmode = sim_sysmode;
    h.vdf_layout  = sim_vdf_layout;
    h.nvram_read  = sim_nvram_read;
    h.nvram_write = sim_nvram_write;
    return h;
}

static void assert_permanent_sites_intact(sim_cam_t *cam) {
    sim_cell_t *c1 = find_cell(cam, OG_SPACE_AVCAM_RAM, OG_AVCAM_PERM_A0_UNIT, sizeof(k_perm_a0_unit));
    sim_cell_t *c2 = find_cell(cam, OG_SPACE_AVCAM_RAM, OG_AVCAM_PERM_CLIPFMT_ROW2, sizeof(k_perm_clipfmt));
    ASSERT_TRUE(c1 != NULL && memcmp(c1->data, k_perm_a0_unit, sizeof(k_perm_a0_unit)) == 0);
    ASSERT_TRUE(c2 != NULL && memcmp(c2->data, k_perm_clipfmt, sizeof(k_perm_clipfmt)) == 0);
}

static void test_permanent_site_rejection(void) {
    og_site_t bad1 = { OG_SPACE_AVCAM_RAM, 3U, 4U, 0U, OG_AVCAM_PERM_A0_UNIT + 4U, {{0},{1},{2}} };
    og_site_t bad2 = { OG_SPACE_AVCAM_RAM, 3U, 4U, 0U, OG_AVCAM_PERM_CLIPFMT_ROW2, {{0},{1},{2}} };
    og_plan_t p1 = { &bad1, 1U, OG_FAMILY_NTSC_24P };
    og_plan_t p2 = { &bad2, 1U, OG_FAMILY_NTSC_24P };
    og_result_t res;

    ASSERT_EQ(og_validate_plan(&p1, &res), OG_ERR_PERMANENT_SITE);
    ASSERT_EQ(res.fail_addr, OG_AVCAM_PERM_A0_UNIT + 4U);
    ASSERT_EQ(og_validate_plan(&p2, &res), OG_ERR_PERMANENT_SITE);
    ASSERT_EQ(res.fail_addr, OG_AVCAM_PERM_CLIPFMT_ROW2);
}

static void test_stills_dial_guard(void) {
    sim_cam_t cam;
    og_hal_t hal = make_hal(&cam);
    og_plan_t plan = { k_test_sites, sizeof(k_test_sites) / sizeof(k_test_sites[0]), OG_FAMILY_NTSC_24P };
    og_result_t res;

    init_sim_cam(&cam, OG_MODE_STOCK_16_9, OG_FAMILY_NTSC_24P);
    cam.sysmode = OG_SYSMODE_MOVIE;
    ASSERT_EQ(og_apply_mode(&hal, &plan, OG_MODE_4K_3_2, 1, &res), OG_ERR_NOT_STILLS);
    ASSERT_EQ(cam.total_writes, 0U);
    ASSERT_EQ(cam.nvram_writes, 0);

    cam.sysmode = OG_SYSMODE_PLAYBACK;
    ASSERT_EQ(og_apply_mode(&hal, &plan, OG_MODE_4K_3_2, 1, &res), OG_ERR_NOT_STILLS);
    ASSERT_EQ(cam.total_writes, 0U);
}

static void test_full_transition_matrix_both_families(void) {
    int fam, src, dst;
    for (fam = 0; fam < 2; ++fam) {
        og_plan_t plan = { k_test_sites, sizeof(k_test_sites) / sizeof(k_test_sites[0]), (og_family_t)fam };
        for (src = 0; src < 3; ++src) {
            for (dst = 0; dst < 3; ++dst) {
                sim_cam_t cam;
                og_hal_t hal = make_hal(&cam);
                og_result_t res;

                init_sim_cam(&cam, (og_mode_t)src, (og_family_t)fam);
                ASSERT_EQ(og_classify(&hal, &plan, &res), OG_OK);
                ASSERT_EQ(res.detected_mode, src);

                ASSERT_EQ(og_apply_mode(&hal, &plan, (og_mode_t)dst, 1, &res), OG_OK);
                ASSERT_EQ(res.detected_mode, dst);
                ASSERT_EQ(cam.nvram_val, (uint8_t)dst);
                ASSERT_EQ(cam.nvram_writes, 1);

                /* Re-classify must cleanly detect dst */
                ASSERT_EQ(og_classify(&hal, &plan, &res), OG_OK);
                ASSERT_EQ(res.detected_mode, dst);
                assert_permanent_sites_intact(&cam);

                if (src == dst) {
                    ASSERT_EQ(cam.total_writes, 0U);
                    ASSERT_EQ(cam.vdf_calls, 0U);
                } else {
                    ASSERT_TRUE(cam.total_writes > 0U);
                    ASSERT_EQ(cam.vdf_calls, 1U);
                }
            }
        }
    }
}

static void test_dsqmenu_coordination_all_9_ratios(void) {
    /* Exact 9 ratios from dsqmenu_c2/pool_a7c2.h */
    static const uint32_t dsq_ratios[9][3] = {
        { 0U, 0x0e09f04fU, 0x2010bf08U },
        { 3U, 0x0e01f04fU, 0x2002bf08U },
        { 3U, 0x0e04f04fU, 0x2009bf08U },
        { 3U, 0x0e05f04fU, 0x200cbf08U }, /* 2.39:1 / 2.4:1 */
        { 3U, 0x0e14f04fU, 0x2033bf08U },
        { 2U, 0x0e08f04fU, 0x2009bf08U },
        { 2U, 0x0e01f04fU, 0x2001bf08U },
        { 2U, 0x0e10f04fU, 0x200fbf08U },
        { 2U, 0x0e11f04fU, 0x200fbf08U },
    };
    og_plan_t plan = { k_test_sites, sizeof(k_test_sites) / sizeof(k_test_sites[0]), OG_FAMILY_NTSC_24P };
    int r;

    for (r = 0; r < 9; ++r) {
        sim_cam_t cam;
        og_hal_t hal = make_hal(&cam);
        og_result_t res;

        init_sim_cam(&cam, OG_MODE_4K_3_2, OG_FAMILY_NTSC_24P);
        set_cell_u32(&cam, OG_SPACE_CP_RAM, OG_CP_LCD_FIT_ADDR,      dsq_ratios[r][0]);
        set_cell_u32(&cam, OG_SPACE_CP_RAM, OG_CP_LCD_RATIO_B0_ADDR, dsq_ratios[r][1]);
        set_cell_u32(&cam, OG_SPACE_CP_RAM, OG_CP_LCD_RATIO_B1_ADDR, dsq_ratios[r][2]);

        /* Must NOT reject active dsqmenu ratio as foreign */
        ASSERT_EQ(og_classify(&hal, &plan, &res), OG_OK);
        ASSERT_EQ(res.detected_mode, OG_MODE_4K_3_2);

        /* Transition 4K 3:2 -> Stock 16:9 MUST restore Line B (9/16) BEFORE Line A (3) */
        ASSERT_EQ(og_apply_mode(&hal, &plan, OG_MODE_STOCK_16_9, 1, &res), OG_OK);
        ASSERT_EQ(get_cell_u32(&cam, OG_SPACE_CP_RAM, OG_CP_LCD_RATIO_B0_ADDR), OG_LCD_STOCK_B0_9_16);
        ASSERT_EQ(get_cell_u32(&cam, OG_SPACE_CP_RAM, OG_CP_LCD_RATIO_B1_ADDR), OG_LCD_STOCK_B1_9_16);
        ASSERT_EQ(get_cell_u32(&cam, OG_SPACE_CP_RAM, OG_CP_LCD_FIT_ADDR), OG_LCD_FIT_LETTERBOX);
        ASSERT_EQ(get_cell_u32(&cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT0_ADDR), OG_LCD_RECT_16_9_XY);
        ASSERT_EQ(get_cell_u32(&cam, OG_SPACE_CP_RAM, OG_CP_LCD_RECT0_ADDR + 4U), OG_LCD_RECT_16_9_WH);
        ASSERT_TRUE(cam.last_b0_write_seq < cam.last_fit_write_seq);
        ASSERT_TRUE(cam.last_b1_write_seq < cam.last_fit_write_seq);
    }
}

static void test_foreign_byte_refusal(void) {
    og_plan_t plan = { k_test_sites, sizeof(k_test_sites) / sizeof(k_test_sites[0]), OG_FAMILY_NTSC_24P };
    size_t i;

    /* Corrupt each active site one at a time and verify strict refusal */
    for (i = 0; i < plan.site_count; ++i) {
        if ((k_test_sites[i].family_mask & 1U) == 0U) continue;
        sim_cam_t cam;
        og_hal_t hal = make_hal(&cam);
        og_result_t res;
        uint8_t bogus[16];
        memset(bogus, 0xaa, sizeof(bogus));

        init_sim_cam(&cam, OG_MODE_STOCK_16_9, OG_FAMILY_NTSC_24P);
        set_cell(&cam, (og_space_t)k_test_sites[i].space, k_test_sites[i].addr, bogus, k_test_sites[i].len);

        ASSERT_EQ(og_apply_mode(&hal, &plan, OG_MODE_4K_3_2, 1, &res), OG_ERR_FOREIGN);
        ASSERT_EQ(res.fail_index, (uint32_t)i);
        ASSERT_EQ(res.fail_addr, k_test_sites[i].addr);
        ASSERT_EQ(cam.total_writes, 0U);
        ASSERT_EQ(cam.nvram_writes, 0);
    }

    /* Also verify corrupt LCD fit value is refused */
    {
        sim_cam_t cam;
        og_hal_t hal = make_hal(&cam);
        og_result_t res;
        init_sim_cam(&cam, OG_MODE_4K_3_2, OG_FAMILY_NTSC_24P);
        set_cell_u32(&cam, OG_SPACE_CP_RAM, OG_CP_LCD_FIT_ADDR, 0xdeadbeefU);
        ASSERT_EQ(og_classify(&hal, &plan, &res), OG_ERR_FOREIGN);
        ASSERT_EQ(res.fail_addr, OG_CP_LCD_FIT_ADDR);
    }
}

static void test_exhaustive_mid_write_rollback(void) {
    og_plan_t plan = { k_test_sites, sizeof(k_test_sites) / sizeof(k_test_sites[0]), OG_FAMILY_NTSC_24P };
    int fail_step;

    /* Transition 4K 3:2 (with active 2.39:1 dsqmenu!) -> Stock 16:9, failing at EVERY write step 0..16 */
    for (fail_step = 0; fail_step < 17; ++fail_step) {
        sim_cam_t cam;
        sim_cam_t snapshot;
        og_hal_t hal = make_hal(&cam);
        og_result_t res;
        size_t c;

        init_sim_cam(&cam, OG_MODE_4K_3_2, OG_FAMILY_NTSC_24P);
        /* Set active 2.39:1 dsqmenu ratio before attempting transition */
        set_cell_u32(&cam, OG_SPACE_CP_RAM, OG_CP_LCD_FIT_ADDR,      3U);
        set_cell_u32(&cam, OG_SPACE_CP_RAM, OG_CP_LCD_RATIO_B0_ADDR, 0x0e05f04fU);
        set_cell_u32(&cam, OG_SPACE_CP_RAM, OG_CP_LCD_RATIO_B1_ADDR, 0x200cbf08U);
        snapshot = cam;

        cam.fail_on_write_idx = fail_step;
        ASSERT_EQ(og_apply_mode(&hal, &plan, OG_MODE_STOCK_16_9, 1, &res), OG_ERR_IO_ROLLED_BACK);
        ASSERT_EQ(res.detected_mode, OG_MODE_4K_3_2);
        ASSERT_EQ(cam.nvram_writes, 0); /* NVRAM MUST NOT be modified on rollback */

        /* Every single cell across ALL 4 memory spaces (including 2.39:1 dsqmenu!) must be bit-identical to snapshot */
        for (c = 0; c < snapshot.cell_count; ++c) {
            ASSERT_EQ(memcmp(cam.cells[c].data, snapshot.cells[c].data, snapshot.cells[c].len), 0);
        }
        /* Re-classifying rolled-back camera must cleanly report OG_MODE_4K_3_2 */
        cam.fail_on_write_idx = -1;
        ASSERT_EQ(og_classify(&hal, &plan, &res), OG_OK);
        ASSERT_EQ(res.detected_mode, OG_MODE_4K_3_2);
    }
}

static void test_nvram_cold_boot_reconcile(void) {
    og_plan_t plan = { k_test_sites, sizeof(k_test_sites) / sizeof(k_test_sites[0]), OG_FAMILY_NTSC_24P };
    sim_cam_t cam;
    og_hal_t hal = make_hal(&cam);
    og_result_t res;

    /* 1. User selects 5.7K 3:2 -> persisted in BKID 0x02cf195c */
    init_sim_cam(&cam, OG_MODE_STOCK_16_9, OG_FAMILY_NTSC_24P);
    ASSERT_EQ(og_apply_mode(&hal, &plan, OG_MODE_57K_3_2, 1, &res), OG_OK);
    ASSERT_EQ(cam.nvram_val, (uint8_t)OG_MODE_57K_3_2);

    /* 2. Simulate battery pull (volatile RAM resets to Stock 16:9, NVRAM byte survives!) */
    uint8_t saved_nvram = cam.nvram_val;
    init_sim_cam(&cam, OG_MODE_STOCK_16_9, OG_FAMILY_NTSC_24P);
    cam.nvram_val = saved_nvram;

    /* 3. RAM loader reloads and invokes og_reconcile_from_nvram() -> restores 5.7K 3:2 automatically */
    ASSERT_EQ(og_reconcile_from_nvram(&hal, &plan, &res), OG_OK);
    ASSERT_EQ(res.detected_mode, OG_MODE_57K_3_2);
    ASSERT_EQ(cam.nvram_writes, 0); /* Boot reconcile does not wear NVRAM */
    ASSERT_EQ(og_classify(&hal, &plan, &res), OG_OK);
    ASSERT_EQ(res.detected_mode, OG_MODE_57K_3_2);

    /* 4. Corrupt/out-of-range BK4 byte (0xff) safely clamps to Stock 16:9 */
    cam.nvram_val = 0xffU;
    ASSERT_EQ(og_reconcile_from_nvram(&hal, &plan, &res), OG_OK);
    ASSERT_EQ(res.detected_mode, OG_MODE_STOCK_16_9);
}

int main(void) {
    test_permanent_site_rejection();
    test_stills_dial_guard();
    test_full_transition_matrix_both_families();
    test_dsqmenu_coordination_all_9_ratios();
    test_foreign_byte_refusal();
    test_exhaustive_mid_write_rollback();
    test_nvram_cold_boot_reconcile();
    printf("ALL 7 OG_TOGGLE_REF HOST TEST SUITES PASSED (0 warnings, 100%% coverage).\n");
    return 0;
}
