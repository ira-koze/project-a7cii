/*
 * test_fsys_sd_common.c — Comprehensive Unit Test for tools/src/fsys_sd_common.h
 * Wave 45 (v45.0): Zero-NAND 3-Tier Ver. 2.01 SD Card Resolver & GOT-Guarded PLT Fallback
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "fsys_sd_common.h"

static int g_checks = 0;
static int g_fails  = 0;

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "  [FAIL] line %d: %s\n", __LINE__, (msg)); \
        g_fails++; \
    } \
} while (0)

/* ---- Mock Fsys State ---- */
struct dev_map_entry {
    const char *dev;
    int         drv;
};

static struct dev_map_entry g_dev_map[32];
static uint32_t g_dev_map_cnt   = 0u;
static fsys_u32 g_mount_mask    = 0u;
static uint32_t g_getdrv_calls  = 0u;
static uint32_t g_nflash_queries = 0u;
static uint32_t g_ff_calls      = 0u;
static fsys_u32 g_ff_probed_mask = 0u;
static fsys_u32 g_dcim_dir_mask  = 0u; /* drives where X:/DCIM returns 0 + attr 0x10 */
static fsys_u32 g_dcim_glob_mask = 0u; /* drives where X:/DCIM/<any> returns 0 */

static void mock_reset(void) {
    memset(g_dev_map, 0, sizeof(g_dev_map));
    g_dev_map_cnt    = 0u;
    g_mount_mask     = 0u;
    g_getdrv_calls   = 0u;
    g_nflash_queries = 0u;
    g_ff_calls       = 0u;
    g_ff_probed_mask = 0u;
    g_dcim_dir_mask  = 0u;
    g_dcim_glob_mask = 0u;
}

static void mock_map_dev(const char *dev, char drv) {
    if (g_dev_map_cnt < 32u) {
        g_dev_map[g_dev_map_cnt].dev = dev;
        g_dev_map[g_dev_map_cnt].drv = (int)(unsigned char)drv;
        g_dev_map_cnt++;
    }
}

static int mock_get_drv(const char *dev) {
    g_getdrv_calls++;
    if (dev && strncmp(dev, "/dev/nflash", 11) == 0) {
        g_nflash_queries++;
    }
    for (uint32_t i = 0u; i < g_dev_map_cnt; ++i) {
        if (g_dev_map[i].dev && dev && strcmp(g_dev_map[i].dev, dev) == 0) {
            return g_dev_map[i].drv;
        }
    }
    return -1;
}

static fsys_u32 mock_get_mnt(void) {
    return g_mount_mask;
}

static int mock_find_first(const char *pattern, fsys_u8 attr, void *find_ctx) {
    (void)attr;
    g_ff_calls++;
    if (!pattern || !find_ctx) return -1;
    char d = pattern[0];
    if (d >= 'A' && d <= 'Z') {
        g_ff_probed_mask |= (1u << (uint32_t)(d - 'A'));
    } else {
        return -1;
    }
    /* Real Ver. 2.01 libInfraFsys.so Fsys_FindFirst @ 0x336d8 clears 0xC28 B (3,112 B)! */
    memset(find_ctx, 0, 0xC28u);
    fsys_u8 *ctx = (fsys_u8 *)find_ctx;
    char exp_dir[12];
    snprintf(exp_dir, sizeof(exp_dir), "%c:/DCIM", d);
    if (strcmp(pattern, exp_dir) == 0) {
        if (((g_dcim_dir_mask >> (uint32_t)(d - 'A')) & 1u) != 0u) {
            ctx[0x26u] = 0x10u; /* PrFILE2 ATTR_DIRECTORY */
            return 0;
        }
        return -1;
    }
    char exp_glob[12];
    snprintf(exp_glob, sizeof(exp_glob), "%c:/DCIM/*", d);
    if (strcmp(pattern, exp_glob) == 0) {
        if (((g_dcim_glob_mask >> (uint32_t)(d - 'A')) & 1u) != 0u) {
            ctx[0x26u] = 0x20u;
            return 0;
        }
        return -1;
    }
    return -1;
}

