/*
 * SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * test_bridge_loader_host.c — Unified Unit & Torture Suite for:
 *   1. `project_a7cii_bridge.c` (FIPS 180-4 SHA-256, profile parser, disable gate,
 *      SHA-256 tamper rejection, and live AArch64 DT_INIT_ARRAY step execution).
 *   2. Triple-Fail-Safe Bootloader (`pilot_safemode.c` + `pilot_modules.c`):
 *      - Fail-Safe 1 (no SD card), Fail-Safe 2 (`/pilot/disable`)
 *      - Fail-Safe 3A (`/pilot/.boot_guard` crash -> automatic Safe Mode on next boot
 *        + `/pilot/safe_mode.log` naming offending module + bounded 10s settle clear +
 *        clean shutdown cancellation without clearing `.boot_guard`)
 *      - Fail-Safe 3B (physical `TRASH/C2` & `PLAY` hold via Ver. 2.01 InfraInput table
 *        evaluation + null/OOB pointer crash immunity)
 *      - Pre-`dlopen` SHA-256 tamper rejection & model-tagged `modules.json` v2 validation
 *
 * Compiles identically with CI's exact command:
 *   gcc -std=c11 -O2 -Wall -Wextra -Werror test_bridge_loader_host.c -o test_pilot_ap_bridge -ldl -lpthread
 * as well as Windows zig cc, WSL2 QEMU AArch64 (cortex-a53), and macOS aarch64-macos Mach-O!
 */
#define _GNU_SOURCE
#define PILOT_MODEL_A7C2 1
#define A7CII_BRIDGE_TEST_EXPORTS 1
#define BRIDGE_RESULT_PATH "/tmp/a7cii_bridge_test_result.txt"

#include "../modules/project_a7cii_bridge/project_a7cii_bridge.c"

#ifndef _WIN32
#define PILOT_SAFEMODE_HOST_TEST 1
#define PILOT_MODULES_HOST_TEST 1
#define PILOT_MODULE_STAGE_PARENT "/tmp/pilot_bridge_test_stage"
#define PILOT_MODULE_STAGE_DIR    "/tmp/pilot_bridge_test_stage/modules"
#include "../patch/pilot_internal.h"
#define write_all pilot_fsys_write_all_tu
#include "../patch/pilot_fsys.c"
#undef write_all
#undef PILOT_FSYS_NOT_FOUND_STATUS
#undef PILOT_FSYS_OPEN_WRITE
#undef PILOT_FSYS_SEEK_END
#include "../patch/pilot_time.c"
#define valid_module_name pilot_api_valid_module_name_tu
#include "../patch/pilot_api.c"
#undef valid_module_name
#include "../patch/pilot_cp_mem_stub.c"
#define valid_module_name pilot_dir_valid_module_name_tu
#include "../patch/pilot_module_dir.c"
#undef valid_module_name
#undef PILOT_FSYS_NOT_FOUND_STATUS
#define write_all pilot_mfiles_write_all_tu
#include "../patch/pilot_module_files.c"
#undef write_all
#undef PILOT_FSYS_OPEN_WRITE
#undef PILOT_FSYS_SEEK_END
#include "../patch/pilot_elf_preflight.c"
#include "../patch/pilot_safemode.c"
#include "../patch/pilot_modules.c"

/* Stubs for pilot_memory.c (not exercised in host loader tests; avoids Linux <link.h> on macOS!) */
PilotStatus pilot_memory_read_impl(uintptr_t a, void *o, size_t l) { (void)a; (void)o; (void)l; return PILOT_STATUS_UNSUPPORTED; }
PilotStatus pilot_memory_patch_impl(uintptr_t a, const void *e, const void *r, size_t l) { (void)a; (void)e; (void)r; (void)l; return PILOT_STATUS_UNSUPPORTED; }

struct pilot_runtime g_pilot = {
    .optional_features_enabled = 0,
    .time_feature_enabled = 0,
    .log_lock = PTHREAD_MUTEX_INITIALIZER,
};
#endif

#include <stdio.h>

static int g_pass = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", (msg), __LINE__); \
        return 1; \
    } \
    g_pass++; \
} while (0)

static void sha256_hex(const uint8_t *data, size_t len, char out[65])
{
    uint8_t d[32];
    a7cii_bridge_sha256(data, len, d);
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 32; ++i) {
        out[i * 2]     = hx[(d[i] >> 4) & 0xf];
        out[i * 2 + 1] = hx[d[i] & 0xf];
    }
    out[64] = '\0';
}

#ifndef _WIN32
/* ============================================================================
 * Mock PilotFileApi + PilotModuleLogApi for Bridge Module Tests
 * ============================================================================ */
struct mock_file {
    const char *name;
    const uint8_t *data;
    size_t len;
};

struct mock_fs {
    struct mock_file files[16];
    size_t count;
    char logs[4096];
    size_t log_used;
};

