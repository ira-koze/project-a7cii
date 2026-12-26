/*
 * visual_judge_runner.c — Hardened Real AArch64 Visual Digital Twin Guest (Wave 19)
 * for Sony ILCE-7CM2 (Ver. 2.01)
 *
 * Compiled to static AArch64 ELF (aarch64-linux-musl) and executed inside WSL2 Ubuntu under
 * `unshare -Ur -m` + `chroot` + `qemu-aarch64-static`.
 *
 * Executes REAL compiled Wave 19 Level-16/37 .so payloads against real Ver. 2.01
 * appFw.so + libObj.so + libmpr.so + libsencore.so + stock CP RAM + calibrated UYVY scenes
 * + pixel-accurate Sony Native Movie (STBY/REC) & Stills HUD masks on REAL ping-pong
 * double-buffered OffBitmaps (both 640x480 LCD and 1024x768 EVF in RGBA4444 AND ABGR8888).
 *
 * Output: raw OffBitmap RGBA dumps + JSON manifest in `/out/` for the Python Outside Judge
 * and contact-sheet renderer.
 */
#define _GNU_SOURCE
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

/* ========================================================================
 * Global Library Bases & Ver. 2.01 Firmware Offsets
 * ======================================================================== */
static uint64_t g_appfw_base   = 0ULL;
static uint64_t g_libobj_base  = 0ULL;
static uint64_t g_libmpr_base  = 0ULL;
static uint64_t g_sencore_base = 0ULL;

#define APPFW_BASE      g_appfw_base
#define LIBOBJ_BASE     g_libobj_base
#define LIBMPR_BASE     g_libmpr_base
#define LIBSENCORE_BASE g_sencore_base

#define CP_LO             0x00108000ULL
#define CP_HI             0x02800000ULL
#define CP_SPAN           (CP_HI - CP_LO)

#define DMM_PHYS_ADDR     0x47e67b080ULL
#define DMM_HANDLE_MAGIC  0x00001920U
#define PRC_L0_PHYS_ADDR  0x450000000ULL
#define PRC_L1_PHYS_ADDR  0x450100000ULL
#define SFX_JPG_PHYS_BASE 0x460000000ULL

#define RESULT_PATH       "/tmp_wbshd/readcheck_result.txt"

/* appFw.so Ver. 2.01 offsets */
#define APPFW_DLSYM_GOT       0x5bc1c10ULL
#define APPFW_DRAW_FB_GOT     0x5bc2370ULL
#define APPFW_SYSMODE_VAR     0x7e5d428ULL
#define APPFW_REC_STATUS_VAR  0x7e54c38ULL
#define APPFW_DISP_OUT_VAR    0x7eaf260ULL
#define APPFW_APSC_VAR        0x7e6e9a8ULL
#define APPFW_FOCUS_MODE_VAR  0x7e706c0ULL
#define APPFW_MAG_STATE_VAR   0x7e65678ULL
#define APPFW_MAG_MODE_VAR    0x7e65740ULL
#define APPFW_SCRMGR_PTR      0x75b1bb0ULL
#define APPFW_RBTREE_OPT      0x7602f70ULL
#define APPFW_RBTREE_EVT      0x7603030ULL
#define APPFW_OPT_PAIRS_OFF   0x3dd2960ULL
#define APPFW_OPT_PAIRS_CNT   5424U
#define APPFW_EVT_PAIRS_OFF   0x3de02e8ULL
#define APPFW_EVT_PAIRS_CNT   576U
#define APPFW_MPR_REC_STILL   0x357c9f0ULL
#define APPFW_PID_414D        0x34cf548ULL
#define APPFW_PID_4175        0x34cf5c8ULL
#define APPFW_PID_4020        0x34cf348ULL
#define APPFW_PID_3019        0x34cf148ULL
#define APPFW_CETUS_TX        0x35358b8ULL
#define APPFW_XPAN_CAVE       0x1656060ULL
#define APPFW_SFX_CAVE        0x1656300ULL

/* Wave 19 Cinema Telemetry Pro + Ver. 2.01 DISP mode appFw.so model_data offsets */
#define APPFW_FOCAL_MM_VAR        0x7eaf728ULL /* u32 (0.1 mm units: e.g. 350 = 35.0 mm, 240 = 24.0 mm) */
#define APPFW_APERTURE_FNO_VAR    0x7e69db8ULL /* u16 (f-number * 100: e.g. 140 = f/1.40, 280 = f/2.80) */
#define APPFW_CINE_IRIS_VAR       0x7f03288ULL /* u32 (INFRA_NOTIFY_CURRENT_IRIS_INFO FNoNumer) */
#define APPFW_CINE_IRIS_DEN_VAR   0x7f032a0ULL /* u32 (INFRA_NOTIFY_CURRENT_IRIS_INFO FNoDenom) */
#define APPFW_FOCUS_DIST_MM_VAR   0x7e829d8ULL /* int32_t */
#define APPFW_IMAGER_TEMP_C_VAR   0x7e82e90ULL /* int32_t */
#define APPFW_BOARD_TEMP_C_VAR    0x7e82eb0ULL /* int32_t */
#define APPFW_TEMP_STATE_BOX_VAR  0x7e73728ULL /* u32 */
#define APPFW_TEMP_WARN_MAIN_VAR  0x7e5df90ULL /* u32 */
#define APPFW_BATT_VOLT_MV_VAR    0x7e6b790ULL /* u32 */
#define APPFW_DISP_STILL_MON_VAR  0x7e76d70ULL /* u32 (1=NO_INFO, 6=MON_OFF) */
#define APPFW_DISP_MOVIE_MON_VAR  0x7e76e50ULL /* u32 */
#define APPFW_DISP_STILL_EVF_VAR  0x7e7c508ULL /* u32 */
#define APPFW_DISP_MOVIE_EVF_VAR  0x7e7c528ULL /* u32 */

/* Patched Menu Leaf VAs (Ver. 2.01) */
#define LEAF_SCOPE_OSD        0x5a196d0ULL
#define LEAF_FG_GUIDE         0x5a59068ULL
#define LEAF_FG_MATTE         0x5a53430ULL
#define LEAF_FG_GRID          0x5a86b50ULL
#define LEAF_XPAN_STILLS      0x5a31d60ULL
#define LEAF_FOCUS_RACK       0x5a7f400ULL
#define LEAF_STILLS_FX        0x5a657a8ULL
#define LEAF_FILM_ROLLS       0x5a22440ULL

/* libObj.so Ver. 2.01 offsets */
#define LIBOBJ_INST_OFF       0x174f78ULL
#define LIBOBJ_MKTEXT_OFF     0x12459cULL
#define LIBOBJ_IMPL_OFF       0x2ec9b8ULL
#define LIBOBJ_FBRM_PTR_OFF   0x2ebde0ULL
#define LIBOBJ_OPS_PTR_OFF    0x2ec900ULL
#define LIBOBJ_GFXENG_PTR_OFF 0x2ec998ULL
#define LIBOBJ_GPERM_OFF      0x1074c8ULL
#define LIBOBJ_FULL_DIRTY_OFF 0x12e478ULL
#define LIBOBJ_PREP_SWAP_OFF  0x1133e4ULL
#define LIBOBJ_DRAIN_WGT_OFF  0x173d6cULL
#define LIBOBJ_IS_DIRTY_OFF   0x159c28ULL
#define LIBOBJ_PRESWAP_OFF    0x159d80ULL
#define LIBOBJ_BMP_MAGIC      0x00ABCDEFU

/* libmpr.so Ver. 2.01 offsets */
#define LIBMPR_DMM_DISP_OFF   0x2b1d78ULL

/* libsencore.so Ver. 2.01 offsets */
#define LIBSC_HELPER_A840     0x0a840ULL
#define LIBSC_ALLOC_OFF       0x0eda0ULL
#define LIBSC_FREE_OFF        0x0efa4ULL
#define LIBSC_CCACHE_OFF      0x13b9cULL
#define LIBSC_XFER_OFF        0x13d90ULL

/* CP RAM offsets for PRC / VPH / OG / DSQ */
#define CP_OG_REG             0x00115780ULL
#define CP_DSQ_REG            0x001157c0ULL
#define CP_VPH_CH0            0x02269860ULL
#define CP_PRC_ADAM           0x01211c90ULL
#define CP_PRC_CNT            0x01a69c10ULL
#define CP_PRC_MODE           0x01a6aeacULL
#define CP_ADAM_GATE          0x01761a34ULL

static uint64_t page_dn(uint64_t v) { return v & ~0xfffULL; }
static uint64_t page_up(uint64_t v) { return (v + 0xfffULL) & ~0xfffULL; }

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static void msleep(uint32_t ms) {
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000U);
    ts.tv_nsec = (long)((ms % 1000U) * 1000000U);
    nanosleep(&ts, NULL);
}

/* ========================================================================
 * Simulated Hardware State: CP RAM, /dev/mem, Double-Buffered OffBitmap,
 * GraphicsEngine, ScreenManager, Sony HUD Mask, Lens Servo, JPEG DMM
 * ======================================================================== */
static uint8_t *g_cp_ram = NULL;
static int g_devmem_fd = -1;
static uint32_t g_mktext_seq = 0x100U;

static uint64_t g_fake_libobj_impl[16];
static uint64_t g_fake_libobj_table[16];
static uint64_t g_fake_libobj_ops[64];

/* Fake GraphicsEngine (0x400 B) and ScreenManager (0x400 B) */
static uint8_t g_fake_gfxeng[0x400] __attribute__((aligned(64)));
static uint8_t g_fake_scrmgr[0x400] __attribute__((aligned(64)));

/* Real Ping-Pong Double-Buffered OffBitmap (2 buffers, max 1024x768x4 = 3 MiB each) */
#define MAX_FB_W 1024U
#define MAX_FB_H 768U
static uint8_t g_fb_mem[2][MAX_FB_W * MAX_FB_H * 4U] __attribute__((aligned(64)));
static uint8_t g_hud_template[MAX_FB_W * MAX_FB_H * 4U] __attribute__((aligned(64)));

static uint8_t g_bmp_desc[2][0x40] __attribute__((aligned(16)));
static uint64_t g_bmp_obj[2][8]    __attribute__((aligned(16)));
static uint64_t g_fb_slot[2][4]    __attribute__((aligned(16)));
static uint64_t g_fb_fimpl[20]     __attribute__((aligned(16)));
static uint64_t g_fb_fbrm[4]       __attribute__((aligned(16)));

static uint32_t g_cur_fb   = 0U;
static uint32_t g_last_swapped_fb = 0U;
static uint32_t g_fb_w     = 640U;
static uint32_t g_fb_h     = 480U;
static uint32_t g_fb_fmt   = 1U; /* 1=RGBA4444, 2=ABGR8888 */
static uint32_t g_hud_enabled = 1U;
static uint32_t g_force_frame_dirty = 1U;
static uint32_t g_preswap_count = 0U;

/* Simulated E-mount lens for Focus Rack A-B */
static volatile uint32_t g_sim_lens_id  = 0x0134U; /* FE 35mm F1.4 GM */
static volatile uint32_t g_sim_lens_pos = 1200U;
static volatile uint32_t g_sim_lens_hold_mid = 0U;
static volatile uint32_t g_sim_lens_hold_target = 3000U;
static volatile uint32_t g_sim_mag_mode = 0U;

/* Simulated DMM JPEG units for Stills Film FX */
static uint32_t g_sfx_jpg_len[4] = { 0U, 0U, 0U, 0U };

static void set_fb_config(uint32_t w, uint32_t h, uint32_t fmt) {
    g_fb_w   = w;
    g_fb_h   = h;
    g_fb_fmt = fmt;
    for (int i = 0; i < 2; i++) {
        memset(g_bmp_desc[i], 0, sizeof(g_bmp_desc[i]));
        *(uint32_t *)(g_bmp_desc[i] + 0x00) = LIBOBJ_BMP_MAGIC;
        *(uint16_t *)(g_bmp_desc[i] + 0x08) = (uint16_t)w;
        *(uint16_t *)(g_bmp_desc[i] + 0x0a) = (uint16_t)h;
        *(uint16_t *)(g_bmp_desc[i] + 0x18) = (uint16_t)w;
        *(uint32_t *)(g_bmp_desc[i] + 0x1c) = fmt;
        g_bmp_obj[i][1] = (uint64_t)(uintptr_t)g_bmp_desc[i];
        g_bmp_obj[i][2] = (uint64_t)(uintptr_t)g_fb_mem[i];
        g_fb_slot[i][0] = (uint64_t)(uintptr_t)g_bmp_obj[i];
        memset(g_fb_mem[i], 0, w * h * (fmt == 1U ? 2U : 4U));
    }
    g_cur_fb = 0U;
    g_fb_fimpl[0x70 / 8] = (uint64_t)(uintptr_t)g_fb_slot[g_cur_fb];
    g_fb_fbrm[0x08 / 8]  = (uint64_t)(uintptr_t)g_fb_fimpl;

    /* Sync GraphicsEngine double-buffer metadata */
    g_fake_gfxeng[0xf9] = 2U;        /* nslots = 2 */
    g_fake_gfxeng[0xfa] = (uint8_t)g_cur_fb;
    g_fake_gfxeng[0x310] = 1U;
    g_fake_gfxeng[0x32a] = 0U;
    *(uint64_t *)(g_fake_gfxeng + 0xe8) = 0x10000ULL;
    for (uint32_t i = 0; i < 2U; i++) {
        g_fake_gfxeng[0xfc + i * 0x44U + 0] = 1U; /* count */
        g_fake_gfxeng[0xfc + i * 0x44U + 2] = 1U; /* is_full */
    }
}

static void set_screen_state(uint32_t sysmode, uint32_t sid, uint32_t rec_status,
                             uint32_t disp_out, int menu_open) {
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR)    = sysmode;
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_REC_STATUS_VAR) = rec_status;
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_DISP_OUT_VAR)   = disp_out;
    memset(g_fake_scrmgr, 0, sizeof(g_fake_scrmgr));
    uint64_t *view9 = (uint64_t *)(g_fake_scrmgr + 0x2e8);
    uint64_t *ctrl3 = (uint64_t *)(g_fake_scrmgr + 0x330);
    uint32_t *sid3  = (uint32_t *)(g_fake_scrmgr + 0x348);
    ctrl3[0] = 0x10000ULL;
    sid3[0]  = sid;
    if (menu_open) {
        view9[1] = 0x10000ULL;
        sid3[0]  = 0x2e1U;
    }
}

static void set_cinema_telemetry(uint32_t focal_x10, uint16_t aperture_x100, uint32_t apsc_mode,
                                 int32_t focus_dist_mm, int32_t imager_temp_c, int32_t board_temp_c,
                                 uint32_t temp_warn, uint32_t batt_mv) {
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_FOCAL_MM_VAR)       = focal_x10;
    *(uint16_t *)(uintptr_t)(APPFW_BASE + APPFW_APERTURE_FNO_VAR)   = aperture_x100;
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_CINE_IRIS_VAR)      = 0U;
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_CINE_IRIS_DEN_VAR)  = 0U;
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_APSC_VAR)           = apsc_mode;
    *(int32_t  *)(uintptr_t)(APPFW_BASE + APPFW_FOCUS_DIST_MM_VAR)  = focus_dist_mm;
    *(int32_t  *)(uintptr_t)(APPFW_BASE + APPFW_IMAGER_TEMP_C_VAR)  = imager_temp_c;
    *(int32_t  *)(uintptr_t)(APPFW_BASE + APPFW_BOARD_TEMP_C_VAR)   = board_temp_c;
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_TEMP_STATE_BOX_VAR) = temp_warn;
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_TEMP_WARN_MAIN_VAR) = 0U;
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_BATT_VOLT_MV_VAR)   = batt_mv;
}

static void set_prm_disp_modes(uint32_t still_mon, uint32_t movie_mon,
                               uint32_t still_evf, uint32_t movie_evf) {
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_DISP_STILL_MON_VAR) = still_mon;
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_DISP_MOVIE_MON_VAR) = movie_mon;
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_DISP_STILL_EVF_VAR) = still_evf;
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_DISP_MOVIE_EVF_VAR) = movie_evf;
}

/* ========================================================================
 * Pixel-Accurate Sony Ver. 2.01 Movie (STBY/REC) & Stills Native HUD Painter
 * ======================================================================== */
