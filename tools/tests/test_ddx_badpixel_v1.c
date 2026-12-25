/*
 * test_ddx_badpixel_v1.c — Host x86_64 & WSL2 QEMU AArch64 Cortex-A53 Unit/Fuzz Test Suite
 *                          for Project a7C II v33.0 `ddx_badpixel_c2_v1`
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#define HOST_TEST 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ddx_badpixel_block.c"

static int g_checks = 0;
#define CHK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d] %s\n", __FILE__, __LINE__, msg); \
        exit(1); \
    } \
} while (0)

/* ------------------------------------------------------------------ Simulated CP RAM & AppFw Harness */
#define SIM_POOL0_VA   0x04000000u
#define SIM_POOL0_CAP  0x00180000u /* 1.5 MB factory pool */
#define SIM_POOL1_VA   0x01F59A30u
#define SIM_POOL1_CAP  0x0006E000u /* exact Ver. 2.01 450,560 B user pool */

static struct ddx_data g_data;
static ddx_work_t      g_work;
static int             g_mmap_live_peak = 0;

static u32  g_sysmode = 2u;
static u32  g_rec_stat = 0u;
static u32  g_shoot_mode = 12u; /* Normal Movie P/A/S/M bit 12 */
static int  g_uvc = 0;
static int  g_movie_prologues = 1;
static int  g_model_lock = 1;
static u32  g_mpr_exit_err = 0u;
static u32  g_still_ee_err = 0u;
static u32  g_movie_ee_err = 0u;
static u32  g_mpr_enter_err = 0u;
static char g_seq[64];
static int  g_seq_len = 0;
static char g_last_toast[64];
static int  g_toast_cnt = 0;

static u32          g_cp_valid = 1u;
static u8           g_cp_disable = 0u;
static u16          g_cp_gen = 0x0005u;
static u32          g_cp_og_reg = 0x4F470001u;
static u32          g_cp_ff60_reg = 0x46460001u;
static ddx_db_hdr_t g_cp_db0;
static ddx_db_hdr_t g_cp_db1;
static u8           g_cp_pool0[SIM_POOL0_CAP];
static u8           g_cp_pool1[SIM_POOL1_CAP];
static int          g_cp_writes = 0;
static int          g_fail_write_after = -1;

static void seq_push(char c) {
    if (g_seq_len + 1 < (int)sizeof(g_seq)) {
        g_seq[g_seq_len++] = c;
        g_seq[g_seq_len] = '\0';
    }
}

volatile struct ddx_data *host_ddx_data(void) { return &g_data; }
u32  host_read_sysmode(void) { return g_sysmode; }
u32  host_read_rec_status(void) { return g_rec_stat; }
int  host_read_normal_movie_mode(u32 *out_smode) {
    if (out_smode) *out_smode = g_shoot_mode;
    return ddx_is_normal_movie_shoot_mode(g_shoot_mode);
}
int  host_uvc_active(void) { return g_uvc; }
int  host_movie_prologues_ok(void) { return g_movie_prologues; }
int  host_model_lock_owned(void) { return g_model_lock; }
void host_release_model_mutex(void) { seq_push('U'); g_model_lock = 0; }
void host_restraint_model_mutex(void) { seq_push('L'); g_model_lock = 1; }
u32  host_get_img_req_id(void) { return 0x42u; }
void host_img_set_still_ee(u32 req_id, u32 *out_err) { (void)req_id; seq_push('S'); *out_err = g_still_ee_err; }
void host_img_set_movie_ee(u32 req_id, u32 *out_err) { (void)req_id; seq_push('M'); *out_err = g_movie_ee_err; }
void host_mpr_exit_rec(u32 *out_err) { seq_push('X'); *out_err = g_mpr_exit_err; }
void host_mpr_enter_rec(u32 shoot_mode, u32 *out_err) { (void)shoot_mode; seq_push('E'); *out_err = g_mpr_enter_err; }
void host_post_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)prio; (void)accent; (void)dur_ms;
    strncpy(g_last_toast, msg, sizeof(g_last_toast) - 1);
    g_last_toast[sizeof(g_last_toast) - 1] = '\0';
    g_toast_cnt++;
}
u32  host_io_open(volatile struct ddx_data *d, struct ddx_dma_io *io) {
    io->dummy = 1;
    d->dmyl_held = 1u;
    return DDX_ERR_OK;
}
void host_io_close(volatile struct ddx_data *d, struct ddx_dma_io *io) {
    io->dummy = 0;
    d->dmyl_held = 0u;
}
ddx_work_t *host_work_alloc(volatile struct ddx_data *d) {
    d->mmap_live = 1u;
    g_mmap_live_peak = 1;
    return &g_work;
}
void host_work_free(volatile struct ddx_data *d, ddx_work_t *w) {
    (void)w;
    d->mmap_live = 0u;
}

