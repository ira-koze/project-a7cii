/*
 * vertical_ntsc_block.c — Freestanding AArch64 Pure-Integer PIC Block for Wave 32:
 *                         `vertical_ntsc_c2_v1` (Native Vertical Display Orientation +
 *                         NTSC/PAL Wake-Resume Popup Suppression)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Hard Guarantees:
 *   - 100% Volatile RAM Only: ZERO NAND, ZERO NVRAM, ZERO paid licenses.
 *   - 0 B AP RX cave, 0 B CP RX cave, 0 live-leaf row leaks!
 *   - Pure integer PIC: 0 ADRP, 0 ARMv8.1 LSE, 0 FP-arith, 0 FP/SIMD regs in .text,
 *     0 .data/.bss/.got/.rela sections, lock-free vntsc_get() (0 bl/blr/svc).
 *   - Writes ONLY volatile appFw.so .bss (`0x07E732B8` + valid shadow `*(0x07E732C0+0x08)`
 *     + mirror `0x07E732C0`) and invokes guarded live `notify_sid(0x7e3)` (`0x02506218`)
 *     when Sony's observer registry is live (`0x07E4E608 && 0x07E4E5E8`), WITHOUT ever
 *     calling NVRAM persistence!
 *   - Enforces Sony TC/U-Bit mutual exclusion (`0x07E732D8`: 1=TC, 2=U-Bit) cleanly in both
 *     vntsc_avail() and vntsc_commit() with safe OFF fallback.
 */
#include "vertical_ntsc_core.h"
#include "vertical_ntsc_pool.h"

typedef vn_u8  u8;
typedef vn_u16 u16;
typedef vn_u32 u32;
typedef vn_u64 u64;

typedef void (*notify_sid_t)(u32 sid);

/* Standardized 64-byte Level 37 PIC block header at offset 0x00 of pb_block */
struct vntsc_hdr {
    u32 magic, version;   /* +0x00 ('VNTS'), +0x04 (1) */
    u64 base;             /* +0x08: appFw.so load base */
    u64 data;             /* +0x10: 4 KB anonymous RW vertical_ntsc_data */
    u32 e_avail;          /* +0x18: 0x40 (pinned in .text.1avail) */
    u32 e_get;            /* +0x1c */
    u32 e_set;            /* +0x20 */
    u32 e_commit;         /* +0x24 */
    u32 e_cond;           /* +0x28 */
    u32 nrows;            /* +0x2c: 2 */
    u32 e_notify_sid;     /* +0x30: safe live sid=0x7e3 notify helper for L38 restore */
    u32 pad[3];           /* +0x34..+0x3f */
};

