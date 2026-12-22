/*
 * frame_guides_loader.c — Standalone Freestanding Level 36/37/38 Loader for frame_guides_c2_v1
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 im.elf (euid 0)
 *
 * Implements the exact CT6 readcheck.c Level 36/37/38 output contract with:
 *   - PB_MAX = 256 (supports triple-leaf 150-site table with huge headroom & zero truncation)
 *   - Correct pb_ds kind==2 (runtime 0x01xxxxxx label slot) accounting so Level 36 reports APPLIED
 *     both before and after label_make(), Level 37 skips kind==2, and Level 38 restores kind==2!
 *   - Strict compile-time read-only guarantee on Level 36 (ZERO pwrite64 syscalls when LEVEL == 36!)
 *   - 4 KB anonymous RW data page + anonymous RX code block; leaves mapped on Level 38 put-back.
 *   - Disarms both guide_mode (d->last) and grid_mode (d->grid_mode) on Level 38 put-back.
 *   - Atomic reverse-order rollback on any write failure.
 */

#ifndef LEVEL
#error "LEVEL must be 36 (check), 37 (apply), or 38 (put back)"
#endif
#if LEVEL < 36 || LEVEL > 38
#error "LEVEL must be 36, 37, or 38"
#endif
#ifndef PB_H
#error "define -DPB_H pointing to expected_pb_frame_guides_c2_v1.h"
#endif

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

struct pb_site  { u32 off; u8 len, kind; u8 stock[16], changed[16]; };
struct pb_ptr   { u32 va, foff, old_target, new_off; };
struct pb_treev { u32 va; int key, old, new; };

#include PB_H

#ifndef PB_MAX
#define PB_MAX 320
#endif
_Static_assert(PB_N_S0 >= 1 && PB_N_S0 <= PB_MAX && PB_N_DS <= PB_MAX && PB_N_PTR <= PB_MAX && PB_N_TREE <= PB_MAX, "pb table sizes");
_Static_assert(PB_BLOCK_BYTES >= 64, "fg_hdr is 64 bytes");

#define RESULT_PATH      "/tmp_wbshd/readcheck_result.txt"
#define DATA_MEM_BYTES   4096ULL

#define AT_FDCWD_    (-100)
#define F_RDONLY     0
#define F_RDWR       2
#define F_NEW        (1 | 0x40 | 0x80) /* O_WRONLY | O_CREAT | O_EXCL */

#define NR_openat    56
#define NR_close     57
#define NR_read      63
#define NR_write     64
#define NR_pread64   67
#define NR_pwrite64  68
#define NR_geteuid   175
#define NR_munmap    215
#define NR_mmap      222

#if LEVEL == 36
#define PB_VERB "check (read-only)"
#define LEVEL_STR "36"
#elif LEVEL == 37
#define PB_VERB "apply"
#define LEVEL_STR "37"
#else
#define PB_VERB "put back"
#define LEVEL_STR "38"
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
                     : "memory");
    return x0;
}

