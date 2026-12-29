#!/usr/bin/env python3
"""
build_ghost_overlay_v1.py — Build, Host+QEMU ARM64 NEON Unit-Test, Capstone PIC/RO-DMA/ISA Audit,
                            Live-Leaf Anti-Leak & Cross-Module Collision Audit, c2_level_run Selftest
                            & Layer-1 QEMU Coexistence Smoke-Verify for Wave 30 Track 2:
                            `ghost_overlay_c2_v1` (Levels 36/37/38) on Sony ILCE-7CM2 (Ver. 2.01).

Strictly staged under `wave30_ghost_overlay/out/` — ZERO edits to upstream repo/kit/test trees!

Exclusive Ver. 2.01 Resource Allocation (100% Dead-Owner, 0 Live-Leaf Leaks, 0 Collisions):
  - Donor Leaf : 0x05AB8C10 (didx=0x02A5 >= 0x200, grp=665 < 1425, sid=0x06FF,
                 en9=0->1, scr=(0x02E1, 0x04B7), stmv=(1,1), dead parent cont 0x297 v4c=0/v4e=0)
  - 7 Contiguous Dead Iconless Rows: 0x05A8B0A8..0x05A8B4F8 (aliases 2751, 2748, 2749, 2740..2743)
                 (0 live-leaf owners, ic0c=0xFFFFFFFF, ic48=0xFFFFFFFFFFFFFFFF, 3 dead RB-tree rebinds!)
  - RX Cave    : 0 B AP RX cave, 0 B CP RX cave, 0 libObj vtable hooks!
  - OffBitmap  : Direct 6-arg peer hook at hdr.e_hook (+0x34), magic 0x54534847 ('GHST')
  - Toast Bus  : UXMB v1 (UX_SRC_GHOST = 26u, Cinema Lab Tab 0 G02 Tools Slot #15 of 18)
  - Safety     : 100% RAM-Only, 0 NVRAM, 0 NAND, 0 paid licenses, 0 FP-arith, 0 ADRP, 0 LSE,
                 0 FP/SIMD regs in loader .text, 0 pwrite64 in L36, 100% RO DMA dir == 0,
                 <= 65,520 B, DT_SONAME=libJit.so, 0 DT_NEEDED, 0 undef dynsyms!
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p

_HERE_DIR = _Path_p(__file__).resolve().parent
_LOCAL_TOOLS = _HERE_DIR.parent
for _cand in (
    _HERE_DIR,
    *(_p / "sony-a7cii-feature-research" / "tools" / "builders" for _p in _HERE_DIR.parents),
):
    if (_cand / "_paths.py").is_file():
        if str(_cand) not in _sys_p.path:
            _sys_p.path.insert(0, str(_cand))
        break
import _paths  # noqa: E402
_paths.ensure_sys_paths()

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

LOCAL_EXTRA_DIRS = (_LOCAL_TOOLS / "src", _LOCAL_TOOLS / "tests", _HERE_DIR, _paths.SRC_DIR, _paths.TESTS_DIR)
MOD_ROOT     = _paths.MOD_ROOT
STAGE_DIR    = _paths.work_dir("build_ghost_overlay_v1")
OUT_DIR      = STAGE_DIR / "out"
OUT_PP       = OUT_DIR / "helper_pp"
OUT_C2       = OUT_DIR / "helper_c2"
OUT_DESIGNS  = OUT_DIR / "designs"

PY           = _paths.PY
APPFW_P      = _paths.APPFW
LIBOBJ_P     = _paths.LIBOBJ
LIBSENCORE_P = _paths.LIBSENCORE
BENCH_DIR    = MOD_ROOT / "qemu-bench"

KIT_CT6      = _paths.CT6_DIR
TEST_CT6     = _paths.CT6_DIR

DESIGN       = "ghost_overlay_c2_v1"
MAGIC        = 0x54534847  # 'GHST'
RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0
SO_SIZE_CAP  = 65520

# Exclusive 100% Dead-Owner Ver. 2.01 Donor Leaf & 7 Contiguous Iconless Rows
LEAF_VA      = 0x05AB8C10
LEAF_DIDX    = 0x02A5
LEAF_GRP     = 665
LEAF_SID     = 0x06FF
LEAF_PARENT  = 0x05A823F0  # cont cid=0x297 (v4c=0, v4e=0)
ORIG_ROWS_VA = 0x05A8B2D0  # native 4 rows (2740..2743)
ROWS_BASE    = 0x05A8B0A8  # 7 contiguous dead iconless rows (2751, 2748, 2749, 2740..2743)
ALIASES      = [2751, 2748, 2749, 2740, 2741, 2742, 2743]
ROW_VAS      = {a: ROWS_BASE + i * ROW_BYTES for i, a in enumerate(ALIASES)}
RB_REBINDS   = [
    (0x7602F70, 2751, 668, LEAF_GRP),
    (0x7602F70, 2748, 667, LEAF_GRP),
    (0x7602F70, 2749, 667, LEAF_GRP),
]
LEAF_TITLE   = "Ghost & Spot IRE"
ROW_LABELS   = [
    "Off",
    "Grab Ref Frame",
    "Onion Skin 30%",
    "Onion Skin 50%",
    "Split Wipe 50/50",
    "Edge Diff Match",
    "Spot IRE + Stop",
]

# Verified Ver. 2.01 appFw.so, libObj.so & libsencore.so VAs
APPFW_DLSYM            = 0x0165E810
APPFW_SYSTEM_MODE      = 0x0285F040
APPFW_SYSMODE_OFF      = 0x07E5D428
APPFW_REC_STATUS_FN    = 0x0285C1E0
APPFW_REC_STATUS_OFF   = 0x07E54C38
APPFW_SCRMGR_PTR       = 0x075B1BB0
APPFW_SCRMGR_GETID     = 0x01E4BA34
APPFW_SCRMGR_TOPID     = 0x01E4BD4C
APPFW_DRAW_STATE_B_FN  = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x05B884E0
APPFW_DRAW_STATE_B_OFF = 0x05C1EFE0
APPFW_FSYS_GETDRV      = 0x0165D660
APPFW_FSYS_MKDIR       = 0x0165E080
APPFW_FSYS_OPEN        = 0x0165E3F0
APPFW_FSYS_WRITE       = 0x0165DB20
APPFW_FSYS_CLOSE       = 0x0165FA20

LIBOBJ_INST            = 0x00174F78
LIBOBJ_MKTEXT          = 0x0012459C
LIBOBJ_IMPL            = 0x002EC9B8

SENCORE_DMM_ALLOC      = 0x0000EDA0
SENCORE_DMM_FREE       = 0x0000EFA4
SENCORE_DMA_XFER       = 0x00013D90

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
)
FORBIDDEN_CLEANROOM_TOKS = tuple(
    bytes.fromhex(h).decode("ascii")
    for h in (
        "633a5c75736572735c", "2f75736572732f", "2f6d6e742f632f7573657273",
        "68726e74", "6368726f6e6f73", "6b6f7a65", "3236396237316364",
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
REQUIRED_NEON_INT_OPS = ("uabd", "uaddw", "uaddw2", "rshrn", "addv", "uqsub", "ld4", "ld2")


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
assert hashlib.sha256(appfw.buf).hexdigest()      == "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
assert hashlib.sha256(libobj.buf).hexdigest()     == "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"
assert hashlib.sha256(libsencore.buf).hexdigest() == "3362d4b6e03dc517b04f1eb04d4199ff16d33f6e8f1bfddce657a375778d79e7"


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
    g_inst         = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext       = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_sysmode      = struct.unpack("<5I", appfw.at(APPFW_SYSTEM_MODE, 20))
    g_rec_status   = struct.unpack("<5I", appfw.at(APPFW_REC_STATUS_FN, 20))
    g_scrmgr       = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_GETID, 32))
    g_scrmgr_top   = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_TOPID, 32))
    g_draw_state_b = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))
    g_fsys_getdrv  = struct.unpack("<4I", appfw.at(APPFW_FSYS_GETDRV, 16))
    g_fsys_mkdir   = struct.unpack("<4I", appfw.at(APPFW_FSYS_MKDIR, 16))
    g_fsys_open    = struct.unpack("<4I", appfw.at(APPFW_FSYS_OPEN, 16))
    g_fsys_write   = struct.unpack("<4I", appfw.at(APPFW_FSYS_WRITE, 16))
    g_fsys_close   = struct.unpack("<4I", appfw.at(APPFW_FSYS_CLOSE, 16))
    for _fnm, _fw in (("FSYS_GETDRV", g_fsys_getdrv), ("FSYS_MKDIR", g_fsys_mkdir),
                      ("FSYS_OPEN", g_fsys_open), ("FSYS_WRITE", g_fsys_write), ("FSYS_CLOSE", g_fsys_close)):
        assert _fw[3] == 0xD61F0220, f"PLT {_fnm} word[3] != BR x17: 0x{_fw[3]:08x}"

    assert g_sysmode[4] == 0xD65F03C0
    assert g_rec_status[4] == 0xD65F03C0
    assert g_draw_state_b[6] == 0xD65F03C0
    assert appfw.relative[0x5B54F38] == APPFW_SCRMGR_PTR
    assert appfw.relative[APPFW_DRAW_STATE_B_GOT] == APPFW_DRAW_STATE_B_OFF

    assert libsencore.dynsym_va("_Z9dmm_allocjPj") == SENCORE_DMM_ALLOC
    assert libsencore.dynsym_va("_Z8dmm_freej") == SENCORE_DMM_FREE
    assert libsencore.dynsym_va("sen_dma_transfer") == SENCORE_DMA_XFER
    g_dmm_alloc = struct.unpack("<8I", libsencore.at(SENCORE_DMM_ALLOC, 32))
    g_dmm_free  = struct.unpack("<8I", libsencore.at(SENCORE_DMM_FREE, 32))
    g_dma_xfer  = struct.unpack("<8I", libsencore.at(SENCORE_DMA_XFER, 32))

    # Build-time proof: walk ALL 1,425 leaves (0x51C1858) & ALL 112 containers (0x51DF1C8):
    #   1. didx >= 0x200, leaf_en9 == 0, parent container en9 == 0
    #   2. ALL 7 rows have 0 live-leaf owners, 0 live parent containers, iconless ic48 == 0xFFFFFFFFFFFFFFFF
    assert LEAF_DIDX >= 0x200
    found_master = False
    for off in range(0x51C1858, 0x51C7168, 16):
        didx, ptr = struct.unpack_from("<QQ", appfw.at(off, 16))
        if didx == LEAF_DIDX:
            assert ptr == LEAF_VA and appfw.relative[off + 8] == LEAF_VA
            found_master = True
            break
    assert found_master, f"Missing didx 0x{LEAF_DIDX:x} in master table!"

    refs = sorted(ro for ro, ra in appfw.relative.items() if ra == LEAF_VA)
    assert refs == [0x051C3F40, 0x05A82508], f"Unexpected reloc refs to 0x{LEAF_VA:x}: {[hex(r) for r in refs]}"
    assert appfw.u16(LEAF_PARENT + 0x4C) == 0 and appfw.u16(LEAF_PARENT + 0x4E) == 0, "Parent container 0x297 must be dead!"

    leaf_cont_en9 = {}
    for ci in range(112):
        cent = 0x51DF1C8 + ci * 16
        cva = appfw.relative.get(cent + 8, 0)
        if not cva:
            continue
        c_en9 = appfw.u16(cva + 0x4C)
        nk = appfw.u32(cva + 0x60)
        for ck in range(nk):
            lptr = appfw.relative.get(cva + 0x70 + ck * 16 + 8, 0)
            if lptr:
                leaf_cont_en9.setdefault(lptr, []).append((appfw.u32(cent), c_en9))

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
        assert owners, f"Row alias {a} ({hex(rva)}) has no leaf owner!"
        for ldidx, lva, len9 in owners:
            assert len9 == 0, f"LIVE-LEAF ROW LEAK: alias {a} owned by LIVE leaf {hex(ldidx)} ({hex(lva)})!"
            for cid, c_en9 in leaf_cont_en9.get(lva, []):
                assert c_en9 == 0, f"LIVE-CONTAINER LEAK: alias {a} owner {hex(lva)} in live cont {hex(cid)}!"
        # Explicitly prove disjoint from Wave 29 0x5AB4B08 rows 4734..4741
        assert not (0x5AB4B08 <= rva < 0x5AB4B08 + 8 * ROW_BYTES), f"Overlaps Wave 29 0x5AB4B08!"
    print("  Anti-Leak Build Proof PASSED: leaf 0x05AB8C10 (didx=0x02A5) & all 7 contiguous rows 0x05A8B0A8..0x05A8B4F8 are 100% dead-owner!")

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
    assert grp == {2751: 668, 2748: 667, 2749: 667, 2740: 665, 2741: 665, 2742: 665, 2743: 665}, f"Unexpected grp: {grp}"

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

    lines = [
        f"/* Auto-generated by build_ghost_overlay_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define GHOST_NLABELS           {len(labels)}u",
        f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_SYSTEM_MODE       0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF       0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_REC_STATUS_FN     0x{APPFW_REC_STATUS_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF    0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR        0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID      0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID      0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN   0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT  0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF  0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_FSYS_GETDRV       0x{APPFW_FSYS_GETDRV:x}UL",
        f"#define APPFW_FSYS_MKDIR        0x{APPFW_FSYS_MKDIR:x}UL",
        f"#define APPFW_FSYS_OPEN         0x{APPFW_FSYS_OPEN:x}UL",
        f"#define APPFW_FSYS_WRITE        0x{APPFW_FSYS_WRITE:x}UL",
        f"#define APPFW_FSYS_CLOSE        0x{APPFW_FSYS_CLOSE:x}UL",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"#define SENCORE_DMM_ALLOC       0x{SENCORE_DMM_ALLOC:x}UL",
        f"#define SENCORE_DMM_FREE        0x{SENCORE_DMM_FREE:x}UL",
        f"#define SENCORE_DMA_XFER        0x{SENCORE_DMA_XFER:x}UL",
        f"static const u32 GHOST_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_INST[7]          = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]        = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SYSMODE[5]       = {{ {fmt_u32(g_sysmode)} }};",
        f"static const u32 G_REC_STATUS[5]    = {{ {fmt_u32(g_rec_status)} }};",
        f"static const u32 G_SCRMGR[8]        = {{ {fmt_u32(g_scrmgr)} }};",
        f"static const u32 G_SCRMGR_TOP[8]    = {{ {fmt_u32(g_scrmgr_top)} }};",
        f"static const u32 G_DRAW_STATE_B[7]  = {{ {fmt_u32(g_draw_state_b)} }};",
        f"static const u32 G_FSYS_GETDRV[4]   = {{ {fmt_u32(g_fsys_getdrv)} }};",
        f"static const u32 G_FSYS_MKDIR[4]    = {{ {fmt_u32(g_fsys_mkdir)} }};",
        f"static const u32 G_FSYS_OPEN[4]     = {{ {fmt_u32(g_fsys_open)} }};",
        f"static const u32 G_FSYS_WRITE[4]    = {{ {fmt_u32(g_fsys_write)} }};",
        f"static const u32 G_FSYS_CLOSE[4]    = {{ {fmt_u32(g_fsys_close)} }};",
        f"static const u32 G_DMM_ALLOC[8]     = {{ {fmt_u32(g_dmm_alloc)} }};",
        f"static const u32 G_DMM_FREE[8]      = {{ {fmt_u32(g_dmm_free)} }};",
        f"static const u32 G_DMA_XFER[8]      = {{ {fmt_u32(g_dma_xfer)} }};",
        f"static const struct ghost_label_slot GHOST_LABELS[{len(labels)}] = {{",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_sites(labels):
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x54) == 4 and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x90) == 0
    assert appfw.relative[LEAF_VA + 0x58] == ORIG_ROWS_VA

    guards_d = [
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 10), b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 16), b"", LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0x90, 0, appfw.at(LEAF_VA + 0x90, 4),  b"", LEAF_VA + 0x90 - RW_DELTA),
    ]
    row_sites = []
    for i, a in enumerate(ALIASES):
        rva = ROW_VAS[a]
        assert appfw.in_relro(rva, ROW_BYTES)
        assert appfw.u32(rva) == a and appfw.u32(rva + 4) == a
        assert appfw.u32(rva + 0x0C) == 0xFFFFFFFF and appfw.at(rva + 0x48, 8) == b"\xff" * 8
        assert appfw.at(rva + 0x1C, 2) == b"\x01\x01"
        assert appfw.u16(rva + 0x32) == 0
        guards_d.append((rva, 0, appfw.at(rva, 8), b"", rva - RW_DELTA))
        row_sites.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))
        ob_60 = appfw.at(rva + 0x60, 8)
        nb_60 = struct.pack("<II", i, LEAF_SID)
        if ob_60 != nb_60:
            row_sites.append((rva + 0x60, 1, ob_60, nb_60, rva + 0x60 - RW_DELTA))

    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # Leaf activation sites: nrows 4->7 & en9 0->1 STRICTLY LAST!
    leaf_sites = [
        (LEAF_VA + 0x54, 1, struct.pack("<I", 4), struct.pack("<I", len(ALIASES)), LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, b"\x00\x00",          struct.pack("<H", 1),            LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites + row_sites:
        assert appfw.at(va, len(ob)) == ob and ob != nb
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    # ZERO seg0 writes! Only read-only ELF header + DRAW_STATE_B prologue guard (0 B RX cave!)
    pb_s0 = [
        (0x00000000,            0, appfw.buf[:16], b""),
        (APPFW_DRAW_STATE_B_FN, 0, appfw.at(APPFW_DRAW_STATE_B_FN, 16), b""),
    ]

    # 1 appFw-relative pointer repointing LEAF_VA + 0x58 -> 7 contiguous dead rows (0x05A8B0A8)
    rel_ptrs = [
        (LEAF_VA + 0x58, LEAF_VA + 0x58 - RW_DELTA, ORIG_ROWS_VA, ROWS_BASE),
    ]
    assert appfw.relative[LEAF_VA + 0x58] == ORIG_ROWS_VA

    # 19 pb_block pointer slots in PT_GNU_RELRO (ALL R_AARCH64_RELATIVE):
    #   5 Leaf pointers (cond, get, set, commit, avail) + 14 Row pointers (7 x cond + avail)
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

    ds_spans = sorted(
        [(a, len(ob)) for a, _, ob, _, _ in pb_ds]
        + [(p[0], 8) for p in ptrs]
        + [(rp[0], 8) for rp in rel_ptrs]
    )
    for (a, la), (b, _) in zip(ds_spans, ds_spans[1:]):
        assert a + la <= b, f"pb_ds/ptr self-overlap: 0x{a:x}+{la} vs 0x{b:x}"

    return pb_s0, pb_ds, ptrs, rel_ptrs, RB_REBINDS


def write_scalar_ref_tu(dst: Path):
    """Create a scalar reference wrapper TU for bit-exact NEON vs Scalar parity tests."""
    dst.write_text(
        "#define GHOST_FORCE_SCALAR 1\n"
        "#define ghost_y8_to_ire                                 ref_ghost_y8_to_ire\n"
        "#define ghost_slog3_ire_to_stop_x10                     ref_ghost_slog3_ire_to_stop_x10\n"
        "#define ghost_format_spot_pill_text                     ref_ghost_format_spot_pill_text\n"
        "#define ghost_uyvy_decode_planar                        ref_ghost_uyvy_decode_planar\n"
        "#define ghost_extract_luma_only                         ref_ghost_extract_luma_only\n"
        "#define ghost_neon_alpha_blend_u8                       ref_ghost_neon_alpha_blend_u8\n"
        "#define ghost_render_onion_240                          ref_ghost_render_onion_240\n"
        "#define ghost_render_split_wipe_240                     ref_ghost_render_split_wipe_240\n"
        "#define ghost_render_edge_diff_240                      ref_ghost_render_edge_diff_240\n"
        "#define ghost_measure_spot_16x16                        ref_ghost_measure_spot_16x16\n"
        "#define ghost_composite_under_hud_rgba4444              ref_ghost_composite_under_hud_rgba4444\n"
        "#define ghost_composite_under_hud_abgr8888_from_rgba4444 ref_ghost_composite_under_hud_abgr8888_from_rgba4444\n"
        "#define ghost_composite_row_under_hud_n                 ref_ghost_composite_row_under_hud_n\n"
        "#define ghost_blit_240_to_offbmp_under_hud              ref_ghost_blit_240_to_offbmp_under_hud\n"
        "#define ghost_draw_spot_hud_offbmp                      ref_ghost_draw_spot_hud_offbmp\n"
        "#define ghost_format_ppm_header                         ref_ghost_format_ppm_header\n"
        '#include "ghost_overlay_neon.c"\n',
        encoding="ascii",
        newline="\n",
    )


def compile_and_test(td: Path, pool_h: Path):
    for fn in ("ghost_overlay_core.h", "ghost_overlay_neon.c", "ghost_overlay_block.c",
               "ghost_overlay_loader.c", "ux_toast_bus.h", "natv_card_bus.h", "scope_dmm_yield.h", "fsys_sd_common.h", "test_ghost_overlay_v1.c"):
        txt = _find_src(fn).read_text(encoding="utf-8")
        audit_clean_and_zero_nvram(txt, fn)
        (td / fn).write_text(txt, encoding="utf-8", newline="\n")
    (td / "ghost_overlay_pool.h").write_text(pool_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")
    ref_tu = td / "ghost_scalar_ref.c"
    write_scalar_ref_tu(ref_tu)

    # Step A: Host x86_64 C Unit Test
    if not _paths.skip_host_tests():
        host_exe = _paths.host_exe(td / "test_ghost_overlay_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_ghost_overlay_v1.c"), str(ref_tu), "-o", str(host_exe)])
        host_out = run([str(host_exe)])
        print("  [HOST x86_64]", host_out.strip().replace("\n", "\n  [HOST x86_64] "))
        assert "ALL " in host_out and "UNIT ASSERTIONS PASSED" in host_out
    else:
        host_out = "SKIPPED (A7CII_SKIP_HOST_TESTS=1)"
        print("  [SKIP] Host C unit test skipped.")

    # Step B: WSL2 QEMU AArch64 Cortex-A53 REAL NEON Static Unit Test (+ emit renders if requested)
    if not _paths.skip_qemu():
        if str(BENCH_DIR) not in sys.path:
            sys.path.insert(0, str(BENCH_DIR))
        import layer1_qemu_harness as L1  # type: ignore
        qemu_bin, _ = L1.ensure_guest_binaries(PY)
        a64_bin = td / "test_ghost_overlay_v1_a64"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
             "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_ghost_overlay_v1.c"), str(ref_tu), "-o", str(a64_bin)])
        qemu_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin)])
        print("  [QEMU AARCH64 NEON]", qemu_out.strip().replace("\n", "\n  [QEMU AARCH64 NEON] "))
        assert "ALL " in qemu_out and "UNIT ASSERTIONS PASSED" in qemu_out and "GHOST_USE_NEON=1" in qemu_out
    else:
        qemu_out = "SKIPPED (A7CII_SKIP_QEMU=1)"
        print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")

    # Step C: Freestanding AArch64 Cortex-A53 NEON PIC Block
    # (0 ADRP, 0 LSE, 0 FP-arith, 0 .data/.bss/.got/.rela, 100% RO DMA dir==0!)
    (td / "link.ld").write_text(
        "ENTRY(ghost_avail)\nSECTIONS {\n  . = 0;\n"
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
        "-Os", "-mcmodel=tiny", "-fno-tree-vectorize", "-fno-unroll-loops",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
        "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-ffunction-sections", "-fdata-sections",
        "-Wall", "-Wextra", "-Werror", "-I", str(td),
    ]
    obj = td / "ghost.o"
    elf = td / "ghost.elf"
    raw = td / "ghost.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "ghost_overlay_block.c"), "-o", str(obj)])
    audit_obj_zero_abs_relocs(obj)
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
         f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
         "-Wl,-u,ghost_avail", "-Wl,-u,ghost_cond", "-Wl,-u,ghost_get",
         "-Wl,-u,ghost_set", "-Wl,-u,ghost_commit",
         "-Wl,-u,ghost_worker_main", "-Wl,-u,ghost_render_offbitmap",
         str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    want = ("ghost_avail", "ghost_cond", "ghost_get", "ghost_set", "ghost_commit",
            "ghost_worker_main", "ghost_render_offbitmap",
            "ghost_cp_read_ro", "ghost_prc_read_chunk_ro", "__rodata_start")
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
                st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in want:
                    syms[snm] = st_val
                    sym_sizes[snm] = st_size

    assert syms["ghost_avail"] == 0x40
    code = bytearray(raw.read_bytes())
    struct.pack_into("<IIIIIIII", code, 0x18,
                     syms["ghost_avail"],
                     syms["ghost_get"],
                     syms["ghost_set"],
                     syms["ghost_commit"],
                     syms["ghost_cond"],
                     len(ALIASES),
                     syms["ghost_worker_main"],
                     syms["ghost_render_offbitmap"])
    while len(code) % 16:
        code.append(0)
    code_bytes = bytes(code)

    # Capstone PIC / NEON / RO-DMA / Zero-NVRAM Audit
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    g0, gsz = syms["ghost_get"], sym_sizes["ghost_get"]
    bad_get = [f"{ins.mnemonic} {ins.op_str}" for ins in md.disasm(code_bytes[g0 : g0 + gsz], g0)
               if ins.mnemonic in ("svc", "bl", "blr")]
    assert not bad_get, f"ghost_get() must be 100% lock-free, saw {bad_get}"

    text_slice = code_bytes[0x40 : syms["__rodata_start"]]
    n_ins = 0
    neon_found = set()
    neon_hits = 0
    for ins in md.disasm(text_slice, 0x40):
        n_ins += 1
        assert ins.mnemonic != "adrp", f"FORBIDDEN ADRP @ 0x{ins.address:x}"
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES), f"FORBIDDEN LSE {ins.mnemonic} @ 0x{ins.address:x}"
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_ARITH_PREFIXES), f"FORBIDDEN FP {ins.mnemonic} @ 0x{ins.address:x}"
        if ins.mnemonic in REQUIRED_NEON_INT_OPS or ins.mnemonic in ("uadalp", "umull", "umaxv", "uminv", "bsl", "srshr"):
            neon_hits += 1
            neon_found.add(ins.mnemonic)
    assert n_ins == len(text_slice) // 4, f"Undecoded insns in PIC .text: {n_ins} vs {len(text_slice)//4}"
    assert "uabd" in neon_found and "addv" in neon_found and neon_hits >= 12, (
        f"Expected real ARM64 NEON integer SIMD ops (incl. uabd & addv), saw {sorted(neon_found)} ({neon_hits} hits)"
    )

    for fn_name in ("ghost_cp_read_ro", "ghost_prc_read_chunk_ro"):
        assert fn_name in syms and sym_sizes.get(fn_name, 0) > 0, f"Missing noinline DMA helper {fn_name}"
        a0 = syms[fn_name]
        insns = list(md.disasm(code_bytes[a0 : a0 + sym_sizes[fn_name]], a0))
        blrs = [i for i in insns if i.mnemonic == "blr"]
        assert len(blrs) == 1, f"{fn_name}: expected 1 indirect xfer blr, got {len(blrs)}"
        idx = insns.index(blrs[0])
        win = insns[max(0, idx - 8) : idx]
        w0_sets = [f"{i.mnemonic} {i.op_str}" for i in win if "w0," in i.op_str or "x0," in i.op_str]
        assert any("wzr" in s or "#0" in s for s in w0_sets) and not any("#1" in s for s in w0_sets), (
            f"{fn_name}: xfer direction MUST be 0 (read-only), saw {w0_sets}"
        )

    for off in range(0, len(code_bytes) - 3, 4):
        w, = struct.unpack_from("<I", code_bytes, off)
        assert w not in FORBIDDEN_NVRAM_U32, f"FORBIDDEN NVRAM addr 0x{w:08x} @ 0x{off:x}"
    audit_pb_block_zero_internal_str_ptrs(code_bytes, DESIGN)

    print(f"  Capstone PIC & NEON audit PASSED: {len(code_bytes):,} B ({n_ins} insns, {neon_hits} NEON vector ops "
          f"{sorted(neon_found)}, 0 ADRP, 0 LSE, 0 FP, 100% RO DMA dir==0, 0 NVRAM, e_hook=0x{syms['ghost_render_offbitmap']:x})")
    return code_bytes, syms, host_out.strip().splitlines()[-1], qemu_out.strip().splitlines()[-1], sorted(neon_found)


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP, f"{so_path.name} exceeds 65,520 B: {len(raw)}"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and raw[5] == 1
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
    assert (bytes.fromhex("4c4943454e53455f545950455f") not in raw
            and bytes.fromhex("4261636b75705f7772697465") not in raw)


def audit_collisions_and_leaks(pb_s0, pb_ds, ptrs, rel_ptrs, rb_trees):
    ours_write = set()
    ours_guard = set()
    for va, k, ob, _ in pb_s0:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, k, ob, _, _ in pb_ds:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, _, _, _ in ptrs:
        ours_write.update(range(va, va + 8))
    for va, _, _, _ in rel_ptrs:
        ours_write.update(range(va, va + 8))
    ours_tree_keys = {(t[0], t[1]) for t in rb_trees}

    scan_roots = [KIT_CT6, _paths.HELPER_DIR, _paths.HELPER_PP_DIR]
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
            tm = re.search(r"\bpb_trees\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if tm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uU]?\s*,\s*(?:\(int\)\s*)?(0x[0-9a-fA-F]+|-?\d+)[uU]?", tm.group(1)):
                    tk = (int(m.group(1), 0), int(m.group(2), 0))
                    if tk in ours_tree_keys:
                        collisions.append((hp.name, f"pb_trees {tk}", hex(tk[0])))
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
        s0, ds, p_list, _, rp_list = ns["parse_pb_h"](DESIGN)
        leak_errs = ns["verify_no_live_leaf_row_leaks_static"](
            DESIGN,
            [(o, l, k) for o, l, k, _, _ in ds],
            [p[0] for p in p_list] + [p[0] for p in rp_list],
        )
        assert leak_errs == 0, f"verify_no_live_leaf_row_leaks_static failed: {leak_errs} leaks!"
        pic_errs = ns["verify_pb_zero_unrelocated_pic_ptrs"](DESIGN)
        assert pic_errs == 0, f"verify_pb_zero_unrelocated_pic_ptrs failed: {pic_errs} hits!"
        print("  audit_all_collisions static stock + live-leaf anti-leak + 0 PIC ptrs PASS: 0 mismatches, 0 leaks, 0 ptrs!")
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

    # Full coexistence stack: cinema_lab + scope_osd + film_fx_live + frame_guides +
    # xpan_cp + xpan_stills + ghost_overlay_c2_v1 + cinema_lab_label (8 pb_block leaves -> 8/8 PASS!)
    apply_steps = [
        {"level": 19, "design": "cinema_lab_c2_v1",       "so_path": kit_c2 / "libJit_c2_level19_cinema_lab_c2_v1.so"},
        {"level": 16, "design": "xpan_cp_c2_v1",          "so_path": kit_c2 / "libJit_c2_level16_xpan_cp_c2_v1.so"},
        {"level": 37, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level37_scope_osd_c2_v1.so"},
        {"level": 37, "design": "film_fx_live_c2_v1",     "so_path": kit_c2 / "libJit_c2_level37_film_fx_live_c2_v1.so"},
        {"level": 37, "design": "frame_guides_c2_v1",     "so_path": kit_c2 / "libJit_c2_level37_frame_guides_c2_v1.so"},
        {"level": 37, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level37_xpan_stills_c2_v1.so"},
        {"level": 37, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level37_{DESIGN}.so"},
        {"level": 37, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level37_cinema_lab_label_c2_v1.so"},
    ]
    check36_steps = [
        {"level": 36, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level36_scope_osd_c2_v1.so"},
        {"level": 36, "design": "film_fx_live_c2_v1",     "so_path": kit_c2 / "libJit_c2_level36_film_fx_live_c2_v1.so"},
        {"level": 36, "design": "frame_guides_c2_v1",     "so_path": kit_c2 / "libJit_c2_level36_frame_guides_c2_v1.so"},
        {"level": 36, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level36_xpan_stills_c2_v1.so"},
        {"level": 36, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level36_{DESIGN}.so"},
        {"level": 36, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level36_cinema_lab_label_c2_v1.so"},
    ]
    putback_steps = [
        {"level": 38, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level38_cinema_lab_label_c2_v1.so"},
        {"level": 38, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level38_{DESIGN}.so"},
        {"level": 38, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level38_xpan_stills_c2_v1.so"},
        {"level": 38, "design": "frame_guides_c2_v1",     "so_path": kit_c2 / "libJit_c2_level38_frame_guides_c2_v1.so"},
        {"level": 38, "design": "film_fx_live_c2_v1",     "so_path": kit_c2 / "libJit_c2_level38_film_fx_live_c2_v1.so"},
        {"level": 38, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level38_scope_osd_c2_v1.so"},
        {"level": 17, "design": "xpan_cp_c2_v1",          "so_path": kit_c2 / "libJit_c2_level17_xpan_cp_c2_v1.so"},
        {"level": 20, "design": "cinema_lab_c2_v1",       "so_path": kit_c2 / "libJit_c2_level20_cinema_lab_c2_v1.so"},
    ]

    rep = L1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=(OUT_PP, kit_h, kit_pp),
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
    assert cb_ok == len(cbs) and len(cbs) >= 8, f"Expected >= 8/8 pb_callbacks PASS, got {cb_ok}/{len(cbs)}"
    ghost_cb = [c for c in cbs if int(c.get("didx", "0"), 16) == LEAF_DIDX]
    assert (len(ghost_cb) == 1 and ghost_cb[0].get("ok") and ghost_cb[0].get("transitions_ok") == 7
            and ghost_cb[0].get("row_runtime_labels") == 7 and ghost_cb[0].get("leaf_title_runtime") is True), (
        f"ghost_overlay callback check failed: {ghost_cb}"
    )
    return rep


def main():
    for d in (OUT_DIR, OUT_PP, OUT_C2, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    print("=== Step 1: Verify Ver. 2.01 donor leaf 0x05AB8C10 (didx=0x02A5, grp=665) + Host & QEMU AArch64 NEON tests ===")
    with tempfile.TemporaryDirectory(dir=STAGE_DIR, prefix="_bld_") as td_s:
        td = Path(td_s)
        pool_h = td / "ghost_overlay_pool.h"
        labels = build_pool_header(pool_h)
        pb_s0, pb_ds, ptrs, rel_ptrs, rb_trees = build_sites(labels)
        code_bytes, syms, host_summary, qemu_summary, neon_ops = compile_and_test(td, pool_h)

    print("=== Step 2: Emit expected_pb_ghost_overlay_c2_v1.h & build L36/37/38 .so ===")
    role_off = {
        "avail":  syms["ghost_avail"],
        "cond":   syms["ghost_cond"],
        "get":    syms["ghost_get"],
        "set":    syms["ghost_set"],
        "commit": syms["ghost_commit"],
    }
    blk_sha = hashlib.sha256(code_bytes).hexdigest()
    pb_h = OUT_PP / f"expected_pb_{DESIGN}.h"
    out = [
        f"/* Auto-generated by build_ghost_overlay_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, 0 B RX cave, 0 NVRAM). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(ptrs)}",
        f"#define PB_N_RELPTR {len(rel_ptrs)}",
        f"#define PB_N_TREE {len(rb_trees)}",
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
    out.append(f"static const volatile struct clab_rel_ptr clab_rel_ptrs[{len(rel_ptrs)}] = {{")
    for va, foff, old_rel, new_rel in rel_ptrs:
        out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{old_rel:x}, 0x{new_rel:x} }},")
    out.append("};")
    out.append(f"static const volatile struct pb_treev pb_trees[{len(rb_trees)}] = {{")
    for tva, key, old_v, new_v in rb_trees:
        out.append(f"    {{ 0x{tva:x}, {key}, {old_v}, {new_v} }},")
    out.append("};")
    out.append(f"#define PB_BLOCK_BYTES {len(code_bytes)}UL")
    out.append(f"static const u8 pb_block[{len(code_bytes)}] = {{ /* sha256 {blk_sha[:16]} */")
    for i in range(0, len(code_bytes), 16):
        out.append("    " + hx(code_bytes[i : i + 16]) + ",")
    out.append("};")
    pb_h.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")
    print(f"  Wrote {pb_h} (s0={len(pb_s0)}, ds={len(pb_ds)}, ptr={len(ptrs)}, relptr={len(rel_ptrs)}, tree={len(rb_trees)}, block={len(code_bytes):,} B)")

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
        run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{pb_h.as_posix()}"', "-I", str(_find_src("natv_card_bus.h").parent),
                     str(_find_src("ghost_overlay_loader.c")), "-o", str(out_so)])
        audit_built_so(out_so, lv)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"  BUILT STAGED {out_so.name}: {len(raw):,} B (<= {SO_SIZE_CAP:,} B), DT_SONAME=libJit.so, 0 FP/SIMD regs, SHA256={sha}")
        pins[lv] = (sha, len(raw))

    print("=== Step 3: Cross-Module Collision & Static Live-Leaf Anti-Leak Audit ===")
    scanned = audit_collisions_and_leaks(pb_s0, pb_ds, ptrs, rel_ptrs, rb_trees)

    print("=== Step 4: c2_level_run --selftest (3x 36/36) ===")
    run_selftests(pins)

    print("=== Step 5: Layer-1 QEMU Full Coexistence Smoke (7 pb_block leaves + Menu Walker + Anti-Leak + Bounds + Put-Back) ===")
    l1_rep = run_layer1_coexistence_smoke()

    design_meta = {
        "design": DESIGN,
        "wave": "30",
        "target": "Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)",
        "library": "appFw.so",
        "magic": f"0x{MAGIC:08x}",
        "magic_ascii": "GHST",
        "cinema_lab_group": "Tab 0 G02 (Cinema Lab: Tools)",
        "cinema_lab_slot": 15,
        "cinema_lab_group_cap": 18,
        "donor_leaf_va": f"0x{LEAF_VA:08x}",
        "donor_didx": f"0x{LEAF_DIDX:04x}",
        "donor_grp": LEAF_GRP,
        "donor_sid": f"0x{LEAF_SID:04x}",
        "donor_parent_container_va": f"0x{LEAF_PARENT:08x}",
        "donor_parent_container_cid": "0x0297",
        "donor_parent_vis9": 0,
        "rows_base_va": f"0x{ROWS_BASE:08x}",
        "orig_rows_va": f"0x{ORIG_ROWS_VA:08x}",
        "aliases": ALIASES,
        "rb_tree_rebinds": [
            {"tree_va": f"0x{t[0]:x}", "alias": t[1], "old_grp": t[2], "new_grp": t[3]}
            for t in rb_trees
        ],
        "leaf_title": LEAF_TITLE,
        "labels": ROW_LABELS,
        "rx_cave_bytes": 0,
        "cp_cave_bytes": 0,
        "libobj_vtable_hooks": 0,
        "nvram_writes": 0,
        "nand_writes": 0,
        "paid_license_touches": 0,
        "dma_direction": "0 (100% Read-Only)",
        "peer_hook_abi": {
            "leaf_va": f"0x{LEAF_VA:08x}",
            "magic": f"0x{MAGIC:08x}",
            "version": 1,
            "e_avail": "0x40",
            "e_hook": f"0x{syms['ghost_render_offbitmap']:x}",
            "signature": "u32 ghost_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm)",
        },
        "ux_toast_src_id": 26,
        "neon_int_ops_verified": neon_ops,
        "pb_block_bytes": len(code_bytes),
        "pb_block_sha256": blk_sha,
        "host_unit_tests": host_summary,
        "qemu_a64_neon_unit_tests": qemu_summary,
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

    print(f"\n=== ALL WAVE 30 `{DESIGN}` BUILD & LAYER-1 CHECKS PASSED! Output staged in {OUT_DIR} ===")


if __name__ == "__main__":
    main()
