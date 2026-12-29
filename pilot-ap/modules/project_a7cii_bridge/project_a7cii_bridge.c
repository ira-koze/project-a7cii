/*
 * SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Project a7C II — AP-Only Pilot SD-Card Bridge Module (`project_a7cii_bridge.so`)
 * Target: Sony ILCE-7CM2 (a7C II), Official Firmware Ver. 2.01
 *
 * Architecture:
 *   - Loaded from SD card (`/pilot/modules.json`) by `/usr/lib/pilot.so` inside
 *     `im.elf` after Sony Fsys mounts the SD card (gated by `/pilot/disable`,
 *     Pilot's boot-loop fuse, and our pre-dlopen ELF model-tag verifier).
 *   - Exports `pilot_module_model_a7c2` and `pilot_module_init(const PilotApi *)`.
 *   - Zero CP NAND flashing: all Project a7C II payloads (AP menus/scopes/rolls,
 *     av-cam/libmpr, and optional RAM-only CP + cp_wake_heal modules) live on
 *     the SD card under `<SD>:/pilot/modules/project_a7cii_bridge/`, are
 *     verified against pinned FIPS 180-4 SHA-256 digests in `profile.txt`
 *     before mapping, and execute sequentially in volatile RAM via a strict,
 *     bounds-checked AArch64 ELF64 DT_INIT_ARRAY loader.
 *   - Removing the SD card or creating `/pilot/disable` (or module-local
 *     `disable`) skips every module cleanly on next cold boot.
 */
#define _GNU_SOURCE
#include "../../patch/pilot.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef _WIN32
#include <dlfcn.h>
#include <pthread.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#endif

#ifdef A7CII_BRIDGE_TEST_EXPORTS
#define BRIDGE_EXPORT __attribute__((visibility("default"), used))
#else
#define BRIDGE_EXPORT static
#endif

/* Strictly enforce ILCE-7CM2 (a7C II) model isolation */
#ifndef PILOT_MODEL_A7C2
#error "project_a7cii_bridge.c must be compiled with -DPILOT_MODEL_A7C2"
#endif

PILOT_DECLARE_MODULE_MODEL();

#define BRIDGE_SCHEMA           "a7cii-pilot-bridge.v1"
#define BRIDGE_EXPECTED_MODEL   "a7c2"
#define BRIDGE_EXPECTED_FW      "2.01"
#define BRIDGE_MAX_STEPS        128u
#define BRIDGE_MAX_NAME         96u
#define BRIDGE_MAX_KIND         16u
#define BRIDGE_MAX_STEP_BYTES   65536u
#define BRIDGE_MAX_MAP_BYTES    (2u * 1024u * 1024u)
#define BRIDGE_PROFILE_CAP      (64u * 1024u)
#define BRIDGE_DEFAULT_WAIT_MS  12000u
#define BRIDGE_DEFAULT_SETTLE_MS 1500u

#ifndef BRIDGE_RESULT_PATH
#define BRIDGE_RESULT_PATH "/tmp_wbshd/readcheck_result.txt"
#endif

#ifndef BRIDGE_MAPS_PATH
#define BRIDGE_MAPS_PATH "/proc/self/maps"
#endif

/* Portable ELF64 structures (no host <elf.h> dependency for Windows unit tests) */
#define B_ELFCLASS64          2u
#define B_ELFDATA2LSB         1u
#define B_ET_DYN              3u
#define B_EM_AARCH64          183u
#define B_PT_LOAD             1u
#define B_PT_DYNAMIC          2u
#define B_PF_X                1u
#define B_PF_W                2u
#define B_PF_R                4u
#define B_DT_NULL             0
#define B_DT_PLTRELSZ         2
#define B_DT_STRTAB           5
#define B_DT_SYMTAB           6
#define B_DT_RELA             7
#define B_DT_RELASZ           8
#define B_DT_INIT             12
#define B_DT_JMPREL           23
#define B_DT_INIT_ARRAY       25
#define B_DT_INIT_ARRAYSZ     27
#define B_SHN_UNDEF           0u
#define B_R_AARCH64_ABS64     257u
#define B_R_AARCH64_GLOB_DAT  1025u
#define B_R_AARCH64_JUMP_SLOT 1026u
#define B_R_AARCH64_RELATIVE  1027u

typedef struct {
    uint8_t  e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint64_t e_entry;
    uint64_t e_phoff;
    uint64_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} b_elf64_ehdr;

typedef struct {
    uint32_t p_type;
    uint32_t p_flags;
    uint64_t p_offset;
    uint64_t p_vaddr;
    uint64_t p_paddr;
    uint64_t p_filesz;
    uint64_t p_memsz;
    uint64_t p_align;
} b_elf64_phdr;

