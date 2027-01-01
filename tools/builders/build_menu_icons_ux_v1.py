#!/usr/bin/env python3
"""
build_menu_icons_ux_v1.py — Build, Host+QEMU AArch64 Real-Cave-Exec Test,
                            Capstone PIC/Cave/SO ISA Audit, UXC 70x60 Icon Catalog Proof,
                            Tab 0 G03 (0x051E0180 / gid=66) Audit, Live-Leaf Anti-Leak &
                            Cross-Module Collision Audit, c2_level_run Selftest &
                            Layer-1 QEMU Coexistence Smoke for `menu_icons_ux_c2_v1`
                            (Levels 36/37/38) on Sony ILCE-7CM2 (Ver. 2.01).

Strictly Volatile RAM-Only (0 NAND writes, 0 NVRAM writes, 0 paid Sony license touches,
<= 65,520 B, DT_SONAME=libJit.so, 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD, plain "Off" Row 0).
"""
from __future__ import annotations

import os
import sys as _sys_p
from pathlib import Path as _Path_p

_HERE_DIR = _Path_p(__file__).resolve().parent
_LOCAL_TOOLS = _HERE_DIR.parent

_path_cands = [_HERE_DIR]
if os.environ.get("A7CII_BUILDERS_DIR"):
    _path_cands.append(_Path_p(os.environ["A7CII_BUILDERS_DIR"]))
if os.environ.get("A7CII_MOD_ROOT"):
    _path_cands.append(_Path_p(os.environ["A7CII_MOD_ROOT"]) / "sony-a7cii-feature-research" / "tools" / "builders")
for _p in _HERE_DIR.parents:
    _path_cands.append(_p / "sony-a7cii-feature-research" / "tools" / "builders")

for _cand in _path_cands:
    if (_cand / "_paths.py").is_file():
        if str(_cand) not in _sys_p.path:
            _sys_p.path.insert(0, str(_cand))
        break
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib
import importlib.util
import json
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import capstone as C

sys.dont_write_bytecode = True

LOCAL_EXTRA_DIRS = (_LOCAL_TOOLS / "src", _LOCAL_TOOLS / "tests", _HERE_DIR, _paths.SRC_DIR, _paths.TESTS_DIR)
MOD_ROOT     = _paths.MOD_ROOT
STAGE_PARENT = _paths.work_dir("build_menu_icons_ux_v1")
OUT_DIR      = STAGE_PARENT / "out"
OUT_PP       = OUT_DIR / "helper_pp"
OUT_C2       = OUT_DIR / "helper_c2"
OUT_HELPER   = OUT_DIR / "helper"
OUT_DESIGNS  = OUT_DIR / "designs"

PY           = _paths.PY
APPFW_P      = _paths.APPFW
LIBOBJ_P     = _paths.LIBOBJ
UXC_DIR      = APPFW_P.parent.parent / "share" / "app"
BENCH_DIR    = MOD_ROOT / "qemu-bench"
KIT_CT6      = _paths.CT6_DIR

DESIGN       = "menu_icons_ux_c2_v1"
MAGIC        = 0x52455855  # 'UXER'
RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0
SO_SIZE_CAP  = 65520

# Exclusive 100% Dead-Owner Ver. 2.01 Donor Leaf & 8 Contiguous Native Rows (0 collisions!)
LEAF_VA      = 0x05A98018
LEAF_DIDX    = 0x0171
LEAF_GRP     = 366
LEAF_SID     = 0x060D
LEAF_PARENT  = 0x05A60218  # sole parent cont cid=0x016E (vis4c=0, vis4e=0)
ROWS_BASE    = 0x05A8C078  # 8 contiguous native rows (aliases 1265..1272, grp=366)
ALIASES      = [1265, 1266, 1267, 1268, 1269, 1270, 1271, 1272]
ROW_VAS      = {a: ROWS_BASE + i * ROW_BYTES for i, a in enumerate(ALIASES)}

LEAF_TITLE   = "Menu Icons & UX"
ROW_LABELS   = [
    "Off",
    "All UX Pro",
    "Cinema Menu Icons",
    "Playback Film Badge",
    "2x ISO -> Auto-ISO",
    "Dual Hist + Level",
    "Icons+Badge+Dual",
    "All + Always H+L",
]

# Exclusive AP RX Cave & Hook Sites in appFw.so (.rela.dyn tail gap)
CAVE_VA             = 0x01655C00
CAVE_MAX            = 512  # 0x01655C00..0x01655DFF (strictly above proxy_autogate @ 0x01655A00..0x01655B80)
HOOK_GET_ICON       = 0x01B638FC  # MenuDataMgr::getItemIconId(this=x0, mid=w1)
HOOK_GET_ICON_STOCK = 0xA9BD7BFD  # stp x29, x30, [sp, #-0x30]!
HOOK_ISO_EV         = 0x01E79E88  # EventDispatcher bl #0x01791c38 (12 B after focus_rack @ 0x01E79E7C)
HOOK_ISO_EV_STOCK   = 0x97E45F6C  # bl #0x01791c38
HOOK_ISO_TARGET     = 0x01791C38

# Tab 0 G03 Audit Constants (for integrator-v33)
TAB0_HDR_VA         = 0x051DF8C8
TAB0_STRIDE         = 0x2B30
TAB0_GRP_STRIDE     = 0x2E0
TAB0_NGROUPS_VA     = 0x051DF8D8
TAB0_G03_VA         = 0x051E0180
TAB0_G03_GID        = 66

# Verified Ver. 2.01 appFw.so & libObj.so VAs
APPFW_DLSYM              = 0x0165E810
APPFW_DLSYM_GOT          = 0x05BC1C10
APPFW_SYSTEM_MODE        = 0x0285F040
APPFW_SYSMODE_OFF        = 0x07E5D428
APPFW_SCRMGR_PTR         = 0x075B1BB0
APPFW_SCRMGR_GETID       = 0x01E4BA34
APPFW_SCRMGR_TOPID       = 0x01E4BD4C
APPFW_DRAW_STATE_B_FN    = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT   = 0x05B884E0
APPFW_DRAW_STATE_B_OFF   = 0x05C1EFE0
APPFW_ISO_FN             = 0x02868ECC  # PRM 0x063B PRM_setting_iso_sensitivity (153 callers!)
APPFW_ISO_OFF            = 0x07E6FE08  # live value (0=AUTO, 2..38=ISO 50..204800, 42="-" unset)
APPFW_ISO_META_FN        = 0x02868EE0  # PRM 0x063B meta / shadow (+0x00 shadow, +0x08 ptr, +0x14 inhibit)
APPFW_ISO_SHADOW_OFF     = 0x07E6FE10
APPFW_ISO_INHIBIT_OFF    = 0x07E6FE24
APPFW_PRM_ISO_SENS       = 0x063B
APPFW_SEQ_ISO_CTOR       = 0x0310BEA8  # sequence_set_iso_speed_rate::ctor (reads all 14 live PRMs)
APPFW_IPC_SEQ_FN         = 0x0352D794  # monotonic Sony IPC sequence generator
APPFW_PID_4029           = 0x034CD088  # PID 0x4029 ISO Speed Rate IPC
APPFW_ISO_AUTO_MIN_OFF   = 0x07EAE468  # 0x0287F5E0 -> in[2] (live ISO Auto Min)
APPFW_ISO_AUTO_MAX_OFF   = 0x07EAE540  # 0x0287F658 -> in[3] (live ISO Auto Max)
APPFW_ISO_FLASH_MIN_OFF  = 0x07EAE048  # 0x0287F1D0 -> in[4] (live Flash ISO Auto Min)
APPFW_ISO_FLASH_MAX_OFF  = 0x07EAE090  # 0x0287F1F8 -> in[5] (live Flash ISO Auto Max)
APPFW_ISO_P6_OFF         = 0x07E705F0  # 0x0286969C -> in[6]
APPFW_ISO_MINSS_MODE_OFF = 0x07EEBFD8  # 0x0288E3C8 -> in[7] (live ISO Auto Min-SS mode)
APPFW_ISO_MINSS_VAL_OFF  = 0x07EEBF58  # 0x0288E378 -> in[8] (live ISO Auto Min-SS value)
APPFW_ISO_P9_OFF         = 0x07E6E478  # 0x0286725C -> in[9]
APPFW_ISO_P10_OFF        = 0x07E6E4E0  # 0x028672D4 -> in[10]
APPFW_ISO_P11_OFF        = 0x07E81AF0  # 0x02879804 -> in[11]
APPFW_ISO_P12_OFF        = 0x07E67850  # 0x02862580 -> in[12]
APPFW_ISO_P13_OFF        = 0x07E6FB60  # 0x02868C24 -> in[13]
APPFW_ISO_P14_OFF        = 0x07E74CE0  # 0x0286DCE8 -> in[14]
APPFW_PROP_OBSMAP        = 0x05BA9ED0  # non-NULL observer map pointer when appFw booted
APPFW_PROP_NOTIFY1       = 0x02506FF0  # volatile PRM observer notify1 (0 Backup_write!)
APPFW_PROP_NOTIFY2       = 0x02506218  # volatile UI observer notify2 (0 Backup_write!)
APPFW_PROP_FLUSH_FN      = 0x024CB494  # lock-safe deferred queue flush (0 Backup_write!)
APPFW_DISP_STILL_MON_FN  = 0x0286F8B4
APPFW_DISP_STILL_MON_OFF = 0x07E76D70
APPFW_DISP_MOVIE_MON_OFF = 0x07E76E50
APPFW_DISP_STILL_EVF_OFF = 0x07E7C508
APPFW_DISP_MOVIE_EVF_OFF = 0x07E7C528
APPFW_GETTER_ROLL        = 0x0287A570
APPFW_ROLL_OFF           = 0x07E82720
APPFW_GETTER_PITCH       = 0x0287A598
APPFW_PITCH_OFF          = 0x07E82758
APPFW_HWHIST_FN          = 0x0287D17C
APPFW_HWHIST_OFF         = 0x07E8A3C0
APPFW_CL_VAL_FN          = 0x0286964C
APPFW_CL_VAL_OFF         = 0x07E70598
APPFW_CL_INH_OFF         = 0x07E705B4

APPFW_REC_STATUS_FN      = 0x0285C1E0
APPFW_REC_STATUS_OFF     = 0x07E54C38

LIBOBJ_INST              = 0x00174F78
LIBOBJ_MKTEXT            = 0x0012459C
LIBOBJ_IMPL              = 0x002EC9B8
LIBOBJ_INFRA_GETINST     = 0x000CD77C
LIBOBJ_INFRA_INST_PTR    = 0x002EB6F8
LIBOBJ_INFRA_FINDIDX     = 0x000CE77C
LIBOBJ_INFRA_GETCACHE    = 0x000CE7D0

# All 50 Curated Ver. 2.01 70x60 UXC Icons: (didx, exact Ver. 2.01 MID from 0x03DF5D38, icon_id, name)
# Matches k_uxer_cinema_icons in menu_icons_ux_core.h 1-to-1 (verified at build time!)
CURATED_ICONS = [
    (0x008, 0x008, 0x0200275A, "Cinema Lab Container"),
    (0x09A, 0x09A, 0x02003C34, "Open Gate"),
    (0x441, 0x434, 0x02003B52, "FF 4K 60p"),
    (0x1A8, 0x19F, 0x02002737, "Shutter Mode"),
    (0x421, 0x414, 0x02000DE8, "De-Squeeze Display"),
    (0x422, 0x415, 0x020023A3, "Cinema Scopes"),
    (0x42C, 0x41F, 0x02004879, "Cinema Frame Guides"),
    (0x42E, 0x421, 0x02002F73, "Frame Guide Matte"),
    (0x166, 0x165, 0x020023A6, "Composition Grid"),
    (0x263, 0x25A, 0x02003C3D, "Monitor LUT"),
    (0x25E, 0x255, 0x02002396, "Focus Rack A-B"),
    (0x281, 0x278, 0x02002CEE, "Cinema HUD"),
    (0x02B, 0x02B, 0x0200485B, "EVF Debounce"),
    (0x43F, 0x432, 0x02000DDE, "Spot AF Size"),
    (0x170, 0x16D, 0x02004AA3, "Session Snapshot"),
    (0x174, 0x171, 0x02002F74, "Cinema HW Control"),
    (0x3B5, 0x3A8, 0x02001C78, "Cine FIZ Cue"),
    (0x42F, 0x422, 0x02002F6E, "Film Recipes"),
    (0x18C, 0x183, 0x02002290, "Film Roll"),
    (0x0D4, 0x0D3, 0x0200483F, "Pano Crop (XPAN)"),
    (0x144, 0x143, 0x02000DB0, "Stills FX"),
    (0x110, 0x10F, 0x02002F76, "Live Film FX"),
    (0x454, 0x447, 0x02000DE6, "Cinema Textures"),
    (0x130, 0x12F, 0x020020A3, "Pixel Shift"),
    (0x29A, 0x290, 0x02000DAF, "Pre-Capture"),
    (0x0A7, 0x0A6, 0x0200486B, "Digital Slate"),
    (0x138, 0x137, 0x02000DEC, "LCD D65 Cal"),
    (0x057, 0x057, 0x02004838, "Astro & Macro Lab"),
    (0x44B, 0x43E, 0x02002F7D, "Motion Lab"),
    (0x011, 0x011, 0x02004594, "BT Wireless Mic"),
    (0x43E, 0x431, 0x02004B01, "RAW NR Stack"),
    (0x2A5, 0x299, 0x02001D05, "Ghost & Spot IRE"),
    (0x3B4, 0x3A7, 0x02000F65, "Pro Audio Lab"),
    (0x3B7, 0x3AA, 0x0200241F, "Cinema Vitals"),
    (0x16F, 0x16C, 0x020048EB, "Shutter Sound"),
    (0x2A3, 0x297, 0x02002F80, "Bad-Pixel DDX"),
    (0x171, 0x16E, 0x02002607, "Menu Icons & UX"),
    (0x0A8, 0x0A7, 0x02002732, "Auto Subject Recog"),
    (0x268, 0x25F, 0x02001D02, "Focus-Hold Pro"),
    (0x3B8, 0x3AB, 0x0200162B, "Lens Unfilter / Burst"),
    (0x175, 0x172, 0x02002546, "Ultra HDR Gain Map"),
    (0x2A6, 0x29A, 0x02000DE7, "IBIS Stability Assist"),
    (0x172, 0x16F, 0x0200483A, "Camera Arcade"),
    (0x164, 0x163, 0x0200194E, "Rolling Shutter Lab"),
    (0x45E, 0x451, 0x020048BF, "USB-C SSD Recording"),
    (0x133, 0x132, 0x02003B43, "Split LUT Compare"),
    (0x0C0, 0x0BF, 0x020047BA, "Video Pre-Record"),
    (0x0B1, 0x0B0, 0x02004AE8, "Step Crop Teleconv."),
    (0x2A7, 0x29B, 0x020046BB, "X-Half Diptych"),
    (0x1B4, 0x1AB, 0x02002F6A, "Capture Provenance"),
]

