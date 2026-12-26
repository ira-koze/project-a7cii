#define _GNU_SOURCE
#include "pilot_internal.h"
#include "pilot_sha256.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PILOT_MANIFEST_CAPACITY 16384u
#define PILOT_MODULE_NAME_CAPACITY 65u
#define PILOT_MODULE_MAX_BYTES (2u * 1024u * 1024u)
#define PILOT_MODULE_MAX_TOTAL_BYTES (8u * 1024u * 1024u)
#ifndef PILOT_MODULE_STAGE_DIR
#define PILOT_MODULE_STAGE_DIR "/tmp_wbshd/pilot/modules"
#endif
#ifndef PILOT_MODULE_STAGE_PARENT
#define PILOT_MODULE_STAGE_PARENT "/tmp_wbshd/pilot"
#endif
#define PILOT_FNV64_OFFSET 14695981039346656037ull
#define PILOT_FNV64_PRIME 1099511628211ull

#if defined(PILOT_MODEL_A7C2)
#define PILOT_EXPECTED_FIRMWARE "2.01"
#elif defined(PILOT_MODEL_FX30)
#define PILOT_EXPECTED_FIRMWARE "6.01"
#else
#define PILOT_EXPECTED_FIRMWARE "2.00"
#endif

struct pilot_loader_workspace {
    char manifest[PILOT_MANIFEST_CAPACITY];
    char seen[PILOT_MODULE_CATALOG_MAX][PILOT_MODULE_NAME_CAPACITY];
    char names[PILOT_MODULE_ACTIVE_MAX][PILOT_MODULE_NAME_CAPACITY];
    char staged_paths[PILOT_MODULE_ACTIVE_MAX][160];
    uint8_t expected_sha256[PILOT_MODULE_ACTIVE_MAX][32];
    uint8_t has_sha256[PILOT_MODULE_ACTIVE_MAX];
    uint8_t staged_sha256[PILOT_MODULE_ACTIVE_MAX][32];
    int require_sha256;
};

struct json_cursor {
    const char *cursor;
    const char *end;
};

static void json_skip_space(struct json_cursor *json)
{
    while (json->cursor < json->end &&
           (*json->cursor == ' ' || *json->cursor == '\t' ||
            *json->cursor == '\r' || *json->cursor == '\n'))
        ++json->cursor;
}

static int json_expect(struct json_cursor *json, char expected)
{
    json_skip_space(json);
    if (json->cursor == json->end || *json->cursor != expected) return 0;
    ++json->cursor;
    return 1;
}

static int json_peek(struct json_cursor *json, char *ch_out)
{
    json_skip_space(json);
    if (json->cursor == json->end) return 0;
    *ch_out = *json->cursor;
    return 1;
}

static int json_parse_string(struct json_cursor *json,
                             char *out,
                             size_t cap)
{
    if (!json_expect(json, '"')) return 0;
    size_t len = 0;
    while (json->cursor < json->end && *json->cursor != '"') {
        unsigned char ch = (unsigned char)*json->cursor++;
        if (ch < 0x20 || ch == '\\' || len + 1 >= cap) return 0;
        out[len++] = (char)ch;
    }
    if (json->cursor == json->end || *json->cursor++ != '"') return 0;
    out[len] = '\0';
    return 1;
}

static int json_parse_module_name(struct json_cursor *json,
                                  char out[PILOT_MODULE_NAME_CAPACITY])
{
    if (!json_parse_string(json, out, PILOT_MODULE_NAME_CAPACITY)) return 0;
    size_t len = strlen(out);
    if (len < 4 || strcmp(out + len - 3, ".so") != 0 ||
        out[0] == '.' || strstr(out, ".."))
        return 0;
    for (size_t i = 0; i < len; ++i) {
        unsigned char ch = (unsigned char)out[i];
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
              (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' ||
              ch == '.'))
            return 0;
    }
    return 1;
}

static int json_parse_bool(struct json_cursor *json, int *val_out)
{
    json_skip_space(json);
    size_t rem = (size_t)(json->end - json->cursor);
    if (rem >= 4 && memcmp(json->cursor, "true", 4) == 0) {
        json->cursor += 4;
        *val_out = 1;
        return 1;
    }
    if (rem >= 5 && memcmp(json->cursor, "false", 5) == 0) {
        json->cursor += 5;
        *val_out = 0;
        return 1;
    }
    return 0;
}

