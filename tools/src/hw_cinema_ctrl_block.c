/*
 * hw_cinema_ctrl_block.c — Wave 32 Hardware Cinema Control Runtime PIC Block
 *                          (`hw_cinema_ctrl_c2_v1`, Levels 36/37/38, Tab 0 G01 #15 of 18)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Exclusive Ver. 2.01 Resource Allocation (100% Dead-Owner, 0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05A19C10 (didx=0x0174, grp=369 < 1425, sid=0x060B, en9=0->1,
 *                  scr20=0x02E1, scr24=0x00F0->0x04B7, stmv=(1,1), in_tab=0, ev_pairs=0,
 *                  sole parent cont cid=0x0173 @ 0x05A5A658 with vis4c=0, vis4e=0!)
 *   - Native Rows: ALL 8 contiguous iconless rows 0x05A63628..0x05A63B30 (aliases 1281..1288,
 *                  grp=369 native -> 0 RB-tree rebinds, 0 clab_rel_ptrs, 0 live-leaf owners!)
 *   - Cinema Lab : Tab 0 G01 #15 ("Cinema HW Control", G01: 14 -> 15 <= 18)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave, 0 libObj vtable hooks!
 *   - Toast Bus  : Lock-free UXMB v1 priority toast bus (UX_SRC_HWCTRL = 31u)
 *   - Hardware   : 100% volatile Linux IPC (libObj:0x000CA684 UIPC 0x90B80904 slot=2 +
 *                  appFw:0x035358B8 Cetus TX PIDs 0x40B1 / 0x40CE / 0x40D4 / 0x40B8 +
 *                  appFw:0x034E552C VDF BB send-wait 0x92840747 cmds 0x013D + 0x011A),
 *                  0 CP patches, 0 NVRAM, 0 NAND, 0 FP/SIMD, 0 ADRP, 0 ARMv8.1 LSE!
 */
#include "hw_cinema_ctrl_core.h"

typedef hw_u8  u8;
typedef hw_u16 u16;
typedef hw_u32 u32;
typedef hw_i32 i32;
typedef hw_u64 u64;
typedef hw_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

/* Verified Ver. 2.01 cross-core IPC entrypoints */
typedef int   (*libobj_uipc_send_t)(void *unused_x0, const void *payload, u32 len, u32 uipc_dst);
typedef int   (*libobj_osal_sync_t)(void *unused_x0, void *buf, u32 len, u32 osal_dst);
typedef void  (*appfw_cetus_tx_t)(u32 ch, const void *tx_pkt, u64 tx_len,
                                  u32 rx_pid, void *rx_buf, u64 rx_len);
typedef void  (*appfw_bb_send_wait_t)(u32 dst, const void *tx_pkt, i32 tx_len,
                                      void *rx_buf, i32 rx_len);

struct hwctrl_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "hw_cinema_ctrl_pool.h"
#else
#ifndef HWCTRL_NLABELS
#define HWCTRL_NLABELS 9u
static const u32 HWCTRL_ALIASES[HWCTRL_NROWS] = {
    1281u, 1282u, 1283u, 1284u, 1285u, 1286u, 1287u, 1288u
};
#endif
#endif

#include "ux_toast_bus.h"

#define HWCTRL_WORKER_STOPPED    0u
#define HWCTRL_WORKER_STARTING   1u
#define HWCTRL_WORKER_RUNNING    2u

#define HWCTRL_TOAST_STD_MS      1800u
#define HWCTRL_TOAST_BOKEH_MS    2200u
#define HWCTRL_TOAST_WARN_MS     2600u

/* Linux AArch64 ABI syscall numbers */
#define HWCTRL_AT_FDCWD          (-100L)
#define HWCTRL_NR_OPENAT         56L
#define HWCTRL_NR_CLOSE          57L
#define HWCTRL_NR_READ           63L
#define HWCTRL_NR_PWRITE64       68L
#define HWCTRL_NR_NANOSLEEP      101L
#define HWCTRL_NR_CLOCK_GETTIME  113L

#define HWCTRL_O_RDONLY          0L
#define HWCTRL_O_RDWR            2L

/* 8 extra pre-allocated dynamic state labels (all (id >> 24) == 1u!) */
#define HWCTRL_EXTRA_LABELS      8u

/*
 * Standardized 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
 */
struct hwctrl_hdr {
    u32 magic, version; /* +0x00: 'CHWC', +0x04: 1 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4096 B RW anonymous volatile control page */
    u32 e_avail;        /* +0x18: 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 8 */
    u32 e_worker;       /* +0x30: hwctrl_worker_main */
    u32 e_teardown;     /* +0x34: hwctrl_teardown_sync (guaranteed L38 HW restore!) */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct hwctrl_hdr) == 0x40u, "hwctrl_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct hwctrl_hdr, magic)      == 0x00u, "hdr.magic");
_Static_assert(__builtin_offsetof(struct hwctrl_hdr, version)    == 0x04u, "hdr.version");
_Static_assert(__builtin_offsetof(struct hwctrl_hdr, base)       == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct hwctrl_hdr, data)       == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct hwctrl_hdr, e_avail)    == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct hwctrl_hdr, e_worker)   == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct hwctrl_hdr, e_teardown) == 0x34u, "hdr.e_teardown");

/*
 * 4096 B anonymous RW volatile control & telemetry page (H.data).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 read-only diagnostics.
 */
