/*
 * shutter_sound_block.c — Volatile RAM-Only Custom Electronic Shutter Sounds
 *                         (`shutter_sound_c2_v1`, Levels 36/37/38)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Disassembly-Proven Ver. 2.01 CP Audio DataFlow Architecture:
 *   - Electronic shutter sound plays on CP (`cpapp-b.bin`) via `AdfSystemSoundTable`
 *     (`0x01230770`), NOT AP ALSA.
 *   - `AdfSystemSoundTable` natively supports raw uncompressed LPCM (`format = 1`:
 *     24,000 Hz, mono, signed 16-bit LE, 64 B aligned + 64 B zero DMA ring tail)
 *     for ALL e-Shutter Pin (`0x0067f7a0`) and Preview Biz (`0x0067f2d6`) requests.
 *   - Dedicated unused volatile DMM pool `0x00070817` (768,000 B in `DmmCfg.bin`)
 *     staged via `dmm_alloc(side=0)` -> `dmm_map("/dev/mem", uncached)` ->
 *     `dmm_dma_copy` (`0x034CB5E8`) -> `dmm_alloc(side=1)` -> `dmm_unmap` + `dmm_free(h0)`.
 *   - Registers all 9 active audible e-Shutter `KindID`s (`2, 3, 8, 10..15`) via
 *     unregister-then-register `adf_sys_set_table` (`0x034C7458`, `format = 1`).
 *   - Strictly honors Silent Mode (`0x07E6F140`), Audio Signals (`0x07E735B8`), and
 *     Audio Volume (`0x07E73600`), restores exact stock ADPCM entries from
 *     `ds_beep_sound_table_t` (`0x07ED2098`) and frees CP DMM on "Off" & Level 38!
 *
 * Exclusive Ver. 2.01 Resource Allocation (100% Dead-Owner, 0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05A9E988 (didx=0x016F, grp=364 < 1425, sid=0x060B, en9=0->1,
 *                  scr20=0x02E1, scr24=0x00F0->0x04B7, stmv=(1,1), in_tab=0,
 *                  sole parent cont cid=0x016E @ 0x05A60218 with vis4c=0, vis4e=0!)
 *   - Native Rows: ALL 8 contiguous rows 0x05A95BD8..0x05A960E0 (aliases 1249..1256,
 *                  grp=364 native -> 0 RB-tree rebinds, 0 clab_rel_ptrs, 0 live-leaf owners!)
 *   - Safety     : 0 B AP RX cave, 0 B CP RX cave, 0 NVRAM, 0 NAND, 0 paid licenses,
 *                  0 FP/SIMD regs, 0 ADRP, 0 ARMv8.1 LSE!
 */
#include "shutter_sound_core.h"

typedef sh_u8  u8;
typedef sh_i16 i16;
typedef sh_u16 u16;
typedef sh_u32 u32;
typedef sh_i32 i32;
typedef sh_u64 u64;
typedef sh_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);
typedef u32   (*sh_fsys_get_mount_drives_t)(void);
typedef int   (*sh_fsys_get_drive_letter_t)(const char *dev);
typedef int   (*sh_fsys_open_t)(const char *path, void **out_hdl, u32 flags);
typedef int   (*sh_fsys_read_t)(void *hdl, void *buf, int size);
typedef int   (*sh_fsys_close_t)(void *hdl);

/* Disassembly-verified Ver. 2.01 appFw.so Audio / DMM ABI structs */
struct adf_set_table_in {
    u8  regist;       /* +0x00: 0=unregister, 1=register */
    u8  pad0[3];      /* +0x01 */
    u32 kind_id;      /* +0x04 */
    u64 phys_addr;    /* +0x08 */
    u64 size;         /* +0x10 */
    u32 priority;     /* +0x18 */
    u32 format;       /* +0x1c: 0=ADPCM, 1=LPCM 24kHz mono s16le */
    u32 cont_flg;     /* +0x20 */
    u32 cont_len;     /* +0x24 */
    u32 cont_first;   /* +0x28 */
    u32 pad1;         /* +0x2c */
};
_Static_assert(sizeof(struct adf_set_table_in) == 0x30u, "adf_set_table_in size");

struct adf_req_in {
    u32 kind_id;      /* +0x00 */
    u32 arg1;         /* +0x04: 1=play */
    u8  sync;         /* +0x08: 1=synchronous UIPC wait */
    u8  pad[3];       /* +0x09 */
};
_Static_assert(sizeof(struct adf_req_in) == 0x0Cu, "adf_req_in size");

struct dmm_alloc_in {
    u32 pool_id;      /* +0x00: 0x00070817 */
    u32 side;         /* +0x04: 0=AP, 1=CP */
};

struct dmm_alloc_out {
    u32 pool_id;      /* +0x00 */
    u32 handle;       /* +0x04 */
    u64 phys_addr;    /* +0x08 */
    u32 size;         /* +0x10 */
    u32 id2;          /* +0x14 */
    u32 err;          /* +0x18 */
    u32 pad;          /* +0x1c */
};
_Static_assert(sizeof(struct dmm_alloc_out) == 0x20u, "dmm_alloc_out size");

struct dmm_map_in {
    const char *dev;  /* +0x00: "/dev/mem" */
    u64 phys_addr;    /* +0x08 */
    u32 size;         /* +0x10 */
    u8  cached;       /* +0x14: 0=O_SYNC uncached */
    u8  pad[3];       /* +0x15 */
};

struct dmm_map_out {
    u64 va;           /* +0x00 */
    u32 size;         /* +0x08 */
    i32 fd;           /* +0x0c */
    u64 mmap_base;    /* +0x10 */
    u32 mmap_len;     /* +0x18 */
    u32 pad0;         /* +0x1c */
    u32 err;          /* +0x20 */
    u32 pad1;         /* +0x24 */
};
_Static_assert(sizeof(struct dmm_map_out) == 0x28u, "dmm_map_out size");

struct dmm_unmap_in {
    u64 mmap_base;    /* +0x00 */
    u32 mmap_len;     /* +0x08 */
    i32 fd;           /* +0x0c */
};
_Static_assert(sizeof(struct dmm_unmap_in) == 0x10u, "dmm_unmap_in size");

struct dmm_dma_copy_in {
    u32 src_handle;   /* +0x00 */
    u32 src_id2;      /* +0x04 */
    u32 dst_handle;   /* +0x08 */
    u32 dst_id2;      /* +0x0c */
    u32 size;         /* +0x10 */
};
_Static_assert(sizeof(struct dmm_dma_copy_in) == 0x14u, "dmm_dma_copy_in size");

struct adf_set_asig_in {
    u32 audio_sig;     /* +0x00: 0=ON, 1=SHUTTER_ONLY, 2=OTHER_ONLY, 3=OFF */
    u32 silent_mode;   /* +0x04: 0=SILENT_ON, 1=SILENT_OFF */
    u32 shutter_field; /* +0x08: *(u32*)(appFw + 0x07E6F200) */
};
_Static_assert(sizeof(struct adf_set_asig_in) == 0x0Cu, "adf_set_asig_in size");

typedef void (*adf_set_table_t)(const struct adf_set_table_in *in, u32 *out_err);
typedef void (*adf_request_t)(const struct adf_req_in *in, u32 *out_err);
typedef void (*adf_set_asig_t)(const struct adf_set_asig_in *in, u32 *out_err);
typedef void (*dmm_alloc_t)(const struct dmm_alloc_in *in, struct dmm_alloc_out *out);
typedef void (*dmm_free_t)(const u32 *handle, u32 *out_err);
typedef void (*dmm_map_t)(const struct dmm_map_in *in, struct dmm_map_out *out);
typedef void (*dmm_unmap_t)(const struct dmm_unmap_in *in, u32 *out_err);
typedef void (*dmm_dma_copy_t)(const struct dmm_dma_copy_in *in, u32 *out_err);

struct shutter_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "shutter_sound_pool.h"
#else
#ifndef SHUTTER_NLABELS
#define SHUTTER_NLABELS 9u
static const u32 SHUTTER_ALIASES[SHUTTER_NROWS] = {
    1249u, 1250u, 1251u, 1252u, 1253u, 1254u, 1255u, 1256u
};
#endif
#endif

#include "ux_toast_bus.h"

/* Fresh dedicated UXMB source ID (31 = HWCTRL, 32 = SWIPE; 33 = SHUTTER_SOUND) */
#define UX_SRC_SHUTTER_SOUND     33u

#define SHUTTER_WORKER_STOPPED   0u
#define SHUTTER_WORKER_STARTING  1u
#define SHUTTER_WORKER_RUNNING   2u

#define SHUTTER_TOAST_STD_MS     1800u
#define SHUTTER_TOAST_WARN_MS    2600u

/* Scratch mmap size: 256 KiB SD WAV read buffer + 80 KiB 24 kHz PCM16 staging = 384 KiB */
#define SHUTTER_SCRATCH_BYTES    (384ULL * 1024ULL)
#define SHUTTER_SCRATCH_PCM_OFF  (262144ULL)

/* Linux AArch64 ABI syscall numbers */
#define SH_AT_FDCWD              (-100L)
#define SH_NR_OPENAT             56L
#define SH_NR_CLOSE              57L
#define SH_NR_READ               63L
#define SH_NR_PWRITE64           68L
#define SH_NR_NANOSLEEP          101L
#define SH_NR_CLOCK_GETTIME      113L
#define SH_NR_MUNMAP             215L
#define SH_NR_MMAP               222L

#define SH_O_RDONLY              0L
#define SH_O_RDWR                2L

/* Standardized 64-byte Level 37 PIC block header at offset 0x00 of pb_block */
struct shutter_hdr {
    u32 magic, version; /* +0x00: 'SHSN', +0x04: 1 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4096 B RW anonymous volatile control page */
    u32 e_avail;        /* +0x18: 0x40 (pinned in .text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 8 */
    u32 e_worker;       /* +0x30: shutter_worker_main */
    u32 e_teardown;     /* +0x34: shutter_teardown_sync (guaranteed L38 stock restore!) */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct shutter_hdr) == 0x40u, "shutter_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct shutter_hdr, magic)      == 0x00u, "hdr.magic");
