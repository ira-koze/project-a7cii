/*
 * lang_unlock_block.c — Freestanding AArch64 Pure-Integer PIC Block for Wave 31 Track 5:
 *                       `lang_unlock_c2_v1` (FORCE_ENGLISH=0) &
 *                       `lang_force_en_c2_v1` (FORCE_ENGLISH=1)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Hard Guarantees:
 *   - 100% Volatile RAM Only: ZERO NAND, ZERO NVRAM, ZERO paid licenses.
 *   - 0 B AP RX cave, 0 B CP RX cave, 0 live-leaf row leaks!
 *   - Pure integer PIC: 0 ADRP, 0 ARMv8.1 LSE, 0 FP-arith, 0 FP/SIMD regs in .text,
 *     0 .data/.bss/.got/.rela sections, lock-free lang_get() (0 bl/blr/svc).
 *   - Real-camera libObj.so ResourceManager::switchBank x7 with strict 5-point safety
 *     guard (libObj base + INST/SWITCHBANK prologue match + non-NULL impl/ntf/mgr +
 *     max_banks > 0xe3 + non-NULL entries) so QEMU minimal stubs skip cleanly while
 *     real cameras switch all 7 .uxc string/font banks immediately!
 */
#include "lang_unlock_core.h"

#ifndef FORCE_ENGLISH
#define FORCE_ENGLISH 0
#endif

#if FORCE_ENGLISH
#define BLOCK_MAGIC LANG_FORCE_EN_MAGIC
#else
#define BLOCK_MAGIC LANG_UNLOCK_MAGIC
#endif

#include "lang_unlock_pool.h"

typedef lu_u8  u8;
typedef lu_u16 u16;
typedef lu_u32 u32;
typedef lu_u64 u64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*switch_bank_t)(u32 grp, u32 bank);

/* Standardized 64-byte Level 37 PIC block header at offset 0x00 of pb_block */
struct lang_hdr {
    u32 magic, version;    /* +0x00 ('LANG' or 'LANE'), +0x04 (1) */
    u64 base;              /* +0x08: appFw.so load base */
    u64 data;              /* +0x10: 4 KB anonymous RW lang_unlock_data */
    u32 e_avail;           /* +0x18: 0x40 (pinned in .text.1avail) */
    u32 e_get;             /* +0x1c */
    u32 e_set;             /* +0x20 */
    u32 e_commit;          /* +0x24 */
    u32 e_cond;            /* +0x28 */
    u32 nrows;             /* +0x2c: 34 */
    u32 flags;             /* +0x30: FORCE_ENGLISH (0 or 1) */
    u32 e_switch_banks;    /* +0x34: direct bank-switch helper for L37/L38 loader */
    u32 pad[2];            /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct lang_hdr) == 0x40u, "lang_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct lang_hdr, e_avail)        == 0x18u, "e_avail");
_Static_assert(__builtin_offsetof(struct lang_hdr, e_switch_banks) == 0x34u, "e_switch_banks");

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct lang_hdr H = {
    BLOCK_MAGIC, LANG_UNLOCK_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, LANG_COUNT, (u32)FORCE_ENGLISH, 0u, { 0u, 0u }
};

#define DATA() ((volatile struct lang_unlock_data *)H.data)

static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static u64 resolve_libobj_base(volatile struct lang_unlock_data *d) {
    u64 lo = d->libobj_base;
    if (lo >= 0x10000ULL) return lo;
    if (H.base < 0x10000ULL) return 0ULL;
    dlsym_t fn_dlsym = (dlsym_t)(H.base + APPFW_DLSYM);
    static const char sym_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    void *p = fn_dlsym((void *)0, sym_inst);
    u64 addr = (u64)(unsigned long)p;
    if (addr > LIBOBJ_INST) {
        u64 cand = addr - LIBOBJ_INST;
        if ((cand & 0xFFFULL) == 0ULL && prologue_ok(cand, LIBOBJ_INST, G_LIBOBJ_INST, 7u)) {
            d->libobj_base = cand;
            return cand;
        }
    }
    return 0ULL;
}

static void sw_bank_tramp(void *ctx, u16 grp, u8 bank) {
    switch_bank_t fn = (switch_bank_t)ctx;
    (void)fn((u32)grp, (u32)bank);
}

/*
 * Write active language to appFw.so volatile .bss (`setting_language` @ 0x07e72080)
 * and its in-RAM shadow pointer (*(0x07e72088 + 0x08)) ONLY.
 * ZERO NVRAM / Backup writes!
 */
static void write_volatile_setting_lang(u32 idx) {
    if (H.base < 0x10000ULL || idx >= LANG_COUNT) return;
    *(volatile u32 *)(H.base + APPFW_SETTING_LANG_VA) = idx;
    u64 shadow_p = *(const volatile u64 *)(H.base + APPFW_SETTING_LANG_META_VA + 0x08ULL);
    if (shadow_p >= 0x10000ULL && (shadow_p & 3ULL) == 0ULL) {
        *(volatile u32 *)shadow_p = idx;
    }
}

/*
 * Re-assert all 34 language_dst[0..33] volatile .bss flags (+ shadow + snapshot) = 1
 * so Sony's native row[0..33].cond() callbacks and model snapshot restores keep all
 * 34 built-in Ver. 2.01 languages visible in `Setup -> Area/Date -> Language`.
 */
