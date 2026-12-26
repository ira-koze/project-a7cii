#!/usr/bin/env python3
"""Clean-Room Builder for Wave 38:
AF Pro & Melanin-Safe Face AE Tuning (`af_pro_tune_c2_v1`, `--af-pro`, Levels 36/37/38).

Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 paid Sony commercial licenses,
0 R_AARCH64_ABS64 / Section 1B internal ASCII ptrs, 0 ADRP, 0 ARMv8.1 LSE,
0 FP-arith, 0 pwrite64 in L36, <= 65,520 B, DT_SONAME=libJit.so, 0 DT_NEEDED).

Exclusive Ver. 2.01 Donor Allocation (Wave 29 100% Dead-Parent + 100% Orphan-Row Pattern):
  - Donor Leaf : didx = 0x00A1, LEAF_VA = 0x05A28368, grp = 160 (in 0x3DF8D40), sid = 0x0585,
                 en9 = 0 -> 1, 0 Tab 0..7 refs, sole parent cid = 0x00A0 has vis4c = 0 & vis4e = 0,
                 scr = (0x02E1, 0x04B7) native, stmv = [0,1] -> [1,1], nrows = 4 -> 6,
                 stock rows @ 0x05AC3A40 untouched (rows_ptr -> pb_block shadow copy).
  - Dead Rows  : 6 100%-orphan sole-owned rows from didx = 0x05F6 (0x059BDA38..0x059BDDD0,
                 aliases 5195..5200, 0 parent containers, 0 Tab refs, pb_trees 1512 -> 160).
  - 0 byte overlap across all 277 KIT/TEST headers + Wave 38 peers (`0x002A`).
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
KIT_TOOLS  = _paths.UPSTREAM_DIR / "windows" / "tools"
APPFW_P    = _paths.APPFW
LIBOBJ_P   = _paths.LIBOBJ

STAGE_ROOT = REPO_ROOT / ".build_work" / "build_af_pro_tune_v1"
STAGE_HLP  = STAGE_ROOT / "helper"
STAGE_PP   = STAGE_ROOT / "helper_pp"
STAGE_C2   = STAGE_ROOT / "helper_c2"
STAGE_DES  = STAGE_ROOT / "designs"

DESIGN = "af_pro_tune_c2_v1"

EXP_SHA_APPFW  = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
EXP_SHA_LIBOBJ = "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"

# Exclusive 100% dead-parent Ver. 2.01 donor leaf 0x00A1 (0x05A28368, grp=160, parent 0x00A0 vis4c=0/vis4e=0)
# paired with 6 100%-orphan sole-owned dead rows from didx=0x05F6 (0x059BDA38..0x059BDDD0, aliases 5195..5200)
LEAF_MID        = 0x00A1
LEAF_VA         = 0x05A28368
LEAF_GRP        = 160
LEAF_SID        = 0x0585
STOCK_NROWS     = 4
STOCK_ROWS_VA   = 0x05AC3A40
ROW_OWNER_MID   = 0x05F6
ROW_OWNER_VA    = 0x05A44A08
ROW_OWNER_NROWS = 6
LEAF_RBTREE_OLD = 1512
ROW_BASE_VA     = 0x059BDA38
ROW_BYTES       = 0xB8
ALIASES         = [5195, 5196, 5197, 5198, 5199, 5200]
DATA_WORDS      = 20

LABELS_TXT = [
    "AF Pro & Face-AE",   # Leaf title (+0x00 / +0x0C)
    "Off",                # Row 0 (5195): exact stock restore
    "AF-C Sports Lock",   # Row 1 (5196)
    "Melanin-Safe AE+AF", # Row 2 (5197)
    "Low-Light Dim-Face", # Row 3 (5198)
    "Cinema Rack Smooth", # Row 4 (5199)
    "Anti-Hunt + HUD",    # Row 5 (5200)
]

# Verified Ver. 2.01 appFw.so & libObj.so infrastructure VAs
APPFW_DLSYM            = 0x0165E810
APPFW_DLSYM_GOT        = 0x05BC1C10
APPFW_SCRMGR_PTR       = 0x075B1BB0
APPFW_SCRMGR_GETID     = 0x01E4BA34
APPFW_SCRMGR_TOPID     = 0x01E4BD4C
APPFW_DRAW_STATE_B_FN  = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x05B884E0
APPFW_DRAW_STATE_B_OFF = 0x05C1EFE0
APPFW_CETUS_SUB_ID     = 0x0352D794
APPFW_PRM_LOCK         = 0x02E06CC0
APPFW_PRM_UNLOCK       = 0x02E068CC
APPFW_PRM_MIRROR       = 0x02506FF0
APPFW_PRM_NOTIFY       = 0x02506218
APPFW_FACETRK_GETINST  = 0x035A60CC
APPFW_FACETRK_UPDATE   = 0x035A7088
APPFW_FACETRK_GUARD    = 0x0955D6C0
APPFW_FACETRK_MGR_PTR  = 0x0955D6E0

# 11 Disassembly-verified Ver. 2.01 mutex-wrapped 0-NVRAM Cetus IPCs
# (name, pid_id, wrapper_va, inner_va, uipc_or_helper_bl_va, expected_uipc_or_helper_tgt)
APPFW_PIDS = (
    ("PID_40B3", 0x40B3, 0x034CD408, 0x03541D2C, 0x03541D9C, 0x035358B8),  # STILL_AF_SENSIBILITY
    ("PID_40B6", 0x40B6, 0x034CCF88, 0x03542B40, 0x03542BD8, 0x035358B8),  # MOVIE_AF_DRIVE_SPEED
    ("PID_40A1", 0x40A1, 0x034CD288, 0x03542010, 0x03542080, 0x035358B8),  # MOVIE_AF_SENSIBILITY
    ("PID_4062", 0x4062, 0x034CCEC8, 0x03542BF4, 0x03542C60, 0x035358B8),  # PRIORITY_SETUP_AF_RELEASE
    ("PID_4101", 0x4101, 0x034CD248, 0x03542098, 0x03542108, 0x035358B8),  # AF_PRIORITY_IRIS_DRIVE_MODE
    ("PID_40E9", 0x40E9, 0x034CC788, 0x035437AC, 0x0354381C, 0x035358B8),  # FACE_AE_MODE
    ("PID_4010", 0x4010, 0x034CC488, 0x03543F5C, 0x03543FD4, 0x035358B8),  # DRO_LEVEL
    ("PID_4002", 0x4002, 0x034CD488, 0x03541CA4, 0x03541D10, 0x035358B8),  # AF_LIGHT
    ("PID_40E8", 0x40E8, 0x034CC308, 0x035445CC, 0x03544750, 0x03544584),  # FACE_AF_MODE (-> 0x3544584 -> 0x35358B8)
    ("PID_408C", 0x408C, 0x034CF788, 0x03544328, 0x03544398, 0x035358B8),  # FACE_PRIORITY_TRACKING_MODE
    ("PID_406F", 0x406F, 0x034CC508, 0x03543E38, 0x03543EB0, 0x035358B8),  # FOCUS_HOLD_MODE
)

# 21 Disassembly-verified 5-insn Ver. 2.01 PRM getters
APPFW_GETTERS = (
    ("SYSMODE",        0x0285F040, 0x07E5D428),
    ("RECSTAT_MASTER", 0x0285C1B8, 0x07E54C20),
    ("RECSTAT",        0x0285C1E0, 0x07E54C38),
    ("FOCUS_MODE",     0x02869764, 0x07E706C0),
    ("FOCUS_HOLD",     0x0285C460, 0x07E55CA0),
    ("AF_LOCK",        0x02860828, 0x07E65760),
    ("EYE_LOCK",       0x02860878, 0x07E657B0),
    ("TRACK_STAT",     0x02861A44, 0x07E668E8),
    ("TRACK_ACTIVE",   0x02879D2C, 0x07E81F98),
    ("FOCUS_DIST",     0x0287A8B8, 0x07E829D8),
    ("STILL_AF_SENS",  0x02874A60, 0x07E7B628),
    ("MOVIE_AF_SPEED", 0x02874AD8, 0x07E7B688),
    ("MOVIE_AF_SENS",  0x02874AB0, 0x07E7B668),
    ("AF_S_PRIO",      0x02874948, 0x07E7B538),
    ("AF_C_PRIO",      0x02874970, 0x07E7B558),
    ("IRIS_DRIVE",     0x02873BB4, 0x07E7AA48),
    ("FACE_AE_MULTI",  0x02874998, 0x07E7B578),
    ("DRO_MODE",       0x02868A44, 0x07E6F9A8),
    ("DRO_LEVEL",      0x02868A80, 0x07E6F9D0),
    ("AF_ILLUM",       0x02874B28, 0x07E7B6C8),
    ("FACE_AF_MODE",   0x0286C5C8, 0x07E72E88),
)

LIBOBJ_INST   = 0x00174F78
LIBOBJ_MKTEXT = 0x0012459C
LIBOBJ_IMPL   = 0x002EC9B8

LSE_PREFIXES = (
    "cas", "swp", "ldadd", "ldclr", "ldeor", "ldset",
    "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset",
    "stsmax", "stsmin", "stumax", "stumin",
)
FP_ARITH_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
    "fneg", "fabs", "fsqrt", "fcmp", "fccmp", "fcsel", "fcvt", "scvtf", "ucvtf",
    "frint", "fmin", "fmax", "fmla", "fmls",
)
FP_SIMD_REG_RE = re.compile(r"\b[vqdshb](?:[0-9]|[12][0-9]|3[01])\b")
NVRAM_BLACKLIST = {
    0x02CF3400, 0x02CF34B0, 0x02CF3840, 0x02CF3A60,
    0x02CF4760, 0x02CF49F0, 0x02CF6718, 0x02CF6F00,
    0x0165EA20, 0x0165EA30, 0x0165EA40,
    0x036830A8, 0x01C032CC, 0x02CF195C, 0x02CF01FC,
    0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x0250BB00,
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


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    return hx(b + b"\x00" * (16 - len(b)))


def fmt_u32(ws: list[int]) -> str:
    return ", ".join(f"0x{w:08x}u" for w in ws)


class Elf64Img:
    def __init__(self, path: Path, exp_sha: str | None = None):
        self.path = path
        self.buf = path.read_bytes()
        self.sha = hashlib.sha256(self.buf).hexdigest()
        if exp_sha:
            assert self.sha == exp_sha, f"{path.name} SHA mismatch: {self.sha} != {exp_sha}"
        assert self.buf[:5] == b"\x7fELF\x02" and self.buf[5] == 1
        e_phoff, e_shoff = struct.unpack_from("<QQ", self.buf, 0x20)
        e_phent, e_phnum, e_shent, e_shnum, _ = struct.unpack_from("<HHHHH", self.buf, 0x36)
        self.loads = []
        self.relro = None
        for i in range(e_phnum):
            ph = e_phoff + i * e_phent
            pt, pf, po, pv, _, pfsz, pmsz, _ = struct.unpack_from("<IIQQQQQQ", self.buf, ph)
            if pt == 1:
                self.loads.append((pv, pv + pfsz, po, pv - po, pf, pmsz))
            elif pt == 0x6474E552:
                self.relro = (pv, pv + pmsz)
        self.relative = {}
        self.relocated = set()
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            _, st, _, _, so, ss, _, _, _, se = struct.unpack_from("<IIQQQQIIQQ", self.buf, sh)
            if st == 4 and ss:
                step = se or 24
                for r_off, r_info, r_add in struct.iter_unpack("<QQq", memoryview(self.buf)[so : so + ss]):
                    if (r_info & 0xFFFFFFFF) == 1027:
                        self.relative[r_off] = r_add & 0xFFFFFFFFFFFFFFFF
                    for b in range(r_off, r_off + 8):
                        self.relocated.add(b)

    def v2o(self, va: int, ln: int = 1) -> int:
        for lo, hi, po, _, _, _ in self.loads:
            if lo <= va and va + ln <= hi:
                return po + (va - lo)
        raise KeyError(f"VA 0x{va:x}+{ln} not in PT_LOAD of {self.path.name}")

    def at(self, va: int, ln: int) -> bytes:
        o = self.v2o(va, ln)
        return self.buf[o : o + ln]

    def u16(self, va: int) -> int: return struct.unpack_from("<H", self.at(va, 2))[0]
    def u32(self, va: int) -> int: return struct.unpack_from("<I", self.at(va, 4))[0]
    def u64(self, va: int) -> int: return struct.unpack_from("<Q", self.at(va, 8))[0]
    def words(self, va: int, n: int) -> list[int]: return list(struct.unpack_from(f"<{n}I", self.at(va, n * 4)))
    def in_relro(self, va: int, ln: int) -> bool: return self.relro is not None and self.relro[0] <= va and va + ln <= self.relro[1]

    def rw_delta(self, va: int) -> int:
        for lo, hi, _, dlt, _, _ in self.loads:
            if lo <= va < hi:
                return dlt
        raise KeyError(f"No PT_LOAD for 0x{va:x}")


def assert_bl(elf: Elf64Img, call_va: int, exp_tgt: int, name: str):
    w = elf.u32(call_va)
    assert (w & 0xFC000000) == 0x94000000, f"{name}: not BL @ 0x{call_va:x}"
    imm = w & 0x03FFFFFF
    if imm & 0x02000000:
        imm -= 0x04000000
    got = call_va + imm * 4
    assert got == exp_tgt, f"{name} @ 0x{call_va:x}: BL 0x{got:x} != 0x{exp_tgt:x}"


def verify_ver201_abis(appfw: Elf64Img):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)

    # 1. Verify all 21 5-insn Ver. 2.01 PRM getters
    for name, fn_va, exp_ram in APPFW_GETTERS:
        insns = list(md.disasm(appfw.at(fn_va, 20), fn_va))
        assert len(insns) == 5 and insns[4].mnemonic == "ret", f"{name}: bad getter @ 0x{fn_va:x}"
        regs = {}
        for ins in insns[:4]:
            if ins.mnemonic in ("adrp", "mov"):
                rd, im = [x.strip() for x in ins.op_str.split(",")]
                regs[rd] = int(im.lstrip("#"), 0)
            elif ins.mnemonic == "add":
                p = [x.strip() for x in ins.op_str.split(",")]
                if p[2].startswith("#"):
                    im = int(p[2].lstrip("#"), 0)
                    if len(p) == 4 and p[3].startswith("lsl #"):
                        im <<= int(p[3].split("#")[1], 0)
                    regs[p[0]] = regs[p[1]] + im
                else:
                    regs[p[0]] = regs[p[1]] + regs[p[2]]
            else:
                raise AssertionError(f"{name}: unexpected insn {ins.mnemonic} {ins.op_str}")
        assert regs.get("x0") == exp_ram, f"{name}: resolved 0x{regs.get('x0', 0):x} != 0x{exp_ram:x}"

    # 2. Verify all 11 mutex-wrapped 0-NVRAM Cetus IPCs
    for nm, pid_id, wva, iva, bl_uipc, exp_uipc in APPFW_PIDS:
        assert_bl(appfw, wva + 0x28, iva, f"{nm} wrapper->inner BL")
        assert_bl(appfw, bl_uipc, exp_uipc, f"{nm} inner->UIPC BL")
        found_pid = False
        for ins in md.disasm(appfw.at(iva, 0x1C0), iva):
            if ins.mnemonic == "mov" and f"#0x{pid_id:x}" in ins.op_str.lower():
                found_pid = True
            if ins.mnemonic == "bl":
                tgt = int(ins.op_str.lstrip("#"), 0)
                assert (tgt & 0xFFFF0000) != 0x02CF0000, f"{nm}: forbidden NVRAM BL 0x{tgt:x}"
                assert tgt not in NVRAM_BLACKLIST, f"{nm}: blacklisted BL 0x{tgt:x}"
            if ins.mnemonic == "ret":
                break
        assert found_pid, f"{nm}: missing mov #0x{pid_id:x} in inner 0x{iva:x}"

    # 3. Verify Ver. 2.01 enum string table order for key AF/AE enums
    enum_checks = (
        (0x05898718, (b"STILL_IMAGE_AF_TRACK_SENS_1_LOCKED_ON\x00", b"STILL_IMAGE_AF_TRACK_SENS_2\x00",
                      b"STILL_IMAGE_AF_TRACK_SENS_3_STANDARD\x00", b"STILL_IMAGE_AF_TRACK_SENS_4\x00",
                      b"STILL_IMAGE_AF_TRACK_SENS_5_RESPONSIVE\x00")),
        (0x05898428, (b"MOVIE_AF_TRANSITION_SPEED_1_SLOW\x00", b"MOVIE_AF_TRANSITION_SPEED_2\x00",
                      b"MOVIE_AF_TRANSITION_SPEED_3\x00", b"MOVIE_AF_TRANSITION_SPEED_4\x00",
                      b"MOVIE_AF_TRANSITION_SPEED_5\x00", b"MOVIE_AF_TRANSITION_SPEED_6\x00",
                      b"MOVIE_AF_TRANSITION_SPEED_7_FAST\x00")),
        (0x05895BA8, (b"MOVIE_AF_SUBJ_SHIFT_SENS_1_LOCKED_ON\x00", b"MOVIE_AF_SUBJ_SHIFT_SENS_2\x00",
                      b"MOVIE_AF_SUBJ_SHIFT_SENS_3\x00", b"MOVIE_AF_SUBJ_SHIFT_SENS_4\x00",
                      b"MOVIE_AF_SUBJ_SHIFT_SENS_5_RESPONSICE\x00")),
        (0x05893998, (b"FACE_DETECTION_IN_MULTI_VALUE_ON\x00", b"FACE_DETECTION_IN_MULTI_VALUE_OFF\x00")),
        (0x05895F28, (b"STL_APERTURE_DRIVE_IN_AF_FOCUS_PRIORITY\x00", b"STL_APERTURE_DRIVE_IN_AF_STANDARD\x00",
                      b"STL_APERTURE_DRIVE_IN_AF_SILENT_PRIORITY\x00")),
        (0x058810C8, (b"AF_C_PRIORITY_SETUP_AF\x00", b"AF_C_PRIORITY_SETUP_RELEASE\x00",
                      b"AF_C_PRIORITY_SETUP_BALANCED_EMPHASIS\x00")),
        (0x0588C728, (b"DRO_D_RANGE_OPTIMIZER_OPTION_AUTO\x00", b"DRO_D_RANGE_OPTIMIZER_OPTION_LV1\x00",
                      b"DRO_D_RANGE_OPTIMIZER_OPTION_LV2\x00", b"DRO_D_RANGE_OPTIMIZER_OPTION_LV3\x00")),
        (0x0589B128, (b"STILL_IMAGE_AF_ILLUMINATOR_AUTO\x00", b"STILL_IMAGE_AF_ILLUMINATOR_OFF\x00")),
    )
    for base_va, want_list in enum_checks:
        for idx, want_s in enumerate(want_list):
            eva = appfw.relative[base_va + idx * 0x10]
            assert appfw.at(eva, len(want_s)) == want_s, f"Enum table 0x{base_va:x}[{idx}] mismatch!"

    # 4. Verify dlsym PLT -> GOT 0x05BC1C10 & draw_state_b GOT -> 0x05C1EFE0
    dl_ins = list(md.disasm(appfw.at(APPFW_DLSYM, 16), APPFW_DLSYM))
    assert int(dl_ins[0].op_str.split("#")[1], 16) + int(dl_ins[1].op_str.split("#")[1].rstrip("]"), 16) == APPFW_DLSYM_GOT
    assert appfw.relative.get(APPFW_DRAW_STATE_B_GOT) == APPFW_DRAW_STATE_B_OFF

    print(f"  [VER 2.01 ABI] Verified {len(APPFW_GETTERS)}/{len(APPFW_GETTERS)} PRM getters, "
          f"{len(APPFW_PIDS)}/{len(APPFW_PIDS)} Cetus PIDs (0 NVRAM), 8/8 enum tables, & GOT 0x{APPFW_DLSYM_GOT:x}!")


def build_label_slots(appfw: Elf64Img):
    slots = []
    a0 = appfw.u32(LEAF_VA + 0x00)
    b0 = appfw.u32(LEAF_VA + 0x0C)
    assert (a0 >> 24) == 2
    if (b0 >> 24) == 2:
        slots.append((LEAF_VA + 0x00, LEAF_VA + 0x0C, a0, b0, LABELS_TXT[0]))
    else:
        slots.append((LEAF_VA + 0x00, 0, a0, 0, LABELS_TXT[0]))
    for idx in range(len(ALIASES)):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ra = appfw.u32(rva + 0x08)
        rb = appfw.u32(rva + 0x10)
        assert (ra >> 24) == 2
        if (rb >> 24) == 2:
            slots.append((rva + 0x08, rva + 0x10, ra, rb, LABELS_TXT[idx + 1]))
        else:
            slots.append((rva + 0x08, 0, ra, 0, LABELS_TXT[idx + 1]))
    return slots


def audit_dead_donor_leaf(appfw: Elf64Img):
    """Fail-closed Wave 29 dead-owner proof against real Ver. 2.01 appFw.so menu tables:
    1. Both LEAF_VA (0x00A1) and ROW_OWNER_VA (0x05F6) have en9 == 0 and do NOT appear directly in Tabs 0..7.
    2. Every parent container referencing LEAF_VA or ROW_OWNER_VA across all 112 containers @ 0x51DF1C8
       has vis4c == 0 && vis4e == 0 (100% dead parent container -> ZERO live-container menu leaks!).
    3. ROW_OWNER_MID (0x05F6) has 0 parent containers and is the SOLE owner of rows 5195..5200 across all 1,425 leaves.
    4. 0x3DF8D40[LEAF_MID] == (LEAF_GRP, LEAF_MID) and 0x3DD2960 maps aliases 5195..5200 -> LEAF_RBTREE_OLD (1512)."""
    assert appfw.u16(LEAF_VA + 0x3E) == 0, f"Donor leaf 0x{LEAF_MID:04x} is LIVE (en9 != 0)!"
    assert appfw.u16(ROW_OWNER_VA + 0x3E) == 0, f"Row owner leaf 0x{ROW_OWNER_MID:04x} is LIVE (en9 != 0)!"

    for t in range(8):
        tva = 0x51DF8C8 + t * 0x2B30
        ng = appfw.u32(tva + 0x10)
        for g in range(ng):
            gva = tva + 0x18 + g * 0x2E0
            ni = appfw.u32(gva + 0x08)
            for it in range(ni):
                iva = gva + 0x10 + it * 24
                lva = appfw.relative.get(iva + 8, 0)
                did = appfw.u64(iva)
                assert lva not in (LEAF_VA, ROW_OWNER_VA) and did not in (LEAF_MID, ROW_OWNER_MID), (
                    f"LIVE-TAB LEAK: Donor/row-owner referenced directly in Tab {t} G{g} item {it}!"
                )

    leaf_parents, row_parents = [], []
    for i in range(112):
        ent = 0x51DF1C8 + i * 16
        cid = appfw.u32(ent)
        cva = appfw.relative.get(ent + 8, 0)
        if not cva or not appfw.in_relro(cva, 0x70):
            continue
        nk = appfw.u32(cva + 0x60)
        for k in range(nk):
            ce = cva + 0x70 + k * 16
            clva = appfw.relative.get(ce + 8, 0)
            cdid = appfw.u64(ce)
            if clva == LEAF_VA or cdid == LEAF_MID:
                v4c = appfw.u16(cva + 0x4C)
                v4e = appfw.u16(cva + 0x4E)
                assert v4c == 0 and v4e == 0, (
                    f"LIVE-CONTAINER LEAK: Donor 0x{LEAF_MID:04x} is child[{k}] of LIVE container "
                    f"cid=0x{cid:03x} @ 0x{cva:x} (vis4c={v4c}, vis4e={v4e})!"
                )
                leaf_parents.append((cid, cva))
            if clva == ROW_OWNER_VA or cdid == ROW_OWNER_MID:
                row_parents.append((cid, cva))
    assert len(row_parents) == 0, f"Row owner 0x{ROW_OWNER_MID:04x} must have 0 parent containers, got {row_parents}!"

    our_rows = {ROW_BASE_VA + idx * ROW_BYTES for idx in range(ROW_OWNER_NROWS)}
    for i in range(1425):
        off = 0x51C1858 + i * 16
        mid = appfw.u64(off)
        lva = appfw.relative.get(off + 8, 0)
        if not lva or mid == ROW_OWNER_MID or not appfw.in_relro(lva, 0xC0):
            continue
        nr = appfw.u32(lva + 0x54)
        rb = appfw.relative.get(lva + 0x58, 0)
        if rb and 0 < nr <= 64:
            for r in range(nr):
                assert (rb + r * ROW_BYTES) not in our_rows, (
                    f"SHARED ROW LEAK: row 0x{rb + r * ROW_BYTES:x} also owned by leaf 0x{mid:04x}!"
                )

    grp_pair = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DF8D40 + LEAF_MID * 8, 8))
    assert grp_pair == (LEAF_GRP, LEAF_MID), f"0x3DF8D40[0x{LEAF_MID:x}] = {grp_pair} != ({LEAF_GRP}, {LEAF_MID})!"

    grp_map = {}
    for k in range(5424):
        ak, gk = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DD2960 + 8 * k, 8))
        if ak in ALIASES:
            grp_map[ak] = gk
    assert grp_map == {a: LEAF_RBTREE_OLD for a in ALIASES}, f"Unexpected 0x3DD2960 grp_map={grp_map}"
    for k in range(5424):
        ak, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if ak in ALIASES:
            idx = ALIASES.index(ak)
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_BASE_VA + idx * ROW_BYTES

    print(f"  [DEAD-OWNER AUDIT] leaf 0x{LEAF_MID:04x} (0x{LEAF_VA:08x}, grp={LEAF_GRP}, {len(leaf_parents)} dead parent(s) vis4c=0/vis4e=0) "
          f"+ {ROW_OWNER_NROWS} orphan rows from 0x{ROW_OWNER_MID:04x} (0 parents, 0 tabs, RB-tree {LEAF_RBTREE_OLD}->{LEAF_GRP}): 100% PASS!")


def build_pool_header(path: Path, appfw: Elf64Img, libobj: Elf64Img, label_slots):
    lines = [
        "/* Auto-generated by build_af_pro_tune_v1.py - Ver. 2.01 verified addresses & prologues. */",
        f"#define AFPR_LEAF_SID          0x{LEAF_SID:x}u",
        f"#define AFPR_NLABELS           {len(label_slots)}u",
        f"#define APPFW_DLSYM            0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT        0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SCRMGR_PTR       0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID     0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID     0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN  0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT 0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF 0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_CETUS_SUB_ID     0x{APPFW_CETUS_SUB_ID:x}UL",
        f"#define APPFW_PRM_LOCK         0x{APPFW_PRM_LOCK:x}UL",
        f"#define APPFW_PRM_UNLOCK       0x{APPFW_PRM_UNLOCK:x}UL",
        f"#define APPFW_PRM_MIRROR       0x{APPFW_PRM_MIRROR:x}UL",
        f"#define APPFW_PRM_NOTIFY       0x{APPFW_PRM_NOTIFY:x}UL",
        f"#define APPFW_FACETRK_GETINST  0x{APPFW_FACETRK_GETINST:x}UL",
        f"#define APPFW_FACETRK_UPDATE   0x{APPFW_FACETRK_UPDATE:x}UL",
        f"#define APPFW_FACETRK_GUARD    0x{APPFW_FACETRK_GUARD:x}UL",
        f"#define APPFW_FACETRK_MGR_PTR  0x{APPFW_FACETRK_MGR_PTR:x}UL",
        f"#define LIBOBJ_INST            0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT          0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL            0x{LIBOBJ_IMPL:x}UL",
    ]
    for nm, _, wva, _, _, _ in APPFW_PIDS:
        lines.append(f"#define APPFW_{nm} 0x{wva:x}UL")
    for nm, fn_va, ram_va in APPFW_GETTERS:
        lines.append(f"#define APPFW_GETTER_{nm} 0x{fn_va:x}UL")
        lines.append(f"#define APPFW_{nm}_OFF 0x{ram_va:x}UL")

    lines += [
        f"static const u32 AFPR_ALIASES[{len(ALIASES)}] = {{ " + ", ".join(f"{a}u" for a in ALIASES) + " };",
        f"static const u32 G_DLSYM[4]           = {{ {fmt_u32(appfw.words(APPFW_DLSYM, 4))} }};",
        f"static const u32 G_SCRMGR_GET[8]      = {{ {fmt_u32(appfw.words(APPFW_SCRMGR_GETID, 8))} }};",
        f"static const u32 G_SCRMGR_TOP[8]      = {{ {fmt_u32(appfw.words(APPFW_SCRMGR_TOPID, 8))} }};",
        f"static const u32 G_DRAW_STATE_B[7]    = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 7))} }};",
        f"static const u32 G_CETUS_SUB_ID[6]    = {{ {fmt_u32(appfw.words(APPFW_CETUS_SUB_ID, 6))} }};",
        f"static const u32 G_PRM_LOCK[6]        = {{ {fmt_u32(appfw.words(APPFW_PRM_LOCK, 6))} }};",
        f"static const u32 G_PRM_UNLOCK[6]      = {{ {fmt_u32(appfw.words(APPFW_PRM_UNLOCK, 6))} }};",
        f"static const u32 G_PRM_MIRROR[6]      = {{ {fmt_u32(appfw.words(APPFW_PRM_MIRROR, 6))} }};",
        f"static const u32 G_PRM_NOTIFY[2]      = {{ {fmt_u32(appfw.words(APPFW_PRM_NOTIFY, 2))} }};",
        f"static const u32 G_FACETRK_GETINST[8] = {{ {fmt_u32(appfw.words(APPFW_FACETRK_GETINST, 8))} }};",
        f"static const u32 G_FACETRK_UPDATE[8]  = {{ {fmt_u32(appfw.words(APPFW_FACETRK_UPDATE, 8))} }};",
        f"static const u32 G_OBJ_INST[7]        = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_OBJ_MKTEXT[8]      = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
    ]
    for nm, _, wva, _, _, _ in APPFW_PIDS:
        lines.append(f"static const u32 G_{nm}[6] = {{ {fmt_u32(appfw.words(wva, 6))} }};")
    for nm, fn_va, _ in APPFW_GETTERS:
        lines.append(f"static const u32 G_{nm}[5] = {{ {fmt_u32(appfw.words(fn_va, 5))} }};")
    lines.append("static const struct afpr_label_slot AFPR_LABELS[AFPR_NLABELS] = {")
    for va_a, va_b, exp_a, exp_b, txt in label_slots:
        assert len(txt) < 24, f"Label too long for char[24]: {txt!r}"
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{exp_a:08x}u, 0x{exp_b:08x}u, "{txt}" }},')
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def build_sites(appfw: Elf64Img, label_slots):
    rw_delta = appfw.rw_delta(LEAF_VA)
    m_off = 0x51C1858 + next(
        i for i in range((0x51C7168 - 0x51C1858) // 16)
        if struct.unpack_from("<Q", appfw.at(0x51C1858 + i * 16, 8))[0] == LEAF_MID
    ) * 16
    assert appfw.u64(m_off) == LEAF_MID and appfw.relative[m_off + 8] == LEAF_VA
    assert appfw.in_relro(LEAF_VA, 0xC0)
    assert appfw.u16(LEAF_VA + 0x3E) == 0, f"Donor leaf 0x{LEAF_MID:04x} must be dead (en9 == 0)!"
    assert appfw.u32(LEAF_VA + 0x54) == STOCK_NROWS
    assert appfw.relative[LEAF_VA + 0x58] == STOCK_ROWS_VA
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x00\x01"

    guards_d = [
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 8), b"", LEAF_VA + 0x20 - rw_delta),
        (LEAF_VA + 0x64, 0, appfw.at(LEAF_VA + 0x64, 4), b"", LEAF_VA + 0x64 - rw_delta),
    ]
    labels_d, writes_d = [], []

    # Unmask Stills+Movie (+0x28: 00 01 -> 01 01) & set nrows 4 -> 6 (+0x54)
    writes_d.append((LEAF_VA + 0x28, 1, b"\x00\x01", b"\x01\x01", LEAF_VA + 0x28 - rw_delta))
    writes_d.append((
        LEAF_VA + 0x54, 1,
        struct.pack("<I", STOCK_NROWS), struct.pack("<I", len(ALIASES)),
        LEAF_VA + 0x54 - rw_delta,
    ))
    ic60_old = appfw.at(LEAF_VA + 0x60, 4)
    ic60_new = struct.pack("<I", 0xFFFFFFFF)
    if ic60_old != ic60_new:
        writes_d.append((LEAF_VA + 0x60, 1, ic60_old, ic60_new, LEAF_VA + 0x60 - rw_delta))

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
        assert row_buf[0x1C : 0x1E] == b"\x01\x00"
        assert struct.unpack_from("<H", row_buf, 0x32)[0] == 0
        guards_d.append((rva, 0, bytes(row_buf[:8]), b"", rva - rw_delta))
        writes_d.append((rva + 0x1C, 1, b"\x01\x00", b"\x01\x01", rva + 0x1C - rw_delta))
        row_buf[0x1C : 0x1E] = b"\x01\x01"
        writes_d.append((rva + 0x32, 1, struct.pack("<H", 0), struct.pack("<H", 1), rva + 0x32 - rw_delta))
        row_buf[0x32 : 0x34] = struct.pack("<H", 1)
        ic_old = bytes(row_buf[0x48 : 0x50])
        ic_new = struct.pack("<II", 0xFFFFFFFF, 0xFFFFFFFF)
        if ic_old != ic_new:
            writes_d.append((rva + 0x48, 1, ic_old, ic_new, rva + 0x48 - rw_delta))
            row_buf[0x48 : 0x50] = ic_new
        idx_sid_old = bytes(row_buf[0x60 : 0x68])
        idx_sid_new = struct.pack("<II", idx, LEAF_SID)
        assert idx_sid_old != idx_sid_new
        writes_d.append((rva + 0x60, 1, idx_sid_old, idx_sid_new, rva + 0x60 - rw_delta))
        row_buf[0x60 : 0x68] = idx_sid_new
        block_rows.append(bytes(row_buf))

    writes_d.append((LEAF_VA + 0x3E, 1, struct.pack("<H", 0), struct.pack("<H", 1), LEAF_VA + 0x3E - rw_delta))

    pb_ds = guards_d + labels_d + writes_d
    assert len(pb_ds) <= 64, f"PB_N_DS overflow: {len(pb_ds)}"
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - rw_delta == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert ob != nb

    pb_s0 = [(0x0000000, 0, appfw.buf[:16], b"")]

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
        assert va in appfw.relative and (va & 7) == 0 and appfw.in_relro(va, 8)
        ptrs.append((va, va - rw_delta, appfw.relative[va], role))

    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"Self overlap: 0x{a:x}+{la} vs 0x{b:x}"

    return pb_s0, pb_ds, ptrs, block_rows


def audit_obj_zero_abs_relocs(obj_path: Path):
    ob = obj_path.read_bytes()
    assert ob[:5] == b"\x7fELF\x02" and ob[5] == 1
    e_shoff, = struct.unpack_from("<Q", ob, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", ob, 0x3A)
    shstr_off, = struct.unpack_from("<Q", ob, e_shoff + e_shstr * e_shent + 24)
    bad, total = [], 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, _, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", ob, sh)
        sec_nm = ob[shstr_off + sh_name : ob.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if sec_nm.startswith(".data.rel.ro"):
            assert sh_sz == 0, f"Forbidden .data.rel.ro* section {sec_nm}: {sh_sz} B"
        if sh_type not in (4, 9):
            continue
        step = sh_entsz or (24 if sh_type == 4 else 16)
        for off in range(sh_off, sh_off + sh_sz, step):
            r_off, r_info = struct.unpack_from("<QQ", ob, off)
            rtype = r_info & 0xFFFFFFFF
            total += 1
            if rtype in FORBIDDEN_OBJ_RELOC_TYPES:
                bad.append((sec_nm, hex(r_off), FORBIDDEN_OBJ_RELOC_TYPES[rtype]))
    assert not bad, f"FORBIDDEN unrelocated PIC relocs in {obj_path.name}: {bad[:12]}"
    print(f"  [ELF64 RELOC] {obj_path.name}: 0 R_AARCH64_ABS64/RELATIVE / 0 .data.rel.ro* across {total} relocs!")


def audit_isa(code: bytes, base_va: int, label: str, forbid_adrp: bool):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(code, base_va))
    assert len(insns) * 4 == len(code), f"{label}: undecoded words ({len(insns)*4} != {len(code)})"
    reg_val = {}
    for ins in insns:
        mn = ins.mnemonic.lower()
        if forbid_adrp and mn == "adrp":
            raise AssertionError(f"{label}: forbidden ADRP @ 0x{ins.address:x}")
        if mn.startswith(LSE_PREFIXES):
            raise AssertionError(f"{label}: forbidden ARMv8.1 LSE {mn} @ 0x{ins.address:x}")
        if mn.startswith(FP_ARITH_PREFIXES) or FP_SIMD_REG_RE.search(ins.op_str.lower()):
            raise AssertionError(f"{label}: forbidden FP/SIMD {mn} {ins.op_str} @ 0x{ins.address:x}")
        if mn in ("mov", "movz", "movk"):
            m = re.match(r"^([wx]\d+),\s*#(0x[0-9a-fA-F]+|\d+)(?:,\s*lsl\s*#(0x[0-9a-fA-F]+|\d+))?$", ins.op_str)
            if m:
                reg = "x" + m.group(1)[1:]
                imm = int(m.group(2), 0)
                sh = int(m.group(3), 0) if m.group(3) else 0
                val = ((reg_val.get(reg, 0) & ~(0xFFFF << sh)) | ((imm & 0xFFFF) << sh)) if mn == "movk" else ((imm & 0xFFFF) << sh)
                reg_val[reg] = val
                assert (val & 0xFFFF0000) != 0x02CF0000, f"{label}: forbidden 0x02CFxxxx @ 0x{ins.address:x}"
                assert val not in NVRAM_BLACKLIST, f"{label}: blacklisted NVRAM 0x{val:x} @ 0x{ins.address:x}"
    assert b"Backup_write" not in code and b"LICENSE_TYPE" not in code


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
        KEEP(*(.text.6worker))
        . = ALIGN(0x40);
        KEEP(*(.text.7putback))
        *(.text*)
        . = ALIGN(8);
        __rodata_start = .;
        *(.rodata*)
    }
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
""", encoding="ascii")
        obj_p = td / "blk.o"
        elf_p = td / "blk.elf"
        bin_p = td / "blk.bin"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
             "-mgeneral-regs-only", "-mno-implicit-float", "-std=gnu11", "-Oz",
             "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
             "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
             "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
             "-fPIC", "-fvisibility=hidden", "-mcmodel=tiny", "-ffixed-x18",
             "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(COMMON_DIR),
             "-c", str(COMMON_DIR / "af_pro_tune_block.c"), "-o", str(obj_p)])
        audit_obj_zero_abs_relocs(obj_p)
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 58)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {
            "afpr_avail", "afpr_get", "afpr_set", "afpr_commit",
            "afpr_cond", "afpr_worker_main", "afpr_putback", "__rodata_start",
        }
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
        assert want <= set(syms) and syms["afpr_avail"] == 0x40, f"Missing syms: {want - set(syms)}"
        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        audit_isa(code[0x40:ro_s], 0x40, f"{DESIGN} PIC .text", forbid_adrp=True)

        md_g = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0 = syms["afpr_get"]
        g1 = min(v for v in syms.values() if v > g0)
        g_insns = list(md_g.disasm(code[g0:g1], g0))
        bad_g = [f"{i.mnemonic} {i.op_str}" for i in g_insns if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_g, f"afpr_get() must be 100% lock-free, saw {bad_g}"
        assert any(i.mnemonic == "ldr" and "#0x10" in i.op_str for i in g_insns[:10]), "afpr_get() did not load H.data!"
        assert len(code) >= 2048, f"PIC block unexpectedly small ({len(code)} B)"

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for rb in block_rows:
            img += rb
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<8I", img, 0x18,
            syms["afpr_avail"], syms["afpr_get"], syms["afpr_set"], syms["afpr_commit"],
            syms["afpr_cond"], len(ALIASES), syms["afpr_worker_main"], syms["afpr_putback"],
        )
        audit_pb_block_zero_internal_str_ptrs(bytes(img), DESIGN)
        print(f"  [CAPSTONE PIC] 0 ADRP, 0 LSE, 0 FP/SIMD insns & regs, 0 NVRAM, Section 1B 0 ptrs, lock-free get(), "
              f"code=0x40..0x{ro_s:x}, rows_off=0x{rows_off:x}, total={len(img)} B")
        return bytes(img), len(code), rows_off, syms


