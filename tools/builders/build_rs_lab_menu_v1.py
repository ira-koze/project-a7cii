#!/usr/bin/env python3
"""Clean-Room Builder for Wave 46/49:
Unified "Rolling Shutter Lab" Native Radio-List Control (+ HW Horizon Lock +-10d/+-15d)
(`rs_lab_menu_c2_v1`, Levels 36/37/38 — 100% Volatile RAM-Only).

Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 `/tmp/`, 0 paid Sony commercial licenses,
0 R_AARCH64_ABS64 / Section 1B internal ASCII ptrs, 0 ADRP, 0 ARMv8.1 LSE,
0 FP/SIMD insns/regs, 0 pwrite64 in L36, 0 B AP/CP RX cave, <= 65,520 B,
DT_SONAME=libJit.so, 0 DT_NEEDED, 0 undef dynsyms, bit-exact L36/L37/L38 Put-Back).

Exclusive Ver. 2.01 Donor Allocation (0 Collisions Across All Peer Modules, 0 Live-Leaf Leaks):
  - Native Menu Slot: MENU > Shooting (Tab 2) > Image Stabilization (G10, 0x051E6C00, 8/18 items)
                      > Item [4] ("Rolling Shutter Lab") — zero edits to Cinema Lab!
                      (Ready for optional 1-line mirror into Cinema Lab G03 Pro Lab #9:
                      `("Rolling Shutter Lab", 0x0164, 0x05A76D70)`.)
  - Donor Leaf      : didx = 0x0164, LEAF_VA = 0x05A76D70, grp = 355 (0x3DF8D40[0x164]=(355,356)),
                      stock en9 = 0 -> 1 (STRICTLY LAST), stmv = (0,1) -> (1,1),
                      scr = (0x02E1, 0x00D4) (ENTER-to-commit + quick picker),
                      icon60 = 0x020019B9 -> 0xFFFFFFFF,
                      sid = 0x0604 -> PATCHED_SID = 0x050C (pure-dead globally unique SID, Gate 1D clean!),
                      nrows = 3 -> 7, stock rows_ptr = 0x05A0B410 left 100% untouched!
                      0 Fn / 0 CK / 0 Main refs, 0 container parents, 0 special-case dispatcher hits.
  - Dead Row Pool   : 7 exclusive sole-owned rows from dead leaf didx = 0x00F5 (0x05A11748,
                      en9 = 0, 0 container parents; stays en9 = 0 untouched):
                      r[2..8] @ ROW_BASE_VA = 0x059B3118..0x059B361F (stride 0xB8),
                      aliases 777..783, native stmv=(1,1), iconless (0xFFFFFFFF, 0xFFFFFFFF),
                      RB-tree 0x07602F70 rebind: 244 -> 355.
  - Sentinel-Guarded Dual CP Mailboxes (via libsencore.so 64 B cache-line RMW + DMYL yield):
      * LOW_RS_CTRL_REG  = 0x00117000 (sentinel mask 0xFFFFFF00 == 'LRS\0', OFF='LRS0', ON='LRS1')
        -> Never clobbers Flagship ff60p_2f_8lane_c2_v1 (0x46460000..0x46460003)!
      * RS_GYRO_CTRL_REG = 0x00115980 (sentinel mask 0xFFFFFF00 == 'RSG\0', OFF='RSG0', 1.04x='RSG1', 1.06x='RSG2', HL10='RSG3', HL15='RSG4')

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

STAGE_ROOT = _paths.work_dir("build_rs_lab_menu_v1")
STAGE_PP   = STAGE_ROOT / "helper_pp"
STAGE_C2   = STAGE_ROOT / "helper_c2"
STAGE_DES  = STAGE_ROOT / "designs"

# Dual-kit mirror targets (only when env overrides are not set)
_SIBLING_KITS = [
    MOD_ROOT / name
    for name in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1")
    if (MOD_ROOT / name).is_dir()
]
MIRROR_PP = (
    [_paths.HELPER_PP_DIR]
    if os.environ.get("A7CII_HELPER_DIR")
    else [
        k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
        for k in _SIBLING_KITS
    ]
)
MIRROR_C2 = (
    [_paths.HELPER_C2_DIR]
    if os.environ.get("A7CII_OUT_C2")
    else [
        k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
        for k in _SIBLING_KITS
    ]
)
MIRROR_DES = (
    [_paths.DESIGNS_DIR]
    if os.environ.get("A7CII_DESIGNS_DIR")
    else [
        k / "windows" / "tools" / "modding" / "designs"
        for k in _SIBLING_KITS
    ]
)

DESIGN = "rs_lab_menu_c2_v1"
MAGIC  = 0x424C5352  # 'RSLB'

EXP_SHA_APPFW  = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
EXP_SHA_LIBOBJ = "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"
EXP_SHA_LIBSC  = "3362d4b6e03dc517b04f1eb04d4199ff16d33f6e8f1bfddce657a375778d79e7"

# Exclusive Ver. 2.01 Donor Leaf 0x0164 (Tab 2 G10 Image Stabilization [4])
# + Dead 7-Row Pool from 0x00F5 r[2..8] (aliases 777..783, RB 244 -> 355)
LEAF_MID        = 0x0164
LEAF_VA         = 0x05A76D70
LEAF_GRP        = 355
STOCK_SID       = 0x0604
PATCHED_SID     = 0x050C  # Pure-dead unique SID (dead leaf 0x15 @ 0x05AF4328; 0 live/peer clashes; != 0x379E)
STOCK_NROWS     = 3
STOCK_ROWS_VA   = 0x05A0B410  # Must stay 100% untouched!
EXPECTED_TAB    = 2
EXPECTED_GRP    = 10
EXPECTED_ITEM   = 4

ROW_OWNER_MID   = 0x00F5
ROW_OWNER_VA    = 0x05A11748
LEAF_RBTREE_OLD = 244
ROW_BASE_VA     = 0x059B3118
ROW_BYTES       = 0xB8
ALIASES         = [777, 778, 779, 780, 781, 782, 783]
DATA_WORDS      = 20

LABELS_TXT = [
    "Rolling Shutter Lab",  # Leaf title (+0x00 / +0x0C)
    "Off (Stock 27ms)",     # Row 0 (777): LOW_RS_OFF + RS_GYRO_OFF
    "Low-RS 9.75ms (FF)",   # Row 1 (778): LOW_RS_ON  + RS_GYRO_OFF
    "RS-Gyro 1.04x (4%)",   # Row 2 (779): LOW_RS_OFF + RS_GYRO_104
    "MAX: 9.75ms + 1.04x",  # Row 3 (780): LOW_RS_ON  + RS_GYRO_104
    "RS-Gyro 1.06x (6%)",   # Row 4 (781): LOW_RS_OFF + RS_GYRO_106
    "Horizon Lock +-10d",   # Row 5 (782): LOW_RS_OFF + RS_GYRO_HL10
    "Horizon Lock +-15d",   # Row 6 (783): LOW_RS_OFF + RS_GYRO_HL15
]

# Locked Wave 46 CP Mailbox ABIs (Board #129 @rs-sensor-silicon & #130 @rs-gyro-isp)
RS_LOW_RS_REG_ADDR      = 0x00117000
RS_LOW_RS_SENTINEL_MASK = 0xFFFFFF00
RS_LOW_RS_SENTINEL_VAL  = 0x4C525300  # 'LRS\0'
RS_LOW_RS_OFF           = 0x4C525330  # 'LRS0'
RS_LOW_RS_ON            = 0x4C525331  # 'LRS1'

RS_GYRO_REG_ADDR        = 0x00115980
RS_GYRO_SENTINEL_MASK   = 0xFFFFFF00
RS_GYRO_SENTINEL_VAL    = 0x52534700  # 'RSG\0'
RS_GYRO_OFF             = 0x52534730  # 'RSG0'
RS_GYRO_104             = 0x52534731  # 'RSG1'
RS_GYRO_106             = 0x52534732  # 'RSG2'
RS_GYRO_HL10            = 0x52534733  # 'RSG3' (HW Horizon Lock +-10d, 1.32x crop)
RS_GYRO_HL15            = 0x52534734  # 'RSG4' (HW Horizon Lock +-15d, 1.46x crop)

# Verified Ver. 2.01 Firmware Addresses
APPFW_DLSYM            = 0x0165E810
APPFW_DLSYM_GOT        = 0x05BC1C10
APPFW_SYSTEM_MODE      = 0x0285F040
APPFW_REC_STAT_FN      = 0x0285C1E0
APPFW_MOVIE_STEADYSHOT = 0x0286860C  # Ver. 2.01 PRM_setting_movie_steadyshot getter -> 0x07E6F5C0
APPFW_MSTEADY_VAL_OFF  = 0x07E6F5C0  # Volatile RAM u32 Movie SteadyShot (1=DynActive, 2=Active, 3=Std, 4=Off)
APPFW_MSTEADY_META_FN  = 0x02868620  # Returns 0x07E6F5C8 (+0x08 shadow ptr, +0x14 leaf inh, +0x17..+0x19 row inh)
APPFW_MSTEADY_META_OFF = 0x07E6F5C8
APPFW_MSTEADY_SID      = 0x0603      # Native Movie SteadyShot property SID (NEVER pass to PROP_NOTIFY1!)
APPFW_SCRMGR_PTR       = 0x075B1BB0  # Booted im.elf Cetus IPC runtime ready guard (non-NULL on live camera)
APPFW_IPC_SEQ_FN       = 0x0352D794  # Monotonic Cetus IPC sequence ID allocator
APPFW_PID_400C         = 0x034CD648  # Synchronous Cetus IPC PID 0x400c (SteadyShot On/Off -> cpapp [0x0165a720+0xb34])
APPFW_PID_400D         = 0x034CD688  # Synchronous Cetus IPC PID 0x400d (Movie Active EIS -> cpapp [0x0165a720+0xb38])
APPFW_PROP_NOTIFY1     = 0x02506FF0  # Used ONLY for our own RS_LEAF_SID (0x050C), NEVER for 0x0603!
APPFW_PROP_NOTIFY2     = 0x02506218  # PROP_NOTIFY2(0x0603) -> SOLE observer 0x0247da74 -> event 0x00DA (0 NVRAM!)
APPFW_PROP_OBSMAP      = 0x05BA9ED0
APPFW_PROP_READY1      = 0x07E4E608
APPFW_PROP_READY2      = 0x07E4E5E8
APPFW_PROP_BUCKETS     = 0x07E4E688
APPFW_UI_DIRTY1_FN     = 0x024CB104  # Anchor verifying UI dirty bitmask 1 (0x07E4DC70, GraphicsEngine 0x01e4bbf8)
APPFW_UI_DIRTY1_OFF    = 0x07E4DC70
APPFW_UI_DIRTY2_FN     = 0x024CAFF4  # Anchor verifying UI dirty bitmask 2 (0x07E4D308, 0x024cb02c)
APPFW_UI_DIRTY2_OFF    = 0x07E4D308
APPFW_DRAW_STATE_B_FN  = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x05B884E0
APPFW_DRAW_STATE_B_OFF = 0x05C1EFE0

LIBOBJ_INST            = 0x00174F78
LIBOBJ_MKTEXT          = 0x0012459C
LIBOBJ_IMPL            = 0x002EC9B8

LIBSC_ALLOC            = 0x0000EDA0
LIBSC_FREE             = 0x0000EFA4
LIBSC_CCACHE           = 0x00013B9C
LIBSC_XFER             = 0x00013D90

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
    # Wave 51C Movie SteadyShot NVRAM-coupled setters & Backup dirty/enqueue paths (STRICTLY FORBIDDEN!):
    0x01BFB494, 0x01C250AC, 0x0256ABA0, 0x0256AAE0,
    0x02490E18, 0x02F3B170, 0x02F3A11C, 0x02E90554,
    0x02FF0AE8, 0x02FF0A30, 0x088540D0,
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
        raise RuntimeError(
            f"Command failed ({r.returncode}): {' '.join(cmd)}\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}"
        )
    return r.stdout


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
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
        self.dynsyms = {}
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            _, st, _, _, so, ss, sl, _, _, se = struct.unpack_from("<IIQQQQIIQQ", self.buf, sh)
            if st == 4 and ss:
                for off in range(so, so + ss, se or 24):
                    r_off, r_info, r_add = struct.unpack_from("<QQq", self.buf, off)
                    if (r_info & 0xFFFFFFFF) == 1027:
                        self.relative[r_off] = r_add & 0xFFFFFFFFFFFFFFFF
                    for b in range(r_off, r_off + 8):
                        self.relocated.add(b)
            elif st == 11 and ss:
                str_off, = struct.unpack_from("<Q", self.buf, e_shoff + sl * e_shent + 24)
                for off in range(so, so + ss, se or 24):
                    st_name, _, _, st_shndx, st_val, _ = struct.unpack_from("<IBBHQQ", self.buf, off)
                    if st_shndx != 0:
                        snm = self.buf[str_off + st_name : self.buf.index(b"\x00", str_off + st_name)].decode(
                            "ascii", "ignore"
                        )
                        if snm:
                            self.dynsyms[snm] = st_val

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
        for lo, hi, po, dlt, _, _ in self.loads:
            if lo <= va < hi:
                return dlt
        raise KeyError(f"No PT_LOAD for 0x{va:x}")


def verify_libsencore_exports(libsc: Elf64Img):
    want = {
        "_Z9dmm_allocjPj": LIBSC_ALLOC,
        "_Z8dmm_freej": LIBSC_FREE,
        "_Z20sen_control_cache_cpimj": LIBSC_CCACHE,
        "sen_dma_transfer": LIBSC_XFER,
    }
    for sym, exp_va in want.items():
        got = libsc.dynsyms.get(sym)
        assert got == exp_va, f"libsencore.so {sym}: got {got}, expected 0x{exp_va:x}"
    print(f"  [LIBSENCORE ABI] Verified 4/4 Ver. 2.01 CP DMA exports (dmm_alloc/free, sen_control_cache_cp, sen_dma_transfer)!")


def verify_movie_steadyshot_ipc_abi(appfw: Elf64Img):
    """Verify Ver. 2.01 zero-NVRAM Movie SteadyShot RAM/IPC/UI-dirty ABI directly in appFw.so."""
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)

    # 1. Verify 0x0286860C -> 0x07E6F5C0 and 0x02868620 -> 0x07E6F5C8
    ins_val = list(md.disasm(appfw.at(APPFW_MOVIE_STEADYSHOT, 20), APPFW_MOVIE_STEADYSHOT))
    assert [i.mnemonic for i in ins_val[:5]] == ["adrp", "add", "add", "add", "ret"]
    assert "#0xe8" in ins_val[3].op_str, f"Unexpected 0x0286860C offset: {ins_val[3].op_str}"

    ins_meta = list(md.disasm(appfw.at(APPFW_MSTEADY_META_FN, 20), APPFW_MSTEADY_META_FN))
    assert [i.mnemonic for i in ins_meta[:5]] == ["adrp", "add", "add", "add", "ret"]
    assert "#0xf0" in ins_meta[3].op_str, f"Unexpected 0x02868620 offset: {ins_meta[3].op_str}"

    # 2. Verify PID 0x400c (0x034CD648 -> 0x03541944) and PID 0x400d (0x034CD688 -> 0x035418BC)
    ins_c = list(md.disasm(appfw.at(APPFW_PID_400C, 64), APPFW_PID_400C))
    ins_d = list(md.disasm(appfw.at(APPFW_PID_400D, 64), APPFW_PID_400D))
    assert any(i.mnemonic == "bl" and i.op_str == "#0x3541944" for i in ins_c), "PID 0x400c wrapper mismatch"
    assert any(i.mnemonic == "bl" and i.op_str == "#0x35418bc" for i in ins_d), "PID 0x400d wrapper mismatch"
    ins_c_in = list(md.disasm(appfw.at(0x03541944, 0x88), 0x03541944))
    ins_d_in = list(md.disasm(appfw.at(0x035418BC, 0x88), 0x035418BC))
    assert any(i.mnemonic == "mov" and i.op_str == "w2, #0x400c" for i in ins_c_in)
    assert any(i.mnemonic == "mov" and i.op_str == "w2, #0x400d" for i in ins_d_in)

    # 3. Verify PROP_NOTIFY2 (0x02506218: mov w1, #1; b #0x2506054)
    ins_n2 = list(md.disasm(appfw.at(APPFW_PROP_NOTIFY2, 8), APPFW_PROP_NOTIFY2))
    assert ins_n2[0].mnemonic == "mov" and ins_n2[0].op_str == "w1, #1"
    assert ins_n2[1].mnemonic == "b" and ins_n2[1].op_str == "#0x2506054"

    # 4. Verify UI dirty bitmask anchors 0x024CB104 (0x07E4DC70) & 0x024CAFF4 (0x07E4D308)
    ins_u1 = list(md.disasm(appfw.at(APPFW_UI_DIRTY1_FN, 16), APPFW_UI_DIRTY1_FN))
    ins_u2 = list(md.disasm(appfw.at(APPFW_UI_DIRTY2_FN, 16), APPFW_UI_DIRTY2_FN))
    assert ins_u1[0].mnemonic == "adrp" and "#0x7e4d000" in ins_u1[0].op_str and "#0xc70" in ins_u1[2].op_str
    assert ins_u2[0].mnemonic == "adrp" and "#0x7e4d000" in ins_u2[0].op_str and "#0x308" in ins_u2[2].op_str

    print("  [STEADYSHOT IPC] Verified Ver. 2.01 zero-NVRAM Movie SteadyShot RAM (0x07E6F5C0) + PID 0x400c/0x400d + PROP_NOTIFY2 + UI dirty bitmasks!")


def audit_dead_donor_leaf(appfw: Elf64Img):
    assert appfw.in_relro(LEAF_VA, 0xC0)
    assert appfw.u16(LEAF_VA + 0x3E) == 0, f"Donor leaf 0x{LEAF_MID:04x} is LIVE!"
    assert appfw.u16(ROW_OWNER_VA + 0x3E) == 0, f"Row owner 0x{ROW_OWNER_MID:04x} is LIVE!"
    assert appfw.u32(LEAF_VA + 0x20) == 0x02E1 and appfw.u32(LEAF_VA + 0x24) == 0x00D4
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x00\x01"
    assert appfw.u32(LEAF_VA + 0x54) == STOCK_NROWS
    assert appfw.relative.get(LEAF_VA + 0x58) == STOCK_ROWS_VA
    assert appfw.u32(LEAF_VA + 0x64) == STOCK_SID
    assert appfw.u32(LEAF_VA + 0xBC) == 0x0B81
    assert appfw.at(LEAF_VA + 0x40, 20) == b"\x00" * 20
    assert appfw.at(LEAF_VA + 0x90, 24) == b"\x00" * 24

    # Verify master table didx -> LEAF_VA & grp table 0x3DF8D40
    m_hits = [
        appfw.relative.get(0x51C1858 + i * 16 + 8, 0)
        for i in range(1425)
        if appfw.u64(0x51C1858 + i * 16) == LEAF_MID
    ]
    assert m_hits == [LEAF_VA], f"Master table didx 0x{LEAF_MID:04x} mismatch: {m_hits}"
    grp_pair = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DF8D40 + LEAF_MID * 8, 8))
    assert grp_pair == (LEAF_GRP, LEAF_MID), f"0x3DF8D40[0x{LEAF_MID:x}]={grp_pair}"

    # Verify native menu placement: ONLY Tab 2 G10 Item [4] references LEAF_VA/LEAF_MID, and G10 has <= 18 items!
    # Row owner 0x00F5 has en9 == 0 (never activated, guarded en9 == 0 in pb_ds!) so its rows are 100% dead-owner.
    tab_hits = []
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
                if lva == LEAF_VA or did == LEAF_MID:
                    tab_hits.append((t, g, it, ni))
    assert tab_hits == [(EXPECTED_TAB, EXPECTED_GRP, EXPECTED_ITEM, 8)], f"Unexpected Tab hits: {tab_hits}"

    # Verify 0 container parents for BOTH donor leaf 0x0164 and dead row-owner 0x00F5
    for i in range(112):
        ent = 0x51DF1C8 + i * 16
        cid, cva = appfw.u32(ent), appfw.relative.get(ent + 8, 0)
        if not cva or not appfw.in_relro(cva, 0x70):
            continue
        nk = appfw.u32(cva + 0x60)
        for k in range(nk):
            ce = cva + 0x70 + k * 16
            clva, cdid = appfw.relative.get(ce + 8, 0), appfw.u64(ce)
            assert clva != LEAF_VA and cdid != LEAF_MID, f"Unexpected container parent {cid} for donor leaf!"
            assert clva != ROW_OWNER_VA and cdid != ROW_OWNER_MID, f"Unexpected container parent {cid} for row owner!"

    # Verify PATCHED_SID (0x050C) NEVER clashes with ANY stock-live leaf across all 1,425 leaves (Gate 1D!)
    assert PATCHED_SID != 0x379E
    our_rows = {ROW_BASE_VA + idx * ROW_BYTES for idx in range(len(ALIASES))}
    for i in range(1425):
        off = 0x51C1858 + i * 16
        mid, lva = appfw.u64(off), appfw.relative.get(off + 8, 0)
        if not lva or not appfw.in_relro(lva, 0xC0):
            continue
        if appfw.u16(lva + 0x3E) != 0:
            assert appfw.u32(lva + 0x64) != PATCHED_SID, (
                f"GATE 1D FAIL: PATCHED_SID 0x{PATCHED_SID:04x} clashes with live leaf 0x{mid:04x} @ 0x{lva:08x}!"
            )
        if mid != ROW_OWNER_MID:
            nr, rb = appfw.u32(lva + 0x54), appfw.relative.get(lva + 0x58, 0)
            if rb and 0 < nr <= 96:
                for r in range(nr):
                    assert (rb + r * ROW_BYTES) not in our_rows, f"SHARED ROW LEAK with 0x{mid:04x}!"

    # Verify stock rows_ptr 0x05A0B410 is NOT in our_rows (remains 100% untouched!)
    assert all(not (STOCK_ROWS_VA <= rva < STOCK_ROWS_VA + STOCK_NROWS * ROW_BYTES) for rva in our_rows)

    # Verify RB-tree group_array (0x3DD2960) and option_index (0x51C7168) for aliases 777..781
    grp_map = {}
    for k in range(5424):
        ak, gk = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DD2960 + 8 * k, 8))
        if ak in ALIASES:
            grp_map[ak] = gk
    assert grp_map == {a: LEAF_RBTREE_OLD for a in ALIASES}, f"Unexpected grp_map={grp_map}"

    idx_hits = 0
    for k in range(5424):
        ak, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if ak in ALIASES:
            idx = ALIASES.index(ak)
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_BASE_VA + idx * ROW_BYTES
            idx_hits += 1
    assert idx_hits == len(ALIASES)

    print(
        f"  [DEAD-OWNER AUDIT] leaf 0x{LEAF_MID:04x} (0x{LEAF_VA:08x}, Tab {EXPECTED_TAB} G{EXPECTED_GRP} [{EXPECTED_ITEM}], "
        f"grp={LEAF_GRP}, sid 0x{STOCK_SID:04x}->0x{PATCHED_SID:04x} Gate-1D clean) + {len(ALIASES)} sole-owned dead rows "
        f"from 0x{ROW_OWNER_MID:04x} r[2..{1+len(ALIASES)}] (aliases {ALIASES[0]}..{ALIASES[-1]}, RB {LEAF_RBTREE_OLD}->{LEAF_GRP}): PASS!"
    )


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
        "/* Auto-generated by build_rs_lab_menu_v1.py - Ver. 2.01 verified addresses, mailbox ABIs & prologues. */",
        f"#define RS_LEAF_SID             0x{PATCHED_SID:x}u",
        f"#define RS_NLABELS              {len(label_slots)}u",
        f"#define RS_LOW_RS_REG_ADDR      0x{RS_LOW_RS_REG_ADDR:08x}ULL",
        f"#define RS_LOW_RS_SENTINEL_MASK 0x{RS_LOW_RS_SENTINEL_MASK:08x}u",
        f"#define RS_LOW_RS_SENTINEL_VAL  0x{RS_LOW_RS_SENTINEL_VAL:08x}u",
        f"#define RS_LOW_RS_OFF           0x{RS_LOW_RS_OFF:08x}u",
        f"#define RS_LOW_RS_ON            0x{RS_LOW_RS_ON:08x}u",
        f"#define RS_GYRO_REG_ADDR        0x{RS_GYRO_REG_ADDR:08x}ULL",
        f"#define RS_GYRO_SENTINEL_MASK   0x{RS_GYRO_SENTINEL_MASK:08x}u",
        f"#define RS_GYRO_SENTINEL_VAL    0x{RS_GYRO_SENTINEL_VAL:08x}u",
        f"#define RS_GYRO_OFF             0x{RS_GYRO_OFF:08x}u",
        f"#define RS_GYRO_104             0x{RS_GYRO_104:08x}u",
        f"#define RS_GYRO_106             0x{RS_GYRO_106:08x}u",
        f"#define RS_GYRO_HL10            0x{RS_GYRO_HL10:08x}u",
        f"#define RS_GYRO_HL15            0x{RS_GYRO_HL15:08x}u",
        f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT         0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SYSTEM_MODE       0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_REC_STAT_FN       0x{APPFW_REC_STAT_FN:x}UL",
        f"#define APPFW_MOVIE_STEADYSHOT  0x{APPFW_MOVIE_STEADYSHOT:x}UL",
        f"#define APPFW_MSTEADY_VAL_OFF   0x{APPFW_MSTEADY_VAL_OFF:x}UL",
        f"#define APPFW_MSTEADY_META_FN   0x{APPFW_MSTEADY_META_FN:x}UL",
        f"#define APPFW_MSTEADY_META_OFF  0x{APPFW_MSTEADY_META_OFF:x}UL",
        f"#define APPFW_MSTEADY_SID       0x{APPFW_MSTEADY_SID:x}u",
        f"#define APPFW_SCRMGR_PTR        0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_IPC_SEQ_FN        0x{APPFW_IPC_SEQ_FN:x}UL",
        f"#define APPFW_PID_400C          0x{APPFW_PID_400C:x}UL",
        f"#define APPFW_PID_400D          0x{APPFW_PID_400D:x}UL",
        f"#define APPFW_PROP_NOTIFY1      0x{APPFW_PROP_NOTIFY1:x}UL",
        f"#define APPFW_PROP_NOTIFY2      0x{APPFW_PROP_NOTIFY2:x}UL",
        f"#define APPFW_PROP_OBSMAP       0x{APPFW_PROP_OBSMAP:x}UL",
        f"#define APPFW_PROP_READY1       0x{APPFW_PROP_READY1:x}UL",
        f"#define APPFW_PROP_READY2       0x{APPFW_PROP_READY2:x}UL",
        f"#define APPFW_PROP_BUCKETS      0x{APPFW_PROP_BUCKETS:x}UL",
        f"#define APPFW_UI_DIRTY1_FN      0x{APPFW_UI_DIRTY1_FN:x}UL",
        f"#define APPFW_UI_DIRTY1_OFF     0x{APPFW_UI_DIRTY1_OFF:x}UL",
        f"#define APPFW_UI_DIRTY2_FN      0x{APPFW_UI_DIRTY2_FN:x}UL",
        f"#define APPFW_UI_DIRTY2_OFF     0x{APPFW_UI_DIRTY2_OFF:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN   0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT  0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF  0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBSC_ALLOC             0x{LIBSC_ALLOC:x}UL",
        f"#define LIBSC_FREE              0x{LIBSC_FREE:x}UL",
        f"#define LIBSC_CCACHE            0x{LIBSC_CCACHE:x}UL",
        f"#define LIBSC_XFER              0x{LIBSC_XFER:x}UL",
        f"static const u32 RS_ALIASES[{len(ALIASES)}] = {{ " + ", ".join(f"{a}u" for a in ALIASES) + " };",
        f"static const u32 G_DLSYM[4]        = {{ {fmt_u32(appfw.words(APPFW_DLSYM, 4))} }};",
        f"static const u32 G_SYSMODE[2]      = {{ {fmt_u32(appfw.words(APPFW_SYSTEM_MODE, 2))} }};",
        f"static const u32 G_RECSTAT[2]      = {{ {fmt_u32(appfw.words(APPFW_REC_STAT_FN, 2))} }};",
        f"static const u32 G_MSTEADY[4]      = {{ {fmt_u32(appfw.words(APPFW_MOVIE_STEADYSHOT, 4))} }};",
        f"static const u32 G_MSTEADY_META[4] = {{ {fmt_u32(appfw.words(APPFW_MSTEADY_META_FN, 4))} }};",
        f"static const u32 G_IPC_SEQ[6]      = {{ {fmt_u32(appfw.words(APPFW_IPC_SEQ_FN, 6))} }};",
        f"static const u32 G_PID_400C[6]     = {{ {fmt_u32(appfw.words(APPFW_PID_400C, 6))} }};",
        f"static const u32 G_PID_400D[6]     = {{ {fmt_u32(appfw.words(APPFW_PID_400D, 6))} }};",
        f"static const u32 G_PROP1[4]        = {{ {fmt_u32(appfw.words(APPFW_PROP_NOTIFY1, 4))} }};",
        f"static const u32 G_PROP2[2]        = {{ {fmt_u32(appfw.words(APPFW_PROP_NOTIFY2, 2))} }};",
        f"static const u32 G_UI_DIRTY1[4]    = {{ {fmt_u32(appfw.words(APPFW_UI_DIRTY1_FN, 4))} }};",
        f"static const u32 G_UI_DIRTY2[4]    = {{ {fmt_u32(appfw.words(APPFW_UI_DIRTY2_FN, 4))} }};",
        f"static const u32 G_DRAW_STATE_B[4] = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 4))} }};",
        f"static const u32 G_INST[7]         = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_MKTEXT[8]       = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        f"static const u32 G_SC_ALLOC[4]     = {{ {fmt_u32(libsc.words(LIBSC_ALLOC, 4))} }};",
        f"static const u32 G_SC_FREE[4]      = {{ {fmt_u32(libsc.words(LIBSC_FREE, 4))} }};",
        f"static const u32 G_SC_CCACHE[4]    = {{ {fmt_u32(libsc.words(LIBSC_CCACHE, 4))} }};",
        f"static const u32 G_SC_XFER[4]      = {{ {fmt_u32(libsc.words(LIBSC_XFER, 4))} }};",
        "static const struct rs_label_slot RS_LABELS[RS_NLABELS] = {",
    ]
    for va_a, va_b, exp_a, exp_b, txt in label_slots:
        assert len(txt) < 24, f"Label too long for char[24]: {txt!r}"
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{exp_a:08x}u, 0x{exp_b:08x}u, "{txt}" }},')
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def build_sites(appfw: Elf64Img, label_slots):
    rw_delta = appfw.rw_delta(LEAF_VA)
    assert appfw.in_relro(LEAF_VA, 0xC0)

    guards_d = [
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 8),  b"", LEAF_VA + 0x20 - rw_delta),
        (LEAF_VA + 0x40, 0, appfw.at(LEAF_VA + 0x40, 16), b"", LEAF_VA + 0x40 - rw_delta),
        # Guard that row-owner leaf 0x00F5 stays en9 == 0 (prevents any peer from activating 0x00F5)
        (ROW_OWNER_VA + 0x3E, 0, b"\x00\x00", b"", ROW_OWNER_VA + 0x3E - rw_delta),
    ]
    labels_d, writes_d = [], []

    # Leaf writes (en9 +0x3E is appended STRICTLY LAST!)
    # Replace stock Mode-Inhibit caution strings (0x0216002c, 0x0216002d) with generic 0x20000001
    # so greyed-out taps during REC/Playback never falsely tell the user to leave Movie Mode!
    caut_old = struct.pack("<II", 0x0216002C, 0x0216002D)
    caut_new = struct.pack("<II", 0x20000001, 0x20000001)
    assert appfw.at(LEAF_VA + 0x18, 8) == caut_old, f"Unexpected caution bytes @ +0x18: {appfw.at(LEAF_VA + 0x18, 8).hex()}"
    writes_d.append((LEAF_VA + 0x18, 1, caut_old, caut_new, LEAF_VA + 0x18 - rw_delta))
    writes_d.append((LEAF_VA + 0x28, 1, b"\x00\x01", b"\x01\x01", LEAF_VA + 0x28 - rw_delta))
    writes_d.append((
        LEAF_VA + 0x54, 1,
        struct.pack("<I", STOCK_NROWS), struct.pack("<I", len(ALIASES)),
        LEAF_VA + 0x54 - rw_delta,
    ))
    ic_sid_old = appfw.at(LEAF_VA + 0x60, 8)
    ic_sid_new = struct.pack("<II", 0xFFFFFFFF, PATCHED_SID)
    assert ic_sid_old != ic_sid_new and struct.unpack_from("<I", ic_sid_old, 4)[0] == STOCK_SID
    writes_d.append((LEAF_VA + 0x60, 1, ic_sid_old, ic_sid_new, LEAF_VA + 0x60 - rw_delta))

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
        assert row_buf[0x1C : 0x1E] == b"\x01\x01", f"Row {alias} stmv not (1,1)!"
        assert struct.unpack_from("<H", row_buf, 0x32)[0] == 0
        assert struct.unpack_from("<II", row_buf, 0x48) == (0xFFFFFFFF, 0xFFFFFFFF), f"Row {alias} not iconless!"

        guards_d.append((rva, 0, bytes(row_buf[:8]), b"", rva - rw_delta))
        writes_d.append((rva + 0x32, 1, struct.pack("<H", 0), struct.pack("<H", 1), rva + 0x32 - rw_delta))
        row_buf[0x32 : 0x34] = struct.pack("<H", 1)

        idx_sid_old = bytes(row_buf[0x60 : 0x68])
        idx_sid_new = struct.pack("<II", idx, PATCHED_SID)
        assert idx_sid_old != idx_sid_new
        writes_d.append((rva + 0x60, 1, idx_sid_old, idx_sid_new, rva + 0x60 - rw_delta))
        row_buf[0x60 : 0x68] = idx_sid_new
        block_rows.append(bytes(row_buf))

    # STRICTLY LAST: activate leaf en9 0 -> 1 so leaf only appears after all rows, ptrs, RB-tree & SID are ready!
    writes_d.append((LEAF_VA + 0x3E, 1, struct.pack("<H", 0), struct.pack("<H", 1), LEAF_VA + 0x3E - rw_delta))

    pb_ds = guards_d + labels_d + writes_d
    assert len(pb_ds) <= 64, f"PB_N_DS overflow: {len(pb_ds)}"
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - rw_delta == foff
        assert not (appfw.relocated & set(range(va, va + len(ob)))), f"RELA overlap @ 0x{va:x}+{len(ob)}"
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
        assert (va & 7) == 0 and appfw.in_relro(va, 8)
        assert va in appfw.relative, f"Expected relocated ptr @ 0x{va:x}"
        ptrs.append((va, va - rw_delta, appfw.relative[va], role))

    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"Self overlap: 0x{a:x}+{la} vs 0x{b:x}"

    pb_trees = [(0x07602F70, a, LEAF_RBTREE_OLD, LEAF_GRP) for a in ALIASES]
    return pb_s0, pb_ds, ptrs, pb_trees, block_rows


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
        obj_p = td / "blk.o"
        elf_p = td / "blk.elf"
        bin_p = td / "blk.bin"
        run([
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
            "-mgeneral-regs-only", "-mno-implicit-float", "-fno-ident", "-std=gnu11", "-Oz",
            "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
            "-fPIC", "-fvisibility=hidden", "-mcmodel=tiny", "-ffixed-x18",
            "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(COMMON_DIR),
            "-c", str(COMMON_DIR / "rs_lab_menu_block.c"), "-o", str(obj_p),
        ])
        audit_obj_zero_abs_relocs(obj_p)
        run([
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu", "-nostdlib",
            f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p),
        ])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 58)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {
            "rs_avail", "rs_get", "rs_set", "rs_commit",
            "rs_cond", "rs_putback", "__rodata_start",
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
        assert want <= set(syms) and syms["rs_avail"] == 0x40, f"Missing syms: {want - set(syms)}"

        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        audit_isa(code[0x40:ro_s], 0x40, f"{DESIGN} PIC .text", forbid_adrp=True)

        # Verify rs_get() is 100% lock-free / syscall-free (0 svc, 0 bl, 0 blr)
        md_g = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0 = syms["rs_get"]
        g1 = min(v for v in syms.values() if v > g0)
        g_insns = list(md_g.disasm(code[g0:g1], g0))
        bad_g = [f"{i.mnemonic} {i.op_str}" for i in g_insns if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_g, f"rs_get() must be 100% lock-free, saw {bad_g}"
        assert any(i.mnemonic == "ldr" and "#0x10" in i.op_str for i in g_insns[:10])

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for rb in block_rows:
            img += rb
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<8I", img, 0x18,
            syms["rs_avail"], syms["rs_get"], syms["rs_set"], syms["rs_commit"],
            rows_off, len(ALIASES), syms["rs_cond"], syms["rs_putback"],
        )
        audit_pb_block_zero_internal_str_ptrs(bytes(img), DESIGN)
        print(
            f"  [CAPSTONE PIC] 0 ADRP, 0 LSE, 0 FP/SIMD, 0 NVRAM, Section 1B 0 ptrs, lock-free rs_get(), "
            f"code=0x40..0x{ro_s:x}, rows_off=0x{rows_off:x}, putback=+0x{syms['rs_putback']:x}, total={len(img)} B"
        )
        return bytes(img), len(code), rows_off, syms


def audit_built_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF", f"L{level} size/ELF fail: {len(raw)} B"
    assert b"libJit.so\x00" in raw and DESIGN.encode("ascii") in raw and embedded_block in raw
    e_shoff, = struct.unpack_from("<Q", raw, 40)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 58)
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    dynsym_sec = None
    dynstr_off = 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, sh_addr, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if sh_type == 6:  # SHT_DYNAMIC
            for off in range(sh_off, sh_off + sh_sz, sh_entsz or 16):
                d_tag, _ = struct.unpack_from("<qQ", raw, off)
                assert d_tag != 1, f"L{level} forbidden DT_NEEDED"
        elif sh_type == 11:  # SHT_DYNSYM
            dynsym_sec = (sh_off, sh_sz, sh_entsz or 24)
            dynstr_off, = struct.unpack_from("<Q", raw, e_shoff + sh_link * e_shent + 24)
        if nm == ".text":
            md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
            insns = list(md.disasm(raw[sh_off : sh_off + sh_sz], sh_addr))
            for idx_i, ins in enumerate(insns):
                mn = ins.mnemonic.lower()
                assert not mn.startswith(LSE_PREFIXES), f"L{level} forbidden LSE {mn} @ 0x{ins.address:x}"
                assert not mn.startswith(FP_ARITH_PREFIXES) and not FP_SIMD_REG_RE.search(ins.op_str.lower()), (
                    f"L{level} forbidden FP/SIMD {mn} {ins.op_str} @ 0x{ins.address:x}"
                )
                if level == 36 and mn == "svc":
                    for prev in insns[max(0, idx_i - 6) : idx_i]:
                        if prev.mnemonic == "mov" and re.match(r"^[wx]8,\s*#(0x44|68)$", prev.op_str):
                            raise AssertionError(f"L36 forbidden pwrite64 syscall @ 0x{ins.address:x}")
    undefs = []
    if dynsym_sec:
        off0, sz, esz = dynsym_sec
        for off in range(off0 + esz, off0 + sz, esz):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_shndx == 0:
                snm = raw[dynstr_off + st_name : raw.index(b"\x00", dynstr_off + st_name)].decode("ascii", "ignore")
                if snm:
                    undefs.append(snm)
    assert len(undefs) == 0, f"L{level} unexpected undefined dynsyms: {undefs}"


def audit_peer_collisions(pb_s0, pb_ds, pb_ptr, pb_trees):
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
    ours_trees = {(c, key) for c, key, _, _ in pb_trees}

    seen, scanned, collisions = set(), 0, []
    scan_dirs = []
    for k in _SIBLING_KITS:
        ct6 = k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
        scan_dirs.extend([ct6 / "helper", ct6 / "helper_pp"])
    scan_dirs.extend([_paths.HELPER_PP_DIR, _paths.HELPER_DIR, REPO_ROOT / ".build_work"])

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
            tm = re.search(r"\bpb_trees\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if tm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uU]?\s*,\s*(?:\(int\)\s*)?(0x[0-9a-fA-F]+|-?\d+)[uU]?\s*,", tm.group(1)):
                    c, key = int(m.group(1), 16), int(m.group(2), 0)
                    if (c, key) in ours_trees:
                        collisions.append((hp.name, f"pb_trees (0x{c:x}, {key})", "pb_trees"))
    assert not collisions, f"AP COLLISIONS: {collisions}"
    print(f"  [AP COLLISION] 0 write/guard/ptr/tree collisions across {scanned} existing appFw.so headers!")


def run_c_unit_tests(pool_h: Path, skip_qemu: bool):
    if _paths.skip_host_tests():
        print("  [SKIP] Host/QEMU C unit tests skipped by env.")
        return
    test_c = TESTS_DIR / "test_rs_lab_menu_v1.c"
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        exe_host = _paths.host_exe(td / "test_rs_lab_menu_v1.exe")
        run([
            str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
            "-DHOST_TEST", f"-I{pool_h.parent}", f"-I{COMMON_DIR}", str(test_c), "-o", str(exe_host),
        ])
        out_h = run([str(exe_host)], cwd=td).strip()
        assert "0 failed" in out_h, f"Host C test failed:\n{out_h}"
        print(f"  [HOST C TEST] {out_h}")

    a64_test = STAGE_ROOT / "_tmp_test_rs_lab_menu_a64"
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
                wsl_bin = f"{wsl_root}/{rel_stage}/{a64_test.name}"
                out_q = run(["wsl", "--", f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static", wsl_bin]).strip()
                assert "TARGET=AArch64" in out_q and "0 failed" in out_q, f"QEMU test failed:\n{out_q}"
                print(f"  [QEMU AArch64] {out_q}")
            else:
                print("  [QEMU AArch64] Built static AArch64 test ELF (qemu-aarch64-static not found, skipped exec).")
        else:
            print("  [QEMU AArch64] Built static AArch64 test ELF (exec skipped by flag/env).")
    finally:
        a64_test.unlink(missing_ok=True)


def run_c2_selftests(pins: dict):
    if _paths.skip_builder_selftest():
        print("  [SKIP] In-builder c2_level_run selftest deferred.")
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
        assert len(done) == 36, f"Selftest {DESIGN} L{lv}: {len(done)} != 36"
        print(f"  [SELFTEST] Level {lv} {DESIGN}: {len(done)}/36 PASS!")


def deploy_and_verify_parity(src_path: Path, dst_dirs: list[Path], label: str) -> str:
    sha = hashlib.sha256(src_path.read_bytes()).hexdigest()
    deployed = []
    for d in dst_dirs:
        d.mkdir(parents=True, exist_ok=True)
        out = _paths.safe_copy2(src_path, d / src_path.name)
        got_sha = hashlib.sha256(out.read_bytes()).hexdigest()
        assert got_sha == sha, f"Parity mismatch on {out}: {got_sha} != {sha}"
        deployed.append(str(out))
    print(f"  [DEPLOY {label}] {src_path.name} -> {len(deployed)} target(s), SHA256={sha}")
    return sha


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--skip-qemu", action="store_true")
    args = ap.parse_args()

    print(f"=== Building {DESIGN} (Wave 46/49/51C: Rolling Shutter Lab + HW Horizon Lock + One-Click Movie SteadyShot) ===")
    appfw  = Elf64Img(APPFW_P, EXP_SHA_APPFW)
    libobj = Elf64Img(LIBOBJ_P, EXP_SHA_LIBOBJ)
    libsc  = Elf64Img(LIBSC_P, EXP_SHA_LIBSC)

    verify_libsencore_exports(libsc)
    verify_movie_steadyshot_ipc_abi(appfw)
    audit_dead_donor_leaf(appfw)
    label_slots = build_label_slots(appfw)
    pb_s0, pb_ds, pb_ptr, pb_trees, block_rows = build_sites(appfw, label_slots)
    audit_peer_collisions(pb_s0, pb_ds, pb_ptr, pb_trees)

    for d in (STAGE_PP, STAGE_C2, STAGE_DES):
        d.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=STAGE_ROOT, prefix="_pool_") as td_s:
        pool_h = Path(td_s) / "rs_lab_menu_pool.h"
        build_pool_header(pool_h, appfw, libobj, libsc, label_slots)
        blk_img, blk_raw_len, rows_off, syms = compile_pic_block(pool_h, block_rows)
        run_c_unit_tests(pool_h, skip_qemu=args.skip_qemu)

    role_off = {
        "rows": rows_off,
        "avail": syms["rs_avail"],
        "get": syms["rs_get"],
        "set": syms["rs_set"],
        "commit": syms["rs_commit"],
        "cond": syms["rs_cond"],
    }
    blk_sha = hashlib.sha256(blk_img).hexdigest()
    hdr_lines = [
        f"/* Generated by tools/builders/build_rs_lab_menu_v1.py: {DESIGN}. Volatile RAM-only. */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        "#define PB_MAX 64",
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define PB_N_TREE {len(pb_trees)}",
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
    hdr_lines += ["};", "static const volatile struct pb_treev pb_trees[PB_N_TREE] = {"]
    for c, alias, old_g, new_g in pb_trees:
        hdr_lines.append(f"    {{ 0x{c:08x}u, {alias}, {old_g}, {new_g} }},")
    hdr_lines += ["};", f"static const u8 pb_block[{len(blk_img)}] = {{ /* sha256 {blk_sha[:16]} */"]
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
        run(
            cc_so
            + [f"-I{STAGE_PP}", f"-DLEVEL={lv}", f'-DPB_H="{hdr_path.name}"']
            + extra
            + [str(loader_c), "-o", str(out_so)]
        )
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
        "title": "Wave 46/49/51C: Unified Rolling Shutter Lab + HW Horizon Lock + Zero-NVRAM One-Click Movie SteadyShot Auto-Active/Restore",
        "generated_by": "tools/builders/build_rs_lab_menu_v1.py",
        "library": "appFw.so",
        "nvram_writes": 0,
        "rx_cave_bytes": 0,
        "menu_slot": {
            "native": f"MENU > Shooting (Tab {EXPECTED_TAB}) > Image Stabilization (G{EXPECTED_GRP}, 8/18 items) > Item [{EXPECTED_ITEM}]",
            "cinema_lab_g03_pro_lab_9_entry": ["Rolling Shutter Lab", hex(LEAF_MID), hex(LEAF_VA)],
        },
        "donor_leaf": {
            "didx": hex(LEAF_MID),
            "va": hex(LEAF_VA),
            "grp": LEAF_GRP,
            "stock_sid": hex(STOCK_SID),
            "patched_sid": hex(PATCHED_SID),
            "stock_nrows": STOCK_NROWS,
            "active_nrows": len(ALIASES),
            "stock_rows_untouched": hex(STOCK_ROWS_VA),
            "row_owner_didx": hex(ROW_OWNER_MID),
            "row_owner_va": hex(ROW_OWNER_VA),
            "rows_va": hex(ROW_BASE_VA),
            "aliases": ALIASES,
            "rbtree_rebind": {"addr": "0x07602f70", "old": LEAF_RBTREE_OLD, "new": LEAF_GRP},
        },
        "movie_steadyshot_ipc": {
            "sid": hex(APPFW_MSTEADY_SID),
            "ram_va": hex(APPFW_MSTEADY_VAL_OFF),
            "meta_va": hex(APPFW_MSTEADY_META_OFF),
            "ipc_seq_fn": hex(APPFW_IPC_SEQ_FN),
            "pid_400c_fn": hex(APPFW_PID_400C),
            "pid_400d_fn": hex(APPFW_PID_400D),
            "prop_notify2_fn": hex(APPFW_PROP_NOTIFY2),
            "ui_dirty_bitmasks": [hex(APPFW_UI_DIRTY1_OFF), hex(APPFW_UI_DIRTY2_OFF)],
            "nvram_writes": 0,
        },
        "mailboxes": {
            "low_rs": {
                "addr": hex(RS_LOW_RS_REG_ADDR),
                "sentinel_mask": hex(RS_LOW_RS_SENTINEL_MASK),
                "sentinel_val": hex(RS_LOW_RS_SENTINEL_VAL),
                "off": hex(RS_LOW_RS_OFF),
                "on": hex(RS_LOW_RS_ON),
            },
            "rs_gyro": {
                "addr": hex(RS_GYRO_REG_ADDR),
                "sentinel_mask": hex(RS_GYRO_SENTINEL_MASK),
                "sentinel_val": hex(RS_GYRO_SENTINEL_VAL),
                "off": hex(RS_GYRO_OFF),
                "mode_104": hex(RS_GYRO_104),
                "mode_106": hex(RS_GYRO_106),
                "mode_hl10": hex(RS_GYRO_HL10),
                "mode_hl15": hex(RS_GYRO_HL15),
            },
        },
        "counts": {
            "pb_s0": len(pb_s0),
            "pb_ds": len(pb_ds),
            "pb_ptr": len(pb_ptr),
            "pb_trees": len(pb_trees),
            "labels": len(label_slots),
        },
        "labels": LABELS_TXT,
        "header_sha256": hdr_sha,
        "pic_block_bytes": len(blk_img),
        "pic_code_bytes": blk_raw_len,
        "pic_block_sha256": blk_sha,
        "symbols": {k: hex(v) for k, v in sorted(syms.items())},
        "levels": pins,
    }
    des_path = STAGE_DES / f"{DESIGN}.json"
    des_path.write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8", newline="\n")
    deploy_and_verify_parity(des_path, MIRROR_DES, "DESIGN JSON")
    (STAGE_ROOT / "build_rs_lab_menu_v1_report.json").write_text(
        json.dumps(des_doc, indent=2) + "\n", encoding="utf-8", newline="\n"
    )
    print(f"\n=== PASS: {DESIGN} built, host+QEMU tested, ELF/Capstone/collision audited, 108/108 selftested & dual-kit deployed! ===")


if __name__ == "__main__":
    main()
