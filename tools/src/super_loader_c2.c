/*
 * SPDX-FileCopyrightText: 2026 project-a7cii contributors
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * super_loader_c2.c — Multi-Step /tmp_wbshd RAM Super-Loader (Wave 45, Track 2)
 *
 * Target: Sony ILCE-7CM2 (a7C II), Official Firmware Ver. 2.01 (32014_05.2025101101)
 * Binary: libJit_c2_level37_super_loader_c2_v1.so (<= 32 KiB, DT_SONAME=libJit.so)
 *
 * Architecture:
 *   1. Reads a packed multi-step batch archive from /tmp_wbshd/a7cii_batch.bin
 *      (and optional <= 65,520 B chunks /tmp_wbshd/a7cii_batch.01 .. .3f) in tmpfs RAM.
 *      Zero individual step .so files ever touch /dev/nflasha6 NAND!
 *   2. Always unlinks /tmp_wbshd/a7cii_batch.bin (and any chunk files) before returning,
 *      even on corrupt header, hash mismatch, ELF preflight rejection, or step refusal.
 *   3. Verifies magic ('AC2B'), version (1), step count (1..128), header/table CRC32,
 *      archive payload SHA-256, and EVERY step's CRC32 + SHA-256 + ELF64 AArch64 ET_DYN
 *      layout BEFORE Step 1 executes.
 *   4. Executes each step .so sequentially in RAM via mmap + PT_LOAD + DT_RELA/DT_JMPREL
 *      relocation + mprotect + AArch64 dcache/icache coherency + DT_INIT/DT_INIT_ARRAY +
 *      munmap of the temporary loader mapping (preserving any persistent pb_make_block()
 *      RX/RW mappings allocated by Level 37 step constructors for 100% L36 readback and
 *      L38 Put-Back munmap compatibility).
 *   5. Evaluates /tmp_wbshd/readcheck_result.txt (and /tmp/Sony_Test_Result fallback)
 *      after every step, halting immediately on the first failing/refusing step.
 *   6. Emits a combined structured batch report to /tmp_wbshd/a7cii_batch_report.txt,
 *      final CT6-compatible summary to /tmp_wbshd/readcheck_result.txt, and concise
 *      verdict mirror to /tmp/Sony_Test_Result.
 */

#ifdef SUPER_LOADER_HOST_TEST
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#if defined(__linux__) && defined(__aarch64__)
#include <sys/mman.h>
#include <unistd.h>
#endif
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int64_t s64;
#else
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long u64;
typedef long s64;
typedef unsigned long size_t;
typedef long intptr_t;
typedef unsigned long uintptr_t;
#define NULL ((void *)0)
#endif

/* ============================================================================
 * Batch Archive Wire Format Constants ('AC2B' v1)
 * ============================================================================ */

#define A7CII_BATCH_MAGIC         0x42324341u /* 'AC2B' little-endian */
#define A7CII_BATCH_VERSION       1u
#define A7CII_BATCH_MAX_STEPS     128u
#define A7CII_BATCH_MAX_CHUNKS    64u
#define A7CII_BATCH_MAX_BYTES     (4u * 1024u * 1024u)
#define A7CII_STEP_MIN_ELF_BYTES  64u
#define A7CII_STEP_MAX_ELF_BYTES  65520u
#define A7CII_STEP_MAX_RESULT     (512u * 1024u)
#define A7CII_REPORT_BUF_BYTES    (2u * 1024u * 1024u)

#define SUPER_STEP_FLAG_SOFT_OK   1u

#define SUPER_DEFAULT_BATCH_PATH       "/tmp_wbshd/a7cii_batch.bin"
#define SUPER_DEFAULT_BATCH_CHUNK_PFX  "/tmp_wbshd/a7cii_batch."
#define SUPER_DEFAULT_RESULT_PATH      "/tmp_wbshd/readcheck_result.txt"
#define SUPER_DEFAULT_REPORT_PATH      "/tmp_wbshd/a7cii_batch_report.txt"
#define SUPER_DEFAULT_SONY_RESULT_PATH "/tmp/Sony_Test_Result"

/* Return / status codes */
#define SUPER_OK                      0
#define SUPER_ERR_IO                 -1
#define SUPER_ERR_MAGIC              -2
#define SUPER_ERR_VERSION            -3
#define SUPER_ERR_BOUNDS             -4
#define SUPER_ERR_TABLE_CRC          -5
#define SUPER_ERR_PAYLOAD_SHA        -6
#define SUPER_ERR_STEP_CRC           -7
#define SUPER_ERR_STEP_SHA           -8
#define SUPER_ERR_ELF_FORMAT         -9
#define SUPER_ERR_ELF_RELOC         -10
#define SUPER_ERR_MMAP              -11
#define SUPER_ERR_STEP_REFUSED      -12
#define SUPER_ERR_UNDO_INCOMPLETE   -13
#define SUPER_ERR_NO_RESULT         -14

/* Step verdict outcomes */
#define SUPER_VERDICT_OK              0
#define SUPER_VERDICT_REFUSED         1
#define SUPER_VERDICT_UNDO_INCOMPLETE 2
#define SUPER_VERDICT_MISSING         3
#define SUPER_VERDICT_INCOMPLETE      4

/* 64-byte archive header */
typedef struct {
    u32 magic;
    u32 version;
    u32 step_count;
    u32 flags;
    u32 total_bytes;
    u32 table_crc32;
    u8  payload_sha256[32];
    u32 chunk_count;
    u32 reserved;
} super_batch_header_t;

/* 96-byte step descriptor */
typedef struct {
    u32  step_index;
    u32  level;
    u32  elf_offset;
    u32  elf_size;
    u32  elf_crc32;
    u32  step_flags;
    u8   elf_sha256[32];
    char design[40];
} super_step_desc_t;

typedef char super_hdr_size_assert[(sizeof(super_batch_header_t) == 64) ? 1 : -1];
typedef char super_desc_size_assert[(sizeof(super_step_desc_t) == 96) ? 1 : -1];

typedef struct {
    int status_code;
    u32 steps_planned;
    u32 steps_done;
    u32 steps_soft_refused;
    u32 stopped_at; /* 0 if all completed, else 1-based step index */
    char reason[96];
} super_batch_summary_t;

/* ============================================================================
 * MinimalELF64 Definitions (Freestanding-Safe)
 * ============================================================================ */

#define SUPER_EI_NIDENT     16
#define SUPER_ELFCLASS64     2
#define SUPER_ELFDATA2LSB    1
#define SUPER_ET_DYN         3
#define SUPER_EM_AARCH64   183
#define SUPER_PT_LOAD        1
#define SUPER_PT_DYNAMIC     2
#define SUPER_PF_X           1u
#define SUPER_PF_W           2u
#define SUPER_PF_R           4u

#define SUPER_DT_NULL        0
#define SUPER_DT_PLTRELSZ    2
#define SUPER_DT_STRTAB      5
#define SUPER_DT_SYMTAB      6
#define SUPER_DT_RELA        7
#define SUPER_DT_RELASZ      8
#define SUPER_DT_RELAENT     9
#define SUPER_DT_INIT       12
#define SUPER_DT_PLTREL     20
#define SUPER_DT_JMPREL     23
#define SUPER_DT_INIT_ARRAY 25
#define SUPER_DT_INIT_ARRAYSZ 27

#define SUPER_R_AARCH64_NONE        0u
#define SUPER_R_AARCH64_ABS64     257u
#define SUPER_R_AARCH64_GLOB_DAT 1025u
#define SUPER_R_AARCH64_JUMP_SLOT 1026u
#define SUPER_R_AARCH64_RELATIVE 1027u

typedef struct {
    u8  e_ident[SUPER_EI_NIDENT];
    u16 e_type;
    u16 e_machine;
    u32 e_version;
    u64 e_entry;
    u64 e_phoff;
    u64 e_shoff;
    u32 e_flags;
    u16 e_ehsize;
    u16 e_phentsize;
    u16 e_phnum;
    u16 e_shentsize;
    u16 e_shnum;
    u16 e_shstrndx;
} super_elf64_ehdr_t;

typedef struct {
    u32 p_type;
    u32 p_flags;
    u64 p_offset;
    u64 p_vaddr;
    u64 p_paddr;
    u64 p_filesz;
    u64 p_memsz;
    u64 p_align;
} super_elf64_phdr_t;

typedef struct {
    s64 d_tag;
    u64 d_val;
} super_elf64_dyn_t;

typedef struct {
    u64 r_offset;
    u64 r_info;
    s64 r_addend;
} super_elf64_rela_t;

typedef struct {
    u32 st_name;
    u8  st_info;
    u8  st_other;
    u16 st_shndx;
    u64 st_value;
    u64 st_size;
} super_elf64_sym_t;

/* ============================================================================
 * Freestanding Memory & String Primitives
 * ============================================================================ */

static void super_memzero(void *dst, size_t n) {
    volatile u8 *p = (volatile u8 *)dst;
    size_t i;
    for (i = 0; i < n; i++) {
        p[i] = 0;
    }
}

static void super_memcpy(void *dst, const void *src, size_t n) {
    volatile u8 *d = (volatile u8 *)dst;
    const u8 *s = (const u8 *)src;
    size_t i;
    for (i = 0; i < n; i++) {
        d[i] = s[i];
    }
}

static int super_memcmp(const void *a, const void *b, size_t n) {
    const u8 *pa = (const u8 *)a;
    const u8 *pb = (const u8 *)b;
    size_t i;
    for (i = 0; i < n; i++) {
        if (pa[i] != pb[i]) {
            return (int)pa[i] - (int)pb[i];
        }
    }
    return 0;
}