static const uint8_t HUD_FONT_5X7[44][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* 0:' ' */
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 1:'0' */
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* 2:'1' */
    {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}, /* 3:'2' */
    {0x0E,0x11,0x01,0x06,0x01,0x11,0x0E}, /* 4:'3' */
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, /* 5:'4' */
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, /* 6:'5' */
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, /* 7:'6' */
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, /* 8:'7' */
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, /* 9:'8' */
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, /* 10:'9' */
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, /* 11:'A' */
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, /* 12:'B' */
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* 13:'C' */
    {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E}, /* 14:'D' */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, /* 15:'E' */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, /* 16:'F' */
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, /* 17:'G' */
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, /* 18:'H' */
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, /* 19:'I' */
    {0x07,0x02,0x02,0x02,0x12,0x12,0x0C}, /* 20:'J' */
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, /* 21:'K' */
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, /* 22:'L' */
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* 23:'M' */
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, /* 24:'N' */
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, /* 25:'O' */
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* 26:'P' */
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, /* 27:'Q' */
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, /* 28:'R' */
    {0x0E,0x11,0x10,0x0E,0x01,0x11,0x0E}, /* 29:'S' */
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, /* 30:'T' */
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, /* 31:'U' */
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, /* 32:'V' */
    {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, /* 33:'W' */
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, /* 34:'X' */
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, /* 35:'Y' */
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, /* 36:'Z' */
    {0x00,0x00,0x00,0x00,0x00,0x06,0x06}, /* 37:'.' */
    {0x00,0x06,0x06,0x00,0x06,0x06,0x00}, /* 38:':' */
    {0x01,0x02,0x02,0x04,0x08,0x08,0x10}, /* 39:'/' */
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, /* 40:'-' */
    {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}, /* 41:'+' */
    {0x19,0x1A,0x02,0x04,0x08,0x0B,0x13}, /* 42:'%' */
    {0x00,0x0E,0x1F,0x1F,0x1F,0x0E,0x00}, /* 43:'*' (dot) */
};

static uint32_t hud_glyph_idx(char c) {
    if (c >= '0' && c <= '9') return 1U + (uint32_t)(c - '0');
    if (c >= 'A' && c <= 'Z') return 11U + (uint32_t)(c - 'A');
    if (c >= 'a' && c <= 'z') return 11U + (uint32_t)(c - 'a');
    if (c == '.') return 37U;
    if (c == ':') return 38U;
    if (c == '/') return 39U;
    if (c == '-') return 40U;
    if (c == '+') return 41U;
    if (c == '%') return 42U;
    if (c == '*') return 43U;
    return 0U;
}

static void hud_put_px(void *dst, uint32_t w, uint32_t h, uint32_t fmt,
                       uint32_t x, uint32_t y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (x >= w || y >= h) return;
    if (fmt == 1U) {
        uint16_t p = (uint16_t)((((uint32_t)r >> 4) << 12) |
                                (((uint32_t)g >> 4) << 8)  |
                                (((uint32_t)b >> 4) << 4)  |
                                ((uint32_t)a >> 4));
        ((uint16_t *)dst)[y * w + x] = p;
    } else {
        ((uint32_t *)dst)[y * w + x] = ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)g << 8) | (uint32_t)r;
    }
}

static void hud_fill_rect(void *dst, uint32_t w, uint32_t h, uint32_t fmt,
                          uint32_t x0, uint32_t y0, uint32_t rw, uint32_t rh,
                          uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    for (uint32_t dy = 0; dy < rh; dy++)
        for (uint32_t dx = 0; dx < rw; dx++)
            hud_put_px(dst, w, h, fmt, x0 + dx, y0 + dy, r, g, b, a);
}

static void hud_draw_str(void *dst, uint32_t w, uint32_t h, uint32_t fmt,
                         uint32_t x0, uint32_t y0, uint32_t sc,
                         const char *txt, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    for (uint32_t i = 0; txt[i]; i++) {
        const uint8_t *gl = HUD_FONT_5X7[hud_glyph_idx(txt[i])];
        uint32_t cx = x0 + i * 6U * sc;
        for (uint32_t gy = 0; gy < 7U; gy++) {
            for (uint32_t gx = 0; gx < 5U; gx++) {
                if (gl[gy] & (0x10U >> gx)) {
                    for (uint32_t sy = 0; sy < sc; sy++)
                        for (uint32_t sx = 0; sx < sc; sx++) {
                            hud_put_px(dst, w, h, fmt, cx + gx * sc + sx + sc, y0 + gy * sc + sy + sc, 0, 0, 0, 0xCC);
                            hud_put_px(dst, w, h, fmt, cx + gx * sc + sx, y0 + gy * sc + sy, r, g, b, a);
                        }
                }
            }
        }
    }
}

/* Paint Ver. 2.01 Sony Native Movie/Stills HUD mask onto buffer (scaled 640x480 -> 1024x768) */
static void paint_sony_native_hud(void *dst, uint32_t w, uint32_t h, uint32_t fmt,
                                  uint32_t sm, uint32_t sid, uint32_t rec) {
    size_t bpp = (fmt == 1U) ? 2U : 4U;
    memset(dst, 0, (size_t)w * (size_t)h * bpp);
    if (!g_hud_enabled) return;

    /* Scale helper from 640x480 canonical coordinates */
    #define SX(v) (((v) * w) / 640U)
    #define SY(v) (((v) * h) / 480U)
    uint32_t sc = (w >= 960U) ? 2U : 1U;
    uint32_t prm_disp = 0U;
    if (APPFW_BASE != 0ULL) {
        if (sm == 3U) {
            prm_disp = (w >= 960U)
                ? *(const volatile uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_DISP_MOVIE_EVF_VAR)
                : *(const volatile uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_DISP_MOVIE_MON_VAR);
        } else {
            prm_disp = (w >= 960U)
                ? *(const volatile uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_DISP_STILL_EVF_VAR)
                : *(const volatile uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_DISP_STILL_MON_VAR);
        }
    }
    int clean_disp = (sid == 2U || sid == 4U || sid == 9U || sid == 10U || sid == 11U ||
                      prm_disp == 1U || prm_disp == 6U);

    if (!clean_disp) {
        if (sm == 3U) {
            /* Movie Mode Top-Left: Mode icon + XAVC HS 4K 24p */
            hud_fill_rect(dst, w, h, fmt, SX(10), SY(8), SX(34), SY(26), 0x18, 0x1A, 0x20, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(16), SY(14), sc, "M", 0xFF, 0xA8, 0x20, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(52), SY(10), sc, "XAVC HS 4K", 0xFF, 0xFF, 0xFF, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(52), SY(24), sc, "24P 100M 422", 0xDD, 0xDD, 0xDD, 0xFF);

            /* Movie Mode Top-Center: Protected STBY / REC 0:00 Bar (y=4..44 on 640x480!) */
            hud_fill_rect(dst, w, h, fmt, SX(246), SY(6), SX(148), SY(34), 0x10, 0x12, 0x16, 0xEE);
            if (rec == 2U) {
                hud_draw_str(dst, w, h, fmt, SX(254), SY(16), sc, "*", 0xFF, 0x20, 0x20, 0xFF);
                hud_draw_str(dst, w, h, fmt, SX(266), SY(16), sc, "REC 0:01:24", 0xFF, 0xFF, 0xFF, 0xFF);
            } else {
                hud_draw_str(dst, w, h, fmt, SX(260), SY(16), sc, "STBY 0:00:00", 0xEE, 0xEE, 0xEE, 0xFF);
            }

            /* Top-Right: Card + Battery */
            hud_draw_str(dst, w, h, fmt, SX(506), SY(10), sc, "SD 2H14M", 0xFF, 0xFF, 0xFF, 0xFF);
            hud_fill_rect(dst, w, h, fmt, SX(580), SY(24), SX(46), SY(14), 0x22, 0x24, 0x2A, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(584), SY(27), sc, "88%", 0x60, 0xF0, 0x80, 0xFF);

            /* Bottom-Left Audio Meter (y=404..426) */
            hud_fill_rect(dst, w, h, fmt, SX(10), SY(406), SX(92), SY(20), 0x12, 0x14, 0x18, 0xDD);
            hud_fill_rect(dst, w, h, fmt, SX(14), SY(410), SX(54), SY(4),  0x40, 0xE0, 0x60, 0xFF);
            hud_fill_rect(dst, w, h, fmt, SX(14), SY(418), SX(46), SY(4),  0x40, 0xE0, 0x60, 0xFF);
        } else {
            /* Stills Mode Top-Left & Top-Right */
            hud_fill_rect(dst, w, h, fmt, SX(10), SY(8), SX(34), SY(26), 0x18, 0x1A, 0x20, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(18), SY(14), sc, "M", 0xFF, 0xFF, 0xFF, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(52), SY(10), sc, "RAW+J 33M", 0xFF, 0xFF, 0xFF, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(52), SY(24), sc, "AF-S  WIDE", 0xDD, 0xDD, 0xDD, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(520), SY(10), sc, "1482", 0xFF, 0xFF, 0xFF, 0xFF);
            hud_fill_rect(dst, w, h, fmt, SX(580), SY(24), SX(46), SY(14), 0x22, 0x24, 0x2A, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(584), SY(27), sc, "88%", 0x60, 0xF0, 0x80, 0xFF);
        }
    }

    /* Bottom Exposure Bar (always present on All-Info, subtle bottom bar on No Disp. Info) */
    if (!clean_disp) {
        hud_fill_rect(dst, w, h, fmt, SX(0), SY(438), w, SY(42), 0x0A, 0x0C, 0x10, 0xBB);
        if (sm == 3U) {
            hud_draw_str(dst, w, h, fmt, SX(20),  SY(452), sc, "1/50",    0xFF, 0xFF, 0xFF, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(110), SY(452), sc, "F1.4",    0xFF, 0xFF, 0xFF, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(200), SY(452), sc, "+0.0",    0xFF, 0xFF, 0xFF, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(296), SY(452), sc, "ISO 800", 0xFF, 0xFF, 0xFF, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(430), SY(452), sc, "5600K",   0xFF, 0xFF, 0xFF, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(530), SY(452), sc, "SLOG3",   0xFF, 0xCC, 0x40, 0xFF);
        } else {
            hud_draw_str(dst, w, h, fmt, SX(20),  SY(452), sc, "1/250",   0xFF, 0xFF, 0xFF, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(116), SY(452), sc, "F2.0",    0xFF, 0xFF, 0xFF, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(206), SY(452), sc, "+0.3",    0xFF, 0xFF, 0xFF, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(300), SY(452), sc, "ISO 100", 0xFF, 0xFF, 0xFF, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(440), SY(452), sc, "AWB",     0xFF, 0xFF, 0xFF, 0xFF);
            hud_draw_str(dst, w, h, fmt, SX(530), SY(452), sc, "CL ST",   0xFF, 0xFF, 0xFF, 0xFF);
        }
    } else {
        /* Sony DISP = No Disp. Info shows ONLY compact exposure digits along bottom */
        hud_draw_str(dst, w, h, fmt, SX(40),  SY(456), sc, "1/50   F1.4   ISO 800", 0xFF, 0xFF, 0xFF, 0xFF);
    }
    #undef SX
    #undef SY
}

/* ========================================================================
 * Red-Black Tree Builder (exact libstdc++ std::_Rb_tree AArch64 ABI)
 * ======================================================================== */
struct rb_node {
    uint32_t color, pad;
    uint64_t parent, left, right;
    int32_t  key, val;
};
struct rb_container {
    uint64_t key_comp;
    struct { uint32_t color, pad; uint64_t parent, left, right; } hdr;
    uint64_t count;
};
struct kv_pair { int32_t key, val; uint32_t seq; };

static struct rb_node g_opt_nodes[APPFW_OPT_PAIRS_CNT];
static struct rb_node g_evt_nodes[APPFW_EVT_PAIRS_CNT];

static int cmp_kv_pair(const void *a, const void *b) {
    const struct kv_pair *pa = (const struct kv_pair *)a;
    const struct kv_pair *pb = (const struct kv_pair *)b;
    if (pa->key != pb->key) return (pa->key < pb->key) ? -1 : 1;
    return (pa->seq < pb->seq) ? -1 : (pa->seq > pb->seq ? 1 : 0);
}

static uint64_t build_rb_sub(const struct kv_pair *arr, int lo, int hi, int depth, int max_bd,
                             struct rb_node *pool, uint32_t *idxp, uint64_t parent_va, int multi) {
    if (lo > hi) return 0ULL;
    int mid = lo + (hi - lo) / 2;
    if (multi) while (mid > lo && arr[mid - 1].key == arr[mid].key) mid--;
    struct rb_node *n = &pool[(*idxp)++];
    uint64_t self = (uint64_t)(uintptr_t)n;
    n->color = (depth >= max_bd) ? 0U : 1U;
    n->pad = 0U; n->parent = parent_va;
    n->key = arr[mid].key; n->val = arr[mid].val;
    n->left  = build_rb_sub(arr, lo, mid - 1, depth + 1, max_bd, pool, idxp, self, multi);
    n->right = build_rb_sub(arr, mid + 1, hi, depth + 1, max_bd, pool, idxp, self, multi);
    return self;
}

static void init_appfw_rbtree(uint64_t cva, uint64_t pva, uint32_t count,
                              struct rb_node *pool, int unique_keys) {
    struct kv_pair *tmp = (struct kv_pair *)malloc(sizeof(struct kv_pair) * count);
    const int32_t *raw = (const int32_t *)(uintptr_t)pva;
    for (uint32_t i = 0; i < count; i++) {
        tmp[i].key = raw[2U * i]; tmp[i].val = raw[2U * i + 1U]; tmp[i].seq = i;
    }
    qsort(tmp, count, sizeof(struct kv_pair), cmp_kv_pair);
    uint32_t fc = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (unique_keys && fc > 0 && tmp[fc - 1U].key == tmp[i].key) continue;
        tmp[fc++] = tmp[i];
    }
    int mb = 0; for (uint32_t n = fc; n > 1U; n >>= 1U) mb++;
    struct rb_container *c = (struct rb_container *)(uintptr_t)cva;
    memset(c, 0, sizeof(*c));
    memset(pool, 0, sizeof(struct rb_node) * count);
    uint64_t hva = (uint64_t)(uintptr_t)&c->hdr;
    uint32_t idx = 0;
    uint64_t root = build_rb_sub(tmp, 0, (int)fc - 1, 0, mb, pool, &idx, hva, !unique_keys);
    uint64_t lm = root; while (lm && ((struct rb_node *)(uintptr_t)lm)->left)  lm = ((struct rb_node *)(uintptr_t)lm)->left;
    uint64_t rm = root; while (rm && ((struct rb_node *)(uintptr_t)rm)->right) rm = ((struct rb_node *)(uintptr_t)rm)->right;
    c->hdr.color = 0U; c->hdr.parent = root;
    c->hdr.left = lm ? lm : hva; c->hdr.right = rm ? rm : hva;
    c->count = fc;
    free(tmp);
}

/* ========================================================================
 * Guest HAL Functions (DMM, CP DMA, libObj, Focus IPC, libmpr, pthreads)
 * ======================================================================== */
static pthread_mutex_t g_dma_mtx = PTHREAD_MUTEX_INITIALIZER;

uint64_t guest_dmm_alloc(uint32_t size, uint32_t *handle_out) {
    (void)size;
    if (handle_out) *handle_out = DMM_HANDLE_MAGIC;
    return DMM_PHYS_ADDR;
}
uint64_t guest_dmm_free(uint32_t handle) { (void)handle; return 0ULL; }
int guest_sen_ccache(int dir, uint64_t addr, uint32_t size) {
    (void)dir;
    return (addr >= CP_LO && addr + size <= CP_HI) ? 0 : -1;
}
uint32_t guest_sen_dma_transfer(uint32_t dir, uint64_t src, uint64_t dst, uint32_t size) {
    if (size == 0 || (size & 63U) != 0 || size > 4096U) return 1U;
    pthread_mutex_lock(&g_dma_mtx);
    uint32_t rc = 6U;
    if (dir == 0U) {
        if ((src & 63ULL) == 0 && src >= CP_LO && src + size <= CP_HI) {
            rc = (pwrite(g_devmem_fd, g_cp_ram + (src - CP_LO), size, (off_t)dst) == (ssize_t)size) ? 0U : 3U;
        } else rc = 2U;
    } else if (dir == 1U) {
        if ((dst & 63ULL) == 0 && dst >= CP_LO && dst + size <= CP_HI) {
            uint8_t tmp[4096];
            if (pread(g_devmem_fd, tmp, size, (off_t)src) == (ssize_t)size) {
                memcpy(g_cp_ram + (dst - CP_LO), tmp, size);
                rc = 0U;
            } else rc = 5U;
        } else rc = 4U;
    }
    pthread_mutex_unlock(&g_dma_mtx);
    return rc;
}

int guest_hal_mktext(void *table, const char *text, uint64_t *rec_ptr) {
    if (table != (void *)g_fake_libobj_table) {
        fprintf(stderr,
                "FATAL: guest_hal_mktext (0x12459C) rejected invalid table pointer %p "
                "(expected %p = *(LIBOBJ_IMPL + 0x20); ResourceManagerImpl*=%p)!\n",
                table, (void *)g_fake_libobj_table, (void *)g_fake_libobj_impl);
        fflush(stderr);
        exit(3);
    }
    uintptr_t text_addr = (uintptr_t)text;
    if (text_addr < 0x10000ULL) {
        fprintf(stderr,
                "FATAL: guest_hal_mktext (0x12459C) rejected unrelocated/low text pointer 0x%lx (< 0x10000)!\n",
                (unsigned long)text_addr);
        fflush(stderr);
        exit(3);
    }
    uint32_t id = 0x01000000U | (++g_mktext_seq & 0x00ffffffU);
    if (rec_ptr) { rec_ptr[0] = (uint64_t)text_addr; rec_ptr[1] = id; }
    return (int)id;
}

/* libObj GraphicsEngine / DirtyRegion / Widget / PrepareSwap HAL */
void guest_libobj_full_dirty(void *dirty_region) {
    (void)dirty_region;
    uint32_t ci = g_fake_gfxeng[0xfa] & 1U;
    g_fake_gfxeng[0xfc + ci * 0x44U + 0] = 1U;
    g_fake_gfxeng[0xfc + ci * 0x44U + 2] = 1U; /* is_full = 1 */
}

uint32_t guest_libobj_163578(void) {
    uint32_t (*fn)(void) = (uint32_t (*)(void))(uintptr_t)g_fake_libobj_ops[0x20 / 8];
    uint32_t d = fn ? fn() : 0U;
    return (d != 0U || g_force_frame_dirty != 0U) ? 1U : 0U;
}