static void populate_slot(fsys_u8 *slots_3x70, uint32_t slot_idx,
                          const char *dev, char drv, uint32_t mtype, uint32_t st28) {
    fsys_u8 *ent = slots_3x70 + slot_idx * 0x70u;
    memset(ent, 0, 0x70u);
    if (dev) {
        size_t n = strlen(dev);
        if (n > 20u) n = 20u;
        memcpy(ent + 4u, dev, n);
    }
    ent[0x19u] = (fsys_u8)drv;
    ent[0x1cu] = (fsys_u8)(mtype & 0xFFu);
    ent[0x1du] = (fsys_u8)((mtype >> 8u) & 0xFFu);
    ent[0x1eu] = (fsys_u8)((mtype >> 16u) & 0xFFu);
    ent[0x1fu] = (fsys_u8)((mtype >> 24u) & 0xFFu);
    ent[0x28u] = (fsys_u8)(st28 & 0xFFu);
    ent[0x29u] = (fsys_u8)((st28 >> 8u) & 0xFFu);
    ent[0x2au] = (fsys_u8)((st28 >> 16u) & 0xFFu);
    ent[0x2bu] = (fsys_u8)((st28 >> 24u) & 0xFFu);
}

/* ---- Test 1: Tier 1 exec_mount media_slots ---- */
static void test_tier1_media_slots(void) {
    fsys_u8 slots[3u * 0x70u];

    /* 1A: Canonical Ver. 2.01 /nondev/rm2 -> 'C' (mtype=3 SD) */
    mock_reset();
    memset(slots, 0, sizeof(slots));
    populate_slot(slots, 0u, "/nondev/rm2", 'C', 3u, 1u);
    g_mount_mask = (1u << ('A' - 'A')) | (1u << ('C' - 'A'));
    char drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, mock_get_mnt, slots, mock_find_first);
    CHECK(drv == 'C', "Tier 1: /nondev/rm2 mtype=3 resolves to 'C'");
    CHECK(g_getdrv_calls == 0u, "Tier 1 hit skips Tier 2/3 Fsys_GetDriveLetter calls");
    CHECK(g_nflash_queries == 0u, "Tier 1 makes 0 NAND queries");

    /* 1B: Lowercase drive letter normalization + CFexpress mtype=9 in slot 1 */
    mock_reset();
    memset(slots, 0, sizeof(slots));
    populate_slot(slots, 1u, "/nondev/rm2", 'c', 9u, 1u);
    g_mount_mask = (1u << ('C' - 'A'));
    drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, mock_get_mnt, slots, mock_find_first);
    CHECK(drv == 'C', "Tier 1: lowercase 'c' + mtype=9 in slot 1 resolves to 'C'");

    /* 1C: STRICT NAND REJECTION in media_slots (/dev/nflasha15, /setting, /log) */
    mock_reset();
    memset(slots, 0, sizeof(slots));
    populate_slot(slots, 0u, "/dev/nflasha15", 'A', 3u, 1u);
    populate_slot(slots, 1u, "/setting/user",  'B', 3u, 1u);
    populate_slot(slots, 2u, "/log/crash",     'D', 3u, 1u);
    g_mount_mask = (1u << ('A' - 'A')) | (1u << ('B' - 'A')) | (1u << ('D' - 'A'));
    mock_map_dev("/dev/nflasha15", 'A');
    mock_map_dev("/dev/nflasha23", 'B');
    mock_map_dev("/dev/nflasha24", 'D');
    g_dcim_dir_mask = g_mount_mask; /* Even if NAND falsely had DCIM, it MUST be rejected! */
    drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, mock_get_mnt, slots, mock_find_first);
    CHECK(drv == '\0', "Tier 1: /dev/nflasha15, /setting, /log strictly rejected");
    CHECK(g_ff_probed_mask == 0u, "Tier 1/3: 0 DCIM probes issued against NAND drives");

    /* 1D: NAND in slot 0 + valid SD /nondev/rm2 in slot 2 -> skips NAND, picks 'C' */
    mock_reset();
    memset(slots, 0, sizeof(slots));
    populate_slot(slots, 0u, "/dev/nflasha15", 'A', 3u, 1u);
    populate_slot(slots, 2u, "/nondev/rm2",    'C', 3u, 1u);
    g_mount_mask = (1u << ('A' - 'A')) | (1u << ('C' - 'A'));
    drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, mock_get_mnt, slots, mock_find_first);
    CHECK(drv == 'C', "Tier 1: skips slot 0 /dev/nflasha15 and resolves slot 2 /nondev/rm2 'C'");

    /* 1E: Stale slot drive letter unmounted in non-zero mount_mask falls through to Tier 2 */
    mock_reset();
    memset(slots, 0, sizeof(slots));
    populate_slot(slots, 0u, "/nondev/rm2", 'C', 3u, 1u);
    g_mount_mask = (1u << ('E' - 'A')); /* 'C' unmounted, 'E' mounted */
    mock_map_dev("/dev/mmcaa", 'E');
    drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, mock_get_mnt, slots, mock_find_first);
    CHECK(drv == 'E', "Tier 1 stale slot letter rejected by mount_mask, Tier 2 resolves 'E'");
}

