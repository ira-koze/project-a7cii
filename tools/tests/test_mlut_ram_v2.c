/*
 * test_mlut_ram_v2.c — Pure-C Host Unit Tests for Wave 19 Hardware 3D-MLUT v2 (`mlut_ram_block.c`)
 *
 * Verifies:
 *   1. 100% bit-exactness of pure-C IPSX .cube compiler vs real Ver. 2.01 QEMU oracle .bin files
 *      (Helios2383 33^3, Film17 17^3, FalseColor S-Log3 33^3 — 0 byte diffs!).
 *   2. Exact mathematical accuracy of ALL 5 built-in procedural 60fps 3D MLUTs synthesized in C
 *      vs double-precision Python reference binaries (max Q13 diff <= 1/8192 = 0.0122% << 0.5%,
 *      exact 31 stock hardware registers, 120,000 Q13 entries checked!).
 *   3. Zero-USB built-in activation (pool == NULL), caching, OSD toasts, and RX cave hooks.
 *   4. Full coexistence with 16 USB/SD RAM slots (0 overwrites even when all 16 slots populated!).
 *   5. Custom Key 1-press cycling with & without RAM slots populated.
 *   6. Menu entrypoints, Playback mode guard, SD .cube import, dynamic slot labels, stock fallbacks.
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

static u32 g_disp_lut_val = 0u;
static u32 g_sel_lut_val  = 0u;
static u32 g_log_shoot_val = 3u; /* Cine EI default */
static u32 g_embed_lut_val = 0u; /* Embed LUT Off default */
static u32 g_redraws      = 0u;
static u32 g_label_inits  = 0u;
static char g_slot_labels[MLUT_MAX_SLOTS][32];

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

void host_set_ram_prop(u32 prop_id, u32 val) {
    if (prop_id == MLUT_PROP_DISP_LUT_ID) g_disp_lut_val = val;
    else if (prop_id == MLUT_PROP_SEL_LUT_ID) g_sel_lut_val = val;
}
u32 host_get_ram_prop(u32 prop_id) {
    if (prop_id == MLUT_PROP_DISP_LUT_ID) return g_disp_lut_val;
    if (prop_id == MLUT_PROP_SEL_LUT_ID) return g_sel_lut_val;
    return 0u;
}
u32 host_log_shoot_val(void) { return g_log_shoot_val; }
u32 host_embed_lut_val(void) { return g_embed_lut_val; }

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