uint32_t guest_libobj_has_dirty(void *dirty_region) {
    (void)dirty_region;
    return 1U;
}

void guest_libobj_get_union_rect(void *dirty_region, uint16_t *rect4) {
    (void)dirty_region;
    rect4[0] = 0U; rect4[1] = 0U;
    rect4[2] = (uint16_t)g_fb_w;
    rect4[3] = (uint16_t)g_fb_h;
}

void guest_libobj_draw_widgets(void *gfxeng, const uint16_t *rect4) {
    (void)gfxeng; (void)rect4;
    uint32_t sm  = *(const volatile uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_SYSMODE_VAR);
    uint32_t rec = *(const volatile uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_REC_STATUS_VAR);
    uint32_t sid = *(const volatile uint32_t *)(g_fake_scrmgr + 0x348);
    paint_sony_native_hud(g_fb_mem[g_cur_fb], g_fb_w, g_fb_h, g_fb_fmt, sm, sid, rec);
    memcpy(g_hud_template, g_fb_mem[g_cur_fb], (size_t)g_fb_w * (size_t)g_fb_h * (g_fb_fmt == 1U ? 2U : 4U));
}

void guest_libobj_prep_swap(void *x20) {
    (void)x20;
    void (*fn)(void) = (void (*)(void))(uintptr_t)g_fake_libobj_ops[0xc8 / 8];
    if (fn) fn();
    g_last_swapped_fb = g_cur_fb;
    g_cur_fb ^= 1U;
    g_fb_fimpl[0x70 / 8] = (uint64_t)(uintptr_t)g_fb_slot[g_cur_fb];
    g_fake_gfxeng[0xfa]  = (uint8_t)g_cur_fb;
    g_preswap_count++;
}

uint32_t guest_stock_draw_fb(void *gfxeng) {
    uint32_t dirty = guest_libobj_163578();
    if (dirty || g_fake_gfxeng[0x32a]) {
        guest_libobj_full_dirty(g_fake_gfxeng + 0xf0);
        uint16_t rect[4] = { 0, 0, (uint16_t)g_fb_w, (uint16_t)g_fb_h };
        guest_libobj_draw_widgets(gfxeng, rect);
        guest_libobj_prep_swap(g_fake_gfxeng + 0xb0);
        g_fake_gfxeng[0x32a] = 0U;
        return 1U;
    }
    return 0U;
}

/* Focus Rack Cetus IPC stubs */
struct sim_414d_out { uint32_t err, zoom_pos, internal_focus_pos, lens_id; };
struct sim_4175_in  { uint32_t seq, p04, cmd, fspd, zspd, tgt_f, zp2, tgt_z; };
struct sim_4020_in  { uint32_t seq, dir, step; };
struct sim_3019_in  { uint32_t seq, mode, px, py, sub; uint8_t flg, pad[3]; };

void guest_pid_414d(const uint32_t *seq_in, struct sim_414d_out *out) {
    (void)seq_in;
    out->err = 0U;
    out->zoom_pos = 35U;
    out->internal_focus_pos = g_sim_lens_pos;
    out->lens_id = g_sim_lens_id;
}

void guest_pid_4175(const struct sim_4175_in *in, uint32_t *out_err) {
    if (in && in->cmd == 0U) {
        if (g_sim_lens_hold_mid) g_sim_lens_pos = g_sim_lens_hold_target;
        else g_sim_lens_pos = in->tgt_f;
    }
    if (out_err) *out_err = 0U;
}

void guest_pid_4020(const struct sim_4020_in *in, uint32_t *out_err) {
    if (in && in->step > 0U) {
        uint32_t delta = in->step * 8U;
        if (in->dir == 0U) {
            uint32_t np = g_sim_lens_pos + delta;
            if (g_sim_lens_hold_mid && np > g_sim_lens_hold_target) np = g_sim_lens_hold_target;
            g_sim_lens_pos = np;
        } else {
            uint32_t np = (g_sim_lens_pos > delta) ? (g_sim_lens_pos - delta) : 0U;
            if (g_sim_lens_hold_mid && np < g_sim_lens_hold_target) np = g_sim_lens_hold_target;
            g_sim_lens_pos = np;
        }
    }
    if (out_err) *out_err = 0U;
}

void guest_pid_3019(const struct sim_3019_in *in, uint32_t *out_err) {
    if (in) g_sim_mag_mode = in->mode;
    if (out_err) *out_err = 0U;
}

/* libmpr DMM Unit lookup for real stills_fx_c2_v1 JPEG arming & GHST generation */
void *guest_mpr_get_unit(uint32_t handle, uint8_t *unit_buf) {
    if (handle < 1U || handle > 3U || g_sfx_jpg_len[handle] == 0U) return NULL;
    uint64_t phys = SFX_JPG_PHYS_BASE + (uint64_t)(handle - 1U) * 0x100000ULL;
    memset(unit_buf, 0, 0xA8);
    *(uint64_t *)(unit_buf + 0x18) = phys;
    *(uint32_t *)(unit_buf + 0x20) = 0x100000U;
    *(uint64_t *)(unit_buf + 0x98) = 0ULL; /* force Tier 2 /dev/mem mmap */
    return unit_buf;
}

static void *guest_mock_dlsym(void *handle, const char *name) {
    (void)handle;
    if (!name) return NULL;
    if (strcmp(name, "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv") == 0)
        return (void *)(uintptr_t)(LIBOBJ_BASE + LIBOBJ_INST_OFF);
    if (strcmp(name, "_Z9dmm_allocjPj") == 0)
        return (void *)(uintptr_t)(LIBSENCORE_BASE + LIBSC_ALLOC_OFF);
    if (strcmp(name, "_Z8dmm_freej") == 0)
        return (void *)(uintptr_t)(LIBSENCORE_BASE + LIBSC_FREE_OFF);
    if (strcmp(name, "sen_dma_transfer") == 0)
        return (void *)(uintptr_t)(LIBSENCORE_BASE + LIBSC_XFER_OFF);
    if (strcmp(name, "_Z20sen_control_cache_cpimj") == 0)
        return (void *)(uintptr_t)(LIBSENCORE_BASE + LIBSC_CCACHE_OFF);
    /* Real musl pthreads for scope_worker_main, focus_worker_main, sfx_worker_entry */
    if (strcmp(name, "pthread_create") == 0)              return (void *)&pthread_create;
    if (strcmp(name, "pthread_join") == 0)                return (void *)&pthread_join;
    if (strcmp(name, "pthread_detach") == 0)              return (void *)&pthread_detach;
    if (strcmp(name, "pthread_attr_init") == 0)           return (void *)&pthread_attr_init;
    if (strcmp(name, "pthread_attr_destroy") == 0)        return (void *)&pthread_attr_destroy;
    if (strcmp(name, "pthread_attr_setdetachstate") == 0) return (void *)&pthread_attr_setdetachstate;
    if (strcmp(name, "pthread_attr_setinheritsched") == 0)return (void *)&pthread_attr_setinheritsched;
    if (strcmp(name, "pthread_attr_setschedpolicy") == 0) return (void *)&pthread_attr_setschedpolicy;
    if (strcmp(name, "pthread_attr_setschedparam") == 0)  return (void *)&pthread_attr_setschedparam;
    if (strcmp(name, "pthread_attr_setstacksize") == 0)   return (void *)&pthread_attr_setstacksize;
    return NULL;
}

/* ========================================================================
 * Post-Prologue Assembly Trampolines (Preserving ALL Prologue Guards!)
 * ======================================================================== */
extern void stub_libobj_mktext(void);
extern void stub_sc_alloc(void);
extern void stub_sc_free(void);
extern void stub_sc_ccache(void);
extern void stub_sc_xfer(void);
extern void stub_libobj_full_dirty(void);
extern void stub_libobj_prep_swap(void);
extern void stub_pid_414d(void);
extern void stub_pid_4175(void);
extern void stub_pid_4020(void);
extern void stub_pid_3019(void);
extern void stub_mpr_dmm_disp(void);
extern void stub_libobj_draw_fb(void);

__asm__(
    ".text\n"
    ".global stub_libobj_mktext\n"
    "stub_libobj_mktext:\n"
    "  mov x0, x20\n  mov x1, x21\n  mov x2, x22\n"
    "  bl guest_hal_mktext\n"
    "  ldp x19, x20, [sp, #0x10]\n  ldp x21, x22, [sp, #0x20]\n  ldp x29, x30, [sp], #0x50\n  ret\n"

    ".global stub_sc_alloc\n"
    "stub_sc_alloc:\n"
    "  mov w0, w19\n  mov x1, x22\n"
    "  bl guest_dmm_alloc\n"
    "  ldp x19, x20, [sp, #0x10]\n  ldp x21, x22, [sp, #0x20]\n  ldp x29, x30, [sp], #0x80\n  ret\n"

    ".global stub_sc_free\n"
    "stub_sc_free:\n"
    "  mov w0, w19\n"
    "  bl guest_dmm_free\n"
    "  ldr x19, [sp, #0x10]\n  ldp x29, x30, [sp], #0x40\n  ret\n"

    ".global stub_sc_ccache\n"
    "stub_sc_ccache:\n"
    "  mov w0, w22\n  mov x1, x21\n"
    "  bl guest_sen_ccache\n"
    "  ldp x21, x22, [sp, #0x20]\n  ldp x29, x30, [sp], #0x40\n  ret\n"

    ".global stub_sc_xfer\n"
    "stub_sc_xfer:\n"
    "  mov x1, x25\n"
    "  bl guest_sen_dma_transfer\n"
    "  ldp x19, x20, [sp, #0x10]\n  ldp x21, x22, [sp, #0x20]\n  ldr x25, [sp, #0x40]\n  ldp x29, x30, [sp], #0xa0\n  ret\n"

    ".global stub_libobj_full_dirty\n"
    "stub_libobj_full_dirty:\n"
    "  mov x0, x19\n"
    "  bl guest_libobj_full_dirty\n"
    "  ldp x19, x20, [sp, #0x10]\n  ldp x29, x30, [sp], #0x30\n  ret\n"

    ".global stub_libobj_prep_swap\n"
    "stub_libobj_prep_swap:\n"
    "  mov x0, x19\n"
    "  bl guest_libobj_prep_swap\n"
    "  ldr x19, [sp, #0x10]\n  ldp x29, x30, [sp], #0x20\n  ret\n"

    ".global stub_pid_414d\n"
    "stub_pid_414d:\n"
    "  mov x0, x19\n  mov x1, x20\n"
    "  bl guest_pid_414d\n"
    "  ldp x19, x20, [sp, #0x10]\n  ldp x29, x30, [sp], #0x20\n  ret\n"

    ".global stub_pid_4175\n"
    "stub_pid_4175:\n"
    "  mov x0, x19\n  mov x1, x20\n"
    "  bl guest_pid_4175\n"
    "  ldp x19, x20, [sp, #0x10]\n  ldp x29, x30, [sp], #0x20\n  ret\n"

    ".global stub_pid_4020\n"
    "stub_pid_4020:\n"
    "  mov x0, x19\n  mov x1, x20\n"
    "  bl guest_pid_4020\n"
    "  ldp x19, x20, [sp, #0x10]\n  ldp x29, x30, [sp], #0x20\n  ret\n"

    ".global stub_pid_3019\n"
    "stub_pid_3019:\n"
    "  mov x0, x19\n  mov x1, x20\n"
    "  bl guest_pid_3019\n"
    "  ldp x19, x20, [sp, #0x10]\n  ldp x29, x30, [sp], #0x20\n  ret\n"

    ".global stub_mpr_dmm_disp\n"
    "stub_mpr_dmm_disp:\n"
    "  mov w0, w1\n  mov x1, x4\n"
    "  bl guest_mpr_get_unit\n"
    "  ldp x19, x20, [sp, #0x10]\n  ldp x21, x22, [sp, #0x20]\n  ldp x23, x24, [sp, #0x30]\n  ldp x29, x30, [sp], #0x80\n  ret\n"

    ".global stub_libobj_draw_fb\n"
    "stub_libobj_draw_fb:\n"
    "  mov x0, x19\n"
    "  bl guest_stock_draw_fb\n"
    "  ldr x21, [sp, #0x20]\n  ldp x19, x20, [sp, #0x10]\n  ldp x29, x30, [sp], #0x40\n  ret\n"
);

static void pmem_write(int pm_fd, uint64_t va, const void *src, size_t n) {
    if (pwrite(pm_fd, src, n, (off_t)va) != (ssize_t)n) {
        fprintf(stderr, "FATAL: pwrite(/proc/self/mem, %#llx, %zu) failed: %s\n",
                (unsigned long long)va, n, strerror(errno));
        exit(2);
    }
    __builtin___clear_cache((char *)(uintptr_t)va, (char *)(uintptr_t)(va + n));
}

static void patch_abs_jump(int pm_fd, uint64_t va, void (*target)(void)) {
    uint64_t fn = (uint64_t)(uintptr_t)target;
    uint32_t seq[4] = { 0x58000050U, 0xd61f0200U, (uint32_t)fn, (uint32_t)(fn >> 32U) };
    pmem_write(pm_fd, va, seq, 16U);
}

static void install_hal_stubs(void) {
    int pm_fd = open("/proc/self/mem", O_RDWR);
    if (pm_fd < 0) { fprintf(stderr, "FATAL: open /proc/self/mem\n"); exit(2); }

    const uint32_t insn_ret = 0xd65f03c0U;
    const uint32_t insn_mov0_ret[2] = { 0x52800000U, 0xd65f03c0U };
    const uint32_t insn_mov1_ret[2] = { 0x52800020U, 0xd65f03c0U };

    /* 1. libObj.so: preserve all prologue guards! */
    patch_abs_jump(pm_fd, LIBOBJ_BASE + LIBOBJ_MKTEXT_OFF + 0x20ULL, stub_libobj_mktext);
    pmem_write(pm_fd, LIBOBJ_BASE + LIBOBJ_IS_DIRTY_OFF, insn_mov0_ret, 8U);
    pmem_write(pm_fd, LIBOBJ_BASE + LIBOBJ_PRESWAP_OFF,  &insn_ret, 4U);

    /* GPERM (+0x10 after 4-word guard): mov w0,#0; ldr x19,[sp,#0x10]; ldp x29,x30,[sp],#0x20; ret */
    const uint32_t gperm_ep[4] = { 0x52800000U, 0xf9400bf3U, 0xa8c27bfdU, 0xd65f03c0U };
    pmem_write(pm_fd, LIBOBJ_BASE + LIBOBJ_GPERM_OFF + 0x10ULL, gperm_ep, 16U);

    /* FULL_DIRTY (+0x18 after 6-word guard) + helper 0x12de10 */
    pmem_write(pm_fd, LIBOBJ_BASE + 0x12de10ULL, insn_mov0_ret, 8U);
    patch_abs_jump(pm_fd, LIBOBJ_BASE + LIBOBJ_FULL_DIRTY_OFF + 0x18ULL, stub_libobj_full_dirty);

    /* PREP_SWAP (branch target 0x11341c after 6-word guard) */
    patch_abs_jump(pm_fd, LIBOBJ_BASE + 0x11341cULL, stub_libobj_prep_swap);

    /* DRAIN_WGT (+0x20 after 8-word guard) + helper 0x1134e4 */
    pmem_write(pm_fd, LIBOBJ_BASE + 0x1134e4ULL, insn_mov0_ret, 8U);
    const uint32_t drain_ep[3] = { 0xa94153f3U, 0xa8c27bfdU, 0xd65f03c0U };
    pmem_write(pm_fd, LIBOBJ_BASE + LIBOBJ_DRAIN_WGT_OFF + 0x20ULL, drain_ep, 12U);

    /* DRAW_FB (+0x20 after 8-word G_DRAW_FB guard) so APPFW_DRAW_FB_GOT points authentically to libObj+0x174dbc! */
    patch_abs_jump(pm_fd, LIBOBJ_BASE + 0x174dbcULL + 0x20ULL, stub_libobj_draw_fb);

    /* Unchecked libObj.so subcalls invoked by xpan_hook_draw_fb */
    const uint64_t noop_offs[] = {
        0x163560ULL, 0x1584f0ULL, 0x16c9b0ULL, 0x163594ULL, 0x1636f8ULL,
        0x173a68ULL, 0x173b60ULL, 0x174098ULL, 0x163648ULL, 0x1637bcULL
    };
    for (size_t i = 0; i < sizeof(noop_offs) / sizeof(noop_offs[0]); i++) {
        pmem_write(pm_fd, LIBOBJ_BASE + noop_offs[i], &insn_ret, 4U);
    }
    patch_abs_jump(pm_fd, LIBOBJ_BASE + 0x163578ULL, (void (*)(void))guest_libobj_163578);
    patch_abs_jump(pm_fd, LIBOBJ_BASE + 0x12dec0ULL, (void (*)(void))guest_libobj_has_dirty);
    patch_abs_jump(pm_fd, LIBOBJ_BASE + 0x12e7b4ULL, (void (*)(void))guest_libobj_get_union_rect);
    patch_abs_jump(pm_fd, LIBOBJ_BASE + 0x173fc4ULL, (void (*)(void))guest_libobj_draw_widgets);

    /* 2. libsencore.so (+0x20 after 8-word guards) */
    pmem_write(pm_fd, LIBSENCORE_BASE + LIBSC_HELPER_A840, insn_mov1_ret, 8U);
    patch_abs_jump(pm_fd, LIBSENCORE_BASE + LIBSC_ALLOC_OFF  + 0x20ULL, stub_sc_alloc);
    patch_abs_jump(pm_fd, LIBSENCORE_BASE + LIBSC_FREE_OFF   + 0x20ULL, stub_sc_free);
    patch_abs_jump(pm_fd, LIBSENCORE_BASE + LIBSC_CCACHE_OFF + 0x20ULL, stub_sc_ccache);
    patch_abs_jump(pm_fd, LIBSENCORE_BASE + LIBSC_XFER_OFF   + 0x20ULL, stub_sc_xfer);

    /* 3. appFw.so Cetus IPC (+0x18 after 6-word guards) + VDF layout subcalls + stock mpr_RecordStill */
    pmem_write(pm_fd, APPFW_BASE + 0x3683324ULL, insn_mov0_ret, 8U);
    pmem_write(pm_fd, APPFW_BASE + 0x34f132cULL, insn_mov0_ret, 8U);
    pmem_write(pm_fd, APPFW_BASE + 0x36833e4ULL, insn_mov0_ret, 8U);
    pmem_write(pm_fd, APPFW_BASE + 0x2e06cc0ULL, &insn_ret, 4U);
    pmem_write(pm_fd, APPFW_BASE + 0x2e068ccULL, &insn_ret, 4U);
    patch_abs_jump(pm_fd, APPFW_BASE + APPFW_PID_414D + 0x18ULL, stub_pid_414d);
    patch_abs_jump(pm_fd, APPFW_BASE + APPFW_PID_4175 + 0x18ULL, stub_pid_4175);
    patch_abs_jump(pm_fd, APPFW_BASE + APPFW_PID_4020 + 0x18ULL, stub_pid_4020);
    patch_abs_jump(pm_fd, APPFW_BASE + APPFW_PID_3019 + 0x18ULL, stub_pid_3019);
    const uint32_t cetus_ep[4] = { 0xa9425bf5U, 0xa94153f3U, 0xa8ca7bfdU, 0xd65f03c0U };
    pmem_write(pm_fd, APPFW_BASE + APPFW_CETUS_TX + 0x18ULL, cetus_ep, 16U);
    pmem_write(pm_fd, APPFW_BASE + APPFW_MPR_REC_STILL, insn_mov0_ret, 8U);

    /* 4. libmpr.so DMM_DISP (+0x20 after 8-word guard) */
    patch_abs_jump(pm_fd, LIBMPR_BASE + LIBMPR_DMM_DISP_OFF + 0x20ULL, stub_mpr_dmm_disp);

    close(pm_fd);
}

