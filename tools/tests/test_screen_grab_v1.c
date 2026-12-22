/*
 * test_screen_grab_v1.c — Host verification suite for Wave 19b screen_grab_c2_v1.c
 *
 * Proves:
 *   1. F-04: Streaming /proc/self/maps scanner finds appFw.so & libObj.so past 95 KB (> 64 KB cliff!).
 *   2. F-03: read_top_sid_safe mirrors exact ScreenManager view9/ctrl3/sid3 z-order across LiveView,
 *            Main Menu (0x2e1), Caution Dialog (group 1), and System Screen (group 2).
 *   3. F-02: dump_prc_liveview decodes real Ver. 2.01 Adam ring (+0x20, widx +0x1c0, stride 0x68,
 *            level stride 0x10, u64 phys + cw/h/vw/vh) for both Linux DRAM (0x4_...) & CP DRAM
 *            (0x5_... / 0x8_...), falls back to LC PRC, skips Playback (sysmode=1), and safely
 *            probes USB Mass Storage (sysmode=4 -> prc_l1_usb / lc_l0_usb / none_in_usb).
 *   4. F-13b: dump_peer_block finds scope_osd header across block_off=0x76e4 (7 pages back) and
 *             focus_rack across block_off=0x2468 (2 pages back, via leaf+0x70 fallback).
 *   5. F-20c: dump_osd_offbitmap rejects rowpx < w and cleanly RLE-encodes valid RGBA4444 frames.
 *   6. Wave 19b: vma_is_readable() validates real /dev/mem rw-s VMAs (>95 KB offset, bounds, perms,
 *                overflow), dump_osd_offbitmap falls back cleanly to direct_vmio on pread -EIO
 *                (refusing unmapped/non-readable VMAs), and CT6 trailer matches exact done.start(1)!
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

#define HOST_TEST 1
#include "screen_grab_c2_v1.c"

static char g_out_text[262144];
static u32  g_out_pos = 0;

static char g_maps_buf[131072];
static u32  g_maps_len = 0;

static u64 g_mock_appfw  = 0x7000000000ULL;
static u64 g_mock_libobj = 0x7100000000ULL;
static u64 g_mock_sm     = 0x7200000000ULL;

static u32 g_mock_sysmode = 3u;
static u64 g_mock_view9[9];
static u64 g_mock_ctrl3[3];
static u32 g_mock_sid3[3];

/* Mock peer blocks: scope_osd at 0x7300000000 (e_avail at +0x76e4), focus_rack at 0x7300010000 (+0x2468) */
static u64 g_scope_blk = 0x7300000000ULL;
static u64 g_scope_dp  = 0x730000A000ULL;
static u64 g_fcrk_blk  = 0x7300010000ULL;
static u64 g_fcrk_dp   = 0x730001A000ULL;

/* Mock OSD OffBitmap */
static u64 g_fbrm  = 0x7400000000ULL;
static u64 g_fimpl = 0x7400001000ULL;
static u64 g_slot  = 0x7400002000ULL;
static u64 g_bmp   = 0x7400003000ULL;
static u64 g_desc  = 0x7400004000ULL;
static u64 g_virt  = 0x7400010000ULL;
static u16 g_osd_w = 160u, g_osd_h = 120u, g_osd_rowpx = 160u;
static u16 g_osd_px[160u * 120u];
static int g_osd_pread_eio = 0;

/* Mock PRC & DRAM */
static u8  g_adam_buf[CP_PRC_ADAM_LEN];
static u8  g_lc_buf[CP_PRC_LC_LEN];
static int g_adam_valid = 1;
static int g_lc_valid   = 0;
static u8  g_lv_dram[640u * 480u * 2u];
static u64 g_lv_linux_phys = 0x420000000ULL;
static u32 g_lv_cp_addr    = 0x81000000u; /* maps from 0x5_01000000 */

int host_out_write(const void *buf, u64 len) {
    if (g_out_pos + len >= sizeof(g_out_text)) return -1;
    memcpy(g_out_text + g_out_pos, buf, (size_t)len);
    g_out_pos += (u32)len;
    g_out_text[g_out_pos] = '\0';
    return 0;
}

int host_read_maps_chunk(u32 off, char *buf, u32 cap) {
    if (off >= g_maps_len) return 0;
    u32 rem = g_maps_len - off;
    u32 n = (rem < cap) ? rem : cap;
    memcpy(buf, g_maps_buf + off, n);
    return (int)n;
}

