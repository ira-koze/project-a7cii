#!/usr/bin/env python3
"""
build_arcade_optin_v1.py — Build, Host+QEMU ARM64 Unit-Test, Capstone PIC/ISA Audit,
                           Live-Leaf Anti-Leak & Cross-Module Collision Audit,
                           c2_level_run Selftest & Layer-1 QEMU Coexistence Smoke-Verify
                           for `arcade_optin_c2_v1` (Levels 36/37/38, Strictly Opt-In `--arcade`)
                           on Sony ILCE-7CM2 (Ver. 2.01).

Strictly staged under `build_arcade_optin_v1/out/` — ZERO edits to upstream repo/kit/test trees!

Exclusive Ver. 2.01 Resource Allocation (100% Dead-Owner, 0 Live-Leaf Leaks, 0 Collisions):
  - Donor Leaf : 0x05A980D8 (didx=0x0172, grp=367 < 1425, sid=0x060E [100% unique!],
                 en9=0->1, scr20=0x02E1, scr24=0x00F0->0x04B7, stmv=(1,1), nrows 8->6,
                 in_tab=0, sole parent cont cid=0x016E @ 0x05A60218 with vis4c=0, vis4e=0!)
  - Native Rows: First 6 contiguous native rows 0x05A8C638..0x05A8C9D0 (aliases 1273..1278,
                 grp=367 native -> 0 RB-tree rebinds, 0 clab_rel_ptrs, 0 live-leaf owners!)
  - RX Cave    : Disjoint AP RX cave 0x01655400..0x016554FF (~176 B in dead .rela.dyn tail,
                 strictly below swipe_clean_ui @ 0x01655500..0x016559FF), hooking
                 appFw+0x0179A20C (`bl #0x01E7A054` -> `tramp_arcade_key_guard`)!
                 0 B CP RX cave, 0 libObj vtable hooks, 0 collision with menu_icons_ux!
  - OffBitmap  : Standardized 6-arg peer hook at hdr.e_hook (+0x34), magic 0x44435241 ('ARCD'),
                 version 1, discovered lock-free via LEAF_VA + 0xA8 by xpan_stills_c2_v1!
  - Input Read : 100% read-only lock-free sampling of Ver. 2.01 libObj.so InfraInput singleton
                 (libObj + 0x002EB6F8 -> cfg_tbl [+0x20, stride 0x30], cache_tbl [+0x38, stride 0x2C])
                 with exact Ver. 2.01 key_codes proven from appFw.so 0x058C1408 + 0x03706E98!
  - Toast Bus  : UXMB v1 (`UX_SRC_ARCADE = 41u`), Strictly Opt-In (`--arcade`, default OFF in suite!)
  - Safety     : 0 NVRAM, 0 NAND, 0 paid licenses, 0 FP-arith, 0 FP/SIMD regs in PIC & loader .text,
                 0 ADRP, 0 LSE, 0 pwrite64 in L36, lock-free arcade_get(), <= 65,520 B,
                 DT_SONAME=libJit.so, 0 DT_NEEDED, 0 undef dynsyms, strict M11 banner!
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
import zlib
from pathlib import Path

import capstone as C

sys.dont_write_bytecode = True

LOCAL_EXTRA_DIRS = (_LOCAL_TOOLS / "src", _LOCAL_TOOLS / "tests", _HERE_DIR, _paths.SRC_DIR, _paths.TESTS_DIR)
MOD_ROOT     = _paths.MOD_ROOT
STAGE_PARENT = _paths.work_dir("build_arcade_optin_v1")
OUT_DIR      = STAGE_PARENT / "out"
OUT_PP       = OUT_DIR / "helper_pp"
OUT_C2       = OUT_DIR / "helper_c2"
OUT_HELPER   = OUT_DIR / "helper"
OUT_DESIGNS  = OUT_DIR / "designs"

PY           = _paths.PY
APPFW_P      = _paths.APPFW
LIBOBJ_P     = _paths.LIBOBJ
BENCH_DIR    = MOD_ROOT / "qemu-bench"
KIT_CT6      = _paths.CT6_DIR

DESIGN       = "arcade_optin_c2_v1"
MAGIC        = 0x44435241  # 'ARCD'
RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0
SO_SIZE_CAP  = 65520

# Exclusive 100% Dead-Owner Ver. 2.01 Donor Leaf & First 6 Contiguous Native Rows (0 collisions!)
LEAF_VA      = 0x05A980D8
LEAF_DIDX    = 0x0172
LEAF_GRP     = 367
LEAF_SID     = 0x060E
LEAF_PARENT  = 0x05A60218  # sole parent cont cid=0x016E (vis4c=0, vis4e=0)
ROWS_BASE    = 0x05A8C638  # first 6 of 8 native rows (aliases 1273..1278, grp=367)
ALIASES      = [1273, 1274, 1275, 1276, 1277, 1278]
ROW_VAS      = {a: ROWS_BASE + i * ROW_BYTES for i, a in enumerate(ALIASES)}

LEAF_TITLE   = "Camera Arcade"
ROW_LABELS   = [
    "Off",
    "Mini-DOOM 3D",
    "Digital Rain",
    "Rain Over LiveView",
    "Cinema Snake",
    "Lens Breakout",
]

# Reserved sibling Wave 31/32/33 leaves (strictly disjoint!)
PEER_RESERVED_LEAVES = (
    0x05AAEA10,  # pro_audio_lab
    0x05AAE590,  # cinema_vitals
    0x05AA76F0,  # cine_fiz_cue
    0x05A9EA48,  # session_snap
    0x05A9E988,  # shutter_sound
    0x05A19C10,  # hw_cinema_ctrl
    0x059C1A50,  # lang_unlock
    0x05AC0618,  # raw_stack
    0x05AB8C10,  # ghost_overlay
    0x05A98018,  # w33 menu_icons_ux (didx=0x0171)
    0x05A12048,  # w33 ultra_hdr     (didx=0x0175)
    0x05ADDDD8,  # w33 auto_recog    (didx=0x00A8)
    0x05AE95C0,  # w33 focus_hold    (didx=0x0268)
    0x05AA7030,  # w33 lens_unfilter (didx=0x03B8)
    0x05AB8B50,  # w33 ibis_assist   (didx=0x02A6)
)

# Exclusive AP RX Cave & Upstream Key-Dispatch Hook Site in Ver. 2.01 appFw.so
# (Strictly disjoint from menu_icons_ux @ 0x01E79E88 / 0x01655C00, swipe_clean_ui @ 0x01655500,
#  focus_rack @ 0x01E79E7C / 0x01656750, shutter_dial @ 0x01E79D64 / 0x01656B00, and all 517 headers!)
CAVE_VA                  = 0x01655400
CAVE_MAX                 = 256         # 0x01655400..0x016554FF (strictly below swipe_clean_ui @ 0x01655500)
HOOK_KEY_DISPATCH        = 0x0179A20C  # Single callsite `bl #0x01E7A054` in main UI event loop 0x01799E8C
HOOK_KEY_DISPATCH_STOCK  = 0x941B7F92  # bl #0x01E7A054
HOOK_KEY_DISPATCH_TARGET = 0x01E7A054  # presenter_controller_manager::onKeyEvent
HOOK_KEY_TARGET_PROL0    = 0xD111C3FF  # sub sp, sp, #0x470

HOOK_TOUCH_PREP          = 0x0179A0C8  # Single callsite `bl #0x01794F30` raw 0x270 capacitive touch prep
HOOK_TOUCH_PREP_STOCK    = 0x97FFEB9A  # bl #0x01794F30
HOOK_TOUCH_PREP_TARGET   = 0x01794F30  # raw touch event prep -> KeyEvent + TouchOperation gate
HOOK_TOUCH_TARGET_PROL0  = 0xA9B87BFD  # stp x29, x30, [sp, #-0x80]!

# Verified Ver. 2.01 appFw.so & libObj.so VAs (100% Capstone-disassembled!)
APPFW_DLSYM              = 0x0165E810
APPFW_SYSTEM_MODE        = 0x0285F040
APPFW_SYSMODE_OFF        = 0x07E5D428
APPFW_REC_STATUS_FN      = 0x0285C1E0
APPFW_REC_STATUS_OFF     = 0x07E54C38
APPFW_SCRMGR_PTR         = 0x075B1BB0
APPFW_SCRMGR_GETID       = 0x01E4BA34
APPFW_SCRMGR_TOPID       = 0x01E4BD4C
APPFW_DRAW_STATE_B_FN    = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT   = 0x05B884E0
APPFW_DRAW_STATE_B_OFF   = 0x05C1EFE0
APPFW_CPW_INST           = 0x017937FC  # Verified Ver. 2.01 osd_transfer_sender::getInstance()
APPFW_CPW_HIDE           = 0x01793BB4  # Verified Ver. 2.01 osd_transfer_sender::hideCpWidget(mgr, 1/0)
APPFW_ADF_REQUEST        = 0x034C7D98  # Verified Ver. 2.01 adf_sys_request speaker SFX IPC (0 NVRAM!)
APPFW_GETTER_SILENT_MODE = 0x028680BC  # Verified Ver. 2.01 Silent Mode getter
APPFW_SILENT_MODE_OFF    = 0x07E6F140  # 0=SILENT_ON (muted), 1=SILENT_OFF (audible)
APPFW_GETTER_AUDIO_SIG   = 0x0286CDE8  # Verified Ver. 2.01 Audio Signals getter
APPFW_AUDIO_SIG_OFF      = 0x07E735B8  # 0=ON, 1=SHUTTER_ONLY, 2=OTHER_ONLY, 3=OFF
APPFW_TOUCH_PREP         = 0x01794F30  # Verified Ver. 2.01 raw touch prep
APPFW_GETTER_TOUCH_ORIENT = 0x0289DB00 # Verified Ver. 2.01 vari-angle touch orientation getter
APPFW_TOUCH_ORIENT_OFF   = 0x07F612C8
APPFW_GETTER_MON_FLIP    = 0x02861C74  # Verified Ver. 2.01 monitor selfie-flip getter (4=flipped)
APPFW_MON_FLIP_OFF       = 0x07E670D8

LIBOBJ_INST              = 0x00174F78
LIBOBJ_MKTEXT            = 0x0012459C
LIBOBJ_IMPL              = 0x002EC9B8
LIBOBJ_INFRA_GETINST     = 0x000CD77C
LIBOBJ_INFRA_INST_PTR    = 0x002EB6F8
LIBOBJ_INFRA_FINDIDX     = 0x000CE77C
LIBOBJ_INFRA_GETCACHE    = 0x000CE7D0
LIBOBJ_WS_GETINST        = 0x0017B1F4
LIBOBJ_WS_PTR_PTR        = 0x0027D140
LIBOBJ_WS_MOUSE_POS      = 0x0017BD40
LIBOBJ_WS_MOUSE_ST       = 0x0017BD68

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

# Embedded freestanding Level 36/37/38 loader C source (staged cleanly in temp dir during build)
LOADER_C_SRC = r"""/*
 * arcade_optin_loader.c -- Freestanding Level 36/37/38 Loader for `arcade_optin_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 im.elf (euid 0)
 * Strict M11 banner, 0 pwrite64 in L36, 0 FP/SIMD regs, 0 LSE, guaranteed L38 teardown & 2-frame wipe!
 */