static int json_parse_module_entry_obj(struct json_cursor *json,
                                       char name[PILOT_MODULE_NAME_CAPACITY],
                                       int *enabled_out,
                                       uint8_t sha256_out[32],
                                       int *has_sha256_out)
{
    if (!json_expect(json, '{')) return 0;
    int has_name = 0;
    int has_enabled = 0;
    int has_sha = 0;
    int has_model = 0;
    int enabled = 1;
    memset(sha256_out, 0, 32u);

    char next = 0;
    if (!json_peek(json, &next)) return 0;
    while (next != '}') {
        char key[32];
        if (!json_parse_string(json, key, sizeof(key)) ||
            !json_expect(json, ':'))
            return 0;
        if (strcmp(key, "name") == 0) {
            if (has_name || !json_parse_module_name(json, name)) return 0;
            has_name = 1;
        } else if (strcmp(key, "enabled") == 0) {
            if (has_enabled || !json_parse_bool(json, &enabled)) return 0;
            has_enabled = 1;
        } else if (strcmp(key, "sha256") == 0) {
            char hex[80];
            if (has_sha || !json_parse_string(json, hex, sizeof(hex))) return 0;
            if (!pilot_sha256_parse_hex(hex, sha256_out)) return 0;
            has_sha = 1;
        } else if (strcmp(key, "model") == 0) {
            char mod_id[32];
            if (has_model || !json_parse_string(json, mod_id, sizeof(mod_id))) return 0;
            if (strcmp(mod_id, PILOT_MODEL_ID) != 0) return 0;
            has_model = 1;
        } else {
            return 0;
        }
        if (!json_peek(json, &next)) return 0;
        if (next == ',') {
            ++json->cursor;
            if (!json_peek(json, &next) || next == '}') return 0;
            continue;
        }
        break;
    }
    if (!has_name || !json_expect(json, '}')) return 0;
    *enabled_out = enabled;
    *has_sha256_out = has_sha;
    return 1;
}

static int append_module_entry(struct pilot_loader_workspace *ws,
                               size_t *seen_count,
                               size_t *count,
                               const char *name,
                               int enabled,
                               const uint8_t sha256[32],
                               int has_sha256)
{
    if (*seen_count >= PILOT_MODULE_CATALOG_MAX) return 0;
    for (size_t i = 0; i < *seen_count; ++i)
        if (strcmp(ws->seen[i], name) == 0) return 0;
    memcpy(ws->seen[(*seen_count)++], name, strlen(name) + 1);
    if (!enabled) return 1;
    if (*count >= PILOT_MODULE_MAX_COUNT) return 0;
    memcpy(ws->names[*count], name, strlen(name) + 1);
    ws->has_sha256[*count] = (uint8_t)(has_sha256 ? 1u : 0u);
    if (has_sha256)
        memcpy(ws->expected_sha256[*count], sha256, 32u);
    else
        memset(ws->expected_sha256[*count], 0, 32u);
    ++(*count);
    return 1;
}

static int parse_modules_container(struct json_cursor *json,
                                   struct pilot_loader_workspace *ws,
                                   size_t *seen_count,
                                   size_t *count)
{
    char container = 0;
    if (!json_peek(json, &container)) return 0;
    if (container == '[') {
        ++json->cursor;
        char next = 0;
        if (!json_peek(json, &next)) return 0;
        while (next != ']') {
            char name[PILOT_MODULE_NAME_CAPACITY];
            int enabled = 1;
            int has_sha = 0;
            uint8_t sha[32];
            memset(sha, 0, sizeof(sha));
            if (next == '"') {
                if (!json_parse_module_name(json, name)) return 0;
            } else if (next == '{') {
                if (!json_parse_module_entry_obj(json, name, &enabled, sha, &has_sha))
                    return 0;
            } else {
                return 0;
            }
            if (!append_module_entry(ws, seen_count, count, name, enabled, sha, has_sha))
                return 0;
            if (!json_peek(json, &next)) return 0;
            if (next == ',') {
                ++json->cursor;
                if (!json_peek(json, &next) || next == ']') return 0;
                continue;
            }
            break;
        }
        return json_expect(json, ']');
    } else if (container == '{') {
        ++json->cursor;
        char next = 0;
        if (!json_peek(json, &next)) return 0;
        while (next != '}') {
            char name[PILOT_MODULE_NAME_CAPACITY];
            int enabled = 0;
            uint8_t zero_sha[32] = {0};
            if (!json_parse_module_name(json, name) ||
                !json_expect(json, ':') ||
                !json_parse_bool(json, &enabled) ||
                !append_module_entry(ws, seen_count, count, name, enabled, zero_sha, 0))
                return 0;
            if (!json_peek(json, &next)) return 0;
            if (next == ',') {
                ++json->cursor;
                if (!json_peek(json, &next) || next == '}') return 0;
                continue;
            }
            break;
        }
        return json_expect(json, '}');
    }
    return 0;
}

