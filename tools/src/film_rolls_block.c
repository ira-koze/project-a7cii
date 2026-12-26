/*
 * film_rolls_block.c — Wave 10 Track 3: Live Custom Film Rolls (2x6 LUT-Fitted Film Stocks + Real FL2/FL3 ISP Tables in RAM)
 *                      Freestanding PIC AArch64 runtime block (Levels 36/37/38, 0 B appFw RX cave, 0 NVRAM writes, 0 LSE insns)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Menu Placement:
 *   MENU > Shooting > Shooting Display > Film Roll
 *   Donor leaf didx=0x18c (396), grp=0x183 (387), sid=0x061a @ 0x5a22440 (scr=(0x02e1, 0x00d4): ENTER-to-commit in Main Menu!)
 *   3 Exclusive Angle Donor Rows (rebound 417->387 in 0x7602f70; stock Live View Display 0x5ad0670 rows 1343/1344 untouched!):
 *     0 (alias 1534 @ 0x599dec8) : Stock Sony   — 100% bit-for-bit restore of stock Ver. 2.01 cpapp Creative Look ISP tables
 *     1 (alias 1535 @ 0x599df80) : Fuji/Ricoh 6 — Classic Chrome, Classic Neg, Reala Ace, Nostalgic Neg, Velvia 50, Ricoh Positive
 *     2 (alias 1536 @ 0x599e038) : Kodak/Cine 6 — Portra 400, Gold 200, Kodachrome 64, CineStill 800T, Ektar 100, Aerocolor 2460
 *
 * 6 Live-Swapped Creative Look Slots (ST, PT, NT, VV, BW, SE remain 100% stock Sony reference looks!):
 *   VV2 (row 4), FL (row 5), FL2 (row 6), FL3 (row 7), IN (row 8), SH (row 9)
 *   - Populates dedicated Photo (slots 0..5 + slot 6) & Movie (slot 6) 129-point 17-bit GamTblData tone curves,
 *     dedicated Photo & Movie 3-illuminant 3x8 CC1 linear dye-coupling matrices (0x01793bb0), AND
 *     dedicated Photo & Movie 3-illuminant x 16-hue-sector white-point-preserving 3x3 BLK13 hue matrices (0x017960b0),
 *     including real FL2 (gam 5/15, banks 22/23) & FL3 (gam 6/16, banks 24/25) ISP tables in RAM with 0 cpapp .text patches!
 *   - Dynamically syncs Creative Look menu labels (VV2..SH title & guide description) via pre-cached libObj mktext IDs.
 *
 * Hardened Runtime Invariants:
 *   - Lock-free RAM-only film_get() (0 DMM allocations, 0 DMA transfers, 0 /dev/mem opens).
 *   - ARMv8.0 LL/SC CAS-serialized film_commit() + 15 x 20 ms dmm_alloc(4096) retry backoff (max 300 ms window).
 *   - Prologue-verified direct libsencore.so resolution (/proc/self/maps) with dlsym fallback.
 *   - Full 14-region cpapp + appFw FL2/FL3 gate pre-flight byte verification before writing a single byte,
 *     with diagnostic mismatch telemetry packed into dw[15] (rec_raw) on FILM_ERR_PREFLIGHT.
 *   - Mandatory post-DMA _Z20sen_control_cache_cpimj(1, base, len) + DMA readback verification + strict reverse-order rollback.
 *   - Active video recording guard (refuses & greys out when rec_status != 0 or outside shooting modes 2=Stills, 3=Movie/S&Q; 4=Playback refused).
 *   - 0 NVRAM/Backup writes; 0 ARMv8.1 LSE instructions; 0 .data/.bss/.got/.rela; 0 ADRP instructions.
 */

#ifndef HOST_TEST
typedef unsigned long u64;
#else
typedef unsigned long long u64;
#endif
typedef unsigned int   u32;
typedef unsigned short u16;
typedef unsigned char  u8;
typedef signed short   s16;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_t_)(void);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*ccache_t)(int dir, u64 addr, u32 size);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef void  (*prop_notify_t)(u32 prop_id);
typedef void  (*prop_flush_t)(void);
typedef u32   (*ipc_seq_t)(void);

struct ipc_402f_in {
    u32 seq_hdr;    /* monotonic sequence ID from appFw 0x352d794 */
    u32 cl_val;     /* 0..18 (16=OFF, 17=FL2, 18=FL3) */
    u32 base_look;  /* 0..9 (or 10..11 for Custom on FL2/FL3; 0x3528808 overrides for cl_val 17/18) */
};
typedef void  (*ipc_402f_fn_t)(const struct ipc_402f_in *in, u32 *out_err);

struct ipc_40f3_in {
    u32 seq_hdr;    /* +0x00: monotonic sequence ID from appFw 0x352d794 */
    u8  contrast;   /* +0x04: active Creative Look's unchanged Contrast byte (0x7ead048[idx]) */
    u8  pad[3];
};
typedef void  (*ipc_40f3_fn_t)(const struct ipc_40f3_in *in, u32 *out_err);

#define FILM_TOAST_CAP_MAGIC 0x544d4232u /* '2BMT' @ hdr+0x34: advertises #289 toast mailbox @ data+0x50 */
#define FILM_ACCENT_GOLD     0u
#define FILM_ACCENT_TEAL     1u
#define FILM_ACCENT_CYAN     2u
#define FILM_ACCENT_WARN     3u

struct film_fixed_label {
    u32  va_a, va_b, exp_a, exp_b;
    char text_a[16];
    char text_b[16];
};

struct film_cl_label {
    u32  va_txt, va_hlp, exp_txt, exp_hlp;
    char txt[3][16];
    char hlp[3][16];
};

struct film_region_desc {
    u32 cp_addr;
    u32 byte_len;
};

#include "film_rolls_presets.h"
#ifdef HOST_TEST
#define SCOPE_DMM_YIELD_HOST_HOOK 1
#endif
#include "scope_dmm_yield.h"

/* Wave 26 [P2-04] Part 2: 61,440 B (0xF000, 64 B aligned) Bulk DMM Batching with 4,096 B Fallback.
 * 4 strictly-in-table clusters cover all 14 CP ISP regions with ZERO inter-table gaps touched:
 *   Cluster 0 (r=0..1, GamTblData)  : 0x00e07a00,  6,976 B @ buf+0x0000
 *   Cluster 1 (r=2..3, GamDir)      : 0x01108d80,    384 B @ buf+0x1b40
 *   Cluster 2 (r=4..7, BK4 CC1)     : 0x01794d80,  1,792 B @ buf+0x1cc0
 *   Cluster 3 (r=8..13, BK4 BLK13)  : 0x01796240, 23,616 B @ buf+0x23c0
 * Total snapshot = 32,768 B (0x8000); readback verify uses buf+0x8000 (max 23,616 B -> 56,384 <= 61,440 B). */
#define FILM_DMM_FAST_SIZE      61440u
#define FILM_DMM_FALLBACK_SIZE  4096u
#define FILM_VERIFY_OFF         32768u
#define FILM_NCLUSTERS          4u

struct film_cluster_desc {
    u32 cp_base;
    u32 byte_len;
    u32 buf_off;
    u16 first_reg;
    u16 last_reg;
};

static const struct film_cluster_desc FILM_CLUSTERS[FILM_NCLUSTERS] = {
    { 0x00e07a00u,  6976u,     0u, 0u,  1u },
    { 0x01108d80u,   384u,  6976u, 2u,  3u },
    { 0x01794d80u,  1792u,  7360u, 4u,  7u },
    { 0x01796240u, 23616u,  9152u, 8u, 13u },
};

struct hdr {
    u32 magic, version;
    u64 base;                  /* appFw.so load base (filled by Level 37 readcheck.c) */
    u64 data;                  /* 4 KB RW anonymous data page (filled by Level 37 readcheck.c) */
    u32 e_avail, e_get, e_set, e_commit, rows, nrows;
    u32 e_cond, pad[3];        /* pad[0] @ +0x34 == FILM_TOAST_CAP_MAGIC ('2BMT') */
};

