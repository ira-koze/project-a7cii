/*
 * cache_rec_loader.c — Standalone Freestanding Levels 36/37/38 Loader for `cache_rec_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 im.elf (euid 0)
 *
 * Implements the exact CT6 readcheck.c Level 36/37/38 wire contract:
 *   - Strict Level 36 compile-time read-only guarantee (ZERO pwrite64 syscalls when LEVEL == 36!)
 *   - W^X anonymous RX code block (PROT_READ|PROT_EXEC + dc cvau / ic ivau) + 4 KB RW data page
 *   - RB-tree `pb_trees` support (0x07602F70 aliases 765..770: 242 -> 191)
 *   - Graceful Level 38 cleanup via `hdr.e_putback` (+0x34): drains background worker,
 *     unmaps lazy rolling scratch (`mmap_live == 0`), and clears NATV corner pill
 *     BEFORE restoring appFw.so sites, pointers & RB-tree nodes in reverse order!
 *   - 0 NVRAM, 0 NAND, 0 ARMv8.1 LSE, 0 FP/SIMD, DT_SONAME=libJit.so, <= 65,520 B.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef LEVEL
#define LEVEL 36
#endif
#if LEVEL < 36 || LEVEL > 38
#error "cache_rec_loader.c supports LEVEL 36, 37, or 38 only"
#endif
#ifndef PB_H
#error "Need -DPB_H=\"expected_pb_cache_rec_c2_v1.h\""
#endif

#ifndef TEST_ROOT
#define TEST_ROOT ""
#endif
#define RESULT_PATH TEST_ROOT "/tmp_wbshd/readcheck_result.txt"
#define TOTAL_CAP   (1024 * 1024)

#define RC_STR_(x) #x
#define RC_STR(x)  RC_STR_(x)

typedef unsigned char u8;
typedef unsigned int  u32;
typedef unsigned long u64;
typedef long          i64;

struct pb_site  { u32 off; u8 len, kind; u8 stock[16], changed[16]; };
struct pb_ptr   { u32 va, foff, old_target, new_off; };
struct pb_treev { u32 va; int key, old, new; };

#include PB_H

#ifndef PB_MAX
#define PB_MAX 96
#endif
_Static_assert(PB_N_S0 >= 1 && PB_N_S0 <= PB_MAX && PB_N_DS <= PB_MAX && PB_N_PTR <= PB_MAX && PB_N_TREE <= PB_MAX, "pb sizes");
_Static_assert(PB_BLOCK_BYTES >= 0x40, "cache_rec block header");

#define NR_openat   56L
#define NR_close    57L
#define NR_read     63L
#define NR_write    64L
#define NR_pread64  67L
#define NR_pwrite64 68L
#define NR_geteuid  175L
#define NR_munmap   215L
#define NR_mmap     222L

#define AT_FDCWD (-100L)
#define F_RDONLY 0L
#define F_NEW    (1L | 0x40L | 0x80L)

#if LEVEL == 36
#define PB_VERB "check (read-only)"
#elif LEVEL == 37
#define PB_VERB "apply"
#else
#define PB_VERB "put back"
#endif

enum { PB_STOCK = 0, PB_TARGET = 1, PB_OTHER = 2, PB_UNREAD = 3 };

static inline i64 sc(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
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

static i64 sys_open(const char *p, i64 flags, i64 mode) { return sc(NR_openat, AT_FDCWD, (i64)p, flags, mode, 0, 0); }
static i64 sys_read(int fd, void *b, u64 n)             { return sc(NR_read, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_write(int fd, const void *b, u64 n)      { return sc(NR_write, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_close(int fd)                            { return sc(NR_close, fd, 0, 0, 0, 0, 0); }
static i64 sys_geteuid(void)                            { return sc(NR_geteuid, 0, 0, 0, 0, 0, 0); }
#if LEVEL == 37
static i64 sys_munmap(void *p, u64 len)                 { return sc(NR_munmap, (i64)p, (i64)len, 0, 0, 0, 0); }
#endif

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
    char t[24]; int i = 23; int neg = v < 0; u64 u = neg ? (u64)(-v) : (u64)v;
    t[i] = 0;
    do { t[--i] = (char)('0' + u % 10); u /= 10; } while (u);
    if (neg) t[--i] = '-';
    puts_(t + i);
}

static void puthex(const u8 *b, u64 n) {
    static const char d[] = "0123456789abcdef";
    for (u64 i = 0; i < n; i++) { char c[2] = { d[b[i] >> 4], d[b[i] & 15] }; put(c, 2); }
}

static void pb_x(u64 v) {
    u8 be[8]; int k = 0;
    for (int i = 0; i < 8; i++) be[i] = (u8)(v >> (8 * (7 - i)));
    while (k < 7 && !be[k]) k++;
    puts_("0x"); puthex(be + k, (u64)(8 - k));
}

static i64 pb_pm = -1;
static u64 pb_lo, pb_hi, pb_block_at;
static u64 pb_node[PB_MAX];
static u8  pb_got_s0[PB_MAX][16];
static u8  pb_got_ds[PB_MAX][16];

__attribute__((noinline)) static int pb_rd(u64 at, void *out, u64 n) {
    return sc(NR_pread64, pb_pm, (i64)out, (i64)n, (i64)at, 0, 0) == (i64)n;
}
#if LEVEL != 36
__attribute__((noinline)) static int pb_wr(u64 at, const void *in, u64 n) {
    return sc(NR_pwrite64, pb_pm, (i64)in, (i64)n, (i64)at, 0, 0) == (i64)n;
}
#endif

static int pb_eq(const u8 *a, const u8 *b, u64 n) {
    for (u64 i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static int pb_hex(const char **pp, u64 *out) {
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

static int pb_line(const char *s, u64 n, int want_base, u64 at, u64 len, u64 *lo, u64 *hi, u64 *foff, char *perms) {
    static const volatile char want[] = "/" PB_LIB;
    u64 w = sizeof want - 1, a, b, off;
    const char *p = s;
    if (n < w) return 0;
    for (u64 k = 0; k < w; k++) if (s[n - w + k] != want[k]) return 0;
    if (!pb_hex(&p, &a) || *p++ != '-' || !pb_hex(&p, &b) || *p++ != ' ') return 0;
    for (int k = 0; k < 4; k++) { if (!*p) return 0; perms[k] = *p++; }
    perms[4] = 0;
    if (*p++ != ' ' || !pb_hex(&p, &off) || b <= a) return 0;
    if (want_base) {
        if (off != 0) return 0;
        *lo = a; *hi = b;
        return 1;
    }
    if (at < a || at >= b || len > b - at) return 0;
    *foff = off + (at - a);
    return 1;
}

__attribute__((noinline)) static int pb_maps(int want_base, u64 at, u64 len, u64 *lo, u64 *hi, u64 *foff, char *perms) {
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
            if (!over && !found && pb_line(line, n, want_base, at, len, lo, hi, foff, perms)) found = 1;
            n = 0; over = 0;
        }
    }
    sys_close((int)fd);
    return found;
}

static int pb_mapped(u64 va, u64 len, u64 foff_want) {
    u64 lo, hi, foff = 0; char perms[8];
    return pb_maps(0, pb_lo + va, len, &lo, &hi, &foff, perms) && perms[0] == 'r' && foff == foff_want;
}

static int pb_site_chk(const char *tag, const struct pb_site *e, int mapped, u8 *got) {
    puts_("  "); puts_(tag); puts_(e->kind == 2 ? " label " : e->kind ? " site " : " guard "); pb_x(e->off); puts_(" "); putnum(e->len);
    if (!mapped) { puts_(" !! not in a readable mapping of " PB_LIB " at its file offset\n"); return PB_UNREAD; }
    if (e->len > 16 || !pb_rd(pb_lo + e->off, got, e->len)) { puts_(" !! not readable\n"); return PB_UNREAD; }
    int st;
    if (e->kind == 2) st = pb_eq(got, e->stock, e->len) ? PB_STOCK : (e->len == 4 && got[3] == 1) ? PB_TARGET : PB_OTHER;
    else st = pb_eq(got, e->stock, e->len) ? PB_STOCK : (e->kind && pb_eq(got, e->changed, e->len)) ? PB_TARGET : PB_OTHER;
    puts_(st == PB_STOCK ? (e->kind == 2 ? " FILE " : e->kind ? " STOCK " : " SAME ")
          : st == PB_TARGET ? (e->kind == 2 ? " RUNTIME " : " TARGET ")
          : e->kind ? " OTHER " : " DIFFERS ");
    puthex(got, e->len); puts_("\n");
    return st;
}

__attribute__((noinline)) static int pb_block_ok(u64 b) {
    static u8 got[256];
    u64 words[2] = { 0, 0 }, nb = PB_BLOCK_BYTES; u32 w = 0;
    if (!b || (b & 0xfff) || nb < 0x40) return 0;
    for (u64 o = 0; o < nb; o += sizeof got) {
        u64 n = nb - o < sizeof got ? nb - o : sizeof got;
        if (!pb_rd(b + o, got, n)) return 0;
        for (u64 i = 0; i < n; i++)
            if ((o + i < 8 || o + i >= 24) && got[i] != pb_block[o + i]) return 0;
    }
    if (!pb_rd(b + 8, words, 16) || words[0] != pb_lo || !pb_rd(words[1], &w, 4)) return 0;
    return 1;
}

static u64 ptr_stock_val(const struct pb_ptr *p) {
    return p->old_target ? (pb_lo + p->old_target) : 0UL;
}

static int pb_ptr_state(const struct pb_ptr *p) {
    u64 v = 0;
    puts_("  ptr "); pb_x(p->va); puts_(" ");
    if (!pb_mapped(p->va, 8, p->foff)) { puts_("!! not in a readable mapping of " PB_LIB " at its file offset\n"); return PB_UNREAD; }
    if (!pb_rd(pb_lo + p->va, &v, 8)) { puts_("!! not readable\n"); return PB_UNREAD; }
    pb_x(v);
    if (v == ptr_stock_val(p)) { puts_(" STOCK\n"); return PB_STOCK; }
    if (v >= p->new_off) {
        u64 b = v - p->new_off;
        if (pb_block_at ? b == pb_block_at : pb_block_ok(b)) { pb_block_at = b; puts_(" TARGET (the block)\n"); return PB_TARGET; }
    }
    puts_(" OTHER\n");
    return PB_OTHER;
}

static int pb_tree(u64 i) {
    const volatile struct pb_treev *t = &pb_trees[i];
    u64 n = 0; int k = 0, v = 0;
    puts_("  tree "); pb_x(t->va); puts_(" key "); putnum(t->key);
    if (!pb_rd(pb_lo + t->va + 0x10, &n, 8)) { puts_(" !! the container is not readable\n"); return PB_UNREAD; }
    for (u32 steps = 0; n && steps < 64; steps++) {
        if (!pb_rd(n + 0x20, &k, 4)) { puts_(" !! a node is not readable\n"); return PB_UNREAD; }
        if (k == t->key) {
            if (!pb_rd(n + 0x24, &v, 4)) { puts_(" !! the node is not readable\n"); return PB_UNREAD; }
            pb_node[i] = n;
            puts_(" node "); pb_x(n); puts_(" value "); putnum(v);
            int st = v == t->old ? PB_STOCK : v == t->new ? PB_TARGET : PB_OTHER;
            puts_(st == PB_STOCK ? " STOCK\n" : st == PB_TARGET ? " TARGET\n" : " OTHER\n");
            return st;
        }
        if (!pb_rd(n + (t->key < k ? 0x10 : 0x18), &n, 8)) { puts_(" !! a node is not readable\n"); return PB_UNREAD; }
    }
    puts_(" !! not found\n");
    return PB_UNREAD;
}

#if LEVEL != 36
__attribute__((noinline)) static int pb_put(const char *what, u64 shown, u64 at, const void *bytes, u64 n, int undo) {
    static u8 back[16];
    int ok = n <= sizeof back && ((undo && pb_rd(at, back, n) && pb_eq(back, (const u8 *)bytes, n))
                                  || (pb_wr(at, bytes, n) && pb_rd(at, back, n) && pb_eq(back, (const u8 *)bytes, n)));
    if (!ok) puts_("!! ");
    if (undo) puts_("undo ");
    puts_(what); pb_x(shown);
    puts_(ok ? (undo ? ": put back\n" : ": written and read back\n") : (undo ? ": NOT put back\n" : ": the write through /proc/self/mem did not hold\n"));
    return ok;
}
#endif

#if LEVEL == 37
static int pb_make_block(void) {
    u64 len = (PB_BLOCK_BYTES + 0xfffUL) & ~0xfffUL, words[2];
    i64 code = sc(NR_mmap, 0, (i64)len, 5 /* PROT_READ|PROT_EXEC */, 0x22, -1, 0);
    i64 data = sc(NR_mmap, 0, 0x1000, 3 /* PROT_READ|PROT_WRITE */, 0x22, -1, 0);
    int code_ok = (u64)code < 0xfffffffffffff000UL, data_ok = (u64)data < 0xfffffffffffff000UL;
    if (code_ok && data_ok) {
        words[0] = pb_lo; words[1] = (u64)data;
        if (pb_wr((u64)code, pb_block, PB_BLOCK_BYTES) && pb_wr((u64)code + 8, words, 16) && pb_block_ok((u64)code)) {
            for (u64 a = (u64)code; a < (u64)code + len; a += 64UL) {
                __asm__ volatile("dc cvau, %0" :: "r"(a) : "memory");
            }
            __asm__ volatile("dsb ish" ::: "memory");
            for (u64 a = (u64)code; a < (u64)code + len; a += 64UL) {
                __asm__ volatile("ic ivau, %0" :: "r"(a) : "memory");
            }
            __asm__ volatile("dsb ish; isb" ::: "memory");
            pb_block_at = (u64)code;
            puts_("block made at "); pb_x((u64)code); puts_(" (code, read+execute, "); putnum((i64)len); puts_(" bytes), data page ");
            pb_x((u64)data); puts_(" (read+write); written and read back\n");
            return 1;
        }
    }
    if (code_ok) sys_munmap((void *)code, len);
    if (data_ok) sys_munmap((void *)data, 0x1000);
    puts_("!! the block could not be made\n");
    return 0;
}
#endif

