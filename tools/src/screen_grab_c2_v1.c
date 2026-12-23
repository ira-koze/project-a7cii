/*
 * screen_grab_c2_v1.c (Wave 19b Hardware-Verified) — 100% Read-Only Live Visual OSD + ISP LiveView PNG Grabber &
 *                                                    Hardware State Inspector for Sony ILCE-7CM2 (a7C II Ver. 2.01)
 *
 * Wave 19 Fixes (from WAVE18_REDTEAM_AUDIT.md):
 *   - F-02 (CRITICAL): Exact silicon-proven Adam/LC PRC struct layout matching waveform_fc_core.h:39-45
 *                      (ring +0x20, widx +0x1c0, slot stride 0x68, level stride 0x10, u64 phys + u16 cw/h/vw/vh),
 *                      Playback (sysmode==1) guard, CP-bank (5G/8G DMA) & AP-bank (single-shot /dev/mem mmap).
 *   - F-03 (CRITICAL): Exact ScreenManager top-SID resolver matching xpan_stills_block.c / waveform_fc_core.c
 *                      (view9 @ sm+0x2e8, ctrl3 @ sm+0x330, sid3 @ sm+0x348 via 3 safe pread64 calls).
 *   - F-04 (CRITICAL): Streaming 4 KB rolling /proc/self/maps scanner (zero 64 KB truncation cliff on 82+ KB maps).
 *   - F-13 (HIGH):     2-page aligned dmm_map mapping (fixes unaligned 1-page SIGSEGV hazard) & backward page-walk
 *                      peer block header discovery (fixes scope_osd block_off=0x76e4 & focus_rack 0x24xx).
 *   - F-20c (LOW):     Validate rowpx >= w && rowpx <= 2048 in dump_osd_offbitmap.
 *
 * Wave 19b Real-Hardware Fixes (from CT6_20261218T070613Z_level31_run_screen_grab_c2_v1):
 *   - VM_IO OffBitmap Fallback: On Linux 4.9 (scel+), OffBitmap virt is a /dev/mem rw-s (VM_IO|VM_PFNMAP) mapping,
 *     so pread64(/proc/self/mem) returns -EIO on row 0. Now verifies full VMA readability in /proc/self/maps via
 *     vma_is_readable() and falls back to strictly read-only direct `const volatile u8 *` row copy (osd_src=direct_vmio).
 *   - Exact CT6 Trailer Count: Flushes `"== done, bytes written before this line: "` BEFORE emitting g_total_written
 *     so int(done.group(1)) == done.start(1) passes ct6_level1_run.check_result() (`complete: true`).
 *   - USB Mass Storage (sysmode==4) PRC Probe: sysmode==4 is USB Mass Storage (1=Playback, 2=Stills, 3=Movie, 4=USB).
 *     Safely probes Adam/LC PRC read-only with strict bank/bounds validation in sysmode==4 (reporting prc_l1_usb /
 *     prc_l0_usb / lc_l1_usb / lc_l0_usb / none_in_usb) while still skipping Playback (sysmode==1).
 *
 * STRICT READ-ONLY GUARANTEE (ZERO BYTES WRITTEN TO CAMERA RAM, REGISTERS, OR FLASH):
 *   - Uses ONLY sen_dma_transfer(0, ...) (direction 0: CP -> temporary DMM bounce buffer).
 *   - ZERO sen_dma_transfer(1, ...), ZERO pwrite64, ZERO mprotect, ZERO PROT_WRITE mmap.
 *   - Process reads use safe pread64 on /proc/self/mem, falling back to VMA-verified const volatile u8 * ONLY for VM_IO OffBitmap.
 *   - Writes ONLY to /tmp_wbshd/readcheck_result.txt (O_WRONLY|O_CREAT|O_EXCL).
 */

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

#define RESULT_PATH      "/tmp_wbshd/readcheck_result.txt"
#define DMM_BUF_SIZE     4096u
#define RAM_LO           0x400000000ULL
#define RAM_HI           0x500000000ULL
#define CP_5G_LO         0x500000000ULL
#define CP_5G_HI         0x57E000000ULL
#define CP_8G_LO         0x800000000ULL
#define CP_8G_HI         0x880000000ULL
#define TOTAL_CAP        (850u * 1024u) /* comfortably fits in /tmp_wbshd tmpfs */

/* Verified Ver. 2.01 appFw.so & libObj.so offsets */
#define APPFW_SYSMODE_OFF    0x07E5D428ULL
#define APPFW_REC_STATUS_OFF 0x07E54C38ULL
#define APPFW_CL_VAL_OFF     0x07E70598ULL
#define APPFW_CL_INH_OFF     0x07E705B4ULL
#define APPFW_LOG_MOVIE_OFF  0x07E6E478ULL
#define APPFW_LOG_STILL_OFF  0x07E6E4E0ULL
#define APPFW_SCRMGR_PTR_OFF 0x075B1BB0ULL

#define LIBOBJ_FBRM_PTR_OFF  0x002EBDE0ULL
#define LIBOBJ_BMP_MAGIC     0x00ABCDEFu

/* Verified Ver. 2.01 LiveView screen bitmask (matches waveform_fc_core.h:61) */
#define WF_LIVEVIEW_SID_MASK 0x019FFE3Fu

/* Verified Ver. 2.01 cpapp-b.bin read windows (all 64B-aligned) */
#define CP_PRC_ADAM_BASE        0x01211C80u
#define CP_PRC_ADAM_OFF         0x10u
#define CP_PRC_ADAM_LEN         0x200u /* covers 0x10 + 0x1d0 = 0x1e0 */
#define WF_PRC_LEVEL_BYTES      0x10u
#define WF_PRC_LEVELS           5u
#define WF_PRC_SLOT_BYTES       0x68u
#define WF_PRC_ADAM_RING_OFF    0x20u
#define WF_PRC_ADAM_WIDX_OFF    0x1c0u
#define WF_PRC_ADAM_SPAN_BYTES  0x1d0u

#define CP_PRC_LC_BASE          0x0169D840u
#define CP_PRC_LC_OFF           0x28u
#define CP_PRC_LC_LEN           0xC0u  /* covers 0x28 + 0x70 = 0x98 */
#define WF_PRC_LC_SPAN_BYTES    0x70u

