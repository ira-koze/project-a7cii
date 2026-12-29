#!/usr/bin/env python3
"""
build_rec_mag_v1.py -- Build, Host+QEMU ARM64 Unit-Test (+ Real AArch64 Cave Exec),
                       Capstone PIC/ISA Audit, Live-Leaf Anti-Leak & Cross-Header
                       Collision Audit, c2_level_run Selftest & Layer-1 QEMU Smoke
                       for `rec_mag_c2_v1` (Wave 43 Track 1: Live Focus Magnifier
                       During Active Movie Recording, Default-ON Flagship `Tab 0 G01 #17`,
                       opt-out `--no-rec-mag`) on Sony ILCE-7CM2 (Ver. 2.01).

Strictly staged under `.build_work/build_rec_mag_v1/out/` -- ZERO edits to upstream
repo/kit/test trees!

Exclusive Ver. 2.01 Resource Allocation (100% Dead-Owner, 0 Collisions, 0 NVRAM):
  - Donor Leaf : 0x05AB4BC8 (didx=0x059F, grp=1425, sid=0x083D, np=0, in_tab=0,
                 en9=0->1, fn90=1->0, scr=(0x02E1, 0x04B7), stmv=(1,1), nrows=4,
                 4 contiguous native rows 0x05997BD0..0x05997EA8, aliases 4742..4745,
                 0 RB-tree rebinds, 0 live-leaf leaks!)
  - AP RX Cave : 0x01654800..0x016549FF (<= 512 B budget in dead .rela.dyn tail,
                 strictly below swipe_clean_ui @ 0x01654C00), hooking `avail_697`
                 @ 0x01BB60A0 (shared by Menu 0x020D, Custom Key 0x054B, Touch
                 scr0132, & Resume 0x01B41BF0).
  - NATV Bus   : NATV_SRC_REC_MAG = 56u (corner pill with NATV_PF_SHOW_REC in Row 2;
                 100% read-only NATV_KIND_CARD_CENTER CP 0x09->0x65 probe in Row 3).
  - Safety     : 0 NVRAM, 0 NAND, 0 paid licenses, 0 FP/SIMD, 0 ADRP, 0 LSE,
                 0 pwrite64 in L36, lock-free rmag_get(), <= 65,520 B,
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
from pathlib import Path

import capstone as C

sys.dont_write_bytecode = True

LOCAL_EXTRA_DIRS = (_LOCAL_TOOLS / "src", _LOCAL_TOOLS / "tests", _HERE_DIR, _paths.SRC_DIR, _paths.TESTS_DIR)
MOD_ROOT     = _paths.MOD_ROOT
STAGE_PARENT = _paths.work_dir("build_rec_mag_v1")
OUT_DIR      = STAGE_PARENT / "out"
OUT_PP       = OUT_DIR / "helper_pp"
OUT_C2       = OUT_DIR / "helper_c2"
OUT_HELPER   = OUT_DIR / "helper"
OUT_DESIGNS  = OUT_DIR / "designs"

PY           = _paths.PY
APPFW_P      = _paths.APPFW
LIBOBJ_P     = _paths.LIBOBJ
LIBSC_P      = _paths.LIBSENCORE
BENCH_DIR    = MOD_ROOT / "qemu-bench"
KIT_CT6      = _paths.CT6_DIR

DESIGN       = "rec_mag_c2_v1"
MAGIC        = 0x47414D52  # 'RMAG'
RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0
SO_SIZE_CAP  = 65520

# Exclusive 100% Dead-Owner Ver. 2.01 Donor Leaf & 4 Contiguous Native Rows (0 collisions!)
LEAF_VA      = 0x05AB4BC8
LEAF_DIDX    = 0x059F
LEAF_GRP     = 1425
LEAF_SID     = 0x083D
ROWS_BASE    = 0x05997BD0
ALIASES      = [4742, 4743, 4744, 4745]
ROW_VAS      = {a: ROWS_BASE + i * ROW_BYTES for i, a in enumerate(ALIASES)}

LEAF_TITLE   = "REC Focus Mag"
ROW_LABELS   = [
    "Off",
    "REC Punch-In (Auto)",
    "REC Mag + HUD Pill",
    "CP 0x09->0x65 Probe",
]

# Exclusive AP RX Cave & Single Unified Focus Magnifier Availability Hook Site
CAVE_VA               = 0x01654800
CAVE_MAX              = 512         # 0x01654800..0x016549FF (strictly below swipe_clean_ui @ 0x01654C00)
HOOK_AVAIL_697        = 0x01BB60A0  # PRM 0x697 avail (Menu 0x020D + Custom Key 0x054B + Touch + Resume!)
HOOK_AVAIL_697_STOCK  = 0xA9BD7BFD  # stp x29, x30, [sp, #-0x30]!
HOOK_AVAIL_697_RESUME = 0x01BB60A4  # mov x29, sp

# Verified Ver. 2.01 appFw.so, libObj.so & libsencore.so VAs (100% mathematically decoded!)
APPFW_DLSYM            = 0x0165E810
APPFW_SYSTEM_MODE      = 0x0285F040
APPFW_SYSMODE_OFF      = 0x07E5D428
APPFW_REC_STATUS_FN    = 0x0285C1E0
APPFW_REC_STATUS_OFF   = 0x07E54C38
APPFW_SHOOT_MODE_FN    = 0x0287A4D0
APPFW_SHOOT_MODE_OFF   = 0x07E825F0
APPFW_FOCUS_MAG_FN     = 0x02860710
APPFW_FOCUS_MAG_OFF    = 0x07E65678
APPFW_PRM_697_PROP_FN  = 0x02869D40
APPFW_PRM_697_PROP_OFF = 0x07E70BA0
APPFW_PRM_604_PROP_FN  = 0x02868648
APPFW_PRM_604_PROP_OFF = 0x07E6F5F0
APPFW_UVC_MODE_FN      = 0x0288BADC
APPFW_UVC_MODE_OFF     = 0x07EDDBC8
APPFW_SCRMGR_PTR       = 0x075B1BB0
APPFW_SCRMGR_GETID     = 0x01E4BA34
APPFW_SCRMGR_TOPID     = 0x01E4BD4C

LIBOBJ_INST            = 0x00174F78
LIBOBJ_MKTEXT          = 0x0012459C
LIBOBJ_IMPL            = 0x002EC9B8

LIBSC_ALLOC            = 0x0000EDA0
LIBSC_FREE             = 0x0000EFA4
LIBSC_CCACHE           = 0x00013B9C
LIBSC_XFER             = 0x00013D90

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
    "/tmp/",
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
 * rec_mag_loader.c -- Freestanding Level 36/37/38 Loader for `rec_mag_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 im.elf (euid 0)
 * Strict M11 banner, 0 pwrite64 in L36, 0 FP/SIMD regs, 0 LSE, ordered apply & reverse put-back!
 */
#ifndef LEVEL
#error "LEVEL must be 36, 37, or 38"
#endif
#if LEVEL < 36 || LEVEL > 38
#error "LEVEL must be 36, 37, or 38"
#endif
#ifndef PB_H
#error "define -DPB_H pointing to expected_pb_rec_mag_c2_v1.h"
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
_Static_assert(PB_BLOCK_BYTES >= 0x40, "rec_mag block header");

#define RESULT_PATH            "/tmp_wbshd/readcheck_result.txt"
#define DATA_MEM_BYTES         4096ULL

#define HDR_OFF_TEARDOWN       0x38ULL
#define STATE_OFF_SHUTDOWN     0x1CULL
#define STATE_OFF_WORKER_STATE 0x20ULL
#define STATE_OFF_MODE         0x24ULL
#define STATE_OFF_TEARDOWN_OK  0x28ULL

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

static void puts_(const char *s) {
    u64 n = 0;
    while (s[n]) n++;
    out_raw(s, n);
}

static void putnum(i64 v) {
    char tmp[24], rev[24];
    u64 u;
    if (v < 0) { puts_("-"); u = (u64)(-(v + 1)) + 1ULL; } else { u = (u64)v; }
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
    if ((at & 0xFFFULL) != 0 || at < 0x10000ULL) return 0;
    if (!pb_rd(at, head, 64)) return 0;
    if (!pb_eq(head, pb_block, 8)) return 0;
    if (!pb_eq(head + 24, pb_block + 24, 40)) return 0;
    u64 base = 0, data = 0;
    for (int i = 0; i < 8; i++) {
        base |= ((u64)head[8 + i]) << (8 * i);
        data |= ((u64)head[16 + i]) << (8 * i);
    }
    if (base != pb_lo || data < 0x10000ULL || (data & 0xFFFULL) != 0) return 0;
    if (!pb_rd(at + PB_BLOCK_BYTES - 16ULL, tail, 16)) return 0;
    return pb_eq(tail, pb_block + PB_BLOCK_BYTES - 16ULL, 16);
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

static int pb_put(const char *tag, u64 off, u64 at, const void *src, u64 len, int undo) {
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
    flush_icache_range((u64)dst, page_sz);
    pb_block_at = (u64)code_p;
    puts_("mapped block at "); pb_x(pb_block_at); puts_(" data at "); pb_x((u64)data_p); puts_("\n");
    return 1;
}
#endif

#if LEVEL == 38
static void stop_rec_mag_cleanly(void) {
    if (!pb_block_at) return;
    u64 data_at = 0;
    if (!pb_rd(pb_block_at + 16ULL, &data_at, 8) || data_at < 0x10000ULL) return;
    u32 zero = 0u, one = 1u;
    (void)pb_wr(data_at + STATE_OFF_MODE,     &zero, 4);
    (void)pb_wr(data_at + STATE_OFF_SHUTDOWN, &one,  4);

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
            puts_("\n  rec_mag: mode="); putnum(dw[9]);
            puts_(" calls="); putnum(dw[11]); puts_(" lifts="); putnum(dw[12]);
            puts_(" fb="); putnum(dw[13]); puts_(" sq_ref="); putnum(dw[14]);
            puts_(" exits="); putnum(dw[15]); puts_(" probes="); putnum(dw[16]);
            puts_(" cp="); pb_x(dw[17]); puts_(" sm="); putnum(dw[18]);
            puts_(" rec="); putnum(dw[19]);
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
    /* Exact reverse put-back: stop/clear NATV -> hook restored FIRST -> 40 ms drain -> cave -> data -> ptrs! */
    stop_rec_mag_cleanly();
    int hook_drained = 0;
    for (u64 k = 0; k < n_s0 && !failed; k++) {
        u64 i = n_s0 - 1u - k;
        if (pb_s0[i].kind == 1 && st_s0[i] == PB_TARGET) {
            done_s0[i] = 1;
            failed = !pb_put("seg0 site ", pb_s0[i].off, pb_lo + pb_s0[i].off, pb_s0[i].stock, pb_s0[i].len, 0);
            if (!failed && !hook_drained && pb_s0[i].off == 0x01BB60A0u) {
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
static void rec_mag_loader_ctor(void) {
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
            p_ent = struct.unpack_from("<IIQQQQQQ", self.buf, e_phoff + i * e_phent)
            if p_ent[0] == 1:
                self.loads.append(p_ent)
            elif p_ent[0] == 2:
                self.dyn = p_ent
            elif p_ent[0] == 0x6474E552:
                self.relro = p_ent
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
        for seg in self.loads:
            if seg[3] <= va < seg[3] + seg[5]:
                return seg[2] + (va - seg[3])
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
libsc  = Elf64(LIBSC_P)
assert hashlib.sha256(appfw.buf).hexdigest()  == "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
assert hashlib.sha256(libobj.buf).hexdigest() == "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"
assert hashlib.sha256(libsc.buf).hexdigest()  == "3362d4b6e03dc517b04f1eb04d4199ff16d33f6e8f1bfddce657a375778d79e7"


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


def decode_getter_va(elf: Elf64, fn_va: int) -> int:
    """Mathematically decode 5-insn adrp+mov/add+ret Ver. 2.01 getter target VA."""
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    regs = {}
    saw_ret = False
    for ins in md.disasm(elf.at(fn_va, 20), fn_va):
        if ins.mnemonic == "adrp":
            r, imm = ins.op_str.split(", ")
            regs[r] = int(imm.lstrip("#"), 0)
        elif ins.mnemonic == "mov":
            r, imm = ins.op_str.split(", ")
            regs[r] = int(imm.lstrip("#"), 0)
        elif ins.mnemonic == "add":
            parts = [x.strip() for x in ins.op_str.split(",")]
            if len(parts) == 3:
                regs[parts[0]] = regs[parts[1]] + (int(parts[2].lstrip("#"), 0) if parts[2].startswith("#") else regs[parts[2]])
            elif len(parts) == 4 and "lsl #12" in parts[3]:
                regs[parts[0]] = regs[parts[1]] + (int(parts[2].lstrip("#"), 0) << 12)
        elif ins.mnemonic == "ret":
            saw_ret = True
            break
    assert saw_ret and "x0" in regs, f"Could not decode getter @ 0x{fn_va:08x}"
    return regs["x0"]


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
        assert tok not in low, f"FORBIDDEN NVRAM/LICENSE/DB/TMP token {tok!r} in {label}!"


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
        if sh_type == 4 and not nm.startswith((".rela.debug", ".rela.eh_frame")):
            es = sh_entsz or 24
            for off in range(sh_off, sh_off + sh_sz, es):
                r_off, r_info, r_add = struct.unpack_from("<QQq", ob, off)
                rtype = r_info & 0xFFFFFFFF
                if rtype in (257, 1027):
                    bad_relocs.append((nm, hex(r_off), rtype, hex(r_add)))
    assert not bad_relocs, f"FORBIDDEN ABS64/RELATIVE relocs in {obj_path.name}: {bad_relocs}"


def build_cave(td: Path):
    ld_p = td / "cave.ld"
    ld_p.write_text(f"""
