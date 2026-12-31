/*
 * natv_card_bus.h — Wave 41 Unified Native Interactive Card, QR Matrix, Viewfinder
 *                   Reticle/Meter/Ruler, Corner Pill Ring & Key-Input Bus (`NATV` v1)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) — 100% RAM-Only, 0 NVRAM, 0 NAND,
 *         0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD, 0 libc, macOS Mach-O & Linux GCC clean.
 *
 * Lives inside `menu_icons_ux_c2_v1`'s 4 KB RW volatile data page at offset +0x0800..+0x0AFF
 * (`768 B` = `0x300 B`, leaving `0x0B00..0x0FFF` free). Peer L37 modules discover the bus
 * lock-free via `menu_icons_ux_c2_v1` donor leaf `0x05A98018` (`+0xA8`, magic `'UXER'`, v1).
 */
#ifndef WAVE41_NATV_CARD_BUS_H
#define WAVE41_NATV_CARD_BUS_H

typedef __UINT8_TYPE__  natv_u8;
typedef __UINT16_TYPE__ natv_u16;
typedef __UINT32_TYPE__ natv_u32;
typedef __UINT64_TYPE__ natv_u64;

#define NATV_MAGIC              0x5654414Eu /* 'NATV' */
#define NATV_VERSION            1u
#define NATV_UXER_LEAF_VA       0x05A98018ULL
#define NATV_UXER_MAGIC         0x52455855u /* 'UXER' */
#define NATV_BUS_DATA_OFF       0x0800u     /* H.data + 0x0800..+0x0AFF (768 B) */

#define NATV_MAX_PILLS          4u
#define NATV_TITLE_CAP          32u
#define NATV_LINE_CAP           44u
#define NATV_HINTS_CAP          48u
#define NATV_PILL_TEXT_CAP      20u
#define NATV_QR_MAX_DIM         33u         /* Up to QR Version 4 (33x33 = 1089 bits <= 144 B) */
#define NATV_QR_BITS_CAP        144u

/* Active card presentation kinds */
#define NATV_KIND_NONE          0u
#define NATV_KIND_CARD_CENTER   1u /* Modal card (Wi-Fi / SRT / Interactive Digital Slate / Status) */
#define NATV_KIND_CARD_QR       2u /* Full crew/pairing card with crisp scannable V1..V4 QR matrix */
#define NATV_KIND_RETICLE_METER 3u /* Center optical reticle + live sensitivity/threshold bar */
#define NATV_KIND_STRIP_BOTTOM  4u /* Bottom interactive strip (Audio L/R, Film Scrubber, Focus Ruler) */

/* Standardized Accent Palette (matches ux_toast_bus.h) */
#define NATV_ACCENT_GOLD        0u /* #F5A623 — Armed / Action / Clapper */
#define NATV_ACCENT_TEAL        1u /* #10C890 — Ready / Active / Connected */
#define NATV_ACCENT_CYAN        2u /* #38BDF8 — Optics / Telemetry / Scopes / QR */
#define NATV_ACCENT_WARN        3u /* #F43F5E — Alerts / Thermal / Clip */
#define NATV_ACCENT_SLATE       4u /* #CBD5E1 — Neutral / Passive */

/* Card behavior & hardware key capture flags */
#define NATV_F_AUTO_HIDE_REC    (1u << 0) /* Hide automatically while REC == 1 */
#define NATV_F_DISMISS_MENU     (1u << 1) /* Pressing MENU closes card cleanly */
#define NATV_F_CAPTURE_CENTER   (1u << 2) /* Route CENTER/ENTER press to owner via action mailbox */
#define NATV_F_CAPTURE_LR       (1u << 3) /* Route LEFT / RIGHT press to owner via action mailbox */
#define NATV_F_CAPTURE_UD       (1u << 4) /* Route UP / DOWN press to owner via action mailbox */
#define NATV_F_CAPTURE_TRASH    (1u << 5) /* Route TRASH / C2 press to owner */
#define NATV_F_HOLD_IN_CLEAN    (1u << 6) /* Explicit modal stays visible even in HUD=Off / Clean */
#define NATV_F_DUAL_METERS      (1u << 7) /* Render meter_l & meter_r as stereo L/R bars + aux peak */
#define NATV_F_RULER_MODE       (1u << 8) /* Render meter_l (A), meter_r (cur), meter_aux (B) ruler */