_Static_assert(sizeof(struct hdr) == 0x40u, "hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct hdr, pad) == 0x34u, "hdr.pad[0] feature flag @ +0x34");

/*
 * First 6 u32 words match readcheck.c Level 36/37/38 diagnostic printer verbatim:
 *   dw[0..5]:  staged, gets, commits, last, label, label_id
 * Extended Level 36 telemetry (-DPB_DATA_WORDS=18):
 *   dw[6..17]: err, last_sm, last_alias, last_target, ok_cnt, fail_cnt,
 *              dmm_retry, dmm_fail, cur_roll, rec_raw, busy, busy_skip
 * Lock-free #289 Cinema OSD Toast Mailbox (gated by hdr.pad[0] == '2BMT', hdr.version stays 1u):
 *   +0x50..+0x7f: toast_seq, toast_accent, toast_dur_ms, toast_text[36]
 */
struct data {
    u32 staged, gets, commits, last, label, label_id;
    u32 err, last_sm, last_alias, last_target;
    u32 ok_cnt, fail_cnt, dmm_retry, dmm_fail;
    u32 cur_roll, rec_raw, busy, busy_skip;
    u64 libsencore_base;
    /* +0x50..+0x7f: Lock-free #289 Toast Mailbox (polled by xpan_stills_c2_v1 v2.1) */
    u32  toast_seq;
    u32  toast_accent;
    u32  toast_dur_ms;
    char toast_text[36];
    /* +0x80+: Internal volatile runtime state */
    u32 pp_zero_origin;
    u32 ipc_402f_calls;
    u32 last_cl_val;
    u32 last_log_on;
    u32 auto_saved_cl;
    u32 auto_saved_valid;
    u32 cp_cache_inv_mask; /* Wave 19: bit 0 = ColorSwitch 0x02006b54..55 invalidated, bit 1 = GamLive 0x0206e5a0 invalidated */
    u32 ipc_40f3_calls;    /* Wave 19: flg=0 PID 0x40f3 dirty-trigger calls (-> cpapp 0x00996fec -> *(0x01b16058)=1) */
    u32 prop_flush_calls;  /* Wave 19: appFw 0x24cb494 deferred queue 0x7e4e630 flush calls */
    u64 orig_snap_va;    /* 8 KB private anonymous volatile RAM snapshot of live stock CC1 (512B) + BLK13 (6144B) */
    u32 orig_snap_valid; /* 1 when live stock CC1/BLK13 differed from CX89700_ALLLANG.bin and passed structural guard */
    u32 cl_txt_ids[FILM_NCHOICES][FILM_NCL_LABELS];
    u32 cl_hlp_ids[FILM_NCHOICES][FILM_NCL_LABELS];
    u64 rec_fixed[4u * FILM_NFIXED_LABELS];                 /* 2 strings x 2 u64 per fixed menu item */
    u64 rec_cl[FILM_NCHOICES][4u * FILM_NCL_LABELS];        /* 2 strings x 2 u64 per CL row per roll */
    /* Wave 26 [P2-04] tail telemetry (0 ABI shift on any existing field!) */
    u32 dmm_bulk_ok;
    u32 dmm_fb_ok;
};

_Static_assert(sizeof(u64) == 8u, "u64 must be 8 bytes");
_Static_assert(__builtin_offsetof(struct data, staged)          == 0x00u, "dw[0] staged");
_Static_assert(__builtin_offsetof(struct data, gets)            == 0x04u, "dw[1] gets");
_Static_assert(__builtin_offsetof(struct data, commits)         == 0x08u, "dw[2] commits");
_Static_assert(__builtin_offsetof(struct data, last)            == 0x0cu, "dw[3] last");
_Static_assert(__builtin_offsetof(struct data, label)           == 0x10u, "dw[4] label");
_Static_assert(__builtin_offsetof(struct data, label_id)        == 0x14u, "dw[5] label_id");
_Static_assert(__builtin_offsetof(struct data, err)             == 0x18u, "dw[6] err");
_Static_assert(__builtin_offsetof(struct data, last_sm)         == 0x1cu, "dw[7] last_sm");
_Static_assert(__builtin_offsetof(struct data, last_alias)      == 0x20u, "dw[8] last_alias");
_Static_assert(__builtin_offsetof(struct data, last_target)     == 0x24u, "dw[9] last_target");
_Static_assert(__builtin_offsetof(struct data, ok_cnt)          == 0x28u, "dw[10] ok_cnt");
_Static_assert(__builtin_offsetof(struct data, fail_cnt)        == 0x2cu, "dw[11] fail_cnt");
_Static_assert(__builtin_offsetof(struct data, dmm_retry)       == 0x30u, "dw[12] dmm_retry");
_Static_assert(__builtin_offsetof(struct data, dmm_fail)        == 0x34u, "dw[13] dmm_fail");
_Static_assert(__builtin_offsetof(struct data, cur_roll)        == 0x38u, "dw[14] cur_roll");
_Static_assert(__builtin_offsetof(struct data, rec_raw)         == 0x3cu, "dw[15] rec_raw");
_Static_assert(__builtin_offsetof(struct data, busy)            == 0x40u, "dw[16] busy");
_Static_assert(__builtin_offsetof(struct data, busy_skip)       == 0x44u, "dw[17] busy_skip");
_Static_assert(__builtin_offsetof(struct data, libsencore_base) == 0x48u, "libsencore_base");
_Static_assert(__builtin_offsetof(struct data, toast_seq)       == 0x50u, "toast_seq @ +0x50");
_Static_assert(__builtin_offsetof(struct data, toast_accent)    == 0x54u, "toast_accent @ +0x54");
_Static_assert(__builtin_offsetof(struct data, toast_dur_ms)    == 0x58u, "toast_dur_ms @ +0x58");
_Static_assert(__builtin_offsetof(struct data, toast_text)      == 0x5cu, "toast_text @ +0x5c");
_Static_assert(sizeof(struct data) <= 4096u, "struct data must fit inside 4KB anonymous RW page");

#define FILM_DMM_MAX_RETRIES 15u
#define FILM_DMM_RETRY_NS    20000000L /* 20 ms -> 300 ms max DMM unit 0x192 retry window */
#define FILM_CP_LO           0x00108000UL
#define FILM_CP_HI           0x02080000UL /* Wave 19: covers verified ColorSwitch cache (0x02006b54) & GamLive cache (0x0206e5a0) */
#define FILM_CP_CSW_CACHE    0x02006B54UL /* cpapp 0x0023cfc4..cfde & 0x0023ffb8..ffe6: [0x02006b30 + 0x24..0x25] (2 B) */
#define FILM_CP_GAM_CACHE    0x0206E5A0UL /* cpapp 0x00ad4f90..9c, 0x00ad751e, 0x00ad69e8: cached PROCOLOR_MODE (4 B) */
#define FILM_NONE            99u

#define FILM_ERR_OK          0u
#define FILM_ERR_BADMODE     1u
#define FILM_ERR_BADARG      2u
#define FILM_ERR_DLSYM       3u
#define FILM_ERR_ALLOC       4u
#define FILM_ERR_DEVMEM      5u
#define FILM_ERR_RECORDING   6u
#define FILM_ERR_GATE_PRE    7u
#define FILM_ERR_PREFLIGHT   8u
#define FILM_ERR_DMA_READ    9u
#define FILM_ERR_WRITE       10u
#define FILM_ERR_ROLLBACK    11u

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct hdr H = { FILM_MAGIC, 1u, 0UL, 0UL, 0x40u, 0u, 0u, 0u, 0u, 0u, 0u, { FILM_TOAST_CAP_MAGIC, 0u, 0u } };
#define FN(type, addr) ((type)(H.base + (addr)))
#define DATA() ((volatile struct data *)H.data)
#define DMB_ISH() __asm__ volatile("dmb ish" ::: "memory")
#define DSB_SY()  __asm__ volatile("dsb sy" ::: "memory")

static inline long sc1(long n, long a) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline long sc2(long n, long a, long b) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory", "cc");
    return x0;
}
static inline long sc3(long n, long a, long b, long c) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static inline long sc4(long n, long a, long b, long c, long d) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c, x3 __asm__("x3") = d;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}
static inline long sc6(long n, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}
#else
/* Host unit-test harness mocks (implemented in test_film_rolls_v1.c) */
extern struct data g_host_data;
#define DATA() (&g_host_data)
#define DMB_ISH() do {} while (0)
#define DSB_SY()  do {} while (0)
extern u32  host_sysmode(void);
extern u32  host_rec_status(void);
extern int  host_cp_dma(u32 dir, u64 cp_addr, u8 *buf, u32 len);
extern int  host_cp_cache_inv(u64 cp_addr, u32 len);
extern int  host_dmm_alloc(u32 size);
extern void host_dmm_free(void);
extern void host_sleep_retry(void);
extern int  host_read_fl23_gate(u32 *out_word);
extern int  host_write_fl23_gate(u32 word);
extern u32  host_label_init(void);
extern int  host_sync_cl_labels(u32 roll);
extern u32  host_log_on(u32 sm);
extern void host_cl_state(u32 *out_cl, u32 *out_base, u32 *out_inh);
extern int  host_write_cl_ram(u32 new_cl, u32 cur_cl);
extern int  host_ipc_402f(u32 seq_hdr, u32 cl_val, u32 base_look);
extern int  host_ipc_40f3(u32 seq_hdr, u8 contrast);
extern u32  host_ipc_seq(void);
extern u8   host_read_cl_contrast(u32 cl_val);
extern void host_sleep_ms(long ms);
extern void host_notify_ui_prop(void);
extern void host_flush_ui_prop_queue(void);
extern void host_request_redraw(void);
#endif

static int prologue_ok_n(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != exp[k]) return 0;
    }
    return 1;
}

/* Pure volatile-RAM Creative Look (prop 0x066b) slot write — ZERO NVRAM writes!
 * W23-P1 FIX: checks 4 words of APPFW_CL_SHAD_FN (0x2869660..0x286966f) so fx3_pack_c2_v3's
 * word-4 branch hook at 0x2869670 (ret -> b) coexists cleanly! */
static inline int write_cl_ram_volatile_at(u64 base, u32 new_cl, u32 cur_cl) {
    if (base < 0x10000ULL || new_cl > 18u || new_cl == 16u) return 0;
    if (!prologue_ok_n(base, APPFW_CL_VAL_FN, G_CL_VAL_FN, 5u) ||
        !prologue_ok_n(base, APPFW_CL_SHAD_FN, G_CL_SHAD_FN, 4u)) {
        return 0;
    }
    if (*(const volatile u8 *)(base + APPFW_CL_INH_OFF) != 0u) return 0;
    u64 slot_va = base + APPFW_CL_VAL_OFF;
    u64 shad_va = *(const volatile u64 *)(slot_va + 0x10ULL);
    if (shad_va >= 0x10000ULL && shad_va < 0xffffffffffff0000ULL && (shad_va & 3ULL) == 0ULL) {
        volatile u32 *cand = (volatile u32 *)shad_va;
        if (__atomic_load_n(cand, __ATOMIC_ACQUIRE) == cur_cl) {
            __atomic_store_n(cand, new_cl, __ATOMIC_RELEASE);
        }
    }
    __atomic_store_n((volatile u32 *)slot_va, new_cl, __ATOMIC_RELEASE);
    DMB_ISH();
    return 1;
}

struct film_io {
#ifndef HOST_TEST
    xfer_t   xfer;
    ccache_t ccache;
    u64      phys;
#endif
    u8      *buf;
    u32      dmm_size;
    u32      bulk_ready;
};

static inline void put_le16(u8 *p, u16 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8) & 0xffu);
}

static inline void put_le32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8) & 0xffu);
    p[2] = (u8)((v >> 16) & 0xffu);
    p[3] = (u8)((v >> 24) & 0xffu);
}

static inline void zero_bytes(u8 *p, u32 n) {
    for (u32 i = 0u; i < n; i++) p[i] = 0u;
}

/* ------------------------------------------------------------------ Deterministic ISP Table Builder */

/* Reconstruct one 576-byte (0x240 B) BIONZ XR GamTblData record from 128 signed int16 first-differences. */
static void build_one_gamtbl(u8 *out, const s16 *diffs, u8 gam_id, u8 slot_kind) {
    static const u8 hdr_204[20] = {
        0x00, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x04,
        0x03, 0x04, 0x04, 0x03, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00
    };
    zero_bytes(out, 0x240u);
    int acc = 0;
    u32 max_acc = 0u;
    put_le32(out + 0u, 0u);
    for (u32 k = 0u; k < 128u; k++) {
        acc += (int)diffs[k];
        if (acc < 0) acc = 0;
        if ((u32)acc > max_acc) max_acc = (u32)acc;
        put_le32(out + 4u * (k + 1u), (u32)acc);
    }
    for (u32 i = 0u; i < 20u; i++) out[0x204u + i] = hdr_204[i];
    out[0x218u] = 0x10u;
    out[0x219u] = 0x00u;
    out[0x21au] = 0x01u;
    out[0x21bu] = gam_id;
    out[0x21cu] = slot_kind;
    put_le32(out + 0x220u, max_acc);   /* white clip == max(u32[0..128]) */
    put_le32(out + 0x23cu, 2u);        /* stock footer sentinel == 2 */
}

/* Reconstruct one 64-byte CC1 bank (24 x int16 + 16 zero tail bytes). */
static void build_one_cc1_bank(u8 *out, const s16 *coeffs24) {
    zero_bytes(out, 64u);
    for (u32 i = 0u; i < 24u; i++) {
        put_le16(out + 2u * i, (u16)coeffs24[i]);
    }
}

/* Reconstruct one 768-byte (0x300 B) BLK13 bank (288 x int16 + 192 zero tail bytes). */
static void build_one_blk13_bank(u8 *out, const s16 *coeffs288) {
    zero_bytes(out, 768u);
    for (u32 i = 0u; i < 288u; i++) {
        put_le16(out + 2u * i, (u16)coeffs288[i]);
    }
}

/*
 * Materialize exact target bytes for region `reg_id` (0..13) under preset `roll` (0=Stock, 1=Roll A, 2=Roll B).
 * Maximum region size is 3,456 B (6 x 576 B), fitting comfortably inside one 3,520 B stack/scratch buffer.
 */
