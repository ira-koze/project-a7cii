/*
 * vertical_ntsc_core.h — Pure-Integer Clean-Room Core for Wave 32 Community Parity:
 *                        `vertical_ntsc_c2_v1` (Native Vertical Display Orientation +
 *                        Skip "Running on NTSC." / "Running on PAL." Wake-Resume Popup)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * 100% Volatile RAM Only:
 *   - ZERO NAND writes, ZERO NVRAM writes, ZERO paid commercial license touches.
 *   - 0 B AP RX cave, 0 B CP RX cave, 0 live-leaf row leaks, 0% brick risk.
 *   - Pulling the battery for 10 seconds returns the camera to 100% factory stock.
 *
 * Feature 1 — Native Vertical Display Orientation (`appFw.so`, Tab 7 G06 Display Option):
 *   - Leaf 0x05A19A90 (`didx=0x0418`, `grp=0x040B`, `sid=0x07E3`, nrows=2, rows=0x059C0F68)
 *   - Tab 7 G06 (`0x051F3870`, gid=54, n_items=9): 7 -> 8 visible children (<= 18 cap!)
 *   - Duplicate alternate-model leaf 0x05A28AE8 (`didx=0x041C`, Tab 7 G07) left untouched.
 *   - Volatile `.bss` state `appfw + 0x07E732B8` (0=ON, 1=OFF) + meta `0x07E732C0` (+0x08 shadow*,
 *     +0x14 leaf avail, +0x15 row0 ON avail, +0x16 row1 OFF avail) + live `sid=0x07E3` notify
 *     (`0x02506218` when observer registry is initialized), with ZERO NVRAM persistence!
 *   - Honors Sony TC/U-Bit mutual exclusion (`appfw + 0x07E732D8`, `sid=0x07E4`: 0=Counter,
 *     1=TC, 2=U-Bit, UXC 0x0064FD): greys out and refuses ON while TC/U-Bit is active.
 *
 * Feature 2 — Skip "Running on NTSC." / "Running on PAL." Wake-Resume Popup (`appFw.so`):
 *   - Site A (`0x020617A4`): `b.ne #0x206189c` (`0x540007C1`) -> `b #0x206189c` (`0x1400003E`)
 *   - Site B (`0x02061D08`): `b.ne #0x2061dd0` (`0x54000641`) -> `b #0x2061dd0` (`0x14000032`)
 *   - Suppresses popup on every Suspend-to-RAM wake & power-switch cycle (preserved all day by
 *     Wake-Heal) with bit-exact Level 38 Put-Back and 0 NAND/NVRAM writes. Cold battery-pull
 *     boot runs REP_BOOT before USB volatile load.
 */
#ifndef VERTICAL_NTSC_CORE_H
#define VERTICAL_NTSC_CORE_H

typedef unsigned char      vn_u8;
typedef unsigned short     vn_u16;
typedef unsigned int       vn_u32;
typedef int                vn_i32;
typedef unsigned long long vn_u64;
typedef long long          vn_i64;

/* Module identity constants */
#define VNTSC_MAGIC                  0x53544E56u /* 'VNTS' */
#define VNTSC_VERSION                1u

/* Exact Ver. 2.01 Vertical Display menu geometry (Tab 7 G06 Display Option) */
#define VNTSC_LEAF_VA                0x05A19A90ULL
#define VNTSC_LEAF_DIDX              0x0418u
#define VNTSC_LEAF_GRP               0x040Bu /* 1035 */
#define VNTSC_LEAF_SID               0x07E3u
#define VNTSC_NROWS                  2u
#define VNTSC_ROW0_VA                0x059C0F68ULL
#define VNTSC_ROW1_VA                0x059C1020ULL
#define VNTSC_LEAF_EN9_VA            (VNTSC_LEAF_VA + 0x3EULL) /* 0x05A19ACE */
#define VNTSC_ROW0_EN9_VA            (VNTSC_ROW0_VA + 0x32ULL) /* 0x059C0F9A */
#define VNTSC_ROW1_EN9_VA            (VNTSC_ROW1_VA + 0x32ULL) /* 0x059C1052 */

