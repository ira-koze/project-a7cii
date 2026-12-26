/* Freestanding AArch64 aerospace-hardened writer for the Pilot AP-only bootstrap.
 *
 * Strictly AP-only: 0 CP NAND writes, 0 kernel writes, 0 bootloader writes.
 *
 * Hardening guarantees:
 *   1. Read-Only Pre-Flight Mode (`preflight`, 0 bytes written to NAND):
 *        - Verifies appFw.so size, 4 stock windows, full FIPS 180-4 SHA-256
 *          (when SHA2 plan trailer present), WBI2 header magic on /dev/nflasha5,
 *          /usr ext2 magic (0xef53) & free bytes, and battery >= 60%.
 *   2. Atomic Write-Verify-Swap (`write-atomic` / `restore-atomic`):
 *        - Enforces battery >= 60% and /usr free space >= 120 MiB (or file_size + 20 MiB)
 *          BEFORE writing 1 byte (guarantees ENOSPC is impossible during staging).
 *        - NEVER truncates or overwrites appFw.so in-place: stages
 *          /usr/lib/pilot.so.new + /usr/lib/appFw.so.pilot.new -> fsync() ->
 *          full FIPS 180-4 SHA-256 readback verify -> atomic rename() of both ->
 *          dir fsync() + global sync() -> final NAND SHA-256 verify -> ONLY THEN
 *          zeroes /dev/nflasha5 WBI2 header (with pre-saved WBI2 backup).
 *        - Any mid-write power loss or corrupt readback SHA-256 blocks rename(),
 *          cleans .new temps, and leaves original appFw.so 100% untouched.
 *   3. Real ILCE-7CM2 Ver. 2.01 58.50 MiB-Safe 2-Stage Barrier (`write` / `restore`):
 *        - Stock Ver. 2.01 nflasha15 (/usr) has 58.50 MiB free vs 95.33 MiB appFw.so.
 *        - Uses atomic temp->fsync->readback->rename->dir-fsync for /usr/lib/pilot.so
 *          and /usr/lib/pilot_wbi_hdr.bak, and non-truncating 2-stage fsync barrier
 *          on existing ext2 blocks of appFw.so ({1,2,3}->fsync->readback->{0}->fsync)
 *          plus battery >= 60% gate and full SHA-256 verification when pinned.
 *   4. Strict capacity bounds on all result formatting helpers (512-byte cap),
 *      atomic result publication via temp->fsync->rename, safe `purge` mode,
 *      and -EINTR retry loops on all I/O & fsync syscalls.
 */

#if defined(HOST_TEST) && !defined(PILOT_FLASH_HOST_TEST)
#define PILOT_FLASH_HOST_TEST 1
#endif
#if defined(PILOT_FLASH_HOST_TEST) && !defined(PILOT_FLASH_TEST)
#define PILOT_FLASH_TEST 1
#endif

#ifdef PILOT_FLASH_HOST_TEST
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
#endif

#include "pilot_sha256.h"

typedef unsigned long usize;
typedef unsigned long long u64;

#ifndef PILOT_FLASH_HEADER
#define PILOT_FLASH_HEADER "A6700PILOTFLASH\n"
#endif

struct pilot_patch_window {
    u64 offset;
    usize length;
    const unsigned char *before;
    const unsigned char *after;
};

#define PILOT_AP_WINDOW_COUNT 4u
#define PILOT_AP_MAX_WINDOW_SIZE 4096u
#define PILOT_PLAN_SHA2_TRAILER_SIZE 100u /* "SHA2" + stock(32) + patched(32) + pilot(32) */
#define PILOT_PLAN_MAX (24u + 16u * PILOT_AP_WINDOW_COUNT + 2u * PILOT_AP_WINDOW_COUNT * PILOT_AP_MAX_WINDOW_SIZE + 64u + PILOT_PLAN_SHA2_TRAILER_SIZE)
#define PILOT_RESULT_CAP 512u
#define PILOT_USR_MIN_FREE_BYTES (256ULL * 1024ULL)
#define PILOT_ATOMIC_MIN_FREE_BYTES (120ULL * 1024ULL * 1024ULL)
#define PILOT_ATOMIC_EXTRA_HEADROOM (20ULL * 1024ULL * 1024ULL)
#define PILOT_MIN_BATTERY_PCT 60
#define PILOT_MAX_SIGNED_FILE_SIZE 0x7fffffffffffffffULL

__attribute__((visibility("default"), used))
const unsigned int pilot_ap_generic_v1 = 0x50414731u;

__attribute__((visibility("default"), used))
const unsigned int pilot_ap_hardened_v2 = 0x50414832u;

__attribute__((visibility("default"), used))
const unsigned int pilot_ap_wbi_host_v1 = 0x57424831u;

__attribute__((visibility("default"), used))
const unsigned int pilot_ap_aerospace_v3 = 0x50414133u;

static unsigned char pilot_plan[PILOT_PLAN_MAX];
static struct pilot_patch_window pilot_patch_windows[PILOT_AP_WINDOW_COUNT];
static char pilot_flash_header[33] = PILOT_FLASH_HEADER;
static u64 pilot_ap_file_size;
static int pilot_plan_has_sha256;
static unsigned char pilot_plan_stock_sha256[32];
static unsigned char pilot_plan_patched_sha256[32];
static unsigned char pilot_plan_pilot_sha256[32];

#ifndef PILOT_USR_LIB_DIR
#ifdef PILOT_FLASH_TEST
#define PILOT_USR_LIB_DIR "/tmp/pilotflash-test"
#else
#define PILOT_USR_LIB_DIR "/usr/lib"
#endif
#endif

#ifndef PILOT_BOOTSTRAP_PATH
#ifdef PILOT_FLASH_TEST
#define PILOT_BOOTSTRAP_PATH "/tmp/pilotflash-test/pilot.so"
#else
#define PILOT_BOOTSTRAP_PATH "/usr/lib/pilot.so"
#endif
#endif

#ifndef PILOT_BOOTSTRAP_TMP_PATH
#ifdef PILOT_FLASH_TEST
#define PILOT_BOOTSTRAP_TMP_PATH "/tmp/pilotflash-test/.pilot.so.tmp"
#else
#define PILOT_BOOTSTRAP_TMP_PATH "/usr/lib/.pilot.so.tmp"
#endif
#endif

#ifndef PILOT_BOOTSTRAP_NEW_PATH
#define PILOT_BOOTSTRAP_NEW_PATH PILOT_USR_LIB_DIR "/pilot.so.new"
#endif

#ifndef PILOT_APPFW_NEW_PATH
#define PILOT_APPFW_NEW_PATH PILOT_USR_LIB_DIR "/appFw.so.pilot.new"
#endif

#ifndef PILOT_WBI_DEV_PATH
#ifdef PILOT_FLASH_TEST
#define PILOT_WBI_DEV_PATH "/tmp/pilotflash-test/nflasha5"
#else
#define PILOT_WBI_DEV_PATH "/dev/nflasha5"
#endif
#endif

#ifndef PILOT_WBI_BACKUP_PATH
#ifdef PILOT_FLASH_TEST
#define PILOT_WBI_BACKUP_PATH "/tmp/pilotflash-test/pilot_wbi_hdr.bak"
#else
#define PILOT_WBI_BACKUP_PATH "/usr/lib/pilot_wbi_hdr.bak"
#endif
#endif

#ifndef PILOT_WBI_BACKUP_TMP_PATH
#ifdef PILOT_FLASH_TEST
#define PILOT_WBI_BACKUP_TMP_PATH "/tmp/pilotflash-test/.pilot_wbi_hdr.bak.tmp"
#else
#define PILOT_WBI_BACKUP_TMP_PATH "/usr/lib/.pilot_wbi_hdr.bak.tmp"
#endif
#endif

#ifndef PILOT_WBI_TMP_BACKUP_PATH
#ifdef PILOT_FLASH_TEST
#define PILOT_WBI_TMP_BACKUP_PATH "/tmp/pilotflash-test/pilotflash.wbi.bak"
#else
#define PILOT_WBI_TMP_BACKUP_PATH "/tmp/jiritsu/pilotflash.wbi.bak"
#endif
#endif

#ifndef PILOT_WBI_TMP_BACKUP_TMP_PATH
#ifdef PILOT_FLASH_TEST
#define PILOT_WBI_TMP_BACKUP_TMP_PATH "/tmp/pilotflash-test/.pilotflash.wbi.bak.tmp"
#else
#define PILOT_WBI_TMP_BACKUP_TMP_PATH "/tmp/jiritsu/.pilotflash.wbi.bak.tmp"
#endif
#endif

#define PILOT_WBI_HDR_SIZE 512UL
#ifndef PILOT_WBI_HOST_PATH
#ifdef PILOT_FLASH_TEST
#define PILOT_WBI_HOST_PATH "/tmp/pilotflash-test/pilotflash.wbi.host"
#else
#define PILOT_WBI_HOST_PATH "/tmp/jiritsu/pilotflash.wbi.host"
#endif
#endif

#ifndef PILOT_BATTERY_HINT_PATH
#ifdef PILOT_FLASH_TEST
#define PILOT_BATTERY_HINT_PATH PILOT_USR_LIB_DIR "/pilotflash.battery"
#else
#define PILOT_BATTERY_HINT_PATH "/tmp/jiritsu/pilotflash.battery"
#endif
#endif

#ifndef PILOT_FLASH_HOST_TEST
#define AT_FDCWD (-100)
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 0100
#define O_EXCL 0200
#define O_TRUNC 01000
/* Verified from aarch64-linux-gnu-gcc <fcntl.h>: __O_DIRECTORY == 040000 */
#define O_DIRECTORY 040000
#define ENOENT 2
#define EINTR 4
#endif

#define MS_RDONLY 1
#define MS_REMOUNT 32
#define ST_VALID 32
#define ST_RDONLY 1
#define ST_RELATIME 4096

#ifdef PILOT_FLASH_TEST
#ifndef PILOT_FLASH_TEST_APPFW_PATH
#define PILOT_FLASH_TEST_APPFW_PATH "/tmp/pilotflash-test/appFw.so"
#endif
#ifndef PILOT_FLASH_MODE_PATH
#define PILOT_FLASH_MODE_PATH "/tmp/jiritsu/pilotflash.mode"
#endif
#ifndef PILOT_FLASH_RESULT_PATH
#define PILOT_FLASH_RESULT_PATH "/tmp/jiritsu/pilotflash.result"
#endif
#ifndef PILOT_FLASH_RESULT_TMP_PATH
#define PILOT_FLASH_RESULT_TMP_PATH "/tmp/jiritsu/.pilotflash.result.tmp"
#endif
#ifndef PILOT_FLASH_PLAN_PATH
#define PILOT_FLASH_PLAN_PATH "/tmp/jiritsu/pilotflash-plan.bin"
#endif
#ifndef PILOT_FLASH_PILOT_PATH
#define PILOT_FLASH_PILOT_PATH "/tmp/jiritsu/pilotflash-pilot.so"
#endif
#define APPFW_PATH PILOT_FLASH_TEST_APPFW_PATH
#define MODE_PATH PILOT_FLASH_MODE_PATH
#define RESULT_PATH PILOT_FLASH_RESULT_PATH
#define RESULT_TMP_PATH PILOT_FLASH_RESULT_TMP_PATH
#define PLAN_PATH PILOT_FLASH_PLAN_PATH
#define PILOT_SOURCE_PATH PILOT_FLASH_PILOT_PATH
#else
#define APPFW_PATH "/usr/lib/appFw.so"
#define MODE_PATH "/tmp/jiritsu/pilotflash.mode"
#define RESULT_PATH "/tmp/jiritsu/pilotflash.result"
#define RESULT_TMP_PATH "/tmp/jiritsu/.pilotflash.result.tmp"
#define PLAN_PATH "/tmp/jiritsu/pilotflash-plan.bin"
#define PILOT_SOURCE_PATH "/tmp/jiritsu/pilotflash-pilot.so"
#endif

