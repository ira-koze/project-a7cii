/*
 * ddx_badpixel_core.h — Project a7C II v33.0 Pure-Integer Freestanding DDX Bad-Pixel Projection Core
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, CXD90057 / IMX710)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Clean-room Ver. 2.01 cpapp-b.bin (CP_BASE = 0x00108000) hardware defect-table engine:
 *   - Factory Defect DB0      : 0x01871D28 (sizeof = 0x20F0 B, is_user_db = 0, dynamic DMM pool)
 *   - User / PixelMap DB1     : 0x01873E18 (sizeof = 0x20F0 B, is_user_db = 1, static pool 0x01F59A30, cap 0x6E000)
 *   - Global Valid / Disable  : *(u32*)0x01871A08 != 0, *(u8*)0x01B04715 == 0
 *   - Hardware Reload Counter : *(u16*)0x01AA9F8E (low byte OR'd into cached_id at 0x008DFE2C;
 *                               incremented by Sony at 0x008DFD0A..0x008DFD16 to force DDX SRAM reload)
 *   - Exact 32-bit DDX Word   : convDDXtoPOS (0x0036A640) / convPOStoDDX (0x0036A814)
 *                               word = ((y & 0x3FFF) << 16) | (((x >> 2) & 0xFFF) << 4) | mask4
 *                               sentinel = 0x3FFEFFE0u (always >= 2 words, multiple of 8 bytes)
 *   - Hardware SRAM Caps      : Pipe 0 Left  (0xF3510000, SRAM 0xFF0B0000): align16(db0)+align16(db1) <= 0x30000 (192 KB)
 *                               Pipe 1 Right (0xF3C10000, SRAM 0xFF000000): align16(db0)+align16(db1) <= 0x20000 (128 KB)
 *   - Deduplication Safety    : Stock 0x08C0 shares entry_idx with 0x0880; Stock 0x0821 shares entry_idx with
 *                               0x08C1/0x0B21/0x0BC1. NEVER overwrite stock span[]/attr[] in place! Always
 *                               allocate private entry_idx >= orig_num_entries (never 0!) + pool slack tail.
 */
#ifndef DDX_BADPIXEL_CORE_H
#define DDX_BADPIXEL_CORE_H

typedef unsigned char      ddx_u8;
typedef unsigned short     ddx_u16;
typedef short              ddx_i16;
typedef unsigned int       ddx_u32;
typedef int                ddx_i32;
#ifndef HOST_TEST
typedef unsigned long      ddx_u64;
typedef long               ddx_i64;
#else
typedef unsigned long long ddx_u64;
typedef long long          ddx_i64;
#endif

/* Peer & Menu ABI Constants */
#define DDX_MAGIC              0x50584444u /* 'DDXP' */
#define DDX_VERSION            1u
#define DDX_NROWS              3u
#define UX_SRC_DDX             34u
#define DDX_LEAF_VA            0x05AE6AD8UL
#define DDX_LEAF_DIDX          0x02A3u
#define DDX_LEAF_GRP           663u
#define DDX_LEAF_SID           0x06FDu

/* Menu Modes (Row 0 strictly plain "Off") */
#define DDX_MODE_OFF           0u
#define DDX_MODE_AUTO          1u /* Auto-track live OG (0x00115780) + FF 4K60 (0x00117000) */
#define DDX_MODE_OG_ONLY       2u /* Always project Open Gate 0x08C0/0x0880, keep 0x0821 stock */

/* Ver. 2.01 cpapp-b.bin Verified Addresses */
#define DDX_CP_LO              0x00108000u
#define DDX_CP_DMA_HI          0xFE000000u /* DMA330 VA->PA table 0x00CEECB0 covers 0x00000000..0xFDFFFFFF */
#define DDX_CP_VALID_VA        0x01871A08u /* u32 != 0 when loaded */
#define DDX_CP_DB0_VA          0x01871D28u /* Factory defect DB (sizeof = 0x20F0) */
#define DDX_CP_DB1_VA          0x01873E18u /* User / Pixel Mapping defect DB (sizeof = 0x20F0) */
#define DDX_CP_GEN_VA          0x01AA9F8Eu /* u16 generation counter (0x008DFD12, low byte in cached_id @ 0x008DFE2C) */
#define DDX_CP_DISABLE_VA      0x01B04715u /* u8 == 0 when enabled */
#define DDX_CP_OG_REG_VA       0x00115780u /* og_multi_cp mode register (0x4F470000..5) */
#define DDX_CP_FF60_REG_VA     0x00117000u /* ff60p_2f_8lane mode register (0x46460000..3) */