_Static_assert(__builtin_offsetof(struct shutter_hdr, version)    == 0x04u, "hdr.version");
_Static_assert(__builtin_offsetof(struct shutter_hdr, base)       == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct shutter_hdr, data)       == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct shutter_hdr, e_avail)    == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct shutter_hdr, e_worker)   == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct shutter_hdr, e_teardown) == 0x34u, "hdr.e_teardown");

/*
 * 4096 B anonymous RW volatile control & telemetry page (H.data).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 read-only diagnostics.
 */
struct shutter_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 mode;               /* +0x24 (dw[9]): 0=Off, 1..5=Built-in, 6=SD Custom WAV */
    u32 reload_gen;         /* +0x28 (dw[10]): monotonic reload trigger */
    u32 preview_req;        /* +0x2c (dw[11]): 1 = pending 1-click preview */
    u32 teardown_done;      /* +0x30 (dw[12]): 1 once stock restore + DMM free done */
    u32 cp_registered;      /* +0x34 (dw[13]): 1 when 9 e-Shutter KindIDs use LPCM */
    u32 dmm_cp_handle;      /* +0x38 (dw[14]): persistent CP DMM handle (0 when freed) */
    u32 pcm_bytes;          /* +0x3c (dw[15]): uploaded aligned LPCM byte length */
    u32 upload_calls;       /* +0x40 (dw[16]): successful DMM DMA uploads */
    u32 reg_calls;          /* +0x44 (dw[17]): adf_sys_set_table invocations */
    u32 preview_calls;      /* +0x48 (dw[18]): adf_sys_request preview plays */
    u32 wav_err;            /* +0x4c (dw[19]): last SD WAV status code */

    /* 0x50+: Extended live state */
    u32 dmm_cp_id2;
    u32 dmm_cp_size;
    u64 dmm_cp_phys;
    u32 last_silent;
    u32 last_asig;
    u32 last_avol;
    u32 last_audio_ok;
    u32 ticks;
    u32 worker_spawns;
    u32 worker_exits;
    u32 mmap_live;
    u32 cp_audio_override;  /* 1 when volatile CP-only 0x034C73D8 shutter channel is active */
    u32 saved_asig;         /* original Sony audio_sig to restore on Off / Silent ON / L38 */
    u32 capture_calls;      /* Wave 40: real Electronic Shutter capture plays (SID 0x10c/0x344/0xf27) */
    u32 last_still_stat;    /* previous PRM 0x0180 (0x07E5D5F0) byte for Dial Switch SFX edge detection */
    u32 last_sysmode;       /* last sampled system_mode (2=Stills, 3=Movie) */
    u32 last_interval_rec;  /* last sampled PRM 0x0145 interval_rec_state (0x07E5C280) */
    u32 dial_sfx_en;        /* Wave 40: 1 = Mode-Dial Switch Chime ON (Movie <-> Stills) */
    u32 dial_calls;         /* Wave 40: total Mode-Dial Switch SFX plays */
    u32 last_cap_active;    /* previous real capture flag (SID 0x10c || SID 0x344) */
    u32 last_burst_rem;     /* previous SID 0xf27 remaining shot count for continuous burst */
    u32 last_shutter_type;  /* previous SID 0x5e7 (0=Mech, 1=Elec, 2=Auto) */
    u32 dial_inited;        /* 1 once initial sysmode/still_stat baseline is latched */
    u32 dial_debounce;      /* 5 ms ticks remaining before next Dial Switch SFX can fire */
    u32 burst_cooldown;     /* 5 ms ticks remaining before next burst frame sound */
    u64 libobj_base;
    shutter_fsm_t fsm;
    u64 rec[2u * SHUTTER_NLABELS];
};

_Static_assert(__builtin_offsetof(struct shutter_data, shutdown)      == 0x1Cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct shutter_data, worker_state)  == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct shutter_data, mode)          == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct shutter_data, reload_gen)    == 0x28u, "dw[10] reload_gen");
_Static_assert(__builtin_offsetof(struct shutter_data, preview_req)   == 0x2Cu, "dw[11] preview_req");
_Static_assert(__builtin_offsetof(struct shutter_data, teardown_done) == 0x30u, "dw[12] teardown_done");
_Static_assert(__builtin_offsetof(struct shutter_data, cp_registered) == 0x34u, "dw[13] cp_registered");
_Static_assert(__builtin_offsetof(struct shutter_data, dmm_cp_handle) == 0x38u, "dw[14] dmm_cp_handle");
_Static_assert(sizeof(struct shutter_data) <= 4096u, "shutter_data must fit inside 4096 B page");

static inline int sh_is_removable_sd_dev(const char *s) {
    if (!s) return 0;
    if (s[0] == '/' && s[1] == 'n' && s[2] == 'o' && s[3] == 'n' && s[4] == 'd' &&
        s[5] == 'e' && s[6] == 'v' && s[7] == '/' && s[8] == 'r' && s[9] == 'm' &&
        s[10] >= '0' && s[10] <= '3' && s[11] == '\0') return 1;
    if (s[0] != '/' || s[1] != 'd' || s[2] != 'e' || s[3] != 'v' || s[4] != '/') return 0;
    if (s[5] == 'm' && s[6] == 'm' && s[7] == 'c' &&
        (s[8] == 'a' || s[8] == 'b' || s[8] == 'c')) return 1;
    if (s[5] == 'm' && s[6] == 's' && s[7] == 's' && s[8] == 'd' &&
        s[9] == 'a' && s[10] == 'd' && s[11] == 'p') return 1;
    return 0;
}

static inline char sh_norm_sd_drive(int raw_letter, u32 mount_mask, int have_mask) {
    char c = (char)(raw_letter & 0xFF);
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c < 'A' || c > 'Z') return '\0';
    if (have_mask && ((mount_mask >> (u32)(c - 'A')) & 1u) == 0u) return '\0';
    return c;
}

static inline const char *sh_zstr_nth(const char *tbl, u32 idx) {
    while (idx > 0u) { while (*tbl != '\0') tbl++; tbl++; idx--; }
    return tbl;
}

/* Ver. 2.01 libInfraFsys.so removable-only SD probe (/dev/mmcaa..mssdadp1 + 0x07E5D0F8, 0 NAND!) */
static inline char sh_fsys_probe_sd_drive(sh_fsys_get_drive_letter_t get_drv,
                                          sh_fsys_get_mount_drives_t get_mask,
                                          const volatile u8 *media_slots_3x70) {
    static const char sd_devs_z[] =
        "/nondev/rm2\0"   "/nondev/rm1\0"   "/nondev/rm3\0"
        "/dev/mmcaa\0"    "/dev/mmca\0"     "/dev/mmcab\0"    "/dev/mmcac\0"    "/dev/mmcad\0"
        "/dev/mmcba\0"    "/dev/mmcb\0"     "/dev/mmcbb\0"    "/dev/mmcbc\0"    "/dev/mmcbd\0"
        "/dev/mmcca\0"    "/dev/mmcc\0"     "/dev/mssdadp0\0" "/dev/mssdadp1\0";
    if (!get_drv) return '\0';
    int have_mask = get_mask ? 1 : 0;
    u32 mask = have_mask ? get_mask() : 0u;
    for (u32 i = 0u; i < 17u; i++) {
        char drv = sh_norm_sd_drive(get_drv(sh_zstr_nth(sd_devs_z, i)), mask, have_mask);
        if (drv != '\0') return drv;
    }
    if (media_slots_3x70) {
        int slot_chk = (have_mask && mask != 0u) ? 1 : 0;
        for (u32 s = 0u; s < 3u; s++) {
            const volatile u8 *ent = media_slots_3x70 + s * 0x70u;
            char sdev[24];
            for (u32 j = 0u; j < 21u; j++) {
                sdev[j] = (char)ent[4u + j];
                if (sdev[j] == '\0') break;
            }
            sdev[21] = '\0';
            if (sdev[0] == '/' && sdev[1] == 'd' && sdev[5] == 'n' && sdev[6] == 'f') continue;
            u32 mtype = (u32)ent[0x1cu] | ((u32)ent[0x1du] << 8u) |
                        ((u32)ent[0x1eu] << 16u) | ((u32)ent[0x1fu] << 24u);
            if (mtype != 3u && mtype != 9u && !sh_is_removable_sd_dev(sdev)) continue;
            char sdrv = sh_norm_sd_drive((int)ent[0x19u], mask, slot_chk);
            if (sdrv != '\0') return sdrv;
        }
    }
    return '\0';
}

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct shutter_hdr H = {
    SHUTTER_MAGIC, SHUTTER_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, SHUTTER_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct shutter_data *)H.data)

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
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b,
                  x2 __asm__("x2") = c, x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}

static void sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)sc2(SH_NR_NANOSLEEP, (long)&ts, 0L);
}

static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

/* True ONLY on a live booted im.elf camera (ScreenManager singleton allocated);
 * strictly FALSE in offline/headless QEMU smoke harness -> 0 accidental DMM/UIPC calls! */
static int camera_runtime_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    return (mgr >= 0x10000ULL) ? 1 : 0;
}

static u64 resolve_libobj_base(volatile struct shutter_data *d) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    u64 lb = d->libobj_base;
    if (lb >= 0x10000ULL && (lb & 0xFFFULL) == 0ULL) return lb;
    if (H.base < 0x10000ULL || !prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0ULL;
    u64 got_dl = *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT);
    if (got_dl < 0x10000ULL) return 0ULL;
    u64 a = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, s_inst);
    if (!a || a <= LIBOBJ_INST) return 0ULL;
    lb = a - LIBOBJ_INST;
    if ((lb & 0xFFFULL) != 0ULL) return 0ULL;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u)) return 0ULL;
    d->libobj_base = lb;
    return lb;
}

