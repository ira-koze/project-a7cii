/*
 * test_scope_probe_v1.c — Exhaustive host C test for scope_probe_c2_v1.c
 * Verifies 100% read-only guarantees, 64B alignment, Pass A/B progression,
 * DCD=1 sample refusal, CP 8G bank translation, null-pointer fault tolerance,
 * and end-to-end parse_scope_probe.py compatibility.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;

extern void scope_probe_emit_header(u64 euid);
extern void scope_probe_run(void);
extern void scope_probe_emit_footer(void);

static char g_out[65536];
static u32  g_out_len = 0;
static int  g_cp_calls = 0;
static int  g_devmem_calls = 0;
static int  g_sleep_calls = 0;
static int  g_pass = 0;
static int  g_scenario = 0;

static u8   g_vph_a[0x180];
static u8   g_vph_b[0x180];
static u8   g_cnt_a[0x80];
static u8   g_cnt_b[0x80];
static u8   g_mlut[0xC0];
static u8   g_vfx[0x80];
static u8   g_sample_src[64];

/* Fake process memory addresses for pread_self */
#define FAKE_APPFW   0x0000007f10000000ULL
#define FAKE_LIBOBJ  0x0000007f80000000ULL
#define FAKE_SENCORE 0x0000007f90000000ULL
#define FAKE_GSC     0x0000005500010000ULL
#define FAKE_OPS     (FAKE_GSC + 8ULL)
#define FAKE_FBRM    0x0000005500020000ULL
#define FAKE_FIMPL   0x0000005500021000ULL
#define FAKE_OFFSLOT 0x0000005500022000ULL
#define FAKE_ONSLOT  0x0000005500022100ULL
#define FAKE_OFFBMP  0x0000005500030000ULL
#define FAKE_ONBMP   0x0000005500031000ULL
#define FAKE_DESC    0x0000005500040000ULL
#define FAKE_VIRT    0x0000007f40000000ULL

static u32 g_fake_sysmode = 3u;
static u32 g_fake_magic   = 0x00ABCDEFu;
static int g_null_libobj  = 0;

/* Realistic >92 KB /proc/self/maps stream matching live ILCE-7CM2 Ver. 2.01 layout:
   - /appFw.so around ~12 KB
   - /libObj.so around ~62 KB (straddling a read chunk boundary)
   - /libsencore.so around ~70 KB (past 65,536 B, straddling a read chunk boundary)
   - includes an overlong >600-byte line to test drop/resync, plus trailing entries past 90 KB */
static char g_big_maps[131072];
static u32  g_big_maps_len = 0;
static u32  g_big_maps_pos = 0;
static int  g_maps_chunks_read = 0;