typedef struct {
    int64_t  d_tag;
    uint64_t d_val;
} b_elf64_dyn;

typedef struct {
    uint64_t r_offset;
    uint64_t r_info;
    int64_t  r_addend;
} b_elf64_rela;

typedef struct {
    uint32_t st_name;
    uint8_t  st_info;
    uint8_t  st_other;
    uint16_t st_shndx;
    uint64_t st_value;
    uint64_t st_size;
} b_elf64_sym;

_Static_assert(sizeof(b_elf64_ehdr) == 64, "Elf64_Ehdr");
_Static_assert(sizeof(b_elf64_phdr) == 56, "Elf64_Phdr");
_Static_assert(sizeof(b_elf64_dyn)  == 16, "Elf64_Dyn");
_Static_assert(sizeof(b_elf64_rela) == 24, "Elf64_Rela");
_Static_assert(sizeof(b_elf64_sym)  == 24, "Elf64_Sym");

/* ============================================================================
 * Compact Pure-C FIPS 180-4 SHA-256 (zero external library dependency)
 * ============================================================================ */
static const uint32_t k_sha256[64] = {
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
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static inline uint32_t rotr32(uint32_t x, uint32_t n)
{
    return (x >> n) | (x << (32u - n));
}

static void sha256_compress(uint32_t state[8], const uint8_t block[64])
{
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
        w[i] = ((uint32_t)block[i * 4 + 0] << 24) |
               ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] <<  8) |
               ((uint32_t)block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
    for (int i = 0; i < 64; ++i) {
        uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + S1 + ch + k_sha256[i] + w[i];
        uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;
        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }
    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    state[4] += e; state[5] += f; state[6] += g; state[7] += h;
}

