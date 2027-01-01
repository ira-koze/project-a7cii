/*
 * xpan_stills_loader.c — Lean Freestanding Level 36/37/38 Loader for `xpan_stills_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01), AArch64 im.elf (euid 0)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Implements the exact CT6 readcheck.c Level 36/37/38 wire contract + full support for:
 *   - pb_s0    (seg0 RX/.rodata guards, 56B RX cave 0x1656060, drawFramebuffer callsite 0x1798fc8)
 *   - pb_ds    (PT_GNU_RELRO data guards, option rows, kind=2 runtime labels, Pano Crop & Cinema HUD leaves)
 *   - pb_ptr   (PT_GNU_RELRO R_AARCH64_RELATIVE pointers -> live PIC block)
 *   - pb_trees (std::map RB-tree option->grp 0x7602f70)
 *   - pb_block (anonymous RX code + 4 KB RW data page written via /proc/self/mem, icache-coherent)
 *
 * Wave 54 Packed L37 Site Tables:
 *   - Level 37 compiles with `-DPB_PK_H=...` (compact pb_s0_pk/pb_ds_pk/10B pb_ptr/12B pb_treev),
 *     keeping `pb_block` 100% uncompressed verbatim and reclaiming >7 KB headroom off the 65,520 B cap!
 *   - Levels 36 and 38 compile against standard `expected_pb_xpan_stills_c2_v1.h` (`-DPB_H=...`)
 *     using header-authenticated `pb_block_ok_hdr()` (`magic == 'XPAN'`, `version == 1`, `base == pb_lo`).
 *
 * Hard Invariants:
 *   - ZERO pwrite64 (0x44) syscalls compiled into Level 36 (strict read-only check!)
 *   - ZERO NVRAM writes, ZERO FP/SIMD regs, ZERO ARMv8.1 LSE, DT_SONAME=libJit.so, <= 65,520 B.
 *   - Exact CT6 wire header (`readcheck 1 level N\neuid 0\n`) and completion sentinel
 *     (`== done, bytes written before this line: <exact_offset>\n`).
 */

#ifndef LEVEL
#error "LEVEL must be 36 (check), 37 (apply), or 38 (put back)"
#endif
#if LEVEL < 36 || LEVEL > 38
#error "LEVEL must be 36, 37, or 38"
#endif
#ifndef PB_H
#error "define -DPB_H pointing to expected_pb_xpan_stills_c2_v1.h"
#endif

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

struct pb_site  { u32 off; u8 len, kind; u8 stock[16], changed[16]; };
#ifdef PB_PK_H
struct __attribute__((packed)) pb_ptr   { u32 va, old_target; u16 new_off; };
struct __attribute__((packed)) pb_treev { u32 va; int key; u16 old, new; };
#define PB_PTR_FOFF(p) ((u64)(p)->va - PB_RW_DELTA)
#else
struct pb_ptr   { u32 va, foff, old_target, new_off; };
struct pb_treev { u32 va; int key, old, new; };
#define PB_PTR_FOFF(p) ((u64)(p)->foff)
#endif

#ifdef PB_PK_H
#include PB_PK_H
#else
#include PB_H
#endif

#ifndef PB_MAX
#define PB_MAX 64
#endif
#ifndef PB_DATA_WORDS
#define PB_DATA_WORDS 18
#endif

_Static_assert(PB_N_S0 >= 1 && PB_N_S0 <= PB_MAX &&
               PB_N_DS <= PB_MAX && PB_N_PTR <= PB_MAX && PB_N_TREE <= PB_MAX,
               "pb table sizes");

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

enum { PB_STOCK = 0, PB_TARGET = 1, PB_OTHER = 2, PB_UNREAD = 3 };