PROVIDE(target_avail_697_resume = 0x{HOOK_AVAIL_697_RESUME:x});
SECTIONS {{
    . = 0x{CAVE_VA:x};
    .text : {{ *(.text*) }}
    /DISCARD/ : {{ *(.comment) *(.eh_frame*) *(.note*) }}
}}
""", encoding="ascii")
    cave_s = _find_src("rec_mag_cave.S")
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
    want = {"cave_start", "cave_code_start", "cave_code_end", "tramp_rec_mag_avail"}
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
    assert code_off == 8 and syms["tramp_rec_mag_avail"] == CAVE_VA + 8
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


def build_pool_header(pool_h: Path):
    for fn_va, exp_off, name in (
        (APPFW_SYSTEM_MODE,     APPFW_SYSMODE_OFF,      "SYSTEM_MODE"),
        (APPFW_REC_STATUS_FN,   APPFW_REC_STATUS_OFF,   "REC_STATUS"),
        (APPFW_SHOOT_MODE_FN,   APPFW_SHOOT_MODE_OFF,   "SHOOT_MODE"),
        (APPFW_FOCUS_MAG_FN,    APPFW_FOCUS_MAG_OFF,    "FOCUS_MAG_MODE"),
        (APPFW_PRM_697_PROP_FN, APPFW_PRM_697_PROP_OFF, "PRM_697_PROP"),
        (APPFW_PRM_604_PROP_FN, APPFW_PRM_604_PROP_OFF, "PRM_604_PROP"),
        (APPFW_UVC_MODE_FN,     APPFW_UVC_MODE_OFF,     "UVC_MODE"),
    ):
        got_off = decode_getter_va(appfw, fn_va)
        assert got_off == exp_off, f"Getter {name} @ 0x{fn_va:08x} decoded 0x{got_off:08x} != 0x{exp_off:08x}"

    assert appfw.u32(HOOK_AVAIL_697) == HOOK_AVAIL_697_STOCK, f"Bad avail_697[0]: 0x{appfw.u32(HOOK_AVAIL_697):08x}"
    assert appfw.u32(HOOK_AVAIL_697_RESUME) == 0x910003FD, "Bad avail_697[1] (mov x29, sp)"
    assert appfw.u32(HOOK_AVAIL_697 + 0x1C) == 0x39405014, "Bad avail_697[7] (ldrb w20, [x0, #0x14])"
    avail_refs = sorted(ro for ro, ra in appfw.relative.items() if ra == HOOK_AVAIL_697)
    assert avail_refs == [0x05A11130, 0x05A52098], f"Unexpected avail_697 RELRO refs: {[hex(x) for x in avail_refs]}"

    g_dlsym      = struct.unpack("<4I", appfw.at(APPFW_DLSYM, 16))
    g_sysmode    = struct.unpack("<5I", appfw.at(APPFW_SYSTEM_MODE, 20))
    g_rec_status = struct.unpack("<5I", appfw.at(APPFW_REC_STATUS_FN, 20))
    g_shoot_mode = struct.unpack("<5I", appfw.at(APPFW_SHOOT_MODE_FN, 20))
    g_focus_mag  = struct.unpack("<5I", appfw.at(APPFW_FOCUS_MAG_FN, 20))
    g_prm697_p   = struct.unpack("<5I", appfw.at(APPFW_PRM_697_PROP_FN, 20))
    g_prm604_p   = struct.unpack("<5I", appfw.at(APPFW_PRM_604_PROP_FN, 20))
    g_uvc_mode   = struct.unpack("<5I", appfw.at(APPFW_UVC_MODE_FN, 20))
    g_scrmgr_get = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_GETID, 32))
    g_scrmgr_top = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_TOPID, 32))
    g_inst       = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext     = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_sc_alloc   = struct.unpack("<4I", libsc.at(LIBSC_ALLOC, 16))
    g_sc_free    = struct.unpack("<4I", libsc.at(LIBSC_FREE, 16))
    g_sc_ccache  = struct.unpack("<4I", libsc.at(LIBSC_CCACHE, 16))
    g_sc_xfer    = struct.unpack("<4I", libsc.at(LIBSC_XFER, 16))

    assert g_dlsym[3] == 0xD61F0220
    assert appfw.relative[0x05B54F38] == APPFW_SCRMGR_PTR

    found_master = False
    for off in range(0x051C1858, 0x051C7168, 16):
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
    assert refs == [0x051C6C10], f"Unexpected reloc refs to 0x{LEAF_VA:x}: {[hex(r) for r in refs]}"

    row_owners = {}
    for li in range(1425):
        lent = 0x051C1858 + li * 16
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
    print("  Anti-Leak Build Proof PASSED: leaf 0x05AB4BC8 (didx=0x059F, grp=1425, sid=0x083D, np=0) & 4 native rows "
          "0x05997BD0..0x05997EA8 are 100% exclusive dead-owner (in_tab=0, 0 RB-tree rebinds, 0 live-leaf leaks)!")

    grp_pair = struct.unpack_from("<ii", appfw.at(0x03DF8D40 + LEAF_DIDX * 8, 8))
    assert grp_pair == (LEAF_GRP, LEAF_DIDX), f"ENTER-commit[0x{LEAF_DIDX:x}] = {grp_pair} != ({LEAF_GRP}, {LEAF_DIDX})"

    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x03DD2960 + 8 * k)
        if a in ROW_VAS:
            grp[a] = g
    assert grp == {a: LEAF_GRP for a in ALIASES}, f"Expected all 4 aliases natively in grp={LEAF_GRP}, got {grp}"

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
    assert ROW_LABELS[0] == "Off"

    lines = [
        f"/* Auto-generated by build_rec_mag_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define RMAG_NLABELS           {len(labels)}u",
        f"#define APPFW_DLSYM            0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_SYSTEM_MODE      0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF      0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_REC_STATUS_FN    0x{APPFW_REC_STATUS_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF   0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define APPFW_SHOOT_MODE_FN    0x{APPFW_SHOOT_MODE_FN:x}UL",
        f"#define APPFW_SHOOT_MODE_OFF   0x{APPFW_SHOOT_MODE_OFF:x}UL",
        f"#define APPFW_FOCUS_MAG_FN     0x{APPFW_FOCUS_MAG_FN:x}UL",
        f"#define APPFW_FOCUS_MAG_OFF    0x{APPFW_FOCUS_MAG_OFF:x}UL",
        f"#define APPFW_PRM_697_PROP_FN  0x{APPFW_PRM_697_PROP_FN:x}UL",
        f"#define APPFW_PRM_697_PROP_OFF 0x{APPFW_PRM_697_PROP_OFF:x}UL",
        f"#define APPFW_PRM_604_PROP_FN  0x{APPFW_PRM_604_PROP_FN:x}UL",
        f"#define APPFW_PRM_604_PROP_OFF 0x{APPFW_PRM_604_PROP_OFF:x}UL",
        f"#define APPFW_UVC_MODE_FN      0x{APPFW_UVC_MODE_FN:x}UL",
        f"#define APPFW_UVC_MODE_OFF     0x{APPFW_UVC_MODE_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR       0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID     0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID     0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define LIBOBJ_INST            0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT          0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL            0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBSC_ALLOC            0x{LIBSC_ALLOC:x}UL",
        f"#define LIBSC_FREE             0x{LIBSC_FREE:x}UL",
        f"#define LIBSC_CCACHE           0x{LIBSC_CCACHE:x}UL",
        f"#define LIBSC_XFER             0x{LIBSC_XFER:x}UL",
        f"static const u32 RMAG_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]      = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_SYSMODE[5]    = {{ {fmt_u32(g_sysmode)} }};",
        f"static const u32 G_REC_STATUS[5] = {{ {fmt_u32(g_rec_status)} }};",
        f"static const u32 G_SHOOT_MODE[5] = {{ {fmt_u32(g_shoot_mode)} }};",
        f"static const u32 G_FOCUS_MAG[5]  = {{ {fmt_u32(g_focus_mag)} }};",
        f"static const u32 G_PRM697_P[5]   = {{ {fmt_u32(g_prm697_p)} }};",
        f"static const u32 G_PRM604_P[5]   = {{ {fmt_u32(g_prm604_p)} }};",
        f"static const u32 G_UVC_MODE[5]   = {{ {fmt_u32(g_uvc_mode)} }};",
        f"static const u32 G_SCRMGR_GET[8] = {{ {fmt_u32(g_scrmgr_get)} }};",
        f"static const u32 G_SCRMGR_TOP[8] = {{ {fmt_u32(g_scrmgr_top)} }};",
        f"static const u32 G_INST[7]       = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]     = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SC_ALLOC[4]   = {{ {fmt_u32(g_sc_alloc)} }};",
        f"static const u32 G_SC_FREE[4]    = {{ {fmt_u32(g_sc_free)} }};",
        f"static const u32 G_SC_CCACHE[4]  = {{ {fmt_u32(g_sc_ccache)} }};",
        f"static const u32 G_SC_XFER[4]    = {{ {fmt_u32(g_sc_xfer)} }};",
        f"static const struct rmag_label_slot RMAG_LABELS[{len(labels)}] = {{",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_sites(labels, cave_bytes: bytes, cave_syms: dict):
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u16(LEAF_VA + 0x3E) == 0, "Donor leaf en9 != 0!"
    assert appfw.u32(LEAF_VA + 0x54) == len(ALIASES)
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE
    assert appfw.u32(LEAF_VA + 0x60) == 0xFFFFFFFF
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x90) == 1
    assert appfw.u32(LEAF_VA + 0xBC) == 0x00000B81
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u32(HOOK_AVAIL_697) == HOOK_AVAIL_697_STOCK

    # --- seg0 sites: ELF guard, resume guard, cave chunks FIRST, hook branch LAST! ---
    pb_s0 = [
        (0x00000000,            0, appfw.buf[:16],                     b""),
        (HOOK_AVAIL_697_RESUME, 0, appfw.at(HOOK_AVAIL_697_RESUME, 16), b""),
    ]
    for off in range(0, len(cave_bytes), 16):
        ch = cave_bytes[off : off + 16]
        va = CAVE_VA + off
        st = appfw.at(va, len(ch))
        assert st != ch, f"Cave chunk @ 0x{va:x} matches stock bytes!"
        pb_s0.append((va, 1, st, ch))
    hook_br = enc_b_a64(HOOK_AVAIL_697, cave_syms["tramp_rec_mag_avail"])
    assert len(hook_br) == 4
    pb_s0.append((HOOK_AVAIL_697, 1, struct.pack("<I", HOOK_AVAIL_697_STOCK), hook_br))
    assert len(pb_s0) <= 128, f"PB_N_S0 overflow: {len(pb_s0)}"

    # --- data/RELRO sites: guards (k=0), runtime labels (k=2), writes (k=1) ---
    guards_d = [
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 10), b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x54, 0, appfw.at(LEAF_VA + 0x54, 4),  b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 8),  b"", LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0xBC, 0, appfw.at(LEAF_VA + 0xBC, 4),  b"", LEAF_VA + 0xBC - RW_DELTA),
    ]
    labels_d, writes_d = [], []
    for va_a, va_b, exp_a, exp_b, _ in labels:
        labels_d.append((va_a, 2, struct.pack("<I", exp_a), b"", va_a - RW_DELTA))
        if va_b != va_a:
            labels_d.append((va_b, 2, struct.pack("<I", exp_b), b"", va_b - RW_DELTA))

    for idx, alias in enumerate(ALIASES):
        rva = ROW_VAS[alias]
        assert appfw.in_relro(rva, ROW_BYTES)
        assert struct.unpack_from("<ii", appfw.at(rva, 8))[0:2] == (alias, alias)
        assert appfw.at(rva + 0x1C, 2) == b"\x01\x01"
        assert appfw.u16(rva + 0x32) == 0
        assert appfw.u32(rva + 0x48) == 0xFFFFFFFF and appfw.u32(rva + 0x4C) == 0xFFFFFFFF
        assert struct.unpack_from("<II", appfw.at(rva + 0x60, 8)) == (idx, LEAF_SID)
        guards_d.append((rva,        0, appfw.at(rva, 8),        b"", rva - RW_DELTA))
        guards_d.append((rva + 0x60, 0, appfw.at(rva + 0x60, 8), b"", rva + 0x60 - RW_DELTA))
        writes_d.append((rva + 0x32, 1, struct.pack("<H", 0), struct.pack("<H", 1), rva + 0x32 - RW_DELTA))

    writes_d.append((LEAF_VA + 0x90, 1, struct.pack("<I", 1), struct.pack("<I", 0), LEAF_VA + 0x90 - RW_DELTA))
    writes_d.append((LEAF_VA + 0x3E, 1, struct.pack("<H", 0), struct.pack("<H", 1), LEAF_VA + 0x3E - RW_DELTA))

    pb_ds = guards_d + labels_d + writes_d
    assert len(pb_ds) <= 128, f"PB_N_DS overflow: {len(pb_ds)}"
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and appfw.va_to_off(va) == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert ob != nb

    # --- pointer sites: leaf (5) + 4 native rows x 2 (8) = 13 (0 row copies, 0 RB-tree rebinds!) ---
    ptr_specs = [
        (LEAF_VA + 0x70, "cond",   True),
        (LEAF_VA + 0x78, "get",    True),
        (LEAF_VA + 0x80, "set",    True),
        (LEAF_VA + 0x88, "commit", False),
        (LEAF_VA + 0xA8, "avail",  True),
    ]
    for alias in ALIASES:
        rva = ROW_VAS[alias]
        ptr_specs.append((rva + 0x58, "cond",  True))
        ptr_specs.append((rva + 0x98, "avail", True))

    pb_ptr = []
    for va, role, is_rel in ptr_specs:
        assert (va & 7) == 0 and appfw.in_relro(va, 8)
        if is_rel:
            assert va in appfw.relative, f"Expected relocated ptr @ 0x{va:x}"
            old_t = appfw.relative[va]
        else:
            assert va not in appfw.relative and appfw.u64(va) == 0, f"Expected NULL ptr @ 0x{va:x}"
            old_t = 0
        pb_ptr.append((va, appfw.va_to_off(va), old_t, role))
    assert len(pb_ptr) <= 128
    print(f"  Sites built: pb_s0={len(pb_s0)} (cave + hook @ 0x{HOOK_AVAIL_697:x}), "
          f"pb_ds={len(pb_ds)} (guards={len(guards_d)}, labels={len(labels_d)}, writes={len(writes_d)}), "
          f"pb_ptr={len(pb_ptr)} (0 RB-tree rebinds!)")
    return pb_s0, pb_ds, pb_ptr


def compile_and_test(td: Path, pool_h: Path, cave_bytes: bytes, cave_syms: dict, skip_qemu: bool = False):
    core_h   = _find_src("rec_mag_core.h")
    block_c  = _find_src("rec_mag_block.c")
    test_c   = _find_src("test_rec_mag_v1.c")
    natv_h   = _find_src("natv_card_bus.h")
    toast_h  = _find_src("ux_toast_bus.h")
    for p in (core_h, block_c, test_c, natv_h, toast_h):
        audit_clean_and_zero_nvram(p.read_text(encoding="utf-8"), p.name)
    audit_clean_and_zero_nvram(LOADER_C_SRC, "LOADER_C_SRC")

    # 1. Compile freestanding PIC block (`rec_mag_block.c`)
    ld_p = td / "blk.ld"
    ld_p.write_text("""