/* IMX710 Active Sensor & Hardware DDX Format Constants */
#define DDX_SENSOR_W           7032u
#define DDX_SENSOR_H           4688u
#define DDX_MAX_ENTRIES        300u        /* 0x12C (bounds checked in 0x0036BC3C, 0x008E3926, 0x008E394A) */
#define DDX_SENTINEL           0x3FFEFFE0u /* convDDXtoPOS (0x0036A698) / convPOStoDDX (0x0036A86A) */
#define DDX_SRAM_CAP_L         0x30000u    /* 192 KB Pipe 0 Left  (0x00D56484[1]) */
#define DDX_SRAM_CAP_R         0x20000u    /* 128 KB Pipe 1 Right (0x00D56484[2]) */

/* Drive Mode IDs in Ver. 2.01 cpapp-b.bin */
#define DDX_DRV_MASTER_8000    0x00008000u /* Full-sensor 7032x4688 uncropped (attr.flags & 0x02) */
#define DDX_DRV_FALLBACK_A000  0x0000A000u /* Full-sensor SplitEE L(0..3528) + R(3432..7032) x 4688 */
#define DDX_DRV_OG_NTSC        0x000008C0u /* 24p Movie Full-Frame */
#define DDX_DRV_OG_PAL         0x00000880u /* 25p/30p Movie Full-Frame */
#define DDX_DRV_FF60           0x00000821u /* 50p/60p Movie (Gate 2F/2G FF 2x2 binned) */

/* Open Gate & FF 4K60 Pipe Readout Geometries (100% Ver. 2.01 Proven) */
#define DDX_OG_L_X0            0u
#define DDX_OG_L_W             3816u
#define DDX_OG_R_X0            3080u
#define DDX_OG_R_W             3952u
#define DDX_OG_H               4688u

#define DDX_FF60_BIN_W         3516u /* (7032 / 2) active binned pixels; col = xb + 14 */
#define DDX_FF60_BIN_H         2344u /* (4688 / 2) active binned lines; 0 V-ROI */
#define DDX_FF60_L_MAX_XB      2081u /* x_p = xb + 6 in [6..2087] < 2088 */
#define DDX_FF60_L_SHIFT_X     6u
#define DDX_FF60_L_W           2088u
#define DDX_FF60_R_MIN_XB      1346u /* x_p = xb - 1346 in [0..2169] < 2176 */
#define DDX_FF60_R_X0          1352u /* 3528 - 2176 (matches 0x008DF738 & 0x008E21D4) */
#define DDX_FF60_R_W           2176u
#define DDX_FF60_CROP_Y_16X9   182u  /* P0 16:9 & P2A 2.4:1 (build_gate2f_8lane.py:L479) */
#define DDX_FF60_CROP_Y_3X2    4u    /* P1A 3:2 Open Gate (build_gate2f_8lane.py:L479) */

/* Workspace Limits (Transient mmap ~1.0 MB, munmap immediately -> mmap_live == 0 when idle) */
#define DDX_MAX_PIXELS         65536u
#define DDX_MAX_RAW_WORDS      65536u /* 256 KB max single master table read */
#define DDX_MAX_OUT_WORDS      49152u /* 192 KB max single pipe output (exact L SRAM cap) */
#define DDX_MAX_SAVED_KEYS     24u    /* Up to 24 redirected key slots tracked per DB */

/* Projection Targets */
enum {
    DDX_PROJ_OG_L   = 0u,
    DDX_PROJ_OG_R   = 1u,
    DDX_PROJ_FF60_L = 2u,
    DDX_PROJ_FF60_R = 3u
};

/* Error Codes */
enum {
    DDX_ERR_OK           = 0u,
    DDX_ERR_BAD_ALIAS    = 1u,
    DDX_ERR_REC_ACTIVE   = 2u,
    DDX_ERR_NOT_ALLOWED  = 3u,
    DDX_ERR_UVC_ACTIVE   = 4u,
    DDX_ERR_BUSY         = 5u,
    DDX_ERR_NO_SENCORE   = 6u,
    DDX_ERR_DMM_ALLOC    = 7u,
    DDX_ERR_DMA_IO       = 8u,
    DDX_ERR_MMAP         = 9u,
    DDX_ERR_DB_DISABLED  = 10u,
    DDX_ERR_DB_CORRUPT   = 11u,
    DDX_ERR_NO_MASTER    = 12u,
    DDX_ERR_NO_SLOTS     = 13u,
    DDX_ERR_NO_SLACK     = 14u,
    DDX_ERR_OVERFLOW     = 15u,
    DDX_ERR_QUIESCE      = 16u,
    DDX_ERR_RESTART      = 17u
};