static i64 sys_open(const char *p, int fl, int m) { return sc(NR_openat, AT_FDCWD_, (i64)p, fl, m, 0, 0); }
static i64 sys_close(int fd) { return sc(NR_close, fd, 0, 0, 0, 0, 0); }
static i64 sys_read(int fd, void *b, u64 n) { return sc(NR_read, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_write(int fd, const void *b, u64 n) { return sc(NR_write, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_geteuid(void) { return sc(NR_geteuid, 0, 0, 0, 0, 0, 0); }
#if LEVEL == 37
static i64 sys_munmap(void *p, u64 n) { return sc(NR_munmap, (i64)p, (i64)n, 0, 0, 0, 0); }
#endif

static int out_fd = -1;
static u64 out_total = 0;
#define OUT_CAP (256ULL * 1024ULL)

static void out_raw(const void *b, u64 n) {
    if (out_fd < 0 || !n || out_total + n > OUT_CAP) return;
    i64 r = sys_write(out_fd, b, n);
    if (r > 0) out_total += (u64)r;
}

static void puts_(const char *s) {
    u64 n = 0;
    while (s[n]) n++;
    out_raw(s, n);
}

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
        else break;
        v = (v << 4) | d;
    }
    *pp = p;
    *out = v;
    return n;
}

static i64 pb_pm = -1;
static u64 pb_lo = 0, pb_hi = 0;
static u64 pb_block_at = 0;
static u64 pb_node[PB_MAX];

__attribute__((noinline)) static int pb_rd(u64 at, void *out, u64 n) {
    if (at < 0x10000ULL) return 0;
    return sc(NR_pread64, pb_pm, (i64)out, (i64)n, (i64)at, 0, 0) == (i64)n;
}

#if LEVEL != 36
__attribute__((noinline)) static int pb_wr(u64 at, const void *in, u64 n) {
    if (at < 0x10000ULL) return 0;
    return sc(NR_pwrite64, pb_pm, (i64)in, (i64)n, (i64)at, 0, 0) == (i64)n;
}
#endif

static int ends_with(const char *s, u64 n, const char *suf) {
    u64 w = 0;
    while (suf[w]) w++;
    if (n < w) return 0;
    for (u64 k = 0; k < w; k++) if (s[n - w + k] != suf[k]) return 0;
    return 1;
}

static int pb_line(
    const char *s, u64 n, const char *lib_suf, int want_base,
    u64 at, u64 len, u64 *lo, u64 *hi, u64 *foff, char *perms)
{
    u64 a, b, off;
    const char *p = s;
    if (!ends_with(s, n, lib_suf)) return 0;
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

__attribute__((noinline)) static int pb_maps_lib(
    const char *lib_suf, int want_base, u64 at, u64 len,
    u64 *lo, u64 *hi, u64 *foff, char *perms)
{
    static u8 buf[2048];
    static char line[512];
    u64 n = 0;
    int found = 0, over = 0;
    i64 fd = sys_open("/proc/self/maps", F_RDONLY, 0);
    if (fd < 0) return 0;
    for (;;) {
        i64 r = sys_read((int)fd, buf, sizeof buf);
        if (r <= 0) break;
        for (i64 i = 0; i < r; i++) {
            char c = (char)buf[i];
            if (c != '\n') {
                if (n + 1 < sizeof line) line[n++] = c;
                else over = 1;
                continue;
            }
            line[n] = 0;
            if (!over && !found && pb_line(line, n, lib_suf, want_base, at, len, lo, hi, foff, perms)) {
                found = 1;
            }
            n = 0; over = 0;
        }
    }
    sys_close((int)fd);
    return found;
}

static int pb_mapped(u64 va, u64 len, u64 foff_want) {
    u64 lo, hi, foff = 0;
    char perms[8];
    return pb_maps_lib("/" PB_LIB, 0, pb_lo + va, len, &lo, &hi, &foff, perms) &&
           perms[0] == 'r' && foff == foff_want;
}

static int pb_site_chk(const char *tag, const struct pb_site *e, int mapped, u8 *got) {
    puts_("  "); puts_(tag); puts_(e->kind == 2 ? " label " : e->kind ? " site " : " guard ");
    pb_x(e->off); puts_(" "); putnum(e->len);
    if (!mapped) { puts_(" !! not in a readable mapping of " PB_LIB " at its file offset\n"); return PB_UNREAD; }
    if (e->len > 16 || !pb_rd(pb_lo + e->off, got, e->len)) { puts_(" !! not readable\n"); return PB_UNREAD; }
    int st;
    if (e->kind == 2) {
        st = pb_eq(got, e->stock, e->len) ? PB_STOCK : (e->len == 4 && got[3] == 1) ? PB_TARGET : PB_OTHER;
    } else {
        st = pb_eq(got, e->stock, e->len) ? PB_STOCK : (e->kind && pb_eq(got, e->changed, e->len)) ? PB_TARGET : PB_OTHER;
    }
    puts_(st == PB_STOCK ? (e->kind == 2 ? " FILE " : e->kind ? " STOCK " : " SAME ") :
          st == PB_TARGET ? (e->kind == 2 ? " RUNTIME " : " TARGET ") :
          e->kind ? " OTHER " : " DIFFERS ");
    puthex(got, e->len); puts_("\n");
    return st;
}

/* Block at b is ours iff every byte except [8..24) (base, data) matches pb_block,
   and [8..24) holds (appfw_lo, readable page-aligned 4KB data page). */
__attribute__((noinline)) static int pb_block_ok(u64 b) {
    static u8 got[256];
    u64 words[2] = { 0, 0 };
    u64 nb = PB_BLOCK_BYTES;
    u32 w = 0;
    if (!b || (b & 0xfffULL) || nb < 64u) return 0;
    for (u64 o = 0; o < nb; o += sizeof got) {
        u64 n = (nb - o < sizeof got) ? (nb - o) : sizeof got;
        if (!pb_rd(b + o, got, n)) return 0;
        for (u64 i = 0; i < n; i++) {
            u64 idx = o + i;
            if ((idx < 8u || idx >= 24u) && got[i] != pb_block[idx]) return 0;
        }
    }
    if (!pb_rd(b + 8u, words, 16u)) return 0;
    if (words[0] != pb_lo || (words[1] & 0xfffULL) != 0ULL) return 0;
    if (!pb_rd(words[1], &w, 4u)) return 0;
    return 1;
}

static int pb_ptr_state(const struct pb_ptr *p) {
    u64 v = 0;
    puts_("  ptr "); pb_x(p->va); puts_(" ");
    if (!pb_mapped(p->va, 8u, p->foff)) {
        puts_("!! not in a readable mapping of " PB_LIB " at its file offset\n");
        return PB_UNREAD;
    }
    if (!pb_rd(pb_lo + p->va, &v, 8u)) { puts_("!! not readable\n"); return PB_UNREAD; }
    pb_x(v);
    u64 stock_v = p->old_target ? (pb_lo + p->old_target) : 0ULL;
    if (v == stock_v) { puts_(" STOCK\n"); return PB_STOCK; }
    u64 b = v - p->new_off;
    if (pb_block_at ? (b == pb_block_at) : pb_block_ok(b)) {
        pb_block_at = b;
        puts_(" TARGET (the block)\n");
        return PB_TARGET;
    }
    puts_(" OTHER\n");
    return PB_OTHER;
}

static int pb_tree(u64 i) {
    const volatile struct pb_treev *t = &pb_trees[i];
    u64 n = 0;
    int k = 0, v = 0;
    puts_("  tree "); pb_x(t->va); puts_(" key "); putnum(t->key);
    if (!pb_rd(pb_lo + t->va + 0x10u, &n, 8u)) { puts_(" !! the container is not readable\n"); return PB_UNREAD; }
    for (u32 steps = 0; n && steps < 64u; steps++) {
        if (!pb_rd(n + 0x20u, &k, 4u)) { puts_(" !! a node is not readable\n"); return PB_UNREAD; }
        if (k == t->key) {
            if (!pb_rd(n + 0x24u, &v, 4u)) { puts_(" !! the node is not readable\n"); return PB_UNREAD; }
            pb_node[i] = n;
            puts_(" node "); pb_x(n); puts_(" value "); putnum(v);
            int st = (v == t->old) ? PB_STOCK : (v == t->new) ? PB_TARGET : PB_OTHER;
            puts_(st == PB_STOCK ? " STOCK\n" : st == PB_TARGET ? " TARGET\n" : " OTHER\n");
            return st;
        }
        if (!pb_rd(n + ((t->key < k) ? 0x10u : 0x18u), &n, 8u)) { puts_(" !! a node is not readable\n"); return PB_UNREAD; }
    }
    puts_(" !! not found\n");
    return PB_UNREAD;
}

#if LEVEL != 36
__attribute__((noinline)) static int pb_put(const char *what, u64 shown, u64 at, const void *bytes, u64 n, int undo) {
    static u8 back[16];
    int ok = n <= sizeof back &&
             ((undo && pb_rd(at, back, n) && pb_eq(back, (const u8 *)bytes, n)) ||
              (pb_wr(at, bytes, n) && pb_rd(at, back, n) && pb_eq(back, (const u8 *)bytes, n)));
    if (!ok) puts_("!! ");
    if (undo) puts_("undo ");
    puts_(what); pb_x(shown);
    puts_(ok ? (undo ? ": put back\n" : ": written and read back\n") :
               (undo ? ": NOT put back\n" : ": the write through /proc/self/mem did not hold\n"));
    return ok;
}
#endif

#if LEVEL == 37
static int pb_make_block(void) {
    u64 len = (PB_BLOCK_BYTES + 0xfffULL) & ~0xfffULL;
    u64 words[2];
    i64 code = sc(NR_mmap, 0, (i64)len, 5 /* R|X */, 0x22 /* PRIV|ANON */, -1, 0);
    i64 data = sc(NR_mmap, 0, (i64)DATA_MEM_BYTES, 3 /* R|W */, 0x22, -1, 0);
    int code_ok = (u64)code < 0xfffffffffffff000ULL;
    int data_ok = (u64)data < 0xfffffffffffff000ULL;
    if (code_ok && data_ok) {
        words[0] = pb_lo;
        words[1] = (u64)data;
        if (pb_wr((u64)code, pb_block, PB_BLOCK_BYTES) &&
            pb_wr((u64)code + 8u, words, 16u) &&
            pb_block_ok((u64)code)) {
            pb_block_at = (u64)code;
            puts_("block made at "); pb_x((u64)code);
            puts_(" (code, read+execute, "); putnum((i64)len);
            puts_(" bytes), data "); pb_x((u64)data);
            puts_(" (4096 bytes read+write); written and read back\n");
            return 1;
        }
    }
    if (code_ok) sys_munmap((void *)code, len);
    if (data_ok) sys_munmap((void *)data, DATA_MEM_BYTES);
    puts_("!! the block could not be made\n");
    return 0;
}
#endif

static void pb_run(void) {
    static u8 st_s0[PB_MAX], st_ds[PB_MAX], st_p[PB_MAX], st_t[PB_MAX], tmp[16];
    static u8 pb_got_ds[PB_MAX][16];
    u64 n_s0 = PB_N_S0, n_ds = PB_N_DS, n_p = PB_N_PTR, n_t = PB_N_TREE;
    int bad = 0, n_stock = 0, n_target = 0, n_runtime = 0, n_file = 0;

    for (u64 i = 0; i < n_s0; i++) {
        const struct pb_site *e = &pb_s0[i];
        st_s0[i] = (u8)pb_site_chk("seg0", e, e->off < pb_hi - pb_lo && e->len <= pb_hi - pb_lo - e->off, tmp);
    }
    for (u64 i = 0; i < n_ds; i++) {
        st_ds[i] = (u8)pb_site_chk("data", &pb_ds[i], pb_mapped(pb_ds[i].off, pb_ds[i].len, pb_ds_foff[i]), pb_got_ds[i]);
    }
    for (u64 i = 0; i < n_p; i++) {
        st_p[i] = (u8)pb_ptr_state(&pb_ptr[i]);
    }
    for (u64 i = 0; i < n_t; i++) {
        st_t[i] = (u8)pb_tree(i);
    }

    for (u64 i = 0; i < n_s0; i++) {
        if (st_s0[i] >= PB_OTHER) bad = 1;
        else if (pb_s0[i].kind == 2) { if (st_s0[i]) n_runtime++; else n_file++; }
        else if (pb_s0[i].kind) { if (st_s0[i]) n_target++; else n_stock++; }
    }
    for (u64 i = 0; i < n_ds; i++) {
        if (st_ds[i] >= PB_OTHER) bad = 1;
        else if (pb_ds[i].kind == 2) { if (st_ds[i]) n_runtime++; else n_file++; }
        else if (pb_ds[i].kind) { if (st_ds[i]) n_target++; else n_stock++; }
    }
    int p_stock = 0;
    for (u64 i = 0; i < n_p; i++) {
        if (st_p[i] >= PB_OTHER) bad = 1;
        else if (st_p[i]) n_target++;
        else { n_stock++; p_stock++; }
    }
    for (u64 i = 0; i < n_t; i++) {
        if (st_t[i] >= PB_OTHER) bad = 1;
        else if (st_t[i]) n_target++;
        else n_stock++;
    }
    (void)p_stock;

    if (pb_block_at) {
        u64 dp = 0;
        u32 dw[22];
        puts_("block in place at "); pb_x(pb_block_at);
        if (pb_rd(pb_block_at + 16u, &dp, 8u) && pb_rd(dp, dw, sizeof dw)) {
            puts_(", data "); pb_x(dp);
            puts_(": staged "); putnum(dw[0]); puts_(" gets "); putnum(dw[1]);
            puts_(" commits "); putnum(dw[2]); puts_(" last "); putnum(dw[3]);
            puts_(" label "); putnum(dw[4]); puts_(" id "); pb_x(dw[5]);
            puts_("\n  frame_guides: matte="); putnum(dw[16] ? dw[6] : 2u);
            puts_(" grid="); putnum(dw[18]);
            puts_(" g_commits="); putnum(dw[20]);
            puts_(" seq="); putnum(dw[7]);
            puts_(" kind="); putnum(dw[8]);
            puts_(" m_commits="); putnum(dw[10]);
            puts_(" renders="); putnum(dw[11]);
            puts_(" vp="); putnum(dw[12] >> 16); puts_(","); putnum(dw[12] & 0xffffu);
            puts_(" "); putnum(dw[13] >> 16); puts_("x"); putnum(dw[13] & 0xffffu);
            puts_(" pg="); putnum(dw[14] >> 16); puts_(","); putnum(dw[14] & 0xffffu);
            puts_(" "); putnum(dw[15] >> 16); puts_("x"); putnum(dw[15] & 0xffffu);
            puts_(" wake="); putnum(dw[17]);
#ifdef PB_DATA_WORDS
            {
                u32 dwx[PB_DATA_WORDS];
                if (pb_rd(dp, dwx, sizeof dwx)) {
                    puts_("\ndata words:");
                    for (u32 i = 0; i < PB_DATA_WORDS; i++) {
                        puts_(" "); pb_x(dwx[i]);
                    }
                }
            }
#endif
        }
        puts_("\n");
    } else {
        puts_("no block in place\n");
    }

    puts_("sites: "); putnum(n_stock); puts_(" stock, "); putnum(n_target); puts_(" target");
    if (n_runtime + n_file) {
        puts_("; label slots: "); putnum(n_runtime); puts_(" runtime text, "); putnum(n_file); puts_(" the file's");
    }
    puts_(bad ? "; something is neither (see the lines above)\n" : "\n");

#if LEVEL == 36
    if (bad) puts_("== level 36 verdict: NOT READY: see the lines above\n");
    else if (!n_target) puts_("== level 36 verdict: READY: every guard is as in the file and every site holds the stock bytes\n");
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
    for (u64 i = 0; i < n_s0 && !failed; i++) {
        if (pb_s0[i].kind == 1 && st_s0[i] == PB_STOCK) {
            done_s0[i] = 1;
            failed = !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].changed, pb_s0[i].len, 0);
        }
    }
    for (u64 i = 0; i < n_t && !failed; i++) {
        if (st_t[i] == PB_STOCK) {
            tv = pb_trees[i].new;
            done_t[i] = 1;
            failed = !pb_put("tree node ", pb_node[i], pb_node[i] + 0x24u, &tv, 4u, 0);
        }
    }
    if (!failed && p_stock && !pb_block_at) failed = !pb_make_block();
    for (u64 i = 0; i < n_p && !failed; i++) {
        if (st_p[i] == PB_STOCK) {
            u64 v = pb_block_at + pb_ptr[i].new_off;
            done_p[i] = 1;
            failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8u, 0);
        }
    }
    for (u64 i = 0; i < n_ds && !failed; i++) {
        if (pb_ds[i].kind == 1 && st_ds[i] == PB_STOCK) {
            done_ds[i] = 1;
            failed = !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].changed, pb_ds[i].len, 0);
        }
    }
    if (!failed) { puts_("DONE: every site holds the target bytes (apply)\n"); return; }