static u8 *sim_cp_ptr(u32 va, u32 len) {
    if (va == DDX_CP_VALID_VA && len == 4u)   return (u8 *)&g_cp_valid;
    if (va == DDX_CP_DISABLE_VA && len == 1u) return &g_cp_disable;
    if (va == DDX_CP_GEN_VA && len == 2u)     return (u8 *)&g_cp_gen;
    if (va == DDX_CP_OG_REG_VA && len == 4u)  return (u8 *)&g_cp_og_reg;
    if (va == DDX_CP_FF60_REG_VA && len == 4u)return (u8 *)&g_cp_ff60_reg;
    if (va >= DDX_CP_DB0_VA && va + len <= DDX_CP_DB0_VA + (u32)sizeof(ddx_db_hdr_t))
        return ((u8 *)&g_cp_db0) + (va - DDX_CP_DB0_VA);
    if (va >= DDX_CP_DB1_VA && va + len <= DDX_CP_DB1_VA + (u32)sizeof(ddx_db_hdr_t))
        return ((u8 *)&g_cp_db1) + (va - DDX_CP_DB1_VA);
    if (va >= SIM_POOL0_VA && va + len <= SIM_POOL0_VA + SIM_POOL0_CAP)
        return g_cp_pool0 + (va - SIM_POOL0_VA);
    if (va >= SIM_POOL1_VA && va + len <= SIM_POOL1_VA + SIM_POOL1_CAP)
        return g_cp_pool1 + (va - SIM_POOL1_VA);
    return NULL;
}

int host_cp_read(struct ddx_dma_io *io, u32 cp_va, void *dst, u32 len) {
    (void)io;
    u8 *p = sim_cp_ptr(cp_va, len);
    if (!p) return 0;
    memcpy(dst, p, len);
    return 1;
}

int host_cp_write(struct ddx_dma_io *io, u32 cp_va, const void *src, u32 len) {
    (void)io;
    if (g_fail_write_after >= 0 && g_cp_writes >= g_fail_write_after) return 0;
    u8 *p = sim_cp_ptr(cp_va, len);
    if (!p) return 0;
    if (g_seq_len > 0 && g_seq[g_seq_len - 1] != 'W') seq_push('W');
    memcpy(p, src, len);
    g_cp_writes++;
    return 1;
}

/* Populate a realistic Ver. 2.01 DB0 or DB1 with shared deduplicated keys! */
static u32 add_entry(ddx_db_hdr_t *db, u8 *pool, u32 *cursor, const ddx_pos_t *pts, u32 npts, ddx_attr_t attr) {
    u32 idx = db->num_entries++;
    u32 words[4096];
    ddx_pos_t tmp[4096];
    CHK(npts <= 4096u, "npts fit");
    memcpy(tmp, pts, npts * sizeof(ddx_pos_t));
    u32 ns = ddx_sort_dedup_pos(tmp, npts);
    u32 sz = ddx_pack_pos_to_words(tmp, ns, words, sizeof(words), NULL);
    CHK(sz >= 8u, "pack ok");
    u32 off = (idx == 0u) ? 0u : ddx_align64(*cursor);
    memcpy(pool + off, words, sz);
    db->span[idx].byte_offset = off;
    db->span[idx].byte_size   = sz;
    db->attr[idx]             = attr;
    *cursor = ddx_align64(off + sz);
    return idx;
}

static void add_key(ddx_db_hdr_t *db, u32 dm, u8 flags, u16 idx) {
    u32 k = db->num_keys++;
    db->key[k].drive_mode = dm;
    db->key[k].flags      = flags;
    db->key[k].pad        = 0u;
    db->key[k].entry_idx  = idx;
}

