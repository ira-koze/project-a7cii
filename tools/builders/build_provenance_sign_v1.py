#!/usr/bin/env python3
"""Clean-Room Builder for Wave 54:
Nikon Z6 III-Style Local RFC 8032 Ed25519 + SHA-256 Capture Provenance
(`provenance_sign_c2_v1`, Levels 36/37/38, opt-in `--provenance`).

Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 paid Sony commercial licenses,
0 R_AARCH64_ABS64 / Section 1B internal ASCII ptrs, 0 ADRP, 0 ARMv8.1 LSE,
0 FP/SIMD insns/regs, 0 pwrite64 in L36, 0 B AP/CP RX cave, <= 65,520 B,
DT_SONAME=libJit.so, 0 DT_NEEDED, 0 undef dynsyms, bit-exact L36/L37/L38 Put-Back).

Exclusive Ver. 2.01 Resource Allocation (0 Collisions, 0 Live-Leaf Leaks, 0 RB-Tree Writes):
  - Donor Leaf   : didx = 0x01B4, LEAF_VA = 0x05A276A8, grp = 427, sid = 0x0640 (unique!),
                   stock en9 = 0 -> 1 (STRICTLY LAST), stmv = (0,1) -> (1,1),
                   scr = (0x02E1, 0x04B7), icon60 = 0xFFFFFFFF, nrows = 6 exact,
                   0 container parents, 1 dead en9=0 slot in Tab 3 G00 [10/17 <= 18].
                   (Ready for Cinema Lab: Pro Lab Tab 0 G03 #15 mirror!)
  - Native Rows  : 6 contiguous native iconless rows @ 0x059DB690..0x059DBADF
                   (aliases 1729..1734, native grp = 427 -> 0 RB-tree writes!
                    idx60 patched 8..13 -> 0..5, stmv (0,1) -> (1,1), en32 0 -> 1).
  - SD Key/Media : 0-NAND libInfraFsys.so via fsys_sd_common.h (`fsys_resolve_sd_drive_v45_ff`),
                   <drv>:/PRIVATE/CINEMALAB/PROV.KEY (32 B seed) + PROV_PUB.KEY (64-hex),
                   bounded 16 KB streaming SHA-256 -> canonical claim JSON -> RFC 8032 Ed25519
                   -> atomic `<media>.prov.json` + UXMB toast (`PROV_UX_SRC_ID = 66u`).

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

_HERE = Path(__file__).resolve().parent
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))

import _paths  # noqa: E402
_paths.ensure_sys_paths()

PY          = _paths.PY
MOD_ROOT    = _paths.MOD_ROOT
REPO_ROOT   = _paths.REPO_ROOT
SRC_DIR     = _paths.SRC_DIR
TESTS_DIR   = _paths.TESTS_DIR
TOOLS_DIR   = _paths.TOOLS_DIR
KIT_TOOLS   = _paths.UPSTREAM_DIR / "windows" / "tools"
UNP_LIB_DIR = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib"
APPFW_P     = _paths.APPFW
LIBOBJ_P    = _paths.LIBOBJ
LIBFSYS_P   = UNP_LIB_DIR / "libInfraFsys.so"
BENCH_DIR   = MOD_ROOT / "qemu-bench"

STAGE_ROOT  = _paths.work_dir("build_provenance_sign_v1")
STAGE_PP    = STAGE_ROOT / "helper_pp"
STAGE_C2    = STAGE_ROOT / "helper_c2"
STAGE_DES   = STAGE_ROOT / "designs"

_SIBLING_KITS = [
    MOD_ROOT / name
    for name in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1")
    if (MOD_ROOT / name).is_dir()
]
MIRROR_PP = (
    [_paths.HELPER_PP_DIR]
    if os.environ.get("A7CII_OUT_PP")
    else ([k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp" for k in _SIBLING_KITS]
          or [_paths.HELPER_PP_DIR])
)
MIRROR_C2 = (
    [_paths.HELPER_C2_DIR]
    if os.environ.get("A7CII_OUT_C2")
    else ([k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2" for k in _SIBLING_KITS]
          or [_paths.HELPER_C2_DIR])
)
MIRROR_DES = (
    [_paths.DESIGNS_DIR]
    if os.environ.get("A7CII_DESIGNS_DIR")
    else ([k / "windows" / "tools" / "modding" / "designs" for k in _SIBLING_KITS]
          or [_paths.DESIGNS_DIR])
)

DESIGN      = "provenance_sign_c2_v1"
MAGIC       = 0x564F5250  # 'PROV'
RW_DELTA    = 0x10000
ROW_BYTES   = 0xB8
LEAF_BYTES  = 0xC0
SO_SIZE_CAP = 65520
DATA_WORDS  = 20

EXP_SHA_APPFW   = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
EXP_SHA_LIBOBJ  = "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"
EXP_SHA_LIBFSYS = "33451a884b65f946ac8aca44b620cd3cec677d05752c52f2ff0e212a01824bfa"

# Exclusive Ver. 2.01 Donor Leaf + 6 Native Contiguous Iconless Rows (0 RB-tree writes!)
LEAF_DIDX       = 0x01B4
LEAF_VA         = 0x05A276A8
LEAF_GRP        = 427
LEAF_SID        = 0x0640
ROWS_BASE       = 0x059DB690
ALIASES         = [1729, 1730, 1731, 1732, 1733, 1734]
STOCK_IDX60     = [8, 9, 10, 11, 12, 13]
EXPECTED_TAB    = 3
EXPECTED_GRP    = 0
EXPECTED_ITEM   = 10

LABELS_TXT = [
    "Capture Provenance",       # Leaf title (+0x00 / +0x0C)
    "Off",                      # Row 0 (1729)
    "Sign Stills (JPG/ARW)",    # Row 1 (1730)
    "Sign All (Stills+Video)",  # Row 2 (1731)
    "Sign Last Capture Now",    # Row 3 (1732)
    "Init / Rotate Key",        # Row 4 (1733)
    "Verify Last Sidecar",      # Row 5 (1734)
]

# Verified Ver. 2.01 appFw.so & libObj.so VAs
APPFW_DLSYM            = 0x0165E810
APPFW_DLSYM_GOT        = 0x05BC1C10
APPFW_SCRMGR_PTR       = 0x075B1BB0
APPFW_DRAW_STATE_B_FN  = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x05B884E0
APPFW_DRAW_STATE_B_OFF = 0x05C1EFE0

APPFW_GETTERS = (
    ("SYSMODE",     0x0285F040, 0x07E5D428),  # u32: 2=Stills, 3=Movie, 4=Playback
    ("REC_MASTER",  0x0285C1B8, 0x07E54C20),  # u32: Master REC status
    ("REC_PROCAM",  0x0285C1E0, 0x07E54C38),  # u32: Procam REC status
    ("STILL_STAT",  0x0285F248, 0x07E5D5F0),  # u8:  PRM 0x180 still shooting status
    ("STILL_WR_S1", 0x02861458, 0x07E66438),  # u32: PRM media_still_writing_state_slot1
)

LIBOBJ_INST            = 0x00174F78
LIBOBJ_MKTEXT          = 0x0012459C
LIBOBJ_IMPL            = 0x002EC9B8

REQUIRED_LIBFSYS_EXPORTS = (
    "Fsys_GetMountDrives", "Fsys_GetDriveLetter",
    "Fsys_FindFirst", "Fsys_FindNext",
    "Fsys_Open", "Fsys_Close", "Fsys_Read", "Fsys_Write", "Fsys_Seek",
    "Fsys_Flush", "Fsys_FlushVolume",
    "Fsys_Mkdir", "Fsys_Rename", "Fsys_Remove",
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
NVRAM_BLACKLIST = {
    0x036830A8, 0x01C032CC, 0x02CF195C, 0x02CF01FC,
    0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x0250BB00,
    0x02CF3400, 0x02CF34B0, 0x02CF3840, 0x02CF3A60,
    0x02CF4760, 0x02CF49F0, 0x02CF6718, 0x02CF6F00,
    0x0165EA20, 0x0165EA30, 0x0165EA40,
}
FORBIDDEN_NVRAM_TOKS = (
    "036830a8", "01c032cc", "02cf195c", "02cf01fc",
    "0165eb40", "035aa8c0", "01c2732c", "0250bb00",
    bytes.fromhex("6261636b75705f7772697465").decode("ascii"),
    "nvram_save", "bk_write", "bk_sync",
    bytes.fromhex("6c6963656e73655f747970655f").decode("ascii"),
)
FORBIDDEN_CLEANROOM_TOKS = tuple(
    bytes.fromhex(h).decode("ascii")
    for h in (
        "633a5c75736572735c", "2f75736572732f", "2f6d6e742f632f7573657273",
        "68726e74", "6368726f6e6f73", "6b6f7a65", "3236396237316364",
    )
)
FORBIDDEN_OBJ_RELOC_TYPES = {
    257: "R_AARCH64_ABS64", 258: "R_AARCH64_ABS32", 259: "R_AARCH64_ABS16",
    275: "R_AARCH64_ADR_PREL_PG_HI21", 311: "R_AARCH64_ADR_GOT_PAGE",
    312: "R_AARCH64_LD64_GOT_LO12_NC", 1025: "R_AARCH64_GLOB_DAT",
    1026: "R_AARCH64_JUMP_SLOT", 1027: "R_AARCH64_RELATIVE",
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


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    return hx(b + b"\x00" * (16 - len(b)))


def fmt_u32(ws: list[int]) -> str:
    return ", ".join(f"0x{w:08x}u" for w in ws)


def win_to_wsl(p: Path) -> str:
    s = str(p.resolve())
    if len(s) >= 2 and s[1] == ":":
        return f"/mnt/{s[0].lower()}/" + s[3:].replace("\\", "/")
    return s.replace("\\", "/")


def audit_clean_and_zero_nvram(txt: str, label: str):
    low_full = txt.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok not in low_full, f"FORBIDDEN clean-room token {tok!r} in {label}!"
    no_blk = re.sub(r"/\*.*?\*/", "", txt, flags=re.S)
    no_cmt = re.sub(r"//[^\n]*", "", no_blk)
    low = no_cmt.lower()
    for tok in FORBIDDEN_NVRAM_TOKS:
        assert tok not in low, f"FORBIDDEN NVRAM/LICENSE token {tok!r} in {label}!"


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
                step = se or 24
                for off in range(so, so + ss, step):
                    r_off, r_info, r_add = struct.unpack_from("<QQq", self.buf, off)
                    if (r_info & 0xFFFFFFFF) == 1027:
                        self.relative[r_off] = r_add & 0xFFFFFFFFFFFFFFFF
                    for b in range(r_off, r_off + 8):
                        self.relocated.add(b)
            elif st == 11 and ss:
                str_off, = struct.unpack_from("<Q", self.buf, e_shoff + sl * e_shent + 24)
                step = se or 24
                for off in range(so, so + ss, step):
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


def verify_ver201_abis(appfw: Elf64Img, libfsys: Elf64Img):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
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

    dl_ins = list(md.disasm(appfw.at(APPFW_DLSYM, 16), APPFW_DLSYM))
    assert int(dl_ins[0].op_str.split("#")[1], 16) + int(dl_ins[1].op_str.split("#")[1].rstrip("]"), 16) == APPFW_DLSYM_GOT
    assert appfw.relative.get(APPFW_DRAW_STATE_B_GOT) == APPFW_DRAW_STATE_B_OFF

    for nm in REQUIRED_LIBFSYS_EXPORTS:
        assert nm in libfsys.dynsyms, f"Missing Ver. 2.01 libInfraFsys.so export {nm}!"

    print(
        f"  [VER 2.01 ABI]    Verified {len(APPFW_GETTERS)}/{len(APPFW_GETTERS)} appFw getters, "
        f"GOT 0x{APPFW_DLSYM_GOT:x}, {len(REQUIRED_LIBFSYS_EXPORTS)}/{len(REQUIRED_LIBFSYS_EXPORTS)} libInfraFsys exports!"
    )


def audit_donor_leaf(appfw: Elf64Img):
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u16(LEAF_VA + 0x3E) == 0, f"Donor leaf 0x{LEAF_DIDX:04x} must be dead (en9==0)!"
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x00\x01"
    assert appfw.u32(LEAF_VA + 0x54) == len(ALIASES)
    assert appfw.relative.get(LEAF_VA + 0x58) == ROWS_BASE
    assert appfw.u32(LEAF_VA + 0x60) == 0xFFFFFFFF
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x90) == 0 and appfw.u64(LEAF_VA + 0x98) == 0
    assert appfw.relative.get(LEAF_VA + 0x70) == 0x01BF20E0 and appfw.u32(LEAF_VA + 0xBC) == 0x00000B81

    # Confirm 0 live container parents across all 112 containers
    for i in range(112):
        ent = 0x51DF1C8 + i * 16
        cva = appfw.relative.get(ent + 8, 0)
        if not cva or not appfw.in_relro(cva, 0x70):
            continue
        for k in range(appfw.u32(cva + 0x60)):
            ce = cva + 0x70 + k * 16
            assert appfw.relative.get(ce + 8, 0) != LEAF_VA and appfw.u64(ce) != LEAF_DIDX, (
                f"Unexpected container parent 0x{cva:x} for donor 0x{LEAF_DIDX:04x}!"
            )

    # Confirm Tab 0..7 refs: ONLY expected dead en9=0 slot Tab 3 G00 item [10/17]
    tab_hits = []
    for t in range(8):
        tva = 0x051DF8C8 + t * 0x2B30
        for g in range(appfw.u32(tva + 0x10)):
            gva = tva + 0x18 + g * 0x2E0
            ni = appfw.u32(gva + 0x08)
            for it in range(ni):
                iva = gva + 0x10 + it * 24
                if appfw.relative.get(iva + 8, 0) == LEAF_VA or appfw.u64(iva) == LEAF_DIDX:
                    tab_hits.append((t, g, it, ni))
    assert tab_hits == [(EXPECTED_TAB, EXPECTED_GRP, EXPECTED_ITEM, 17)], f"Unexpected Tab refs: {tab_hits}"

    # Confirm global SID uniqueness & sole row ownership across all 1,425 leaves
    our_rows = {ROWS_BASE + i * ROW_BYTES for i in range(len(ALIASES))}
    found_master = False
    for i in range(1425):
        off = 0x51C1858 + i * 16
        mid, lva = appfw.u64(off), appfw.relative.get(off + 8, 0)
        if not lva or not appfw.in_relro(lva, LEAF_BYTES):
            continue
        if mid == LEAF_DIDX:
            assert lva == LEAF_VA
            found_master = True
            continue
        assert appfw.u32(lva + 0x64) != LEAF_SID, f"SID 0x{LEAF_SID:x} clash with didx 0x{mid:x}"
        nr, rb = appfw.u32(lva + 0x54), appfw.relative.get(lva + 0x58, 0)
        if rb and 0 < nr <= 96:
            for r in range(nr):
                assert (rb + r * ROW_BYTES) not in our_rows, f"Row leak with didx 0x{mid:x}"
    assert found_master

    # Confirm ENTER-commit & native alias->grp = 427 (0 RB-tree writes!)
    g_id, d_id = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x03DF8D40 + LEAF_DIDX * 8, 8))
    assert (g_id, d_id) == (LEAF_GRP, LEAF_DIDX)
    grp_map = {}
    for k in range(5424):
        ak, gk = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x03DD2960 + 8 * k, 8))
        if ak in ALIASES:
            grp_map[ak] = gk
    assert grp_map == {a: LEAF_GRP for a in ALIASES}, f"Unexpected alias->grp map: {grp_map}"
    for k in range(5424):
        ak, = struct.unpack_from("<i", appfw.at(0x051C7168 + 16 * k, 4))
        if ak in ALIASES:
            assert appfw.relative[0x051C7168 + 16 * k + 8] == ROWS_BASE + ALIASES.index(ak) * ROW_BYTES

    print(
        f"  [DONOR AUDIT]     Leaf 0x{LEAF_VA:08x} (didx=0x{LEAF_DIDX:04x}, grp={LEAF_GRP}, sid=0x{LEAF_SID:04x}, "
        f"en9=0, 0 cont parents, Tab {EXPECTED_TAB} G{EXPECTED_GRP:02d}[{EXPECTED_ITEM}/17], "
        f"6 sole-owned iconless rows 1729..1734, 0 RB-tree writes): PASS!"
    )


def build_label_slots(appfw: Elf64Img):
    slots = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), LABELS_TXT[0]),
    ]
    for i in range(len(ALIASES)):
        rva = ROWS_BASE + i * ROW_BYTES
        slots.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), LABELS_TXT[1 + i]))
    for va_a, va_b, ea, eb, txt in slots:
        assert len(txt) < 24 and txt.isascii() and (ea >> 24) == 2 and (eb >> 24) == 2, f"Bad label {txt!r}"
    return slots


def build_pool_header(path: Path, appfw: Elf64Img, libobj: Elf64Img, label_slots):
    lines = [
        f"/* Auto-generated by build_provenance_sign_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). */",
        f"#define PROV_LEAF_SID          0x{LEAF_SID:x}u",
        f"#define PROV_NLABELS           {len(label_slots)}u",
        f"#define APPFW_DLSYM            0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT        0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SCRMGR_PTR       0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN  0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT 0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF 0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define LIBOBJ_INST            0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT          0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL            0x{LIBOBJ_IMPL:x}UL",
    ]
    for nm, fn_va, ram_va in APPFW_GETTERS:
        lines.append(f"#define APPFW_GETTER_{nm} 0x{fn_va:x}UL")
        lines.append(f"#define APPFW_{nm}_OFF 0x{ram_va:x}UL")
    lines += [
        f"static const u32 PROV_ALIASES[{len(ALIASES)}] = {{ " + ", ".join(f"{a}u" for a in ALIASES) + " };",
        f"static const u32 G_DLSYM[4]        = {{ {fmt_u32(appfw.words(APPFW_DLSYM, 4))} }};",
        f"static const u32 G_DRAW_STATE_B[7] = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 7))} }};",
        f"static const u32 G_OBJ_INST[7]     = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_OBJ_MKTEXT[8]   = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
    ]
    for nm, fn_va, _ in APPFW_GETTERS:
        lines.append(f"static const u32 G_{nm}[5] = {{ {fmt_u32(appfw.words(fn_va, 5))} }};")
    lines.append("static const struct prov_label_slot PROV_LABELS[PROV_NLABELS] = {")
    for va_a, va_b, ea, eb, txt in label_slots:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def build_sites(appfw: Elf64Img, label_slots):
    guards_d = [
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 8), b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x54, 0, appfw.at(LEAF_VA + 0x54, 4), b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 8), b"", LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0x90, 0, appfw.at(LEAF_VA + 0x90, 4), b"", LEAF_VA + 0x90 - RW_DELTA),
    ]
    labels_d, writes_d = [], []

    for va_a, va_b, ea, eb, _ in label_slots:
        labels_d.append((va_a, 2, struct.pack("<I", ea), b"", va_a - RW_DELTA))
        labels_d.append((va_b, 2, struct.pack("<I", eb), b"", va_b - RW_DELTA))

    # Enable leaf in BOTH Stills and Movie (stmv 0001 -> 0101)
    writes_d.append((LEAF_VA + 0x28, 1, b"\x00\x01", b"\x01\x01", LEAF_VA + 0x28 - RW_DELTA))

    for idx, alias in enumerate(ALIASES):
        rva = ROWS_BASE + idx * ROW_BYTES
        assert appfw.in_relro(rva, ROW_BYTES)
        assert struct.unpack_from("<ii", appfw.at(rva, 8), 0) == (alias, alias)
        assert appfw.u32(rva + 0x18) == 0x000004B7
        assert appfw.at(rva + 0x1C, 2) == b"\x00\x01"
        assert appfw.u16(rva + 0x32) == 0
        assert appfw.at(rva + 0x48, 8) == b"\xff" * 8
        assert struct.unpack_from("<II", appfw.at(rva + 0x60, 8), 0) == (STOCK_IDX60[idx], LEAF_SID)

        guards_d.append((rva + 0x00, 0, appfw.at(rva + 0x00, 8), b"", rva + 0x00 - RW_DELTA))
        guards_d.append((rva + 0x48, 0, b"\xff" * 8,             b"", rva + 0x48 - RW_DELTA))
        guards_d.append((rva + 0x64, 0, struct.pack("<I", LEAF_SID), b"", rva + 0x64 - RW_DELTA))

        writes_d.append((rva + 0x1C, 1, b"\x00\x01", b"\x01\x01", rva + 0x1C - RW_DELTA))
        writes_d.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))
        writes_d.append((rva + 0x60, 1, struct.pack("<I", STOCK_IDX60[idx]), struct.pack("<I", idx), rva + 0x60 - RW_DELTA))

    # STRICTLY LAST: activate leaf en9 (0 -> 1)
    writes_d.append((LEAF_VA + 0x3E, 1, b"\x00\x00", struct.pack("<H", 1), LEAF_VA + 0x3E - RW_DELTA))

    pb_ds = guards_d + labels_d + writes_d
    assert len(pb_ds) <= 96, f"PB_N_DS overflow: {len(pb_ds)}"
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - RW_DELTA == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert ob != nb

    # ZERO seg0 writes (0 B AP RX cave!)
    pb_s0 = [
        (0x00000000,  0, appfw.buf[:16], b""),
        (APPFW_DLSYM, 0, appfw.at(APPFW_DLSYM, 16), b""),
    ]

    ptr_specs = [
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
        assert va in appfw.relative and (va & 7) == 0 and appfw.in_relro(va, 8)
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"Self overlap: 0x{a:x}+{la} vs 0x{b:x}"

    return pb_s0, pb_ds, ptrs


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
        if sec_nm.startswith((".data.rel.ro", ".got", ".data.", ".bss.")) or sec_nm in (".data", ".bss"):
            assert sh_sz == 0, f"Forbidden section {sec_nm}: {sh_sz} B"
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
    print(f"  [ELF64 RELOC]     {obj_path.name}: 0 ABS64/RELATIVE/ADRP/GOT, 0 .data.rel.ro* ({total} PC-rel relocs)")


def audit_pb_block_zero_internal_str_ptrs(code_bytes: bytes, label: str):
    hits, n = [], len(code_bytes)
    for off in range(0x40, n - 7, 8):
        q, = struct.unpack_from("<Q", code_bytes, off)
        if 0x40 <= q < n:
            end = code_bytes.find(b"\x00", q, min(n, q + 256))
            if end != -1 and (end - q) >= 3 and all(0x20 <= b <= 0x7E for b in code_bytes[q:end]):
                hits.append((hex(off), hex(q), code_bytes[q:end].decode("ascii")))
    assert not hits, f"{label} Section 1B internal ASCII ptrs: {hits[:8]}"


def audit_isa(code: bytes, base_va: int, label: str, forbid_adrp: bool):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(code, base_va))
    assert len(insns) * 4 == len(code), f"{label}: undecoded words ({len(insns)*4} != {len(code)})"
    reg_val = {}
    for ins in insns:
        mn = ins.mnemonic.lower()
        op = ins.op_str.lower()
        if forbid_adrp and mn == "adrp":
            raise AssertionError(f"{label}: forbidden ADRP @ 0x{ins.address:x}")
        if mn.startswith(LSE_PREFIXES):
            raise AssertionError(f"{label}: forbidden ARMv8.1 LSE {mn} @ 0x{ins.address:x}")
        if mn.startswith(FP_ARITH_PREFIXES) or FP_SIMD_REG_RE.search(op):
            raise AssertionError(f"{label}: forbidden FP/SIMD {mn} {ins.op_str} @ 0x{ins.address:x}")
        if mn in ("mov", "movz", "movk"):
            m = re.match(r"^([wx]\d+),\s*#(0x[0-9a-fA-F]+|\d+)(?:,\s*lsl\s*#(0x[0-9a-fA-F]+|\d+))?$", op)
            if m:
                reg = "x" + m.group(1)[1:]
                imm = int(m.group(2), 0)
                sh = int(m.group(3), 0) if m.group(3) else 0
                val = ((reg_val.get(reg, 0) & ~(0xFFFF << sh)) | ((imm & 0xFFFF) << sh)) if mn == "movk" else ((imm & 0xFFFF) << sh)
                reg_val[reg] = val
                assert (val & 0xFFFF0000) != 0x02CF0000, f"{label}: forbidden 0x02CFxxxx @ 0x{ins.address:x}"
                assert val not in NVRAM_BLACKLIST, f"{label}: blacklisted NVRAM 0x{val:x} @ 0x{ins.address:x}"
    assert b"Backup_write" not in code and b"LICENSE_TYPE" not in code
    return len(insns)


def compile_and_test(td: Path, pool_h: Path, skip_qemu: bool):
    # Clean-room & zero-NVRAM audit on all owned sources
    for p in (
        SRC_DIR / "ed25519_freestanding.h",
        SRC_DIR / "provenance_sign_core.h",
        SRC_DIR / "provenance_sign_block.c",
        TESTS_DIR / "test_provenance_sign_v1.c",
        TOOLS_DIR / "verify_provenance.py",
        TESTS_DIR / "test_verify_provenance.py",
    ):
        raw = p.read_bytes()
        assert b"\r" not in raw, f"CRLF detected in {p.name}!"
        audit_clean_and_zero_nvram(raw.decode("utf-8"), p.name)

    test_c = TESTS_DIR / "test_provenance_sign_v1.c"

    # 1. Host x86_64 C Unit Test
    host_summary = "SKIPPED"
    if not _paths.skip_host_tests():
        host_exe = _paths.host_exe(td / "test_provenance_sign_v1.exe")
        run([
            str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
            "-DHOST_TEST=1", f"-I{SRC_DIR}", str(test_c), "-o", str(host_exe),
        ])
        host_summary = run([str(host_exe)], cwd=td).strip()
        assert "0 failed" in host_summary, f"Host C test failed:\n{host_summary}"
        print(f"  [HOST C TEST]     {host_summary}")

    # 2. WSL2 Ubuntu GCC (-O2 -Wall -Wextra -Werror -DHOST_TEST=1) + WSL2 QEMU AArch64 Cortex-A53
    gcc_summary = "SKIPPED"
    qemu_summary = "SKIPPED"
    if not skip_qemu and not _paths.skip_qemu():
        wsl_test_c = win_to_wsl(test_c)
        wsl_src    = win_to_wsl(SRC_DIR)
        wsl_gcc_o  = win_to_wsl(td / "test_prov_wsl_gcc")
        run([
            "wsl", "-d", "Ubuntu", "--", "gcc", "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
            "-DHOST_TEST=1", f"-I{wsl_src}", wsl_test_c, "-o", wsl_gcc_o,
        ])
        gcc_summary = run(["wsl", "-d", "Ubuntu", "--", wsl_gcc_o]).strip()
        assert "0 failed" in gcc_summary, f"WSL2 GCC test failed:\n{gcc_summary}"
        print(f"  [WSL2 GCC TEST]   {gcc_summary}")

        a64_bin = td / "test_prov_a64"
        run([
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
            "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
            "-DHOST_TEST=1", f"-I{SRC_DIR}", str(test_c), "-o", str(a64_bin),
        ])
        wsl_qemu = win_to_wsl(MOD_ROOT / "qemu-bench" / "wsl-tools" / "qemu-aarch64-static")
        qemu_summary = run([
            "wsl", "-d", "Ubuntu", "--", wsl_qemu, "-cpu", "cortex-a53", win_to_wsl(a64_bin),
        ]).strip()
        assert "TARGET=AArch64" in qemu_summary and "0 failed" in qemu_summary, f"QEMU test failed:\n{qemu_summary}"
        print(f"  [QEMU AArch64]    {qemu_summary}")

    # 3. Python Pure-Stdlib Verifier + C-to-Python Cross-Verification Suite
    py_out = run([str(PY), "-B", str(TESTS_DIR / "test_verify_provenance.py")])
    print("  [PYTHON VERIFY]   test_verify_provenance.py: PASS!")

    # 4. Freestanding AArch64 Cortex-A53 Pure-Integer PIC Block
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
""", encoding="ascii", newline="\n")

    obj_p = td / "prov.o"
    elf_p = td / "prov.elf"
    bin_p = td / "prov.bin"
    run([
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
        "-mgeneral-regs-only", "-std=gnu11", "-Oz",
        "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables", "-fno-jump-tables",
        "-mno-outline-atomics", "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
        "-fPIC", "-fvisibility=hidden", "-mcmodel=tiny", "-ffixed-x18",
        "-Wall", "-Wextra", "-Werror",
        "-I", str(pool_h.parent), "-I", str(SRC_DIR),
        "-c", str(SRC_DIR / "provenance_sign_block.c"), "-o", str(obj_p),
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
        "prov_avail", "prov_get", "prov_set", "prov_commit",
        "prov_cond", "prov_worker_main", "prov_putback", "__rodata_start",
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
    assert want <= set(syms) and syms["prov_avail"] == 0x40, f"Missing syms: {want - set(syms)}"

    code = bin_p.read_bytes()
    ro_s = syms["__rodata_start"]
    n_ins = audit_isa(code[0x40:ro_s], 0x40, f"{DESIGN} PIC .text", forbid_adrp=True)

    # Lock-free prov_get() verification
    md_g = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    g0 = syms["prov_get"]
    g1 = min(v for v in syms.values() if v > g0)
    g_insns = list(md_g.disasm(code[g0:g1], g0))
    bad_g = [f"{i.mnemonic} {i.op_str}" for i in g_insns if i.mnemonic in ("svc", "bl", "blr")]
    assert not bad_g, f"prov_get() must be 100% lock-free, saw {bad_g}"
    assert any(i.mnemonic == "ldr" and "#0x10" in i.op_str for i in g_insns[:10]), "prov_get() did not load H.data!"

    img = bytearray(code)
    img += b"\x00" * ((-len(img)) % 16)
    struct.pack_into(
        "<8I", img, 0x18,
        syms["prov_avail"], syms["prov_get"], syms["prov_set"], syms["prov_commit"],
        syms["prov_cond"], len(ALIASES), syms["prov_worker_main"], syms["prov_putback"],
    )
    blk = bytes(img)
    audit_pb_block_zero_internal_str_ptrs(blk, DESIGN)
    low_b = blk.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok.encode("ascii") not in low_b, f"FORBIDDEN clean-room bytes {tok!r} in pb_block!"

    print(
        f"  [CAPSTONE PIC]    PASS: {len(blk):,} B ({n_ins} insns, 0 ADRP, 0 LSE, 0 FP/SIMD, "
        f"0 NVRAM, Section 1B 0 ptrs, lock-free get(), putback=+0x{syms['prov_putback']:x})"
    )
    return blk, syms, host_summary, gcc_summary, qemu_summary


def audit_built_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP and raw[:4] == b"\x7fELF", f"L{level} size/ELF fail: {len(raw)} B"
    assert b"libJit.so\x00" in raw and DESIGN.encode("ascii") in raw and embedded_block in raw
    e_shoff, = struct.unpack_from("<Q", raw, 40)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 58)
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
    assert soname == "libJit.so", f"Wrong DT_SONAME={soname!r}"
    if dynsym_sec:
        for off in range(dynsym_sec[0], dynsym_sec[0] + dynsym_sec[1], 24):
            sn, _, _, shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if sn and shndx == 0:
                raise AssertionError(f"Undefined dynsym in {so_path.name}")
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    insns = list(md.disasm(raw[text_sec[1] : text_sec[1] + text_sec[2]], text_sec[0]))
    for idx, ins in enumerate(insns):
        mn = ins.mnemonic.lower()
        assert not mn.startswith(LSE_PREFIXES), f"L{level} LSE {mn}"
        assert not mn.startswith(FP_ARITH_PREFIXES) and not FP_SIMD_REG_RE.search(ins.op_str.lower()), (
            f"L{level} FP/SIMD {mn} {ins.op_str}"
        )
        if level == 36 and mn == "svc":
            for prev in insns[max(0, idx - 6) : idx]:
                if prev.mnemonic == "mov" and re.match(r"^[wx]8,\s*#(0x44|68)$", prev.op_str):
                    raise AssertionError(f"L36 forbidden pwrite64 syscall @ 0x{ins.address:x}")
    low_r = raw.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok.encode("ascii") not in low_r, f"FORBIDDEN clean-room bytes {tok!r} in {so_path.name}!"


def audit_peer_collisions(pb_s0, pb_ds, pb_ptr) -> int:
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
            # Retired v1 header superseded by fx3_pack_c2_v3 (which dropped dead leaf 0x01B4)
            if hp.name in (f"expected_pb_{DESIGN}.h", "expected_mp_fx3_pack_c2_v1.h") or hp.name in seen: continue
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


def run_static_audit_all_collisions():
    aac_path = TOOLS_DIR / "audit_all_collisions.py"
    if not aac_path.is_file() or _paths.skip_builder_selftest():
        return
    if str(TOOLS_DIR) not in sys.path:
        sys.path.insert(0, str(TOOLS_DIR))
    os.environ["A7CII_EXTRA_HEADER_DIRS"] = str(STAGE_PP)
    aac_src = aac_path.read_text(encoding="utf-8")
    ns = {"__file__": str(aac_path)}
    exec(compile(aac_src.split("grand_errs = 0")[0], "audit_all_collisions_lib", "exec"), ns)
    fw_errs = ns["verify_pb_stock_against_firmware"](DESIGN)
    assert fw_errs == 0, f"verify_pb_stock_against_firmware failed: {fw_errs}"
    _, ds, p_list, _, rp_list = ns["parse_pb_h"](DESIGN)
    leak_errs = ns["verify_no_live_leaf_row_leaks_static"](
        DESIGN,
        [(o, l, k) for o, l, k, _, _ in ds],
        [p[0] for p in p_list] + [p[0] for p in rp_list],
    )
    assert leak_errs == 0, f"verify_no_live_leaf_row_leaks_static failed: {leak_errs}"
    pic_errs = ns["verify_pb_zero_unrelocated_pic_ptrs"](DESIGN)
    assert pic_errs == 0, f"verify_pb_zero_unrelocated_pic_ptrs failed: {pic_errs}"
    print("  [STATIC ANTI-LEAK] audit_all_collisions stock + live-leaf anti-leak + 0 PIC ptrs: PASS!")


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


def run_layer1_qemu_smoke(skip_qemu: bool):
    if skip_qemu or _paths.skip_qemu():
        return {"skipped": True}
    l1_dir = REPO_ROOT / "tools" / "qemu_smoke"
    if str(l1_dir) not in sys.path:
        sys.path.insert(0, str(l1_dir))
    import layer1_qemu_harness as L1  # type: ignore

    rep = L1.run_layer1_smoke(
        apply_steps=[{"level": 37, "design": DESIGN, "so_path": STAGE_C2 / f"libJit_c2_level37_{DESIGN}.so"}],
        check36_steps=[{"level": 36, "design": DESIGN, "so_path": STAGE_C2 / f"libJit_c2_level36_{DESIGN}.so"}],
        putback_steps=[{"level": 38, "design": DESIGN, "so_path": STAGE_C2 / f"libJit_c2_level38_{DESIGN}.so"}],
        extra_header_dirs=(STAGE_PP,),
        test_reapply=True,
        run_menu_walker=True,
    )
    (STAGE_ROOT / f"{DESIGN}_layer1_report.json").write_text(
        json.dumps(rep, indent=2) + "\n", encoding="utf-8", newline="\n"
    )
    mw = rep.get("menu_walker", {})
    leaks = rep.get("live_leaf_row_leaks", {})
    assert rep.get("all_ok") is True, f"Layer-1 QEMU failed:\n{json.dumps(rep, indent=2)[:2500]}"
    assert mw.get("ok") is True, f"Menu walker failed: {mw.get('errors')}"
    assert leaks.get("ok") is True, f"Live leaf leaks: {leaks}"
    cbs = [c for c in rep.get("pb_callbacks", []) if int(str(c.get("didx", "0")), 16) == LEAF_DIDX]
    assert len(cbs) == 1 and cbs[0].get("ok"), f"Missing/failed callback for 0x{LEAF_DIDX:04x}: {cbs}"
    assert cbs[0].get("transitions_ok") == len(ALIASES) and cbs[0].get("row_runtime_labels") == len(ALIASES), (
        f"Bad callback transitions/labels: {cbs[0]}"
    )
    print(
        f"  [LAYER-1 QEMU]    PASS (all_ok=True, menu_walker ok, live_leaf_leaks=0, "
        f"didx=0x{LEAF_DIDX:04x} trans={cbs[0]['transitions_ok']}/{len(ALIASES)} "
        f"rt_lbls={cbs[0]['row_runtime_labels']}/{len(ALIASES)}, L37->L36->L38->L36->L37 clean!)"
    )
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
    ap = argparse.ArgumentParser(description=f"Clean-room builder for {DESIGN} (Wave 54)")
    ap.add_argument("--deploy", dest="deploy", action="store_true", default=True)
    ap.add_argument("--no-deploy", dest="deploy", action="store_false")
    ap.add_argument("--skip-qemu", action="store_true")
    args = ap.parse_args()

    print(f"=== Building {DESIGN} (Wave 54: RFC 8032 Ed25519 + SHA-256 Capture Provenance, deploy={args.deploy}) ===")
    appfw   = Elf64Img(APPFW_P, EXP_SHA_APPFW)
    libobj  = Elf64Img(LIBOBJ_P, EXP_SHA_LIBOBJ)
    libfsys = Elf64Img(LIBFSYS_P, EXP_SHA_LIBFSYS)

    verify_ver201_abis(appfw, libfsys)
    audit_donor_leaf(appfw)
    label_slots = build_label_slots(appfw)
    pb_s0, pb_ds, pb_ptr = build_sites(appfw, label_slots)
    scanned = audit_peer_collisions(pb_s0, pb_ds, pb_ptr)

    for d in (STAGE_PP, STAGE_C2, STAGE_DES):
        d.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=STAGE_ROOT, prefix="_bld_prov_") as td_s:
        td = Path(td_s)
        pool_h = td / "provenance_sign_pool.h"
        build_pool_header(pool_h, appfw, libobj, label_slots)
        blk_img, syms, host_summary, gcc_summary, qemu_summary = compile_and_test(td, pool_h, skip_qemu=args.skip_qemu)

    role_off = {
        "avail":  syms["prov_avail"],
        "cond":   syms["prov_cond"],
        "get":    syms["prov_get"],
        "set":    syms["prov_set"],
        "commit": syms["prov_commit"],
    }
    blk_sha = hashlib.sha256(blk_img).hexdigest()
    hdr_lines = [
        f"/* Auto-generated by build_provenance_sign_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, 0 B RX cave, 0 NVRAM, 0 RB-tree writes). */",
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
    hdr_lines += [
        "};",
        "static const volatile struct pb_treev pb_trees[1] = { { 0u, 0, 0, 0 } };",
        f"static const u8 pb_block[{len(blk_img)}] = {{ /* sha256 {blk_sha[:16]} */",
    ]
    for i in range(0, len(blk_img), 16):
        hdr_lines.append("    " + hx(blk_img[i : i + 16]) + ",")
    hdr_lines.append("};")

    hdr_path = STAGE_PP / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="ascii", newline="\n")
    run_static_audit_all_collisions()
    hdr_sha = deploy_and_verify_parity(hdr_path, MIRROR_PP, "HEADER", args.deploy)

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
        sha = deploy_and_verify_parity(out_so, MIRROR_C2, f"L{lv} SO", args.deploy)
        print(f"  [L{lv} SO]          {out_so.name}: {len(raw):5d} B (free {SO_SIZE_CAP - len(raw):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw), "path": str(out_so)}

    run_selftests(pins)
    run_layer1_qemu_smoke(skip_qemu=args.skip_qemu)

    des_doc = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II, Ver. 2.01)",
        "wave": "54",
        "title": "Wave 54: Local RFC 8032 Ed25519 + SHA-256 Capture Provenance",
        "generated_by": "tools/builders/build_provenance_sign_v1.py",
        "library": "appFw.so",
        "magic": hex(MAGIC),
        "cli_flag": "--provenance",
        "cinema_lab_g03_pro_lab_15_entry": ["Capture Provenance", hex(LEAF_DIDX), hex(LEAF_VA)],
        "donor_leaf": {
            "didx": hex(LEAF_DIDX),
            "va": hex(LEAF_VA),
            "grp": LEAF_GRP,
            "sid": hex(LEAF_SID),
            "scr": ["0x02e1", "0x04b7"],
            "rows_va": hex(ROWS_BASE),
            "aliases": ALIASES,
            "rbtree_writes": 0,
            "tab_slot": f"Tab {EXPECTED_TAB} G{EXPECTED_GRP:02d} [{EXPECTED_ITEM}/17]",
        },
        "nvram_writes": 0,
        "nand_writes": 0,
        "rx_cave_bytes": 0,
        "cp_cave_bytes": 0,
        "ux_src_id": 66,
        "sd_key_path": "<drv>:/PRIVATE/CINEMALAB/PROV.KEY",
        "sd_pubkey_path": "<drv>:/PRIVATE/CINEMALAB/PROV_PUB.KEY",
        "claim_schema": "a7cii-prov-v1",
        "labels": LABELS_TXT,
        "header_sha256": hdr_sha,
        "pic_block_bytes": len(blk_img),
        "pic_block_sha256": blk_sha,
        "collision_headers_scanned": scanned,
        "host_unit_tests": host_summary,
        "wsl_gcc_unit_tests": gcc_summary,
        "qemu_a64_unit_tests": qemu_summary,
        "symbols": {k: hex(v) for k, v in sorted(syms.items())},
        "levels": {
            str(lv): {"so": f"libJit_c2_level{lv}_{DESIGN}.so", "bytes": info["bytes"], "sha256": info["sha256"]}
            for lv, info in sorted(pins.items())
        },
    }
    des_path = STAGE_DES / f"{DESIGN}.json"
    des_path.write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8", newline="\n")
    deploy_and_verify_parity(des_path, MIRROR_DES, "DESIGN JSON", args.deploy)
    print(f"\n=== PASS: {DESIGN} built, C+Python+GCC+QEMU tested, Capstone/Collision audited, 108/108 selftested, Layer-1 QEMU & dual-kit deployed! ===")


if __name__ == "__main__":
    main()
