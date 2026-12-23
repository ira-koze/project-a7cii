/*
 * test_lang_unlock_v1.c — Standalone Clean-Room Unit Tests for Wave 31 Track 5:
 *                         `lang_unlock_c2_v1` & `lang_force_en_c2_v1`
 * Compiled & executed natively on Host x86_64 AND under WSL2 qemu-aarch64-static Cortex-A53
 * with `-O2 -Wall -Wextra -Werror`.
 *
 * Tests:
 *   1. Japanese-domestic J1 body (only Japanese enabled -> stock Language leaf HIDDEN!)
 *   2. South Korean KR2 body (Korean + Chinese, NO English -> English hidden in stock!)
 *   3. Chinese CN1 body (Simplified/Traditional Chinese, NO English!)
 *   4. US/EU UC2/E38 multi-language body (English default, 33 stock rows -> 34 with CA French)
 *   5. `--unlock-lang` (`lang_unlock_c2_v1`): all 34 languages visible & selectable, leaf visible
 *      even on JP-only J1, stock active language preserved until user selects another, clean
 *      bit-exact Level 38 Put-Back!
 *   6. `--force-english` (`lang_force_en_c2_v1`): unlocks all 34 languages AND immediately forces
 *      English (0x00) + all 7 ResourceManager banks on JP/KR/CN bodies, honors explicit user
 *      language changes afterward, self-heals after Sony snapshot restore, and restores original
 *      stock regional mask & stock language bit-for-bit on Level 38 Put-Back!
 *   7. Full 34-language alias/index/bank-table invariants & out-of-range guard checks.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lang_unlock_core.h"

static int g_checks = 0;

#define CHK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        exit(1); \
    } \
} while (0)

struct bank_log {
    lu_u32 count;
    lu_u16 grp[64];
    lu_u8  bank[64];
};

static void record_bank(void *ctx, lu_u16 grp, lu_u8 bank) {
    struct bank_log *bl = (struct bank_log *)ctx;
    if (bl->count < 64u) {
        bl->grp[bl->count]  = grp;
        bl->bank[bl->count] = bank;
    }
    bl->count++;
}

static void init_region_ram(struct lang_sim_ram *ram, lu_u32 default_lang, lu_u64 mask64, lu_u8 leaf_inh) {
    memset(ram, 0, sizeof(*ram));
    ram->setting_lang        = default_lang;
    ram->setting_lang_shadow = default_lang;
    for (lu_u32 r = 0u; r < LANG_DST_SLOTS; r++) {
        lu_u32 en = (r < 64u && ((mask64 >> r) & 1ULL)) ? 1u : 0u;
        ram->dst_val[r]    = en;
        ram->dst_shadow[r] = en;
        ram->snap_val[r]   = en;
    }
    for (lu_u32 r = 0u; r < LANG_COUNT; r++) {
        ram->row_en9[r] = (r == LANG_CANADIAN_FRENCH) ? 0u : 1u; /* exact Ver. 2.01 stock */
    }
    ram->meta_avail[0] = leaf_inh;
    for (lu_u32 i = 1u; i < LANG_META_AVAIL_BYTES; i++) {
        ram->meta_avail[i] = 0u;
    }
}

static void verify_bank_batch(const struct bank_log *bl, lu_u32 base_off, lu_u32 lang_idx) {
    const struct lang_bank_entry *e = &LANG_BANK_TABLE[lang_idx];
    CHK(bl->count >= base_off + 7u, "7 banks dispatched");
    CHK(bl->grp[base_off + 0u] == LANG_BANK_GRP_MAIN   && bl->bank[base_off + 0u] == e->b3b,   "bank 0x3b");
    CHK(bl->grp[base_off + 1u] == LANG_BANK_GRP_F      && bl->bank[base_off + 1u] == e->b27,   "bank 0x27");
    CHK(bl->grp[base_off + 2u] == LANG_BANK_GRP_FUNC_J && bl->bank[base_off + 2u] == e->be3,   "bank 0xe3");
    CHK(bl->grp[base_off + 3u] == LANG_BANK_GRP_G      && bl->bank[base_off + 3u] == e->b04,   "bank 0x04");
    CHK(bl->grp[base_off + 4u] == LANG_BANK_GRP_MENU   && bl->bank[base_off + 4u] == e->b03,   "bank 0x03");
    CHK(bl->grp[base_off + 5u] == LANG_BANK_GRP_STYLE  && bl->bank[base_off + 5u] == e->b43,   "bank 0x43");
    CHK(bl->grp[base_off + 6u] == LANG_BANK_GRP_ORIENT && bl->bank[base_off + 6u] == e->b05_v, "bank 0x05");
}