BRIDGE_EXPORT void a7cii_bridge_sha256(const uint8_t *data, size_t len, uint8_t out[32])
{
    uint32_t state[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    size_t pos = 0;
    while (len - pos >= 64u) {
        sha256_compress(state, data + pos);
        pos += 64u;
    }
    uint8_t tail[128];
    memset(tail, 0, sizeof(tail));
    size_t rem = len - pos;
    if (rem > 0) memcpy(tail, data + pos, rem);
    tail[rem] = 0x80u;
    size_t pad_len = (rem < 56u) ? 64u : 128u;
    uint64_t bits = (uint64_t)len * 8ull;
    for (int i = 0; i < 8; ++i) {
        tail[pad_len - 1u - (size_t)i] = (uint8_t)(bits >> (i * 8));
    }
    sha256_compress(state, tail);
    if (pad_len == 128u) sha256_compress(state, tail + 64);

    for (int i = 0; i < 8; ++i) {
        out[i * 4 + 0] = (uint8_t)(state[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(state[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(state[i] >>  8);
        out[i * 4 + 3] = (uint8_t)(state[i]);
    }
}

static int parse_hex_sha256(const char *hex, uint8_t out[32])
{
    if (!hex || strlen(hex) != 64u) return 0;
    for (size_t i = 0; i < 32u; ++i) {
        int hi = -1, lo = -1;
        unsigned char c0 = (unsigned char)hex[i * 2];
        unsigned char c1 = (unsigned char)hex[i * 2 + 1];
        if (c0 >= '0' && c0 <= '9') hi = c0 - '0';
        else if (c0 >= 'a' && c0 <= 'f') hi = 10 + (c0 - 'a');
        else if (c0 >= 'A' && c0 <= 'F') hi = 10 + (c0 - 'A');
        if (c1 >= '0' && c1 <= '9') lo = c1 - '0';
        else if (c1 >= 'a' && c1 <= 'f') lo = 10 + (c1 - 'a');
        else if (c1 >= 'A' && c1 <= 'F') lo = 10 + (c1 - 'A');
        if (hi < 0 || lo < 0) return 0;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return 1;
}

/* ============================================================================
 * Profile Manifest Parser (`profile.txt`)
 * ============================================================================ */
struct bridge_step {
    char    file_name[BRIDGE_MAX_NAME];
    uint8_t sha256[32];
    char    kind[BRIDGE_MAX_KIND];
};

struct bridge_profile {
    char    profile_name[64];
    int     enabled;
    int     wait_cp;
    uint32_t wait_timeout_ms;
    uint32_t settle_ms;
    size_t  step_count;
    struct bridge_step steps[BRIDGE_MAX_STEPS];
};

static int valid_step_filename(const char *s)
{
    if (!s || !*s || s[0] == '.') return 0;
    size_t n = strlen(s);
    if (n < 4u || n >= BRIDGE_MAX_NAME) return 0;
    if (strcmp(s + n - 3u, ".so") != 0) return 0;
    if (strstr(s, "..")) return 0;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
            return 0;
    }
    return 1;
}

static int valid_step_kind(const char *k)
{
    if (!k) return 0;
    return strcmp(k, "ap") == 0 || strcmp(k, "av") == 0 ||
           strcmp(k, "cp") == 0 || strcmp(k, "mpr") == 0;
}

BRIDGE_EXPORT int a7cii_bridge_parse_profile(const char *text,
                                             struct bridge_profile *out,
                                             char *err_buf, size_t err_cap)
{
    if (!text || !out) {
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "null_arg");
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->enabled = 1;
    out->wait_cp = 0;
    out->wait_timeout_ms = BRIDGE_DEFAULT_WAIT_MS;
    out->settle_ms = BRIDGE_DEFAULT_SETTLE_MS;
    snprintf(out->profile_name, sizeof(out->profile_name), "unnamed");

    int has_schema = 0, has_model = 0, has_fw = 0;
    const char *p = text;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == ' ' || p[len - 1] == '\t'))
            --len;
        const char *start = p;
        while (len > 0 && (*start == ' ' || *start == '\t')) {
            ++start;
            --len;
        }
        p = eol ? (eol + 1) : (p + strlen(p));
        if (len == 0 || start[0] == '#') continue;

        char line[256];
        if (len >= sizeof(line)) {
            if (err_buf && err_cap) snprintf(err_buf, err_cap, "line_too_long");
            return 0;
        }
        memcpy(line, start, len);
        line[len] = '\0';

        char *eq = strchr(line, '=');
        if (!eq) {
            if (err_buf && err_cap) snprintf(err_buf, err_cap, "missing_equals");
            return 0;
        }
        *eq = '\0';
        const char *key = line;
        const char *val = eq + 1;

        if (strcmp(key, "schema") == 0) {
            if (strcmp(val, BRIDGE_SCHEMA) != 0) {
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "bad_schema");
                return 0;
            }
            has_schema = 1;
        } else if (strcmp(key, "model") == 0) {
            if (strcmp(val, BRIDGE_EXPECTED_MODEL) != 0) {
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "wrong_model");
                return 0;
            }
            has_model = 1;
        } else if (strcmp(key, "firmware") == 0) {
            if (strcmp(val, BRIDGE_EXPECTED_FW) != 0) {
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "wrong_firmware");
                return 0;
            }
            has_fw = 1;
        } else if (strcmp(key, "profile") == 0) {
            snprintf(out->profile_name, sizeof(out->profile_name), "%s", val);
        } else if (strcmp(key, "enabled") == 0) {
            if (strcmp(val, "0") == 0) out->enabled = 0;
            else if (strcmp(val, "1") == 0) out->enabled = 1;
            else {
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "bad_enabled");
                return 0;
            }
        } else if (strcmp(key, "wait_cp") == 0) {
            out->wait_cp = (strcmp(val, "1") == 0) ? 1 : 0;
        } else if (strcmp(key, "settle_ms") == 0) {
            unsigned long ms = strtoul(val, NULL, 10);
            if (ms > 10000ul) ms = 10000ul;
            out->settle_ms = (uint32_t)ms;
        } else if (strcmp(key, "wait_timeout_ms") == 0) {
            unsigned long ms = strtoul(val, NULL, 10);
            if (ms > 30000ul) ms = 30000ul;
            out->wait_timeout_ms = (uint32_t)ms;
        } else if (strcmp(key, "step") == 0) {
            if (out->step_count >= BRIDGE_MAX_STEPS) {
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "too_many_steps");
                return 0;
            }
            char fname[BRIDGE_MAX_NAME];
            char hex[80];
            char kind[BRIDGE_MAX_KIND];
            if (sscanf(val, "%95s %79s %15s", fname, hex, kind) != 3) {
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "malformed_step");
                return 0;
            }
            if (!valid_step_filename(fname)) {
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "invalid_step_filename");
                return 0;
            }
            struct bridge_step *st = &out->steps[out->step_count];
            if (!parse_hex_sha256(hex, st->sha256)) {
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "invalid_step_sha256");
                return 0;
            }
            if (!valid_step_kind(kind)) {
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "invalid_step_kind");
                return 0;
            }
            snprintf(st->file_name, sizeof(st->file_name), "%s", fname);
            snprintf(st->kind, sizeof(st->kind), "%s", kind);
            if (strcmp(kind, "cp") == 0) out->wait_cp = 1;
            out->step_count++;
        } else {
            if (err_buf && err_cap) snprintf(err_buf, err_cap, "unknown_key");
            return 0;
        }
    }

    if (!has_schema || !has_model || !has_fw) {
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "missing_required_headers");
        return 0;
    }
    return 1;
}

/* ============================================================================
 * Bounds-Checked AArch64 ELF64 DT_INIT_ARRAY Step Executor
 * ============================================================================ */
