#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST_TEST 1
#define UXMB_HOST_HOOK 1
struct natv_bus;
extern struct natv_bus g_ff60_natv_bus;
#define NATV_HOST_BUS_PTR (&g_ff60_natv_bus)
#define SCOPE_DMM_YIELD_HOST_HOOK 1

typedef unsigned long long u64;
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

#include "natv_card_bus.h"
struct natv_bus g_ff60_natv_bus;
#include "ff60p_menu_block.c"

static const struct natv_pill *find_ff60_natv_pill(void) {
    for (u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (g_ff60_natv_bus.pills[i].seq != 0u && g_ff60_natv_bus.pills[i].src_id == UX_SRC_FF60)
            return &g_ff60_natv_bus.pills[i];
    }
    return NULL;
}

static struct ux_toast_bus g_uxmb_bus;
static int g_uxmb_enabled = 1;
static struct scope_dmm_yield_ctrl g_sdy_ctrl;
static u32 g_sdy_sleep_cnt = 0u;
static u32 g_cp_rd_fail_once = 0u;

volatile struct scope_dmm_yield_ctrl *sdy_host_discover(sdy_u64 appfw_base) {
    (void)appfw_base;
    return (g_sdy_ctrl.magic == SCOPE_DMM_YIELD_MAGIC) ? &g_sdy_ctrl : NULL;
}
void sdy_host_sleep_2ms(void) {
    g_sdy_sleep_cnt++;
    if (g_sdy_ctrl.dmm_held) {
        g_sdy_ctrl.dmm_held = 0u;
        g_sdy_ctrl.yield_releases++;
    }
}

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return g_uxmb_enabled ? &g_uxmb_bus : NULL;
}

static const struct ux_toast_slot *find_latest_uxmb_slot(void) {
    u32 best_seq = 0u;
    const struct ux_toast_slot *best = NULL;
    for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
        if (g_uxmb_bus.slots[k].seq > best_seq) {
            best_seq = g_uxmb_bus.slots[k].seq;
            best = &g_uxmb_bus.slots[k];
        }
    }
    return best;
}

struct data g_ff60_host_data;
static u32 g_sysmode    = 3u;
static u32 g_rec_stat   = 0u;
static u32 g_shoot_mode = 12u; /* Normal Movie bit 12 in 0x0801f000 */
static u32 g_uvc_mode   = 0u;
static int g_model_lock_owned = 1;
static int g_model_lock_released = 0;
static int g_mpr_enc_open = 0;
static int g_cp_in_movie_ee = 0;
static u32 g_next_req_id = 0x80000001u;
static u32 g_fail_mpr_exit_err = 0u;
static u32 g_fail_set_still_err = 0u;
static u32 g_fail_set_movie_err = 0u;
static u32 g_fail_mpr_enter_err = 0u;
static char g_seq_log[64];
static u32 g_seq_log_n = 0u;
static void seq_push(char c) { if (g_seq_log_n + 1u < sizeof(g_seq_log)) { g_seq_log[g_seq_log_n++] = c; g_seq_log[g_seq_log_n] = '\0'; } }
static u32 g_movie_fmt  = 6u; /* 6=XAVC HS 4K, 7=XAVC S 4K, 9=XAVC S-I 4K */
static u32 g_movie_fps  = 0u; /* 0=60p, 1=50p, 2=30p, 3=25p, 4=24p, 5=120p, 6=100p, 0xff=unknown */
static u32 g_apsc_mode  = 0u; /* 0=OFF, 1=AUTO, 2=ON */
static u32 g_proxy_rec  = 1u; /* 0=ON, 1=OFF */
static u32 g_cp_kind    = 4u;
static u32 g_cp_nprof   = 1u;
static u32 g_cp_reg     = 0x46460000u; /* Gate 2F Default-OFF */
static u32 g_cp_wr_fail = 0u;
static u32 g_rd_cnt     = 0u;
static u32 g_wr_cnt     = 0u;
static u32 g_av_map_cnt = 0u;
static u32 g_notify_cnt = 0u;
static u32 g_toast_cnt  = 0u;
static u32 g_last_toast_acc = 99u;
static char g_last_toast[64];

static u32 g_lm_reg = 0u;
static int g_lm_present = 1;
static u8  g_av_orig[FF60_AV_WIN_LEN];
static u8  g_av_live[FF60_AV_WIN_LEN];

static u16 rd16(const u8 *b, u32 abs_off) {
    u32 r = abs_off - (u32)FF60_AV_WIN_BASE;
    return (u16)b[r] | ((u16)b[r + 1u] << 8);
}
static u32 rd32(const u8 *b, u32 abs_off) {
    u32 r = abs_off - (u32)FF60_AV_WIN_BASE;
    return (u32)b[r] | ((u32)b[r + 1u] << 8) | ((u32)b[r + 2u] << 16) | ((u32)b[r + 3u] << 24);
}