static void test_jp_domestic_j1(void) {
    struct lang_sim_ram ram, stock_copy;
    struct lang_unlock_data d;
    struct bank_log bl;

    /* J1 Japan-only body: ONLY Japanese (bit 1) installed -> stock leaf_cond() == 0 (HIDDEN!) */
    lu_u64 jp_mask = (1ULL << LANG_JAPANESE);
    init_region_ram(&ram, LANG_JAPANESE, jp_mask, 1u);
    stock_copy = ram;

    CHK(lu_sim_count_visible_rows(&ram) == 1u, "J1 stock has only 1 visible language (Japanese)");
    CHK(lu_sim_row_visible(&ram, LANG_ENGLISH) == 0u, "J1 stock hides English");
    CHK(lu_sim_stock_leaf_cond(&ram) == 0u, "J1 stock completely hides Setup -> Area/Date -> Language leaf");

    /* 1A. Test lang_unlock_c2_v1 (unlock-only) on J1 */
    memset(&d, 0, sizeof(d));
    memset(&bl, 0, sizeof(bl));
    lu_sim_apply(&ram, &d, 0u, record_bank, &bl);

    CHK(d.saved_valid == 1u, "J1 saved_valid");
    CHK(d.saved_stock_lang == LANG_JAPANESE, "J1 saved stock lang = Japanese");
    CHK(d.saved_dst_lo == (1u << LANG_JAPANESE) && d.saved_dst_hi == 0u, "J1 saved mask exact");
    CHK(lu_sim_count_visible_rows(&ram) == LANG_COUNT, "J1 unlock exposes all 34 languages");
    CHK(lu_sim_row_visible(&ram, LANG_ENGLISH) == 1u, "J1 unlock exposes English");
    CHK(lu_sim_row_visible(&ram, LANG_CANADIAN_FRENCH) == 1u, "J1 unlock exposes Canadian French");
    CHK(lu_sim_cond(&ram, &d) == 1u, "J1 Language leaf cond() == 1 (visible!)");
    CHK(lu_sim_avail(&ram, &d) == 0u, "J1 Language leaf avail() == 0 (enabled!)");
    CHK(lu_sim_get(&d) == LANG_JAPANESE, "J1 unlock-only preserves current lang until user picks");
    CHK(bl.count == 0u, "J1 unlock-only does not force bank switch on apply");

    /* User navigates to Language menu and selects English (0) */
    lu_sim_set(&ram, &d, LANG_ENGLISH);
    CHK(lu_sim_get(&d) == LANG_ENGLISH, "J1 set(English) reflected in get()");
    CHK(lu_sim_commit(&ram, &d, lu_idx_to_alias(LANG_ENGLISH), record_bank, &bl) == 1u, "J1 commit(English) ok");
    CHK(ram.setting_lang == LANG_ENGLISH && ram.setting_lang_shadow == LANG_ENGLISH, "J1 volatile RAM updated to English");
    CHK(d.user_overridden == 1u, "J1 user_overridden set");
    verify_bank_batch(&bl, 0u, LANG_ENGLISH);

    /* Simulate Sony model snapshot overwrite trying to lock languages back down -> cond() self-heals! */
    ram.dst_val[LANG_ENGLISH] = 0u;
    ram.dst_val[LANG_KOREAN]  = 0u;
    CHK(lu_sim_cond(&ram, &d) == 1u, "J1 cond() self-heals");
    CHK(lu_sim_count_visible_rows(&ram) == LANG_COUNT, "J1 all 34 rows restored by self-heal");

    /* Put-Back restores stock J1 state bit-for-bit */
    lu_sim_putback(&ram, &d, record_bank, &bl);
    CHK(memcmp(&ram, &stock_copy, sizeof(ram)) == 0, "J1 put-back restores stock RAM bit-for-bit");
    CHK(lu_sim_stock_leaf_cond(&ram) == 0u, "J1 stock leaf hidden again after put-back");
    verify_bank_batch(&bl, 7u, LANG_JAPANESE);
}