#ifndef _WIN32
static uint64_t b_page_dn(uint64_t v) { return v & ~0xfffULL; }
#endif
static uint64_t b_page_up(uint64_t v) { return (v + 0xfffULL) & ~0xfffULL; }

static int b_range_ok(uint64_t off, uint64_t len, size_t limit)
{
    if (off > (uint64_t)limit) return 0;
    if (len > (uint64_t)limit - off) return 0;
    return 1;
}

BRIDGE_EXPORT int a7cii_bridge_validate_jit_elf(const uint8_t *img, size_t sz,
                                                uint64_t *max_end_out,
                                                char *err_buf, size_t err_cap)
{
    if (!img || sz < sizeof(b_elf64_ehdr) || sz > BRIDGE_MAX_STEP_BYTES) {
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "invalid_size");
        return 0;
    }
    b_elf64_ehdr eh;
    memcpy(&eh, img, sizeof(eh));
    if (memcmp(eh.e_ident, "\x7f""ELF", 4) != 0 ||
        eh.e_ident[4] != B_ELFCLASS64 ||
        eh.e_ident[5] != B_ELFDATA2LSB ||
        eh.e_type != B_ET_DYN ||
        eh.e_machine != B_EM_AARCH64) {
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "not_aarch64_et_dyn");
        return 0;
    }
    if (eh.e_phentsize != sizeof(b_elf64_phdr) || eh.e_phnum == 0 || eh.e_phnum > 64u ||
        !b_range_ok(eh.e_phoff, (uint64_t)eh.e_phnum * sizeof(b_elf64_phdr), sz)) {
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "bad_phdrs");
        return 0;
    }
    uint64_t max_end = 0;
    int has_dyn = 0;
    for (uint16_t i = 0; i < eh.e_phnum; ++i) {
        b_elf64_phdr ph;
        memcpy(&ph, img + eh.e_phoff + (uint64_t)i * sizeof(b_elf64_phdr), sizeof(ph));
        if (ph.p_type == B_PT_LOAD) {
            if (ph.p_filesz > ph.p_memsz || !b_range_ok(ph.p_offset, ph.p_filesz, sz)) {
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "bad_load_seg");
                return 0;
            }
            if (ph.p_vaddr > BRIDGE_MAX_MAP_BYTES || ph.p_memsz > BRIDGE_MAX_MAP_BYTES) {
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "load_seg_too_large");
                return 0;
            }
            uint64_t end = b_page_up(ph.p_vaddr + ph.p_memsz);
            if (end > BRIDGE_MAX_MAP_BYTES) {
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "image_exceeds_2mib");
                return 0;
            }
            if (end > max_end) max_end = end;
        } else if (ph.p_type == B_PT_DYNAMIC) {
            has_dyn = 1;
        }
    }
    if (!max_end || !has_dyn) {
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "missing_load_or_dynamic");
        return 0;
    }
    if (max_end_out) *max_end_out = max_end;
    return 1;
}

#ifndef _WIN32
static int read_result_status(char *snippet, size_t cap)
{
    if (snippet && cap) snippet[0] = '\0';
    int fd = open(BRIDGE_RESULT_PATH, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        if (snippet && cap) snprintf(snippet, cap, "no_result_file");
        return 0;
    }
    char buf[512];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) {
        if (snippet && cap) snprintf(snippet, cap, "empty_result");
        return 0;
    }
    buf[n] = '\0';
    if (snippet && cap) {
        size_t copy_n = (size_t)n;
        if (copy_n > 96u) copy_n = 96u;
        for (size_t i = 0; i < copy_n; ++i) {
            char c = buf[i];
            snippet[i] = (c == '\r' || c == '\n') ? ' ' : c;
        }
        snippet[copy_n] = '\0';
    }
    if (strstr(buf, "DONE") != NULL || strstr(buf, "NOTHING TO DO") != NULL) {
        return 1;
    }
    return 0;
}

typedef void *(*bridge_sym_resolver_fn)(const char *name);

static void *default_sym_resolver(const char *name)
{
    return dlsym(RTLD_DEFAULT, name);
}

