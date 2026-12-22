/*
 * cinema_lab_loader.c — Standalone Freestanding Level 36/37/38 Loader for `cinema_lab_label_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 im.elf (euid 0)
 *
 * Implements the exact CT6 readcheck.c Level 36/37/38 wire contract while cleanly handling:
 *   - 28 ASLR-relocated appFw.so-relative 8-byte pointers (13 Tab 0 G01 child leaf_va,
 *     13 Container 0x008 child leaf_va, Container 0x008 +0x30 inhibit -> NULL,
 *     and Tab 2 G00 Image Quality/Rec Item #1 +0x10 cont_va 0x051e4f78 -> NULL)
 *   - 1 PIC code-block pointer (Container 0x008 +0x20 cond() -> pb_block + 0x40 clab_cond)
 *   - 3 runtime 0x01xxxxxx label slots (0x051dfbc4 Tab 0 G01 title, 0x05acd2c8 Cont title, 0x05acd2cc Cont help)
 *   - Atomic activation ordering:
 *       Apply (L37):    rel_ptrs (incl. hiding Tab 2 G00 0x051e4f78=NULL) -> pb_block -> pb_ptr ->
 *                       fallback title -> activate (n_groups 1->2, vis9 0->1) STRICTLY LAST!
 *                       (Runtime 0x01xxxxxx labels synthesize lazily on UI thread via clab_cond() — never in dlopen!)
 *       Put-Back (L38): deactivate (n_groups 2->1, vis9 1->0) FIRST -> restore labels -> restore pb_ptr -> restore rel_ptrs!
 *   - Strict Level 36 read-only guarantee: ZERO pwrite64 (0x44) syscalls compiled into L36!
 *   - Exact CT6 wire header (`readcheck 1 level N\neuid 0\n`) & byte-exact completion sentinel
 *     (`== done, bytes written before this line: <exact_offset>\n`).
 *   - Full reverse-order atomic rollback on any write failure; leaves code/data block mapped on L38.
 *   - 0 NVRAM writes, 0 ARMv8.1 LSE instructions, DT_SONAME=libJit.so.
 */

#ifndef LEVEL
#error "LEVEL must be 36 (check), 37 (apply), or 38 (put back)"
#endif
#if LEVEL < 36 || LEVEL > 38
#error "LEVEL must be 36, 37, or 38"
#endif
#ifndef CLAB_H
#error "define -DCLAB_H pointing to expected_pb_cinema_lab_label_c2_v1.h"
#endif

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

struct pb_site { u32 off; u8 len, kind; u8 stock[16], changed[16]; };
struct pb_ptr  { u32 va, foff, old_target, new_off; };
/* ASLR appFw-relative 8-byte pointer: old_rel == 0 means stock value is literal 0; new_rel == 0 means target is literal 0. */
struct clab_rel_ptr { u32 va, foff, old_rel, new_rel; };

#include CLAB_H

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
static u64 pb_lo = 0, pb_hi = 0, pb_block_at = 0;

__attribute__((noinline)) static int pb_rd(u64 at, void *out, u64 n) {
    return sc(NR_pread64, pb_pm, (i64)out, (i64)n, (i64)at, 0, 0) == (i64)n;
}

#if LEVEL != 36
__attribute__((noinline)) static int pb_wr(u64 at, const void *in, u64 n) {
    return sc(NR_pwrite64, pb_pm, (i64)in, (i64)n, (i64)at, 0, 0) == (i64)n;
}

__attribute__((noinline)) static int pb_put(const char *what, u64 shown, u64 at, const void *bytes, u64 n, int undo) {
    u8 back[16];
    int ok = n <= sizeof(back) &&
             ((undo && pb_rd(at, back, n) && pb_eq(back, (const u8 *)bytes, n)) ||
              (pb_wr(at, bytes, n) && pb_rd(at, back, n) && pb_eq(back, (const u8 *)bytes, n)));
    if (!ok) puts_("!! ");
    if (undo) puts_("undo ");
    puts_(what); pb_x(shown);
    puts_(ok ? (undo ? ": put back\n" : ": written and read back\n")
             : (undo ? ": NOT put back\n" : ": write failed\n"));
    return ok;
}
#endif

