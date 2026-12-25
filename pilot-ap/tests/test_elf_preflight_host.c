/*
 * SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * test_elf_preflight_host.c — Unit tests proving foreign, untagged, dual-tagged,
 * wrong-arch, stripped-foreign, and malformed ELFs are rejected BEFORE dlopen().
 *
 * Compiles and runs identically on host (Windows/Linux) AND AArch64 under QEMU.
 */
#define _GNU_SOURCE
#define PILOT_MODEL_A7C2 1
#include "../patch/pilot_elf_preflight.c"

#include <assert.h>
#include <stdio.h>

static int g_pass = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", (msg), __LINE__); \
        return 1; \
    } \
    g_pass++; \
} while (0)

static uint8_t *read_whole_file(const char *path, size_t *sz_out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long n = ftell(f);
    if (n <= 0) { fclose(f); return NULL; }
    rewind(f);
    uint8_t *buf = (uint8_t *)malloc((size_t)n);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *sz_out = (size_t)n;
    return buf;
}

int main(int argc, char **argv)
{
    if (argc < 7) {
        fprintf(stderr,
                "usage: %s <good_a7c2.so> <bad_a6700.so> <bad_fx30.so> "
                "<bad_dual.so> <bad_untagged.so> <bad_noinit.so>\n",
                argv[0]);
        return 2;
    }

    const char *p_good     = argv[1];
    const char *p_a6700    = argv[2];
    const char *p_fx30     = argv[3];
    const char *p_dual     = argv[4];
    const char *p_untagged = argv[5];
    const char *p_noinit   = argv[6];

    char found[32], reason[48];

    /* 1. Valid a7c2 module passes */
    CHECK(pilot_preflight_module_elf(p_good, found, sizeof(found), reason, sizeof(reason)) == 1,
          "valid a7c2 module must pass preflight");
    CHECK(strcmp(found, "a7c2") == 0, "valid a7c2 found_model == a7c2");
    CHECK(strcmp(reason, "ok") == 0, "valid a7c2 reason == ok");

    /* 2. Foreign a6700 rejected BEFORE dlopen */
    CHECK(pilot_preflight_module_elf(p_a6700, found, sizeof(found), reason, sizeof(reason)) == 0,
          "foreign a6700 module must be rejected");
    CHECK(strcmp(found, "a6700") == 0, "foreign a6700 identified");
    CHECK(strcmp(reason, "foreign_model_tag") == 0, "foreign a6700 reason");

    /* 3. Foreign fx30 rejected BEFORE dlopen */
    CHECK(pilot_preflight_module_elf(p_fx30, found, sizeof(found), reason, sizeof(reason)) == 0,
          "foreign fx30 module must be rejected");
    CHECK(strcmp(found, "fx30") == 0, "foreign fx30 identified");
    CHECK(strcmp(reason, "foreign_model_tag") == 0, "foreign fx30 reason");

    /* 4. Dual-tagged (a7c2 + a6700) rejected BEFORE dlopen */
    CHECK(pilot_preflight_module_elf(p_dual, found, sizeof(found), reason, sizeof(reason)) == 0,
          "dual-tagged module must be rejected");
    CHECK(strcmp(reason, "foreign_model_tag") == 0, "dual-tagged reason");

    /* 5. Untagged module rejected BEFORE dlopen */
    CHECK(pilot_preflight_module_elf(p_untagged, found, sizeof(found), reason, sizeof(reason)) == 0,
          "untagged module must be rejected");
    CHECK(strcmp(found, "untagged") == 0, "untagged found_model");
    CHECK(strcmp(reason, "missing_model_tag") == 0, "untagged reason");

    /* 6. Missing pilot_module_init rejected BEFORE dlopen */
    CHECK(pilot_preflight_module_elf(p_noinit, found, sizeof(found), reason, sizeof(reason)) == 0,
          "missing pilot_module_init must be rejected");
    CHECK(strcmp(reason, "missing_init_symbol") == 0, "missing init reason");

    /* 7. Section-stripped valid a7c2 ELF (exercises PT_DYNAMIC DT_HASH/DT_GNU_HASH fallback) */
    size_t good_sz = 0;
    uint8_t *good_buf = read_whole_file(p_good, &good_sz);
    CHECK(good_buf != NULL && good_sz >= 64, "read good a7c2 buffer");
    {
        uint8_t *stripped = (uint8_t *)malloc(good_sz);
        CHECK(stripped != NULL, "alloc stripped good");
        memcpy(stripped, good_buf, good_sz);
        p_elf64_ehdr eh;
        memcpy(&eh, stripped, sizeof(eh));
        eh.e_shoff = 0;
        eh.e_shnum = 0;
        eh.e_shentsize = 0;
        eh.e_shstrndx = 0;
        memcpy(stripped, &eh, sizeof(eh));

        CHECK(pilot_preflight_module_elf_buffer(stripped, good_sz, found, sizeof(found), reason, sizeof(reason)) == 1,
              "section-stripped valid a7c2 module must pass via PT_DYNAMIC fallback");
        CHECK(strcmp(found, "a7c2") == 0, "section-stripped valid found_model == a7c2");

        /* Mutate architecture to x86_64 (62) -> reject */
        eh.e_machine = 62;
        memcpy(stripped, &eh, sizeof(eh));
        CHECK(pilot_preflight_module_elf_buffer(stripped, good_sz, found, sizeof(found), reason, sizeof(reason)) == 0,
              "x86_64 ELF must be rejected");
        CHECK(strcmp(reason, "wrong_arch_not_aarch64") == 0, "x86_64 reason");

        /* Mutate e_type to ET_EXEC (2) -> reject */
        eh.e_machine = P_EM_AARCH64;
        eh.e_type = 2;
        memcpy(stripped, &eh, sizeof(eh));
        CHECK(pilot_preflight_module_elf_buffer(stripped, good_sz, found, sizeof(found), reason, sizeof(reason)) == 0,
              "ET_EXEC must be rejected");
        CHECK(strcmp(reason, "not_shared_object") == 0, "ET_EXEC reason");

        free(stripped);
    }
    free(good_buf);

    /* 8. Section-stripped foreign a6700 ELF -> still rejected via PT_DYNAMIC fallback! */
    size_t a6700_sz = 0;
    uint8_t *a6700_buf = read_whole_file(p_a6700, &a6700_sz);
    CHECK(a6700_buf != NULL && a6700_sz >= 64, "read a6700 buffer");
    {
        p_elf64_ehdr eh;
        memcpy(&eh, a6700_buf, sizeof(eh));
        eh.e_shoff = 0;
        eh.e_shnum = 0;
        eh.e_shentsize = 0;
        memcpy(a6700_buf, &eh, sizeof(eh));
        CHECK(pilot_preflight_module_elf_buffer(a6700_buf, a6700_sz, found, sizeof(found), reason, sizeof(reason)) == 0,
              "section-stripped foreign a6700 must be rejected via PT_DYNAMIC");
        CHECK(strcmp(found, "a6700") == 0, "section-stripped foreign identified as a6700");
        CHECK(strcmp(reason, "foreign_model_tag") == 0, "section-stripped foreign reason");
    }
    free(a6700_buf);

    /* 9. Garbage / truncated / OOB malformed inputs -> fail closed cleanly */
    {
        uint8_t tiny[16] = {0x7f, 'E', 'L', 'F'};
        CHECK(pilot_preflight_module_elf_buffer(tiny, sizeof(tiny), found, sizeof(found), reason, sizeof(reason)) == 0,
              "truncated ELF rejected");
        uint8_t garbage[128];
        memset(garbage, 0x41, sizeof(garbage));
        CHECK(pilot_preflight_module_elf_buffer(garbage, sizeof(garbage), found, sizeof(found), reason, sizeof(reason)) == 0,
              "non-ELF garbage rejected");
        CHECK(strcmp(reason, "not_elf") == 0, "non-ELF reason");

        p_elf64_ehdr bad_sh;
        memset(&bad_sh, 0, sizeof(bad_sh));
        memcpy(bad_sh.e_ident, "\x7f""ELF", 4);
        bad_sh.e_ident[4] = P_ELFCLASS64;
        bad_sh.e_ident[5] = P_ELFDATA2LSB;
        bad_sh.e_ident[6] = P_EV_CURRENT;
        bad_sh.e_type = P_ET_DYN;
        bad_sh.e_machine = P_EM_AARCH64;
        bad_sh.e_ehsize = 64;
        bad_sh.e_shoff = 0xffffffffffff0000ULL;
        bad_sh.e_shnum = 100;
        bad_sh.e_shentsize = 64;
        CHECK(pilot_preflight_module_elf_buffer((const uint8_t *)&bad_sh, sizeof(bad_sh), found, sizeof(found), reason, sizeof(reason)) == 0,
              "integer-overflow e_shoff rejected");
    }

    printf("test_elf_preflight_host: ALL %d CHECKS PASS\n", g_pass);
    return 0;
}