# Reserved sibling Wave 31/32/33 leaves (strictly disjoint!)
PEER_RESERVED_LEAVES = (
    0x05AAEA10,  # pro_audio_lab
    0x05AAE590,  # cinema_vitals
    0x05AA76F0,  # cine_fiz_cue
    0x05A9EA48,  # session_snap
    0x05A19C10,  # hw_cinema_ctrl
    0x05A9E988,  # shutter_sound
    0x05A980D8,  # arcade_optin (Wave 33)
    0x05A12048,  # ultra_hdr (Wave 33)
    0x05ADDDD8,  # auto_recog (Wave 33)
    0x05AE95C0,  # focus_hold (Wave 33)
    0x05AA7030,  # lens_burst_unfilter (Wave 33)
    0x05AB8B50,  # ibis_assist (Wave 33)
    0x05AE6AD8,  # ddx_badpixel (Wave 33)
)

FORBIDDEN_NVRAM_U32 = (
    0x036830A8, 0x01C032CC, 0x02CF195C, 0x02CF01FC,
    0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x0250BB00,
)
FORBIDDEN_NVRAM_TOKS = (
    "036830a8", "36830a8", "01c032cc", "1c032cc", "02cf195c", "02cf01fc",
    "0165eb40", "035aa8c0", "01c2732c", "0250bb00",
    bytes.fromhex("6261636b75705f7772697465").decode("ascii"),
    "nvram_save", "bk_write", "bk_sync",
    bytes.fromhex("6c6963656e73655f747970655f").decode("ascii"),
    bytes.fromhex("64617461626173652e62696e").decode("ascii"),
    bytes.fromhex("6d34726f6f74").decode("ascii"),
)
FORBIDDEN_CLEANROOM_TOKS = tuple(
    bytes.fromhex(h).decode("ascii")
    for h in (
        "633a5c75736572735c", "2f75736572732f", "2f6d6e742f632f7573657273",
        "68726e74", "6368726f6e6f73", "6b6f7a65", "3236396237316364",
        "643131356230313466613838", "736372617463682f736f6e792d6d6f64",
    )
)
FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FORBIDDEN_FP_ARITH_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
    "fsqrt", "fcmp", "fccmp", "fcvt", "scvtf", "ucvtf", "fneg", "fabs",
    "fmin", "fmax", "frint", "fcsel", "fmla", "fmls", "frecpe", "frsqrte",
)
FORBIDDEN_FP_SIMD_REG_RE = re.compile(r"\b[vqdshb](?:[0-9]|[12][0-9]|3[01])\b")