u32 host_read_sysmode(void)    { return g_sysmode; }
u32 host_read_rec_status(void) { return g_rec_stat; }
u32 host_read_shoot_mode(void) { return g_shoot_mode; }
u32 host_read_uvc_mode(void)   { return g_uvc_mode; }
int host_model_lock_owned(void) { return g_model_lock_owned && !g_model_lock_released; }
void host_release_model_mutex(void) {
    assert(g_model_lock_owned && !g_model_lock_released);
    g_model_lock_released = 1;
    seq_push('U');
}
void host_restraint_model_mutex(void) {
    assert(g_model_lock_owned && g_model_lock_released);
    g_model_lock_released = 0;
    seq_push('L');
}
u32 host_get_img_req_id(void) { return g_next_req_id++; }
void host_mpr_exit_rec(u32 *out_err) {
    assert(!g_model_lock_owned || g_model_lock_released);
    seq_push('X');
    if (g_fail_mpr_exit_err) { *out_err = g_fail_mpr_exit_err; return; }
    assert(g_mpr_enc_open == 1);
    g_mpr_enc_open = 0;
    *out_err = 0u;
}
void host_img_set_still_ee(u32 req_id, u32 *out_err) {
    (void)req_id;
    assert(!g_model_lock_owned || g_model_lock_released);
    assert(g_mpr_enc_open == 0);
    seq_push('S');
    if (g_fail_set_still_err) { *out_err = g_fail_set_still_err; return; }
    assert(g_cp_in_movie_ee == 1);
    g_cp_in_movie_ee = 0;
    *out_err = 0u;
}
void host_img_set_movie_ee(u32 req_id, u32 *out_err) {
    (void)req_id;
    assert(!g_model_lock_owned || g_model_lock_released);
    assert(g_mpr_enc_open == 0 && g_cp_in_movie_ee == 0);
    seq_push('M');
    if (g_fail_set_movie_err) { *out_err = g_fail_set_movie_err; return; }
    g_cp_in_movie_ee = 1;
    *out_err = 0u;
}
void host_mpr_enter_rec(u32 shoot_mode, u32 *out_err) {
    assert(!g_model_lock_owned || g_model_lock_released);
    assert(ff60_is_normal_movie_shoot_mode(shoot_mode));
    assert(g_mpr_enc_open == 0);
    seq_push('E');
    if (g_fail_mpr_enter_err) {
        *out_err = g_fail_mpr_enter_err;
        if (ff60_mpr_enter_err_ok(g_fail_mpr_enter_err)) g_mpr_enc_open = 1;
        return;
    }
    g_mpr_enc_open = 1;
    *out_err = 0u;
}
u32 host_read_movie_fmt(void)  { return g_movie_fmt; }
u32 host_read_movie_fps(void)  { return g_movie_fps; }
u32 host_read_apsc_mode(void)  { return g_apsc_mode; }
u32 host_read_proxy_rec(void)  { return g_proxy_rec; }
void host_notify_sid(void)     { g_notify_cnt++; }
void host_ensure_labels(void)  { g_ff60_host_data.label = 1u; }
void host_post_toast(const char *msg, u32 accent, u32 dur_ms) {
    (void)dur_ms;
    g_toast_cnt++;
    g_last_toast_acc = accent;
    strncpy(g_last_toast, msg, sizeof(g_last_toast) - 1u);
    g_last_toast[sizeof(g_last_toast) - 1u] = '\0';
}
volatile u32 *host_lm_reg_ptr(void) { return g_lm_present ? &g_lm_reg : NULL; }
volatile u8  *host_av_map(void)     {
    assert(g_mpr_enc_open == 0 && g_cp_in_movie_ee == 0); /* NEVER mutate av-cam while encoder or MOVIE_EE live! */
    g_av_map_cnt++;
    return g_av_live;
}
void          host_av_unmap(volatile u8 *win) { (void)win; }

u32 host_cp_rw_reg(u32 write_val, u32 do_write, u32 *out_kind, u32 *out_nprof, u32 *out_reg) {
    if (g_sdy_ctrl.magic == SCOPE_DMM_YIELD_MAGIC) {
        assert(g_sdy_ctrl.yield_req >= 1u && g_sdy_ctrl.dmm_held == 0u);
    }
    if (do_write) {
        assert(g_mpr_enc_open == 0 && g_cp_in_movie_ee == 0); /* NEVER mutate CP 0x00117000 while encoder or MOVIE_EE live! */
        if (g_seq_log_n == 0u || g_seq_log[g_seq_log_n - 1u] != 'W') seq_push('W');
        g_wr_cnt++;
    } else {
        g_rd_cnt++;
    }
    if (out_kind)  *out_kind  = g_cp_kind;
    if (out_nprof) *out_nprof = g_cp_nprof;
    if (!do_write && g_cp_rd_fail_once) { g_cp_rd_fail_once = 0u; return FF60_ERR_DMM_ALLOC; }
    if (g_cp_kind == 0u || g_cp_kind > 4u) return FF60_ERR_NO_DRV;
    if (do_write && g_cp_wr_fail) return FF60_ERR_DMA_WR;
    if (do_write && (write_val == FF60_REG_3X2 || write_val == FF60_REG_241) && g_cp_nprof < 3u)
        return FF60_ERR_UNSUP_PROF;
    if (do_write) g_cp_reg = write_val;
    if (out_reg) *out_reg = g_cp_reg;
    return FF60_ERR_OK;
}

static void reset_av(void) {
    memcpy(g_av_live, g_av_orig, sizeof(g_av_live));
    /* Simulate og_multi_file_w15 Pro Bitrate 0x9c already applied on 0x3c581c & 0x3c591c! */
    g_av_live[0x3c581cu + 0x9eu - (u32)FF60_AV_WIN_BASE] = 0x9cu;
    g_av_live[0x3c591cu + 0x9eu - (u32)FF60_AV_WIN_BASE] = 0x9cu;
}

