/*
 * og_menu_block.c — Live In-Camera 6-Mode Open Gate & Spherical CinemaScope Menu Switcher (Level 37 anonymous mmap block)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), donor leaf didx=0x09a (0x5a43bc8, Shooting > Image Quality/Rec)
 *
 * Modes (6 choices, visual menu order: Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1; 0 .text patching in same LCD family!):
 *   0 (row 577)  : Off 16:9   (3840x2160 + 1920x1080 + 4K Pro Bitrate & stock 16M L4.1 Proxy; LCD 16:9)
 *   1 (row 578)  : 4K 3:2     (3840x2560 + 1920x1280 + 4K Pro Bitrate & stock 16M L4.1 Proxy; LCD/EVF 3:2, default after cold boot)
 *   2 (row 579)  : 5.7K 3:2   (5760x3840 + 1920x1280 + 300M/190M & stock 16M L4.1 Proxy, 30.8 MB YC + 4u scaler; LCD/EVF 3:2)
 *   3 (row 1545) : 6.9K 2.4:1 (6912x2880 + stock 1080p + 300M/190M & stock 16M L4.1 Proxy, 30.8 MB YC + 4u scaler; centered 1:1 2.4:1 + LCD/EVF 2.4:1)
 *   4 (row 1541) : 5.7K 2.4:1 (5760x2400 + stock 1080p + 300M/190M & stock 16M L4.1 Proxy, 30.8 MB YC + 4u scaler; centered 1:1 2.4:1 + LCD/EVF 2.4:1)
 *   5 (row 1538) : 4K 2.4:1   (3840x1600 + stock 1080p + 4K Pro Bitrate & stock 16M L4.1 Proxy, native Imola2 playback; centered 1:1 2.4:1 + LCD/EVF 2.4:1)
 *
 * Hardware-Verified Coherency & Safety Architecture:
 *   - Stills-only guard: sysmode() == 2 (APPFW_SYSTEM_MODE 0x285f040). Greyed & refused in Movie/S&Q/Playback!
 *   - cpapp-b.bin mode register @ 0x00115780: Normal Write-Back Cacheable RW (SOLID BOOT 0x108000..0x127fff,
 *       L2=0x41f, C=1, B=1, S=1, attr=0x0c) — MUST run post-DMA _Z20sen_control_cache_cpimj(1, 0x115780, 64)!
 *   - cpapp-b.bin pure-data tables (0xd57c18, 0xd587d0, 11 small sites, DrvParam 0x170B):
 *       Written via sen_dma_transfer(1, ...) (which runs L1 DCIMVAC + L2 PL310 inv via 0x928a0770)
 *       AND followed by mandatory post-DMA _Z20sen_control_cache_cpimj(1, addr, len) == 0!
 *   - av-cam.bin pure-data descriptors/profiles (0x401000000UL + 0x38f000..0x3d1000):
 *       Mapped via /dev/mem O_RDWR (NO O_SYNC! Matches memrsv :ex Normal Write-Back Cacheable DRAM!).
 *   - libmpr.so mode register @ libmpr_base + 0x459f00:
 *       Same im.elf process (Pid 532, euid 0), verified RW .bss tail page past _end (0x4591c0), dmb ish!
 *   - dsqmenu_c2_v1 coordination:
 *       4K <-> 5.7K 3:2 <-> 5.7K 2.4:1 <-> 6.9K 2.4:1 NEVER touches LCD/dsqmenu (preserves user's active ratio & 0 .text writes!).
 *       OG -> Off restores stock 9/16 Line B strictly BEFORE setting Line A = 3 & rects = (0,38,640,404) + VDF layout.
 *   - Transactional safety: Full pre-flight verification across ALL 4 spaces before writing a single byte,
 *     and strict reverse-order rollback on ANY mid-write failure!
 *   - 100% volatile RAM-only: ZERO NVRAM/Backup writes (live mode read from cpapp 0x00115780 + libmpr +0x459f00).
 *
 * Freestanding & PIC: 0 B .data, 0 B .bss, 0 relocations (compiles identically under -DHOST_TEST!).
 */
#ifndef HOST_TEST
typedef unsigned long u64;
#else
typedef unsigned long long u64;
#endif
typedef unsigned int  u32;
typedef unsigned short u16;
typedef unsigned char u8;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_t_)(void);
typedef u64   (*tid_t_)(void);
typedef void  (*void_fn_t)(void);
typedef u32   (*reqid_t_)(void);
typedef void  (*ipc2_t_)(const void *in, void *out);
typedef void  (*layout_t)(void *in, void *out);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*ccache_t)(int dir, u64 addr, u32 size);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);

struct og_small_site { u32 addr; u8 len; u8 pad[3]; u8 stock[4]; u8 og[4]; };
struct og_av_guard   { u32 off; u8 len; u8 pad[3]; u8 bytes[16]; };
struct og_lcd_desc   { u32 line; u8 base, ng, nw, pad; u16 g_off; };
struct og_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[12]; };

#include "og_menu_pool.h"
#include "ux_toast_bus.h"
#include "natv_card_bus.h"
#include "scope_dmm_yield.h"

struct hdr {
    u32 magic, version;
    u64 base;                  /* appFw.so load base (filled by Level 37 helper) */
    u64 data;                  /* RW anonymous data page (filled by Level 37 helper) */
    u32 e_avail, e_get, e_set, e_commit, rows, nrows;
    u32 e_cond, pad[3];
};

/*
 * First 6 u32 words match readcheck.c Level 36/37/38 diagnostic printer verbatim:
 *   dw[0..5]:  staged, gets, commits, last, label, label_id
 * Extended Level 36 telemetry (-DPB_DATA_WORDS=18):
 *   dw[6..17]: err, last_sm, last_alias, last_target, ok_cnt, fail_cnt,
 *              dmm_retry, dmm_fail, cp_raw, lm_raw, busy, busy_skip
 */
struct data {
    u32 staged, gets, commits, last, label, label_id;
    u32 err, last_sm, last_alias, last_target;
    u32 ok_cnt, fail_cnt, dmm_retry, dmm_fail;
    u32 cp_raw, lm_raw, busy, busy_skip;
    u64 libmpr_base;
    u64 libsencore_base;
    u32 pending_alias;
    u32 m1_hevc_healed; /* 0=unchecked, 1=already PredMode=1, 2=auto-upgraded legacy Mode 1 PredMode=3->1 */
    u64 rec[2 * OG_NLABELS];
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
_Static_assert(__builtin_offsetof(struct data, cp_raw)          == 0x38u, "dw[14] cp_raw");
_Static_assert(__builtin_offsetof(struct data, lm_raw)          == 0x3cu, "dw[15] lm_raw");
_Static_assert(__builtin_offsetof(struct data, busy)            == 0x40u, "dw[16] busy");
_Static_assert(__builtin_offsetof(struct data, busy_skip)       == 0x44u, "dw[17] busy_skip");
_Static_assert(__builtin_offsetof(struct data, libmpr_base)     == 0x48u, "libmpr_base");
_Static_assert(__builtin_offsetof(struct data, libsencore_base) == 0x50u, "libsencore_base");
_Static_assert(sizeof(struct data) <= 4096u, "struct data must fit in 4KB data page");

#define OG_DMM_MAX_RETRIES 15u
#define OG_DMM_RETRY_NS    20000000L /* 20 ms -> max 300 ms DMM unit 0x192 retry window */

#define OG_MAGIC_PREFIX 0x4f470000u
#define OG_MODE_REG_CP  0x00115780UL
#define OG_MODE_REG_LM  0x00459f00UL
#define OG_CP_LO        0x00108000UL
#define OG_CP_HI        0x10000000UL
#define OG_IMAGER       0x018aeb8cUL
#define OG_CTRL_DRV     0x00000684UL
#define OG_REC_LEN      0x00000170U
#define OG_AV_PHYS      0x401000000UL
#define OG_AV_WIN_BASE  0x0038f000UL
#define OG_AV_WIN_LEN   0x00042000UL
#define OG_SPLIT0_ADDR  0x00d57c18UL
#define OG_SPLIT1_ADDR  0x00d587d0UL
#define OG_SPLIT_LEN    3000U

#define OG_NONE         99u
#define OG_ERR_OK       0u
#define OG_ERR_NOTSTILL 1u
#define OG_ERR_BADARG   2u
#define OG_ERR_DLSYM    3u
#define OG_ERR_ALLOC    4u
#define OG_ERR_DEVMEM   5u
#define OG_ERR_LIBMPR   6u
#define OG_ERR_DESYNC   7u
#define OG_ERR_SPLIT0   8u
#define OG_ERR_SPLIT1   9u
#define OG_ERR_SMALL    10u
#define OG_ERR_DRVCHAIN 11u
#define OG_ERR_DRVDATA  12u
#define OG_ERR_AVGUARD  13u
#define OG_ERR_AVDATA   14u
#define OG_ERR_LCDGUARD 15u
#define OG_ERR_LCDDATA  16u
#define OG_ERR_WRITE       17u
#define OG_ERR_ROLLBACK    18u
#define OG_ERR_CP_RELOADED 19u
#define OG_ERR_UVC_ACTIVE  20u
#define OG_ERR_REC_ACTIVE  21u
#define OG_ERR_QUIESCE     22u
#define OG_ERR_RESTART     23u
#define OG_ERR_FMT_SI      24u /* 5.7K/6.9K refused under XAVC S-I 4K (CD 0x0bde0000 > A0_57K 0x0477 0x00d90000) */
#define OG_ERR_APSC_ON     25u /* Open Gate refused while APS-C S35 Shooting == ON (stride wrap / crop conflict) */

/* Exact Ver. 2.01 VAL_setting_file_format enum (0x0286608c -> 0x07e6cbd8) */
#define OG_MOV_FMT_XAVC_HS_4K 6u
#define OG_MOV_FMT_XAVC_S_4K  7u
#define OG_MOV_FMT_XAVC_S_HD  8u
#define OG_MOV_FMT_XAVC_SI_4K 9u
#define OG_MOV_FMT_INVALID    12u

/* Exact Ver. 2.01 setting_super_35mm_t enum (0x0285f180 -> 0x07e5d550): 0=OFF, 1=AUTO, 2=ON */
#define OG_APSC_OFF           0u
#define OG_APSC_AUTO          1u
#define OG_APSC_ON            2u

/* Exact Ver. 2.01 Proxy Rec enum (0x02860dc8 -> 0x07e65c38): 0=ON, 1=OFF, 2=INVALID */
#define OG_PROXY_ON           0u
#define OG_PROXY_OFF          1u

/* Exact Ver. 2.01 appFw.so is_movie_mode (0x02d464e4): bits 12..16, 27 = Normal Movie only (excludes S&Q & Time-lapse) */
#define OG_NORMAL_MOVIE_MASK 0x0801f000u

static inline int is_normal_movie_shoot_mode(u32 smode) {
    return (smode <= 29u) && (((OG_NORMAL_MOVIE_MASK >> smode) & 1u) != 0u);
}

/* Exact Ver. 2.01 sequence_set_movie_format::comEnterRec (0x03450e64..0x03450e88) non-fatal media/slot codes */
static inline int mpr_enter_err_ok(u32 e) {
    return (e == 0u || e == 0xbau || e == 0xbbu || e == 0xbdu || e == 0xbeu) ? 1 : 0;
}

#define OG_HOOKS_FOREIGN   0u
#define OG_HOOKS_PATCHED   1u
#define OG_HOOKS_STOCK     2u

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct hdr H = { OG_MAGIC, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, { 0, 0, 0 } };
#define FN(type, addr) ((type)(H.base + (addr)))
#define DATA() ((volatile struct data *)H.data)
#define DMB_ISH() __asm__ volatile("dmb ish" ::: "memory")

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
/* Host test harness provides bit-accurate mock implementations of every OS/HAL boundary! */
extern struct data g_host_data;
#define DATA() (&g_host_data)
#define DMB_ISH() do {} while (0)
extern u32  host_sysmode(void);
extern u32  host_rec_status(void);
extern u32  host_shoot_mode(void);
extern u32  host_uvc_mode(void);
extern u32  host_movie_fmt(void);
extern u32  host_movie_fps(void);
extern u32  host_apsc_mode(void);
extern u32  host_proxy_rec(void);
extern int  host_model_lock_owned(void);
extern void host_release_model_mutex(void);
extern void host_restraint_model_mutex(void);
extern u32  host_get_img_req_id(void);
extern void host_img_set_still_ee(u32 req_id, u32 *out_err);
extern void host_img_set_movie_ee(u32 req_id, u32 *out_err);
extern void host_mpr_exit_rec(u32 *out_err);
extern void host_mpr_enter_rec(u32 shoot_mode, u32 *out_err);
extern void host_vdf_layout(void);
extern int  host_cp_dma(u32 dir, u64 cp_addr, u8 *buf, u32 len);
extern int  host_cp_cache_inv(u64 cp_addr, u32 len);
extern int  host_dmm_alloc(void);
extern void host_dmm_free(void);
extern void host_sleep_retry(void);
extern u8  *host_av_map(void);
extern void host_av_unmap(u8 *p);
extern volatile u32 *host_lm_mode_ptr(void);
extern int  host_lm_write_mode(volatile u32 *p, u32 val);
extern int  host_label_make(void);
#endif

static inline u32 decode_mode_word(u32 w) {
    if (w == 0u || w == (OG_MAGIC_PREFIX | 1u)) return 1u;
    if (w == (OG_MAGIC_PREFIX | 0u)) return 0u;
    if (w == (OG_MAGIC_PREFIX | 2u)) return 2u;
    if (w == (OG_MAGIC_PREFIX | 3u)) return 3u;
    if (w == (OG_MAGIC_PREFIX | 4u)) return 4u;
    if (w == (OG_MAGIC_PREFIX | 5u)) return 5u;
    return OG_NONE;
}

/* 3 LiveView aspect families on Rear LCD (3:2), OLED EVF (4:3 via evffill_c2_v1), & HDMI (16:9):
 *   0: Mode 0 (Off 16:9)             -> A=3, B=OG_DSQ_B[0..1] (9/16), T=(0, 38, 640, 404)
 *   1: Modes 1, 2 (4K/5.7K 3:2)      -> A=0, B=OG_DSQ_B[0..1] (9/16), T=(0,  0, 640, 480) [bit-exact lcdfill_c2_v2!]
 *   2: Modes 3, 4, 5 (6.9K/5.7K/4K 2.4:1) -> A=3, B=OG_DSQ_B[6..7] (5/12), T=(0, 90, 640, 300) [exact 12:5 = 2.40:1!]
 */
static inline u32 lcd_family(u32 mode) {
    if (mode == 0u) return 0u;
    if (mode <= 2u) return 1u;
    return 2u;
}

static inline u32 le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static inline void put_le32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8) & 0xffu);
    p[2] = (u8)((v >> 16) & 0xffu);
    p[3] = (u8)((v >> 24) & 0xffu);
}

