/*
 * SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Triple-Fail-Safe Bootloader Guard for /usr/lib/pilot.so:
 *   - Fail-Safe 3A: /pilot/.boot_guard crash-counter failsafe + bounded 10s
 *     settle thread that deletes .boot_guard ONLY once appFw.so survives 10 s
 *     cleanly (stopping cleanly on shutdown), plus /pilot/safe_mode.log naming
 *     the offending module on next boot.
 *   - Fail-Safe 3B: 100% read-only, lock-free physical Safe-Mode button escape
 *     (holding TRASH/C2 or PLAY during cold boot via verified Ver. 2.01
 *     libObj.so InfraInput tables with strict 8-word prologue & PT_LOAD checks
 *     so null/unmapped pointers can NEVER crash).
 */
#define _GNU_SOURCE
#include "pilot_internal.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#endif

#if defined(__linux__) && !defined(HOST_TEST) && !defined(PILOT_SAFEMODE_HOST_TEST)
#include <link.h>
#endif

/* Avoid glibc 2.38+ __isoc23_* redirects so the DSO links cleanly on GLIBC 2.25 */
#undef sscanf
#undef strtoull
#undef strtoul

/* Disassembly-proven Sony ILCE-7CM2 Ver. 2.01 libObj.so InfraInput offsets */
#define PILOT_LIBOBJ_INFRA_GETINST   0x000CD77Cu
#define PILOT_LIBOBJ_INFRA_FINDIDX   0x000CE77Cu
#define PILOT_LIBOBJ_INFRA_GETCACHE  0x000CE7D0u
#define PILOT_LIBOBJ_INFRA_INST_PTR  0x002EB6F8u

/* Disassembly-proven Sony ILCE-7CM2 Ver. 2.01 physical InfraInput key_codes */
#define PILOT_PHY_KEY_TACT_PLAY      0x000001F7u
#define PILOT_PHY_KEY_TACT_DELETE    0x000001F8u /* TRASH / C2 */
#define PILOT_PHY_KEY_TACT_CUSTOM2   0x000070E7u /* C2 alias */

static int g_pilot_shutting_down = 0;
static int g_settle_pending = 0;
static int g_boot_guard_hold_count = 0;
static uint32_t g_boot_guard_max_hold_ms = PILOT_BOOT_GUARD_MAX_HOLD_MS;

#ifdef PILOT_SAFEMODE_HOST_TEST
static const char *g_test_hw_key = 0;
static int g_test_boot_guard_clears = 0;

void pilot_safemode_set_test_hw_key(const char *key_name)
{
    g_test_hw_key = key_name;
}

void pilot_safemode_set_test_max_hold_ms(uint32_t max_hold_ms)
{
    __atomic_store_n(&g_boot_guard_max_hold_ms,
                     max_hold_ms ? max_hold_ms : PILOT_BOOT_GUARD_MAX_HOLD_MS,
                     __ATOMIC_RELEASE);
}

void pilot_safemode_reset_test_state(void)
{
    __atomic_store_n(&g_pilot_shutting_down, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&g_settle_pending, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&g_boot_guard_hold_count, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&g_boot_guard_max_hold_ms, PILOT_BOOT_GUARD_MAX_HOLD_MS, __ATOMIC_RELEASE);
    g_test_hw_key = 0;
    g_test_boot_guard_clears = 0;
}

int pilot_safemode_get_test_clear_count(void)
{
    return __atomic_load_n(&g_test_boot_guard_clears, __ATOMIC_ACQUIRE);
}
#endif

static int parse_u32_decimal(const char *s, size_t len, uint32_t *out)
{
    if (!s || len == 0 || len > 10u || !out) return 0;
    uint64_t val = 0;
    for (size_t i = 0; i < len; ++i) {
        if (s[i] < '0' || s[i] > '9') return 0;
        val = val * 10u + (uint64_t)(s[i] - '0');
        if (val > 0xffffffffULL) return 0;
    }
    *out = (uint32_t)val;
    return 1;
}

