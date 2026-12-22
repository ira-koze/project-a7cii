/*
 * ux_toast_bus.h — Wave 23 Unified "Never Lost" Volatile Toast Ring Bus (`UXMB` v1)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) — 100% RAM-Only, 0 NVRAM, 0 LSE, 0 ADRP
 *
 * Lives inside xpan_stills_c2_v1's free RW data-page tail (H.data + 0x0DA0..0x0EDF, 320 B),
 * advertised in xpan_stills's 64-byte RX header at +0x38 ('UXMB') and +0x3c (0x0DA0u) while
 * keeping H.version == 1u and leaving film_recipes's frozen 0x70..0xef ABI 100% untouched.
 *
 * Any peer L37 module discovers the bus lock-free via xpan_stills donor leaf 0x05A31D60 (+0xa8)
 * with zero dependency on film_rolls (works even under --no-film-rolls / standalone profiles!).
 */
#ifndef WAVE23_UX_TOAST_BUS_H
#define WAVE23_UX_TOAST_BUS_H

typedef __UINT32_TYPE__ ux_u32;
typedef __UINT64_TYPE__ ux_u64;

#define UXMB_MAGIC            0x424D5855u /* 'UXMB' */
#define UXMB_VERSION          1u
#define UXMB_NSLOTS           4u
#define UXMB_TEXT_CAP         48u         /* 47 printable bytes + NUL */
#define UXMB_XPAN_LEAF_VA     0x05A31D60ULL
#define UXMB_XPAN_MAGIC       0x4E415058u /* 'XPAN' */
#define UXMB_DATA_OFF_DEFAULT 0x00000DA0u

/* Priority tiers (lower integer = higher priority) */
#define UX_PRIO_WARN          0u /* 3000 ms: CP reload, Wake-Heal pending, thermal/batt, bad mode */
#define UX_PRIO_ACTION        1u /* 1500 ms: Direct user switch (OG, FF60, Roll, Recipe, MLUT, Rack, PS, HUD) */
#define UX_PRIO_INFO          2u /* 1500 ms: Boot banner, passive confirmations */

/* Standardized ARRI/Leica Accent Palette (ALL modules MUST use these exact IDs!) */
#define UX_ACCENT_GOLD        0u /* #F5A623 — Kodak/Recipes, Armed/Step prompts, Wake-Heal Pending */
#define UX_ACCENT_TEAL        1u /* #10C890 — Fuji/EL Zone, Success/Restored (Wake-Heal OK!) */
#define UX_ACCENT_CYAN        2u /* #38BDF8 — Sensor/Codec/Aspect/Optics/Scopes/Pixel Shift */
#define UX_ACCENT_WARN        3u /* #F43F5E — Errors, Thermal >=63C, Mode Guards, CP Reloaded */
#define UX_ACCENT_SLATE       4u /* #CBD5E1 — Neutral "OFF / Stock Restored" confirmations */

/* Module source IDs (enables clean coalescing via UX_TF_REPLACE_SRC) */
#define UX_SRC_OG             1u
#define UX_SRC_FF60           2u
#define UX_SRC_ROLL           3u
#define UX_SRC_RECIPE         4u
#define UX_SRC_MLUT           5u
#define UX_SRC_RACK           6u
#define UX_SRC_PSHIFT         7u
#define UX_SRC_WAKEHEAL       8u
#define UX_SRC_SCOPE          9u
#define UX_SRC_FGUIDE         10u
#define UX_SRC_XPAN           11u
#define UX_SRC_SFX            12u
#define UX_SRC_DSQ            13u
#define UX_SRC_HUD            14u

#define UX_TF_REPLACE_SRC     (1u << 0) /* coalesce rapid clicks from same source_id */
#define UX_TF_SHOW_PROG       (1u << 1) /* render subtle bottom countdown hairline */

struct ux_toast_slot {
    ux_u32 seq;                 /* +0x00: monotonic sequence (>0 when valid) */
    ux_u32 prio;                /* +0x04: UX_PRIO_* */
    ux_u32 accent;              /* +0x08: UX_ACCENT_* */
    ux_u32 dur_ms;              /* +0x0c: 0 = tier default (P0:3000, P1:1500, P2:1500) */
    ux_u32 source_id;           /* +0x10: UX_SRC_* */
    ux_u32 flags;               /* +0x14: UX_TF_* */
    char   text[UXMB_TEXT_CAP]; /* +0x18..+0x47: NUL-terminated UTF-8/ASCII (<=47 B) */
}; /* 72 bytes */