#define VNTSC_ALIAS_ON               3148u /* 0x0C4C = VERTICAL_DISPLAY_ON  (idx60 = 0) */
#define VNTSC_ALIAS_OFF              3149u /* 0x0C4D = VERTICAL_DISPLAY_OFF (idx60 = 1) */
#define VNTSC_VAL_ON                 0u
#define VNTSC_VAL_OFF                1u

/* Exact Ver. 2.01 TC/U-Bit Display Setting enum (`sid=0x07E4`, getter `0x0286CAC8`) */
#define VNTSC_TCUB_COUNTER           0u
#define VNTSC_TCUB_TC                1u
#define VNTSC_TCUB_UBIT              2u

/* Exact Ver. 2.01 appFw.so volatile .bss addresses (relative to appFw.so load base) */
#define APPFW_SETTING_VD_VA          0x07E732B8ULL /* uint32_t setting_vertical_display (0=ON, 1=OFF) */
#define APPFW_SETTING_VD_META_VA     0x07E732C0ULL /* +0x00 mirror, +0x08 shadow*, +0x14..+0x16 avail */
#define APPFW_VD_META_AVAIL_BYTES    3u            /* +0x14 leaf, +0x15 row0(ON), +0x16 row1(OFF) */
#define APPFW_SETTING_TC_UB_VA       0x07E732D8ULL /* uint32_t setting_tc_ub_disp_setting (0=Counter,1=TC,2=U-Bit) */
#define APPFW_NOTIFY_READY_A_VA      0x07E4E608ULL /* uint8_t observer registry ready flag A (0x02506090) */
#define APPFW_NOTIFY_READY_B_VA      0x07E4E5E8ULL /* uint8_t observer registry ready flag B (0x02506098) */

/* Exact Ver. 2.01 NTSC/PAL REP_BOOT wake-resume popup branch sites */
#define APPFW_NTSC_SITE_A_VA         0x020617A4ULL
#define APPFW_NTSC_SITE_A_STOCK      0x540007C1u   /* b.ne #0x206189c */
#define APPFW_NTSC_SITE_A_PATCH      0x1400003Eu   /* b    #0x206189c */
#define APPFW_NTSC_SITE_B_VA         0x02061D08ULL
#define APPFW_NTSC_SITE_B_STOCK      0x54000641u   /* b.ne #0x2061dd0 */
#define APPFW_NTSC_SITE_B_PATCH      0x14000032u   /* b    #0x2061dd0 */

/* Bitmask of dynamic en9 slots flipped 0->1 by our loader (restored ONLY if owned by us) */
#define VNTSC_OWN_LEAF_EN9           (1u << 0)
#define VNTSC_OWN_ROW0_EN9           (1u << 1)
#define VNTSC_OWN_ROW1_EN9           (1u << 2)

/*
 * 4 KB anonymous RW volatile control & stock-backup page (`H.data`).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 read-only diagnostics.
 */