static void setup_realistic_cp_dbs(int use_a000_fallback_only) {
    memset(&g_data, 0, sizeof(g_data));
    memset(&g_cp_db0, 0, sizeof(g_cp_db0));
    memset(&g_cp_db1, 0, sizeof(g_cp_db1));
    memset(g_cp_pool0, 0, sizeof(g_cp_pool0));
    memset(g_cp_pool1, 0, sizeof(g_cp_pool1));
    g_cp_valid = 1u;
    g_cp_disable = 0u;
    g_cp_gen = 0x0005u;
    g_cp_og_reg = 0x4F470001u;
    g_cp_ff60_reg = 0x46460001u;
    g_cp_writes = 0;
    g_fail_write_after = -1;
    g_seq_len = 0; g_seq[0] = '\0';

    /* DB0: Factory defect pixels spanning TOP (y<366), MID, BOTTOM (y>=4324), L-only, overlap, R-only, and ALL 16 Bayer phases! */
    static const ddx_pos_t db0_master[] = {
        {   10,   12 }, /* top OG row (dropped by stock 366!), L only */
        {   11,   12 }, /* same 4-px group as (10,12)! */
        {  500,  365 }, /* last top row dropped by stock 366 */
        { 1200,  366 }, /* first stock row */
        { 3200, 1000 }, /* overlap L & R! */
        { 3500, 2344 }, /* overlap L & R! */
        { 4000, 2345 }, /* R only */
        { 6900, 4324 }, /* bottom OG row dropped by stock 366, R only */
        { 7031, 4687 }, /* very last active pixel (x=7031, y=4687)! */
        /* 4 pixels in same 4x4 Bayer quad (100..103, 200..203) to test conv_mode=4 phase & dedup! */
        {  100,  200 }, /* (0,0) -> (50,100) */
        {  102,  200 }, /* (2,0) -> (50,100) DUPLICATE after conv_mode=4! */
        {  101,  201 }, /* (1,1) -> (51,101) */
        {  103,  202 }, /* (3,2) -> (51,100) */
    };
    static const ddx_pos_t db1_master[] = {
        {   20,   40 }, /* user hot pixel in top OG zone! */
        { 5000, 4600 }, /* user hot pixel in bottom OG zone, R only! */
    };

    for (int b = 0; b < 2; b++) {
        ddx_db_hdr_t *db = (b == 0) ? &g_cp_db0 : &g_cp_db1;
        u8 *pool = (b == 0) ? g_cp_pool0 : g_cp_pool1;
        const ddx_pos_t *mpts = (b == 0) ? db0_master : db1_master;
        u32 nm = (b == 0) ? (u32)(sizeof(db0_master)/sizeof(db0_master[0]))
                          : (u32)(sizeof(db1_master)/sizeof(db1_master[0]));
        u32 cur = 0u;

        db->vtable         = 0x00D98A14u;
        db->pool_base_va   = (b == 0) ? SIM_POOL0_VA : SIM_POOL1_VA;
        db->pool_cap_bytes = (b == 0) ? SIM_POOL0_CAP : SIM_POOL1_CAP;
        db->dmm_handle     = (b == 0) ? 1 : -1;
        db->db_state       = 1u;
        db->is_user_db     = (u8)b;

        /* Entry 0: 0x8000 (or dummy if testing 0xA000 fallback) */
        ddx_attr_t a8000 = { 0x02u, 0, 0, 0, 7032, 4688, 1u, 0 };
        u32 e0 = add_entry(db, pool, &cur, use_a000_fallback_only ? NULL : mpts,
                           use_a000_fallback_only ? 0u : nm, a8000);
        if (!use_a000_fallback_only) add_key(db, 0x8000u, 0x00u, (u16)e0);

        /* Entries 1 & 2: 0xA000 L (0..3528) & R (3432..7032) */
        ddx_pos_t aL[64], aR[64]; u32 nL = 0u, nR = 0u;
        for (u32 i = 0u; i < nm; i++) {
            if (mpts[i].x < 3528u) aL[nL++] = mpts[i];
            if (mpts[i].x >= 3432u) { aR[nR].x = (u16)(mpts[i].x - 3432u); aR[nR].y = mpts[i].y; nR++; }
        }
        ddx_attr_t aaL = { 0x00u, 0, 0, 0, 3528, 4688, 1u, 0 };
        ddx_attr_t aaR = { 0x10u, 0, 3432, 0, 3600, 4688, 1u, 0 };
        u32 eaL = add_entry(db, pool, &cur, aL, nL, aaL);
        u32 eaR = add_entry(db, pool, &cur, aR, nR, aaR);
        add_key(db, 0xA000u, 0x01u, (u16)eaL);
        add_key(db, 0xA000u, 0x02u, (u16)eaR);

        /* Stock 0x08C0 & 0x0880 SHARING the same stock 16:9 entry_idx (y0=366)! */
        ddx_pos_t ogL_st[64], ogR_st[64]; u32 nsL = 0u, nsR = 0u;
        for (u32 i = 0u; i < nm; i++) {
            if (mpts[i].y >= 366u && mpts[i].y < 4324u) {
                if (mpts[i].x < 3816u) { ogL_st[nsL].x = mpts[i].x; ogL_st[nsL].y = (u16)(mpts[i].y - 366u); nsL++; }
                if (mpts[i].x >= 3080u) { ogR_st[nsR].x = (u16)(mpts[i].x - 3080u); ogR_st[nsR].y = (u16)(mpts[i].y - 366u); nsR++; }
            }
        }
        ddx_attr_t aOgL = { 0x00u, 0, 0, 366, 3816, 3958, 1u, 0 };
        ddx_attr_t aOgR = { 0x10u, 0, 3080, 366, 3952, 3958, 1u, 0 };
        u32 eOgL = add_entry(db, pool, &cur, ogL_st, nsL, aOgL);
        u32 eOgR = add_entry(db, pool, &cur, ogR_st, nsR, aOgR);
        add_key(db, 0x08C0u, 0x01u, (u16)eOgL);
        add_key(db, 0x08C0u, 0x02u, (u16)eOgR);
        add_key(db, 0x0880u, 0x01u, (u16)eOgL);
        add_key(db, 0x0880u, 0x02u, (u16)eOgR);
        /* Also a flipped 0x08C0 key (flags=0x21) that must stay untouched! */
        add_key(db, 0x08C0u, 0x21u, (u16)eOgL);

        /* Stock 0x0821 SHARED with 0x08C1, 0x0B21, 0x0BC1 (S35 1:1 crop!) */
        ddx_attr_t aS35L = { 0x00u, 0, 1168, 1022, 2664, 2644, 1u, 0 };
        ddx_attr_t aS35R = { 0x10u, 0, 3100, 1022, 2768, 2644, 1u, 0 };
        u32 eS35L = add_entry(db, pool, &cur, ogL_st, nsL, aS35L);
        u32 eS35R = add_entry(db, pool, &cur, ogR_st, nsR, aS35R);
        add_key(db, 0x0821u, 0x01u, (u16)eS35L);
        add_key(db, 0x0821u, 0x02u, (u16)eS35R);
        add_key(db, 0x08C1u, 0x01u, (u16)eS35L);
        add_key(db, 0x08C1u, 0x02u, (u16)eS35R);
        add_key(db, 0x0B21u, 0x01u, (u16)eS35L);
        add_key(db, 0x0BC1u, 0x02u, (u16)eS35R);
    }
}

