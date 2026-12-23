/*
 * lang_unlock_core.h — Pure-Integer Clean-Room Core for Volatile RAM-Only All-34 Language Unlock
 *                      & 1-Click Force-English Mode (`lang_unlock_c2_v1` / `lang_force_en_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * 100% Volatile RAM Only:
 *   - ZERO NAND writes, ZERO NVRAM writes, ZERO paid commercial license touches.
 *   - Pulling the battery for 10 seconds returns the camera to 100% factory stock.
 *   - Unlocks all 34 built-in Ver. 2.01 UI language packs (0x00..0x21, aliases 2844..2877,
 *     including English, Japanese, Korean, Simplified/Traditional Chinese, Canadian French, etc.)
 *     in `Setup -> Area/Date -> Language` (`didx=0x031e`, `leaf=0x059c1a50`, `sid=0x734`).
 */
#ifndef LANG_UNLOCK_CORE_H
#define LANG_UNLOCK_CORE_H

typedef unsigned char      lu_u8;
typedef unsigned short     lu_u16;
typedef unsigned int       lu_u32;
typedef int                lu_i32;
typedef unsigned long long lu_u64;
typedef long long          lu_i64;

/* Module identity constants */
#define LANG_UNLOCK_MAGIC          0x474E414Cu /* 'LANG' */
#define LANG_FORCE_EN_MAGIC        0x454E414Cu /* 'LANE' */
#define LANG_UNLOCK_VERSION        1u

/* Exact Ver. 2.01 appFw.so Language subsystem geometry */
#define LANG_COUNT                 34u /* 0..33: all 34 shipped string_*.uxc packs & menu rows */
#define LANG_DST_SLOTS             36u /* 0..35: 34 menu langs + latin_spanish(34) + simp_en(35) */
#define LANG_META_AVAIL_BYTES      35u /* leaf avail (+0x14) + 34 row avails (+0x15..+0x36) */

#define LANG_ALIAS_BASE            2844u /* 0x0b1c = LANGUAGE_ENGLISH */
#define LANG_ALIAS_LAST            2877u /* 0x0b3d = LANGUAGE_CANADIAN_FRENCH */
#define LANG_LEAF_DIDX             0x031Eu
#define LANG_LEAF_GRP              0x0311u
#define LANG_LEAF_SID              0x0734u

/* Key Ver. 2.01 model::setting_language_t enum values (verified from VAL_setting_language_*) */
#define LANG_ENGLISH               0u
#define LANG_JAPANESE              1u
#define LANG_FRENCH                2u
#define LANG_GERMAN                3u
#define LANG_ITALIAN               4u
#define LANG_SPANISH               5u
#define LANG_CHINESE_TRADITIONAL   24u
#define LANG_CHINESE_SIMPLIFIED    25u
#define LANG_KOREAN                28u
#define LANG_HINDI                 31u
#define LANG_BRAZILIAN_PORTUGUESE  32u
#define LANG_CANADIAN_FRENCH       33u

/* Exact Ver. 2.01 appFw.so .bss addresses (relative to appFw.so load base) */
#define APPFW_SETTING_LANG_VA      0x07E72080ULL /* uint32_t current UI language enum (0..33) */
#define APPFW_SETTING_LANG_META_VA 0x07E72088ULL /* +0x08 shadow*, +0x14 leaf avail, +0x15..+0x36 row avail */
#define APPFW_LANG_DST_BASE_VA     0x07ECC6C8ULL /* 36 entries, stride 0x18: +0x00 val (1=on), +0x08 shadow* */
#define APPFW_LANG_DST_STRIDE      0x18ULL
#define APPFW_LANG_SNAP_BASE_VA    0x083CEA20ULL /* 36 snapshot entries, stride 0x18 */
#define APPFW_LANG_SNAP_STRIDE     0x18ULL

