#!/usr/bin/env python3
"""Clean-Room Builder for Wave 32 `raw_stack_c2_v1` v3 (Levels 36/37/38):
In-Camera 14-Bit RAW Lab v3 (NEON v3 + All 6 Real-Silicon Bug Fixes):
  - Rows 0..3 (3313..3316): Static 4f/8f/16f RAW NR (+6/+9/+12 dB .DNG 1.4, 64-row band I/O)
  - Row  4    (3317)      : Handheld 8f 3x3 Multi-Tile +-64px Align + Adaptive Ghost Rejector
  - Row  5    (3318)      : Lossless 14-Bit Bit-Packed CinemaDNG 1.4 Sequence Recorder
                            (/DCIM/104CDNG/Cxxxx/ + Cxxxx_CDNG.JSON, -12.5% BW, Hi+ Burst,
                             Live PAL 25p / NTSC 23.976p, Live Digital Slate 'SLAT' ReelName)
Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53 NEON).

Exclusive Ver. 2.01 Resource Allocation (Zero New Menus, Zero Collisions):
  - Donor Leaf : 0x05AC0618 (didx=0x043e >= 0x200, grp=1073 < 1425, sid=0x07fd, en9=0->1, nrows=6!)
  - Native Rows: ALL 6 exclusive iconless rows 3313..3318 @ 0x05A84E70..0x05A85208
  - RX Cave    : 0 B AP RX cave, 0 B CP RX cave
  - OffBitmap  : Peer HUD render hook at hdr.e_hook (+0x34), y = 54..66, fmt 1 & 2 Porter-Duff UNDER
  - Toast Bus  : UXMB v1 (UX_SRC_RAWNR = 25u, Cinema Lab Group 2 Tools Item #14)
"""
from __future__ import annotations

import os
import sys as _sys_p
from pathlib import Path as _Path_p

_HERE_DIR = _Path_p(__file__).resolve().parent
_LOCAL_TOOLS = _HERE_DIR.parent
_MOD_ROOT_ENV = os.environ.get("A7CII_MOD_ROOT", "")
_cand_paths = [
    _HERE_DIR,
    *(_p / "sony-a7cii-feature-research" / "tools" / "builders" for _p in _HERE_DIR.parents),
]
if _MOD_ROOT_ENV:
    _cand_paths.append(_Path_p(_MOD_ROOT_ENV) / "sony-a7cii-feature-research" / "tools" / "builders")
for _cand in _cand_paths:
    if (_cand / "_paths.py").is_file():
        if str(_cand) not in _sys_p.path:
            _sys_p.path.insert(0, str(_cand))
        break
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import argparse
import hashlib
import importlib.util
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import capstone as C

sys.dont_write_bytecode = True

LOCAL_EXTRA_DIRS = (_LOCAL_TOOLS / "src", _LOCAL_TOOLS / "tests", _HERE_DIR)
OUT_DIR     = _paths.work_dir("build_raw_stack_v1") / "out"  # Default to work_dir (harvested by setup_workspace.py)
MOD_ROOT    = _paths.MOD_ROOT
PY          = _paths.PY
APPFW_P     = _paths.APPFW
LIBOBJ_P    = _paths.LIBOBJ
BENCH_DIR   = MOD_ROOT / "qemu-bench"
HELPER      = _paths.HELPER_DIR
HELPER_PP   = _paths.HELPER_PP_DIR

DESIGN      = "raw_stack_c2_v1"
MAGIC       = 0x4E574152  # 'RAWN'
RW_DELTA    = 0x10000
ROW_BYTES   = 0xB8
LEAF_BYTES  = 0xC0
SO_SIZE_CAP = 65520

LEAF_VA     = 0x05AC0618
LEAF_DIDX   = 0x043E
LEAF_GRP    = 1073
LEAF_SID    = 0x07FD
ROWS_BASE   = 0x05A84E70
ALIASES     = [3313, 3314, 3315, 3316, 3317, 3318]
ROW_VAS     = {3313 + i: ROWS_BASE + i * ROW_BYTES for i in range(6)}
LEAF_TITLE  = "RAW Lab / CinemaDNG"
ROW_LABELS  = [
    "Off",
    "Live ND4-64 / RAW NR",
    "Handheld 8f Align DNG",
    "3-Shot RAW HDR (.DNG)",
    "4-Shot Pixel Shift RGB",
    "CinemaDNG Seq (14b)",
]

APPFW_DLSYM             = 0x0165E810
APPFW_DLSYM_GOT         = 0x05BC1C10
APPFW_DRAW_STATE_B_FN   = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT  = 0x05B884E0
APPFW_DRAW_STATE_B_OFF  = 0x05C1EFE0
APPFW_SCRMGR_PTR        = 0x075B1BB0
APPFW_SCRMGR_GETID      = 0x01E4BA34
APPFW_SCRMGR_TOPID      = 0x01E4BD4C

APPFW_PID_40CE          = 0x034CD308
APPFW_PID_4038          = 0x034D1588
APPFW_PID_4039          = 0x034D15C8

APPFW_GETTER_SYSMODE    = 0x0285F040  # Ver. 2.01 PRM_whole_system_mode (2=STILLS, 3=MOVIE, 4/5/6=PLAY)
APPFW_SYSMODE_OFF       = 0x07E5D428
APPFW_GETTER_STILL_STAT = 0x0285E02C  # Ver. 2.01 SID 0x10c real capture-in-progress flag (u32: 1=capturing, 0=idle)
APPFW_STILL_STAT_OFF    = 0x07E5BB38
APPFW_GETTER_MEDIA_SLOTS = 0x0285EF78 # Ver. 2.01 exec_mount live media slots (3 x 0x70 B, +0x04=dev, +0x19=drv)
APPFW_MEDIA_SLOTS_OFF   = 0x07E5D0F8
APPFW_GETTER_SHUT_TYPE  = 0x028681D4  # Ver. 2.01 PRM_setting_still_shutter_type_anti_distortion_shutter (0/1/2)
APPFW_SHUT_TYPE_OFF     = 0x07E6F220
APPFW_GETTER_TEMP       = 0x0287AE30
APPFW_TEMP_OFF          = 0x07E82E90
APPFW_GETTER_NTSC_PAL   = 0x0287ABD8  # Wave 32 Bug 6: PRM_setting_ntsc_pal_selector (0=NTSC, 1=PAL)
APPFW_NTSC_PAL_OFF      = 0x07E82C90

# Verified Ver. 2.01 appFw.so PLT stubs & .got.plt slots for libInfraFsys.so (direct fallback if dlsym(0, ...) misses)
APPFW_PLT_FSYS_GET_DRV    = 0x0165D660
APPFW_GOT_FSYS_GET_DRV    = 0x05BC1338
APPFW_PLT_FSYS_FIND_FIRST = 0x0165D610
APPFW_GOT_FSYS_FIND_FIRST = 0x05BC1310
APPFW_PLT_FSYS_FIND_NEXT  = 0x0165F550
APPFW_GOT_FSYS_FIND_NEXT  = 0x05BC22B0
APPFW_PLT_FSYS_OPEN       = 0x0165E3F0
APPFW_GOT_FSYS_OPEN       = 0x05BC1A00
APPFW_PLT_FSYS_CLOSE      = 0x0165FA20
APPFW_GOT_FSYS_CLOSE      = 0x05BC2518
APPFW_PLT_FSYS_READ       = 0x0165DCC0
APPFW_GOT_FSYS_READ       = 0x05BC1668
APPFW_PLT_FSYS_WRITE      = 0x0165DB20
APPFW_GOT_FSYS_WRITE      = 0x05BC1598
APPFW_PLT_FSYS_SEEK       = 0x0165E460
APPFW_GOT_FSYS_SEEK       = 0x05BC1A38
APPFW_PLT_FSYS_MKDIR      = 0x0165E080
APPFW_GOT_FSYS_MKDIR      = 0x05BC1848
APPFW_PLT_FSYS_RENAME     = 0x0165F880
APPFW_GOT_FSYS_RENAME     = 0x05BC2448
APPFW_PLT_FSYS_REMOVE     = 0x0165DA00
APPFW_GOT_FSYS_REMOVE     = 0x05BC1508

