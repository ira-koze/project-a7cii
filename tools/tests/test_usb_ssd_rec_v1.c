/*
 * test_usb_ssd_rec_v1.c — Host + WSL2 QEMU AArch64 Unit Test Suite for Wave 47/48 usb_ssd_rec_c2_v1
 * Compile: ziglang cc -O2 -Wall -Wextra -Werror -std=gnu11 -DHOST_TEST -I<pool_dir> -Itools/src
 *          tools/tests/test_usb_ssd_rec_v1.c -o test_usb_ssd_rec_v1
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct natv_bus;
static struct natv_bus *ussd_get_mock_natv_bus(void);
#define NATV_HOST_BUS_PTR (ussd_get_mock_natv_bus())

#include "usb_ssd_rec_block.c"

static struct natv_bus g_mock_natv_bus;
static struct natv_bus *ussd_get_mock_natv_bus(void) { return &g_mock_natv_bus; }

/* ------------------------------------------------------------------ Test Harness & Mocks */

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); } \
} while (0)

struct ussd_data g_ussd_host_data;

static u32 g_mock_sysmode = 3u;
static u32 g_mock_rec_stat = 0u;
static u32 g_mock_notify_cnt = 0u;
static u32 g_mock_kick_cnt = 0u;
static u32 g_mock_blk_flush_cnt = 0u;
static char g_mock_blk_flush_dev[32];
static u64 g_mock_now_ns = 1000000000ULL;
static u64 g_mock_step_ns = 500000ULL; /* 0.5 ms per chunk -> 16 ms for 32 chunks (~262 MB/s) */

/* Wave 48 Host / VBUS / Beets Mocks */
static int g_mock_buspwr_ok = 1;
static int g_mock_otg_busy = 0;       /* 1=active PC Gadget detected by read-only pre-check */
static int g_mock_start_host_rc = 1;  /* 1=OK, 2=already, -1=BUSY, -2=fallback, -3=err */
static int g_mock_dwc3_pm_ok = 1;
static u32 g_mock_role_seq[16];
static u32 g_mock_role_seq_n = 0u;
static u32 g_mock_start_host_cnt = 0u;
static u32 g_mock_stop_host_cnt = 0u;
static u32 g_mock_pm_on_cnt = 0u;
static u32 g_mock_pm_auto_cnt = 0u;
static u32 g_mock_sleep_calls = 0u;
static u32 g_mock_enum_after_ticks = 0u; /* >0: simulate bus-powered SSD appearing after N poll ticks! */
static u32 g_mock_enum_tick_cur = 0u;
static int g_mock_ocp_after_vbus = 0;
static struct usb_ssd_probe_info g_mock_enum_probe;

static u64 g_mock_mpr_got[USSD_N_MPR_HOOKS];
static u64 g_mock_app_got[USSD_N_APP_HOOKS];

static struct usb_ssd_probe_info g_mock_probe;
static int g_mock_mount_rc = 0;
static u8  g_mock_mount_drv = 'D';
static u16 g_mock_ssd_fstype = USB_SSD_FS_EXFAT;
static u32 g_mock_ssd_rate = 0u;
static u32 g_mock_ssd_free_cl = 4096000u; /* ~500 GiB @ 128 KiB/cluster */
static u32 g_mock_sd_free_cl  = 524288u;  /* ~64 GiB @ 128 KiB/cluster */
static int g_mock_unmount_rc = 0;
static int g_mock_corrupt_bench = 0;

static char g_last_open_path[256];
static char g_last_rename_old[256];
static char g_last_rename_new[256];
static u32  g_mkdir_cnt = 0u;
static u32  g_flush_cnt = 0u;
static u32  g_unmount_cnt = 0u;
static u32  g_remove_cnt = 0u;
static u8   g_bench_storage[USB_SSD_BENCH_CHUNK_BYTES];
static u32  g_bench_chunks_written = 0u;

/* Mock libInfraFsys.so implementations */
static int mock_fs_open(const char *path, void **out_hdl, u32 mode) {
    snprintf(g_last_open_path, sizeof(g_last_open_path), "%s", path ? path : "");
    if (out_hdl) *out_hdl = (void *)(uintptr_t)((mode == FSYS_CMN_O_RDONLY) ? 0x2001UL : 0x1001UL);
    if (mode == FSYS_CMN_O_WR_NEW) g_bench_chunks_written = 0u;
    return 0;
}
static int mock_fs_mkdir(const char *path) {
    (void)path;
    g_mkdir_cnt++;
    return 0;
}
static int mock_fs_stat(const char *path, void *st) {
    snprintf(g_last_open_path, sizeof(g_last_open_path), "%s", path ? path : "");
    (void)st;
    return 0;
}
static int mock_fs_remove(const char *path) {
    snprintf(g_last_open_path, sizeof(g_last_open_path), "%s", path ? path : "");
    g_remove_cnt++;
    return 0;
}
static int mock_fs_rename(const char *old_p, const char *new_p) {
    snprintf(g_last_rename_old, sizeof(g_last_rename_old), "%s", old_p ? old_p : "");
    snprintf(g_last_rename_new, sizeof(g_last_rename_new), "%s", new_p ? new_p : "");
    return 0;
}
static int mock_fs_chmod(const char *path, u8 attr) {
    snprintf(g_last_open_path, sizeof(g_last_open_path), "%s", path ? path : "");
    (void)attr;
    return 0;
}
static int mock_fs_findfirst(const char *pat, u8 attr, void *ctx) {
    snprintf(g_last_open_path, sizeof(g_last_open_path), "%s", pat ? pat : "");
    (void)attr; (void)ctx;
    return 0;
}
static int mock_fs_rmdirrec(const char *path) {
    snprintf(g_last_open_path, sizeof(g_last_open_path), "%s", path ? path : "");
    return 0;
}
static int mock_fs_combine(const char *dst_p, const char *src_p) {
    snprintf(g_last_rename_old, sizeof(g_last_rename_old), "%s", dst_p ? dst_p : "");
    snprintf(g_last_rename_new, sizeof(g_last_rename_new), "%s", src_p ? src_p : "");
    return 0;
}
static int mock_fs_getdrvinfo(u8 drv, void *info_7c) {
    u8 *b = (u8 *)info_7c;
    memset(b, 0, USB_SSD_FSYS_DRVINFO_BYTES);
    if (drv == g_mock_mount_drv) {
        b[USB_SSD_FSYS_DRVINFO_FSTYPE]     = (u8)(g_mock_ssd_fstype & 0xFFu);
        b[USB_SSD_FSYS_DRVINFO_FSTYPE + 1] = (u8)(g_mock_ssd_fstype >> 8u);
        ussd_wr_le32(b + USB_SSD_FSYS_DRVINFO_RATE, g_mock_ssd_rate);
        return 0;
    }
    if (drv == 'C') {
        b[USB_SSD_FSYS_DRVINFO_FSTYPE] = USB_SSD_FS_EXFAT;
        ussd_wr_le32(b + USB_SSD_FSYS_DRVINFO_RATE, 240u);
        return 0;
    }
    return -1;
}
static int mock_fs_getfree(u8 drv, void *info_34) {
    u32 *w = (u32 *)info_34;
    memset(w, 0, USB_SSD_FSYS_FREE_WORDS * sizeof(u32));
    w[5] = 1u;
    w[6] = 256u; /* 256 sectors/cluster * 512 B = 128 KiB */
    w[7] = 512u;
    if (drv == g_mock_mount_drv) {
        w[3] = g_mock_ssd_free_cl;
        return 0;
    }
    if (drv == 'C') {
        w[3] = g_mock_sd_free_cl;
        return 0;
    }
    return -1;
}
static int mock_fs_entermov(u8 drv) {
    /* Simulate real Ver. 2.01 SCSI devctrl+0x65f8 returning 0x80000011 on /dev/sda! */
    return (drv == g_mock_mount_drv) ? (int)0x80000011u : 0;
}
static int mock_fs_exitmov(u8 drv) {
    return (drv == g_mock_mount_drv) ? (int)0x80000011u : 0;
}
static int mock_fs_pg(u8 drv) {
    return (drv == g_mock_mount_drv) ? (int)0x80000033u : 0;
}
static int mock_fs_mount(const char *dev, u32 flags, u8 *out_drv, void *extra) {
    (void)dev; (void)flags; (void)extra;
    if (g_mock_mount_rc != 0) return g_mock_mount_rc;
    if (out_drv) *out_drv = g_mock_mount_drv;
    return 0;
}
static int mock_fs_unmount(u8 drv, u32 flags) {
    (void)drv; (void)flags;
    g_unmount_cnt++;
    return g_mock_unmount_rc;
}
static int mock_fs_flushvol(u8 drv) {
    (void)drv;
    g_flush_cnt++;
    return 0;
}
static int mock_fs_close(void *hdl) {
    (void)hdl;
    return 0;
}
static int mock_fs_write(void *hdl, const void *buf, int len) {
    (void)hdl;
    if (g_bench_chunks_written == 0u && len == (int)USB_SSD_BENCH_CHUNK_BYTES) {
        memcpy(g_bench_storage, buf, (size_t)len);
    }
    g_bench_chunks_written++;
    g_mock_now_ns += g_mock_step_ns;
    return len;
}
static int mock_fs_read(void *hdl, void *buf, int len) {
    (void)hdl;
    if (len == (int)USB_SSD_BENCH_CHUNK_BYTES) {
        memcpy(buf, g_bench_storage, (size_t)len);
        if (g_mock_corrupt_bench) ((u8 *)buf)[4096] ^= 0xFFu;
    }
    return len;
}
static int mock_fs_getdrvlet(const char *dev) {
    if (dev && strcmp(dev, "/dev/sda") == 0) return (int)g_mock_mount_drv;
    return 'C';
}