static inline int bad_cp_ptr(u32 v) {
    return (v & 3u) || v < OG_CP_LO || v >= OG_CP_HI;
}

struct og_io {
#ifndef HOST_TEST
    xfer_t    xfer;
    ccache_t  ccache;
    u64       phys;
    u8       *buf;
    u8       *av_win;
    u64       lm_base;
#else
    u8        buf[4096];
    u8       *av_win;
    volatile u32 *lm_reg;
#endif
};

/* ------------------------------------------------------------------ Platform HAL helpers */
#ifndef HOST_TEST
static int prologue_ok_n(u64 base, u64 off, const u32 *exp, u32 n) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++)
        if (p[k] != exp[k]) return 0;
    return 1;
}

static u32 sysmode(void) {
    u32 *m = FN(mode_t_, APPFW_SYSTEM_MODE)();
    return m ? *m : 0u;
}

static u32 read_rec_status(void) {
    if (H.base < 0x10000UL) return 1u; /* fail-closed if base invalid */
    if (!prologue_ok_n(H.base, APPFW_REC_STAT_FN, G_RECSTAT, 2u)) return 1u;
    u32 *p = FN(mode_t_, APPFW_REC_STAT_FN)();
    return p ? *p : 1u;
}

static int read_normal_movie_mode(u32 *out_shoot_mode) {
    if (H.base < 0x10000UL) return 0;
    if (!prologue_ok_n(H.base, APPFW_SHOOT_MODE_FN, G_SHOOTMODE, 2u)) return 0;
    u32 *p = FN(mode_t_, APPFW_SHOOT_MODE_FN)();
    if (!p) return 0;
    u32 v = *p;
    if (out_shoot_mode) *out_shoot_mode = v;
    return is_normal_movie_shoot_mode(v);
}

static int movie_switch_prologues_ok(void) {
    if (H.base < 0x10000UL) return 0;
    return prologue_ok_n(H.base, APPFW_MODEL_GET_TID_FN,         G_GET_TID,       2u) &&
           prologue_ok_n(H.base, APPFW_RELEASE_MODEL_MUTEX_FN,   G_REL_MMUTEX,    2u) &&
           prologue_ok_n(H.base, APPFW_RESTRAINT_MODEL_MUTEX_FN, G_RES_MMUTEX,    2u) &&
           prologue_ok_n(H.base, APPFW_GET_IMG_REQ_ID_FN,        G_GET_REQ_ID,    2u) &&
           prologue_ok_n(H.base, APPFW_IMG_SET_STILL_EE_FN,      G_SET_STILL_EE,  2u) &&
           prologue_ok_n(H.base, APPFW_IMG_SET_MOVIE_EE_FN,      G_SET_MOVIE_EE,  2u) &&
           prologue_ok_n(H.base, APPFW_MPR_EXIT_REC_FN,          G_MPR_EXIT_REC,  2u) &&
           prologue_ok_n(H.base, APPFW_MPR_ENTER_REC_FN,         G_MPR_ENTER_REC, 2u);
}

static int model_lock_is_owned(void) {
    u64 tid = FN(tid_t_, APPFW_MODEL_GET_TID_FN)();
    u64 owner = *(const volatile u64 *)(H.base + APPFW_MODEL_LOCK_OWNER);
    return (tid != 0UL && owner == tid) ? 1 : 0;
}

static void call_release_model_mutex(void)   { FN(void_fn_t, APPFW_RELEASE_MODEL_MUTEX_FN)(); }
static void call_restraint_model_mutex(void) { FN(void_fn_t, APPFW_RESTRAINT_MODEL_MUTEX_FN)(); }
static u32  call_get_img_req_id(void)        { return FN(reqid_t_, APPFW_GET_IMG_REQ_ID_FN)(); }

static void call_img_set_still_ee(u32 req_id, u32 *out_err) {
    u32 in[2] = { req_id, 0u };
    *out_err = 1u;
    FN(ipc2_t_, APPFW_IMG_SET_STILL_EE_FN)(in, out_err);
}

static void call_img_set_movie_ee(u32 req_id, u32 *out_err) {
    u32 in[2] = { req_id, 0u };
    *out_err = 1u;
    FN(ipc2_t_, APPFW_IMG_SET_MOVIE_EE_FN)(in, out_err);
}

static void call_mpr_exit_rec(u32 *out_err) {
    u32 in[2] = { 0u, 0u };
    *out_err = 1u;
    FN(ipc2_t_, APPFW_MPR_EXIT_REC_FN)(in, out_err);
}