#define CP_OG_DSQ_BASE          0x00115780u
#define CP_OG_DSQ_LEN           0xC0u  /* 0x115780..0x11583f: OG, DSQ, PB_ASPECT, XPAN */
#define CP_FF60_BASE            0x00117000u
#define CP_FF60_LEN             0x40u
#define CP_GAM_FL_P_BASE        0x00E07A00u
#define CP_GAM_FL_M_BASE        0x00E08C00u
#define CP_CC1_IDX_BASE         0x01794D80u
#define CP_CC1_FL_BASE          0x01795000u

/* Physical DRAM banks (exact mirror of waveform_fc_core.h:95-100) */
#define SG_BANK_INVALID         0u
#define SG_BANK_LINUX_DRAM      1u
#define SG_BANK_CP_DRAM_5G      2u
#define SG_BANK_CP_DRAM_8G      3u

/* Syscalls (AArch64 Linux, strictly read-only on camera memory) */
#define AT_FDCWD_        (-100)
#define O_RDONLY_        0
#define O_WRONLY_        1
#define O_CREAT_         0x40
#define O_EXCL_          0x80
#define O_SYNC_          0x101000
#define PROT_READ_       1
#define MAP_SHARED_      1

#define SYS_openat_      56
#define SYS_close_       57
#define SYS_read_        63
#define SYS_write_       64
#define SYS_pread64_     67
#define SYS_geteuid_     175
#define SYS_munmap_      215
#define SYS_mmap_        222

#ifndef HOST_TEST
extern u64 cam_dmm_alloc(u32 size, u32 *handle) __asm__("_Z9dmm_allocjPj");
extern u64 cam_dmm_free(u32 handle) __asm__("_Z8dmm_freej");
extern u32 sen_dma_transfer(u32 dir, u64 src, u64 dst, u32 size);

static inline i64 sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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
static i64 sys_open(const char *p, int flags, int mode) { return sc6(SYS_openat_, AT_FDCWD_, (i64)p, flags, mode, 0, 0); }
static i64 sys_close(int fd) { return sc6(SYS_close_, fd, 0, 0, 0, 0, 0); }
static i64 sys_read(int fd, void *b, u64 n) { return sc6(SYS_read_, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_write(int fd, const void *b, u64 n) { return sc6(SYS_write_, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_pread64(int fd, void *b, u64 n, u64 off) { return sc6(SYS_pread64_, fd, (i64)b, (i64)n, (i64)off, 0, 0); }
static i64 sys_mmap_ro(int fd, u64 len, u64 off) { return sc6(SYS_mmap_, 0, (i64)len, PROT_READ_, MAP_SHARED_, fd, (i64)off); }
static i64 sys_munmap(void *p, u64 len) { return sc6(SYS_munmap_, (i64)p, (i64)len, 0, 0, 0, 0); }
static i64 sys_geteuid(void) { return sc6(SYS_geteuid_, 0, 0, 0, 0, 0, 0); }
#else
extern int host_out_write(const void *buf, u64 len);
extern int host_read_maps_chunk(u32 off, char *buf, u32 cap);
extern int host_pread_self(u64 addr, void *buf, u64 len);
extern int host_cp_dma_ro(u32 cp_addr, u8 *dst, u32 len);
extern int host_devmem_read(u64 phys, u8 *dst, u32 len);
#endif

static int g_out_fd = -1;
static int g_mem_fd = -1;
static int g_devmem_fd = -1;
static u64 g_dmm_phys = 0;
static const u8 *g_dmm_buf = 0;
static u32 g_total_written = 0;

/* Buffered output writer (4 KB chunking avoids tiny syscall overhead) */
static u8  g_obuf[4096];
static u32 g_olen = 0;

static void out_flush(void) {
    if (g_olen == 0u) return;
    u32 n = g_olen;
    g_olen = 0u;
    if (g_total_written + n > TOTAL_CAP) {
        if (g_total_written >= TOTAL_CAP) return;
        n = TOTAL_CAP - g_total_written;
    }
#ifdef HOST_TEST
    if (host_out_write(g_obuf, n) == 0) g_total_written += n;
#else
    if (g_out_fd >= 0) {
        u32 sent = 0u;
        while (sent < n) {
            i64 r = sys_write(g_out_fd, g_obuf + sent, n - sent);
            if (r <= 0) break;
            sent += (u32)r;
            g_total_written += (u32)r;
        }
    }
#endif
}

static void out_raw(const void *buf, u32 len) {
    const u8 *p = (const u8 *)buf;
    while (len > 0u) {
        u32 sp = (u32)sizeof(g_obuf) - g_olen;
        u32 cp = (len < sp) ? len : sp;
        for (u32 i = 0u; i < cp; i++) g_obuf[g_olen + i] = p[i];
        g_olen += cp;
        p += cp;
        len -= cp;
        if (g_olen == (u32)sizeof(g_obuf)) out_flush();
    }
}

static void puts_(const char *s) {
    u32 n = 0u;
    while (s[n]) n++;
    if (n) out_raw(s, n);
}

static void put_u64_dec(u64 v) {
    char tmp[24], rev[24];
    u32 n = 0u;
    if (v == 0ULL) { puts_("0"); return; }
    while (v > 0ULL && n < 22u) { tmp[n++] = (char)('0' + (v % 10ULL)); v /= 10ULL; }
    for (u32 i = 0u; i < n; i++) rev[i] = tmp[n - 1u - i];
    out_raw(rev, n);
}

static void put_hex_n(u64 v, u32 digits) {
    static const char H[] = "0123456789abcdef";
    char buf[16];
    if (digits > 16u) digits = 16u;
    for (u32 i = 0u; i < digits; i++) {
        buf[digits - 1u - i] = H[v & 0xFu];
        v >>= 4u;
    }
    out_raw(buf, digits);
}

static void put_hex_bytes(const u8 *b, u32 n) {
    static const char H[] = "0123456789abcdef";
    char tmp[128];
    u32 i = 0u;
    while (i < n) {
        u32 chunk = n - i;
        if (chunk > 64u) chunk = 64u;
        for (u32 j = 0u; j < chunk; j++) {
            u8 v = b[i + j];
            tmp[2u * j]      = H[v >> 4u];
            tmp[2u * j + 1u] = H[v & 0xFu];
        }
        out_raw(tmp, chunk * 2u);
        i += chunk;
    }
}

static int pread_self(u64 addr, void *dst, u32 len) {
    if (addr < 0x10000ULL) return -1;
#ifdef HOST_TEST
    return host_pread_self(addr, dst, len);
#else
    if (g_mem_fd < 0) return -1;
    i64 r = sys_pread64(g_mem_fd, dst, len, addr);
    return (r == (i64)len) ? 0 : -1;
#endif
}

static int pread_u32(u64 addr, u32 *out) { return pread_self(addr, out, 4u); }
static int pread_u64(u64 addr, u64 *out) { return pread_self(addr, out, 8u); }

#ifndef HOST_TEST
__attribute__((noinline))
static int cp_dma_ro(u32 cp_addr, u8 *dst, u32 len) {
    if (!g_dmm_buf || !dst || len == 0u || len > DMM_BUF_SIZE || (cp_addr & 0x3fu) || (len & 0x3fu)) {
        return -1;
    }
    /* STRICTLY DIRECTION 0 ONLY: CP -> temporary DMM bounce buffer */
    if (sen_dma_transfer(0u, (u64)cp_addr, g_dmm_phys, len) != 0u) return -2;
    for (u32 i = 0u; i < len; i++) dst[i] = g_dmm_buf[i];
    return 0;
}
#else
static int cp_dma_ro(u32 cp_addr, u8 *dst, u32 len) { return host_cp_dma_ro(cp_addr, dst, len); }
#endif

static u32 rd_le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8u) | ((u32)p[2] << 16u) | ((u32)p[3] << 24u);
}
static u16 rd_le16(const u8 *p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8u));
}
static u64 rd_le64(const u8 *p) {
    return (u64)rd_le32(p) | ((u64)rd_le32(p + 4u) << 32u);
}