static int parse_modules_json(const char *data,
                              size_t length,
                              struct pilot_loader_workspace *ws,
                              size_t *count_out)
{
    struct json_cursor json = {data, data + length};
    size_t count = 0, seen_count = 0;
    int has_modules = 0, has_schema = 0, has_model = 0, has_fw = 0, has_req_sha = 0;
    ws->require_sha256 = 0;

    if (!json_expect(&json, '{')) return 0;
    char next = 0;
    if (!json_peek(&json, &next)) return 0;
    while (next != '}') {
        char key[32];
        if (!json_parse_string(&json, key, sizeof(key)) ||
            !json_expect(&json, ':'))
            return 0;

        if (strcmp(key, "modules") == 0) {
            if (has_modules || !parse_modules_container(&json, ws, &seen_count, &count))
                return 0;
            has_modules = 1;
        } else if (strcmp(key, "schema") == 0) {
            char schema[48];
            if (has_schema || !json_parse_string(&json, schema, sizeof(schema)))
                return 0;
            if (strcmp(schema, "pilot.modules.v1") != 0 &&
                strcmp(schema, "pilot.modules.v2") != 0)
                return 0;
            has_schema = 1;
        } else if (strcmp(key, "model") == 0) {
            char model[32];
            if (has_model || !json_parse_string(&json, model, sizeof(model)))
                return 0;
            if (strcmp(model, PILOT_MODEL_ID) != 0)
                return 0;
            has_model = 1;
        } else if (strcmp(key, "firmware") == 0) {
            char fw[32];
            if (has_fw || !json_parse_string(&json, fw, sizeof(fw)))
                return 0;
            if (strcmp(fw, PILOT_EXPECTED_FIRMWARE) != 0)
                return 0;
            has_fw = 1;
        } else if (strcmp(key, "require_sha256") == 0) {
            if (has_req_sha || !json_parse_bool(&json, &ws->require_sha256))
                return 0;
            has_req_sha = 1;
        } else {
            return 0;
        }

        if (!json_peek(&json, &next)) return 0;
        if (next == ',') {
            ++json.cursor;
            if (!json_peek(&json, &next) || next == '}') return 0;
            continue;
        }
        break;
    }

    if (!has_modules || !json_expect(&json, '}')) return 0;
    json_skip_space(&json);
    if (json.cursor != json.end) return 0;

    if (ws->require_sha256) {
        for (size_t i = 0; i < count; ++i) {
            if (!ws->has_sha256[i]) return 0;
        }
    }

    *count_out = count;
    return 1;
}

static int module_data_name(const char *filename,
                            char name[PILOT_MODULE_NAME_CAPACITY])
{
    size_t length = filename ? strlen(filename) : 0;
    if (length <= 3 || strcmp(filename + length - 3, ".so") != 0 ||
        length - 3 >= PILOT_MODULE_NAME_CAPACITY)
        return 0;
    memcpy(name, filename, length - 3);
    name[length - 3] = '\0';
    return 1;
}