static void pb_run(void) {
    static u8 st_s0[PB_MAX], st_ds[PB_MAX], st_p[PB_MAX], st_t[PB_MAX];
    u64 n_s0 = PB_N_S0, n_ds = PB_N_DS, n_p = PB_N_PTR, n_t = PB_N_TREE;
    int bad = 0, n_stock = 0, n_target = 0, n_runtime = 0, n_file = 0;

    for (u64 i = 0; i < n_s0; i++) {
        const struct pb_site *e = &pb_s0[i];
        st_s0[i] = (u8)pb_site_chk("seg0", e, e->off < pb_hi - pb_lo && e->len <= pb_hi - pb_lo - e->off, pb_got_s0[i]);
    }
    for (u64 i = 0; i < n_ds; i++) {
        st_ds[i] = (u8)pb_site_chk("data", &pb_ds[i], pb_mapped(pb_ds[i].off, pb_ds[i].len, pb_ds_foff[i]), pb_got_ds[i]);
    }
    for (u64 i = 0; i < n_p; i++) st_p[i] = (u8)pb_ptr_state(&pb_ptr[i]);
    for (u64 i = 0; i < n_t; i++) st_t[i] = (u8)pb_tree(i);

    for (u64 i = 0; i < n_s0; i++) {
        if (st_s0[i] >= PB_OTHER) bad = 1;
        else if (pb_s0[i].kind == 2) { if (st_s0[i]) n_runtime++; else n_file++; }
        else if (pb_s0[i].kind == 1) { if (st_s0[i]) n_target++; else n_stock++; }
    }
    for (u64 i = 0; i < n_ds; i++) {
        if (st_ds[i] >= PB_OTHER) bad = 1;
        else if (pb_ds[i].kind == 2) { if (st_ds[i]) n_runtime++; else n_file++; }
        else if (pb_ds[i].kind == 1) { if (st_ds[i]) n_target++; else n_stock++; }
    }
    int p_stock = 0;
    for (u64 i = 0; i < n_p; i++) {
        if (st_p[i] >= PB_OTHER) bad = 1;
        else if (st_p[i]) n_target++;
        else { n_stock++; p_stock++; }
    }
    (void)p_stock;
    for (u64 i = 0; i < n_t; i++) {
        if (st_t[i] >= PB_OTHER) bad = 1;
        else if (st_t[i]) n_target++;
        else n_stock++;
    }

    if (n_p) {
        if (pb_block_at) {
            u64 dp = 0; u32 dw[6] = { 0, 0, 0, 0, 0, 0 };
            puts_("block in place at "); pb_x(pb_block_at);
            if (pb_rd(pb_block_at + 16, &dp, 8) && pb_rd(dp, dw, 24)) {
                puts_(", data "); pb_x(dp); puts_(": staged "); putnum(dw[0]); puts_(" gets "); putnum(dw[1]);
                puts_(" commits "); putnum(dw[2]); puts_(" last "); putnum(dw[3]); puts_(" label "); putnum(dw[4]); puts_(" id "); pb_x(dw[5]);
#ifdef PB_DATA_WORDS
                {
                    u32 dwx[PB_DATA_WORDS];
                    if (pb_rd(dp, dwx, sizeof dwx)) {
                        puts_("\ndata words:");
                        for (u64 i = 0; i < PB_DATA_WORDS; i++) { puts_(" "); pb_x(dwx[i]); }
                    }
                }
#endif
            }
            puts_("\n");
        } else puts_("no block in place\n");
    }

    puts_("sites: "); putnum(n_stock); puts_(" stock, "); putnum(n_target); puts_(" target");
    if (n_runtime + n_file) { puts_("; label slots: "); putnum(n_runtime); puts_(" runtime text, "); putnum(n_file); puts_(" the file's"); }
    puts_(bad ? "; something is neither (see the lines above)\n" : "\n");

#if LEVEL == 36
    if (bad) puts_("== level 36 verdict: NOT READY: see the lines above\n");
    else if (!n_target && !n_runtime) puts_("== level 36 verdict: READY: every guard is as in the file and every site holds the stock bytes\n");
    else if (!n_stock) puts_("== level 36 verdict: APPLIED: every site holds the design's bytes\n");
    else puts_("== level 36 verdict: PARTLY APPLIED: some sites hold the stock bytes, some the design's\n");
#else
    if (bad) { puts_("!! refused: a guard or a site is not as it must be; nothing is written\n"); return; }
#if LEVEL == 37
    if (!n_stock) { puts_("NOTHING TO DO: every site already holds the target bytes (apply)\n"); return; }
#else
    if (!n_target && !n_runtime) { puts_("NOTHING TO DO: every site already holds the target bytes (put back)\n"); return; }
#endif
    puts_("checks passed: every guard is as in the file, every site holds one of the two sets of bytes\n");
    static u8 done_s0[PB_MAX], done_ds[PB_MAX], done_p[PB_MAX], done_t[PB_MAX];
    int failed = 0, tv;
#if LEVEL == 37
    for (u64 i = 0; i < n_s0 && !failed; i++)
        if (pb_s0[i].kind == 1 && st_s0[i] == PB_STOCK) { done_s0[i] = 1; failed = !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].changed, pb_s0[i].len, 0); }
    for (u64 i = 0; i < n_t && !failed; i++)
        if (st_t[i] == PB_STOCK) { tv = pb_trees[i].new; done_t[i] = 1; failed = !pb_put("tree node ", pb_node[i], pb_node[i] + 0x24, &tv, 4, 0); }
    if (!failed && p_stock && !pb_block_at) failed = !pb_make_block();
    for (u64 i = 0; i < n_p && !failed; i++)
        if (st_p[i] == PB_STOCK) { u64 v = pb_block_at + pb_ptr[i].new_off; done_p[i] = 1; failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8, 0); }
    for (u64 i = 0; i < n_ds && !failed; i++)
        if (pb_ds[i].kind == 1 && st_ds[i] == PB_STOCK) { done_ds[i] = 1; failed = !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].changed, pb_ds[i].len, 0); }
    if (!failed) { puts_("DONE: every site holds the target bytes (apply)\n"); return; }
