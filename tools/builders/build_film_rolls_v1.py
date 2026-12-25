#!/usr/bin/env python3
"""
build_film_rolls_v1.py — Clean-Room Colorimetric Film-Emulation Fitter, Host-Test Runner,
                         Capstone PIC/LSE/Zero-NVRAM Auditor, Cross-Module Collision Checker,
                         Dual-Deployer & Simulated-Camera Selftest Runner for Wave 10 Track 3:
                         Live Custom Film Rolls (`film_rolls_c2_v1`, Levels 36/37/38)
                         on Sony ILCE-7CM2 (a7C II, Ver. 2.01).

Menu Placement : MENU > Shooting > Shooting Display > Film Roll
                 Donor leaf didx=0x18c (396), grp=0x183 (387), sid=0x061a @ 0x5a22440
                 (Stock scr=(0x02e1, 0x00d4): Main Menu commits ONLY on ENTER!)
3 Options      : 0 (1534 @ 0x599dec8) : Stock Sony   — 100% bit-for-bit stock Ver. 2.01 cpapp ISP tables
                 1 (1535 @ 0x599df80) : Fuji/Ricoh 6 — Classic Chrome, Classic Neg, Reala Ace,
                                                       Nostalgic Neg, Velvia 50, Ricoh Positive Film
                 2 (1536 @ 0x599e038) : Kodak/Cine 6 — Portra 400, Gold 200, Kodachrome 64,
                                                       CineStill 800T, Ektar 100, Aerocolor 2460
6 Live Slots   : Creative Look VV2 (row 4), FL (row 5), FL2 (row 6), FL3 (row 7), IN (row 8), SH (row 9)
                 (ST, PT, NT, VV, BW, SE stay 100% untouched stock Sony reference looks!)
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()


import hashlib
import json
import math
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import capstone as C

STAGE_DIR    = _paths.work_dir("build_film_rolls_v1")
BUILD_ROOT   = STAGE_DIR
COMMON_DIR   = _paths.SRC_DIR
OUT_ROOT     = BUILD_ROOT / "out"


def _resolve_mod_root() -> Path:
    return _paths.MOD_ROOT


MOD_ROOT     = _paths.MOD_ROOT
PY           = _paths.PY
UNPACKED     = _paths.UNPACKED_DIR / "firmware.tar_unpacked"
DEV          = UNPACKED / "0700_part_image" / "dev"
APPFW_P      = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P     = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
LIBSENCORE_P = DEV / "nflasha15_unpacked" / "lib" / "libsencore.so"
CPAPP_P      = DEV / "nflasha8_unpacked" / "cpapp-b.bin"
PP_DIR       = UNPACKED / "0110_backup" / "SYSIPSX-DSLR" / "PP"
PP0_P        = PP_DIR / "CX89700_ALLLANG.bin"

TEST_CT6     = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_CT6      = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
HELPER_C2    = OUT_ROOT / "helper_c2"
KIT_C2       = OUT_ROOT / "helper_c2"
HELPER_PP    = OUT_ROOT / "helper_pp"
KIT_PP       = OUT_ROOT / "helper_pp"
DESIGNS      = OUT_ROOT / "designs"
TEST_DESIGNS = OUT_ROOT / "designs"
# Read-only peer dirs for cross-module collision audit ONLY (NEVER written!)
AUDIT_HELPER = TEST_CT6 / "helper"
AUDIT_KIT_H  = KIT_CT6 / "helper"
AUDIT_PP     = TEST_CT6 / "helper_pp"
AUDIT_KIT_PP = KIT_CT6 / "helper_pp"
HELPER       = AUDIT_HELPER
KIT_HELPER   = AUDIT_KIT_H

DESIGN       = "film_rolls_c2_v1"
MAGIC        = 0x4D4C4946  # 'FILM'
CP_BASE      = 0x00108000
RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0

# Exclusive Wave 10/12 Track 1 appFw.so resources (strictly inside [0x5a00000..0x5a27fff] + 3 exclusive Angle rows!)
# NOTE (Wave 12 RC1 fix): 0x5a22440 (didx=0x18c=396) belongs to grp=0x183 (387) in appFw's grp->didx table (0x3df8d40[396]).
# Stock rows 1343/1344 belong to grp=0x17f (383) -> didx=0x188 (392, active Live View Display @ 0x5ad0670)!
# Using 3 exclusive free Angle donor rows (1534, 1535, 1536) rebound 417->387 in 0x7602f70 BOTH routes ENTER commits
# cleanly to 0x5a22440->film_commit() AND keeps stock Live View Display (0x5ad0670, rows 1343/1344) 100% untouched!
LEAF_VA      = 0x5A22440   # MENU > Shooting > Shooting Display > Film Roll
LEAF_DIDX    = 0x18C       # 396
LEAF_GRP     = 0x183       # 387 (proven directly from 0x3df8d40[396]: grp=387 -> didx=396!)
LEAF_SID     = 0x061A      # 1562
DONOR_GRP    = 417         # Angle donor group
DONOR_SID    = 0x0638      # 1592
ALIASES      = [1534, 1535, 1536]
ROW_VAS      = {
    1534: 0x599DEC8,       # Exclusive Angle donor row 1534 -> Stock Sony
    1535: 0x599DF80,       # Exclusive Angle donor row 1535 -> Fuji/Ricoh 6
    1536: 0x599E038,       # Exclusive Angle donor row 1536 -> Kodak/Cine 6
}

# Creative Look leaf (0x5a2fde0) rows 4..9: VV2, FL, FL2, FL3, IN, SH
CL_ROW_VAS = [
    0x5999128,  # row 4: VV2
    0x59991E0,  # row 5: FL
    0x5999298,  # row 6: FL2
    0x5999350,  # row 7: FL3
    0x5999408,  # row 8: IN
    0x59994C0,  # row 9: SH
]

# appFw.so, libObj.so & libsencore.so Ver. 2.01 VAs
APPFW_DLSYM          = 0x165E810
APPFW_SYSTEM_MODE    = 0x285F040
APPFW_SYSMODE_OFF    = 0x7E5D428
APPFW_REC_STATUS_FN  = 0x285C1E0
APPFW_REC_STATUS_OFF = 0x7E54C38
APPFW_CL_INH_OFF     = 0x7E705B4
APPFW_CL_VAL_FN      = 0x286964C
APPFW_CL_VAL_OFF     = 0x7E70598  # Volatile RAM u32 current Creative Look (0=ST, 4=VV2, 5=FL, 6=IN, 7=SH, 16=OFF, 17=FL2, 18=FL3)
APPFW_CL_SHAD_FN     = 0x2869660
APPFW_CL_SHAD_OFF    = 0x7E705A8  # Volatile RAM u32* optional shadow ptr (read by 0x2570500 / 0x1c00a04)
APPFW_PROP_NOTIFY1   = 0x2506FF0
APPFW_PROP_NOTIFY2   = 0x2506218
APPFW_PROP_OBSMAP    = 0x5BA9ED0  # loaded by 0x2506ff0 @ 0x2507008..0x2507010 (non-NULL only when appFw is booted!)
APPFW_PROP_READY1    = 0x7E4E608  # loaded by 0x2506054 @ 0x250608c..0x2506090
APPFW_PROP_READY2    = 0x7E4E5E8  # loaded by 0x2506054 @ 0x2506094..0x2506098
APPFW_PROP_BUCKETS     = 0x7E4E688  # loaded by 0x2506054 @ 0x25060ac..0x25060bc (udiv divisor)
APPFW_SCRMGR_PTR       = 0x75B1BB0  # non-NULL only on real booted im.elf (Cetus IPC runtime ready guard)
APPFW_DRAW_STATE_B_FN  = 0x1E4C4DC  # GraphicsEngine drawStateB wakeup guard prologue
APPFW_DRAW_STATE_B_GOT = 0x5B884E0  # GOT entry holding appFw + 0x5c1efe0
APPFW_DRAW_STATE_B_OFF = 0x5C1EFE0  # GraphicsEngine dirty wakeup flag for 60 fps OSD toasts
APPFW_PID_402F         = 0x34CD7C8  # Synchronous Cetus IPC PID 0x402f -> 0x3541604 -> 0x35287f0 -> cpapp 0x00356484 (flg=1)
APPFW_PID_40F3         = 0x34CD848  # Synchronous Cetus IPC PID 0x40f3 -> 0x35414cc -> cpapp 0x003565b0 (flg=0 -> 0x00996fec!)
APPFW_IPC_SEQ_FN       = 0x352D794  # Monotonic Cetus IPC sequence ID allocator (*0x5ef3fe0)
APPFW_PROP_FLUSH_FN    = 0x24CB494  # Lock-safe deferred prop queue 0x7e4e630 flush (0x24cb320 -> obs_066b -> exec_cl_plus)
APPFW_CL_CTR_TBL_FN    = 0x287EEB0  # Creative Look Contrast table getter -> 0x7ead048 (18 x u32, for PID 0x40f3)
APPFW_CL_CTR_TBL_OFF   = 0x7EAD048
APPFW_LOG_MOVIE_FN     = 0x286725C  # PRM_setting_log_shooting getter -> 0x7e6e478 (0=Off, 1..3=Log On)
APPFW_LOG_MOVIE_OFF    = 0x7E6E478
APPFW_LOG_STILL_FN     = 0x28672D4  # PRM_setting_still_log_shooting getter -> 0x7e6e4e0 (0=Off)
APPFW_LOG_STILL_OFF    = 0x7E6E4E0
APPFW_CL_BASE_TBL_FN   = 0x287EE10  # Creative Look Custom 1..6 base_look table getter -> 0x7eac508
APPFW_CL_BASE_TBL_OFF  = 0x7EAC508
APPFW_FL23_CONV_FN     = 0x35287F0
APPFW_FL23_GATE_OFF  = 0x3528838
APPFW_FL23_GATE_ACT  = 0x01000706

LIBOBJ_INST          = 0x0174F78
LIBOBJ_MKTEXT        = 0x012459C
LIBOBJ_IMPL          = 0x02EC9B8

LIBSC_ALLOC          = 0x0000EDA0
LIBSC_FREE           = 0x0000EFA4
LIBSC_CCACHE         = 0x00013B9C
LIBSC_XFER           = 0x00013D90
LIBSC_MIN_RX         = 0x00014000

# Exact 14 live-silicon-proven pure-data cpapp RAM regions for the 6 Creative Look slots (VV2, FL, FL2, FL3, IN, SH)
# Note: FL2/FL3 GamTblData lives at 0x0179B100..0x0179BE80 (unused BLK13 zero banks 26..30, 64B-aligned,
#       100% all-zero across all 12 regional PP files & unseeded CP BSS, 0 runtime ring-buffer mutators!).
#       Movie GamDir[41..44] (0x01109188) is intentionally NOT touched: cpapp SetupGamParams (0x0042b3bc) always
#       selects isoTable=6 (slot 6 -> 0x00e08c10..0x00e092d0, already updated in Region 1!), and HasIsoGam (0x00ad7404
#       -> AE metering 0x0088574c) checks GamDir[gam][5] != 0 so stock [0..5]==NULL MUST be preserved!
FL23_GAM_CAVE = 0x0179B100
CP_REGIONS = [
    (0x00E07A10, 3456),  #  0: GamTblData FL_p05, FL_p6, VV2_p05, VV2_p6, IN_p05, IN_p6 (6 x 576 B)
    (0x00E08790, 3456),  #  1: GamTblData SH_p05, SH_p6, FL_m6, VV2_m6, IN_m6, SH_m6 (6 x 576 B)
    (0x01108D98,   56),  #  2: 0x01108d0c gam[5..6] pointer directory (FL2 & FL3 Photo, stock NULL)
    (0x01108EB0,   56),  #  3: 0x01108d0c gam[15..16] pointer directory (FL2 & FL3 Movie, stock NULL)
    (0x01794DB3,    2),  #  4: CC1 Photo idx 0x03 (FL2 -> 22), 0x04 (FL3 -> 24)
    (0x01794DC8,    2),  #  5: CC1 Movie idx 0x18 (FL2 -> 23), 0x19 (FL3 -> 25)
    (0x01795000,  512),  #  6: CC1 banks 8..15 (FL_p/m, IN_p/m, SH_p/m, VV2_p/m, 8 x 64 B)
    (0x01795380,  256),  #  7: CC1 banks 22..25 (FL2_p/m, FL3_p/m, 4 x 64 B, stock 0)
    (0x01796249,    2),  #  8: BLK13 Photo idx 0x03 (FL2 -> 22), 0x04 (FL3 -> 24)
    (0x0179625E,    2),  #  9: BLK13 Movie idx 0x18 (FL2 -> 23), 0x19 (FL3 -> 25)
    (0x01797A90, 3072),  # 10: BLK13 banks 8..11 (FL_p/m, IN_p/m, 4 x 768 B)
    (0x01798690, 3072),  # 11: BLK13 banks 12..15 (SH_p/m, VV2_p/m, 4 x 768 B)
    (0x0179A490, 3072),  # 12: BLK13 banks 22..25 (FL2_p/m, FL3_p/m, 4 x 768 B, stock 0)
    (0x0179B100, 3456),  # 13: Dedicated FL2 & FL3 Photo+Movie GamTblData cave in BLK13 zero banks 26..30 (6 x 576 B)
]

FORBIDDEN_NVRAM_U32    = (0x036830A8, 0x02CF195C, 0x0165EB40, 0x035AA8C0)
FORBIDDEN_NVRAM_TOKENS = ("036830a8", "02cf195c", "165eb40", "35aa8c0", "nvram_save", "bk_write", "bk_sync", "backup_write")
FORBIDDEN_LSE_PREFIXES = (
    "swp", "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "cas", "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)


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
                if ri == 0x403:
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

    def in_relro(self, va: int, n: int) -> bool:
        return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]

    def dynsym_va(self, name: str) -> int:
        e_shoff, = struct.unpack_from("<Q", self.buf, 0x28)
        e_shent, e_shnum = struct.unpack_from("<HH", self.buf, 0x3A)
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            _, sh_type, _, _, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", self.buf, sh)
            if sh_type == 11:
                str_off, = struct.unpack_from("<Q", self.buf, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, sh_entsz or 24):
                    st_name, _, _, st_shndx, st_val, _ = struct.unpack_from("<IBBHQQ", self.buf, off)
                    if st_shndx == 0:
                        continue
                    end = self.buf.index(b"\x00", str_off + st_name)
                    if self.buf[str_off + st_name : end].decode("ascii", "ignore") == name:
                        return st_val
        raise KeyError(name)


appfw      = Elf64(APPFW_P)
libobj     = Elf64(LIBOBJ_P)
libsencore = Elf64(LIBSENCORE_P)
cpapp      = CPAPP_P.read_bytes()


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    return hx(b.ljust(16, b"\x00"))


def fmt_u32(ws) -> str:
    return ", ".join(f"0x{w:08x}u" for w in ws)


def fmt_s16_rows(vals, per_row=16) -> str:
    lines = []
    for i in range(0, len(vals), per_row):
        lines.append("        " + ", ".join(f"{int(v):4d}" for v in vals[i : i + per_row]) + ",")
    return "\n".join(lines)


def extract_bk4_02a4(img: bytes, slot: int) -> bytes:
    pos = img.find(b"BK4\x00", 0xEC000)
    assert pos >= 12 and img[pos - 8 : pos - 4] == b"\xaa\xaa\xaa\xaa"
    base = pos - 12
    grps, _, _ = struct.unpack_from("<III", img, base + 0x10)
    idx_base = base + 0x100 + 6 * grps
    cnt, first = struct.unpack_from("<HI", img, base + 0x100 + 6 * 0x02A4)
    assert slot < cnt
    _, pk = struct.unpack_from("<HI", img, idx_base + 6 * (first + slot))
    ro, rs = base + (pk & 0xFFFFFF), pk >> 24
    if rs == 255:
        rs, = struct.unpack_from("<H", img, ro)
        ro += 2
    return img[ro : ro + rs]


# ==============================================================================
# 1. Clean-Room First-Principles Photochemical Film-Emulation Fitter (Wave 13 v2)
# ==============================================================================
#
# Binary-verified BIONZ XR (ILCE-7CM2 Ver. 2.01) 3-stage ISP transfer model:
#   Stage 1 — BLK13 (`0x017960b0`, cpapp `0x00751092`/`0x00750300`, pre-gamma linear RGB):
#     16 CCW HSV hue sectors (0=R, 60=Y, 120=G, 180=C, 240=B, 300=M) x 3 ABSOLUTE
#     illuminants (Tungsten / Daylight / Shade), Q10 = 1024 exact row-sum-1 3x3 matrix:
#       R' = R + (c0*(R-G) + c1*(R-B))/1024, G' = G + (c2*(G-R) + c3*(G-B))/1024,
#       B' = B + (c4*(B-R) + c5*(B-G))/1024.
#     Composed exactly via M_new[m][s] = T_film[s] @ M_ST[m][s] where
#       T_film[s] = D_sub(h, dens) @ R_hue_sat(d_hue, sat) @ M_dir(skin_w):
#       - M_dir  : photochemical DIR-coupler interimage 3x3 matrix (row-sum == 1.0)
#       - R_hs   : luma-preserving BT.709 hue-rotation & saturation matrix
#       - D_sub  : linearized Beer-Lambert subtractive CMY dye absorption
#                  I - dens * [1,1,1]^T @ u(h)^T (exact row-sum == 1.0 -> 0.00 gray drift!)
#       - 123 deg Vectorscope I-line skin-tone protection (`skin_lock` around HSV 25 +/- 30 deg).
#   Stage 2 — GamTblData (`0x00e07a10..0x00e09510` + FL2/FL3 cave `0x0179b100`, `0x0042b128`):
#     129-point piecewise-exponential 17-bit tone curve shaped by a pivoted dual-slope
#     Hurter-Driffield S-curve (Kodak 2383 / Fuji 3513 / Reversal) with true D-min matte
#     black toe (`toe_matte`) and smooth highlight shoulder compression (`shoulder`).
#   Stage 3 — CC1 (`0x01793bb0`, `CC1[0xeff]==1` 10-bit mode, `0x007512e4`/`0x0023ec80`):
#     4-quadrant post-gamma YCrCb `(Cr, Cb)` chroma matrix with all 4 quadrant gains
#     `A[4..7]` (`g_Cr+`, `g_Cb+`, `g_Cr-`, `g_Cb-` in Q8=/256) and 4 cross-hue terms
#     `A[0..3]` (`h_Cb2Cr+`, `h_Cr2Cb+`, `h_Cb2Cr-`, `h_Cr2Cb-` in Q10=/1024) modulated
#     relative to Sony's neutral ST Ver. 2.01 baseline across all 3 illuminants.
# ZERO bytes, LUTs, or assets copied from any external repository.

FILM_SPECS = {
    # ---------------- Option 1: Roll A (Fuji / Ricoh 6) ----------------
    "Classic Chrome": {
        "slot": "VV2", "ui_txt": "VV2:Cl.Chrome", "ui_hlp": "Classic Chrome",
        "skin_lock": 0.90,
        "toe_matte": -0.016, "gamma_sh": 1.24, "gamma_hi": 1.18, "pivot": 0.46, "shoulder": +0.18, "mid_bias": -0.14,
        "dir_mat": [[0.94, 0.07, -0.01], [0.05, 0.87, 0.08], [0.03, 0.10, 0.87]],
        "cc1_dh4": (-175, +45, -290, -210), "cc1_gmul4": (0.70, 0.56, 0.62, 0.66),
        "hue_bands": [
            (  4.0, 44.0, +10.0, 0.78, +0.20),  # restrained brick-terracotta documentary reds
            ( 32.0, 32.0,  -2.0, 0.90, +0.02),  # calm neutral documentary skin on 123 deg I-line
            (118.0, 62.0, -20.0, 0.58, +0.20),  # strongly muted olive-bronze foliage
            (218.0, 68.0, -24.0, 0.60, +0.22),  # signature muted steel-cyan skies
        ],
    },
    "Classic Neg": {
        "slot": "FL", "ui_txt": "FL:ClassicNeg", "ui_hlp": "Classic Neg.",
        "skin_lock": 0.90,
        "toe_matte": +0.015, "gamma_sh": 1.44, "gamma_hi": 1.32, "pivot": 0.47, "shoulder": +0.28, "mid_bias": -0.15,
        "dir_mat": [[1.08, -0.04, -0.04], [-0.05, 1.00, 0.05], [-0.03, -0.08, 1.11]],
        "cc1_dh4": (-210, +125, -385, -270), "cc1_gmul4": (0.90, 0.72, 0.78, 0.72),
        "hue_bands": [
            (  2.0, 40.0, +16.0, 1.14, +0.22),  # bold amber-rust & coral street reds
            ( 28.0, 26.0,  -5.5, 0.96, +0.01),  # crisp protected skin
            (130.0, 68.0, +32.0, 0.74, +0.22),  # unmistakable emerald-teal foliage/shadow split
            (226.0, 62.0, -18.0, 0.80, +0.22),  # cool muted teal-slate blues
        ],
    },
    "Reala Ace": {
        "slot": "FL2", "ui_txt": "FL2:Reala Ace", "ui_hlp": "Fuji Reala Ace",
        "skin_lock": 0.92,
        "toe_matte": +0.062, "gamma_sh": 0.92, "gamma_hi": 1.04, "pivot": 0.45, "shoulder": +0.16, "mid_bias": +0.20,
        "dir_mat": [[1.05, -0.06, 0.01], [-0.04, 1.12, -0.08], [0.00, -0.06, 1.06]],
        "cc1_dh4": (-110, +105, -155, -110), "cc1_gmul4": (0.92, 1.28, 1.28, 0.94),
        "hue_bands": [
            (  2.0, 44.0,  +6.0, 1.08, +0.06),  # crisp true-to-life Fuji 3513 reds
            ( 30.0, 36.0,  +0.0, 1.00, +0.00),  # luminous high-fidelity skin
            (126.0, 60.0, +20.0, 1.22, +0.08),  # clean transparent emerald greens
            (234.0, 60.0, +14.0, 1.26, +0.10),  # clear transparent royal blues
        ],
    },
    "Nostalgic Neg": {
        "slot": "FL3", "ui_txt": "FL3:Nostalg.N", "ui_hlp": "Nostalgic Neg.",
        "skin_lock": 0.86,
        "toe_matte": +0.095, "gamma_sh": 0.90, "gamma_hi": 1.12, "pivot": 0.44, "shoulder": +0.34, "mid_bias": +0.13,
        "dir_mat": [[1.04, 0.02, -0.06], [0.03, 0.99, -0.02], [-0.04, 0.10, 0.94]],
        "cc1_dh4": (-195, +175, -255, +175), "cc1_gmul4": (1.00, 0.62, 0.82, 0.98),
        "hue_bands": [
            ( 14.0, 54.0, +18.0, 1.06, +0.12),  # glowing amber-golden highlights & warm mids
            ( 54.0, 52.0, -14.0, 1.02, +0.15),  # rich honey-amber yellows
            (134.0, 58.0, +20.0, 0.84, +0.12),  # warm vintage muted emerald greens
            (216.0, 66.0, -24.0, 0.74, +0.12),  # vintage desaturated warm-cyan skies
        ],
    },
    "Velvia 50": {
        "slot": "IN", "ui_txt": "IN:Velvia 50", "ui_hlp": "Fuji Velvia 50",
        "skin_lock": 0.94,
        "toe_matte": -0.064, "gamma_sh": 1.46, "gamma_hi": 1.28, "pivot": 0.48, "shoulder": +0.18, "mid_bias": -0.15,
        "dir_mat": [[1.15, -0.08, -0.07], [-0.07, 1.15, -0.08], [-0.04, -0.09, 1.13]],
        "cc1_dh4": (-15, +210, +185, +35), "cc1_gmul4": (1.18, 1.34, 1.26, 1.04),
        "hue_bands": [
            (346.0, 38.0, -14.0, 1.26, +0.28),  # deep crimson-magenta slide reds
            ( 24.0, 26.0, +12.0, 0.96, +0.02),  # protected 123 deg skin anchor band
            ( 56.0, 40.0,  -8.0, 1.08, +0.18),  # glowing saturated golden yellows
            (122.0, 60.0, +16.0, 1.30, +0.26),  # hyper-vivid electric emerald foliage
            (240.0, 68.0, +18.0, 1.32, +0.28),  # dramatic deep cobalt-violet skies
        ],
    },
    "Ricoh Positive": {
        "slot": "SH", "ui_txt": "SH:Ricoh Pos.", "ui_hlp": "Ricoh Positive",
        "skin_lock": 0.88,
        "toe_matte": -0.056, "gamma_sh": 1.44, "gamma_hi": 1.26, "pivot": 0.48, "shoulder": +0.14, "mid_bias": -0.16,
        "dir_mat": [[1.08, -0.06, -0.02], [-0.04, 1.00, 0.04], [-0.03, -0.07, 1.10]],
        "cc1_dh4": (-195, +75, -185, -255), "cc1_gmul4": (1.06, 1.26, 0.78, 0.68),
        "hue_bands": [
            (  0.0, 46.0, -12.0, 1.22, +0.26),  # punchy crimson GR street accents
            ( 34.0, 34.0,  +2.0, 0.88, +0.04),  # restrained gritty street skin
            (124.0, 56.0, +20.0, 0.74, +0.24),  # deep dark pine-forest greens
            (218.0, 66.0, -18.0, 1.26, +0.26),  # signature GR bold teal-cerulean skies
        ],
    },

    # ---------------- Option 2: Roll B (Kodak / Cine 6) ----------------
    "Portra 400": {
        "slot": "VV2", "ui_txt": "VV2:Portra400", "ui_hlp": "Kodak Portra400",
        "skin_lock": 0.88,
        "toe_matte": +0.098, "gamma_sh": 0.88, "gamma_hi": 1.04, "pivot": 0.44, "shoulder": +0.28, "mid_bias": +0.16,
        "dir_mat": [[0.96, 0.05, -0.01], [0.03, 0.94, 0.03], [-0.01, 0.09, 0.92]],
        "cc1_dh4": (-145, +85, -135, +45), "cc1_gmul4": (1.02, 0.82, 0.84, 1.00),
        "hue_bands": [
            ( 26.0, 44.0,  +5.0, 1.04, -0.04),  # luminous creamy warm peach-gold skin
            ( 58.0, 50.0, -10.0, 1.02, +0.04),  # airy warm pastel yellows
            (116.0, 60.0, -16.0, 0.76, +0.06),  # soft organic pastel sage greens
            (210.0, 62.0, -16.0, 0.88, +0.00),  # airy bright pastel cyan skies
        ],
    },
    "Gold 200": {
        "slot": "FL", "ui_txt": "FL:Gold 200", "ui_hlp": "Kodak Gold 200",
        "skin_lock": 0.86,
        "toe_matte": +0.076, "gamma_sh": 0.90, "gamma_hi": 1.08, "pivot": 0.44, "shoulder": +0.34, "mid_bias": +0.15,
        "dir_mat": [[1.05, -0.02, -0.03], [0.03, 1.02, -0.05], [-0.04, 0.09, 0.95]],
        "cc1_dh4": (-185, +190, -145, +195), "cc1_gmul4": (1.02, 1.00, 0.90, 0.98),
        "hue_bands": [
            ( 14.0, 50.0, +13.0, 1.08, +0.14),  # unmistakable sunlit amber-gold reds & mids
            ( 54.0, 52.0, -16.0, 1.02, +0.18),  # rich sunlit Kodak Gold yellows
            (110.0, 56.0, -22.0, 0.92, +0.08),  # warm sun-kissed golden foliage
            (220.0, 62.0,  -8.0, 1.12, +0.10),  # lively warm-summer cobalt blues
        ],
    },
    "Kodachrome 64": {
        "slot": "FL2", "ui_txt": "FL2:Kodachr64", "ui_hlp": "Kodachrome 64",
        "skin_lock": 0.90,
        "toe_matte": -0.060, "gamma_sh": 1.44, "gamma_hi": 1.24, "pivot": 0.48, "shoulder": +0.28, "mid_bias": -0.16,
        "dir_mat": [[1.12, -0.07, -0.05], [0.04, 1.00, -0.04], [-0.04, -0.10, 1.14]],
        "cc1_dh4": (-195, +100, -245, +65), "cc1_gmul4": (1.06, 0.92, 0.70, 0.94),
        "hue_bands": [
            (  4.0, 48.0, +10.0, 1.16, +0.28),  # iconic high-density archival crimson-ochre reds
            ( 48.0, 46.0, -12.0, 1.02, +0.24),  # rich deep brass-gold yellows
            (128.0, 58.0, +20.0, 0.70, +0.26),  # dark archival pine greens
            (212.0, 66.0, -22.0, 1.02, +0.24),  # deep archival cerulean-cobalt skies
        ],
    },
    "CineStill 800T": {
        "slot": "FL3", "ui_txt": "FL3:Cine 800T", "ui_hlp": "CineStill 800T",
        "skin_lock": 0.90,
        "toe_matte": +0.048, "gamma_sh": 1.22, "gamma_hi": 1.24, "pivot": 0.47, "shoulder": +0.22, "mid_bias": -0.16,
        "dir_mat": [[1.07, -0.06, -0.01], [-0.05, 1.03, 0.02], [-0.03, -0.11, 1.14]],
        "cc1_dh4": (-120, -270, -400, -320), "cc1_gmul4": (1.10, 1.34, 1.18, 0.74),
        "cc1_illum_dh": (-55, -20, +15),
        "hue_bands": [
            (  6.0, 44.0, +12.0, 1.20, +0.18),  # glowing tungsten neon reds & oranges
            ( 34.0, 32.0,  -2.0, 0.94, +0.02),  # clean cinema skin under mixed tungsten
            (152.0, 68.0, +30.0, 1.14, +0.16),  # unmistakable cool emerald-cyan fluorescent greens
            (216.0, 68.0, -26.0, 1.32, +0.20),  # signature Vision3 500T cool cyan-blue tungsten shadows/mids
        ],
    },
    "Ektar 100": {
        "slot": "IN", "ui_txt": "IN:Ektar 100", "ui_hlp": "Kodak Ektar 100",
        "skin_lock": 0.90,
        "toe_matte": +0.024, "gamma_sh": 1.04, "gamma_hi": 1.10, "pivot": 0.45, "shoulder": +0.30, "mid_bias": +0.14,
        "dir_mat": [[1.10, -0.06, -0.04], [-0.03, 1.08, -0.05], [-0.03, -0.07, 1.10]],
        "cc1_dh4": (-95, +155, +90, +100), "cc1_gmul4": (1.06, 1.24, 1.14, 0.96),
        "hue_bands": [
            (  4.0, 46.0,  +8.0, 1.18, +0.18),  # ultra-clean vivid ruby-scarlet reds
            ( 32.0, 34.0,  -1.5, 1.00, +0.02),  # controlled natural skin without clipping
            ( 56.0, 38.0,  -4.0, 1.02, +0.16),  # clean sunlit golds
            (114.0, 56.0, -14.0, 1.20, +0.14),  # vibrant sunlit landscape foliage
            (208.0, 64.0, -20.0, 1.28, +0.18),  # deep clean turquoise skies
        ],
    },
    "Aerocolor 2460": {
        "slot": "SH", "ui_txt": "SH:Aerocolor", "ui_hlp": "Aerocolor 2460",
        "skin_lock": 0.88,
        "toe_matte": +0.095, "gamma_sh": 0.90, "gamma_hi": 1.06, "pivot": 0.43, "shoulder": +0.30, "mid_bias": +0.16,
        "dir_mat": [[1.07, -0.05, -0.02], [-0.06, 1.06, 0.00], [0.00, -0.06, 1.06]],
        "cc1_dh4": (-195, +115, -310, +55), "cc1_gmul4": (1.06, 1.08, 1.16, 0.88),
        "hue_bands": [
            ( 12.0, 52.0, +20.0, 1.18, +0.08),  # signature warm aerial terracotta-vermilion reds
            ( 38.0, 36.0,  +2.0, 0.96, -0.02),  # bright airy pastel skin
            (142.0, 66.0, +28.0, 1.10, +0.08),  # mint-teal aerial foliage shift
            (196.0, 66.0, -24.0, 1.18, +0.06),  # luminous aqua sky
        ],
    },
}

ROLL_A_ORDER = ["Classic Chrome", "Classic Neg", "Reala Ace", "Nostalgic Neg", "Velvia 50", "Ricoh Positive"]
ROLL_B_ORDER = ["Portra 400", "Gold 200", "Kodachrome 64", "CineStill 800T", "Ektar 100", "Aerocolor 2460"]


def _mat3_mul(A, B):
    return [[sum(A[i][k] * B[k][j] for k in range(3)) for j in range(3)] for i in range(3)]


def _mat3_inv(M):
    a, b, c = M[0]
    d, e, f = M[1]
    g, h, i = M[2]
    det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g)
    return [
        [(e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det],
        [(f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det],
        [(d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det],
    ]


def _blk6_to_mat(c):
    c0, c1, c2, c3, c4, c5 = c
    return [
        [1.0 + (c0 + c1) / 1024.0, -c0 / 1024.0, -c1 / 1024.0],
        [-c2 / 1024.0, 1.0 + (c2 + c3) / 1024.0, -c3 / 1024.0],
        [-c4 / 1024.0, -c5 / 1024.0, 1.0 + (c4 + c5) / 1024.0],
    ]


def _normalize_row_sum_1(M):
    return [[x / sum(row) for x in row] for row in M]


def _rot_hue_luma_mat(deg: float, sat: float):
    """Exact luma-preserving BT.709 hue-rotation & chroma-scaling 3x3 matrix (row-sum == 1.0)."""
    T_fwd = [
        [0.2126, 0.7152, 0.0722],
        [-0.114572106, -0.385427894, 0.5],
        [0.5, -0.454152908, -0.045847092],
    ]
    T_inv = [
        [1.0, 0.0, 1.5748],
        [1.0, -0.187324273, -0.468124273],
        [1.0, 1.8556, 0.0],
    ]
    rad = math.radians(deg)
    c, s = math.cos(rad) * sat, math.sin(rad) * sat
    R = [[1.0, 0.0, 0.0], [0.0, c, -s], [0.0, s, c]]
    return _mat3_mul(T_inv, _mat3_mul(R, T_fwd))


def _subtractive_density_mat(h_deg: float, dens: float):
    """Linearized Beer-Lambert subtractive CMY dye absorption matrix (exact row-sum == 1.0)."""
    if abs(dens) < 1e-6:
        return [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
    rad = math.radians(h_deg)
    u = [math.cos(rad), math.cos(rad - 2.0 * math.pi / 3.0), math.cos(rad + 2.0 * math.pi / 3.0)]
    return [[(1.0 if i == j else 0.0) - dens * u[j] for j in range(3)] for i in range(3)]


def eval_hd_transfer(y: float, toe_matte: float, gamma_sh: float, gamma_hi: float,
                     pivot: float, shoulder: float, mid_bias: float) -> float:
    """Evaluate C1-smooth monotonic pivoted dual-slope H&D film transfer F(y) on [0, 1] with F(0)=0, F(1)=1."""
    if y <= 0.0:
        return 0.0
    if y >= 1.0:
        return 1.0
    # 1. Midtone print exposure bias
    ym = y ** (2.0 ** (-mid_bias))
    # 2. Pivoted dual-slope H&D contrast S-curve (exact pivot -> pivot)
    if ym < pivot:
        s = pivot * ((ym / pivot) ** gamma_sh)
    else:
        s = 1.0 - (1.0 - pivot) * (((1.0 - ym) / (1.0 - pivot)) ** gamma_hi)
    # 3. True D-min matte black toe lift (positive) or deep slide shadow crush (negative)
    if toe_matte >= 0.0:
        s = s + toe_matte * (1.0 - math.exp(-s / 0.090)) * ((1.0 - s) ** 2.4)
    else:
        s = max(0.0, s - (-toe_matte) * s * ((1.0 - s) ** 2.6) * 2.8)
    # 4. Filmic Kodak 2383 / Fuji 3513 highlight shoulder compression (smooth highlight roll-off, gentle near white!)
    if abs(shoulder) > 1e-6:
        s = s - shoulder * (s ** 3.0) * ((1.0 - s) ** 1.45) * 4.8
    return max(0.0, min(1.0, s))


def fit_curve_diffs_from_st(st_pts, wclip_target: int, spec: dict, is_movie: bool):
    """Map a 129-point Sony ST baseline curve through the stock's H&D transfer into 128 non-negative int16 steps."""
    st_max = float(st_pts[128])
    # Wave 14: 1.00x full Movie parity (no Movie attenuation!) so Movie clips match Stills contrast & character!
    sc = 1.00 if is_movie else 1.00
    g_sh = 1.0 + sc * (spec["gamma_sh"] - 1.0)
    g_hi = 1.0 + sc * (spec["gamma_hi"] - 1.0)
    toe  = sc * spec["toe_matte"]
    shd  = sc * spec["shoulder"]
    bias = sc * spec["mid_bias"]
    piv  = spec["pivot"]

    raw = [0.0] * 129
    for k in range(1, 129):
        yn = min(1.0, max(0.0, float(st_pts[k]) / st_max))
        raw[k] = eval_hd_transfer(yn, toe, g_sh, g_hi, piv, shd, bias) * float(wclip_target)
    raw[128] = float(wclip_target)

    # Smooth interior knots while preserving endpoints and Sony's flat white-clip plateau
    pts = [0] * 129
    for k in range(1, 128):
        if st_pts[k] == st_pts[128]:
            pts[k] = int(wclip_target)
        else:
            v = 0.12 * raw[k - 1] + 0.76 * raw[k] + 0.12 * raw[k + 1]
            pts[k] = int(round(v))
    pts[128] = int(wclip_target)

    for k in range(1, 129):
        if pts[k] < pts[k - 1]:
            pts[k] = pts[k - 1]
        if pts[k] > wclip_target:
            pts[k] = wclip_target
    pts[128] = int(wclip_target)

    diffs = [pts[k + 1] - pts[k] for k in range(128)]
    assert pts[0] == 0 and sum(diffs) == wclip_target
    assert all(0 <= d <= 8000 for d in diffs), f"Bad curve slope: {min(diffs)}..{max(diffs)}"
    return diffs