static int valid_filename(const char *name)
{
    if (!name || !*name || name[0] == '.' || strstr(name, "..")) return 0;
    size_t length = strlen(name);
    if (length < 4 || length >= PILOT_MODULE_NAME_CAPACITY ||
        strcmp(name + length - 3, ".so") != 0)
        return 0;
    for (size_t i = 0; i < length; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
              (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' ||
              ch == '.'))
            return 0;
    }
    return 1;
}

static void module_log(const char *message)
{
    const PilotApi *api = PILOT_GET_API_FN();
    if (api && api->log && api->log->print)
        (void)api->log->print(message);
}

#ifndef PILOT_MODEL_A6700
static const char *const pilot_known_model_ids[] = PILOT_MODEL_IDS;

/* Check the per-body model tag before calling pilot_module_init().
 * Enabled on non-default bodies (e.g. A7C2) so an untagged or wrong-body
 * module cannot be loaded by mistake, while keeping the A6700 DSO unchanged. */
static int module_model_matches(void *handle,
                                char *found_out,
                                size_t found_capacity)
{
    if (found_out && found_capacity) found_out[0] = '\0';
    if (dlsym(handle, PILOT_MODULE_MODEL_SYMBOL)) return 1;

    for (size_t i = 0; pilot_known_model_ids[i]; ++i) {
        const char *model_id = pilot_known_model_ids[i];
        if (strcmp(model_id, PILOT_MODEL_ID) == 0) continue;
        char candidate[64];
        int length = snprintf(candidate, sizeof(candidate), "%s%s",
                              PILOT_MODULE_MODEL_PREFIX, model_id);
        if (length <= 0 || (size_t)length >= sizeof(candidate)) continue;
        if (dlsym(handle, candidate)) {
            if (found_out && found_capacity)
                snprintf(found_out, found_capacity, "%s", model_id);
            return 0;
        }
    }

    if (found_out && found_capacity)
        snprintf(found_out, found_capacity, "%s", "none");
    return 0;
}
#endif

static void module_log_named(const char *name, const char *format, ...)
{
    char body[640];
    va_list args;
    va_start(args, format);
    int length = vsnprintf(body, sizeof(body), format, args);
    va_end(args);
    if (length <= 0 || (size_t)length >= sizeof(body)) return;

    char message[768];
    int total = snprintf(message, sizeof(message), "name=%s %s",
                         name ? name : "unknown", body);
    if (total > 0 && (size_t)total < sizeof(message))
        module_log(message);
}

static int ensure_directory(const char *path)
{
    if (mkdir(path, 0700) == 0) return 1;
    int error = errno;
    if (error != EEXIST) return 0;

    int fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return 0;
    if (close(fd) == 0) return 1;
    return 0;
}

static int ensure_stage_directory(void)
{
    return ensure_directory(PILOT_MODULE_STAGE_PARENT) &&
           ensure_directory(PILOT_MODULE_STAGE_DIR);
}

static void log_system_error(const char *operation, const char *path, int error)
{
    char message[256];
    int length = snprintf(message, sizeof(message),
                          "Pilot %s failed path=%s errno=%d",
                          operation, path, error);
    if (length > 0 && (size_t)length < sizeof(message))
        module_log(message);
}

static uint64_t package_hash_update(uint64_t hash,
                                    const void *data,
                                    size_t length)
{
    const unsigned char *bytes = data;
    for (size_t i = 0; i < length; ++i) {
        hash ^= bytes[i];
        hash *= PILOT_FNV64_PRIME;
    }
    return hash;
}