#ifdef PILOT_FLASH_HOST_TEST
extern long host_test_hook_open(const char *path, long flags, long mode);
extern long host_test_hook_pread(long fd, void *buf, usize size, u64 off);
extern long host_test_hook_pwrite(long fd, const void *buf, usize size, u64 off);
extern long host_test_hook_fsync(long fd);
extern long host_test_hook_rename(const char *oldpath, const char *newpath);
extern long host_test_hook_unlink(const char *path);

static u64 g_host_test_usr_free_bytes = 28ULL * 1024ULL * 1024ULL;

void pilot_flash_test_set_usr_free(u64 free_bytes)
{
    g_host_test_usr_free_bytes = free_bytes;
}

static long open_file(const char *path, long flags, long mode)
{
    long r;
    do {
        r = host_test_hook_open(path, flags, mode);
    } while (r == -EINTR);
    return r;
}

static long close_file(long fd)
{
    int r = close((int)fd);
    return r < 0 ? -errno : 0;
}

static long read_file(long fd, void *buffer, usize size)
{
    ssize_t r;
    do {
        r = read((int)fd, buffer, size);
    } while (r < 0 && errno == EINTR);
    return r < 0 ? -errno : (long)r;
}

static long write_file(long fd, const void *buffer, usize size)
{
    ssize_t r;
    do {
        r = write((int)fd, buffer, size);
    } while (r < 0 && errno == EINTR);
    return r < 0 ? -errno : (long)r;
}

static long pread_file(long fd, void *buffer, usize size, u64 offset)
{
    long r;
    do {
        r = host_test_hook_pread(fd, buffer, size, offset);
    } while (r == -EINTR);
    return r;
}

static long pwrite_file(long fd, const void *buffer, usize size, u64 offset)
{
    long r;
    do {
        r = host_test_hook_pwrite(fd, buffer, size, offset);
    } while (r == -EINTR);
    return r;
}

static long sync_file(long fd)
{
    long r;
    do {
        r = host_test_hook_fsync(fd);
    } while (r == -EINTR);
    return r;
}

static void sync_all(void)
{
    sync();
}

static long file_size(long fd)
{
    off_t r = lseek((int)fd, 0, SEEK_END);
    return r < 0 ? -errno : (long)r;
}

static long rename_file(const char *oldpath, const char *newpath)
{
    return host_test_hook_rename(oldpath, newpath);
}

static long unlink_file(const char *path)
{
    return host_test_hook_unlink(path);
}

#else

/* Verified AArch64 Linux syscall numbers (asm-generic/unistd.h, Linux 4.9+) */
static long syscall6(long number, long a0, long a1, long a2,
                     long a3, long a4, long a5)
{
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    register long x3 __asm__("x3") = a3;
    register long x4 __asm__("x4") = a4;
    register long x5 __asm__("x5") = a5;
    register long x8 __asm__("x8") = number;
    __asm__ volatile("svc 0"
                     : "+r"(x0)
                     : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8)
                     : "memory", "cc");
    return x0;
}

static long open_file(const char *path, long flags, long mode)
{
    long r;
    do {
        r = syscall6(56, AT_FDCWD, (long)path, flags, mode, 0, 0);
    } while (r == -EINTR);
    return r;
}

static long close_file(long fd)
{
    return syscall6(57, fd, 0, 0, 0, 0, 0);
}

static long read_file(long fd, void *buffer, usize size)
{
    long r;
    do {
        r = syscall6(63, fd, (long)buffer, (long)size, 0, 0, 0);
    } while (r == -EINTR);
    return r;
}

static long write_file(long fd, const void *buffer, usize size)
{
    long r;
    do {
        r = syscall6(64, fd, (long)buffer, (long)size, 0, 0, 0);
    } while (r == -EINTR);
    return r;
}

static long pread_file(long fd, void *buffer, usize size, u64 offset)
{
    long r;
    do {
        r = syscall6(67, fd, (long)buffer, (long)size, (long)offset, 0, 0);
    } while (r == -EINTR);
    return r;
}

static long pwrite_file(long fd, const void *buffer, usize size, u64 offset)
{
    long r;
    do {
        r = syscall6(68, fd, (long)buffer, (long)size, (long)offset, 0, 0);
    } while (r == -EINTR);
    return r;
}

#ifndef PILOT_FLASH_TEST
static long statfs_file(const char *path, void *buffer)
{
    long r;
    do {
        r = syscall6(43, (long)path, (long)buffer, 0, 0, 0, 0);
    } while (r == -EINTR);
    return r;
}
#endif

static long sync_file(long fd)
{
    long r;
    do {
        r = syscall6(82, fd, 0, 0, 0, 0, 0);
    } while (r == -EINTR);
    return r;
}

static void sync_all(void)
{
    (void)syscall6(81, 0, 0, 0, 0, 0, 0); /* __NR_sync = 81 */
}

static long file_size(long fd)
{
    return syscall6(62, fd, 0, 2, 0, 0, 0);
}

static long rename_file(const char *oldpath, const char *newpath)
{
    return syscall6(38, AT_FDCWD, (long)oldpath, AT_FDCWD, (long)newpath, 0, 0);
}

static long unlink_file(const char *path)
{
    return syscall6(35, AT_FDCWD, (long)path, 0, 0, 0, 0);
}
#endif

static int file_size_equals(long fd, u64 expected)
{
    long sz = file_size(fd);
    return sz >= 0 && (u64)sz == expected;
}

static long sync_dir(const char *dir_path)
{
    long dfd = open_file(dir_path, O_RDONLY | O_DIRECTORY, 0);
    if (dfd < 0) return dfd;
    long rc = sync_file(dfd);
    (void)close_file(dfd);
    return rc;
}

static int pread_exact(long fd, void *buffer, usize size, u64 offset)
{
    unsigned char *cursor = buffer;
    usize total = 0;
    while (total < size) {
        long count = pread_file(fd, cursor + total, size - total, offset + total);
        if (count <= 0) return 0;
        total += (usize)count;
    }
    return 1;
}

static int pwrite_exact(long fd, const void *buffer, usize size, u64 offset)
{
    const unsigned char *cursor = buffer;
    usize total = 0;
    while (total < size) {
        long count = pwrite_file(fd, cursor + total, size - total, offset + total);
        if (count <= 0) return 0;
        total += (usize)count;
    }
    return 1;
}

static int sha256_fd(long fd, u64 expected_size, unsigned char out[32])
{
    unsigned char buf[4096];
    if (!file_size_equals(fd, expected_size)) return 0;
    pilot_sha256_ctx ctx;
    pilot_sha256_init(&ctx);
    u64 off = 0;
    while (off < expected_size) {
        usize chunk = sizeof(buf);
        if (expected_size - off < (u64)chunk)
            chunk = (usize)(expected_size - off);
        if (!pread_exact(fd, buf, chunk, off))
            return 0;
        pilot_sha256_update(&ctx, buf, (unsigned long)chunk);
        off += (u64)chunk;
    }
    pilot_sha256_final(&ctx, out);
    return 1;
}

static u64 plan_uint(const unsigned char *data, usize width)
{
    u64 value = 0;
    for (usize i = 0; i < width; ++i) value |= (u64)data[i] << (8u * i);
    return value;
}

static int load_patch_plan(void)
{
    static const unsigned char magic[8] = {'P','I','L','O','T','A','P','1'};
    pilot_plan_has_sha256 = 0;
    long fd = open_file(PLAN_PATH, O_RDONLY, 0);
    if (fd < 0) return 0;
    long size = file_size(fd);
    if (size < 88 || size > (long)sizeof(pilot_plan) ||
        !pread_exact(fd, pilot_plan, (usize)size, 0)) {
        (void)close_file(fd);
        return 0;
    }
    (void)close_file(fd);
    for (usize i = 0; i < sizeof(magic); ++i)
        if (pilot_plan[i] != magic[i]) return 0;
    if (plan_uint(pilot_plan + 8, 4) != 1 ||
        plan_uint(pilot_plan + 12, 4) != PILOT_AP_WINDOW_COUNT) return 0;
    pilot_ap_file_size = plan_uint(pilot_plan + 16, 8);
    if (!pilot_ap_file_size || pilot_ap_file_size > PILOT_MAX_SIGNED_FILE_SIZE) return 0;
    usize payload = 24u + 16u * PILOT_AP_WINDOW_COUNT;
    for (usize i = 0; i < PILOT_AP_WINDOW_COUNT; ++i) {
        const unsigned char *row = pilot_plan + 24u + 16u * i;
        u64 offset = plan_uint(row, 8);
        u64 length = plan_uint(row + 8, 4);
        if (plan_uint(row + 12, 4) != 0 || !length || length > PILOT_AP_MAX_WINDOW_SIZE ||
            offset > pilot_ap_file_size || length > pilot_ap_file_size - offset ||
            payload > (usize)size || length * 2u > (usize)size - payload) return 0;
        for (usize j = 0; j < i; ++j) {
            u64 other = pilot_patch_windows[j].offset;
            u64 other_end = other + pilot_patch_windows[j].length;
            if (offset < other_end && other < offset + length) return 0;
        }
        pilot_patch_windows[i].offset = offset;
        pilot_patch_windows[i].length = (usize)length;
        pilot_patch_windows[i].before = pilot_plan + payload;
        pilot_patch_windows[i].after = pilot_plan + payload + (usize)length;
        payload += (usize)length * 2u;
    }
    /* Window 0 must be the 4-byte AArch64 branch instruction for two-stage barrier. */
    if (pilot_patch_windows[0].length != 4u) return 0;
    if (payload == (usize)size) return 1;

    /* Optional model-specific result header: <u32 length><ASCII line>
     * (unless trailing bytes start directly with "SHA2"). */
    if (payload + 4u <= (usize)size &&
        !(pilot_plan[payload] == 'S' && pilot_plan[payload + 1u] == 'H' &&
          pilot_plan[payload + 2u] == 'A' && pilot_plan[payload + 3u] == '2')) {
        u64 header_length = plan_uint(pilot_plan + payload, 4);
        if (header_length < 2u || header_length > 32u ||
            payload + 4u + (usize)header_length > (usize)size) return 0;
        if (pilot_plan[payload + 4u + (usize)header_length - 1u] != '\n') return 0;
        for (u64 i = 0; i + 1u < header_length; ++i) {
            unsigned char ch = pilot_plan[payload + 4u + (usize)i];
            if (ch < 0x20u || ch > 0x7eu) return 0;
        }
        for (u64 i = 0; i < header_length; ++i)
            pilot_flash_header[i] = (char)pilot_plan[payload + 4u + (usize)i];
        pilot_flash_header[header_length] = '\0';
        payload += 4u + (usize)header_length;
    }
    if (payload == (usize)size) return 1;

    /* Optional SHA2 full-image verification trailer (100 bytes):
     *   "SHA2" + stock_appfw_sha256[32] + patched_appfw_sha256[32] + pilot_dso_sha256[32] */
    if ((usize)size - payload == PILOT_PLAN_SHA2_TRAILER_SIZE &&
        pilot_plan[payload + 0u] == 'S' && pilot_plan[payload + 1u] == 'H' &&
        pilot_plan[payload + 2u] == 'A' && pilot_plan[payload + 3u] == '2') {
        for (usize i = 0; i < 32u; ++i) {
            pilot_plan_stock_sha256[i]   = pilot_plan[payload + 4u  + i];
            pilot_plan_patched_sha256[i] = pilot_plan[payload + 36u + i];
            pilot_plan_pilot_sha256[i]   = pilot_plan[payload + 68u + i];
        }
        pilot_plan_has_sha256 = 1;
        return 1;
    }
    return 0;
}

static u64 usr_mount_flags;
static u64 usr_filesystem_magic;
static u64 usr_free_bytes;
static long usr_statfs_result;
static int usr_statfs_stage;
static int usr_was_already_rw;
#ifndef PILOT_FLASH_TEST
static int usr_mount_changed;
#endif

#ifndef PILOT_FLASH_TEST
static u64 read_u64_le(const unsigned char *buffer)
{
    u64 value = 0;
    for (unsigned int i = 0; i < 8; ++i)
        value |= (u64)buffer[i] << (i * 8);
    return value;
}
#endif

