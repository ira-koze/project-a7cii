/*
 * fsys_sd_common.h — Wave 45 Canonical Zero-NAND 3-Tier Ver. 2.01 SD Card Resolver
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53 & Host Tests
 *
 * Unifies SD drive-letter & libInfraFsys.so PLT/GOT resolution across all 17 SD-touching
 * modules with strict clean-room & hardware safety invariants:
 *   - ZERO NAND touches: explicitly rejects all `/dev/nflash*` paths in Tier 1 & Tier 2
 *     and masks out all 7 libInfraFsys.so NAND partitions (nflasha15/23/24/25/27/28/29)
 *     in Tier 3 before requiring read-only `X:/DCIM` directory existence.
 *   - Freestanding PIC-safe: 0 R_AARCH64_ABS64 data relocations, 0 ADRP, 0 ARMv8.1 LSE,
 *     0 floating-point / SIMD registers, 0 heap allocations.
 *   - Verified Ver. 2.01 appFw.so PLT/GOT fallback guards (`*(u64*)(base + got_off) >= 0x10000`
 *     AND `plt[3] == 0xD61F0220` `br x17`) so unlinked/headless harnesses never jump to 0.
 */
#ifndef A7CII_FSYS_SD_COMMON_H
#define A7CII_FSYS_SD_COMMON_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  fsys_u8;
typedef uint16_t fsys_u16;
typedef uint32_t fsys_u32;
typedef uint64_t fsys_u64;

/* Verified Ver. 2.01 appFw.so exec_mount media_slots & PLT/GOT constants */
#define FSYS_V201_GETTER_MEDIA_SLOTS   0x0285EF78ULL
#define FSYS_V201_MEDIA_SLOTS_OFF      0x07E5D0F8ULL

#define FSYS_V201_PLT_GET_DRV          0x0165D660ULL
#define FSYS_V201_GOT_GET_DRV          0x05BC1338ULL
#define FSYS_V201_PLT_FIND_FIRST       0x0165D610ULL
#define FSYS_V201_GOT_FIND_FIRST       0x05BC1310ULL
#define FSYS_V201_PLT_FIND_NEXT        0x0165F550ULL
#define FSYS_V201_GOT_FIND_NEXT        0x05BC22B0ULL
#define FSYS_V201_PLT_OPEN             0x0165E3F0ULL
#define FSYS_V201_GOT_OPEN             0x05BC1A00ULL
#define FSYS_V201_PLT_CLOSE            0x0165FA20ULL
#define FSYS_V201_GOT_CLOSE            0x05BC2518ULL
#define FSYS_V201_PLT_READ             0x0165DCC0ULL
#define FSYS_V201_GOT_READ             0x05BC1668ULL
#define FSYS_V201_PLT_WRITE            0x0165DB20ULL
#define FSYS_V201_GOT_WRITE            0x05BC1598ULL
#define FSYS_V201_PLT_SEEK             0x0165E460ULL
#define FSYS_V201_GOT_SEEK             0x05BC1A38ULL
#define FSYS_V201_PLT_MKDIR            0x0165E080ULL
#define FSYS_V201_GOT_MKDIR            0x05BC1848ULL
#define FSYS_V201_PLT_RENAME           0x0165F880ULL
#define FSYS_V201_GOT_RENAME           0x05BC2448ULL
#define FSYS_V201_PLT_REMOVE           0x0165DA00ULL
#define FSYS_V201_GOT_REMOVE           0x05BC1508ULL
#define FSYS_V201_PLT_GET_FREE         0x0165EF90ULL
#define FSYS_V201_GOT_GET_FREE         0x05BC1FD0ULL

/* Standard eSOL PrFILE2 libInfraFsys.so attributes & open flags */
#define FSYS_CMN_ATTR_ALL              0x80u
#define FSYS_CMN_O_RDONLY              0x01u
#define FSYS_CMN_O_WR_NEW              0x0Eu /* WRITE | CREATE | TRUNC */

typedef int       (*fsys_cmn_getdrv_fn_t)(const char *dev);
typedef fsys_u32  (*fsys_cmn_getmnt_fn_t)(void);
typedef int       (*fsys_cmn_findfirst_fn_t)(const char *pattern, fsys_u8 attr, void *find_ctx);
typedef int       (*fsys_cmn_probe_dcim_fn_t)(char drv, void *ctx);

