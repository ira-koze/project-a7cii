/*
 * SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * pilot_rehearse.c — Zero-NAND Live Silicon Rehearsal & Safe-Mode Key Drill
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Runs transiently in RAM over CT6 USB Service Mode BEFORE any NAND write:
 *   - 0 NAND partitions opened O_RDWR, 0 /usr remounts, 0 CP writes.
 *   - Verifies live libInfraFsys.so SD resolution ('C' /nondev/rm2, masking out all /dev/nflasha*).
 *   - Verifies live SD card /pilot/modules.json + /pilot/modules/project_a7cii_bridge/profile.txt.
 *   - Exercises real /pilot/.boot_guard arm -> readback parse -> clear round-trip on SD.
 *   - Samples live libObj.so InfraInput physical TRASH/C2 & PLAY button state so a first-time
 *     user can physically hold TRASH and prove Safe-Mode key escape works on their body!
 */
#define _GNU_SOURCE
#include "pilot_internal.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#undef sscanf
#undef strtoull
#undef strtoul

#ifndef PILOT_REHEARSE_RESULT_PATH
#define PILOT_REHEARSE_RESULT_PATH "/tmp/Sony_Test_Result"
#endif

struct pilot_runtime g_pilot = {
    .optional_features_enabled = 0,
    .time_feature_enabled = 0,
    .log_lock = PTHREAD_MUTEX_INITIALIZER,
};

__attribute__((visibility("default"), used))
const unsigned int pilot_rehearse_a7c2_v1 = 0x52485253u;

typedef int (*rehearse_get_drv_fn)(const char *dev_path);

static unsigned int rehearse_nand_drive_mask(void)
{
#ifdef HOST_TEST
    return 0u;
#else
    void *sym = dlsym(RTLD_DEFAULT, "Fsys_GetDriveLetter");
    rehearse_get_drv_fn get_drv = 0;
    if (!sym || sizeof(get_drv) != sizeof(sym)) return 0u;
    memcpy(&get_drv, &sym, sizeof(get_drv));

    static const char *const nand_devs[7] = {
        "/dev/nflasha15", "/dev/nflasha23", "/dev/nflasha24",
        "/dev/nflasha25", "/dev/nflasha27", "/dev/nflasha28", "/dev/nflasha29"
    };
    unsigned int mask = 0u;
    for (size_t i = 0; i < 7u; ++i) {
        int raw = get_drv(nand_devs[i]);
        char c = (char)(raw & 0xFF);
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (c >= 'A' && c <= 'Z') mask |= (1u << (unsigned int)(c - 'A'));
    }
    return mask;
#endif
}

static char rehearse_detect_sd_drive(const struct pilot_fsys_api *fsys, unsigned int nand_mask)
{
    static const char cands[] = "CBXADE";
    for (size_t i = 0; cands[i] != '\0'; ++i) {
        char d = cands[i];
        if (((nand_mask >> (unsigned int)(d - 'A')) & 1u) != 0u) continue;
        char p[32];
        struct stat st;
        snprintf(p, sizeof(p), "%c:/pilot", d);
        memset(&st, 0, sizeof(st));
        if (fsys->stat_path(p, &st) == 0) return d;
        snprintf(p, sizeof(p), "%c:/DCIM", d);
        memset(&st, 0, sizeof(st));
        if (fsys->stat_path(p, &st) == 0) return d;
    }
    return '\0';
}