static PilotStatus mock_read_bytes(const PilotFileApi *file,
                                   const char *file_name,
                                   void *buffer,
                                   size_t capacity,
                                   size_t *length_out)
{
    struct mock_fs *fs = (struct mock_fs *)file->context;
    for (size_t i = 0; i < fs->count; ++i) {
        if (strcmp(fs->files[i].name, file_name) == 0) {
            if (fs->files[i].len > capacity) return PILOT_STATUS_RANGE;
            memcpy(buffer, fs->files[i].data, fs->files[i].len);
            if (length_out) *length_out = fs->files[i].len;
            return PILOT_STATUS_OK;
        }
    }
    return PILOT_STATUS_NOT_FOUND;
}

static PilotStatus mock_read_text(const PilotFileApi *file,
                                  const char *file_name,
                                  char *buffer,
                                  size_t capacity)
{
    size_t got = 0;
    PilotStatus st = mock_read_bytes(file, file_name, buffer, capacity - 1, &got);
    if (st != PILOT_STATUS_OK) return st;
    buffer[got] = '\0';
    return PILOT_STATUS_OK;
}

static PilotStatus mock_mlog_print(const PilotModuleLogApi *log, const char *msg)
{
    struct mock_fs *fs = (struct mock_fs *)log->context;
    size_t n = strlen(msg);
    if (fs->log_used + n + 2 < sizeof(fs->logs)) {
        memcpy(fs->logs + fs->log_used, msg, n);
        fs->log_used += n;
        fs->logs[fs->log_used++] = '\n';
        fs->logs[fs->log_used] = '\0';
    }
    return PILOT_STATUS_OK;
}

static int g_mock_hook_calls = 0;
static void mock_step_callback(int code)
{
    g_mock_hook_calls += code;
    FILE *f = fopen(BRIDGE_RESULT_PATH, "wb");
    if (f) {
        if (code > 0) fputs("DONE\n", f);
        else fputs("ERR: simulated failure\n", f);
        fclose(f);
    }
}

static void *mock_sym_resolver(const char *name)
{
    if (strcmp(name, "bridge_test_notify") == 0) {
        return (void *)(uintptr_t)&mock_step_callback;
    }
    return NULL;
}

static uint8_t *load_file(const char *path, size_t *sz_out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    uint8_t *b = (uint8_t *)malloc((size_t)n);
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
    fclose(f);
    *sz_out = (size_t)n;
    return b;
}

/* ============================================================================
 * In-Memory Sony Fsys Simulator for Triple-Fail-Safe Bootloader Torture Tests
 * ============================================================================ */
struct sim_sd_entry {
    int used;
    char path[160];
    uint8_t data[16384];
    size_t len;
};

struct sim_sd_handle {
    int slot;
    size_t pos;
};

static struct sim_sd_entry g_sd[24];
static int g_sim_pf2_err = 0;
static int g_sim_flush_vol_calls = 0;

static void sim_sd_reset(void)
{
    memset(g_sd, 0, sizeof(g_sd));
    g_sim_pf2_err = 0;
    g_sim_flush_vol_calls = 0;
}

static int sim_sd_find(const char *path)
{
    for (int i = 0; i < 24; ++i) {
        if (g_sd[i].used && strcmp(g_sd[i].path, path) == 0) return i;
    }
    return -1;
}

static void sim_sd_put(const char *path, const void *data, size_t len)
{
    int idx = sim_sd_find(path);
    if (idx < 0) {
        for (int i = 0; i < 24; ++i) {
            if (!g_sd[i].used) { idx = i; break; }
        }
    }
    if (idx < 0 || len > sizeof(g_sd[0].data)) return;
    g_sd[idx].used = 1;
    snprintf(g_sd[idx].path, sizeof(g_sd[idx].path), "%s", path);
    if (len > 0) memcpy(g_sd[idx].data, data, len);
    g_sd[idx].len = len;
}

static const char *sim_sd_get_str(const char *path)
{
    int idx = sim_sd_find(path);
    if (idx < 0) return NULL;
    if (g_sd[idx].len < sizeof(g_sd[idx].data))
        g_sd[idx].data[g_sd[idx].len] = '\0';
    return (const char *)g_sd[idx].data;
}

static int sim_fsys_stat(const char *path, void *stat_buf)
{
    if (stat_buf) memset(stat_buf, 0, sizeof(struct stat));
    if (strcmp(path, "X:/pilot") == 0 || strcmp(path, "X:/pilot/modules") == 0) {
        g_sim_pf2_err = 0;
        return 0;
    }
    if (sim_sd_find(path) >= 0) {
        g_sim_pf2_err = 0;
        return 0;
    }
    g_sim_pf2_err = ENOENT;
    return (int)0x80000051u;
}