#ifndef HOST_TEST
#define FSYS_CMN_NOINLINE __attribute__((noinline))
#else
#define FSYS_CMN_NOINLINE
#endif

static inline int fsys_cmn_str_pfx(const char *s, const char *p) {
    if (!s || !p) return 0;
    while (*p != '\0') {
        if (*s++ != *p++) return 0;
    }
    return 1;
}

static FSYS_CMN_NOINLINE int fsys_cmn_any_pfx_z(const char *s, const char *pfx_z) {
    if (!s || !pfx_z) return 0;
    while (*pfx_z != '\0') {
        const char *a = s;
        const char *b = pfx_z;
        while (*b != '\0' && *a == *b) { ++a; ++b; }
        if (*b == '\0') return 1;
        while (*pfx_z++ != '\0') {}
    }
    return 0;
}

static inline int fsys_cmn_is_forbidden_nand_dev(const char *s) {
    static const char k_forbid_z[] = "/dev/nflash\0/setting\0/log\0";
    return fsys_cmn_any_pfx_z(s, k_forbid_z);
}

static FSYS_CMN_NOINLINE char fsys_cmn_norm_drive_letter(int raw_letter, fsys_u32 mount_mask, int chk_mask) {
    char c = (char)(raw_letter & 0xFF);
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c < 'A' || c > 'Z') return '\0';
    if (chk_mask && ((mount_mask >> (fsys_u32)(c - 'A')) & 1u) == 0u) return '\0';
    return c;
}

/* Safe GOT-verified PLT stub resolver (never returns an unlinked/zero GOT slot!) */
static inline void *fsys_cmn_plt_fallback(fsys_u64 appfw_base, int runtime_ready,
                                          fsys_u64 plt_off, fsys_u64 got_off) {
#ifdef HOST_TEST
    (void)appfw_base; (void)runtime_ready; (void)plt_off; (void)got_off;
    return (void *)0;
#else
    if (!runtime_ready || appfw_base < 0x10000ULL || plt_off == 0ULL || got_off == 0ULL) {
        return (void *)0;
    }
    const volatile fsys_u32 *plt = (const volatile fsys_u32 *)(uintptr_t)(appfw_base + plt_off);
    if (plt[3] != 0xD61F0220u /* br x17 */) return (void *)0;
    fsys_u64 got_target = *(const volatile fsys_u64 *)(uintptr_t)(appfw_base + got_off);
    if (got_target < 0x10000ULL) return (void *)0;
    return (void *)(uintptr_t)(appfw_base + plt_off);
#endif
}

/* Default stack-safe read-only `X:/DCIM` directory existence check via `Fsys_FindFirst` */
static inline int fsys_cmn_probe_dcim_via_findfirst(char drv, fsys_cmn_findfirst_fn_t find_first) {
    if (!find_first || drv < 'A' || drv > 'Z') return 0;
    /* Ver. 2.01 libInfraFsys.so Fsys_FindFirst @ 0x336d8 memsets 0xC28 (3,112) B!
     * Allocate 400 x u64 = 3,200 B (0xC80 B > 0xC28 B) so Fsys_FindFirst never overflows! */
    fsys_u64 fctx_u64[400];
    for (fsys_u32 i = 0u; i < 400u; ++i) fctx_u64[i] = 0ULL;
    fsys_u8 *fctx = (fsys_u8 *)(void *)fctx_u64;

    char pat[12];
    pat[0] = drv;  pat[1] = ':';  pat[2] = '/';  pat[3] = 'D';
    pat[4] = 'C';  pat[5] = 'I';  pat[6] = 'M';  pat[7] = '\0';
    if (find_first(pat, FSYS_CMN_ATTR_ALL, fctx) == 0 && (fctx[0x26u] & 0x10u) != 0u) {
        return 1;
    }
    for (fsys_u32 i = 0u; i < 400u; ++i) fctx_u64[i] = 0ULL;
    pat[7] = '/';  pat[8] = '*';  pat[9] = '\0';
    return (find_first(pat, FSYS_CMN_ATTR_ALL, fctx) == 0) ? 1 : 0;
}