static size_t super_strlen(const char *s) {
    size_t n = 0;
    if (!s) {
        return 0;
    }
    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static void super_strlcpy(char *dst, const char *src, size_t cap) {
    size_t i = 0;
    if (!dst || cap == 0) {
        return;
    }
    if (src) {
        while (i + 1 < cap && src[i] != '\0') {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static int super_mem_contains(const u8 *hay, size_t hay_len, const char *needle) {
    size_t nlen = super_strlen(needle);
    size_t i;
    if (nlen == 0) {
        return 1;
    }
    if (hay_len < nlen) {
        return 0;
    }
    for (i = 0; i + nlen <= hay_len; i++) {
        if (super_memcmp(hay + i, needle, nlen) == 0) {
            return 1;
        }
    }
    return 0;
}

static int super_mem_starts_with(const u8 *hay, size_t hay_len, const char *prefix) {
    size_t plen = super_strlen(prefix);
    if (hay_len < plen) {
        return 0;
    }
    return super_memcmp(hay, prefix, plen) == 0;
}

#ifndef SUPER_LOADER_HOST_TEST
/* Hidden freestanding compiler-support fallbacks so -Wl,--no-undefined never fails under -Oz */
__attribute__((visibility("hidden"))) void *memcpy(void *dst, const void *src, size_t n) {
    super_memcpy(dst, src, n);
    return dst;
}
__attribute__((visibility("hidden"))) void *memset(void *dst, int c, size_t n) {
    volatile u8 *p = (volatile u8 *)dst;
    size_t i;
    for (i = 0; i < n; i++) {
        p[i] = (u8)c;
    }
    return dst;
}
__attribute__((visibility("hidden"))) int memcmp(const void *a, const void *b, size_t n) {
    return super_memcmp(a, b, n);
}
__attribute__((visibility("hidden"))) void *memmove(void *dst, const void *src, size_t n) {
    volatile u8 *d = (volatile u8 *)dst;
    const u8 *s = (const u8 *)src;
    size_t i;
    if ((uintptr_t)d < (uintptr_t)s) {
        for (i = 0; i < n; i++) {
            d[i] = s[i];
        }
    } else if ((uintptr_t)d > (uintptr_t)s) {
        for (i = n; i > 0; i--) {
            d[i - 1] = s[i - 1];
        }
    }
    return dst;
}
#endif

/* ============================================================================
 * Syscall & OS Layer (Target AArch64 Freestanding vs Host Test)
 * ============================================================================ */

#ifndef SUPER_LOADER_HOST_TEST

#define AT_FDCWD        (-100L)
#define NR_unlinkat     35L
#define NR_openat       56L
#define NR_close        57L
#define NR_read         63L
#define NR_write        64L
#define NR_geteuid     175L
#define NR_munmap      215L
#define NR_mmap        222L
#define NR_mprotect    226L

#define SUPER_O_RDONLY  0L
#define SUPER_O_WRONLY  1L
#define SUPER_O_CREAT   0x40L
#define SUPER_O_EXCL    0x80L
#define SUPER_O_TRUNC   0x200L

#define SUPER_PROT_NONE  0L
#define SUPER_PROT_READ  1L
#define SUPER_PROT_WRITE 2L
#define SUPER_PROT_EXEC  4L
#define SUPER_MAP_PRIVATE   0x02L
#define SUPER_MAP_ANONYMOUS 0x20L

static long super_sc(long nr, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    register long x4 __asm__("x4") = e;
    register long x5 __asm__("x5") = f;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return x0;
}

static void super_flush_icache(const void *start, size_t len) {
    u64 ctr = 0;
    u64 dline, iline, addr, end;
    if (len == 0) {
        return;
    }
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    dline = 4ULL << ((ctr >> 16) & 0xFULL);
    iline = 4ULL << (ctr & 0xFULL);
    end = (u64)(uintptr_t)start + (u64)len;
    for (addr = (u64)(uintptr_t)start & ~(dline - 1ULL); addr < end; addr += dline) {
        __asm__ volatile("dc cvau, %0" : : "r"(addr) : "memory");
    }
    __asm__ volatile("dsb ish" : : : "memory");
    for (addr = (u64)(uintptr_t)start & ~(iline - 1ULL); addr < end; addr += iline) {
        __asm__ volatile("ic ivau, %0" : : "r"(addr) : "memory");
    }
    __asm__ volatile("dsb ish\nisb" : : : "memory");
}

static void *super_alloc_buf(size_t n) {
    size_t sz = (n + 4095UL) & ~4095UL;
    long r;
    if (sz == 0) {
        sz = 4096UL;
    }
    r = super_sc(NR_mmap, 0, (long)sz, SUPER_PROT_READ | SUPER_PROT_WRITE,
                 SUPER_MAP_PRIVATE | SUPER_MAP_ANONYMOUS, -1L, 0);
    if (r < 0 && r >= -4095L) {
        return NULL;
    }
    return (void *)r;
}

static void super_free_buf(void *p, size_t n) {
    size_t sz = (n + 4095UL) & ~4095UL;
    if (!p) {
        return;
    }
    if (sz == 0) {
        sz = 4096UL;
    }
    (void)super_sc(NR_munmap, (long)p, (long)sz, 0, 0, 0, 0);
}

static void super_unlink_file(const char *path) {
    if (path) {
        (void)super_sc(NR_unlinkat, AT_FDCWD, (long)path, 0, 0, 0, 0);
    }
}

static long super_read_file_into(const char *path, u8 *dst, size_t cap) {
    long fd = super_sc(NR_openat, AT_FDCWD, (long)path, SUPER_O_RDONLY, 0, 0, 0);
    size_t total = 0;
    if (fd < 0) {
        return -1L;
    }
    while (total < cap) {
        size_t want = cap - total;
        long r;
        if (want > 65536UL) {
            want = 65536UL;
        }
        r = super_sc(NR_read, fd, (long)(dst + total), (long)want, 0, 0, 0);
        if (r < 0) {
            (void)super_sc(NR_close, fd, 0, 0, 0, 0, 0);
            return -1L;
        }
        if (r == 0) {
            break;
        }
        total += (size_t)r;
    }
    (void)super_sc(NR_close, fd, 0, 0, 0, 0, 0);
    return (long)total;
}

static int super_write_file_all(const char *path, const u8 *src, size_t len, int excl) {
    long flags = SUPER_O_WRONLY | SUPER_O_CREAT | (excl ? SUPER_O_EXCL : SUPER_O_TRUNC);
    long fd = super_sc(NR_openat, AT_FDCWD, (long)path, flags, 0600L, 0, 0);
    size_t off = 0;
    if (fd < 0) {
        return -1;
    }
    while (off < len) {
        long w = super_sc(NR_write, fd, (long)(src + off), (long)(len - off), 0, 0, 0);
        if (w <= 0) {
            (void)super_sc(NR_close, fd, 0, 0, 0, 0, 0);
            return -1;
        }
        off += (size_t)w;
    }
    (void)super_sc(NR_close, fd, 0, 0, 0, 0, 0);
    return 0;
}

static long super_geteuid_val(void) {
    return super_sc(NR_geteuid, 0, 0, 0, 0, 0, 0);
}

#else /* SUPER_LOADER_HOST_TEST */

static void *super_alloc_buf(size_t n) {
    return calloc(1, n ? n : 1);
}

static void super_free_buf(void *p, size_t n) {
    (void)n;
    free(p);
}

static void super_unlink_file(const char *path) {
    if (path) {
        (void)remove(path);
    }
}

static long super_read_file_into(const char *path, u8 *dst, size_t cap) {
    FILE *fp;
    size_t got;
    if (!path || !dst) {
        return -1L;
    }
    fp = fopen(path, "rb");
    if (!fp) {
        return -1L;
    }
    got = fread(dst, 1, cap, fp);
    if (ferror(fp)) {
        fclose(fp);
        return -1L;
    }
    fclose(fp);
    return (long)got;
}

static int super_write_file_all(const char *path, const u8 *src, size_t len, int excl) {
    FILE *fp;
    if (!path) {
        return -1;
    }
    if (excl) {
        FILE *chk = fopen(path, "rb");
        if (chk) {
            fclose(chk);
            return -1;
        }
    }
    fp = fopen(path, "wb");
    if (!fp) {
        return -1;
    }
    if (len > 0 && fwrite(src, 1, len, fp) != len) {
        fclose(fp);
        return -1;
    }
    fclose(fp);
    return 0;
}

static long super_geteuid_val(void) {
    return 0L;
}

#endif /* SUPER_LOADER_HOST_TEST */

/* ============================================================================
 * IEEE 802.3 CRC32 & FIPS 180-4 SHA-256 (Bitwise Clean-Room, 0 Lookup Tables)
 * ============================================================================ */

static u32 super_crc32_update(u32 crc_in, const u8 *data, size_t len) {
    u32 crc = ~crc_in;
    size_t i;
    u32 b;
    for (i = 0; i < len; i++) {
        crc ^= (u32)data[i];
        for (b = 0; b < 8u; b++) {
            u32 mask = (u32)(-(int)(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static u32 super_crc32(const u8 *data, size_t len) {
    return super_crc32_update(0u, data, len);
}

static u32 super_rotr32(u32 x, u32 n) {
    return (x >> n) | (x << (32u - n));
}

static const u32 g_super_sha256_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffaU, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static void super_sha256_block(u32 st[8], const u8 blk[64]) {
    u32 w[64];
    u32 a, b, c, d, e, f, g, h;
    int i;
    for (i = 0; i < 16; i++) {
        w[i] = ((u32)blk[i * 4] << 24) | ((u32)blk[i * 4 + 1] << 16) |
               ((u32)blk[i * 4 + 2] << 8) | (u32)blk[i * 4 + 3];
    }
    for (i = 16; i < 64; i++) {
        u32 s0 = super_rotr32(w[i - 15], 7u) ^ super_rotr32(w[i - 15], 18u) ^ (w[i - 15] >> 3);
        u32 s1 = super_rotr32(w[i - 2], 17u) ^ super_rotr32(w[i - 2], 19u) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = st[0]; b = st[1]; c = st[2]; d = st[3];
    e = st[4]; f = st[5]; g = st[6]; h = st[7];
    for (i = 0; i < 64; i++) {
        u32 S1 = super_rotr32(e, 6u) ^ super_rotr32(e, 11u) ^ super_rotr32(e, 25u);
        u32 ch = (e & f) ^ ((~e) & g);
        u32 t1 = h + S1 + ch + g_super_sha256_k[i] + w[i];
        u32 S0 = super_rotr32(a, 2u) ^ super_rotr32(a, 13u) ^ super_rotr32(a, 22u);
        u32 maj = (a & b) ^ (a & c) ^ (b & c);
        u32 t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    st[0] += a; st[1] += b; st[2] += c; st[3] += d;
    st[4] += e; st[5] += f; st[6] += g; st[7] += h;
}

static void super_sha256(const u8 *data, size_t len, u8 out[32]) {
    u32 st[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    u8 tail[128];
    u64 bit_len = (u64)len * 8ULL;
    size_t full_blocks = len / 64UL;
    size_t rem = len % 64UL;
    size_t pad_len, b;
    int i;

    for (b = 0; b < full_blocks; b++) {
        super_sha256_block(st, data + b * 64UL);
    }
    super_memzero(tail, sizeof(tail));
    if (rem > 0) {
        super_memcpy(tail, data + full_blocks * 64UL, rem);
    }
    tail[rem] = 0x80u;
    pad_len = (rem < 56UL) ? 64UL : 128UL;
    for (i = 0; i < 8; i++) {
        tail[pad_len - 1UL - (size_t)i] = (u8)((bit_len >> (i * 8)) & 0xFFu);
    }
    super_sha256_block(st, tail);
    if (pad_len == 128UL) {
        super_sha256_block(st, tail + 64UL);
    }
    for (i = 0; i < 8; i++) {
        out[i * 4]     = (u8)((st[i] >> 24) & 0xFFu);
        out[i * 4 + 1] = (u8)((st[i] >> 16) & 0xFFu);
        out[i * 4 + 2] = (u8)((st[i] >> 8) & 0xFFu);
        out[i * 4 + 3] = (u8)(st[i] & 0xFFu);
    }
}

/* ============================================================================
 * Buffer Appender Helpers (Zero snprintf Dependency)
 * ============================================================================ */

typedef struct {
    u8    *buf;
    size_t len;
    size_t cap;
    int    overflow;
} super_writer_t;

static void sw_init(super_writer_t *w, u8 *buf, size_t cap) {
    w->buf = buf;
    w->len = 0;
    w->cap = cap;
    w->overflow = 0;
}

static void sw_bytes(super_writer_t *w, const u8 *src, size_t n) {
    if (w->len + n > w->cap) {
        w->overflow = 1;
        return;
    }
    super_memcpy(w->buf + w->len, src, n);
    w->len += n;
}

static void sw_str(super_writer_t *w, const char *s) {
    sw_bytes(w, (const u8 *)s, super_strlen(s));
}

static void sw_u64(super_writer_t *w, u64 v) {
    char tmp[24];
    size_t n = 0;
    if (v == 0) {
        sw_bytes(w, (const u8 *)"0", 1);
        return;
    }
    while (v > 0 && n < sizeof(tmp)) {
        tmp[n++] = (char)('0' + (v % 10ULL));
        v /= 10ULL;
    }
    while (n > 0) {
        u8 ch = (u8)tmp[--n];
        sw_bytes(w, &ch, 1);
    }
}

static void sw_hex_bytes(super_writer_t *w, const u8 *src, size_t n) {
    static const char hx[] = "0123456789abcdef";
    size_t i;
    for (i = 0; i < n; i++) {
        u8 pair[2];
        pair[0] = (u8)hx[(src[i] >> 4) & 0xFu];
        pair[1] = (u8)hx[src[i] & 0xFu];
        sw_bytes(w, pair, 2);
    }
}

/* ============================================================================
 * ELF64 AArch64 ET_DYN Validator & In-RAM Executor
 * ============================================================================ */

static int super_validate_jit_elf(const u8 *buf, size_t len, size_t *max_end_out) {
    super_elf64_ehdr_t eh;
    int has_load = 0;
    size_t max_end = 0;
    u16 i;

    if (!buf || len < sizeof(super_elf64_ehdr_t) || len > A7CII_STEP_MAX_ELF_BYTES) {
        return SUPER_ERR_ELF_FORMAT;
    }
    super_memcpy(&eh, buf, sizeof(eh));
    if (eh.e_ident[0] != 0x7Fu || eh.e_ident[1] != 'E' ||
        eh.e_ident[2] != 'L'  || eh.e_ident[3] != 'F') {
        return SUPER_ERR_ELF_FORMAT;
    }
    if (eh.e_ident[4] != SUPER_ELFCLASS64 || eh.e_ident[5] != SUPER_ELFDATA2LSB) {
        return SUPER_ERR_ELF_FORMAT;
    }
    if (eh.e_type != SUPER_ET_DYN || eh.e_machine != SUPER_EM_AARCH64) {
        return SUPER_ERR_ELF_FORMAT;
    }
    if (eh.e_phentsize != sizeof(super_elf64_phdr_t) || eh.e_phnum == 0 || eh.e_phnum > 32u) {
        return SUPER_ERR_ELF_FORMAT;
    }
    if (eh.e_phoff > len || (u64)eh.e_phnum * (u64)sizeof(super_elf64_phdr_t) > (u64)(len - (size_t)eh.e_phoff)) {
        return SUPER_ERR_ELF_FORMAT;
    }

    for (i = 0; i < eh.e_phnum; i++) {
        super_elf64_phdr_t ph;
        super_memcpy(&ph, buf + (size_t)eh.e_phoff + (size_t)i * sizeof(ph), sizeof(ph));
        if (ph.p_type == SUPER_PT_LOAD) {
            u64 seg_end;
            has_load = 1;
            if (ph.p_filesz > ph.p_memsz) {
                return SUPER_ERR_ELF_FORMAT;
            }
            if (ph.p_offset > len || ph.p_filesz > (u64)len - ph.p_offset) {
                return SUPER_ERR_ELF_FORMAT;
            }
            /* Reject W^X violations in PT_LOAD */
            if ((ph.p_flags & (SUPER_PF_W | SUPER_PF_X)) == (SUPER_PF_W | SUPER_PF_X)) {
                return SUPER_ERR_ELF_FORMAT;
            }
            if (ph.p_vaddr > (16ULL * 1024ULL * 1024ULL) || ph.p_memsz > (16ULL * 1024ULL * 1024ULL)) {
                return SUPER_ERR_ELF_FORMAT;
            }
            seg_end = (ph.p_vaddr + ph.p_memsz + 4095ULL) & ~4095ULL;
            if (seg_end > (16ULL * 1024ULL * 1024ULL)) {
                return SUPER_ERR_ELF_FORMAT;
            }
            if ((size_t)seg_end > max_end) {
                max_end = (size_t)seg_end;
            }
        } else if (ph.p_type == SUPER_PT_DYNAMIC) {
            if (ph.p_offset > len || ph.p_filesz > (u64)len - ph.p_offset) {
                return SUPER_ERR_ELF_FORMAT;
            }
        }
    }
    if (!has_load || max_end == 0) {
        return SUPER_ERR_ELF_FORMAT;
    }
    if (max_end_out) {
        *max_end_out = max_end;
    }
    return SUPER_OK;
}

#ifndef SUPER_LOADER_HOST_TEST
/* Exact 4 Ver. 2.01 libsencore.so symbols imported by CP DMA step helpers (L5/L13/L16/L17/L18). */
extern u64 super_cam_dmm_alloc(u32 size, u32 *handle) __asm__("_Z9dmm_allocjPj");
extern u64 super_cam_dmm_free(u32 handle) __asm__("_Z8dmm_freej");
extern u32 sen_dma_transfer(u32 dir, u64 src, u64 dst, u32 size);
extern int super_cam_control_cache_cp(int dir, u64 addr, u32 size) __asm__("_Z20sen_control_cache_cpimj");
#else
static uintptr_t (*g_super_host_sym_resolver)(const char *name) = NULL;
#endif

static __attribute__((unused)) int super_str_eq(const char *a, const char *b) {
    if (!a || !b) {
        return 0;
    }
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) {
            return 0;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

static __attribute__((unused)) uintptr_t super_resolve_external_sym(const char *name) {
    if (!name || name[0] == '\0') {
        return 0;
    }
#ifdef SUPER_LOADER_HOST_TEST
    if (g_super_host_sym_resolver != NULL) {
        return g_super_host_sym_resolver(name);
    }
    if (super_str_eq(name, "strlen")) {
        return (uintptr_t)&super_strlen;
    }
    return 0;
#else
    if (super_str_eq(name, "_Z9dmm_allocjPj")) {
        return (uintptr_t)&super_cam_dmm_alloc;
    }
    if (super_str_eq(name, "_Z8dmm_freej")) {
        return (uintptr_t)&super_cam_dmm_free;
    }
    if (super_str_eq(name, "sen_dma_transfer")) {
        return (uintptr_t)&sen_dma_transfer;
    }
    if (super_str_eq(name, "_Z20sen_control_cache_cpimj")) {
        return (uintptr_t)&super_cam_control_cache_cp;
    }
    if (super_str_eq(name, "strlen")) {
        return (uintptr_t)&super_strlen;
    }
    return 0;
#endif
}

#if !defined(SUPER_LOADER_HOST_TEST) || (defined(__linux__) && defined(__aarch64__))

static u8 *super_vaddr_to_ptr(u8 *base, size_t max_end, u64 val) {
    u64 b = (u64)(uintptr_t)base;
    if (val >= b && val < b + (u64)max_end) {
        return (u8 *)(uintptr_t)val;
    }
    if (val < (u64)max_end) {
        return base + (size_t)val;
    }
    return NULL;
}

static int super_apply_rela_table(
    u8 *base,
    size_t max_end,
    const super_elf64_rela_t *rela,
    size_t count,
    const super_elf64_sym_t *symtab,
    size_t symtab_limit_bytes,
    const char *strtab,
    size_t strtab_limit_bytes
) {
    size_t i;
    for (i = 0; i < count; i++) {
        u64 r_off = rela[i].r_offset;
        u32 r_type = (u32)(rela[i].r_info & 0xFFFFFFFFULL);
        u32 r_sym = (u32)(rela[i].r_info >> 32);
        s64 addend = rela[i].r_addend;
        u64 target_val = 0;
        u64 *where;

        if (r_type == SUPER_R_AARCH64_NONE) {
            continue;
        }
        if (r_off + sizeof(u64) > (u64)max_end) {
            return SUPER_ERR_ELF_RELOC;
        }
        where = (u64 *)(void *)(base + (size_t)r_off);

        if (r_type == SUPER_R_AARCH64_RELATIVE) {
            target_val = (u64)((s64)(uintptr_t)base + addend);
        } else if (r_type == SUPER_R_AARCH64_ABS64 ||
                   r_type == SUPER_R_AARCH64_GLOB_DAT ||
                   r_type == SUPER_R_AARCH64_JUMP_SLOT) {
            super_elf64_sym_t sym;
            if (!symtab || ((size_t)r_sym + 1UL) * sizeof(super_elf64_sym_t) > symtab_limit_bytes) {
                return SUPER_ERR_ELF_RELOC;
            }
            super_memcpy(&sym, (const u8 *)symtab + (size_t)r_sym * sizeof(sym), sizeof(sym));
            if (sym.st_shndx == 0) {
                size_t pos;
                int has_nul = 0;
                uintptr_t ext_addr;
                if (!strtab || (size_t)sym.st_name >= strtab_limit_bytes) {
                    return SUPER_ERR_ELF_RELOC;
                }
                for (pos = (size_t)sym.st_name; pos < strtab_limit_bytes; pos++) {
                    if (strtab[pos] == '\0') {
                        has_nul = 1;
                        break;
                    }
                }
                if (!has_nul) {
                    return SUPER_ERR_ELF_RELOC;
                }
                ext_addr = super_resolve_external_sym(strtab + (size_t)sym.st_name);
                if (ext_addr == 0) {
                    return SUPER_ERR_ELF_RELOC;
                }
                target_val = (u64)((s64)ext_addr + addend);
            } else {
                if (sym.st_value >= (u64)max_end) {
                    return SUPER_ERR_ELF_RELOC;
                }
                target_val = (u64)((s64)((uintptr_t)base + (uintptr_t)sym.st_value) + addend);
            }
        } else {
            return SUPER_ERR_ELF_RELOC;
        }
        *where = target_val;
    }
    return SUPER_OK;
}

static int super_exec_jit_elf_buffer_native(const u8 *buf, size_t len) {
    size_t max_end = 0;
    super_elf64_ehdr_t eh;
    const super_elf64_dyn_t *dyn_seg = NULL;
    size_t dyn_filesz = 0;
    u8 *base = NULL;
    u16 i;
    int rc;

    rc = super_validate_jit_elf(buf, len, &max_end);
    if (rc != SUPER_OK) {
        return rc;
    }
    super_memcpy(&eh, buf, sizeof(eh));

#ifdef SUPER_LOADER_HOST_TEST
    base = (u8 *)mmap(NULL, max_end, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) {
        return SUPER_ERR_MMAP;
    }
#else
    {
        long mr = super_sc(NR_mmap, 0, (long)max_end, SUPER_PROT_READ | SUPER_PROT_WRITE,
                           SUPER_MAP_PRIVATE | SUPER_MAP_ANONYMOUS, -1L, 0);
        if (mr < 0 && mr >= -4095L) {
            return SUPER_ERR_MMAP;
        }
        base = (u8 *)mr;
    }
#endif

    for (i = 0; i < eh.e_phnum; i++) {
        super_elf64_phdr_t ph;
        super_memcpy(&ph, buf + (size_t)eh.e_phoff + (size_t)i * sizeof(ph), sizeof(ph));
        if (ph.p_type == SUPER_PT_LOAD && ph.p_filesz > 0) {
            super_memcpy(base + (size_t)ph.p_vaddr, buf + (size_t)ph.p_offset, (size_t)ph.p_filesz);
        } else if (ph.p_type == SUPER_PT_DYNAMIC) {
            if (ph.p_vaddr + ph.p_memsz <= (u64)max_end) {
                dyn_seg = (const super_elf64_dyn_t *)(const void *)(base + (size_t)ph.p_vaddr);
                dyn_filesz = (size_t)ph.p_filesz;
            }
        }
    }

    u64 dt_init = 0;
    u64 dt_init_array = 0;
    u64 dt_init_arraysz = 0;

    if (dyn_seg != NULL) {
        u64 dt_strtab = 0;
        u64 dt_symtab = 0;
        u64 dt_rela = 0, dt_relasz = 0, dt_relaent = sizeof(super_elf64_rela_t);
        u64 dt_jmprel = 0, dt_pltrelsz = 0, dt_pltrel = SUPER_DT_RELA;
        size_t max_dyn = dyn_filesz / sizeof(super_elf64_dyn_t);
        size_t d;
        const super_elf64_sym_t *symtab_ptr = NULL;
        size_t symtab_limit = 0;
        const char *strtab_ptr = NULL;
        size_t strtab_limit = 0;

        for (d = 0; d < max_dyn; d++) {
            s64 tag = dyn_seg[d].d_tag;
            u64 val = dyn_seg[d].d_val;
            if (tag == SUPER_DT_NULL) {
                break;
            }
            switch (tag) {
                case SUPER_DT_STRTAB:       dt_strtab = val; break;
                case SUPER_DT_SYMTAB:       dt_symtab = val; break;
                case SUPER_DT_RELA:         dt_rela = val; break;
                case SUPER_DT_RELASZ:       dt_relasz = val; break;
                case SUPER_DT_RELAENT:      dt_relaent = val; break;
                case SUPER_DT_JMPREL:       dt_jmprel = val; break;
                case SUPER_DT_PLTRELSZ:     dt_pltrelsz = val; break;
                case SUPER_DT_PLTREL:       dt_pltrel = val; break;
                case SUPER_DT_INIT:         dt_init = val; break;
                case SUPER_DT_INIT_ARRAY:   dt_init_array = val; break;
                case SUPER_DT_INIT_ARRAYSZ: dt_init_arraysz = val; break;
                default: break;
            }
        }

        if (dt_symtab != 0) {
            u8 *sp = super_vaddr_to_ptr(base, max_end, dt_symtab);
            if (sp != NULL) {
                symtab_ptr = (const super_elf64_sym_t *)(const void *)sp;
                symtab_limit = max_end - (size_t)(sp - base);
            }
        }
        if (dt_strtab != 0) {
            u8 *stp = super_vaddr_to_ptr(base, max_end, dt_strtab);
            if (stp != NULL) {
                strtab_ptr = (const char *)(const void *)stp;
                strtab_limit = max_end - (size_t)(stp - base);
            }
        }

        if (dt_rela != 0 && dt_relasz != 0) {
            u8 *rp = super_vaddr_to_ptr(base, max_end, dt_rela);
            if (!rp || dt_relaent != sizeof(super_elf64_rela_t) ||
                (size_t)(rp - base) + (size_t)dt_relasz > max_end) {
                rc = SUPER_ERR_ELF_RELOC;
                goto out_unmap;
            }
            rc = super_apply_rela_table(
                base, max_end,
                (const super_elf64_rela_t *)(const void *)rp,
                (size_t)(dt_relasz / sizeof(super_elf64_rela_t)),
                symtab_ptr, symtab_limit,
                strtab_ptr, strtab_limit
            );
            if (rc != SUPER_OK) {
                goto out_unmap;
            }
        }

        if (dt_jmprel != 0 && dt_pltrelsz != 0) {
            u8 *jp = super_vaddr_to_ptr(base, max_end, dt_jmprel);
            if (!jp || dt_pltrel != SUPER_DT_RELA ||
                (size_t)(jp - base) + (size_t)dt_pltrelsz > max_end) {
                rc = SUPER_ERR_ELF_RELOC;
                goto out_unmap;
            }
            rc = super_apply_rela_table(
                base, max_end,
                (const super_elf64_rela_t *)(const void *)jp,
                (size_t)(dt_pltrelsz / sizeof(super_elf64_rela_t)),
                symtab_ptr, symtab_limit,
                strtab_ptr, strtab_limit
            );
            if (rc != SUPER_OK) {
                goto out_unmap;
            }
        }
    }

    /* Apply final segment protections and flush AArch64 instruction cache on PF_X segments */
    for (i = 0; i < eh.e_phnum; i++) {
        super_elf64_phdr_t ph;
        u64 seg_start, seg_end;
        super_memcpy(&ph, buf + (size_t)eh.e_phoff + (size_t)i * sizeof(ph), sizeof(ph));
        if (ph.p_type != SUPER_PT_LOAD || ph.p_memsz == 0) {
            continue;
        }
        seg_start = ph.p_vaddr & ~4095ULL;
        seg_end = (ph.p_vaddr + ph.p_memsz + 4095ULL) & ~4095ULL;
#ifdef SUPER_LOADER_HOST_TEST
        {
            int prot = 0;
            if (ph.p_flags & SUPER_PF_R) prot |= PROT_READ;
            if (ph.p_flags & SUPER_PF_W) prot |= PROT_WRITE;
            if (ph.p_flags & SUPER_PF_X) prot |= PROT_EXEC;
            if (mprotect(base + (size_t)seg_start, (size_t)(seg_end - seg_start), prot) != 0) {
                rc = SUPER_ERR_MMAP;
                goto out_unmap;
            }
            if (ph.p_flags & SUPER_PF_X) {
                __builtin___clear_cache((char *)(base + (size_t)seg_start), (char *)(base + (size_t)seg_end));
            }
        }
#else
        {
            long prot = 0;
            long mr;
            if (ph.p_flags & SUPER_PF_R) prot |= SUPER_PROT_READ;
            if (ph.p_flags & SUPER_PF_W) prot |= SUPER_PROT_WRITE;
            if (ph.p_flags & SUPER_PF_X) prot |= SUPER_PROT_EXEC;
            mr = super_sc(NR_mprotect, (long)(base + (size_t)seg_start), (long)(seg_end - seg_start), prot, 0, 0, 0);
            if (mr < 0) {
                rc = SUPER_ERR_MMAP;
                goto out_unmap;
            }
            if (ph.p_flags & SUPER_PF_X) {
                super_flush_icache(base + (size_t)seg_start, (size_t)(seg_end - seg_start));
            }
        }
#endif
    }

    if (dt_init != 0) {
        u8 *fn_p = super_vaddr_to_ptr(base, max_end, dt_init);
        if (!fn_p) {
            rc = SUPER_ERR_ELF_FORMAT;
            goto out_unmap;
        }
        ((void (*)(void))(uintptr_t)fn_p)();
    }

    if (dt_init_array != 0 && dt_init_arraysz >= sizeof(void *)) {
        u8 *arr_p = super_vaddr_to_ptr(base, max_end, dt_init_array);
        size_t n_fns = (size_t)(dt_init_arraysz / sizeof(void *));
        size_t k;
        if (!arr_p || (size_t)(arr_p - base) + (size_t)dt_init_arraysz > max_end) {
            rc = SUPER_ERR_ELF_FORMAT;
            goto out_unmap;
        }
        for (k = 0; k < n_fns; k++) {
            u64 raw_fn = 0;
            super_memcpy(&raw_fn, arr_p + k * sizeof(u64), sizeof(u64));
            if (raw_fn != 0 && raw_fn != ~(u64)0) {
                u8 *fn_p = super_vaddr_to_ptr(base, max_end, raw_fn);
                if (!fn_p) {
                    rc = SUPER_ERR_ELF_FORMAT;
                    goto out_unmap;
                }
                ((void (*)(void))(uintptr_t)fn_p)();
            }
        }
    }

    rc = SUPER_OK;

out_unmap:
#ifdef SUPER_LOADER_HOST_TEST
    (void)munmap(base, max_end);
#else
    (void)super_sc(NR_munmap, (long)base, (long)max_end, 0, 0, 0, 0);
#endif
    return rc;
}

#endif /* native AArch64 executor */

/* ============================================================================
 * Step Result Verdict Evaluator (/tmp_wbshd/readcheck_result.txt & /tmp/Sony_Test_Result)
 * ============================================================================ */

static int super_verify_ct6_trailer(const u8 *buf, size_t len) {
    static const char marker[] = "== done, bytes written before this line: ";
    const size_t mlen = sizeof(marker) - 1UL;
    size_t pos, p;
    u64 parsed = 0;
    int digits = 0;

    if (len < mlen + 2UL || buf[len - 1UL] != '\n') {
        return 0;
    }
    /* Scan backwards from end for the final line start */
    pos = len - 1UL;
    while (pos > 0 && buf[pos - 1UL] != '\n') {
        pos--;
    }
    if (len - pos < mlen + 2UL) {
        return 0;
    }
    if (super_memcmp(buf + pos, marker, mlen) != 0) {
        return 0;
    }
    for (p = pos + mlen; p < len - 1UL; p++) {
        if (buf[p] < '0' || buf[p] > '9') {
            return 0;
        }
        parsed = parsed * 10ULL + (u64)(buf[p] - '0');
        digits++;
    }
    return (digits > 0 && parsed == (u64)(pos + mlen)) ? 1 : 0;
}

static int super_is_write_or_check_level(u32 level, int *is_check_only) {
    *is_check_only = 0;
    switch (level) {
        case 5: case 6: case 13: case 14: case 16: case 17:
        case 19: case 20: case 24: case 25: case 32: case 37: case 38: case 40:
            return 1;
        case 18: case 23: case 36:
            *is_check_only = 1;
            return 1;
        default:
            return 0;
    }
}

static int super_find_verdict_section(const u8 *buf, size_t len, size_t *sec_off_out) {
    static const char lvl_pat[] = "\n== level ";
    static const char des_pat[] = "\n== design\n";
    const size_t lvl_len = sizeof(lvl_pat) - 1UL;
    const size_t des_len = sizeof(des_pat) - 1UL;
    size_t i;

    if (!buf || len == 0) {
        return 0;
    }
    /* Match last '\n== level ' (skips /proc diagnostic dumps before the real step section) */
    if (len >= lvl_len) {
        for (i = len - lvl_len + 1UL; i > 0UL; i--) {
            size_t pos = i - 1UL;
            if (super_memcmp(buf + pos, lvl_pat, lvl_len) == 0) {
                *sec_off_out = pos + 1UL;
                return 1;
            }
        }
    }
    /* Else match first '\n== design\n' (Level 36/37/38 format) */
    if (len >= des_len) {
        for (i = 0UL; i + des_len <= len; i++) {
            if (super_memcmp(buf + i, des_pat, des_len) == 0) {
                *sec_off_out = i + 1UL;
                return 1;
            }
        }
    }
    return 0;
}

static size_t super_compact_step_result(const u8 *raw, size_t raw_len, u8 *out_buf, size_t out_cap) {
    static const char trailer_pfx[] = "== done, bytes written before this line: ";
    const size_t tpfx_len = sizeof(trailer_pfx) - 1UL;
    size_t nl1 = 0, nl2 = 0, hdr_end = 0, sec_off = 0, tr_off = 0, pos;
    super_writer_t w;
    size_t body_bytes;

    if (!raw || raw_len == 0 || !out_buf || out_cap == 0) {
        return 0;
    }
    if (!super_mem_starts_with(raw, raw_len, "readcheck 1 level ") ||
        !super_verify_ct6_trailer(raw, raw_len)) {
        if (raw_len > out_cap) {
            return 0;
        }
        super_memcpy(out_buf, raw, raw_len);
        return raw_len;
    }

    /* Locate end of 'readcheck 1 level X\neuid Y\n' header */
    for (pos = 0; pos < raw_len; pos++) {
        if (raw[pos] == '\n') {
            if (nl1 == 0) {
                nl1 = pos + 1UL;
            } else {
                nl2 = pos + 1UL;
                break;
            }
        }
    }
    if (nl1 == 0 || nl2 == 0 || !super_mem_starts_with(raw + nl1, raw_len - nl1, "euid ")) {
        if (raw_len > out_cap) {
            return 0;
        }
        super_memcpy(out_buf, raw, raw_len);
        return raw_len;
    }
    hdr_end = nl2;

    if (!super_find_verdict_section(raw, raw_len, &sec_off) || sec_off <= hdr_end) {
        if (raw_len > out_cap) {
            return 0;
        }
        super_memcpy(out_buf, raw, raw_len);
        return raw_len;
    }

    /* Locate start of final trailer line */
    tr_off = raw_len - 1UL;
    while (tr_off > 0UL && raw[tr_off - 1UL] != '\n') {
        tr_off--;
    }
    if (tr_off <= sec_off || tr_off + tpfx_len > raw_len ||
        super_memcmp(raw + tr_off, trailer_pfx, tpfx_len) != 0) {
        if (raw_len > out_cap) {
            return 0;
        }
        super_memcpy(out_buf, raw, raw_len);
        return raw_len;
    }

    sw_init(&w, out_buf, out_cap);
    sw_bytes(&w, raw, hdr_end);
    sw_bytes(&w, raw + sec_off, tr_off - sec_off);
    sw_bytes(&w, (const u8 *)trailer_pfx, tpfx_len);
    body_bytes = w.len;
    sw_u64(&w, (u64)body_bytes);
    sw_str(&w, "\n");
    if (w.overflow) {
        return 0;
    }
    return w.len;
}

static int super_eval_step_result(const u8 *buf, size_t len, u32 level, char *reason_out, size_t reason_cap) {
    int is_check_only = 0;

    if (!buf || len == 0) {
        super_strlcpy(reason_out, "step produced no result file", reason_cap);
        return SUPER_VERDICT_MISSING;
    }
    if (super_mem_contains(buf, len, "UNDO INCOMPLETE")) {
        super_strlcpy(reason_out, "UNDO INCOMPLETE", reason_cap);
        return SUPER_VERDICT_UNDO_INCOMPLETE;
    }

    if (super_mem_starts_with(buf, len, "readcheck 1 level ")) {
        size_t sec_off = 0;
        const u8 *vbuf = buf;
        size_t vlen = len;

        if (!super_verify_ct6_trailer(buf, len)) {
            super_strlcpy(reason_out, "incomplete readcheck trailer", reason_cap);
            return SUPER_VERDICT_INCOMPLETE;
        }
        if (!super_mem_contains(buf, len, "\neuid 0\n")) {
            super_strlcpy(reason_out, "unexpected euid in step result", reason_cap);
            return SUPER_VERDICT_REFUSED;
        }
        /* Inspect problem/refusal lines ONLY inside the active verdict section (after /proc dumps) */
        if (super_find_verdict_section(buf, len, &sec_off) && sec_off < len) {
            vbuf = buf + sec_off;
            vlen = len - sec_off;
        }
        if (super_mem_starts_with(vbuf, vlen, "!! ") ||
            super_mem_contains(vbuf, vlen, "\n!! ") ||
            super_mem_contains(vbuf, vlen, "\nNOT DONE:") ||
            super_mem_starts_with(vbuf, vlen, "NOT DONE:")) {
            super_strlcpy(reason_out, "step reported refusal or problem line", reason_cap);
            return SUPER_VERDICT_REFUSED;
        }
        if (super_is_write_or_check_level(level, &is_check_only)) {
            if (is_check_only) {
                if (!super_mem_contains(vbuf, vlen, "\nverdict: READY\n") &&
                    !super_mem_contains(vbuf, vlen, "\nverdict: APPLIED\n")) {
                    super_strlcpy(reason_out, "read-only check verdict not READY/APPLIED", reason_cap);
                    return SUPER_VERDICT_REFUSED;
                }
            } else if (level == 32u) {
                if (!super_mem_contains(vbuf, vlen, "\nWRITTEN: ")) {
                    super_strlcpy(reason_out, "level 32 did not report WRITTEN", reason_cap);
                    return SUPER_VERDICT_REFUSED;
                }
            } else if (level == 40u) {
                if (!super_mem_contains(vbuf, vlen, "\nSTARTED: ")) {
                    super_strlcpy(reason_out, "level 40 did not report STARTED", reason_cap);
                    return SUPER_VERDICT_REFUSED;
                }
            } else {
                if (!super_mem_contains(vbuf, vlen, "\nDONE: ") &&
                    !super_mem_contains(vbuf, vlen, "\nNOTHING TO DO: ")) {
                    super_strlcpy(reason_out, "write step did not report DONE or NOTHING TO DO", reason_cap);
                    return SUPER_VERDICT_REFUSED;
                }
            }
        }
        super_strlcpy(reason_out, "OK", reason_cap);
        return SUPER_VERDICT_OK;
    }

    /* Fallback /tmp/Sony_Test_Result format */
    if (super_mem_contains(buf, len, "FAIL") ||
        super_mem_contains(buf, len, "REFUSED") ||
        super_mem_contains(buf, len, "ERROR") ||
        super_mem_contains(buf, len, "NOT DONE")) {
        super_strlcpy(reason_out, "Sony_Test_Result reported failure", reason_cap);
        return SUPER_VERDICT_REFUSED;
    }
    if (super_mem_starts_with(buf, len, "OK") ||
        super_mem_starts_with(buf, len, "PASS") ||
        super_mem_starts_with(buf, len, "DONE") ||
        super_mem_starts_with(buf, len, "RESULT=PASS") ||
        super_mem_contains(buf, len, "\"ok\":true") ||
        super_mem_contains(buf, len, "\"ok\": true")) {
        super_strlcpy(reason_out, "OK", reason_cap);
        return SUPER_VERDICT_OK;
    }

    super_strlcpy(reason_out, "unrecognized step result format", reason_cap);
    return SUPER_VERDICT_REFUSED;
}

/* ============================================================================
 * Batch Archive Verification & Sequential Execution Engine
 * ============================================================================ */

typedef struct {
    const char *batch_path;
    const char *batch_chunk_prefix;
    const char *result_path;
    const char *report_path;
    const char *sony_result_path;
#ifdef SUPER_LOADER_HOST_TEST
    int (*host_step_runner)(const super_step_desc_t *desc, const u8 *elf_bytes, size_t elf_len, void *ctx);
    void *host_ctx;
#endif
} super_runtime_cfg_t;

static void super_build_chunk_path(char *out, size_t out_cap, const char *prefix, u32 idx) {
    static const char hx[] = "0123456789abcdef";
    size_t plen = super_strlen(prefix);
    if (!out || out_cap < 8UL || plen + 4UL >= out_cap) {
        if (out && out_cap > 0) {
            out[0] = '\0';
        }
        return;
    }
    super_memcpy(out, prefix, plen);
    out[plen]     = hx[(idx >> 4) & 0xFu];
    out[plen + 1] = hx[idx & 0xFu];
    out[plen + 2] = '\0';
}

static void super_unlink_all_batch_files(const super_runtime_cfg_t *cfg) {
    u32 c;
    super_unlink_file(cfg->batch_path);
    if (cfg->batch_chunk_prefix && cfg->batch_chunk_prefix[0] != '\0') {
        for (c = 1u; c < A7CII_BATCH_MAX_CHUNKS; c++) {
            char cpath[512];
            super_build_chunk_path(cpath, sizeof(cpath), cfg->batch_chunk_prefix, c);
            if (cpath[0] != '\0') {
                super_unlink_file(cpath);
            }
        }
    }
}

static int super_verify_archive_buffer(const u8 *archive, size_t actual_len, super_batch_header_t *hdr_out, char *reason_out, size_t reason_cap) {
    super_batch_header_t hdr;
    size_t table_bytes, table_end;
    u32 crc, s;
    u8 sha[32];

    if (!archive || actual_len < sizeof(super_batch_header_t)) {
        super_strlcpy(reason_out, "batch archive missing or shorter than 64-byte header", reason_cap);
        return SUPER_ERR_BOUNDS;
    }
    super_memcpy(&hdr, archive, sizeof(hdr));
    if (hdr.magic != A7CII_BATCH_MAGIC) {
        super_strlcpy(reason_out, "batch magic mismatch", reason_cap);
        return SUPER_ERR_MAGIC;
    }
    if (hdr.version != A7CII_BATCH_VERSION) {
        super_strlcpy(reason_out, "batch version unsupported", reason_cap);
        return SUPER_ERR_VERSION;
    }
    if (hdr.step_count == 0 || hdr.step_count > A7CII_BATCH_MAX_STEPS) {
        super_strlcpy(reason_out, "batch step_count out of bounds", reason_cap);
        return SUPER_ERR_BOUNDS;
    }
    if (hdr.chunk_count == 0 || hdr.chunk_count > A7CII_BATCH_MAX_CHUNKS) {
        super_strlcpy(reason_out, "batch chunk_count out of bounds", reason_cap);
        return SUPER_ERR_BOUNDS;
    }
    table_bytes = (size_t)hdr.step_count * sizeof(super_step_desc_t);
    table_end = sizeof(super_batch_header_t) + table_bytes;
    if (hdr.total_bytes < table_end || hdr.total_bytes > A7CII_BATCH_MAX_BYTES || (size_t)hdr.total_bytes != actual_len) {
        super_strlcpy(reason_out, "batch total_bytes mismatch", reason_cap);
        return SUPER_ERR_BOUNDS;
    }

    /* Verify header prefix [0x00..0x14) + step descriptor table CRC32 */
    crc = super_crc32_update(0u, archive, 20UL);
    crc = super_crc32_update(crc, archive + sizeof(super_batch_header_t), table_bytes);
    if (crc != hdr.table_crc32) {
        super_strlcpy(reason_out, "batch table_crc32 mismatch", reason_cap);
        return SUPER_ERR_TABLE_CRC;
    }

    /* Verify archive payload SHA-256 over [0x40 .. total_bytes) */
    super_sha256(archive + sizeof(super_batch_header_t), actual_len - sizeof(super_batch_header_t), sha);
    if (super_memcmp(sha, hdr.payload_sha256, 32) != 0) {
        super_strlcpy(reason_out, "batch payload_sha256 mismatch", reason_cap);
        return SUPER_ERR_PAYLOAD_SHA;
    }

    /* Pre-validate EVERY step descriptor, CRC32, SHA-256, and ELF64 layout BEFORE Step 0 executes! */
    for (s = 0; s < hdr.step_count; s++) {
        super_step_desc_t desc;
        const u8 *elf_ptr;
        u32 step_crc;
        u8 step_sha[32];
        int has_nul = 0;
        size_t k;

        super_memcpy(&desc, archive + sizeof(super_batch_header_t) + (size_t)s * sizeof(desc), sizeof(desc));
        if (desc.step_index != s) {
            super_strlcpy(reason_out, "step_index sequence mismatch", reason_cap);
            return SUPER_ERR_BOUNDS;
        }
        for (k = 0; k < sizeof(desc.design); k++) {
            u8 ch = (u8)desc.design[k];
            if (ch == 0) {
                has_nul = (k > 0) ? 1 : 0;
                break;
            }
            if (ch < 0x20u || ch > 0x7Eu) {
                super_strlcpy(reason_out, "non-ASCII character in step design name", reason_cap);
                return SUPER_ERR_BOUNDS;
            }
        }
        if (!has_nul) {
            super_strlcpy(reason_out, "empty or unterminated step design name", reason_cap);
            return SUPER_ERR_BOUNDS;
        }
        if (desc.elf_size < A7CII_STEP_MIN_ELF_BYTES || desc.elf_size > A7CII_STEP_MAX_ELF_BYTES) {
            super_strlcpy(reason_out, "step elf_size out of bounds", reason_cap);
            return SUPER_ERR_BOUNDS;
        }
        if ((size_t)desc.elf_offset < table_end ||
            (size_t)desc.elf_offset > actual_len ||
            (size_t)desc.elf_size > actual_len - (size_t)desc.elf_offset) {
            super_strlcpy(reason_out, "step elf_offset/elf_size out of archive bounds", reason_cap);
            return SUPER_ERR_BOUNDS;
        }
        elf_ptr = archive + (size_t)desc.elf_offset;
        step_crc = super_crc32(elf_ptr, (size_t)desc.elf_size);
        if (step_crc != desc.elf_crc32) {
            super_strlcpy(reason_out, "step elf_crc32 mismatch", reason_cap);
            return SUPER_ERR_STEP_CRC;
        }
        super_sha256(elf_ptr, (size_t)desc.elf_size, step_sha);
        if (super_memcmp(step_sha, desc.elf_sha256, 32) != 0) {
            super_strlcpy(reason_out, "step elf_sha256 mismatch", reason_cap);
            return SUPER_ERR_STEP_SHA;
        }
        if (super_validate_jit_elf(elf_ptr, (size_t)desc.elf_size, NULL) != SUPER_OK) {
            super_strlcpy(reason_out, "step ELF64 AArch64 ET_DYN preflight failed", reason_cap);
            return SUPER_ERR_ELF_FORMAT;
        }
    }

    *hdr_out = hdr;
    super_strlcpy(reason_out, "OK", reason_cap);
    return SUPER_OK;
}

static void super_write_final_outputs(
    const super_runtime_cfg_t *cfg,
    const super_batch_summary_t *sum,
    const char *stopped_design,
    const u8 *step_blocks,
    size_t step_blocks_len
) {
    u8 *rep_buf = (u8 *)super_alloc_buf(A7CII_REPORT_BUF_BYTES + 4096UL);
    u8 res_buf[2048];
    u8 sony_buf[512];
    super_writer_t w;

    /* 1. Write /tmp_wbshd/a7cii_batch_report.txt */
    if (rep_buf != NULL) {
        sw_init(&w, rep_buf, A7CII_REPORT_BUF_BYTES + 4096UL);
        sw_str(&w, "a7cii_super_batch_report v1\n");
        sw_str(&w, "steps_planned "); sw_u64(&w, sum->steps_planned); sw_str(&w, "\n");
        sw_str(&w, "steps_done "); sw_u64(&w, sum->steps_done); sw_str(&w, "\n");
        sw_str(&w, "steps_soft_refused "); sw_u64(&w, sum->steps_soft_refused); sw_str(&w, "\n");
        sw_str(&w, "stopped_at "); sw_u64(&w, sum->stopped_at); sw_str(&w, "\n");
        sw_str(&w, "batch_status ");
        if (sum->status_code == SUPER_OK) {
            sw_str(&w, "OK\n");
        } else if (sum->stopped_at > 0) {
            sw_str(&w, "STOPPED\n");
        } else {
            sw_str(&w, "INVALID_ARCHIVE\n");
        }
        sw_str(&w, "reason "); sw_str(&w, sum->reason); sw_str(&w, "\n");
        if (step_blocks != NULL && step_blocks_len > 0) {
            sw_bytes(&w, step_blocks, step_blocks_len);
        }
        sw_str(&w, "== batch_report_complete\n");
        if (!w.overflow && cfg->report_path) {
            super_unlink_file(cfg->report_path);
            (void)super_write_file_all(cfg->report_path, rep_buf, w.len, 0);
        }
        super_free_buf(rep_buf, A7CII_REPORT_BUF_BYTES + 4096UL);
    }

    /* 2. Write CT6-compatible /tmp_wbshd/readcheck_result.txt */
    if (cfg->result_path) {
        size_t body_bytes;
        sw_init(&w, res_buf, sizeof(res_buf));
        sw_str(&w, "readcheck 1 level 37\n");
        sw_str(&w, "euid "); sw_u64(&w, (u64)super_geteuid_val()); sw_str(&w, "\n");
        sw_str(&w, "== design\nsuper_loader_c2_v1 apply\n");
        sw_str(&w, "batch steps_planned="); sw_u64(&w, sum->steps_planned);
        sw_str(&w, " steps_done="); sw_u64(&w, sum->steps_done);
        sw_str(&w, " soft_refused="); sw_u64(&w, sum->steps_soft_refused);
        sw_str(&w, " stopped_at="); sw_u64(&w, sum->stopped_at);
        sw_str(&w, "\n");
        if (sum->status_code == SUPER_OK) {
            sw_str(&w, "DONE: ");
            sw_u64(&w, sum->steps_done);
            sw_str(&w, " of ");
            sw_u64(&w, sum->steps_planned);
            sw_str(&w, " batch step(s) applied in RAM\n");
        } else {
            sw_str(&w, "!! super_loader_c2_v1: ");
            sw_str(&w, sum->reason);
            sw_str(&w, "\nNOT DONE: stopped at step ");
            sw_u64(&w, sum->stopped_at);
            if (stopped_design && stopped_design[0] != '\0') {
                sw_str(&w, " (");
                sw_str(&w, stopped_design);
                sw_str(&w, ")");
            }
            sw_str(&w, ": ");
            sw_str(&w, sum->reason);
            sw_str(&w, "\n");
        }
        sw_str(&w, "== done, bytes written before this line: ");
        body_bytes = w.len;
        sw_u64(&w, (u64)body_bytes);
        sw_str(&w, "\n");
        if (!w.overflow) {
            super_unlink_file(cfg->result_path);
            (void)super_write_file_all(cfg->result_path, res_buf, w.len, 1);
        }
    }

    /* 3. Mirror concise status to /tmp/Sony_Test_Result */
    if (cfg->sony_result_path) {
        sw_init(&w, sony_buf, sizeof(sony_buf));
        if (sum->status_code == SUPER_OK) {
            sw_str(&w, "OK steps_done=");
            sw_u64(&w, sum->steps_done);
            sw_str(&w, "/");
            sw_u64(&w, sum->steps_planned);
            sw_str(&w, "\n");
        } else {
            sw_str(&w, "FAIL stopped_at=");
            sw_u64(&w, sum->stopped_at);
            sw_str(&w, "/");
            sw_u64(&w, sum->steps_planned);
            sw_str(&w, " reason=");
            sw_str(&w, sum->reason);
            sw_str(&w, "\n");
        }
        if (!w.overflow) {
            super_unlink_file(cfg->sony_result_path);
            (void)super_write_file_all(cfg->sony_result_path, sony_buf, w.len, 0);
        }
    }
}

static int super_execute_batch(const super_runtime_cfg_t *cfg, super_batch_summary_t *sum_out) {
    u8 *archive = NULL;
    u8 *step_res_buf = NULL;
    u8 *comp_res_buf = NULL;
    u8 *blocks_buf = NULL;
    super_writer_t blocks_w;
    super_batch_header_t hdr;
    super_batch_summary_t sum;
    char stopped_design[48];
    long first_len;
    size_t actual_len = 0;
    u32 s;
    int rc;

    super_memzero(&sum, sizeof(sum));
    super_memzero(&hdr, sizeof(hdr));
    super_memzero(stopped_design, sizeof(stopped_design));
    super_strlcpy(sum.reason, "uninitialized", sizeof(sum.reason));
    sw_init(&blocks_w, NULL, 0);

    archive = (u8 *)super_alloc_buf(A7CII_BATCH_MAX_BYTES);
    step_res_buf = (u8 *)super_alloc_buf(A7CII_STEP_MAX_RESULT);
    comp_res_buf = (u8 *)super_alloc_buf(A7CII_STEP_MAX_RESULT);
    blocks_buf = (u8 *)super_alloc_buf(A7CII_REPORT_BUF_BYTES);
    if (!archive || !step_res_buf || !comp_res_buf || !blocks_buf) {
        sum.status_code = SUPER_ERR_MMAP;
        super_strlcpy(sum.reason, "failed to allocate temporary RAM buffers", sizeof(sum.reason));
        super_unlink_all_batch_files(cfg);
        goto finish;
    }
    sw_init(&blocks_w, blocks_buf, A7CII_REPORT_BUF_BYTES);

    first_len = super_read_file_into(cfg->batch_path, archive, A7CII_BATCH_MAX_BYTES);
    if (first_len < (long)sizeof(super_batch_header_t)) {
        sum.status_code = SUPER_ERR_IO;
        super_strlcpy(sum.reason, "unable to read /tmp_wbshd/a7cii_batch.bin", sizeof(sum.reason));
        super_unlink_all_batch_files(cfg);
        goto finish;
    }
    actual_len = (size_t)first_len;
    super_memcpy(&hdr, archive, sizeof(hdr));

    /* Reassemble optional tmpfs chunks (.01 .. .<chunk_count-1>) when archive > 65,520 B */
    if (hdr.magic == A7CII_BATCH_MAGIC &&
        hdr.chunk_count > 1u &&
        hdr.chunk_count <= A7CII_BATCH_MAX_CHUNKS &&
        hdr.total_bytes <= A7CII_BATCH_MAX_BYTES &&
        actual_len < (size_t)hdr.total_bytes &&
        cfg->batch_chunk_prefix != NULL) {
        u32 c;
        for (c = 1u; c < hdr.chunk_count; c++) {
            char cpath[512];
            long clen;
            super_build_chunk_path(cpath, sizeof(cpath), cfg->batch_chunk_prefix, c);
            clen = super_read_file_into(cpath, archive + actual_len, A7CII_BATCH_MAX_BYTES - actual_len);
            if (clen <= 0) {
                sum.status_code = SUPER_ERR_IO;
                super_strlcpy(sum.reason, "missing batch chunk in /tmp_wbshd", sizeof(sum.reason));
                super_unlink_all_batch_files(cfg);
                goto finish;
            }
            actual_len += (size_t)clen;
        }
    }

    /* Immediately unlink batch archive + all chunk files from /tmp_wbshd before executing any step! */
    super_unlink_all_batch_files(cfg);

    rc = super_verify_archive_buffer(archive, actual_len, &hdr, sum.reason, sizeof(sum.reason));
    if (rc != SUPER_OK) {
        sum.status_code = rc;
        goto finish;
    }
    sum.steps_planned = hdr.step_count;

    for (s = 0; s < hdr.step_count; s++) {
        super_step_desc_t desc;
        const u8 *elf_ptr;
        long rlen;
        int exec_rc, verdict;
        char step_reason[96];

        super_memcpy(&desc, archive + sizeof(super_batch_header_t) + (size_t)s * sizeof(desc), sizeof(desc));
        elf_ptr = archive + (size_t)desc.elf_offset;
        super_memzero(step_reason, sizeof(step_reason));

        /* Clear previous step result so the step constructor's O_CREAT | O_EXCL open succeeds */
        if (cfg->result_path) {
            super_unlink_file(cfg->result_path);
        }
        if (cfg->sony_result_path) {
            super_unlink_file(cfg->sony_result_path);
        }

#ifdef SUPER_LOADER_HOST_TEST
        if (cfg->host_step_runner != NULL) {
            exec_rc = cfg->host_step_runner(&desc, elf_ptr, (size_t)desc.elf_size, cfg->host_ctx);
        } else {
#if defined(__linux__) && defined(__aarch64__)
            exec_rc = super_exec_jit_elf_buffer_native(elf_ptr, (size_t)desc.elf_size);
#else
            exec_rc = SUPER_ERR_ELF_FORMAT;
#endif
        }
#else
        exec_rc = super_exec_jit_elf_buffer_native(elf_ptr, (size_t)desc.elf_size);
#endif

        if (exec_rc != SUPER_OK) {
            super_writer_t rw;
            sum.status_code = exec_rc;
            sum.stopped_at = s + 1u;
            super_strlcpy(stopped_design, desc.design, sizeof(stopped_design));
            sw_init(&rw, (u8 *)sum.reason, sizeof(sum.reason) - 1UL);
            sw_str(&rw, "step ELF loader failed (rc=");
            if (exec_rc < 0) {
                sw_str(&rw, "-");
                sw_u64(&rw, (u64)(-exec_rc));
            } else {
                sw_u64(&rw, (u64)exec_rc);
            }
            sw_str(&rw, ")");
            sum.reason[rw.len] = '\0';
            sw_str(&blocks_w, "== batch_step ");
            sw_u64(&blocks_w, s + 1u); sw_str(&blocks_w, "/"); sw_u64(&blocks_w, hdr.step_count);
            sw_str(&blocks_w, " level "); sw_u64(&blocks_w, desc.level);
            sw_str(&blocks_w, " design "); sw_str(&blocks_w, desc.design);
            sw_str(&blocks_w, " sha256 "); sw_hex_bytes(&blocks_w, desc.elf_sha256, 32);
            sw_str(&blocks_w, " status LOAD_FAIL bytes 0\n== batch_step_end\n");
            goto finish;
        }

        rlen = -1L;
        if (cfg->result_path) {
            rlen = super_read_file_into(cfg->result_path, step_res_buf, A7CII_STEP_MAX_RESULT);
        }
        if (rlen < 0 && cfg->sony_result_path) {
            rlen = super_read_file_into(cfg->sony_result_path, step_res_buf, A7CII_STEP_MAX_RESULT);
        }
        if (rlen < 0) {
            rlen = 0;
        }

        verdict = super_eval_step_result(step_res_buf, (size_t)rlen, desc.level, step_reason, sizeof(step_reason));
        {
            const u8 *emit_ptr = step_res_buf;
            size_t emit_len = (size_t)rlen;
            if (rlen > 0) {
                size_t clen = super_compact_step_result(step_res_buf, (size_t)rlen, comp_res_buf, A7CII_STEP_MAX_RESULT);
                if (clen > 0) {
                    emit_ptr = comp_res_buf;
                    emit_len = clen;
                }
            }

            if (verdict == SUPER_VERDICT_OK) {
                sum.steps_done++;
                sw_str(&blocks_w, "== batch_step ");
                sw_u64(&blocks_w, s + 1u); sw_str(&blocks_w, "/"); sw_u64(&blocks_w, hdr.step_count);
                sw_str(&blocks_w, " level "); sw_u64(&blocks_w, desc.level);
                sw_str(&blocks_w, " design "); sw_str(&blocks_w, desc.design);
                sw_str(&blocks_w, " sha256 "); sw_hex_bytes(&blocks_w, desc.elf_sha256, 32);
                sw_str(&blocks_w, " status OK bytes "); sw_u64(&blocks_w, (u64)emit_len); sw_str(&blocks_w, "\n");
                if (emit_len > 0) {
                    sw_bytes(&blocks_w, emit_ptr, emit_len);
                    if (emit_ptr[emit_len - 1] != '\n') {
                        sw_str(&blocks_w, "\n");
                    }
                }
                sw_str(&blocks_w, "== batch_step_end\n");
                continue;
            }

            if ((desc.step_flags & SUPER_STEP_FLAG_SOFT_OK) != 0u && verdict == SUPER_VERDICT_REFUSED) {
                sum.steps_soft_refused++;
                sw_str(&blocks_w, "== batch_step ");
                sw_u64(&blocks_w, s + 1u); sw_str(&blocks_w, "/"); sw_u64(&blocks_w, hdr.step_count);
                sw_str(&blocks_w, " level "); sw_u64(&blocks_w, desc.level);
                sw_str(&blocks_w, " design "); sw_str(&blocks_w, desc.design);
                sw_str(&blocks_w, " sha256 "); sw_hex_bytes(&blocks_w, desc.elf_sha256, 32);
                sw_str(&blocks_w, " status SOFT_REFUSED bytes "); sw_u64(&blocks_w, (u64)emit_len); sw_str(&blocks_w, "\n");
                if (emit_len > 0) {
                    sw_bytes(&blocks_w, emit_ptr, emit_len);
                    if (emit_ptr[emit_len - 1] != '\n') {
                        sw_str(&blocks_w, "\n");
                    }
                }
                sw_str(&blocks_w, "== batch_step_end\n");
                continue;
            }

            /* Hard failure / refusal / undo incomplete -> STOP IMMEDIATELY! */
            sum.status_code = (verdict == SUPER_VERDICT_UNDO_INCOMPLETE) ? SUPER_ERR_UNDO_INCOMPLETE
                            : (verdict == SUPER_VERDICT_MISSING) ? SUPER_ERR_NO_RESULT
                            : SUPER_ERR_STEP_REFUSED;
            sum.stopped_at = s + 1u;
            super_strlcpy(stopped_design, desc.design, sizeof(stopped_design));
            super_strlcpy(sum.reason, step_reason, sizeof(sum.reason));
            sw_str(&blocks_w, "== batch_step ");
            sw_u64(&blocks_w, s + 1u); sw_str(&blocks_w, "/"); sw_u64(&blocks_w, hdr.step_count);
            sw_str(&blocks_w, " level "); sw_u64(&blocks_w, desc.level);
            sw_str(&blocks_w, " design "); sw_str(&blocks_w, desc.design);
            sw_str(&blocks_w, " sha256 "); sw_hex_bytes(&blocks_w, desc.elf_sha256, 32);
            sw_str(&blocks_w, " status FAIL bytes "); sw_u64(&blocks_w, (u64)emit_len); sw_str(&blocks_w, "\n");
            if (emit_len > 0) {
                sw_bytes(&blocks_w, emit_ptr, emit_len);
                if (emit_ptr[emit_len - 1] != '\n') {
                    sw_str(&blocks_w, "\n");
                }
            }
            sw_str(&blocks_w, "== batch_step_end\n");
            goto finish;
        }
    }

    sum.status_code = SUPER_OK;
    super_strlcpy(sum.reason, "OK", sizeof(sum.reason));

finish:
    /* Guarantee /tmp_wbshd/a7cii_batch.bin (+ chunks) are ALWAYS unlinked before returning! */
    super_unlink_all_batch_files(cfg);
    super_write_final_outputs(
        cfg,
        &sum,
        stopped_design,
        blocks_buf,
        blocks_w.overflow ? 0UL : blocks_w.len
    );

    if (blocks_buf) {
        super_free_buf(blocks_buf, A7CII_REPORT_BUF_BYTES);
    }
    if (comp_res_buf) {
        super_free_buf(comp_res_buf, A7CII_STEP_MAX_RESULT);
    }
    if (step_res_buf) {
        super_free_buf(step_res_buf, A7CII_STEP_MAX_RESULT);
    }
    if (archive) {
        super_free_buf(archive, A7CII_BATCH_MAX_BYTES);
    }
    if (sum_out) {
        *sum_out = sum;
    }
    return sum.status_code;
}

#ifndef SUPER_LOADER_HOST_TEST
__attribute__((constructor, used))
static void super_loader_ctor(void) {
    super_runtime_cfg_t cfg;
    cfg.batch_path = SUPER_DEFAULT_BATCH_PATH;
    cfg.batch_chunk_prefix = SUPER_DEFAULT_BATCH_CHUNK_PFX;
    cfg.result_path = SUPER_DEFAULT_RESULT_PATH;
    cfg.report_path = SUPER_DEFAULT_REPORT_PATH;
    cfg.sony_result_path = SUPER_DEFAULT_SONY_RESULT_PATH;
    (void)super_execute_batch(&cfg, NULL);
}
#endif
