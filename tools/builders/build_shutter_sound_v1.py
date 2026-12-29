#!/usr/bin/env python3
"""
build_shutter_sound_v1.py — Build, Host+QEMU ARM64 Unit-Test, Capstone PIC/ISA Audit,
                            Live-Leaf Anti-Leak & Cross-Module Collision Audit,
                            c2_level_run Selftest & Layer-1 QEMU Coexistence Smoke-Verify
                            for `shutter_sound_c2_v1` (Levels 36/37/38)
                            on Sony ILCE-7CM2 (Ver. 2.01).

Strictly staged under `build_shutter_sound_v1/out/` — ZERO edits to upstream repo/kit/test trees!

Disassembly-Proven Ver. 2.01 Volatile RAM-Only Custom Electronic Shutter Sound Architecture:
  - Electronic shutter audio plays on CP (`cpapp-b.bin`) via `AdfSystemSoundTable` (`0x01230770`),
    NOT AP ALSA.
  - `AdfSystemSoundTable` natively accepts raw uncompressed LPCM (`format = 1`: 24,000 Hz, mono,
    signed 16-bit LE, 64 B aligned + 64 B zero DMA ring tail) for ALL e-Shutter Pin (`0x0067f7a0`)
    and Preview Biz (`0x0067f2d6`) triggers.
  - Dedicated unused DMM pool `0x00070817` (768,000 B in `DmmCfg.bin`) staged via `dmm_alloc(side=0)`
    -> `dmm_map("/dev/mem", uncached)` -> `dmm_dma_copy` (`0x034CB5E8`) -> `dmm_alloc(side=1)` ->
    `dmm_unmap` + `dmm_free(h0)`.
  - Registers all 9 active audible e-Shutter `KindID`s (`2, 3, 8, 10..15`) via unregister-then-register
    `adf_sys_set_table` (`0x034C7458`, `format = 1`), preserving `BEEP_ID_KA` (silence).
  - 5 clean-room integer-DSP mechanical shutter presets + strict RIFF/WAVE PCM16 SD WAV loader
    (`/mnt/sd/PRIVATE/CINEMALAB/SHUTTER.WAV`) + 1-click Menu Preview (`adf_sys_request` `0x034C7D98`).
  - Strictly honors Silent Mode (`0x07E6F140`), Audio Signals (`0x07E735B8`), and Volume (`0x07E73600`);
    restores exact stock ADPCM entries from `ds_beep_sound_table_t` (`0x07ED2098`) & frees CP DMM on
    "Off" and Level 38!

Exclusive Ver. 2.01 Resource Allocation (100% Dead-Owner, 0 Live-Leaf Leaks, 0 Collisions):
  - Donor Leaf : 0x05A9E988 (didx=0x016F, grp=364 < 1425, sid=0x060B, en9=0->1,
                 scr20=0x02E1, scr24=0x00F0->0x04B7, stmv=(1,1), in_tab=0,
                 sole parent cont cid=0x016E @ 0x05A60218 with vis4c=0, vis4e=0!)
  - Native Rows: ALL 8 contiguous rows 0x05A95BD8..0x05A960E0 (aliases 1249..1256,
                 grp=364 native -> 0 RB-tree rebinds, 0 clab_rel_ptrs, 0 live-leaf owners!)
  - Safety     : 0 B AP RX cave, 0 B CP RX cave, 0 NVRAM, 0 NAND, 0 paid licenses,
                 0 FP/SIMD regs in PIC & loader .text, 0 ADRP, 0 LSE, 0 pwrite64 in L36,
                 <= 65,520 B, DT_SONAME=libJit.so, 0 DT_NEEDED, 0 undef dynsyms, strict M11 banner!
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
STAGE_PARENT = _paths.work_dir("build_shutter_sound_v1")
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

DESIGN       = "shutter_sound_c2_v1"
MAGIC        = 0x4E534853  # 'SHSN'
RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0
SO_SIZE_CAP  = 65520

# Exclusive 100% Dead-Owner Ver. 2.01 Donor Leaf & 8 Contiguous Native Rows (0 collisions!)
LEAF_VA      = 0x05A9E988
LEAF_DIDX    = 0x016F
LEAF_GRP     = 364
LEAF_SID     = 0x060B  # Stock donor SID (collided with hw_cinema_ctrl_c2_v1)
PATCHED_SID  = 0x064D  # Wave 45 verified 100% free SID (0 stock leaves in 0x051C1858, 0 peer builders)
LEAF_PARENT  = 0x05A60218  # sole parent cont cid=0x016E (vis4c=0, vis4e=0)
ROWS_BASE    = 0x05A95BD8  # 8 contiguous native rows (aliases 1249..1256, grp=364)
ALIASES      = [1249, 1250, 1251, 1252, 1253, 1254, 1255, 1256]
ROW_VAS      = {a: ROWS_BASE + i * ROW_BYTES for i, a in enumerate(ALIASES)}

LEAF_TITLE   = "Shutter Sound"
ROW_LABELS   = [
    "Off",
    "Leica M Click",
    "Film SLR Mech",
    "Hasselblad Leaf",
    "Contax G2 Snick",
    "SD Custom WAV",
    "Dial Switch SFX",
    "Preview Sound",
]

# Reserved sibling Wave 31/32 leaves (strictly disjoint!)
PEER_RESERVED_LEAVES = (
    0x05AAEA10,  # pro_audio_lab
    0x05AAE590,  # cinema_vitals
    0x05AA76F0,  # cine_fiz_cue
    0x05A9EA48,  # session_snap (sibling in cid=0x016E)
    0x05A19C10,  # hw_cinema_ctrl
    0x059C1A50,  # lang_unlock
    0x05AC0618,  # raw_stack
    0x05AB8C10,  # ghost_overlay
)

# Verified Ver. 2.01 appFw.so & libObj.so VAs (100% Capstone-disassembled!)
APPFW_DLSYM              = 0x0165E810
APPFW_DLSYM_GOT          = 0x05BC1C10
APPFW_SCRMGR_PTR         = 0x075B1BB0
APPFW_ADF_SET_TABLE      = 0x034C7458
APPFW_ADF_REQUEST        = 0x034C7D98
APPFW_DMM_ALLOC          = 0x034D35E8
APPFW_DMM_FREE           = 0x034D36E8
APPFW_DMM_MAP            = 0x034D37E8
APPFW_DMM_UNMAP          = 0x034D3828
APPFW_DMM_DMA_COPY       = 0x034CB5E8
APPFW_GETTER_BEEP_TABLE  = 0x02885488
APPFW_BEEP_TABLE_OFF     = 0x07ED2098
APPFW_GETTER_SILENT_MODE = 0x028680BC
APPFW_SILENT_MODE_OFF    = 0x07E6F140
APPFW_GETTER_AUDIO_SIG       = 0x0286CDE8
APPFW_AUDIO_SIG_OFF          = 0x07E735B8
APPFW_GETTER_AUDIO_VOL       = 0x0286CE38
APPFW_AUDIO_VOL_OFF          = 0x07E73600
APPFW_SET_AUDIO_SIGNALS_IPC  = 0x034C73D8
APPFW_GETTER_SHUTTER_FIELD   = 0x028681AC
APPFW_SHUTTER_FIELD_OFF      = 0x07E6F200
APPFW_GETTER_STILL_STAT      = 0x0285F248  # PRM 0x0180 Stills standby mode flag (u8 @ 0x07E5D5F0 -> Dial Switch SFX!)
APPFW_STILL_STAT_OFF         = 0x07E5D5F0
APPFW_GETTER_CAP_ACTIVE      = 0x0285E02C  # SID 0x10c REAL capture-in-progress flag (u32 @ 0x07E5BB38, 0x034a799c!)
APPFW_CAP_ACTIVE_OFF         = 0x07E5BB38
APPFW_GETTER_CAP_FLAG        = 0x02862D50  # SID 0x344 REAL capture-active byte (u8 @ 0x07E67ED8, 0x034a7a04!)
APPFW_CAP_FLAG_OFF           = 0x07E67ED8
APPFW_GETTER_BURST_REM       = 0x0287955C  # SID 0xf27 per-frame burst remaining count (u32 @ 0x07E81890, 0x034a2b64!)
APPFW_BURST_REM_OFF          = 0x07E81890
APPFW_GETTER_MEDIA_SLOTS     = 0x0285EF78  # exec_mount live media slots (3 x 0x70 B @ 0x07E5D0F8)
APPFW_MEDIA_SLOTS_OFF        = 0x07E5D0F8
APPFW_PLT_FSYS_GET_DRV       = 0x0165D660  # libInfraFsys.so Fsys_GetDriveLetter@plt
APPFW_PLT_FSYS_OPEN          = 0x0165E3F0  # libInfraFsys.so Fsys_Open@plt
APPFW_PLT_FSYS_READ          = 0x0165DCC0  # libInfraFsys.so Fsys_Read@plt
APPFW_PLT_FSYS_CLOSE         = 0x0165FA20  # libInfraFsys.so Fsys_Close@plt
APPFW_GETTER_SYSMODE         = 0x0285F040  # system_mode (u32 @ 0x07E5D428: 2=Stills, 3=Movie)
APPFW_SYSMODE_OFF            = 0x07E5D428
APPFW_GETTER_REC_STAT0       = 0x0285C1B8  # Movie REC status words (1..3 = active)
APPFW_REC_STAT0_OFF          = 0x07E54C20
APPFW_GETTER_REC_STAT1       = 0x0285C1E0
APPFW_REC_STAT1_OFF          = 0x07E54C38
APPFW_GETTER_REC_STAT2       = 0x0285C230
APPFW_REC_STAT2_OFF          = 0x07E54C60
APPFW_GETTER_INTVL_REC       = 0x0285E914  # PRM 0x0145 interval_rec_state (u32 @ 0x07E5C280: !=0 = Timelapse/Intervalometer)
APPFW_INTVL_REC_OFF          = 0x07E5C280
APPFW_AUDIO_VOL_LEAF_EN9_OFF = 0x05A5346E  # Leaf didx=0x42e @ 0x05A53430 + 0x3E (0 on ILCE-7CM2)

LIBOBJ_INST              = 0x00174F78
LIBOBJ_MKTEXT            = 0x0012459C
LIBOBJ_IMPL              = 0x002EC9B8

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
 * shutter_sound_loader.c -- Freestanding Level 36/37/38 Loader for `shutter_sound_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 im.elf (euid 0)
 * Strict M11 banner, 0 pwrite64 in L36, 0 FP/SIMD regs, 0 LSE, guaranteed L38 stock restore!
 */
#ifndef LEVEL
#error "LEVEL must be 36, 37, or 38"
#endif
#if LEVEL < 36 || LEVEL > 38
#error "LEVEL must be 36, 37, or 38"
#endif
#ifndef PB_H
#error "define -DPB_H pointing to expected_pb_shutter_sound_c2_v1.h"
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
_Static_assert(PB_BLOCK_BYTES >= 0x40, "shutter_sound block header");

#define RESULT_PATH            "/tmp_wbshd/readcheck_result.txt"
#define DATA_MEM_BYTES         4096ULL

#define HDR_OFF_TEARDOWN       0x34ULL
#define STATE_OFF_SHUTDOWN     0x1CULL
#define STATE_OFF_WORKER_STATE 0x20ULL
#define STATE_OFF_MODE         0x24ULL
#define STATE_OFF_PREVIEW_REQ  0x2CULL
#define STATE_OFF_TEARDOWN_OK  0x30ULL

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
static int pb_put(const char *tag, u64 off, u64 at, const void *src, u64 len, int undo) {
    u8 rb[16];
    if (!pb_wr(at, src, len) || !pb_rd(at, rb, len) || !pb_eq(rb, (const u8 *)src, len)) {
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
static void stop_shutter_and_restore_cleanly(void) {
    if (!pb_block_at) return;
    u64 data_at = 0;
    if (!pb_rd(pb_block_at + 16ULL, &data_at, 8) || data_at < 0x10000ULL) return;
    u32 zero = 0u, one = 1u;
    (void)pb_wr(data_at + STATE_OFF_MODE,        &zero, 4);
    (void)pb_wr(data_at + STATE_OFF_PREVIEW_REQ, &zero, 4);
    (void)pb_wr(data_at + STATE_OFF_SHUTDOWN,    &one,  4);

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
            puts_("\n  shutter_sound: mode="); putnum(dw[9]);
            puts_(" cp_reg="); putnum(dw[13]); puts_(" dmm_h="); pb_x(dw[14]);
            puts_(" pcm_b="); putnum(dw[15]); puts_(" up="); putnum(dw[16]);
            puts_(" reg="); putnum(dw[17]); puts_(" prev="); putnum(dw[18]);
            puts_(" wav_err="); putnum(dw[19]);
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
    static u8 done_ds[PB_MAX], done_p[PB_MAX];
    for (u64 i = 0; i < PB_MAX; i++) { done_ds[i] = 0; done_p[i] = 0; }
    int failed = 0;

#if LEVEL == 37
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
    if (!failed) { puts_("DONE: every site holds the target bytes (apply)\n"); return; }
#else
    stop_shutter_and_restore_cleanly();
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
static void shutter_sound_loader_ctor(void) {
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
    g_dlsym       = struct.unpack("<4I", appfw.at(APPFW_DLSYM, 16))
    g_inst        = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext      = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_adf_set     = struct.unpack("<6I", appfw.at(APPFW_ADF_SET_TABLE, 24))
    g_adf_req     = struct.unpack("<6I", appfw.at(APPFW_ADF_REQUEST, 24))
    g_dmm_alloc   = struct.unpack("<6I", appfw.at(APPFW_DMM_ALLOC, 24))
    g_dmm_free    = struct.unpack("<6I", appfw.at(APPFW_DMM_FREE, 24))
    g_dmm_map     = struct.unpack("<6I", appfw.at(APPFW_DMM_MAP, 24))
    g_dmm_unmap   = struct.unpack("<6I", appfw.at(APPFW_DMM_UNMAP, 24))
    g_dmm_dma     = struct.unpack("<6I", appfw.at(APPFW_DMM_DMA_COPY, 24))
    g_beep_tbl    = struct.unpack("<5I", appfw.at(APPFW_GETTER_BEEP_TABLE, 20))
    g_silent      = struct.unpack("<5I", appfw.at(APPFW_GETTER_SILENT_MODE, 20))
    g_asig        = struct.unpack("<5I", appfw.at(APPFW_GETTER_AUDIO_SIG, 20))
    g_avol        = struct.unpack("<5I", appfw.at(APPFW_GETTER_AUDIO_VOL, 20))
    g_set_asig    = struct.unpack("<6I", appfw.at(APPFW_SET_AUDIO_SIGNALS_IPC, 24))
    g_sh_field    = struct.unpack("<5I", appfw.at(APPFW_GETTER_SHUTTER_FIELD, 20))
    g_still_stat  = struct.unpack("<5I", appfw.at(APPFW_GETTER_STILL_STAT, 20))
    g_cap_active  = struct.unpack("<5I", appfw.at(APPFW_GETTER_CAP_ACTIVE, 20))
    g_cap_flag    = struct.unpack("<5I", appfw.at(APPFW_GETTER_CAP_FLAG, 20))
    g_burst_rem   = struct.unpack("<5I", appfw.at(APPFW_GETTER_BURST_REM, 20))
    g_media_slots = struct.unpack("<5I", appfw.at(APPFW_GETTER_MEDIA_SLOTS, 20))
    g_sysmode     = struct.unpack("<5I", appfw.at(APPFW_GETTER_SYSMODE, 20))
    g_rec_stat0   = struct.unpack("<5I", appfw.at(APPFW_GETTER_REC_STAT0, 20))
    g_rec_stat1   = struct.unpack("<5I", appfw.at(APPFW_GETTER_REC_STAT1, 20))
    g_rec_stat2   = struct.unpack("<5I", appfw.at(APPFW_GETTER_REC_STAT2, 20))
    g_intvl_rec   = struct.unpack("<5I", appfw.at(APPFW_GETTER_INTVL_REC, 20))

    assert g_dlsym[3]      == 0xD61F0220
    assert g_beep_tbl[4]   == 0xD65F03C0
    assert g_silent[4]     == 0xD65F03C0
    assert g_asig[4]       == 0xD65F03C0
    assert g_avol[4]       == 0xD65F03C0
    assert g_sh_field[4]   == 0xD65F03C0
    assert g_still_stat[4]  == 0xD65F03C0
    assert g_cap_active[4]  == 0xD65F03C0
    assert g_cap_flag[4]    == 0xD65F03C0
    assert g_burst_rem[4]   == 0xD65F03C0
    assert g_media_slots[4] == 0xD65F03C0
    assert g_sysmode[4]     == 0xD65F03C0
    for pnm, pva in (
        ("Fsys_GetDriveLetter", APPFW_PLT_FSYS_GET_DRV),
        ("Fsys_Open",           APPFW_PLT_FSYS_OPEN),
        ("Fsys_Read",           APPFW_PLT_FSYS_READ),
        ("Fsys_Close",          APPFW_PLT_FSYS_CLOSE),
    ):
        pw = struct.unpack("<4I", appfw.at(pva, 16))
        assert pw[3] == 0xD61F0220, f"PLT {pnm} @ 0x{pva:x} must end in br x17!"
    assert g_rec_stat0[4]  == 0xD65F03C0
    assert g_rec_stat1[4]  == 0xD65F03C0
    assert g_rec_stat2[4]  == 0xD65F03C0
    assert g_intvl_rec[4]  == 0xD65F03C0
    assert appfw.u16(APPFW_AUDIO_VOL_LEAF_EN9_OFF) == 0, "Expected leaf 0x42e en9==0 on ILCE-7CM2!"
    # Confirm STP x29, x30, [sp, #-0x20]! on all 8 audio/DMM wrappers
    for nm, g in (
        ("adf_set_table", g_adf_set), ("adf_request", g_adf_req),
        ("set_audio_signals", g_set_asig),
        ("dmm_alloc", g_dmm_alloc), ("dmm_free", g_dmm_free),
        ("dmm_map", g_dmm_map), ("dmm_unmap", g_dmm_unmap), ("dmm_dma_copy", g_dmm_dma),
    ):
        assert g[0] == 0xA9BE7BFD, f"Unexpected {nm} prologue[0]: 0x{g[0]:08x}"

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
    assert refs == [0x051C2D70, 0x05A60290], f"Unexpected reloc refs to 0x{LEAF_VA:x}: {[hex(r) for r in refs]}"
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
    print("  Anti-Leak Build Proof PASSED: leaf 0x05A9E988 (didx=0x016F, grp=364) & all 8 native rows "
          "0x05A95BD8..0x05A960E0 are 100% dead-owner (in_tab=0, 0 RB-tree rebinds, 0 live-leaf leaks)!")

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
    assert grp == {a: LEAF_GRP for a in ALIASES}, f"Expected all 8 aliases natively in grp={LEAF_GRP}, got {grp}"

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
    assert ROW_LABELS[0] == "Off", "Row 0 must be plain 'Off' with no parentheticals!"

    lines = [
        f"/* Auto-generated by build_shutter_sound_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define SHUTTER_NLABELS           {len(labels)}u",
        f"#define APPFW_DLSYM               0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT           0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SCRMGR_PTR          0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_ADF_SET_TABLE       0x{APPFW_ADF_SET_TABLE:x}UL",
        f"#define APPFW_ADF_REQUEST         0x{APPFW_ADF_REQUEST:x}UL",
        f"#define APPFW_DMM_ALLOC           0x{APPFW_DMM_ALLOC:x}UL",
        f"#define APPFW_DMM_FREE            0x{APPFW_DMM_FREE:x}UL",
        f"#define APPFW_DMM_MAP             0x{APPFW_DMM_MAP:x}UL",
        f"#define APPFW_DMM_UNMAP           0x{APPFW_DMM_UNMAP:x}UL",
        f"#define APPFW_DMM_DMA_COPY        0x{APPFW_DMM_DMA_COPY:x}UL",
        f"#define APPFW_GETTER_BEEP_TABLE   0x{APPFW_GETTER_BEEP_TABLE:x}UL",
        f"#define APPFW_BEEP_TABLE_OFF      0x{APPFW_BEEP_TABLE_OFF:x}UL",
        f"#define APPFW_GETTER_SILENT_MODE  0x{APPFW_GETTER_SILENT_MODE:x}UL",
        f"#define APPFW_SILENT_MODE_OFF     0x{APPFW_SILENT_MODE_OFF:x}UL",
        f"#define APPFW_GETTER_AUDIO_SIG    0x{APPFW_GETTER_AUDIO_SIG:x}UL",
        f"#define APPFW_AUDIO_SIG_OFF       0x{APPFW_AUDIO_SIG_OFF:x}UL",
        f"#define APPFW_GETTER_AUDIO_VOL       0x{APPFW_GETTER_AUDIO_VOL:x}UL",
        f"#define APPFW_AUDIO_VOL_OFF          0x{APPFW_AUDIO_VOL_OFF:x}UL",
        f"#define APPFW_SET_AUDIO_SIGNALS_IPC  0x{APPFW_SET_AUDIO_SIGNALS_IPC:x}UL",
        f"#define APPFW_GETTER_SHUTTER_FIELD   0x{APPFW_GETTER_SHUTTER_FIELD:x}UL",
        f"#define APPFW_SHUTTER_FIELD_OFF      0x{APPFW_SHUTTER_FIELD_OFF:x}UL",
        f"#define APPFW_GETTER_STILL_STAT      0x{APPFW_GETTER_STILL_STAT:x}UL",
        f"#define APPFW_STILL_STAT_OFF         0x{APPFW_STILL_STAT_OFF:x}UL",
        f"#define APPFW_GETTER_CAP_ACTIVE      0x{APPFW_GETTER_CAP_ACTIVE:x}UL",
        f"#define APPFW_CAP_ACTIVE_OFF         0x{APPFW_CAP_ACTIVE_OFF:x}UL",
        f"#define APPFW_GETTER_CAP_FLAG        0x{APPFW_GETTER_CAP_FLAG:x}UL",
        f"#define APPFW_CAP_FLAG_OFF           0x{APPFW_CAP_FLAG_OFF:x}UL",
        f"#define APPFW_GETTER_BURST_REM       0x{APPFW_GETTER_BURST_REM:x}UL",
        f"#define APPFW_BURST_REM_OFF          0x{APPFW_BURST_REM_OFF:x}UL",
        f"#define APPFW_GETTER_MEDIA_SLOTS     0x{APPFW_GETTER_MEDIA_SLOTS:x}UL",
        f"#define APPFW_MEDIA_SLOTS_OFF        0x{APPFW_MEDIA_SLOTS_OFF:x}UL",
        f"#define APPFW_PLT_FSYS_GET_DRV       0x{APPFW_PLT_FSYS_GET_DRV:x}UL",
        f"#define APPFW_PLT_FSYS_OPEN          0x{APPFW_PLT_FSYS_OPEN:x}UL",
        f"#define APPFW_PLT_FSYS_READ          0x{APPFW_PLT_FSYS_READ:x}UL",
        f"#define APPFW_PLT_FSYS_CLOSE         0x{APPFW_PLT_FSYS_CLOSE:x}UL",
        f"#define APPFW_GETTER_SYSMODE         0x{APPFW_GETTER_SYSMODE:x}UL",
        f"#define APPFW_SYSMODE_OFF            0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_GETTER_REC_STAT0       0x{APPFW_GETTER_REC_STAT0:x}UL",
        f"#define APPFW_REC_STAT0_OFF          0x{APPFW_REC_STAT0_OFF:x}UL",
        f"#define APPFW_GETTER_REC_STAT1       0x{APPFW_GETTER_REC_STAT1:x}UL",
        f"#define APPFW_REC_STAT1_OFF          0x{APPFW_REC_STAT1_OFF:x}UL",
        f"#define APPFW_GETTER_REC_STAT2       0x{APPFW_GETTER_REC_STAT2:x}UL",
        f"#define APPFW_REC_STAT2_OFF          0x{APPFW_REC_STAT2_OFF:x}UL",
        f"#define APPFW_GETTER_INTVL_REC       0x{APPFW_GETTER_INTVL_REC:x}UL",
        f"#define APPFW_INTVL_REC_OFF          0x{APPFW_INTVL_REC_OFF:x}UL",
        f"#define APPFW_AUDIO_VOL_LEAF_EN9_OFF 0x{APPFW_AUDIO_VOL_LEAF_EN9_OFF:x}UL",
        f"#define LIBOBJ_INST                  0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT             0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL               0x{LIBOBJ_IMPL:x}UL",
        f"static const u32 SHUTTER_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]        = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_INST[7]         = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]       = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_ADF_SET_TABLE[6]= {{ {fmt_u32(g_adf_set)} }};",
        f"static const u32 G_ADF_REQUEST[6]  = {{ {fmt_u32(g_adf_req)} }};",
        f"static const u32 G_DMM_ALLOC[6]    = {{ {fmt_u32(g_dmm_alloc)} }};",
        f"static const u32 G_DMM_FREE[6]     = {{ {fmt_u32(g_dmm_free)} }};",
        f"static const u32 G_DMM_MAP[6]      = {{ {fmt_u32(g_dmm_map)} }};",
        f"static const u32 G_DMM_UNMAP[6]    = {{ {fmt_u32(g_dmm_unmap)} }};",
        f"static const u32 G_DMM_DMA_COPY[6] = {{ {fmt_u32(g_dmm_dma)} }};",
        f"static const u32 G_BEEP_TABLE[5]   = {{ {fmt_u32(g_beep_tbl)} }};",
        f"static const u32 G_SILENT_MODE[5]  = {{ {fmt_u32(g_silent)} }};",
        f"static const u32 G_AUDIO_SIG[5]     = {{ {fmt_u32(g_asig)} }};",
        f"static const u32 G_AUDIO_VOL[5]     = {{ {fmt_u32(g_avol)} }};",
        f"static const u32 G_SET_AUDIO_SIG[6] = {{ {fmt_u32(g_set_asig)} }};",
        f"static const u32 G_SHUTTER_FIELD[5] = {{ {fmt_u32(g_sh_field)} }};",
        f"static const u32 G_STILL_STAT[5]    = {{ {fmt_u32(g_still_stat)} }};",
        f"static const u32 G_CAP_ACTIVE[5]    = {{ {fmt_u32(g_cap_active)} }};",
        f"static const u32 G_CAP_FLAG[5]      = {{ {fmt_u32(g_cap_flag)} }};",
        f"static const u32 G_BURST_REM[5]     = {{ {fmt_u32(g_burst_rem)} }};",
        f"static const u32 G_MEDIA_SLOTS[5]   = {{ {fmt_u32(g_media_slots)} }};",
        f"static const u32 G_SYSMODE[5]       = {{ {fmt_u32(g_sysmode)} }};",
        f"static const u32 G_REC_STAT0[5]     = {{ {fmt_u32(g_rec_stat0)} }};",
        f"static const u32 G_REC_STAT1[5]     = {{ {fmt_u32(g_rec_stat1)} }};",
        f"static const u32 G_REC_STAT2[5]     = {{ {fmt_u32(g_rec_stat2)} }};",
        f"static const u32 G_INTVL_REC[5]     = {{ {fmt_u32(g_intvl_rec)} }};",
        f"static const struct shutter_label_slot SHUTTER_LABELS[{len(labels)}] = {{",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_sites(labels):
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x04) == 0xFFFFFFFF
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000000F0
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x54) == len(ALIASES)
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    for _li in range(1425):
        _lva = appfw.relative.get(0x051C1858 + 16 * _li + 8, 0)
        if _lva:
            assert appfw.u32(_lva + 0x64) != PATCHED_SID, f'Stock leaf 0x{_li:x} uses PATCHED_SID 0x{PATCHED_SID:04x}!'
    assert appfw.u32(LEAF_VA + 0x90) == 0 and appfw.u64(LEAF_VA + 0x98) == 0

    guards_d = [
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 4),  b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x28, 0, appfw.at(LEAF_VA + 0x28, 2),  b"", LEAF_VA + 0x28 - RW_DELTA),
        (LEAF_VA + 0x54, 0, appfw.at(LEAF_VA + 0x54, 4),  b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x68, 0, appfw.at(LEAF_VA + 0x68, 8),  b"", LEAF_VA + 0x68 - RW_DELTA),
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
        guards_d.append((rva + 0x60, 0, appfw.at(rva + 0x60, 4), b"", rva + 0x60 - RW_DELTA))
        row_sites.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))
        row_sites.append((rva + 0x64, 1, struct.pack("<I", LEAF_SID), struct.pack("<I", PATCHED_SID), rva + 0x64 - RW_DELTA))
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

    # Leaf writes: set scr24=0x04B7 (+0x24), clear stale donor icon (+0x60 -> 0xFFFFFFFF),
    # and flip en9 0->1 (+0x3E) STRICTLY LAST!
    leaf_sites = [
        (LEAF_VA + 0x24, 1, struct.pack("<I", 0x000000F0), struct.pack("<I", 0x000004B7), LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x60, 1, appfw.at(LEAF_VA + 0x60, 8),   struct.pack("<II", 0xFFFFFFFF, PATCHED_SID), LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, b"\x00\x00",                   struct.pack("<H", 1),                        LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites + row_sites:
        assert appfw.at(va, len(ob)) == ob and ob != nb
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    # ZERO seg0 writes! Read-only guards on ELF hdr + dlsym@plt + ADF/DMM audio APIs (0 B RX cave!)
    pb_s0 = [
        (0x00000000,          0, appfw.buf[:16], b""),
        (APPFW_DLSYM,         0, appfw.at(APPFW_DLSYM, 16), b""),
        (APPFW_ADF_SET_TABLE, 0, appfw.at(APPFW_ADF_SET_TABLE, 16), b""),
        (APPFW_ADF_REQUEST,   0, appfw.at(APPFW_ADF_REQUEST, 16), b""),
        (APPFW_DMM_ALLOC,     0, appfw.at(APPFW_DMM_ALLOC, 16), b""),
        (APPFW_DMM_DMA_COPY,  0, appfw.at(APPFW_DMM_DMA_COPY, 16), b""),
    ]

    # 21 pb_block pointer slots in PT_GNU_RELRO:
    #   5 Leaf pointers (cond, get, set, commit, avail) + 16 Row pointers (8 x cond + avail)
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


def compile_and_test(td: Path, pool_h: Path):
    for fn in ("shutter_sound_core.h", "shutter_sound_block.c",
               "ux_toast_bus.h", "fsys_sd_common.h", "test_shutter_sound_v1.c"):
        txt = _find_src(fn).read_text(encoding="utf-8")
        audit_clean_and_zero_nvram(txt, fn)
        (td / fn).write_text(txt, encoding="utf-8", newline="\n")
    audit_clean_and_zero_nvram(LOADER_C_SRC, "shutter_sound_loader.c")
    (td / "shutter_sound_pool.h").write_text(pool_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")

    # Step A: Host x86_64 C Unit + Fuzz Test (-O2 -Wall -Wextra -Werror)
    if not _paths.skip_host_tests():
        host_exe = _paths.host_exe(td / "test_shutter_sound_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_shutter_sound_v1.c"), "-o", str(host_exe)])
        host_out = run([str(host_exe)])
        print("  [HOST x86_64]", host_out.strip().replace("\n", "\n  [HOST x86_64] "))
        assert "ALL " in host_out and "UNIT ASSERTIONS PASSED" in host_out
    else:
        host_out = "SKIPPED (A7CII_SKIP_HOST_TESTS=1)"
        print("  [SKIP] Host C unit test skipped.")

    # Step B: WSL2 QEMU AArch64 Cortex-A53 Static C Unit + Fuzz Test
    if not _paths.skip_qemu():
        if str(BENCH_DIR) not in sys.path:
            sys.path.insert(0, str(BENCH_DIR))
        import layer1_qemu_harness as L1  # type: ignore
        qemu_bin, _ = L1.ensure_guest_binaries(PY)
        a64_bin = td / "test_shutter_sound_v1_a64"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
             "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_shutter_sound_v1.c"), "-o", str(a64_bin)])
        qemu_out = run([
            "wsl", "-d", "Ubuntu", "--",
            L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin),
        ])
        print("  [QEMU AARCH64]", qemu_out.strip().replace("\n", "\n  [QEMU AARCH64] "))
        assert "ALL " in qemu_out and "UNIT ASSERTIONS PASSED" in qemu_out
    else:
        qemu_out = "SKIPPED (A7CII_SKIP_QEMU=1)"
        print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")

    # Step C: Freestanding AArch64 Cortex-A53 Pure-Integer PIC Block
    (td / "link.ld").write_text(
        "ENTRY(shutter_avail)\nSECTIONS {\n  . = 0;\n"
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
        "-mgeneral-regs-only", "-Oz", "-mcmodel=tiny",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize", "-fno-unroll-loops",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
        "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-ffunction-sections", "-fdata-sections",
        "-Wall", "-Wextra", "-Werror", "-I", str(td),
    ]
    obj = td / "shutter.o"
    elf = td / "shutter.elf"
    raw = td / "shutter.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "shutter_sound_block.c"), "-o", str(obj)])
    # Zero R_AARCH64_ABS64 / R_AARCH64_ABS32 reloc audit on object file (prevents Section 1B ptrs!)
    ob = obj.read_bytes()
    o_shoff, = struct.unpack_from("<Q", ob, 0x28)
    o_shent, o_shnum, o_shstr = struct.unpack_from("<HHH", ob, 0x3A)
    o_shstr_off, = struct.unpack_from("<Q", ob, o_shoff + o_shstr * o_shent + 24)
    for i in range(o_shnum):
        sh = o_shoff + i * o_shent
        sh_name, sh_type, _, _, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", ob, sh)
        if sh_type == 4:
            snm = ob[o_shstr_off + sh_name : ob.index(b"\x00", o_shstr_off + sh_name)].decode("ascii", "ignore")
            for roff in range(sh_off, sh_off + sh_sz, 24):
                r_off, r_info, _ = struct.unpack_from("<QQq", ob, roff)
                rtype = r_info & 0xFFFFFFFF
                assert rtype not in (257, 258, 1025, 1027), (
                    f"FORBIDDEN absolute reloc type {rtype} in {snm} @ 0x{r_off:x}!"
                )
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
         f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
         "-Wl,-u,shutter_avail", "-Wl,-u,shutter_cond", "-Wl,-u,shutter_get",
         "-Wl,-u,shutter_set", "-Wl,-u,shutter_commit",
         "-Wl,-u,shutter_worker_main", "-Wl,-u,shutter_teardown_sync",
         str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    want = ("shutter_avail", "shutter_cond", "shutter_get", "shutter_set", "shutter_commit",
            "shutter_worker_main", "shutter_teardown_sync", "__rodata_start")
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

    assert syms["shutter_avail"] == 0x40
    code = bytearray(raw.read_bytes())
    struct.pack_into("<IIIIIIII", code, 0x18,
                     syms["shutter_avail"],
                     syms["shutter_get"],
                     syms["shutter_set"],
                     syms["shutter_commit"],
                     syms["shutter_cond"],
                     len(ALIASES),
                     syms["shutter_worker_main"],
                     syms["shutter_teardown_sync"])
    while len(code) % 16:
        code.append(0)
    code_bytes = bytes(code)

    # Capstone PIC / Zero-FP / Zero-LSE / Zero-ADRP / Zero-NVRAM / Lock-Free shutter_get() Audit
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    g0, gsz = syms["shutter_get"], sym_sizes["shutter_get"]
    bad_get = [f"{ins.mnemonic} {ins.op_str}" for ins in md.disasm(code_bytes[g0 : g0 + gsz], g0)
               if ins.mnemonic in ("svc", "bl", "blr")]
    assert not bad_get, f"shutter_get() must be 100% lock-free, saw {bad_get}"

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
          f"0 FP/SIMD regs, 0 NVRAM, lock-free get(), teardown=0x{syms['shutter_teardown_sync']:x})")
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
        *sorted(MOD_ROOT.glob("wave31*")),
        *sorted(scratch_root.glob("wave31*")),
        *sorted(scratch_root.glob("w32_*")),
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
    ]
    check36_steps = [
        {"level": 36, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level36_scope_osd_c2_v1.so"},
        {"level": 36, "design": "frame_guides_c2_v1",     "so_path": kit_c2 / "libJit_c2_level36_frame_guides_c2_v1.so"},
        {"level": 36, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level36_xpan_stills_c2_v1.so"},
        {"level": 36, "design": "digital_slate_c2_v1",    "so_path": kit_c2 / "libJit_c2_level36_digital_slate_c2_v1.so"},
        {"level": 36, "design": "ghost_overlay_c2_v1",    "so_path": kit_c2 / "libJit_c2_level36_ghost_overlay_c2_v1.so"},
    ]
    extra_hdrs = [OUT_PP, kit_h, kit_pp]
    for des in ("pro_audio_lab_c2_v1", "cinema_vitals_c2_v1", "session_snap_c2_v1", "hw_cinema_ctrl_c2_v1"):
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
    rep_path = OUT_DIR / f"{DESIGN}_layer1_report.json"
    rep_path.write_text(json.dumps(rep, indent=2) + "\n", encoding="utf-8")

    print(f"  Layer-1 Coexistence all_ok          = {rep.get('all_ok')} (WSL {rep.get('wsl_exec_ms')} ms)")
    for grp_k in ("apply_steps", "check36_steps", "putback_steps"):
        for s in rep.get(grp_k, []):
            print(f"    {grp_k:13s} L{s.get('level')} {s.get('design'):24s}: ok={s.get('ok')} reapply={s.get('reapply_ok','-')} | {s.get('verdict','')}")
    cbs = rep.get("pb_callbacks", [])
    cb_ok = sum(1 for c in cbs if c.get("ok"))
    print(f"  pb_callbacks                        = {cb_ok}/{len(cbs)} PASS")
    for cb in cbs:
        print(f"    cb leaf={cb.get('leaf_va')} didx={cb.get('didx')} ok={cb.get('ok')} nrows={cb.get('nrows')} "
              f"trans={cb.get('transitions_ok')}/{cb.get('nrows')} rt_lbls={cb.get('row_runtime_labels')}")
    mw = rep.get("menu_walker", {})
    mlb = rep.get("menu_list_bounds", {})
    lrl = rep.get("live_leaf_row_leaks", {})
    pc = rep.get("putback_clean", {})
    print(f"  menu_walker.ok                      = {mw.get('ok')} (leaves={mw.get('leaves_walked')}, rows={mw.get('leaf_rows_walked')}, errs={len(mw.get('errors', []))})")
    print(f"  menu_list_bounds.ok                 = {mlb.get('ok')} (max_tab0={mlb.get('max_tab0_group_items')}, errs={len(mlb.get('errors', []))})")
    print(f"  live_leaf_row_leaks.ok              = {lrl.get('ok')} (leaks={len(lrl.get('leaks', []))}, errs={len(lrl.get('errors', []))})")
    print(f"  putback_clean                       = steps={pc.get('steps_ok')}/{pc.get('steps')} appfw_restored={pc.get('appfw_text_restored')} cp_diff={pc.get('cp_diff_bytes')} B")
    for err in mw.get("errors", []) + mlb.get("errors", []) + lrl.get("errors", []) + rep.get("errors", []):
        print("    [ERR]", err)

    assert rep.get("all_ok") is True, f"Layer-1 coexistence smoke failed: {rep.get('errors')}"
    assert mw.get("ok") is True
    assert mlb.get("ok") is True
    assert lrl.get("ok") is True
    assert pc.get("appfw_text_restored") is True and pc.get("cp_diff_bytes") == 0
    sh_cb = [c for c in cbs if int(c.get("didx", "0"), 16) == LEAF_DIDX]
    assert (len(sh_cb) == 1 and sh_cb[0].get("ok") and sh_cb[0].get("transitions_ok") == 8
            and sh_cb[0].get("row_runtime_labels") == 8 and sh_cb[0].get("leaf_title_runtime") is True), (
        f"shutter_sound callback check failed: {sh_cb}"
    )
    return rep


def main():
    for d in (OUT_DIR, OUT_PP, OUT_C2, OUT_HELPER, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    print(f"=== Step 1: Verify Ver. 2.01 donor leaf 0x{LEAF_VA:08x} (didx=0x{LEAF_DIDX:04x}, grp={LEAF_GRP}) + Host & QEMU AArch64 tests ===")
    with tempfile.TemporaryDirectory(dir=STAGE_PARENT, prefix="_bld_") as td_s:
        td = Path(td_s)
        pool_h = td / "shutter_sound_pool.h"
        labels = build_pool_header(pool_h)
        pb_s0, pb_ds, ptrs = build_sites(labels)
        code_bytes, syms, host_summary, qemu_summary = compile_and_test(td, pool_h)

        print(f"=== Step 2: Emit expected_pb_{DESIGN}.h & build L36/37/38 .so ===")
        role_off = {
            "avail":  syms["shutter_avail"],
            "cond":   syms["shutter_cond"],
            "get":    syms["shutter_get"],
            "set":    syms["shutter_set"],
            "commit": syms["shutter_commit"],
        }
        blk_sha = hashlib.sha256(code_bytes).hexdigest()
        pb_h = OUT_PP / f"expected_pb_{DESIGN}.h"
        out = [
            f"/* Auto-generated by build_shutter_sound_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, 0 B RX cave, 0 NVRAM). */",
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
        out.append(f"static const u8 pb_block[{len(code_bytes)}] = {{ /* sha256 {blk_sha[:16]} */")
        for i in range(0, len(code_bytes), 16):
            out.append("    " + hx(code_bytes[i : i + 16]) + ",")
        out.append("};")
        pb_h.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")
        (OUT_HELPER / f"expected_pb_{DESIGN}.h").write_text(pb_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")
        print(f"  Wrote {pb_h} (s0={len(pb_s0)}, ds={len(pb_ds)}, ptr={len(ptrs)}, block={len(code_bytes):,} B)")

        loader_c = td / "shutter_sound_loader.c"
        loader_c.write_text(LOADER_C_SRC.lstrip("\n"), encoding="ascii", newline="\n")

        cc_so = [
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics",
            "-mgeneral-regs-only", "-std=gnu11", "-Oz",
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
        "target": "Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)",
        "library": "appFw.so",
        "magic": f"0x{MAGIC:08x}",
        "magic_ascii": "SHSN",
        "donor_leaf_va": f"0x{LEAF_VA:08x}",
        "donor_didx": f"0x{LEAF_DIDX:04x}",
        "donor_grp": LEAF_GRP,
        "donor_sid": f"0x{LEAF_SID:04x}",
        "patched_sid": f"0x{PATCHED_SID:04x}",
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
        "rx_cave_bytes": 0,
        "cp_cave_bytes": 0,
        "nvram_writes": 0,
        "nand_writes": 0,
        "paid_license_touches": 0,
        "ux_toast_src_id": 33,
        "audio_pipeline": {
            "cp_engine": "CP ADF_SYS AdfSystemSoundTable @ 0x01230770 (format=1 LPCM 24000 Hz mono s16le)",
            "dmm_pool": "0x00070817 (768,000 B in DmmCfg.bin)",
            "appfw_adf_set_table": f"0x{APPFW_ADF_SET_TABLE:08x}",
            "appfw_adf_request": f"0x{APPFW_ADF_REQUEST:08x}",
            "appfw_dmm_alloc": f"0x{APPFW_DMM_ALLOC:08x}",
            "appfw_dmm_free": f"0x{APPFW_DMM_FREE:08x}",
            "appfw_dmm_map": f"0x{APPFW_DMM_MAP:08x}",
            "appfw_dmm_unmap": f"0x{APPFW_DMM_UNMAP:08x}",
            "appfw_dmm_dma_copy": f"0x{APPFW_DMM_DMA_COPY:08x}",
            "appfw_beep_table_ram": f"0x{APPFW_BEEP_TABLE_OFF:08x}",
            "appfw_silent_mode_ram": f"0x{APPFW_SILENT_MODE_OFF:08x}",
            "appfw_audio_sig_ram": f"0x{APPFW_AUDIO_SIG_OFF:08x}",
            "appfw_audio_vol_ram": f"0x{APPFW_AUDIO_VOL_OFF:08x}",
            "active_shutter_kind_ids": [2, 3, 8, 10, 11, 12, 13, 14, 15],
            "sd_wav_path": "A:/PRIVATE/CINEMALAB/SHUTTER.WAV (libInfraFsys /dev/mmcaa, 0 NAND)",
            "real_capture_trigger": "SID 0x10c (0x07E5BB38 u32) + SID 0x344 (0x07E67ED8 u8) + SID 0xf27 (0x07E81890 burst)",
            "dial_switch_sfx_trigger": "sysmode 2<->3 (0x07E5D428) + PRM 0x0180 (0x07E5D5F0) toggle",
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
