/*
 * og_toggle_ref.h -- Freestanding, zero-.data/.bss reference state machine for
 * Sony ILCE-7CM2 (a7C II Ver. 2.01) Level 37 In-Camera Open Gate Switcher (og_toggle_c2_v1).
 *
 * Coordinates all 4 memory spaces atomically across NTSC (24p) and PAL (25p):
 *   1. OG_SPACE_CP_RAM       : cpapp-b.bin sensor split records + SyncRCCalc + rear LCD/dsqmenu
 *   2. OG_SPACE_CP_DRVPARAM  : cpapp stored DrvParam record (IMAGER 0x18aeb8c -> +0x684 -> +0x170)
 *   3. OG_SPACE_AVCAM_RAM    : av-cam.bin physical RAM (0x401000000UL) descriptor/profile heights
 *   4. OG_SPACE_LIBMPR_RAM   : libmpr.so RX hooks (0x0d2cbc, 0x0d2f9c, 0x21f2f8)
 *
 * Strictly enforces:
 *   - Stills-dial-only guard (APPFW_SYSTEM_MODE @ 0x285f040 == 2)
 *   - Pre-flight full classification across all 4 spaces (refuses foreign bytes)
 *   - Safe dsqmenu_c2_v1 Line-B (0x1f9154/58) & Line-A (0x1f8f4c) + rect reset
 *   - Reverse-order transactional rollback on any mid-write I/O failure
 *   - NVRAM preference persistence on zero-consumer donor BKID 0x02cf195c
 *     (BKID_APP_SETTING_ANGLE_OF_VIEW_QUALITY, leaf didx=0x09a @ 0x5a43bc8)
 *   - Permanent-superset invariants untouched (dmmwb4688, play2560, avdec_og,
 *     play57proxy, av-cam A0-unit 0x39181c, clip-format row 2 0x38f734)
 */

#ifndef OG_TOGGLE_REF_H
#define OG_TOGGLE_REF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Verified a7C II Ver. 2.01 hardware/firmware constants */
#define OG_A7C2_APPFW_SYSTEM_MODE   0x0285f040UL /* 2 = Stills, 3 = Movie, 4 = Playback */
#define OG_A7C2_APPFW_VDF_LAYOUT    0x034c5f18UL /* lock, vdf_set_yuv_layout, unlock */
#define OG_A7C2_BACKUP_WRITE_PLT    0x0165eb40UL /* Backup_write(u32 bkid, const void* buf, u32 sz) */
#define OG_A7C2_BACKUP_SYNC_PLT     0x0165f400UL /* Backup_sync_all() */
#define OG_A7C2_DONOR_DIDX          0x009au      /* Shooting > Image Quality/Rec (0x51e50f0) */
#define OG_A7C2_DONOR_LEAF_VA       0x05a43bc8UL /* 3 rows @ 0x5a1c5b8, scr1=0xd4, sid=0x0584 */
#define OG_A7C2_DONOR_BKID          0x02cf195cU  /* BKID_APP_SETTING_ANGLE_OF_VIEW_QUALITY (1B a=0x60) */
#define OG_A7C2_CP_IMAGER_PTR       0x018aeb8cU  /* -> +0x684 (CTRL_DRVPARAM) -> +0x170 (stored rec) */
#define OG_A7C2_AVCAM_PHYS_BASE     0x401000000ULL

/* Verified a7C II Ver. 2.01 cpapp-b.bin LCD / dsqmenu_c2_v1 addresses & values */
#define OG_CP_LCD_FIT_ADDR          0x001f8f4cU  /* Line A: 0 = fill (3:2), 3 = letterbox (16:9 / dsq) */
#define OG_CP_LCD_RATIO_B0_ADDR     0x001f9154U  /* Line B word 0: stock 9/16 = 0x0e09f04f */
#define OG_CP_LCD_RATIO_B1_ADDR     0x001f9158U  /* Line B word 1: stock 9/16 = 0x2010bf08 */
#define OG_CP_LCD_RECT0_ADDR        0x00ec4350U  /* Primary movie frame rect (u32 xy, u32 wh) */
#define OG_CP_LCD_RECT1_ADDR        0x00ec43c8U  /* Secondary movie frame rect */
#define OG_CP_LCD_RECT2_ADDR        0x00ec4440U  /* Tertiary movie frame rect */

#define OG_LCD_FIT_FILL_3_2         0x00000000U
#define OG_LCD_FIT_LETTERBOX        0x00000003U
#define OG_LCD_FIT_PILLARBOX        0x00000002U
#define OG_LCD_STOCK_B0_9_16        0x0e09f04fU
#define OG_LCD_STOCK_B1_9_16        0x2010bf08U
#define OG_LCD_RECT_16_9_XY         0x00260000U  /* x=0, y=38 */
#define OG_LCD_RECT_16_9_WH         0x01940280U  /* w=640, h=404 */
#define OG_LCD_RECT_3_2_XY          0x00000000U  /* x=0, y=0 */
#define OG_LCD_RECT_3_2_WH          0x01e00280U  /* w=640, h=480 */