struct vertical_ntsc_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    vn_u32 staged;             /* +0x00 (dw[0]): last vntsc_set() value (0=ON, 1=OFF) */
    vn_u32 gets;               /* +0x04 (dw[1]): monotonic vntsc_get() counter */
    vn_u32 commits;            /* +0x08 (dw[2]): monotonic vntsc_commit() counter */
    vn_u32 last_alias;         /* +0x0c (dw[3]): last committed row alias (3148 or 3149) */
    vn_u32 active_vd;          /* +0x10 (dw[4]): active volatile Vertical Display (0=ON, 1=OFF) */
    vn_u32 saved_stock_vd;     /* +0x14 (dw[5]): stock Vertical Display captured before L37 apply */

    /* 0x18..0x4f: Vertical Display + TC/U-Bit + NTSC telemetry (dw[6..19]) */
    vn_u32 notify_sent;        /* +0x18 (dw[6]): live appFw sid=0x7e3 notify calls executed */
    vn_u32 notify_deferred;    /* +0x1c (dw[7]): notify calls safely skipped (stub/uninit) */
    vn_u32 tc_ub_inhibits;     /* +0x20 (dw[8]): avail() grey-outs due to TC/U-Bit active */
    vn_u32 tc_ub_blocked;      /* +0x24 (dw[9]): commit(ON) refusals due to TC/U-Bit active */
    vn_u32 cond_calls;         /* +0x28 (dw[10]): monotonic vntsc_cond() counter */
    vn_u32 avail_calls;        /* +0x2c (dw[11]): monotonic vntsc_avail() counter */
    vn_u32 last_cond_ret;      /* +0x30 (dw[12]): last vntsc_cond() return (1) */
    vn_u32 last_avail_ret;     /* +0x34 (dw[13]): last vntsc_avail() return (0=ok, 1=inhibited) */
    vn_u32 owned_en9_mask;     /* +0x38 (dw[14]): bits 0..2 = en9 slots flipped 0->1 by us */
    vn_u32 saved_valid;        /* +0x3c (dw[15]): 1 once stock volatile state captured */
    vn_u32 putback_restored;   /* +0x40 (dw[16]): 1 after L38 restores stock RAM state */
    vn_u32 ntsc_sites_patched; /* +0x44 (dw[17]): 2 when both NTSC/PAL branches are active */
    vn_u32 err;                /* +0x48 (dw[18]): error bitmask (0 = clean) */
    vn_u32 magic_echo;         /* +0x4c (dw[19]): 'VNTS' */

    /* 0x50+: Full volatile stock backup for bit-exact Level 38 Put-Back */
    vn_u32 saved_meta_mirror;  /* +0x50: exact stock *(0x07E732C0) */
    vn_u32 saved_shadow_val;   /* +0x54: exact stock *(*(0x07E732C0 + 0x08)) */
    vn_u32 saved_shadow_valid; /* +0x58: 1 if stock shadow pointer was readable */
    vn_u16 saved_leaf_en9;     /* +0x5c: stock leaf+0x3E en9 (0 standalone, 1 w/ sleeper_pack) */
    vn_u16 saved_row0_en9;     /* +0x5e: stock row0+0x32 en9 */
    vn_u16 saved_row1_en9;     /* +0x60: stock row1+0x32 en9 */
    vn_u8  saved_meta_avail[APPFW_VD_META_AVAIL_BYTES]; /* +0x62..+0x64: stock +0x14..+0x16 */
    vn_u8  pad_tail[3];
};

_Static_assert(sizeof(struct vertical_ntsc_data) <= 4096u, "vertical_ntsc_data must fit in 4 KB");
_Static_assert(__builtin_offsetof(struct vertical_ntsc_data, active_vd)          == 0x10u, "dw[4]");
_Static_assert(__builtin_offsetof(struct vertical_ntsc_data, saved_stock_vd)     == 0x14u, "dw[5]");
_Static_assert(__builtin_offsetof(struct vertical_ntsc_data, notify_sent)        == 0x18u, "dw[6]");
_Static_assert(__builtin_offsetof(struct vertical_ntsc_data, tc_ub_blocked)      == 0x24u, "dw[9]");
_Static_assert(__builtin_offsetof(struct vertical_ntsc_data, owned_en9_mask)     == 0x38u, "dw[14]");
_Static_assert(__builtin_offsetof(struct vertical_ntsc_data, saved_valid)        == 0x3cu, "dw[15]");
_Static_assert(__builtin_offsetof(struct vertical_ntsc_data, ntsc_sites_patched) == 0x44u, "dw[17]");
_Static_assert(__builtin_offsetof(struct vertical_ntsc_data, magic_echo)         == 0x4cu, "dw[19]");