#ifndef LEVEL
#error "LEVEL must be 36, 37, or 38"
#endif
#if LEVEL < 36 || LEVEL > 38
#error "LEVEL must be 36, 37, or 38"
#endif
#ifndef PB_H
#error "define -DPB_H pointing to expected_pb_arcade_optin_c2_v1.h"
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
_Static_assert(PB_BLOCK_BYTES >= 0x40, "arcade_optin block header");

#define RESULT_PATH            "/tmp_wbshd/readcheck_result.txt"
#define DATA_MEM_BYTES         4096ULL

#define HDR_OFF_TEARDOWN       0x38ULL
#define STATE_OFF_SHUTDOWN     0x1CULL
#define STATE_OFF_WORKER_STATE 0x20ULL
#define STATE_OFF_MODE         0x24ULL
#define STATE_OFF_PHASE        0x28ULL
#define STATE_OFF_READY_SEQ    0x2CULL
#define STATE_OFF_TEARDOWN_OK  0x4CULL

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

static i64 sys_open(const char *p, int fl, int m)   { return sc(NR_openat, AT_FDCWD_, (i64)p, fl, m, 0, 0); }
static i64 sys_close(int fd)                        { return sc(NR_close, fd, 0, 0, 0, 0, 0); }
static i64 sys_read(int fd, void *b, u64 n)         { return sc(NR_read, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_write(int fd, const void *b, u64 n)  { return sc(NR_write, fd, (i64)b, (i64)n, 0, 0, 0); }
static i64 sys_geteuid(void)                        { return sc(NR_geteuid, 0, 0, 0, 0, 0, 0); }
#if LEVEL == 37
static i64 sys_munmap(void *p, u64 n)               { return sc(NR_munmap, (i64)p, (i64)n, 0, 0, 0, 0); }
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

__attribute__((noinline)) static void puts_(const char *s) {
    u64 n = 0;
    while (s[n]) n++;
    out_raw(s, n);
}

__attribute__((noinline)) static void putnum(i64 v) {
    char tmp[24], rev[24];
    u64 u;
    if (v < 0) { puts_("-"); u = (u64)(-(v + 1)) + 1ULL; } else { u = (u64)v; }
    if (u == 0) { puts_("0"); return; }
    u32 n = 0;
    while (u > 0 && n < 22u) { tmp[n++] = (char)('0' + (u % 10u)); u /= 10u; }
    for (u32 i = 0; i < n; i++) rev[i] = tmp[n - 1u - i];
    out_raw(rev, n);
}

__attribute__((noinline)) static void puthex(const u8 *b, u64 n) {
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

__attribute__((noinline)) static void pb_x(u64 v) {
    u8 be[8];
    int k = 0;
    for (int i = 0; i < 8; i++) be[i] = (u8)(v >> (8 * (7 - i)));
    while (k < 7 && !be[k]) k++;
    puts_("0x");
    puthex(be + k, (u64)(8 - k));
}

__attribute__((noinline)) static int pb_eq(const u8 *a, const u8 *b, u64 n) {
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

static int pb_is_our_block(u64 at) {
    u8 head[64], tail[16];
#if LEVEL == 37
    const u8 *ref_head = pb_block;
    const u8 *ref_tail = pb_block + PB_BLOCK_BYTES - 16ULL;
#else
    const u8 *ref_head = pb_block_head64;
    const u8 *ref_tail = pb_block_tail16;
#endif
    if ((at & 0xFFFULL) != 0 || at < 0x10000ULL) return 0;
    if (!pb_rd(at, head, 64)) return 0;
    if (!pb_eq(head, ref_head, 8)) return 0;
    if (!pb_eq(head + 24, ref_head + 24, 40)) return 0;
    u64 base = 0, data = 0;
    for (int i = 0; i < 8; i++) {
        base |= ((u64)head[8 + i]) << (8 * i);
        data |= ((u64)head[16 + i]) << (8 * i);
    }
    if (base != pb_lo || data < 0x10000ULL || (data & 0xFFFULL) != 0) return 0;
    if (!pb_rd(at + PB_BLOCK_BYTES - 16ULL, tail, 16)) return 0;
    return pb_eq(tail, ref_tail, 16);
}

#if LEVEL != 36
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

__attribute__((noinline)) static int pb_put(const char *tag, u64 off, u64 at, const void *src, u64 len, int undo) {
    u8 rb[16];
    if (!pb_wr(at, src, len)) {
        puts_(undo ? "  !! undo failed for " : "  !! write/readback failed for ");
        puts_(tag); pb_x(off); puts_("\n");
        return 0;
    }
    if (off < 0x37041A0ULL) {
        flush_icache_range(at, len);
    }
    if (!pb_rd(at, rb, len) || !pb_eq(rb, (const u8 *)src, len)) {
        puts_(undo ? "  !! undo failed for " : "  !! write/readback failed for ");
        puts_(tag); pb_x(off); puts_("\n");
        return 0;
    }
    return 1;
}
#endif

#if LEVEL == 37
static int pb_make_block(void) {
    u64 page_sz = (PB_BLOCK_BYTES + 4095ULL) & ~4095ULL;
    i64 data_p = sc(NR_mmap, 0, (i64)DATA_MEM_BYTES, 3, 0x22, -1, 0);
    if (data_p < 0 || (u64)data_p < 0x10000ULL) {
        puts_("  !! mmap data_mem failed\n");
        return 0;
    }
    i64 code_p = sc(NR_mmap, 0, (i64)page_sz, 7, 0x22, -1, 0);
    if (code_p < 0 || (u64)code_p < 0x10000ULL) {
        (void)sys_munmap((void *)data_p, DATA_MEM_BYTES);
        puts_("  !! mmap code_mem failed\n");
        return 0;
    }
    u8 *dst = (u8 *)code_p;
    for (u64 i = 0; i < PB_BLOCK_BYTES; i++) dst[i] = pb_block[i];
    *(volatile u64 *)(dst + 8)  = pb_lo;
    *(volatile u64 *)(dst + 16) = (u64)data_p;
    for (u64 a = (u64)dst; a < (u64)dst + page_sz; a += 64ULL) {
        __asm__ volatile("dc cvau, %0" :: "r"(a) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
    for (u64 a = (u64)dst; a < (u64)dst + page_sz; a += 64ULL) {
        __asm__ volatile("ic ivau, %0" :: "r"(a) : "memory");
    }
    __asm__ volatile("dsb ish; isb" ::: "memory");
    pb_block_at = (u64)code_p;
    puts_("mapped block at "); pb_x(pb_block_at); puts_(" data at "); pb_x((u64)data_p); puts_("\n");
    return 1;
}
#endif

#if LEVEL == 38
static void stop_arcade_and_wipe_cleanly(void) {
    if (!pb_block_at) return;
    u64 data_at = 0;
    if (!pb_rd(pb_block_at + 16ULL, &data_at, 8) || data_at < 0x10000ULL) return;
    u32 zero = 0u, one = 1u;
    (void)pb_wr(data_at + STATE_OFF_MODE,      &zero, 4);
    (void)pb_wr(data_at + STATE_OFF_PHASE,     &zero, 4);
    (void)pb_wr(data_at + STATE_OFF_READY_SEQ, &zero, 4);
    (void)pb_wr(data_at + STATE_OFF_SHUTDOWN,  &one,  4);

    for (u32 i = 0u; i < 40u; i++) {
        u32 wst = 0u;
        if (pb_rd(data_at + STATE_OFF_WORKER_STATE, &wst, 4) && wst == 0u) break;
        sys_sleep_ms(20u);
    }

    u32 td_ok = 0u;
    if (!pb_rd(data_at + STATE_OFF_TEARDOWN_OK, &td_ok, 4) || td_ok == 0u) {
        u32 td_off = 0u;
        if (pb_rd(pb_block_at + HDR_OFF_TEARDOWN, &td_off, 4) &&
            td_off >= 0x40u && td_off < PB_BLOCK_BYTES) {
            ((void (*)(void))(pb_block_at + (u64)td_off))();
        }
    }
    sys_sleep_ms(20u);
}
#endif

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
static int pb_check_site(u64 at, const struct pb_site *s, int is_ds, u8 got[16],
                         u64 *n_stock, u64 *n_target, u64 *n_rt, u64 *n_file,
                         u32 *bad_at, int *bad_kind, int *bad) {
    const char *tag = is_ds ? "data" : "seg0";
    if (!pb_rd(at, got, s->len)) {
        l36_emit_site(tag, s->off, s->len, s->kind, PB_UNREAD, 0);
        if (!*bad) { *bad_at = s->off; *bad_kind = 1; }
        *bad = 1;
        return PB_UNREAD;
    }
    if (s->kind == 0) {
        if (pb_eq(got, s->stock, s->len)) {
            l36_emit_site(tag, s->off, s->len, s->kind, PB_STOCK, got);
            return PB_STOCK;
        }
        l36_emit_site(tag, s->off, s->len, s->kind, PB_OTHER, got);
        if (!*bad) { *bad_at = s->off; *bad_kind = 2; }
        *bad = 1;
        return PB_OTHER;
    }
    if (s->kind == 2) {
        if (pb_eq(got, s->stock, s->len)) {
            l36_emit_site(tag, s->off, s->len, s->kind, PB_STOCK, got);
            (*n_file)++;
            return PB_STOCK;
        }
        if (s->len == 4u && got[3] == 1u) {
            l36_emit_site(tag, s->off, s->len, s->kind, PB_TARGET, got);
            (*n_rt)++;
            return PB_TARGET;
        }
        l36_emit_site(tag, s->off, s->len, s->kind, PB_OTHER, got);
        if (!*bad) { *bad_at = s->off; *bad_kind = 3; }
        *bad = 1;
        return PB_OTHER;
    }
    if (pb_eq(got, s->stock, s->len)) {
        l36_emit_site(tag, s->off, s->len, s->kind, PB_STOCK, got);
        (*n_stock)++;
        return PB_STOCK;
    }
    if (pb_eq(got, s->changed, s->len)) {
        l36_emit_site(tag, s->off, s->len, s->kind, PB_TARGET, got);
        (*n_target)++;
        return PB_TARGET;
    }
    l36_emit_site(tag, s->off, s->len, s->kind, PB_OTHER, got);
    if (!*bad) { *bad_at = s->off; *bad_kind = 3; }
    *bad = 1;
    return PB_OTHER;
}
#else
static int pb_check_site(u64 at, const struct pb_site *s, int is_ds, u8 got[16],
                         u64 *n_stock, u64 *n_target, u64 *n_rt, u64 *n_file,
                         u32 *bad_at, int *bad_kind, int *bad) {
    if (!pb_rd(at, got, s->len)) {
        puts_("  UNREAD "); puts_(is_ds ? "data " : "seg0 "); pb_x(s->off); puts_("\n");
        if (!*bad) { *bad_at = s->off; *bad_kind = 1; }
        *bad = 1;
        return PB_UNREAD;
    }
    if (s->kind == 0) {
        if (pb_eq(got, s->stock, s->len)) return PB_STOCK;
        puts_("  GUARD MISMATCH "); puts_(is_ds ? "data " : "seg0 "); pb_x(s->off);
        puts_(" got="); puthex(got, s->len); puts_("\n");
        if (!*bad) { *bad_at = s->off; *bad_kind = 2; }
        *bad = 1;
        return PB_OTHER;
    }
    if (s->kind == 2) {
        if (pb_eq(got, s->stock, 4)) { (*n_file)++; return PB_STOCK; }
        if (got[3] == 1u) { (*n_rt)++; return PB_TARGET; }
        puts_("  LABEL MISMATCH "); pb_x(s->off); puts_(" got="); puthex(got, 4); puts_("\n");
        if (!*bad) { *bad_at = s->off; *bad_kind = 3; }
        *bad = 1;
        return PB_OTHER;
    }
    if (pb_eq(got, s->stock, s->len))   { (*n_stock)++;  return PB_STOCK; }
    if (pb_eq(got, s->changed, s->len)) { (*n_target)++; return PB_TARGET; }
    puts_("  SITE MISMATCH "); puts_(is_ds ? "data " : "seg0 "); pb_x(s->off);
    puts_(" got="); puthex(got, s->len); puts_("\n");
    if (!*bad) { *bad_at = s->off; *bad_kind = 3; }
    *bad = 1;
    return PB_OTHER;
}
#endif

static void pb_run(void) {
    const u64 n_s0 = PB_N_S0, n_ds = PB_N_DS, n_p = PB_N_PTR;
    static u8 st_s0[PB_MAX], st_ds[PB_MAX], st_p[PB_MAX];
    static u8 pb_got_ds[PB_MAX][16];
    u64 n_stock = 0, n_target = 0, n_runtime = 0, n_file = 0, p_stock = 0;
    (void)p_stock;
    int bad = 0, bad_kind = 0;
    u32 bad_at = 0;

    for (u64 i = 0; i < n_s0; i++) {
        u8 got[16];
        st_s0[i] = (u8)pb_check_site(pb_lo + pb_s0[i].off, &pb_s0[i], 0, got,
                                     &n_stock, &n_target, &n_runtime, &n_file,
                                     &bad_at, &bad_kind, &bad);
    }

    for (u64 i = 0; i < n_ds; i++) {
        u64 mlo = 0, mhi = 0, mf = 0;
        char mp[8];
        u64 at = pb_lo + pb_ds[i].off;
        if (!pb_maps_lib("", 0, at, pb_ds[i].len, &mlo, &mhi, &mf, mp) ||
            (mf + (at - mlo)) != (u64)pb_ds_foff[i]) {
#if LEVEL == 36
            l36_emit_site("data", pb_ds[i].off, pb_ds[i].len, pb_ds[i].kind, PB_UNREAD, 0);
#else
            puts_("  DATA MAP MISMATCH @ "); pb_x(pb_ds[i].off); puts_("\n");
#endif
            if (!bad) { bad_at = pb_ds[i].off; bad_kind = 8; }
            st_ds[i] = PB_UNREAD; bad = 1;
            continue;
        }
        st_ds[i] = (u8)pb_check_site(at, &pb_ds[i], 1, pb_got_ds[i],
                                     &n_stock, &n_target, &n_runtime, &n_file,
                                     &bad_at, &bad_kind, &bad);
    }

#if LEVEL == 36
    for (u64 i = 0; i < n_p; i++) {
        u64 mlo = 0, mhi = 0, mf = 0, got = 0;
        char mp[8];
        u64 at = pb_lo + (u64)pb_ptr[i].va;
        u64 exp_stock = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        u32 noff = pb_ptr[i].new_off;
        if (!pb_maps_lib("", 0, at, 8, &mlo, &mhi, &mf, mp) ||
            (mf + (at - mlo)) != (u64)pb_ptr[i].foff || !pb_rd(at, &got, 8)) {
            l36_emit_ptr(pb_ptr[i].va, PB_UNREAD, 0ULL);
            if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 1; }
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
        u64 mlo = 0, mhi = 0, mf = 0, got = 0;
        char mp[8];
        u64 at = pb_lo + (u64)pb_ptr[i].va;
        u64 exp_stock = pb_ptr[i].old_target ? (pb_lo + (u64)pb_ptr[i].old_target) : 0ULL;
        u32 noff = pb_ptr[i].new_off;
        if (!pb_maps_lib("", 0, at, 8, &mlo, &mhi, &mf, mp) ||
            (mf + (at - mlo)) != (u64)pb_ptr[i].foff || !pb_rd(at, &got, 8)) {
            puts_("  PTR UNREAD @ "); pb_x(pb_ptr[i].va); puts_("\n");
            if (!bad) { bad_at = pb_ptr[i].va; bad_kind = 1; }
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
            puts_("\n  arcade_optin: mode="); putnum(dw[9]);
            puts_(" phase="); putnum(dw[10]); puts_(" rseq="); putnum(dw[11]);
            puts_(" mmap="); putnum(dw[12]); puts_(" exit="); putnum(dw[13]);
            puts_(" frames="); putnum(dw[14]); puts_(" score="); putnum(dw[16]);
            puts_(" hi="); putnum(dw[17]); puts_(" inp="); putnum(dw[18]);
            {
                u32 tw[3] = {0u, 0u, 0u};
                if (pb_rd(data_at + 0x104ULL, tw, sizeof(tw))) {
                    puts_(" tch="); putnum(tw[0]);
                    puts_(" mv="); putnum(tw[1]);
                    puts_(" tst="); putnum(tw[2]);
                }
            }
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
    for (u64 i = 0; i < PB_MAX; i++) { done_s0[i] = 0; done_ds[i] = 0; done_p[i] = 0; }
    int failed = 0;

#if LEVEL == 37
    /* Ordered apply: block -> ptrs (LEAF_VA+0xA8 live!) -> data/RELRO -> seg0 (cave FIRST, hook LAST!) */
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
    /* Exact reverse put-back: stop/wipe -> hook restored FIRST -> 40 ms drain -> cave restored -> data -> ptrs! */
    stop_arcade_and_wipe_cleanly();
    int hook_drained = 0;
    for (u64 k = 0; k < n_s0 && !failed; k++) {
        u64 i = n_s0 - 1u - k;
        if (pb_s0[i].kind == 1 && st_s0[i] == PB_TARGET) {
            done_s0[i] = 1;
            failed = !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].stock, pb_s0[i].len, 0);
            if (!failed && !hook_drained && pb_s0[i].off == 0x0179A0C8u) {
                sys_sleep_ms(40u);
                hook_drained = 1;
            }
        }
    }
    if (!hook_drained) sys_sleep_ms(20u);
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
static void arcade_optin_loader_ctor(void) {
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


def enc_bl_a64(pc: int, target: int) -> bytes:
    delta = target - pc
    assert (delta & 3) == 0 and -(1 << 27) <= delta < (1 << 27), f"BL out of range: 0x{pc:x} -> 0x{target:x}"
    return struct.pack("<I", 0x94000000 | ((delta >> 2) & 0x03FFFFFF))


def audit_obj_zero_abs64(obj_path: Path):
    """Pre-objcopy ELF64 .rela.* gate: forbid R_AARCH64_ABS64 (257), R_AARCH64_RELATIVE (1027), .data.rel.ro!"""
    ob = obj_path.read_bytes()
    e_shoff, = struct.unpack_from("<Q", ob, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", ob, 0x3A)
    shstr_off, = struct.unpack_from("<Q", ob, e_shoff + e_shstr * e_shent + 24)
    bad_relocs = []
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, _, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", ob, sh)
        nm = ob[shstr_off + sh_name : ob.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if ".data.rel.ro" in nm and sh_sz > 0:
            raise AssertionError(f"FORBIDDEN section {nm} ({sh_sz} B) in {obj_path.name}!")
        if sh_type == 4 and not nm.startswith((".rela.debug", ".rela.eh_frame")):  # SHT_RELA on allocatable sections
            es = sh_entsz or 24
            for off in range(sh_off, sh_off + sh_sz, es):
                r_off, r_info, r_add = struct.unpack_from("<QQq", ob, off)
                rtype = r_info & 0xFFFFFFFF
                if rtype in (257, 1027):  # R_AARCH64_ABS64, R_AARCH64_RELATIVE
                    bad_relocs.append((nm, hex(r_off), rtype, hex(r_add)))
    assert not bad_relocs, f"FORBIDDEN ABS64/RELATIVE relocs in {obj_path.name}: {bad_relocs}"


def build_cave(td: Path):
    ld_p = td / "cave.ld"
    ld_p.write_text(f"""
PROVIDE(target_key_dispatch = 0x{HOOK_KEY_DISPATCH_TARGET:x});
PROVIDE(target_touch_prep   = 0x{HOOK_TOUCH_PREP_TARGET:x});
SECTIONS {{
    . = 0x{CAVE_VA:x};
    .text : {{ *(.text*) }}
    /DISCARD/ : {{ *(.comment) *(.eh_frame*) *(.note*) }}
}}
""", encoding="ascii")
    cave_s = _find_src("arcade_optin_cave.S")
    audit_clean_and_zero_nvram(cave_s.read_text(encoding="utf-8"), cave_s.name)
    obj_p = td / "cave.o"
    elf_p = td / "cave.elf"
    bin_p = td / "cave.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-g0",
         "-c", str(cave_s), "-o", str(obj_p)])
    audit_obj_zero_abs64(obj_p)
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
         f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

    eb = elf_p.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 40)
    e_shent, e_shnum, _ = struct.unpack_from("<HHH", eb, 58)
    want = {"cave_start", "cave_code_start", "cave_code_end", "tramp_arcade_key_guard", "tramp_arcade_touch_guard"}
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
    assert code_off == 8 and syms["tramp_arcade_key_guard"] == CAVE_VA + 8
    assert code_end > code_off and ((code_end - code_off) % 4) == 0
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


def build_pool_header(pool_h: Path):
    g_dlsym         = struct.unpack("<4I", appfw.at(APPFW_DLSYM, 16))
    g_sysmode       = struct.unpack("<5I", appfw.at(APPFW_SYSTEM_MODE, 20))
    g_rec_status    = struct.unpack("<5I", appfw.at(APPFW_REC_STATUS_FN, 20))
    g_scrmgr        = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_GETID, 32))
    g_scrmgr_top    = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_TOPID, 32))
    g_draw_state_b  = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))
    g_cpw_inst      = struct.unpack("<4I", appfw.at(APPFW_CPW_INST, 16))
    g_cpw_hide      = struct.unpack("<4I", appfw.at(APPFW_CPW_HIDE, 16))
    g_adf_req       = struct.unpack("<6I", appfw.at(APPFW_ADF_REQUEST, 24))
    g_silent_mode   = struct.unpack("<5I", appfw.at(APPFW_GETTER_SILENT_MODE, 20))
    g_audio_sig     = struct.unpack("<5I", appfw.at(APPFW_GETTER_AUDIO_SIG, 20))
    g_touch_prep    = struct.unpack("<4I", appfw.at(APPFW_TOUCH_PREP, 16))
    g_touch_orient  = struct.unpack("<5I", appfw.at(APPFW_GETTER_TOUCH_ORIENT, 20))
    g_mon_flip      = struct.unpack("<5I", appfw.at(APPFW_GETTER_MON_FLIP, 20))
    g_inst          = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext        = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_infra_getinst = struct.unpack("<8I", libobj.at(LIBOBJ_INFRA_GETINST, 32))
    g_infra_findidx = struct.unpack("<8I", libobj.at(LIBOBJ_INFRA_FINDIDX, 32))
    g_infra_getcache = struct.unpack("<8I", libobj.at(LIBOBJ_INFRA_GETCACHE, 32))
    g_ws_getinst    = struct.unpack("<4I", libobj.at(LIBOBJ_WS_GETINST, 16))
    g_ws_mouse_pos  = struct.unpack("<8I", libobj.at(LIBOBJ_WS_MOUSE_POS, 32))
    g_ws_mouse_st   = struct.unpack("<8I", libobj.at(LIBOBJ_WS_MOUSE_ST, 32))

    assert g_dlsym[3] == 0xD61F0220
    assert g_sysmode[4] == 0xD65F03C0
    assert g_rec_status[4] == 0xD65F03C0
    assert g_draw_state_b[6] == 0xD65F03C0
    assert g_cpw_inst == (0xA9BD7BFD, 0x910003FD, 0xA90153F3, 0xB0023E93), f"Bad CPW_INST: {[hex(w) for w in g_cpw_inst]}"
    assert g_cpw_hide == (0xA9BE7BFD, 0x910003FD, 0xF9000BF3, 0xAA0003F3), f"Bad CPW_HIDE: {[hex(w) for w in g_cpw_hide]}"
    assert g_adf_req[0] == 0xA9BE7BFD, f"Bad ADF_REQUEST prologue[0]: 0x{g_adf_req[0]:08x}"
    assert g_silent_mode[4] == 0xD65F03C0, f"Bad SILENT_MODE getter ret: 0x{g_silent_mode[4]:08x}"
    assert g_audio_sig[4] == 0xD65F03C0, f"Bad AUDIO_SIG getter ret: 0x{g_audio_sig[4]:08x}"
    assert appfw.relative[0x5B54F38] == APPFW_SCRMGR_PTR
    assert appfw.relative[APPFW_DRAW_STATE_B_GOT] == APPFW_DRAW_STATE_B_OFF
    # Verify libObj InfraInput singleton pointer lives inside PT_LOAD[1] BSS!
    assert any(p[3] <= LIBOBJ_INFRA_INST_PTR < p[3] + p[6] for p in libobj.loads)

    # Verify all Ver. 2.01 key codes exist in appFw.so logical->physical mapping table (0x03706E98)
    o_kmap = appfw.va_to_off(0x03706E98)
    log2phy = dict(struct.unpack_from("<II", appfw.buf, o_kmap + i * 8) for i in range(0x2300 // 8))
    expected_keys = {
        0x0002: 0x00000003,  # UP
        0x0004: 0x00000015,  # LEFT
        0x0006: 0x00000030,  # DOWN
        0x000E: 0x00000066,  # CUSTOM (C1)
        0x0013: 0x000001AB,  # MENU
        0x0014: 0x000001AC,  # ENTER (Center)
        0x0016: 0x000001AF,  # RIGHT
        0x001C: 0x000001F0,  # STARTSTOP (REC)
        0x0022: 0x000001F7,  # PLAY
        0x0023: 0x000001F8,  # DELETE (Trash/C2)
        0x00DF: 0x000070E7,  # CUSTOM2 (C2)
        0x02D8: 0x10000000,  # KURU_LEFT
        0x02D9: 0x10000001,  # KURU_RIGHT
        0x02DA: 0x10000003,  # WHEEL_LEFT
        0x02DB: 0x10000004,  # WHEEL_RIGHT
        0x02E0: 0x10000009,  # WHEEL2_LEFT
        0x02E1: 0x1000000A,  # WHEEL2_RIGHT
        0x02EA: 0x10000016,  # REAR_DIAL signed
        0x02F5: 0x1000001C,  # FRONT_DIAL signed
        0x02F6: 0x1000001D,  # CONTROL_WHEEL signed
        0x0024: 0x000001F9,  # DISP
        0x0046: 0x0000704F,  # ISO
        0x008A: 0x00007092,  # DRIVE
        0x0090: 0x00007098,  # WB
        0x008D: 0x00007095,  # FN
        0x0087: 0x00007090,  # AEL
        0x02D7: 0x0F000004,  # AF-ON
        0x001D: 0x000001F1,  # S1 Half-Shutter (PASS)
        0x000F: 0x000000A7,  # S2 Full-Shutter (PASS)
        0x0000: 0x00000001,  # SLIKEY_POWER (PASS)
        0x0001: 0x00000002,  # TACT_POWER (PASS)
        0x002A: 0x00007025,  # MODE_DIAL (PASS)
    }
    for log_id, phy_kc in expected_keys.items():
        assert log2phy.get(log_id) == phy_kc, f"Key map mismatch: log=0x{log_id:x} got {log2phy.get(log_id)} != 0x{phy_kc:x}"

    # Verify Ver. 2.01 upstream key-event dispatch callsite & target prologue
    assert appfw.u32(HOOK_KEY_DISPATCH) == HOOK_KEY_DISPATCH_STOCK, (
        f"0x{HOOK_KEY_DISPATCH:08x} != 0x{HOOK_KEY_DISPATCH_STOCK:08x}"
    )
    assert appfw.u32(HOOK_KEY_DISPATCH_TARGET) == HOOK_KEY_TARGET_PROL0, (
        f"0x{HOOK_KEY_DISPATCH_TARGET:08x} != 0x{HOOK_KEY_TARGET_PROL0:08x}"
    )
    assert appfw.u32(HOOK_TOUCH_PREP) == HOOK_TOUCH_PREP_STOCK, (
        f"0x{HOOK_TOUCH_PREP:08x} != 0x{HOOK_TOUCH_PREP_STOCK:08x}"
    )
    assert appfw.u32(HOOK_TOUCH_PREP_TARGET) == HOOK_TOUCH_TARGET_PROL0, (
        f"0x{HOOK_TOUCH_PREP_TARGET:08x} != 0x{HOOK_TOUCH_TARGET_PROL0:08x}"
    )
    assert g_touch_orient[4] == 0xD65F03C0 and g_mon_flip[4] == 0xD65F03C0
    assert g_ws_getinst[3] == 0xD65F03C0 and libobj.relative.get(LIBOBJ_WS_PTR_PTR) == 0x002EC9E0

    assert LEAF_VA not in PEER_RESERVED_LEAVES, f"Donor leaf {hex(LEAF_VA)} collides with peer set!"

    # Build-time anti-leak proof over ALL 1,425 leaves, 112 containers, and 8 menu tabs:
    found_master = False
    for off in range(0x51C1858, 0x51C7168, 16):
        didx, ptr = struct.unpack_from("<QQ", appfw.at(off, 16))
        if didx == LEAF_DIDX:
            assert ptr == LEAF_VA and appfw.relative[off + 8] == LEAF_VA
            found_master = True
            break
    assert found_master, f"Missing didx 0x{LEAF_DIDX:x} in master table!"

    for t in range(8):
        tva = 0x051DF8C8 + t * 0x2B30
        ng = appfw.u32(tva + 0x10)
        for g in range(ng):
            gva = tva + 0x18 + g * 0x2E0
            ni = appfw.u32(gva + 0x08)
            for it in range(ni):
                iva = gva + 0x10 + it * 24
                assert appfw.relative.get(iva + 8, 0) != LEAF_VA, f"Leaf {hex(LEAF_VA)} found in Tab {t} G{g:02d}!"

    refs = sorted(ro for ro, ra in appfw.relative.items() if ra == LEAF_VA)
    assert refs == [0x051C2DA0, 0x05A602C0], f"Unexpected reloc refs to 0x{LEAF_VA:x}: {[hex(r) for r in refs]}"
    assert appfw.u16(LEAF_PARENT + 0x4C) == 0 and appfw.u16(LEAF_PARENT + 0x4E) == 0, (
        "Parent container 0x05A60218 (cid=0x016E) must be 100% dead!"
    )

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
            assert len9 == 0, f"LIVE-LEAF ROW LEAK: alias {a} owned by LIVE leaf!"
            for cid, c_en9, c_v4e in leaf_cont_en9.get(lva, []):
                assert c_en9 == 0 and c_v4e == 0, f"LIVE-CONTAINER LEAK: cont {hex(cid)} v4c={c_en9} v4e={c_v4e}!"
    print("  Anti-Leak Build Proof PASSED: leaf 0x05A980D8 (didx=0x0172, grp=367, sid=0x060E) & first 6 native rows "
          "0x05A8C638..0x05A8C9D0 are 100% exclusive dead-owner (in_tab=0, 0 RB-tree rebinds, 0 live-leaf leaks)!")

    ec_map = {}
    for k in range(1425):
        g_id, d_id = struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)
        ec_map[g_id] = d_id
    assert ec_map.get(LEAF_GRP) == LEAF_DIDX, f"ENTER-commit[{LEAF_GRP}] != 0x{LEAF_DIDX:x}"

    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x03DD2960 + 8 * k)
        if a in ROW_VAS:
            grp[a] = g
    assert grp == {a: LEAF_GRP for a in ALIASES}, f"Expected all 6 aliases natively in grp={LEAF_GRP}, got {grp}"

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
    assert ROW_LABELS[0] == "Off", "Row 0 MUST be plain 'Off' with no parentheticals!"

    lines = [
        f"/* Auto-generated by build_arcade_optin_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define ARCADE_NLABELS            {len(labels)}u",
        f"#define APPFW_DLSYM               0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_SYSTEM_MODE         0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF         0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_REC_STATUS_FN       0x{APPFW_REC_STATUS_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF      0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR          0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID        0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID        0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN     0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT    0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF    0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_CPW_INST            0x{APPFW_CPW_INST:x}UL",
        f"#define APPFW_CPW_HIDE            0x{APPFW_CPW_HIDE:x}UL",
        f"#define APPFW_ADF_REQUEST         0x{APPFW_ADF_REQUEST:x}UL",
        f"#define APPFW_GETTER_SILENT_MODE  0x{APPFW_GETTER_SILENT_MODE:x}UL",
        f"#define APPFW_SILENT_MODE_OFF     0x{APPFW_SILENT_MODE_OFF:x}UL",
        f"#define APPFW_GETTER_AUDIO_SIG    0x{APPFW_GETTER_AUDIO_SIG:x}UL",
        f"#define APPFW_AUDIO_SIG_OFF       0x{APPFW_AUDIO_SIG_OFF:x}UL",
        f"#define LIBOBJ_INST               0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT             0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL               0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBOBJ_INFRA_GETINST      0x{LIBOBJ_INFRA_GETINST:x}UL",
        f"#define LIBOBJ_INFRA_INST_PTR     0x{LIBOBJ_INFRA_INST_PTR:x}UL",
        f"#define LIBOBJ_INFRA_FINDIDX      0x{LIBOBJ_INFRA_FINDIDX:x}UL",
        f"#define LIBOBJ_INFRA_GETCACHE     0x{LIBOBJ_INFRA_GETCACHE:x}UL",
        f"#define APPFW_TOUCH_PREP          0x{APPFW_TOUCH_PREP:x}UL",
        f"#define APPFW_GETTER_TOUCH_ORIENT 0x{APPFW_GETTER_TOUCH_ORIENT:x}UL",
        f"#define APPFW_TOUCH_ORIENT_OFF    0x{APPFW_TOUCH_ORIENT_OFF:x}UL",
        f"#define APPFW_GETTER_MON_FLIP     0x{APPFW_GETTER_MON_FLIP:x}UL",
        f"#define APPFW_MON_FLIP_OFF        0x{APPFW_MON_FLIP_OFF:x}UL",
        f"#define LIBOBJ_WS_GETINST         0x{LIBOBJ_WS_GETINST:x}UL",
        f"#define LIBOBJ_WS_PTR_PTR         0x{LIBOBJ_WS_PTR_PTR:x}UL",
        f"#define LIBOBJ_WS_MOUSE_POS       0x{LIBOBJ_WS_MOUSE_POS:x}UL",
        f"#define LIBOBJ_WS_MOUSE_ST        0x{LIBOBJ_WS_MOUSE_ST:x}UL",
        f"static const u32 ARCADE_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_INST[7]           = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]         = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SYSMODE[5]        = {{ {fmt_u32(g_sysmode)} }};",
        f"static const u32 G_REC_STATUS[5]     = {{ {fmt_u32(g_rec_status)} }};",
        f"static const u32 G_SCRMGR[8]         = {{ {fmt_u32(g_scrmgr)} }};",
        f"static const u32 G_SCRMGR_TOP[8]     = {{ {fmt_u32(g_scrmgr_top)} }};",
        f"static const u32 G_DRAW_STATE_B[7]   = {{ {fmt_u32(g_draw_state_b)} }};",
        f"static const u32 G_CPW_INST[4]       = {{ {fmt_u32(g_cpw_inst)} }};",
        f"static const u32 G_CPW_HIDE[4]       = {{ {fmt_u32(g_cpw_hide)} }};",
        f"static const u32 G_ADF_REQUEST[6]    = {{ {fmt_u32(g_adf_req)} }};",
        f"static const u32 G_SILENT_MODE[5]    = {{ {fmt_u32(g_silent_mode)} }};",
        f"static const u32 G_AUDIO_SIG[5]      = {{ {fmt_u32(g_audio_sig)} }};",
        f"static const u32 G_INFRA_GETINST[8]  = {{ {fmt_u32(g_infra_getinst)} }};",
        f"static const u32 G_INFRA_FINDIDX[8]  = {{ {fmt_u32(g_infra_findidx)} }};",
        f"static const u32 G_INFRA_GETCACHE[8] = {{ {fmt_u32(g_infra_getcache)} }};",
        f"static const u32 G_TOUCH_PREP[4]     = {{ {fmt_u32(g_touch_prep)} }};",
        f"static const u32 G_TOUCH_ORIENT[5]   = {{ {fmt_u32(g_touch_orient)} }};",
        f"static const u32 G_MON_FLIP[5]       = {{ {fmt_u32(g_mon_flip)} }};",
        f"static const struct arcade_label_slot ARCADE_LABELS[{len(labels)}] = {{",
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
    assert appfw.u32(LEAF_VA + 0x54) == 8
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x90) == 0 and appfw.u64(LEAF_VA + 0x98) == 0

    guards_d = [
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 4),  b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x28, 0, appfw.at(LEAF_VA + 0x28, 2),  b"", LEAF_VA + 0x28 - RW_DELTA),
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

    # Leaf writes: scr24 0x00F0->0x04B7 (+0x24), nrows 8->6 (+0x54), clear stale donor icon (+0x60 -> 0xFFFFFFFF),
    # and flip en9 0->1 (+0x3E) STRICTLY LAST (restored FIRST on L38)!
    leaf_sites = [
        (LEAF_VA + 0x24, 1, struct.pack("<I", 0x000000F0), struct.pack("<I", 0x000004B7), LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x54, 1, struct.pack("<I", 8),          struct.pack("<I", len(ALIASES)), LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x60, 1, appfw.at(LEAF_VA + 0x60, 4),   struct.pack("<I", 0xFFFFFFFF), LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, b"\x00\x00",                   struct.pack("<H", 1),          LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites + row_sites:
        assert appfw.at(va, len(ob)) == ob and ob != nb
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    # Seg0 guards + disjoint AP RX cave (0x01655400..) + single upstream BL hook (0x0179A20C, STRICTLY LAST!)
    pb_s0 = [
        (0x00000000,               0, appfw.buf[:16], b""),
        (APPFW_DLSYM,              0, appfw.at(APPFW_DLSYM, 16), b""),
        (APPFW_DRAW_STATE_B_FN,    0, appfw.at(APPFW_DRAW_STATE_B_FN, 16), b""),
        (HOOK_TOUCH_PREP - 16,     0, appfw.at(HOOK_TOUCH_PREP - 16, 16), b""),
        (HOOK_TOUCH_PREP + 4,      0, appfw.at(HOOK_TOUCH_PREP + 4, 16), b""),
        (HOOK_TOUCH_PREP_TARGET,   0, appfw.at(HOOK_TOUCH_PREP_TARGET, 16), b""),
        (HOOK_KEY_DISPATCH - 16,   0, appfw.at(HOOK_KEY_DISPATCH - 16, 16), b""),
        (HOOK_KEY_DISPATCH + 4,    0, appfw.at(HOOK_KEY_DISPATCH + 4, 16), b""),
        (HOOK_KEY_DISPATCH_TARGET, 0, appfw.at(HOOK_KEY_DISPATCH_TARGET, 16), b""),
    ]
    for off in range(0, len(cave_bytes), 16):
        chunk = cave_bytes[off : off + 16]
        va = CAVE_VA + off
        ob = appfw.at(va, len(chunk))
        assert ob != chunk
        pb_s0.append((va, 1, ob, chunk))

    bl_touch = enc_bl_a64(HOOK_TOUCH_PREP, cave_syms["tramp_arcade_touch_guard"])
    pb_s0.append((HOOK_TOUCH_PREP, 1, appfw.at(HOOK_TOUCH_PREP, 4), bl_touch))
    bl_key = enc_bl_a64(HOOK_KEY_DISPATCH, cave_syms["tramp_arcade_key_guard"])
    pb_s0.append((HOOK_KEY_DISPATCH, 1, appfw.at(HOOK_KEY_DISPATCH, 4), bl_key))

    s0_seen = set()
    for va, k, ob, nb in pb_s0:
        assert appfw.at(va, len(ob)) == ob
        if k == 1:
            assert ob != nb
        for b in range(va, va + len(ob)):
            assert b not in s0_seen, f"pb_s0 self-overlap @ 0x{b:x}"
            s0_seen.add(b)
    assert len(pb_s0) <= 128

    # 17 pb_block pointer slots in PT_GNU_RELRO:
    #   5 Leaf pointers (cond, get, set, commit, avail) + 12 Row pointers (6 x cond + avail)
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
        if va in appfw.relative:
            ot = appfw.relative[va]
        else:
            assert va not in appfw.relocated and appfw.u64(va) == 0
            ot = 0
        ptrs.append((va, va - RW_DELTA, ot, role))

    ds_spans = sorted([(a, len(ob)) for a, _, ob, _, _ in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(ds_spans, ds_spans[1:]):
        assert a + la <= b, f"pb_ds/ptr self-overlap: 0x{a:x}+{la} vs 0x{b:x}"

    return pb_s0, pb_ds, ptrs


def compile_and_test(td: Path, pool_h: Path, cave_bytes: bytes, cave_syms: dict):
    for fn in ("arcade_optin_core.h", "arcade_optin_block.c",
               "ux_toast_bus.h", "test_arcade_optin_v1.c"):
        txt = _find_src(fn).read_text(encoding="utf-8")
        audit_clean_and_zero_nvram(txt, fn)
        (td / fn).write_text(txt, encoding="utf-8", newline="\n")
    audit_clean_and_zero_nvram(LOADER_C_SRC, "arcade_optin_loader.c")
    (td / "arcade_optin_pool.h").write_text(pool_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")
    (td / "arcade_optin_cave_bytes.h").write_text(
        f"#define ARCD_HAS_CAVE_BYTES 1\n"
        f"#define ARCD_CAVE_VA        0x{CAVE_VA:x}UL\n"
        f"#define ARCD_TRAMP_KEY_VA    0x{cave_syms['tramp_arcade_key_guard']:x}UL\n"
        f"#define ARCD_TARGET_KEY_VA   0x{HOOK_KEY_DISPATCH_TARGET:x}UL\n"
        f"#define ARCD_TRAMP_TOUCH_VA  0x{cave_syms['tramp_arcade_touch_guard']:x}UL\n"
        f"#define ARCD_TARGET_TOUCH_VA 0x{HOOK_TOUCH_PREP_TARGET:x}UL\n"
        f"static const unsigned char ARCD_CAVE_BYTES[{len(cave_bytes)}] = {{ {hx(cave_bytes)} }};\n",
        encoding="ascii", newline="\n",
    )

    # Step A: Host x86_64 C Unit + Fuzz Test (-O2 -Wall -Wextra -Werror)
    if not _paths.skip_host_tests():
        host_exe = _paths.host_exe(td / "test_arcade_optin_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_arcade_optin_v1.c"), "-o", str(host_exe)])
        previews = [
            ("--preview",          STAGE_PARENT / "doom_preview.ppm",     STAGE_PARENT / "doom_preview.png"),
            ("--preview-rain",     STAGE_PARENT / "rain_preview.ppm",     STAGE_PARENT / "rain_preview.png"),
            ("--preview-snake",    STAGE_PARENT / "snake_preview.ppm",    STAGE_PARENT / "snake_preview.png"),
            ("--preview-breakout", STAGE_PARENT / "breakout_preview.ppm", STAGE_PARENT / "breakout_preview.png"),
        ]
        cli_args = [str(host_exe)]
        for flag, ppm_p, _ in previews:
            cli_args.extend([flag, str(ppm_p)])
        host_out = run(cli_args)
        print("  [HOST x86_64]", host_out.strip().replace("\n", "\n  [HOST x86_64] "))
        assert "ALL " in host_out and "UNIT ASSERTIONS PASSED" in host_out
        def _png_chunk(tag: bytes, data: bytes) -> bytes:
            return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
        for _, ppm_p, png_p in previews:
            if ppm_p.is_file():
                ppm_raw = ppm_p.read_bytes()
                hdr_end = ppm_raw.index(b"\n255\n") + 5
                hdr_toks = ppm_raw[:hdr_end].decode("ascii").split()
                pw, ph = int(hdr_toks[1]), int(hdr_toks[2])
                rgb = ppm_raw[hdr_end:]
                assert len(rgb) == pw * ph * 3, f"Bad PPM payload {len(rgb)} vs {pw*ph*3}"
                scan = b"".join(b"\x00" + rgb[y * pw * 3 : (y + 1) * pw * 3] for y in range(ph))
                png_bytes = (
                    b"\x89PNG\r\n\x1a\n"
                    + _png_chunk(b"IHDR", struct.pack(">IIBBBBB", pw, ph, 8, 2, 0, 0, 0))
                    + _png_chunk(b"IDAT", zlib.compress(scan, 6))
                    + _png_chunk(b"IEND", b"")
                )
                png_p.write_bytes(png_bytes)
                print(f"  [VISUAL PROOF] Wrote {ppm_p.name} ({len(ppm_raw):,} B) & {png_p.name} ({len(png_bytes):,} B, {pw}x{ph})")
    else:
        host_out = "SKIPPED (A7CII_SKIP_HOST_TESTS=1)"
        print("  [SKIP] Host C unit test skipped.")

    # Step B: WSL2 QEMU AArch64 Cortex-A53 Static C Unit + Fuzz Test
    if not _paths.skip_qemu():
        if str(BENCH_DIR) not in sys.path:
            sys.path.insert(0, str(BENCH_DIR))
        import layer1_qemu_harness as L1  # type: ignore
        qemu_bin, _ = L1.ensure_guest_binaries(PY)
        a64_bin = td / "test_arcade_optin_v1_a64"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
             "-DARCD_HAS_CAVE_BYTES=1",
             "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_arcade_optin_v1.c"), "-o", str(a64_bin)])
        qemu_out = run([
            "wsl", "-d", "Ubuntu", "--",
            L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin),
        ])
        print("  [QEMU AARCH64]", qemu_out.strip().replace("\n", "\n  [QEMU AARCH64] "))
        assert "REAL AArch64 CAVE EXEC VERIFIED" in qemu_out
        assert "ALL " in qemu_out and "UNIT ASSERTIONS PASSED" in qemu_out
    else:
        qemu_out = "SKIPPED (A7CII_SKIP_QEMU=1)"
        print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")

    # Step C: Freestanding AArch64 Cortex-A53 Pure-Integer PIC Block
    (td / "link.ld").write_text(
        "ENTRY(arcade_avail)\nSECTIONS {\n  . = 0;\n"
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
        "-mgeneral-regs-only", "-Oz", "-mcmodel=tiny", "-g0",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize", "-fno-unroll-loops",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
        "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-ffunction-sections", "-fdata-sections", "-fmerge-all-constants",
        "-Wall", "-Wextra", "-Werror", "-I", str(td),
    ]
    obj = td / "arcade.o"
    elf = td / "arcade.elf"
    raw = td / "arcade.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "arcade_optin_block.c"), "-o", str(obj)])
    audit_obj_zero_abs64(obj)
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
         f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
         "-Wl,-u,arcade_avail", "-Wl,-u,arcade_cond", "-Wl,-u,arcade_get",
         "-Wl,-u,arcade_set", "-Wl,-u,arcade_commit",
         "-Wl,-u,arcade_worker_main", "-Wl,-u,arcade_render_offbitmap",
         "-Wl,-u,arcade_teardown_sync", "-Wl,-u,arcade_hook_event",
         str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    want = ("arcade_avail", "arcade_cond", "arcade_get", "arcade_set", "arcade_commit",
            "arcade_worker_main", "arcade_render_offbitmap", "arcade_teardown_sync",
            "arcade_hook_event", "__rodata_start")
    syms, sym_sizes = {}, {}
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
                    sym_sizes[snm] = st_size

    assert syms["arcade_avail"] == 0x40
    code = bytearray(raw.read_bytes())
    struct.pack_into("<IIIIIIIIII", code, 0x18,
                     syms["arcade_avail"],
                     syms["arcade_get"],
                     syms["arcade_set"],
                     syms["arcade_commit"],
                     syms["arcade_cond"],
                     len(ALIASES),
                     syms["arcade_worker_main"],
                     syms["arcade_render_offbitmap"],
                     syms["arcade_teardown_sync"],
                     syms["arcade_hook_event"])
    while len(code) % 16:
        code.append(0)
    code_bytes = bytes(code)

    # Capstone PIC / Zero-FP / Zero-LSE / Zero-ADRP / Zero-NVRAM / Lock-Free arcade_get() Audit
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    g0, gsz = syms["arcade_get"], sym_sizes["arcade_get"]
    bad_get = [f"{ins.mnemonic} {ins.op_str}" for ins in md.disasm(code_bytes[g0 : g0 + gsz], g0)
               if ins.mnemonic in ("svc", "bl", "blr")]
    assert not bad_get, f"arcade_get() must be 100% lock-free, saw {bad_get}"

    text_slice = code_bytes[0x40 : syms["__rodata_start"]]
    n_ins = 0
    for ins in md.disasm(text_slice, 0x40):
        n_ins += 1
        assert ins.mnemonic != "adrp", f"FORBIDDEN ADRP @ 0x{ins.address:x}"
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES), f"FORBIDDEN LSE {ins.mnemonic} @ 0x{ins.address:x}"
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_ARITH_PREFIXES), f"FORBIDDEN FP {ins.mnemonic} @ 0x{ins.address:x}"
        assert not FORBIDDEN_FP_SIMD_REG_RE.search(ins.op_str), (
            f"FORBIDDEN FP/SIMD reg in PIC .text @ 0x{ins.address:x}: {ins.mnemonic} {ins.op_str}"
        )
    assert n_ins == len(text_slice) // 4, f"Undecoded insns in PIC .text: {n_ins} vs {len(text_slice)//4}"

    for off in range(0, len(code_bytes) - 3, 4):
        w, = struct.unpack_from("<I", code_bytes, off)
        assert w not in FORBIDDEN_NVRAM_U32, f"FORBIDDEN NVRAM addr 0x{w:08x} @ 0x{off:x}"
    low_b = code_bytes.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok.encode("ascii") not in low_b, f"FORBIDDEN clean-room bytes {tok!r} in pb_block!"

    print(f"  Capstone PIC audit PASSED: {len(code_bytes):,} B ({n_ins} insns, 0 ADRP, 0 LSE, 0 FP-arith, "
          f"0 FP/SIMD regs, 0 NVRAM, 0 ABS64, lock-free get(), e_hook=0x{syms['arcade_render_offbitmap']:x}, "
          f"e_teardown=0x{syms['arcade_teardown_sync']:x}, e_key_hook=0x{syms['arcade_hook_event']:x})")
    return code_bytes, syms, host_out.strip().splitlines()[-1], qemu_out.strip().splitlines()[-1]


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP, f"{so_path.name} exceeds {SO_SIZE_CAP} B: {len(raw)}"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and raw[5] == 1

    verb = {36: "check (read-only)", 37: "apply", 38: "put back"}[level]
    want_banner = f"== level {level}: {verb} the sites of {DESIGN} in appFw.so\n".encode("ascii")
    assert want_banner in raw, f"Missing strict M11 banner {want_banner!r} in {so_path.name}!"
    assert b"appFw.so mapped at " in raw, f"Missing 'appFw.so mapped at ' banner in {so_path.name}!"

    e_shoff, = struct.unpack_from("<Q", raw, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 0x3A)
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    dynstr = b""
    dynsym_sec = dynamic_sec = text_sec = None
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, sh_addr, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".dynstr": dynstr = raw[sh_off : sh_off + sh_sz]
        elif nm == ".dynsym": dynsym_sec = (sh_off, sh_sz)
        elif nm == ".dynamic": dynamic_sec = (sh_off, sh_sz)
        elif nm == ".text": text_sec = (sh_addr, sh_off, sh_sz)
    assert dynamic_sec and text_sec
    soname = ""
    for off in range(dynamic_sec[0], dynamic_sec[0] + dynamic_sec[1], 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 14:
            soname = dynstr[val : dynstr.index(b"\x00", val)].decode("ascii")
        assert tag != 1, f"Unexpected DT_NEEDED in freestanding {so_path.name}"
    assert soname == "libJit.so", f"Wrong DT_SONAME={soname!r}"
    if dynsym_sec:
        for off in range(dynsym_sec[0], dynsym_sec[0] + dynsym_sec[1], 24):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_name and st_shndx == 0:
                snm = dynstr[st_name : dynstr.index(b"\x00", st_name)].decode("ascii")
                raise AssertionError(f"Undefined dynsym {snm} in {so_path.name}")

    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    t_addr, t_off, t_sz = text_sec
    insns = list(md.disasm(raw[t_off : t_off + t_sz], t_addr))
    for idx, ins in enumerate(insns):
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES), f"LSE in {so_path.name}: {ins.mnemonic}"
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_ARITH_PREFIXES), f"FP in {so_path.name}: {ins.mnemonic}"
        assert not FORBIDDEN_FP_SIMD_REG_RE.search(ins.op_str), (
            f"FORBIDDEN FP/SIMD reg in loader {so_path.name} .text @ 0x{ins.address:x}: {ins.mnemonic} {ins.op_str}"
        )
        if level == 36 and ins.mnemonic == "svc":
            window = " | ".join(f"{x.mnemonic} {x.op_str}" for x in insns[max(0, idx - 6) : idx])
            assert "#0x44" not in window and "#68" not in window, f"FORBIDDEN pwrite64 in L36: {window}"
    for off in range(0, len(raw) - 3, 4):
        w, = struct.unpack_from("<I", raw, off)
        assert w not in FORBIDDEN_NVRAM_U32, f"FORBIDDEN NVRAM addr 0x{w:08x} in {so_path.name}"
    low_r = raw.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok.encode("ascii") not in low_r, f"FORBIDDEN clean-room bytes {tok!r} in {so_path.name}!"