static int parse_u64_hex16(const char *s, size_t len, uint64_t *out)
{
    if (!s || len != 16u || !out) return 0;
    uint64_t val = 0;
    for (size_t i = 0; i < 16u; ++i) {
        char c = s[i];
        unsigned int d;
        if (c >= '0' && c <= '9') d = (unsigned int)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned int)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (unsigned int)(c - 'A' + 10);
        else return 0;
        val = (val << 4) | d;
    }
    *out = val;
    return 1;
}

static void copy_bounded(char *dst, size_t cap, const char *src, size_t len)
{
    if (!dst || cap == 0) return;
    if (!src || len == 0) {
        dst[0] = '\0';
        return;
    }
    if (len >= cap) len = cap - 1u;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

/* Fail-closed parser for <drive>:/pilot/.boot_guard.
 * Any file that does NOT explicitly say both state=CLEARED and crash_count=0
 * (including armed, truncated, empty, or corrupted files) is treated as ACTIVE
 * so the camera ALWAYS enters Safe Mode and boots 100% stock Sony. */
int pilot_boot_guard_parse(const char *text,
                           size_t length,
                           struct pilot_boot_guard_info *out)
{
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    out->active = 1;
    out->crash_count = 1u;
    snprintf(out->offending_module, sizeof(out->offending_module), "unknown_prior_boot");

    if (!text || length == 0) {
        return 1;
    }

    int saw_state = 0;
    int state_is_cleared = 0;
    int saw_crash = 0;
    uint32_t parsed_crash = 1u;
    int saw_module = 0;

    size_t pos = 0;
    while (pos < length) {
        size_t line_start = pos;
        while (pos < length && text[pos] != '\n') ++pos;
        size_t line_end = pos;
        if (pos < length && text[pos] == '\n') ++pos;
        while (line_end > line_start &&
               (text[line_end - 1u] == '\r' || text[line_end - 1u] == ' ' ||
                text[line_end - 1u] == '\t')) {
            --line_end;
        }
        size_t llen = line_end - line_start;
        if (llen == 0) continue;
        const char *line = text + line_start;

        if (llen > 6u && memcmp(line, "state=", 6u) == 0) {
            const char *v = line + 6u;
            size_t vlen = llen - 6u;
            saw_state = 1;
            if (vlen == 7u && memcmp(v, "CLEARED", 7u) == 0)
                state_is_cleared = 1;
            else
                state_is_cleared = 0;
        } else if (llen > 12u && memcmp(line, "crash_count=", 12u) == 0) {
            uint32_t cc = 0;
            if (parse_u32_decimal(line + 12u, llen - 12u, &cc)) {
                saw_crash = 1;
                parsed_crash = cc;
            }
        } else if (llen > 7u && memcmp(line, "module=", 7u) == 0) {
            copy_bounded(out->offending_module, sizeof(out->offending_module),
                         line + 7u, llen - 7u);
            saw_module = 1;
        } else if (llen > 8u && memcmp(line, "package=", 8u) == 0) {
            uint64_t pkg = 0;
            if (parse_u64_hex16(line + 8u, llen - 8u, &pkg))
                out->package_hash = pkg;
        }
    }

    if (saw_state && state_is_cleared && saw_crash && parsed_crash == 0u) {
        out->active = 0;
        out->crash_count = 0u;
        if (!saw_module) out->offending_module[0] = '\0';
        return 1;
    }

    out->active = 1;
    out->crash_count = (saw_crash && parsed_crash >= 1u) ? parsed_crash : 1u;
    if (!saw_module || out->offending_module[0] == '\0')
        snprintf(out->offending_module, sizeof(out->offending_module), "unknown_prior_boot");
    return 1;
}

static int format_pilot_sd_path(char *buf, size_t cap, const char *filename)
{
    if (!buf || !cap || !filename || !g_pilot.drive_letter) return 0;
    int n = snprintf(buf, cap, "%c:/pilot/%s", g_pilot.drive_letter, filename);
    return n > 0 && (size_t)n < cap;
}

PilotStatus pilot_boot_guard_check(struct pilot_boot_guard_info *out)
{
    if (!out) return PILOT_STATUS_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));

    char path[64];
    if (!format_pilot_sd_path(path, sizeof(path), ".boot_guard"))
        return PILOT_STATUS_RANGE;

    char buf[512];
    size_t got = 0;
    int not_found = 0;
    pthread_mutex_lock(&g_pilot.log_lock);
    PilotStatus st = pilot_fsys_read_all(&g_pilot.fsys, path, buf,
                                         sizeof(buf) - 1u, &got, &not_found);
    pthread_mutex_unlock(&g_pilot.log_lock);

    if (not_found) {
        out->active = 0;
        out->crash_count = 0;
        return PILOT_STATUS_OK;
    }
    if (st != PILOT_STATUS_OK) {
        /* Fail-closed: .boot_guard exists or could not be read reliably -> Safe Mode */
        out->active = 1;
        out->crash_count = 1u;
        snprintf(out->offending_module, sizeof(out->offending_module),
                 "unreadable_boot_guard");
        return PILOT_STATUS_OK;
    }

    buf[got] = '\0';
    (void)pilot_boot_guard_parse(buf, got, out);
    return PILOT_STATUS_OK;
}