/* Exact Ver. 2.01 cpapp-b.bin Defect Database Header Structures (sizeof = 0x20F0 = 8,432 B) */
typedef struct {
    ddx_u32 drive_mode; /* +0x00 */
    ddx_u8  flags;      /* +0x04: bits 0..1 pipe (0=single,1=L,2=R), bits 5..6 flip */
    ddx_u8  pad;        /* +0x05 */
    ddx_u16 entry_idx;  /* +0x06: index into span[] & attr[] (< num_entries) */
} ddx_key_t;

typedef struct {
    ddx_u32 byte_offset; /* +0x00: offset in pool_base_va (0x008E3A5A masks & ~3u; hardcoded 0 if idx==0) */
    ddx_u32 byte_size;   /* +0x04: byte length (multiple of 8 B, >= 8 B) */
} ddx_span_t;

typedef struct {
    ddx_u8  flags;     /* +0x00: 0x00=L, 0x10=R, bit 1 (0x02)=uncropped */
    ddx_u8  pad0;      /* +0x01 */
    ddx_i16 x0;        /* +0x02 */
    ddx_i16 y0;        /* +0x04 */
    ddx_u16 w;         /* +0x06 */
    ddx_u16 h;         /* +0x08 */
    ddx_u8  conv_mode; /* +0x0A: 1=1:1, 4=2x2 binned Bayer-phase-preserving */
    ddx_u8  pad1;      /* +0x0B */
} ddx_attr_t;

typedef struct {
    ddx_u32    vtable;                       /* +0x0000 */
    ddx_u32    pool_cap_bytes;               /* +0x0004 */
    ddx_u32    pool_base_va;                 /* +0x0008 */
    ddx_i32    dmm_handle;                   /* +0x000C */
    ddx_u32    num_entries;                  /* +0x0010 */
    ddx_u32    num_keys;                     /* +0x0014 */
    ddx_key_t  key[DDX_MAX_ENTRIES];         /* +0x0018..+0x0977 */
    ddx_span_t span[DDX_MAX_ENTRIES];        /* +0x0978..+0x12D7 */
    ddx_attr_t attr[DDX_MAX_ENTRIES];        /* +0x12D8..+0x20E7 */
    ddx_u32    db_state;                     /* +0x20E8 (must be != 2) */
    ddx_u8     is_user_db;                   /* +0x20EC (0=Factory DB0, 1=User DB1) */
    ddx_u8     pad_tail[3];                  /* +0x20ED..+0x20EF */
} ddx_db_hdr_t;

_Static_assert(sizeof(ddx_key_t)  == 8u,  "ddx_key_t must be 8 B");
_Static_assert(sizeof(ddx_span_t) == 8u,  "ddx_span_t must be 8 B");
_Static_assert(sizeof(ddx_attr_t) == 12u, "ddx_attr_t must be 12 B");
_Static_assert(__builtin_offsetof(ddx_db_hdr_t, pool_cap_bytes) == 0x0004u, "db.pool_cap_bytes");
_Static_assert(__builtin_offsetof(ddx_db_hdr_t, pool_base_va)   == 0x0008u, "db.pool_base_va");
_Static_assert(__builtin_offsetof(ddx_db_hdr_t, num_entries)    == 0x0010u, "db.num_entries");
_Static_assert(__builtin_offsetof(ddx_db_hdr_t, num_keys)       == 0x0014u, "db.num_keys");
_Static_assert(__builtin_offsetof(ddx_db_hdr_t, key)            == 0x0018u, "db.key[300]");
_Static_assert(__builtin_offsetof(ddx_db_hdr_t, span)           == 0x0978u, "db.span[300]");
_Static_assert(__builtin_offsetof(ddx_db_hdr_t, attr)           == 0x12D8u, "db.attr[300]");
_Static_assert(__builtin_offsetof(ddx_db_hdr_t, db_state)       == 0x20E8u, "db.db_state");
_Static_assert(__builtin_offsetof(ddx_db_hdr_t, is_user_db)     == 0x20ECu, "db.is_user_db");
_Static_assert(sizeof(ddx_db_hdr_t) == 0x20F0u, "ddx_db_hdr_t must be 0x20F0 B");

/* Packed (x, y) pixel position (4 B) */
typedef struct {
    ddx_u16 x;
    ddx_u16 y;
} ddx_pos_t;