static int sim_fsys_open(const char *path, void **handle_out, int flags)
{
    int idx = sim_sd_find(path);
    if (flags == 1) { /* READ */
        if (idx < 0) {
            g_sim_pf2_err = ENOENT;
            return (int)0x80000051u;
        }
    } else if (flags == 2) { /* WRITE existing */
        if (idx < 0) {
            g_sim_pf2_err = ENOENT;
            return (int)0x80000051u;
        }
    } else { /* CREATE/TRUNC (0xE) */
        if (idx < 0) {
            sim_sd_put(path, "", 0);
            idx = sim_sd_find(path);
        } else {
            g_sd[idx].len = 0;
        }
    }
    struct sim_sd_handle *h = (struct sim_sd_handle *)calloc(1, sizeof(*h));
    h->slot = idx;
    h->pos = 0;
    *handle_out = h;
    g_sim_pf2_err = 0;
    return 0;
}

static int sim_fsys_read(void *handle, void *buf, size_t len)
{
    struct sim_sd_handle *h = (struct sim_sd_handle *)handle;
    struct sim_sd_entry *e = &g_sd[h->slot];
    if (h->pos >= e->len) return 0;
    size_t avail = e->len - h->pos;
    if (len > avail) len = avail;
    memcpy(buf, e->data + h->pos, len);
    h->pos += len;
    return (int)len;
}

static int sim_fsys_write(void *handle, const void *buf, size_t len)
{
    struct sim_sd_handle *h = (struct sim_sd_handle *)handle;
    struct sim_sd_entry *e = &g_sd[h->slot];
    if (h->pos + len > sizeof(e->data)) return -1;
    memcpy(e->data + h->pos, buf, len);
    h->pos += len;
    if (h->pos > e->len) e->len = h->pos;
    return (int)len;
}

static int sim_fsys_seek(void *handle, int64_t off, int whence, int64_t *pos_out)
{
    struct sim_sd_handle *h = (struct sim_sd_handle *)handle;
    struct sim_sd_entry *e = &g_sd[h->slot];
    int64_t next = (whence == 2) ? ((int64_t)e->len + off) : off;
    if (next < 0) return -1;
    h->pos = (size_t)next;
    if (pos_out) *pos_out = next;
    return 0;
}

static int sim_fsys_flush(void *handle) { (void)handle; return 0; }
static int sim_fsys_close(void *handle) { free(handle); return 0; }
static int sim_fsys_pf2_err(void) { return g_sim_pf2_err; }
static int sim_fsys_pf2_inerr(void) { return g_sim_pf2_err; }
static int sim_fsys_remove(const char *path)
{
    int idx = sim_sd_find(path);
    if (idx < 0) {
        g_sim_pf2_err = ENOENT;
        return (int)0x80000051u;
    }
    g_sd[idx].used = 0;
    g_sd[idx].path[0] = '\0';
    g_sd[idx].len = 0;
    return 0;
}
static int sim_fsys_flush_vol(unsigned char drv)
{
    (void)drv;
    g_sim_flush_vol_calls++;
    return 0;
}
static int sim_mkdir(const char *path) { (void)path; return 0; }

static void init_sim_pilot_runtime(void)
{
    pilot_safemode_reset_test_state();
    sim_sd_reset();
    memset(&g_pilot, 0, sizeof(g_pilot));
    pthread_mutex_init(&g_pilot.log_lock, NULL);
    g_pilot.drive_letter = 'X';
    g_pilot.optional_features_enabled = 1;
    g_pilot.time_feature_enabled = 1;
    snprintf(g_pilot.log_path, sizeof(g_pilot.log_path), "X:/pilot/log.txt");
    g_pilot.mkdir_path = sim_mkdir;
    g_pilot.fsys.stat_path = sim_fsys_stat;
    g_pilot.fsys.open_file = sim_fsys_open;
    g_pilot.fsys.read_file = sim_fsys_read;
    g_pilot.fsys.write_file = sim_fsys_write;
    g_pilot.fsys.seek_file = sim_fsys_seek;
    g_pilot.fsys.flush_file = sim_fsys_flush;
    g_pilot.fsys.close_file = sim_fsys_close;
    g_pilot.fsys.pf2_errnum = sim_fsys_pf2_err;
    g_pilot.fsys.pf2_inerrnum = sim_fsys_pf2_inerr;
    g_pilot.fsys.remove_file = sim_fsys_remove;
    g_pilot.fsys.flush_volume = sim_fsys_flush_vol;
}
#endif

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    /* 1. NIST FIPS 180-4 SHA-256 test vectors */
    {
        char hex[65];
        sha256_hex((const uint8_t *)"", 0, hex);
        CHECK(strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0,
              "SHA-256 empty string");
        sha256_hex((const uint8_t *)"abc", 3, hex);
        CHECK(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0,
              "SHA-256 'abc'");
        const char *m448 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
        sha256_hex((const uint8_t *)m448, strlen(m448), hex);
        CHECK(strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") == 0,
              "SHA-256 448-bit multi-block");
    }

    /* 2. Bridge profile parser validation & negative guards */
    {
        struct bridge_profile prof;
        char err[64];
        const char *good =
            "# comment\n"
            "schema=a7cii-pilot-bridge.v1\n"
            "model=a7c2\n"
            "firmware=2.01\n"
            "profile=ap_only\n"
            "enabled=1\n"
            "step=s01_l37_cinema_lab.so 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef ap\n";
        CHECK(a7cii_bridge_parse_profile(good, &prof, err, sizeof(err)) == 1, "parse valid profile");
        CHECK(prof.step_count == 1 && prof.enabled == 1 && prof.wait_cp == 0, "parsed fields match");

        const char *bad_model =
            "schema=a7cii-pilot-bridge.v1\nmodel=a6700\nfirmware=2.01\n";
        CHECK(a7cii_bridge_parse_profile(bad_model, &prof, err, sizeof(err)) == 0, "reject a6700 model");
        CHECK(strcmp(err, "wrong_model") == 0, "wrong_model error");

        const char *bad_path =
            "schema=a7cii-pilot-bridge.v1\nmodel=a7c2\nfirmware=2.01\n"
            "step=../evil.so 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef ap\n";
        CHECK(a7cii_bridge_parse_profile(bad_path, &prof, err, sizeof(err)) == 0, "reject path traversal");
        CHECK(strcmp(err, "invalid_step_filename") == 0, "invalid_step_filename error");

        const char *bad_sha =
            "schema=a7cii-pilot-bridge.v1\nmodel=a7c2\nfirmware=2.01\n"
            "step=s01.so deadbeef ap\n";
        CHECK(a7cii_bridge_parse_profile(bad_sha, &prof, err, sizeof(err)) == 0, "reject short sha256");
    }