static int ends_with(const char *s, u32 n, const char *suf) {
    u32 sl = 0u;
    while (suf[sl]) sl++;
    if (n < sl) return 0;
    for (u32 i = 0u; i < sl; i++)
        if (s[n - sl + i] != suf[i]) return 0;
    return 1;
}

static u64 parse_hex_start(const char *s, u32 n) {
    u64 v = 0ULL;
    for (u32 i = 0u; i < n; i++) {
        char c = s[i];
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u32)(c - 'A' + 10);
        else break;
        v = (v << 4u) | d;
    }
    return v;
}

static void process_maps_line(const char *line, u32 ll, u64 *out_appfw, u64 *out_libobj) {
    if (ll < 20u) return;
    /* Strip trailing CR if any */
    while (ll > 0u && (line[ll - 1u] == '\r' || line[ll - 1u] == ' ')) ll--;
    if (*out_appfw == 0ULL && ends_with(line, ll, "/appFw.so")) {
        *out_appfw = parse_hex_start(line, ll);
    }
    if (*out_libobj == 0ULL && ends_with(line, ll, "/libObj.so")) {
        *out_libobj = parse_hex_start(line, ll);
    }
}

/* F-04 FIX: Streaming 4 KB rolling /proc/self/maps scanner (zero truncation cliff on >82 KB maps!) */
static void find_lib_bases(u64 *out_appfw, u64 *out_libobj) {
    *out_appfw = 0ULL;
    *out_libobj = 0ULL;
    static char rbuf[4096];
    static char line[512];
    u32 lpos = 0u;
    int over = 0;

#ifdef HOST_TEST
    u32 off = 0u;
    for (;;) {
        int r = host_read_maps_chunk(off, rbuf, (u32)sizeof(rbuf));
        if (r <= 0) break;
        off += (u32)r;
        for (int i = 0; i < r; i++) {
            char c = rbuf[i];
            if (c == '\n') {
                if (!over) process_maps_line(line, lpos, out_appfw, out_libobj);
                lpos = 0u;
                over = 0;
            } else if (lpos < (u32)sizeof(line) - 1u) {
                line[lpos++] = c;
            } else {
                over = 1;
            }
        }
        if (*out_appfw != 0ULL && *out_libobj != 0ULL) break;
    }
#else
    i64 fd = sys_open("/proc/self/maps", O_RDONLY_, 0);
    if (fd >= 0) {
        for (;;) {
            i64 r = sys_read((int)fd, rbuf, (u64)sizeof(rbuf));
            if (r <= 0) break;
            for (i64 i = 0; i < r; i++) {
                char c = rbuf[i];
                if (c == '\n') {
                    if (!over) process_maps_line(line, lpos, out_appfw, out_libobj);
                    lpos = 0u;
                    over = 0;
                } else if (lpos < (u32)sizeof(line) - 1u) {
                    line[lpos++] = c;
                } else {
                    over = 1;
                }
            }
            if (*out_appfw != 0ULL && *out_libobj != 0ULL) break;
        }
        sys_close((int)fd);
    }
#endif
    if (lpos > 0u && !over) {
        process_maps_line(line, lpos, out_appfw, out_libobj);
    }
}

static int parse_hex_field(const char *s, u32 ll, u32 *pos, u64 *out) {
    u64 v = 0ULL;
    u32 i = *pos;
    u32 n = 0u;
    while (i < ll) {
        char c = s[i];
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u32)(c - 'A' + 10);
        else break;
        if (n >= 16u) return 0;
        v = (v << 4u) | d;
        i++;
        n++;
    }
    if (n == 0u) return 0;
    *pos = i;
    *out = v;
    return 1;
}

static int vma_line_covers_readable(const char *line, u32 ll, u64 start, u64 end) {
    u32 pos = 0u;
    u64 lo = 0ULL, hi = 0ULL;
    if (!parse_hex_field(line, ll, &pos, &lo)) return 0;
    if (pos >= ll || line[pos] != '-') return 0;
    pos++;
    if (!parse_hex_field(line, ll, &pos, &hi)) return 0;
    if (pos >= ll || line[pos] != ' ') return 0;
    pos++;
    if (pos + 4u > ll) return 0;
    if (line[pos] != 'r') return 0;
    if (pos + 4u < ll && line[pos + 4u] != ' ') return 0;
    return (hi > lo && start >= lo && end <= hi) ? 1 : 0;
}