/* Saved original key mapping for bit-exact stock restoration + Pixel Mapping rebuild detection */
typedef struct {
    ddx_u16 key_idx;
    ddx_u16 orig_entry_idx;
    ddx_u16 new_entry_idx;
    ddx_u8  flags;
    ddx_u8  pad;
    ddx_u32 drive_mode;
} ddx_saved_key_t;

typedef struct {
    ddx_u32         active;           /* 1 if we currently own redirected keys in this DB */
    ddx_u32         orig_pool_base;   /* pool_base_va when snapshot was taken */
    ddx_u32         orig_pool_cap;    /* pool_cap_bytes when snapshot was taken */
    ddx_u32         orig_num_entries; /* stock num_entries before private slot append */
    ddx_u32         new_num_entries;  /* num_entries we wrote */
    ddx_u32         n_saved;          /* number of valid entries in saved[] */
    ddx_saved_key_t saved[DDX_MAX_SAVED_KEYS];
} ddx_db_snapshot_t;

/* Transient heapless work area (mmap'd during apply, munmap'd before return -> mmap_live == 0) */
typedef struct {
    ddx_db_hdr_t db_hdr[2];
    ddx_pos_t    master[DDX_MAX_PIXELS];
    ddx_pos_t    tmp_pos[DDX_MAX_PIXELS];
    ddx_u32      ddx_raw[DDX_MAX_RAW_WORDS];
    ddx_u32      ddx_out[DDX_MAX_OUT_WORDS];
} ddx_work_t;

/* ------------------------------------------------------------------ Pure Integer Helpers */

static inline ddx_u32 ddx_align16(ddx_u32 n) { return (n + 15u) & ~15u; }
static inline ddx_u32 ddx_align64(ddx_u32 n) { return (n + 63u) & ~63u; }

/* Exact Ver. 2.01 getDefectPosPtr (0x008E3A5A): idx==0 ALWAYS returns pool_base_va + 0! */
static inline ddx_u32 ddx_entry_va(const ddx_db_hdr_t *db, ddx_u32 idx) {
    if (idx == 0u) return db->pool_base_va;
    return db->pool_base_va + (db->span[idx].byte_offset & ~3u);
}

/* Strict runtime DB header sanity check (fail-closed on any corrupt or uninitialized DB) */
static inline int ddx_validate_db_hdr(const ddx_db_hdr_t *db, ddx_u8 expect_user_db) {
    if (!db) return 0;
    if (db->vtable < DDX_CP_LO || db->vtable >= 0x01800000u) return 0;
    if (db->db_state == 2u) return 0;
    if (db->is_user_db != expect_user_db) return 0;
    if (db->num_entries == 0u || db->num_entries > DDX_MAX_ENTRIES) return 0;
    if (db->num_keys == 0u || db->num_keys > DDX_MAX_ENTRIES) return 0;
    if (db->pool_base_va < DDX_CP_LO || (db->pool_base_va & 3u) != 0u) return 0;
    if (expect_user_db == 0u) {
        if (db->pool_cap_bytes < 0x10000u || db->pool_cap_bytes > 0x04000000u) return 0;
    } else {
        if (db->pool_cap_bytes < 0x4000u || db->pool_cap_bytes > 0x01000000u) return 0;
    }
    if (db->pool_base_va > DDX_CP_DMA_HI - db->pool_cap_bytes) return 0;
    for (ddx_u32 i = 0u; i < db->num_entries; i++) {
        ddx_u32 off = (i == 0u) ? 0u : (db->span[i].byte_offset & ~3u);
        ddx_u32 sz  = db->span[i].byte_size;
        if (sz > db->pool_cap_bytes || off > db->pool_cap_bytes - sz) return 0;
    }
    for (ddx_u32 k = 0u; k < db->num_keys; k++) {
        if (db->key[k].entry_idx >= db->num_entries) return 0;
    }
    return 1;
}

/* Compute end of all currently referenced stock pool spans (for private slack-tail allocation) */
static inline ddx_u32 ddx_compute_pool_high_water(const ddx_db_hdr_t *db, ddx_u32 entry_limit) {
    ddx_u32 hi = 0u;
    ddx_u32 lim = (entry_limit < db->num_entries) ? entry_limit : db->num_entries;
    for (ddx_u32 i = 0u; i < lim; i++) {
        ddx_u32 off = (i == 0u) ? 0u : (db->span[i].byte_offset & ~3u);
        ddx_u32 sz  = db->span[i].byte_size;
        ddx_u32 end = off + sz;
        if (end < off) return db->pool_cap_bytes;
        if (end > hi) hi = end;
    }
    return hi;
}