#else
    /* Level 38 Put-Back: disarm active guide & grid -> reverse data/labels -> pointers -> trees -> seg0 */
    if (pb_block_at) {
        u64 dp = 0;
        u32 zero = 0u;
        if (pb_rd(pb_block_at + 16u, &dp, 8u) && dp >= 0x10000ULL) {
            (void)pb_wr(dp + 0x0cu, &zero, 4u); /* d->last = FG_MODE_OFF */
            (void)pb_wr(dp + 0x48u, &zero, 4u); /* d->grid_mode = FG_GRID_OFF */
        }
    }
    for (u64 k = 0; k < n_ds && !failed; k++) {
        u64 i = n_ds - 1u - k;
        if (pb_ds[i].kind && st_ds[i] == PB_TARGET) {
            done_ds[i] = 1;
            failed = !pb_put(pb_ds[i].kind == 2 ? "data label " : "data site ",
                             pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 0);
        }
    }
    for (u64 k = 0; k < n_p && !failed; k++) {
        u64 i = n_p - 1u - k;
        u64 v = pb_ptr[i].old_target ? (pb_lo + pb_ptr[i].old_target) : 0ULL;
        if (st_p[i] == PB_TARGET) {
            done_p[i] = 1;
            failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8u, 0);
        }
    }
    for (u64 k = 0; k < n_t && !failed; k++) {
        u64 i = n_t - 1u - k;
        if (st_t[i] == PB_TARGET) {
            tv = pb_trees[i].old;
            done_t[i] = 1;
            failed = !pb_put("tree node ", pb_node[i], pb_node[i] + 0x24u, &tv, 4u, 0);
        }
    }
    for (u64 k = 0; k < n_s0 && !failed; k++) {
        u64 i = n_s0 - 1u - k;
        if (pb_s0[i].kind && st_s0[i] == PB_TARGET) {
            done_s0[i] = 1;
            failed = !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].stock, pb_s0[i].len, 0);
        }
    }
    if (!failed) { puts_("DONE: every site holds the target bytes (put back)\n"); return; }