PilotStatus pilot_boot_guard_arm(const char *module_name,
                                 uint64_t package_hash,
                                 uint32_t crash_count)
{
    char path[64];
    if (!format_pilot_sd_path(path, sizeof(path), ".boot_guard"))
        return PILOT_STATUS_RANGE;

    const char *mod = (module_name && *module_name) ? module_name : "pre_dlopen";
    uint32_t cc = (crash_count >= 1u) ? crash_count : 1u;
    char body[256];
    int n = snprintf(body, sizeof(body),
                     "PILOT_BOOT_GUARD v1\n"
                     "state=ARMED\n"
                     "crash_count=%u\n"
                     "module=%s\n"
                     "package=%016llX\n",
                     cc, mod, (unsigned long long)package_hash);
    if (n <= 0 || (size_t)n >= sizeof(body))
        return PILOT_STATUS_RANGE;

    pthread_mutex_lock(&g_pilot.log_lock);
    PilotStatus st = pilot_fsys_overwrite_file(path, body, (size_t)n);
    pthread_mutex_unlock(&g_pilot.log_lock);
    return st;
}

PilotStatus pilot_boot_guard_clear(void)
{
    char path[64];
    if (!format_pilot_sd_path(path, sizeof(path), ".boot_guard"))
        return PILOT_STATUS_RANGE;

    pthread_mutex_lock(&g_pilot.log_lock);
    PilotStatus st = pilot_fsys_remove_file(path);
    if (st == PILOT_STATUS_UNSUPPORTED) {
        /* Fallback only if Fsys_Remove is unavailable: overwrite with CLEARED */
        static const char cleared[] =
            "PILOT_BOOT_GUARD v1\n"
            "state=CLEARED\n"
            "crash_count=0\n";
        st = pilot_fsys_overwrite_file(path, cleared, sizeof(cleared) - 1u);
    }
    pthread_mutex_unlock(&g_pilot.log_lock);

#ifdef PILOT_SAFEMODE_HOST_TEST
    if (st == PILOT_STATUS_OK)
        __atomic_add_fetch(&g_test_boot_guard_clears, 1, __ATOMIC_RELEASE);
#endif
    return st;
}

