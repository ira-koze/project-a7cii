/*
 * test_sq240p_menu_v1.c -- Host + QEMU AArch64 unit tests for Wave 54.4 sq240p_menu_c2_v1
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#define SQ2M_INLINE_HOST_POOL 1
typedef unsigned long long u64;
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

#define SQ2M_LEAF_SID 0x05F8u
#define SQ2M_NLABELS  3u
static const u32 SQ2M_ALIASES[2] = { 1094u, 1095u };

#include "sq240p_menu_block.c"

struct sq2m_data g_sq2m_host_data;
static u32 g_sysmode = 2u;
static u32 g_rec_stat = 0u;
static u32 g_shoot_mode = 12u; /* Normal Movie P */
static u32 g_uvc = 0u;
static int g_lock_owned = 1;
static int g_lock_depth = 0;
static int g_exit_rec_cnt = 0;
static int g_still_ee_cnt = 0;
static int g_movie_ee_cnt = 0;
static int g_enter_rec_cnt = 0;
static u32 g_enter_rec_sm = 0u;
static u32 g_cp_sentinel = SQ2M_CP_SENTINEL;
static u32 g_cp_enable = 0u;
static u32 g_cp_cfg = SQ2M_CP_CFG_EXPECT;
static u32 g_cp_force_err = SQ2M_ERR_OK;
static u32 g_lm_word = 0u;
static int g_lm_present = 1;
static int g_notify_cnt = 0;
static char g_last_toast[64];

u32 host_read_sysmode(void) { return g_sysmode; }
u32 host_read_rec_status(void) { return g_rec_stat; }
u32 host_read_shoot_mode(void) { return g_shoot_mode; }
u32 host_read_uvc_mode(void) { return g_uvc; }
int host_model_lock_owned(void) { return g_lock_owned; }
void host_release_model_mutex(void) { g_lock_depth--; }
void host_restraint_model_mutex(void) { g_lock_depth++; }
u32 host_get_img_req_id(void) { return 77u; }
void host_img_set_still_ee(u32 req_id, u32 *out_err) { (void)req_id; g_still_ee_cnt++; *out_err = 0u; }
void host_img_set_movie_ee(u32 req_id, u32 *out_err) { (void)req_id; g_movie_ee_cnt++; *out_err = 0u; }
void host_mpr_exit_rec(u32 *out_err) { g_exit_rec_cnt++; *out_err = 0u; }
void host_mpr_enter_rec(u32 sm, u32 *out_err) { g_enter_rec_cnt++; g_enter_rec_sm = sm; *out_err = 0u; }
volatile u32 *host_lm_reg_ptr(void) { return g_lm_present ? &g_lm_word : 0; }
void host_post_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)prio; (void)accent; (void)dur_ms;
    strncpy(g_last_toast, msg, sizeof(g_last_toast) - 1);
    g_last_toast[sizeof(g_last_toast) - 1] = '\0';
}
void host_notify_sid(void) { g_notify_cnt++; }
void host_ensure_labels(void) {}

u32 host_cp_rw_enable(u32 write_val, u32 do_write, u32 *out_en) {
    if (g_cp_force_err != SQ2M_ERR_OK) return g_cp_force_err;
    if (out_en) *out_en = g_cp_enable;
    if (g_cp_sentinel != SQ2M_CP_SENTINEL || g_cp_cfg != SQ2M_CP_CFG_EXPECT) return SQ2M_ERR_NO_DRV;
    if (do_write) {
        g_cp_enable = write_val;
        if (out_en) *out_en = g_cp_enable;
    }
    return SQ2M_ERR_OK;
}

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { g_pass++; } else { g_fail++; printf("FAIL: %s\n", msg); } } while (0)

static void reset_env(void) {
    memset(&g_sq2m_host_data, 0, sizeof(g_sq2m_host_data));
    g_sysmode = 2u; g_rec_stat = 0u; g_shoot_mode = 12u; g_uvc = 0u;
    g_lock_owned = 1; g_lock_depth = 0;
    g_exit_rec_cnt = g_still_ee_cnt = g_movie_ee_cnt = g_enter_rec_cnt = 0;
    g_enter_rec_sm = 0u;
    g_cp_sentinel = SQ2M_CP_SENTINEL; g_cp_enable = 0u; g_cp_cfg = SQ2M_CP_CFG_EXPECT;
    g_cp_force_err = SQ2M_ERR_OK; g_lm_word = 0u; g_lm_present = 1;
    g_notify_cnt = 0; g_last_toast[0] = '\0';
}