#else
    /* Clean Level 38 Put-Back hook at hdr.e_putback (+0x34): drains worker, unmaps scratch (mmap_live==0),
     * and clears NATV corner pill BEFORE reversing appFw.so sites, pointers & RB-tree nodes! */
    if (pb_block_at) {
        u32 e_pb = 0;
        if (pb_rd(pb_block_at + 0x34UL, &e_pb, 4) && e_pb >= 0x40u && (u64)e_pb < PB_BLOCK_BYTES && (e_pb & 3u) == 0u) {
            typedef u32 (*putback_fn_t)(void);
            (void)((putback_fn_t)(pb_block_at + (u64)e_pb))();
            puts_("cache_rec_putback cleanup hook invoked at +"); pb_x((u64)e_pb); puts_("\n");
        }
    }
    for (u64 k = 0; k < n_ds && !failed; k++) {
        u64 i = n_ds - 1 - k;
        if (pb_ds[i].kind && st_ds[i] == PB_TARGET) {
            done_ds[i] = 1;
            failed = !pb_put(pb_ds[i].kind == 2 ? "data label " : "data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 0);
        }
    }
    for (u64 k = 0; k < n_p && !failed; k++) {
        u64 i = n_p - 1 - k, v = ptr_stock_val(&pb_ptr[i]);
        if (st_p[i] == PB_TARGET) { done_p[i] = 1; failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8, 0); }
    }
    for (u64 k = 0; k < n_t && !failed; k++) {
        u64 i = n_t - 1 - k;
        if (st_t[i] == PB_TARGET) { tv = pb_trees[i].old; done_t[i] = 1; failed = !pb_put("tree node ", pb_node[i], pb_node[i] + 0x24, &tv, 4, 0); }
    }
    for (u64 k = 0; k < n_s0 && !failed; k++) {
        u64 i = n_s0 - 1 - k;
        if (pb_s0[i].kind && st_s0[i] == PB_TARGET) {
            done_s0[i] = 1;
            failed = !pb_put(pb_s0[i].kind == 2 ? "seg0 label " : "seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].stock, pb_s0[i].len, 0);
        }
    }
    if (!failed) { puts_("DONE: every site holds the target bytes (put back)\n"); return; }
#endif
    int undo_bad = 0;
#if LEVEL == 37
    for (u64 k = 0; k < n_ds; k++) {
        u64 i = n_ds - 1 - k;
        if (done_ds[i]) undo_bad |= !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 1);
    }
    for (u64 k = 0; k < n_p; k++) {
        u64 i = n_p - 1 - k, v = ptr_stock_val(&pb_ptr[i]);
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8, 1);
    }
    for (u64 k = 0; k < n_t; k++) {
        u64 i = n_t - 1 - k;
        if (done_t[i]) { tv = pb_trees[i].old; undo_bad |= !pb_put("tree node ", pb_node[i], pb_node[i] + 0x24, &tv, 4, 1); }
    }
    for (u64 k = 0; k < n_s0; k++) {
        u64 i = n_s0 - 1 - k;
        if (done_s0[i]) undo_bad |= !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].stock, pb_s0[i].len, 1);
    }