static PilotStatus stage_module(const char *name,
                                char destination[160],
                                size_t *staged_total_bytes,
                                uint64_t *package_hash,
                                uint8_t sha256_out[32])
{
    if (!valid_filename(name) || !staged_total_bytes ||
        !package_hash || !sha256_out ||
        *staged_total_bytes > PILOT_MODULE_MAX_TOTAL_BYTES)
        return PILOT_STATUS_INVALID_ARGUMENT;

    *package_hash = package_hash_update(*package_hash, name, strlen(name) + 1);

    char source[160];
    int source_size = snprintf(source, sizeof(source), "%c:/pilot/modules/%s",
                               g_pilot.drive_letter, name);
    int destination_size = snprintf(destination, 160,
                                    PILOT_MODULE_STAGE_DIR "/%s",
                                    name);
    if (source_size <= 0 || (size_t)source_size >= sizeof(source) ||
        destination_size <= 0 || destination_size >= 160)
        return PILOT_STATUS_RANGE;

    void *input = 0;
    int open_status = g_pilot.fsys.open_file(source, &input, 1);
    if (open_status != 0 || !input) {
        /* Fallback to legacy <drive>:/pilot/<name> for upstream layout compatibility */
        source_size = snprintf(source, sizeof(source), "%c:/pilot/%s",
                               g_pilot.drive_letter, name);
        if (source_size > 0 && (size_t)source_size < sizeof(source)) {
            input = 0;
            open_status = g_pilot.fsys.open_file(source, &input, 1);
        }
    }
    if (open_status != 0 || !input) {
        (void)pilot_fsys_is_not_found(&g_pilot.fsys, open_status);
        char message[224];
        int length = snprintf(message, sizeof(message),
                              "Pilot source open failed path=%s fsys=0x%08x",
                              source, (unsigned int)open_status);
        if (length > 0 && (size_t)length < sizeof(message))
            module_log(message);
        return PILOT_STATUS_IO;
    }

    int output = open(destination, O_WRONLY | O_CREAT | O_TRUNC, 0755);
    if (output < 0) {
        int error = errno;
        (void)g_pilot.fsys.close_file(input);
        log_system_error("stage open", destination, error);
        return PILOT_STATUS_IO;
    }

    pilot_sha256_ctx sha_ctx;
    pilot_sha256_init(&sha_ctx);

    char buffer[4096];
    size_t total = 0;
    PilotStatus result = PILOT_STATUS_OK;
    for (;;) {
        int count = g_pilot.fsys.read_file(input, buffer, sizeof(buffer));
        if (count < 0) {
            module_log("Pilot source read failed");
            result = PILOT_STATUS_IO;
            break;
        }
        if (count == 0) break;
        if ((size_t)count > sizeof(buffer) ||
            total > PILOT_MODULE_MAX_BYTES - (size_t)count ||
            total > PILOT_MODULE_MAX_TOTAL_BYTES - *staged_total_bytes ||
            (size_t)count > PILOT_MODULE_MAX_TOTAL_BYTES -
                                *staged_total_bytes - total) {
            module_log("Pilot modules exceed 2 MiB per-module or 8 MiB total staging limit");
            result = PILOT_STATUS_RANGE;
            break;
        }

        *package_hash = package_hash_update(*package_hash, buffer,
                                            (size_t)count);
        pilot_sha256_update(&sha_ctx, buffer, (unsigned long)count);

        size_t remaining = (size_t)count;
        const char *cursor = buffer;
        while (remaining) {
            ssize_t written = write(output, cursor, remaining);
            if (written <= 0) {
                int error = errno;
                log_system_error("stage write", destination, error);
                result = PILOT_STATUS_IO;
                break;
            }
            cursor += written;
            remaining -= (size_t)written;
        }
        if (result != PILOT_STATUS_OK) break;
        total += (size_t)count;
    }

    if (result == PILOT_STATUS_OK && fsync(output) != 0) {
        log_system_error("stage fsync", destination, errno);
        result = PILOT_STATUS_IO;
    }
    if (g_pilot.fsys.close_file(input) != 0 && result == PILOT_STATUS_OK) {
        module_log("Pilot source close failed");
        result = PILOT_STATUS_IO;
    }
    if (close(output) != 0 && result == PILOT_STATUS_OK) {
        log_system_error("stage close", destination, errno);
        result = PILOT_STATUS_IO;
    }
    if (result != PILOT_STATUS_OK) {
        (void)unlink(destination);
    } else {
        pilot_sha256_final(&sha_ctx, sha256_out);
        *staged_total_bytes += total;
    }
    return result;
}

#ifdef PILOT_MODULES_HOST_TEST
static uint32_t g_test_settle_ms = 50u;
void pilot_modules_set_test_settle_ms(uint32_t ms) { g_test_settle_ms = ms; }
int pilot_modules_test_parse_manifest(const char *json, size_t len, size_t *count_out, int *req_sha_out)
{
    struct pilot_loader_workspace *ws = calloc(1, sizeof(*ws));
    if (!ws) return 0;
    size_t cnt = 0;
    int ok = parse_modules_json(json, len, ws, &cnt);
    if (count_out) *count_out = cnt;
    if (req_sha_out) *req_sha_out = ws->require_sha256;
    free(ws);
    return ok;
}
#endif

