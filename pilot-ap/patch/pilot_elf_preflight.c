/*
 * SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Pre-dlopen ELF64 AArch64 model-tag verifier.
 *
 * Upstream Pilot checks `pilot_module_model_<id>` with dlsym() AFTER dlopen(),
 * which allows a foreign module's DT_INIT / DT_INIT_ARRAY constructors to
 * execute and pollutes RTLD_GLOBAL before rejection.
 *
 * This module inspects the staged ELF file on disk (strictly read-only, with
 * overflow-checked bounds on every header, section, segment, and string) BEFORE
 * dlopen() is ever invoked. It verifies:
 *   1. Valid ELF64 little-endian AArch64 shared object (ET_DYN, EM_AARCH64).
 *   2. Exports the required model symbol (PILOT_MODULE_MODEL_SYMBOL, e.g.
 *      `pilot_module_model_a7c2`) as a defined global/weak symbol.
 *   3. Exports NO foreign `pilot_module_model_<other>` symbol.
 *   4. Exports `pilot_module_init` as a defined global/weak symbol.
 *
 * Supports both SHT_DYNSYM section headers and section-stripped PT_DYNAMIC
 * binaries (DT_HASH and DT_GNU_HASH).
 */
#define _GNU_SOURCE
#include "pilot_model.h"
#include "pilot.h"

#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#define PREFLIGHT_MAX_FILE_BYTES (2u * 1024u * 1024u)
#define PREFLIGHT_MAX_SECTIONS   4096u
#define PREFLIGHT_MAX_PHDRS      128u
#define PREFLIGHT_MAX_SYMS       65536u

#define P_ELFCLASS64   2u
#define P_ELFDATA2LSB  1u
#define P_EV_CURRENT   1u
#define P_ET_DYN       3u
#define P_EM_AARCH64   183u

#define P_SHT_STRTAB   3u
#define P_SHT_DYNSYM   11u

#define P_PT_LOAD      1u
#define P_PT_DYNAMIC   2u

#define P_DT_NULL      0
#define P_DT_HASH      4
#define P_DT_STRTAB    5
#define P_DT_SYMTAB    6
#define P_DT_STRSZ     10
#define P_DT_SYMENT    11
#define P_DT_GNU_HASH  0x6ffffef5

#define P_SHN_UNDEF    0u
#define P_STB_GLOBAL   1u
#define P_STB_WEAK     2u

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
} p_elf64_ehdr;

typedef struct {
    uint32_t p_type;
    uint32_t p_flags;
    uint64_t p_offset;
    uint64_t p_vaddr;
    uint64_t p_paddr;
    uint64_t p_filesz;
    uint64_t p_memsz;
    uint64_t p_align;
} p_elf64_phdr;

typedef struct {
    uint32_t sh_name;
    uint32_t sh_type;
    uint64_t sh_flags;
    uint64_t sh_addr;
    uint64_t sh_offset;
    uint64_t sh_size;
    uint32_t sh_link;
    uint32_t sh_info;
    uint64_t sh_addralign;
    uint64_t sh_entsize;
} p_elf64_shdr;

typedef struct {
    uint32_t st_name;
    uint8_t  st_info;
    uint8_t  st_other;
    uint16_t st_shndx;
    uint64_t st_value;
    uint64_t st_size;
} p_elf64_sym;

typedef struct {
    int64_t  d_tag;
    uint64_t d_val;
} p_elf64_dyn;

_Static_assert(sizeof(p_elf64_ehdr) == 64, "Elf64_Ehdr size");
_Static_assert(sizeof(p_elf64_phdr) == 56, "Elf64_Phdr size");
_Static_assert(sizeof(p_elf64_shdr) == 64, "Elf64_Shdr size");
_Static_assert(sizeof(p_elf64_sym)  == 24, "Elf64_Sym size");
_Static_assert(sizeof(p_elf64_dyn)  == 16, "Elf64_Dyn size");