/* Detect whether Sony's Pixel Mapping (or CP reload) rebuilt this DB underneath our snapshot! */
static inline int ddx_snapshot_still_matches_db(const ddx_db_hdr_t *db, const ddx_db_snapshot_t *snap) {
    if (!snap->active) return 0;
    if (db->pool_base_va != snap->orig_pool_base || db->pool_cap_bytes != snap->orig_pool_cap) return 0;
    if (db->num_entries != snap->new_num_entries) return 0;
    for (ddx_u32 i = 0u; i < snap->n_saved; i++) {
        ddx_u32 k = snap->saved[i].key_idx;
        if (k >= db->num_keys) return 0;
        if (db->key[k].drive_mode != snap->saved[i].drive_mode) return 0;
        if (db->key[k].flags      != snap->saved[i].flags) return 0;
        if (db->key[k].entry_idx  != snap->saved[i].new_entry_idx) return 0;
    }
    return 1;
}

/* Unwind our private entries in an in-memory DB header copy back to exact stock before re-projecting or restoring.
 * Returns 1 if stock keys were restored in hdr, 0 if DB was already stock or rebuilt by Sony Pixel Mapping. */
static inline int ddx_revert_hdr_from_snapshot(ddx_db_hdr_t *db, const ddx_db_snapshot_t *snap) {
    if (!ddx_snapshot_still_matches_db(db, snap)) return 0;
    for (ddx_u32 i = 0u; i < snap->n_saved; i++) {
        ddx_u32 k = snap->saved[i].key_idx;
        db->key[k].entry_idx = snap->saved[i].orig_entry_idx;
    }
    db->num_entries = snap->orig_num_entries;
    return 1;
}

/* Exact Ver. 2.01 convDDXtoPOS (0x0036A640): decode 32-bit DDX words -> (x + dx, y + dy) pixel list.
 * Returns 1 on success (setting *out_count), 0 on capacity overflow. */
static inline int ddx_unpack_words(const ddx_u32 *words,
                                   ddx_u32 n_words,
                                   ddx_i32 dx,
                                   ddx_i32 dy,
                                   ddx_u32 max_x,
                                   ddx_u32 max_y,
                                   ddx_pos_t *out,
                                   ddx_u32 out_cap,
                                   ddx_u32 *out_count) {
    ddx_u32 n = *out_count;
    for (ddx_u32 i = 0u; i < n_words; i++) {
        ddx_u32 w = words[i];
        if (w == DDX_SENTINEL) break;
        ddx_u32 y  = (w >> 16) & 0x3FFFu;
        ddx_u32 x4 = ((w >> 4) & 0xFFFu) << 2;
        ddx_u32 m4 = w & 0xFu;
        if (m4 == 0u) continue;
        for (ddx_u32 b = 0u; b < 4u; b++) {
            if (((m4 >> b) & 1u) == 0u) continue;
            ddx_i32 px = (ddx_i32)(x4 + b) + dx;
            ddx_i32 py = (ddx_i32)y + dy;
            if (px < 0 || py < 0 || (ddx_u32)px >= max_x || (ddx_u32)py >= max_y) continue;
            if (n >= out_cap) return 0;
            out[n].x = (ddx_u16)px;
            out[n].y = (ddx_u16)py;
            n++;
        }
    }
    *out_count = n;
    return 1;
}

static inline ddx_u32 ddx_pos_key(ddx_pos_t p) {
    return ((ddx_u32)p.y << 16) | (ddx_u32)p.x;
}

/* Non-recursive O(N log N) in-place heapsort + linear dedup by (y, x) ascending (0 stack recursion!) */
static inline ddx_u32 ddx_sort_dedup_pos(ddx_pos_t *arr, ddx_u32 n) {
    if (n <= 1u) return n;
    /* Build max-heap */
    for (ddx_u32 start = n >> 1; start > 0u; ) {
        start--;
        ddx_u32 root = start;
        for (;;) {
            ddx_u32 child = (root << 1) + 1u;
            if (child >= n) break;
            if (child + 1u < n && ddx_pos_key(arr[child]) < ddx_pos_key(arr[child + 1u]))
                child++;
            if (ddx_pos_key(arr[root]) < ddx_pos_key(arr[child])) {
                ddx_pos_t t = arr[root]; arr[root] = arr[child]; arr[child] = t;
                root = child;
            } else {
                break;
            }
        }
    }
    /* Extract max */
    for (ddx_u32 end = n - 1u; end > 0u; end--) {
        ddx_pos_t t = arr[0]; arr[0] = arr[end]; arr[end] = t;
        ddx_u32 root = 0u;
        for (;;) {
            ddx_u32 child = (root << 1) + 1u;
            if (child >= end) break;
            if (child + 1u < end && ddx_pos_key(arr[child]) < ddx_pos_key(arr[child + 1u]))
                child++;
            if (ddx_pos_key(arr[root]) < ddx_pos_key(arr[child])) {
                ddx_pos_t s = arr[root]; arr[root] = arr[child]; arr[child] = s;
                root = child;
            } else {
                break;
            }
        }
    }
    /* Linear deduplication */
    ddx_u32 w = 1u;
    ddx_u32 prev = ddx_pos_key(arr[0]);
    for (ddx_u32 r = 1u; r < n; r++) {
        ddx_u32 cur = ddx_pos_key(arr[r]);
        if (cur != prev) {
            arr[w++] = arr[r];
            prev = cur;
        }
    }
    return w;
}