struct ux_toast_bus {
    volatile ux_u32 magic;       /* +0x00: 'UXMB' (0 on fresh mmap, stamped under lock) */
    volatile ux_u32 version;     /* +0x04: 1u */
    volatile ux_u32 lock;        /* +0x08: ARMv8.0 LL/SC spinlock (0=free, 1=held) */
    volatile ux_u32 write_seq;   /* +0x0c: incremented with RELEASE on publish */
    volatile ux_u32 read_seq;    /* +0x10: consumer cursor maintained by xpan_stills */
    volatile ux_u32 dropped_cnt; /* +0x14: telemetry */
    volatile ux_u32 active_prio; /* +0x18: priority of currently animating toast (0xFF=idle) */
    volatile ux_u32 reserved;    /* +0x1c */
    struct ux_toast_slot slots[UXMB_NSLOTS]; /* +0x20..+0x13f (288 B) */
}; /* 320 bytes (0x140 B) */

_Static_assert(sizeof(struct ux_toast_slot) == 72u,  "ux_toast_slot must be 72 B");
_Static_assert(sizeof(struct ux_toast_bus)  == 320u, "ux_toast_bus must be 320 B");

static inline ux_u32 ux_default_dur_ms(ux_u32 prio) {
    if (prio == UX_PRIO_WARN) return 3000u;
    return 1500u;
}

/* Pure LL/SC publish into a validated ux_toast_bus pointer (target + HOST_TEST identical). */
static inline int ux_post_toast_bus(volatile struct ux_toast_bus *bus,
                                    ux_u32 src, ux_u32 prio, ux_u32 accent,
                                    ux_u32 dur_ms, ux_u32 flags, const char *msg) {
    if (!bus || !msg || msg[0] == '\0') return 0;
    ux_u32 mag = __atomic_load_n(&bus->magic, __ATOMIC_ACQUIRE);
    if (mag != 0u && (mag != UXMB_MAGIC || __atomic_load_n(&bus->version, __ATOMIC_ACQUIRE) != UXMB_VERSION)) {
        return 0;
    }
    for (ux_u32 spin = 0u; spin < 64u; spin++) {
        if (__atomic_exchange_n(&bus->lock, 1u, __ATOMIC_ACQUIRE) == 0u) {
            if (bus->magic == 0u) {
                bus->version     = UXMB_VERSION;
                bus->active_prio = 0xFFu;
                __atomic_store_n(&bus->magic, UXMB_MAGIC, __ATOMIC_RELEASE);
            }
            ux_u32 rseq = __atomic_load_n(&bus->read_seq, __ATOMIC_ACQUIRE);
            ux_u32 seq  = bus->write_seq + 1u;
            if (seq == 0u) seq = 1u;

            /* Prefer coalescing an unconsumed slot from same source_id when requested. */
            ux_u32 idx = 0xFFu;
            if ((flags & UX_TF_REPLACE_SRC) != 0u) {
                for (ux_u32 k = 0u; k < UXMB_NSLOTS; k++) {
                    if (bus->slots[k].seq > rseq && bus->slots[k].source_id == src) {
                        idx = k;
                        break;
                    }
                }
            }
            /* Otherwise prefer an already-consumed slot; else evict lowest-priority / oldest unconsumed slot. */
            if (idx == 0xFFu) {
                for (ux_u32 k = 0u; k < UXMB_NSLOTS; k++) {
                    if (bus->slots[k].seq <= rseq) {
                        idx = k;
                        break;
                    }
                }
            }
            if (idx == 0xFFu) {
                ux_u32 worst_idx  = 0u;
                ux_u32 worst_prio = 0u;
                ux_u32 worst_seq  = 0xFFFFFFFFu;
                for (ux_u32 k = 0u; k < UXMB_NSLOTS; k++) {
                    ux_u32 sp = bus->slots[k].prio;
                    ux_u32 ss = bus->slots[k].seq;
                    if (sp > worst_prio || (sp == worst_prio && ss < worst_seq)) {
                        worst_prio = sp;
                        worst_seq  = ss;
                        worst_idx  = k;
                    }
                }
                if (prio > worst_prio) {
                    /* Ring full of strictly higher-priority warnings -> drop cleanly without clobbering P0! */
                    bus->dropped_cnt++;
                    __atomic_store_n(&bus->lock, 0u, __ATOMIC_RELEASE);
                    return 0;
                }
                bus->dropped_cnt++;
                idx = worst_idx;
            }

            volatile struct ux_toast_slot *s = &bus->slots[idx];
            s->prio      = (prio <= UX_PRIO_INFO) ? prio : UX_PRIO_ACTION;
            s->accent    = (accent <= UX_ACCENT_SLATE) ? accent : UX_ACCENT_CYAN;
            s->dur_ms    = (dur_ms == 0u) ? ux_default_dur_ms(s->prio) : dur_ms;
            s->source_id = src;
            s->flags     = flags;
            ux_u32 i = 0u;
            while (i < UXMB_TEXT_CAP - 1u && msg[i] != '\0') {
                s->text[i] = msg[i];
                i++;
            }
            s->text[i] = '\0';
            s->seq = seq;
            __atomic_store_n(&bus->write_seq, seq, __ATOMIC_RELEASE);
            __atomic_store_n(&bus->lock, 0u, __ATOMIC_RELEASE);
            return 1;
        }
    }
    return 0;
}

