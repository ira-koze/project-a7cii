/*
 * scope_probe_c2_v1.c — 100% Read-Only Live Hardware Telemetry Probe for Sony ILCE-7CM2 (a7C II Ver. 2.01)
 *
 * STRICT READ-ONLY GUARANTEE (ZERO BYTES WRITTEN TO CAMERA RAM, REGISTERS, OR FLASH):
 *   - Uses ONLY sen_dma_transfer(0, ...) (direction 0: coprocessor -> temporary DMM read buffer).
 *   - ZERO sen_dma_transfer(1, ...) calls anywhere in source or compiled binary.
 *   - ZERO pwrite64 syscalls, ZERO PROT_WRITE mmaps of camera RAM, ZERO calls into libObj/appFw functions.
 *   - All process memory inspections (appFw/libObj pointers) use safe pread64 on /proc/self/mem (0 SIGSEGV risk).
 *   - Output written exclusively to /tmp_wbshd/readcheck_result.txt (O_WRONLY|O_CREAT|O_EXCL).
 *
 * Verified Ver. 2.01 addresses:
 *   - cpapp VPH UpdateYuv Ch 0: 0x02269860 (0x98 B), Ch 1: 0x022698f8 (0x98 B) [read aligned 0x02269840 + 0x180]
 *   - cpapp VPH frame counters: 0x01a7e714 (Ch 1), 0x01a7e744 (Ch 0)           [read aligned 0x01a7e700 + 0x80]
 *   - cpapp MLUT table:         0x01a7e578 (0x80 B: 4x8B slots + 4x24B cfgs)   [read aligned 0x01a7e540 + 0xc0]
 *   - cpapp VFX MLUT state:     0x01a6aefc (0x20 B)                            [read aligned 0x01a6aec0 + 0x80]
 *   - libObj Fbrm singleton:    libObj + 0x002ebde0 -> [+0x08] -> [+0x70] -> [+0x00] = OffBitmap*
 *   - libObj OffBitmap desc:    [OffBitmap + 0x08], magic 0x00abcdef, +0x08 W, +0x0a H, +0x18 rowpx, +0x1c fmt, +0x28 phys
 *   - libObj Pre-Swap hook:     [*(libObj + 0x002ec900) + 0xc8] (stock == libObj + 0x00159d80)
 *   - appFw APPFW_SYSTEM_MODE:  *(u32*)(appFw + 0x07e5d428) (3=Movie, 2=Stills, 1=Playback)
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
#define CP5G_LO          0x500000000ULL
#define CP5G_HI          0x57E000000ULL
#define CP8G_LO          0x800000000ULL
#define CP8G_HI          0x880000000ULL
#define PROBE_SLEEP_MS   80u

/* Verified Ver. 2.01 offsets */
#define APPFW_SYSMODE_OFF    0x07E5D428ULL
#define LIBOBJ_FBRM_PTR_OFF  0x002EBDE0ULL
#define LIBOBJ_GSC_PTR_OFF   0x002EC7F0ULL
#define LIBOBJ_OPS_PTR_OFF   0x002EC900ULL
#define LIBOBJ_BMP_MAGIC     0x00ABCDEFu

/* Aligned cpapp read windows (all multiples of 64 B) */
#define CP_VPH_BASE      0x02269840u
#define CP_VPH_LEN       0x00000180u
#define CP_VPH_CH0_OFF   0x20u /* 0x02269860 - 0x02269840 */
#define CP_VPH_CH1_OFF   0xB8u /* 0x022698f8 - 0x02269840 */

#define CP_CNT_BASE      0x01A7E700u
#define CP_CNT_LEN       0x00000080u
#define CP_CNT_CH1_OFF   0x14u /* 0x01a7e714 - 0x01a7e700 */
#define CP_CNT_CH0_OFF   0x44u /* 0x01a7e744 - 0x01a7e700 */

#define CP_MLUT_BASE     0x01A7E540u
#define CP_MLUT_LEN      0x000000C0u
#define CP_MLUT_OFF      0x38u /* 0x01a7e578 - 0x01a7e540 */