static void test_kr_force_english_kr2(void) {
    struct lang_sim_ram ram, stock_copy;
    struct lang_unlock_data d;
    struct bank_log bl;

    /* KR2 South Korean body: Korean + Simplified/Traditional Chinese, NO English */
    lu_u64 kr_mask = (1ULL << LANG_KOREAN) | (1ULL << LANG_CHINESE_SIMPLIFIED) | (1ULL << LANG_CHINESE_TRADITIONAL);
    init_region_ram(&ram, LANG_KOREAN, kr_mask, 0u);
    stock_copy = ram;

    CHK(lu_sim_count_visible_rows(&ram) == 3u, "KR2 stock has 3 languages");
    CHK(lu_sim_row_visible(&ram, LANG_ENGLISH) == 0u, "KR2 stock blocks English");
    CHK(lu_sim_row_visible(&ram, LANG_KOREAN) == 1u, "KR2 stock allows Korean");

    /* Apply lang_force_en_c2_v1 (`--force-english`) */
    memset(&d, 0, sizeof(d));
    memset(&bl, 0, sizeof(bl));
    lu_sim_apply(&ram, &d, 1u, record_bank, &bl);

    CHK(d.magic_echo == LANG_FORCE_EN_MAGIC, "KR2 force-English magic");
    CHK(d.force_english == 1u && d.force_en_applied == 1u, "KR2 force-English flags set");
    CHK(d.saved_stock_lang == LANG_KOREAN, "KR2 saved stock = Korean (28)");
    CHK(lu_sim_get(&d) == LANG_ENGLISH, "KR2 immediately switches active language to English (0)");
    CHK(ram.setting_lang == LANG_ENGLISH && ram.setting_lang_shadow == LANG_ENGLISH, "KR2 volatile RAM = English");
    CHK(lu_sim_count_visible_rows(&ram) == LANG_COUNT, "KR2 unlocks all 34 languages too");
    CHK(lu_sim_avail(&ram, &d) == 0u && lu_sim_cond(&ram, &d) == 1u, "KR2 Language menu enabled & visible");
    verify_bank_batch(&bl, 0u, LANG_ENGLISH);

    /* User later opens Setup -> Area/Date -> Language and chooses French (2), then Korean (28) */
    lu_sim_set(&ram, &d, LANG_FRENCH);
    CHK(lu_sim_commit(&ram, &d, lu_idx_to_alias(LANG_FRENCH), record_bank, &bl) == 1u, "KR2 user picks French");
    CHK(d.user_overridden == 1u && lu_sim_get(&d) == LANG_FRENCH, "KR2 honors explicit French choice");
    verify_bank_batch(&bl, 7u, LANG_FRENCH);

    lu_sim_set(&ram, &d, LANG_KOREAN);
    CHK(lu_sim_commit(&ram, &d, lu_idx_to_alias(LANG_KOREAN), record_bank, &bl) == 1u, "KR2 user switches back to Korean");
    CHK(lu_sim_get(&d) == LANG_KOREAN, "KR2 honors explicit Korean choice");
    verify_bank_batch(&bl, 14u, LANG_KOREAN);

    /* Level 38 Put-Back restores exact stock KR2 mask & Korean default bit-for-bit */
    lu_sim_putback(&ram, &d, record_bank, &bl);
    CHK(memcmp(&ram, &stock_copy, sizeof(ram)) == 0, "KR2 put-back restores stock RAM bit-for-bit");
    CHK(d.putback_restored == 1u, "KR2 putback_restored flag");
    verify_bank_batch(&bl, 21u, LANG_KOREAN);
}