static void put32(u8 *p, u32 v) {
    p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24);
}
static void put16(u8 *p, u16 v) {
    p[0] = (u8)v; p[1] = (u8)(v >> 8);
}
static void put64(u8 *p, u64 v) {
    put32(p, (u32)v); put32(p + 4, (u32)(v >> 32));
}

int host_pread_self(u64 addr, void *buf, u64 len) {
    memset(buf, 0, (size_t)len);
    if (addr == g_mock_appfw + APPFW_SYSMODE_OFF && len == 4) { *(u32 *)buf = g_mock_sysmode; return 0; }
    if (addr == g_mock_appfw + APPFW_SCRMGR_PTR_OFF && len == 8) { *(u64 *)buf = g_mock_sm; return 0; }
    if (addr == g_mock_appfw + APPFW_CL_VAL_OFF && len == 4) { *(u32 *)buf = 5u; return 0; }
    if (addr == g_mock_appfw + APPFW_CL_INH_OFF && len == 1) { *(u8 *)buf = 0u; return 0; }
    if (addr == g_mock_sm + 0x2e8ULL && len == 72) { memcpy(buf, g_mock_view9, 72); return 0; }
    if (addr == g_mock_sm + 0x330ULL && len == 24) { memcpy(buf, g_mock_ctrl3, 24); return 0; }
    if (addr == g_mock_sm + 0x348ULL && len == 12) { memcpy(buf, g_mock_sid3,  12); return 0; }

    /* Peer pointers */
    if (addr == g_mock_appfw + 0x5A196D0ULL + 0xa8ULL && len == 8) {
        *(u64 *)buf = g_scope_blk + 0x76e4ULL; return 0; /* 7 pages past header! */
    }
    if (addr == g_mock_appfw + 0x5A7F400ULL + 0xa8ULL && len == 8) {
        *(u64 *)buf = g_mock_appfw + 0x1000ULL; return 0; /* stock avail -> force cond fallback */
    }
    if (addr == g_mock_appfw + 0x5A7F400ULL + 0x70ULL && len == 8) {
        *(u64 *)buf = g_fcrk_blk + 0x2468ULL; return 0; /* 2 pages past header! */
    }
    /* Peer block pages */
    if (addr >= g_scope_blk && addr <= g_scope_blk + 0x7000ULL && len == 32) {
        if (addr == g_scope_blk) {
            u32 *h = (u32 *)buf;
            h[0] = 0x504F4353u; /* 'SCOP' */
            h[1] = 2u;
            h[2] = (u32)g_mock_appfw; h[3] = (u32)(g_mock_appfw >> 32);
            h[4] = (u32)g_scope_dp;   h[5] = (u32)(g_scope_dp >> 32);
        }
        return 0;
    }
    if (addr == g_scope_dp && len <= 64) {
        u32 *dw = (u32 *)buf;
        for (u32 i = 0; i < len / 4; i++) dw[i] = 0xAA000000u + i;
        return 0;
    }
    if (addr >= g_fcrk_blk && addr <= g_fcrk_blk + 0x2000ULL && len == 32) {
        if (addr == g_fcrk_blk) {
            u32 *h = (u32 *)buf;
            h[0] = 0x4B524346u; /* 'FCRK' */
            h[1] = 1u;
            h[2] = (u32)g_mock_appfw; h[3] = (u32)(g_mock_appfw >> 32);
            h[4] = (u32)g_fcrk_dp;    h[5] = (u32)(g_fcrk_dp >> 32);
        }
        return 0;
    }
    if (addr == g_fcrk_dp && len <= 64) {
        u32 *dw = (u32 *)buf;
        for (u32 i = 0; i < len / 4; i++) dw[i] = 0xBB000000u + i;
        return 0;
    }

    /* libObj OffBitmap chain */
    if (addr == g_mock_libobj + LIBOBJ_FBRM_PTR_OFF && len == 8) { *(u64 *)buf = g_fbrm; return 0; }
    if (addr == g_fbrm  + 0x08ULL && len == 8) { *(u64 *)buf = g_fimpl; return 0; }
    if (addr == g_fimpl + 0x70ULL && len == 8) { *(u64 *)buf = g_slot; return 0; }
    if (addr == g_slot  + 0x00ULL && len == 8) { *(u64 *)buf = g_bmp; return 0; }
    if (addr == g_bmp   + 0x08ULL && len == 8) { *(u64 *)buf = g_desc; return 0; }
    if (addr == g_bmp   + 0x10ULL && len == 8) { *(u64 *)buf = g_virt; return 0; }
    if (addr == g_desc && len == 48) {
        u8 *d = (u8 *)buf;
        put32(d + 0, LIBOBJ_BMP_MAGIC);
        put16(d + 8, g_osd_w);
        put16(d + 10, g_osd_h);
        put16(d + 24, g_osd_rowpx);
        put32(d + 28, 1u); /* RGBA4444 */
        return 0;
    }
    if (addr >= g_virt && addr + len <= g_virt + sizeof(g_osd_px)) {
        if (g_osd_pread_eio) return -1; /* Simulate Linux 4.9 VM_IO /dev/mem pread64 -> -EIO */
        memcpy(buf, (const u8 *)g_osd_px + (addr - g_virt), (size_t)len);
        return 0;
    }

    /* Any other appFw leaf -> stock pointer */
    if (addr >= g_mock_appfw && addr < g_mock_appfw + 0x08000000ULL && len == 8) {
        *(u64 *)buf = g_mock_appfw + 0x1234ULL;
        return 0;
    }
    return 0;
}