struct hwctrl_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & IPC telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 tally_mode;         /* +0x24 (dw[9]): 0=Off, 1=Steady, 2=1Hz Pulse */
    u32 bokeh_en;           /* +0x28 (dw[10]): 0=Off, 1=Auto Hybrid >1/1000 */
    u32 therm_dim_en;       /* +0x2c (dw[11]): 0=Off, 1=Auto 48C LCD Dim */
    u32 stealth_dim;        /* +0x30 (dw[12]): 0=Off, 1=Manual Stealth LCD Dim */
    u32 evf_120_en;         /* +0x34 (dw[13]): 0=Off, 1=Force 120Hz EVF */
    u32 teardown_done;      /* +0x38 (dw[14]): 1 once L38 HW restore completed */
    u32 tally_hw_on;        /* +0x3c (dw[15]): live slot=2 LED state (0=OFF, 1=ON) */
    u32 ipc_tally_calls;    /* +0x40 (dw[16]): UIPC 0x90B80904 sends */
    u32 ipc_40ce_calls;     /* +0x44 (dw[17]): PID 0x40B1 + 0x40CE shutter pair sends */
    u32 ipc_404d_calls;     /* +0x48 (dw[18]): VDF 0x013D + 0x011A LCD brightness sends */
    u32 ipc_evf_calls;      /* +0x4c (dw[19]): PID 0x40D4 + 0x40B8 pair sends */

    /* 0x50+: Extended live state, telemetry & dynamic label cache (dw[20..39] readable by L36!) */
    u32 bokeh_hw_type;      /* +0x50 (dw[20]): 0x40B1: 0=EFCS, 1=Elec */
    u32 bokeh_hw_40ce;      /* +0x54 (dw[21]): 0x40CE: 0=Auto, 1=Mech/EFCS, 2=Elec */
    u32 lcd_hw_dimmed;      /* +0x58 (dw[22]): 0=Normal, 1=Dimmed (VDF level 1) */
    u32 last_lcd_level;     /* +0x5c (dw[23]): last VDF LCD level written (1..14) */
    u32 evf_hw_locked;      /* +0x60 (dw[24]): 0=Restored, 1=120Hz Locked */
    u32 tally_rear_on;      /* +0x64 (dw[25]): live Rear Access LED state (0=OFF, 1=ON) */
    u32 ipc_rear_calls;     /* +0x68 (dw[26]): OSAL 0x004E013B Rear Access LED sends */
    u32 ipc_pmic_calls;     /* +0x6c (dw[27]): OSAL 0x902801D4 Front PMIC sends */
    u32 last_front_rc;      /* +0x70 (dw[28]): last Front PMIC OSAL return code */
    u32 last_rear_rc;       /* +0x74 (dw[29]): last Rear Access OSAL return code */
    u32 last_lcd_rx;        /* +0x78 (dw[30]): last VDF 0x011A rx[2] status word */
    u32 last_sid;           /* +0x7c (dw[31]): last ScreenManager top SID */
    u32 last_menu_open;     /* +0x80 (dw[32]): last is_menu_open flag */
    u32 last_user_lcd_lvl;  /* +0x84 (dw[33]): last resolved user LCD level (2..14) */
    u32 tally_test_req;     /* +0x88 (dw[34]): 1 = pending 300 ms dual-LED pulse */
    u32 tally_test_runs;    /* +0x8c (dw[35]) */
    u32 last_sysmode;       /* +0x90 (dw[36]) */
    u32 last_rec_stat;      /* +0x94 (dw[37]) */
    u32 last_tv_num;        /* +0x98 (dw[38]) */
    u32 last_tv_den;        /* +0x9c (dw[39]) */
    u32 last_flash;
    i32 last_temp_dc;
    u32 last_evf_fr;
    u32 ticks;
    u32 worker_spawns;
    u32 worker_exits;
    u32 synth_ms_lo;

    /* Pre-allocated runtime text IDs for dynamic menu rows 0..4 */
    u32 id_tally_off;
    u32 id_tally_both;
    u32 id_tally_pulse;
    u32 id_tally_rear;
    u32 id_tally_front;
    u32 id_bokeh_off;
    u32 id_bokeh_on;
    u32 id_therm_off;
    u32 id_therm_on;
    u32 id_stealth_off;
    u32 id_stealth_on;
    u32 id_evf_off;
    u32 id_evf_on;
    u32 pad_align0;

    u64 libobj_base;
    hwctrl_fsm_t fsm;
    u64 rec[2u * (HWCTRL_NLABELS + HWCTRL_EXTRA_LABELS)];
};

_Static_assert(__builtin_offsetof(struct hwctrl_data, shutdown)      == 0x1Cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct hwctrl_data, worker_state)  == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct hwctrl_data, tally_mode)    == 0x24u, "dw[9] tally_mode");
_Static_assert(__builtin_offsetof(struct hwctrl_data, bokeh_en)      == 0x28u, "dw[10] bokeh_en");
_Static_assert(__builtin_offsetof(struct hwctrl_data, therm_dim_en)  == 0x2Cu, "dw[11] therm_dim_en");
_Static_assert(__builtin_offsetof(struct hwctrl_data, stealth_dim)   == 0x30u, "dw[12] stealth_dim");
_Static_assert(__builtin_offsetof(struct hwctrl_data, evf_120_en)    == 0x34u, "dw[13] evf_120_en");
_Static_assert(__builtin_offsetof(struct hwctrl_data, teardown_done) == 0x38u, "dw[14] teardown_done");
_Static_assert(__builtin_offsetof(struct hwctrl_data, tally_hw_on)   == 0x3Cu, "dw[15] tally_hw_on");
_Static_assert(sizeof(struct hwctrl_data) <= 4096u, "hwctrl_data must fit inside 4096 B page");

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct hwctrl_hdr H = {
    HWCTRL_MAGIC, HWCTRL_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, HWCTRL_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct hwctrl_data *)H.data)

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

static void sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)sc2(HWCTRL_NR_NANOSLEEP, (long)&ts, 0L);
}

static u64 read_monotonic_ms(void) {
    struct { long sec; long nsec; } ts;
    ts.sec = 0L; ts.nsec = 0L;
    if (sc2(HWCTRL_NR_CLOCK_GETTIME, 1L /* CLOCK_MONOTONIC */, (long)&ts) == 0L && ts.sec >= 0L) {
        return (u64)ts.sec * 1000ULL + (u64)(ts.nsec / 1000000L);
    }
    volatile struct hwctrl_data *d = DATA();
    d->synth_ms_lo += 50u;
    return (u64)d->synth_ms_lo;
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
 * strictly FALSE in offline/headless QEMU smoke harness -> 0 accidental IPC calls! */
static int cetus_runtime_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    return (mgr >= 0x10000ULL) ? 1 : 0;
}