/* Passive corner pill flags */
#define NATV_PF_SHOW_REC        (1u << 0) /* Keep visible during Movie REC */
#define NATV_PF_SHOW_PROG       (1u << 1) /* Draw micro progress bar from prog_cur/prog_max */
#define NATV_PF_LEFT_STACK      (1u << 2) /* Prefer top-left stack (default top-right below status) */

/* Hardware key action codes written by menu_icons_ux into action_key */
#define NATV_KEY_NONE           0u
#define NATV_KEY_CENTER         1u
#define NATV_KEY_LEFT           2u
#define NATV_KEY_RIGHT          3u
#define NATV_KEY_UP             4u
#define NATV_KEY_DOWN           5u
#define NATV_KEY_MENU           6u
#define NATV_KEY_S1             7u
#define NATV_KEY_TRASH          8u

/* Extended Frontier / Flagship Source IDs (non-overlapping with ux_toast_bus.h 1..41) */
#define NATV_SRC_WIFI_GALLERY   42u
#define NATV_SRC_SRT_STREAM     43u
#define NATV_SRC_QR_LABS        44u
#define NATV_SRC_FIELD_TRIG     45u
#define NATV_SRC_USB_MIC        46u
#define NATV_SRC_BT_EARBUD      47u
#define NATV_SRC_BT_A2DP        48u
#define NATV_SRC_MELANIN        49u
#define NATV_SRC_LIVE_PHOTO     50u
#define NATV_SRC_FACE_AF        51u
#define NATV_SRC_VINTAGE_LENS   52u
#define NATV_SRC_ANAM_IBIS      53u
#define NATV_SRC_FOCUS_HOLD     54u
#define NATV_SRC_DIAL_SFX       55u
#define NATV_SRC_REC_MAG        56u
#define NATV_SRC_TC_JAM         57u
#define NATV_SRC_FREED_VP       58u
#define NATV_SRC_MIDI_FIZ       59u
#define NATV_SRC_INSTAX_PRINT   60u
#define NATV_SRC_CACHE_REC      62u
#define NATV_SRC_SPLIT_LUT      63u
#define NATV_SRC_STEP_CROP      64u
#define NATV_SRC_SLATE          16u /* UX_SRC_SLATE */
#define NATV_SRC_RECIPE         4u  /* UX_SRC_RECIPE */
#define NATV_SRC_RACK           6u  /* UX_SRC_RACK */
#define NATV_SRC_PSHIFT         7u  /* UX_SRC_PSHIFT */
#define NATV_SRC_SCOPE          9u  /* UX_SRC_SCOPE */
#define NATV_SRC_ASTRO          21u /* UX_SRC_ASTRO */
#define NATV_SRC_RAWNR          25u /* UX_SRC_RAWNR */
#define NATV_SRC_GHOST          26u /* UX_SRC_GHOST */
#define NATV_SRC_AUDIO          27u /* UX_SRC_AUDIO */

