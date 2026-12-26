/*
 * avcam_bt_audio_cave.c — Freestanding AArch64 Executable Cave for `avcam_bt_audio_c2_v1`
 *                         Lives inside Ver. 2.01 av-cam.bin .text page 0x089000 (0x089020..0x0898FF,
 *                         inside dead 3,128 B CdSeqCtrlEnc debug printer 0x089018..0x089C50).
 *
 * Strictly freestanding, 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD, 0 libc, 0 .data/.bss/.got:
 *   - 0x089020 (`avcam_bt_open_hook`): called via `bl #0x089020` @ 0x083054 (OpenLpcmMemUnit)
 *       * Executes displaced `str w9, [x19, #0x50]`
 *       * Exports {magic='BTAB', lpcm_phys, lpcm_size, open_count++} into mailbox @ +0x46BF00
 *       * Preserves ALL registers (x0..x28, x29, x30) and NZCV!
 *   - 0x0890A0 (`avcam_bt_send_hook`): called via `bl #0x0890A0` @ 0x082e70 (SendLpcmPin)
 *       * Executes displaced `str x9, [x22, #0x20]`
 *       * Updates {magic='BTAB', lpcm_phys, lpcm_size, active_slot, chunk_bytes, avcam_ticks++}
 *       * If bt_enable==1 AND chunk_bytes==0x1800 AND heartbeat fresh (<= 250 ms via cntvct_el0)
 *         AND bt_ring has >= 0x1800 fresh bytes:
 *           - Injects 48 kHz stereo s16 PCM with pure-integer Q8 gain + s16 saturation
 *           - Click-free 256-frame (5.33 ms) linear crossfade on engage
 *           - Cleans D-cache (dc cvac + dsb sy) so hardware DMA/encoder sees fresh samples
 *           - Advances bt_rp += 0x1800 (RELEASE)
 *       * Otherwise (Off, disconnected, stale > 250 ms, underrun, 4ch/24-bit, bad PA):
 *           - If previously engaged, performs 256-frame click-free disengage crossfade to stock mic
 *           - Otherwise ZERO writes to slot buffer -> 100% bit-exact stock mic pass-through!
 *       * Preserves ALL registers (x0..x28, x29, x30) and NZCV!
 */
#include "bt_audio_bridge_abi.h"

static inline btab_u64 btab_read_cntvct(void) {
    btab_u64 v;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v));
    return v;
}