/* Exact Ver. 2.01 ResourceManager bank group IDs (from appFw.so 0x01b67cdc..0x01b67d4c) */
#define LANG_BANK_GRP_MAIN         0x003Bu /* string_<lang>.uxc */
#define LANG_BANK_GRP_F            0x0027u /* string_<lang>_f.uxc */
#define LANG_BANK_GRP_FUNC_J       0x00E3u /* string_<lang>_func_j.uxc */
#define LANG_BANK_GRP_G            0x0004u /* string_<lang>_g.uxc */
#define LANG_BANK_GRP_MENU         0x0003u /* menu strings */
#define LANG_BANK_GRP_STYLE        0x0043u /* font/style bank (3=English, 4=other 33) */
#define LANG_BANK_GRP_ORIENT       0x0005u /* horizontal/vertical strings */

/* Compact 8-byte per-language ResourceManager bank entry (exact Ver. 2.01 table @ 0x03dceba8) */
struct lang_bank_entry {
    lu_u8 b3b;
    lu_u8 b27;
    lu_u8 be3;
    lu_u8 b04;
    lu_u8 b03;
    lu_u8 b05_h;
    lu_u8 b05_v;
    lu_u8 b43;
};

static const struct lang_bank_entry LANG_BANK_TABLE[LANG_COUNT] = {
    {  0u,  0u,  0u,  0u,  0u,  0u,  1u, 3u }, /*  0: English */
    {  1u,  1u,  1u,  1u,  1u,  2u,  3u, 4u }, /*  1: Japanese */
    {  9u,  9u,  9u,  9u,  9u, 18u, 19u, 4u }, /*  2: French */
    { 10u, 10u, 10u, 10u, 10u, 20u, 21u, 4u }, /*  3: German */
    { 14u, 14u, 15u, 15u, 15u, 30u, 31u, 4u }, /*  4: Italian */
    { 24u, 24u, 25u, 25u, 25u, 50u, 51u, 4u }, /*  5: Spanish */
    { 20u, 20u, 21u, 21u, 21u, 42u, 43u, 4u }, /*  6: Portuguese */
    {  7u,  7u,  7u,  7u,  7u, 14u, 15u, 4u }, /*  7: Dutch */
    { 25u, 25u, 26u, 26u, 26u, 52u, 53u, 4u }, /*  8: Swedish */
    {  6u,  6u,  6u,  6u,  6u, 12u, 13u, 4u }, /*  9: Danish */
    { 17u, 17u, 18u, 18u, 18u, 36u, 37u, 4u }, /* 10: Norwegian */
    {  8u,  8u,  8u,  8u,  8u, 16u, 17u, 4u }, /* 11: Finnish */
    { 22u, 22u, 23u, 23u, 23u, 46u, 47u, 4u }, /* 12: Russian */
    { 30u, 30u, 31u, 31u, 31u, 62u, 63u, 4u }, /* 13: Ukrainian */
    { 19u, 19u, 20u, 20u, 20u, 40u, 41u, 4u }, /* 14: Polish */
    {  5u,  5u,  5u,  5u,  5u, 10u, 11u, 4u }, /* 15: Czech */
    { 12u, 12u, 12u, 12u, 12u, 24u, 25u, 4u }, /* 16: Hungarian */
    { 21u, 21u, 22u, 22u, 22u, 44u, 45u, 4u }, /* 17: Romanian */
    {  3u,  3u,  3u,  3u,  3u,  6u,  7u, 4u }, /* 18: Bulgarian */
    {  4u,  4u,  4u,  4u,  4u,  8u,  9u, 4u }, /* 19: Croatian */
    { 11u, 11u, 11u, 11u, 11u, 22u, 23u, 4u }, /* 20: Greek */
    { 28u, 28u, 29u, 29u, 29u, 58u, 59u, 4u }, /* 21: Turkish */
    { 18u, 18u, 19u, 19u, 19u, 38u, 39u, 4u }, /* 22: Persian */
    {  2u,  2u,  2u,  2u,  2u,  4u,  5u, 4u }, /* 23: Arabic */
    { 27u, 27u, 28u, 28u, 28u, 56u, 57u, 4u }, /* 24: Chinese Traditional */
    { 23u, 23u, 24u, 24u, 24u, 48u, 49u, 4u }, /* 25: Chinese Simplified */
    { 13u, 13u, 14u, 14u, 14u, 28u, 29u, 4u }, /* 26: Indonesian */
    { 29u, 29u, 30u, 30u, 30u, 60u, 61u, 4u }, /* 27: Vietnamese */
    { 15u, 15u, 16u, 16u, 16u, 32u, 33u, 4u }, /* 28: Korean */
    { 26u, 26u, 27u, 27u, 27u, 54u, 55u, 4u }, /* 29: Thai */
    { 16u, 16u, 17u, 17u, 17u, 34u, 35u, 4u }, /* 30: Malay */
    { 34u, 33u, 13u, 13u, 13u, 26u, 27u, 4u }, /* 31: Hindi */
    { 31u, 31u, 32u, 32u, 32u, 64u, 65u, 4u }, /* 32: Brazilian Portuguese */
    { 32u, 32u, 33u, 33u, 33u, 66u, 67u, 4u }, /* 33: Canadian French */
};

