/*
 * avcam_bt_audio_loader.c — Freestanding AArch64 Level 19/20 VIPT Multi-Page Loader
 *                           for `avcam_bt_audio_c2_v1` (Sony ILCE-7CM2 Ver. 2.01).
 *
 * Derived directly from silicon-proven `readcheck_avdec_og_v2.c` with exact CT6 Level 19/20 wire contract:
 *   - Verifies CTR_EL0.L1Ip >= 2 (PIPT or VIPT I-cache).
 *   - Maps ALL 4 av-cam.bin pages (`0x089000` cave, `0x46B000` BTAB mailbox, `0x082000` Send, `0x083000` Open)
 *     at user VAs aligned mod 2 MB (MP_AV_ALIGN) to (MP_AV_KVA + page) so VIPT `ic ivau` targets exact kernel indices.
 *   - Verifies EVERY guard and EVERY site in both user mapping AND kernel view (`pread64(/dev/mem)`)
 *     + `libmpr.so` ELF header guard BEFORE writing a single byte.
 *   - Pre-write `dc cvau; dsb ish; ic ivau; dsb ish; isb` probe on code pages BEFORE any write.
 *   - Safe Hot-Patch Ordering:
 *       * Level 19 (Apply):
 *           1) Write cave code (`0x089020..`) & stamp mailbox (`0x46BF00..0x46BF7F`)
 *           2) Sync I-cache on page `0x089000` (`dc cvau + dsb ish + ic ivau + dsb ish + isb`)
 *           3) Atomically write 4-byte `bl` hooks @ `0x083054` & `0x082e70`
 *           4) Sync I-cache on pages `0x082000` & `0x083000`
 *       * Level 20 (Put Back):
 *           1) Clear `bt_enable = 0` @ `0x46BF40` & restore 4-byte hooks @ `0x083054` & `0x082e70`
 *           2) Sync I-cache on pages `0x082000` & `0x083000`
 *           3) Drain 10 ms (`SYS_nanosleep`) so any in-flight SendLpcmPin call exits page `0x089000`
 *           4) Restore cave code (`0x089020..`) to exact stock bytes + I-cache sync & zero mailbox (`0x46BF00..0x46BF7F`)
 *   - Full reverse-order rollback on any write/readback error.
 *   - 100% volatile RAM-only (0 NVRAM, 0 imports, 0 LSE, 0 float, DT_SONAME=libJit.so, <= 65,520 B).
 */

#ifndef LEVEL
#define LEVEL 19
#endif
#if LEVEL != 19 && LEVEL != 20
#error "avcam_bt_audio_loader.c supports only LEVEL 19 (apply) and LEVEL 20 (put back)"
#endif
#ifndef MP_H
#error "define -DMP_H pointing to expected_mp_avcam_bt_audio_c2_v1.h"
#endif
#ifndef AVCAM_PHYS
#error "AVCAM_PHYS must be defined (0x401000000UL)"
#endif

#define RC_STR_(x) #x
#define RC_STR(x)  RC_STR_(x)

#ifndef TEST_ROOT
#define TEST_ROOT ""
#endif
#define RESULT_PATH     TEST_ROOT "/tmp_wbshd/readcheck_result.txt"

#define FILE_CAP        (64 * 1024)
#define MAPS_CAP        (512 * 1024)
#define TOTAL_CAP       (1024 * 1024)
#define DIR_ENTRIES_CAP 64

typedef unsigned char      u8;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

#include MP_H

#ifndef MP_AV_KVA
#define MP_AV_KVA   0xffffffc001000000ULL
#endif
#ifndef MP_AV_ALIGN
#define MP_AV_ALIGN 0x200000ULL
#endif
#define AV_PAGE     0x1000ULL

/* Four distinct pages in av-cam.bin: 0x089000 (cave), 0x46B000 (BTAB mbox), 0x082000 (Send), 0x083000 (Open) */
#define N_PAGES 4u
static const u64 AV_PAGES[N_PAGES] = {
    MP_AV_CAVE_PAGE,
    MP_AV_MBOX_PAGE,
    MP_AV_SEND_PAGE,
    MP_AV_OPEN_PAGE,
};