static inline void btab_dcache_clean_range(btab_u64 addr, btab_u32 len) {
    btab_u64 cur = addr & ~63ULL;
    btab_u64 end = addr + (btab_u64)len;
    while (cur < end) {
        __asm__ volatile("dc cvac, %0" :: "r"(cur) : "memory");
        cur += 64ULL;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static inline btab_i16 btab_clamp_s16(btab_i32 v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return (btab_i16)v;
}

static inline btab_i16 btab_apply_gain(btab_i16 s, btab_u32 gain_q8) {
    if (gain_q8 == BTAB_GAIN_0DB_Q8) return s;
    btab_i32 scaled = ((btab_i32)s * (btab_i32)gain_q8) >> 8;
    return btab_clamp_s16(scaled);
}

/*
 * Translate a physical address via Ver. 2.01 av-cam.bin's own linear region table
 * at (base_va + 0x3321d8) — ZERO hardcoded KVA delta!
 *   - Checks region[0..3] (phys_start <= addr && addr + len <= phys_start + size).
 *   - Also accepts an already-translated KVA inside [kva_start, kva_start + size).
 *   - Returns 0 on any invalid / out-of-bounds / overflow range.
 */
static btab_u64 btab_translate_addr(btab_u64 base_va, btab_u64 addr, btab_u64 len) {
    if (addr == 0ULL || len == 0ULL) return 0ULL;
    btab_u64 end = addr + len;
    if (end < addr) return 0ULL;

    const volatile struct btab_avcam_region *regs =
        (const volatile struct btab_avcam_region *)(base_va + (btab_u64)BTAB_REGION_TBL_OFF);

    for (btab_u32 i = 0u; i < 4u; i++) {
        btab_u64 r_pa  = regs[i].phys_start;
        btab_u64 r_kva = regs[i].kva_start;
        btab_u64 r_sz  = regs[i].size;
        if (r_sz == 0ULL) continue;
        /* Case 1: physical address inside region[i] */
        if (addr >= r_pa && end <= r_pa + r_sz) {
            return r_kva + (addr - r_pa);
        }
        /* Case 2: already a KVA inside region[i] */
        if (r_kva != 0ULL && addr >= r_kva && end <= r_kva + r_sz) {
            return addr;
        }
    }
    return 0ULL;
}

/* Called from avcam_bt_open_hook (0x089020) after displaced `str w9, [x19, #0x50]` */
__attribute__((used, noinline))
void avcam_bt_on_open_c(btab_u64 sender_obj, btab_u64 base_va) {
    volatile struct btab_mailbox *m =
        (volatile struct btab_mailbox *)(base_va + (btab_u64)BTAB_MBOX_OFF);

    if (sender_obj != 0ULL) {
        btab_u64 lpcm_phys = *(const volatile btab_u64 *)(sender_obj + 0x58ULL);
        btab_u32 lpcm_size = *(const volatile btab_u32 *)(sender_obj + 0x60ULL);
        m->lpcm_phys = lpcm_phys;
        m->lpcm_size = lpcm_size;
    }
    m->open_count    = m->open_count + 1u;
    m->xfade_engaged = 0u;
    m->last_bt_l     = 0;
    m->last_bt_r     = 0;
    m->version       = BTAB_VERSION;
    __atomic_store_n(&m->magic, BTAB_MAGIC, __ATOMIC_RELEASE);
}

/* Called from avcam_bt_send_hook (0x0890A0) after displaced `str x9, [x22, #0x20]` */
__attribute__((used, noinline))
void avcam_bt_on_send_c(btab_u64 sender_obj, btab_u64 slot_addr, btab_u64 lpcm_base,
                        btab_u32 chunk_bytes, btab_u64 base_va) {
    volatile struct btab_mailbox *m =
        (volatile struct btab_mailbox *)(base_va + (btab_u64)BTAB_MBOX_OFF);

    /* Always export live CdLpcmPinSender telemetry into Cacheline 0 */
    m->lpcm_phys   = lpcm_base;
    if (sender_obj != 0ULL) {
        m->lpcm_size   = *(const volatile btab_u32 *)(sender_obj + 0x60ULL);
        m->active_slot = *(const volatile btab_u32 *)(sender_obj + 0x18ULL);
    }
    m->chunk_bytes = chunk_bytes;
    m->avcam_ticks = m->avcam_ticks + 1u;
    m->version     = BTAB_VERSION;
    __atomic_store_n(&m->magic, BTAB_MAGIC, __ATOMIC_RELEASE);

    /* Validate target LPCM slot geometry (strictly 2ch / 16-bit 48 kHz = 0x1800 B) */
    btab_u64 slot_kva = 0ULL;
    btab_u32 reject   = BTAB_REJ_NONE;

    if (chunk_bytes != BTAB_SLOT_BYTES) {
        reject = BTAB_REJ_CHUNK_FMT;
    } else if ((slot_addr & 3ULL) != 0ULL) {
        reject = BTAB_REJ_BAD_SLOT_PA;
    } else {
        slot_kva = btab_translate_addr(base_va, slot_addr, (btab_u64)BTAB_SLOT_BYTES);
        if (slot_kva == 0ULL) {
            reject = BTAB_REJ_BAD_SLOT_PA;
        }
    }

    /* Acquire AP control fields from Cacheline 1 */
    btab_u32 bt_en = __atomic_load_n(&m->bt_enable, __ATOMIC_ACQUIRE);

    btab_u64 ring_kva = 0ULL;
    btab_u32 rp = m->bt_rp;
    btab_u32 wp = 0u;

    if (reject == BTAB_REJ_NONE && bt_en == 1u) {
        btab_u32 ring_bytes = __atomic_load_n(&m->bt_ring_bytes, __ATOMIC_ACQUIRE);
        btab_u64 ring_phys  = __atomic_load_n(&m->bt_ring_phys,  __ATOMIC_ACQUIRE);
        if (ring_bytes != BTAB_RING_BYTES || ring_phys == 0ULL || (ring_phys & 0xFFFULL) != 0ULL) {
            reject = BTAB_REJ_BAD_RING_PA;
        } else {
            ring_kva = btab_translate_addr(base_va, ring_phys, (btab_u64)BTAB_RING_BYTES);
            if (ring_kva == 0ULL) {
                reject = BTAB_REJ_BAD_RING_PA;
            }
        }
    }

    if (reject == BTAB_REJ_NONE && bt_en == 1u) {
        btab_u64 max_age = __atomic_load_n(&m->bt_max_age_ticks, __ATOMIC_ACQUIRE);
        btab_u64 hb      = __atomic_load_n(&m->bt_heartbeat_cnt, __ATOMIC_ACQUIRE);
        btab_u64 now     = btab_read_cntvct();
        if (max_age == 0ULL || (btab_u64)(now - hb) > max_age) {
            reject = BTAB_REJ_STALE_HB;
        }
    }

    if (reject == BTAB_REJ_NONE && bt_en == 1u) {
        wp = __atomic_load_n(&m->bt_wp, __ATOMIC_ACQUIRE);
        btab_u32 avail = (btab_u32)(wp - rp);
        if (avail < BTAB_SLOT_BYTES || avail > BTAB_RING_BYTES) {
            /* If ring pointers jumped beyond capacity (e.g., AP reset), snap rp to latest window cleanly */
            if (avail > BTAB_RING_BYTES) {
                __atomic_store_n(&m->bt_rp, wp, __ATOMIC_RELEASE);
            }
            reject = BTAB_REJ_UNDERRUN;
        }
    }

    /* Active BT Mic injection path */
    if (bt_en == 1u && reject == BTAB_REJ_NONE && slot_kva != 0ULL && ring_kva != 0ULL) {
        btab_u32 gain_q8 = __atomic_load_n(&m->gain_q8, __ATOMIC_RELAXED);
        if (gain_q8 == 0u) gain_q8 = BTAB_GAIN_0DB_Q8;
        if (gain_q8 < BTAB_GAIN_MIN_Q8) gain_q8 = BTAB_GAIN_MIN_Q8;
        if (gain_q8 > BTAB_GAIN_MAX_Q8) gain_q8 = BTAB_GAIN_MAX_Q8;

        volatile btab_i16 *dst = (volatile btab_i16 *)slot_kva;
        const volatile btab_i16 *ring = (const volatile btab_i16 *)ring_kva;
        btab_u32 ring_samples = BTAB_RING_BYTES >> 1; /* 24,576 s16 samples = 12,288 stereo frames */
        btab_u32 rd_samp = (rp % BTAB_RING_BYTES) >> 1;
        btab_u32 engaged = m->xfade_engaged;

        btab_i16 last_l = 0;
        btab_i16 last_r = 0;

        for (btab_u32 f = 0u; f < BTAB_SLOT_FRAMES; f++) {
            btab_u32 sidx = rd_samp + (f << 1);
            if (sidx >= ring_samples) sidx -= ring_samples;

            btab_i16 bl = btab_apply_gain(ring[sidx], gain_q8);
            btab_i16 br = btab_apply_gain(ring[sidx + 1u], gain_q8);

            if (engaged == 0u && f < BTAB_XFADE_FRAMES) {
                /* Click-free 256-frame linear crossfade from stock mic -> BT mic */
                btab_i32 sl = (btab_i32)dst[f << 1];
                btab_i32 sr = (btab_i32)dst[(f << 1) + 1u];
                btab_i32 w_bt = (btab_i32)f;
                btab_i32 w_st = (btab_i32)(BTAB_XFADE_FRAMES - f);
                bl = btab_clamp_s16((sl * w_st + (btab_i32)bl * w_bt) >> 8);
                br = btab_clamp_s16((sr * w_st + (btab_i32)br * w_bt) >> 8);
            }

            dst[f << 1]        = bl;
            dst[(f << 1) + 1u] = br;
            last_l = bl;
            last_r = br;
        }

        btab_dcache_clean_range(slot_kva, BTAB_SLOT_BYTES);
        m->last_bt_l          = last_l;
        m->last_bt_r          = last_r;
        m->xfade_engaged      = 1u;
        m->last_reject_reason = BTAB_REJ_NONE;
        m->slots_injected     = m->slots_injected + 1u;
        __atomic_store_n(&m->bt_rp, rp + BTAB_SLOT_BYTES, __ATOMIC_RELEASE);
        return;
    }

    /* Fallback / Pass-Through path: click-free disengage if previously engaged, else 100% untouched stock! */
    m->last_reject_reason = reject;
    if (m->xfade_engaged != 0u && slot_kva != 0ULL && chunk_bytes == BTAB_SLOT_BYTES) {
        volatile btab_i16 *dst = (volatile btab_i16 *)slot_kva;
        btab_i32 prev_l = (btab_i32)m->last_bt_l;
        btab_i32 prev_r = (btab_i32)m->last_bt_r;
        for (btab_u32 f = 0u; f < BTAB_XFADE_FRAMES; f++) {
            btab_i32 sl = (btab_i32)dst[f << 1];
            btab_i32 sr = (btab_i32)dst[(f << 1) + 1u];
            btab_i32 w_st = (btab_i32)f;
            btab_i32 w_bt = (btab_i32)(BTAB_XFADE_FRAMES - f);
            dst[f << 1]        = btab_clamp_s16((prev_l * w_bt + sl * w_st) >> 8);
            dst[(f << 1) + 1u] = btab_clamp_s16((prev_r * w_bt + sr * w_st) >> 8);
        }
        btab_dcache_clean_range(slot_kva, BTAB_XFADE_FRAMES * 4u);
        m->xfade_engaged = 0u;
    } else if (m->xfade_engaged != 0u) {
        m->xfade_engaged = 0u;
    }

    if (bt_en == 1u) {
        m->slots_underrun = m->slots_underrun + 1u;
    } else {
        m->slots_passthrough = m->slots_passthrough + 1u;
    }
}

/*
 * Pinned entry 1 @ 0x089020 (.text.0open, 128 B exact -> 0x089020..0x08909F):
 *   Replaces `0x083054: str w9, [x19, #0x50]` in CdLpcmPinSender::OpenLpcmMemUnit.
 *   Preserves EVERY GPR (x0..x18, x29, x30) + NZCV completely untouched!
 */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((naked, section(".text.0open"), used))
#else
__attribute__((naked, used))
#endif
void avcam_bt_open_hook(void) {
    __asm__ volatile(
        "str  w9, [x19, #0x50]\n"
        "stp  x29, x30, [sp, #-0xb0]!\n"
        "mov  x29, sp\n"
        "stp  x0,  x1,  [sp, #0x10]\n"
        "stp  x2,  x3,  [sp, #0x20]\n"
        "stp  x4,  x5,  [sp, #0x30]\n"
        "stp  x6,  x7,  [sp, #0x40]\n"
        "stp  x8,  x9,  [sp, #0x50]\n"
        "stp  x10, x11, [sp, #0x60]\n"
        "stp  x12, x13, [sp, #0x70]\n"
        "stp  x14, x15, [sp, #0x80]\n"
        "stp  x16, x17, [sp, #0x90]\n"
        "mrs  x0,  nzcv\n"
        "stp  x18, x0,  [sp, #0xa0]\n"
        "mov  x0,  x19\n"
        "adr  x1,  avcam_bt_open_hook\n"
        "sub  x1,  x1,  #0x89, lsl #12\n"
        "sub  x1,  x1,  #0x020\n"
        "bl   avcam_bt_on_open_c\n"
        "ldp  x18, x0,  [sp, #0xa0]\n"
        "msr  nzcv, x0\n"
        "ldp  x16, x17, [sp, #0x90]\n"
        "ldp  x14, x15, [sp, #0x80]\n"
        "ldp  x12, x13, [sp, #0x70]\n"
        "ldp  x10, x11, [sp, #0x60]\n"
        "ldp  x8,  x9,  [sp, #0x50]\n"
        "ldp  x6,  x7,  [sp, #0x40]\n"
        "ldp  x4,  x5,  [sp, #0x30]\n"
        "ldp  x2,  x3,  [sp, #0x20]\n"
        "ldp  x0,  x1,  [sp, #0x10]\n"
        "ldp  x29, x30, [sp], #0xb0\n"
        "ret\n"
    );
}

/*
 * Pinned entry 2 @ 0x0890A0 (.text.1send):
 *   Replaces `0x082e70: str x9, [x22, #0x20]` in CdLpcmPinSender::SendLpcmPin.
 *   Preserves EVERY GPR (x0..x18, x29, x30) + NZCV completely untouched!
 *   (Note: w8 == 1 is LIVE across 0x082e70 to 0x082ebc in stock SendLpcmPin!)
 */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((naked, section(".text.1send"), used))
#else
__attribute__((naked, used))
#endif
void avcam_bt_send_hook(void) {
    __asm__ volatile(
        "str  x9, [x22, #0x20]\n"
        "stp  x29, x30, [sp, #-0xb0]!\n"
        "mov  x29, sp\n"
        "stp  x0,  x1,  [sp, #0x10]\n"
        "stp  x2,  x3,  [sp, #0x20]\n"
        "stp  x4,  x5,  [sp, #0x30]\n"
        "stp  x6,  x7,  [sp, #0x40]\n"
        "stp  x8,  x9,  [sp, #0x50]\n"
        "stp  x10, x11, [sp, #0x60]\n"
        "stp  x12, x13, [sp, #0x70]\n"
        "stp  x14, x15, [sp, #0x80]\n"
        "stp  x16, x17, [sp, #0x90]\n"
        "mrs  x0,  nzcv\n"
        "stp  x18, x0,  [sp, #0xa0]\n"
        "mov  x0,  x19\n"
        "mov  x1,  x9\n"
        "mov  x2,  x11\n"
        "mov  w3,  w26\n"
        "adr  x4,  avcam_bt_send_hook\n"
        "sub  x4,  x4,  #0x89, lsl #12\n"
        "sub  x4,  x4,  #0x0a0\n"
        "bl   avcam_bt_on_send_c\n"
        "ldp  x18, x0,  [sp, #0xa0]\n"
        "msr  nzcv, x0\n"
        "ldp  x16, x17, [sp, #0x90]\n"
        "ldp  x14, x15, [sp, #0x80]\n"
        "ldp  x12, x13, [sp, #0x70]\n"
        "ldp  x10, x11, [sp, #0x60]\n"
        "ldp  x8,  x9,  [sp, #0x50]\n"
        "ldp  x6,  x7,  [sp, #0x40]\n"
        "ldp  x4,  x5,  [sp, #0x30]\n"
        "ldp  x2,  x3,  [sp, #0x20]\n"
        "ldp  x0,  x1,  [sp, #0x10]\n"
        "ldp  x29, x30, [sp], #0xb0\n"
        "ret\n"
    );
}