static inline int fsys_cmn_default_dcim_cb(char drv, void *ctx) {
    return fsys_cmn_probe_dcim_via_findfirst(drv, (fsys_cmn_findfirst_fn_t)ctx);
}

/*
 * Canonical Wave 45 Zero-NAND 3-Tier Ver. 2.01 SD Card Drive-Letter Resolver:
 *   Tier 1: Sony exec_mount `media_slots` (`appFw.so + 0x07E5D0F8`, 3 x 0x70 B),
 *           matching `/nondev/rm2` ('C', mtype=3 SD / 9 CFexpress) while rejecting `/dev/nflash*`.
 *   Tier 2: `Fsys_GetDriveLetter` across `/nondev/rm2..3` + all 28 removable `/dev/` entries
 *           in `libInfraFsys.so` `m_deviceFileInfo`, using `chk_mask = (have_mask && mask != 0)`
 *           so transient `mask == 0` never falsely rejects a seated SD card.
 *   Tier 3: Strict 0-NAND mounted-drive fallback — masks out ALL 7 internal NAND partitions
 *           (`/dev/nflasha15,23,24,25,27,28,29`) and requires read-only `X:/DCIM` verification
 *           via `probe_dcim` (or `find_first` through `fsys_resolve_sd_drive_v45_ff`).
 */
static inline char fsys_resolve_sd_drive_v45(fsys_cmn_getdrv_fn_t get_drv,
                                             fsys_cmn_getmnt_fn_t get_mnt,
                                             const volatile fsys_u8 *media_slots_3x70,
                                             fsys_cmn_probe_dcim_fn_t probe_dcim,
                                             void *probe_ctx) {
    static const char rm_devs_z[] = "/nondev/rm2\0/nondev/rm1\0/nondev/rm3\0";
    static const char sd_sufs_z[] =
        "mmcaa\0"   "mmca\0"    "mmcab\0"   "mmcac\0"   "mmcad\0"
        "mmcba\0"   "mmcb\0"    "mmcbb\0"   "mmcbc\0"   "mmcbd\0"
        "mmcca\0"   "mmcc\0"    "mmccb\0"   "mmccc\0"   "mmccd\0"
        "ms\0"      "mssdadp0\0""mssdadp1\0"
        "sda\0"     "sdb\0"     "sdc\0"     "sdd\0"
        "sxs_blk0\0""sxs_blk1\0""usb_ext0\0""nvme0n1\0" "nvme1n1\0" "nvme2n1\0";
    static const char nand_sufs_z[] = "15\0" "23\0" "24\0" "25\0" "27\0" "28\0" "29\0";

    int have_mask = (get_mnt != (fsys_cmn_getmnt_fn_t)0) ? 1 : 0;
    fsys_u32 mask = have_mask ? get_mnt() : 0u;
    int chk_mask  = (have_mask && mask != 0u) ? 1 : 0;
    char drv = '\0', cand_drv = '\0';

    if (media_slots_3x70) {
        for (fsys_u32 s = 0u; s < 3u; ++s) {
            const volatile fsys_u8 *ent = media_slots_3x70 + s * 0x70u;
            char sdev[24];
            for (fsys_u32 j = 0u; j < 21u; ++j) {
                sdev[j] = (char)ent[4u + j];
                if (sdev[j] == '\0') break;
            }
            sdev[21] = '\0';
            if (fsys_cmn_is_forbidden_nand_dev(sdev)) continue;
            char sd = fsys_cmn_norm_drive_letter((int)ent[0x19u], mask, chk_mask);
            if (sd == '\0') continue;
            fsys_u32 mtype = (fsys_u32)ent[0x1cu] | ((fsys_u32)ent[0x1du] << 8u) |
                             ((fsys_u32)ent[0x1eu] << 16u) | ((fsys_u32)ent[0x1fu] << 24u);
            fsys_u32 st28  = (fsys_u32)ent[0x28u] | ((fsys_u32)ent[0x29u] << 8u) |
                             ((fsys_u32)ent[0x2au] << 16u) | ((fsys_u32)ent[0x2bu] << 24u);
            static const char k_rem_z[] =
                "/nondev/rm\0/dev/mmc\0/dev/ms\0/dev/sd\0/dev/sxs\0/dev/usb_ext\0/dev/nvme\0";
            if (mtype == 3u || mtype == 9u || fsys_cmn_any_pfx_z(sdev, k_rem_z)) {
                drv = sd;
                break;
            } else if (cand_drv == '\0' && (mtype != 0u || st28 != 0u || sdev[0] != '\0')) {
                cand_drv = sd;
            }
        }
    }

    if (drv == '\0' && get_drv) {
        for (const char *p = rm_devs_z; *p != '\0' && drv == '\0'; ) {
            drv = fsys_cmn_norm_drive_letter(get_drv(p), mask, chk_mask);
            while (*p++ != '\0') {}
        }
        char devp[20];
        devp[0] = '/'; devp[1] = 'd'; devp[2] = 'e'; devp[3] = 'v'; devp[4] = '/';
        for (const char *p = sd_sufs_z; *p != '\0' && drv == '\0'; ) {
            fsys_u32 k = 0u;
            while (p[k] != '\0' && k < 14u) { devp[5u + k] = p[k]; ++k; }
            devp[5u + k] = '\0';
            drv = fsys_cmn_norm_drive_letter(get_drv(devp), mask, chk_mask);
            while (*p++ != '\0') {}
        }
    }

    if (drv == '\0' && mask != 0u && get_drv && probe_dcim) {
        fsys_u32 nand_mask = 0u;
        char np[20];
        const char *npfx = "/dev/nflasha";
        for (fsys_u32 k = 0u; k < 12u; ++k) np[k] = npfx[k];
        for (const char *p = nand_sufs_z; *p != '\0'; ) {
            np[12] = p[0]; np[13] = p[1]; np[14] = '\0';
            char nd = fsys_cmn_norm_drive_letter(get_drv(np), 0u, 0);
            if (nd != '\0') nand_mask |= (1u << (fsys_u32)(nd - 'A'));
            while (*p++ != '\0') {}
        }
        fsys_u32 rem = mask & ~nand_mask;
        for (fsys_u32 b = 0u; b < 26u && drv == '\0'; ++b) {
            if (((rem >> b) & 1u) != 0u) {
                char c = (char)('A' + b);
                if (probe_dcim(c, probe_ctx)) drv = c;
            }
        }
    }

    if (drv == '\0') drv = cand_drv;
    return drv;
}

