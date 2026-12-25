/*
 * SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * test_bridge_loader_host.c — Unit & Live AArch64 Execution Tests for
 * `project_a7cii_bridge.c` (SHA-256, profile parsing, disable gate, tamper
 * rejection, and live in-memory DT_INIT_ARRAY step execution under QEMU).
 */
#define _GNU_SOURCE
#define PILOT_MODEL_A7C2 1
#define A7CII_BRIDGE_TEST_EXPORTS 1
#define BRIDGE_RESULT_PATH "/tmp/a7cii_bridge_test_result.txt"

#include "../modules/project_a7cii_bridge/project_a7cii_bridge.c"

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
/* Mock PilotFileApi + PilotModuleLogApi backed by an in-memory file table */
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

    /* 2. Profile parser validation & negative guards */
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

        /* Wrong model rejected */
        const char *bad_model =
            "schema=a7cii-pilot-bridge.v1\nmodel=a6700\nfirmware=2.01\n";
        CHECK(a7cii_bridge_parse_profile(bad_model, &prof, err, sizeof(err)) == 0, "reject a6700 model");
        CHECK(strcmp(err, "wrong_model") == 0, "wrong_model error");

        /* Path traversal rejected */
        const char *bad_path =
            "schema=a7cii-pilot-bridge.v1\nmodel=a7c2\nfirmware=2.01\n"
            "step=../evil.so 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef ap\n";
        CHECK(a7cii_bridge_parse_profile(bad_path, &prof, err, sizeof(err)) == 0, "reject path traversal");
        CHECK(strcmp(err, "invalid_step_filename") == 0, "invalid_step_filename error");

        /* Bad SHA-256 rejected */
        const char *bad_sha =
            "schema=a7cii-pilot-bridge.v1\nmodel=a7c2\nfirmware=2.01\n"
            "step=s01.so deadbeef ap\n";
        CHECK(a7cii_bridge_parse_profile(bad_sha, &prof, err, sizeof(err)) == 0, "reject short sha256");
    }

#ifndef _WIN32
    /* 3. Live AArch64 DT_INIT_ARRAY step execution tests (under QEMU AArch64!) */
    if (argc >= 3) {
        size_t ok_sz = 0, fail_sz = 0;
        uint8_t *ok_so   = load_file(argv[1], &ok_sz);
        uint8_t *fail_so = load_file(argv[2], &fail_sz);
        CHECK(ok_so != NULL && ok_sz > 64, "load live ok step .so");
        CHECK(fail_so != NULL && fail_sz > 64, "load live fail step .so");

        char ok_hex[65], fail_hex[65];
        sha256_hex(ok_so, ok_sz, ok_hex);
        sha256_hex(fail_so, fail_sz, fail_hex);

        /* 3a. Happy path: 2 verified steps execute in order */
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

        /* 3b. SHA-256 tamper rejection BEFORE execution */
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

        /* 3c. Module-local `disable` marker skips all steps cleanly */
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

        /* 3d. Step returning ERR in readcheck_result halts subsequent steps */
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
