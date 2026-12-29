/*
 * heal_bkid_c2.c -- Wave 45 Standalone Opt-In BKID RAM Mirror Sanitizer (`heal_bkid_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, CXD90057 CP)
 *
 * Purpose:
 *   Recovers cameras that ran pre-v45.0 `--precap` (which wrote to BKID RAM mirror
 *   `0x01A53494..0x01A53497`, Issue #17) or pre-v45.0 `--unfilter-lens` (which wrote
 *   to BKID RAM mirror `0x01AC56D6..0x01AC56D7`, BK4 0x0003:00AF) WITHOUT requiring
 *   a NAND reflash or factory reset.
 *
 *   Restores ONLY those 6 exact bytes back to factory Ver. 2.01 defaults:
 *     - Site 0: `0x01A53494..0x01A53497` -> `00 00 00 00`
 *     - Site 1: `0x01AC56D6..0x01AC56D7` -> `64 A6` (`100, 166` ms, preserving `0x01AC56D4..D5`)
 *   Then executes `_Z20sen_control_cache_cpimj(1, ...)` and DMA readback verification so
 *   Sony's next clean power-off syncs the exact factory Ver. 2.01 defaults cleanly back.
 *
 *   - LEVEL=16 (`apply`):     Verifies 5 Ver. 2.01 `cpapp-b.bin` guards, accepts stock OR
 *                             known pre-v45.0 dirty values, heals dirty bytes to factory
 *                             Ver. 2.01 defaults, flushes CP cache, verifies readback.
 *   - LEVEL=17 (`put back`):  100% READ-ONLY audit (0 `sen_dma_transfer(1, ...)` calls!).
 *                             Verifies 5 guards and reports whether both BKID sites match
 *                             factory Ver. 2.01 stock.
 *
 * Strict Safety:
 *   - ZERO `Backup_write` / NVRAM calls, ZERO NAND writes, ZERO `LICENSE_TYPE_*` touches.
 *   - Freestanding AArch64 PIC, 0 ARMv8.1 LSE, 0 FP/SIMD regs, <= 65,520 B.
 *   - Emits exact CT6 `readcheck 1 level 16/17` format for `ct6_level1_run.py` & `one_session.py`.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef LEVEL
#define LEVEL 16
#endif

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

#if defined(HOST_TEST) && !defined(HEAL_BKID_GUARDS_H)
#  if defined(__has_include)
#    if __has_include("heal_bkid_guards.h")
#      include "heal_bkid_guards.h"
#    endif
#  endif
#  ifndef HEAL_BKID_GUARDS_H
#    define HEAL_BKID_GUARDS_H
/* Clean-room synthetic guards for firmware-free CI HOST_TEST (0 Sony firmware bytes). */
#    define HEAL_N_GUARDS 5u
struct heal_guard { u32 address; u32 len; u8 bytes[16]; };
static const struct heal_guard HEAL_GUARDS[5] = {
    { 0x004a0264u, 16u, { 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f } },
    { 0x00b370fau,  6u, { 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
    { 0x0110f588u, 16u, { 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f } },
    { 0x01ac56d8u,  6u, { 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
    { 0x01ac56e6u,  6u, { 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
};
#  endif
#else
#  include "heal_bkid_guards.h"
#endif

#define RESULT_PATH      "/tmp_wbshd/readcheck_result.txt"
#define CP_PAGE          4096u
#define RAM_LO           0x400000000ULL
#define RAM_HI           0x500000000ULL
#define CP_LO            0x00108000ULL
#define CP_HI            0x10000000ULL

#define SITE0_ADDR       0x01A53494u
#define SITE0_LINE       0x01A53480u
#define SITE0_OFF        0x14u
#define SITE1_ADDR       0x01AC56D4u
#define SITE1_LINE       0x01AC56C0u
#define SITE1_OFF        0x14u

#define STOCK_MS0        100u /* 0x64 */
#define STOCK_MS1        166u /* 0xA6 */

#ifdef HOST_TEST
extern int host_out_write(const void *buf, u64 len);
extern int host_cp_read(u64 base, u32 len, u8 *out);
extern int host_cp_write(u64 base, u32 len, const u8 *in);
extern int host_cp_ccache(int dir, u64 addr, u32 len);
#else
#define AT_FDCWD_        (-100)
#define O_WRONLY_        1
#define O_RDWR_SYNC_     (2 | 0x101000)
#define O_CREAT_         0x40
#define O_EXCL_          0x80
#define PROT_RW_         3
#define MAP_SHARED_      1
#define SYS_openat_      56
#define SYS_close_       57
#define SYS_write_       64
#define SYS_geteuid_     175
#define SYS_munmap_      215
#define SYS_mmap_        222

extern u64 cam_dmm_alloc(u32 size, u32 *handle) __asm__("_Z9dmm_allocjPj");
extern u64 cam_dmm_free(u32 handle) __asm__("_Z8dmm_freej");
extern u32 sen_dma_transfer(u32 dir, u64 src, u64 dst, u32 size);
extern int sen_control_cache_cp(int dir, u64 addr, u32 size) __asm__("_Z20sen_control_cache_cpimj");

static inline i64 sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
    register i64 x8 __asm__("x8") = nr;
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    register i64 x4 __asm__("x4") = a4;
    register i64 x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory");
    return x0;
}

static int g_out_fd = -1;
static u64 g_dmm_phys = 0;
static volatile u8 *g_dmm_buf = 0;
#endif

static u32 g_written = 0;

static void out_raw(const void *buf, u64 len) {
#ifdef HOST_TEST
    if (host_out_write(buf, len) == 0) g_written += (u32)len;
#else
    if (g_out_fd >= 0) {
        i64 r = sc6(SYS_write_, g_out_fd, (i64)buf, (i64)len, 0, 0, 0);
        if (r > 0) g_written += (u32)r;
    }
#endif
}

static void puts_(const char *s) {
    u64 n = 0;
    while (s[n]) n++;
    if (n) out_raw(s, n);
}

static void putnum(u64 v) {
    char tmp[24], rev[24];
    u32 n = 0;
    if (v == 0) { puts_("0"); return; }
    while (v > 0 && n < 22u) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    for (u32 i = 0; i < n; i++) rev[i] = tmp[n - 1u - i];
    out_raw(rev, n);
}

static void puthex(const u8 *b, u32 n) {
    static const char H[] = "0123456789abcdef";
    char o[2];
    for (u32 i = 0; i < n; i++) {
        o[0] = H[b[i] >> 4];
        o[1] = H[b[i] & 0xf];
        out_raw(o, 2);
    }
}

static void put32(const char *what, u32 v) {
    u8 b[4] = { (u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v };
    puts_(what); puts_(" 0x"); puthex(b, 4);
}

__attribute__((noinline))
static int cp_read_line(u64 base, u8 out64[64]) {
    if ((base & 63ULL) || base < CP_LO || base + 64ULL > CP_HI) return 0;
#ifdef HOST_TEST
    (void)host_cp_ccache(0, base, 64u);
    return host_cp_read(base, 64u, out64) == 0 ? 1 : 0;
#else
    if (!g_dmm_buf) return 0;
    for (u32 i = 0; i < 64u; i++) g_dmm_buf[i] = 0xEEu;
    __asm__ volatile("dsb sy" ::: "memory");
    (void)sen_control_cache_cp(0, base, 64u);
    if (sen_dma_transfer(0u, base, g_dmm_phys, 64u) != 0u) return 0;
    __asm__ volatile("dsb sy" ::: "memory");
    for (u32 i = 0; i < 64u; i++) out64[i] = g_dmm_buf[i];
    return 1;
#endif
}

#if LEVEL == 16
__attribute__((noinline))
static int cp_write_line_verify(u64 base, const u8 in64[64]) {
    if ((base & 63ULL) || base < CP_LO || base + 64ULL > CP_HI) return 0;
    if (base != SITE0_LINE && base != SITE1_LINE) return 0;
#ifdef HOST_TEST
    if (host_cp_write(base, 64u, in64) != 0) return 0;
    (void)host_cp_ccache(1, base, 64u);
    u8 rb[64];
    if (!cp_read_line(base, rb)) return 0;
    for (u32 i = 0; i < 64u; i++) if (rb[i] != in64[i]) return 0;
    return 1;
#else
    if (!g_dmm_buf) return 0;
    for (u32 i = 0; i < 64u; i++) g_dmm_buf[i] = in64[i];
    __asm__ volatile("dsb sy" ::: "memory");
    if (sen_dma_transfer(1u, g_dmm_phys, base, 64u) != 0u) return 0;
    (void)sen_control_cache_cp(1, base, 64u);
    u8 rb[64];
    if (!cp_read_line(base, rb)) return 0;
    for (u32 i = 0; i < 64u; i++) if (rb[i] != in64[i]) return 0;
    return 1;
#endif
}
#endif

static int site0_is_stock(const u8 b[4]) {
    return (b[0] == 0u && b[1] == 0u && b[2] == 0u && b[3] == 0u) ? 1 : 0;
}

/* Accepts stock 00 00 00 00 OR any known pre-v45.0 --precap dirty byte pattern */
static int site0_is_known_pre_v45(const u8 b[4]) {
    if (site0_is_stock(b)) return 1;
    int ok0 = (b[0] <= 0x10u);
    int ok1 = (b[1] == 0x00u || b[1] == 0x11u || b[1] == 0x21u || b[1] <= 0x04u);
    int ok2 = (b[2] <= 0x04u);
    int ok3 = (b[3] <= 0x64u); /* dur_cs <= 100 (1.0s) */
    return (ok0 && ok1 && ok2 && ok3) ? 1 : 0;
}

static int site1_is_stock(const u8 b[4]) {
    return (b[2] == STOCK_MS0 && b[3] == STOCK_MS1) ? 1 : 0;
}

/* Accepts stock [100, 166] OR pre-v45.0 --unfilter-lens E-Shutter Hi+ intervals (67/83/100) */
static int site1_is_known_pre_v45(const u8 b[4]) {
    if (site1_is_stock(b)) return 1;
    int ok2 = (b[2] == 67u || b[2] == 83u || b[2] == 100u);
    int ok3 = (b[3] == 67u || b[3] == 83u || b[3] == 100u || b[3] == 166u);
    return (ok2 && ok3) ? 1 : 0;
}

static void run_heal_core(void) {
#if LEVEL == 16
    puts_("== level 16: apply the words of heal_bkid_c2_v1\n");
#else
    puts_("== level 17: put back the words of heal_bkid_c2_v1\n");
#endif

    /* 1. Verify all 5 Ver. 2.01 cpapp-b.bin guards BEFORE any site inspection/write */
    for (u32 k = 0; k < HEAL_N_GUARDS; k++) {
        const struct heal_guard *g = &HEAL_GUARDS[k];
        u64 lo = (u64)g->address & ~63ULL;
        u32 off = g->address - (u32)lo;
        u8 line[64];
        if (off + g->len > 64u || !cp_read_line(lo, line)) {
            put32("!! guard read failed at", g->address);
            puts_("; nothing is written\n");
            return;
        }
        for (u32 i = 0; i < g->len; i++) {
            if (line[off + i] != g->bytes[i]) {
                put32("!! the bytes at", g->address);
                puts_(" are not as expected; nothing is written\n");
                return;
            }
        }
    }
    puts_("checks passed: the bytes beside the sites are as expected\n");

    /* 2. Read both BKID cache lines and validate against stock or known pre-v45.0 dirty states */
    u8 line0[64], line1[64];
    if (!cp_read_line(SITE0_LINE, line0) || !cp_read_line(SITE1_LINE, line1)) {
        puts_("!! BKID cache line read failed; nothing is written\n");
        return;
    }

    const u8 *s0 = line0 + SITE0_OFF;
    const u8 *s1 = line1 + SITE1_OFF;
    int s0_stock = site0_is_stock(s0);
    int s1_stock = site1_is_stock(s1);
    int s0_known = site0_is_known_pre_v45(s0);
    int s1_known = site1_is_known_pre_v45(s1);

    puts_("heal_bkid observed: 0x01a53494="); puthex(s0, 4);
    puts_(" 0x01ac56d4="); puthex(s1, 4); puts_("\n");

    if (!s0_known) {
        put32("!! the bytes at", SITE0_ADDR);
        puts_(" are outside known pre-v45.0 range; nothing is written\n");
        return;
    }
    if (!s1_known) {
        put32("!! the bytes at", SITE1_ADDR);
        puts_(" are outside known pre-v45.0 range; nothing is written\n");
        return;
    }

#if LEVEL == 17
    /* Level 17: 100% read-only audit */
    if (s0_stock) puts_("site 0x01a53494: already holds the target bytes\n");
    else          puts_("site 0x01a53494: !! dirty pre-v45.0 BKID bytes present (run --heal-bkid)\n");
    if (s1_stock) puts_("site 0x01ac56d4: already holds the target bytes\n");
    else          puts_("site 0x01ac56d4: !! dirty pre-v45.0 BKID bytes present (run --heal-bkid)\n");
    if (s0_stock && s1_stock) {
        puts_("NOTHING TO DO: every site already holds the target bytes\n");
    }
    return;
#else
    /* Level 16: heal any dirty site back to factory Ver. 2.01 stock */
    u32 written = 0u, already = 0u;

    if (s0_stock) {
        puts_("site 0x01a53494: already holds the target bytes\n");
        already++;
    } else {
        puts_("site 0x01a53494: as expected\n");
        line0[SITE0_OFF + 0u] = 0u;
        line0[SITE0_OFF + 1u] = 0u;
        line0[SITE0_OFF + 2u] = 0u;
        line0[SITE0_OFF + 3u] = 0u;
        if (!cp_write_line_verify(SITE0_LINE, line0)) {
            puts_("site 0x01a53494: !! write or readback verify failed\n");
            return;
        }
        puts_("site 0x01a53494: written and read back\n");
        written++;
    }

    if (s1_stock) {
        puts_("site 0x01ac56d4: already holds the target bytes\n");
        already++;
    } else {
        puts_("site 0x01ac56d4: as expected\n");
        line1[SITE1_OFF + 2u] = STOCK_MS0;
        line1[SITE1_OFF + 3u] = STOCK_MS1;
        if (!cp_write_line_verify(SITE1_LINE, line1)) {
            puts_("site 0x01ac56d4: !! write or readback verify failed\n");
            return;
        }
        puts_("site 0x01ac56d4: written and read back\n");
        written++;
    }

    if (written == 0u) {
        puts_("NOTHING TO DO: every site already holds the target bytes\n");
    } else {
        puts_("DONE: every site holds the target bytes (");
        putnum(written); puts_(" healed, "); putnum(already); puts_(" already factory)\n");
    }
#endif
}

#ifdef HOST_TEST
void heal_bkid_host_run(void) {
    g_written = 0u;
    puts_("readcheck 1 level "); putnum(LEVEL); puts_("\neuid 0\n");
    run_heal_core();
    puts_("buffer released\n");
    puts_("== done, bytes written before this line: ");
    u32 before = g_written;
    putnum(before); puts_("\n");
}
#else
__attribute__((constructor))
static void heal_bkid_init(void) {
    g_written = 0u;
    i64 ofd = sc6(SYS_openat_, AT_FDCWD_, (i64)RESULT_PATH, O_WRONLY_ | O_CREAT_ | O_EXCL_, 0644, 0, 0);
    if (ofd < 0) return;
    g_out_fd = (int)ofd;

    puts_("readcheck 1 level "); putnum(LEVEL); puts_("\neuid ");
    i64 euid = sc6(SYS_geteuid_, 0, 0, 0, 0, 0, 0);
    putnum(euid >= 0 ? (u64)euid : 0ULL);
    puts_("\n");

    u32 handle = 0u;
    g_dmm_phys = cam_dmm_alloc(CP_PAGE, &handle);
    if (!g_dmm_phys || (g_dmm_phys & 0x3fULL) || g_dmm_phys < RAM_LO || g_dmm_phys + CP_PAGE > RAM_HI) {
        puts_("!! buffer allocation failed; nothing is written\n");
        if (g_dmm_phys) (void)cam_dmm_free(handle);
        puts_("== done, bytes written before this line: ");
        u32 before = g_written;
        putnum(before); puts_("\n");
        (void)sc6(SYS_close_, g_out_fd, 0, 0, 0, 0, 0);
        return;
    }

    static const char s_devmem[] = "/dev/mem";
    i64 mfd = sc6(SYS_openat_, AT_FDCWD_, (i64)s_devmem, O_RDWR_SYNC_, 0, 0, 0);
    if (mfd < 0) {
        puts_("!! /dev/mem open failed; nothing is written\n");
        (void)cam_dmm_free(handle);
        puts_("== done, bytes written before this line: ");
        u32 before = g_written;
        putnum(before); puts_("\n");
        (void)sc6(SYS_close_, g_out_fd, 0, 0, 0, 0, 0);
        return;
    }

    u64 lead = g_dmm_phys & 0xfffULL;
    u64 maplen = (lead + CP_PAGE + 0xfffULL) & ~0xfffULL;
    i64 mp = sc6(SYS_mmap_, 0, (i64)maplen, PROT_RW_, MAP_SHARED_, mfd, (i64)(g_dmm_phys - lead));
    if (mp < 0 && mp > -4096) {
        puts_("!! mmap of the buffer failed; nothing is written\n");
        (void)sc6(SYS_close_, mfd, 0, 0, 0, 0, 0);
        (void)cam_dmm_free(handle);
        puts_("== done, bytes written before this line: ");
        u32 before = g_written;
        putnum(before); puts_("\n");
        (void)sc6(SYS_close_, g_out_fd, 0, 0, 0, 0, 0);
        return;
    }
    g_dmm_buf = (volatile u8 *)(u64)mp + lead;

    run_heal_core();

    (void)sc6(SYS_munmap_, mp, (i64)maplen, 0, 0, 0, 0);
    (void)sc6(SYS_close_, mfd, 0, 0, 0, 0, 0);
    (void)cam_dmm_free(handle);
    puts_("buffer released\n");

    puts_("== done, bytes written before this line: ");
    u32 before = g_written;
    putnum(before); puts_("\n");
    (void)sc6(SYS_close_, g_out_fd, 0, 0, 0, 0, 0);
}
#endif