/* Wave 19b: Streaming 4 KB /proc/self/maps VMA verifier for VM_IO DMA framebuffer mappings. */
static int vma_is_readable(u64 start, u64 len) {
    if (start < 0x10000ULL || len == 0ULL) return 0;
    u64 end = start + len;
    if (end < start) return 0;

    static char rbuf[4096];
    static char line[512];
    u32 lpos = 0u;
    int found = 0;

#ifdef HOST_TEST
    u32 off = 0u;
    for (;;) {
        int r = host_read_maps_chunk(off, rbuf, (u32)sizeof(rbuf));
        if (r <= 0) break;
        off += (u32)r;
        for (int i = 0; i < r; i++) {
            char c = rbuf[i];
            if (c == '\n') {
                if (vma_line_covers_readable(line, lpos, start, end)) { found = 1; break; }
                lpos = 0u;
            } else if (lpos < (u32)sizeof(line) - 1u) {
                line[lpos++] = c;
            }
        }
        if (found) break;
    }
#else
    i64 fd = sys_open("/proc/self/maps", O_RDONLY_, 0);
    if (fd >= 0) {
        for (;;) {
            i64 r = sys_read((int)fd, rbuf, (u64)sizeof(rbuf));
            if (r <= 0) break;
            for (i64 i = 0; i < r; i++) {
                char c = rbuf[i];
                if (c == '\n') {
                    if (vma_line_covers_readable(line, lpos, start, end)) { found = 1; break; }
                    lpos = 0u;
                } else if (lpos < (u32)sizeof(line) - 1u) {
                    line[lpos++] = c;
                }
            }
            if (found) break;
        }
        sys_close((int)fd);
    }
#endif
    if (!found && lpos > 0u) {
        if (vma_line_covers_readable(line, lpos, start, end)) found = 1;
    }
    return found;
}

static void direct_read_vmio(u64 addr, u8 *dst, u32 len) {
    const volatile u8 *src = (const volatile u8 *)(__UINTPTR_TYPE__)addr;
    for (u32 i = 0u; i < len; i++) {
        dst[i] = src[i];
    }
}

static u32 sg_is_liveview_sid(u32 sid) {
    if (sid < 25u) return (WF_LIVEVIEW_SID_MASK >> sid) & 1u;
    if (sid == 225u || sid == 226u) return 1u;
    return 0u;
}

/* F-03 FIX: Exact ScreenManager layout matching waveform_fc_core.c:372-393 & xpan_stills_block.c:419-440:
 *   sm + 0x2e8 = view9[9] (72 B), sm + 0x330 = ctrl3[3] (24 B), sm + 0x348 = sid3[3] (12 B). */
static u32 read_top_sid_safe(u64 appfw) {
    u64 sm = 0ULL;
    if (pread_u64(appfw + APPFW_SCRMGR_PTR_OFF, &sm) != 0 || sm < 0x10000ULL) return 0x4b7u;
    u64 view9[9];
    u64 ctrl3[3];
    u32 sid3[3];
    if (pread_self(sm + 0x2e8ULL, view9, 72u) != 0) return 0x4b7u;
    if (pread_self(sm + 0x330ULL, ctrl3, 24u) != 0) return 0x4b7u;
    if (pread_self(sm + 0x348ULL, sid3,  12u) != 0) return 0x4b7u;

    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && sg_is_liveview_sid(s2) == 0u) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && sg_is_liveview_sid(s1) == 0u) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && sg_is_liveview_sid(s0) == 0u) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) {
        return sid3[0];
    }
    return 0x4b7u;
}

/* F-13b FIX: Walk back page-by-page (up to 16 pages = 64 KB) to locate pb_block header even when
 * e_avail/e_cond sits > 4 KB inside pb_block (e.g. scope_osd block_off=0x76e4, focus_rack=0x24xx). */
static void dump_peer_block(const char *name, u64 appfw, u64 leaf_off, u32 nwords) {
    u64 fn_va = 0ULL;
    u64 probe_offs[2] = { leaf_off + 0xa8ULL, leaf_off + 0x70ULL };
    for (u32 k = 0u; k < 2u; k++) {
        u64 v = 0ULL;
        if (pread_u64(appfw + probe_offs[k], &v) == 0 &&
            v >= 0x10000ULL && !(v >= appfw && v < appfw + 0x08000000ULL)) {
            fn_va = v;
            break;
        }
    }
    if (fn_va == 0ULL) {
        puts_("peer "); puts_(name); puts_("=STOCK\n");
        return;
    }

    u64 page_va = fn_va & ~0xFFFULL;
    u32 hdr[8];
    int found = 0;
    u64 dp = 0ULL;
    for (u32 pg = 0u; pg < 16u; pg++) {
        u64 cand = page_va - (u64)pg * 0x1000ULL;
        if (cand < 0x10000ULL) break;
        if (pread_self(cand, hdr, 32u) != 0) break;
        u64 h_base = ((u64)hdr[3] << 32u) | (u64)hdr[2];
        u64 h_dp   = ((u64)hdr[5] << 32u) | (u64)hdr[4];
        if (hdr[0] != 0u && hdr[1] >= 1u && hdr[1] <= 4u &&
            h_base == appfw && h_dp >= 0x10000ULL && (h_dp & 0xFFFULL) == 0ULL) {
            dp = h_dp;
            found = 1;
            break;
        }
    }
    if (!found) {
        puts_("peer "); puts_(name); puts_("=HDR_NOT_FOUND\n");
        return;
    }

    puts_("peer "); puts_(name);
    puts_(" magic=0x"); put_hex_n(hdr[0], 8u);
    puts_(" ver="); put_u64_dec(hdr[1]);
    if (dp >= 0x10000ULL && (dp & 0xFFFULL) == 0ULL) {
        u32 dw[16];
        if (nwords > 16u) nwords = 16u;
        if (pread_self(dp, dw, nwords * 4u) == 0) {
            puts_(" dw=");
            for (u32 i = 0u; i < nwords; i++) {
                if (i) puts_(",");
                put_hex_n(dw[i], 8u);
            }
        }
    }
    puts_("\n");
}

