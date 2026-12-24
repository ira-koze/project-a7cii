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
 *                  appFw:0x035358B8 Cetus TX PIDs 0x40CE / 0x404D / 0x40D4 / 0x40B8),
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
typedef void  (*appfw_cetus_tx_t)(u32 ch, const void *tx_pkt, u64 tx_len,
                                  u32 rx_pid, void *rx_buf, u64 rx_len);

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

/* 6 extra pre-allocated dynamic state labels (all (id >> 24) == 1u!) */
#define HWCTRL_EXTRA_LABELS      6u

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
    u32 ipc_40ce_calls;     /* +0x44 (dw[17]): PID_SET_SHUTTER_TYPE sends */
    u32 ipc_404d_calls;     /* +0x48 (dw[18]): PID_SET_AUTO_BACKLIGHT_MODE sends */
    u32 ipc_evf_calls;      /* +0x4c (dw[19]): PID 0x40D4 + 0x40B8 pair sends */

    /* 0x50+: Extended live state, telemetry & dynamic label cache */
    u32 bokeh_hw_type;      /* 0=EFCS, 1=Elec */
    u32 lcd_hw_dimmed;      /* 0=Normal, 1=Dimmed */
    u32 evf_hw_locked;      /* 0=Restored, 1=120Hz Locked */
    u32 tally_test_req;     /* 1 = pending 150 ms diagnostic pulse */
    u32 tally_test_runs;
    u32 last_sysmode;
    u32 last_rec_stat;
    u32 last_tv_num;
    u32 last_tv_den;
    u32 last_flash;
    i32 last_temp_dc;
    u32 last_evf_fr;
    u32 ticks;
    u32 worker_spawns;
    u32 worker_exits;
    u32 synth_ms_lo;

    /* Pre-allocated runtime text IDs for dynamic menu rows 0..4 */
    u32 id_tally_off;
    u32 id_tally_steady;
    u32 id_tally_pulse;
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
    if (!prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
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
    out->is_menu_open = (cetus_runtime_ready() && !hwctrl_is_liveview_sid(sid)) ? 1u : 0u;

    i32 cmos_c = 0, board_c = 0;
    u32 sony_warn = 0u;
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
            if (tc > 0 && tc <= 120) cmos_c = tc;
            sony_warn = *(const volatile u32 *)(H.base + APPFW_TEMP_STATE_BOX_OFF) |
                        *(const volatile u32 *)(H.base + APPFW_TEMP_WARN_MAIN_OFF);
        }
        if (prologue_ok(H.base, APPFW_GETTER_BOARD_TEMP, G_BOARD_TEMP, 5u)) {
            i32 bc = *(const volatile i32 *)(H.base + APPFW_BOARD_TEMP_OFF);
            if (bc > 0 && bc <= 120) board_c = bc;
        }
        if (prologue_ok(H.base, APPFW_GETTER_FINDER_FR, G_FINDER_FR, 5u)) {
            u32 fr = *(const volatile u32 *)(H.base + APPFW_FINDER_FR_OFF);
            out->cur_evf_fr = (fr <= 1u) ? fr : 0u;
        }
    }
    out->sony_temp_warn = sony_warn;
    out->temp_dc        = hwctrl_fuse_temp_dc(cached_sysfs_dc, cmos_c, board_c);
    out->orig_shutter   = HWCTRL_SHUTTER_EFCS;
}

/* Feature 1 Actuator: Direct Isolated slot=2 UIPC 0x90B80904 via libObj.so:0x000CA684 */
__attribute__((noinline))
static int hw_send_tally_led(volatile struct hwctrl_data *d, u32 led_on) {
    if (!cetus_runtime_ready()) return 0;
    u64 lb = resolve_libobj_base(d);
    if (!lb || !prologue_ok(lb, LIBOBJ_UIPC_SEND, G_LIBOBJ_UIPC, 8u)) return 0;
    u8 payload[4];
    hwctrl_pack_afled_uipc(payload, led_on);
    int rc = ((libobj_uipc_send_t)(lb + LIBOBJ_UIPC_SEND))(
        (void *)0, payload, 4u, HWCTRL_UIPC_AFLED_DST);
    d->ipc_tally_calls++;
    d->tally_hw_on = (led_on != 0u) ? 1u : 0u;
    return (rc == 0) ? 1 : 0;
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

static int hw_send_shutter_type(volatile struct hwctrl_data *d, u32 val) {
    u8 v = (val != 0u) ? (u8)HWCTRL_SHUTTER_ELEC : (u8)HWCTRL_SHUTTER_EFCS;
    int ok = hw_send_cetus_pid_u8(HWCTRL_PID_SHUTTER_TYPE, v);
    if (ok) {
        d->ipc_40ce_calls++;
        d->bokeh_hw_type = (u32)v;
    }
    return ok;
}

static int hw_send_backlight_dim(volatile struct hwctrl_data *d, u32 val) {
    u8 v = (val != 0u) ? (u8)HWCTRL_BACKLIGHT_NORMAL : (u8)HWCTRL_BACKLIGHT_DIM;
    int ok = hw_send_cetus_pid_u8(HWCTRL_PID_AUTO_BACKLIGHT, v);
    if (ok) {
        d->ipc_404d_calls++;
        d->lcd_hw_dimmed = (v == HWCTRL_BACKLIGHT_DIM) ? 1u : 0u;
    }
    return ok;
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

static void hwctrl_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_HWCTRL, prio, accent, dur_ms,
                            UX_TF_REPLACE_SRC, msg);
    }
}