int main(void) {
    /* 1. Default OFF + lock-free get + avail */
    reset_env();
    CHECK(sq2m_avail() == 0, "avail==0 (enabled) in Stills");
    CHECK(sq2m_get() == 0u, "default get == 0 (Off)");
    sq2m_set(1u);
    CHECK(sq2m_get() == 1u, "staged get == 1 (On)");

    /* 2. Stills OFF -> ON -> OFF (0 Movie quiesce calls) */
    CHECK(sq2m_commit(1095u) == 1u, "Stills commit ON");
    CHECK(g_cp_enable == SQ2M_REG_ON && g_lm_word == SQ2M_REG_ON, "CP + libmpr synced ON");
    CHECK(g_cp_sentinel == SQ2M_CP_SENTINEL, "CP sentinel 0x00117000 untouched");
    CHECK(g_exit_rec_cnt == 0 && g_still_ee_cnt == 0, "no movie quiesce in Stills");
    CHECK(sq2m_get() == 1u && g_notify_cnt == 1, "cur_mode=1 + notify");
    CHECK(strstr(g_last_toast, "ON") != NULL, "ON toast sent");

    CHECK(sq2m_commit(1094u) == 1u, "Stills commit OFF");
    CHECK(g_cp_enable == SQ2M_REG_OFF && g_lm_word == SQ2M_REG_OFF, "CP + libmpr synced OFF");
    CHECK(sq2m_get() == 0u, "cur_mode=0");

    /* 3. Live Normal Movie (sm=3, shoot_mode=12) OFF -> ON with quiesce/restart & mutex balanced */
    reset_env();
    g_sysmode = 3u; g_shoot_mode = 12u;
    CHECK(sq2m_commit(1095u) == 1u, "Normal Movie commit ON");
    CHECK(g_exit_rec_cnt == 1 && g_still_ee_cnt == 1 && g_movie_ee_cnt == 1 && g_enter_rec_cnt == 1, "full quiesce/restart");
    CHECK(g_lock_depth == 0 && g_enter_rec_sm == 12u, "mutex balanced & shoot_mode=12 preserved");
    CHECK(g_cp_enable == SQ2M_REG_ON && g_lm_word == SQ2M_REG_ON, "Movie CP + libmpr ON");

    /* 4. Live S&Q Mode (sm=3, shoot_mode=17..21, 28) OFF -> ON -> OFF */
    reset_env();
    g_sysmode = 3u; g_shoot_mode = 20u; /* S&Q M */
    CHECK(sq2m_commit(1095u) == 1u, "S&Q commit ON");
    CHECK(g_enter_rec_cnt == 1 && g_enter_rec_sm == 20u && g_lock_depth == 0, "S&Q restart preserves shoot_mode=20");
    CHECK(g_cp_enable == SQ2M_REG_ON && g_lm_word == SQ2M_REG_ON, "S&Q CP + libmpr ON");
    CHECK(sq2m_commit(1094u) == 1u, "S&Q commit OFF");
    CHECK(g_cp_enable == SQ2M_REG_OFF && g_lm_word == SQ2M_REG_OFF, "S&Q CP + libmpr OFF");

    /* 5. Time-Lapse (shoot_mode=22) rejected safely with 0 writes */
    reset_env();
    g_sysmode = 3u; g_shoot_mode = 22u;
    CHECK(sq2m_commit(1095u) == 0u && g_sq2m_host_data.err == SQ2M_ERR_BAD_MODE, "Time-Lapse rejected");
    CHECK(g_cp_enable == 0u && g_lm_word == 0u, "Time-Lapse 0 writes");

    /* 6. Active REC rejected safely */
    reset_env();
    g_rec_stat = 1u;
    CHECK(sq2m_avail() == 1, "avail==1 (greyed out) during REC");
    CHECK(sq2m_commit(1095u) == 0u && g_sq2m_host_data.err == SQ2M_ERR_REC_ACTIVE, "REC active rejected");

    /* 7. UVC active rejected */
    reset_env();
    g_uvc = 1u;
    CHECK(sq2m_commit(1095u) == 0u && g_sq2m_host_data.err == SQ2M_ERR_UVC_ACTIVE, "UVC rejected");

    /* 8. Missing sq240p_cp driver or peer driver (ff60p / low_rs) fails closed with 0 writes */
    reset_env();
    g_cp_sentinel = 0x46460000u; /* Flagship ff60p_2f */
    CHECK(sq2m_commit(1095u) == 0u && g_sq2m_host_data.err == SQ2M_ERR_NO_DRV, "ff60p sentinel rejected");
    CHECK(g_cp_enable == 0u && g_lm_word == 0u, "0 writes on ff60p sentinel");

    reset_env();
    g_cp_sentinel = 0x4C525330u; /* low_rs 'LRS0' */
    CHECK(sq2m_commit(1095u) == 0u && g_sq2m_host_data.err == SQ2M_ERR_NO_DRV, "low_rs sentinel rejected");

    reset_env();
    g_cp_cfg = 0x01020304u;
    CHECK(sq2m_commit(1095u) == 0u && g_sq2m_host_data.err == SQ2M_ERR_NO_DRV, "wrong cfg rejected");

    /* 9. Missing libmpr rejected cleanly */
    reset_env();
    g_lm_present = 0;
    CHECK(sq2m_commit(1095u) == 0u && g_sq2m_host_data.err == SQ2M_ERR_NO_LIBMPR, "missing libmpr rejected");
    CHECK(g_cp_enable == 0u, "0 CP writes when libmpr missing");

    /* 10. Invalid alias rejected */
    reset_env();
    CHECK(sq2m_commit(9999u) == 0u && g_sq2m_host_data.err == SQ2M_ERR_BAD_ALIAS, "bad alias rejected");

    /* 11. Put-back restores CP + libmpr cleanly to OFF */
    reset_env();
    CHECK(sq2m_commit(1095u) == 1u, "arm ON before putback");
    CHECK(sq2m_putback() == 1u, "putback succeeds");
    CHECK(g_cp_enable == SQ2M_REG_OFF && g_lm_word == SQ2M_REG_OFF && g_sq2m_host_data.cur_mode == 0u, "putback restores OFF");

    /* 12. Also verify sq240p_file_resolver.c live toggle behavior (OFF=stock 120p, ON=240p/200p, S&Q 1..60fps=stock)! */
#ifdef __aarch64__
    printf("TARGET=AArch64 | test_sq240p_menu_v1: %d passed, %d failed\n", g_pass, g_fail);
#else
    printf("TARGET=Host | test_sq240p_menu_v1: %d passed, %d failed\n", g_pass, g_fail);
#endif
    return g_fail ? 1 : 0;
}