/*
 * 4 KB anonymous RW volatile control & stock-backup page (H.data).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 read-only diagnostics.
 */
struct lang_unlock_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    lu_u32 staged;           /* +0x00 (dw[0]): last lang_set() index */
    lu_u32 gets;             /* +0x04 (dw[1]): monotonic lang_get() counter */
    lu_u32 commits;          /* +0x08 (dw[2]): monotonic lang_commit() counter */
    lu_u32 last_alias;       /* +0x0c (dw[3]): last committed row alias (2844..2877) */
    lu_u32 force_english;    /* +0x10 (dw[4]): 0 = unlock-only, 1 = 1-click force-English */
    lu_u32 user_overridden;  /* +0x14 (dw[5]): 1 after user explicitly picks a lang in menu */

    /* 0x18..0x4f: Core language-unlock state & telemetry (dw[6..19]) */
    lu_u32 active_lang;      /* +0x18 (dw[6]): active volatile UI language (0..33) */
    lu_u32 saved_stock_lang; /* +0x1c (dw[7]): stock language captured before L37 apply */
    lu_u32 force_en_applied; /* +0x20 (dw[8]): 1 once initial force-English applied */
    lu_u32 unlock_heals;     /* +0x24 (dw[9]): count of cond/avail self-heal passes */
    lu_u32 banks_switched;   /* +0x28 (dw[10]): real ResourceManager switchBank batches run */
    lu_u32 banks_deferred;   /* +0x2c (dw[11]): switchBank calls safely skipped (e.g. QEMU stub) */
    lu_u32 err;              /* +0x30 (dw[12]): error bitmask (0 = clean) */
    lu_u32 saved_dst_lo;     /* +0x34 (dw[13]): bitmask of stock language_dst[0..31] */
    lu_u32 saved_dst_hi;     /* +0x38 (dw[14]): bitmask of stock language_dst[32..35] */
    lu_u32 saved_valid;      /* +0x3c (dw[15]): 1 once stock snapshot captured cleanly */
    lu_u32 putback_restored; /* +0x40 (dw[16]): 1 after L38 restores stock RAM state */
    lu_u32 last_cond_ret;    /* +0x44 (dw[17]): last lang_cond() return (1) */
    lu_u32 last_avail_ret;   /* +0x48 (dw[18]): last lang_avail() return (0 = enabled) */
    lu_u32 magic_echo;       /* +0x4c (dw[19]): 'LANG' or 'LANE' */

    /* 0x50+: Full volatile stock backup for bit-exact Level 38 Put-Back */
    lu_u64 libobj_base;      /* +0x50: cached libObj.so load base (0 if unresolved) */
    lu_u32 saved_dst_raw[LANG_DST_SLOTS];  /* exact stock [0x07ecc6c8 + r*0x18] */
    lu_u32 saved_snap_raw[LANG_DST_SLOTS]; /* exact stock [0x083cea20 + r*0x18] */
    lu_u8  saved_meta_avail[LANG_META_AVAIL_BYTES]; /* exact stock [0x07e7209c..0x07e720be] */
    lu_u8  pad_meta[5];
};

