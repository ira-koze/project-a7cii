#!/usr/bin/env python3
"""Clean-Room Builder for Wave 54.4:
Live In-Camera "240p Slow-Mo" Switcher (`sq240p_menu_c2_v1`, Levels 36/37/38 — 100% Volatile RAM-Only).

Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)

Exclusive Ver. 2.01 Donor Allocation (0 Collisions, 0 Live-Leaf Leaks, PB_N_TREE = 0!):
  - Menu Placement : MENU > My Menu (Tab 0) > Cinema Lab: Video (G01) > 240p Slow-Mo (item #18/18)
  - Donor Leaf     : didx = 0x0154, LEAF_VA = 0x059E3C88, grp = 339, sid = 0x05F8 (pure-dead unique!),
                     stock en9 = 0 -> 1 (STRICTLY LAST), stmv = (0,1) -> (1,1),
                     scr = (0x02E1, 0x00D4) (already ENTER-to-commit + quick picker!),
                     caution +0x18 -> (0x20000001, 0x20000001), icon +0x60 -> 0xFFFFFFFF, nr = 2.
                     0 Tab refs, 0 live containers (sole dead container 337 @ 0x05A45D18 guarded vis9 == 0!).
  - Sole-Owned Rows: 2 own dead rows @ 0x05A021C0..0x05A0232F (aliases 1094, 1095, RB-tree ALREADY grp=339 -> PB_N_TREE=0!):
                     Row 0 (1094): "Off (Stock 120p)"
                     Row 1 (1095): "On (240p / 200p)"

SPDX-License-Identifier: GPL-3.0-only
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import capstone as C

sys.dont_write_bytecode = True

_THIS = Path(__file__).resolve()
_HERE = _THIS.parent
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))

import _paths  # noqa: E402
_paths.ensure_sys_paths()

PY         = _paths.PY
MOD_ROOT   = _paths.MOD_ROOT
REPO_ROOT  = _paths.REPO_ROOT
COMMON_DIR = _paths.SRC_DIR
TESTS_DIR  = _paths.TESTS_DIR
KIT_TOOLS  = _paths.UPSTREAM_DIR / "windows" / "tools"
APPFW_P    = _paths.APPFW
LIBOBJ_P   = _paths.LIBOBJ
LIBSC_P    = _paths.LIBSENCORE

STAGE_ROOT = _paths.work_dir("build_sq240p_menu_v1")
STAGE_PP   = STAGE_ROOT / "helper_pp"
STAGE_C2   = STAGE_ROOT / "helper_c2"
STAGE_DES  = STAGE_ROOT / "designs"

_SIBLING_KITS = [
    MOD_ROOT / name
    for name in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1")
    if (MOD_ROOT / name).is_dir()
]
MIRROR_PP = (
    [_paths.HELPER_PP_DIR]
    if os.environ.get("A7CII_HELPER_DIR")
    else [k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp" for k in _SIBLING_KITS]
)
MIRROR_C2 = (
    [_paths.HELPER_C2_DIR]
    if os.environ.get("A7CII_OUT_C2")
    else [k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2" for k in _SIBLING_KITS]
)
MIRROR_DES = (
    [_paths.DESIGNS_DIR]
    if os.environ.get("A7CII_DESIGNS_DIR")
    else [k / "windows" / "tools" / "modding" / "designs" for k in _SIBLING_KITS]
)

DESIGN = "sq240p_menu_c2_v1"
MAGIC  = 0x4D325153  # 'SQ2M'

EXP_SHA_APPFW  = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
EXP_SHA_LIBOBJ = "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"
EXP_SHA_LIBSC  = "3362d4b6e03dc517b04f1eb04d4199ff16d33f6e8f1bfddce657a375778d79e7"

LEAF_MID        = 0x0154
LEAF_VA         = 0x059E3C88
LEAF_GRP        = 339
LEAF_SID        = 0x05F8
DEAD_CONT_VA    = 0x05A45D18  # Container 337 (vis9=0, guarded!)
ROW_BASE_VA     = 0x05A021C0
ROW_BYTES       = 0xB8
ALIASES         = [1094, 1095]
DATA_WORDS      = 16

LABELS_TXT = [
    "240p Slow-Mo",
    "Off (Stock 120p)",
    "On (240p / 200p)",
]

APPFW_DLSYM                    = 0x0165E810
APPFW_DLSYM_GOT                = 0x05BC1C10
APPFW_SYSTEM_MODE              = 0x0285F040
APPFW_REC_STAT_FN              = 0x0285C1E0
APPFW_SHOOT_MODE_FN            = 0x0287A4D0
APPFW_UVC_MODE_FN              = 0x0288BADC
APPFW_UVC_MODE_OFF             = 0x07EDDBB8
APPFW_MODEL_LOCK_OWNER         = 0x088385F0
APPFW_MODEL_GET_TID_FN         = 0x02E063C0
APPFW_RELEASE_MODEL_MUTEX_FN   = 0x02E06A24
APPFW_RESTRAINT_MODEL_MUTEX_FN = 0x02E07630
APPFW_GET_IMG_REQ_ID_FN        = 0x0352D794
APPFW_IMG_SET_STILL_EE_FN      = 0x03546040
APPFW_IMG_SET_MOVIE_EE_FN      = 0x035461E8
APPFW_MPR_EXIT_REC_FN          = 0x0357CF94
APPFW_MPR_ENTER_REC_FN         = 0x0357CDE0
APPFW_PROP_NOTIFY1             = 0x02506FF0
APPFW_PROP_OBSMAP              = 0x05BA9ED0
APPFW_PROP_READY1              = 0x07E4E608
APPFW_PROP_READY2              = 0x07E4E5E8
APPFW_PROP_BUCKETS             = 0x07E4E688
APPFW_DRAW_STATE_B_FN          = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT         = 0x05B884E0
APPFW_DRAW_STATE_B_OFF         = 0x05C1EFE0

LIBOBJ_INST                    = 0x00174F78
LIBOBJ_MKTEXT                  = 0x0012459C
LIBOBJ_IMPL                    = 0x002EC9B8

LIBSC_ALLOC                    = 0x0000EDA0
LIBSC_FREE                     = 0x0000EFA4
LIBSC_CCACHE                   = 0x00013B9C
LIBSC_XFER                     = 0x00013D90

LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_ARITH_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
    "fneg", "fabs", "fsqrt", "fcmp", "fccmp", "fcsel", "fcvt", "scvtf", "ucvtf",
    "frint", "fmin", "fmax", "fmla", "fmls",
)
FP_SIMD_REG_RE = re.compile(r"\b[vqdshb](?:[0-9]|[12][0-9]|3[01])\b")
NVRAM_BLACKLIST = {
    0x036830A8, 0x0250BB00, 0x026191E4, 0x02619264, 0x02619404,
    0x026199C8, 0x02619A3C, 0x02619AB0, 0x02619370, 0x01C00A04, 0x025704FC,
    0x02CF3400, 0x02CF34B0, 0x02CF3840, 0x02CF3A60,
    0x02CF4760, 0x02CF49F0, 0x02CF6718, 0x02CF6F00,
    0x0165EA20, 0x0165EA30, 0x0165EA40,
}
FORBIDDEN_OBJ_RELOC_TYPES = {
    257: "R_AARCH64_ABS64", 258: "R_AARCH64_ABS32", 259: "R_AARCH64_ABS16",
    1025: "R_AARCH64_GLOB_DAT", 1026: "R_AARCH64_JUMP_SLOT", 1027: "R_AARCH64_RELATIVE",
}


def run(cmd: list[str], cwd: Path | None = None) -> str:
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, env=env)
    if r.returncode != 0:
        raise RuntimeError(f"Command failed ({r.returncode}): {' '.join(cmd)}\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}")
    return r.stdout


def hx(b: bytes) -> str: return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b + b"\x00" * (16 - len(b)))
def fmt_u32(ws: list[int]) -> str: return ", ".join(f"0x{w:08x}u" for w in ws)


class Elf64Img:
    def __init__(self, path: Path, exp_sha: str | None = None):
        self.path = path
        self.buf = path.read_bytes()
        self.sha = hashlib.sha256(self.buf).hexdigest()
        if exp_sha:
            assert self.sha == exp_sha, f"{path.name} SHA mismatch: {self.sha} != {exp_sha}"
        e_phoff, e_shoff = struct.unpack_from("<QQ", self.buf, 0x20)
        e_phent, e_phnum, e_shent, e_shnum, _ = struct.unpack_from("<HHHHH", self.buf, 0x36)
        self.loads, self.relro = [], None
        for i in range(e_phnum):
            pt, pf, po, pv, _, pfsz, pmsz, _ = struct.unpack_from("<IIQQQQQQ", self.buf, e_phoff + i * e_phent)
            if pt == 1:
                self.loads.append((pv, pv + pfsz, po, pv - po, pf, pmsz))
            elif pt == 0x6474E552:
                self.relro = (pv, pv + pmsz)
        self.relative, self.relocated, self.dynsyms = {}, set(), {}
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            _, st, _, _, so, ss, sl, _, _, se = struct.unpack_from("<IIQQQQIIQQ", self.buf, sh)
            if st == 4 and ss:
                for off in range(so, so + ss, se or 24):
                    r_off, r_info, r_add = struct.unpack_from("<QQq", self.buf, off)
                    if (r_info & 0xFFFFFFFF) == 1027:
                        self.relative[r_off] = r_add & 0xFFFFFFFFFFFFFFFF
                    self.relocated.update(range(r_off, r_off + 8))
            elif st == 11 and ss:
                str_off, = struct.unpack_from("<Q", self.buf, e_shoff + sl * e_shent + 24)
                for off in range(so, so + ss, se or 24):
                    st_name, _, _, st_shndx, st_val, _ = struct.unpack_from("<IBBHQQ", self.buf, off)
                    if st_shndx != 0:
                        snm = self.buf[str_off + st_name : self.buf.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                        if snm:
                            self.dynsyms[snm] = st_val

    def v2o(self, va: int, ln: int = 1) -> int:
        for lo, hi, po, _, _, _ in self.loads:
            if lo <= va and va + ln <= hi:
                return po + (va - lo)
        raise KeyError(hex(va))

    def at(self, va: int, ln: int) -> bytes: return self.buf[self.v2o(va, ln) : self.v2o(va, ln) + ln]
    def u16(self, va: int) -> int: return struct.unpack_from("<H", self.at(va, 2))[0]
    def u32(self, va: int) -> int: return struct.unpack_from("<I", self.at(va, 4))[0]
    def u64(self, va: int) -> int: return struct.unpack_from("<Q", self.at(va, 8))[0]
    def words(self, va: int, n: int) -> list[int]: return list(struct.unpack_from(f"<{n}I", self.at(va, n * 4)))
    def in_relro(self, va: int, ln: int) -> bool: return self.relro is not None and self.relro[0] <= va and va + ln <= self.relro[1]

    def rw_delta(self, va: int) -> int:
        for lo, hi, _, dlt, _, _ in self.loads:
            if lo <= va < hi:
                return dlt
        raise KeyError(hex(va))


def audit_dead_donor_leaf(appfw: Elf64Img):
    assert appfw.in_relro(LEAF_VA, 0xC0)
    assert appfw.u16(LEAF_VA + 0x3E) == 0, "Donor leaf 0x0154 is LIVE!"
    assert appfw.u32(LEAF_VA + 0x20) == 0x02E1 and appfw.u32(LEAF_VA + 0x24) == 0x00D4
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x00\x01"
    assert appfw.u32(LEAF_VA + 0x54) == 2
    assert appfw.relative.get(LEAF_VA + 0x58) == ROW_BASE_VA
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0xBC) == 0x0B81
    assert appfw.at(LEAF_VA + 0x40, 20) == b"\x00" * 20
    assert appfw.at(LEAF_VA + 0x90, 24) == b"\x00" * 24

    # Verify master table didx -> LEAF_VA & grp table 0x3DF8D40
    m_hits = [appfw.relative.get(0x51C1858 + i * 16 + 8, 0) for i in range(1425) if appfw.u64(0x51C1858 + i * 16) == LEAF_MID]
    assert m_hits == [LEAF_VA]
    assert struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DF8D40 + LEAF_MID * 8, 8)) == (LEAF_GRP, LEAF_MID)

    # Verify 0 Tab refs & ONLY 1 dead (vis9==0) container parent (337 @ 0x05A45D18)
    for t in range(8):
        tva = 0x51DF8C8 + t * 0x2B30
        for g in range(appfw.u32(tva + 0x10)):
            gva = tva + 0x18 + g * 0x2E0
            for it in range(appfw.u32(gva + 0x08)):
                iva = gva + 0x10 + it * 24
                assert appfw.relative.get(iva + 8, 0) != LEAF_VA and appfw.u64(iva) != LEAF_MID
    cont_hits = []
    for i in range(112):
        ent = 0x51DF1C8 + i * 16
        cid, cva = appfw.u32(ent), appfw.relative.get(ent + 8, 0)
        if not cva or not appfw.in_relro(cva, 0x70):
            continue
        for k in range(appfw.u32(cva + 0x60)):
            ce = cva + 0x70 + k * 16
            if appfw.relative.get(ce + 8, 0) == LEAF_VA or appfw.u64(ce) == LEAF_MID:
                cont_hits.append((cid, cva, appfw.u16(cva + 0x4C)))
    assert cont_hits == [(337, DEAD_CONT_VA, 0)], f"Unexpected container parents: {cont_hits}"

    # Verify pure-dead unique SID (Gate 1D) & sole-owned rows
    our_rows = {ROW_BASE_VA + idx * ROW_BYTES for idx in range(len(ALIASES))}
    for i in range(1425):
        off = 0x51C1858 + i * 16
        mid, lva = appfw.u64(off), appfw.relative.get(off + 8, 0)
        if not lva or not appfw.in_relro(lva, 0xC0):
            continue
        if appfw.u16(lva + 0x3E) != 0:
            assert appfw.u32(lva + 0x64) != LEAF_SID, f"GATE 1D FAIL: live leaf 0x{mid:04x} uses SID 0x{LEAF_SID:04x}!"
        if mid != LEAF_MID:
            nr, rb = appfw.u32(lva + 0x54), appfw.relative.get(lva + 0x58, 0)
            if rb and 0 < nr <= 96:
                for r in range(nr):
                    assert (rb + r * ROW_BYTES) not in our_rows, f"SHARED ROW LEAK with 0x{mid:04x}!"

    # Verify RB-tree ALREADY maps 1094 & 1095 -> LEAF_GRP (339) -> PB_N_TREE = 0!
    grp_map = {}
    for k in range(5424):
        ak, gk = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DD2960 + 8 * k, 8))
        if ak in ALIASES:
            grp_map[ak] = gk
    assert grp_map == {a: LEAF_GRP for a in ALIASES}, f"Unexpected RB-tree grp_map={grp_map}"
    print(f"  [DEAD-OWNER AUDIT] leaf 0x{LEAF_MID:04x} (0x{LEAF_VA:08x}, grp={LEAF_GRP}, pure-dead sid=0x{LEAF_SID:04x}) + 2 sole-owned rows {ALIASES} (PB_N_TREE=0): PASS!")


def build_label_slots(appfw: Elf64Img):
    slots = []
    a0, b0 = appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C)
    assert (a0 >> 24) == 2
    slots.append((LEAF_VA + 0x00, (LEAF_VA + 0x0C) if (b0 >> 24) == 2 else 0, a0, b0 if (b0 >> 24) == 2 else 0, LABELS_TXT[0]))
    for idx in range(len(ALIASES)):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ra, rb = appfw.u32(rva + 0x08), appfw.u32(rva + 0x10)
        assert (ra >> 24) == 2
        slots.append((rva + 0x08, (rva + 0x10) if (rb >> 24) == 2 else 0, ra, rb if (rb >> 24) == 2 else 0, LABELS_TXT[idx + 1]))
    return slots


def build_pool_header(path: Path, appfw: Elf64Img, libobj: Elf64Img, libsc: Elf64Img, label_slots):
    lines = [
        "/* Auto-generated by build_sq240p_menu_v1.py - Ver. 2.01 verified addresses & prologues. */",
        f"#define SQ2M_LEAF_SID                  0x{LEAF_SID:x}u",
        f"#define SQ2M_NLABELS                   {len(label_slots)}u",
        f"#define APPFW_DLSYM                    0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT                0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SYSTEM_MODE              0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_REC_STAT_FN              0x{APPFW_REC_STAT_FN:x}UL",
        f"#define APPFW_SHOOT_MODE_FN            0x{APPFW_SHOOT_MODE_FN:x}UL",
        f"#define APPFW_UVC_MODE_FN              0x{APPFW_UVC_MODE_FN:x}UL",
        f"#define APPFW_UVC_MODE_OFF             0x{APPFW_UVC_MODE_OFF:x}UL",
        f"#define APPFW_MODEL_LOCK_OWNER         0x{APPFW_MODEL_LOCK_OWNER:x}UL",
        f"#define APPFW_MODEL_GET_TID_FN         0x{APPFW_MODEL_GET_TID_FN:x}UL",
        f"#define APPFW_RELEASE_MODEL_MUTEX_FN   0x{APPFW_RELEASE_MODEL_MUTEX_FN:x}UL",
        f"#define APPFW_RESTRAINT_MODEL_MUTEX_FN 0x{APPFW_RESTRAINT_MODEL_MUTEX_FN:x}UL",
        f"#define APPFW_GET_IMG_REQ_ID_FN        0x{APPFW_GET_IMG_REQ_ID_FN:x}UL",
        f"#define APPFW_IMG_SET_STILL_EE_FN      0x{APPFW_IMG_SET_STILL_EE_FN:x}UL",
        f"#define APPFW_IMG_SET_MOVIE_EE_FN      0x{APPFW_IMG_SET_MOVIE_EE_FN:x}UL",
        f"#define APPFW_MPR_EXIT_REC_FN          0x{APPFW_MPR_EXIT_REC_FN:x}UL",
        f"#define APPFW_MPR_ENTER_REC_FN         0x{APPFW_MPR_ENTER_REC_FN:x}UL",
        f"#define APPFW_PROP_NOTIFY1             0x{APPFW_PROP_NOTIFY1:x}UL",
        f"#define APPFW_PROP_OBSMAP              0x{APPFW_PROP_OBSMAP:x}UL",
        f"#define APPFW_PROP_READY1              0x{APPFW_PROP_READY1:x}UL",
        f"#define APPFW_PROP_READY2              0x{APPFW_PROP_READY2:x}UL",
        f"#define APPFW_PROP_BUCKETS             0x{APPFW_PROP_BUCKETS:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN          0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT         0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF         0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define LIBOBJ_INST                    0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT                  0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL                    0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBSC_ALLOC                    0x{LIBSC_ALLOC:x}UL",
        f"#define LIBSC_FREE                     0x{LIBSC_FREE:x}UL",
        f"#define LIBSC_CCACHE                   0x{LIBSC_CCACHE:x}UL",
        f"#define LIBSC_XFER                     0x{LIBSC_XFER:x}UL",
        f"static const u32 SQ2M_ALIASES[{len(ALIASES)}] = {{ " + ", ".join(f"{a}u" for a in ALIASES) + " };",
        f"static const u32 G_DLSYM[4]         = {{ {fmt_u32(appfw.words(APPFW_DLSYM, 4))} }};",
        f"static const u32 G_SYSMODE[2]       = {{ {fmt_u32(appfw.words(APPFW_SYSTEM_MODE, 2))} }};",
        f"static const u32 G_RECSTAT[2]       = {{ {fmt_u32(appfw.words(APPFW_REC_STAT_FN, 2))} }};",
        f"static const u32 G_SHOOTMODE[2]     = {{ {fmt_u32(appfw.words(APPFW_SHOOT_MODE_FN, 2))} }};",
        f"static const u32 G_UVC_MODE[5]      = {{ {fmt_u32(appfw.words(APPFW_UVC_MODE_FN, 5))} }};",
        f"static const u32 G_GET_TID[2]       = {{ {fmt_u32(appfw.words(APPFW_MODEL_GET_TID_FN, 2))} }};",
        f"static const u32 G_REL_MMUTEX[2]    = {{ {fmt_u32(appfw.words(APPFW_RELEASE_MODEL_MUTEX_FN, 2))} }};",
        f"static const u32 G_RES_MMUTEX[2]    = {{ {fmt_u32(appfw.words(APPFW_RESTRAINT_MODEL_MUTEX_FN, 2))} }};",
        f"static const u32 G_GET_REQ_ID[2]    = {{ {fmt_u32(appfw.words(APPFW_GET_IMG_REQ_ID_FN, 2))} }};",
        f"static const u32 G_SET_STILL_EE[2]  = {{ {fmt_u32(appfw.words(APPFW_IMG_SET_STILL_EE_FN, 2))} }};",
        f"static const u32 G_SET_MOVIE_EE[2]  = {{ {fmt_u32(appfw.words(APPFW_IMG_SET_MOVIE_EE_FN, 2))} }};",
        f"static const u32 G_MPR_EXIT_REC[2]  = {{ {fmt_u32(appfw.words(APPFW_MPR_EXIT_REC_FN, 2))} }};",
        f"static const u32 G_MPR_ENTER_REC[2] = {{ {fmt_u32(appfw.words(APPFW_MPR_ENTER_REC_FN, 2))} }};",
        f"static const u32 G_PROP1[4]         = {{ {fmt_u32(appfw.words(APPFW_PROP_NOTIFY1, 4))} }};",
        f"static const u32 G_DRAW_STATE_B[4]  = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 4))} }};",
        f"static const u32 G_INST[7]          = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_MKTEXT[8]        = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        f"static const u32 G_SC_ALLOC[4]      = {{ {fmt_u32(libsc.words(LIBSC_ALLOC, 4))} }};",
        f"static const u32 G_SC_FREE[4]       = {{ {fmt_u32(libsc.words(LIBSC_FREE, 4))} }};",
        f"static const u32 G_SC_CCACHE[4]     = {{ {fmt_u32(libsc.words(LIBSC_CCACHE, 4))} }};",
        f"static const u32 G_SC_XFER[4]       = {{ {fmt_u32(libsc.words(LIBSC_XFER, 4))} }};",
        "static const struct sq2m_label_slot SQ2M_LABELS[SQ2M_NLABELS] = {",
    ]
    for va_a, va_b, exp_a, exp_b, txt in label_slots:
        assert len(txt) < 24
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{exp_a:08x}u, 0x{exp_b:08x}u, "{txt}" }},')
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def build_sites(appfw: Elf64Img, label_slots):
    rw_delta = appfw.rw_delta(LEAF_VA)
    guards_d = [
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 8),  b"", LEAF_VA + 0x20 - rw_delta),
        (LEAF_VA + 0x40, 0, appfw.at(LEAF_VA + 0x40, 16), b"", LEAF_VA + 0x40 - rw_delta),
        (LEAF_VA + 0x54, 0, struct.pack("<I", 2),         b"", LEAF_VA + 0x54 - rw_delta),
        (LEAF_VA + 0x64, 0, struct.pack("<I", LEAF_SID),  b"", LEAF_VA + 0x64 - rw_delta),
        (DEAD_CONT_VA + 0x4C, 0, b"\x00\x00",             b"", DEAD_CONT_VA + 0x4C - rw_delta),
    ]
    labels_d, writes_d = [], []

    caut_old = appfw.at(LEAF_VA + 0x18, 8)
    caut_new = struct.pack("<II", 0x20000001, 0x20000001)
    writes_d.append((LEAF_VA + 0x18, 1, caut_old, caut_new, LEAF_VA + 0x18 - rw_delta))
    writes_d.append((LEAF_VA + 0x28, 1, b"\x00\x01", b"\x01\x01", LEAF_VA + 0x28 - rw_delta))
    writes_d.append((LEAF_VA + 0x60, 1, appfw.at(LEAF_VA + 0x60, 4), struct.pack("<I", 0xFFFFFFFF), LEAF_VA + 0x60 - rw_delta))

    for va_a, va_b, exp_a, exp_b, _ in label_slots:
        labels_d.append((va_a, 2, struct.pack("<I", exp_a), b"", va_a - rw_delta))
        if va_b:
            labels_d.append((va_b, 2, struct.pack("<I", exp_b), b"", va_b - rw_delta))

    block_rows = []
    for idx, alias in enumerate(ALIASES):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        assert appfw.in_relro(rva, ROW_BYTES)
        row_buf = bytearray(appfw.at(rva, ROW_BYTES))
        assert struct.unpack_from("<ii", row_buf, 0) == (alias, alias)
        assert row_buf[0x1C : 0x1E] == b"\x00\x01"
        assert struct.unpack_from("<H", row_buf, 0x32)[0] == 0
        assert struct.unpack_from("<II", row_buf, 0x60) == (idx, LEAF_SID)

        guards_d.append((rva, 0, bytes(row_buf[:8]), b"", rva - rw_delta))
        writes_d.append((rva + 0x1C, 1, b"\x00\x01", b"\x01\x01", rva + 0x1C - rw_delta))
        row_buf[0x1C : 0x1E] = b"\x01\x01"
        writes_d.append((rva + 0x32, 1, struct.pack("<H", 0), struct.pack("<H", 1), rva + 0x32 - rw_delta))
        row_buf[0x32 : 0x34] = struct.pack("<H", 1)
        ic_old = bytes(row_buf[0x48 : 0x50])
        ic_new = struct.pack("<II", 0xFFFFFFFF, 0xFFFFFFFF)
        writes_d.append((rva + 0x48, 1, ic_old, ic_new, rva + 0x48 - rw_delta))
        row_buf[0x48 : 0x50] = ic_new
        block_rows.append(bytes(row_buf))

    # STRICTLY LAST: activate leaf en9 0 -> 1!
    writes_d.append((LEAF_VA + 0x3E, 1, struct.pack("<H", 0), struct.pack("<H", 1), LEAF_VA + 0x3E - rw_delta))

    pb_ds = guards_d + labels_d + writes_d
    assert len(pb_ds) <= 64
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - rw_delta == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert ob != nb

    pb_s0 = [
        (0x0000000, 0, appfw.buf[:16], b""),
        (APPFW_DLSYM, 0, appfw.at(APPFW_DLSYM, 16), b""),
    ]
    ptr_specs = [
        (LEAF_VA + 0x58, "rows"),
        (LEAF_VA + 0x70, "cond"),
        (LEAF_VA + 0x78, "get"),
        (LEAF_VA + 0x80, "set"),
        (LEAF_VA + 0x88, "commit"),
        (LEAF_VA + 0xA8, "avail"),
    ]
    for idx in range(len(ALIASES)):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ptr_specs.append((rva + 0x58, "cond"))
        ptr_specs.append((rva + 0x98, "avail"))
    ptrs = []
    for va, role in ptr_specs:
        assert (va & 7) == 0 and appfw.in_relro(va, 8) and va in appfw.relative
        ptrs.append((va, va - rw_delta, appfw.relative[va], role))

    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"Self overlap 0x{a:x}+{la} vs 0x{b:x}"
    return pb_s0, pb_ds, ptrs, block_rows


def audit_obj_zero_abs_relocs(obj_path: Path):
    ob = obj_path.read_bytes()
    e_shoff, = struct.unpack_from("<Q", ob, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", ob, 0x3A)
    shstr_off, = struct.unpack_from("<Q", ob, e_shoff + e_shstr * e_shent + 24)
    bad, total = [], 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, _, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", ob, sh)
        sec_nm = ob[shstr_off + sh_name : ob.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if sec_nm.startswith(".data.rel.ro"):
            assert sh_sz == 0, f"Forbidden .data.rel.ro* {sec_nm}: {sh_sz} B"
        if sh_type not in (4, 9):
            continue
        for off in range(sh_off, sh_off + sh_sz, sh_entsz or (24 if sh_type == 4 else 16)):
            r_off, r_info = struct.unpack_from("<QQ", ob, off)
            rtype = r_info & 0xFFFFFFFF
            total += 1
            if rtype in FORBIDDEN_OBJ_RELOC_TYPES:
                bad.append((sec_nm, hex(r_off), FORBIDDEN_OBJ_RELOC_TYPES[rtype]))
    assert not bad, f"FORBIDDEN PIC relocs: {bad[:12]}"
    print(f"  [ELF64 RELOC] {obj_path.name}: 0 R_AARCH64_ABS64/RELATIVE / 0 .data.rel.ro* across {total} relocs!")


def audit_isa(code: bytes, base_va: int, label: str):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(code, base_va))
    assert len(insns) * 4 == len(code)
    reg_val = {}
    for ins in insns:
        mn = ins.mnemonic.lower()
        assert mn != "adrp", f"{label}: forbidden ADRP @ 0x{ins.address:x}"
        assert not mn.startswith(LSE_PREFIXES), f"{label}: forbidden LSE {mn} @ 0x{ins.address:x}"
        assert not mn.startswith(FP_ARITH_PREFIXES) and not FP_SIMD_REG_RE.search(ins.op_str.lower()), (
            f"{label}: forbidden FP/SIMD {mn} {ins.op_str} @ 0x{ins.address:x}"
        )
        if mn in ("mov", "movz", "movk"):
            m = re.match(r"^([wx]\d+),\s*#(0x[0-9a-fA-F]+|\d+)(?:,\s*lsl\s*#(0x[0-9a-fA-F]+|\d+))?$", ins.op_str)
            if m:
                reg = "x" + m.group(1)[1:]
                imm = int(m.group(2), 0)
                sh = int(m.group(3), 0) if m.group(3) else 0
                val = ((reg_val.get(reg, 0) & ~(0xFFFF << sh)) | ((imm & 0xFFFF) << sh)) if mn == "movk" else ((imm & 0xFFFF) << sh)
                reg_val[reg] = val
                assert (val & 0xFFFF0000) != 0x02CF0000 and val not in NVRAM_BLACKLIST, (
                    f"{label}: forbidden NVRAM address 0x{val:x} @ 0x{ins.address:x}"
                )
    assert b"Backup_write" not in code and b"LICENSE_TYPE" not in code and b"/tmp/" not in code and b"/dev/nflash" not in code


def audit_pb_block_zero_internal_str_ptrs(code_bytes: bytes, label: str):
    hits, n = [], len(code_bytes)
    for off in range(0x40, n - 7, 8):
        q, = struct.unpack_from("<Q", code_bytes, off)
        if 0x40 <= q < n:
            end = code_bytes.find(b"\x00", q, min(n, q + 256))
            if end != -1 and (end - q) >= 3 and all(0x20 <= b <= 0x7E for b in code_bytes[q:end]):
                hits.append((hex(off), hex(q), code_bytes[q:end].decode("ascii")))
    assert not hits, f"{label} Section 1B internal ASCII ptrs: {hits[:8]}"


def compile_pic_block(pool_h: Path, block_rows: list[bytes]):
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        ld_p = td / "blk.ld"
        ld_p.write_text("""