static void set_str(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static int range_ok(uint64_t off, uint64_t len, size_t file_size)
{
    if (off > (uint64_t)file_size) return 0;
    if (len > (uint64_t)file_size - off) return 0;
    return 1;
}

static int vaddr_to_offset(const uint8_t *buf, size_t file_size,
                           const p_elf64_ehdr *eh, uint64_t vaddr,
                           uint64_t *off_out, uint64_t *avail_out)
{
    if (eh->e_phentsize != sizeof(p_elf64_phdr) || eh->e_phnum == 0 ||
        eh->e_phnum > PREFLIGHT_MAX_PHDRS)
        return 0;
    uint64_t ph_bytes = (uint64_t)eh->e_phnum * sizeof(p_elf64_phdr);
    if (!range_ok(eh->e_phoff, ph_bytes, file_size)) return 0;

    for (uint16_t i = 0; i < eh->e_phnum; ++i) {
        p_elf64_phdr ph;
        memcpy(&ph, buf + eh->e_phoff + (uint64_t)i * sizeof(p_elf64_phdr), sizeof(ph));
        if (ph.p_type != P_PT_LOAD || ph.p_filesz == 0) continue;
        if (!range_ok(ph.p_offset, ph.p_filesz, file_size)) continue;
        if (vaddr >= ph.p_vaddr && vaddr < ph.p_vaddr + ph.p_filesz) {
            uint64_t delta = vaddr - ph.p_vaddr;
            *off_out = ph.p_offset + delta;
            if (avail_out) *avail_out = ph.p_filesz - delta;
            return 1;
        }
    }
    return 0;
}

struct preflight_scan_result {
    int has_expected_model;
    int has_foreign_model;
    int has_init_symbol;
    char foreign_model[32];
};

static int scan_symtab(const uint8_t *buf, size_t file_size,
                       uint64_t sym_off, uint64_t sym_count,
                       uint64_t str_off, uint64_t str_size,
                       struct preflight_scan_result *out)
{
    if (sym_count == 0 || sym_count > PREFLIGHT_MAX_SYMS) return 0;
    if (!range_ok(sym_off, sym_count * sizeof(p_elf64_sym), file_size)) return 0;
    if (str_size == 0 || !range_ok(str_off, str_size, file_size)) return 0;

    const char *strtab = (const char *)(buf + str_off);
    const size_t prefix_len = strlen(PILOT_MODULE_MODEL_PREFIX);

    for (uint64_t i = 0; i < sym_count; ++i) {
        p_elf64_sym sym;
        memcpy(&sym, buf + sym_off + i * sizeof(p_elf64_sym), sizeof(sym));

        if (sym.st_shndx == P_SHN_UNDEF) continue;
        uint8_t bind = (uint8_t)(sym.st_info >> 4);
        if (bind != P_STB_GLOBAL && bind != P_STB_WEAK) continue;
        if ((uint64_t)sym.st_name >= str_size) continue;

        /* Verify NUL termination strictly within strtab */
        const char *name = strtab + sym.st_name;
        uint64_t max_len = str_size - sym.st_name;
        const void *nul = memchr(name, '\0', (size_t)max_len);
        if (!nul) continue;

        if (strcmp(name, PILOT_MODULE_MODEL_SYMBOL) == 0) {
            out->has_expected_model = 1;
        } else if (strcmp(name, PILOT_MODULE_INIT_SYMBOL) == 0) {
            out->has_init_symbol = 1;
        } else if (strncmp(name, PILOT_MODULE_MODEL_PREFIX, prefix_len) == 0 &&
                   name[prefix_len] != '\0') {
            out->has_foreign_model = 1;
            if (out->foreign_model[0] == '\0') {
                set_str(out->foreign_model, sizeof(out->foreign_model),
                        name + prefix_len);
            }
        }
    }
    return 1;
}

static int find_dynsym_from_sections(const uint8_t *buf, size_t file_size,
                                     const p_elf64_ehdr *eh,
                                     uint64_t *sym_off, uint64_t *sym_count,
                                     uint64_t *str_off, uint64_t *str_size)
{
    if (eh->e_shoff == 0 || eh->e_shnum == 0 || eh->e_shnum > PREFLIGHT_MAX_SECTIONS ||
        eh->e_shentsize != sizeof(p_elf64_shdr))
        return 0;
    uint64_t sh_bytes = (uint64_t)eh->e_shnum * sizeof(p_elf64_shdr);
    if (!range_ok(eh->e_shoff, sh_bytes, file_size)) return 0;

    for (uint16_t i = 0; i < eh->e_shnum; ++i) {
        p_elf64_shdr sh;
        memcpy(&sh, buf + eh->e_shoff + (uint64_t)i * sizeof(p_elf64_shdr), sizeof(sh));
        if (sh.sh_type != P_SHT_DYNSYM) continue;
        if (sh.sh_entsize != sizeof(p_elf64_sym) || sh.sh_size < sizeof(p_elf64_sym))
            continue;
        if (sh.sh_link >= eh->e_shnum) continue;

        p_elf64_shdr str_sh;
        memcpy(&str_sh, buf + eh->e_shoff + (uint64_t)sh.sh_link * sizeof(p_elf64_shdr),
               sizeof(str_sh));
        if (str_sh.sh_type != P_SHT_STRTAB || str_sh.sh_size == 0) continue;
        if (!range_ok(sh.sh_offset, sh.sh_size, file_size)) continue;
        if (!range_ok(str_sh.sh_offset, str_sh.sh_size, file_size)) continue;

        *sym_off = sh.sh_offset;
        *sym_count = sh.sh_size / sizeof(p_elf64_sym);
        *str_off = str_sh.sh_offset;
        *str_size = str_sh.sh_size;
        return 1;
    }
    return 0;
}

static int find_dynsym_from_dynamic(const uint8_t *buf, size_t file_size,
                                    const p_elf64_ehdr *eh,
                                    uint64_t *sym_off, uint64_t *sym_count,
                                    uint64_t *str_off, uint64_t *str_size)
{
    if (eh->e_phentsize != sizeof(p_elf64_phdr) || eh->e_phnum == 0 ||
        eh->e_phnum > PREFLIGHT_MAX_PHDRS)
        return 0;
    uint64_t ph_bytes = (uint64_t)eh->e_phnum * sizeof(p_elf64_phdr);
    if (!range_ok(eh->e_phoff, ph_bytes, file_size)) return 0;

    p_elf64_phdr dyn_ph;
    int found_dyn = 0;
    for (uint16_t i = 0; i < eh->e_phnum; ++i) {
        p_elf64_phdr ph;
        memcpy(&ph, buf + eh->e_phoff + (uint64_t)i * sizeof(p_elf64_phdr), sizeof(ph));
        if (ph.p_type == P_PT_DYNAMIC) {
            dyn_ph = ph;
            found_dyn = 1;
            break;
        }
    }
    if (!found_dyn || dyn_ph.p_filesz < sizeof(p_elf64_dyn) ||
        !range_ok(dyn_ph.p_offset, dyn_ph.p_filesz, file_size))
        return 0;

    uint64_t dt_symtab = 0, dt_strtab = 0, dt_strsz = 0, dt_syment = 0;
    uint64_t dt_hash = 0, dt_gnu_hash = 0;
    int has_symtab = 0, has_strtab = 0, has_hash = 0, has_gnu_hash = 0;

    uint64_t dyn_cnt = dyn_ph.p_filesz / sizeof(p_elf64_dyn);
    for (uint64_t i = 0; i < dyn_cnt; ++i) {
        p_elf64_dyn d;
        memcpy(&d, buf + dyn_ph.p_offset + i * sizeof(p_elf64_dyn), sizeof(d));
        if (d.d_tag == P_DT_NULL) break;
        switch (d.d_tag) {
            case P_DT_SYMTAB:   dt_symtab = d.d_val; has_symtab = 1; break;
            case P_DT_STRTAB:   dt_strtab = d.d_val; has_strtab = 1; break;
            case P_DT_STRSZ:    dt_strsz  = d.d_val; break;
            case P_DT_SYMENT:   dt_syment = d.d_val; break;
            case P_DT_HASH:     dt_hash   = d.d_val; has_hash = 1; break;
            case P_DT_GNU_HASH: dt_gnu_hash = d.d_val; has_gnu_hash = 1; break;
            default: break;
        }
    }
    if (!has_symtab || !has_strtab || dt_strsz == 0) return 0;
    if (dt_syment != 0 && dt_syment != sizeof(p_elf64_sym)) return 0;

    uint64_t so = 0, s_avail = 0, tro = 0, t_avail = 0;
    if (!vaddr_to_offset(buf, file_size, eh, dt_symtab, &so, &s_avail)) return 0;
    if (!vaddr_to_offset(buf, file_size, eh, dt_strtab, &tro, &t_avail)) return 0;
    if (dt_strsz > t_avail) return 0;

    uint64_t nsyms = 0;
    if (has_hash) {
        uint64_t ho = 0, h_avail = 0;
        if (vaddr_to_offset(buf, file_size, eh, dt_hash, &ho, &h_avail) &&
            h_avail >= 8) {
            uint32_t nchain = 0;
            memcpy(&nchain, buf + ho + 4, 4);
            nsyms = nchain;
        }
    }
    if (nsyms == 0 && has_gnu_hash) {
        uint64_t go = 0, g_avail = 0;
        if (vaddr_to_offset(buf, file_size, eh, dt_gnu_hash, &go, &g_avail) &&
            g_avail >= 16) {
            uint32_t nbuckets = 0, symoffset = 0, bloom_size = 0;
            memcpy(&nbuckets,   buf + go + 0, 4);
            memcpy(&symoffset,  buf + go + 4, 4);
            memcpy(&bloom_size, buf + go + 8, 4);
            uint64_t buckets_rel = 16ull + (uint64_t)bloom_size * 8ull;
            uint64_t chains_rel  = buckets_rel + (uint64_t)nbuckets * 4ull;
            if (nbuckets > 0 && chains_rel <= g_avail) {
                uint32_t max_sym = symoffset;
                for (uint32_t b = 0; b < nbuckets; ++b) {
                    uint32_t idx = 0;
                    memcpy(&idx, buf + go + buckets_rel + (uint64_t)b * 4ull, 4);
                    if (idx > max_sym) max_sym = idx;
                }
                if (max_sym >= symoffset) {
                    uint64_t cur = max_sym;
                    while (cur < PREFLIGHT_MAX_SYMS) {
                        uint64_t c_rel = chains_rel + (cur - symoffset) * 4ull;
                        if (c_rel + 4ull > g_avail) break;
                        uint32_t chain_val = 0;
                        memcpy(&chain_val, buf + go + c_rel, 4);
                        cur++;
                        if (chain_val & 1u) {
                            nsyms = cur;
                            break;
                        }
                    }
                } else {
                    nsyms = symoffset;
                }
            }
        }
    }
    if (nsyms == 0 || nsyms > PREFLIGHT_MAX_SYMS ||
        nsyms * sizeof(p_elf64_sym) > s_avail)
        return 0;

    *sym_off = so;
    *sym_count = nsyms;
    *str_off = tro;
    *str_size = dt_strsz;
    return 1;
}

int pilot_preflight_module_elf_buffer(const uint8_t *buf, size_t file_size,
                                      char *found_model, size_t found_model_cap,
                                      char *reason, size_t reason_cap)
{
    set_str(found_model, found_model_cap, "");
    set_str(reason, reason_cap, "");

    if (!buf || file_size < sizeof(p_elf64_ehdr) ||
        file_size > PREFLIGHT_MAX_FILE_BYTES) {
        set_str(reason, reason_cap, "invalid_size");
        return 0;
    }

    p_elf64_ehdr eh;
    memcpy(&eh, buf, sizeof(eh));
    if (memcmp(eh.e_ident, "\x7f""ELF", 4) != 0) {
        set_str(reason, reason_cap, "not_elf");
        return 0;
    }
    if (eh.e_ident[4] != P_ELFCLASS64 || eh.e_ident[5] != P_ELFDATA2LSB ||
        eh.e_ident[6] != P_EV_CURRENT) {
        set_str(reason, reason_cap, "not_elf64_le");
        return 0;
    }
    if (eh.e_type != P_ET_DYN) {
        set_str(reason, reason_cap, "not_shared_object");
        return 0;
    }
    if (eh.e_machine != P_EM_AARCH64) {
        set_str(reason, reason_cap, "wrong_arch_not_aarch64");
        return 0;
    }
    if (eh.e_ehsize < sizeof(p_elf64_ehdr)) {
        set_str(reason, reason_cap, "bad_ehsize");
        return 0;
    }

    uint64_t sym_off = 0, sym_count = 0, str_off = 0, str_size = 0;
    if (!find_dynsym_from_sections(buf, file_size, &eh,
                                   &sym_off, &sym_count, &str_off, &str_size) &&
        !find_dynsym_from_dynamic(buf, file_size, &eh,
                                  &sym_off, &sym_count, &str_off, &str_size)) {
        set_str(reason, reason_cap, "missing_dynsym");
        return 0;
    }

    struct preflight_scan_result scan;
    memset(&scan, 0, sizeof(scan));
    if (!scan_symtab(buf, file_size, sym_off, sym_count, str_off, str_size, &scan)) {
        set_str(reason, reason_cap, "malformed_dynsym");
        return 0;
    }

    if (scan.has_foreign_model) {
        set_str(found_model, found_model_cap, scan.foreign_model);
        set_str(reason, reason_cap, "foreign_model_tag");
        return 0;
    }
    if (!scan.has_expected_model) {
        set_str(found_model, found_model_cap, "untagged");
        set_str(reason, reason_cap, "missing_model_tag");
        return 0;
    }
    if (!scan.has_init_symbol) {
        set_str(found_model, found_model_cap, PILOT_MODEL_ID);
        set_str(reason, reason_cap, "missing_init_symbol");
        return 0;
    }

    set_str(found_model, found_model_cap, PILOT_MODEL_ID);
    set_str(reason, reason_cap, "ok");
    return 1;
}

int pilot_preflight_module_elf(const char *path,
                               char *found_model, size_t found_model_cap,
                               char *reason, size_t reason_cap)
{
    set_str(found_model, found_model_cap, "");
    set_str(reason, reason_cap, "");

    if (!path || !*path) {
        set_str(reason, reason_cap, "null_path");
        return 0;
    }

#ifdef _WIN32
    int fd = _open(path, _O_RDONLY | _O_BINARY);
#else
    int fd = open(path, O_RDONLY | O_CLOEXEC);
#endif
    if (fd < 0) {
        set_str(reason, reason_cap, "open_failed");
        return 0;
    }

    struct stat st;
    if (fstat(fd, &st) != 0) {
#ifdef _WIN32
        _close(fd);
#else
        close(fd);
#endif
        set_str(reason, reason_cap, "stat_failed");
        return 0;
    }
#ifndef _WIN32
    if (!S_ISREG(st.st_mode)) {
        close(fd);
        set_str(reason, reason_cap, "not_regular_file");
        return 0;
    }
#endif
    if (st.st_size < (off_t)sizeof(p_elf64_ehdr) ||
        (uint64_t)st.st_size > PREFLIGHT_MAX_FILE_BYTES) {
#ifdef _WIN32
        _close(fd);
#else
        close(fd);
#endif
        set_str(reason, reason_cap, "invalid_size");
        return 0;
    }

    size_t file_size = (size_t)st.st_size;
    uint8_t *buf = (uint8_t *)malloc(file_size);
    if (!buf) {
#ifdef _WIN32
        _close(fd);
#else
        close(fd);
#endif
        set_str(reason, reason_cap, "oom");
        return 0;
    }

    size_t total = 0;
    while (total < file_size) {
#ifdef _WIN32
        int n = _read(fd, buf + total, (unsigned int)(file_size - total));
#else
        ssize_t n = read(fd, buf + total, file_size - total);
#endif
        if (n < 0) {
            if (errno == EINTR) continue;
            free(buf);
#ifdef _WIN32
            _close(fd);
#else
            close(fd);
#endif
            set_str(reason, reason_cap, "read_failed");
            return 0;
        }
        if (n == 0) break;
        total += (size_t)n;
    }
#ifdef _WIN32
    _close(fd);
#else
    close(fd);
#endif

    if (total != file_size) {
        free(buf);
        set_str(reason, reason_cap, "short_read");
        return 0;
    }

    int ok = pilot_preflight_module_elf_buffer(buf, file_size,
                                               found_model, found_model_cap,
                                               reason, reason_cap);
    free(buf);
    return ok;
}
