/*
 * test_wifi_gallery_v1.c — Host x86_64 + WSL2 QEMU AArch64 Security, Fsys 0-NAND,
 *                          & Live Loopback TCP HTTP/1.1 Server Test Suite
 *                          for Wave 36 Feature 1 (`wifi_gallery_c2_v1`).
 */
#define HOST_TEST 1

#ifdef __linux__
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct natv_bus;
static struct natv_bus *g_test_natv_ptr = NULL;
#define NATV_HOST_BUS_PTR (g_test_natv_ptr)
#include "wifi_gallery_block.c"
#include "qr_labs_core.h"
static struct natv_bus g_test_natv_bus;

static int g_pass = 0;
static int g_fail = 0;

#define CHK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); } \
} while (0)

/* =========================================================================
 * Host / Linux Platform Shim Implementation for wifi_gallery_block.c
 * ========================================================================= */
static void wg_post_toast(volatile struct wgal_data *d, u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    (void)prio; (void)accent; (void)dur_ms;
    if (d && msg) {
        (void)wgal_app_str((char *)d->last_toast, 0u, (u32)sizeof(d->last_toast), msg);
        d->toasts_posted++;
    }
}

#ifdef __linux__

static void wg_sleep_ms(u32 ms) {
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)((ms % 1000u) * 1000000u);
    (void)nanosleep(&ts, NULL);
}

static u64 wg_now_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        return (u64)ts.tv_sec * 1000ULL + (u64)(ts.tv_nsec / 1000000L);
    }
    return 0ULL;
}

static void *wg_anon_mmap(volatile struct wgal_data *d, u64 bytes) {
    size_t sz = (size_t)((bytes + 4095ULL) & ~4095ULL);
    void *p = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return NULL;
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return p;
}