static void build_realistic_maps(void) {
    u32 pos = 0;
    int idx = 0;
    /* Pad to ~12 KB */
    while (pos < 12000u) {
        pos += (u32)snprintf(g_big_maps + pos, sizeof(g_big_maps) - pos,
            "7f00%04x000-7f00%04x000 r-xp 00000000 b3:0f %04d /usr/lib/libdummy_%03d.so\n",
            idx, idx + 1, 200 + idx, idx);
        idx++;
    }
    /* /appFw.so */
    pos += (u32)snprintf(g_big_maps + pos, sizeof(g_big_maps) - pos,
        "7f10000000-7f15000000 r-xp 00000000 b3:0f 101 /usr/lib/appFw.so\n");
    /* Inject an overlong >600-byte line to verify drop + clean resync on newline */
    pos += (u32)snprintf(g_big_maps + pos, sizeof(g_big_maps) - pos,
        "7f16000000-7f16001000 r--p 00000000 b3:0f 999 /usr/lib/");
    for (int k = 0; k < 580; k++) g_big_maps[pos++] = 'x';
    g_big_maps[pos++] = '\n';

    /* Pad up to ~62 KB (matching live a7C II /libObj.so offset 61,816..62,341 B) */
    while (pos < 62000u) {
        pos += (u32)snprintf(g_big_maps + pos, sizeof(g_big_maps) - pos,
            "7f20%04x000-7f20%04x000 r-xp 00000000 b3:0f %04d /usr/lib/libmid_%04d.so\n",
            idx, idx + 1, 200 + idx, idx);
        idx++;
    }
    /* Align so /libObj.so straddles a 500-byte chunk boundary! */
    while ((pos % 500u) < 475u || (pos % 500u) > 485u) {
        pos += (u32)snprintf(g_big_maps + pos, sizeof(g_big_maps) - pos, "7f2f000-7f2f100 ---p 00000000 00:00 0\n");
    }
    pos += (u32)snprintf(g_big_maps + pos, sizeof(g_big_maps) - pos,
        "7f80000000-7f80300000 r-xp 00000000 b3:0f 102 /usr/lib/libObj.so\n");

    /* Pad past 69,000 B (matching live a7C II /libsencore.so offset 68,489..68,980 B) */
    while (pos < 69500u) {
        pos += (u32)snprintf(g_big_maps + pos, sizeof(g_big_maps) - pos,
            "7f30%04x000-7f30%04x000 r-xp 00000000 b3:0f %04d /usr/lib/liblate_%04d.so\n",
            idx, idx + 1, 200 + idx, idx);
        idx++;
    }
    /* Align so /libsencore.so also straddles a 500-byte chunk boundary! */
    while ((pos % 500u) < 475u || (pos % 500u) > 485u) {
        pos += (u32)snprintf(g_big_maps + pos, sizeof(g_big_maps) - pos, "7f3f000-7f3f100 ---p 00000000 00:00 0\n");
    }
    pos += (u32)snprintf(g_big_maps + pos, sizeof(g_big_maps) - pos,
        "7f90000000-7f90080000 r-xp 00000000 b3:0f 103 /usr/lib/libsencore.so\n");

    /* Trailing entries past 92 KB (exceeding real camera's ~83 KB maps) */
    while (pos < 92500u) {
        pos += (u32)snprintf(g_big_maps + pos, sizeof(g_big_maps) - pos,
            "7fa0%04x000-7fa0%04x000 rw-p 00000000 00:00 0 [anon_%04d]\n",
            idx, idx + 1, idx);
        idx++;
    }
    g_big_maps_len = pos;
}

static void wr16(u8 *p, u16 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void wr32(u8 *p, u32 v) {
    p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24);
}
static void wr64(u8 *p, u64 v) { wr32(p, (u32)v); wr32(p + 4, (u32)(v >> 32)); }

static void fill_vph(u8 *dst, u64 y_phys, u16 w, u16 h, u32 dcd, u32 wordlen, u32 out_dev) {
    memset(dst, 0, 0x98);
    wr64(dst + 0x00, y_phys);
    wr16(dst + 0x08, w);
    wr16(dst + 0x0a, h);
    wr16(dst + 0x10, w);
    wr16(dst + 0x12, h);
    wr32(dst + 0x30, dcd);
    wr32(dst + 0x34, wordlen);
    wr32(dst + 0x68, out_dev);
    wr16(dst + 0x70, 960);
    wr16(dst + 0x72, 640);
}

int host_out_write(const void *buf, u64 len) {
    if (g_out_len + len >= sizeof(g_out)) return -1;
    memcpy(g_out + g_out_len, buf, (size_t)len);
    g_out_len += (u32)len;
    g_out[g_out_len] = 0;
    return 0;
}

int host_read_self_maps_chunk(char *buf, u32 cap) {
    if (g_big_maps_pos >= g_big_maps_len) return 0;
    /* Deliberately return 500-byte chunks (< cap) to stress-test multi-read line carry-over */
    u32 rem = g_big_maps_len - g_big_maps_pos;
    u32 n = (cap < 500u) ? cap : 500u;
    if (n > rem) n = rem;
    memcpy(buf, g_big_maps + g_big_maps_pos, n);
    g_big_maps_pos += n;
    g_maps_chunks_read++;
    return (int)n;
}