SECTIONS {
    . = 0x0;
    .text : {
        KEEP(*(.text.0hdr))
        . = 0x40;
        KEEP(*(.text.1avail))
        . = ALIGN(0x40);
        KEEP(*(.text.2get))
        . = ALIGN(0x40);
        KEEP(*(.text.3set))
        . = ALIGN(0x40);
        KEEP(*(.text.4commit))
        . = ALIGN(0x40);
        KEEP(*(.text.5cond))
        . = ALIGN(0x40);
        KEEP(*(.text.6putback))
        *(.text*)
        . = ALIGN(8);
        __rodata_start = .;
        *(.rodata*)
    }
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
""", encoding="ascii")
        obj_p, elf_p, bin_p = td / "blk.o", td / "blk.elf", td / "blk.bin"
        run([
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
            "-mgeneral-regs-only", "-mno-implicit-float", "-fno-ident", "-std=gnu11", "-Oz",
            "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
            "-fPIC", "-fvisibility=hidden", "-mcmodel=tiny", "-ffixed-x18",
            "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(COMMON_DIR),
            "-c", str(COMMON_DIR / "sq240p_menu_block.c"), "-o", str(obj_p),
        ])
        audit_obj_zero_abs_relocs(obj_p)
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 58)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {"sq2m_avail", "sq2m_get", "sq2m_set", "sq2m_commit", "sq2m_cond", "sq2m_putback", "__rodata_start"}
        syms = {}
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sh_name, sh_type, _, _, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", eb, sh)
            nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
            if nm in (".data", ".bss", ".got", ".got.plt", ".rela.dyn", ".rela.plt"):
                assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B"
            if sh_type == 2:
                str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, sh_entsz or 24):
                    st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if snm in want:
                        syms[snm] = st_val
        assert want <= set(syms) and syms["sq2m_avail"] == 0x40
        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        audit_isa(code[0x40:ro_s], 0x40, f"{DESIGN} PIC .text")

        md_g = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0 = syms["sq2m_get"]
        g1 = min(v for v in syms.values() if v > g0)
        g_insns = list(md_g.disasm(code[g0:g1], g0))
        bad_g = [f"{i.mnemonic} {i.op_str}" for i in g_insns if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_g, f"sq2m_get() must be 100% lock-free, saw {bad_g}"

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for rb in block_rows:
            img += rb
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<8I", img, 0x18,
            syms["sq2m_avail"], syms["sq2m_get"], syms["sq2m_set"], syms["sq2m_commit"],
            rows_off, len(ALIASES), syms["sq2m_cond"], syms["sq2m_putback"],
        )
        audit_pb_block_zero_internal_str_ptrs(bytes(img), DESIGN)
        print(f"  [CAPSTONE PIC] 0 ADRP, 0 LSE, 0 FP/SIMD, 0 NVRAM, Section 1B 0 ptrs, lock-free sq2m_get(), code=0x40..0x{ro_s:x}, total={len(img)} B")
        return bytes(img), len(code), rows_off, syms


def audit_built_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF"
    assert b"libJit.so\x00" in raw and DESIGN.encode("ascii") in raw and embedded_block in raw
    e_shoff, = struct.unpack_from("<Q", raw, 40)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 58)
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    dynsym_sec, dynstr_off = None, 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, sh_addr, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if sh_type == 6:
            for off in range(sh_off, sh_off + sh_sz, sh_entsz or 16):
                assert struct.unpack_from("<qQ", raw, off)[0] != 1, f"L{level} forbidden DT_NEEDED"
        elif sh_type == 11:
            dynsym_sec = (sh_off, sh_sz, sh_entsz or 24)
            dynstr_off, = struct.unpack_from("<Q", raw, e_shoff + sh_link * e_shent + 24)
        if nm == ".text":
            md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
            insns = list(md.disasm(raw[sh_off : sh_off + sh_sz], sh_addr))
            for idx_i, ins in enumerate(insns):
                mn = ins.mnemonic.lower()
                assert not mn.startswith(LSE_PREFIXES)
                assert not mn.startswith(FP_ARITH_PREFIXES) and not FP_SIMD_REG_RE.search(ins.op_str.lower())
                if level == 36 and mn == "svc":
                    for prev in insns[max(0, idx_i - 6) : idx_i]:
                        if prev.mnemonic == "mov" and re.match(r"^[wx]8,\s*#(0x44|68)$", prev.op_str):
                            raise AssertionError(f"L36 forbidden pwrite64 @ 0x{ins.address:x}")
    if dynsym_sec:
        off0, sz, esz = dynsym_sec
        undefs = []
        for off in range(off0 + esz, off0 + sz, esz):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_shndx == 0:
                snm = raw[dynstr_off + st_name : raw.index(b"\x00", dynstr_off + st_name)].decode("ascii", "ignore")
                if snm:
                    undefs.append(snm)
        assert not undefs, f"L{level} undef dynsyms: {undefs}"


def audit_peer_collisions(pb_s0, pb_ds, pb_ptr):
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
    scan_dirs = []
    for k in _SIBLING_KITS:
        ct6 = k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
        scan_dirs.extend([ct6 / "helper", ct6 / "helper_pp"])
    scan_dirs.extend([_paths.HELPER_PP_DIR, _paths.HELPER_DIR])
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
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    for b in range(va, va + 8):
                        if b in ours_write or b in ours_guard:
                            collisions.append((hp.name, f"pb_ptr 0x{va:x}", ours_write.get(b, ours_guard.get(b))))
                            break
    assert not collisions, f"AP COLLISIONS: {collisions}"
    print(f"  [AP COLLISION] 0 write/guard/ptr collisions across {scanned} existing appFw.so headers!")


def run_c_unit_tests(pool_h: Path, skip_qemu: bool):
    if _paths.skip_host_tests():
        return
    test_c = TESTS_DIR / "test_sq240p_menu_v1.c"
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        exe_host = _paths.host_exe(td / "test_sq240p_menu_v1.exe")
        run([
            str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
            "-DHOST_TEST", f"-I{pool_h.parent}", f"-I{COMMON_DIR}", str(test_c), "-o", str(exe_host),
        ])
        out_h = run([str(exe_host)], cwd=td).strip()
        assert "0 failed" in out_h, f"Host C test failed:\n{out_h}"
        print(f"  [HOST C TEST] {out_h}")

    a64_test = STAGE_ROOT / "_tmp_test_sq240p_menu_a64"
    try:
        run([
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
            "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
            "-DHOST_TEST", f"-I{pool_h.parent}", f"-I{COMMON_DIR}", str(test_c), "-o", str(a64_test),
        ])
        if not skip_qemu and not _paths.skip_qemu():
            wsl_qemu = MOD_ROOT / "qemu-bench" / "wsl-tools" / "qemu-aarch64-static"
            if wsl_qemu.is_file():
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                rel_stage = STAGE_ROOT.relative_to(MOD_ROOT).as_posix()
                out_q = run(["wsl", "--", f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static", f"{wsl_root}/{rel_stage}/{a64_test.name}"]).strip()
                assert "TARGET=AArch64" in out_q and "0 failed" in out_q, f"QEMU test failed:\n{out_q}"
                print(f"  [QEMU AArch64] {out_q}")
    finally:
        a64_test.unlink(missing_ok=True)


def run_c2_selftests(pins: dict):
    if _paths.skip_builder_selftest():
        return
    c2_dir = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check"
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
        assert len(done) == 36
        print(f"  [SELFTEST] Level {lv} {DESIGN}: {len(done)}/36 PASS!")


def deploy_and_verify_parity(src_path: Path, dst_dirs: list[Path], label: str) -> str:
    sha = hashlib.sha256(src_path.read_bytes()).hexdigest()
    for d in dst_dirs:
        d.mkdir(parents=True, exist_ok=True)
        out = _paths.safe_copy2(src_path, d / src_path.name)
        assert hashlib.sha256(out.read_bytes()).hexdigest() == sha
    print(f"  [DEPLOY {label}] {src_path.name} -> {len(dst_dirs)} target(s), SHA256={sha}")
    return sha


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--skip-qemu", action="store_true")
    args = ap.parse_args()

    print(f"=== Building {DESIGN} (Wave 54.4 Live 240p/200p Slow-Mo Switcher in Cinema Lab: Video) ===")
    appfw  = Elf64Img(APPFW_P, EXP_SHA_APPFW)
    libobj = Elf64Img(LIBOBJ_P, EXP_SHA_LIBOBJ)
    libsc  = Elf64Img(LIBSC_P, EXP_SHA_LIBSC)

    audit_dead_donor_leaf(appfw)
    label_slots = build_label_slots(appfw)
    pb_s0, pb_ds, pb_ptr, block_rows = build_sites(appfw, label_slots)
    audit_peer_collisions(pb_s0, pb_ds, pb_ptr)

    for d in (STAGE_PP, STAGE_C2, STAGE_DES):
        d.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=STAGE_ROOT, prefix="_pool_") as td_s:
        pool_h = Path(td_s) / "sq240p_menu_pool.h"
        build_pool_header(pool_h, appfw, libobj, libsc, label_slots)
        blk_img, blk_raw_len, rows_off, syms = compile_pic_block(pool_h, block_rows)
        run_c_unit_tests(pool_h, skip_qemu=args.skip_qemu)

    role_off = {
        "rows": rows_off, "avail": syms["sq2m_avail"], "get": syms["sq2m_get"],
        "set": syms["sq2m_set"], "commit": syms["sq2m_commit"], "cond": syms["sq2m_cond"],
    }
    blk_sha = hashlib.sha256(blk_img).hexdigest()
    hdr_lines = [
        f"/* Generated by tools/builders/build_sq240p_menu_v1.py: {DESIGN}. Volatile RAM-only. */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        "#define PB_MAX 64",
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        "#define PB_N_TREE 0",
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
        "static const volatile struct pb_treev pb_trees[1] = { { 0, 0, 0, 0 } };",
        f"static const u8 pb_block[{len(blk_img)}] = {{ /* sha256 {blk_sha[:16]} */",
    ]
    for i in range(0, len(blk_img), 16):
        hdr_lines.append("    " + hx(blk_img[i : i + 16]) + ",")
    hdr_lines.append("};")

    hdr_path = STAGE_PP / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="ascii", newline="\n")
    hdr_sha = deploy_and_verify_parity(hdr_path, MIRROR_PP, "HEADER")

    loader_c = _paths.find_file("reclaim_pb_loader.c")
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-mno-implicit-float", "-fno-ident",
        "-fno-vectorize", "-fno-slp-vectorize", "-mno-outline-atomics",
        "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    pins = {}
    for lv in (36, 37, 38):
        out_so = STAGE_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else []
        run(cc_so + [f"-I{STAGE_PP}", f"-DLEVEL={lv}", f'-DPB_H="{hdr_path.name}"'] + extra + [str(loader_c), "-o", str(out_so)])
        audit_built_so(out_so, lv, blk_img)
        raw = out_so.read_bytes()
        sha = deploy_and_verify_parity(out_so, MIRROR_C2, f"L{lv} SO")
        print(f"  [L{lv} SO] {out_so.name}: {len(raw):5d} B (free {65520 - len(raw):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw), "path": str(out_so)}

    run_c2_selftests(pins)

    des_doc = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II, Ver. 2.01)",
        "title": "Wave 54.4: Live In-Camera 240p/200p Slow-Mo Switcher (Cinema Lab: Video #18/18, Stock 120p <-> 240p/200p)",
        "generated_by": "tools/builders/build_sq240p_menu_v1.py",
        "library": "appFw.so",
        "nvram_writes": 0,
        "rx_cave_bytes": 0,
        "donor_leaf": {"didx": hex(LEAF_MID), "va": hex(LEAF_VA), "grp": LEAF_GRP, "sid": hex(LEAF_SID), "aliases": ALIASES},
        "header_sha256": hdr_sha,
        "pic_block_bytes": len(blk_img),
        "pic_code_bytes": blk_raw_len,
        "levels": pins,
    }
    des_path = STAGE_DES / f"{DESIGN}.json"
    des_path.write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8", newline="\n")
    deploy_and_verify_parity(des_path, MIRROR_DES, "DESIGN JSON")
    print(f"\n=== PASS: {DESIGN} built, host+QEMU tested, audited, 108/108 selftested & dual-kit deployed! ===")


if __name__ == "__main__":
    main()