int host_cp_dma_ro(u32 cp_addr, u8 *dst, u32 len) {
    memset(dst, 0, len);
    if (cp_addr == CP_PRC_ADAM_BASE && len == CP_PRC_ADAM_LEN) {
        if (g_adam_valid) memcpy(dst, g_adam_buf, len);
        return 0;
    }
    if (cp_addr == CP_PRC_LC_BASE && len == CP_PRC_LC_LEN) {
        if (g_lc_valid) memcpy(dst, g_lc_buf, len);
        return 0;
    }
    if (cp_addr >= g_lv_cp_addr && cp_addr + len <= g_lv_cp_addr + sizeof(g_lv_dram)) {
        memcpy(dst, g_lv_dram + (cp_addr - g_lv_cp_addr), len);
        return 0;
    }
    return 0;
}

int host_devmem_read(u64 phys, u8 *dst, u32 len) {
    if (phys >= g_lv_linux_phys && phys + len <= g_lv_linux_phys + sizeof(g_lv_dram)) {
        memcpy(dst, g_lv_dram + (phys - g_lv_linux_phys), len);
        return 0;
    }
    return -1;
}

static void reset_out(void) {
    g_out_pos = 0;
    g_total_written = 0;
    g_olen = 0;
    g_out_text[0] = '\0';
}

static void build_huge_maps(int include_real_osd_vma, int real_osd_readable) {
    /* Put > 95 KB of dummy mappings BEFORE libObj.so & VMAs to prove F-04 streaming scanner! */
    u32 p = 0;
    p += (u32)snprintf(g_maps_buf + p, sizeof(g_maps_buf) - p,
                       "7000000000-7008000000 r-xp 00000000 00:00 0 /usr/lib/appFw.so\n");
    for (u32 i = 0; i < 1500; i++) {
        p += (u32)snprintf(g_maps_buf + p, sizeof(g_maps_buf) - p,
                           "7f%08x-7f%08x rw-p 00000000 00:00 0 [anon:pad_%04u_xxxxxxxxxxxx]\n",
                           i * 0x1000u, (i + 1u) * 0x1000u, i);
    }
    CHK(p > 95000u); /* well past old 65,536 B cliff! */
    /* Real hardware OffBitmap /dev/mem VM_IO mapping + guard page + write-only mapping */
    p += (u32)snprintf(g_maps_buf + p, sizeof(g_maps_buf) - p,
                       "7f61b5b000-7f61bf2000 rw-s 438a16000 00:06 10 /dev/mem\n"
                       "7f61bf2000-7f61bf3000 ---p 00000000 00:00 0 \n"
                       "7f61c00000-7f61c10000 -w-p 00000000 00:00 0 [anon:writeonly]\n");
    if (include_real_osd_vma) {
        u64 lo = ((u64)(__UINTPTR_TYPE__)g_osd_px) & ~0xFFFULL;
        u64 hi = (((u64)(__UINTPTR_TYPE__)g_osd_px) + (u64)sizeof(g_osd_px) + 0xFFFULL) & ~0xFFFULL;
        p += (u32)snprintf(g_maps_buf + p, sizeof(g_maps_buf) - p,
                           "%llx-%llx %s 438a16000 00:06 10 /dev/mem\n",
                           lo, hi, real_osd_readable ? "rw-s" : "---p");
    }
    p += (u32)snprintf(g_maps_buf + p, sizeof(g_maps_buf) - p,
                       "7100000000-7100400000 r-xp 00000000 00:00 0 /usr/lib/libObj.so\n");
    g_maps_len = p;
}