#ifndef HOST_TEST
/* Lock-free peer discovery via xpan_stills leaf 0x05A31D60 (+0xa8) on same mapped 4KB RX page. */
static inline volatile struct ux_toast_bus *ux_discover_bus(ux_u64 appfw_base) {
    if (appfw_base < 0x10000ULL) return 0;
    ux_u64 fn_va = *(const volatile ux_u64 *)(appfw_base + UXMB_XPAN_LEAF_VA + 0xa8ULL);
    if (fn_va < 0x10000ULL) return 0;
    if (fn_va >= appfw_base && fn_va < appfw_base + 0x08000000ULL) return 0; /* stock appFw.so */
    ux_u64 blk = fn_va & ~0xfffULL;
    const volatile ux_u32 *h32 = (const volatile ux_u32 *)blk;
    const volatile ux_u64 *h64 = (const volatile ux_u64 *)blk;
    if (h32[0] != UXMB_XPAN_MAGIC || h32[1] != 1u || h64[1] != appfw_base) return 0;
    if (blk + (ux_u64)h32[6] != fn_va) return 0; /* e_avail @ +0x18 */
    if (h32[14] != UXMB_MAGIC) return 0;         /* uxmb_magic @ +0x38 */
    ux_u32 off = h32[15];                        /* uxmb_data_off @ +0x3c */
    ux_u64 dp  = h64[2];                         /* data page @ +0x10 */
    if (dp < 0x10000ULL || (dp & 0xfffULL) != 0ULL) return 0;
    if (off < 0x200u || off + (ux_u32)sizeof(struct ux_toast_bus) > 4096u) return 0;
    volatile struct ux_toast_bus *bus = (volatile struct ux_toast_bus *)(dp + (ux_u64)off);
    ux_u32 mag = __atomic_load_n(&bus->magic, __ATOMIC_ACQUIRE);
    if (mag != 0u && (mag != UXMB_MAGIC || __atomic_load_n(&bus->version, __ATOMIC_ACQUIRE) != UXMB_VERSION)) {
        return 0;
    }
    return bus;
}
#else
#ifdef UXMB_HOST_HOOK
extern volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base);
static inline volatile struct ux_toast_bus *ux_discover_bus(ux_u64 appfw_base) {
    return ux_host_get_bus(appfw_base);
}
#else
static inline volatile struct ux_toast_bus *ux_discover_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return 0;
}
#endif
#endif

static inline int ux_post_toast(ux_u64 appfw_base, ux_u32 src, ux_u32 prio,
                                ux_u32 accent, ux_u32 dur_ms, ux_u32 flags, const char *msg) {
    return ux_post_toast_bus(ux_discover_bus(appfw_base), src, prio, accent, dur_ms, flags, msg);
}

#endif /* WAVE23_UX_TOAST_BUS_H */