static void hw_read_audio_state(volatile struct shutter_data *d,
                                u32 *out_sm, u32 *out_sig, u32 *out_vol, u32 *out_vol_en) {
    *out_sm = SHUTTER_SILENT_ON;
    *out_sig = SHUTTER_ASIG_OFF;
    *out_vol = 0u;
    *out_vol_en = 0u;
    if (!camera_runtime_ready()) return;
    if (!prologue_ok(H.base, APPFW_GETTER_SILENT_MODE, G_SILENT_MODE, 5u) ||
        !prologue_ok(H.base, APPFW_GETTER_AUDIO_SIG,   G_AUDIO_SIG,   5u) ||
        !prologue_ok(H.base, APPFW_GETTER_AUDIO_VOL,   G_AUDIO_VOL,   5u)) {
        return;
    }
    u32 sm     = *(const volatile u32 *)(H.base + APPFW_SILENT_MODE_OFF);
    u32 sig    = *(const volatile u32 *)(H.base + APPFW_AUDIO_SIG_OFF);
    u32 vol    = *(const volatile u32 *)(H.base + APPFW_AUDIO_VOL_OFF);
    /* Ver. 2.01 ILCE-7CM2 ROM feature 0x42e (Audio signals volume) is permanently disabled (0);
     * never read menu leaf 0x05A53430+0x3E at runtime because sibling mods may repurpose that leaf! */
    u32 vol_en = 0u;
    u32 ok     = shutter_audio_allowed_ex(sm, sig, vol, vol_en);
    d->last_silent   = sm;
    d->last_asig     = sig;
    d->last_avol     = vol;
    d->last_audio_ok = ok;
    *out_sm     = sm;
    *out_sig    = sig;
    *out_vol    = vol;
    *out_vol_en = vol_en;
}

static u32 hw_read_audio_allowed(volatile struct shutter_data *d) {
    u32 sm, sig, vol, vol_en;
    hw_read_audio_state(d, &sm, &sig, &vol, &vol_en);
    return shutter_audio_allowed_ex(sm, sig, vol, vol_en);
}

/* Volatile CP-only audio_sig IPC (0x034C73D8 -> UIPC 0x200d, 0x032a, 0 NVRAM!):
 * opens ONLY the CP shutter audio gate (AUDIO_SIGNALS_SHUTTER = 1) while Silent Mode == OFF,
 * keeping AF/UI beeps muted and restoring exact user audio_sig on Off / Silent ON / L38! */
__attribute__((noinline))
static int hw_enable_cp_shutter_audio(volatile struct shutter_data *d, u32 cur_sig) {
    if (!camera_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_SET_AUDIO_SIGNALS_IPC, G_SET_AUDIO_SIG, 6u) ||
        !prologue_ok(H.base, APPFW_GETTER_SHUTTER_FIELD,  G_SHUTTER_FIELD, 5u)) {
        return 0;
    }
    if (!d->cp_audio_override) {
        d->saved_asig = cur_sig;
    }
    struct adf_set_asig_in in;
    u32 err = 0u;
    in.audio_sig     = SHUTTER_ASIG_SHUTTER_ONLY;
    in.silent_mode   = SHUTTER_SILENT_OFF;
    in.shutter_field = *(const volatile u32 *)(H.base + APPFW_SHUTTER_FIELD_OFF);
    APPFW_FN(adf_set_asig_t, APPFW_SET_AUDIO_SIGNALS_IPC)(&in, &err);
    if (err == 0u) {
        d->cp_audio_override = 1u;
        return 1;
    }
    return 0;
}

__attribute__((noinline))
static void hw_restore_cp_audio_sig(volatile struct shutter_data *d, u32 cur_sm) {
    if (!d->cp_audio_override) return;
    if (camera_runtime_ready() &&
        prologue_ok(H.base, APPFW_SET_AUDIO_SIGNALS_IPC, G_SET_AUDIO_SIG, 6u) &&
        prologue_ok(H.base, APPFW_GETTER_SHUTTER_FIELD,  G_SHUTTER_FIELD, 5u)) {
        struct adf_set_asig_in in;
        u32 err = 0u;
        in.audio_sig     = d->saved_asig;
        in.silent_mode   = cur_sm;
        in.shutter_field = *(const volatile u32 *)(H.base + APPFW_SHUTTER_FIELD_OFF);
        APPFW_FN(adf_set_asig_t, APPFW_SET_AUDIO_SIGNALS_IPC)(&in, &err);
    }
    d->cp_audio_override = 0u;
}

static void shutter_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_SHUTTER_SOUND, prio, accent, dur_ms,
                            UX_TF_REPLACE_SRC, msg);
    }
}

static void *sh_plt_fallback(u64 plt_off) {
    if (!camera_runtime_ready() || plt_off == 0ULL) return (void *)0;
    const volatile u32 *p = (const volatile u32 *)(H.base + plt_off);
    if (p[3] != 0xD61F0220u) return (void *)0;
    return (void *)(H.base + plt_off);
}

/* Read-only SD card WAV loader: Ver. 2.01 libInfraFsys.so (/dev/mmcaa..mssdadp1, 0 NAND,
 * 0 R_AARCH64_ABS64 relocs!), with POSIX /mnt/sd fallback ONLY when Fsys is absent. */
__attribute__((noinline))
static u32 hw_read_sd_wav(u8 *dst, u32 cap, u32 *out_len) {
    static const char s_gdl[]   = "Fsys_GetDriveLetter";
    static const char s_gmd[]   = "Fsys_GetMountDrives";
    static const char s_open[]  = "Fsys_Open";
    static const char s_read[]  = "Fsys_Read";
    static const char s_close[] = "Fsys_Close";
    static const char rel_z[]   = ":/PRIVATE/CINEMALAB/SHUTTER.WAV\0:/PRIVATE/CINEMALAB/shutter.wav\0";
    static const char pos_z[]   =
        "/mnt/sd/PRIVATE/CINEMALAB/SHUTTER.WAV\0"
        "/mnt/sd/PRIVATE/CINEMALAB/shutter.wav\0"
        "/mnt/sd0/PRIVATE/CINEMALAB/SHUTTER.WAV\0"
        "/mnt/sd0/PRIVATE/CINEMALAB/shutter.wav\0";

    *out_len = 0u;

    sh_fsys_get_drive_letter_t fn_gdl = (sh_fsys_get_drive_letter_t)0;
    sh_fsys_get_mount_drives_t fn_gmd = (sh_fsys_get_mount_drives_t)0;
    sh_fsys_open_t             fn_opn = (sh_fsys_open_t)0;
    sh_fsys_read_t             fn_rd  = (sh_fsys_read_t)0;
    sh_fsys_close_t            fn_cls = (sh_fsys_close_t)0;
    if (H.base >= 0x10000ULL && prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u) &&
        *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
        fn_gdl = (sh_fsys_get_drive_letter_t)dl((void *)0, s_gdl);
        fn_gmd = (sh_fsys_get_mount_drives_t)dl((void *)0, s_gmd);
        fn_opn = (sh_fsys_open_t)dl((void *)0, s_open);
        fn_rd  = (sh_fsys_read_t)dl((void *)0, s_read);
        fn_cls = (sh_fsys_close_t)dl((void *)0, s_close);
    }
    if (!fn_gdl) fn_gdl = (sh_fsys_get_drive_letter_t)sh_plt_fallback(APPFW_PLT_FSYS_GET_DRV);
    if (!fn_opn) fn_opn = (sh_fsys_open_t)sh_plt_fallback(APPFW_PLT_FSYS_OPEN);
    if (!fn_rd)  fn_rd  = (sh_fsys_read_t)sh_plt_fallback(APPFW_PLT_FSYS_READ);
    if (!fn_cls) fn_cls = (sh_fsys_close_t)sh_plt_fallback(APPFW_PLT_FSYS_CLOSE);

    if (fn_gdl && fn_opn && fn_rd && fn_cls) {
        const volatile u8 *slots = prologue_ok(H.base, APPFW_GETTER_MEDIA_SLOTS, G_MEDIA_SLOTS, 5u)
                                 ? (const volatile u8 *)(H.base + APPFW_MEDIA_SLOTS_OFF)
                                 : (const volatile u8 *)0;
        char drv = sh_fsys_probe_sd_drive(fn_gdl, fn_gmd, slots);
        if (drv == '\0') return SHUTTER_WAV_ERR_NOT_FOUND; /* FAIL CLOSED: 0 NAND! */
        void *hdl = (void *)0;
        for (u32 k = 0u; k < 2u; k++) {
            char fpath[48];
            const char *suf = sh_zstr_nth(rel_z, k);
            fpath[0] = drv;
            u32 pi = 1u;
            while (suf[pi - 1u] != '\0' && pi + 1u < (u32)sizeof(fpath)) {
                fpath[pi] = suf[pi - 1u];
                pi++;
            }
            fpath[pi] = '\0';
            if (fn_opn(fpath, &hdl, 0x01u /* RDONLY */) == 0 && hdl) break;
            hdl = (void *)0;
        }
        if (!hdl) return SHUTTER_WAV_ERR_NOT_FOUND;
        u32 total = 0u;
        while (total < cap) {
            u32 chunk = cap - total;
            if (chunk > 32768u) chunk = 32768u;
            int r = fn_rd(hdl, (void *)(dst + total), (int)chunk);
            if (r <= 0) break;
            total += (u32)r;
        }
        u8 extra = 0u;
        int more = fn_rd(hdl, &extra, 1);
        (void)fn_cls(hdl);
        if (more > 0) return SHUTTER_WAV_ERR_TOO_LARGE;
        *out_len = total;
        return SHUTTER_WAV_OK;
    }

    /* POSIX fallback strictly ONLY when libInfraFsys.so is absent */
    long fd = -1L;
    for (u32 i = 0u; i < 4u; i++) {
        fd = sc3(SH_NR_OPENAT, SH_AT_FDCWD, (long)sh_zstr_nth(pos_z, i), SH_O_RDONLY);
        if (fd >= 0L) break;
    }
    if (fd < 0L) return SHUTTER_WAV_ERR_NOT_FOUND;

    u32 total = 0u;
    while (total < cap) {
        long r = sc3(SH_NR_READ, fd, (long)(dst + total), (long)(cap - total));
        if (r <= 0L) break;
        total += (u32)r;
    }
    u8 extra = 0u;
    long more = sc3(SH_NR_READ, fd, (long)&extra, 1L);
    (void)sc1(SH_NR_CLOSE, fd);
    if (more > 0L) return SHUTTER_WAV_ERR_TOO_LARGE;
    *out_len = total;
    return SHUTTER_WAV_OK;
}