def audit_built_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF", f"L{level} size/ELF fail: {len(raw)}"
    assert b"libJit.so\x00" in raw, f"L{level} missing DT_SONAME libJit.so"
    assert DESIGN.encode("ascii") in raw, f"L{level} missing PB_DESIGN"
    assert embedded_block in raw, f"L{level} missing embedded PIC block!"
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
        if nm == ".text":
            md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
            insns = list(md.disasm(raw[sh_off : sh_off + sh_sz], sh_addr))
            for idx_i, ins in enumerate(insns):
                mn = ins.mnemonic.lower()
                assert not mn.startswith(LSE_PREFIXES), f"L{level} loader LSE {mn}"
                assert not mn.startswith(FP_ARITH_PREFIXES) and not FP_SIMD_REG_RE.search(ins.op_str.lower()), (
                    f"L{level} loader FP/SIMD {mn} {ins.op_str}"
                )
                if level == 36 and mn == "svc":
                    for prev in insns[max(0, idx_i - 6) : idx_i]:
                        if prev.mnemonic == "mov" and re.match(r"^[wx]8,\s*#(0x44|68)$", prev.op_str):
                            raise AssertionError(f"L36 forbidden pwrite64 syscall @ 0x{ins.address:x}")


def audit_peer_collisions(pb_ds, pb_ptr):
    ours_write, ours_guard = {}, {}
    for va, k, ob, _, _ in pb_ds:
        dst = ours_guard if k == 0 else ours_write
        for b in range(va, va + len(ob)):
            dst[b] = f"pb_ds(k={k}) 0x{va:x}+{len(ob)}"
    for va, _, _, _ in pb_ptr:
        for b in range(va, va + 8):
            ours_write[b] = f"pb_ptr 0x{va:x}"
    seen, scanned, collisions = set(), 0, []
    test_ct6 = _paths.MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    scan_dirs = (_paths.HELPER_PP_DIR, _paths.HELPER_DIR, test_ct6 / "helper", test_ct6 / "helper_pp", REPO_ROOT / ".build_work")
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
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_write[b])); break
                        if kd != 0 and b in ours_guard:
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_guard[b])); break
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    for b in range(va, va + 8):
                        if b in ours_write or b in ours_guard:
                            collisions.append((hp.name, f"pb_ptr 0x{va:x}", ours_write.get(b, ours_guard.get(b)))); break
    assert not collisions, f"AP COLLISIONS: {collisions}"
    print(f"  [AP COLLISION] 0 collisions across {scanned} existing appFw.so headers!")