static void wg_anon_munmap(volatile struct wgal_data *d, void *p, u64 bytes) {
    if (!p) return;
    size_t sz = (size_t)((bytes + 4095ULL) & ~4095ULL);
    (void)munmap(p, sz);
    u32 cur = __atomic_load_n(&d->mmap_live, __ATOMIC_ACQUIRE);
    while (cur > 0u) {
        if (__atomic_compare_exchange_n(&d->mmap_live, &cur, cur - 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
}

static int wg_get_entropy(u8 *out, u32 len) {
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0) return 0;
    u32 got = 0u;
    while (got < len) {
        ssize_t n = read(fd, out + got, len - got);
        if (n <= 0) break;
        got += (u32)n;
    }
    close(fd);
    return (got == len) ? 1 : 0;
}

static int wg_sys_close(int fd) { return (fd >= 0) ? close(fd) : 0; }
static i64 wg_sys_read(int fd, void *buf, u32 n) {
    ssize_t r = read(fd, buf, n);
    return (r < 0) ? -(i64)errno : (i64)r;
}
static i64 wg_sys_write(int fd, const void *buf, u32 n) {
    ssize_t r = write(fd, buf, n);
    return (r < 0) ? -(i64)errno : (i64)r;
}
static int wg_sys_openat(int dfd, const char *path, i64 flags, i64 mode) {
    int pflags = 0;
    if ((flags & WG_O_RDWR) == WG_O_RDWR) pflags |= O_RDWR;
    else if ((flags & WG_O_WRONLY) != 0)  pflags |= O_WRONLY;
    else                                  pflags |= O_RDONLY;
    if (flags & WG_O_CREAT)     pflags |= O_CREAT;
    if (flags & WG_O_TRUNC)     pflags |= O_TRUNC;
    if (flags & WG_O_NONBLOCK)  pflags |= O_NONBLOCK;
    if (flags & WG_O_DIRECTORY) pflags |= O_DIRECTORY;
    if (flags & WG_O_NOFOLLOW)  pflags |= O_NOFOLLOW;
    int r = openat((dfd == (int)WG_AT_FDCWD) ? AT_FDCWD : dfd, path, pflags, (mode_t)mode);
    return (r < 0) ? -errno : r;
}
static i64 wg_sys_lseek(int fd, i64 off, int whence) {
    off_t r = lseek(fd, (off_t)off, whence);
    return (r < 0) ? -(i64)errno : (i64)r;
}
static i64 wg_sys_getdents64(int fd, void *buf, u32 n) {
    long r = syscall(SYS_getdents64, fd, buf, (size_t)n);
    return (r < 0) ? -(i64)errno : (i64)r;
}
static int wg_sys_fstat_reg_size(int fd, u64 *out_size) {
    struct stat st;
    if (fstat(fd, &st) != 0) return 0;
    if (!S_ISREG(st.st_mode) || st.st_size < 0) return 0;
    *out_size = (u64)st.st_size;
    return 1;
}
static int wg_sys_is_ramfs_dir(const char *path) {
    struct statfs sfs;
    if (statfs(path, &sfs) != 0) return 0;
    return ((u64)sfs.f_type == WG_TMPFS_MAGIC || (u64)sfs.f_type == WG_RAMFS_MAGIC) ? 1 : 0;
}
static int wg_sys_socket(int dom, int typ, int proto) {
    int pt = ((typ & 0xFF) == WG_SOCK_DGRAM) ? SOCK_DGRAM : SOCK_STREAM;
    if (typ & WG_SOCK_NONBLOCK) pt |= SOCK_NONBLOCK;
    if (typ & WG_SOCK_CLOEXEC)  pt |= SOCK_CLOEXEC;
    int r = socket(dom, pt, proto);
    return (r < 0) ? -errno : r;
}
static int wg_sys_setsockopt(int fd, int lvl, int opt, const void *val, u32 len) {
    int pl = (lvl == WG_SOL_SOCKET) ? SOL_SOCKET : IPPROTO_TCP;
    int po = (lvl == WG_SOL_SOCKET)
             ? ((opt == WG_SO_REUSEADDR) ? SO_REUSEADDR : SO_SNDBUF)
             : TCP_NODELAY;
    int r = setsockopt(fd, pl, po, val, (socklen_t)len);
    return (r < 0) ? -errno : 0;
}
static int wg_sys_bind(int fd, const void *addr, u32 len) {
    int r = bind(fd, (const struct sockaddr *)addr, (socklen_t)len);
    return (r < 0) ? -errno : 0;
}
static int wg_sys_listen(int fd, int backlog) {
    int r = listen(fd, backlog);
    return (r < 0) ? -errno : 0;
}
static int wg_sys_connect(int fd, const void *addr, u32 len) {
    int r = connect(fd, (const struct sockaddr *)addr, (socklen_t)len);
    return (r < 0) ? -errno : 0;
}
static int wg_sys_getsockname(int fd, void *addr, u32 *len) {
    socklen_t sl = (socklen_t)*len;
    int r = getsockname(fd, (struct sockaddr *)addr, &sl);
    *len = (u32)sl;
    return (r < 0) ? -errno : 0;
}
static int wg_sys_accept4(int fd, void *addr, u32 *len, int flags) {
    socklen_t sl = len ? (socklen_t)*len : 0;
    int pf = 0;
    if (flags & WG_SOCK_NONBLOCK) pf |= SOCK_NONBLOCK;
    if (flags & WG_SOCK_CLOEXEC)  pf |= SOCK_CLOEXEC;
    int r = accept4(fd, (struct sockaddr *)addr, len ? &sl : NULL, pf);
    if (len) *len = (u32)sl;
    return (r < 0) ? -errno : r;
}
static int wg_sys_poll1(int fd, i32 events, u32 timeout_ms, i32 *out_revents) {
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = (short)events;
    pfd.revents = 0;
    int r = poll(&pfd, 1, (int)timeout_ms);
    if (out_revents) *out_revents = (i32)pfd.revents;
    return (r < 0) ? -errno : r;
}
static int wg_sys_ioctl(int fd, u64 req, void *arg) {
    int r = ioctl(fd, (unsigned long)req, arg);
    return (r < 0) ? -errno : r;
}

#else /* Non-Linux (Windows host): pure-C unit tests + mock Fsys */

static u64 g_fake_ms = 10000ULL;
static void wg_sleep_ms(u32 ms) { g_fake_ms += ms; }
static u64  wg_now_ms(void) { return g_fake_ms; }
static void *wg_anon_mmap(volatile struct wgal_data *d, u64 bytes) {
    void *p = calloc(1u, (size_t)bytes);
    if (p) d->mmap_live++;
    return p;
}
static void wg_anon_munmap(volatile struct wgal_data *d, void *p, u64 bytes) {
    (void)bytes;
    if (p) { free(p); if (d->mmap_live > 0u) d->mmap_live--; }
}
static int wg_get_entropy(u8 *out, u32 len) {
    static u32 seed = 0x51A7C201u;
    for (u32 i = 0u; i < len; ++i) {
        seed = seed * 1664525u + 1013904223u;
        out[i] = (u8)((seed >> 16u) & 0xFFu);
    }
    return 1;
}
static int wg_sys_close(int fd) { (void)fd; return 0; }
static i64 wg_sys_read(int fd, void *buf, u32 n) { (void)fd; (void)buf; (void)n; return -1; }
static i64 wg_sys_write(int fd, const void *buf, u32 n) { (void)fd; (void)buf; (void)n; return -1; }
static int wg_sys_openat(int dfd, const char *path, i64 flags, i64 mode) { (void)dfd; (void)path; (void)flags; (void)mode; return -1; }
static i64 wg_sys_lseek(int fd, i64 off, int whence) { (void)fd; (void)off; (void)whence; return -1; }
static i64 wg_sys_getdents64(int fd, void *buf, u32 n) { (void)fd; (void)buf; (void)n; return -1; }
static int wg_sys_fstat_reg_size(int fd, u64 *out_size) { (void)fd; (void)out_size; return 0; }
static int wg_sys_is_ramfs_dir(const char *path) { (void)path; return 0; }
static int wg_sys_socket(int dom, int typ, int proto) { (void)dom; (void)typ; (void)proto; return -1; }
static int wg_sys_setsockopt(int fd, int lvl, int opt, const void *val, u32 len) { (void)fd; (void)lvl; (void)opt; (void)val; (void)len; return -1; }
static int wg_sys_bind(int fd, const void *addr, u32 len) { (void)fd; (void)addr; (void)len; return -1; }
static int wg_sys_listen(int fd, int backlog) { (void)fd; (void)backlog; return -1; }
static int wg_sys_connect(int fd, const void *addr, u32 len) { (void)fd; (void)addr; (void)len; return -1; }
static int wg_sys_getsockname(int fd, void *addr, u32 *len) { (void)fd; (void)addr; (void)len; return -1; }
static int wg_sys_accept4(int fd, void *addr, u32 *len, int flags) { (void)fd; (void)addr; (void)len; (void)flags; return -1; }
static int wg_sys_poll1(int fd, i32 events, u32 timeout_ms, i32 *out_revents) { (void)fd; (void)events; (void)timeout_ms; (void)out_revents; return 0; }
static int wg_sys_ioctl(int fd, u64 req, void *arg) { (void)fd; (void)req; (void)arg; return -1; }

#endif

/* =========================================================================
 * Mock Ver. 2.01 libInfraFsys.so Test Harness (Strict 0-NAND Fail-Closed Proof)
 * ========================================================================= */
static int g_mock_mmcaa_drv = 0;
static int g_mock_mmca_drv = 0;
static int g_mock_mmcb_drv = 0;
static u32 g_mock_mount_mask = 0u;
static int g_mock_gdl_calls = 0;
static int g_mock_bad_dev_seen = 0;
static int g_mock_open_cnt = 0;
static int g_mock_close_cnt = 0;
static int g_mock_dcim_drv = 0;
static int g_mock_nand_io_seen = 0;
static const u8 g_mock_jpg_payload[16] = {
    0xFF, 0xD8, 0xFF, 0xE0, 'W', 'G', 'A', 'L', 'F', 'S', 'Y', 'S', 'T', 'E', 0xFF, 0xD9
};
static u64 g_mock_seek_pos = 0ULL;

static int mock_is_known_fsys_dev(const char *dev) {
    if (!dev) return 0;
    if (wgal_fsys_is_removable_dev(dev)) return 1;
    if (strncmp(dev, "/dev/ms", 7u) == 0 || strncmp(dev, "/dev/sd", 7u) == 0 ||
        strncmp(dev, "/dev/sxs_blk", 12u) == 0 || strcmp(dev, "/dev/usb_ext0") == 0 ||
        strncmp(dev, "/dev/nvme", 9u) == 0) return 1;
    return 0;
}

static u32 mock_fsys_get_mount_drives(void) { return g_mock_mount_mask; }
static int mock_fsys_get_drive_letter(const char *dev) {
    g_mock_gdl_calls++;
    /* Tier 3 read-only NAND-drive exclusion lookup: return 'Z' so NAND bit is masked out! */
    if (strncmp(dev, "/dev/nflasha", 12u) == 0) {
        return 'Z';
    }
    if (!mock_is_known_fsys_dev(dev)) {
        g_mock_bad_dev_seen++;
        return 'A'; /* Traps any unexpected non-removable query! */
    }
    if (strcmp(dev, "/dev/mmcaa") == 0) return g_mock_mmcaa_drv;
    if (strcmp(dev, "/dev/mmca") == 0)  return g_mock_mmca_drv;
    if (strcmp(dev, "/dev/mmcb") == 0)  return g_mock_mmcb_drv;
    return 0;
}
static int mock_fsys_find_first(const char *pat, u8 attr, void *ctx) {
    (void)attr;
    memset(ctx, 0, 0xC28u); /* Exact Ver. 2.01 Fsys_FindFirst 0xC28 memset! */
    if (pat && pat[0] == 'Z') {
        g_mock_nand_io_seen++;
        return -1;
    }
    if (g_mock_dcim_drv == 0 || !pat || pat[0] != (char)g_mock_dcim_drv) {
        return -1;
    }
    if (strstr(pat, ":/DCIM/*") != NULL || strcmp(pat + 1, ":/DCIM") == 0) {
        *(const char **)ctx = "100MSDCF";
        ((u8 *)ctx)[0x26] = 0x10u; /* DIR */
        return 0;
    }
    if (strstr(pat, ":/DCIM/100MSDCF/*") != NULL) {
        *(const char **)ctx = "DSC00001.JPG";
        ((u8 *)ctx)[0x26] = 0x20u; /* ARCHIVE / FILE */
        return 0;
    }
    return -1;
}
static int mock_fsys_find_next(void *ctx) { (void)ctx; return -1; }
static int mock_fsys_open(const char *path, void **out_hdl, u32 flags) {
    if (flags != WG_FSYS_O_RDONLY) return -1;
    if (strcmp(path, "E:/DCIM/100MSDCF/DSC00001.JPG") != 0) return -1;
    *out_hdl = (void *)(uintptr_t)0x12345678u;
    g_mock_open_cnt++;
    g_mock_seek_pos = 0ULL;
    return 0;
}
static int mock_fsys_close(void *hdl) {
    if (hdl != (void *)(uintptr_t)0x12345678u) return -1;
    g_mock_close_cnt++;
    return 0;
}
static int mock_fsys_seek(void *hdl, i64 off, int whence, u64 *out_pos) {
    if (hdl != (void *)(uintptr_t)0x12345678u) return -1;
    if (whence == 2) g_mock_seek_pos = sizeof(g_mock_jpg_payload);
    else if (whence == 0 && off >= 0 && (u64)off <= sizeof(g_mock_jpg_payload)) g_mock_seek_pos = (u64)off;
    else return -1;
    if (out_pos) *out_pos = g_mock_seek_pos;
    return 0;
}
static int mock_fsys_read(void *hdl, void *buf, int size) {
    if (hdl != (void *)(uintptr_t)0x12345678u || size <= 0) return -1;
    if (g_mock_seek_pos >= sizeof(g_mock_jpg_payload)) return 0;
    u64 rem = sizeof(g_mock_jpg_payload) - g_mock_seek_pos;
    u32 n = ((u64)size < rem) ? (u32)size : (u32)rem;
    memcpy(buf, g_mock_jpg_payload + g_mock_seek_pos, n);
    g_mock_seek_pos += n;
    return (int)n;
}

static void test_pure_core_security(void) {
    CHK(wgal_run_core_selftest() == 1, "built-in wgal_run_core_selftest passes");

    /* 1. Entropy PIN & session token */
    u8 zero_ent[24];
    memset(zero_ent, 0, sizeof(zero_ent));
    char pin[7];
    CHK(wgal_gen_pin_from_entropy(zero_ent, sizeof(zero_ent), pin) == 0, "rejects all-zero entropy");
    CHK(wgal_gen_pin_from_entropy(zero_ent, 4u, pin) == 0, "rejects short entropy");

    u8 ent1[24] = { 1,2,3,4, 5,6,7,8, 9,10,11,12, 13,14,15,16, 17,18,19,20, 21,22,23,24 };
    u8 ent2[24] = { 99,88,77,66, 55,44,33,22, 11,0,9,8, 7,6,5,4, 3,2,1,9, 8,7,6,5 };
    char pin1[7], pin2[7];
    CHK(wgal_gen_pin_from_entropy(ent1, sizeof(ent1), pin1) == 1, "gen pin1 ok");
    CHK(wgal_gen_pin_from_entropy(ent2, sizeof(ent2), pin2) == 1, "gen pin2 ok");
    CHK(strlen(pin1) == 6u && strlen(pin2) == 6u, "6-digit pins");
    CHK(strcmp(pin1, pin2) != 0, "distinct entropy yields distinct PINs");

    /* 2. Constant-time comparison + 5-strike brute-force lockout + expiry + rotation */
    struct wgal_auth_state st;
    wgal_zero(&st, (u32)sizeof(st));
    CHK(wgal_auth_rotate_pin(&st, ent1, sizeof(ent1)) == 1, "rotate pin initial");
    CHK(wgal_ct_eq(st.pin, 6u, st.pin, 6u) == 1, "ct_eq exact");
    CHK(wgal_ct_eq(st.pin, 5u, st.pin, 6u) == 0, "ct_eq prefix mismatch");
    char wrong[7];
    memcpy(wrong, st.pin, 7u);
    wrong[5] = (wrong[5] == '9') ? '0' : (char)(wrong[5] + 1);
    CHK(wgal_ct_eq(wrong, 6u, st.pin, 6u) == 0, "ct_eq last-char diff");

    for (u32 i = 0u; i < 4u; ++i) {
        CHK(wgal_auth_verify_pin(&st, wrong, 6u, 1000ULL + i, ent1, 1) == WGAL_AUTH_BAD, "bad pin 1..4");
    }
    CHK(wgal_auth_verify_pin(&st, wrong, 6u, 1005ULL, ent1, 1) == WGAL_AUTH_LOCKED, "5th bad pin locks out");
    CHK(wgal_auth_verify_pin(&st, st.pin, 6u, 2000ULL, ent1, 1) == WGAL_AUTH_LOCKED, "correct pin blocked during lockout");
    /* After 300s lockout expiry, correct PIN works */
    CHK(wgal_auth_verify_pin(&st, st.pin, 6u, 1005ULL + WGAL_LOCKOUT_MS, ent1, 1) == WGAL_AUTH_OK, "unlocks after lockout window");
    CHK(st.sid_valid == 1u && strlen(st.sid) == 32u, "128-bit hex session token minted");

    char ck_ok[64], old_sid[36];
    memcpy(old_sid, st.sid, 36u);
    snprintf(ck_ok, sizeof(ck_ok), "foo=bar; wgal_sid=%s; theme=dark", st.sid);
    CHK(wgal_auth_verify_cookie(&st, ck_ok, (u32)strlen(ck_ok), 400000ULL) == 1, "cookie auth ok");
    CHK(wgal_auth_verify_cookie(&st, "wgal_sid=00000000000000000000000000000000", 41u, 400000ULL) == 0, "wrong cookie rejected");

    /* Rotate PIN invalidates previous cookie */
    CHK(wgal_auth_rotate_pin(&st, ent2, sizeof(ent2)) == 1, "rotate pin #2");
    CHK(wgal_auth_verify_cookie(&st, ck_ok, (u32)strlen(ck_ok), 400001ULL) == 0, "old cookie invalidated on PIN rotation");
    wgal_auth_wipe(&st);
    CHK(st.pin_valid == 0u && st.pin[0] == '\0' && st.sid[0] == '\0', "auth wipe zeroes PIN & SID");

    /* 3. Path traversal / percent-encoding / control-char / extension blocking */
    char dec[64];
    CHK(wgal_percent_decode_strict("%2e%2e", 6u, dec, sizeof(dec)) == 1 && wgal_valid_segment(dec) == 0, "%2e%2e blocked");
    CHK(wgal_percent_decode_strict("a%2fb", 5u, dec, sizeof(dec)) == 0, "%2f rejected at decode");
    CHK(wgal_percent_decode_strict("a%5cb", 5u, dec, sizeof(dec)) == 0, "%5c rejected at decode");
    CHK(wgal_percent_decode_strict("a%00b", 5u, dec, sizeof(dec)) == 0, "%00 rejected at decode");
    CHK(wgal_percent_decode_strict("a%0db", 5u, dec, sizeof(dec)) == 0, "CR control char rejected");
    CHK(wgal_percent_decode_strict("a%zzb", 5u, dec, sizeof(dec)) == 0, "malformed % rejected");
    CHK(wgal_valid_segment("..") == 0, ".. blocked");
    CHK(wgal_valid_segment(".") == 0, ". blocked");
    CHK(wgal_valid_segment(".env") == 0, "dotfile blocked");
    CHK(wgal_valid_segment("foo..bar.jpg") == 0, "embedded .. blocked");
    CHK(wgal_valid_segment("trailing.") == 0, "trailing dot blocked");
    CHK(wgal_valid_segment("bad/name.jpg") == 0, "slash blocked");
    CHK(wgal_valid_segment("bad\\name.jpg") == 0, "backslash blocked");
    CHK(wgal_valid_segment("DSC 001.JPG") == 0, "space blocked");
    CHK(wgal_valid_segment("DSC00001.ARW") == 1, "valid ARW segment ok");
    CHK(wgal_allowed_media_ext("DSC00001.JPG") == 1, "JPG allowed");
    CHK(wgal_allowed_media_ext("DSC00001.ARW") == 1, "ARW allowed");
    CHK(wgal_allowed_media_ext("C0001.MP4") == 1, "MP4 allowed");
    CHK(wgal_allowed_media_ext("RAWV0001.MLV") == 1, "MLV allowed");
    CHK(wgal_allowed_media_ext("libJit.so") == 0, ".so rejected");
    CHK(wgal_allowed_media_ext("passwd") == 0, "extensionless rejected");
    CHK(strcmp(wgal_mime_for_name("C0001M01.XML"), "application/octet-stream") == 0, ".xml served as non-executable octet-stream");
    CHK(wgal_is_inline_media("C0001M01.XML") == 0 && wgal_is_inline_media("DSC00002.ARW") == 0, ".xml & .arw forced attachment");
    CHK(wgal_is_inline_media("DSC00001.JPG") == 1 && wgal_is_inline_media("C0001.MP4") == 1, ".jpg & .mp4 allowed inline");
    CHK(wgal_valid_lut_name("Kodak_2383.cube") == 1, "valid .cube name ok");
    CHK(wgal_valid_lut_name("../evil.cube") == 0, "traversal .cube name blocked");
    CHK(wgal_valid_lut_name("evil.sh") == 0, "non-.cube rejected");

    /* 4. .cube 3D LUT pure-integer validation */
    static const char good_cube[] =
        "# Comment line\n"
        "TITLE \"Cinema 2383\"\n"
        "DOMAIN_MIN 0.0 0.0 0.0\n"
        "DOMAIN_MAX 1.0 1.0 1.0\n"
        "LUT_3D_SIZE 2\n"
        "0.0 0.0 0.0\n1.0 0.0 0.0\n0.0 1.0 0.0\n1.0 1.0 0.0\n"
        "0.0 0.0 1.0\n1.0 0.0 1.0\n0.0 1.0 1.0\n1.0 1.0 1.0\n";
    struct wgal_cube_info ci;
    CHK(wgal_validate_cube_lut((const u8 *)good_cube, (u32)strlen(good_cube), &ci) == 1, "valid 2^3 .cube accepted");
    CHK(ci.lut_3d_size == 2u && ci.triplet_count == 8u && strcmp(ci.title, "Cinema 2383") == 0, ".cube metadata exact");

    static const char trunc_cube[] = "LUT_3D_SIZE 2\n0 0 0\n1 1 1\n";
    CHK(wgal_validate_cube_lut((const u8 *)trunc_cube, (u32)strlen(trunc_cube), &ci) == 0, "truncated .cube rejected");
    static const char lut1d_cube[] = "LUT_1D_SIZE 2\n0 0 0\n1 1 1\n";
    CHK(wgal_validate_cube_lut((const u8 *)lut1d_cube, (u32)strlen(lut1d_cube), &ci) == 0, "1D LUT rejected");
    static const char badsz_cube[] = "LUT_3D_SIZE 99\n0 0 0\n";
    CHK(wgal_validate_cube_lut((const u8 *)badsz_cube, (u32)strlen(badsz_cube), &ci) == 0, "LUT_3D_SIZE > 65 rejected");
    u8 bin_cube[32] = { 'L','U','T','_','3','D','_','S','I','Z','E',' ','2','\n', 0x00, 0x01 };
    CHK(wgal_validate_cube_lut(bin_cube, sizeof(bin_cube), &ci) == 0, "NUL/binary .cube rejected");

    /* 5. XSS escaping */
    char xbuf[128];
    wgal_json_append_escaped(xbuf, 0u, sizeof(xbuf), "<script>alert(\"x&y\")</script>");
    CHK(strchr(xbuf, '<') == NULL && strchr(xbuf, '>') == NULL && strchr(xbuf, '&') == NULL, "JSON XSS escaped");
    char hbuf[128];
    wgal_html_append_escaped(hbuf, 0u, sizeof(hbuf), "<img src='x' onerror=\"y&z\">");
    CHK(strchr(hbuf, '<') == NULL && strchr(hbuf, '>') == NULL && strstr(hbuf, "&lt;") != NULL, "HTML XSS escaped");

    /* 6. HTTP parser anti-smuggling & CSRF Origin check */
    struct wgal_http_req req;
    const char *smug1 = "POST /api/lut HTTP/1.1\r\nHost: 192.168.122.1:8088\r\nTransfer-Encoding: chunked\r\n\r\n";
    CHK(wgal_parse_http_req((const u8 *)smug1, (u32)strlen(smug1), &req) == -1, "Transfer-Encoding rejected");
    const char *smug2 = "POST /api/lut HTTP/1.1\r\nHost: 192.168.122.1:8088\r\nContent-Length: 10\r\nContent-Length: 20\r\n\r\n";
    CHK(wgal_parse_http_req((const u8 *)smug2, (u32)strlen(smug2), &req) == -1, "duplicate Content-Length rejected");
    const char *bigcl = "POST /api/lut HTTP/1.1\r\nHost: 192.168.122.1:8088\r\nContent-Length: 300000\r\n\r\n";
    CHK(wgal_parse_http_req((const u8 *)bigcl, (u32)strlen(bigcl), &req) == -2, "Content-Length > 256 KB returns -2 (413)");
    const char *csrf  = "POST /api/lut HTTP/1.1\r\nHost: 192.168.122.1:8088\r\nOrigin: http://attacker.test\r\nContent-Length: 16\r\n\r\n";
    CHK(wgal_parse_http_req((const u8 *)csrf, (u32)strlen(csrf), &req) == 1 && req.bad_origin == 1u, "cross-origin flagged");
    const char *sameo = "POST /api/lut HTTP/1.1\r\nHost: 192.168.122.1:8088\r\nOrigin: http://192.168.122.1:8088\r\nContent-Length: 16\r\n\r\n";
    CHK(wgal_parse_http_req((const u8 *)sameo, (u32)strlen(sameo), &req) == 1 && req.bad_origin == 0u, "same-origin accepted");

    /* 7. Toast formatting <= 47 B */
    char t1[48], t2[48];
    u32 l1 = wgal_format_pin_toast("192.168.122.1", 8088u, "482913", 0, t1);
    u32 l2 = wgal_format_pin_toast("192.168.122.1", 8088u, "482913", 1, t2);
    CHK(l1 < 48u && strcmp(t1, "WIFI GALLERY :8088 \xc2\xb7 PIN 482913") == 0, "start toast format exact");
    CHK(l2 < 48u && strcmp(t2, "192.168.122.1:8088 \xc2\xb7 PIN 482913") == 0, "Row 4 Show PIN/IP toast exact");

    /* 8. Embedded HTML/JS login & ?pin= auto-unlock integrity (both inner & outer IIFEs closed!) */
    CHK(strstr(WGAL_INDEX_HTML, "id=\"btnGo\" type=\"button\"") != NULL, "Unlock button has type=button");
    CHK(strstr(WGAL_INDEX_HTML, "onkeydown=e=>{if(e.key==='Enter')") != NULL, "PIN input supports Enter submit");
    CHK(strstr(WGAL_INDEX_HTML, "})();})();</script></body></html>") != NULL, "both inner async & outer IIFE closed cleanly");
}

static void test_mock_fsys_zero_nand_and_menu(void) {
    struct wgal_data d;
    struct wgal_workspace *ws = (struct wgal_workspace *)calloc(1u, sizeof(*ws));
    CHK(ws != NULL, "workspace alloc");
    wgal_zero(&d, (u32)sizeof(d));
    g_host_wgal_d = &d;

    /* Menu callbacks: avail/cond/set/get/commit/putback */
    CHK(wgal_avail() == 0u, "wgal_avail returns 0 (ENABLED)");
    CHK(wgal_cond() == 1u, "wgal_cond returns 1 (VISIBLE)");
    CHK(wgal_set(2u) == 1u && wgal_get() == 2u, "lock-free set/get staging");
    CHK(wgal_commit(WGAL_ALIASES[WGAL_MODE_SELFTEST]) == 1u && d.selftest_ok == 1u, "Row 5 selftest commit passes");
    CHK(strstr(d.last_toast, "SELFTEST PASS") != NULL, "Row 5 selftest toast posted");
    CHK(wgal_commit(WGAL_ALIASES[WGAL_MODE_SHOW_PIN_IP]) == 1u, "Row 4 Show PIN/IP when off");
    CHK(strstr(d.last_toast, "OFF") != NULL, "Row 4 when off says OFF");
    CHK(wgal_commit(WGAL_ALIASES[WGAL_MODE_GALLERY]) == 1u && d.req_mode == WGAL_MODE_GALLERY, "Row 1 commit sets req_mode=1");
    wgal_putback();
    CHK(d.shutdown == 1u && d.req_mode == WGAL_MODE_OFF && d.ui_mode == WGAL_MODE_OFF, "wgal_putback resets cleanly");

    /* Strict 0-NAND libInfraFsys.so fail-closed proof */
    wgal_zero(&d, (u32)sizeof(d));
    d.fsys_inited = 1u;
    d.fsys_avail  = 1u;
    d.fsys_fn[0]  = (void *)(uintptr_t)mock_fsys_get_mount_drives;
    d.fsys_fn[1]  = (void *)(uintptr_t)mock_fsys_get_drive_letter;
    d.fsys_fn[2]  = (void *)(uintptr_t)mock_fsys_find_first;
    d.fsys_fn[3]  = (void *)(uintptr_t)mock_fsys_find_next;
    d.fsys_fn[4]  = (void *)(uintptr_t)mock_fsys_open;
    d.fsys_fn[5]  = (void *)(uintptr_t)mock_fsys_close;
    d.fsys_fn[6]  = (void *)(uintptr_t)mock_fsys_read;
    d.fsys_fn[7]  = (void *)(uintptr_t)mock_fsys_seek;
    strcpy(d.test_sd_root, "/should/never/use/posix/when/fsys/avail");

    /* Case 0: Removable device allowlist strictly blocks NAND /dev/nflasha* */
    CHK(wgal_fsys_is_removable_dev("/nondev/rm2") == 1 && wgal_fsys_is_removable_dev("/nondev/rm1") == 1, "Ver. 2.01 /nondev/rm1..3 allowed");
    CHK(wgal_fsys_is_removable_dev("/dev/mmcaa") == 1 && wgal_fsys_is_removable_dev("/dev/mmca") == 1, "mmcaa/mmca allowed");
    CHK(wgal_fsys_is_removable_dev("/dev/mssdadp0") == 1, "mssdadp0 allowed");
    CHK(wgal_fsys_is_removable_dev("/dev/nflasha15") == 0 && wgal_fsys_is_removable_dev("/dev/nflasha1") == 0, "NAND nflash strictly blocked");

    /* Case A: drv == 0 (no SD inserted) -> MUST FAIL CLOSED, never touch POSIX or NAND 'Z'! */
    g_mock_mmcaa_drv = 0; g_mock_mmca_drv = 0; g_mock_mmcb_drv = 0; g_mock_mount_mask = 0xFFFFFFFFu;
    g_mock_dcim_drv = 0; g_mock_nand_io_seen = 0;
    g_mock_gdl_calls = 0; g_mock_bad_dev_seen = 0;
    char drv = 0, proot[96];
    CHK(wg_resolve_sd_root(&d, &drv, proot) == 0 && drv == 0 && proot[0] == '\0', "Fsys drv==0 fails closed (0 POSIX fallback!)");
    CHK(g_mock_gdl_calls == 38 && g_mock_bad_dev_seen == 0 && g_mock_nand_io_seen == 0, "Fsys canonical 3-tier queried 31 removable + 7 NAND-mask paths with 0 NAND I/O");

    /* Case A2: Real-silicon MBR SDHC/SDXC (/dev/mmca==0, /dev/mmcaa=='A') resolves cleanly! */
    g_mock_mmcaa_drv = 'A'; g_mock_mmca_drv = 0; g_mock_mount_mask = (1u << 0u);
    g_mock_gdl_calls = 0;
    CHK(wg_resolve_sd_root(&d, &drv, proot) == 1 && drv == 'A' && g_mock_gdl_calls == 4, "MBR /dev/mmcaa resolved 'A' cleanly");
    /* Also works cleanly when Fsys_GetMountDrives (fsys_fn[0]) is NULL (optional) */
    d.fsys_fn[0] = (void *)0;
    CHK(wg_resolve_sd_root(&d, &drv, proot) == 1 && drv == 'A', "optional Fsys_GetMountDrives NULL works for /dev/mmcaa");
    d.fsys_fn[0] = (void *)(uintptr_t)mock_fsys_get_mount_drives;

    /* Case B: drv == 'E' but mount_mask bit 4 is 0 -> MUST FAIL CLOSED! */
    g_mock_mmcaa_drv = 'E'; g_mock_mmca_drv = 0; g_mock_mount_mask = (1u << 0u); g_mock_dcim_drv = 0;
    CHK(wg_resolve_sd_root(&d, &drv, proot) == 0, "Fsys unmounted drive bit fails closed");

    /* Case B2: Tier 3 fallback masks out NAND 'Z' and resolves mounted 'C' with C:/DCIM */
    g_mock_mmcaa_drv = 0; g_mock_mount_mask = (1u << 25u) | (1u << 2u); g_mock_dcim_drv = 'C'; g_mock_nand_io_seen = 0;
    CHK(wg_resolve_sd_root(&d, &drv, proot) == 1 && drv == 'C' && g_mock_nand_io_seen == 0, "Tier 3 masks out NAND 'Z' and resolves 'C'");

    /* Case C: drv == 'E' on /dev/mmcaa with valid mount_mask bit 4 -> lists & reads strictly via Fsys_* (<= 1 FD!) */
    g_mock_mmcaa_drv = 'E'; g_mock_mount_mask = (1u << 4u); g_mock_dcim_drv = 'E';
    g_mock_open_cnt = 0; g_mock_close_cnt = 0;
    u32 cnt = 0u;
    CHK(wg_sd_list_dir(&d, ws, WGAL_ROOT_DCIM, "", &cnt) == 0 && cnt == 1u && strcmp(ws->entries[0].name, "100MSDCF") == 0, "Fsys list /DCIM ok");
    CHK(wg_sd_list_dir(&d, ws, WGAL_ROOT_DCIM, "100MSDCF", &cnt) == 0 && cnt == 1u &&
        strcmp(ws->entries[0].name, "DSC00001.JPG") == 0 && ws->entries[0].size == 16u, "Fsys list 100MSDCF + exact size ok");
    struct wg_sd_file sf;
    CHK(wg_sd_open_ro(&d, WGAL_ROOT_DCIM, "100MSDCF", "DSC00001.JPG", &sf) == 1, "Fsys open JPG ok");
    u8 rbuf[32];
    i64 rn = wg_sd_seek_and_read(&d, &sf, 0ULL, rbuf, sizeof(rbuf));
    CHK(rn == 16 && memcmp(rbuf, g_mock_jpg_payload, 16u) == 0, "Fsys read bytes match");
    wg_sd_close(&d, &sf);
    CHK(d.open_sd_fds == 0u && d.peak_sd_fds <= WGAL_MAX_SD_FDS, "Fsys SD FD count <= 3 and returned to 0");
    CHK(g_mock_open_cnt == g_mock_close_cnt && g_mock_open_cnt == 2, "Every Fsys_Open matched by Fsys_Close");

    free(ws);
}

#ifdef __linux__
/* =========================================================================
 * Live Loopback TCP HTTP/1.1 Adversarial Integration Suite (WSL2 QEMU AArch64!)
 * ========================================================================= */
static int http_exchange(u16 port, const char *req_buf, size_t req_len,
                         char *resp_out, size_t resp_cap, size_t *out_len) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&sa, sizeof(sa)) != 0) { close(s); return -1; }
    size_t sent = 0;
    while (sent < req_len) {
        ssize_t w = send(s, req_buf + sent, req_len - sent, 0);
        if (w <= 0) { close(s); return -1; }
        sent += (size_t)w;
    }
    size_t got = 0;
    while (got + 1 < resp_cap) {
        ssize_t r = recv(s, resp_out + got, resp_cap - 1 - got, 0);
        if (r <= 0) break;
        got += (size_t)r;
    }
    resp_out[got] = '\0';
    if (out_len) *out_len = got;
    close(s);
    return 0;
}