/* Free persistent CP DMM buffer (MUST only be called AFTER unregister/restore of CP table!) */
__attribute__((noinline))
static void hw_free_cp_dmm(volatile struct shutter_data *d) {
    u32 h = d->dmm_cp_handle;
    if (h == 0u) return;
    if (camera_runtime_ready() && prologue_ok(H.base, APPFW_DMM_FREE, G_DMM_FREE, 6u)) {
        u32 fh = h;
        u32 ferr = 0u;
        APPFW_FN(dmm_free_t, APPFW_DMM_FREE)(&fh, &ferr);
    }
    d->dmm_cp_handle = 0u;
    d->dmm_cp_id2    = 0u;
    d->dmm_cp_size   = 0u;
    d->dmm_cp_phys   = 0ULL;
    d->pcm_bytes     = 0u;
}

/* Upload aligned 24 kHz mono LPCM (+64 B zero tail) to CP DMM pool 0x00070817 via DMA copy */
__attribute__((noinline))
static int hw_upload_pcm_to_cp(volatile struct shutter_data *d, const i16 *pcm, u32 n_aligned_samples) {
    static const char s_devmem[] = "/dev/mem";
    if (!camera_runtime_ready() || !pcm || n_aligned_samples == 0u || n_aligned_samples > SHUTTER_MAX_PCM_SAMPLES) {
        return 0;
    }
    if (!prologue_ok(H.base, APPFW_DMM_ALLOC,    G_DMM_ALLOC,    6u) ||
        !prologue_ok(H.base, APPFW_DMM_FREE,     G_DMM_FREE,     6u) ||
        !prologue_ok(H.base, APPFW_DMM_MAP,      G_DMM_MAP,      6u) ||
        !prologue_ok(H.base, APPFW_DMM_UNMAP,    G_DMM_UNMAP,    6u) ||
        !prologue_ok(H.base, APPFW_DMM_DMA_COPY, G_DMM_DMA_COPY, 6u)) {
        d->err = 11u;
        return 0;
    }

    u32 pcm_bytes = n_aligned_samples * 2u;
    u32 dma_bytes = pcm_bytes + (SHUTTER_TAIL_SAMPLES * 2u);
    if (dma_bytes > SHUTTER_DMM_POOL_BYTES) {
        d->err = 12u;
        return 0;
    }

    if (d->dmm_cp_handle == 0u) {
        struct dmm_alloc_in in_cp;
        struct dmm_alloc_out out_cp;
        shutter_zero_bytes(&out_cp, (u32)sizeof(out_cp));
        in_cp.pool_id = SHUTTER_DMM_POOL_BEEP;
        in_cp.side    = 1u; /* CP side */
        APPFW_FN(dmm_alloc_t, APPFW_DMM_ALLOC)(&in_cp, &out_cp);
        if (out_cp.err != 0u || out_cp.handle == 0u || out_cp.phys_addr < 0x10000000ULL || out_cp.size < dma_bytes) {
            if (out_cp.handle != 0u) {
                u32 fh = out_cp.handle, fe = 0u;
                APPFW_FN(dmm_free_t, APPFW_DMM_FREE)(&fh, &fe);
            }
            d->err = 13u;
            return 0;
        }
        d->dmm_cp_handle = out_cp.handle;
        d->dmm_cp_id2    = out_cp.id2;
        d->dmm_cp_phys   = out_cp.phys_addr;
        d->dmm_cp_size   = out_cp.size;
    } else if (d->dmm_cp_size < dma_bytes) {
        d->err = 14u;
        return 0;
    }

    struct dmm_alloc_in in_ap;
    struct dmm_alloc_out out_ap;
    shutter_zero_bytes(&out_ap, (u32)sizeof(out_ap));
    in_ap.pool_id = SHUTTER_DMM_POOL_BEEP;
    in_ap.side    = 0u; /* AP side */
    APPFW_FN(dmm_alloc_t, APPFW_DMM_ALLOC)(&in_ap, &out_ap);
    if (out_ap.err != 0u || out_ap.handle == 0u || out_ap.phys_addr < 0x10000000ULL || out_ap.size < dma_bytes) {
        if (out_ap.handle != 0u) {
            u32 fh = out_ap.handle, fe = 0u;
            APPFW_FN(dmm_free_t, APPFW_DMM_FREE)(&fh, &fe);
        }
        d->err = 15u;
        return 0;
    }

    struct dmm_map_in min;
    struct dmm_map_out mout;
    shutter_zero_bytes(&min,  (u32)sizeof(min));
    shutter_zero_bytes(&mout, (u32)sizeof(mout));
    min.dev       = s_devmem;
    min.phys_addr = out_ap.phys_addr;
    min.size      = dma_bytes;
    min.cached    = 0u;
    APPFW_FN(dmm_map_t, APPFW_DMM_MAP)(&min, &mout);

    int ok = 0;
    if (mout.err == 0u && mout.va >= 0x10000ULL) {
        volatile i16 *dst16 = (volatile i16 *)mout.va;
        u32 total_samples = n_aligned_samples + SHUTTER_TAIL_SAMPLES;
        for (u32 i = 0u; i < total_samples; i++) {
            dst16[i] = pcm[i];
        }
        __asm__ volatile("dsb sy" ::: "memory");

        struct dmm_dma_copy_in din;
        u32 dma_err = 0xFFFFFFFFu;
        din.src_handle = out_ap.handle;
        din.src_id2    = out_ap.id2;
        din.dst_handle = d->dmm_cp_handle;
        din.dst_id2    = d->dmm_cp_id2;
        din.size       = dma_bytes;
        APPFW_FN(dmm_dma_copy_t, APPFW_DMM_DMA_COPY)(&din, &dma_err);
        if (dma_err == 0u) {
            d->pcm_bytes = pcm_bytes;
            d->upload_calls++;
            ok = 1;
        } else {
            d->err = 16u;
        }

        struct dmm_unmap_in uin;
        u32 uerr = 0u;
        uin.mmap_base = mout.mmap_base;
        uin.mmap_len  = mout.mmap_len;
        uin.fd        = mout.fd;
        APPFW_FN(dmm_unmap_t, APPFW_DMM_UNMAP)(&uin, &uerr);
    } else {
        d->err = 17u;
    }

    {
        u32 fh = out_ap.handle, fe = 0u;
        APPFW_FN(dmm_free_t, APPFW_DMM_FREE)(&fh, &fe);
    }
    return ok;
}

__attribute__((noinline))
static int hw_prepare_and_upload_mode(volatile struct shutter_data *d, u32 mode) {
    if (!camera_runtime_ready()) return 0;
    long mem = sc6(SH_NR_MMAP, 0L, (long)SHUTTER_SCRATCH_BYTES,
                   3L /* PROT_READ|PROT_WRITE */, 0x22L /* MAP_PRIVATE|MAP_ANON */, -1L, 0L);
    if (mem < 0L || (u64)mem < 0x10000ULL) {
        d->err = 20u;
        return 0;
    }
    d->mmap_live = 1u;

    u8  *wav_buf = (u8 *)mem;
    i16 *pcm_buf = (i16 *)((u8 *)mem + SHUTTER_SCRATCH_PCM_OFF);
    u32 n_samples = 0u;

    if ((mode >= SHUTTER_ROW_LEICA && mode <= SHUTTER_ROW_CONTAX) || mode == SHUTTER_SYNTH_DIAL_CHIME) {
        d->wav_err = SHUTTER_WAV_OK;
        n_samples = shutter_synth_preset(mode, pcm_buf, SHUTTER_BUF_CAP_SAMPLES);
    } else if (mode == SHUTTER_ROW_SD_WAV) {
        u32 flen = 0u;
        u32 rrc = hw_read_sd_wav(wav_buf, SHUTTER_WAV_MAX_FILE_BYTES, &flen);
        if (rrc != SHUTTER_WAV_OK) {
            d->wav_err = rrc;
            if (rrc == SHUTTER_WAV_ERR_NOT_FOUND) {
                shutter_emit_toast("SD SHUTTER.WAV NOT FOUND", UX_PRIO_WARN, UX_ACCENT_WARN, SHUTTER_TOAST_WARN_MS);
            } else {
                shutter_emit_toast("SD SHUTTER.WAV TOO LARGE (>256K)", UX_PRIO_WARN, UX_ACCENT_WARN, SHUTTER_TOAST_WARN_MS);
            }
        } else {
            shutter_wav_info_t info;
            u32 prc = shutter_parse_wav_to_24k_mono(wav_buf, flen, pcm_buf, SHUTTER_BUF_CAP_SAMPLES, &info);
            d->wav_err = prc;
            if (prc == SHUTTER_WAV_OK) {
                n_samples = info.out_samples;
            } else {
                shutter_emit_toast("SD WAV INVALID (PCM16 8-96K)", UX_PRIO_WARN, UX_ACCENT_WARN, SHUTTER_TOAST_WARN_MS);
            }
        }
    }

    int ok = 0;
    if (n_samples > 0u) {
        ok = hw_upload_pcm_to_cp(d, pcm_buf, n_samples);
    }

    (void)sc2(SH_NR_MUNMAP, mem, (long)SHUTTER_SCRATCH_BYTES);
    d->mmap_live = 0u;
    return ok;
}

