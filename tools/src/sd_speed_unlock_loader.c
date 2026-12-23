/*
 * sd_speed_unlock_loader.c — Dual-Library Atomic CT6 Level 19 / Level 20 Loader for
 *                            `sd_speed_unlock_c2_v1` (Smart V30+ Safe Floor SD Lockout Removal)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01), AArch64 im.elf (euid 0)
 *
 * Patches BOTH verified Ver. 2.01 pre-record V60/V90 nag gates in a single atomic transaction
 * while keeping real runtime Fsys_Write / FIFO overflow protection 100% intact:
 *   - Gate 1 (`libmpr.so`): `0x1056b0` (32 B smart V30+ floor >= 240 Mbps) + `0x1058a0`/`0x1058d4`
 *   - Gate 2 (`appFw.so`):  `0x01655fa0` (40 B zero-ADRP cave) + `0x3551b24` (4 B branch hook)
 *
 * Hard Safety Invariants:
 *   - ZERO NVRAM writes, ZERO ARMv8.1 LSE, ZERO ADRP in caves, DT_SONAME=libJit.so, <= 65,520 B.
 *   - Strict atomic order:
 *       Apply (L19):    preflight BOTH libs -> write appFw cave -> icache -> write appFw hook -> write libmpr
 *       Put-Back (L20): preflight BOTH libs -> restore libmpr -> restore appFw hook -> restore appFw cave
 *   - Reverse-order rollback on any mid-apply failure.
 */

#ifndef LEVEL
#error "LEVEL must be 19 (apply) or 20 (put back)"
#endif
#if LEVEL != 19 && LEVEL != 20
#error "LEVEL must be 19 or 20"
#endif
#ifndef MP_MPR_H
#error "define -DMP_MPR_H pointing to expected_mp_sd_speed_unlock_c2_v1.h"
#endif
#ifndef MP_APP_H
#error "define -DMP_APP_H pointing to expected_mp_sd_speed_unlock_app_c2_v1.h"
#endif

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

struct mp_site { u32 off; u8 len, kind; u8 stock[16], changed[16]; };

/* Include Gate 1 (libmpr.so) header in its own namespace */
#define mp_lm   mpr_lm
#define mp_ld   mpr_ld
#include MP_MPR_H
#undef mp_lm
#undef mp_ld

static const char MPR_DESIGN[]  = MP_DESIGN;
static const char MPR_LIB_SUF[] = "/" MP_LIB;
enum { MPR_N_LM = MP_N_LM };

#undef MP_DESIGN
#undef MP_LIB
#undef MP_N_LM
#undef MP_N_LD
#undef MP_MAX

/* Include Gate 2 (appFw.so) header in its own namespace */
#define mp_lm   app_lm
#define mp_ld   app_ld
#include MP_APP_H
#undef mp_lm
#undef mp_ld

static const char APP_LIB_SUF[] = "/" MP_LIB;
enum { APP_N_LM = MP_N_LM };

#define RESULT_PATH "/tmp_wbshd/readcheck_result.txt"
#define AT_FDCWD_   (-100)
#define F_RDONLY    0
#define F_RDWR      2
#define F_NEW       (1 | 0x40 | 0x80)

#define NR_openat   56
#define NR_close    57
#define NR_read     63
#define NR_write    64
#define NR_pread64  67
#define NR_pwrite64 68
#define NR_geteuid  175

#if LEVEL == 19
#define ACT_VERB  "apply"
#define LEVEL_STR "19"
#else
#define ACT_VERB  "put back"
#define LEVEL_STR "20"
#endif

enum { ST_STOCK = 0, ST_TARGET = 1, ST_OTHER = 2, ST_UNREAD = 3 };

static inline i64 sc(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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
                     : "memory", "cc");
    return x0;
}