static void test_cn_and_us_eu_and_all34(void) {
    struct lang_sim_ram ram, stock_copy;
    struct lang_unlock_data d;
    struct bank_log bl;

    /* CN1 Chinese body: Simplified Chinese only (like J1, leaf hidden!) */
    init_region_ram(&ram, LANG_CHINESE_SIMPLIFIED, (1ULL << LANG_CHINESE_SIMPLIFIED), 0u);
    stock_copy = ram;
    CHK(lu_sim_stock_leaf_cond(&ram) == 0u, "CN1 single-language body hides Language leaf");

    memset(&d, 0, sizeof(d));
    memset(&bl, 0, sizeof(bl));
    lu_sim_apply(&ram, &d, 1u, record_bank, &bl);
    CHK(lu_sim_get(&d) == LANG_ENGLISH && lu_sim_count_visible_rows(&ram) == LANG_COUNT, "CN1 force-English + 34 unlocked");
    lu_sim_putback(&ram, &d, record_bank, &bl);
    CHK(memcmp(&ram, &stock_copy, sizeof(ram)) == 0, "CN1 bit-exact put-back");

    /* US/EU multi-language body (33 stock rows, Canadian French row 33 disabled in stock) */
    lu_u64 eu_mask = ((1ULL << 33u) - 1ULL);
    init_region_ram(&ram, LANG_ENGLISH, eu_mask, 0u);
    stock_copy = ram;
    CHK(lu_sim_count_visible_rows(&ram) == 33u, "US/EU stock has 33 visible rows");

    memset(&d, 0, sizeof(d));
    memset(&bl, 0, sizeof(bl));
    lu_sim_apply(&ram, &d, 0u, record_bank, &bl);
    CHK(lu_sim_count_visible_rows(&ram) == 34u, "US/EU unlock exposes all 34 rows incl. Canadian French");

    /* Cycle ALL 34 languages via set() + commit(alias) and verify exact bank table dispatch */
    for (lu_u32 i = 0u; i < LANG_COUNT; i++) {
        lu_u32 alias = lu_idx_to_alias(i);
        CHK(alias == LANG_ALIAS_BASE + i, "alias bijection");
        CHK(lu_alias_to_idx(alias) == i, "reverse alias bijection");
        bl.count = 0u;
        lu_sim_set(&ram, &d, i);
        CHK(lu_sim_get(&d) == i, "get == staged idx");
        CHK(lu_sim_commit(&ram, &d, alias, record_bank, &bl) == 1u, "commit all 34");
        CHK(ram.setting_lang == i && d.active_lang == i, "active lang updated");
        verify_bank_batch(&bl, 0u, i);
    }

    /* Out-of-bounds guards */
    lu_u32 cur = lu_sim_get(&d);
    lu_sim_set(&ram, &d, 34u);
    lu_sim_set(&ram, &d, 0xFFFFFFFFu);
    CHK(lu_sim_get(&d) == cur, "out-of-range set() rejected");
    CHK(lu_sim_commit(&ram, &d, 2843u, record_bank, &bl) == 0u, "alias < 2844 rejected");
    CHK(lu_sim_commit(&ram, &d, 2878u, record_bank, &bl) == 0u, "alias > 2877 rejected");

    /* Clean Put-Back */
    lu_sim_putback(&ram, &d, record_bank, &bl);
    CHK(memcmp(&ram, &stock_copy, sizeof(ram)) == 0, "US/EU bit-exact put-back");
}

int main(void) {
    test_jp_domestic_j1();
    test_kr_force_english_kr2();
    test_cn_and_us_eu_and_all34();
    printf("ALL %d LANG_UNLOCK UNIT ASSERTIONS PASSED (J1/KR2/CN1/US-EU + ALL 34 LANGUAGES + FORCE-EN + PUT-BACK)!\n",
           g_checks);
    return 0;
}