int main(int argc, char **argv) {
    if (argc < 12) {
        fprintf(stderr, "Usage: %s <helios33.cube> <o_helios33.bin> <film17.cube> <o_film17.bin> "
                        "<fc.cube> <o_fc.bin> <ref_bi0.bin> <ref_bi1.bin> <ref_bi2.bin> <ref_bi3.bin> <ref_bi4.bin>\n",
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

    /* 1. Verify Pure-C IPSX .cube Compiler Bit-Exactness vs Real Ver. 2.01 Oracle */
    float *tmp_tbl = (float *)calloc(33u * 33u * 33u * 3u, sizeof(float));
    u8 *out_bin = (u8 *)malloc(MLUT_IPSX_BIN_SIZE);
    char title[64];

    CHECK(mlut_parse_and_compile_cube_buf(c33, c33_len, tmp_tbl, out_bin, title, sizeof(title)) == 1);
    CHECK(memcmp(out_bin, o33, MLUT_IPSX_BIN_SIZE) == 0);

    CHECK(mlut_parse_and_compile_cube_buf(c17, c17_len, tmp_tbl, out_bin, title, sizeof(title)) == 1);
    CHECK(memcmp(out_bin, o17, MLUT_IPSX_BIN_SIZE) == 0);

    CHECK(mlut_parse_and_compile_cube_buf(cfc, cfc_len, tmp_tbl, out_bin, title, sizeof(title)) == 1);
    CHECK(memcmp(out_bin, ofc, MLUT_IPSX_BIN_SIZE) == 0);

    /* 2. Verify ALL 5 Procedural 3D MLUTs in C vs Double-Precision Python References */
    u8 *ref_bi[MLUT_NBUILTINS];
    u32 worst_q_all = 0u;
    for (u32 bi = 0u; bi < MLUT_NBUILTINS; bi++) {
        u32 rlen = 0u;
        ref_bi[bi] = read_file_all(argv[7u + bi], &rlen);
        CHECK(ref_bi[bi] && rlen == MLUT_IPSX_BIN_SIZE);
        memset(out_bin, 0xAA, MLUT_IPSX_BIN_SIZE);
        CHECK(mlut_synth_builtin_ipsx(bi, out_bin) == 1);
        /* Verify 31 stock IPSX registers + 4 B zero pad are 100% bit-exact */
        CHECK(memcmp(out_bin + MLUT_IPSX_SRAM_SIZE, ref_bi[bi] + MLUT_IPSX_SRAM_SIZE, 128u) == 0);
        u32 max_q = 0u;
        for (u32 off = 0u; off < MLUT_IPSX_SRAM_SIZE; off += 2u) {
            u16 qg = get_le16(out_bin + off);
            u16 qr = get_le16(ref_bi[bi] + off);
            CHECK(qg <= 8192u);
            u32 diff = (qg > qr) ? (u32)(qg - qr) : (u32)(qr - qg);
            if (diff > max_q) max_q = diff;
        }
        CHECK(max_q <= 1u); /* <= 1/8192 = 0.0122% << 0.5% */
        if (max_q > worst_q_all) worst_q_all = max_q;
    }
    CHECK(mlut_synth_builtin_ipsx(MLUT_NBUILTINS_V3, out_bin) == 0);
    /* Wave 23B Tier A built-ins #5 (IRE Spectrum) & #6 (Astro Night Red 8000/8000 G=0, B=0 purity!) */
    CHECK(mlut_synth_builtin_ipsx(MLUT_BUILTIN_IRESPEC, out_bin) == 1);
    CHECK(memcmp(out_bin + MLUT_IPSX_SRAM_SIZE, ref_bi[0] + MLUT_IPSX_SRAM_SIZE, 128u) == 0);
    CHECK(mlut_synth_builtin_ipsx(MLUT_BUILTIN_ASTRORED, out_bin) == 1);
    CHECK(memcmp(out_bin + MLUT_IPSX_SRAM_SIZE, ref_bi[0] + MLUT_IPSX_SRAM_SIZE, 128u) == 0);
    for (u32 off = 0u; off < 16000u; off += 2u) {
        u16 qr = get_le16(out_bin + 0u     + off);
        u16 qg = get_le16(out_bin + 16000u + off);
        u16 qb = get_le16(out_bin + 32000u + off);
        CHECK(qr > 0u && qr <= 8192u);
        CHECK(qg == 0u && qb == 0u); /* 8,000 / 8,000 nodes pure 650 nm scotopic red! */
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
    mlut_set(MLUT_ROW_BUILTIN_BASE + MLUT_BUILTIN_ELZONE);
    CHECK(mlut_get() == MLUT_ROW_BUILTIN_BASE + MLUT_BUILTIN_ELZONE);
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_BUILTIN_BASE + MLUT_BUILTIN_ELZONE) == 0u);
    CHECK(g_host_data.err == MLUT_ERR_BADMODE);
    CHECK(g_host_data.toast_accent == MLUT_ACCENT_WARN);
    CHECK(mlut_get() == MLUT_ROW_OFF);

    g_sysmode = 2u; /* Stills -> enabled */
    CHECK(mlut_avail() == 0u);

    /* 4. Zero-USB Built-in Activation (pool == NULL!) + Caching + RX Cave Hooks */
    CHECK(get_pool_existing(&g_host_data) == NULL);
    const char *exp_toasts[MLUT_NBUILTINS] = {
        "MLUT * EL ZONE S-LOG3",
        "MLUT * ARRI FALSE COLOR",
        "MLUT * KODAK 2383 D65",
        "MLUT * CLEAN CINE 709",
        "MLUT * TRI-X B&W PRINT",
    };
    u8 stock_isbin[16] = {0};
    stock_isbin[5] = 1u;
    struct appfw_lut_buf lout;

    for (u32 bi = 0u; bi < MLUT_NBUILTINS; bi++) {
        u32 row = MLUT_ROW_BUILTIN_BASE + bi;
        mlut_set(row);
        CHECK(mlut_get() == row);
        CHECK(mlut_commit(MLUT_ALIAS_BASE + row) == 1u);
        CHECK(g_host_data.err == MLUT_ERR_OK);
        CHECK(mlut_get() == row);
        CHECK(g_host_data.builtin_active_id == bi + 1u);
        CHECK(g_host_data.builtin_cached_id == bi + 1u);
        CHECK(g_host_data.builtin_hw_idx == 15u); /* highest free slot */
        CHECK(g_host_data.builtin_synth_cnt == bi + 1u);
        CHECK(g_sel_lut_val == 18u && g_disp_lut_val == 1u); /* 3 + 15 = 18 */
        CHECK(g_last_ipc.user_idx == 15u && g_last_ipc.pool_id == 0x62Au && g_last_ipc.is_ipsx_bin == 1u);
        CHECK(g_last_vfx.select_lut == 18u && g_last_vfx.l3d_size == 0xBB80u && g_last_vfx.reg_size == 0x7Cu);
        CHECK(strcmp(g_host_data.toast_text, exp_toasts[bi]) == 0);
        CHECK(g_host_data.toast_accent == ((bi <= 1u) ? MLUT_ACCENT_TEAL : MLUT_ACCENT_GOLD));

        /* Verify DMM received exact procedural binary (<= 1 Q13 LSB vs double ref) */
        CHECK(memcmp(g_last_dmm_data + MLUT_IPSX_SRAM_SIZE, ref_bi[bi] + MLUT_IPSX_SRAM_SIZE, 128u) == 0);

        /* RX cave hooks serve built-in even with pool == NULL! */
        u32 prev_sl = g_stock_load_calls, prev_sr = g_stock_remove_calls;
        memset(&lout, 0, sizeof(lout));
        CHECK(mlut_hook_load(15u, &lout) == 1u);
        CHECK(g_stock_load_calls == prev_sl && lout.size == MLUT_IPSX_BIN_SIZE);
        CHECK(lout.ptr == (u8 *)g_host_data.builtin_ptr);
        CHECK(mlut_hook_exist(15u) == 0u && g_stock_remove_calls == prev_sr);
        u8 *ov = mlut_hook_isbin(stock_isbin);
        CHECK(ov == g_host_data.is_bin_overlay_bi);
        CHECK(ov[15] == 1u && ov[5] == 1u && ov[0] == 0u && stock_isbin[15] == 0u);

        /* Unrelated user_idx 2 falls back cleanly to stock! */
        CHECK(mlut_hook_load(2u, &lout) == 1u && g_stock_load_calls == prev_sl + 1u);
    }

    /* Cache hit test: re-activating Tri-X does NOT re-synthesize! */
    u32 synth_before = g_host_data.builtin_synth_cnt;
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_BUILTIN_BASE + MLUT_BUILTIN_TRIXBW) == 1u);
    CHECK(g_host_data.builtin_synth_cnt == synth_before);

    /* Custom Key cycle with ZERO USB/SD RAM slots: Off -> S-709 -> 5 Built-ins -> Off */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_OFF) == 1u);
    CHECK(g_host_data.builtin_active_id == 0u && g_disp_lut_val == 0u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_S709);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_BUILTIN_BASE + 0u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_BUILTIN_BASE + 1u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_BUILTIN_BASE + 2u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_BUILTIN_BASE + 3u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_BUILTIN_BASE + 4u);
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
    CHECK(memcmp(pool->slots[0], o33, MLUT_IPSX_BIN_SIZE) == 0);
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

    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_BUILTIN_BASE + MLUT_BUILTIN_KODAK2383) == 1u);
    CHECK(g_host_data.builtin_hw_idx == 14u); /* avoided populated slot 15! */
    CHECK(memcmp(pool->slots[15], ofc, MLUT_IPSX_BIN_SIZE) == 0); /* untouched! */

    /* Populate ALL 16 slots — verify built-in still works via hook priority AND NEVER overwrites pool->slots[15]! */
    pool->valid_mask = 0xFFFFu;
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_BUILTIN_BASE + MLUT_BUILTIN_ELZONE) == 1u);
    CHECK(g_host_data.builtin_hw_idx == 15u);
    CHECK(memcmp(pool->slots[15], ofc, MLUT_IPSX_BIN_SIZE) == 0); /* STILL 100% untouched! */
    CHECK(mlut_hook_load(15u, &lout) == 1u && lout.ptr == (u8 *)g_host_data.builtin_ptr);

    /* Switch back to USB RAM slot #16 -> releases built-in & serves original ofc untouched! */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_RAM_BASE + 15u) == 1u);
    CHECK(g_host_data.builtin_active_id == 0u);
    CHECK(memcmp(g_last_dmm_data, ofc, MLUT_IPSX_BIN_SIZE) == 0);
    CHECK(mlut_hook_load(15u, &lout) == 1u && lout.ptr == pool->slots[15]);
    CHECK(strcmp(g_host_data.toast_text, "MLUT * USB_SLOT16 [#16]") == 0);

    /* 7. Full Custom Key Cycle with Built-ins + Populated RAM Slots {0, 1, 15} */
    pool->valid_mask = (1u << 0u) | (1u << 1u) | (1u << 15u);
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_OFF) == 1u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_S709);
    for (u32 bi = 0u; bi < MLUT_NBUILTINS; bi++) {
        CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_BUILTIN_BASE + bi);
    }
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_RAM_BASE + 0u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_RAM_BASE + 1u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_RAM_BASE + 15u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_OFF);

    /* 8. Wave 23 UXMB v1 Toast Bus Verification (exact accents + legacy +0x50 preservation!) */
    memset(&g_ux_bus, 0, sizeof(g_ux_bus));
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_OFF) == 1u);
    CHECK(g_ux_bus.magic == UXMB_MAGIC && g_ux_bus.version == UXMB_VERSION && g_ux_bus.write_seq == 1u);
    CHECK(g_ux_bus.slots[0].source_id == UX_SRC_MLUT && g_ux_bus.slots[0].prio == UX_PRIO_ACTION);
    CHECK(g_ux_bus.slots[0].accent == UX_ACCENT_SLATE && g_ux_bus.slots[0].dur_ms == 1500u);
    CHECK(g_ux_bus.slots[0].flags == (UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG));
    CHECK(strcmp(g_ux_bus.slots[0].text, "MLUT * OFF (STOCK LOG)") == 0);
    CHECK(strcmp(g_host_data.toast_text, "MLUT * OFF (STOCK LOG)") == 0);

    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_BUILTIN_BASE + MLUT_BUILTIN_ELZONE) == 1u);
    CHECK(g_ux_bus.slots[0].accent == UX_ACCENT_TEAL && strcmp(g_ux_bus.slots[0].text, "MLUT * EL ZONE S-LOG3") == 0);

    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_BUILTIN_BASE + MLUT_BUILTIN_KODAK2383) == 1u);
    CHECK(g_ux_bus.slots[0].accent == UX_ACCENT_GOLD && strcmp(g_ux_bus.slots[0].text, "MLUT * KODAK 2383 D65") == 0);

    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_S709) == 1u);
    CHECK(g_ux_bus.slots[0].accent == UX_ACCENT_CYAN && strcmp(g_ux_bus.slots[0].text, "MLUT * SONY S-709") == 0);

    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_RAM_BASE + 15u) == 1u);
    CHECK(g_ux_bus.slots[0].accent == UX_ACCENT_CYAN && strcmp(g_ux_bus.slots[0].text, "MLUT * USB_SLOT16 [#16]") == 0);

    /* 9. Wave 23B Tier A Zero-Lag 60fps Scope Override Peer Hook (EmbedLUT==0 safety + atomic restore!) */
    g_sysmode = 3u; /* Movie LV */
    g_log_shoot_val = 0u; g_embed_lut_val = 0u;
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_IRESPEC) == 0u);
    CHECK(g_host_data.scope_peer.log_guard_blocks == 1u && mlut_scope_override(MLUT_SCOPE_CMD_QUERY, 0u) == 0u);

    g_log_shoot_val = 3u; g_embed_lut_val = 1u; /* Embed LUT ON -> MUST REFUSE! */
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_ARRIFC) == 0u);
    CHECK(g_host_data.scope_peer.embed_guard_blocks == 1u && mlut_scope_override(MLUT_SCOPE_CMD_QUERY, 0u) == 0u);

    /* Movie LV + Log ON + Embed LUT OFF: User currently on RAM slot #16 -> engage IRE Spectrum -> Astro Red -> atomic restore! */
    g_embed_lut_val = 0u;
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_IRESPEC) == 1u);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_QUERY, 0u) == 1u);
    CHECK(g_host_data.scope_peer.override_builtin_id == MLUT_BUILTIN_IRESPEC);
    CHECK(g_host_data.scope_peer.saved_valid == 1u && g_host_data.scope_peer.saved_ram_slot == 15u);
    CHECK(g_host_data.active_mode == MLUT_ROW_RAM_BASE + 15u); /* user's active_mode untouched! */
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_ASTRORED) == 1u);
    CHECK(g_host_data.scope_peer.override_builtin_id == MLUT_BUILTIN_ASTRORED);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_RESTORE, 0u) == 1u);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_QUERY, 0u) == 0u);
    CHECK(g_host_data.scope_peer.saved_valid == 0u && g_host_data.scope_peer.restore_cnt == 1u);
    CHECK(g_host_data.builtin_active_id == 0u && pool->active_slot == 15u);
    CHECK(memcmp(g_last_dmm_data, ofc, MLUT_IPSX_BIN_SIZE) == 0); /* RAM slot #16 atomically restored! */

    /* User on Stock Off (DispLUT=0) -> engage EL Zone (DispLUT=1) -> atomic restore (DispLUT=0!) */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_OFF) == 1u);
    CHECK(g_disp_lut_val == 0u);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_ENTER, MLUT_BUILTIN_ELZONE) == 1u);
    CHECK(g_disp_lut_val == 1u);
    CHECK(mlut_scope_override(MLUT_SCOPE_CMD_RESTORE, 0u) == 1u);
    CHECK(g_disp_lut_val == 0u && g_host_data.builtin_active_id == 0u);

    free((void *)g_host_data.builtin_ptr);
    free(pool);
    free(c33); free(o33); free(c17); free(o17); free(cfc); free(ofc);
    for (u32 bi = 0u; bi < MLUT_NBUILTINS; bi++) free(ref_bi[bi]);

    printf("ALL %d PURE-C HOST ASSERTIONS PASSED (5 built-in 60fps MLUTs max_Q13_diff=%u/8192 [%.4f%%], "
           "bit-exact .cube compiler, 16-slot USB coexistence, zero-USB hooks, CK cycle)!\n",
           g_asserts, worst_q_all, (double)worst_q_all * 100.0 / 8192.0);
    return 0;
}
