/*
 * ghost_overlay_loader.c — Standalone Freestanding Level 36/37/38 Loader for `ghost_overlay_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 im.elf (euid 0)
 *
 * Implements the exact CT6 readcheck.c Level 36/37/38 wire contract:
 *   - Strict Level 36 compile-time read-only guarantee (ZERO pwrite64 syscalls when LEVEL == 36!)
 *   - 0 FP/SIMD registers in loader .text (-mcpu=cortex_a53-fp_armv8-neon -mgeneral-regs-only)
 *   - 4 KB anonymous RW control block + anonymous RX PIC block via SYS_mmap (0 B RX cave!)
 *     (Lazy < 1.15 MB scratch is mapped ONLY when mode != 0 and unmapped on Off / L38 -> mmap_live == 0!)
 *   - Supports clab_rel_ptrs (repointing LEAF_VA + 0x58 to 7 contiguous dead rows 0x05A8B0A8)
 *     and pb_trees (3 dead-sibling RB-tree rebindings in 0x7602F70 -> grp 665)!
 *   - Graceful Level 38 worker shutdown & lazy-scratch unmap drain BEFORE restoring appFw.so!
 *   - Atomic reverse-order rollback on any write failure.
 *   - 0 NVRAM writes, 0 ARMv8.1 LSE, 0 DT_NEEDED, DT_SONAME=libJit.so, <= 65,520 B.
 */

#ifndef LEVEL
#error "LEVEL must be 36 (check), 37 (apply), or 38 (put back)"
#endif
#if LEVEL < 36 || LEVEL > 38
#error "LEVEL must be 36, 37, or 38"
#endif
#ifndef PB_H
#error "define -DPB_H pointing to expected_pb_ghost_overlay_c2_v1.h"
#endif

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

struct pb_site      { u32 off; u8 len, kind; u8 stock[16], changed[16]; };
struct pb_ptr       { u32 va, foff, old_target, new_off; };
struct clab_rel_ptr { u32 va, foff, old_rel, new_rel; };
struct pb_treev     { u32 va; int key, old, new; };

#include PB_H
#if LEVEL == 38
#include "natv_card_bus.h"
#endif

#ifndef PB_MAX
#define PB_MAX 128
#endif
_Static_assert(PB_N_S0 >= 1 && PB_N_S0 <= PB_MAX && PB_N_DS <= PB_MAX && PB_N_PTR <= PB_MAX &&
               PB_N_RELPTR <= PB_MAX && PB_N_TREE <= PB_MAX, "pb table sizes");
_Static_assert(PB_BLOCK_BYTES >= 0x40, "ghost_overlay block header");

#define RESULT_PATH            "/tmp_wbshd/readcheck_result.txt"
#define DATA_MEM_BYTES         4096ULL