static int read_usr_mount_flags(void)
{
#ifdef PILOT_FLASH_TEST
    usr_statfs_result = 0;
    usr_filesystem_magic = 0xef53ULL;
    usr_mount_flags = ST_RDONLY | ST_VALID | ST_RELATIME;
#ifdef PILOT_FLASH_HOST_TEST
    usr_free_bytes = g_host_test_usr_free_bytes;
#else
    usr_free_bytes = 28ULL * 1024ULL * 1024ULL;
#endif
#else
    unsigned char info[120];
    long result = statfs_file("/usr", info);
    usr_statfs_result = result;
    if (result < 0) {
        usr_statfs_stage = 1;
        return (int)result;
    }
    usr_filesystem_magic = read_u64_le(info);
    u64 f_bsize = read_u64_le(info + 8);
    u64 f_bfree = read_u64_le(info + 24);
    usr_mount_flags = read_u64_le(info + 80);
    if (f_bsize == 0)
        usr_free_bytes = 0;
    else if (f_bfree <= (~0ULL) / f_bsize)
        usr_free_bytes = f_bsize * f_bfree;
    else
        usr_free_bytes = ~0ULL;
#endif
    if (usr_filesystem_magic != 0xef53ULL) {
        usr_statfs_stage = 2;
        return -1;
    }
    if (usr_mount_flags & ~(1ULL | 2ULL | 4ULL | 8ULL | 16ULL |
                            ST_VALID | 64ULL | 1024ULL | 2048ULL |
                            ST_RELATIME)) {
        usr_statfs_stage = 3;
        return -1;
    }
    usr_statfs_stage = 0;
    return 0;
}

static u64 usr_remount_options(int readonly)
{
    u64 flags = MS_REMOUNT | (readonly ? MS_RDONLY : 0);
    flags |= usr_mount_flags & (2ULL | 4ULL | 8ULL | 16ULL | 64ULL |
                                1024ULL | 2048ULL);
    if (usr_mount_flags & ST_RELATIME) flags |= 1ULL << 21;
    return flags;
}

static long remount_usr_rw_min(u64 min_free_bytes)
{
    usr_was_already_rw = 0;
#ifdef PILOT_FLASH_TEST
    (void)read_usr_mount_flags();
    (void)usr_remount_options(0);
    if (min_free_bytes > 0ULL && usr_free_bytes < min_free_bytes) {
        usr_statfs_stage = 4;
        return -28; /* -ENOSPC */
    }
    return 0;
#else
    int result = read_usr_mount_flags();
    if (result < 0) return result;
    if (min_free_bytes > 0ULL && usr_free_bytes < min_free_bytes) {
        usr_statfs_stage = 4;
        return -28; /* -ENOSPC */
    }
    if (!(usr_mount_flags & ST_RDONLY)) {
        usr_was_already_rw = 1;
        usr_mount_changed = 0;
        return 0;
    }
    result = (int)syscall6(40, 0, (long)"/usr", 0,
                           (long)usr_remount_options(0), 0, 0);
    if (result == 0) usr_mount_changed = 1;
    return result;
#endif
}

static long remount_usr_rw(int require_free_space)
{
    return remount_usr_rw_min(require_free_space ? PILOT_USR_MIN_FREE_BYTES : 0ULL);
}

static long remount_usr_ro(void)
{
#ifdef PILOT_FLASH_TEST
    (void)usr_remount_options(1);
    return 0;
#else
    if (!usr_mount_changed) return 0;
    long result = syscall6(40, 0, (long)"/usr", 0,
                          (long)usr_remount_options(1), 0, 0);
    if (result == 0) usr_mount_changed = 0;
    return result;
#endif
}

static int read_int_from_file(const char *path, int *out_val)
{
    long fd = open_file(path, O_RDONLY, 0);
    if (fd < 0) return 0;
    char buf[32];
    long n = read_file(fd, buf, sizeof(buf) - 1u);
    (void)close_file(fd);
    if (n <= 0) return 0;
    buf[n] = '\0';
    int val = 0;
    int saw_digit = 0;
    for (long i = 0; i < n; ++i) {
        char c = buf[i];
        if (!saw_digit && (c == ' ' || c == '\t' || c == '\r' || c == '\n'))
            continue;
        if (c >= '0' && c <= '9') {
            saw_digit = 1;
            if (val > 1000) return 0;
            val = val * 10 + (int)(c - '0');
        } else if (c == '\r' || c == '\n' || c == ' ' || c == '\t' || c == '%') {
            break;
        } else {
            return 0;
        }
    }
    if (!saw_digit) return 0;
    *out_val = val;
    return 1;
}

/* Read battery percentage from host-preflight hint file or Linux sysfs.
 * Returns:
 *   1 = battery reading obtained in *out_pct (0..100)
 *   0 = battery source unavailable (caller decides policy)
 */
static int probe_battery_pct(int *out_pct)
{
    int pct = -1;
    if (read_int_from_file(PILOT_BATTERY_HINT_PATH, &pct) && pct >= 0 && pct <= 100) {
        if (out_pct) *out_pct = pct;
        return 1;
    }
#ifndef PILOT_FLASH_TEST
    if (read_int_from_file("/sys/class/power_supply/battery/capacity", &pct) && pct >= 0 && pct <= 100) {
        if (out_pct) *out_pct = pct;
        return 1;
    }
    if (read_int_from_file("/sys/class/power_supply/BAT0/capacity", &pct) && pct >= 0 && pct <= 100) {
        if (out_pct) *out_pct = pct;
        return 1;
    }
#endif
    if (out_pct) *out_pct = -1;
    return 0;
}

static int battery_gate_ok(int *out_pct, int *out_known)
{
    int pct = -1;
    int known = probe_battery_pct(&pct);
    if (out_pct) *out_pct = pct;
    if (out_known) *out_known = known;
    /* Fail CLOSED: refuse unless live sysfs or verified host hint confirms >= 60%. */
    if (!known) return 0;
    return pct >= PILOT_MIN_BATTERY_PCT;
}

static int bytes_equal(const unsigned char *left,
                       const unsigned char *right, usize size)
{
    for (usize index = 0; index < size; ++index)
        if (left[index] != right[index]) return 0;
    return 1;
}

static int text_is(const char *left, const char *right)
{
    usize index = 0;
    while (left[index] && right[index] && left[index] == right[index]) ++index;
    return left[index] == 0 && right[index] == 0;
}

static usize append_char(char *output, usize capacity, usize length, char ch)
{
    if (capacity > 1u && length < capacity - 1u)
        output[length++] = ch;
    return length;
}

static usize append_text(char *output, usize capacity, usize length, const char *text)
{
    if (!text) return length;
    while (*text && capacity > 1u && length < capacity - 1u)
        output[length++] = *text++;
    return length;
}

static usize append_signed(char *output, usize capacity, usize length, long value)
{
    unsigned long magnitude;
    if (value < 0) {
        length = append_char(output, capacity, length, '-');
        magnitude = 0UL - (unsigned long)value;
    } else {
        magnitude = (unsigned long)value;
    }
    char digits[24];
    usize count = 0;
    do {
        digits[count++] = (char)('0' + magnitude % 10UL);
        magnitude /= 10UL;
    } while (magnitude && count < sizeof(digits));
    while (count)
        length = append_char(output, capacity, length, digits[--count]);
    return length;
}

static usize append_hex(char *output, usize capacity, usize length, u64 value)
{
    static const char digits[] = "0123456789abcdef";
    int started = 0;
    length = append_text(output, capacity, length, "0x");
    for (int shift = 60; shift >= 0; shift -= 4) {
        unsigned int nibble = (unsigned int)((value >> shift) & 0xfULL);
        if (nibble || started || shift == 0) {
            length = append_char(output, capacity, length, digits[nibble]);
            started = 1;
        }
    }
    return length;
}