static void assert_ct6_trailer_complete(const char *txt, u32 len) {
    /* Exact mirror of ct6_level1_run.py check_result():
     *   head = rb"readcheck 1 level 31\neuid (\d+)\n"
     *   done = rb"== done, bytes written before this line: (\d+)\n\Z"
     *   complete = bool(done) and int(done.group(1)) == done.start(1) */
    const char *hdr = "readcheck 1 level 31\neuid 0\n";
    CHK(strncmp(txt, hdr, strlen(hdr)) == 0);
    CHK(strstr(txt, "== level 31 verdict: screen_grab_c2_v1 OK (read-only)\n") != NULL);

    const char *pfx = "== done, bytes written before this line: ";
    const char *pos = strstr(txt, pfx);
    CHK(pos != NULL);
    /* Ensure it is the final line ending in '\n' at exact EOF */
    const char *digits = pos + strlen(pfx);
    u64 start1 = (u64)(digits - txt);
    char *endp = NULL;
    unsigned long long parsed = strtoull(digits, &endp, 10);
    CHK(endp != digits);
    CHK(endp[0] == '\n');
    CHK((u32)((endp + 1) - txt) == len);
    CHK((u64)parsed == start1);
}

static void fill_prc_level(u8 *lvl, u64 phys, u16 cw, u16 h, u16 vw, u16 vh) {
    put64(lvl + 0x00, phys);
    put16(lvl + 0x08, cw);
    put16(lvl + 0x0a, h);
    put16(lvl + 0x0c, vw);
    put16(lvl + 0x0e, vh);
}