/* Dynamically sync menu rows 0..4 labels to reflect exact live toggle states */
static void target_sync_row_labels(volatile struct hwctrl_data *d) {
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    if (H.base < 0x10000ULL || __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 1u) return;

    u32 tm = __atomic_load_n(&d->tally_mode, __ATOMIC_ACQUIRE);
    u32 want[5];
    want[0] = (tm == HWCTRL_TALLY_STEADY) ? d->id_tally_steady
            : (tm == HWCTRL_TALLY_PULSE)  ? d->id_tally_pulse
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
    static const char s_pm[]           __attribute__((aligned(8))) = "/proc/self/mem";
    static const char s_tally_steady[] = "Front Tally: Steady";
    static const char s_tally_pulse[]  = "Front Tally: Pulse";
    static const char s_bokeh_on[]     = "Bokeh: Auto >1/1000";
    static const char s_therm_on[]     = "Thermal Dim: 48C";
    static const char s_stealth_on[]   = "Stealth LCD: Dim";
    static const char s_evf_on[]       = "Force 120Hz EVF: On";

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

    const char *extras[HWCTRL_EXTRA_LABELS] = {
        s_tally_steady, s_tally_pulse, s_bokeh_on, s_therm_on, s_stealth_on, s_evf_on
    };
    u32 eids[HWCTRL_EXTRA_LABELS];
    for (u32 i = 0u; i < HWCTRL_EXTRA_LABELS; i++) {
        int id = mk((void *)table, extras[i], (void *)&d->rec[2u * (HWCTRL_NLABELS + i)]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        eids[i] = (u32)id;
    }

    d->id_tally_off    = ids[1];
    d->id_tally_steady = eids[0];
    d->id_tally_pulse  = eids[1];
    d->id_bokeh_off    = ids[2];
    d->id_bokeh_on     = eids[2];
    d->id_therm_off    = ids[3];
    d->id_therm_on     = eids[3];
    d->id_stealth_off  = ids[4];
    d->id_stealth_on   = eids[4];
    d->id_evf_off      = ids[5];
    d->id_evf_on       = eids[5];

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
extern int  hwctrl_host_send_shutter(volatile struct hwctrl_data *d, u32 val);
extern int  hwctrl_host_send_backlight(volatile struct hwctrl_data *d, u32 val);
extern int  hwctrl_host_send_evf(volatile struct hwctrl_data *d, u32 val);
extern void hwctrl_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern void hwctrl_host_sync_labels(volatile struct hwctrl_data *d);
extern int  hwctrl_host_spawn_worker(void);
extern u32  hwctrl_host_label_make(void);

static void sleep_ms(u32 ms) { hwctrl_host_sleep_ms(ms); }
static i32  poll_sysfs_peak_dc(void) { return HWCTRL_TEMP_INVALID_DC; }
static void read_hw_sensors(hwctrl_sensors_t *out, i32 cached_dc) { (void)cached_dc; hwctrl_host_read_sensors(out); }
static int  hw_send_tally_led(volatile struct hwctrl_data *d, u32 on) { return hwctrl_host_send_tally(d, on); }
static int  hw_send_shutter_type(volatile struct hwctrl_data *d, u32 v) { return hwctrl_host_send_shutter(d, v); }
static int  hw_send_backlight_dim(volatile struct hwctrl_data *d, u32 v) { return hwctrl_host_send_backlight(d, v); }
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
    if (act->send_shutter) {
        (void)hw_send_shutter_type(d, act->shutter_val);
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
    }
}

/* Single deterministic worker tick (shared identically between target worker & HOST_TEST!) */
static int hwctrl_worker_tick(volatile struct hwctrl_data *d, i32 cached_sysfs_dc) {
    u32 shut = __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE);
    hwctrl_cfg_t cfg;
    read_cfg_snapshot(d, &cfg);

    /* Safe 1-shot 150 ms Front Tally diagnostic blink (skipped on shutdown or active REC) */
    if (!shut && __atomic_exchange_n(&d->tally_test_req, 0u, __ATOMIC_ACQ_REL) != 0u) {
        hwctrl_sensors_t st;
        read_hw_sensors(&st, cached_sysfs_dc);
        if (!hwctrl_is_rec_active(st.rec_stat) && st.sysmode != HWCTRL_SYSMODE_PLAYBACK) {
            (void)hw_send_tally_led(d, 1u);
            d->fsm.tally_touched = 1u;
            for (u32 k = 0u; k < 3u; k++) {
                if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;
                sleep_ms(HWCTRL_TALLY_TEST_MS / 3u);
            }
            (void)hw_send_tally_led(d, 0u);
            d->fsm.tally_hw_on = 0u;
            d->tally_test_runs++;
        }
    }

    hwctrl_sensors_t s;
    read_hw_sensors(&s, cached_sysfs_dc);
    d->last_sysmode  = s.sysmode;
    d->last_rec_stat = s.rec_stat;
    d->last_tv_num   = s.tv_num;
    d->last_tv_den   = s.tv_den;
    d->last_flash    = s.flash_active;
    d->last_temp_dc  = s.temp_dc;
    d->last_evf_fr   = s.cur_evf_fr;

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
    /* Extra belt-and-suspenders: if tally was ever active, guarantee slot=2 OFF */
    if (d->tally_hw_on != 0u) {
        (void)hw_send_tally_led(d, 0u);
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

    for (;;) {
        if (sysfs_div == 0u) {
            cached_sysfs_dc = poll_sysfs_peak_dc();
            sysfs_div = 20u; /* Poll sysfs once per second (20 x 50 ms) */
        } else {
            sysfs_div--;
        }

        int keep_going = hwctrl_worker_tick(d, cached_sysfs_dc);
        if (!keep_going) break;
        sleep_ms(50u);
    }

    __atomic_store_n(&d->worker_state, HWCTRL_WORKER_STOPPED, __ATOMIC_RELEASE);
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
__attribute__((section(".text.1avail"), used, noinline))
u32 hwctrl_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED / AVAILABLE in Stills, Movie, and Playback */
}

__attribute__((used, noinline))
u32 hwctrl_cond(void) {
    ensure_labels();
    return 1u; /* 1 = VISIBLE */
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr — verified by Capstone!) */
__attribute__((used, noinline))
u32 hwctrl_get(void) {
    volatile struct hwctrl_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= HWCTRL_NROWS) return st - 1u;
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
            if (nxt == HWCTRL_TALLY_STEADY) {
                hwctrl_emit_toast("FRONT TALLY LED \xC2\xB7 STEADY", UX_PRIO_ACTION, UX_ACCENT_TEAL, HWCTRL_TOAST_STD_MS);
                need_worker = 1u;
            } else if (nxt == HWCTRL_TALLY_PULSE) {
                hwctrl_emit_toast("FRONT TALLY LED \xC2\xB7 1HZ PULSE", UX_PRIO_ACTION, UX_ACCENT_GOLD, HWCTRL_TOAST_STD_MS);
                need_worker = 1u;
            } else {
                hwctrl_emit_toast("FRONT TALLY LED \xC2\xB7 OFF", UX_PRIO_ACTION, UX_ACCENT_SLATE, HWCTRL_TOAST_STD_MS);
            }
            break;
        }
        case HWCTRL_ROW_BOKEH: {
            u32 nxt = __atomic_load_n(&d->bokeh_en, __ATOMIC_ACQUIRE) ? 0u : 1u;
            __atomic_store_n(&d->bokeh_en, nxt, __ATOMIC_RELEASE);
            target_sync_row_labels(d);
            hwctrl_emit_toast(nxt ? "BOKEH HYBRID \xC2\xB7 AUTO >1/1000" : "BOKEH HYBRID \xC2\xB7 OFF",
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
            hwctrl_emit_toast(nxt ? "STEALTH LCD \xC2\xB7 DIM ACTIVE" : "STEALTH LCD \xC2\xB7 NORMAL",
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
            __atomic_store_n(&d->tally_mode,   HWCTRL_TALLY_STEADY, __ATOMIC_RELEASE);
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
            hwctrl_emit_toast("FRONT TALLY LED \xC2\xB7 PULSE TEST", UX_PRIO_ACTION, UX_ACCENT_GOLD, HWCTRL_TOAST_STD_MS);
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