/* Host callbacks required by usb_ssd_rec_block.c under HOST_TEST */
u32  host_read_sysmode(void)     { return g_mock_sysmode; }
u32  host_read_rec_status(void)  { return g_mock_rec_stat; }
void host_notify_sid(void)       { g_mock_notify_cnt++; }
void host_ensure_labels(void)    { g_ussd_host_data.label = 1u; }
void host_kick_draw_state_b(void){ g_mock_kick_cnt++; }
char host_resolve_sd_drive(void) { g_ussd_host_data.sd_drv = 'C'; return 'C'; }
void host_probe_hardware(struct usb_ssd_probe_info *out) {
    *out = g_mock_probe;
    if (g_mock_ocp_after_vbus && g_ussd_host_data.vbus_role_changed) {
        out->beets_ocp_trip = 1u;
    }
    out->vbus_source_on = g_ussd_host_data.vbus_role_changed;
    out->host_act_state = g_ussd_host_data.host_last_rc;
}
u64  host_mono_ns(void)          { return g_mock_now_ns; }
void host_sleep_ms(u32 ms) {
    g_mock_sleep_calls++;
    g_mock_now_ns += (u64)ms * 1000000ULL;
    if (g_mock_enum_after_ticks > 0u) {
        g_mock_enum_tick_cur++;
        if (g_mock_enum_tick_cur >= g_mock_enum_after_ticks) {
            g_mock_probe = g_mock_enum_probe;
        }
    }
}
int  host_quick_blk_present(void) { return g_mock_probe.blk_found ? 1 : 0; }
int  host_buspwr_set_role(u32 role) {
    if (role != USB_SSD_PORT_ROLE_RESTORE_DRP && role != USB_SSD_PORT_ROLE_HOST_SOURCE) return 0;
    if (!g_mock_buspwr_ok) return 0;
    if (g_mock_role_seq_n < 16u) g_mock_role_seq[g_mock_role_seq_n++] = role;
    return 1;
}
int  host_dwc3_pm_write(int force_on) {
    if (!g_mock_dwc3_pm_ok) return 0;
    if (force_on) g_mock_pm_on_cnt++;
    else g_mock_pm_auto_cnt++;
    return 1;
}
int  host_usbctrl_is_otg_busy(void) { return g_mock_otg_busy; }
int  host_usbctrl_start_host(void) {
    g_mock_start_host_cnt++;
    return g_mock_start_host_rc;
}
void host_usbctrl_stop_host(void) {
    g_mock_stop_host_cnt++;
}
int  host_file_exists_ro(const char *path) { return (path && strcmp(path, "/dev/sda") == 0 && g_mock_probe.blk_found) ? 1 : 0; }
void host_blk_flush_buf(const char *dev_path) {
    g_mock_blk_flush_cnt++;
    snprintf(g_mock_blk_flush_dev, sizeof(g_mock_blk_flush_dev), "%s", dev_path ? dev_path : "");
}
u8 *host_alloc_bench_buf(volatile struct ussd_data *d) {
    u8 *p = (u8 *)malloc(USB_SSD_BENCH_CHUNK_BYTES);
    if (p) d->mmap_live++;
    return p;
}
void host_free_bench_buf(volatile struct ussd_data *d, u8 *buf) {
    if (buf) { free(buf); d->mmap_live--; }
}
u64 host_mpr_got_addr(u32 idx) { return (u64)(uintptr_t)&g_mock_mpr_got[idx]; }
u64 host_app_got_addr(u32 idx) { return (u64)(uintptr_t)&g_mock_app_got[idx]; }

int host_resolve_fsys_and_mpr(int need_mpr) {
    g_ussd_host_data.real_fsys[FS_OPEN]        = (u64)(uintptr_t)&mock_fs_open;
    g_ussd_host_data.real_fsys[FS_MKDIR]       = (u64)(uintptr_t)&mock_fs_mkdir;
    g_ussd_host_data.real_fsys[FS_STAT]        = (u64)(uintptr_t)&mock_fs_stat;
    g_ussd_host_data.real_fsys[FS_REMOVE]      = (u64)(uintptr_t)&mock_fs_remove;
    g_ussd_host_data.real_fsys[FS_RENAME]      = (u64)(uintptr_t)&mock_fs_rename;
    g_ussd_host_data.real_fsys[FS_CHMOD]       = (u64)(uintptr_t)&mock_fs_chmod;
    g_ussd_host_data.real_fsys[FS_FINDFIRST]   = (u64)(uintptr_t)&mock_fs_findfirst;
    g_ussd_host_data.real_fsys[FS_RMDIRREC]    = (u64)(uintptr_t)&mock_fs_rmdirrec;
    g_ussd_host_data.real_fsys[FS_COMBINE]     = (u64)(uintptr_t)&mock_fs_combine;
    g_ussd_host_data.real_fsys[FS_GETDRVINFO]  = (u64)(uintptr_t)&mock_fs_getdrvinfo;
    g_ussd_host_data.real_fsys[FS_GETFREE]     = (u64)(uintptr_t)&mock_fs_getfree;
    g_ussd_host_data.real_fsys[FS_ENTERMOV]    = (u64)(uintptr_t)&mock_fs_entermov;
    g_ussd_host_data.real_fsys[FS_EXITMOV]     = (u64)(uintptr_t)&mock_fs_exitmov;
    g_ussd_host_data.real_fsys[FS_PGENTER]     = (u64)(uintptr_t)&mock_fs_pg;
    g_ussd_host_data.real_fsys[FS_PGEXIT]      = (u64)(uintptr_t)&mock_fs_pg;
    g_ussd_host_data.real_fsys[FS_PGSTARTWT]   = (u64)(uintptr_t)&mock_fs_pg;
    g_ussd_host_data.real_fsys[FS_PGSTOPWT]    = (u64)(uintptr_t)&mock_fs_pg;
    g_ussd_host_data.real_fsys[FS_MOUNT]       = (u64)(uintptr_t)&mock_fs_mount;
    g_ussd_host_data.real_fsys[FS_UNMOUNT]     = (u64)(uintptr_t)&mock_fs_unmount;
    g_ussd_host_data.real_fsys[FS_FLUSHVOL]    = (u64)(uintptr_t)&mock_fs_flushvol;
    g_ussd_host_data.real_fsys[FS_CLOSE]       = (u64)(uintptr_t)&mock_fs_close;
    g_ussd_host_data.real_fsys[FS_WRITE]       = (u64)(uintptr_t)&mock_fs_write;
    g_ussd_host_data.real_fsys[FS_READ]        = (u64)(uintptr_t)&mock_fs_read;
    g_ussd_host_data.real_fsys[FS_GETDRVLET]   = (u64)(uintptr_t)&mock_fs_getdrvlet;
    g_ussd_host_data.fsys_ready = 1u;
    if (need_mpr) {
        g_ussd_host_data.libmpr_base = 0x7F00000000ULL;
        g_ussd_host_data.mpr_ready = 1u;
    }
    return 1;
}

