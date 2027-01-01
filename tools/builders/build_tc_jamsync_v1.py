#!/usr/bin/env python3
"""Clean-Room Builder for Wave 43 Track 2:
Dual-Mode Studio Timecode Jam-Sync (`tc_jamsync_c2_v1`, `--tc-jamsync`, Levels 36/37/38).

Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 paid Sony commercial licenses,
0 R_AARCH64_ABS64 / Section 1B internal ASCII ptrs, 0 ADRP, 0 ARMv8.1 LSE,
0 FP/SIMD insns/regs, 0 pwrite64 in L36, <= 65,520 B, DT_SONAME=libJit.so, 0 DT_NEEDED).

Exclusive Ver. 2.01 Donor Allocation (Gold Wave 40 Radio-List Archetype):
  - Donor Leaf : didx = 0x026C, LEAF_VA = 0x05AE6C58, grp = 611 (in 0x3DF8D40), sid = 0x06DB,
                 en9 = 0 -> 1, 0 Tab 0..7 refs, 2 dead parents (all vis4c==0 && vis4e==0),
                 scr = (0x02E1, 0x04B7) native, stmv = [1,1] native, cond = 0x01BF20E0,
                 sub_link = 0x0B81, nrows = 3 -> 6, stock rows @ 0x05AACD78 untouched.
  - Orphan Rows: 6 exclusive sole-owned rows from dead leaf 0x05F7 (r[12..17],
                 0x05A09C58..0x05A0A0A7, aliases 5213..5218, 0 parents, 0 Tab refs,
                 pb_trees 1513 -> 611).
  - TC IPCs    : Disassembly-verified Ver. 2.01 appFw.so OSAL BB 0x200D/0x0400..0x0404
                 (0x034C8598 tcmode, 0x034C8558 run, 0x034C8518 dfmode, 0x034C8498 preset),
                 fail-closed rec_status == 0 guard, 0 NVRAM writes.
  - NATV / UX  : NATV_SRC_TC_JAM = 57u (cards, reticle-meter, corner pills).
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

STAGE_ROOT = REPO_ROOT / ".build_work" / "build_tc_jamsync_v1"
STAGE_HLP  = STAGE_ROOT / "helper"
STAGE_PP   = STAGE_ROOT / "helper_pp"
STAGE_C2   = STAGE_ROOT / "helper_c2"
STAGE_DES  = STAGE_ROOT / "designs"

DESIGN     = "tc_jamsync_c2_v1"
MAGIC      = 0x534A4354  # 'TCJS'
DATA_WORDS = 20

EXP_SHA_APPFW  = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
EXP_SHA_LIBOBJ = "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"

# Exclusive Wave 43 Track 2 dead-parent donor leaf + 6 orphan rows from 0x05F7 r[12..17]
LEAF_MID        = 0x026C
LEAF_VA         = 0x05AE6C58
LEAF_GRP        = 611
LEAF_SID        = 0x06DB
LEAF_COND_EXP   = 0x01BF20E0
LEAF_SUBLINK    = 0x0B81
STOCK_NROWS     = 3
STOCK_ROWS_VA   = 0x05AACD78
ROW_OWNER_MID   = 0x05F7
ROW_OWNER_VA    = 0x05A7F340
LEAF_RBTREE_OLD = 1513
ROW_BASE_VA     = 0x05A09C58
ROW_BYTES       = 0xB8
ALIASES         = [5213, 5214, 5215, 5216, 5217, 5218, 5219, 5220]

LABELS_TXT = [
    "Timecode Jam-Sync",     # Leaf title (+0x00 / +0x0C)
    "Off",                   # Row 0 (5213)
    "Jam 3.5mm LTC (2s)",    # Row 1 (5214)
    "Wi-Fi UDP TC Sync",     # Row 2 (5215)
    "Auto-Jam + Drift Mon",  # Row 3 (5216)
    "Jam System Clock TOD",  # Row 4 (5217)
    "LTC Signal Monitor",    # Row 5 (5218)
    "Sync REC Follower",     # Row 6 (5219) — Wave 54 Multi-Cam LAN Sync REC
    "Sync REC Leader",       # Row 7 (5220) — Wave 54 Multi-Cam LAN Sync REC
]

# Ver. 2.01 appFw.so hijacked/special-cased didx blacklist
FORBIDDEN_HIJACK_DIDX = (
    set(range(0x0024, 0x002B))
    | set(range(0x002B, 0x0048))
    | set(range(0x004E, 0x0055))
    | set(range(0x0056, 0x0075))
    | set(range(0x0081, 0x0099))
    | {0x01A6, 0x01A7, 0x01BD, 0x040C, 0x059D}
)

# Disassembly-verified Ver. 2.01 appFw.so & libObj.so VAs
APPFW_DLSYM            = 0x0165E810
APPFW_DLSYM_GOT        = 0x05BC1C10
APPFW_OSAL_VALLOC      = 0x01660060
APPFW_OSAL_VALLOC_GOT  = 0x05BC2838
APPFW_OSAL_SND         = 0x0165EAD0
APPFW_OSAL_SND_GOT     = 0x05BC1D70
APPFW_OSAL_FREE        = 0x01660350
APPFW_OSAL_FREE_GOT    = 0x05BC29B0
APPFW_SEND_KEY_VA      = 0x01794860
APPFW_SCRMGR_PTR       = 0x075B1BB0
APPFW_SCRMGR_GETID     = 0x01E4BA34
APPFW_SCRMGR_TOPID     = 0x01E4BD4C
APPFW_GETTER_SYSMODE   = 0x0285F040
APPFW_SYSMODE_OFF      = 0x07E5D428
APPFW_DRAW_STATE_B_FN  = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x05B884E0
APPFW_DRAW_STATE_B_OFF = 0x05C1EFE0

# Fused RecStatus getters (fail-closed rec_status == 0 guard!)
APPFW_REC_MASTER_FN    = 0x0285C1B8
APPFW_REC_MASTER_OFF   = 0x07E54C20
APPFW_REC_STATUS_FN    = 0x0285C1E0
APPFW_REC_STATUS_OFF   = 0x07E54C38
APPFW_REC_SLOT1_FN     = 0x0285C208
APPFW_REC_SLOT1_OFF    = 0x07E54C60

# Disassembly-verified Ver. 2.01 TimeCode BB IPCs (OSAL BB 0x92840747, service 0x200D, 0 NVRAM!)
APPFW_TC_SET_PRESET    = 0x034C8498  # vdf_srvc_set_timecode   (0x200D/0x0404): {hh,mm,ss,ff}
APPFW_TC_SET_DFMODE    = 0x034C8518  # sys_set_timecode_dfmode (0x200D/0x0401): 0=DF, 1=NDF
APPFW_TC_SET_RUN       = 0x034C8558  # sys_set_timecode_run    (0x200D/0x0402): 0=RecRun, 1=FreeRun
APPFW_TC_SET_TCMODE    = 0x034C8598  # sys_set_timecode_tcmode (0x200D/0x0400): 0=Preset, 1=Regen
APPFW_BEEP_SYNC_FN     = 0x034C7D98  # Hardware speaker confirm beep (BEEP_ID_RECSTART=5, 0 NVRAM!)

# Live TC, Movie FPS, DF mode & lock-free audio level RAM PRM getters
APPFW_GETTER_SMPTE_TC  = 0x0288E5F8
APPFW_SMPTE_TC_OFF     = 0x07EEC278
APPFW_GETTER_TC_DFMODE = 0x0286851C
APPFW_TC_DFMODE_OFF    = 0x07E6F500
APPFW_MOV_FMT_FN       = 0x0286608C
APPFW_MOV_FMT_OFF      = 0x07E6CBD8
APPFW_MOV_FMT_BAK_OFF  = 0x07E6CBE0
APPFW_FPS_FMT5_FN      = 0x028660DC
APPFW_FPS_FMT5_OFF     = 0x07E6CC28
APPFW_GETTER_AUD_CH1_LVL = 0x0287A660
APPFW_AUD_CH1_LVL_OFF    = 0x07E827F8
APPFW_GETTER_AUD_CH2_LVL = 0x0287A688
APPFW_AUD_CH2_LVL_OFF    = 0x07E82818

LIBOBJ_INST            = 0x00174F78
LIBOBJ_MKTEXT          = 0x0012459C
LIBOBJ_IMPL            = 0x002EC9B8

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
        raise RuntimeError(
            f"Command failed ({r.returncode}): {' '.join(cmd)}\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}"
        )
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


def verify_ver201_tc_abis(appfw: Elf64Img):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)

    # 1. Verify dlsym PLT -> GOT 0x05BC1C10 & draw_state_b GOT -> 0x05C1EFE0
    dl_ins = list(md.disasm(appfw.at(APPFW_DLSYM, 16), APPFW_DLSYM))
    assert int(dl_ins[0].op_str.split("#")[1], 16) + int(dl_ins[1].op_str.split("#")[1].rstrip("]"), 16) == APPFW_DLSYM_GOT
    assert appfw.relative.get(APPFW_DRAW_STATE_B_GOT) == APPFW_DRAW_STATE_B_OFF

    # 2. Disassembly-prove Ver. 2.01 BB TimeCode IPCs (OSAL BB 0x200D/0x0400..0x0404, 0 NVRAM!)
    tc_specs = [
        ("vdf_srvc_set_timecode",   APPFW_TC_SET_PRESET, 0x034EED20, 0x0404),
        ("sys_set_timecode_dfmode", APPFW_TC_SET_DFMODE, 0x034EEE30, 0x0401),
        ("sys_set_timecode_run",    APPFW_TC_SET_RUN,    0x034EEF60, 0x0402),
        ("sys_set_timecode_tcmode", APPFW_TC_SET_TCMODE, 0x034EF084, 0x0400),
    ]
    for nm, wrap_va, impl_va, exp_cmd in tc_specs:
        w_ins = list(md.disasm(appfw.at(wrap_va, 0x40), wrap_va))
        bl_tgts = [int(ins.op_str.lstrip("#"), 16) for ins in w_ins if ins.mnemonic == "bl"]
        assert impl_va in bl_tgts, f"{nm} @ 0x{wrap_va:x} did not call 0x{impl_va:x}: {[hex(x) for x in bl_tgts]}"
        i_ins = list(md.disasm(appfw.at(impl_va, 0x80), impl_va))
        imms = {ins.op_str for ins in i_ins if ins.mnemonic == "mov"}
        assert any("#0x200d" in s for s in imms), f"{nm} impl @ 0x{impl_va:x} missing svc 0x200D"
        assert any(f"#0x{exp_cmd:x}" in s for s in imms), f"{nm} impl @ 0x{impl_va:x} missing cmd 0x{exp_cmd:04x}"

    # 3. Verify 5-word PRM getters resolve to their exact Ver. 2.01 RAM offsets
    prm_checks = [
        ("SYSMODE",     APPFW_GETTER_SYSMODE,     APPFW_SYSMODE_OFF),
        ("REC_MASTER",  APPFW_REC_MASTER_FN,      APPFW_REC_MASTER_OFF),
        ("REC_STATUS",  APPFW_REC_STATUS_FN,      APPFW_REC_STATUS_OFF),
        ("REC_SLOT1",   APPFW_REC_SLOT1_FN,       APPFW_REC_SLOT1_OFF),
        ("SMPTE_TC",    APPFW_GETTER_SMPTE_TC,    APPFW_SMPTE_TC_OFF),
        ("TC_DFMODE",   APPFW_GETTER_TC_DFMODE,   APPFW_TC_DFMODE_OFF),
        ("MOV_FMT",     APPFW_MOV_FMT_FN,         APPFW_MOV_FMT_OFF),
        ("FPS_FMT5",    APPFW_FPS_FMT5_FN,        APPFW_FPS_FMT5_OFF),
        ("AUD_CH1_LVL", APPFW_GETTER_AUD_CH1_LVL, APPFW_AUD_CH1_LVL_OFF),
        ("AUD_CH2_LVL", APPFW_GETTER_AUD_CH2_LVL, APPFW_AUD_CH2_LVL_OFF),
    ]
    for nm, fn_va, exp_ram in prm_checks:
        ins = list(md.disasm(appfw.at(fn_va, 20), fn_va))
        assert len(ins) == 5 and ins[0].mnemonic == "adrp" and ins[4].mnemonic == "ret", (
            f"{nm} getter @ 0x{fn_va:x} not 5-insn adrp..ret"
        )
        regs = {"x0": int(ins[0].op_str.split("#")[1], 16), "x1": 0}
        for k in (1, 2, 3):
            mn, ops = ins[k].mnemonic, ins[k].op_str
            if mn == "mov" and "#" in ops:
                dst = ops.split(",")[0].strip()
                regs[dst] = int(ops.split("#")[1].split(",")[0], 0)
            elif mn == "add":
                parts = [p.strip() for p in ops.split(",")]
                dst, src = parts[0], parts[1]
                if "#" in parts[2]:
                    imm = int(parts[2].split("#")[1], 0)
                    if len(parts) > 3 and "lsl #12" in parts[3]:
                        imm <<= 12
                    regs[dst] = regs[src] + imm
                else:
                    regs[dst] = regs[src] + regs[parts[2]]
            else:
                raise AssertionError(f"{nm} unexpected insn {mn} {ops}")
        acc = regs["x0"]
        assert acc == exp_ram, f"{nm} @ 0x{fn_va:x} resolved 0x{acc:x} != 0x{exp_ram:x}"

    # 4. Verify hardware confirm beep IPC prologue (0x034C7D98)
    beep_ins = list(md.disasm(appfw.at(APPFW_BEEP_SYNC_FN, 32), APPFW_BEEP_SYNC_FN))
    assert len(beep_ins) == 8 and beep_ins[0].mnemonic == "stp", "BEEP_SYNC prologue mismatch"

    # 5. Verify Wave 54 OSAL Key Mailbox PLT->GOTs & key_status::send_key 4-arg Movie REC ABI
    for nm, plt_va, got_va in (
        ("osal_valloc_msg_wait", APPFW_OSAL_VALLOC, APPFW_OSAL_VALLOC_GOT),
        ("osal_snd_msg",         APPFW_OSAL_SND,    APPFW_OSAL_SND_GOT),
        ("osal_free_msg",        APPFW_OSAL_FREE,   APPFW_OSAL_FREE_GOT),
    ):
        p_ins = list(md.disasm(appfw.at(plt_va, 16), plt_va))
        assert len(p_ins) == 4 and p_ins[0].mnemonic == "adrp" and p_ins[3].mnemonic == "br", f"Bad PLT {nm}"
        p_base = int(p_ins[0].op_str.split("#")[1], 16)
        p_off  = int(p_ins[1].op_str.split("#")[1].rstrip("]"), 16)
        assert p_base + p_off == got_va, f"PLT {nm} GOT mismatch: 0x{p_base+p_off:x} != 0x{got_va:x}"

    sk_insns = list(md.disasm(appfw.at(0x01794898, 0x24), 0x01794898))
    sk_regs, saw_bl_valloc = {}, False
    for ins in sk_insns:
        mn, op = ins.mnemonic, ins.op_str
        if mn == "mov":
            m = re.match(r"^(w\d+),\s*#(0x[0-9a-fA-F]+|\d+)$", op)
            if m:
                sk_regs[m.group(1)] = int(m.group(2), 0)
        elif mn == "movk":
            m = re.match(r"^(w\d+),\s*#(0x[0-9a-fA-F]+|\d+),\s*lsl\s*#(0x[0-9a-fA-F]+|\d+)$", op)
            if m:
                sh = int(m.group(3), 0)
                sk_regs[m.group(1)] = (sk_regs.get(m.group(1), 0) & ~(0xFFFF << sh)) | (int(m.group(2), 0) << sh)
        elif mn == "bl" and int(op.lstrip("#"), 16) == APPFW_OSAL_VALLOC:
            saw_bl_valloc = True
    assert saw_bl_valloc and sk_regs.get("w0") == 0x005503E0 and sk_regs.get("w2") == 0x20 and sk_regs.get("w3") == 1, (
        f"key_status::send_key 4-arg ABI mismatch: saw={saw_bl_valloc} regs={sk_regs}"
    )
    snd_ins = list(md.disasm(appfw.at(0x01794984, 4), 0x01794984))[0]
    assert snd_ins.mnemonic == "bl" and int(snd_ins.op_str.lstrip("#"), 16) == APPFW_OSAL_SND

    print(
        f"  [VER 2.01 TC ABI] Verified 4 BB TC IPCs (0x200D/0x0400..0x0404 @ 0x{APPFW_TC_SET_PRESET:x}..0x{APPFW_TC_SET_TCMODE:x}), "
        f"{len(prm_checks)} PRM getters, OSAL Key MBX 0x005503E0 4-arg REC ABI, & confirm beep 0x{APPFW_BEEP_SYNC_FN:x} (0 NVRAM)!"
    )


def audit_dead_donor_leaf(appfw: Elf64Img):
    assert LEAF_MID not in FORBIDDEN_HIJACK_DIDX, f"Donor 0x{LEAF_MID:04x} in hijack blacklist!"
    assert appfw.u16(LEAF_VA + 0x3E) == 0, f"Donor leaf 0x{LEAF_MID:04x} is LIVE (en9 != 0)!"
    assert appfw.u16(ROW_OWNER_VA + 0x3E) == 0, f"Row owner leaf 0x{ROW_OWNER_MID:04x} is LIVE (en9 != 0)!"
    assert appfw.relative.get(LEAF_VA + 0x70) == LEAF_COND_EXP, "Unexpected donor cond pointer!"
    assert appfw.u32(LEAF_VA + 0xBC) == LEAF_SUBLINK, f"Unexpected sub_link 0x{appfw.u32(LEAF_VA + 0xBC):x}!"
    assert appfw.u32(LEAF_VA + 0x20) == 0x02E1 and appfw.u32(LEAF_VA + 0x24) == 0x04B7, "Unexpected scr!"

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
                    f"LIVE-TAB LEAK: Donor/row-owner referenced in Tab {t} G{g} item {it}!"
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
                    f"LIVE-CONTAINER LEAK: Donor 0x{LEAF_MID:04x} child of LIVE cid=0x{cid:03x} (vis4c={v4c}, vis4e={v4e})!"
                )
                leaf_parents.append((cid, cva))
            if clva == ROW_OWNER_VA or cdid == ROW_OWNER_MID:
                row_parents.append((cid, cva))
    rel_refs = [off for off, tgt in appfw.relative.items() if tgt == LEAF_VA]
    assert len(rel_refs) == 2, f"Expected 2 total RELATIVE refs to 0x{LEAF_VA:x}, got {[hex(x) for x in rel_refs]}"
    assert len(leaf_parents) == 1, f"Expected 1 dead parent container for 0x{LEAF_MID:04x}, got {leaf_parents}"
    assert len(row_parents) == 0, f"Row owner 0x{ROW_OWNER_MID:04x} must have 0 parents, got {row_parents}!"

    our_rows = {ROW_BASE_VA + idx * ROW_BYTES for idx in range(len(ALIASES))}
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

    print(
        f"  [DEAD-OWNER AUDIT] leaf 0x{LEAF_MID:04x} (0x{LEAF_VA:08x}, grp={LEAF_GRP}, np={len(leaf_parents)} dead parents "
        f"vis4c=0/vis4e=0, cond=0x{LEAF_COND_EXP:x}, sub_link=0x{LEAF_SUBLINK:04x}) + {len(ALIASES)} orphan rows "
        f"0x{ROW_OWNER_MID:04x}[12..19] (RB-tree {LEAF_RBTREE_OLD}->{LEAF_GRP}): 100% PASS!"
    )


def build_label_slots(appfw: Elf64Img):
    slots = []
    a0 = appfw.u32(LEAF_VA + 0x00)
    b0 = appfw.u32(LEAF_VA + 0x0C)
    assert (a0 >> 24) == 2
    slots.append((LEAF_VA + 0x00, (LEAF_VA + 0x0C) if (b0 >> 24) == 2 else 0, a0, b0 if (b0 >> 24) == 2 else 0, LABELS_TXT[0]))
    for idx in range(len(ALIASES)):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ra = appfw.u32(rva + 0x08)
        rb = appfw.u32(rva + 0x10)
        assert (ra >> 24) == 2
        slots.append((rva + 0x08, (rva + 0x10) if (rb >> 24) == 2 else 0, ra, rb if (rb >> 24) == 2 else 0, LABELS_TXT[idx + 1]))
    return slots


def build_pool_header(path: Path, appfw: Elf64Img, libobj: Elf64Img, label_slots):
    lines = [
        "/* Auto-generated by build_tc_jamsync_v1.py - Ver. 2.01 verified addresses & prologues. */",
        f"#define TCJ_LEAF_SID            0x{LEAF_SID:x}u",
        f"#define TCJ_NLABELS             {len(label_slots)}u",
        f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT         0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_OSAL_VALLOC       0x{APPFW_OSAL_VALLOC:x}UL",
        f"#define APPFW_OSAL_VALLOC_GOT   0x{APPFW_OSAL_VALLOC_GOT:x}UL",
        f"#define APPFW_OSAL_SND          0x{APPFW_OSAL_SND:x}UL",
        f"#define APPFW_OSAL_SND_GOT      0x{APPFW_OSAL_SND_GOT:x}UL",
        f"#define APPFW_OSAL_FREE         0x{APPFW_OSAL_FREE:x}UL",
        f"#define APPFW_OSAL_FREE_GOT     0x{APPFW_OSAL_FREE_GOT:x}UL",
        f"#define APPFW_SCRMGR_PTR        0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID      0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID      0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_GETTER_SYSMODE    0x{APPFW_GETTER_SYSMODE:x}UL",
        f"#define APPFW_SYSMODE_OFF       0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN   0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT  0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF  0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_REC_MASTER_FN     0x{APPFW_REC_MASTER_FN:x}UL",
        f"#define APPFW_REC_MASTER_OFF    0x{APPFW_REC_MASTER_OFF:x}UL",
        f"#define APPFW_REC_STATUS_FN     0x{APPFW_REC_STATUS_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF    0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define APPFW_REC_SLOT1_FN      0x{APPFW_REC_SLOT1_FN:x}UL",
        f"#define APPFW_REC_SLOT1_OFF     0x{APPFW_REC_SLOT1_OFF:x}UL",
        f"#define APPFW_TC_SET_PRESET     0x{APPFW_TC_SET_PRESET:x}UL",
        f"#define APPFW_TC_SET_DFMODE     0x{APPFW_TC_SET_DFMODE:x}UL",
        f"#define APPFW_TC_SET_RUN        0x{APPFW_TC_SET_RUN:x}UL",
        f"#define APPFW_TC_SET_TCMODE     0x{APPFW_TC_SET_TCMODE:x}UL",
        f"#define APPFW_BEEP_SYNC_FN      0x{APPFW_BEEP_SYNC_FN:x}UL",
        f"#define APPFW_GETTER_SMPTE_TC   0x{APPFW_GETTER_SMPTE_TC:x}UL",
        f"#define APPFW_SMPTE_TC_OFF      0x{APPFW_SMPTE_TC_OFF:x}UL",
        f"#define APPFW_GETTER_TC_DFMODE  0x{APPFW_GETTER_TC_DFMODE:x}UL",
        f"#define APPFW_TC_DFMODE_OFF     0x{APPFW_TC_DFMODE_OFF:x}UL",
        f"#define APPFW_MOV_FMT_FN        0x{APPFW_MOV_FMT_FN:x}UL",
        f"#define APPFW_MOV_FMT_OFF       0x{APPFW_MOV_FMT_OFF:x}UL",
        f"#define APPFW_MOV_FMT_BAK_OFF   0x{APPFW_MOV_FMT_BAK_OFF:x}UL",
        f"#define APPFW_FPS_FMT5_FN       0x{APPFW_FPS_FMT5_FN:x}UL",
        f"#define APPFW_FPS_FMT5_OFF      0x{APPFW_FPS_FMT5_OFF:x}UL",
        f"#define APPFW_GETTER_AUD_CH1_LVL 0x{APPFW_GETTER_AUD_CH1_LVL:x}UL",
        f"#define APPFW_AUD_CH1_LVL_OFF    0x{APPFW_AUD_CH1_LVL_OFF:x}UL",
        f"#define APPFW_GETTER_AUD_CH2_LVL 0x{APPFW_GETTER_AUD_CH2_LVL:x}UL",
        f"#define APPFW_AUD_CH2_LVL_OFF    0x{APPFW_AUD_CH2_LVL_OFF:x}UL",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"static const u32 TCJ_ALIASES[{len(ALIASES)}] = {{ " + ", ".join(f"{a}u" for a in ALIASES) + " };",
        f"static const u32 G_DLSYM[4]         = {{ {fmt_u32(appfw.words(APPFW_DLSYM, 4))} }};",
        f"static const u32 G_OSAL_VALLOC[4]   = {{ {fmt_u32(appfw.words(APPFW_OSAL_VALLOC, 4))} }};",
        f"static const u32 G_OSAL_SND[4]      = {{ {fmt_u32(appfw.words(APPFW_OSAL_SND, 4))} }};",
        f"static const u32 G_OSAL_FREE[4]     = {{ {fmt_u32(appfw.words(APPFW_OSAL_FREE, 4))} }};",
        f"static const u32 G_SCRMGR_GET[8]    = {{ {fmt_u32(appfw.words(APPFW_SCRMGR_GETID, 8))} }};",
        f"static const u32 G_SCRMGR_TOP[8]    = {{ {fmt_u32(appfw.words(APPFW_SCRMGR_TOPID, 8))} }};",
        f"static const u32 G_SYSMODE[5]       = {{ {fmt_u32(appfw.words(APPFW_GETTER_SYSMODE, 5))} }};",
        f"static const u32 G_DRAW_STATE_B[7]  = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 7))} }};",
        f"static const u32 G_REC_MASTER[5]    = {{ {fmt_u32(appfw.words(APPFW_REC_MASTER_FN, 5))} }};",
        f"static const u32 G_REC_STATUS[5]    = {{ {fmt_u32(appfw.words(APPFW_REC_STATUS_FN, 5))} }};",
        f"static const u32 G_REC_SLOT1[5]     = {{ {fmt_u32(appfw.words(APPFW_REC_SLOT1_FN, 5))} }};",
        f"static const u32 G_TC_SET_PRESET[8] = {{ {fmt_u32(appfw.words(APPFW_TC_SET_PRESET, 8))} }};",
        f"static const u32 G_TC_SET_DFMODE[8] = {{ {fmt_u32(appfw.words(APPFW_TC_SET_DFMODE, 8))} }};",
        f"static const u32 G_TC_SET_RUN[8]    = {{ {fmt_u32(appfw.words(APPFW_TC_SET_RUN, 8))} }};",
        f"static const u32 G_TC_SET_TCMODE[8] = {{ {fmt_u32(appfw.words(APPFW_TC_SET_TCMODE, 8))} }};",
        f"static const u32 G_BEEP_SYNC[8]     = {{ {fmt_u32(appfw.words(APPFW_BEEP_SYNC_FN, 8))} }};",
        f"static const u32 G_SMPTE_TC[5]      = {{ {fmt_u32(appfw.words(APPFW_GETTER_SMPTE_TC, 5))} }};",
        f"static const u32 G_TC_DFMODE_GET[5] = {{ {fmt_u32(appfw.words(APPFW_GETTER_TC_DFMODE, 5))} }};",
        f"static const u32 G_MOV_FMT[5]       = {{ {fmt_u32(appfw.words(APPFW_MOV_FMT_FN, 5))} }};",
        f"static const u32 G_FPS_FMT5[5]      = {{ {fmt_u32(appfw.words(APPFW_FPS_FMT5_FN, 5))} }};",
        f"static const u32 G_AUD_CH1_LVL[5]   = {{ {fmt_u32(appfw.words(APPFW_GETTER_AUD_CH1_LVL, 5))} }};",
        f"static const u32 G_AUD_CH2_LVL[5]   = {{ {fmt_u32(appfw.words(APPFW_GETTER_AUD_CH2_LVL, 5))} }};",
        f"static const u32 G_OBJ_INST[7]      = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_OBJ_MKTEXT[8]    = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        "static const struct tcj_label_slot TCJ_LABELS[TCJ_NLABELS] = {",
    ]
    for va_a, va_b, exp_a, exp_b, txt in label_slots:
        assert len(txt) < 32, f"Label too long for char[32]: {txt!r}"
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
    assert appfw.u16(LEAF_VA + 0x3E) == 0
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

    # nrows 3 -> 6 (+0x54)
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
    assert len(pb_ds) <= 96, f"PB_N_DS overflow: {len(pb_ds)}"
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - rw_delta == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert ob != nb

    # Read-only ELF header + TC IPC prologue guard in seg0 (0 seg0 writes -> 0 B RX cave!)
    pb_s0 = [
        (0x0000000, 0, appfw.buf[:16], b""),
        (APPFW_TC_SET_PRESET, 0, appfw.at(APPFW_TC_SET_PRESET, 16), b""),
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
    assert b"Backup_write" not in code and b"LICENSE_TYPE" not in code and b"/tmp/" not in code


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
             "-c", str(COMMON_DIR / "tc_jamsync_block.c"), "-o", str(obj_p)])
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
            "tcj_avail", "tcj_get", "tcj_set", "tcj_commit",
            "tcj_cond", "tcj_worker_main", "tcj_putback", "__rodata_start",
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
        assert want <= set(syms) and syms["tcj_avail"] == 0x40, f"Missing syms: {want - set(syms)}"
        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        audit_isa(code[0x40:ro_s], 0x40, f"{DESIGN} PIC .text", forbid_adrp=True)

        md_g = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0 = syms["tcj_get"]
        g1 = min(v for v in syms.values() if v > g0)
        g_insns = list(md_g.disasm(code[g0:g1], g0))
        bad_g = [f"{i.mnemonic} {i.op_str}" for i in g_insns if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_g, f"tcj_get() must be 100% lock-free, saw {bad_g}"
        assert any(i.mnemonic == "ldr" and "#0x10" in i.op_str for i in g_insns[:10]), "tcj_get() did not load H.data!"
        assert len(code) >= 2048, f"PIC block unexpectedly small ({len(code)} B)"

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for rb in block_rows:
            img += rb
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<8I", img, 0x18,
            syms["tcj_avail"], syms["tcj_get"], syms["tcj_set"], syms["tcj_commit"],
            syms["tcj_cond"], len(ALIASES), syms["tcj_worker_main"], syms["tcj_putback"],
        )
        audit_pb_block_zero_internal_str_ptrs(bytes(img), DESIGN)
        print(
            f"  [CAPSTONE PIC] 0 ADRP, 0 LSE, 0 FP/SIMD insns & regs, 0 NVRAM, 0 /tmp/, Section 1B 0 ptrs, "
            f"lock-free get(), code=0x40..0x{ro_s:x}, rows_off=0x{rows_off:x}, total={len(img)} B"
        )
        return bytes(img), len(code), rows_off, syms


def audit_built_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF", f"L{level} size/ELF fail: {len(raw)}"
    assert b"libJit.so\x00" in raw, f"L{level} missing DT_SONAME libJit.so"
    assert DESIGN.encode("ascii") in raw, f"L{level} missing PB_DESIGN"
    assert embedded_block in raw, f"L{level} missing embedded PIC block!"
    assert b"LICENSE_TYPE" not in raw and b"Backup_write" not in raw and b"/tmp/" not in raw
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
    test_c = REPO_ROOT / "tools" / "tests" / "test_tc_jamsync_v1.c"
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        exe_host = td / "test_tc_jamsync_host.exe"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
             "-DHOST_TEST=1", f"-I{COMMON_DIR}", str(test_c), "-o", str(exe_host)])
        out_h = run([str(exe_host)], cwd=td).strip()
        assert "0 failed" in out_h, f"Host test failed:\n{out_h}"
        print(f"  [HOST C TEST] {out_h}")

        if not skip_qemu:
            wsl_src = "/mnt/c/" + str(COMMON_DIR.resolve())[3:].replace("\\", "/")
            wsl_tc  = "/mnt/c/" + str(test_c.resolve())[3:].replace("\\", "/")
            out_g = run(["wsl", "-d", "Ubuntu", "--", "bash", "-c",
                         f"gcc -O2 -Wall -Wextra -Werror -std=gnu11 -DHOST_TEST=1 -I'{wsl_src}' '{wsl_tc}' -o /tmp/test_tcj_gcc && /tmp/test_tcj_gcc && rm -f /tmp/test_tcj_gcc"]).strip()
            assert "0 failed" in out_g, f"Ubuntu GCC test failed:\n{out_g}"
            print(f"  [UBUNTU GCC TEST] {out_g}")

        a64_bin = STAGE_ROOT / "_tmp_test_tcj_a64"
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


def run_layer1_solo_smoke(pins: dict):
    l1_dir = REPO_ROOT / "tools" / "qemu_smoke"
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
    print(
        f"  [LAYER-1 QEMU] PASS (all_ok=True, menu_walker ok, live_leaf_leaks=0/{leaks.get('live_leaves_checked',0)}, "
        f"didx=0x{LEAF_MID:04x} transitions={cb0['transitions_ok']}/{len(ALIASES)} labels={cb0['row_runtime_labels']}/{len(ALIASES)}, "
        f"clean L38 putback & reapply!)"
    )
    return rep


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--skip-qemu", action="store_true")
    args = ap.parse_args()

    print(f"=== Building {DESIGN} (Wave 43 Track 2: Dual-Mode Studio Timecode Jam-Sync) ===")
    appfw  = Elf64Img(APPFW_P, EXP_SHA_APPFW)
    libobj = Elf64Img(LIBOBJ_P, EXP_SHA_LIBOBJ)

    verify_ver201_tc_abis(appfw)
    audit_dead_donor_leaf(appfw)
    label_slots = build_label_slots(appfw)
    pb_s0, pb_ds, pb_ptr, block_rows = build_sites(appfw, label_slots)
    audit_peer_collisions(pb_ds, pb_ptr)

    for d in (STAGE_HLP, STAGE_PP, STAGE_C2, STAGE_DES):
        d.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=STAGE_ROOT, prefix="_pool_") as td_s:
        pool_h = Path(td_s) / "tc_jamsync_pool.h"
        build_pool_header(pool_h, appfw, libobj, label_slots)
        blk_img, blk_raw_len, rows_off, syms = compile_pic_block(pool_h, block_rows)

    role_off = {
        "rows": rows_off,
        "avail": syms["tcj_avail"], "get": syms["tcj_get"],
        "set": syms["tcj_set"], "commit": syms["tcj_commit"],
        "cond": syms["tcj_cond"],
    }
    hdr_lines = [
        f"/* Generated by tools/builders/build_tc_jamsync_v1.py: {DESIGN}. Volatile RAM-only. */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        "#define PB_MAX 96",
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
        l1_rep = run_layer1_solo_smoke(pins)

    des_doc = {
        "design": DESIGN, "build": "a7c2_201", "camera": "ILCE-7CM2 (a7C II, Ver. 2.01)",
        "title": "Wave 43 Track 2: Dual-Mode Studio Timecode Jam-Sync",
        "donor_leaf": {
            "didx": hex(LEAF_MID), "va": hex(LEAF_VA), "grp": LEAF_GRP, "sid": hex(LEAF_SID),
            "cond": hex(LEAF_COND_EXP), "sub_link": hex(LEAF_SUBLINK),
            "stock_nrows": STOCK_NROWS, "active_nrows": len(ALIASES),
            "row_owner_mid": hex(ROW_OWNER_MID), "rows_va": hex(ROW_BASE_VA), "aliases": ALIASES,
        },
        "verified_ver201_tc_ipcs": {
            "vdf_srvc_set_timecode":   hex(APPFW_TC_SET_PRESET),
            "sys_set_timecode_dfmode": hex(APPFW_TC_SET_DFMODE),
            "sys_set_timecode_run":    hex(APPFW_TC_SET_RUN),
            "sys_set_timecode_tcmode": hex(APPFW_TC_SET_TCMODE),
            "beep_sync_confirm":       hex(APPFW_BEEP_SYNC_FN),
            "live_smpte_tc_ram":       hex(APPFW_SMPTE_TC_OFF),
        },
        "natv_src": 57,
        "labels": LABELS_TXT,
        "pic_block_bytes": len(blk_img),
        "pic_code_bytes": blk_raw_len,
        "symbols": {k: hex(v) for k, v in sorted(syms.items())},
        "levels": pins,
        "layer1_qemu_ok": bool(l1_rep and l1_rep.get("all_ok")),
    }
    (STAGE_DES / f"{DESIGN}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")
    (STAGE_ROOT / "build_tc_jamsync_v1_report.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")
    print(f"\n=== PASS: {DESIGN} built, tested, audited & staged under {STAGE_ROOT} ===")


if __name__ == "__main__":
    main()
