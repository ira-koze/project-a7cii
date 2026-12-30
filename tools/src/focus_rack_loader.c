/*
 * focus_rack_loader.c — Standalone Freestanding Level 36/37/38 Loader for focus_rack_c2_v1
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 im.elf (euid 0)
 *
 * Implements the exact CT6 readcheck.c Level 36/37/38 output contract while adding:
 *   - Strict Level 36 compile-time read-only guarantee (ZERO pwrite64 syscalls when LEVEL == 36!)
 *   - 4096 B anonymous RW data page + anonymous RX PIC block mapped cleanly via SYS_mmap
 *   - Supports both R_AARCH64_RELATIVE pointer slots (old_target != 0) AND stock-NULL pointer slots
 *     (leaf +0x88 commit, old_target == 0 -> restores exact 0x0000000000000000 on Level 38!)
 *   - Graceful Level 38 worker shutdown + motor stop wait + volatile MID 0x215 RAM restore BEFORE
 *     restoring RX hook (0x01e79e7c), RX cave (0x01656750), appFw leaf/rows/CK/RB-tree!
 *   - Atomic reverse-order rollback on any write failure; leaves code_mem/data_mem mapped on Level 38!
 */

#ifndef LEVEL
#error "LEVEL must be 36 (check), 37 (apply), or 38 (put back)"
#endif
#if LEVEL < 36 || LEVEL > 38
#error "LEVEL must be 36, 37, or 38"
#endif
#ifndef PB_H
#error "define -DPB_H pointing to expected_pb_focus_rack_c2_v1.h"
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
#if LEVEL == 38
#include "natv_card_bus.h"
#endif

#ifndef PB_MAX
#define PB_MAX 128
#endif
_Static_assert(PB_N_S0 >= 1 && PB_N_S0 <= PB_MAX && PB_N_DS <= PB_MAX && PB_N_PTR <= PB_MAX && PB_N_TREE <= PB_MAX, "pb table sizes");
_Static_assert(PB_BLOCK_BYTES >= 0x40, "focus block header");

#define RESULT_PATH        "/tmp_wbshd/readcheck_result.txt"
#define DATA_MEM_BYTES     4096ULL

#define STATE_OFF_SHUTDOWN       0x1CULL
#define STATE_OFF_WORKER_STATE   0x20ULL
#define STATE_OFF_CANCEL_REQ     0x80ULL
#define STATE_OFF_ORIG_INIT_MAG  0xA4ULL
#define STATE_OFF_INIT_MAG_SAVED 0xA8ULL
#define STATE_OFF_DEFERRED_ACT   0xF0ULL
#define STATE_OFF_HUD_ACTIVE     0x100ULL
#define STATE_OFF_HUD_SEQ        0x130ULL
#define STATE_OFF_LIM_ACTIVE     0x260ULL
#define STATE_OFF_HYP_LOCKED     0x30CULL
#define STATE_OFF_HYP_LIM_ACTIVE 0x338ULL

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