static u16 find_key_idx(const ddx_db_hdr_t *db, u32 dm, u8 flags) {
    for (u32 k = 0u; k < db->num_keys; k++) {
        if (db->key[k].drive_mode == dm && db->key[k].flags == flags)
            return db->key[k].entry_idx;
    }
    return 0xFFFFu;
}

static int pos_list_contains(const ddx_pos_t *arr, u32 n, u16 x, u16 y) {
    for (u32 i = 0u; i < n; i++) if (arr[i].x == x && arr[i].y == y) return 1;
    return 0;
}

static void unpack_db_entry(const ddx_db_hdr_t *db, const u8 *pool, u16 idx, ddx_pos_t *out, u32 *out_n) {
    u32 off = (idx == 0u) ? 0u : (db->span[idx].byte_offset & ~3u);
    u32 sz  = db->span[idx].byte_size;
    CHK(sz >= 8u && (sz & 7u) == 0u, "entry byte size >= 8 and 8B-aligned");
    const u32 *words = (const u32 *)(pool + off);
    CHK(words[(sz >> 2) - 1u] == DDX_SENTINEL, "trailing word is exact 0x3FFEFFE0 sentinel");
    *out_n = 0u;
    CHK(ddx_unpack_words(words, sz >> 2, 0, 0, 8192u, 8192u, out, 4096u, out_n), "unpack ok");
}

/* ------------------------------------------------------------------ Test Cases */

static void test_pack_unpack_and_bayer_phases(void) {
    /* 1. Empty table = 2 sentinels (8 B) */
    u32 out[32]; u32 px = 99u;
    u32 sz = ddx_pack_pos_to_words(NULL, 0u, out, sizeof(out), &px);
    CHK(sz == 8u && px == 0u && out[0] == DDX_SENTINEL && out[1] == DDX_SENTINEL, "empty = 2 sentinels");

    /* 2. Multi-pixel 4-px group OR'ing + odd-word sentinel padding */
    ddx_pos_t pts[5] = { {4, 10}, {5, 10}, {7, 10}, {0, 11}, {100, 12} };
    sz = ddx_pack_pos_to_words(pts, 5u, out, sizeof(out), &px);
    CHK(px == 5u && sz == 16u, "3 data words + 1 sentinel = 4 words = 16 B");
    CHK(out[0] == ((10u << 16) | (1u << 4) | 0xBu), "mask4 bits 0,1,3 = 0xB");
    CHK(out[1] == ((11u << 16) | (0u << 4) | 0x1u), "word1");
    CHK(out[2] == ((12u << 16) | (25u << 4) | 0x1u), "word2");
    CHK(out[3] == DDX_SENTINEL, "single sentinel when 3+1=4 even");

    ddx_pos_t dec[16]; u32 ndec = 0u;
    CHK(ddx_unpack_words(out, sz >> 2, 0, 0, 7032u, 4688u, dec, 16u, &ndec), "unpack 5 px");
    CHK(ndec == 5u, "decoded count == 5");
    for (u32 i = 0u; i < 5u; i++) CHK(dec[i].x == pts[i].x && dec[i].y == pts[i].y, "roundtrip exact");

    /* 3. Exact conv_mode=4 RGGB Bayer phase preservation across ALL 16 (x mod 4, y mod 4) phases! */
    for (u32 y = 0u; y < 8u; y++) {
        for (u32 x = 0u; x < 8u; x++) {
            u32 xb = ddx_bin2x2_bayer(x);
            u32 yb = ddx_bin2x2_bayer(y);
            CHK((xb & 1u) == (x & 1u), "conv_mode=4 preserves H Bayer parity (R/Gr)");
            CHK((yb & 1u) == (y & 1u), "conv_mode=4 preserves V Bayer parity (RG/GB)");
            CHK(xb == ((x >> 2) << 1) + (x & 1u), "exact formula x");
            CHK(yb == ((y >> 2) << 1) + (y & 1u), "exact formula y");
            /* Verify +6 (L) and -1346 (R) are BOTH even -> preserve RGGB Bayer phase! */
            CHK(((xb + DDX_FF60_L_SHIFT_X) & 1u) == (x & 1u), "L +6 shift preserves Bayer phase");
            CHK(((xb + 2000u - DDX_FF60_R_MIN_XB) & 1u) == (x & 1u), "R -1346 shift preserves Bayer phase");
        }
    }

    /* 4. Heapsort + dedup on out-of-order y-swapped conv_mode=4 output */
    ddx_pos_t mess[6] = { {10, 3}, {10, 1}, {10, 2}, {10, 1}, {5, 0}, {10, 0} };
    u32 n_s = ddx_sort_dedup_pos(mess, 6u);
    CHK(n_s == 5u, "dedup 6->5");
    for (u32 i = 1u; i < n_s; i++) CHK(ddx_pos_key(mess[i - 1u]) < ddx_pos_key(mess[i]), "strictly ascending");
}