#define CP_VFX_BASE      0x01A6AEC0u
#define CP_VFX_LEN       0x00000080u
#define CP_VFX_OFF       0x3Cu /* 0x01a6aefc - 0x01a6aec0 */

#ifdef HOST_TEST
/* Host test harness hooks (implemented in test_scope_probe_v1.c) */
extern int  host_out_write(const void *buf, u64 len);
extern int  host_read_self_maps_chunk(char *buf, u32 cap);
extern int  host_pread_self(u64 addr, void *buf, u64 len);
extern int  host_cp_dma_read_only(u32 cp_addr, u8 *dst, u32 len);
extern int  host_devmem_read_64(u64 phys_addr, u8 out64[64]);
extern void host_sleep_ms(u32 ms);
#else
/* Real AArch64 Linux syscalls (read-only on camera memory; write only to RESULT_PATH fd) */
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
#define SYS_nanosleep_   101
#define SYS_geteuid_     175
#define SYS_munmap_      215
#define SYS_mmap_        222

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

static i64 sys_open(const char *p, int flags, int mode) {
    return sc6(SYS_openat_, AT_FDCWD_, (i64)p, flags, mode, 0, 0);
}
static i64 sys_close(int fd) { return sc6(SYS_close_, fd, 0, 0, 0, 0, 0); }
static i64 sys_read(int fd, void *b, u64 n) { return sc6(SYS_read_, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_write(int fd, const void *b, u64 n) { return sc6(SYS_write_, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_pread64(int fd, void *b, u64 n, u64 off) {
    return sc6(SYS_pread64_, fd, (i64)b, (i64)n, (i64)off, 0, 0);
}
static i64 sys_mmap_ro(int fd, u64 len, u64 off) {
    return sc6(SYS_mmap_, 0, (i64)len, PROT_READ_, MAP_SHARED_, fd, (i64)off);
}
static i64 sys_munmap(void *p, u64 len) { return sc6(SYS_munmap_, (i64)p, (i64)len, 0, 0, 0, 0); }
static i64 sys_geteuid(void) { return sc6(SYS_geteuid_, 0, 0, 0, 0, 0, 0); }
static void sys_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)sc6(SYS_nanosleep_, (i64)&ts, 0, 0, 0, 0, 0);
}

static int g_out_fd = -1;
static int g_mem_fd = -1;
static int g_devmem_fd = -1;
static u64 g_dmm_phys = 0;
static const u8 *g_dmm_buf = 0;

/* Single strictly read-only DMA helper (direction 0 ONLY) */
__attribute__((noinline))
static int cp_dma_read_only(u32 cp_addr, u8 *dst, u32 len) {
    if (!g_dmm_buf || !dst || len == 0u || len > DMM_BUF_SIZE || (cp_addr & 0x3fu) || (len & 0x3fu)) {
        return -1;
    }
    /* DIRECTION 0 ONLY: coprocessor -> temporary DMM read buffer */
    if (sen_dma_transfer(0u, (u64)cp_addr, g_dmm_phys, len) != 0u) return -2;
    for (u32 i = 0u; i < len; i++) dst[i] = g_dmm_buf[i];
    return 0;
}

static int devmem_read_64(u64 phys_addr, u8 out64[64]) {
    if (g_devmem_fd < 0 || phys_addr < RAM_LO || phys_addr + 64ULL > RAM_HI) return -1;
    u64 page = phys_addr & ~0xFFFULL;
    u64 off  = phys_addr & 0xFFFULL;
    i64 m = sys_mmap_ro(g_devmem_fd, 4096u, page);
    if (m < 0 && m > -4096) return -2;
    const volatile u8 *p = (const volatile u8 *)(u64)m + off;
    for (u32 i = 0u; i < 64u; i++) out64[i] = p[i];
    (void)sys_munmap((void *)(u64)m, 4096u);
    return 0;
}
#endif

static u32 g_total_written = 0;
#define TOTAL_CAP (512u * 1024u)

static void out_raw(const void *buf, u64 len) {
    if (g_total_written + len > TOTAL_CAP) return;
#ifdef HOST_TEST
    if (host_out_write(buf, len) == 0) g_total_written += (u32)len;
#else
    if (g_out_fd >= 0) {
        i64 r = sys_write(g_out_fd, buf, len);
        if (r > 0) g_total_written += (u32)r;
    }
#endif
}

static void puts_(const char *s) {
    u64 n = 0;
    while (s[n]) n++;
    if (n) out_raw(s, n);
}

static void put_u64_dec(u64 v) {
    char tmp[24];
    u32 n = 0;
    if (v == 0) { puts_("0"); return; }
    while (v > 0 && n < 22u) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    char rev[24];
    for (u32 i = 0; i < n; i++) rev[i] = tmp[n - 1u - i];
    out_raw(rev, n);
}

static void put_u64_hex(u64 v, u32 digits) {
    static const char H[] = "0123456789abcdef";
    char buf[18];
    if (digits > 16u) digits = 16u;
    puts_("0x");
    for (u32 i = 0; i < digits; i++) {
        u32 sh = (digits - 1u - i) * 4u;
        buf[i] = H[(v >> sh) & 0xFu];
    }
    out_raw(buf, digits);
}

static void put_hex_bytes(const u8 *b, u32 n) {
    static const char H[] = "0123456789abcdef";
    char tmp[64];
    u32 pos = 0;
    for (u32 i = 0; i < n; i++) {
        tmp[pos++] = H[b[i] >> 4];
        tmp[pos++] = H[b[i] & 0xFu];
        if (pos == 64u) { out_raw(tmp, 64u); pos = 0; }
    }
    if (pos) out_raw(tmp, pos);
}

static void put_kv_hex(const char *k, u64 v, u32 digits) {
    puts_(k); puts_("="); put_u64_hex(v, digits); puts_("\n");
}

static void put_kv_dec(const char *k, u64 v) {
    puts_(k); puts_("="); put_u64_dec(v); puts_("\n");
}

static void put_hex_blob(const char *name, const u8 *buf, u32 len) {
    puts_("HEX "); puts_(name); puts_(" "); put_hex_bytes(buf, len); puts_("\n");
}

static u16 rd16(const u8 *p) { return (u16)((u16)p[0] | ((u16)p[1] << 8)); }
static u32 rd32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}
static u64 rd64(const u8 *p) { return (u64)rd32(p) | ((u64)rd32(p + 4) << 32); }

static int str_contains(const char *line, u32 len, const char *needle) {
    u32 nlen = 0;
    while (needle[nlen]) nlen++;
    if (nlen == 0 || nlen > len) return 0;
    for (u32 i = 0; i + nlen <= len; i++) {
        u32 j = 0;
        while (j < nlen && line[i + j] == needle[j]) j++;
        if (j == nlen) return 1;
    }
    return 0;
}

static u64 parse_hex_prefix(const char *s, u32 len) {
    u64 v = 0;
    for (u32 i = 0; i < len; i++) {
        char c = s[i];
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = 10u + (u32)(c - 'a');
        else if (c >= 'A' && c <= 'F') d = 10u + (u32)(c - 'A');
        else break;
        v = (v << 4) | d;
    }
    return v;
}

static int pread_self_safe(u64 addr, void *buf, u64 len) {
    if (addr < 0x10000ULL) return -1;
#ifdef HOST_TEST
    return host_pread_self(addr, buf, len);
#else
    if (g_mem_fd < 0) return -1;
    i64 r = sys_pread64(g_mem_fd, buf, len, addr);
    return (r == (i64)len) ? 0 : -2;
#endif
}

static void parse_maps_line(const char *line, u32 llen,
                            u64 *out_appfw, u64 *out_libobj, u64 *out_libsencore) {
    /* Match first mapping of each .so (file offset 00000000) */
    if (str_contains(line, llen, " 00000000 ")) {
        u64 base = parse_hex_prefix(line, llen);
        if (!*out_appfw      && str_contains(line, llen, "/appFw.so"))      *out_appfw = base;
        if (!*out_libobj     && str_contains(line, llen, "/libObj.so"))     *out_libobj = base;
        if (!*out_libsencore && str_contains(line, llen, "/libsencore.so")) *out_libsencore = base;
    }
}

/* Stream /proc/self/maps line-by-line (handles arbitrarily large >83 KB maps with 0 static .bss) */
static void find_lib_bases(u64 *out_appfw, u64 *out_libobj, u64 *out_libsencore) {
    char chunk[2048];
    char line[512];
    u32 lpos = 0;
    int drop = 0;

    *out_appfw = 0; *out_libobj = 0; *out_libsencore = 0;

#ifndef HOST_TEST
    i64 fd = sys_open("/proc/self/maps", O_RDONLY_, 0);
    if (fd < 0) return;
#endif
    for (;;) {
#ifdef HOST_TEST
        int r = host_read_self_maps_chunk(chunk, (u32)sizeof(chunk));
#else
        i64 r = sys_read((int)fd, chunk, sizeof(chunk));
#endif
        if (r <= 0) break;
        for (u32 i = 0; i < (u32)r; i++) {
            char c = chunk[i];
            if (c == '\n') {
                if (!drop && lpos > 0u) {
                    parse_maps_line(line, lpos, out_appfw, out_libobj, out_libsencore);
                }
                lpos = 0;
                drop = 0;
            } else if (!drop) {
                if (lpos < (u32)(sizeof(line) - 1u)) {
                    line[lpos++] = c;
                } else {
                    drop = 1;
                }
            }
        }
    }
    if (!drop && lpos > 0u) {
        parse_maps_line(line, lpos, out_appfw, out_libobj, out_libsencore);
    }
#ifndef HOST_TEST
    (void)sys_close((int)fd);
#endif
}

static int probe_cp_read(u32 cp_addr, u8 *dst, u32 len) {
#ifdef HOST_TEST
    return host_cp_dma_read_only(cp_addr, dst, len);
#else
    return cp_dma_read_only(cp_addr, dst, len);
#endif
}

static int probe_devmem_read_64(u64 phys, u8 out64[64]) {
#ifdef HOST_TEST
    return host_devmem_read_64(phys, out64);
#else
    return devmem_read_64(phys, out64);
#endif
}

static void probe_sleep(u32 ms) {
#ifdef HOST_TEST
    host_sleep_ms(ms);
#else
    sys_sleep_ms(ms);
#endif
}

/* Attempt strictly read-only 64-byte luma sample ONLY if DCD==0, valid dims/bits/phys */
static void try_sample_active_y(const u8 *vph_desc, const char *ch_label) {
    u64 y_phys  = rd64(vph_desc + 0x00u);
    u16 width   = rd16(vph_desc + 0x08u);
    u16 height  = rd16(vph_desc + 0x0au);
    u32 dcd     = rd32(vph_desc + 0x30u);
    u32 wordlen = rd32(vph_desc + 0x34u);

    puts_("sample_channel="); puts_(ch_label); puts_("\n");
    if (dcd != 0u) { puts_("sample_status=SKIPPED_DCD_ON\n"); return; }
    if (wordlen > 1u) { puts_("sample_status=SKIPPED_BAD_BITS\n"); return; }
    if (width < 320u || width > 1920u || height < 180u || height > 1280u) {
        puts_("sample_status=SKIPPED_BAD_DIMS\n"); return;
    }
    if (y_phys == 0ULL || (y_phys & 0x3fULL) != 0ULL) {
        puts_("sample_status=SKIPPED_BAD_PHYS\n"); return;
    }

    u8 sample64[64];
    int rc = -1;
    if (y_phys >= RAM_LO && y_phys + 64ULL <= RAM_HI) {
        puts_("sample_bank=LINUX_DRAM\n");
        rc = probe_devmem_read_64(y_phys, sample64);
    } else if (y_phys >= CP5G_LO && y_phys + 64ULL <= CP5G_HI) {
        u32 cp_a = (u32)(0x80000000ULL + (y_phys - CP5G_LO));
        puts_("sample_bank=CP_DRAM_5G\n");
        put_kv_hex("sample_cp_addr", cp_a, 8);
        rc = probe_cp_read(cp_a, sample64, 64u);
    } else if (y_phys >= CP8G_LO && y_phys + 64ULL <= CP8G_HI) {
        u32 cp_a = (u32)(y_phys - CP8G_LO);
        puts_("sample_bank=CP_DRAM_8G\n");
        put_kv_hex("sample_cp_addr", cp_a, 8);
        rc = probe_cp_read(cp_a, sample64, 64u);
    } else {
        puts_("sample_status=SKIPPED_OOB_BANK\n");
        return;
    }

    if (rc == 0) {
        puts_("sample_status=OK\n");
        put_hex_blob("y_sample64", sample64, 64u);
    } else {
        puts_("sample_status=READ_ERR\n");
    }
}

void scope_probe_emit_header(u64 euid) {
    g_total_written = 0;
    puts_("readcheck 1 level 31\neuid ");
    put_u64_dec(euid);
    puts_("\n");
}

void scope_probe_emit_footer(void) {
    puts_("== done, bytes written before this line: ");
    put_u64_dec((u64)g_total_written);
    puts_("\n");
}

void scope_probe_run(void) {
    puts_("== scope_probe_c2_v1 begin\n");
    puts_("probe_mode=READ_ONLY_ZERO_WRITES\n");

    /* 1. Locate appFw.so, libObj.so, libsencore.so in /proc/self/maps */
    u64 appfw_base = 0, libobj_base = 0, libsencore_base = 0;
    find_lib_bases(&appfw_base, &libobj_base, &libsencore_base);
    put_kv_hex("appFw_base",      appfw_base,      16);
    put_kv_hex("libObj_base",     libobj_base,     16);
    put_kv_hex("libsencore_base", libsencore_base, 16);

    /* 2. Read appFw APPFW_SYSTEM_MODE safely */
    if (appfw_base) {
        u32 sysmode = 0xFFFFFFFFu;
        if (pread_self_safe(appfw_base + APPFW_SYSMODE_OFF, &sysmode, 4) == 0) {
            put_kv_dec("appFw_sysmode", sysmode);
        } else {
            puts_("appFw_sysmode_err=1\n");
        }
    }

    /* 3. Read libObj Pre-Swap hook pointer + OffBitmap descriptor safely (0 calls, 0 locks) */
    if (libobj_base) {
        u64 gsc_ptr = 0, ops_ptr = 0, preswap_fn = 0;
        (void)pread_self_safe(libobj_base + LIBOBJ_GSC_PTR_OFF, &gsc_ptr, 8);
        (void)pread_self_safe(libobj_base + LIBOBJ_OPS_PTR_OFF, &ops_ptr, 8);
        if (ops_ptr) (void)pread_self_safe(ops_ptr + 0xC8ULL, &preswap_fn, 8);
        put_kv_hex("libObj_gsc_ptr",    gsc_ptr,    16);
        put_kv_hex("libObj_ops_ptr",    ops_ptr,    16);
        put_kv_hex("libObj_preswap_fn", preswap_fn, 16);

        u64 fbrm = 0, fbrm_impl = 0, off_slot = 0, off_bmp = 0, on_slot = 0, on_bmp = 0;
        if (pread_self_safe(libobj_base + LIBOBJ_FBRM_PTR_OFF, &fbrm, 8) == 0 && fbrm) {
            if (pread_self_safe(fbrm + 0x08ULL, &fbrm_impl, 8) == 0 && fbrm_impl) {
                if (pread_self_safe(fbrm_impl + 0x70ULL, &off_slot, 8) == 0 && off_slot) {
                    (void)pread_self_safe(off_slot, &off_bmp, 8);
                }
                if (pread_self_safe(fbrm_impl + 0x68ULL, &on_slot, 8) == 0 && on_slot) {
                    (void)pread_self_safe(on_slot, &on_bmp, 8);
                }
            }
        }
        put_kv_hex("libObj_fbrm",    fbrm,    16);
        put_kv_hex("libObj_off_bmp", off_bmp, 16);
        put_kv_hex("libObj_on_bmp",  on_bmp,  16);

        if (off_bmp) {
            u64 desc_ptr = 0, virt_buf = 0;
            u8 desc[0x40];
            if (pread_self_safe(off_bmp + 0x08ULL, &desc_ptr, 8) == 0 &&
                pread_self_safe(off_bmp + 0x10ULL, &virt_buf, 8) == 0 &&
                desc_ptr && pread_self_safe(desc_ptr, desc, sizeof(desc)) == 0) {
                u32 magic = rd32(desc + 0x00u);
                put_kv_hex("offbmp_magic", magic, 8);
                put_kv_hex("offbmp_virt",  virt_buf, 16);
                if (magic == LIBOBJ_BMP_MAGIC) {
                    put_kv_dec("offbmp_w",     rd16(desc + 0x08u));
                    put_kv_dec("offbmp_h",     rd16(desc + 0x0au));
                    put_kv_dec("offbmp_rowpx", rd16(desc + 0x18u));
                    put_kv_dec("offbmp_fmt",   rd32(desc + 0x1cu));
                    put_kv_hex("offbmp_flags", rd32(desc + 0x20u), 8);
                    put_kv_hex("offbmp_phys",  rd64(desc + 0x28u), 10);
                }
            }
        }
    }

    /* 4. Read cpapp VPH + MLUT + VFX MLUT (Pass A -> 80ms -> Pass B, direction 0 ONLY) */
    u8 vph_a[CP_VPH_LEN], vph_b[CP_VPH_LEN];
    u8 cnt_a[CP_CNT_LEN], cnt_b[CP_CNT_LEN];
    u8 mlut_raw[CP_MLUT_LEN], vfx_raw[CP_VFX_LEN];

    int ok_va = (probe_cp_read(CP_VPH_BASE,  vph_a,    CP_VPH_LEN)  == 0);
    int ok_ca = (probe_cp_read(CP_CNT_BASE,  cnt_a,    CP_CNT_LEN)  == 0);
    int ok_ml = (probe_cp_read(CP_MLUT_BASE, mlut_raw, CP_MLUT_LEN) == 0);
    int ok_vx = (probe_cp_read(CP_VFX_BASE,  vfx_raw,  CP_VFX_LEN)  == 0);

    put_kv_dec("probe_sleep_ms", PROBE_SLEEP_MS);
    probe_sleep(PROBE_SLEEP_MS);

    int ok_cb = (probe_cp_read(CP_CNT_BASE, cnt_b, CP_CNT_LEN) == 0);
    int ok_vb = (probe_cp_read(CP_VPH_BASE, vph_b, CP_VPH_LEN) == 0);

    u32 c_a0 = ok_ca ? rd32(cnt_a + CP_CNT_CH0_OFF) : 0u;
    u32 c_a1 = ok_ca ? rd32(cnt_a + CP_CNT_CH1_OFF) : 0u;
    u32 c_b0 = ok_cb ? rd32(cnt_b + CP_CNT_CH0_OFF) : 0u;
    u32 c_b1 = ok_cb ? rd32(cnt_b + CP_CNT_CH1_OFF) : 0u;

    put_kv_dec("vph_cnt_a_ch0", c_a0);
    put_kv_dec("vph_cnt_b_ch0", c_b0);
    put_kv_dec("vph_cnt_a_ch1", c_a1);
    put_kv_dec("vph_cnt_b_ch1", c_b1);

    if (ok_va) {
        put_hex_blob("vph_a_ch0", vph_a + CP_VPH_CH0_OFF, 0x98u);
        put_hex_blob("vph_a_ch1", vph_a + CP_VPH_CH1_OFF, 0x98u);
    } else { puts_("cp_vph_a_err=1\n"); }

    if (ok_vb) {
        put_hex_blob("vph_b_ch0", vph_b + CP_VPH_CH0_OFF, 0x98u);
        put_hex_blob("vph_b_ch1", vph_b + CP_VPH_CH1_OFF, 0x98u);
    } else { puts_("cp_vph_b_err=1\n"); }

    if (ok_ml) {
        put_hex_blob("mlut_tbl", mlut_raw + CP_MLUT_OFF, 0x80u);
    } else { puts_("cp_mlut_err=1\n"); }

    if (ok_vx) {
        put_hex_blob("vfx_mlut", vfx_raw + CP_VFX_OFF, 0x20u);
    } else { puts_("cp_vfx_err=1\n"); }

    /* 5. Safe conditional 64-byte sample of active VPH luma buffer (ONLY if DCD == 0) */
    if (ok_vb) {
        u32 d0 = c_b0 - c_a0;
        u32 d1 = c_b1 - c_a1;
        const u8 *ch0 = vph_b + CP_VPH_CH0_OFF;
        const u8 *ch1 = vph_b + CP_VPH_CH1_OFF;
        if (d0 > 0u || rd16(ch0 + 0x08u) >= 320u) {
            try_sample_active_y(ch0, "ch0");
        } else if (d1 > 0u || rd16(ch1 + 0x08u) >= 320u) {
            try_sample_active_y(ch1, "ch1");
        } else {
            puts_("sample_status=SKIPPED_NO_ACTIVE_CH\n");
        }
    }

    if (ok_va && ok_vb && ok_ca && ok_cb && ok_ml && ok_vx) {
        puts_("scope_probe_status=OK\n");
        puts_("== level 31 verdict: scope_probe_c2_v1 OK (read-only)\n");
    } else {
        puts_("scope_probe_status=PARTIAL\n");
        puts_("== level 31 verdict: scope_probe_c2_v1 PARTIAL (read-only)\n");
    }
    puts_("== scope_probe_c2_v1 end\n");
}

#ifndef HOST_TEST
__attribute__((constructor))
static void scope_probe_ctor(void) {
    i64 out_fd = sys_open(RESULT_PATH, O_WRONLY_ | O_CREAT_ | O_EXCL_, 0644);
    if (out_fd < 0) return;
    g_out_fd = (int)out_fd;

    scope_probe_emit_header((u64)sys_geteuid());

    i64 mem_fd = sys_open("/proc/self/mem", O_RDONLY_, 0);
    if (mem_fd >= 0) g_mem_fd = (int)mem_fd;

    u32 dmm_handle = 0;
    u64 phys = cam_dmm_alloc(DMM_BUF_SIZE, &dmm_handle);
    i64 dm_fd = -1;
    i64 dm_map = -1;
    u64 map_len = 0;

    if (phys && (phys & 0x3fULL) == 0ULL && phys >= RAM_LO && phys + DMM_BUF_SIZE <= RAM_HI) {
        dm_fd = sys_open("/dev/mem", O_RDONLY_ | O_SYNC_, 0);
        if (dm_fd >= 0) {
            g_devmem_fd = (int)dm_fd;
            u64 lead = phys & 0xFFFULL;
            map_len = (lead + DMM_BUF_SIZE + 0xFFFULL) & ~0xFFFULL;
            dm_map = sys_mmap_ro((int)dm_fd, map_len, phys - lead);
            if (!(dm_map < 0 && dm_map >= -4095)) {
                g_dmm_phys = phys;
                g_dmm_buf  = (const u8 *)(u64)dm_map + lead;
            }
        }
    }

    scope_probe_run();

    if (!(dm_map < 0 && dm_map >= -4095) && map_len) {
        (void)sys_munmap((void *)(u64)dm_map, map_len);
    }
    if (dm_fd >= 0) (void)sys_close((int)dm_fd);
    if (phys) {
        (void)cam_dmm_free(dmm_handle);
        puts_("buffer released\n");
    }
    if (mem_fd >= 0) (void)sys_close((int)mem_fd);
    scope_probe_emit_footer();
    (void)sys_close((int)out_fd);
    g_out_fd = g_mem_fd = g_devmem_fd = -1;
    g_dmm_phys = 0;
    g_dmm_buf = 0;
}
#endif