static void call_mpr_enter_rec(u32 shoot_mode, u32 *out_err) {
    u32 in[8] = { shoot_mode, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
    *out_err = 1u;
    FN(ipc2_t_, APPFW_MPR_ENTER_REC_FN)(in, out_err);
}

/* Wave 25 AP UVC Guard: prologue-guarded volatile read of usb_streaming_mode (appFw + 0x7eddbb8). */
static int uvc_streaming_active(void) {
    if (H.base < 0x10000UL) return 0;
    const volatile u32 *fn = (const volatile u32 *)(H.base + APPFW_UVC_MODE_FN);
    for (u32 k = 0u; k < 5u; k++) {
        if (fn[k] != G_UVC_MODE[k]) return 0;
    }
    return (*(const volatile u32 *)(H.base + APPFW_UVC_MODE_OFF) != 0u) ? 1 : 0;
}

/* Wave 42 Ver. 2.01 Live Movie Settings Getters (100% prologue + boot-guard verified, fail-safe unknown=0xffu):
 *   - Movie File Format: 6=XAVC HS 4K, 7=XAVC S 4K, 8=XAVC S HD, 9=XAVC S-I 4K, 10=XAVC S-I HD, 11=DCI 4K
 *   - Movie Rec FPS:     0=60p, 1=50p, 2=30p, 3=25p, 4=24p, 5=120p, 6=100p
 *   - APS-C S35 Mode:    0=OFF, 1=AUTO, 2=ON
 *   - Proxy Recording:   0=ON,  1=OFF,  2=INVALID */
static u32 read_movie_fmt(void) {
    if (H.base < 0x10000UL) return 0xffu;
    if (!prologue_ok_n(H.base, APPFW_MOV_FMT_FN, G_MOV_FMT, 5u) ||
        !prologue_ok_n(H.base, APPFW_MOV_FMT_BAK_FN, G_MOV_FMT_BAK, 5u)) return 0xffu;
    u32 *pfmt = FN(mode_t_, APPFW_MOV_FMT_FN)();
    u32 *pbak = FN(mode_t_, APPFW_MOV_FMT_BAK_FN)();
    if (!pfmt) return 0xffu;
    u32 fmt = *pfmt;
    if (fmt == OG_MOV_FMT_INVALID) {
        if (!pbak) return 0xffu;
        fmt = *pbak;
    }
    return (fmt < OG_MOV_FMT_INVALID) ? fmt : 0xffu;
}

static u32 read_movie_fps(void) {
    u32 fmt = read_movie_fmt();
    if (fmt == 0xffu || fmt < 5u || fmt > 11u) return 0xffu;
    if (!prologue_ok_n(H.base, APPFW_FPS_FMT5_FN, G_FPS_FMT5, 5u)) return 0xffu;
    u32 *pfps = FN(mode_t_, APPFW_FPS_FMT5_FN)();
    if (!pfps) return 0xffu;
    u32 *slot = pfps + (fmt - 5u) * 10u;
    u32 fps = slot[0];
    if (fps == 8u) fps = slot[2];
    return (fps <= 7u) ? fps : 0xffu;
}

static u32 read_apsc_mode(void) {
    if (H.base < 0x10000UL) return 0xffu;
    if (!prologue_ok_n(H.base, APPFW_APSC_FN, G_APSC, 5u)) return 0xffu;
    u64 bak_va = H.base + APPFW_APSC_BAK_OFF;
    if (*(const volatile u64 *)(bak_va + 8UL) != bak_va) return 0xffu;
    u32 v = *(const volatile u32 *)(H.base + APPFW_APSC_OFF);
    return (v <= 2u) ? v : 0xffu;
}

static u32 read_proxy_rec(void) {
    if (H.base < 0x10000UL) return 0xffu;
    if (!prologue_ok_n(H.base, APPFW_PROXY_FN, G_PROXY, 5u)) return 0xffu;
    u64 bak_va = H.base + APPFW_PROXY_BAK_OFF;
    if (*(const volatile u64 *)(bak_va + 8UL) != bak_va) return 0xffu;
    u32 v = *(const volatile u32 *)(H.base + APPFW_PROXY_OFF);
    return (v <= 2u) ? v : 0xffu;
}

static int parse_hex(const char *s, u64 *out, const char **endp) {
    u64 v = 0; int any = 0;
    while (*s) {
        u32 d;
        if (*s >= '0' && *s <= '9') d = (u32)(*s - '0');
        else if (*s >= 'a' && *s <= 'f') d = (u32)(*s - 'a' + 10);
        else if (*s >= 'A' && *s <= 'F') d = (u32)(*s - 'A' + 10);
        else break;
        v = (v << 4) | d;
        any = 1; s++;
    }
    *out = v; *endp = s;
    return any;
}

static int ends_with(const char *line, u32 n, const char *suf, u32 sl) {
    if (n < sl) return 0;
    for (u32 i = 0; i < sl; i++)
        if (line[n - sl + i] != suf[i]) return 0;
    return 1;
}

static int prologue_ok(u64 base, u64 off, const u32 *exp) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0; k < 8u; k++)
        if (p[k] != exp[k]) return 0;
    return 1;
}

/* Locate libmpr.so base (r-xp, foff==0, base+0x459f00 rw-p) AND libsencore.so base (r-xp, foff==0)! */
__attribute__((noinline)) static int find_lib_bases(u64 *out_mpr, u64 *out_sc) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_mpr[]  = "/libmpr.so";
    static const char s_sc[]   = "/libsencore.so";
    volatile struct data *d = DATA();
    u64 cached_mpr = __atomic_load_n(&d->libmpr_base, __ATOMIC_ACQUIRE);
    u64 cached_sc  = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cached_mpr && cached_sc) {
        *out_mpr = cached_mpr;
        *out_sc  = cached_sc;
        return 1;
    }

    long fd = sc3(56, -100, (long)s_maps, 0); /* O_RDONLY */
    if (fd < 0) return 0;

    u8 rbuf[512];
    char line[256];
    u32 ln = 0; int over = 0;
    u64 mpr_base = cached_mpr;
    int bss_rw = mpr_base ? 1 : 0;
    u64 sc_base = cached_sc;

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
            if (!over && ln > 20u) {
                u64 lo = 0, hi = 0, foff = 0;
                const char *p = line;
                if (parse_hex(p, &lo, &p) && *p == '-' && parse_hex(p + 1, &hi, &p) && *p == ' ') {
                    const char *perms = p + 1;
                    if (perms[0] && perms[1] && perms[2] && perms[3] && perms[4] == ' ') {
                        if (parse_hex(perms + 5, &foff, &p)) {
                            if (!mpr_base && foff == 0 && perms[0] == 'r' && perms[2] == 'x' &&
                                ends_with(line, ln, s_mpr, 10u)) {
                                mpr_base = lo;
                            }
                            if (mpr_base && !bss_rw && perms[0] == 'r' && perms[1] == 'w' &&
                                lo <= mpr_base + OG_MODE_REG_LM && mpr_base + OG_MODE_REG_LM + 4UL <= hi) {
                                bss_rw = 1;
                            }
                            if (!sc_base && foff == 0 && perms[0] == 'r' && perms[2] == 'x' &&
                                lo + LIBSC_MIN_RX <= hi && ends_with(line, ln, s_sc, 14u)) {
                                sc_base = lo;
                            }
                        }
                    }
                }
            }
            ln = 0; over = 0;
        }
    }
    sc1(57, fd);
    if (!mpr_base || !bss_rw) return 0;
    if (*(const volatile u32 *)mpr_base != 0x464c457fu) return 0; /* \x7fELF */
    if (sc_base && *(const volatile u32 *)sc_base == 0x464c457fu)
        __atomic_store_n(&d->libsencore_base, sc_base, __ATOMIC_RELEASE);
    else
        sc_base = 0;
    __atomic_store_n(&d->libmpr_base, mpr_base, __ATOMIC_RELEASE);
    *out_mpr = mpr_base;
    *out_sc  = sc_base;
    return 1;
}

static void sleep_20ms(void) {
    struct { long sec; long nsec; } ts;
    ts.sec  = 0L;
    ts.nsec = OG_DMM_RETRY_NS;
    (void)sc2(101, (long)&ts, 0); /* SYS_nanosleep */
}

__attribute__((noinline)) static int cp_read_lines(struct og_io *io, u64 addr, u32 len, u8 **out_at) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + len + 63UL) & ~63UL) - base);
    if (addr < OG_CP_LO || addr + len > OG_CP_HI || n > 4096u) return 0;
    for (u32 i = 0; i < n; i++) io->buf[i] = 0xeeu;
    if (io->xfer(0, base, io->phys, n) != 0) return 0;
    *out_at = io->buf + (addr - base);
    return 1;
}

__attribute__((noinline)) static int cp_write_lines(struct og_io *io, u64 addr, u32 len, int cached) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + len + 63UL) & ~63UL) - base);
    if (addr < OG_CP_LO || addr + len > OG_CP_HI || n > 4096u) return 0;
    if (io->xfer(1, io->phys, base, n) != 0) return 0;
    /* Post-DMA L1 D-cache + L2 PL310 invalidate on cached cpapp ranges eliminates speculative/stale fills! */
    if (cached) {
        if (!io->ccache || io->ccache(1, base, n) != 0) return 0;
    }
    return 1;
}

__attribute__((noinline)) static u32 label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct data *d = DATA();
    u64 a = (u64)FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    for (u32 k = 0; k < 7u; k++)
        if (((const volatile u32 *)(lb + LIBOBJ_INST))[k] != G_INST[k]) return 2u;
    for (u32 k = 0; k < 8u; k++)
        if (((const volatile u32 *)(lb + LIBOBJ_MKTEXT))[k] != G_MKTEXT[k]) return 2u;
    u64 impl = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 3u;
    for (u32 k = 0; k < OG_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + OG_LABELS[k].va_a);
        u32 vb = *(const volatile u32 *)(H.base + OG_LABELS[k].va_b);
        if (!(va == OG_LABELS[k].exp_a || (va >> 24) == 1u) ||
            !(vb == OG_LABELS[k].exp_b || (vb >> 24) == 1u)) return 4u;
    }
    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 k = 0; k < OG_NLABELS && code == 1u; k++) {
        int id = ((mktext_t)(lb + LIBOBJ_MKTEXT))((void *)table, OG_LABELS[k].text, (void *)&d->rec[2u * k]);
        if (id == -1 || ((u32)id >> 24) != 1u) { code = 3u; break; }
        if (!k) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + OG_LABELS[k].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + OG_LABELS[k].va_b)) != 4) code = 5u;
    }
    sc1(57, fd);
    return code;
}

static void trigger_vdf_layout(void) {
    volatile u32 io[16];
    for (u32 k = 0; k < 16u; k++) io[k] = 0u;
    FN(layout_t, APPFW_VDF_LAYOUT)((void *)io, (void *)(io + 12));
}
#else
static u32 sysmode(void) { return host_sysmode(); }
static u32 read_rec_status(void) { return host_rec_status(); }
static int read_normal_movie_mode(u32 *out_shoot_mode) {
    u32 v = host_shoot_mode();
    if (out_shoot_mode) *out_shoot_mode = v;
    return is_normal_movie_shoot_mode(v);
}
static int  movie_switch_prologues_ok(void) { return 1; }
static int  model_lock_is_owned(void) { return host_model_lock_owned(); }
static void call_release_model_mutex(void) { host_release_model_mutex(); }
static void call_restraint_model_mutex(void) { host_restraint_model_mutex(); }
static u32  call_get_img_req_id(void) { return host_get_img_req_id(); }
static void call_img_set_still_ee(u32 req_id, u32 *out_err) { host_img_set_still_ee(req_id, out_err); }
static void call_img_set_movie_ee(u32 req_id, u32 *out_err) { host_img_set_movie_ee(req_id, out_err); }
static void call_mpr_exit_rec(u32 *out_err) { host_mpr_exit_rec(out_err); }
static void call_mpr_enter_rec(u32 shoot_mode, u32 *out_err) { host_mpr_enter_rec(shoot_mode, out_err); }
static int uvc_streaming_active(void) { return (host_uvc_mode() != 0u) ? 1 : 0; }
static u32 read_movie_fmt(void)       { return host_movie_fmt(); }
static u32 read_movie_fps(void)       { return host_movie_fps(); }
static u32 read_apsc_mode(void)       { return host_apsc_mode(); }
static u32 read_proxy_rec(void)       { return host_proxy_rec(); }
static int cp_read_lines(struct og_io *io, u64 addr, u32 len, u8 **out_at) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + len + 63UL) & ~63UL) - base);
    if (addr < OG_CP_LO || addr + len > OG_CP_HI || n > 4096u) return 0;
    if (host_cp_dma(0, base, io->buf, n) != 0) return 0;
    *out_at = io->buf + (addr - base);
    return 1;
}
static int cp_write_lines(struct og_io *io, u64 addr, u32 len, int cached) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + len + 63UL) & ~63UL) - base);
    if (addr < OG_CP_LO || addr + len > OG_CP_HI || n > 4096u) return 0;
    if (host_cp_dma(1, base, io->buf, n) != 0) return 0;
    if (cached && host_cp_cache_inv(base, n) != 0) return 0;
    return 1;
}
static u32 label_make(void) { return (u32)host_label_make(); }
static void trigger_vdf_layout(void) { host_vdf_layout(); }
#endif

