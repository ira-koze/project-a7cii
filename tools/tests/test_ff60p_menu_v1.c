#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST_TEST 1
#define UXMB_HOST_HOOK 1

typedef unsigned long long u64;
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

#include "ff60p_menu_block.c"

static struct ux_toast_bus g_uxmb_bus;
static int g_uxmb_enabled = 1;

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
volatile u8  *host_av_map(void)     { g_av_map_cnt++; return g_av_live; }
void          host_av_unmap(volatile u8 *win) { (void)win; }

u32 host_cp_rw_reg(u32 write_val, u32 do_write, u32 *out_kind, u32 *out_nprof, u32 *out_reg) {
    if (do_write) g_wr_cnt++; else g_rd_cnt++;
    if (out_kind)  *out_kind  = g_cp_kind;
    if (out_nprof) *out_nprof = g_cp_nprof;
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
    g_sysmode = 4u; /* Playback */
    g_cp_kind = 4u; g_cp_nprof = 1u; g_cp_reg = 0x46460000u; g_lm_reg = 0u;
    g_rd_cnt = 0u; g_wr_cnt = 0u; g_av_map_cnt = 0u;
    assert(ff60_get() == 0u);
    assert(ff60_avail() == 1u && g_rd_cnt == 0u && g_ff60_host_data.inited_mode == 0u);
    assert(ff60_cond() == 1u  && g_rd_cnt == 0u && g_ff60_host_data.inited_mode == 0u);
    assert(g_lm_reg == 0u && g_av_map_cnt == 0u);

    /* 1. Gate 2F Default-OFF (0x46460000): enters Movie -> ONE read-only CP sync + libmpr+0x459f04 init to 0x46460001 (0 av-cam writes!) */
    g_sysmode = 3u;
    assert(ff60_avail() == 0u);
    assert(g_rd_cnt == 1u && g_wr_cnt == 0u && g_av_map_cnt == 0u && g_ff60_host_data.inited_mode == 1u);
    assert(ff60_get() == 0u && g_ff60_host_data.cp_reg_val == 0x46460000u && g_lm_reg == 0x46460001u);
    assert(memcmp(g_av_live, av_ref_baseline, sizeof(g_av_live)) == 0);
    /* Subsequent avail/cond/get calls MUST NOT do any extra DMA reads! */
    assert(ff60_avail() == 0u && ff60_cond() == 1u && ff60_get() == 0u);
    assert(g_rd_cnt == 1u && g_wr_cnt == 0u);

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
        assert(g_av_map_cnt == 0u && s != NULL && strcmp(s->text, "STOCK S35 * 4K 60P (1.5x CROP)") == 0);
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
    assert(g_av_live[0x39fbccu + 0x85u - (u32)FF60_AV_WIN_BASE] == 3u);
    assert(g_av_live[0x3c311cu + 0x91u - (u32)FF60_AV_WIN_BASE] == 3u && g_av_live[0x3c311cu + 0x97u - (u32)FF60_AV_WIN_BASE] == 3u);
    /* Pro-BR HEVC 60p/50p (0x3c581c / 0x3c591c): conditionally upgraded 0x9c -> 0xB4 + 2CORE! */
    assert(rd32(g_av_live, 0x3a11bcu + 0x38u) == 2u && rd32(g_av_live, 0x3a11bcu + 0x3cu) == 6u && rd16(g_av_live, 0x3a11bcu + 0x78u) == 2u);
    assert(rd16(g_av_live, 0x3c581cu + 0x56u) == 1280u && rd16(g_av_live, 0x3c581cu + 0x8cu) == 2560u);
    assert(g_av_live[0x3c581cu + 0x9eu - (u32)FF60_AV_WIN_BASE] == 0xb4u && g_av_live[0x3c591cu + 0x9eu - (u32)FF60_AV_WIN_BASE] == 0xb4u);
    assert(g_av_live[0x3a11bcu + 0x85u - (u32)FF60_AV_WIN_BASE] == 3u);
    assert(g_av_live[0x3c581cu + 0x91u - (u32)FF60_AV_WIN_BASE] == 3u && g_av_live[0x3c581cu + 0x97u - (u32)FF60_AV_WIN_BASE] == 3u);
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
    assert(g_av_live[0x3a11bcu + 0x85u - (u32)FF60_AV_WIN_BASE] == 4u);
    assert(g_av_live[0x3c581cu + 0x91u - (u32)FF60_AV_WIN_BASE] == 4u && g_av_live[0x3c581cu + 0x97u - (u32)FF60_AV_WIN_BASE] == 4u);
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
    static const u32 A0_57K[4] = { 0x0477u, 0x0486u, 0x0474u, 0x047au };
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

    /* 9. Legacy fallback when UXMB bus is absent (Wave 21 xpan_stills compatibility) */
    g_uxmb_enabled = 0;
    u32 ux_seq_before = g_uxmb_bus.write_seq;
    u32 leg_before    = g_toast_cnt;
    assert(ff60_commit(4738u) == 1u);
    assert(g_uxmb_bus.write_seq == ux_seq_before && g_toast_cnt == leg_before + 1u);
    assert(strcmp(g_last_toast, "STOCK S35 * 4K 60P (1.5x CROP)") == 0 && g_last_toast_acc == UX_ACCENT_CYAN);
    g_uxmb_enabled = 1;

    printf("ALL FF60P_MENU v2 + UXMB v1 UNIT TESTS PASSED (ok=%u, fail=%u, av_sync=%u, lm_sync=%u, uxmb_seq=%u, legacy_toasts=%u)!\n",
           g_ff60_host_data.ok_cnt, g_ff60_host_data.fail_cnt,
           g_ff60_host_data.avcam_sync_ok, g_ff60_host_data.lm_sync_ok,
           g_uxmb_bus.write_seq, g_toast_cnt);
    return 0;
}