static void heal_language_dst_ram(void) {
    if (H.base < 0x10000ULL) return;
    for (u32 r = 0u; r < LANG_COUNT; r++) {
        u64 slot = H.base + APPFW_LANG_DST_BASE_VA + (u64)r * APPFW_LANG_DST_STRIDE;
        *(volatile u32 *)slot = 1u;
        u64 sh = *(const volatile u64 *)(slot + 0x08ULL);
        if (sh >= 0x10000ULL && (sh & 3ULL) == 0ULL) {
            *(volatile u32 *)sh = 1u;
        }
        u64 snap = H.base + APPFW_LANG_SNAP_BASE_VA + (u64)r * APPFW_LANG_SNAP_STRIDE;
        *(volatile u32 *)snap = 1u;
    }
}

/*
 * Clear setting_language_meta +0x14..+0x36 (leaf + 34 row avail bytes) to 0 (enabled)
 * so no regional or stale inhibition greys out any of the 34 languages.
 */
static void heal_language_meta_avail(void) {
    if (H.base < 0x10000ULL) return;
    volatile u8 *av = (volatile u8 *)(H.base + APPFW_SETTING_LANG_META_VA + 0x14ULL);
    for (u32 i = 0u; i < LANG_META_AVAIL_BYTES; i++) {
        av[i] = 0u;
    }
}

/*
 * Safe 7-bank ResourceManager::switchBank dispatcher.
 * Strictly verifies libObj.so prologues and initialized ResourceManagerImpl internals
 * (`impl`, `impl+0x18`, `impl+0x20`, `max_banks > 0xe3`, `entries != NULL`) before
 * calling `switchBank`, so minimal QEMU stubs safely defer while real cameras apply
 * all 7 .uxc string/font banks immediately!
 */
__attribute__((used))
u32 lang_switch_banks(u32 idx) {
    volatile struct lang_unlock_data *d = DATA();
    if (!d || idx >= LANG_COUNT) return 0u;

    u64 lo = resolve_libobj_base(d);
    if (lo < 0x10000ULL ||
        !prologue_ok(lo, LIBOBJ_INST, G_LIBOBJ_INST, 7u) ||
        !prologue_ok(lo, LIBOBJ_SWITCHBANK, G_LIBOBJ_SWITCHBANK, 5u)) {
        d->banks_deferred++;
        return 0u;
    }

    u64 impl = *(const volatile u64 *)(lo + LIBOBJ_IMPL);
    if (impl < 0x10000ULL || (impl & 7ULL) != 0ULL) {
        d->banks_deferred++;
        return 0u;
    }
    u64 ntf = *(const volatile u64 *)(impl + 0x18ULL);
    u64 mgr = *(const volatile u64 *)(impl + 0x20ULL);
    if (ntf < 0x10000ULL || mgr < 0x10000ULL || (mgr & 7ULL) != 0ULL) {
        d->banks_deferred++;
        return 0u;
    }
    u16 max_banks = *(const volatile u16 *)(mgr + 0x108ULL + 2ULL);
    u64 entries   = *(const volatile u64 *)(mgr + 0x108ULL + 0x10ULL);
    if (max_banks <= LANG_BANK_GRP_FUNC_J || entries < 0x10000ULL) {
        d->banks_deferred++;
        return 0u;
    }

    switch_bank_t fn_sb = (switch_bank_t)(lo + LIBOBJ_SWITCHBANK);
    (void)lu_dispatch_7_banks(idx, sw_bank_tramp, (void *)fn_sb);
    d->banks_switched++;
    return 1u;
}

/* LEAF +0xA8: avail() — pinned at offset 0x40; returns 0 (enabled/selectable) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#else
__attribute__((used))
#endif
u32 lang_avail(void) {
    volatile struct lang_unlock_data *d = DATA();
    heal_language_meta_avail();
    if (d) {
        d->last_avail_ret = 0u;
    }
    return 0u;
}

/* LEAF +0x70: cond() — self-heals all 34 language_dst flags & returns 1 (visible even on J1!) */
__attribute__((used))
u32 lang_cond(void) {
    volatile struct lang_unlock_data *d = DATA();
    heal_language_dst_ram();
    if (d) {
        d->unlock_heals++;
        d->last_cond_ret = 1u;
    }
    return 1u;
}

/* LEAF +0x78: get() — 100% lock-free pure read (0 bl/blr/svc!) */
__attribute__((used))
u32 lang_get(void) {
    volatile struct lang_unlock_data *d = DATA();
    if (!d) return LANG_ENGLISH;
    d->gets++;
    u32 v = d->active_lang;
    return (v < LANG_COUNT) ? v : LANG_ENGLISH;
}

/* LEAF +0x80: set(idx) — volatile RAM update ONLY (0 NVRAM writes!) */
__attribute__((used))
void lang_set(u32 idx) {
    volatile struct lang_unlock_data *d = DATA();
    if (!d || idx >= LANG_COUNT) return;
    d->staged      = idx;
    d->active_lang = idx;
    write_volatile_setting_lang(idx);
}

/* LEAF +0x88: commit(alias) — honors explicit user choice, updates RAM + 7 ResourceManager banks! */
__attribute__((used))
u32 lang_commit(u32 alias) {
    volatile struct lang_unlock_data *d = DATA();
    if (!d) return 0u;
    u32 idx = lu_alias_to_idx(alias);
    if (idx >= LANG_COUNT) return 0u;

    d->commits++;
    d->last_alias      = alias;
    d->staged          = idx;
    d->active_lang     = idx;
    d->user_overridden = 1u;

    heal_language_dst_ram();
    heal_language_meta_avail();
    write_volatile_setting_lang(idx);
    (void)lang_switch_banks(idx);
    return 1u;
}