/* Exact Ver. 2.01 convPOStoDDX (0x0036A814): pack sorted (y, x) pixels -> 32-bit DDX words + sentinel(s).
 * Guarantees output byte size is an exact multiple of 8 bytes (>= 8 B), capped to max_bytes (16-B aligned SRAM).
 * Returns byte size written into out_words (always multiple of 8 B, >= 8 B). */
static inline ddx_u32 ddx_pack_pos_to_words(const ddx_pos_t *sorted_pos,
                                            ddx_u32 n_pos,
                                            ddx_u32 *out_words,
                                            ddx_u32 max_bytes,
                                            ddx_u32 *out_packed_px) {
    ddx_u32 max_words = (max_bytes >> 2) & ~1u; /* even word count <= max_bytes */
    if (max_words < 2u) {
        if (out_packed_px) *out_packed_px = 0u;
        return 0u;
    }
    /* Reserve 2 words at tail so even-word sentinel termination ALWAYS fits cleanly */
    ddx_u32 data_cap = max_words - 2u;
    ddx_u32 nw = 0u;
    ddx_u32 px_cnt = 0u;

    ddx_u32 i = 0u;
    while (i < n_pos && nw < data_cap) {
        ddx_u32 y  = sorted_pos[i].y;
        ddx_u32 xg = sorted_pos[i].x >> 2;
        if (y >= 0x3FFEu || xg >= 0xFFFu) { i++; continue; }
        ddx_u32 m4 = 0u;
        while (i < n_pos && sorted_pos[i].y == y && ((ddx_u32)sorted_pos[i].x >> 2) == xg) {
            ddx_u32 bit = 1u << (sorted_pos[i].x & 3u);
            if ((m4 & bit) == 0u) { m4 |= bit; px_cnt++; }
            i++;
        }
        if (m4 != 0u) {
            out_words[nw++] = ((y & 0x3FFFu) << 16) | ((xg & 0xFFFu) << 4) | m4;
        }
    }

    if (nw == 0u) {
        out_words[0] = DDX_SENTINEL;
        out_words[1] = DDX_SENTINEL;
        nw = 2u;
    } else {
        out_words[nw++] = DDX_SENTINEL;
        if ((nw & 1u) != 0u) {
            out_words[nw++] = DDX_SENTINEL;
        }
    }
    if (out_packed_px) *out_packed_px = px_cnt;
    return nw << 2;
}

/* Exact Sony Ver. 2.01 conv_mode=4 Bayer-phase-preserving 2x2 coordinate transform (0x00369478 / 0x00D98D7C[2]):
 * Maps 4-pixel quad {0,1,2,3} -> {0,1,0,1} so even=R/Gb stays even and odd=Gr/B stays odd! */
static inline ddx_u32 ddx_bin2x2_bayer(ddx_u32 coord) {
    return ((coord >> 2) << 1) | (coord & 1u);
}

/* Project full-sensor 7032x4688 master pixels -> target pipe DDX word buffer + exact Ver. 2.01 ddx_attr_t.
 * Returns byte size (multiple of 8 B, >= 8 B), or 0 on overflow/error. */