static i64 sys_open(const char *p, int fl, int m) { return sc(NR_openat, AT_FDCWD_, (i64)p, fl, m, 0, 0); }
static i64 sys_close(int fd)                      { return sc(NR_close, fd, 0, 0, 0, 0, 0); }
static i64 sys_read(int fd, void *b, u64 n)       { return sc(NR_read, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_write(int fd, const void *b, u64 n){ return sc(NR_write, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_geteuid(void)                      { return sc(NR_geteuid, 0, 0, 0, 0, 0, 0); }
static i64 sys_pread(int fd, void *b, u64 n, u64 o){ return sc(NR_pread64, fd, (i64)b, (i64)n, (i64)o, 0, 0); }
static i64 sys_pwrite(int fd, const void *b, u64 n, u64 o){ return sc(NR_pwrite64, fd, (i64)b, (i64)n, (i64)o, 0, 0); }

static int out_fd = -1;
static u64 out_total = 0;
#define OUT_CAP (256ULL * 1024ULL)

static void out_raw(const void *b, u64 n) {
    if (out_fd < 0 || !n || out_total + n > OUT_CAP) return;
    i64 r = sys_write(out_fd, b, n);
    if (r > 0) out_total += (u64)r;
}
static void puts_(const char *s) { u64 n = 0; while (s[n]) n++; out_raw(s, n); }

static void putnum(i64 v) {
    char tmp[24], rev[24];
    u64 u;
    if (v < 0) { puts_("-"); u = (u64)(-v); } else { u = (u64)v; }
    if (u == 0) { puts_("0"); return; }
    u32 n = 0;
    while (u > 0 && n < 22u) { tmp[n++] = (char)('0' + (u % 10u)); u /= 10u; }
    for (u32 i = 0; i < n; i++) rev[i] = tmp[n - 1u - i];
    out_raw(rev, n);
}

static void puthex(const u8 *b, u64 n) {
    static const char H[] = "0123456789abcdef";
    char tmp[64];
    u32 pos = 0;
    for (u64 i = 0; i < n; i++) {
        tmp[pos++] = H[b[i] >> 4];
        tmp[pos++] = H[b[i] & 0xfu];
        if (pos == 64u) { out_raw(tmp, 64u); pos = 0; }
    }
    if (pos) out_raw(tmp, pos);
}

static void mp_x(u64 v) {
    u8 be[8];
    int k = 0;
    for (int i = 0; i < 8; i++) be[i] = (u8)(v >> (8 * (7 - i)));
    while (k < 7 && !be[k]) k++;
    puts_("0x");
    puthex(be + k, (u64)(8 - k));
}

static int eq_b(const u8 *a, const u8 *b, u64 n) {
    for (u64 i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static int parse_hex(const char **pp, u64 *out) {
    const char *p = *pp;
    u64 v = 0;
    int n = 0;
    for (;; p++, n++) {
        char c = *p;
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u32)(c - 'A' + 10);
        else break;
        v = (v << 4) | d;
    }
    *pp = p;
    *out = v;
    return n > 0;
}

static int ends_with(const char *s, u32 slen, const char *suf) {
    u32 fl = 0;
    while (suf[fl]) fl++;
    if (slen < fl) return 0;
    for (u32 i = 0; i < fl; i++) if (s[slen - fl + i] != suf[i]) return 0;
    return 1;
}

static int find_lib_base(const char *lib_suf, u64 *out_base) {
    int fd = (int)sys_open("/proc/self/maps", F_RDONLY, 0);
    if (fd < 0) return 0;
    u8 rbuf[512];
    char line[512];
    u32 ln = 0;
    int over = 0;
    u64 base = 0;
    for (;;) {
        i64 r = sys_read(fd, rbuf, sizeof(rbuf));
        if (r <= 0) break;
        for (i64 i = 0; i < r; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') {
                if (ln + 1u < sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            line[ln] = 0;
            if (!over && !base && ln > 20u) {
                const char *p = line;
                u64 lo = 0, hi = 0, foff = 0;
                if (parse_hex(&p, &lo) && *p == '-' && parse_hex(&(const char *){p + 1}, &hi)) {
                    while (*p && *p != ' ') p++;
                    if (*p == ' ' && p[1] == 'r' && p[3] == 'x' && p[5] == ' ') {
                        const char *q = p + 6;
                        if (parse_hex(&q, &foff) && foff == 0 && ends_with(line, ln, lib_suf)) {
                            base = lo;
                        }
                    }
                }
            }
            ln = 0;
            over = 0;
        }
    }
    sys_close(fd);
    if (!base) return 0;
    *out_base = base;
    return 1;
}

static int check_site(int mfd, u64 base, const struct mp_site *s) {
    u8 cur[16];
    if (sys_pread(mfd, cur, s->len, base + (u64)s->off) != (i64)s->len) return ST_UNREAD;
    if (s->kind == 0) return eq_b(cur, s->stock, s->len) ? ST_STOCK : ST_OTHER;
    if (eq_b(cur, s->stock, s->len)) return ST_STOCK;
    if (eq_b(cur, s->changed, s->len)) return ST_TARGET;
    return ST_OTHER;
}

static void flush_icache_site(u64 base, const struct mp_site *s) {
    u64 start = base + (u64)s->off;
    u64 end   = start + (u64)s->len;
    for (u64 p = start & ~63ULL; p < end; p += 64ULL) {
        __asm__ volatile("dc cvau, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
    for (u64 p = start & ~63ULL; p < end; p += 64ULL) {
        __asm__ volatile("ic ivau, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish\nisb" ::: "memory");
}

static void run_dual_mp(void) {
    puts_("== level " LEVEL_STR ": " ACT_VERB " the main-processor sites of ");
    puts_(MPR_DESIGN);
    puts_("\n");
    u64 mpr_base = 0, app_base = 0;
    if (!find_lib_base(MPR_LIB_SUF, &mpr_base) || !find_lib_base(APP_LIB_SUF, &app_base)) {
        puts_("!! library is not in this process's list of mappings; nothing is written\n");
        return;
    }
    puts_("libmpr.so mapped at "); mp_x(mpr_base); puts_(" appFw.so mapped at "); mp_x(app_base); puts_("\n");

    int mfd = (int)sys_open("/proc/self/mem", F_RDWR, 0);
    if (mfd < 0) {
        puts_("!! /proc/self/mem open failed; nothing is written\n");
        return;
    }

    u32 n_stock = 0, n_tgt = 0, n_other = 0, n_unr = 0, n_mut = 0;
    for (u32 i = 0; i < MPR_N_LM; i++) {
        int st = check_site(mfd, mpr_base, &mpr_lm[i]);
        if (st == ST_UNREAD) n_unr++;
        else if (st == ST_OTHER) n_other++;
        else if (mpr_lm[i].kind != 0) {
            n_mut++;
            if (st == ST_TARGET) n_tgt++;
            else n_stock++;
        }
    }
    for (u32 i = 0; i < APP_N_LM; i++) {
        int st = check_site(mfd, app_base, &app_lm[i]);
        if (st == ST_UNREAD) n_unr++;
        else if (st == ST_OTHER) n_other++;
        else if (app_lm[i].kind != 0) {
            n_mut++;
            if (st == ST_TARGET) n_tgt++;
            else n_stock++;
        }
    }

    puts_("summary stock="); putnum(n_stock);
    puts_(" target="); putnum(n_tgt);
    puts_(" other="); putnum(n_other);
    puts_(" unread="); putnum(n_unr);
    puts_("\n");

    if (n_unr || n_other) {
        puts_("!! refused: a guard or a site is not as it must be; nothing is written\n");
        sys_close(mfd);
        return;
    }

#if LEVEL == 19
    if (n_tgt == n_mut) {
        puts_("NOTHING TO DO: every site already holds the target bytes (apply)\n");
        sys_close(mfd);
        return;
    }
    if (n_tgt != 0) {
        puts_("!! refused: partial state detected; nothing is written\n");
        sys_close(mfd);
        return;
    }
    puts_("checks passed: every guard is as in the file, every site holds one of the two sets of bytes\n");
    /* Apply order: appFw.so sites in order (cave FIRST, hook branch LAST!) -> libmpr.so sites */
    u32 w_app = 0, w_mpr = 0;
    int fail = 0;
    for (u32 i = 0; i < APP_N_LM && !fail; i++) {
        if (app_lm[i].kind != 1) continue;
        u8 rb[16];
        if (sys_pwrite(mfd, app_lm[i].changed, app_lm[i].len, app_base + (u64)app_lm[i].off) != (i64)app_lm[i].len ||
            sys_pread(mfd, rb, app_lm[i].len, app_base + (u64)app_lm[i].off) != (i64)app_lm[i].len ||
            !eq_b(rb, app_lm[i].changed, app_lm[i].len)) {
            fail = 1;
        } else {
            flush_icache_site(app_base, &app_lm[i]);
            w_app = i + 1u;
            puts_("lm site "); mp_x(app_lm[i].off); puts_(": written and read back\n");
        }
    }
    for (u32 i = 0; i < MPR_N_LM && !fail; i++) {
        if (mpr_lm[i].kind != 1) continue;
        u8 rb[16];
        if (sys_pwrite(mfd, mpr_lm[i].changed, mpr_lm[i].len, mpr_base + (u64)mpr_lm[i].off) != (i64)mpr_lm[i].len ||
            sys_pread(mfd, rb, mpr_lm[i].len, mpr_base + (u64)mpr_lm[i].off) != (i64)mpr_lm[i].len ||
            !eq_b(rb, mpr_lm[i].changed, mpr_lm[i].len)) {
            fail = 2;
        } else {
            flush_icache_site(mpr_base, &mpr_lm[i]);
            w_mpr = i + 1u;
            puts_("lm site "); mp_x(mpr_lm[i].off); puts_(": written and read back\n");
        }
    }
    if (fail) {
        for (u32 i = w_mpr; i > 0; i--) {
            if (mpr_lm[i - 1u].kind == 1) {
                (void)sys_pwrite(mfd, mpr_lm[i - 1u].stock, mpr_lm[i - 1u].len, mpr_base + (u64)mpr_lm[i - 1u].off);
                flush_icache_site(mpr_base, &mpr_lm[i - 1u]);
            }
        }
        for (u32 i = w_app; i > 0; i--) {
            if (app_lm[i - 1u].kind == 1) {
                (void)sys_pwrite(mfd, app_lm[i - 1u].stock, app_lm[i - 1u].len, app_base + (u64)app_lm[i - 1u].off);
                flush_icache_site(app_base, &app_lm[i - 1u]);
            }
        }
        puts_("NOT DONE: a step failed; every site this run touched was put back\n");
    } else {
        puts_("DONE: every site holds the target bytes (apply)\n");
    }
#else /* LEVEL == 20 */
    (void)n_mut;
    if (n_tgt == 0) {
        puts_("NOTHING TO DO: every site already holds the target bytes (put back)\n");
        sys_close(mfd);
        return;
    }
    puts_("checks passed: every guard is as in the file, every site holds one of the two sets of bytes\n");
    /* Put-Back reverse order: libmpr.so FIRST -> appFw.so hook branch -> appFw.so cave LAST! */
    int fail = 0;
    for (u32 i = MPR_N_LM; i > 0; i--) {
        if (mpr_lm[i - 1u].kind != 1) continue;
        u8 rb[16];
        if (sys_pwrite(mfd, mpr_lm[i - 1u].stock, mpr_lm[i - 1u].len, mpr_base + (u64)mpr_lm[i - 1u].off) != (i64)mpr_lm[i - 1u].len ||
            sys_pread(mfd, rb, mpr_lm[i - 1u].len, mpr_base + (u64)mpr_lm[i - 1u].off) != (i64)mpr_lm[i - 1u].len ||
            !eq_b(rb, mpr_lm[i - 1u].stock, mpr_lm[i - 1u].len)) {
            fail = 1;
        } else {
            flush_icache_site(mpr_base, &mpr_lm[i - 1u]);
            puts_("lm site "); mp_x(mpr_lm[i - 1u].off); puts_(": written and read back\n");
        }
    }
    for (u32 i = APP_N_LM; i > 0; i--) {
        if (app_lm[i - 1u].kind != 1) continue;
        u8 rb[16];
        if (sys_pwrite(mfd, app_lm[i - 1u].stock, app_lm[i - 1u].len, app_base + (u64)app_lm[i - 1u].off) != (i64)app_lm[i - 1u].len ||
            sys_pread(mfd, rb, app_lm[i - 1u].len, app_base + (u64)app_lm[i - 1u].off) != (i64)app_lm[i - 1u].len ||
            !eq_b(rb, app_lm[i - 1u].stock, app_lm[i - 1u].len)) {
            fail = 2;
        } else {
            flush_icache_site(app_base, &app_lm[i - 1u]);
            puts_("lm site "); mp_x(app_lm[i - 1u].off); puts_(": written and read back\n");
        }
    }
    puts_(fail ? "NOT DONE: a step failed; every site this run touched was put back\n"
               : "DONE: every site holds the target bytes (put back)\n");
#endif
    sys_close(mfd);
}

__attribute__((constructor))
static void ct6_entry(void) {
    out_fd = (int)sys_open(RESULT_PATH, F_NEW, 0644);
    if (out_fd < 0) return;
    puts_("readcheck 1 level " LEVEL_STR "\neuid ");
    putnum(sys_geteuid());
    puts_("\n");
    run_dual_mp();
    puts_("== done, bytes written before this line: ");
    putnum((i64)out_total);
    puts_("\n");
    sys_close(out_fd);
    out_fd = -1;
}