void pilot_load_modules(void)
{
    if (!__atomic_load_n(&g_pilot.optional_features_enabled, __ATOMIC_ACQUIRE))
        return;

    /* Fail-Safe 3B: Physical Safe-Mode key hold (TRASH/C2 or PLAY) -> 100% stock Sony boot */
    {
        char held_key[24];
        if (pilot_safemode_check_hw_keys(held_key, sizeof(held_key))) {
            char msg[160];
            snprintf(msg, sizeof(msg),
                     "Pilot SAFE MODE: physical escape key (%s) held; 0 SD modules loaded",
                     held_key[0] ? held_key : "SAFE_KEY");
            module_log(msg);
            (void)pilot_safe_mode_write_log("physical_key_hold",
                                            held_key[0] ? held_key : "SAFE_KEY",
                                            0u, 0ULL);
            __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
            return;
        }
    }

    /* Fail-Safe 3A: Automatic bootloop crash-counter check (/pilot/.boot_guard) */
    {
        struct pilot_boot_guard_info guard;
        PilotStatus gst = pilot_boot_guard_check(&guard);
        if (gst != PILOT_STATUS_OK || guard.active || guard.crash_count >= 1u) {
            const char *offender = guard.offending_module[0]
                ? guard.offending_module : "unknown_prior_boot";
            uint32_t cc = guard.crash_count >= 1u ? guard.crash_count : 1u;
            char msg[256];
            snprintf(msg, sizeof(msg),
                     "Pilot SAFE MODE: /pilot/.boot_guard detected (offending_module=%s crash_count=%u); ALL SD modules skipped -> stock Sony boot",
                     offender, cc);
            module_log(msg);
            (void)pilot_safe_mode_write_log("boot_guard_crash_detected",
                                            offender, cc, guard.package_hash);
            __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
            return;
        }
    }

    char manifest_path[64];
    int path_size = snprintf(manifest_path, sizeof(manifest_path),
                             "%c:/pilot/modules.json", g_pilot.drive_letter);
    if (path_size <= 0 || (size_t)path_size >= sizeof(manifest_path)) {
        __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
        return;
    }

    struct pilot_loader_workspace *ws = calloc(1, sizeof(*ws));
    if (!ws) {
        module_log("Pilot loader workspace allocation failed; optional features disabled");
        __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
        return;
    }

    size_t manifest_length = 0;
    int not_found = 0;
    PilotStatus read_status = pilot_fsys_read_all(&g_pilot.fsys,
                                                  manifest_path,
                                                  ws->manifest,
                                                  sizeof(ws->manifest) - 1,
                                                  &manifest_length,
                                                  &not_found);
    if (read_status != PILOT_STATUS_OK) {
        if (not_found) {
            module_log("Pilot modules.json not found; no modules loaded");
            if (pilot_fuse_append_state(PILOT_FUSE_STATE_COMPLETE,
                                        PILOT_FNV64_OFFSET) != PILOT_STATUS_OK)
                module_log("Pilot module fuse completion record failed");
            goto cleanup;
        }
        __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
        goto cleanup;
    }
    ws->manifest[manifest_length] = '\0';

    size_t count = 0;
    if (!parse_modules_json(ws->manifest, manifest_length, ws, &count)) {
        module_log("Pilot modules.json rejected; optional features disabled");
        __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
        goto cleanup;
    }
    {
        char message[128];
        int length = snprintf(message, sizeof(message),
                              "Pilot modules.json loaded count=%zu require_sha256=%d",
                              count, ws->require_sha256);
        if (length > 0 && (size_t)length < sizeof(message))
            module_log(message);
    }

    uint64_t package_hash = package_hash_update(PILOT_FNV64_OFFSET,
                                               ws->manifest, manifest_length);
    if (count == 0) {
        if (pilot_fuse_append_state(PILOT_FUSE_STATE_COMPLETE,
                                    package_hash) != PILOT_STATUS_OK)
            module_log("Pilot module fuse completion record failed");
        goto cleanup;
    }

    if (!ensure_stage_directory()) {
        log_system_error("stage directory", PILOT_MODULE_STAGE_DIR, errno);
        __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
        goto cleanup;
    }
    size_t staged_total_bytes = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!__atomic_load_n(&g_pilot.optional_features_enabled, __ATOMIC_ACQUIRE))
            goto cleanup;

        PilotStatus stage_status = stage_module(ws->names[i], ws->staged_paths[i],
                                                &staged_total_bytes,
                                                &package_hash,
                                                ws->staged_sha256[i]);
        if (stage_status != PILOT_STATUS_OK) {
            module_log_named(ws->names[i], "Pilot module staging failed status=%d; remaining modules skipped",
                             (int)stage_status);
            __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
            goto cleanup;
        }
    }

    enum pilot_fuse_state previous_state = PILOT_FUSE_STATE_INVALID;
    uint64_t previous_package = 0;
    PilotStatus fuse_status = pilot_fuse_read_state(&previous_state,
                                                    &previous_package);
    if (fuse_status != PILOT_STATUS_OK ||
        previous_state == PILOT_FUSE_STATE_INVALID) {
        (void)pilot_fuse_append_state(PILOT_FUSE_STATE_TRIPPED, package_hash);
        module_log("Pilot module fuse state unreadable; optional modules disabled");
        __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
        goto cleanup;
    }
    if (previous_package == package_hash &&
        (previous_state == PILOT_FUSE_STATE_ARMED ||
         previous_state == PILOT_FUSE_STATE_TRIPPED)) {
        if (previous_state == PILOT_FUSE_STATE_ARMED)
            (void)pilot_fuse_append_state(PILOT_FUSE_STATE_TRIPPED,
                                          package_hash);
        module_log("Pilot module fuse tripped; this module package is quarantined");
        (void)pilot_safe_mode_write_log("package_fuse_tripped",
                                        ws->names[0], 1u, package_hash);
        __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
        goto cleanup;
    }

    if (pilot_fuse_append_state(PILOT_FUSE_STATE_ARMED,
                                package_hash) != PILOT_STATUS_OK) {
        module_log("Pilot module fuse arm record failed; modules not loaded");
        __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
        goto cleanup;
    }

    /* Arm /pilot/.boot_guard + flush BEFORE dlopen-ing any SD module */
    if (pilot_boot_guard_arm(ws->names[0], package_hash, 1u) != PILOT_STATUS_OK) {
        module_log("Pilot boot_guard arm failed; refusing to dlopen SD modules");
        __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
        goto cleanup;
    }

    int traversal_complete = 1;
    size_t dlopened_count = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!__atomic_load_n(&g_pilot.optional_features_enabled, __ATOMIC_ACQUIRE)) {
            traversal_complete = 0;
            break;
        }

        if (g_pilot.module_count >= PILOT_MODULE_ACTIVE_MAX) {
            module_log_named(ws->names[i], "Pilot module limit reached; remaining modules skipped");
            __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
            traversal_complete = 0;
            break;
        }

        /* Mandatory SHA-256 verification BEFORE dlopen when pinned or required */
        if (ws->has_sha256[i] || ws->require_sha256) {
            if (!ws->has_sha256[i] ||
                memcmp(ws->staged_sha256[i], ws->expected_sha256[i], 32u) != 0) {
                module_log_named(ws->names[i],
                                 "Pilot module SHA-256 MISMATCH BEFORE dlopen; module rejected");
                (void)pilot_safe_mode_write_log("module_sha256_mismatch",
                                                ws->names[i], 0u, package_hash);
                (void)unlink(ws->staged_paths[i]);
                continue;
            }
        }

        module_log_named(ws->names[i], "Pilot module loading index=%zu/%zu path=%s",
                         i + 1, count, ws->staged_paths[i]);