_Static_assert((MP_AV_CAVE_PAGE & 0xFFFULL) == 0 &&
               (MP_AV_MBOX_PAGE & 0xFFFULL) == 0 &&
               (MP_AV_SEND_PAGE & 0xFFFULL) == 0 &&
               (MP_AV_OPEN_PAGE & 0xFFFULL) == 0, "page aligned");
_Static_assert(MP_AV_MBOX_OFF >= MP_AV_MBOX_PAGE &&
               MP_AV_MBOX_OFF + 192ULL <= MP_AV_MBOX_PAGE + AV_PAGE, "mbox inside page");
_Static_assert((MP_AV_ALIGN & (MP_AV_ALIGN - 1ULL)) == 0 &&
               (MP_AV_KVA % MP_AV_ALIGN) == 0, "alias rule");

#if LEVEL == 19
#define MP_FROM(e) ((e)->stock)
#define MP_TO(e)   ((e)->changed)
#define MP_VERB    "apply"
#else
#define MP_FROM(e) ((e)->changed)
#define MP_TO(e)   ((e)->stock)
#define MP_VERB    "put back"
#endif

#define N_AV (sizeof mp_av / sizeof mp_av[0])
#define N_LM (sizeof mp_lm / sizeof mp_lm[0])
_Static_assert(N_AV <= MP_MAX && N_LM <= MP_MAX, "MP_MAX too small");

#ifdef HOST_TEST
extern i64  host_open(const char *p, int flags, int mode);
extern i64  host_read(int fd, void *b, u64 n);
extern i64  host_write(int fd, const void *b, u64 n);
extern i64  host_close(int fd);
extern i64  host_getdents64(int fd, void *b, u64 n);
extern i64  host_geteuid(void);
extern i64  host_map_page(int fd, u64 page_off, u64 *res_out, u64 *va_out);
extern void host_unmap_page(u64 res);
extern u64  host_ctr_el0(void);
extern void host_icache_sync(volatile u8 *page_mem, u64 page_off, u32 rel_off);
extern int  host_kview(int fd, u64 phys, u8 *out, u32 len);
extern void host_sleep_ms(u32 ms);

#define F_RDONLY 0
#define F_RDWR   2
#define F_DIR    0x4000
#define F_NEW    (1 | 0x40 | 0x80)

static i64  sys_open(const char *p, int flags, int mode) { return host_open(p, flags, mode); }
static i64  sys_read(int fd, void *b, u64 n)             { return host_read(fd, b, n); }
static i64  sys_write(int fd, const void *b, u64 n)      { return host_write(fd, b, n); }
static i64  sys_close(int fd)                            { return host_close(fd); }
static i64  sys_getdents64(int fd, void *b, u64 n)       { return host_getdents64(fd, b, n); }
static i64  sys_geteuid(void)                            { return host_geteuid(); }
static u64  av_ctr_el0(void)                             { return host_ctr_el0(); }
static int  av_kview(int fd, u64 phys, u8 *out, u32 len) { return host_kview(fd, phys, out, len); }
#if LEVEL == 20
static void sys_sleep_ms(u32 ms)                         { host_sleep_ms(ms); }
#endif

static i64 av_map_alias_page(int fd, u64 page_off, u64 *res_out) {
    u64 va = 0;
    if (host_map_page(fd, page_off, res_out, &va) < 0) return -1;
    return (i64)va;
}
static void av_unmap_alias_page(u64 res) { host_unmap_page(res); }

static void av_sync_page_sites(volatile u8 *page_mem, u64 page_off) {
    for (u64 i = 0; i < N_AV; i++) {
        const struct mp_site *e = &mp_av[i];
        if (e->kind == 1 && e->off >= page_off && e->off < page_off + AV_PAGE) {
            host_icache_sync(page_mem, page_off, (u32)(e->off - page_off));
        }
    }
}
#else
#define NR_openat      56
#define NR_close       57
#define NR_getdents64  61
#define NR_read        63
#define NR_write       64
#define NR_pread64     67
#define NR_nanosleep   101
#define NR_geteuid     175
#define NR_munmap      215
#define NR_mmap        222