int main(int argc, char **argv) {
    assert(argc >= 2);
    FILE *fp = fopen(argv[1], "rb");
    assert(fp != NULL);
    assert(fread(g_av_orig, 1, sizeof(g_av_orig), fp) == sizeof(g_av_orig));
    fclose(fp);
    reset_av();
    u8 av_ref_baseline[FF60_AV_WIN_LEN];
    memcpy(av_ref_baseline, g_av_live, sizeof(av_ref_baseline));

    /* 0. Default-OFF before any sync AND zero DMA when Playback/Recording */
    memset(&g_ff60_host_data, 0, sizeof(g_ff60_host_data));
    memset(&g_sdy_ctrl, 0, sizeof(g_sdy_ctrl));
    g_sdy_ctrl.magic = SCOPE_DMM_YIELD_MAGIC;
    g_sdy_ctrl.version = SCOPE_DMM_YIELD_VERSION;
    g_sdy_ctrl.dmm_held = 1u;
    g_sysmode = 4u; /* Playback */
    g_cp_kind = 4u; g_cp_nprof = 1u; g_cp_reg = 0x46460000u; g_lm_reg = 0u;
    g_rd_cnt = 0u; g_wr_cnt = 0u; g_av_map_cnt = 0u;
    assert(ff60_get() == 0u);
    assert(ff60_avail() == 1u && g_rd_cnt == 0u && g_ff60_host_data.inited_mode == 0u);
    assert(ff60_cond() == 1u  && g_rd_cnt == 0u && g_ff60_host_data.inited_mode == 0u);
    assert(g_lm_reg == 0u && g_av_map_cnt == 0u && g_sdy_ctrl.yield_req == 0u);

    /* 0b. Transient DMM alloc failure during sync_mode_once() MUST NOT permanently latch inited_mode=1! */
    g_sysmode = 2u;
    g_cp_rd_fail_once = 1u;
    assert(ff60_avail() == 0u);
    assert(g_rd_cnt == 1u && g_ff60_host_data.inited_mode == 0u && g_ff60_host_data.err == FF60_ERR_DMM_ALLOC);
    assert(g_sdy_ctrl.yield_req == 0u && g_sdy_ctrl.yield_releases == 1u && g_sdy_sleep_cnt == 1u);

    /* 0c. Wave 33: S&Q (sm==3, shoot_mode=17) & Playback (sm==4) greyed out & refused with 0 writes + WARN toast;
     *     read-only sync_mode_once() retries and succeeds cleanly in idle sm==3! */
    g_sdy_ctrl.dmm_held = 1u;
    g_sysmode = 3u;
    g_shoot_mode = 17u; /* S&Q Motion (excluded from 0x0801f000!) */
    g_mpr_enc_open = 1;
    g_cp_in_movie_ee = 1;
    assert(ff60_avail() == 1u); /* greyed in S&Q, read-only sync_mode_once() retries and succeeds! */
    assert(g_rd_cnt == 2u && g_wr_cnt == 0u && g_av_map_cnt == 0u && g_ff60_host_data.inited_mode == 1u);
    assert(g_sdy_ctrl.yield_req == 0u && g_sdy_ctrl.yield_releases == 2u);
    assert(ff60_get() == 0u && g_ff60_host_data.cp_reg_val == 0x46460000u && g_lm_reg == 0x46460001u);
    assert(ff60_commit(4738u) == 0u && g_ff60_host_data.err == FF60_ERR_NOT_STILLS);
    assert(ff60_commit(4740u) == 0u && g_ff60_host_data.err == FF60_ERR_NOT_STILLS);
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        assert(s != NULL && strcmp(s->text, "FF 60P * NOT IN S&Q / TL") == 0);
        assert(s->source_id == UX_SRC_FF60 && s->prio == UX_PRIO_WARN && s->accent == UX_ACCENT_WARN);
    }
    g_sysmode = 4u; /* Playback */
    assert(ff60_avail() == 1u);
    assert(ff60_commit(4739u) == 0u && g_ff60_host_data.err == FF60_ERR_NOT_STILLS);
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        assert(s != NULL && strcmp(s->text, "FF 60P * STILLS OR MOVIE ONLY") == 0);
    }
    assert(g_wr_cnt == 0u && g_av_map_cnt == 0u && g_cp_reg == 0x46460000u && g_lm_reg == 0x46460001u);
    assert(memcmp(g_av_live, av_ref_baseline, sizeof(g_av_live)) == 0);
    g_shoot_mode = 12u;
    g_mpr_enc_open = 0;
    g_cp_in_movie_ee = 0;

    /* 1. Enter Stills (sm==2): avail()==0, subsequent avail/cond/get calls MUST NOT do any extra DMA reads! */
    g_sysmode = 2u;
    assert(ff60_avail() == 0u && ff60_cond() == 1u && ff60_get() == 0u);
    assert(g_rd_cnt == 2u && g_wr_cnt == 0u && g_sdy_ctrl.yield_req == 0u);

    /* 2. Switch ON 16:9 -> CP=0x46460001, libmpr=0x46460001, 0 av-cam maps/writes; then Off -> CP=0x46460000 */
    ff60_set(1u);
    assert(ff60_get() == 1u);
    assert(ff60_commit(4739u) == 1u && g_cp_reg == 0x46460001u && g_lm_reg == 0x46460001u && ff60_get() == 1u);
    assert(g_av_map_cnt == 0u);
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        assert(s != NULL && strcmp(s->text, "FF 4K 60P * 16:9 FULL-FRAME") == 0);
        assert(s->source_id == UX_SRC_FF60 && s->prio == UX_PRIO_ACTION && s->accent == UX_ACCENT_CYAN);
        assert(s->flags == (UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG));
    }
    assert(ff60_commit(4738u) == 1u && g_cp_reg == 0x46460000u && g_lm_reg == 0x46460001u && ff60_get() == 0u);
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        assert(g_av_map_cnt == 0u && s != NULL && strcmp(s->text, "FF 4K 60P * OFF") == 0);
        assert(s->source_id == UX_SRC_FF60 && s->prio == UX_PRIO_ACTION && s->accent == UX_ACCENT_SLATE);
    }

    /* 3. nprof=1 refuses 3:2 OG & 2.4:1 WITHOUT mapping/writing av-cam or libmpr! */
    assert(ff60_commit(4739u) == 1u);
    assert(ff60_commit(4740u) == 0u && g_ff60_host_data.err == FF60_ERR_UNSUP_PROF && g_av_map_cnt == 0u);
    assert(ff60_commit(4741u) == 0u && g_ff60_host_data.err == FF60_ERR_UNSUP_PROF && g_av_map_cnt == 0u);
    assert(g_cp_reg == 0x46460001u && g_lm_reg == 0x46460001u && ff60_get() == 1u);

    /* 4. Gate 2F v2 (kind=4, nprof=3): Full round-trip 16:9 -> 3:2 OG -> 2.40:1 -> 3:2 OG -> Off with 24p OG OFF (A0_STOCK)! */
    g_cp_kind = 4u; g_cp_nprof = 3u;
    assert(ff60_commit(4740u) == 1u); /* 3:2 OG (3840x2560, Wave 21.2 2CORE_ESRAM_SPEED + HEVC/AVC L6.0 + HEVC Proxy compat!) */
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        assert(s != NULL && strcmp(s->text, "FF 4K 60P * 3:2 OPEN GATE (3840x2560)") == 0);
        assert(s->source_id == UX_SRC_FF60 && s->prio == UX_PRIO_ACTION && s->accent == UX_ACCENT_CYAN);
    }
    assert(g_cp_reg == 0x46460002u && g_lm_reg == 0x46460002u && ff60_get() == 2u);
    assert(g_ff60_host_data.avcam_mode == 1u && g_ff60_host_data.a0_owned == 1u && g_ff60_host_data.pro_lv_owned == 1u);
    /* Verify 0x38f744=(3840,2560,23), HEVC 2CORE (+38=2, uc=6, core=2, p56=1280) + PredMode=3 + L6.0 (0xB4) on BOTH 0x3c311c AND Pro-BR 0x3c581c/0x3c591c! */
    assert(rd32(g_av_live, 0x38f744u) == 3840u && rd32(g_av_live, 0x38f748u) == 2560u && rd32(g_av_live, 0x38f74cu) == 23u);
    assert(rd32(g_av_live, 0x39fbccu + 0x38u) == 2u && rd32(g_av_live, 0x39fbccu + 0x3cu) == 6u && rd16(g_av_live, 0x39fbccu + 0x78u) == 2u);
    assert(rd16(g_av_live, 0x3c311cu + 0x56u) == 1280u);
    assert(rd16(g_av_live, 0x3c311cu + 0x06u) == 2560u && rd32(g_av_live, 0x3c311cu + 0x38u) == 2560u);
    assert(rd16(g_av_live, 0x3c311cu + 0x8cu) == 2560u && g_av_live[0x3c311cu + 0x9eu - (u32)FF60_AV_WIN_BASE] == 0xb4u);
    /* Wave 42 Imola2 MultiBuf fix: 3:2 OG 50p/60p HEVC uses PredMode=1 / poff+0x91=1 / M=1 (MultiBuf 0x00950000 <= 0x00d90000)! */
    assert(g_av_live[0x39fbccu + 0x85u - (u32)FF60_AV_WIN_BASE] == 1u);
    assert(g_av_live[0x3c311cu + 0x91u - (u32)FF60_AV_WIN_BASE] == 1u && g_av_live[0x3c311cu + 0x97u - (u32)FF60_AV_WIN_BASE] == 1u);
    assert(g_av_live[0x3c311cu + 0xc8u - (u32)FF60_AV_WIN_BASE] == 0x00u && g_av_live[0x3c311cu + 0xccu - (u32)FF60_AV_WIN_BASE] == 0x00u);
    /* Pro-BR HEVC 60p/50p (0x3c581c / 0x3c591c): conditionally upgraded 0x9c -> 0xB4 + 2CORE + PredMode=1 + GopStrFlags 0x00! */
    assert(rd32(g_av_live, 0x3a11bcu + 0x38u) == 2u && rd32(g_av_live, 0x3a11bcu + 0x3cu) == 6u && rd16(g_av_live, 0x3a11bcu + 0x78u) == 2u);
    assert(rd16(g_av_live, 0x3c581cu + 0x56u) == 1280u && rd16(g_av_live, 0x3c581cu + 0x8cu) == 2560u);
    assert(g_av_live[0x3c581cu + 0x9eu - (u32)FF60_AV_WIN_BASE] == 0xb4u && g_av_live[0x3c591cu + 0x9eu - (u32)FF60_AV_WIN_BASE] == 0xb4u);
    assert(g_av_live[0x3a11bcu + 0x85u - (u32)FF60_AV_WIN_BASE] == 1u);
    assert(g_av_live[0x3c581cu + 0x91u - (u32)FF60_AV_WIN_BASE] == 1u && g_av_live[0x3c581cu + 0x97u - (u32)FF60_AV_WIN_BASE] == 1u);
    assert(g_av_live[0x3c581cu + 0xc8u - (u32)FF60_AV_WIN_BASE] == 0x00u && g_av_live[0x3c581cu + 0xccu - (u32)FF60_AV_WIN_BASE] == 0x00u);
    /* AVC Long-GOP 2CORE + L6.0 (0x3c), S-I 1CORE idx=160 -> 2CORE uc=7, S-I 2CORE p56=1280, HEVC Proxy idx=661 compat[4]=6! */
    assert(rd32(g_av_live, 0x391a3cu + 0x38u) == 2u && rd32(g_av_live, 0x391a3cu + 0x3cu) == 6u && rd16(g_av_live, 0x391a3cu + 0x78u) == 2u);
    assert(rd16(g_av_live, 0x3a9e1cu + 0x56u) == 1280u && rd16(g_av_live, 0x3a9e1cu + 0x90u) == 2560u && g_av_live[0x3a9e1cu + 0xa7u - (u32)FF60_AV_WIN_BASE] == 0x3cu);
    assert(rd32(g_av_live, 0x39728cu + 0x38u) == 2u && rd32(g_av_live, 0x39728cu + 0x3cu) == 7u && rd16(g_av_live, 0x39728cu + 0x78u) == 2u);
    assert(rd16(g_av_live, 0x3b071cu + 0x56u) == 1280u && rd16(g_av_live, 0x3b071cu + 0x90u) == 2560u);
    assert(rd32(g_av_live, 0x3a8c5cu + 0x50u) == 6u && rd32(g_av_live, 0x3a86bcu + 0x50u) == 6u);
    assert(a0_matches(g_av_live, A0_VALID));

    /* Switch 3:2 OG -> 2.40:1 (3840x1600): A0 restored to A0_STOCK, 2CORE->1CORE restored, 16 HEVC levels restored to 0x99, PredMode=4, Pro-BR 0x3c581c restored to 0x9c, HEVC Proxy compat[4]=10! */
    assert(ff60_commit(4741u) == 1u);
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        assert(s != NULL && strcmp(s->text, "FF 4K 60P * 2.4:1 SCOPE (3840x1600)") == 0);
        assert(s->source_id == UX_SRC_FF60 && s->prio == UX_PRIO_ACTION && s->accent == UX_ACCENT_CYAN);
    }
    assert(g_cp_reg == 0x46460003u && g_lm_reg == 0x46460003u && ff60_get() == 3u);
    assert(g_ff60_host_data.avcam_mode == 2u && g_ff60_host_data.a0_owned == 0u && g_ff60_host_data.pro_lv_owned == 0u);
    assert(rd32(g_av_live, 0x38f744u) == 3840u && rd32(g_av_live, 0x38f748u) == 1600u && rd32(g_av_live, 0x38f74cu) == 23u);
    assert(rd32(g_av_live, 0x39fbccu + 0x3cu) == 1u && rd16(g_av_live, 0x39fbccu + 0x78u) == 0u && rd16(g_av_live, 0x3c311cu + 0x56u) == 0u);
    assert(rd16(g_av_live, 0x3c311cu + 0x8cu) == 1600u && g_av_live[0x3c311cu + 0x9eu - (u32)FF60_AV_WIN_BASE] == 0x99u);
    assert(g_av_live[0x39fbccu + 0x85u - (u32)FF60_AV_WIN_BASE] == 4u);
    assert(g_av_live[0x3c311cu + 0x91u - (u32)FF60_AV_WIN_BASE] == 4u && g_av_live[0x3c311cu + 0x97u - (u32)FF60_AV_WIN_BASE] == 4u);
    assert(g_av_live[0x3c311cu + 0xc8u - (u32)FF60_AV_WIN_BASE] == 0x80u && g_av_live[0x3c311cu + 0xccu - (u32)FF60_AV_WIN_BASE] == 0x01u);
    assert(g_av_live[0x3a11bcu + 0x85u - (u32)FF60_AV_WIN_BASE] == 4u);
    assert(g_av_live[0x3c581cu + 0x91u - (u32)FF60_AV_WIN_BASE] == 4u && g_av_live[0x3c581cu + 0x97u - (u32)FF60_AV_WIN_BASE] == 4u);
    assert(g_av_live[0x3c581cu + 0xc8u - (u32)FF60_AV_WIN_BASE] == 0x80u && g_av_live[0x3c581cu + 0xccu - (u32)FF60_AV_WIN_BASE] == 0x01u);
    assert(g_av_live[0x3c581cu + 0x9eu - (u32)FF60_AV_WIN_BASE] == 0x9cu && g_av_live[0x3c591cu + 0x9eu - (u32)FF60_AV_WIN_BASE] == 0x9cu);
    assert(rd32(g_av_live, 0x39728cu + 0x3cu) == 3u && rd16(g_av_live, 0x39728cu + 0x78u) == 0u);
    assert(rd16(g_av_live, 0x3b071cu + 0x56u) == 800u && rd16(g_av_live, 0x3b071cu + 0x90u) == 1600u);
    assert(rd32(g_av_live, 0x3a8c5cu + 0x50u) == 10u);
    assert(a0_matches(g_av_live, A0_STOCK));

    /* Switch 2.40:1 -> Off: ENTIRE 264 KB av-cam.bin window MUST restore BIT-FOR-BIT to baseline! */
    assert(ff60_commit(4738u) == 1u);
    assert(g_cp_reg == 0x46460000u && g_lm_reg == 0x46460001u && ff60_get() == 0u);
    assert(g_ff60_host_data.avcam_mode == 0u && g_ff60_host_data.a0_owned == 0u && g_ff60_host_data.pro_lv_owned == 0u);
    assert(memcmp(g_av_live, av_ref_baseline, sizeof(g_av_live)) == 0);

    /* 4b. Verify conditional Pro-BR upgrade also works from stock 0x99 (when og_multi_file_w15 is NOT applied) and restores to 0x99! */
    g_av_live[0x3c581cu + 0x9eu - (u32)FF60_AV_WIN_BASE] = 0x99u;
    g_av_live[0x3c591cu + 0x9eu - (u32)FF60_AV_WIN_BASE] = 0x99u;
    assert(ff60_commit(4740u) == 1u && g_av_live[0x3c581cu + 0x9eu - (u32)FF60_AV_WIN_BASE] == 0xb4u);
    assert(ff60_commit(4738u) == 1u && g_av_live[0x3c581cu + 0x9eu - (u32)FF60_AV_WIN_BASE] == 0x99u && g_av_live[0x3c591cu + 0x9eu - (u32)FF60_AV_WIN_BASE] == 0x99u);
    reset_av();
    assert(memcmp(g_av_live, av_ref_baseline, sizeof(g_av_live)) == 0);

    /* 5. When 24p Open Gate is ALREADY active (0x39181c = 5.7K/6.9K {0x477,0x486,0x474,0x47a}), 3:2 OG MUST NOT touch 0x39181c! */
    assert(a0_write_verify(g_av_live, A0_57K));
    assert(ff60_commit(4740u) == 1u && g_ff60_host_data.a0_owned == 0u && a0_matches(g_av_live, A0_57K));
    assert(ff60_commit(4738u) == 1u && g_ff60_host_data.a0_owned == 0u && a0_matches(g_av_live, A0_57K));
    assert(a0_write_verify(g_av_live, A0_STOCK));
    assert(memcmp(g_av_live, av_ref_baseline, sizeof(g_av_live)) == 0);

    /* 6. Transactional ROLLBACK proof: CP DMA write failure during Off -> 3:2 OG MUST restore libmpr, 2CORE, Pro-BR 0x9c, AND all 264KB av-cam! */
    g_cp_wr_fail = 1u;
    assert(ff60_commit(4740u) == 0u && g_ff60_host_data.err == FF60_ERR_DMA_WR);
    assert(g_cp_reg == 0x46460000u && g_lm_reg == 0x46460001u && ff60_get() == 0u);
    assert(g_ff60_host_data.avcam_mode == 0u && g_ff60_host_data.a0_owned == 0u && g_ff60_host_data.pro_lv_owned == 0u);
    assert(memcmp(g_av_live, av_ref_baseline, sizeof(g_av_live)) == 0);
    g_cp_wr_fail = 0u;

    /* 7. Corrupted av-cam.bin guard -> fail closed with 0 writes to av-cam, libmpr, or CP! */
    g_av_live[0x38f760u - (u32)FF60_AV_WIN_BASE] ^= 0xffu;
    assert(ff60_commit(4740u) == 0u && g_ff60_host_data.err == FF60_ERR_AVCAM_GUARD);
    assert(g_cp_reg == 0x46460000u && g_lm_reg == 0x46460001u);
    g_av_live[0x38f760u - (u32)FF60_AV_WIN_BASE] ^= 0xffu;

    /* 8. Active recording, missing driver, and invalid/old-leaky alias refusals (+ UXMB P0 WARN toasts) */
    g_rec_stat = 1u;
    assert(ff60_avail() == 1u);
    assert(ff60_commit(4740u) == 0u && g_ff60_host_data.err == FF60_ERR_REC_ACTIVE);
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        assert(s != NULL && strcmp(s->text, "FF 4K 60P * STOP REC FIRST") == 0);
        assert(s->source_id == UX_SRC_FF60 && s->prio == UX_PRIO_WARN && s->accent == UX_ACCENT_WARN);
    }
    g_rec_stat = 0u;

    g_cp_kind = 0u;
    assert(ff60_commit(4740u) == 0u && g_ff60_host_data.err == FF60_ERR_NO_DRV);
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        assert(s != NULL && strcmp(s->text, "FF 4K 60P * DRIVER NOT LOADED") == 0);
        assert(s->source_id == UX_SRC_FF60 && s->prio == UX_PRIO_WARN && s->accent == UX_ACCENT_WARN);
    }
    g_cp_kind = 4u;

    assert(ff60_commit(1234u) == 0u && g_ff60_host_data.err == FF60_ERR_BAD_ALIAS);
    /* Wave 29 Anti-Leak: old shared didx=0x443 aliases 3329..3332 MUST be rejected! */
    for (u32 old_a = 3329u; old_a <= 3332u; old_a++) {
        assert(ff60_commit(old_a) == 0u && g_ff60_host_data.err == FF60_ERR_BAD_ALIAS);
    }

    /* 8b. Live Movie FPS-aware UX hint toast matrix (60p/50p/unknown -> CYAN 1500ms; 30p/25p/24p/120p/100p -> GOLD 2600ms) */
    {
        const u32 fps_cases[8] = { 0u, 1u, 2u, 3u, 4u, 5u, 6u, 0xffu };
        for (u32 fi = 0u; fi < 8u; fi++) {
            g_movie_fps = fps_cases[fi];
            int expect_hint = (g_movie_fps != 0xffu && g_movie_fps > 1u);
            u32 exp_acc = expect_hint ? UX_ACCENT_GOLD : UX_ACCENT_CYAN;
            u32 exp_dur = expect_hint ? 2600u : 1500u;

            assert(ff60_commit(4739u) == 1u);
            const struct ux_toast_slot *s1 = find_latest_uxmb_slot();
            const struct natv_pill *p1 = find_ff60_natv_pill();
            assert(s1 != NULL && s1->accent == exp_acc && s1->dur_ms == exp_dur && s1->prio == UX_PRIO_ACTION);
            assert(strcmp(s1->text, expect_hint ? "FF 4K60 ARMED * SET 60P FPS" : "FF 4K 60P * 16:9 FULL-FRAME") == 0);
            assert(p1 != NULL && strcmp((const char *)p1->text, "FF 4K60 16:9") == 0 && p1->flags == NATV_PF_SHOW_REC &&
                   p1->accent == (expect_hint ? NATV_ACCENT_GOLD : NATV_ACCENT_CYAN));

            assert(ff60_commit(4740u) == 1u);
            const struct ux_toast_slot *s2 = find_latest_uxmb_slot();
            const struct natv_pill *p2 = find_ff60_natv_pill();
            assert(s2 != NULL && s2->accent == exp_acc && s2->dur_ms == exp_dur && s2->prio == UX_PRIO_ACTION);
            assert(strcmp(s2->text, expect_hint ? "FF 4K60 ARMED * SET 60P FPS" : "FF 4K 60P * 3:2 OPEN GATE (3840x2560)") == 0);
            assert(p2 != NULL && strcmp((const char *)p2->text, "FF 4K60 3:2") == 0 && p2->flags == NATV_PF_SHOW_REC &&
                   p2->accent == (expect_hint ? NATV_ACCENT_GOLD : NATV_ACCENT_CYAN));

            assert(ff60_commit(4741u) == 1u);
            const struct ux_toast_slot *s3 = find_latest_uxmb_slot();
            const struct natv_pill *p3 = find_ff60_natv_pill();
            assert(s3 != NULL && s3->accent == exp_acc && s3->dur_ms == exp_dur && s3->prio == UX_PRIO_ACTION);
            assert(strcmp(s3->text, expect_hint ? "FF 4K60 ARMED * SET 60P FPS" : "FF 4K 60P * 2.4:1 SCOPE (3840x1600)") == 0);
            assert(p3 != NULL && strcmp((const char *)p3->text, "FF 4K60 2.4") == 0 && p3->flags == NATV_PF_SHOW_REC &&
                   p3->accent == (expect_hint ? NATV_ACCENT_GOLD : NATV_ACCENT_CYAN));

            /* Off (4738) ALWAYS posts SLATE 1500ms AND clears NATV corner pill! */
            assert(ff60_commit(4738u) == 1u);
            const struct ux_toast_slot *s0 = find_latest_uxmb_slot();
            assert(s0 != NULL && s0->accent == UX_ACCENT_SLATE && s0->dur_ms == 1500u && s0->prio == UX_PRIO_ACTION);
            assert(strcmp(s0->text, "FF 4K 60P * OFF") == 0);
            assert(find_ff60_natv_pill() == NULL);
        }
        g_movie_fps = 0u;
        assert(memcmp(g_av_live, av_ref_baseline, sizeof(g_av_live)) == 0);
    }

    /* 9. Legacy fallback when UXMB bus is absent (Wave 21 xpan_stills compatibility) */
    g_uxmb_enabled = 0;
    u32 ux_seq_before = g_uxmb_bus.write_seq;
    u32 leg_before    = g_toast_cnt;
    assert(ff60_commit(4738u) == 1u);
    assert(g_uxmb_bus.write_seq == ux_seq_before && g_toast_cnt == leg_before + 1u);
    assert(strcmp(g_last_toast, "FF 4K 60P * OFF") == 0 && g_last_toast_acc == UX_ACCENT_CYAN);
    assert(g_sdy_ctrl.yield_req == 0u);
    g_uxmb_enabled = 1;

    /* 10. Wave 33: TRUE IN-MOVIE SEAMLESS LIVE SWITCHING (sm == 3, Zero Stills-Dial Dance!) */
    g_sysmode = 3u;
    g_shoot_mode = 12u; /* Normal Movie */
    g_rec_stat = 0u;
    g_uvc_mode = 0u;
    g_cp_kind = 4u;
    g_cp_nprof = 3u;
    g_mpr_enc_open = 1;
    g_cp_in_movie_ee = 1;
    assert(ff60_avail() == 0u); /* Enabled directly inside Movie mode! */

    /* 10a. Full 4-mode live-switch tour directly inside Movie mode (Off -> 16:9 -> 3:2 OG -> 2.4:1 -> Off) */
    {
        const u32 aliases[4] = { 4739u, 4740u, 4741u, 4738u };
        const u32 exp_cp[4]  = { FF60_REG_16X9, FF60_REG_3X2, FF60_REG_241, FF60_REG_OFF };
        const u32 exp_lm[4]  = { FF60_REG_16X9, FF60_REG_3X2, FF60_REG_241, FF60_REG_16X9 };
        for (u32 ti = 0u; ti < 4u; ti++) {
            g_seq_log_n = 0u; g_seq_log[0] = '\0';
            assert(ff60_commit(aliases[ti]) == 1u && g_ff60_host_data.err == FF60_ERR_OK);
            assert(strcmp(g_seq_log, "UXSWMEL") == 0);
            assert(g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1 && !g_model_lock_released);
            assert(g_cp_reg == exp_cp[ti] && g_lm_reg == exp_lm[ti]);
        }
        assert(memcmp(g_av_live, av_ref_baseline, sizeof(g_av_live)) == 0);
    }

    /* 10b. REC == 1 in Movie mode: greyed out & strictly refused with 0 quiesce & 0 writes! */
    g_rec_stat = 1u;
    assert(ff60_avail() == 1u);
    g_seq_log_n = 0u; g_seq_log[0] = '\0';
    assert(ff60_commit(4739u) == 0u && g_ff60_host_data.err == FF60_ERR_REC_ACTIVE);
    assert(g_seq_log_n == 0u && g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1 && !g_model_lock_released);
    g_rec_stat = 0u;

    /* 10c. UVC active in Movie mode -> greyed out & strictly refused with 0 quiesce & 0 writes! */
    g_uvc_mode = 1u;
    assert(ff60_avail() == 1u);
    g_seq_log_n = 0u; g_seq_log[0] = '\0';
    assert(ff60_commit(4739u) == 0u && g_ff60_host_data.err == FF60_ERR_UVC_ACTIVE);
    assert(g_seq_log_n == 0u && g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1);
    g_uvc_mode = 0u;
    assert(ff60_avail() == 0u);

    /* 10d. mpr_ExitRec failure -> aborts with 0 writes, ModelLock restored! */
    g_fail_mpr_exit_err = 0xbbu;
    g_seq_log_n = 0u; g_seq_log[0] = '\0';
    assert(ff60_commit(4740u) == 0u && g_ff60_host_data.err == FF60_ERR_QUIESCE);
    assert(strcmp(g_seq_log, "UXL") == 0 && g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1 && !g_model_lock_released);
    g_fail_mpr_exit_err = 0u;

    /* 10e. img_set_still_ee failure -> aborts with 0 writes, re-opens mpr_EnterRec, restores ModelLock! */
    g_fail_set_still_err = 1u;
    g_seq_log_n = 0u; g_seq_log[0] = '\0';
    assert(ff60_commit(4740u) == 0u && g_ff60_host_data.err == FF60_ERR_QUIESCE);
    assert(strcmp(g_seq_log, "UXSEL") == 0 && g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1 && !g_model_lock_released);
    g_fail_set_still_err = 0u;

    /* 10f. Mid-write CP DMA fault in Movie mode -> bit-exact 3-plane rollback AND unconditional MOVIE_EE + EnterRec + ModelLock restore! */
    g_cp_wr_fail = 1u;
    g_seq_log_n = 0u; g_seq_log[0] = '\0';
    assert(ff60_commit(4740u) == 0u && g_ff60_host_data.err == FF60_ERR_DMA_WR);
    assert(strcmp(g_seq_log, "UXSWMEL") == 0 && g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1 && !g_model_lock_released);
    assert(g_cp_reg == FF60_REG_OFF && g_lm_reg == FF60_REG_16X9 && memcmp(g_av_live, av_ref_baseline, sizeof(g_av_live)) == 0);
    g_cp_wr_fail = 0u;

    /* 10g. Non-fatal no-SD-card mpr_EnterRec warning (0xbd) succeeds cleanly in Movie mode! */
    g_fail_mpr_enter_err = 0xbdu;
    g_seq_log_n = 0u; g_seq_log[0] = '\0';
    assert(ff60_commit(4739u) == 1u && g_ff60_host_data.err == FF60_ERR_OK);
    assert(strcmp(g_seq_log, "UXSWMEL") == 0 && g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1 && !g_model_lock_released);
    assert(g_cp_reg == FF60_REG_16X9);
    g_fail_mpr_enter_err = 0u;

    /* 11. Wave 42 Fail-Closed Guards: APS-C S35 == ON & A0_57K + XAVC S-I 4K Peer Conflict! */
    g_apsc_mode = FF60_APSC_ON;
    for (u32 a = 4739u; a <= 4741u; a++) {
        g_seq_log_n = 0u; g_seq_log[0] = '\0';
        assert(ff60_commit(a) == 0u && g_ff60_host_data.err == FF60_ERR_APSC_ON && g_seq_log_n == 0u);
        const struct ux_toast_slot *ts = find_latest_uxmb_slot();
        const struct natv_pill *np = find_ff60_natv_pill();
        assert(ts != NULL && strcmp(ts->text, "FF 4K60 * TURN APS-C S35 OFF") == 0 && ts->accent == UX_ACCENT_WARN);
        assert(np != NULL && strcmp((const char *)np->text, "FF 4K60 * S35 ON") == 0 && np->accent == NATV_ACCENT_WARN);
    }
    assert(ff60_commit(4738u) == 1u && find_ff60_natv_pill() == NULL); /* Off always succeeds and clears pill! */
    g_apsc_mode = FF60_APSC_OFF;

    /* A0_57K active (og_menu in 5.7K/6.9K) + XAVC S-I 4K -> 3:2 OG (4740) MUST fail closed with FF60_ERR_FMT_CONFLICT & 0 writes! */
    g_sysmode = 2u; g_mpr_enc_open = 0; g_cp_in_movie_ee = 0;
    assert(a0_write_verify(g_av_live, A0_57K));
    g_movie_fmt = FF60_MOV_FMT_XAVC_SI_4K;
    assert(ff60_commit(4740u) == 0u && g_ff60_host_data.err == FF60_ERR_FMT_CONFLICT);
    assert(g_cp_reg == FF60_REG_OFF && g_ff60_host_data.avcam_mode == 0u);
    {
        const struct ux_toast_slot *ts = find_latest_uxmb_slot();
        const struct natv_pill *np = find_ff60_natv_pill();
        assert(ts != NULL && strcmp(ts->text, "FF 4K60 * SET OG 4K/OFF FOR S-I") == 0);
        assert(np != NULL && strcmp((const char *)np->text, "FF 4K60 * OG/S-I") == 0);
    }
    /* Switching File Format back to XAVC HS 4K allows 3:2 OG cleanly even with A0_57K! */
    g_movie_fmt = 6u;
    assert(ff60_commit(4740u) == 1u && g_ff60_host_data.err == FF60_ERR_OK);
    assert(ff60_commit(4738u) == 1u && find_ff60_natv_pill() == NULL);
    assert(a0_write_verify(g_av_live, A0_STOCK));
    assert(memcmp(g_av_live, av_ref_baseline, sizeof(g_av_live)) == 0);

    printf("ALL FF60P_MENU v2 + WAVE33 IN-MOVIE + WAVE42 MULTIBUF/GUARDS/NATV UNIT TESTS PASSED (ok=%u, fail=%u, av_sync=%u, lm_sync=%u, uxmb_seq=%u, legacy_toasts=%u)!\n",
           g_ff60_host_data.ok_cnt, g_ff60_host_data.fail_cnt,
           g_ff60_host_data.avcam_sync_ok, g_ff60_host_data.lm_sync_ok,
           g_uxmb_bus.write_seq, g_toast_cnt);
    return 0;
}
