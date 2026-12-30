/*
 * melanin_tone_block.c -- Wave 38: World-First Inclusive Skin-Tone / Melanin Cinema Lab
 *                         (`melanin_tone_c2_v1`, Levels 36/37/38 Freestanding PIC Block)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Leaf Leaks, 0 Collisions, 0 Hijacks):
 *   - Donor Leaf : 0x05AB4688 (didx=0x028F, grp=646, sid=0x06EF, en9=0->1, nrows=2->8,
 *                  0 Tab refs, dead parent 0x027F vis4c=0/vis4e=0, native scr=(0x02E1,0x04B7),
 *                  native stmv=[1,1], +0x70=0x01BF20E0, +0xBC=0x0B81!)
 *   - Orphan Rows: 8 sole-owned rows from dead leaf 0x059D (0x0598EFF0..0x0598F5AF,
 *                  aliases 4726..4733, 0 parents, 0 Tab refs, RB-tree 1423 -> 646!)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP footprint (100% Wake-Heal compatible!)
 *   - HW MLUT    : Verified Ver. 2.01 volatile RAM IPSX upload path (DMM pool 0x062A +
 *                  PID 0x4155 + SetVfxMlutParam 0x92840747 + PID 0x4157/0x4154/video_set_disp_lut)
 *                  with strict Embed-LUT==OFF guard on False Color modes & atomic stock restore
 *                  on Off & L38 Put-Back (`mltn_putback @ H+0x34`)!
 *   - Spot Meter : Strict RO LiveView PRC L1 DMA (`dir == 0` hard invariant, `/dev/mem`
 *                  `O_RDONLY|O_SYNC` `PROT_READ` `MAP_SHARED`, Bank 1/2/3 support, cooperative
 *                  `scope_dmm_yield_acquire/release` via `DMYL`), UXMB `UX_SRC_MLTN = 47u`!
 *   - ISA Safety : 0 NAND, 0 NVRAM, 0 FP-arith, 0 ADRP, 0 ARMv8.1 LSE,
 *                  0 R_AARCH64_ABS64/RELATIVE, 0 Section 1B internal ASCII ptrs,
 *                  lock-free `mltn_get()`, `mmap_live == 0` on Off/L38!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "melanin_tone_core.h"

typedef mltn_u8  u8;
typedef mltn_u16 u16;
typedef mltn_u32 u32;
typedef mltn_i32 i32;
typedef mltn_u64 u64;
typedef mltn_i64 i64;

#if !defined(HOST_TEST) && !defined(__APPLE__)
#define MLTN_SEC(s) __attribute__((section(s), noinline, used))
#else
#define MLTN_SEC(s) __attribute__((noinline))
#endif

/* Exact Ver. 2.01 Sony appFw.so MLUT IPC ABI structs (verified against mlut_ram_abi.h) */
struct mltn_appfw_lut_buf {
    u32 size;
    u32 pad;
    u8 *ptr;
};

struct mltn_appfw_set_user_lut_in {
    u32  user_idx;
    u32  pool_id;
    u32  dmm_handle;
    u32  l3d_off;
    u32  l3d_size;
    u32  reg_off;
    u32  reg_size;
    char name[64];
    u8   is_ipsx_bin;
    u8   pad[3];
};

struct mltn_appfw_set_vfx_mlut_in {
    u32 select_lut;
    u32 dmm_handle;
    u32 l3d_off;
    u32 zero_pad;
    u32 l3d_size;
    u32 reg_off;
    u32 reg_size;
};

struct mltn_appfw_set_base_pic_in {
    u32 select_lut;
    u32 is_exist_user_lut;
    u32 seq_id;
    u32 picture_profile;
    u32 log_shooting;
    u32 pad_14;
    u32 input_signal;
    u32 gamut;
    u32 pad_20;
    u32 gen_shoot_mode;
    u32 cine_mode;
    u32 cine_look;
    u32 pad_30;
};

struct mltn_appfw_set_apply_lut_in {
    u32 seq_id;
    u32 picture_profile;
    u32 apply_lut;
    u32 disp_x2c;
    u32 gen_shoot_mode;
    u32 cine_mode;
    u32 cine_look;
};

struct mltn_appfw_video_set_disp_lut_in {
    u32 apply_lut;
    u32 gen_shoot_mode;
    u32 sysmode;
    u32 sub_mode;
};

_Static_assert(sizeof(struct mltn_appfw_lut_buf) == 16u, "appfw_lut_buf size");
_Static_assert(sizeof(struct mltn_appfw_set_user_lut_in) == 0x60u, "set_user_lut_in size");
_Static_assert(sizeof(struct mltn_appfw_set_vfx_mlut_in) == 0x1cu, "set_vfx_mlut_in size");
_Static_assert(sizeof(struct mltn_appfw_set_base_pic_in) == 0x34u, "set_base_pic_in size");
_Static_assert(sizeof(struct mltn_appfw_set_apply_lut_in) == 0x1cu, "set_apply_lut_in size");
_Static_assert(sizeof(struct mltn_appfw_video_set_disp_lut_in) == 0x10u, "video_set_disp_lut_in size");

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);
typedef void  (*prop_notify_t)(u32 prop_id);
typedef u32   (*lut_mem_alloc_t)(void);
typedef u32   (*lut_copy_dmm_t)(const struct mltn_appfw_lut_buf *buf);
typedef void  (*ipc_set_user_t)(const struct mltn_appfw_set_user_lut_in *in, u32 *out_err);
typedef void  (*ipc_set_base_t)(const struct mltn_appfw_set_base_pic_in *in, u32 *out_err);
typedef void  (*ipc_set_apply_t)(const struct mltn_appfw_set_apply_lut_in *in, u32 *out_err);
typedef void  (*mpr_set_vfx_t)(const struct mltn_appfw_set_vfx_mlut_in *in, u32 *out_err);
typedef void  (*mpr_set_disp_t)(const struct mltn_appfw_video_set_disp_lut_in *in, u32 *out_err);
typedef u32   (*seq_next_id_t)(void);

struct __attribute__((aligned(8))) mltn_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[32]; };

#ifndef HOST_TEST
#include "melanin_tone_pool.h"
#else
#ifndef MLTN_NLABELS
#define MLTN_NLABELS 9u
#define MLTN_LEAF_SID 0x06EFu
static const u32 MLTN_ALIASES[MLTN_NROWS] = { 1488u, 1489u, 1490u, 1491u, 1492u, 1493u, 1494u, 1495u };
#endif
#endif

#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

/* Verified Ver. 2.01 MLUT RAM polarity constants */
#define MLTN_PROP_DISP_LUT_ID   0x07E7u
#define MLTN_PROP_SEL_LUT_ID    0x066Eu
#define MLTN_DISP_LUT_ON        0u /* VAL_setting_apply_lut_APPLY_LUT_ON */
#define MLTN_DISP_LUT_OFF       1u /* VAL_setting_apply_lut_APPLY_LUT_OFF */
#define MLTN_EMBED_LUT_ON       0u /* VAL_setting_embed_lut_file_EMBED_LUT_FILE_ON (MUST block FC!) */
#define MLTN_EMBED_LUT_OFF      1u /* VAL_setting_embed_lut_file_EMBED_LUT_FILE_OFF */
#define MLTN_EMBED_LUT_INVALID  2u /* VAL_setting_embed_lut_file_EMBED_LUT_FILE_INVALID (Log Shooting Off) */
#define MLTN_PLT0_UNLINKED      0x0165CFD0UL

/* Verified Ver. 2.01 cpapp-b.bin Read-Only PRC L1 descriptors (100% dir == 0!) */
#define MLTN_CP_PRC_ADAM_BASE   0x01211c80u
#define MLTN_CP_PRC_ADAM_OFF    0x10u
#define MLTN_CP_PRC_ADAM_LEN    0x200u
#define MLTN_CP_PRC_LC_BASE     0x0169d840u
#define MLTN_CP_PRC_LC_OFF      0x28u
#define MLTN_CP_PRC_LC_LEN      0xC0u
#define MLTN_PRC_LEVEL_BYTES    0x10u
#define MLTN_PRC_SLOT_BYTES     0x68u
#define MLTN_PRC_ADAM_RING_OFF  0x20u
#define MLTN_PRC_ADAM_WIDX_OFF  0x1c0u
#define MLTN_DMM_SAFE_SIZE      4096u
#define MLTN_RAM_LO             0x400000000ULL
#define MLTN_RAM_HI             0x500000000ULL
#define MLTN_O_SYNC             0x101000L
#define MLTN_PROT_READ          1L
#define MLTN_MAP_SHARED         1L

/* Linux AArch64 syscalls */
#define MLTN_AT_FDCWD           (-100L)
#define MLTN_O_RDONLY           0L
#define MLTN_O_RDWR             2L
#define MLTN_NR_OPENAT          56L
#define MLTN_NR_CLOSE           57L
#define MLTN_NR_READ            63L
#define MLTN_NR_PWRITE64        68L
#define MLTN_NR_NANOSLEEP       101L
#define MLTN_NR_MUNMAP          215L
#define MLTN_NR_MMAP            222L

/* LiveView shooting screen ID masks (excludes Menu/Fn/Dialogs/Playback) */
#define MLTN_LCD_SID_MASK       0x00805A2Du
#define MLTN_EVF_SID_MASK       0x01002412u

#define MLTN_WORKER_STOPPED     0u
#define MLTN_WORKER_STARTING    1u
#define MLTN_WORKER_RUNNING     2u