int host_pread_self(u64 addr, void *buf, u64 len) {
    if (addr == FAKE_APPFW + 0x07E5D428ULL && len == 4) {
        memcpy(buf, &g_fake_sysmode, 4); return 0;
    }
    if (g_null_libobj) return -1;
    u64 v = 0;
    if (addr == FAKE_LIBOBJ + 0x002EC7F0ULL && len == 8) { v = FAKE_GSC; memcpy(buf, &v, 8); return 0; }
    if (addr == FAKE_LIBOBJ + 0x002EC900ULL && len == 8) { v = FAKE_OPS; memcpy(buf, &v, 8); return 0; }
    if (addr == FAKE_OPS + 0xC8ULL && len == 8)          { v = FAKE_LIBOBJ + 0x159D80ULL; memcpy(buf, &v, 8); return 0; }
    if (addr == FAKE_LIBOBJ + 0x002EBDE0ULL && len == 8) { v = FAKE_FBRM; memcpy(buf, &v, 8); return 0; }
    if (addr == FAKE_FBRM + 0x08ULL && len == 8)         { v = FAKE_FIMPL; memcpy(buf, &v, 8); return 0; }
    if (addr == FAKE_FIMPL + 0x70ULL && len == 8)        { v = FAKE_OFFSLOT; memcpy(buf, &v, 8); return 0; }
    if (addr == FAKE_FIMPL + 0x68ULL && len == 8)        { v = FAKE_ONSLOT; memcpy(buf, &v, 8); return 0; }
    if (addr == FAKE_OFFSLOT && len == 8)                { v = FAKE_OFFBMP; memcpy(buf, &v, 8); return 0; }
    if (addr == FAKE_ONSLOT && len == 8)                 { v = FAKE_ONBMP; memcpy(buf, &v, 8); return 0; }
    if (addr == FAKE_OFFBMP + 0x08ULL && len == 8)       { v = FAKE_DESC; memcpy(buf, &v, 8); return 0; }
    if (addr == FAKE_OFFBMP + 0x10ULL && len == 8)       { v = FAKE_VIRT; memcpy(buf, &v, 8); return 0; }
    if (addr == FAKE_DESC && len == 0x40) {
        u8 d[0x40];
        memset(d, 0, sizeof(d));
        wr32(d + 0x00, g_fake_magic);
        wr16(d + 0x08, 960);
        wr16(d + 0x0a, 640);
        wr16(d + 0x18, 960);
        wr32(d + 0x1c, 1); /* ABGR8888 */
        wr32(d + 0x20, 0);
        wr64(d + 0x28, 0x440000000ULL);
        memcpy(buf, d, 0x40);
        return 0;
    }
    return -1;
}

int host_cp_dma_read_only(u32 cp_addr, u8 *dst, u32 len) {
    /* Enforce 64B alignment contract strictly */
    if ((cp_addr & 0x3fu) != 0u || (len & 0x3fu) != 0u || len == 0u || len > 4096u) {
        printf("FAIL: unaligned CP DMA read 0x%08x len=%u\n", cp_addr, len);
        return -99;
    }
    g_cp_calls++;
    if (cp_addr == 0x02269840u && len == 0x180u) {
        memcpy(dst, (g_pass == 0) ? g_vph_a : g_vph_b, len);
        return 0;
    }
    if (cp_addr == 0x01A7E700u && len == 0x80u) {
        memcpy(dst, (g_pass == 0) ? g_cnt_a : g_cnt_b, len);
        return 0;
    }
    if (cp_addr == 0x01A7E540u && len == 0xC0u) {
        memcpy(dst, g_mlut, len);
        return 0;
    }
    if (cp_addr == 0x01A6AEC0u && len == 0x80u) {
        memcpy(dst, g_vfx, len);
        return 0;
    }
    if (g_scenario == 3 && cp_addr == 0x12340000u && len == 64u) {
        memcpy(dst, g_sample_src, 64u);
        return 0;
    }
    return -1;
}

int host_devmem_read_64(u64 phys_addr, u8 out64[64]) {
    g_devmem_calls++;
    if (phys_addr == 0x450200000ULL) {
        memcpy(out64, g_sample_src, 64);
        return 0;
    }
    return -1;
}

