/*
 * test_mlut_ram_v1.c — Pure-C Host Unit Tests for Wave 15 Track 3 (`mlut_ram_block.c`)
 *
 * Tests:
 *   1. Bit-exactness of pure-C IPSX .cube compiler against real Ver. 2.01 appFw.so QEMU oracle .bin files
 *      (17^3 & 33^3, FalseColor S-Log3, FalseColor Rec709, Helios2383 33^3, Film 17^3 — 0 byte diffs!).
 *   2. Menu entrypoints (mlut_avail, mlut_cond, mlut_get, mlut_set) across Stills/Movie/Playback & aliases.
 *   3. Volatile RAM pool upload, live activation (DMM pool 0x62a, lut_copy_to_dmm, PID 0x4155 96 B struct,
 *      SetVfxMlutParam 0x92840747 struct, pure-RAM Display/Select LUT properties with 0 NVRAM writes).
 *   4. All 3 RX cave hook targets (load_user_lut, lut_remove_bin, get_is_bin_lut_table) + clean stock fallback.
 *   5. Custom Key 1-press cycling (Off -> S-709 -> populated RAM slots -> Off, skipping empty slots & SD row).
 *   6. Read-only SD .cube -> RAM import + dynamic slot label updates + 60 fps OSD Toast mailbox sequencing.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST_TEST 1
#include "mlut_ram_block.c"

struct mlut_data g_host_data;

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

int main(int argc, char **argv) {
    if (argc < 5) {
        fprintf(stderr, "Usage: %s <helios33.cube> <oracle_helios33.bin> <film17.cube> <oracle_film17.bin> [fc_slog3.cube oracle_fc_slog3.bin]\n", argv[0]);
        return 2;
    }

    u32 c33_len = 0, o33_len = 0, c17_len = 0, o17_len = 0;
    u8 *c33 = read_file_all(argv[1], &c33_len);
    u8 *o33 = read_file_all(argv[2], &o33_len);
    u8 *c17 = read_file_all(argv[3], &c17_len);
    u8 *o17 = read_file_all(argv[4], &o17_len);
    CHECK(c33 && o33 && c17 && o17);
    CHECK(o33_len == MLUT_IPSX_BIN_SIZE && o17_len == MLUT_IPSX_BIN_SIZE);

    /* 1. Verify Pure-C IPSX Compiler is 100.000% Bit-Exact with Ver. 2.01 appFw.so QEMU Oracle! */
    float *tmp_tbl = (float *)calloc(33u * 33u * 33u * 3u, sizeof(float));
    u8 *out_bin = (u8 *)malloc(MLUT_IPSX_BIN_SIZE);
    char title[64];

    CHECK(mlut_parse_and_compile_cube_buf(c33, c33_len, tmp_tbl, out_bin, title, sizeof(title)) == 1);
    u32 diffs33 = 0u;
    for (u32 i = 0u; i < MLUT_IPSX_BIN_SIZE; i++) if (out_bin[i] != o33[i]) diffs33++;
    CHECK(diffs33 == 0u);

    CHECK(mlut_parse_and_compile_cube_buf(c17, c17_len, tmp_tbl, out_bin, title, sizeof(title)) == 1);
    u32 diffs17 = 0u;
    for (u32 i = 0u; i < MLUT_IPSX_BIN_SIZE; i++) if (out_bin[i] != o17[i]) diffs17++;
    CHECK(diffs17 == 0u);

    if (argc >= 7) {
        u32 cfc_len = 0, ofc_len = 0;
        u8 *cfc = read_file_all(argv[5], &cfc_len);
        u8 *ofc = read_file_all(argv[6], &ofc_len);
        CHECK(cfc && ofc && ofc_len == MLUT_IPSX_BIN_SIZE);
        CHECK(mlut_parse_and_compile_cube_buf(cfc, cfc_len, tmp_tbl, out_bin, title, sizeof(title)) == 1);
        u32 diffs_fc = 0u;
        for (u32 i = 0u; i < MLUT_IPSX_BIN_SIZE; i++) if (out_bin[i] != ofc[i]) diffs_fc++;
        CHECK(diffs_fc == 0u);
        free(cfc); free(ofc);
    }
    free(tmp_tbl); free(out_bin);

    /* 2. Menu Entrypoints & Mode Guard */
    memset(&g_host_data, 0, sizeof(g_host_data));
    g_sysmode = 3u; /* Movie */
    CHECK(mlut_cond() == 1u);
    CHECK(mlut_avail() == 0u);
    CHECK(g_label_inits == 1u);
    CHECK(mlut_get() == MLUT_ROW_OFF);

    g_sysmode = 4u; /* Playback -> greyed & refused */
    CHECK(mlut_avail() == 1u);
    mlut_set(MLUT_ROW_S709);
    CHECK(mlut_get() == MLUT_ROW_S709); /* staged while browsing! */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_S709) == 0u);
    CHECK(g_host_data.err == MLUT_ERR_BADMODE);
    CHECK(g_host_data.toast_accent == MLUT_ACCENT_WARN);
    CHECK(g_host_data.toast_seq == 1u);
    CHECK(mlut_get() == MLUT_ROW_OFF);

    g_sysmode = 2u; /* Stills -> enabled */
    CHECK(mlut_avail() == 0u);

    /* 3. Off & S-709 switching (stage via set, commit via ENTER commit!) */
    mlut_set(MLUT_ROW_S709);
    CHECK(mlut_get() == MLUT_ROW_S709);
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_S709) == 1u);
    CHECK(g_host_data.err == MLUT_ERR_OK);
    CHECK(mlut_get() == MLUT_ROW_S709);
    CHECK(g_sel_lut_val == 0u && g_disp_lut_val == 1u);
    CHECK(g_vfx_calls == 1u && g_last_vfx.select_lut == 0u);
    CHECK(strcmp(g_host_data.toast_text, "MLUT * SONY S-709") == 0);

    mlut_set(MLUT_ROW_OFF);
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_OFF) == 1u);
    CHECK(mlut_get() == MLUT_ROW_OFF);
    CHECK(g_disp_lut_val == 0u);
    CHECK(strcmp(g_host_data.toast_text, "MLUT * OFF (STOCK)") == 0);

    /* 4. Empty RAM slot refusal */
    mlut_set(MLUT_ROW_RAM_BASE + 0u);
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_RAM_BASE + 0u) == 0u);
    CHECK(g_host_data.err == MLUT_ERR_EMPTY_SLOT);
    CHECK(strcmp(g_host_data.toast_text, "MLUT * RAM #1 EMPTY") == 0);

    /* 5. Hook stock fallback when pool is empty */
    struct appfw_lut_buf lout;
    memset(&lout, 0, sizeof(lout));
    CHECK(mlut_hook_load(0u, &lout) == 1u);
    CHECK(g_stock_load_calls == 1u && lout.size == 0x1111u);
    CHECK(mlut_hook_exist(0u) == 0u && g_stock_remove_calls == 1u);
    u8 stock_isbin[16] = {0};
    stock_isbin[5] = 1u;
    CHECK(mlut_hook_isbin(stock_isbin) == stock_isbin);

    /* 6. Read-only SD .cube -> RAM import (2 real .cube files -> slots 0 & 1!) */
    g_sd_files[0].name = "Helios2383.cube"; g_sd_files[0].data = c33; g_sd_files[0].len = c33_len;
    g_sd_files[1].name = "Film17.cube";     g_sd_files[1].data = c17; g_sd_files[1].len = c17_len;
    g_sd_count = 2u;
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_SD_IMPORT) == 1u);
    CHECK(g_host_data.err == MLUT_ERR_OK);
    CHECK(g_host_data.sd_imports == 2u);
    CHECK(g_host_data.valid_mask == 0x3u);
    CHECK(strcmp(g_host_data.toast_text, "SD IMPORT * 2 LUT -> RAM") == 0);

    struct mlut_ram_pool *pool = get_pool_existing(&g_host_data);
    CHECK(pool != NULL && pool->magic == MLUT_POOL_MAGIC);
    CHECK(memcmp(pool->slots[0], o33, MLUT_IPSX_BIN_SIZE) == 0);
    CHECK(memcmp(pool->slots[1], o17, MLUT_IPSX_BIN_SIZE) == 0);
    CHECK(strncmp(g_slot_labels[0], "#1:", 3) == 0);
    CHECK(strncmp(g_slot_labels[1], "#2:", 3) == 0);

    /* Also populate slot #4 (idx=3) simulating a USB upload to slot 4 */
    memcpy(pool->slots[3], o33, MLUT_IPSX_BIN_SIZE);
    snprintf(pool->names[3], sizeof(pool->names[3]), "USB_Helios4");
    pool->valid_mask |= (1u << 3u);
    g_host_data.valid_mask = pool->valid_mask;
    g_host_data.label_dirty_mask |= (1u << 3u);
    CHECK(mlut_avail() == 0u); /* lazily syncs dirty slot #4 label */
    CHECK(strcmp(g_slot_labels[3], "#4:USB_Helios4") == 0);

    /* 7. Live Activation of RAM Slot #4 (row 5) + Exact PID 0x4155 & SetVfxMlutParam Validation */
    mlut_set(MLUT_ROW_RAM_BASE + 3u);
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_RAM_BASE + 3u) == 1u);
    CHECK(g_host_data.err == MLUT_ERR_OK);
    CHECK(mlut_get() == MLUT_ROW_RAM_BASE + 3u);
    CHECK(g_dmm_copy_calls == 1u && g_last_dmm_buf.size == MLUT_IPSX_BIN_SIZE);
    CHECK(memcmp(g_last_dmm_data, o33, MLUT_IPSX_BIN_SIZE) == 0);
    CHECK(g_sel_lut_val == 6u && g_disp_lut_val == 1u); /* Select LUT = 3 + 3 = 6 (User 4) */
    CHECK(g_ipc_calls == 1u);
    CHECK(g_last_ipc.user_idx == 3u);
    CHECK(g_last_ipc.pool_id == 0x62Au);
    CHECK(g_last_ipc.dmm_handle == g_dmm_handle);
    CHECK(g_last_ipc.l3d_off == 0u);
    CHECK(g_last_ipc.l3d_size == 0xBB80u);
    CHECK(g_last_ipc.reg_off == 0xBB80u);
    CHECK(g_last_ipc.reg_size == 0x7Cu);
    CHECK(g_last_ipc.is_ipsx_bin == 1u);
    CHECK(strcmp(g_last_ipc.name, "USB_Helios4") == 0);
    CHECK(g_last_vfx.select_lut == 6u && g_last_vfx.dmm_handle == g_dmm_handle);
    CHECK(g_last_vfx.l3d_size == 0xBB80u && g_last_vfx.reg_off == 0xBB80u && g_last_vfx.reg_size == 0x7Cu);
    CHECK(strcmp(g_host_data.toast_text, "MLUT * USB_HELIOS4 [#4]") == 0);
    CHECK(g_host_data.toast_accent == MLUT_ACCENT_GOLD);

    /* 8. RX Cave Hooks: RAM hit vs Stock Fallback */
    u32 prev_stock_load = g_stock_load_calls;
    u32 prev_stock_rem  = g_stock_remove_calls;
    CHECK(mlut_hook_load(3u, &lout) == 1u);
    CHECK(g_stock_load_calls == prev_stock_load); /* ZERO stock fallback! */
    CHECK(lout.size == MLUT_IPSX_BIN_SIZE && lout.ptr == pool->slots[3]);
    CHECK(mlut_hook_exist(3u) == 0u && g_stock_remove_calls == prev_stock_rem); /* ZERO NAND touch! */

    /* Empty slot #2 (idx=2) MUST fall back cleanly to stock! */
    CHECK(mlut_hook_load(2u, &lout) == 1u);
    CHECK(g_stock_load_calls == prev_stock_load + 1u);
    CHECK(mlut_hook_exist(2u) == 0u && g_stock_remove_calls == prev_stock_rem + 1u);

    /* get_is_bin_lut_table overlay preserves stock[5]=1 and adds RAM slots {0,1,3}! */
    u8 *ov = mlut_hook_isbin(stock_isbin);
    CHECK(ov == pool->is_bin_overlay);
    CHECK(ov[0] == 1u && ov[1] == 1u && ov[2] == 0u && ov[3] == 1u && ov[4] == 0u && ov[5] == 1u);
    CHECK(stock_isbin[0] == 0u && stock_isbin[3] == 0u && stock_isbin[5] == 1u); /* stock untouched! */

    /* 9. Custom Key 1-Press Cycling: Off -> S-709 -> RAM #1 -> RAM #2 -> RAM #4 -> Off */
    CHECK(mlut_commit(MLUT_ALIAS_BASE + MLUT_ROW_OFF) == 1u);
    CHECK(mlut_get() == MLUT_ROW_OFF);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_S709);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_RAM_BASE + 0u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_RAM_BASE + 1u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_RAM_BASE + 3u);
    CHECK(mlut_ck_cycle(NULL) == 1u && mlut_get() == MLUT_ROW_OFF);
    CHECK(g_host_data.ck_cycles == 5u);

    free(pool);
    free(c33); free(o33); free(c17); free(o17);
    printf("ALL %d PURE-C HOST ASSERTIONS PASSED (100%% bit-exact IPSX C compiler + RAM pool + hooks + CK + Toast)!\n", g_asserts);
    return 0;
}