static u64 resolve_libobj_base(volatile struct hwctrl_data *d) {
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

static u32 read_sysmode(void) {
    if (!prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_rec_status(void) {
    u32 master = 0u, procam = 0u, slot1 = 0u;
    if (prologue_ok(H.base, APPFW_REC_MASTER_FN, G_REC_MASTER, 5u)) {
        master = *(const volatile u32 *)(H.base + APPFW_REC_MASTER_OFF);
    }
    if (prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) {
        procam = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
    }
    if (prologue_ok(H.base, APPFW_REC_SLOT1_FN, G_REC_SLOT1, 5u)) {
        slot1 = *(const volatile u32 *)(H.base + APPFW_REC_SLOT1_OFF);
    }
    return hwctrl_fuse_rec_status3(master, procam, slot1);
}

static u32 read_active_sid(void) {
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4B7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4B7u;
    return hwctrl_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2E8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static int read_sysfs_i32_file(const char *path, i32 *out_val) {
    long fd = sc3(HWCTRL_NR_OPENAT, HWCTRL_AT_FDCWD, (long)path, HWCTRL_O_RDONLY);
    if (fd < 0) return 0;
    char buf[32];
    long r = sc3(HWCTRL_NR_READ, fd, (long)buf, (long)(sizeof(buf) - 1u));
    (void)sc1(HWCTRL_NR_CLOSE, fd);
    if (r <= 0) return 0;
    buf[r] = '\0';
    return hwctrl_parse_sysfs_i32(buf, (u32)r, out_val);
}

static i32 poll_sysfs_peak_dc(void) {
    static const char tz_paths[4][40] = {
        "/sys/class/thermal/thermal_zone0/temp",
        "/sys/class/thermal/thermal_zone1/temp",
        "/sys/class/thermal/thermal_zone2/temp",
        "/sys/class/thermal/thermal_zone3/temp",
    };
    i32 best = HWCTRL_TEMP_INVALID_DC;
    for (u32 i = 0u; i < 4u; i++) {
        i32 raw_t = 0;
        if (read_sysfs_i32_file(tz_paths[i], &raw_t)) {
            i32 dc = hwctrl_sysfs_temp_to_dc(raw_t);
            if (dc != HWCTRL_TEMP_INVALID_DC && (best == HWCTRL_TEMP_INVALID_DC || dc > best)) {
                best = dc;
            }
        }
    }
    return best;
}

__attribute__((noinline))
static void read_hw_sensors(hwctrl_sensors_t *out, i32 cached_sysfs_dc) {
    hwctrl_zero_bytes(out, (u32)sizeof(*out));
    out->now_ms  = read_monotonic_ms();
    out->sysmode = read_sysmode();
    out->rec_stat = read_rec_status();
    out->temp_dc = HWCTRL_TEMP_INVALID_DC;

    u32 sid = read_active_sid();
    DATA()->last_sid = sid;
    out->is_menu_open = (cetus_runtime_ready() && !hwctrl_is_liveview_sid(sid)) ? 1u : 0u;
    out->evf_active   = (cetus_runtime_ready() && hwctrl_is_evf_sid(sid)) ? 1u : 0u;

    i32 cmos_c = 0, board_c = 0;
    u32 sony_warn = 0u;
    u32 sh_silent = HWCTRL_SHUTTER_EFCS;
    u32 sh_anti   = HWCTRL_40CE_AUTO;
    u32 lcd_mode  = 1u, lcd_step = 2u, lcd_auto = 0u, lcd_force = 0u;
    u32 lcd_prm_ok = 0u;
    if (H.base >= 0x10000ULL) {
        if (prologue_ok(H.base, APPFW_GETTER_SHUT, G_SHUT, 5u)) {
            u32 sn = *(const volatile u32 *)(H.base + APPFW_SHUT_OFF);
            u32 sd = *(const volatile u32 *)(H.base + APPFW_SHUT_OFF + 4ULL);
            if (sn > 0u && sn <= 600u && sd > 0u && sd <= 80000u) {
                out->tv_num = sn;
                out->tv_den = sd;
            }
        }
        if (prologue_ok(H.base, APPFW_GETTER_STROBE, G_STROBE, 5u)) {
            if (*(const volatile u32 *)(H.base + APPFW_STROBE_OFF) != 0u) out->flash_active = 1u;
        }
        if (prologue_ok(H.base, APPFW_GETTER_FLASH_S2, G_FLASH_S2, 5u)) {
            if (*(const volatile u32 *)(H.base + APPFW_FLASH_S2_OFF) != 0u) out->flash_active = 1u;
        }
        if (prologue_ok(H.base, APPFW_GETTER_IMAGER_TEMP, G_IMAGER_TEMP, 5u)) {
            i32 tc = *(const volatile i32 *)(H.base + APPFW_IMAGER_TEMP_OFF);
            if (tc > 0 && tc <= 95) cmos_c = tc;
        }
        if (prologue_ok(H.base, APPFW_GETTER_TEMP_BOX,  G_TEMP_BOX,  5u) &&
            prologue_ok(H.base, APPFW_GETTER_TEMP_BATT, G_TEMP_BATT, 5u)) {
            u32 box_st  = *(const volatile u32 *)(H.base + APPFW_TEMP_STATE_BOX_OFF);
            u32 batt_st = *(const volatile u32 *)(H.base + APPFW_TEMP_STATE_BATT_OFF);
            sony_warn = hwctrl_decode_sony_temp_warn_201(box_st, batt_st);
        }
        if (prologue_ok(H.base, APPFW_GETTER_BOARD_TEMP, G_BOARD_TEMP, 5u)) {
            i32 bc = *(const volatile i32 *)(H.base + APPFW_BOARD_TEMP_OFF);
            if (bc > 0 && bc <= 95) board_c = bc;
        }
        if (prologue_ok(H.base, APPFW_GETTER_FINDER_FR, G_FINDER_FR, 5u)) {
            u32 fr = *(const volatile u32 *)(H.base + APPFW_FINDER_FR_OFF);
            out->cur_evf_fr = (fr <= 1u) ? fr : 0u;
        }
        if (prologue_ok(H.base, APPFW_GETTER_SHUTTER_SILENT, G_SHUTTER_SILENT, 5u)) {
            u32 sv = *(const volatile u32 *)(H.base + APPFW_SHUTTER_SILENT_OFF);
            sh_silent = hwctrl_decode_prm_silent(sv);
        }
        if (prologue_ok(H.base, APPFW_GETTER_SHUTTER_ANTI, G_SHUTTER_ANTI, 5u)) {
            u32 av = *(const volatile u32 *)(H.base + APPFW_SHUTTER_ANTI_OFF);
            sh_anti = hwctrl_decode_prm_shutter_type(av);
        }
        if (prologue_ok(H.base, APPFW_GETTER_LCD_MODE, G_LCD_MODE, 5u) &&
            prologue_ok(H.base, APPFW_GETTER_LCD_MAN_STEP, G_LCD_MAN_STEP, 5u) &&
            prologue_ok(H.base, APPFW_GETTER_LCD_AUTO_LVL, G_LCD_AUTO_LVL, 4u) &&
            prologue_ok(H.base, APPFW_GETTER_LCD_FORCE_HI, G_LCD_FORCE_HI, 5u)) {
            lcd_mode   = *(const volatile u32 *)(H.base + APPFW_LCD_MODE_OFF);
            lcd_step   = *(const volatile u32 *)(H.base + APPFW_LCD_MAN_STEP_OFF);
            lcd_auto   = *(const volatile u32 *)(H.base + APPFW_LCD_AUTO_LVL_OFF);
            lcd_force  = *(const volatile u32 *)(H.base + APPFW_LCD_FORCE_HI_OFF);
            lcd_prm_ok = 1u;
        }
    }
    out->sony_temp_warn    = sony_warn;
    out->temp_dc           = hwctrl_fuse_temp_dc(cached_sysfs_dc, cmos_c, board_c);
    out->orig_shutter      = sh_silent;
    out->orig_shutter_anti = sh_anti;
    out->user_lcd_level    = lcd_prm_ok
                                 ? hwctrl_resolve_user_lcd_level(lcd_mode, lcd_step, lcd_auto, lcd_force)
                                 : HWCTRL_LCD_LEVEL_NORMAL;
}

/* Feature 1A Actuator: Front Self-Timer / AF-Assist Red Lamp
 *   1) Companion isolated slot=2 UIPC 0x90B80904 via libObj.so:0x000CA684 FIRST
 *   2) Direct PMIC OSAL sync 0x902801D4 via libObj.so:0x000C9A98 SECOND so direct PMIC
 *      always wins even while CP Movie-REC afled_inhibit (0x01AD402D) is asserted! */
__attribute__((noinline))
static int hw_send_tally_led(volatile struct hwctrl_data *d, u32 led_on) {
    if (!cetus_runtime_ready()) return 0;
    u64 lb = resolve_libobj_base(d);
    if (!lb) return 0;
    int pmic_ok = 0, uipc_ok = 0;

    if (prologue_ok(lb, LIBOBJ_UIPC_SEND, G_LIBOBJ_UIPC, 8u)) {
        u8 payload[4];
        hwctrl_pack_afled_uipc(payload, led_on);
        int rc = ((libobj_uipc_send_t)(lb + LIBOBJ_UIPC_SEND))(
            (void *)0, payload, 4u, HWCTRL_UIPC_AFLED_DST);
        d->ipc_tally_calls++;
        uipc_ok = (rc == 0) ? 1 : 0;
    }

    if (prologue_ok(lb, LIBOBJ_OSAL_SYNC, G_LIBOBJ_OSAL_SYNC, 8u)) {
        u8 pmic_msg[8];
        hwctrl_zero_bytes(pmic_msg, (u32)sizeof(pmic_msg));
        hwctrl_pack_afled_pmic(pmic_msg, led_on);
        int prc = ((libobj_osal_sync_t)(lb + LIBOBJ_OSAL_SYNC))(
            (void *)0, pmic_msg, 5u, HWCTRL_OSAL_AFLED_PMIC_DST);
        d->ipc_pmic_calls++;
        d->last_front_rc = (u32)prc;
        pmic_ok = (prc == 0) ? 1 : 0;
    }

    d->tally_hw_on = (led_on != 0u) ? 1u : 0u;
    return (pmic_ok || uipc_ok) ? 1 : 0;
}

/* Feature 1B Actuator: Rear Bottom-Left Access LED (indctr.ko physID=2, GPIO 18:0, 0 CP inhibit!)
 * Uses libObj.so:0x000C9A98 -> OSAL sync 0x004E013B (exact match to libObj:0x000C9D2C cmdSetIndctr). */
__attribute__((noinline))
static int hw_send_tally_rear_led(volatile struct hwctrl_data *d, u32 led_on) {
    if (!cetus_runtime_ready()) return 0;
    u64 lb = resolve_libobj_base(d);
    if (!lb || !prologue_ok(lb, LIBOBJ_OSAL_SYNC, G_LIBOBJ_OSAL_SYNC, 8u)) return 0;
    u32 msg[16];
    hwctrl_pack_indctr_rear(msg, led_on);
    int rc = ((libobj_osal_sync_t)(lb + LIBOBJ_OSAL_SYNC))(
        (void *)0, msg, 64u, HWCTRL_OSAL_INDCTR_DST);
    d->ipc_rear_calls++;
    d->last_rear_rc  = (rc != 0) ? (u32)rc : msg[1];
    d->tally_rear_on = (led_on != 0u) ? 1u : 0u;
    return (rc == 0 && msg[1] == 0u) ? 1 : 0;
}

/* Features 2, 3, 4 Actuator: Direct Volatile Cetus TX (appFw.so:0x035358B8, 0 NVRAM!) */
__attribute__((noinline))
static int hw_send_cetus_pid_u8(u16 pid, u8 val) {
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_CETUS_TX, G_CETUS_TX, 6u)) return 0;
    u8 pkt[HWCTRL_CETUS_PKT_LEN];
    hwctrl_pack_cetus_u8(pkt, pid, val);
    APPFW_FN(appfw_cetus_tx_t, APPFW_CETUS_TX)(
        HWCTRL_CETUS_CH_MAIN, pkt, (u64)HWCTRL_CETUS_PKT_LEN, 0u, (void *)0, 0UL);
    return 1;
}

static int hw_send_shutter_type(volatile struct hwctrl_data *d, u32 val_40b1, u32 val_40ce) {
    u8 v1 = (val_40b1 != 0u) ? (u8)HWCTRL_SHUTTER_ELEC : (u8)HWCTRL_SHUTTER_EFCS;
    u8 v2 = (val_40ce <= HWCTRL_40CE_ELEC) ? (u8)val_40ce : (u8)hwctrl_shutter_to_40ce(v1);
    /* Match Sony sequence_set_shutter_type::run (appFw:0x0346DA90): 0x40B1 then 0x40CE! */
    int ok1 = hw_send_cetus_pid_u8(HWCTRL_PID_SILENT_SHUTTER, v1);
    int ok2 = hw_send_cetus_pid_u8(HWCTRL_PID_SHUTTER_TYPE, v2);
    if (ok1 || ok2) {
        d->ipc_40ce_calls++;
        d->bokeh_hw_type = (u32)v1;
        d->bokeh_hw_40ce = (u32)v2;
    }
    return (ok1 && ok2) ? 1 : 0;
}

/* Feature 3 Actuator: Real Volatile VDF LCD Panel Brightness via appFw.so:0x034E552C
 * (OSAL BB dst 0x92840747, cmd 0x013D slope-off + cmd 0x011A LCD level 1..14, 0 NVRAM!) */
__attribute__((noinline))
static int hw_send_backlight_dim(volatile struct hwctrl_data *d, u32 level) {
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_BB_SEND_WAIT, G_BB_SEND_WAIT, 8u)) return 0;
    u32 clamped = level;
    if (clamped < HWCTRL_LCD_LEVEL_DIM) clamped = HWCTRL_LCD_LEVEL_DIM;
    if (clamped > HWCTRL_LCD_LEVEL_MAX) clamped = HWCTRL_LCD_LEVEL_MAX;

    u8 slope_pkt[HWCTRL_VDF_SLOPE_LEN];
    u8 bright_pkt[HWCTRL_VDF_BRIGHT_LEN];
    u32 rx[3];
    hwctrl_pack_vdf_slope_off(slope_pkt);
    hwctrl_pack_vdf_lcd_brightness(bright_pkt, clamped);

    appfw_bb_send_wait_t bb_tx = APPFW_FN(appfw_bb_send_wait_t, APPFW_BB_SEND_WAIT);
    rx[0] = 0u; rx[1] = 0u; rx[2] = 0u;
    bb_tx(HWCTRL_VDF_BB_DST, slope_pkt, (i32)HWCTRL_VDF_SLOPE_LEN, rx, (i32)HWCTRL_VDF_RX_LEN);
    rx[0] = 0u; rx[1] = 0u; rx[2] = 0u;
    bb_tx(HWCTRL_VDF_BB_DST, bright_pkt, (i32)HWCTRL_VDF_BRIGHT_LEN, rx, (i32)HWCTRL_VDF_RX_LEN);

    d->ipc_404d_calls++;
    d->last_lcd_rx    = rx[2];
    d->last_lcd_level = clamped;
    d->lcd_hw_dimmed  = (clamped <= HWCTRL_LCD_LEVEL_DIM) ? 1u : 0u;
    return 1;
}

