/*
 * scope_osd_loader.c — Standalone Freestanding Level 36/37/38 Loader for scope_osd_c2_v1
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 im.elf (euid 0)
 *
 * Implements the exact CT6 readcheck.c Level 36/37/38 output contract while adding:
 *   - 1.5 MB anonymous RW state_mem (double-buffered scope render surfaces + telemetry + DMYL)
 *   - Dual-library support: appFw.so (menu leaf/rows/RB-trees/Custom Key) + libObj.so (ops[+0x20]/[+0xc8])
 *   - Wave 54 Packed L37 site tables (`-DPB_PK_H=...`: pb_s0_pk/pb_ds_pk/10B pb_ptr/12B pb_treev),
 *     keeping `pb_block` 100% uncompressed verbatim with AArch64 dc cvau / ic ivau cache sync!
 *   - Header-authenticated L36/L38 block discovery (`magic=='SCOP'`, `version==2`, bases match) so
 *     `--gc-sections` drops `pb_block` from L36 & L38 while keeping full L36 telemetry verbatim!
 *   - Strict Level 36 compile-time read-only guarantee (ZERO pwrite64 syscalls when LEVEL == 36!)
 *   - Graceful Level 38 worker shutdown + 2-FB clean OSD wipe + grace delay BEFORE restoring libObj/appFw!
 *   - Atomic reverse-order rollback on any write failure; leaves code_mem/state_mem mapped on Level 38!
 */

#ifndef LEVEL
#error "LEVEL must be 36 (check), 37 (apply), or 38 (put back)"
#endif
#if LEVEL < 36 || LEVEL > 38
#error "LEVEL must be 36, 37, or 38"
#endif
#if !defined(PB_H) && !defined(PB_PK_H)
#error "define -DPB_H or -DPB_PK_H pointing to expected_pb_scope_osd_c2_v1[_pk].h"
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
#include PB_PK_H
#else
struct pb_ptr   { u32 va, foff, old_target, new_off; };
struct pb_treev { u32 va; int key, old, new; };
#define PB_PTR_FOFF(p) ((u64)(p)->foff)
#include PB_H
#endif

#ifndef PB_MAX
#define PB_MAX 96
#endif
_Static_assert(PB_N_S0 >= 1 && PB_N_S0 <= PB_MAX && PB_N_DS <= PB_MAX && PB_N_PTR <= PB_MAX && PB_N_TREE <= PB_MAX, "pb table sizes");
_Static_assert(PB_BLOCK_BYTES >= 80, "scope block header");

#define RESULT_PATH      "/tmp_wbshd/readcheck_result.txt"
#define STATE_MEM_BYTES  0x180000ULL /* 1.5 MB RW double-buffered 640px scope state */
#define SCOPE_MAGIC_U32  0x504F4353u /* 'SCOP' */
#define SCOPE_VER_U32    2u

#define LIBOBJ_OPS_PTR_OFF     0x002EC900ULL
#define LIBOBJ_FBRM_PTR_OFF    0x002EBDE0ULL
#define LIBOBJ_GFXENG_INST_OFF 0x00173A50ULL
#define LIBOBJ_DRAIN_WGT_OFF   0x00173D6CULL
#define LIBOBJ_IS_DIRTY_OFF    0x00159C28ULL
#define LIBOBJ_PRESWAP_OFF     0x00159D80ULL
#define LIBOBJ_GPERM_OFF       0x001074C8ULL
#define LIBOBJ_BMP_MAGIC       0x00ABCDEFu

