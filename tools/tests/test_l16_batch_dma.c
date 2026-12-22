/*
 * test_l16_batch_dma.c — Host C verification of batched Level 16 / 17 DMA in readcheck.c.
 *
 * Compiled with -O2 -Wall -Wextra -Werror -DWORDS_H='"expected_words_<design>.h"'
 * Tests the exact coalescing algorithm, DMA bounds, write-ordering invariants,
 * refusal paths, partial-already-applied batches, race-in-pass-2, dropped-write rollback,
 * UNDO INCOMPLETE reporting, output regex contract, and DMA call reduction.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t  u8;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int64_t  i64;

#ifndef WORDS_H
#error "Pass -DWORDS_H=\"expected_words_<design>.h\""
#endif
#include WORDS_H

#define CP_PAGE    4096U
#define L16_CHUNK  512U
#define CP_LO      0x108000ULL
#define CP_HI      0x10000000ULL
#define N_WORDS    ((u32)(sizeof ram_words / sizeof ram_words[0]))
#define N_GUARDS   ((u32)(sizeof ram_guards / sizeof ram_guards[0]))

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d [%s]: %s\n", __FILE__, __LINE__, WORDS_DESIGN, #cond); \
        exit(1); \
    } \
} while (0)

/* ------------------------------------------------------------------ mock coprocessor RAM (sparse 4 KB pages) */
#define MAX_PAGES 256
struct page { u32 base; u8 data[4096]; };
static struct page g_pages[MAX_PAGES];
static u32 g_npages;

static void mem_reset(void) { g_npages = 0; }

static u8 *mem_page(u32 addr)
{
    u32 base = addr & ~0xFFFU;
    for (u32 i = 0; i < g_npages; i++)
        if (g_pages[i].base == base) return g_pages[i].data;
    CHECK(g_npages < MAX_PAGES);
    g_pages[g_npages].base = base;
    /* Fill untouched bytes with deterministic non-zero pattern (except zero guards/caves set below) */
    for (u32 k = 0; k < 4096; k++) g_pages[g_npages].data[k] = (u8)((base >> 12) ^ (k * 37U) ^ 0xA5U);
    return g_pages[g_npages++].data;
}

static void mem_write_raw(u32 addr, const u8 *src, u32 n)
{
    for (u32 i = 0; i < n; i++) mem_page(addr + i)[(addr + i) & 0xFFFU] = src[i];
}

static void mem_read_raw(u32 addr, u8 *dst, u32 n)
{
    for (u32 i = 0; i < n; i++) dst[i] = mem_page(addr + i)[(addr + i) & 0xFFFU];
}

static void mem_load_design(int applied)
{
    mem_reset();
    for (u32 k = 0; k < N_GUARDS; k++)
        mem_write_raw(ram_guards[k].address, ram_guards[k].bytes, ram_guards[k].len);
    for (u32 i = 0; i < N_WORDS; i++)
        mem_write_raw(ram_words[i].address, applied ? ram_words[i].changed : ram_words[i].stock, 4);
}

/* Snapshot of entire mock RAM for byte-exact restoration/untouched-byte checks */
static struct page g_snap[MAX_PAGES];
static u32 g_snap_n;
static void mem_snapshot(void) { g_snap_n = g_npages; memcpy(g_snap, g_pages, g_npages * sizeof g_pages[0]); }

static int is_site_byte(u32 addr, u8 val)
{
    for (u32 i = 0; i < N_WORDS; i++) {
        u32 a = ram_words[i].address;
        if (addr >= a && addr < a + 4) {
            u32 o = addr - a;
            return (val == ram_words[i].stock[o] || val == ram_words[i].changed[o]);
        }
    }
    return 0;
}

static int line_has_word(u32 line_addr)
{
    for (u32 i = 0; i < N_WORDS; i++) {
        u32 wlo = ram_words[i].address & ~63U;
        u32 whi = (ram_words[i].address + 4 + 63U) & ~63U;
        if (line_addr >= wlo && line_addr < whi) return 1;
    }
    return 0;
}