#define STATE_OFF_SHUTDOWN     0x1CULL
#define STATE_OFF_WORKER_STATE 0x20ULL
#define STATE_OFF_MODE         0x24ULL
#define STATE_OFF_READY_SEQ    0x2CULL
#define STATE_OFF_MMAP_LIVE    0x48ULL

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
#define NR_nanosleep 101
#define NR_geteuid   175
#define NR_munmap    215
#define NR_mmap      222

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
static i64 sys_close(int fd)                      { return sc(NR_close, fd, 0, 0, 0, 0, 0); }
static i64 sys_read(int fd, void *b, u64 n)       { return sc(NR_read, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_write(int fd, const void *b, u64 n){ return sc(NR_write, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_geteuid(void)                      { return sc(NR_geteuid, 0, 0, 0, 0, 0, 0); }
#if LEVEL == 37
static i64 sys_munmap(void *p, u64 n)             { return sc(NR_munmap, (i64)p, (i64)n, 0, 0, 0, 0); }
#endif
#if LEVEL == 38
static void sys_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)sc(NR_nanosleep, (i64)&ts, 0, 0, 0, 0, 0);
}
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

static int pb_line(const char *s, u64 n, const char *lib_suf, int want_base,
                   u64 at, u64 len, u64 *lo, u64 *hi, u64 *foff, char *perms) {
    const char *p = s, *e = s + n;
    u64 a, b, f;
    if (!pb_hex(&p, &a) || p >= e || *p++ != '-' || !pb_hex(&p, &b)) return 0;
    if (p + 6 > e || *p++ != ' ') return 0;
    for (int i = 0; i < 4; i++) perms[i] = *p++;
    perms[4] = 0;
    if (*p++ != ' ' || !pb_hex(&p, &f)) return 0;
    if (want_base) {
        if (f || perms[2] != 'x' || !ends_with(s, n, lib_suf)) return 0;
    } else {
        if (at < a || at + len > b) return 0;
    }
    *lo = a; *hi = b; *foff = f;
    return 1;
}

static int pb_maps_lib(const char *lib_suf, int want_base, u64 at, u64 len,
                       u64 *lo, u64 *hi, u64 *foff, char *perms) {
    i64 fd = sys_open("/proc/self/maps", F_RDONLY, 0);
    if (fd < 0) return 0;
    static char rbuf[1024], line[512];
    u64 ln = 0;
    int over = 0, found = 0;
    for (;;) {
        i64 r = sys_read((int)fd, rbuf, sizeof(rbuf));
        if (r <= 0) break;
        for (i64 i = 0; i < r && !found; i++) {
            char c = rbuf[i];
            if (c != '\n') {
                if (ln + 1u < sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            if (!over && pb_line(line, ln, lib_suf, want_base, at, len, lo, hi, foff, perms)) found = 1;
            ln = 0; over = 0;
        }
        if (found) break;
    }
    if (!found && ln && !over && pb_line(line, ln, lib_suf, want_base, at, len, lo, hi, foff, perms)) found = 1;
    sys_close((int)fd);
    return found;
}

static int pb_is_our_block(u64 at) {
    u8 head[64], tail[16];
    if ((at & 0xFFFULL) != 0 || at < 0x10000ULL) return 0;
    if (!pb_rd(at, head, 64)) return 0;
    if (!pb_eq(head, pb_block, 8)) return 0;
    if (!pb_eq(head + 24, pb_block + 24, 40)) return 0;
    u64 base = 0, data = 0;
    for (int i = 0; i < 8; i++) {
        base |= ((u64)head[8 + i]) << (8 * i);
        data |= ((u64)head[16 + i]) << (8 * i);
    }
    if (base != pb_lo || data < 0x10000ULL || (data & 0xFFFULL) != 0) return 0;
    if (!pb_rd(at + PB_BLOCK_BYTES - 16ULL, tail, 16)) return 0;
    return pb_eq(tail, pb_block + PB_BLOCK_BYTES - 16ULL, 16);
}

#if LEVEL != 36
static int pb_put(const char *tag, u64 off, u64 at, const void *src, u64 len, int undo) {
    u8 rb[16];
    if (!pb_wr(at, src, len) || !pb_rd(at, rb, len) || !pb_eq(rb, (const u8 *)src, len)) {
        puts_(undo ? "  !! undo failed for " : "  !! write/readback failed for ");
        puts_(tag); pb_x(off); puts_("\n");
        return 0;
    }
    return 1;
}
#endif

#if LEVEL == 37
static int pb_make_block(void) {
    u64 page_sz = (PB_BLOCK_BYTES + 4095ULL) & ~4095ULL;
    i64 data_p = sc(NR_mmap, 0, (i64)DATA_MEM_BYTES, 3 /* PROT_READ|PROT_WRITE */, 0x22 /* MAP_PRIVATE|MAP_ANON */, -1, 0);
    if (data_p < 0 || (u64)data_p < 0x10000ULL) {
        puts_("  !! mmap data_mem failed\n");
        return 0;
    }
    i64 code_p = sc(NR_mmap, 0, (i64)page_sz, 7 /* PROT_READ|PROT_WRITE|PROT_EXEC */, 0x22, -1, 0);
    if (code_p < 0 || (u64)code_p < 0x10000ULL) {
        (void)sys_munmap((void *)data_p, DATA_MEM_BYTES);
        puts_("  !! mmap code_mem failed\n");
        return 0;
    }
    u8 *dst = (u8 *)code_p;
    for (u64 i = 0; i < PB_BLOCK_BYTES; i++) dst[i] = pb_block[i];
    *(volatile u64 *)(dst + 8)  = pb_lo;
    *(volatile u64 *)(dst + 16) = (u64)data_p;
    for (u64 a = (u64)dst; a < (u64)dst + page_sz; a += 64ULL) {
        __asm__ volatile("dc cvau, %0" :: "r"(a) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
    for (u64 a = (u64)dst; a < (u64)dst + page_sz; a += 64ULL) {
        __asm__ volatile("ic ivau, %0" :: "r"(a) : "memory");
    }
    __asm__ volatile("dsb ish; isb" ::: "memory");
    pb_block_at = (u64)code_p;
    puts_("mapped block at "); pb_x(pb_block_at); puts_(" data at "); pb_x((u64)data_p); puts_("\n");
    return 1;
}
#endif

#if LEVEL == 38
static void clear_natv_on_l38(u32 src_id) {
    u64 fn_va = 0;
    if (!pb_rd(pb_lo + NATV_UXER_LEAF_VA + 0xA8ULL, &fn_va, 8)) return;
    if (fn_va < 0x10000ULL || (fn_va >= pb_lo && fn_va < pb_lo + 0x08000000ULL)) return;
    u64 blk = fn_va & ~0xFFFULL;
    u32 h32[8];
    if (!pb_rd(blk, h32, 32) || h32[0] != NATV_UXER_MAGIC || h32[1] != 1u) return;
    u64 hbase = (u64)h32[2] | ((u64)h32[3] << 32);
    u64 dp    = (u64)h32[4] | ((u64)h32[5] << 32);
    if (hbase != pb_lo || blk + (u64)h32[6] != fn_va) return;
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return;
    u32 nmag = 0u, nver = 0u;
    if (!pb_rd(dp + NATV_BUS_DATA_OFF, &nmag, 4) || !pb_rd(dp + NATV_BUS_DATA_OFF + 4ULL, &nver, 4)) return;
    if (nmag != NATV_MAGIC || nver != NATV_VERSION) return;
    volatile struct natv_bus *nb = (volatile struct natv_bus *)(dp + (u64)NATV_BUS_DATA_OFF);
    (void)natv_clear_card(nb, src_id);
    (void)natv_clear_pill(nb, src_id);
}

static void stop_ghost_worker_cleanly(void) {
    clear_natv_on_l38(NATV_SRC_GHOST);
    if (!pb_block_at) return;
    u64 data_at = 0;
    if (!pb_rd(pb_block_at + 16ULL, &data_at, 8) || data_at < 0x10000ULL) return;
    u32 zero = 0u, one = 1u;
    (void)pb_wr(data_at + STATE_OFF_MODE, &zero, 4);
    (void)pb_wr(data_at + STATE_OFF_READY_SEQ, &zero, 4);
    (void)pb_wr(data_at + STATE_OFF_SHUTDOWN, &one, 4);
    for (u32 i = 0u; i < 60u; i++) {
        u32 wst = 0u, ml = 0u;
        int ok1 = pb_rd(data_at + STATE_OFF_WORKER_STATE, &wst, 4);
        int ok2 = pb_rd(data_at + STATE_OFF_MMAP_LIVE, &ml, 4);
        if (ok1 && ok2 && wst == 0u && ml == 0u) break;
        sys_sleep_ms(20u);
    }
    sys_sleep_ms(25u);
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
static void l36_emit_relptr(u32 va, int st, u64 got) {
    puts_("  relptr "); pb_x(va); puts_(" ");
    if (st == PB_UNREAD) { puts_("!! not readable\n"); return; }
    pb_x(got);
    puts_(st == PB_STOCK ? " STOCK\n" : st == PB_TARGET ? " TARGET\n" : " OTHER\n");
}
#endif

#if LEVEL == 36
static void l36_emit_tree(u32 va, int key, int st, u64 nd, int val) {
    puts_("  tree "); pb_x(va); puts_(" key "); putnum(key);
    if (st == PB_UNREAD) { puts_(" !! not found\n"); return; }
    puts_(" node "); pb_x(nd); puts_(" value "); putnum(val);
    puts_(st == PB_STOCK ? " STOCK\n" : st == PB_TARGET ? " TARGET\n" : " OTHER\n");
}
#endif

#if LEVEL == 36
static int pb_check_site(u64 at, const struct pb_site *s, int is_ds, u8 got[16],
                         u64 *n_stock, u64 *n_target, u64 *n_rt, u64 *n_file,
                         u32 *bad_at, int *bad_kind, int *bad) {
    const char *tag = is_ds ? "data" : "seg0";
    if (!pb_rd(at, got, s->len)) {
        l36_emit_site(tag, s->off, s->len, s->kind, PB_UNREAD, 0);
        if (!*bad) { *bad_at = s->off; *bad_kind = 1; }
        *bad = 1;
        return PB_UNREAD;
    }
    if (s->kind == 0) {
        if (pb_eq(got, s->stock, s->len)) {
            l36_emit_site(tag, s->off, s->len, s->kind, PB_STOCK, got);
            return PB_STOCK;
        }
        l36_emit_site(tag, s->off, s->len, s->kind, PB_OTHER, got);
        if (!*bad) { *bad_at = s->off; *bad_kind = 2; }
        *bad = 1;
        return PB_OTHER;
    }
    if (s->kind == 2) {
        if (pb_eq(got, s->stock, s->len)) {
            l36_emit_site(tag, s->off, s->len, s->kind, PB_STOCK, got);
            (*n_file)++;
            return PB_STOCK;
        }
        if (s->len == 4u && got[3] == 1u) {
            l36_emit_site(tag, s->off, s->len, s->kind, PB_TARGET, got);
            (*n_rt)++;
            return PB_TARGET;
        }
        l36_emit_site(tag, s->off, s->len, s->kind, PB_OTHER, got);
        if (!*bad) { *bad_at = s->off; *bad_kind = 3; }
        *bad = 1;
        return PB_OTHER;
    }
    if (pb_eq(got, s->stock, s->len)) {
        l36_emit_site(tag, s->off, s->len, s->kind, PB_STOCK, got);
        (*n_stock)++;
        return PB_STOCK;
    }
    if (pb_eq(got, s->changed, s->len)) {
        l36_emit_site(tag, s->off, s->len, s->kind, PB_TARGET, got);
        (*n_target)++;
        return PB_TARGET;
    }
    l36_emit_site(tag, s->off, s->len, s->kind, PB_OTHER, got);
    if (!*bad) { *bad_at = s->off; *bad_kind = 3; }
    *bad = 1;
    return PB_OTHER;
}
#else
static int pb_check_site(u64 at, const struct pb_site *s, int is_ds, u8 got[16],
                         u64 *n_stock, u64 *n_target, u64 *n_rt, u64 *n_file,
                         u32 *bad_at, int *bad_kind, int *bad) {
    if (!pb_rd(at, got, s->len)) {
        puts_("  UNREAD "); puts_(is_ds ? "data " : "seg0 "); pb_x(s->off); puts_("\n");
        if (!*bad) { *bad_at = s->off; *bad_kind = 1; }
        *bad = 1;
        return PB_UNREAD;
    }
    if (s->kind == 0) {
        if (pb_eq(got, s->stock, s->len)) return PB_STOCK;
        puts_("  GUARD MISMATCH "); puts_(is_ds ? "data " : "seg0 "); pb_x(s->off);
        puts_(" got="); puthex(got, s->len); puts_("\n");
        if (!*bad) { *bad_at = s->off; *bad_kind = 2; }
        *bad = 1;
        return PB_OTHER;
    }
    if (s->kind == 2) {
        if (pb_eq(got, s->stock, 4)) { (*n_file)++; return PB_STOCK; }
        if (got[3] == 1u) { (*n_rt)++; return PB_TARGET; }
        puts_("  LABEL MISMATCH "); pb_x(s->off); puts_(" got="); puthex(got, 4); puts_("\n");
        if (!*bad) { *bad_at = s->off; *bad_kind = 3; }
        *bad = 1;
        return PB_OTHER;
    }
    if (pb_eq(got, s->stock, s->len))   { (*n_stock)++;  return PB_STOCK; }
    if (pb_eq(got, s->changed, s->len)) { (*n_target)++; return PB_TARGET; }
    puts_("  SITE MISMATCH "); puts_(is_ds ? "data " : "seg0 "); pb_x(s->off);
    puts_(" got="); puthex(got, s->len); puts_("\n");
    if (!*bad) { *bad_at = s->off; *bad_kind = 3; }
    *bad = 1;
    return PB_OTHER;
}
#endif

#if LEVEL == 36
static int pb_check_tree(u64 i) {
    const volatile struct pb_treev *t = &pb_trees[i];
    u64 n = 0;
    int k = 0, v = 0;
    if (!pb_rd(pb_lo + t->va + 0x10u, &n, 8u)) {
        l36_emit_tree(t->va, t->key, PB_UNREAD, 0ULL, 0);
        return PB_UNREAD;
    }
    for (u32 steps = 0u; n && steps < 64u; steps++) {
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
        if (!pb_rd(n + ((t->key < k) ? 0x10u : 0x18u), &n, 8u)) {
            l36_emit_tree(t->va, t->key, PB_UNREAD, 0ULL, 0);
            return PB_UNREAD;
        }
    }
    l36_emit_tree(t->va, t->key, PB_UNREAD, 0ULL, 0);
    return PB_UNREAD;
}
#else
static int pb_check_tree(u64 i) {
    const volatile struct pb_treev *t = &pb_trees[i];
    u64 n = 0;
    int k = 0, v = 0;
    if (!pb_rd(pb_lo + t->va + 0x10u, &n, 8u)) return PB_UNREAD;
    for (u32 steps = 0u; n && steps < 64u; steps++) {
        if (!pb_rd(n + 0x20u, &k, 4u)) return PB_UNREAD;
        if (k == t->key) {
            if (!pb_rd(n + 0x24u, &v, 4u)) return PB_UNREAD;
            pb_node[i] = n;
            return (v == t->old) ? PB_STOCK : (v == t->new) ? PB_TARGET : PB_OTHER;
        }
        if (!pb_rd(n + ((t->key < k) ? 0x10u : 0x18u), &n, 8u)) return PB_UNREAD;
    }
    return PB_UNREAD;
}
#endif

static void pb_run(void) {
    const u64 n_s0 = PB_N_S0, n_ds = PB_N_DS, n_p = PB_N_PTR, n_rp = PB_N_RELPTR, n_t = PB_N_TREE;
    static u8 st_s0[PB_MAX], st_ds[PB_MAX], st_p[PB_MAX], st_rp[PB_MAX], st_t[PB_MAX];
    static u8 pb_got_ds[PB_MAX][16];
    u64 n_stock = 0, n_target = 0, n_runtime = 0, n_file = 0, p_stock = 0;
    (void)p_stock;
    int bad = 0, bad_kind = 0;
    u32 bad_at = 0;

    for (u64 i = 0; i < n_s0; i++) {
        u8 got[16];
        st_s0[i] = (u8)pb_check_site(pb_lo + pb_s0[i].off, &pb_s0[i], 0, got,
                                     &n_stock, &n_target, &n_runtime, &n_file,
                                     &bad_at, &bad_kind, &bad);
    }

    for (u64 i = 0; i < n_ds; i++) {
        u64 mlo = 0, mhi = 0, mf = 0;
        char mp[8];
        u64 at = pb_lo + pb_ds[i].off;
        if (!pb_maps_lib("", 0, at, pb_ds[i].len, &mlo, &mhi, &mf, mp) ||
            (mf + (at - mlo)) != (u64)pb_ds_foff[i]) {
#if LEVEL == 36
            l36_emit_site("data", pb_ds[i].off, pb_ds[i].len, pb_ds[i].kind, PB_UNREAD, 0);
#else
            puts_("  DATA MAP MISMATCH @ "); pb_x(pb_ds[i].off); puts_("\n");
#endif
            if (!bad) { bad_at = pb_ds[i].off; bad_kind = 8; }
            st_ds[i] = PB_UNREAD; bad = 1;
            continue;
        }
        st_ds[i] = (u8)pb_check_site(at, &pb_ds[i], 1, pb_got_ds[i],
                                     &n_stock, &n_target, &n_runtime, &n_file,
                                     &bad_at, &bad_kind, &bad);
    }

#if LEVEL == 36
    for (u64 i = 0; i < n_rp; i++) {
        u64 mlo = 0, mhi = 0, mf = 0, got = 0;
        char mp[8];
        u64 at = pb_lo + (u64)clab_rel_ptrs[i].va;
        u64 exp_old = clab_rel_ptrs[i].old_rel ? (pb_lo + (u64)clab_rel_ptrs[i].old_rel) : 0ULL;
        u64 exp_new = clab_rel_ptrs[i].new_rel ? (pb_lo + (u64)clab_rel_ptrs[i].new_rel) : 0ULL;
        if (!pb_maps_lib("", 0, at, 8, &mlo, &mhi, &mf, mp) ||
            (mf + (at - mlo)) != (u64)clab_rel_ptrs[i].foff || !pb_rd(at, &got, 8)) {
            l36_emit_relptr(clab_rel_ptrs[i].va, PB_UNREAD, 0ULL);
            if (!bad) { bad_at = clab_rel_ptrs[i].va; bad_kind = 6; }
            st_rp[i] = PB_UNREAD; bad = 1;
            continue;
        }
        if (got == exp_old) {
            l36_emit_relptr(clab_rel_ptrs[i].va, PB_STOCK, got);
            st_rp[i] = PB_STOCK; n_stock++;
        } else if (got == exp_new) {
            l36_emit_relptr(clab_rel_ptrs[i].va, PB_TARGET, got);
            st_rp[i] = PB_TARGET; n_target++;
        } else {
            l36_emit_relptr(clab_rel_ptrs[i].va, PB_OTHER, got);
            if (!bad) { bad_at = clab_rel_ptrs[i].va; bad_kind = 6; }
            st_rp[i] = PB_OTHER; bad = 1;
        }
    }
#else
    for (u64 i = 0; i < n_rp; i++) {
        u64 mlo = 0, mhi = 0, mf = 0, got = 0;
        char mp[8];
        u64 at = pb_lo + (u64)clab_rel_ptrs[i].va;
        u64 exp_old = clab_rel_ptrs[i].old_rel ? (pb_lo + (u64)clab_rel_ptrs[i].old_rel) : 0ULL;
        u64 exp_new = clab_rel_ptrs[i].new_rel ? (pb_lo + (u64)clab_rel_ptrs[i].new_rel) : 0ULL;
        if (!pb_maps_lib("", 0, at, 8, &mlo, &mhi, &mf, mp) ||
            (mf + (at - mlo)) != (u64)clab_rel_ptrs[i].foff || !pb_rd(at, &got, 8)) {
            puts_("  RELPTR UNREAD @ "); pb_x(clab_rel_ptrs[i].va); puts_("\n");
            if (!bad) { bad_at = clab_rel_ptrs[i].va; bad_kind = 6; }
            st_rp[i] = PB_UNREAD; bad = 1;
            continue;
        }
        if (got == exp_old)      { st_rp[i] = PB_STOCK;  n_stock++; }
        else if (got == exp_new) { st_rp[i] = PB_TARGET; n_target++; }
        else {
            puts_("  RELPTR MISMATCH @ "); pb_x(clab_rel_ptrs[i].va); puts_(" got="); pb_x(got); puts_("\n");
            if (!bad) { bad_at = clab_rel_ptrs[i].va; bad_kind = 6; }
            st_rp[i] = PB_OTHER; bad = 1;
        }
    }
#endif

#if LEVEL == 36
    for (u64 i = 0; i < n_p; i++) {
        u64 mlo = 0, mhi = 0, mf = 0, got = 0;
        char mp[8];
        u64 at = pb_lo + (u64)pb_ptr[i].va;
        u64 exp_stock = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        u32 noff = pb_ptr[i].new_off;
        if (!pb_maps_lib("", 0, at, 8, &mlo, &mhi, &mf, mp) ||
            (mf + (at - mlo)) != (u64)pb_ptr[i].foff || !pb_rd(at, &got, 8)) {
            l36_emit_ptr(pb_ptr[i].va, PB_UNREAD, 0ULL);
            if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 1; }
            st_p[i] = PB_UNREAD; bad = 1;
            continue;
        }
        if (got == exp_stock) {
            l36_emit_ptr(pb_ptr[i].va, PB_STOCK, got);
            st_p[i] = PB_STOCK; n_stock++; p_stock++;
        } else if (got > (u64)noff && pb_is_our_block(got - (u64)noff)) {
            u64 cand = got - (u64)noff;
            if (!pb_block_at) pb_block_at = cand;
            if (cand == pb_block_at) {
                l36_emit_ptr(pb_ptr[i].va, PB_TARGET, got);
                st_p[i] = PB_TARGET; n_target++;
            } else {
                l36_emit_ptr(pb_ptr[i].va, PB_OTHER, got);
                if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 4; }
                st_p[i] = PB_OTHER; bad = 1;
            }
        } else {
            l36_emit_ptr(pb_ptr[i].va, PB_OTHER, got);
            if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 5; }
            st_p[i] = PB_OTHER; bad = 1;
        }
    }
#else
    for (u64 i = 0; i < n_p; i++) {
        u64 mlo = 0, mhi = 0, mf = 0, got = 0;
        char mp[8];
        u64 at = pb_lo + (u64)pb_ptr[i].va;
        u64 exp_stock = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        u32 noff = pb_ptr[i].new_off;
        if (!pb_maps_lib("", 0, at, 8, &mlo, &mhi, &mf, mp) ||
            (mf + (at - mlo)) != (u64)pb_ptr[i].foff || !pb_rd(at, &got, 8)) {
            puts_("  PTR UNREAD @ "); pb_x(pb_ptr[i].va); puts_("\n");
            if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 1; }
            st_p[i] = PB_UNREAD; bad = 1;
            continue;
        }
        if (got == exp_stock) {
            st_p[i] = PB_STOCK; n_stock++; p_stock++;
        } else if (got > (u64)noff && pb_is_our_block(got - (u64)noff)) {
            u64 cand = got - (u64)noff;
            if (!pb_block_at) pb_block_at = cand;
            if (cand == pb_block_at) {
                st_p[i] = PB_TARGET; n_target++;
            } else {
                puts_("  PTR BLOCK MISMATCH @ "); pb_x(pb_ptr[i].va); puts_("\n");
                if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 4; }
                st_p[i] = PB_OTHER; bad = 1;
            }
        } else {
            puts_("  PTR MISMATCH @ "); pb_x(pb_ptr[i].va); puts_(" got="); pb_x(got); puts_("\n");
            if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 5; }
            st_p[i] = PB_OTHER; bad = 1;
        }
    }
#endif

    for (u64 i = 0; i < n_t; i++) {
        pb_node[i] = 0ULL;
        int st = pb_check_tree(i);
        st_t[i] = (u8)st;
        if (st == PB_STOCK)       n_stock++;
        else if (st == PB_TARGET) n_target++;
        else {
#if LEVEL != 36
            puts_("  TREE MISMATCH key="); putnum(pb_trees[i].key); puts_("\n");
#endif
            if (!bad) { bad_at = pb_trees[i].va; bad_kind = 7; }
            bad = 1;
        }
    }

    if (pb_block_at) {
        u64 data_at = 0;
        u32 dw[20];
        for (u32 i = 0; i < 20u; i++) dw[i] = 0u;
        puts_("block in place at "); pb_x(pb_block_at);
        if (pb_rd(pb_block_at + 16ULL, &data_at, 8) && pb_rd(data_at, dw, sizeof(dw))) {
            puts_(" data="); pb_x(data_at);
            puts_(" staged="); putnum(dw[0]); puts_(" gets="); putnum(dw[1]);
            puts_(" commits="); putnum(dw[2]); puts_(" last="); putnum(dw[3]);
            puts_(" label="); putnum(dw[4]); puts_(" lid="); pb_x(dw[5]);
            puts_("\n  ghost_overlay: mode="); putnum(dw[9]);
            puts_(" ref_lock="); putnum(dw[13]); puts_(" ref_seq="); putnum(dw[14]);
            puts_(" cap="); putnum(dw[15]); puts_(" blit="); putnum(dw[16]);
            puts_(" yield="); putnum(dw[17]); puts_(" mmap_live="); putnum(dw[18]);
            puts_(" defer="); putnum(dw[19]);
        }
        puts_("\n");
    } else {
        puts_("no block in place\n");
    }

    puts_("sites: "); putnum((i64)n_stock); puts_(" stock, "); putnum((i64)n_target); puts_(" target");
    if (n_runtime + n_file) {
        puts_("; label slots: "); putnum((i64)n_runtime); puts_(" runtime text, "); putnum((i64)n_file); puts_(" the file's");
    }
    puts_(bad ? "; something is neither (see the lines above)\n" : "\n");

#if LEVEL == 36
    if (bad) { puts_("== level 36 verdict: NOT READY: kind="); putnum(bad_kind); puts_(" at="); pb_x(bad_at); puts_("\n"); }
    else if (!n_target && !n_runtime) puts_("== level 36 verdict: READY: every guard is as in the file and every site holds the stock bytes\n");
    else if (!n_stock) puts_("== level 36 verdict: APPLIED: every site holds the design's bytes\n");
    else puts_("== level 36 verdict: PARTLY APPLIED: some sites hold the stock bytes, some the design's\n");
#else
    if (bad) { puts_("!! refused: bad kind="); putnum(bad_kind); puts_(" at="); pb_x(bad_at); puts_("; nothing is written\n"); return; }
#if LEVEL == 37
    if (!n_stock) { puts_("NOTHING TO DO: every site already holds the target bytes (apply)\n"); return; }
#else
    if (!n_target && !n_runtime) { puts_("NOTHING TO DO: every site already holds the target bytes (put back)\n"); return; }
#endif
    puts_("checks passed: every guard is as in the file, every site holds one of the two sets of bytes\n");
    static u8 done_ds[PB_MAX], done_p[PB_MAX], done_rp[PB_MAX], done_t[PB_MAX];
    for (u64 i = 0; i < PB_MAX; i++) { done_ds[i] = 0; done_p[i] = 0; done_rp[i] = 0; done_t[i] = 0; }
    int failed = 0;

#if LEVEL == 37
    if (!failed && p_stock && !pb_block_at) failed = !pb_make_block();
    /* 1. Rebind 3 dead-sibling RB-tree aliases -> grp 665 first */
    for (u64 i = 0; i < n_t && !failed; i++) {
        if (st_t[i] == PB_STOCK) {
            int nv = pb_trees[i].new;
            done_t[i] = 1;
            failed = !pb_put("tree ", pb_trees[i].va, pb_node[i] + 0x24ULL, &nv, 4u, 0);
        }
    }
    /* 2. Patch pb_block callback pointers */
    for (u64 i = 0; i < n_p && !failed; i++) {
        if (st_p[i] == PB_STOCK) {
            u64 v = pb_block_at + (u64)pb_ptr[i].new_off;
            done_p[i] = 1;
            failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + (u64)pb_ptr[i].va, &v, 8u, 0);
        }
    }
    /* 3. Repoint LEAF_VA + 0x58 -> 7 contiguous dead rows (0x05A8B0A8) */
    for (u64 i = 0; i < n_rp && !failed; i++) {
        if (st_rp[i] == PB_STOCK) {
            u64 v = clab_rel_ptrs[i].new_rel ? (pb_lo + (u64)clab_rel_ptrs[i].new_rel) : 0ULL;
            done_rp[i] = 1;
            failed = !pb_put("relptr ", clab_rel_ptrs[i].va, pb_lo + (u64)clab_rel_ptrs[i].va, &v, 8u, 0);
        }
    }
    /* 4. Patch row sites & activate leaf (nrows 4->7, en9 0->1 STRICTLY LAST!) */
    for (u64 i = 0; i < n_ds && !failed; i++) {
        if (pb_ds[i].kind == 1 && st_ds[i] == PB_STOCK) {
            done_ds[i] = 1;
            failed = !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].changed, pb_ds[i].len, 0);
        }
    }
    if (!failed) { puts_("DONE: every site holds the target bytes (apply)\n"); return; }