static void ensure_labels(void) {
    volatile struct data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 r = label_make();
    __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
}

__attribute__((noinline)) static void og_emit_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg) {
#ifndef HOST_TEST
    u64 base = H.base;
#else
    u64 base = 0ULL;
#endif
    (void)ux_post_toast(base, UX_SRC_OG, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
}

__attribute__((noinline)) static void og_publish_pill(u32 accent, const char *text) {
#ifndef HOST_TEST
    natv_u64 base = (natv_u64)H.base;
#else
    natv_u64 base = 0ULL;
#endif
    volatile struct natv_bus *bus = natv_discover_bus(base);
    if (bus) {
        (void)natv_publish_pill(bus, UX_SRC_OG, accent, NATV_PF_SHOW_REC, 0u, 0u, text);
    }
}

__attribute__((noinline)) static void og_clear_pill(void) {
#ifndef HOST_TEST
    natv_u64 base = (natv_u64)H.base;
#else
    natv_u64 base = 0ULL;
#endif
    volatile struct natv_bus *bus = natv_discover_bus(base);
    if (bus) {
        (void)natv_clear_pill(bus, UX_SRC_OG);
    }
}

__attribute__((noinline)) static void og_emit_uvc_toast(void) {
    og_emit_toast(UX_PRIO_WARN, UX_ACCENT_WARN, 3000u, "UVC ACTIVE * 16:9 SAFE (FILM LIVE)");
}

__attribute__((noinline)) static void og_emit_mode_ux(u32 mode) {
    if (mode == 0u) {
        og_clear_pill();
        og_emit_toast(UX_PRIO_ACTION, UX_ACCENT_SLATE, 1500u, "OPEN GATE * OFF (16:9)");
        return;
    }
    u32 fps = read_movie_fps();
    u32 want_fps = OG_IS_PAL ? 3u : 4u; /* PAL 25p (3) / NTSC 24p (4) */
    if (fps != 0xffu && fps != want_fps) {
        if (OG_IS_PAL) {
            og_emit_toast(UX_PRIO_ACTION, UX_ACCENT_GOLD, 2600u, "OG ARMED * SET 25P FPS");
            og_publish_pill(NATV_ACCENT_GOLD, "OG ARMED * SET 25P");
        } else {
            og_emit_toast(UX_PRIO_ACTION, UX_ACCENT_GOLD, 2600u, "OG ARMED * SET 24P FPS");
            og_publish_pill(NATV_ACCENT_GOLD, "OG ARMED * SET 24P");
        }
        return;
    }
    if (mode >= 2u && mode <= 4u && read_proxy_rec() == OG_PROXY_ON) {
        og_emit_toast(UX_PRIO_ACTION, UX_ACCENT_GOLD, 2600u, "OG >4K * TURN PROXY OFF");
        og_publish_pill(NATV_ACCENT_GOLD, "OG >4K * PROXY ON");
        return;
    }
    if (mode == 1u) {
        og_emit_toast(UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u, "OPEN GATE * 4K 3:2 READY");
        og_publish_pill(NATV_ACCENT_CYAN, "OG 4K 3:2 * READY");
    } else if (mode == 2u) {
        og_emit_toast(UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u, "OPEN GATE * 5.7K 3:2 READY");
        og_publish_pill(NATV_ACCENT_CYAN, "OG 5.7K * READY");
    } else if (mode == 3u) {
        og_emit_toast(UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u, "OPEN GATE * 6.9K 2.4:1 READY");
        og_publish_pill(NATV_ACCENT_CYAN, "OG 6.9K * READY");
    } else if (mode == 4u) {
        og_emit_toast(UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u, "OPEN GATE * 5.7K 2.4:1 READY");
        og_publish_pill(NATV_ACCENT_CYAN, "OG 5.7K 2.4 * RDY");
    } else {
        og_emit_toast(UX_PRIO_ACTION, UX_ACCENT_CYAN, 1500u, "OPEN GATE * 4K 2.4:1 READY");
        og_publish_pill(NATV_ACCENT_CYAN, "OG 4K 2.4 * READY");
    }
}

/* Wave 33: Ver. 2.01-proven In-Movie Quiesce & Restart (Zero Stills-Dial Dance!):
 *   1. Suspend ModelLock (0x02e06a24) so background mpr/CP event threads can never deadlock.
 *   2. mpr::ExitRec (0x0357cf94) -> VIDEO_ENC_CLOSE (ImolaRemoveCh + frees Imola2 DMM pools).
 *   3. img::set_still_ee (0x03546040, 0x3003) -> CP LiroSeq MOVIE_EE (0x08) -> STILL_EE (0x02)
 *      (exact quiescent hardware state proven safe in Stills mode; releases Movie 0x43f YC pool!).
 *   4. Caller runs atomic 4-space transactional patch (with strict reverse-order rollback).
 *   5. UNCONDITIONAL og_movie_restart(): img::set_movie_ee (0x035461e8, 0x3000) -> STILL_EE -> MOVIE_EE
 *      -> mpr::EnterRec (0x0357cde0, VIDEO_ENC_OPEN reading patched av-cam + libmpr) -> restraint_model_mutex (0x02e07630). */
struct og_movie_ctx {
    u32 shoot_mode;
    int released_lock;
    int quiesced;
};

__attribute__((noinline)) static int og_movie_quiesce(u32 shoot_mode, struct og_movie_ctx *mq) {
    mq->shoot_mode = shoot_mode;
    mq->released_lock = 0;
    mq->quiesced = 0;
    if (!movie_switch_prologues_ok()) return 0;

    if (model_lock_is_owned()) {
        call_release_model_mutex();
        mq->released_lock = 1;
    }

    u32 mpr_err = 1u;
    call_mpr_exit_rec(&mpr_err);
    if (mpr_err != 0u) {
        if (mq->released_lock) {
            call_restraint_model_mutex();
            mq->released_lock = 0;
        }
        return 0;
    }

    u32 req_id = call_get_img_req_id();
    u32 ee_err = 1u;
    call_img_set_still_ee(req_id, &ee_err);
    if (ee_err != 0u) {
        u32 re_err = 1u;
        call_mpr_enter_rec(shoot_mode, &re_err);
        if (mq->released_lock) {
            call_restraint_model_mutex();
            mq->released_lock = 0;
        }
        return 0;
    }

    mq->quiesced = 1;
    return 1;
}

__attribute__((noinline)) static int og_movie_restart(struct og_movie_ctx *mq) {
    if (!mq->quiesced) return 1;
    u32 req_id = call_get_img_req_id();
    u32 ee_err = 1u;
    call_img_set_movie_ee(req_id, &ee_err);

    u32 mpr_err = 1u;
    call_mpr_enter_rec(mq->shoot_mode, &mpr_err);

    if (mq->released_lock) {
        call_restraint_model_mutex();
        mq->released_lock = 0;
    }
    mq->quiesced = 0;
    return (ee_err == 0u && mpr_enter_err_ok(mpr_err)) ? 1 : 0;
}

/* ------------------------------------------------------------------ Pure Table Check / Apply Engine */

/* Check every run in a 6-mode split table (format: u16 off, u8 len, len*6 bytes for modes 0..5; end: len==0). */
static int split_tbl_matches(const u8 *rec, const u8 *tbl, u32 mode) {
    const u8 *p = tbl;
    for (;;) {
        u32 off = (u32)p[0] | ((u32)p[1] << 8);
        u32 len = p[2];
        p += 3;
        if (len == 0u) return 1;
        const u8 *exp = p + mode * len;
        for (u32 i = 0; i < len; i++)
            if (rec[off + i] != exp[i]) return 0;
        p += 6u * len;
    }
}

static void split_tbl_apply(u8 *rec, const u8 *tbl, u32 mode) {
    const u8 *p = tbl;
    for (;;) {
        u32 off = (u32)p[0] | ((u32)p[1] << 8);
        u32 len = p[2];
        p += 3;
        if (len == 0u) return;
        const u8 *src = p + mode * len;
        for (u32 i = 0; i < len; i++)
            rec[off + i] = src[i];
        p += 6u * len;
    }
}

static int write_split_record(struct og_io *io, u64 addr, const u8 *tbl, u32 target) {
    u8 *at = 0;
    if (!cp_read_lines(io, addr, OG_SPLIT_LEN, &at)) return 0;
    split_tbl_apply(at, tbl, target);
    if (!cp_write_lines(io, addr, OG_SPLIT_LEN, 1)) return 0;
    if (!cp_read_lines(io, addr, OG_SPLIT_LEN, &at)) return 0;
    return split_tbl_matches(at, tbl, target);
}

static int check_small_sites(struct og_io *io, u32 is_og) {
    for (u32 k = 0; k < OG_NSMALL; k++) {
        const struct og_small_site *s = &OG_SMALL[k];
        const u8 *exp = is_og ? s->og : s->stock;
        u8 *at = 0;
        if (!cp_read_lines(io, s->addr, s->len, &at)) return 0;
        for (u32 i = 0; i < s->len; i++)
            if (at[i] != exp[i]) return 0;
    }
    return 1;
}

static int write_small_sites(struct og_io *io, u32 is_og, u32 *done_count) {
    *done_count = 0;
    for (u32 k = 0; k < OG_NSMALL; k++) {
        const struct og_small_site *s = &OG_SMALL[k];
        const u8 *src = is_og ? s->og : s->stock;
        u8 *at = 0;
        if (!cp_read_lines(io, s->addr, s->len, &at)) return 0;
        for (u32 i = 0; i < s->len; i++) at[i] = src[i];
        *done_count = k + 1u;
        if (!cp_write_lines(io, s->addr, s->len, 1)) return 0;
        if (!cp_read_lines(io, s->addr, s->len, &at)) return 0;
        for (u32 i = 0; i < s->len; i++)
            if (at[i] != src[i]) return 0;
    }
    return 1;
}

static int rollback_small_sites(struct og_io *io, u32 orig_is_og, u32 count) {
    int ok = 1;
    for (u32 j = count; j > 0u; j--) {
        const struct og_small_site *s = &OG_SMALL[j - 1u];
        const u8 *src = orig_is_og ? s->og : s->stock;
        u8 *at = 0;
        if (!cp_read_lines(io, s->addr, s->len, &at)) { ok = 0; continue; }
        for (u32 i = 0; i < s->len; i++) at[i] = src[i];
        if (!cp_write_lines(io, s->addr, s->len, 1)) ok = 0;
    }
    return ok;
}

static int find_drv_record(struct og_io *io, u64 *out_addr) {
    u8 *p = 0;
    if (!cp_read_lines(io, OG_IMAGER, 4u, &p)) return 0;
    u32 ctrl = le32(p);
    if (bad_cp_ptr(ctrl) || !cp_read_lines(io, (u64)ctrl + OG_CTRL_DRV, 4u, &p)) return 0;
    u32 obj = le32(p);
    if (bad_cp_ptr(obj) || !cp_read_lines(io, obj, 0x18u, &p)) return 0;
    u32 count = le32(p + 4), ids = le32(p + 8), base = le32(p + 0x10);
    if (count == 0u || count > 64u || bad_cp_ptr(ids) || bad_cp_ptr(base)) return 0;
    if (!cp_read_lines(io, ids, count * 4u, &p)) return 0;
    u32 idx = 0xffu;
    for (u32 i = 0; i < count; i++) {
        if (le32(p + 4u * i) == OG_MODE_ID) { idx = i; break; }
    }
    if (idx == 0xffu) return 0;
    u64 rec_addr = (u64)base + (u64)idx * OG_REC_LEN;
    if (rec_addr + OG_REC_LEN > OG_CP_HI) return 0;
    *out_addr = rec_addr;
    return 1;
}

static int check_drv_record(struct og_io *io, u64 rec_addr, u32 is_og) {
    const u8 *exp = is_og ? OG_DRV_OG : OG_DRV_STOCK;
    u8 *at = 0;
    if (!cp_read_lines(io, rec_addr, OG_REC_LEN, &at)) return 0;
    for (u32 i = 0; i < OG_DRV_BYTES; i++)
        if (at[OG_DRV_OFFS[i]] != exp[i]) return 0;
    return 1;
}

static int write_drv_record(struct og_io *io, u64 rec_addr, u32 is_og) {
    const u8 *src = is_og ? OG_DRV_OG : OG_DRV_STOCK;
    u8 *at = 0;
    if (!cp_read_lines(io, rec_addr, OG_REC_LEN, &at)) return 0;
    for (u32 i = 0; i < OG_DRV_BYTES; i++) at[OG_DRV_OFFS[i]] = src[i];
    if (!cp_write_lines(io, rec_addr, OG_REC_LEN, 1)) return 0;
    if (!cp_read_lines(io, rec_addr, OG_REC_LEN, &at)) return 0;
    for (u32 i = 0; i < OG_DRV_BYTES; i++)
        if (at[OG_DRV_OFFS[i]] != src[i]) return 0;
    return 1;
}

/* av-cam.bin: 4 stock guards + delta-encoded 549-run 4-mode table */
static int check_av_guards(const volatile u8 *win) {
    for (u32 k = 0; k < OG_AV_NGUARDS; k++) {
        const struct og_av_guard *g = &OG_AV_GUARDS[k];
        u32 rel = g->off - (u32)OG_AV_WIN_BASE;
        for (u32 i = 0; i < g->len; i++)
            if (win[rel + i] != g->bytes[i]) return 0;
    }
    return 1;
}

/* Wave 42 boot-compat helper: check if rel_off is one of the 24 Mode 1 4K 3:2 HEVC PredMode/M
 * bytes that unowned cold-boot og_multi_file_w15_c2_v1 writes as 3 (fixed to 1 here to prevent
 * Imola2 VCD MultiBuf 0x00e98000 > DMM 0x0477 0x00d90000 overflow err 0x3000!). */
static int is_m1_legacy_hevc_rel(u32 rel_off) {
    for (u32 k = 0u; k < OG_M1_LEGACY_HEVC_CNT; k++) {
        if (OG_M1_LEGACY_HEVC_RELS[k] == rel_off) return 1;
    }
    return 0;
}

static int check_av_mode_ex(const volatile u8 *win, u32 mode, int *out_legacy_m1) {
    if (out_legacy_m1) *out_legacy_m1 = 0;
    const u8 *p = OG_AV_TBL;
    u32 cur_off = 0;
    for (;;) {
        u32 delta = (u32)p[0] | ((u32)p[1] << 8);
        u32 len = p[2];
        p += 3;
        if (len == 0u) return 1;
        cur_off += delta;
        const u8 *exp = p + mode * len;
        for (u32 i = 0; i < len; i++) {
            u8 got = win[cur_off + i];
            if (got != exp[i]) {
                if (mode == 1u && exp[i] == 1u && got == 3u && is_m1_legacy_hevc_rel(cur_off + i)) {
                    if (out_legacy_m1) *out_legacy_m1 = 1;
                    continue;
                }
                return 0;
            }
        }
        p += 6u * len;
    }
}

static int check_av_mode(const volatile u8 *win, u32 mode) {
    return check_av_mode_ex(win, mode, 0);
}

static int write_av_mode(volatile u8 *win, u32 target) {
    const u8 *p = OG_AV_TBL;
    u32 cur_off = 0;
    for (;;) {
        u32 delta = (u32)p[0] | ((u32)p[1] << 8);
        u32 len = p[2];
        p += 3;
        if (len == 0u) break;
        cur_off += delta;
        const u8 *src = p + target * len;
        for (u32 i = 0; i < len; i++)
            if (win[cur_off + i] != src[i]) win[cur_off + i] = src[i];
        p += 6u * len;
    }
    DMB_ISH();
    int leg = 0;
    return check_av_mode_ex(win, target, &leg) && (leg == 0);
}

/* Wave 42 Silent Boot-Heal for Legacy Mode 1 (PredMode=3 -> 1):
 * Runs ONCE while quiescent in Stills (sm == 2, rec == 0, 0 DMM, 0 CP DMA) so even if cold-boot
 * og_multi_file_w15 left 3840x2560 HEVC at PredMode=3, av-cam.bin is upgraded to PredMode=1 BEFORE
 * the user ever switches to Movie mode and hits REC! */
__attribute__((noinline)) static void maybe_heal_legacy_m1_in_stills(void) {
    volatile struct data *d = DATA();
    if (__atomic_load_n(&d->m1_hevc_healed, __ATOMIC_ACQUIRE) != 0u) return;
    if (sysmode() != 2u || read_rec_status() != 0u || uvc_streaming_active()) return;
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) return;
    if (__atomic_load_n(&d->m1_hevc_healed, __ATOMIC_ACQUIRE) == 0u) {
        u32 status = 0u;
#ifndef HOST_TEST
        static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
        long fd_wb = sc3(56, -100, (long)s_mem, 2); /* O_RDWR, Normal WB DRAM */
        if (fd_wb >= 0) {
            long m_av = sc6(222, 0, (long)OG_AV_WIN_LEN, 3, 1, fd_wb,
                            (long)(OG_AV_PHYS + OG_AV_WIN_BASE));
            if ((m_av & 0xfffL) == 0 && (u64)m_av < 0xfffffffffffff000UL) {
                volatile u8 *win = (volatile u8 *)m_av;
                if (check_av_guards(win)) {
                    int leg = 0;
                    if (check_av_mode_ex(win, 1u, &leg)) {
                        if (leg) status = write_av_mode(win, 1u) ? 2u : 0u;
                        else     status = 1u;
                    } else {
                        status = 1u;
                    }
                }
                sc2(215, m_av, (long)OG_AV_WIN_LEN);
            }
            sc1(57, fd_wb);
        }
#else
        u8 *win = host_av_map();
        if (win) {
            if (check_av_guards(win)) {
                int leg = 0;
                if (check_av_mode_ex(win, 1u, &leg)) {
                    if (leg) status = write_av_mode(win, 1u) ? 2u : 0u;
                    else     status = 1u;
                } else {
                    status = 1u;
                }
            }
            host_av_unmap(win);
        }
#endif
        if (status != 0u) __atomic_store_n(&d->m1_hevc_healed, status, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
}

/* LCD / dsqmenu line helpers (ONLY touched when crossing Off <-> OG!) */
static int read_lcd_line(struct og_io *io, u32 idx, u32 *out_w) {
    const struct og_lcd_desc *d = &OG_LCD_DESC[idx];
    u8 *at = 0;
    if (!cp_read_lines(io, d->line, 64u, &at)) return 0;
    const u32 *g = OG_LCD_GPOOL + d->g_off;
    for (u32 k = 0; k < d->ng; k++) {
        int off_w = (int)d->base + (int)g[2u * k];
        if (le32(at + 4u * (u32)off_w) != g[2u * k + 1u]) return 0;
    }
    for (u32 i = 0; i < d->nw; i++)
        out_w[i] = le32(at + 4u * ((u32)d->base + i));
    return 1;
}

static int write_lcd_line(struct og_io *io, u32 idx, const u32 *vals) {
    const struct og_lcd_desc *d = &OG_LCD_DESC[idx];
    u8 *at = 0;
    if (!cp_read_lines(io, d->line, 64u, &at)) return 0;
    for (u32 i = 0; i < d->nw; i++)
        put_le32(at + 4u * ((u32)d->base + i), vals[i]);
    if (!cp_write_lines(io, d->line, 64u, 1)) return 0;
    if (!cp_read_lines(io, d->line, 64u, &at)) return 0;
    for (u32 i = 0; i < d->nw; i++)
        if (le32(at + 4u * ((u32)d->base + i)) != vals[i]) return 0;
    return 1;
}

/* Accept stock 16:9 / 3:2 / 2.4:1 (Line B = stock 9/16, A in {0, 3}) AND any legacy dsqmenu_c2_v1
 * Line B word pair (k in 1..8, A in {0, 2, 3}) since Wave 12 never overwrites .text Line B at runtime! */
static int is_valid_dsq_state(u32 a0, u32 b0, u32 b1) {
    for (u32 k = 0u; k < OG_NDSQ_B; k++) {
        if (OG_DSQ_B[2u * k] == b0 && OG_DSQ_B[2u * k + 1u] == b1) {
            if (k == 0u) return (a0 == 0u || a0 == 3u);
            return (a0 == 0u || a0 == 2u || a0 == 3u);
        }
    }
    return 0;
}

static int read_cp_mode_reg(struct og_io *io, u32 *raw_out) {
    u8 *at = 0;
    if (!cp_read_lines(io, OG_MODE_REG_CP, 4u, &at)) return 0;
    *raw_out = le32(at);
    return 1;
}

static int write_cp_mode_reg(struct og_io *io, u32 val) {
    u8 *at = 0;
    if (!cp_read_lines(io, OG_MODE_REG_CP, 4u, &at)) return 0;
    put_le32(at, val);
    /* Normal Write-Back Cacheable RW (SOLID BOOT 0x108000..0x127fff, L2=0x41f, C=1, B=1, S=1):
     * MUST invalidate CP L1D+L2 via sen_control_cache_cp(1, 0x00115780, 64) so SyncRCCalc never reads stale cache! */
    if (!cp_write_lines(io, OG_MODE_REG_CP, 4u, 1)) return 0;
    if (!cp_read_lines(io, OG_MODE_REG_CP, 4u, &at)) return 0;
    return le32(at) == val;
}

/* Classify og_multi_cp hook sites @ 0x004d43b0..bb and 0x004d43cc..d7 in a single 128B DMA read:
 *   OG_HOOKS_PATCHED (1): og_multi_cp hooks are live in CP RAM
 *   OG_HOOKS_STOCK   (2): CP reloaded fresh to stock /cp/cpapp-b.bin (e.g. WBI power-switch OFF->ON)
 *   OG_HOOKS_FOREIGN (0): DMA error or unrecognized/corrupt bytes (refuse with 0 writes!) */
static u32 check_cp_hooks_state(struct og_io *io) {
    u8 *at = 0;
    if (!cp_read_lines(io, OG_HOOK0_ADDR, OG_HOOK_SPAN, &at)) return OG_HOOKS_FOREIGN;
    u32 got[6];
    got[0] = le32(at + 0x00u);
    got[1] = le32(at + 0x04u);
    got[2] = le32(at + 0x08u);
    got[3] = le32(at + OG_HOOK1_REL + 0x00u);
    got[4] = le32(at + OG_HOOK1_REL + 0x04u);
    got[5] = le32(at + OG_HOOK1_REL + 0x08u);
    int all_patch = 1, all_stock = 1;
    for (u32 i = 0u; i < 6u; i++) {
        if (got[i] != OG_HOOK_PATCH[i]) all_patch = 0;
        if (got[i] != OG_HOOK_STOCK[i]) all_stock = 0;
    }
    if (all_patch) return OG_HOOKS_PATCHED;
    if (all_stock) return OG_HOOKS_STOCK;
    return OG_HOOKS_FOREIGN;
}

/* ------------------------------------------------------------------ Core 4-Space Query & Switcher */

/* Lock-free RAM-only mode query for hot og_get() polling (0 DMM, 0 /dev/mem, 0 PCIe DMA!).
 * og_menu is the sole writer of libmpr_base + 0x459f00 (kept in transactional lockstep with
 * cpapp 0x00115780 under rollback). Full 2-register cross-check runs inside do_switch_inner(). */
static u32 query_live_mode_fast(void) {
    volatile struct data *d = DATA();
#ifndef HOST_TEST
    u64 lm_base = __atomic_load_n(&d->libmpr_base, __ATOMIC_ACQUIRE);
    if (!lm_base) {
        u64 sc_base = 0;
        if (!find_lib_bases(&lm_base, &sc_base)) {
            d->err = OG_ERR_LIBMPR;
            return OG_NONE;
        }
    }
    DMB_ISH();
    u32 lm_raw = *(const volatile u32 *)(lm_base + OG_MODE_REG_LM);
#else
    volatile u32 *lm_ptr = host_lm_mode_ptr();
    if (!lm_ptr) {
        d->err = OG_ERR_LIBMPR;
        return OG_NONE;
    }
    u32 lm_raw = *lm_ptr;
#endif
    d->lm_raw = lm_raw;
    return decode_mode_word(lm_raw);
}

__attribute__((noinline)) static u32 do_switch_inner(struct og_io *io, u32 target, u32 allow_movie, u32 *out_err) {
    volatile struct data *d = DATA();
    *out_err = OG_ERR_OK;
    if (target >= 6u) { *out_err = OG_ERR_BADARG; return 0u; }
    u32 sm = sysmode();
    if (sm != 2u && !(allow_movie && sm == 3u)) { *out_err = OG_ERR_NOTSTILL; return 0u; }

    /* 1. Read cpapp + libmpr mode registers & verify og_multi_cp hook state FIRST! */
#ifndef HOST_TEST
    volatile u32 *lm_ptr = (volatile u32 *)(io->lm_base + OG_MODE_REG_LM);
#else
    volatile u32 *lm_ptr = io->lm_reg;
#endif
    u32 lm_raw_orig = *lm_ptr;
    d->lm_raw = lm_raw_orig;
    u32 lm_cur = decode_mode_word(lm_raw_orig);

    u32 cp_raw_orig = 0u;
    if (!read_cp_mode_reg(io, &cp_raw_orig)) {
        d->cp_raw = 0xffffffffu;
        *out_err = OG_ERR_DESYNC;
        return 0u;
    }
    d->cp_raw = cp_raw_orig;

    u32 hook_st = check_cp_hooks_state(io);
    if (hook_st == OG_HOOKS_STOCK) {
        /* Case 1: CP cold-reloaded stock /cp/cpapp-b.bin (e.g. WBI power-switch OFF->ON via upm.ko
         * inacting_cp -> C2M_OFF) while AP (im.elf + libmpr + av-cam.bin @ 0x401000000) survived in
         * LPDDR4 self-refresh! NEVER hot-patch CP .text hooks (sen_control_cache_cp only runs DCIMVAC
         * L1D+L2 and cannot invalidate CP L1 I-cache). Instead self-heal AP state to consistent Stock
         * Off 16:9 (3840x2160) so og_menu never stays stuck on 6.9K and future clips never record
         * mismatched moov/SPS headers, then signal OG_ERR_CP_RELOADED for the RED OSD Toast! */
        if (check_av_guards(io->av_win) && !check_av_mode(io->av_win, 0u)) {
            for (u32 m = 1u; m < 6u; m++) {
                if (check_av_mode(io->av_win, m)) {
                    (void)write_av_mode(io->av_win, 0u);
                    break;
                }
            }
        }
        u32 off_reg = OG_MAGIC_PREFIX | 0u;
#ifndef HOST_TEST
        *lm_ptr = off_reg;
        DMB_ISH();
#else
        (void)host_lm_write_mode(lm_ptr, off_reg);
#endif
        d->lm_raw = *lm_ptr;
        d->last   = 0u;
        og_clear_pill();
        *out_err  = OG_ERR_CP_RELOADED;
        return 0u;
    }
    if (hook_st != OG_HOOKS_PATCHED) {
        *out_err = OG_ERR_DESYNC;
        return 0u;
    }

    u32 cur = decode_mode_word(cp_raw_orig);
    int resync_regs = 0;
    if (cur >= 6u || cur != lm_cur) {
        /* Case 2: og_multi_cp hooks ARE intact in CP RAM, only CP[0x00115780] / libmpr+0x459f00
         * desynced! Identify the unique active mode m in 0..5 from actual hardware tables
         * (av-cam.bin + CP split0 + split1 + small sites + DrvParam), re-sync, and complete switch! */
        if (!check_av_guards(io->av_win)) { *out_err = OG_ERR_AVGUARD; return 0u; }
        u32 found = OG_NONE, found_cnt = 0u;
        for (u32 m = 0u; m < 6u; m++) {
            if (check_av_mode(io->av_win, m)) {
                found = m;
                found_cnt++;
            }
        }
        if (found_cnt != 1u || found >= 6u) { *out_err = OG_ERR_DESYNC; return 0u; }
        u8 *at_chk = 0;
        u32 f_og = (found != 0u) ? 1u : 0u;
        u64 f_drv = 0UL;
        if (!cp_read_lines(io, OG_SPLIT0_ADDR, OG_SPLIT_LEN, &at_chk) ||
            !split_tbl_matches(at_chk, OG_SPLIT0_TBL, found) ||
            !cp_read_lines(io, OG_SPLIT1_ADDR, OG_SPLIT_LEN, &at_chk) ||
            !split_tbl_matches(at_chk, OG_SPLIT1_TBL, found) ||
            !check_small_sites(io, f_og) ||
            !find_drv_record(io, &f_drv) ||
            !check_drv_record(io, f_drv, f_og)) {
            *out_err = OG_ERR_DESYNC;
            return 0u;
        }
        cur = found;
        resync_regs = 1;
    }

    /* Already in target mode -> idempotent no-op (or heal legacy Mode 1 HEVC PredMode=3->1 / re-sync registers)! */
    if (cur == target) {
        if (cur == 1u && check_av_guards(io->av_win)) {
            int leg_m1 = 0;
            if (check_av_mode_ex(io->av_win, 1u, &leg_m1) && leg_m1) {
                if (!write_av_mode(io->av_win, 1u)) {
                    *out_err = OG_ERR_WRITE;
                    return 0u;
                }
                __atomic_store_n(&d->m1_hevc_healed, 2u, __ATOMIC_RELEASE);
            }
        }
        if (resync_regs) {
            u32 sync_reg = OG_MAGIC_PREFIX | cur;
            if (!write_cp_mode_reg(io, sync_reg)) {
                *out_err = OG_ERR_WRITE;
                return 0u;
            }
            d->cp_raw = sync_reg;
#ifndef HOST_TEST
            *lm_ptr = sync_reg;
            DMB_ISH();
            if (*lm_ptr != sync_reg) {
                (void)write_cp_mode_reg(io, cp_raw_orig);
                d->cp_raw = cp_raw_orig;
                *out_err = OG_ERR_WRITE;
                return 0u;
            }
#else
            if (!host_lm_write_mode(lm_ptr, sync_reg)) {
                (void)write_cp_mode_reg(io, cp_raw_orig);
                d->cp_raw = cp_raw_orig;
                *out_err = OG_ERR_WRITE;
                return 0u;
            }
#endif
            d->lm_raw = sync_reg;
        }
        return 1u;
    }

    /* 2. Full pre-flight verification across ALL 4 spaces BEFORE writing a single byte! */
    u8 *at = 0;
    if (!cp_read_lines(io, OG_SPLIT0_ADDR, OG_SPLIT_LEN, &at) ||
        !split_tbl_matches(at, OG_SPLIT0_TBL, cur)) {
        *out_err = OG_ERR_SPLIT0; return 0u;
    }
    if (!cp_read_lines(io, OG_SPLIT1_ADDR, OG_SPLIT_LEN, &at) ||
        !split_tbl_matches(at, OG_SPLIT1_TBL, cur)) {
        *out_err = OG_ERR_SPLIT1; return 0u;
    }

    u32 cur_og = (cur != 0u) ? 1u : 0u;
    u32 tgt_og = (target != 0u) ? 1u : 0u;
    u32 cross_off = (cur_og != tgt_og) ? 1u : 0u;
    u32 cur_fam = lcd_family(cur);
    u32 tgt_fam = lcd_family(target);
    u32 cross_lcd = (cur_fam != tgt_fam) ? 1u : 0u;

    if (!check_small_sites(io, cur_og)) { *out_err = OG_ERR_SMALL; return 0u; }

    u64 drv_addr = 0;
    if (!find_drv_record(io, &drv_addr)) { *out_err = OG_ERR_DRVCHAIN; return 0u; }
    if (!check_drv_record(io, drv_addr, cur_og)) { *out_err = OG_ERR_DRVDATA; return 0u; }

    if (!check_av_guards(io->av_win)) { *out_err = OG_ERR_AVGUARD; return 0u; }
    if (!check_av_mode(io->av_win, cur)) { *out_err = OG_ERR_AVDATA; return 0u; }

    /* LCD/EVF LiveView pre-flight ONLY when crossing between the 3 aspect families (16:9 / 3:2 / 2.4:1)! */
    u32 orig_a[2] = { 0, 0 }, orig_b[2] = { 0, 0 }, orig_t[3][2] = { {0,0}, {0,0}, {0,0} };
    if (cross_lcd) {
        if (!read_lcd_line(io, 0u, orig_a) || !read_lcd_line(io, 1u, orig_b) ||
            !read_lcd_line(io, 2u, orig_t[0]) || !read_lcd_line(io, 3u, orig_t[1]) ||
            !read_lcd_line(io, 4u, orig_t[2])) {
            *out_err = OG_ERR_LCDGUARD; return 0u;
        }
        /* RT-03: Accept stock 16:9 (A=3, B=9/16), 3:2 (A=0, B=9/16), 2.4:1 (A=3, B=5/12),
         * AND all 9 exact dsqmenu (A, B) pairs so any de-squeeze state never deadlocks! */
        if (!is_valid_dsq_state(orig_a[0], orig_b[0], orig_b[1])) {
            *out_err = OG_ERR_LCDDATA; return 0u;
        }
    }

    /* 3. Transactional Commit (Stages 1..8) with strict reverse-order rollback! */
    u32 stage = 0u;
    u32 small_done = 0u;
    u32 lcd_a_wrote = 0u, lcd_t_done = 0u;
    u32 new_reg = OG_MAGIC_PREFIX | target;

    /* Stage 1: cpapp split 0 (0xd57c18) */
    if (!write_split_record(io, OG_SPLIT0_ADDR, OG_SPLIT0_TBL, target)) { stage = 1u; goto rollback; }
    stage = 1u;

    /* Stage 2: cpapp split 1 (0xd587d0) */
    if (!write_split_record(io, OG_SPLIT1_ADDR, OG_SPLIT1_TBL, target)) { stage = 2u; goto rollback; }
    stage = 2u;

    /* Stage 3 & 4: small sites + DrvParam ONLY when crossing Off <-> OG */
    if (cross_off) {
        if (!write_small_sites(io, tgt_og, &small_done)) { stage = 3u; goto rollback; }
        stage = 3u;
        if (!write_drv_record(io, drv_addr, tgt_og)) { stage = 4u; goto rollback; }
        stage = 4u;
    }

    /* Stage 5: av-cam.bin 549 runs (Normal Write-Back coherent DRAM) */
    if (!write_av_mode(io->av_win, target)) { stage = 5u; goto rollback; }
    stage = 5u;

    /* Stage 6: cpapp Write-Back Cacheable mode word @ 0x00115780 (DMA + L1D/L2 invalidate) */
    if (!write_cp_mode_reg(io, new_reg)) { stage = 6u; goto rollback; }
    d->cp_raw = new_reg;
    stage = 6u;

    /* Stage 7: libmpr RW .bss mode word @ libmpr_base + 0x459f00 */
#ifndef HOST_TEST
    *lm_ptr = new_reg;
    DMB_ISH();
    if (*lm_ptr != new_reg) { stage = 7u; goto rollback; }
#else
    if (!host_lm_write_mode(lm_ptr, new_reg)) { stage = 7u; goto rollback; }
#endif
    d->lm_raw = new_reg;
    stage = 7u;

    /* Stage 8: LCD / EVF LiveView aspect framing ONLY when crossing aspect families (16:9 / 3:2 / 2.4:1)!
     * Wave 12 ZERO-RUNTIME-.text-PATCHING: NEVER write Line B (0x001f9154 .text)! sen_control_cache_cp(1,...)
     * only invalidates L1D+L2 (DCIMVAC) and never CPAPP L1 I-cache, so runtime .text writes left stale 9/16
     * in I-cache. Line B stays permanently stock 9/16; evffill_c2_v1 dynamically reads coherent RW
     * OG_MODE_REG_CP (0x00115780) & PB_ASPECT_REG_CP (0x001157d0) via D-cache! Stage 8 updates only pure
     * D-cache data words: Line A (0x001f8f4c) and OSD/VDF preview rect tables T0..T2 (0xec4350/c8/440). */
    if (cross_lcd) {
        u32 want_a[1];
        u32 want_t[2];
        if (tgt_fam == 1u) {
            want_a[0] = 0u;
            want_t[0] = 0x00000000u;
            want_t[1] = 0x01e00280u; /* (0, 0, 640, 480) */
        } else if (tgt_fam == 0u) {
            want_a[0] = 3u;
            want_t[0] = 0x00260000u;
            want_t[1] = 0x01940280u; /* (0, 38, 640, 404) */
        } else {
            want_a[0] = 3u;
            want_t[0] = 0x005a0000u;
            want_t[1] = 0x012c0280u; /* (0, 90, 640, 300) */
        }
        lcd_a_wrote = 1u;
        if (!write_lcd_line(io, 0u, want_a)) { stage = 8u; goto rollback; }
        for (u32 t = 0; t < 3u; t++) {
            lcd_t_done = t + 1u;
            if (!write_lcd_line(io, 2u + t, want_t)) { stage = 8u; goto rollback; }
        }
        trigger_vdf_layout();
    }

    /* 100% volatile RAM-only: ZERO NVRAM/Backup writes! */
    return 1u;

rollback:
    {
        u32 rb_fail = 0u;
        /* Strict reverse-order rollback across EVERY touched stage! */
        if (stage >= 8u && cross_lcd) {
            for (u32 t = lcd_t_done; t > 0u; t--)
                if (!write_lcd_line(io, 2u + (t - 1u), orig_t[t - 1u])) rb_fail = 1u;
            if (lcd_a_wrote && !write_lcd_line(io, 0u, orig_a)) rb_fail = 1u;
        }
        if (stage >= 7u) {
#ifndef HOST_TEST
            *lm_ptr = lm_raw_orig;
            DMB_ISH();
            if (*lm_ptr != lm_raw_orig) rb_fail = 1u;
#else
            if (!host_lm_write_mode(lm_ptr, lm_raw_orig)) rb_fail = 1u;
#endif
            d->lm_raw = *lm_ptr;
        }
        if (stage >= 6u) {
            if (!write_cp_mode_reg(io, cp_raw_orig)) rb_fail = 1u;
            else d->cp_raw = cp_raw_orig;
        }
        if (stage >= 5u && !write_av_mode(io->av_win, cur)) rb_fail = 1u;
        if (stage >= 4u && cross_off && !write_drv_record(io, drv_addr, cur_og)) rb_fail = 1u;
        if (stage >= 3u && cross_off && !rollback_small_sites(io, cur_og, small_done)) rb_fail = 1u;
        if (stage >= 2u && !write_split_record(io, OG_SPLIT1_ADDR, OG_SPLIT1_TBL, cur)) rb_fail = 1u;
        if (stage >= 1u && !write_split_record(io, OG_SPLIT0_ADDR, OG_SPLIT0_TBL, cur)) rb_fail = 1u;
        *out_err = rb_fail ? OG_ERR_ROLLBACK : OG_ERR_WRITE;
    }
    return 0u;
}

/* ------------------------------------------------------------------ Resource Wrapper (acquire/release all OS handles) */
#ifndef HOST_TEST
__attribute__((noinline)) static u32 run_with_io(u32 target, u32 allow_movie, u32 *out_err) {
    static const char s_alloc[]  = "_Z9dmm_allocjPj";
    static const char s_free[]   = "_Z8dmm_freej";
    static const char s_xfer[]   = "sen_dma_transfer";
    static const char s_ccache[] = "_Z20sen_control_cache_cpimj";
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";

    volatile struct data *d = DATA();
    *out_err = OG_ERR_OK;
    u64 lm_base = 0, sc_base = 0;
    if (!find_lib_bases(&lm_base, &sc_base)) { *out_err = OG_ERR_LIBMPR; return 0u; }

    /* Prefer direct libsencore.so base+offset after 8-word prologue guard (im.elf/appFw lack DT_NEEDED),
     * falling back to dlsym(0, ...) if needed; require ALL 4 symbols including sen_control_cache_cp! */
    alloc_t  alloc = 0;
    free_t   dfree = 0;
    xfer_t   xfer  = 0;
    ccache_t cc    = 0;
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
    if (!alloc || !dfree || !xfer || !cc) { *out_err = OG_ERR_DLSYM; return 0u; }

    /* Cooperatively request scope_osd (DMYL v1) to yield persistent DMM Unit 0x192 before alloc! */
    int yielded = scope_dmm_yield_acquire((sdy_u64)H.base);
    u32 handle = 0u;
    u64 phys = 0UL;
    for (u32 attempt = 0u; attempt <= OG_DMM_MAX_RETRIES; attempt++) {
        handle = 0u;
        phys = alloc(4096u, &handle);
        if (phys) break;
        if (attempt < OG_DMM_MAX_RETRIES) {
            d->dmm_retry++;
            sleep_20ms();
        }
    }
    if (!phys) {
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        d->dmm_fail++;
        *out_err = OG_ERR_ALLOC;
        return 0u;
    }

    u32 res = 0u;
    if (!(phys & 0x3fUL) && phys >= 0x400000000UL && phys + 4096UL <= 0x500000000UL) {
        /* 1. DMM PCIe DMA bounce buffer: /dev/mem O_RDWR | O_SYNC (exact dsqmenu_c2/readcheck pattern) */
        long fd_sync = sc3(56, -100, (long)s_mem, 2 | 0x101000);
        if (fd_sync >= 0) {
            u64 lead = phys & 0xfffUL;
            u64 maplen = (lead + 4096UL + 0xfffUL) & ~0xfffUL;
            long m_dma = sc6(222, 0, (long)maplen, 3, 1, fd_sync, (long)(phys - lead));
            if ((m_dma & 0xfffL) == 0 && (u64)m_dma < 0xfffffffffffff000UL) {
                struct og_io io;
                io.xfer    = xfer;
                io.ccache  = cc;
                io.phys    = phys;
                io.buf     = (u8 *)(m_dma + (long)lead);
                io.av_win  = 0;
                io.lm_base = lm_base;

                /* 2. av-cam.bin Normal Write-Back Cacheable DRAM (:ex): /dev/mem O_RDWR (NO O_SYNC!) */
                long fd_wb = sc3(56, -100, (long)s_mem, 2);
                if (fd_wb >= 0) {
                    long m_av = sc6(222, 0, (long)OG_AV_WIN_LEN, 3, 1, fd_wb,
                                    (long)(OG_AV_PHYS + OG_AV_WIN_BASE));
                    if ((m_av & 0xfffL) == 0 && (u64)m_av < 0xfffffffffffff000UL) {
                        io.av_win = (u8 *)m_av;
                        res = do_switch_inner(&io, target, allow_movie, out_err);
                        sc2(215, m_av, (long)OG_AV_WIN_LEN);
                    } else {
                        *out_err = OG_ERR_DEVMEM;
                    }
                    sc1(57, fd_wb);
                } else {
                    *out_err = OG_ERR_DEVMEM;
                }
                sc2(215, m_dma, (long)maplen);
            } else {
                *out_err = OG_ERR_DEVMEM;
            }
            sc1(57, fd_sync);
        } else {
            *out_err = OG_ERR_DEVMEM;
        }
    } else {
        d->dmm_fail++;
        *out_err = OG_ERR_ALLOC;
    }
    dfree(handle);
    if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
    return res;
}
#else
static u32 run_with_io(u32 target, u32 allow_movie, u32 *out_err) {
    volatile struct data *d = DATA();
    *out_err = OG_ERR_OK;
    struct og_io io;
    io.lm_reg = host_lm_mode_ptr();
    if (!io.lm_reg) { *out_err = OG_ERR_LIBMPR; return 0u; }
    int yielded = scope_dmm_yield_acquire(0ULL);
    int got_dmm = 0;
    for (u32 attempt = 0u; attempt <= OG_DMM_MAX_RETRIES; attempt++) {
        if (host_dmm_alloc() == 0) { got_dmm = 1; break; }
        if (attempt < OG_DMM_MAX_RETRIES) {
            d->dmm_retry++;
            host_sleep_retry();
        }
    }
    if (!got_dmm) {
        if (yielded) scope_dmm_yield_release(0ULL);
        d->dmm_fail++;
        *out_err = OG_ERR_ALLOC;
        return 0u;
    }
    io.av_win = host_av_map();
    if (!io.av_win) {
        host_dmm_free();
        if (yielded) scope_dmm_yield_release(0ULL);
        *out_err = OG_ERR_DEVMEM;
        return 0u;
    }
    u32 r = do_switch_inner(&io, target, allow_movie, out_err);
    host_av_unmap(io.av_win);
    host_dmm_free();
    if (yielded) scope_dmm_yield_release(0ULL);
    return r;
}
#endif


/* Wave 33 Optional 'DDXP' Bad-Pixel DDX Peer Sync (0-overhead no-op if ddx_badpixel_c2_v1 is not loaded).
 * Invoked ONLY while CP is quiescent (Stills sm==2 or Movie sm==3 inside STILL_EE) & after local DMM/DMYL release! */
#define PEER_DDX_LEAF_VA  0x05AE6AD8UL
#define PEER_DDX_MAGIC    0x50584444u /* 'DDXP' */

typedef u32 (*ddx_peer_sync_fn_t)(u32 og_reg_hint, u32 ff60_reg_hint);

__attribute__((noinline))
static void notify_ddx_peer_sync(u32 og_reg_hint, u32 ff60_reg_hint) {
#ifndef HOST_TEST
    if (H.base < 0x10000UL) return;
    u64 avail_ptr = *(const volatile u64 *)(H.base + PEER_DDX_LEAF_VA + 0xA8UL);
    if (avail_ptr < 0x10040UL) return;
    if (avail_ptr >= H.base && avail_ptr < H.base + 0x9900000UL) return;
    u64 hdr_va = avail_ptr - 0x40UL;
    if ((hdr_va & 0xfffUL) != 0UL) return;
    const volatile u32 *hdr = (const volatile u32 *)hdr_va;
    if (hdr[0] != PEER_DDX_MAGIC || hdr[1] != 1u) return;
    u64 peer_base = *(const volatile u64 *)(hdr_va + 0x08UL);
    if (peer_base != H.base) return;
    u32 e_sync = hdr[13]; /* +0x34: e_peer_sync */
    if (e_sync < 0x40u || e_sync > 0xE000u) return;
    ((ddx_peer_sync_fn_t)(hdr_va + (u64)e_sync))(og_reg_hint, ff60_reg_hint);
#else
    (void)og_reg_hint; (void)ff60_reg_hint;
#endif
}

/* ------------------------------------------------------------------ 5 Menu Entrypoints */

/* leaf +0x70 & all 6 rows' +0x58: create runtime labels BEFORE first paint and return 1
 * (matching 67/115 stock Sony Ver. 2.01 Movie-only leaves + 0x01b753d0 init cache; Stills-mode
 * hiding is strictly enforced by Sony's native leaf+0x28=0/leaf+0x29=1 @ 0x01b7662c & 0x01b6f650,
 * all 6 rows +0x1c=0/+0x1d=1, and Movie-only Fn 0x3e1a73c / Custom Key col9 mask!). */
u32 og_cond(void) {
    ensure_labels();
    maybe_heal_legacy_m1_in_stills();
    return 1u;
}

/* leaf +0xa8 & all 6 rows' inhibit +0x98: nonzero = greyed out.
 * Wave 35: Active & enabled in idle Normal Movie (sm == 3, rec == 0, non-S&Q/TL); hidden/unavailable in Stills! */
u32 og_avail(void) {
    ensure_labels();
    maybe_heal_legacy_m1_in_stills();
    u32 sm = sysmode();
    if (sm == 3u && read_rec_status() == 0u && read_normal_movie_mode(0)) return 0u;
    return 1u;
}

/* leaf +0x78: returns browsed staged choice, else lock-free RAM-only live mode (0 DMM, 0 DMA!) */
u32 og_get(void) {
    volatile struct data *d = DATA();
    ensure_labels();
    u32 s = d->staged;
    d->gets++;
    if (s) return s - 1u;
    u32 now = query_live_mode_fast();
    d->last = now;
    return (now < 6u) ? now : 1u;
}

/* leaf +0x80: stage browsed choice (0..5) */
void og_set(u32 raw) {
    ensure_labels();
    if (raw < 6u) DATA()->staged = raw + 1u;
}

/* leaf +0x88: confirm alias (577->0, 578->1, 579->2, 1545->3, 1541->4, 1538->5) -> serialized transactional 4-space switch! */
u32 og_commit(u32 alias) {
    volatile struct data *d = DATA();
    ensure_labels();

    /* Atomic CAS serialization + pending_alias coalescing:
     * Prevents re-entrant switches from rapid 0x00d4 live-commit scroll events while guaranteeing
     * the user's final resting selection is never dropped if scrolled past Off 16:9 mid-DMA! */
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) {
        __atomic_store_n(&d->pending_alias, alias + 1u, __ATOMIC_RELEASE);
        d->busy_skip++;
        return 0u;
    }
    __atomic_store_n(&d->pending_alias, 0u, __ATOMIC_RELEASE);

    u32 ok = 0u;
    for (;;) {
        u32 target = OG_NONE;
        for (u32 k = 0; k < 6u; k++)
            if (OG_ALIASES[k] == alias) target = k;

        u32 sm = sysmode();
        d->staged      = 0u;
        d->commits++;
        d->last_sm     = sm;
        d->last_alias  = alias;
        d->last_target = target;

        ok = 0u;
        u32 err = OG_ERR_OK;
        u32 shoot_mode = 0u;
        if (target >= 6u) {
            err = OG_ERR_BADARG;
        } else if (sm != 2u && sm != 3u) {
            err = OG_ERR_NOTSTILL;
        } else if (sm == 3u && read_rec_status() != 0u) {
            err = OG_ERR_REC_ACTIVE;
            og_emit_toast(UX_PRIO_WARN, UX_ACCENT_WARN, 3000u, "OPEN GATE * STOP REC FIRST");
        } else if (sm == 3u && !read_normal_movie_mode(&shoot_mode)) {
            err = OG_ERR_NOTSTILL;
        } else if (uvc_streaming_active()) {
            err = OG_ERR_UVC_ACTIVE;
            og_emit_uvc_toast();
        } else if (target >= 2u && target <= 4u && read_movie_fmt() == OG_MOV_FMT_XAVC_SI_4K) {
            /* Wave 42 Fail-Closed Guard: 5.7K/6.9K + XAVC S-I 4K requires CD=0x0bde0000 (189.9 MiB) > A0_57K 0x0477 (13.56 MiB) -> err 0x6000! */
            err = OG_ERR_FMT_SI;
            og_emit_toast(UX_PRIO_WARN, UX_ACCENT_WARN, 3000u, "OPEN GATE * USE HS/S FOR >4K");
            og_publish_pill(NATV_ACCENT_WARN, "OG >4K * USE HS/S");
        } else if (target != 0u && read_apsc_mode() == OG_APSC_ON) {
            /* Wave 42 Fail-Closed Guard: APS-C S35 == ON forces S35 0x08c1 sensor readout while OG sets 3:2 / >4K stride -> tearing/freeze! */
            err = OG_ERR_APSC_ON;
            og_emit_toast(UX_PRIO_WARN, UX_ACCENT_WARN, 3000u, "OPEN GATE * TURN APS-C S35 OFF");
            og_publish_pill(NATV_ACCENT_WARN, "OG * APS-C S35 ON");
        } else if (sm == 3u) {
            struct og_movie_ctx mq;
            if (!og_movie_quiesce(shoot_mode, &mq)) {
                err = OG_ERR_QUIESCE;
                og_emit_toast(UX_PRIO_WARN, UX_ACCENT_WARN, 3000u, "OPEN GATE * MOVIE QUIESCE BUSY");
            } else {
                ok = run_with_io(target, 1u, &err);
                if (ok) notify_ddx_peer_sync(OG_MAGIC_PREFIX | target, 0xFFFFFFFFu);
                int rest_ok = og_movie_restart(&mq);
                if (ok && !rest_ok) {
                    ok = 0u;
                    err = OG_ERR_RESTART;
                    og_emit_toast(UX_PRIO_WARN, UX_ACCENT_WARN, 3000u, "OPEN GATE * MOVIE RESTART ERR");
                }
            }
        } else {
            ok = run_with_io(target, 0u, &err);
            if (ok) notify_ddx_peer_sync(OG_MAGIC_PREFIX | target, 0xFFFFFFFFu);
        }

        d->err = err;
        if (ok) {
            d->last = target;
            d->ok_cnt++;
            og_emit_mode_ux(target);
        } else {
            d->fail_cnt++;
        }

        u32 pend = __atomic_exchange_n(&d->pending_alias, 0u, __ATOMIC_ACQ_REL);
        if (pend != 0u && err != OG_ERR_CP_RELOADED) {
            alias = pend - 1u;
            continue;
        }
        __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
        /* Close narrow race if a live-commit arrived between pending_alias=0 and busy=0 */
        if (err != OG_ERR_CP_RELOADED &&
            __atomic_load_n(&d->pending_alias, __ATOMIC_ACQUIRE) != 0u &&
            __atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) == 0u) {
            pend = __atomic_exchange_n(&d->pending_alias, 0u, __ATOMIC_ACQ_REL);
            if (pend != 0u) {
                alias = pend - 1u;
                continue;
            }
            __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
        }
        break;
    }
    return ok;
}