_Static_assert(sizeof(struct lang_unlock_data) <= 4096u, "lang_unlock_data must fit in 4 KB page");
_Static_assert(__builtin_offsetof(struct lang_unlock_data, force_english)   == 0x10u, "dw[4]");
_Static_assert(__builtin_offsetof(struct lang_unlock_data, user_overridden) == 0x14u, "dw[5]");
_Static_assert(__builtin_offsetof(struct lang_unlock_data, active_lang)     == 0x18u, "dw[6]");
_Static_assert(__builtin_offsetof(struct lang_unlock_data, saved_stock_lang)== 0x1cu, "dw[7]");
_Static_assert(__builtin_offsetof(struct lang_unlock_data, banks_switched)  == 0x28u, "dw[10]");
_Static_assert(__builtin_offsetof(struct lang_unlock_data, saved_dst_lo)    == 0x34u, "dw[13]");
_Static_assert(__builtin_offsetof(struct lang_unlock_data, saved_valid)     == 0x3cu, "dw[15]");
_Static_assert(__builtin_offsetof(struct lang_unlock_data, libobj_base)     == 0x50u, "libobj_base");

/* Bank-switch callback signature for clean-room unit tests and AArch64 PIC block */
typedef void (*lu_switch_bank_fn)(void *ctx, lu_u16 grp, lu_u8 bank);

static inline lu_u32 lu_alias_to_idx(lu_u32 alias) {
    if (alias < LANG_ALIAS_BASE || alias > LANG_ALIAS_LAST) return 0xFFFFFFFFu;
    return alias - LANG_ALIAS_BASE;
}

static inline lu_u32 lu_idx_to_alias(lu_u32 idx) {
    if (idx >= LANG_COUNT) return 0u;
    return LANG_ALIAS_BASE + idx;
}

static inline lu_u32 lu_clamp_lang(lu_u32 lang) {
    return (lang < LANG_COUNT) ? lang : LANG_ENGLISH;
}

/* Dispatch all 7 ResourceManager banks in exact Sony Ver. 2.01 order (0x01b67cdc..0x01b67d4c) */
static inline int lu_dispatch_7_banks(lu_u32 idx, lu_switch_bank_fn fn, void *ctx) {
    if (idx >= LANG_COUNT || !fn) return 0;
    const struct lang_bank_entry *e = &LANG_BANK_TABLE[idx];
    fn(ctx, LANG_BANK_GRP_MAIN,   e->b3b);
    fn(ctx, LANG_BANK_GRP_F,      e->b27);
    fn(ctx, LANG_BANK_GRP_FUNC_J, e->be3);
    fn(ctx, LANG_BANK_GRP_G,      e->b04);
    fn(ctx, LANG_BANK_GRP_MENU,   e->b03);
    fn(ctx, LANG_BANK_GRP_STYLE,  e->b43);
    fn(ctx, LANG_BANK_GRP_ORIENT, e->b05_v);
    return 1;
}