def fit_cc1_24(st_cc1_24, spec: dict, is_movie: bool):
    """Fit 24 int16 CC1 10-bit 4-quadrant YCrCb coefficients (A0[8], dA1[8], dA2[8]) anchored on Sony ST."""
    sc = 1.00 if is_movie else 1.00
    st_a = [
        list(st_cc1_24[0:8]),
        [st_cc1_24[j] + st_cc1_24[8 + j] for j in range(8)],
        [st_cc1_24[j] + st_cc1_24[16 + j] for j in range(8)],
    ]
    dh4 = spec["cc1_dh4"]
    gm4 = spec["cc1_gmul4"]
    il_h = spec.get("cc1_illum_dh", (0, 0, 0))

    out_a = []
    for m, isc_b in enumerate((0.96, 1.00, 1.02)):
        isc = sc * isc_b
        a = [0] * 8
        for j in range(4):
            a[j] = max(-850, min(850, int(round(
                st_a[m][j] + isc * dh4[j] + sc * il_h[m] * (1.0 if j in (0, 2) else -0.5)
            ))))
        for j in range(4):
            a[4 + j] = max(175, min(820, int(round(
                st_a[m][4 + j] * (1.0 + isc * (gm4[j] - 1.0))
            ))))
        out_a.append(a)

    a0 = out_a[0]
    da1 = [out_a[1][j] - a0[j] for j in range(8)]
    da2 = [out_a[2][j] - a0[j] for j in range(8)]
    return tuple(a0 + da1 + da2)