static int pb_line(
    const char *s, u64 n, const char *lib_suf, int want_base,
    u64 at, u64 len, u64 *lo, u64 *hi, u64 *foff, char *perms)
{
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

static int pb_maps_lib(
    const char *lib_suf, int want_base, u64 at, u64 len,
    u64 *lo, u64 *hi, u64 *foff, char *perms)
{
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
static void l36_emit_tree(u32 va, int key, int st, u64 nd, int val) {
    puts_("  tree "); pb_x(va); puts_(" key "); putnum(key);
    if (st == PB_UNREAD) { puts_(" !! not found\n"); return; }
    puts_(" node "); pb_x(nd); puts_(" value "); putnum(val);
    puts_(st == PB_STOCK ? " STOCK\n" : st == PB_TARGET ? " TARGET\n" : " OTHER\n");
}
#endif

#if LEVEL == 36
static int pb_site_check(u64 at, u32 off, u8 len, u8 kind,
                         const u8 *stock, const u8 *changed, u8 *got_out,
                         int *st_out)
{
    (void)off;
    u8 got[16];
    for (int i = 0; i < 16; i++) got[i] = 0;
    if (!pb_rd(at, got, len)) {

        *st_out = PB_UNREAD;
        return 1;
    }
    if (got_out) for (u8 i = 0; i < len; i++) got_out[i] = got[i];
    if (kind == 0) {
        if (!pb_eq(got, stock, len)) {

            *st_out = PB_OTHER;
            return 1;
        }
        *st_out = PB_STOCK;
        return 0;
    }
    if (kind == 2) {
        u32 v = (u32)got[0] | ((u32)got[1] << 8) | ((u32)got[2] << 16) | ((u32)got[3] << 24);
        if (pb_eq(got, stock, len)) { *st_out = PB_STOCK; return 0; }
        if ((v >> 24) == 1u)        { *st_out = PB_TARGET; return 0; }

        *st_out = PB_OTHER;
        return 1;
    }
    if (pb_eq(got, stock, len))   { *st_out = PB_STOCK; return 0; }
    if (pb_eq(got, changed, len)) { *st_out = PB_TARGET; return 0; }

    *st_out = PB_OTHER;
    return 1;
}
#else
static int pb_site_check(u64 at, u32 off, u8 len, u8 kind,
                         const u8 *stock, const u8 *changed, u8 *got_out,
                         int *st_out)
{
    u8 got[16];
    for (int i = 0; i < 16; i++) got[i] = 0;
    if (!pb_rd(at, got, len)) {
        puts_("  UNREADABLE @ "); pb_x(off); puts_("\n");
        *st_out = PB_UNREAD;
        return 1;
    }
    if (got_out) for (u8 i = 0; i < len; i++) got_out[i] = got[i];
    if (kind == 0) {
        if (!pb_eq(got, stock, len)) {
            puts_("  GUARD MISMATCH @ "); pb_x(off); puts_(" got="); puthex(got, len); puts_("\n");
            *st_out = PB_OTHER;
            return 1;
        }
        *st_out = PB_STOCK;
        return 0;
    }
    if (kind == 2) {
        u32 v = (u32)got[0] | ((u32)got[1] << 8) | ((u32)got[2] << 16) | ((u32)got[3] << 24);
        if (pb_eq(got, stock, len)) { *st_out = PB_STOCK; return 0; }
        if ((v >> 24) == 1u)        { *st_out = PB_TARGET; return 0; }
        puts_("  LABEL MISMATCH @ "); pb_x(off); puts_(" got="); puthex(got, len); puts_("\n");
        *st_out = PB_OTHER;
        return 1;
    }
    if (pb_eq(got, stock, len))   { *st_out = PB_STOCK; return 0; }
    if (pb_eq(got, changed, len)) { *st_out = PB_TARGET; return 0; }
    puts_("  SITE MISMATCH @ "); pb_x(off); puts_(" got="); puthex(got, len); puts_("\n");
    *st_out = PB_OTHER;
    return 1;
}
#endif

static int pb_is_our_block(u64 blk) {
    if (blk < 0x10000ULL || (blk & 0xfffULL) != 0ULL) return 0;
    u32 mag_ver[2] = { 0, 0 };
    u64 hbase = 0, hdata = 0;
    u32 dw0 = 0;
    if (!pb_rd(blk, mag_ver, 8) || mag_ver[0] != PB_BLOCK_MAGIC || mag_ver[1] != 1u) return 0;
    if (!pb_rd(blk + 8ULL, &hbase, 8) || hbase != pb_lo) return 0;
    if (!pb_rd(blk + 16ULL, &hdata, 8) || hdata < 0x10000ULL) return 0;
    if (!pb_rd(hdata, &dw0, 4)) return 0;
    return 1;
}

static int pb_tree_find(u32 va, int key, u64 *node_out, int *val_out) {
    u64 root = 0;
    if (!pb_rd(pb_lo + (u64)va + 0x10ULL, &root, 8)) return 0;
    u64 cur = root;
    for (int step = 0; step < 64 && cur >= 0x10000ULL; step++) {
        u64 lr[2] = { 0, 0 };
        int kv[2] = { 0, 0 };
        if (!pb_rd(cur + 0x10ULL, lr, 16) || !pb_rd(cur + 0x20ULL, kv, 8)) return 0;
        if (key == kv[0]) {
            *node_out = cur;
            *val_out  = kv[1];
            return 1;
        }
        cur = (key < kv[0]) ? lr[0] : lr[1];
    }
    return 0;
}

#if LEVEL != 36
static void flush_icache_range(u64 start, u64 len) {
    u64 p = start & ~63ULL;
    u64 e = start + len;
    for (; p < e; p += 64ULL) {
        __asm__ volatile("dc cvau, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
    p = start & ~63ULL;
    for (; p < e; p += 64ULL) {
        __asm__ volatile("ic ivau, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish\nisb" ::: "memory");
}

static int pb_put(const char *tag, u64 off, u64 at, const void *data, u64 len, int is_undo) {
    if (!pb_wr(at, data, len)) {
        puts_(is_undo ? "  UNDO WRITE FAIL " : "  WRITE FAIL ");
        puts_(tag); pb_x(off); puts_("\n");
        return 0;
    }
    if (off < 0x37041A0ULL) {
        flush_icache_range(at, len);
    }
    u8 chk[16];
    if (len <= 16u) {
        if (!pb_rd(at, chk, len) || !pb_eq(chk, (const u8 *)data, len)) {
            puts_(is_undo ? "  UNDO READBACK FAIL " : "  READBACK FAIL ");
            puts_(tag); pb_x(off); puts_("\n");
            return 0;
        }
    }
    return 1;
}
#endif

#if LEVEL == 37
static int pb_make_block(void) {
    u64 code_len = (PB_BLOCK_BYTES + 4095ULL) & ~4095ULL;
    i64 data_p = sc(NR_mmap, 0, (i64)DATA_MEM_BYTES, 3, 0x22, -1, 0); /* RW ANON|PRIVATE */
    if (data_p < 0 || (u64)data_p < 0x10000ULL) {
        puts_("  !! mmap data_mem failed\n");
        return 0;
    }
    i64 code_p = sc(NR_mmap, 0, (i64)code_len, 7, 0x22, -1, 0); /* RWX ANON|PRIVATE */
    if (code_p < 0 || (u64)code_p < 0x10000ULL) {
        sys_munmap((void *)data_p, DATA_MEM_BYTES);
        puts_("  !! mmap code_mem failed\n");
        return 0;
    }
    u8 *dst = (u8 *)code_p;
    for (u64 i = 0; i < PB_BLOCK_BYTES; i++) dst[i] = pb_block[i];
    *(u64 *)(dst + 8ULL)  = pb_lo;
    *(u64 *)(dst + 16ULL) = (u64)data_p;

    /* Clean D-cache & invalidate I-cache for anonymous code page (Cortex-A53 coherency!) */
    for (u64 off = 0; off < PB_BLOCK_BYTES; off += 64ULL) {
        __asm__ volatile("dc cvau, %0" :: "r"(dst + off) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
    for (u64 off = 0; off < PB_BLOCK_BYTES; off += 64ULL) {
        __asm__ volatile("ic ivau, %0" :: "r"(dst + off) : "memory");
    }
    __asm__ volatile("dsb ish\nisb" ::: "memory");

    pb_block_at = (u64)code_p;
    puts_("block mapped: code="); pb_x(pb_block_at); puts_(" data="); pb_x((u64)data_p); puts_("\n");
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

static void stop_focus_worker_cleanly(void) {
    clear_natv_on_l38(NATV_SRC_RACK);
    if (!pb_block_at) return;
    u64 data_at = 0;
    if (!pb_rd(pb_block_at + 16ULL, &data_at, 8) || data_at < 0x10000ULL) return;

    u32 one = 1u;
    u32 zero = 0u;
    (void)pb_wr(data_at + STATE_OFF_SHUTDOWN,     &one,  4u);
    (void)pb_wr(data_at + STATE_OFF_CANCEL_REQ,   &one,  4u);
    (void)pb_wr(data_at + STATE_OFF_DEFERRED_ACT, &zero, 4u);
    (void)pb_wr(data_at + STATE_OFF_HUD_ACTIVE,     &zero, 4u);
    (void)pb_wr(data_at + STATE_OFF_LIM_ACTIVE,     &zero, 4u);
    (void)pb_wr(data_at + STATE_OFF_HYP_LOCKED,     &zero, 4u);
    (void)pb_wr(data_at + STATE_OFF_HYP_LIM_ACTIVE, &zero, 4u);
    u32 hseq = 0u;
    if (pb_rd(data_at + STATE_OFF_HUD_SEQ, &hseq, 4u)) {
        hseq++;
        (void)pb_wr(data_at + STATE_OFF_HUD_SEQ, &hseq, 4u);
    }

    /* Wait up to 600 ms for 50 Hz focus rack worker to issue motor STOP and exit cleanly */
    u32 wst = 0u;
    for (u32 i = 0u; i < 60u; i++) {
        if (!pb_rd(data_at + STATE_OFF_WORKER_STATE, &wst, 4u) || wst == 0u) break;
        sys_sleep_ms(10u);
    }
    puts_("worker teardown: final_state="); putnum(wst); puts_("\n");

    /* Restore volatile RAM Initial Focus Mag (MID 0x215, 0 NVRAM!) if we modified it */
    u32 saved = 0u, orig = 0u;
    if (pb_rd(data_at + STATE_OFF_INIT_MAG_SAVED, &saved, 4u) && saved != 0u &&
        pb_rd(data_at + STATE_OFF_ORIG_INIT_MAG,  &orig,  4u)) {
        (void)pb_wr(pb_lo + (u64)PB_INIT_MAG_OFF, &orig, 4u);
        puts_("restored volatile MID 0x215 RAM to "); putnum(orig); puts_("\n");
    }
}
#endif

static void pb_run(void) {
    const u64 n_s0 = PB_N_S0, n_ds = PB_N_DS, n_p = PB_N_PTR, n_t = PB_N_TREE;
    static int st_s0[PB_MAX], st_ds[PB_MAX], st_p[PB_MAX], st_t[PB_MAX];
    static u8  pb_got_ds[PB_MAX][16];
    int bad = 0;
    u64 bad_at = 0;
    int bad_kind = 0;
    u64 n_stock = 0, n_target = 0, n_runtime = 0, n_file = 0, p_stock = 0;
    (void)p_stock;

    /* 1. Check seg0 sites (ELF guard, RX cave 0x01656750, BL hook 0x01e79e7c, CK Focus slot) */
#if LEVEL == 36
    for (u64 i = 0; i < n_s0; i++) {
        u8 l36_got[16];
        int b = pb_site_check(pb_lo + pb_s0[i].off, pb_s0[i].off, pb_s0[i].len, pb_s0[i].kind,
                              pb_s0[i].stock, pb_s0[i].changed, l36_got, &st_s0[i]);
        l36_emit_site("seg0", pb_s0[i].off, pb_s0[i].len, pb_s0[i].kind, st_s0[i], l36_got);
        if (b && !bad) { bad_at = pb_s0[i].off; bad_kind = 1; }
        bad |= b;
        if (pb_s0[i].kind == 1) {
            if (st_s0[i] == PB_STOCK)  n_stock++;
            if (st_s0[i] == PB_TARGET) n_target++;
        }
    }
#else
    for (u64 i = 0; i < n_s0; i++) {
        int b = pb_site_check(pb_lo + pb_s0[i].off, pb_s0[i].off, pb_s0[i].len, pb_s0[i].kind,
                              pb_s0[i].stock, pb_s0[i].changed, 0, &st_s0[i]);
        if (b && !bad) { bad_at = pb_s0[i].off; bad_kind = 1; }
        bad |= b;
        if (pb_s0[i].kind == 1) {
            if (st_s0[i] == PB_STOCK)  n_stock++;
            if (st_s0[i] == PB_TARGET) n_target++;
        }
    }
#endif

    /* 2. Check data/RELRO sites (guards, row visibility, label slots, leaf fields) */
#if LEVEL == 36
    for (u64 i = 0; i < n_ds; i++) {
        int b = pb_site_check(pb_lo + pb_ds[i].off, pb_ds[i].off, pb_ds[i].len, pb_ds[i].kind,
                              pb_ds[i].stock, pb_ds[i].changed, pb_got_ds[i], &st_ds[i]);
        l36_emit_site("data", pb_ds[i].off, pb_ds[i].len, pb_ds[i].kind, st_ds[i], pb_got_ds[i]);
        if (b && !bad) { bad_at = pb_ds[i].off; bad_kind = 2; }
        bad |= b;
        if (pb_ds[i].kind == 1) {
            if (st_ds[i] == PB_STOCK)  n_stock++;
            if (st_ds[i] == PB_TARGET) n_target++;
        } else if (pb_ds[i].kind == 2) {
            if (st_ds[i] == PB_STOCK)  n_file++;
            if (st_ds[i] == PB_TARGET) n_runtime++;
        }
    }
#else
    for (u64 i = 0; i < n_ds; i++) {
        int b = pb_site_check(pb_lo + pb_ds[i].off, pb_ds[i].off, pb_ds[i].len, pb_ds[i].kind,
                              pb_ds[i].stock, pb_ds[i].changed, pb_got_ds[i], &st_ds[i]);
        if (b && !bad) { bad_at = pb_ds[i].off; bad_kind = 2; }
        bad |= b;
        if (pb_ds[i].kind == 1) {
            if (st_ds[i] == PB_STOCK)  n_stock++;
            if (st_ds[i] == PB_TARGET) n_target++;
        } else if (pb_ds[i].kind == 2) {
            if (st_ds[i] == PB_STOCK)  n_file++;
            if (st_ds[i] == PB_TARGET) n_runtime++;
        }
    }
#endif

    /* 3. Check pointer slots (supports R_AARCH64_RELATIVE -> pb_block, stock-NULL, AND appFw-internal ptrs via 0x80000000 flag!) */
#if LEVEL == 36
    for (u64 i = 0; i < n_p; i++) {
        u64 got = 0;
        u64 exp_stock = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        u32 noff = pb_ptr[i].new_off;
        if (!pb_rd(pb_lo + (u64)pb_ptr[i].va, &got, 8)) {
            l36_emit_ptr(pb_ptr[i].va, PB_UNREAD, 0ULL);
            if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 3; }
            st_p[i] = PB_UNREAD; bad = 1;
            continue;
        }
        if (got == exp_stock) {
            l36_emit_ptr(pb_ptr[i].va, PB_STOCK, got);
            st_p[i] = PB_STOCK; n_stock++;
            if ((noff & 0x80000000u) == 0u) p_stock++;
        } else if ((noff & 0x80000000u) != 0u) {
            u64 exp_tgt = pb_lo + (u64)(noff & 0x7FFFFFFFu);
            if (got == exp_tgt) {
                l36_emit_ptr(pb_ptr[i].va, PB_TARGET, got);
                st_p[i] = PB_TARGET; n_target++;
            } else {
                l36_emit_ptr(pb_ptr[i].va, PB_OTHER, got);
                if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 5; }
                st_p[i] = PB_OTHER; bad = 1;
            }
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
        u64 got = 0;
        u64 exp_stock = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        u32 noff = pb_ptr[i].new_off;
        if (!pb_rd(pb_lo + (u64)pb_ptr[i].va, &got, 8)) {
            puts_("  PTR UNREADABLE @ "); pb_x(pb_ptr[i].va); puts_("\n");
            if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 3; }
            st_p[i] = PB_UNREAD; bad = 1;
            continue;
        }
        if (got == exp_stock) {
            st_p[i] = PB_STOCK; n_stock++;
            if ((noff & 0x80000000u) == 0u) p_stock++;
        } else if ((noff & 0x80000000u) != 0u) {
            u64 exp_tgt = pb_lo + (u64)(noff & 0x7FFFFFFFu);
            if (got == exp_tgt) {
                st_p[i] = PB_TARGET; n_target++;
            } else {
                puts_("  PTR MISMATCH @ "); pb_x(pb_ptr[i].va); puts_(" got="); pb_x(got); puts_("\n");
                if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 5; }
                st_p[i] = PB_OTHER; bad = 1;
            }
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

    /* 4. Check RB-tree nodes (0x7603030 EV_ON/EV_OFF -> grp 597) */
#if LEVEL == 36
    for (u64 i = 0; i < n_t; i++) {
        u64 nd = 0;
        int val = 0;
        if (!pb_tree_find(pb_trees[i].va, pb_trees[i].key, &nd, &val)) {
            l36_emit_tree(pb_trees[i].va, pb_trees[i].key, PB_UNREAD, 0ULL, 0);
            if (!bad) { bad_at = (u32)pb_trees[i].key; bad_kind = 6; }
            st_t[i] = PB_UNREAD; bad = 1;
            continue;
        }
        pb_node[i] = nd;
        if (val == pb_trees[i].old) {
            l36_emit_tree(pb_trees[i].va, pb_trees[i].key, PB_STOCK, nd, val);
            st_t[i] = PB_STOCK; n_stock++;
        } else if (val == pb_trees[i].new) {
            l36_emit_tree(pb_trees[i].va, pb_trees[i].key, PB_TARGET, nd, val);
            st_t[i] = PB_TARGET; n_target++;
        } else {
            l36_emit_tree(pb_trees[i].va, pb_trees[i].key, PB_OTHER, nd, val);
            if (!bad) { bad_at = (u32)pb_trees[i].key; bad_kind = 7; }
            st_t[i] = PB_OTHER; bad = 1;
        }
    }
#else
    for (u64 i = 0; i < n_t; i++) {
        u64 nd = 0;
        int val = 0;
        if (!pb_tree_find(pb_trees[i].va, pb_trees[i].key, &nd, &val)) {
            puts_("  TREE KEY NOT FOUND key="); pb_x((u64)(u32)pb_trees[i].key); puts_("\n");
            if (!bad) { bad_at = (u32)pb_trees[i].key; bad_kind = 6; }
            st_t[i] = PB_UNREAD; bad = 1;
            continue;
        }
        pb_node[i] = nd;
        if (val == pb_trees[i].old)      { st_t[i] = PB_STOCK;  n_stock++; }
        else if (val == pb_trees[i].new) { st_t[i] = PB_TARGET; n_target++; }
        else {
            puts_("  TREE VAL MISMATCH key="); pb_x((u64)(u32)pb_trees[i].key);
            puts_(" val="); putnum(val); puts_("\n");
            if (!bad) { bad_at = (u32)pb_trees[i].key; bad_kind = 7; }
            st_t[i] = PB_OTHER; bad = 1;
        }
    }
#endif

    /* 5. Diagnostic dump if our PIC block is currently mapped */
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
            puts_("\n  focus state: err="); putnum(dw[6]);
            puts_(" shut="); putnum(dw[7]); puts_(" wst="); putnum(dw[8]);
            puts_(" rack="); putnum(dw[9]);
            puts_(" A="); putnum(dw[10]); puts_("("); putnum(dw[12]); puts_(")");
            puts_(" B="); putnum(dw[11]); puts_("("); putnum(dw[13]); puts_(")");
            puts_(" lid="); pb_x(dw[14]);
            puts_(" spd="); putnum(dw[15]); puts_(" punch="); putnum(dw[17]);
            puts_(" ok="); putnum(dw[18]); puts_(" abort="); putnum(dw[19]);
            {
                u32 hw[16];
                u32 ew[12];
                for (u32 i = 0; i < 16u; i++) hw[i] = 0u;
                for (u32 i = 0; i < 12u; i++) ew[i] = 0u;
                if (pb_rd(data_at + 0x0300ULL, hw, sizeof(hw)) &&
                    pb_rd(data_at + 0x00b4ULL, ew, sizeof(ew))) {
                    puts_("\n  hyp: lk="); putnum(hw[3]);
                    puts_(" h="); putnum(hw[4]);
                    puts_(" d="); putnum(hw[7]);
                    puts_(" f="); putnum(hw[8]);
                    puts_(" a="); putnum(hw[9] & 0xFFFFu);
                    puts_(" herr="); putnum(hw[13]);
                    puts_(" hok="); putnum(hw[11]);
                    puts_(" hab="); putnum(hw[12]);
                    puts_(" rg="); putnum(ew[0]);
                    puts_(" st="); putnum(ew[2]);
                    puts_(" c4020="); putnum(ew[8]);
                }
            }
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
    static u8 done_s0[PB_MAX], done_ds[PB_MAX], done_p[PB_MAX], done_t[PB_MAX];
    int failed = 0, tv;

#if LEVEL == 37
    /* Apply order:
       1. Map PIC block + 4KB RW data page FIRST
       2. Patch ptrs (so leaf +0xa8 -> focus_avail is valid BEFORE RX hook activates!)
       3. Patch RB-tree nodes (0x7603030)
       4. Patch data/RELRO sites (rows -> leaf, with +0x54 count LAST)
       5. Patch seg0 sites (RX cave bytes -> CK slot -> CK count -> BL hook 0x01e79e7c LAST!) */
    if (!failed && p_stock && !pb_block_at) failed = !pb_make_block();
    for (u64 i = 0; i < n_p && !failed; i++) {
        if (st_p[i] == PB_STOCK) {
            u32 noff = pb_ptr[i].new_off;
            u64 v = ((noff & 0x80000000u) != 0u)
                ? (pb_lo + (u64)(noff & 0x7FFFFFFFu))
                : (pb_block_at + (u64)noff);
            done_p[i] = 1;
            failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + (u64)pb_ptr[i].va, &v, 8u, 0);
        }
    }
    for (u64 i = 0; i < n_t && !failed; i++) {
        if (st_t[i] == PB_STOCK) {
            tv = pb_trees[i].new;
            done_t[i] = 1;
            failed = !pb_put("tree node ", pb_node[i], pb_node[i] + 0x24u, &tv, 4u, 0);
        }
    }
    for (u64 i = 0; i < n_ds && !failed; i++) {
        if (pb_ds[i].kind == 1 && st_ds[i] == PB_STOCK) {
            done_ds[i] = 1;
            failed = !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].changed, pb_ds[i].len, 0);
        }
    }
    for (u64 i = 0; i < n_s0 && !failed; i++) {
        if (pb_s0[i].kind == 1 && st_s0[i] == PB_STOCK) {
            done_s0[i] = 1;
            failed = !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].changed, pb_s0[i].len, 0);
        }
    }
    if (!failed) { puts_("DONE: every site holds the target bytes (apply)\n"); return; }
#else
    /* Level 38 Put-Back order (EXACT reverse of apply!):
       1. Stop background rack worker + wait for motor STOP + restore volatile MID 0x215 RAM
       2. Restore seg0 in reverse (BL hook 0x01e79e7c FIRST -> CK count -> CK slot -> RX cave!)
       3. Grace 40 ms sleep so any in-flight event handler exits cleanly
       4. Restore data/RELRO sites + labels in reverse
       5. Restore RB-tree nodes
       6. Restore ptrs (restoring exact 0x0000000000000000 for stock-NULL leaf+0x88!) */
    stop_focus_worker_cleanly();

    for (u64 k = 0; k < n_s0 && !failed; k++) {
        u64 i = n_s0 - 1u - k;
        if (pb_s0[i].kind && st_s0[i] == PB_TARGET) {
            done_s0[i] = 1;
            failed = !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].stock, pb_s0[i].len, 0);
        }
    }
    sys_sleep_ms(40u);

    for (u64 k = 0; k < n_ds && !failed; k++) {
        u64 i = n_ds - 1u - k;
        if (pb_ds[i].kind && st_ds[i] == PB_TARGET) {
            done_ds[i] = 1;
            failed = !pb_put(pb_ds[i].kind == 2 ? "data label " : "data site ",
                             pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 0);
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
    for (u64 k = 0; k < n_p && !failed; k++) {
        u64 i = n_p - 1u - k;
        u64 v = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        if (st_p[i] == PB_TARGET) {
            done_p[i] = 1;
            failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + (u64)pb_ptr[i].va, &v, 8u, 0);
        }
    }
    if (!failed) { puts_("DONE: every site holds the target bytes (put back)\n"); return; }
#endif

    /* Reverse-order rollback on any write failure */
    int undo_bad = 0;
#if LEVEL == 37
    for (u64 k = 0; k < n_s0; k++) {
        u64 i = n_s0 - 1u - k;
        if (done_s0[i]) undo_bad |= !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].stock, pb_s0[i].len, 1);
    }
    for (u64 k = 0; k < n_ds; k++) {
        u64 i = n_ds - 1u - k;
        if (done_ds[i]) undo_bad |= !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 1);
    }
    for (u64 k = 0; k < n_t; k++) {
        u64 i = n_t - 1u - k;
        if (done_t[i]) { tv = pb_trees[i].old; undo_bad |= !pb_put("tree node ", pb_node[i], pb_node[i] + 0x24u, &tv, 4u, 1); }
    }
    for (u64 k = 0; k < n_p; k++) {
        u64 i = n_p - 1u - k;
        u64 v = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + (u64)pb_ptr[i].va, &v, 8u, 1);
    }
#else
    for (u64 i = 0; i < n_p; i++) {
        u32 noff = pb_ptr[i].new_off;
        u64 v = ((noff & 0x80000000u) != 0u)
            ? (pb_lo + (u64)(noff & 0x7FFFFFFFu))
            : (pb_block_at + (u64)noff);
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + (u64)pb_ptr[i].va, &v, 8u, 1);
    }
    for (u64 i = 0; i < n_t; i++) {
        if (done_t[i]) { tv = pb_trees[i].new; undo_bad |= !pb_put("tree node ", pb_node[i], pb_node[i] + 0x24u, &tv, 4u, 1); }
    }
    for (u64 i = 0; i < n_ds; i++) {
        if (done_ds[i]) {
            undo_bad |= !pb_put(pb_ds[i].kind == 2 ? "data label " : "data site ",
                                pb_ds[i].off, pb_lo + pb_ds[i].off,
                                pb_ds[i].kind == 2 ? pb_got_ds[i] : pb_ds[i].changed, pb_ds[i].len, 1);
        }
    }
    for (u64 i = 0; i < n_s0; i++) {
        if (done_s0[i]) undo_bad |= !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].changed, pb_s0[i].len, 1);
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
static void focus_rack_loader_ctor(void) {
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