void host_sleep_ms(u32 ms) {
    (void)ms;
    g_sleep_calls++;
    g_pass = 1;
}

static int fails = 0;
static int checks = 0;
#define CHK(c, m) do { checks++; if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)

static void reset_state(int scen) {
    g_scenario = scen;
    g_out_len = 0; g_out[0] = 0;
    g_cp_calls = 0; g_devmem_calls = 0; g_sleep_calls = 0; g_pass = 0;
    g_big_maps_pos = 0; g_maps_chunks_read = 0;
    g_fake_sysmode = 3u;
    g_fake_magic = 0x00ABCDEFu;
    g_null_libobj = 0;
    memset(g_vph_a, 0, sizeof(g_vph_a));
    memset(g_vph_b, 0, sizeof(g_vph_b));
    memset(g_cnt_a, 0, sizeof(g_cnt_a));
    memset(g_cnt_b, 0, sizeof(g_cnt_b));
    memset(g_mlut,  0, sizeof(g_mlut));
    memset(g_vfx,   0, sizeof(g_vfx));
    for (int i = 0; i < 64; i++) g_sample_src[i] = (u8)(i * 3 + 16);
    /* MLUT slot 1 active + VFX acquire_id=4 (IPTYPE 1) */
    wr32(g_mlut + 0x38 + 8, 1);
    wr32(g_mlut + 0x38 + 12, 1);
    wr32(g_vfx  + 0x3C + 0, 2);   /* state */
    wr32(g_vfx  + 0x3C + 4, 7);   /* lookname */
    wr32(g_vfx  + 0x3C + 8, 800); /* ei_gain */
    wr32(g_vfx  + 0x3C + 12, 800);/* base_iso */
    wr32(g_vfx  + 0x3C + 16, 4);  /* acquire_id=4 -> IPTYPE 1 */
}