static void fill_healthy_ssd_probe(struct usb_ssd_probe_info *p) {
    memset(p, 0, sizeof(*p));
    p->kmod_mask = USB_SSD_KMOD_ALL_MSC | USB_SSD_KMOD_XHCI_PLAT | USB_SSD_KMOD_USB_BEETS;
    p->usb_speed_mbps = 5000u;
    p->usb_vid = 0x04E8u;
    p->usb_pid = 0x61F5u;
    p->usb_msc_found = 1u;
    p->usb_uas_cap = 1u;
    p->usb_max_ma = 896u;
    p->blk_found = 1u;
    p->blk_idx = 0u;
    p->blk_ro = 0u;
    p->blk_sec_sz = 512u;
    p->blk_sectors = 1953525168ULL; /* 1 TB -> 931 GiB */
    p->blk_cap_gb = 931u;
    p->beets_connected = 1u;
    p->beets_role = USB_SSD_ROLE_DFP_HOST;
    p->beets_pwr = USB_SSD_PWR_SOURCE;
    p->beets_vbus_mv = 5000u;
    p->beets_vbus_ma = 900u;
    p->beets_typec_cur = USB_SSD_TYPEC_CUR_DEFAULT;
    snprintf(p->blk_dev, sizeof(p->blk_dev), "/dev/sda");
    snprintf(p->blk_model, sizeof(p->blk_model), "Samsung PSSD T7");
}

static void reset_mocks(void) {
    memset(&g_ussd_host_data, 0, sizeof(g_ussd_host_data));
    memset(&g_mock_natv_bus, 0, sizeof(g_mock_natv_bus));
    memset(&g_mock_probe, 0, sizeof(g_mock_probe));
    memset(&g_mock_enum_probe, 0, sizeof(g_mock_enum_probe));
    g_mock_sysmode = 3u;
    g_mock_rec_stat = 0u;
    g_mock_notify_cnt = 0u;
    g_mock_kick_cnt = 0u;
    g_mock_blk_flush_cnt = 0u;
    g_mock_blk_flush_dev[0] = '\0';
    g_mock_mount_rc = 0;
    g_mock_mount_drv = 'D';
    g_mock_ssd_fstype = USB_SSD_FS_EXFAT;
    g_mock_ssd_rate = 0u;
    g_mock_ssd_free_cl = 4096000u; /* ~500 GiB */
    g_mock_sd_free_cl  = 524288u;  /* ~64 GiB */
    g_mock_unmount_rc = 0;
    g_mock_corrupt_bench = 0;
    g_mkdir_cnt = g_flush_cnt = g_unmount_cnt = g_remove_cnt = 0u;
    g_last_open_path[0] = g_last_rename_old[0] = g_last_rename_new[0] = '\0';

    g_mock_buspwr_ok = 1;
    g_mock_otg_busy = 0;
    g_mock_start_host_rc = 1;
    g_mock_dwc3_pm_ok = 1;
    g_mock_role_seq_n = 0u;
    memset(g_mock_role_seq, 0, sizeof(g_mock_role_seq));
    g_mock_start_host_cnt = g_mock_stop_host_cnt = 0u;
    g_mock_pm_on_cnt = g_mock_pm_auto_cnt = 0u;
    g_mock_sleep_calls = 0u;
    g_mock_enum_after_ticks = 0u;
    g_mock_enum_tick_cur = 0u;
    g_mock_ocp_after_vbus = 0;

    fill_healthy_ssd_probe(&g_mock_probe);

    for (u32 i = 0u; i < USSD_N_MPR_HOOKS; i++) g_mock_mpr_got[i] = 0x110000ULL + (u64)i * 0x10ULL;
    g_mock_app_got[0] = 0x220000ULL;
    g_mock_app_got[1] = 0x220010ULL;
}

/* ------------------------------------------------------------------ Test Suites */

static void test_path_router(void) {
    char out[256];

    /* Valid movie paths -> MUST rewrite 'C' -> 'D' */
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/M4ROOT/CLIP/C0001.MP4", 'C', 'D', 1, out, sizeof(out)) == 1 &&
          strcmp(out, "D:/PRIVATE/M4ROOT/CLIP/C0001.MP4") == 0, "route M4ROOT CLIP MP4");
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/M4ROOT/CLIP/C0001M01.XML", 'C', 'D', 1, out, sizeof(out)) == 1 &&
          strcmp(out, "D:/PRIVATE/M4ROOT/CLIP/C0001M01.XML") == 0, "route M4ROOT XML sidecar");
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/M4ROOT/SUB/C0001S03.MP4", 'C', 'D', 1, out, sizeof(out)) == 1 &&
          strcmp(out, "D:/PRIVATE/M4ROOT/SUB/C0001S03.MP4") == 0, "route M4ROOT SUB proxy");
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/M4ROOT/MEDIAPRO.XML", 'C', 'D', 1, out, sizeof(out)) == 1 &&
          strcmp(out, "D:/PRIVATE/M4ROOT/MEDIAPRO.XML") == 0, "route MEDIAPRO.XML");
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/M4ROOT", 'C', 'D', 1, out, sizeof(out)) == 1 &&
          strcmp(out, "D:/PRIVATE/M4ROOT") == 0, "route exact M4ROOT dir");
    CHECK(usb_ssd_route_movie_path("c:\\private\\m4root\\clip\\c0002.mp4", 'C', 'D', 1, out, sizeof(out)) == 1 &&
          strcmp(out, "D:\\private\\m4root\\clip\\c0002.mp4") == 0, "route lowercase backslash");
    CHECK(usb_ssd_route_movie_path("C:/M4ROOT/CLIP/C0003.MP4", 'C', 'D', 1, out, sizeof(out)) == 1 &&
          strcmp(out, "D:/M4ROOT/CLIP/C0003.MP4") == 0, "route root M4ROOT");

    /* Protected paths -> MUST NEVER rewrite! */
    CHECK(usb_ssd_route_movie_path("C:/DCIM/100MSDCF/DSC00001.ARW", 'C', 'D', 1, out, sizeof(out)) == 0, "protect DCIM ARW");
    CHECK(usb_ssd_route_movie_path("C:/DCIM/100MSDCF/DSC00001.JPG", 'C', 'D', 1, out, sizeof(out)) == 0, "protect DCIM JPG");
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/CINEMALAB/MIDI.CFG", 'C', 'D', 1, out, sizeof(out)) == 0, "protect CINEMALAB cfg");
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/SONY/PUB_INFO.TAR", 'C', 'D', 1, out, sizeof(out)) == 0, "protect PRIVATE/SONY");
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/DATABASE/DATABASE.BIN", 'C', 'D', 1, out, sizeof(out)) == 0, "protect PRIVATE/DATABASE");
    CHECK(usb_ssd_route_movie_path("C:/AVF_INFO/AVIN0001.INP", 'C', 'D', 1, out, sizeof(out)) == 0, "protect AVF_INFO");
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/M4ROOT2/CLIP/X.MP4", 'C', 'D', 1, out, sizeof(out)) == 0, "segment boundary check");
    CHECK(usb_ssd_route_movie_path("D:/PRIVATE/M4ROOT/CLIP/C0001.MP4", 'C', 'D', 1, out, sizeof(out)) == 0, "skip already D:");
    CHECK(usb_ssd_route_movie_path("/dev/nflasha15", 'C', 'D', 1, out, sizeof(out)) == 0, "protect NAND dev path");
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/M4ROOT/CLIP/C0001.MP4", 'C', 'D', 0, out, sizeof(out)) == 0, "inactive returns 0");
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/M4ROOT/CLIP/C0001.MP4", 'C', 'C', 1, out, sizeof(out)) == 0, "same drv returns 0");
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/M4ROOT/CLIP/C0001.MP4", 'C', 'D', 1, out, 16u) == 0, "overflow fail-closed");

    /* Path traversal ".." rejection (MUST NEVER escape M4ROOT!) */
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/M4ROOT/../../DCIM/100MSDCF/DSC00001.ARW", 'C', 'D', 1, out, sizeof(out)) == 0,
          "reject .. traversal to DCIM");
    CHECK(usb_ssd_route_movie_path("C:/M4ROOT/../PRIVATE/SONY/PUB_INFO.TAR", 'C', 'D', 1, out, sizeof(out)) == 0,
          "reject .. traversal to PRIVATE/SONY");
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/M4ROOT/CLIP/..", 'C', 'D', 1, out, sizeof(out)) == 0,
          "reject trailing .. component");
    CHECK(usb_ssd_route_movie_path("C:\\PRIVATE\\M4ROOT\\..\\..\\DCIM\\A.JPG", 'C', 'D', 1, out, sizeof(out)) == 0,
          "reject backslash .. traversal");
    CHECK(usb_ssd_route_movie_path("C:/PRIVATE/M4ROOT/CLIP/A..B.MP4", 'C', 'D', 1, out, sizeof(out)) == 1 &&
          strcmp(out, "D:/PRIVATE/M4ROOT/CLIP/A..B.MP4") == 0, "allow non-traversal dots in filename");
}