/* Register all 9 active e-Shutter KindIDs as LPCM (format = 1) using unregister-then-register */
__attribute__((noinline))
static int hw_register_lpcm_slots(volatile struct shutter_data *d) {
    if (!camera_runtime_ready()) return 0;
    if (d->dmm_cp_handle == 0u || d->dmm_cp_phys < 0x10000000ULL || d->pcm_bytes == 0u) return 0;
    if (!prologue_ok(H.base, APPFW_ADF_SET_TABLE, G_ADF_SET_TABLE, 6u)) return 0;

    int tbl_ok = prologue_ok(H.base, APPFW_GETTER_BEEP_TABLE, G_BEEP_TABLE, 5u);
    const volatile u8 *btbl = tbl_ok ? (const volatile u8 *)(H.base + APPFW_BEEP_TABLE_OFF) : (const volatile u8 *)0;
    adf_set_table_t fn = APPFW_FN(adf_set_table_t, APPFW_ADF_SET_TABLE);

    int all_ok = 1;
    for (u32 i = 0u; i < SHUTTER_SLOT_COUNT; i++) {
        u32 bidx = SHUTTER_SLOTS[i].beep_idx;
        u32 kid  = SHUTTER_SLOTS[i].kind_id;
        u32 prio = 1u;
        if (btbl) {
            u8 p = btbl[bidx * 0xB0u + 0x00u];
            if (p != 0u) prio = (u32)p;
        }

        struct adf_set_table_in in;
        u32 err = 0u;
        shutter_zero_bytes(&in, (u32)sizeof(in));
        in.regist    = 0u; /* Unregister first (mandatory per CP CheckParam 0x00680942!) */
        in.kind_id   = kid;
        fn(&in, &err);
        d->reg_calls++;

        in.regist     = 1u;
        in.kind_id    = kid;
        in.phys_addr  = d->dmm_cp_phys;
        in.size       = (u64)d->pcm_bytes;
        in.priority   = prio;
        in.format     = SHUTTER_ADF_FMT_LPCM;
        in.cont_flg   = 0u;
        in.cont_len   = 0u;
        in.cont_first = 0u;
        err = 0u;
        fn(&in, &err);
        d->reg_calls++;
        if (err != 0u) {
            all_ok = 0;
            d->err = 30u;
        }
    }
    if (all_ok) {
        __atomic_store_n(&d->cp_registered, 1u, __ATOMIC_RELEASE);
    }
    return all_ok;
}

__attribute__((noinline))
static void hw_unregister_slots(volatile struct shutter_data *d) {
    if (!camera_runtime_ready()) return;
    if (!prologue_ok(H.base, APPFW_ADF_SET_TABLE, G_ADF_SET_TABLE, 6u)) return;
    adf_set_table_t fn = APPFW_FN(adf_set_table_t, APPFW_ADF_SET_TABLE);
    for (u32 i = 0u; i < SHUTTER_SLOT_COUNT; i++) {
        struct adf_set_table_in in;
        u32 err = 0u;
        shutter_zero_bytes(&in, (u32)sizeof(in));
        in.regist  = 0u;
        in.kind_id = SHUTTER_SLOTS[i].kind_id;
        fn(&in, &err);
        d->reg_calls++;
    }
    __atomic_store_n(&d->cp_registered, 0u, __ATOMIC_RELEASE);
}

/* Restore all 9 shutter KindIDs to exact stock ADPCM entries & free CP DMM buffer */
__attribute__((noinline))
static void hw_restore_stock_slots(volatile struct shutter_data *d) {
    if (camera_runtime_ready() && prologue_ok(H.base, APPFW_ADF_SET_TABLE, G_ADF_SET_TABLE, 6u)) {
        u32 audio_ok = hw_read_audio_allowed(d);
        int tbl_ok = prologue_ok(H.base, APPFW_GETTER_BEEP_TABLE, G_BEEP_TABLE, 5u);
        const volatile u8 *btbl = tbl_ok ? (const volatile u8 *)(H.base + APPFW_BEEP_TABLE_OFF) : (const volatile u8 *)0;
        adf_set_table_t fn = APPFW_FN(adf_set_table_t, APPFW_ADF_SET_TABLE);

        for (u32 i = 0u; i < SHUTTER_SLOT_COUNT; i++) {
            u32 bidx = SHUTTER_SLOTS[i].beep_idx;
            u32 kid  = SHUTTER_SLOTS[i].kind_id;
            struct adf_set_table_in in;
            u32 err = 0u;
            shutter_zero_bytes(&in, (u32)sizeof(in));
            in.regist  = 0u;
            in.kind_id = kid;
            fn(&in, &err);
            d->reg_calls++;

            if (audio_ok && btbl) {
                const volatile u8 *ent = btbl + (bidx * 0xB0u);
                u8  s_prio  = ent[0x00u];
                u32 s_c1st  = *(const volatile u32 *)(ent + 0x04u);
                u32 s_clen  = *(const volatile u32 *)(ent + 0x08u);
                u64 s_size  = *(const volatile u64 *)(ent + 0x10u);
                u64 s_phys  = *(const volatile u64 *)(ent + 0x20u);
                if (s_phys >= 0x10000000ULL && s_size >= 64ULL && s_size <= 0x40000ULL) {
                    in.regist     = 1u;
                    in.kind_id    = kid;
                    in.phys_addr  = s_phys;
                    in.size       = s_size;
                    in.priority   = (u32)(s_prio ? s_prio : 1u);
                    in.format     = SHUTTER_ADF_FMT_ADPCM;
                    in.cont_flg   = (s_clen != 0u) ? 1u : 0u;
                    in.cont_len   = s_clen;
                    in.cont_first = s_c1st;
                    err = 0u;
                    fn(&in, &err);
                    d->reg_calls++;
                }
            }
        }
    }
    __atomic_store_n(&d->cp_registered, 0u, __ATOMIC_RELEASE);
    hw_restore_cp_audio_sig(d, d->last_silent);
    /* Free CP DMM strictly AFTER CP table no longer references it! */
    hw_free_cp_dmm(d);
}

static u32 hw_read_shutter_type(volatile struct shutter_data *d) {
    if (!camera_runtime_ready()) return SHUTTER_TYPE_ELEC;
    if (!prologue_ok(H.base, APPFW_GETTER_SHUTTER_FIELD, G_SHUTTER_FIELD, 5u)) return SHUTTER_TYPE_ELEC;
    u32 st = *(const volatile u32 *)(H.base + APPFW_SHUTTER_FIELD_OFF);
    d->last_shutter_type = st;
    return st;
}

static void hw_read_capture_state(volatile struct shutter_data *d,
                                  u32 *out_sysmode, u32 *out_rec_active,
                                  u32 *out_interval_rec, u32 *out_shutter_type,
                                  u32 *out_cap_active, u32 *out_burst_rem,
                                  u32 *out_dial_stat) {
    *out_sysmode      = 0u;
    *out_rec_active   = 1u;
    *out_interval_rec = 1u;
    *out_shutter_type = SHUTTER_TYPE_MECH;
    *out_cap_active   = 0u;
    *out_burst_rem    = 0u;
    *out_dial_stat    = 0u;
    if (!camera_runtime_ready()) return;
    if (!prologue_ok(H.base, APPFW_GETTER_STILL_STAT,    G_STILL_STAT,    5u) ||
        !prologue_ok(H.base, APPFW_GETTER_CAP_ACTIVE,    G_CAP_ACTIVE,    5u) ||
        !prologue_ok(H.base, APPFW_GETTER_CAP_FLAG,      G_CAP_FLAG,      5u) ||
        !prologue_ok(H.base, APPFW_GETTER_BURST_REM,     G_BURST_REM,     5u) ||
        !prologue_ok(H.base, APPFW_GETTER_SHUTTER_FIELD, G_SHUTTER_FIELD, 5u) ||
        !prologue_ok(H.base, APPFW_GETTER_SYSMODE,       G_SYSMODE,       5u) ||
        !prologue_ok(H.base, APPFW_GETTER_REC_STAT0,     G_REC_STAT0,     5u) ||
        !prologue_ok(H.base, APPFW_GETTER_REC_STAT1,     G_REC_STAT1,     5u) ||
        !prologue_ok(H.base, APPFW_GETTER_REC_STAT2,     G_REC_STAT2,     5u) ||
        !prologue_ok(H.base, APPFW_GETTER_INTVL_REC,     G_INTVL_REC,     5u)) {
        return;
    }
    u32 sysm = *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
    u32 r0   = *(const volatile u32 *)(H.base + APPFW_REC_STAT0_OFF);
    u32 r1   = *(const volatile u32 *)(H.base + APPFW_REC_STAT1_OFF);
    u32 r2   = *(const volatile u32 *)(H.base + APPFW_REC_STAT2_OFF);
    u32 rec  = ((r0 >= 1u && r0 <= 3u) || (r1 >= 1u && r1 <= 3u) || (r2 >= 1u && r2 <= 3u)) ? 1u : 0u;
    u32 intv = *(const volatile u32 *)(H.base + APPFW_INTVL_REC_OFF);
    u32 styp = *(const volatile u32 *)(H.base + APPFW_SHUTTER_FIELD_OFF);
    u32 c10c = *(const volatile u32 *)(H.base + APPFW_CAP_ACTIVE_OFF);
    u32 c344 = (u32)(*(const volatile u8 *)(H.base + APPFW_CAP_FLAG_OFF));
    u32 brem = *(const volatile u32 *)(H.base + APPFW_BURST_REM_OFF);
    u32 dstat = (u32)(*(const volatile u8 *)(H.base + APPFW_STILL_STAT_OFF));
    d->last_interval_rec = intv;
    d->last_shutter_type = styp;
    *out_sysmode      = sysm;
    *out_rec_active   = rec;
    *out_interval_rec = intv;
    *out_shutter_type = styp;
    *out_cap_active   = (c10c != 0u || c344 != 0u) ? 1u : 0u;
    *out_burst_rem    = brem;
    *out_dial_stat    = dstat;
}