static void dump_osd_offbitmap(u64 libobj) {
    u64 fbrm = 0ULL, fimpl = 0ULL, slot = 0ULL, bmp = 0ULL, desc = 0ULL, virt = 0ULL;
    if (pread_u64(libobj + LIBOBJ_FBRM_PTR_OFF, &fbrm) != 0 || fbrm < 0x10000ULL) { puts_("osd_err=no_fbrm\n"); return; }
    if (pread_u64(fbrm + 0x08ULL, &fimpl) != 0 || fimpl < 0x10000ULL) { puts_("osd_err=no_fimpl\n"); return; }
    if (pread_u64(fimpl + 0x70ULL, &slot) != 0 || slot < 0x10000ULL) { puts_("osd_err=no_slot\n"); return; }
    if (pread_u64(slot + 0x00ULL, &bmp) != 0 || bmp < 0x10000ULL) { puts_("osd_err=no_bmp\n"); return; }
    if (pread_u64(bmp + 0x08ULL, &desc) != 0 || desc < 0x10000ULL) { puts_("osd_err=no_desc\n"); return; }
    if (pread_u64(bmp + 0x10ULL, &virt) != 0 || virt < 0x10000ULL) { puts_("osd_err=no_virt\n"); return; }

    u8 dbuf[48];
    if (pread_self(desc, dbuf, 48u) != 0) { puts_("osd_err=desc_rd\n"); return; }
    u32 magic = rd_le32(dbuf + 0u);
    u32 w     = rd_le16(dbuf + 8u);
    u32 h     = rd_le16(dbuf + 10u);
    u32 rowpx = rd_le16(dbuf + 24u);
    u32 fmt   = rd_le32(dbuf + 28u);

    /* F-20c FIX: validate rowpx >= w && rowpx <= 2048 before reading rows */
    if (magic != LIBOBJ_BMP_MAGIC || w < 160u || w > 1280u || h < 120u || h > 960u ||
        rowpx < w || rowpx > 2048u || (fmt != 1u && fmt != 2u)) {
        puts_("osd_meta magic=0x"); put_hex_n(magic, 8u);
        puts_(" w="); put_u64_dec(w);
        puts_(" h="); put_u64_dec(h);
        puts_(" rowpx="); put_u64_dec(rowpx);
        puts_(" fmt="); put_u64_dec(fmt);
        puts_(" virt=0x"); put_hex_n(virt, 16u);
        puts_(" osd_src=bad_meta\n");
        puts_("osd_err=bad_meta\n");
        return;
    }

    u32 bpp = (fmt == 1u) ? 2u : 4u;
    u64 fb_total_bytes = (u64)h * (u64)rowpx * (u64)bpp;
    static u8 row_raw[1280u * 4u];
    static u8 rle_out[4096];

    /* Wave 19b VM_IO fix: try pread_self on row 0 first; if pread_self returns -EIO on a Linux 4.9
     * /dev/mem VM_IO framebuffer mapping AND vma_is_readable(virt, h*rowpx*bpp) passes, switch to
     * strictly read-only direct `const volatile u8 *` row copy (same in-process read path as scope_osd). */
    int use_direct_vmio = 0;
    int row0_ok = 0;
    const char *osd_src = "unmapped";
    if (pread_self(virt, row_raw, w * bpp) == 0) {
        row0_ok = 1;
        osd_src = "pread";
    } else if (vma_is_readable(virt, fb_total_bytes)) {
        direct_read_vmio(virt, row_raw, w * bpp);
        use_direct_vmio = 1;
        row0_ok = 1;
        osd_src = "direct_vmio";
    }

    puts_("osd_meta magic=0x"); put_hex_n(magic, 8u);
    puts_(" w="); put_u64_dec(w);
    puts_(" h="); put_u64_dec(h);
    puts_(" rowpx="); put_u64_dec(rowpx);
    puts_(" fmt="); put_u64_dec(fmt);
    puts_(" virt=0x"); put_hex_n(virt, 16u);
    puts_(" osd_src="); puts_(osd_src);
    puts_("\n");

    u32 rle_n = 0u;
    u32 osd_bytes_emitted = 0u;
    const u32 OSD_HEX_CAP = 320u * 1024u; /* up to 320 KB hex = 160 KB RLE */

    puts_("== OSD_RLE_BEGIN ==\n");
    for (u32 y = 0u; y < h; y++) {
        if (osd_bytes_emitted >= OSD_HEX_CAP) {
            puts_("osd_truncated_y="); put_u64_dec(y); puts_("\n");
            break;
        }
        if (y == 0u) {
            if (!row0_ok) {
                puts_("osd_row_err=0\n");
                break;
            }
        } else {
            u64 row_addr = virt + (u64)y * (u64)rowpx * (u64)bpp;
            if (use_direct_vmio) {
                direct_read_vmio(row_addr, row_raw, w * bpp);
            } else if (pread_self(row_addr, row_raw, w * bpp) != 0) {
                puts_("osd_row_err="); put_u64_dec(y); puts_("\n");
                break;
            }
        }
        u32 x = 0u;
        while (x < w) {
            u32 px = (fmt == 1u)
                ? ((u32)row_raw[2u * x] | ((u32)row_raw[2u * x + 1u] << 8u))
                : rd_le32(row_raw + 4u * x);
            u32 run = 1u;
            while (x + run < w && run < 255u) {
                u32 nx = x + run;
                u32 npx = (fmt == 1u)
                    ? ((u32)row_raw[2u * nx] | ((u32)row_raw[2u * nx + 1u] << 8u))
                    : rd_le32(row_raw + 4u * nx);
                if (npx != px) break;
                run++;
            }
            if (rle_n + 6u > (u32)sizeof(rle_out)) {
                put_hex_bytes(rle_out, rle_n);
                puts_("\n");
                osd_bytes_emitted += rle_n * 2u;
                rle_n = 0u;
                if (osd_bytes_emitted >= OSD_HEX_CAP) break;
            }
            rle_out[rle_n++] = (u8)run;
            if (fmt == 1u) {
                rle_out[rle_n++] = (u8)(px & 0xFFu);
                rle_out[rle_n++] = (u8)((px >> 8u) & 0xFFu);
            } else {
                rle_out[rle_n++] = (u8)(px & 0xFFu);
                rle_out[rle_n++] = (u8)((px >> 8u) & 0xFFu);
                rle_out[rle_n++] = (u8)((px >> 16u) & 0xFFu);
                rle_out[rle_n++] = (u8)((px >> 24u) & 0xFFu);
            }
            x += run;
        }
    }
    if (rle_n > 0u) {
        put_hex_bytes(rle_out, rle_n);
        puts_("\n");
    }
    puts_("== OSD_RLE_END ==\n");
}

/* Exact mirror of wf_classify_phys_bank (waveform_fc_core.c:176-198) */
static u32 sg_classify_phys_bank(u64 phys, u64 min_bytes, u32 *out_cp_addr) {
    if (out_cp_addr) *out_cp_addr = 0u;
    if (phys == 0ULL || (phys & 0x3fULL) != 0ULL || min_bytes == 0ULL) return SG_BANK_INVALID;
    u64 end = phys + min_bytes;
    if (end < phys) return SG_BANK_INVALID;
    if (phys >= RAM_LO && end <= RAM_HI) return SG_BANK_LINUX_DRAM;
    if (phys >= CP_5G_LO && end <= CP_5G_HI) {
        if (out_cp_addr) *out_cp_addr = (u32)(0x80000000ULL + (phys - CP_5G_LO));
        return SG_BANK_CP_DRAM_5G;
    }
    if (phys >= CP_8G_LO && end <= CP_8G_HI) {
        if (out_cp_addr) *out_cp_addr = (u32)(phys - CP_8G_LO);
        return SG_BANK_CP_DRAM_8G;
    }
    return SG_BANK_INVALID;
}