typedef void (*vn_notify_fn)(void *ctx, vn_u32 sid);

static inline vn_u32 vn_clamp_vd(vn_u32 v) {
    return (v <= VNTSC_VAL_OFF) ? v : VNTSC_VAL_OFF;
}

static inline vn_u32 vn_alias_to_val(vn_u32 alias) {
    if (alias == VNTSC_ALIAS_ON)  return VNTSC_VAL_ON;
    if (alias == VNTSC_ALIAS_OFF) return VNTSC_VAL_OFF;
    return 0xFFFFFFFFu;
}

static inline vn_u32 vn_val_to_alias(vn_u32 val) {
    if (val == VNTSC_VAL_ON)  return VNTSC_ALIAS_ON;
    if (val == VNTSC_VAL_OFF) return VNTSC_ALIAS_OFF;
    return 0u;
}

/* Returns 1 when Sony TC/U-Bit Display Setting is active (TC=1 or U-Bit=2), else 0 (Counter=0). */
static inline vn_u32 vn_is_tc_ub_active(vn_u32 tc_ub_setting) {
    return (tc_ub_setting == VNTSC_TCUB_TC || tc_ub_setting == VNTSC_TCUB_UBIT) ? 1u : 0u;
}

/*
 * Exact AArch64 branch simulator for NTSC/PAL Site A (0x020617A4) & Site B (0x02061D08).
 * Models `REP_BOOT` (0x02060DCC):
 *   - Site A (normal boot): shows popup iff (!patched && dst==1 && setting!=default && nw_rst==0)
 *   - Site B (resume wake): shows popup iff (!patched && dst==1 && boot_type==3 && setting!=default)
 * Returns 0 = popup skipped, 0x36B = "Running on NTSC.", 0x373 = "Running on PAL.".
 */
static inline vn_u32 vn_sim_ntsc_site_a(vn_u32 insn, vn_u32 dst, vn_u32 setting,
                                        vn_u32 factory_default, vn_u32 nw_rst) {
    if (insn == APPFW_NTSC_SITE_A_PATCH) return 0u; /* unconditional b #0x206189c */
    if (insn != APPFW_NTSC_SITE_A_STOCK) return 0xFFFFFFFFu;
    if (dst != 1u) return 0u;
    if (setting == factory_default || nw_rst != 0u) return 0u;
    return (setting == 0u) ? 0x36Bu : ((setting == 1u) ? 0x373u : 0xFFFFFFFFu);
}

static inline vn_u32 vn_sim_ntsc_site_b(vn_u32 insn, vn_u32 dst, vn_u32 boot_type,
                                        vn_u32 setting, vn_u32 factory_default) {
    if (insn == APPFW_NTSC_SITE_B_PATCH) return 0u; /* unconditional b #0x2061dd0 */
    if (insn != APPFW_NTSC_SITE_B_STOCK) return 0xFFFFFFFFu;
    if (dst != 1u || boot_type != 3u) return 0u;
    if (setting == factory_default) return 0u;
    return (setting == 0u) ? 0x36Bu : ((setting == 1u) ? 0x373u : 0xFFFFFFFFu);
}

/*
 * Simulated camera RAM model for standalone Host x86_64 & QEMU AArch64 unit tests.
 * Mirrors exact Ver. 2.01 appFw.so volatile .bss + PT_GNU_RELRO + .text sites.
 */