static i64 sc(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
    register i64 x8 __asm__("x8") = n;
    register i64 x0 __asm__("x0") = a;
    register i64 x1 __asm__("x1") = b;
    register i64 x2 __asm__("x2") = c;
    register i64 x3 __asm__("x3") = d;
    register i64 x4 __asm__("x4") = e;
    register i64 x5 __asm__("x5") = f;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return x0;
}

#define AT_FDCWD (-100)
#define F_RDONLY 0
#define F_RDWR   2
#define F_DIR    (0 | 0x4000)
#define F_NEW    (1 | 0x40 | 0x80)

static i64 sys_open(const char *p, int flags, int mode) { return sc(NR_openat, AT_FDCWD, (i64)p, flags, mode, 0, 0); }
static i64 sys_read(int fd, void *b, u64 n)             { return sc(NR_read, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_write(int fd, const void *b, u64 n)      { return sc(NR_write, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_close(int fd)                            { return sc(NR_close, fd, 0, 0, 0, 0, 0); }
static i64 sys_getdents64(int fd, void *b, u64 n)       { return sc(NR_getdents64, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_geteuid(void)                            { return sc(NR_geteuid, 0, 0, 0, 0, 0, 0); }
static i64 sys_munmap(void *p, u64 len)                 { return sc(NR_munmap, (i64)p, (i64)len, 0, 0, 0, 0); }

#if LEVEL == 20
static void sys_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)sc(NR_nanosleep, (i64)&ts, 0, 0, 0, 0, 0);
}
#endif

__attribute__((noinline)) static u64 av_ctr_el0(void) {
    u64 v;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(v));
    return v;
}

__attribute__((noinline)) static int av_kview(int fd, u64 phys, u8 *out, u32 len) {
    return sc(NR_pread64, fd, (i64)out, (i64)len, (i64)phys, 0, 0) == (i64)len;
}

/* Broadcast D-cache clean to PoU and I-cache invalidate to PoU across all inner-shareable cores. */
__attribute__((noinline)) static void av_sync_page_sites(volatile u8 *page_mem, u64 page_off) {
    for (u64 i = 0; i < N_AV; i++) {
        const struct mp_site *e = &mp_av[i];
        if (e->kind == 1 && e->off >= page_off && e->off < page_off + AV_PAGE) {
            u64 rel = (u64)(e->off - page_off);
            for (u64 o = rel & ~63ULL; o < rel + e->len; o += 64ULL) {
                __asm__ volatile("dc cvau, %0" :: "r"(page_mem + o) : "memory");
            }
        }
    }
    __asm__ volatile("dsb ish" ::: "memory");
    for (u64 i = 0; i < N_AV; i++) {
        const struct mp_site *e = &mp_av[i];
        if (e->kind == 1 && e->off >= page_off && e->off < page_off + AV_PAGE) {
            u64 rel = (u64)(e->off - page_off);
            for (u64 o = rel & ~63ULL; o < rel + e->len; o += 64ULL) {
                __asm__ volatile("ic ivau, %0" :: "r"(page_mem + o) : "memory");
            }
        }
    }
    __asm__ volatile("dsb ish" ::: "memory");
    __asm__ volatile("isb" ::: "memory");
}

static i64 av_map_alias_page(int fd, u64 page_off, u64 *res_out) {
    i64 res = sc(NR_mmap, 0, (i64)(MP_AV_ALIGN + AV_PAGE), 0 /* PROT_NONE */,
                 0x22 /* MAP_PRIVATE | MAP_ANONYMOUS */, -1, 0);
    if (res < 0 && res > -4096) return -1;
    u64 want = (MP_AV_KVA + page_off) & (MP_AV_ALIGN - 1ULL);
    u64 va   = (u64)res + ((want - (u64)res) & (MP_AV_ALIGN - 1ULL));
    i64 c    = sc(NR_mmap, (i64)va, (i64)AV_PAGE, 3 /* PROT_READ | PROT_WRITE */,
                  0x11 /* MAP_SHARED | MAP_FIXED */, fd, (i64)((u64)AVCAM_PHYS + page_off));
    if ((c < 0 && c > -4096) || (u64)c != va ||
        (((u64)c ^ (MP_AV_KVA + page_off)) & (MP_AV_ALIGN - 1ULL))) {
        sys_munmap((void *)res, MP_AV_ALIGN + AV_PAGE);
        return -1;
    }
    *res_out = (u64)res;
    return c;
}

static void av_unmap_alias_page(u64 res) {
    sys_munmap((void *)res, MP_AV_ALIGN + AV_PAGE);
}
#endif

/* ------------------------------------------------------------------ output helpers */
static int out_fd = -1;
static u64 out_total;

static u64 slen(const char *s) { u64 n = 0; while (s[n]) n++; return n; }

static void put(const void *b, u64 n) {
    if (out_fd < 0 || out_total >= TOTAL_CAP) return;
    if (n > TOTAL_CAP - out_total) n = TOTAL_CAP - out_total;
    const u8 *p = (const u8 *)b;
    while (n) {
        i64 w = sys_write(out_fd, p, n);
        if (w <= 0) { out_fd = -1; return; }
        p += w; n -= (u64)w; out_total += (u64)w;
    }
}
static void puts_(const char *s) { put(s, slen(s)); }

static void putnum(i64 v) {
    char t[24]; int i = 23; int neg = v < 0;
    u64 u = neg ? (u64)(-v) : (u64)v;
    t[i] = 0;
    do { t[--i] = (char)('0' + u % 10); u /= 10; } while (u);
    if (neg) t[--i] = '-';
    puts_(t + i);
}

static void puthex(const u8 *b, u64 n) {
    static const char d[] = "0123456789abcdef";
    for (u64 i = 0; i < n; i++) {
        char c[2] = { d[b[i] >> 4], d[b[i] & 15] };
        put(c, 2);
    }
}

static void mp_putx(u64 v) {
    u8 be[8]; int k = 0;
    for (int i = 0; i < 8; i++) be[i] = (u8)(v >> (8 * (7 - i)));
    while (k < 7 && !be[k]) k++;
    puts_("0x"); puthex(be + k, (u64)(8 - k));
}

static int mp_eq(const u8 *a, const u8 *b, u32 n) {
    for (u32 i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static u32 le32(const u8 *b) {
    return (u32)b[0] | ((u32)b[1] << 8) | ((u32)b[2] << 16) | ((u32)b[3] << 24);
}

/* ------------------------------------------------------------------ level 1 diagnostics */
static void copy_file(const char *path, u64 cap) {
    static u8 buf[4096];
    puts_("== file "); puts_(path); puts_("\n");
    i64 fd = sys_open(path, F_RDONLY, 0);
    if (fd < 0) { puts_("!! open failed "); putnum(fd); puts_("\n"); return; }
    u64 got = 0;
    for (;;) {
        u64 want = sizeof buf;
        if (want > cap - got) want = cap - got;
        if (!want) { puts_("\n!! truncated at "); putnum((i64)cap); puts_(" bytes\n"); break; }
        i64 r = sys_read((int)fd, buf, want);
        if (r < 0) { puts_("\n!! read failed "); putnum(r); puts_("\n"); break; }
        if (r == 0) break;
        put(buf, (u64)r); got += (u64)r;
    }
    sys_close((int)fd);
    puts_("\n== end "); putnum((i64)got); puts_(" bytes\n");
}

static void join(char *dst, u64 cap, const char *a, const char *b) {
    u64 i = 0;
    for (; *a && i + 1 < cap; a++) dst[i++] = *a;
    if (i + 1 < cap) dst[i++] = '/';
    for (; *b && i + 1 < cap; b++) dst[i++] = *b;
    dst[i] = 0;
}

struct dirent64_ { u64 ino; i64 off; unsigned short reclen; u8 type; char name[]; };

static void copy_dir(const char *path, u64 cap_each) {
    static u8 dbuf[4096];
    static char names[DIR_ENTRIES_CAP][64];
    int count = 0;
    puts_("== dir "); puts_(path); puts_("\n");
    i64 fd = sys_open(path, F_DIR, 0);
    if (fd < 0) { puts_("!! open failed "); putnum(fd); puts_("\n"); return; }
    for (;;) {
        i64 r = sys_getdents64((int)fd, dbuf, sizeof dbuf);
        if (r <= 0) break;
        for (i64 o = 0; o < r;) {
            struct dirent64_ *d = (struct dirent64_ *)(dbuf + o);
            if (d->reclen == 0) { o = r; break; }
            const char *n = d->name;
            int dot = n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0));
            if (!dot && count < DIR_ENTRIES_CAP && slen(n) < 64) {
                u64 k = 0; for (; n[k]; k++) names[count][k] = n[k];
                names[count][k] = 0; count++;
            }
            o += d->reclen;
        }
    }
    sys_close((int)fd);
    puts_("entries "); putnum(count); puts_("\n");
    for (int i = 0; i < count; i++) {
        char full[256];
        join(full, sizeof full, path, names[i]);
        copy_file(full, cap_each);
    }
}

static void level1(void) {
    static const char *const files[] = {
        TEST_ROOT "/proc/version", TEST_ROOT "/proc/cmdline", TEST_ROOT "/proc/mounts", TEST_ROOT "/proc/iomem",
        TEST_ROOT "/proc/modules", TEST_ROOT "/proc/self/status", TEST_ROOT "/proc/self/maps",
    };
    u64 n = sizeof files / sizeof files[0];
    for (u64 i = 0; i < n; i++) copy_file(files[i], i == n - 1 ? MAPS_CAP : FILE_CAP);
    copy_dir(TEST_ROOT "/sys/module/liro/parameters", 256);
    copy_dir(TEST_ROOT "/proc/driver/pcie", 4096);
}

/* ------------------------------------------------------------------ /proc/self/maps lookup */
static int mp_hex(const char **pp, u64 *out) {
    const char *p = *pp; u64 v = 0; int n = 0;
    for (;; p++, n++) {
        char c = *p; u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else break;
        v = (v << 4) | d;
    }
    *pp = p; *out = v;
    return n;
}

static int mp_line(const char *s, u64 n, u64 *lo, u64 *hi, char *perms) {
    static const char want[] = "/" MP_LIB;
    u64 w = sizeof want - 1, a, b, off;
    const char *p = s;
    if (n < w) return 0;
    for (u64 k = 0; k < w; k++) if (s[n - w + k] != want[k]) return 0;
    if (!mp_hex(&p, &a) || *p++ != '-' || !mp_hex(&p, &b) || *p++ != ' ') return 0;
    for (int k = 0; k < 4; k++) { if (!*p) return 0; perms[k] = *p++; }
    perms[4] = 0;
    if (*p++ != ' ' || !mp_hex(&p, &off) || off != 0 || b <= a) return 0;
    *lo = a; *hi = b;
    return 1;
}

static int mp_find_lib(u64 *lo, u64 *hi, char *perms) {
    static u8 buf[4096];
    static char line[512];
    u64 n = 0; int found = 0, over = 0;
    i64 fd = sys_open(TEST_ROOT "/proc/self/maps", F_RDONLY, 0);
    if (fd < 0) return 0;
    for (;;) {
        i64 r = sys_read((int)fd, buf, sizeof buf);
        if (r <= 0) break;
        for (i64 i = 0; i < r; i++) {
            char c = (char)buf[i];
            if (c != '\n') { if (n + 1 < sizeof line) line[n++] = c; else over = 1; continue; }
            line[n] = 0;
            if (!over && !found && mp_line(line, n, lo, hi, perms)) found = 1;
            n = 0; over = 0;
        }
    }
    sys_close((int)fd);
    return found;
}

/* ------------------------------------------------------------------ multi-page av-cam patcher */
static int find_page_idx(const struct mp_site *e) {
    for (u32 p = 0; p < N_PAGES; p++) {
        if (e->off >= AV_PAGES[p] && e->off + e->len <= AV_PAGES[p] + AV_PAGE) return (int)p;
    }
    return -1;
}

static void mp_where(const char *tag, const struct mp_site *e) {
    puts_(tag); puts_(e->kind ? " site " : " guard "); mp_putx(e->off);
}

static int mp_refuse(const char *tag, const struct mp_site *e, const char *why) {
    puts_("!! "); mp_where(tag, e); puts_(": "); puts_(why); puts_("; nothing is written\n");
    return 0;
}

static void av_put(volatile u8 *page_mem, u64 page_base, const struct mp_site *e, const u8 *bytes, int atomic32) {
    u32 rel = (u32)(e->off - page_base);
    if (atomic32 && (e->len & 3u) == 0u && (rel & 3u) == 0u) {
        for (u32 k = 0; k < e->len; k += 4u) {
            *(volatile u32 *)(page_mem + rel + k) = le32(bytes + k);
        }
    } else {
        for (u32 k = 0; k < e->len; k++) page_mem[rel + k] = bytes[k];
    }
}

static int av_is(const volatile u8 *page_mem, u64 page_base, int fd, const struct mp_site *e, const u8 *bytes) {
    u8 kv[16];
    u32 rel = (u32)(e->off - page_base);
    for (u32 k = 0; k < e->len; k++) if (page_mem[rel + k] != bytes[k]) return 0;
    return av_kview(fd, (u64)AVCAM_PHYS + e->off, kv, e->len) && mp_eq(kv, bytes, e->len);
}

static u8 av_todo[MP_MAX];

static int av_pass1(volatile u8 *const pmem[N_PAGES], int fd, u64 lo, u64 hi, u32 *n_todo) {
    for (u64 i = 0; i < N_AV; i++) {
        const struct mp_site *e = &mp_av[i];
        u8 got[16], kv[16];
        av_todo[i] = 0;
        if (e->len == 0 || e->len > 16) return mp_refuse("av", e, "invalid length");
        int pi = find_page_idx(e);
        if (pi < 0) return mp_refuse("av", e, "lies outside the mapped av-cam pages");
        if (e->kind == 1 && (e->len & 3u || e->off & 3u))
            return mp_refuse("av", e, "code site is not aligned 32-bit instruction(s)");

        const volatile u8 *mem = pmem[pi];
        u64 base = AV_PAGES[pi];
        for (u32 k = 0; k < e->len; k++) got[k] = mem[e->off - base + k];
        if (!av_kview(fd, (u64)AVCAM_PHYS + e->off, kv, e->len))
            return mp_refuse("av", e, "the kernel's own view cannot be read");
        if (!mp_eq(kv, got, e->len))
            return mp_refuse("av", e, "the kernel's own view differs from the mapping");

        if (e->kind == 0) {
            if (!mp_eq(got, e->stock, e->len)) return mp_refuse("av", e, "is not as in the file");
            continue;
        }
        /* kind == 2: runtime-mutable mailbox region (all-zero stock OR runtime BTAB data) */
        if (e->kind == 2) {
            int is_stock = mp_eq(got, e->stock, e->len);
#if LEVEL == 19
            if (is_stock) {
                /* Zero-already when stock == changed; if changed has header magic, write it */
                if (!mp_eq(e->stock, e->changed, e->len)) {
                    av_todo[i] = 1; (*n_todo)++;
                }
            }
#else
            if (!is_stock) {
                av_todo[i] = 1; (*n_todo)++;
                mp_where("av", e); puts_(": runtime mailbox will be zeroed\n");
            }
#endif
            continue;
        }
        if (mp_eq(got, MP_FROM(e), e->len)) {
            av_todo[i] = 1; (*n_todo)++;
            mp_where("av", e); puts_(": as expected\n");
        } else if (mp_eq(got, MP_TO(e), e->len)) {
            mp_where("av", e); puts_(": already holds the target bytes\n");
        } else {
            return mp_refuse("av", e, "holds neither set of bytes");
        }
    }

    const volatile u8 *lm = (const volatile u8 *)lo;
    for (u64 i = 0; i < N_LM; i++) {
        const struct mp_site *e = &mp_lm[i];
        u8 got[16];
        if (e->kind != 0 || e->len > 16 || e->off + e->len > hi - lo)
            return mp_refuse("lm", e, "lies outside the range that may be read");
        for (u32 k = 0; k < e->len; k++) got[k] = lm[e->off + k];
        if (!mp_eq(got, e->stock, e->len)) return mp_refuse("lm", e, "is not as in the file");
    }
    return 1;
}

static int av_write_page_idx(volatile u8 *const pmem[N_PAGES], int fd, int want_pi) {
    for (u64 i = 0; i < N_AV; i++) {
        const struct mp_site *e = &mp_av[i];
        if (av_todo[i] != 1) continue;
        if (find_page_idx(e) != want_pi) continue;
        av_todo[i] = 2;
        av_put(pmem[want_pi], AV_PAGES[want_pi], e, MP_TO(e), e->kind == 1);
        if (av_is(pmem[want_pi], AV_PAGES[want_pi], fd, e, MP_TO(e))) {
            mp_where("av", e); puts_(": written and read back\n");
        } else {
            puts_("!! "); mp_where("av", e);
            puts_(": the write is not seen both in the mapping and in the kernel's own view\n");
            return 0;
        }
    }
    return 1;
}

static int av_undo_page_idx(volatile u8 *const pmem[N_PAGES], int fd, int want_pi) {
    int ok = 1;
    for (u64 i = 0; i < N_AV; i++) {
        const struct mp_site *e = &mp_av[i];
        if (av_todo[i] != 2) continue;
        if (find_page_idx(e) != want_pi) continue;
        av_put(pmem[want_pi], AV_PAGES[want_pi], e, MP_FROM(e), e->kind == 1);
        if (av_is(pmem[want_pi], AV_PAGES[want_pi], fd, e, MP_FROM(e))) {
            puts_("undo "); mp_where("av", e); puts_(": put back\n");
        } else {
            puts_("!! undo "); mp_where("av", e); puts_(": NOT put back\n");
            ok = 0;
        }
    }
    return ok;
}

static void level19_avcam_bt(void) {
    u64 lo = 0, hi = 0;
    char perms[8];
    puts_("== level " RC_STR(LEVEL) ": " MP_VERB " the main-processor sites of " MP_DESIGN "\n");

    u64 ctr = av_ctr_el0();
    u32 l1ip = (u32)((ctr >> 14) & 3U);
    puts_("CTR_EL0 "); mp_putx(ctr);
    puts_(l1ip == 3 ? ": instruction cache PIPT\n"
        : l1ip == 2 ? ": instruction cache VIPT\n"
                    : ": instruction cache neither PIPT nor VIPT\n");
    if (l1ip < 2) {
        puts_("!! the instruction cache of this kind is not reached through another mapping; nothing is written\n");
        return;
    }

    i64 fd = sys_open(TEST_ROOT "/dev/mem", F_RDWR, 0);
    if (fd < 0) { puts_("!! /dev/mem open failed "); putnum(fd); puts_("; nothing is written\n"); return; }

    u64 res[N_PAGES] = { 0, 0, 0, 0 };
    volatile u8 *pmem[N_PAGES] = { 0, 0, 0, 0 };
    for (u32 p = 0; p < N_PAGES; p++) {
        i64 m = av_map_alias_page((int)fd, AV_PAGES[p], &res[p]);
        if (m == -1) {
            puts_("!! mmap of av-cam.bin page "); mp_putx(AV_PAGES[p]); puts_(" failed; nothing is written\n");
            goto unmap_all;
        }
        pmem[p] = (volatile u8 *)m;
    }

    if (!mp_find_lib(&lo, &hi, perms)) {
        puts_("!! " MP_LIB " is not in this process's list of mappings; nothing is written\n");
        goto unmap_all;
    }
    if (perms[0] != 'r') {
        puts_("!! the mapping of " MP_LIB " is not readable; nothing is written\n");
        goto unmap_all;
    }

    puts_("av-cam.bin at physical "); mp_putx((u64)AVCAM_PHYS); puts_(", "); putnum((i64)N_AV);
    puts_(" entries; " MP_LIB " mapped at "); mp_putx(lo); puts_("-"); mp_putx(hi);
    puts_(" "); puts_(perms); puts_(", "); putnum((i64)N_LM); puts_(" entries\n");

    u32 n_todo = 0;
    if (!av_pass1(pmem, (int)fd, lo, hi, &n_todo)) goto unmap_all;

    puts_("checks passed: every guard is as in the file, every site holds one of the two sets of bytes, and the kernel's own view of av-cam.bin equals the mapping\n");

    for (u32 p = 0; p < N_PAGES; p++) {
        av_sync_page_sites(pmem[p], AV_PAGES[p]);
    }
    puts_("cache maintenance at the code sites: allowed (run once before any write)\n");

    if (!n_todo) {
        puts_("NOTHING TO DO: every site already holds the target bytes (" MP_VERB ")\n");
        goto unmap_all;
    }

    int ok = 1;
#if LEVEL == 19
    /* Apply: 1) cave page 0x089000 + mailbox page 0x46B000 -> sync -> 2) Send (0x082000) & Open (0x083000) hooks -> sync */
    ok = av_write_page_idx(pmem, (int)fd, 0);
    if (ok) ok = av_write_page_idx(pmem, (int)fd, 1);
    av_sync_page_sites(pmem[0], AV_PAGES[0]);
    if (ok) ok = av_write_page_idx(pmem, (int)fd, 2);
    if (ok) ok = av_write_page_idx(pmem, (int)fd, 3);
    av_sync_page_sites(pmem[2], AV_PAGES[2]);
    av_sync_page_sites(pmem[3], AV_PAGES[3]);
    if (ok) puts_("instruction caches: the code sites cleaned and invalidated on every processor\n");
#else
    /* Put Back: 1) disarm bt_enable (+0x40) & dsp_mode (+0x70), restore hooks -> sync -> drain 10ms -> restore cave & zero mbox+dsp */
    *(volatile u32 *)(pmem[1] + (MP_AV_MBOX_OFF + 0x40u - MP_AV_MBOX_PAGE)) = 0u;
    *(volatile u32 *)(pmem[1] + (MP_AV_MBOX_OFF + 0x70u - MP_AV_MBOX_PAGE)) = 0u;
    ok = av_write_page_idx(pmem, (int)fd, 2);
    if (ok) ok = av_write_page_idx(pmem, (int)fd, 3);
    av_sync_page_sites(pmem[2], AV_PAGES[2]);
    av_sync_page_sites(pmem[3], AV_PAGES[3]);
    if (ok) {
        sys_sleep_ms(10u);
        ok = av_write_page_idx(pmem, (int)fd, 0);
        if (ok) ok = av_write_page_idx(pmem, (int)fd, 1);
        av_sync_page_sites(pmem[0], AV_PAGES[0]);
        if (ok) puts_("instruction caches: the code sites cleaned and invalidated on every processor\n");
    }
#endif

    if (ok) {
        puts_("DONE: every site holds the target bytes (" MP_VERB ")\n");
        goto unmap_all;
    }

    /* Atomic reverse rollback */
    {
        int u3 = av_undo_page_idx(pmem, (int)fd, 3);
        int u2 = av_undo_page_idx(pmem, (int)fd, 2);
        av_sync_page_sites(pmem[3], AV_PAGES[3]);
        av_sync_page_sites(pmem[2], AV_PAGES[2]);
        int u1 = av_undo_page_idx(pmem, (int)fd, 1);
        int u0 = av_undo_page_idx(pmem, (int)fd, 0);
        av_sync_page_sites(pmem[0], AV_PAGES[0]);
        puts_((u0 && u1 && u2 && u3)
              ? "NOT DONE: a step failed; every site this run touched was put back\n"
              : "UNDO INCOMPLETE: main-processor memory may be partly changed; cold boot the camera before anything else\n");
    }

unmap_all:
    for (u32 p = 0; p < N_PAGES; p++) {
        if (pmem[p]) av_unmap_alias_page(res[p]);
    }
    sys_close((int)fd);
}

static void run(void) {
    i64 fd = sys_open(RESULT_PATH, F_NEW, 0600);
    if (fd < 0) return;
    out_fd = (int)fd;
    out_total = 0;
    puts_("readcheck 1 level "); putnum(LEVEL); puts_("\neuid "); putnum(sys_geteuid()); puts_("\n");
    level1();
    level19_avcam_bt();
    puts_("== done, bytes written before this line: "); putnum((i64)out_total); puts_("\n");
    if (out_fd >= 0) sys_close(out_fd);
    out_fd = -1;
}

#ifdef HOST_TEST
void avcam_bt_audio_run_for_test(void) { run(); }
#else
__attribute__((constructor)) static void avcam_bt_audio_ctor(void) { run(); }
#endif