def _ang_dist_deg(a: float, b: float) -> float:
    d = (a - b + 180.0) % 360.0 - 180.0
    return abs(d)


def fit_blk13_288(st_blk13_288, spec: dict, is_movie: bool):
    """Fit 288 int16 BLK13 coefficients via exact Q10=1024 matrix composition on 3 absolute illuminants."""
    sc = 1.00 if is_movie else 1.00
    M_dir_base = _normalize_row_sum_1(spec["dir_mat"])
    skin_lock = spec.get("skin_lock", 0.85)
    I3 = [[1.0 if i == j else 0.0 for j in range(3)] for i in range(3)]

    out = [0] * 288
    for m, isc_b in enumerate((0.95, 1.00, 1.02)):  # 3 absolute illuminants: Tungsten, Daylight, Shade
        isc = sc * isc_b
        M_dir_full = [[(1.0 - isc) * I3[i][j] + isc * M_dir_base[i][j] for j in range(3)] for i in range(3)]
        sec_c = []
        for s in range(16):
            deg = s * 22.5
            d_hue = 0.0
            d_sat = 0.0
            d_den = 0.0
            for c_deg, w_deg, h_rot, s_gain, dens in spec["hue_bands"]:
                dist = _ang_dist_deg(deg, c_deg)
                if dist < w_deg:
                    w = 0.5 * (1.0 + math.cos(math.pi * dist / w_deg))
                    d_hue += w * h_rot * isc
                    d_sat += w * (s_gain - 1.0) * isc
                    d_den += w * dens * isc

            # 123 deg Vectorscope skin-tone I-line protection (attenuates DIR coupling & subtractive darkening on skin)
            skin_dist = _ang_dist_deg(deg, 25.0)
            skin_w = 0.5 * (1.0 + math.cos(math.pi * skin_dist / 30.0)) if skin_dist < 30.0 else 0.0
            dir_blend = 1.0 - 0.65 * skin_lock * skin_w
            M_dir = [[(1.0 - dir_blend) * I3[i][j] + dir_blend * M_dir_full[i][j] for j in range(3)] for i in range(3)]
            d_den *= (1.0 - 0.78 * skin_lock * skin_w)
            if d_sat > 0.0:
                d_sat *= (1.0 - 0.55 * skin_lock * skin_w)

            T_film = _mat3_mul(
                _subtractive_density_mat(deg, max(-0.18, min(0.28, d_den))),
                _mat3_mul(_rot_hue_luma_mat(d_hue, max(0.60, min(1.38, 1.0 + d_sat))), M_dir),
            )
            base_idx = (m * 16 + s) * 6
            M_tot = _mat3_mul(T_film, _blk6_to_mat(st_blk13_288[base_idx : base_idx + 6]))
            sec_c.append([
                -1024.0 * M_tot[0][1], -1024.0 * M_tot[0][2],
                -1024.0 * M_tot[1][0], -1024.0 * M_tot[1][2],
                -1024.0 * M_tot[2][0], -1024.0 * M_tot[2][1],
            ])

        # Gentle [0.12, 0.76, 0.12] circular delta smoothing across 16 sectors prevents inter-sector mach bands
        for s in range(16):
            base_idx = (m * 16 + s) * 6
            st_c = st_blk13_288[base_idx : base_idx + 6]
            sm1, s0, sp1 = sec_c[(s - 1) % 16], sec_c[s], sec_c[(s + 1) % 16]
            st_m1 = st_blk13_288[(m * 16 + (s - 1) % 16) * 6 : (m * 16 + (s - 1) % 16) * 6 + 6]
            st_p1 = st_blk13_288[(m * 16 + (s + 1) % 16) * 6 : (m * 16 + (s + 1) % 16) * 6 + 6]
            for k in range(6):
                d_sm = 0.12 * (sm1[k] - st_m1[k]) + 0.76 * (s0[k] - st_c[k]) + 0.12 * (sp1[k] - st_p1[k])
                out[base_idx + k] = max(-470, min(610, int(round(st_c[k] + d_sm))))

    return tuple(out)


# ==============================================================================
# 1B. Exact 10-bit BIONZ XR Hardware Pipeline Colorimetric Verification (CIEDE2000)
# ==============================================================================

_COLORCHECKER_24 = [
    ("Dark Skin",     (115,  82,  68)), ("Light Skin",    (194, 150, 130)),
    ("Blue Sky",      ( 98, 122, 157)), ("Foliage",       ( 87, 108,  67)),
    ("Blue Flower",   (133, 128, 177)), ("Bluish Green",  (103, 189, 170)),
    ("Orange",        (214, 126,  44)), ("Purplish Blue", ( 80,  91, 166)),
    ("Moderate Red",  (193,  90,  99)), ("Purple",        ( 94,  60, 108)),
    ("Yellow Green",  (157, 188,  64)), ("Orange Yellow", (224, 163,  46)),
    ("Blue",          ( 56,  61, 150)), ("Green",         ( 70, 148,  73)),
    ("Red",           (175,  54,  60)), ("Yellow",        (231, 199,  31)),
    ("Magenta",       (187,  86, 149)), ("Cyan",          (  8, 133, 161)),
    ("White 9.5",     (243, 243, 242)), ("Neutral 8",     (200, 200, 200)),
    ("Neutral 6.5",   (160, 160, 160)), ("Neutral 5",     (122, 122, 121)),
    ("Neutral 3.5",   ( 85,  85,  85)), ("Black 2",       ( 52,  52,  52)),
]


def _srgb_to_lin(c: float) -> float:
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def _lin_to_srgb(c: float) -> float:
    c = max(0.0, min(1.0, c))
    return c * 12.92 if c <= 0.0031308 else 1.055 * (c ** (1.0 / 2.4)) - 0.055


def _srgb_to_lab(rgb):
    r, g, b = _srgb_to_lin(rgb[0]), _srgb_to_lin(rgb[1]), _srgb_to_lin(rgb[2])
    X = 0.4124564 * r + 0.3575761 * g + 0.1804375 * b
    Y = 0.2126729 * r + 0.7151522 * g + 0.0721750 * b
    Z = 0.0193339 * r + 0.1191920 * g + 0.9503041 * b
    def _f(t):
        return t ** (1.0 / 3.0) if t > 0.008856 else 7.787 * t + 16.0 / 116.0
    fx, fy, fz = _f(X / 0.95047), _f(Y), _f(Z / 1.08883)
    return (116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz))


def _ciede2000(lab1, lab2) -> float:
    L1, a1, b1 = lab1
    L2, a2, b2 = lab2
    C1, C2 = math.hypot(a1, b1), math.hypot(a2, b2)
    Cm = 0.5 * (C1 + C2)
    G = 0.5 * (1.0 - math.sqrt((Cm ** 7) / (Cm ** 7 + 25.0 ** 7)))
    a1p, a2p = (1.0 + G) * a1, (1.0 + G) * a2
    C1p, C2p = math.hypot(a1p, b1), math.hypot(a2p, b2)
    h1p = math.degrees(math.atan2(b1, a1p)) % 360.0 if C1p > 1e-8 else 0.0
    h2p = math.degrees(math.atan2(b2, a2p)) % 360.0 if C2p > 1e-8 else 0.0
    dLp, dCp = L2 - L1, C2p - C1p
    if C1p * C2p == 0.0:
        dhp = 0.0
    else:
        dh = h2p - h1p
        if dh > 180.0:
            dh -= 360.0
        elif dh < -180.0:
            dh += 360.0
        dhp = dh
    dHp = 2.0 * math.sqrt(C1p * C2p) * math.sin(math.radians(dhp / 2.0))
    Lmp, Cmp = 0.5 * (L1 + L2), 0.5 * (C1p + C2p)
    if C1p * C2p == 0.0:
        hmp = h1p + h2p
    elif abs(h1p - h2p) <= 180.0:
        hmp = 0.5 * (h1p + h2p)
    elif h1p + h2p < 360.0:
        hmp = 0.5 * (h1p + h2p + 360.0)
    else:
        hmp = 0.5 * (h1p + h2p - 360.0)
    T = (1.0 - 0.17 * math.cos(math.radians(hmp - 30.0)) + 0.24 * math.cos(math.radians(2.0 * hmp))
         + 0.32 * math.cos(math.radians(3.0 * hmp + 6.0)) - 0.20 * math.cos(math.radians(4.0 * hmp - 63.0)))
    dth = 30.0 * math.exp(-(((hmp - 275.0) / 25.0) ** 2))
    RC = 2.0 * math.sqrt((Cmp ** 7) / (Cmp ** 7 + 25.0 ** 7))
    SL = 1.0 + (0.015 * ((Lmp - 50.0) ** 2)) / math.sqrt(20.0 + ((Lmp - 50.0) ** 2))
    SC = 1.0 + 0.045 * Cmp
    SH = 1.0 + 0.015 * Cmp * T
    RT = -math.sin(math.radians(2.0 * dth)) * RC
    return math.sqrt((dLp / SL) ** 2 + (dCp / SC) ** 2 + (dHp / SH) ** 2 + RT * (dCp / SC) * (dHp / SH))