__attribute__((noinline))
#ifndef HOST_TEST
static
#endif
void film_build_region(u32 roll, u32 reg_id, u8 *out) {
    if (roll >= FILM_NCHOICES || reg_id >= FILM_NREGIONS) return;

    if (reg_id == 0u) {
        /* 0x00e07a10 (3,456 B): FL_p05(37,5), FL_p6(37,6), VV2_p05(38,5), VV2_p6(38,6), IN_p05(39,5), IN_p6(39,6) */
        static const u8 gids[6]  = { 37u, 37u, 38u, 38u, 39u, 39u };
        static const u8 kinds[6] = {  5u,  6u,  5u,  6u,  5u,  6u };
        for (u32 i = 0u; i < 6u; i++) {
            const s16 *d = (roll == 0u) ? FILM_STOCK_GAM_EX[i] : FILM_ROLL_GAM[roll - 1u][i];
            build_one_gamtbl(out + i * 0x240u, d, gids[i], kinds[i]);
        }
        return;
    }

    if (reg_id == 1u) {
        /* 0x00e08790 (3,456 B): SH_p05(40,5), SH_p6(40,6), FL_m6(41,6), VV2_m6(42,6), IN_m6(43,6), SH_m6(44,6) */
        static const u8 gids[6]  = { 40u, 40u, 41u, 42u, 43u, 44u };
        static const u8 kinds[6] = {  5u,  6u,  6u,  6u,  6u,  6u };
        for (u32 i = 0u; i < 6u; i++) {
            const s16 *d = (roll == 0u) ? FILM_STOCK_GAM_EX[6u + i] : FILM_ROLL_GAM[roll - 1u][6u + i];
            build_one_gamtbl(out + i * 0x240u, d, gids[i], kinds[i]);
        }
        return;
    }

    if (reg_id == 2u) {
        /* 0x01108d98 (56 B): gam[5] (FL2 Photo) & gam[6] (FL3 Photo) 7-pointer entries -> BLK13 zero cave 0x0179b100 */
        if (roll == 0u) {
            zero_bytes(out, 56u);
        } else {
            for (u32 s = 0u; s < 6u; s++) put_le32(out + 4u * s, FL23_GAM_CAVE_CP + 0x000u);
            put_le32(out + 24u, FL23_GAM_CAVE_CP + 0x240u);
            for (u32 s = 0u; s < 6u; s++) put_le32(out + 28u + 4u * s, FL23_GAM_CAVE_CP + 0x6c0u);
            put_le32(out + 52u, FL23_GAM_CAVE_CP + 0x900u);
        }
        return;
    }

    if (reg_id == 3u) {
        /* 0x01108eb0 (56 B): gam[15] (FL2 Movie) & gam[16] (FL3 Movie) 7-pointer entries -> BLK13 zero cave 0x0179b100.
         * Match stock Ver. 2.01 Movie GamDir[10,11,14,18,41..45] convention: slots [0..5] stay NULL so HasIsoGam
         * (0x00ad7404 -> AE metering 0x0088574c) remains 0, and slot [6] points to the Movie m6 curve! */
        zero_bytes(out, 56u);
        if (roll != 0u) {
            put_le32(out + 24u, FL23_GAM_CAVE_CP + 0x480u);
            put_le32(out + 52u, FL23_GAM_CAVE_CP + 0xb40u);
        }
        return;
    }

    if (reg_id == 4u || reg_id == 8u) {
        /* Photo bank indices for FL2 (idx 3 -> bank 22) & FL3 (idx 4 -> bank 24) in CC1 / BLK13 */
        out[0] = (roll == 0u) ? 0u : 22u;
        out[1] = (roll == 0u) ? 0u : 24u;
        return;
    }

    if (reg_id == 5u || reg_id == 9u) {
        /* Movie bank indices for FL2 (idx 24 -> bank 23) & FL3 (idx 25 -> bank 25) in CC1 / BLK13 */
        out[0] = (roll == 0u) ? 0u : 23u;
        out[1] = (roll == 0u) ? 0u : 25u;
        return;
    }

    if (reg_id == 6u) {
        /* 0x01795000 (512 B): CC1 banks 8..15 (FL_p, FL_m, IN_p, IN_m, SH_p, SH_m, VV2_p, VV2_m) */
        for (u32 i = 0u; i < 8u; i++) {
            const s16 *c = (roll == 0u) ? FILM_STOCK_CC1_8_15[i] : FILM_ROLL_CC1[roll - 1u][i];
            build_one_cc1_bank(out + i * 64u, c);
        }
        return;
    }

    if (reg_id == 7u) {
        /* 0x01795380 (256 B): CC1 banks 22..25 (FL2_p, FL2_m, FL3_p, FL3_m) */
        if (roll == 0u) {
            zero_bytes(out, 256u);
        } else {
            for (u32 i = 0u; i < 4u; i++) {
                build_one_cc1_bank(out + i * 64u, FILM_ROLL_CC1[roll - 1u][8u + i]);
            }
        }
        return;
    }

    if (reg_id == 10u) {
        /* 0x01797a90 (3,072 B): BLK13 banks 8..11 (FL_p, FL_m, IN_p, IN_m) */
        for (u32 i = 0u; i < 4u; i++) {
            const s16 *c = (roll == 0u) ? FILM_STOCK_BLK13_8_15[i] : FILM_ROLL_BLK13[roll - 1u][i];
            build_one_blk13_bank(out + i * 768u, c);
        }
        return;
    }

    if (reg_id == 11u) {
        /* 0x01798690 (3,072 B): BLK13 banks 12..15 (SH_p, SH_m, VV2_p, VV2_m) */
        for (u32 i = 0u; i < 4u; i++) {
            const s16 *c = (roll == 0u) ? FILM_STOCK_BLK13_8_15[4u + i] : FILM_ROLL_BLK13[roll - 1u][4u + i];
            build_one_blk13_bank(out + i * 768u, c);
        }
        return;
    }

    if (reg_id == 12u) {
        /* 0x0179a490 (3,072 B): BLK13 banks 22..25 (FL2_p, FL2_m, FL3_p, FL3_m) */
        if (roll == 0u) {
            zero_bytes(out, 3072u);
        } else {
            for (u32 i = 0u; i < 4u; i++) {
                build_one_blk13_bank(out + i * 768u, FILM_ROLL_BLK13[roll - 1u][8u + i]);
            }
        }
        return;
    }

    if (reg_id == 13u) {
        /* 0x0179b100 (3,456 B): FL2_p05(5,5), FL2_p6(5,6), FL2_m6(15,6), FL3_p05(6,5), FL3_p6(6,6), FL3_m6(16,6) */
        if (roll == 0u) {
            zero_bytes(out, 3456u);
        } else {
            static const u8 gids[6]  = { 5u, 5u, 15u, 6u, 6u, 16u };
            static const u8 kinds[6] = { 5u, 6u,  6u, 5u, 6u,  6u };
            for (u32 i = 0u; i < 6u; i++) {
                build_one_gamtbl(out + i * 0x240u, FILM_ROLL_GAM[roll - 1u][12u + i], gids[i], kinds[i]);
            }
        }
        return;
    }
}

/* ------------------------------------------------------------------ Platform HAL & /proc/self/mem Helpers */

#ifndef HOST_TEST
static u32 read_sysmode(void) {
    if (H.base < 0x10000UL) return 0u;
    u32 *m = FN(mode_t_, APPFW_SYSTEM_MODE)();
    return m ? *m : 0u;
}

static u32 read_rec_status(void) {
    if (H.base < 0x10000UL) return 0u;
    const volatile u32 *fn = (const volatile u32 *)(H.base + APPFW_REC_STATUS_FN);
    for (u32 k = 0u; k < 5u; k++) {
        if (fn[k] != G_REC_STATUS[k]) return 0u;
    }
    return *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
}

static int parse_hex(const char *s, u64 *out, const char **endp) {
    u64 v = 0UL;
    int any = 0;
    while (*s) {
        u32 d;
        if (*s >= '0' && *s <= '9') d = (u32)(*s - '0');
        else if (*s >= 'a' && *s <= 'f') d = (u32)(*s - 'a' + 10);
        else if (*s >= 'A' && *s <= 'F') d = (u32)(*s - 'A' + 10);
        else break;
        v = (v << 4) | d;
        any = 1;
        s++;
    }
    *out = v;
    *endp = s;
    return any;
}

static int ends_with(const char *line, u32 n, const char *suf, u32 sl) {
    if (n < sl) return 0;
    for (u32 i = 0u; i < sl; i++) {
        if (line[n - sl + i] != suf[i]) return 0;
    }
    return 1;
}

static int prologue_ok(u64 base, u64 off, const u32 *exp) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < 8u; k++) {
        if (p[k] != exp[k]) return 0;
    }
    return 1;
}

__attribute__((noinline)) static u64 find_libsencore_base(void) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_sc[] = "/libsencore.so";
    volatile struct data *d = DATA();
    u64 cached = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cached) return cached;

    long fd = sc3(56, -100, (long)s_maps, 0); /* O_RDONLY */
    if (fd < 0) return 0UL;

    u8 rbuf[512];
    char line[256];
    u32 ln = 0u;
    int over = 0;
    u64 sc_base = 0UL;

    for (;;) {
        long r = sc3(63, fd, (long)rbuf, sizeof(rbuf));
        if (r <= 0) break;
        for (long i = 0; i < r; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') {
                if (ln + 1u < sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            line[ln] = 0;
            if (!over && !sc_base && ln > 20u) {
                u64 lo = 0UL, hi = 0UL, foff = 0UL;
                const char *p = line;
                if (parse_hex(p, &lo, &p) && *p == '-' && parse_hex(p + 1, &hi, &p) && *p == ' ') {
                    const char *perms = p + 1;
                    if (perms[0] == 'r' && perms[2] == 'x' && perms[4] == ' ') {
                        if (parse_hex(perms + 5, &foff, &p) && foff == 0UL &&
                            lo + LIBSC_MIN_RX <= hi && ends_with(line, ln, s_sc, 14u)) {
                            sc_base = lo;
                        }
                    }
                }
            }
            ln = 0u;
            over = 0;
        }
    }
    sc1(57, fd);
    if (sc_base && *(const volatile u32 *)sc_base == 0x464c457fu) {
        __atomic_store_n(&d->libsencore_base, sc_base, __ATOMIC_RELEASE);
        return sc_base;
    }
    return 0UL;
}

static void sleep_ms(long ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = 0L;
    ts.nsec = ms * 1000000L;
    (void)sc2(101, (long)&ts, 0); /* SYS_nanosleep */
}

static void sleep_20ms(void) {
    sleep_ms(20L);
}

__attribute__((noinline)) static int cp_read_at(struct film_io *io, u32 buf_off, u64 base, u32 n) {
    if ((base & 63UL) != 0UL || (n & 63u) != 0u || n == 0u ||
        base < FILM_CP_LO || base + (u64)n > FILM_CP_HI ||
        buf_off > io->dmm_size || n > io->dmm_size - buf_off) {
        return 0;
    }
    if (io->ccache) (void)io->ccache(0, base, n); /* Clean CP D-cache before DMA read so DRAM is coherent */
    u8 *dst = io->buf + buf_off;
    for (u32 i = 0u; i < n; i++) dst[i] = 0xeeu;
    DSB_SY();
    if (io->xfer(0u, base, io->phys + (u64)buf_off, n) != 0u) return 0;
    DSB_SY();
    return 1;
}

__attribute__((noinline)) static int cp_write_at(struct film_io *io, u32 buf_off, u64 base, u32 n) {
    if ((base & 63UL) != 0UL || (n & 63u) != 0u || n == 0u ||
        base < FILM_CP_LO || base + (u64)n > FILM_CP_HI ||
        buf_off > io->dmm_size || n > io->dmm_size - buf_off) {
        return 0;
    }
    DSB_SY();
    if (io->xfer(1u, io->phys + (u64)buf_off, base, n) != 0u) return 0;
    if (!io->ccache || io->ccache(1, base, n) != 0) return 0;
    DSB_SY();
    return 1;
}

__attribute__((noinline)) static int cp_read_lines(struct film_io *io, u64 addr, u32 len, u8 **out_at) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + (u64)len + 63UL) & ~63UL) - base);
    if (addr < FILM_CP_LO || addr + (u64)len > FILM_CP_HI || n > FILM_DMM_FALLBACK_SIZE) return 0;
    if (!cp_read_at(io, 0u, base, n)) return 0;
    *out_at = io->buf + (addr - base);
    return 1;
}

__attribute__((noinline)) static int cp_write_lines(struct film_io *io, u64 addr, u32 len) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + (u64)len + 63UL) & ~63UL) - base);
    if (addr < FILM_CP_LO || addr + (u64)len > FILM_CP_HI || n > FILM_DMM_FALLBACK_SIZE) return 0;
    return cp_write_at(io, 0u, base, n);
}

__attribute__((noinline)) static int read_fl23_gate(u32 *out_word) {
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    if (H.base < 0x10000UL) return 0;
    long fd = sc3(56, -100, (long)s_pm, 0); /* O_RDONLY */
    if (fd < 0) return 0;
    u32 w = 0u;
    int ok = (sc4(67, fd, (long)&w, 4, (long)(H.base + APPFW_FL23_GATE_OFF)) == 4);
    sc1(57, fd);
    if (ok) *out_word = w;
    return ok;
}

__attribute__((noinline)) static int write_fl23_gate(u32 word) {
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    if (H.base < 0x10000UL) return 0;
    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 0;
    volatile u32 w = word;
    u32 back = 0u;
    int ok = (sc4(68, fd, (long)&w, 4, (long)(H.base + APPFW_FL23_GATE_OFF)) == 4 &&
              sc4(67, fd, (long)&back, 4, (long)(H.base + APPFW_FL23_GATE_OFF)) == 4 &&
              back == word);
    sc1(57, fd);
    DMB_ISH();
    return ok;
}

