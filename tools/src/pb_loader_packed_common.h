/*
 * pb_loader_packed_common.h — Reusable Freestanding AArch64 Levels 36/37/38 Loader
 *                             with Packed Site-Table Support (`pb_s0_pk` / `pb_ds_pk`)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 im.elf (euid 0)
 *
 * Matches stills_fx_loader.c's proven packed format so Level 37 `.so` modules reclaim
 * >= 1.5 KB..7 KB of headroom under the 65,520 B aj_cmd_set_file2 ceiling while keeping
 * standard `expected_pb_*.h` headers 100% untouched for Level 36/38, audit_all_collisions.py,
 * and readback_expectations.json parity!
 *
 * Compile-Time Configuration Macros:
 *   - LEVEL (required): 36 (read-only check), 37 (apply), or 38 (put back)
 *   - PB_H  (required unless PB_PK_H is defined): standard expected_pb_<design>.h
 *   - PB_PK_H (optional, typically LEVEL == 37): packed site-table header defining:
 *       PB_RW_DELTA, pb_s0_pk[], pb_ds_pk[], packed pb_ptr[], packed pb_trees[], pb_block[]
 *   - PB_DATA_WORDS (optional, LEVEL == 36): number of u32 data words to dump
 *   - PB_L38_PUTBACK_OFF (optional, LEVEL == 38): header offset of cleanup hook (e.g. 0x34UL)
 *   - PB_L38_PUTBACK_LOG (optional, LEVEL == 38): status prefix printed on hook invocation
 *   - PB_BLOCK_MAGIC (optional): if defined on LEVEL != 37, uses lightweight header-only
 *       block validation so L36/L38 can GC pb_block[] via --gc-sections
 *   - TEST_ROOT (optional): prefix for /proc and /tmp_wbshd paths in offline harnesses
 *
 * Hard Silicon Invariants:
 *   - ZERO pwrite64 (0x44 / 68) syscalls compiled into Level 36 (strict read-only!)
 *   - Freestanding (-ffreestanding -fno-builtin -nostdlib), 0 libc imports, 0 DT_NEEDED
 *   - Pure integer (-mgeneral-regs-only -mcpu=cortex_a53-fp_armv8-neon), 0 FP/SIMD, 0 LSE
 *   - W^X anonymous RX code block + dc cvau / ic ivau cache maintenance + 4 KB RW data page
 *   - Exact CT6 wire contract (`readcheck 1 level N`, `euid 0`, `== done, bytes written ...`)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef PB_LOADER_PACKED_COMMON_H
#define PB_LOADER_PACKED_COMMON_H

#ifndef LEVEL
#error "LEVEL must be 36 (check), 37 (apply), or 38 (put back)"
#endif
#if LEVEL < 36 || LEVEL > 38
#error "pb_loader_packed_common.h supports LEVEL 36, 37, or 38 only"
#endif
#if !defined(PB_H) && !defined(PB_PK_H)
#error "define -DPB_H pointing to expected_pb_<design>.h (and optional -DPB_PK_H for packed L37)"
#endif

#ifndef TEST_ROOT
#define TEST_ROOT ""
#endif

#define PB_RESULT_PATH TEST_ROOT "/tmp_wbshd/readcheck_result.txt"
#define PB_OUT_CAP     (256ULL * 1024ULL)

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

struct pb_site { u32 off; u8 len, kind; u8 stock[16], changed[16]; };

#ifdef PB_PK_H
struct __attribute__((packed)) pb_ptr   { u32 va, old_target; u16 new_off; };
struct __attribute__((packed)) pb_treev { u32 va; int key; u16 old, new; };
#define PB_PTR_FOFF(p) ((u64)(p)->va - PB_RW_DELTA)
#include PB_PK_H
#else
struct pb_ptr   { u32 va, foff, old_target, new_off; };
struct pb_treev { u32 va; int key, old, new; };
#define PB_PTR_FOFF(p) ((u64)(p)->foff)
#include PB_H
#endif

#ifndef PB_N_TREE
#define PB_N_TREE 0
#endif
#ifndef PB_MAX
#define PB_MAX 96
#endif

_Static_assert(PB_N_S0 >= 1 && PB_N_S0 <= PB_MAX &&
               PB_N_DS <= PB_MAX && PB_N_PTR <= PB_MAX && PB_N_TREE <= PB_MAX,
               "pb table sizes exceed PB_MAX");
_Static_assert(PB_BLOCK_BYTES >= 0x40, "pb_block must contain 64-byte header");

#define PB_AT_FDCWD    (-100L)
#define PB_F_RDONLY    0L
#define PB_F_RDWR      2L
#define PB_F_NEW       (1L | 0x40L | 0x80L) /* O_WRONLY | O_CREAT | O_EXCL */

#define PB_NR_openat   56L
#define PB_NR_close    57L
#define PB_NR_read     63L
#define PB_NR_write    64L
#define PB_NR_pread64  67L
#if LEVEL != 36
#define PB_NR_pwrite64 68L
#endif
#define PB_NR_geteuid  175L
#if LEVEL == 37
#define PB_NR_munmap   215L
#define PB_NR_mmap     222L
#endif