#endif

    int undo_bad = 0;
#if LEVEL == 37
    for (u64 k = 0; k < n_ds; k++) {
        u64 i = n_ds - 1u - k;
        if (done_ds[i]) undo_bad |= !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 1);
    }
    for (u64 k = 0; k < n_p; k++) {
        u64 i = n_p - 1u - k;
        u64 v = pb_ptr[i].old_target ? (pb_lo + pb_ptr[i].old_target) : 0ULL;
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8u, 1);
    }
    for (u64 k = 0; k < n_t; k++) {
        u64 i = n_t - 1u - k;
        if (done_t[i]) { tv = pb_trees[i].old; undo_bad |= !pb_put("tree node ", pb_node[i], pb_node[i] + 0x24u, &tv, 4u, 1); }
    }
    for (u64 k = 0; k < n_s0; k++) {
        u64 i = n_s0 - 1u - k;
        if (done_s0[i]) undo_bad |= !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].stock, pb_s0[i].len, 1);
    }
#else
    for (u64 i = 0; i < n_s0; i++) {
        if (done_s0[i]) undo_bad |= !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].changed, pb_s0[i].len, 1);
    }
    for (u64 i = 0; i < n_t; i++) {
        if (done_t[i]) { tv = pb_trees[i].new; undo_bad |= !pb_put("tree node ", pb_node[i], pb_node[i] + 0x24u, &tv, 4u, 1); }
    }
    for (u64 i = 0; i < n_p; i++) {
        u64 v = pb_block_at + pb_ptr[i].new_off;
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8u, 1);
    }
    for (u64 i = 0; i < n_ds; i++) {
        if (done_ds[i]) {
            undo_bad |= !pb_put(pb_ds[i].kind == 2 ? "data label " : "data site ",
                                pb_ds[i].off, pb_lo + pb_ds[i].off,
                                pb_ds[i].kind == 2 ? pb_got_ds[i] : pb_ds[i].changed, pb_ds[i].len, 1);
        }
    }
