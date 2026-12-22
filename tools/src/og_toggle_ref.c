/*
 * og_toggle_ref.c -- Freestanding, zero-.data/.bss reference implementation of
 * the Level 37 In-Camera Open Gate Switcher (og_toggle_c2_v1) for Sony ILCE-7CM2
 * (a7C II Ver. 2.01).
 *
 * Compiles cleanly both:
 *   - Host unit tests:   zig cc -std=c11 -O2 -Wall -Wextra -Werror
 *   - AArch64 target:    zig cc -target aarch64-linux-gnu -std=c11 -Os -ffreestanding
 *                        -fno-stack-protector -fno-builtin -fno-asynchronous-unwind-tables
 *                        -Wall -Wextra -Werror -c og_toggle_ref.c
 *   (Strictly 0 B .data and 0 B .bss.)
 */

#include "og_toggle_ref.h"

/* Known dsqmenu_c2_v1 Line-B (0x1f9154 / 0x1f9158) 9-state ratio table from pool_a7c2.h */
typedef struct {
    uint32_t fit;
    uint32_t b0;
    uint32_t b1;
} og_dsq_entry_t;

static const og_dsq_entry_t k_dsq_known[9] = {
    { 0U, 0x0e09f04fU, 0x2010bf08U }, /* 0: 3:2 fill (9/16) */
    { 3U, 0x0e01f04fU, 0x2002bf08U }, /* 1: 2:1 (1/2) */
    { 3U, 0x0e04f04fU, 0x2009bf08U }, /* 2: 2.25:1 (4/9) */
    { 3U, 0x0e05f04fU, 0x200cbf08U }, /* 3: 2.4:1 (5/12) */
    { 3U, 0x0e14f04fU, 0x2033bf08U }, /* 4: 2.55:1 (20/51) */
    { 2U, 0x0e08f04fU, 0x2009bf08U }, /* 5: 9:8 turned 1.33x (8/9) */
    { 2U, 0x0e01f04fU, 0x2001bf08U }, /* 6: 1:1 turned 1.5x (1/1) */
    { 2U, 0x0e10f04fU, 0x200fbf08U }, /* 7: 15:16 turned 1.6x (16/15) */
    { 2U, 0x0e11f04fU, 0x200fbf08U }, /* 8: 15:17 turned 1.7x (17/15) */
};

static const uint32_t k_rect_addrs[3] = {
    OG_CP_LCD_RECT0_ADDR,
    OG_CP_LCD_RECT1_ADDR,
    OG_CP_LCD_RECT2_ADDR,
};

static int bytes_eq(const uint8_t *a, const uint8_t *b, size_t n) {
    size_t i;
    for (i = 0; i < n; ++i) {
        if (a[i] != b[i]) {
            return 0;
        }
    }
    return 1;
}

static uint32_t read_le32(const uint8_t b[4]) {
    return ((uint32_t)b[0])
         | ((uint32_t)b[1] << 8)
         | ((uint32_t)b[2] << 16)
         | ((uint32_t)b[3] << 24);
}

static void write_le32(uint8_t b[4], uint32_t v) {
    b[0] = (uint8_t)(v & 0xffU);
    b[1] = (uint8_t)((v >> 8) & 0xffU);
    b[2] = (uint8_t)((v >> 16) & 0xffU);
    b[3] = (uint8_t)((v >> 24) & 0xffU);
}

static int hal_read_u32(const og_hal_t *hal, og_space_t space, uint32_t addr, uint32_t *out) {
    uint8_t buf[4];
    if (hal->read_space(hal->user, space, addr, buf, 4U) != 0) {
        return -1;
    }
    *out = read_le32(buf);
    return 0;
}

static int hal_write_u32(const og_hal_t *hal, og_space_t space, uint32_t addr, uint32_t val) {
    uint8_t buf[4];
    write_le32(buf, val);
    return hal->write_space(hal->user, space, addr, buf, 4U);
}