static inline ddx_u32 ddx_project_and_pack(const ddx_pos_t *master,
                                           ddx_u32 n_master,
                                           ddx_u32 proj_kind,
                                           ddx_u16 ff60_crop_y,
                                           ddx_pos_t *tmp_pos,
                                           ddx_u32 tmp_cap,
                                           ddx_u32 *out_words,
                                           ddx_u32 max_bytes,
                                           ddx_attr_t *out_attr,
                                           ddx_u32 *out_px_cnt) {
    ddx_u32 nt = 0u;
    if (proj_kind == DDX_PROJ_OG_L) {
        for (ddx_u32 i = 0u; i < n_master; i++) {
            ddx_u32 x = master[i].x, y = master[i].y;
            if (x < DDX_OG_L_W && y < DDX_OG_H) {
                if (nt >= tmp_cap) return 0u;
                tmp_pos[nt].x = (ddx_u16)x;
                tmp_pos[nt].y = (ddx_u16)y;
                nt++;
            }
        }
        out_attr->flags     = 0x00u;
        out_attr->pad0      = 0u;
        out_attr->x0        = (ddx_i16)DDX_OG_L_X0;
        out_attr->y0        = 0;
        out_attr->w         = (ddx_u16)DDX_OG_L_W;
        out_attr->h         = (ddx_u16)DDX_OG_H;
        out_attr->conv_mode = 1u;
        out_attr->pad1      = 0u;
    } else if (proj_kind == DDX_PROJ_OG_R) {
        for (ddx_u32 i = 0u; i < n_master; i++) {
            ddx_u32 x = master[i].x, y = master[i].y;
            if (x >= DDX_OG_R_X0 && x < DDX_SENSOR_W && y < DDX_OG_H) {
                if (nt >= tmp_cap) return 0u;
                tmp_pos[nt].x = (ddx_u16)(x - DDX_OG_R_X0);
                tmp_pos[nt].y = (ddx_u16)y;
                nt++;
            }
        }
        out_attr->flags     = 0x10u;
        out_attr->pad0      = 0u;
        out_attr->x0        = (ddx_i16)DDX_OG_R_X0;
        out_attr->y0        = 0;
        out_attr->w         = (ddx_u16)DDX_OG_R_W;
        out_attr->h         = (ddx_u16)DDX_OG_H;
        out_attr->conv_mode = 1u;
        out_attr->pad1      = 0u;
    } else if (proj_kind == DDX_PROJ_FF60_L) {
        for (ddx_u32 i = 0u; i < n_master; i++) {
            ddx_u32 xb = ddx_bin2x2_bayer(master[i].x);
            ddx_u32 yb = ddx_bin2x2_bayer(master[i].y);
            if (xb <= DDX_FF60_L_MAX_XB && yb < DDX_FF60_BIN_H) {
                if (nt >= tmp_cap) return 0u;
                tmp_pos[nt].x = (ddx_u16)(xb + DDX_FF60_L_SHIFT_X);
                tmp_pos[nt].y = (ddx_u16)yb;
                nt++;
            }
        }
        nt = ddx_sort_dedup_pos(tmp_pos, nt);
        out_attr->flags     = 0x00u;
        out_attr->pad0      = 0u;
        out_attr->x0        = 0;
        out_attr->y0        = (ddx_i16)ff60_crop_y;
        out_attr->w         = (ddx_u16)DDX_FF60_L_W;
        out_attr->h         = (ddx_u16)DDX_FF60_BIN_H;
        out_attr->conv_mode = 4u;
        out_attr->pad1      = 0u;
    } else if (proj_kind == DDX_PROJ_FF60_R) {
        for (ddx_u32 i = 0u; i < n_master; i++) {
            ddx_u32 xb = ddx_bin2x2_bayer(master[i].x);
            ddx_u32 yb = ddx_bin2x2_bayer(master[i].y);
            if (xb >= DDX_FF60_R_MIN_XB && xb < DDX_FF60_BIN_W && yb < DDX_FF60_BIN_H) {
                if (nt >= tmp_cap) return 0u;
                tmp_pos[nt].x = (ddx_u16)(xb - DDX_FF60_R_MIN_XB);
                tmp_pos[nt].y = (ddx_u16)yb;
                nt++;
            }
        }
        nt = ddx_sort_dedup_pos(tmp_pos, nt);
        out_attr->flags     = 0x10u;
        out_attr->pad0      = 0u;
        out_attr->x0        = (ddx_i16)DDX_FF60_R_X0;
        out_attr->y0        = (ddx_i16)ff60_crop_y;
        out_attr->w         = (ddx_u16)DDX_FF60_R_W;
        out_attr->h         = (ddx_u16)DDX_FF60_BIN_H;
        out_attr->conv_mode = 4u;
        out_attr->pad1      = 0u;
    } else {
        return 0u;
    }

    if (proj_kind == DDX_PROJ_OG_L || proj_kind == DDX_PROJ_OG_R) {
        /* Master is already sorted, guarantee strict monotonic dedup defensively */
        nt = ddx_sort_dedup_pos(tmp_pos, nt);
    }
    return ddx_pack_pos_to_words(tmp_pos, nt, out_words, max_bytes, out_px_cnt);
}