__attribute__((noinline)) static int sync_cl_labels(u32 roll) {
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct data *d = DATA();
    if (roll >= FILM_NCHOICES || H.base < 0x10000UL) return 0;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 1u) return 1; /* labels not yet initialized */
    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 0;
    int ok = 1;
    for (u32 k = 0u; k < FILM_NCL_LABELS; k++) {
        volatile u32 vt = d->cl_txt_ids[roll][k];
        volatile u32 vh = d->cl_hlp_ids[roll][k];
        if ((vt >> 24) != 1u || (vh >> 24) != 1u) { ok = 0; break; }
        if (sc4(68, fd, (long)&vt, 4, (long)(H.base + FILM_CL_LABELS[k].va_txt)) != 4 ||
            sc4(68, fd, (long)&vh, 4, (long)(H.base + FILM_CL_LABELS[k].va_hlp)) != 4) {
            ok = 0;
            break;
        }
    }
    sc1(57, fd);
    return ok;
}

__attribute__((noinline)) static u32 label_init_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct data *d = DATA();
    u64 a = (u64)FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    for (u32 k = 0u; k < 7u; k++) {
        if (((const volatile u32 *)(lb + LIBOBJ_INST))[k] != G_INST[k]) return 2u;
    }
    for (u32 k = 0u; k < 8u; k++) {
        if (((const volatile u32 *)(lb + LIBOBJ_MKTEXT))[k] != G_MKTEXT[k]) return 2u;
    }
    u64 impl = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 3u;

    for (u32 k = 0u; k < FILM_NFIXED_LABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + FILM_FIXED_LABELS[k].va_a);
        u32 vb = *(const volatile u32 *)(H.base + FILM_FIXED_LABELS[k].va_b);
        if (!(va == FILM_FIXED_LABELS[k].exp_a || (va >> 24) == 1u) ||
            !(vb == FILM_FIXED_LABELS[k].exp_b || (vb >> 24) == 1u)) return 4u;
    }
    for (u32 k = 0u; k < FILM_NCL_LABELS; k++) {
        u32 vt = *(const volatile u32 *)(H.base + FILM_CL_LABELS[k].va_txt);
        u32 vh = *(const volatile u32 *)(H.base + FILM_CL_LABELS[k].va_hlp);
        if (!(vt == FILM_CL_LABELS[k].exp_txt || (vt >> 24) == 1u) ||
            !(vh == FILM_CL_LABELS[k].exp_hlp || (vh >> 24) == 1u)) return 4u;
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);

    /* Pre-allocate mktext IDs for all 3 rolls' Creative Look labels once (zero unbounded growth) */
    for (u32 r = 0u; r < FILM_NCHOICES; r++) {
        for (u32 k = 0u; k < FILM_NCL_LABELS; k++) {
            int id_t = mk((void *)table, FILM_CL_LABELS[k].txt[r], (void *)&d->rec_cl[r][4u * k]);
            int id_h = mk((void *)table, FILM_CL_LABELS[k].hlp[r], (void *)&d->rec_cl[r][4u * k + 2u]);
            if (id_t == -1 || ((u32)id_t >> 24) != 1u ||
                id_h == -1 || ((u32)id_h >> 24) != 1u) return 3u;
            d->cl_txt_ids[r][k] = (u32)id_t;
            d->cl_hlp_ids[r][k] = (u32)id_h;
        }
    }

    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 k = 0u; k < FILM_NFIXED_LABELS && code == 1u; k++) {
        int id_a = mk((void *)table, FILM_FIXED_LABELS[k].text_a, (void *)&d->rec_fixed[4u * k]);
        int id_b = mk((void *)table, FILM_FIXED_LABELS[k].text_b, (void *)&d->rec_fixed[4u * k + 2u]);
        if (id_a == -1 || ((u32)id_a >> 24) != 1u ||
            id_b == -1 || ((u32)id_b >> 24) != 1u) { code = 3u; break; }
        if (k == 0u) d->label_id = (u32)id_a;
        volatile u32 va = (u32)id_a;
        volatile u32 vb = (u32)id_b;
        if (sc4(68, fd, (long)&va, 4, (long)(H.base + FILM_FIXED_LABELS[k].va_a)) != 4 ||
            sc4(68, fd, (long)&vb, 4, (long)(H.base + FILM_FIXED_LABELS[k].va_b)) != 4) code = 5u;
    }

    u32 cur = __atomic_load_n(&d->cur_roll, __ATOMIC_ACQUIRE);
    if (cur >= FILM_NCHOICES) cur = 0u;
    for (u32 k = 0u; k < FILM_NCL_LABELS && code == 1u; k++) {
        volatile u32 vt = d->cl_txt_ids[cur][k];
        volatile u32 vh = d->cl_hlp_ids[cur][k];
        if (sc4(68, fd, (long)&vt, 4, (long)(H.base + FILM_CL_LABELS[k].va_txt)) != 4 ||
            sc4(68, fd, (long)&vh, 4, (long)(H.base + FILM_CL_LABELS[k].va_hlp)) != 4) code = 5u;
    }
    sc1(57, fd);
    return code;
}

static int cetus_runtime_ready(void) {
    if (H.base < 0x10000UL) return 0;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    return (mgr >= 0x10000UL) ? 1 : 0;
}

static u32 read_log_on(u32 sm) {
    if (H.base < 0x10000UL) return 0u;
    if (sm == 3u) {
        if (!prologue_ok_n(H.base, APPFW_LOG_MOVIE_FN, G_LOG_MOVIE_FN, 5u)) return 0u;
        return (*(const volatile u32 *)(H.base + APPFW_LOG_MOVIE_OFF) != 0u) ? 1u : 0u;
    }
    if (sm == 2u) {
        if (!prologue_ok_n(H.base, APPFW_LOG_STILL_FN, G_LOG_STILL_FN, 5u)) return 0u;
        return (*(const volatile u32 *)(H.base + APPFW_LOG_STILL_OFF) != 0u) ? 1u : 0u;
    }
    return 0u;
}

static void read_cl_state(u32 *out_cl, u32 *out_base, u32 *out_inh) {
    *out_cl = 0xFFu;
    *out_base = 0u;
    *out_inh = 1u;
    if (H.base < 0x10000UL) return;
    if (!prologue_ok_n(H.base, APPFW_CL_VAL_FN, G_CL_VAL_FN, 5u)) return;
    u32 inh = (u32)(*(const volatile u8 *)(H.base + APPFW_CL_INH_OFF));
    u32 cl  = __atomic_load_n((const volatile u32 *)(H.base + APPFW_CL_VAL_OFF), __ATOMIC_ACQUIRE);
    u32 base = 0u;
    if (cl <= 9u) {
        base = cl;
    } else if (cl >= 10u && cl <= 15u) {
        if (prologue_ok_n(H.base, APPFW_CL_BASE_TBL_FN, G_CL_BASE_FN, 5u)) {
            u32 b = *(const volatile u32 *)(H.base + APPFW_CL_BASE_TBL_OFF + (u64)cl * 4UL);
            if (b <= 11u) base = b;
        }
    }
    *out_cl = cl;
    *out_base = base;
    *out_inh = inh;
}

/* Pure volatile-RAM Creative Look (prop 0x066b) slot write — ZERO NVRAM writes! */
__attribute__((noinline)) static int write_cl_ram_volatile(u32 new_cl, u32 cur_cl) {
    return write_cl_ram_volatile_at(H.base, new_cl, cur_cl);
}

static u32 alloc_ipc_seq_hdr(void) {
    if (cetus_runtime_ready() && prologue_ok_n(H.base, APPFW_IPC_SEQ_FN, G_IPC_SEQ, 8u)) {
        u32 s = FN(ipc_seq_t, APPFW_IPC_SEQ_FN)();
        if (s != 0u) return s;
    }
    return 0x80000001u;
}

static u8 read_cl_contrast_byte(u32 cl_val) {
    if (H.base < 0x10000UL) return 0u;
    if (!prologue_ok_n(H.base, APPFW_CL_CTR_TBL_FN, G_CL_CTR_FN, 5u)) return 0u;
    u32 idx = 0u;
    if (cl_val <= 15u) idx = cl_val;
    else if (cl_val == 17u) idx = 16u;
    else if (cl_val == 18u) idx = 17u;
    return (u8)(*(const volatile u32 *)(H.base + APPFW_CL_CTR_TBL_OFF + (u64)idx * 4UL) & 0xffu);
}

/* Direct synchronous Cetus IPC PID 0x402f (appFw 0x34cd7c8 -> cpapp 0x00356484, flg=1)
 * using real monotonic seq_hdr from appFw 0x352d794 (ZERO NVRAM writes!). */
__attribute__((noinline)) static int hw_ipc_402f(u32 seq_hdr, u32 cl_val, u32 base_look) {
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok_n(H.base, APPFW_PID_402F, G_PID_402F, 8u)) return 0;
    struct ipc_402f_in in;
    in.seq_hdr   = seq_hdr;
    in.cl_val    = cl_val;
    in.base_look = base_look;
    u32 err = 1u;
    FN(ipc_402f_fn_t, APPFW_PID_402F)(&in, &err);
    DATA()->ipc_402f_calls++;
    return (err == 0u) ? 1 : 0;
}

/* Direct synchronous Cetus IPC PID 0x40f3 (appFw 0x34cd848 -> 0x35414cc -> cpapp 0x003565b0, flg=0!).
 * Unlike PID 0x402f (flg=1), PID 0x40f3 has flg=0 in cpapp 0x010fab8c so 0x0035d080 executes
 * bl #0x00996fec -> *(u8*)0x01b16058 = 1 -> 0x003a5e1c -> 0x009d30ee, latching 0x0165a720! */
__attribute__((noinline)) static int hw_ipc_40f3(u32 seq_hdr, u8 contrast) {
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok_n(H.base, APPFW_PID_40F3, G_PID_40F3, 8u)) return 0;
    struct ipc_40f3_in in;
    in.seq_hdr  = seq_hdr;
    in.contrast = contrast;
    in.pad[0]   = 0u;
    in.pad[1]   = 0u;
    in.pad[2]   = 0u;
    u32 err = 1u;
    FN(ipc_40f3_fn_t, APPFW_PID_40F3)(&in, &err);
    DATA()->ipc_40f3_calls++;
    return (err == 0u) ? 1 : 0;
}

/* Pure volatile-RAM UI notification + lock-safe deferred queue flush (0x24cb494 -> 0x24cb320 -> obs_066b -> exec_cl_plus!). */
__attribute__((noinline)) static void notify_ui_prop_066b(void) {
    if (H.base < 0x10000UL) return;
    if (*(const volatile u8 *)(H.base + APPFW_CL_INH_OFF) != 0u) return;
    if (*(const volatile u8 *)(H.base + APPFW_PROP_READY1) == 0u) return;
    if (*(const volatile u8 *)(H.base + APPFW_PROP_READY2) == 0u) return;
    if (*(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS) == 0UL) return;
    u64 obs_map = *(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP);
    if (!obs_map || *(const volatile u64 *)(obs_map + 8UL) == 0UL) return;
    if (!prologue_ok(H.base, APPFW_PROP_NOTIFY1, G_PROP_NOTIFY1)) return;
    const volatile u32 *p2 = (const volatile u32 *)(H.base + APPFW_PROP_NOTIFY2);
    if (p2[0] != G_PROP_NOTIFY2[0] || p2[1] != G_PROP_NOTIFY2[1]) return;
    FN(prop_notify_t, APPFW_PROP_NOTIFY1)(0x066bu);
    FN(prop_notify_t, APPFW_PROP_NOTIFY2)(0x066bu);
    if (cetus_runtime_ready() && prologue_ok_n(H.base, APPFW_PROP_FLUSH_FN, G_PROP_FLUSH, 8u)) {
        FN(prop_flush_t, APPFW_PROP_FLUSH_FN)();
        DATA()->prop_flush_calls++;
    }
}