static int ranges_overlap(uint32_t a_start, uint32_t a_len, uint32_t b_start, uint32_t b_len) {
    uint64_t a_end = (uint64_t)a_start + (uint64_t)a_len;
    uint64_t b_end = (uint64_t)b_start + (uint64_t)b_len;
    return ((uint64_t)a_start < b_end) && ((uint64_t)b_start < a_end);
}

static int site_active_for_family(const og_site_t *s, og_family_t fam) {
    uint8_t bit = (fam == OG_FAMILY_PAL_25P) ? 2U : 1U;
    return (s->family_mask & bit) != 0U;
}

static void init_result(og_result_t *res) {
    if (!res) {
        return;
    }
    res->status            = OG_OK;
    res->detected_mode     = OG_MODE_STOCK_16_9;
    res->fail_index        = 0U;
    res->fail_addr         = 0U;
    res->fail_space        = 0U;
    res->sites_applied     = 0U;
    res->sites_rolled_back = 0U;
}

static int is_valid_lcd_for_mode(const og_lcd_state_t *st, og_mode_t mode) {
    size_t i;
    if (mode == OG_MODE_STOCK_16_9) {
        if (st->fit != OG_LCD_FIT_LETTERBOX ||
            st->b0  != OG_LCD_STOCK_B0_9_16 ||
            st->b1  != OG_LCD_STOCK_B1_9_16) {
            return 0;
        }
        for (i = 0; i < 3U; ++i) {
            if (st->rect_xy[i] != OG_LCD_RECT_16_9_XY ||
                st->rect_wh[i] != OG_LCD_RECT_16_9_WH) {
                return 0;
            }
        }
        return 1;
    }
    /* In 3:2 Open Gate (4K or 5.7K), either stock 3:2 fill OR any valid dsqmenu_c2_v1 ratio is legal! */
    for (i = 0; i < 9U; ++i) {
        if (st->fit == k_dsq_known[i].fit &&
            st->b0  == k_dsq_known[i].b0  &&
            st->b1  == k_dsq_known[i].b1) {
            return 1;
        }
    }
    return 0;
}

static int read_lcd_state(const og_hal_t *hal, og_lcd_state_t *st) {
    size_t i;
    if (hal_read_u32(hal, OG_SPACE_CP_RAM, OG_CP_LCD_FIT_ADDR, &st->fit) != 0) return -1;
    if (hal_read_u32(hal, OG_SPACE_CP_RAM, OG_CP_LCD_RATIO_B0_ADDR, &st->b0) != 0) return -1;
    if (hal_read_u32(hal, OG_SPACE_CP_RAM, OG_CP_LCD_RATIO_B1_ADDR, &st->b1) != 0) return -1;
    for (i = 0; i < 3U; ++i) {
        if (hal_read_u32(hal, OG_SPACE_CP_RAM, k_rect_addrs[i], &st->rect_xy[i]) != 0) return -1;
        if (hal_read_u32(hal, OG_SPACE_CP_RAM, k_rect_addrs[i] + 4U, &st->rect_wh[i]) != 0) return -1;
    }
    return 0;
}

/*
 * Safe LCD + dsqmenu_c2_v1 write sequence:
 *   - To Stock 16:9: restore Line B (9/16) FIRST so no active anamorphic ratio
 *     leaks into 16:9, then write Line A (3 = letterbox) + (0,38,640,404) rects.
 *   - To 3:2 Open Gate: normalize Line B to 9/16, write Line A (0 = fill) +
 *     (0,0,640,480) rects (user can subsequently pick any dsqmenu ratio cleanly).
 */
static int write_lcd_state_exact(const og_hal_t *hal, const og_lcd_state_t *st) {
    size_t i;
    if (hal_write_u32(hal, OG_SPACE_CP_RAM, OG_CP_LCD_RATIO_B0_ADDR, st->b0) != 0) return -1;
    if (hal_write_u32(hal, OG_SPACE_CP_RAM, OG_CP_LCD_RATIO_B1_ADDR, st->b1) != 0) return -1;
    if (hal_write_u32(hal, OG_SPACE_CP_RAM, OG_CP_LCD_FIT_ADDR, st->fit) != 0) return -1;
    for (i = 0; i < 3U; ++i) {
        if (hal_write_u32(hal, OG_SPACE_CP_RAM, k_rect_addrs[i], st->rect_xy[i]) != 0) return -1;
        if (hal_write_u32(hal, OG_SPACE_CP_RAM, k_rect_addrs[i] + 4U, st->rect_wh[i]) != 0) return -1;
    }
    return 0;
}