#endif
    puts_(undo_bad ? "UNDO INCOMPLETE: main-processor memory may be partly changed; cold boot the camera (battery out) before anything else\n"
                   : "NOT DONE: a step failed; every site this run touched was put back\n");
#endif
}

static void pb_level(void) {
    u64 f = 0;
    char perms[8];
    puts_("== level " LEVEL_STR ": " PB_VERB " the sites of " PB_DESIGN " in " PB_LIB "\n");
    if (!pb_maps_lib("/" PB_LIB, 1, 0, 0, &pb_lo, &pb_hi, &f, perms)) {
        puts_("!! " PB_LIB " is not mapped; nothing is written\n");
        return;
    }
    puts_(PB_LIB " mapped at "); pb_x(pb_lo); puts_("-"); pb_x(pb_hi); puts_(" "); puts_(perms); puts_("\n");

    pb_pm = sys_open("/proc/self/mem", (LEVEL == 36) ? F_RDONLY : F_RDWR, 0);
    if (pb_pm < 0) {
        puts_("!! /proc/self/mem open failed "); putnum(pb_pm); puts_("; nothing is written\n");
        return;
    }
    pb_run();
    sys_close((int)pb_pm);
    pb_pm = -1;
}

__attribute__((constructor))
static void frame_guides_loader_ctor(void) {
    i64 fd = sys_open(RESULT_PATH, F_NEW, 0600);
    if (fd < 0) return;
    out_fd = (int)fd;
    out_total = 0;
    puts_("readcheck 1 level " LEVEL_STR "\neuid ");
    putnum(sys_geteuid());
    puts_("\n");
    pb_level();
    puts_("== done, bytes written before this line: ");
    putnum((i64)out_total);
    puts_("\n");
    sys_close(out_fd);
    out_fd = -1;
}