struct natv_card {
    natv_u32 seq;                         /* +0x000: 0=inactive, >0=active */
    natv_u32 src_id;                      /* +0x004: NATV_SRC_* / UX_SRC_* */
    natv_u32 kind;                        /* +0x008: NATV_KIND_* */
    natv_u32 accent;                      /* +0x00C: NATV_ACCENT_* */
    natv_u32 flags;                       /* +0x010: NATV_F_* */
    natv_u32 ttl_ms;                      /* +0x014: 0=persistent, >0=auto-close ms */
    natv_u32 stamp_ms;                    /* +0x018: consumer-managed start ms (0 on publish) */
    natv_u32 meter_l;                     /* +0x01C: 0..100 primary / Left meter / A marker */
    natv_u32 meter_r;                     /* +0x020: 0..100 secondary / Right meter / cur pos */
    natv_u32 meter_aux;                   /* +0x024: 0..100 safety / threshold / IRE / B marker */
    natv_u32 prog_cur;                    /* +0x028: current step / page / clients */
    natv_u32 prog_max;                    /* +0x02C: total steps / pages */
    natv_u32 qr_dim;                      /* +0x030: 0=no QR, else 21..33 (V1..V4) */
    natv_u32 reserved0;                   /* +0x034 */
    char     title[NATV_TITLE_CAP];       /* +0x038..+0x057 */
    char     line1[NATV_LINE_CAP];        /* +0x058..+0x083 */
    char     line2[NATV_LINE_CAP];        /* +0x084..+0x0AF */
    char     line3[NATV_LINE_CAP];        /* +0x0B0..+0x0DB */
    char     hints[NATV_HINTS_CAP];       /* +0x0DC..+0x10B */
    natv_u8  qr_bits[NATV_QR_BITS_CAP];   /* +0x10C..+0x19B: row-major 1-bit QR modules */
    natv_u8  pad[100];                    /* +0x19C..+0x1FF */
}; /* 512 bytes (0x200 B) */

struct natv_pill {
    natv_u32 seq;                         /* +0x00: 0=empty, >0=active */
    natv_u32 src_id;                      /* +0x04: NATV_SRC_* */
    natv_u32 accent;                      /* +0x08: NATV_ACCENT_* */
    natv_u32 flags;                       /* +0x0C: NATV_PF_* */
    natv_u32 ttl_ms;                      /* +0x10: 0=persistent until cleared */
    natv_u32 prog_cur;                    /* +0x14: optional progress numerator */
    natv_u32 prog_max;                    /* +0x18: optional progress denominator */
    char     text[NATV_PILL_TEXT_CAP];    /* +0x1C..+0x2F: <=19 ASCII chars + NUL */
}; /* 48 bytes (0x30 B) */

struct natv_bus {
    /* 0x000..0x03F: Bus Header & Action Mailbox (64 B) */
    volatile natv_u32 magic;              /* +0x00: 'NATV' (0 on fresh mmap, stamped under lock) */
    volatile natv_u32 version;            /* +0x04: 1u */
    volatile natv_u32 lock;               /* +0x08: ARMv8.0 LL/SC spinlock (0=free, 1=held) */
    volatile natv_u32 card_seq;           /* +0x0C: incremented on card publish / clear */
    volatile natv_u32 pill_seq;           /* +0x10: incremented on pill publish / clear */
    volatile natv_u32 action_seq;         /* +0x14: incremented when menu_icons_ux routes a key */
    volatile natv_u32 action_src;         /* +0x18: owner src_id of active card receiving key */
    volatile natv_u32 action_key;         /* +0x1C: NATV_KEY_* */
    volatile natv_u32 render_draws;       /* +0x20: telemetry */
    volatile natv_u32 keys_routed;        /* +0x24: telemetry */
    volatile natv_u32 active_kind;        /* +0x28: telemetry */
    volatile natv_u32 active_pills;       /* +0x2C: telemetry */
    volatile natv_u32 reserved[4];        /* +0x30..+0x3F */

    /* 0x040..0x23F: Primary Interactive Card Slot (512 B) */
    struct natv_card  card;

    /* 0x240..0x2FF: Passive Corner Status Pill Ring (4 x 48 B = 192 B) */
    struct natv_pill  pills[NATV_MAX_PILLS];
}; /* 768 bytes (0x300 B) */

_Static_assert(sizeof(struct natv_card) == 512u, "natv_card must be 512 B");
_Static_assert(sizeof(struct natv_pill) == 48u,  "natv_pill must be 48 B");
_Static_assert(sizeof(struct natv_bus)  == 768u, "natv_bus must be 768 B");
_Static_assert(NATV_BUS_DATA_OFF + sizeof(struct natv_bus) <= 4096u, "natv_bus must fit in UXER 4 KB page");