/* Permanent-superset addresses (MUST NEVER be reverted by toggle) */
#define OG_AVCAM_PERM_A0_UNIT       0x0039181cU  /* unit-type row 3 (>8.84M px) */
#define OG_AVCAM_PERM_CLIPFMT_ROW2  0x0038f734U  /* unused 7680x4320 -> 1920x1280 */

/* System modes matching *APPFW_SYSTEM_MODE */
#define OG_SYSMODE_STILLS           2U
#define OG_SYSMODE_MOVIE            3U
#define OG_SYSMODE_PLAYBACK         4U

typedef enum {
    OG_MODE_STOCK_16_9 = 0,
    OG_MODE_4K_3_2     = 1,
    OG_MODE_57K_3_2    = 2,
    OG_MODE_COUNT      = 3
} og_mode_t;

typedef enum {
    OG_FAMILY_NTSC_24P = 0, /* drive mode 0x8c0 */
    OG_FAMILY_PAL_25P  = 1  /* drive mode 0x880 */
} og_family_t;

typedef enum {
    OG_SPACE_CP_RAM      = 0,
    OG_SPACE_CP_DRVPARAM = 1,
    OG_SPACE_AVCAM_RAM   = 2,
    OG_SPACE_LIBMPR_RAM  = 3
} og_space_t;

typedef enum {
    OG_OK                    = 0,
    OG_ERR_INVALID_ARG       = -1,
    OG_ERR_NOT_STILLS        = -2,
    OG_ERR_FOREIGN           = -3,
    OG_ERR_IO_READ           = -4,
    OG_ERR_IO_ROLLED_BACK    = -5,
    OG_ERR_ROLLBACK_FAILED   = -6,
    OG_ERR_NVRAM_WRITE       = -7,
    OG_ERR_PERMANENT_SITE    = -8
} og_status_t;

/*
 * Single toggleable patch entry spanning up to 16 bytes (all 3 mode payloads
 * stored explicitly so transitions 0<->1, 0<->2, and 1<->2 are symmetric).
 */
typedef struct {
    uint8_t  space;      /* og_space_t */
    uint8_t  family_mask;/* bit0 = NTSC, bit1 = PAL (3 = both) */
    uint8_t  len;        /* 1..16 bytes */
    uint8_t  reserved;
    uint32_t addr;       /* offset/VA within space */
    uint8_t  val[OG_MODE_COUNT][16];
} og_site_t;

/* Snapshot of rear LCD + dsqmenu_c2_v1 state for clean rollback */
typedef struct {
    uint32_t fit;
    uint32_t b0;
    uint32_t b1;
    uint32_t rect_xy[3];
    uint32_t rect_wh[3];
} og_lcd_state_t;

/* Diagnostics populated on classify/apply failure */
typedef struct {
    og_status_t status;
    og_mode_t   detected_mode;
    uint32_t    fail_index;
    uint32_t    fail_addr;
    uint8_t     fail_space;
    uint32_t    sites_applied;
    uint32_t    sites_rolled_back;
} og_result_t;

/* Injected hardware abstraction (real camera uses /dev/mem + sen_dma + /proc/self/mem + Backup_write) */
typedef struct {
    void *user;
    int (*read_space)(void *user, og_space_t space, uint32_t addr, uint8_t *out, size_t len);
    int (*write_space)(void *user, og_space_t space, uint32_t addr, const uint8_t *data, size_t len);
    uint32_t (*get_sysmode)(void *user);
    void (*vdf_layout)(void *user);
    int (*nvram_read)(void *user, uint32_t bkid, uint8_t *out_val);
    int (*nvram_write)(void *user, uint32_t bkid, uint8_t val);
} og_hal_t;

/* Descriptor table supplied by the Level 37 mmap payload */
typedef struct {
    const og_site_t *sites;
    size_t           site_count;
    og_family_t      family;
} og_plan_t;

/* Validate a plan has no overlaps with permanent-superset sites or invalid lengths. */
og_status_t og_validate_plan(const og_plan_t *plan, og_result_t *res);

/* Classify current live camera state across all 4 memory spaces + LCD/dsqmenu. */
og_status_t og_classify(const og_hal_t *hal, const og_plan_t *plan, og_result_t *res);

/*
 * Atomically transition live camera memory to target_mode:
 *   1. Enforces Stills dial (sysmode == 2)
 *   2. Validates plan & classifies current live state (refuses foreign bytes)
 *   3. Short-circuits cleanly on idempotent target_mode == current_mode
 *   4. Applies all 4 spaces + safe dsqmenu/LCD reset + vdf_layout()
 *   5. Rolls back in reverse order on ANY mid-write failure
 *   6. Persists target_mode to BKID 0x02cf195c only after all writes succeed
 */
og_status_t og_apply_mode(const og_hal_t *hal, const og_plan_t *plan,
                          og_mode_t target_mode, int persist_nvram, og_result_t *res);

/*
 * Boot-time reconcile after RAM suite loads: reads persisted preference from
 * BKID 0x02cf195c (clamping invalid values >2 to Stock 16:9) and reconciles
 * all 4 spaces without re-writing NVRAM.
 */
og_status_t og_reconcile_from_nvram(const og_hal_t *hal, const og_plan_t *plan, og_result_t *res);

#ifdef __cplusplus
}
#endif

#endif /* OG_TOGGLE_REF_H */
