/*
 * scope_dmm_yield.h — Wave 26 Zero-Contention Lock-Free DMM Unit 0x192 Yield Handshake
 *                     between `scope_osd_c2_v1` v4.1 (persistent 61,440 B DMM) and peer
 *                     CP-DMA modules (`film_rolls`, `dsqmenu`, `cinema_textures`, `film_fx_live`).
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Clean-room, 100% volatile RAM-only, 0 NVRAM, 0 ADRP, 0 ARMv8.1 LSE (pure ARMv8.0 LL/SC).
 *
 * Memory placement inside `scope_osd_c2_v1`'s 1.5 MB anonymous RW `state_mem` (0x180000 B):
 *   0x000000..~0x17A000 : struct scope_state (dw[0..63] + buffers, untouched!)
 *   0x17F000..0x17F03F  : struct w24_ettr_peer (64 B, untouched!)
 *   0x17F040..0x17F07F  : 64 B cacheline guard (zero false sharing with w24_ettr_peer)
 *   0x17F080..0x17F0BF  : struct scope_dmm_yield_ctrl (64 B, 1 cacheline)
 *
 * Peer discovery via `scope_osd_c2_v1`'s donor leaf (PEER_SCOPE_LEAF_VA = 0x5A196D0):
 *   - `scope_osd` pins `scope_avail` at page-0 offset +0x50 (right after 80-byte `scope_hdr`).
 *   - `fn_va = *(u64*)(appfw_base + 0x5A196D0 + 0xA8)`; reject if inside appFw.so stock range.
 *   - `blk   = fn_va & ~0xFFFULL` recovers page-0 `scope_hdr` base (works for +0x50 or +0x40).
 *   - Verify `magic == 'SCOP'`, `version in {1, 2}`, `appfw_base` match, `blk + e_avail == fn_va`,
 *     then read `dp = scope_hdr.data (+0x10)` and verify `DMYL` magic + version 1 at `dp + 0x17F080`.
 *
 * Dekker StoreLoad ordering guarantees zero missed yields:
 *   - Peer:  `yield_req++` (SEQ_CST) -> poll `dmm_held == 0` (SEQ_CST), up to 20 x 2 ms (40 ms).
 *   - Scope: `dmm_held = 1` (SEQ_CST) -> re-check `yield_req != 0` (SEQ_CST) -> release if set.
 *   - Scope frees DMM (`dmm_free`) strictly BEFORE storing `dmm_held = 0` (RELEASE).
 */
#ifndef WAVE26_SCOPE_DMM_YIELD_H
#define WAVE26_SCOPE_DMM_YIELD_H

typedef __UINT32_TYPE__ sdy_u32;
typedef __UINT64_TYPE__ sdy_u64;

#ifndef PEER_SCOPE_LEAF_VA
#define PEER_SCOPE_LEAF_VA          0x05A196D0ULL
#endif
#ifndef PEER_SCOPE_MAGIC
#define PEER_SCOPE_MAGIC            0x504F4353u  /* 'SCOP' */
#endif

#define SCOPE_DMM_YIELD_MAGIC       0x444D594Cu  /* 'DMYL' */
#define SCOPE_DMM_YIELD_VERSION     1u
#define SCOPE_DMM_YIELD_OFF         0x0017F080ULL
#define SCOPE_DMM_YIELD_WAIT_STEPS  20u          /* 20 x 2 ms = 40 ms max wait */
#define SCOPE_DMM_YIELD_STEP_NS     2000000L     /* 2 ms */

struct scope_dmm_yield_ctrl {
    volatile sdy_u32 magic;           /* +0x00: SCOPE_DMM_YIELD_MAGIC ('DMYL') */
    volatile sdy_u32 version;         /* +0x04: SCOPE_DMM_YIELD_VERSION (1u) */
    volatile sdy_u32 yield_req;       /* +0x08: atomic peer refcount (>0 => yield DMM 0x192) */
    volatile sdy_u32 dmm_held;        /* +0x0c: 1 while scope_osd holds DMM, 0 when freed */
    volatile sdy_u32 yield_releases;  /* +0x10: count of yield-triggered DMM releases */
    volatile sdy_u32 persistent_hits; /* +0x14: count of frames reusing held persistent DMM */
    volatile sdy_u32 reserved[10];    /* +0x18..+0x3f: reserved zero padding */
};

_Static_assert(sizeof(struct scope_dmm_yield_ctrl) == 0x40u, "scope_dmm_yield_ctrl must be 64 bytes");
_Static_assert(__builtin_offsetof(struct scope_dmm_yield_ctrl, magic)           == 0x00u, "magic off");
_Static_assert(__builtin_offsetof(struct scope_dmm_yield_ctrl, version)         == 0x04u, "version off");
_Static_assert(__builtin_offsetof(struct scope_dmm_yield_ctrl, yield_req)       == 0x08u, "yield_req off");
_Static_assert(__builtin_offsetof(struct scope_dmm_yield_ctrl, dmm_held)        == 0x0cu, "dmm_held off");
_Static_assert(__builtin_offsetof(struct scope_dmm_yield_ctrl, yield_releases)  == 0x10u, "yield_releases off");
_Static_assert(__builtin_offsetof(struct scope_dmm_yield_ctrl, persistent_hits) == 0x14u, "persistent_hits off");
_Static_assert(SCOPE_DMM_YIELD_OFF + sizeof(struct scope_dmm_yield_ctrl) <= 0x180000ULL,
               "scope_dmm_yield_ctrl must fit inside scope_osd 1.5 MB state_mem");