struct vertical_ntsc_sim_ram {
    vn_u32 setting_vd;         /* appfw + 0x07E732B8 (0=ON, 1=OFF) */
    vn_u32 meta_mirror;        /* appfw + 0x07E732C0 (+0x00) */
    vn_u32 shadow_val;         /* *(*(0x07E732C0 + 0x08)) */
    vn_u32 has_shadow;         /* 1 if shadow pointer non-NULL */
    vn_u8  meta_avail[APPFW_VD_META_AVAIL_BYTES]; /* +0x14..+0x16 */
    vn_u32 setting_tc_ub;      /* appfw + 0x07E732D8 (0=Counter, 1=TC, 2=U-Bit) */
    vn_u8  notify_ready_a;     /* appfw + 0x07E4E608 */
    vn_u8  notify_ready_b;     /* appfw + 0x07E4E5E8 */
    vn_u16 leaf_en9;           /* 0x05A19ACE (Tab 7 G06 leaf 0x05A19A90 + 0x3E) */
    vn_u16 row0_en9;           /* 0x059C0F9A (row0 ON  + 0x32) */
    vn_u16 row1_en9;           /* 0x059C1052 (row1 OFF + 0x32) */
    vn_u32 ntsc_insn_a;        /* 0x020617A4 */
    vn_u32 ntsc_insn_b;        /* 0x02061D08 */
    vn_u32 nvram_write_calls;  /* MUST stay 0 across every operation! */
};

static inline void vn_sim_apply(struct vertical_ntsc_sim_ram *ram, struct vertical_ntsc_data *d) {
    vn_u32 cur = vn_clamp_vd(ram->setting_vd);
    if (!d->saved_valid) {
        d->saved_stock_vd     = cur;
        d->saved_meta_mirror  = ram->meta_mirror;
        d->saved_shadow_val   = ram->shadow_val;
        d->saved_shadow_valid = ram->has_shadow ? 1u : 0u;
        d->saved_leaf_en9     = ram->leaf_en9;
        d->saved_row0_en9     = ram->row0_en9;
        d->saved_row1_en9     = ram->row1_en9;
        for (vn_u32 i = 0u; i < APPFW_VD_META_AVAIL_BYTES; i++) {
            d->saved_meta_avail[i] = ram->meta_avail[i];
        }
        d->owned_en9_mask = 0u;
        if (ram->leaf_en9 == 0u) { ram->leaf_en9 = 1u; d->owned_en9_mask |= VNTSC_OWN_LEAF_EN9; }
        if (ram->row0_en9 == 0u) { ram->row0_en9 = 1u; d->owned_en9_mask |= VNTSC_OWN_ROW0_EN9; }
        if (ram->row1_en9 == 0u) { ram->row1_en9 = 1u; d->owned_en9_mask |= VNTSC_OWN_ROW1_EN9; }
        d->saved_valid = 1u;
    }
    d->active_vd          = cur;
    d->staged             = cur;
    d->ntsc_sites_patched = 2u;
    d->magic_echo         = VNTSC_MAGIC;
    ram->ntsc_insn_a      = APPFW_NTSC_SITE_A_PATCH;
    ram->ntsc_insn_b      = APPFW_NTSC_SITE_B_PATCH;
}

static inline vn_u32 vn_sim_cond(struct vertical_ntsc_data *d) {
    if (d) {
        d->cond_calls++;
        d->last_cond_ret = 1u;
    }
    return 1u;
}

static inline vn_u32 vn_sim_avail(struct vertical_ntsc_sim_ram *ram, struct vertical_ntsc_data *d) {
    if (d) d->avail_calls++;
    if (vn_is_tc_ub_active(ram->setting_tc_ub)) {
        ram->meta_avail[0] = 1u;
        ram->meta_avail[1] = 1u;
        ram->meta_avail[2] = 0u;
        if (d) {
            d->tc_ub_inhibits++;
            d->last_avail_ret = 1u;
        }
        return 1u;
    }
    ram->meta_avail[0] = 0u;
    ram->meta_avail[1] = 0u;
    ram->meta_avail[2] = 0u;
    if (d) d->last_avail_ret = 0u;
    return 0u;
}

static inline vn_u32 vn_sim_get(struct vertical_ntsc_data *d) {
    if (!d) return VNTSC_VAL_OFF;
    d->gets++;
    return vn_clamp_vd(d->active_vd);
}