static int hw_send_evf_120hz(volatile struct hwctrl_data *d, u32 val) {
    u8 v = (val != 0u) ? (u8)HWCTRL_EVF_FR_120HZ : (u8)HWCTRL_EVF_FR_60HZ;
    int ok1 = hw_send_cetus_pid_u8(HWCTRL_PID_STILL_HI_EE_FR, v);
    int ok2 = hw_send_cetus_pid_u8(HWCTRL_PID_EE_FR_BY_EVF, v);
    if (ok1 || ok2) {
        d->ipc_evf_calls++;
        d->evf_hw_locked = (v == HWCTRL_EVF_FR_120HZ) ? 1u : 0u;
    }
    return (ok1 && ok2) ? 1 : 0;
}

static void request_appfw_redraw(void) {
    if (H.base < 0x10000ULL) return;
    if (!prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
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

static void hwctrl_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        if (ux_post_toast(H.base, UX_SRC_HWCTRL, prio, accent, dur_ms,
                          UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg)) {
            request_appfw_redraw();
        }
    }
}

/* Dynamically sync menu rows 0..4 labels to reflect exact live toggle states */
static void target_sync_row_labels(volatile struct hwctrl_data *d) {
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    if (H.base < 0x10000ULL || __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 1u) return;

    u32 tm = __atomic_load_n(&d->tally_mode, __ATOMIC_ACQUIRE);
    u32 want[5];
    want[0] = (tm == HWCTRL_TALLY_BOTH_STEADY)  ? d->id_tally_both
            : (tm == HWCTRL_TALLY_BOTH_PULSE)   ? d->id_tally_pulse
            : (tm == HWCTRL_TALLY_REAR_STEADY)  ? d->id_tally_rear
            : (tm == HWCTRL_TALLY_FRONT_STEADY) ? d->id_tally_front
                                                : d->id_tally_off;
    want[1] = __atomic_load_n(&d->bokeh_en,     __ATOMIC_ACQUIRE) ? d->id_bokeh_on   : d->id_bokeh_off;
    want[2] = __atomic_load_n(&d->therm_dim_en, __ATOMIC_ACQUIRE) ? d->id_therm_on   : d->id_therm_off;
    want[3] = __atomic_load_n(&d->stealth_dim,  __ATOMIC_ACQUIRE) ? d->id_stealth_on : d->id_stealth_off;
    want[4] = __atomic_load_n(&d->evf_120_en,   __ATOMIC_ACQUIRE) ? d->id_evf_on     : d->id_evf_off;

    for (u32 r = 0u; r < 5u; r++) {
        if ((want[r] >> 24u) != 1u) return;
    }
    long fd = sc3(HWCTRL_NR_OPENAT, HWCTRL_AT_FDCWD, (long)s_pm, HWCTRL_O_RDWR);
    if (fd < 0) return;
    for (u32 r = 0u; r < 5u; r++) {
        volatile u32 v = want[r];
        u32 idx = 1u + r; /* HWCTRL_LABELS[1..5] = Rows 0..4 */
        (void)sc4(HWCTRL_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + HWCTRL_LABELS[idx].va_a));
        (void)sc4(HWCTRL_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + HWCTRL_LABELS[idx].va_b));
    }
    (void)sc1(HWCTRL_NR_CLOSE, fd);
}