/* ========================================================================
 * Exact Camera ELF64 & libJit.so Loaders (copied cleanly from guest_smoke_runner)
 * ======================================================================== */
struct cam_lib { const char *path; uint64_t base; };

static void map_camera_elf(struct cam_lib *lib) {
    int fd = open(lib->path, O_RDONLY);
    if (fd < 0) { fprintf(stderr, "FATAL: open %s\n", lib->path); exit(2); }
    Elf64_Ehdr eh;
    if (pread(fd, &eh, sizeof(eh), 0) != (ssize_t)sizeof(eh)) exit(2);
    Elf64_Phdr phs[32];
    if (pread(fd, phs, sizeof(Elf64_Phdr) * eh.e_phnum, (off_t)eh.e_phoff) < 0) exit(2);

    uint64_t max_mend = 0, load0_fs = 0;
    Elf64_Phdr dyn_ph, relro_ph;
    int has_dyn = 0, has_relro = 0, n_load = 0;
    for (uint16_t i = 0; i < eh.e_phnum; i++) {
        if (phs[i].p_type == PT_LOAD) {
            uint64_t end = page_up(phs[i].p_vaddr + phs[i].p_memsz);
            if (end > max_mend) max_mend = end;
        }
    }
    void *res = mmap(NULL, max_mend, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (res == MAP_FAILED) exit(2);
    lib->base = (uint64_t)(uintptr_t)res;

    for (uint16_t i = 0; i < eh.e_phnum; i++) {
        const Elf64_Phdr *p = &phs[i];
        if (p->p_type == PT_LOAD) {
            if (n_load == 0) {
                mmap((void *)(uintptr_t)lib->base, page_up(p->p_filesz),
                     PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, fd, 0);
                load0_fs = p->p_filesz;
            } else if (n_load == 1) {
                uint64_t v_lo = page_dn(p->p_vaddr), f_lo = page_dn(p->p_offset);
                uint64_t v_fe = p->p_vaddr + p->p_filesz, v_fp = page_up(v_fe);
                uint64_t v_me = page_up(p->p_vaddr + p->p_memsz);
                mmap((void *)(uintptr_t)(lib->base + v_lo), v_fp - v_lo,
                     PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, fd, (off_t)f_lo);
                if (v_fp > v_fe) memset((void *)(uintptr_t)(lib->base + v_fe), 0, v_fp - v_fe);
                if (v_me > v_fp) {
                    mmap((void *)(uintptr_t)(lib->base + v_fp), v_me - v_fp,
                         PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
                }
            }
            n_load++;
        } else if (p->p_type == PT_DYNAMIC) { dyn_ph = *p; has_dyn = 1; }
        else if (p->p_type == PT_GNU_RELRO) { relro_ph = *p; has_relro = 1; }
    }
    close(fd);

    if (has_dyn) {
        const Elf64_Dyn *dyn = (const Elf64_Dyn *)(uintptr_t)(lib->base + dyn_ph.p_vaddr);
        uint64_t ra = 0, rs = 0;
        for (size_t i = 0; dyn[i].d_tag != DT_NULL; i++) {
            if (dyn[i].d_tag == DT_RELA) ra = dyn[i].d_un.d_ptr;
            else if (dyn[i].d_tag == DT_RELASZ) rs = dyn[i].d_un.d_val;
        }
        if (ra && rs) {
            const Elf64_Rela *r = (const Elf64_Rela *)(uintptr_t)(lib->base + ra);
            for (size_t i = 0; i < rs / sizeof(Elf64_Rela); i++) {
                if (ELF64_R_TYPE(r[i].r_info) == R_AARCH64_RELATIVE)
                    *(uint64_t *)(uintptr_t)(lib->base + r[i].r_offset) = lib->base + (uint64_t)r[i].r_addend;
            }
        }
    }
    if (load0_fs) {
        mprotect((void *)(uintptr_t)lib->base, page_up(load0_fs), PROT_READ | PROT_EXEC);
        __builtin___clear_cache((char *)(uintptr_t)lib->base, (char *)(uintptr_t)(lib->base + page_up(load0_fs)));
    }
    if (has_relro) {
        uint64_t lo = page_dn(relro_ph.p_vaddr), hi = page_up(relro_ph.p_vaddr + relro_ph.p_memsz);
        mprotect((void *)(uintptr_t)(lib->base + lo), hi - lo, PROT_READ);
    }
}

static uint64_t resolve_jit_import(const char *name) {
    if (strcmp(name, "_Z9dmm_allocjPj") == 0) return (uint64_t)(uintptr_t)&guest_dmm_alloc;
    if (strcmp(name, "_Z8dmm_freej") == 0)    return (uint64_t)(uintptr_t)&guest_dmm_free;
    if (strcmp(name, "sen_dma_transfer") == 0)return (uint64_t)(uintptr_t)&guest_sen_dma_transfer;
    if (strcmp(name, "_Z20sen_control_cache_cpimj") == 0) return (uint64_t)(uintptr_t)&guest_sen_ccache;
    void *p = guest_mock_dlsym(NULL, name);
    if (p) return (uint64_t)(uintptr_t)p;
    fprintf(stderr, "FATAL: unresolved import: %s\n", name);
    exit(2);
}

static int apply_libjit_so(const char *so_path) {
    unlink(RESULT_PATH);
    int fd = open(so_path, O_RDONLY);
    if (fd < 0) return -1;
    struct stat st; fstat(fd, &st);
    uint8_t *img = (uint8_t *)malloc((size_t)st.st_size);
    if (read(fd, img, (size_t)st.st_size) != st.st_size) exit(2);
    close(fd);

    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)img;
    const Elf64_Phdr *phs = (const Elf64_Phdr *)(img + eh->e_phoff);
    uint64_t max_end = 0; const Elf64_Phdr *dyn_ph = NULL;
    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        if (phs[i].p_type == PT_LOAD) {
            uint64_t e = page_up(phs[i].p_vaddr + phs[i].p_memsz);
            if (e > max_end) max_end = e;
        } else if (phs[i].p_type == PT_DYNAMIC) dyn_ph = &phs[i];
    }
    uint8_t *base = (uint8_t *)mmap(NULL, max_end, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    for (uint16_t i = 0; i < eh->e_phnum; i++)
        if (phs[i].p_type == PT_LOAD && phs[i].p_filesz > 0)
            memcpy(base + phs[i].p_vaddr, img + phs[i].p_offset, phs[i].p_filesz);

    const Elf64_Dyn *dyn = (const Elf64_Dyn *)(base + dyn_ph->p_vaddr);
    uint64_t ro = 0, rs = 0, jo = 0, js = 0, so = 0, sto = 0, io = 0, iao = 0, ias = 0;
    for (size_t i = 0; dyn[i].d_tag != DT_NULL; i++) {
        switch (dyn[i].d_tag) {
            case DT_RELA: ro = dyn[i].d_un.d_ptr; break;
            case DT_RELASZ: rs = dyn[i].d_un.d_val; break;
            case DT_JMPREL: jo = dyn[i].d_un.d_ptr; break;
            case DT_PLTRELSZ: js = dyn[i].d_un.d_val; break;
            case DT_SYMTAB: so = dyn[i].d_un.d_ptr; break;
            case DT_STRTAB: sto = dyn[i].d_un.d_ptr; break;
            case DT_INIT: io = dyn[i].d_un.d_ptr; break;
            case DT_INIT_ARRAY: iao = dyn[i].d_un.d_ptr; break;
            case DT_INIT_ARRAYSZ: ias = dyn[i].d_un.d_val; break;
            default: break;
        }
    }
    const Elf64_Sym *syms = so ? (const Elf64_Sym *)(base + so) : NULL;
    const char *strs = sto ? (const char *)(base + sto) : NULL;
    for (int pass = 0; pass < 2; pass++) {
        uint64_t off = pass == 0 ? ro : jo, sz = pass == 0 ? rs : js;
        if (!off || !sz) continue;
        const Elf64_Rela *rel = (const Elf64_Rela *)(base + off);
        for (size_t i = 0; i < sz / sizeof(Elf64_Rela); i++) {
            uint32_t t = ELF64_R_TYPE(rel[i].r_info), si = ELF64_R_SYM(rel[i].r_info);
            uint64_t *slot = (uint64_t *)(base + rel[i].r_offset);
            if (t == R_AARCH64_RELATIVE) *slot = (uint64_t)(uintptr_t)base + (uint64_t)rel[i].r_addend;
            else if (t == R_AARCH64_JUMP_SLOT || t == R_AARCH64_GLOB_DAT || t == R_AARCH64_ABS64) {
                uint64_t tgt = 0;
                if (syms && si) tgt = (syms[si].st_shndx != SHN_UNDEF)
                    ? ((uint64_t)(uintptr_t)base + syms[si].st_value) : resolve_jit_import(strs + syms[si].st_name);
                *slot = tgt + (uint64_t)rel[i].r_addend;
            }
        }
    }
    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        if (phs[i].p_type == PT_LOAD) {
            int pr = ((phs[i].p_flags & PF_R) ? PROT_READ : 0) |
                     ((phs[i].p_flags & PF_W) ? PROT_WRITE : 0) |
                     ((phs[i].p_flags & PF_X) ? PROT_EXEC : 0);
            mprotect(base + page_dn(phs[i].p_vaddr), page_up(phs[i].p_vaddr + phs[i].p_memsz) - page_dn(phs[i].p_vaddr), pr);
        }
    }
    __builtin___clear_cache((char *)base, (char *)(base + max_end));
    free(img);

    if (io) ((void (*)(void))(uintptr_t)(base + io))();
    if (iao && ias) {
        void (**arr)(void) = (void (**)(void))(uintptr_t)(base + iao);
        for (size_t i = 0; i < ias / sizeof(void *); i++)
            if (arr[i] && (uintptr_t)arr[i] != (uintptr_t)-1) arr[i]();
    }
    munmap(base, max_end);

    static char rbuf[262144];
    int rfd = open(RESULT_PATH, O_RDONLY);
    if (rfd < 0) { fprintf(stderr, "NO_RESULT_FILE for %s\n", so_path); return -1; }
    ssize_t n = read(rfd, rbuf, sizeof(rbuf) - 1U); close(rfd);
    if (n <= 0) { fprintf(stderr, "EMPTY_RESULT for %s\n", so_path); return -1; }
    rbuf[n] = '\0';
    if (strstr(rbuf, "DONE:") != NULL && strstr(rbuf, "NOT DONE") == NULL) return 0;
    fprintf(stderr, "APPLY FAILED (%s, %zd B): %.600s\n", so_path, n, (n > 600) ? (rbuf + n - 600) : rbuf);
    return -1;
}

/* ========================================================================
 * Calibrated PRC UYVY Scene Loader (Writes L0 + L1 to /dev/mem + Updates CP)
 * ======================================================================== */
static uint32_t g_prc_frame_cnt = 10U;