SECTIONS {
    . = 0x0;
    .text : {
        KEEP(*(.text.0hdr))
        . = 0x40;
        KEEP(*(.text.1avail))
        *(.text*)
        . = ALIGN(8);
        __rodata_start = .;
        *(.rodata*)
    }
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) *(.ARM*) }
}
""", encoding="ascii")

    inc_dirs = [f"-I{td}", f"-I{core_h.parent}", f"-I{natv_h.parent}"]
    obj_p = td / "rec_mag_block.o"
    elf_p = td / "rec_mag_block.elf"
    bin_p = td / "rec_mag_block.bin"

    cc_blk = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-mno-implicit-float",
        "-fno-vectorize", "-fno-slp-vectorize", "-mno-outline-atomics",
        "-std=gnu11", "-Oz", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-fno-tree-vectorize",
        "-fPIC", "-fvisibility=hidden", "-mcmodel=tiny", "-ffixed-x18",
        "-Wall", "-Wextra", "-Werror", "-g0",
    ] + inc_dirs
    run(cc_blk + ["-c", str(block_c), "-o", str(obj_p)])
    audit_obj_zero_abs64(obj_p)
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
         f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

    # Extract PIC entry symbols & patch 64-byte header
    eb = elf_p.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 40)
    e_shent, e_shnum, _ = struct.unpack_from("<HHH", eb, 58)
    want_syms = {
        "rmag_avail", "rmag_get", "rmag_set", "rmag_commit", "rmag_cond",
        "rmag_worker_main", "rmag_hook_avail_697", "rmag_teardown_sync", "__rodata_start",
    }
    syms = {}
    code_end = 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        _, sh_type, _, _, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", eb, sh)
        if sh_type == 2:
            str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
            for off in range(sh_off, sh_off + sh_sz, sh_entsz or 24):
                st_name, st_info, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in want_syms:
                    syms[snm] = st_val
                if (st_info & 0xF) == 2 and st_val >= 0x40:
                    code_end = max(code_end, st_val + st_size)
    assert want_syms <= set(syms), f"Missing PIC syms: {want_syms - set(syms)}"
    assert syms["rmag_avail"] == 0x40, f"rmag_avail moved from 0x40 -> 0x{syms['rmag_avail']:x}"

    raw_blk = bytearray(bin_p.read_bytes())
    assert struct.unpack_from("<II", raw_blk, 0) == (MAGIC, 1)
    struct.pack_into("<IIIII", raw_blk, 0x18,
                     syms["rmag_avail"], syms["rmag_get"], syms["rmag_set"],
                     syms["rmag_commit"], syms["rmag_cond"])
    struct.pack_into("<IIII", raw_blk, 0x2C,
                     len(ALIASES), syms["rmag_worker_main"],
                     syms["rmag_hook_avail_697"], syms["rmag_teardown_sync"])
    while (len(raw_blk) % 16) != 0:
        raw_blk.append(0)
    # Append distinctive 16-byte tail sentinel so pb_is_our_block tail check is rock-solid
    raw_blk.extend(b"RMAG_V1_TAIL_OK\x00")
    blk_img = bytes(raw_blk)

    # Capstone PIC & ISA audit on code region [0x40..code_end]
    code_end = syms["__rodata_start"]
    # Also verify zero forbidden writable/reloc sections in PIC ELF
    e_shstr, = struct.unpack_from("<H", eb, 62)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, _, _, _, _, sh_sz = struct.unpack_from("<IIQQQQ", eb, sh)
        nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm in (".data", ".bss", ".got", ".got.plt", ".rela.dyn", ".rela.plt"):
            assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B in PIC block!"
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    n_insns = 0
    for ins in md.disasm(blk_img[0x40:code_end], 0x40):
        n_insns += 1
        mn = ins.mnemonic.lower()
        assert mn != "adrp", f"Forbidden ADRP in PIC block @ 0x{ins.address:x}: {mn} {ins.op_str}"
        assert not any(mn.startswith(p) for p in FORBIDDEN_LSE_PREFIXES), f"Forbidden LSE in PIC block @ 0x{ins.address:x}: {mn}"
        assert not any(mn.startswith(p) for p in FORBIDDEN_FP_ARITH_PREFIXES), f"Forbidden FP in PIC block @ 0x{ins.address:x}: {mn}"
        assert not FORBIDDEN_FP_SIMD_REG_RE.search(ins.op_str.lower()), f"Forbidden FP/SIMD reg in PIC block @ 0x{ins.address:x}: {ins.op_str}"
    assert n_insns >= 100 and n_insns * 4 == (code_end - 0x40), f"PIC disasm mismatch: {n_insns*4} vs {code_end-0x40}"
    for bad_u32 in FORBIDDEN_NVRAM_U32:
        assert struct.pack("<I", bad_u32) not in blk_img, f"Forbidden NVRAM addr 0x{bad_u32:x} in PIC block!"
    for bad_tok in FORBIDDEN_CLEANROOM_TOKS:
        assert bad_tok.encode("ascii") not in blk_img.lower(), f"Cleanroom leak {bad_tok!r} in PIC block!"
    # Verify rmag_get() is 100% lock-free (0 svc, 0 bl, 0 blr!)
    g0 = syms["rmag_get"]
    g_next = [v for k, v in syms.items() if k != "__rodata_start" and v > g0]
    g1 = min(g_next) if g_next else code_end
    g_insns = list(md.disasm(blk_img[g0:g1], g0))
    bad_g = [f"{i.mnemonic} {i.op_str}" for i in g_insns if i.mnemonic in ("svc", "bl", "blr")]
    assert not bad_g, f"rmag_get() must be 100% lock-free, saw {bad_g}"
    print(f"  PIC Block Capstone Audit PASSED: {len(blk_img)} B (code {code_end-0x40} B, {n_insns} insns, "
          f"0 ADRP, 0 LSE, 0 FP/SIMD, 0 ABS64/RELATIVE, 0 NVRAM)")

    # 2. Generate rec_mag_cave_bytes.h for real AArch64 cave execution test under QEMU
    cave_h = td / "rec_mag_cave_bytes.h"
    cave_lines = [
        f"#define RMAG_CAVE_VA        0x{CAVE_VA:08x}UL",
        f"#define RMAG_RESUME_VA      0x{HOOK_AVAIL_697_RESUME:08x}UL",
        f"#define RMAG_TRAMP_AVAIL_VA 0x{cave_syms['tramp_rec_mag_avail']:08x}UL",
        f"static const unsigned char RMAG_CAVE_BYTES[{len(cave_bytes)}] = {{",
    ]
    for i in range(0, len(cave_bytes), 16):
        cave_lines.append("    " + hx(cave_bytes[i : i + 16]) + ",")
    cave_lines.append("};")
    cave_h.write_text("\n".join(cave_lines) + "\n", encoding="ascii", newline="\n")

    # 3. Host Zig CC unit tests
    host_exe = td / ("test_rec_mag_host.exe" if os.name == "nt" else "test_rec_mag_host")
    run([str(PY), "-B", "-m", "ziglang", "cc", "-std=gnu11", "-O2",
         "-Wall", "-Wextra", "-Werror", "-DHOST_TEST=1",
         f"-I{core_h.parent}", f"-I{natv_h.parent}", str(test_c), "-o", str(host_exe)])
    out_h = run([str(host_exe)], cwd=td).strip()
    assert "UNIT ASSERTIONS PASSED" in out_h, f"Host unit test failed:\n{out_h}"
    print(f"  [HOST ZIG CC TEST] {out_h}")

    # 4. Ubuntu WSL GCC + WSL2 QEMU AArch64 unit tests (with REAL AArch64 cave execution!)
    out_g, out_q = "", ""
    if not skip_qemu:
        wsl_src = "/mnt/c/" + str(core_h.parent.resolve())[3:].replace("\\", "/")
        wsl_tc  = "/mnt/c/" + str(test_c.resolve())[3:].replace("\\", "/")
        out_g = run(["wsl", "-d", "Ubuntu", "--", "bash", "-c",
                     f"gcc -std=gnu11 -O2 -Wall -Wextra -Werror -DHOST_TEST=1 -I'{wsl_src}' '{wsl_tc}' "
                     f"-o /tmp/test_rmag_gcc && /tmp/test_rmag_gcc && rm -f /tmp/test_rmag_gcc"]).strip()
        assert "UNIT ASSERTIONS PASSED" in out_g, f"Ubuntu GCC test failed:\n{out_g}"
        print(f"  [UBUNTU GCC TEST]  {out_g}")

        a64_bin = STAGE_PARENT / "_tmp_test_rec_mag_a64"
        try:
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
                 "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror",
                 "-DHOST_TEST=1", "-DRMAG_HAS_CAVE_BYTES=1",
                 f"-I{td}", f"-I{core_h.parent}", f"-I{natv_h.parent}",
                 str(test_c), "-o", str(a64_bin)])
            wsl_root = "/mnt/c/" + str(MOD_ROOT.resolve())[3:].replace("\\", "/")
            wsl_qemu = f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static"
            wsl_bin  = "/mnt/c/" + str(a64_bin.resolve())[3:].replace("\\", "/")
            out_q = run(["wsl", "-d", "Ubuntu", "--", wsl_qemu, "-cpu", "cortex-a53", wsl_bin]).strip()
            assert "REAL AArch64 CAVE EXEC VERIFIED" in out_q and "UNIT ASSERTIONS PASSED" in out_q, f"QEMU AArch64 test failed:\n{out_q}"
            print(f"  [QEMU AArch64 TEST] {out_q}")
        finally:
            a64_bin.unlink(missing_ok=True)
    else:
        print("  [UBUNTU GCC & QEMU AArch64 TEST] skipped (--skip-qemu)")

    return blk_img, syms, n_insns, code_end - 0x40, out_h, out_g, out_q


def audit_built_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP and raw[:4] == b"\x7fELF", f"L{level} size/ELF fail: {len(raw)}"
    assert b"libJit.so\x00" in raw, f"L{level} missing DT_SONAME libJit.so"
    assert DESIGN.encode("ascii") in raw, f"L{level} missing PB_DESIGN"
    assert embedded_block in raw, f"L{level} missing embedded PIC block!"
    for bad_u32 in FORBIDDEN_NVRAM_U32:
        assert struct.pack("<I", bad_u32) not in raw, f"L{level} forbidden NVRAM addr 0x{bad_u32:x}"
    low = raw.lower()
    for bad_tok in FORBIDDEN_CLEANROOM_TOKS:
        assert bad_tok.encode("ascii") not in low, f"L{level} cleanroom token leak {bad_tok!r}"
    for tok in (b"license_type", b"backup_write", b"/tmp/"):
        assert tok not in low, f"L{level} forbidden token {tok!r}"

    e_shoff, = struct.unpack_from("<Q", raw, 40)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 58)
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, sh_addr, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if sh_type == 6:
            for off in range(sh_off, sh_off + sh_sz, sh_entsz or 16):
                d_tag, _ = struct.unpack_from("<qQ", raw, off)
                assert d_tag != 1, f"L{level} forbidden DT_NEEDED"
        if sh_type == 11:  # SHT_DYNSYM
            for off in range(sh_off + (sh_entsz or 24), sh_off + sh_sz, sh_entsz or 24):
                _, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
                assert st_shndx != 0, f"L{level} undefined dynamic symbol!"
        if nm == ".text":
            md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
            insns = list(md.disasm(raw[sh_off : sh_off + sh_sz], sh_addr))
            for idx_i, ins in enumerate(insns):
                mn = ins.mnemonic.lower()
                assert not any(mn.startswith(p) for p in FORBIDDEN_LSE_PREFIXES), f"L{level} loader LSE {mn}"
                assert not any(mn.startswith(p) for p in FORBIDDEN_FP_ARITH_PREFIXES), f"L{level} loader FP {mn}"
                assert not FORBIDDEN_FP_SIMD_REG_RE.search(ins.op_str.lower()), f"L{level} loader FP/SIMD {mn} {ins.op_str}"
                if level == 36 and mn == "svc":
                    for prev in insns[max(0, idx_i - 6) : idx_i]:
                        if prev.mnemonic == "mov" and re.match(r"^[wx]8,\s*#(0x44|68)$", prev.op_str):
                            raise AssertionError(f"L36 forbidden pwrite64 syscall @ 0x{ins.address:x}")


def audit_collisions_and_leaks(pb_s0, pb_ds, pb_ptr):
    ours_write, ours_guard = {}, {}
    for va, k, ob, _ in pb_s0:
        dst = ours_guard if k == 0 else ours_write
        for b in range(va, va + len(ob)):
            dst[b] = f"pb_s0(k={k}) 0x{va:x}+{len(ob)}"
    for va, k, ob, _, _ in pb_ds:
        dst = ours_guard if k == 0 else ours_write
        for b in range(va, va + len(ob)):
            dst[b] = f"pb_ds(k={k}) 0x{va:x}+{len(ob)}"
    for va, _, _, _ in pb_ptr:
        for b in range(va, va + 8):
            ours_write[b] = f"pb_ptr 0x{va:x}"

    seen, scanned, collisions = set(), 0, []
    test_ct6 = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    repo_root = _LOCAL_TOOLS.parent
    scan_dirs = (
        _paths.HELPER_PP_DIR, _paths.HELPER_DIR,
        test_ct6 / "helper", test_ct6 / "helper_pp",
        repo_root / ".build_work",
    )
    for d in scan_dirs:
        if not d.exists():
            continue
        for hp in sorted(d.rglob("expected_*.h")):
            if hp.name == f"expected_pb_{DESIGN}.h" or hp.name in seen:
                continue
            seen.add(hp.name)
            txt = hp.read_text(encoding="utf-8", errors="replace")
            if '"appFw.so"' not in txt:
                continue
            scanned += 1
            for arr in ("mp_lm", "mp_ld", "pb_s0", "pb_ds"):
                am = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if not am:
                    continue
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*\{", am.group(1)):
                    va, ln, kd = int(m.group(1), 0), int(m.group(2)), int(m.group(3))
                    for b in range(va, va + ln):
                        if b in ours_write:
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_write[b]))
                            break
                        if kd != 0 and b in ours_guard:
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_guard[b]))
                            break
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    for b in range(va, va + 8):
                        if b in ours_write or b in ours_guard:
                            collisions.append((hp.name, f"pb_ptr 0x{va:x}", ours_write.get(b, ours_guard.get(b))))
                            break
    assert not collisions, f"Cross-header collisions detected: {collisions[:10]}"
    print(f"  [COLLISION AUDIT] PASS: 0 collisions across {scanned} peer appFw.so headers "
          f"(cave 0x{CAVE_VA:x}, hook 0x{HOOK_AVAIL_697:x}, leaf 0x{LEAF_VA:x}, 4 native rows)!")
    return scanned


def run_selftests(pins: dict):
    c2_dir = KIT_CT6
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)

    for lv, info in sorted(pins.items()):
        mod.PINS[(lv, DESIGN)] = info["sha256"]
    mod.install()
    for lv, info in sorted(pins.items()):
        mod.R.LIB_SHA256 = info["sha256"]
        done = mod.R.selftest(Path(info["path"]).read_bytes())
        assert len(done) == 36, f"Selftest {DESIGN} L{lv}: {len(done)} != 36"
        print(f"  [SELFTEST] Level {lv} {DESIGN}: {len(done)}/36 PASS!")


def run_layer1_coexistence_smoke(pins: dict):
    repo_root = _LOCAL_TOOLS.parent
    l1_dir = repo_root / "tools" / "qemu_smoke"
    if str(l1_dir) not in sys.path:
        sys.path.insert(0, str(l1_dir))
    import layer1_qemu_harness as l1

    apply_steps   = [{"level": 37, "design": DESIGN, "so_path": Path(pins[37]["path"])}]
    check36_steps = [{"level": 36, "design": DESIGN, "so_path": Path(pins[36]["path"])}]
    putback_steps = [{"level": 38, "design": DESIGN, "so_path": Path(pins[38]["path"])}]

    rep = l1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=(OUT_PP,),
        test_reapply=True,
        run_menu_walker=True,
    )
    mw = rep.get("menu_walker", {})
    leaks = rep.get("live_leaf_row_leaks", {})
    assert rep.get("all_ok") is True, f"Layer-1 QEMU smoke FAILED:\n{json.dumps(rep, indent=2)[:2500]}"
    assert mw.get("ok") is True, f"Menu walker FAILED: {mw.get('errors')}"
    assert leaks.get("leaks_count", -1) == 0, f"Live leaf leaks: {leaks}"
    cb_hits = [c for c in rep.get("pb_callbacks", []) if int(str(c.get("didx", "0")), 16) == LEAF_DIDX]
    assert len(cb_hits) == 1, f"Expected 1 callback report for 0x{LEAF_DIDX:04x}, got {cb_hits}"
    cb0 = cb_hits[0]
    assert cb0.get("transitions_ok") == len(ALIASES) and cb0.get("row_runtime_labels") == len(ALIASES), f"Bad callback result: {cb0}"
    print(f"  [LAYER-1 QEMU] PASS (all_ok=True, menu_walker ok, live_leaf_leaks=0/{leaks.get('live_leaves_checked', 0)}, "
          f"didx=0x{LEAF_DIDX:04x} transitions={cb0['transitions_ok']}/{len(ALIASES)} "
          f"labels={cb0['row_runtime_labels']}/{len(ALIASES)}, appFw stock=True after L38!)")
    return rep


def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--skip-qemu", action="store_true")
    args = ap.parse_args()

    for d in (OUT_PP, OUT_C2, OUT_HELPER, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    print(f"=== Building {DESIGN} (Wave 43 Track 1: Live Focus Magnifier During Active Movie REC) ===")
    with tempfile.TemporaryDirectory(prefix="rec_mag_v1_") as td_s:
        td = Path(td_s)

        print("[1/5] Building & Capstone-auditing AP RX cave trampoline...")
        cave_bytes, cave_syms = build_cave(td)

        print("[2/5] Verifying Ver. 2.01 getters, dead donor leaf 0x059F & generating rec_mag_pool.h...")
        pool_h = td / "rec_mag_pool.h"
        labels = build_pool_header(pool_h)
        pb_s0, pb_ds, pb_ptr = build_sites(labels, cave_bytes, cave_syms)

        print("[3/5] Compiling PIC block, running Host + Ubuntu GCC + QEMU AArch64 (+ Real Cave Exec) tests...")
        blk_img, syms, pic_insns, pic_code_b, out_h, out_g, out_q = compile_and_test(
            td, pool_h, cave_bytes, cave_syms, skip_qemu=(args.skip_qemu or _paths.skip_qemu())
        )

        print("[4/5] Emitting expected_pb header, auditing cross-header collisions & compiling L36/L37/L38 .so...")
        role_off = {
            "avail":  syms["rmag_avail"],
            "get":    syms["rmag_get"],
            "set":    syms["rmag_set"],
            "commit": syms["rmag_commit"],
            "cond":   syms["rmag_cond"],
        }
        hdr_lines = [
            f"/* Auto-generated by tools/builders/build_rec_mag_v1.py: {DESIGN}. Volatile RAM-only. */",
            f'#define PB_DESIGN "{DESIGN}"',
            '#define PB_LIB "appFw.so"',
            "#define PB_MAX 128",
            f"#define PB_N_S0 {len(pb_s0)}",
            f"#define PB_N_DS {len(pb_ds)}",
            f"#define PB_N_PTR {len(pb_ptr)}",
            f"#define PB_BLOCK_BYTES {len(blk_img)}UL",
            "static const struct pb_site pb_s0[PB_N_S0] = {",
        ]
        for off, k, ob, nb in pb_s0:
            hdr_lines.append(f"    {{ 0x{off:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
        hdr_lines += ["};", "static const struct pb_site pb_ds[PB_N_DS] = {"]
        for va, k, ob, nb, _ in pb_ds:
            hdr_lines.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
        hdr_lines += [
            "};",
            f"static const volatile u32 pb_ds_foff[{len(pb_ds)}] = {{ {', '.join(f'0x{e[4]:x}' for e in pb_ds)} }};",
            "static const struct pb_ptr pb_ptr[PB_N_PTR] = {",
        ]
        for va, foff, old_t, role in pb_ptr:
            hdr_lines.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{old_t:x}, 0x{role_off[role]:x} }},")
        hdr_lines += [
            "};",
            f"static const u8 pb_block[{len(blk_img)}] = {{",
        ]
        for i in range(0, len(blk_img), 16):
            hdr_lines.append("    " + hx(blk_img[i : i + 16]) + ",")
        hdr_lines.append("};")

        hdr_path = OUT_PP / f"expected_pb_{DESIGN}.h"
        hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="ascii", newline="\n")

        scanned_hdrs = audit_collisions_and_leaks(pb_s0, pb_ds, pb_ptr)

        loader_c = td / "rec_mag_loader.c"
        loader_c.write_text(LOADER_C_SRC, encoding="ascii", newline="\n")
        cc_so = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
            "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-mno-implicit-float",
            "-fno-vectorize", "-fno-slp-vectorize", "-mno-outline-atomics",
            "-shared", "-fPIC", "-Os", "-nostdlib",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
            "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
            "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
            "-Wl,-z,max-page-size=4096",
        ]
        pins = {}
        for lv in (36, 37, 38):
            out_so = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
            run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{hdr_path.resolve().as_posix()}"',
                         str(loader_c), "-o", str(out_so)])
            audit_built_so(out_so, lv, blk_img)
            raw = out_so.read_bytes()
            sha = hashlib.sha256(raw).hexdigest()
            print(f"  [L{lv} SO] {out_so.name}: {len(raw):5d} B (free {SO_SIZE_CAP - len(raw):5d} B) SHA256={sha}")
            pins[lv] = {"sha256": sha, "bytes": len(raw), "path": str(out_so)}

        print("[5/5] Running c2_level_run --selftest (36/36 x 3) & Layer-1 QEMU Coexistence Smoke...")
        run_selftests(pins)
        l1_rep = None
        if not (args.skip_qemu or _paths.skip_qemu()):
            l1_rep = run_layer1_coexistence_smoke(pins)

        des_doc = {
            "design": DESIGN,
            "build": "a7c2_201",
            "camera": "ILCE-7CM2 (a7C II, Ver. 2.01)",
            "title": "Wave 43 Track 1: Live Focus Magnifier During Active Movie Recording (CP 0x09->0x65)",
            "donor_leaf": {
                "didx": hex(LEAF_DIDX), "va": hex(LEAF_VA), "grp": LEAF_GRP, "sid": hex(LEAF_SID),
                "rows_va": hex(ROWS_BASE), "aliases": ALIASES, "rbtree_rebinds": 0,
            },
            "ap_rx_cave": {
                "va": hex(CAVE_VA), "bytes": len(cave_bytes), "budget": CAVE_MAX,
                "hook_va": hex(HOOK_AVAIL_697), "resume_va": hex(HOOK_AVAIL_697_RESUME),
                "tramp_va": hex(cave_syms["tramp_rec_mag_avail"]),
            },
            "natv_src": 56,
            "labels": [LEAF_TITLE] + ROW_LABELS,
            "pic_block_bytes": len(blk_img),
            "pic_code_bytes": pic_code_b,
            "pic_insns": pic_insns,
            "symbols": {k: hex(v) for k, v in sorted(syms.items())},
            "peer_headers_audited": scanned_hdrs,
            "levels": {str(lv): {"file": Path(info["path"]).name, "bytes": info["bytes"], "sha256": info["sha256"]} for lv, info in sorted(pins.items())},
            "tests": {"host": out_h, "ubuntu_gcc": out_g, "qemu_a64": out_q},
            "layer1_qemu_ok": bool(l1_rep and l1_rep.get("all_ok")),
        }
        des_json = json.dumps(des_doc, indent=2) + "\n"
        audit_clean_and_zero_nvram(des_json, f"{DESIGN}.json")
        (OUT_DESIGNS / f"{DESIGN}.json").write_text(des_json, encoding="utf-8")
        (STAGE_PARENT / "build_rec_mag_v1_report.json").write_text(des_json, encoding="utf-8")
        print(f"\n=== PASS: {DESIGN} built, tested, audited & staged under {OUT_DIR} ===")


if __name__ == "__main__":
    main()