int main(void) {
    build_huge_maps(0, 0);
    for (u32 i = 0; i < 160u * 120u; i++) g_osd_px[i] = (i < 160u) ? 0xF00Fu : 0x0F0Fu;
    for (u32 i = 0; i < sizeof(g_lv_dram); i += 4) {
        g_lv_dram[i + 0] = 128; g_lv_dram[i + 1] = 200;
        g_lv_dram[i + 2] = 128; g_lv_dram[i + 3] = 200;
    }

    /* TEST 1: Streaming >95KB maps + LiveView SID + Adam PRC L1 on CP 5G bank + scope_osd(0x76e4) + focus_rack(0x2468) + CT6 trailer */
    memset(g_mock_view9, 0, sizeof(g_mock_view9));
    memset(g_mock_ctrl3, 0, sizeof(g_mock_ctrl3));
    memset(g_mock_sid3,  0, sizeof(g_mock_sid3));
    g_mock_ctrl3[0] = 0x7200100000ULL;
    g_mock_sid3[0]  = 0u; /* Movie LiveView All-Info LCD */

    memset(g_adam_buf, 0, sizeof(g_adam_buf));
    /* widx = 0 -> latest slot = (0 + 3) & 3 = 3! */
    put32(g_adam_buf + CP_PRC_ADAM_OFF + WF_PRC_ADAM_WIDX_OFF, 0u);
    u8 *slot3 = g_adam_buf + CP_PRC_ADAM_OFF + WF_PRC_ADAM_RING_OFF + 3u * WF_PRC_SLOT_BYTES;
    fill_prc_level(slot3 + 1u * WF_PRC_LEVEL_BYTES, 0x501000000ULL, 320, 180, 320, 180);
    g_adam_valid = 1; g_lc_valid = 0; g_mock_sysmode = 3u;
    g_osd_pread_eio = 0;

    reset_out();
    run_screen_grab();
    CHK(strstr(g_out_text, "bases appFw=0x0000007000000000 libObj=0x0000007100000000") != NULL);
    CHK(strstr(g_out_text, "state sysmode=3 rec=0 sid=0 ") != NULL);
    CHK(strstr(g_out_text, "peer scope_osd magic=0x504f4353 ver=2 dw=aa000000,aa000001") != NULL);
    CHK(strstr(g_out_text, "peer focus_rack magic=0x4b524346 ver=1 dw=bb000000,bb000001") != NULL);
    CHK(strstr(g_out_text, "osd_src=pread") != NULL);
    CHK(strstr(g_out_text, "osd_row_err") == NULL);
    CHK(strstr(g_out_text, "lv_meta src=adam_L1 phys=0x000501000000 w=320 h=180 stride=640 bank=2") != NULL);
    CHK(strstr(g_out_text, "lv_out w=160 h=90") != NULL);
    CHK(strstr(g_out_text, "lv_rd_err") == NULL);
    assert_ct6_trailer_complete(g_out_text, g_out_pos);
    printf("PASS [1] >95KB maps, LiveView sid=0, scope_osd(0x76e4), focus_rack(0x2468), Adam PRC L1 CP-5G, exact CT6 trailer!\n");

    /* TEST 2: ScreenManager Menu (view9[1]!=0 -> 0x2e1) + Dialog (ctrl3[1]!=0) + System (ctrl3[2]!=0) */
    g_mock_view9[1] = 0x7200200000ULL;
    g_mock_sid3[0]  = 0x2e1u;
    CHK(read_top_sid_safe(g_mock_appfw) == 0x2e1u);
    g_mock_sid3[0]  = 0u; /* LiveView sid underneath overlay must still clamp to 0x2e1 */
    CHK(read_top_sid_safe(g_mock_appfw) == 0x2e1u);
    g_mock_ctrl3[1] = 0x7200300000ULL;
    g_mock_sid3[1]  = 0x1e6u;
    CHK(read_top_sid_safe(g_mock_appfw) == 0x1e6u);
    g_mock_ctrl3[2] = 0x7200400000ULL;
    g_mock_sid3[2]  = 0x300u;
    CHK(read_top_sid_safe(g_mock_appfw) == 0x300u);
    printf("PASS [2] ScreenManager view9/ctrl3/sid3 z-order exact across LiveView/Menu/Dialog/System!\n");

    /* TEST 3: LC PRC fallback on Linux DRAM bank (0x4_20000000) when Adam invalid */
    g_adam_valid = 0; g_lc_valid = 1;
    memset(g_lc_buf, 0, sizeof(g_lc_buf));
    fill_prc_level(g_lc_buf + CP_PRC_LC_OFF + 0u * WF_PRC_LEVEL_BYTES, g_lv_linux_phys, 640, 426, 640, 426);
    reset_out();
    dump_prc_liveview(2u);
    out_flush();
    CHK(strstr(g_out_text, "lv_meta src=lc_L0 phys=0x000420000000 w=640 h=426 stride=1280 bank=1") != NULL);
    CHK(strstr(g_out_text, "lv_out w=160 h=106") != NULL);
    CHK(strstr(g_out_text, "lv_rd_err") == NULL);
    printf("PASS [3] LC PRC L0 fallback (640x426 3:2 Open Gate) on Linux DRAM bank=1!\n");

    /* TEST 4: Playback sysmode==1 skips stale PRC buffer; USB Mass Storage sysmode==4 safely probes PRC */
    reset_out();
    dump_prc_liveview(1u);
    out_flush();
    CHK(strstr(g_out_text, "lv_meta src=skipped_sysmode") != NULL);
    CHK(strstr(g_out_text, "LV_UYVY_BEGIN") == NULL);

    /* sysmode==4 (USB Mass Storage) with valid Adam PRC L1 -> prc_l1_usb */
    g_adam_valid = 1; g_lc_valid = 0;
    reset_out();
    dump_prc_liveview(4u);
    out_flush();
    CHK(strstr(g_out_text, "lv_meta src=prc_l1_usb phys=0x000501000000 w=320 h=180 stride=640 bank=2") != NULL);
    CHK(strstr(g_out_text, "LV_UYVY_BEGIN") != NULL);
    CHK(strstr(g_out_text, "lv_rd_err") == NULL);

    /* sysmode==4 (USB Mass Storage) with valid LC PRC L0 only -> lc_l0_usb */
    g_adam_valid = 0; g_lc_valid = 1;
    reset_out();
    dump_prc_liveview(4u);
    out_flush();
    CHK(strstr(g_out_text, "lv_meta src=lc_l0_usb phys=0x000420000000 w=640 h=426 stride=1280 bank=1") != NULL);
    CHK(strstr(g_out_text, "LV_UYVY_BEGIN") != NULL);

    /* sysmode==4 (USB Mass Storage) with zeroed PRC -> none_in_usb */
    g_adam_valid = 0; g_lc_valid = 0;
    reset_out();
    dump_prc_liveview(4u);
    out_flush();
    CHK(strstr(g_out_text, "lv_meta src=none_in_usb phys=0x000000000000 w=0 h=0 stride=0 bank=0") != NULL);
    CHK(strstr(g_out_text, "LV_UYVY_BEGIN") == NULL);
    printf("PASS [4] Playback sysmode=1 skipped; USB sysmode=4 safely probes prc_l1_usb / lc_l0_usb / none_in_usb!\n");

    /* TEST 5: F-20c rowpx < w rejected in dump_osd_offbitmap */
    g_osd_rowpx = 128u;
    reset_out();
    dump_osd_offbitmap(g_mock_libobj);
    out_flush();
    CHK(strstr(g_out_text, "osd_src=bad_meta") != NULL);
    CHK(strstr(g_out_text, "osd_err=bad_meta") != NULL);
    g_osd_rowpx = 160u;
    printf("PASS [5] dump_osd_offbitmap rejects rowpx < w!\n");

    /* TEST 6: Wave 19b vma_is_readable() unit tests against real /dev/mem rw-s VMA past >95 KB cliff */
    CHK(vma_is_readable(0x7f61b5b100ULL, 640ULL * 480ULL * 2ULL) == 1); /* real hardware virt + 0x96000 <= 0x7f61bf2000 */
    CHK(vma_is_readable(0x7f61b5b000ULL, 0x97000ULL) == 1);             /* exact full VMA bounds */
    CHK(vma_is_readable(0x7f61b5b000ULL, 0x97001ULL) == 0);             /* 1 byte past hi -> rejected! */
    CHK(vma_is_readable(0x7f61bf2000ULL, 0x1000ULL) == 0);              /* ---p guard page -> rejected! */
    CHK(vma_is_readable(0x7f61c00000ULL, 0x1000ULL) == 0);              /* -w-p write-only -> rejected! */
    CHK(vma_is_readable(0x7f61b5afffULL, 0x1000ULL) == 0);              /* 1 byte before lo -> rejected! */
    CHK(vma_is_readable(0xfffffffffffff000ULL, 0x2000ULL) == 0);        /* u64 overflow -> rejected! */
    CHK(vma_is_readable(0x7f61b5b100ULL, 0ULL) == 0);                   /* zero len -> rejected! */
    CHK(vma_is_readable(0x1000ULL, 0x100ULL) == 0);                     /* low addr -> rejected! */
    printf("PASS [6] vma_is_readable() exact on real rw-s /dev/mem VMA (>95KB offset), bounds, perms & overflow!\n");

    /* TEST 7: Wave 19b direct_vmio fallback on pread64 -EIO + safe refusal on unmapped/---p VMA */
    u64 saved_virt = g_virt;
    g_virt = (u64)(__UINTPTR_TYPE__)g_osd_px; /* real host memory pointer! */
    g_osd_pread_eio = 1;

    /* 7a: pread64 fails (-EIO) AND VMA is NOT in maps -> refuses direct dereference cleanly */
    build_huge_maps(0, 0);
    reset_out();
    dump_osd_offbitmap(g_mock_libobj);
    out_flush();
    CHK(strstr(g_out_text, "osd_src=unmapped") != NULL);
    CHK(strstr(g_out_text, "osd_row_err=0") != NULL);

    /* 7b: pread64 fails (-EIO) AND VMA is ---p (non-readable) -> refuses direct dereference cleanly */
    build_huge_maps(1, 0);
    reset_out();
    dump_osd_offbitmap(g_mock_libobj);
    out_flush();
    CHK(strstr(g_out_text, "osd_src=unmapped") != NULL);
    CHK(strstr(g_out_text, "osd_row_err=0") != NULL);

    /* 7c: pread64 fails (-EIO) AND VMA is rw-s readable -> switches to direct_vmio and decodes real pixels! */
    build_huge_maps(1, 1);
    reset_out();
    run_screen_grab();
    CHK(strstr(g_out_text, "osd_src=direct_vmio") != NULL);
    CHK(strstr(g_out_text, "osd_row_err") == NULL);
    /* Row 0 is 160x 0xF00F -> RLE "a00ff0"; row 1..119 are 160x 0x0F0F -> RLE "a00f0f" */
    CHK(strstr(g_out_text, "a00ff0a00f0f") != NULL);
    assert_ct6_trailer_complete(g_out_text, g_out_pos);

    g_virt = saved_virt;
    g_osd_pread_eio = 0;
    printf("PASS [7] dump_osd_offbitmap direct_vmio fallback on -EIO + safe unmapped/---p refusal + CT6 trailer!\n");

    printf("ALL 7 SCREEN_GRAB HOST TESTS PASSED!\n");
    return 0;
}