def run_c_unit_tests(skip_qemu: bool):
    test_c = REPO_ROOT / "tools" / "tests" / "test_af_pro_tune_v1.c"
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        exe_host = td / "test_af_pro_tune_host.exe"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
             f"-I{COMMON_DIR}", str(test_c), "-o", str(exe_host)])
        out_h = run([str(exe_host)], cwd=td).strip()
        assert "0 failed" in out_h, f"Host test failed:\n{out_h}"
        print(f"  [HOST C TEST] {out_h}")

        a64_bin = STAGE_ROOT / "_tmp_test_afpr_a64"
        try:
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
                 "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
                 f"-I{COMMON_DIR}", str(test_c), "-o", str(a64_bin)])
            if not skip_qemu:
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                wsl_qemu = f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static"
                wsl_bin  = "/mnt/c/" + str(a64_bin.resolve())[3:].replace("\\", "/")
                out_q = run(["wsl", "-d", "Ubuntu", "--", wsl_qemu, "-cpu", "cortex-a53", wsl_bin]).strip()
                assert "TARGET=AArch64" in out_q and "0 failed" in out_q, f"QEMU AArch64 test failed:\n{out_q}"
                print(f"  [QEMU AArch64 TEST] {out_q}")
            else:
                print("  [QEMU AArch64 TEST] skipped (--skip-qemu)")
        finally:
            a64_bin.unlink(missing_ok=True)