static void write_result_buffer(const char *output, usize length)
{
    (void)unlink_file(RESULT_TMP_PATH);
    long fd = open_file(RESULT_TMP_PATH, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd >= 0) {
        usize written_total = 0;
        int ok = 1;
        while (written_total < length) {
            long count = write_file(fd, output + written_total, length - written_total);
            if (count <= 0) {
                ok = 0;
                break;
            }
            written_total += (usize)count;
        }
        (void)sync_file(fd);
        (void)close_file(fd);
        if (ok && rename_file(RESULT_TMP_PATH, RESULT_PATH) == 0)
            return;
        (void)unlink_file(RESULT_TMP_PATH);
    }
    fd = open_file(RESULT_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    usize written_total = 0;
    while (written_total < length) {
        long count = write_file(fd, output + written_total, length - written_total);
        if (count <= 0) break;
        written_total += (usize)count;
    }
    (void)sync_file(fd);
    (void)close_file(fd);
}

static void emit_result(const char *message)
{
    char output[PILOT_RESULT_CAP];
    usize length = 0;
    length = append_text(output, sizeof(output), length, pilot_flash_header);
    length = append_text(output, sizeof(output), length, message);
    if (usr_was_already_rw)
        length = append_text(output, sizeof(output), length, "\nusr_was_rw=1");
    if (length == 0 || output[length - 1] != '\n') {
        if (length < sizeof(output))
            output[length++] = '\n';
        else
            output[sizeof(output) - 1] = '\n';
    }
    write_result_buffer(output, length);
}

static void emit_battery_failure(int pct, int known)
{
    char output[PILOT_RESULT_CAP];
    usize length = 0;
    length = append_text(output, sizeof(output), length, pilot_flash_header);
    length = append_text(output, sizeof(output), length,
                         known ? "RESULT=FAIL\nreason=battery_low\nbattery_pct="
                               : "RESULT=FAIL\nreason=battery_unknown\nbattery_pct=");
    length = append_signed(output, sizeof(output), length, (long)pct);
    length = append_text(output, sizeof(output), length, "\nmin_battery_pct=");
    length = append_signed(output, sizeof(output), length, (long)PILOT_MIN_BATTERY_PCT);
    length = append_char(output, sizeof(output), length, '\n');
    write_result_buffer(output, length);
}

static void emit_mount_failure(const char *reason, long result)
{
    char output[PILOT_RESULT_CAP];
    usize length = 0;
    length = append_text(output, sizeof(output), length, pilot_flash_header);
    length = append_text(output, sizeof(output), length, "RESULT=FAIL\nreason=");
    length = append_text(output, sizeof(output), length, reason);
    length = append_text(output, sizeof(output), length, "\noperation_rc=");
    length = append_signed(output, sizeof(output), length, result);
    length = append_text(output, sizeof(output), length, "\nstatfs_stage=");
    length = append_signed(output, sizeof(output), length, usr_statfs_stage);
    length = append_text(output, sizeof(output), length, "\nstatfs_rc=");
    length = append_signed(output, sizeof(output), length, usr_statfs_result);
    length = append_text(output, sizeof(output), length, "\nfilesystem_magic=");
    length = append_hex(output, sizeof(output), length, usr_filesystem_magic);
    length = append_text(output, sizeof(output), length, "\nmount_flags=");
    length = append_hex(output, sizeof(output), length, usr_mount_flags);
    length = append_text(output, sizeof(output), length, "\nfree_bytes=");
    length = append_hex(output, sizeof(output), length, usr_free_bytes);
    if (length < sizeof(output))
        output[length++] = '\n';
    else
        output[sizeof(output) - 1] = '\n';
    write_result_buffer(output, length);
}

static int read_mode(char *mode, usize capacity)
{
    long fd = open_file(MODE_PATH, O_RDONLY, 0);
    if (fd < 0) return 0;
    usize total = 0;
    while (total < capacity - 1) {
        long count = read_file(fd, mode + total, capacity - 1 - total);
        if (count < 0) {
            (void)close_file(fd);
            return 0;
        }
        if (count == 0) break;
        total += (usize)count;
    }
    (void)close_file(fd);
    if (total == 0 || total >= capacity - 1) return 0;
    mode[total] = 0;
    while (total > 0 && (mode[total - 1] == '\n' || mode[total - 1] == '\r'))
        mode[--total] = 0;
    return 1;
}

static int window_matches(long fd, usize window_index, int target_patched)
{
    unsigned char buffer[PILOT_AP_MAX_WINDOW_SIZE];
    const struct pilot_patch_window *window = &pilot_patch_windows[window_index];
    const unsigned char *expected = target_patched ? window->after : window->before;
    if (window->length > sizeof(buffer)) return 0;
    if (!pread_exact(fd, buffer, window->length, window->offset)) return 0;
    return bytes_equal(buffer, expected, window->length);
}

static int image_state_mask(long fd, unsigned int *out_mask)
{
    unsigned char buffer[PILOT_AP_MAX_WINDOW_SIZE];
    unsigned int mask = 0u;
    int all_baseline = 1;
    int all_patched = 1;
    for (usize window_index = 0; window_index < PILOT_AP_WINDOW_COUNT; ++window_index) {
        const struct pilot_patch_window *window = &pilot_patch_windows[window_index];
        if (window->length > sizeof(buffer)) return 0;
        if (!pread_exact(fd, buffer, window->length, window->offset)) return 0;
        int is_before = bytes_equal(buffer, window->before, window->length);
        int is_after = bytes_equal(buffer, window->after, window->length);
        if (!is_before && !is_after) return 0;
        if (is_after && !is_before) {
            mask |= (1u << window_index);
            all_baseline = 0;
        } else if (is_before && !is_after) {
            all_patched = 0;
        }
    }
    if (out_mask) *out_mask = mask;
    if (all_baseline) return 1;
    if (all_patched) return 2;
    return 3;
}

static int image_state(long fd)
{
    return image_state_mask(fd, (unsigned int *)0);
}

static int write_mask(long fd, unsigned int target_mask)
{
    static const usize aux_windows[] = {1, 2, 3};
    int w0_patched = (target_mask & 1u) != 0u;
    if (w0_patched) {
        for (usize i = 0; i < 3u; ++i) {
            usize idx = aux_windows[i];
            int patched = ((target_mask >> idx) & 1u) != 0u;
            const struct pilot_patch_window *w = &pilot_patch_windows[idx];
            const unsigned char *src = patched ? w->after : w->before;
            if (!pwrite_exact(fd, src, w->length, w->offset)) return 0;
        }
        if (sync_file(fd) != 0) return 0;
        for (usize i = 0; i < 3u; ++i) {
            usize idx = aux_windows[i];
            int patched = ((target_mask >> idx) & 1u) != 0u;
            if (!window_matches(fd, idx, patched)) return 0;
        }
        const struct pilot_patch_window *w0 = &pilot_patch_windows[0];
        if (!pwrite_exact(fd, w0->after, w0->length, w0->offset)) return 0;
        if (sync_file(fd) != 0) return 0;
        return window_matches(fd, 0, 1);
    } else {
        const struct pilot_patch_window *w0 = &pilot_patch_windows[0];
        if (!pwrite_exact(fd, w0->before, w0->length, w0->offset)) return 0;
        if (sync_file(fd) != 0) return 0;
        if (!window_matches(fd, 0, 0)) return 0;

        for (usize i = 0; i < 3u; ++i) {
            usize idx = aux_windows[i];
            int patched = ((target_mask >> idx) & 1u) != 0u;
            const struct pilot_patch_window *w = &pilot_patch_windows[idx];
            const unsigned char *src = patched ? w->after : w->before;
            if (!pwrite_exact(fd, src, w->length, w->offset)) return 0;
        }
        if (sync_file(fd) != 0) return 0;
        for (usize i = 0; i < 3u; ++i) {
            usize idx = aux_windows[i];
            int patched = ((target_mask >> idx) & 1u) != 0u;
            if (!window_matches(fd, idx, patched)) return 0;
        }
        return 1;
    }
}

static int is_valid_aarch64_elf64(const unsigned char *hdr, usize size)
{
    if (size < 64u) return 0;
    if (hdr[0] != 0x7fu || hdr[1] != 'E' || hdr[2] != 'L' || hdr[3] != 'F') return 0;
    if (hdr[4] != 2u || hdr[5] != 1u) return 0; /* ELFCLASS64, ELFDATA2LSB */
    unsigned int machine = (unsigned int)hdr[18] | ((unsigned int)hdr[19] << 8u);
    return machine == 183u; /* EM_AARCH64 */
}

static long install_bootstrap_mode(int allow_replace, int *out_created)
{
    unsigned char source_buffer[1024], target_buffer[1024];
    unsigned char source_sha[32], tmp_sha[32], final_sha[32];
    if (out_created) *out_created = 0;

    long source = open_file(PILOT_SOURCE_PATH, O_RDONLY, 0);
    if (source < 0) return source;
    long source_size = file_size(source);
    if (source_size < 64 || source_size > 65536) {
        (void)close_file(source);
        return -1005;
    }
    if (!pread_exact(source, source_buffer, 64u, 0) ||
        !is_valid_aarch64_elf64(source_buffer, 64u)) {
        (void)close_file(source);
        return -1006;
    }
    if (!sha256_fd(source, (u64)source_size, source_sha)) {
        (void)close_file(source);
        return -1003;
    }
    if (pilot_plan_has_sha256 &&
        !bytes_equal(source_sha, pilot_plan_pilot_sha256, 32u)) {
        (void)close_file(source);
        return -1009; /* source pilot.so disagrees with pinned SHA-256 */
    }

    int existed = 0;
    long existing = open_file(PILOT_BOOTSTRAP_PATH, O_RDONLY, 0);
    if (existing >= 0) {
        existed = 1;
        int matches = file_size_equals(existing, (u64)source_size);
        for (usize off = 0; matches && off < (usize)source_size;) {
            usize count = (usize)source_size - off;
            if (count > sizeof(source_buffer)) count = sizeof(source_buffer);
            matches = pread_exact(source, source_buffer, count, off) &&
                      pread_exact(existing, target_buffer, count, off) &&
                      bytes_equal(source_buffer, target_buffer, count);
            off += count;
        }
        (void)close_file(existing);
        if (matches) {
            (void)close_file(source);
            return 0;
        }
        if (!allow_replace) {
            (void)close_file(source);
            return -1001;
        }
    } else if (existing != -ENOENT) {
        (void)close_file(source);
        return existing;
    }

    (void)unlink_file(PILOT_BOOTSTRAP_TMP_PATH);
    long tmp_fd = open_file(PILOT_BOOTSTRAP_TMP_PATH, O_RDWR | O_CREAT | O_EXCL, 0644);
    if (tmp_fd < 0) {
        (void)close_file(source);
        return tmp_fd;
    }

    int ok = 1;
    for (usize off = 0; ok && off < (usize)source_size;) {
        usize count = (usize)source_size - off;
        if (count > sizeof(source_buffer)) count = sizeof(source_buffer);
        ok = pread_exact(source, source_buffer, count, off) &&
             pwrite_exact(tmp_fd, source_buffer, count, off);
        off += count;
    }
    long result = ok ? sync_file(tmp_fd) : -1002;
    if (!result && !file_size_equals(tmp_fd, (u64)source_size)) result = -1003;
    if (!result) {
        if (!sha256_fd(tmp_fd, (u64)source_size, tmp_sha) ||
            !bytes_equal(tmp_sha, source_sha, 32u) ||
            (pilot_plan_has_sha256 && !bytes_equal(tmp_sha, pilot_plan_pilot_sha256, 32u))) {
            result = -1004;
        }
    }
    for (usize off = 0; !result && off < (usize)source_size;) {
        usize count = (usize)source_size - off;
        if (count > sizeof(source_buffer)) count = sizeof(source_buffer);
        if (!pread_exact(source, source_buffer, count, off) ||
            !pread_exact(tmp_fd, target_buffer, count, off) ||
            !bytes_equal(source_buffer, target_buffer, count)) {
            result = -1004;
        }
        off += count;
    }
    (void)close_file(tmp_fd);
    if (result) {
        (void)unlink_file(PILOT_BOOTSTRAP_TMP_PATH);
        (void)close_file(source);
        return result;
    }

    result = rename_file(PILOT_BOOTSTRAP_TMP_PATH, PILOT_BOOTSTRAP_PATH);
    if (result < 0) {
        (void)unlink_file(PILOT_BOOTSTRAP_TMP_PATH);
        (void)close_file(source);
        return result;
    }
    if (!existed && out_created) *out_created = 1;

    long dsync = sync_dir(PILOT_USR_LIB_DIR);
    if (dsync < 0) {
        (void)close_file(source);
        return dsync;
    }

    long verify_fd = open_file(PILOT_BOOTSTRAP_PATH, O_RDONLY, 0);
    if (verify_fd < 0) {
        (void)close_file(source);
        return verify_fd;
    }
    if (!file_size_equals(verify_fd, (u64)source_size)) result = -1007;
    if (!result) {
        if (!sha256_fd(verify_fd, (u64)source_size, final_sha) ||
            !bytes_equal(final_sha, source_sha, 32u) ||
            (pilot_plan_has_sha256 && !bytes_equal(final_sha, pilot_plan_pilot_sha256, 32u))) {
            result = -1008;
        }
    }
    for (usize off = 0; !result && off < (usize)source_size;) {
        usize count = (usize)source_size - off;
        if (count > sizeof(source_buffer)) count = sizeof(source_buffer);
        if (!pread_exact(source, source_buffer, count, off) ||
            !pread_exact(verify_fd, target_buffer, count, off) ||
            !bytes_equal(source_buffer, target_buffer, count)) {
            result = -1008;
        }
        off += count;
    }
    (void)close_file(verify_fd);
    (void)close_file(source);
    return result;
}

static long install_bootstrap(int *out_created)
{
    return install_bootstrap_mode(0, out_created);
}

/* Stage /usr/lib/pilot.so.new -> fsync -> full SHA-256 readback verify (no rename yet). */
static long stage_pilot_new_verified(unsigned char expected_sha_out[32], u64 *size_out)
{
    unsigned char buf[1024];
    long source = open_file(PILOT_SOURCE_PATH, O_RDONLY, 0);
    if (source < 0) return source;
    long source_size = file_size(source);
    if (source_size < 64 || source_size > 65536) {
        (void)close_file(source);
        return -1005;
    }
    if (!pread_exact(source, buf, 64u, 0) ||
        !is_valid_aarch64_elf64(buf, 64u)) {
        (void)close_file(source);
        return -1006;
    }

    (void)unlink_file(PILOT_BOOTSTRAP_NEW_PATH);
    long new_fd = open_file(PILOT_BOOTSTRAP_NEW_PATH, O_RDWR | O_CREAT | O_EXCL, 0644);
    if (new_fd < 0) {
        (void)close_file(source);
        return new_fd;
    }

    pilot_sha256_ctx ctx;
    pilot_sha256_init(&ctx);
    int ok = 1;
    for (usize off = 0; ok && off < (usize)source_size;) {
        usize count = (usize)source_size - off;
        if (count > sizeof(buf)) count = sizeof(buf);
        ok = pread_exact(source, buf, count, off);
        if (ok) {
            pilot_sha256_update(&ctx, buf, (unsigned long)count);
            ok = pwrite_exact(new_fd, buf, count, off);
        }
        off += count;
    }
    (void)close_file(source);

    unsigned char exp_sha[32], rb_sha[32];
    pilot_sha256_final(&ctx, exp_sha);

    long rc = ok ? sync_file(new_fd) : -1002;
    if (!rc && pilot_plan_has_sha256 &&
        !bytes_equal(exp_sha, pilot_plan_pilot_sha256, 32u)) {
        rc = -1009; /* source pilot.so disagrees with pinned SHA-256 */
    }
    if (!rc && !sha256_fd(new_fd, (u64)source_size, rb_sha)) {
        rc = -1003;
    }
    if (!rc && !bytes_equal(rb_sha, exp_sha, 32u)) {
        rc = -1004; /* corrupt readback SHA-256 on pilot.so.new */
    }
    (void)close_file(new_fd);
    if (rc < 0) {
        (void)unlink_file(PILOT_BOOTSTRAP_NEW_PATH);
        return rc;
    }
    for (usize i = 0; i < 32u; ++i) expected_sha_out[i] = exp_sha[i];
    if (size_out) *size_out = (u64)source_size;
    return 0;
}

/* Stage /usr/lib/appFw.so.pilot.new -> fsync -> full SHA-256 readback verify.
 * NEVER opens original /usr/lib/appFw.so for writing! */
static long stage_appfw_new_verified(int target_patched, unsigned char expected_sha_out[32])
{
    unsigned char buf[4096];
    long src_fd = open_file(APPFW_PATH, O_RDONLY, 0);
    if (src_fd < 0) return src_fd;
    if (!file_size_equals(src_fd, pilot_ap_file_size)) {
        (void)close_file(src_fd);
        return -3001;
    }

    (void)unlink_file(PILOT_APPFW_NEW_PATH);
    long dst_fd = open_file(PILOT_APPFW_NEW_PATH, O_RDWR | O_CREAT | O_EXCL, 0644);
    if (dst_fd < 0) {
        (void)close_file(src_fd);
        return dst_fd;
    }

    pilot_sha256_ctx ctx;
    pilot_sha256_init(&ctx);

    int ok = 1;
    u64 off = 0;
    while (ok && off < pilot_ap_file_size) {
        usize chunk = sizeof(buf);
        if (pilot_ap_file_size - off < (u64)chunk)
            chunk = (usize)(pilot_ap_file_size - off);
        if (!pread_exact(src_fd, buf, chunk, off)) {
            ok = 0;
            break;
        }
        /* Apply all 4 target patch windows into RAM buffer before writing .new */
        for (usize w = 0; w < PILOT_AP_WINDOW_COUNT; ++w) {
            const struct pilot_patch_window *win = &pilot_patch_windows[w];
            u64 w_start = win->offset;
            u64 w_end = w_start + (u64)win->length;
            u64 c_end = off + (u64)chunk;
            if (w_start < c_end && off < w_end) {
                u64 ov_start = (w_start > off) ? w_start : off;
                u64 ov_end = (w_end < c_end) ? w_end : c_end;
                const unsigned char *rep = target_patched ? win->after : win->before;
                for (u64 p = ov_start; p < ov_end; ++p) {
                    buf[p - off] = rep[p - w_start];
                }
            }
        }
        pilot_sha256_update(&ctx, buf, (unsigned long)chunk);
        if (!pwrite_exact(dst_fd, buf, chunk, off)) {
            ok = 0;
            break;
        }
        off += (u64)chunk;
    }
    (void)close_file(src_fd);

    unsigned char exp_sha[32], rb_sha[32];
    pilot_sha256_final(&ctx, exp_sha);

    long rc = ok ? sync_file(dst_fd) : -3002;
    if (!rc && pilot_plan_has_sha256) {
        const unsigned char *pinned = target_patched
            ? pilot_plan_patched_sha256 : pilot_plan_stock_sha256;
        if (!bytes_equal(exp_sha, pinned, 32u))
            rc = -3003; /* staged image disagrees with pinned target SHA-256 */
    }
    if (!rc && !sha256_fd(dst_fd, pilot_ap_file_size, rb_sha)) {
        rc = -3004;
    }
    if (!rc && !bytes_equal(rb_sha, exp_sha, 32u)) {
        rc = -3005; /* corrupt readback SHA-256 on appFw.so.pilot.new */
    }
    if (!rc) {
        unsigned int target_mask = target_patched ? 0xfu : 0x0u;
        unsigned int got_mask = 0u;
        int st = image_state_mask(dst_fd, &got_mask);
        if (st != (target_patched ? 2 : 1) || got_mask != target_mask)
            rc = -3006;
    }
    (void)close_file(dst_fd);

    if (rc < 0) {
        (void)unlink_file(PILOT_APPFW_NEW_PATH);
        return rc;
    }
    for (usize i = 0; i < 32u; ++i) expected_sha_out[i] = exp_sha[i];
    return 0;
}

static int wbi_is_magic(const unsigned char *b)
{
    return b[0] == 'W' && b[1] == 'B' && b[2] == 'I' && b[3] == '2';
}

static int wbi_is_all_zero(const unsigned char *b)
{
    for (usize i = 0; i < PILOT_WBI_HDR_SIZE; ++i) {
        if (b[i] != 0)
            return 0;
    }
    return 1;
}

static long save_wbi_backup_atomic(const char *path, const char *tmp_path,
                                   const char *parent_dir, const unsigned char *hdr,
                                   int preserve_existing, int *out_created)
{
    unsigned char check[PILOT_WBI_HDR_SIZE];
    if (out_created) *out_created = 0;
    int existed = 0;
    if (preserve_existing) {
        long rfd = open_file(path, O_RDONLY, 0);
        if (rfd >= 0) {
            existed = 1;
            int valid = file_size_equals(rfd, PILOT_WBI_HDR_SIZE) &&
                        pread_exact(rfd, check, PILOT_WBI_HDR_SIZE, 0) &&
                        wbi_is_magic(check);
            (void)close_file(rfd);
            if (valid)
                return 0;
        }
    }
    if (tmp_path) {
        (void)unlink_file(tmp_path);
        long fd = open_file(tmp_path, O_RDWR | O_CREAT | O_EXCL, 0644);
        if (fd < 0) return fd;
        int ok = pwrite_exact(fd, hdr, PILOT_WBI_HDR_SIZE, 0);
        long rc = ok ? sync_file(fd) : -2002;
        if (!rc && (!pread_exact(fd, check, PILOT_WBI_HDR_SIZE, 0) ||
                    !bytes_equal(check, hdr, PILOT_WBI_HDR_SIZE)))
            rc = -2003;
        (void)close_file(fd);
        if (rc < 0) {
            (void)unlink_file(tmp_path);
            return rc;
        }
        rc = rename_file(tmp_path, path);
        if (rc < 0) {
            (void)unlink_file(tmp_path);
            return rc;
        }
        if (!existed && out_created) *out_created = 1;
        if (parent_dir) {
            long drc = sync_dir(parent_dir);
            if (drc < 0) return drc;
        }
        return 0;
    }
    long fd = open_file(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return fd;
    int ok = pwrite_exact(fd, hdr, PILOT_WBI_HDR_SIZE, 0);
    long rc = ok ? sync_file(fd) : -2002;
    if (!rc && (!pread_exact(fd, check, PILOT_WBI_HDR_SIZE, 0) ||
                !bytes_equal(check, hdr, PILOT_WBI_HDR_SIZE)))
        rc = -2003;
    (void)close_file(fd);
    if (!rc && out_created) *out_created = 1;
    return rc;
}

static int read_valid_wbi_backup(const char *path, unsigned char *out_hdr)
{
    long rfd = open_file(path, O_RDONLY, 0);
    if (rfd < 0) return 0;
    int valid = file_size_equals(rfd, PILOT_WBI_HDR_SIZE) &&
                pread_exact(rfd, out_hdr, PILOT_WBI_HDR_SIZE, 0) &&
                wbi_is_magic(out_hdr);
    (void)close_file(rfd);
    return valid;
}

static int hdr_is_partial_zero_of(const unsigned char *hdr, const unsigned char *bak)
{
    int any_zeroed = 0;
    for (usize i = 0; i < PILOT_WBI_HDR_SIZE; ++i) {
        if (hdr[i] != 0 && hdr[i] != bak[i])
            return 0;
        if (hdr[i] == 0 && bak[i] != 0)
            any_zeroed = 1;
    }
    return any_zeroed;
}

static int wbi_is_recoverable_partial_zero(const unsigned char *hdr,
                                           unsigned char *intact_bak_out,
                                           int *has_intact_bak)
{
    unsigned char bak[PILOT_WBI_HDR_SIZE];
    if (has_intact_bak) *has_intact_bak = 0;

    if (read_valid_wbi_backup(PILOT_WBI_TMP_BACKUP_PATH, bak) &&
        hdr_is_partial_zero_of(hdr, bak)) {
        if (intact_bak_out) {
            for (usize i = 0; i < PILOT_WBI_HDR_SIZE; ++i) intact_bak_out[i] = bak[i];
        }
        if (has_intact_bak) *has_intact_bak = 1;
        return 1;
    }
    if (read_valid_wbi_backup(PILOT_WBI_BACKUP_PATH, bak)) {
        if (hdr_is_partial_zero_of(hdr, bak)) {
            if (intact_bak_out) {
                for (usize i = 0; i < PILOT_WBI_HDR_SIZE; ++i) intact_bak_out[i] = bak[i];
            }
            if (has_intact_bak) *has_intact_bak = 1;
            return 1;
        }
        if (hdr[0] == 0 && hdr[1] == 0 && hdr[2] == 0 && hdr[3] == 0) {
            return 1;
        }
    }
    return 0;
}

static long preflight_and_backup_wbi(int *out_state, int *out_created_usr_bak)
{
    unsigned char hdr[PILOT_WBI_HDR_SIZE];
    unsigned char intact_bak[PILOT_WBI_HDR_SIZE];
    if (out_state) *out_state = 0;
    if (out_created_usr_bak) *out_created_usr_bak = 0;

    long fd = open_file(PILOT_WBI_DEV_PATH, O_RDWR, 0);
    if (fd < 0) {
#ifdef PILOT_FLASH_TEST
        if (fd == -ENOENT) {
            if (out_state) *out_state = 2;
            return 0;
        }
#endif
        return fd;
    }

    if (!pread_exact(fd, hdr, PILOT_WBI_HDR_SIZE, 0)) {
        (void)close_file(fd);
        return -2000;
    }
    (void)close_file(fd);

    if (wbi_is_all_zero(hdr)) {
        if (out_state) *out_state = 0;
        return 0;
    }

    int has_intact = 0;
    if (wbi_is_recoverable_partial_zero(hdr, intact_bak, &has_intact)) {
        if (has_intact) {
            (void)save_wbi_backup_atomic(PILOT_WBI_TMP_BACKUP_PATH,
                                         PILOT_WBI_TMP_BACKUP_TMP_PATH,
                                         (const char *)0, intact_bak, 0, (int *)0);
        }
        if (out_state) *out_state = 1;
        return 0;
    }

    if (!wbi_is_magic(hdr)) {
        return -2001;
    }

    long bak_rc = save_wbi_backup_atomic(PILOT_WBI_BACKUP_PATH,
                                         PILOT_WBI_BACKUP_TMP_PATH,
                                         PILOT_USR_LIB_DIR, hdr, 1,
                                         out_created_usr_bak);
    if (bak_rc < 0) return bak_rc;

    long tmp_rc = save_wbi_backup_atomic(PILOT_WBI_TMP_BACKUP_PATH,
                                         PILOT_WBI_TMP_BACKUP_TMP_PATH,
                                         (const char *)0, hdr, 0, (int *)0);
    if (tmp_rc < 0) {
        if (out_created_usr_bak && *out_created_usr_bak) {
            (void)unlink_file(PILOT_WBI_BACKUP_PATH);
            (void)sync_dir(PILOT_USR_LIB_DIR);
            *out_created_usr_bak = 0;
        }
        return tmp_rc;
    }

    if (out_state) *out_state = 1;
    return 0;
}

static void cleanup_created_artifacts(int created_pilot, int created_wbi_bak, int clean_tmp_wbi)
{
    int dirty_dir = 0;
    if (clean_tmp_wbi) {
        (void)unlink_file(PILOT_WBI_TMP_BACKUP_PATH);
        (void)unlink_file(PILOT_WBI_TMP_BACKUP_TMP_PATH);
    }
    if (created_pilot) {
        (void)unlink_file(PILOT_BOOTSTRAP_PATH);
        dirty_dir = 1;
    }
    if (created_wbi_bak) {
        (void)unlink_file(PILOT_WBI_BACKUP_PATH);
        dirty_dir = 1;
    }
    if (dirty_dir)
        (void)sync_dir(PILOT_USR_LIB_DIR);
}

static long zero_wbi_header(void)
{
    unsigned char zeros[PILOT_WBI_HDR_SIZE];
    unsigned char verify[PILOT_WBI_HDR_SIZE];

    long fd = open_file(PILOT_WBI_DEV_PATH, O_RDWR, 0);
    if (fd < 0) return fd;

    for (usize i = 0; i < PILOT_WBI_HDR_SIZE; ++i)
        zeros[i] = 0;
    int ok = pwrite_exact(fd, zeros, PILOT_WBI_HDR_SIZE, 0);
    long rc = ok ? sync_file(fd) : -2004;
    if (!rc && (!pread_exact(fd, verify, PILOT_WBI_HDR_SIZE, 0) ||
                !wbi_is_all_zero(verify)))
        rc = -2005;
    (void)close_file(fd);
    return rc;
}

static void run_clear_wbi(void)
{
    long rw_result = remount_usr_rw(1);
    if (rw_result < 0) {
        emit_mount_failure(usr_statfs_stage ? "statfs_preflight" : "remount_rw",
                           rw_result);
        return;
    }
    int wbi_state = 0;
    int created_wbi_bak = 0;
    long wbi_rc = preflight_and_backup_wbi(&wbi_state, &created_wbi_bak);
    if (wbi_rc == 0 && wbi_state == 1) {
        wbi_rc = zero_wbi_header();
        (void)created_wbi_bak;
    } else if (wbi_rc < 0) {
        cleanup_created_artifacts(0, created_wbi_bak, 1);
    }
    long ro_result = remount_usr_ro();
    if (wbi_rc < 0) {
        emit_mount_failure(ro_result < 0 ? "wbi_clear_and_remount_ro" : "wbi_clear",
                           wbi_rc);
        return;
    }
    if (ro_result < 0) {
        emit_result("RESULT=FAIL\nreason=remount_ro\nmode=clear-wbi\nrecovery=do_not_reboot");
        return;
    }
    emit_result(wbi_state == 1
                    ? "RESULT=OK\nmode=clear-wbi\nwbi=cleared\nremount_ro=0"
                    : "RESULT=OK\nmode=clear-wbi\nwbi=already_clear\nremount_ro=0");
}

static void run_restore_wbi(const char *backup_path)
{
    unsigned char hdr[PILOT_WBI_HDR_SIZE];
    unsigned char current[PILOT_WBI_HDR_SIZE];
    unsigned char verify[PILOT_WBI_HDR_SIZE];

    long bfd = open_file(backup_path, O_RDONLY, 0);
    if (bfd < 0) {
        emit_mount_failure("wbi_backup_open", bfd);
        return;
    }
    int ok_read = file_size_equals(bfd, PILOT_WBI_HDR_SIZE) &&
                  pread_exact(bfd, hdr, PILOT_WBI_HDR_SIZE, 0) &&
                  wbi_is_magic(hdr);
    (void)close_file(bfd);
    if (!ok_read) {
        emit_result("RESULT=FAIL\nreason=wbi_backup_invalid");
        return;
    }

    long fd = open_file(PILOT_WBI_DEV_PATH, O_RDWR, 0);
    if (fd < 0) {
        emit_mount_failure("wbi_dev_open", fd);
        return;
    }
    if (!pread_exact(fd, current, PILOT_WBI_HDR_SIZE, 0)) {
        (void)close_file(fd);
        emit_mount_failure("wbi_dev_read", -2008);
        return;
    }
    if (!wbi_is_all_zero(current)) {
        (void)close_file(fd);
        emit_result("RESULT=FAIL\nreason=wbi_dev_not_zero\nmode=restore-wbi");
        return;
    }

    int ok_wr = pwrite_exact(fd, hdr, PILOT_WBI_HDR_SIZE, 0);
    long rc = ok_wr ? sync_file(fd) : -2006;
    if (!rc && (!pread_exact(fd, verify, PILOT_WBI_HDR_SIZE, 0) ||
                !bytes_equal(verify, hdr, PILOT_WBI_HDR_SIZE)))
        rc = -2007;
    (void)close_file(fd);
    if (rc < 0) {
        emit_mount_failure("wbi_restore_write", rc);
        return;
    }
    emit_result("RESULT=OK\nmode=restore-wbi\nwbi=restored");
}

static void run_update_pilot(void)
{
    int batt_pct = -1, batt_known = 0;
    if (!battery_gate_ok(&batt_pct, &batt_known)) {
        emit_battery_failure(batt_pct, batt_known);
        return;
    }
    long rw_result = remount_usr_rw(1);
    if (rw_result < 0) {
        emit_mount_failure(usr_statfs_stage ? "statfs_preflight" : "remount_rw",
                           rw_result);
        return;
    }
    long bootstrap_result = install_bootstrap_mode(1, (int *)0);
    long ro_result = remount_usr_ro();
    if (bootstrap_result) {
        emit_mount_failure(ro_result < 0 ? "bootstrap_and_remount_ro" : "bootstrap_install",
                           bootstrap_result);
        return;
    }
    if (ro_result == -16) {
        emit_result("RESULT=OK\nmode=pilot\natomic=1\nfsync=1\nreadback=OK\nremount_ro=ebusy_in_use");
        return;
    }
    if (ro_result < 0) {
        emit_result("RESULT=FAIL\nreason=remount_ro\nrecovery=do_not_reboot");
        return;
    }
    emit_result("RESULT=OK\nmode=pilot\natomic=1\nfsync=0\nreadback=OK\nremount_ro=0");
}

static long probe_wbi_readonly(u64 *out_hdr4)
{
    unsigned char hdr[PILOT_WBI_HDR_SIZE];
    if (out_hdr4) *out_hdr4 = 0ULL;
    long fd = open_file(PILOT_WBI_DEV_PATH, O_RDONLY, 0);
    if (fd < 0) {
#ifdef PILOT_FLASH_TEST
        if (fd == -ENOENT) return 4;
#endif
        return fd;
    }
    if (!pread_exact(fd, hdr, PILOT_WBI_HDR_SIZE, 0)) {
        (void)close_file(fd);
        return -2000;
    }
    (void)close_file(fd);
    if (out_hdr4) {
        *out_hdr4 = ((u64)hdr[0] << 24) | ((u64)hdr[1] << 16) |
                    ((u64)hdr[2] << 8) | (u64)hdr[3];
    }
    if (wbi_is_all_zero(hdr)) return 0;
    if (wbi_is_recoverable_partial_zero(hdr, (unsigned char *)0, (int *)0)) return 2;
    if (wbi_is_magic(hdr)) return 1;
    return 3;
}

static const char *wbi_probe_label(long probe_rc)
{
    if (probe_rc == 0) return "zero";
    if (probe_rc == 1) return "wbi2";
    if (probe_rc == 2) return "partial_zero";
    if (probe_rc == 3) return "unknown";
    if (probe_rc == 4) return "absent_test";
    return "error";
}

static u64 atomic_required_free_bytes(void)
{
    u64 need = PILOT_ATOMIC_MIN_FREE_BYTES;
    if (pilot_ap_file_size <= (~0ULL) - PILOT_ATOMIC_EXTRA_HEADROOM) {
        u64 by_file = pilot_ap_file_size + PILOT_ATOMIC_EXTRA_HEADROOM;
        if (by_file > need) need = by_file;
    }
    return need;
}

/* Strictly Read-Only Pre-Flight Gate (0 bytes written to NAND!). */
static void run_preflight(void)
{
    int batt_pct = -1, batt_known = 0;
    if (!battery_gate_ok(&batt_pct, &batt_known)) {
        emit_battery_failure(batt_pct, batt_known);
        return;
    }

    long fd = open_file(APPFW_PATH, O_RDONLY, 0);
    if (fd < 0) {
        emit_result("RESULT=FAIL\nmode=preflight\nreason=open_read");
        return;
    }
    if (!file_size_equals(fd, pilot_ap_file_size)) {
        (void)close_file(fd);
        emit_result("RESULT=FAIL\nmode=preflight\nreason=file_size");
        return;
    }
    unsigned int mask = 0u;
    int state = image_state_mask(fd, &mask);
    unsigned char actual_sha[32];
    int sha_read_ok = sha256_fd(fd, pilot_ap_file_size, actual_sha);
    (void)close_file(fd);

    if (!state || !sha_read_ok) {
        emit_result("RESULT=FAIL\nmode=preflight\nreason=patch_windows_unknown");
        return;
    }

    int sha_verified = 0;
    if (pilot_plan_has_sha256) {
        if (state == 1 && bytes_equal(actual_sha, pilot_plan_stock_sha256, 32u))
            sha_verified = 1;
        else if (state == 2 && bytes_equal(actual_sha, pilot_plan_patched_sha256, 32u))
            sha_verified = 1;
        else {
            emit_result("RESULT=FAIL\nmode=preflight\nreason=appfw_sha256_mismatch");
            return;
        }
    }

    (void)read_usr_mount_flags();
    u64 wbi_hdr4 = 0ULL;
    long wbi_probe = probe_wbi_readonly(&wbi_hdr4);
    if (wbi_probe < 0 || wbi_probe == 3) {
        emit_result("RESULT=FAIL\nmode=preflight\nreason=wbi_unknown");
        return;
    }

    int atomic_capable = (usr_statfs_stage == 0 && usr_free_bytes >= atomic_required_free_bytes()) ? 1 : 0;
    char sha_hex[65];
    pilot_sha256_to_hex(actual_sha, sha_hex);

    char output[PILOT_RESULT_CAP];
    usize length = 0;
    length = append_text(output, sizeof(output), length, pilot_flash_header);
    length = append_text(output, sizeof(output), length, "RESULT=OK\nmode=preflight\nnand_writes=0\nstate=");
    length = append_text(output, sizeof(output), length,
                         state == 1 ? "baseline" : (state == 2 ? "patched" : "mixed"));
    length = append_text(output, sizeof(output), length, "\nwindow_mask=");
    length = append_hex(output, sizeof(output), length, (u64)mask);
    length = append_text(output, sizeof(output), length, "\nsha256=");
    length = append_text(output, sizeof(output), length, sha_hex);
    length = append_text(output, sizeof(output), length, "\nsha256_pinned=");
    length = append_signed(output, sizeof(output), length, sha_verified ? 1 : 0);
    length = append_text(output, sizeof(output), length, "\nusr_free=");
    length = append_hex(output, sizeof(output), length, usr_free_bytes);
    length = append_text(output, sizeof(output), length, "\natomic_capable=");
    length = append_signed(output, sizeof(output), length, atomic_capable);
    length = append_text(output, sizeof(output), length, "\nbattery_pct=");
    length = append_signed(output, sizeof(output), length, batt_known ? (long)batt_pct : -1L);
    length = append_text(output, sizeof(output), length, "\nwbi_status=");
    length = append_text(output, sizeof(output), length, wbi_probe_label(wbi_probe));
    length = append_char(output, sizeof(output), length, '\n');
    write_result_buffer(output, length);
}

static void run_check(const char *mode)
{
    long fd = open_file(APPFW_PATH, O_RDONLY, 0);
    if (fd < 0) {
        emit_result("RESULT=FAIL\nreason=open_read");
        return;
    }
    if (!file_size_equals(fd, pilot_ap_file_size)) {
        (void)close_file(fd);
        emit_result("RESULT=FAIL\nreason=file_size");
        return;
    }
    unsigned int mask = 0u;
    int state = image_state_mask(fd, &mask);
    (void)close_file(fd);

    (void)read_usr_mount_flags();
    u64 wbi_hdr4 = 0ULL;
    long wbi_probe = probe_wbi_readonly(&wbi_hdr4);

    if (!state) {
        char output[PILOT_RESULT_CAP];
        usize length = 0;
        length = append_text(output, sizeof(output), length, pilot_flash_header);
        length = append_text(output, sizeof(output), length,
                             "RESULT=FAIL\nreason=patch_windows_unknown\nusr_statfs_stage=");
        length = append_signed(output, sizeof(output), length, usr_statfs_stage);
        length = append_text(output, sizeof(output), length, "\nusr_flags=");
        length = append_hex(output, sizeof(output), length, usr_mount_flags);
        length = append_text(output, sizeof(output), length, "\nusr_free=");
        length = append_hex(output, sizeof(output), length, usr_free_bytes);
        length = append_text(output, sizeof(output), length, "\nwbi_status=");
        length = append_text(output, sizeof(output), length, wbi_probe_label(wbi_probe));
        length = append_text(output, sizeof(output), length, "\nwbi_hdr4=");
        length = append_hex(output, sizeof(output), length, wbi_hdr4);
        length = append_char(output, sizeof(output), length, '\n');
        write_result_buffer(output, length);
        return;
    }
    if (text_is(mode, "check")) {
        char output[PILOT_RESULT_CAP];
        usize length = 0;
        length = append_text(output, sizeof(output), length, pilot_flash_header);
        length = append_text(output, sizeof(output), length, "RESULT=OK\nmode=check\nstate=");
        length = append_text(output, sizeof(output), length,
                             state == 1 ? "baseline" : (state == 2 ? "patched" : "mixed"));
        length = append_text(output, sizeof(output), length, "\nwindow_mask=");
        length = append_hex(output, sizeof(output), length, (u64)mask);
        length = append_text(output, sizeof(output), length, "\nusr_statfs_stage=");
        length = append_signed(output, sizeof(output), length, usr_statfs_stage);
        length = append_text(output, sizeof(output), length, "\nusr_magic=");
        length = append_hex(output, sizeof(output), length, usr_filesystem_magic);
        length = append_text(output, sizeof(output), length, "\nusr_flags=");
        length = append_hex(output, sizeof(output), length, usr_mount_flags);
        length = append_text(output, sizeof(output), length, "\nusr_free=");
        length = append_hex(output, sizeof(output), length, usr_free_bytes);
        length = append_text(output, sizeof(output), length, "\nwbi_status=");
        length = append_text(output, sizeof(output), length, wbi_probe_label(wbi_probe));
        if (wbi_probe < 0) {
            length = append_text(output, sizeof(output), length, "\nwbi_probe_rc=");
            length = append_signed(output, sizeof(output), length, wbi_probe);
        } else {
            length = append_text(output, sizeof(output), length, "\nwbi_hdr4=");
            length = append_hex(output, sizeof(output), length, wbi_hdr4);
        }
        length = append_char(output, sizeof(output), length, '\n');
        write_result_buffer(output, length);
    }
}

static void run_purge(void)
{
    long fd = open_file(APPFW_PATH, O_RDONLY, 0);
    if (fd < 0) {
        emit_result("RESULT=FAIL\nreason=open_read");
        return;
    }
    if (!file_size_equals(fd, pilot_ap_file_size)) {
        (void)close_file(fd);
        emit_result("RESULT=FAIL\nreason=file_size");
        return;
    }
    int state = image_state(fd);
    (void)close_file(fd);
    if (state != 1) {
        emit_result("RESULT=FAIL\nreason=appfw_not_baseline\nmode=purge");
        return;
    }

    long wbi_probe = probe_wbi_readonly((u64 *)0);
    if (wbi_probe < 0) {
        emit_mount_failure("purge_wbi_probe", wbi_probe);
        return;
    }
    if (wbi_probe != 0 && wbi_probe != 4) {
        emit_result("RESULT=FAIL\nreason=wbi_not_clear\nmode=purge");
        return;
    }

    long rw_result = remount_usr_rw(0);
    if (rw_result < 0) {
        emit_mount_failure(usr_statfs_stage ? "statfs_preflight" : "remount_rw",
                           rw_result);
        return;
    }

    long u1 = unlink_file(PILOT_BOOTSTRAP_PATH);
    if (u1 < 0 && u1 != -ENOENT) {
        long ro_result = remount_usr_ro();
        emit_mount_failure(ro_result < 0 ? "purge_pilot_and_remount_ro" : "purge_pilot", u1);
        return;
    }
    (void)unlink_file(PILOT_BOOTSTRAP_TMP_PATH);
    (void)unlink_file(PILOT_BOOTSTRAP_NEW_PATH);
    (void)unlink_file(PILOT_APPFW_NEW_PATH);

    long u2 = unlink_file(PILOT_WBI_BACKUP_PATH);
    if (u2 < 0 && u2 != -ENOENT) {
        long ro_result = remount_usr_ro();
        emit_mount_failure(ro_result < 0 ? "purge_wbi_bak_and_remount_ro" : "purge_wbi_bak", u2);
        return;
    }
    (void)unlink_file(PILOT_WBI_BACKUP_TMP_PATH);

    long dsync = sync_dir(PILOT_USR_LIB_DIR);

    long v1 = open_file(PILOT_BOOTSTRAP_PATH, O_RDONLY, 0);
    if (v1 >= 0) {
        (void)close_file(v1);
        long ro_result = remount_usr_ro();
        emit_mount_failure(ro_result < 0 ? "purge_verify_pilot_and_remount_ro" : "purge_verify_pilot", -17);
        return;
    }
    if (v1 != -ENOENT) {
        long ro_result = remount_usr_ro();
        emit_mount_failure(ro_result < 0 ? "purge_verify_pilot_and_remount_ro" : "purge_verify_pilot", v1);
        return;
    }
    long v2 = open_file(PILOT_WBI_BACKUP_PATH, O_RDONLY, 0);
    if (v2 >= 0) {
        (void)close_file(v2);
        long ro_result = remount_usr_ro();
        emit_mount_failure(ro_result < 0 ? "purge_verify_wbi_and_remount_ro" : "purge_verify_wbi", -17);
        return;
    }
    if (v2 != -ENOENT) {
        long ro_result = remount_usr_ro();
        emit_mount_failure(ro_result < 0 ? "purge_verify_wbi_and_remount_ro" : "purge_verify_wbi", v2);
        return;
    }

    long ro_result = remount_usr_ro();
    if (dsync < 0) {
        emit_mount_failure(ro_result < 0 ? "purge_dirsync_and_remount_ro" : "purge_dirsync", dsync);
        return;
    }
    if (ro_result < 0) {
        emit_result("RESULT=FAIL\nreason=remount_ro\nmode=purge\nrecovery=do_not_reboot");
        return;
    }
    emit_result("RESULT=OK\nmode=purge\nstate=baseline\nbootstrap_removed=1\nwbi_bak_removed=1\nwbi=already_clear\nverify=enoent\nremount_ro=0");
}

/* Full Atomic Write-Verify-Swap (`write-atomic` / `restore-atomic`).
 * NEVER truncates or overwrites /usr/lib/appFw.so in-place:
 *   1. Enforces battery >= 60% and /usr free >= 120 MiB (abort with -ENOSPC before 1 byte written).
 *   2. Preflights & backs up WBI2 header (nflasha5 NOT zeroed yet).
 *   3. Stages /usr/lib/pilot.so.new + /usr/lib/appFw.so.pilot.new -> fsync() -> full SHA-256 readback.
 *   4. ONLY after BOTH staged files pass fsync + SHA-256: atomic rename() both -> dir fsync + sync().
 *   5. Verifies final SHA-256 of /usr/lib/appFw.so (and /usr/lib/pilot.so) on NAND.
 *   6. ONLY THEN zeroes /dev/nflasha5 WBI2 header. */
static void run_write_atomic(int target_patched)
{
    int batt_pct = -1, batt_known = 0;
    if (!battery_gate_ok(&batt_pct, &batt_known)) {
        emit_battery_failure(batt_pct, batt_known);
        return;
    }

    long read_fd = open_file(APPFW_PATH, O_RDONLY, 0);
    if (read_fd < 0) {
        emit_result("RESULT=FAIL\nreason=open_read");
        return;
    }
    if (!file_size_equals(read_fd, pilot_ap_file_size)) {
        (void)close_file(read_fd);
        emit_result("RESULT=FAIL\nreason=file_size");
        return;
    }
    unsigned int before_mask = 0u;
    int before_state = image_state_mask(read_fd, &before_mask);
    unsigned char before_sha[32];
    int before_sha_ok = sha256_fd(read_fd, pilot_ap_file_size, before_sha);
    (void)close_file(read_fd);

    if (before_state == 0 || !before_sha_ok) {
        emit_result("RESULT=FAIL\nreason=patch_windows_unknown");
        return;
    }
    if (pilot_plan_has_sha256) {
        if ((before_state == 1 && !bytes_equal(before_sha, pilot_plan_stock_sha256, 32u)) ||
            (before_state == 2 && !bytes_equal(before_sha, pilot_plan_patched_sha256, 32u))) {
            emit_result("RESULT=FAIL\nreason=appfw_sha256_mismatch");
            return;
        }
    }

    /* Strict >= 120 MiB (or appFw_size + 20 MiB) free-space gate before 1 byte written! */
    long rw_result = remount_usr_rw_min(atomic_required_free_bytes());
    if (rw_result < 0) {
        emit_mount_failure(usr_statfs_stage ? "statfs_preflight" : "remount_rw",
                           rw_result);
        return;
    }

    int wbi_state = 0;
    int created_wbi_bak = 0;
    long wbi_pre_rc = preflight_and_backup_wbi(&wbi_state, &created_wbi_bak);
    if (wbi_pre_rc < 0) {
        cleanup_created_artifacts(0, created_wbi_bak, 1);
        long ro_result = remount_usr_ro();
        emit_mount_failure(ro_result < 0 ? "wbi_preflight_and_remount_ro" : "wbi_preflight",
                           wbi_pre_rc);
        return;
    }

    unsigned char pilot_exp_sha[32];
    u64 pilot_size = 0;
    if (target_patched) {
        long p_rc = stage_pilot_new_verified(pilot_exp_sha, &pilot_size);
        if (p_rc < 0) {
            cleanup_created_artifacts(0, created_wbi_bak, 1);
            long ro_result = remount_usr_ro();
            emit_mount_failure(ro_result < 0 ? "pilot_stage_and_remount_ro" : "pilot_stage_sha256",
                               p_rc);
            return;
        }
    }

    unsigned char appfw_exp_sha[32];
    long a_rc = stage_appfw_new_verified(target_patched, appfw_exp_sha);
    if (a_rc < 0) {
        (void)unlink_file(PILOT_BOOTSTRAP_NEW_PATH);
        cleanup_created_artifacts(0, created_wbi_bak, 1);
        long ro_result = remount_usr_ro();
        emit_mount_failure(ro_result < 0 ? "appfw_stage_and_remount_ro" : "appfw_stage_sha256",
                           a_rc);
        return;
    }

    /* ONLY AFTER both staged files passed fsync + full SHA-256 readback: atomic rename! */
    if (target_patched) {
        long rn_p = rename_file(PILOT_BOOTSTRAP_NEW_PATH, PILOT_BOOTSTRAP_PATH);
        if (rn_p < 0) {
            (void)unlink_file(PILOT_BOOTSTRAP_NEW_PATH);
            (void)unlink_file(PILOT_APPFW_NEW_PATH);
            cleanup_created_artifacts(0, created_wbi_bak, 1);
            long ro_result = remount_usr_ro();
            emit_mount_failure(ro_result < 0 ? "rename_pilot_and_remount_ro" : "rename_pilot",
                               rn_p);
            return;
        }
    }

    long rn_a = rename_file(PILOT_APPFW_NEW_PATH, APPFW_PATH);
    if (rn_a < 0) {
        (void)unlink_file(PILOT_APPFW_NEW_PATH);
        long ro_result = remount_usr_ro();
        emit_mount_failure(ro_result < 0 ? "rename_appfw_and_remount_ro" : "rename_appfw",
                           rn_a);
        return;
    }

    long dsync = sync_dir(PILOT_USR_LIB_DIR);
    sync_all();
    if (dsync < 0) {
        long ro_result = remount_usr_ro();
        emit_mount_failure(ro_result < 0 ? "dirsync_and_remount_ro" : "dirsync", dsync);
        return;
    }

    /* Final NAND readback SHA-256 verification BEFORE touching /dev/nflasha5! */
    {
        unsigned char final_sha[32];
        long vfd = open_file(APPFW_PATH, O_RDONLY, 0);
        int vok = (vfd >= 0 && sha256_fd(vfd, pilot_ap_file_size, final_sha) &&
                   bytes_equal(final_sha, appfw_exp_sha, 32u));
        if (vfd >= 0) (void)close_file(vfd);
        if (!vok) {
            long ro_result = remount_usr_ro();
            emit_mount_failure(ro_result < 0 ? "final_sha_and_remount_ro" : "final_sha256_verify", -3007);
            return;
        }
        if (target_patched) {
            unsigned char p_final_sha[32];
            long pfd = open_file(PILOT_BOOTSTRAP_PATH, O_RDONLY, 0);
            int pok = (pfd >= 0 && sha256_fd(pfd, pilot_size, p_final_sha) &&
                       bytes_equal(p_final_sha, pilot_exp_sha, 32u));
            if (pfd >= 0) (void)close_file(pfd);
            if (!pok) {
                long ro_result = remount_usr_ro();
                emit_mount_failure(ro_result < 0 ? "final_pilot_sha_and_remount_ro" : "final_pilot_sha256", -1008);
                return;
            }
        }
    }

    /* ONLY AFTER final NAND SHA-256 verified: zero WBI2 header on /dev/nflasha5! */
    if (wbi_state == 1) {
        long wbi_rc = zero_wbi_header();
        if (wbi_rc < 0) {
            long ro_result = remount_usr_ro();
            emit_mount_failure(ro_result < 0 ? "wbi_clear_and_remount_ro" : "wbi_clear",
                               wbi_rc);
            return;
        }
    }

    long ro_result = remount_usr_ro();
    if (ro_result < 0) {
        emit_result(target_patched
                        ? "RESULT=FAIL\nreason=remount_ro\nstate=patched\nrecovery=do_not_reboot"
                        : "RESULT=FAIL\nreason=remount_ro\nstate=baseline\nrecovery=do_not_reboot");
        return;
    }

    char output[PILOT_RESULT_CAP];
    usize length = 0;
    length = append_text(output, sizeof(output), length, pilot_flash_header);
    length = append_text(output, sizeof(output), length, "RESULT=OK\nmode=");
    length = append_text(output, sizeof(output), length, target_patched ? "write-atomic" : "restore-atomic");
    length = append_text(output, sizeof(output), length, "\nstate=");
    length = append_text(output, sizeof(output), length, target_patched ? "patched" : "baseline");
    length = append_text(output, sizeof(output), length, "\natomic=1\nsha256=VERIFIED\nwbi=");
    length = append_text(output, sizeof(output), length, wbi_state == 1 ? "cleared" : "already_clear");
    length = append_text(output, sizeof(output), length, "\nremount_ro=0\n");
    write_result_buffer(output, length);
}

static void run_write(const char *mode, int target_patched)
{
    int batt_pct = -1, batt_known = 0;
    if (!battery_gate_ok(&batt_pct, &batt_known)) {
        emit_battery_failure(batt_pct, batt_known);
        return;
    }

    long read_fd = open_file(APPFW_PATH, O_RDONLY, 0);
    if (read_fd < 0) {
        emit_result("RESULT=FAIL\nreason=open_read");
        return;
    }
    if (!file_size_equals(read_fd, pilot_ap_file_size)) {
        (void)close_file(read_fd);
        emit_result("RESULT=FAIL\nreason=file_size");
        return;
    }
    unsigned int before_mask = 0u;
    int before_state = image_state_mask(read_fd, &before_mask);
    (void)close_file(read_fd);

    if (before_state == 0) {
        emit_result("RESULT=FAIL\nreason=patch_windows_unknown");
        return;
    }

    int desired_state = target_patched ? 2 : 1;
    unsigned int desired_mask = target_patched ? 0xfu : 0x0u;

    long rw_result = remount_usr_rw(1);
    if (rw_result < 0) {
        emit_mount_failure(usr_statfs_stage ? "statfs_preflight" : "remount_rw",
                           rw_result);
        return;
    }

    int wbi_state = 0;
    int created_wbi_bak = 0;
    int created_pilot = 0;
    long wbi_pre_rc = preflight_and_backup_wbi(&wbi_state, &created_wbi_bak);
    if (wbi_pre_rc < 0) {
        cleanup_created_artifacts(0, created_wbi_bak, 1);
        long ro_result = remount_usr_ro();
        emit_mount_failure(ro_result < 0 ? "wbi_preflight_and_remount_ro" : "wbi_preflight",
                           wbi_pre_rc);
        return;
    }

    if (target_patched) {
        long bootstrap_result = install_bootstrap(&created_pilot);
        if (bootstrap_result) {
            cleanup_created_artifacts(created_pilot, created_wbi_bak, 1);
            long ro_result = remount_usr_ro();
            emit_mount_failure(ro_result < 0 ? "bootstrap_and_remount_ro" : "bootstrap_install",
                               bootstrap_result);
            return;
        }
    }

    if (wbi_state == 1) {
        long wbi_rc = zero_wbi_header();
        if (wbi_rc < 0) {
            cleanup_created_artifacts(created_pilot, 0, 0);
            long ro_result = remount_usr_ro();
            emit_mount_failure(ro_result < 0 ? "wbi_clear_and_remount_ro" : "wbi_clear",
                               wbi_rc);
            return;
        }
    }

    if (before_state == desired_state) {
        long ro_result = remount_usr_ro();
        if (ro_result < 0) {
            emit_result(target_patched
                            ? "RESULT=FAIL\nreason=remount_ro\nstate=patched\nrecovery=do_not_reboot"
                            : "RESULT=FAIL\nreason=remount_ro\nstate=baseline\nrecovery=do_not_reboot");
            return;
        }
        if (target_patched) {
            emit_result(wbi_state == 1
                            ? "RESULT=OK\nmode=write\nstate=patched\nalready=1\nwbi=cleared\nremount_ro=0"
                            : "RESULT=OK\nmode=write\nstate=patched\nalready=1\nwbi=already_clear\nremount_ro=0");
        } else {
            emit_result(wbi_state == 1
                            ? "RESULT=OK\nmode=restore\nstate=baseline\nalready=1\nwbi=cleared\nremount_ro=0"
                            : "RESULT=OK\nmode=restore\nstate=baseline\nalready=1\nwbi=already_clear\nremount_ro=0");
        }
        return;
    }

    long fd = open_file(APPFW_PATH, O_RDWR, 0);
    if (fd < 0) {
        cleanup_created_artifacts(created_pilot, 0, 0);
        long ro_result = remount_usr_ro();
        emit_result(ro_result < 0
                        ? "RESULT=FAIL\nreason=open_rw_and_remount_ro"
                        : "RESULT=FAIL\nreason=open_rw");
        return;
    }

    unsigned int mask_after_open = 0u;
    int state_after_open = image_state_mask(fd, &mask_after_open);
    if (state_after_open != before_state || mask_after_open != before_mask) {
        (void)close_file(fd);
        cleanup_created_artifacts(created_pilot, 0, 0);
        long ro_result = remount_usr_ro();
        emit_result(ro_result < 0
                        ? "RESULT=FAIL\nreason=state_changed_and_remount_ro"
                        : "RESULT=FAIL\nreason=state_changed");
        return;
    }

    int write_ok = write_mask(fd, desired_mask);
    unsigned int mask_after_write = 0u;
    int state_after_write = image_state_mask(fd, &mask_after_write);
    int sha_ok = 1;
    if (write_ok && state_after_write == desired_state && mask_after_write == desired_mask &&
        pilot_plan_has_sha256) {
        unsigned char after_sha[32];
        const unsigned char *pinned = target_patched
            ? pilot_plan_patched_sha256 : pilot_plan_stock_sha256;
        sha_ok = sha256_fd(fd, pilot_ap_file_size, after_sha) &&
                 bytes_equal(after_sha, pinned, 32u);
    }
    if (!write_ok || state_after_write != desired_state || mask_after_write != desired_mask || !sha_ok) {
        int rollback_ok = write_mask(fd, before_mask);
        unsigned int rollback_mask = 0u;
        int rollback_state = image_state_mask(fd, &rollback_mask);
        (void)close_file(fd);
        if (rollback_ok && rollback_state == before_state && rollback_mask == before_mask)
            cleanup_created_artifacts(created_pilot, 0, 0);
        long ro_result = remount_usr_ro();
        if (!rollback_ok || rollback_state != before_state || rollback_mask != before_mask)
            emit_result("RESULT=FAIL\nreason=rollback_failed\nrecovery=do_not_reboot");
        else if (ro_result < 0)
            emit_result("RESULT=FAIL\nreason=remount_ro_after_rollback\nstate=restored\nrecovery=do_not_reboot");
        else
            emit_result("RESULT=FAIL\nreason=write_or_readback\nstate=restored");
        return;
    }

    (void)close_file(fd);
    long ro_result = remount_usr_ro();
    if (ro_result < 0) {
        emit_result(target_patched
                        ? "RESULT=FAIL\nreason=remount_ro\nstate=patched\nrecovery=do_not_reboot"
                        : "RESULT=FAIL\nreason=remount_ro\nstate=baseline\nrecovery=do_not_reboot");
        return;
    }
    char output[PILOT_RESULT_CAP];
    usize length = 0;
    length = append_text(output, sizeof(output), length, pilot_flash_header);
    length = append_text(output, sizeof(output), length, "RESULT=OK\nmode=");
    length = append_text(output, sizeof(output), length, target_patched ? "write" : "restore");
    length = append_text(output, sizeof(output), length, "\nstate=");
    length = append_text(output, sizeof(output), length, target_patched ? "patched" : "baseline");
    if (before_state == 3)
        length = append_text(output, sizeof(output), length, "\nrecovered_mixed=1");
    length = append_text(output, sizeof(output), length, "\nwindows=4\nbarrier=2stage\nfsync=0\nreadback=OK\nwbi=");
    length = append_text(output, sizeof(output), length, wbi_state == 1 ? "cleared" : "already_clear");
    length = append_text(output, sizeof(output), length, "\nremount_ro=0");
    if (pilot_plan_has_sha256)
        length = append_text(output, sizeof(output), length, "\nsha256=VERIFIED");
    if (usr_was_already_rw)
        length = append_text(output, sizeof(output), length, "\nusr_was_rw=1");
    length = append_char(output, sizeof(output), length, '\n');
    write_result_buffer(output, length);
    (void)mode;
}

#ifdef PILOT_FLASH_HOST_TEST
void pilot_flash_run_once(void)
#else
__attribute__((visibility("default"), used))
void _init(void)
#endif
{
    char mode[24];
    pilot_plan_has_sha256 = 0;
    if (!read_mode(mode, sizeof(mode))) {
        emit_result("RESULT=FAIL\nreason=no_mode");
        return;
    }
    if ((text_is(mode, "check") || text_is(mode, "preflight") ||
         text_is(mode, "write") || text_is(mode, "restore") ||
         text_is(mode, "write-atomic") || text_is(mode, "restore-atomic") ||
         text_is(mode, "purge")) &&
        !load_patch_plan()) {
        emit_result("RESULT=FAIL\nreason=invalid_plan");
        return;
    }
    if (text_is(mode, "preflight")) {
        run_preflight();
    } else if (text_is(mode, "check")) {
        run_check(mode);
    } else if (text_is(mode, "write")) {
        run_write(mode, 1);
    } else if (text_is(mode, "restore")) {
        run_write(mode, 0);
    } else if (text_is(mode, "write-atomic")) {
        run_write_atomic(1);
    } else if (text_is(mode, "restore-atomic")) {
        run_write_atomic(0);
    } else if (text_is(mode, "pilot")) {
        run_update_pilot();
    } else if (text_is(mode, "clear-wbi")) {
        run_clear_wbi();
    } else if (text_is(mode, "restore-wbi")) {
        run_restore_wbi(PILOT_WBI_BACKUP_PATH);
    } else if (text_is(mode, "restore-wbi-host")) {
        run_restore_wbi(PILOT_WBI_HOST_PATH);
    } else if (text_is(mode, "purge")) {
        run_purge();
    } else {
        emit_result("RESULT=FAIL\nreason=unknown_mode");
    }
}