struct sg_prc_desc {
    u64 phys;
    u32 valid_w;
    u32 valid_h;
    u32 row_stride;
    u32 level;
    u32 bank;
    u32 cp_addr;
};

/* Exact mirror of wf_try_validate_prc_level (waveform_fc_core.c:259-286) */
static int sg_try_validate_prc_level(const u8 *lvl_16b, u32 level, struct sg_prc_desc *out) {
    u64 phys     = rd_le64(lvl_16b + 0x00u);
    u16 canvas_w = rd_le16(lvl_16b + 0x08u);
    u16 height   = rd_le16(lvl_16b + 0x0au);
    u16 valid_w  = rd_le16(lvl_16b + 0x0cu);
    u16 valid_h  = rd_le16(lvl_16b + 0x0eu);

    if (valid_w < 160u || valid_w > canvas_w || canvas_w > 1280u) return 0;
    if ((valid_w & 1u) != 0u || (canvas_w & 1u) != 0u) return 0;
    if (valid_h < 90u || valid_h > height || height > 720u) return 0;

    u32 row_stride = (u32)canvas_w * 2u;
    u64 min_bytes  = (u64)row_stride * (u64)valid_h;
    u32 cp_addr    = 0u;
    u32 bank       = sg_classify_phys_bank(phys, min_bytes, &cp_addr);
    if (bank == SG_BANK_INVALID) return 0;

    out->phys       = phys;
    out->valid_w    = (u32)valid_w;
    out->valid_h    = (u32)valid_h;
    out->row_stride = row_stride;
    out->level      = level;
    out->bank       = bank;
    out->cp_addr    = cp_addr;
    return 1;
}

/* Prefer L1 (320px, compact fast read) then fallback to L0 (640px), matching wf_parse_prc_slot_pref(..., prefer_l0=0) */
static int sg_parse_prc_slot(const u8 *slot_buf, u32 slot_bytes, struct sg_prc_desc *out) {
    if (!slot_buf || !out || slot_bytes < WF_PRC_LEVELS * WF_PRC_LEVEL_BYTES) return 0;
    if (sg_try_validate_prc_level(slot_buf + 1u * WF_PRC_LEVEL_BYTES, 1u, out)) return 1;
    if (sg_try_validate_prc_level(slot_buf + 0u * WF_PRC_LEVEL_BYTES, 0u, out)) return 1;
    return 0;
}

static int sg_read_cp_row(const struct sg_prc_desc *pd, u64 rel_off, u8 *dst, u32 len) {
    u64 cp_end_lim = (pd->bank == SG_BANK_CP_DRAM_8G) ? 0x80000000ULL : 0xFE000000ULL;
    u64 cp64 = (u64)pd->cp_addr + rel_off;
    u64 a_lo = cp64 & ~63ULL;
    u64 a_hi = (cp64 + (u64)len + 63ULL) & ~63ULL;
    u32 n    = (u32)(a_hi - a_lo);
    u32 lead = (u32)(cp64 - a_lo);
    if (a_hi > cp_end_lim || n == 0u || n > DMM_BUF_SIZE) return -1;
    static u8 tmp[DMM_BUF_SIZE];
    if (cp_dma_ro((u32)a_lo, tmp, n) != 0) return -2;
    for (u32 i = 0u; i < len; i++) dst[i] = tmp[lead + i];
    return 0;
}