/*
 * Simulated camera RAM model for standalone Host x86_64 & QEMU AArch64 unit tests.
 * Mirrors the exact Ver. 2.01 appFw.so volatile .bss layout:
 *   - setting_lang       : 0x07e72080
 *   - setting_lang_shadow: *(0x07e72088 + 0x08)
 *   - meta_avail[35]     : 0x07e72088 + 0x14 .. +0x36 (0 = enabled, 1 = greyed)
 *   - dst_val[36]        : 0x07ecc6c8 + r*0x18 (1 = visible, 0 = hidden)
 *   - dst_shadow[36]     : *(0x07ecc6d0 + r*0x18)
 *   - snap_val[36]       : 0x083cea20 + r*0x18
 *   - row_en9[34]        : row[r]+0x32 (rows 0..32 = 1, row 33 = 0 stock -> 1 unlocked)
 */
struct lang_sim_ram {
    lu_u32 setting_lang;
    lu_u32 setting_lang_shadow;
    lu_u8  meta_avail[LANG_META_AVAIL_BYTES];
    lu_u32 dst_val[LANG_DST_SLOTS];
    lu_u32 dst_shadow[LANG_DST_SLOTS];
    lu_u32 snap_val[LANG_DST_SLOTS];
    lu_u16 row_en9[LANG_COUNT];
};

static inline lu_u32 lu_sim_row_visible(const struct lang_sim_ram *ram, lu_u32 r) {
    if (!ram || r >= LANG_COUNT) return 0u;
    return (ram->row_en9[r] != 0u && ram->dst_val[r] == 1u) ? 1u : 0u;
}

static inline lu_u32 lu_sim_count_visible_rows(const struct lang_sim_ram *ram) {
    lu_u32 cnt = 0u;
    for (lu_u32 r = 0u; r < LANG_COUNT; r++) {
        if (lu_sim_row_visible(ram, r)) cnt++;
    }
    return cnt;
}

/* Exact Sony stock LEAF cond @ 0x01b7bb1c: visible iff count_visible_rows > 1 */
static inline lu_u32 lu_sim_stock_leaf_cond(const struct lang_sim_ram *ram) {
    return (lu_sim_count_visible_rows(ram) > 1u) ? 1u : 0u;
}

/* Pure-C apply logic (mirrors L37 loader + pb_block exactly, 0 NVRAM writes) */
static inline void lu_sim_apply(struct lang_sim_ram *ram,
                                struct lang_unlock_data *d,
                                lu_u32 force_english,
                                lu_switch_bank_fn bank_fn,
                                void *bank_ctx) {
    lu_u32 stock_lang = lu_clamp_lang(ram->setting_lang);
    d->saved_stock_lang = stock_lang;
    d->force_english    = force_english ? 1u : 0u;
    d->user_overridden  = 0u;
    d->saved_dst_lo     = 0u;
    d->saved_dst_hi     = 0u;
    d->magic_echo       = force_english ? LANG_FORCE_EN_MAGIC : LANG_UNLOCK_MAGIC;

    for (lu_u32 r = 0u; r < LANG_DST_SLOTS; r++) {
        lu_u32 v = ram->dst_val[r];
        d->saved_dst_raw[r]  = v;
        d->saved_snap_raw[r] = ram->snap_val[r];
        if (v == 1u) {
            if (r < 32u) d->saved_dst_lo |= (1u << r);
            else         d->saved_dst_hi |= (1u << (r - 32u));
        }
        if (r < LANG_COUNT) {
            ram->dst_val[r]    = 1u;
            ram->dst_shadow[r] = 1u;
            ram->snap_val[r]   = 1u;
        }
    }
    for (lu_u32 i = 0u; i < LANG_META_AVAIL_BYTES; i++) {
        d->saved_meta_avail[i] = ram->meta_avail[i];
        ram->meta_avail[i]     = 0u; /* 0 = enabled/selectable */
    }
    ram->row_en9[LANG_CANADIAN_FRENCH] = 1u;
    d->saved_valid = 1u;

    if (force_english) {
        d->active_lang      = LANG_ENGLISH;
        d->staged           = LANG_ENGLISH;
        d->force_en_applied = 1u;
        ram->setting_lang        = LANG_ENGLISH;
        ram->setting_lang_shadow = LANG_ENGLISH;
        if (bank_fn) {
            (void)lu_dispatch_7_banks(LANG_ENGLISH, bank_fn, bank_ctx);
            d->banks_switched++;
        }
    } else {
        d->active_lang      = stock_lang;
        d->staged           = stock_lang;
        d->force_en_applied = 0u;
    }
}