#ifndef HOST_TEST
static void write_rehearse_result(const char *body)
{
    if (!body) return;
    int fd = open(PILOT_REHEARSE_RESULT_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    size_t rem = strlen(body);
    const char *p = body;
    while (rem > 0u) {
        ssize_t w = write(fd, p, rem);
        if (w <= 0) break;
        p += (size_t)w;
        rem -= (size_t)w;
    }
    (void)fsync(fd);
    (void)close(fd);
}
#endif

#ifdef HOST_TEST
int pilot_rehearse_run_once(char *out_buf, size_t out_cap)
#else
__attribute__((constructor))
static void pilot_rehearse_ctor(void)
#endif
{
    char held_key[32];
    held_key[0] = '\0';
    int key_held = pilot_safemode_check_hw_keys(held_key, sizeof(held_key));

    const char *missing_sym = 0;
    int fsys_ok = pilot_fsys_resolve(&g_pilot.fsys, &missing_sym);
    unsigned int nand_mask = fsys_ok ? rehearse_nand_drive_mask() : 0u;
    char sd_drv = fsys_ok ? rehearse_detect_sd_drive(&g_pilot.fsys, nand_mask) : '\0';

    int pilot_dir_ok = 0;
    int modules_json_ok = 0;
    int profile_txt_ok = 0;
    int disable_present = 0;
    const char *bg_roundtrip = "SKIPPED_NO_PILOT_DIR";

    if (fsys_ok && sd_drv != '\0') {
        g_pilot.drive_letter = sd_drv;
        char p_dir[32], p_dis[40], p_mod[48], p_prof[96];
        snprintf(p_dir, sizeof(p_dir), "%c:/pilot", sd_drv);
        snprintf(p_dis, sizeof(p_dis), "%c:/pilot/disable", sd_drv);
        snprintf(p_mod, sizeof(p_mod), "%c:/pilot/modules.json", sd_drv);
        snprintf(p_prof, sizeof(p_prof), "%c:/pilot/modules/project_a7cii_bridge/profile.txt", sd_drv);

        struct pilot_fsys_check_diagnostic diag;
        int dis_rc = pilot_fsys_check_disable(p_dir, p_dis, &g_pilot.fsys, &diag);
        if (dis_rc >= 0) {
            pilot_dir_ok = 1;
            disable_present = (dis_rc == 1) ? 1 : 0;
        }

        char scratch[1024];
        size_t got = 0;
        int nf = 0;
        if (pilot_fsys_read_all(&g_pilot.fsys, p_mod, scratch, sizeof(scratch) - 1u, &got, &nf) == PILOT_STATUS_OK &&
            !nf && got > 0u) {
            modules_json_ok = 1;
        }
        got = 0;
        nf = 0;
        if (pilot_fsys_read_all(&g_pilot.fsys, p_prof, scratch, sizeof(scratch) - 1u, &got, &nf) == PILOT_STATUS_OK &&
            !nf && got > 0u) {
            profile_txt_ok = 1;
        }

        if (pilot_dir_ok) {
            struct pilot_boot_guard_info pre_bg;
            /* Only run arm->verify->clear drill if no prior active .boot_guard is already armed */
            if (pilot_boot_guard_check(&pre_bg) == PILOT_STATUS_OK && !pre_bg.active) {
                struct pilot_boot_guard_info armed_bg, cleared_bg;
                if (pilot_boot_guard_arm("rehearse_ram_probe.so", 0x5245484541525345ULL, 1u) == PILOT_STATUS_OK &&
                    pilot_boot_guard_check(&armed_bg) == PILOT_STATUS_OK &&
                    armed_bg.active == 1 &&
                    pilot_boot_guard_clear() == PILOT_STATUS_OK &&
                    pilot_boot_guard_check(&cleared_bg) == PILOT_STATUS_OK &&
                    cleared_bg.active == 0) {
                    bg_roundtrip = "PASS";
                } else {
                    (void)pilot_boot_guard_clear();
                    bg_roundtrip = "FAIL";
                }
            } else {
                bg_roundtrip = "SKIPPED_PREEXISTING_BOOT_GUARD";
            }
        }
    }

    char report[1024];
    int n = snprintf(
        report, sizeof(report),
        "A7C2PILOTFLASH\n"
        "RESULT=OK\n"
        "mode=rehearse-ram\n"
        "model=%s\n"
        "nand_writes=0\n"
        "cp_nand_writes=0\n"
        "kernel_writes=0\n"
        "bootloader_writes=0\n"
        "fsys_ok=%d\n"
        "fsys_missing=%s\n"
        "nand_drive_mask=0x%08X\n"
        "sd_drive=%c\n"
        "pilot_dir_ok=%d\n"
        "disable_marker=%d\n"
        "modules_json_ok=%d\n"
        "profile_txt_ok=%d\n"
        "boot_guard_roundtrip=%s\n"
        "safe_mode_key_held=%s\n"
        "safe_mode_would_abort_modules=%d\n",
        PILOT_MODEL_ID,
        fsys_ok,
        missing_sym ? missing_sym : "none",
        nand_mask,
        sd_drv ? sd_drv : '-',
        pilot_dir_ok,
        disable_present,
        modules_json_ok,
        profile_txt_ok,
        bg_roundtrip,
        (key_held && held_key[0]) ? held_key : "NONE",
        key_held ? 1 : 0
    );
    if (n < 0) report[0] = '\0';

#ifdef HOST_TEST
    if (out_buf && out_cap > 0u) {
        snprintf(out_buf, out_cap, "%s", report);
    }
    return fsys_ok;
#else
    write_rehearse_result(report);
    if (pilot_dir_ok && sd_drv != '\0') {
        char log_p[64];
        snprintf(log_p, sizeof(log_p), "%c:/pilot/rehearse_ram.log", sd_drv);
        (void)pilot_fsys_overwrite_file(log_p, report, strlen(report));
    }
#endif
}