/* Convenience wrapper using `Fsys_FindFirst` (optional, may be NULL) for Tier 3 `X:/DCIM` check */
static inline char fsys_resolve_sd_drive_v45_ff(fsys_cmn_getdrv_fn_t get_drv,
                                                fsys_cmn_getmnt_fn_t get_mnt,
                                                const volatile fsys_u8 *media_slots_3x70,
                                                fsys_cmn_findfirst_fn_t find_first) {
    return fsys_resolve_sd_drive_v45(
        get_drv,
        get_mnt,
        media_slots_3x70,
        find_first ? fsys_cmn_default_dcim_cb : (fsys_cmn_probe_dcim_fn_t)0,
        (void *)find_first);
}

/* Build `X:/sub/leaf` safely without snprintf/libc */
static inline fsys_u32 fsys_cmn_build_path(char *dst, fsys_u32 cap, char drv,
                                           const char *sub, const char *leaf) {
    if (!dst || cap == 0u) return 0u;
    if (cap < 4u || drv < 'A' || drv > 'Z') { dst[0] = '\0'; return 0u; }
    fsys_u32 p = 0u;
    dst[p++] = drv;
    dst[p++] = ':';
    if (sub && sub[0] != '\0') {
        if (sub[0] != '/' && p + 1u < cap) dst[p++] = '/';
        for (fsys_u32 i = 0u; sub[i] != '\0' && p + 1u < cap; ++i) dst[p++] = sub[i];
    }
    if (leaf && leaf[0] != '\0') {
        if (p > 0u && dst[p - 1u] != '/' && p + 1u < cap) dst[p++] = '/';
        for (fsys_u32 i = 0u; leaf[i] != '\0' && p + 1u < cap; ++i) dst[p++] = leaf[i];
    }
    dst[p] = '\0';
    return p;
}

#ifdef __cplusplus
}
#endif

#endif /* A7CII_FSYS_SD_COMMON_H */