/* ---- Test 2: Tier 2 Fsys_GetDriveLetter & Transient mask == 0 Resilience ---- */
static void test_tier2_get_drive_letter(void) {
    /* 2A: /nondev/rm2 via Fsys_GetDriveLetter when media_slots is NULL */
    mock_reset();
    g_mount_mask = (1u << ('C' - 'A'));
    mock_map_dev("/nondev/rm2", 'C');
    char drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, mock_get_mnt, NULL, mock_find_first);
    CHECK(drv == 'C', "Tier 2: /nondev/rm2 resolves to 'C'");
    CHECK(g_nflash_queries == 0u, "Tier 2: 0 /dev/nflash* queries");

    /* 2B: Transient mask == 0 resilience via chk_mask == 0 (/dev/mmcaa -> 'C') */
    mock_reset();
    g_mount_mask = 0u; /* Transient 0 mask right after card mount */
    mock_map_dev("/dev/mmcaa", 'C');
    drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, mock_get_mnt, NULL, mock_find_first);
    CHECK(drv == 'C', "Tier 2: mask == 0 transient mount mask still resolves /dev/mmcaa -> 'C' via chk_mask");
    CHECK(g_nflash_queries == 0u, "Tier 2 (mask==0): 0 /dev/nflash* queries");

    /* 2C: get_mnt == NULL resilience */
    mock_reset();
    mock_map_dev("/dev/mmcaa", 'c');
    drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, NULL, NULL, mock_find_first);
    CHECK(drv == 'C', "Tier 2: get_mnt == NULL resolves /dev/mmcaa -> 'C'");

    /* 2D: Last removable suffix in libInfraFsys.so m_deviceFileInfo (/dev/nvme2n1) */
    mock_reset();
    g_mount_mask = (1u << ('M' - 'A'));
    mock_map_dev("/dev/nvme2n1", 'M');
    drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, mock_get_mnt, NULL, mock_find_first);
    CHECK(drv == 'M', "Tier 2: tail entry /dev/nvme2n1 resolves to 'M'");
    CHECK(g_nflash_queries == 0u, "Tier 2 full scan makes 0 /dev/nflash* queries");

    /* 2E: Non-zero mask with only NAND 'A' mounted rejects stale unmounted /dev/mmcaa -> 'C' */
    mock_reset();
    g_mount_mask = (1u << ('A' - 'A'));
    mock_map_dev("/dev/nflasha15", 'A');
    mock_map_dev("/dev/mmcaa", 'C'); /* stale letter not in g_mount_mask */
    g_dcim_dir_mask = (1u << ('A' - 'A'));
    drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, mock_get_mnt, NULL, mock_find_first);
    CHECK(drv == '\0', "Tier 2/3: stale unmounted 'C' rejected when mask only has NAND 'A'");
    CHECK(g_ff_probed_mask == 0u, "Tier 3: NAND 'A' masked out before probe_dcim");
}