BRIDGE_EXPORT int a7cii_bridge_exec_jit_elf_buffer(const uint8_t *img, size_t sz,
                                                   bridge_sym_resolver_fn resolver,
                                                   char *err_buf, size_t err_cap)
{
    uint64_t max_end = 0;
    if (!a7cii_bridge_validate_jit_elf(img, sz, &max_end, err_buf, err_cap))
        return 0;
    if (!resolver) resolver = default_sym_resolver;

    b_elf64_ehdr eh;
    memcpy(&eh, img, sizeof(eh));
    uint8_t *base = (uint8_t *)mmap(NULL, (size_t)max_end, PROT_READ | PROT_WRITE,
                                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) {
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "mmap_failed");
        return 0;
    }

    b_elf64_phdr dyn_ph;
    memset(&dyn_ph, 0, sizeof(dyn_ph));
    for (uint16_t i = 0; i < eh.e_phnum; ++i) {
        b_elf64_phdr ph;
        memcpy(&ph, img + eh.e_phoff + (uint64_t)i * sizeof(b_elf64_phdr), sizeof(ph));
        if (ph.p_type == B_PT_LOAD && ph.p_filesz > 0) {
            memcpy(base + ph.p_vaddr, img + ph.p_offset, (size_t)ph.p_filesz);
        } else if (ph.p_type == B_PT_DYNAMIC) {
            dyn_ph = ph;
        }
    }

    if (!b_range_ok(dyn_ph.p_vaddr, dyn_ph.p_memsz, (size_t)max_end)) {
        munmap(base, (size_t)max_end);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "bad_dynamic_vaddr");
        return 0;
    }

    const b_elf64_dyn *dyn = (const b_elf64_dyn *)(base + dyn_ph.p_vaddr);
    size_t max_dyn = (size_t)(dyn_ph.p_memsz / sizeof(b_elf64_dyn));
    uint64_t rela_off = 0, rela_sz = 0, jmprel_off = 0, jmprel_sz = 0;
    uint64_t symtab_off = 0, strtab_off = 0;
    uint64_t init_fn_off = 0, init_arr_off = 0, init_arr_sz = 0;

    for (size_t i = 0; i < max_dyn && dyn[i].d_tag != B_DT_NULL; ++i) {
        switch (dyn[i].d_tag) {
            case B_DT_RELA:         rela_off = dyn[i].d_val; break;
            case B_DT_RELASZ:       rela_sz = dyn[i].d_val; break;
            case B_DT_JMPREL:       jmprel_off = dyn[i].d_val; break;
            case B_DT_PLTRELSZ:     jmprel_sz = dyn[i].d_val; break;
            case B_DT_SYMTAB:       symtab_off = dyn[i].d_val; break;
            case B_DT_STRTAB:       strtab_off = dyn[i].d_val; break;
            case B_DT_INIT:         init_fn_off = dyn[i].d_val; break;
            case B_DT_INIT_ARRAY:   init_arr_off = dyn[i].d_val; break;
            case B_DT_INIT_ARRAYSZ: init_arr_sz = dyn[i].d_val; break;
            default: break;
        }
    }

    const b_elf64_sym *syms = (symtab_off && symtab_off < max_end)
        ? (const b_elf64_sym *)(base + symtab_off) : NULL;
    const char *strs = (strtab_off && strtab_off < max_end)
        ? (const char *)(base + strtab_off) : NULL;

    for (int pass = 0; pass < 2; ++pass) {
        uint64_t roff = (pass == 0) ? rela_off : jmprel_off;
        uint64_t rsz  = (pass == 0) ? rela_sz  : jmprel_sz;
        if (!roff || !rsz) continue;
        if (!b_range_ok(roff, rsz, (size_t)max_end)) {
            munmap(base, (size_t)max_end);
            if (err_buf && err_cap) snprintf(err_buf, err_cap, "bad_rela_bounds");
            return 0;
        }
        const b_elf64_rela *rel = (const b_elf64_rela *)(base + roff);
        size_t cnt = (size_t)(rsz / sizeof(b_elf64_rela));
        for (size_t i = 0; i < cnt; ++i) {
            if (!b_range_ok(rel[i].r_offset, 8u, (size_t)max_end)) {
                munmap(base, (size_t)max_end);
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "bad_reloc_target");
                return 0;
            }
            uint32_t type = (uint32_t)(rel[i].r_info & 0xffffffffull);
            uint32_t sidx = (uint32_t)(rel[i].r_info >> 32);
            uint64_t *slot = (uint64_t *)(base + rel[i].r_offset);

            if (type == B_R_AARCH64_RELATIVE) {
                *slot = (uint64_t)(uintptr_t)base + (uint64_t)rel[i].r_addend;
            } else if (type == B_R_AARCH64_JUMP_SLOT ||
                       type == B_R_AARCH64_GLOB_DAT ||
                       type == B_R_AARCH64_ABS64) {
                uint64_t target = 0;
                if (syms && sidx != 0) {
                    if (!b_range_ok(symtab_off + (uint64_t)sidx * sizeof(b_elf64_sym),
                                    sizeof(b_elf64_sym), (size_t)max_end)) {
                        munmap(base, (size_t)max_end);
                        if (err_buf && err_cap) snprintf(err_buf, err_cap, "bad_sym_idx");
                        return 0;
                    }
                    if (syms[sidx].st_shndx != B_SHN_UNDEF) {
                        target = (uint64_t)(uintptr_t)base + syms[sidx].st_value;
                    } else if (strs && strtab_off + syms[sidx].st_name < max_end) {
                        const char *sym_name = strs + syms[sidx].st_name;
                        void *resolved = resolver(sym_name);
                        if (!resolved) {
                            munmap(base, (size_t)max_end);
                            if (err_buf && err_cap)
                                snprintf(err_buf, err_cap, "unresolved_sym:%s", sym_name);
                            return 0;
                        }
                        target = (uint64_t)(uintptr_t)resolved;
                    } else {
                        munmap(base, (size_t)max_end);
                        if (err_buf && err_cap) snprintf(err_buf, err_cap, "missing_strtab");
                        return 0;
                    }
                }
                *slot = target + (uint64_t)rel[i].r_addend;
            } else {
                munmap(base, (size_t)max_end);
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "unsupported_reloc:%u", type);
                return 0;
            }
        }
    }

    for (uint16_t i = 0; i < eh.e_phnum; ++i) {
        b_elf64_phdr ph;
        memcpy(&ph, img + eh.e_phoff + (uint64_t)i * sizeof(b_elf64_phdr), sizeof(ph));
        if (ph.p_type == B_PT_LOAD) {
            uint64_t lo = b_page_dn(ph.p_vaddr);
            uint64_t hi = b_page_up(ph.p_vaddr + ph.p_memsz);
            int prot = 0;
            if (ph.p_flags & B_PF_R) prot |= PROT_READ;
            if (ph.p_flags & B_PF_W) prot |= PROT_WRITE;
            if (ph.p_flags & B_PF_X) prot |= PROT_EXEC;
            if (mprotect(base + lo, (size_t)(hi - lo), prot) != 0) {
                munmap(base, (size_t)max_end);
                if (err_buf && err_cap) snprintf(err_buf, err_cap, "mprotect_failed");
                return 0;
            }
        }
    }
    __builtin___clear_cache((char *)base, (char *)(base + max_end));

    (void)unlink(BRIDGE_RESULT_PATH);

    if (init_fn_off) {
        if (!b_range_ok(init_fn_off, 4u, (size_t)max_end)) {
            munmap(base, (size_t)max_end);
            if (err_buf && err_cap) snprintf(err_buf, err_cap, "bad_dt_init");
            return 0;
        }
        void (*fn)(void) = (void (*)(void))(uintptr_t)(base + init_fn_off);
        fn();
    }
    if (init_arr_off && init_arr_sz) {
        if (!b_range_ok(init_arr_off, init_arr_sz, (size_t)max_end)) {
            munmap(base, (size_t)max_end);
            if (err_buf && err_cap) snprintf(err_buf, err_cap, "bad_init_array");
            return 0;
        }
        const uint64_t *arr = (const uint64_t *)(base + init_arr_off);
        size_t cnt = (size_t)(init_arr_sz / sizeof(uint64_t));
        for (size_t i = 0; i < cnt; ++i) {
            if (arr[i] == 0 || arr[i] == (uint64_t)-1) continue;
            void (*fn)(void) = (void (*)(void))(uintptr_t)arr[i];
            fn();
        }
    }

    munmap(base, (size_t)max_end);
    return 1;
}