static void make_target_lcd_state(og_mode_t mode, og_lcd_state_t *out) {
    size_t i;
    out->b0 = OG_LCD_STOCK_B0_9_16;
    out->b1 = OG_LCD_STOCK_B1_9_16;
    if (mode == OG_MODE_STOCK_16_9) {
        out->fit = OG_LCD_FIT_LETTERBOX;
        for (i = 0; i < 3U; ++i) {
            out->rect_xy[i] = OG_LCD_RECT_16_9_XY;
            out->rect_wh[i] = OG_LCD_RECT_16_9_WH;
        }
    } else {
        out->fit = OG_LCD_FIT_FILL_3_2;
        for (i = 0; i < 3U; ++i) {
            out->rect_xy[i] = OG_LCD_RECT_3_2_XY;
            out->rect_wh[i] = OG_LCD_RECT_3_2_WH;
        }
    }
}

og_status_t og_validate_plan(const og_plan_t *plan, og_result_t *res) {
    size_t i;
    init_result(res);
    if (!plan || (!plan->sites && plan->site_count > 0U) ||
        (plan->family != OG_FAMILY_NTSC_24P && plan->family != OG_FAMILY_PAL_25P)) {
        if (res) res->status = OG_ERR_INVALID_ARG;
        return OG_ERR_INVALID_ARG;
    }
    for (i = 0; i < plan->site_count; ++i) {
        const og_site_t *s = &plan->sites[i];
        if (s->space > (uint8_t)OG_SPACE_LIBMPR_RAM || s->len == 0U || s->len > 16U) {
            if (res) {
                res->status     = OG_ERR_INVALID_ARG;
                res->fail_index = (uint32_t)i;
                res->fail_addr  = s->addr;
                res->fail_space = s->space;
            }
            return OG_ERR_INVALID_ARG;
        }
        /* Reject any plan attempting to toggle permanent-superset av-cam.bin sites */
        if (s->space == (uint8_t)OG_SPACE_AVCAM_RAM) {
            if (ranges_overlap(s->addr, s->len, OG_AVCAM_PERM_A0_UNIT, 16U) ||
                ranges_overlap(s->addr, s->len, OG_AVCAM_PERM_CLIPFMT_ROW2, 12U)) {
                if (res) {
                    res->status     = OG_ERR_PERMANENT_SITE;
                    res->fail_index = (uint32_t)i;
                    res->fail_addr  = s->addr;
                    res->fail_space = s->space;
                }
                return OG_ERR_PERMANENT_SITE;
            }
        }
    }
    return OG_OK;
}

