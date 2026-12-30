/*
 * test_mlut_ram_v2.c — Pure-C Host & AArch64 QEMU Unit Tests for Wave 27 Hardware 3D-MLUT v4 (`mlut_ram_block.c`)
 *
 * Verifies:
 *   1. Pure-integer Q30 IPSX .cube compiler vs real Ver. 2.01 QEMU oracle .bin files
 *      (Film17 & FalseColor S-Log3: 0 byte diffs; Helios2383 33^3: <= 1/8192 Q13 LSB, exact 31 regs).
 *   2. Exact 0-LSB bit parity of ALL 11 procedural 20^3 IPSX hardware LUTs synthesized in pure-integer C
 *      vs Python Q28 reference binaries (264,000 / 264,000 Q13 entries checked, 0 byte diffs!).
 *   3. Scotopic Astro Night Red purity (8,000/8,000 nodes G==0 && B==0, R>0) & Mono Clip Check thresholds.
 *   4. Zero-USB 27-row menu activation, dynamic Print/DP Bank Row 9 toggle (2383 D55 <-> Mono Clip),
 *      caching, UXMB v1 toast bus + legacy +0x50 mailbox, xpan_stills dw[8] HUD compatibility, & RX cave hooks.
 *   5. Full coexistence with 16 USB/SD RAM slots (0 overwrites even when all 16 slots populated!).
 *   6. Custom Key 1-press cycling across all 9 menu built-ins + populated RAM slots.
 *   7. Wave 23B MLSP Tier A Scope Override & atomic restore across ALL built-ins (including Fuji 3513DI & 2383 D55).
 *   8. Optional `--dump-builtins <dir>` mode for independent AArch64 QEMU cross-verification.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST_TEST 1
#define UXMB_HOST_HOOK 1
#include "mlut_ram_block.c"

struct mlut_data g_host_data;
static struct ux_toast_bus g_ux_bus;

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_ux_bus;
}

/* Mock camera state */
static u32 g_sysmode = 3u; /* Movie */
static u32 g_dmm_ready = 0u;
static u32 g_dmm_handle = 0x12345678u;
static u32 g_dmm_copy_calls = 0u;
static struct appfw_lut_buf g_last_dmm_buf;
static u8  g_last_dmm_data[MLUT_IPSX_BIN_SIZE];

static u32 g_ipc_calls = 0u;
static u32 g_ipc_ret = 0u;
static struct appfw_set_user_lut_in g_last_ipc;

static u32 g_vfx_calls = 0u;
static struct appfw_set_vfx_mlut_in g_last_vfx;

static u32 g_base_pic_calls = 0u;
static u32 g_base_pic_ret   = 0u;
static struct appfw_set_base_pic_in g_last_base_pic;

static u32 g_apply_lut_calls = 0u;
static u32 g_apply_lut_ret   = 0u;
static struct appfw_set_apply_lut_in g_last_apply_lut;

static u32 g_mpr_disp_calls = 0u;
static u32 g_mpr_disp_ret   = 0u;
static struct appfw_video_set_disp_lut_in g_last_mpr_disp;

static u32 g_user_exist[MLUT_MAX_SLOTS];
static u32 g_user_insig[MLUT_MAX_SLOTS];
static u32 g_seq_ctr = 100u;

static u32 g_disp_lut_val  = MLUT_DISP_LUT_OFF; /* Ver. 2.01: 0=ON, 1=OFF */
static u32 g_sel_lut_val   = 0u;
static u32 g_log_shoot_val = 1u; /* Flexible ISO default */
static u32 g_embed_lut_val = MLUT_EMBED_LUT_OFF; /* Ver. 2.01: 0=ON, 1=OFF, 2=INVALID */
static u32 g_gamut_val     = 0u; /* S-Gamut3.Cine */
static u32 g_pp_val        = 0u;
static u32 g_gen_mode_val  = 1u; /* Movie */
static u32 g_sub_mode_val  = 0u;
static u32 g_disp_x2c_val  = 0u;
static u32 g_cine_mode_val = 1u; /* OFF */
static u32 g_cine_look_val = 0u;
static u32 g_redraws      = 0u;
static u32 g_label_inits  = 0u;
static char g_slot_labels[MLUT_MAX_SLOTS][32];
static char g_bank_label[32];

static u32 g_stock_load_calls   = 0u;
static u32 g_stock_remove_calls = 0u;

struct mock_sd_file {
    const char *name;
    const u8   *data;
    u32         len;
};
static struct mock_sd_file g_sd_files[4];
static u32 g_sd_count = 0u;

u32 host_sysmode(void) { return g_sysmode; }
void *host_alloc_anon(u64 size) { return calloc(1u, (size_t)size); }
void  host_free_anon(void *p, u64 size) { (void)size; free(p); }

u32 host_ensure_dmm_ready(u32 *out_handle) {
    g_dmm_ready = 1u;
    *out_handle = g_dmm_handle;
    return 1u;
}