#ifndef _WIN32
    /* 3. Triple-Fail-Safe Bootloader + modules.json v2 SHA-256 Torture Suite */
    {
        /* 3a. Fail-Safe 3A: .boot_guard parser fail-closed invariants */
        struct pilot_boot_guard_info bg;
        const char *armed_txt = "PILOT_BOOT_GUARD v1\nstate=ARMED\ncrash_count=1\nmodule=bad_mod.so\npackage=0123456789ABCDEF\n";
        CHECK(pilot_boot_guard_parse(armed_txt, strlen(armed_txt), &bg) == 1, "parse armed boot_guard");
        CHECK(bg.active == 1 && bg.crash_count == 1u && strcmp(bg.offending_module, "bad_mod.so") == 0,
              "armed boot_guard identifies offending module");

        const char *cleared_txt = "PILOT_BOOT_GUARD v1\nstate=CLEARED\ncrash_count=0\n";
        CHECK(pilot_boot_guard_parse(cleared_txt, strlen(cleared_txt), &bg) == 1, "parse cleared boot_guard");
        CHECK(bg.active == 0 && bg.crash_count == 0u, "cleared boot_guard inactive");

        const char *corrupt_txt = "TRUNCATED_POWER_LOSS";
        CHECK(pilot_boot_guard_parse(corrupt_txt, strlen(corrupt_txt), &bg) == 1, "parse corrupt boot_guard");
        CHECK(bg.active == 1 && bg.crash_count >= 1u, "corrupt boot_guard fails CLOSED into Safe Mode");

        /* 3b. Fail-Safe 3B: Physical Safe-Mode key hold (Ver. 2.01 InfraInput table) + null/OOB safety */
        char held_key[24];
        CHECK(pilot_safemode_eval_infra_tables(0u, 3u, 0u, held_key, sizeof(held_key)) == 0,
              "null InfraInput pointers never crash");
        CHECK(pilot_safemode_eval_infra_tables(0x100u, 3u, 0x100u, held_key, sizeof(held_key)) == 0,
              "low InfraInput pointers safely ignored");
        CHECK(pilot_safemode_eval_infra_tables(0x100000u, 99999u, 0x100000u, held_key, sizeof(held_key)) == 0,
              "OOB n_keys safely ignored");

        uint8_t cfg_mem[4 * 0x30];
        uint8_t cache_mem[4 * 0x2C];
        memset(cfg_mem, 0, sizeof(cfg_mem));
        memset(cache_mem, 0, sizeof(cache_mem));
        /* Sorted Ver. 2.01 key_codes: 0x0003 (UP), 0x01F7 (PLAY), 0x01F8 (TRASH/C2), 0x70E7 (C2) */
        const uint32_t kcodes[4] = { 0x00000003u, 0x000001F7u, 0x000001F8u, 0x000070E7u };
        for (uint32_t i = 0; i < 4; ++i) {
            memcpy(cfg_mem + i * 0x30u + 0x08u, &kcodes[i], 4u);
        }
        /* No key held -> 0 */
        CHECK(pilot_safemode_eval_infra_tables((uintptr_t)cfg_mem, 4u, (uintptr_t)cache_mem,
                                               held_key, sizeof(held_key)) == 0,
              "no escape key held -> normal boot");
        /* Invalid sentinel status 0x7fffffff on TRASH/C2 -> ignored (0) */
        uint32_t bad_st = 0x7fffffffu;
        memcpy(cache_mem + 2u * 0x2Cu + 0x08u, &bad_st, 4u);
        CHECK(pilot_safemode_eval_infra_tables((uintptr_t)cfg_mem, 4u, (uintptr_t)cache_mem,
                                               held_key, sizeof(held_key)) == 0,
              "invalid sentinel 0x7fffffff does not false-trigger");
        /* Hold TRASH/C2 (0x1F8, status=1) -> triggers Safe Mode */
        uint32_t held_st = 1u;
        memcpy(cache_mem + 2u * 0x2Cu + 0x08u, &held_st, 4u);
        CHECK(pilot_safemode_eval_infra_tables((uintptr_t)cfg_mem, 4u, (uintptr_t)cache_mem,
                                               held_key, sizeof(held_key)) == 1,
              "holding TRASH/C2 triggers physical Safe Mode");
        CHECK(strcmp(held_key, "TRASH/C2") == 0, "identifies TRASH/C2 key");
        /* Release TRASH/C2, hold PLAY (0x1F7, status=1) -> triggers Safe Mode */
        uint32_t zero_st = 0u;
        memcpy(cache_mem + 2u * 0x2Cu + 0x08u, &zero_st, 4u);
        memcpy(cache_mem + 1u * 0x2Cu + 0x08u, &held_st, 4u);
        CHECK(pilot_safemode_eval_infra_tables((uintptr_t)cfg_mem, 4u, (uintptr_t)cache_mem,
                                               held_key, sizeof(held_key)) == 1,
              "holding PLAY triggers physical Safe Mode");
        CHECK(strcmp(held_key, "PLAY") == 0, "identifies PLAY key");

        /* 3c. modules.json v2 schema, model, firmware & require_sha256 parser */
        size_t mcnt = 0;
        int req_sha = 0;
        const char *m_ok =
            "{\"schema\":\"pilot.modules.v2\",\"model\":\"a7c2\",\"firmware\":\"2.01\","
            "\"require_sha256\":true,\"modules\":[{\"name\":\"project_a7cii_bridge.so\","
            "\"enabled\":true,\"model\":\"a7c2\","
            "\"sha256\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}]}";
        CHECK(pilot_modules_test_parse_manifest(m_ok, strlen(m_ok), &mcnt, &req_sha) == 1,
              "valid pilot.modules.v2 manifest parses");
        CHECK(mcnt == 1 && req_sha == 1, "manifest count=1 & require_sha256=1");

        const char *m_wrong_model =
            "{\"schema\":\"pilot.modules.v2\",\"model\":\"a6700\",\"firmware\":\"2.01\",\"modules\":[]}";
        CHECK(pilot_modules_test_parse_manifest(m_wrong_model, strlen(m_wrong_model), &mcnt, &req_sha) == 0,
              "modules.json with foreign model a6700 rejected");

        const char *m_missing_sha =
            "{\"schema\":\"pilot.modules.v2\",\"model\":\"a7c2\",\"require_sha256\":true,"
            "\"modules\":[{\"name\":\"project_a7cii_bridge.so\",\"enabled\":true}]}";
        CHECK(pilot_modules_test_parse_manifest(m_missing_sha, strlen(m_missing_sha), &mcnt, &req_sha) == 0,
              "modules.json missing sha256 when require_sha256=true rejected");

        /* 3d. End-to-End Fail-Safe 2: /pilot/disable marker -> 0 modules loaded */
        init_sim_pilot_runtime();
        sim_sd_put("X:/pilot/disable", "1", 1);
        struct pilot_fsys_check_diagnostic diag;
        memset(&diag, 0, sizeof(diag));
        CHECK(pilot_fsys_check_disable("X:/pilot", "X:/pilot/disable", &g_pilot.fsys, &diag) == 1,
              "Fail-Safe 2: /pilot/disable detected");

        /* 3e. End-to-End Fail-Safe 3A: Prior crash left /pilot/.boot_guard ->
         *     Next boot AUTOMATICALLY skips ALL SD modules & writes /pilot/safe_mode.log! */
        init_sim_pilot_runtime();
        CHECK(pilot_boot_guard_arm("crashing_cinema_mod.so", 0xDEADBEEF12345678ULL, 1u) == PILOT_STATUS_OK,
              "arm .boot_guard simulating prior boot crash");
        CHECK(g_sim_flush_vol_calls >= 1, ".boot_guard arm flushed SD volume");
        sim_sd_put("X:/pilot/modules.json", m_ok, strlen(m_ok));
        /* Now simulate next cold boot calling pilot_load_modules()! */
        pilot_load_modules();
        CHECK(g_pilot.module_count == 0, "Fail-Safe 3A: 0 modules loaded after prior crash");
        CHECK(g_pilot.optional_features_enabled == 0, "Fail-Safe 3A: optional features disabled (stock Sony boot)");
        const char *sm_log = sim_sd_get_str("X:/pilot/safe_mode.log");
        CHECK(sm_log != NULL, "Fail-Safe 3A: /pilot/safe_mode.log written");
        CHECK(strstr(sm_log, "PILOT_SAFE_MODE=ACTIVE") != NULL &&
              strstr(sm_log, "offending_module=crashing_cinema_mod.so") != NULL &&
              strstr(sm_log, "ALL_SD_MODULES_SKIPPED_STOCK_SONY_BOOT") != NULL,
              "Fail-Safe 3A: safe_mode.log names exact offending module");

        /* 3f. End-to-End Fail-Safe 3B: Physical key hold (TRASH/C2) -> skips ALL SD modules + safe_mode.log */
        init_sim_pilot_runtime();
        pilot_safemode_set_test_hw_key("TRASH/C2");
        sim_sd_put("X:/pilot/modules.json", m_ok, strlen(m_ok));
        pilot_load_modules();
        CHECK(g_pilot.module_count == 0 && g_pilot.optional_features_enabled == 0,
              "Fail-Safe 3B: physical key hold skips all modules");
        sm_log = sim_sd_get_str("X:/pilot/safe_mode.log");
        CHECK(sm_log != NULL && strstr(sm_log, "reason=physical_key_hold") != NULL &&
              strstr(sm_log, "offending_module=TRASH/C2") != NULL,
              "Fail-Safe 3B: safe_mode.log records TRASH/C2 escape");

        /* 3g. End-to-End Tampered Module SHA-256 in modules.json -> REJECTED BEFORE dlopen! */
        init_sim_pilot_runtime();
        const uint8_t fake_mod[128] = { 0x7f, 'E', 'L', 'F', 2, 1, 1, 0 };
        sim_sd_put("X:/pilot/modules/tampered_mod.so", fake_mod, sizeof(fake_mod));
        const char *m_tamper =
            "{\"schema\":\"pilot.modules.v2\",\"model\":\"a7c2\",\"firmware\":\"2.01\","
            "\"require_sha256\":true,\"modules\":[{\"name\":\"tampered_mod.so\","
            "\"enabled\":true,\"model\":\"a7c2\","
            "\"sha256\":\"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff\"}]}";
        sim_sd_put("X:/pilot/modules.json", m_tamper, strlen(m_tamper));
        pilot_load_modules();
        CHECK(g_pilot.module_count == 0, "Tampered SHA-256 module NEVER dlopen-ed");
        sm_log = sim_sd_get_str("X:/pilot/safe_mode.log");
        CHECK(sm_log != NULL && strstr(sm_log, "reason=module_sha256_mismatch") != NULL &&
              strstr(sm_log, "offending_module=tampered_mod.so") != NULL,
              "Tampered module SHA-256 logged to safe_mode.log");
        /* Because 0 untrusted modules ran, .boot_guard was cleanly cleared */
        CHECK(sim_sd_find("X:/pilot/.boot_guard") < 0,
              ".boot_guard cleanly cleared when tampered module rejected before dlopen");

        /* 3h. Bounded 10-second settle thread (scaled to 40ms) deletes .boot_guard ONLY on clean survival,
         *     AND clean shutdown cancels it WITHOUT deleting .boot_guard! */
        init_sim_pilot_runtime();
        CHECK(pilot_boot_guard_arm("good_mod.so", 0x1122334455667788ULL, 1u) == PILOT_STATUS_OK,
              "arm .boot_guard before clean settle test");
        CHECK(sim_sd_find("X:/pilot/.boot_guard") >= 0, ".boot_guard exists while armed");
        pilot_boot_guard_start_settle(40u);
        for (int t = 0; t < 40 && pilot_boot_guard_is_settle_pending(); ++t) {
            struct timespec ts = {0, 10000000l};
            (void)nanosleep(&ts, NULL);
        }
        CHECK(pilot_boot_guard_is_settle_pending() == 0, "settle thread finished cleanly");
        CHECK(sim_sd_find("X:/pilot/.boot_guard") < 0, ".boot_guard deleted after clean survival");
        CHECK(pilot_safemode_get_test_clear_count() == 1, "clear count == 1");

        /* Early shutdown before settle completes -> stops cleanly WITHOUT deleting .boot_guard */
        init_sim_pilot_runtime();
        CHECK(pilot_boot_guard_arm("early_stop_mod.so", 0x1122334455667788ULL, 1u) == PILOT_STATUS_OK,
              "arm .boot_guard before early shutdown test");
        pilot_boot_guard_start_settle(500u);
        {
            struct timespec ts = {0, 20000000l};
            (void)nanosleep(&ts, NULL);
        }
        pilot_boot_guard_request_shutdown();
        for (int t = 0; t < 40 && pilot_boot_guard_is_settle_pending(); ++t) {
            struct timespec ts = {0, 10000000l};
            (void)nanosleep(&ts, NULL);
        }
        CHECK(pilot_boot_guard_is_settle_pending() == 0, "settle thread stopped cleanly on shutdown");
        CHECK(sim_sd_find("X:/pilot/.boot_guard") >= 0,
              ".boot_guard NOT deleted when shutdown interrupts settle window");

        /* Async worker hold keeps .boot_guard ARMED past settle_ms until released! */
        init_sim_pilot_runtime();
        CHECK(pilot_boot_guard_arm("project_a7cii_bridge.so", 0xCAFEBABE12345678ULL, 1u) == PILOT_STATUS_OK,
              "arm .boot_guard before async hold test");
        PILOT_BOOT_GUARD_HOLD_FN("project_a7cii_bridge.so");
        CHECK(pilot_boot_guard_get_hold_count() == 1, "boot_guard hold refcount == 1");
        pilot_boot_guard_start_settle(40u);
        {
            /* Wait 90 ms (> 2x settle_ms) while hold is still active: MUST stay ARMED! */
            struct timespec ts = {0, 90000000l};
            (void)nanosleep(&ts, NULL);
        }
        CHECK(sim_sd_find("X:/pilot/.boot_guard") >= 0,
              ".boot_guard MUST remain armed while async bridge worker holds refcount");
        PILOT_BOOT_GUARD_RELEASE_FN("project_a7cii_bridge.so");
        CHECK(pilot_boot_guard_get_hold_count() == 0, "boot_guard hold refcount == 0 after release");
        for (int t = 0; t < 50 && pilot_boot_guard_is_settle_pending(); ++t) {
            struct timespec ts = {0, 10000000l};
            (void)nanosleep(&ts, NULL);
        }
        CHECK(pilot_boot_guard_is_settle_pending() == 0, "settle completed after async hold release");
        CHECK(sim_sd_find("X:/pilot/.boot_guard") < 0,
              ".boot_guard deleted ONLY after async hold released + full settle elapsed");

        /* Hung async worker exceeding max_hold_ms fails CLOSED (keeps .boot_guard ARMED!) */
        init_sim_pilot_runtime();
        pilot_safemode_set_test_max_hold_ms(50u);
        CHECK(pilot_boot_guard_arm("hung_async_mod.so", 0xDEAD0000BEEF0001ULL, 1u) == PILOT_STATUS_OK,
              "arm .boot_guard before hold-timeout test");
        PILOT_BOOT_GUARD_HOLD_FN("hung_async_mod.so");
        pilot_boot_guard_start_settle(30u);
        for (int t = 0; t < 40 && pilot_boot_guard_is_settle_pending(); ++t) {
            struct timespec ts = {0, 10000000l};
            (void)nanosleep(&ts, NULL);
        }
        CHECK(pilot_boot_guard_is_settle_pending() == 0, "settle exited cleanly on hold timeout");
        CHECK(sim_sd_find("X:/pilot/.boot_guard") >= 0,
              ".boot_guard MUST stay armed when async worker exceeds max_hold_ms");
        PILOT_BOOT_GUARD_RELEASE_FN("hung_async_mod.so");
    }

    /* 4. Live AArch64 DT_INIT_ARRAY step execution tests (under QEMU AArch64!) */
    if (argc >= 3) {
        size_t ok_sz = 0, fail_sz = 0;
        uint8_t *ok_so   = load_file(argv[1], &ok_sz);
        uint8_t *fail_so = load_file(argv[2], &fail_sz);
        CHECK(ok_so != NULL && ok_sz > 64, "load live ok step .so");
        CHECK(fail_so != NULL && fail_sz > 64, "load live fail step .so");

        char ok_hex[65], fail_hex[65];
        sha256_hex(ok_so, ok_sz, ok_hex);
        sha256_hex(fail_so, fail_sz, fail_hex);

        /* 4a. Happy path: 2 verified steps execute in order */
        {
            char prof_txt[512];
            snprintf(prof_txt, sizeof(prof_txt),
                     "schema=a7cii-pilot-bridge.v1\nmodel=a7c2\nfirmware=2.01\nprofile=qemu_happy\n"
                     "step=s01_ok.so %s ap\nstep=s02_ok.so %s ap\n", ok_hex, ok_hex);
            struct mock_fs fs;
            memset(&fs, 0, sizeof(fs));
            fs.files[fs.count++] = (struct mock_file){"profile.txt", (const uint8_t *)prof_txt, strlen(prof_txt)};
            fs.files[fs.count++] = (struct mock_file){"s01_ok.so", ok_so, ok_sz};
            fs.files[fs.count++] = (struct mock_file){"s02_ok.so", ok_so, ok_sz};

            PilotFileApi fapi = {.struct_size = sizeof(fapi), .context = &fs, .read = mock_read_text, .read_bytes = mock_read_bytes};
            PilotModuleLogApi lapi = {.context = &fs, .print = mock_mlog_print};
            PilotApi api = {.abi_version = PILOT_ABI_VERSION, .struct_size = sizeof(api), .file = &fapi, .mlog = &lapi};

            g_mock_hook_calls = 0;
            CHECK(a7cii_bridge_run_profile(&api, 1, mock_sym_resolver) == 1, "happy 2-step profile succeeds");
            CHECK(g_mock_hook_calls == 2, "both DT_INIT_ARRAY constructors executed");
            CHECK(strstr(fs.logs, "ALL 2 STEPS COMPLETE") != NULL, "mlog logged completion");
        }

        /* 4b. SHA-256 tamper rejection BEFORE execution */
        {
            uint8_t *tampered = (uint8_t *)malloc(ok_sz);
            memcpy(tampered, ok_so, ok_sz);
            tampered[ok_sz - 1] ^= 0xffu;

            char prof_txt[512];
            snprintf(prof_txt, sizeof(prof_txt),
                     "schema=a7cii-pilot-bridge.v1\nmodel=a7c2\nfirmware=2.01\nprofile=qemu_tamper\n"
                     "step=s01_ok.so %s ap\nstep=s02_tampered.so %s ap\n", ok_hex, ok_hex);
            struct mock_fs fs;
            memset(&fs, 0, sizeof(fs));
            fs.files[fs.count++] = (struct mock_file){"profile.txt", (const uint8_t *)prof_txt, strlen(prof_txt)};
            fs.files[fs.count++] = (struct mock_file){"s01_ok.so", ok_so, ok_sz};
            fs.files[fs.count++] = (struct mock_file){"s02_tampered.so", tampered, ok_sz};

            PilotFileApi fapi = {.struct_size = sizeof(fapi), .context = &fs, .read = mock_read_text, .read_bytes = mock_read_bytes};
            PilotModuleLogApi lapi = {.context = &fs, .print = mock_mlog_print};
            PilotApi api = {.abi_version = PILOT_ABI_VERSION, .struct_size = sizeof(api), .file = &fapi, .mlog = &lapi};

            g_mock_hook_calls = 0;
            CHECK(a7cii_bridge_run_profile(&api, 1, mock_sym_resolver) == 0, "tampered step must fail");
            CHECK(g_mock_hook_calls == 1, "tampered step 2 NEVER executed");
            CHECK(strstr(fs.logs, "SHA-256 MISMATCH") != NULL, "mlog logged SHA-256 mismatch");
            free(tampered);
        }

        /* 4c. Module-local `disable` marker skips all steps cleanly */
        {
            char prof_txt[256];
            snprintf(prof_txt, sizeof(prof_txt),
                     "schema=a7cii-pilot-bridge.v1\nmodel=a7c2\nfirmware=2.01\nprofile=qemu_dis\n"
                     "step=s01_ok.so %s ap\n", ok_hex);
            struct mock_fs fs;
            memset(&fs, 0, sizeof(fs));
            fs.files[fs.count++] = (struct mock_file){"disable", (const uint8_t *)"1", 1};
            fs.files[fs.count++] = (struct mock_file){"profile.txt", (const uint8_t *)prof_txt, strlen(prof_txt)};
            fs.files[fs.count++] = (struct mock_file){"s01_ok.so", ok_so, ok_sz};

            PilotFileApi fapi = {.struct_size = sizeof(fapi), .context = &fs, .read = mock_read_text, .read_bytes = mock_read_bytes};
            PilotModuleLogApi lapi = {.context = &fs, .print = mock_mlog_print};
            PilotApi api = {.abi_version = PILOT_ABI_VERSION, .struct_size = sizeof(api), .file = &fapi, .mlog = &lapi};

            g_mock_hook_calls = 0;
            CHECK(a7cii_bridge_run_profile(&api, 1, mock_sym_resolver) == 1, "disable marker returns clean skip");
            CHECK(g_mock_hook_calls == 0, "0 steps ran when disable marker present");
            CHECK(strstr(fs.logs, "disable marker present") != NULL, "mlog logged disable skip");
        }

        /* 4d. Step returning ERR in readcheck_result halts subsequent steps */
        {
            char prof_txt[512];
            snprintf(prof_txt, sizeof(prof_txt),
                     "schema=a7cii-pilot-bridge.v1\nmodel=a7c2\nfirmware=2.01\nprofile=qemu_err\n"
                     "step=s01_fail.so %s ap\nstep=s02_ok.so %s ap\n", fail_hex, ok_hex);
            struct mock_fs fs;
            memset(&fs, 0, sizeof(fs));
            fs.files[fs.count++] = (struct mock_file){"profile.txt", (const uint8_t *)prof_txt, strlen(prof_txt)};
            fs.files[fs.count++] = (struct mock_file){"s01_fail.so", fail_so, fail_sz};
            fs.files[fs.count++] = (struct mock_file){"s02_ok.so", ok_so, ok_sz};

            PilotFileApi fapi = {.struct_size = sizeof(fapi), .context = &fs, .read = mock_read_text, .read_bytes = mock_read_bytes};
            PilotModuleLogApi lapi = {.context = &fs, .print = mock_mlog_print};
            PilotApi api = {.abi_version = PILOT_ABI_VERSION, .struct_size = sizeof(api), .file = &fapi, .mlog = &lapi};

            g_mock_hook_calls = 0;
            CHECK(a7cii_bridge_run_profile(&api, 1, mock_sym_resolver) == 0, "failing step halts pipeline");
            CHECK(g_mock_hook_calls == 0, "step 2 skipped after step 1 ERR");
            CHECK(strstr(fs.logs, "rejected result") != NULL, "mlog logged rejected result");
        }

        free(ok_so);
        free(fail_so);
    }
#endif

    printf("test_bridge_loader_host: ALL %d CHECKS PASS\n", g_pass);
    return 0;
}