static void test_auto_projection_dedup_isolation_and_restore(void) {
    setup_realistic_cp_dbs(0);

    /* Save bit-exact stock copy of shared sibling entries (0x08C1/0x0B21/0x0BC1, flipped 0x08C0) */
    u16 stock_08c0_l = find_key_idx(&g_cp_db0, 0x08C0u, 0x01u);
    u16 stock_0821_l = find_key_idx(&g_cp_db0, 0x0821u, 0x01u);
    u16 stock_08c1_l = find_key_idx(&g_cp_db0, 0x08C1u, 0x01u);
    u16 stock_0b21_l = find_key_idx(&g_cp_db0, 0x0B21u, 0x01u);
    u16 stock_0bc1_r = find_key_idx(&g_cp_db0, 0x0BC1u, 0x02u);
    u16 stock_flip_l = find_key_idx(&g_cp_db0, 0x08C0u, 0x21u);
    ddx_span_t stock_span_s35l = g_cp_db0.span[stock_0821_l];
    ddx_attr_t stock_attr_s35l = g_cp_db0.attr[stock_0821_l];
    ddx_span_t stock_span_ogl  = g_cp_db0.span[stock_08c0_l];
    ddx_attr_t stock_attr_ogl  = g_cp_db0.attr[stock_08c0_l];
    u32 stock_ne0 = g_cp_db0.num_entries;
    u32 stock_ne1 = g_cp_db1.num_entries;

    CHK(stock_0821_l == stock_08c1_l && stock_0821_l == stock_0b21_l, "stock 0x0821 shares slot with 0x08C1/0x0B21");
    CHK(ddx_get() == 0u, "default mode Off (raw_val 0)");
    CHK(ddx_cond() == 1u && ddx_avail() == 0u, "cond=1 & avail=0 (enabled) in Stills idle");

    /* Commit Mode 1: Auto (OG+60p) while both OG (0x4F470001) & FF60p (0x46460001 P0 16:9) active! */
    ddx_set(1u);
    CHK(ddx_get() == 1u, "get returns staged raw_val 1");
    CHK(ddx_commit(2736u) == 1u, "commit Auto (OG+60p) in Stills");
    CHK(ddx_get() == 1u, "get returns committed raw_val 1");
    CHK(g_data.applied_mask == 3u, "both OG & FF60 projected");
    CHK(g_data.mmap_live == 0u && g_data.dmyl_held == 0u, "0 mmap & 0 dmyl held when idle");
    CHK(g_cp_gen == 0x0006u, "0x01AA9F8E bumped once");

    /* CRITICAL DEDUP SAFETY: shared siblings & stock spans/attrs MUST be 100% UNCHANGED! */
    CHK(find_key_idx(&g_cp_db0, 0x08C1u, 0x01u) == stock_08c1_l, "0x08C1 untouched");
    CHK(find_key_idx(&g_cp_db0, 0x0B21u, 0x01u) == stock_0b21_l, "0x0B21 untouched");
    CHK(find_key_idx(&g_cp_db0, 0x0BC1u, 0x02u) == stock_0bc1_r, "0x0BC1 untouched");
    CHK(find_key_idx(&g_cp_db0, 0x08C0u, 0x21u) == stock_flip_l, "flipped 0x08C0 untouched");
    CHK(memcmp(&g_cp_db0.span[stock_0821_l], &stock_span_s35l, sizeof(ddx_span_t)) == 0, "stock S35 span intact");
    CHK(memcmp(&g_cp_db0.attr[stock_0821_l], &stock_attr_s35l, sizeof(ddx_attr_t)) == 0, "stock S35 attr intact");
    CHK(memcmp(&g_cp_db0.span[stock_08c0_l], &stock_span_ogl, sizeof(ddx_span_t)) == 0, "stock OG span intact");
    CHK(memcmp(&g_cp_db0.attr[stock_08c0_l], &stock_attr_ogl, sizeof(ddx_attr_t)) == 0, "stock OG attr intact");

    /* Verify Open Gate 0x08C0 & 0x0880 L & R exact projections (TOP y=12, y=365 & BOTTOM y=4324, y=4687 RECOVERED!) */
    u16 new_og_l = find_key_idx(&g_cp_db0, 0x08C0u, 0x01u);
    u16 new_og_r = find_key_idx(&g_cp_db0, 0x08C0u, 0x02u);
    CHK(new_og_l >= stock_ne0 && new_og_l == find_key_idx(&g_cp_db0, 0x0880u, 0x01u), "private OG L slot shared cleanly by 0x08C0/0x0880");
    CHK(new_og_r >= stock_ne0 && new_og_r == find_key_idx(&g_cp_db0, 0x0880u, 0x02u), "private OG R slot");
    CHK(g_cp_db0.attr[new_og_l].y0 == 0 && g_cp_db0.attr[new_og_l].w == 3816 && g_cp_db0.attr[new_og_l].h == 4688 && g_cp_db0.attr[new_og_l].conv_mode == 1, "OG L attr exact");
    CHK(g_cp_db0.attr[new_og_r].x0 == 3080 && g_cp_db0.attr[new_og_r].y0 == 0 && g_cp_db0.attr[new_og_r].w == 3952 && g_cp_db0.attr[new_og_r].h == 4688, "OG R attr exact");

    ddx_pos_t dec[128]; u32 ndec = 0u;
    unpack_db_entry(&g_cp_db0, g_cp_pool0, new_og_l, dec, &ndec);
    CHK(pos_list_contains(dec, ndec, 10, 12) && pos_list_contains(dec, ndec, 11, 12), "OG L recovered top row y=12 (0 shift!)");
    CHK(pos_list_contains(dec, ndec, 500, 365) && pos_list_contains(dec, ndec, 1200, 366), "OG L y=365 & y=366 exact");
    CHK(pos_list_contains(dec, ndec, 3200, 1000) && pos_list_contains(dec, ndec, 3500, 2344), "OG L overlap present");
    CHK(!pos_list_contains(dec, ndec, 4000, 2345), "OG L excludes R-only");

    unpack_db_entry(&g_cp_db0, g_cp_pool0, new_og_r, dec, &ndec);
    CHK(pos_list_contains(dec, ndec, 3200 - 3080, 1000), "OG R overlap shifted by -3080");
    CHK(pos_list_contains(dec, ndec, 6900 - 3080, 4324), "OG R recovered bottom y=4324");
    CHK(pos_list_contains(dec, ndec, 7031 - 3080, 4687), "OG R recovered very last pixel (7031,4687)!");

    /* Verify DB1 (User Pixel Mapping) ALSO projected! */
    u16 new_u_og_l = find_key_idx(&g_cp_db1, 0x08C0u, 0x01u);
    u16 new_u_og_r = find_key_idx(&g_cp_db1, 0x08C0u, 0x02u);
    CHK(new_u_og_l >= stock_ne1 && new_u_og_r >= stock_ne1, "DB1 private slots");
    unpack_db_entry(&g_cp_db1, g_cp_pool1, new_u_og_l, dec, &ndec);
    CHK(ndec == 1u && dec[0].x == 20u && dec[0].y == 40u, "DB1 OG L user hot pixel exact");
    unpack_db_entry(&g_cp_db1, g_cp_pool1, new_u_og_r, dec, &ndec);
    CHK(ndec == 1u && dec[0].x == 5000u - 3080u && dec[0].y == 4600u, "DB1 OG R user hot pixel exact");

    /* Verify FF 4K 60p 0x0821 L & R exact projections (conv_mode=4, +6 L / -1346 R, crop_y=182 for P0)! */
    u16 new_ff_l = find_key_idx(&g_cp_db0, 0x0821u, 0x01u);
    u16 new_ff_r = find_key_idx(&g_cp_db0, 0x0821u, 0x02u);
    CHK(g_cp_db0.attr[new_ff_l].conv_mode == 4u && g_cp_db0.attr[new_ff_l].y0 == 182 && g_cp_db0.attr[new_ff_l].w == 2088 && g_cp_db0.attr[new_ff_l].h == 2344, "FF60 L attr P0");
    CHK(g_cp_db0.attr[new_ff_r].conv_mode == 4u && g_cp_db0.attr[new_ff_r].x0 == 1352 && g_cp_db0.attr[new_ff_r].y0 == 182 && g_cp_db0.attr[new_ff_r].w == 2176, "FF60 R attr P0");
    unpack_db_entry(&g_cp_db0, g_cp_pool0, new_ff_l, dec, &ndec);
    /* (100,200) & (102,200) both map to xb=50, yb=100 -> x_p = 56, y_p = 100 (deduplicated once!) */
    CHK(pos_list_contains(dec, ndec, 56u, 100u), "FF60 L (100,200)/(102,200) -> (56,100)");
    CHK(pos_list_contains(dec, ndec, 57u, 101u), "FF60 L (101,201) -> (57,101)");
    CHK(pos_list_contains(dec, ndec, 57u, 100u), "FF60 L (103,202) -> (57,100)");
    /* (10,12) -> xb=4, yb=6 -> x_p=10, y_p=6; (11,12) -> xb=5, yb=6 -> x_p=11, y_p=6 */
    CHK(pos_list_contains(dec, ndec, 10u, 6u) && pos_list_contains(dec, ndec, 11u, 6u), "FF60 L (10/11,12) -> (10/11,6)");
    unpack_db_entry(&g_cp_db0, g_cp_pool0, new_ff_r, dec, &ndec);
    /* (7031, 4687) -> xb=3515, yb=2343 -> x_p = 3515 - 1346 = 2169, y_p = 2343 */
    CHK(pos_list_contains(dec, ndec, 3515u - 1346u, 2343u), "FF60 R (7031,4687) -> (2169,2343)");

    /* Peer sync when FF 4K60 switches to P1A 3:2 OG (0x46460002 -> crop_y=4!) */
    CHK(ddx_peer_sync(0xFFFFFFFFu, 0x46460002u) == DDX_ERR_OK, "peer sync P1A 3:2");
    u16 new_ff_l_p1a = find_key_idx(&g_cp_db0, 0x0821u, 0x01u);
    CHK(g_cp_db0.attr[new_ff_l_p1a].y0 == 4 && g_data.last_crop_y == 4u, "P1A crop_y updated to 4!");
    CHK(g_cp_db0.num_entries == stock_ne0 + 4u, "no slot leak across repeated peer syncs!");

    /* Peer sync when FF 4K60 turns OFF (0x46460000 -> 0x0821 restored to stock, OG stays projected!) */
    CHK(ddx_peer_sync(0xFFFFFFFFu, 0x46460000u) == DDX_ERR_OK, "peer sync FF60 Off");
    CHK(g_data.applied_mask == 1u, "only OG remains projected");
    CHK(find_key_idx(&g_cp_db0, 0x0821u, 0x01u) == stock_0821_l, "0x0821 restored to exact stock when FF60 Off!");
    CHK(g_cp_db0.num_entries == stock_ne0 + 2u, "only 2 OG slots allocated");

    /* Switch DDX to Off (alias 2735) -> exact stock restoration */
    CHK(ddx_commit(2735u) == 1u, "commit Off");
    CHK(g_data.applied_mask == 0u && g_cp_db0.num_entries == stock_ne0 && g_cp_db1.num_entries == stock_ne1, "exact stock num_entries restored");
    CHK(find_key_idx(&g_cp_db0, 0x08C0u, 0x01u) == stock_08c0_l, "0x08C0 L stock restored");
    CHK(find_key_idx(&g_cp_db0, 0x0821u, 0x01u) == stock_0821_l, "0x0821 L stock restored");
}