def audit_collisions_and_leaks(pb_s0, pb_ds, ptrs):
    ours_write = set()
    ours_guard = set()
    for va, k, ob, _ in pb_s0:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, k, ob, _, _ in pb_ds:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, _, _, _ in ptrs:
        ours_write.update(range(va, va + 8))

    scratch_root = STAGE_PARENT.parent
    scan_roots = [
        KIT_CT6, _paths.HELPER_DIR, _paths.HELPER_PP_DIR,
        MOD_ROOT / "a7cii-open-gate-test",
        MOD_ROOT / "a7cii-open-gate-kit-v1",
        *sorted(scratch_root.glob("build_*")),
    ]
    scanned = 0
    seen_files = set()
    collisions = []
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
        print("  [SKIP] In-builder c2_level_run selftest deferred.")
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
        print("  [SKIP] Optional Layer-1 QEMU coexistence smoke skipped.")
        return {"all_ok": True, "skipped": True}
    if str(BENCH_DIR) not in sys.path:
        sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore

    kit_c2 = KIT_CT6 / "helper_c2"
    kit_h  = KIT_CT6 / "helper"
    kit_pp = KIT_CT6 / "helper_pp"

    apply_steps = [
        {"level": 19, "design": "cinema_lab_c2_v1",       "so_path": kit_c2 / "libJit_c2_level19_cinema_lab_c2_v1.so"},
        {"level": 16, "design": "xpan_cp_c2_v1",          "so_path": kit_c2 / "libJit_c2_level16_xpan_cp_c2_v1.so"},
        {"level": 37, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level37_scope_osd_c2_v1.so"},
        {"level": 37, "design": "frame_guides_c2_v1",     "so_path": kit_c2 / "libJit_c2_level37_frame_guides_c2_v1.so"},
        {"level": 37, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level37_xpan_stills_c2_v1.so"},
        {"level": 37, "design": "digital_slate_c2_v1",    "so_path": kit_c2 / "libJit_c2_level37_digital_slate_c2_v1.so"},
        {"level": 37, "design": "ghost_overlay_c2_v1",    "so_path": kit_c2 / "libJit_c2_level37_ghost_overlay_c2_v1.so"},
        {"level": 19, "design": "swipe_clean_ui_c2_v1",   "so_path": kit_c2 / "libJit_c2_level19_swipe_clean_ui_c2_v1.so"},
        {"level": 37, "design": "focus_rack_c2_v1",       "so_path": kit_c2 / "libJit_c2_level37_focus_rack_c2_v1.so"},
        {"level": 37, "design": "menu_icons_ux_c2_v1",    "so_path": kit_c2 / "libJit_c2_level37_menu_icons_ux_c2_v1.so"},
        {"level": 37, "design": "shutter_sound_c2_v1",    "so_path": kit_c2 / "libJit_c2_level37_shutter_sound_c2_v1.so"},
        {"level": 37, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level37_{DESIGN}.so"},
        {"level": 37, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level37_cinema_lab_label_c2_v1.so"},
    ]
    check36_steps = [
        {"level": 36, "design": s["design"], "so_path": s["so_path"].parent / f"libJit_c2_level36_{s['design']}.so"}
        for s in apply_steps if s["level"] == 37
    ]
    putback_steps = []
    for st in reversed(apply_steps):
        lv_pb = {37: 38, 19: 20, 16: 17}[st["level"]]
        putback_steps.append({
            "level": lv_pb, "design": st["design"],
            "so_path": st["so_path"].parent / f"libJit_c2_level{lv_pb}_{st['design']}.so",
        })

    rep = L1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=(OUT_PP, kit_h, kit_pp),
        test_reapply=True,
        run_menu_walker=True,
    )
    rep_path = OUT_DIR / f"{DESIGN}_layer1_report.json"
    rep_path.write_text(json.dumps(rep, indent=2) + "\n", encoding="utf-8")

    print(f"  Layer-1 Coexistence all_ok          = {rep.get('all_ok')} (WSL {rep.get('wsl_exec_ms')} ms)")
    cbs = rep.get("pb_callbacks", [])
    cb_ok = sum(1 for c in cbs if c.get("ok"))
    print(f"  pb_callbacks                        = {cb_ok}/{len(cbs)} PASS")
    for cb in cbs:
        print(f"    cb leaf={cb.get('leaf_va')} didx={cb.get('didx')} ok={cb.get('ok')} nrows={cb.get('nrows')} "
              f"trans={cb.get('transitions_ok')}/{cb.get('nrows')} rt_lbls={cb.get('row_runtime_labels')}")
    mw  = rep.get("menu_walker", {})
    mlb = rep.get("menu_list_bounds", {})
    lrl = rep.get("live_leaf_row_leaks", {})
    pc  = rep.get("putback_clean", {})
    print(f"  menu_walker.ok                      = {mw.get('ok')} (leaves={mw.get('leaves_walked')}, rows={mw.get('leaf_rows_walked')}, errs={len(mw.get('errors', []))})")
    print(f"  menu_list_bounds.ok                 = {mlb.get('ok')} (max_tab0={mlb.get('max_tab0_group_items')}, errs={len(mlb.get('errors', []))})")
    print(f"  live_leaf_row_leaks.ok              = {lrl.get('ok')} (leaks={len(lrl.get('leaks', []))}, errs={len(lrl.get('errors', []))})")
    print(f"  putback_clean                       = steps={pc.get('steps_ok')}/{pc.get('steps')} appfw_restored={pc.get('appfw_text_restored')} cp_diff={pc.get('cp_diff_bytes')} B")
    for err in mw.get("errors", []) + mlb.get("errors", []) + lrl.get("errors", []) + rep.get("errors", []):
        print("    [ERR]", err)

    assert rep.get("all_ok") is True, f"Layer-1 coexistence smoke failed: {rep.get('errors')}"
    assert mw.get("ok") is True and mlb.get("ok") is True and lrl.get("ok") is True
    assert pc.get("appfw_text_restored") is True and pc.get("cp_diff_bytes") == 0
    ar_cb = [c for c in cbs if int(c.get("didx", "0"), 16) == LEAF_DIDX]
    assert (len(ar_cb) == 1 and ar_cb[0].get("ok") and ar_cb[0].get("transitions_ok") == len(ALIASES)
            and ar_cb[0].get("row_runtime_labels") == len(ALIASES) and ar_cb[0].get("leaf_title_runtime") is True), (
        f"arcade_optin callback check failed: {ar_cb}"
    )
    return rep


def main():
    for d in (OUT_DIR, OUT_PP, OUT_C2, OUT_HELPER, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    print(f"=== Step 1: Verify Ver. 2.01 donor leaf 0x{LEAF_VA:08x} (didx=0x{LEAF_DIDX:04x}, grp={LEAF_GRP}) + Host & QEMU AArch64 tests ===")
    with tempfile.TemporaryDirectory(dir=STAGE_PARENT, prefix="_bld_") as td_s:
        td = Path(td_s)
        cave_bytes, cave_syms = build_cave(td)
        pool_h = td / "arcade_optin_pool.h"
        labels = build_pool_header(pool_h)
        pb_s0, pb_ds, ptrs = build_sites(labels, cave_bytes, cave_syms)
        code_bytes, syms, host_summary, qemu_summary = compile_and_test(td, pool_h, cave_bytes, cave_syms)

        print(f"=== Step 2: Emit expected_pb_{DESIGN}.h & build L36/37/38 .so ===")
        role_off = {
            "avail":  syms["arcade_avail"],
            "cond":   syms["arcade_cond"],
            "get":    syms["arcade_get"],
            "set":    syms["arcade_set"],
            "commit": syms["arcade_commit"],
        }
        blk_sha = hashlib.sha256(code_bytes).hexdigest()
        pb_h = OUT_PP / f"expected_pb_{DESIGN}.h"
        out = [
            f"/* Auto-generated by build_arcade_optin_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, Opt-In --arcade, cave 0x{CAVE_VA:08x}, hook 0x{HOOK_KEY_DISPATCH:08x}, 0 NVRAM). */",
            f'#define PB_DESIGN "{DESIGN}"',
            '#define PB_LIB "appFw.so"',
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
        out.append(f"static const u8 pb_block_head64[64] = {{ {hx(code_bytes[:64])} }};")
        out.append(f"static const u8 pb_block_tail16[16] = {{ {hx(code_bytes[-16:])} }};")
        out.append(f"static const u8 pb_block[{len(code_bytes)}] = {{ /* sha256 {blk_sha[:16]} */")
        for i in range(0, len(code_bytes), 16):
            out.append("    " + hx(code_bytes[i : i + 16]) + ",")
        out.append("};")
        pb_h.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")
        (OUT_HELPER / f"expected_pb_{DESIGN}.h").write_text(pb_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")
        print(f"  Wrote {pb_h} (s0={len(pb_s0)}, ds={len(pb_ds)}, ptr={len(ptrs)}, block={len(code_bytes):,} B)")

        loader_c = td / "arcade_optin_loader.c"
        loader_c.write_text(LOADER_C_SRC.lstrip("\n"), encoding="ascii", newline="\n")

        cc_so = [
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics",
            "-mgeneral-regs-only", "-std=gnu11", "-Oz",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
            "-Wall", "-Wextra", "-Werror",
            "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
            "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
            "-ffunction-sections", "-fdata-sections", "-fmerge-all-constants",
            "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,--gc-sections", "-Wl,-z,norelro", "-Wl,--build-id=none", "-g0", "-s",
            "-Wl,-z,max-page-size=4096",
        ]
        pins = {}
        for lv in (36, 37, 38):
            out_so = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
            run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{pb_h.as_posix()}"',
                         str(loader_c), "-o", str(out_so)])
            audit_built_so(out_so, lv)
            raw = out_so.read_bytes()
            sha = hashlib.sha256(raw).hexdigest()
            print(f"  BUILT STAGED {out_so.name}: {len(raw):,} B (<= {SO_SIZE_CAP:,} B), DT_SONAME=libJit.so, 0 FP/SIMD regs, SHA256={sha}")
            pins[lv] = (sha, len(raw))

    print("=== Step 3: Cross-Module Collision & Static Live-Leaf Anti-Leak Audit ===")
    scanned = audit_collisions_and_leaks(pb_s0, pb_ds, ptrs)

    print("=== Step 4: c2_level_run --selftest (3x 36/36) ===")
    run_selftests(pins)

    print("=== Step 5: Layer-1 QEMU Coexistence Smoke (Full Stack + Menu Walker + Anti-Leak + Bounds + Put-Back) ===")
    l1_rep = run_layer1_coexistence_smoke()

    design_meta = {
        "design": DESIGN,
        "opt_in_flag": "--arcade",
        "default_enabled": False,
        "target": "Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)",
        "library": "appFw.so",
        "magic": f"0x{MAGIC:08x}",
        "magic_ascii": "ARCD",
        "peer_abi_version": 1,
        "donor_leaf_va": f"0x{LEAF_VA:08x}",
        "donor_didx": f"0x{LEAF_DIDX:04x}",
        "donor_grp": LEAF_GRP,
        "donor_sid": f"0x{LEAF_SID:04x}",
        "donor_parent_container_va": f"0x{LEAF_PARENT:08x}",
        "donor_parent_container_cid": "0x016e",
        "donor_parent_vis4c": 0,
        "donor_parent_vis4e": 0,
        "rows_base_va": f"0x{ROWS_BASE:08x}",
        "aliases": ALIASES,
        "rb_tree_rebinds": [],
        "clab_rel_ptrs": [],
        "leaf_title": LEAF_TITLE,
        "labels": ROW_LABELS,
        "rx_cave_va": f"0x{CAVE_VA:08x}",
        "rx_cave_bytes": len(cave_bytes),
        "key_guard_hook_va": f"0x{HOOK_KEY_DISPATCH:08x}",
        "key_guard_target_va": f"0x{HOOK_KEY_DISPATCH_TARGET:08x}",
        "hdr_e_key_hook_off": "0x3c",
        "e_key_hook_val": f"0x{syms['arcade_hook_event']:x}",
        "cp_cave_bytes": 0,
        "nvram_writes": 0,
        "nand_writes": 0,
        "paid_license_touches": 0,
        "ux_toast_src_id": 41,
        "peer_offbitmap_hook": {
            "leaf_va": f"0x{LEAF_VA:08x}",
            "magic": f"0x{MAGIC:08x}",
            "version": 1,
            "hdr_e_avail_off": "0x18",
            "hdr_e_hook_off": "0x34",
            "hdr_e_teardown_off": "0x38",
            "e_hook_val": f"0x{syms['arcade_render_offbitmap']:x}",
            "e_teardown_val": f"0x{syms['arcade_teardown_sync']:x}",
            "signature": "u32 arcade_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm)",
        },
        "input_readonly_proof": {
            "libobj_infra_getinst": f"0x{LIBOBJ_INFRA_GETINST:08x}",
            "libobj_infra_inst_ptr": f"0x{LIBOBJ_INFRA_INST_PTR:08x}",
            "libobj_infra_findidx": f"0x{LIBOBJ_INFRA_FINDIDX:08x}",
            "libobj_infra_getcache": f"0x{LIBOBJ_INFRA_GETCACHE:08x}",
            "appfw_key_map_table": "0x03706e98",
            "appfw_key_name_table": "0x058c1408",
        },
        "pb_block_bytes": len(code_bytes),
        "pb_block_sha256": blk_sha,
        "host_unit_tests": host_summary,
        "qemu_a64_unit_tests": qemu_summary,
        "collision_headers_scanned": scanned,
        "layer1_coexistence_ok": bool(l1_rep.get("all_ok")),
        "layer1_pb_callbacks_pass": f"{sum(1 for c in l1_rep.get('pb_callbacks', []) if c.get('ok'))}/{len(l1_rep.get('pb_callbacks', []))}",
        "levels": {
            str(lv): {"so": f"libJit_c2_level{lv}_{DESIGN}.so", "bytes": sz, "sha256": sha}
            for lv, (sha, sz) in sorted(pins.items())
        },
    }
    design_json = OUT_DESIGNS / f"{DESIGN}.json"
    design_json.write_text(json.dumps(design_meta, indent=2) + "\n", encoding="utf-8")
    audit_clean_and_zero_nvram(design_json.read_text(encoding="utf-8"), design_json.name)

    print(f"\n=== ALL `{DESIGN}` BUILD & LAYER-1 CHECKS PASSED! Output staged in {OUT_DIR} ===")


if __name__ == "__main__":
    main()