__attribute__((noinline))
static int hw_play_preview(volatile struct shutter_data *d) {
    if (!camera_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_ADF_REQUEST, G_ADF_REQUEST, 6u)) return 0;
    struct adf_req_in req;
    u32 err = 0u;
    shutter_zero_bytes(&req, (u32)sizeof(req));
    req.kind_id = SHUTTER_PREVIEW_KIND_ID;
    req.arg1    = 1u;
    req.sync    = 1u;
    APPFW_FN(adf_request_t, APPFW_ADF_REQUEST)(&req, &err);
    d->preview_calls++;
    return (err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_play_capture(volatile struct shutter_data *d) {
    if (!camera_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_ADF_REQUEST, G_ADF_REQUEST, 6u)) return 0;
    struct adf_req_in req;
    u32 err = 0u;
    shutter_zero_bytes(&req, (u32)sizeof(req));
    req.kind_id = SHUTTER_PREVIEW_KIND_ID;
    req.arg1    = 1u;
    req.sync    = 1u;
    APPFW_FN(adf_request_t, APPFW_ADF_REQUEST)(&req, &err);
    d->capture_calls++;
    return (err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_play_dial_chime(volatile struct shutter_data *d) {
    if (!camera_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_ADF_REQUEST, G_ADF_REQUEST, 6u)) return 0;
    struct adf_req_in req;
    u32 err = 0u;
    shutter_zero_bytes(&req, (u32)sizeof(req));
    req.kind_id = SHUTTER_PREVIEW_KIND_ID;
    req.arg1    = 1u;
    req.sync    = 1u;
    APPFW_FN(adf_request_t, APPFW_ADF_REQUEST)(&req, &err);
    d->dial_calls++;
    return (err == 0u) ? 1 : 0;
}

void *shutter_worker_main(void *arg);

__attribute__((noinline))
static int spawn_shutter_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (H.base < 0x10000ULL || H.e_worker == 0u) return 0;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    u64 got_dl = *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT);
    if (got_dl < 0x10000ULL) return 0;

    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_create_t p_cr = (pt_create_t)dl((void *)0, s_pcr);
    if (!p_cr) return 0;

    pt_attr_init_t    p_init = (pt_attr_init_t)dl((void *)0, s_ainit);
    pt_attr_setint_t  p_det  = (pt_attr_setint_t)dl((void *)0, s_adet);
    pt_attr_destroy_t p_dest = (pt_attr_destroy_t)dl((void *)0, s_adest);
    void *(*entry)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0ULL;
    u64 attr[16];
    int rc = -1;
    if (p_init && p_det && p_dest) {
        shutter_zero_bytes(attr, (u32)sizeof(attr));
        if (p_init(attr) == 0) {
            (void)p_det(attr, 1); /* PTHREAD_CREATE_DETACHED */
            rc = p_cr(&tid, (const void *)attr, entry, (void *)0);
            (void)p_dest(attr);
        }
    }
    if (rc != 0) {
        rc = p_cr(&tid, (const void *)0, entry, (void *)0);
        if (rc == 0) {
            pt_detach_tid_t p_dt = (pt_detach_tid_t)dl((void *)0, s_pdet);
            if (p_dt) (void)p_dt(tid);
        }
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 label_make(void) {
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct shutter_data *d = DATA();
    u64 lb = resolve_libobj_base(d);
    if (!lb || !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;

    for (u32 i = 0u; i < SHUTTER_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + SHUTTER_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + SHUTTER_LABELS[i].va_b);
        if ((cur_a != SHUTTER_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != SHUTTER_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[SHUTTER_NLABELS];
    for (u32 i = 0u; i < SHUTTER_NLABELS; i++) {
        int id = mk((void *)table, SHUTTER_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(SH_NR_OPENAT, SH_AT_FDCWD, (long)s_pm, SH_O_RDWR);
    if (fd < 0L) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < SHUTTER_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(SH_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + SHUTTER_LABELS[i].va_a)) != 4L ||
            sc4(SH_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + SHUTTER_LABELS[i].va_b)) != 4L) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(SH_NR_CLOSE, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

#else /* HOST_TEST stubs */
extern struct shutter_data g_shutter_host_data;
#define DATA() ((volatile struct shutter_data *)&g_shutter_host_data)

extern void shutter_host_sleep_ms(u32 ms);
extern void shutter_host_read_audio_state(volatile struct shutter_data *d,
                                          u32 *out_sm, u32 *out_sig, u32 *out_vol, u32 *out_vol_en);
extern int  shutter_host_enable_cp_shutter_audio(volatile struct shutter_data *d, u32 cur_sig);
extern void shutter_host_restore_cp_audio_sig(volatile struct shutter_data *d, u32 cur_sm);
extern int  shutter_host_prepare_and_upload(volatile struct shutter_data *d, u32 mode);
extern int  shutter_host_register_lpcm(volatile struct shutter_data *d);
extern void shutter_host_unregister_slots(volatile struct shutter_data *d);
extern void shutter_host_restore_stock(volatile struct shutter_data *d);
extern u32  shutter_host_read_shutter_type(volatile struct shutter_data *d);
extern void shutter_host_read_capture_state(volatile struct shutter_data *d,
                                            u32 *out_sysmode, u32 *out_rec_active,
                                            u32 *out_interval_rec, u32 *out_shutter_type,
                                            u32 *out_cap_active, u32 *out_burst_rem,
                                            u32 *out_dial_stat);
extern int  shutter_host_play_preview(volatile struct shutter_data *d);
extern int  shutter_host_play_capture(volatile struct shutter_data *d);
extern int  shutter_host_play_dial_chime(volatile struct shutter_data *d);
extern void shutter_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern int  shutter_host_spawn_worker(void);
extern u32  shutter_host_label_make(void);

static void sleep_ms(u32 ms) { shutter_host_sleep_ms(ms); }
static void hw_read_audio_state(volatile struct shutter_data *d,
                                u32 *out_sm, u32 *out_sig, u32 *out_vol, u32 *out_vol_en) {
    shutter_host_read_audio_state(d, out_sm, out_sig, out_vol, out_vol_en);
}
static int  hw_enable_cp_shutter_audio(volatile struct shutter_data *d, u32 cur_sig) {
    return shutter_host_enable_cp_shutter_audio(d, cur_sig);
}
static void hw_restore_cp_audio_sig(volatile struct shutter_data *d, u32 cur_sm) {
    shutter_host_restore_cp_audio_sig(d, cur_sm);
}
static int  hw_prepare_and_upload_mode(volatile struct shutter_data *d, u32 mode) { return shutter_host_prepare_and_upload(d, mode); }
static int  hw_register_lpcm_slots(volatile struct shutter_data *d) { return shutter_host_register_lpcm(d); }
static void hw_unregister_slots(volatile struct shutter_data *d) { shutter_host_unregister_slots(d); }
static void hw_restore_stock_slots(volatile struct shutter_data *d) { shutter_host_restore_stock(d); }
static u32  hw_read_shutter_type(volatile struct shutter_data *d) { return shutter_host_read_shutter_type(d); }
static void hw_read_capture_state(volatile struct shutter_data *d,
                                  u32 *out_sysmode, u32 *out_rec_active,
                                  u32 *out_interval_rec, u32 *out_shutter_type,
                                  u32 *out_cap_active, u32 *out_burst_rem,
                                  u32 *out_dial_stat) {
    shutter_host_read_capture_state(d, out_sysmode, out_rec_active, out_interval_rec,
                                    out_shutter_type, out_cap_active, out_burst_rem, out_dial_stat);
}
static int  hw_play_preview(volatile struct shutter_data *d) { return shutter_host_play_preview(d); }
static int  hw_play_capture(volatile struct shutter_data *d) { return shutter_host_play_capture(d); }
static int  hw_play_dial_chime(volatile struct shutter_data *d) { return shutter_host_play_dial_chime(d); }
static void shutter_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(0ULL, UX_SRC_SHUTTER_SOUND, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    shutter_host_emit_toast(msg, prio, accent, dur_ms);
}
static int  spawn_shutter_worker(void) { return shutter_host_spawn_worker(); }
static u32  label_make(void) { return shutter_host_label_make(); }
#endif

/* =========================================================================
 * Core Worker Tick, Suspend-Wake Recovery & Guaranteed L38 Teardown
 * ========================================================================= */

static u32 shutter_effective_pcm_mode(u32 mode, u32 dial_sfx_en) {
    if (mode >= SHUTTER_ROW_LEICA && mode <= SHUTTER_ROW_SD_WAV) return mode;
    if (dial_sfx_en != 0u) return SHUTTER_SYNTH_DIAL_CHIME;
    return SHUTTER_ROW_OFF;
}

static int shutter_worker_tick(volatile struct shutter_data *d) {
    u32 shut = __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE);
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    u32 dial = __atomic_load_n(&d->dial_sfx_en, __ATOMIC_ACQUIRE);
    u32 want = shutter_effective_pcm_mode(mode, dial);
    u32 rgen = __atomic_load_n(&d->reload_gen, __ATOMIC_ACQUIRE);
    u32 prev = __atomic_exchange_n(&d->preview_req, 0u, __ATOMIC_ACQ_REL);
    u32 sm = SHUTTER_SILENT_ON, sig = SHUTTER_ASIG_OFF, vol = 0u, vol_en = 0u;
    hw_read_audio_state(d, &sm, &sig, &vol, &vol_en);
    u32 native_aok = shutter_audio_allowed_ex(sm, sig, vol, vol_en);
    u32 can_ovr    = shutter_can_cp_override_asig(sm, sig, vol, vol_en);
    u32 temp_prev_ovr = 0u;
    u32 aok = native_aok;

    if (shut != 0u || sm != SHUTTER_SILENT_OFF) {
        if (d->cp_audio_override) {
            hw_restore_cp_audio_sig(d, sm);
        }
    } else if (want >= SHUTTER_ROW_LEICA && want <= SHUTTER_SYNTH_DIAL_CHIME) {
        if (!native_aok && can_ovr) {
            if (hw_enable_cp_shutter_audio(d, sig)) {
                aok = 1u;
            }
        } else if (native_aok && d->cp_audio_override) {
            d->cp_audio_override = 0u;
        }
    } else if (prev != 0u && !native_aok && can_ovr) {
        if (hw_enable_cp_shutter_audio(d, sig)) {
            aok = 1u;
            temp_prev_ovr = 1u;
        }
    } else if (d->cp_audio_override) {
        hw_restore_cp_audio_sig(d, sm);
    }

    shutter_fsm_t local_fsm;
    {
        const volatile u8 *sp = (const volatile u8 *)&d->fsm;
        u8 *dp = (u8 *)&local_fsm;
        for (u32 i = 0u; i < (u32)sizeof(local_fsm); i++) dp[i] = sp[i];
    }

    shutter_actions_t act;
    shutter_fsm_step(&local_fsm, want, rgen, prev, aok, shut, &act);

    if (act.do_restore_stock) {
        hw_restore_stock_slots(d);
    }
    if (act.do_unregister_only) {
        hw_unregister_slots(d);
    }
    if (act.do_upload_pcm) {
        if (hw_prepare_and_upload_mode(d, act.target_mode)) {
            local_fsm.uploaded_mode = act.target_mode;
            local_fsm.uploaded_gen  = rgen;
            if (act.do_register_lpcm) {
                if (hw_register_lpcm_slots(d)) {
                    local_fsm.cp_registered = 1u;
                }
            }
        } else {
            if (act.target_mode == SHUTTER_ROW_SD_WAV) {
                __atomic_store_n(&d->mode, SHUTTER_ROW_OFF, __ATOMIC_RELEASE);
                hw_restore_stock_slots(d);
                local_fsm.active_mode   = SHUTTER_ROW_OFF;
                local_fsm.uploaded_mode = 0u;
                local_fsm.cp_registered = 0u;
                act.do_preview_play     = 0u;
            }
        }
    } else if (act.do_register_lpcm) {
        if (hw_register_lpcm_slots(d)) {
            local_fsm.cp_registered = 1u;
        }
    }

    if (act.preview_muted) {
        shutter_emit_toast((sm != SHUTTER_SILENT_OFF)
                               ? "TURN SILENT MODE OFF"
                               : "SHUTTER PREVIEW \xC2\xB7 MUTED",
                           UX_PRIO_WARN, UX_ACCENT_GOLD, SHUTTER_TOAST_WARN_MS);
    } else if (act.do_preview_play) {
        if (hw_play_preview(d)) {
            shutter_emit_toast((local_fsm.active_mode == SHUTTER_ROW_OFF)
                                   ? "SHUTTER PREVIEW \xC2\xB7 STOCK"
                                   : "SHUTTER PREVIEW \xC2\xB7 PLAYING",
                               UX_PRIO_ACTION, UX_ACCENT_TEAL, SHUTTER_TOAST_STD_MS);
        }
    }

    if (temp_prev_ovr) {
        hw_restore_cp_audio_sig(d, sm);
    }

    {
        const u8 *sp = (const u8 *)&local_fsm;
        volatile u8 *dp = (volatile u8 *)&d->fsm;
        for (u32 i = 0u; i < (u32)sizeof(local_fsm); i++) dp[i] = sp[i];
    }

    d->ticks++;

    if (shut != 0u) {
        __atomic_store_n(&d->teardown_done, 1u, __ATOMIC_RELEASE);
        return 0;
    }
    return (__atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) != SHUTTER_ROW_OFF ||
            __atomic_load_n(&d->dial_sfx_en, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->preview_req, __ATOMIC_ACQUIRE) != 0u ||
            local_fsm.cp_registered != 0u ||
            local_fsm.uploaded_mode != 0u) ? 1 : 0;
}

/* Synchronous Level 38 teardown restore (callable directly by L38 loader!) */
__attribute__((used, noinline))
void shutter_teardown_sync(void) {
    volatile struct shutter_data *d = DATA();
    __atomic_store_n(&d->mode,        SHUTTER_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->dial_sfx_en, 0u,              __ATOMIC_RELEASE);
    __atomic_store_n(&d->preview_req, 0u,              __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown,    1u,              __ATOMIC_RELEASE);
    (void)shutter_worker_tick(d);
    if (__atomic_load_n(&d->cp_registered, __ATOMIC_ACQUIRE) != 0u || d->dmm_cp_handle != 0u) {
        hw_restore_stock_slots(d);
    }
    __atomic_store_n(&d->teardown_done, 1u, __ATOMIC_RELEASE);
}

/* Wave 40 Fast 5 ms (200 Hz) Real Electronic Shutter Capture + Mode-Dial Switch Monitor:
 *   1. Electronic Shutter Capture: triggers on REAL Ver. 2.01 capture start flags SID 0x10c
 *      (0x07E5BB38 u32) / SID 0x344 (0x07E67ED8 u8) 0 -> 1 rising edge (and SID 0xf27
 *      0x07E81890 per-frame burst decrement!) when ShutterType != Mechanical (0), muted in
 *      Movie, REC, Timelapse, and Silent Mode ON!
 *   2. Mode-Dial Switch SFX (optional toggle): triggers crisp tactile chime when flipping
 *      Movie <-> Stills Mode Dial (sysmode 2 <-> 3 / PRM 0x0180 0x07E5D5F0), with 250 ms debounce! */
static int shutter_capture_poll_step(volatile struct shutter_data *d) {
    u32 shut = __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE);
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    u32 dial = __atomic_load_n(&d->dial_sfx_en, __ATOMIC_ACQUIRE);
    u32 cpr  = __atomic_load_n(&d->cp_registered, __ATOMIC_ACQUIRE);
    u32 sysm = 0u, rec = 1u, intv = 1u, styp = SHUTTER_TYPE_MECH;
    u32 cur_cap = 0u, cur_brem = 0u, cur_dial_stat = 0u;
    hw_read_capture_state(d, &sysm, &rec, &intv, &styp, &cur_cap, &cur_brem, &cur_dial_stat);

    u32 prev_sysm = d->last_sysmode;
    u32 prev_dial = d->last_still_stat;
    u32 prev_cap  = d->last_cap_active;
    u32 prev_brem = d->last_burst_rem;
    u32 inited    = d->dial_inited;

    d->last_sysmode    = sysm;
    d->last_still_stat = cur_dial_stat;
    d->last_cap_active = cur_cap;
    d->last_burst_rem  = cur_brem;
    if (!inited && (sysm == 2u || sysm == 3u)) {
        d->dial_inited = 1u;
    }
    if (d->dial_debounce > 0u) d->dial_debounce--;
    if (d->burst_cooldown > 0u) d->burst_cooldown--;

    u32 has_shutter = (mode >= SHUTTER_ROW_LEICA && mode <= SHUTTER_ROW_SD_WAV) ? 1u : 0u;
    if (shut != 0u || (!has_shutter && dial == 0u) || cpr == 0u) {
        return 0;
    }

    u32 sm = SHUTTER_SILENT_ON, sig = SHUTTER_ASIG_OFF, vol = 0u, vol_en = 0u;
    hw_read_audio_state(d, &sm, &sig, &vol, &vol_en);
    u32 native_aok = shutter_audio_allowed_ex(sm, sig, vol, vol_en);
    u32 can_ovr    = shutter_can_cp_override_asig(sm, sig, vol, vol_en);
    u32 aok_eff    = (native_aok || (can_ovr && d->cp_audio_override)) ? 1u : 0u;

    /* 1. Real Electronic Shutter Capture Trigger (SID 0x10c / 0x344 rising edge & SID 0xf27 burst!) */
    if (shutter_capture_should_play(mode, aok_eff, cpr, sysm, rec, intv, styp,
                                    prev_cap, cur_cap, prev_brem, cur_brem, d->burst_cooldown)) {
        if (!native_aok && can_ovr) {
            (void)hw_enable_cp_shutter_audio(d, sig);
        }
        (void)hw_play_capture(d);
        d->burst_cooldown = 12u; /* 12 x 5 ms = 60 ms min spacing between burst clicks */
    }
    /* 2. Intentional Mode-Dial Switch SFX (Movie <-> Stills dial flip, cleanly separated!) */
    else if (shutter_dial_should_play(dial, aok_eff, cpr, rec, intv, inited, d->dial_debounce,
                                      prev_sysm, sysm, prev_dial, cur_dial_stat)) {
        if (!native_aok && can_ovr) {
            (void)hw_enable_cp_shutter_audio(d, sig);
        }
        (void)hw_play_dial_chime(d);
        d->dial_debounce = 50u; /* 50 x 5 ms = 250 ms single-flick debounce */
    }

    u32 want_fast_cap  = (has_shutter && aok_eff && sysm == 2u && rec == 0u && intv == 0u) ? 1u : 0u;
    u32 want_fast_dial = (dial != 0u && aok_eff && (sysm == 2u || sysm == 3u) && rec == 0u && intv == 0u) ? 1u : 0u;
    return (want_fast_cap || want_fast_dial) ? 1 : 0;
}

/* Detached worker: 200 Hz (5 ms) low-latency capture edge monitor in Stills LiveView,
 * 10 Hz (100 ms) housekeeping sync, and 0% CPU (exits cleanly) when mode == Off! */
__attribute__((used))
void *shutter_worker_main(void *arg) {
    (void)arg;
    volatile struct shutter_data *d = DATA();
    __atomic_store_n(&d->worker_state, SHUTTER_WORKER_RUNNING, __ATOMIC_RELEASE);

    u32 resume_settle = 0u;
    u32 subtick = 0u;
#ifndef HOST_TEST
    long prev_susp = -1L;
#endif

    for (;;) {
        u32 need_full = (subtick == 0u) ? 1u : 0u;
        if (!need_full) {
            u32 eff_want = shutter_effective_pcm_mode(
                __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE),
                __atomic_load_n(&d->dial_sfx_en, __ATOMIC_ACQUIRE));
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
                __atomic_load_n(&d->preview_req, __ATOMIC_ACQUIRE) != 0u ||
                eff_want != d->fsm.active_mode ||
                __atomic_load_n(&d->reload_gen, __ATOMIC_ACQUIRE) != d->fsm.uploaded_gen) {
                need_full = 1u;
            }
        }

        if (need_full) {
#ifndef HOST_TEST
            {
                /* Suspend-to-RAM wake-settle guard: after Linux suspend resume, CP reboots and
                   clears DMM/AdfSystemSoundTable, so settle 1.5 s then force clean re-upload! */
                struct { long sec; long nsec; } tb, tm;
                if (sc2(SH_NR_CLOCK_GETTIME, 7L /* CLOCK_BOOTTIME */, (long)&tb) == 0L &&
                    sc2(SH_NR_CLOCK_GETTIME, 1L /* CLOCK_MONOTONIC */, (long)&tm) == 0L) {
                    long susp = ((tb.sec - tm.sec) << 10) + ((tb.nsec - tm.nsec) >> 20);
                    if (prev_susp >= 0L && susp > prev_susp + 512L) {
                        resume_settle = 15u; /* 15 x 100 ms = 1.5 s */
                        d->dmm_cp_handle      = 0u;
                        d->dmm_cp_id2         = 0u;
                        d->dmm_cp_size        = 0u;
                        d->dmm_cp_phys        = 0ULL;
                        d->pcm_bytes          = 0u;
                        d->fsm.uploaded_mode  = 0u;
                        d->fsm.cp_registered  = 0u;
                        d->last_still_stat    = 0u;
                        d->last_cap_active    = 0u;
                        d->last_burst_rem     = 0u;
                        d->dial_inited        = 0u;
                        d->dial_debounce      = 0u;
                        d->burst_cooldown     = 0u;
                        __atomic_store_n(&d->cp_registered, 0u, __ATOMIC_RELEASE);
                        (void)__atomic_add_fetch(&d->reload_gen, 1u, __ATOMIC_ACQ_REL);
                    }
                    prev_susp = susp;
                }
            }
#endif
            if (resume_settle > 0u && __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
                resume_settle--;
                subtick = 0u;
                sleep_ms(100u);
                continue;
            }

            int keep_going = shutter_worker_tick(d);
            if (!keep_going) break;
        }

        int fast = shutter_capture_poll_step(d);
        if (fast) {
            subtick = (subtick + 1u >= 20u) ? 0u : (subtick + 1u);
            sleep_ms(5u);
        } else {
            subtick = 0u;
            sleep_ms(100u);
        }
    }

    __atomic_store_n(&d->worker_state, SHUTTER_WORKER_STOPPED, __ATOMIC_RELEASE);
    d->worker_exits++;
    return (void *)0;
}