def _vec_hue_deg(rgb) -> float:
    r, g, b = rgb
    y = 0.2126 * r + 0.7152 * g + 0.0722 * b
    return math.degrees(math.atan2((r - y) / 1.5748, (b - y) / 1.8556)) % 360.0


def _diffs_to_pts(diffs):
    pts = [0]
    acc = 0
    for d in diffs:
        acc += int(d)
        pts.append(acc)
    return pts


def _sim_bionz_xr(rgb_srgb, st_gam_pts, gam_pts, st_cc1_24, cc1_24, st_blk_288, blk_288, illum=1):
    """Simulate exact ILCE-7CM2 BIONZ XR pipeline (BLK13 Q10 -> GamTblData -> CC1 10-bit YCrCb) relative to Stock ST."""
    lin = [_srgb_to_lin(x) for x in rgb_srgb]
    mx, mn = max(lin), min(lin)
    if mx - mn > 1e-6:
        d = mx - mn
        if mx == lin[0]:
            h = 60.0 * (((lin[1] - lin[2]) / d) % 6.0)
        elif mx == lin[1]:
            h = 60.0 * (((lin[2] - lin[0]) / d) + 2.0)
        else:
            h = 60.0 * (((lin[0] - lin[1]) / d) + 4.0)
        pos = (h % 360.0) / 22.5
        s0 = int(pos) % 16
        s1 = (s0 + 1) % 16
        frac = pos - int(pos)
        base = illum * 96
        M0 = _mat3_mul(_blk6_to_mat(blk_288[base + s0 * 6 : base + s0 * 6 + 6]),
                       _mat3_inv(_blk6_to_mat(st_blk_288[base + s0 * 6 : base + s0 * 6 + 6])))
        M1 = _mat3_mul(_blk6_to_mat(blk_288[base + s1 * 6 : base + s1 * 6 + 6]),
                       _mat3_inv(_blk6_to_mat(st_blk_288[base + s1 * 6 : base + s1 * 6 + 6])))
        M = [[(1.0 - frac) * M0[i][j] + frac * M1[i][j] for j in range(3)] for i in range(3)]
        lin = [max(0.0, sum(M[i][j] * lin[j] for j in range(3))) for i in range(3)]

    st_max, gx_max = float(st_gam_pts[128]), float(gam_pts[128])
    def _apply_gam(v_lin):
        ys = _lin_to_srgb(v_lin)
        target = ys * st_max
        lo_k = 127
        for k in range(128):
            if st_gam_pts[k + 1] >= target:
                lo_k = k
                break
        dd = st_gam_pts[lo_k + 1] - st_gam_pts[lo_k]
        t = max(0.0, min(1.0, (target - st_gam_pts[lo_k]) / dd)) if dd > 0 else 0.0
        return (gam_pts[lo_k] + t * (gam_pts[lo_k + 1] - gam_pts[lo_k])) / gx_max

    r, g, b = [_apply_gam(x) for x in lin]

    def _cc1_quad(a24, cr, cb):
        a = list(a24[0:8]) if illum == 0 else [a24[j] + a24[illum * 8 + j] for j in range(8)]
        g_cr = (a[4] if cr >= 0.0 else a[6]) / 256.0
        g_cb = (a[5] if cb >= 0.0 else a[7]) / 256.0
        h_cb2cr = (a[0] if cr >= 0.0 else a[2]) / 1024.0
        h_cr2cb = (a[1] if cb >= 0.0 else a[3]) / 1024.0
        return (g_cr, g_cb * h_cb2cr, g_cr * h_cr2cb, g_cb)

    y = 0.2126 * r + 0.7152 * g + 0.0722 * b
    cr, cb = (r - y) / 1.5748, (b - y) / 1.8556
    if abs(cr) > 1e-6 or abs(cb) > 1e-6:
        m00, m01, m10, m11 = _cc1_quad(st_cc1_24, cr, cb)
        det = m00 * m11 - m01 * m10
        cr0 = (m11 * cr - m01 * cb) / det
        cb0 = (-m10 * cr + m00 * cb) / det
        n00, n01, n10, n11 = _cc1_quad(cc1_24, cr0, cb0)
        cr = n00 * cr0 + n01 * cb0
        cb = n10 * cr0 + n11 * cb0
    ro = y + 1.5748 * cr
    bo = y + 1.8556 * cb
    go = (y - 0.2126 * ro - 0.0722 * bo) / 0.7152
    return (max(0.0, min(1.0, ro)), max(0.0, min(1.0, go)), max(0.0, min(1.0, bo))), (max(ro, go, bo) >= 0.999)


def verify_and_report_colorimetry(st_pts_p05, st_pts_p6, st_pts_m6, st_cc1_p, st_cc1_m, st_blk13_p, st_blk13_m, roll_gam, roll_cc1, roll_blk13):
    """Print full Photo & Movie ColorChecker 24 + Neutral/Low-Sat CIEDE2000 verification tables & assert quality gates."""
    # Map slot -> (gam_p05_idx, gam_p6_idx, gam_m6_idx, bank_p_idx, bank_m_idx)
    slot_map = {
        "VV2": (2, 3, 9,  6, 7),
        "FL":  (0, 1, 8,  0, 1),
        "FL2": (12, 13, 14, 8, 9),
        "FL3": (15, 16, 17, 10, 11),
        "IN":  (4, 5, 10, 2, 3),
        "SH":  (6, 7, 11, 4, 5),
    }
    # Synthetic indoor low-saturation scene patches (sat ~ 10-16/255, matching real desk/indoor clips C4055..C4065)
    lowsat_patches = [
        ("DarkGray",  ( 52,  52,  52)), ("MidGray",   (122, 122, 122)), ("LightGray", (196, 196, 196)),
        ("WarmWood",  (132, 122, 112)), ("CoolDesk",  (112, 122, 128)), ("MutedLeaf", (114, 126, 112)),
    ]
    skin_h0 = _vec_hue_deg(tuple(x / 255.0 for x in _COLORCHECKER_24[1][1]))
    print("\n=== BIONZ XR COLORIMETRIC VERIFICATION (Photo & Movie ColorChecker 24 + Neutral/Low-Sat, Daylight) ===")
    print(f"{'Stock':15s} {'Slot':4s} {'P_dE':>5s} {'M_dE':>5s} {'Skin':>5s} {'SkdH':>5s} {'Red':>5s} "
          f"{'Fol':>5s} {'Sky':>5s} {'ToeL':>5s} {'MidL':>5s} {'HiL':>5s} {'GryC':>4s} {'Clip':>4s}")

    outs_by_name = {}
    m_outs_by_name = {}
    ls_by_name = {}
    metrics = {}
    all_order = ROLL_A_ORDER + ROLL_B_ORDER
    for r_idx, roll_names in enumerate((ROLL_A_ORDER, ROLL_B_ORDER)):
        for nm in roll_names:
            slot = FILM_SPECS[nm]["slot"]
            g05_i, g6_i, gm6_i, bkp_i, bkm_i = slot_map[slot]
            gpts  = _diffs_to_pts(roll_gam[r_idx][g05_i])
            gpts6 = _diffs_to_pts(roll_gam[r_idx][g6_i])
            gptsm = _diffs_to_pts(roll_gam[r_idx][gm6_i])
            c24p  = roll_cc1[r_idx][bkp_i]
            b288p = roll_blk13[r_idx][bkp_i]
            c24m  = roll_cc1[r_idx][bkm_i]
            b288m = roll_blk13[r_idx][bkm_i]

            res  = [_sim_bionz_xr(tuple(x / 255.0 for x in rgb8), st_pts_p05, gpts, st_cc1_p, c24p, st_blk13_p, b288p, illum=1)
                    for _, rgb8 in _COLORCHECKER_24]
            mres = [_sim_bionz_xr(tuple(x / 255.0 for x in rgb8), st_pts_m6, gptsm, st_cc1_m, c24m, st_blk13_m, b288m, illum=1)
                    for _, rgb8 in _COLORCHECKER_24]
            lsres = [_sim_bionz_xr(tuple(x / 255.0 for x in rgb8), st_pts_m6, gptsm, st_cc1_m, c24m, st_blk13_m, b288m, illum=1)[0]
                     for _, rgb8 in lowsat_patches]
            outs = [x[0] for x in res]
            mouts = [x[0] for x in mres]
            hicl = sum(1 for x in res[:18] if x[1]) + sum(1 for x in mres[:18] if x[1])
            outs_by_name[nm] = outs
            m_outs_by_name[nm] = mouts
            ls_by_name[nm] = lsres

            des = [_ciede2000(_srgb_to_lab(tuple(x / 255.0 for x in rgb8)), _srgb_to_lab(o))
                   for (_, rgb8), o in zip(_COLORCHECKER_24[:18], outs[:18])]
            mdes = [_ciede2000(_srgb_to_lab(tuple(x / 255.0 for x in rgb8)), _srgb_to_lab(o))
                    for (_, rgb8), o in zip(_COLORCHECKER_24[:18], mouts[:18])]
            mean_de = sum(des) / len(des)
            m_mean_de = sum(mdes) / len(mdes)
            gray_c = max(
                math.hypot(
                    _srgb_to_lab(_sim_bionz_xr((v, v, v), st_pts_p05, gpts, st_cc1_p, c24p, st_blk13_p, b288p, illum=il)[0])[1],
                    _srgb_to_lab(_sim_bionz_xr((v, v, v), st_pts_p05, gpts, st_cc1_p, c24p, st_blk13_p, b288p, illum=il)[0])[2],
                )
                for il in (0, 1, 2) for v in (0.15, 0.35, 0.55, 0.75, 0.90)
            )
            toe_dl = _srgb_to_lab(outs[23])[0] - _srgb_to_lab(tuple(x / 255.0 for x in _COLORCHECKER_24[23][1]))[0]
            mid_dl = _srgb_to_lab(outs[21])[0] - _srgb_to_lab(tuple(x / 255.0 for x in _COLORCHECKER_24[21][1]))[0]
            hi_dl  = _srgb_to_lab(outs[19])[0] - _srgb_to_lab(tuple(x / 255.0 for x in _COLORCHECKER_24[19][1]))[0]
            sk_dh  = ((_vec_hue_deg(outs[1]) - skin_h0 + 180.0) % 360.0) - 180.0
            dual_d = abs(gpts[32] - gpts6[16])
            blk_rm = math.sqrt(sum((b288p[96 + k] - st_blk13_p[96 + k]) ** 2 for k in range(96)) / 96.0)

            print(f"{nm:15s} {slot:4s} {mean_de:5.1f} {m_mean_de:5.1f} {des[1]:5.1f} {sk_dh:+5.1f} {des[14]:5.1f} "
                  f"{des[3]:5.1f} {des[2]:5.1f} {toe_dl:+5.1f} {mid_dl:+5.1f} {hi_dl:+5.1f} {gray_c:4.2f} {hicl:4d}")

            # Hard colorimetric & artifact-free quality gates
            assert 6.0 <= mean_de <= 24.0, f"{nm}: Photo mean_dE2000={mean_de:.2f} outside [6.0..24.0]"
            assert 6.0 <= m_mean_de <= 24.0, f"{nm}: Movie mean_dE2000={m_mean_de:.2f} outside [6.0..24.0]"
            assert gray_c < 0.01, f"{nm}: neutral gray drift C*={gray_c:.4f} >= 0.01"
            assert hicl == 0, f"{nm}: {hicl} highlight-clipped ColorChecker patches"
            assert abs(sk_dh) <= 6.5, f"{nm}: skin I-line hue drift {sk_dh:+.1f} deg > 6.5 deg"
            assert dual_d <= 2200, f"{nm}: dual-domain exposure mismatch {dual_d} > 2200"

            metrics[nm] = {
                "slot": slot, "photo_mean_dE2000": round(mean_de, 2), "movie_mean_dE2000": round(m_mean_de, 2),
                "skin_dE": round(des[1], 1), "skin_dHue_deg": round(sk_dh, 1),
                "red_dE": round(des[14], 1), "foliage_dE": round(des[3], 1), "sky_dE": round(des[2], 1),
                "toe_dL": round(toe_dl, 1), "mid_dL": round(mid_dl, 1), "hi_dL": round(hi_dl, 1),
                "gray_C_max": round(gray_c, 3), "hi_clip": hicl, "blk13_rms": round(blk_rm, 1),
            }

    print("--- Same-Slot Roll A vs Roll B Pairwise dE2000 (Photo CC24 / Movie CC24 / Neutral+LowSat Indoor) ---")
    slot_pairs = {}
    for a, b in zip(ROLL_A_ORDER, ROLL_B_ORDER):
        pdes = [_ciede2000(_srgb_to_lab(x), _srgb_to_lab(y)) for x, y in zip(outs_by_name[a][:18], outs_by_name[b][:18])]
        mdes = [_ciede2000(_srgb_to_lab(x), _srgb_to_lab(y)) for x, y in zip(m_outs_by_name[a][:18], m_outs_by_name[b][:18])]
        lsdes = [_ciede2000(_srgb_to_lab(x), _srgb_to_lab(y)) for x, y in zip(ls_by_name[a], ls_by_name[b])]
        m_de, mx_de = sum(pdes) / len(pdes), max(pdes)
        mm_de = sum(mdes) / len(mdes)
        ls_de = sum(lsdes) / len(lsdes)
        sl = FILM_SPECS[a]["slot"]
        print(f"  {sl:3s}: {a:15s} vs {b:15s} -> Photo={m_de:5.2f} (max {mx_de:5.1f})  Movie={mm_de:5.2f}  Neutral/LowSat={ls_de:5.2f}")
        assert m_de >= 8.0 and mm_de >= 8.0, f"Same-slot pair {a} vs {b} too close: P={m_de:.2f} M={mm_de:.2f}"
        assert ls_de >= 5.0, f"Same-slot neutral/low-sat pair {a} vs {b} too close: {ls_de:.2f} dE"
        slot_pairs[sl] = {
            "roll_a": a, "roll_b": b,
            "photo_mean_dE2000": round(m_de, 2), "photo_max_dE2000": round(mx_de, 2),
            "movie_mean_dE2000": round(mm_de, 2), "neutral_lowsat_dE2000": round(ls_de, 2),
        }

    min_pair = (999.0, "", "")
    for i in range(len(all_order)):
        for j in range(i + 1, len(all_order)):
            a, b = all_order[i], all_order[j]
            pdes = [_ciede2000(_srgb_to_lab(x), _srgb_to_lab(y)) for x, y in zip(outs_by_name[a][:18], outs_by_name[b][:18])]
            m_de = sum(pdes) / len(pdes)
            if m_de < min_pair[0]:
                min_pair = (m_de, a, b)
    print(f"Min pairwise dE2000 across all 66 stock pairs: {min_pair[0]:.2f} ({min_pair[1]} vs {min_pair[2]}) — PASS!\n")
    assert min_pair[0] >= 5.5, f"Pair {min_pair[1]} vs {min_pair[2]} too close: {min_pair[0]:.2f} dE"
    return {"stocks": metrics, "same_slot_pairs": slot_pairs, "min_pair_66": {"dE2000": round(min_pair[0], 2), "a": min_pair[1], "b": min_pair[2]}}


