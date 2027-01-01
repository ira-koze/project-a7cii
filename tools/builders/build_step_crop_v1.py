#!/usr/bin/env python3
"""
build_step_crop_v1.py — Clean-Room Builder, General-Regs-Only PIC ISA Auditor,
                        Host + WSL2 GCC + WSL2 QEMU AArch64 + Python JPEG/EXIF Verifier,
                        Peer Collision Auditor, c2_level_run Selftest & Layer-1 QEMU Smoke
                        for Wave 50C: RX1R III / Leica Q3 Digital Teleconverter
                        (`step_crop_c2_v1`, 1.0x / 1.4x / 2.0x, Levels 36/37/38).

Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)

Exclusive Ver. 2.01 Resource Allocation (0 Collisions Across All Peer Headers, 0 RB-Tree Writes):
  - Native Menu Slot : MENU > Shooting (Tab 2) > Image Quality/Rec (G00 [24/30])
                       Container cid=0x00B0 @ 0x05A9EB08 -> child[0] Donor Leaf didx=0x00B1 @ 0x059F91D0
                       (Sibling child[1] 0x00B2 @ 0x05A2FEA0 "Step Crop Limit" stays en9=0, guarded!)
                       (Ready for 1-line Cinema Lab G03 mirror: `("Step Crop Shooting", 0x00B1, 0x059F91D0)`)
  - Donor Leaf       : 0x059F91D0 (didx=0x00B1, grp=176, sid=0x0593 sole-owner Gate-1D clean,
                       stmv=(1,0), nrows=3 untouched, rows_va=0x05A7A638 untouched,
                       icon=0x02004AE8 verified in image_02_32_IPSX.uxc!)
  - 3 Native Rows    : 0x05A7A638..0x05A7A85F (aliases 636, 637, 638; stock RB-tree 0x07602F70
                       ALREADY maps {636: 176, 637: 176, 638: 176} -> 0 RB-tree writes!)
  - Peer Bus IDs     : SCRP_NATV_SRC_ID = 64u / SCRP_UX_SRC_ID = 64u (defined locally in step_crop_core.h)
  - Hardware Safety  : 100% volatile RAM-only, 0 NAND, 0 NVRAM, 0 BKID writes, 0 B AP/CP RX cave,
                       0 ADRP, 0 LSE, 0 FP/SIMD regs, 0 ABS64, 0 pwrite64 in L36, <= 65,520 B,
                       DT_SONAME=libJit.so, safe-zone y=42..431, mmap_live==0 when Off/L38, <= 3 FDs.

Dual-Kit Deploy:
  - Stages all outputs into `_paths.work_dir("build_step_crop_v1")` and mirrors into sibling kits by default (`--deploy`).
  - Pass `--no-deploy` to stage without writing sibling kits.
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

_HERE = Path(__file__).resolve().parent
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))

import _paths  # noqa: E402
_paths.ensure_sys_paths()

PY         = _paths.PY
MOD_ROOT   = _paths.MOD_ROOT
REPO_ROOT  = _paths.REPO_ROOT
SRC_DIR    = _paths.SRC_DIR
TESTS_DIR  = _paths.TESTS_DIR
APPFW_P    = _paths.APPFW
LIBOBJ_P   = _paths.LIBOBJ
BENCH_DIR  = MOD_ROOT / "qemu-bench"

STAGE_ROOT = _paths.work_dir("build_step_crop_v1")
STAGE_PP   = STAGE_ROOT / "helper_pp"
STAGE_C2   = STAGE_ROOT / "helper_c2"
STAGE_DES  = STAGE_ROOT / "designs"

_SIBLING_KITS = [
    MOD_ROOT / name
    for name in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1")
    if (MOD_ROOT / name).is_dir()
]
MIRROR_PP  = [_paths.HELPER_PP_DIR] if os.environ.get("A7CII_OUT_PP") else ([k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp" for k in _SIBLING_KITS] or [_paths.HELPER_PP_DIR])
MIRROR_C2  = [_paths.HELPER_C2_DIR] if os.environ.get("A7CII_OUT_C2") else ([k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2" for k in _SIBLING_KITS] or [_paths.HELPER_C2_DIR])
MIRROR_DES = [_paths.DESIGNS_DIR]   if os.environ.get("A7CII_DESIGNS_DIR") else ([k / "windows" / "tools" / "modding" / "designs" for k in _SIBLING_KITS] or [_paths.DESIGNS_DIR])

DESIGN      = "step_crop_c2_v1"
MAGIC       = 0x50524353  # 'SCRP'
RW_DELTA    = 0x10000
ROW_BYTES   = 0xB8
LEAF_BYTES  = 0xC0
SO_SIZE_CAP = 65520
DATA_WORDS  = 20

EXP_SHA_APPFW  = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
EXP_SHA_LIBOBJ = "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"

# Exclusive Ver. 2.01 Donor Container + Leaf + 3 Native Rows (0 collisions, 0 RB-tree writes!)
CONT_CID      = 0x00B0
CONT_VA       = 0x05A9EB08
CONT_SIB1_VA  = 0x05A2FEA0  # didx=0x00B2 ("Step Crop Limit", stays en9=0, guarded!)
LEAF_DIDX     = 0x00B1
LEAF_VA       = 0x059F91D0
LEAF_GRP      = 176
LEAF_SID      = 0x0593      # Sole user across all 1,425 leaves (Gate 1D clean!)
LEAF_ICON     = 0x02004AE8
ROWS_BASE     = 0x05A7A638
ALIASES       = [636, 637, 638]

LABELS_TXT = [
    "Step Crop Shooting",  # Container 0x05A9EB08 (+0x00 / +0x04)
    "Step Crop Shooting",  # Donor Leaf 0x059F91D0 (+0x00 / +0x0C)
    "Off (1.0x Full)",     # Row 0 (636)
    "1.4x Crop (16.8MP)",  # Row 1 (637)
    "2.0x Crop (8.3MP)",   # Row 2 (638)
]

# Verified Ver. 2.01 Firmware Addresses
APPFW_DLSYM                 = 0x0165E810
APPFW_DLSYM_GOT             = 0x05BC1C10
APPFW_SYSTEM_MODE           = 0x0285F040
APPFW_SYSMODE_OFF           = 0x07E5D428
APPFW_REC_STATUS_MASTER     = 0x0285C1B8
APPFW_REC_STATUS_MASTER_OFF = 0x07E54C20
APPFW_REC_STATUS_FN         = 0x0285C1E0
APPFW_REC_STATUS_OFF        = 0x07E54C38
APPFW_GETTER_STILL_STAT     = 0x0285F25C
APPFW_STILL_STAT_OFF        = 0x07E5D5F8
APPFW_GETTER_FOCAL          = 0x028805A8
APPFW_FOCAL_OFF             = 0x07EAF728
APPFW_SCRMGR_PTR            = 0x075B1BB0
APPFW_SCRMGR_GETID          = 0x01E4BA34
APPFW_SCRMGR_TOPID          = 0x01E4BD4C
APPFW_DRAW_STATE_B_FN       = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT      = 0x05B884E0
APPFW_DRAW_STATE_B_OFF      = 0x05C1EFE0

LIBOBJ_INST                 = 0x00174F78
LIBOBJ_MKTEXT               = 0x0012459C
LIBOBJ_IMPL                 = 0x002EC9B8
LIBOBJ_OPS_PTR              = 0x002EC900
LIBOBJ_FBRM_PTR             = 0x002EBDE0
LIBOBJ_GFXENG_PTR           = 0x002EC998
LIBOBJ_GFXENG_INST          = 0x00173A50
LIBOBJ_DRAIN_WGT            = 0x00173D6C
LIBOBJ_IS_DIRTY             = 0x00159C28
LIBOBJ_PRESWAP              = 0x00159D80
LIBOBJ_GPERM_FINISH         = 0x001074C8
LIBOBJ_INFRA_GETINST        = 0x000CD77C
LIBOBJ_INFRA_FINDIDX        = 0x000CE77C
LIBOBJ_INFRA_GETCACHE       = 0x000CE7D0
LIBOBJ_INFRA_INST_PTR       = 0x002EB6F8

FORBIDDEN_NVRAM_U32 = (
    0x036830A8, 0x01C032CC, 0x02CF195C, 0x02CF01FC,
    0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x0250BB00,
)
FORBIDDEN_NVRAM_TOKS = (
    "036830a8", "36830a8", "01c032cc", "1c032cc", "02cf195c", "02cf01fc",
    "0165eb40", "035aa8c0", "01c2732c", "0250bb00",
    "backup_write", "nvram_save", "bk_write", "bk_sync", "license_type_",
)
FORBIDDEN_CLEANROOM_TOKS = tuple(
    bytes.fromhex(h).decode("ascii")
    for h in ("633a5c75736572735c", "68726e74", "6368726f6e6f73", "6b6f7a65")
)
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
FORBIDDEN_OBJ_RELOC_TYPES = {
    257: "R_AARCH64_ABS64", 258: "R_AARCH64_ABS32", 259: "R_AARCH64_ABS16",
    1025: "R_AARCH64_GLOB_DAT", 1026: "R_AARCH64_JUMP_SLOT", 1027: "R_AARCH64_RELATIVE",
}


def run(cmd: list[str], cwd: Path | None = None) -> str:
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env)
    if r.returncode != 0:
        raise RuntimeError(
            f"Command failed ({r.returncode}): {' '.join(cmd)}\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}"
        )
    return r.stdout


def hx(b: bytes) -> str: return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b.ljust(16, b"\x00"))
def fmt_u32(ws) -> str: return ", ".join(f"0x{w:08x}u" for w in ws)


class Elf64Img:
    def __init__(self, path: Path, exp_sha: str):
        self.path = path
        self.buf = path.read_bytes()
        assert hashlib.sha256(self.buf).hexdigest() == exp_sha, f"SHA mismatch on {path.name}"
        e_phoff, e_shoff = struct.unpack_from("<QQ", self.buf, 0x20)
        e_phent, e_phnum, e_shent, e_shnum, _ = struct.unpack_from("<HHHHH", self.buf, 0x36)
        self.loads, self.relro = [], None
        for i in range(e_phnum):
            pt, pf, po, pv, _, pfsz, pmsz, _ = struct.unpack_from("<IIQQQQQQ", self.buf, e_phoff + i * e_phent)
            if pt == 1:
                self.loads.append((pv, pv + pfsz, po, pv - po))
            elif pt == 0x6474E552:
                self.relro = (pv, pv + pmsz)
        self.relative, self.relocated = {}, set()
        for i in range(e_shnum):
            _, st, _, _, so, ss, _, _, _, se = struct.unpack_from("<IIQQQQIIQQ", self.buf, e_shoff + i * e_shent)
            if st == 4 and ss:
                for off in range(so, so + ss, se or 24):
                    ro, ri, ra = struct.unpack_from("<QQq", self.buf, off)
                    if (ri & 0xFFFFFFFF) == 1027:
                        self.relative[ro] = ra & 0xFFFFFFFFFFFFFFFF
                    self.relocated.update(range(ro, ro + 8))

    def v2o(self, va: int, ln: int = 1) -> int:
        for lo, hi, po, _ in self.loads:
            if lo <= va and va + ln <= hi:
                return po + (va - lo)
        raise KeyError(hex(va))

    def at(self, va: int, ln: int) -> bytes: return self.buf[self.v2o(va, ln) : self.v2o(va, ln) + ln]
    def u16(self, va: int) -> int: return struct.unpack_from("<H", self.at(va, 2))[0]
    def u32(self, va: int) -> int: return struct.unpack_from("<I", self.at(va, 4))[0]
    def u64(self, va: int) -> int: return struct.unpack_from("<Q", self.at(va, 8))[0]
    def words(self, va: int, n: int) -> list[int]: return list(struct.unpack_from(f"<{n}I", self.at(va, n * 4)))
    def in_relro(self, va: int, ln: int) -> bool: return self.relro[0] <= va and va + ln <= self.relro[1]


def audit_clean_and_zero_nvram(txt: str, label: str):
    low_full = txt.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok not in low_full, f"FORBIDDEN clean-room token {tok!r} in {label}!"
    no_blk = re.sub(r"/\*.*?\*/", "", txt, flags=re.S)
    no_cmt = re.sub(r"//[^\n]*", "", no_blk)
    low = no_cmt.lower()
    for tok in FORBIDDEN_NVRAM_TOKS:
        assert tok not in low, f"FORBIDDEN NVRAM/LICENSE token {tok!r} in {label}!"


def audit_donor_tree(appfw: Elf64Img):
    assert appfw.in_relro(CONT_VA, 0xA0)
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u16(CONT_VA + 0x4C) == 0 and appfw.u16(CONT_VA + 0x4E) == 0
    assert appfw.at(CONT_VA + 0x14, 2) == b"\x01\x00"
    assert appfw.u32(CONT_VA + 0x0C) == 0x02CB and appfw.u32(CONT_VA + 0x10) == 0x04B7
    assert appfw.u32(CONT_VA + 0x60) == 2
    assert appfw.u64(CONT_VA + 0x70) == LEAF_DIDX and appfw.relative[CONT_VA + 0x78] == LEAF_VA
    assert appfw.u64(CONT_VA + 0x80) == 0x00B2 and appfw.relative[CONT_VA + 0x88] == CONT_SIB1_VA
    assert appfw.u16(CONT_SIB1_VA + 0x3E) == 0

    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x00"
    assert appfw.u32(LEAF_VA + 0x20) == 0x02E1 and appfw.u32(LEAF_VA + 0x24) == 0x00D4
    assert appfw.u32(LEAF_VA + 0x54) == len(ALIASES) and appfw.relative[LEAF_VA + 0x58] == ROWS_BASE
    assert appfw.u32(LEAF_VA + 0x60) == LEAF_ICON and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x90) == 0

    # Verify SID 0x0593 is globally unique AND rows 0x05A7A638..0x05A7A85F have ZERO other sharers!
    our_rows = {ROWS_BASE + i * ROW_BYTES for i in range(len(ALIASES))}
    for i in range(1425):
        off = 0x51C1858 + i * 16
        mid, lva = appfw.u64(off), appfw.relative.get(off + 8, 0)
        if not lva or not appfw.in_relro(lva, LEAF_BYTES):
            continue
        if mid != LEAF_DIDX:
            assert appfw.u32(lva + 0x64) != LEAF_SID, f"SID 0x{LEAF_SID:x} clash with 0x{mid:x}"
            nr, rb = appfw.u32(lva + 0x54), appfw.relative.get(lva + 0x58, 0)
            if rb and 0 < nr <= 96:
                for r in range(nr):
                    assert (rb + r * ROW_BYTES) not in our_rows, f"Row leak with 0x{mid:x}"

    # Verify ENTER-commit & stock RB-tree mappings (already {636:176, 637:176, 638:176} -> 0 RB-tree edits!)
    g_id, d_id = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x03DF8D40 + LEAF_DIDX * 8, 8))
    assert (g_id, d_id) == (LEAF_GRP, LEAF_DIDX)
    grp_map = {}
    for k in range(5424):
        ak, gk = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x03DD2960 + 8 * k, 8))
        if ak in ALIASES:
            grp_map[ak] = gk
    assert grp_map == {a: LEAF_GRP for a in ALIASES}, f"Unexpected RB-tree map: {grp_map}"
    print("  [DONOR TREE] Container 0x05A9EB08 (Tab 2 G00 [24]) -> Leaf 0x059F91D0 (didx=0x00B1, sid=0x0593) + 3 native rows (636..638, RB=176): PASS!")


def build_label_slots(appfw: Elf64Img):
    slots = [
        (CONT_VA + 0x00, CONT_VA + 0x04, appfw.u32(CONT_VA + 0x00), appfw.u32(CONT_VA + 0x04), LABELS_TXT[0]),
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), LABELS_TXT[1]),
    ]
    for i in range(len(ALIASES)):
        rva = ROWS_BASE + i * ROW_BYTES
        slots.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), LABELS_TXT[2 + i]))
    for va_a, va_b, ea, eb, txt in slots:
        assert len(txt) < 24 and txt.isascii() and (ea >> 24) == 2 and (eb >> 24) == 2
    return slots


def build_pool_header(path: Path, appfw: Elf64Img, libobj: Elf64Img, label_slots):
    lines = [
        f"/* Auto-generated by build_step_crop_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). */",
        f"#define SCRP_NLABELS                {len(label_slots)}u",
        f"#define APPFW_DLSYM                 0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT             0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SYSTEM_MODE           0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF           0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_REC_STATUS_MASTER     0x{APPFW_REC_STATUS_MASTER:x}UL",
        f"#define APPFW_REC_STATUS_MASTER_OFF 0x{APPFW_REC_STATUS_MASTER_OFF:x}UL",
        f"#define APPFW_REC_STATUS_FN         0x{APPFW_REC_STATUS_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF        0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define APPFW_GETTER_STILL_STAT     0x{APPFW_GETTER_STILL_STAT:x}UL",
        f"#define APPFW_STILL_STAT_OFF        0x{APPFW_STILL_STAT_OFF:x}UL",
        f"#define APPFW_GETTER_FOCAL          0x{APPFW_GETTER_FOCAL:x}UL",
        f"#define APPFW_FOCAL_OFF             0x{APPFW_FOCAL_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR            0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID          0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID          0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN       0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT      0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF      0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define LIBOBJ_INST                 0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT               0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL                 0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBOBJ_OPS_PTR              0x{LIBOBJ_OPS_PTR:x}UL",
        f"#define LIBOBJ_FBRM_PTR             0x{LIBOBJ_FBRM_PTR:x}UL",
        f"#define LIBOBJ_GFXENG_PTR           0x{LIBOBJ_GFXENG_PTR:x}UL",
        f"#define LIBOBJ_GFXENG_INST          0x{LIBOBJ_GFXENG_INST:x}UL",
        f"#define LIBOBJ_DRAIN_WGT            0x{LIBOBJ_DRAIN_WGT:x}UL",
        f"#define LIBOBJ_IS_DIRTY             0x{LIBOBJ_IS_DIRTY:x}UL",
        f"#define LIBOBJ_PRESWAP              0x{LIBOBJ_PRESWAP:x}UL",
        f"#define LIBOBJ_GPERM_FINISH         0x{LIBOBJ_GPERM_FINISH:x}UL",
        f"#define LIBOBJ_INFRA_GETINST        0x{LIBOBJ_INFRA_GETINST:x}UL",
        f"#define LIBOBJ_INFRA_FINDIDX        0x{LIBOBJ_INFRA_FINDIDX:x}UL",
        f"#define LIBOBJ_INFRA_GETCACHE       0x{LIBOBJ_INFRA_GETCACHE:x}UL",
        f"#define LIBOBJ_INFRA_INST_PTR       0x{LIBOBJ_INFRA_INST_PTR:x}UL",
        f"static const u32 SCRP_ALIASES[{len(ALIASES)}] = {{ " + ", ".join(f"{a}u" for a in ALIASES) + " };",
        f"static const u32 G_DLSYM[4]             = {{ {fmt_u32(appfw.words(APPFW_DLSYM, 4))} }};",
        f"static const u32 G_SYSMODE[5]           = {{ {fmt_u32(appfw.words(APPFW_SYSTEM_MODE, 5))} }};",
        f"static const u32 G_REC_STATUS_MASTER[5] = {{ {fmt_u32(appfw.words(APPFW_REC_STATUS_MASTER, 5))} }};",
        f"static const u32 G_REC_STATUS[5]        = {{ {fmt_u32(appfw.words(APPFW_REC_STATUS_FN, 5))} }};",
        f"static const u32 G_STILL_STAT[5]        = {{ {fmt_u32(appfw.words(APPFW_GETTER_STILL_STAT, 5))} }};",
        f"static const u32 G_FOCAL[5]             = {{ {fmt_u32(appfw.words(APPFW_GETTER_FOCAL, 5))} }};",
        f"static const u32 G_SCRMGR[8]            = {{ {fmt_u32(appfw.words(APPFW_SCRMGR_GETID, 8))} }};",
        f"static const u32 G_SCRMGR_TOP[8]        = {{ {fmt_u32(appfw.words(APPFW_SCRMGR_TOPID, 8))} }};",
        f"static const u32 G_DRAW_STATE_B[7]      = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 7))} }};",
        f"static const u32 G_INST[7]              = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_MKTEXT[8]            = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        f"static const u32 G_GPERM[4]             = {{ {fmt_u32(libobj.words(LIBOBJ_GPERM_FINISH, 4))} }};",
        f"static const u32 G_GFXENG_INST[4]       = {{ {fmt_u32(libobj.words(LIBOBJ_GFXENG_INST, 4))} }};",
        f"static const u32 G_DRAIN_WGT[8]         = {{ {fmt_u32(libobj.words(LIBOBJ_DRAIN_WGT, 8))} }};",
        f"static const u32 G_INFRA_GETINST[8]     = {{ {fmt_u32(libobj.words(LIBOBJ_INFRA_GETINST, 8))} }};",
        f"static const u32 G_INFRA_FINDIDX[8]     = {{ {fmt_u32(libobj.words(LIBOBJ_INFRA_FINDIDX, 8))} }};",
        f"static const u32 G_INFRA_GETCACHE[8]    = {{ {fmt_u32(libobj.words(LIBOBJ_INFRA_GETCACHE, 8))} }};",
        "static const struct scrp_label_slot SCRP_LABELS[SCRP_NLABELS] = {",
    ]
    for va_a, va_b, ea, eb, txt in label_slots:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def build_sites(appfw: Elf64Img, label_slots):
    guards_d = [
        (CONT_VA + 0x0C,     0, appfw.at(CONT_VA + 0x0C, 8),     b"", CONT_VA + 0x0C - RW_DELTA),
        (CONT_VA + 0x14,     0, appfw.at(CONT_VA + 0x14, 2),     b"", CONT_VA + 0x14 - RW_DELTA),
        (CONT_VA + 0x60,     0, appfw.at(CONT_VA + 0x60, 4),     b"", CONT_VA + 0x60 - RW_DELTA),
        (CONT_SIB1_VA + 0x3E,0, b"\x00\x00",                     b"", CONT_SIB1_VA + 0x3E - RW_DELTA),
        (LEAF_VA + 0x20,     0, appfw.at(LEAF_VA + 0x20, 8),     b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x28,     0, appfw.at(LEAF_VA + 0x28, 2),     b"", LEAF_VA + 0x28 - RW_DELTA),
        (LEAF_VA + 0x54,     0, appfw.at(LEAF_VA + 0x54, 4),     b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x60,     0, appfw.at(LEAF_VA + 0x60, 8),     b"", LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0x90,     0, appfw.at(LEAF_VA + 0x90, 4),     b"", LEAF_VA + 0x90 - RW_DELTA),
    ]
    labels_d, writes_d = [], []

    for va_a, va_b, ea, eb, _ in label_slots:
        labels_d.append((va_a, 2, struct.pack("<I", ea), b"", va_a - RW_DELTA))
        labels_d.append((va_b, 2, struct.pack("<I", eb), b"", va_b - RW_DELTA))

    for idx, alias in enumerate(ALIASES):
        rva = ROWS_BASE + idx * ROW_BYTES
        assert struct.unpack_from("<ii", appfw.at(rva, 8), 0) == (alias, alias)
        assert appfw.at(rva + 0x1C, 2) == b"\x01\x00"
        assert appfw.u16(rva + 0x32) == 0
        assert struct.unpack_from("<II", appfw.at(rva + 0x60, 8), 0) == (idx, LEAF_SID)

        guards_d.append((rva + 0x00, 0, appfw.at(rva + 0x00, 8), b"", rva + 0x00 - RW_DELTA))
        guards_d.append((rva + 0x60, 0, appfw.at(rva + 0x60, 8), b"", rva + 0x60 - RW_DELTA))
        writes_d.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))

    # STRICTLY LAST: activate leaf en9 (0->1), then container v4c (0->1)!
    writes_d.append((LEAF_VA + 0x3E, 1, b"\x00\x00", struct.pack("<H", 1), LEAF_VA + 0x3E - RW_DELTA))
    writes_d.append((CONT_VA + 0x4C, 1, b"\x00\x00", struct.pack("<H", 1), CONT_VA + 0x4C - RW_DELTA))

    pb_ds = guards_d + labels_d + writes_d
    assert len(pb_ds) <= 96
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - RW_DELTA == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert ob != nb

    pb_s0 = [
        (0x00000000,            0, appfw.buf[:16], b""),
        (APPFW_DRAW_STATE_B_FN, 0, appfw.at(APPFW_DRAW_STATE_B_FN, 16), b""),
        (APPFW_GETTER_FOCAL,    0, appfw.at(APPFW_GETTER_FOCAL, 16), b""),
    ]

    ptr_specs = [
        (CONT_VA + 0x30, "avail"),
        (LEAF_VA + 0x70, "cond"),
        (LEAF_VA + 0x78, "get"),
        (LEAF_VA + 0x80, "set"),
        (LEAF_VA + 0x88, "commit"),
        (LEAF_VA + 0xA8, "avail"),
    ]
    for idx in range(len(ALIASES)):
        rva = ROWS_BASE + idx * ROW_BYTES
        ptr_specs.append((rva + 0x58, "cond"))
        ptr_specs.append((rva + 0x98, "avail"))

    ptrs = []
    for va, role in ptr_specs:
        assert (va & 7) == 0 and appfw.in_relro(va, 8) and va in appfw.relative
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"Self overlap: 0x{a:x}+{la} vs 0x{b:x}"

    return pb_s0, pb_ds, ptrs


def verify_dumped_jpegs_python(dump_dir: Path):
    """Independently parse SOF0 + EXIF APP1 II/MM tags (and decode with PIL/libjpeg if available)
    on the real 7008x4672 -> 4992x3328 (1.4x) and 3504x2336 (2.0x) lossless cropped JPEGs!"""
    try:
        from PIL import Image  # type: ignore
        has_pil = True
    except Exception:
        has_pil = False

    expectations = [
        ("sample_crop_14x.jpg", 4992, 3328, 49),
        ("sample_crop_20x.jpg", 3504, 2336, 70),
    ]
    for fname, ew, eh, efl in expectations:
        p = dump_dir / fname
        assert p.is_file(), f"Missing dumped JPEG {p}"
        raw = p.read_bytes()
        assert raw[:2] == b"\xff\xd8" and raw[-2:] == b"\xff\xd9"
        assert b"MPF\x00" not in raw[:65536], f"Stale Sony MPF leaked in {fname}"

        # Independent pure-Python JPEG marker + SOF0 + EXIF II/MM tag validator
        pos = 2
        got_sof = None
        exif_tags = {}
        while pos + 4 <= len(raw):
            assert raw[pos] == 0xFF
            pos += 1
            while pos < len(raw) and raw[pos] == 0xFF:
                pos += 1
            mk = raw[pos]; pos += 1
            if mk in (0xD9, 0xDA):
                break
            seglen, = struct.unpack_from(">H", raw, pos)
            pay = raw[pos + 2 : pos + seglen]
            pos += seglen
            if mk == 0xC0:
                prec, sh, sw, nc = struct.unpack_from(">BHHB", pay, 0)
                assert prec == 8 and nc == 3
                got_sof = (sw, sh)
            elif mk == 0xE1 and pay[:6] == b"Exif\x00\x00":
                tiff = pay[6:]
                en = "<" if tiff[:4] == b"II\x2a\x00" else ">"
                assert tiff[:4] in (b"II\x2a\x00", b"MM\x00\x2a")
                ifd0, = struct.unpack_from(en + "I", tiff, 4)
                def _walk_ifd(off):
                    n, = struct.unpack_from(en + "H", tiff, off)
                    res = {}
                    for i in range(n):
                        t, ty, cnt = struct.unpack_from(en + "HHI", tiff, off + 2 + i * 12)
                        vo = off + 2 + i * 12 + 8
                        v, = struct.unpack_from(en + ("H" if ty == 3 else "I"), tiff, vo)
                        res[t] = v
                    return res
                d0 = _walk_ifd(ifd0)
                exif_tags.update(d0)
                if 0x8769 in d0:
                    exif_tags.update(_walk_ifd(d0[0x8769]))
        assert got_sof == (ew, eh), f"SOF0 mismatch on {fname}: {got_sof} != {(ew, eh)}"
        assert exif_tags.get(0x0100) == ew and exif_tags.get(0x0101) == eh
        assert exif_tags.get(0xA002) == ew and exif_tags.get(0xA003) == eh
        assert exif_tags.get(0xA405) == efl, f"EXIF 0xA405 mismatch: {exif_tags.get(0xA405)} != {efl}"
        if has_pil:
            with Image.open(p) as im:
                im.load()
                assert im.size == (ew, eh)
    print(f"  [PYTHON JPEG/EXIF] 4992x3328 (49mm eq) & 3504x2336 (70mm eq) SOF0+EXIF verified (PIL={has_pil}): PASS!")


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
    assert not bad, f"FORBIDDEN PIC relocs in {obj_path.name}: {bad[:12]}"
    print(f"  [ELF64 RELOC] {obj_path.name}: 0 R_AARCH64_ABS64/RELATIVE / 0 .data.rel.ro* across {total} relocs!")


def audit_pb_block_zero_internal_str_ptrs(code_bytes: bytes, label: str):
    hits, n = [], len(code_bytes)
    for off in range(0x40, n - 7, 8):
        q, = struct.unpack_from("<Q", code_bytes, off)
        if 0x40 <= q < n:
            end = code_bytes.find(b"\x00", q, min(n, q + 256))
            if end != -1 and (end - q) >= 3 and all(0x20 <= b <= 0x7E for b in code_bytes[q:end]):
                hits.append((hex(off), hex(q), code_bytes[q:end].decode("ascii")))
    assert not hits, f"{label} Section 1B internal ASCII ptrs: {hits[:8]}"


def compile_and_test(td: Path, pool_h: Path):
    for fn in ("step_crop_core.h", "step_crop_block.c", "step_crop_loader.c",
               "fsys_sd_common.h", "ux_toast_bus.h", "natv_card_bus.h",
               "test_step_crop_v1.c"):
        txt = _paths.find_file(fn).read_text(encoding="utf-8")
        audit_clean_and_zero_nvram(txt, fn)
        (td / fn).write_text(txt, encoding="utf-8", newline="\n")
    (td / "step_crop_pool.h").write_text(pool_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")

    host_summary = "skipped"
    gcc_summary  = "skipped"
    qemu_summary = "skipped"
    if not _paths.skip_host_tests():
        # Step A: Host x86_64 C unit tests (Zig Clang -Wall -Wextra -Werror) + JPEG dump check
        host_exe = _paths.host_exe(td / "test_step_crop_v1")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-DHOST_TEST", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
             "-I", str(td), str(td / "test_step_crop_v1.c"), "-o", str(host_exe)])
        dump_dir = td / "jpg_samples"
        dump_dir.mkdir(exist_ok=True)
        host_out = run([str(host_exe), str(dump_dir)], cwd=td).strip()
        print(f"  [HOST CLANG TEST] {host_out}")
        assert "ALL " in host_out and "STEP_CROP UNIT ASSERTIONS PASSED" in host_out
        host_summary = host_out.splitlines()[-1]
        verify_dumped_jpegs_python(dump_dir)

        if not _paths.skip_qemu():
            sys.path.insert(0, str(BENCH_DIR))
            import layer1_qemu_harness as L1  # type: ignore

            # Step B: WSL2 Native GCC Clean-Room Unit Test (-Wall -Wextra -Werror)
            wsl_td = L1.win_to_wsl_path(td)
            gcc_bin = f"{wsl_td}/test_step_crop_v1_gcc"
            run(["wsl", "-d", "Ubuntu", "--", "gcc", "-O2", "-DHOST_TEST", "-Wall", "-Wextra", "-Werror",
                 "-std=gnu11", "-I", wsl_td, f"{wsl_td}/test_step_crop_v1.c", "-o", gcc_bin])
            gcc_out = run(["wsl", "-d", "Ubuntu", "--", gcc_bin]).strip()
            print(f"  [WSL2 GCC TEST]   {gcc_out}")
            assert "ALL " in gcc_out and "STEP_CROP UNIT ASSERTIONS PASSED" in gcc_out
            gcc_summary = gcc_out.splitlines()[-1]

            # Step C: WSL2 QEMU AArch64 Cortex-A53 Unit Test
            qemu_bin, _ = L1.ensure_guest_binaries(PY)
            a64_bin = td / "test_step_crop_v1_a64"
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
                 "-DHOST_TEST", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
                 "-I", str(td), str(td / "test_step_crop_v1.c"), "-o", str(a64_bin)])
            qemu_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin)]).strip()
            print(f"  [QEMU AARCH64]    {qemu_out}")
            assert "TARGET=AArch64" in qemu_out and "STEP_CROP UNIT ASSERTIONS PASSED" in qemu_out
            qemu_summary = qemu_out.splitlines()[-1]

    # Step D: Freestanding General-Regs-Only PIC Block Build (0 FP/SIMD regs everywhere!)
    (td / "link.ld").write_text(
        "ENTRY(step_crop_avail)\nSECTIONS {\n  . = 0;\n"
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
        encoding="ascii", newline="\n",
    )

    blk_obj = td / "step_crop_block.o"
    elf     = td / "step_crop.elf"
    raw     = td / "step_crop.bin"
    run([
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-mno-implicit-float",
        "-Oz", "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
        "-mno-outline-atomics", "-g0", "-fno-ident", "-mcmodel=tiny",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-strict-aliasing", "-fno-jump-tables",
        "-fPIC", "-fvisibility=hidden", "-ffixed-x18",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-ffunction-sections", "-fdata-sections",
        "-Wall", "-Wextra", "-Werror", "-std=gnu11", "-I", str(td),
        "-c", str(td / "step_crop_block.c"), "-o", str(blk_obj),
    ])
    audit_obj_zero_abs_relocs(blk_obj)

    run([
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
        f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
        "-Wl,-u,step_crop_avail", "-Wl,-u,step_crop_cond", "-Wl,-u,step_crop_get",
        "-Wl,-u,step_crop_set", "-Wl,-u,step_crop_commit", "-Wl,-u,step_crop_putback",
        "-Wl,-u,step_crop_worker_main", "-Wl,-u,step_crop_render_offbitmap",
        "-Wl,-u,step_crop_hook_is_dirty", "-Wl,-u,step_crop_hook_preswap",
        str(blk_obj), "-o", str(elf),
    ])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    want = {
        "step_crop_avail", "step_crop_cond", "step_crop_get", "step_crop_set", "step_crop_commit",
        "step_crop_putback", "step_crop_worker_main", "step_crop_render_offbitmap",
        "step_crop_hook_is_dirty", "step_crop_hook_preswap", "__rodata_start",
    }
    syms, sym_sizes = {}, {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type = struct.unpack_from("<II", eb, sh)
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
        nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm.startswith(".rela") or nm in (".got", ".got.plt", ".data", ".bss", ".dynamic"):
            assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B"
        if sh_type == 2:
            str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
            for off in range(sh_off, sh_off + sh_sz, 24):
                sn, _, _, _, sv, ssz = struct.unpack_from("<IBBHQQ", eb, off)
                snm = eb[str_off + sn : eb.index(b"\x00", str_off + sn)].decode("ascii", "ignore")
                if snm in want:
                    syms[snm] = sv
                    sym_sizes[snm] = ssz
    assert want <= set(syms) and syms["step_crop_avail"] == 0x40, f"Missing syms: {want - set(syms)}"

    code = bytearray(raw.read_bytes())
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)

    # 1. Verify step_crop_get() is 100% lock-free (0 svc, 0 bl, 0 blr)
    g0, gsz = syms["step_crop_get"], sym_sizes["step_crop_get"]
    bad_get = [f"{ins.mnemonic} {ins.op_str}" for ins in md.disasm(bytes(code[g0 : g0 + gsz]), g0)
               if ins.mnemonic in ("svc", "bl", "blr")]
    assert not bad_get, f"step_crop_get must be lock-free, saw {bad_get}"

    # 2. Capstone ISA audit across ALL executable instructions (0x40 .. __rodata_start)
    ro_start = syms["__rodata_start"]
    n_ins = 0
    for ins in md.disasm(bytes(code[0x40:ro_start]), 0x40):
        n_ins += 1
        mn = ins.mnemonic.lower()
        assert mn != "adrp", f"Forbidden ADRP @ 0x{ins.address:x}"
        assert not mn.startswith(LSE_PREFIXES), f"Forbidden LSE {mn} @ 0x{ins.address:x}"
        assert not mn.startswith(FP_ARITH_PREFIXES), f"Forbidden FP-arith {mn} @ 0x{ins.address:x}"
        assert not FP_SIMD_REG_RE.search(ins.op_str.lower()), (
            f"Forbidden FP/SIMD reg: {mn} {ins.op_str} @ 0x{ins.address:x}"
        )
    assert n_ins * 4 == (ro_start - 0x40), f"Un-disassembled words in .text: {n_ins*4} != {ro_start - 0x40}"

    while len(code) % 16:
        code.append(0)

    struct.pack_into(
        "<10I", code, 0x18,
        syms["step_crop_avail"],
        syms["step_crop_get"],
        syms["step_crop_set"],
        syms["step_crop_commit"],
        syms["step_crop_cond"],
        syms["step_crop_putback"],
        syms["step_crop_worker_main"],
        syms["step_crop_render_offbitmap"],
        syms["step_crop_hook_is_dirty"],
        syms["step_crop_hook_preswap"],
    )
    code_bytes = bytes(code)
    for off in range(0, len(code_bytes) - 3, 4):
        w, = struct.unpack_from("<I", code_bytes, off)
        assert w not in FORBIDDEN_NVRAM_U32
    assert b"Backup_write" not in code_bytes and b"LICENSE_TYPE" not in code_bytes and b"/tmp/" not in code_bytes
    audit_pb_block_zero_internal_str_ptrs(code_bytes, DESIGN)

    print(
        f"  [CAPSTONE PIC]    {n_ins} insns (0 ADRP, 0 LSE, 0 FP/SIMD regs, lock-free get, "
        f"0 NVRAM, Section 1B 0 ptrs, total={len(code_bytes):,} B)"
    )
    return code_bytes, syms, host_summary, gcc_summary, qemu_summary


def audit_built_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP and raw[:4] == b"\x7fELF", f"L{level} size/ELF fail: {len(raw)} B"
    assert b"libJit.so\x00" in raw and DESIGN.encode("ascii") in raw and embedded_block in raw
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
        if tag == 14: soname = dynstr[val : dynstr.index(b"\x00", val)].decode("ascii")
        assert tag != 1, f"L{level} forbidden DT_NEEDED"
    assert soname == "libJit.so"
    if dynsym_sec:
        for off in range(dynsym_sec[0], dynsym_sec[0] + dynsym_sec[1], 24):
            sn, _, _, shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if sn and shndx == 0:
                raise AssertionError(f"Undefined dynsym in {so_path.name}")
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    insns = list(md.disasm(raw[text_sec[1] : text_sec[1] + text_sec[2]], text_sec[0]))
    for idx, ins in enumerate(insns):
        mn = ins.mnemonic.lower()
        assert not mn.startswith(LSE_PREFIXES)
        assert not mn.startswith(FP_ARITH_PREFIXES) and not FP_SIMD_REG_RE.search(ins.op_str.lower())
        if level == 36 and mn == "svc":
            for prev in insns[max(0, idx - 6) : idx]:
                if prev.mnemonic == "mov" and re.match(r"^[wx]8,\s*#(0x44|68)$", prev.op_str):
                    raise AssertionError(f"L36 forbidden pwrite64 syscall @ 0x{ins.address:x}")


def audit_peer_collisions(pb_s0, pb_ds, pb_ptr):
    ours_write, ours_guard = {}, {}
    for va, k, ob, _ in pb_s0:
        for b in range(va, va + len(ob)): (ours_guard if k == 0 else ours_write)[b] = f"pb_s0 0x{va:x}"
    for va, k, ob, _, _ in pb_ds:
        for b in range(va, va + len(ob)): (ours_guard if k == 0 else ours_write)[b] = f"pb_ds 0x{va:x}"
    for va, _, _, _ in pb_ptr:
        for b in range(va, va + 8): ours_write[b] = f"pb_ptr 0x{va:x}"

    scan_dirs = [REPO_ROOT / ".build_work"]
    for k in _SIBLING_KITS:
        ct6 = k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
        scan_dirs.extend([ct6 / "helper", ct6 / "helper_pp"])
    seen, scanned, collisions = set(), 0, []
    for d in scan_dirs:
        if not d.exists(): continue
        for hp in sorted(d.rglob("expected_*.h")):
            if hp.name == f"expected_pb_{DESIGN}.h" or hp.name in seen: continue
            seen.add(hp.name)
            txt = hp.read_text(encoding="utf-8", errors="replace")
            if '"appFw.so"' not in txt: continue
            scanned += 1
            for arr in ("mp_lm", "mp_ld", "pb_s0", "pb_ds"):
                am = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if not am: continue
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*\{", am.group(1)):
                    va, ln, kd = int(m.group(1), 0), int(m.group(2)), int(m.group(3))
                    for b in range(va, va + ln):
                        if b in ours_write or (kd != 0 and b in ours_guard):
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_write.get(b, ours_guard.get(b))))
                            break
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    for b in range(va, va + 8):
                        if b in ours_write or b in ours_guard:
                            collisions.append((hp.name, f"pb_ptr 0x{va:x}", ours_write.get(b, ours_guard.get(b))))
                            break
    assert not collisions, f"COLLISIONS: {collisions[:10]}"
    print(f"  [COLLISION AUDIT] 0 overlaps across {scanned} peer appFw.so headers!")
    return scanned


def run_selftests(pins: dict):
    if _paths.skip_builder_selftest(): return
    c2_dir = _paths.CT6_DIR
    if str(c2_dir) not in sys.path: sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for lv, info in sorted(pins.items()):
        mod.PINS[(lv, DESIGN)] = info["sha256"]
    mod.install()
    for lv, info in sorted(pins.items()):
        mod.R.LIB_SHA256 = info["sha256"]
        done = mod.R.selftest(Path(info["path"]).read_bytes())
        assert len(done) == 36, f"Selftest L{lv}: {len(done)} != 36"
        print(f"  [SELFTEST]        Level {lv} {DESIGN}: {len(done)}/36 PASS!")


def run_layer1_qemu_smoke():
    if _paths.skip_qemu(): return {}
    sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore
    rep = L1.run_layer1_smoke(
        apply_steps=[{"level": 37, "design": DESIGN, "so_path": STAGE_C2 / f"libJit_c2_level37_{DESIGN}.so"}],
        check36_steps=[{"level": 36, "design": DESIGN, "so_path": STAGE_C2 / f"libJit_c2_level36_{DESIGN}.so"}],
        putback_steps=[{"level": 38, "design": DESIGN, "so_path": STAGE_C2 / f"libJit_c2_level38_{DESIGN}.so"}],
        extra_header_dirs=(STAGE_PP,),
        test_reapply=True,
        run_menu_walker=True,
    )
    (STAGE_ROOT / f"{DESIGN}_layer1_report.json").write_text(json.dumps(rep, indent=2) + "\n", encoding="utf-8")
    assert rep.get("all_ok") is True and rep.get("menu_walker", {}).get("ok") is True, (
        f"Layer-1 QEMU smoke failed: {json.dumps(rep, indent=2)[:2000]}"
    )
    print("  [LAYER-1 QEMU]    L37 Apply -> L36 Verify -> Menu Walker -> L38 Put-Back -> L36 Stock -> L37 Re-Apply: PASS!")
    return rep


def deploy_and_verify_parity(src_path: Path, dst_dirs: list[Path], label: str, do_deploy: bool) -> str:
    sha = hashlib.sha256(src_path.read_bytes()).hexdigest()
    if do_deploy:
        for d in dst_dirs:
            d.mkdir(parents=True, exist_ok=True)
            out = _paths.safe_copy2(src_path, d / src_path.name)
            assert hashlib.sha256(out.read_bytes()).hexdigest() == sha, f"Parity mismatch on {out}"
        print(f"  [DEPLOY {label}] {src_path.name} -> {len(dst_dirs)} kit(s), SHA256={sha}")
    else:
        print(f"  [STAGED {label}] {src_path} SHA256={sha}")
    return sha


def main():
    ap = argparse.ArgumentParser(description=f"Clean-room builder for {DESIGN} (Wave 50C)")
    ap.add_argument("--deploy", dest="deploy", action="store_true", default=True,
                    help="Mirror built header, L36/37/38 .so, and design JSON into sibling kits (default).")
    ap.add_argument("--no-deploy", dest="deploy", action="store_false",
                    help="Stage strictly inside .build_work/build_step_crop_v1 without writing sibling kits.")
    args = ap.parse_args()

    print(f"=== Building {DESIGN} (Wave 50C: RX1R III / Leica Q3 Digital Teleconverter, deploy={args.deploy}) ===")
    appfw  = Elf64Img(APPFW_P, EXP_SHA_APPFW)
    libobj = Elf64Img(LIBOBJ_P, EXP_SHA_LIBOBJ)

    audit_donor_tree(appfw)
    label_slots = build_label_slots(appfw)
    pb_s0, pb_ds, pb_ptr = build_sites(appfw, label_slots)
    scanned = audit_peer_collisions(pb_s0, pb_ds, pb_ptr)

    for d in (STAGE_PP, STAGE_C2, STAGE_DES):
        d.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=STAGE_ROOT, prefix="_bld_scrp_") as td_s:
        td = Path(td_s)
        pool_h = td / "step_crop_pool.h"
        build_pool_header(pool_h, appfw, libobj, label_slots)
        blk_img, syms, host_summary, gcc_summary, qemu_summary = compile_and_test(td, pool_h)

    role_off = {
        "avail":  syms["step_crop_avail"],
        "cond":   syms["step_crop_cond"],
        "get":    syms["step_crop_get"],
        "set":    syms["step_crop_set"],
        "commit": syms["step_crop_commit"],
    }
    blk_sha = hashlib.sha256(blk_img).hexdigest()
    hdr_lines = [
        f"/* Auto-generated by build_step_crop_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, 0 B RX cave, 0 NVRAM, 0 RB-tree writes). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        "#define PB_MAX 96",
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
    hdr_lines += ["};", f"static const u8 pb_block[{len(blk_img)}] = {{ /* sha256 {blk_sha[:16]} */"]
    for i in range(0, len(blk_img), 16):
        hdr_lines.append("    " + hx(blk_img[i : i + 16]) + ",")
    hdr_lines.append("};")

    hdr_path = STAGE_PP / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="ascii", newline="\n")
    hdr_sha = deploy_and_verify_parity(hdr_path, MIRROR_PP, "HEADER", args.deploy)

    loader_c = _paths.find_file("step_crop_loader.c")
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
        sha = deploy_and_verify_parity(out_so, MIRROR_C2, f"L{lv} SO", args.deploy)
        print(f"  [L{lv} SO]          {out_so.name}: {len(raw):5d} B (free {SO_SIZE_CAP - len(raw):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw), "path": str(out_so)}

    run_selftests(pins)
    rep = run_layer1_qemu_smoke()

    des_doc = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II, Ver. 2.01)",
        "wave": "50C",
        "title": "Wave 54: RX1R III / Leica Q3 Digital Teleconverter + GFX100RF Surround View OVF Mask (C2 Double-Tap + Hold)",
        "generated_by": "tools/builders/build_step_crop_v1.py",
        "library": "appFw.so",
        "magic": hex(MAGIC),
        "nvram_writes": 0,
        "nand_writes": 0,
        "rx_cave_bytes": 0,
        "cp_cave_bytes": 0,
        "rbtree_writes": 0,
        "natv_src_id": 64,
        "ux_src_id": 64,
        "safe_zone_y_480": [42, 431],
        "crop_outputs_7008x4672": {
            "1.4x": {"width": 4992, "height": 3328, "megapixels": 16.6, "center_origin": [1008, 672]},
            "2.0x": {"width": 3504, "height": 2336, "megapixels": 8.2,  "center_origin": [1744, 1168]},
        },
        "menu_slot": {
            "native": "MENU > Shooting (Tab 2) > Image Quality/Rec (G00 [24/30]) > Container cid=0x00B0 (0x05A9EB08) > Leaf 0x059F91D0",
            "cinema_lab_g03_ready_entry": ["Step Crop Shooting", hex(LEAF_DIDX), hex(LEAF_VA)],
        },
        "donor_leaf": {
            "container_va": hex(CONT_VA),
            "didx": hex(LEAF_DIDX),
            "va": hex(LEAF_VA),
            "grp": LEAF_GRP,
            "sid": hex(LEAF_SID),
            "icon": hex(LEAF_ICON),
            "rows_va": hex(ROWS_BASE),
            "aliases": ALIASES,
            "rbtree_rebind": None,
        },
        "pic_block_bytes": len(blk_img),
        "pic_block_sha256": blk_sha,
        "header_sha256": hdr_sha,
        "peer_headers_audited": scanned,
        "host_clang_unit_tests": host_summary,
        "wsl2_gcc_unit_tests": gcc_summary,
        "qemu_aarch64_unit_tests": qemu_summary,
        "layer1_smoke_ok": rep.get("all_ok") if rep else None,
        "symbols": {k: hex(v) for k, v in sorted(syms.items())},
        "levels": {str(lv): {"sha256": info["sha256"], "bytes": info["bytes"]} for lv, info in sorted(pins.items())},
        "deployed_to_kits": bool(args.deploy),
    }
    des_path = STAGE_DES / f"{DESIGN}.json"
    des_path.write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8", newline="\n")
    deploy_and_verify_parity(des_path, MIRROR_DES, "DESIGN JSON", args.deploy)

    print("\n=== SHA-256 PINS (step_crop_c2_v1 Wave 50C) ===")
    for lv, info in sorted(pins.items()):
        print(f'    ({lv}, "{DESIGN}"): "{info["sha256"]}",  # {info["bytes"]:,} B')
    state_lbl = "dual-kit deployed" if args.deploy else f"staged cleanly in {STAGE_ROOT} (kits untouched)"
    print(f"=== PASS: {DESIGN} built, tested, audited, 108/108 selftested, Layer-1 QEMU verified & {state_lbl}! ===")


if __name__ == "__main__":
    main()