u32 host_lut_copy_to_dmm(const struct appfw_lut_buf *buf) {
    g_dmm_copy_calls++;
    g_last_dmm_buf = *buf;
    if (buf && buf->ptr && buf->size == MLUT_IPSX_BIN_SIZE) {
        memcpy(g_last_dmm_data, buf->ptr, MLUT_IPSX_BIN_SIZE);
        return 1u;
    }
    return 0u;
}

u32 host_ipc_set_user_lut(const struct appfw_set_user_lut_in *in) {
    g_ipc_calls++;
    g_last_ipc = *in;
    return g_ipc_ret;
}

u32 host_mpr_set_vfx_mlut(const struct appfw_set_vfx_mlut_in *in) {
    g_vfx_calls++;
    g_last_vfx = *in;
    return 0u;
}

u32 host_ipc_set_base_pic(const struct appfw_set_base_pic_in *in) {
    g_base_pic_calls++;
    g_last_base_pic = *in;
    return g_base_pic_ret;
}

u32 host_ipc_set_apply_lut(const struct appfw_set_apply_lut_in *in) {
    g_apply_lut_calls++;
    g_last_apply_lut = *in;
    return g_apply_lut_ret;
}

u32 host_mpr_video_set_disp_lut(const struct appfw_video_set_disp_lut_in *in) {
    g_mpr_disp_calls++;
    g_last_mpr_disp = *in;
    return g_mpr_disp_ret;
}

void host_set_user_lut_exist(u32 slot, u32 exist, u32 input_sig) {
    if (slot < MLUT_MAX_SLOTS) {
        g_user_exist[slot] = exist;
        g_user_insig[slot] = input_sig;
    }
}

void host_set_ram_prop(u32 prop_id, u32 val) {
    if (prop_id == MLUT_PROP_DISP_LUT_ID) g_disp_lut_val = val;
    else if (prop_id == MLUT_PROP_SEL_LUT_ID) g_sel_lut_val = val;
}
u32 host_get_ram_prop(u32 prop_id) {
    if (prop_id == MLUT_PROP_DISP_LUT_ID) return g_disp_lut_val;
    if (prop_id == MLUT_PROP_SEL_LUT_ID) return g_sel_lut_val;
    return 0u;
}
u32 host_log_shoot_val(void)  { return g_log_shoot_val; }
u32 host_embed_lut_val(void)  { return g_embed_lut_val; }
u32 host_gamut_val(void)      { return g_gamut_val; }
u32 host_pp_val(void)         { return g_pp_val; }
u32 host_gen_shoot_mode(void) { return g_gen_mode_val; }
u32 host_sub_mode(void)       { return g_sub_mode_val; }
u32 host_disp_x2c(void)       { return g_disp_x2c_val; }
u32 host_cine_mode(void)      { return g_cine_mode_val; }
u32 host_cine_look(void)      { return g_cine_look_val; }
u32 host_seq_next_id(void)    { return ++g_seq_ctr; }

u32 host_label_init(void) {
    g_label_inits++;
    g_host_data.label_id = 0x01000123u;
    return 1u;
}

int host_update_slot_label(u32 slot, const char *txt) {
    if (slot >= MLUT_MAX_SLOTS) return 0;
    snprintf(g_slot_labels[slot], sizeof(g_slot_labels[slot]), "%s", txt);
    return 1;
}

int host_update_bank_label(const char *txt) {
    snprintf(g_bank_label, sizeof(g_bank_label), "%s", txt);
    return 1;
}

void host_request_redraw(void) { g_redraws++; }

u32 host_stock_load_user_lut(u32 user_idx, struct appfw_lut_buf *out) {
    g_stock_load_calls++;
    if (out) { out->size = 0x1111u + user_idx; out->ptr = (u8 *)0xdeadbeefULL; }
    return 1u;
}

u32 host_stock_remove_bin(u32 user_idx) {
    g_stock_remove_calls++;
    return (user_idx > 0x31u) ? 3u : 0u;
}

u32 host_sd_list_and_read(u32 idx, char *name_out, u32 name_cap, u8 *buf_out, u32 buf_cap, u32 *out_len) {
    if (idx >= g_sd_count) return 0u;
    snprintf(name_out, name_cap, "%s", g_sd_files[idx].name);
    if (g_sd_files[idx].len > buf_cap) return 0u;
    memcpy(buf_out, g_sd_files[idx].data, g_sd_files[idx].len);
    *out_len = g_sd_files[idx].len;
    return 1u;
}

static int g_asserts = 0;
#define CHECK(cond) do { \
    g_asserts++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL at line %d: %s\n", __LINE__, #cond); \
        return 1; \
    } \
} while (0)

static u8 *read_file_all(const char *path, u32 *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "Cannot open %s\n", path); return NULL; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    u8 *b = (u8 *)malloc((size_t)sz + 1u);
    if (!b) { fclose(f); return NULL; }
    size_t nr = fread(b, 1u, (size_t)sz, f);
    fclose(f);
    b[nr] = 0;
    *out_len = (u32)nr;
    return b;
}