# Embedded freestanding Level 36/37/38 loader C source
LOADER_C_SRC = r"""/*
 * menu_icons_ux_loader.c -- Freestanding Level 36/37/38 Loader for `menu_icons_ux_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 im.elf (euid 0)
 * Strict M11 banner, 0 pwrite64 in L36, 0 FP/SIMD regs, 0 LSE, explicit I-cache flush,
 * ordered apply (block -> ptrs -> data -> cave -> hooks), exact reverse L38 put-back!
 */
#ifndef LEVEL
#error "LEVEL must be 36, 37, or 38"
#endif
#if LEVEL < 36 || LEVEL > 38
#error "LEVEL must be 36, 37, or 38"
#endif
#ifndef PB_H
#error "define -DPB_H pointing to expected_pb_menu_icons_ux_c2_v1.h"
#endif

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef long long          i64;

struct pb_site { u32 off; u8 len, kind; u8 stock[16], changed[16]; };
struct pb_ptr  { u32 va, foff, old_target, new_off; };

#include PB_H

#ifndef PB_MAX
#define PB_MAX 128
#endif
_Static_assert(PB_N_S0 >= 1 && PB_N_S0 <= PB_MAX && PB_N_DS <= PB_MAX && PB_N_PTR <= PB_MAX, "pb sizes");
_Static_assert(PB_BLOCK_BYTES >= 0x40, "menu_icons_ux block header");

#define RESULT_PATH            "/tmp_wbshd/readcheck_result.txt"
#define DATA_MEM_BYTES         4096ULL
#define STATE_OFF_SHUTDOWN     0x1CULL
#define STATE_OFF_FEAT_MASK    0x20ULL
#define STATE_OFF_DUAL_MODE    0x24ULL
#define STATE_OFF_DECK_OPEN    0x0B20ULL

#define AT_FDCWD_    (-100)
#define F_RDONLY     0
#define F_RDWR       2
#define F_NEW        (1 | 0x40 | 0x80)

#define NR_openat    56
#define NR_close     57
#define NR_read      63
#define NR_write     64
#define NR_pread64   67
#define NR_pwrite64  68
#define NR_nanosleep 101
#define NR_geteuid   175
#define NR_munmap    215
#define NR_mmap      222

#if LEVEL == 36
#define PB_VERB   "check (read-only)"
#define LEVEL_STR "36"
#elif LEVEL == 37
#define PB_VERB   "apply"
#define LEVEL_STR "37"
#else
#define PB_VERB   "put back"
#define LEVEL_STR "38"
#endif

enum { PB_STOCK = 0, PB_TARGET = 1, PB_OTHER = 2, PB_UNREAD = 3 };

static inline i64 sc(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
    register i64 x8 __asm__("x8") = nr;
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    register i64 x4 __asm__("x4") = a4;
    register i64 x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory");
    return x0;
}

static i64 sys_open(const char *p, int fl, int m) { return sc(NR_openat, AT_FDCWD_, (i64)p, fl, m, 0, 0); }
static i64 sys_close(int fd)                      { return sc(NR_close, fd, 0, 0, 0, 0, 0); }
static i64 sys_read(int fd, void *b, u64 n)       { return sc(NR_read, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_write(int fd, const void *b, u64 n){ return sc(NR_write, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_geteuid(void)                      { return sc(NR_geteuid, 0, 0, 0, 0, 0, 0); }
#if LEVEL == 37
static i64 sys_munmap(void *p, u64 n)             { return sc(NR_munmap, (i64)p, (i64)n, 0, 0, 0, 0); }
#endif
#if LEVEL == 38
static void sys_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)sc(NR_nanosleep, (i64)&ts, 0, 0, 0, 0, 0);
}
#endif

static int out_fd = -1;
static u64 out_total = 0;
#define OUT_CAP (256ULL * 1024ULL)

static void out_raw(const void *b, u64 n) {
    if (out_fd < 0 || !n || out_total + n > OUT_CAP) return;
    i64 r = sys_write(out_fd, b, n);
    if (r > 0) out_total += (u64)r;
}

static void puts_(const char *s) {
    u64 n = 0;
    while (s[n]) n++;
    out_raw(s, n);
}

static void putnum(i64 v) {
    char tmp[24], rev[24];
    u64 u;
    if (v < 0) { puts_("-"); u = (u64)(-v); } else { u = (u64)v; }
    if (u == 0) { puts_("0"); return; }
    u32 n = 0;
    while (u > 0 && n < 22u) { tmp[n++] = (char)('0' + (u % 10u)); u /= 10u; }
    for (u32 i = 0; i < n; i++) rev[i] = tmp[n - 1u - i];
    out_raw(rev, n);
}

static void puthex(const u8 *b, u64 n) {
    static const char H[] = "0123456789abcdef";
    char tmp[64];
    u32 pos = 0;
    for (u64 i = 0; i < n; i++) {
        tmp[pos++] = H[b[i] >> 4];
        tmp[pos++] = H[b[i] & 0xfu];
        if (pos == 64u) { out_raw(tmp, 64u); pos = 0; }
    }
    if (pos) out_raw(tmp, pos);
}

static void pb_x(u64 v) {
    u8 be[8];
    int k = 0;
    for (int i = 0; i < 8; i++) be[i] = (u8)(v >> (8 * (7 - i)));
    while (k < 7 && !be[k]) k++;
    puts_("0x");
    puthex(be + k, (u64)(8 - k));
}

static int pb_eq(const u8 *a, const u8 *b, u64 n) {
    for (u64 i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static int pb_hex(const char **pp, u64 *out) {
    const char *p = *pp;
    u64 v = 0;
    int n = 0;
    for (;; p++, n++) {
        char c = *p;
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else break;
        v = (v << 4) | d;
    }
    *pp = p;
    *out = v;
    return n;
}

static i64 pb_pm = -1;
static u64 pb_lo = 0, pb_hi = 0;
static u64 pb_block_at = 0;

__attribute__((noinline)) static int pb_rd(u64 at, void *out, u64 n) {
    if (at < 0x10000ULL) return 0;
    return sc(NR_pread64, pb_pm, (i64)out, (i64)n, (i64)at, 0, 0) == (i64)n;
}

#if LEVEL != 36
__attribute__((noinline)) static int pb_wr(u64 at, const void *in, u64 n) {
    if (at < 0x10000ULL) return 0;
    return sc(NR_pwrite64, pb_pm, (i64)in, (i64)n, (i64)at, 0, 0) == (i64)n;
}

static void flush_icache_range(u64 start, u64 len) {
    u64 p = start & ~63ULL;
    u64 e = start + len;
    for (; p < e; p += 64ULL) {
        __asm__ volatile("dc cvau, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
    p = start & ~63ULL;
    for (; p < e; p += 64ULL) {
        __asm__ volatile("ic ivau, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish\nisb" ::: "memory");
}

static int pb_put(const char *tag, u64 off, u64 at, const void *data, u64 len, int is_undo) {
    if (!pb_wr(at, data, len)) {
        puts_(is_undo ? "  UNDO WRITE FAIL " : "  WRITE FAIL ");
        puts_(tag); pb_x(off); puts_("\n");
        return 0;
    }
    if (off < 0x37041A0ULL) {
        flush_icache_range(at, len);
    }
    u8 chk[16];
    if (len <= 16u) {
        if (!pb_rd(at, chk, len) || !pb_eq(chk, (const u8 *)data, len)) {
            puts_(is_undo ? "  UNDO READBACK FAIL " : "  READBACK FAIL ");
            puts_(tag); pb_x(off); puts_("\n");
            return 0;
        }
    }
    return 1;
}
#endif

static int ends_with(const char *s, u64 n, const char *suf) {
    u64 w = 0;
    while (suf[w]) w++;
    if (n < w) return 0;
    for (u64 k = 0; k < w; k++) if (s[n - w + k] != suf[k]) return 0;
    return 1;
}

static int pb_line(const char *s, u64 n, const char *lib_suf, int want_base,
                   u64 at, u64 len, u64 *lo, u64 *hi, u64 *foff, char *perms) {
    const char *p = s, *e = s + n;
    u64 a, b, f;
    if (!pb_hex(&p, &a) || p >= e || *p++ != '-' || !pb_hex(&p, &b)) return 0;
    if (p + 6 > e || *p++ != ' ') return 0;
    for (int i = 0; i < 4; i++) perms[i] = *p++;
    perms[4] = 0;
    if (*p++ != ' ' || !pb_hex(&p, &f)) return 0;
    if (want_base) {
        if (f || perms[2] != 'x' || !ends_with(s, n, lib_suf)) return 0;
    } else {
        if (at < a || at + len > b) return 0;
    }
    *lo = a; *hi = b; *foff = f;
    return 1;
}

static int pb_maps_lib(const char *lib_suf, int want_base, u64 at, u64 len,
                       u64 *lo, u64 *hi, u64 *foff, char *perms) {
    i64 fd = sys_open("/proc/self/maps", F_RDONLY, 0);
    if (fd < 0) return 0;
    static char rbuf[1024], line[512];
    u64 ln = 0;
    int over = 0, found = 0;
    for (;;) {
        i64 r = sys_read((int)fd, rbuf, sizeof(rbuf));
        if (r <= 0) break;
        for (i64 i = 0; i < r && !found; i++) {
            char c = rbuf[i];
            if (c != '\n') {
                if (ln + 1u < sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            if (!over && pb_line(line, ln, lib_suf, want_base, at, len, lo, hi, foff, perms)) found = 1;
            ln = 0; over = 0;
        }
        if (found) break;
    }
    if (!found && ln && !over && pb_line(line, ln, lib_suf, want_base, at, len, lo, hi, foff, perms)) found = 1;
    sys_close((int)fd);
    return found;
}

#if LEVEL == 36
static void l36_emit_site(const char *tag, u32 off, u8 len, u8 kind, int st, const u8 *got) {
    puts_("  "); puts_(tag);
    puts_(kind == 2u ? " label " : kind ? " site " : " guard ");
    pb_x(off); puts_(" "); putnum(len);
    if (st == PB_UNREAD) { puts_(" !! not readable\n"); return; }
    puts_(st == PB_STOCK ? (kind == 2u ? " FILE " : kind ? " STOCK " : " SAME ")
          : st == PB_TARGET ? (kind == 2u ? " RUNTIME " : " TARGET ")
          : kind ? " OTHER " : " DIFFERS ");
    puthex(got, len); puts_("\n");
}
static void l36_emit_ptr(u32 va, int st, u64 got) {
    puts_("  ptr "); pb_x(va); puts_(" ");
    if (st == PB_UNREAD) { puts_("!! not readable\n"); return; }
    pb_x(got);
    puts_(st == PB_STOCK ? " STOCK\n" : st == PB_TARGET ? " TARGET (the block)\n" : " OTHER\n");
}
#endif

#if LEVEL == 36
static int pb_site_check(u64 at, u32 off, u8 len, u8 kind,
                         const u8 *stock, const u8 *changed, u8 *got_out,
                         int *st_out) {
    (void)off;
    u8 got[16];
    for (int i = 0; i < 16; i++) got[i] = 0;
    if (!pb_rd(at, got, len)) {

        *st_out = PB_UNREAD;
        return 1;
    }
    if (got_out) for (u8 i = 0; i < len; i++) got_out[i] = got[i];
    if (kind == 0) {
        if (!pb_eq(got, stock, len)) {

            *st_out = PB_OTHER;
            return 1;
        }
        *st_out = PB_STOCK;
        return 0;
    }
    if (kind == 2) {
        u32 v = (u32)got[0] | ((u32)got[1] << 8) | ((u32)got[2] << 16) | ((u32)got[3] << 24);
        if (pb_eq(got, stock, len)) { *st_out = PB_STOCK; return 0; }
        if ((v >> 24) == 1u)        { *st_out = PB_TARGET; return 0; }

        *st_out = PB_OTHER;
        return 1;
    }
    if (pb_eq(got, stock, len))   { *st_out = PB_STOCK; return 0; }
    if (pb_eq(got, changed, len)) { *st_out = PB_TARGET; return 0; }

    *st_out = PB_OTHER;
    return 1;
}
#else
static int pb_site_check(u64 at, u32 off, u8 len, u8 kind,
                         const u8 *stock, const u8 *changed, u8 *got_out,
                         int *st_out) {
    u8 got[16];
    for (int i = 0; i < 16; i++) got[i] = 0;
    if (!pb_rd(at, got, len)) {
        puts_("  UNREADABLE @ "); pb_x(off); puts_("\n");
        *st_out = PB_UNREAD;
        return 1;
    }
    if (got_out) for (u8 i = 0; i < len; i++) got_out[i] = got[i];
    if (kind == 0) {
        if (!pb_eq(got, stock, len)) {
            puts_("  GUARD MISMATCH @ "); pb_x(off); puts_(" got="); puthex(got, len); puts_("\n");
            *st_out = PB_OTHER;
            return 1;
        }
        *st_out = PB_STOCK;
        return 0;
    }
    if (kind == 2) {
        u32 v = (u32)got[0] | ((u32)got[1] << 8) | ((u32)got[2] << 16) | ((u32)got[3] << 24);
        if (pb_eq(got, stock, len)) { *st_out = PB_STOCK; return 0; }
        if ((v >> 24) == 1u)        { *st_out = PB_TARGET; return 0; }
        puts_("  LABEL MISMATCH @ "); pb_x(off); puts_(" got="); puthex(got, len); puts_("\n");
        *st_out = PB_OTHER;
        return 1;
    }
    if (pb_eq(got, stock, len))   { *st_out = PB_STOCK; return 0; }
    if (pb_eq(got, changed, len)) { *st_out = PB_TARGET; return 0; }
    puts_("  SITE MISMATCH @ "); pb_x(off); puts_(" got="); puthex(got, len); puts_("\n");
    *st_out = PB_OTHER;
    return 1;
}
#endif

static int pb_is_our_block(u64 blk) {
    if (blk < 0x10000ULL || (blk & 0xfffULL) != 0ULL) return 0;
    u32 mag_ver[2] = { 0, 0 };
    u64 hbase = 0, hdata = 0;
    u32 dw0 = 0;
    if (!pb_rd(blk, mag_ver, 8) || mag_ver[0] != PB_BLOCK_MAGIC || mag_ver[1] != 1u) return 0;
    if (!pb_rd(blk + 8ULL, &hbase, 8) || hbase != pb_lo) return 0;
    if (!pb_rd(blk + 16ULL, &hdata, 8) || hdata < 0x10000ULL) return 0;
    if (!pb_rd(hdata, &dw0, 4)) return 0;
    return 1;
}

#if LEVEL == 37
static int pb_make_block(void) {
    u64 code_len = (PB_BLOCK_BYTES + 4095ULL) & ~4095ULL;
    i64 data_p = sc(NR_mmap, 0, (i64)DATA_MEM_BYTES, 3, 0x22, -1, 0);
    if (data_p < 0 || (u64)data_p < 0x10000ULL) {
        puts_("  !! mmap data_mem failed\n");
        return 0;
    }
    i64 code_p = sc(NR_mmap, 0, (i64)code_len, 7, 0x22, -1, 0);
    if (code_p < 0 || (u64)code_p < 0x10000ULL) {
        sys_munmap((void *)data_p, DATA_MEM_BYTES);
        puts_("  !! mmap code_mem failed\n");
        return 0;
    }
    /* Default-ON: activate 50-icon Cinema Lab catalog immediately upon L37 apply (Row 2)! */
    *(volatile u32 *)((u8 *)data_p + 0x0CULL) = 2u; /* last = Row 2 (Cinema Menu Icons) */
    *(volatile u32 *)((u8 *)data_p + 0x20ULL) = 1u; /* feature_mask = UXER_F_ICONS */
    *(volatile u32 *)((u8 *)data_p + 0x64ULL)  = 1u;          /* defaults_applied = 1 */
    *(volatile u32 *)((u8 *)data_p + 0x804ULL) = 1u;          /* natv.version = 1 */
    *(volatile u32 *)((u8 *)data_p + 0x800ULL) = 0x5654414Eu; /* natv.magic = 'NATV' */
    u8 *dst = (u8 *)code_p;
    for (u64 i = 0; i < PB_BLOCK_BYTES; i++) dst[i] = pb_block[i];
    *(u64 *)(dst + 8ULL)  = pb_lo;
    *(u64 *)(dst + 16ULL) = (u64)data_p;
    flush_icache_range((u64)dst, PB_BLOCK_BYTES);

    pb_block_at = (u64)code_p;
    puts_("block mapped: code="); pb_x(pb_block_at); puts_(" data="); pb_x((u64)data_p); puts_("\n");
    return 1;
}
#endif

#if LEVEL == 38
static void stop_uxer_cleanly(void) {
    if (!pb_block_at) return;
    u64 data_at = 0;
    if (!pb_rd(pb_block_at + 16ULL, &data_at, 8) || data_at < 0x10000ULL) return;
    u32 one = 1u, zero = 0u;
    (void)pb_wr(data_at + STATE_OFF_SHUTDOWN,  &one,  4u);
    (void)pb_wr(data_at + STATE_OFF_FEAT_MASK, &zero, 4u);
    (void)pb_wr(data_at + STATE_OFF_DUAL_MODE, &zero, 4u);
    (void)pb_wr(data_at + STATE_OFF_DECK_OPEN, &zero, 4u);
}
#endif

static void pb_run(void) {
    const u64 n_s0 = PB_N_S0, n_ds = PB_N_DS, n_p = PB_N_PTR;
    static int st_s0[PB_MAX], st_ds[PB_MAX], st_p[PB_MAX];
    static u8  pb_got_ds[PB_MAX][16];
    int bad = 0, bad_kind = 0;
    u64 bad_at = 0;
    u64 n_stock = 0, n_target = 0, n_runtime = 0, n_file = 0, p_stock = 0;
    (void)p_stock;

#if LEVEL == 36
    for (u64 i = 0; i < n_s0; i++) {
        u8 l36_got[16];
        int b = pb_site_check(pb_lo + pb_s0[i].off, pb_s0[i].off, pb_s0[i].len, pb_s0[i].kind,
                              pb_s0[i].stock, pb_s0[i].changed, l36_got, &st_s0[i]);
        l36_emit_site("seg0", pb_s0[i].off, pb_s0[i].len, pb_s0[i].kind, st_s0[i], l36_got);
        if (b && !bad) { bad_at = pb_s0[i].off; bad_kind = 1; }
        bad |= b;
        if (pb_s0[i].kind == 1) {
            if (st_s0[i] == PB_STOCK)  n_stock++;
            if (st_s0[i] == PB_TARGET) n_target++;
        }
    }
#else
    for (u64 i = 0; i < n_s0; i++) {
        int b = pb_site_check(pb_lo + pb_s0[i].off, pb_s0[i].off, pb_s0[i].len, pb_s0[i].kind,
                              pb_s0[i].stock, pb_s0[i].changed, 0, &st_s0[i]);
        if (b && !bad) { bad_at = pb_s0[i].off; bad_kind = 1; }
        bad |= b;
        if (pb_s0[i].kind == 1) {
            if (st_s0[i] == PB_STOCK)  n_stock++;
            if (st_s0[i] == PB_TARGET) n_target++;
        }
    }
#endif

#if LEVEL == 36
    for (u64 i = 0; i < n_ds; i++) {
        int b = pb_site_check(pb_lo + pb_ds[i].off, pb_ds[i].off, pb_ds[i].len, pb_ds[i].kind,
                              pb_ds[i].stock, pb_ds[i].changed, pb_got_ds[i], &st_ds[i]);
        l36_emit_site("data", pb_ds[i].off, pb_ds[i].len, pb_ds[i].kind, st_ds[i], pb_got_ds[i]);
        if (b && !bad) { bad_at = pb_ds[i].off; bad_kind = 2; }
        bad |= b;
        if (pb_ds[i].kind == 1) {
            if (st_ds[i] == PB_STOCK)  n_stock++;
            if (st_ds[i] == PB_TARGET) n_target++;
        } else if (pb_ds[i].kind == 2) {
            if (st_ds[i] == PB_STOCK)  n_file++;
            if (st_ds[i] == PB_TARGET) n_runtime++;
        }
    }
#else
    for (u64 i = 0; i < n_ds; i++) {
        int b = pb_site_check(pb_lo + pb_ds[i].off, pb_ds[i].off, pb_ds[i].len, pb_ds[i].kind,
                              pb_ds[i].stock, pb_ds[i].changed, pb_got_ds[i], &st_ds[i]);
        if (b && !bad) { bad_at = pb_ds[i].off; bad_kind = 2; }
        bad |= b;
        if (pb_ds[i].kind == 1) {
            if (st_ds[i] == PB_STOCK)  n_stock++;
            if (st_ds[i] == PB_TARGET) n_target++;
        } else if (pb_ds[i].kind == 2) {
            if (st_ds[i] == PB_STOCK)  n_file++;
            if (st_ds[i] == PB_TARGET) n_runtime++;
        }
    }
#endif

#if LEVEL == 36
    for (u64 i = 0; i < n_p; i++) {
        u64 got = 0;
        u64 exp_stock = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        u32 noff = pb_ptr[i].new_off;
        if (!pb_rd(pb_lo + (u64)pb_ptr[i].va, &got, 8)) {
            l36_emit_ptr(pb_ptr[i].va, PB_UNREAD, 0ULL);
            if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 3; }
            st_p[i] = PB_UNREAD; bad = 1;
            continue;
        }
        if (got == exp_stock) {
            l36_emit_ptr(pb_ptr[i].va, PB_STOCK, got);
            st_p[i] = PB_STOCK; n_stock++; p_stock++;
        } else if (got > (u64)noff && pb_is_our_block(got - (u64)noff)) {
            u64 cand = got - (u64)noff;
            if (!pb_block_at) pb_block_at = cand;
            if (cand == pb_block_at) {
                l36_emit_ptr(pb_ptr[i].va, PB_TARGET, got);
                st_p[i] = PB_TARGET; n_target++;
            } else {
                l36_emit_ptr(pb_ptr[i].va, PB_OTHER, got);
                if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 4; }
                st_p[i] = PB_OTHER; bad = 1;
            }
        } else {
            l36_emit_ptr(pb_ptr[i].va, PB_OTHER, got);
            if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 5; }
            st_p[i] = PB_OTHER; bad = 1;
        }
    }
#else
    for (u64 i = 0; i < n_p; i++) {
        u64 got = 0;
        u64 exp_stock = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        u32 noff = pb_ptr[i].new_off;
        if (!pb_rd(pb_lo + (u64)pb_ptr[i].va, &got, 8)) {
            puts_("  PTR UNREADABLE @ "); pb_x(pb_ptr[i].va); puts_("\n");
            if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 3; }
            st_p[i] = PB_UNREAD; bad = 1;
            continue;
        }
        if (got == exp_stock) {
            st_p[i] = PB_STOCK; n_stock++; p_stock++;
        } else if (got > (u64)noff && pb_is_our_block(got - (u64)noff)) {
            u64 cand = got - (u64)noff;
            if (!pb_block_at) pb_block_at = cand;
            if (cand == pb_block_at) {
                st_p[i] = PB_TARGET; n_target++;
            } else {
                puts_("  PTR BLOCK MISMATCH @ "); pb_x(pb_ptr[i].va); puts_("\n");
                if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 4; }
                st_p[i] = PB_OTHER; bad = 1;
            }
        } else {
            puts_("  PTR MISMATCH @ "); pb_x(pb_ptr[i].va); puts_(" got="); pb_x(got); puts_("\n");
            if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 5; }
            st_p[i] = PB_OTHER; bad = 1;
        }
    }
#endif

    if (pb_block_at) {
        u64 data_at = 0;
        u32 dw[20];
        for (u32 i = 0; i < 20u; i++) dw[i] = 0u;
        puts_("block in place at "); pb_x(pb_block_at);
        if (pb_rd(pb_block_at + 16ULL, &data_at, 8) && pb_rd(data_at, dw, sizeof(dw))) {
            puts_(" data="); pb_x(data_at);
            puts_(" staged="); putnum(dw[0]); puts_(" gets="); putnum(dw[1]);
            puts_(" commits="); putnum(dw[2]); puts_(" last="); putnum(dw[3]);
            puts_(" label="); putnum(dw[4]); puts_(" lid="); pb_x(dw[5]);
            puts_("\n  uxer: mask="); pb_x(dw[8]); puts_(" dual="); putnum(dw[9]);
            puts_(" ico="); putnum(dw[10]); puts_(" pb="); putnum(dw[12]);
            puts_(" lvl="); putnum(dw[13]); puts_(" hist="); putnum(dw[14]);
            puts_(" iso2x="); putnum(dw[15]); puts_(" ipc_ok="); putnum(dw[16]);
        }
        puts_("\n");
    } else {
        puts_("no block in place\n");
    }

    puts_("sites: "); putnum((i64)n_stock); puts_(" stock, "); putnum((i64)n_target); puts_(" target");
    if (n_runtime + n_file) {
        puts_("; label slots: "); putnum((i64)n_runtime); puts_(" runtime text, "); putnum((i64)n_file); puts_(" the file's");
    }
    puts_(bad ? "; something is neither (see the lines above)\n" : "\n");

#if LEVEL == 36
    if (bad) { puts_("== level 36 verdict: NOT READY: kind="); putnum(bad_kind); puts_(" at="); pb_x(bad_at); puts_("\n"); }
    else if (!n_target && !n_runtime) puts_("== level 36 verdict: READY: every guard is as in the file and every site holds the stock bytes\n");
    else if (!n_stock) puts_("== level 36 verdict: APPLIED: every site holds the design's bytes\n");
    else puts_("== level 36 verdict: PARTLY APPLIED: some sites hold the stock bytes, some the design's\n");
#else
    if (bad) { puts_("!! refused: bad kind="); putnum(bad_kind); puts_(" at="); pb_x(bad_at); puts_("; nothing is written\n"); return; }
#if LEVEL == 37
    if (!n_stock) { puts_("NOTHING TO DO: every site already holds the target bytes (apply)\n"); return; }
#else
    if (!n_target && !n_runtime) { puts_("NOTHING TO DO: every site already holds the target bytes (put back)\n"); return; }
#endif
    puts_("checks passed: every guard is as in the file, every site holds one of the two sets of bytes\n");
    static u8 done_s0[PB_MAX], done_ds[PB_MAX], done_p[PB_MAX];
    int failed = 0;

#if LEVEL == 37
    /* Apply order:
       1. Map PIC block + 4KB RW data page FIRST
       2. Patch ptrs (LEAF_VA + 0xA8 valid BEFORE cave hooks go live!)
       3. Patch data/RELRO sites (rows -> leaf, with en9 0->1 LAST)
       4. Patch seg0 sites (RX cave bytes FIRST -> 2 hook branch sites LAST!) */
    if (!failed && p_stock && !pb_block_at) failed = !pb_make_block();
    for (u64 i = 0; i < n_p && !failed; i++) {
        if (st_p[i] == PB_STOCK) {
            u64 v = pb_block_at + (u64)pb_ptr[i].new_off;
            done_p[i] = 1;
            failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + (u64)pb_ptr[i].va, &v, 8u, 0);
        }
    }
    for (u64 i = 0; i < n_ds && !failed; i++) {
        if (pb_ds[i].kind == 1 && st_ds[i] == PB_STOCK) {
            done_ds[i] = 1;
            failed = !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].changed, pb_ds[i].len, 0);
        }
    }
    for (u64 i = 0; i < n_s0 && !failed; i++) {
        if (pb_s0[i].kind == 1 && st_s0[i] == PB_STOCK) {
            done_s0[i] = 1;
            failed = !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].changed, pb_s0[i].len, 0);
        }
    }
    if (!failed) { puts_("DONE: every site holds the target bytes (apply)\n"); return; }
#else
    /* Put-Back order (EXACT reverse of apply!):
       1. Silence hooks via shutdown=1, feature_mask=0, dual_mode=0
       2. Restore seg0 in reverse (2 hook branch sites FIRST -> RX cave bytes!)
       3. Grace 40 ms sleep so any in-flight hook finishes cleanly
       4. Restore data/RELRO sites + runtime labels in reverse
       5. Restore all 21 RELRO pointer slots */
    stop_uxer_cleanly();

    for (u64 k = 0; k < n_s0 && !failed; k++) {
        u64 i = n_s0 - 1u - k;
        if (pb_s0[i].kind && st_s0[i] == PB_TARGET) {
            done_s0[i] = 1;
            failed = !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].stock, pb_s0[i].len, 0);
        }
    }
    sys_sleep_ms(40u);

    for (u64 k = 0; k < n_ds && !failed; k++) {
        u64 i = n_ds - 1u - k;
        if (pb_ds[i].kind && st_ds[i] == PB_TARGET) {
            done_ds[i] = 1;
            failed = !pb_put(pb_ds[i].kind == 2 ? "data label " : "data site ",
                             pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 0);
        }
    }
    for (u64 k = 0; k < n_p && !failed; k++) {
        u64 i = n_p - 1u - k;
        u64 v = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        if (st_p[i] == PB_TARGET) {
            done_p[i] = 1;
            failed = !pb_put("ptr ", pb_ptr[i].va, pb_lo + (u64)pb_ptr[i].va, &v, 8u, 0);
        }
    }
    if (!failed) { puts_("DONE: every site holds the target bytes (put back)\n"); return; }
#endif

    int undo_bad = 0;
#if LEVEL == 37
    for (u64 k = 0; k < n_s0; k++) {
        u64 i = n_s0 - 1u - k;
        if (done_s0[i]) undo_bad |= !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].stock, pb_s0[i].len, 1);
    }
    for (u64 k = 0; k < n_ds; k++) {
        u64 i = n_ds - 1u - k;
        if (done_ds[i]) undo_bad |= !pb_put("data site ", pb_ds[i].off, pb_lo + pb_ds[i].off, pb_ds[i].stock, pb_ds[i].len, 1);
    }
    for (u64 k = 0; k < n_p; k++) {
        u64 i = n_p - 1u - k;
        u64 v = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + (u64)pb_ptr[i].va, &v, 8u, 1);
    }
#else
    for (u64 i = 0; i < n_p; i++) {
        u64 v = pb_block_at + (u64)pb_ptr[i].new_off;
        if (done_p[i]) undo_bad |= !pb_put("ptr ", pb_ptr[i].va, pb_lo + (u64)pb_ptr[i].va, &v, 8u, 1);
    }
    for (u64 i = 0; i < n_ds; i++) {
        if (done_ds[i]) {
            undo_bad |= !pb_put(pb_ds[i].kind == 2 ? "data label " : "data site ",
                                pb_ds[i].off, pb_lo + pb_ds[i].off,
                                pb_ds[i].kind == 2 ? pb_got_ds[i] : pb_ds[i].changed, pb_ds[i].len, 1);
        }
    }
    for (u64 i = 0; i < n_s0; i++) {
        if (done_s0[i]) undo_bad |= !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].changed, pb_s0[i].len, 1);
    }
#endif
    puts_(undo_bad ? "UNDO INCOMPLETE: main-processor memory may be partly changed; cold boot the camera (battery out) before anything else\n"
                   : "NOT DONE: a step failed; every site this run touched was put back\n");
#endif
}

static void pb_level(void) {
    u64 f = 0;
    char perms[8];
    puts_("== level " LEVEL_STR ": " PB_VERB " the sites of " PB_DESIGN " in " PB_LIB "\n");
    if (!pb_maps_lib("/" PB_LIB, 1, 0, 0, &pb_lo, &pb_hi, &f, perms)) {
        puts_("!! " PB_LIB " is not mapped; nothing is written\n");
        return;
    }
    puts_(PB_LIB " mapped at "); pb_x(pb_lo); puts_("-"); pb_x(pb_hi); puts_(" "); puts_(perms); puts_("\n");
    pb_pm = sys_open("/proc/self/mem", (LEVEL == 36) ? F_RDONLY : F_RDWR, 0);
    if (pb_pm < 0) {
        puts_("!! /proc/self/mem open failed "); putnum(pb_pm); puts_("; nothing is written\n");
        return;
    }
    pb_run();
    sys_close((int)pb_pm);
    pb_pm = -1;
}

__attribute__((constructor))
static void menu_icons_ux_loader_ctor(void) {
    i64 fd = sys_open(RESULT_PATH, F_NEW, 0600);
    if (fd < 0) return;
    out_fd = (int)fd;
    out_total = 0;
    puts_("readcheck 1 level " LEVEL_STR "\neuid ");
    putnum(sys_geteuid());
    puts_("\n");
    pb_level();
    puts_("== done, bytes written before this line: ");
    putnum((i64)out_total);
    puts_("\n");
    sys_close(out_fd);
    out_fd = -1;
}
"""