/* ---- Test 3: Tier 3 (mask & ~nand_mask) + Mandatory X:/DCIM Verification ---- */
static void test_tier3_zero_nand_dcim_fallback(void) {
    static const char *const k_all_7_nand[7] = {
        "/dev/nflasha15",
        "/dev/nflasha23",
        "/dev/nflasha24",
        "/dev/nflasha25",
        "/dev/nflasha27",
        "/dev/nflasha28",
        "/dev/nflasha29",
    };
    static const char k_nand_drvs[7] = { 'A', 'B', 'D', 'F', 'G', 'H', 'I' };

    /* 3A: All 7 NAND partitions mounted (even with fake X:/DCIM bits set!) -> 100% rejected, 0 probes */
    mock_reset();
    for (int i = 0; i < 7; ++i) {
        mock_map_dev(k_all_7_nand[i], k_nand_drvs[i]);
        fsys_u32 bit = (1u << (uint32_t)(k_nand_drvs[i] - 'A'));
        g_mount_mask    |= bit;
        g_dcim_dir_mask |= bit;
    }
    char drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, mock_get_mnt, NULL, mock_find_first);
    CHECK(drv == '\0', "Tier 3: all 7 NAND drives (15,23,24,25,27,28,29) rejected -> '\\0'");
    CHECK(g_nflash_queries == 7u, "Tier 3: queried all 7 NAND partitions to build nand_mask");
    CHECK(g_ff_calls == 0u && g_ff_probed_mask == 0u,
          "Tier 3: 0 FindFirst probes ever issued on any of the 7 NAND drives");

    /* 3B: All 7 NAND drives + unlisted removable drive 'K' WITHOUT K:/DCIM -> rejected */
    g_mount_mask |= (1u << ('K' - 'A'));
    g_ff_calls = 0u;
    g_ff_probed_mask = 0u;
    drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, mock_get_mnt, NULL, mock_find_first);
    CHECK(drv == '\0', "Tier 3: unlisted drive 'K' without K:/DCIM rejected -> '\\0'");
    CHECK(g_ff_probed_mask == (1u << ('K' - 'A')),
          "Tier 3: ONLY non-NAND drive 'K' was probed for X:/DCIM");

    /* 3C: Unlisted removable drive 'K' WITH K:/DCIM directory attribute (0x10) -> 'K' */
    g_dcim_dir_mask |= (1u << ('K' - 'A'));
    g_ff_calls = 0u;
    g_ff_probed_mask = 0u;
    drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, mock_get_mnt, NULL, mock_find_first);
    CHECK(drv == 'K', "Tier 3: non-NAND drive 'K' with verified K:/DCIM resolves to 'K'");
    CHECK(g_ff_probed_mask == (1u << ('K' - 'A')),
          "Tier 3: 0 NAND drives touched while resolving 'K'");

    /* 3D: Unlisted removable drive 'L' where X:/DCIM root entry fails but X:/DCIM/<any> succeeds */
    g_mount_mask &= ~(1u << ('K' - 'A'));
    g_mount_mask |=  (1u << ('L' - 'A'));
    g_dcim_glob_mask |= (1u << ('L' - 'A'));
    g_ff_calls = 0u;
    g_ff_probed_mask = 0u;
    drv = fsys_resolve_sd_drive_v45_ff(mock_get_drv, mock_get_mnt, NULL, mock_find_first);
    CHECK(drv == 'L', "Tier 3: non-NAND drive 'L' with verified L:/DCIM/* resolves to 'L'");
}