#if LEVEL == 36
#define PB_VERB      "check (read-only)"
#define PB_LEVEL_STR "36"
#elif LEVEL == 37
#define PB_VERB      "apply"
#define PB_LEVEL_STR "37"
#else
#define PB_VERB      "put back"
#define PB_LEVEL_STR "38"
#endif

enum { PB_STOCK = 0, PB_TARGET = 1, PB_OTHER = 2, PB_UNREAD = 3 };

__attribute__((noinline))
static i64 pb_sc(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static i64 pb_sys_open(const char *p, i64 fl, i64 m) { return pb_sc(PB_NR_openat, PB_AT_FDCWD, (i64)p, fl, m, 0, 0); }
static i64 pb_sys_close(int fd)                      { return pb_sc(PB_NR_close, fd, 0, 0, 0, 0, 0); }
static i64 pb_sys_read(int fd, void *b, u64 n)       { return pb_sc(PB_NR_read, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 pb_sys_write(int fd, const void *b, u64 n){ return pb_sc(PB_NR_write, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 pb_sys_geteuid(void)                      { return pb_sc(PB_NR_geteuid, 0, 0, 0, 0, 0, 0); }
#if LEVEL == 37
static i64 pb_sys_munmap(void *p, u64 n)             { return pb_sc(PB_NR_munmap, (i64)p, (i64)n, 0, 0, 0, 0); }
#endif

static int pb_out_fd = -1;
static u64 pb_out_total = 0;

static i64 pb_pm = -1;
static u64 pb_lo = 0, pb_hi = 0, pb_block_at = 0;
#if PB_N_TREE > 0
static u64 pb_node[PB_MAX];
#endif

static void pb_out_raw(const void *b, u64 n) {
    if (pb_out_fd < 0 || !n || pb_out_total >= PB_OUT_CAP) return;
    if (n > PB_OUT_CAP - pb_out_total) n = PB_OUT_CAP - pb_out_total;
    const u8 *p = (const u8 *)b;
    while (n) {
        i64 r = pb_sys_write(pb_out_fd, p, n);
        if (r <= 0) { pb_out_fd = -1; return; }
        p += r;
        n -= (u64)r;
        pb_out_total += (u64)r;
    }
}

__attribute__((noinline))
static void pb_puts(const char *s) {
    u64 n = 0;
    while (s[n]) n++;
    pb_out_raw(s, n);
}

__attribute__((noinline))
static void pb_putnum(i64 v) {
    char tmp[24], rev[24];
    u64 u;
    if (v < 0) { pb_puts("-"); u = (u64)(-v); } else { u = (u64)v; }
    if (u == 0) { pb_puts("0"); return; }
    u32 n = 0;
    while (u > 0 && n < 22u) { tmp[n++] = (char)('0' + (u % 10u)); u /= 10u; }
    for (u32 i = 0; i < n; i++) rev[i] = tmp[n - 1u - i];
    pb_out_raw(rev, n);
}

__attribute__((noinline))
static void pb_puthex(const u8 *b, u64 n) {
    static const char H[] = "0123456789abcdef";
    char tmp[64];
    u32 pos = 0;
    for (u64 i = 0; i < n; i++) {
        tmp[pos++] = H[b[i] >> 4];
        tmp[pos++] = H[b[i] & 0xfu];
        if (pos == 64u) { pb_out_raw(tmp, 64u); pos = 0; }
    }
    if (pos) pb_out_raw(tmp, pos);
}

__attribute__((noinline))
static void pb_x(u64 v) {
    u8 be[8];
    int k = 0;
    for (int i = 0; i < 8; i++) be[i] = (u8)(v >> (8 * (7 - i)));
    while (k < 7 && !be[k]) k++;
    pb_puts("0x");
    pb_puthex(be + k, (u64)(8 - k));
}

__attribute__((noinline))
static int pb_rd(u64 at, void *out, u64 n) {
    return pb_sc(PB_NR_pread64, pb_pm, (i64)out, (i64)n, (i64)at, 0, 0) == (i64)n;
}

#if LEVEL != 36
__attribute__((noinline))
static int pb_wr(u64 at, const void *in, u64 n) {
    return pb_sc(PB_NR_pwrite64, pb_pm, (i64)in, (i64)n, (i64)at, 0, 0) == (i64)n;
}
#endif

__attribute__((noinline))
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

__attribute__((noinline))
static int pb_maps(int want_base, u64 at, u64 len,
                   u64 *lo, u64 *hi, u64 *foff, char *perms) {
    u8 buf[512];
    char line[512];
    u64 n = 0;
    int found = 0, over = 0;
    i64 fd = pb_sys_open(TEST_ROOT "/proc/self/maps", PB_F_RDONLY, 0);
    if (fd < 0) return 0;
    for (;;) {
        i64 r = pb_sys_read((int)fd, buf, sizeof(buf));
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
    if (!found && n && !over) {
        line[n] = 0;
        if (pb_line(line, n, want_base, at, len, lo, hi, foff, perms)) found = 1;
    }
    pb_sys_close((int)fd);
    return found;
}

static int pb_mapped(u64 va, u64 len, u64 foff_want) {
    u64 lo = 0, hi = 0, foff = 0;
    char perms[8];
    return pb_maps(0, pb_lo + va, len, &lo, &hi, &foff, perms) && perms[0] == 'r' && foff == foff_want;
}

static u64 pb_ptr_stock(const struct pb_ptr *p) {
    return p->old_target ? (pb_lo + (u64)p->old_target) : 0ULL;
}

#if LEVEL != 37 && defined(PB_BLOCK_MAGIC)
struct pb_blk_hdr_min { u32 magic, version; u64 base, data; };
__attribute__((noinline))
static int pb_block_ok(u64 b) {
    if (!b || (b & 0xfffULL) != 0ULL) return 0;
    struct pb_blk_hdr_min h;
    u32 dw0 = 0;
    if (!pb_rd(b, &h, sizeof(h))) return 0;
    if (h.magic != (u32)(PB_BLOCK_MAGIC) || h.version != 1u || h.base != pb_lo) return 0;
    if (!h.data || (h.data & 0xfffULL) != 0ULL || !pb_rd(h.data, &dw0, 4u)) return 0;
    return 1;
}
#else
__attribute__((noinline))
static int pb_block_ok(u64 b) {
    u8 got[256];
    u64 words[2];
    u32 w = 0;
    if (!b || (b & 0xfffULL) != 0ULL || PB_BLOCK_BYTES < 0x40ULL) return 0;
    for (u64 o = 0; o < PB_BLOCK_BYTES; o += sizeof(got)) {
        u64 n = (PB_BLOCK_BYTES - o < sizeof(got)) ? (PB_BLOCK_BYTES - o) : sizeof(got);
        if (!pb_rd(b + o, got, n)) return 0;
        for (u64 i = 0; i < n; i++) {
            if ((o + i < 8u || o + i >= 24u) && got[i] != pb_block[o + i]) return 0;
        }
    }
    words[0] = 0; words[1] = 0;
    if (!pb_rd(b + 8u, words, 16u) || words[0] != pb_lo || !words[1] || !pb_rd(words[1], &w, 4u)) return 0;
    return 1;
}
#endif

#ifdef PB_PK_H
/* Freestanding packed site-table decoder (matches stills_fx_loader.c wire layout):
 *   [u32 off][u8 len][u8 kind][u8 stock[len]][u8 changed[len] if kind == 1] */
__attribute__((noinline))
static void pb_unpack_site(const u8 *pk, u16 pos, struct pb_site *out) {
    const u8 *p = pk + pos;
    out->off  = (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
    u32 ln = out->len = p[4], kd = out->kind = p[5];
    p += 6;
    for (u32 j = 0; j < ln; j++) {
        out->stock[j] = p[j];
        if (kd == 1u) out->changed[j] = p[ln + j];
    }
}
#endif

#if LEVEL == 36
static void pb_l36_emit_site(const char *tag, u32 off, u8 len, u8 kind, int st, const u8 *got) {
    pb_puts("  "); pb_puts(tag);
    pb_puts(kind == 2u ? " label " : kind ? " site " : " guard ");
    pb_x(off); pb_puts(" "); pb_putnum(len);
    if (st == PB_UNREAD) { pb_puts(" !! not readable\n"); return; }
    pb_puts(st == PB_STOCK ? (kind == 2u ? " FILE " : kind ? " STOCK " : " SAME ")
          : st == PB_TARGET ? (kind == 2u ? " RUNTIME " : " TARGET ")
          : kind ? " OTHER " : " DIFFERS ");
    pb_puthex(got, len); pb_puts("\n");
}

static void pb_l36_emit_ptr(u32 va, int st, u64 got) {
    pb_puts("  ptr "); pb_x(va); pb_puts(" ");
    if (st == PB_UNREAD) { pb_puts("!! not readable\n"); return; }
    pb_x(got);
    pb_puts(st == PB_STOCK ? " STOCK\n" : st == PB_TARGET ? " TARGET (the block)\n" : " OTHER\n");
}

#if PB_N_TREE > 0
static void pb_l36_emit_tree(u32 va, int key, int st, u64 nd, int val) {
    pb_puts("  tree "); pb_x(va); pb_puts(" key "); pb_putnum(key);
    if (st == PB_UNREAD) { pb_puts(" !! not found\n"); return; }
    pb_puts(" node "); pb_x(nd); pb_puts(" value "); pb_putnum(val);
    pb_puts(st == PB_STOCK ? " STOCK\n" : st == PB_TARGET ? " TARGET\n" : " OTHER\n");
}
#endif

static int pb_check_site(const char *tag, const struct pb_site *e, int mapped, u8 *got_out) {
    u8 got[16];
    if (!mapped || e->len > 16u || !pb_rd(pb_lo + e->off, got, e->len)) {
        pb_l36_emit_site(tag, e->off, e->len, e->kind, PB_UNREAD, 0);
        return PB_UNREAD;
    }
    if (got_out) for (u32 j = 0; j < e->len; j++) got_out[j] = got[j];
    int st;
    if (e->kind == 2u) {
        st = pb_eq(got, e->stock, e->len) ? PB_STOCK : (e->len == 4u && got[3] == 1u) ? PB_TARGET : PB_OTHER;
    } else if (pb_eq(got, e->stock, e->len)) {
        st = PB_STOCK;
    } else if (e->kind == 1u && pb_eq(got, e->changed, e->len)) {
        st = PB_TARGET;
    } else {
        st = PB_OTHER;
    }
    pb_l36_emit_site(tag, e->off, e->len, e->kind, st, got);
    return st;
}

static int pb_check_ptr(const struct pb_ptr *p) {
    u64 v = 0;
    if (!pb_mapped(p->va, 8u, PB_PTR_FOFF(p)) || !pb_rd(pb_lo + p->va, &v, 8u)) {
        pb_l36_emit_ptr(p->va, PB_UNREAD, 0ULL);
        return PB_UNREAD;
    }
    if (v == pb_ptr_stock(p)) {
        pb_l36_emit_ptr(p->va, PB_STOCK, v);
        return PB_STOCK;
    }
    if (v >= (u64)p->new_off) {
        u64 b = v - (u64)p->new_off;
        if (pb_block_at ? (b == pb_block_at) : pb_block_ok(b)) {
            pb_block_at = b;
            pb_l36_emit_ptr(p->va, PB_TARGET, v);
            return PB_TARGET;
        }
    }
    pb_l36_emit_ptr(p->va, PB_OTHER, v);
    return PB_OTHER;
}

#if PB_N_TREE > 0
static int pb_check_tree(u64 i) {
    const volatile struct pb_treev *t = &pb_trees[i];
    u64 n = 0;
    int k = 0, v = 0;
    if (!pb_rd(pb_lo + (u64)t->va + 0x10u, &n, 8u)) {
        pb_l36_emit_tree(t->va, t->key, PB_UNREAD, 0ULL, 0);
        return PB_UNREAD;
    }
    for (u32 steps = 0; n && steps < 64u; steps++) {
        if (!pb_rd(n + 0x20u, &k, 4u)) {
            pb_l36_emit_tree(t->va, t->key, PB_UNREAD, 0ULL, 0);
            return PB_UNREAD;
        }
        if (k == t->key) {
            if (!pb_rd(n + 0x24u, &v, 4u)) {
                pb_l36_emit_tree(t->va, t->key, PB_UNREAD, 0ULL, 0);
                return PB_UNREAD;
            }
            pb_node[i] = n;
            int st = (v == (int)t->old) ? PB_STOCK : (v == (int)t->new) ? PB_TARGET : PB_OTHER;
            pb_l36_emit_tree(t->va, t->key, st, n, v);
            return st;
        }
        if (!pb_rd(n + (t->key < k ? 0x10u : 0x18u), &n, 8u)) {
            pb_l36_emit_tree(t->va, t->key, PB_UNREAD, 0ULL, 0);
            return PB_UNREAD;
        }
    }
    pb_l36_emit_tree(t->va, t->key, PB_UNREAD, 0ULL, 0);
    return PB_UNREAD;
}
#endif
#else /* LEVEL == 37 || LEVEL == 38 */
static int pb_check_site(const struct pb_site *e, int mapped, u8 *got_out) {
    u8 got[16];
    if (!mapped || e->len > 16u || !pb_rd(pb_lo + e->off, got, e->len)) return PB_UNREAD;
    if (got_out) for (u32 j = 0; j < e->len; j++) got_out[j] = got[j];
    if (e->kind == 2u) {
        if (pb_eq(got, e->stock, e->len)) return PB_STOCK;
        return (e->len == 4u && got[3] == 1u) ? PB_TARGET : PB_OTHER;
    }
    if (pb_eq(got, e->stock, e->len)) return PB_STOCK;
    if (e->kind == 1u && pb_eq(got, e->changed, e->len)) return PB_TARGET;
    return PB_OTHER;
}

static int pb_check_ptr(const struct pb_ptr *p) {
    u64 v = 0;
    if (!pb_mapped(p->va, 8u, PB_PTR_FOFF(p)) || !pb_rd(pb_lo + p->va, &v, 8u)) return PB_UNREAD;
    if (v == pb_ptr_stock(p)) return PB_STOCK;
    if (v >= (u64)p->new_off) {
        u64 b = v - (u64)p->new_off;
        if (pb_block_at ? (b == pb_block_at) : pb_block_ok(b)) {
            pb_block_at = b;
            return PB_TARGET;
        }
    }
    return PB_OTHER;
}

#if PB_N_TREE > 0
static int pb_check_tree(u64 i) {
    const volatile struct pb_treev *t = &pb_trees[i];
    u64 n = 0;
    int k = 0, v = 0;
    if (!pb_rd(pb_lo + (u64)t->va + 0x10u, &n, 8u)) return PB_UNREAD;
    for (u32 steps = 0; n && steps < 64u; steps++) {
        if (!pb_rd(n + 0x20u, &k, 4u)) return PB_UNREAD;
        if (k == t->key) {
            if (!pb_rd(n + 0x24u, &v, 4u)) return PB_UNREAD;
            pb_node[i] = n;
            return (v == (int)t->old) ? PB_STOCK : (v == (int)t->new) ? PB_TARGET : PB_OTHER;
        }
        if (!pb_rd(n + (t->key < k ? 0x10u : 0x18u), &n, 8u)) return PB_UNREAD;
    }
    return PB_UNREAD;
}
#endif

__attribute__((noinline))
static int pb_put(u64 at, const void *bytes, u64 n, int undo) {
    u8 back[16];
    if (n > sizeof(back)) return 0;
    if (undo && pb_rd(at, back, n) && pb_eq(back, (const u8 *)bytes, n)) return 1;
    return pb_wr(at, bytes, n) && pb_rd(at, back, n) && pb_eq(back, (const u8 *)bytes, n);
}

#ifdef PB_PK_H
__attribute__((noinline))
static int pb_put_sites_pk(const u8 *pk, const u16 *offs, u64 n, const u8 *st, u8 *done, int mode, int want_st) {
    /* mode: 0 = apply (kind==1 -> changed), 1 = putback (reverse, kind!=0 -> stock), 2 = rollback (reverse, done -> stock) */
    int failed = 0;
    struct pb_site s;
    for (u64 k = 0; k < n && (!failed || mode == 2); k++) {
        u64 i = mode ? (n - 1u - k) : k;
        pb_unpack_site(pk, offs[i], &s);
        if (mode == 2) {
            if (done[i]) (void)pb_put(pb_lo + s.off, s.stock, s.len, 1);
        } else if ((mode ? (s.kind != 0u) : (s.kind == 1u)) && st[i] == (u8)want_st) {
            done[i] = 1;
            failed = !pb_put(pb_lo + s.off, mode ? s.stock : s.changed, s.len, 0);
        }
    }
    return failed;
}
#else
__attribute__((noinline))
static int pb_put_sites(const struct pb_site *arr, u64 n, const u8 *st, u8 *done, int mode, int want_st) {
    int failed = 0;
    for (u64 k = 0; k < n && (!failed || mode == 2); k++) {
        u64 i = mode ? (n - 1u - k) : k;
        if (mode == 2) {
            if (done[i]) (void)pb_put(pb_lo + arr[i].off, arr[i].stock, arr[i].len, 1);
        } else if ((mode ? (arr[i].kind != 0u) : (arr[i].kind == 1u)) && st[i] == (u8)want_st) {
            done[i] = 1;
            failed = !pb_put(pb_lo + arr[i].off, mode ? arr[i].stock : arr[i].changed, arr[i].len, 0);
        }
    }
    return failed;
}
#endif
#endif /* LEVEL != 36 */

#if LEVEL == 37
static int pb_make_block(void) {
    u64 len = (PB_BLOCK_BYTES + 0xfffULL) & ~0xfffULL;
    i64 code = pb_sc(PB_NR_mmap, 0, (i64)len, 5 /* PROT_READ|PROT_EXEC */, 0x22 /* PRIV|ANON */, -1, 0);
    i64 data = pb_sc(PB_NR_mmap, 0, 0x1000,   3 /* PROT_READ|PROT_WRITE */, 0x22 /* PRIV|ANON */, -1, 0);
    int c_ok = (u64)code < 0xfffffffffffff000ULL;
    int d_ok = (u64)data < 0xfffffffffffff000ULL;
    if (c_ok && d_ok) {
        u64 words[2];
        words[0] = pb_lo;
        words[1] = (u64)data;
        if (pb_wr((u64)code, pb_block, PB_BLOCK_BYTES) &&
            pb_wr((u64)code + 8u, words, 16u) &&
            pb_block_ok((u64)code)) {
            for (u64 a = (u64)code; a < (u64)code + len; a += 64ULL) {
                __asm__ volatile("dc cvau, %0" :: "r"(a) : "memory");
            }
            __asm__ volatile("dsb ish" ::: "memory");
            for (u64 a = (u64)code; a < (u64)code + len; a += 64ULL) {
                __asm__ volatile("ic ivau, %0" :: "r"(a) : "memory");
            }
            __asm__ volatile("dsb ish; isb" ::: "memory");
            pb_block_at = (u64)code;
            return 1;
        }
    }
    if (c_ok) pb_sys_munmap((void *)code, len);
    if (d_ok) pb_sys_munmap((void *)data, 0x1000);
    return 0;
}
#endif

#if LEVEL == 36
static void pb_dump_block_info(void) {
    if (!PB_N_PTR) return;
    if (!pb_block_at) { pb_puts("no block in place\n"); return; }
    u64 dp = 0;
    u32 dw[6];
    for (u32 i = 0; i < 6u; i++) dw[i] = 0;
    pb_puts("block in place at "); pb_x(pb_block_at);
    if (pb_rd(pb_block_at + 16u, &dp, 8u) && dp && pb_rd(dp, dw, sizeof(dw))) {
        pb_puts(", data "); pb_x(dp);
        pb_puts(": staged "); pb_putnum((i64)dw[0]); pb_puts(" gets "); pb_putnum((i64)dw[1]);
        pb_puts(" commits "); pb_putnum((i64)dw[2]); pb_puts(" last "); pb_putnum((i64)dw[3]);
        pb_puts(" label "); pb_putnum((i64)dw[4]); pb_puts(" id "); pb_x(dw[5]);
#ifdef PB_DATA_WORDS
        {
            u32 dwx[PB_DATA_WORDS];
            if (pb_rd(dp, dwx, sizeof(dwx))) {
                pb_puts("\ndata words:");
                for (u32 i = 0; i < (u32)PB_DATA_WORDS; i++) {
                    pb_puts(" ");
                    pb_x(dwx[i]);
                }
            }
        }
#endif
    }
    pb_puts("\n");
}
#endif

static void pb_run(void) {
    u8 st_s0[PB_MAX], st_ds[PB_MAX], st_p[PB_MAX];
#if PB_N_TREE > 0
    u8 st_t[PB_MAX];
#endif
    int bad = 0, n_stock = 0, n_target = 0, n_runtime = 0, n_file = 0, p_stock = 0;
    (void)n_file;
    (void)p_stock;

#ifdef PB_PK_H
    u16 off_s0[PB_MAX], off_ds[PB_MAX];
    u16 pk_pos = 0;
    for (u64 i = 0; i < PB_N_S0; i++) {
        struct pb_site es;
        off_s0[i] = pk_pos;
        pb_unpack_site(pb_s0_pk, pk_pos, &es);
        pk_pos = (u16)(pk_pos + 6u + (u32)es.len * (es.kind == 1u ? 2u : 1u));
        int mapped = (es.off < pb_hi - pb_lo) && (es.len <= pb_hi - pb_lo - es.off);
#if LEVEL == 36
        st_s0[i] = (u8)pb_check_site("seg0", &es, mapped, 0);
#else
        st_s0[i] = (u8)pb_check_site(&es, mapped, 0);
#endif
        if (st_s0[i] >= PB_OTHER) bad = 1;
        else if (es.kind == 2u) { if (st_s0[i]) n_runtime++; else n_file++; }
        else if (es.kind == 1u) { if (st_s0[i]) n_target++; else n_stock++; }
    }
    pk_pos = 0;
    for (u64 i = 0; i < PB_N_DS; i++) {
        struct pb_site es;
        off_ds[i] = pk_pos;
        pb_unpack_site(pb_ds_pk, pk_pos, &es);
        pk_pos = (u16)(pk_pos + 6u + (u32)es.len * (es.kind == 1u ? 2u : 1u));
        int mapped = pb_mapped(es.off, es.len, (u64)es.off - PB_RW_DELTA);
#if LEVEL == 36
        st_ds[i] = (u8)pb_check_site("data", &es, mapped, 0);
#else
        st_ds[i] = (u8)pb_check_site(&es, mapped, 0);
#endif
        if (st_ds[i] >= PB_OTHER) bad = 1;
        else if (es.kind == 2u) { if (st_ds[i]) n_runtime++; else n_file++; }
        else if (es.kind == 1u) { if (st_ds[i]) n_target++; else n_stock++; }
    }
#else
    for (u64 i = 0; i < PB_N_S0; i++) {
        const struct pb_site *e = &pb_s0[i];
        int mapped = (e->off < pb_hi - pb_lo) && (e->len <= pb_hi - pb_lo - e->off);
#if LEVEL == 36
        st_s0[i] = (u8)pb_check_site("seg0", e, mapped, 0);
#else
        st_s0[i] = (u8)pb_check_site(e, mapped, 0);
#endif
        if (st_s0[i] >= PB_OTHER) bad = 1;
        else if (e->kind == 2u) { if (st_s0[i]) n_runtime++; else n_file++; }
        else if (e->kind == 1u) { if (st_s0[i]) n_target++; else n_stock++; }
    }
    for (u64 i = 0; i < PB_N_DS; i++) {
        const struct pb_site *e = &pb_ds[i];
        int mapped = pb_mapped(e->off, e->len, pb_ds_foff[i]);
#if LEVEL == 36
        st_ds[i] = (u8)pb_check_site("data", e, mapped, 0);
#else
        st_ds[i] = (u8)pb_check_site(e, mapped, 0);
#endif
        if (st_ds[i] >= PB_OTHER) bad = 1;
        else if (e->kind == 2u) { if (st_ds[i]) n_runtime++; else n_file++; }
        else if (e->kind == 1u) { if (st_ds[i]) n_target++; else n_stock++; }
    }
#endif

    for (u64 i = 0; i < PB_N_PTR; i++) {
        st_p[i] = (u8)pb_check_ptr(&pb_ptr[i]);
        if (st_p[i] >= PB_OTHER) bad = 1;
        else if (st_p[i]) n_target++;
        else { n_stock++; p_stock++; }
    }
#if PB_N_TREE > 0
    for (u64 i = 0; i < PB_N_TREE; i++) {
        st_t[i] = (u8)pb_check_tree(i);
        if (st_t[i] >= PB_OTHER) bad = 1;
        else if (st_t[i]) n_target++;
        else n_stock++;
    }
#endif

#if LEVEL == 36
    pb_dump_block_info();
    pb_puts("sites: "); pb_putnum(n_stock); pb_puts(" stock, "); pb_putnum(n_target); pb_puts(" target");
    if (n_runtime + n_file) {
        pb_puts("; label slots: "); pb_putnum(n_runtime); pb_puts(" runtime text, "); pb_putnum(n_file); pb_puts(" the file's");
    }
    pb_puts(bad ? "; something is neither (see the lines above)\n" : "\n");
    if (bad) pb_puts("== level 36 verdict: NOT READY: see the lines above\n");
    else if (!n_target && !n_runtime) pb_puts("== level 36 verdict: READY: every guard is as in the file and every site holds the stock bytes\n");
    else if (!n_stock) pb_puts("== level 36 verdict: APPLIED: every site holds the design's bytes\n");
    else pb_puts("== level 36 verdict: PARTLY APPLIED: some sites hold the stock bytes, some the design's\n");
#else
    pb_puts("sites stock="); pb_putnum(n_stock);
    pb_puts(" target="); pb_putnum(n_target);
    pb_puts(" runtime="); pb_putnum(n_runtime);
    pb_puts(" bad="); pb_putnum(bad);
    pb_puts("\n");
    if (bad) { pb_puts("!! refused: a guard or a site is not as it must be; nothing is written\n"); return; }
#if LEVEL == 37
    if (!n_stock) { pb_puts("NOTHING TO DO: every site already holds the target bytes (apply)\n"); return; }
#else
    if (!n_target && !n_runtime) { pb_puts("NOTHING TO DO: every site already holds the target bytes (put back)\n"); return; }
#endif
    pb_puts("checks passed: every guard is as in the file, every site holds one of the two sets of bytes\n");
    u8 done_s0[PB_MAX], done_ds[PB_MAX], done_p[PB_MAX];
#if PB_N_TREE > 0
    u8 done_t[PB_MAX];
    int tv = 0;
#endif
    for (u32 i = 0; i < PB_MAX; i++) {
        done_s0[i] = 0; done_ds[i] = 0; done_p[i] = 0;
#if PB_N_TREE > 0
        done_t[i] = 0;
#endif
    }
    int failed = 0;

#if LEVEL == 37
#ifdef PB_PK_H
    failed = pb_put_sites_pk(pb_s0_pk, off_s0, PB_N_S0, st_s0, done_s0, 0, PB_STOCK);
#else
    failed = pb_put_sites(pb_s0, PB_N_S0, st_s0, done_s0, 0, PB_STOCK);
#endif
#if PB_N_TREE > 0
    for (u64 i = 0; i < PB_N_TREE && !failed; i++) {
        if (st_t[i] == PB_STOCK) {
            tv = (int)pb_trees[i].new;
            done_t[i] = 1;
            failed = !pb_put(pb_node[i] + 0x24u, &tv, 4u, 0);
        }
    }
#endif
    if (!failed && p_stock && !pb_block_at) failed = !pb_make_block();
    for (u64 i = 0; i < PB_N_PTR && !failed; i++) {
        if (st_p[i] == PB_STOCK) {
            u64 v = pb_block_at + (u64)pb_ptr[i].new_off;
            done_p[i] = 1;
            failed = !pb_put(pb_lo + pb_ptr[i].va, &v, 8u, 0);
        }
    }
    if (!failed) {
#ifdef PB_PK_H
        failed = pb_put_sites_pk(pb_ds_pk, off_ds, PB_N_DS, st_ds, done_ds, 0, PB_STOCK);
#else
        failed = pb_put_sites(pb_ds, PB_N_DS, st_ds, done_ds, 0, PB_STOCK);
#endif
    }
    if (!failed) {
        pb_puts("DONE: every site holds the target bytes (apply)\n");
        return;
    }
    /* Reverse rollback on failure */
#ifdef PB_PK_H
    (void)pb_put_sites_pk(pb_ds_pk, off_ds, PB_N_DS, st_ds, done_ds, 2, 0);
#else
    (void)pb_put_sites(pb_ds, PB_N_DS, st_ds, done_ds, 2, 0);
#endif
    for (u64 k = 0; k < PB_N_PTR; k++) {
        u64 i = PB_N_PTR - 1u - k, ov = pb_ptr_stock(&pb_ptr[i]);
        if (done_p[i]) (void)pb_put(pb_lo + pb_ptr[i].va, &ov, 8u, 1);
    }
#if PB_N_TREE > 0
    for (u64 k = 0; k < PB_N_TREE; k++) {
        u64 i = PB_N_TREE - 1u - k;
        if (done_t[i]) { tv = (int)pb_trees[i].old; (void)pb_put(pb_node[i] + 0x24u, &tv, 4u, 1); }
    }
#endif
#ifdef PB_PK_H
    (void)pb_put_sites_pk(pb_s0_pk, off_s0, PB_N_S0, st_s0, done_s0, 2, 0);
#else
    (void)pb_put_sites(pb_s0, PB_N_S0, st_s0, done_s0, 2, 0);
#endif
    pb_puts("NOT DONE: a step failed; every site this run touched was put back\n");
#else /* LEVEL == 38 */
#ifdef PB_L38_PUTBACK_OFF
    if (pb_block_at) {
        u32 e_pb = 0;
        if (pb_rd(pb_block_at + (u64)(PB_L38_PUTBACK_OFF), &e_pb, 4u) &&
            e_pb >= 0x40u && (u64)e_pb < PB_BLOCK_BYTES && (e_pb & 3u) == 0u) {
            typedef void (*pb_putback_fn_t)(void);
            ((pb_putback_fn_t)(pb_block_at + (u64)e_pb))();
#ifdef PB_L38_PUTBACK_LOG
            pb_puts(PB_L38_PUTBACK_LOG); pb_x((u64)e_pb); pb_puts("\n");
#endif
        }
    }
#endif
#ifdef PB_PK_H
    failed = pb_put_sites_pk(pb_ds_pk, off_ds, PB_N_DS, st_ds, done_ds, 1, PB_TARGET);
#else
    failed = pb_put_sites(pb_ds, PB_N_DS, st_ds, done_ds, 1, PB_TARGET);
#endif
    for (u64 k = 0; k < PB_N_PTR && !failed; k++) {
        u64 i = PB_N_PTR - 1u - k, ov = pb_ptr_stock(&pb_ptr[i]);
        if (st_p[i] == PB_TARGET) { done_p[i] = 1; failed = !pb_put(pb_lo + pb_ptr[i].va, &ov, 8u, 0); }
    }
#if PB_N_TREE > 0
    for (u64 k = 0; k < PB_N_TREE && !failed; k++) {
        u64 i = PB_N_TREE - 1u - k;
        if (st_t[i] == PB_TARGET) {
            tv = (int)pb_trees[i].old;
            done_t[i] = 1;
            failed = !pb_put(pb_node[i] + 0x24u, &tv, 4u, 0);
        }
    }
#endif
    if (!failed) {
#ifdef PB_PK_H
        failed = pb_put_sites_pk(pb_s0_pk, off_s0, PB_N_S0, st_s0, done_s0, 1, PB_TARGET);
#else
        failed = pb_put_sites(pb_s0, PB_N_S0, st_s0, done_s0, 1, PB_TARGET);
#endif
    }
    pb_puts(failed ? "NOT DONE: a step failed; every site this run touched was put back\n"
                   : "DONE: every site holds the target bytes (put back)\n");
#endif /* LEVEL == 37 / 38 */
#endif /* LEVEL == 36 */
}

__attribute__((constructor, used))
static void pb_loader_entry(void) {
    pb_out_fd = (int)pb_sys_open(PB_RESULT_PATH, PB_F_NEW, 0600);
    if (pb_out_fd < 0) return;
    pb_puts("readcheck 1 level " PB_LEVEL_STR "\neuid ");
    pb_putnum(pb_sys_geteuid());
    pb_puts("\n== level " PB_LEVEL_STR ": " PB_VERB " the sites of " PB_DESIGN " in " PB_LIB "\n");
    u64 f = 0;
    char perms[8];
    if (pb_maps(1, 0, 0, &pb_lo, &pb_hi, &f, perms)) {
        pb_puts(PB_LIB " mapped at "); pb_x(pb_lo); pb_puts("-"); pb_x(pb_hi);
        pb_puts(" "); pb_puts(perms); pb_puts("\n");
        pb_pm = pb_sys_open(TEST_ROOT "/proc/self/mem", LEVEL == 36 ? PB_F_RDONLY : PB_F_RDWR, 0);
        if (pb_pm >= 0) {
            pb_run();
            pb_sys_close((int)pb_pm);
            pb_pm = -1;
        }
    } else {
        pb_puts("!! " PB_LIB " is not in this process's list of mappings; nothing is written\n");
    }
    pb_puts("== done, bytes written before this line: ");
    pb_putnum((i64)pb_out_total);
    pb_puts("\n");
    if (pb_out_fd >= 0) pb_sys_close(pb_out_fd);
    pb_out_fd = -1;
}

#endif /* PB_LOADER_PACKED_COMMON_H */