#else
    stop_ghost_worker_cleanly();
    /* Reverse order: deactivate leaf (en9 1->0, nrows 7->4) & restore rows/labels FIRST! */
    for (u64 k = 0; k < n_ds && !failed; k++) {
        u64 i = n_ds - 1u - k;
        if (pb_ds[i].kind && st_ds[i] == PB_TARGET) {
            done_ds[i] = 1;
            failed = !pb_put(pb_ds[i].kind == 2 ? "data label " : "data site ",
                             pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 0);
        }
    }
    for (u64 k = 0; k < n_rp && !failed; k++) {
        u64 i = n_rp - 1u - k;
        if (st_rp[i] == PB_TARGET) {
            u64 v = clab_rel_ptrs[i].old_rel ? (pb_lo + (u64)clab_rel_ptrs[i].old_rel) : 0ULL;
            done_rp[i] = 1;
            failed = !pb_put("relptr ", clab_rel_ptrs[i].va, pb_lo + (u64)clab_rel_ptrs[i].va, &v, 8u, 0);
        }
    }
    for (u64 k = 0; k < n_p && !failed; k++) {
        u64 i = n_p - 1u - k;
        u64 v = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        if (st_p[i] == PB_TARGET) {
            done_p[i] = 1;
            failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + (u64)pb_ptr[i].va, &v, 8u, 0);
        }
    }
    for (u64 k = 0; k < n_t && !failed; k++) {
        u64 i = n_t - 1u - k;
        if (st_t[i] == PB_TARGET) {
            int ov = pb_trees[i].old;
            done_t[i] = 1;
            failed = !pb_put("tree ", pb_trees[i].va, pb_node[i] + 0x24ULL, &ov, 4u, 0);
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
    for (u64 k = 0; k < n_rp; k++) {
        u64 i = n_rp - 1u - k;
        u64 v = clab_rel_ptrs[i].old_rel ? (pb_lo + (u64)clab_rel_ptrs[i].old_rel) : 0ULL;
        if (done_rp[i]) undo_bad |= !pb_put("relptr ", clab_rel_ptrs[i].va, pb_lo + (u64)clab_rel_ptrs[i].va, &v, 8u, 1);
    }
    for (u64 k = 0; k < n_p; k++) {
        u64 i = n_p - 1u - k;
        u64 v = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + (u64)pb_ptr[i].va, &v, 8u, 1);
    }
    for (u64 k = 0; k < n_t; k++) {
        u64 i = n_t - 1u - k;
        int ov = pb_trees[i].old;
        if (done_t[i]) undo_bad |= !pb_put("tree ", pb_trees[i].va, pb_node[i] + 0x24ULL, &ov, 4u, 1);
    }
#else
    for (u64 i = 0; i < n_t; i++) {
        int nv = pb_trees[i].new;
        if (done_t[i]) undo_bad |= !pb_put("tree ", pb_trees[i].va, pb_node[i] + 0x24ULL, &nv, 4u, 1);
    }
    for (u64 i = 0; i < n_p; i++) {
        u64 v = pb_block_at + (u64)pb_ptr[i].new_off;
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + (u64)pb_ptr[i].va, &v, 8u, 1);
    }
    for (u64 i = 0; i < n_rp; i++) {
        u64 v = clab_rel_ptrs[i].new_rel ? (pb_lo + (u64)clab_rel_ptrs[i].new_rel) : 0ULL;
        if (done_rp[i]) undo_bad |= !pb_put("relptr ", clab_rel_ptrs[i].va, pb_lo + (u64)clab_rel_ptrs[i].va, &v, 8u, 1);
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
static void ghost_overlay_loader_ctor(void) {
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