static void ensure_labels(void) {
    volatile struct shutter_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static int ensure_worker_started(volatile struct shutter_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
    u32 wst = __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE);
    if (wst == SHUTTER_WORKER_RUNNING || wst == SHUTTER_WORKER_STARTING) return 1;
    u32 exp = SHUTTER_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, SHUTTER_WORKER_STARTING, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (spawn_shutter_worker()) {
            d->worker_spawns++;
            return 1;
        }
        __atomic_store_n(&d->worker_state, SHUTTER_WORKER_STOPPED, __ATOMIC_RELEASE);
    }
    return (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != SHUTTER_WORKER_STOPPED) ? 1 : 0;
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (`shutter_avail` pinned @ +0x40!)
 *   - shutter_get() is 100% lock-free (0 svc, 0 bl, 0 blr — Capstone audited!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 shutter_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED / AVAILABLE in Stills, Movie, and Playback */
}

__attribute__((used, noinline))
u32 shutter_cond(void) {
    ensure_labels();
    return 1u; /* 1 = VISIBLE */
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr — verified by Capstone!) */
__attribute__((used, noinline))
u32 shutter_get(void) {
    volatile struct shutter_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= SHUTTER_NROWS) return st - 1u;
    u32 last = d->last;
    return (last < SHUTTER_NROWS) ? last : 0u;
}