def build_presets_header(presets_h: Path):
    # 0. Verify all 12 regional Ver. 2.01 BK4 PP files have 100% bit-identical CC1 & BLK13!
    pp_files = sorted(PP_DIR.glob("*.bin"))
    assert len(pp_files) == 12, f"Expected 12 regional PP files, got {len(pp_files)}"
    cc1_stock   = extract_bk4_02a4(PP0_P.read_bytes(), 1)
    blk13_stock = extract_bk4_02a4(PP0_P.read_bytes(), 0x0D)
    assert len(cc1_stock) == 0x2000 and len(blk13_stock) == 0x7000
    for pf in pp_files:
        pb = pf.read_bytes()
        assert extract_bk4_02a4(pb, 1) == cc1_stock, f"CC1 regional diff in {pf.name}"
        assert extract_bk4_02a4(pb, 0x0D) == blk13_stock, f"BLK13 regional diff in {pf.name}"

    # 1. Verify Ver. 2.01 ELF prologues & dynsym offsets
    assert libsencore.dynsym_va("_Z9dmm_allocjPj") == LIBSC_ALLOC
    assert libsencore.dynsym_va("_Z8dmm_freej") == LIBSC_FREE
    assert libsencore.dynsym_va("_Z20sen_control_cache_cpimj") == LIBSC_CCACHE
    assert libsencore.dynsym_va("sen_dma_transfer") == LIBSC_XFER
    assert libsencore.loads[0][3] == 0 and libsencore.loads[0][5] >= LIBSC_MIN_RX

    g_inst       = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext     = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_rec_status = struct.unpack("<5I", appfw.at(APPFW_REC_STATUS_FN, 20))
    assert g_rec_status[4] == 0xD65F03C0  # ret
    g_cl_val_fn  = struct.unpack("<5I", appfw.at(APPFW_CL_VAL_FN, 20))
    g_cl_shad_fn = struct.unpack("<5I", appfw.at(APPFW_CL_SHAD_FN, 20))
    assert g_cl_val_fn[4] == 0xD65F03C0 and g_cl_shad_fn[4] == 0xD65F03C0  # ret
    g_prop_n1    = struct.unpack("<8I", appfw.at(APPFW_PROP_NOTIFY1, 32))
    g_prop_n2    = struct.unpack("<2I", appfw.at(APPFW_PROP_NOTIFY2, 8))
    g_prop_flush = struct.unpack("<8I", appfw.at(APPFW_PROP_FLUSH_FN, 32))
    g_ipc_seq    = struct.unpack("<8I", appfw.at(APPFW_IPC_SEQ_FN, 32))
    g_pid_402f   = struct.unpack("<8I", appfw.at(APPFW_PID_402F, 32))
    g_pid_40f3   = struct.unpack("<8I", appfw.at(APPFW_PID_40F3, 32))
    g_cl_ctr_fn  = struct.unpack("<5I", appfw.at(APPFW_CL_CTR_TBL_FN, 20))
    assert g_cl_ctr_fn[4] == 0xD65F03C0
    g_draw_sb    = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))
    assert appfw.relative[APPFW_DRAW_STATE_B_GOT] == APPFW_DRAW_STATE_B_OFF
    g_log_movie  = struct.unpack("<5I", appfw.at(APPFW_LOG_MOVIE_FN, 20))
    g_log_still  = struct.unpack("<5I", appfw.at(APPFW_LOG_STILL_FN, 20))
    g_cl_base_fn = struct.unpack("<5I", appfw.at(APPFW_CL_BASE_TBL_FN, 20))
    assert g_log_movie[4] == 0xD65F03C0 and g_log_still[4] == 0xD65F03C0 and g_cl_base_fn[4] == 0xD65F03C0
    g_sc_alloc   = struct.unpack("<8I", libsencore.at(LIBSC_ALLOC, 32))
    g_sc_free    = struct.unpack("<8I", libsencore.at(LIBSC_FREE, 32))
    g_sc_ccache  = struct.unpack("<8I", libsencore.at(LIBSC_CCACHE, 32))
    g_sc_xfer    = struct.unpack("<8I", libsencore.at(LIBSC_XFER, 32))

    fl23_gate_stock = appfw.u32(APPFW_FL23_GATE_OFF)
    assert fl23_gate_stock == 0x17FFFFF1, hex(fl23_gate_stock)

    # 2. Extract exact stock Ver. 2.01 ISP tables & ST neutral baselines
    hdr_204 = bytes([0, 0, 1, 2, 3, 4, 5, 4, 3, 4, 4, 3]) + b"\x00" * 8
    stock_gam_ex = []
    for k in range(12):
        va = 0x00E07A10 + k * 0x240
        rec = cpapp[va - CP_BASE : va - CP_BASE + 0x240]
        pts = struct.unpack_from("<129I", rec, 0)
        assert pts[0] == 0
        diffs = tuple(int(pts[i + 1]) - int(pts[i]) for i in range(128))
        assert all(-32768 <= d <= 32767 for d in diffs)
        assert rec[0x204:0x218] == hdr_204
        assert struct.unpack_from("<I", rec, 0x220)[0] == max(pts)
        assert rec[0x224:0x23C] == b"\x00" * 24
        assert struct.unpack_from("<I", rec, 0x23C)[0] == 2
        stock_gam_ex.append(diffs)

    assert cpapp[0x01108D98 - CP_BASE : 0x01108DD0 - CP_BASE] == b"\x00" * 56
    assert cpapp[0x01108EB0 - CP_BASE : 0x01108EE8 - CP_BASE] == b"\x00" * 56
    # Read-only sanity check: stock Movie GamDir[41..44] @ 0x01109188 has slots 0..5 == NULL (HasIsoGam==0)
    # and slot 6 == 0x00e08c10..0x00e092d0 (already covered in Region 1; 0x01109188 is intentionally untouched!).
    for idx_m, exp_m6 in enumerate((0x00E08C10, 0x00E08E50, 0x00E09090, 0x00E092D0)):
        va_m = 0x01109188 + idx_m * 28
        assert struct.unpack_from("<7I", cpapp, va_m - CP_BASE) == (0, 0, 0, 0, 0, 0, exp_m6)
    assert struct.unpack_from("<4I", cpapp, 0x00E025B0 - CP_BASE) == (5, 15, 6, 16)  # PROCOLOR_MODE[6..7] already (5,15) & (6,16)!
    assert cc1_stock[0x1203:0x1205] == b"\x00\x00" and cc1_stock[0x1218:0x121A] == b"\x00\x00"
    assert blk13_stock[0x0199:0x019B] == b"\x00\x00" and blk13_stock[0x01AE:0x01B0] == b"\x00\x00"
    assert cc1_stock[0x1250 + 22 * 64 : 0x1250 + 26 * 64] == b"\x00" * 256
    assert blk13_stock[0x01E0 + 22 * 0x300 : 0x01E0 + 26 * 0x300] == b"\x00" * 3072
    blk13_cave_off = FL23_GAM_CAVE - 0x017960B0
    assert (FL23_GAM_CAVE & 63) == 0 and blk13_stock[blk13_cave_off : blk13_cave_off + 3456] == b"\x00" * 3456

    stock_cc1_8_15 = []
    for b in range(8, 16):
        raw = cc1_stock[0x1250 + b * 64 : 0x1250 + (b + 1) * 64]
        assert raw[48:64] == b"\x00" * 16
        stock_cc1_8_15.append(struct.unpack_from("<24h", raw, 0))

    stock_blk13_8_15 = []
    for b in range(8, 16):
        raw = blk13_stock[0x01E0 + b * 0x300 : 0x01E0 + (b + 1) * 0x300]
        assert raw[576:768] == b"\x00" * 192
        stock_blk13_8_15.append(struct.unpack_from("<288h", raw, 0))

    # Neutral ST reference baselines for clean-room colorimetric fitting
    st_pts_p05 = struct.unpack_from("<129I", cpapp, 0x00E026D0 - CP_BASE)
    st_pts_p6  = struct.unpack_from("<129I", cpapp, 0x00E02910 - CP_BASE)
    st_pts_m6  = struct.unpack_from("<129I", cpapp, 0x00E038D0 - CP_BASE)
    st_cc1_p   = struct.unpack_from("<24h", cc1_stock, 0x1250 + 0 * 64)
    st_cc1_m   = struct.unpack_from("<24h", cc1_stock, 0x1250 + 6 * 64)
    st_blk13_p = struct.unpack_from("<288h", blk13_stock, 0x01E0 + 0 * 0x300)
    st_blk13_m = struct.unpack_from("<288h", blk13_stock, 0x01E0 + 6 * 0x300)

    # 3. Fit Roll A (Fuji/Ricoh 6) & Roll B (Kodak/Cine 6) across slots (VV2, FL, FL2, FL3, IN, SH)
    roll_gam   = []
    roll_cc1   = []
    roll_blk13 = []

    for roll_names in (ROLL_A_ORDER, ROLL_B_ORDER):
        by_slot = {FILM_SPECS[nm]["slot"]: FILM_SPECS[nm] for nm in roll_names}
        assert set(by_slot.keys()) == {"VV2", "FL", "FL2", "FL3", "IN", "SH"}

        # GamTblData 18-curve hardware order matching regions 1, 2, 3:
        #   [0..5]   = FL_p05, FL_p6, VV2_p05, VV2_p6, IN_p05, IN_p6
        #   [6..11]  = SH_p05, SH_p6, FL_m6, VV2_m6, IN_m6, SH_m6
        #   [12..17] = FL2_p05, FL2_p6, FL2_m6, FL3_p05, FL3_p6, FL3_m6
        g18 = [
            fit_curve_diffs_from_st(st_pts_p05, 130944, by_slot["FL"],  False),
            fit_curve_diffs_from_st(st_pts_p6,  131002, by_slot["FL"],  False),
            fit_curve_diffs_from_st(st_pts_p05, 130944, by_slot["VV2"], False),
            fit_curve_diffs_from_st(st_pts_p6,  131002, by_slot["VV2"], False),
            fit_curve_diffs_from_st(st_pts_p05, 130944, by_slot["IN"],  False),
            fit_curve_diffs_from_st(st_pts_p6,  131002, by_slot["IN"],  False),
            fit_curve_diffs_from_st(st_pts_p05, 130944, by_slot["SH"],  False),
            fit_curve_diffs_from_st(st_pts_p6,  131002, by_slot["SH"],  False),
            fit_curve_diffs_from_st(st_pts_m6,  122806, by_slot["FL"],  True),
            fit_curve_diffs_from_st(st_pts_m6,  122806, by_slot["VV2"], True),
            fit_curve_diffs_from_st(st_pts_m6,  122806, by_slot["IN"],  True),
            fit_curve_diffs_from_st(st_pts_m6,  122806, by_slot["SH"],  True),
            fit_curve_diffs_from_st(st_pts_p05, 130944, by_slot["FL2"], False),
            fit_curve_diffs_from_st(st_pts_p6,  131002, by_slot["FL2"], False),
            fit_curve_diffs_from_st(st_pts_m6,  122806, by_slot["FL2"], True),
            fit_curve_diffs_from_st(st_pts_p05, 130944, by_slot["FL3"], False),
            fit_curve_diffs_from_st(st_pts_p6,  131002, by_slot["FL3"], False),
            fit_curve_diffs_from_st(st_pts_m6,  122806, by_slot["FL3"], True),
        ]
        roll_gam.append(g18)

        # CC1 & BLK13 12-bank hardware order matching banks 8..15 then 22..25:
        #   [0..1]=FL_p/m, [2..3]=IN_p/m, [4..5]=SH_p/m, [6..7]=VV2_p/m, [8..9]=FL2_p/m, [10..11]=FL3_p/m
        bank_slots = ["FL", "IN", "SH", "VV2", "FL2", "FL3"]
        c12, b12 = [], []
        for sl in bank_slots:
            c12.append(fit_cc1_24(st_cc1_p, by_slot[sl], False))
            c12.append(fit_cc1_24(st_cc1_m, by_slot[sl], True))
            b12.append(fit_blk13_288(st_blk13_p, by_slot[sl], False))
            b12.append(fit_blk13_288(st_blk13_m, by_slot[sl], True))
        roll_cc1.append(c12)
        roll_blk13.append(b12)

    # 3B. Run exact 10-bit BIONZ XR colorimetric simulation (Photo + Movie + Neutral/Low-Sat) & assert quality gates
    color_report = verify_and_report_colorimetry(
        st_pts_p05, st_pts_p6, st_pts_m6, st_cc1_p, st_cc1_m, st_blk13_p, st_blk13_m, roll_gam, roll_cc1, roll_blk13
    )

    # 4. Fixed Film Roll menu labels & dynamic Creative Look row[4..9] labels (< 16 ASCII chars each!)
    fixed_labels = [
        (LEAF_VA + 0x00,        LEAF_VA + 0x0C,        appfw.u32(LEAF_VA + 0x00),        appfw.u32(LEAF_VA + 0x0C),        "Film Roll (CL)", "Creative Rolls"),
        (ROW_VAS[1534] + 0x08,  ROW_VAS[1534] + 0x10,  appfw.u32(ROW_VAS[1534] + 0x08),  appfw.u32(ROW_VAS[1534] + 0x10),  "Off",            "Sony Ver.2.01"),
        (ROW_VAS[1535] + 0x08,  ROW_VAS[1535] + 0x10,  appfw.u32(ROW_VAS[1535] + 0x08),  appfw.u32(ROW_VAS[1535] + 0x10),  "Fuji/Ricoh (6)", "Roll A: 6 Film"),
        (ROW_VAS[1536] + 0x08,  ROW_VAS[1536] + 0x10,  appfw.u32(ROW_VAS[1536] + 0x08),  appfw.u32(ROW_VAS[1536] + 0x10),  "Kodak/Cine (6)", "Roll B: 6 Film"),
    ]
    for va_a, va_b, ea, eb, ta, tb in fixed_labels:
        assert len(ta) < 16 and len(tb) < 16 and ta.isascii() and tb.isascii()
        assert (ea >> 24) == 2 and (eb >> 24) == 2

    stock_cl_ui = [
        ("VV2(Vivid 2)",    "Sony Vivid 2"),
        ("FL(Film)",        "Sony Film"),
        ("FL2(Film 2)",     "Sony Film 2"),
        ("FL3(Film 3)",     "Sony Film 3"),
        ("IN(Instant)",     "Sony Instant"),
        ("SH(Soft High)",   "Sony Soft High"),
    ]
    cl_labels = []
    for idx, rva in enumerate(CL_ROW_VAS):
        et = appfw.u32(rva + 0x08)
        eh = appfw.u32(rva + 0x10)
        assert (et >> 24) == 2 and (eh >> 24) == 2
        sa = FILM_SPECS[ROLL_A_ORDER[idx]]
        sb = FILM_SPECS[ROLL_B_ORDER[idx]]
        txts = (stock_cl_ui[idx][0], sa["ui_txt"], sb["ui_txt"])
        hlps = (stock_cl_ui[idx][1], sa["ui_hlp"], sb["ui_hlp"])
        for s in txts + hlps:
            assert len(s) < 16 and s.isascii(), f"Label >=16 chars: {s!r}"
        cl_labels.append((rva + 0x08, rva + 0x10, et, eh, txts, hlps))

    # 5. Emit film_rolls_presets.h
    lines = [
        f"/* Auto-generated by build_film_rolls_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        "#ifndef FILM_ROLLS_PRESETS_H",
        "#define FILM_ROLLS_PRESETS_H",
        "",
        f"#define FILM_MAGIC              0x{MAGIC:08x}u",
        f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_SYSTEM_MODE       0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF       0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_REC_STATUS_FN     0x{APPFW_REC_STATUS_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF    0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define APPFW_CL_INH_OFF        0x{APPFW_CL_INH_OFF:x}UL",
        f"#define APPFW_CL_VAL_FN         0x{APPFW_CL_VAL_FN:x}UL",
        f"#define APPFW_CL_VAL_OFF        0x{APPFW_CL_VAL_OFF:x}UL",
        f"#define APPFW_CL_SHAD_FN        0x{APPFW_CL_SHAD_FN:x}UL",
        f"#define APPFW_CL_SHAD_OFF       0x{APPFW_CL_SHAD_OFF:x}UL",
        f"#define APPFW_PROP_NOTIFY1      0x{APPFW_PROP_NOTIFY1:x}UL",
        f"#define APPFW_PROP_NOTIFY2      0x{APPFW_PROP_NOTIFY2:x}UL",
        f"#define APPFW_PROP_OBSMAP       0x{APPFW_PROP_OBSMAP:x}UL",
        f"#define APPFW_PROP_READY1       0x{APPFW_PROP_READY1:x}UL",
        f"#define APPFW_PROP_READY2       0x{APPFW_PROP_READY2:x}UL",
        f"#define APPFW_PROP_BUCKETS      0x{APPFW_PROP_BUCKETS:x}UL",
        f"#define APPFW_SCRMGR_PTR        0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN   0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT  0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF  0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_PID_402F          0x{APPFW_PID_402F:x}UL",
        f"#define APPFW_PID_40F3          0x{APPFW_PID_40F3:x}UL",
        f"#define APPFW_IPC_SEQ_FN        0x{APPFW_IPC_SEQ_FN:x}UL",
        f"#define APPFW_PROP_FLUSH_FN     0x{APPFW_PROP_FLUSH_FN:x}UL",
        f"#define APPFW_CL_CTR_TBL_FN     0x{APPFW_CL_CTR_TBL_FN:x}UL",
        f"#define APPFW_CL_CTR_TBL_OFF    0x{APPFW_CL_CTR_TBL_OFF:x}UL",
        f"#define APPFW_LOG_MOVIE_FN      0x{APPFW_LOG_MOVIE_FN:x}UL",
        f"#define APPFW_LOG_MOVIE_OFF     0x{APPFW_LOG_MOVIE_OFF:x}UL",
        f"#define APPFW_LOG_STILL_FN      0x{APPFW_LOG_STILL_FN:x}UL",
        f"#define APPFW_LOG_STILL_OFF     0x{APPFW_LOG_STILL_OFF:x}UL",
        f"#define APPFW_CL_BASE_TBL_FN    0x{APPFW_CL_BASE_TBL_FN:x}UL",
        f"#define APPFW_CL_BASE_TBL_OFF   0x{APPFW_CL_BASE_TBL_OFF:x}UL",
        f"#define APPFW_FL23_GATE_OFF     0x{APPFW_FL23_GATE_OFF:x}UL",
        f"#define APPFW_FL23_GATE_STOCK   0x{fl23_gate_stock:08x}u",
        f"#define APPFW_FL23_GATE_ACTIVE  0x{APPFW_FL23_GATE_ACT:08x}u",
        f"#define FL23_GAM_CAVE_CP        0x{FL23_GAM_CAVE:08x}u",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBSC_ALLOC             0x{LIBSC_ALLOC:08x}UL",
        f"#define LIBSC_FREE              0x{LIBSC_FREE:08x}UL",
        f"#define LIBSC_CCACHE            0x{LIBSC_CCACHE:08x}UL",
        f"#define LIBSC_XFER              0x{LIBSC_XFER:08x}UL",
        f"#define LIBSC_MIN_RX            0x{LIBSC_MIN_RX:08x}UL",
        "#define FILM_NCHOICES           3u",
        f"#define FILM_NFIXED_LABELS      {len(fixed_labels)}u",
        f"#define FILM_NCL_LABELS         {len(cl_labels)}u",
        f"#define FILM_NREGIONS           {len(CP_REGIONS)}u",
        "",
        f"static const u32 FILM_ALIASES[3]    = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_INST[7]          = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]        = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_REC_STATUS[5]    = {{ {fmt_u32(g_rec_status)} }};",
        f"static const u32 G_CL_VAL_FN[5]     = {{ {fmt_u32(g_cl_val_fn)} }};",
        f"static const u32 G_CL_SHAD_FN[5]    = {{ {fmt_u32(g_cl_shad_fn)} }};",
        f"static const u32 G_PROP_NOTIFY1[8]  = {{ {fmt_u32(g_prop_n1)} }};",
        f"static const u32 G_PROP_NOTIFY2[2]  = {{ {fmt_u32(g_prop_n2)} }};",
        f"static const u32 G_PROP_FLUSH[8]    = {{ {fmt_u32(g_prop_flush)} }};",
        f"static const u32 G_IPC_SEQ[8]       = {{ {fmt_u32(g_ipc_seq)} }};",
        f"static const u32 G_PID_402F[8]      = {{ {fmt_u32(g_pid_402f)} }};",
        f"static const u32 G_PID_40F3[8]      = {{ {fmt_u32(g_pid_40f3)} }};",
        f"static const u32 G_CL_CTR_FN[5]     = {{ {fmt_u32(g_cl_ctr_fn)} }};",
        f"static const u32 G_DRAW_STATE_B[7]  = {{ {fmt_u32(g_draw_sb)} }};",
        f"static const u32 G_LOG_MOVIE_FN[5]  = {{ {fmt_u32(g_log_movie)} }};",
        f"static const u32 G_LOG_STILL_FN[5]  = {{ {fmt_u32(g_log_still)} }};",
        f"static const u32 G_CL_BASE_FN[5]    = {{ {fmt_u32(g_cl_base_fn)} }};",
        f"static const u32 G_SC_ALLOC[8]      = {{ {fmt_u32(g_sc_alloc)} }};",
        f"static const u32 G_SC_FREE[8]       = {{ {fmt_u32(g_sc_free)} }};",
        f"static const u32 G_SC_CCACHE[8]     = {{ {fmt_u32(g_sc_ccache)} }};",
        f"static const u32 G_SC_XFER[8]       = {{ {fmt_u32(g_sc_xfer)} }};",
        "",
        "static const struct film_region_desc FILM_REGIONS[FILM_NREGIONS] = {",
    ]
    for cpa, blen in CP_REGIONS:
        lines.append(f"    {{ 0x{cpa:08x}u, {blen:4d}u }},")
    lines.append("};\n")

    lines.append("static const struct film_fixed_label FILM_FIXED_LABELS[FILM_NFIXED_LABELS] = {")
    for va_a, va_b, ea, eb, ta, tb in fixed_labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{ta}", "{tb}" }},')
    lines.append("};\n")

    lines.append("static const struct film_cl_label FILM_CL_LABELS[FILM_NCL_LABELS] = {")
    for vt, vh, et, eh, txts, hlps in cl_labels:
        t_str = ", ".join(f'"{s}"' for s in txts)
        h_str = ", ".join(f'"{s}"' for s in hlps)
        lines.append(f"    {{ 0x{vt:x}u, 0x{vh:x}u, 0x{et:08x}u, 0x{eh:08x}u, {{ {t_str} }}, {{ {h_str} }} }},")
    lines.append("};\n")

    # Stock GamTblData (12 x 128 s16)
    lines.append("static const s16 FILM_STOCK_GAM_EX[12][128] = {")
    for k, diffs in enumerate(stock_gam_ex):
        lines.append(f"    {{ /* stock gam rec {k} */\n{fmt_s16_rows(diffs)}\n    }},")
    lines.append("};\n")

    # Roll A & Roll B GamTblData (2 x 18 x 128 s16)
    lines.append("static const s16 FILM_ROLL_GAM[2][18][128] = {")
    for r_idx, g18 in enumerate(roll_gam):
        lines.append(f"    {{ /* Roll {'A (Fuji/Ricoh 6)' if r_idx == 0 else 'B (Kodak/Cine 6)'} */")
        for c_idx, diffs in enumerate(g18):
            lines.append(f"        {{ /* curve {c_idx} */\n{fmt_s16_rows(diffs)}\n        }},")
        lines.append("    },")
    lines.append("};\n")

    # Stock CC1 banks 8..15 (8 x 24 s16)
    lines.append("static const s16 FILM_STOCK_CC1_8_15[8][24] = {")
    for b_idx, c24 in enumerate(stock_cc1_8_15):
        lines.append(f"    {{ /* stock CC1 bank {8 + b_idx} */\n{fmt_s16_rows(c24, 12)}\n    }},")
    lines.append("};\n")

    # Roll A & Roll B CC1 banks (2 x 12 x 24 s16)
    lines.append("static const s16 FILM_ROLL_CC1[2][12][24] = {")
    for r_idx, c12 in enumerate(roll_cc1):
        lines.append(f"    {{ /* Roll {'A' if r_idx == 0 else 'B'} CC1 */")
        for b_idx, c24 in enumerate(c12):
            lines.append(f"        {{\n{fmt_s16_rows(c24, 12)}\n        }},")
        lines.append("    },")
    lines.append("};\n")

    # Stock BLK13 banks 8..15 (8 x 288 s16)
    lines.append("static const s16 FILM_STOCK_BLK13_8_15[8][288] = {")
    for b_idx, b288 in enumerate(stock_blk13_8_15):
        lines.append(f"    {{ /* stock BLK13 bank {8 + b_idx} */\n{fmt_s16_rows(b288, 18)}\n    }},")
    lines.append("};\n")

    # Roll A & Roll B BLK13 banks (2 x 12 x 288 s16)
    lines.append("static const s16 FILM_ROLL_BLK13[2][12][288] = {")
    for r_idx, b12 in enumerate(roll_blk13):
        lines.append(f"    {{ /* Roll {'A' if r_idx == 0 else 'B'} BLK13 */")
        for b_idx, b288 in enumerate(b12):
            lines.append(f"        {{\n{fmt_s16_rows(b288, 18)}\n        }},")
        lines.append("    },")
    lines.append("};\n")

    lines.append("#endif /* FILM_ROLLS_PRESETS_H */")
    presets_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return fixed_labels, cl_labels, color_report


# ==============================================================================
# 2. appFw.so Menu + FL2/FL3 Converter Sites & Zero-Reloc Verification
# ==============================================================================

def assemble_fl23_converter_s0():
    """
    Assemble clean-room PC-relative Creative Look -> PROCOLOR_MODE converter @ 0x3528804..0x3528853 (0 cave bytes, 0 ADRP!):
      Handles BOTH direct FL2/FL3 selection (w0 in {17, 18}, where factory BaseLookTbl[16..17] holds w1=0)
      AND Custom Look 1..6 based on FL2/FL3 (w1 in {10, 11}):
        0x3528804: adr  x3, #0x352883c         (0x100001c3)
        0x3528808: sub  w0, w0, #0x11          (0x51004400)
        0x352880c: cmp  w0, #1                 (0x7100041f)
        0x3528810: b.hi #0x3528818             (0x54000048)
        0x3528814: add  w1, w0, #0xa           (0x11002801) -> w0=17(FL2)->w1=10, w0=18(FL3)->w1=11
        0x3528818: cmp  w1, #0xb               (0x71002c3f)
        0x352881c: b.hi #0x3528874             (0x540002c8)
        0x3528820: cmp  w1, #9                 (0x7100243f)
        0x3528824: b.ls #0x352884c             (0x54000149) -> normal ST..SE (0..9) -> tbl[w1]
        0x3528828: ldrb w0, [x3, #-1]          (0x385ff060) -> gate byte @ 0x352883b (0x01 active / 0x17 stock)
        0x352882c: cmp  w0, #1                 (0x7100041f)
        0x3528830: b.ne #0x352884c             (0x540000e1) -> Stock Sony: tbl[10..11] = 0x0f (Sony FL, non-NULL gam!)
        0x3528834: b    #0x3528848             (0x14000005)
        0x3528838: [kind=2 4B runtime gate: stock 0x17fffff1; Roll A/B 0x01000706]
        0x352883c: .byte 0x00,0x03,0x02,0x01, 0x10,0x0f,0x11,0x12, 0x05,0x0d,0x0f,0x0f
        0x3528848: sub  x3, x3, #0xe           (0xd1003863) -> (x3 - 14) + {10,11} = 0x3528838..0x3528839 -> {6, 7}!
        0x352884c: ldrb w0, [x3, w1, uxtw]     (0x38614860)
        0x3528850: b    #0x35287fc             (0x17ffffeb) -> strb w0, [x2]; ret
      Also unlocks HAITA[0x066b][17..18] @ 0x4b2ed19..0x4b2ed1a (00 00 -> 01 01) for FL2 & FL3 on ILCE-7CM2!
    """
    code_04_38 = struct.pack(
        "<13I",
        0x100001C3,  # 0x3528804: adr  x3, #0x352883c
        0x51004400,  # 0x3528808: sub  w0, w0, #0x11
        0x7100041F,  # 0x352880c: cmp  w0, #1
        0x54000048,  # 0x3528810: b.hi #0x3528818
        0x11002801,  # 0x3528814: add  w1, w0, #0xa
        0x71002C3F,  # 0x3528818: cmp  w1, #0xb
        0x540002C8,  # 0x352881c: b.hi #0x3528874
        0x7100243F,  # 0x3528820: cmp  w1, #9
        0x54000149,  # 0x3528824: b.ls #0x352884c
        0x385FF060,  # 0x3528828: ldrb w0, [x3, #-1]
        0x7100041F,  # 0x352882c: cmp  w0, #1
        0x540000E1,  # 0x3528830: b.ne #0x352884c
        0x14000005,  # 0x3528834: b    #0x3528848
    )
    code_48_54 = struct.pack(
        "<3I",
        0xD1003863,  # 0x3528848: sub  x3, x3, #0xe
        0x38614860,  # 0x352884c: ldrb w0, [x3, w1, uxtw]
        0x17FFFFEB,  # 0x3528850: b    #0x35287fc
    )
    # Disassemble with Capstone to verify every instruction & branch target!
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    insns = list(md.disasm(code_04_38, 0x3528804))
    assert len(insns) == 13
    assert insns[0].op_str == "x3, #0x352883c"
    assert insns[3].op_str == "#0x3528818"
    assert insns[6].op_str == "#0x3528874"
    assert insns[8].op_str == "#0x352884c"
    assert insns[11].op_str == "#0x352884c"
    assert insns[12].op_str == "#0x3528848"
    insns2 = list(md.disasm(code_48_54, 0x3528848))
    assert len(insns2) == 3 and insns2[2].op_str == "#0x35287fc"

    tbl_3c = bytes([0x00, 0x03, 0x02, 0x01, 0x10, 0x0F, 0x11, 0x12, 0x05, 0x0D, 0x0F, 0x0F])
    gate_stock = appfw.buf[0x3528838 : 0x352883C]
    assert gate_stock == struct.pack("<I", 0x17FFFFF1)
    assert appfw.buf[0x4B2ED08 : 0x4B2ED1B] == (b"\x01" * 17 + b"\x00\x00")

    pb_s0 = [
        (0x0000000, 0, appfw.buf[0x0000000:0x0000010], b""),
        (0x35287F0, 0, appfw.buf[0x35287F0:0x3528800], b""),
        (0x3528804, 1, appfw.buf[0x3528804:0x3528814], code_04_38[0:16]),
        (0x3528814, 1, appfw.buf[0x3528814:0x3528824], code_04_38[16:32]),
        (0x3528824, 1, appfw.buf[0x3528824:0x3528834], code_04_38[32:48]),
        (0x3528834, 1, appfw.buf[0x3528834:0x3528838], code_04_38[48:52]),
        (0x3528838, 2, gate_stock,                     gate_stock),  # kind=2: stock FILE or 0x01000706 RUNTIME!
        (0x352883C, 1, appfw.buf[0x352883C:0x3528848], tbl_3c),
        (0x3528848, 1, appfw.buf[0x3528848:0x3528854], code_48_54),
        (0x352886C, 0, appfw.buf[0x352886C:0x3528874], b""),
        (0x4B2ED08, 0, appfw.buf[0x4B2ED08:0x4B2ED18], b""),         # HAITA[0x066b][0..15] guard
        (0x4B2ED19, 1, appfw.buf[0x4B2ED19:0x4B2ED1B], b"\x01\x01"), # HAITA[0x066b][17..18] FL2/FL3 enable!
    ]
    spans = sorted((a, len(ob)) for a, _, ob, _ in pb_s0)
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"pb_s0 overlap: 0x{a:x}+{la} vs 0x{b:x}"
    for a, k, ob, nb in pb_s0:
        assert appfw.buf[a : a + len(ob)] == ob, f"pb_s0 stock mismatch @ 0x{a:x}"
        assert not (appfw.relocated & set(range(a, a + len(ob)))), f"pb_s0 reloc overlap @ 0x{a:x}"
        if k == 1:
            assert len(ob) == len(nb) and ob != nb
    return pb_s0


def build_menu_sites(fixed_labels, cl_labels):
    # 1. Verify group_array (0x3dd2960), grp->didx table (0x3df8d40), leaf table (0x51c2ec8), & option_index (0x51c7168)
    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x3DD2960 + 8 * k)
        if a in ALIASES:
            grp[a] = g
    assert grp == {a: DONOR_GRP for a in ALIASES}, grp

    # CRITICAL INVARIANT: verify 0x3df8d40 (loaded into 0x5b76620, queried by 0x1b6dcb4 in commit_alias 0x1b6ec5c!)
    # maps LEAF_GRP (387) -> LEAF_DIDX (396), and leaf table maps LEAF_DIDX (396) -> LEAF_VA (0x5a22440)!
    grp_to_didx = {}
    for k in range(1600):
        g, didx = struct.unpack_from("<ii", appfw.buf, 0x3DF8D40 + 8 * k)
        if g == LEAF_GRP:
            grp_to_didx[g] = didx
    assert grp_to_didx == {LEAF_GRP: LEAF_DIDX}, f"grp->didx mismatch: {grp_to_didx}"
    assert appfw.u32(0x51C2EC8) == LEAF_DIDX and appfw.relative[0x51C2ED0] == LEAF_VA

    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if a in ROW_VAS:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_VAS[a]

    # 2. Verify exclusive donor leaf 0x5a22440 lies strictly inside [0x5a00000..0x5a27fff] & PT_GNU_RELRO
    assert 0x5A00000 <= LEAF_VA <= 0x5A27FFF
    assert LEAF_VA not in (0x5A10C08, 0x5A196D0, 0x5A288A8)
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x54) == 2 and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1  # ALREADY 0x02e1 ENTER-to-commit Main Menu screen!
    assert appfw.u32(LEAF_VA + 0x24) == 0x000000D4  # ALREADY 0x00d4 shooting-layer selector screen!
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x00"  # Stills=1, Movie=0 -> patch +0x29 to 1!
    assert appfw.u16(LEAF_VA + 0x3E) == 0              # en9 == 0 (dead donor!)
    assert struct.unpack("<Q", appfw.at(LEAF_VA + 0xA0, 8))[0] == 0 and (LEAF_VA + 0xA0) not in appfw.relocated

    # 3. Verify 3 exclusive Angle donor rows (1534, 1535, 1536) in PT_GNU_RELRO
    rows = {a: bytearray(appfw.at(ROW_VAS[a], ROW_BYTES)) for a in ALIASES}
    row_plan = []
    for idx, a in enumerate(ALIASES):
        r = rows[a]
        assert appfw.in_relro(ROW_VAS[a], ROW_BYTES)
        assert struct.unpack_from("<ii", r, 0) == (a, a)
        assert bytes(r[0x1C:0x1E]) == b"\x01\x01"                  # Already visible in Stills & Movie!
        assert struct.unpack_from("<H", r, 0x32)[0] == 0           # Dead on col 9 -> enable!
        assert struct.unpack_from("<II", r, 0x48) == (0xFFFFFFFF, 0xFFFFFFFF)  # Already clean text-only!
        row_plan.append((a, 0x32, struct.pack("<H", 1)))
        row_plan.append((a, 0x60, struct.pack("<II", idx, LEAF_SID)))
    row_sites = []
    for a, off, new_b in row_plan:
        va = ROW_VAS[a] + off
        old_b = bytes(rows[a][off : off + len(new_b)])
        assert old_b != new_b and appfw.at(va, len(new_b)) == old_b
        assert not (appfw.relocated & set(range(va, va + len(new_b))))
        rows[a][off : off + len(new_b)] = new_b
        row_sites.append((va, 1, old_b, new_b, va - RW_DELTA))
    row_sites.sort(key=lambda x: x[0])

    # Label slots (kind=2): 4 fixed Film Roll pairs (8 slots) + 6 Creative Look row[4..9] pairs (12 slots) = 20 slots
    label_sites = []
    for va_a, va_b, ea, eb, _, _ in fixed_labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))
    for vt, vh, et, eh, _, _ in cl_labels:
        for va, ev in ((vt, et), (vh, eh)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))
    label_sites.sort(key=lambda x: x[0])

    # Leaf sites (count +0x54 WRITTEN LAST -> restored FIRST on Level 38!)
    leaf_sites = [
        (LEAF_VA + 0x29, 1, appfw.at(LEAF_VA + 0x29, 1), b"\x01",              LEAF_VA + 0x29 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, appfw.at(LEAF_VA + 0x3E, 2), struct.pack("<H", 1), LEAF_VA + 0x3E - RW_DELTA),
        (LEAF_VA + 0x54, 1, appfw.at(LEAF_VA + 0x54, 4), struct.pack("<I", 3), LEAF_VA + 0x54 - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites:
        assert ob != nb and not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d = [
        (ROW_VAS[1534],  0, appfw.at(ROW_VAS[1534], 8),   b"", ROW_VAS[1534]  - RW_DELTA),
        (ROW_VAS[1535],  0, appfw.at(ROW_VAS[1535], 8),   b"", ROW_VAS[1535]  - RW_DELTA),
        (ROW_VAS[1536],  0, appfw.at(ROW_VAS[1536], 8),   b"", ROW_VAS[1536]  - RW_DELTA),
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 8),  b"", LEAF_VA + 0x20 - RW_DELTA),  # guards (0x02e1, 0x00d4)!
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 16), b"", LEAF_VA + 0x60 - RW_DELTA),
    ]
    guards_d.sort(key=lambda x: x[0])

    pb_ds = guards_d + row_sites + label_sites + leaf_sites
    pb_s0 = assemble_fl23_converter_s0()

    ptr_specs = [
        (LEAF_VA + 0x58,       "rows"),
        (LEAF_VA + 0x70,       "cond"),
        (LEAF_VA + 0x78,       "get"),
        (LEAF_VA + 0x80,       "set"),
        (LEAF_VA + 0x88,       "commit"),
        (LEAF_VA + 0xA8,       "avail"),
        (ROW_VAS[1534] + 0x58, "cond"),
        (ROW_VAS[1534] + 0x98, "avail"),
        (ROW_VAS[1535] + 0x58, "cond"),
        (ROW_VAS[1535] + 0x98, "avail"),
        (ROW_VAS[1536] + 0x58, "cond"),
        (ROW_VAS[1536] + 0x98, "avail"),
    ]
    ptrs = []
    for va, role in ptr_specs:
        assert va in appfw.relative and (va & 7) == 0 and appfw.in_relro(va, 8)
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    spans = [(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs]
    spans.sort()
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"pb_ds/ptr overlap: 0x{a:x}+{la} vs 0x{b:x}"
    for a, _, ob, _, _ in pb_ds:
        assert not (appfw.relocated & set(range(a, a + len(ob)))), f"pb_ds reloc overlap @ 0x{a:x}"

    pb_trees = [
        (0x7602F70, alias, DONOR_GRP, LEAF_GRP) for alias in ALIASES
    ]
    block_rows = [bytes(rows[a]) for a in ALIASES]
    return pb_s0, pb_ds, ptrs, pb_trees, block_rows


# ==============================================================================
# 3. Zero-NVRAM, Zero-ADRP & Zero-ARMv8.1-LSE Capstone Audits
# ==============================================================================

def audit_zero_nvram_text(path: Path):
    txt = path.read_text(encoding="utf-8", errors="ignore").lower()
    for tok in FORBIDDEN_NVRAM_TOKENS:
        assert tok not in txt, f"ZERO-NVRAM AUDIT FAILED: forbidden token '{tok}' in {path.name}!"


def audit_zero_nvram_bytes(blob: bytes, label: str):
    for val in FORBIDDEN_NVRAM_U32:
        assert struct.pack("<I", val) not in blob, f"ZERO-NVRAM AUDIT FAILED: LE 0x{val:08x} in {label}!"
        assert struct.pack(">I", val) not in blob, f"ZERO-NVRAM AUDIT FAILED: BE 0x{val:08x} in {label}!"
    low = blob.lower()
    for tok in FORBIDDEN_NVRAM_TOKENS:
        assert tok.encode("ascii") not in low, f"ZERO-NVRAM AUDIT FAILED: ASCII '{tok}' in {label}!"


def is_armv81_lse_mnemonic(mn: str) -> bool:
    m = mn.lower()
    return any(m.startswith(p) for p in FORBIDDEN_LSE_PREFIXES)


def audit_pic_and_isa_capstone(code: bytes, funcs, rodata_start: int):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    total_insns = 0

    # Sweep entire executable code range [0x40..rodata_start) for 0 ADRP and 0 ARMv8.1 LSE instructions
    for ins in md.disasm(code[64:rodata_start], 64):
        assert ins.mnemonic != "adrp", f"PIC CAPSTONE FAIL: ADRP @ 0x{ins.address:x}: {ins.mnemonic} {ins.op_str}"
        assert not is_armv81_lse_mnemonic(ins.mnemonic), (
            f"ISA CAPSTONE FAIL: ARMv8.1 LSE insn @ 0x{ins.address:x}: {ins.mnemonic} {ins.op_str}"
        )

    for fn_name, fn_off, fn_sz in funcs:
        low_nm = fn_name.lower()
        assert "nvram" not in low_nm and "bk_" not in low_nm, f"Forbidden NVRAM symbol: {fn_name}"
        if fn_sz == 0:
            continue
        insns = list(md.disasm(code[fn_off : fn_off + fn_sz], fn_off))
        assert len(insns) * 4 == fn_sz, f"Capstone decode gap in {fn_name} @ 0x{fn_off:x}"
        total_insns += len(insns)
        regs = {}
        for ins in insns:
            mn, ops = ins.mnemonic, ins.op_str
            assert mn != "adrp", f"ADRP in {fn_name}+0x{ins.address - fn_off:x}"
            assert not is_armv81_lse_mnemonic(mn), f"ARMv8.1 LSE {mn} in {fn_name}+0x{ins.address - fn_off:x}"
            m_mov = re.match(r"^([wx]\d+),\s*#(0x[0-9a-f]+|\d+)(?:,\s*lsl #(0x[0-9a-f]+|\d+))?$", ops)
            if mn in ("mov", "movz", "movn", "movk") and m_mov:
                rnum = m_mov.group(1)[1:]
                imm = int(m_mov.group(2), 0)
                sh = int(m_mov.group(3), 0) if m_mov.group(3) else 0
                if mn in ("mov", "movz"):
                    val = (imm << sh) & 0xFFFFFFFFFFFFFFFF
                elif mn == "movn":
                    val = (~(imm << sh)) & (0xFFFFFFFF if m_mov.group(1).startswith("w") else 0xFFFFFFFFFFFFFFFF)
                else:
                    prev = regs.get(rnum, 0)
                    val = (prev & ~(0xFFFF << sh)) | ((imm & 0xFFFF) << sh)
                regs[rnum] = val
                assert (val & 0xFFFFFFFF) not in FORBIDDEN_NVRAM_U32, (
                    f"ZERO-NVRAM CAPSTONE FAIL: {fn_name} materialized 0x{val:x}!"
                )
            else:
                m_dst = re.match(r"^([wx]\d+),", ops)
                if m_dst and mn not in ("str", "stp", "stur", "strb", "strh", "cmp", "cmn", "tst", "cbz", "cbnz", "tbz", "tbnz"):
                    regs.pop(m_dst.group(1)[1:], None)
    assert total_insns > 150
    return total_insns


def compile_pic_block(presets_h: Path, block_rows):
    audit_zero_nvram_text(_paths.find_file("film_rolls_block.c"))
    audit_zero_nvram_text(presets_h)

    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "film_rolls_block.c").write_bytes((_paths.find_file("film_rolls_block.c")).read_bytes())
        (td / "film_rolls_presets.h").write_bytes(presets_h.read_bytes())
        (td / "scope_dmm_yield.h").write_bytes((_paths.find_file("scope_dmm_yield.h")).read_bytes())
        (td / "link.ld").write_text(
            "ENTRY(film_get)\nSECTIONS {\n  . = 0;\n"
            "  .text : { KEEP(*(.text.0hdr)) KEEP(*(.text.1avail)) *(.text*) __rodata_start = .; *(.rodata*) }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n}\n",
            encoding="ascii",
        )
        obj, elf, raw_bin = td / "blk.o", td / "blk.elf", td / "blk.bin"
        cflags = [
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-mno-outline-atomics", "-Oz", "-mcmodel=tiny",
            "-fno-jump-tables", "-fno-tree-vectorize", "-ffreestanding", "-fno-builtin",
            "-fno-stack-protector", "-fPIE", "-fno-plt", "-fvisibility=hidden",
            "-ffixed-x18", "-mgeneral-regs-only", "-fno-asynchronous-unwind-tables",
            "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
        ]
        run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "film_rolls_block.c"), "-o", str(obj)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
             f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", str(obj), "-o", str(elf)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw_bin)])

        eb = elf.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 0x28)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        syms = {}
        funcs = []
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sh_name, sh_type = struct.unpack_from("<II", eb, sh)
            sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
            nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
            if nm.startswith(".rela") or nm in (".got", ".got.plt", ".data", ".bss", ".dynamic"):
                assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B!"
            if sh_type == 2:
                str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, 24):
                    st_name, st_info, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if (st_info & 0xF) == 2 and snm:
                        funcs.append((snm, st_val, st_size))
                    if snm in ("film_avail", "film_get", "film_set", "film_commit", "film_cond", "__rodata_start"):
                        syms[snm] = st_val

        for req in ("film_avail", "film_get", "film_set", "film_commit", "film_cond", "__rodata_start"):
            assert req in syms, f"Missing symbol {req}: {syms}"

        code = raw_bin.read_bytes()
        rodata_start = syms["__rodata_start"]
        assert 56 < rodata_start <= len(code)
        n_insns = audit_pic_and_isa_capstone(code, funcs, rodata_start)

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for r in block_rows:
            img += r
        assert struct.unpack_from("<II", img, 0) == (MAGIC, 1)
        assert struct.unpack_from("<QQ", img, 8) == (0, 0)
        struct.pack_into(
            "<7I", img, 24,
            syms["film_avail"], syms["film_get"], syms["film_set"], syms["film_commit"],
            rows_off, len(block_rows), syms["film_cond"],
        )
        out_img = bytes(img)
        audit_zero_nvram_bytes(out_img, "PIC block (film_rolls_c2_v1)")
        return out_img, len(code), rows_off, syms, len(funcs), n_insns


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520, f"{so_path.name} exceeded 65,520 B limit: {len(raw)} B!"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and struct.unpack_from("<H", raw, 18)[0] == 183
    audit_zero_nvram_bytes(raw, so_path.name)

    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2:
            dyn_off, dyn_sz = p[2], p[5]
    assert dyn_off > 0

    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    text_sec = None
    init_arr_sz = 0
    dynstr_off = 0
    dynsym_sec = None
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, _, _, sh_addr, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".text":
            text_sec = (sh_addr, sh_off, sh_sz)
        elif nm == ".init_array":
            init_arr_sz = sh_sz
        elif nm == ".dynstr":
            dynstr_off = sh_off
        elif nm == ".dynsym":
            dynsym_sec = (sh_off, sh_sz, sh_entsz or 24)

    assert init_arr_sz == 8, f"{so_path.name}: .init_array={init_arr_sz}"

    soname_idx = None
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0:
            break
        if tag == 14:
            soname_idx = val
    assert soname_idx is not None and dynstr_off > 0
    soname = raw[dynstr_off + soname_idx : raw.index(b"\x00", dynstr_off + soname_idx)].decode("ascii")
    assert soname == "libJit.so", f"{so_path.name}: DT_SONAME={soname}"

    undefs = []
    if dynsym_sec:
        off0, sz, esz = dynsym_sec
        for off in range(off0 + esz, off0 + sz, esz):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_shndx == 0:
                nm = raw[dynstr_off + st_name : raw.index(b"\x00", dynstr_off + st_name)].decode("ascii", "ignore")
                if nm:
                    undefs.append(nm)
    assert len(undefs) == 0, f"{so_path.name}: undef dynsyms {undefs}"

    assert text_sec is not None
    va0, off0, sz = text_sec
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    insns = list(md.disasm(raw[off0 : off0 + sz], va0))
    for ins in insns:
        assert not is_armv81_lse_mnemonic(ins.mnemonic), (
            f"{so_path.name}: ARMv8.1 LSE instruction {ins.mnemonic} {ins.op_str} @ 0x{ins.address:x}"
        )

    if level == 36:
        pwrite_hits = []
        for idx, ins in enumerate(insns):
            if ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                for j in range(idx + 1, min(len(insns), idx + 12)):
                    if insns[j].mnemonic in ("svc", "bl"):
                        pwrite_hits.append((hex(ins.address), ins.op_str))
                        break
        assert len(pwrite_hits) == 0, f"Level 36 MUST have 0 pwrite64 syscalls: {pwrite_hits}"