_Static_assert(sizeof(struct vntsc_hdr) == 0x40u, "vntsc_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct vntsc_hdr, e_avail)      == 0x18u, "e_avail");
_Static_assert(__builtin_offsetof(struct vntsc_hdr, e_notify_sid) == 0x30u, "e_notify_sid");

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct vntsc_hdr H = {
    VNTSC_MAGIC, VNTSC_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, VNTSC_NROWS, 0u, { 0u, 0u, 0u }
};

#define DATA() ((volatile struct vertical_ntsc_data *)H.data)

static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static u32 read_tc_ub_setting(void) {
    if (H.base < 0x10000ULL) return VNTSC_TCUB_COUNTER;
    return *(const volatile u32 *)(H.base + APPFW_SETTING_TC_UB_VA);
}

/*
 * Write active Vertical Display state (0=ON, 1=OFF) strictly to volatile appFw.so .bss:
 *   - *(0x07E732B8)            = val  (live setting_vertical_display, 20 callers)
 *   - *(0x07E732C0 + 0x00)     = val  (meta mirror slot)
 *   - *(*(0x07E732C0 + 0x08))  = val  (in-RAM shadow pointer, if initialized & aligned)
 * ZERO NVRAM persistence!
 */
static void write_volatile_vd(u32 val) {
    if (H.base < 0x10000ULL || val > VNTSC_VAL_OFF) return;
    *(volatile u32 *)(H.base + APPFW_SETTING_VD_VA)      = val;
    *(volatile u32 *)(H.base + APPFW_SETTING_VD_META_VA) = val;
    u64 shadow_p = *(const volatile u64 *)(H.base + APPFW_SETTING_VD_META_VA + 0x08ULL);
    if (shadow_p >= 0x10000ULL && (shadow_p & 3ULL) == 0ULL) {
        *(volatile u32 *)shadow_p = val;
    }
}

static void sync_vd_meta_avail(u32 tc_ub_active) {
    if (H.base < 0x10000ULL) return;
    volatile u8 *av = (volatile u8 *)(H.base + APPFW_SETTING_VD_META_VA + 0x14ULL);
    if (tc_ub_active) {
        av[0] = 1u; /* leaf inhibited while TC/U-Bit active */
        av[1] = 1u; /* row 0 (ON) inhibited */
        av[2] = 0u; /* row 1 (OFF) always selectable */
    } else {
        av[0] = 0u;
        av[1] = 0u;
        av[2] = 0u;
    }
}

/*
 * Safe live screen-orientation refresh notifier (`appFw.so` `0x02506218(0x7e3)` -> `0x02506054(0x7e3, 1)`).
 * Verifies exact prologues AND checks Sony's two observer-registry initialization flags
 * (`0x07E4E608 != 0 && 0x07E4E5E8 != 0`) before calling, so minimal QEMU stubs safely defer
 * while real cameras refresh screen orientation live immediately — with ZERO NVRAM writes!
 */
__attribute__((used))
u32 vntsc_notify_live(void) {
    volatile struct vertical_ntsc_data *d = DATA();
    if (!d || H.base < 0x10000ULL) return 0u;

    u8 rdy_a = *(const volatile u8 *)(H.base + APPFW_NOTIFY_READY_A_VA);
    u8 rdy_b = *(const volatile u8 *)(H.base + APPFW_NOTIFY_READY_B_VA);
    if (!rdy_a || !rdy_b ||
        !prologue_ok(H.base, APPFW_NOTIFY_WRAP, G_NOTIFY_WRAP, 2u) ||
        !prologue_ok(H.base, APPFW_NOTIFY_CORE, G_NOTIFY_CORE, 4u)) {
        d->notify_deferred++;
        return 0u;
    }

    notify_sid_t fn_notify = (notify_sid_t)(H.base + APPFW_NOTIFY_WRAP);
    fn_notify(VNTSC_LEAF_SID);
    d->notify_sent++;
    return 1u;
}

/* LEAF +0xA8: avail() — pinned at offset 0x40; returns 0 (enabled) or 1 (inhibited if TC/U-Bit active) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#else
__attribute__((used))
#endif
u32 vntsc_avail(void) {
    volatile struct vertical_ntsc_data *d = DATA();
    u32 tc_act = vn_is_tc_ub_active(read_tc_ub_setting());
    sync_vd_meta_avail(tc_act);
    if (d) {
        d->avail_calls++;
        if (tc_act) d->tc_ub_inhibits++;
        d->last_avail_ret = tc_act;
    }
    return tc_act;
}

/* LEAF +0x70: cond() — always returns 1 (visible in Setup -> Display Option) */
__attribute__((used))
u32 vntsc_cond(void) {
    volatile struct vertical_ntsc_data *d = DATA();
    if (d) {
        d->cond_calls++;
        d->last_cond_ret = 1u;
    }
    return 1u;
}

/* LEAF +0x78: get() — 100% lock-free pure read (0 bl/blr/svc!) */
__attribute__((used))
u32 vntsc_get(void) {
    volatile struct vertical_ntsc_data *d = DATA();
    if (!d) return VNTSC_VAL_OFF;
    d->gets++;
    u32 v = d->active_vd;
    return (v <= VNTSC_VAL_OFF) ? v : VNTSC_VAL_OFF;
}

/* LEAF +0x80: set(val) — volatile RAM update ONLY (0 NVRAM writes!) */
__attribute__((used))
void vntsc_set(u32 val) {
    volatile struct vertical_ntsc_data *d = DATA();
    if (!d || val > VNTSC_VAL_OFF) return;
    if (val == VNTSC_VAL_ON && vn_is_tc_ub_active(read_tc_ub_setting())) {
        d->staged    = VNTSC_VAL_OFF;
        d->active_vd = VNTSC_VAL_OFF;
        write_volatile_vd(VNTSC_VAL_OFF);
        sync_vd_meta_avail(1u);
        return;
    }
    d->staged    = val;
    d->active_vd = val;
    write_volatile_vd(val);
}

/* LEAF +0x88: commit(alias) — volatile RAM + live sid=0x7e3 notify, TC/U-Bit safe fallback, 0 NVRAM! */
__attribute__((used))
u32 vntsc_commit(u32 alias) {
    volatile struct vertical_ntsc_data *d = DATA();
    if (!d) return 0u;
    u32 val = vn_alias_to_val(alias);
    if (val > VNTSC_VAL_OFF) return 0u;

    u32 tc_act = vn_is_tc_ub_active(read_tc_ub_setting());
    if (val == VNTSC_VAL_ON && tc_act) {
        d->tc_ub_blocked++;
        d->staged    = VNTSC_VAL_OFF;
        d->active_vd = VNTSC_VAL_OFF;
        write_volatile_vd(VNTSC_VAL_OFF);
        sync_vd_meta_avail(1u);
        return 0u;
    }

    d->commits++;
    d->last_alias = alias;
    d->staged     = val;
    d->active_vd  = val;
    sync_vd_meta_avail(tc_act);
    write_volatile_vd(val);
    (void)vntsc_notify_live();
    return 1u;
}