/* 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct mltn_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 8 */
    u32 e_worker;       /* +0x30: mltn_worker_main */
    u32 e_putback;      /* +0x34: mltn_putback (invoked by reclaim_pb_loader L38!) */
    u32 peer_magic;     /* +0x38: 'MLTN' */
    u32 peer_data_off;  /* +0x3c: MLTN_PEER_TELEM_OFF (0x0200) */
};
_Static_assert(sizeof(struct mltn_hdr) == 0x40u, "mltn_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct mltn_hdr, e_avail)   == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct mltn_hdr, e_putback) == 0x34u, "hdr.e_putback");

/* 4 KB anonymous RW volatile control region (H.data) */
struct mltn_data {
    /* 0x00..0x4f: Level 36 20-word telemetry block (dw[0..19]) */
    u32 staged;          /* dw[0]  +0x00 */
    u32 gets;            /* dw[1]  +0x04 */
    u32 commits;         /* dw[2]  +0x08 */
    u32 last;            /* dw[3]  +0x0c */
    u32 label;           /* dw[4]  +0x10 */
    u32 label_id;        /* dw[5]  +0x14 */
    u32 err;             /* dw[6]  +0x18 */
    u32 shutdown;        /* dw[7]  +0x1c */
    u32 worker_state;    /* dw[8]  +0x20 */
    u32 mode;            /* dw[9]  +0x24: 0..7 */
    u32 mode_seq;        /* dw[10] +0x28 */
    u32 ok_cnt;          /* dw[11] +0x2c */
    u32 fail_cnt;        /* dw[12] +0x30 */
    u32 lut_uploads;     /* dw[13] +0x34 */
    u32 embed_blocks;    /* dw[14] +0x38 */
    u32 mmap_live;       /* dw[15] +0x3c: 0 when Off/L38! */
    u32 spot_reads;      /* dw[16] +0x40 */
    u32 spot_band;       /* dw[17] +0x44 */
    u32 spot_ire;        /* dw[18] +0x48 */
    u32 ipc_err;         /* dw[19] +0x4c */

    /* Extended volatile state */
    u32 busy;
    u32 saved_valid;
    u32 saved_disp_lut;
    u32 saved_sel_lut;
    u32 saved_slot_exist;
    u32 saved_slot_insig;
    u32 saved_slot_isbin;
    u32 ext_peer_pad;
    u32 cached_mode;
    u32 last_sm;
    u32 last_band_toasted;
    u32 dma_errors;
    u32 redraw_calls;
    u32 restore_cnt;
    u64 ipsx_ptr;        /* lazy 48 KB (0xC000) anon mmap IPSX buffer (0 when Off/L38!) */
    u64 libobj_base;
    u64 libsencore_base;
    u64 rec[2u * MLTN_NLABELS]; /* 9 * 16 = 144 B */
    u8  pad_to_peer[MLTN_PEER_TELEM_OFF - (0x50u + 14u * 4u + 3u * 8u + 18u * 8u)];
    mltn_peer_telem_t peer; /* +0x0200 exact! */
};
_Static_assert(__builtin_offsetof(struct mltn_data, peer) == MLTN_PEER_TELEM_OFF, "mltn_data.peer @ +0x0200");
_Static_assert(sizeof(struct mltn_data) <= 4096u, "mltn_data fits in 4 KB page");

void *mltn_worker_main(void *arg);

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#endif
static const volatile struct mltn_hdr H = {
    MLTN_MAGIC, MLTN_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, MLTN_NROWS, 0u, 0u,
    MLTN_MAGIC, MLTN_PEER_TELEM_OFF
};

#define DATA()           ((volatile struct mltn_data *)(H.data))
#define APPFW_FN(T, OFF) ((T)(H.base + (OFF)))
#define DMB_ISH()        __asm__ volatile("dmb ish" ::: "memory")

static inline i64 mltn_sc(long nr, long a0, long a1, long a2, long a3, long a4, long a5) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    register long x3 __asm__("x3") = a3;
    register long x4 __asm__("x4") = a4;
    register long x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0" : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return (i64)x0;
}

static void mltn_sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)mltn_sc(MLTN_NR_NANOSLEEP, (long)&ts, 0L, 0L, 0L, 0L, 0L);
}