static void test_parsers_and_math(void) {
    /* /proc/modules whole-token check: usbg_storage MUST NOT set USB_SSD_KMOD_USB_STORAGE! */
    const char *only_gadget = "usbg_storage 32768 1 - Live 0x0\nxhci_hcd 12345 0 - Live 0x0\n";
    u32 m0 = usb_ssd_parse_proc_modules(only_gadget, (u32)strlen(only_gadget));
    CHECK((m0 & USB_SSD_KMOD_XHCI) != 0u && (m0 & USB_SSD_KMOD_USB_STORAGE) == 0u, "usbg_storage != usb_storage");

    const char *full_mods =
        "xhci_plat_hcd 16384 0 - Live 0x0\n"
        "xhci_hcd 131072 1 xhci_plat_hcd, Live 0x0\n"
        "scsi_mod 155648 2 sd_mod,usb_storage, Live 0x0\n"
        "sd_mod 45056 0 - Live 0x0\n"
        "usb_storage 61440 0 - Live 0x0\n"
        "usb_beets 36864 0 - Live 0x0\n";
    u32 m1 = usb_ssd_parse_proc_modules(full_mods, (u32)strlen(full_mods));
    CHECK((m1 & USB_SSD_KMOD_ALL_MSC) == USB_SSD_KMOD_ALL_MSC &&
          (m1 & USB_SSD_KMOD_XHCI_PLAT) != 0u &&
          (m1 & USB_SSD_KMOD_USB_BEETS) != 0u, "full /proc/modules parse");

    /* Beets USB-PD chronological multi-snapshot parser (newest snapshot MUST win + 0mV cmd '4' must NOT clobber Source!) */
    struct usb_ssd_probe_info pr;
    memset(&pr, 0, sizeof(pr));
    const char *beets_multi =
        "[ 10.1] USB Beets IF Driver: Connected with PC\n"
        "[ 10.1] USB Beets IF Driver: Data Role : UFP (communications_capable = 1, suspend_supported = 1)\n"
        "[ 10.1] USB Beets IF Driver: Power Role : Sink (5000mV/500mA)\n"
        "[ 42.0] USB Beets IF Driver: Connected with PD\n"
        "[ 42.0] USB Beets IF Driver: Data Role : DFP (communications_capable = 1, suspend_supported = 0)\n"
        "[ 42.0] USB Beets IF Driver: Power Role : Source (5000mV/900mA)\n"
        "[ 42.0] USB Beets IF Driver: Type : PowerDelivery -PD-\n"
        "[ 42.1] USB Beets IF Driver: VBUS voltage = 0mV, current = 0mA)\n";
    usb_ssd_parse_beets_text(beets_multi, (u32)strlen(beets_multi), &pr);
    CHECK(pr.beets_connected == 1u && pr.beets_role == USB_SSD_ROLE_DFP_HOST &&
          pr.beets_pwr == USB_SSD_PWR_SOURCE && pr.beets_pd == 1u &&
          pr.beets_vbus_mv == 5000u && pr.beets_vbus_ma == 900u && pr.beets_ocp_trip == 0u,
          "beets multi-snapshot newest DFP Source wins & 0mV cmd4 does not clobber");

    char bline[48], ntoast[48];
    usb_ssd_format_beets_line(bline, sizeof(bline), &pr);
    CHECK(strcmp(bline, "DFP SRC 5000mV/900mA PD") == 0, "beets line format DFP SRC PD");

    /* Older Source -> Disconnected + OCP/OVP Port Disable detection */
    const char *beets_ocp =
        "[ 50.0] USB Beets IF Driver: Power Role : Source (5000mV/900mA)\n"
        "[ 50.2] Over Current Detected\n"
        "[ 50.2] OCP/OVP Port Disable\n"
        "[ 50.3] USB Beets IF Driver: Disconnected\n";
    usb_ssd_parse_beets_text(beets_ocp, (u32)strlen(beets_ocp), &pr);
    CHECK(pr.beets_connected == 0u && pr.beets_pwr == USB_SSD_PWR_UNKNOWN &&
          pr.beets_vbus_mv == 0u && pr.beets_ocp_trip == 1u, "beets OCP + Disconnected parse");
    usb_ssd_format_beets_line(bline, sizeof(bline), &pr);
    usb_ssd_format_no_ssd_toast(ntoast, sizeof(ntoast), &pr);
    CHECK(strcmp(bline, "OCP >900MA TRIP! USE PD HUB") == 0 &&
          strcmp(ntoast, "OCP >900MA! USE POWERED PD HUB") == 0, "OCP line & toast format");

    /* Non-OCP idle No-SSD toast & PD Sink hub formatting */
    memset(&pr, 0, sizeof(pr));
    usb_ssd_format_no_ssd_toast(ntoast, sizeof(ntoast), &pr);
    CHECK(strcmp(ntoast, "NO SSD * NEED PD HUB FOR >900MA NVME") == 0, "No-SSD actionable PD hub toast");
    pr.host_act_state = USB_SSD_HOST_ACT_BUSY;
    usb_ssd_format_no_ssd_toast(ntoast, sizeof(ntoast), &pr);
    CHECK(strcmp(ntoast, "USB BUSY * UNPLUG PC CABLE") == 0, "OTG busy toast");

    memset(&pr, 0, sizeof(pr));
    const char *beets_pd_hub =
        "USB Beets IF Driver: Connected with HUB\n"
        "USB Beets IF Driver: Data Role : DFP (communications_capable = 1, suspend_supported = 0)\n"
        "USB Beets IF Driver: Power Role : Sink (9000mV/2500mA)\n"
        "USB Beets IF Driver: Type : PowerDelivery -PD-\n"
        "USB Beets IF Driver: VBUS voltage = 9000mV, current = 2500mA)\n";
    usb_ssd_parse_beets_text(beets_pd_hub, (u32)strlen(beets_pd_hub), &pr);
    usb_ssd_format_beets_line(bline, sizeof(bline), &pr);
    CHECK(strcmp(bline, "DFP SNK 9000mV/2500mA PD") == 0, "PD pass-through hub DFP SNK 9V/2.5A format");

    /* DriveInfo patcher */
    u8 dinfo[USB_SSD_FSYS_DRVINFO_BYTES];
    memset(dinfo, 0, sizeof(dinfo));
    dinfo[USB_SSD_FSYS_DRVINFO_FSTYPE] = 3u; /* FAT32 */
    CHECK(usb_ssd_patch_drive_info(dinfo, USB_SSD_RATE_FLOOR_MBPS, 0) == 0 &&
          usb_ssd_drvinfo_rate(dinfo) == 0u, "refuse FAT32 rate boost");
    dinfo[USB_SSD_FSYS_DRVINFO_FSTYPE] = USB_SSD_FS_EXFAT;
    CHECK(usb_ssd_patch_drive_info(dinfo, USB_SSD_RATE_FLOOR_MBPS, 1) == 0, "refuse RO SSD rate boost");
    CHECK(usb_ssd_patch_drive_info(dinfo, USB_SSD_RATE_FLOOR_MBPS, 0) == 1 &&
          usb_ssd_drvinfo_rate(dinfo) == USB_SSD_RATE_FLOOR_MBPS, "exFAT rate boosted to 1024 Mbps");

    /* FreeSpace & Capacity math */
    u32 finfo[USB_SSD_FSYS_FREE_WORDS];
    memset(finfo, 0, sizeof(finfo));
    finfo[3] = 4096000u; finfo[5] = 1u; finfo[6] = 256u; finfo[7] = 512u;
    u64 fb = usb_ssd_calc_free_bytes(finfo);
    CHECK(usb_ssd_bytes_to_gb(fb) == 500u, "500 GiB FSYSFREESPACE math");
    CHECK(usb_ssd_sectors_to_gb(1953525168ULL) == 931u, "1 TB SSD sectors -> 931 GiB");

    /* Anti-dedup pattern + benchmark throughput math */
    u8 p0[256], p1[256];
    usb_ssd_bench_fill_pattern(p0, sizeof(p0), 0u);
    usb_ssd_bench_fill_pattern(p1, sizeof(p1), 1u);
    CHECK(memcmp(p0, p1, sizeof(p0)) != 0, "distinct bench chunk patterns");
    CHECK(usb_ssd_bench_verify_pattern(p0, sizeof(p0), 0u) == 1, "verify chunk 0 OK");
    p0[77] ^= 0x01u;
    CHECK(usb_ssd_bench_verify_pattern(p0, sizeof(p0), 0u) == 0, "detect 1-bit bench corruption");

    u32 spd_fast = usb_ssd_bench_mbps_x10(4194304ULL, 16000000ULL);
    CHECK(spd_fast == 2621u && usb_ssd_bench_tier(spd_fast) == USB_SSD_TIER_ALLI_600M, "262.1 MB/s -> ALL-I OK");
    u32 spd_u2 = usb_ssd_bench_mbps_x10(4194304ULL, 160000000ULL);
    CHECK(spd_u2 == 262u && usb_ssd_bench_tier(spd_u2) == USB_SSD_TIER_USB2_100M, "26.2 MB/s -> USB2 100M");
    CHECK(usb_ssd_bench_mbps_x10(4194304ULL, 0ULL) == 0u, "zero ns guard");

    char pill[24], toast[48];
    usb_ssd_format_pill(pill, sizeof(pill), 5000u, 420u);
    CHECK(strcmp(pill, "SSD 5G 420GB") == 0, "pill format USB 3.2 5G");
    usb_ssd_format_bench_toast(toast, sizeof(toast), 2621u, 420u);
    CHECK(strcmp(toast, "SSD 262.1MB/s 420GB ALL-I OK") == 0, "bench toast format");
}