__attribute__((used, noinline))
void shutter_set(u32 raw_val) {
    volatile struct shutter_data *d = DATA();
    ensure_labels();
    if (raw_val < SHUTTER_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
u32 shutter_commit(u32 alias) {
    volatile struct shutter_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < SHUTTER_NROWS; i++) {
        if (SHUTTER_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= SHUTTER_NROWS && st >= 1u && st <= SHUTTER_NROWS) {
        idx = st - 1u;
    }
    if (idx >= SHUTTER_NROWS) return 0u;

    d->last = idx;
    u32 need_worker = 0u;

    if (idx == SHUTTER_ROW_OFF) {
        __atomic_store_n(&d->mode, SHUTTER_ROW_OFF, __ATOMIC_RELEASE);
        __atomic_store_n(&d->dial_sfx_en, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->preview_req, 0u, __ATOMIC_RELEASE);
        shutter_emit_toast("SHUTTER & DIAL SFX \xC2\xB7 STOCK", UX_PRIO_ACTION, UX_ACCENT_SLATE, SHUTTER_TOAST_STD_MS);
    } else if (idx >= SHUTTER_ROW_LEICA && idx <= SHUTTER_ROW_SD_WAV) {
        __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);
        (void)__atomic_add_fetch(&d->reload_gen, 1u, __ATOMIC_ACQ_REL);
        u32 sm = SHUTTER_SILENT_ON, sig = SHUTTER_ASIG_OFF, vol = 0u, vol_en = 0u;
        hw_read_audio_state(d, &sm, &sig, &vol, &vol_en);
        u32 styp = hw_read_shutter_type(d);
        u32 audible = shutter_audio_allowed_ex(sm, sig, vol, vol_en) ||
                      shutter_can_cp_override_asig(sm, sig, vol, vol_en);
        if (!audible) {
            shutter_emit_toast((sm != SHUTTER_SILENT_OFF)
                                   ? "TURN SILENT MODE OFF"
                                   : "SHUTTER SOUND \xC2\xB7 MUTED BY CAMERA",
                               UX_PRIO_WARN, UX_ACCENT_GOLD, SHUTTER_TOAST_WARN_MS);
        } else if (styp == SHUTTER_TYPE_MECH) {
            shutter_emit_toast("E-SHUTTER SFX \xC2\xB7 SET E-SHUTTER",
                               UX_PRIO_WARN, UX_ACCENT_GOLD, SHUTTER_TOAST_WARN_MS);
        } else {
            switch (idx) {
                case SHUTTER_ROW_LEICA:
                    shutter_emit_toast("E-SHUTTER \xC2\xB7 LEICA M CLICK", UX_PRIO_ACTION, UX_ACCENT_TEAL, SHUTTER_TOAST_STD_MS);
                    break;
                case SHUTTER_ROW_SLR:
                    shutter_emit_toast("E-SHUTTER \xC2\xB7 FILM SLR MECH", UX_PRIO_ACTION, UX_ACCENT_TEAL, SHUTTER_TOAST_STD_MS);
                    break;
                case SHUTTER_ROW_HASSELBLAD:
                    shutter_emit_toast("E-SHUTTER \xC2\xB7 HASSELBLAD LEAF", UX_PRIO_ACTION, UX_ACCENT_TEAL, SHUTTER_TOAST_STD_MS);
                    break;
                case SHUTTER_ROW_CONTAX:
                    shutter_emit_toast("E-SHUTTER \xC2\xB7 CONTAX G2 SNICK", UX_PRIO_ACTION, UX_ACCENT_TEAL, SHUTTER_TOAST_STD_MS);
                    break;
                case SHUTTER_ROW_SD_WAV:
                    shutter_emit_toast("E-SHUTTER \xC2\xB7 LOADING SD WAV...", UX_PRIO_ACTION, UX_ACCENT_CYAN, SHUTTER_TOAST_STD_MS);
                    break;
                default:
                    break;
            }
        }
        need_worker = 1u;
    } else if (idx == SHUTTER_ROW_DIAL_SFX) {
        u32 next_dial = (__atomic_load_n(&d->dial_sfx_en, __ATOMIC_ACQUIRE) == 0u) ? 1u : 0u;
        __atomic_store_n(&d->dial_sfx_en, next_dial, __ATOMIC_RELEASE);
        d->dial_inited = 0u;
        d->dial_debounce = 0u;
        if (next_dial) {
            shutter_emit_toast("DIAL SWITCH SFX \xC2\xB7 ON", UX_PRIO_ACTION, UX_ACCENT_CYAN, SHUTTER_TOAST_STD_MS);
            need_worker = 1u;
        } else {
            shutter_emit_toast("DIAL SWITCH SFX \xC2\xB7 OFF", UX_PRIO_ACTION, UX_ACCENT_SLATE, SHUTTER_TOAST_STD_MS);
            if (__atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) != SHUTTER_ROW_OFF) need_worker = 1u;
        }
    } else if (idx == SHUTTER_ROW_PREVIEW) {
        __atomic_store_n(&d->preview_req, 1u, __ATOMIC_RELEASE);
        need_worker = 1u;
    }

    if (need_worker) {
        if (!ensure_worker_started(d)) {
            (void)shutter_worker_tick(d);
        }
    } else if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == SHUTTER_WORKER_STOPPED) {
        (void)shutter_worker_tick(d);
    }

    return 1u;
}