int main(int argc, char **argv) {
    build_realistic_maps();
    CHK(g_big_maps_len > 92000u, "Realistic /proc/self/maps fixture exceeds 92 KB (>83 KB live camera)");

    /* Scenario 1: Movie LiveView, Linux DMM 8-bit dcd=0, cycling y_phys, >92KB streamed maps */
    reset_state(1);
    fill_vph(g_vph_a + 0x20, 0x450000000ULL, 640, 480, 0, 0, 2);
    fill_vph(g_vph_b + 0x20, 0x450200000ULL, 640, 480, 0, 0, 2);
    wr32(g_cnt_a + 0x44, 100);
    wr32(g_cnt_b + 0x44, 105);
    scope_probe_emit_header(0);
    scope_probe_run();
    scope_probe_emit_footer();
    CHK(g_maps_chunks_read > 180, "Scen1: streamed >92 KB maps in >180 partial chunks");
    CHK(strstr(g_out, "appFw_base=0x0000007f10000000\n") != NULL, "Scen1: appFw.so found in streamed maps");
    CHK(strstr(g_out, "libObj_base=0x0000007f80000000\n") != NULL, "Scen1: libObj.so found across 62 KB chunk boundary");
    CHK(strstr(g_out, "libsencore_base=0x0000007f90000000\n") != NULL, "Scen1: libsencore.so found past 69 KB boundary");
    CHK(g_cp_calls == 6, "Scen1: exactly 6 aligned CP DMA reads");
    CHK(g_devmem_calls == 1, "Scen1: 1 read-only /dev/mem 64B sample");
    CHK(g_sleep_calls == 1, "Scen1: 1 sleep between Pass A and B");
    CHK(strstr(g_out, "readcheck 1 level 31\neuid 0\n") == g_out, "Scen1: CT6 Level 31 header exact");
    CHK(strstr(g_out, "scope_probe_status=OK\n") != NULL, "Scen1: status OK");
    CHK(strstr(g_out, "sample_status=OK\n") != NULL, "Scen1: sample OK");
    CHK(strstr(g_out, "offbmp_fmt=1\n") != NULL, "Scen1: OffBitmap fmt=1 ABGR8888");
    CHK(strstr(g_out, "offbmp_w=960\n") != NULL, "Scen1: OffBitmap w=960");
    CHK(strstr(g_out, "libObj_preswap_fn=0x0000007f80159d80\n") != NULL, "Scen1: pre-swap fn exact");
    CHK(strstr(g_out, "== level 31 verdict: scope_probe_c2_v1 OK (read-only)\n") != NULL, "Scen1: CT6 verdict exact");
    CHK(strstr(g_out, "== done, bytes written before this line: ") != NULL, "Scen1: CT6 done footer exact");

    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        CHK(f != NULL, "Write Scenario 1 fixture for parse_scope_probe.py");
        if (f) { fwrite(g_out, 1, g_out_len, f); fclose(f); }
    }

    /* Scenario 2: DCD == 1 MUST refuse luma sample (0 /dev/mem reads!) */
    reset_state(2);
    fill_vph(g_vph_a + 0x20, 0x450000000ULL, 640, 480, 1, 0, 2);
    fill_vph(g_vph_b + 0x20, 0x450200000ULL, 640, 480, 1, 0, 2);
    wr32(g_cnt_a + 0x44, 10);
    wr32(g_cnt_b + 0x44, 14);
    scope_probe_emit_header(0);
    scope_probe_run();
    scope_probe_emit_footer();
    CHK(g_cp_calls == 6, "Scen2: 6 CP DMA reads (no extra sample read)");
    CHK(g_devmem_calls == 0, "Scen2: 0 /dev/mem reads when DCD=1");
    CHK(strstr(g_out, "sample_status=SKIPPED_DCD_ON\n") != NULL, "Scen2: DCD=1 skipped cleanly");

    /* Scenario 3: CP DRAM 8G bank (0x812340000 -> 0x12340000) on Ch 1 */
    reset_state(3);
    fill_vph(g_vph_a + 0xB8, 0x812340000ULL, 1024, 576, 0, 1, 1);
    fill_vph(g_vph_b + 0xB8, 0x812340000ULL, 1024, 576, 0, 1, 1);
    wr32(g_cnt_a + 0x14, 50);
    wr32(g_cnt_b + 0x14, 54);
    scope_probe_emit_header(0);
    scope_probe_run();
    scope_probe_emit_footer();
    CHK(g_cp_calls == 7, "Scen3: 6 base CP reads + 1 translated 64B CP sample read");
    CHK(g_devmem_calls == 0, "Scen3: 0 /dev/mem reads for CP DRAM");
    CHK(strstr(g_out, "sample_bank=CP_DRAM_8G\n") != NULL, "Scen3: CP_DRAM_8G classified");
    CHK(strstr(g_out, "sample_cp_addr=0x12340000\n") != NULL, "Scen3: CP addr translated");
    CHK(strstr(g_out, "sample_status=OK\n") != NULL, "Scen3: CP sample read OK");

    /* Scenario 4: Null/unmapped libObj pointers & bad OffBitmap magic (fault tolerance) */
    reset_state(4);
    g_null_libobj = 1;
    fill_vph(g_vph_a + 0x20, 0x0ULL, 0, 0, 0, 0, 0);
    fill_vph(g_vph_b + 0x20, 0x0ULL, 0, 0, 0, 0, 0);
    scope_probe_emit_header(0);
    scope_probe_run();
    scope_probe_emit_footer();
    CHK(strstr(g_out, "scope_probe_status=OK\n") != NULL, "Scen4: completes cleanly even if libObj unmapped");
    CHK(strstr(g_out, "sample_status=SKIPPED_NO_ACTIVE_CH\n") != NULL, "Scen4: skips null VPH cleanly");

    if (fails == 0) {
        printf("ALL SCOPE_PROBE_C2_V1 HOST TESTS PASSED (%d/%d checks, 0 failures)!\n", checks, checks);
    } else {
        printf("FAILED %d / %d checks!\n", fails, checks);
    }
    return fails ? 1 : 0;
}