void *hwctrl_worker_main(void *arg);

__attribute__((noinline))
static int spawn_hwctrl_worker(void) {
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
        hwctrl_zero_bytes(attr, (u32)sizeof(attr));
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
    static const char extras[HWCTRL_EXTRA_LABELS][24] = {
        "Tally: Front+Rear",
        "Tally: 1Hz Pulse",
        "Tally: Rear Only",
        "Tally: Front Only",
        "Bokeh: >=1/1000 eSh",
        "Thermal Dim: 48C",
        "Stealth: Dims on Exit",
        "Force 120Hz EVF: On",
    };

    volatile struct hwctrl_data *d = DATA();
    u64 lb = resolve_libobj_base(d);
    if (!lb || !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;

    for (u32 i = 0u; i < HWCTRL_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + HWCTRL_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + HWCTRL_LABELS[i].va_b);
        if ((cur_a != HWCTRL_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != HWCTRL_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[HWCTRL_NLABELS];
    for (u32 i = 0u; i < HWCTRL_NLABELS; i++) {
        int id = mk((void *)table, HWCTRL_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    u32 eids[HWCTRL_EXTRA_LABELS];
    for (u32 i = 0u; i < HWCTRL_EXTRA_LABELS; i++) {
        int id = mk((void *)table, extras[i], (void *)&d->rec[2u * (HWCTRL_NLABELS + i)]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        eids[i] = (u32)id;
    }

    d->id_tally_off   = ids[1];
    d->id_tally_both  = eids[0];
    d->id_tally_pulse = eids[1];
    d->id_tally_rear  = eids[2];
    d->id_tally_front = eids[3];
    d->id_bokeh_off   = ids[2];
    d->id_bokeh_on    = eids[4];
    d->id_therm_off   = ids[3];
    d->id_therm_on    = eids[5];
    d->id_stealth_off = ids[4];
    d->id_stealth_on  = eids[6];
    d->id_evf_off     = ids[5];
    d->id_evf_on      = eids[7];

    long fd = sc3(HWCTRL_NR_OPENAT, HWCTRL_AT_FDCWD, (long)s_pm, HWCTRL_O_RDWR);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < HWCTRL_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(HWCTRL_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + HWCTRL_LABELS[i].va_a)) != 4L ||
            sc4(HWCTRL_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + HWCTRL_LABELS[i].va_b)) != 4L) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(HWCTRL_NR_CLOSE, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

#else /* HOST_TEST stubs */
extern struct hwctrl_data g_hwctrl_host_data;
#define DATA() ((volatile struct hwctrl_data *)&g_hwctrl_host_data)

extern void hwctrl_host_sleep_ms(u32 ms);
extern void hwctrl_host_read_sensors(hwctrl_sensors_t *out);
extern int  hwctrl_host_send_tally(volatile struct hwctrl_data *d, u32 led_on);
extern int  hwctrl_host_send_tally_rear(volatile struct hwctrl_data *d, u32 led_on);
extern int  hwctrl_host_send_shutter(volatile struct hwctrl_data *d, u32 val_40b1, u32 val_40ce);
extern int  hwctrl_host_send_backlight(volatile struct hwctrl_data *d, u32 level);
extern int  hwctrl_host_send_evf(volatile struct hwctrl_data *d, u32 val);
extern void hwctrl_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern void hwctrl_host_sync_labels(volatile struct hwctrl_data *d);
extern int  hwctrl_host_spawn_worker(void);
extern u32  hwctrl_host_label_make(void);

static void sleep_ms(u32 ms) { hwctrl_host_sleep_ms(ms); }
static i32  poll_sysfs_peak_dc(void) { return HWCTRL_TEMP_INVALID_DC; }
static void read_hw_sensors(hwctrl_sensors_t *out, i32 cached_dc) { (void)cached_dc; hwctrl_host_read_sensors(out); }
static int  hw_send_tally_led(volatile struct hwctrl_data *d, u32 on) { return hwctrl_host_send_tally(d, on); }
static int  hw_send_tally_rear_led(volatile struct hwctrl_data *d, u32 on) { return hwctrl_host_send_tally_rear(d, on); }
static int  hw_send_shutter_type(volatile struct hwctrl_data *d, u32 v1, u32 v2) { return hwctrl_host_send_shutter(d, v1, v2); }
static int  hw_send_backlight_dim(volatile struct hwctrl_data *d, u32 lvl) { return hwctrl_host_send_backlight(d, lvl); }
static int  hw_send_evf_120hz(volatile struct hwctrl_data *d, u32 v) { return hwctrl_host_send_evf(d, v); }
static void hwctrl_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(0ULL, UX_SRC_HWCTRL, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    hwctrl_host_emit_toast(msg, prio, accent, dur_ms);
}
static void target_sync_row_labels(volatile struct hwctrl_data *d) { hwctrl_host_sync_labels(d); }
static int  spawn_hwctrl_worker(void) { return hwctrl_host_spawn_worker(); }
static u32  label_make(void) { return hwctrl_host_label_make(); }
#endif

/* =========================================================================
 * Core Dispatch, Worker Tick & Guaranteed L38 Teardown Restore
 * ========================================================================= */

static void read_cfg_snapshot(volatile struct hwctrl_data *d, hwctrl_cfg_t *cfg) {
    cfg->tally_mode   = __atomic_load_n(&d->tally_mode,   __ATOMIC_ACQUIRE);
    cfg->bokeh_en     = __atomic_load_n(&d->bokeh_en,     __ATOMIC_ACQUIRE);
    cfg->therm_dim_en = __atomic_load_n(&d->therm_dim_en, __ATOMIC_ACQUIRE);
    cfg->stealth_dim  = __atomic_load_n(&d->stealth_dim,  __ATOMIC_ACQUIRE);
    cfg->evf_120_en   = __atomic_load_n(&d->evf_120_en,   __ATOMIC_ACQUIRE);
}

static void dispatch_hw_actions(volatile struct hwctrl_data *d, const hwctrl_actions_t *act) {
    if (act->send_tally) {
        (void)hw_send_tally_led(d, act->tally_val);
    }
    if (act->send_tally_rear) {
        (void)hw_send_tally_rear_led(d, act->tally_rear_val);
    }
    if (act->send_shutter) {
        (void)hw_send_shutter_type(d, act->shutter_val, act->shutter_40ce_val);
    }
    if (act->send_backlight) {
        (void)hw_send_backlight_dim(d, act->backlight_val);
    }
    if (act->send_evf) {
        (void)hw_send_evf_120hz(d, act->evf_val);
    }
    if (act->evt_therm == HWCTRL_EVT_THERM_ENGAGED) {
        hwctrl_emit_toast("THERMAL LCD DIM \xC2\xB7 48C", UX_PRIO_WARN, UX_ACCENT_GOLD, HWCTRL_TOAST_WARN_MS);
    } else if (act->evt_therm == HWCTRL_EVT_THERM_CLEARED) {
        hwctrl_emit_toast("THERMAL LCD CLEAR \xC2\xB7 45C", UX_PRIO_INFO, UX_ACCENT_TEAL, HWCTRL_TOAST_STD_MS);
    } else if (act->evt_stealth == HWCTRL_EVT_STEALTH_ENGAGED) {
        hwctrl_emit_toast("STEALTH LCD \xC2\xB7 DIMMED", UX_PRIO_ACTION, UX_ACCENT_CYAN, HWCTRL_TOAST_STD_MS);
    }
    if (act->evt_bokeh == HWCTRL_EVT_BOKEH_TO_ELEC) {
        hwctrl_emit_toast("BOKEH \xC2\xB7 E-SHUTTER (>=1/1000)", UX_PRIO_ACTION, UX_ACCENT_CYAN, HWCTRL_TOAST_BOKEH_MS);
    } else if (act->evt_bokeh == HWCTRL_EVT_BOKEH_TO_EFCS) {
        hwctrl_emit_toast("BOKEH \xC2\xB7 EFCS (<=1/800)", UX_PRIO_ACTION, UX_ACCENT_TEAL, HWCTRL_TOAST_BOKEH_MS);
    } else if (act->evt_bokeh == HWCTRL_EVT_BOKEH_NOT_STILLS) {
        hwctrl_emit_toast("BOKEH \xC2\xB7 SWITCH TO STILLS", UX_PRIO_WARN, UX_ACCENT_GOLD, HWCTRL_TOAST_WARN_MS);
    }
}

/* Single deterministic worker tick (shared identically between target worker & HOST_TEST!) */
static int hwctrl_worker_tick(volatile struct hwctrl_data *d, i32 cached_sysfs_dc) {
    u32 shut = __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE);
    hwctrl_cfg_t cfg;
    read_cfg_snapshot(d, &cfg);

    /* Safe 1-shot 300 ms Dual Tally (Front + Rear Access) diagnostic blink (skipped on shutdown, Playback, or active REC) */
    if (!shut && __atomic_exchange_n(&d->tally_test_req, 0u, __ATOMIC_ACQ_REL) != 0u) {
        hwctrl_sensors_t st;
        read_hw_sensors(&st, cached_sysfs_dc);
        if (!hwctrl_is_rec_active(st.rec_stat) && hwctrl_is_shoot_mode(st.sysmode)) {
            int f_ok = hw_send_tally_led(d, 1u);
            int r_ok = hw_send_tally_rear_led(d, 1u);
            d->fsm.tally_touched |= 3u;
            for (u32 k = 0u; k < 6u; k++) {
                if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;
                sleep_ms(HWCTRL_TALLY_TEST_MS / 6u);
            }
            (void)hw_send_tally_led(d, 0u);
            (void)hw_send_tally_rear_led(d, 0u);
            d->fsm.tally_hw_on      = 0u;
            d->fsm.tally_rear_on    = 0u;
            d->fsm.tally_last_tx_ms = st.now_ms;
            d->tally_test_runs++;
            if (f_ok && r_ok) {
                hwctrl_emit_toast("TALLY TEST \xC2\xB7 FRONT+REAR OK", UX_PRIO_ACTION, UX_ACCENT_TEAL, HWCTRL_TOAST_STD_MS);
            } else if (r_ok) {
                hwctrl_emit_toast("TALLY TEST \xC2\xB7 REAR LED OK", UX_PRIO_ACTION, UX_ACCENT_GOLD, HWCTRL_TOAST_STD_MS);
            } else if (f_ok) {
                hwctrl_emit_toast("TALLY TEST \xC2\xB7 FRONT LED OK", UX_PRIO_ACTION, UX_ACCENT_GOLD, HWCTRL_TOAST_STD_MS);
            }
        }
    }

    hwctrl_sensors_t s;
    read_hw_sensors(&s, cached_sysfs_dc);
    d->last_sysmode      = s.sysmode;
    d->last_rec_stat     = s.rec_stat;
    d->last_tv_num       = s.tv_num;
    d->last_tv_den       = s.tv_den;
    d->last_flash        = s.flash_active;
    d->last_temp_dc      = s.temp_dc;
    d->last_evf_fr       = s.cur_evf_fr;
    d->last_menu_open    = s.is_menu_open;
    d->last_user_lcd_lvl = s.user_lcd_level;

    hwctrl_fsm_t local_fsm;
    {
        const volatile u8 *sp = (const volatile u8 *)&d->fsm;
        u8 *dp = (u8 *)&local_fsm;
        for (u32 i = 0u; i < (u32)sizeof(local_fsm); i++) dp[i] = sp[i];
    }

    hwctrl_actions_t act;
    hwctrl_fsm_step(&local_fsm, &cfg, &s, shut, &act);

    {
        const u8 *sp = (const u8 *)&local_fsm;
        volatile u8 *dp = (volatile u8 *)&d->fsm;
        for (u32 i = 0u; i < (u32)sizeof(local_fsm); i++) dp[i] = sp[i];
    }

    dispatch_hw_actions(d, &act);
    d->ticks++;

    if (shut != 0u) {
        __atomic_store_n(&d->teardown_done, 1u, __ATOMIC_RELEASE);
        return 0;
    }
    return hwctrl_any_active(&cfg, &local_fsm) ? 1 : 0;
}

/* Synchronous Level 38 teardown restore fallback (callable by L38 loader when worker is stopped!) */
__attribute__((used, noinline))
void hwctrl_teardown_sync(void) {
    volatile struct hwctrl_data *d = DATA();
    __atomic_store_n(&d->tally_mode,   0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->bokeh_en,     0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->therm_dim_en, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->stealth_dim,  0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->evf_120_en,   0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown,     1u, __ATOMIC_RELEASE);
    (void)hwctrl_worker_tick(d, HWCTRL_TEMP_INVALID_DC);
    /* Extra belt-and-suspenders: if either LED was ever active, guarantee BOTH OFF */
    if (d->tally_hw_on != 0u) {
        (void)hw_send_tally_led(d, 0u);
    }
    if (d->tally_rear_on != 0u) {
        (void)hw_send_tally_rear_led(d, 0u);
    }
    __atomic_store_n(&d->teardown_done, 1u, __ATOMIC_RELEASE);
}

/* Detached 20 Hz hardware controller worker (0% CPU when all 4 controls are OFF!) */
__attribute__((used))
void *hwctrl_worker_main(void *arg) {
    (void)arg;
    volatile struct hwctrl_data *d = DATA();
    __atomic_store_n(&d->worker_state, HWCTRL_WORKER_RUNNING, __ATOMIC_RELEASE);

    i32 cached_sysfs_dc = HWCTRL_TEMP_INVALID_DC;
    u32 sysfs_div = 0u;
    u32 resume_settle = 0u;
#ifndef HOST_TEST
    long prev_susp = -1L;
#endif

    for (;;) {
#ifndef HOST_TEST
        {
            /* Suspend-to-RAM wake-settle guard: pause Cetus/UIPC commands for 1.5 s after
               Linux suspend resume so CP boot + cp_wake_heal finish cleanly first. */
            struct { long sec; long nsec; } tb, tm;
            if (sc2(HWCTRL_NR_CLOCK_GETTIME, 7L /* CLOCK_BOOTTIME */, (long)&tb) == 0L &&
                sc2(HWCTRL_NR_CLOCK_GETTIME, 1L /* CLOCK_MONOTONIC */, (long)&tm) == 0L) {
                long susp = ((tb.sec - tm.sec) << 10) + ((tb.nsec - tm.nsec) >> 20);
                if (prev_susp >= 0L && susp > prev_susp + 512L) {
                    resume_settle = 30u; /* 30 x 50 ms = 1.5 s */
                }
                prev_susp = susp;
            }
        }
#endif
        if (resume_settle > 0u && __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
            resume_settle--;
            sleep_ms(50u);
            continue;
        }
        if (sysfs_div == 0u) {
            cached_sysfs_dc = poll_sysfs_peak_dc();
            sysfs_div = 20u; /* Poll sysfs once per second (20 x 50 ms) */
        } else {
            sysfs_div--;
        }

        int keep_going = hwctrl_worker_tick(d, cached_sysfs_dc);
        if (!keep_going) {
            /* Dekker exit check: publish STOPPED then re-check config/test_req so a concurrent
             * Menu commit (e.g. enabling Tally LED right after Tally Pulse Test) is never lost! */
            __atomic_store_n(&d->worker_state, HWCTRL_WORKER_STOPPED, __ATOMIC_SEQ_CST);
            if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) == 0u) {
                hwctrl_cfg_t chk_cfg;
                read_cfg_snapshot(d, &chk_cfg);
                u32 chk_test = __atomic_load_n(&d->tally_test_req, __ATOMIC_SEQ_CST);
                if (chk_test != 0u || hwctrl_any_active(&chk_cfg, (const hwctrl_fsm_t *)0)) {
                    u32 exp = HWCTRL_WORKER_STOPPED;
                    if (__atomic_compare_exchange_n(&d->worker_state, &exp, HWCTRL_WORKER_RUNNING, 0,
                                                    __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE)) {
                        continue;
                    }
                }
            }
            d->worker_exits++;
            return (void *)0;
        }
        sleep_ms(50u);
    }

    __atomic_store_n(&d->worker_state, HWCTRL_WORKER_STOPPED, __ATOMIC_SEQ_CST);
    d->worker_exits++;
    return (void *)0;
}

static void ensure_labels(void) {
    volatile struct hwctrl_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static int ensure_worker_started(volatile struct hwctrl_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
    u32 wst = __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE);
    if (wst == HWCTRL_WORKER_RUNNING || wst == HWCTRL_WORKER_STARTING) return 1;
    u32 exp = HWCTRL_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, HWCTRL_WORKER_STARTING, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (spawn_hwctrl_worker()) {
            d->worker_spawns++;
            return 1;
        }
        __atomic_store_n(&d->worker_state, HWCTRL_WORKER_STOPPED, __ATOMIC_RELEASE);
    }
    return (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != HWCTRL_WORKER_STOPPED) ? 1 : 0;
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (`hwctrl_avail` pinned @ +0x40 for leaf+0xA8!)
 *   - hwctrl_get() is 100% lock-free (0 svc, 0 bl, 0 blr — audited by Capstone!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 hwctrl_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED / AVAILABLE in Stills, Movie, and Playback */
}

__attribute__((used, noinline))
u32 hwctrl_cond(void) {
    ensure_labels();
    return 1u; /* 1 = VISIBLE */
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr — verified by Capstone!).
 * Wave 45: Under exclusive SID 0x060B, returns HWCTRL_NROWS (8u -> 0x01B5A3A0 returns 0x250E
 * unlatched!) on live camera UI whenever unstaged so clicking Row 0 (Tally LED -> Front Tally)
 * or Row 1 (Bokeh Shutter >= 1/1000 s) on boot or repeatedly NEVER skips hwctrl_commit()! */
__attribute__((used, noinline))
u32 hwctrl_get(void) {
    volatile struct hwctrl_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= HWCTRL_NROWS) return st - 1u;
#ifndef HOST_TEST
    if (H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) >= 0x10000ULL) {
        return HWCTRL_NROWS;
    }
#endif
    u32 last = d->last;
    return (last < HWCTRL_NROWS) ? last : 0u;
}