static void test_a000_fallback_and_pixel_mapping_rebuild(void) {
    setup_realistic_cp_dbs(1); /* 0x8000 removed -> MUST seamlessly use 0xA000 L+R fallback! */
    u32 stock_ne0 = g_cp_db0.num_entries;
    u32 stock_ne1 = g_cp_db1.num_entries;
    CHK(ddx_commit(2737u) == 1u, "commit OG 3:2 Only via 0xA000 L+R fallback");
    CHK(g_data.applied_mask == 1u, "OG projected via 0xA000 fallback");
    ddx_pos_t dec[128]; u32 ndec = 0u;
    unpack_db_entry(&g_cp_db0, g_cp_pool0, find_key_idx(&g_cp_db0, 0x08C0u, 0x01u), dec, &ndec);
    CHK(pos_list_contains(dec, ndec, 10, 12) && pos_list_contains(dec, ndec, 3500, 2344), "0xA000 fallback L exact");
    unpack_db_entry(&g_cp_db0, g_cp_pool0, find_key_idx(&g_cp_db0, 0x08C0u, 0x02u), dec, &ndec);
    CHK(pos_list_contains(dec, ndec, 7031 - 3080, 4687), "0xA000 fallback R exact");

    /* Simulate Sony Pixel Mapping rebuilding DB1 underneath us! */
    g_cp_db1.num_entries = stock_ne1;
    for (u32 k = 0u; k < g_cp_db1.num_keys; k++) {
        if (g_cp_db1.key[k].entry_idx >= stock_ne1) g_cp_db1.key[k].entry_idx = 0u;
    }
    /* Now L38 teardown MUST restore DB0 cleanly and NOT clobber freshly-rebuilt DB1! */
    CHK(ddx_teardown() == DDX_ERR_OK, "L38 teardown succeeds even after Pixel Mapping rebuilt DB1");
    CHK(g_cp_db0.num_entries == stock_ne0, "DB0 restored to stock");
    CHK(g_cp_db1.num_entries == stock_ne1, "DB1 untouched after Sony rebuild");
    CHK(g_data.mode == DDX_MODE_OFF && g_data.applied_mask == 0u, "mode reset to Off");
}