static void request_appfw_redraw(void) {
    if (H.base < 0x10000UL) return;
    if (!prologue_ok_n(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return;
        }
    }
}
#else
static u32 read_sysmode(void) { return host_sysmode(); }
static u32 read_rec_status(void) { return host_rec_status(); }
static int cp_read_at(struct film_io *io, u32 buf_off, u64 base, u32 n) {
    if ((base & 63UL) != 0UL || (n & 63u) != 0u || n == 0u ||
        base < FILM_CP_LO || base + (u64)n > FILM_CP_HI ||
        buf_off > io->dmm_size || n > io->dmm_size - buf_off) {
        return 0;
    }
    if (host_cp_dma(0u, base, io->buf + buf_off, n) != 0) return 0;
    return 1;
}
static int cp_write_at(struct film_io *io, u32 buf_off, u64 base, u32 n) {
    if ((base & 63UL) != 0UL || (n & 63u) != 0u || n == 0u ||
        base < FILM_CP_LO || base + (u64)n > FILM_CP_HI ||
        buf_off > io->dmm_size || n > io->dmm_size - buf_off) {
        return 0;
    }
    if (host_cp_dma(1u, base, io->buf + buf_off, n) != 0) return 0;
    if (host_cp_cache_inv(base, n) != 0) return 0;
    return 1;
}
static int cp_read_lines(struct film_io *io, u64 addr, u32 len, u8 **out_at) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + (u64)len + 63UL) & ~63UL) - base);
    if (addr < FILM_CP_LO || addr + (u64)len > FILM_CP_HI || n > FILM_DMM_FALLBACK_SIZE) return 0;
    if (!cp_read_at(io, 0u, base, n)) return 0;
    *out_at = io->buf + (addr - base);
    return 1;
}
static int cp_write_lines(struct film_io *io, u64 addr, u32 len) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + (u64)len + 63UL) & ~63UL) - base);
    if (addr < FILM_CP_LO || addr + (u64)len > FILM_CP_HI || n > FILM_DMM_FALLBACK_SIZE) return 0;
    return cp_write_at(io, 0u, base, n);
}
static int read_fl23_gate(u32 *out_word) { return host_read_fl23_gate(out_word); }
static int write_fl23_gate(u32 word) { return host_write_fl23_gate(word); }
static int sync_cl_labels(u32 roll) { return host_sync_cl_labels(roll); }
static u32 label_init_once(void) { return host_label_init(); }
static u32 read_log_on(u32 sm) { return host_log_on(sm); }
static void read_cl_state(u32 *cl, u32 *base, u32 *inh) { host_cl_state(cl, base, inh); }
static int write_cl_ram_volatile(u32 new_cl, u32 cur_cl) { return host_write_cl_ram(new_cl, cur_cl); }
static u32 alloc_ipc_seq_hdr(void) { return host_ipc_seq(); }
static u8  read_cl_contrast_byte(u32 cl_val) { return host_read_cl_contrast(cl_val); }
static int hw_ipc_402f(u32 seq_hdr, u32 cl_val, u32 base_look) {
    DATA()->ipc_402f_calls++;
    return host_ipc_402f(seq_hdr, cl_val, base_look);
}
static int hw_ipc_40f3(u32 seq_hdr, u8 contrast) {
    DATA()->ipc_40f3_calls++;
    return host_ipc_40f3(seq_hdr, contrast);
}
static void sleep_ms(long ms) { host_sleep_ms(ms); }
static void notify_ui_prop_066b(void) {
    host_notify_ui_prop();
    host_flush_ui_prop_queue();
    DATA()->prop_flush_calls++;
}
static void request_appfw_redraw(void) { host_request_redraw(); }
#endif

static void film_emit_toast(volatile struct data *d, const char *msg, u32 accent, u32 dur_ms) {
    if (dur_ms < 500u)  dur_ms = 500u;
    if (dur_ms > 4000u) dur_ms = 4000u;
    u32 i = 0u;
    while (i < 35u && msg[i] != '\0') {
        d->toast_text[i] = msg[i];
        i++;
    }
    d->toast_text[i] = '\0';
    d->toast_accent  = accent;
    d->toast_dur_ms  = dur_ms;
    u32 seq = __atomic_load_n(&d->toast_seq, __ATOMIC_RELAXED) + 1u;
    __atomic_store_n(&d->toast_seq, seq, __ATOMIC_RELEASE);
    request_appfw_redraw();
}

static u32 cl_effective_slot(u32 cl_val, u32 base_look) {
    if (cl_val == 4u || cl_val == 5u || cl_val == 6u || cl_val == 7u ||
        cl_val == 17u || cl_val == 18u) {
        return cl_val;
    }
    if (cl_val >= 10u && cl_val <= 15u) {
        if (base_look == 10u) return 17u;
        if (base_look == 11u) return 18u;
        if (base_look == 4u || base_look == 5u || base_look == 6u || base_look == 7u) {
            return base_look;
        }
    }
    return 0xFFu;
}

static const char *film_active_stock_toast(u32 roll, u32 eff_slot) {
    static const char names[2][6][26] = {
        { /* Roll 1: Fuji / Ricoh 6 */
            "FUJI CLASSIC CHROME OK",
            "FUJI CLASSIC NEG OK",
            "FUJI REALA ACE OK",
            "FUJI NOSTALGIC NEG OK",
            "FUJI VELVIA 50 OK",
            "RICOH POSITIVE OK",
        },
        { /* Roll 2: Kodak / Cine 6 */
            "KODAK PORTRA 400 OK",
            "KODAK GOLD 200 OK",
            "KODACHROME 64 OK",
            "CINESTILL 800T OK",
            "KODAK EKTAR 100 OK",
            "AEROCOLOR 2460 OK",
        },
    };
    if (roll != 1u && roll != 2u) return 0;
    u32 idx = 99u;
    if (eff_slot == 4u)       idx = 0u;
    else if (eff_slot == 5u)  idx = 1u;
    else if (eff_slot == 17u) idx = 2u;
    else if (eff_slot == 18u) idx = 3u;
    else if (eff_slot == 6u)  idx = 4u;
    else if (eff_slot == 7u)  idx = 5u;
    return (idx < 6u) ? names[roll - 1u][idx] : 0;
}

/* Synchronous live-silicon ISP reload + smart 60 fps OSD Toast feedback (0 NVRAM writes!):
 *   1. Detects Log Shooting (Movie 0x7e6e478 / Stills 0x7e6e4e0) & Picture Profile inhibit (0x7e705b4).
 *   2. When Log/PP are OFF and the active Creative Look (or Custom Look base) is one of the 6 Film Roll
 *      slots (VV2/FL/FL2/FL3/IN/SH), sends synchronous Cetus IPC PID 0x402f (ST=0 -> 80ms -> cur_cl)
 *      directly to cpapp 0x00356484 -> *(0x0165a720 + 0x964), forcing cpapp 0x0023ffc8 dirty flag = 1
 *      and instant live GamTblData + CC1 + BLK13 reload in BOTH Stills AND Movie!
 *   3. Emits a clear #289 toast explaining active stock OR exactly why live look didn't change
 *      (TURN LOG OFF FOR ROLLS / TURN PIC PROF OFF FOR ROLLS / PICK FL/VV2/IN/SH). */
__attribute__((noinline)) static void refresh_live_isp_and_toast(u32 target, u32 sm, u32 ok, u32 err) {
    volatile struct data *d = DATA();
    if (!ok) {
        if (err == FILM_ERR_RECORDING) {
            film_emit_toast(d, "STOP REC TO SWITCH ROLL", FILM_ACCENT_WARN, 2500u);
        } else if (err == FILM_ERR_BADMODE) {
            film_emit_toast(d, "SWITCH IN STILLS OR MOVIE", FILM_ACCENT_WARN, 2500u);
        } else if (err == FILM_ERR_PREFLIGHT) {
            u32 diag = d->rec_raw;
            char msg[24];
            static const char hx[] = "0123456789ABCDEF";
            msg[0]  = 'R'; msg[1]  = 'O'; msg[2]  = 'L'; msg[3]  = 'L';
            msg[4]  = ' '; msg[5]  = 'E'; msg[6]  = 'R'; msg[7]  = 'R';
            msg[8]  = ' '; msg[9]  = 'R';
            msg[10] = hx[(diag >> 24) & 0xfu];
            msg[11] = '+';
            msg[12] = hx[(diag >> 20) & 0xfu];
            msg[13] = hx[(diag >> 16) & 0xfu];
            msg[14] = hx[(diag >> 12) & 0xfu];
            msg[15] = '=';
            msg[16] = hx[(diag >> 4)  & 0xfu];
            msg[17] = hx[ diag        & 0xfu];
            msg[18] = '\0';
            film_emit_toast(d, msg, FILM_ACCENT_WARN, 3500u);
        } else {
            film_emit_toast(d, "FILM ROLL SWITCH FAILED", FILM_ACCENT_WARN, 2500u);
        }
        return;
    }

    u32 log_on = read_log_on(sm);
    u32 cur_cl = 0xFFu, base_look = 0u, cl_inh = 1u;
    read_cl_state(&cur_cl, &base_look, &cl_inh);
    d->last_cl_val = cur_cl;
    d->last_log_on = log_on;

    u32 eff_slot = cl_effective_slot(cur_cl, base_look);
    int is_roll_slot = (eff_slot != 0xFFu);

    /* Wave 15.3 Zero-Friction Auto-Activate (0 NVRAM writes!):
     *   - Selecting Roll 1 (Fuji/Ricoh 6) or Roll 2 (Kodak/Cine 6) while on an unswapped stock slot
     *     (e.g. default ST=0, PT, NT, VV, BW, SE) automatically activates FL(5) (Classic Neg / Gold 200)
     *     in volatile RAM + live PID 0x402f so Video & Stills transform IMMEDIATELY on the first click!
     *   - Returning to Roll 0 (Stock Sony) restores the user's saved slot (e.g. ST) if still on FL(5). */
    if (!log_on && cl_inh == 0u) {
        if ((target == 1u || target == 2u) && !is_roll_slot && cur_cl <= 18u && cur_cl != 16u) {
            if (write_cl_ram_volatile(5u, cur_cl)) {
                if (d->auto_saved_valid == 0u) {
                    d->auto_saved_cl    = cur_cl;
                    d->auto_saved_valid = 1u;
                }
                cur_cl       = 5u;
                base_look    = 5u;
                eff_slot     = 5u;
                is_roll_slot = 1;
                d->last_cl_val = 5u;
            }
        } else if (target == 0u && d->auto_saved_valid != 0u) {
            u32 saved = d->auto_saved_cl;
            d->auto_saved_valid = 0u;
            /* Wave 25 [P2-04]: Restore user's original Creative Look whenever cur_cl is ANY of the
             * 6 Film Roll slots (VV2=4, FL=5, IN=6, SH=7, FL2=17, FL3=18) — not just FL(5)! */
            int cur_is_roll_slot = ((cur_cl >= 4u && cur_cl <= 7u) || cur_cl == 17u || cur_cl == 18u);
            if (cur_is_roll_slot && saved <= 18u && saved != 16u && write_cl_ram_volatile(saved, cur_cl)) {
                cur_cl       = saved;
                base_look    = (saved <= 9u) ? saved : 0u;
                eff_slot     = cl_effective_slot(cur_cl, base_look);
                is_roll_slot = (eff_slot != 0xFFu);
                d->last_cl_val = cur_cl;
                /* Push restored slot (e.g. ST=0) straight to cpapp ISP with real seq_hdr + PID 0x40f3 (flg=0)! */
                if (!is_roll_slot) {
                    u32 s0 = alloc_ipc_seq_hdr();
                    (void)hw_ipc_402f(s0, cur_cl, base_look);
                    (void)hw_ipc_40f3(alloc_ipc_seq_hdr(), read_cl_contrast_byte(cur_cl));
                }
            }
        }
    }

    /* Wave 19 LiveView & Movie ISP Reload (0 NVRAM writes!):
     *   1. Direct CP RAM cache invalidation already ran inside do_switch_inner() for BOTH ColorSwitch
     *      (0x02006b54..55 -> 0xFF,0xFF) and GamLive (0x0206e5a0 -> 0xFE), forcing CC1 + BLK13 + Gamma
     *      to reload on the very next LiveView AND Movie Recording frame with zero flicker!
     *   2. Push real-seq_hdr PID 0x402f + flg=0 PID 0x40f3 (-> cpapp 0x00996fec -> *(0x01b16058)=1).
     *      If direct CP cache invalidation was skipped by structural guard (mask != 3u), fall back to
     *      the ST -> 80ms -> cur_cl bounce with real seq_hdr + PID 0x40f3. */
    if (!log_on && cl_inh == 0u && cur_cl <= 18u && cur_cl != 16u && is_roll_slot) {
        u8 ctr = read_cl_contrast_byte(cur_cl);
        if ((d->cp_cache_inv_mask & 3u) != 3u) {
            if (hw_ipc_402f(alloc_ipc_seq_hdr(), 0u, 0u)) {
                (void)hw_ipc_40f3(alloc_ipc_seq_hdr(), read_cl_contrast_byte(0u));
                sleep_ms(80L);
            }
        }
        if (hw_ipc_402f(alloc_ipc_seq_hdr(), cur_cl, base_look)) {
            (void)hw_ipc_40f3(alloc_ipc_seq_hdr(), ctr);
        }
    }
    if (cl_inh == 0u) {
        notify_ui_prop_066b();
    }

    if (log_on) {
        film_emit_toast(d, "TURN LOG OFF FOR ROLLS", FILM_ACCENT_WARN, 3000u);
    } else if (cl_inh != 0u) {
        film_emit_toast(d, "TURN PIC PROF OFF FOR ROLLS", FILM_ACCENT_WARN, 3000u);
    } else if (target == 0u) {
        film_emit_toast(d, "STOCK SONY RESTORED", FILM_ACCENT_GOLD, 2000u);
    } else if (!is_roll_slot) {
        if (target == 1u) {
            film_emit_toast(d, "FUJI 6 OK * PICK FL/VV2/IN/SH", FILM_ACCENT_TEAL, 2800u);
        } else {
            film_emit_toast(d, "KODAK 6 OK * PICK FL/VV2/IN/SH", FILM_ACCENT_GOLD, 2800u);
        }
    } else {
        const char *msg = film_active_stock_toast(target, eff_slot);
        u32 acc = (target == 1u) ? FILM_ACCENT_TEAL : FILM_ACCENT_GOLD;
        film_emit_toast(d, msg ? msg : (target == 1u ? "FUJI / RICOH 6 OK" : "KODAK / CINE 6 OK"), acc, 2200u);
    }
}