static void test_full_block_lifecycle(void) {
    reset_mocks();

    /* 1. Initial menu ABI checks */
    CHECK(ussd_cond() == 1u, "cond visible");
    CHECK(ussd_avail() == 0u, "avail enabled when idle");
    CHECK(ussd_get() == USB_SSD_MODE_OFF, "initial mode OFF");
    CHECK(ussd_set(USB_SSD_MODE_REC) == 1u && ussd_get() == USB_SSD_MODE_REC, "staged getter");

    /* 2. Row 1: Pre-existing Powered Hub SSD -> 0 role ioctls, 0 StartHost calls! */
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_PROBE]) == 1u, "Row 1 Probe succeeds on pre-existing SSD");
    CHECK(g_ussd_host_data.ssd_mounted == 0u && g_ussd_host_data.hooks_installed == 0u &&
          g_mock_role_seq_n == 0u && g_mock_start_host_cnt == 0u,
          "Pre-existing SSD skips unnecessary VBUS/Host role writes");
    CHECK(g_mock_natv_bus.card.seq > 0u && strcmp((const char *)g_mock_natv_bus.card.title, "USB-C SSD PROBE") == 0 &&
          strcmp((const char *)g_mock_natv_bus.card.line3, "DFP SRC 5000mV/900mA") == 0,
          "Probe published NATV card with live Beets telemetry");

    /* 3. Row 2: Mount & Bench SSD — verify FAT32 rejection + auto-unmount, corruption detection, then healthy exFAT pass */
    g_mock_ssd_fstype = 3u; /* FAT32 */
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_BENCH]) == 0u &&
          g_ussd_host_data.err == USB_SSD_ERR_NOT_EXFAT &&
          g_ussd_host_data.ssd_mounted == 0u &&
          g_ussd_host_data.ssd_drv == 0u, "Bench rejects FAT32 & unmounts it cleanly");

    g_mock_ssd_fstype = USB_SSD_FS_EXFAT;
    g_mock_corrupt_bench = 1;
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_BENCH]) == 0u &&
          g_ussd_host_data.err == USB_SSD_ERR_BENCH_VERIFY &&
          g_ussd_host_data.mmap_live == 0u, "Bench detects corruption & frees mmap");

    /* Verify RO rejection even on already-mounted fast path! */
    g_mock_probe.blk_ro = 1u;
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_REC]) == 0u &&
          g_ussd_host_data.err == USB_SSD_ERR_RO_MEDIA, "Already-mounted fast path rejects RO SSD");
    g_mock_probe.blk_ro = 0u;

    g_mock_corrupt_bench = 0;
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_BENCH]) == 1u &&
          g_ussd_host_data.bench_mbps_x10 == 2621u &&
          g_ussd_host_data.mmap_live == 0u &&
          g_remove_cnt >= 2u, "Bench succeeds 262.1 MB/s, deletes tmp, 0 mmap leak");

    /* 4. Row 3: Movie Rec -> SSD — verify FAT32 auto-unmount, low-space guard, then arm */
    g_mock_ssd_fstype = 3u;
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_REC]) == 0u &&
          g_ussd_host_data.err == USB_SSD_ERR_NOT_EXFAT &&
          g_ussd_host_data.ssd_mounted == 0u, "Rec rejects FAT32 & unmounts it cleanly");
    g_mock_ssd_fstype = USB_SSD_FS_EXFAT;

    g_mock_ssd_free_cl = 100u; /* ~12.5 MB < 256 MB */
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_REC]) == 0u &&
          g_ussd_host_data.err == USB_SSD_ERR_LOW_SPACE, "Rec rejects < 256 MB free");

    g_mock_ssd_free_cl = 4096000u; /* 500 GiB */
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_REC]) == 1u, "Row 3 Movie Rec -> SSD arms cleanly");
    CHECK(g_ussd_host_data.ssd_rec_active == 1u && g_ussd_host_data.hooks_installed == 1u &&
          g_ussd_host_data.cur_mode == USB_SSD_MODE_REC, "Hooks & active flag set");
    CHECK(g_mock_mpr_got[FS_OPEN] == (u64)(uintptr_t)&shim_fsys_open &&
          g_mock_app_got[0] == (u64)(uintptr_t)&shim_app_getdrvinfo &&
          g_mock_app_got[1] == (u64)(uintptr_t)&shim_app_getfree, "All 19 RW .got.plt slots swapped");
    CHECK(strcmp((const char *)g_mock_natv_bus.pills[0].text, "SSD 5G 500GB") == 0, "NATV corner pill published");

    /* 5. Live Movie Recording & Stills Isolation through Installed Shims (BOTH libmpr.so & appFw.so!) */
    u8 di[USB_SSD_FSYS_DRVINFO_BYTES];
    u32 fi[USB_SSD_FSYS_FREE_WORDS];
    fs_getdrvinfo_t mpr_gdi = (fs_getdrvinfo_t)(uintptr_t)g_mock_mpr_got[FS_GETDRVINFO];
    fs_getfree_t    mpr_gf  = (fs_getfree_t)(uintptr_t)g_mock_mpr_got[FS_GETFREE];
    fs_getfree_t    app_gf  = (fs_getfree_t)(uintptr_t)g_mock_app_got[1];

    g_mock_sysmode = 3u; /* Movie mode -> SSD 500 GiB / 1024 Mbps */
    CHECK(mpr_gdi('C', di) == 0 && usb_ssd_drvinfo_fstype(di) == USB_SSD_FS_EXFAT &&
          usb_ssd_drvinfo_rate(di) == USB_SSD_RATE_FLOOR_MBPS, "libmpr GetDriveInfo Movie -> SSD exFAT 1024 Mbps");
    CHECK(mpr_gf('C', fi) == 0 && usb_ssd_bytes_to_gb(usb_ssd_calc_free_bytes(fi)) == 500u,
          "libmpr GetFreeSpace Movie -> SSD 500GB");
    CHECK(app_gf('C', fi) == 0 && usb_ssd_bytes_to_gb(usb_ssd_calc_free_bytes(fi)) == 500u,
          "appFw GetFreeSpace Movie -> SSD 500GB");

    g_mock_sysmode = 2u; /* Stills mode (idle) -> SD 64 GiB / 240 Mbps on BOTH libmpr & appFw! */
    CHECK(mpr_gdi('C', di) == 0 && usb_ssd_drvinfo_rate(di) == 240u,
          "libmpr GetDriveInfo Stills -> SD 240 Mbps");
    CHECK(mpr_gf('C', fi) == 0 && usb_ssd_bytes_to_gb(usb_ssd_calc_free_bytes(fi)) == 64u,
          "libmpr GetFreeSpace Stills -> SD 64GB");
    CHECK(app_gf('C', fi) == 0 && usb_ssd_bytes_to_gb(usb_ssd_calc_free_bytes(fi)) == 64u,
          "appFw GetFreeSpace Stills -> SD 64GB");

    /* EnterMovieRec + PGEnter tolerate SCSI 0x80000011/33 & set rec_in_flight (even if started from Stills!) */
    fs_drv_op_t mpr_enter = (fs_drv_op_t)(uintptr_t)g_mock_mpr_got[FS_ENTERMOV];
    fs_drv_op_t mpr_pg    = (fs_drv_op_t)(uintptr_t)g_mock_mpr_got[FS_PGENTER];
    CHECK(mpr_enter('C') == 0 && mpr_pg('C') == 0 && g_ussd_host_data.rec_in_flight == 1u,
          "EnterMovieRec/PGEnter tolerate SCSI & flag rec_in_flight");
    CHECK(mpr_gf('C', fi) == 0 && usb_ssd_bytes_to_gb(usb_ssd_calc_free_bytes(fi)) == 500u,
          "libmpr GetFreeSpace during in-flight REC -> SSD 500GB even when sysmode==2");
    g_mock_sysmode = 3u;

    /* REC-Active Safety Guard: MUST refuse Off, Safe Eject, and grey out menu! */
    CHECK(ussd_avail() == 1u, "menu greyed out while rec_in_flight");
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_EJECT]) == 0u &&
          g_ussd_host_data.err == USB_SSD_ERR_REC_ACTIVE &&
          g_ussd_host_data.ssd_rec_active == 1u, "Safe Eject REFUSED during REC!");
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_OFF]) == 0u &&
          g_ussd_host_data.err == USB_SSD_ERR_REC_ACTIVE, "Off REFUSED during REC!");

    /* Movie MP4 -> SSD 'D:', Stills ARW -> SD 'C:', Rename consistency */
    fs_open_t   mpr_open = (fs_open_t)(uintptr_t)g_mock_mpr_got[FS_OPEN];
    fs_rename_t mpr_ren  = (fs_rename_t)(uintptr_t)g_mock_mpr_got[FS_RENAME];
    void *h = NULL;
    CHECK(mpr_open("C:/PRIVATE/M4ROOT/CLIP/C0001.MP4", &h, FSYS_CMN_O_WR_NEW) == 0 &&
          strcmp(g_last_open_path, "D:/PRIVATE/M4ROOT/CLIP/C0001.MP4") == 0, "Movie MP4 routed to D:");
    CHECK(mpr_open("C:/DCIM/100MSDCF/DSC00001.ARW", &h, FSYS_CMN_O_WR_NEW) == 0 &&
          strcmp(g_last_open_path, "C:/DCIM/100MSDCF/DSC00001.ARW") == 0, "Stills ARW kept on C:");
    CHECK(mpr_ren("C:/PRIVATE/M4ROOT/CLIP/TMP.MP4", "C:/PRIVATE/M4ROOT/CLIP/C0001.MP4") == 0 &&
          strcmp(g_last_rename_old, "D:/PRIVATE/M4ROOT/CLIP/TMP.MP4") == 0 &&
          strcmp(g_last_rename_new, "D:/PRIVATE/M4ROOT/CLIP/C0001.MP4") == 0, "Movie rename routed to D:");
    CHECK(mpr_ren("C:/DCIM/100MSDCF/A.JPG", "C:/DCIM/100MSDCF/B.JPG") == 0 &&
          strcmp(g_last_rename_old, "C:/DCIM/100MSDCF/A.JPG") == 0 &&
          strcmp(g_last_rename_new, "C:/DCIM/100MSDCF/B.JPG") == 0, "Stills rename kept on C:");

    /* ExitMovieRec -> auto-flushes volume & clears rec_in_flight! */
    u32 fl_before = g_flush_cnt;
    fs_drv_op_t mpr_exit = (fs_drv_op_t)(uintptr_t)g_mock_mpr_got[FS_EXITMOV];
    CHECK(mpr_exit('C') == 0 && g_ussd_host_data.rec_in_flight == 0u &&
          g_ussd_host_data.clips_flushed == 1u && g_flush_cnt == fl_before + 1u,
          "ExitMovieRec auto-flushes SSD exFAT volume");

    /* 6. Row 4: Safe Eject SSD — busy unmount MUST preserve ssd_mounted/ssd_drv so retry really unmounts! */
    u32 um_before = g_unmount_cnt;
    u32 bf_before = g_mock_blk_flush_cnt;
    g_mock_unmount_rc = -1; /* Busy! */
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_EJECT]) == 0u &&
          g_ussd_host_data.err == USB_SSD_ERR_UNMOUNT_FAIL &&
          g_ussd_host_data.ssd_mounted == 1u &&
          g_ussd_host_data.ssd_drv == 'D' &&
          g_ussd_host_data.hooks_installed == 0u &&
          g_mock_blk_flush_cnt == bf_before,
          "Busy Safe Eject preserves ssd_mounted/ssd_drv & skips BLKFLSBUF");

    g_mock_unmount_rc = 0; /* Retry succeeds! */
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_EJECT]) == 1u &&
          g_ussd_host_data.ssd_rec_active == 0u && g_ussd_host_data.hooks_installed == 0u &&
          g_ussd_host_data.ssd_mounted == 0u && g_ussd_host_data.ssd_drv == 0u &&
          g_unmount_cnt == um_before + 2u &&
          g_mock_blk_flush_cnt == bf_before + 1u && strcmp(g_mock_blk_flush_dev, "/dev/sda") == 0,
          "Safe Eject retry cleanly unmounts & issues BLKFLSBUF");
    int got_exact = 1;
    for (u32 i = 0u; i < USSD_N_MPR_HOOKS; i++) {
        if (g_mock_mpr_got[i] != 0x110000ULL + (u64)i * 0x10ULL) got_exact = 0;
    }
    if (g_mock_app_got[0] != 0x220000ULL || g_mock_app_got[1] != 0x220010ULL) got_exact = 0;
    CHECK(got_exact == 1, "All 19 .got.plt slots restored bit-exact on Safe Eject");
    CHECK(g_mock_role_seq_n == 0u && g_mock_stop_host_cnt == 0u,
          "Never restores USB-C role or StopHost when we did not activate them");

    /* 7. Re-arm Row 3 & verify idle Level 38 Put-Back cleans EVERYTHING */
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_REC]) == 1u &&
          g_ussd_host_data.hooks_installed == 1u && g_ussd_host_data.ssd_mounted == 1u,
          "Re-arm Row 3 before idle L38 Put-Back");
    ussd_putback();
    CHECK(g_ussd_host_data.putback_calls == 1u &&
          g_ussd_host_data.hooks_installed == 0u &&
          g_ussd_host_data.ssd_rec_active == 0u &&
          g_ussd_host_data.ssd_mounted == 0u &&
          g_ussd_host_data.mmap_live == 0u &&
          g_ussd_host_data.disarm_pending == 0u &&
          g_mock_natv_bus.pills[0].seq == 0u, "Idle Level 38 putback clean restore & unmount");

    /* 8. Deferred L38 Put-Back during active REC -> completes automatically in ExitMovieRec! */
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_REC]) == 1u, "Re-arm Row 3 for deferred L38 Put-Back");
    mpr_enter = (fs_drv_op_t)(uintptr_t)g_mock_mpr_got[FS_ENTERMOV];
    mpr_exit  = (fs_drv_op_t)(uintptr_t)g_mock_mpr_got[FS_EXITMOV];
    CHECK(mpr_enter('C') == 0 && g_ussd_host_data.rec_in_flight == 1u, "Start REC before deferred L38");
    ussd_putback();
    CHECK(g_ussd_host_data.disarm_pending == 1u &&
          g_ussd_host_data.hooks_installed == 1u &&
          g_ussd_host_data.ssd_mounted == 1u, "L38 during REC sets disarm_pending without ripping drive");
    CHECK(mpr_exit('C') == 0 &&
          g_ussd_host_data.rec_in_flight == 0u &&
          g_ussd_host_data.disarm_pending == 0u &&
          g_ussd_host_data.hooks_installed == 0u &&
          g_ussd_host_data.ssd_rec_active == 0u &&
          g_ussd_host_data.ssd_mounted == 0u, "ExitMovieRec completes deferred L38 disarm & unmount");
    got_exact = 1;
    for (u32 i = 0u; i < USSD_N_MPR_HOOKS; i++) {
        if (g_mock_mpr_got[i] != 0x110000ULL + (u64)i * 0x10ULL) got_exact = 0;
    }
    if (g_mock_app_got[0] != 0x220000ULL || g_mock_app_got[1] != 0x220010ULL) got_exact = 0;
    CHECK(got_exact == 1, "All 19 .got.plt slots restored bit-exact after deferred L38");
}