static void test_in_movie_live_switch_and_refusals(void) {
    setup_realistic_cp_dbs(0);

    /* Normal Movie Mode idle (sm == 3, shoot_mode == 12, rec == 0, uvc == 0) */
    g_sysmode = 3u; g_shoot_mode = 12u; g_rec_stat = 0u; g_uvc = 0; g_model_lock = 1;
    CHK(ddx_cond() == 1u && ddx_avail() == 0u, "cond=1 & avail=0 (enabled) in Normal Movie idle");
    g_seq_len = 0; g_seq[0] = '\0';
    CHK(ddx_commit(2736u) == 1u, "in-Movie live switch succeeds!");
    CHK(strcmp(g_seq, "UXSWMEL") == 0, "EXACT U->X->S->W->M->E->L sequence in Movie Mode!");
    CHK(g_model_lock == 1, "model_lock re-acquired cleanly");

    /* Active Recording refusal (REC != 0 -> 0 CP writes!) */
    int w_before = g_cp_writes;
    g_rec_stat = 1u;
    CHK(ddx_avail() == 1u, "avail=1 (greyed) during REC");
    CHK(ddx_commit(2735u) == 0u && g_data.err == DDX_ERR_REC_ACTIVE, "refuses during REC");
    CHK(g_cp_writes == w_before, "0 CP writes on REC refusal");
    g_rec_stat = 0u;

    /* UVC active refusal */
    g_uvc = 1;
    CHK(ddx_avail() == 1u, "avail=1 (greyed) during UVC");
    CHK(ddx_commit(2735u) == 0u && g_data.err == DDX_ERR_UVC_ACTIVE, "refuses during UVC");
    CHK(g_cp_writes == w_before, "0 CP writes on UVC refusal");
    g_uvc = 0;

    /* S&Q / Time-lapse refusal (shoot_mode = 28 not in 0x0801F000) */
    g_shoot_mode = 28u;
    CHK(ddx_avail() == 1u, "avail=1 (greyed) in S&Q");
    CHK(ddx_commit(2735u) == 0u && g_data.err == DDX_ERR_NOT_ALLOWED, "refuses in S&Q");
    g_shoot_mode = 12u;

    /* Playback refusal (sm == 4) */
    g_sysmode = 4u;
    CHK(ddx_avail() == 1u, "avail=1 (greyed) in Playback");
    CHK(ddx_commit(2735u) == 0u && g_data.err == DDX_ERR_NOT_ALLOWED, "refuses in Playback");
    g_sysmode = 2u;

    /* Non-fatal mpr::EnterRec warning code 0xBA (no SD card in slot) MUST still succeed! */
    g_sysmode = 3u; g_mpr_enter_err = 0xBAu;
    CHK(ddx_commit(2735u) == 1u && g_data.err == DDX_ERR_OK, "0xBA non-fatal EnterRec accepted");
    g_mpr_enter_err = 0u; g_sysmode = 2u;

    /* Disabled DB / Corrupt DB / Pool Full refusals (0 CP writes!) */
    g_cp_disable = 1u; w_before = g_cp_writes;
    CHK(ddx_commit(2736u) == 0u && g_data.err == DDX_ERR_DB_DISABLED && g_cp_writes == w_before, "disabled DB refused");
    g_cp_disable = 0u;

    g_cp_db0.db_state = 2u; w_before = g_cp_writes;
    CHK(ddx_commit(2736u) == 0u && g_data.err == DDX_ERR_DB_CORRUPT && g_cp_writes == w_before, "db_state==2 refused");
    g_cp_db0.db_state = 1u;

    g_cp_db0.pool_cap_bytes = 256u; w_before = g_cp_writes;
    CHK(ddx_commit(2736u) == 0u && g_data.err == DDX_ERR_DB_CORRUPT && g_cp_writes == w_before, "undersized pool refused");

    /* Hardware SRAM cap enforcement (Pipe 1 R <= 128 KB, Pipe 0 L <= 192 KB) */
    static ddx_pos_t huge[40000];
    static u32 out_w[49152];
    for (u32 i = 0u; i < 40000u; i++) { huge[i].x = (u16)((i % 900u) * 4u); huge[i].y = (u16)(i / 900u); }
    u32 capped_px = 0u;
    u32 cap_sz = ddx_pack_pos_to_words(huge, 40000u, out_w, DDX_SRAM_CAP_R, &capped_px);
    CHK(cap_sz <= DDX_SRAM_CAP_R && (cap_sz & 7u) == 0u, "SRAM cap strictly enforced <= 128 KB");
    CHK(out_w[(cap_sz >> 2) - 1u] == DDX_SENTINEL, "capped table ends cleanly with 0x3FFEFFE0 sentinel");
    CHK(capped_px == (DDX_SRAM_CAP_R >> 2) - 2u, "exact max data words packed before sentinel");
}

int main(void) {
    test_pack_unpack_and_bayer_phases();
    test_auto_projection_dedup_isolation_and_restore();
    test_a000_fallback_and_pixel_mapping_rebuild();
    test_in_movie_live_switch_and_refusals();
    printf("ALL %d UNIT ASSERTIONS PASSED (ddx_badpixel_c2_v1, mmap_live_end=%u, dmyl_end=%u)\n",
           g_checks, g_data.mmap_live, g_data.dmyl_held);
    return 0;
}