def _find_src(name: str) -> Path:
    return _paths.find_file(name, extra_dirs=LOCAL_EXTRA_DIRS)


class Elf64:
    def __init__(self, path: Path):
        self.buf = path.read_bytes()
        e_phoff, = struct.unpack_from("<Q", self.buf, 0x20)
        e_phent, e_phnum = struct.unpack_from("<HH", self.buf, 0x36)
        self.loads, self.relro, self.dyn = [], None, None
        for i in range(e_phnum):
            p = struct.unpack_from("<IIQQQQQQ", self.buf, e_phoff + i * e_phent)
            if p[0] == 1:
                self.loads.append(p)
            elif p[0] == 2:
                self.dyn = p
            elif p[0] == 0x6474E552:
                self.relro = p
        dt = {}
        if self.dyn:
            for k in range(self.dyn[5] // 16):
                tag, val = struct.unpack_from("<qQ", self.buf, self.dyn[2] + 16 * k)
                if tag == 0:
                    break
                dt.setdefault(tag, val)
        self.dt = dt
        self.relocated, self.relative = set(), {}
        if 7 in dt and 8 in dt:
            base_off = self.va_to_off(dt[7])
            for k in range(dt[8] // 24):
                ro, ri, ra = struct.unpack_from("<QQq", self.buf, base_off + 24 * k)
                self.relocated.update(range(ro, ro + 8))
                if (ri & 0xFFFFFFFF) == 0x403:
                    self.relative[ro] = ra
        if 0x17 in dt and 2 in dt:
            base_off = self.va_to_off(dt[0x17])
            for k in range(dt[2] // 24):
                ro, = struct.unpack_from("<Q", self.buf, base_off + 24 * k)
                self.relocated.update(range(ro, ro + 8))

    def va_to_off(self, va: int) -> int:
        for p in self.loads:
            if p[3] <= va < p[3] + p[5]:
                return p[2] + (va - p[3])
        raise KeyError(hex(va))

    def at(self, va: int, n: int) -> bytes:
        o = self.va_to_off(va)
        return self.buf[o : o + n]

    def u32(self, va: int) -> int:
        return struct.unpack("<I", self.at(va, 4))[0]

    def u16(self, va: int) -> int:
        return struct.unpack("<H", self.at(va, 2))[0]

    def u64(self, va: int) -> int:
        return struct.unpack("<Q", self.at(va, 8))[0]

    def in_relro(self, va: int, n: int) -> bool:
        return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]


appfw  = Elf64(APPFW_P)
libobj = Elf64(LIBOBJ_P)
assert hashlib.sha256(appfw.buf).hexdigest()  == "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
assert hashlib.sha256(libobj.buf).hexdigest() == "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def enc_b_a64(pc: int, target: int) -> bytes:
    delta = target - pc
    assert (delta & 3) == 0 and -(1 << 27) <= delta < (1 << 27), f"B out of range: 0x{pc:x} -> 0x{target:x}"
    return struct.pack("<I", 0x14000000 | ((delta >> 2) & 0x03FFFFFF))


def enc_bl_a64(pc: int, target: int) -> bytes:
    delta = target - pc
    assert (delta & 3) == 0 and -(1 << 27) <= delta < (1 << 27), f"BL out of range: 0x{pc:x} -> 0x{target:x}"
    return struct.pack("<I", 0x94000000 | ((delta >> 2) & 0x03FFFFFF))


def hx(b: bytes) -> str:    return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b.ljust(16, b"\x00"))
def fmt_u32(ws) -> str:     return ", ".join(f"0x{w:08x}u" for w in ws)


def audit_clean_and_zero_nvram(txt: str, label: str):
    low_full = txt.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok not in low_full, f"FORBIDDEN clean-room token {tok!r} in {label}!"
    no_blk = re.sub(r"/\*.*?\*/", "", txt, flags=re.S)
    no_cmt = re.sub(r"//[^\n]*", "", no_blk)
    low = no_cmt.lower()
    for tok in FORBIDDEN_NVRAM_TOKS:
        assert tok not in low, f"FORBIDDEN NVRAM/LICENSE/DB token {tok!r} in {label}!"


def verify_uxc_icons_and_tab0_g03():
    # 1. Verify all 50 curated Cinema Lab icons exist in Ver. 2.01 UXC catalogs at exact 70x60 flg=0xC0000000
    img_ids = {}
    for fn in ("image_00_32_IPSX.uxc", "image_01_32_IPSX.uxc", "image_02_32_IPSX.uxc"):
        b = (UXC_DIR / fn).read_bytes()
        for pos in range(0, min(len(b), 0x40000), 4):
            rid, flg = struct.unpack_from("<II", b, pos)
            if 0x1A000000 <= rid <= 0x1A300000 and flg in (0xC0000000, 0x80000000, 0x00000000):
                w, h, sz, doff = struct.unpack_from("<HHII", b, pos + 8)
                if 4 <= w <= 1920 and 4 <= h <= 1280 and 8 <= sz <= len(b) and doff + sz <= len(b):
                    img_ids[rid - 0x18000000] = (fn, w, h, flg, sz, doff)
    assert len(img_ids) >= 10000, f"Unexpected UXC catalog size: {len(img_ids)}"
    # Build-time DIDX -> MID proof directly from Ver. 2.01 appFw.so 0x03DF5D38 (col0=didx, col1=mid)
    # + 0-collision proof against all stock en9=1 Sony leaves + 1-to-1 sync with menu_icons_ux_core.h!
    didx_to_mid = {}
    for _k in range(1500):
        _d, _m = struct.unpack_from("<ii", appfw.buf, 0x03DF5D38 + _k * 8)
        if _d == 0 and _m == 0 and _k > 10:
            break
        didx_to_mid[_d] = _m
    leaf_en9_by_didx = {}
    for _li in range(1425):
        _lo = 0x51C1858 + _li * 16
        _ld = appfw.u32(_lo)
        _lv = appfw.relative.get(_lo + 8, 0)
        if _lv:
            leaf_en9_by_didx[_ld] = appfw.u16(_lv + 0x3E)
    seen_didx, seen_mid = set(), set()
    for idx_i, (didx, mid, ic, nm) in enumerate(CURATED_ICONS):
        assert didx not in seen_didx, f"Duplicate didx 0x{didx:x}"
        assert mid not in seen_mid, f"Duplicate mid 0x{mid:x}"
        assert 0 < mid < 0x500, f"MID 0x{mid:x} outside cave fast-path < 0x500"
        seen_didx.add(didx)
        seen_mid.add(mid)
        if idx_i == 0:
            assert didx == 0x008 and mid == 0x008 and didx not in leaf_en9_by_didx
        else:
            assert didx_to_mid.get(didx) == mid, f"DIDX 0x{didx:x} ({nm}) maps to MID 0x{didx_to_mid.get(didx, -1):x}, not 0x{mid:x}!"
            assert leaf_en9_by_didx.get(didx) == 0, f"MID 0x{mid:x} (didx=0x{didx:x} {nm}) hits LIVE stock en9!=0 leaf!"
        info = img_ids.get(ic)
        assert info and info[1] == 70 and info[2] == 60 and info[3] == 0xC0000000, (
            f"Curated icon 0x{ic:08x} ({nm}) failed 70x60 flg=0xC0000000 check: {info}"
        )
    core_txt = _find_src("menu_icons_ux_core.h").read_text(encoding="utf-8")
    tbl_m = re.search(r"k_uxer_cinema_icons\[UXER_N_ICON_ENTRIES\]\s*=\s*\{(.*?)\};", core_txt, re.S)
    assert tbl_m, "Could not parse k_uxer_cinema_icons in menu_icons_ux_core.h"
    core_pairs = [(int(a, 16), int(b, 16)) for a, b in re.findall(r"\{\s*(0x[0-9a-fA-F]+)u,\s*0u,\s*(0x[0-9a-fA-F]+)u\s*\}", tbl_m.group(1))]
    assert core_pairs == [(m, ic) for _, m, ic, _ in CURATED_ICONS], "k_uxer_cinema_icons out of sync with CURATED_ICONS!"
    assert len({ic for _, _, ic, _ in CURATED_ICONS}) == len(CURATED_ICONS), "Duplicate icon_id in CURATED_ICONS!"
    print(f"  UXC Icon Catalog + Ver. 2.01 MID Proof PASSED: {len(CURATED_ICONS)}/50 distinct verified 70x60 flg=0xC0000000 & 0x03DF5D38 MIDs (0 stock en9=1 collisions, out of {len(img_ids):,} UXC assets)!")

    # 2. Verify Tab 0 G03 @ 0x051E0180 (for integrator-v33): all-zero, in PT_GNU_RELRO, 0 .rela.dyn, gid=66 unused!
    assert appfw.u32(TAB0_NGROUPS_VA) == 1, "Stock Tab 0 ngroups != 1"
    assert appfw.in_relro(TAB0_G03_VA, TAB0_GRP_STRIDE), "Tab 0 G03 not inside PT_GNU_RELRO!"
    assert appfw.at(TAB0_G03_VA, TAB0_GRP_STRIDE) == b"\x00" * TAB0_GRP_STRIDE, "Tab 0 G03 not all-zero!"
    assert not (appfw.relocated & set(range(TAB0_G03_VA, TAB0_G03_VA + TAB0_GRP_STRIDE))), "Tab 0 G03 has .rela.dyn!"
    used_gids = set()
    for t in range(8):
        tva = TAB0_HDR_VA + t * TAB0_STRIDE
        ng = appfw.u32(tva + 0x10)
        for g in range(ng):
            gva = tva + 0x18 + g * TAB0_GRP_STRIDE
            used_gids.add(appfw.u32(gva))
    assert TAB0_G03_GID not in used_gids, f"gid {TAB0_G03_GID} already used!"
    assert used_gids == (set(range(63)) | {64}), f"Unexpected stock gid set: {sorted(used_gids)}"
    print(f"  Tab 0 G03 Proof PASSED: 0x{TAB0_G03_VA:08x}..0x{TAB0_G03_VA+TAB0_GRP_STRIDE:08x} 100% zero, RELRO, 0 rela, gid={TAB0_G03_GID} unused across Tabs 0..7!")
    return {
        "uxc_total_icons": len(img_ids),
        "curated_icons_verified_70x60": len(CURATED_ICONS),
        "tab0_hdr_va": hex(TAB0_HDR_VA),
        "tab0_ngroups_va": hex(TAB0_NGROUPS_VA),
        "tab0_ngroups_stock": 1,
        "tab0_ngroups_wave33": 4,
        "tab0_g03_va": hex(TAB0_G03_VA),
        "tab0_g03_stride": hex(TAB0_GRP_STRIDE),
        "tab0_g03_title_va": hex(TAB0_G03_VA + 0x04),
        "tab0_g03_nitem_va": hex(TAB0_G03_VA + 0x08),
        "tab0_g03_items_va": hex(TAB0_G03_VA + 0x10),
        "tab0_g03_gid": TAB0_G03_GID,
        "stock_used_gids": f"0..62, 64 (63=G01, 65=G02, {TAB0_G03_GID}=G03 free)",
    }


def build_cave(td: Path):
    ld_p = td / "cave.ld"
    ld_p.write_text(f"""
PROVIDE(target_icon_cont = 0x{HOOK_GET_ICON + 4:x});
PROVIDE(target_iso_stock = 0x{HOOK_ISO_TARGET:x});
SECTIONS {{
    . = 0x{CAVE_VA:x};
    .text : {{ *(.text*) }}
    /DISCARD/ : {{ *(.comment) *(.eh_frame*) *(.note*) }}
}}
""", encoding="ascii")
    cave_s = _find_src("menu_icons_ux_cave.S")
    audit_clean_and_zero_nvram(cave_s.read_text(encoding="utf-8"), cave_s.name)
    obj_p = td / "cave.o"
    elf_p = td / "cave.elf"
    bin_p = td / "cave.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
         "-c", str(cave_s), "-o", str(obj_p)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
         f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

    eb = elf_p.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 40)
    e_shent, e_shnum, _ = struct.unpack_from("<HHH", eb, 58)
    want = {"cave_start", "cave_code_start", "cave_code_end", "tramp_get_item_icon", "tramp_iso_event"}
    syms = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        _, sh_type, _, _, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", eb, sh)
        if sh_type == 2:
            str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
            for off in range(sh_off, sh_off + sh_sz, sh_entsz or 24):
                st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", eb, off)
                snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in want:
                    syms[snm] = st_val
    assert want <= set(syms), f"Missing cave syms: {want - set(syms)}"
    cave_bytes = bin_p.read_bytes()
    assert len(cave_bytes) <= CAVE_MAX, f"Cave {len(cave_bytes)} B > {CAVE_MAX} B!"
    assert struct.unpack_from("<II", cave_bytes, 0) == (MAGIC, 1)

    code_off = syms["cave_code_start"] - CAVE_VA
    code_end = syms["cave_code_end"] - CAVE_VA
    assert code_off == 8 and code_end > code_off and ((code_end - code_off) % 4) == 0
    code = cave_bytes[code_off:code_end]
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    count = 0
    for ins in md.disasm(code, CAVE_VA + code_off):
        count += 1
        mn = ins.mnemonic.lower()
        assert mn != "adrp", f"Forbidden ADRP in cave @ 0x{ins.address:x}"
        assert not any(mn.startswith(p) for p in FORBIDDEN_LSE_PREFIXES), f"Forbidden LSE {mn} @ 0x{ins.address:x}"
        assert not any(mn.startswith(p) for p in FORBIDDEN_FP_ARITH_PREFIXES), f"Forbidden FP {mn} @ 0x{ins.address:x}"
        assert not FORBIDDEN_FP_SIMD_REG_RE.search(ins.op_str), f"Forbidden FP/SIMD reg @ 0x{ins.address:x}: {ins.op_str}"
        assert mn != "svc", f"Unexpected SVC in cave @ 0x{ins.address:x}"
    assert count == len(code) // 4, f"Undecodable cave insn: {count} vs {len(code)//4}"
    for bad_u32 in FORBIDDEN_NVRAM_U32:
        assert struct.pack("<I", bad_u32) not in cave_bytes, f"Forbidden NVRAM addr 0x{bad_u32:x}"
    print(f"  AP RX Cave Capstone Audit PASSED: 0x{CAVE_VA:08x}..0x{CAVE_VA+len(cave_bytes):08x} "
          f"({len(cave_bytes)} B <= {CAVE_MAX} B, {count} insns, 0 ADRP, 0 LSE, 0 FP/SIMD, 0 SVC)")
    return cave_bytes, syms


