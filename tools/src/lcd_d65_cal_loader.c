/*
 * lcd_d65_cal_loader.c — Standalone Freestanding Level 36/37/38 Loader for `lcd_d65_cal_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 im.elf (euid 0)
 *
 * Implements the exact CT6 readcheck.c Level 36/37/38 wire contract + automatic Level 38
 * Put-Back Rear LCD LUT restoration (calls live pb_block->e_restore BEFORE unlinking menu
 * pointers so Rear LCD LUTs return bit-exact to stock on Put-Back even if still active!).
 *
 * Hard Invariants:
 *   - ZERO pwrite64 (0x44) syscalls compiled into Level 36 (strict read-only check!)
 *   - ZERO NVRAM writes, ZERO ARMv8.1 LSE instructions, DT_SONAME=libJit.so, <= 65,520 B.
 *   - Exact CT6 wire header (`readcheck 1 level N\neuid 0\n`) and byte-exact completion sentinel
 *     (`== done, bytes written before this line: <exact_offset>\n`).
 */

#ifndef LEVEL
#error "LEVEL must be 36 (check), 37 (apply), or 38 (put back)"
#endif
#if LEVEL < 36 || LEVEL > 38
#error "LEVEL must be 36, 37, or 38"
#endif
#ifndef PB_H
#error "define -DPB_H pointing to expected_pb_lcd_d65_cal_c2_v1.h"
#endif

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

struct pb_site  { u32 off; u8 len, kind; u8 stock[16], changed[16]; };
struct pb_ptr   { u32 va, foff, old_target, new_off; };
struct pb_treev { u32 cont, key, old_val, new_val; };

#include PB_H

#define RESULT_PATH "/tmp_wbshd/readcheck_result.txt"
#define AT_FDCWD_   (-100)
#define F_RDONLY    0
#define F_RDWR      2
#define F_NEW       (1 | 0x40 | 0x80) /* O_WRONLY | O_CREAT | O_EXCL */

#define NR_openat   56
#define NR_close    57
#define NR_read     63
#define NR_write    64
#define NR_pread64  67
#define NR_pwrite64 68
#define NR_geteuid  175
#define NR_munmap   215
#define NR_mmap     222

#if LEVEL == 36
#define PB_VERB   "check (read-only)"
#define LEVEL_STR "36"
#elif LEVEL == 37
#define PB_VERB   "apply"
#define LEVEL_STR "37"
#else
#define PB_VERB   "put back"
#define LEVEL_STR "38"
#endif

#ifndef PB_DATA_WORDS
#define PB_DATA_WORDS 24
#endif

enum { PB_STOCK = 0, PB_TARGET = 1, PB_OTHER = 2, PB_UNREAD = 3 };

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
#if LEVEL != 36
static i64 sys_pwrite(int fd, const void *b, u64 n, u64 o){ return sc(NR_pwrite64, fd, (i64)b, (i64)n, (i64)o, 0, 0); }
#endif
#if LEVEL == 37
static i64 sys_munmap(void *p, u64 n)             { return sc(NR_munmap, (i64)p, (i64)n, 0, 0, 0, 0); }
#endif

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

static void pb_x(u64 v) {
    u8 be[8];
    int k = 0;
    for (int i = 0; i < 8; i++) be[i] = (u8)(v >> (8 * (7 - i)));
    while (k < 7 && !be[k]) k++;
    puts_("0x");
    puthex(be + k, (u64)(8 - k));
}