static void dump_prc_liveview(u32 sysmode) {
    /* APPFW_SYSTEM_MODE (appFw + 0x07e5d428): 1=Playback, 2=Stills, 3=Movie, 4=USB Mass Storage.
     * Skip Playback (sysmode==1) and unknown modes; in USB Mass Storage (sysmode==4) where CT6 runs,
     * safely probe Adam/LC PRC descriptors read-only with strict bank/bounds validation to capture any
     * retained pre-USB frame (tagged prc_l1_usb/prc_l0_usb/lc_l1_usb/lc_l0_usb or none_in_usb). */
    if (sysmode != 2u && sysmode != 3u && sysmode != 4u) {
        puts_("lv_meta src=skipped_sysmode phys=0x000000000000 w=0 h=0 stride=0 bank=0\n");
        return;
    }

    int in_usb = (sysmode == 4u);
    u8 adam[CP_PRC_ADAM_LEN];
    u8 lc[CP_PRC_LC_LEN];
    struct sg_prc_desc pd;
    pd.phys = 0ULL; pd.valid_w = 0u; pd.valid_h = 0u;
    pd.row_stride = 0u; pd.level = 0u; pd.bank = SG_BANK_INVALID; pd.cp_addr = 0u;
    const char *src_tag = in_usb ? "none_in_usb" : "none";
    int ok = 0;

    /* Tier 2: AdamSequencer PRC 4-slot ring @ 0x01211c90 (widx @ +0x1c0, ring @ +0x20, stride 0x68) */
    if (cp_dma_ro(CP_PRC_ADAM_BASE, adam, CP_PRC_ADAM_LEN) == 0) {
        const u8 *adam_raw = adam + CP_PRC_ADAM_OFF;
        u32 widx = rd_le32(adam_raw + WF_PRC_ADAM_WIDX_OFF);
        if (widx < 4u) {
            u32 latest = (widx + 3u) & 3u;
            const u8 *slot = adam_raw + WF_PRC_ADAM_RING_OFF + latest * WF_PRC_SLOT_BYTES;
            if (sg_parse_prc_slot(slot, WF_PRC_SLOT_BYTES, &pd)) {
                if (in_usb) {
                    src_tag = (pd.level == 1u) ? "prc_l1_usb" : "prc_l0_usb";
                } else {
                    src_tag = (pd.level == 1u) ? "adam_L1" : "adam_L0";
                }
                ok = 1;
            }
        }
    }

    /* Tier 3 Fallback: LC PRC descriptor @ 0x0169d868 (5 levels x 0x10 B) */
    if (!ok && cp_dma_ro(CP_PRC_LC_BASE, lc, CP_PRC_LC_LEN) == 0) {
        const u8 *lc_raw = lc + CP_PRC_LC_OFF;
        if (sg_parse_prc_slot(lc_raw, WF_PRC_LC_SPAN_BYTES, &pd)) {
            if (in_usb) {
                src_tag = (pd.level == 1u) ? "lc_l1_usb" : "lc_l0_usb";
            } else {
                src_tag = (pd.level == 1u) ? "lc_L1" : "lc_L0";
            }
            ok = 1;
        }
    }

    puts_("lv_meta src="); puts_(src_tag);
    puts_(" phys=0x"); put_hex_n(pd.phys, 12u);
    puts_(" w="); put_u64_dec(pd.valid_w);
    puts_(" h="); put_u64_dec(pd.valid_h);
    puts_(" stride="); put_u64_dec(pd.row_stride);
    puts_(" bank="); put_u64_dec(pd.bank);
    puts_("\n");

    if (!ok || pd.phys == 0ULL || pd.valid_w == 0u || pd.valid_h == 0u) return;

    /* Downsample to <= 160px wide x <= 120px tall UYVY (max 38,400 B raw = 76.8 KB hex) */
    u32 xstep = (pd.valid_w > 320u) ? 4u : ((pd.valid_w > 160u) ? 2u : 1u);
    u32 ystep = (pd.valid_h > 240u) ? 4u : ((pd.valid_h > 120u) ? 2u : 1u);
    u32 out_w = (pd.valid_w / xstep) & ~1u;
    u32 out_h = pd.valid_h / ystep;
    if (out_w < 2u || out_h < 2u || pd.valid_w * 2u > 2560u) return;

    puts_("lv_out w="); put_u64_dec(out_w);
    puts_(" h="); put_u64_dec(out_h);
    puts_("\n== LV_UYVY_BEGIN ==\n");

    static u8 in_row[2560];
    static u8 out_row[320 * 2];

#ifndef HOST_TEST
    /* Single-shot PROT_READ mmap for Linux DRAM frames (eliminates 120x mmap/munmap tearing!) */
    const volatile u8 *frame_map_base = 0;
    void *frame_mmap_ptr = 0;
    u64 frame_mmap_len = 0ULL;
    if (pd.bank == SG_BANK_LINUX_DRAM) {
        u64 total_span = (u64)pd.valid_h * (u64)pd.row_stride;
        if (g_devmem_fd < 0 || pd.phys < RAM_LO || pd.phys + total_span > RAM_HI) {
            puts_("lv_rd_err=0\n== LV_UYVY_END ==\n");
            return;
        }
        u64 pg  = pd.phys & ~0xFFFULL;
        u64 off = pd.phys & 0xFFFULL;
        frame_mmap_len = (off + total_span + 0xFFFULL) & ~0xFFFULL;
        i64 m = sys_mmap_ro(g_devmem_fd, frame_mmap_len, pg);
        if (m < 0 && m > -4096) {
            puts_("lv_rd_err=0\n== LV_UYVY_END ==\n");
            return;
        }
        frame_mmap_ptr = (void *)(u64)m;
        frame_map_base = (const volatile u8 *)frame_mmap_ptr + off;
    }
#endif

    for (u32 oy = 0u; oy < out_h; oy++) {
        u64 rel_off = (u64)(oy * ystep) * (u64)pd.row_stride;
        u32 row_bytes = pd.valid_w * 2u;
        int rd_rc = 0;
        if (pd.bank == SG_BANK_LINUX_DRAM) {
#ifdef HOST_TEST
            rd_rc = host_devmem_read(pd.phys + rel_off, in_row, row_bytes);
#else
            const volatile u8 *src = frame_map_base + rel_off;
            for (u32 i = 0u; i < row_bytes; i++) in_row[i] = src[i];
#endif
        } else {
            rd_rc = sg_read_cp_row(&pd, rel_off, in_row, row_bytes);
        }
        if (rd_rc != 0) {
            puts_("lv_rd_err="); put_u64_dec(oy); puts_("\n");
            break;
        }
        /* Pack macropixels (U, Y0, V, Y1) preserving UYVY alignment */
        for (u32 ox = 0u; ox < out_w; ox += 2u) {
            u32 sx = (ox * xstep) & ~1u;
            u32 so = sx * 2u;
            out_row[ox * 2u + 0u] = in_row[so + 0u]; /* U */
            out_row[ox * 2u + 1u] = in_row[so + 1u]; /* Y0 */
            out_row[ox * 2u + 2u] = in_row[so + 2u]; /* V */
            out_row[ox * 2u + 3u] = in_row[so + 3u]; /* Y1 */
        }
        put_hex_bytes(out_row, out_w * 2u);
        puts_("\n");
    }

#ifndef HOST_TEST
    if (frame_mmap_ptr) {
        (void)sys_munmap(frame_mmap_ptr, frame_mmap_len);
    }
#endif
    puts_("== LV_UYVY_END ==\n");
}

static void dump_cp_word_slice(const char *tag, u32 cp_addr, u32 len) {
    u8 buf[256];
    if (len > 256u) len = 256u;
    if (cp_dma_ro(cp_addr, buf, len) != 0) {
        puts_("cp_"); puts_(tag); puts_("=DMA_ERR\n");
        return;
    }
    puts_("cp_"); puts_(tag); puts_("=");
    put_hex_bytes(buf, len);
    puts_("\n");
}

static void dump_cp_imx_live(void) {
    u8 ptr_line[64];
    if (cp_dma_ro(0x018AEB80u, ptr_line, 64u) != 0) {
        puts_("cp_imx_meta=DMA_ERR\n");
        return;
    }
    u32 imx = rd_le32(ptr_line + 0x0cu); /* 0x018AEB8C */
    puts_("cp_imx_meta imx=0x"); put_hex_n(imx, 8u);
    if (imx < 0x00100000u || imx >= 0x04000000u || (imx & 3u) != 0u) {
        puts_(" base=0x00000000\n");
        return;
    }
    u32 base = (imx + 0x4E8u) & ~0x3Fu;
    puts_(" base=0x"); put_hex_n(base, 8u); puts_("\n");
    dump_cp_word_slice("imx_slv", base, 256u);
}