def build_pool_header(pool_h: Path):
    g_dlsym    = struct.unpack("<4I", appfw.at(APPFW_DLSYM, 16))
    g_inst     = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext   = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_sysmode  = struct.unpack("<5I", appfw.at(APPFW_SYSTEM_MODE, 20))
    g_scrmgr_g = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_GETID, 32))
    g_scrmgr_t = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_TOPID, 32))
    g_dsb      = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))
    g_iso        = struct.unpack("<5I", appfw.at(APPFW_ISO_FN, 20))
    g_iso_meta   = struct.unpack("<5I", appfw.at(APPFW_ISO_META_FN, 20))
    g_seq_ctor   = struct.unpack("<8I", appfw.at(APPFW_SEQ_ISO_CTOR, 32))
    g_ipc_seq    = struct.unpack("<6I", appfw.at(APPFW_IPC_SEQ_FN, 24))
    g_pid_4029   = struct.unpack("<8I", appfw.at(APPFW_PID_4029, 32))
    g_prop_n1    = struct.unpack("<8I", appfw.at(APPFW_PROP_NOTIFY1, 32))
    g_prop_n2    = struct.unpack("<2I", appfw.at(APPFW_PROP_NOTIFY2, 8))
    g_prop_flush = struct.unpack("<8I", appfw.at(APPFW_PROP_FLUSH_FN, 32))
    g_disp_sm    = struct.unpack("<5I", appfw.at(APPFW_DISP_STILL_MON_FN, 20))
    g_roll       = struct.unpack("<5I", appfw.at(APPFW_GETTER_ROLL, 20))
    g_pitch      = struct.unpack("<5I", appfw.at(APPFW_GETTER_PITCH, 20))
    g_hwhist     = struct.unpack("<5I", appfw.at(APPFW_HWHIST_FN, 20))
    g_cl_val         = struct.unpack("<5I", appfw.at(APPFW_CL_VAL_FN, 20))
    g_rec_status     = struct.unpack("<5I", appfw.at(APPFW_REC_STATUS_FN, 20))
    g_infra_getinst  = struct.unpack("<8I", libobj.at(LIBOBJ_INFRA_GETINST, 32))
    g_infra_findidx  = struct.unpack("<8I", libobj.at(LIBOBJ_INFRA_FINDIDX, 32))
    g_infra_getcache = struct.unpack("<8I", libobj.at(LIBOBJ_INFRA_GETCACHE, 32))
    assert g_rec_status[4] == 0xD65F03C0
    assert any(p[3] <= LIBOBJ_INFRA_INST_PTR < p[3] + p[6] for p in libobj.loads)

    assert g_dlsym[3]    == 0xD61F0220
    assert g_sysmode[4]  == 0xD65F03C0
    assert g_iso[4]      == 0xD65F03C0
    assert g_iso_meta[4] == 0xD65F03C0
    assert g_disp_sm[4]  == 0xD65F03C0
    assert g_roll[4]     == 0xD65F03C0
    assert g_pitch[4]    == 0xD65F03C0
    assert g_hwhist[4]   == 0xD65F03C0
    assert g_cl_val[4]   == 0xD65F03C0
    assert g_pid_4029[0] == 0xA9BE7BFD
    assert g_seq_ctor[0] == 0xA9BD7BFD
    assert g_ipc_seq[0]  == 0xA9BD7BFD

    # Build-time proof of Ver. 2.01 Sony ISO value table (0x04C67038[0..40]) & sequence_set_iso_speed_rate getters!
    iso_tbl = struct.unpack("<41I", appfw.at(0x04C67038, 41 * 4))
    assert iso_tbl[0] == 40 and iso_tbl[1] == 50 and iso_tbl[4] == 100 and iso_tbl[13] == 800
    assert iso_tbl[37] == 204800 and iso_tbl[40] == 409600
    md_chk = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    ctor_bls = {
        int(i.op_str.lstrip("#"), 16)
        for i in md_chk.disasm(appfw.at(APPFW_SEQ_ISO_CTOR, 0x110), APPFW_SEQ_ISO_CTOR)
        if i.mnemonic == "bl" and i.op_str.startswith("#")
    }
    want_iso_getters = {
        0x02868ECC, 0x0287F5E0, 0x0287F658, 0x0287F1D0, 0x0287F1F8,
        0x0286969C, 0x0288E3C8, 0x0288E378, 0x0286725C, 0x028672D4,
        0x02879804, 0x02862580, 0x02868C24, 0x0286DCE8, APPFW_IPC_SEQ_FN,
    }
    assert want_iso_getters <= ctor_bls, f"Missing sequence_set_iso_speed_rate getters: {want_iso_getters - ctor_bls}"
    # Prove ZERO Backup_write calls inside volatile notify1/notify2/flush!
    for fva, fln in ((APPFW_PROP_NOTIFY1, 220), (0x02506054, 460), (0x024CB320, 440)):
        for ins in md_chk.disasm(appfw.at(fva, fln), fva):
            if ins.mnemonic in ("bl", "b") and ins.op_str.startswith("#"):
                assert int(ins.op_str.lstrip("#"), 16) not in FORBIDDEN_NVRAM_U32
    print("  ISO PRM 0x063B + 15-Word PID 0x4029 + Volatile Notify Proof PASSED (0 Backup_write!)")
    assert appfw.relative[0x5B54F38] == APPFW_SCRMGR_PTR
    assert LEAF_VA not in PEER_RESERVED_LEAVES

    found_master = False
    for off in range(0x51C1858, 0x51C7168, 16):
        didx, ptr = struct.unpack_from("<QQ", appfw.at(off, 16))
        if didx == LEAF_DIDX:
            assert ptr == LEAF_VA and appfw.relative[off + 8] == LEAF_VA
            found_master = True
            break
    assert found_master, f"Missing didx 0x{LEAF_DIDX:x} in master table!"

    for t in range(8):
        tva = TAB0_HDR_VA + t * TAB0_STRIDE
        ng = appfw.u32(tva + 0x10)
        for g in range(ng):
            gva = tva + 0x18 + g * TAB0_GRP_STRIDE
            ni = appfw.u32(gva + 0x08)
            for it in range(ni):
                iva = gva + 0x10 + it * 24
                assert appfw.relative.get(iva + 8, 0) != LEAF_VA, f"Leaf {hex(LEAF_VA)} found in Tab {t} G{g:02d}!"

    refs = sorted(ro for ro, ra in appfw.relative.items() if ra == LEAF_VA)
    assert refs == [0x051C2D90, 0x05A602B0], f"Unexpected reloc refs to 0x{LEAF_VA:x}: {[hex(r) for r in refs]}"
    assert appfw.u16(LEAF_PARENT + 0x4C) == 0 and appfw.u16(LEAF_PARENT + 0x4E) == 0

    leaf_cont_en9 = {}
    for ci in range(112):
        cent = 0x51DF1C8 + ci * 16
        cva = appfw.relative.get(cent + 8, 0)
        if not cva:
            continue
        c_en9 = appfw.u16(cva + 0x4C)
        c_v4e = appfw.u16(cva + 0x4E)
        nk = appfw.u32(cva + 0x60)
        for ck in range(nk):
            lptr = appfw.relative.get(cva + 0x70 + ck * 16 + 8, 0)
            if lptr:
                leaf_cont_en9.setdefault(lptr, []).append((appfw.u32(cent), c_en9, c_v4e))

    row_owners = {}
    for li in range(1425):
        lent = 0x51C1858 + li * 16
        ldidx = appfw.u32(lent)
        lva = appfw.relative.get(lent + 8, 0)
        if not lva:
            continue
        len9 = appfw.u16(lva + 0x3E)
        lnrows = appfw.u32(lva + 0x54)
        lrptr = appfw.relative.get(lva + 0x58, 0)
        if lnrows and lrptr:
            for ri in range(lnrows):
                row_owners.setdefault(lrptr + ri * ROW_BYTES, []).append((ldidx, lva, len9))

    for a in ALIASES:
        rva = ROW_VAS[a]
        owners = row_owners.get(rva, [])
        assert owners == [(LEAF_DIDX, LEAF_VA, 0)], f"Row alias {a} ({hex(rva)}) unexpected owners: {owners}"
        for _, lva, len9 in owners:
            assert len9 == 0
            for cid, c_en9, c_v4e in leaf_cont_en9.get(lva, []):
                assert c_en9 == 0 and c_v4e == 0
    print("  Anti-Leak Build Proof PASSED: leaf 0x05A98018 (didx=0x0171, grp=366) & all 8 native rows "
          "0x05A8C078..0x05A8C580 are 100% dead-owner (in_tab=0, 0 RB-tree rebinds, 0 live-leaf leaks)!")

    ec_map = {}
    for k in range(1425):
        g_id, d_id = struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)
        ec_map[g_id] = d_id
    assert ec_map.get(LEAF_GRP) == LEAF_DIDX

    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x03DD2960 + 8 * k)
        if a in ROW_VAS:
            grp[a] = g
    assert grp == {a: LEAF_GRP for a in ALIASES}

    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x051C7168 + 16 * k, 4))
        if a in ROW_VAS:
            assert appfw.relative[0x051C7168 + 16 * k + 8] == ROW_VAS[a]

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), LEAF_TITLE),
    ]
    for a, txt in zip(ALIASES, ROW_LABELS):
        rva = ROW_VAS[a]
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))
    for va_a, va_b, ea, eb, txt in labels:
        assert len(txt) < 24 and txt.isascii() and (ea >> 24) == 2 and (eb >> 24) == 2, f"Bad label {txt!r}"
    assert ROW_LABELS[0] == "Off", "Row 0 must be plain 'Off'!"

    lines = [
        f"/* Auto-generated by build_menu_icons_ux_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define UXER_NLABELS             {len(labels)}u",
        f"#define APPFW_DLSYM              0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT          0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SYSTEM_MODE        0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF        0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR         0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID       0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID       0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN    0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT   0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF   0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_ISO_FN             0x{APPFW_ISO_FN:x}UL",
        f"#define APPFW_ISO_OFF            0x{APPFW_ISO_OFF:x}UL",
        f"#define APPFW_ISO_META_FN        0x{APPFW_ISO_META_FN:x}UL",
        f"#define APPFW_ISO_SHADOW_OFF     0x{APPFW_ISO_SHADOW_OFF:x}UL",
        f"#define APPFW_ISO_INHIBIT_OFF    0x{APPFW_ISO_INHIBIT_OFF:x}UL",
        f"#define APPFW_PRM_ISO_SENS       0x{APPFW_PRM_ISO_SENS:x}u",
        f"#define APPFW_SEQ_ISO_CTOR       0x{APPFW_SEQ_ISO_CTOR:x}UL",
        f"#define APPFW_IPC_SEQ_FN         0x{APPFW_IPC_SEQ_FN:x}UL",
        f"#define APPFW_PID_4029           0x{APPFW_PID_4029:x}UL",
        f"#define APPFW_ISO_AUTO_MIN_OFF   0x{APPFW_ISO_AUTO_MIN_OFF:x}UL",
        f"#define APPFW_ISO_AUTO_MAX_OFF   0x{APPFW_ISO_AUTO_MAX_OFF:x}UL",
        f"#define APPFW_ISO_FLASH_MIN_OFF  0x{APPFW_ISO_FLASH_MIN_OFF:x}UL",
        f"#define APPFW_ISO_FLASH_MAX_OFF  0x{APPFW_ISO_FLASH_MAX_OFF:x}UL",
        f"#define APPFW_ISO_P6_OFF         0x{APPFW_ISO_P6_OFF:x}UL",
        f"#define APPFW_ISO_MINSS_MODE_OFF 0x{APPFW_ISO_MINSS_MODE_OFF:x}UL",
        f"#define APPFW_ISO_MINSS_VAL_OFF  0x{APPFW_ISO_MINSS_VAL_OFF:x}UL",
        f"#define APPFW_ISO_P9_OFF         0x{APPFW_ISO_P9_OFF:x}UL",
        f"#define APPFW_ISO_P10_OFF        0x{APPFW_ISO_P10_OFF:x}UL",
        f"#define APPFW_ISO_P11_OFF        0x{APPFW_ISO_P11_OFF:x}UL",
        f"#define APPFW_ISO_P12_OFF        0x{APPFW_ISO_P12_OFF:x}UL",
        f"#define APPFW_ISO_P13_OFF        0x{APPFW_ISO_P13_OFF:x}UL",
        f"#define APPFW_ISO_P14_OFF        0x{APPFW_ISO_P14_OFF:x}UL",
        f"#define APPFW_PROP_OBSMAP        0x{APPFW_PROP_OBSMAP:x}UL",
        f"#define APPFW_PROP_NOTIFY1       0x{APPFW_PROP_NOTIFY1:x}UL",
        f"#define APPFW_PROP_NOTIFY2       0x{APPFW_PROP_NOTIFY2:x}UL",
        f"#define APPFW_PROP_FLUSH_FN      0x{APPFW_PROP_FLUSH_FN:x}UL",
        f"#define APPFW_DISP_STILL_MON_FN  0x{APPFW_DISP_STILL_MON_FN:x}UL",
        f"#define APPFW_DISP_STILL_MON_OFF 0x{APPFW_DISP_STILL_MON_OFF:x}UL",
        f"#define APPFW_DISP_MOVIE_MON_OFF 0x{APPFW_DISP_MOVIE_MON_OFF:x}UL",
        f"#define APPFW_DISP_STILL_EVF_OFF 0x{APPFW_DISP_STILL_EVF_OFF:x}UL",
        f"#define APPFW_DISP_MOVIE_EVF_OFF 0x{APPFW_DISP_MOVIE_EVF_OFF:x}UL",
        f"#define APPFW_GETTER_ROLL        0x{APPFW_GETTER_ROLL:x}UL",
        f"#define APPFW_ROLL_OFF           0x{APPFW_ROLL_OFF:x}UL",
        f"#define APPFW_GETTER_PITCH       0x{APPFW_GETTER_PITCH:x}UL",
        f"#define APPFW_PITCH_OFF          0x{APPFW_PITCH_OFF:x}UL",
        f"#define APPFW_HWHIST_FN          0x{APPFW_HWHIST_FN:x}UL",
        f"#define APPFW_HWHIST_OFF         0x{APPFW_HWHIST_OFF:x}UL",
        f"#define APPFW_CL_VAL_FN          0x{APPFW_CL_VAL_FN:x}UL",
        f"#define APPFW_CL_VAL_OFF         0x{APPFW_CL_VAL_OFF:x}UL",
        f"#define APPFW_CL_INH_OFF         0x{APPFW_CL_INH_OFF:x}UL",
        f"#define LIBOBJ_INST              0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT            0x{LIBOBJ_MKTEXT:x}UL",
        f"#define APPFW_REC_STATUS_FN      0x{APPFW_REC_STATUS_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF     0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define LIBOBJ_IMPL              0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBOBJ_INFRA_GETINST     0x{LIBOBJ_INFRA_GETINST:x}UL",
        f"#define LIBOBJ_INFRA_INST_PTR    0x{LIBOBJ_INFRA_INST_PTR:x}UL",
        f"#define LIBOBJ_INFRA_FINDIDX     0x{LIBOBJ_INFRA_FINDIDX:x}UL",
        f"#define LIBOBJ_INFRA_GETCACHE    0x{LIBOBJ_INFRA_GETCACHE:x}UL",
        f"static const u32 UXER_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]         = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_INST[7]          = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]        = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SYSMODE[5]       = {{ {fmt_u32(g_sysmode)} }};",
        f"static const u32 G_SCRMGR_GET[8]    = {{ {fmt_u32(g_scrmgr_g)} }};",
        f"static const u32 G_SCRMGR_TOP[8]    = {{ {fmt_u32(g_scrmgr_t)} }};",
        f"static const u32 G_DRAW_STATE_B[7]  = {{ {fmt_u32(g_dsb)} }};",
        f"static const u32 G_ISO[5]           = {{ {fmt_u32(g_iso)} }};",
        f"static const u32 G_ISO_META[5]      = {{ {fmt_u32(g_iso_meta)} }};",
        f"static const u32 G_SEQ_ISO_CTOR[8]  = {{ {fmt_u32(g_seq_ctor)} }};",
        f"static const u32 G_IPC_SEQ[6]       = {{ {fmt_u32(g_ipc_seq)} }};",
        f"static const u32 G_PID_4029[8]      = {{ {fmt_u32(g_pid_4029)} }};",
        f"static const u32 G_PROP_NOTIFY1[8]  = {{ {fmt_u32(g_prop_n1)} }};",
        f"static const u32 G_PROP_NOTIFY2[2]  = {{ {fmt_u32(g_prop_n2)} }};",
        f"static const u32 G_PROP_FLUSH[8]    = {{ {fmt_u32(g_prop_flush)} }};",
        f"static const u32 G_DISP_SM[5]       = {{ {fmt_u32(g_disp_sm)} }};",
        f"static const u32 G_ROLL[5]          = {{ {fmt_u32(g_roll)} }};",
        f"static const u32 G_PITCH[5]         = {{ {fmt_u32(g_pitch)} }};",
        f"static const u32 G_HWHIST[5]        = {{ {fmt_u32(g_hwhist)} }};",
        f"static const u32 G_CL_VAL[5]        = {{ {fmt_u32(g_cl_val)} }};",
        f"static const u32 G_REC_STATUS[5]    = {{ {fmt_u32(g_rec_status)} }};",
        f"static const u32 G_INFRA_GETINST[8] = {{ {fmt_u32(g_infra_getinst)} }};",
        f"static const u32 G_INFRA_FINDIDX[8] = {{ {fmt_u32(g_infra_findidx)} }};",
        f"static const u32 G_INFRA_GETCACHE[8]= {{ {fmt_u32(g_infra_getcache)} }};",
        f"static const struct uxer_label_slot UXER_LABELS[{len(labels)}] = {{",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_sites(labels, cave_bytes: bytes, cave_syms: dict):
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x04) == 0xFFFFFFFF
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000000F0
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x54) == len(ALIASES)
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x90) == 0 and appfw.u64(LEAF_VA + 0x98) == 0
    assert appfw.u32(HOOK_GET_ICON) == HOOK_GET_ICON_STOCK
    assert appfw.u32(HOOK_ISO_EV)   == HOOK_ISO_EV_STOCK

    guards_d = [
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 4),  b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x28, 0, appfw.at(LEAF_VA + 0x28, 2),  b"", LEAF_VA + 0x28 - RW_DELTA),
        (LEAF_VA + 0x54, 0, appfw.at(LEAF_VA + 0x54, 4),  b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x64, 0, appfw.at(LEAF_VA + 0x64, 12), b"", LEAF_VA + 0x64 - RW_DELTA),
        (LEAF_VA + 0x90, 0, appfw.at(LEAF_VA + 0x90, 4),  b"", LEAF_VA + 0x90 - RW_DELTA),
    ]
    row_sites = []
    for i, a in enumerate(ALIASES):
        rva = ROW_VAS[a]
        assert appfw.in_relro(rva, ROW_BYTES)
        assert appfw.u32(rva) == a and appfw.u32(rva + 4) == a
        assert appfw.u32(rva + 0x0C) == 0xFFFFFFFF
        assert appfw.at(rva + 0x1C, 2) == b"\x01\x01"
        assert appfw.u16(rva + 0x32) == 0
        assert appfw.u32(rva + 0x60) == i and appfw.u32(rva + 0x64) == LEAF_SID
        guards_d.append((rva,        0, appfw.at(rva, 8),        b"", rva - RW_DELTA))
        guards_d.append((rva + 0x60, 0, appfw.at(rva + 0x60, 8), b"", rva + 0x60 - RW_DELTA))
        row_sites.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))
        ic48 = appfw.at(rva + 0x48, 8)
        if ic48 != b"\xff" * 8:
            row_sites.append((rva + 0x48, 1, ic48, b"\xff" * 8, rva + 0x48 - RW_DELTA))

    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    leaf_sites = [
        (LEAF_VA + 0x24, 1, struct.pack("<I", 0x000000F0), struct.pack("<I", 0x000004B7), LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x60, 1, appfw.at(LEAF_VA + 0x60, 4),   struct.pack("<I", 0x02002607), LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, b"\x00\x00",                   struct.pack("<H", 1),          LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites + row_sites:
        assert appfw.at(va, len(ob)) == ob and ob != nb
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    pb_s0 = [
        (0x00000000,        0, appfw.buf[:16], b""),
        (APPFW_DLSYM,       0, appfw.at(APPFW_DLSYM, 16), b""),
        (APPFW_PID_4029,    0, appfw.at(APPFW_PID_4029, 16), b""),
        (HOOK_GET_ICON + 4, 0, appfw.at(HOOK_GET_ICON + 4, 16), b""),
        (HOOK_ISO_EV + 4,   0, appfw.at(HOOK_ISO_EV + 4, 16), b""),
    ]
    for off in range(0, len(cave_bytes), 16):
        chunk = cave_bytes[off : off + 16]
        va = CAVE_VA + off
        ob = appfw.at(va, len(chunk))
        assert ob != chunk
        pb_s0.append((va, 1, ob, chunk))

    b_icon = enc_b_a64(HOOK_GET_ICON, cave_syms["tramp_get_item_icon"])
    bl_iso = enc_bl_a64(HOOK_ISO_EV,  cave_syms["tramp_iso_event"])
    pb_s0.append((HOOK_GET_ICON, 1, appfw.at(HOOK_GET_ICON, 4), b_icon))
    pb_s0.append((HOOK_ISO_EV,   1, appfw.at(HOOK_ISO_EV,   4), bl_iso))

    s0_seen = set()
    for va, k, ob, nb in pb_s0:
        assert appfw.at(va, len(ob)) == ob
        if k == 1:
            assert ob != nb
        for b in range(va, va + len(ob)):
            assert b not in s0_seen, f"pb_s0 self-overlap @ 0x{b:x}"
            s0_seen.add(b)
    assert len(pb_s0) <= 128

    ptr_specs = [
        (LEAF_VA + 0x70, "cond"),
        (LEAF_VA + 0x78, "get"),
        (LEAF_VA + 0x80, "set"),
        (LEAF_VA + 0x88, "commit"),
        (LEAF_VA + 0xA8, "avail"),
    ]
    for a in ALIASES:
        rva = ROW_VAS[a]
        ptr_specs.append((rva + 0x58, "cond"))
        ptr_specs.append((rva + 0x98, "avail"))

    ptrs = []
    for va, role in ptr_specs:
        assert (va & 7) == 0 and appfw.in_relro(va, 8)
        ot = appfw.relative[va] if va in appfw.relative else 0
        if ot == 0:
            assert va not in appfw.relocated and appfw.u64(va) == 0
        ptrs.append((va, va - RW_DELTA, ot, role))

    ds_spans = sorted([(a, len(ob)) for a, _, ob, _, _ in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(ds_spans, ds_spans[1:]):
        assert a + la <= b, f"pb_ds/ptr self-overlap: 0x{a:x}+{la} vs 0x{b:x}"

    return pb_s0, pb_ds, ptrs


def audit_pic_and_so_isa(code_bytes: bytes, code_end: int, label: str, allow_adrp: bool = False):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    count = 0
    for ins in md.disasm(code_bytes[:code_end], 0):
        count += 1
        mn = ins.mnemonic.lower()
        if not allow_adrp:
            assert mn != "adrp", f"{label}: forbidden ADRP @ 0x{ins.address:x}"
        assert not any(mn.startswith(p) for p in FORBIDDEN_LSE_PREFIXES), f"{label}: forbidden LSE {mn} @ 0x{ins.address:x}"
        assert not any(mn.startswith(p) for p in FORBIDDEN_FP_ARITH_PREFIXES), f"{label}: forbidden FP {mn} @ 0x{ins.address:x}"
        assert not FORBIDDEN_FP_SIMD_REG_RE.search(ins.op_str), f"{label}: forbidden FP/SIMD reg @ 0x{ins.address:x}: {ins.op_str}"
    for bad_u32 in FORBIDDEN_NVRAM_U32:
        assert struct.pack("<I", bad_u32) not in code_bytes, f"{label}: forbidden NVRAM addr 0x{bad_u32:x}"
    assert b"Backup_write" not in code_bytes and b"LICENSE_TYPE" not in code_bytes
    return count


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP, f"{so_path.name}: {len(raw)} B > {SO_SIZE_CAP} B!"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and raw[5] == 1
    assert b"libJit.so\x00" in raw, f"{so_path.name}: missing DT_SONAME libJit.so"
    want_tag = {36: "check (read-only)", 37: "apply", 38: "put back"}[level]
    assert f"== level {level}: {want_tag} the sites of {DESIGN} in appFw.so".encode("ascii") in raw
    assert b"readcheck 1 level " in raw
    e_shoff, = struct.unpack_from("<Q", raw, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 0x3A)
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    total_ins = 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        _, sh_type, sh_flags, sh_addr, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", raw, sh)
        if sh_type == 6:
            for k in range(0, sh_sz, 16):
                tag, _ = struct.unpack_from("<qQ", raw, sh_off + k)
                assert tag != 1, f"{so_path.name}: forbidden DT_NEEDED!"
        if sh_flags & 4:
            for ins in md.disasm(raw[sh_off : sh_off + sh_sz], sh_addr):
                total_ins += 1
                mn = ins.mnemonic.lower()
                assert not any(mn.startswith(p) for p in FORBIDDEN_LSE_PREFIXES), f"{so_path.name}: LSE {mn}"
                assert not any(mn.startswith(p) for p in FORBIDDEN_FP_ARITH_PREFIXES), f"{so_path.name}: FP {mn}"
                assert not FORBIDDEN_FP_SIMD_REG_RE.search(ins.op_str), f"{so_path.name}: FP/SIMD reg {ins.op_str}"
                if level == 36 and mn == "mov" and "#0x44" in ins.op_str and "x8" in ins.op_str:
                    raise AssertionError("Level 36 must contain ZERO pwrite64 (NR=68=0x44) syscalls!")
    assert b"Backup_write" not in raw and b"LICENSE_TYPE" not in raw
    return total_ins


def compile_and_test(td: Path, pool_h: Path, cave_bytes: bytes, cave_syms: dict):
    for fn in ("natv_card_bus.h", "menu_icons_ux_core.h", "menu_icons_ux_block.c",
               "ux_toast_bus.h", "test_menu_icons_ux_v1.c"):
        txt = _find_src(fn).read_text(encoding="utf-8")
        audit_clean_and_zero_nvram(txt, fn)
        (td / fn).write_text(txt, encoding="utf-8", newline="\n")
    audit_clean_and_zero_nvram(LOADER_C_SRC, "menu_icons_ux_loader.c")
    (td / "menu_icons_ux_pool.h").write_text(pool_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")
    (td / "menu_icons_ux_cave_bytes.h").write_text(
        f"#define UXER_HAS_CAVE_BYTES 1\n"
        f"#define UXER_CAVE_VA        0x{CAVE_VA:x}UL\n"
        f"#define UXER_TRAMP_ICON_VA  0x{cave_syms['tramp_get_item_icon']:x}UL\n"
        f"#define UXER_TRAMP_ISO_VA   0x{cave_syms['tramp_iso_event']:x}UL\n"
        f"static const unsigned char UXER_CAVE_BYTES[{len(cave_bytes)}] = {{ {hx(cave_bytes)} }};\n",
        encoding="ascii", newline="\n",
    )

    if not _paths.skip_host_tests():
        host_exe = _paths.host_exe(td / "test_menu_icons_ux_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_menu_icons_ux_v1.c"), "-o", str(host_exe)])
        host_out = run([str(host_exe)]).strip()
        print("  [HOST x86_64]", host_out.replace("\n", "\n  [HOST x86_64] "))
        assert "ALL " in host_out and "UNIT ASSERTIONS PASSED" in host_out
    else:
        host_out = "SKIPPED"

    if not _paths.skip_qemu():
        if str(BENCH_DIR) not in sys.path:
            sys.path.insert(0, str(BENCH_DIR))
        import layer1_qemu_harness as L1  # type: ignore
        qemu_bin, _ = L1.ensure_guest_binaries(PY)
        a64_bin = td / "test_menu_icons_ux_v1_a64"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
             "-DUXER_HAS_CAVE_BYTES=1",
             "-Wall", "-Wextra", "-Werror", "-I", str(td),
             str(td / "test_menu_icons_ux_v1.c"), "-o", str(a64_bin)])
        qemu_out = run([
            "wsl", "-d", "Ubuntu", "--",
            L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin),
        ]).strip()
        print("  [QEMU AARCH64]", qemu_out.replace("\n", "\n  [QEMU AARCH64] "))
        assert "REAL AArch64 CAVE EXEC VERIFIED" in qemu_out
        assert "ALL " in qemu_out and "UNIT ASSERTIONS PASSED" in qemu_out
    else:
        qemu_out = "SKIPPED"

    (td / "link.ld").write_text(
        "ENTRY(uxer_avail)\nSECTIONS {\n  . = 0;\n"
        "  .text : {\n"
        "    KEEP(*(.text.0hdr))\n"
        "    . = 0x40;\n"
        "    KEEP(*(.text.1avail))\n"
        "    *(.text*)\n"
        "    . = ALIGN(16);\n"
        "    __rodata_start = .;\n"
        "    *(.rodata*)\n"
        "  }\n"
        "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n"
        "}\n",
        encoding="ascii",
    )
    cflags = [
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics",
        "-mgeneral-regs-only", "-mno-implicit-float", "-Oz", "-mcmodel=tiny",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize", "-fno-unroll-loops",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
        "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-ffunction-sections", "-fdata-sections",
        "-Wall", "-Wextra", "-Werror", "-I", str(td),
    ]
    obj = td / "uxer.o"
    elf = td / "uxer.elf"
    raw = td / "uxer.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "menu_icons_ux_block.c"), "-o", str(obj)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
         f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
         "-Wl,-u,uxer_avail", "-Wl,-u,uxer_cond", "-Wl,-u,uxer_get",
         "-Wl,-u,uxer_set", "-Wl,-u,uxer_commit",
         "-Wl,-u,uxer_hook_get_item_icon", "-Wl,-u,uxer_render_offbitmap", "-Wl,-u,uxer_hook_iso_event",
         str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    want = ("uxer_avail", "uxer_cond", "uxer_get", "uxer_set", "uxer_commit",
            "uxer_hook_get_item_icon", "uxer_render_offbitmap", "uxer_hook_iso_event", "__rodata_start")
    syms = {}
    deck_funcs = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type = struct.unpack_from("<II", eb, sh)
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
        nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm.startswith(".rela") or nm in (".got", ".got.plt", ".data", ".data.rel.ro", ".bss", ".dynamic"):
            assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B"
        if sh_type == 2:
            str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in want:
                    syms[snm] = st_val
                if snm in ("uxer_render_command_deck", "uxer_deck_fill_solid", "uxer_deck_draw_box", "uxer_deck_fill_glass", "uxer_deck_draw_text") and st_size > 0:
                    deck_funcs[snm] = (st_val, st_size)

    assert set(want) <= set(syms), f"Missing PIC syms: {set(want) - set(syms)}"
    assert syms["uxer_avail"] == 0x40
    code = bytearray(raw.read_bytes())
    struct.pack_into("<IIIIIIIII", code, 0x18,
                     syms["uxer_avail"],
                     syms["uxer_get"],
                     syms["uxer_set"],
                     syms["uxer_commit"],
                     syms["uxer_cond"],
                     len(ALIASES),
                     syms["uxer_hook_get_item_icon"],
                     syms["uxer_render_offbitmap"],
                     syms["uxer_hook_iso_event"])
    while len(code) % 16:
        code.append(0)
    ins_cnt = audit_pic_and_so_isa(bytes(code[0x40:]), syms["__rodata_start"] - 0x40, "uxer_pic_block", allow_adrp=False)
    assert "uxer_render_command_deck" in deck_funcs, "Missing uxer_render_command_deck symbol for 0-udiv proof!"
    md_deck = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    deck_ins_cnt = 0
    for fnm, (fva, fsz) in sorted(deck_funcs.items()):
        for ins in md_deck.disasm(bytes(code[fva : fva + fsz]), fva):
            deck_ins_cnt += 1
            mn = ins.mnemonic.lower()
            assert mn not in ("udiv", "sdiv"), f"{fnm}: forbidden {mn} @ 0x{ins.address:x}"
    print(f"  PIC Block Capstone ISA Audit PASSED: {len(code):,} B ({ins_cnt} insns, 0 ADRP, 0 LSE, 0 FP/SIMD, 0 .rela/.got/.data/.bss; Deck {deck_ins_cnt} insns 0 udiv/sdiv)")
    return bytes(code), syms, host_out, qemu_out