static int mem_equals_snapshot(void)
{
    if (g_npages != g_snap_n) return 0;
    for (u32 i = 0; i < g_npages; i++) {
        if (g_pages[i].base != g_snap[i].base) return 0;
        if (memcmp(g_pages[i].data, g_snap[i].data, 4096) != 0) return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ mock output + DMA tracker */
static char g_out[512 * 1024];
static size_t g_out_len;
static void out_reset(void) { g_out_len = 0; g_out[0] = 0; }
static void puts_(const char *s)
{
    size_t n = strlen(s);
    CHECK(g_out_len + n + 1 < sizeof g_out);
    memcpy(g_out + g_out_len, s, n);
    g_out_len += n;
    g_out[g_out_len] = 0;
}
static void putnum(i64 v)
{
    char tmp[32];
    snprintf(tmp, sizeof tmp, "%lld", (long long)v);
    puts_(tmp);
}
static void put32(const char *what, u32 v)
{
    char tmp[64];
    snprintf(tmp, sizeof tmp, "%s 0x%08x", what, v);
    puts_(tmp);
}
static void say_word(const char *what, const struct ram_word *s) { put32(what, s->address); puts_(": "); }

static u8 g_dma_buf[CP_PAGE];
static const u64 MOCK_PHYS = 0x412340000ULL;
static u8 *l16_buf = g_dma_buf;
static u64 l16_phys = MOCK_PHYS;

static u32 g_reads, g_writes, g_max_xfer;
static u32 g_lose_write;           /* if >0, drop the N-th write silently */
static u32 g_fail_write;           /* if >0, return rc=1 on the N-th write */
static u32 g_fail_read;            /* if >0, return rc=1 on the N-th read */
static u32 g_mutate_on_read;       /* if >0, corrupt g_mutate_addr right before the N-th read */
static u32 g_mutate_addr;

/* Write ordering log: track every written range */
struct wlog_entry { u32 base, len; };
static struct wlog_entry g_wlog[1024];
static u32 g_wlog_n;

static void dma_reset(void)
{
    g_reads = g_writes = g_max_xfer = 0;
    g_lose_write = g_fail_write = g_fail_read = g_mutate_on_read = g_mutate_addr = 0;
    g_wlog_n = 0;
}

static u32 sen_dma_transfer(u32 dir, u64 src, u64 dst, u32 size)
{
    CHECK(dir == 0 || dir == 1);
    u64 cp = (dir == 0) ? src : dst;
    u64 buf = (dir == 0) ? dst : src;
    CHECK(buf == MOCK_PHYS);
    CHECK((cp & 63ULL) == 0 && (size & 63U) == 0);
    CHECK(size > 0 && size <= CP_PAGE);
    CHECK(cp >= CP_LO && cp + size <= CP_HI);
    if (size > g_max_xfer) g_max_xfer = size;

    if (dir == 0) {
        g_reads++;
        if (g_mutate_on_read && g_reads == g_mutate_on_read) {
            const u8 poison[4] = { 0xDE, 0xAD, 0xBE, 0xEF };
            mem_write_raw(g_mutate_addr, poison, 4);
        }
        if (g_fail_read && g_reads == g_fail_read) return 1;
        mem_read_raw((u32)cp, g_dma_buf, size);
        return 0;
    } else {
        CHECK(size <= L16_CHUNK);
        /* Verify EVERY 64B cache line touched contains at least one listed ram_word! */
        for (u32 off = 0; off < size; off += 64)
            CHECK(line_has_word((u32)cp + off));
        /* Verify ONLY listed site bytes change, and only to stock or target byte! */
        u8 now[CP_PAGE];
        mem_read_raw((u32)cp, now, size);
        for (u32 k = 0; k < size; k++) {
            if (g_dma_buf[k] != now[k])
                CHECK(is_site_byte((u32)cp + k, g_dma_buf[k]));
        }
        g_writes++;
        CHECK(g_wlog_n < 1024);
        g_wlog[g_wlog_n].base = (u32)cp;
        g_wlog[g_wlog_n].len = size;
        g_wlog_n++;
        if (g_fail_write && g_writes == g_fail_write) return 1;
        if (g_lose_write && g_writes == g_lose_write) return 0; /* silent drop! */
        mem_write_raw((u32)cp, g_dma_buf, size);
        return 0;
    }
}

/* ------------------------------------------------------------------ exact readcheck.c L16/L17 logic */
struct l16_batch { u32 start, end, base, len; };

static const u8 *cp_read(u64 addr, u32 len)
{
    u64 base = addr & ~63ULL, end = (addr + len + 63ULL) & ~63ULL;
    if (addr < CP_LO || addr + len > CP_HI || end - base > CP_PAGE) return 0;
    u32 n = (u32)(end - base);
    for (u32 i = 0; i < n; i++) l16_buf[i] = 0xee;
    if (sen_dma_transfer(0, base, l16_phys, n)) return 0;
    return l16_buf + (addr - base);
}

static int cp_write_lines(u64 base, u32 n)
{
    if ((base & 63ULL) || (n & 63U) || !n || n > CP_PAGE || base < CP_LO || base + n > CP_HI) return 1;
    return sen_dma_transfer(1, l16_phys, base, n) != 0;
}

static int word_buf_state_dir(const struct ram_word *s, const u8 *p, int is_l16)
{
    const u8 *f = is_l16 ? s->stock : s->changed;
    const u8 *t = is_l16 ? s->changed : s->stock;
    int from = 1, to = 1;
    for (u32 i = 0; i < 4; i++) { if (p[i] != f[i]) from = 0; if (p[i] != t[i]) to = 0; }
    return to ? 1 : from ? 0 : 2;
}

static u32 l16_plan_batches(const struct ram_word *w, u32 n_words, struct l16_batch *out)
{
    u32 nb = 0, i = 0;
    while (i < n_words) {
        u64 a0 = w[i].address;
        if (a0 < CP_LO || a0 + 4 > CP_HI) {
            out[nb].start = i; out[nb].end = i + 1;
            out[nb].base = (u32)a0; out[nb].len = 4;
            nb++; i++;
            continue;
        }
        u64 lo = a0 & ~63ULL, hi = (a0 + 4ULL + 63ULL) & ~63ULL;
        u32 j = i + 1;
        while (j < n_words) {
            u64 aj = w[j].address;
            if (aj < CP_LO || aj + 4 > CP_HI) break;
            u64 wlo = aj & ~63ULL, whi = (aj + 4ULL + 63ULL) & ~63ULL;
            if (wlo > hi || whi < lo) break;
            u64 nlo = wlo < lo ? wlo : lo;
            u64 nhi = whi > hi ? whi : hi;
            if (nhi - nlo > L16_CHUNK) break;
            lo = nlo; hi = nhi;
            j++;
        }
        out[nb].start = i; out[nb].end = j;
        out[nb].base = (u32)lo; out[nb].len = (u32)(hi - lo);
        nb++;
        i = j;
    }
    return nb;
}

static void run_level(int level)
{
    int is_l16 = (level == 16);
    const char *verb = is_l16 ? "apply" : "put back";
    u8 done[N_WORDS];
    u8 batch_mask[N_WORDS];
    struct l16_batch batches[N_WORDS];
    memset(done, 0, sizeof done);
    memset(batch_mask, 0, sizeof batch_mask);

    out_reset();
    puts_("readcheck 1 level "); putnum(level); puts_("\neuid 0\n");
    puts_("== level "); putnum(level); puts_(": "); puts_(verb); puts_(" the words of " WORDS_DESIGN "\n");

    for (u32 k = 0; k < N_GUARDS; k++) {
        const struct ram_guard *g = &ram_guards[k];
        const u8 *p = cp_read(g->address, g->len);
        if (!p) { put32("!! the bytes at", g->address); puts_(" could not be read; nothing is written\n"); goto out; }
        for (u32 j = 0; j < g->len; j++)
            if (p[j] != g->bytes[j]) { put32("!! the bytes at", g->address); puts_(" are not as expected; nothing is written\n"); goto out; }
    }
    puts_("checks passed: the bytes beside the sites are as expected\n");
    u32 nb = l16_plan_batches(ram_words, N_WORDS, batches);

    puts_("pass 1: read every site; nothing is written unless all are as expected\n");
    u32 todo = 0;
    for (u32 bi = 0; bi < nb; bi++) {
        const struct l16_batch *b = &batches[bi];
        const u8 *buf = cp_read(b->base, b->len);
        if (!buf) { say_word("site", &ram_words[b->start]); puts_("!! read failed; nothing is written\n"); goto out; }
        for (u32 i = b->start; i < b->end; i++) {
            const struct ram_word *s = &ram_words[i];
            say_word("site", s);
            int st = word_buf_state_dir(s, buf + ((u64)s->address - b->base), is_l16);
            if (st == 0) { puts_("as expected\n"); todo++; }
            else if (st == 1) puts_("already holds the target bytes\n");
            else { puts_("!! holds neither the earlier nor the new bytes; nothing is written\n"); goto out; }
        }
    }
    if (!todo) { puts_("NOTHING TO DO: every site already holds the target bytes\n"); goto out; }

    puts_("pass 2: write, and read each site back\n");
    int failed = 0;
    for (u32 step = 0; step < nb && !failed; step++) {
        u32 bi = is_l16 ? step : (nb - 1 - step);
        const struct l16_batch *b = &batches[bi];
        const u8 *buf = cp_read(b->base, b->len);
        if (!buf) { say_word("site", &ram_words[b->start]); puts_("!! read failed\n"); failed = 1; break; }
        u32 batch_todo = 0, first_todo = b->start;
        for (u32 i = b->start; i < b->end; i++) {
            batch_mask[i] = 0;
            const struct ram_word *s = &ram_words[i];
            int st = word_buf_state_dir(s, buf + ((u64)s->address - b->base), is_l16);
            if (st == 1) continue;
            if (st != 0) { say_word("site", s); puts_("!! no longer holds the bytes it held in pass 1\n"); failed = 1; break; }
            if (!batch_todo) first_todo = i;
            batch_mask[i] = 1;
            batch_todo++;
        }
        if (failed || !batch_todo) continue;
        for (u32 i = b->start; i < b->end; i++) {
            if (!batch_mask[i]) continue;
            const struct ram_word *s = &ram_words[i];
            const u8 *tb = is_l16 ? s->changed : s->stock;
            done[i] = 1;
            u8 *at = l16_buf + ((u64)s->address - b->base);
            for (u32 j = 0; j < 4; j++) at[j] = tb[j];
        }
        if (cp_write_lines(b->base, b->len)) { say_word("site", &ram_words[first_todo]); puts_("!! write failed\n"); failed = 1; break; }
        const u8 *rb = cp_read(b->base, b->len);
        if (!rb) { say_word("site", &ram_words[first_todo]); puts_("!! not as written on read-back\n"); failed = 1; break; }
        for (u32 i = b->start; i < b->end; i++) {
            if (!batch_mask[i]) continue;
            const struct ram_word *s = &ram_words[i];
            say_word("site", s);
            if (word_buf_state_dir(s, rb + ((u64)s->address - b->base), is_l16) != 1) { puts_("!! not as written on read-back\n"); failed = 1; break; }
            puts_("written and read back\n");
        }
    }
    if (!failed) {
        puts_("pass 3: read every site once more\n");
        for (u32 bi = 0; bi < nb; bi++) {
            const struct l16_batch *b = &batches[bi];
            const u8 *buf = cp_read(b->base, b->len);
            if (!buf) {
                for (u32 i = b->start; i < b->end; i++) { say_word("site", &ram_words[i]); puts_("!! does not hold the target bytes\n"); }
                failed = 1;
                continue;
            }
            for (u32 i = b->start; i < b->end; i++) {
                const struct ram_word *s = &ram_words[i];
                if (word_buf_state_dir(s, buf + ((u64)s->address - b->base), is_l16) != 1) {
                    say_word("site", s); puts_("!! does not hold the target bytes\n"); failed = 1;
                }
            }
        }
    }
    if (!failed) { puts_("DONE: every site holds the target bytes ("); puts_(verb); puts_(")\n"); goto out; }

    puts_("undo: every site this run touched gets its earlier bytes back\n");
    int left = 0;
    for (u32 step = nb; step > 0; step--) {
        u32 bi = is_l16 ? (step - 1) : (nb - step);
        const struct l16_batch *b = &batches[bi];
        u32 any_done = 0;
        for (u32 i = b->start; i < b->end; i++) if (done[i]) any_done++;
        if (!any_done) continue;
        int bad = !cp_read(b->base, b->len);
        if (!bad) {
            for (u32 i = b->start; i < b->end; i++) {
                if (!done[i]) continue;
                const struct ram_word *s = &ram_words[i];
                const u8 *fb = is_l16 ? s->stock : s->changed;
                u8 *at = l16_buf + ((u64)s->address - b->base);
                for (u32 j = 0; j < 4; j++) at[j] = fb[j];
            }
            bad = cp_write_lines(b->base, b->len);
        }
        const u8 *rb = bad ? 0 : cp_read(b->base, b->len);
        for (u32 i = b->start; i < b->end; i++) {
            if (!done[i]) continue;
            const struct ram_word *s = &ram_words[i];
            say_word("undo", s);
            if (!rb || word_buf_state_dir(s, rb + ((u64)s->address - b->base), is_l16) != 0) { puts_("!! NOT PUT BACK\n"); left++; }
            else puts_("put back and read back\n");
        }
    }
    puts_(left ? "!! UNDO INCOMPLETE. Cold boot the camera (battery out) before anything else.\n"
               : "NOT DONE: a step failed; every site this run touched was put back\n");
out:
    puts_("buffer released\n");
    puts_("== done, bytes written before this line: "); putnum((i64)g_out_len); puts_("\n");
}

static u32 count_substr(const char *hay, const char *needle)
{
    u32 c = 0;
    size_t nl = strlen(needle);
    for (const char *p = hay; (p = strstr(p, needle)) != NULL; p += nl) c++;
    return c;
}

static int is_cave_addr(u32 a) { return a >= 0x00c2f400U && a < 0x00c30000U; }
static int is_hook_addr(u32 a)
{
    if ((a >= 0x004d43b0U && a <= 0x004d43d4U) || a == 0x004be72cU || a == 0x00273220U) return 1;
    /* In og_multi_cp_{c2,pal_c2}_v1, 0x004c0e20 branches to cave 0x00c2fe00 (inline patch in og57cp/ogan69cp). */
    if (strncmp(WORDS_DESIGN, "og_multi_cp_", 12) == 0 && a >= 0x004c0e14U && a <= 0x004c0e2cU) return 1;
    return 0;
}

static int mem_all_state(int applied)
{
    for (u32 i = 0; i < N_WORDS; i++) {
        u8 cur[4];
        mem_read_raw(ram_words[i].address, cur, 4);
        if (memcmp(cur, applied ? ram_words[i].changed : ram_words[i].stock, 4) != 0) return 0;
    }
    return 1;
}

int main(void)
{
    struct l16_batch batches[N_WORDS];
    u32 nb = l16_plan_batches(ram_words, N_WORDS, batches);
    CHECK(nb > 0 && nb <= 20);
    /* Verify batches cover [0, N_WORDS) contiguously without overlaps or drops */
    u32 cur = 0;
    for (u32 bi = 0; bi < nb; bi++) {
        CHECK(batches[bi].start == cur && batches[bi].end > batches[bi].start);
        CHECK((batches[bi].base & 63U) == 0 && (batches[bi].len & 63U) == 0);
        CHECK(batches[bi].len > 0 && batches[bi].len <= L16_CHUNK);
        cur = batches[bi].end;
    }
    CHECK(cur == N_WORDS);

    /* 1. Stock -> Level 16 apply */
    mem_load_design(0);
    mem_snapshot();
    dma_reset();
    run_level(16);
    u32 apply_reads = g_reads, apply_writes = g_writes, apply_total = g_reads + g_writes;
    u32 old_total = N_GUARDS + 6U * N_WORDS;
    size_t apply_out_bytes = g_out_len;
    CHECK(strstr(g_out, "\nchecks passed: the bytes beside the sites are as expected\n") != NULL);
    CHECK(strstr(g_out, "\nDONE: every site holds the target bytes (apply)\n") != NULL);
    CHECK(strstr(g_out, "\n!! ") == NULL && strstr(g_out, "UNDO INCOMPLETE") == NULL);
    CHECK(count_substr(g_out, ": as expected\n") == N_WORDS);
    CHECK(count_substr(g_out, ": written and read back\n") == N_WORDS);
    CHECK(mem_all_state(1));
    CHECK(apply_writes == nb);
    CHECK(apply_total == N_GUARDS + 5U * nb);
    CHECK(apply_out_bytes < 100 * 1024); /* <100 KB level16 output (plus ~95 KB level1 << 1 MiB TOTAL_CAP) */
    /* Verify ALL cave writes finished strictly BEFORE ANY branch hook write! */
    int last_cave_idx = -1, first_hook_idx = 999999;
    for (u32 wi = 0; wi < g_wlog_n; wi++) {
        for (u32 a = g_wlog[wi].base; a < g_wlog[wi].base + g_wlog[wi].len; a += 4) {
            if (is_cave_addr(a)) last_cave_idx = (int)wi;
            if (is_hook_addr(a) && (int)wi < first_hook_idx) first_hook_idx = (int)wi;
        }
    }
    CHECK(last_cave_idx >= 0 && first_hook_idx < 999999 && last_cave_idx < first_hook_idx);

    /* 2. Already applied -> Level 16 again (NOTHING TO DO, 0 writes) */
    dma_reset();
    run_level(16);
    CHECK(strstr(g_out, "\nNOTHING TO DO: every site already holds the target bytes\n") != NULL);
    CHECK(count_substr(g_out, ": already holds the target bytes\n") == N_WORDS);
    CHECK(g_writes == 0);
    CHECK(mem_all_state(1));

    /* 3. Applied -> Level 17 put back (hooks restored strictly BEFORE caves zeroed!) */
    dma_reset();
    run_level(17);
    CHECK(strstr(g_out, "\nDONE: every site holds the target bytes (put back)\n") != NULL);
    CHECK(count_substr(g_out, ": as expected\n") == N_WORDS);
    CHECK(count_substr(g_out, ": written and read back\n") == N_WORDS);
    CHECK(mem_all_state(0));
    CHECK(mem_equals_snapshot());
    int last_hook_idx = -1, first_cave_idx = 999999;
    for (u32 wi = 0; wi < g_wlog_n; wi++) {
        for (u32 a = g_wlog[wi].base; a < g_wlog[wi].base + g_wlog[wi].len; a += 4) {
            if (is_hook_addr(a)) last_hook_idx = (int)wi;
            if (is_cave_addr(a) && (int)wi < first_cave_idx) first_cave_idx = (int)wi;
        }
    }
    CHECK(last_hook_idx >= 0 && first_cave_idx < 999999 && last_hook_idx < first_cave_idx);

    /* 4. Partial-already-applied mid-batch (first half of words already written) */
    mem_load_design(0);
    u32 partial = N_WORDS / 2U;
    CHECK(partial > 0 && partial < N_WORDS);
    for (u32 i = 0; i < partial; i++) mem_write_raw(ram_words[i].address, ram_words[i].changed, 4);
    dma_reset();
    run_level(16);
    CHECK(strstr(g_out, "\nDONE: every site holds the target bytes (apply)\n") != NULL);
    CHECK(count_substr(g_out, ": already holds the target bytes\n") == partial);
    CHECK(count_substr(g_out, ": as expected\n") == N_WORDS - partial);
    CHECK(count_substr(g_out, ": written and read back\n") == N_WORDS - partial);
    CHECK(mem_all_state(1));

    /* 5. Every ram_guard wrong -> refused with 0 writes */
    for (u32 k = 0; k < N_GUARDS; k++) {
        mem_load_design(0);
        u8 b = 0;
        mem_read_raw(ram_guards[k].address, &b, 1);
        b ^= 1;
        mem_write_raw(ram_guards[k].address, &b, 1);
        mem_snapshot();
        dma_reset();
        run_level(16);
        CHECK(g_writes == 0);
        CHECK(strstr(g_out, "are not as expected; nothing is written\n") != NULL);
        CHECK(mem_equals_snapshot());
    }

    /* 6. Foreign word at start, mid-batch, and last word -> refused with 0 writes */
    u32 foreign_idx[3] = { 0, N_WORDS / 2, N_WORDS - 1 };
    for (u32 fi = 0; fi < 3; fi++) {
        mem_load_design(0);
        u32 idx = foreign_idx[fi];
        u8 bad[4] = { 0xDE, 0xAD, 0xBE, 0xEF };
        mem_write_raw(ram_words[idx].address, bad, 4);
        mem_snapshot();
        dma_reset();
        run_level(16);
        CHECK(g_writes == 0);
        CHECK(strstr(g_out, "!! holds neither the earlier nor the new bytes; nothing is written\n") != NULL);
        CHECK(mem_equals_snapshot());
    }

    /* 7. Dropped write (lose = 1, mid, last) -> detected on readback, rolled back byte-for-byte to stock! */
    u32 lose_cases[3] = { 1, nb / 2 + 1, nb };
    for (u32 ci = 0; ci < 3; ci++) {
        mem_load_design(0);
        mem_snapshot();
        dma_reset();
        g_lose_write = lose_cases[ci];
        run_level(16);
        CHECK(strstr(g_out, "\nNOT DONE: a step failed; every site this run touched was put back\n") != NULL);
        CHECK(strstr(g_out, "UNDO INCOMPLETE") == NULL);
        CHECK(mem_equals_snapshot());
        /* On last-batch failure (hooks touched!), undo must restore hooks before zeroing caves */
        if (lose_cases[ci] == nb) {
            CHECK(g_wlog_n == 2 * nb);
            int u_last_hook = -1, u_first_cave = 999999;
            for (u32 wi = nb; wi < g_wlog_n; wi++) {
                for (u32 a = g_wlog[wi].base; a < g_wlog[wi].base + g_wlog[wi].len; a += 4) {
                    if (is_hook_addr(a)) u_last_hook = (int)wi;
                    if (is_cave_addr(a) && (int)wi < u_first_cave) u_first_cave = (int)wi;
                }
            }
            CHECK(u_last_hook >= 0 && u_first_cave < 999999 && u_last_hook < u_first_cave);
        }
    }

    /* 8. Race mutation between Pass 1 and Pass 2 -> rolls back prior batches cleanly! */
    mem_load_design(0);
    mem_snapshot();
    dma_reset();
    u32 race_bi = (nb > 2U) ? 2U : (nb - 1U);
    CHECK(race_bi >= 1U && race_bi < nb);
    /* Pass 0 = N_GUARDS reads, Pass 1 = nb reads, Pass 2 batches 0..race_bi-1 = 2*race_bi reads, batch race_bi read #1 = +1 */
    g_mutate_on_read = N_GUARDS + nb + 2U * race_bi + 1U;
    g_mutate_addr = ram_words[batches[race_bi].start].address;
    run_level(16);
    CHECK(strstr(g_out, "!! no longer holds the bytes it held in pass 1\n") != NULL);
    CHECK(strstr(g_out, "\nNOT DONE: a step failed; every site this run touched was put back\n") != NULL);
    /* Restore the race-injected word and verify every single other byte matches stock snapshot */
    mem_write_raw(g_mutate_addr, ram_words[batches[race_bi].start].stock, 4);
    CHECK(mem_equals_snapshot());

    /* 9. Undo failure -> reports UNDO INCOMPLETE */
    mem_load_design(0);
    dma_reset();
    g_lose_write = 1;
    g_fail_write = 2; /* fail the undo write */
    run_level(16);
    CHECK(strstr(g_out, "!! UNDO INCOMPLETE.") != NULL);

    printf("PASS %-24s | words=%3u guards=%2u | batches=%2u | DMA %4u -> %2u (%.1fx, reads=%u writes=%u, max=%uB) | l16_out=%uB\n",
           WORDS_DESIGN, N_WORDS, N_GUARDS, nb, old_total, apply_total,
           (double)old_total / (double)apply_total, apply_reads, apply_writes, g_max_xfer, (unsigned)apply_out_bytes);
    return 0;
}
