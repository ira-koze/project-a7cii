#!/usr/bin/env python3
"""Clean-Room Builder for Wave 38 Module 1:
Inclusive Skin-Tone / Melanin Cinema Lab (`melanin_tone_c2_v1`, Levels 36/37/38).

Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 paid Sony commercial licenses,
0 R_AARCH64_ABS64 / Section 1B internal ASCII ptrs, 0 ADRP, 0 ARMv8.1 LSE,
0 FP-arith, 0 pwrite64 in L36, <= 65,520 B, DT_SONAME=libJit.so, 0 DT_NEEDED).

Exclusive Ver. 2.01 Donor Leaf:
  - didx = 0x002A, LEAF_VA = 0x05AE2770, sid = 0x051B, en9 = 0 -> 1,
    scr = (0x02E1, 0x00D4) -> (0x02E1, 0x04B7), stmv = [1,1] native,
    nrows = 10 -> 8 (rows 8..9 aliases 208..209 untouched en9=0), leaf+row icons cleared,
    rows @ 0x05ABE678..0x05ABEC37 (aliases 200..207, idx60 normalized 0..7).
  - 0 byte overlap across all existing appFw.so headers, 0 live-leaf leaks.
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
LIBSC_P    = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libsencore.so"

STAGE_ROOT = REPO_ROOT / ".build_work" / "build_melanin_tone_v1"
STAGE_HLP  = STAGE_ROOT / "helper"
STAGE_PP   = STAGE_ROOT / "helper_pp"
STAGE_C2   = STAGE_ROOT / "helper_c2"
STAGE_DES  = STAGE_ROOT / "designs"

DESIGN = "melanin_tone_c2_v1"

EXP_SHA_APPFW  = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
EXP_SHA_LIBOBJ = "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"
EXP_SHA_LIBSC  = "3362d4b6e03dc517b04f1eb04d4199ff16d33f6e8f1bfddce657a375778d79e7"

# Exclusive Wave 40 dead-parent zero-hijack donor leaf 0x028F (relocated from 0x002A which was
# hijacked by appFw 0x01B5DADC Movie Rec Frame Rate rewriter!; 0 Tab refs, dead parent 0x027F
# vis4c=0/vis4e=0, native scr=(0x02E1,0x04B7), native stmv=[1,1], +0x70=0x01BF20E0, +0xBC=0x0B81)
# paired with 8 100%-orphan sole-owned rows from dead leaf 0x059D (r[0..7], aliases 4726..4733, RB-tree 1423->646)!
LEAF_MID        = 0x028F
LEAF_VA         = 0x05AB4688
LEAF_GRP        = 646
LEAF_SID        = 0x06EF
STOCK_NROWS     = 2
STOCK_ROWS_VA   = 0x05A83A50
ROW_OWNER_MID   = 0x01A9
ROW_OWNER_VA    = 0x059FA610
LEAF_RBTREE_OLD = 416
ROW_BASE_VA     = 0x059A0708
ROW_BYTES       = 0xB8
ALIASES         = [1488, 1489, 1490, 1491, 1492, 1493, 1494, 1495]
DATA_WORDS      = 20

# Ver. 2.01 appFw.so hijacked/special-cased didx blacklist (0x01B5DADC, 0x01B71AF4, 0x01B598B0, 0x01794260)
FORBIDDEN_HIJACK_DIDX = (
    set(range(0x0024, 0x002B))
    | set(range(0x002B, 0x0048))
    | set(range(0x004E, 0x0055))
    | set(range(0x0056, 0x0075))
    | set(range(0x0081, 0x0099))
    | {0x01A6, 0x01A7, 0x01BD, 0x040C, 0x059D}
)

LABELS_TXT = [
    "Melanin & Skin Lab",             # Leaf title (+0x00 / +0x0C)
    "Off",                            # Row 0 (200)
    "MST 1-10 False Color (Rec.709)", # Row 1 (201)
    "MST 1-10 False Color (S-Log3)",  # Row 2 (202)
    "LUT: Melanin Luminous 500T",     # Row 3 (203)
    "LUT: Deep Umber Portra",         # Row 4 (204)
    "LUT: Mixed-Tone Balanced",       # Row 5 (205)
    "LUT: Studio Velvet (No-Ash)",    # Row 6 (206)
    "Sheen + Shadow Meter (Spot)",    # Row 7 (207)
]

# Verified Ver. 2.01 appFw.so, libObj.so & libsencore.so addresses
APPFW_DLSYM            = 0x0165E810
APPFW_DLSYM_GOT        = 0x05BC1C10
APPFW_SCRMGR_PTR       = 0x075B1BB0
APPFW_SCRMGR_GETID     = 0x01E4BA34
APPFW_SCRMGR_TOPID     = 0x01E4BD4C
APPFW_DRAW_STATE_B_FN  = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x05B884E0
APPFW_DRAW_STATE_B_OFF = 0x05C1EFE0

APPFW_FN_MEM_ALLOC     = 0x03020F70
APPFW_FN_COPY_TO_DMM   = 0x030210C8
APPFW_FN_IPC_SET_APPLY = 0x034CFA08
APPFW_FN_IPC_SET_BASE  = 0x034CFA48
APPFW_FN_IPC_SET_USER  = 0x034CFAC8
APPFW_FN_MPR_SET_DISP  = 0x034C6398
APPFW_FN_MPR_SET_VFX   = 0x034C6418
APPFW_FN_SEQ_NEXT_ID   = 0x0352D794
APPFW_FN_PROP_NOTIFY1  = 0x02506FF0
APPFW_FN_PROP_NOTIFY2  = 0x02506218

APPFW_PTR_DMM_SLOT0    = 0x05B70DF8
APPFW_PTR_DMM_SLOT1    = 0x05BBDEB8
APPFW_GOT_PLT_MPR      = 0x05BC25B0
APPFW_GOT_PLT_IPC      = 0x05BC2570

APPFW_DISP_LUT_SHAD    = 0x07E73350
APPFW_DISP_LUT_INH     = 0x07E7335C
APPFW_SEL_LUT_SHAD     = 0x07E70630
APPFW_SEL_LUT_INH      = 0x07E7063C
APPFW_GAMUT_CUR_OFF    = 0x07E6E4A8
APPFW_PROP_OBSMAP_OFF  = 0x05BA9ED0
APPFW_PROP_READY1_OFF  = 0x07E4E608
APPFW_PROP_READY2_OFF  = 0x07E4E5E8
APPFW_PROP_BUCKETS_OFF = 0x07E4E688
APPFW_FN_IS_BIN_TBL    = 0x02887B48
APPFW_IS_BIN_TBL_OFF   = 0x07EDA3A8
MLUT_PEER_LEAF_VA      = 0x059ECA18

APPFW_GETTERS = (
    ("SYSMODE",    0x0285F040, 0x07E5D428),
    ("REC_STAT",   0x0285C1E0, 0x07E54C38),
    ("LOG_SHOOT",  0x0286725C, 0x07E6E478),
    ("GAMUT",      0x02867284, 0x07E6E4A0),
    ("EMBED_LUT",  0x028672AC, 0x07E6E4C0),
    ("PP",         0x0286969C, 0x07E705F0),
    ("SEL_LUT",    0x028696C4, 0x07E70620),
    ("DISP_LUT",   0x0286CB40, 0x07E73340),
    ("DISP_X2C",   0x0286CFC8, 0x07E73770),
    ("CINE_MODE",  0x02868C24, 0x07E6FB60),
    ("CINE_LOOK",  0x0286DCE8, 0x07E74CE0),
    ("GEN_MODE",   0x02879804, 0x07E81AF0),
    ("SUB_MODE",   0x0287A9F8, 0x07E82AE8),
    ("USER_EXIST", 0x0288E2D8, 0x07EE92D0),
    ("USER_INSIG", 0x0288E328, 0x07EEB468),
)

LIBOBJ_INST   = 0x00174F78
LIBOBJ_MKTEXT = 0x0012459C
LIBOBJ_IMPL   = 0x002EC9B8

LIBSC_ALLOC   = 0x0000EDA0
LIBSC_FREE    = 0x0000EFA4
LIBSC_XFER    = 0x00013D90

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
                for off in range(so, so + ss, step):
                    r_off, r_info, r_add = struct.unpack_from("<QQq", self.buf, off)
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


def verify_ver201_abis(appfw: Elf64Img, libsc: Elf64Img):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)

    # 1. Decode all 15 5-insn Ver. 2.01 PRM getters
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

    # 2. Verify dlsym PLT -> GOT 0x05BC1C10 & draw_state_b GOT -> 0x05C1EFE0
    dl_ins = list(md.disasm(appfw.at(APPFW_DLSYM, 16), APPFW_DLSYM))
    assert int(dl_ins[0].op_str.split("#")[1], 16) + int(dl_ins[1].op_str.split("#")[1].rstrip("]"), 16) == APPFW_DLSYM_GOT
    assert appfw.relative.get(APPFW_DRAW_STATE_B_GOT) == APPFW_DRAW_STATE_B_OFF

    # 3. Verify Ver. 2.01 MLUT IPC/DMM functions & libsencore.so RO DMA symbols decode cleanly
    for nm, va in (
        ("MEM_ALLOC", APPFW_FN_MEM_ALLOC), ("COPY_TO_DMM", APPFW_FN_COPY_TO_DMM),
        ("IPC_SET_USER", APPFW_FN_IPC_SET_USER), ("IPC_SET_BASE", APPFW_FN_IPC_SET_BASE),
        ("IPC_SET_APPLY", APPFW_FN_IPC_SET_APPLY), ("MPR_SET_VFX", APPFW_FN_MPR_SET_VFX),
        ("MPR_SET_DISP", APPFW_FN_MPR_SET_DISP), ("SEQ_NEXT_ID", APPFW_FN_SEQ_NEXT_ID),
    ):
        ins = list(md.disasm(appfw.at(va, 24), va))
        assert len(ins) == 6, f"{nm} @ 0x{va:x} decode gap"
    for nm, va in (("LIBSC_ALLOC", LIBSC_ALLOC), ("LIBSC_FREE", LIBSC_FREE), ("LIBSC_XFER", LIBSC_XFER)):
        ins = list(md.disasm(libsc.at(va, 16), va))
        assert len(ins) == 4, f"{nm} @ 0x{va:x} decode gap"

    print(f"  [VER 2.01 ABI] Verified {len(APPFW_GETTERS)}/{len(APPFW_GETTERS)} PRM getters, "
          f"8/8 MLUT DMM/IPC entrypoints, 3/3 libsencore RO DMA symbols, & GOT 0x{APPFW_DLSYM_GOT:x}!")


def build_label_slots(appfw: Elf64Img):
    slots = []
    a0 = appfw.u32(LEAF_VA + 0x00)
    b0 = appfw.u32(LEAF_VA + 0x0C)
    assert (a0 >> 24) == 2 and (b0 >> 24) == 2
    slots.append((LEAF_VA + 0x00, LEAF_VA + 0x0C, a0, b0, LABELS_TXT[0]))
    for idx in range(len(ALIASES)):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ra = appfw.u32(rva + 0x08)
        rb = appfw.u32(rva + 0x10)
        assert (ra >> 24) == 2 and (rb >> 24) == 2
        slots.append((rva + 0x08, rva + 0x10, ra, rb, LABELS_TXT[idx + 1]))
    return slots


def build_pool_header(path: Path, appfw: Elf64Img, libobj: Elf64Img, libsc: Elf64Img, label_slots):
    lines = [
        "/* Auto-generated by build_melanin_tone_v1.py - Ver. 2.01 verified addresses & prologues. */",
        f"#define MLTN_LEAF_SID          0x{LEAF_SID:x}u",
        f"#define MLTN_NLABELS           {len(label_slots)}u",
        f"#define APPFW_DLSYM            0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT        0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SCRMGR_PTR       0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID     0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID     0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN  0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT 0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF 0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_FN_MEM_ALLOC     0x{APPFW_FN_MEM_ALLOC:x}UL",
        f"#define APPFW_FN_COPY_TO_DMM   0x{APPFW_FN_COPY_TO_DMM:x}UL",
        f"#define APPFW_FN_IPC_SET_APPLY 0x{APPFW_FN_IPC_SET_APPLY:x}UL",
        f"#define APPFW_FN_IPC_SET_BASE  0x{APPFW_FN_IPC_SET_BASE:x}UL",
        f"#define APPFW_FN_IPC_SET_USER  0x{APPFW_FN_IPC_SET_USER:x}UL",
        f"#define APPFW_FN_MPR_SET_DISP  0x{APPFW_FN_MPR_SET_DISP:x}UL",
        f"#define APPFW_FN_MPR_SET_VFX   0x{APPFW_FN_MPR_SET_VFX:x}UL",
        f"#define APPFW_FN_SEQ_NEXT_ID   0x{APPFW_FN_SEQ_NEXT_ID:x}UL",
        f"#define APPFW_FN_PROP_NOTIFY1  0x{APPFW_FN_PROP_NOTIFY1:x}UL",
        f"#define APPFW_FN_PROP_NOTIFY2  0x{APPFW_FN_PROP_NOTIFY2:x}UL",
        f"#define APPFW_PTR_DMM_SLOT0    0x{APPFW_PTR_DMM_SLOT0:x}UL",
        f"#define APPFW_PTR_DMM_SLOT1    0x{APPFW_PTR_DMM_SLOT1:x}UL",
        f"#define APPFW_GOT_PLT_MPR      0x{APPFW_GOT_PLT_MPR:x}UL",
        f"#define APPFW_GOT_PLT_IPC      0x{APPFW_GOT_PLT_IPC:x}UL",
        f"#define APPFW_DISP_LUT_SHAD    0x{APPFW_DISP_LUT_SHAD:x}UL",
        f"#define APPFW_DISP_LUT_INH     0x{APPFW_DISP_LUT_INH:x}UL",
        f"#define APPFW_SEL_LUT_SHAD     0x{APPFW_SEL_LUT_SHAD:x}UL",
        f"#define APPFW_SEL_LUT_INH      0x{APPFW_SEL_LUT_INH:x}UL",
        f"#define APPFW_GAMUT_CUR_OFF    0x{APPFW_GAMUT_CUR_OFF:x}UL",
        f"#define APPFW_PROP_OBSMAP_OFF  0x{APPFW_PROP_OBSMAP_OFF:x}UL",
        f"#define APPFW_PROP_READY1_OFF  0x{APPFW_PROP_READY1_OFF:x}UL",
        f"#define APPFW_PROP_READY2_OFF  0x{APPFW_PROP_READY2_OFF:x}UL",
        f"#define APPFW_PROP_BUCKETS_OFF 0x{APPFW_PROP_BUCKETS_OFF:x}UL",
        f"#define APPFW_FN_IS_BIN_TBL    0x{APPFW_FN_IS_BIN_TBL:x}UL",
        f"#define APPFW_IS_BIN_TBL_OFF   0x{APPFW_IS_BIN_TBL_OFF:x}UL",
        f"#define MLUT_PEER_LEAF_VA      0x{MLUT_PEER_LEAF_VA:x}UL",
        f"#define LIBOBJ_INST            0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT          0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL            0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBSC_ALLOC            0x{LIBSC_ALLOC:x}UL",
        f"#define LIBSC_FREE             0x{LIBSC_FREE:x}UL",
        f"#define LIBSC_XFER             0x{LIBSC_XFER:x}UL",
    ]
    for nm, fn_va, ram_va in APPFW_GETTERS:
        lines.append(f"#define APPFW_GETTER_{nm} 0x{fn_va:x}UL")
        lines.append(f"#define APPFW_{nm}_OFF 0x{ram_va:x}UL")
    lines += [
        f"static const u32 MLTN_ALIASES[{len(ALIASES)}] = {{ " + ", ".join(f"{a}u" for a in ALIASES) + " };",
        f"static const u32 G_DLSYM[4]        = {{ {fmt_u32(appfw.words(APPFW_DLSYM, 4))} }};",
        f"static const u32 G_SCRMGR_GET[8]   = {{ {fmt_u32(appfw.words(APPFW_SCRMGR_GETID, 8))} }};",
        f"static const u32 G_SCRMGR_TOP[8]   = {{ {fmt_u32(appfw.words(APPFW_SCRMGR_TOPID, 8))} }};",
        f"static const u32 G_DRAW_STATE_B[7] = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 7))} }};",
        f"static const u32 G_MEM_ALLOC[6]    = {{ {fmt_u32(appfw.words(APPFW_FN_MEM_ALLOC, 6))} }};",
        f"static const u32 G_COPY_TO_DMM[6]  = {{ {fmt_u32(appfw.words(APPFW_FN_COPY_TO_DMM, 6))} }};",
        f"static const u32 G_IPC_SET_APPLY[8]= {{ {fmt_u32(appfw.words(APPFW_FN_IPC_SET_APPLY, 8))} }};",
        f"static const u32 G_IPC_SET_BASE[8] = {{ {fmt_u32(appfw.words(APPFW_FN_IPC_SET_BASE, 8))} }};",
        f"static const u32 G_IPC_SET_USER[6] = {{ {fmt_u32(appfw.words(APPFW_FN_IPC_SET_USER, 6))} }};",
        f"static const u32 G_MPR_SET_DISP[8] = {{ {fmt_u32(appfw.words(APPFW_FN_MPR_SET_DISP, 8))} }};",
        f"static const u32 G_MPR_SET_VFX[6]  = {{ {fmt_u32(appfw.words(APPFW_FN_MPR_SET_VFX, 6))} }};",
        f"static const u32 G_SEQ_NEXT_ID[6]  = {{ {fmt_u32(appfw.words(APPFW_FN_SEQ_NEXT_ID, 6))} }};",
        f"static const u32 G_PROP_NOTIFY1[6] = {{ {fmt_u32(appfw.words(APPFW_FN_PROP_NOTIFY1, 6))} }};",
        f"static const u32 G_PROP_NOTIFY2[2] = {{ {fmt_u32(appfw.words(APPFW_FN_PROP_NOTIFY2, 2))} }};",
        f"static const u32 G_IS_BIN_TBL[4]   = {{ {fmt_u32(appfw.words(APPFW_FN_IS_BIN_TBL, 4))} }};",
        f"static const u32 G_OBJ_INST[7]     = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_OBJ_MKTEXT[8]   = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        f"static const u32 G_SC_ALLOC[4]     = {{ {fmt_u32(libsc.words(LIBSC_ALLOC, 4))} }};",
        f"static const u32 G_SC_FREE[4]      = {{ {fmt_u32(libsc.words(LIBSC_FREE, 4))} }};",
        f"static const u32 G_SC_XFER[4]      = {{ {fmt_u32(libsc.words(LIBSC_XFER, 4))} }};",
    ]
    for nm, fn_va, _ in APPFW_GETTERS:
        lines.append(f"static const u32 G_{nm}[5] = {{ {fmt_u32(appfw.words(fn_va, 5))} }};")
    lines.append("static const struct mltn_label_slot MLTN_LABELS[MLTN_NLABELS] = {")
    for va_a, va_b, exp_a, exp_b, txt in label_slots:
        assert len(txt) < 32, f"Label too long for char[32]: {txt!r}"
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{exp_a:08x}u, 0x{exp_b:08x}u, "{txt}" }},')
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def audit_dead_donor_leaf(appfw: Elf64Img):
    assert appfw.u16(LEAF_VA + 0x3E) == 0, f"Donor leaf 0x{LEAF_MID:04x} is LIVE (en9 != 0)!"
    assert appfw.u16(ROW_OWNER_VA + 0x3E) == 0, f"Row owner 0x{ROW_OWNER_MID:04x} is LIVE (en9 != 0)!"
    assert LEAF_MID not in FORBIDDEN_HIJACK_DIDX, f"Donor leaf 0x{LEAF_MID:04x} is in Ver. 2.01 hijack blacklist!"
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u32(LEAF_VA + 0x60) == 0xFFFFFFFF
    assert appfw.relative.get(LEAF_VA + 0x70) == 0x01BF20E0
    assert appfw.u32(LEAF_VA + 0xBC) == 0x00000B81
    for t in range(8):
        tva = 0x51DF8C8 + t * 0x2B30
        for g in range(appfw.u32(tva + 0x10)):
            gva = tva + 0x18 + g * 0x2E0
            for it in range(appfw.u32(gva + 0x08)):
                iva = gva + 0x10 + it * 24
                assert appfw.relative.get(iva + 8, 0) != LEAF_VA
                assert appfw.u64(iva) != LEAF_MID
    leaf_parents, row_parents = [], []
    for i in range(112):
        ent = 0x51DF1C8 + i * 16
        cid, cva = appfw.u32(ent), appfw.relative.get(ent + 8, 0)
        if not cva or not appfw.in_relro(cva, 0x70):
            continue
        for k in range(appfw.u32(cva + 0x60)):
            ce = cva + 0x70 + k * 16
            clva, cdid = appfw.relative.get(ce + 8, 0), appfw.u64(ce)
            if clva == LEAF_VA or cdid == LEAF_MID:
                assert appfw.u16(cva + 0x4C) == 0 and appfw.u16(cva + 0x4E) == 0
                leaf_parents.append((cid, cva))
            if clva == ROW_OWNER_VA or cdid == ROW_OWNER_MID:
                row_parents.append((cid, cva))
    assert len(row_parents) == 0
    our_rows = {ROW_BASE_VA + idx * ROW_BYTES for idx in range(len(ALIASES))}
    for i in range(1425):
        off = 0x51C1858 + i * 16
        mid, lva = appfw.u64(off), appfw.relative.get(off + 8, 0)
        if not lva or mid == ROW_OWNER_MID or not appfw.in_relro(lva, 0xC0):
            continue
        nr, rb = appfw.u32(lva + 0x54), appfw.relative.get(lva + 0x58, 0)
        if rb and 0 < nr <= 64:
            for r in range(nr):
                assert (rb + r * ROW_BYTES) not in our_rows
    assert struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DF8D40 + LEAF_MID * 8, 8)) == (LEAF_GRP, LEAF_MID)
    grp_map = {}
    for k in range(5424):
        ak, gk = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DD2960 + 8 * k, 8))
        if ak in ALIASES:
            grp_map[ak] = gk
    assert grp_map == {a: LEAF_RBTREE_OLD for a in ALIASES}
    for k in range(5424):
        ak, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if ak in ALIASES:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_BASE_VA + ALIASES.index(ak) * ROW_BYTES
    print(f"  [RADIO-LIST AUDIT] leaf 0x{LEAF_MID:04x} (0x{LEAF_VA:08x}, grp={LEAF_GRP}, scr=02e1/04b7, +70=1bf20e0, +bc=0b81, "
          f"{len(leaf_parents)} dead parent) + 8 orphan rows 0x{ROW_OWNER_MID:04x} (RB-tree {LEAF_RBTREE_OLD}->{LEAF_GRP}): 100% PASS!")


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
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"

    guards_d = [
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 10), b"", LEAF_VA + 0x20 - rw_delta),
        (LEAF_VA + 0x64, 0, appfw.at(LEAF_VA + 0x64, 4),  b"", LEAF_VA + 0x64 - rw_delta),
    ]
    labels_d, writes_d = [], []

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
        assert struct.unpack_from("<I", row_buf, 0x18)[0] == 0x000004B7
        assert row_buf[0x1C : 0x1E] == b"\x01\x01"
        assert struct.unpack_from("<H", row_buf, 0x32)[0] == 0
        guards_d.append((rva, 0, bytes(row_buf[:8]), b"", rva - rw_delta))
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
    assert b"Backup_write" not in code and b"LICENSE_TYPE" not in code and b"/usr/data/lut" not in code


def audit_pb_block_zero_internal_str_ptrs(code_bytes: bytes, label: str):
    hits, n = [], len(code_bytes)
    for off in range(0x40, n - 7, 8):
        q, = struct.unpack_from("<Q", code_bytes, off)
        if 0x40 <= q < n:
            end = code_bytes.find(b"\x00", q, min(n, q + 256))
            if end != -1 and (end - q) >= 3 and all(0x20 <= b <= 0x7E for b in code_bytes[q:end]):
                hits.append((hex(off), hex(q), code_bytes[q:end].decode("ascii")))
    assert not hits, f"{label} Section 1B internal ASCII ptrs: {hits[:8]}"


def audit_source_ro_dma():
    txt = (COMMON_DIR / "melanin_tone_block.c").read_text(encoding="utf-8")
    calls = re.findall(r"fn_xfer\s*\(([^,]+),", txt)
    assert len(calls) == 3, f"Expected 3 fn_xfer calls, found {len(calls)}: {calls}"
    for arg0 in calls:
        assert "0u" in arg0, f"NON-RO fn_xfer dir != 0u: {arg0}"
    print(f"  [RO DMA AUDIT] {len(calls)}/{len(calls)} fn_xfer() calls strictly dir == 0u (100% RO)!")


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
             "-mgeneral-regs-only", "-std=gnu11", "-Oz",
             "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
             "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
             "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
             "-fPIC", "-fvisibility=hidden", "-mcmodel=tiny", "-ffixed-x18",
             "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(COMMON_DIR),
             "-c", str(COMMON_DIR / "melanin_tone_block.c"), "-o", str(obj_p)])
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
            "mltn_avail", "mltn_get", "mltn_set", "mltn_commit",
            "mltn_cond", "mltn_worker_main", "mltn_putback", "__rodata_start",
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
        assert want <= set(syms) and syms["mltn_avail"] == 0x40, f"Missing syms: {want - set(syms)}"
        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        audit_isa(code[0x40:ro_s], 0x40, f"{DESIGN} PIC .text", forbid_adrp=True)

        md_g = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0 = syms["mltn_get"]
        g1 = min(v for v in syms.values() if v > g0)
        g_insns = list(md_g.disasm(code[g0:g1], g0))
        bad_g = [f"{i.mnemonic} {i.op_str}" for i in g_insns if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_g, f"mltn_get() must be 100% lock-free, saw {bad_g}"
        assert any(i.mnemonic == "ldr" and "#0x10" in i.op_str for i in g_insns[:10]), "mltn_get() did not load H.data!"

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for rb in block_rows:
            img += rb
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<8I", img, 0x18,
            syms["mltn_avail"], syms["mltn_get"], syms["mltn_set"], syms["mltn_commit"],
            syms["mltn_cond"], len(ALIASES), syms["mltn_worker_main"], syms["mltn_putback"],
        )
        audit_pb_block_zero_internal_str_ptrs(bytes(img), DESIGN)
        print(f"  [CAPSTONE PIC] 0 ADRP, 0 LSE, 0 FP/SIMD, 0 NVRAM, Section 1B 0 ptrs, lock-free mltn_get(), "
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
                assert not mn.startswith(FP_ARITH_PREFIXES) and not FP_SIMD_REG_RE.search(ins.op_str.lower()), \
                    f"L{level} loader FP/SIMD {mn} {ins.op_str}"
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
    test_c = REPO_ROOT / "tools" / "tests" / "test_melanin_tone_v1.c"
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        exe_host = td / "test_melanin_tone_host.exe"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
             "-DHOST_TEST=1", f"-I{COMMON_DIR}", str(test_c), "-o", str(exe_host)])
        out_h = run([str(exe_host)], cwd=td).strip()
        assert "0 failed" in out_h, f"Host test failed:\n{out_h}"
        print(f"  [HOST C TEST] {out_h}")

        a64_bin = STAGE_ROOT / "_tmp_test_mltn_a64"
        try:
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
                 "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11", "-DHOST_TEST=1",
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

    c2_kit  = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
    xpan_c2 = REPO_ROOT / ".build_work" / "build_xpan_stills_v1" / "helper_c2"
    xpan_pp = REPO_ROOT / ".build_work" / "build_xpan_stills_v1" / "helper_pp"

    def find_so(lv: int, des: str) -> Path:
        for d in (STAGE_C2, xpan_c2, c2_kit):
            cand = d / f"libJit_c2_level{lv}_{des}.so"
            if cand.is_file():
                return cand
        raise FileNotFoundError(f"Cannot find libJit_c2_level{lv}_{des}.so")

    peers = ["mlut_ram_c2_v1", "scope_osd_c2_v1", "xpan_stills_c2_v1"]
    apply_steps = [{"level": 16, "design": "xpan_cp_c2_v1", "so_path": find_so(16, "xpan_cp_c2_v1")}]
    apply_steps += [{"level": 37, "design": p, "so_path": find_so(37, p)} for p in peers]
    apply_steps.append({"level": 37, "design": DESIGN, "so_path": find_so(37, DESIGN)})
    check36_steps = [{"level": 36, "design": DESIGN, "so_path": find_so(36, DESIGN)}]
    putback_steps = [{"level": 38, "design": DESIGN, "so_path": find_so(38, DESIGN)}] + [
        {"level": 38, "design": p, "so_path": find_so(38, p)} for p in reversed(peers)
    ] + [{"level": 17, "design": "xpan_cp_c2_v1", "so_path": find_so(17, "xpan_cp_c2_v1")}]
    extra_dirs = (STAGE_PP, xpan_pp) if xpan_pp.is_dir() else (STAGE_PP,)

    rep = l1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=extra_dirs,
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
          f"coexists with {peers}, clean L38 putback!)")
    return rep


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--skip-qemu", action="store_true")
    args = ap.parse_args()

    print(f"=== Building {DESIGN} (Wave 38 Module 1: Inclusive Skin-Tone / Melanin Cinema Lab) ===")
    appfw  = Elf64Img(APPFW_P, EXP_SHA_APPFW)
    libobj = Elf64Img(LIBOBJ_P, EXP_SHA_LIBOBJ)
    libsc  = Elf64Img(LIBSC_P, EXP_SHA_LIBSC)

    verify_ver201_abis(appfw, libsc)
    audit_dead_donor_leaf(appfw)
    audit_source_ro_dma()
    label_slots = build_label_slots(appfw)
    pb_s0, pb_ds, pb_ptr, block_rows = build_sites(appfw, label_slots)
    audit_peer_collisions(pb_ds, pb_ptr)

    for d in (STAGE_HLP, STAGE_PP, STAGE_C2, STAGE_DES):
        d.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=STAGE_ROOT, prefix="_pool_") as td_s:
        pool_h = Path(td_s) / "melanin_tone_pool.h"
        build_pool_header(pool_h, appfw, libobj, libsc, label_slots)
        blk_img, blk_raw_len, rows_off, syms = compile_pic_block(pool_h, block_rows)

    role_off = {
        "rows": rows_off,
        "avail": syms["mltn_avail"], "get": syms["mltn_get"],
        "set": syms["mltn_set"], "commit": syms["mltn_commit"],
        "cond": syms["mltn_cond"],
    }
    hdr_lines = [
        f"/* Generated by tools/builders/build_melanin_tone_v1.py: {DESIGN}. Volatile RAM-only. */",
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
        "static const volatile struct pb_treev pb_trees[PB_N_TREE] = {",
    ]
    for alias in ALIASES:
        hdr_lines.append(f"    {{ 0x07602f70u, {alias}, {LEAF_RBTREE_OLD}, {LEAF_GRP} }},")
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
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only",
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
        "title": "Wave 38 Module 1: Inclusive Skin-Tone / Melanin Cinema Lab (MST 1-10 False Color + 4 Melanin 33^3 MLUTs + Spot Meter)",
        "donor_leaf": {
            "didx": hex(LEAF_MID), "va": hex(LEAF_VA), "sid": hex(LEAF_SID),
            "stock_nrows": STOCK_NROWS, "active_nrows": len(ALIASES),
            "rows_va": hex(ROW_BASE_VA), "aliases": ALIASES,
        },
        "ux_src_id": 47,
        "hw_user_slot": 14,
        "labels": LABELS_TXT,
        "pic_block_bytes": len(blk_img),
        "pic_code_bytes": blk_raw_len,
        "symbols": {k: hex(v) for k, v in sorted(syms.items())},
        "levels": pins,
        "layer1_qemu_ok": bool(l1_rep and l1_rep.get("all_ok")),
    }
    (STAGE_DES / f"{DESIGN}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")
    (STAGE_ROOT / "build_melanin_tone_v1_report.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")
    print(f"\n=== PASS: {DESIGN} built, tested, audited & staged under {STAGE_ROOT} ===")


if __name__ == "__main__":
    main()