def audit_peer_collisions(pb_s0, pb_ds, pb_ptr, pb_trees):
    ours_write = {}
    ours_guard = {}
    for va, k, ob, _ in pb_s0:
        tgt = ours_write if k else ours_guard
        for b in range(va, va + len(ob)):
            tgt[b] = f"pb_s0@0x{va:x}(k={k})"
    for va, k, ob, _, _ in pb_ds:
        tgt = ours_write if k else ours_guard
        for b in range(va, va + len(ob)):
            tgt[b] = f"pb_ds@0x{va:x}(k={k})"
    for va, _, _, _ in pb_ptr:
        for b in range(va, va + 8):
            ours_write[b] = f"pb_ptr@0x{va:x}"
    ours_trees = {(c, key) for c, key, _, _ in pb_trees}

    scanned = 0
    collisions = []
    peer_globs = []
    for pdir in (AUDIT_HELPER, AUDIT_KIT_H, AUDIT_PP, AUDIT_KIT_PP):
        if pdir.is_dir():
            peer_globs.extend(sorted(pdir.glob("expected_*.h")))
    for extra_root in (MOD_ROOT / "wave15_staging", MOD_ROOT / "wave19_hud_polish", MOD_ROOT / "wave19_color_mlut", STAGE_DIR.parent):
        if extra_root.is_dir():
            peer_globs.extend(sorted(extra_root.rglob("expected_*.h")))
    seen_hp = set()
    for hp in peer_globs:
        rpath = str(hp.resolve())
        if rpath in seen_hp:
            continue
        seen_hp.add(rpath)
        if hp.name == f"expected_pb_{DESIGN}.h":
            continue
        pdir = hp.parent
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
                        collisions.append((f"{pdir.name}/{hp.name}",
                                           f"{arr}(k={kd}) 0x{va:x}+{ln}", ours_write[b]))
                        break
                    if kd != 0 and b in ours_guard:
                        collisions.append((f"{pdir.name}/{hp.name}",
                                           f"{arr}(k={kd}) 0x{va:x}+{ln}", ours_guard[b]))
                        break
        pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
        if pm:
            for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", pm.group(1)):
                va = int(m.group(1), 16)
                for b in range(va, va + 8):
                    if b in ours_write or b in ours_guard:
                        collisions.append((f"{pdir.name}/{hp.name}", f"pb_ptr 0x{va:x}",
                                           ours_write.get(b, ours_guard.get(b))))
                        break
        tm = re.search(r"\bpb_trees\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
        if tm:
            for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+|\d+)\s*,", tm.group(1)):
                c, key = int(m.group(1), 16), int(m.group(2), 0)
                if (c, key) in ours_trees:
                    collisions.append((f"{pdir.name}/{hp.name}", f"tree (0x{c:x}, {key})", "pb_trees"))

    assert len(collisions) == 0, f"COLLISIONS DETECTED: {collisions}"
    print(f"CROSS-MODULE COLLISION AUDIT PASSED: 0 write/guard/ptr/tree collisions across {scanned} peer appFw.so headers!")