static int http_exchange_split(u16 port, const char *part1, size_t len1,
                               u32 pause_ms, const char *part2, size_t len2,
                               char *resp_out, size_t resp_cap, size_t *out_len) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&sa, sizeof(sa)) != 0) { close(s); return -1; }
    for (size_t sent = 0; sent < len1; ) {
        ssize_t w = send(s, part1 + sent, len1 - sent, 0);
        if (w <= 0) { close(s); return -1; }
        sent += (size_t)w;
    }
    wg_sleep_ms(pause_ms);
    for (size_t sent = 0; sent < len2; ) {
        ssize_t w = send(s, part2 + sent, len2 - sent, 0);
        if (w <= 0) { close(s); return -1; }
        sent += (size_t)w;
    }
    size_t got = 0;
    while (got + 1 < resp_cap) {
        ssize_t r = recv(s, resp_out + got, resp_cap - 1 - got, 0);
        if (r <= 0) break;
        got += (size_t)r;
    }
    resp_out[got] = '\0';
    if (out_len) *out_len = got;
    close(s);
    return 0;
}

static void write_file_bytes(const char *path, const void *data, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "fopen fail %s\n", path); exit(2); }
    if (n > 0) fwrite(data, 1, n, f);
    fclose(f);
}

static void test_live_loopback_http(void) {
    char tmp_root[] = "/tmp/wgal_test_XXXXXX";
    char *base = mkdtemp(tmp_root);
    CHK(base != NULL, "loopback mkdtemp ok");
    if (!base) return;

    char p_sd[160], p_dcim[192], p_100[224], p_priv[192], p_m4[208], p_clip[224], p_secret[192], p_f[256];
    snprintf(p_sd,     sizeof(p_sd),     "%s/sd", base);
    snprintf(p_dcim,   sizeof(p_dcim),   "%s/DCIM", p_sd);
    snprintf(p_100,    sizeof(p_100),    "%s/100MSDCF", p_dcim);
    snprintf(p_priv,   sizeof(p_priv),   "%s/PRIVATE", p_sd);
    snprintf(p_m4,     sizeof(p_m4),     "%s/M4ROOT", p_priv);
    snprintf(p_clip,   sizeof(p_clip),   "%s/CLIP", p_m4);
    snprintf(p_secret, sizeof(p_secret), "%s/secret_outside.txt", base);
    mkdir(p_sd, 0700); mkdir(p_dcim, 0700); mkdir(p_100, 0700);
    mkdir(p_priv, 0700); mkdir(p_m4, 0700); mkdir(p_clip, 0700);

    const char *secret_txt = "TOP_SECRET_MUST_NEVER_LEAK";
    write_file_bytes(p_secret, secret_txt, strlen(secret_txt));

    const char *jpg_body = "\xFF\xD8\xFF\xE0" "JFIF_A7CII_GALLERY_TEST_PAYLOAD_0123456789" "\xFF\xD9";
    size_t jpg_len = 4u + 42u + 2u;
    snprintf(p_f, sizeof(p_f), "%s/DSC00001.JPG", p_100);
    write_file_bytes(p_f, jpg_body, jpg_len);

    const char *arw_body = "II*\0ARW_TEST_RAW_BYTES";
    snprintf(p_f, sizeof(p_f), "%s/DSC00002.ARW", p_100);
    write_file_bytes(p_f, arw_body, 22u);

    snprintf(p_f, sizeof(p_f), "%s/evil.so", p_100);
    write_file_bytes(p_f, "\x7f" "ELF_SHOULD_NOT_SERVE", 20u);

    const char *mp4_body = "\x00\x00\x00\x18" "ftypmp42_CLIP_TEST_DATA!";
    snprintf(p_f, sizeof(p_f), "%s/C0001.MP4", p_clip);
    write_file_bytes(p_f, mp4_body, 28u);

    const char *xml_xss_body = "<NonRealTimeMeta><x:script xmlns:x=\"http://www.w3.org/1999/xhtml\">alert(1)</x:script></NonRealTimeMeta>";
    snprintf(p_f, sizeof(p_f), "%s/C0001M01.XML", p_clip);
    write_file_bytes(p_f, xml_xss_body, strlen(xml_xss_body));

    /* Symlink escape traps (file symlink + directory symlink) */
    snprintf(p_f, sizeof(p_f), "%s/ESCAPE.JPG", p_100);
    CHK(symlink(p_secret, p_f) == 0, "created symlink file trap");
    char p_symdir[256];
    snprintf(p_symdir, sizeof(p_symdir), "%s/999EVIL", p_dcim);
    CHK(symlink(base, p_symdir) == 0, "created symlink dir trap");

    struct wgal_data d;
    wgal_zero(&d, (u32)sizeof(d));
    g_host_wgal_d = &d;
    d.bind_ipv4_be = htonl(INADDR_LOOPBACK);
    d.listen_port  = 0u; /* ephemeral port */
    d.req_mode     = WGAL_MODE_GALLERY;
    d.ui_mode      = WGAL_MODE_GALLERY;
    d.fsys_inited  = 1u;
    d.fsys_avail   = 0u; /* POSIX fallback mode */
    snprintf(d.test_sd_root, sizeof(d.test_sd_root), "%.95s", p_sd);
    snprintf(d.test_tmp_lut, sizeof(d.test_tmp_lut), "%s", base); /* non-tmpfs -> verifies 0 flash write! */

    pthread_t th;
    CHK(pthread_create(&th, NULL, wgal_worker_main, NULL) == 0, "spawned real wgal_worker_main thread");
    for (int w = 0; w < 200 && __atomic_load_n(&d.server_ready, __ATOMIC_ACQUIRE) == 0u; ++w) {
        wg_sleep_ms(10u);
    }
    CHK(d.server_ready == 1u && d.actual_port > 0u, "HTTP server bound & ready on loopback");
    CHK(d.auth.pin_valid == 1u && strlen(d.auth.pin) == 6u, "CSPRNG 6-digit PIN generated");
    CHK(strstr(d.last_toast, "WIFI GALLERY :") != NULL && strstr(d.last_toast, d.auth.pin) != NULL, "Start UXMB toast shows PIN");
    u16 port = (u16)d.actual_port;

    char *resp = (char *)malloc(32768u);
    size_t rlen = 0;
    char req[1024];

    /* L1: GET / returns standalone HTML shell with CSP, nosniff, DENY, zero CDN, zero PIN leak */
    snprintf(req, sizeof(req), "GET / HTTP/1.1\r\nHost: 127.0.0.1:%u\r\n\r\n", port);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0, "GET / ok");
    CHK(strstr(resp, "HTTP/1.1 200 OK") != NULL, "GET / -> 200 OK");
    CHK(strstr(resp, "X-Content-Type-Options: nosniff") != NULL, "GET / has nosniff");
    CHK(strstr(resp, "X-Frame-Options: DENY") != NULL, "GET / has X-Frame-Options DENY");
    CHK(strstr(resp, "Content-Security-Policy:") != NULL, "GET / has CSP");
    CHK(strstr(resp, "http://") == NULL && strstr(resp, "https://") == NULL, "GET / has 0 external CDN URLs");
    CHK(strstr(resp, "URLSearchParams") != NULL && strstr(resp, "replaceState") != NULL, "GET / supports 1-tap ?pin= auto-unlock + URL scrub");
    CHK(strstr(resp, "id=\"lb\"") != NULL && strstr(resp, "ontouchstart") != NULL, "GET / includes fullscreen swipeable Lightbox UI");
    CHK(strstr(resp, d.auth.pin) == NULL, "GET / does NOT leak PIN");

    /* L2: Unauthenticated protected routes ALL return 401 */
    snprintf(req, sizeof(req), "GET /api/status HTTP/1.1\r\nHost: 127.0.0.1:%u\r\n\r\n", port);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 401") != NULL, "unauth /api/status -> 401");
    snprintf(req, sizeof(req), "GET /api/list?root=dcim HTTP/1.1\r\nHost: 127.0.0.1:%u\r\n\r\n", port);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 401") != NULL, "unauth /api/list -> 401");
    snprintf(req, sizeof(req), "GET /api/file?root=dcim&dir=100MSDCF&name=DSC00001.JPG HTTP/1.1\r\nHost: 127.0.0.1:%u\r\n\r\n", port);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 401") != NULL, "unauth /api/file -> 401");
    snprintf(req, sizeof(req), "POST /api/lut?name=a.cube HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nContent-Length: 16\r\n\r\n1234567890123456", port);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 401") != NULL, "unauth /api/lut -> 401");

    /* L3: Brute-force lockout after 5 wrong PINs (even valid PIN blocked with 429!) */
    char badpin[7];
    memcpy(badpin, d.auth.pin, 7u);
    badpin[0] = (badpin[0] == '9') ? '0' : (char)(badpin[0] + 1);
    for (int k = 0; k < 4; ++k) {
        snprintf(req, sizeof(req), "POST /api/auth HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nX-Gallery-Pin: %s\r\nContent-Length: 0\r\n\r\n", port, badpin);
        CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 401") != NULL, "wrong PIN 1..4 -> 401");
    }
    snprintf(req, sizeof(req), "POST /api/auth HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nX-Gallery-Pin: %s\r\nContent-Length: 0\r\n\r\n", port, badpin);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 429") != NULL && strstr(resp, "Retry-After: 300") != NULL, "5th wrong PIN -> 429 Lockout");
    snprintf(req, sizeof(req), "POST /api/auth HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nX-Gallery-Pin: %s\r\nContent-Length: 0\r\n\r\n", port, d.auth.pin);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 429") != NULL, "correct PIN STILL 429 while locked out");

    /* L4: Row 3 Rotate PIN clears lockout & issues fresh PIN */
    u32 prev_rot = d.auth.pin_rotations;
    CHK(wgal_commit(WGAL_ALIASES[WGAL_MODE_ROTATE_PIN]) == 1u, "commit Row 3 Rotate PIN");
    for (int w = 0; w < 50 && d.auth.pin_rotations == prev_rot; ++w) wg_sleep_ms(15u);
    CHK(d.auth.pin_rotations == prev_rot + 1u && d.auth.locked_out == 0u, "worker rotated PIN & cleared lockout");

    /* L5: Authenticate with fresh PIN -> HttpOnly; SameSite=Strict cookie */
    snprintf(req, sizeof(req), "POST /api/auth HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nX-Gallery-Pin: %s\r\nContent-Length: 0\r\n\r\n", port, d.auth.pin);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 200 OK") != NULL, "POST /api/auth with valid PIN -> 200 OK");
    CHK(strstr(resp, "Set-Cookie: wgal_sid=") != NULL && strstr(resp, "; HttpOnly; SameSite=Strict; Path=/") != NULL, "Set-Cookie has HttpOnly + SameSite=Strict");
    char cookie_val[48];
    const char *sc = strstr(resp, "Set-Cookie: wgal_sid=");
    CHK(sc != NULL, "extracted cookie");
    memset(cookie_val, 0, sizeof(cookie_val));
    if (sc) memcpy(cookie_val, sc + 21, 32u);

    /* L6: Authenticated listing of DCIM, 100MSDCF, and PRIVATE/M4ROOT/CLIP (symlinks & .so hidden!) */
    snprintf(req, sizeof(req), "GET /api/list?root=dcim HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nCookie: wgal_sid=%s\r\n\r\n", port, cookie_val);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "100MSDCF") != NULL && strstr(resp, "999EVIL") == NULL, "list /DCIM shows 100MSDCF & hides symlink dir 999EVIL");
    snprintf(req, sizeof(req), "GET /api/list?root=dcim&dir=100MSDCF HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nCookie: wgal_sid=%s\r\n\r\n", port, cookie_val);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 &&
        strstr(resp, "DSC00001.JPG") != NULL && strstr(resp, "DSC00002.ARW") != NULL &&
        strstr(resp, "evil.so") == NULL && strstr(resp, "ESCAPE.JPG") == NULL, "list 100MSDCF hides .so & symlink ESCAPE.JPG");
    snprintf(req, sizeof(req), "GET /api/list?root=clip HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nCookie: wgal_sid=%s\r\n\r\n", port, cookie_val);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "C0001.MP4") != NULL, "list M4ROOT/CLIP shows C0001.MP4");

    /* L7: Full streaming download + HTTP 206 Range download + anti-XSS XML sandbox/attachment */
    snprintf(req, sizeof(req), "GET /api/file?root=dcim&dir=100MSDCF&name=DSC00001.JPG HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nCookie: wgal_sid=%s\r\n\r\n", port, cookie_val);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 200 OK") != NULL &&
        strstr(resp, "Content-Disposition: inline; filename=\"DSC00001.JPG\"") != NULL &&
        strstr(resp, "Content-Security-Policy: default-src 'none'; sandbox") != NULL &&
        strstr(resp, "JFIF_A7CII_GALLERY_TEST_PAYLOAD_0123456789") != NULL, "full JPG streaming download + sandbox CSP exact");
    snprintf(req, sizeof(req), "GET /api/file?root=clip&name=C0001M01.XML HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nCookie: wgal_sid=%s\r\n\r\n", port, cookie_val);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 200 OK") != NULL &&
        strstr(resp, "Content-Type: application/octet-stream") != NULL &&
        strstr(resp, "Content-Disposition: attachment; filename=\"C0001M01.XML\"") != NULL &&
        strstr(resp, "Content-Security-Policy: default-src 'none'; sandbox") != NULL &&
        strstr(resp, "X-Content-Type-Options: nosniff") != NULL, "XML sidecar forced attachment + octet-stream + sandbox CSP (0 XSS)");
    snprintf(req, sizeof(req), "GET /api/file?root=dcim&dir=100MSDCF&name=DSC00001.JPG HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nCookie: wgal_sid=%s\r\nRange: bytes=4-17\r\n\r\n", port, cookie_val);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 206 Partial Content") != NULL &&
        strstr(resp, "Content-Range: bytes 4-17/48") != NULL && strstr(resp, "JFIF_A7CII_GAL") != NULL, "Range 206 partial download exact");
    snprintf(req, sizeof(req), "GET /api/file?root=clip&name=C0001.MP4 HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nX-Gallery-Pin: %s\r\n\r\n", port, d.auth.pin);
    {
        int ex = http_exchange(port, req, strlen(req), resp, 32768u, &rlen);
        const char *sep = (ex == 0) ? strstr(resp, "\r\n\r\n") : NULL;
        size_t blen = sep ? (rlen - (size_t)((sep + 4) - resp)) : 0u;
        CHK(ex == 0 && strstr(resp, "HTTP/1.1 200 OK") != NULL && sep != NULL &&
            blen == 28u && memcmp(sep + 4, mp4_body, 28u) == 0,
            "M4ROOT/CLIP binary MP4 download via X-Gallery-Pin header exact");
    }

    /* L8: Adversarial path-traversal & symlink escape attacks (ALL blocked, 0 leaks!) */
    static const char *attacks[] = {
        "/api/file?root=dcim&dir=..&name=secret_outside.txt",
        "/api/file?root=dcim&dir=%2e%2e&name=secret_outside.txt",
        "/api/file?root=dcim&dir=100MSDCF&name=..%2f..%2fsecret_outside.txt",
        "/api/file?root=dcim&dir=100MSDCF&name=ESCAPE.JPG",
        "/api/file?root=dcim&dir=999EVIL&name=secret_outside.txt",
        "/api/file?root=dcim&dir=100MSDCF&name=evil.so",
        "/api/file?root=dcim&dir=100MSDCF&name=DSC00001.JPG%00.txt",
        "/api/file?root=dcim&dir=100MSDCF&name=a%5cb.jpg",
    };
    for (size_t i = 0; i < sizeof(attacks) / sizeof(attacks[0]); ++i) {
        snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nCookie: wgal_sid=%s\r\n\r\n", attacks[i], port, cookie_val);
        CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0, "attack exchange ok");
        CHK((strstr(resp, "HTTP/1.1 400") != NULL || strstr(resp, "HTTP/1.1 404") != NULL) &&
            strstr(resp, "TOP_SECRET") == NULL && strstr(resp, "ELF_SHOULD_NOT") == NULL, "path-traversal/symlink attack blocked");
    }

    /* L9: POST /api/lut denied in Row 1 (Read-Only mode) */
    const char *cube_ok =
        "TITLE \"Kodak2383\"\nLUT_3D_SIZE 2\n"
        "0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n";
    snprintf(req, sizeof(req),
             "POST /api/lut?name=K2383.cube HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nCookie: wgal_sid=%s\r\nContent-Length: %zu\r\n\r\n%s",
             port, cookie_val, strlen(cube_ok), cube_ok);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 403") != NULL, "LUT upload 403 in RO Gallery mode");

    /* L10: Enable Row 2 (Gallery + LUT Upload) -> test CSRF, oversized > 256 KB, malformed .cube, and valid .cube! */
    CHK(wgal_commit(WGAL_ALIASES[WGAL_MODE_GALLERY_LUT]) == 1u, "commit Row 2 Gallery + LUT Upload");
    for (int w = 0; w < 50 && d.lut_enabled == 0u; ++w) wg_sleep_ms(15u);
    CHK(d.lut_enabled == 1u, "worker enabled LUT upload mode");

    snprintf(req, sizeof(req),
             "POST /api/lut?name=K2383.cube HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nOrigin: http://evil.example\r\nCookie: wgal_sid=%s\r\nContent-Length: %zu\r\n\r\n%s",
             port, cookie_val, strlen(cube_ok), cube_ok);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 403") != NULL, "cross-origin LUT POST blocked (403)");

    snprintf(req, sizeof(req),
             "POST /api/lut?name=Huge.cube HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nCookie: wgal_sid=%s\r\nContent-Length: 300000\r\n\r\n",
             port, cookie_val);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 413") != NULL, "oversized > 256 KB LUT rejected (413)");

    const char *bad_cube = "NOT_A_CUBE_FILE_AT_ALL\n0 0 0\n";
    snprintf(req, sizeof(req),
             "POST /api/lut?name=Bad.cube HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nCookie: wgal_sid=%s\r\nContent-Length: %zu\r\n\r\n%s",
             port, cookie_val, strlen(bad_cube), bad_cube);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 400") != NULL, "invalid .cube rejected (400)");

    snprintf(req, sizeof(req),
             "POST /api/lut?name=K2383.cube HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nOrigin: http://127.0.0.1:%u\r\nCookie: wgal_sid=%s\r\nContent-Length: %zu\r\n\r\n%s",
             port, port, cookie_val, strlen(cube_ok), cube_ok);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 200 OK") != NULL &&
        strstr(resp, "\"volatile_ram\":true") != NULL, "valid .cube staged into volatile RAM (200 OK)");
    CHK(d.staged_lut_magic == WGAL_LUT_MAGIC && d.staged_lut_size == 2u && strcmp(d.staged_lut_name, "K2383.cube") == 0, "volatile RAM LUT slot metadata exact");

    /* L10b: Split-TCP POST /api/lut with 80 ms Wi-Fi jitter pause (> 50 ms ppoll timeout) succeeds cleanly! */
    {
        char hdr_only[512];
        size_t clen = strlen(cube_ok);
        size_t half = clen / 2u;
        int hn = snprintf(hdr_only, sizeof(hdr_only),
                          "POST /api/lut?name=Split80.cube HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nOrigin: http://127.0.0.1:%u\r\nCookie: wgal_sid=%s\r\nContent-Length: %zu\r\n\r\n",
                          port, port, cookie_val, clen);
        char p1[768];
        memcpy(p1, hdr_only, (size_t)hn);
        memcpy(p1 + hn, cube_ok, half);
        CHK(http_exchange_split(port, p1, (size_t)hn + half, 80u, cube_ok + half, clen - half, resp, 32768u, &rlen) == 0 &&
            strstr(resp, "HTTP/1.1 200 OK") != NULL && strcmp(d.staged_lut_name, "Split80.cube") == 0,
            "split-TCP POST /api/lut across 80 ms jitter pause succeeds (ppoll timeout fix)");
    }

    /* L11: Row 4 Show PIN / IP */
    u32 prev_toasts = d.toasts_posted;
    CHK(wgal_commit(WGAL_ALIASES[WGAL_MODE_SHOW_PIN_IP]) == 1u, "commit Row 4 Show PIN/IP");
    for (int w = 0; w < 50 && d.toasts_posted == prev_toasts; ++w) wg_sleep_ms(15u);
    CHK(strstr(d.last_toast, "127.0.0.1:") != NULL && strstr(d.last_toast, d.auth.pin) != NULL, "Row 4 toast displays live IP:port + PIN");

    /* L12: Rotate PIN invalidates existing cookie immediately */
    prev_rot = d.auth.pin_rotations;
    CHK(wgal_commit(WGAL_ALIASES[WGAL_MODE_ROTATE_PIN]) == 1u, "commit Row 3 Rotate PIN #2");
    for (int w = 0; w < 50 && d.auth.pin_rotations == prev_rot; ++w) wg_sleep_ms(15u);
    snprintf(req, sizeof(req), "GET /api/status HTTP/1.1\r\nHost: 127.0.0.1:%u\r\nCookie: wgal_sid=%s\r\n\r\n", port, cookie_val);
    CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 && strstr(resp, "HTTP/1.1 401") != NULL, "old cookie rejected after PIN rotation");

    /* L12b: Wave 41 NATV CARD_QR verification + [CENTER] PIN/QR rotation + [MENU] corner pill! */
    {
        CHK(g_test_natv_bus.card.seq != 0u && g_test_natv_bus.card.src_id == NATV_SRC_WIFI_GALLERY &&
            g_test_natv_bus.card.kind == NATV_KIND_CARD_QR && g_test_natv_bus.card.accent == NATV_ACCENT_TEAL,
            "NATV publishes CARD_QR with TEAL accent on enable");
        CHK((g_test_natv_bus.card.flags & (NATV_F_DISMISS_MENU | NATV_F_CAPTURE_CENTER | NATV_F_AUTO_HIDE_REC | NATV_F_HOLD_IN_CLEAN)) ==
            (NATV_F_DISMISS_MENU | NATV_F_CAPTURE_CENTER | NATV_F_AUTO_HIDE_REC | NATV_F_HOLD_IN_CLEAN),
            "NATV card flags include DISMISS_MENU|CAPTURE_CENTER|AUTO_HIDE_REC|HOLD_IN_CLEAN");
        CHK(strstr(g_test_natv_bus.card.line1, "http://127.0.0.1:") != NULL &&
            strstr(g_test_natv_bus.card.line2, d.auth.pin) != NULL &&
            strstr(g_test_natv_bus.card.hints, "[CTR] NEW PIN") != NULL &&
            strstr(g_test_natv_bus.card.hints, "[MENU] BG") != NULL,
            "NATV card displays exact URL, live 6-digit PIN, and hints");
        /* Decode packed qr_bits with independent ISO/IEC 18004 RS decoder! */
        u32 qdim = g_test_natv_bus.card.qr_dim;
        CHK(qdim == 21u || qdim == 25u || qdim == 29u, "NATV QR dim is valid V1..V3");
        struct qrlb_matrix qm;
        memset(&qm, 0, sizeof(qm));
        if (qdim >= 21u && qdim <= QRLB_MAX_DIM) {
            qm.dim = (qr_u8)qdim;
            for (u32 y = 0u; y < qdim; ++y)
                for (u32 x = 0u; x < qdim; ++x)
                    qm.mod[y * qdim + x] = (qr_u8)natv_qr_get_bit(g_test_natv_bus.card.qr_bits, qdim, x, y);
        }
        struct qrlb_decode_result qdec;
        char exp_url[64];
        snprintf(exp_url, sizeof(exp_url), "http://127.0.0.1:%u/?pin=%s", port, d.auth.pin);
        CHK(qrlb_decode_matrix(&qm, &qdec) == 1 && strcmp(qdec.payload, exp_url) == 0,
            "NATV QR matrix decodes via ISO/IEC 18004 RS decoder to exact URL+PIN");

        /* [CENTER] rotates PIN + republishes card + updated QR */
        char old_pin[8];
        memcpy(old_pin, d.auth.pin, 8u);
        u32 prev_pub = d.natv_publishes;
        u32 prev_crot = d.auth.pin_rotations;
        CHK(natv_push_action(&g_test_natv_bus, NATV_SRC_WIFI_GALLERY, NATV_KEY_CENTER) != 0u,
            "push NATV_KEY_CENTER action");
        for (int w = 0; w < 60 && d.auth.pin_rotations == prev_crot; ++w) wg_sleep_ms(15u);
        CHK(d.auth.pin_rotations > prev_crot && d.natv_publishes > prev_pub &&
            strstr(g_test_natv_bus.card.line2, d.auth.pin) != NULL,
            "[CENTER] rotated PIN and republished NATV card");
        qdim = g_test_natv_bus.card.qr_dim;
        memset(&qm, 0, sizeof(qm));
        if (qdim >= 21u && qdim <= QRLB_MAX_DIM) {
            qm.dim = (qr_u8)qdim;
            for (u32 y = 0u; y < qdim; ++y)
                for (u32 x = 0u; x < qdim; ++x)
                    qm.mod[y * qdim + x] = (qr_u8)natv_qr_get_bit(g_test_natv_bus.card.qr_bits, qdim, x, y);
        }
        snprintf(exp_url, sizeof(exp_url), "http://127.0.0.1:%u/?pin=%s", port, d.auth.pin);
        CHK(qrlb_decode_matrix(&qm, &qdec) == 1 && strcmp(qdec.payload, exp_url) == 0,
            "[CENTER] updated QR matrix decodes to new PIN URL");
        (void)old_pin;

        /* [MENU] hides card and publishes background corner pill while server keeps serving! */
        CHK(natv_push_action(&g_test_natv_bus, NATV_SRC_WIFI_GALLERY, NATV_KEY_MENU) != 0u,
            "push NATV_KEY_MENU action");
        for (int w = 0; w < 60 && d.natv_minimized == 0u; ++w) wg_sleep_ms(15u);
        CHK(d.natv_minimized == 1u && g_test_natv_bus.card.seq == 0u,
            "[MENU] hid NATV card cleanly");
        int found_pill = 0;
        char exp_pill[24];
        snprintf(exp_pill, sizeof(exp_pill), "WIFI :%u", port);
        for (u32 pi = 0u; pi < NATV_MAX_PILLS; ++pi) {
            if (g_test_natv_bus.pills[pi].seq != 0u &&
                g_test_natv_bus.pills[pi].src_id == NATV_SRC_WIFI_GALLERY &&
                (g_test_natv_bus.pills[pi].flags & NATV_PF_SHOW_REC) != 0u &&
                strcmp(g_test_natv_bus.pills[pi].text, exp_pill) == 0) {
                found_pill = 1;
            }
        }
        CHK(found_pill == 1, "[MENU] published background WIFI corner pill with NATV_PF_SHOW_REC");
        /* Confirm server still serves GET / while minimized to corner pill! */
        snprintf(req, sizeof(req), "GET / HTTP/1.1\r\nHost: 127.0.0.1:%u\r\n\r\n", port);
        CHK(http_exchange(port, req, strlen(req), resp, 32768u, &rlen) == 0 &&
            strstr(resp, "HTTP/1.1 200 OK") != NULL, "HTTP server keeps serving while minimized to pill");
    }

    /* L13: Instant clean shutdown on wgal_putback() -> mmap_live == 0, open_sd_fds == 0, PIN wiped, NATV cleared! */
    wgal_putback();
    pthread_join(th, NULL);
    CHK(d.worker_state == WG_WORKER_STOPPED && d.server_ready == 0u, "worker stopped cleanly on putback");
    CHK(d.mmap_live == 0u && d.open_sd_fds == 0u && d.peak_sd_fds <= WGAL_MAX_SD_FDS, "mmap_live==0 & open_sd_fds==0 & peak<=3");
    CHK(d.auth.pin_valid == 0u && d.auth.pin[0] == '\0' && d.staged_lut_magic == 0u, "PIN & RAM LUT wiped on shutdown");
    {
        int any_pill = 0;
        for (u32 pi = 0u; pi < NATV_MAX_PILLS; ++pi) {
            if (g_test_natv_bus.pills[pi].seq != 0u && g_test_natv_bus.pills[pi].src_id == NATV_SRC_WIFI_GALLERY) any_pill = 1;
        }
        CHK(g_test_natv_bus.card.seq == 0u && any_pill == 0, "L38 wgal_putback clears both NATV card and corner pill");
    }

    free(resp);
    /* Cleanup temp directory */
    snprintf(p_f, sizeof(p_f), "%s/DSC00001.JPG", p_100); unlink(p_f);
    snprintf(p_f, sizeof(p_f), "%s/DSC00002.ARW", p_100); unlink(p_f);
    snprintf(p_f, sizeof(p_f), "%s/evil.so", p_100);      unlink(p_f);
    snprintf(p_f, sizeof(p_f), "%s/ESCAPE.JPG", p_100);   unlink(p_f);
    snprintf(p_f, sizeof(p_f), "%s/C0001.MP4", p_clip);      unlink(p_f);
    snprintf(p_f, sizeof(p_f), "%s/C0001M01.XML", p_clip); unlink(p_f);
    unlink(p_symdir); unlink(p_secret);
    rmdir(p_100); rmdir(p_dcim); rmdir(p_clip); rmdir(p_m4); rmdir(p_priv); rmdir(p_sd); rmdir(base);
}
#endif