static void ensure_labels(void) {
    volatile struct data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 r = label_init_once();
    __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
}

/* ------------------------------------------------------------------ Transactional Pre-Flight, Apply & Rollback Engine */

static u32 first_diff_off(const u8 *a, const u8 *b, u32 n) {
    for (u32 i = 0u; i < n; i++) {
        if (a[i] != b[i]) return i;
    }
    return n;
}

#ifndef HOST_TEST
__attribute__((noinline)) static u64 alloc_orig_snap(void) {
    /* 8 KB private anonymous volatile RAM snapshot page (0 NAND, 0 NVRAM, lost cleanly on cold boot) */
    long m = sc6(222, 0, 8192L, 3L /* PROT_READ|PROT_WRITE */, 0x22L /* MAP_PRIVATE|MAP_ANONYMOUS */, -1L, 0L);
    if ((m & 0xfffL) == 0 && (u64)m < 0xfffffffffffff000UL && m != 0L) {
        return (u64)m;
    }
    return 0UL;
}
#else
static u8 g_host_orig_snap[8192];
static u64 alloc_orig_snap(void) {
    return (u64)(uintptr_t)g_host_orig_snap;
}
#endif

static int pp_bank_struct_ok(u32 reg_id, const u8 *buf) {
    u32 nbanks = (reg_id == 6u) ? 8u : ((reg_id == 7u) ? 4u : 4u);
    u32 stride = (reg_id == 6u || reg_id == 7u) ? 64u : 768u;
    u32 ncoeff = (reg_id == 6u || reg_id == 7u) ? 24u : 288u;
    for (u32 b = 0u; b < nbanks; b++) {
        const u8 *bk = buf + b * stride;
        for (u32 i = 0u; i < ncoeff; i++) {
            s16 v = (s16)((u16)bk[2u * i] | ((u16)bk[2u * i + 1u] << 8));
            if (v < -4096 || v > 4096) return 0;
        }
        for (u32 t = 2u * ncoeff; t < stride; t++) {
            if (bk[t] != 0u) return 0;
        }
    }
    return 1;
}

static int gam_cave_struct_ok(const u8 *buf) {
    /* Verify all 6 x 0x240 B GamTblData records in 0x0179b100 match Film Rolls FL2/FL3 signature */
    static const u8 want_gid[6]  = { 5u, 5u, 15u, 6u, 6u, 16u };
    static const u8 want_kind[6] = { 5u, 6u,  6u, 5u, 6u,  6u };
    for (u32 i = 0u; i < 6u; i++) {
        const u8 *rec = buf + i * 0x240u;
        if (rec[0x218u] != 0x10u || rec[0x219u] != 0x00u || rec[0x21au] != 0x01u) return 0;
        if (rec[0x21bu] != want_gid[i] || rec[0x21cu] != want_kind[i]) return 0;
        u32 foot = (u32)rec[0x23cu] | ((u32)rec[0x23du] << 8) | ((u32)rec[0x23eu] << 16) | ((u32)rec[0x23fu] << 24);
        if (foot != 2u) return 0;
    }
    return 1;
}

/* Write one cpapp region via 64B-aligned cache-line RMW + sen_control_cache_cp + full DMA readback verification! */
static void film_build_region_ex(u32 roll, u32 reg_id, u32 pp_zero_origin, u8 *out) {
    if (roll == 0u && (reg_id == 6u || reg_id == 10u || reg_id == 11u)) {
        volatile struct data *d = DATA();
        if (d->orig_snap_valid != 0u && d->orig_snap_va != 0UL) {
            const u8 *snap = (const u8 *)d->orig_snap_va;
            u32 off = (reg_id == 6u) ? 0u : ((reg_id == 10u) ? 512u : 3584u);
            u32 len = FILM_REGIONS[reg_id].byte_len;
            for (u32 i = 0u; i < len; i++) out[i] = snap[off + i];
            return;
        }
        if (pp_zero_origin != 0u) {
            zero_bytes(out, FILM_REGIONS[reg_id].byte_len);
            return;
        }
    }
    film_build_region(roll, reg_id, out);
}

__attribute__((noinline)) static int write_and_verify_region(struct film_io *io, u32 roll, u32 reg_id, u32 pp_zero_origin, u8 *want_buf) {
    u64 addr = (u64)FILM_REGIONS[reg_id].cp_addr;
    u32 len  = FILM_REGIONS[reg_id].byte_len;
    u8 *at = 0;
    if (!cp_read_lines(io, addr, len, &at)) return 0;
    film_build_region_ex(roll, reg_id, pp_zero_origin, want_buf);
    for (u32 i = 0u; i < len; i++) at[i] = want_buf[i];
    if (!cp_write_lines(io, addr, len)) return 0;
    u8 *back = 0;
    if (!cp_read_lines(io, addr, len, &back)) return 0;
    return first_diff_off(back, want_buf, len) == len;
}

/* Wave 19: Structurally-guarded CP RAM LiveView & Movie ISP cache invalidation (0 cpapp .text patches!).
 *   - ColorSwitch (0x0023ffb8..ffe6): *(u8*)0x02006b54..55 = {0xFF, 0xFF} -> forces [ip,#7]=1 -> reloads CC1 & BLK13!
 *   - GamLive (0x00ad4f8c -> 0x00ad6990 -> 0x00ad50cc): *(u32*)0x0206e5a0 = 0xFE -> forces GamDirty=1 -> reloads GamTblData!
 *   Non-fatal: if either address fails its Sony domain range guard, it is left untouched and fallback IPC bounce handles it. */
__attribute__((noinline)) static u32 invalidate_cp_live_caches(struct film_io *io) {
    u32 mask = 0u;
    u8 *at = 0;

    /* 1. ColorSwitch persistent cache [0x02006b30 + 0x24..0x25] = 0x02006b54..0x02006b55 */
    if (cp_read_lines(io, FILM_CP_CSW_CACHE, 2u, &at)) {
        u8 cur_tbl = at[0];
        if (cur_tbl <= 0x36u || cur_tbl == 0xFFu) {
            at[0] = 0xFFu;
            at[1] = 0xFFu;
            if (cp_write_lines(io, FILM_CP_CSW_CACHE, 2u)) {
                u8 *back = 0;
                if (cp_read_lines(io, FILM_CP_CSW_CACHE, 2u, &back) &&
                    back[0] == 0xFFu && back[1] == 0xFFu) {
                    mask |= 1u;
                }
            }
        }
    }

    /* 2. GamLive persistent cached PROCOLOR_MODE @ 0x0206e5a0 (NEVER touch 0x01b1dbd7 debug linear override!) */
    if (cp_read_lines(io, FILM_CP_GAM_CACHE, 4u, &at)) {
        u32 cur_pm = (u32)at[0] | ((u32)at[1] << 8) | ((u32)at[2] << 16) | ((u32)at[3] << 24);
        if (cur_pm <= 0x25u || cur_pm == 0xFFu || cur_pm == 0xFEu) {
            put_le32(at, 0x000000FEu);
            if (cp_write_lines(io, FILM_CP_GAM_CACHE, 4u)) {
                u8 *back = 0;
                if (cp_read_lines(io, FILM_CP_GAM_CACHE, 4u, &back) &&
                    back[0] == 0xFEu && back[1] == 0u && back[2] == 0u && back[3] == 0u) {
                    mask |= 2u;
                }
            }
        }
    }

    DATA()->cp_cache_inv_mask = mask;
    return mask;
}

static int film_region_ptr(struct film_io *io, u32 reg_id, u8 **out_at) {
    if (io->bulk_ready) {
        for (u32 c = 0u; c < FILM_NCLUSTERS; c++) {
            if (reg_id >= FILM_CLUSTERS[c].first_reg && reg_id <= FILM_CLUSTERS[c].last_reg) {
                *out_at = io->buf + FILM_CLUSTERS[c].buf_off +
                          (FILM_REGIONS[reg_id].cp_addr - FILM_CLUSTERS[c].cp_base);
                return 1;
            }
        }
        return 0;
    }
    return cp_read_lines(io, (u64)FILM_REGIONS[reg_id].cp_addr, FILM_REGIONS[reg_id].byte_len, out_at);
}