/* Locate master source entry_idx in DB:
 *   - Primary : drive_mode == 0x8000 && (flags & 0x60) == 0 -> sets *out_8000_idx (or 0xFFFF if missing)
 *   - Fallback: drive_mode == 0xA000 && (flags & 0x60) == 0 -> sets *out_a000_l_idx & *out_a000_r_idx */
static inline void ddx_find_master_sources(const ddx_db_hdr_t *db,
                                           ddx_u16 *out_8000_idx,
                                           ddx_u16 *out_a000_l_idx,
                                           ddx_u16 *out_a000_r_idx) {
    *out_8000_idx   = 0xFFFFu;
    *out_a000_l_idx = 0xFFFFu;
    *out_a000_r_idx = 0xFFFFu;
    for (ddx_u32 k = 0u; k < db->num_keys; k++) {
        if ((db->key[k].flags & 0x60u) != 0u) continue; /* normal orientation only */
        ddx_u32 dm  = db->key[k].drive_mode;
        ddx_u16 idx = db->key[k].entry_idx;
        if (idx >= db->num_entries) continue;
        if (dm == DDX_DRV_MASTER_8000 && *out_8000_idx == 0xFFFFu) {
            if (db->attr[idx].conv_mode == 1u) *out_8000_idx = idx;
        } else if (dm == DDX_DRV_FALLBACK_A000) {
            ddx_u8 pipe = db->key[k].flags & 3u;
            if (pipe == 1u && *out_a000_l_idx == 0xFFFFu && db->attr[idx].conv_mode == 1u)
                *out_a000_l_idx = idx;
            else if (pipe == 2u && *out_a000_r_idx == 0xFFFFu && db->attr[idx].conv_mode == 1u)
                *out_a000_r_idx = idx;
        }
    }
}

/* Determine which drive modes should be projected given menu mode + live CP mode registers.
 *   want_og_out   : 1 iff 0x08C0/0x0880 should be projected to 7032x4688 Open Gate
 *   want_ff60_out : 1 iff 0x0821 should be projected to 2x2 binned FF 4K60
 *   ff60_crop_y   : 4 for P1A 3:2 (0x46460002), 182 for P0 16:9 / P2A 2.4:1 */
static inline void ddx_resolve_targets(ddx_u32 menu_mode,
                                       ddx_u32 og_cp_reg,
                                       ddx_u32 ff60_cp_reg,
                                       int *want_og_out,
                                       int *want_ff60_out,
                                       ddx_u16 *ff60_crop_y_out) {
    int want_og = 0, want_ff60 = 0;
    ddx_u16 crop_y = (ddx_u16)DDX_FF60_CROP_Y_16X9;

    if (menu_mode == DDX_MODE_AUTO) {
        if ((og_cp_reg & 0xFFFF0000u) == 0x4F470000u && (og_cp_reg & 0xFFFFu) >= 1u && (og_cp_reg & 0xFFFFu) <= 5u)
            want_og = 1;
        if ((ff60_cp_reg & 0xFFFF0000u) == 0x46460000u && (ff60_cp_reg & 0xFFFFu) >= 1u && (ff60_cp_reg & 0xFFFFu) <= 3u) {
            want_ff60 = 1;
            if ((ff60_cp_reg & 0xFFFFu) == 2u) crop_y = (ddx_u16)DDX_FF60_CROP_Y_3X2;
        }
    } else if (menu_mode == DDX_MODE_OG_ONLY) {
        want_og = 1;
    }

    *want_og_out     = want_og;
    *want_ff60_out   = want_ff60;
    *ff60_crop_y_out = crop_y;
}

/* Ver. 2.01 Normal Movie mode mask (appFw.so 0x02D464E4: bits 12..16, 27; excludes S&Q & Time-lapse) */
#define DDX_NORMAL_MOVIE_MASK 0x0801F000u

static inline int ddx_is_normal_movie_shoot_mode(ddx_u32 smode) {
    return (smode <= 29u) && (((DDX_NORMAL_MOVIE_MASK >> smode) & 1u) != 0u);
}

/* Ver. 2.01 sequence_set_movie_format::comEnterRec (0x03450E64..0x03450E88) non-fatal slot/media codes */
static inline int ddx_mpr_enter_err_ok(ddx_u32 e) {
    return (e == 0u || e == 0xBAu || e == 0xBBu || e == 0xBDu || e == 0xBEu) ? 1 : 0;
}

#endif /* DDX_BADPIXEL_CORE_H */