def run_simulated_camera_selftests(pins):
    if _paths.skip_builder_selftest():
        print("  [SKIP] In-builder c2_level_run selftest deferred.")
        return
    """Run c2_level_run --selftest across Levels 36, 37, 38 (36/36 cases each) without modifying c2_level_run.py!"""
    sys.path.insert(0, str(TEST_CT6.parent / "CT1_usb_first_contact"))
    sys.path.insert(0, str(TEST_CT6))
    import c2_level_run as c2  # noqa: E402

    for lv, (sha, _) in pins.items():
        c2.PINS[(lv, DESIGN)] = sha
    c2.install()

    for lv, (sha, _) in pins.items():
        lib_bytes = (HELPER_C2 / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
        assert hashlib.sha256(lib_bytes).hexdigest() == sha
        c2.R.LIB_SHA256 = sha
        c2.R.LEVEL = lv
        done = c2.R.selftest(lib_bytes)
        assert len(done) == 36, f"Expected 36 selftest cases for L{lv}, got {len(done)}"
        print(f"  c2_level_run --selftest L{lv} ({DESIGN}): {len(done)}/36 PASS!")


def main():
    presets_h = STAGE_DIR / "film_rolls_presets.h"
    fixed_labels, cl_labels, color_report = build_presets_header(presets_h)
    print(f"Generated {presets_h.name} ({presets_h.stat().st_size} B, 12 calibrated film stocks + bit-exact Stock Sony)")

    # 1. Host unit & fault-injection test suite (-O2 -Wall -Wextra -Werror -DHOST_TEST)
    with tempfile.TemporaryDirectory() as td:
        exe = _paths.host_exe(Path(td) / "test_film_rolls_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
             "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(COMMON_DIR), str(_paths.find_file("test_film_rolls_v1.c")), "-o", str(exe)])
        print(run([str(exe), str(CPAPP_P), str(PP0_P)]).strip())

        # 1b. WSL2 QEMU AArch64 static unit test (real Cortex-A53 ARMv8.0 LL/SC execution!)
        if not _paths.skip_qemu():
            qb_dir = str(MOD_ROOT / "qemu-bench")
            if qb_dir not in sys.path:
                sys.path.insert(0, qb_dir)
            import layer1_qemu_harness as L1
            qemu_bin, _ = L1.ensure_guest_binaries(PY)
            aarch64_bin = Path(td) / "test_film_rolls_v1_aarch64"
            run([
                str(PY), "-B", "-m", "ziglang", "cc",
                "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-mno-outline-atomics",
                "-static", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
                "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(COMMON_DIR),
                str(_paths.find_file("test_film_rolls_v1.c")), "-o", str(aarch64_bin),
            ])
            q_out = run([
                "wsl", "-d", "Ubuntu", "--",
                L1.win_to_wsl_path(qemu_bin),
                L1.win_to_wsl_path(aarch64_bin),
                L1.win_to_wsl_path(CPAPP_P),
                L1.win_to_wsl_path(PP0_P),
            ])
            print("  WSL2 QEMU AArch64:", q_out.strip())
        else:
            print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")

    # 2. Verify Ver. 2.01 menu/FL23 sites & compile freestanding PIC AArch64 block
    pb_s0, pb_ds, ptrs, pb_trees, block_rows = build_menu_sites(fixed_labels, cl_labels)
    block, code_bytes, rows_off, syms, n_funcs, n_insns = compile_pic_block(presets_h, block_rows)
    blk_sha = hashlib.sha256(block).hexdigest()
    print(f"PIC block built: {len(block)} B total ({code_bytes} B code+tables + {len(block) - rows_off} B rows), "
          f"Capstone={n_funcs} funcs / {n_insns} insns (0 ADRP, 0 LSE, 0 NVRAM!), SHA256={blk_sha[:16]}...")

    off_of = {
        "rows": rows_off,
        "cond": syms["film_cond"],
        "get": syms["film_get"],
        "set": syms["film_set"],
        "commit": syms["film_commit"],
        "avail": syms["film_avail"],
    }
    pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]

    # 3. Cross-module collision audit across all peer headers in test & kit
    audit_peer_collisions(pb_s0, pb_ds, pb_ptr, pb_trees)

    # 4. Emit expected_pb_film_rolls_c2_v1.h byte-identically to BOTH helper_pp/ dirs
    assert max(len(pb_s0), len(pb_ds), len(pb_ptr), len(pb_trees)) <= 64
    out = [
        f"/* Generated by build_film_rolls_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define PB_N_TREE {len(pb_trees)}",
        "#define PB_MAX 64",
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
    out.append(f"static const struct pb_ptr pb_ptr[{len(pb_ptr)}] = {{")
    for va, foff, old_t, new_off in pb_ptr:
        out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{old_t:x}, 0x{new_off:x} }},")
    out.append("};")
    out.append(f"static const volatile struct pb_treev pb_trees[{len(pb_trees)}] = {{")
    for c, key, old_v, new_v in pb_trees:
        out.append(f"    {{ 0x{c:x}, {key}, {old_v}, {new_v} }},")
    out.append("};")
    out.append(f"#define PB_BLOCK_BYTES {len(block)}UL")
    out.append(f"static const u8 pb_block[{len(block)}] = {{ /* sha256 {blk_sha[:16]} */")
    for k in range(0, len(block), 16):
        out.append("    " + ", ".join(f"0x{x:02x}" for x in block[k : k + 16]) + ",")
    out.append("};")
    h_txt = "\n".join(out) + "\n"
    for d in (HELPER_PP, KIT_PP):
        d.mkdir(parents=True, exist_ok=True)
        (d / f"expected_pb_{DESIGN}.h").write_text(h_txt, encoding="utf-8", newline="\n")
    assert (HELPER_PP / f"expected_pb_{DESIGN}.h").read_bytes() == (KIT_PP / f"expected_pb_{DESIGN}.h").read_bytes()

    # 5. Emit design JSON byte-identically to BOTH designs/ dirs
    des_doc = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "libraries": ["appFw.so", "libObj.so", "libsencore.so", "cpapp-b.bin (pure-data DMA)"],
        "generated_by": "build_film_rolls_v1.py",
        "donor_leaf": {
            "didx": hex(LEAF_DIDX),
            "va": hex(LEAF_VA),
            "group": LEAF_GRP,
            "setting_id": hex(LEAF_SID),
            "menu_path": "MENU > Shooting > Shooting Display > Film Roll",
            "main_menu_screen": "0x02e1 (ENTER-to-commit)",
            "shooting_layer_screen": "0x00d4",
            "nvram_writes": 0,
            "volatile_ram_only": True,
        },
        "aliases": ALIASES,
        "rows": {str(a): hex(ROW_VAS[a]) for a in ALIASES},
        "choices": [
            "Stock Sony (bit-exact Ver. 2.01 restore)",
            "Fuji/Ricoh 6 (Classic Chrome, Classic Neg, Reala Ace, Nostalgic Neg, Velvia 50, Ricoh Positive)",
            "Kodak/Cine 6 (Portra 400, Gold 200, Kodachrome 64, CineStill 800T, Ektar 100, Aerocolor 2460)",
        ],
        "swapped_creative_look_slots": {
            "VV2": {"row_va": "0x5999128", "photo_gam": 38, "movie_gam": 42, "photo_bank": 14, "movie_bank": 15,
                    "roll_a": "Classic Chrome", "roll_b": "Portra 400"},
            "FL":  {"row_va": "0x59991e0", "photo_gam": 37, "movie_gam": 41, "photo_bank": 8,  "movie_bank": 9,
                    "roll_a": "Classic Neg",    "roll_b": "Gold 200"},
            "FL2": {"row_va": "0x5999298", "photo_gam": 5,  "movie_gam": 15, "photo_bank": 22, "movie_bank": 23,
                    "roll_a": "Reala Ace",      "roll_b": "Kodachrome 64", "procolor_mode": 6},
            "FL3": {"row_va": "0x5999350", "photo_gam": 6,  "movie_gam": 16, "photo_bank": 24, "movie_bank": 25,
                    "roll_a": "Nostalgic Neg",  "roll_b": "CineStill 800T", "procolor_mode": 7},
            "IN":  {"row_va": "0x5999408", "photo_gam": 39, "movie_gam": 43, "photo_bank": 10, "movie_bank": 11,
                    "roll_a": "Velvia 50",      "roll_b": "Ektar 100"},
            "SH":  {"row_va": "0x59994c0", "photo_gam": 40, "movie_gam": 44, "photo_bank": 12, "movie_bank": 13,
                    "roll_a": "Ricoh Positive", "roll_b": "Aerocolor 2460"},
        },
        "cpapp_isp_regions": [{"cp_addr": hex(a), "bytes": ln} for a, ln in CP_REGIONS],
        "fl23_runtime_converter": {
            "fn_va": hex(APPFW_FL23_CONV_FN),
            "patch_span": "0x3528804..0x3528854",
            "gate_va": hex(APPFW_FL23_GATE_OFF),
            "gate_stock": "0x17fffff1",
            "gate_active": hex(APPFW_FL23_GATE_ACT),
            "fl23_gamtbl_cave_cp": hex(FL23_GAM_CAVE),
            "haita_066b_fl23_va": "0x4b2ed19",
            "live_cl_refresh_volatile_ram": [hex(APPFW_PROP_NOTIFY1), hex(APPFW_PROP_NOTIFY2), hex(APPFW_PROP_FLUSH_FN)],
            "movie_live_cache_invalidation": {
                "color_switch_cache_cp": "0x02006b54..0x02006b55",
                "gam_live_cache_cp": "0x0206e5a0",
                "ipc_seq_fn": hex(APPFW_IPC_SEQ_FN),
                "ipc_pid_40f3_flg0_fn": hex(APPFW_PID_40F3),
                "prop_flush_fn": hex(APPFW_PROP_FLUSH_FN),
            },
            "cpapp_text_patches": 0,
        },
        "sencore_direct": {
            "_Z9dmm_allocjPj": hex(LIBSC_ALLOC),
            "_Z8dmm_freej": hex(LIBSC_FREE),
            "_Z20sen_control_cache_cpimj": hex(LIBSC_CCACHE),
            "sen_dma_transfer": hex(LIBSC_XFER),
        },
        "hardening": {
            "lock_free_ram_only_get": True,
            "commit_cas_serialization": "ARMv8.0 LL/SC (0 LSE insns)",
            "dmm_alloc_retry_backoff": {"max_retries": 15, "step_ms": 20, "max_window_ms": 300},
            "post_dma_cache_invalidate": True,
            "reverse_order_atomic_rollback": True,
            "active_recording_guard": {"fn_va": hex(APPFW_REC_STATUS_FN), "global_va": hex(APPFW_REC_STATUS_OFF)},
            "level36_pb_data_words": 18,
            "nvram_writes": 0,
        },
        "wave26_p2_04": {
            "dmm_fast_bytes": 61440,
            "dmm_fallback_bytes": 4096,
            "bulk_clusters": 4,
            "snapshot_bytes": 32768,
            "verify_scratch_off": 32768,
            "total_dmas_before": 62,
            "total_dmas_after": 18,
            "total_dma_reduction": "3.44x",
            "region_dmas_before": 56,
            "region_dmas_after": 12,
            "region_dma_reduction": "4.67x",
            "scope_dmm_yield_wired": True,
        },
        "color_science_rev": "wave26_bulk_dmm_61440_yield_v5",
        "colorimetric_verification": color_report,
        "block": {
            "magic": hex(MAGIC),
            "bytes": len(block),
            "code_bytes": code_bytes,
            "rows_off": rows_off,
            "sha256": blk_sha,
            "entries": {k: hex(v) for k, v in syms.items()},
        },
        "pb_s0_sites": [{"va": hex(va), "len": len(ob), "kind": k, "old": ob.hex(), "new": nb.hex()} for va, k, ob, nb in pb_s0],
        "pb_ds_sites": [{"va": hex(va), "foff": hex(fo), "len": len(ob), "kind": k, "old": ob.hex(), "new": nb.hex()} for va, k, ob, nb, fo in pb_ds],
        "pb_ptrs": [{"va": hex(va), "foff": hex(fo), "old_target": hex(ot), "block_off": hex(bo)} for va, fo, ot, bo in pb_ptr],
        "pb_trees": [{"container": hex(c), "key": key, "old": ov, "new": nv} for c, key, ov, nv in pb_trees],
    }
    json_txt = json.dumps(des_doc, indent=2) + "\n"
    for ddir in (DESIGNS, TEST_DESIGNS):
        ddir.mkdir(parents=True, exist_ok=True)
        (ddir / f"{DESIGN}.json").write_text(json_txt, encoding="utf-8", newline="\n")
    assert (DESIGNS / f"{DESIGN}.json").read_bytes() == (TEST_DESIGNS / f"{DESIGN}.json").read_bytes()

    # 6. Cross-compile Levels 36 (18-word telemetry!), 37, 38 .so, Capstone-audit & dual-deploy!
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-mno-outline-atomics", "-std=gnu11", "-Oz",
        "-fno-tree-vectorize", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared",
        "-nostdlib", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-fno-asynchronous-unwind-tables", "-Wl,-soname,libJit.so", "-Wl,--no-undefined",
        "-Wl,-z,now", "-g0", "-s", "-Wl,-z,max-page-size=4096",
    ]
    HELPER_C2.mkdir(parents=True, exist_ok=True)
    pins = {}
    for lv in (36, 37, 38):
        out_so = HELPER_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        extra = ["-DPB_DATA_WORDS=18"] if lv == 36 else []
        run(cc_so + [f"-DLEVEL={lv}", "-I", str(HELPER_PP), f'-DPB_H="expected_pb_{DESIGN}.h"'] + extra +
            ["readcheck.c", "-o", str(out_so)], cwd=KIT_HELPER)
        audit_built_so(out_so, lv)
        data = out_so.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        print(f"STAGED {out_so}: {len(data)} B (<= 65520 B, headroom={65520 - len(data)} B, 0 LSE, 0 NVRAM), SHA256={sha}")
        pins[lv] = (sha, len(data))

    # 7. Run c2_level_run --selftest across Levels 36, 37, 38 (36/36 PASS each!)
    run_simulated_camera_selftests(pins)

    print(f"\n=== SUMMARY PINS ({DESIGN}) ===")
    for lv, (sha, sz) in pins.items():
        print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {sz} B')


if __name__ == "__main__":
    main()