def run_c2_selftests(pins: dict):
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
        assert len(done) == 36, f"Selftest {DESIGN} L{lv}: {len(done)} != 36"
        print(f"  [SELFTEST] Level {lv} {DESIGN}: {len(done)}/36 PASS!")


def run_layer1_coexistence_smoke(pins: dict):
    l1_dir = REPO_ROOT / "tools" / "qemu_smoke"
    if str(l1_dir) not in sys.path:
        sys.path.insert(0, str(l1_dir))
    import layer1_qemu_harness as l1

    c2_kit = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
    c2_pp  = _paths.HELPER_PP_DIR

    def find_so(lv: int, des: str) -> Path:
        for d in (STAGE_C2, c2_kit, c2_pp):
            cand = d / f"libJit_c2_level{lv}_{des}.so"
            if cand.is_file():
                return cand
        raise FileNotFoundError(f"Cannot find libJit_c2_level{lv}_{des}.so")

    peers = ["auto_recog_c2_v1", "focus_hold_c2_v1", "face_af_burst_c2_v1"]

    apply_steps   = [{"level": 37, "design": p, "so_path": find_so(37, p)} for p in peers]
    apply_steps.append({"level": 37, "design": DESIGN, "so_path": find_so(37, DESIGN)})
    check36_steps = [{"level": 36, "design": DESIGN, "so_path": find_so(36, DESIGN)}]
    putback_steps = [{"level": 38, "design": DESIGN, "so_path": find_so(38, DESIGN)}] + [
        {"level": 38, "design": p, "so_path": find_so(38, p)} for p in reversed(peers)
    ]

    rep = l1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=(STAGE_PP,),
        test_reapply=True,
        run_menu_walker=True,
    )
    mw = rep.get("menu_walker", {})
    leaks = rep.get("live_leaf_row_leaks", {})
    assert rep.get("all_ok") is True, f"Layer-1 QEMU smoke FAILED:\n{json.dumps(rep, indent=2)[:2500]}"
    assert mw.get("ok") is True, f"Menu walker FAILED: {mw.get('errors')}"
    assert leaks.get("leaks_count", -1) == 0, f"Live leaf leaks: {leaks}"
    cb_hits = [c for c in rep.get("pb_callbacks", []) if int(str(c.get("didx", "0")), 16) == LEAF_MID]
    assert len(cb_hits) == 1, f"Expected 1 callback report for 0x{LEAF_MID:04x}, got {cb_hits}"
    cb0 = cb_hits[0]
    assert cb0.get("transitions_ok") == len(ALIASES) and cb0.get("row_runtime_labels") == len(ALIASES), f"Bad callback result: {cb0}"
    print(f"  [LAYER-1 QEMU] PASS (all_ok=True, menu_walker ok, live_leaf_leaks=0/{leaks.get('live_leaves_checked',0)}, "
          f"didx=0x{LEAF_MID:04x} transitions={cb0['transitions_ok']}/{len(ALIASES)} labels={cb0['row_runtime_labels']}/{len(ALIASES)}, "
          f"coexists with auto_recog+focus_hold+face_af_burst, clean L38 putback!)")
    return rep


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--skip-qemu", action="store_true")
    args = ap.parse_args()

    print(f"=== Building {DESIGN} (Wave 38: AF Pro & Melanin-Safe Face AE Tuning) ===")
    appfw  = Elf64Img(APPFW_P, EXP_SHA_APPFW)
    libobj = Elf64Img(LIBOBJ_P, EXP_SHA_LIBOBJ)

    verify_ver201_abis(appfw)
    audit_dead_donor_leaf(appfw)
    label_slots = build_label_slots(appfw)
    pb_s0, pb_ds, pb_ptr, block_rows = build_sites(appfw, label_slots)
    audit_peer_collisions(pb_ds, pb_ptr)

    for d in (STAGE_HLP, STAGE_PP, STAGE_C2, STAGE_DES):
        d.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=STAGE_ROOT, prefix="_pool_") as td_s:
        pool_h = Path(td_s) / "af_pro_tune_pool.h"
        build_pool_header(pool_h, appfw, libobj, label_slots)
        blk_img, blk_raw_len, rows_off, syms = compile_pic_block(pool_h, block_rows)

    role_off = {
        "rows": rows_off,
        "avail": syms["afpr_avail"], "get": syms["afpr_get"],
        "set": syms["afpr_set"], "commit": syms["afpr_commit"],
        "cond": syms["afpr_cond"],
    }
    hdr_lines = [
        f"/* Generated by tools/builders/build_af_pro_tune_v1.py: {DESIGN}. Volatile RAM-only. */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        "#define PB_MAX 64",
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define PB_N_TREE {len(ALIASES)}",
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
        f"static const volatile struct pb_treev pb_trees[{len(ALIASES)}] = {{",
    ]
    for al in ALIASES:
        hdr_lines.append(f"    {{ 0x7602f70, {al}, {LEAF_RBTREE_OLD}, {LEAF_GRP} }},")
    hdr_lines += [
        "};",
        f"static const u8 pb_block[{len(blk_img)}] = {{",
    ]
    for i in range(0, len(blk_img), 16):
        hdr_lines.append("    " + hx(blk_img[i : i + 16]) + ",")
    hdr_lines.append("};")

    hdr_path = STAGE_PP / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="ascii", newline="\n")

    loader_c = _paths.find_file("reclaim_pb_loader.c")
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
        out_so = STAGE_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else []
        run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{hdr_path.resolve().as_posix()}"'] + extra +
            [str(loader_c), "-o", str(out_so)])
        audit_built_so(out_so, lv, blk_img)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"  [L{lv} SO] {out_so.name}: {len(raw):5d} B (free {65520 - len(raw):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw), "path": str(out_so)}

    skip_qemu = args.skip_qemu or _paths.skip_qemu()
    run_c_unit_tests(skip_qemu=skip_qemu)
    run_c2_selftests(pins)
    l1_rep = None
    if not skip_qemu:
        l1_rep = run_layer1_coexistence_smoke(pins)

    des_doc = {
        "design": DESIGN, "build": "a7c2_201", "camera": "ILCE-7CM2 (a7C II, Ver. 2.01)",
        "title": "Wave 38: AF Pro & Melanin-Safe Face AE Tuning",
        "donor_leaf": {
            "didx": hex(LEAF_MID), "va": hex(LEAF_VA), "grp": LEAF_GRP, "sid": hex(LEAF_SID),
            "stock_nrows": STOCK_NROWS, "active_nrows": len(ALIASES),
            "rows_va": hex(ROW_BASE_VA), "aliases": ALIASES,
        },
        "ux_src": 48,
        "labels": LABELS_TXT,
        "pic_block_bytes": len(blk_img),
        "pic_code_bytes": blk_raw_len,
        "symbols": {k: hex(v) for k, v in sorted(syms.items())},
        "levels": pins,
        "layer1_qemu_ok": bool(l1_rep and l1_rep.get("all_ok")),
    }
    (STAGE_DES / f"{DESIGN}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")
    (STAGE_ROOT / "build_af_pro_tune_v1_report.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")
    print(f"\n=== PASS: {DESIGN} built, tested, audited & staged under {STAGE_ROOT} ===")


if __name__ == "__main__":
    main()