static void test_wave48_native_host_vbus_activation(void) {
    /* Case A: Bus-powered <900 mA SSD unpowered initially -> Probe activates 0xf20d(2) + StartHost(0),
     * enumerates on tick 3, keeps VBUS+Host ON for Bench/Rec, refuses VBUS cut during busy unmount,
     * and cleanly restores StopHost() + 0xf20d(1) on Safe Eject! */
    reset_mocks();
    memset(&g_mock_probe, 0, sizeof(g_mock_probe));
    g_mock_probe.kmod_mask = USB_SSD_KMOD_ALL_MSC | USB_SSD_KMOD_USB_BEETS;
    fill_healthy_ssd_probe(&g_mock_enum_probe);
    g_mock_enum_after_ticks = 3u;

    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_PROBE]) == 1u, "Case A: Probe activates Host+VBUS & finds SSD");
    CHECK(g_mock_role_seq_n == 1u && g_mock_role_seq[0] == USB_SSD_PORT_ROLE_HOST_SOURCE,
          "Case A: exact polarity ioctl 0xf20d role=2 (Source 5V/900mA)");
    CHECK(g_mock_start_host_cnt == 1u && g_mock_stop_host_cnt == 0u &&
          g_ussd_host_data.vbus_role_changed == 1u && g_ussd_host_data.host_started_by_us == 1u &&
          g_ussd_host_data.host_last_rc == USB_SSD_HOST_ACT_OK &&
          g_mock_sleep_calls == 3u && g_ussd_host_data.probe.blk_found == 1u,
          "Case A: bounded poll exited at tick 3 and kept Host+VBUS active for Bench/Rec");

    /* Bench + Rec proceed immediately without duplicate activation */
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_BENCH]) == 1u &&
          ussd_commit(USSD_ALIASES[USB_SSD_MODE_REC]) == 1u &&
          g_mock_role_seq_n == 1u && g_mock_start_host_cnt == 1u,
          "Case A: Bench & Rec reuse active Host+VBUS with 0 duplicate activations");

    /* Busy Safe Eject MUST NOT cut VBUS or StopHost while exFAT is still mounted! */
    g_mock_unmount_rc = -1;
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_EJECT]) == 0u &&
          g_ussd_host_data.vbus_role_changed == 1u && g_ussd_host_data.host_started_by_us == 1u &&
          g_mock_stop_host_cnt == 0u && g_mock_role_seq_n == 1u,
          "Case A: Busy Safe Eject keeps VBUS+Host ON until unmount succeeds");

    /* Retry Safe Eject succeeds -> StopHost() + ioctl 0xf20d(1) restore stock DRP! */
    g_mock_unmount_rc = 0;
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_EJECT]) == 1u &&
          g_mock_stop_host_cnt == 1u && g_mock_role_seq_n == 2u &&
          g_mock_role_seq[1] == USB_SSD_PORT_ROLE_RESTORE_DRP &&
          g_ussd_host_data.vbus_role_changed == 0u && g_ussd_host_data.host_started_by_us == 0u &&
          strcmp((const char *)g_mock_natv_bus.card.line3, "VBUS & ROLE RESTORED TO STOCK") == 0,
          "Case A: Safe Eject restores StopHost() + 0xf20d role=1 stock DRP");

    /* Case B: No SSD / >900 mA NVMe fails to enumerate -> bounded poll expires, restores StopHost() + role=1! */
    reset_mocks();
    memset(&g_mock_probe, 0, sizeof(g_mock_probe));
    g_mock_probe.kmod_mask = USB_SSD_KMOD_ALL_MSC | USB_SSD_KMOD_USB_BEETS;
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_PROBE]) == 1u, "Case B: Probe completes cleanly on empty port");
    CHECK(g_mock_sleep_calls == USB_SSD_ENUM_MAX_TICKS &&
          g_mock_role_seq_n == 2u &&
          g_mock_role_seq[0] == USB_SSD_PORT_ROLE_HOST_SOURCE &&
          g_mock_role_seq[1] == USB_SSD_PORT_ROLE_RESTORE_DRP &&
          g_mock_start_host_cnt == 1u && g_mock_stop_host_cnt == 1u &&
          g_ussd_host_data.vbus_role_changed == 0u && g_ussd_host_data.host_started_by_us == 0u &&
          strcmp((const char *)g_mock_natv_bus.card.hints, "NEED PD HUB FOR >900MA NVME") == 0,
          "Case B: Empty port restores stock role=1 & StopHost() with 0 stranded VBUS");

    /* Case C: OCP >900 mA hardware trip during enumeration -> restores stock role=1 & shows OCP card! */
    reset_mocks();
    memset(&g_mock_probe, 0, sizeof(g_mock_probe));
    g_mock_probe.kmod_mask = USB_SSD_KMOD_ALL_MSC | USB_SSD_KMOD_USB_BEETS;
    g_mock_ocp_after_vbus = 1;
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_PROBE]) == 1u &&
          g_ussd_host_data.probe.beets_ocp_trip == 1u &&
          g_ussd_host_data.vbus_role_changed == 0u && g_mock_stop_host_cnt == 1u &&
          strcmp((const char *)g_mock_natv_bus.card.line3, "OCP >900MA TRIP! USE PD HUB") == 0,
          "Case C: HW OCP trip restores stock role=1 & reports OCP >900MA guidance");

    /* Case D1: Active PC Gadget detected by read-only pre-check -> 0 buspwr ioctls, 0 PC bounce! */
    reset_mocks();
    memset(&g_mock_probe, 0, sizeof(g_mock_probe));
    g_mock_probe.kmod_mask = USB_SSD_KMOD_ALL_MSC | USB_SSD_KMOD_USB_BEETS;
    g_mock_otg_busy = 1;
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_PROBE]) == 1u &&
          g_mock_role_seq_n == 0u && g_mock_start_host_cnt == 0u &&
          g_mock_sleep_calls == 0u && g_mock_stop_host_cnt == 0u &&
          g_ussd_host_data.vbus_role_changed == 0u &&
          g_ussd_host_data.probe.host_act_state == USB_SSD_HOST_ACT_BUSY &&
          strcmp((const char *)g_mock_natv_bus.card.line3, "USB BUSY * UNPLUG PC FIRST") == 0,
          "Case D1: Read-only OTG pre-check skips buspwr ioctl completely (0 PC Gadget bounce)");

    /* Case D2: Defense-in-depth race (OTG turns busy after pre-check, StartHost=-1) -> immediate role=1 rollback! */
    reset_mocks();
    memset(&g_mock_probe, 0, sizeof(g_mock_probe));
    g_mock_probe.kmod_mask = USB_SSD_KMOD_ALL_MSC | USB_SSD_KMOD_USB_BEETS;
    g_mock_start_host_rc = -1;
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_PROBE]) == 1u &&
          g_mock_role_seq_n == 2u &&
          g_mock_role_seq[0] == USB_SSD_PORT_ROLE_HOST_SOURCE &&
          g_mock_role_seq[1] == USB_SSD_PORT_ROLE_RESTORE_DRP &&
          g_mock_sleep_calls == 0u && g_mock_stop_host_cnt == 0u &&
          g_ussd_host_data.vbus_role_changed == 0u &&
          g_ussd_host_data.probe.host_act_state == USB_SSD_HOST_ACT_BUSY &&
          strcmp((const char *)g_mock_natv_bus.card.line3, "USB BUSY * UNPLUG PC FIRST") == 0,
          "Case D2: Race-condition OTG busy rolls back role=1 immediately");

    /* Case E: Direct Row 2 Bench & Deferred L38 Put-Back with active Host+VBUS */
    reset_mocks();
    memset(&g_mock_probe, 0, sizeof(g_mock_probe));
    g_mock_probe.kmod_mask = USB_SSD_KMOD_ALL_MSC | USB_SSD_KMOD_USB_BEETS;
    fill_healthy_ssd_probe(&g_mock_enum_probe);
    g_mock_enum_after_ticks = 2u;
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_BENCH]) == 1u &&
          g_ussd_host_data.vbus_role_changed == 1u && g_ussd_host_data.host_started_by_us == 1u,
          "Case E: Direct Row 2 Bench auto-activates Host+VBUS & succeeds");
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_REC]) == 1u, "Case E: Row 3 Rec arms");
    fs_drv_op_t mpr_enter = (fs_drv_op_t)(uintptr_t)g_mock_mpr_got[FS_ENTERMOV];
    fs_drv_op_t mpr_exit  = (fs_drv_op_t)(uintptr_t)g_mock_mpr_got[FS_EXITMOV];
    CHECK(mpr_enter('C') == 0 && g_ussd_host_data.rec_in_flight == 1u, "Case E: start REC");
    ussd_putback();
    CHECK(g_ussd_host_data.disarm_pending == 1u &&
          g_ussd_host_data.vbus_role_changed == 1u && g_ussd_host_data.host_started_by_us == 1u &&
          g_mock_stop_host_cnt == 0u,
          "Case E: Deferred L38 during REC NEVER cuts VBUS or StopHost mid-recording");
    CHECK(mpr_exit('C') == 0 &&
          g_ussd_host_data.disarm_pending == 0u &&
          g_ussd_host_data.ssd_mounted == 0u &&
          g_ussd_host_data.vbus_role_changed == 0u &&
          g_ussd_host_data.host_started_by_us == 0u &&
          g_mock_stop_host_cnt == 1u &&
          g_mock_role_seq_n == 2u && g_mock_role_seq[1] == USB_SSD_PORT_ROLE_RESTORE_DRP,
          "Case E: ExitMovieRec completes deferred L38 flush + unmount + StopHost + role=1 restore");

    /* Case F: Fallback PM path (host_list empty -> StartHost returns -2) -> dwc3 PM on/auto + role 2/1! */
    reset_mocks();
    memset(&g_mock_probe, 0, sizeof(g_mock_probe));
    g_mock_probe.kmod_mask = USB_SSD_KMOD_ALL_MSC | USB_SSD_KMOD_USB_BEETS;
    fill_healthy_ssd_probe(&g_mock_enum_probe);
    g_mock_enum_after_ticks = 1u;
    g_mock_start_host_rc = -2;
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_PROBE]) == 1u &&
          g_ussd_host_data.vbus_role_changed == 1u && g_ussd_host_data.dwc3_pm_forced_on == 1u &&
          g_ussd_host_data.host_started_by_us == 0u && g_mock_pm_on_cnt == 1u,
          "Case F: Fallback path sets role=2 + DWC3 PM on");
    CHECK(ussd_commit(USSD_ALIASES[USB_SSD_MODE_OFF]) == 1u &&
          g_ussd_host_data.vbus_role_changed == 0u && g_ussd_host_data.dwc3_pm_forced_on == 0u &&
          g_mock_pm_auto_cnt == 1u && g_mock_stop_host_cnt == 0u &&
          g_mock_role_seq_n == 2u && g_mock_role_seq[1] == USB_SSD_PORT_ROLE_RESTORE_DRP,
          "Case F: Row 0 Off restores DWC3 PM auto + role=1 stock DRP");
}

int main(void) {
    test_path_router();
    test_parsers_and_math();
    test_full_block_lifecycle();
    test_wave48_native_host_vbus_activation();

#if defined(__aarch64__)
    const char *tgt = "AArch64";
#else
    const char *tgt = "Host";
#endif
    printf("TARGET=%s usb_ssd_rec_v1: %d passed, %d failed\n", tgt, g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