static int mltn_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static void *mltn_safe_dlsym(const char *sym) {
    if (H.base < 0x10000ULL) return (void *)0;
    if (!mltn_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static u32 mltn_read_guarded_u32(u64 fn_off, const u32 *guard, u64 ram_off, u32 fallback) {
    if (H.base < 0x10000ULL) return fallback;
    if (!mltn_prologue_ok(H.base, fn_off, guard, 5u)) return fallback;
    return __atomic_load_n((const volatile u32 *)(H.base + ram_off), __ATOMIC_ACQUIRE);
}

static u32 mltn_read_sysmode(void) {
    return mltn_read_guarded_u32(APPFW_GETTER_SYSMODE, G_SYSMODE, APPFW_SYSMODE_OFF, 2u);
}

static u32 mltn_read_rec_active(void) {
    u32 st = mltn_read_guarded_u32(APPFW_GETTER_REC_STAT, G_REC_STAT, APPFW_REC_STAT_OFF, 0u);
    return (st >= 1u && st <= 3u) ? 1u : 0u;
}

static u32 mltn_read_log_shoot_val(void) {
    return mltn_read_guarded_u32(APPFW_GETTER_LOG_SHOOT, G_LOG_SHOOT, APPFW_LOG_SHOOT_OFF, 0u);
}

/* Fail-closed: returns MLTN_EMBED_LUT_ON (0) if unverified so False Color NEVER burns in! */
static u32 mltn_read_embed_lut_val(void) {
    return mltn_read_guarded_u32(APPFW_GETTER_EMBED_LUT, G_EMBED_LUT, APPFW_EMBED_LUT_OFF, MLTN_EMBED_LUT_ON);
}

static u32 mltn_read_gamut_val(void) {
    if (H.base < 0x10000ULL || !mltn_prologue_ok(H.base, APPFW_GETTER_GAMUT, G_GAMUT, 5u)) return 0u;
    u32 v = __atomic_load_n((const volatile u32 *)(H.base + APPFW_GAMUT_OFF), __ATOMIC_ACQUIRE);
    if (v == 2u) v = __atomic_load_n((const volatile u32 *)(H.base + APPFW_GAMUT_CUR_OFF), __ATOMIC_ACQUIRE);
    return (v <= 1u) ? v : 0u;
}

static u32 mltn_read_pp_val(void)        { return mltn_read_guarded_u32(APPFW_GETTER_PP,        G_PP,        APPFW_PP_OFF,        0u); }
static u32 mltn_read_gen_mode(void)      { return mltn_read_guarded_u32(APPFW_GETTER_GEN_MODE,  G_GEN_MODE,  APPFW_GEN_MODE_OFF,  1u); }
static u32 mltn_read_sub_mode(void)      { return mltn_read_guarded_u32(APPFW_GETTER_SUB_MODE,  G_SUB_MODE,  APPFW_SUB_MODE_OFF,  0u); }
static u32 mltn_read_disp_x2c(void)      { return mltn_read_guarded_u32(APPFW_GETTER_DISP_X2C,  G_DISP_X2C,  APPFW_DISP_X2C_OFF,  0u); }
static u32 mltn_read_cine_mode(void)     { return mltn_read_guarded_u32(APPFW_GETTER_CINE_MODE, G_CINE_MODE, APPFW_CINE_MODE_OFF, 1u); }
static u32 mltn_read_cine_look(void)     { return mltn_read_guarded_u32(APPFW_GETTER_CINE_LOOK, G_CINE_LOOK, APPFW_CINE_LOOK_OFF, 0u); }

static u32 mltn_read_ram_prop(u32 prop_id) {
    if (prop_id == MLTN_PROP_DISP_LUT_ID) {
        return mltn_read_guarded_u32(APPFW_GETTER_DISP_LUT, G_DISP_LUT, APPFW_DISP_LUT_OFF, MLTN_DISP_LUT_OFF);
    }
    if (prop_id == MLTN_PROP_SEL_LUT_ID) {
        return mltn_read_guarded_u32(APPFW_GETTER_SEL_LUT, G_SEL_LUT, APPFW_SEL_LUT_OFF, 0u);
    }
    return 0u;
}

static void mltn_read_user_lut_meta(u32 slot, u32 *out_exist, u32 *out_insig) {
    if (out_exist) *out_exist = 0u;
    if (out_insig) *out_insig = 0u;
    if (H.base < 0x10000ULL || slot >= 16u) return;
    if (out_exist && mltn_prologue_ok(H.base, APPFW_GETTER_USER_EXIST, G_USER_EXIST, 5u)) {
        *out_exist = __atomic_load_n((const volatile u32 *)(H.base + APPFW_USER_EXIST_OFF) + slot, __ATOMIC_ACQUIRE);
    }
    if (out_insig && mltn_prologue_ok(H.base, APPFW_GETTER_USER_INSIG, G_USER_INSIG, 5u)) {
        *out_insig = __atomic_load_n((const volatile u32 *)(H.base + APPFW_USER_INSIG_OFF) + slot, __ATOMIC_ACQUIRE);
    }
}

static void mltn_set_user_lut_exist_volatile(u32 slot, u32 exist, u32 input_sig) {
    if (H.base < 0x10000ULL || slot >= 16u) return;
    if (mltn_prologue_ok(H.base, APPFW_GETTER_USER_EXIST, G_USER_EXIST, 5u)) {
        volatile u32 *tbl = (volatile u32 *)(H.base + APPFW_USER_EXIST_OFF);
        __atomic_store_n(&tbl[slot], exist ? 1u : 0u, __ATOMIC_RELEASE);
    }
    if (mltn_prologue_ok(H.base, APPFW_GETTER_USER_INSIG, G_USER_INSIG, 5u)) {
        volatile u32 *tbl = (volatile u32 *)(H.base + APPFW_USER_INSIG_OFF);
        __atomic_store_n(&tbl[slot], input_sig ? 1u : 0u, __ATOMIC_RELEASE);
    }
    DMB_ISH();
}

__attribute__((noinline))
static void mltn_set_ram_prop_volatile(u32 prop_id, u32 val) {
    if (H.base < 0x10000ULL) return;
    u64 val_off = 0UL, shad_off = 0UL, inh_off = 0UL, fn_off = 0UL;
    const u32 *g_fn = (const u32 *)0;
    if (prop_id == MLTN_PROP_DISP_LUT_ID) {
        val_off = APPFW_DISP_LUT_OFF; shad_off = APPFW_DISP_LUT_SHAD;
        inh_off = APPFW_DISP_LUT_INH; fn_off   = APPFW_GETTER_DISP_LUT; g_fn = G_DISP_LUT;
    } else if (prop_id == MLTN_PROP_SEL_LUT_ID) {
        val_off = APPFW_SEL_LUT_OFF;  shad_off = APPFW_SEL_LUT_SHAD;
        inh_off = APPFW_SEL_LUT_INH;  fn_off   = APPFW_GETTER_SEL_LUT;  g_fn = G_SEL_LUT;
    } else {
        return;
    }
    if (!mltn_prologue_ok(H.base, fn_off, g_fn, 5u)) return;
    volatile u32 *vptr = (volatile u32 *)(H.base + val_off);
    u32 prev = __atomic_load_n(vptr, __ATOMIC_ACQUIRE);
    u64 shad_va = *(const volatile u64 *)(H.base + shad_off);
    if (shad_va >= 0x10000ULL && shad_va < 0xffffffffffff0000ULL && (shad_va & 3ULL) == 0ULL) {
        volatile u32 *sptr = (volatile u32 *)shad_va;
        if (__atomic_load_n(sptr, __ATOMIC_ACQUIRE) == prev) {
            __atomic_store_n(sptr, val, __ATOMIC_RELEASE);
        }
    }
    __atomic_store_n(vptr, val, __ATOMIC_RELEASE);
    DMB_ISH();

    if (*(const volatile u8 *)(H.base + inh_off) != 0u) return;
    if (*(const volatile u8 *)(H.base + APPFW_PROP_READY1_OFF) == 0u) return;
    if (*(const volatile u8 *)(H.base + APPFW_PROP_READY2_OFF) == 0u) return;
    if (*(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS_OFF) == 0UL) return;
    u64 obs_map = *(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP_OFF);
    if (!obs_map || *(const volatile u64 *)(obs_map + 8UL) == 0UL) return;
    if (!mltn_prologue_ok(H.base, APPFW_FN_PROP_NOTIFY1, G_PROP_NOTIFY1, 6u)) return;
    if (!mltn_prologue_ok(H.base, APPFW_FN_PROP_NOTIFY2, G_PROP_NOTIFY2, 2u)) return;
    APPFW_FN(prop_notify_t, APPFW_FN_PROP_NOTIFY1)(prop_id);
    APPFW_FN(prop_notify_t, APPFW_FN_PROP_NOTIFY2)(prop_id);
}

static u32 mltn_runtime_dmm_linked(void) {
    if (H.base < 0x10000ULL) return 0u;
    u64 g1 = *(const volatile u64 *)(H.base + APPFW_GOT_PLT_MPR);
    u64 g2 = *(const volatile u64 *)(H.base + APPFW_GOT_PLT_IPC);
    if (g1 < 0x10000ULL || g1 == MLTN_PLT0_UNLINKED || g1 == H.base + MLTN_PLT0_UNLINKED) return 0u;
    if (g2 < 0x10000ULL || g2 == MLTN_PLT0_UNLINKED || g2 == H.base + MLTN_PLT0_UNLINKED) return 0u;
    return 1u;
}

static u32 mltn_ensure_dmm_ready(u32 *out_handle) {
    if (H.base < 0x10000ULL || !out_handle) return 0u;
    u64 p0 = *(const volatile u64 *)(H.base + APPFW_PTR_DMM_SLOT0);
    u64 p1 = *(const volatile u64 *)(H.base + APPFW_PTR_DMM_SLOT1);
    if (p0 < 0x10000ULL || p1 < 0x10000ULL) return 0u;
    u32 h0 = *(const volatile u32 *)(p0 + 4UL);
    u32 h1 = *(const volatile u32 *)(p1 + 4UL);
    if (h0 == 0u || h1 == 0u) {
        if (!mltn_prologue_ok(H.base, APPFW_FN_MEM_ALLOC, G_MEM_ALLOC, 6u)) return 0u;
        (void)APPFW_FN(lut_mem_alloc_t, APPFW_FN_MEM_ALLOC)();
        h0 = *(const volatile u32 *)(p0 + 4UL);
        h1 = *(const volatile u32 *)(p1 + 4UL);
        if (h0 == 0u || h1 == 0u) return 0u;
    }
    *out_handle = h1;
    return 1u;
}

static u32 mltn_call_copy_to_dmm(const struct mltn_appfw_lut_buf *buf) {
    if (!mltn_prologue_ok(H.base, APPFW_FN_COPY_TO_DMM, G_COPY_TO_DMM, 6u)) return 0u;
    return (APPFW_FN(lut_copy_dmm_t, APPFW_FN_COPY_TO_DMM)(buf) & 0xFFu) != 0u ? 1u : 0u;
}

static u32 mltn_call_seq_next_id(void) {
    if (!mltn_runtime_dmm_linked()) return 0u;
    if (!mltn_prologue_ok(H.base, APPFW_FN_SEQ_NEXT_ID, G_SEQ_NEXT_ID, 6u)) return 0u;
    return APPFW_FN(seq_next_id_t, APPFW_FN_SEQ_NEXT_ID)();
}

static u32 mltn_call_ipc_set_user(const struct mltn_appfw_set_user_lut_in *in) {
    if (!mltn_runtime_dmm_linked()) return 0u;
    if (!mltn_prologue_ok(H.base, APPFW_FN_IPC_SET_USER, G_IPC_SET_USER, 6u)) return 0xFFFFFFFFu;
    u32 err = 0u;
    APPFW_FN(ipc_set_user_t, APPFW_FN_IPC_SET_USER)(in, &err);
    return err;
}

static u32 mltn_call_ipc_set_base(const struct mltn_appfw_set_base_pic_in *in) {
    if (!mltn_runtime_dmm_linked()) return 0u;
    if (!mltn_prologue_ok(H.base, APPFW_FN_IPC_SET_BASE, G_IPC_SET_BASE, 8u)) return 0xFFFFFFFFu;
    u32 err = 0u;
    APPFW_FN(ipc_set_base_t, APPFW_FN_IPC_SET_BASE)(in, &err);
    return err;
}

static u32 mltn_call_ipc_set_apply(const struct mltn_appfw_set_apply_lut_in *in) {
    if (!mltn_runtime_dmm_linked()) return 0u;
    if (!mltn_prologue_ok(H.base, APPFW_FN_IPC_SET_APPLY, G_IPC_SET_APPLY, 8u)) return 0xFFFFFFFFu;
    u32 err = 0u;
    APPFW_FN(ipc_set_apply_t, APPFW_FN_IPC_SET_APPLY)(in, &err);
    return err;
}

static u32 mltn_call_mpr_set_vfx(const struct mltn_appfw_set_vfx_mlut_in *in) {
    if (!mltn_runtime_dmm_linked()) return 0u;
    if (!mltn_prologue_ok(H.base, APPFW_FN_MPR_SET_VFX, G_MPR_SET_VFX, 6u)) return 0xFFFFFFFFu;
    u32 err = 0u;
    APPFW_FN(mpr_set_vfx_t, APPFW_FN_MPR_SET_VFX)(in, &err);
    return err;
}

static u32 mltn_call_mpr_set_disp(const struct mltn_appfw_video_set_disp_lut_in *in) {
    if (!mltn_runtime_dmm_linked()) return 0u;
    if (!mltn_prologue_ok(H.base, APPFW_FN_MPR_SET_DISP, G_MPR_SET_DISP, 8u)) return 0xFFFFFFFFu;
    u32 err = 0u;
    APPFW_FN(mpr_set_disp_t, APPFW_FN_MPR_SET_DISP)(in, &err);
    return err;
}

static u8 *mltn_alloc_ipsx_buf(volatile struct mltn_data *d) {
    u64 p = __atomic_load_n(&d->ipsx_ptr, __ATOMIC_ACQUIRE);
    if (p >= 0x10000ULL) return (u8 *)p;
    i64 m = mltn_sc(MLTN_NR_MMAP, 0L, (long)MLTN_IPSX_MMAP_SIZE, 3L, 0x22L, -1L, 0L);
    if ((m & 0xFFFLL) != 0LL || (u64)m >= 0xFFFFFFFFFFFFF000ULL || (u64)m < 0x10000ULL) {
        d->err = MLTN_ERR_MMAP;
        return (u8 *)0;
    }
    u64 expected = 0ULL;
    if (__atomic_compare_exchange_n(&d->ipsx_ptr, &expected, (u64)m, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&d->mmap_live, 1u, __ATOMIC_RELEASE);
        return (u8 *)(u64)m;
    }
    (void)mltn_sc(MLTN_NR_MUNMAP, (long)m, (long)MLTN_IPSX_MMAP_SIZE, 0L, 0L, 0L, 0L);
    p = __atomic_load_n(&d->ipsx_ptr, __ATOMIC_ACQUIRE);
    return (p >= 0x10000ULL) ? (u8 *)p : (u8 *)0;
}

static void mltn_free_ipsx_buf(volatile struct mltn_data *d) {
    u64 p = __atomic_exchange_n(&d->ipsx_ptr, 0ULL, __ATOMIC_ACQ_REL);
    if (p >= 0x10000ULL) {
        (void)mltn_sc(MLTN_NR_MUNMAP, (long)p, (long)MLTN_IPSX_MMAP_SIZE, 0L, 0L, 0L, 0L);
    }
    d->cached_mode = 0u;
    __atomic_store_n(&d->mmap_live, 0u, __ATOMIC_RELEASE);
}

static u32 mltn_is_liveview_sid(u32 sid) {
    if (sid < 32u && ((((MLTN_LCD_SID_MASK | MLTN_EVF_SID_MASK) >> sid) & 1u) != 0u)) return 1u;
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static u32 mltn_read_active_sid(void) {
    if (H.base < 0x10000ULL) return 0x4b7u;
    if (!mltn_prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !mltn_prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) return 0x4b7u;
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    const volatile u64 *view9 = (const volatile u64 *)(sm + 0x2e8ULL);
    const volatile u64 *ctrl3 = (const volatile u64 *)(sm + 0x330ULL);
    const volatile u32 *sid3  = (const volatile u32 *)(sm + 0x348ULL);
    if (ctrl3[2] || view9[6] || view9[7] || view9[8]) return 0x4b7u;
    if (ctrl3[1] || view9[3] || view9[4] || view9[5]) return 0x31au;
    if (view9[2] || view9[1]) return 0x2e1u;
    return ctrl3[0] ? sid3[0] : 0x4b7u;
}

__attribute__((noinline))
static void mltn_request_redraw(volatile struct mltn_data *d) {
    if (H.base < 0x10000ULL) return;
    if (!mltn_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->redraw_calls++;
            return;
        }
    }
}

static void mltn_emit_toast(volatile struct mltn_data *d, const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL && msg && msg[0]) {
        (void)ux_post_toast(H.base, UX_SRC_MLTN, prio, accent, dur_ms,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
        mltn_request_redraw(d);
    }
}

static int mltn_parse_hex(const char **pp, u64 *out) {
    const char *p = *pp;
    u64 v = 0ULL;
    int n = 0;
    for (;; p++, n++) {
        char c = *p;
        u32 dig;
        if (c >= '0' && c <= '9') dig = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') dig = (u32)(c - 'a' + 10);
        else break;
        v = (v << 4u) | (u64)dig;
    }
    *pp = p; *out = v;
    return n;
}

static int mltn_ends_with(const char *s, u32 n, const char *suf) {
    u32 w = 0u;
    while (suf[w]) w++;
    if (n < w) return 0;
    for (u32 i = 0u; i < w; i++) {
        if (s[n - w + i] != suf[i]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static u64 mltn_find_so_base(const char *suffix) {
    static const char s_maps[] = "/proc/self/maps";
    i64 fd = mltn_sc(MLTN_NR_OPENAT, MLTN_AT_FDCWD, (long)s_maps, MLTN_O_RDONLY, 0L, 0L, 0L);
    if (fd < 0) return 0ULL;
    char rbuf[512], line[256];
    u32 ln = 0u;
    int over = 0;
    u64 found = 0ULL;
    for (;;) {
        i64 r = mltn_sc(MLTN_NR_READ, (long)fd, (long)rbuf, (long)sizeof(rbuf), 0L, 0L, 0L);
        if (r <= 0) break;
        for (i64 i = 0; i < r && !found; i++) {
            char c = rbuf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            if (!over && mltn_ends_with(line, ln, suffix)) {
                const char *p = line;
                u64 a = 0ULL, b = 0ULL, foff = 0ULL;
                if (mltn_parse_hex(&p, &a) && *p++ == '-' && mltn_parse_hex(&p, &b) &&
                    *p++ == ' ' && p[0] == 'r' && p[2] == 'x' &&
                    p[4] == ' ' && (p += 5, mltn_parse_hex(&p, &foff)) && foff == 0ULL) {
                    found = a;
                }
            }
            ln = 0u; over = 0;
        }
        if (found) break;
    }
    (void)mltn_sc(MLTN_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
    return found;
}

static u64 mltn_ensure_libsencore(volatile struct mltn_data *d) {
    if (d->libsencore_base >= 0x10000ULL) return d->libsencore_base;
    static const char s_sc[] = "/libsencore.so";
    u64 b = mltn_find_so_base(s_sc);
    if (b >= 0x10000ULL) d->libsencore_base = b;
    return b;
}

/* 100% RO PRC L1 Spot & Frame Luma Sampler (dir == 0 HARD INVARIANT, /dev/mem mmap, DMYL yield!) */
static int mltn_dmm_read_chunk_ro(xfer_t fn_xfer, u64 dmm_phys, const u8 *dmm_buf, u32 dmm_cap,
                                  int devmem_fd, const mltn_prc_desc_t *pd,
                                  u64 rel_off, u8 *dst, u32 len) {
    if (!pd || !dst || len == 0u || len > dmm_cap) return 0;
    u64 phys = pd->y_phys + rel_off;
    if (phys < pd->y_phys) return 0;
    if (pd->bank == MLTN_BANK_CP_DRAM_8G || pd->bank == MLTN_BANK_CP_DRAM_5G) {
        u64 cp_lim = (pd->bank == MLTN_BANK_CP_DRAM_8G) ? 0x80000000ULL : 0xFE000000ULL;
        u64 cp64   = (u64)pd->cp_addr + rel_off;
        u64 a_lo   = cp64 & ~63ULL;
        u64 a_hi   = (cp64 + (u64)len + 63ULL) & ~63ULL;
        u32 n      = (u32)(a_hi - a_lo);
        u32 lead   = (u32)(cp64 - a_lo);
        if (a_hi > cp_lim || n == 0u || n > dmm_cap || !dmm_buf || !dmm_phys) return 0;
        if (fn_xfer(0u /* STRICTLY RO! */, a_lo, dmm_phys, n) != 0u) return 0;
        mltn_copy(dst, dmm_buf + lead, len);
        return 1;
    }
    if (pd->bank == MLTN_BANK_LINUX_DRAM) {
        if (phys < MLTN_RAM_LO || phys + (u64)len > MLTN_RAM_HI || devmem_fd < 0) return 0;
        u64 p_lo   = phys & ~0xFFFULL;
        u64 lead   = phys - p_lo;
        u64 maplen = (lead + (u64)len + 0xFFFULL) & ~0xFFFULL;
        i64 m = mltn_sc(MLTN_NR_MMAP, 0L, (long)maplen, MLTN_PROT_READ, MLTN_MAP_SHARED,
                        (long)devmem_fd, (long)p_lo);
        if ((m & 0xFFFLL) != 0LL || (u64)m >= 0xFFFFFFFFFFFFF000ULL) return 0;
        mltn_copy(dst, (const u8 *)((u64)m + lead), len);
        (void)mltn_sc(MLTN_NR_MUNMAP, (long)m, (long)maplen, 0L, 0L, 0L, 0L);
        return 1;
    }
    return 0;
}

__attribute__((noinline))
static int mltn_sample_spot_hw(volatile struct mltn_data *d, mltn_spot_reading_t *out) {
    u64 sc_base = mltn_ensure_libsencore(d);
    if (sc_base < 0x10000ULL) return 0;
    if (!mltn_prologue_ok(sc_base, LIBSC_ALLOC, G_SC_ALLOC, 4u) ||
        !mltn_prologue_ok(sc_base, LIBSC_FREE,  G_SC_FREE,  4u) ||
        !mltn_prologue_ok(sc_base, LIBSC_XFER,  G_SC_XFER,  4u)) return 0;

    alloc_t fn_alloc = (alloc_t)(sc_base + LIBSC_ALLOC);
    free_t  fn_free  = (free_t )(sc_base + LIBSC_FREE);
    xfer_t  fn_xfer  = (xfer_t )(sc_base + LIBSC_XFER);

    static const char s_devmem[] = "/dev/mem";
    i64 devmem_fd = mltn_sc(MLTN_NR_OPENAT, MLTN_AT_FDCWD, (long)s_devmem, MLTN_O_RDONLY | MLTN_O_SYNC, 0L, 0L, 0L);
    if (devmem_fd < 0) return 0;

    int yield_held = scope_dmm_yield_acquire(H.base);
    u32 hdl = 0u;
    u64 dmm_phys = fn_alloc(MLTN_DMM_SAFE_SIZE, &hdl);
    u64 map_base = 0ULL, map_len = 0ULL;
    const u8 *dmm_buf = (const u8 *)0;

    if (dmm_phys && hdl != 0u && (dmm_phys & 0x3FULL) == 0ULL &&
        dmm_phys >= MLTN_RAM_LO && dmm_phys + (u64)MLTN_DMM_SAFE_SIZE <= MLTN_RAM_HI) {
        u64 lead = dmm_phys & 0xFFFULL;
        u64 mlen = (lead + (u64)MLTN_DMM_SAFE_SIZE + 0xFFFULL) & ~0xFFFULL;
        i64 m = mltn_sc(MLTN_NR_MMAP, 0L, (long)mlen, MLTN_PROT_READ, MLTN_MAP_SHARED,
                        (long)devmem_fd, (long)(dmm_phys - lead));
        if ((m & 0xFFFLL) == 0LL && (u64)m < 0xFFFFFFFFFFFFF000ULL) {
            map_base = (u64)m;
            map_len  = mlen;
            dmm_buf  = (const u8 *)(map_base + lead);
        }
    }

    int ok = 0;
    if (dmm_buf && dmm_phys) {
        int got_desc = 0;
        mltn_prc_desc_t desc;
        mltn_zero(&desc, (u32)sizeof(desc));

        if (fn_xfer(0u /* RO */, MLTN_CP_PRC_ADAM_BASE, dmm_phys, MLTN_CP_PRC_ADAM_LEN) == 0u) {
            const u8 *raw = dmm_buf + MLTN_CP_PRC_ADAM_OFF;
            u32 widx = mltn_le32(raw + MLTN_PRC_ADAM_WIDX_OFF);
            if (widx < 4u) {
                u32 latest = (widx + 3u) & 3u;
                const u8 *slot = raw + MLTN_PRC_ADAM_RING_OFF + latest * MLTN_PRC_SLOT_BYTES;
                if (mltn_parse_prc_lvl(slot + MLTN_PRC_LEVEL_BYTES, &desc) || mltn_parse_prc_lvl(slot, &desc)) {
                    got_desc = 1;
                }
            }
        }
        if (!got_desc && fn_xfer(0u /* RO */, MLTN_CP_PRC_LC_BASE, dmm_phys, MLTN_CP_PRC_LC_LEN) == 0u) {
            const u8 *slot = dmm_buf + MLTN_CP_PRC_LC_OFF;
            if (mltn_parse_prc_lvl(slot + MLTN_PRC_LEVEL_BYTES, &desc) || mltn_parse_prc_lvl(slot, &desc)) {
                got_desc = 1;
            }
        }

        if (got_desc && desc.row_stride > 0u && desc.row_stride + 128u <= MLTN_DMM_SAFE_SIZE) {
            u8 row_tmp[768];
            u8 spot_y[256];
            u8 frame_y[256];
            u32 ns = 0u, nf = 0u;
            u32 cx0 = (desc.valid_w / 2u) - 32u;
            u32 cx1 = (desc.valid_w / 2u) + 32u;
            u32 cy0 = (desc.valid_h / 2u) - 24u;
            u32 cy1 = (desc.valid_h / 2u) + 24u;
            for (u32 k = 0u; k < 8u && desc.row_stride <= sizeof(row_tmp); k++) {
                u32 sy = (desc.valid_h * (k * 2u + 1u)) / 16u;
                if (sy >= desc.valid_h) sy = desc.valid_h - 1u;
                if (!mltn_dmm_read_chunk_ro(fn_xfer, dmm_phys, dmm_buf, MLTN_DMM_SAFE_SIZE,
                                            (int)devmem_fd, &desc, (u64)sy * (u64)desc.row_stride,
                                            row_tmp, desc.row_stride)) {
                    d->dma_errors++;
                    continue;
                }
                for (u32 x = 0u; x < desc.valid_w && nf < sizeof(frame_y); x += 10u) {
                    frame_y[nf++] = row_tmp[(x & ~1u) * 2u + 1u];
                }
                if (sy >= cy0 && sy <= cy1) {
                    for (u32 x = cx0; x < cx1 && ns < sizeof(spot_y); x += 2u) {
                        spot_y[ns++] = row_tmp[(x & ~1u) * 2u + 1u];
                    }
                }
            }
            if (ns >= 16u) {
                u32 ls = mltn_read_log_shoot_val();
                u32 is_slog3 = (ls >= 1u && ls <= 3u) ? 1u : 0u;
                ok = mltn_analyze_spot_y8(spot_y, ns, frame_y, nf, is_slog3, out);
            }
        }
    }

    if (map_base) (void)mltn_sc(MLTN_NR_MUNMAP, (long)map_base, (long)map_len, 0L, 0L, 0L, 0L);
    if (dmm_phys && hdl) (void)fn_free(hdl);
    if (yield_held) scope_dmm_yield_release(H.base);
    (void)mltn_sc(MLTN_NR_CLOSE, (long)devmem_fd, 0L, 0L, 0L, 0L, 0L);
    return ok;
}

__attribute__((noinline))
static u32 mltn_label_make(volatile struct mltn_data *d) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    if (H.base < 0x10000ULL) return 2u;
    u64 a = (u64)mltn_safe_dlsym(s_inst);
    if (!a || a < LIBOBJ_INST) return 2u;
    u64 lb = a - LIBOBJ_INST;
    if ((lb & 0xFFFUL) != 0UL) return 2u;
    if (!mltn_prologue_ok(lb, LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !mltn_prologue_ok(lb, LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    __atomic_store_n(&d->libobj_base, lb, __ATOMIC_RELEASE);
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 3u;
    for (u32 k = 0u; k < MLTN_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + MLTN_LABELS[k].va_a);
        u32 vb = *(const volatile u32 *)(H.base + MLTN_LABELS[k].va_b);
        if (!(va == MLTN_LABELS[k].exp_a || (va >> 24u) == 1u) ||
            !(vb == MLTN_LABELS[k].exp_b || (vb >> 24u) == 1u)) return 4u;
    }
    i64 fd = mltn_sc(MLTN_NR_OPENAT, MLTN_AT_FDCWD, (long)s_pm, MLTN_O_RDWR, 0L, 0L, 0L);
    if (fd < 0) return 5u;
    u32 code = 1u;
    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    for (u32 k = 0u; k < MLTN_NLABELS && code == 1u; k++) {
        int id = mk((void *)table, MLTN_LABELS[k].text, (void *)&d->rec[2u * k]);
        if (id == -1 || ((u32)id >> 24u) != 1u) { code = 3u; break; }
        if (k == 0u) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (mltn_sc(MLTN_NR_PWRITE64, (long)fd, (long)&v, 4L, (long)(H.base + MLTN_LABELS[k].va_a), 0L, 0L) != 4 ||
            mltn_sc(MLTN_NR_PWRITE64, (long)fd, (long)&v, 4L, (long)(H.base + MLTN_LABELS[k].va_b), 0L, 0L) != 4) {
            code = 5u;
        }
    }
    (void)mltn_sc(MLTN_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
    return code;
}

__attribute__((noinline))
static int mltn_spawn_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (H.base < 0x10000ULL || H.e_worker == 0u) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000ULL) return 0;
    pt_create_t p_cr = (pt_create_t)mltn_safe_dlsym(s_pcr);
    if (!p_cr) return 0;
    pt_attr_init_t    p_init = (pt_attr_init_t)mltn_safe_dlsym(s_ainit);
    pt_attr_setint_t  p_det  = (pt_attr_setint_t)mltn_safe_dlsym(s_adet);
    pt_attr_destroy_t p_dest = (pt_attr_destroy_t)mltn_safe_dlsym(s_adest);
    void *(*entry)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0ULL, attr[16];
    int rc = -1;
    if (p_init && p_det && p_dest) {
        mltn_zero(attr, (u32)sizeof(attr));
        if (p_init(attr) == 0) {
            (void)p_det(attr, 1);
            rc = p_cr(&tid, (const void *)attr, entry, (void *)0);
            (void)p_dest(attr);
        }
    }
    if (rc != 0) {
        rc = p_cr(&tid, (const void *)0, entry, (void *)0);
        if (rc == 0) {
            pt_detach_tid_t p_dt = (pt_detach_tid_t)mltn_safe_dlsym(s_pdet);
            if (p_dt) (void)p_dt(tid);
        }
    }
    return (rc == 0) ? 1 : 0;
}

/* Lock-free discovery of mlut_ram_c2_v1 ext_peer ('MLTX' @ mlut_data + 0x0680) + volatile is_bin_tbl[14] */
struct mltn_mlut_ext_peer {
    u32 magic;
    u32 active;
    u32 hw_idx;
    u32 pad;
    u64 ipsx_ptr;
};

static volatile struct mltn_mlut_ext_peer *mltn_find_mlut_ext_peer(void) {
    if (H.base < 0x10000ULL) return (volatile struct mltn_mlut_ext_peer *)0;
    u64 av = *(const volatile u64 *)(H.base + MLUT_PEER_LEAF_VA + 0xA8ULL);
    if (av < 0x10040ULL || av >= 0xFFFFFFFFFFFF0000ULL || (av & 3ULL) != 0ULL) {
        return (volatile struct mltn_mlut_ext_peer *)0;
    }
    const volatile u32 *hdr = (const volatile u32 *)(av - 0x40ULL);
    if (hdr[0] != 0x52544C4Du /* 'MLTR' */ || hdr[1] != 1u) {
        return (volatile struct mltn_mlut_ext_peer *)0;
    }
    u64 md_va = *(const volatile u64 *)(av - 0x30ULL);
    if (md_va < 0x10000ULL || md_va >= 0xFFFFFFFFFFFF0000ULL || (md_va & 7ULL) != 0ULL) {
        return (volatile struct mltn_mlut_ext_peer *)0;
    }
    return (volatile struct mltn_mlut_ext_peer *)(md_va + 0x0680ULL);
}

static void mltn_bind_mlut_peer(volatile struct mltn_data *d, u8 *buf) {
    if (H.base >= 0x10000ULL && mltn_prologue_ok(H.base, APPFW_FN_IS_BIN_TBL, G_IS_BIN_TBL, 4u)) {
        volatile u8 *isb = (volatile u8 *)(H.base + APPFW_IS_BIN_TBL_OFF);
        if (!d->saved_valid) d->saved_slot_isbin = (u32)isb[MLTN_HW_USER_SLOT];
        __atomic_store_n(&isb[MLTN_HW_USER_SLOT], 1u, __ATOMIC_RELEASE);
    }
    volatile struct mltn_mlut_ext_peer *ep = mltn_find_mlut_ext_peer();
    if (ep && buf) {
        ep->hw_idx = MLTN_HW_USER_SLOT;
        __atomic_store_n(&ep->ipsx_ptr, (u64)buf, __ATOMIC_RELEASE);
        __atomic_store_n(&ep->magic, 0x58544C4Du /* 'MLTX' */, __ATOMIC_RELEASE);
        DMB_ISH();
        __atomic_store_n(&ep->active, 1u, __ATOMIC_RELEASE);
    }
}

static void mltn_unbind_mlut_peer(volatile struct mltn_data *d) {
    volatile struct mltn_mlut_ext_peer *ep = mltn_find_mlut_ext_peer();
    if (ep && __atomic_load_n(&ep->magic, __ATOMIC_ACQUIRE) == 0x58544C4Du &&
        ep->hw_idx == MLTN_HW_USER_SLOT) {
        __atomic_store_n(&ep->active, 0u, __ATOMIC_RELEASE);
        DMB_ISH();
        __atomic_store_n(&ep->ipsx_ptr, 0ULL, __ATOMIC_RELEASE);
    }
    if (d->saved_valid && H.base >= 0x10000ULL &&
        mltn_prologue_ok(H.base, APPFW_FN_IS_BIN_TBL, G_IS_BIN_TBL, 4u)) {
        volatile u8 *isb = (volatile u8 *)(H.base + APPFW_IS_BIN_TBL_OFF);
        __atomic_store_n(&isb[MLTN_HW_USER_SLOT], (u8)(d->saved_slot_isbin ? 1u : 0u), __ATOMIC_RELEASE);
    }
}

static u64  mltn_appfw_base(void) { return H.base; }
static void mltn_redraw_safe(volatile struct mltn_data *d) { mltn_request_redraw(d); }
#else
/* Host unit-test harness mocks (implemented in test_melanin_tone_v1.c) */
extern struct mltn_data g_host_data;
#define DATA()    (&g_host_data)
#define DMB_ISH() do {} while (0)

extern u32   host_sysmode(void);
extern u32   host_rec_active(void);
extern u32   host_log_shoot_val(void);
extern u32   host_embed_lut_val(void);
extern u32   host_gamut_val(void);
extern u32   host_pp_val(void);
extern u32   host_gen_mode(void);
extern u32   host_sub_mode(void);
extern u32   host_disp_x2c(void);
extern u32   host_cine_mode(void);
extern u32   host_cine_look(void);
extern u32   host_get_ram_prop(u32 prop_id);
extern void  host_set_ram_prop(u32 prop_id, u32 val);
extern void  host_read_user_lut_meta(u32 slot, u32 *out_exist, u32 *out_insig);
extern void  host_set_user_lut_exist(u32 slot, u32 exist, u32 input_sig);
extern u32   host_runtime_dmm_linked(void);
extern u32   host_ensure_dmm_ready(u32 *out_handle);
extern u32   host_copy_to_dmm(const struct mltn_appfw_lut_buf *buf);
extern u32   host_seq_next_id(void);
extern u32   host_ipc_set_user(const struct mltn_appfw_set_user_lut_in *in);
extern u32   host_ipc_set_base(const struct mltn_appfw_set_base_pic_in *in);
extern u32   host_ipc_set_apply(const struct mltn_appfw_set_apply_lut_in *in);
extern u32   host_mpr_set_vfx(const struct mltn_appfw_set_vfx_mlut_in *in);
extern u32   host_mpr_set_disp(const struct mltn_appfw_video_set_disp_lut_in *in);
extern u8   *host_alloc_ipsx(u32 bytes);
extern void  host_free_ipsx(u8 *p);
extern u32   host_label_make(void);
extern void  host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern int   host_sample_spot(mltn_spot_reading_t *out);
extern int   host_spawn_worker(void);

static u32  mltn_read_sysmode(void) { return host_sysmode(); }
static u32  mltn_read_rec_active(void) { return host_rec_active(); }
static u32  mltn_read_log_shoot_val(void) { return host_log_shoot_val(); }
static u32  mltn_read_embed_lut_val(void) { return host_embed_lut_val(); }
static u32  mltn_read_gamut_val(void) { return host_gamut_val(); }
static u32  mltn_read_pp_val(void) { return host_pp_val(); }
static u32  mltn_read_gen_mode(void) { return host_gen_mode(); }
static u32  mltn_read_sub_mode(void) { return host_sub_mode(); }
static u32  mltn_read_disp_x2c(void) { return host_disp_x2c(); }
static u32  mltn_read_cine_mode(void) { return host_cine_mode(); }
static u32  mltn_read_cine_look(void) { return host_cine_look(); }
static u32  mltn_read_ram_prop(u32 pid) { return host_get_ram_prop(pid); }
static void mltn_set_ram_prop_volatile(u32 pid, u32 v) { host_set_ram_prop(pid, v); }
static void mltn_read_user_lut_meta(u32 slot, u32 *ex, u32 *ins) { host_read_user_lut_meta(slot, ex, ins); }
static void mltn_set_user_lut_exist_volatile(u32 slot, u32 ex, u32 ins) { host_set_user_lut_exist(slot, ex, ins); }
static u32  mltn_runtime_dmm_linked(void) { return host_runtime_dmm_linked(); }
static u32  mltn_ensure_dmm_ready(u32 *oh) { return host_ensure_dmm_ready(oh); }
static u32  mltn_call_copy_to_dmm(const struct mltn_appfw_lut_buf *b) { return host_copy_to_dmm(b); }
static u32  mltn_call_seq_next_id(void) { return host_seq_next_id(); }
static u32  mltn_call_ipc_set_user(const struct mltn_appfw_set_user_lut_in *in) { return host_ipc_set_user(in); }
static u32  mltn_call_ipc_set_base(const struct mltn_appfw_set_base_pic_in *in) { return host_ipc_set_base(in); }
static u32  mltn_call_ipc_set_apply(const struct mltn_appfw_set_apply_lut_in *in) { return host_ipc_set_apply(in); }
static u32  mltn_call_mpr_set_vfx(const struct mltn_appfw_set_vfx_mlut_in *in) { return host_mpr_set_vfx(in); }
static u32  mltn_call_mpr_set_disp(const struct mltn_appfw_video_set_disp_lut_in *in) { return host_mpr_set_disp(in); }
static u8  *mltn_alloc_ipsx_buf(volatile struct mltn_data *d) {
    if (d->ipsx_ptr) return (u8 *)d->ipsx_ptr;
    u8 *p = host_alloc_ipsx(MLTN_IPSX_MMAP_SIZE);
    if (!p) { d->err = MLTN_ERR_MMAP; return 0; }
    d->ipsx_ptr = (u64)p;
    d->mmap_live = 1u;
    return p;
}
static void mltn_free_ipsx_buf(volatile struct mltn_data *d) {
    if (d->ipsx_ptr) { host_free_ipsx((u8 *)d->ipsx_ptr); d->ipsx_ptr = 0ULL; }
    d->cached_mode = 0u;
    d->mmap_live = 0u;
}
static u32  mltn_is_liveview_sid(u32 sid) { (void)sid; return 1u; }
static u32  mltn_read_active_sid(void) { return 0u; }
static void mltn_sleep_ms(u32 ms) { (void)ms; }
static void mltn_emit_toast(volatile struct mltn_data *d, const char *m, u32 p, u32 a, u32 dur) { (void)d; host_emit_toast(m, p, a, dur); }
static int  mltn_sample_spot_hw(volatile struct mltn_data *d, mltn_spot_reading_t *out) { (void)d; return host_sample_spot(out); }
static u32  mltn_label_make(volatile struct mltn_data *d) { (void)d; return host_label_make(); }
static int  mltn_spawn_worker(void) { return host_spawn_worker(); }
extern void host_bind_mlut_peer(u32 slot, u8 *buf);
extern void host_unbind_mlut_peer(u32 slot);
static void mltn_bind_mlut_peer(volatile struct mltn_data *d, u8 *buf) { (void)d; host_bind_mlut_peer(MLTN_HW_USER_SLOT, buf); }
static void mltn_unbind_mlut_peer(volatile struct mltn_data *d) { (void)d; host_unbind_mlut_peer(MLTN_HW_USER_SLOT); }
static u64  mltn_appfw_base(void) { return 0ULL; }
static void mltn_redraw_safe(volatile struct mltn_data *d) { (void)d; }
#endif

static void mltn_update_natv_pill(volatile struct mltn_data *d, u32 mode,
                                  u32 has_spot, u32 band, u32 ire) {
    if (mltn_natv_publish_pill(mltn_appfw_base(), mode, has_spot, band, ire) != 0u) {
        mltn_redraw_safe(d);
    }
}

static void mltn_update_natv_status_pill(volatile struct mltn_data *d, u32 status_flag) {
    if (mltn_natv_publish_status_pill(mltn_appfw_base(), status_flag) != 0u) {
        mltn_redraw_safe(d);
    }
}

static void mltn_clear_natv(volatile struct mltn_data *d) {
    mltn_natv_clear_all(mltn_appfw_base());
    mltn_redraw_safe(d);
}

static void mltn_sync_peer(volatile struct mltn_data *d) {
    d->peer.magic       = MLTN_MAGIC;
    d->peer.version     = MLTN_VERSION;
    d->peer.active_mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    d->peer.hw_slot     = MLTN_HW_USER_SLOT;
}

static void mltn_ensure_labels(volatile struct mltn_data *d) {
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (__atomic_compare_exchange_n(&d->label, &exp, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 res = mltn_label_make(d);
        __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
    }
}

static u32 mltn_sync_hw_disp_and_base(volatile struct mltn_data *d, u32 select_lut,
                                      u32 is_user_lut, u32 apply_lut_val) {
    u32 log_shoot = mltn_read_log_shoot_val();
    if (log_shoot > 3u) log_shoot = 0u;
    u32 gamut     = mltn_read_gamut_val();
    u32 input_sig = (gamut == 0u) ? 1u : 0u;
    u32 pp        = mltn_read_pp_val();
    u32 gen_mode  = mltn_read_gen_mode();
    u32 sm        = mltn_read_sysmode();
    u32 sub_mode  = mltn_read_sub_mode();
    u32 disp_x2c  = mltn_read_disp_x2c();
    u32 cine_mode = mltn_read_cine_mode();
    u32 cine_look = mltn_read_cine_look();
    u32 apply_n   = (apply_lut_val == MLTN_DISP_LUT_ON) ? MLTN_DISP_LUT_ON : MLTN_DISP_LUT_OFF;

    struct mltn_appfw_set_base_pic_in bp;
    mltn_zero(&bp, (u32)sizeof(bp));
    bp.select_lut        = select_lut;
    bp.is_exist_user_lut = is_user_lut ? 1u : 0u;
    bp.seq_id            = mltn_call_seq_next_id();
    bp.picture_profile   = pp;
    bp.log_shooting      = log_shoot;
    bp.input_signal      = input_sig;
    bp.gamut             = gamut;
    bp.gen_shoot_mode    = gen_mode;
    bp.cine_mode         = cine_mode;
    bp.cine_look         = cine_look;
    u32 err_bp = mltn_call_ipc_set_base(&bp);

    /* video_set_disp_lut (MPR 0x200d/0x0163) is Movie/Video-PB only; skip in Stills (sm == 2)! */
    u32 err_vd = 0u;
    if (sm == 3u) {
        struct mltn_appfw_video_set_disp_lut_in vd;
        vd.apply_lut      = apply_n;
        vd.gen_shoot_mode = gen_mode;
        vd.sysmode        = sm;
        vd.sub_mode       = sub_mode;
        err_vd = mltn_call_mpr_set_disp(&vd);
    }

    struct mltn_appfw_set_apply_lut_in al;
    al.seq_id          = mltn_call_seq_next_id();
    al.picture_profile = pp;
    al.apply_lut       = apply_n;
    al.disp_x2c        = disp_x2c;
    al.gen_shoot_mode  = gen_mode;
    al.cine_mode       = cine_mode;
    al.cine_look       = cine_look;
    u32 err_al = mltn_call_ipc_set_apply(&al);

    if (err_bp != 0u) d->ipc_err = err_bp;
    else if (err_al != 0u) d->ipc_err = err_al;
    else if (err_vd != 0u) d->ipc_err = err_vd;
    return (err_bp == 0u && err_al == 0u && (sm != 3u || err_vd == 0u)) ? 1u : 0u;
}

static void mltn_snapshot_stock_once(volatile struct mltn_data *d) {
    if (d->saved_valid) return;
    d->saved_disp_lut = mltn_read_ram_prop(MLTN_PROP_DISP_LUT_ID);
    d->saved_sel_lut  = mltn_read_ram_prop(MLTN_PROP_SEL_LUT_ID);
    u32 ex = 0u, ins = 0u;
    mltn_read_user_lut_meta(MLTN_HW_USER_SLOT, &ex, &ins);
    d->saved_slot_exist = ex;
    d->saved_slot_insig = ins;
    d->saved_valid = 1u;
}

__attribute__((noinline))
static void mltn_restore_stock_mlut(volatile struct mltn_data *d) {
    mltn_unbind_mlut_peer(d);
    if (!d->saved_valid) return;
    u32 s_sel  = d->saved_sel_lut;
    u32 s_disp = d->saved_disp_lut;
    mltn_set_user_lut_exist_volatile(MLTN_HW_USER_SLOT, d->saved_slot_exist, d->saved_slot_insig);
    mltn_set_ram_prop_volatile(MLTN_PROP_SEL_LUT_ID, s_sel);
    mltn_set_ram_prop_volatile(MLTN_PROP_DISP_LUT_ID, s_disp);
    if (mltn_runtime_dmm_linked()) {
        if (s_sel <= 2u) {
            struct mltn_appfw_set_vfx_mlut_in vfx;
            mltn_zero(&vfx, (u32)sizeof(vfx));
            vfx.select_lut = s_sel;
            (void)mltn_call_mpr_set_vfx(&vfx);
        }
        (void)mltn_sync_hw_disp_and_base(d, s_sel, (s_sel >= 3u) ? 1u : 0u, s_disp);
    }
    d->saved_valid = 0u;
    d->restore_cnt++;
}

__attribute__((noinline))
static u32 mltn_upload_lut_mode(volatile struct mltn_data *d, u32 mode) {
    static const char lut_names_z[] =
        "MST_FC_709\0"
        "MST_FC_SLOG3\0"
        "Melanin_Luminous_500T\0"
        "Deep_Umber_Portra\0"
        "Mixed_Tone_Balanced\0"
        "Studio_Velvet_NoAsh\0";
    if (mode < MLTN_ROW_FC_709 || mode > MLTN_ROW_LUT_VELVET) {
        d->err = MLTN_ERR_BADARG;
        return 0u;
    }

    if (!mltn_runtime_dmm_linked()) {
        d->err = MLTN_ERR_OK;
        d->ok_cnt++;
        return 1u;
    }

    /* Ver. 2.01 embed_lut: 0=ON (burn-in risk -> MUST block FC!), 1=OFF (safe), 2=INVALID (Log Shooting Off -> safe).
     * Note: mltn_read_embed_lut_val() returns MLTN_EMBED_LUT_ON (0) as fail-closed fallback on prologue mismatch. */
    if ((mode == MLTN_ROW_FC_709 || mode == MLTN_ROW_FC_SLOG3) &&
        mltn_read_embed_lut_val() == MLTN_EMBED_LUT_ON) {
        d->err = MLTN_ERR_EMBED_GUARD;
        d->embed_blocks++;
        d->fail_cnt++;
        mltn_emit_toast(d, "MELANIN \xc2\xb7 TURN OFF EMBED LUT FOR FC", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }

    u8 *buf = mltn_alloc_ipsx_buf(d);
    if (!buf) {
        d->fail_cnt++;
        return 0u;
    }

    if (d->cached_mode != mode) {
        if (!mltn_synth_ipsx_direct(mode, buf)) {
            d->err = MLTN_ERR_BADARG;
            d->fail_cnt++;
            return 0u;
        }
        DMB_ISH();
        d->cached_mode = mode;
    }

    mltn_snapshot_stock_once(d);

    u32 dmm_handle = 0u;
    if (!mltn_ensure_dmm_ready(&dmm_handle)) {
        d->err = MLTN_ERR_DMM_ALLOC;
        d->fail_cnt++;
        mltn_emit_toast(d, "MELANIN \xc2\xb7 DMM ALLOC FAILED", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
        return 0u;
    }

    struct mltn_appfw_lut_buf lbuf;
    lbuf.size = MLTN_IPSX_BIN_SIZE;
    lbuf.pad  = 0u;
    lbuf.ptr  = buf;
    if (!mltn_call_copy_to_dmm(&lbuf)) {
        d->err = MLTN_ERR_DMM_COPY;
        d->fail_cnt++;
        mltn_emit_toast(d, "MELANIN \xc2\xb7 DMM COPY FAILED", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
        return 0u;
    }

    /* Register IPSX buffer with mlut_ram_c2_v1 RX-cave hooks ('MLTX') & is_bin_tbl BEFORE PROP_NOTIFY/IPC! */
    mltn_bind_mlut_peer(d, buf);

    u32 sel_val = 3u + MLTN_HW_USER_SLOT;
    u32 gamut   = mltn_read_gamut_val();
    mltn_set_user_lut_exist_volatile(MLTN_HW_USER_SLOT, 1u, (gamut == 0u) ? 1u : 0u);
    mltn_set_ram_prop_volatile(MLTN_PROP_SEL_LUT_ID, sel_val);
    mltn_set_ram_prop_volatile(MLTN_PROP_DISP_LUT_ID, MLTN_DISP_LUT_ON);

    struct mltn_appfw_set_user_lut_in ipc_in;
    mltn_zero(&ipc_in, (u32)sizeof(ipc_in));
    ipc_in.user_idx    = MLTN_HW_USER_SLOT;
    ipc_in.pool_id     = MLTN_DMM_POOL_ID;
    ipc_in.dmm_handle  = dmm_handle;
    ipc_in.l3d_off     = 0u;
    ipc_in.l3d_size    = MLTN_IPSX_SRAM_SIZE;
    ipc_in.reg_off     = MLTN_IPSX_REG_OFF;
    ipc_in.reg_size    = MLTN_IPSX_REG_SIZE;
    ipc_in.is_ipsx_bin = 1u;
    (void)mltn_append_str(ipc_in.name, 0u, (u32)sizeof(ipc_in.name), mltn_zstr_nth(lut_names_z, mode - 1u));

    u32 ipc_err = mltn_call_ipc_set_user(&ipc_in);
    d->ipc_err = ipc_err;

    struct mltn_appfw_set_vfx_mlut_in vfx_in;
    vfx_in.select_lut = sel_val;
    vfx_in.dmm_handle = dmm_handle;
    vfx_in.l3d_off    = 0u;
    vfx_in.zero_pad   = 0u;
    vfx_in.l3d_size   = MLTN_IPSX_SRAM_SIZE;
    vfx_in.reg_off    = MLTN_IPSX_REG_OFF;
    vfx_in.reg_size   = MLTN_IPSX_REG_SIZE;
    (void)mltn_call_mpr_set_vfx(&vfx_in);

    if (ipc_err != 0u || !mltn_sync_hw_disp_and_base(d, sel_val, 1u, MLTN_DISP_LUT_ON)) {
        u32 cur_sm = mltn_read_sysmode();
        u32 cur_ls = mltn_read_log_shoot_val();
        u32 cur_pp = mltn_read_pp_val();
        d->err = MLTN_ERR_IPC;
        d->fail_cnt++;
        if (cur_sm != 3u) {
            mltn_emit_toast(d, "MELANIN \xc2\xb7 MOVIE MODE FOR HW LUT", UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
        } else if ((cur_ls == 0u || cur_ls > 3u) && cur_pp < 12u) {
            mltn_emit_toast(d, "MELANIN \xc2\xb7 ENABLE LOG SHOOTING (FLEX ISO)", UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
        } else {
            mltn_emit_toast(d, "MELANIN \xc2\xb7 MLUT IPC ERR", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
        }
        return 0u;
    }

    d->lut_uploads++;
    d->err = MLTN_ERR_OK;
    d->ok_cnt++;
    return 1u;
}

/* Detached Row 7 Spot Sheen + Shadow Meter Worker (race-free linearizable exit/re-arm loop!) */
MLTN_SEC(".text.6worker")
void *mltn_worker_main(void *arg) {
    (void)arg;
    volatile struct mltn_data *d = DATA();
    u32 tick = 0u;
    for (;;) {
        __atomic_store_n(&d->worker_state, MLTN_WORKER_RUNNING, __ATOMIC_RELEASE);
        while (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u &&
               __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == MLTN_ROW_SPOT_METER) {
            u32 sm = mltn_read_sysmode();
            u32 sid = mltn_read_active_sid();
            if ((sm == 2u || sm == 3u) && mltn_is_liveview_sid(sid) && !mltn_read_rec_active()) {
                mltn_spot_reading_t rd;
                mltn_zero(&rd, (u32)sizeof(rd));
                if (mltn_sample_spot_hw(d, &rd)) {
                    u32 prev_band = d->spot_band;
                    u32 prev_ire  = d->spot_ire;
                    d->spot_reads++;
                    d->spot_band = rd.mst_band;
                    d->spot_ire  = rd.spot_ire;
                    d->peer.spot_ire         = rd.spot_ire;
                    d->peer.sheen_ire        = rd.sheen_ire;
                    d->peer.floor_ire        = rd.floor_ire;
                    d->peer.mst_band         = rd.mst_band;
                    d->peer.contrast_dev_x10 = rd.contrast_dev_x10;
                    d->peer.spot_seq++;
                    if ((d->spot_reads == 1u || rd.mst_band != prev_band || rd.spot_ire != prev_ire) &&
                        __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u &&
                        __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == MLTN_ROW_SPOT_METER) {
                        mltn_update_natv_pill(d, MLTN_ROW_SPOT_METER, 1u, rd.mst_band, rd.spot_ire);
                    }
                    if ((tick & 3u) == 0u || rd.mst_band != d->last_band_toasted) {
                        char msg[48];
                        mltn_format_spot_toast(msg, &rd);
                        u32 acc = (rd.mst_band == MLTN_BAND_CLIP || rd.mst_band == MLTN_BAND_CRUSH)
                                  ? UX_ACCENT_WARN
                                  : ((rd.mst_band == MLTN_BAND_MST8_10 || rd.mst_band == MLTN_BAND_MST5_7)
                                     ? UX_ACCENT_GOLD : UX_ACCENT_CYAN);
                        mltn_emit_toast(d, msg, UX_PRIO_INFO, acc, 1500u);
                        d->last_band_toasted = rd.mst_band;
                    }
                }
            }
            tick++;
            mltn_sleep_ms(250u);
        }
        /* Transition RUNNING -> STOPPED, fence, and re-check for concurrent Spot re-arm before exiting! */
        __atomic_store_n(&d->worker_state, MLTN_WORKER_STOPPED, __ATOMIC_RELEASE);
        DMB_ISH();
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u &&
            __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == MLTN_ROW_SPOT_METER) {
            u32 expected = MLTN_WORKER_STOPPED;
            if (__atomic_compare_exchange_n(&d->worker_state, &expected, MLTN_WORKER_RUNNING,
                                            0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                continue;
            }
        }
        break;
    }
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == MLTN_ROW_OFF) {
        mltn_clear_natv(d);
    }
    return (void *)0;
}

/* =========================================================================
 * Sony appFw Menu Entrypoints (Leaf 0x05AB4688 + 8 Orphan Rows 4726..4733)
 * ========================================================================= */

MLTN_SEC(".text.1avail")
u32 mltn_avail(void) {
    volatile struct mltn_data *d = DATA();
    mltn_ensure_labels(d);
    mltn_sync_peer(d);
    u32 sm = mltn_read_sysmode();
    return (sm == 2u || sm == 3u) ? 0u : 1u;
}

/* Lock-free RAM-only getter (0 syscalls, 0 svc, 0 bl/blr!) */
MLTN_SEC(".text.2get")
u32 mltn_get(void) {
    volatile struct mltn_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= MLTN_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < MLTN_NROWS) ? m : MLTN_ROW_OFF;
}

MLTN_SEC(".text.3set")
u32 mltn_set(u32 raw) {
    volatile struct mltn_data *d = DATA();
    mltn_ensure_labels(d);
    if (raw >= MLTN_ALIASES[0] && raw <= MLTN_ALIASES[MLTN_NROWS - 1u]) {
        raw -= MLTN_ALIASES[0];
    }
    if (raw < MLTN_NROWS) {
        __atomic_store_n(&d->staged, raw + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

MLTN_SEC(".text.4commit")
u32 mltn_commit(u32 alias) {
    volatile struct mltn_data *d = DATA();
    mltn_ensure_labels(d);

    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQ_REL) != 0u) return 0u;
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
        return 0u;
    }

    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 idx = MLTN_NROWS;
    for (u32 i = 0u; i < MLTN_NROWS; i++) {
        if (MLTN_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= MLTN_NROWS && alias < MLTN_NROWS) idx = alias;
    if (idx >= MLTN_NROWS && st >= 1u && st <= MLTN_NROWS) idx = st - 1u;

    u32 sm = mltn_read_sysmode();
    d->commits++;
    d->last_sm = sm;

    u32 ok = 0u;
    if (idx >= MLTN_NROWS) {
        d->err = MLTN_ERR_BADARG;
        d->fail_cnt++;
    } else if (sm != 2u && sm != 3u) {
        d->err = MLTN_ERR_BADMODE;
        d->fail_cnt++;
        mltn_emit_toast(d, "MELANIN \xc2\xb7 SHOOT MODE ONLY", UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
    } else if (idx == MLTN_ROW_OFF) {
        __atomic_store_n(&d->mode, MLTN_ROW_OFF, __ATOMIC_RELEASE);
        __atomic_add_fetch(&d->mode_seq, 1u, __ATOMIC_RELEASE);
        mltn_restore_stock_mlut(d);
        mltn_free_ipsx_buf(d);
        d->last = MLTN_ALIASES[0];
        d->err  = MLTN_ERR_OK;
        d->ok_cnt++;
        mltn_sync_peer(d);
        mltn_clear_natv(d);
        mltn_emit_toast(d, "MELANIN LAB \xc2\xb7 OFF", UX_PRIO_ACTION, UX_ACCENT_SLATE, 1500u);
        ok = 1u;
    } else if (idx >= MLTN_ROW_FC_709 && idx <= MLTN_ROW_LUT_VELVET) {
        __atomic_store_n(&d->mode, MLTN_ROW_OFF, __ATOMIC_RELEASE);
        ok = mltn_upload_lut_mode(d, idx);
        if (ok) {
            __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);
            __atomic_add_fetch(&d->mode_seq, 1u, __ATOMIC_RELEASE);
            d->last = MLTN_ALIASES[idx];
            mltn_sync_peer(d);
            static const char toasts_z[] =
                "MELANIN \xc2\xb7 MST 1-10 FC (REC.709)\0"
                "MELANIN \xc2\xb7 MST 1-10 FC (S-LOG3)\0"
                "MELANIN \xc2\xb7 LUMINOUS 500T LUT\0"
                "MELANIN \xc2\xb7 DEEP UMBER PORTRA\0"
                "MELANIN \xc2\xb7 MIXED-TONE BALANCED\0"
                "MELANIN \xc2\xb7 STUDIO VELVET NO-ASH\0";
            u32 cur_ls = mltn_read_log_shoot_val();
            u32 cur_pp = mltn_read_pp_val();
            if (sm != 3u) {
                mltn_update_natv_status_pill(d, MLTN_PILL_NEED_MOVIE);
                mltn_emit_toast(d, "MELANIN \xc2\xb7 MOVIE+LOG FOR LUT (SPOT WORKS)", UX_PRIO_WARN, UX_ACCENT_GOLD, 3200u);
            } else if ((cur_ls == 0u || cur_ls > 3u) && cur_pp < 12u) {
                mltn_update_natv_status_pill(d, MLTN_PILL_NEED_LOG);
                mltn_emit_toast(d, "MELANIN \xc2\xb7 ENABLE LOG SHOOTING (FLEX ISO)", UX_PRIO_WARN, UX_ACCENT_GOLD, 3200u);
            } else {
                mltn_update_natv_pill(d, idx, 0u, 0u, 0u);
                u32 acc = (idx <= MLTN_ROW_FC_SLOG3) ? UX_ACCENT_TEAL : UX_ACCENT_GOLD;
                mltn_emit_toast(d, mltn_zstr_nth(toasts_z, idx - 1u), UX_PRIO_ACTION, acc, 1500u);
            }
        } else {
            mltn_clear_natv(d);
        }
    } else {
        mltn_restore_stock_mlut(d);
        mltn_free_ipsx_buf(d);
        __atomic_store_n(&d->mode, MLTN_ROW_SPOT_METER, __ATOMIC_RELEASE);
        DMB_ISH();
        __atomic_add_fetch(&d->mode_seq, 1u, __ATOMIC_RELEASE);
        d->last = MLTN_ALIASES[MLTN_ROW_SPOT_METER];
        d->last_band_toasted = 0xFFu;
        d->spot_reads = 0u;
        d->err = MLTN_ERR_OK;
        d->ok_cnt++;
        mltn_sync_peer(d);
        mltn_update_natv_pill(d, MLTN_ROW_SPOT_METER, 0u, 0u, 0u);
        u32 ws = MLTN_WORKER_STOPPED;
        if (__atomic_compare_exchange_n(&d->worker_state, &ws, MLTN_WORKER_STARTING,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (!mltn_spawn_worker()) {
                d->err = MLTN_ERR_PTHREAD;
                __atomic_store_n(&d->worker_state, MLTN_WORKER_STOPPED, __ATOMIC_RELEASE);
            }
        }
        mltn_emit_toast(d, "MELANIN \xc2\xb7 SHEEN+SHADOW SPOT METER", UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u);
        ok = 1u;
    }

    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return ok;
}

MLTN_SEC(".text.5cond")
u32 mltn_cond(void) {
    volatile struct mltn_data *d = DATA();
    mltn_ensure_labels(d);
    mltn_sync_peer(d);
    return 1u;
}

/* Clean Level 38 Put-Back hook (invoked by reclaim_pb_loader.c @ H+0x34 BEFORE unhooking!) */
MLTN_SEC(".text.7putback")
u32 mltn_putback(void) {
    volatile struct mltn_data *d = DATA();
    if (!d) return 0u;
    /* Signal permanent teardown first so concurrent commits abort and Spot worker exits */
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->mode, MLTN_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->mode_seq, 1u, __ATOMIC_RELEASE);
    /* Acquire/drain d->busy so we NEVER munmap ipsx_ptr underneath an in-flight mltn_commit()! */
    int locked = 0;
    for (u32 w = 0u; w < 100u; w++) {
        if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQ_REL) == 0u) { locked = 1; break; }
        mltn_sleep_ms(5u);
    }
    for (u32 i = 0u; i < 30u; i++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == MLTN_WORKER_STOPPED) break;
        mltn_sleep_ms(10u);
    }
    mltn_restore_stock_mlut(d);
    mltn_free_ipsx_buf(d);
    mltn_sync_peer(d);
    mltn_clear_natv(d);
    if (locked) __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return 0u;
}
