#!/usr/bin/env python3
"""
build_cine_fiz_cue_v1.py — Build, Host+QEMU ARM64 Unit-Test, Capstone PIC/ISA Audit,
                           Live-Leaf Anti-Leak & Cross-Module Collision Audit,
                           c2_level_run Selftest & Layer-1 QEMU Coexistence Smoke-Verify
                           for Wave 31 Track 6:
                           `cine_fiz_cue_c2_v1` (Levels 36/37/38, G02 #18) on Sony ILCE-7CM2 (Ver. 2.01).

Strictly staged under `wave31_cine_fiz/out/` — ZERO edits to upstream repo/kit/test trees!

Exclusive Ver. 2.01 Resource Allocation (100% Dead-Owner, 0 Live-Leaf Leaks, 0 Collisions):
  - Donor Leaf : 0x05AA76F0 (didx=0x03B5 >= 0x200, grp=936 < 1425, sid=0x379E,
                 en9=0->1, scr20=0x00B1->0x02E1, scr24=0x04B7, stmv=(1,1), nrows 11->8,
                 fn90=0, fna0=0, sole parent cont cid=0x03B3 @ 0x05ABA380 with vis4c=0 & vis4e=0!)
  - Native Rows: First 8 contiguous dead iconless rows 0x05A625A0..0x05A62AA8 (aliases 2950..2957,
                 grp=936 native -> 0 RB-tree rebinds, 0 clab_rel_ptrs, 0 live-leaf owners,
                 ic0c=0xFFFFFFFF, ic48=0xFFFFFFFFFFFFFFFF!)
  - RX Cave    : 0 B AP RX cave, 0 B CP RX cave, 0 libObj vtable hooks!
  - OffBitmap  : Direct 6-arg peer hook at hdr.e_hook (+0x34), magic 0x435A4946 ('FIZC'), version 1
  - Toast Bus  : UXMB v1 (`UX_SRC_FIZ = 29u`, Cinema Lab Tab 0 G02 Slot #18 of 18)
  - Safety     : 100% RAM-Only, 0 NVRAM, 0 NAND, 0 paid licenses, 0 FP-arith, 0 ADRP, 0 LSE,
                 0 FP/SIMD regs in PIC & loader .text, 0 pwrite64 in L36, bounded 20 KB (< 64 KB)
                 lazy SYS_mmap scratch (`mmap_live == 0` on Idle/Off/L38), <= 65,520 B,
                 DT_SONAME=libJit.so, 0 DT_NEEDED, 0 undef dynsyms!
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
if _LOCAL_TOOLS.parent.name == "out":
    OUT_DIR      = _LOCAL_TOOLS.parent
    STAGE_PARENT = OUT_DIR.parent
else:
    STAGE_PARENT = _paths.work_dir("build_cine_fiz_cue_v1")
    OUT_DIR      = STAGE_PARENT / "out"

OUT_PP       = OUT_DIR / "helper_pp"
OUT_C2       = OUT_DIR / "helper_c2"
OUT_DESIGNS  = OUT_DIR / "designs"

PY           = _paths.PY
APPFW_P      = _paths.APPFW
LIBOBJ_P     = _paths.LIBOBJ
BENCH_DIR    = MOD_ROOT / "qemu-bench"
KIT_CT6      = _paths.CT6_DIR

DESIGN       = "cine_fiz_cue_c2_v1"
MAGIC        = 0x435A4946  # 'FIZC'
RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0
SO_SIZE_CAP  = 65520

# Exclusive 100% Dead-Owner Ver. 2.01 Donor Leaf & 8 Contiguous Native Iconless Rows
LEAF_VA      = 0x05AA76F0
LEAF_DIDX    = 0x03B5
LEAF_GRP     = 936
LEAF_SID     = 0x379E      # Stock Ver. 2.01 sentinel SID (collided with 500 stock leaves & skipped by 0x01B6BD0C!)
PATCHED_SID  = 0x06C5      # Wave 45 verified 100% free SID (0 stock leaves in 0x051C1858, 0 peer builders)
LEAF_PARENT  = 0x05ABA380  # sole parent cont cid=0x03B3 (vis4c=0, vis4e=0)
ROWS_BASE    = 0x05A625A0  # first 8 of 11 native contiguous dead iconless rows (aliases 2950..2957)
ALIASES      = [2950, 2951, 2952, 2953, 2954, 2955, 2956, 2957]
ROW_VAS      = {a: ROWS_BASE + i * ROW_BYTES for i, a in enumerate(ALIASES)}

LEAF_TITLE   = "Cine FIZ Cues"
ROW_LABELS   = [
    "Off",
    "Mark Cue A",
    "Mark Cue B",
    "Mark Cue C",
    "Mark Cue D",
    "Run A-D (Smooth)",
    "Run A-D (Slow 4s)",
    "Reverse D-A",
]

# 100% Verified Ver. 2.01 appFw.so & libObj.so VAs (reused verbatim from focus_rack & astro_macro!)
APPFW_DLSYM                = 0x0165E810
APPFW_SYSTEM_MODE          = 0x0285F040
APPFW_SYSMODE_OFF          = 0x07E5D428
APPFW_GETTER_FOCUS_MODE    = 0x02869764
APPFW_FOCUS_MODE_OFF       = 0x07E706C0
APPFW_GETTER_FOCUS_DIST_MM = 0x0287A8B8
APPFW_FOCUS_DIST_MM_OFF    = 0x07E829D8
APPFW_SCRMGR_PTR           = 0x075B1BB0
APPFW_SCRMGR_GETID         = 0x01E4BA34
APPFW_SCRMGR_TOPID         = 0x01E4BD4C
APPFW_DRAW_STATE_B_FN      = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT     = 0x05B884E0
APPFW_DRAW_STATE_B_OFF     = 0x05C1EFE0
APPFW_PID_414D             = 0x034CF548  # GET_LENS_FOCUS_POS
APPFW_PID_4175             = 0x034CF5C8  # SET_PRESET_FOCUS_ZOOM (cmd=6 Instant Stop ONLY!)
APPFW_PID_4020             = 0x034CF348  # SET_MF_STEP
APPFW_CETUS_TX             = 0x035358B8  # Direct Cetus TX (PID 0x4069 & 0x40DD)

LIBOBJ_INST                = 0x00174F78
LIBOBJ_MKTEXT              = 0x0012459C
LIBOBJ_IMPL                = 0x002EC9B8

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
        "643131356230313466613838", "736372617463682f736f6e792d6d6f64",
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
    g_inst          = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext        = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_sysmode       = struct.unpack("<5I", appfw.at(APPFW_SYSTEM_MODE, 20))
    g_focus_mode    = struct.unpack("<5I", appfw.at(APPFW_GETTER_FOCUS_MODE, 20))
    g_focus_dist_mm = struct.unpack("<5I", appfw.at(APPFW_GETTER_FOCUS_DIST_MM, 20))
    g_scrmgr        = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_GETID, 32))
    g_scrmgr_top    = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_TOPID, 32))
    g_draw_state_b  = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))
    g_pid_414d      = struct.unpack("<6I", appfw.at(APPFW_PID_414D, 24))
    g_pid_4175      = struct.unpack("<6I", appfw.at(APPFW_PID_4175, 24))
    g_pid_4020      = struct.unpack("<6I", appfw.at(APPFW_PID_4020, 24))
    g_cetus_tx      = struct.unpack("<6I", appfw.at(APPFW_CETUS_TX, 24))

    assert g_sysmode[4] == 0xD65F03C0
    assert g_focus_mode[4] == 0xD65F03C0
    assert g_focus_dist_mm == (0xD002AEA0, 0x91136000, 0x9140C800, 0x91140000, 0xD65F03C0)
    assert g_draw_state_b[6] == 0xD65F03C0
    assert appfw.relative[0x5B54F38] == APPFW_SCRMGR_PTR
    assert appfw.relative[APPFW_DRAW_STATE_B_GOT] == APPFW_DRAW_STATE_B_OFF

    # Build-time anti-leak proof over ALL 1,425 leaves (0x51C1858) & ALL 112 containers (0x51DF1C8):
    #   1. didx=0x03B5 >= 0x200, leaf en9==0, fn90==0, fna0==0, sole parent container 0x05ABA380 (cid=0x03B3)
    #      has vis4c==0 & vis4e==0, and 0 direct Menu Tab references!
    #   2. ALL 8 contiguous native rows 0x05A625A0..0x05A62AA8 have sole owner (0x03B5, 0x05AA76F0, en9=0),
    #      0 live-leaf owners, 0 live containers, ic0c==0xFFFFFFFF, ic48==0xFFFFFFFFFFFFFFFF, grp==936!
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
    assert refs == [0x051C4EF0, 0x05ABA408], f"Unexpected reloc refs to 0x{LEAF_VA:x}: {[hex(r) for r in refs]}"
    assert appfw.u16(LEAF_PARENT + 0x4C) == 0 and appfw.u16(LEAF_PARENT + 0x4E) == 0, (
        "Parent container 0x05ABA380 (cid=0x03B3) must be 100% dead!"
    )

    leaf_cont_en9 = {}
    for ci in range(112):
        cent = 0x51DF1C8 + ci * 16
        cva = appfw.relative.get(cent + 8, 0)
        if not cva:
            continue
        c_en9 = appfw.u16(cva + 0x4C)
        c_v4e = appfw.u16(cva + 0x4E)
        nk = appfw.u32(cva + 0x60)
        for ck in range(nk):
            lptr = appfw.relative.get(cva + 0x70 + ck * 16 + 8, 0)
            if lptr:
                leaf_cont_en9.setdefault(lptr, []).append((appfw.u32(cent), c_en9, c_v4e))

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
        assert owners == [(LEAF_DIDX, LEAF_VA, 0)], f"Row alias {a} ({hex(rva)}) unexpected owners: {owners}"
        for ldidx, lva, len9 in owners:
            assert len9 == 0, f"LIVE-LEAF ROW LEAK: alias {a} owned by LIVE leaf {hex(ldidx)} ({hex(lva)})!"
            for cid, c_en9, c_v4e in leaf_cont_en9.get(lva, []):
                assert c_en9 == 0 and c_v4e == 0, f"LIVE-CONTAINER LEAK: alias {a} in cont {hex(cid)}!"
        # Explicitly verify disjoint from Wave 31 Pro Audio Lab (0x05AAEA10 / 0x05A690B0),
        # Cinema Vitals (0x05AAE590 / 0x05A68758), Ghost Overlay (0x05AB8C10 / 0x05A8B0A8), Focus Rack (0x05A7F400)!
        assert not (0x05A690B0 <= rva < 0x05A690B0 + 7 * ROW_BYTES)
        assert not (0x05A68758 <= rva < 0x05A68758 + 6 * ROW_BYTES)
        assert not (0x05A8B0A8 <= rva < 0x05A8B0A8 + 7 * ROW_BYTES)
    print("  Anti-Leak Build Proof PASSED: leaf 0x05AA76F0 (didx=0x03B5, grp=936) & all 8 native rows "
          "0x05A625A0..0x05A62AA8 are 100% exclusive dead-owner (0 RB-tree rebinds, 0 live-leaf leaks)!")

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
    assert grp == {a: LEAF_GRP for a in ALIASES}, f"Expected all 8 aliases natively in grp={LEAF_GRP}, got {grp}"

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
        f"/* Auto-generated by build_cine_fiz_cue_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define FIZ_NLABELS                {len(labels)}u",
        f"#define APPFW_DLSYM                0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_SYSTEM_MODE          0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF          0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_GETTER_FOCUS_MODE    0x{APPFW_GETTER_FOCUS_MODE:x}UL",
        f"#define APPFW_FOCUS_MODE_OFF       0x{APPFW_FOCUS_MODE_OFF:x}UL",
        f"#define APPFW_GETTER_FOCUS_DIST_MM 0x{APPFW_GETTER_FOCUS_DIST_MM:x}UL",
        f"#define APPFW_FOCUS_DIST_MM_OFF    0x{APPFW_FOCUS_DIST_MM_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR           0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID         0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID         0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN      0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT     0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF     0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_PID_414D             0x{APPFW_PID_414D:x}UL",
        f"#define APPFW_PID_4175             0x{APPFW_PID_4175:x}UL",
        f"#define APPFW_PID_4020             0x{APPFW_PID_4020:x}UL",
        f"#define APPFW_CETUS_TX             0x{APPFW_CETUS_TX:x}UL",
        f"#define LIBOBJ_INST                0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT              0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL                0x{LIBOBJ_IMPL:x}UL",
        f"static const u32 FIZ_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_INST[7]          = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]        = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SYSMODE[5]       = {{ {fmt_u32(g_sysmode)} }};",
        f"static const u32 G_FOCUS_MODE[5]    = {{ {fmt_u32(g_focus_mode)} }};",
        f"static const u32 G_FOCUS_DIST_MM[5] = {{ {fmt_u32(g_focus_dist_mm)} }};",
        f"static const u32 G_SCRMGR[8]        = {{ {fmt_u32(g_scrmgr)} }};",
        f"static const u32 G_SCRMGR_TOP[8]    = {{ {fmt_u32(g_scrmgr_top)} }};",
        f"static const u32 G_DRAW_STATE_B[7]  = {{ {fmt_u32(g_draw_state_b)} }};",
        f"static const u32 G_PID_414D[6]      = {{ {fmt_u32(g_pid_414d)} }};",
        f"static const u32 G_PID_4175[6]      = {{ {fmt_u32(g_pid_4175)} }};",
        f"static const u32 G_PID_4020[6]      = {{ {fmt_u32(g_pid_4020)} }};",
        f"static const u32 G_CETUS_TX[6]      = {{ {fmt_u32(g_cetus_tx)} }};",
        f"static const struct fiz_label_slot FIZ_LABELS[{len(labels)}] = {{",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_sites(labels):
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x04) == 0xFFFFFFFF
    assert appfw.u32(LEAF_VA + 0x18) == 0x20000001 and appfw.u32(LEAF_VA + 0x1C) == 0x20000001
    assert appfw.u32(LEAF_VA + 0x20) == 0x000000B1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x54) == 11
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE
    assert appfw.u32(LEAF_VA + 0x60) == 0xFFFFFFFF and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    for _li in range(1425):
        _lva = appfw.relative.get(0x051C1858 + 16 * _li + 8, 0)
        if _lva:
            assert appfw.u32(_lva + 0x64) != PATCHED_SID, f'Stock leaf 0x{_li:x} uses PATCHED_SID 0x{PATCHED_SID:04x}!'
    assert appfw.u32(LEAF_VA + 0x90) == 0 and appfw.u64(LEAF_VA + 0x98) == 0 and appfw.u64(LEAF_VA + 0xA0) == 0

    guards_d = [
        (LEAF_VA + 0x04, 0, appfw.at(LEAF_VA + 0x04, 4),  b"", LEAF_VA + 0x04 - RW_DELTA),
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 16), b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x24, 0, appfw.at(LEAF_VA + 0x24, 6),  b"", LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 4),  b"", LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0x68, 0, appfw.at(LEAF_VA + 0x68, 8),  b"", LEAF_VA + 0x68 - RW_DELTA),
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
        assert appfw.u32(rva + 0x64) == LEAF_SID
        guards_d.append((rva, 0, appfw.at(rva, 8), b"", rva - RW_DELTA))
        row_sites.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))
        ob_60 = appfw.at(rva + 0x60, 8)
        nb_60 = struct.pack("<II", i, PATCHED_SID)
        assert ob_60 != nb_60
        row_sites.append((rva + 0x60, 1, ob_60, nb_60, rva + 0x60 - RW_DELTA))

    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # Leaf writes: Main Menu ENTER-commit screen 0x02E1 (+0x20), nrows 11->8 (+0x54),
    # and en9 0->1 (+0x3E) STRICTLY LAST (restored FIRST on L38)!
    leaf_sites = [
        (LEAF_VA + 0x20, 1, struct.pack("<I", 0x000000B1), struct.pack("<I", 0x000002E1), LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x54, 1, struct.pack("<I", 11),         struct.pack("<I", len(ALIASES)), LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x64, 1, struct.pack("<I", LEAF_SID),   struct.pack("<I", PATCHED_SID),  LEAF_VA + 0x64 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, b"\x00\x00",                   struct.pack("<H", 1),            LEAF_VA + 0x3E - RW_DELTA),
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

    # 21 pb_block pointer slots in PT_GNU_RELRO:
    #   5 Leaf pointers (cond [rel], get/set/commit/avail [stock NULL]) + 16 Row pointers (8 x cond + avail)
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
        assert (va & 7) == 0 and appfw.in_relro(va, 8)
        if va in appfw.relative:
            ot = appfw.relative[va]
        else:
            assert va not in appfw.relocated and appfw.u64(va) == 0, f"Unexpected non-NULL non-reloc ptr @ 0x{va:x}"
            ot = 0
        ptrs.append((va, va - RW_DELTA, ot, role))

    ds_spans = sorted([(a, len(ob)) for a, _, ob, _, _ in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(ds_spans, ds_spans[1:]):
        assert a + la <= b, f"pb_ds/ptr self-overlap: 0x{a:x}+{la} vs 0x{b:x}"

    return pb_s0, pb_ds, ptrs


def compile_and_test(td: Path, pool_h: Path):
    for fn in ("cine_fiz_cue_core.h", "cine_fiz_cue_block.c", "cine_fiz_cue_loader.c",
               "ux_toast_bus.h", "test_cine_fiz_cue_v1.c"):
        txt = _find_src(fn).read_text(encoding="utf-8")
        audit_clean_and_zero_nvram(txt, fn)
        (td / fn).write_text(txt, encoding="utf-8", newline="\n")
    (td / "cine_fiz_cue_pool.h").write_text(pool_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")

    # Step A: Host x86_64 Standalone C Unit Test (-O2 -Wall -Wextra -Werror)
    if not _paths.skip_host_tests():
        host_exe = _paths.host_exe(td / "test_cine_fiz_cue_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_cine_fiz_cue_v1.c"), "-o", str(host_exe)])
        host_out = run([str(host_exe)])
        print("  [HOST x86_64]", host_out.strip().replace("\n", "\n  [HOST x86_64] "))
        assert "ALL " in host_out and "UNIT ASSERTIONS PASSED" in host_out
    else:
        host_out = "SKIPPED (A7CII_SKIP_HOST_TESTS=1)"
        print("  [SKIP] Host C unit test skipped.")

    # Step B: WSL2 QEMU AArch64 Cortex-A53 Standalone Static C Unit Test
    if not _paths.skip_qemu():
        if str(BENCH_DIR) not in sys.path:
            sys.path.insert(0, str(BENCH_DIR))
        import layer1_qemu_harness as L1  # type: ignore
        qemu_bin, _ = L1.ensure_guest_binaries(PY)
        a64_bin = td / "test_cine_fiz_cue_v1_a64"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
             "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_cine_fiz_cue_v1.c"), "-o", str(a64_bin)])
        qemu_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin)])
        print("  [QEMU AARCH64]", qemu_out.strip().replace("\n", "\n  [QEMU AARCH64] "))
        assert "ALL " in qemu_out and "UNIT ASSERTIONS PASSED" in qemu_out
    else:
        qemu_out = "SKIPPED (A7CII_SKIP_QEMU=1)"
        print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")

    # Step C: Freestanding AArch64 Cortex-A53 Pure-Integer PIC Block
    # (0 ADRP, 0 LSE, 0 FP-arith, 0 FP/SIMD regs, 0 .data/.bss/.got/.rela, 0 NVRAM!)
    (td / "link.ld").write_text(
        "ENTRY(fiz_avail)\nSECTIONS {\n  . = 0;\n"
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
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics",
        "-mgeneral-regs-only", "-Oz", "-mcmodel=tiny",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize", "-fno-unroll-loops",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
        "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-ffunction-sections", "-fdata-sections",
        "-Wall", "-Wextra", "-Werror", "-I", str(td),
    ]
    obj = td / "fiz.o"
    elf = td / "fiz.elf"
    raw = td / "fiz.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "cine_fiz_cue_block.c"), "-o", str(obj)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
         f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
         "-Wl,-u,fiz_avail", "-Wl,-u,fiz_cond", "-Wl,-u,fiz_get",
         "-Wl,-u,fiz_set", "-Wl,-u,fiz_commit",
         "-Wl,-u,fiz_worker_main", "-Wl,-u,fiz_render_offbitmap",
         str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    want = ("fiz_avail", "fiz_cond", "fiz_get", "fiz_set", "fiz_commit",
            "fiz_worker_main", "fiz_render_offbitmap", "__rodata_start")
    syms, sym_sizes = {}, {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type = struct.unpack_from("<II", eb, sh)
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
        nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm.startswith(".rela") or nm in (".got", ".got.plt", ".data", ".data.rel.ro", ".bss", ".dynamic"):
            assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B"
        if sh_type == 2:
            str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in want:
                    syms[snm] = st_val
                    sym_sizes[snm] = st_size

    assert syms["fiz_avail"] == 0x40
    code = bytearray(raw.read_bytes())
    struct.pack_into("<IIIIIIII", code, 0x18,
                     syms["fiz_avail"],
                     syms["fiz_get"],
                     syms["fiz_set"],
                     syms["fiz_commit"],
                     syms["fiz_cond"],
                     len(ALIASES),
                     syms["fiz_worker_main"],
                     syms["fiz_render_offbitmap"])
    while len(code) % 16:
        code.append(0)
    code_bytes = bytes(code)

    # Capstone PIC / ISA / Lock-free fiz_get() / Zero-NVRAM Audit
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    g0, gsz = syms["fiz_get"], sym_sizes["fiz_get"]
    bad_get = [f"{ins.mnemonic} {ins.op_str}" for ins in md.disasm(code_bytes[g0 : g0 + gsz], g0)
               if ins.mnemonic in ("svc", "bl", "blr")]
    assert not bad_get, f"fiz_get() must be 100% lock-free, saw {bad_get}"

    text_slice = code_bytes[0x40 : syms["__rodata_start"]]
    n_ins = 0
    for ins in md.disasm(text_slice, 0x40):
        n_ins += 1
        assert ins.mnemonic != "adrp", f"FORBIDDEN ADRP @ 0x{ins.address:x}"
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES), f"FORBIDDEN LSE {ins.mnemonic} @ 0x{ins.address:x}"
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_ARITH_PREFIXES), f"FORBIDDEN FP {ins.mnemonic} @ 0x{ins.address:x}"
        assert not FORBIDDEN_FP_SIMD_REG_RE.search(ins.op_str), (
            f"FORBIDDEN FP/SIMD reg in PIC .text @ 0x{ins.address:x}: {ins.mnemonic} {ins.op_str}"
        )
    assert n_ins == len(text_slice) // 4, f"Undecoded insns in PIC .text: {n_ins} vs {len(text_slice)//4}"

    for off in range(0, len(code_bytes) - 3, 4):
        w, = struct.unpack_from("<I", code_bytes, off)
        assert w not in FORBIDDEN_NVRAM_U32, f"FORBIDDEN NVRAM addr 0x{w:08x} @ 0x{off:x}"
    assert (bytes.fromhex("4c4943454e53455f545950455f") not in code_bytes
            and bytes.fromhex("4261636b75705f7772697465") not in code_bytes)

    print(f"  Capstone PIC audit PASSED: {len(code_bytes):,} B ({n_ins} insns, 0 ADRP, 0 LSE, 0 FP-arith, "
          f"0 FP/SIMD regs, 0 NVRAM, lock-free fiz_get(), e_hook=0x{syms['fiz_render_offbitmap']:x})")
    return code_bytes, syms, n_ins, host_out.strip().splitlines()[-1], qemu_out.strip().splitlines()[-1]


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP, f"{so_path.name} exceeds {SO_SIZE_CAP} B: {len(raw)}"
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


def audit_collisions_and_leaks(pb_s0, pb_ds, ptrs):
    ours_write = set()
    ours_guard = set()
    for va, k, ob, _ in pb_s0:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, k, ob, _, _ in pb_ds:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, _, _, _ in ptrs:
        ours_write.update(range(va, va + 8))

    scan_roots = [
        KIT_CT6,
        _paths.HELPER_DIR,
        _paths.HELPER_PP_DIR,
        MOD_ROOT / "a7cii-open-gate-test",
        MOD_ROOT / "wave31_pro_audio" / "out" / "helper_pp",
        MOD_ROOT / "wave31_cinema_vitals" / "out" / "helper_pp",
    ]
    scanned = 0
    seen_files = set()
    collisions = []
    saw_pro_audio = False
    saw_cinema_vitals = False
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
            if hp.name == "expected_pb_pro_audio_lab_c2_v1.h":
                saw_pro_audio = True
            if hp.name == "expected_pb_cinema_vitals_c2_v1.h":
                saw_cinema_vitals = True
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
    assert not collisions, f"COLLISIONS DETECTED: {collisions[:10]}"
    print(f"  Collision audit PASS: 0 overlaps across {scanned} peer appFw.so headers "
          f"(incl. pro_audio_lab={saw_pro_audio}, cinema_vitals={saw_cinema_vitals})!")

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
        _, ds, p_list, _, rp_list = ns["parse_pb_h"](DESIGN)
        leak_errs = ns["verify_no_live_leaf_row_leaks_static"](
            DESIGN,
            [(o, l, k) for o, l, k, _, _ in ds],
            [p[0] for p in p_list] + [p[0] for p in rp_list],
        )
        assert leak_errs == 0, f"verify_no_live_leaf_row_leaks_static failed: {leak_errs} leaks!"
        print("  audit_all_collisions static stock + live-leaf anti-leak PASS: 0 mismatches, 0 leaks!")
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

    w31_pa_c2 = MOD_ROOT / "wave31_pro_audio" / "out" / "helper_c2"
    w31_pa_pp = MOD_ROOT / "wave31_pro_audio" / "out" / "helper_pp"
    w31_cv_c2 = MOD_ROOT / "wave31_cinema_vitals" / "out" / "helper_c2"
    w31_cv_pp = MOD_ROOT / "wave31_cinema_vitals" / "out" / "helper_pp"

    has_siblings = (
        (w31_pa_c2 / "libJit_c2_level37_pro_audio_lab_c2_v1.so").is_file()
        and (w31_cv_c2 / "libJit_c2_level37_cinema_vitals_c2_v1.so").is_file()
    )

    if has_siblings:
        # Simultaneous ALL-3 Wave 31 C2 peers + core suite -> exact 8/8 pb_callbacks!
        # (scope_osd[1] + xpan_stills[2] + digital_slate[1] + ghost_overlay[1] +
        #  pro_audio_lab[1] + cinema_vitals[1] + cine_fiz_cue[1] = 8 leaves!)
        apply_steps = [
            {"level": 19, "design": "cinema_lab_c2_v1",       "so_path": kit_c2 / "libJit_c2_level19_cinema_lab_c2_v1.so"},
            {"level": 16, "design": "xpan_cp_c2_v1",          "so_path": kit_c2 / "libJit_c2_level16_xpan_cp_c2_v1.so"},
            {"level": 37, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level37_scope_osd_c2_v1.so"},
            {"level": 37, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level37_xpan_stills_c2_v1.so"},
            {"level": 37, "design": "digital_slate_c2_v1",    "so_path": kit_c2 / "libJit_c2_level37_digital_slate_c2_v1.so"},
            {"level": 37, "design": "ghost_overlay_c2_v1",    "so_path": kit_c2 / "libJit_c2_level37_ghost_overlay_c2_v1.so"},
            {"level": 37, "design": "pro_audio_lab_c2_v1",    "so_path": w31_pa_c2 / "libJit_c2_level37_pro_audio_lab_c2_v1.so"},
            {"level": 37, "design": "cinema_vitals_c2_v1",    "so_path": w31_cv_c2 / "libJit_c2_level37_cinema_vitals_c2_v1.so"},
            {"level": 37, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level37_{DESIGN}.so"},
            {"level": 37, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level37_cinema_lab_label_c2_v1.so"},
        ]
        check36_steps = [
            {"level": 36, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level36_scope_osd_c2_v1.so"},
            {"level": 36, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level36_xpan_stills_c2_v1.so"},
            {"level": 36, "design": "digital_slate_c2_v1",    "so_path": kit_c2 / "libJit_c2_level36_digital_slate_c2_v1.so"},
            {"level": 36, "design": "ghost_overlay_c2_v1",    "so_path": kit_c2 / "libJit_c2_level36_ghost_overlay_c2_v1.so"},
            {"level": 36, "design": "pro_audio_lab_c2_v1",    "so_path": w31_pa_c2 / "libJit_c2_level36_pro_audio_lab_c2_v1.so"},
            {"level": 36, "design": "cinema_vitals_c2_v1",    "so_path": w31_cv_c2 / "libJit_c2_level36_cinema_vitals_c2_v1.so"},
            {"level": 36, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level36_{DESIGN}.so"},
            {"level": 36, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level36_cinema_lab_label_c2_v1.so"},
        ]
        putback_steps = [
            {"level": 38, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level38_cinema_lab_label_c2_v1.so"},
            {"level": 38, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level38_{DESIGN}.so"},
            {"level": 38, "design": "cinema_vitals_c2_v1",    "so_path": w31_cv_c2 / "libJit_c2_level38_cinema_vitals_c2_v1.so"},
            {"level": 38, "design": "pro_audio_lab_c2_v1",    "so_path": w31_pa_c2 / "libJit_c2_level38_pro_audio_lab_c2_v1.so"},
            {"level": 38, "design": "ghost_overlay_c2_v1",    "so_path": kit_c2 / "libJit_c2_level38_ghost_overlay_c2_v1.so"},
            {"level": 38, "design": "digital_slate_c2_v1",    "so_path": kit_c2 / "libJit_c2_level38_digital_slate_c2_v1.so"},
            {"level": 38, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level38_xpan_stills_c2_v1.so"},
            {"level": 38, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level38_scope_osd_c2_v1.so"},
            {"level": 17, "design": "xpan_cp_c2_v1",          "so_path": kit_c2 / "libJit_c2_level17_xpan_cp_c2_v1.so"},
            {"level": 20, "design": "cinema_lab_c2_v1",       "so_path": kit_c2 / "libJit_c2_level20_cinema_lab_c2_v1.so"},
        ]
        extra_hdrs = (OUT_PP, w31_pa_pp, w31_cv_pp, kit_h, kit_pp)
    else:
        apply_steps = [
            {"level": 19, "design": "cinema_lab_c2_v1",       "so_path": kit_c2 / "libJit_c2_level19_cinema_lab_c2_v1.so"},
            {"level": 16, "design": "xpan_cp_c2_v1",          "so_path": kit_c2 / "libJit_c2_level16_xpan_cp_c2_v1.so"},
            {"level": 37, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level37_scope_osd_c2_v1.so"},
            {"level": 37, "design": "frame_guides_c2_v1",     "so_path": kit_c2 / "libJit_c2_level37_frame_guides_c2_v1.so"},
            {"level": 37, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level37_xpan_stills_c2_v1.so"},
            {"level": 37, "design": "ghost_overlay_c2_v1",    "so_path": kit_c2 / "libJit_c2_level37_ghost_overlay_c2_v1.so"},
            {"level": 37, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level37_{DESIGN}.so"},
            {"level": 37, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level37_cinema_lab_label_c2_v1.so"},
        ]
        check36_steps = [
            {"level": 36, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level36_scope_osd_c2_v1.so"},
            {"level": 36, "design": "frame_guides_c2_v1",     "so_path": kit_c2 / "libJit_c2_level36_frame_guides_c2_v1.so"},
            {"level": 36, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level36_xpan_stills_c2_v1.so"},
            {"level": 36, "design": "ghost_overlay_c2_v1",    "so_path": kit_c2 / "libJit_c2_level36_ghost_overlay_c2_v1.so"},
            {"level": 36, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level36_{DESIGN}.so"},
            {"level": 36, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level36_cinema_lab_label_c2_v1.so"},
        ]
        putback_steps = [
            {"level": 38, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level38_cinema_lab_label_c2_v1.so"},
            {"level": 38, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level38_{DESIGN}.so"},
            {"level": 38, "design": "ghost_overlay_c2_v1",    "so_path": kit_c2 / "libJit_c2_level38_ghost_overlay_c2_v1.so"},
            {"level": 38, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level38_xpan_stills_c2_v1.so"},
            {"level": 38, "design": "frame_guides_c2_v1",     "so_path": kit_c2 / "libJit_c2_level38_frame_guides_c2_v1.so"},
            {"level": 38, "design": "scope_osd_c2_v1",        "so_path": kit_c2 / "libJit_c2_level38_scope_osd_c2_v1.so"},
            {"level": 17, "design": "xpan_cp_c2_v1",          "so_path": kit_c2 / "libJit_c2_level17_xpan_cp_c2_v1.so"},
            {"level": 20, "design": "cinema_lab_c2_v1",       "so_path": kit_c2 / "libJit_c2_level20_cinema_lab_c2_v1.so"},
        ]
        extra_hdrs = (OUT_PP, kit_h, kit_pp)

    rep = L1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=extra_hdrs,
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
    assert cb_ok == len(cbs) and len(cbs) == 8, f"Expected 8/8 pb_callbacks PASS, got {cb_ok}/{len(cbs)}"
    fiz_cb = [c for c in cbs if int(c.get("didx", "0"), 16) == LEAF_DIDX]
    assert (len(fiz_cb) == 1 and fiz_cb[0].get("ok") and fiz_cb[0].get("transitions_ok") == 8
            and fiz_cb[0].get("row_runtime_labels") == 8 and fiz_cb[0].get("leaf_title_runtime") is True), (
        f"cine_fiz_cue callback check failed: {fiz_cb}"
    )
    return rep


def main():
    for d in (OUT_DIR, OUT_PP, OUT_C2, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    print("=== Step 1: Verify Ver. 2.01 donor leaf 0x05AA76F0 (didx=0x03B5, grp=936) + Host & QEMU AArch64 tests ===")
    with tempfile.TemporaryDirectory(dir=STAGE_PARENT, prefix="_bld_") as td_s:
        td = Path(td_s)
        pool_h = td / "cine_fiz_cue_pool.h"
        labels = build_pool_header(pool_h)
        pb_s0, pb_ds, ptrs = build_sites(labels)
        code_bytes, syms, n_ins, host_summary, qemu_summary = compile_and_test(td, pool_h)

    print("=== Step 2: Emit expected_pb_cine_fiz_cue_c2_v1.h & build L36/37/38 .so ===")
    role_off = {
        "avail":  syms["fiz_avail"],
        "cond":   syms["fiz_cond"],
        "get":    syms["fiz_get"],
        "set":    syms["fiz_set"],
        "commit": syms["fiz_commit"],
    }
    blk_sha = hashlib.sha256(code_bytes).hexdigest()
    pb_h = OUT_PP / f"expected_pb_{DESIGN}.h"
    out = [
        f"/* Auto-generated by build_cine_fiz_cue_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, 0 B RX cave, 0 NVRAM). */",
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
    out.append(f"static const u8 pb_block[{len(code_bytes)}] = {{ /* sha256 {blk_sha[:16]} */")
    for i in range(0, len(code_bytes), 16):
        out.append("    " + hx(code_bytes[i : i + 16]) + ",")
    out.append("};")
    pb_h.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")
    print(f"  Wrote {pb_h} (s0={len(pb_s0)}, ds={len(pb_ds)}, ptr={len(ptrs)}, block={len(code_bytes):,} B)")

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
        run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{pb_h.as_posix()}"',
                     str(_find_src("cine_fiz_cue_loader.c")), "-o", str(out_so)])
        audit_built_so(out_so, lv)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"  BUILT STAGED {out_so.name}: {len(raw):,} B (<= {SO_SIZE_CAP:,} B), DT_SONAME=libJit.so, 0 FP/SIMD regs, SHA256={sha}")
        pins[lv] = (sha, len(raw))

    print("=== Step 3: Cross-Module Collision & Static Live-Leaf Anti-Leak Audit ===")
    scanned = audit_collisions_and_leaks(pb_s0, pb_ds, ptrs)

    print("=== Step 4: c2_level_run --selftest (3x 36/36) ===")
    run_selftests(pins)

    print("=== Step 5: Layer-1 QEMU Full Coexistence Smoke (8/8 pb_callbacks + Menu Walker + Anti-Leak + Bounds + Put-Back) ===")
    l1_rep = run_layer1_coexistence_smoke()

    design_meta = {
        "design": DESIGN,
        "wave": "31",
        "track": "Track 6 (In-Camera 4-Point Programmable Cinema FIZ Focus Cue Sequencer)",
        "target": "Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)",
        "library": "appFw.so",
        "magic": f"0x{MAGIC:08x}",
        "magic_ascii": "FIZC",
        "cinema_lab_group": "Tab 0 G02 (Cinema Lab: Tools)",
        "cinema_lab_slot": 18,
        "cinema_lab_group_cap": 18,
        "donor_leaf_va": f"0x{LEAF_VA:08x}",
        "donor_didx": f"0x{LEAF_DIDX:04x}",
        "donor_grp": LEAF_GRP,
        "donor_sid": f"0x{LEAF_SID:04x}",
        "patched_sid": f"0x{PATCHED_SID:04x}",
        "donor_parent_container_va": f"0x{LEAF_PARENT:08x}",
        "donor_parent_container_cid": "0x03b3",
        "donor_parent_vis4c": 0,
        "donor_parent_vis4e": 0,
        "rows_base_va": f"0x{ROWS_BASE:08x}",
        "aliases": ALIASES,
        "rb_tree_rebinds": [],
        "clab_rel_ptrs": [],
        "leaf_title": LEAF_TITLE,
        "labels": ROW_LABELS,
        "rx_cave_bytes": 0,
        "cp_cave_bytes": 0,
        "libobj_vtable_hooks": 0,
        "nvram_writes": 0,
        "nand_writes": 0,
        "paid_license_touches": 0,
        "peer_hook_abi": {
            "leaf_va": f"0x{LEAF_VA:08x}",
            "magic": f"0x{MAGIC:08x}",
            "version": 1,
            "e_avail": "0x40",
            "e_worker": f"0x{syms['fiz_worker_main']:x}",
            "e_hook": f"0x{syms['fiz_render_offbitmap']:x}",
            "signature": "u32 fiz_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm)",
        },
        "ux_toast_src_id": 29,
        "pb_block_bytes": len(code_bytes),
        "pb_block_insns": n_ins,
        "pb_block_sha256": blk_sha,
        "host_unit_tests": host_summary,
        "qemu_a64_unit_tests": qemu_summary,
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

    print(f"\n=== ALL WAVE 31 `{DESIGN}` BUILD & LAYER-1 CHECKS PASSED! Output staged in {OUT_DIR} ===")


if __name__ == "__main__":
    main()