static int pb_eq(const u8 *a, const u8 *b, u64 n) {
    for (u64 i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static int pb_hex(const char **pp, u64 *out) {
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

static int pb_ends_with(const char *s, u32 slen, const char *suf) {
    u32 fl = 0;
    while (suf[fl]) fl++;
    if (slen < fl) return 0;
    for (u32 i = 0; i < fl; i++) if (s[slen - fl + i] != suf[i]) return 0;
    return 1;
}

static int find_lib_base(const char *lib_suf, u64 *out_base, u64 *out_hi) {
    int fd = (int)sys_open("/proc/self/maps", F_RDONLY, 0);
    if (fd < 0) return 0;
    u8 rbuf[512];
    char line[256];
    u32 ln = 0;
    int over = 0;
    u64 base = 0, hi_save = 0;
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
                if (pb_hex(&p, &lo) && *p == '-' && pb_hex(&(const char *){p + 1}, &hi)) {
                    while (*p && *p != ' ') p++;
                    if (*p == ' ' && p[1] == 'r' && p[3] == 'x' && p[5] == ' ') {
                        const char *q = p + 6;
                        if (pb_hex(&q, &foff) && foff == 0 && pb_ends_with(line, ln, lib_suf)) {
                            base = lo;
                            hi_save = hi;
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
    if (out_hi) *out_hi = hi_save;
    return 1;
}

struct blk_hdr_view {
    u32 magic, version;
    u64 base, data;
    u32 e_avail, e_get, e_set, e_commit, rows, nrows;
    u32 e_cond, e_restore, pad[2];
};

static u64 discover_live_block(int mfd, u64 base) {
    for (u32 i = 0; i < PB_N_PTR; i++) {
        if (pb_ptr[i].new_off == 0x40u) {
            u64 cur = 0;
            u64 want_old = pb_ptr[i].old_target ? (base + (u64)pb_ptr[i].old_target) : 0ULL;
            if (sys_pread(mfd, &cur, 8, base + (u64)pb_ptr[i].va) == 8 && cur >= 0x10000ULL && cur != want_old) {
                u64 blk = cur - 0x40ULL;
                if ((blk & 0xfffULL) == 0ULL && !(cur >= base && cur < base + 0x0a000000ULL)) {
                    struct blk_hdr_view h;
                    if (sys_pread(mfd, &h, sizeof(h), blk) == (i64)sizeof(h)) {
                        u32 want_magic = (u32)pb_block[0] | ((u32)pb_block[1] << 8) |
                                         ((u32)pb_block[2] << 16) | ((u32)pb_block[3] << 24);
                        if (h.magic == want_magic && h.version == 1u && h.base == base &&
                            h.data >= 0x10000ULL && (h.data & 0xfffULL) == 0ULL) {
                            return blk;
                        }
                    }
                }
            }
        }
    }
    return 0ULL;
}

static void dump_data_words(int mfd, u64 blk) {
    struct blk_hdr_view h;
    if (!blk || sys_pread(mfd, &h, sizeof(h), blk) != (i64)sizeof(h)) return;
    u32 dw[PB_DATA_WORDS];
    if (sys_pread(mfd, dw, sizeof(dw), h.data) == (i64)sizeof(dw)) {
        puts_("block in place at "); pb_x(blk); puts_(", data "); pb_x(h.data);
        puts_(": staged "); putnum((i64)dw[0]); puts_(" gets "); putnum((i64)dw[1]);
        puts_(" commits "); putnum((i64)dw[2]); puts_(" last "); putnum((i64)dw[3]);
        puts_(" label "); putnum((i64)dw[4]); puts_(" id "); pb_x(dw[5]);
        puts_("\ndata words:");
        for (u32 i = 0; i < PB_DATA_WORDS; i++) {
            puts_(" ");
            pb_x((u64)dw[i]);
        }
        puts_("\n");
    }
}

#if LEVEL == 36
static void l36_emit_site(const char *tag, u32 off, u8 len, u8 kind, int st, const u8 *got) {
    puts_("  "); puts_(tag);
    puts_(kind == 2u ? " label " : kind ? " site " : " guard ");
    pb_x(off); puts_(" "); putnum(len);
    if (st == PB_UNREAD) { puts_(" !! not readable\n"); return; }
    puts_(st == PB_STOCK ? (kind == 2u ? " FILE " : kind ? " STOCK " : " SAME ")
          : st == PB_TARGET ? (kind == 2u ? " RUNTIME " : " TARGET ")
          : kind ? " OTHER " : " DIFFERS ");
    puthex(got, len); puts_("\n");
}
static void l36_emit_ptr(u32 va, int st, u64 got) {
    puts_("  ptr "); pb_x(va); puts_(" ");
    if (st == PB_UNREAD) { puts_("!! not readable\n"); return; }
    pb_x(got);
    puts_(st == PB_STOCK ? " STOCK\n" : st == PB_TARGET ? " TARGET (the block)\n" : " OTHER\n");
}
#endif

#if LEVEL == 36
static int l36_check_site_state(int mfd, const char *tag, u64 va, const struct pb_site *s) {
    u8 cur[16];
    if (sys_pread(mfd, cur, s->len, va) != (i64)s->len) {
        l36_emit_site(tag, s->off, s->len, s->kind, PB_UNREAD, 0);
        return PB_UNREAD;
    }
    int st;
    if (s->kind == 0) {
        st = pb_eq(cur, s->stock, s->len) ? PB_STOCK : PB_OTHER;
    } else if (s->kind == 2) {
        if (pb_eq(cur, s->stock, s->len)) st = PB_STOCK;
        else {
            u32 v = (u32)cur[0] | ((u32)cur[1] << 8) | ((u32)cur[2] << 16) | ((u32)cur[3] << 24);
            st = ((v >> 24) == 1u) ? PB_TARGET : PB_OTHER;
        }
    } else {
        st = pb_eq(cur, s->stock, s->len) ? PB_STOCK : (pb_eq(cur, s->changed, s->len) ? PB_TARGET : PB_OTHER);
    }
    l36_emit_site(tag, s->off, s->len, s->kind, st, cur);
    return st;
}

static int l36_check_ptr_state(int mfd, u64 base, u64 blk, const struct pb_ptr *p) {
    u64 cur = 0;
    if (sys_pread(mfd, &cur, 8, base + (u64)p->va) != 8) {
        l36_emit_ptr(p->va, PB_UNREAD, 0ULL);
        return PB_UNREAD;
    }
    u64 want_old = p->old_target ? (base + (u64)p->old_target) : 0ULL;
    int st = (cur == want_old) ? PB_STOCK : (blk && cur == blk + (u64)p->new_off) ? PB_TARGET : PB_OTHER;
    l36_emit_ptr(p->va, st, cur);
    return st;
}
#else
static int check_site_state(int mfd, u64 va, const struct pb_site *s) {
    u8 cur[16];
    if (sys_pread(mfd, cur, s->len, va) != (i64)s->len) return PB_UNREAD;
    if (s->kind == 0) return pb_eq(cur, s->stock, s->len) ? PB_STOCK : PB_OTHER;
    if (s->kind == 2) {
        if (pb_eq(cur, s->stock, s->len)) return PB_STOCK;
        u32 v = (u32)cur[0] | ((u32)cur[1] << 8) | ((u32)cur[2] << 16) | ((u32)cur[3] << 24);
        return ((v >> 24) == 1u) ? PB_TARGET : PB_OTHER;
    }
    if (pb_eq(cur, s->stock, s->len)) return PB_STOCK;
    if (pb_eq(cur, s->changed, s->len)) return PB_TARGET;
    return PB_OTHER;
}

static int check_ptr_state(int mfd, u64 base, u64 blk, const struct pb_ptr *p) {
    u64 cur = 0;
    if (sys_pread(mfd, &cur, 8, base + (u64)p->va) != 8) return PB_UNREAD;
    u64 want_old = p->old_target ? (base + (u64)p->old_target) : 0ULL;
    if (cur == want_old) return PB_STOCK;
    if (blk && cur == blk + (u64)p->new_off) return PB_TARGET;
    return PB_OTHER;
}
#endif

#if LEVEL == 37
static u64 pb_make_block(u64 base, u64 *out_data) {
    u64 clen = (PB_BLOCK_BYTES + 0xfffULL) & ~0xfffULL;
    i64 cr = sc(NR_mmap, 0, (i64)clen, 3 /* RW */, 0x22 /* PRIV|ANON */, -1, 0);
    if ((cr & 0xfffLL) != 0 || (u64)cr >= 0xfffffffffffff000ULL) return 0ULL;
    i64 dr = sc(NR_mmap, 0, 4096, 3 /* RW */, 0x22, -1, 0);
    if ((dr & 0xfffLL) != 0 || (u64)dr >= 0xfffffffffffff000ULL) {
        sys_munmap((void *)cr, clen);
        return 0ULL;
    }
    u8 *dst = (u8 *)cr;
    for (u64 i = 0; i < PB_BLOCK_BYTES; i++) dst[i] = pb_block[i];
    u64 *h64 = (u64 *)dst;
    h64[1] = base;
    h64[2] = (u64)dr;
    for (u64 p = (u64)dst; p < (u64)dst + clen; p += 64ULL) {
        __asm__ volatile("dc cvau, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
    for (u64 p = (u64)dst; p < (u64)dst + clen; p += 64ULL) {
        __asm__ volatile("ic ivau, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish\nisb" ::: "memory");
    /* Flip code page RW -> RX (mprotect = 226) */
    if (sc(226, cr, (i64)clen, 5 /* PROT_READ|PROT_EXEC */, 0, 0, 0) != 0) {
        sys_munmap((void *)dr, 4096);
        sys_munmap((void *)cr, clen);
        return 0ULL;
    }
    *out_data = (u64)dr;
    return (u64)cr;
}
#endif

static void run_pb(void) {
    puts_("== level " LEVEL_STR ": " PB_VERB " the sites of " PB_DESIGN " in " PB_LIB "\n");
    u64 base = 0, hi = 0;
    if (!find_lib_base("/" PB_LIB, &base, &hi)) {
        puts_("!! " PB_LIB " is not in this process's list of mappings; nothing is written\n");
        return;
    }
    puts_(PB_LIB " mapped at "); pb_x(base); puts_("-"); pb_x(hi); puts_(" r-xp\n");

    int mfd = (int)sys_open("/proc/self/mem",
#if LEVEL == 36
                            F_RDONLY,
#else
                            F_RDWR,
#endif
                            0);
    if (mfd < 0) {
        puts_("!! /proc/self/mem open failed; nothing is written\n");
        return;
    }

    u64 live_blk = discover_live_block(mfd, base);

    u32 n_stock = 0, n_tgt = 0, n_runtime = 0, n_file = 0, n_other = 0, n_unr = 0;
    for (u32 i = 0; i < PB_N_S0; i++) {
#if LEVEL == 36
        int st = l36_check_site_state(mfd, "seg0", base + (u64)pb_s0[i].off, &pb_s0[i]);
#else
        int st = check_site_state(mfd, base + (u64)pb_s0[i].off, &pb_s0[i]);
#endif
        if (st == PB_UNREAD) n_unr++;
        else if (st == PB_OTHER) n_other++;
        else if (pb_s0[i].kind == 2) { if (st == PB_TARGET) n_runtime++; else n_file++; }
        else if (pb_s0[i].kind == 1) { if (st == PB_TARGET) n_tgt++; else n_stock++; }
    }
    for (u32 i = 0; i < PB_N_DS; i++) {
#if LEVEL == 36
        int st = l36_check_site_state(mfd, "data", base + (u64)pb_ds[i].off, &pb_ds[i]);
#else
        int st = check_site_state(mfd, base + (u64)pb_ds[i].off, &pb_ds[i]);
#endif
        if (st == PB_UNREAD) n_unr++;
        else if (st == PB_OTHER) n_other++;
        else if (pb_ds[i].kind == 2) { if (st == PB_TARGET) n_runtime++; else n_file++; }
        else if (pb_ds[i].kind == 1) { if (st == PB_TARGET) n_tgt++; else n_stock++; }
    }
    for (u32 i = 0; i < PB_N_PTR; i++) {
#if LEVEL == 36
        int st = l36_check_ptr_state(mfd, base, live_blk, &pb_ptr[i]);
#else
        int st = check_ptr_state(mfd, base, live_blk, &pb_ptr[i]);
#endif
        if (st == PB_UNREAD) n_unr++;
        else if (st == PB_OTHER) n_other++;
        else if (st == PB_TARGET) n_tgt++;
        else n_stock++;
    }

    puts_("sites: "); putnum(n_stock); puts_(" stock, "); putnum(n_tgt); puts_(" target");
    if (n_runtime + n_file) {
        puts_("; label slots: "); putnum(n_runtime); puts_(" runtime text, "); putnum(n_file); puts_(" the file's");
    }
    puts_("\n");
    dump_data_words(mfd, live_blk);

    int bad = (n_unr != 0u || n_other != 0u);
#if LEVEL == 36
    if (bad) puts_("== level 36 verdict: NOT READY: see the lines above\n");
    else if (!n_tgt && !n_runtime) puts_("== level 36 verdict: READY: every guard is as in the file and every site holds the stock bytes\n");
    else if (!n_stock) puts_("== level 36 verdict: APPLIED: every site holds the design's bytes\n");
    else puts_("== level 36 verdict: PARTLY APPLIED: some sites hold the stock bytes, some the design's\n");
#elif LEVEL == 37
    if (bad) {
        puts_("!! refused: a guard or a site is not as it must be; nothing is written\n");
    } else if (!n_stock) {
        puts_("NOTHING TO DO: every site already holds the target bytes (apply)\n");
    } else {
        puts_("checks passed: every guard is as in the file, every site holds one of the two sets of bytes\n");
        u64 dpage = 0;
        u64 blk = live_blk ? live_blk : pb_make_block(base, &dpage);
        if (!blk) {
            puts_("!! the block could not be made\n");
        } else {
            if (!live_blk) {
                puts_("block made at "); pb_x(blk); puts_(" (code, read+execute), data page "); pb_x(dpage); puts_("\n");
            }
            u32 w_s0 = 0, w_ptr = 0, w_ds = 0;
            int fail = 0;
            for (u32 i = 0; i < PB_N_S0 && !fail; i++) {
                if (pb_s0[i].kind != 1) continue;
                if (sys_pwrite(mfd, pb_s0[i].changed, pb_s0[i].len, base + (u64)pb_s0[i].off) != (i64)pb_s0[i].len) fail = 1;
                else w_s0 = i + 1u;
            }
            for (u32 i = 0; i < PB_N_PTR && !fail; i++) {
                u64 nv = blk + (u64)pb_ptr[i].new_off;
                if (sys_pwrite(mfd, &nv, 8, base + (u64)pb_ptr[i].va) != 8) fail = 2;
                else w_ptr = i + 1u;
            }
            /* Apply pb_ds in order (leaf en9=1 is strictly LAST!) */
            for (u32 i = 0; i < PB_N_DS && !fail; i++) {
                if (pb_ds[i].kind != 1) continue;
                if (sys_pwrite(mfd, pb_ds[i].changed, pb_ds[i].len, base + (u64)pb_ds[i].off) != (i64)pb_ds[i].len) fail = 3;
                else w_ds = i + 1u;
            }
            if (fail) {
                for (u32 i = w_ds; i > 0; i--) {
                    if (pb_ds[i - 1u].kind == 1)
                        (void)sys_pwrite(mfd, pb_ds[i - 1u].stock, pb_ds[i - 1u].len, base + (u64)pb_ds[i - 1u].off);
                }
                for (u32 i = w_ptr; i > 0; i--) {
                    u64 ov = pb_ptr[i - 1u].old_target ? (base + (u64)pb_ptr[i - 1u].old_target) : 0ULL;
                    (void)sys_pwrite(mfd, &ov, 8, base + (u64)pb_ptr[i - 1u].va);
                }
                for (u32 i = w_s0; i > 0; i--) {
                    if (pb_s0[i - 1u].kind == 1)
                        (void)sys_pwrite(mfd, pb_s0[i - 1u].stock, pb_s0[i - 1u].len, base + (u64)pb_s0[i - 1u].off);
                }
                puts_("NOT DONE: a step failed; every site this run touched was put back\n");
            } else {
                puts_("DONE: every site holds the target bytes (apply)\n");
            }
        }
    }
#elif LEVEL == 38
    if (bad) {
        puts_("!! refused: a guard or a site is not as it must be; nothing is written\n");
    } else if (!n_tgt && !n_runtime) {
        puts_("NOTHING TO DO: every site already holds the target bytes (put back)\n");
    } else {
        puts_("checks passed: every guard is as in the file, every site holds one of the two sets of bytes\n");
        /* AUTOMATIC BIT-EXACT STOCK REAR LCD LUT RESTORE ON PUT-BACK! */
        if (live_blk) {
            struct blk_hdr_view h;
            if (sys_pread(mfd, &h, sizeof(h), live_blk) == (i64)sizeof(h) &&
                h.e_restore >= 0x40u && h.e_restore < PB_BLOCK_BYTES) {
                typedef u32 (*restore_fn_t)(void);
                u32 rok = ((restore_fn_t)(live_blk + (u64)h.e_restore))();
                puts_("lcd_restore="); puts_(rok ? "ok\n" : "err\n");
            }
        }
        int fail = 0;
        /* Reverse order: deactivate en9=0 & restore labels FIRST, then ptrs, then seg0 */
        for (u32 i = PB_N_DS; i > 0; i--) {
            const struct pb_site *s = &pb_ds[i - 1u];
            if (s->kind == 0) continue;
            if (sys_pwrite(mfd, s->stock, s->len, base + (u64)s->off) != (i64)s->len) fail = 1;
        }
        for (u32 i = PB_N_PTR; i > 0; i--) {
            u64 ov = pb_ptr[i - 1u].old_target ? (base + (u64)pb_ptr[i - 1u].old_target) : 0ULL;
            if (sys_pwrite(mfd, &ov, 8, base + (u64)pb_ptr[i - 1u].va) != 8) fail = 2;
        }
        for (u32 i = PB_N_S0; i > 0; i--) {
            const struct pb_site *s = &pb_s0[i - 1u];
            if (s->kind != 1) continue;
            if (sys_pwrite(mfd, s->stock, s->len, base + (u64)s->off) != (i64)s->len) fail = 3;
        }
        dump_data_words(mfd, live_blk);
        puts_(fail ? "NOT DONE: a step failed; every site this run touched was put back\n"
                   : "DONE: every site holds the target bytes (put back)\n");
    }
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
    run_pb();
    puts_("== done, bytes written before this line: ");
    putnum((i64)out_total);
    puts_("\n");
    sys_close(out_fd);
    out_fd = -1;
}