static void write_u16_le(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void write_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void write_u64_le(uint8_t *p, uint64_t v) { write_u32_le(p, (uint32_t)v); write_u32_le(p + 4, (uint32_t)(v >> 32)); }

static void load_uyvy_scene(const char *path_l0, uint16_t l0_w, uint16_t l0_h,
                            const char *path_l1, uint16_t l1_w, uint16_t l1_h) {
    size_t sz0 = (size_t)l0_w * 2U * l0_h;
    size_t sz1 = (size_t)l1_w * 2U * l1_h;
    uint8_t *b0 = (uint8_t *)malloc(sz0);
    uint8_t *b1 = (uint8_t *)malloc(sz1);
    int fd0 = open(path_l0, O_RDONLY);
    int fd1 = open(path_l1, O_RDONLY);
    if (fd0 < 0 || fd1 < 0) { fprintf(stderr, "FATAL: open scene %s / %s\n", path_l0, path_l1); exit(2); }
    if (read(fd0, b0, sz0) != (ssize_t)sz0 || read(fd1, b1, sz1) != (ssize_t)sz1) exit(2);
    close(fd0); close(fd1);

    pwrite(g_devmem_fd, b0, sz0, (off_t)PRC_L0_PHYS_ADDR);
    pwrite(g_devmem_fd, b1, sz1, (off_t)PRC_L1_PHYS_ADDR);
    free(b0); free(b1);

    pthread_mutex_lock(&g_dma_mtx);
    /* Force VPH Ch0 DCD=1 just like real Ver. 2.01 Movie LiveView so scope_osd uses PRC Tier 2 */
    uint8_t *vph0 = g_cp_ram + (CP_VPH_CH0 - CP_LO);
    memset(vph0, 0, 0x98);
    write_u32_le(vph0 + 0x30, 1U); /* dcd = 1 */

    /* Populate AdamSequencer 4-slot PRC ring at 0x01211c90 (slot 0, widx = 1 -> latest = 0) */
    uint8_t *adam = g_cp_ram + (CP_PRC_ADAM - CP_LO);
    memset(adam, 0, 0x1d0);
    uint8_t *slot0 = adam + 0x20;
    /* Level 0 (640x360/426) */
    write_u64_le(slot0 + 0x00, PRC_L0_PHYS_ADDR);
    write_u16_le(slot0 + 0x08, l0_w);
    write_u16_le(slot0 + 0x0a, l0_h);
    write_u16_le(slot0 + 0x0c, l0_w);
    write_u16_le(slot0 + 0x0e, l0_h);
    /* Level 1 (320x180/213) */
    write_u64_le(slot0 + 0x10, PRC_L1_PHYS_ADDR);
    write_u16_le(slot0 + 0x18, l1_w);
    write_u16_le(slot0 + 0x1a, l1_h);
    write_u16_le(slot0 + 0x1c, l1_w);
    write_u16_le(slot0 + 0x1e, l1_h);
    write_u32_le(adam + 0x1c0, 1U); /* write_idx = 1 -> latest = (1+3)&3 = 0 */

    g_prc_frame_cnt++;
    write_u32_le(g_cp_ram + (CP_PRC_CNT - CP_LO), g_prc_frame_cnt);
    write_u32_le(g_cp_ram + (CP_PRC_MODE - CP_LO), 2U);
    write_u32_le(g_cp_ram + (CP_ADAM_GATE - CP_LO), 0U);
    pthread_mutex_unlock(&g_dma_mtx);
}

static void bump_prc_cnt(void) {
    pthread_mutex_lock(&g_dma_mtx);
    g_prc_frame_cnt++;
    write_u32_le(g_cp_ram + (CP_PRC_CNT - CP_LO), g_prc_frame_cnt);
    pthread_mutex_unlock(&g_dma_mtx);
}

static void set_cp_og_dsq(uint32_t og_word, uint32_t dsq_word) {
    pthread_mutex_lock(&g_dma_mtx);
    write_u32_le(g_cp_ram + (CP_OG_REG - CP_LO), og_word);
    write_u32_le(g_cp_ram + (CP_DSQ_REG - CP_LO), dsq_word);
    pthread_mutex_unlock(&g_dma_mtx);
}

/* ========================================================================
 * Real Payload Helpers (Leaf Commit, Frame Draw, Scope Sync, Capture Dump)
 * ======================================================================== */
static uint32_t leaf_commit(uint64_t leaf_off, uint32_t raw_val, uint32_t alias) {
    uint64_t lva = APPFW_BASE + leaf_off;
    void (*fn_set)(uint32_t)    = (void (*)(uint32_t))(uintptr_t)(*(const uint64_t *)(uintptr_t)(lva + 0x80ULL));
    uint32_t (*fn_com)(uint32_t)= (uint32_t (*)(uint32_t))(uintptr_t)(*(const uint64_t *)(uintptr_t)(lva + 0x88ULL));
    if (fn_set) fn_set(raw_val);
    return fn_com ? fn_com(alias) : 0U;
}

static volatile uint32_t *get_block_data_dw(uint64_t leaf_off, uint32_t want_magic) {
    uint64_t lva = APPFW_BASE + leaf_off;
    uint64_t fn_avail = *(const uint64_t *)(uintptr_t)(lva + 0xa8ULL);
    uint64_t p0 = fn_avail & ~0xfffULL;
    for (uint64_t d = 0; d <= 0x10000ULL; d += 0x1000ULL) {
        uint64_t blk = p0 - d;
        if (*(const uint32_t *)(uintptr_t)blk == want_magic) {
            uint64_t dp = *(const uint64_t *)(uintptr_t)(blk + 0x10ULL);
            fprintf(stderr, "[twin] block magic=0x%08x leaf=0x%llx e_avail=0x%llx (page_delta=0x%llx) data=%#llx\n",
                    want_magic, (unsigned long long)leaf_off, (unsigned long long)(fn_avail - blk),
                    (unsigned long long)d, (unsigned long long)dp);
            return (volatile uint32_t *)(uintptr_t)dp;
        }
    }
    fprintf(stderr, "FATAL: block magic 0x%08x not found near fn_avail=%#llx\n",
            want_magic, (unsigned long long)fn_avail);
    exit(4);
}

static void render_one_frame(void) {
    /* Invoke the REAL Level-37 RX cave trampoline for xpan_stills_c2_v1::xpan_hook_draw_fb! */
    g_force_frame_dirty = 1U;
    uint32_t (*fn_draw)(void *) = (uint32_t (*)(void *))(uintptr_t)(APPFW_BASE + APPFW_XPAN_CAVE);
    (void)fn_draw(g_fake_gfxeng);
}

/* Wait for real scope_osd_c2_v1 worker thread to capture+render a fresh frame for `want_mode` */
static int wait_scope_ready(volatile uint32_t *sc_dw, uint32_t want_mode, uint32_t prev_rseq, uint32_t timeout_ms) {
    uint32_t elapsed = 0;
    while (elapsed < timeout_ms) {
        uint32_t rseq  = __atomic_load_n(&sc_dw[10], __ATOMIC_ACQUIRE); /* ready_seq @ +0x28 */
        uint32_t fmode = __atomic_load_n(&sc_dw[15], __ATOMIC_ACQUIRE); /* front_mode @ +0x3c */
        if (rseq != 0U && rseq != prev_rseq && fmode == want_mode) return 1;
        msleep(4U);
        elapsed += 4U;
    }
    return 0;
}

/* Render a scope mode reliably (spawns worker, syncs offbmp_fmt/wh, captures fresh scene, blits!) */
static int render_scope_mode(volatile uint32_t *sc_dw, uint32_t mode, uint32_t alias) {
    if (!leaf_commit(LEAF_SCOPE_OSD, mode, alias)) return 0;
    if (mode == 0U) {
        render_one_frame();
        render_one_frame();
        return 1;
    }
    /* First frame wakes/spawns worker & learns current OffBitmap (w,h,fmt) */
    uint32_t r0 = __atomic_load_n(&sc_dw[10], __ATOMIC_ACQUIRE);
    bump_prc_cnt();
    render_one_frame();
    if (!wait_scope_ready(sc_dw, mode, r0, 2500U)) return 0;
    render_one_frame(); /* Updates offbmp_wh_seen + offbmp_fmt_seen */
    /* Second capture uses the exact observed OffBitmap dims/fmt (incl. RGBA4444 pre-pack & 1024x768!) */
    uint32_t r1 = __atomic_load_n(&sc_dw[10], __ATOMIC_ACQUIRE);
    bump_prc_cnt();
    if (!wait_scope_ready(sc_dw, mode, r1, 2500U)) return 0;
    render_one_frame();
    return 1;
}

/* Arm stills_fx Double Exposure / Live Composite by calling the REAL sfx_hook_record_still! */
struct sfx_area_info { uint32_t mem_handle, data_offset, valid_size, unit_id; };
struct sfx_jpg_info {
    struct sfx_area_info exif_src;
    uint8_t pad_10[0x80];
    struct sfx_area_info main_jpg;
    struct sfx_area_info thum_jpg;
    struct sfx_area_info screen_nail;
};
struct sfx_rec_in {
    struct sfx_jpg_info *jpg0;
    void *hif0, *raw0;
    struct sfx_jpg_info *jpg1;
    void *hif1, *raw1, *dum;
};

static int arm_stills_fx_with_jpeg(const char *jpg_path) {
    int fd = open(jpg_path, O_RDONLY);
    if (fd < 0) return 0;
    struct stat st; fstat(fd, &st);
    uint32_t jlen = (uint32_t)st.st_size;
    if (jlen == 0 || jlen > 0x80000U) { close(fd); return 0; }
    uint8_t *buf = (uint8_t *)malloc(jlen);
    if (read(fd, buf, jlen) != (ssize_t)jlen) { free(buf); close(fd); return 0; }
    close(fd);

    /* Put JPEG in DMM handle 1 (main_jpg) AND handle 2 (screen_nail with 0xa4 prefix!) */
    pwrite(g_devmem_fd, buf, jlen, (off_t)SFX_JPG_PHYS_BASE);
    g_sfx_jpg_len[1] = jlen;
    uint8_t hdr[0xa4]; memset(hdr, 0, sizeof(hdr));
    pwrite(g_devmem_fd, hdr, 0xa4, (off_t)(SFX_JPG_PHYS_BASE + 0x100000ULL));
    pwrite(g_devmem_fd, buf, jlen, (off_t)(SFX_JPG_PHYS_BASE + 0x100000ULL + 0xa4ULL));
    g_sfx_jpg_len[2] = 0xa4U + jlen;
    free(buf);

    struct sfx_jpg_info ji; memset(&ji, 0, sizeof(ji));
    ji.main_jpg.mem_handle    = 1U; ji.main_jpg.valid_size    = jlen;        ji.main_jpg.unit_id    = 0x676U;
    ji.screen_nail.mem_handle = 2U; ji.screen_nail.valid_size = 0xa4U + jlen;ji.screen_nail.unit_id = 0x675U;

    struct sfx_rec_in rec_in; memset(&rec_in, 0, sizeof(rec_in));
    rec_in.jpg0 = &ji;
    uint32_t rec_out[16]; memset(rec_out, 0, sizeof(rec_out));

    /* Call REAL Level-37 RX cave trampoline at APPFW_BASE + 0x1656300 -> sfx_hook_record_still! */
    uint32_t (*fn_rec)(void *, void *) = (uint32_t (*)(void *, void *))(uintptr_t)(APPFW_BASE + APPFW_SFX_CAVE);
    (void)fn_rec(&rec_in, rec_out);

    volatile uint32_t *sfx_dw = get_block_data_dw(LEAF_STILLS_FX, 0x58465453U);
    return (sfx_dw[8] != 0U && sfx_dw[96] == 0x54534847U && sfx_dw[97] == 1U) ? 1 : 0;
}

/* Convert OffBitmap (RGBA4444 or ABGR8888) -> packed RGBA8888 file `/out/<name>.rgba` */
static FILE *g_manifest = NULL;
static int g_manifest_first = 1;

static void write_rgba_file(const char *path, const uint8_t *src, uint32_t w, uint32_t h, uint32_t fmt) {
    size_t npx = (size_t)w * (size_t)h;
    uint8_t *out = (uint8_t *)malloc(npx * 4U);
    if (fmt == 1U) {
        const uint16_t *p16 = (const uint16_t *)src;
        for (size_t i = 0; i < npx; i++) {
            uint16_t v = p16[i];
            out[i * 4U + 0] = (uint8_t)(((v >> 12) & 0xFU) * 17U);
            out[i * 4U + 1] = (uint8_t)(((v >> 8)  & 0xFU) * 17U);
            out[i * 4U + 2] = (uint8_t)(((v >> 4)  & 0xFU) * 17U);
            out[i * 4U + 3] = (uint8_t)((v         & 0xFU) * 17U);
        }
    } else {
        memcpy(out, src, npx * 4U); /* ABGR8888 LE bytes ARE [R, G, B, A]! */
    }
    int fd = open(path, O_CREAT | O_TRUNC | O_WRONLY, 0644);
    if (fd >= 0) { (void)write(fd, out, npx * 4U); close(fd); }
    free(out);
}

/* Count residual pixels that differ from g_hud_template across a buffer */
static uint32_t count_non_hud_pixels(const uint8_t *buf, uint32_t w, uint32_t h, uint32_t fmt) {
    size_t npx = (size_t)w * (size_t)h;
    uint32_t diff = 0;
    if (fmt == 1U) {
        const uint16_t *a = (const uint16_t *)buf, *b = (const uint16_t *)g_hud_template;
        for (size_t i = 0; i < npx; i++) if (a[i] != b[i]) diff++;
    } else {
        const uint32_t *a = (const uint32_t *)buf, *b = (const uint32_t *)g_hud_template;
        for (size_t i = 0; i < npx; i++) if (a[i] != b[i]) diff++;
    }
    return diff;
}

static void record_capture(const char *id, const char *group, const char *label,
                           const char *scene, uint32_t sm, uint32_t sid, uint32_t rec,
                           int save_hud_tmpl, uint32_t extra_a, uint32_t extra_b) {
    char p_osd[256], p_hud[256];
    snprintf(p_osd, sizeof(p_osd), "/out/%s.rgba", id);
    write_rgba_file(p_osd, g_fb_mem[g_last_swapped_fb], g_fb_w, g_fb_h, g_fb_fmt);
    if (save_hud_tmpl) {
        snprintf(p_hud, sizeof(p_hud), "/out/%s_hud.rgba", id);
        write_rgba_file(p_hud, g_hud_template, g_fb_w, g_fb_h, g_fb_fmt);
    }
    uint32_t diff_px = count_non_hud_pixels(g_fb_mem[g_last_swapped_fb], g_fb_w, g_fb_h, g_fb_fmt);
    if (!g_manifest_first) fprintf(g_manifest, ",\n");
    g_manifest_first = 0;
    fprintf(g_manifest,
            "    {\"id\": \"%s\", \"group\": \"%s\", \"label\": \"%s\", \"scene\": \"%s\", "
            "\"w\": %u, \"h\": %u, \"fmt\": %u, \"sm\": %u, \"sid\": %u, \"rec\": %u, "
            "\"hud_enabled\": %u, \"has_hud_tmpl\": %s, \"non_hud_px\": %u, \"extra_a\": %u, \"extra_b\": %u}",
            id, group, label, scene, g_fb_w, g_fb_h, g_fb_fmt, sm, sid, rec,
            g_hud_enabled, save_hud_tmpl ? "true" : "false", diff_px, extra_a, extra_b);
}

static void dismiss_xpan_toast(volatile uint32_t *xpan_dw) {
    /* Let any previous toast settle cleanly off so we inspect steady-state overlays */
    xpan_dw[0x74 / 4] = 0U; /* toast_pending */
    xpan_dw[0x78 / 4] = 0U; /* toast_active */
    xpan_dw[0x7c / 4] = 0U; /* had_toast_drawn */
}

/* ========================================================================
 * Main Execution: Apply All Real Wave 18 Payloads & Run Full Capture Matrix
 * ======================================================================== */
static void segv_handler(int sig, siginfo_t *si, void *uctx) {
    ucontext_t *uc = (ucontext_t *)uctx;
    unsigned long long pc = (unsigned long long)uc->uc_mcontext.pc;
    unsigned long long lr = (unsigned long long)uc->uc_mcontext.regs[30];
    unsigned long long sp = (unsigned long long)uc->uc_mcontext.sp;
    fprintf(stderr, "CRASH sig=%d addr=%#llx pc=%#llx lr=%#llx sp=%#llx\n",
            sig, (unsigned long long)(uintptr_t)si->si_addr, pc, lr, sp);
    fprintf(stderr, "  appFw=%#llx libObj=%#llx libmpr=%#llx libsencore=%#llx\n",
            (unsigned long long)g_appfw_base, (unsigned long long)g_libobj_base,
            (unsigned long long)g_libmpr_base, (unsigned long long)g_sencore_base);
    _exit(128 + sig);
}

int main(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = segv_handler;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS,  &sa, NULL);
    sigaction(SIGILL,  &sa, NULL);
    setvbuf(stderr, NULL, _IONBF, 0);
    double t0 = now_ms();

    g_devmem_fd = open("/dev/mem", O_RDWR);
    int cp_fd   = open("/cp_ram.bin", O_RDONLY);
    if (g_devmem_fd < 0 || cp_fd < 0) { fprintf(stderr, "FATAL: open /dev/mem or /cp_ram.bin\n"); return 2; }
    g_cp_ram = (uint8_t *)mmap(NULL, CP_SPAN, PROT_READ | PROT_WRITE, MAP_PRIVATE, cp_fd, 0);
    close(cp_fd);

    struct cam_lib appfw = {"/usr/lib/appFw.so", 0}, libobj = {"/usr/lib/libObj.so", 0};
    struct cam_lib libmpr = {"/usr/lib/libmpr.so", 0}, sencore = {"/usr/lib/libsencore.so", 0};
    map_camera_elf(&appfw);   g_appfw_base   = appfw.base;
    map_camera_elf(&libobj);  g_libobj_base  = libobj.base;
    map_camera_elf(&libmpr);  g_libmpr_base  = libmpr.base;
    map_camera_elf(&sencore); g_sencore_base = sencore.base;

    init_appfw_rbtree(APPFW_BASE + APPFW_RBTREE_OPT, APPFW_BASE + APPFW_OPT_PAIRS_OFF, APPFW_OPT_PAIRS_CNT, g_opt_nodes, 1);
    init_appfw_rbtree(APPFW_BASE + APPFW_RBTREE_EVT, APPFW_BASE + APPFW_EVT_PAIRS_OFF, APPFW_EVT_PAIRS_CNT, g_evt_nodes, 0);

    *(uint64_t *)(uintptr_t)(APPFW_BASE + APPFW_DLSYM_GOT)   = (uint64_t)(uintptr_t)&guest_mock_dlsym;
    *(uint64_t *)(uintptr_t)(APPFW_BASE + APPFW_DRAW_FB_GOT) = LIBOBJ_BASE + 0x174dbcULL;
    *(uint32_t *)(uintptr_t)(APPFW_BASE + APPFW_FOCUS_MODE_VAR) = 6U; /* MF for smooth S-curve rack */

    g_fake_libobj_impl[0x20 / 8] = (uint64_t)(uintptr_t)g_fake_libobj_table;
    *(uint64_t *)(uintptr_t)(LIBOBJ_BASE + LIBOBJ_IMPL_OFF) = (uint64_t)(uintptr_t)g_fake_libobj_impl;
    g_fake_libobj_ops[0x20 / 8]  = LIBOBJ_BASE + LIBOBJ_IS_DIRTY_OFF;
    g_fake_libobj_ops[0xc8 / 8]  = LIBOBJ_BASE + LIBOBJ_PRESWAP_OFF;
    *(uint64_t *)(uintptr_t)(LIBOBJ_BASE + LIBOBJ_OPS_PTR_OFF)    = (uint64_t)(uintptr_t)g_fake_libobj_ops;
    *(uint64_t *)(uintptr_t)(LIBOBJ_BASE + LIBOBJ_GFXENG_PTR_OFF) = (uint64_t)(uintptr_t)g_fake_gfxeng;
    *(uint64_t *)(uintptr_t)(LIBOBJ_BASE + LIBOBJ_FBRM_PTR_OFF)   = (uint64_t)(uintptr_t)g_fb_fbrm;
    *(uint64_t *)(uintptr_t)(APPFW_BASE  + APPFW_SCRMGR_PTR)      = (uint64_t)(uintptr_t)g_fake_scrmgr;

    set_fb_config(640U, 480U, 1U);
    set_screen_state(2U, 0U, 0U, 1U, 0);

    /* Apply ALL 7 REAL compiled Wave 18 .so payloads (in exact apply_a7cii_suite.py order!) */
    const char *so_files[] = {
        "/jit/libJit_c2_level16_xpan_cp_c2_v1.so",
        "/jit/libJit_c2_level37_focus_rack_c2_v1.so",
        "/jit/libJit_c2_level37_frame_guides_c2_v1.so",
        "/jit/libJit_c2_level37_scope_osd_c2_v1.so",
        "/jit/libJit_c2_level37_film_rolls_c2_v1.so",
        "/jit/libJit_c2_level37_xpan_stills_c2_v1.so",
        "/jit/libJit_c2_level37_stills_fx_c2_v1.so",
    };
    int apply_ok[7];
    for (int i = 0; i < 7; i++) {
        apply_ok[i] = (apply_libjit_so(so_files[i]) == 0) ? 1 : 0;
        if (!apply_ok[i]) {
            fprintf(stderr, "FATAL: failed to apply %s\n", so_files[i]);
            return 3;
        }
    }
    __builtin___clear_cache((char *)(uintptr_t)APPFW_BASE, (char *)(uintptr_t)(APPFW_BASE + 0x3ca0000ULL));

    install_hal_stubs();

    volatile uint32_t *sc_dw   = get_block_data_dw(LEAF_SCOPE_OSD,   0x504F4353U); /* 'SCOP' */
    volatile uint32_t *xpan_dw = get_block_data_dw(LEAF_XPAN_STILLS, 0x4E415058U); /* 'XPAN' */
    volatile uint32_t *fcrk_dw = get_block_data_dw(LEAF_FOCUS_RACK,  0x4B524346U); /* 'FCRK' */
    volatile uint32_t *sfx_dw  = get_block_data_dw(LEAF_STILLS_FX,   0x58465453U); /* 'STFX' */
    (void)get_block_data_dw(LEAF_FG_GUIDE,    0x44474D46U); /* 'FMGD' */
    volatile uint32_t *film_dw = get_block_data_dw(LEAF_FILM_ROLLS,  0x4D4C4946U); /* 'FILM' */

    /* Consume boot toast cleanly on initial frame */
    set_screen_state(3U, 0U, 0U, 1U, 0);
    render_one_frame();
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();

    g_manifest = fopen("/out/manifest.json", "w");
    setvbuf(g_manifest, NULL, _IONBF, 0);
    fprintf(stderr, "[twin] applied 7 payloads, starting Suite 1 (scopes)...\n");
    fprintf(g_manifest, "{\n  \"payloads_applied\": 7,\n  \"captures\": [\n");

    /* ====================================================================
     * SUITE 1: ALL 11 SCOPE_OSD MODES (640x480 LCD + 1024x768 EVF + Clean Wipe)
     * ==================================================================== */
    static const uint32_t scope_aliases[11] = {3166, 3167, 1544, 1543, 1542, 1537, 1523, 1524, 1530, 130, 131};
    static const char *scope_names[11] = {
        "Off", "Waveform", "Vectorscope", "Histogram", "False Color", "IRE Spectrum",
        "RGB Parade", "Traffic Light", "WF + Traffic", "EL Zone S-Log3", "Astro Night Red"
    };

    /* 1A. ColorChecker scene for Waveform, Vectorscope, Histogram, IRE Spectrum, RGB Parade, Traffic Light, WF+Traffic */
    set_fb_config(640U, 480U, 1U);
    set_cp_og_dsq(0U, 0U); /* stock 16:9 movie */
    set_screen_state(3U, 0U, 0U, 1U, 0);
    g_hud_enabled = 1U;
    load_uyvy_scene("/scenes/colorchecker_l0.uyvy", 640, 360, "/scenes/colorchecker_l1.uyvy", 320, 180);

    uint32_t cc_modes[] = {1, 2, 3, 5, 6, 7, 8};
    for (size_t i = 0; i < sizeof(cc_modes)/sizeof(cc_modes[0]); i++) {
        uint32_t m = cc_modes[i];
        dismiss_xpan_toast(xpan_dw);
        int ok = render_scope_mode(sc_dw, m, scope_aliases[m]);
        dismiss_xpan_toast(xpan_dw);
        render_one_frame();
        char cid[64]; snprintf(cid, sizeof(cid), "scope_m%02u_lcd", m);
        record_capture(cid, "scopes", scope_names[m], "colorchecker", 3, 0, 0, 1, (uint32_t)ok, sc_dw[54]);
    }

    /* 1B. Backlit Portrait scene for False Color Cine Key (640x480 LCD + 1024x768 EVF) */
    load_uyvy_scene("/scenes/portrait_l0.uyvy", 640, 426, "/scenes/portrait_l1.uyvy", 320, 213);
    set_cp_og_dsq(0x4f470001U, 0U); /* 3:2 Open Gate */
    dismiss_xpan_toast(xpan_dw);
    int ok_fc = render_scope_mode(sc_dw, 4, scope_aliases[4]);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("scope_m04_lcd", "scopes", "False Color (Portrait 3:2 OG)", "portrait", 3, 0, 0, 1, (uint32_t)ok_fc, sc_dw[46]);

    /* 1C. Calibrated 15-Stop S-Log3 Gray Wedge for EL Zone S-Log3 (LCD 640x480 + clean HUD for photometric test!) */
    load_uyvy_scene("/scenes/slog3_wedge_l0.uyvy", 640, 426, "/scenes/slog3_wedge_l1.uyvy", 320, 213);
    dismiss_xpan_toast(xpan_dw);
    int ok_elz = render_scope_mode(sc_dw, 9, scope_aliases[9]);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("scope_m09_elz_lcd", "scopes", "EL Zone S-Log3 (15-Stop Wedge)", "slog3_wedge", 3, 0, 0, 1, (uint32_t)ok_elz, sc_dw[46]);

    /* Clean-HUD EL Zone for exact 15-stop photometric monotonic judge */
    g_hud_enabled = 0U;
    render_one_frame();
    record_capture("scope_m09_elz_clean", "scopes_verify", "EL Zone S-Log3 Clean", "slog3_wedge", 3, 0, 0, 0, (uint32_t)ok_elz, 0);
    g_hud_enabled = 1U;

    /* 1D. Night Starfield for Astro Night Red WITH ACTIVE PILL-EMITTING MOD (Film Roll KODAK)!
     * First prove Film Roll KODAK actually emits a visible pill when Scope is OFF, then enable
     * Astro Night Red with KODAK STILL ACTIVE to strictly prove Astro Red suppresses the pill! */
    load_uyvy_scene("/scenes/starfield_l0.uyvy", 640, 426, "/scenes/starfield_l1.uyvy", 320, 213);
    render_scope_mode(sc_dw, 0, scope_aliases[0]);
    film_dw[3] = 2U; film_dw[10] = 1U; film_dw[14] = 2U; /* Active pill-emitting mod: KODAK! */
    set_screen_state(3U, 0U, 0U, 1U, 0);
    g_hud_enabled = 1U;
    render_one_frame(); dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("astro_pill_control_lcd", "scopes_verify", "Astro Control: KODAK Pill On (Scope Off)", "starfield", 3, 0, 0, 1, 2, 0);

    /* Now engage Astro Night Red WITH Film Roll KODAK STILL ACTIVE! */
    dismiss_xpan_toast(xpan_dw);
    int ok_astro = render_scope_mode(sc_dw, 10, scope_aliases[10]);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("scope_m10_astro_lcd", "scopes", "Astro Night Red (+Active KODAK Pill)", "starfield", 3, 0, 0, 1, (uint32_t)ok_astro, sc_dw[46]);

    g_hud_enabled = 0U;
    render_one_frame();
    record_capture("scope_m10_astro_clean", "scopes_verify", "Astro Night Red Clean (+KODAK Active)", "starfield", 3, 0, 0, 0, (uint32_t)ok_astro, 0);
    g_hud_enabled = 1U;
    film_dw[3] = 0U; film_dw[14] = 0U;

    /* 1E. ALL 6 Compact Scopes + EL Zone + Astro Night Red on 1024x768 EVF (RGBA4444 fmt=1)! */
    set_fb_config(1024U, 768U, 1U);
    set_screen_state(3U, 1U, 0U, 0U, 0); /* sid=1 EVF, disp_out=0 EVF */
    load_uyvy_scene("/scenes/colorchecker_l0.uyvy", 640, 360, "/scenes/colorchecker_l1.uyvy", 320, 180);
    set_cp_og_dsq(0U, 0U);
    g_hud_enabled = 1U;
    uint32_t evf_compact_modes[] = {1, 2, 3, 6, 7, 8};
    for (size_t i = 0; i < sizeof(evf_compact_modes)/sizeof(evf_compact_modes[0]); i++) {
        uint32_t m = evf_compact_modes[i];
        dismiss_xpan_toast(xpan_dw);
        int ok_evf = render_scope_mode(sc_dw, m, scope_aliases[m]);
        dismiss_xpan_toast(xpan_dw);
        render_one_frame();
        char cid[64], lbl[96];
        snprintf(cid, sizeof(cid), "scope_m%02u_evf", m);
        snprintf(lbl, sizeof(lbl), "%s (1024x768 EVF)", scope_names[m]);
        record_capture(cid, "scopes_evf", lbl, "colorchecker", 3, 1, 0, 1, (uint32_t)ok_evf, sc_dw[46]);
    }

    load_uyvy_scene("/scenes/slog3_wedge_l0.uyvy", 640, 426, "/scenes/slog3_wedge_l1.uyvy", 320, 213);
    set_cp_og_dsq(0x4f470001U, 0U);
    int ok_elz_evf = render_scope_mode(sc_dw, 9, scope_aliases[9]);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("scope_m09_elz_evf", "scopes_evf", "EL Zone S-Log3 (1024x768 EVF)", "slog3_wedge", 3, 1, 0, 1, (uint32_t)ok_elz_evf, sc_dw[46]);
    g_hud_enabled = 0U;
    render_one_frame();
    record_capture("scope_m09_elz_evf_clean", "scopes_evf_verify", "EL Zone S-Log3 EVF Clean", "slog3_wedge", 3, 1, 0, 0, (uint32_t)ok_elz_evf, 0);
    g_hud_enabled = 1U;

    /* Astro Night Red on EVF WITH active Film Roll KODAK */
    load_uyvy_scene("/scenes/starfield_l0.uyvy", 640, 426, "/scenes/starfield_l1.uyvy", 320, 213);
    film_dw[3] = 2U; film_dw[14] = 2U;
    int ok_ast_evf = render_scope_mode(sc_dw, 10, scope_aliases[10]);
    dismiss_xpan_toast(xpan_dw);
    g_hud_enabled = 0U;
    render_one_frame();
    record_capture("scope_m10_astro_evf_clean", "scopes_evf", "Astro Night Red (1024x768 EVF Clean)", "starfield", 3, 1, 0, 0, (uint32_t)ok_ast_evf, sc_dw[46]);
    g_hud_enabled = 1U;
    film_dw[3] = 0U; film_dw[14] = 0U;

    /* 1F. ABGR8888 (fmt=2) Scope Coverage: EVF Compact WF + Parade, LCD EL Zone 8-bit Exact, EVF Astro Red + 2-FB Wipe! */
    set_fb_config(1024U, 768U, 2U);
    set_screen_state(3U, 1U, 0U, 0U, 0);
    load_uyvy_scene("/scenes/colorchecker_l0.uyvy", 640, 360, "/scenes/colorchecker_l1.uyvy", 320, 180);
    set_cp_og_dsq(0U, 0U);
    g_hud_enabled = 1U;
    dismiss_xpan_toast(xpan_dw);
    int ok_wf2 = render_scope_mode(sc_dw, 1, scope_aliases[1]);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("scope_m01_evf_abgr8888", "scopes_abgr8888", "Waveform (EVF ABGR8888 fmt=2)", "colorchecker", 3, 1, 0, 1, (uint32_t)ok_wf2, sc_dw[46]);

    dismiss_xpan_toast(xpan_dw);
    int ok_pr2 = render_scope_mode(sc_dw, 6, scope_aliases[6]);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("scope_m06_evf_abgr8888", "scopes_abgr8888", "RGB Parade (EVF ABGR8888 fmt=2)", "colorchecker", 3, 1, 0, 1, (uint32_t)ok_pr2, sc_dw[46]);

    set_fb_config(640U, 480U, 2U);
    set_screen_state(3U, 0U, 0U, 1U, 0);
    load_uyvy_scene("/scenes/slog3_wedge_l0.uyvy", 640, 426, "/scenes/slog3_wedge_l1.uyvy", 320, 213);
    set_cp_og_dsq(0x4f470001U, 0U);
    dismiss_xpan_toast(xpan_dw);
    int ok_elz2 = render_scope_mode(sc_dw, 9, scope_aliases[9]);
    dismiss_xpan_toast(xpan_dw);
    g_hud_enabled = 0U;
    render_one_frame();
    record_capture("scope_m09_elz_abgr8888", "scopes_abgr8888", "EL Zone S-Log3 (LCD ABGR8888 Clean)", "slog3_wedge", 3, 0, 0, 0, (uint32_t)ok_elz2, sc_dw[46]);
    g_hud_enabled = 1U;

    set_fb_config(1024U, 768U, 2U);
    set_screen_state(3U, 1U, 0U, 0U, 0);
    load_uyvy_scene("/scenes/starfield_l0.uyvy", 640, 426, "/scenes/starfield_l1.uyvy", 320, 213);
    film_dw[3] = 2U; film_dw[14] = 2U;
    dismiss_xpan_toast(xpan_dw);
    int ok_ast2 = render_scope_mode(sc_dw, 10, scope_aliases[10]);
    dismiss_xpan_toast(xpan_dw);
    g_hud_enabled = 0U;
    render_one_frame();
    record_capture("scope_m10_astro_abgr8888", "scopes_abgr8888", "Astro Night Red (EVF ABGR8888 Clean)", "starfield", 3, 1, 0, 0, (uint32_t)ok_ast2, sc_dw[46]);
    g_hud_enabled = 1U;
    film_dw[3] = 0U; film_dw[14] = 0U;

    /* 2-Framebuffer Clean-Wipe Verification in ABGR8888 (fmt=2) */
    load_uyvy_scene("/scenes/colorchecker_l0.uyvy", 640, 360, "/scenes/colorchecker_l1.uyvy", 320, 180);
    set_cp_og_dsq(0U, 0U);
    render_scope_mode(sc_dw, 1, scope_aliases[1]);
    render_one_frame();
    dismiss_xpan_toast(xpan_dw);
    leaf_commit(LEAF_SCOPE_OSD, 0, scope_aliases[0]);
    msleep(40U);
    render_one_frame();          /* consumes scope_commits -> "SCOPE * OFF" toast trigger */
    dismiss_xpan_toast(xpan_dw); /* dismisses OFF toast cleanly before 2-FB clean-wipe audit */
    render_one_frame();
    uint32_t wipe_sc2_fb0 = count_non_hud_pixels(g_fb_mem[g_last_swapped_fb], g_fb_w, g_fb_h, g_fb_fmt);
    render_one_frame();
    uint32_t wipe_sc2_fb1 = count_non_hud_pixels(g_fb_mem[g_last_swapped_fb], g_fb_w, g_fb_h, g_fb_fmt);
    record_capture("scope_m00_off_wipe_abgr8888", "scopes_abgr8888", "Off (2-FB Clean Wipe ABGR8888)", "colorchecker", 3, 1, 0, 1, wipe_sc2_fb0, wipe_sc2_fb1);

    /* 1G. 2-Framebuffer Clean-Wipe Verification in RGBA4444 (fmt=1): BOTH fb[0] & fb[1] == 0! */
    set_fb_config(640U, 480U, 1U);
    set_screen_state(3U, 0U, 0U, 1U, 0);
    render_scope_mode(sc_dw, 1, scope_aliases[1]);
    render_one_frame(); /* ensure BOTH ping-pong buffers have Waveform drawn on them! */
    dismiss_xpan_toast(xpan_dw);
    leaf_commit(LEAF_SCOPE_OSD, 0, scope_aliases[0]); /* Switch OFF */
    /* Wait briefly for worker to exit cleanly */
    msleep(40U);
    render_one_frame();          /* consumes "SCOPE * OFF" toast trigger */
    dismiss_xpan_toast(xpan_dw); /* dismisses OFF toast cleanly before 2-FB clean-wipe audit */
    render_one_frame(); /* wipes buffer A */
    uint32_t wipe_sc_fb0 = count_non_hud_pixels(g_fb_mem[g_last_swapped_fb], g_fb_w, g_fb_h, g_fb_fmt);
    render_one_frame(); /* wipes buffer B */
    uint32_t wipe_sc_fb1 = count_non_hud_pixels(g_fb_mem[g_last_swapped_fb], g_fb_w, g_fb_h, g_fb_fmt);
    record_capture("scope_m00_off_wipe", "scopes", "Off (2-FB Clean Wipe)", "colorchecker", 3, 0, 0, 1, wipe_sc_fb0, wipe_sc_fb1);

    /* ====================================================================
     * SUITE 2: FRAME GUIDES + MATTE LEVELS + ALL 23 COMPOSITION GRIDS + XPAN
     * ==================================================================== */
    static const uint32_t fg_guide_aliases[12] = {3209,3210,3211,3212,3213,3214,3215,3216,3217,3218,3219,3220};
    static const uint32_t fg_matte_aliases[6]  = {3234,3235,3236,3237,3238,3239};
    static const uint32_t fg_grid_aliases[23]  = {
        1188,1189,1190,1191,1192,1193,1194,1195,1196,1197,1198,1199,
        1200,1201,1202,1203,1204,1205,1206,1207,1208,1209,1210
    };
    static const char *fg_grid_names[23] = {
        "Grid Off", "Rule of Thirds", "Golden Section Phi", "Spiral Section R", "Spiral Section L",
        "Fibonacci Matrix", "Dynamic Symmetry", "Diagonal Phi", "Golden Tri R", "Golden Tri L",
        "Harmonious Tri", "Compound Curve S", "Pyramid", "Circular", "L-Arrangement",
        "Radial", "Diagonal", "V-Arrangement", "Focal Mass", "Cross",
        "Vanishing Point", "Framing Depth", "Leading Lines"
    };

    set_fb_config(640U, 480U, 1U);
    set_screen_state(2U, 0U, 0U, 1U, 0); /* Stills 3:2 LCD */
    g_hud_enabled = 1U;

    /* Representative Dual-Aspect Guides & Matte Levels */
    struct { uint32_t g, m; const char *id, *lbl, *sc; } fg_cases[] = {
        {1, 0, "fg_239_m0",   "2.39:1 Scope (0% Lines)",    "anamorphic"},
        {1, 2, "fg_239_m50",  "2.39:1 Scope (50% Matte)",   "anamorphic"},
        {1, 4, "fg_239_m100", "2.39:1 Scope (100% Solid)",  "anamorphic"},
        {1, 5, "fg_239_m50t", "2.39:1 Scope (50%+Thirds)",  "anamorphic"},
        {4, 2, "fg_dual_169_916", "Dual 16:9 + 9:16 (50%)", "portrait"},
        {5, 2, "fg_dual_239_916", "Dual 2.39 + 9:16 (50%)", "anamorphic"},
        {6, 2, "fg_dual_239_45",  "Dual 2.39 + 4:5 (50%)",  "anamorphic"},
        {7, 2, "fg_dual_169_45",  "Dual 16:9 + 4:5 (50%)",  "portrait"},
        {8, 3, "fg_916_m75",      "9:16 Vertical (75%)",    "portrait"},
        {11,2, "fg_action_title", "90% Action + 80% Title", "anamorphic"},
    };
    for (size_t i = 0; i < sizeof(fg_cases)/sizeof(fg_cases[0]); i++) {
        leaf_commit(LEAF_FG_GUIDE, fg_cases[i].g, fg_guide_aliases[fg_cases[i].g]);
        leaf_commit(LEAF_FG_MATTE, fg_cases[i].m, fg_matte_aliases[fg_cases[i].m]);
        leaf_commit(LEAF_FG_GRID,  0, fg_grid_aliases[0]);
        dismiss_xpan_toast(xpan_dw);
        render_one_frame();
        dismiss_xpan_toast(xpan_dw);
        render_one_frame();
        record_capture(fg_cases[i].id, "guides", fg_cases[i].lbl, fg_cases[i].sc, 2, 0, 0, 1, fg_cases[i].g, fg_cases[i].m);
    }

    /* Dual Guide on 1024x768 EVF (RGBA4444 fmt=1 AND ABGR8888 fmt=2!) */
    set_fb_config(1024U, 768U, 1U);
    set_screen_state(2U, 1U, 0U, 0U, 0);
    leaf_commit(LEAF_FG_GUIDE, 5, fg_guide_aliases[5]);
    leaf_commit(LEAF_FG_MATTE, 2, fg_matte_aliases[2]);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("fg_dual_239_916_evf", "guides_evf", "Dual 2.39+9:16 (1024x768 EVF)", "anamorphic", 2, 1, 0, 1, 5, 2);

    set_fb_config(1024U, 768U, 2U);
    set_screen_state(2U, 1U, 0U, 0U, 0);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("fg_dual_239_916_abgr8888", "guides_abgr8888", "Dual 2.39+9:16 (EVF ABGR8888)", "anamorphic", 2, 1, 0, 1, 5, 2);

    /* ALL 22 Active Composition Grids (640x480 LCD, guide=Off so full viewport is gridded!) */
    set_fb_config(640U, 480U, 1U);
    set_screen_state(2U, 0U, 0U, 1U, 0);
    leaf_commit(LEAF_FG_GUIDE, 0, fg_guide_aliases[0]);
    for (uint32_t g = 1; g < 23U; g++) {
        leaf_commit(LEAF_FG_GRID, g, fg_grid_aliases[g]);
        dismiss_xpan_toast(xpan_dw);
        render_one_frame();
        dismiss_xpan_toast(xpan_dw);
        render_one_frame();
        char cid[64]; snprintf(cid, sizeof(cid), "grid_%02u", g);
        record_capture(cid, "grids", fg_grid_names[g], "portrait", 2, 0, 0, 1, g, 0);
    }

    /* 2-FB Clean Wipe after turning Frame Guides + Grids OFF */
    leaf_commit(LEAF_FG_GRID, 0, fg_grid_aliases[0]);
    leaf_commit(LEAF_FG_GUIDE, 0, fg_guide_aliases[0]);
    render_one_frame();          /* consumes "GRID/GUIDES * OFF" toast trigger */
    dismiss_xpan_toast(xpan_dw); /* dismisses OFF toast cleanly */
    render_one_frame();
    uint32_t wipe_fg_fb0 = count_non_hud_pixels(g_fb_mem[g_last_swapped_fb], g_fb_w, g_fb_h, g_fb_fmt);
    render_one_frame();
    uint32_t wipe_fg_fb1 = count_non_hud_pixels(g_fb_mem[g_last_swapped_fb], g_fb_w, g_fb_h, g_fb_fmt);
    record_capture("fg_off_wipe", "guides_verify", "Guides+Grid Off (2-FB Wipe)", "portrait", 2, 0, 0, 1, wipe_fg_fb0, wipe_fg_fb1);

    /* XPAN 65:24 & 2.35:1 Stills Framing Bars (real CP DMA commit! RGBA4444 + ABGR8888) */
    leaf_commit(LEAF_XPAN_STILLS, 1, 1532); /* 65:24 XPAN */
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("xpan_6524_lcd", "guides", "XPAN 65:24 Bars (LCD)", "anamorphic", 2, 0, 0, 1, 1, xpan_dw[10]);

    set_fb_config(640U, 480U, 2U);
    set_screen_state(2U, 0U, 0U, 1U, 0);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("xpan_6524_abgr8888", "guides_abgr8888", "XPAN 65:24 Bars (LCD ABGR8888)", "anamorphic", 2, 0, 0, 1, 1, xpan_dw[10]);

    set_fb_config(640U, 480U, 1U);
    set_screen_state(2U, 0U, 0U, 1U, 0);
    leaf_commit(LEAF_XPAN_STILLS, 2, 1533); /* 2.35:1 */
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("xpan_235_lcd", "guides", "XPAN 2.35:1 Bars (LCD)", "anamorphic", 2, 0, 0, 1, 2, xpan_dw[10]);

    leaf_commit(LEAF_XPAN_STILLS, 0, 1531); /* Off */
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    render_one_frame();

    /* ====================================================================
     * SUITE 3: ALL 9 STILLS FILM FX LIVE PREVIEWS (modes 0..8, fmt=1 & fmt=2)
     *          + COMPLETE VER. 2.01 DISP=NO_INFO AUDIT (sid 2/4/9/10/11 + PRM)
     * ==================================================================== */
    static const uint32_t sfx_aliases[9] = {1034, 1035, 1525, 1526, 1527, 1528, 1529, 997, 998};
    static const char *sfx_names[9] = {
        "FX Off", "35mm Fine Grain", "35mm Classic Grain", "35mm 800T + Halation",
        "Double Exp (Onion Ghost)", "Anamorphic 1.33x", "Anamorphic 1.6x",
        "Live Comp (Onion Ghost)", "Gallery Frame"
    };
    set_fb_config(640U, 480U, 1U);
    set_screen_state(2U, 0U, 0U, 1U, 0);
    g_hud_enabled = 1U;

    for (uint32_t m = 0; m < 9U; m++) {
        leaf_commit(LEAF_STILLS_FX, m, sfx_aliases[m]);
        uint32_t armed_ok = 0;
        const char *sc = "portrait";
        if (m == 4U) {
            armed_ok = (uint32_t)arm_stills_fx_with_jpeg("/scenes/f1_portrait.jpg");
        } else if (m == 7U) {
            armed_ok = (uint32_t)arm_stills_fx_with_jpeg("/scenes/f1_starfield.jpg");
            sc = "starfield";
        } else if (m == 5U || m == 6U) {
            sc = "anamorphic";
        }
        dismiss_xpan_toast(xpan_dw);
        render_one_frame();
        dismiss_xpan_toast(xpan_dw);
        render_one_frame();
        char cid[64]; snprintf(cid, sizeof(cid), "sfx_m%02u_lcd", m);
        record_capture(cid, "stills_fx", sfx_names[m], sc, 2, 0, 0, 1, armed_ok, sfx_dw[97]);
    }

    /* Gallery Frame & Anamorphic 1.6x on 1024x768 EVF (fmt=1) + ABGR8888 (fmt=2) Gallery & Ghost */
    set_fb_config(1024U, 768U, 1U);
    set_screen_state(2U, 1U, 0U, 0U, 0);
    leaf_commit(LEAF_STILLS_FX, 8, sfx_aliases[8]);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("sfx_m08_gallery_evf", "stills_fx_evf", "Gallery Frame (1024x768 EVF)", "portrait", 2, 1, 0, 1, 8, 0);

    set_fb_config(1024U, 768U, 2U);
    set_screen_state(2U, 1U, 0U, 0U, 0);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("sfx_m08_gallery_abgr8888", "stills_fx_abgr8888", "Gallery Frame (EVF ABGR8888)", "portrait", 2, 1, 0, 1, 8, 0);

    set_fb_config(640U, 480U, 2U);
    set_screen_state(2U, 0U, 0U, 1U, 0);
    leaf_commit(LEAF_STILLS_FX, 4, sfx_aliases[4]);
    uint32_t de_abgr_ok = (uint32_t)arm_stills_fx_with_jpeg("/scenes/f1_portrait.jpg");
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("sfx_m04_ghost_abgr8888", "stills_fx_abgr8888", "Double Exp Ghost (LCD ABGR8888)", "portrait", 2, 0, 0, 1, de_abgr_ok, sfx_dw[97]);

    set_fb_config(1024U, 768U, 1U);
    set_screen_state(2U, 1U, 0U, 0U, 0);
    leaf_commit(LEAF_STILLS_FX, 6, sfx_aliases[6]);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("sfx_m06_ana16_evf", "stills_fx_evf", "Anamorphic 1.6x (1024x768 EVF)", "anamorphic", 2, 1, 0, 1, 6, 0);

    /* COMPLETE Ver. 2.01 DISP = No Disp. Info Checks:
     * A. 35mm 800T Grain + Micro-Status Pill MUST HIDE (0 px!) across sid=9/10/11, PRM_disp=1, & legacy sid=2/4 */
    leaf_commit(LEAF_STILLS_FX, 3, sfx_aliases[3]);

    set_fb_config(640U, 480U, 1U);
    set_screen_state(2U, 9U, 0U, 1U, 0); /* sid=9 scr7151_0002_lcd */
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("disp_sid9_scr7151_lcd", "disp_verify", "DISP sid=9 (scr7151_0002_lcd)", "portrait", 2, 9, 0, 1, 0, 0);

    set_fb_config(1024U, 768U, 1U);
    set_screen_state(2U, 10U, 0U, 0U, 0); /* sid=10 scr7151_0002_evf */
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("disp_sid10_scr7151_evf", "disp_verify", "DISP sid=10 (scr7151_0002_evf)", "portrait", 2, 10, 0, 1, 0, 0);

    set_fb_config(640U, 480U, 1U);
    set_screen_state(2U, 11U, 0U, 1U, 0); /* sid=11 scr7151_0002_classical */
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("disp_sid11_scr7151_classical", "disp_verify", "DISP sid=11 (scr7151_classical)", "portrait", 2, 11, 0, 1, 0, 0);

    /* PRM_disp_mode_* == 1 (NO_INFO) on sid=0 LCD (fmt=1) and sid=1 EVF (fmt=2 ABGR8888) */
    set_fb_config(640U, 480U, 1U);
    set_screen_state(2U, 0U, 0U, 1U, 0);
    set_prm_disp_modes(1U, 0U, 0U, 0U);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("disp_prm_no_info_lcd", "disp_verify", "DISP PRM_disp=NO_INFO (LCD)", "portrait", 2, 0, 0, 1, 1, 0);
    set_prm_disp_modes(0U, 0U, 0U, 0U);

    set_fb_config(1024U, 768U, 2U);
    set_screen_state(2U, 1U, 0U, 0U, 0);
    set_prm_disp_modes(0U, 0U, 1U, 0U);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("disp_prm_no_info_evf", "disp_verify", "DISP PRM_disp=NO_INFO (EVF fmt=2)", "portrait", 2, 1, 0, 1, 1, 0);
    set_prm_disp_modes(0U, 0U, 0U, 0U);

    /* Legacy sid=2 LCD & sid=4 EVF compatibility */
    set_fb_config(640U, 480U, 1U);
    set_screen_state(2U, 2U, 0U, 1U, 0);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("disp_sid2_grain_hide", "disp_verify", "DISP sid=2: Grain+Pill Hidden", "portrait", 2, 2, 0, 1, xpan_dw[152/4], 0);

    set_fb_config(1024U, 768U, 1U);
    set_screen_state(2U, 4U, 0U, 0U, 0);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("disp_sid4_grain_hide", "disp_verify", "DISP sid=4 EVF: Grain+Pill Hidden", "portrait", 2, 4, 0, 1, 0, 0);

    /* B. Gallery Frame on REAL Ver. 2.01 DISP=NO_INFO (sid=9 LCD & sid=10 EVF) + legacy sid=2: PRESERVE Gallery, HIDE Pill! */
    set_fb_config(640U, 480U, 1U);
    set_screen_state(2U, 9U, 0U, 1U, 0);
    leaf_commit(LEAF_STILLS_FX, 8, sfx_aliases[8]);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("disp_sid9_gallery_keep", "disp_verify", "DISP sid=9: Gallery Kept, Pill Off", "portrait", 2, 9, 0, 1, 0, 0);

    set_fb_config(1024U, 768U, 1U);
    set_screen_state(2U, 10U, 0U, 0U, 0);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("disp_sid10_gallery_keep_evf", "disp_verify", "DISP sid=10 EVF: Gallery Kept", "portrait", 2, 10, 0, 1, 0, 0);

    set_fb_config(640U, 480U, 1U);
    set_screen_state(2U, 2U, 0U, 1U, 0);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("disp_sid2_gallery_keep", "disp_verify", "DISP sid=2: Gallery Kept, Pill Off", "portrait", 2, 2, 0, 1, 0, 0);

    /* C. Armed Double Exposure Onion-Skin Ghost on REAL Ver. 2.01 sid=9 & legacy sid=2: PRESERVE Ghost, HIDE Pill! */
    leaf_commit(LEAF_STILLS_FX, 4, sfx_aliases[4]);
    uint32_t de_disp_ok = (uint32_t)arm_stills_fx_with_jpeg("/scenes/f1_portrait.jpg");
    set_screen_state(2U, 9U, 0U, 1U, 0);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("disp_sid9_ghost_keep", "disp_verify", "DISP sid=9: Ghost Kept, Pill Off", "portrait", 2, 9, 0, 1, de_disp_ok, sfx_dw[97]);

    set_screen_state(2U, 2U, 0U, 1U, 0);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("disp_sid2_ghost_keep", "disp_verify", "DISP sid=2: Ghost Kept, Pill Off", "portrait", 2, 2, 0, 1, de_disp_ok, sfx_dw[97]);

    /* Switch SFX OFF & verify 2-FB Clean Wipe (consume the SFX OFF toast trigger first, then verify BOTH FBs!) */
    set_screen_state(2U, 0U, 0U, 1U, 0);
    leaf_commit(LEAF_STILLS_FX, 0, sfx_aliases[0]);
    render_one_frame();          /* consumes sfx_ok transition */
    dismiss_xpan_toast(xpan_dw); /* dismisses toast & arms 2-FB clear_ticks=2 */
    render_one_frame();          /* wipes fb A */
    uint32_t wipe_sfx_fb0 = count_non_hud_pixels(g_fb_mem[g_last_swapped_fb], g_fb_w, g_fb_h, g_fb_fmt);
    render_one_frame();          /* wipes fb B */
    uint32_t wipe_sfx_fb1 = count_non_hud_pixels(g_fb_mem[g_last_swapped_fb], g_fb_w, g_fb_h, g_fb_fmt);
    record_capture("sfx_off_wipe", "stills_fx_verify", "SFX Off (2-FB Clean Wipe)", "portrait", 2, 0, 0, 1, wipe_sfx_fb0, wipe_sfx_fb1);

    /* ====================================================================
     * SUITE 4: FOCUS RACK A-B HUD (ALL 5 STATES + ABGR8888) + PILL + TOASTS
     * ==================================================================== */
    set_fb_config(640U, 480U, 1U);
    set_screen_state(3U, 0U, 0U, 1U, 0); /* Movie LiveView LCD */
    g_hud_enabled = 1U;

    /* State 1: A Set (real focus_commit(2510) @ lens pos 1200; row 0 = 2509 Off/Standby) */
    g_sim_lens_pos = 1200U;
    leaf_commit(LEAF_FOCUS_RACK, 1, 2510);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("focus_02_a_set", "focus_hud", "Focus Rack: A Set", "portrait", 3, 0, 0, 1, fcrk_dw[64], fcrk_dw[66]);

    /* State 2: A+B Ready (real focus_commit(2511) @ lens pos 4800; LCD fmt=1 AND EVF ABGR8888 fmt=2!) */
    g_sim_lens_pos = 4800U;
    leaf_commit(LEAF_FOCUS_RACK, 2, 2511);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("focus_03_ab_ready", "focus_hud", "Focus Rack: A+B Ready", "portrait", 3, 0, 0, 1, fcrk_dw[64], fcrk_dw[66]);

    set_fb_config(1024U, 768U, 2U);
    set_screen_state(3U, 1U, 0U, 0U, 0);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("focus_03_ab_ready_abgr8888", "focus_hud_abgr8888", "Focus Rack: A+B (EVF ABGR8888)", "portrait", 3, 1, 0, 1, fcrk_dw[64], fcrk_dw[66]);

    set_fb_config(640U, 480U, 1U);
    set_screen_state(3U, 0U, 0U, 1U, 0);

    /* State 3: Armed (deferred Menu-exit trigger: commit Rack while Menu 0x2e1 is open!) */
    set_screen_state(3U, 0x2e1U, 0U, 1U, 1); /* Menu open */
    leaf_commit(LEAF_FOCUS_RACK, 3, 2512);   /* Arms deferred [ARMED] EXIT MENU -> RACK! */
    /* Snapshot HUD right when LiveView first appears (within 120ms settle window) */
    set_screen_state(3U, 0U, 0U, 1U, 0);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("focus_01_armed", "focus_hud", "Focus Rack: Armed (Deferred)", "portrait", 3, 0, 0, 1, fcrk_dw[64], fcrk_dw[60]);
    /* Stop deferred worker cleanly */
    leaf_commit(LEAF_FOCUS_RACK, 10, 2519);
    msleep(80U);

    /* State 4: Racking 50% (real focus_worker_main servo held cleanly at midpoint 3000 between 1200 and 4800!) */
    g_sim_lens_pos = 1200U;
    g_sim_lens_hold_target = 3000U; /* exact 50% between 1200 and 4800 */
    g_sim_lens_hold_mid = 1U;
    leaf_commit(LEAF_FOCUS_RACK, 5, 2514); /* Speed Fast 1.0s */
    leaf_commit(LEAF_FOCUS_RACK, 3, 2512); /* Start Rack A->B! */
    /* Wait until real worker updates hud_prog_pct == 50 (or close to 50) */
    for (int w = 0; w < 200; w++) {
        uint32_t pct = __atomic_load_n(&fcrk_dw[66], __ATOMIC_ACQUIRE);
        if (pct >= 45U && pct <= 55U) break;
        msleep(10U);
    }
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    uint32_t rack_pct = fcrk_dw[66];
    record_capture("focus_04_racking_50", "focus_hud", "Focus Rack: Racking 50%", "portrait", 3, 0, 0, 1, fcrk_dw[64], rack_pct);

    /* Cancel active rack cleanly & wait for worker exit */
    g_sim_lens_hold_mid = 0U;
    leaf_commit(LEAF_FOCUS_RACK, 10, 2519);
    for (int w = 0; w < 100; w++) {
        if (__atomic_load_n(&fcrk_dw[8], __ATOMIC_ACQUIRE) == 0U) break;
        msleep(10U);
    }

    /* State 5: 1:1 Punch-In ON (real focus_commit(2513) -> PID 0x3019!) */
    leaf_commit(LEAF_FOCUS_RACK, 11, 2520); /* Clear A/B */
    leaf_commit(LEAF_FOCUS_RACK, 4, 2513);  /* 1:1 Punch-In ON */
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("focus_05_punch_in", "focus_hud", "Focus Rack: 1:1 Punch-In ON", "portrait", 3, 0, 0, 1, fcrk_dw[64], g_sim_mag_mode);

    /* Also capture Focus Rack HUD on 1024x768 EVF! */
    set_fb_config(1024U, 768U, 1U);
    set_screen_state(3U, 1U, 0U, 0U, 0);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("focus_05_punch_in_evf", "focus_hud_evf", "Focus Rack: Punch-In (EVF)", "portrait", 3, 1, 0, 1, fcrk_dw[64], g_sim_mag_mode);

    /* Turn Punch-In OFF cleanly */
    leaf_commit(LEAF_FOCUS_RACK, 4, 2513);
    dismiss_xpan_toast(xpan_dw);
    set_fb_config(640U, 480U, 1U);
    set_screen_state(3U, 0U, 0U, 1U, 0);
    render_one_frame(); render_one_frame();

    /* Micro-Status Pill: Scope Peer Discovery ('SCOP' page-0 e_avail=0x50 -> 'WF' pill tag!) */
    load_uyvy_scene("/scenes/colorchecker_l0.uyvy", 640, 360, "/scenes/colorchecker_l1.uyvy", 320, 180);
    set_cp_og_dsq(0U, 0U);
    set_screen_state(3U, 0U, 0U, 1U, 0);
    render_scope_mode(sc_dw, 1, scope_aliases[1]);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("pill_scope_wf_discovery", "hud_pill", "Scope Peer Discovery: WF Pill", "colorchecker", 3, 0, 0, 1, sc_dw[6], 0);
    /* Turn off Waveform so Micro-Status Pill & Toast measurements are 100% isolated! */
    render_scope_mode(sc_dw, 0, scope_aliases[0]);

    /* Film Roll KODAK Micro-Status Pill (Movie STBY & Movie REC on LCD & EVF) */
    film_dw[3] = 2U; /* last = Kodak/Cine 6 */
    film_dw[10] = 2U; /* ok_cnt */
    film_dw[14] = 2U; /* cur_roll = 2 */
    set_screen_state(3U, 0U, 0U, 1U, 0); /* Movie STBY */
    render_one_frame(); dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("pill_movie_stby_lcd", "hud_pill", "Micro-Status Pill (Movie STBY LCD)", "colorchecker", 3, 0, 0, 1, 0, 0);

    set_screen_state(3U, 0U, 2U, 1U, 0); /* Movie REC (rec_status=2) */
    dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("pill_movie_rec_lcd", "hud_pill", "Micro-Status Pill (Movie REC LCD)", "colorchecker", 3, 0, 2, 1, 0, 0);

    /* ISOLATED Cinema Toast Banner: Slide-In (t=45ms) & Steady Hold (t=265ms) in fmt=1 + Hold in ABGR8888 fmt=2 */
    film_dw[3] = 0U; film_dw[14] = 0U;
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    leaf_commit(LEAF_FOCUS_RACK, 6, 2515); /* triggers "RACK SPEED * MED 2.5S" toast cleanly! */
    render_one_frame(); /* arms toast_start_ms = now */
    msleep(45U);        /* entrance slide: MUST stay strictly y >= 46 (0 px STBY/REC collision!) */
    render_one_frame();
    record_capture("toast_slide_in_lcd", "hud_toast", "Cinema Toast Slide-In (t=45ms LCD)", "colorchecker", 3, 0, 2, 1, 0, 0);
    msleep(220U);
    render_one_frame(); /* steady hold (y0 = 46, clear of y=4..44!) */
    record_capture("toast_hold_lcd", "hud_toast", "Cinema Toast Hold (t=265ms LCD)", "colorchecker", 3, 0, 2, 1, 0, 0);
    dismiss_xpan_toast(xpan_dw);

    set_fb_config(640U, 480U, 2U);
    set_screen_state(3U, 0U, 2U, 1U, 0);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    leaf_commit(LEAF_FOCUS_RACK, 7, 2516); /* triggers "RACK SPEED * SLOW 4.5S" toast in ABGR8888! */
    render_one_frame();
    msleep(250U);
    render_one_frame();
    record_capture("toast_hold_abgr8888", "hud_toast_abgr8888", "Cinema Toast Hold (LCD ABGR8888)", "colorchecker", 3, 0, 2, 1, 0, 0);
    dismiss_xpan_toast(xpan_dw);
    /* Disarm Wave 19 F-05 Focus Rack lv_armed triggered by speed picks (2515/2516) before isolated Pill/Telemetry suites */
    leaf_commit(LEAF_FOCUS_RACK, 11, 2520); /* Clear A/B + lv_armed=0 */
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();

    /* Micro-Status Pill on 1024x768 EVF in Movie REC (y=84 clearance!) */
    film_dw[3] = 2U; film_dw[10] = 3U; film_dw[14] = 2U;
    set_fb_config(1024U, 768U, 1U);
    set_screen_state(3U, 1U, 2U, 0U, 0);
    render_one_frame(); dismiss_xpan_toast(xpan_dw);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("pill_movie_rec_evf", "hud_pill", "Micro-Status Pill (Movie REC EVF)", "colorchecker", 3, 1, 2, 1, 0, 0);
    film_dw[3] = 0U; film_dw[14] = 0U;

    /* ====================================================================
     * SUITE 5: WAVE 19 CINEMA TELEMETRY PRO (OPTICS / THERMAL / BATTERY)
     *          Normal Cyan, Thermal >=63C Warn, Battery <6.8V Warn, ABGR8888,
     *          0-px DISP=NO_INFO (sid=9/10 & PRM), & 0-px Astro Night Red Suppression!
     * ==================================================================== */
    set_prm_disp_modes(0U, 0U, 0U, 0U);
    set_cinema_telemetry(0U, 0U, 0U, 0, 0, 0, 0U, 0U);
    set_fb_config(640U, 480U, 1U);
    set_screen_state(3U, 0U, 0U, 1U, 0);
    g_hud_enabled = 1U;
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("telem_zero_silent_lcd", "telemetry", "Telemetry Zero-BSS Silent (0 px)", "portrait", 3, 0, 0, 1, 0, 0);

    /* 5A. Live Normal Telemetry: 35mm (raw 350) f/1.4 (raw 140) 1.8m (FF CoC 30um -> 1.8M[1.7-1.9]), 42C, 7.8V -> CYAN accent! */
    set_cinema_telemetry(350U, 140U, 0U, 1800, 42, 38, 0U, 7800U);
    set_fb_config(640U, 480U, 1U);
    set_screen_state(3U, 0U, 0U, 1U, 0);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("telem_normal_lcd", "telemetry", "Telemetry: 35mm f/1.4 1.8m 42C 7.8V", "portrait", 3, 0, 0, 1, 42, 7800);

    /* 5B. Live Normal Telemetry on 1024x768 EVF in ABGR8888 (fmt=2) during Movie REC */
    set_fb_config(1024U, 768U, 2U);
    set_screen_state(3U, 1U, 2U, 0U, 0);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("telem_normal_evf_abgr8888", "telemetry_abgr8888", "Telemetry EVF ABGR8888 (42C 7.8V)", "portrait", 3, 1, 2, 1, 42, 7800);

    /* 5C. Thermal Warning (>=63C -> 64C, normal 7.8V) -> CRIMSON XPAN_ACCENT_WARN! */
    set_cinema_telemetry(350U, 140U, 0U, 1800, 64, 58, 0U, 7800U);
    set_fb_config(640U, 480U, 1U);
    set_screen_state(3U, 0U, 2U, 1U, 0);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("telem_warn_thermal_lcd", "telemetry", "Telemetry WARN: Thermal 64C (>=63C)", "portrait", 3, 0, 2, 1, 64, 7800);

    /* 5D. Low-Battery Warning (<6.8V -> 6.5V, normal 42C) -> CRIMSON XPAN_ACCENT_WARN! */
    set_cinema_telemetry(350U, 140U, 0U, 1800, 42, 38, 0U, 6500U);
    set_fb_config(640U, 480U, 1U);
    set_screen_state(3U, 0U, 2U, 1U, 0);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("telem_warn_battery_lcd", "telemetry", "Telemetry WARN: Battery 6.5V (<6.8V)", "portrait", 3, 0, 2, 1, 42, 6500);

    /* 5E. Combined Thermal+Battery Warning on 1024x768 EVF in ABGR8888 (fmt=2) */
    set_cinema_telemetry(350U, 140U, 0U, 1800, 65, 60, 1U, 6600U);
    set_fb_config(1024U, 768U, 2U);
    set_screen_state(3U, 1U, 2U, 0U, 0);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("telem_warn_evf_abgr8888", "telemetry_abgr8888", "Telemetry WARN EVF ABGR8888 (65C 6.6V)", "portrait", 3, 1, 2, 1, 65, 6600);

    /* 5F. DISP=NO_INFO MUST suppress Telemetry Pro to 0 px across sid=9 LCD, sid=10 EVF, & PRM_disp_movie_mon=1! */
    set_fb_config(640U, 480U, 1U);
    set_screen_state(3U, 9U, 2U, 1U, 0);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("telem_disp_sid9_suppress_lcd", "telemetry_verify", "Telemetry DISP sid=9: 0 px", "portrait", 3, 9, 2, 1, 65, 6600);

    set_fb_config(1024U, 768U, 1U);
    set_screen_state(3U, 10U, 2U, 0U, 0);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("telem_disp_sid10_suppress_evf", "telemetry_verify", "Telemetry DISP sid=10 EVF: 0 px", "portrait", 3, 10, 2, 1, 65, 6600);

    set_fb_config(640U, 480U, 1U);
    set_screen_state(3U, 0U, 2U, 1U, 0);
    set_prm_disp_modes(0U, 1U, 0U, 0U);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("telem_disp_prm_suppress_lcd", "telemetry_verify", "Telemetry PRM_disp=NO_INFO: 0 px", "portrait", 3, 0, 2, 1, 1, 0);
    set_prm_disp_modes(0U, 0U, 0U, 0U);

    /* 5G. Astro Night Red MUST suppress Telemetry Pro (even in WARNING state + Film Roll KODAK active) to 0 G/B px! */
    load_uyvy_scene("/scenes/starfield_l0.uyvy", 640, 426, "/scenes/starfield_l1.uyvy", 320, 213);
    set_cp_og_dsq(0x4f470001U, 0U);
    film_dw[3] = 2U; film_dw[14] = 2U;
    set_fb_config(640U, 480U, 1U);
    set_screen_state(3U, 0U, 0U, 1U, 0);
    g_hud_enabled = 1U;
    int ok_tast = render_scope_mode(sc_dw, 10, scope_aliases[10]);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("telem_astro_red_suppress_lcd", "telemetry_verify", "Telemetry + Astro Red: Pill Suppressed", "starfield", 3, 0, 0, 1, (uint32_t)ok_tast, 0);

    g_hud_enabled = 0U;
    render_one_frame();
    record_capture("telem_astro_red_suppress_clean", "telemetry_verify", "Telemetry + Astro Red Clean (G=B=0)", "starfield", 3, 0, 0, 0, (uint32_t)ok_tast, 0);
    g_hud_enabled = 1U;

    /* 5H. Full Real-World Cinema Stack: KODAK + WF + Live Telemetry (35mm/350 f/1.4/140 1.8m 42C 7.8V) in Movie REC */
    load_uyvy_scene("/scenes/colorchecker_l0.uyvy", 640, 360, "/scenes/colorchecker_l1.uyvy", 320, 180);
    set_cp_og_dsq(0U, 0U);
    set_cinema_telemetry(350U, 140U, 0U, 1800, 42, 38, 0U, 7800U);
    set_screen_state(3U, 0U, 2U, 1U, 0);
    int ok_twf = render_scope_mode(sc_dw, 1, scope_aliases[1]);
    dismiss_xpan_toast(xpan_dw);
    render_one_frame();
    record_capture("telem_stack_wf_lcd", "telemetry", "Full Cinema HUD: KODAK+WF+Optics+42C", "colorchecker", 3, 0, 2, 1, (uint32_t)ok_twf, 0);

    /* 5I. Cross-Mod Audit: Wave 19 Focus Rack Armed (F-05 lv_armed=1) on Astro Night Red & DISP=NO_INFO! */
    load_uyvy_scene("/scenes/starfield_l0.uyvy", 640, 426, "/scenes/starfield_l1.uyvy", 320, 213);
    set_cp_og_dsq(0x4f470001U, 0U);
    set_cinema_telemetry(0U, 0U, 0U, 0, 0, 0, 0U, 0U);
    film_dw[3] = 0U; film_dw[14] = 0U;
    set_fb_config(640U, 480U, 1U);
    set_screen_state(3U, 0U, 0U, 1U, 0);
    leaf_commit(LEAF_FOCUS_RACK, 6, 2515); /* Arms Wave 19 F-05 lv_armed=1 persistent HUD pill */
    int ok_af = render_scope_mode(sc_dw, 10, scope_aliases[10]);
    dismiss_xpan_toast(xpan_dw);
    g_hud_enabled = 0U;
    render_one_frame();
    record_capture("astro_fcrk_armed_clean", "telemetry_verify", "Astro Night Red + Focus Rack Armed", "starfield", 3, 0, 0, 0, (uint32_t)ok_af, fcrk_dw[64]);
    g_hud_enabled = 1U;

    /* Idle lv_armed=1 Focus Rack pill on DISP=NO_INFO (sid=9) MUST suppress to 0 px! */
    render_scope_mode(sc_dw, 0, scope_aliases[0]);
    set_screen_state(3U, 9U, 0U, 1U, 0);
    render_one_frame(); dismiss_xpan_toast(xpan_dw); render_one_frame();
    record_capture("disp_sid9_fcrk_idle_suppress", "telemetry_verify", "DISP sid=9 + Idle Focus Rack: 0 px", "portrait", 3, 9, 0, 1, fcrk_dw[64], fcrk_dw[66]);
    leaf_commit(LEAF_FOCUS_RACK, 11, 2520); /* Disarm Focus Rack cleanly */

    /* Clean up telemetry & Film Roll, then shut down workers cleanly */
    set_cinema_telemetry(0U, 0U, 0U, 0, 0, 0, 0U, 0U);
    set_prm_disp_modes(0U, 0U, 0U, 0U);
    film_dw[3] = 0U; film_dw[14] = 0U;
    leaf_commit(LEAF_SCOPE_OSD, 0, scope_aliases[0]);
    sc_dw[7]   = 1U; /* shutdown = 1 */
    fcrk_dw[7] = 1U;
    for (int w = 0; w < 100; w++) {
        if (__atomic_load_n(&sc_dw[8], __ATOMIC_ACQUIRE) == 0U &&
            __atomic_load_n(&fcrk_dw[8], __ATOMIC_ACQUIRE) == 0U) break;
        msleep(10U);
    }

    double elapsed = now_ms() - t0;
    fprintf(g_manifest, "\n  ],\n  \"total_guest_ms\": %.2f,\n  \"preswap_count\": %u\n}\n", elapsed, g_preswap_count);
    fclose(g_manifest);
    close(g_devmem_fd);
    return 0;
}