__attribute__((noinline)) static u32 do_switch_inner(struct film_io *io, u32 target, u32 *out_err) {
    volatile struct data *d = DATA();
    u8 exp_buf[3456];

    /* 1. Verify appFw FL2/FL3 runtime gate word holds either stock or active sentinel */
    u32 gate_now = 0u;
    if (!read_fl23_gate(&gate_now)) {
        *out_err = FILM_ERR_GATE_PRE;
        return 0u;
    }
    if (gate_now != APPFW_FL23_GATE_STOCK && gate_now != APPFW_FL23_GATE_ACTIVE) {
        *out_err = FILM_ERR_GATE_PRE;
        return 0u;
    }

    /* 1b. Wave 26 [P2-04] 61,440 B Bulk DMM Preload: read all 4 strictly-in-table clusters (32,768 B total)
     *     in 4 DMA transfers so ALL preflight passes run from RAM with 0 extra DMAs! If >4 KB DMA is refused
     *     (e.g. 4 KB stub harness), cleanly downgrade to 4,096 B per-region fallback with 0 lost functionality. */
    io->bulk_ready = 0u;
    if (io->dmm_size >= FILM_DMM_FAST_SIZE) {
        int preload_ok = 1;
        for (u32 c = 0u; c < FILM_NCLUSTERS; c++) {
            if (!cp_read_at(io, FILM_CLUSTERS[c].buf_off, (u64)FILM_CLUSTERS[c].cp_base, FILM_CLUSTERS[c].byte_len)) {
                preload_ok = 0;
                break;
            }
        }
        if (preload_ok) {
            io->bulk_ready = 1u;
            d->dmm_bulk_ok++;
        } else {
            io->dmm_size = FILM_DMM_FALLBACK_SIZE;
            d->dmm_fb_ok++;
        }
    } else {
        d->dmm_fb_ok++;
    }

    /* 2. Full 14-region cpapp pre-flight byte verification (Wave 15.5 split-origin aware!):
     *    Verify regions 0..3 (cpapp-b.bin Gamma/GamDir) -> `src_gam` in {0,1,2} AND
     *    regions 4..13 (BK4 CC1/BLK13) -> `src_pp` in {0,1,2} independently so if BK4 persisted
     *    a prior Roll 1/2 across power-off while cpapp-b.bin rebooted to Stock (e.g. 0x01794db3==0x16),
     *    every single one of all 14 regions is STILL verified 100% bit-for-bit, switching works cleanly,
     *    and selecting Roll 0 (Stock Sony) cleanly restores ALL 14 regions back to exact factory stock! */
    u32 pp_zero = d->pp_zero_origin;
    u32 hint = __atomic_load_n(&d->cur_roll, __ATOMIC_ACQUIRE);
    if (hint >= FILM_NCHOICES) hint = 0u;

    u32 src_gam = FILM_NONE;
    u32 src_pp  = FILM_NONE;
    u32 preflight_diag = 0u;

    for (u32 pass = 0u; pass < FILM_NCHOICES; pass++) {
        u32 cand = (pass == 0u) ? hint : ((pass == 1u) ? ((hint + 1u) % 3u) : ((hint + 2u) % 3u));
        int gam_ok = 1;
        for (u32 r = 0u; r < 4u; r++) {
            u8 *at = 0;
            u32 rlen = FILM_REGIONS[r].byte_len;
            if (!film_region_ptr(io, r, &at)) {
                *out_err = FILM_ERR_DMA_READ;
                return 0u;
            }
            film_build_region_ex(cand, r, pp_zero, exp_buf);
            u32 diff_off = first_diff_off(at, exp_buf, rlen);
            if (diff_off != rlen) {
                if (pass == 0u && preflight_diag == 0u) {
                    u32 flg = ((cand & 3u) << 2) | ((pp_zero & 1u) << 1) | ((exp_buf[diff_off] != 0u) ? 1u : 0u);
                    preflight_diag = 0xe0000000u | ((r & 0xfu) << 24) | ((diff_off & 0xfffu) << 12) |
                                     ((flg & 0xfu) << 8) | (u32)at[diff_off];
                }
                gam_ok = 0;
                break;
            }
        }
        if (gam_ok) {
            src_gam = cand;
            break;
        }
    }

    if (src_gam < FILM_NCHOICES) {
        for (u32 pass = 0u; pass < FILM_NCHOICES; pass++) {
            u32 cand = (pass == 0u) ? src_gam : ((pass == 1u) ? ((src_gam + 1u) % 3u) : ((src_gam + 2u) % 3u));
            int pp_ok = 1;
            for (u32 r = 4u; r < FILM_NREGIONS; r++) {
                u8 *at = 0;
                u32 rlen = FILM_REGIONS[r].byte_len;
                if (!film_region_ptr(io, r, &at)) {
                    *out_err = FILM_ERR_DMA_READ;
                    return 0u;
                }
                film_build_region_ex(cand, r, pp_zero, exp_buf);
                u32 diff_off = first_diff_off(at, exp_buf, rlen);
                if (diff_off != rlen) {
                    if (pass == 0u && preflight_diag == 0u) {
                        u32 flg = ((cand & 3u) << 2) | ((pp_zero & 1u) << 1) | ((exp_buf[diff_off] != 0u) ? 1u : 0u);
                        preflight_diag = 0xe0000000u | ((r & 0xfu) << 24) | ((diff_off & 0xfffu) << 12) |
                                         ((flg & 0xfu) << 8) | (u32)at[diff_off];
                    }
                    pp_ok = 0;
                    break;
                }
            }
            if (pp_ok) {
                src_pp = cand;
                break;
            }
        }
    }

    if (src_gam == 0u && src_pp >= FILM_NCHOICES && pp_zero == 0u && gate_now == APPFW_FL23_GATE_STOCK) {
        int all_zero_pp_stock = 1;
        for (u32 r = 4u; r < FILM_NREGIONS; r++) {
            u8 *at = 0;
            u32 rlen = FILM_REGIONS[r].byte_len;
            if (!film_region_ptr(io, r, &at)) {
                *out_err = FILM_ERR_DMA_READ;
                return 0u;
            }
            film_build_region_ex(0u, r, 1u, exp_buf);
            if (first_diff_off(at, exp_buf, rlen) != rlen) {
                all_zero_pp_stock = 0;
                break;
            }
        }
        if (all_zero_pp_stock) {
            pp_zero = 1u;
            d->pp_zero_origin = 1u;
            src_pp = 0u;
        }
    }

    if (src_gam == 0u && src_pp >= FILM_NCHOICES && d->orig_snap_valid == 0u && gate_now == APPFW_FL23_GATE_STOCK) {
        /* Wave 15.4 Live-Origin Snapshot Fallback:
         *   Verify ALL 7 PP zero-cave regions (4,5,7,8,9,12,13) bit-for-bit == 0,
         *   AND verify structural Sony CC1/BLK13 bank invariants (0-tails + Q10 s16 bounds) on reg 6, 10, 11. */
        int inv_ok = 1;
        for (u32 r = 4u; r < FILM_NREGIONS; r++) {
            u8 *at = 0;
            if (!film_region_ptr(io, r, &at)) {
                *out_err = FILM_ERR_DMA_READ;
                return 0u;
            }
            if (r == 6u || r == 10u || r == 11u) {
                if (!pp_bank_struct_ok(r, at)) {
                    inv_ok = 0;
                    break;
                }
            } else {
                u32 rlen = FILM_REGIONS[r].byte_len;
                film_build_region(0u, r, exp_buf);
                if (first_diff_off(at, exp_buf, rlen) != rlen) {
                    inv_ok = 0;
                    break;
                }
            }
        }
        if (inv_ok) {
            u64 snap_va = d->orig_snap_va ? d->orig_snap_va : alloc_orig_snap();
            if (snap_va != 0UL) {
                u8 *snap = (u8 *)snap_va;
                static const u32 snap_regs[3] = { 6u, 10u, 11u };
                static const u32 snap_offs[3] = { 0u, 512u, 3584u };
                for (u32 k = 0u; k < 3u; k++) {
                    u32 r = snap_regs[k];
                    u32 rlen = FILM_REGIONS[r].byte_len;
                    u8 *at = 0;
                    if (!film_region_ptr(io, r, &at)) {
                        *out_err = FILM_ERR_DMA_READ;
                        return 0u;
                    }
                    for (u32 i = 0u; i < rlen; i++) snap[snap_offs[k] + i] = at[i];
                }
                d->orig_snap_va    = snap_va;
                d->orig_snap_valid = 1u;
                d->rec_raw         = preflight_diag;
                src_pp             = 0u;
            }
        }
    }

    int prior_wave_pp = 0;
    if (src_gam < FILM_NCHOICES && src_pp >= FILM_NCHOICES) {
        /* Wave 15.6 Prior-Wave Persisted BK4 Recognizer:
         *   When Sony's BK4 shadow buffers (0x01793bb0/0x017960b0) persisted an earlier Wave's Film Roll
         *   (e.g. Wave 13 Roll 2 -> 0x01794db3=={22,24}, 0x0179b100==6 valid FL2/FL3 GamTblData records)
         *   whose calibrated CC1/BLK13 coefficients differ from the current build's Roll 1/2 tables,
         *   strictly verify ALL 10 PP regions' exact Film Rolls structural invariants (exact FL2/FL3 bank
         *   indices {22,24}/{23,25}, 0-padded CC1/BLK13 bank tails + Q10 bounds, and all 6 GamTblData
         *   headers/footers in 0x0179b100). If 100% verified, allow clean overwrite to target (or clean
         *   factory stock restore on Roll 0!) — ZERO foreign/corrupt bytes can pass this signature! */
        int pw_ok = 1;
        for (u32 r = 4u; r < FILM_NREGIONS; r++) {
            u8 *at = 0;
            if (!film_region_ptr(io, r, &at)) {
                *out_err = FILM_ERR_DMA_READ;
                return 0u;
            }
            if (r == 4u || r == 8u) {
                if (at[0] != 22u || at[1] != 24u) { pw_ok = 0; break; }
            } else if (r == 5u || r == 9u) {
                if (at[0] != 23u || at[1] != 25u) { pw_ok = 0; break; }
            } else if (r == 13u) {
                if (!gam_cave_struct_ok(at)) { pw_ok = 0; break; }
            } else {
                if (!pp_bank_struct_ok(r, at)) { pw_ok = 0; break; }
            }
        }
        if (pw_ok) {
            prior_wave_pp = 1;
            src_pp = 0u; /* Rollback restores clean factory Stock Sony CX89700_ALLLANG.bin */
            d->rec_raw = preflight_diag;
        }
    }

    if (src_gam >= FILM_NCHOICES || src_pp >= FILM_NCHOICES) {
        d->rec_raw = preflight_diag;
        *out_err = FILM_ERR_PREFLIGHT;
        return 0u;
    }

    u32 want_gate = (target == 0u) ? APPFW_FL23_GATE_STOCK : APPFW_FL23_GATE_ACTIVE;

    /* Idempotent fast path ONLY when BOTH gam (0..3) & pp (4..13) & gate already match target (never skip prior-wave!) */
    if (!prior_wave_pp && src_gam == target && src_pp == target && gate_now == want_gate) {
        (void)invalidate_cp_live_caches(io);
        __atomic_store_n(&d->cur_roll, target, __ATOMIC_RELEASE);
        (void)sync_cl_labels(target);
        *out_err = FILM_ERR_OK;
        return 1u;
    }

    /* 3. Safe ordering between appFw FL2/FL3 gate and cpapp gamma pointers:
     *    - When restoring Stock Sony (target == 0), disarm FL2/FL3 gate FIRST so appFw never emits PROCOLOR_MODE 6/7
     *      while gam[5,6,15,16] are being cleared to NULL.
     *    - When activating Roll A or Roll B (target in {1, 2}), populate all 14 cpapp regions FIRST and arm gate LAST! */
    int gate_disarmed_first = 0;
    if (target == 0u && gate_now != APPFW_FL23_GATE_STOCK) {
        if (!write_fl23_gate(APPFW_FL23_GATE_STOCK)) {
            *out_err = FILM_ERR_WRITE;
            return 0u;
        }
        gate_disarmed_first = 1;
    }

    if (io->bulk_ready) {
        /* Wave 26 [P2-04] Fast 4-cluster bulk write + verify + reverse-order cluster rollback! */
        u32 written_cl = 0u;
        int write_ok = 1;
        for (u32 c = 0u; c < FILM_NCLUSTERS; c++) {
            const struct film_cluster_desc *cl = &FILM_CLUSTERS[c];
            u8 *cbuf = io->buf + cl->buf_off;
            for (u32 r = cl->first_reg; r <= cl->last_reg; r++) {
                film_build_region_ex(target, r, pp_zero, exp_buf);
                u8 *dst = cbuf + (FILM_REGIONS[r].cp_addr - cl->cp_base);
                u32 rlen = FILM_REGIONS[r].byte_len;
                for (u32 i = 0u; i < rlen; i++) dst[i] = exp_buf[i];
            }
            written_cl = c + 1u;
            if (!cp_write_at(io, cl->buf_off, (u64)cl->cp_base, cl->byte_len) ||
                !cp_read_at(io, FILM_VERIFY_OFF, (u64)cl->cp_base, cl->byte_len) ||
                first_diff_off(io->buf + FILM_VERIFY_OFF, cbuf, cl->byte_len) != cl->byte_len) {
                write_ok = 0;
                break;
            }
        }
        if (write_ok && target != 0u && gate_now != want_gate) {
            if (!write_fl23_gate(want_gate)) write_ok = 0;
        }
        if (write_ok) {
            (void)invalidate_cp_live_caches(io);
            __atomic_store_n(&d->cur_roll, target, __ATOMIC_RELEASE);
            (void)sync_cl_labels(target);
            *out_err = FILM_ERR_OK;
            return 1u;
        }
        int rb_ok = 1;
        for (u32 k = written_cl; k > 0u; k--) {
            const struct film_cluster_desc *cl = &FILM_CLUSTERS[k - 1u];
            u8 *cbuf = io->buf + cl->buf_off;
            for (u32 r = cl->first_reg; r <= cl->last_reg; r++) {
                u32 orig_r = (r < 4u) ? src_gam : src_pp;
                film_build_region_ex(orig_r, r, pp_zero, exp_buf);
                u8 *dst = cbuf + (FILM_REGIONS[r].cp_addr - cl->cp_base);
                u32 rlen = FILM_REGIONS[r].byte_len;
                for (u32 i = 0u; i < rlen; i++) dst[i] = exp_buf[i];
            }
            if (!cp_write_at(io, cl->buf_off, (u64)cl->cp_base, cl->byte_len) ||
                !cp_read_at(io, FILM_VERIFY_OFF, (u64)cl->cp_base, cl->byte_len) ||
                first_diff_off(io->buf + FILM_VERIFY_OFF, cbuf, cl->byte_len) != cl->byte_len) {
                rb_ok = 0;
            }
        }
        if (gate_disarmed_first) {
            if (!write_fl23_gate(gate_now)) rb_ok = 0;
        }
        *out_err = rb_ok ? FILM_ERR_WRITE : FILM_ERR_ROLLBACK;
        return 0u;
    }

    /* 4,096 B Fallback: per-region RMW + readback + reverse-order rollback */
    u32 written = 0u;
    int write_ok = 1;
    for (u32 r = 0u; r < FILM_NREGIONS; r++) {
        written = r + 1u;
        if (!write_and_verify_region(io, target, r, pp_zero, exp_buf)) {
            write_ok = 0;
            break;
        }
    }

    if (write_ok && target != 0u && gate_now != want_gate) {
        if (!write_fl23_gate(want_gate)) {
            write_ok = 0;
        }
    }

    if (write_ok) {
        (void)invalidate_cp_live_caches(io);
        __atomic_store_n(&d->cur_roll, target, __ATOMIC_RELEASE);
        (void)sync_cl_labels(target);
        *out_err = FILM_ERR_OK;
        return 1u;
    }

    /* 4. Strict reverse-order atomic rollback to (src_gam / src_pp) + gate_now! */
    int rb_ok = 1;
    for (u32 k = written; k > 0u; k--) {
        u32 r_idx = k - 1u;
        u32 orig_r = (r_idx < 4u) ? src_gam : src_pp;
        if (!write_and_verify_region(io, orig_r, r_idx, pp_zero, exp_buf)) {
            rb_ok = 0;
        }
    }
    if (gate_disarmed_first) {
        if (!write_fl23_gate(gate_now)) rb_ok = 0;
    }
    *out_err = rb_ok ? FILM_ERR_WRITE : FILM_ERR_ROLLBACK;
    return 0u;
}