__attribute__((noinline)) static i64 sc(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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
#if LEVEL == 37
static i64 sys_munmap(void *p, u64 n)             { return sc(NR_munmap, (i64)p, (i64)n, 0, 0, 0, 0); }
#endif

static int out_fd = -1;
static u64 out_total = 0;
#define OUT_CAP (256ULL * 1024ULL)

static i64 pb_pm = -1;
static u64 pb_lo = 0, pb_hi = 0, pb_block_at = 0;
static u64 pb_node[PB_MAX];
#if LEVEL == 38
static u8 pb_got_ds[PB_MAX][16];
#endif

static void out_raw(const void *b, u64 n) {
    if (out_fd < 0 || !n || out_total + n > OUT_CAP) return;
    i64 r = sys_write(out_fd, b, n);
    if (r > 0) out_total += (u64)r;
}

__attribute__((noinline)) static void puts_(const char *s) { u64 n = 0; while (s[n]) n++; out_raw(s, n); }

__attribute__((noinline)) static void putnum(i64 v) {
    char tmp[24], rev[24];
    u64 u;
    if (v < 0) { puts_("-"); u = (u64)(-v); } else { u = (u64)v; }
    if (u == 0) { puts_("0"); return; }
    u32 n = 0;
    while (u > 0 && n < 22u) { tmp[n++] = (char)('0' + (u % 10u)); u /= 10u; }
    for (u32 i = 0; i < n; i++) rev[i] = tmp[n - 1u - i];
    out_raw(rev, n);
}

__attribute__((noinline)) static void puthex(const u8 *b, u64 n) {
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

__attribute__((noinline)) static void pb_x(u64 v) {
    u8 be[8];
    int k = 0;
    for (int i = 0; i < 8; i++) be[i] = (u8)(v >> (8 * (7 - i)));
    while (k < 7 && !be[k]) k++;
    puts_("0x");
    puthex(be + k, (u64)(8 - k));
}

__attribute__((noinline)) static int pb_rd(u64 at, void *out, u64 n) {
    return sc(NR_pread64, pb_pm, (i64)out, (i64)n, (i64)at, 0, 0) == (i64)n;
}

#if LEVEL != 36
__attribute__((noinline)) static int pb_wr(u64 at, const void *in, u64 n) {
    return sc(NR_pwrite64, pb_pm, (i64)in, (i64)n, (i64)at, 0, 0) == (i64)n;
}

__attribute__((noinline)) static void pb_flush_icache(u64 addr, u64 len) {
    if (!addr || !len) return;
    u64 p = addr & ~63ULL;
    u64 e = addr + len;
    for (; p < e; p += 64ULL) __asm__ volatile("dc cvau, %0" :: "r"(p) : "memory");
    __asm__ volatile("dsb ish" ::: "memory");
    p = addr & ~63ULL;
    for (; p < e; p += 64ULL) __asm__ volatile("ic ivau, %0" :: "r"(p) : "memory");
    __asm__ volatile("dsb ish\n\tisb" ::: "memory");
}
#endif

__attribute__((noinline)) static int pb_eq(const u8 *a, const u8 *b, u64 n) {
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

static int pb_line(const char *s, u64 n, int want_base, u64 at, u64 len,
                   u64 *lo, u64 *hi, u64 *foff, char *perms) {
    static const volatile char want[] = "/" PB_LIB;
    u64 w = sizeof(want) - 1u, a = 0, b = 0, off = 0;
    const char *p = s;
    if (n < w) return 0;
    for (u64 k = 0; k < w; k++) if (s[n - w + k] != want[k]) return 0;
    if (!pb_hex(&p, &a) || *p++ != '-' || !pb_hex(&p, &b) || *p++ != ' ') return 0;
    for (int k = 0; k < 4; k++) { if (!*p) return 0; perms[k] = *p++; }
    perms[4] = 0;
    if (*p++ != ' ' || !pb_hex(&p, &off) || b <= a) return 0;
    if (want_base) {
        if (off != 0) return 0;
        *lo = a;
        *hi = b;
        return 1;
    }
    if (at < a || at >= b || len > b - at) return 0;
    *foff = off + (at - a);
    return 1;
}

__attribute__((noinline)) static int pb_maps(int want_base, u64 at, u64 len,
                                             u64 *lo, u64 *hi, u64 *foff, char *perms) {
    u8 buf[512];
    char line[256];
    u64 n = 0;
    int found = 0, over = 0;
    i64 fd = sys_open("/proc/self/maps", F_RDONLY, 0);
    if (fd < 0) return 0;
    for (;;) {
        i64 r = sys_read((int)fd, buf, sizeof(buf));
        if (r <= 0) break;
        for (i64 i = 0; i < r; i++) {
            char c = (char)buf[i];
            if (c != '\n') {
                if (n + 1u < sizeof(line)) line[n++] = c;
                else over = 1;
                continue;
            }
            line[n] = 0;
            if (!over && !found && pb_line(line, n, want_base, at, len, lo, hi, foff, perms)) found = 1;
            n = 0;
            over = 0;
        }
    }
    sys_close((int)fd);
    return found;
}

static int pb_mapped(u64 va, u64 len, u64 foff_want) {
    u64 lo = 0, hi = 0, foff = 0;
    char perms[8];
    return pb_maps(0, pb_lo + va, len, &lo, &hi, &foff, perms) && perms[0] == 'r' && foff == foff_want;
}

/* Lightweight header-authenticated live block check (lets L36/L38 drop the 50+ KB pb_block payload!) */
struct blk_hdr_min {
    u32 magic, version;
    u64 base, data;
    u32 e_avail, e_get, e_set, e_commit, rows, nrows, e_cond, e_hook;
    u32 uxmb_magic, uxmb_data_off;
};

static int pb_block_ok_hdr(u64 b) {
    if (!b || (b & 0xfffULL) != 0ULL) return 0;
    struct blk_hdr_min h;
    u32 dw0 = 0;
    if (!pb_rd(b, &h, sizeof(h))) return 0;
    u32 want_magic = 0x4E415058u; /* 'XPAN' */
    if (h.magic != want_magic || h.version != 1u || h.base != pb_lo) return 0;
    if (!h.data || (h.data & 0xfffULL) != 0ULL || !pb_rd(h.data, &dw0, 4u)) return 0;
    return 1;
}

#if LEVEL == 37
__attribute__((noinline)) static int pb_block_ok_full(u64 b) {
    u8 got[256];
    if (!pb_block_ok_hdr(b)) return 0;
    for (u64 o = 0; o < PB_BLOCK_BYTES; o += sizeof(got)) {
        u64 n = (PB_BLOCK_BYTES - o < sizeof(got)) ? (PB_BLOCK_BYTES - o) : sizeof(got);
        if (!pb_rd(b + o, got, n)) return 0;
        for (u64 i = 0; i < n; i++) {
            if ((o + i < 8u || o + i >= 24u) && got[i] != pb_block[o + i]) return 0;
        }
    }
    return 1;
}
#endif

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
static void l36_emit_tree(u32 va, int key, int st, u64 nd, int val) {
    puts_("  tree "); pb_x(va); puts_(" key "); putnum(key);
    if (st == PB_UNREAD) { puts_(" !! not found\n"); return; }
    puts_(" node "); pb_x(nd); puts_(" value "); putnum(val);
    puts_(st == PB_STOCK ? " STOCK\n" : st == PB_TARGET ? " TARGET\n" : " OTHER\n");
}

static int l36_check_site(const char *tag, const struct pb_site *e, int mapped) {
    u8 got[16];
    if (!mapped || e->len > 16u || !pb_rd(pb_lo + e->off, got, e->len)) {
        l36_emit_site(tag, e->off, e->len, e->kind, PB_UNREAD, 0);
        return PB_UNREAD;
    }
    int st;
    if (e->kind == 2u) {
        if (pb_eq(got, e->stock, e->len)) st = PB_STOCK;
        else st = (e->len == 4u && got[3] == 1u) ? PB_TARGET : PB_OTHER;
    } else if (pb_eq(got, e->stock, e->len)) {
        st = PB_STOCK;
    } else if (e->kind == 1u && pb_eq(got, e->changed, e->len)) {
        st = PB_TARGET;
    } else {
        st = PB_OTHER;
    }
    l36_emit_site(tag, e->off, e->len, e->kind, st, got);
    return st;
}

static int l36_check_ptr(const struct pb_ptr *p) {
    u64 v = 0;
    if (!pb_mapped(p->va, 8u, p->foff) || !pb_rd(pb_lo + p->va, &v, 8u)) {
        l36_emit_ptr(p->va, PB_UNREAD, 0ULL);
        return PB_UNREAD;
    }
    u64 want_old = p->old_target ? (pb_lo + (u64)p->old_target) : 0ULL;
    if (v == want_old) {
        l36_emit_ptr(p->va, PB_STOCK, v);
        return PB_STOCK;
    }
    u64 b = v - (u64)p->new_off;
    if (pb_block_at ? (b == pb_block_at) : pb_block_ok_hdr(b)) {
        pb_block_at = b;
        l36_emit_ptr(p->va, PB_TARGET, v);
        return PB_TARGET;
    }
    l36_emit_ptr(p->va, PB_OTHER, v);
    return PB_OTHER;
}

static int l36_check_tree(u64 i) {
    const volatile struct pb_treev *t = &pb_trees[i];
    u64 n = 0;
    int k = 0, v = 0;
    if (!pb_rd(pb_lo + (u64)t->va + 0x10u, &n, 8u)) {
        l36_emit_tree(t->va, t->key, PB_UNREAD, 0ULL, 0);
        return PB_UNREAD;
    }
    for (u32 steps = 0; n && steps < 64u; steps++) {
        if (!pb_rd(n + 0x20u, &k, 4u)) {
            l36_emit_tree(t->va, t->key, PB_UNREAD, 0ULL, 0);
            return PB_UNREAD;
        }
        if (k == t->key) {
            if (!pb_rd(n + 0x24u, &v, 4u)) {
                l36_emit_tree(t->va, t->key, PB_UNREAD, 0ULL, 0);
                return PB_UNREAD;
            }
            pb_node[i] = n;
            int st = (v == t->old) ? PB_STOCK : (v == t->new) ? PB_TARGET : PB_OTHER;
            l36_emit_tree(t->va, t->key, st, n, v);
            return st;
        }
        if (!pb_rd(n + (t->key < k ? 0x10u : 0x18u), &n, 8u)) {
            l36_emit_tree(t->va, t->key, PB_UNREAD, 0ULL, 0);
            return PB_UNREAD;
        }
    }
    l36_emit_tree(t->va, t->key, PB_UNREAD, 0ULL, 0);
    return PB_UNREAD;
}
#else
static int check_site(const struct pb_site *e, int mapped, u8 *save_got) {
    u8 got[16];
    if (!mapped || e->len > 16u || !pb_rd(pb_lo + e->off, got, e->len)) return PB_UNREAD;
    if (save_got) {
        for (u32 j = 0; j < e->len; j++) save_got[j] = got[j];
    }
    if (e->kind == 2u) {
        if (pb_eq(got, e->stock, e->len)) return PB_STOCK;
        return (e->len == 4u && got[3] == 1u) ? PB_TARGET : PB_OTHER;
    }
    if (pb_eq(got, e->stock, e->len)) return PB_STOCK;
    if (e->kind == 1u && pb_eq(got, e->changed, e->len)) return PB_TARGET;
    return PB_OTHER;
}

static int check_ptr(const struct pb_ptr *p) {
    u64 v = 0;
    if (!pb_mapped(p->va, 8u, PB_PTR_FOFF(p)) || !pb_rd(pb_lo + p->va, &v, 8u)) return PB_UNREAD;
    u64 want_old = p->old_target ? (pb_lo + (u64)p->old_target) : 0ULL;
    if (v == want_old) return PB_STOCK;
    u64 b = v - (u64)p->new_off;
    if (pb_block_at ? (b == pb_block_at) : pb_block_ok_hdr(b)) {
        pb_block_at = b;
        return PB_TARGET;
    }
    return PB_OTHER;
}

static int check_tree(u64 i) {
    const volatile struct pb_treev *t = &pb_trees[i];
    u64 n = 0;
    int k = 0, v = 0;
    if (!pb_rd(pb_lo + (u64)t->va + 0x10u, &n, 8u)) return PB_UNREAD;
    for (u32 steps = 0; n && steps < 64u; steps++) {
        if (!pb_rd(n + 0x20u, &k, 4u)) return PB_UNREAD;
        if (k == t->key) {
            if (!pb_rd(n + 0x24u, &v, 4u)) return PB_UNREAD;
            pb_node[i] = n;
            return (v == t->old) ? PB_STOCK : (v == t->new) ? PB_TARGET : PB_OTHER;
        }
        if (!pb_rd(n + (t->key < k ? 0x10u : 0x18u), &n, 8u)) return PB_UNREAD;
    }
    return PB_UNREAD;
}
#endif

#if LEVEL != 36
__attribute__((noinline)) static int pb_put(u64 at, const void *bytes, u64 n, int undo, int is_rx) {
    u8 back[16];
    if (n > sizeof(back)) return 0;
    if (undo && pb_rd(at, back, n) && pb_eq(back, (const u8 *)bytes, n)) return 1;
    if (!pb_wr(at, bytes, n) || !pb_rd(at, back, n) || !pb_eq(back, (const u8 *)bytes, n)) return 0;
    if (is_rx) pb_flush_icache(at, n);
    return 1;
}
#ifdef PB_PK_H
__attribute__((noinline)) static void pb_unpack_site(const u8 *pk, u16 pos, struct pb_site *out) {
    const u8 *p = pk + pos;
    out->off  = (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
    u32 ln = out->len = p[4], kd = out->kind = p[5];
    p += 6;
    for (u32 j = 0; j < ln; j++) {
        out->stock[j] = p[j];
        if (kd == 1u) out->changed[j] = p[ln + j];
    }
}
__attribute__((noinline)) static int pb_put_sites_pk(
    const u8 *pk, const u16 *offs, u64 n, const u8 *st, u8 *done, int rev_undo, int want_st, int is_rx)
{
    int failed = 0;
    struct pb_site s;
    for (u64 k = 0; k < n && (!failed || rev_undo); k++) {
        u64 i = rev_undo ? (n - 1u - k) : k;
        pb_unpack_site(pk, offs[i], &s);
        if (rev_undo) {
            if (done[i]) (void)pb_put(pb_lo + s.off, s.stock, s.len, 1, is_rx);
        } else if (s.kind == 1u && st[i] == (u8)want_st) {
            done[i] = 1;
            failed = !pb_put(pb_lo + s.off, s.changed, s.len, 0, is_rx);
        }
    }
    return failed;
}
#else
__attribute__((noinline)) static int pb_put_sites(
    const struct pb_site *arr, u64 n, const u8 *st, u8 *done, int rev_undo, int want_st, int is_rx)
{
    int failed = 0;
    for (u64 k = 0; k < n && (!failed || rev_undo == 2); k++) {
        u64 i = rev_undo ? (n - 1u - k) : k;
        if (rev_undo == 2) {
            if (done[i]) {
#if LEVEL == 38
                const u8 *rb = (arr[i].kind == 2u) ? pb_got_ds[i] : arr[i].changed;
                (void)pb_put(pb_lo + arr[i].off, rb, arr[i].len, 1, is_rx);
#else
                (void)pb_put(pb_lo + arr[i].off, arr[i].stock, arr[i].len, 1, is_rx);
#endif
            }
        } else if ((rev_undo ? (arr[i].kind != 0u) : (arr[i].kind == 1u)) && st[i] == (u8)want_st) {
            done[i] = 1;
            failed = !pb_put(pb_lo + arr[i].off, rev_undo ? arr[i].stock : arr[i].changed, arr[i].len, 0, is_rx);
        }
    }
    return failed;
}
#endif
#endif

#if LEVEL == 37
static int pb_make_block(void) {
    u64 len = (PB_BLOCK_BYTES + 0xfffULL) & ~0xfffULL;
    i64 code = sc(NR_mmap, 0, (i64)len, 5 /* RX */, 0x22 /* PRIV|ANON */, -1, 0);
    i64 data = sc(NR_mmap, 0, 0x1000,   3 /* RW */, 0x22 /* PRIV|ANON */, -1, 0);
    int c_ok = (u64)code < 0xfffffffffffff000ULL;
    int d_ok = (u64)data < 0xfffffffffffff000ULL;
    if (c_ok && d_ok) {
        u64 words[2] = { pb_lo, (u64)data };
        if (pb_wr((u64)code, pb_block, PB_BLOCK_BYTES) &&
            pb_wr((u64)code + 8u, words, 16u) &&
            pb_block_ok_full((u64)code)) {
            pb_flush_icache((u64)code, PB_BLOCK_BYTES);
            pb_block_at = (u64)code;
            return 1;
        }
    }
    if (c_ok) sys_munmap((void *)code, len);
    if (d_ok) sys_munmap((void *)data, 0x1000);
    return 0;
}
#endif

#if LEVEL == 36
static void dump_data_words(void) {
    if (!pb_block_at) return;
    u64 dp = 0;
    if (!pb_rd(pb_block_at + 16u, &dp, 8u) || !dp) return;
    u32 dw[PB_DATA_WORDS];
    if (pb_rd(dp, dw, sizeof(dw))) {
        puts_("block in place at "); pb_x(pb_block_at); puts_(", data "); pb_x(dp);
        puts_(": staged "); putnum((i64)dw[0]); puts_(" gets "); putnum((i64)dw[1]);
        puts_(" commits "); putnum((i64)dw[2]); puts_(" last "); putnum((i64)dw[3]);
        puts_(" label "); putnum((i64)dw[4]); puts_(" id "); pb_x(dw[5]);
        puts_("\ndata words:");
        for (u32 i = 0; i < PB_DATA_WORDS; i++) {
            puts_(" ");
            pb_x(dw[i]);
        }
        puts_("\n");
    }
}
#endif

static void pb_run(void) {
    u8 st_s0[PB_MAX], st_ds[PB_MAX], st_p[PB_MAX], st_t[PB_MAX];
    int bad = 0, n_stock = 0, n_target = 0, n_runtime = 0, p_stock = 0;
#ifdef PB_PK_H
    u16 off_s0[PB_MAX], off_ds[PB_MAX];
    u16 pk_pos = 0;
    for (u64 i = 0; i < PB_N_S0; i++) {
        struct pb_site es;
        off_s0[i] = pk_pos;
        pb_unpack_site(pb_s0_pk, pk_pos, &es);
        pk_pos = (u16)(pk_pos + 6u + (u32)es.len * (es.kind == 1u ? 2u : 1u));
        int mapped = (es.off < pb_hi - pb_lo) && (es.len <= pb_hi - pb_lo - es.off);
        st_s0[i] = (u8)check_site(&es, mapped, 0);
        if (st_s0[i] >= PB_OTHER) bad = 1;
        else if (es.kind == 1u) { if (st_s0[i]) n_target++; else n_stock++; }
    }
    pk_pos = 0;
    for (u64 i = 0; i < PB_N_DS; i++) {
        struct pb_site es;
        off_ds[i] = pk_pos;
        pb_unpack_site(pb_ds_pk, pk_pos, &es);
        pk_pos = (u16)(pk_pos + 6u + (u32)es.len * (es.kind == 1u ? 2u : 1u));
        st_ds[i] = (u8)check_site(&es, pb_mapped(es.off, es.len, (u64)es.off - PB_RW_DELTA), 0);
        if (st_ds[i] >= PB_OTHER) bad = 1;
        else if (es.kind == 2u) { if (st_ds[i]) n_runtime++; }
        else if (es.kind == 1u) { if (st_ds[i]) n_target++; else n_stock++; }
    }
#else
    for (u64 i = 0; i < PB_N_S0; i++) {
        const struct pb_site *e = &pb_s0[i];
        int mapped = (e->off < pb_hi - pb_lo) && (e->len <= pb_hi - pb_lo - e->off);
#if LEVEL == 36
        st_s0[i] = (u8)l36_check_site("seg0", e, mapped);
#else
        st_s0[i] = (u8)check_site(e, mapped, 0);
#endif
        if (st_s0[i] >= PB_OTHER) bad = 1;
        else if (e->kind == 1u) { if (st_s0[i]) n_target++; else n_stock++; }
    }
    for (u64 i = 0; i < PB_N_DS; i++) {
        const struct pb_site *e = &pb_ds[i];
#if LEVEL == 36
        st_ds[i] = (u8)l36_check_site("data", e, pb_mapped(e->off, e->len, pb_ds_foff[i]));
#elif LEVEL == 38
        st_ds[i] = (u8)check_site(e, pb_mapped(e->off, e->len, pb_ds_foff[i]), pb_got_ds[i]);
#else
        st_ds[i] = (u8)check_site(e, pb_mapped(e->off, e->len, pb_ds_foff[i]), 0);
#endif
        if (st_ds[i] >= PB_OTHER) bad = 1;
        else if (e->kind == 2u) { if (st_ds[i]) n_runtime++; }
        else if (e->kind == 1u) { if (st_ds[i]) n_target++; else n_stock++; }
    }
#endif
    for (u64 i = 0; i < PB_N_PTR; i++) {
#if LEVEL == 36
        st_p[i] = (u8)l36_check_ptr(&pb_ptr[i]);
#else
        st_p[i] = (u8)check_ptr(&pb_ptr[i]);
#endif
        if (st_p[i] >= PB_OTHER) bad = 1;
        else if (st_p[i]) n_target++;
        else { n_stock++; p_stock++; }
    }
    for (u64 i = 0; i < PB_N_TREE; i++) {
#if LEVEL == 36
        st_t[i] = (u8)l36_check_tree(i);
#else
        st_t[i] = (u8)check_tree(i);
#endif
        if (st_t[i] >= PB_OTHER) bad = 1;
        else if (st_t[i]) n_target++;
        else n_stock++;
    }
    (void)p_stock;

    puts_("sites stock="); putnum(n_stock);
    puts_(" target="); putnum(n_target);
    puts_(" runtime="); putnum(n_runtime);
    puts_(" bad="); putnum(bad);
    puts_("\n");
#if LEVEL == 36
    dump_data_words();
#endif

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
    u8 done_s0[PB_MAX], done_ds[PB_MAX], done_p[PB_MAX], done_t[PB_MAX];
    for (u32 i = 0; i < PB_MAX; i++) done_s0[i] = done_ds[i] = done_p[i] = done_t[i] = 0;
    int failed = 0, tv = 0;

#if LEVEL == 37
    if (!failed && p_stock && !pb_block_at) failed = !pb_make_block();
    for (u64 i = 0; i < PB_N_PTR && !failed; i++) {
        if (st_p[i] == PB_STOCK) { u64 v = pb_block_at + (u64)pb_ptr[i].new_off; done_p[i] = 1; failed = !pb_put(pb_lo + pb_ptr[i].va, &v, 8u, 0, 0); }
    }
    for (u64 i = 0; i < PB_N_TREE && !failed; i++) {
        if (st_t[i] == PB_STOCK) { tv = pb_trees[i].new; done_t[i] = 1; failed = !pb_put(pb_node[i] + 0x24u, &tv, 4u, 0, 0); }
    }
    if (!failed) {
#ifdef PB_PK_H
        failed = pb_put_sites_pk(pb_ds_pk, off_ds, PB_N_DS, st_ds, done_ds, 0, PB_STOCK, 0);
#else
        failed = pb_put_sites(pb_ds, PB_N_DS, st_ds, done_ds, 0, PB_STOCK, 0);
#endif
    }
    if (!failed) {
#ifdef PB_PK_H
        failed = pb_put_sites_pk(pb_s0_pk, off_s0, PB_N_S0, st_s0, done_s0, 0, PB_STOCK, 1);
#else
        failed = pb_put_sites(pb_s0, PB_N_S0, st_s0, done_s0, 0, PB_STOCK, 1);
#endif
    }
    if (!failed) {
        puts_("DONE: every site holds the target bytes (apply)\n");
        return;
    }
    /* Reverse rollback on failure */
#ifdef PB_PK_H
    (void)pb_put_sites_pk(pb_s0_pk, off_s0, PB_N_S0, st_s0, done_s0, 2, 0, 1);
    (void)pb_put_sites_pk(pb_ds_pk, off_ds, PB_N_DS, st_ds, done_ds, 2, 0, 0);
#else
    (void)pb_put_sites(pb_s0, PB_N_S0, st_s0, done_s0, 2, 0, 1);
    (void)pb_put_sites(pb_ds, PB_N_DS, st_ds, done_ds, 2, 0, 0);
#endif
    for (u64 k = 0; k < PB_N_TREE; k++) {
        u64 i = PB_N_TREE - 1u - k;
        if (done_t[i]) { tv = pb_trees[i].old; (void)pb_put(pb_node[i] + 0x24u, &tv, 4u, 1, 0); }
    }
    for (u64 k = 0; k < PB_N_PTR; k++) {
        u64 i = PB_N_PTR - 1u - k;
        u64 ov = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        if (done_p[i]) (void)pb_put(pb_lo + pb_ptr[i].va, &ov, 8u, 1, 0);
    }
    puts_("NOT DONE: a step failed; every site this run touched was put back\n");
#else /* LEVEL == 38 */
    /* Disarm RX callsite/cave FIRST so drawFramebuffer returns to stock before clearing pointers & rows! */
    failed = pb_put_sites(pb_s0, PB_N_S0, st_s0, done_s0, 1, PB_TARGET, 1);
    if (!failed) failed = pb_put_sites(pb_ds, PB_N_DS, st_ds, done_ds, 1, PB_TARGET, 0);
    for (u64 k = 0; k < PB_N_TREE && !failed; k++) {
        u64 i = PB_N_TREE - 1u - k;
        if (st_t[i] == PB_TARGET) { tv = pb_trees[i].old; done_t[i] = 1; failed = !pb_put(pb_node[i] + 0x24u, &tv, 4u, 0, 0); }
    }
    for (u64 k = 0; k < PB_N_PTR && !failed; k++) {
        u64 i = PB_N_PTR - 1u - k;
        u64 ov = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        if (st_p[i] == PB_TARGET) { done_p[i] = 1; failed = !pb_put(pb_lo + pb_ptr[i].va, &ov, 8u, 0, 0); }
    }
    if (!failed) {
        puts_("DONE: every site holds the target bytes (put back)\n");
        return;
    }
    /* Reverse rollback on L38 failure */
    for (u64 i = 0; i < PB_N_PTR; i++) {
        if (done_p[i] && pb_block_at) { u64 v = pb_block_at + (u64)pb_ptr[i].new_off; (void)pb_put(pb_lo + pb_ptr[i].va, &v, 8u, 1, 0); }
    }
    for (u64 i = 0; i < PB_N_TREE; i++) {
        if (done_t[i]) { tv = pb_trees[i].new; (void)pb_put(pb_node[i] + 0x24u, &tv, 4u, 1, 0); }
    }
    (void)pb_put_sites(pb_ds, PB_N_DS, st_ds, done_ds, 2, 0, 0);
    (void)pb_put_sites(pb_s0, PB_N_S0, st_s0, done_s0, 2, 0, 1);
    puts_("NOT DONE: a step failed; every site this run touched was put back\n");
#endif
#endif
}

__attribute__((constructor))
static void ct6_entry(void) {
    out_fd = (int)sys_open(RESULT_PATH, F_NEW, 0644);
    if (out_fd < 0) return;
    puts_("readcheck 1 level " LEVEL_STR "\neuid ");
    putnum(sys_geteuid());
    puts_("\n== level " LEVEL_STR ": " PB_VERB " the sites of " PB_DESIGN " in " PB_LIB "\n");
    u64 f = 0;
    char perms[8];
    if (pb_maps(1, 0, 0, &pb_lo, &pb_hi, &f, perms)) {
        puts_(PB_LIB " mapped at "); pb_x(pb_lo); puts_("-"); pb_x(pb_hi); puts_(" "); puts_(perms); puts_("\n");
        pb_pm = sys_open("/proc/self/mem", LEVEL == 36 ? F_RDONLY : F_RDWR, 0);
        if (pb_pm >= 0) {
            pb_run();
            sys_close((int)pb_pm);
            pb_pm = -1;
        }
    } else {
        puts_("!! " PB_LIB " is not in this process's list of mappings; nothing is written\n");
    }
    puts_("== done, bytes written before this line: ");
    putnum((i64)out_total);
    puts_("\n");
    sys_close(out_fd);
    out_fd = -1;
}