LIBOBJ_INST             = 0x00174F78
LIBOBJ_MKTEXT           = 0x0012459C
LIBOBJ_IMPL             = 0x002EC9B8

FORBIDDEN_NVRAM_U32 = (
    0x036830A8, 0x01C032CC, 0x02CF195C, 0x02CF01FC,
    0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x0250BB00,
)
FORBIDDEN_NVRAM_TOKS = (
    "036830a8", "36830a8", "01c032cc", "1c032cc", "02cf195c", "02cf01fc",
    "0165eb40", "035aa8c0", "01c2732c", "0250bb00",
    "backup_write", "nvram_save", "bk_write", "bk_sync",
    bytes.fromhex("6c6963656e73655f747970655f").decode("ascii"),
)
FORBIDDEN_CLEANROOM_TOKS = tuple(
    bytes.fromhex(h).decode("ascii")
    for h in ("633a5c75736572735c", "68726e74", "6368726f6e6f73", "6b6f7a65")
)
FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FORBIDDEN_FP_ARITH_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
    "fsqrt", "fcmp", "fccmp", "fcvt", "scvtf", "ucvtf", "fneg", "fabs",
    "fmax", "fmin", "frint", "fcsel", "fmla", "fmls", "frecpe", "frsqrte",
)
FORBIDDEN_FP_SIMD_REG_RE = re.compile(r"\b[vqdshb](?:[0-9]|[12][0-9]|3[01])\b")
REQUIRED_NEON_INT_OPS = (
    "uaddw", "uaddw2", "rshrn", "rshrn2", "umin", "uabd", "uadalp", "addv",
    "umull", "umull2", "umlal", "umlal2", "shrn", "ld4", "st4", "st3",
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


FORBIDDEN_OBJ_RELOC_TYPES = {
    257: "R_AARCH64_ABS64",
    258: "R_AARCH64_ABS32",
    259: "R_AARCH64_ABS16",
    1025: "R_AARCH64_GLOB_DAT",
    1026: "R_AARCH64_JUMP_SLOT",
    1027: "R_AARCH64_RELATIVE",
}


def audit_obj_zero_abs_relocs(obj_path: Path):
    """Assert ZERO R_AARCH64_ABS64 / R_AARCH64_RELATIVE (or other abs/dyn) relocs in compiled .o BEFORE objcopy."""
    ob = obj_path.read_bytes()
    assert ob[:5] == b"\x7fELF\x02" and ob[5] == 1, f"{obj_path.name}: expected ELF64 LE"
    e_shoff, = struct.unpack_from("<Q", ob, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", ob, 0x3A)
    shstr_off, = struct.unpack_from("<Q", ob, e_shoff + e_shstr * e_shent + 24)
    bad = []
    total_relocs = 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, _, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", ob, sh)
        if sh_type not in (4, 9):  # SHT_RELA, SHT_REL
            continue
        sec_nm = ob[shstr_off + sh_name : ob.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        step = sh_entsz or (24 if sh_type == 4 else 16)
        for off in range(sh_off, sh_off + sh_sz, step):
            r_off, r_info = struct.unpack_from("<QQ", ob, off)
            rtype = r_info & 0xFFFFFFFF
            total_relocs += 1
            if rtype in FORBIDDEN_OBJ_RELOC_TYPES:
                bad.append((sec_nm, hex(r_off), FORBIDDEN_OBJ_RELOC_TYPES[rtype]))
    assert not bad, (
        f"FORBIDDEN unrelocated PIC relocations in {obj_path.name} "
        f"(flat pb_block has no dynamic linker): {bad[:12]}"
    )
    print(f"  PIC .o relocation audit PASS ({obj_path.name}): 0 R_AARCH64_ABS64/RELATIVE across {total_relocs} relocs!")


def audit_pb_block_zero_internal_str_ptrs(code_bytes: bytes, label: str):
    """Assert 0 8-byte aligned qwords in pb_block[0x40..] point to internal ASCII C-strings."""
    hits = []
    n = len(code_bytes)
    for off in range(0x40, n - 7, 8):
        q, = struct.unpack_from("<Q", code_bytes, off)
        if 0x40 <= q < n:
            end = code_bytes.find(b"\x00", q, min(n, q + 256))
            if end != -1 and (end - q) >= 3 and all(0x20 <= b <= 0x7E for b in code_bytes[q:end]):
                hits.append((hex(off), hex(q), code_bytes[q:end].decode("ascii")))
    assert not hits, f"FORBIDDEN unrelocated internal ASCII string pointers in {label}: {hits[:10]}"


def audit_clean_and_zero_nvram(txt: str, label: str):
    low_full = txt.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok not in low_full, f"FORBIDDEN clean-room token {tok!r} in {label}!"
    no_blk = re.sub(r"/\*.*?\*/", "", txt, flags=re.S)
    no_cmt = re.sub(r"//[^\n]*", "", no_blk)
    low = no_cmt.lower()
    for tok in FORBIDDEN_NVRAM_TOKS:
        assert tok not in low, f"FORBIDDEN NVRAM/LICENSE token {tok!r} in {label}!"


def build_pool_header(pool_h: Path):
    g_inst       = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext     = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_scrmgr_get = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_GETID, 32))
    g_scrmgr_top = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_TOPID, 32))
    g_dlsym      = struct.unpack("<4I", appfw.at(APPFW_DLSYM, 16))
    assert g_dlsym[3] == 0xD61F0220
    g_dsb        = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))

    ipc_wraps = {
        "G_PID_40CE": APPFW_PID_40CE,
        "G_PID_4038": APPFW_PID_4038,
        "G_PID_4039": APPFW_PID_4039,
    }
    ipc_words = {}
    for nm, va in ipc_wraps.items():
        ws = struct.unpack("<3I", appfw.at(va, 12))
        assert ws[0] == 0xA9BE7BFD and ws[1] == 0x910003FD
        ipc_words[nm] = ws

    getters = {
        "G_SYSMODE":     APPFW_GETTER_SYSMODE,
        "G_STILL_STAT":  APPFW_GETTER_STILL_STAT,
        "G_MEDIA_SLOTS": APPFW_GETTER_MEDIA_SLOTS,
        "G_SHUT_TYPE":   APPFW_GETTER_SHUT_TYPE,
        "G_TEMP":        APPFW_GETTER_TEMP,
        "G_NTSC_PAL":    APPFW_GETTER_NTSC_PAL,
    }
    g_words = {nm: struct.unpack("<5I", appfw.at(va, 20)) for nm, va in getters.items()}
    for nm, ws in g_words.items():
        assert ws[4] == 0xD65F03C0, f"Getter {nm} must end in ret!"
    md_plt = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    for pnm, pva, gva in (
        ("Fsys_GetDriveLetter", APPFW_PLT_FSYS_GET_DRV,    APPFW_GOT_FSYS_GET_DRV),
        ("Fsys_FindFirst",      APPFW_PLT_FSYS_FIND_FIRST, APPFW_GOT_FSYS_FIND_FIRST),
        ("Fsys_FindNext",       APPFW_PLT_FSYS_FIND_NEXT,  APPFW_GOT_FSYS_FIND_NEXT),
        ("Fsys_Open",           APPFW_PLT_FSYS_OPEN,       APPFW_GOT_FSYS_OPEN),
        ("Fsys_Close",          APPFW_PLT_FSYS_CLOSE,      APPFW_GOT_FSYS_CLOSE),
        ("Fsys_Read",           APPFW_PLT_FSYS_READ,       APPFW_GOT_FSYS_READ),
        ("Fsys_Write",          APPFW_PLT_FSYS_WRITE,      APPFW_GOT_FSYS_WRITE),
        ("Fsys_Seek",           APPFW_PLT_FSYS_SEEK,       APPFW_GOT_FSYS_SEEK),
        ("Fsys_Mkdir",          APPFW_PLT_FSYS_MKDIR,      APPFW_GOT_FSYS_MKDIR),
        ("Fsys_Rename",         APPFW_PLT_FSYS_RENAME,     APPFW_GOT_FSYS_RENAME),
        ("Fsys_Remove",         APPFW_PLT_FSYS_REMOVE,     APPFW_GOT_FSYS_REMOVE),
    ):
        pw = struct.unpack("<4I", appfw.at(pva, 16))
        assert pw[3] == 0xD61F0220, f"PLT {pnm} @ 0x{pva:x} must end in br x17!"
        pins = list(md_plt.disasm(appfw.at(pva, 16), pva))
        pg = int(pins[0].op_str.split("#")[1], 16)
        go = int(pins[1].op_str.split("#")[1].rstrip("]"), 16)
        assert pg + go == gva, f"PLT {pnm} GOT mismatch: 0x{pg+go:x} != 0x{gva:x}"
    # Verify exact Ver. 2.01 ADRP+ADD target offsets for SHUT_TYPE (0x07E6F220)
    assert g_words["G_SHUT_TYPE"][2] == 0x91407800 and g_words["G_SHUT_TYPE"][3] == 0x91352000, (
        f"Unexpected G_SHUT_TYPE encoding: {[hex(w) for w in g_words['G_SHUT_TYPE']]}"
    )

    assert LEAF_DIDX >= 0x200
    found_master = False
    for off in range(0x51C1858, 0x51C7168, 16):
        didx, ptr = struct.unpack_from("<QQ", appfw.at(off, 16))
        if didx == LEAF_DIDX:
            assert ptr == LEAF_VA and appfw.relative[off + 8] == LEAF_VA
            found_master = True
            break
    assert found_master

    refs = sorted(ro for ro, ra in appfw.relative.items() if ra == LEAF_VA)
    assert refs == [0x051C56B0, 0x05A46320, 0x05A53FE8, 0x05A6DA50]
    for cva in (0x05A462A8, 0x05A53F70, 0x05A6D9D8):
        assert appfw.u16(cva + 0x4E) == 0

    row_users = []
    for off in range(0x51C1858, 0x51C7168, 16):
        didx, lva = struct.unpack_from("<QQ", appfw.at(off, 16))
        if appfw.relative.get(lva + 0x58) == ROWS_BASE:
            row_users.append((didx, appfw.u16(lva + 0x3E)))
    assert row_users == [(LEAF_DIDX, 0)]

    ec_map = {}
    for k in range(1425):
        g_id, d_id = struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)
        ec_map[g_id] = d_id
    assert ec_map.get(LEAF_GRP) == LEAF_DIDX

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), LEAF_TITLE),
    ]
    for a, txt in zip(ALIASES, ROW_LABELS):
        rva = ROW_VAS[a]
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))
    for va_a, va_b, ea, eb, txt in labels:
        assert len(txt) < 24 and txt.isascii() and (ea >> 24) == 2 and (eb >> 24) == 2

    lines = [
        f"/* Auto-generated by build_raw_stack_v1.py (v32.0) for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define RS_NROWS                {len(ALIASES)}u",
        f"#define RS_NLABELS              {len(labels)}u",
        f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT         0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN   0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT  0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF  0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR        0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID      0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID      0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_PID_40CE          0x{APPFW_PID_40CE:x}UL",
        f"#define APPFW_PID_4038          0x{APPFW_PID_4038:x}UL",
        f"#define APPFW_PID_4039          0x{APPFW_PID_4039:x}UL",
        f"#define APPFW_GETTER_SYSMODE    0x{APPFW_GETTER_SYSMODE:x}UL",
        f"#define APPFW_SYSMODE_OFF       0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_GETTER_STILL_STAT 0x{APPFW_GETTER_STILL_STAT:x}UL",
        f"#define APPFW_STILL_STAT_OFF    0x{APPFW_STILL_STAT_OFF:x}UL",
        f"#define APPFW_GETTER_MEDIA_SLOTS 0x{APPFW_GETTER_MEDIA_SLOTS:x}UL",
        f"#define APPFW_MEDIA_SLOTS_OFF   0x{APPFW_MEDIA_SLOTS_OFF:x}UL",
        f"#define APPFW_PLT_FSYS_GET_DRV    0x{APPFW_PLT_FSYS_GET_DRV:x}UL",
        f"#define APPFW_GOT_FSYS_GET_DRV    0x{APPFW_GOT_FSYS_GET_DRV:x}UL",
        f"#define APPFW_PLT_FSYS_FIND_FIRST 0x{APPFW_PLT_FSYS_FIND_FIRST:x}UL",
        f"#define APPFW_GOT_FSYS_FIND_FIRST 0x{APPFW_GOT_FSYS_FIND_FIRST:x}UL",
        f"#define APPFW_PLT_FSYS_FIND_NEXT  0x{APPFW_PLT_FSYS_FIND_NEXT:x}UL",
        f"#define APPFW_GOT_FSYS_FIND_NEXT  0x{APPFW_GOT_FSYS_FIND_NEXT:x}UL",
        f"#define APPFW_PLT_FSYS_OPEN       0x{APPFW_PLT_FSYS_OPEN:x}UL",
        f"#define APPFW_GOT_FSYS_OPEN       0x{APPFW_GOT_FSYS_OPEN:x}UL",
        f"#define APPFW_PLT_FSYS_CLOSE      0x{APPFW_PLT_FSYS_CLOSE:x}UL",
        f"#define APPFW_GOT_FSYS_CLOSE      0x{APPFW_GOT_FSYS_CLOSE:x}UL",
        f"#define APPFW_PLT_FSYS_READ       0x{APPFW_PLT_FSYS_READ:x}UL",
        f"#define APPFW_GOT_FSYS_READ       0x{APPFW_GOT_FSYS_READ:x}UL",
        f"#define APPFW_PLT_FSYS_WRITE      0x{APPFW_PLT_FSYS_WRITE:x}UL",
        f"#define APPFW_GOT_FSYS_WRITE      0x{APPFW_GOT_FSYS_WRITE:x}UL",
        f"#define APPFW_PLT_FSYS_SEEK       0x{APPFW_PLT_FSYS_SEEK:x}UL",
        f"#define APPFW_GOT_FSYS_SEEK       0x{APPFW_GOT_FSYS_SEEK:x}UL",
        f"#define APPFW_PLT_FSYS_MKDIR      0x{APPFW_PLT_FSYS_MKDIR:x}UL",
        f"#define APPFW_GOT_FSYS_MKDIR      0x{APPFW_GOT_FSYS_MKDIR:x}UL",
        f"#define APPFW_PLT_FSYS_RENAME     0x{APPFW_PLT_FSYS_RENAME:x}UL",
        f"#define APPFW_GOT_FSYS_RENAME     0x{APPFW_GOT_FSYS_RENAME:x}UL",
        f"#define APPFW_PLT_FSYS_REMOVE     0x{APPFW_PLT_FSYS_REMOVE:x}UL",
        f"#define APPFW_GOT_FSYS_REMOVE     0x{APPFW_GOT_FSYS_REMOVE:x}UL",
        f"#define APPFW_GETTER_SHUT_TYPE  0x{APPFW_GETTER_SHUT_TYPE:x}UL",
        f"#define APPFW_SHUT_TYPE_OFF     0x{APPFW_SHUT_TYPE_OFF:x}UL",
        f"#define APPFW_GETTER_TEMP       0x{APPFW_GETTER_TEMP:x}UL",
        f"#define APPFW_TEMP_OFF          0x{APPFW_TEMP_OFF:x}UL",
        f"#define APPFW_GETTER_NTSC_PAL   0x{APPFW_GETTER_NTSC_PAL:x}UL",
        f"#define APPFW_NTSC_PAL_OFF      0x{APPFW_NTSC_PAL_OFF:x}UL",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"static const u32 RS_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_INST[7]       = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]     = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SCRMGR_GET[8] = {{ {fmt_u32(g_scrmgr_get)} }};",
        f"static const u32 G_SCRMGR_TOP[8] = {{ {fmt_u32(g_scrmgr_top)} }};",
        f"static const u32 G_DLSYM[4]      = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_DRAW_STATE_B[7] = {{ {fmt_u32(g_dsb)} }};",
    ]
    for nm, ws in ipc_words.items():
        lines.append(f"static const u32 {nm}[3] = {{ {fmt_u32(ws)} }};")
    for nm, ws in g_words.items():
        lines.append(f"static const u32 {nm}[5] = {{ {fmt_u32(ws)} }};")
    lines.append(f"static const struct rs_label_slot RS_LABELS[{len(labels)}] = {{")
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_sites(labels):
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x54) == 6 and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u16(LEAF_VA + 0x3E) == 0 and appfw.u32(LEAF_VA + 0x90) == 0
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE

    guards_d = [
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x24, 0, appfw.at(LEAF_VA + 0x24, 6),  b"", LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x54, 0, struct.pack("<I", 6),         b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 16), b"", LEAF_VA + 0x60 - RW_DELTA),
    ]
    row_sites = []
    for i, a in enumerate(ALIASES):
        rva = ROW_VAS[a]
        assert appfw.in_relro(rva, ROW_BYTES)
        assert appfw.u32(rva) == a and appfw.u32(rva + 4) == a
        assert appfw.at(rva + 0x1C, 2) == b"\x01\x01"
        assert appfw.u16(rva + 0x32) == 0
        assert appfw.at(rva + 0x48, 8) == b"\xff" * 8
        assert appfw.u32(rva + 0x60) == i and appfw.u32(rva + 0x64) == LEAF_SID
        guards_d.append((rva, 0, appfw.at(rva, 8), b"", rva - RW_DELTA))
        row_sites.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))

    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    leaf_sites = [
        (LEAF_VA + 0x3E, 1, b"\x00\x00", struct.pack("<H", 1), LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites + row_sites:
        assert appfw.at(va, len(ob)) == ob and ob != nb
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    pb_s0 = [
        (0x00000000,     0, appfw.buf[:16], b""),
        (APPFW_PID_40CE, 0, appfw.at(APPFW_PID_40CE, 16), b""),
    ]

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
        assert (va & 7) == 0 and appfw.in_relro(va, 8) and va in appfw.relative
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    ds_spans = sorted([(a, len(ob)) for a, _, ob, _, _ in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(ds_spans, ds_spans[1:]):
        assert a + la <= b

    return pb_s0, pb_ds, ptrs


def compile_and_test(td: Path, pool_h: Path):
    for fn in ("raw_stack_core.h", "raw_stack_ps_merge.h", "raw_stack_neon.c", "raw_stack_block.c",
               "raw_hdr_merge_core.h", "raw_hdr_merge_core.c",
               "raw_stack_loader.c", "fsys_sd_common.h", "ux_toast_bus.h", "natv_card_bus.h", "test_raw_stack_v1.c"):
        txt = _paths.find_file(fn, extra_dirs=LOCAL_EXTRA_DIRS).read_text(encoding="utf-8")
        audit_clean_and_zero_nvram(txt, fn)
        (td / fn).write_text(txt, encoding="utf-8", newline="\n")
    (td / "raw_stack_pool.h").write_text(pool_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")

    (td / "rs_scalar_ref.c").write_text(
        "#define RS_FORCE_SCALAR 1\n"
        "#define rs_neon_zero                     ref_rs_neon_zero\n"
        "#define rs_neon_accum_u16_to_u32         ref_rs_neon_accum_u16_to_u32\n"
        "#define rs_neon_accum_row_shifted        ref_rs_neon_accum_row_shifted\n"
        "#define rs_neon_finalize_pow2_u32_to_u16 ref_rs_neon_finalize_pow2_u32_to_u16\n"
        "#define rs_neon_finalize_recip_u32_to_u16 ref_rs_neon_finalize_recip_u32_to_u16\n"
        "#define rs_neon_finalize_div_u32_to_u16  ref_rs_neon_finalize_div_u32_to_u16\n"
        "#define rs_neon_clamp14_copy_u16         ref_rs_neon_clamp14_copy_u16\n"
        "#define rs_neon_bayer_stats_u16          ref_rs_neon_bayer_stats_u16\n"
        "#define rs_neon_ghost_init_band          ref_rs_neon_ghost_init_band\n"
        "#define rs_neon_ghost_accum_u16          ref_rs_neon_ghost_accum_u16\n"
        "#define rs_neon_ghost_accum_row_shifted  ref_rs_neon_ghost_accum_row_shifted\n"
        "#define rs_neon_ghost_finalize_u16       ref_rs_neon_ghost_finalize_u16\n"
        "#define rs_pack14_row_bytes              ref_rs_pack14_row_bytes\n"
        "#define rs_pack14_image_bytes            ref_rs_pack14_image_bytes\n"
        "#define rs_neon_pack14_u16               ref_rs_neon_pack14_u16\n"
        "#define rs_unpack14_u16                  ref_rs_unpack14_u16\n"
        "#define rs_extract_superpixel_patch      ref_rs_extract_superpixel_patch\n"
        "#define rs_neon_patch_sad_u16            ref_rs_neon_patch_sad_u16\n"
        "#define rs_align_tile_c2f                ref_rs_align_tile_c2f\n"
        "#define rs_estimate_bayer_shift          ref_rs_estimate_bayer_shift\n"
        "#define rs_median9_i32                   ref_rs_median9_i32\n"
        "#define rs_estimate_bayer_shift_3x3_mem  ref_rs_estimate_bayer_shift_3x3_mem\n"
        "#define rs_sony_decrypt_words            ref_rs_sony_decrypt_words\n"
        "#define rs_arw_parse_header              ref_rs_arw_parse_header\n"
        "#define rs_smpte_frames_to_bcd           ref_rs_smpte_frames_to_bcd\n"
        "#define rs_smpte_bcd_to_str              ref_rs_smpte_bcd_to_str\n"
        "#define rs_format_cdng_reel_name         ref_rs_format_cdng_reel_name\n"
        "#define rs_dng_build_header              ref_rs_dng_build_header\n"
        "#define rs_cdng_build_header             ref_rs_cdng_build_header\n"
        "#define rs_cdng_format_sidecar_json      ref_rs_cdng_format_sidecar_json\n"
        "#define rs_stack_scratch_bytes           ref_rs_stack_scratch_bytes\n"
        "#define rs_stack_memory_burst_to_dng_ex  ref_rs_stack_memory_burst_to_dng_ex\n"
        "#define rs_stack_memory_burst_to_dng     ref_rs_stack_memory_burst_to_dng\n"
        "#define rs_arw_memory_to_cdng_frame_ex   ref_rs_arw_memory_to_cdng_frame_ex\n"
        "#define rs_arw_memory_to_cdng_frame      ref_rs_arw_memory_to_cdng_frame\n"
        "#define rs_parse_rawn_seq                ref_rs_parse_rawn_seq\n"
        "#define rs_parse_cdng_seq                ref_rs_parse_cdng_seq\n"
        "#define rs_is_excluded_dcim_dir          ref_rs_is_excluded_dcim_dir\n"
        "#define rs_arw_path_is_newer             ref_rs_arw_path_is_newer\n"
        "#define rs_format_saved_toast            ref_rs_format_saved_toast\n"
        "#define rs_flush_poll_init               ref_rs_flush_poll_init\n"
        "#define rs_flush_poll_step               ref_rs_flush_poll_step\n"
        "#define rs_is_liveview_sid               ref_rs_is_liveview_sid\n"
        "#define rs_is_shooting_screen            ref_rs_is_shooting_screen\n"
        "#define rs_resolve_scrmgr_top_sid        ref_rs_resolve_scrmgr_top_sid\n"
        "#define rs_guard_init                    ref_rs_guard_init\n"
        "#define rs_guard_tick_wait               ref_rs_guard_tick_wait\n"
        "#define rs_guard_check_before_shot       ref_rs_guard_check_before_shot\n"
        "#define rs_under_rgba4444                ref_rs_under_rgba4444\n"
        "#define rs_under_abgr8888                ref_rs_under_abgr8888\n"
        "#define rs_render_hud_offbitmap          ref_rs_render_hud_offbitmap\n"
        '#include "raw_stack_neon.c"\n',
        encoding="ascii", newline="\n",
    )

    host_summary = "skipped"
    qemu_summary = "skipped"
    snr_report = {}
    if not _paths.skip_host_tests():
        host_exe = _paths.host_exe(td / "test_raw_stack_v1")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td),
             str(td / "test_raw_stack_v1.c"), str(td / "raw_stack_neon.c"), str(td / "rs_scalar_ref.c"),
             "-o", str(host_exe)])
        host_out = run([str(host_exe)], cwd=str(td))
        print("  [HOST]", host_out.strip().replace("\n", "\n  [HOST] "))
        assert "ALL " in host_out and "RAW_STACK UNIT ASSERTIONS PASSED" in host_out
        host_summary = host_out.strip().splitlines()[-1]

        if not _paths.skip_qemu():
            sys.path.insert(0, str(BENCH_DIR))
            import layer1_qemu_harness as L1  # type: ignore
            qemu_bin, _ = L1.ensure_guest_binaries(PY)
            a64_bin = td / "test_raw_stack_v1_a64"
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-mno-outline-atomics", "-static", "-O2",
                 "-Wall", "-Wextra", "-Werror", "-I", str(td),
                 str(td / "test_raw_stack_v1.c"), str(td / "raw_stack_neon.c"), str(td / "rs_scalar_ref.c"),
                 "-o", str(a64_bin)])
            dng_dir = td / "qemu_dng_out"
            dng_dir.mkdir(parents=True, exist_ok=True)
            qemu_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin),
                            "-cpu", "cortex-a53", L1.win_to_wsl_path(a64_bin),
                            "--emit-dng-dir", L1.win_to_wsl_path(dng_dir)])
            print("  [QEMU AARCH64 NEON]", qemu_out.strip().replace("\n", "\n  [QEMU AARCH64 NEON] "))
            assert "TARGET=AArch64-NEON-SIMD" in qemu_out and "RAW_STACK UNIT ASSERTIONS PASSED" in qemu_out
            qemu_summary = qemu_out.strip().splitlines()[-1]

            snr_script = _paths.find_file("verify_raw_dng_snr.py", extra_dirs=LOCAL_EXTRA_DIRS)
            if snr_script.is_file():
                snr_report_p = OUT_DIR / "raw_stack_dng_snr_report.json"
                hud_png_p = OUT_DIR / "renders" / "raw_stack_v3_hud.png"
                judge_out = run([str(PY), "-B", str(snr_script),
                                 "--fixture-dir", str(dng_dir),
                                 "--report-out", str(snr_report_p),
                                 "--hud-png-out", str(hud_png_p)])
                print(judge_out.strip())
                assert "ALL 4 DNG 1.4 SNR + GHOST REJECTION + PACKED-14B CINEMADNG + SAFE-ZONE HUD GATES PASSED!" in judge_out
                snr_report = json.loads(snr_report_p.read_text(encoding="utf-8"))

    (td / "link.ld").write_text(
        "ENTRY(rawnr_avail)\nSECTIONS {\n  . = 0;\n"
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
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-mno-outline-atomics",
        "-Oz", "-mcmodel=tiny", "-ffreestanding", "-fno-builtin",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
        "-fno-stack-protector", "-fno-strict-aliasing",
        "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-ffunction-sections", "-fdata-sections",
        "-Wall", "-Wextra", "-Werror", "-I", str(td),
    ]
    obj = td / "rawnr.o"
    elf = td / "rawnr.elf"
    raw = td / "rawnr.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "raw_stack_block.c"), "-o", str(obj)])
    audit_obj_zero_abs_relocs(obj)
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
         f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
         "-Wl,-u,rawnr_avail", "-Wl,-u,rawnr_cond", "-Wl,-u,rawnr_get",
         "-Wl,-u,rawnr_set", "-Wl,-u,rawnr_commit",
         "-Wl,-u,rawnr_worker_main", "-Wl,-u,rawnr_render_offbitmap",
         "-Wl,-u,rs_neon_bayer_stats_u16",
         str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    want = ("rawnr_avail", "rawnr_cond", "rawnr_get", "rawnr_set", "rawnr_commit",
            "rawnr_worker_main", "rawnr_render_offbitmap", "__rodata_start")
    syms, sym_sizes = {}, {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type = struct.unpack_from("<II", eb, sh)
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
        nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm.startswith(".rela") or nm in (".got", ".got.plt", ".data", ".bss", ".dynamic"):
            assert sh_sz == 0, f"Forbidden section {nm} non-empty ({sh_sz} B)!"
        if sh_type == 2:
            str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in want:
                    syms[snm] = st_val
                    sym_sizes[snm] = st_size

    assert syms["rawnr_avail"] == 0x40
    code = bytearray(raw.read_bytes())
    struct.pack_into("<IIIIIIII", code, 0x18,
                     syms["rawnr_avail"],
                     syms["rawnr_get"],
                     syms["rawnr_set"],
                     syms["rawnr_commit"],
                     syms["rawnr_cond"],
                     len(ALIASES),
                     syms["rawnr_worker_main"],
                     syms["rawnr_render_offbitmap"])
    while len(code) % 16:
        code.append(0)
    code_bytes = bytes(code)

    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    g0, gsz = syms["rawnr_get"], sym_sizes["rawnr_get"]
    bad_get = [f"{ins.mnemonic} {ins.op_str}" for ins in md.disasm(code_bytes[g0 : g0 + gsz], g0)
               if ins.mnemonic in ("svc", "bl", "blr")]
    assert not bad_get, f"rawnr_get not lock-free: {bad_get}"

    text_slice = code_bytes[0x40 : syms["__rodata_start"]]
    n_ins = 0
    neon_seen = set()
    for ins in md.disasm(text_slice, 0x40):
        n_ins += 1
        assert ins.mnemonic != "adrp", f"ADRP at 0x{ins.address:x}!"
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES), f"LSE {ins.mnemonic}!"
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_ARITH_PREFIXES), f"FP arith {ins.mnemonic}!"
        if ins.mnemonic in REQUIRED_NEON_INT_OPS:
            neon_seen.add(ins.mnemonic)
    assert n_ins == len(text_slice) // 4
    missing_neon = set(REQUIRED_NEON_INT_OPS) - neon_seen
    assert not missing_neon, f"Missing NEON v3 ops: {missing_neon}"
    for off in range(0, len(code_bytes) - 3, 4):
        w, = struct.unpack_from("<I", code_bytes, off)
        assert w not in FORBIDDEN_NVRAM_U32
    audit_pb_block_zero_internal_str_ptrs(code_bytes, DESIGN)

    print(f"  Capstone PIC+NEON v3 audit PASSED: {len(code_bytes):,} B ({n_ins} insns, NEON={sorted(neon_seen)})")
    return code_bytes, syms, sorted(neon_seen), host_summary, qemu_summary, snr_report


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP, f"{so_path.name} exceeds cap ({len(raw)} > {SO_SIZE_CAP})"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and raw[5] == 1

    # Strict M11 banner check inside compiled .so binary!
    verb = {36: "check (read-only)", 37: "apply", 38: "put back"}[level]
    exp_banner = f"== level {level}: {verb} the sites of {DESIGN} in appFw.so".encode("ascii")
    assert exp_banner in raw, f"Missing strict M11 banner {exp_banner!r} in {so_path.name}!"
    assert b" mapped at " in raw, f"Missing ' mapped at ' marker in {so_path.name}!"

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
        assert tag != 1, f"DT_NEEDED present in {so_path.name}!"
    assert soname == "libJit.so", f"Unexpected DT_SONAME {soname!r}"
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
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES)
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_ARITH_PREFIXES)
        assert not FORBIDDEN_FP_SIMD_REG_RE.search(ins.op_str), (
            f"FP/SIMD reg in L{level} loader .text: {ins.mnemonic} {ins.op_str}"
        )
        if level == 36 and ins.mnemonic == "svc":
            window = " | ".join(f"{x.mnemonic} {x.op_str}" for x in insns[max(0, idx - 6) : idx])
            assert "#0x44" not in window and "#68" not in window, "pwrite64 found in Level 36!"
    for off in range(0, len(raw) - 3, 4):
        w, = struct.unpack_from("<I", raw, off)
        assert w not in FORBIDDEN_NVRAM_U32
    low_raw = raw.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok.encode("ascii") not in low_raw, f"FORBIDDEN clean-room token {tok!r} in {so_path.name}!"