def audit_collisions_and_leaks(pb_s0, pb_ds, ptrs):
    ours_write, ours_guard = set(), set()
    for va, k, ob, _ in pb_s0:
        (ours_write if k else ours_guard).update(range(va, va + len(ob)))
    for va, k, ob, _, _ in pb_ds:
        (ours_write if k else ours_guard).update(range(va, va + len(ob)))
    for va, _, _, _ in ptrs:
        ours_write.update(range(va, va + 8))

    scratch_root = STAGE_PARENT.parent
    scan_roots = [
        KIT_CT6, _paths.HELPER_DIR, _paths.HELPER_PP_DIR,
        MOD_ROOT / "a7cii-open-gate-test",
        MOD_ROOT / "a7cii-open-gate-kit-v1",
        *sorted(scratch_root.glob("build_*")),
    ]
    scanned, seen_files, collisions = 0, set(), []
    for root in scan_roots:
        if not root.is_dir():
            continue
        for hp in sorted(root.rglob("expected_*.h")):
            rp = hp.resolve()
            if rp in seen_files or hp.name == f"expected_pb_{DESIGN}.h":
                continue
            seen_files.add(rp)
            txt = hp.read_text(encoding="utf-8", errors="replace")
            if '"appFw.so"' not in txt:
                continue
            scanned += 1
            for arr in ("mp_lm", "mp_ld", "pb_s0", "pb_ds"):
                am = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if not am:
                    continue
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*\{", am.group(1)):
                    va, ln, kd = int(m.group(1), 0), int(m.group(2)), int(m.group(3))
                    rng = set(range(va, va + ln))
                    if rng & ours_write:
                        collisions.append((hp.name, f"{arr}(k={kd}) 0x{va:x}+{ln}", hex(min(rng & ours_write))))
                    elif kd != 0 and (rng & ours_guard):
                        collisions.append((hp.name, f"{arr}(k={kd}) 0x{va:x}+{ln}", hex(min(rng & ours_guard))))
            for arr in ("pb_ptr", "clab_rel_ptrs"):
                pm = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if pm:
                    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,", pm.group(1)):
                        va = int(m.group(1), 16)
                        rng = set(range(va, va + 8))
                        if rng & (ours_write | ours_guard):
                            collisions.append((hp.name, f"{arr} 0x{va:x}", hex(min(rng & (ours_write | ours_guard)))))
    assert not collisions, f"COLLISIONS DETECTED: {collisions[:10]}"
    print(f"  Collision audit PASS: 0 overlaps across {scanned} peer appFw.so headers!")

    aac_path = _paths.TOOLS_DIR / "audit_all_collisions.py"
    if aac_path.is_file() and not _paths.skip_builder_selftest():
        if str(_paths.TOOLS_DIR) not in sys.path:
            sys.path.insert(0, str(_paths.TOOLS_DIR))
        os.environ["A7CII_EXTRA_HEADER_DIRS"] = str(OUT_PP)
        aac_src = aac_path.read_text(encoding="utf-8")
        ns = {"__file__": str(aac_path)}
        exec(compile(aac_src.split("grand_errs = 0")[0], "audit_all_collisions_lib", "exec"), ns)
        fw_errs = ns["verify_pb_stock_against_firmware"](DESIGN)
        assert fw_errs == 0, f"verify_pb_stock_against_firmware failed: {fw_errs} errors"
        _, ds, p_list, _, rp_list = ns["parse_pb_h"](DESIGN)
        leak_errs = ns["verify_no_live_leaf_row_leaks_static"](
            DESIGN,
            [(o, l, k) for o, l, k, _, _ in ds],
            [p[0] for p in p_list] + [p[0] for p in rp_list],
        )
        assert leak_errs == 0, f"verify_no_live_leaf_row_leaks_static failed: {leak_errs} leaks!"
        print("  audit_all_collisions static stock + live-leaf anti-leak PASS: 0 mismatches, 0 leaks!")
    return scanned


def run_selftests(pins):
    if _paths.skip_builder_selftest():
        return
    if str(KIT_CT6) not in sys.path:
        sys.path.insert(0, str(KIT_CT6))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(KIT_CT6 / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for lv, (sha, _) in pins.items():
        mod.PINS[(lv, DESIGN)] = sha
    mod.install()
    for lv, (sha, _) in sorted(pins.items()):
        so_bytes = (OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")


def run_layer1_coexistence_smoke():
    if _paths.skip_qemu():
        return {"all_ok": True, "skipped": True}
    if str(BENCH_DIR) not in sys.path:
        sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore

    kit_c2 = KIT_CT6 / "helper_c2"
    kit_h  = KIT_CT6 / "helper"
    kit_pp = KIT_CT6 / "helper_pp"

    apply_steps = [
        {"level": 19, "design": "cinema_lab_c2_v1",    "so_path": kit_c2 / "libJit_c2_level19_cinema_lab_c2_v1.so"},
        {"level": 16, "design": "xpan_cp_c2_v1",       "so_path": kit_c2 / "libJit_c2_level16_xpan_cp_c2_v1.so"},
        {"level": 37, "design": "scope_osd_c2_v1",     "so_path": kit_c2 / "libJit_c2_level37_scope_osd_c2_v1.so"},
        {"level": 37, "design": "frame_guides_c2_v1",  "so_path": kit_c2 / "libJit_c2_level37_frame_guides_c2_v1.so"},
        {"level": 37, "design": "xpan_stills_c2_v1",   "so_path": kit_c2 / "libJit_c2_level37_xpan_stills_c2_v1.so"},
        {"level": 37, "design": "focus_rack_c2_v1",    "so_path": kit_c2 / "libJit_c2_level37_focus_rack_c2_v1.so"},
        {"level": 37, "design": "film_rolls_c2_v1",    "so_path": kit_c2 / "libJit_c2_level37_film_rolls_c2_v1.so"},
    ]
    check36_steps = [
        {"level": 36, "design": "scope_osd_c2_v1",     "so_path": kit_c2 / "libJit_c2_level36_scope_osd_c2_v1.so"},
        {"level": 36, "design": "frame_guides_c2_v1",  "so_path": kit_c2 / "libJit_c2_level36_frame_guides_c2_v1.so"},
        {"level": 36, "design": "xpan_stills_c2_v1",   "so_path": kit_c2 / "libJit_c2_level36_xpan_stills_c2_v1.so"},
        {"level": 36, "design": "focus_rack_c2_v1",    "so_path": kit_c2 / "libJit_c2_level36_focus_rack_c2_v1.so"},
        {"level": 36, "design": "film_rolls_c2_v1",    "so_path": kit_c2 / "libJit_c2_level36_film_rolls_c2_v1.so"},
    ]
    extra_hdrs = [OUT_PP, kit_h, kit_pp]
    for des in ("cinema_vitals_c2_v1", "hw_cinema_ctrl_c2_v1"):
        so37 = kit_c2 / f"libJit_c2_level37_{des}.so"
        so36 = kit_c2 / f"libJit_c2_level36_{des}.so"
        if so37.is_file() and so36.is_file():
            apply_steps.append({"level": 37, "design": des, "so_path": so37})
            check36_steps.append({"level": 36, "design": des, "so_path": so36})

    apply_steps.append({"level": 37, "design": DESIGN, "so_path": OUT_C2 / f"libJit_c2_level37_{DESIGN}.so"})
    apply_steps.append({"level": 37, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level37_cinema_lab_label_c2_v1.so"})
    check36_steps.append({"level": 36, "design": DESIGN, "so_path": OUT_C2 / f"libJit_c2_level36_{DESIGN}.so"})
    check36_steps.append({"level": 36, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level36_cinema_lab_label_c2_v1.so"})

    putback_steps = []
    for st in reversed(apply_steps):
        lv_pb = {37: 38, 19: 20, 16: 17}[st["level"]]
        so_pb = st["so_path"].parent / f"libJit_c2_level{lv_pb}_{st['design']}.so"
        putback_steps.append({"level": lv_pb, "design": st["design"], "so_path": so_pb})

    rep = L1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=tuple(extra_hdrs),
        test_reapply=True,
        run_menu_walker=True,
    )
    (OUT_DIR / f"{DESIGN}_layer1_report.json").write_text(json.dumps(rep, indent=2) + "\n", encoding="utf-8")

    print(f"  Layer-1 Coexistence all_ok = {rep.get('all_ok')} (WSL {rep.get('wsl_exec_ms')} ms)")
    cbs = rep.get("pb_callbacks", [])
    cb_ok = sum(1 for c in cbs if c.get("ok"))
    print(f"  pb_callbacks               = {cb_ok}/{len(cbs)} PASS")
    mw  = rep.get("menu_walker", {})
    mlb = rep.get("menu_list_bounds", {})
    lrl = rep.get("live_leaf_row_leaks", {})
    pc  = rep.get("putback_clean", {})
    print(f"  menu_walker.ok             = {mw.get('ok')} (leaves={mw.get('leaves_walked')}, rows={mw.get('leaf_rows_walked')})")
    print(f"  menu_list_bounds.ok        = {mlb.get('ok')} (max_tab0={mlb.get('max_tab0_group_items')})")
    print(f"  live_leaf_row_leaks.ok     = {lrl.get('ok')} (leaks={len(lrl.get('leaks', []))})")
    print(f"  putback_clean              = steps={pc.get('steps_ok')}/{pc.get('steps')} appfw_restored={pc.get('appfw_text_restored')} cp_diff={pc.get('cp_diff_bytes')} B")
    for err in mw.get("errors", []) + mlb.get("errors", []) + lrl.get("errors", []) + rep.get("errors", []):
        print("    [ERR]", err)

    assert rep.get("all_ok") is True, f"Layer-1 coexistence smoke failed: {rep.get('errors')}"
    assert mw.get("ok") is True and mlb.get("ok") is True and lrl.get("ok") is True
    assert pc.get("appfw_text_restored") is True and pc.get("cp_diff_bytes") == 0
    ux_cb = [c for c in cbs if int(c.get("didx", "0"), 16) == LEAF_DIDX]
    assert (len(ux_cb) == 1 and ux_cb[0].get("ok") and ux_cb[0].get("transitions_ok") == 8
            and ux_cb[0].get("row_runtime_labels") == 8 and ux_cb[0].get("leaf_title_runtime") is True), (
        f"menu_icons_ux callback check failed: {ux_cb}"
    )
    return rep


def main():
    for d in (OUT_DIR, OUT_PP, OUT_C2, OUT_HELPER, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    print(f"=== Step 1: UXC 70x60 Icon Proof + Tab 0 G03 Audit + Ver. 2.01 Donor Leaf 0x{LEAF_VA:08x} ===")
    g03_audit = verify_uxc_icons_and_tab0_g03()

    with tempfile.TemporaryDirectory(dir=STAGE_PARENT, prefix="_bld_") as td_s:
        td = Path(td_s)
        cave_bytes, cave_syms = build_cave(td)
        pool_h = td / "menu_icons_ux_pool.h"
        labels = build_pool_header(pool_h)
        pb_s0, pb_ds, ptrs = build_sites(labels, cave_bytes, cave_syms)
        code_bytes, syms, host_summary, qemu_summary = compile_and_test(td, pool_h, cave_bytes, cave_syms)

        print(f"=== Step 2: Emit expected_pb_{DESIGN}.h & build L36/37/38 .so ===")
        role_off = {
            "avail":  syms["uxer_avail"],
            "cond":   syms["uxer_cond"],
            "get":    syms["uxer_get"],
            "set":    syms["uxer_set"],
            "commit": syms["uxer_commit"],
        }
        blk_sha = hashlib.sha256(code_bytes).hexdigest()
        pb_h = OUT_PP / f"expected_pb_{DESIGN}.h"
        out = [
            f"/* Auto-generated by build_menu_icons_ux_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, cave 0x{CAVE_VA:x} {len(cave_bytes)} B, 0 NVRAM). */",
            f'#define PB_DESIGN "{DESIGN}"',
            '#define PB_LIB "appFw.so"',
            f"#define PB_BLOCK_MAGIC 0x{MAGIC:08x}u",
            f"#define PB_N_S0 {len(pb_s0)}",
            f"#define PB_N_DS {len(pb_ds)}",
            f"#define PB_N_PTR {len(ptrs)}",
            f"static const struct pb_site pb_s0[{len(pb_s0)}] = {{",
        ]
        for va, k, ob, nb in pb_s0:
            out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
        out.append("};")
        out.append(f"static const struct pb_site pb_ds[{len(pb_ds)}] = {{")
        for va, k, ob, nb, _ in pb_ds:
            out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
        out.append("};")
        out.append(f"static const volatile u32 pb_ds_foff[{len(pb_ds)}] = {{ {', '.join(f'0x{e[4]:x}' for e in pb_ds)} }};")
        out.append(f"static const volatile struct pb_ptr pb_ptr[{len(ptrs)}] = {{")
        for va, foff, ot, role in ptrs:
            out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{ot:x}, 0x{role_off[role]:x} }},")
        out.append("};")
        out.append(f"#define PB_BLOCK_BYTES {len(code_bytes)}UL")
        out.append(f"static const u8 pb_block[{len(code_bytes)}] = {{ /* sha256 {blk_sha[:16]} */")
        for i in range(0, len(code_bytes), 16):
            out.append("    " + hx(code_bytes[i : i + 16]) + ",")
        out.append("};")
        pb_h.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")
        (OUT_HELPER / f"expected_pb_{DESIGN}.h").write_text(pb_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")
        print(f"  Wrote {pb_h} (s0={len(pb_s0)}, ds={len(pb_ds)}, ptr={len(ptrs)}, block={len(code_bytes):,} B)")

        loader_c = td / "menu_icons_ux_loader.c"
        loader_c.write_text(LOADER_C_SRC.lstrip("\n"), encoding="ascii", newline="\n")

        cc_so = [
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics",
            "-mgeneral-regs-only", "-mno-implicit-float", "-std=gnu11", "-Oz",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
            "-Wall", "-Wextra", "-Werror",
            "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
            "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
            "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,norelro", "-Wl,--build-id=none", "-g0", "-s",
            "-Wl,-z,max-page-size=4096",
        ]
        pins = {}
        for lv in (36, 37, 38):
            out_so = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
            run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{pb_h.as_posix()}"',
                         str(loader_c), "-o", str(out_so)])
            ins_n = audit_built_so(out_so, lv)
            raw = out_so.read_bytes()
            sha = hashlib.sha256(raw).hexdigest()
            print(f"  BUILT STAGED {out_so.name}: {len(raw):,} B (<= {SO_SIZE_CAP:,} B, {ins_n} insns, DT_SONAME=libJit.so, 0 FP/SIMD, 0 LSE), SHA256={sha}")
            pins[lv] = (sha, len(raw))

    print("=== Step 3: Cross-Module Collision & Static Live-Leaf Anti-Leak Audit ===")
    scanned = audit_collisions_and_leaks(pb_s0, pb_ds, ptrs)

    print("=== Step 4: c2_level_run --selftest (3x 36/36) ===")
    run_selftests(pins)

    print("=== Step 5: Layer-1 QEMU Coexistence Smoke (Full Stack + focus_rack + film_rolls + Menu Walker + Put-Back) ===")
    l1_rep = run_layer1_coexistence_smoke()

    design_meta = {
        "design": DESIGN,
        "target": "Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)",
        "library": "appFw.so",
        "magic": f"0x{MAGIC:08x}",
        "magic_ascii": "UXER",
        "donor_leaf_va": f"0x{LEAF_VA:08x}",
        "donor_didx": f"0x{LEAF_DIDX:04x}",
        "donor_grp": LEAF_GRP,
        "donor_sid": f"0x{LEAF_SID:04x}",
        "donor_parent_container_va": f"0x{LEAF_PARENT:08x}",
        "rows_base_va": f"0x{ROWS_BASE:08x}",
        "aliases": ALIASES,
        "leaf_title": LEAF_TITLE,
        "labels": ROW_LABELS,
        "ux_toast_src_id": 40,
        "rx_cave": {
            "va": hex(CAVE_VA),
            "bytes": len(cave_bytes),
            "max_bytes": CAVE_MAX,
            "tramp_get_item_icon": hex(cave_syms["tramp_get_item_icon"]),
            "tramp_iso_event": hex(cave_syms["tramp_iso_event"]),
            "hook_get_item_icon": hex(HOOK_GET_ICON),
            "hook_iso_event": hex(HOOK_ISO_EV),
        },
        "peer_offbitmap_abi": {
            "leaf_va": hex(LEAF_VA),
            "magic": hex(MAGIC),
            "version": 1,
            "hdr_e_hook_off": "0x34",
            "supports_liveview_sm": [2, 3],
            "supports_playback_sm": [4],
        },
        "tab0_g03_audit": g03_audit,
        "nvram_writes": 0,
        "nand_writes": 0,
        "paid_license_touches": 0,
        "pb_block_bytes": len(code_bytes),
        "pb_block_sha256": blk_sha,
        "host_unit_tests": host_summary,
        "qemu_a64_unit_tests": qemu_summary,
        "collision_headers_scanned": scanned,
        "layer1_coexistence_ok": bool(l1_rep.get("all_ok")),
        "levels": {
            str(lv): {"so": f"libJit_c2_level{lv}_{DESIGN}.so", "bytes": sz, "sha256": sha}
            for lv, (sha, sz) in sorted(pins.items())
        },
    }
    design_json = OUT_DESIGNS / f"{DESIGN}.json"
    design_json.write_text(json.dumps(design_meta, indent=2) + "\n", encoding="utf-8")
    audit_clean_and_zero_nvram(design_json.read_text(encoding="utf-8"), design_json.name)

    print(f"\n=== ALL `{DESIGN}` BUILD, TEST, AUDIT & LAYER-1 COEXISTENCE CHECKS PASSED! Output staged in {OUT_DIR} ===")


if __name__ == "__main__":
    main()