static int pb_line(const char *s, u64 n, int want_base, u64 at, u64 len, u64 *lo, u64 *hi, u64 *foff, char *perms) {
    static const volatile char want[] = "/" PB_LIB;
    u64 w = sizeof(want) - 1, a, b, off;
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
    u64 n = 0;
    int found = 0, over = 0;
    i64 fd = sys_open("/proc/self/maps", F_RDONLY, 0);
    if (fd < 0) return 0;
    for (;;) {
        i64 r = sys_read((int)fd, buf, sizeof(buf));
        if (r <= 0) break;
        for (i64 i = 0; i < r; i++) {
            char c = (char)buf[i];
            if (c != '\n') { if (n + 1 < sizeof(line)) line[n++] = c; else over = 1; continue; }
            line[n] = 0;
            if (!over && !found && pb_line(line, n, want_base, at, len, lo, hi, foff, perms)) found = 1;
            n = 0; over = 0;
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

__attribute__((noinline)) static int pb_block_ok(u64 b) {
    static u8 got[256];
    u64 words[2] = { 0, 0 }, nb = PB_BLOCK_BYTES;
    u32 w = 0;
    if (!b || (b & 0xfffULL) || nb < 64) return 0;
    for (u64 o = 0; o < nb; o += sizeof(got)) {
        u64 n = nb - o < sizeof(got) ? nb - o : sizeof(got);
        if (!pb_rd(b + o, got, n)) return 0;
        for (u64 i = 0; i < n; i++) {
            if ((o + i < 8 || o + i >= 24) && got[i] != pb_block[o + i]) return 0;
        }
    }
    if (!pb_rd(b + 8, words, 16) || words[0] != pb_lo || !pb_rd(words[1], &w, 4)) return 0;
    return 1;
}

static int check_site(const char *tag, const struct pb_site *e, int mapped, u8 *got) {
    puts_("  "); puts_(tag); puts_(e->kind == 2 ? " label " : e->kind ? " site " : " guard ");
    pb_x(e->off); puts_(" "); putnum(e->len);
    if (!mapped) { puts_(" !! not mapped\n"); return PB_UNREAD; }
    if (e->len > 16 || !pb_rd(pb_lo + e->off, got, e->len)) { puts_(" !! not readable\n"); return PB_UNREAD; }
    int st;
    if (e->kind == 2) {
        if (pb_eq(got, e->stock, e->len)) st = PB_STOCK;
        else if (e->len == 4 && (got[3] == 1 || pb_eq(got, e->changed, 4))) st = PB_TARGET;
        else st = PB_OTHER;
    } else {
        st = pb_eq(got, e->stock, e->len) ? PB_STOCK : (e->kind && pb_eq(got, e->changed, e->len) ? PB_TARGET : PB_OTHER);
    }
    puts_(st == PB_STOCK ? (e->kind == 2 ? " FILE " : e->kind ? " STOCK " : " SAME ")
        : st == PB_TARGET ? (e->kind == 2 ? " RUNTIME " : " TARGET ")
        : e->kind ? " OTHER " : " DIFFERS ");
    puthex(got, e->len); puts_("\n");
    return st;
}

static int check_rel_ptr(const struct clab_rel_ptr *r) {
    u64 v = 0;
    u64 old_v = r->old_rel ? (pb_lo + r->old_rel) : 0ULL;
    u64 new_v = r->new_rel ? (pb_lo + r->new_rel) : 0ULL;
    puts_("  relptr "); pb_x(r->va); puts_(" ");
    if (!pb_mapped(r->va, 8, r->foff)) { puts_("!! not mapped\n"); return PB_UNREAD; }
    if (!pb_rd(pb_lo + r->va, &v, 8)) { puts_("!! not readable\n"); return PB_UNREAD; }
    pb_x(v);
    if (v == old_v) { puts_(" STOCK\n"); return PB_STOCK; }
    if (v == new_v) { puts_(" TARGET\n"); return PB_TARGET; }
    puts_(" OTHER\n");
    return PB_OTHER;
}

static int check_pb_ptr(const volatile struct pb_ptr *p) {
    u64 v = 0;
    puts_("  ptr "); pb_x(p->va); puts_(" ");
    if (!pb_mapped(p->va, 8, p->foff)) { puts_("!! not mapped\n"); return PB_UNREAD; }
    if (!pb_rd(pb_lo + p->va, &v, 8)) { puts_("!! not readable\n"); return PB_UNREAD; }
    pb_x(v);
    if (v == pb_lo + p->old_target) { puts_(" STOCK\n"); return PB_STOCK; }
    u64 b = v - p->new_off;
    if (pb_block_at ? b == pb_block_at : pb_block_ok(b)) { pb_block_at = b; puts_(" TARGET (the block)\n"); return PB_TARGET; }
    puts_(" OTHER\n");
    return PB_OTHER;
}

#if LEVEL == 37
static int pb_make_block(void) {
    u64 len = (PB_BLOCK_BYTES + 0xfffULL) & ~0xfffULL;
    u64 words[2];
    i64 code = sc(NR_mmap, 0, (i64)len, 5 /* RX */, 0x22, -1, 0);
    i64 data = sc(NR_mmap, 0, 0x1000,   3 /* RW */, 0x22, -1, 0);
    int code_ok = (u64)code < 0xfffffffffffff000ULL;
    int data_ok = (u64)data < 0xfffffffffffff000ULL;
    if (code_ok && data_ok) {
        words[0] = pb_lo;
        words[1] = (u64)data;
        if (pb_wr((u64)code, pb_block, PB_BLOCK_BYTES) &&
            pb_wr((u64)code + 8, words, 16) &&
            pb_block_ok((u64)code)) {
            pb_block_at = (u64)code;
            puts_("block made at "); pb_x((u64)code);
            puts_(" (code, RX), data page "); pb_x((u64)data); puts_("\n");
            return 1;
        }
    }
    if (code_ok) sys_munmap((void *)code, len);
    if (data_ok) sys_munmap((void *)data, 0x1000);
    puts_("!! block could not be made\n");
    return 0;
}
#endif

static void clab_run(void) {
    u8 st_s0[PB_N_S0], st_ds[PB_N_DS], st_rp[CLAB_N_RELPTR], st_p[PB_N_PTR], tmp[16];
    int bad = 0, n_stock = 0, n_target = 0, n_lbl_rt = 0, n_lbl_file = 0;

    for (u64 i = 0; i < PB_N_S0; i++) {
        const struct pb_site *e = &pb_s0[i];
        st_s0[i] = (u8)check_site("seg0", e, e->off < pb_hi - pb_lo && e->len <= pb_hi - pb_lo - e->off, tmp);
        if (st_s0[i] >= PB_OTHER) bad = 1;
        else if (e->kind) { if (st_s0[i]) n_target++; else n_stock++; }
    }
    for (u64 i = 0; i < PB_N_DS; i++) {
        const struct pb_site *e = &pb_ds[i];
        st_ds[i] = (u8)check_site("data", e, pb_mapped(e->off, e->len, pb_ds_foff[i]), tmp);
        if (st_ds[i] >= PB_OTHER) bad = 1;
        else if (e->kind == 2) { if (st_ds[i]) n_lbl_rt++; else n_lbl_file++; }
        else if (e->kind == 1) { if (st_ds[i]) n_target++; else n_stock++; }
    }
    for (u64 i = 0; i < CLAB_N_RELPTR; i++) {
        st_rp[i] = (u8)check_rel_ptr(&clab_rel_ptrs[i]);
        if (st_rp[i] >= PB_OTHER) bad = 1;
        else if (st_rp[i]) n_target++;
        else n_stock++;
    }
    int p_stock = 0;
    for (u64 i = 0; i < PB_N_PTR; i++) {
        st_p[i] = (u8)check_pb_ptr(&pb_ptr[i]);
        if (st_p[i] >= PB_OTHER) bad = 1;
        else if (st_p[i]) n_target++;
        else { n_stock++; p_stock++; }
    }
    (void)p_stock;

    if (pb_block_at) {
        u64 dp = 0;
        u32 dw[6] = { 0, 0, 0, 0, 0, 0 };
        puts_("block in place at "); pb_x(pb_block_at);
        if (pb_rd(pb_block_at + 16, &dp, 8) && pb_rd(dp, dw, 24)) {
            puts_(", data "); pb_x(dp);
            puts_(": calls "); putnum(dw[0]);
            puts_(" ok "); putnum(dw[1]);
            puts_(" retries "); putnum(dw[2]);
            puts_(" children "); putnum(dw[3]);
            puts_(" label "); putnum(dw[4]);
            puts_(" id "); pb_x(dw[5]);
        }
        puts_("\n");
    } else {
        puts_("no block in place\n");
    }

    puts_("sites: "); putnum(n_stock); puts_(" stock, "); putnum(n_target); puts_(" target");
    if (n_lbl_rt + n_lbl_file) {
        puts_("; label slots: "); putnum(n_lbl_rt); puts_(" runtime text, "); putnum(n_lbl_file); puts_(" the file's");
    }
    puts_(bad ? "; something is neither\n" : "\n");

#if LEVEL == 36
    if (bad) puts_("== level 36 verdict: NOT READY: see the lines above\n");
    else if (!n_target && !n_lbl_rt) puts_("== level 36 verdict: READY: every guard is as in the file and every site holds the stock bytes\n");
    else if (!n_stock) puts_("== level 36 verdict: APPLIED: every site holds the design's bytes\n");
    else puts_("== level 36 verdict: PARTLY APPLIED: some sites hold the stock bytes, some the design's\n");
#else
    if (bad) { puts_("!! refused: guard or site mismatch; nothing is written\n"); return; }
#if LEVEL == 37
    if (!n_stock) { puts_("NOTHING TO DO: every site already holds the target bytes (apply)\n"); return; }
#else
    if (!n_target && !n_lbl_rt) { puts_("NOTHING TO DO: every site already holds the target bytes (put back)\n"); return; }
#endif
    puts_("checks passed: every guard is as in the file, every site holds one of the two sets of bytes\n");

    u8 done_rp[CLAB_N_RELPTR], done_p[PB_N_PTR], done_ds[PB_N_DS];
    for (u64 i = 0; i < CLAB_N_RELPTR; i++) done_rp[i] = 0;
    for (u64 i = 0; i < PB_N_PTR; i++) done_p[i] = 0;
    for (u64 i = 0; i < PB_N_DS; i++) done_ds[i] = 0;
    int failed = 0;

#if LEVEL == 37
    /* Apply order:
     *   1. ASLR-relocated appFw pointers (13 Tab 0 G01 + 13 Cont 0x008 + Cont +0x30=0 + Tab 2 G00 0x051e4f78=0)
     *   2. Allocate PIC block + wire Container 0x008 +0x20 cond()
     *   3. Non-zero fallback for Tab 0 G01 title_sid (if stock 0)
     *   4. Activate Tab 0 n_groups (1->2) & Container 0x008 vis9 (0->1) STRICTLY LAST! */
    for (u64 i = 0; i < CLAB_N_RELPTR && !failed; i++) {
        if (st_rp[i] == PB_STOCK) {
            u64 v = clab_rel_ptrs[i].new_rel ? (pb_lo + clab_rel_ptrs[i].new_rel) : 0ULL;
            done_rp[i] = 1;
            failed = !pb_put("relptr ", clab_rel_ptrs[i].va, pb_lo + clab_rel_ptrs[i].va, &v, 8, 0);
        }
    }
    if (!failed && p_stock && !pb_block_at) failed = !pb_make_block();
    for (u64 i = 0; i < PB_N_PTR && !failed; i++) {
        if (st_p[i] == PB_STOCK) {
            u64 v = pb_block_at + pb_ptr[i].new_off;
            done_p[i] = 1;
            failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8, 0);
        }
    }
    for (u64 i = 0; i < PB_N_DS && !failed; i++) {
        if (pb_ds[i].kind == 2 && st_ds[i] == PB_STOCK && !pb_eq(pb_ds[i].stock, pb_ds[i].changed, pb_ds[i].len)) {
            done_ds[i] = 1;
            failed = !pb_put("data label ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].changed, pb_ds[i].len, 0);
        }
    }
    for (u64 i = 0; i < PB_N_DS && !failed; i++) {
        if (pb_ds[i].kind == 1 && st_ds[i] == PB_STOCK) {
            done_ds[i] = 1;
            failed = !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].changed, pb_ds[i].len, 0);
        }
    }
    if (!failed) { puts_("DONE: every site holds the target bytes (apply)\n"); return; }
#else
    /* Put-back order (strict reverse):
     *   1. Hide Tab 0 G01 (n_groups 2->1) & Container 0x008 (vis9 1->0) FIRST!
     *   2. Restore all 3 label slots (kind==2) to stock
     *   3. Restore Container 0x008 +0x20 cond() ptr to stock
     *   4. Restore all 28 ASLR-relocated appFw pointers (incl. Tab 2 G00 0x051e4f78) to stock! */
    for (u64 k = 0; k < PB_N_DS && !failed; k++) {
        u64 i = PB_N_DS - 1 - k;
        if (pb_ds[i].kind == 1 && st_ds[i] == PB_TARGET) {
            done_ds[i] = 1;
            failed = !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 0);
        }
    }
    for (u64 k = 0; k < PB_N_DS && !failed; k++) {
        u64 i = PB_N_DS - 1 - k;
        if (pb_ds[i].kind == 2 && st_ds[i] == PB_TARGET) {
            done_ds[i] = 1;
            failed = !pb_put("data label ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 0);
        }
    }
    for (u64 k = 0; k < PB_N_PTR && !failed; k++) {
        u64 i = PB_N_PTR - 1 - k;
        if (st_p[i] == PB_TARGET) {
            u64 v = pb_lo + pb_ptr[i].old_target;
            done_p[i] = 1;
            failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8, 0);
        }
    }
    for (u64 k = 0; k < CLAB_N_RELPTR && !failed; k++) {
        u64 i = CLAB_N_RELPTR - 1 - k;
        if (st_rp[i] == PB_TARGET) {
            u64 v = clab_rel_ptrs[i].old_rel ? (pb_lo + clab_rel_ptrs[i].old_rel) : 0ULL;
            done_rp[i] = 1;
            failed = !pb_put("relptr ", clab_rel_ptrs[i].va, pb_lo + clab_rel_ptrs[i].va, &v, 8, 0);
        }
    }
    if (!failed) { puts_("DONE: every site holds the target bytes (put back)\n"); return; }
#endif

    /* Failure rollback in reverse order */
    int undo_bad = 0;
#if LEVEL == 37
    for (u64 k = 0; k < PB_N_DS; k++) {
        u64 i = PB_N_DS - 1 - k;
        if (done_ds[i]) undo_bad |= !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 1);
    }
    for (u64 k = 0; k < PB_N_PTR; k++) {
        u64 i = PB_N_PTR - 1 - k;
        u64 v = pb_lo + pb_ptr[i].old_target;
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8, 1);
    }
    for (u64 k = 0; k < CLAB_N_RELPTR; k++) {
        u64 i = CLAB_N_RELPTR - 1 - k;
        u64 v = clab_rel_ptrs[i].old_rel ? (pb_lo + clab_rel_ptrs[i].old_rel) : 0ULL;
        if (done_rp[i]) undo_bad |= !pb_put("relptr ", clab_rel_ptrs[i].va, pb_lo + clab_rel_ptrs[i].va, &v, 8, 1);
    }