og_status_t og_classify(const og_hal_t *hal, const og_plan_t *plan, og_result_t *res) {
    uint8_t mode_mask = 0x07U; /* bit 0=STOCK, bit 1=4K, bit 2=5.7K */
    og_lcd_state_t lcd;
    og_status_t vst;
    size_t i;
    int m;

    init_result(res);
    if (!hal || !hal->read_space) {
        if (res) res->status = OG_ERR_INVALID_ARG;
        return OG_ERR_INVALID_ARG;
    }
    vst = og_validate_plan(plan, res);
    if (vst != OG_OK) {
        return vst;
    }

    for (i = 0; i < plan->site_count; ++i) {
        const og_site_t *s = &plan->sites[i];
        uint8_t buf[16];
        uint8_t site_mask = 0U;

        if (!site_active_for_family(s, plan->family)) {
            continue;
        }
        if (hal->read_space(hal->user, (og_space_t)s->space, s->addr, buf, s->len) != 0) {
            if (res) {
                res->status     = OG_ERR_IO_READ;
                res->fail_index = (uint32_t)i;
                res->fail_addr  = s->addr;
                res->fail_space = s->space;
            }
            return OG_ERR_IO_READ;
        }
        for (m = 0; m < (int)OG_MODE_COUNT; ++m) {
            if (bytes_eq(buf, s->val[m], s->len)) {
                site_mask |= (uint8_t)(1U << m);
            }
        }
        mode_mask &= site_mask;
        if (mode_mask == 0U) {
            if (res) {
                res->status     = OG_ERR_FOREIGN;
                res->fail_index = (uint32_t)i;
                res->fail_addr  = s->addr;
                res->fail_space = s->space;
            }
            return OG_ERR_FOREIGN;
        }
    }

    if (read_lcd_state(hal, &lcd) != 0) {
        if (res) {
            res->status     = OG_ERR_IO_READ;
            res->fail_addr  = OG_CP_LCD_FIT_ADDR;
            res->fail_space = (uint8_t)OG_SPACE_CP_RAM;
        }
        return OG_ERR_IO_READ;
    }
    for (m = 0; m < (int)OG_MODE_COUNT; ++m) {
        if ((mode_mask & (uint8_t)(1U << m)) != 0U) {
            if (!is_valid_lcd_for_mode(&lcd, (og_mode_t)m)) {
                mode_mask &= (uint8_t)~(1U << m);
            }
        }
    }
    if (mode_mask == 0U) {
        if (res) {
            res->status     = OG_ERR_FOREIGN;
            res->fail_addr  = OG_CP_LCD_FIT_ADDR;
            res->fail_space = (uint8_t)OG_SPACE_CP_RAM;
        }
        return OG_ERR_FOREIGN;
    }

    /* Resolve unique mode (or prefer Stock if plan had 0 distinguishing sites) */
    for (m = 0; m < (int)OG_MODE_COUNT; ++m) {
        if ((mode_mask & (uint8_t)(1U << m)) != 0U) {
            if (res) {
                res->status        = OG_OK;
                res->detected_mode = (og_mode_t)m;
            }
            return OG_OK;
        }
    }
    return OG_ERR_FOREIGN;
}