static int proc_maps_has_substring(const char *needle)
{
    int fd = open(BRIDGE_MAPS_PATH, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    char buf[4096];
    char tail[128];
    size_t tail_len = 0;
    int found = 0;
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf) - 1);
        if (n <= 0) break;
        buf[n] = '\0';
        if (strstr(buf, needle) != NULL) {
            found = 1;
            break;
        }
        if (tail_len > 0) {
            char bridge[256];
            size_t head = (size_t)n < 120u ? (size_t)n : 120u;
            memcpy(bridge, tail, tail_len);
            memcpy(bridge + tail_len, buf, head);
            bridge[tail_len + head] = '\0';
            if (strstr(bridge, needle) != NULL) {
                found = 1;
                break;
            }
        }
        tail_len = (size_t)n < 64u ? (size_t)n : 64u;
        memcpy(tail, buf + ((size_t)n - tail_len), tail_len);
    }
    close(fd);
    return found;
}

static void sleep_ms(uint32_t ms)
{
    struct timespec ts;
    ts.tv_sec = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {}
}

static int wait_for_camera_ready(int wait_cp, uint32_t timeout_ms, uint32_t settle_ms)
{
    uint32_t elapsed = 0;
    const uint32_t step_ms = 200u;
    while (elapsed <= timeout_ms) {
        int ok = proc_maps_has_substring("appFw.so") &&
                 proc_maps_has_substring("libObj.so") &&
                 proc_maps_has_substring("libmpr.so");
        if (ok && wait_cp) {
            ok = proc_maps_has_substring("libsencore.so");
        }
        if (ok) {
            if (settle_ms > 0) sleep_ms(settle_ms);
            return 1;
        }
        sleep_ms(step_ms);
        elapsed += step_ms;
    }
    return 0;
}