#ifndef HOST_TEST
static inline volatile struct scope_dmm_yield_ctrl *scope_dmm_yield_discover(sdy_u64 appfw_base) {
    if (appfw_base < 0x10000ULL) return 0;
    sdy_u64 fn_va = *(const volatile sdy_u64 *)(appfw_base + PEER_SCOPE_LEAF_VA + 0xA8ULL);
    if (fn_va < 0x10000ULL) return 0;
    if (fn_va >= appfw_base && fn_va < appfw_base + 0x08000000ULL) return 0;
    sdy_u64 blk = fn_va & ~0xFFFULL;
    const volatile sdy_u32 *h32 = (const volatile sdy_u32 *)blk;
    const volatile sdy_u64 *h64 = (const volatile sdy_u64 *)blk;
    if (h32[0] != PEER_SCOPE_MAGIC) return 0;
    if (h32[1] != 1u && h32[1] != 2u) return 0;
    if (h64[1] != appfw_base) return 0;
    sdy_u32 e_avail = h32[10]; /* scope_hdr.e_avail @ +0x28 */
    if (blk + (sdy_u64)e_avail != fn_va) return 0;
    sdy_u64 dp = h64[2];       /* scope_hdr.data @ +0x10 */
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0;
    volatile struct scope_dmm_yield_ctrl *yc =
        (volatile struct scope_dmm_yield_ctrl *)(dp + SCOPE_DMM_YIELD_OFF);
    if (__atomic_load_n(&yc->magic, __ATOMIC_ACQUIRE) != SCOPE_DMM_YIELD_MAGIC ||
        __atomic_load_n(&yc->version, __ATOMIC_ACQUIRE) != SCOPE_DMM_YIELD_VERSION) {
        return 0;
    }
    return yc;
}

static inline void sdy_sleep_2ms(void) {
    struct { long sec; long nsec; } ts;
    ts.sec  = 0L;
    ts.nsec = SCOPE_DMM_YIELD_STEP_NS;
    register long x8 __asm__("x8") = 101L; /* SYS_nanosleep */
    register long x0 __asm__("x0") = (long)&ts;
    register long x1 __asm__("x1") = 0L;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory", "cc");
}
#else
#ifdef SCOPE_DMM_YIELD_HOST_HOOK
extern volatile struct scope_dmm_yield_ctrl *sdy_host_discover(sdy_u64 appfw_base);
extern void sdy_host_sleep_2ms(void);
static inline volatile struct scope_dmm_yield_ctrl *scope_dmm_yield_discover(sdy_u64 appfw_base) {
    volatile struct scope_dmm_yield_ctrl *yc = sdy_host_discover(appfw_base);
    if (!yc) return 0;
    if (__atomic_load_n(&yc->magic, __ATOMIC_ACQUIRE) != SCOPE_DMM_YIELD_MAGIC ||
        __atomic_load_n(&yc->version, __ATOMIC_ACQUIRE) != SCOPE_DMM_YIELD_VERSION) {
        return 0;
    }
    return yc;
}
static inline void sdy_sleep_2ms(void) { sdy_host_sleep_2ms(); }
#else
static inline volatile struct scope_dmm_yield_ctrl *scope_dmm_yield_discover(sdy_u64 appfw_base) {
    (void)appfw_base;
    return 0;
}
static inline void sdy_sleep_2ms(void) {}
#endif
#endif

/* Request `scope_osd` to yield DMM Unit 0x192 immediately and wait up to 40 ms (20 x 2 ms)
 * for `dmm_held == 0`. Returns 1 if a live `DMYL` peer was acquired (caller must pair with
 * `scope_dmm_yield_release`), or 0 if `scope_osd` is not loaded (no-op, 0 ms wait). */
static inline int scope_dmm_yield_acquire(sdy_u64 appfw_base) {
    volatile struct scope_dmm_yield_ctrl *yc = scope_dmm_yield_discover(appfw_base);
    if (!yc) return 0;
    (void)__atomic_add_fetch(&yc->yield_req, 1u, __ATOMIC_SEQ_CST);
    for (sdy_u32 step = 0u; step < SCOPE_DMM_YIELD_WAIT_STEPS; step++) {
        if (__atomic_load_n(&yc->dmm_held, __ATOMIC_SEQ_CST) == 0u) break;
        sdy_sleep_2ms();
    }
    return 1;
}

/* Release a prior yield request via underflow-safe ARMv8.0 LL/SC CAS decrement. */
static inline void scope_dmm_yield_release(sdy_u64 appfw_base) {
    volatile struct scope_dmm_yield_ctrl *yc = scope_dmm_yield_discover(appfw_base);
    if (!yc) return;
    sdy_u32 cur = __atomic_load_n(&yc->yield_req, __ATOMIC_ACQUIRE);
    while (cur > 0u) {
        if (__atomic_compare_exchange_n(&yc->yield_req, &cur, cur - 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            break;
        }
    }
}

#endif /* WAVE26_SCOPE_DMM_YIELD_H */