#define STATE_OFF_MODE         0x18ULL
#define STATE_OFF_SHUTDOWN     0x1CULL
#define STATE_OFF_WORKER_STATE 0x20ULL
#define STATE_OFF_CLEAR_TICKS  0x24ULL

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
static i64 sys_close(int fd) { return sc(NR_close, fd, 0, 0, 0, 0, 0); }
static i64 sys_read(int fd, void *b, u64 n) { return sc(NR_read, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_write(int fd, const void *b, u64 n) { return sc(NR_write, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_geteuid(void) { return sc(NR_geteuid, 0, 0, 0, 0, 0, 0); }
#if LEVEL == 37
static i64 sys_munmap(void *p, u64 n) { return sc(NR_munmap, (i64)p, (i64)n, 0, 0, 0, 0); }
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

__attribute__((noinline)) static void puts_(const char *s) {
    u64 n = 0;
    while (s[n]) n++;
    out_raw(s, n);
}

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
static u64 lo_libobj = 0, hi_libobj = 0;
static u64 lo_sencore = 0, hi_sencore = 0;
static u64 pb_block_at = 0;
static u64 libobj_ops_ptr = 0;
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

#ifdef PB_PK_H
/* Compact packed site stream: <u32 off, u8 ((kind << 5) | len), u8 stock[len], (if kind==1: u8 changed[len])> */
static const u8 *pb_unpack_site(const u8 *p, struct pb_site *e) {
    e->off = (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
    u8 meta = p[4];
    e->len  = (u8)(meta & 0x1fu);
    e->kind = (u8)(meta >> 5);
    p += 5;
    for (u8 k = 0; k < e->len; k++) e->stock[k] = *p++;
    if (e->kind == 1) {
        for (u8 k = 0; k < e->len; k++) e->changed[k] = *p++;
    } else {
        for (u8 k = 0; k < e->len; k++) e->changed[k] = e->stock[k];
    }
    return p;
}
#endif

static int pb_site_chk(const char *tag, const struct pb_site *e, int mapped, u8 *got) {
    int st;
    if (!mapped || e->len > 16 || !pb_rd(pb_lo + e->off, got, e->len)) {
        puts_("  "); puts_(tag); puts_(" "); pb_x(e->off);
        puts_(!mapped ? " !! unmapped\n" : " !! unreadable\n");
        return PB_UNREAD;
    }
    if (e->kind == 2) {
        st = pb_eq(got, e->stock, e->len) ? PB_STOCK : (e->len == 4 && got[3] == 1) ? PB_TARGET : PB_OTHER;
    } else {
        st = pb_eq(got, e->stock, e->len) ? PB_STOCK : (e->kind && pb_eq(got, e->changed, e->len)) ? PB_TARGET : PB_OTHER;
    }
#if LEVEL == 36
    puts_("  "); puts_(tag); puts_(e->kind == 2 ? " label " : e->kind ? " site " : " guard ");
    pb_x(e->off); puts_(" "); putnum(e->len);
    puts_(st == PB_STOCK ? (e->kind == 2 ? " FILE " : e->kind ? " STOCK " : " SAME ") :
          st == PB_TARGET ? (e->kind == 2 ? " RUNTIME " : " TARGET ") :
          e->kind ? " OTHER " : " DIFFERS ");
    puthex(got, e->len); puts_("\n");
#else
    if (st >= PB_OTHER) {
        puts_("  "); puts_(tag); puts_(" "); pb_x(e->off);
        puts_(e->kind ? " OTHER " : " DIFFERS ");
        puthex(got, e->len); puts_("\n");
    }
#endif
    return st;
}

#if LEVEL == 37
/* Level 37: Full byte-for-byte verification against verbatim pb_block + 4 header pointers [8..40). */
__attribute__((noinline)) static int pb_block_ok(u64 b) {
    static u8 got[256];
    u64 words[4] = { 0, 0, 0, 0 };
    u64 nb = PB_BLOCK_BYTES;
    u32 w = 0;
    if (!b || (b & 0xfffULL) || nb < 80u) return 0;
    for (u64 o = 0; o < nb; o += sizeof got) {
        u64 n = (nb - o < sizeof got) ? (nb - o) : sizeof got;
        if (!pb_rd(b + o, got, n)) return 0;
        for (u64 i = 0; i < n; i++) {
            u64 idx = o + i;
            if ((idx < 8u || idx >= 40u) && got[i] != pb_block[idx]) return 0;
        }
    }
    if (!pb_rd(b + 8u, words, 32u)) return 0;
    if (words[0] != pb_lo || words[2] != lo_libobj || words[3] != lo_sencore) return 0;
    if (!pb_rd(words[1], &w, 4u)) return 0;
    return 1;
}
#else
/* Levels 36 & 38: Header-authenticated block discovery (drops 47 KB pb_block via --gc-sections!). */
__attribute__((noinline)) static int pb_block_ok(u64 b) {
    u32 mv[2] = { 0, 0 };
    u64 words[4] = { 0, 0, 0, 0 };
    u32 w = 0;
    if (b < 0x10000ULL || (b & 0xfffULL)) return 0;
    if (!pb_rd(b, mv, 8u) || mv[0] != SCOPE_MAGIC_U32 || mv[1] != SCOPE_VER_U32) return 0;
    if (!pb_rd(b + 8u, words, 32u)) return 0;
    if (words[0] != pb_lo || words[2] != lo_libobj || words[3] != lo_sencore) return 0;
    if (words[1] < 0x10000ULL || (words[1] & 0xfffULL) || !pb_rd(words[1], &w, 4u)) return 0;
    return 1;
}
#endif

static int pb_ptr_state(const struct pb_ptr *p) {
    u64 v = 0;
    if (!pb_mapped(p->va, 8u, PB_PTR_FOFF(p))) {
        puts_("  ptr "); pb_x(p->va); puts_(" !! unmapped\n");
        return PB_UNREAD;
    }
    if (!pb_rd(pb_lo + p->va, &v, 8u)) {
        puts_("  ptr "); pb_x(p->va); puts_(" !! unreadable\n");
        return PB_UNREAD;
    }
    u64 stock_v = p->old_target ? (pb_lo + (u64)p->old_target) : 0ULL;
    int st;
    if (v == stock_v) {
        st = PB_STOCK;
    } else {
        u64 b = v - (u64)p->new_off;
        if (pb_block_at ? (b == pb_block_at) : pb_block_ok(b)) {
            pb_block_at = b;
            st = PB_TARGET;
        } else {
            st = PB_OTHER;
        }
    }
#if LEVEL == 36
    puts_("  ptr "); pb_x(p->va); puts_(" "); pb_x(v);
    puts_(st == PB_STOCK ? " STOCK\n" : st == PB_TARGET ? " TARGET (the block)\n" : " OTHER\n");
#else
    if (st >= PB_OTHER) { puts_("  ptr "); pb_x(p->va); puts_(" "); pb_x(v); puts_(" OTHER\n"); }
#endif
    return st;
}

static int pb_libobj_hook_state(const char *tag, u64 slot_addr, u64 stock_fn, u32 block_off) {
    u64 v = 0;
    if (!pb_rd(slot_addr, &v, 8u)) {
        puts_("  libObj "); puts_(tag); puts_(" !! unreadable\n");
        return PB_UNREAD;
    }
    int st;
    if (v == stock_fn) {
        st = PB_STOCK;
    } else {
        u64 b = v - (u64)block_off;
        if (pb_block_at ? (b == pb_block_at) : pb_block_ok(b)) {
            pb_block_at = b;
            st = PB_TARGET;
        } else {
            st = PB_OTHER;
        }
    }
#if LEVEL == 36
    puts_("  libObj "); puts_(tag); puts_(" "); pb_x(slot_addr); puts_(" "); pb_x(v);
    puts_(st == PB_STOCK ? " STOCK\n" : st == PB_TARGET ? " TARGET (the block)\n" : " OTHER\n");
#else
    if (st >= PB_OTHER) { puts_("  libObj "); puts_(tag); puts_(" "); pb_x(v); puts_(" OTHER\n"); }
#endif
    return st;
}

static int pb_tree(u64 i) {
    const volatile struct pb_treev *t = &pb_trees[i];
    u64 n = 0;
    int k = 0, v = 0;
    if (!pb_rd(pb_lo + t->va + 0x10u, &n, 8u)) {
        puts_("  tree "); pb_x(t->va); puts_(" !! container unreadable\n");
        return PB_UNREAD;
    }
    for (u32 steps = 0; n && steps < 64u; steps++) {
        if (!pb_rd(n + 0x20u, &k, 4u)) { puts_("  tree !! node unreadable\n"); return PB_UNREAD; }
        if (k == t->key) {
            if (!pb_rd(n + 0x24u, &v, 4u)) { puts_("  tree !! node unreadable\n"); return PB_UNREAD; }
            pb_node[i] = n;
            int st = (v == (int)t->old) ? PB_STOCK : (v == (int)t->new) ? PB_TARGET : PB_OTHER;
#if LEVEL == 36
            puts_("  tree "); pb_x(t->va); puts_(" key "); putnum(t->key);
            puts_(" node "); pb_x(n); puts_(" value "); putnum(v);
            puts_(st == PB_STOCK ? " STOCK\n" : st == PB_TARGET ? " TARGET\n" : " OTHER\n");
#else
            if (st >= PB_OTHER) {
                puts_("  tree key "); putnum(t->key); puts_(" val "); putnum(v); puts_(" OTHER\n");
            }
#endif
            return st;
        }
        if (!pb_rd(n + ((t->key < k) ? 0x10u : 0x18u), &n, 8u)) { puts_("  tree !! node unreadable\n"); return PB_UNREAD; }
    }
    puts_("  tree key "); putnum(t->key); puts_(" !! not found\n");
    return PB_UNREAD;
}

static int chk_libobj_guard(const char *name, u64 off, const u32 *exp, u32 nwords) {
    u32 got[8];
    u64 nbytes = (u64)nwords * 4ULL;
    if (!pb_rd(lo_libobj + off, got, nbytes)) {
        puts_("  libObj guard "); puts_(name); puts_(" !! unreadable\n");
        return 0;
    }
    int same = 1;
    for (u32 i = 0; i < nwords; i++) if (got[i] != exp[i]) { same = 0; break; }
#if LEVEL == 36
    puts_("  libObj guard "); puts_(name); puts_(" "); pb_x(off); puts_(" "); putnum((i64)nbytes);
    puts_(same ? " SAME " : " DIFFERS ");
    puthex((const u8 *)got, nbytes);
    puts_("\n");
#else
    if (!same) { puts_("  libObj guard "); puts_(name); puts_(" DIFFERS\n"); }
#endif
    return same;
}

static int verify_libobj_guards(void) {
    int ok = 1;
    ok &= chk_libobj_guard("is_dirty",  LIBOBJ_IS_DIRTY_OFF,    PB_G_IS_DIRTY,    6u);
    ok &= chk_libobj_guard("preswap",   LIBOBJ_PRESWAP_OFF,     PB_G_PRESWAP,     6u);
    ok &= chk_libobj_guard("gperm",     LIBOBJ_GPERM_OFF,       PB_G_GPERM,       8u);
    ok &= chk_libobj_guard("gfxeng",    LIBOBJ_GFXENG_INST_OFF, PB_G_GFXENG_INST, 4u);
    ok &= chk_libobj_guard("drain_wgt", LIBOBJ_DRAIN_WGT_OFF,   PB_G_DRAIN_WGT,   8u);
    if (!ok) return 0;
    if (!pb_rd(lo_libobj + LIBOBJ_OPS_PTR_OFF, &libobj_ops_ptr, 8u) || libobj_ops_ptr < 0x10000ULL) {
        puts_("  libObj ops_ptr !! unreadable\n");
        return 0;
    }
    puts_("  libObj guards SAME, ops_ptr="); pb_x(libobj_ops_ptr); puts_("\n");
    return 1;
}

#if LEVEL != 36
__attribute__((noinline)) static int pb_put(const char *what, u64 shown, u64 at, const void *bytes, u64 n, int undo) {
    static u8 back[16];
    int ok = n <= sizeof back &&
             ((undo && pb_rd(at, back, n) && pb_eq(back, (const u8 *)bytes, n)) ||
              (pb_wr(at, bytes, n) && pb_rd(at, back, n) && pb_eq(back, (const u8 *)bytes, n)));
    if (!ok) {
        puts_("!! ");
        if (undo) puts_("undo ");
        puts_(what); pb_x(shown);
        puts_(undo ? ": NOT put back\n" : ": write did not hold\n");
    }
    return ok;
}
#endif

#if LEVEL == 37
static void pb_flush_icache(u64 start, u64 len) {
    u64 end = start + len;
    for (u64 p = start & ~63ULL; p < end; p += 64ULL) {
        __asm__ volatile("dc cvau, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
    for (u64 p = start & ~63ULL; p < end; p += 64ULL) {
        __asm__ volatile("ic ivau, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish\nisb" ::: "memory");
}

static int pb_make_block(void) {
    u64 len = (PB_BLOCK_BYTES + 0xfffULL) & ~0xfffULL;
    u64 words[4];
    u32 dmyl_hdr[2] = { 0x444D594Cu /* 'DMYL' */, 1u };
    i64 code = sc(NR_mmap, 0, (i64)len, 5 /* R|X */, 0x22 /* PRIV|ANON */, -1, 0);
    i64 data = sc(NR_mmap, 0, (i64)STATE_MEM_BYTES, 3 /* R|W */, 0x22, -1, 0);
    int code_ok = (u64)code < 0xfffffffffffff000ULL;
    int data_ok = (u64)data < 0xfffffffffffff000ULL;
    if (code_ok && data_ok) {
        words[0] = pb_lo;
        words[1] = (u64)data;
        words[2] = lo_libobj;
        words[3] = lo_sencore;
        if (pb_wr((u64)data + 0x17F080ULL, dmyl_hdr, 8u) &&
            pb_wr((u64)code, pb_block, PB_BLOCK_BYTES) &&
            pb_wr((u64)code + 8u, words, 32u) &&
            pb_block_ok((u64)code)) {
            pb_flush_icache((u64)code, PB_BLOCK_BYTES);
            pb_block_at = (u64)code;
            puts_("block made at "); pb_x((u64)code);
            puts_(" ("); putnum((i64)len);
            puts_(" B), state_mem "); pb_x((u64)data); puts_("\n");
            return 1;
        }
    }
    if (code_ok) sys_munmap((void *)code, len);
    if (data_ok) sys_munmap((void *)data, STATE_MEM_BYTES);
    puts_("!! the block could not be made\n");
    return 0;
}
#endif

#if LEVEL == 38
/* Gracefully stop background worker thread & wipe double-buffered OSD BEFORE unhooking! */
static void stop_scope_worker_cleanly(void) {
    if (!pb_block_at) return;
    u64 dp = 0;
    if (!pb_rd(pb_block_at + 16u, &dp, 8u) || dp < 0x10000ULL) return;
    u32 zero = 0u, one = 1u, two = 2u;
    (void)pb_wr(dp + STATE_OFF_MODE, &zero, 4u);
    (void)pb_wr(dp + STATE_OFF_SHUTDOWN, &one, 4u);
    (void)pb_wr(dp + STATE_OFF_CLEAR_TICKS, &two, 4u);
    __asm__ volatile("dmb ish" ::: "memory");

    u32 ws = 99u;
    u32 waited_ms = 0u;
    for (u32 tick = 0u; tick < 100u; tick++) {
        if (!pb_rd(dp + STATE_OFF_WORKER_STATE, &ws, 4u) || ws == 0u) break;
        sys_sleep_ms(5u);
        waited_ms += 5u;
    }
    puts_("scope teardown: worker_state="); putnum((i64)ws);
    puts_(" waited_ms="); putnum((i64)waited_ms); puts_("\n");
    /* Allow 2 UI ticks to wipe both double-buffered framebuffers cleanly before unhooking! */
    sys_sleep_ms(50u);
}
#endif

static void pb_run(void) {
    static u8 st_s0[PB_MAX], st_ds[PB_MAX], st_p[PB_MAX], st_t[PB_MAX], tmp[16];
#if LEVEL == 38
    static u8 pb_got_ds[PB_MAX][16];
#endif
    u64 n_s0 = PB_N_S0, n_ds = PB_N_DS, n_p = PB_N_PTR, n_t = PB_N_TREE;
    int bad = 0, n_stock = 0, n_target = 0, n_runtime = 0, n_file = 0;

    if (!verify_libobj_guards()) bad = 1;

#ifdef PB_PK_H
    {
        const u8 *pk = pb_s0_pk;
        for (u64 i = 0; i < n_s0; i++) {
            struct pb_site e;
            pk = pb_unpack_site(pk, &e);
            st_s0[i] = (u8)pb_site_chk("seg0", &e, e.off < pb_hi - pb_lo && e.len <= pb_hi - pb_lo - e.off, tmp);
            if (st_s0[i] >= PB_OTHER) bad = 1;
            else if (e.kind == 2) { if (st_s0[i]) n_runtime++; else n_file++; }
            else if (e.kind) { if (st_s0[i]) n_target++; else n_stock++; }
        }
        pk = pb_ds_pk;
        for (u64 i = 0; i < n_ds; i++) {
            struct pb_site e;
            pk = pb_unpack_site(pk, &e);
            st_ds[i] = (u8)pb_site_chk("data", &e, pb_mapped(e.off, e.len, (u64)e.off - PB_RW_DELTA), tmp);
            if (st_ds[i] >= PB_OTHER) bad = 1;
            else if (e.kind == 2) { if (st_ds[i]) n_runtime++; else n_file++; }
            else if (e.kind) { if (st_ds[i]) n_target++; else n_stock++; }
        }
    }
#else
    for (u64 i = 0; i < n_s0; i++) {
        const struct pb_site *e = &pb_s0[i];
        st_s0[i] = (u8)pb_site_chk("seg0", e, e->off < pb_hi - pb_lo && e->len <= pb_hi - pb_lo - e->off, tmp);
        if (st_s0[i] >= PB_OTHER) bad = 1;
        else if (e->kind == 2) { if (st_s0[i]) n_runtime++; else n_file++; }
        else if (e->kind) { if (st_s0[i]) n_target++; else n_stock++; }
    }
    for (u64 i = 0; i < n_ds; i++) {
        u8 *gotp =
#if LEVEL == 38
            pb_got_ds[i];
#else
            tmp;
#endif
        st_ds[i] = (u8)pb_site_chk("data", &pb_ds[i], pb_mapped(pb_ds[i].off, pb_ds[i].len, pb_ds_foff[i]), gotp);
        if (st_ds[i] >= PB_OTHER) bad = 1;
        else if (pb_ds[i].kind == 2) { if (st_ds[i]) n_runtime++; else n_file++; }
        else if (pb_ds[i].kind) { if (st_ds[i]) n_target++; else n_stock++; }
    }
#endif

    int p_stock = 0;
    for (u64 i = 0; i < n_p; i++) {
        st_p[i] = (u8)pb_ptr_state(&pb_ptr[i]);
        if (st_p[i] >= PB_OTHER) bad = 1;
        else if (st_p[i]) n_target++;
        else { n_stock++; p_stock++; }
    }
    for (u64 i = 0; i < n_t; i++) {
        st_t[i] = (u8)pb_tree(i);
        if (st_t[i] >= PB_OTHER) bad = 1;
        else if (st_t[i]) n_target++;
        else n_stock++;
    }

    int st_h_dirty = PB_UNREAD, st_h_swap = PB_UNREAD;
    if (libobj_ops_ptr >= 0x10000ULL) {
        st_h_dirty = pb_libobj_hook_state("ops[+0x20] is_dirty", libobj_ops_ptr + 0x20ULL,
                                          lo_libobj + LIBOBJ_IS_DIRTY_OFF, PB_OFF_IS_DIRTY);
        st_h_swap  = pb_libobj_hook_state("ops[+0xc8] preswap ", libobj_ops_ptr + 0xC8ULL,
                                          lo_libobj + LIBOBJ_PRESWAP_OFF,  PB_OFF_PRESWAP);
    }
    if (st_h_dirty >= PB_OTHER) bad = 1;
    else if (st_h_dirty) n_target++;
    else { n_stock++; p_stock++; }
    if (st_h_swap >= PB_OTHER) bad = 1;
    else if (st_h_swap) n_target++;
    else { n_stock++; p_stock++; }
    (void)p_stock;

    if (pb_block_at) {
        puts_("block in place at "); pb_x(pb_block_at);
#if LEVEL == 36
        u64 dp = 0;
        u32 dw[64];
        if (pb_rd(pb_block_at + 16u, &dp, 8u) && pb_rd(dp, dw, sizeof dw)) {
            puts_(", state_mem "); pb_x(dp);
            puts_(": staged "); putnum(dw[0]); puts_(" gets "); putnum(dw[1]);
            puts_(" commits "); putnum(dw[2]); puts_(" last "); putnum(dw[3]);
            puts_(" label "); putnum(dw[4]); puts_(" id "); pb_x(dw[5]);
            puts_("\n  scope telemetry: mode="); putnum(dw[6]);
            puts_(" shut="); putnum(dw[7]);
            puts_(" worker="); putnum(dw[8]);
            puts_(" clr="); putnum(dw[9]);
            puts_(" rseq="); putnum(dw[10]);
            puts_(" dseq="); putnum(dw[11]);
            puts_(" drawn="); putnum(dw[12]);
            puts_(" dmode="); putnum(dw[13]);
            puts_(" fidx="); putnum(dw[14]);
            puts_(" fmode="); putnum(dw[15]);
            puts_(" fwh="); putnum(dw[16]); puts_("x"); putnum(dw[17]);
            puts_(" uird="); putnum(dw[18]);
            puts_(" err="); putnum(dw[19]);
            puts_(" stage="); putnum(dw[39]);
            puts_("\n  scope worker: cap="); putnum(dw[20]);
            puts_(" blit="); putnum(dw[21]);
            puts_(" dma_err="); putnum(dw[22]);
            puts_(" dcd_ref="); putnum(dw[23]);
            puts_(" vph="); putnum(dw[24]); puts_("x"); putnum(dw[25]);
            puts_(" wl="); putnum(dw[26]); puts_(" dcd="); putnum(dw[27]);
            puts_(" stride="); putnum(dw[28]); puts_(" lock="); putnum(dw[29]);
            puts_(" sw="); putnum(dw[30]); puts_(" swl="); putnum(dw[31]);
            puts_(" sid="); pb_x(dw[32]); puts_(" sm="); putnum(dw[33]);
            puts_(" spawns="); putnum(dw[34]); puts_(" exits="); putnum(dw[35]);
            puts_(" dmm_ok="); putnum(dw[36]); puts_(" dmm_fail="); putnum(dw[37]);
            puts_(" cd="); putnum(dw[38]);
            puts_("\n  scope diag: dirty_n="); putnum(dw[40]);
            puts_(" swap_n="); putnum(dw[41]);
            puts_(" inact_n="); putnum(dw[42]);
            puts_(" rseq0_n="); putnum(dw[43]);
            puts_(" ob_fail="); putnum(dw[44]);
            puts_(" ob_fmt="); putnum(dw[45]);
            puts_(" ob_wh="); putnum(dw[46] >> 16); puts_("x"); putnum(dw[46] & 0xffffu);
            puts_(" vph_st="); putnum(dw[47]);
            puts_(" vph_phys="); pb_x(((u64)dw[48] << 32) | (u64)dw[49]);
            puts_(" pt_rc="); putnum(dw[50]);
            puts_(" rec_p="); putnum(dw[51]);
            puts_(" wake="); putnum(dw[52]);
            puts_("\n  scope prc: src="); putnum(dw[53]);
            puts_(" prc="); putnum(dw[54]); puts_("x"); putnum(dw[55]);
            puts_(" phys="); pb_x(((u64)dw[56] << 32) | (u64)dw[57]);
            puts_(" cnt="); putnum(dw[58]);
            puts_(" mode="); putnum(dw[59]);
            puts_(" gate="); putnum(dw[60]);
            puts_(" cfail="); putnum(dw[61]);
            puts_(" wipes="); putnum(dw[62]);
            puts_(" rows="); putnum(dw[63]);
        }
#endif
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
    int done_h_dirty = 0, done_h_swap = 0;
    int failed = 0, tv;

#if LEVEL == 37
#ifdef PB_PK_H
    {
        const u8 *pk = pb_s0_pk;
        for (u64 i = 0; i < n_s0 && !failed; i++) {
            struct pb_site e;
            pk = pb_unpack_site(pk, &e);
            if (e.kind == 1 && st_s0[i] == PB_STOCK) {
                done_s0[i] = 1;
                failed = !pb_put("seg0 ", e.off, pb_lo + e.off, e.changed, e.len, 0);
            }
        }
    }
#else
    for (u64 i = 0; i < n_s0 && !failed; i++) {
        if (pb_s0[i].kind == 1 && st_s0[i] == PB_STOCK) {
            done_s0[i] = 1;
            failed = !pb_put("seg0 ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].changed, pb_s0[i].len, 0);
        }
    }
#endif
    for (u64 i = 0; i < n_t && !failed; i++) {
        if (st_t[i] == PB_STOCK) {
            tv = (int)pb_trees[i].new;
            done_t[i] = 1;
            failed = !pb_put("tree ", pb_node[i], pb_node[i] + 0x24u, &tv, 4u, 0);
        }
    }
    if (!failed && p_stock && !pb_block_at) failed = !pb_make_block();
    for (u64 i = 0; i < n_p && !failed; i++) {
        if (st_p[i] == PB_STOCK) {
            u64 v = pb_block_at + (u64)pb_ptr[i].new_off;
            done_p[i] = 1;
            failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8u, 0);
        }
    }
#ifdef PB_PK_H
    {
        const u8 *pk = pb_ds_pk;
        for (u64 i = 0; i < n_ds && !failed; i++) {
            struct pb_site e;
            pk = pb_unpack_site(pk, &e);
            if (e.kind == 1 && st_ds[i] == PB_STOCK) {
                done_ds[i] = 1;
                failed = !pb_put("data ", e.off, pb_lo + e.off, e.changed, e.len, 0);
            }
        }
    }
#else
    for (u64 i = 0; i < n_ds && !failed; i++) {
        if (pb_ds[i].kind == 1 && st_ds[i] == PB_STOCK) {
            done_ds[i] = 1;
            failed = !pb_put("data ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].changed, pb_ds[i].len, 0);
        }
    }
#endif
    if (!failed && st_h_dirty == PB_STOCK) {
        u64 v = pb_block_at + (u64)PB_OFF_IS_DIRTY;
        done_h_dirty = 1;
        failed = !pb_put("ops20 ", libobj_ops_ptr + 0x20ULL, libobj_ops_ptr + 0x20ULL, &v, 8u, 0);
    }
    if (!failed && st_h_swap == PB_STOCK) {
        u64 v = pb_block_at + (u64)PB_OFF_PRESWAP;
        done_h_swap = 1;
        failed = !pb_put("opsc8 ", libobj_ops_ptr + 0xC8ULL, libobj_ops_ptr + 0xC8ULL, &v, 8u, 0);
    }
    if (!failed) { puts_("DONE: every site holds the target bytes (apply)\n"); return; }
#else
    /* Level 38 Put-Back: stop worker & wipe OSD -> restore libObj ops -> grace sleep -> reverse appFw! */
    stop_scope_worker_cleanly();

    if (!failed && st_h_swap == PB_TARGET) {
        u64 v = lo_libobj + LIBOBJ_PRESWAP_OFF;
        done_h_swap = 1;
        failed = !pb_put("opsc8 ", libobj_ops_ptr + 0xC8ULL, libobj_ops_ptr + 0xC8ULL, &v, 8u, 0);
    }
    if (!failed && st_h_dirty == PB_TARGET) {
        u64 v = lo_libobj + LIBOBJ_IS_DIRTY_OFF;
        done_h_dirty = 1;
        failed = !pb_put("ops20 ", libobj_ops_ptr + 0x20ULL, libobj_ops_ptr + 0x20ULL, &v, 8u, 0);
    }
    if (done_h_swap || done_h_dirty) {
        sys_sleep_ms(50u); /* let any in-flight UI hook invocation finish cleanly */
    }

    for (u64 k = 0; k < n_ds && !failed; k++) {
        u64 i = n_ds - 1u - k;
        if (pb_ds[i].kind && st_ds[i] == PB_TARGET) {
            done_ds[i] = 1;
            failed = !pb_put("data ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 0);
        }
    }
    for (u64 k = 0; k < n_p && !failed; k++) {
        u64 i = n_p - 1u - k;
        u64 v = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        if (st_p[i] == PB_TARGET) {
            done_p[i] = 1;
            failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8u, 0);
        }
    }
    for (u64 k = 0; k < n_t && !failed; k++) {
        u64 i = n_t - 1u - k;
        if (st_t[i] == PB_TARGET) {
            tv = (int)pb_trees[i].old;
            done_t[i] = 1;
            failed = !pb_put("tree ", pb_node[i], pb_node[i] + 0x24u, &tv, 4u, 0);
        }
    }
    for (u64 k = 0; k < n_s0 && !failed; k++) {
        u64 i = n_s0 - 1u - k;
        if (pb_s0[i].kind && st_s0[i] == PB_TARGET) {
            done_s0[i] = 1;
            failed = !pb_put("seg0 ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].stock, pb_s0[i].len, 0);
        }
    }
    if (!failed) { puts_("DONE: every site holds the target bytes (put back)\n"); return; }
#endif

    /* Reverse-order rollback on any write failure */
    int undo_bad = 0;
#if LEVEL == 37
    if (done_h_swap) {
        u64 v = lo_libobj + LIBOBJ_PRESWAP_OFF;
        undo_bad |= !pb_put("opsc8 ", libobj_ops_ptr + 0xC8ULL, libobj_ops_ptr + 0xC8ULL, &v, 8u, 1);
    }
    if (done_h_dirty) {
        u64 v = lo_libobj + LIBOBJ_IS_DIRTY_OFF;
        undo_bad |= !pb_put("ops20 ", libobj_ops_ptr + 0x20ULL, libobj_ops_ptr + 0x20ULL, &v, 8u, 1);
    }
#ifdef PB_PK_H
    {
        static const u8 *ds_rec[PB_MAX], *s0_rec[PB_MAX];
        const u8 *pk = pb_ds_pk;
        for (u64 i = 0; i < n_ds; i++) { struct pb_site e; ds_rec[i] = pk; pk = pb_unpack_site(pk, &e); }
        for (u64 k = 0; k < n_ds; k++) {
            u64 i = n_ds - 1u - k;
            if (done_ds[i]) {
                struct pb_site e;
                (void)pb_unpack_site(ds_rec[i], &e);
                undo_bad |= !pb_put("data ", e.off, pb_lo + e.off, e.stock, e.len, 1);
            }
        }
        for (u64 k = 0; k < n_p; k++) {
            u64 i = n_p - 1u - k;
            u64 v = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
            if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8u, 1);
        }
        for (u64 k = 0; k < n_t; k++) {
            u64 i = n_t - 1u - k;
            if (done_t[i]) { tv = (int)pb_trees[i].old; undo_bad |= !pb_put("tree ", pb_node[i], pb_node[i] + 0x24u, &tv, 4u, 1); }
        }
        pk = pb_s0_pk;
        for (u64 i = 0; i < n_s0; i++) { struct pb_site e; s0_rec[i] = pk; pk = pb_unpack_site(pk, &e); }
        for (u64 k = 0; k < n_s0; k++) {
            u64 i = n_s0 - 1u - k;
            if (done_s0[i]) {
                struct pb_site e;
                (void)pb_unpack_site(s0_rec[i], &e);
                undo_bad |= !pb_put("seg0 ", e.off, pb_lo + e.off, e.stock, e.len, 1);
            }
        }
    }
#else
    for (u64 k = 0; k < n_ds; k++) {
        u64 i = n_ds - 1u - k;
        if (done_ds[i]) undo_bad |= !pb_put("data ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 1);
    }
    for (u64 k = 0; k < n_p; k++) {
        u64 i = n_p - 1u - k;
        u64 v = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8u, 1);
    }
    for (u64 k = 0; k < n_t; k++) {
        u64 i = n_t - 1u - k;
        if (done_t[i]) { tv = (int)pb_trees[i].old; undo_bad |= !pb_put("tree ", pb_node[i], pb_node[i] + 0x24u, &tv, 4u, 1); }
    }
    for (u64 k = 0; k < n_s0; k++) {
        u64 i = n_s0 - 1u - k;
        if (done_s0[i]) undo_bad |= !pb_put("seg0 ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].stock, pb_s0[i].len, 1);
    }
#endif
#else
    for (u64 i = 0; i < n_s0; i++) {
        if (done_s0[i]) undo_bad |= !pb_put("seg0 ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].changed, pb_s0[i].len, 1);
    }
    for (u64 i = 0; i < n_t; i++) {
        if (done_t[i]) { tv = (int)pb_trees[i].new; undo_bad |= !pb_put("tree ", pb_node[i], pb_node[i] + 0x24u, &tv, 4u, 1); }
    }
    for (u64 i = 0; i < n_p; i++) {
        u64 v = pb_block_at + (u64)pb_ptr[i].new_off;
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8u, 1);
    }
    for (u64 i = 0; i < n_ds; i++) {
        if (done_ds[i]) {
            undo_bad |= !pb_put("data ", pb_ds[i].off, pb_lo + pb_ds[i].off,
                                pb_ds[i].kind == 2 ? pb_got_ds[i] : pb_ds[i].changed, pb_ds[i].len, 1);
        }
    }
    if (done_h_dirty && pb_block_at) {
        u64 v = pb_block_at + (u64)PB_OFF_IS_DIRTY;
        undo_bad |= !pb_put("ops20 ", libobj_ops_ptr + 0x20ULL, libobj_ops_ptr + 0x20ULL, &v, 8u, 1);
    }
    if (done_h_swap && pb_block_at) {
        u64 v = pb_block_at + (u64)PB_OFF_PRESWAP;
        undo_bad |= !pb_put("opsc8 ", libobj_ops_ptr + 0xC8ULL, libobj_ops_ptr + 0xC8ULL, &v, 8u, 1);
    }
#endif
    puts_(undo_bad ? "UNDO INCOMPLETE: main-processor memory may be partly changed; cold boot the camera (battery out) before anything else\n"
                   : "NOT DONE: a step failed; every site this run touched was put back\n");
#endif
}

static void pb_level(void) {
    u64 f = 0;
    char perms[8];
    puts_("== level " LEVEL_STR ": " PB_VERB " the sites of " PB_DESIGN " in " PB_LIB " + libObj.so\n");
    if (!pb_maps_lib("/" PB_LIB, 1, 0, 0, &pb_lo, &pb_hi, &f, perms)) {
        puts_("!! " PB_LIB " is not mapped; nothing is written\n");
        return;
    }
    puts_(PB_LIB " mapped at "); pb_x(pb_lo); puts_("-"); pb_x(pb_hi); puts_(" "); puts_(perms); puts_("\n");

    if (!pb_maps_lib("/libObj.so", 1, 0, 0, &lo_libobj, &hi_libobj, &f, perms)) {
        puts_("!! libObj.so is not mapped; nothing is written\n");
        return;
    }
    puts_("libObj.so mapped at "); pb_x(lo_libobj); puts_("-"); pb_x(hi_libobj); puts_(" "); puts_(perms); puts_("\n");

    if (!pb_maps_lib("/libsencore.so", 1, 0, 0, &lo_sencore, &hi_sencore, &f, perms)) {
        puts_("!! libsencore.so is not mapped; nothing is written\n");
        return;
    }
    puts_("libsencore.so mapped at "); pb_x(lo_sencore); puts_("-"); pb_x(hi_sencore); puts_(" "); puts_(perms); puts_("\n");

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
static void scope_osd_loader_ctor(void) {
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