static void bridge_log(const PilotApi *api, const char *msg)
{
    if (!api || !msg) return;
    if (api->mlog && api->mlog->print) {
        (void)api->mlog->print(api->mlog, msg);
    } else if (api->log && api->log->print) {
        (void)api->log->print(msg);
    }
}

BRIDGE_EXPORT int a7cii_bridge_run_profile(const PilotApi *api,
                                           int skip_readiness_wait,
                                           bridge_sym_resolver_fn resolver)
{
    if (!api || !api->file || !api->file->read || !api->file->read_bytes) {
        bridge_log(api, "project_a7cii_bridge: PilotFileApi unavailable; aborting");
        return 0;
    }

    /* Secondary module-local kill-switch: <SD>:/pilot/modules/project_a7cii_bridge/disable */
    {
        uint8_t dummy[16];
        size_t dlen = 0;
        if (api->file->read_bytes(api->file, "disable", dummy, sizeof(dummy), &dlen) == PILOT_STATUS_OK) {
            bridge_log(api, "project_a7cii_bridge: local disable marker present; skipping all steps");
            return 1;
        }
    }

    char *profile_text = (char *)malloc(BRIDGE_PROFILE_CAP);
    if (!profile_text) {
        bridge_log(api, "project_a7cii_bridge: OOM allocating profile buffer");
        return 0;
    }

    PilotStatus st = api->file->read(api->file, "profile.txt", profile_text, BRIDGE_PROFILE_CAP);
    if (st != PILOT_STATUS_OK) {
        char msg[128];
        snprintf(msg, sizeof(msg),
                 "project_a7cii_bridge: profile.txt not found or unreadable (status=%d); idle",
                 (int)st);
        bridge_log(api, msg);
        free(profile_text);
        return (st == PILOT_STATUS_NOT_FOUND) ? 1 : 0;
    }

    struct bridge_profile *prof = (struct bridge_profile *)malloc(sizeof(*prof));
    if (!prof) {
        free(profile_text);
        bridge_log(api, "project_a7cii_bridge: OOM allocating profile struct");
        return 0;
    }

    char err[96];
    err[0] = '\0';
    int parsed = a7cii_bridge_parse_profile(profile_text, prof, err, sizeof(err));
    free(profile_text);
    if (!parsed) {
        char msg[192];
        snprintf(msg, sizeof(msg),
                 "project_a7cii_bridge: profile.txt rejected (%s); 0 steps executed", err);
        bridge_log(api, msg);
        free(prof);
        return 0;
    }

    if (!prof->enabled || prof->step_count == 0) {
        char msg[160];
        snprintf(msg, sizeof(msg),
                 "project_a7cii_bridge: profile=%s enabled=%d steps=%zu; nothing to apply",
                 prof->profile_name, prof->enabled, prof->step_count);
        bridge_log(api, msg);
        free(prof);
        return 1;
    }

    {
        char msg[192];
        snprintf(msg, sizeof(msg),
                 "project_a7cii_bridge: starting profile=%s steps=%zu wait_cp=%d",
                 prof->profile_name, prof->step_count, prof->wait_cp);
        bridge_log(api, msg);
    }

    if (!skip_readiness_wait) {
        if (!wait_for_camera_ready(prof->wait_cp, prof->wait_timeout_ms, prof->settle_ms)) {
            bridge_log(api, "project_a7cii_bridge: camera libraries not ready before timeout; aborting safely");
            free(prof);
            return 0;
        }
    }

    uint8_t *step_buf = (uint8_t *)malloc(BRIDGE_MAX_STEP_BYTES);
    if (!step_buf) {
        bridge_log(api, "project_a7cii_bridge: OOM allocating 64 KiB step buffer");
        free(prof);
        return 0;
    }

    int all_ok = 1;
    for (size_t i = 0; i < prof->step_count; ++i) {
        const struct bridge_step *s = &prof->steps[i];
        size_t got = 0;
        PilotStatus rst = api->file->read_bytes(api->file, s->file_name,
                                                step_buf, BRIDGE_MAX_STEP_BYTES, &got);
        if (rst != PILOT_STATUS_OK || got == 0) {
            char msg[224];
            snprintf(msg, sizeof(msg),
                     "project_a7cii_bridge: step %zu/%zu (%s) read failed status=%d; halting",
                     i + 1, prof->step_count, s->file_name, (int)rst);
            bridge_log(api, msg);
            all_ok = 0;
            break;
        }

        uint8_t actual_sha[32];
        a7cii_bridge_sha256(step_buf, got, actual_sha);
        if (memcmp(actual_sha, s->sha256, 32u) != 0) {
            char msg[224];
            snprintf(msg, sizeof(msg),
                     "project_a7cii_bridge: step %zu/%zu (%s) SHA-256 MISMATCH; halting before exec",
                     i + 1, prof->step_count, s->file_name);
            bridge_log(api, msg);
            all_ok = 0;
            break;
        }

        err[0] = '\0';
        if (!a7cii_bridge_exec_jit_elf_buffer(step_buf, got, resolver, err, sizeof(err))) {
            char msg[256];
            snprintf(msg, sizeof(msg),
                     "project_a7cii_bridge: step %zu/%zu (%s) ELF exec failed (%s); halting",
                     i + 1, prof->step_count, s->file_name, err);
            bridge_log(api, msg);
            all_ok = 0;
            break;
        }

        char res_snip[128];
        if (!read_result_status(res_snip, sizeof(res_snip))) {
            char msg[256];
            snprintf(msg, sizeof(msg),
                     "project_a7cii_bridge: step %zu/%zu (%s) rejected result=[%s]; halting",
                     i + 1, prof->step_count, s->file_name, res_snip);
            bridge_log(api, msg);
            all_ok = 0;
            break;
        }

        char ok_msg[224];
        snprintf(ok_msg, sizeof(ok_msg),
                 "project_a7cii_bridge: step %zu/%zu (%s, %s) OK",
                 i + 1, prof->step_count, s->file_name, s->kind);
        bridge_log(api, ok_msg);
    }

    if (all_ok) {
        char done_msg[192];
        snprintf(done_msg, sizeof(done_msg),
                 "project_a7cii_bridge: profile=%s ALL %zu STEPS COMPLETE (0 CP NAND writes)",
                 prof->profile_name, prof->step_count);
        bridge_log(api, done_msg);
    }

    free(step_buf);
    free(prof);
    return all_ok;
}