/* ---- Test 4: Helpers & GOT-Verified PLT Fallback ---- */
static void test_helpers_and_plt_fallback(void) {
    CHECK(fsys_cmn_is_forbidden_nand_dev("/dev/nflasha15") == 1, "forbids /dev/nflasha15");
    CHECK(fsys_cmn_is_forbidden_nand_dev("/dev/nflashb1") == 1, "forbids /dev/nflashb1");
    CHECK(fsys_cmn_is_forbidden_nand_dev("/setting/foo") == 1, "forbids /setting/foo");
    CHECK(fsys_cmn_is_forbidden_nand_dev("/log/bar") == 1, "forbids /log/bar");
    CHECK(fsys_cmn_is_forbidden_nand_dev("/nondev/rm2") == 0, "allows /nondev/rm2");
    CHECK(fsys_cmn_is_forbidden_nand_dev("/dev/mmcaa") == 0, "allows /dev/mmcaa");
    CHECK(fsys_cmn_is_forbidden_nand_dev(NULL) == 0, "handles NULL safely");

    char pbuf[64];
    fsys_u32 n = fsys_cmn_build_path(pbuf, sizeof(pbuf), 'C', "/DCIM/106AUDIO", "TONE0001.WAV");
    CHECK(n == strlen("C:/DCIM/106AUDIO/TONE0001.WAV") &&
          strcmp(pbuf, "C:/DCIM/106AUDIO/TONE0001.WAV") == 0,
          "fsys_cmn_build_path builds C:/DCIM/106AUDIO/TONE0001.WAV");

    n = fsys_cmn_build_path(pbuf, sizeof(pbuf), 'C', "DCIM/106AUDIO", NULL);
    CHECK(strcmp(pbuf, "C:/DCIM/106AUDIO") == 0 && n == 16u,
          "fsys_cmn_build_path normalizes missing leading slash");

    n = fsys_cmn_build_path(pbuf, 3u, 'C', "/DCIM", "A.WAV");
    CHECK(n == 0u && pbuf[0] == '\0', "fsys_cmn_build_path rejects tiny buffer < 4 B");

    n = fsys_cmn_build_path(pbuf, sizeof(pbuf), '\0', "/DCIM", "A.WAV");
    CHECK(n == 0u && pbuf[0] == '\0', "fsys_cmn_build_path rejects invalid drive letter");

#ifdef HOST_TEST
    void *fn = fsys_cmn_plt_fallback(0x100000ULL, 1, FSYS_V201_PLT_OPEN, FSYS_V201_GOT_OPEN);
    CHECK(fn == NULL, "HOST_TEST fsys_cmn_plt_fallback safely returns NULL");
#else
    /* On LP64 target (e.g. aarch64-linux-gnu-gcc under QEMU), test live PLT/GOT verification! */
    uint8_t fake_img[0x200];
    memset(fake_img, 0, sizeof(fake_img));
    fsys_u64 base = (fsys_u64)(uintptr_t)fake_img;
    const fsys_u64 plt_off = 0x40ULL;
    const fsys_u64 got_off = 0x100ULL;
    fsys_u32 *plt = (fsys_u32 *)(void *)(fake_img + plt_off);
    fsys_u64 *got = (fsys_u64 *)(void *)(fake_img + got_off);

    plt[0] = 0x90022B30u;
    plt[1] = 0xF9450211u;
    plt[2] = 0x91280210u;
    plt[3] = 0xD61F0220u; /* br x17 */
    *got   = 0ULL;        /* unlinked GOT! */

    CHECK(fsys_cmn_plt_fallback(base, 1, plt_off, got_off) == NULL,
          "PLT fallback rejects unlinked GOT == 0");
    *got = 0x1234ULL;
    CHECK(fsys_cmn_plt_fallback(base, 1, plt_off, got_off) == NULL,
          "PLT fallback rejects low GOT < 0x10000");
    *got = 0x0000007F12345000ULL;
    CHECK(fsys_cmn_plt_fallback(base, 0, plt_off, got_off) == NULL,
          "PLT fallback rejects runtime_ready == 0");
    plt[3] = 0xD503201Fu; /* nop instead of br x17 */
    CHECK(fsys_cmn_plt_fallback(base, 1, plt_off, got_off) == NULL,
          "PLT fallback rejects non-PLT stub (plt[3] != br x17)");
    plt[3] = 0xD61F0220u;
    CHECK(fsys_cmn_plt_fallback(base, 1, plt_off, got_off) == (void *)(fake_img + plt_off),
          "PLT fallback accepts verified PLT stub + live GOT target >= 0x10000");
#endif
}

int main(void) {
    printf("=== Wave 45 Canonical fsys_sd_common.h Unit Tests ===\n");
    test_tier1_media_slots();
    test_tier2_get_drive_letter();
    test_tier3_zero_nand_dcim_fallback();
    test_helpers_and_plt_fallback();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d checks failed\n", g_fails, g_checks);
        return 1;
    }
    printf("PASS: %d / %d checks passed (0 NAND touches, 3-Tier + PLT/GOT verified)\n",
           g_checks, g_checks);
    return 0;
}