__attribute__((used, noinline))
void hwctrl_set(u32 raw_val) {
    volatile struct hwctrl_data *d = DATA();
    ensure_labels();
    if (raw_val < HWCTRL_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
u32 hwctrl_commit(u32 alias) {
    volatile struct hwctrl_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < HWCTRL_NROWS; i++) {
        if (HWCTRL_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= HWCTRL_NROWS && st >= 1u && st <= HWCTRL_NROWS) {
        idx = st - 1u;
    }
    if (idx >= HWCTRL_NROWS) return 0u;

    d->last = idx;
    u32 need_worker = 0u;

    switch (idx) {
        case HWCTRL_ROW_TALLY: {
            u32 cur = __atomic_load_n(&d->tally_mode, __ATOMIC_ACQUIRE);
            u32 nxt = (cur + 1u) % HWCTRL_TALLY_MODE_COUNT;
            __atomic_store_n(&d->tally_mode, nxt, __ATOMIC_RELEASE);
            target_sync_row_labels(d);
            if (nxt == HWCTRL_TALLY_BOTH_STEADY) {
                hwctrl_emit_toast("TALLY LED \xC2\xB7 FRONT+REAR STEADY", UX_PRIO_ACTION, UX_ACCENT_TEAL, HWCTRL_TOAST_STD_MS);
                need_worker = 1u;
            } else if (nxt == HWCTRL_TALLY_BOTH_PULSE) {
                hwctrl_emit_toast("TALLY LED \xC2\xB7 FRONT+REAR 1HZ", UX_PRIO_ACTION, UX_ACCENT_GOLD, HWCTRL_TOAST_STD_MS);
                need_worker = 1u;
            } else if (nxt == HWCTRL_TALLY_REAR_STEADY) {
                hwctrl_emit_toast("TALLY LED \xC2\xB7 REAR ACCESS ONLY", UX_PRIO_ACTION, UX_ACCENT_CYAN, HWCTRL_TOAST_STD_MS);
                need_worker = 1u;
            } else if (nxt == HWCTRL_TALLY_FRONT_STEADY) {
                hwctrl_emit_toast("TALLY LED \xC2\xB7 FRONT LAMP ONLY", UX_PRIO_ACTION, UX_ACCENT_CYAN, HWCTRL_TOAST_STD_MS);
                need_worker = 1u;
            } else {
                hwctrl_emit_toast("TALLY LED \xC2\xB7 OFF", UX_PRIO_ACTION, UX_ACCENT_SLATE, HWCTRL_TOAST_STD_MS);
            }
            break;
        }
        case HWCTRL_ROW_BOKEH: {
            u32 nxt = __atomic_load_n(&d->bokeh_en, __ATOMIC_ACQUIRE) ? 0u : 1u;
            __atomic_store_n(&d->bokeh_en, nxt, __ATOMIC_RELEASE);
            target_sync_row_labels(d);
            hwctrl_emit_toast(nxt ? "BOKEH HYBRID \xC2\xB7 EXIT MENU (STILLS)" : "BOKEH HYBRID \xC2\xB7 OFF",
                              UX_PRIO_ACTION, nxt ? UX_ACCENT_CYAN : UX_ACCENT_SLATE, HWCTRL_TOAST_STD_MS);
            need_worker = nxt;
            break;
        }
        case HWCTRL_ROW_THERMAL: {
            u32 nxt = __atomic_load_n(&d->therm_dim_en, __ATOMIC_ACQUIRE) ? 0u : 1u;
            __atomic_store_n(&d->therm_dim_en, nxt, __ATOMIC_RELEASE);
            target_sync_row_labels(d);
            hwctrl_emit_toast(nxt ? "THERMAL LCD DIM \xC2\xB7 AUTO 48C" : "THERMAL LCD DIM \xC2\xB7 OFF",
                              UX_PRIO_ACTION, nxt ? UX_ACCENT_GOLD : UX_ACCENT_SLATE, HWCTRL_TOAST_STD_MS);
            need_worker = nxt;
            break;
        }
        case HWCTRL_ROW_STEALTH: {
            u32 nxt = __atomic_load_n(&d->stealth_dim, __ATOMIC_ACQUIRE) ? 0u : 1u;
            __atomic_store_n(&d->stealth_dim, nxt, __ATOMIC_RELEASE);
            target_sync_row_labels(d);
            hwctrl_emit_toast(nxt ? "STEALTH LCD ARMED \xC2\xB7 DIMS ON EXIT" : "STEALTH LCD \xC2\xB7 NORMAL",
                              UX_PRIO_ACTION, nxt ? UX_ACCENT_CYAN : UX_ACCENT_SLATE, HWCTRL_TOAST_STD_MS);
            need_worker = nxt;
            break;
        }
        case HWCTRL_ROW_EVF120: {
            u32 nxt = __atomic_load_n(&d->evf_120_en, __ATOMIC_ACQUIRE) ? 0u : 1u;
            __atomic_store_n(&d->evf_120_en, nxt, __ATOMIC_RELEASE);
            target_sync_row_labels(d);
            hwctrl_emit_toast(nxt ? "FORCE 120HZ EVF \xC2\xB7 LOCKED" : "FORCE 120HZ EVF \xC2\xB7 RESTORED",
                              UX_PRIO_ACTION, nxt ? UX_ACCENT_TEAL : UX_ACCENT_SLATE, HWCTRL_TOAST_STD_MS);
            need_worker = nxt;
            break;
        }
        case HWCTRL_ROW_PRESET_ALL: {
            __atomic_store_n(&d->tally_mode,   HWCTRL_TALLY_BOTH_STEADY, __ATOMIC_RELEASE);
            __atomic_store_n(&d->bokeh_en,     1u, __ATOMIC_RELEASE);
            __atomic_store_n(&d->therm_dim_en, 1u, __ATOMIC_RELEASE);
            __atomic_store_n(&d->evf_120_en,   1u, __ATOMIC_RELEASE);
            target_sync_row_labels(d);
            hwctrl_emit_toast("CINEMA HW CTRL \xC2\xB7 ALL ARMED", UX_PRIO_ACTION, UX_ACCENT_TEAL, HWCTRL_TOAST_STD_MS);
            need_worker = 1u;
            break;
        }
        case HWCTRL_ROW_TALLY_TEST: {
            __atomic_store_n(&d->tally_test_req, 1u, __ATOMIC_RELEASE);
            hwctrl_emit_toast("TALLY LED \xC2\xB7 FRONT+REAR PULSE", UX_PRIO_ACTION, UX_ACCENT_GOLD, HWCTRL_TOAST_STD_MS);
            need_worker = 1u;
            break;
        }
        case HWCTRL_ROW_ALL_OFF: {
            __atomic_store_n(&d->tally_mode,     0u, __ATOMIC_RELEASE);
            __atomic_store_n(&d->bokeh_en,       0u, __ATOMIC_RELEASE);
            __atomic_store_n(&d->therm_dim_en,   0u, __ATOMIC_RELEASE);
            __atomic_store_n(&d->stealth_dim,    0u, __ATOMIC_RELEASE);
            __atomic_store_n(&d->evf_120_en,     0u, __ATOMIC_RELEASE);
            __atomic_store_n(&d->tally_test_req, 0u, __ATOMIC_RELEASE);
            target_sync_row_labels(d);
            hwctrl_emit_toast("CINEMA HW CTRL \xC2\xB7 ALL OFF", UX_PRIO_ACTION, UX_ACCENT_SLATE, HWCTRL_TOAST_STD_MS);
            break;
        }
        default:
            return 0u;
    }

    if (need_worker) {
        if (!ensure_worker_started(d)) {
            /* Single-threaded fallback (e.g. headless harness): run 1 tick synchronously */
            (void)hwctrl_worker_tick(d, HWCTRL_TEMP_INVALID_DC);
        }
    } else if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == HWCTRL_WORKER_STOPPED) {
        /* If worker wasn't running, run 1 tick synchronously to restore any modified HW state */
        (void)hwctrl_worker_tick(d, HWCTRL_TEMP_INVALID_DC);
    }

    return 1u;
}