static inline void vn_sim_write_volatile(struct vertical_ntsc_sim_ram *ram, vn_u32 val) {
    ram->setting_vd  = val;
    ram->meta_mirror = val;
    if (ram->has_shadow) ram->shadow_val = val;
}

static inline void vn_sim_set(struct vertical_ntsc_sim_ram *ram, struct vertical_ntsc_data *d, vn_u32 val) {
    if (!d || val > VNTSC_VAL_OFF) return;
    if (val == VNTSC_VAL_ON && vn_is_tc_ub_active(ram->setting_tc_ub)) {
        d->staged    = VNTSC_VAL_OFF;
        d->active_vd = VNTSC_VAL_OFF;
        vn_sim_write_volatile(ram, VNTSC_VAL_OFF);
        return;
    }
    d->staged    = val;
    d->active_vd = val;
    vn_sim_write_volatile(ram, val);
}

static inline vn_u32 vn_sim_commit(struct vertical_ntsc_sim_ram *ram, struct vertical_ntsc_data *d,
                                   vn_u32 alias, vn_notify_fn notify_fn, void *notify_ctx) {
    if (!d) return 0u;
    vn_u32 val = vn_alias_to_val(alias);
    if (val > VNTSC_VAL_OFF) return 0u;

    if (val == VNTSC_VAL_ON && vn_is_tc_ub_active(ram->setting_tc_ub)) {
        d->tc_ub_blocked++;
        d->active_vd = VNTSC_VAL_OFF;
        d->staged    = VNTSC_VAL_OFF;
        vn_sim_write_volatile(ram, VNTSC_VAL_OFF);
        ram->meta_avail[0] = 1u;
        ram->meta_avail[1] = 1u;
        ram->meta_avail[2] = 0u;
        return 0u;
    }

    d->commits++;
    d->last_alias = alias;
    d->staged     = val;
    d->active_vd  = val;
    vn_sim_write_volatile(ram, val);

    if (ram->notify_ready_a && ram->notify_ready_b && notify_fn) {
        notify_fn(notify_ctx, VNTSC_LEAF_SID);
        d->notify_sent++;
    } else {
        d->notify_deferred++;
    }
    return 1u;
}

static inline void vn_sim_putback(struct vertical_ntsc_sim_ram *ram, struct vertical_ntsc_data *d,
                                  vn_notify_fn notify_fn, void *notify_ctx) {
    ram->ntsc_insn_a = APPFW_NTSC_SITE_A_STOCK;
    ram->ntsc_insn_b = APPFW_NTSC_SITE_B_STOCK;
    if (!d || !d->saved_valid) return;

    if (d->owned_en9_mask & VNTSC_OWN_LEAF_EN9) ram->leaf_en9 = d->saved_leaf_en9;
    if (d->owned_en9_mask & VNTSC_OWN_ROW0_EN9) ram->row0_en9 = d->saved_row0_en9;
    if (d->owned_en9_mask & VNTSC_OWN_ROW1_EN9) ram->row1_en9 = d->saved_row1_en9;

    for (vn_u32 i = 0u; i < APPFW_VD_META_AVAIL_BYTES; i++) {
        ram->meta_avail[i] = d->saved_meta_avail[i];
    }
    vn_u32 prev_active = d->active_vd;
    vn_u32 stock_vd    = vn_clamp_vd(d->saved_stock_vd);
    ram->setting_vd    = stock_vd;
    ram->meta_mirror   = d->saved_meta_mirror;
    if (d->saved_shadow_valid && ram->has_shadow) {
        ram->shadow_val = d->saved_shadow_val;
    }
    if (prev_active != stock_vd && ram->notify_ready_a && ram->notify_ready_b && notify_fn) {
        notify_fn(notify_ctx, VNTSC_LEAF_SID);
        d->notify_sent++;
    }
    d->active_vd          = stock_vd;
    d->ntsc_sites_patched = 0u;
    d->putback_restored   = 1u;
}

#endif /* VERTICAL_NTSC_CORE_H */