PilotStatus pilot_safe_mode_write_log(const char *reason,
                                      const char *offending_module,
                                      uint32_t crash_count,
                                      uint64_t package_hash)
{
    char path[64];
    if (!format_pilot_sd_path(path, sizeof(path), "safe_mode.log"))
        return PILOT_STATUS_RANGE;

    const char *why = (reason && *reason) ? reason : "unknown";
    const char *mod = (offending_module && *offending_module)
        ? offending_module : "unknown";
    char ts[32];
    int has_ts = (pilot_time_utc_impl(ts, sizeof(ts)) == PILOT_STATUS_OK);

    char body[640];
    int n = snprintf(body, sizeof(body),
                     "PILOT_SAFE_MODE=ACTIVE\n"
                     "model=%s\n"
                     "timestamp=%s\n"
                     "reason=%s\n"
                     "offending_module=%s\n"
                     "crash_count=%u\n"
                     "package=%016llX\n"
                     "action=ALL_SD_MODULES_SKIPPED_STOCK_SONY_BOOT\n"
                     "recovery=Remove offending module from /pilot/modules.json and delete /pilot/.boot_guard\n",
                     PILOT_MODEL_ID,
                     has_ts ? ts : "unavailable",
                     why,
                     mod,
                     crash_count,
                     (unsigned long long)package_hash);
    if (n <= 0 || (size_t)n >= sizeof(body))
        return PILOT_STATUS_RANGE;

    pthread_mutex_lock(&g_pilot.log_lock);
    PilotStatus st = pilot_fsys_overwrite_file(path, body, (size_t)n);
    pthread_mutex_unlock(&g_pilot.log_lock);
    return st;
}

void pilot_boot_guard_request_shutdown(void)
{
    __atomic_store_n(&g_pilot_shutting_down, 1, __ATOMIC_RELEASE);
}

int pilot_boot_guard_is_settle_pending(void)
{
    return __atomic_load_n(&g_settle_pending, __ATOMIC_ACQUIRE);
}

int pilot_boot_guard_get_hold_count(void)
{
    return __atomic_load_n(&g_boot_guard_hold_count, __ATOMIC_ACQUIRE);
}

__attribute__((visibility("default"), used))
void PILOT_BOOT_GUARD_HOLD_FN(const char *module_name)
{
    (void)module_name;
    __atomic_add_fetch(&g_boot_guard_hold_count, 1, __ATOMIC_ACQ_REL);
}