typedef void (*bridge_boot_guard_fn)(const char *module_name);

struct bridge_worker_job {
    const PilotApi *api;
    bridge_boot_guard_fn release_fn;
};

static bridge_boot_guard_fn resolve_boot_guard_fn(const char *sym_name)
{
    void *sym = dlsym(RTLD_DEFAULT, sym_name);
    bridge_boot_guard_fn fn = NULL;
    if (sym && sizeof(fn) == sizeof(sym)) {
        memcpy(&fn, &sym, sizeof(fn));
    }
    return fn;
}

static void *bridge_worker_thread(void *opaque)
{
    struct bridge_worker_job *job = (struct bridge_worker_job *)opaque;
    const PilotApi *api = job ? job->api : NULL;
    bridge_boot_guard_fn release_fn = job ? job->release_fn : NULL;
    free(job);

    if (api) {
        (void)a7cii_bridge_run_profile(api, 0, NULL);
    }
    if (release_fn) {
        release_fn("project_a7cii_bridge.so");
    }
    return NULL;
}

__attribute__((visibility("default"), used))
PilotStatus pilot_module_init(const PilotApi *api)
{
    if (!api || api->abi_version < PILOT_ABI_VERSION ||
        api->struct_size < sizeof(PilotApi)) {
        return PILOT_STATUS_UNSUPPORTED;
    }
    if (!api->file) {
        return PILOT_STATUS_UNSUPPORTED;
    }

    struct bridge_worker_job *job = (struct bridge_worker_job *)malloc(sizeof(*job));
    if (!job) {
        bridge_log(api, "project_a7cii_bridge: worker job allocation failed");
        return PILOT_STATUS_SYSTEM;
    }
    bridge_boot_guard_fn hold_fn = resolve_boot_guard_fn(PILOT_BOOT_GUARD_HOLD_SYMBOL);
    bridge_boot_guard_fn release_fn = resolve_boot_guard_fn(PILOT_BOOT_GUARD_RELEASE_SYMBOL);
    job->api = api;
    job->release_fn = hold_fn ? release_fn : NULL;

    /* Hold .boot_guard synchronously BEFORE returning from pilot_module_init so the
     * 10s settle countdown waits until s01..s69 finish applying! */
    if (hold_fn && release_fn) {
        hold_fn("project_a7cii_bridge.so");
    } else {
        job->release_fn = NULL;
    }

    pthread_t th;
    if (pthread_create(&th, NULL, bridge_worker_thread, job) != 0) {
        if (job->release_fn) {
            job->release_fn("project_a7cii_bridge.so");
        }
        free(job);
        bridge_log(api, "project_a7cii_bridge: pthread_create failed");
        return PILOT_STATUS_SYSTEM;
    }
    (void)pthread_detach(th);
    return PILOT_STATUS_OK;
}
#endif /* !_WIN32 */