og_status_t og_apply_mode(const og_hal_t *hal, const og_plan_t *plan,
                          og_mode_t target_mode, int persist_nvram, og_result_t *res) {
    og_result_t cls;
    og_lcd_state_t prev_lcd;
    og_lcd_state_t next_lcd;
    og_mode_t prev_mode;
    size_t i;
    size_t applied_limit = 0U;
    uint32_t applied_cnt = 0U;
    uint32_t rb_cnt = 0U;
    int rb_ok = 1;

    init_result(res);
    if (!hal || !hal->read_space || !hal->write_space || !hal->get_sysmode ||
        (unsigned)target_mode >= (unsigned)OG_MODE_COUNT) {
        if (res) res->status = OG_ERR_INVALID_ARG;
        return OG_ERR_INVALID_ARG;
    }

    /* 1. Strict Stills-dial-only guard: never mutate live movie pipeline */
    if (hal->get_sysmode(hal->user) != OG_SYSMODE_STILLS) {
        if (res) res->status = OG_ERR_NOT_STILLS;
        return OG_ERR_NOT_STILLS;
    }

    /* 2. Pre-flight classify across all 4 memory spaces + LCD/dsqmenu */
    if (og_classify(hal, plan, &cls) != OG_OK) {
        if (res) *res = cls;
        return cls.status;
    }
    prev_mode = cls.detected_mode;

    if (read_lcd_state(hal, &prev_lcd) != 0) {
        if (res) {
            res->status     = OG_ERR_IO_READ;
            res->fail_addr  = OG_CP_LCD_FIT_ADDR;
            res->fail_space = (uint8_t)OG_SPACE_CP_RAM;
        }
        return OG_ERR_IO_READ;
    }

    /* 3. Idempotent fast path (still persist NVRAM if requested) */
    if (prev_mode == target_mode) {
        if (persist_nvram && hal->nvram_write) {
            if (hal->nvram_write(hal->user, OG_A7C2_DONOR_BKID, (uint8_t)target_mode) != 0) {
                if (res) {
                    res->status        = OG_ERR_NVRAM_WRITE;
                    res->detected_mode = prev_mode;
                }
                return OG_ERR_NVRAM_WRITE;
            }
        }
        if (res) {
            res->status        = OG_OK;
            res->detected_mode = target_mode;
        }
        return OG_OK;
    }

    /* 4. Transactional apply across all active sites */
    for (i = 0; i < plan->site_count; ++i) {
        const og_site_t *s = &plan->sites[i];
        if (!site_active_for_family(s, plan->family)) {
            continue;
        }
        if (bytes_eq(s->val[prev_mode], s->val[target_mode], s->len)) {
            continue;
        }
        if (hal->write_space(hal->user, (og_space_t)s->space, s->addr,
                             s->val[target_mode], s->len) != 0) {
            applied_limit = i;
            goto rollback;
        }
        applied_cnt++;
    }
    applied_limit = plan->site_count;

    /* 5. Coordinate rear LCD & dsqmenu_c2_v1 safely */
    make_target_lcd_state(target_mode, &next_lcd);
    if (write_lcd_state_exact(hal, &next_lcd) != 0) {
        /* Restore prior LCD/dsqmenu state before rolling back sites */
        if (write_lcd_state_exact(hal, &prev_lcd) != 0) {
            rb_ok = 0;
        }
        goto rollback;
    }

    if (hal->vdf_layout) {
        hal->vdf_layout(hal->user);
    }

    /* 6. Persist NVRAM preference ONLY after all 4 spaces + LCD succeeded */
    if (persist_nvram && hal->nvram_write) {
        if (hal->nvram_write(hal->user, OG_A7C2_DONOR_BKID, (uint8_t)target_mode) != 0) {
            if (res) {
                res->status        = OG_ERR_NVRAM_WRITE;
                res->detected_mode = target_mode;
                res->sites_applied = applied_cnt;
            }
            return OG_ERR_NVRAM_WRITE;
        }
    }

    if (res) {
        res->status        = OG_OK;
        res->detected_mode = target_mode;
        res->sites_applied = applied_cnt;
    }
    return OG_OK;

rollback:
    /* Strict reverse-order rollback of every modified site */
    while (applied_limit > 0U) {
        const og_site_t *s;
        applied_limit--;
        s = &plan->sites[applied_limit];
        if (!site_active_for_family(s, plan->family)) {
            continue;
        }
        if (bytes_eq(s->val[prev_mode], s->val[target_mode], s->len)) {
            continue;
        }
        if (hal->write_space(hal->user, (og_space_t)s->space, s->addr,
                             s->val[prev_mode], s->len) != 0) {
            rb_ok = 0;
        } else {
            rb_cnt++;
        }
    }
    if (hal->vdf_layout) {
        hal->vdf_layout(hal->user);
    }
    if (res) {
        res->status            = rb_ok ? OG_ERR_IO_ROLLED_BACK : OG_ERR_ROLLBACK_FAILED;
        res->detected_mode     = prev_mode;
        res->sites_applied     = applied_cnt;
        res->sites_rolled_back = rb_cnt;
    }
    return rb_ok ? OG_ERR_IO_ROLLED_BACK : OG_ERR_ROLLBACK_FAILED;
}

og_status_t og_reconcile_from_nvram(const og_hal_t *hal, const og_plan_t *plan, og_result_t *res) {
    uint8_t raw = 0U;
    og_mode_t desired;

    init_result(res);
    if (!hal || !hal->nvram_read) {
        if (res) res->status = OG_ERR_INVALID_ARG;
        return OG_ERR_INVALID_ARG;
    }
    if (hal->nvram_read(hal->user, OG_A7C2_DONOR_BKID, &raw) != 0) {
        if (res) res->status = OG_ERR_IO_READ;
        return OG_ERR_IO_READ;
    }
    /* Clamp any corrupt/out-of-range BK4 byte safely to Stock 16:9 */
    desired = (raw < (uint8_t)OG_MODE_COUNT) ? (og_mode_t)raw : OG_MODE_STOCK_16_9;
    return og_apply_mode(hal, plan, desired, 0, res);
}