__attribute__((visibility("default"), used))
void PILOT_BOOT_GUARD_RELEASE_FN(const char *module_name)
{
    (void)module_name;
    int cur = __atomic_load_n(&g_boot_guard_hold_count, __ATOMIC_ACQUIRE);
    while (cur > 0) {
        if (__atomic_compare_exchange_n(&g_boot_guard_hold_count, &cur, cur - 1, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            break;
        }
    }
}

#ifndef _WIN32
struct pilot_settle_job {
    uint32_t settle_ms;
};

static void *pilot_boot_guard_settle_thread(void *opaque)
{
    struct pilot_settle_job *job = (struct pilot_settle_job *)opaque;
    uint32_t remaining = job ? job->settle_ms : PILOT_BOOT_GUARD_SETTLE_MS;
    free(job);

    uint32_t step_ms = (remaining < 500u) ? 10u : 250u;
    uint32_t max_hold_ms = __atomic_load_n(&g_boot_guard_max_hold_ms, __ATOMIC_ACQUIRE);
    uint32_t hold_waited_ms = 0u;

    /* Phase 1: Keep .boot_guard ARMED while any async module worker (e.g. project_a7cii_bridge
     * applying s01..s69 after wait_for_camera_ready) still holds a boot-guard reference! */
    while (__atomic_load_n(&g_boot_guard_hold_count, __ATOMIC_ACQUIRE) > 0) {
        if (__atomic_load_n(&g_pilot_shutting_down, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&g_settle_pending, 0, __ATOMIC_RELEASE);
            return 0;
        }
        if (hold_waited_ms >= max_hold_ms) {
            const char *tmsg = "Pilot boot_guard hold timeout; keeping .boot_guard armed\n";
            (void)pilot_log_append(tmsg, strlen(tmsg), 0);
            __atomic_store_n(&g_settle_pending, 0, __ATOMIC_RELEASE);
            return 0;
        }
        uint32_t rem_hold = max_hold_ms - hold_waited_ms;
        uint32_t slice = rem_hold < step_ms ? rem_hold : step_ms;
        struct timespec ts;
        ts.tv_sec = (time_t)(slice / 1000u);
        ts.tv_nsec = (long)(slice % 1000u) * 1000000L;
        while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {
            if (__atomic_load_n(&g_pilot_shutting_down, __ATOMIC_ACQUIRE)) {
                __atomic_store_n(&g_settle_pending, 0, __ATOMIC_RELEASE);
                return 0;
            }
        }
        hold_waited_ms += slice;
    }

    /* Phase 2: Full post-apply survival window (10s on camera) AFTER all async workers finish! */
    while (remaining > 0u) {
        if (__atomic_load_n(&g_pilot_shutting_down, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&g_settle_pending, 0, __ATOMIC_RELEASE);
            return 0;
        }
        uint32_t slice = remaining < step_ms ? remaining : step_ms;
        struct timespec ts;
        ts.tv_sec = (time_t)(slice / 1000u);
        ts.tv_nsec = (long)(slice % 1000u) * 1000000L;
        while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {
            if (__atomic_load_n(&g_pilot_shutting_down, __ATOMIC_ACQUIRE)) {
                __atomic_store_n(&g_settle_pending, 0, __ATOMIC_RELEASE);
                return 0;
            }
        }
        remaining -= slice;
    }

    if (!__atomic_load_n(&g_pilot_shutting_down, __ATOMIC_ACQUIRE)) {
        PilotStatus st = pilot_boot_guard_clear();
        const char *msg = (st == PILOT_STATUS_OK)
            ? "Pilot boot_guard cleared after clean 10s LiveView settle\n"
            : "Pilot boot_guard clear failed after settle\n";
        (void)pilot_log_append(msg, strlen(msg), 0);
    }

    __atomic_store_n(&g_settle_pending, 0, __ATOMIC_RELEASE);
    return 0;
}

void pilot_boot_guard_start_settle(uint32_t settle_ms)
{
    if (__atomic_load_n(&g_pilot_shutting_down, __ATOMIC_ACQUIRE))
        return;
    int expected = 0;
    if (!__atomic_compare_exchange_n(&g_settle_pending, &expected, 1, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return;

    struct pilot_settle_job *job = malloc(sizeof(*job));
    if (!job) {
        __atomic_store_n(&g_settle_pending, 0, __ATOMIC_RELEASE);
        return;
    }
    job->settle_ms = settle_ms ? settle_ms : PILOT_BOOT_GUARD_SETTLE_MS;

    pthread_t th;
    if (pthread_create(&th, 0, pilot_boot_guard_settle_thread, job) == 0) {
        (void)pthread_detach(th);
        return;
    }
    free(job);
    __atomic_store_n(&g_settle_pending, 0, __ATOMIC_RELEASE);
}
#else
void pilot_boot_guard_start_settle(uint32_t settle_ms)
{
    (void)settle_ms;
}
#endif

/* ============================================================================
 * Fail-Safe 3B: Read-Only Lock-Free Physical Safe-Mode Key Hold Detector
 *               (Ver. 2.01 Sony ILCE-7CM2 libObj.so InfraInput tables)
 * ============================================================================ */
static int ptr_is_safe_ro(uintptr_t p, size_t span)
{
    if (p < (uintptr_t)0x10000u) return 0;
    if ((p & 3u) != 0u) return 0;
    if (p > UINTPTR_MAX - span) return 0;
#if UINTPTR_MAX > 0xffffffffULL
    /* Canonical 48-bit Linux AArch64 user-space VA check */
    if ((uint64_t)p >= 0x0000800000000000ULL) return 0;
#endif
    return 1;
}

static int infra_status_valid(uint32_t status)
{
    /* Proven Ver. 2.01 predicate (appFw 0x01795fcc / libObj 0x000ce924) */
    return ((status + 0x80000004u) > 3u) ? 1 : 0;
}

static int infra_lookup_ro(uintptr_t cfg_tbl,
                           uint32_t n_keys,
                           uintptr_t cache_tbl,
                           uint32_t key_code,
                           uint32_t *status_out)
{
    int32_t lo = 0;
    int32_t hi = (int32_t)n_keys - 1;
    while (lo <= hi) {
        int32_t mid = lo + ((hi - lo) >> 1);
        const volatile uint32_t *kc_ptr =
            (const volatile uint32_t *)(cfg_tbl + (uintptr_t)(uint32_t)mid * 0x30u + 0x08u);
        uint32_t kc = *kc_ptr;
        if (kc == key_code) {
            const volatile uint32_t *st_ptr =
                (const volatile uint32_t *)(cache_tbl + (uintptr_t)(uint32_t)mid * 0x2Cu + 0x08u);
            if (status_out) *status_out = *st_ptr;
            return 1;
        }
        if (kc < key_code) lo = mid + 1;
        else hi = mid - 1;
    }
    return 0;
}

int pilot_safemode_eval_infra_tables(uintptr_t cfg_tbl,
                                     uint32_t n_keys,
                                     uintptr_t cache_tbl,
                                     char *key_name_out,
                                     size_t key_name_cap)
{
    if (key_name_out && key_name_cap) key_name_out[0] = '\0';
    if (n_keys == 0u || n_keys > 2048u) return 0;
    if (!ptr_is_safe_ro(cfg_tbl, (size_t)n_keys * 0x30u)) return 0;
    if (!ptr_is_safe_ro(cache_tbl, (size_t)n_keys * 0x2Cu)) return 0;

    static const struct {
        uint32_t code;
        const char *name;
    } escape_keys[3] = {
        { PILOT_PHY_KEY_TACT_DELETE,  "TRASH/C2" },
        { PILOT_PHY_KEY_TACT_CUSTOM2, "C2"       },
        { PILOT_PHY_KEY_TACT_PLAY,    "PLAY"     },
    };

    for (size_t i = 0; i < 3u; ++i) {
        uint32_t st = 0;
        if (infra_lookup_ro(cfg_tbl, n_keys, cache_tbl, escape_keys[i].code, &st)) {
            if (infra_status_valid(st) && st == 1u) {
                if (key_name_out && key_name_cap)
                    snprintf(key_name_out, key_name_cap, "%s", escape_keys[i].name);
                return 1;
            }
        }
    }
    return 0;
}

#if defined(__linux__) && !defined(HOST_TEST) && !defined(PILOT_SAFEMODE_HOST_TEST)
struct libobj_probe_ctx {
    uintptr_t base;
    int has_code;
    int has_data;
};

static int libobj_phdr_cb(struct dl_phdr_info *info, size_t size, void *opaque)
{
    (void)size;
    struct libobj_probe_ctx *ctx = (struct libobj_probe_ctx *)opaque;
    if (!info->dlpi_name || !strstr(info->dlpi_name, "libObj.so"))
        return 0;

    uintptr_t base = (uintptr_t)info->dlpi_addr;
    int ok_getinst = 0, ok_findidx = 0, ok_getcache = 0, ok_instptr = 0;
    for (ElfW(Half) i = 0; i < info->dlpi_phnum; ++i) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_R)) continue;
        uint64_t lo = (uint64_t)ph->p_vaddr;
        uint64_t hi = lo + (uint64_t)ph->p_memsz;
        if (hi < lo) continue;
        if (PILOT_LIBOBJ_INFRA_GETINST >= lo && PILOT_LIBOBJ_INFRA_GETINST + 32u <= hi)
            ok_getinst = 1;
        if (PILOT_LIBOBJ_INFRA_FINDIDX >= lo && PILOT_LIBOBJ_INFRA_FINDIDX + 32u <= hi)
            ok_findidx = 1;
        if (PILOT_LIBOBJ_INFRA_GETCACHE >= lo && PILOT_LIBOBJ_INFRA_GETCACHE + 32u <= hi)
            ok_getcache = 1;
        if (PILOT_LIBOBJ_INFRA_INST_PTR >= lo && PILOT_LIBOBJ_INFRA_INST_PTR + 8u <= hi)
            ok_instptr = 1;
    }
    if (ok_getinst && ok_findidx && ok_getcache && ok_instptr) {
        ctx->base = base;
        ctx->has_code = 1;
        ctx->has_data = 1;
        return 1;
    }
    return 0;
}