static u16 get_le16(const u8 *p) { return (u16)((u16)p[0] | ((u16)p[1] << 8u)); }

static u32 max_ipsx_q13_diff(const u8 *a, const u8 *b, u32 *diff_cnt_out) {
    u32 maxd = 0u, cnt = 0u;
    for (u32 off = 0u; off < MLUT_IPSX_SRAM_SIZE; off += 2u) {
        u16 qa = get_le16(a + off);
        u16 qb = get_le16(b + off);
        u32 d = (qa > qb) ? (u32)(qa - qb) : (u32)(qb - qa);
        if (d) { cnt++; if (d > maxd) maxd = d; }
    }
    if (diff_cnt_out) *diff_cnt_out = cnt;
    return maxd;
}

int main(int argc, char **argv) {
    /* Optional dump mode for external ARM64 QEMU cross-verification */
    if (argc == 3 && strcmp(argv[1], "--dump-builtins") == 0) {
        u8 *bin = (u8 *)malloc(MLUT_IPSX_BIN_SIZE);
        if (!bin) return 2;
        for (u32 bi = 0u; bi < MLUT_NBUILTINS_V4; bi++) {
            if (!mlut_synth_builtin_ipsx(bi, bin)) { free(bin); return 3; }
            char path[512];
            snprintf(path, sizeof(path), "%s/builtin_%02u.bin", argv[2], bi);
            FILE *f = fopen(path, "wb");
            if (!f) { free(bin); return 4; }
            if (fwrite(bin, 1u, MLUT_IPSX_BIN_SIZE, f) != MLUT_IPSX_BIN_SIZE) { fclose(f); free(bin); return 5; }
            fclose(f);
        }
        free(bin);
        printf("DUMPED %u IPSX 20^3 BINARIES (%u B each) TO %s\n", MLUT_NBUILTINS_V4, MLUT_IPSX_BIN_SIZE, argv[2]);
        return 0;
    }

    if (argc < (int)(7u + MLUT_NBUILTINS_V4)) {
        fprintf(stderr, "Usage: %s <helios33.cube> <o_helios33.bin> <film17.cube> <o_film17.bin> "
                        "<fc.cube> <o_fc.bin> <ref_bi0.bin> .. <ref_bi10.bin>\n",
                argv[0]);
        return 2;
    }

    u32 c33_len = 0, o33_len = 0, c17_len = 0, o17_len = 0, cfc_len = 0, ofc_len = 0;
    u8 *c33 = read_file_all(argv[1], &c33_len);
    u8 *o33 = read_file_all(argv[2], &o33_len);
    u8 *c17 = read_file_all(argv[3], &c17_len);
    u8 *o17 = read_file_all(argv[4], &o17_len);
    u8 *cfc = read_file_all(argv[5], &cfc_len);
    u8 *ofc = read_file_all(argv[6], &ofc_len);
    CHECK(c33 && o33 && c17 && o17 && cfc && ofc);
    CHECK(o33_len == MLUT_IPSX_BIN_SIZE && o17_len == MLUT_IPSX_BIN_SIZE && ofc_len == MLUT_IPSX_BIN_SIZE);

    /* 1. Verify Pure-Integer Q30 IPSX .cube Compiler vs Real Ver. 2.01 QEMU Oracles */
    i32 *tmp_tbl = (i32 *)calloc(33u * 33u * 33u * 3u, sizeof(i32));
    u8 *out_bin = (u8 *)malloc(MLUT_IPSX_BIN_SIZE);
    char title[64];

    CHECK(mlut_parse_and_compile_cube_buf(c33, c33_len, tmp_tbl, out_bin, title, sizeof(title)) == 1);
    CHECK(memcmp(out_bin + MLUT_IPSX_SRAM_SIZE, o33 + MLUT_IPSX_SRAM_SIZE, 128u) == 0);
    u32 c33_diffs = 0u;
    u32 c33_maxd = max_ipsx_q13_diff(out_bin, o33, &c33_diffs);
    CHECK(c33_maxd <= 1u && c33_diffs <= 4u); /* <= 1/8192 (0.0122%) pure fixed-point vs float32 oracle */

    CHECK(mlut_parse_and_compile_cube_buf(c17, c17_len, tmp_tbl, out_bin, title, sizeof(title)) == 1);
    CHECK(memcmp(out_bin, o17, MLUT_IPSX_BIN_SIZE) == 0); /* 0 byte diffs! */

    CHECK(mlut_parse_and_compile_cube_buf(cfc, cfc_len, tmp_tbl, out_bin, title, sizeof(title)) == 1);
    CHECK(memcmp(out_bin, ofc, MLUT_IPSX_BIN_SIZE) == 0); /* 0 byte diffs! */

    /* 2. Verify ALL 11 Procedural 20^3 IPSX Hardware MLUTs (0 LSB diffs vs Python Q28 ref!) */
    u8 *ref_bi[MLUT_NBUILTINS_V4];
    u32 worst_q_all = 0u;
    for (u32 bi = 0u; bi < MLUT_NBUILTINS_V4; bi++) {
        u32 rlen = 0u;
        ref_bi[bi] = read_file_all(argv[7u + bi], &rlen);
        CHECK(ref_bi[bi] && rlen == MLUT_IPSX_BIN_SIZE);
        memset(out_bin, 0xAA, MLUT_IPSX_BIN_SIZE);
        CHECK(mlut_synth_builtin_ipsx(bi, out_bin) == 1);
        CHECK(memcmp(out_bin, ref_bi[bi], MLUT_IPSX_BIN_SIZE) == 0); /* EXACT 0 byte diffs! */
        for (u32 off = 0u; off < MLUT_IPSX_SRAM_SIZE; off += 2u) {
            CHECK(get_le16(out_bin + off) <= 8192u);
        }
    }
    CHECK(mlut_synth_builtin_ipsx(MLUT_NBUILTINS_V4, out_bin) == 0);

    /* 2b. Scotopic Astro Night Red (id=6): 8,000/8,000 nodes strictly G==0 && B==0, R>0! */
    CHECK(mlut_synth_builtin_ipsx(MLUT_BUILTIN_ASTRORED, out_bin) == 1);
    for (u32 off = 0u; off < 16000u; off += 2u) {
        u16 qr = get_le16(out_bin + 0u     + off);
        u16 qg = get_le16(out_bin + 16000u + off);
        u16 qb = get_le16(out_bin + 32000u + off);
        CHECK(qr > 0u && qr <= 8192u);
        CHECK(qg == 0u && qb == 0u);
    }

    /* 2c. Mono Clip Check (id=10): Cobalt <3% at k=0..1, Pure Neutral k=2..16, Crimson >94% at k=17..19! */
    CHECK(mlut_synth_builtin_ipsx(MLUT_BUILTIN_MONO_CLIP, out_bin) == 1);
    for (u32 k = 0u; k < 20u; k++) {
        u32 bank = ((k & 1u) << 2u) | ((k & 1u) << 1u) | (k & 1u);
        u32 elem = (k >> 1u) * 100u + (k >> 1u) * 10u + (k >> 1u);
        u32 boff = bank * 2000u + elem * 2u;
        u16 qr = get_le16(out_bin + 0u     + boff);
        u16 qg = get_le16(out_bin + 16000u + boff);
        u16 qb = get_le16(out_bin + 32000u + boff);
        if (k <= 1u) {
            CHECK(qb > 7000u && qr < 1000u); /* Cobalt crush */
        } else if (k >= 17u) {
            CHECK(qr > 7000u && qg < 1000u); /* Crimson clip */
        } else {
            CHECK(qr == qg && qg == qb);     /* Strictly neutral monochrome */
        }
    }

    /* 2d. Kodak Tri-X 400 (id=4): Strictly achromatic R==G==B across all 8,000 nodes! */
    CHECK(mlut_synth_builtin_ipsx(MLUT_BUILTIN_TRIXBW, out_bin) == 1);
    for (u32 off = 0u; off < 16000u; off += 2u) {
        u16 qr = get_le16(out_bin + 0u     + off);
        u16 qg = get_le16(out_bin + 16000u + off);
        u16 qb = get_le16(out_bin + 32000u + off);
        CHECK(qr == qg && qg == qb);
    }
    free(tmp_tbl); free(out_bin);

    /* 3. Menu Entrypoints & Mode Guard */
    memset(&g_host_data, 0, sizeof(g_host_data));
    g_sysmode = 3u; /* Movie */
    CHECK(mlut_cond() == 1u);
    CHECK(mlut_avail() == 0u);
    CHECK(g_label_inits == 1u);
    CHECK(mlut_get() == MLUT_ROW_OFF);

    g_sysmode = 4u; /* Playback -> greyed & refused */
    CHECK(mlut_avail() == 1u);
    mlut_set(MLUT_ROW_BUILTIN_BASE + 0u);
    CHECK(mlut_get() == MLUT_ROW_BUILTIN_BASE + 0u);
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_BUILTIN_BASE + 0u) == 0u);
    CHECK(g_host_data.err == MLUT_ERR_BADMODE);
    CHECK(g_host_data.toast_accent == MLUT_ACCENT_WARN);
    CHECK(mlut_get() == MLUT_ROW_OFF);

    g_sysmode = 2u; /* Stills -> enabled */
    CHECK(mlut_avail() == 0u);

    /* 4. Zero-USB Direct Built-in Activation (Rows 2..8 = 7 Built-ins) + RX Cave Hooks */
    CHECK(get_pool_existing(&g_host_data) == NULL);
    const char *exp_direct_toasts[MLUT_ROW_DIRECT_BI_CNT] = {
        "MLUT * EL ZONE S-LOG3",
        "MLUT * ARRI FALSE COLOR",
        "MLUT * KODAK 2383 D65",
        "MLUT * ARRI REVEAL 709",
        "MLUT * KODAK TRI-X 400",
        "MLUT * FUJIFILM 3513DI",
        "MLUT * CINESTILL 800T",
    };
    const u32 exp_hud_modes[MLUT_ROW_DIRECT_BI_CNT] = { 2u, 3u, 4u, 5u, 6u, 4u, 4u };
    u8 stock_isbin[16] = {0};
    stock_isbin[5] = 1u;
    struct appfw_lut_buf lout;

    for (u32 i = 0u; i < MLUT_ROW_DIRECT_BI_CNT; i++) {
        u32 row = MLUT_ROW_BUILTIN_BASE + i;
        u32 bi  = (u32)DIRECT_ROW_TO_BUILTIN[i];
        mlut_set(row);
        CHECK(mlut_get() == row);
        CHECK(mlut_commit(MLUT_ALIAS_BASE + row) == 1u);
        CHECK(g_host_data.err == MLUT_ERR_OK);
        CHECK(mlut_get() == row);
        CHECK(g_host_data.active_row == row);
        CHECK(g_host_data.active_mode == exp_hud_modes[i]); /* xpan_stills HUD compatibility! */
        CHECK(g_host_data.builtin_active_id == bi + 1u);
        CHECK(g_host_data.builtin_cached_id == bi + 1u);
        CHECK(g_host_data.builtin_hw_idx == 15u);
        CHECK(g_host_data.builtin_synth_cnt == i + 1u);
        CHECK(g_sel_lut_val == 18u && g_disp_lut_val == MLUT_DISP_LUT_ON);
        CHECK(g_user_exist[15] == 1u && g_user_insig[15] == 1u);
        CHECK(g_last_ipc.user_idx == 15u && g_last_ipc.pool_id == 0x62Au && g_last_ipc.is_ipsx_bin == 1u);
        CHECK(g_last_vfx.select_lut == 18u && g_last_vfx.l3d_size == 0xBB80u && g_last_vfx.reg_size == 0x7Cu);
        CHECK(g_last_base_pic.select_lut == 18u && g_last_base_pic.is_exist_user_lut == 1u);
        CHECK(g_last_apply_lut.apply_lut == MLUT_DISP_LUT_ON && g_last_mpr_disp.apply_lut == MLUT_DISP_LUT_ON);
        CHECK(strcmp(g_host_data.toast_text, exp_direct_toasts[i]) == 0);
        CHECK(memcmp(g_last_dmm_data, ref_bi[bi], MLUT_IPSX_BIN_SIZE) == 0);

        u32 prev_sl = g_stock_load_calls, prev_sr = g_stock_remove_calls;
        memset(&lout, 0, sizeof(lout));
        CHECK(mlut_hook_load(15u, &lout) == 1u);
        CHECK(g_stock_load_calls == prev_sl && lout.size == MLUT_IPSX_BIN_SIZE);
        CHECK(lout.ptr == (u8 *)g_host_data.builtin_ptr);
        CHECK(mlut_hook_exist(15u) == 0u && g_stock_remove_calls == prev_sr);
        u8 *ov = mlut_hook_isbin(stock_isbin);
        CHECK(ov == g_host_data.is_bin_overlay_bi);
        CHECK(ov[15] == 1u && ov[5] == 1u && ov[0] == 0u && stock_isbin[15] == 0u);
        CHECK(mlut_hook_load(2u, &lout) == 1u && g_stock_load_calls == prev_sl + 1u);
    }

    /* 4b. Row 9 Dynamic Print/DP Bank Toggle (Kodak 2383 D55 <-> Mono Clip Check) + Label Update! */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_BANK) == 1u);
    CHECK(mlut_get() == MLUT_ROW_BANK && g_host_data.bank_idx == 0u);
    CHECK(g_host_data.builtin_active_id == MLUT_BUILTIN_KODAK2383_D55 + 1u);
    CHECK(g_host_data.active_mode == 4u);
    CHECK(strcmp(g_host_data.toast_text, "MLUT * KODAK 2383 D55") == 0);
    CHECK(strcmp(g_bank_label, "2383 D55 [Next]") == 0);
    CHECK(memcmp(g_last_dmm_data, ref_bi[MLUT_BUILTIN_KODAK2383_D55], MLUT_IPSX_BIN_SIZE) == 0);

    /* Re-committing Row 9 while on Row 9 advances to Bank[1] = Mono Clip Check! */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_BANK) == 1u);
    CHECK(mlut_get() == MLUT_ROW_BANK && g_host_data.bank_idx == 1u);
    CHECK(g_host_data.builtin_active_id == MLUT_BUILTIN_MONO_CLIP + 1u);
    CHECK(g_host_data.active_mode == 6u);
    CHECK(strcmp(g_host_data.toast_text, "MLUT * MONO CLIP CHECK") == 0);
    CHECK(strcmp(g_bank_label, "Mono Clip [Next]") == 0);
    CHECK(memcmp(g_last_dmm_data, ref_bi[MLUT_BUILTIN_MONO_CLIP], MLUT_IPSX_BIN_SIZE) == 0);

    /* Cache hit test: re-activating CineStill 800T after another LUT? Let's test cache hit on Tri-X! */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + 6u) == 1u); /* Tri-X */
    u32 synth_before = g_host_data.builtin_synth_cnt;
    CHECK(mlut_commit(MLUT_ALIAS_BASE + 6u) == 1u); /* Tri-X again -> cache hit! */
    CHECK(g_host_data.builtin_synth_cnt == synth_before);

    /* Custom Key cycle with ZERO USB/SD RAM slots: Off -> S-709 -> 7 Direct -> 2 Bank -> Off */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_OFF) == 1u);
    CHECK(g_host_data.builtin_active_id == 0u && g_disp_lut_val == MLUT_DISP_LUT_OFF);
    CHECK(g_last_apply_lut.apply_lut == MLUT_DISP_LUT_OFF && g_last_mpr_disp.apply_lut == MLUT_DISP_LUT_OFF);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_S709);
    CHECK(g_disp_lut_val == MLUT_DISP_LUT_ON && g_sel_lut_val == 0u);
    CHECK(g_last_base_pic.select_lut == 0u && g_last_base_pic.is_exist_user_lut == 0u);
    CHECK(g_last_apply_lut.apply_lut == MLUT_DISP_LUT_ON && g_last_mpr_disp.apply_lut == MLUT_DISP_LUT_ON);
    for (u32 i = 0u; i < MLUT_ROW_DIRECT_BI_CNT; i++) {
        CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_BUILTIN_BASE + i);
    }
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_BANK && g_host_data.bank_idx == 0u); /* 2383 D55 */
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_BANK && g_host_data.bank_idx == 1u); /* Mono Clip */
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_OFF);

    /* 5. Empty RAM slot refusal */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_RAM_BASE + 0u) == 0u);
    CHECK(g_host_data.err == MLUT_ERR_EMPTY_SLOT);
    CHECK(strcmp(g_host_data.toast_text, "MLUT * RAM #1 EMPTY") == 0);

    /* 6. Read-only SD .cube -> RAM import + USB coexistence */
    g_sd_files[0].name = "Helios2383.cube"; g_sd_files[0].data = c33; g_sd_files[0].len = c33_len;
    g_sd_files[1].name = "Film17.cube";     g_sd_files[1].data = c17; g_sd_files[1].len = c17_len;
    g_sd_count = 2u;
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_SD_IMPORT) == 1u);
    CHECK(g_host_data.err == MLUT_ERR_OK && g_host_data.sd_imports == 2u && g_host_data.valid_mask == 0x3u);
    CHECK(strcmp(g_host_data.toast_text, "SD IMPORT * 2 LUT -> RAM") == 0);

    struct mlut_ram_pool *pool = get_pool_existing(&g_host_data);
    CHECK(pool != NULL && pool->magic == MLUT_POOL_MAGIC);
    CHECK(max_ipsx_q13_diff(pool->slots[0], o33, NULL) <= 1u);
    CHECK(memcmp(pool->slots[1], o17, MLUT_IPSX_BIN_SIZE) == 0);
    CHECK(strncmp(g_slot_labels[0], "#1:", 3) == 0 && strncmp(g_slot_labels[1], "#2:", 3) == 0);

    /* Populate slot #16 (idx=15) too — verify built-in picks free slot #15 (idx=14) and NEVER touches slot #16! */
    memcpy(pool->slots[15], ofc, MLUT_IPSX_BIN_SIZE);
    snprintf(pool->names[15], sizeof(pool->names[15]), "USB_Slot16");
    pool->valid_mask |= (1u << 15u);
    g_host_data.valid_mask = pool->valid_mask;
    g_host_data.label_dirty_mask |= (1u << 15u);
    CHECK(mlut_avail() == 0u);
    CHECK(strcmp(g_slot_labels[15], "#16:USB_Slot16") == 0);

    CHECK(mlut_commit(MLUT_ALIAS_BASE + 4u) == 1u); /* Kodak 2383 D65 */
    CHECK(g_host_data.builtin_hw_idx == 14u);       /* avoided populated slot 15! */
    CHECK(memcmp(pool->slots[15], ofc, MLUT_IPSX_BIN_SIZE) == 0);

    /* Populate ALL 16 slots — verify built-in still works via hook priority AND NEVER overwrites pool->slots[15]! */
    pool->valid_mask = 0xFFFFu;
    CHECK(mlut_commit(MLUT_ALIAS_BASE + 2u) == 1u); /* EL Zone */
    CHECK(g_host_data.builtin_hw_idx == 15u);
    CHECK(memcmp(pool->slots[15], ofc, MLUT_IPSX_BIN_SIZE) == 0);
    CHECK(mlut_hook_load(15u, &lout) == 1u && lout.ptr == (u8 *)g_host_data.builtin_ptr);

    /* Switch back to USB RAM slot #16 -> releases built-in, serves ofc, publishes xpan HUD dw[8]==22 ("LUT16")! */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_RAM_BASE + 15u) == 1u);
    CHECK(g_host_data.builtin_active_id == 0u);
    CHECK(g_host_data.active_row == MLUT_ROW_RAM_BASE + 15u);
    CHECK(g_host_data.active_mode == MLUT_HUD_RAM_BASE + 15u); /* 22 -> xpan_stills "LUT16"! */
    CHECK(memcmp(g_last_dmm_data, ofc, MLUT_IPSX_BIN_SIZE) == 0);
    CHECK(mlut_hook_load(15u, &lout) == 1u && lout.ptr == pool->slots[15]);
    CHECK(strcmp(g_host_data.toast_text, "MLUT * USB_SLOT16 [#16]") == 0);

    /* 7. Full Custom Key Cycle with 9 Menu Built-ins + Populated RAM Slots {0, 1, 15} */
    pool->valid_mask = (1u << 0u) | (1u << 1u) | (1u << 15u);
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_OFF) == 1u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_S709);
    for (u32 i = 0u; i < MLUT_ROW_DIRECT_BI_CNT; i++) {
        CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_BUILTIN_BASE + i);
    }
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_BANK && g_host_data.bank_idx == 0u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_BANK && g_host_data.bank_idx == 1u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_RAM_BASE + 0u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_RAM_BASE + 1u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_RAM_BASE + 15u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_OFF);

    /* 8. Wave 23 UXMB v1 Toast Bus Verification */
    memset(&g_ux_bus, 0, sizeof(g_ux_bus));
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_OFF) == 1u);
    CHECK(g_ux_bus.magic == UXMB_MAGIC && g_ux_bus.version == UXMB_VERSION && g_ux_bus.write_seq == 1u);
    CHECK(g_ux_bus.slots[0].accent == UX_ACCENT_SLATE && strcmp(g_ux_bus.slots[0].text, "MLUT * OFF (STOCK LOG)") == 0);
    CHECK(mlut_commit(MLUT_ALIAS_BASE + 7u) == 1u); /* Fujifilm 3513DI */
    CHECK(g_ux_bus.slots[0].accent == UX_ACCENT_TEAL && strcmp(g_ux_bus.slots[0].text, "MLUT * FUJIFILM 3513DI") == 0);
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_RAM_BASE + 15u) == 1u);
    CHECK(g_ux_bus.slots[0].accent == UX_ACCENT_CYAN && strcmp(g_ux_bus.slots[0].text, "MLUT * USB_SLOT16 [#16]") == 0);

    /* 9. Wave 23B/27 MLSP Tier A Scope Override & Atomic Restore (Ver. 2.01 real polarities!) */
    g_sysmode = 3u;
    g_gen_mode_val = 1u;
    g_log_shoot_val = 0u; g_embed_lut_val = MLUT_EMBED_LUT_OFF;
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_IRESPEC) == 0u);
    CHECK(g_host_data.scope_peer.log_guard_blocks == 1u && mlut_scope_override(MLUT_SCOPE_CMD_QUERY, 0u) == 0u);

    /* Real Ver. 2.01 Embed LUT polarity: 0 = ON (MUST REFUSE!), 2 = INVALID (MUST REFUSE!), 1 = OFF (SAFE!) */
    g_log_shoot_val = 1u; g_embed_lut_val = MLUT_EMBED_LUT_ON;
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_ARRIFC) == 0u);
    CHECK(g_host_data.scope_peer.embed_guard_blocks == 1u && mlut_scope_override(MLUT_SCOPE_CMD_QUERY, 0u) == 0u);

    g_embed_lut_val = MLUT_EMBED_LUT_INVALID;
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_ELZONE) == 0u);
    CHECK(g_host_data.scope_peer.embed_guard_blocks == 2u && mlut_scope_override(MLUT_SCOPE_CMD_QUERY, 0u) == 0u);

    /* general_shooting_mode == 0 (Still) MUST REFUSE Tier A! */
    g_embed_lut_val = MLUT_EMBED_LUT_OFF;
    g_gen_mode_val = 0u;
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_ARRIFC) == 0u);
    g_gen_mode_val = 1u;

    /* Display LUT IPC failure (PID 0x4154 error) MUST fail Tier A enter cleanly so scope_osd uses Tier B! */
    g_apply_lut_ret = 7u;
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_ARRIFC) == 0u);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_QUERY, 0u) == 0u);
    g_apply_lut_ret = 0u;

    /* Restore RAM slot #16 after IRE Spectrum -> Astro Red (verifies PID 0x4157 + 0x4154 + video_set_disp_lut!) */
    g_embed_lut_val = MLUT_EMBED_LUT_OFF;
    u32 bp_before = g_base_pic_calls, al_before = g_apply_lut_calls, vd_before = g_mpr_disp_calls;
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_IRESPEC) == 1u);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_QUERY, 0u) == 1u);
    CHECK(g_disp_lut_val == MLUT_DISP_LUT_ON);
    CHECK(g_base_pic_calls == bp_before + 1u && g_last_base_pic.is_exist_user_lut == 1u);
    CHECK(g_apply_lut_calls == al_before + 1u && g_last_apply_lut.apply_lut == MLUT_DISP_LUT_ON);
    CHECK(g_mpr_disp_calls == vd_before + 1u && g_last_mpr_disp.apply_lut == MLUT_DISP_LUT_ON);
    CHECK(g_host_data.scope_peer.saved_ram_slot == 15u);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_ASTRORED) == 1u);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_RESTORE, 0u) == 1u);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_QUERY, 0u) == 0u);
    CHECK(g_host_data.builtin_active_id == 0u && pool->active_slot == 15u);
    CHECK(memcmp(g_last_dmm_data, ofc, MLUT_IPSX_BIN_SIZE) == 0);

    /* Enter Tier A from Stock Off (Display LUT = OFF [1]) -> activates Display LUT ON (0) -> Restore turns Display LUT OFF (1)! */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_OFF) == 1u);
    CHECK(g_disp_lut_val == MLUT_DISP_LUT_OFF);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_ARRIFC) == 1u);
    CHECK(g_disp_lut_val == MLUT_DISP_LUT_ON && g_last_apply_lut.apply_lut == MLUT_DISP_LUT_ON);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_RESTORE, 0u) == 1u);
    CHECK(g_disp_lut_val == MLUT_DISP_LUT_OFF && g_last_apply_lut.apply_lut == MLUT_DISP_LUT_OFF &&
          g_last_mpr_disp.apply_lut == MLUT_DISP_LUT_OFF);

    /* Restore new v4 built-in Fujifilm 3513DI (id=8) atomically after EL Zone Tier A scope! */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + 7u) == 1u); /* Fujifilm 3513DI */
    CHECK(g_host_data.builtin_active_id == MLUT_BUILTIN_FUJI3513 + 1u);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_ELZONE) == 1u);
    CHECK(memcmp(g_last_dmm_data, ref_bi[MLUT_BUILTIN_ELZONE], MLUT_IPSX_BIN_SIZE) == 0);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_RESTORE, 0u) == 1u);
    CHECK(g_host_data.builtin_active_id == MLUT_BUILTIN_FUJI3513 + 1u);
    CHECK(memcmp(g_last_dmm_data, ref_bi[MLUT_BUILTIN_FUJI3513], MLUT_IPSX_BIN_SIZE) == 0);

    /* Restore Stock Off (DispLUT=OFF [1]) after Astro Red */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_OFF) == 1u);
    CHECK(g_disp_lut_val == MLUT_DISP_LUT_OFF);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_ASTRORED) == 1u);
    CHECK(g_disp_lut_val == MLUT_DISP_LUT_ON);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_RESTORE, 0u) == 1u);
    CHECK(g_disp_lut_val == MLUT_DISP_LUT_OFF && g_host_data.builtin_active_id == 0u);

    /* Wave 45.2 External Peer Slot ('MLTX' @ +0x0680 for melanin_tone_c2_v1 slot 14) */
    g_host_data.ext_peer.hw_idx   = 14u;
    g_host_data.ext_peer.ipsx_ptr = (u64)(size_t)ofc;
    g_host_data.ext_peer.magic    = MLUT_EXT_PEER_MAGIC;
    g_host_data.ext_peer.active   = 1u;
    {
        u32 sl_before = g_stock_load_calls, sr_before = g_stock_remove_calls;
        memset(&lout, 0, sizeof(lout));
        CHECK(mlut_hook_load(14u, &lout) == 1u && lout.ptr == ofc && lout.size == MLUT_IPSX_BIN_SIZE);
        CHECK(g_stock_load_calls == sl_before);
        CHECK(mlut_hook_exist(14u) == 0u && g_stock_remove_calls == sr_before);
        u8 st_zero[16] = {0};
        u8 *ov_ep = mlut_hook_isbin(st_zero);
        CHECK(ov_ep != NULL && ov_ep[14] == 1u && st_zero[14] == 0u);
        /* Explicit mlut_commit clears ext_peer.active cleanly */
        CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_OFF) == 1u);
        CHECK(g_host_data.ext_peer.active == 0u);
    }

    free((void *)g_host_data.builtin_ptr);
    free(pool);
    free(c33); free(o33); free(c17); free(o17); free(cfc); free(ofc);
    for (u32 bi = 0u; bi < MLUT_NBUILTINS_V4; bi++) free(ref_bi[bi]);

    printf("ALL %d PURE-C INTEGER ASSERTIONS PASSED (11/11 built-in 20^3 IPSX MLUTs 0-LSB exact [%u diffs], "
           "8000/8000 scotopic Astro Red, 27-row bank, 16-slot USB coexistence, MLSP atomic restore)!\n",
           g_asserts, worst_q_all);
    return 0;
}