#ifndef PILOT_MODEL_A6700
        {
            char pre_model[32];
            char pre_reason[48];
            if (!pilot_preflight_module_elf(ws->staged_paths[i],
                                            pre_model, sizeof(pre_model),
                                            pre_reason, sizeof(pre_reason))) {
                module_log_named(ws->names[i],
                                 "Pilot module rejected BEFORE dlopen expected=%s found=%s reason=%s; module skipped",
                                 PILOT_MODEL_ID,
                                 pre_model[0] ? pre_model : "unknown",
                                 pre_reason[0] ? pre_reason : "preflight_failed");
                (void)unlink(ws->staged_paths[i]);
                continue;
            }
        }
#endif

        /* Record exact module name in /pilot/.boot_guard + flush right before dlopen */
        if (pilot_boot_guard_arm(ws->names[i], package_hash, 1u) != PILOT_STATUS_OK) {
            module_log_named(ws->names[i], "Pilot boot_guard update failed; aborting load");
            __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
            traversal_complete = 0;
            break;
        }

        void *handle = dlopen(ws->staged_paths[i], RTLD_NOW | RTLD_GLOBAL);
        if (!handle) {
            const char *error = dlerror();
            module_log_named(ws->names[i], "Pilot module dlopen failed error=%s",
                             error ? error : "unknown");
            __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
            traversal_complete = 0;
            break;
        }
        g_pilot.module_handles[g_pilot.module_count++] = handle;
        dlopened_count++;