#else
    for (u64 i = 0; i < n_s0; i++)
        if (done_s0[i]) undo_bad |= !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].kind == 2 ? pb_got_s0[i] : pb_s0[i].changed, pb_s0[i].len, 1);
    for (u64 i = 0; i < n_t; i++)
        if (done_t[i]) { tv = pb_trees[i].new; undo_bad |= !pb_put("tree node ", pb_node[i], pb_node[i] + 0x24, &tv, 4, 1); }
    for (u64 i = 0; i < n_p; i++) {
        u64 v = pb_block_at + pb_ptr[i].new_off;
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8, 1);
    }
    for (u64 i = 0; i < n_ds; i++)
        if (done_ds[i]) undo_bad |= !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].kind == 2 ? pb_got_ds[i] : pb_ds[i].changed, pb_ds[i].len, 1);
#endif
    puts_(undo_bad ? "UNDO INCOMPLETE: cold boot the camera\n" : "NOT DONE: a step failed; every site this run touched was put back\n");
#endif
}

static void run(void) {
    i64 fd = sys_open(RESULT_PATH, F_NEW, 0600);
    if (fd < 0) return;
    out_fd = (int)fd;
    puts_("readcheck 1 level "); putnum(LEVEL); puts_("\neuid "); putnum(sys_geteuid()); puts_("\n");
    u64 f; char perms[8];
    puts_("== level " RC_STR(LEVEL) ": " PB_VERB " the sites of " PB_DESIGN " in " PB_LIB "\n");
    if (!pb_maps(1, 0, 0, &pb_lo, &pb_hi, &f, perms)) {
        puts_("!! " PB_LIB " is not in /proc/self/maps\n");
    } else {
        puts_(PB_LIB " "); pb_x(pb_lo); puts_(".."); pb_x(pb_hi); puts_(" "); puts_(perms); puts_("\n");
        pb_pm = sys_open(TEST_ROOT "/proc/self/mem", LEVEL == 36 ? F_RDONLY : 2L, 0);
        if (pb_pm < 0) puts_("!! /proc/self/mem open failed\n");
        else { pb_run(); sys_close((int)pb_pm); pb_pm = -1; }
    }
    puts_("== done, bytes written before this line: "); putnum((i64)out_total); puts_("\n");
    if (out_fd >= 0) sys_close(out_fd);
    out_fd = -1;
}

__attribute__((constructor, used)) static void on_load(void) { run(); }