def audit_collisions(pb_s0, pb_ds, ptrs):
    ours_write = set()
    ours_guard = set()
    for va, k, ob, _ in pb_s0:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, k, ob, _, _ in pb_ds:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, _, _, _ in ptrs:
        ours_write.update(range(va, va + 8))

    scan_roots = [
        HELPER,
        HELPER_PP,
        MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check",
        MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check",
        MOD_ROOT / "wave31_cinema_feel" / "out",
        MOD_ROOT / "wave31_cinema_vitals" / "out",
        MOD_ROOT / "wave31_cine_fiz" / "out",
        MOD_ROOT / "wave31_pro_audio" / "out",
        MOD_ROOT / "wave31_lang_unlock" / "out",
        OUT_DIR.parent.parent / "wave31_sd_session" / "out",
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
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    rng = set(range(va, va + 8))
                    if rng & (ours_write | ours_guard):
                        collisions.append((hp.name, f"pb_ptr 0x{va:x}", hex(min(rng & (ours_write | ours_guard)))))
    assert not collisions, f"COLLISIONS DETECTED: {collisions[:10]}"
    print(f"  Collision audit PASS: 0 overlaps across {scanned} peer appFw.so headers!")
    return scanned


def run_selftests(pins, helper_c2_dir: Path):
    if _paths.skip_builder_selftest():
        return
    c2_dir = _paths.CT6_DIR
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for lv, (sha, _) in pins.items():
        mod.PINS[(lv, DESIGN)] = sha
    mod.install()
    for lv, (sha, _) in sorted(pins.items()):
        so_bytes = (helper_c2_dir / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")


def run_layer1_qemu_coexistence(helper_c2_dir: Path, helper_pp_dir: Path):
    if _paths.skip_qemu():
        return {}
    sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore

    # Full Cinema Lab coexistence stack:
    # cinema_lab + xpan_cp + scope_osd + frame_guides + xpan_stills + digital_slate
    # + ghost_overlay + session_snap + raw_stack_c2_v1 (v3!) + cinema_lab_label!
    kit_ct6 = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    kit_c2 = kit_ct6 / "helper_c2"
    kit_h = kit_ct6 / "helper"
    kit_pp = kit_ct6 / "helper_pp"
    csnp_dir = OUT_DIR.parent.parent / "wave31_sd_session" / "out"

    apply_steps = []
    check36_steps = []
    extra_hdr_dirs = [helper_pp_dir]
    if kit_h.is_dir():
        extra_hdr_dirs.append(kit_h)
    if kit_pp.is_dir():
        extra_hdr_dirs.append(kit_pp)

    # Base infrastructure + Cinema Lab peers (all READ-ONLY from kit_c2 / staged Wave 31)
    peer_specs = [
        (19, 20, None, "cinema_lab_c2_v1",       kit_c2, None),
        (16, 17, None, "xpan_cp_c2_v1",          kit_c2, None),
        (37, 38, 36,   "scope_osd_c2_v1",        kit_c2, None),
        (37, 38, 36,   "frame_guides_c2_v1",     kit_c2, None),
        (37, 38, 36,   "xpan_stills_c2_v1",
         (_paths.work_dir("build_xpan_stills_v1") / "helper_c2") if (_paths.work_dir("build_xpan_stills_v1") / "helper_c2" / "libJit_c2_level37_xpan_stills_c2_v1.so").is_file() else kit_c2,
         (_paths.work_dir("build_xpan_stills_v1") / "helper_pp") if (_paths.work_dir("build_xpan_stills_v1") / "helper_pp" / "expected_pb_xpan_stills_c2_v1.h").is_file() else None),
        (37, 38, 36,   "digital_slate_c2_v1",    kit_c2, None),
        (37, 38, 36,   "ghost_overlay_c2_v1",    kit_c2, None),
        (37, 38, 36,   "session_snap_c2_v1",     csnp_dir / "helper_c2", csnp_dir / "helper_pp"),
    ]
    putback_pairs = []
    for lv_app, lv_pb, lv_chk, pname, pc2, ppp in peer_specs:
        s_app = pc2 / f"libJit_c2_level{lv_app}_{pname}.so"
        s_pb = pc2 / f"libJit_c2_level{lv_pb}_{pname}.so"
        s_chk = (pc2 / f"libJit_c2_level{lv_chk}_{pname}.so") if lv_chk else None
        if s_app.is_file() and s_pb.is_file() and (s_chk is None or s_chk.is_file()):
            apply_steps.append({"level": lv_app, "design": pname, "so_path": s_app})
            if s_chk is not None:
                check36_steps.append({"level": lv_chk, "design": pname, "so_path": s_chk})
            putback_pairs.append({"level": lv_pb, "design": pname, "so_path": s_pb})
            if ppp and ppp.is_dir():
                extra_hdr_dirs.append(ppp)

    # Our newly built Wave 32 raw_stack_c2_v1 v3!
    apply_steps.append({"level": 37, "design": DESIGN, "so_path": helper_c2_dir / f"libJit_c2_level37_{DESIGN}.so"})
    check36_steps.append({"level": 36, "design": DESIGN, "so_path": helper_c2_dir / f"libJit_c2_level36_{DESIGN}.so"})
    putback_pairs.append({"level": 38, "design": DESIGN, "so_path": helper_c2_dir / f"libJit_c2_level38_{DESIGN}.so"})

    # Cinema Lab runtime label hook (applied last, put back first)
    cll_36 = kit_c2 / "libJit_c2_level36_cinema_lab_label_c2_v1.so"
    cll_37 = kit_c2 / "libJit_c2_level37_cinema_lab_label_c2_v1.so"
    cll_38 = kit_c2 / "libJit_c2_level38_cinema_lab_label_c2_v1.so"
    if cll_36.is_file() and cll_37.is_file() and cll_38.is_file():
        apply_steps.append({"level": 37, "design": "cinema_lab_label_c2_v1", "so_path": cll_37})
        check36_steps.append({"level": 36, "design": "cinema_lab_label_c2_v1", "so_path": cll_36})
        putback_pairs.append({"level": 38, "design": "cinema_lab_label_c2_v1", "so_path": cll_38})

    putback_steps = list(reversed(putback_pairs))

    rep = L1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=tuple(extra_hdr_dirs),
        test_reapply=True,
        run_menu_walker=True,
    )
    (OUT_DIR / f"{DESIGN}_layer1_report.json").write_text(json.dumps(rep, indent=2) + "\n", encoding="utf-8")
    cbs = rep.get("pb_callbacks", [])
    cb_ok = sum(1 for c in cbs if c.get("ok"))
    mw = rep.get("menu_walker", {})
    lrl = rep.get("live_leaf_row_leaks", {})
    pc = rep.get("putback_clean", {})
    peer_names = [s["design"] for s in apply_steps]
    print(
        f"  Layer-1 QEMU Coexistence ({len(peer_names)} modules: {', '.join(peer_names)}): "
        f"all_ok={rep.get('all_ok')}, pb_cb={cb_ok}/{len(cbs)}, "
        f"mw_ok={mw.get('ok')}, leaks={lrl.get('leaks_count')}, "
        f"cp_diff={pc.get('cp_diff_bytes')} B"
    )
    assert rep.get("all_ok") is True and mw.get("ok") is True, f"Layer-1 failed: {rep.get('errors')}"
    assert lrl.get("leaks_count") == 0
    assert pc.get("cp_diff_bytes") == 0 and pc.get("appfw_text_restored") is True
    assert cb_ok == len(cbs)
    rs_pb = [x for x in cbs if int(x.get("didx", "0"), 16) == LEAF_DIDX]
    assert len(rs_pb) == 1 and rs_pb[0].get("nrows") == 6 and rs_pb[0].get("transitions_ok") == 6
    assert rs_pb[0].get("row_runtime_labels") == 6 and rs_pb[0].get("ok") is True
    print(
        f"  Layer-1 QEMU Coexistence PASS ({len(peer_names)} modules): "
        f"all_ok=True, pb_callbacks={cb_ok}/{len(cbs)}, leaks=0, cp_diff=0 B, "
        f"raw_stack didx=0x43e nrows=6 transitions=6/6 labels=6/6!"
    )
    return rep


def deploy_dual_kits(helper_c2_dir: Path, helper_dir: Path, helper_pp_dir: Path, design_json: Path, pins: dict):
    """Mirror built .so, expected_pb_*.h, and design JSON into BOTH kits and verify exact SHA-256 parity."""
    kit_roots = [
        MOD_ROOT / name
        for name in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1")
        if (MOD_ROOT / name / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check").is_dir()
    ]
    if not kit_roots:
        return []
    pb_src = helper_pp_dir / f"expected_pb_{DESIGN}.h"
    pb_sha = hashlib.sha256(pb_src.read_bytes()).hexdigest()
    js_sha = hashlib.sha256(design_json.read_bytes()).hexdigest()
    deployed = []
    for kroot in kit_roots:
        kct6 = kroot / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
        kc2  = kct6 / "helper_c2"
        kh   = kct6 / "helper"
        kpp  = kct6 / "helper_pp"
        kdes1 = kroot / "windows" / "tools" / "modding" / "designs"
        kdes2 = kct6 / "designs"
        for lv, (exp_sha, exp_sz) in sorted(pins.items()):
            fn = f"libJit_c2_level{lv}_{DESIGN}.so"
            dst = _paths.safe_copy2(helper_c2_dir / fn, kc2 / fn)
            raw = dst.read_bytes()
            assert len(raw) == exp_sz and hashlib.sha256(raw).hexdigest() == exp_sha, f"Kit parity mismatch: {dst}"
        for hdst_dir in (kh, kpp):
            if hdst_dir.is_dir():
                hdst = _paths.safe_copy2(pb_src, hdst_dir / pb_src.name)
                assert hashlib.sha256(hdst.read_bytes()).hexdigest() == pb_sha, f"Header parity mismatch: {hdst}"
        for ddir in (kdes1, kdes2):
            if ddir.is_dir():
                ddst = _paths.safe_copy2(design_json, ddir / design_json.name)
                assert hashlib.sha256(ddst.read_bytes()).hexdigest() == js_sha, f"JSON parity mismatch: {ddst}"
        deployed.append(kroot.name)
        print(f"  DUAL-KIT DEPLOY PASS ({kroot.name}): L36/L37/L38 .so + expected_pb + JSON SHA-256 verified!")
    return deployed


def main():
    global OUT_DIR
    ap = argparse.ArgumentParser(description="Build & Verify Wave 48 raw_stack_c2_v1 (Live Digital ND4..ND64)")
    ap.add_argument("--out-dir", type=Path, default=None, help="Staged output root directory")
    ap.add_argument("--no-deploy-kits", action="store_true", help="Skip mirroring built outputs into sibling kits")
    args = ap.parse_args()
    if args.out_dir is not None:
        OUT_DIR = args.out_dir.resolve()

    helper_c2_dir = OUT_DIR / "helper_c2"
    helper_pp_dir = OUT_DIR / "helper_pp"
    helper_dir    = OUT_DIR / "helper"
    designs_dir   = OUT_DIR / "designs"
    renders_dir   = OUT_DIR / "renders"
    for d in (OUT_DIR, helper_c2_dir, helper_pp_dir, helper_dir, designs_dir, renders_dir):
        d.mkdir(parents=True, exist_ok=True)

    work_parent = _paths.WORK_ROOT
    work_parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=work_parent, prefix="_bld_rs_v3_") as td_s:
        td = Path(td_s)
        pool_h = td / "raw_stack_pool.h"
        labels = build_pool_header(pool_h)
        pb_s0, pb_ds, ptrs = build_sites(labels)
        code_bytes, syms, neon_ops, host_summary, qemu_summary, snr_report = compile_and_test(td, pool_h)

        role_off = {
            "avail":  syms["rawnr_avail"],
            "cond":   syms["rawnr_cond"],
            "get":    syms["rawnr_get"],
            "set":    syms["rawnr_set"],
            "commit": syms["rawnr_commit"],
        }
        blk_sha = hashlib.sha256(code_bytes).hexdigest()
        pb_h_pp = helper_pp_dir / f"expected_pb_{DESIGN}.h"
        pb_h_hp = helper_dir / f"expected_pb_{DESIGN}.h"
        out = [
            f"/* Auto-generated by build_raw_stack_v1.py (v32.0): {DESIGN} v3 (ILCE-7CM2 Ver. 2.01, 0 B RX cave, 0 NVRAM). */",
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
        out.append("#if LEVEL == 37")
        out.append(f"static const u8 pb_block[{len(code_bytes)}] = {{ /* sha256 {blk_sha[:16]} */")
        for i in range(0, len(code_bytes), 16):
            out.append("    " + hx(code_bytes[i : i + 16]) + ",")
        out.append("};")
        out.append("#else")
        out.append(f"static const u8 pb_block_head[64] = {{ {hx(code_bytes[:64])} }};")
        out.append(f"static const u8 pb_block_tail[16] = {{ {hx(code_bytes[-16:])} }};")
        out.append("#endif")
        pb_txt = "\n".join(out) + "\n"
        pb_h_pp.write_text(pb_txt, encoding="ascii", newline="\n")
        pb_h_hp.write_text(pb_txt, encoding="ascii", newline="\n")

        loader_p = _paths.find_file("raw_stack_loader.c", extra_dirs=LOCAL_EXTRA_DIRS)
        cc_so = [
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics",
            "-mgeneral-regs-only", "-std=gnu11", "-Oz",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
            "-Wall", "-Wextra", "-Werror",
            "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
            "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
            "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,norelro", "-Wl,--build-id=none", "-g0", "-s",
            "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections", "-Wl,-z,max-page-size=4096",
        ]
        pins = {}
        natv_inc = str(_paths.find_file("natv_card_bus.h", extra_dirs=LOCAL_EXTRA_DIRS).parent)
        for lv in (36, 37, 38):
            out_so = helper_c2_dir / f"libJit_c2_level{lv}_{DESIGN}.so"
            run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{pb_h_pp.as_posix()}"', "-I", natv_inc, str(loader_p), "-o", str(out_so)])
            audit_built_so(out_so, lv)
            raw = out_so.read_bytes()
            sha = hashlib.sha256(raw).hexdigest()
            print(f"  BUILT {out_so.name}: {len(raw):,} B, SHA256={sha}")
            pins[lv] = (sha, len(raw))

    scanned = audit_collisions(pb_s0, pb_ds, ptrs)
    run_selftests(pins, helper_c2_dir)
    l1_rep = run_layer1_qemu_coexistence(helper_c2_dir, helper_pp_dir)

    meta = {
        "design": DESIGN,
        "camera": "ILCE-7CM2 (a7C II), firmware 2.01",
        "wave": "48",
        "module_revision": 5,
        "live_nd_levels": [
            "ND4 (2-stop, 4f, +6 dB)",
            "ND8 (3-stop, 8f, +9 dB)",
            "ND16 (4-stop, 16f, +12 dB)",
            "ND32 (5-stop, 32f, +15 dB)",
            "ND64 (6-stop, 64f, +18 dB)",
        ],
        "title": LEAF_TITLE,
        "magic": hex(MAGIC),
        "donor_leaf_va": hex(LEAF_VA),
        "donor_didx": hex(LEAF_DIDX),
        "donor_grp": LEAF_GRP,
        "donor_sid": hex(LEAF_SID),
        "rows_base": hex(ROWS_BASE),
        "nrows": len(ALIASES),
        "aliases": ALIASES,
        "row_labels": ROW_LABELS,
        "cinemadng_row": 5,
        "cinemadng_alias": 3318,
        "cinemadng_row_va": hex(ROW_VAS[3318]),
        "rx_cave_bytes": 0,
        "cp_cave_bytes": 0,
        "nvram_writes": 0,
        "nand_writes": 0,
        "pic_block_bytes": len(code_bytes),
        "neon_int_simd_ops": neon_ops,
        "v3_silicon_fixes": [
            "B1_aarch64_O_DIRECTORY_0x4000_and_mnt_sd_first",
            "B2_hud_safe_zone_y54_66_fmt1_fmt2_porter_duff_under",
            "B3_async_sd_burst_flush_stability_poll",
            "B4_reboot_safe_seq_scan_and_atomic_tmp_fsync_renameat",
            "B5_lossless_14bit_pack_minus_12_5pct_and_hi_plus_s2_hold",
            "B6_sr2subifd_wb_0x7313_live_pal_ntsc_slate_reel_csnp_abi",
        ],
        "ux_src_id": 25,
        "cinema_lab_group": "G02_Tools",
        "peer_headers_audited": scanned,
        "host_unit_tests": host_summary,
        "qemu_neon_unit_tests": qemu_summary,
        "dng_snr_judge_cases": snr_report.get("cases", []),
        "ghost_rejection_judge": snr_report.get("ghost_rejection", {}),
        "cinemadng_sequence_judge": {
            "clip_id": snr_report.get("cinemadng_sequence", {}).get("clip_id"),
            "reel_name": snr_report.get("cinemadng_sequence", {}).get("reel_name"),
            "packed_14bit": snr_report.get("cinemadng_sequence", {}).get("packed_14bit"),
            "bandwidth_saving_pct": snr_report.get("cinemadng_sequence", {}).get("bandwidth_saving_pct"),
            "sr2_wb_verified": snr_report.get("cinemadng_sequence", {}).get("sr2_wb_verified"),
            "frame_count": snr_report.get("cinemadng_sequence", {}).get("frame_count"),
            "all_lossless": snr_report.get("cinemadng_sequence", {}).get("all_lossless"),
            "sidecar_valid": snr_report.get("cinemadng_sequence", {}).get("sidecar_valid"),
        },
        "hud_audit": snr_report.get("hud_audit", {}),
        "layer1_coexistence": {
            "all_ok": l1_rep.get("all_ok"),
            "modules": [s.get("design") for s in l1_rep.get("apply_steps", [])],
            "live_leaf_row_leaks": l1_rep.get("live_leaf_row_leaks", {}).get("leaks_count"),
            "cp_diff_bytes": l1_rep.get("putback_clean", {}).get("cp_diff_bytes"),
        },
        "pins": {str(lv): {"sha256": sha, "bytes": sz} for lv, (sha, sz) in pins.items()},
    }
    design_json = designs_dir / f"{DESIGN}.json"
    design_json.write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8", newline="\n")
    if (
        not args.no_deploy_kits
        and args.out_dir is None
        and not os.environ.get("A7CII_OUT_C2")
        and not os.environ.get("A7CII_HELPER_DIR")
    ):
        deploy_dual_kits(helper_c2_dir, helper_dir, helper_pp_dir, design_json, pins)
    print(f"=== {DESIGN} Wave 48 Live Digital ND4..64 COMPLETE ===")


if __name__ == "__main__":
    main()