#else
    for (u64 i = 0; i < CLAB_N_RELPTR; i++) {
        u64 v = clab_rel_ptrs[i].new_rel ? (pb_lo + clab_rel_ptrs[i].new_rel) : 0ULL;
        if (done_rp[i]) undo_bad |= !pb_put("relptr ", clab_rel_ptrs[i].va, pb_lo + clab_rel_ptrs[i].va, &v, 8, 1);
    }
    for (u64 i = 0; i < PB_N_PTR; i++) {
        u64 v = pb_block_at + pb_ptr[i].new_off;
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + pb_ptr[i].va, &v, 8, 1);
    }
    for (u64 i = 0; i < PB_N_DS; i++) {
        if (done_ds[i]) undo_bad |= !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].changed, pb_ds[i].len, 1);
    }
#endif
    puts_(undo_bad ? "UNDO INCOMPLETE: cold boot the camera before anything else\n"
                   : "NOT DONE: a step failed; every site this run touched was put back\n");
#endif
}

static void clab_level(void) {
    u64 f = 0;
    char perms[8];
    puts_("== level " LEVEL_STR ": " PB_VERB " the sites of " PB_DESIGN " in " PB_LIB "\n");
    if (!pb_maps(1, 0, 0, &pb_lo, &pb_hi, &f, perms)) {
        puts_("!! " PB_LIB " is not in this process's mappings\n");
        return;
    }
    puts_(PB_LIB " mapped at "); pb_x(pb_lo); puts_("-"); pb_x(pb_hi); puts_(" "); puts_(perms); puts_("\n");
    pb_pm = sys_open("/proc/self/mem", LEVEL == 36 ? F_RDONLY : F_RDWR, 0);
    if (pb_pm < 0) {
        puts_("!! /proc/self/mem open failed "); putnum(pb_pm); puts_("\n");
        return;
    }
    clab_run();
    sys_close((int)pb_pm);
    pb_pm = -1;
}

__attribute__((constructor))
static void run(void) {
    i64 fd = sys_open(RESULT_PATH, F_NEW, 0600);
    if (fd < 0) return;
    out_fd = (int)fd;
    out_total = 0;
    puts_("readcheck 1 level " LEVEL_STR "\neuid ");
    putnum(sys_geteuid());
    puts_("\n");
    clab_level();
    puts_("== done, bytes written before this line: ");
    putnum((i64)out_total);
    puts_("\n");
    sys_close(out_fd);
    out_fd = -1;
}