static inline void natv_copy_str(char *dst, natv_u32 cap, const char *src) {
    if (!dst || cap == 0u) return;
    natv_u32 i = 0u;
    if (src) {
        while (i + 1u < cap && src[i] != '\0') {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static inline void natv_copy_str_v(volatile char *dst, natv_u32 cap, const char *src) {
    if (!dst || cap == 0u) return;
    natv_u32 i = 0u;
    if (src) {
        while (i + 1u < cap && src[i] != '\0') {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static inline void natv_zero_card(struct natv_card *c) {
    if (!c) return;
    natv_u8 *p = (natv_u8 *)c;
    for (natv_u32 i = 0u; i < (natv_u32)sizeof(*c); i++) p[i] = 0u;
}

static inline void natv_qr_set_bit(natv_u8 bits[NATV_QR_BITS_CAP], natv_u32 dim, natv_u32 x, natv_u32 y, int dark) {
    if (!bits || dim == 0u || dim > NATV_QR_MAX_DIM || x >= dim || y >= dim) return;
    natv_u32 idx = y * dim + x;
    natv_u32 bi = idx >> 3u;
    natv_u8  bm = (natv_u8)(1u << (idx & 7u));
    if (bi >= NATV_QR_BITS_CAP) return;
    if (dark) bits[bi] = (natv_u8)(bits[bi] | bm);
    else      bits[bi] = (natv_u8)(bits[bi] & (natv_u8)(~bm));
}

static inline int natv_qr_get_bit(const natv_u8 bits[NATV_QR_BITS_CAP], natv_u32 dim, natv_u32 x, natv_u32 y) {
    if (!bits || dim == 0u || dim > NATV_QR_MAX_DIM || x >= dim || y >= dim) return 0;
    natv_u32 idx = y * dim + x;
    natv_u32 bi = idx >> 3u;
    if (bi >= NATV_QR_BITS_CAP) return 0;
    return (int)((bits[bi] >> (idx & 7u)) & 1u);
}

/* Acquire spinlock & lazy-initialize magic/version on fresh zeroed mmap page. */
static inline int natv_bus_lock(volatile struct natv_bus *bus) {
    if (!bus) return 0;
    natv_u32 mag = __atomic_load_n(&bus->magic, __ATOMIC_ACQUIRE);
    if (mag != 0u && (mag != NATV_MAGIC || __atomic_load_n(&bus->version, __ATOMIC_ACQUIRE) != NATV_VERSION)) {
        return 0;
    }
    for (natv_u32 spin = 0u; spin < 64u; spin++) {
        if (__atomic_exchange_n(&bus->lock, 1u, __ATOMIC_ACQUIRE) == 0u) {
            if (bus->magic == 0u) {
                bus->version = NATV_VERSION;
                __atomic_store_n(&bus->magic, NATV_MAGIC, __ATOMIC_RELEASE);
            }
            return 1;
        }
    }
    return 0;
}

static inline void natv_bus_unlock(volatile struct natv_bus *bus) {
    __atomic_store_n(&bus->lock, 0u, __ATOMIC_RELEASE);
}

/* Lock-free discovery of menu_icons_ux_c2_v1's NATV bus via donor leaf 0x05A98018 (+0xA8). */
static inline volatile struct natv_bus *natv_discover_bus(natv_u64 appfw_base) {
#ifdef NATV_HOST_BUS_PTR
    (void)appfw_base;
    return (volatile struct natv_bus *)(NATV_HOST_BUS_PTR);
#else
    if (appfw_base < 0x10000ULL) return (volatile struct natv_bus *)0;
    natv_u64 fn_va = *(const volatile natv_u64 *)(appfw_base + NATV_UXER_LEAF_VA + 0xA8ULL);
    if (fn_va < 0x10000ULL) return (volatile struct natv_bus *)0;
    if (fn_va >= appfw_base && fn_va < appfw_base + 0x08000000ULL) return (volatile struct natv_bus *)0;
    natv_u64 blk = fn_va & ~0xFFFULL;
    const volatile natv_u32 *h32 = (const volatile natv_u32 *)blk;
    const volatile natv_u64 *h64 = (const volatile natv_u64 *)blk;
    if (h32[0] != NATV_UXER_MAGIC || h32[1] != 1u || h64[1] != appfw_base) {
        return (volatile struct natv_bus *)0;
    }
    natv_u32 e_avail = h32[6]; /* uxer_hdr.e_avail @ +0x18 */
    if (blk + (natv_u64)e_avail != fn_va) return (volatile struct natv_bus *)0;
    natv_u64 dp = h64[2];      /* uxer_hdr.data @ +0x10 */
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return (volatile struct natv_bus *)0;
    return (volatile struct natv_bus *)(dp + (natv_u64)NATV_BUS_DATA_OFF);
#endif
}

/* Publish (or update) the active interactive NATV card. Returns new card_seq, or 0 on error. */
static inline natv_u32 natv_publish_card(volatile struct natv_bus *bus, const struct natv_card *in) {
    if (!in || in->kind == NATV_KIND_NONE || !natv_bus_lock(bus)) return 0u;
    natv_u32 seq = bus->card_seq + 1u;
    if (seq == 0u) seq = 1u;

    volatile struct natv_card *dst = &bus->card;
    dst->src_id    = in->src_id;
    dst->kind      = in->kind;
    dst->accent    = (in->accent <= NATV_ACCENT_SLATE) ? in->accent : NATV_ACCENT_CYAN;
    dst->flags     = in->flags;
    dst->ttl_ms    = in->ttl_ms;
    dst->stamp_ms  = 0u;
    dst->meter_l   = (in->meter_l <= 100u) ? in->meter_l : 100u;
    dst->meter_r   = (in->meter_r <= 100u) ? in->meter_r : 100u;
    dst->meter_aux = (in->meter_aux <= 100u) ? in->meter_aux : 100u;
    dst->prog_cur  = in->prog_cur;
    dst->prog_max  = in->prog_max;
    dst->qr_dim    = (in->qr_dim <= NATV_QR_MAX_DIM) ? in->qr_dim : 0u;
    dst->reserved0 = in->reserved0;
    natv_copy_str_v(dst->title, NATV_TITLE_CAP, in->title);
    natv_copy_str_v(dst->line1, NATV_LINE_CAP,  in->line1);
    natv_copy_str_v(dst->line2, NATV_LINE_CAP,  in->line2);
    natv_copy_str_v(dst->line3, NATV_LINE_CAP,  in->line3);
    natv_copy_str_v(dst->hints, NATV_HINTS_CAP, in->hints);
    for (natv_u32 i = 0u; i < NATV_QR_BITS_CAP; i++) {
        dst->qr_bits[i] = in->qr_bits[i];
    }
    dst->seq = seq;
    __atomic_store_n(&bus->card_seq, seq, __ATOMIC_RELEASE);
    natv_bus_unlock(bus);
    return seq;
}

/* Clear active interactive card if owned by src_id (or unconditionally if src_id == 0). */
static inline int natv_clear_card(volatile struct natv_bus *bus, natv_u32 src_id) {
    if (!natv_bus_lock(bus)) return 0;
    int cleared = 0;
    if (bus->card.seq != 0u && (src_id == 0u || bus->card.src_id == src_id)) {
        bus->card.seq  = 0u;
        bus->card.kind = NATV_KIND_NONE;
        natv_u32 seq = bus->card_seq + 1u;
        if (seq == 0u) seq = 1u;
        __atomic_store_n(&bus->card_seq, seq, __ATOMIC_RELEASE);
        cleared = 1;
    }
    natv_bus_unlock(bus);
    return cleared;
}

/* Publish or update a passive corner status pill (coalesces cleanly by src_id). */
static inline natv_u32 natv_publish_pill(volatile struct natv_bus *bus,
                                         natv_u32 src_id, natv_u32 accent, natv_u32 flags,
                                         natv_u32 prog_cur, natv_u32 prog_max, const char *text) {
    if (!text || text[0] == '\0' || src_id == 0u || !natv_bus_lock(bus)) return 0u;
    natv_u32 idx = 0xFFu;
    for (natv_u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (bus->pills[i].seq != 0u && bus->pills[i].src_id == src_id) { idx = i; break; }
    }
    if (idx == 0xFFu) {
        for (natv_u32 i = 0u; i < NATV_MAX_PILLS; i++) {
            if (bus->pills[i].seq == 0u) { idx = i; break; }
        }
    }
    if (idx == 0xFFu) {
        natv_u32 oldest = 0xFFFFFFFFu;
        idx = 0u;
        for (natv_u32 i = 0u; i < NATV_MAX_PILLS; i++) {
            if (bus->pills[i].seq < oldest) { oldest = bus->pills[i].seq; idx = i; }
        }
    }
    natv_u32 seq = bus->pill_seq + 1u;
    if (seq == 0u) seq = 1u;
    volatile struct natv_pill *p = &bus->pills[idx];
    p->src_id   = src_id;
    p->accent   = (accent <= NATV_ACCENT_SLATE) ? accent : NATV_ACCENT_CYAN;
    p->flags    = flags;
    p->ttl_ms   = 0u;
    p->prog_cur = prog_cur;
    p->prog_max = prog_max;
    natv_copy_str_v(p->text, NATV_PILL_TEXT_CAP, text);
    p->seq = seq;
    __atomic_store_n(&bus->pill_seq, seq, __ATOMIC_RELEASE);
    natv_bus_unlock(bus);
    return seq;
}

/* Remove any passive corner pill owned by src_id. */
static inline int natv_clear_pill(volatile struct natv_bus *bus, natv_u32 src_id) {
    if (src_id == 0u || !natv_bus_lock(bus)) return 0;
    int cleared = 0;
    for (natv_u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (bus->pills[i].seq != 0u && bus->pills[i].src_id == src_id) {
            bus->pills[i].seq = 0u;
            bus->pills[i].src_id = 0u;
            cleared = 1;
        }
    }
    if (cleared) {
        natv_u32 seq = bus->pill_seq + 1u;
        if (seq == 0u) seq = 1u;
        __atomic_store_n(&bus->pill_seq, seq, __ATOMIC_RELEASE);
    }
    natv_bus_unlock(bus);
    return cleared;
}

/* Called by menu_icons_ux key router to dispatch a hardware button event to the active card owner. */
static inline natv_u32 natv_push_action(volatile struct natv_bus *bus, natv_u32 src_id, natv_u32 key) {
    if (src_id == 0u || key == NATV_KEY_NONE || !natv_bus_lock(bus)) return 0u;
    natv_u32 seq = bus->action_seq + 1u;
    if (seq == 0u) seq = 1u;
    bus->action_src = src_id;
    bus->action_key = key;
    bus->keys_routed++;
    __atomic_store_n(&bus->action_seq, seq, __ATOMIC_RELEASE);
    natv_bus_unlock(bus);
    return seq;
}

/* Lock-free poll called by a peer module to consume hardware key events routed to its active card. */
static inline natv_u32 natv_poll_action(volatile struct natv_bus *bus, natv_u32 my_src_id, natv_u32 *io_last_seq) {
    if (!bus || !io_last_seq || my_src_id == 0u) return NATV_KEY_NONE;
    if (__atomic_load_n(&bus->magic, __ATOMIC_ACQUIRE) != NATV_MAGIC) return NATV_KEY_NONE;
    natv_u32 seq = __atomic_load_n(&bus->action_seq, __ATOMIC_ACQUIRE);
    if (seq == 0u || seq == *io_last_seq) return NATV_KEY_NONE;
    natv_u32 src = __atomic_load_n(&bus->action_src, __ATOMIC_ACQUIRE);
    natv_u32 key = __atomic_load_n(&bus->action_key, __ATOMIC_ACQUIRE);
    *io_last_seq = seq;
    return (src == my_src_id) ? key : NATV_KEY_NONE;
}

#endif /* WAVE41_NATV_CARD_BUS_H */