static int libobj_prologue_ok(uintptr_t base, uint32_t off, const uint32_t exp[8])
{
    const volatile uint32_t *p = (const volatile uint32_t *)(base + (uintptr_t)off);
    for (size_t i = 0; i < 8u; ++i) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static int sample_hw_safe_key_once(char *key_name_out, size_t key_name_cap)
{
    /* Exact Ver. 2.01 Sony ILCE-7CM2 libObj.so prologues */
    static const uint32_t g_getinst[8] = {
        0xa9bd7bfdu, 0x910003fdu, 0xa90153f3u, 0xd00010f3u,
        0xf90013f5u, 0xd00010f4u, 0xf9437e60u, 0xb5000160u
    };
    static const uint32_t g_findidx[8] = {
        0xf9401004u, 0xb4000204u, 0xb9402c02u, 0x52800003u,
        0x52800045u, 0x52800606u, 0x51000442u, 0x0b020060u
    };
    static const uint32_t g_getcache[8] = {
        0xa9be7bfdu, 0x910003fdu, 0xa90153f3u, 0xaa0003f4u,
        0xaa0203f3u, 0x97ffffe6u, 0x37f801a0u, 0x52800582u
    };

    struct libobj_probe_ctx ctx;
    memset(&ctx, 0, sizeof(ctx));
    (void)dl_iterate_phdr(libobj_phdr_cb, &ctx);
    if (!ctx.has_code || !ctx.has_data || !ptr_is_safe_ro(ctx.base, 0x1000u))
        return 0;

    if (!libobj_prologue_ok(ctx.base, PILOT_LIBOBJ_INFRA_GETINST, g_getinst) ||
        !libobj_prologue_ok(ctx.base, PILOT_LIBOBJ_INFRA_FINDIDX, g_findidx) ||
        !libobj_prologue_ok(ctx.base, PILOT_LIBOBJ_INFRA_GETCACHE, g_getcache))
        return 0;

    uintptr_t inst = (uintptr_t)(*(const volatile uint64_t *)(ctx.base + PILOT_LIBOBJ_INFRA_INST_PTR));
    if (!ptr_is_safe_ro(inst, 0x40u) || ((inst & 7u) != 0u))
        return 0;

    uintptr_t cfg_tbl   = (uintptr_t)(*(const volatile uint64_t *)(inst + 0x20u));
    uint32_t  n_keys    = *(const volatile uint32_t *)(inst + 0x2Cu);
    uintptr_t cache_tbl = (uintptr_t)(*(const volatile uint64_t *)(inst + 0x38u));
    return pilot_safemode_eval_infra_tables(cfg_tbl, n_keys, cache_tbl,
                                            key_name_out, key_name_cap);
}
#endif

int pilot_safemode_check_hw_keys(char *key_name_out, size_t key_name_cap)
{
    if (key_name_out && key_name_cap) key_name_out[0] = '\0';
#ifdef PILOT_SAFEMODE_HOST_TEST
    if (g_test_hw_key && *g_test_hw_key) {
        if (key_name_out && key_name_cap)
            snprintf(key_name_out, key_name_cap, "%s", g_test_hw_key);
        return 1;
    }
    return 0;
#elif defined(__linux__) && !defined(HOST_TEST)
    char k1[24] = {0}, k2[24] = {0};
    if (!sample_hw_safe_key_once(k1, sizeof(k1)))
        return 0;
    /* 30 ms debounce confirmation so transient boot noise never false-triggers */
    const struct timespec debounce = {0, 30000000l};
    (void)nanosleep(&debounce, 0);
    if (!sample_hw_safe_key_once(k2, sizeof(k2)))
        return 0;
    if (key_name_out && key_name_cap)
        snprintf(key_name_out, key_name_cap, "%s", k2[0] ? k2 : k1);
    return 1;
#else
    return 0;
#endif
}