/* Pure-C cond() self-heal (re-asserts unlock after Sony snapshot restore) */
static inline lu_u32 lu_sim_cond(struct lang_sim_ram *ram, struct lang_unlock_data *d) {
    for (lu_u32 r = 0u; r < LANG_COUNT; r++) {
        ram->dst_val[r]    = 1u;
        ram->dst_shadow[r] = 1u;
        ram->snap_val[r]   = 1u;
    }
    d->unlock_heals++;
    d->last_cond_ret = 1u;
    return 1u;
}

static inline lu_u32 lu_sim_avail(struct lang_sim_ram *ram, struct lang_unlock_data *d) {
    for (lu_u32 i = 0u; i < LANG_META_AVAIL_BYTES; i++) {
        ram->meta_avail[i] = 0u;
    }
    d->last_avail_ret = 0u;
    return 0u;
}

static inline lu_u32 lu_sim_get(struct lang_unlock_data *d) {
    d->gets++;
    return lu_clamp_lang(d->active_lang);
}

static inline void lu_sim_set(struct lang_sim_ram *ram, struct lang_unlock_data *d, lu_u32 idx) {
    if (idx >= LANG_COUNT) return;
    d->staged                = idx;
    d->active_lang           = idx;
    ram->setting_lang        = idx;
    ram->setting_lang_shadow = idx;
}

static inline lu_u32 lu_sim_commit(struct lang_sim_ram *ram,
                                   struct lang_unlock_data *d,
                                   lu_u32 alias,
                                   lu_switch_bank_fn bank_fn,
                                   void *bank_ctx) {
    lu_u32 idx = lu_alias_to_idx(alias);
    if (idx >= LANG_COUNT) return 0u;
    d->commits++;
    d->last_alias            = alias;
    d->staged                = idx;
    d->active_lang           = idx;
    d->user_overridden       = 1u;
    ram->setting_lang        = idx;
    ram->setting_lang_shadow = idx;
    if (bank_fn) {
        (void)lu_dispatch_7_banks(idx, bank_fn, bank_ctx);
        d->banks_switched++;
    } else {
        d->banks_deferred++;
    }
    return 1u;
}

/* Pure-C Level 38 Put-Back: restores stock regional mask & language bit-for-bit */
static inline void lu_sim_putback(struct lang_sim_ram *ram,
                                  struct lang_unlock_data *d,
                                  lu_switch_bank_fn bank_fn,
                                  void *bank_ctx) {
    if (!d->saved_valid) return;
    for (lu_u32 r = 0u; r < LANG_DST_SLOTS; r++) {
        ram->dst_val[r]    = d->saved_dst_raw[r];
        ram->dst_shadow[r] = d->saved_dst_raw[r];
        ram->snap_val[r]   = d->saved_snap_raw[r];
    }
    for (lu_u32 i = 0u; i < LANG_META_AVAIL_BYTES; i++) {
        ram->meta_avail[i] = d->saved_meta_avail[i];
    }
    ram->row_en9[LANG_CANADIAN_FRENCH] = 0u;
    lu_u32 stock_lang = lu_clamp_lang(d->saved_stock_lang);
    ram->setting_lang        = stock_lang;
    ram->setting_lang_shadow = stock_lang;
    d->active_lang           = stock_lang;
    d->putback_restored      = 1u;
    if (bank_fn) {
        (void)lu_dispatch_7_banks(stock_lang, bank_fn, bank_ctx);
        d->banks_switched++;
    }
}

#endif /* LANG_UNLOCK_CORE_H */