void run_screen_grab(void) {
    puts_("readcheck 1 level 31\n");
    puts_("euid ");
#ifdef HOST_TEST
    puts_("0\n");
#else
    put_u64_dec((u64)sys_geteuid()); puts_("\n");
#endif
    puts_("== SCREEN_GRAB_C2_V1 (100% READ-ONLY, WAVE 19) ==\n");

    u64 appfw = 0ULL, libobj = 0ULL;
    find_lib_bases(&appfw, &libobj);
    puts_("bases appFw=0x"); put_hex_n(appfw, 16u);
    puts_(" libObj=0x"); put_hex_n(libobj, 16u);
    puts_("\n");

    u32 sm = 0u;
    if (appfw != 0ULL) {
        u32 rec = 0u, cl = 0xFFu, cl_inh = 0xFFu, log_m = 0xFFu, log_s = 0xFFu;
        u8 inh_b = 0xFFu;
        (void)pread_u32(appfw + APPFW_SYSMODE_OFF, &sm);
        (void)pread_u32(appfw + APPFW_REC_STATUS_OFF, &rec);
        (void)pread_u32(appfw + APPFW_CL_VAL_OFF, &cl);
        if (pread_self(appfw + APPFW_CL_INH_OFF, &inh_b, 1u) == 0) cl_inh = inh_b;
        (void)pread_u32(appfw + APPFW_LOG_MOVIE_OFF, &log_m);
        (void)pread_u32(appfw + APPFW_LOG_STILL_OFF, &log_s);
        u32 sid = read_top_sid_safe(appfw);

        puts_("state sysmode="); put_u64_dec(sm);
        puts_(" rec="); put_u64_dec(rec);
        puts_(" sid="); put_u64_dec(sid);
        puts_(" cl="); put_u64_dec(cl);
        puts_(" cl_inh="); put_u64_dec(cl_inh);
        puts_(" log_m="); put_u64_dec(log_m);
        puts_(" log_s="); put_u64_dec(log_s);
        puts_("\n");

        /* Snapshot all active Level 37 Cinema Lab peer dw[] states */
        dump_peer_block("og_menu",      appfw, 0x5A43BC8ULL, 12u);
        dump_peer_block("ff60p_menu",   appfw, 0x5AA80B0ULL, 14u);
        dump_peer_block("dsqmenu",      appfw, 0x5A10C08ULL, 12u);
        dump_peer_block("scope_osd",    appfw, 0x5A196D0ULL, 10u);
        dump_peer_block("xpan_stills",  appfw, 0x5A31D60ULL, 14u);
        dump_peer_block("film_rolls",   appfw, 0x5A22440ULL, 16u);
        dump_peer_block("stills_fx",    appfw, 0x5A657A8ULL, 12u);
        dump_peer_block("focus_rack",   appfw, 0x5A7F400ULL, 14u);
        dump_peer_block("frame_guides", appfw, 0x5A59068ULL, 12u);
        dump_peer_block("film_recipes", appfw, 0x5A534F0ULL, 12u);
    }

    if (libobj != 0ULL) {
        dump_osd_offbitmap(libobj);
    }

    /* Read-only CP registers + Gate 2F/IMX710/SLVS-EC X-Ray + Film Roll tables + LiveView PRC UYVY frame */
    dump_cp_word_slice("og_dsq_xpan", CP_OG_DSQ_BASE, CP_OG_DSQ_LEN);
    dump_cp_word_slice("ff60_reg",    CP_FF60_BASE,   CP_FF60_LEN);
    dump_cp_word_slice("ff60_cfg",    0x00117040u,    64u);
    dump_cp_word_slice("ff60_state",  0x00117140u,    128u);
    dump_cp_word_slice("cc_nocache",  0x01210F40u,    64u);
    dump_cp_word_slice("cc_head_l",   0x0011D800u,    64u);
    dump_cp_word_slice("spi_head",    0x011F82C0u,    192u);
    dump_cp_word_slice("spi_lane",    0x011F8440u,    64u);
    dump_cp_word_slice("spi_lane2",   0x011F8640u,    192u);
    dump_cp_imx_live();
    dump_cp_word_slice("gam_fl_p",    CP_GAM_FL_P_BASE, 64u);
    dump_cp_word_slice("gam_fl_m",    CP_GAM_FL_M_BASE, 64u);
    dump_cp_word_slice("cc1_idx",     CP_CC1_IDX_BASE, 64u);
    dump_cp_word_slice("cc1_fl",      CP_CC1_FL_BASE,  64u);
    dump_prc_liveview(sm);

    /* CT6 trailer: ct6_level1_run.check_result() checks int(done.group(1)) == done.start(1),
     * i.e. the exact byte count written BEFORE the decimal number itself (matching readcheck.c:3907). */
    puts_("== level 31 verdict: screen_grab_c2_v1 OK (read-only)\n");
    puts_("== done, bytes written before this line: ");
    out_flush();
    put_u64_dec(g_total_written);
    puts_("\n");
    out_flush();
}

#ifndef HOST_TEST
__attribute__((constructor))
static void screen_grab_ctor(void) {
    g_out_fd = (int)sys_open(RESULT_PATH, O_WRONLY_ | O_CREAT_ | O_EXCL_, 0644);
    if (g_out_fd < 0) return;

    g_mem_fd    = (int)sys_open("/proc/self/mem", O_RDONLY_, 0);
    g_devmem_fd = (int)sys_open("/dev/mem", O_RDONLY_ | O_SYNC_, 0);

    u32 dmm_h = 0u;
    void *dmm_map = (void *)0;
    u64 dmm_mlen = 0ULL;
    u64 phys = cam_dmm_alloc(DMM_BUF_SIZE, &dmm_h);
    if (phys >= RAM_LO && phys + DMM_BUF_SIZE <= RAM_HI && g_devmem_fd >= 0) {
        /* F-13a FIX: 2-page aligned map prevents SIGSEGV when (phys & 0xFFF) != 0 */
        u64 dmm_pg  = phys & ~0xFFFULL;
        u64 dmm_off = phys & 0xFFFULL;
        dmm_mlen = (dmm_off + (u64)DMM_BUF_SIZE + 0xFFFULL) & ~0xFFFULL;
        i64 m = sys_mmap_ro(g_devmem_fd, dmm_mlen, dmm_pg);
        if (!(m < 0 && m > -4096)) {
            dmm_map    = (void *)(u64)m;
            g_dmm_phys = phys;
            g_dmm_buf  = (const u8 *)dmm_map + dmm_off;
        }
    }

    run_screen_grab();

    if (dmm_map) (void)sys_munmap(dmm_map, dmm_mlen);
    if (dmm_h)   (void)cam_dmm_free(dmm_h);
    if (g_devmem_fd >= 0) { (void)sys_close(g_devmem_fd); g_devmem_fd = -1; }
    if (g_mem_fd >= 0)    { (void)sys_close(g_mem_fd);    g_mem_fd = -1; }
    if (g_out_fd >= 0)    { (void)sys_close(g_out_fd);    g_out_fd = -1; }
}
#endif