#ifndef PILOT_MODEL_A6700
        char found_model[32];
        if (!module_model_matches(handle, found_model, sizeof(found_model))) {
            module_log_named(ws->names[i],
                             "Pilot module model mismatch expected=%s found=%s; module skipped",
                             PILOT_MODEL_ID,
                             found_model[0] ? found_model : "unknown");
            continue;
        }
#endif

        void *symbol = dlsym(handle, PILOT_MODULE_INIT_SYMBOL);
        PilotModuleInit init = 0;
        if (symbol && sizeof(init) == sizeof(symbol))
            memcpy(&init, &symbol, sizeof(init));
        if (!init) {
            module_log_named(ws->names[i], "Pilot module init symbol missing; remaining modules skipped");
            __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
            traversal_complete = 0;
            break;
        }

        char data_name[PILOT_MODULE_NAME_CAPACITY];
        const PilotApi *module_api = 0;
        PilotStatus api_status = module_data_name(ws->names[i], data_name)
            ? pilot_api_for_module(data_name, &module_api)
            : PILOT_STATUS_INVALID_ARGUMENT;
        if (api_status != PILOT_STATUS_OK || !module_api) {
            module_log_named(ws->names[i], "Pilot module API binding failed status=%d",
                             (int)api_status);
            __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
            traversal_complete = 0;
            break;
        }

        {
            char module_data_dir[128];
            PilotStatus dir_status = pilot_get_module_dir_impl(
                data_name, module_data_dir, sizeof(module_data_dir));
            if (dir_status != PILOT_STATUS_OK) {
                module_log_named(ws->names[i], "Pilot module data dir unavailable status=%d",
                                 (int)dir_status);
            }
        }

        PilotStatus init_status = init(module_api);
        if (init_status != PILOT_STATUS_OK) {
            module_log_named(ws->names[i], "Pilot module initialization failed status=%d; remaining modules skipped",
                             (int)init_status);
            __atomic_store_n(&g_pilot.optional_features_enabled, 0, __ATOMIC_RELEASE);
            traversal_complete = 0;
            break;
        }

        module_log_named(ws->names[i], "Pilot module initialized index=%zu/%zu status=0",
                         i + 1, count);
    }

    if (traversal_complete) {
        if (pilot_fuse_append_state(PILOT_FUSE_STATE_COMPLETE,
                                    package_hash) != PILOT_STATUS_OK)
            module_log("Pilot module fuse completion record failed");
        if (dlopened_count == 0u) {
            /* No external module code executed; clear boot_guard immediately */
            (void)pilot_boot_guard_clear();
        } else {
            /* Delete /pilot/.boot_guard ONLY after 10 seconds of clean survival! */
#ifdef PILOT_MODULES_HOST_TEST
            pilot_boot_guard_start_settle(g_test_settle_ms);
#else
            pilot_boot_guard_start_settle(PILOT_BOOT_GUARD_SETTLE_MS);
#endif
        }
    }

cleanup:
    free(ws);
}