#ifndef HOST_TEST
__attribute__((noinline)) static u32 run_with_io(u32 target, u32 *out_err) {
    static const char s_alloc[]  = "_Z9dmm_allocjPj";
    static const char s_free[]   = "_Z8dmm_freej";
    static const char s_xfer[]   = "sen_dma_transfer";
    static const char s_ccache[] = "_Z20sen_control_cache_cpimj";
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";

    volatile struct data *d = DATA();
    *out_err = FILM_ERR_OK;

    alloc_t  alloc = 0;
    free_t   dfree = 0;
    xfer_t   xfer  = 0;
    ccache_t cc    = 0;
    u64 sc_base = find_libsencore_base();
    if (sc_base) {
        if (prologue_ok(sc_base, LIBSC_ALLOC,  G_SC_ALLOC))  alloc = (alloc_t)(sc_base + LIBSC_ALLOC);
        if (prologue_ok(sc_base, LIBSC_FREE,   G_SC_FREE))   dfree = (free_t)(sc_base + LIBSC_FREE);
        if (prologue_ok(sc_base, LIBSC_XFER,   G_SC_XFER))   xfer  = (xfer_t)(sc_base + LIBSC_XFER);
        if (prologue_ok(sc_base, LIBSC_CCACHE, G_SC_CCACHE)) cc    = (ccache_t)(sc_base + LIBSC_CCACHE);
    }
    if (!alloc || !dfree || !xfer || !cc) {
        dlsym_t dl = FN(dlsym_t, APPFW_DLSYM);
        if (!alloc) alloc = (alloc_t)dl(0, s_alloc);
        if (!dfree) dfree = (free_t)dl(0, s_free);
        if (!xfer)  xfer  = (xfer_t)dl(0, s_xfer);
        if (!cc)    cc    = (ccache_t)dl(0, s_ccache);
    }
    if (!alloc || !dfree || !xfer || !cc) {
        *out_err = FILM_ERR_DLSYM;
        return 0u;
    }

    int sdy_tok = scope_dmm_yield_acquire(H.base);

    u32 handle = 0u;
    u64 phys = 0UL;
    u32 dmm_sz = 0u;
    for (u32 attempt = 0u; attempt <= FILM_DMM_MAX_RETRIES; attempt++) {
        handle = 0u;
        phys = alloc(FILM_DMM_FAST_SIZE, &handle);
        if (phys) { dmm_sz = FILM_DMM_FAST_SIZE; break; }
        handle = 0u;
        phys = alloc(FILM_DMM_FALLBACK_SIZE, &handle);
        if (phys) { dmm_sz = FILM_DMM_FALLBACK_SIZE; break; }
        if (attempt < FILM_DMM_MAX_RETRIES) {
            d->dmm_retry++;
            sleep_20ms();
        }
    }
    if (!phys) {
        if (sdy_tok) scope_dmm_yield_release(H.base);
        d->dmm_fail++;
        *out_err = FILM_ERR_ALLOC;
        return 0u;
    }

    u32 res = 0u;
    if (!(phys & 0x3fUL) && phys >= 0x400000000UL && phys + (u64)dmm_sz <= 0x500000000UL) {
        long fd_sync = sc3(56, -100, (long)s_mem, 2 | 0x101000); /* O_RDWR | O_SYNC */
        if (fd_sync >= 0) {
            u64 lead = phys & 0xfffUL;
            u64 maplen = (lead + (u64)dmm_sz + 0xfffUL) & ~0xfffUL;
            long m_dma = sc6(222, 0, (long)maplen, 3, 1, fd_sync, (long)(phys - lead));
            if ((m_dma & 0xfffL) == 0 && (u64)m_dma < 0xfffffffffffff000UL) {
                struct film_io io;
                io.xfer       = xfer;
                io.ccache     = cc;
                io.phys       = phys;
                io.buf        = (u8 *)(m_dma + (long)lead);
                io.dmm_size   = dmm_sz;
                io.bulk_ready = 0u;
                res = do_switch_inner(&io, target, out_err);
                sc2(215, m_dma, (long)maplen);
            } else {
                *out_err = FILM_ERR_DEVMEM;
            }
            sc1(57, fd_sync);
        } else {
            *out_err = FILM_ERR_DEVMEM;
        }
    } else {
        d->dmm_fail++;
        *out_err = FILM_ERR_ALLOC;
    }
    dfree(handle);
    if (sdy_tok) scope_dmm_yield_release(H.base);
    return res;
}
#else
static u8 g_host_dmm_buf[FILM_DMM_FAST_SIZE];
static u32 run_with_io(u32 target, u32 *out_err) {
    volatile struct data *d = DATA();
    *out_err = FILM_ERR_OK;
    int sdy_tok = scope_dmm_yield_acquire(0x100000ULL);
    struct film_io io;
    io.buf        = g_host_dmm_buf;
    io.dmm_size   = 0u;
    io.bulk_ready = 0u;
    int got_dmm = 0;
    for (u32 attempt = 0u; attempt <= FILM_DMM_MAX_RETRIES; attempt++) {
        if (host_dmm_alloc(FILM_DMM_FAST_SIZE) == 0) {
            io.dmm_size = FILM_DMM_FAST_SIZE;
            got_dmm = 1;
            break;
        }
        if (host_dmm_alloc(FILM_DMM_FALLBACK_SIZE) == 0) {
            io.dmm_size = FILM_DMM_FALLBACK_SIZE;
            got_dmm = 1;
            break;
        }
        if (attempt < FILM_DMM_MAX_RETRIES) {
            d->dmm_retry++;
            host_sleep_retry();
        }
    }
    if (!got_dmm) {
        if (sdy_tok) scope_dmm_yield_release(0x100000ULL);
        d->dmm_fail++;
        *out_err = FILM_ERR_ALLOC;
        return 0u;
    }
    u32 r = do_switch_inner(&io, target, out_err);
    host_dmm_free();
    if (sdy_tok) scope_dmm_yield_release(0x100000ULL);
    return r;
}
#endif

/* ------------------------------------------------------------------ 5 Sony appFw Menu Entrypoints */

static int shooting_mode_ok(u32 sm) {
    return (sm == 2u || sm == 3u); /* Stills (2) & Movie/S&Q (3); Playback (4) / USB refused */
}

/* leaf +0x70 & donor row 1535 +0x58: 1u = visible in Stills & Movie */
u32 film_cond(void) {
    ensure_labels();
    return 1u;
}

/* Pinned at pb_block + 0x40 (.text.1avail) so peer lock-free discovery (fn_va & ~0xfff) always hits page 0! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#else
__attribute__((used))
#endif
u32 film_avail(void) {
    ensure_labels();
    u32 sm  = read_sysmode();
    u32 rec = read_rec_status();
    return (shooting_mode_ok(sm) && rec == 0u) ? 0u : 1u;
}

/* leaf +0x78: 100% lock-free RAM-only getter (0 DMM allocs, 0 DMA transfers, 0 /dev/mem opens!) */
u32 film_get(void) {
    volatile struct data *d = DATA();
    ensure_labels();
    u32 s = d->staged;
    d->gets++;
    if (s) return s - 1u;
    u32 now = __atomic_load_n(&d->cur_roll, __ATOMIC_ACQUIRE);
    if (now >= FILM_NCHOICES) now = 0u;
    d->last = now;
    return now;
}

/* leaf +0x80: stage browsed choice (0..2) */
void film_set(u32 raw) {
    ensure_labels();
    if (raw < FILM_NCHOICES) DATA()->staged = raw + 1u;
}

/* leaf +0x88: confirm alias (1534->0 Stock, 1535->1 Roll A, 1536->2 Roll B) -> serialized transactional ISP switch! */
u32 film_commit(u32 alias) {
    volatile struct data *d = DATA();
    ensure_labels();

    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) {
        d->busy_skip++;
        return 0u;
    }

    u32 target = FILM_NONE;
    for (u32 k = 0u; k < FILM_NCHOICES; k++) {
        if (FILM_ALIASES[k] == alias) target = k;
    }

    u32 sm  = read_sysmode();
    u32 rec = read_rec_status();
    d->staged      = 0u;
    d->commits++;
    d->last_sm     = sm;
    d->rec_raw     = rec;
    d->last_alias  = alias;
    d->last_target = target;

    u32 ok  = 0u;
    u32 err = FILM_ERR_OK;
    if (target >= FILM_NCHOICES) {
        err = FILM_ERR_BADARG;
    } else if (!shooting_mode_ok(sm)) {
        err = FILM_ERR_BADMODE;
    } else if (rec != 0u) {
        err = FILM_ERR_RECORDING;
    } else {
        ok = run_with_io(target, &err);
    }

    d->err = err;
    if (ok) {
        d->last = target;
        d->ok_cnt++;
    } else {
        d->fail_cnt++;
    }

    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    refresh_live_isp_and_toast(target, sm, ok, err);
    return ok;
}