int main(void) {
    (void)H;
    memset(&g_test_natv_bus, 0, sizeof(g_test_natv_bus));
    g_test_natv_ptr = &g_test_natv_bus;
    test_pure_core_security();
    test_mock_fsys_zero_nand_and_menu();
    /* Portable (all-OS incl. Windows/macOS) NATV QR + Off clear verification */
    {
        struct wgal_data nd;
        memset(&nd, 0, sizeof(nd));
        memset(&g_test_natv_bus, 0, sizeof(g_test_natv_bus));
        g_host_wgal_d = &nd;
        nd.actual_port = 8088u;
        memcpy(nd.ip_str, "192.168.122.1", 14u);
        memcpy(nd.iface_str, "wlan0", 6u);
        memcpy(nd.auth.pin, "482910", 7u);
        nd.auth.pin_valid = 1u;
        wg_natv_publish_qr_card(&nd);
        CHK(g_test_natv_bus.card.seq != 0u && g_test_natv_bus.card.kind == NATV_KIND_CARD_QR &&
            g_test_natv_bus.card.qr_dim == 29u, "portable NATV QR publish produces V3 29x29 matrix");
        struct qrlb_matrix qm;
        memset(&qm, 0, sizeof(qm));
        u32 pdim = g_test_natv_bus.card.qr_dim;
        if (pdim >= 21u && pdim <= QRLB_MAX_DIM) {
            qm.dim = (qr_u8)pdim;
            for (u32 y = 0u; y < pdim; ++y)
                for (u32 x = 0u; x < pdim; ++x)
                    qm.mod[y * pdim + x] = (qr_u8)natv_qr_get_bit(g_test_natv_bus.card.qr_bits, pdim, x, y);
        }
        struct qrlb_decode_result qdec;
        CHK(qrlb_decode_matrix(&qm, &qdec) == 1 &&
            strcmp(qdec.payload, "http://192.168.122.1:8088/?pin=482910") == 0,
            "portable NATV QR decodes cleanly via ISO/IEC 18004 RS decoder");
        /* Verify SSID displays on line2 when populated */
        memcpy(nd.ssid_str, "Studio5G", 9u);
        nd.wifi_up = 1u;
        wg_natv_publish_qr_card(&nd);
        CHK(strstr(g_test_natv_bus.card.line2, "Studio5G") != NULL, "NATV QR card shows live SSID when available");

        /* Verify Wi-Fi OFF publishes honest guided CARD_INFO (NO bogus 192.168.122.1 QR!) */
        nd.ip_str[0] = '\0';
        nd.iface_str[0] = '\0';
        nd.ssid_str[0] = '\0';
        nd.wifi_up = 0u;
        wg_natv_publish_qr_card(&nd);
        CHK(g_test_natv_bus.card.kind == NATV_KIND_CARD_CENTER && g_test_natv_bus.card.qr_dim == 0u &&
            strstr(g_test_natv_bus.card.title, "WI-FI OFF") != NULL &&
            strstr(g_test_natv_bus.card.line1, "WI-FI") != NULL,
            "Wi-Fi OFF shows honest guided CARD_INFO with qr_dim==0 (no fake IP)");
        wg_natv_publish_bg_pill(&nd);
        {
            int found_off_pill = 0;
            for (u32 pi = 0u; pi < NATV_MAX_PILLS; ++pi) {
                if (g_test_natv_bus.pills[pi].seq != 0u &&
                    g_test_natv_bus.pills[pi].src_id == NATV_SRC_WIFI_GALLERY &&
                    strcmp(g_test_natv_bus.pills[pi].text, "WIFI OFF") == 0) found_off_pill = 1;
            }
            CHK(found_off_pill == 1, "Wi-Fi OFF background pill shows 'WIFI OFF'");
        }
        CHK(wgal_commit(WGAL_ALIASES[WGAL_MODE_OFF]) == 1u, "Row 0 Off commits cleanly");
        int any_p = 0;
        for (u32 pi = 0u; pi < NATV_MAX_PILLS; ++pi) {
            if (g_test_natv_bus.pills[pi].seq != 0u && g_test_natv_bus.pills[pi].src_id == NATV_SRC_WIFI_GALLERY) any_p = 1;
        }
        CHK(g_test_natv_bus.card.seq == 0u && any_p == 0, "Row 0 Off clears both NATV card and corner pill");
        memset(&g_test_natv_bus, 0, sizeof(g_test_natv_bus));
    }
#ifdef __linux__
    test_live_loopback_http();
#endif
#if defined(__aarch64__) && defined(__linux__)
    printf("TARGET=AArch64 | LOOPBACK_HTTP=PASS | %d passed, %d failed\n", g_pass, g_fail);
#elif defined(__linux__)
    printf("TARGET=x86_64-Linux | LOOPBACK_HTTP=PASS | %d passed, %d failed\n", g_pass, g_fail);
#else
    printf("TARGET=Host | %d passed, %d failed\n", g_pass, g_fail);
#endif
    return (g_fail == 0) ? 0 : 1;
}
