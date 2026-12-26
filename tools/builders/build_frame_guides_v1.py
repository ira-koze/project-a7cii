#!/usr/bin/env python3
"""
build_frame_guides_v1.py — Build, Host-Test, Capstone-Audit, Collision-Check & Stage
                           Wave 15.1 Track B: Pro Dual-Aspect Cinema Frame Guides, Matte Shading
                           & Golden/Symmetry Composition Grids (Phi, Fibonacci Spiral 4Q,
                           Diagonal Phi, Dynamic Symmetry, Golden Triangle R/L)
                           (frame_guides_c2_v1 v2, Levels 36/37/38) for Sony ILCE-7CM2 (Ver. 2.01).

Strictly staged inside wave15_staging/w151_grids_golden/ (NEVER modifies production kits!).

Triple Self-Contained Dead Donor Leaves (0 B new appFw.so RX cave, 0 NVRAM, 0 paid license bypass):
  - Leaf 1: 0x05a59068 (didx=0x42c, grp=1055, sid=0x7f1, +0x90==1 -> 0, 12 native iconless rows 3209..3220 @ 0x05a0df30)
      Custom Key: Tab 0 G12 Marker Display slot[2] (0x3e50884), exclusive dead event (0x02160026, 0x02160027) (mid=344)
  - Leaf 2: 0x05a53430 (didx=0x42e, grp=1057, sid=0x7f2, +0x90==0, 6 native iconless rows 3234..3239 @ 0x05a02330)
      Custom Key: Tab 0 G12 Marker Display slot[3] (0x3e50994), exclusive dead event (0x02160092, 0x02160093) (mid=361)
  - Leaf 3: 0x059f9d10 (didx=0x109, grp=264, sid=0x5c0, +0x90==0, 11 native iconless rows 845..855 @ 0x05a0fa80)
      Custom Key: Tab 0 G12 Marker Display slot[4] (0x3e50aa4), exclusive dead event (0x02160020, 0x02160021) (mid=321)
"""

import sys as _sys_p
import os as _os_p
from pathlib import Path as _Path_p
_HERE = _Path_p(__file__).resolve().parent
_STAGE_PROBE = _HERE.parents[1]
_CANDS = [_HERE, _STAGE_PROBE.parents[1] / "sony-a7cii-feature-research" / "tools" / "builders"]
if _os_p.environ.get("A7CII_MOD_ROOT"):
    _CANDS.append(_Path_p(_os_p.environ["A7CII_MOD_ROOT"]) / "sony-a7cii-feature-research" / "tools" / "builders")
for _p in _CANDS:
    if _p.is_dir() and str(_p) not in _sys_p.path:
        _sys_p.path.insert(0, str(_p))
import _paths  # noqa: E402
_paths.ensure_sys_paths()
_OUT_ROOT = _STAGE_PROBE if _STAGE_PROBE.name == "out" else _paths.work_dir("build_frame_guides_v1")

import hashlib
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import capstone

MOD_ROOT  = _paths.MOD_ROOT
STAGE_DIR = _OUT_ROOT
LOCAL_SRC = _OUT_ROOT / "tools" / "src"
LOCAL_TST = _OUT_ROOT / "tools" / "tests"
OUT_DIR   = _OUT_ROOT
OUT_PP    = OUT_DIR / "helper_pp"
OUT_C2    = OUT_DIR / "helper_c2"
OUT_DES   = OUT_DIR / "designs"

def _src_file(name: str) -> Path:
    for d in (LOCAL_SRC, LOCAL_TST):
        cand = d / name
        if cand.is_file():
            return cand
    return _paths.find_file(name)

PY        = _paths.PY
DEV       = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P   = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P  = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"

KIT_CT6    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_HELPER = KIT_CT6 / "helper"
KIT_PP     = KIT_CT6 / "helper_pp"

DESIGN    = "frame_guides_c2_v1"
FG_MAGIC  = 0x44474D46  # 'FMGD'
RW_DELTA  = 0x10000
ROW_BYTES = 0xB8
LEAF_BYTES = 0xC0

# Leaf 1: Cinema Frame Guides
L1_VA    = 0x05A59068
L1_DIDX  = 0x042C
L1_GRP   = 1055
L1_SID   = 0x07F1
L1_ROWS_BASE = 0x05A0DF30
L1_EV_DONOR_LEAF = 0x05A857D0
L1_EV_DONOR_MID  = 344
L1_EV_ARR_VA     = 0x03DE0458
L1_EV_ON         = 0x02160026
L1_EV_OFF        = 0x02160027

# Leaf 2: Frame Guide Matte Opacity
L2_VA    = 0x05A53430
L2_DIDX  = 0x042E
L2_GRP   = 1057
L2_SID   = 0x07F2
L2_ROWS_BASE = 0x05A02330
L2_EV_DONOR_LEAF = 0x059E4348
L2_EV_DONOR_MID  = 361
L2_EV_ARR_VA     = 0x03DE04E8
L2_EV_ON         = 0x02160092
L2_EV_OFF        = 0x02160093

# Leaf 3: Master 23-Grid Composition Atlas (exclusive 48-row dead leaf, 0 live sharers, 0 special cases!)
L3_VA    = 0x05A86B50
L3_DIDX  = 0x0166
L3_GRP   = 357
L3_SID   = 0x0605
L3_ROWS_BASE = 0x05A3F828
L3_EV_DONOR_LEAF = 0x059D99E8
L3_EV_DONOR_MID  = 497
L3_EV_ARR_VA     = 0x03DE06C8
L3_EV_ON         = 0x02160094
L3_EV_OFF        = 0x02160095

# Custom Key Group: Tab 0 (Shooting) > G12: Marker Display (0x3e50658, stock cnt=2 -> 5)
CK_TABLE_VA  = 0x03E3A0C4  # u32 = 14 groups in Tab 0
CK_GRP_VA    = 0x03E50658  # (mgrp=13, sid=0x02006055, cnt=2)
CK_CNT_VA    = 0x03E50660
CK_SLOT2_VA  = 0x03E50884  # slot[2] didx = 0x42c (Frame Guides)
CK_COL9_2_VA = CK_SLOT2_VA + 4 + 9 * 14  # 0x03E50906
CK_SLOT3_VA  = 0x03E50994  # slot[3] didx = 0x42e (Guide Matte)
CK_COL9_3_VA = CK_SLOT3_VA + 4 + 9 * 14  # 0x03E50A16
CK_SLOT4_VA  = 0x03E50AA4  # slot[4] didx = 0x166 (Composition Grid)
CK_COL9_4_VA = CK_SLOT4_VA + 4 + 9 * 14  # 0x03E50B26
CK_KEY_MASK  = bytes([1, 1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0])  # Both Movie & Stills shooting keys!

# Verified Ver. 2.01 appFw.so & libObj.so symbols
APPFW_DLSYM            = 0x165E810
APPFW_SYSTEM_MODE      = 0x285F040
APPFW_SYSMODE_OFF      = 0x7E5D428
APPFW_DRAW_STATE_B_FN  = 0x1E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x5B884E0
APPFW_DRAW_STATE_B_OFF = 0x5C1EFE0
LIBOBJ_INST            = 0x0174F78
LIBOBJ_MKTEXT          = 0x012459C
LIBOBJ_IMPL            = 0x02EC9B8

# 12 native contiguous rows of Leaf 1 (aliases 3209..3220)
L1_ROWS = [
    ( 0, 3209, "Off"),
    ( 1, 3210, "2.40:1 Scope"),
    ( 2, 3211, "1.85:1 Cinema"),
    ( 3, 3212, "16:9 Broadcast"),
    ( 4, 3213, "Dual 16:9 + 9:16"),
    ( 5, 3214, "3:2 + 2.39 + 9:16"),
    ( 6, 3215, "2.40 + 4:5"),
    ( 7, 3216, "65:24 XPAN"),
    ( 8, 3217, "9:16 Vertical"),
    ( 9, 3218, "4:5 Portrait"),
    (10, 3219, "1:1 Square"),
    (11, 3220, "Action+Title"),
]

# First 6 native contiguous rows of Leaf 2 (aliases 3234..3239)
L2_ROWS = [
    (0, 3234, "Lines Only"),
    (1, 3235, "25% Matte"),
    (2, 3236, "50% Matte"),
    (3, 3237, "75% Matte"),
    (4, 3238, "100% Solid"),
    (5, 3239, "50% + Thirds"),
]

# First 23 native contiguous exclusive rows of Leaf 3 (aliases 1188..1210, all < 20 ASCII chars!)
L3_ROWS = [
    ( 0, 1188, "Off"),
    ( 1, 1189, "Rule of Thirds"),
    ( 2, 1190, "Golden Section"),
    ( 3, 1191, "Spiral Section (R)"),
    ( 4, 1192, "Spiral Section (L)"),
    ( 5, 1193, "Fibonacci Matrix"),
    ( 6, 1194, "Dynamic Symmetry"),
    ( 7, 1195, "Diagonal Phi Grid"),
    ( 8, 1196, "Golden Tri (R)"),
    ( 9, 1197, "Golden Tri (L)"),
    (10, 1198, "Harmonious Tri"),
    (11, 1199, "Compound Curve (S)"),
    (12, 1200, "Pyramid"),
    (13, 1201, "Circular"),
    (14, 1202, "L-Arrangement"),
    (15, 1203, "Radial"),
    (16, 1204, "Diagonal"),
    (17, 1205, "V-Arrangement"),
    (18, 1206, "Focal Mass"),
    (19, 1207, "Cross"),
    (20, 1208, "Vanishing Point"),
    (21, 1209, "Framing Depth"),
    (22, 1210, "Leading Lines"),
]

FORBIDDEN_NVRAM_U32  = (0x02CF195C, 0x02CF01FC, 0x0165EB40, 0x035AA8C0, 0x01C2732C)
FORBIDDEN_NVRAM_TOKS = ("02cf195c", "02cf01fc", "165eb40", "35aa8c0", "1c2732c",
                        "backup_write", "nvram_save", "bk_write", "bk_sync", "license_type_")
FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_SIMD_REG_RE = re.compile(r"\b(?:[vqdshb](?:[0-9]|[12][0-9]|3[01]))\b")


class Elf64:
    def __init__(self, path: Path):
        self.path = path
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
                if ri == 0x403:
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

    def soname(self) -> str:
        if 14 not in self.dt or 5 not in self.dt:
            return ""
        str_off = self.va_to_off(self.dt[5]) + self.dt[14]
        end = self.buf.index(b"\x00", str_off)
        return self.buf[str_off:end].decode("ascii", "ignore")


appfw  = Elf64(APPFW_P)
libobj = Elf64(LIBOBJ_P)
assert hashlib.sha256(appfw.buf).hexdigest()  == "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
assert hashlib.sha256(libobj.buf).hexdigest() == "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str:    return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b.ljust(16, b"\x00"))
def fmt_u32(ws) -> str:     return ", ".join(f"0x{w:08x}u" for w in ws)


def audit_zero_nvram_text(txt: str, label: str):
    for line in txt.lower().splitlines():
        s = line.strip()
        if s.startswith("*") or s.startswith("/*") or s.startswith("//") or s.startswith("#"):
            continue
        for tok in FORBIDDEN_NVRAM_TOKS:
            assert tok not in s, f"FORBIDDEN NVRAM/LICENSE token '{tok}' in {label}: {line}"


def audit_zero_nvram_bytes(blob: bytes, label: str):
    for w in FORBIDDEN_NVRAM_U32:
        assert struct.pack("<I", w) not in blob, f"FORBIDDEN NVRAM address 0x{w:08x} in {label}!"
    assert b"LICENSE_TYPE_" not in blob, f"FORBIDDEN LICENSE_TYPE_ in {label}!"


def build_pool_header_text():
    g_inst   = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_dsb    = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))
    assert appfw.relative[APPFW_DRAW_STATE_B_GOT] == APPFW_DRAW_STATE_B_OFF
    assert g_dsb[6] == 0xD65F03C0

    labels = [
        (L1_VA + 0x00, L1_VA + 0x0C, appfw.u32(L1_VA + 0x00), appfw.u32(L1_VA + 0x0C), "Frame Guides"),
    ]
    for idx, alias, txt in L1_ROWS:
        rva = L1_ROWS_BASE + idx * ROW_BYTES
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))
    labels.append((L2_VA + 0x00, L2_VA + 0x0C, appfw.u32(L2_VA + 0x00), appfw.u32(L2_VA + 0x0C), "Guide Matte"))
    for idx, alias, txt in L2_ROWS:
        rva = L2_ROWS_BASE + idx * ROW_BYTES
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))
    labels.append((L3_VA + 0x00, L3_VA + 0x0C, appfw.u32(L3_VA + 0x00), appfw.u32(L3_VA + 0x0C), "Composition Grid"))
    for idx, alias, txt in L3_ROWS:
        rva = L3_ROWS_BASE + idx * ROW_BYTES
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))

    for va_a, va_b, ea, eb, txt in labels:
        assert len(txt) < 20 and txt.isascii(), f"Invalid label text: {txt!r}"
        assert (ea >> 24) == 2 and (eb >> 24) == 2, f"Expected stock 0x02xxxxxx id for {txt!r}: 0x{ea:x}, 0x{eb:x}"

    l1_aliases = [a for _, a, _ in L1_ROWS]
    l2_aliases = [a for _, a, _ in L2_ROWS]
    l3_aliases = [a for _, a, _ in L3_ROWS]
    lines = [
        f"/* Auto-generated by build_frame_guides_v1.py for {DESIGN} v2 (ILCE-7CM2 Ver. 2.01). */",
        f"#define APPFW_DLSYM            0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_SYSTEM_MODE      0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF      0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN  0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT 0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF 0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define LIBOBJ_INST            0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT          0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL            0x{LIBOBJ_IMPL:x}UL",
        f"#define FG_NLABELS             {len(labels)}u",
        f"static const fg_u32 FG_GUIDE_ALIASES[{len(l1_aliases)}] = {{ {', '.join(f'{a}u' for a in l1_aliases)} }};",
        f"static const fg_u32 FG_MATTE_ALIASES[{len(l2_aliases)}] = {{ {', '.join(f'{a}u' for a in l2_aliases)} }};",
        f"static const fg_u32 FG_GRID_ALIASES[{len(l3_aliases)}]  = {{ {', '.join(f'{a}u' for a in l3_aliases)} }};",
        f"static const fg_u32 G_INST[7]         = {{ {fmt_u32(g_inst)} }};",
        f"static const fg_u32 G_MKTEXT[8]       = {{ {fmt_u32(g_mktext)} }};",
        f"static const fg_u32 G_DRAW_STATE_B[7] = {{ {fmt_u32(g_dsb)} }};",
        "static const struct fg_label_slot FG_LABELS[FG_NLABELS] __attribute__((aligned(16))) = {",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    return "\n".join(lines) + "\n", labels


def build_menu_sites(labels):
    # 1. Verify group_array (0x3dd2960) & option_index (0x51c7168) for ALL 29 native rows across 3 leaves
    all_l1 = {a: L1_ROWS_BASE + i * ROW_BYTES for i, a, _ in L1_ROWS}
    all_l2 = {a: L2_ROWS_BASE + i * ROW_BYTES for i, a, _ in L2_ROWS}
    all_l3 = {a: L3_ROWS_BASE + i * ROW_BYTES for i, a, _ in L3_ROWS}
    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x3DD2960 + 8 * k)
        if a in all_l1 or a in all_l2 or a in all_l3:
            grp[a] = g
    for a in all_l1:
        assert grp[a] == L1_GRP, f"L1 alias {a} grp={grp.get(a)} != {L1_GRP}"
    for a in all_l2:
        assert grp[a] == L2_GRP, f"L2 alias {a} grp={grp.get(a)} != {L2_GRP}"
    for a in all_l3:
        assert grp[a] == L3_GRP, f"L3 alias {a} grp={grp.get(a)} != {L3_GRP}"
    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if a in all_l1:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == all_l1[a]
        elif a in all_l2:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == all_l2[a]
        elif a in all_l3:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == all_l3[a]

    # 1b. Verify Sony's 0x3df8d40 (grp -> didx) table used by ENTER commit_alias (0x1b6ec5c) for ALL 3 leaves!
    grp_to_didx = {}
    for k in range(1425):
        g_id, d_id = struct.unpack_from("<II", appfw.buf, 0x3DF8D40 + 8 * k)
        grp_to_didx[g_id] = d_id
    assert grp_to_didx.get(L1_GRP) == L1_DIDX, f"0x3df8d40 L1 mismatch: {grp_to_didx.get(L1_GRP)} != {L1_DIDX}"
    assert grp_to_didx.get(L2_GRP) == L2_DIDX, f"0x3df8d40 L2 mismatch: {grp_to_didx.get(L2_GRP)} != {L2_DIDX}"
    assert grp_to_didx.get(L3_GRP) == L3_DIDX, f"0x3df8d40 L3 mismatch: {grp_to_didx.get(L3_GRP)} != {L3_DIDX}"

    # 2. Verify Leaf 1, Leaf 2 & Leaf 3 stock invariants (+ prove 0 live row-array sharers for L3!)
    l3_rb_users = []
    for off in range(0x51C1858, 0x51C7168, 16):
        d_id, _ = struct.unpack("<QQ", appfw.at(off, 16))
        l_va = appfw.relative.get(off + 8, 0)
        if l_va and appfw.relative.get(l_va + 0x58, 0) == L3_ROWS_BASE:
            l3_rb_users.append((d_id, l_va, appfw.u16(l_va + 0x3E)))
    assert l3_rb_users == [(L3_DIDX, L3_VA, 0)], f"L3 rbase shared! {l3_rb_users}"

    for lva, rbase, exp_nr, exp_sid, exp_ev, exp_scr, exp_modes, exp_m90, has_crel in [
        (L1_VA, L1_ROWS_BASE, 12, L1_SID, (0x20000001, 0x20000001), (0x02E1, 0x04B7), b"\x01\x01\x00\x00", b"\x01", False),
        (L2_VA, L2_ROWS_BASE, 10, L2_SID, (0x20000001, 0x20000001), (0x02E1, 0x04B7), b"\x01\x01\x00\x00", b"\x00", True),
        (L3_VA, L3_ROWS_BASE, 48, L3_SID, (0x02160030, 0x02160031), (0x02E1, 0x00D4), b"\x00\x01\x01\x00", b"\x00", True),
    ]:
        assert appfw.in_relro(lva, LEAF_BYTES)
        assert (appfw.u32(lva + 0x18), appfw.u32(lva + 0x1C)) == exp_ev
        assert (appfw.u32(lva + 0x20), appfw.u32(lva + 0x24)) == exp_scr
        assert appfw.at(lva + 0x28, 4) == exp_modes and appfw.u16(lva + 0x3E) == 0
        assert appfw.u32(lva + 0x54) == exp_nr and appfw.relative[lva + 0x58] == rbase
        assert appfw.u32(lva + 0x64) == exp_sid
        assert appfw.at(lva + 0x90, 1) == exp_m90
        if has_crel:
            assert (lva + 0x88) in appfw.relative
        else:
            assert (lva + 0x88) not in appfw.relocated and appfw.at(lva + 0x88, 8) == b"\x00" * 8

    # 3. Verify 100%-exclusive dead event donors, event_array uniqueness & 34 LiveView shooting-screen hits!
    for ev_leaf, ev_mid, ev_arr, ev_on, ev_off in [
        (L1_EV_DONOR_LEAF, L1_EV_DONOR_MID, L1_EV_ARR_VA, L1_EV_ON, L1_EV_OFF),
        (L2_EV_DONOR_LEAF, L2_EV_DONOR_MID, L2_EV_ARR_VA, L2_EV_ON, L2_EV_OFF),
        (L3_EV_DONOR_LEAF, L3_EV_DONOR_MID, L3_EV_ARR_VA, L3_EV_ON, L3_EV_OFF),
    ]:
        assert appfw.u16(ev_leaf + 0x3E) == 0
        assert appfw.u32(ev_leaf + 0x18) == ev_on and appfw.u32(ev_leaf + 0x1C) == ev_off
        assert struct.unpack_from("<IIII", appfw.buf, ev_arr) == (ev_on, ev_mid, ev_off, ev_mid)
        cnt_on = cnt_off = 0
        for off in range(0x3DE02E8, 0x3DE02E8 + 5000 * 8, 8):
            ev, _ = struct.unpack_from("<II", appfw.buf, off)
            if ev == ev_on:
                cnt_on += 1
            elif ev == ev_off:
                cnt_off += 1
        assert cnt_on == 1 and cnt_off == 1, f"Non-unique event pair 0x{ev_on:x}/0x{ev_off:x}: ({cnt_on},{cnt_off})"
        shoot_hits = appfw.buf[0x50D0000:0x51A6000].count(struct.pack("<I", ev_on))
        assert shoot_hits >= 30, f"Event 0x{ev_on:x} missing from LiveView shooting dispatch tables ({shoot_hits})"

    # 4. Verify Custom Key Group Tab 0 > G12 Marker Display (0x3e50658) & zeroed slot[2..4]
    assert struct.unpack_from("<I", appfw.buf, CK_TABLE_VA)[0] == 14
    assert struct.unpack_from("<III", appfw.buf, CK_GRP_VA) == (13, 0x02006055, 2)
    assert appfw.buf[CK_SLOT2_VA : CK_SLOT2_VA + 0x110] == b"\x00" * 0x110
    assert appfw.buf[CK_SLOT3_VA : CK_SLOT3_VA + 0x110] == b"\x00" * 0x110
    assert appfw.buf[CK_SLOT4_VA : CK_SLOT4_VA + 0x110] == b"\x00" * 0x110

    # 5. Row scalar patches (+0x1c Stills mode 0->1 where needed, +0x32 col9 0->1, +0x48 iconless, +0x60 val)
    row_sites = []
    guards_d = []
    for base_va, rows_list, exp_sid, exp_modes2, clear_icons in [
        (L1_ROWS_BASE, L1_ROWS, L1_SID, b"\x01\x01", False),
        (L2_ROWS_BASE, L2_ROWS, L2_SID, b"\x01\x01", False),
        (L3_ROWS_BASE, L3_ROWS, L3_SID, b"\x00\x01", True),
    ]:
        for idx, alias, _ in rows_list:
            rva = base_va + idx * ROW_BYTES
            assert appfw.in_relro(rva, ROW_BYTES)
            assert struct.unpack("<ii", appfw.at(rva, 8)) == (alias, alias)
            assert appfw.at(rva + 0x1C, 2) == exp_modes2
            cur_en = appfw.u16(rva + 0x32)
            assert cur_en in (0, 1), f"Unexpected row en9={cur_en} @ 0x{rva:x}"
            assert appfw.u32(rva + 0x64) == exp_sid
            assert appfw.relative[rva + 0x58] == 0x1BF20E0
            guards_d.append((rva, 0, appfw.at(rva, 8), b"", rva - RW_DELTA))
            if exp_modes2 != b"\x01\x01":
                va_m = rva + 0x1C
                assert not (appfw.relocated & set(range(va_m, va_m + 1)))
                row_sites.append((va_m, 1, b"\x00", b"\x01", va_m - RW_DELTA))
            if cur_en == 0:
                va_en = rva + 0x32
                assert not (appfw.relocated & set(range(va_en, va_en + 2)))
                row_sites.append((va_en, 1, b"\x00\x00", b"\x01\x00", va_en - RW_DELTA))
            cur_ic = appfw.at(rva + 0x48, 8)
            if clear_icons:
                if cur_ic != b"\xff" * 8:
                    va_ic = rva + 0x48
                    assert not (appfw.relocated & set(range(va_ic, va_ic + 8)))
                    row_sites.append((va_ic, 1, cur_ic, b"\xff" * 8, va_ic - RW_DELTA))
            else:
                assert cur_ic == b"\xff" * 8
            cur_val = appfw.u32(rva + 0x60)
            if cur_val != idx:
                va_val = rva + 0x60
                assert not (appfw.relocated & set(range(va_val, va_val + 4)))
                row_sites.append((va_val, 1, struct.pack("<I", cur_val), struct.pack("<I", idx), va_val - RW_DELTA))

    row_sites.sort(key=lambda x: x[0])

    # Label slots (kind=2): 44 labels x 2 = 88 slots
    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # Leaf scalar sites (col9 +0x3e activated LAST per leaf!)
    leaf_sites = [
        (L1_VA + 0x18, 1, appfw.at(L1_VA + 0x18, 8), struct.pack("<II", L1_EV_ON, L1_EV_OFF), L1_VA + 0x18 - RW_DELTA),
        (L1_VA + 0x24, 1, appfw.at(L1_VA + 0x24, 4), struct.pack("<I", 0x000000D4),           L1_VA + 0x24 - RW_DELTA),
        (L1_VA + 0x90, 1, appfw.at(L1_VA + 0x90, 1), b"\x00",                                 L1_VA + 0x90 - RW_DELTA),
        (L1_VA + 0x3E, 1, appfw.at(L1_VA + 0x3E, 2), struct.pack("<H", 1),                    L1_VA + 0x3E - RW_DELTA),

        (L2_VA + 0x18, 1, appfw.at(L2_VA + 0x18, 8), struct.pack("<II", L2_EV_ON, L2_EV_OFF), L2_VA + 0x18 - RW_DELTA),
        (L2_VA + 0x24, 1, appfw.at(L2_VA + 0x24, 4), struct.pack("<I", 0x000000D4),           L2_VA + 0x24 - RW_DELTA),
        (L2_VA + 0x54, 1, appfw.at(L2_VA + 0x54, 4), struct.pack("<I", len(L2_ROWS)),         L2_VA + 0x54 - RW_DELTA),
        (L2_VA + 0x3E, 1, appfw.at(L2_VA + 0x3E, 2), struct.pack("<H", 1),                    L2_VA + 0x3E - RW_DELTA),

        (L3_VA + 0x18, 1, appfw.at(L3_VA + 0x18, 8), struct.pack("<II", L3_EV_ON, L3_EV_OFF), L3_VA + 0x18 - RW_DELTA),
        (L3_VA + 0x28, 1, appfw.at(L3_VA + 0x28, 1), b"\x01",                                 L3_VA + 0x28 - RW_DELTA),
        (L3_VA + 0x54, 1, appfw.at(L3_VA + 0x54, 4), struct.pack("<I", len(L3_ROWS)),         L3_VA + 0x54 - RW_DELTA),
        (L3_VA + 0x60, 1, appfw.at(L3_VA + 0x60, 4), b"\xff\xff\xff\xff",                     L3_VA + 0x60 - RW_DELTA),
        (L3_VA + 0x3E, 1, appfw.at(L3_VA + 0x3E, 2), struct.pack("<H", 1),                    L3_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites:
        assert ob != nb and not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d += [
        (L1_VA + 0x10, 0, appfw.at(L1_VA + 0x10, 8),  b"", L1_VA + 0x10 - RW_DELTA),
        (L1_VA + 0x60, 0, appfw.at(L1_VA + 0x60, 16), b"", L1_VA + 0x60 - RW_DELTA),
        (L2_VA + 0x10, 0, appfw.at(L2_VA + 0x10, 8),  b"", L2_VA + 0x10 - RW_DELTA),
        (L2_VA + 0x60, 0, appfw.at(L2_VA + 0x60, 16), b"", L2_VA + 0x60 - RW_DELTA),
        (L3_VA + 0x10, 0, appfw.at(L3_VA + 0x10, 8),  b"", L3_VA + 0x10 - RW_DELTA),
        (L3_VA + 0x64, 0, appfw.at(L3_VA + 0x64, 12), b"", L3_VA + 0x64 - RW_DELTA),
    ]
    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    # seg0 (.rodata): ELF guard + Tab 0 G12 Marker Display slot[2..4] + cnt 2->5 LAST!
    pb_s0 = [
        (0x000000,     0, appfw.buf[:16],                            b""),
        (CK_TABLE_VA,  0, appfw.buf[CK_TABLE_VA : CK_TABLE_VA + 4],  b""),
        (CK_GRP_VA,    0, appfw.buf[CK_GRP_VA : CK_GRP_VA + 8],      b""),
        (CK_SLOT2_VA,  1, b"\x00\x00\x00\x00",                       struct.pack("<I", L1_DIDX)),
        (CK_COL9_2_VA, 1, b"\x00" * 14,                              CK_KEY_MASK),
        (CK_SLOT3_VA,  1, b"\x00\x00\x00\x00",                       struct.pack("<I", L2_DIDX)),
        (CK_COL9_3_VA, 1, b"\x00" * 14,                              CK_KEY_MASK),
        (CK_SLOT4_VA,  1, b"\x00\x00\x00\x00",                       struct.pack("<I", L3_DIDX)),
        (CK_COL9_4_VA, 1, b"\x00" * 14,                              CK_KEY_MASK),
        (CK_CNT_VA,    1, struct.pack("<I", 2),                      struct.pack("<I", 5)),
    ]
    s0_spans = sorted((a, len(ob)) for a, _, ob, _ in pb_s0)
    for (a, la), (b, _) in zip(s0_spans, s0_spans[1:]):
        assert a + la <= b, f"pb_s0 overlap: 0x{a:x}+{la} vs 0x{b:x}"
    for a, k, ob, nb in pb_s0:
        assert appfw.buf[a : a + len(ob)] == ob, f"pb_s0 stock mismatch @ 0x{a:x}"
        assert not (appfw.relocated & set(range(a, a + len(ob))))
        if k == 1:
            assert len(ob) == len(nb) and ob != nb

    # 44 pointers in appFw.so PT_GNU_RELRO
    ptr_specs = [
        (L1_VA + 0x70, "cond",         True),
        (L1_VA + 0x78, "get",          True),
        (L1_VA + 0x80, "set",          True),
        (L1_VA + 0x88, "commit",       False),
        (L1_VA + 0xA8, "avail",        True),
        (L2_VA + 0x70, "cond",         True),
        (L2_VA + 0x78, "matte_get",    True),
        (L2_VA + 0x80, "matte_set",    True),
        (L2_VA + 0x88, "matte_commit", True),
        (L2_VA + 0xA8, "avail",        True),
        (L3_VA + 0x70, "cond",         True),
        (L3_VA + 0x78, "grid_get",     True),
        (L3_VA + 0x80, "grid_set",     True),
        (L3_VA + 0x88, "grid_commit",  True),
        (L3_VA + 0xA8, "avail",        True),
    ]
    for idx, _, _ in L1_ROWS:
        ptr_specs.append((L1_ROWS_BASE + idx * ROW_BYTES + 0x98, "avail", True))
    for idx, _, _ in L2_ROWS:
        ptr_specs.append((L2_ROWS_BASE + idx * ROW_BYTES + 0x98, "avail", True))
    for idx, _, _ in L3_ROWS:
        ptr_specs.append((L3_ROWS_BASE + idx * ROW_BYTES + 0x98, "avail", True))

    ptrs = []
    for va, role, is_rel in ptr_specs:
        assert (va & 7) == 0 and appfw.in_relro(va, 8)
        if is_rel:
            assert va in appfw.relative
            old_t = appfw.relative[va]
        else:
            assert va not in appfw.relocated and appfw.at(va, 8) == b"\x00" * 8
            old_t = 0
        ptrs.append((va, va - RW_DELTA, old_t, role))

    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"pb_ds/ptr overlap: 0x{a:x}+{la} vs 0x{b:x}"
    for a, _, ob, _, _ in pb_ds:
        assert not (appfw.relocated & set(range(a, a + len(ob)))), f"pb_ds reloc overlap @ 0x{a:x}"

    # 6 RB-tree rebindings in 0x7603030 (ZERO 0x7602f70 rebinds — all 29 rows are native!)
    pb_trees = [
        (0x7603030, L1_EV_ON,  L1_EV_DONOR_MID, L1_GRP),
        (0x7603030, L1_EV_OFF, L1_EV_DONOR_MID, L1_GRP),
        (0x7603030, L2_EV_ON,  L2_EV_DONOR_MID, L2_GRP),
        (0x7603030, L2_EV_OFF, L2_EV_DONOR_MID, L2_GRP),
        (0x7603030, L3_EV_ON,  L3_EV_DONOR_MID, L3_GRP),
        (0x7603030, L3_EV_OFF, L3_EV_DONOR_MID, L3_GRP),
    ]
    return pb_s0, pb_ds, ptrs, pb_trees


def run_host_tests(pool_txt: str):
    blk_src  = _src_file("frame_guides_block.c").read_text(encoding="utf8")
    core_h   = _src_file("frame_guides_core.h").read_text(encoding="utf8")
    test_src = _src_file("test_frame_guides_v1.c").read_text(encoding="utf8")
    audit_zero_nvram_text(blk_src, "frame_guides_block.c")
    audit_zero_nvram_text(core_h, "frame_guides_core.h")
    audit_zero_nvram_text(pool_txt, "frame_guides_pool.h")
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "frame_guides_core.h").write_text(core_h, encoding="utf8", newline="\n")
        (td / "frame_guides_pool.h").write_text(pool_txt, encoding="ascii", newline="\n")
        (td / "frame_guides_block.c").write_text(blk_src, encoding="utf8", newline="\n")
        (td / "test_frame_guides_v1.c").write_text(test_src, encoding="utf8", newline="\n")
        exe = _paths.host_exe(td / "test_frame_guides_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-DHOST_TEST", str(td / "test_frame_guides_v1.c"), "-o", str(exe)])
        out = run([str(exe)])
        print(" ", out.strip())
        assert "ALL " in out and "HOST ASSERTIONS PASSED" in out


def compile_and_audit_pic_block(pool_txt: str):
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "frame_guides_core.h").write_bytes(_src_file("frame_guides_core.h").read_bytes())
        (td / "frame_guides_block.c").write_bytes(_src_file("frame_guides_block.c").read_bytes())
        (td / "frame_guides_pool.h").write_text(pool_txt, encoding="ascii", newline="\n")
        (td / "link.ld").write_text(
            "ENTRY(fg_avail)\nSECTIONS {\n  . = 0;\n"
            "  .text : { KEEP(*(.text.0hdr)) KEEP(*(.text.1avail)) *(.text*) *(.rodata*) }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n}\n",
            encoding="ascii", newline="\n",
        )
        obj, elf, raw_bin = td / "blk.o", td / "blk.elf", td / "blk.bin"
        cflags = [
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-Os", "-mcmodel=tiny",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fPIE", "-fno-plt",
            "-ffixed-x18", "-fno-asynchronous-unwind-tables",
            "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
        ]
        run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "frame_guides_block.c"), "-o", str(obj)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
             f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", str(obj), "-o", str(elf)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw_bin)])

        eb = elf.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 0x28)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        syms, funcs = {}, []
        for i in range(e_shnum):
            sh = struct.unpack_from("<IIQQQQIIQQ", eb, e_shoff + i * e_shent)
            nm_end = eb.index(b"\x00", shstr_off + sh[0])
            sname = eb[shstr_off + sh[0] : nm_end].decode("ascii", "ignore")
            assert sname not in (".data", ".bss", ".got", ".got.plt") and not sname.startswith(".rela"), \
                f"Forbidden section in PIC block: {sname}"
            if sh[1] == 2:
                str_sh = struct.unpack_from("<IIQQQQIIQQ", eb, e_shoff + sh[6] * e_shent)
                for k in range(sh[5] // 24):
                    st_n, st_i, _, _, st_v, st_sz = struct.unpack_from("<IBBHQQ", eb, sh[4] + 24 * k)
                    end = eb.index(b"\x00", str_sh[4] + st_n)
                    nm = eb[str_sh[4] + st_n : end].decode("ascii", "ignore")
                    if nm:
                        syms[nm] = st_v
                    if (st_i & 0xF) == 2 and st_sz > 0:
                        funcs.append((nm, st_v, st_sz))

        raw = bytearray(raw_bin.read_bytes())
        while len(raw) % 8:
            raw.append(0)

        assert syms["H"] == 0
        assert syms["fg_avail"] == 0x40, f"fg_avail must be at 0x40, got 0x{syms['fg_avail']:x}"
        entry_offs = {
            "avail":        syms["fg_avail"],
            "get":          syms["fg_get"],
            "set":          syms["fg_set"],
            "commit":       syms["fg_commit"],
            "cond":         syms["fg_cond"],
            "render":       syms["fg_render_offbitmap"],
            "matte_get":    syms["fg_matte_get"],
            "matte_set":    syms["fg_matte_set"],
            "matte_commit": syms["fg_matte_commit"],
            "grid_get":     syms["fg_grid_get"],
            "grid_set":     syms["fg_grid_set"],
            "grid_commit":  syms["fg_grid_commit"],
        }
        struct.pack_into(
            "<10I", raw, 0x18,
            entry_offs["avail"], entry_offs["get"], entry_offs["set"], entry_offs["commit"],
            entry_offs["grid_get"], len(L1_ROWS), entry_offs["cond"], entry_offs["render"],
            entry_offs["matte_get"], entry_offs["matte_commit"],
        )

        # Strict Capstone PIC & ARMv8.0 Cortex-A53 ISA Audit (also verify 0 floating-point insns!)
        md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
        total_insns = 0
        get_svcs = 0
        neon_insns = 0
        fp_insns = 0
        for fn_name, fva, fsz in funcs:
            insns = list(md.disasm(bytes(raw[fva : fva + fsz]), fva))
            assert sum(ins.size for ins in insns) == fsz, f"Disasm gap in {fn_name}"
            total_insns += len(insns)
            for ins in insns:
                mn = ins.mnemonic.lower()
                assert mn != "adrp", f"Forbidden ADRP in PIC block ({fn_name} @ 0x{ins.address:x})"
                for lse in FORBIDDEN_LSE_PREFIXES:
                    assert not mn.startswith(lse), f"Forbidden ARMv8.1 LSE '{mn}' in {fn_name} @ 0x{ins.address:x}"
                if fn_name in ("fg_get", "fg_matte_get", "fg_grid_get", "fg_render_offbitmap") and mn == "svc":
                    get_svcs += 1
                if mn in ("ld1", "st1", "cmeq", "orr", "uminv") and "v" in ins.op_str:
                    neon_insns += 1
                if mn.startswith(("fadd", "fsub", "fmul", "fdiv", "fsqrt", "scvtf", "ucvtf", "fcvt")):
                    fp_insns += 1
        assert get_svcs == 0, f"Hot getters/render must have 0 svc instructions, found {get_svcs}"
        assert fp_insns == 0, f"Expected 0 floating-point instructions (pure integer geometry), found {fp_insns}"
        audit_zero_nvram_bytes(bytes(raw), "frame_guides_block.bin")
        print(f"  PIC block audited: {len(raw)} B ({len(funcs)} funcs, {total_insns} insns, "
              f"{neon_insns} NEON matte ops, 0 FP, 0 ADRP, 0 LSE, 0 svc in hot paths, 0 NVRAM)")
        return bytes(raw), entry_offs


def build_so_artifacts(pb_s0, pb_ds, pb_ptrs, pb_trees, block_blob, entry_offs):
    OUT_PP.mkdir(parents=True, exist_ok=True)
    OUT_C2.mkdir(parents=True, exist_ok=True)
    OUT_DES.mkdir(parents=True, exist_ok=True)

    lines = [
        f"/* Generated by build_frame_guides_v1.py: {DESIGN} v2 (Wave 15.1 Cinema Frame Guides + Matte + Golden Composition Grids). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_RW_DELTA 0x{RW_DELTA:x}",
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptrs)}",
        f"#define PB_N_TREE {len(pb_trees)}",
        f"#define PB_BLOCK_BYTES {len(block_blob)}",
        "static const struct pb_site pb_s0[PB_N_S0] = {",
    ]
    for off, kind, ob, nb in pb_s0:
        lines.append(f"    {{ 0x{off:07x}, {len(ob):2d}, {kind}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    lines.append("};")
    lines.append("static const struct pb_site pb_ds[PB_N_DS] = {")
    for va, kind, ob, nb, _ in pb_ds:
        lines.append(f"    {{ 0x{va:07x}, {len(ob):2d}, {kind}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    lines.append("};")
    foffs_str = ", ".join(f"0x{foff:07x}" for _, _, _, _, foff in pb_ds)
    lines.append(f"static const volatile u32 pb_ds_foff[PB_N_DS] = {{ {foffs_str} }};")
    lines.append("static const struct pb_ptr pb_ptr[PB_N_PTR] = {")
    for va, foff, old_t, role in pb_ptrs:
        lines.append(f"    {{ 0x{va:07x}, 0x{foff:07x}, 0x{old_t:07x}, 0x{entry_offs[role]:04x} }}, /* {role} */")
    lines.append("};")
    lines.append("static const volatile struct pb_treev pb_trees[PB_N_TREE] = {")
    for tva, key, old_v, new_v in pb_trees:
        lines.append(f"    {{ 0x{tva:07x}, {key}, {old_v}, {new_v} }},")
    lines.append("};")
    lines.append("static const u8 pb_block[PB_BLOCK_BYTES] = {")
    for i in range(0, len(block_blob), 16):
        lines.append("    " + hx(block_blob[i : i + 16]) + ",")
    lines.append("};")
    pb_h = OUT_PP / f"expected_pb_{DESIGN}.h"
    pb_h.write_text("\n".join(lines) + "\n", encoding="utf8", newline="\n")

    doc = {
        "design": DESIGN,
        "version": 2,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "title": "Master 23-Grid Composition Atlas, Dual-Aspect Cinema Frame Guides & NEON Matte (100% RAM-Only, 0 NVRAM, 0 RX cave)",
        "kind": "pb_block",
        "artifact": "appFw.so, RAM only (0 NVRAM writes, 0 appFw RX cave)",
        "generated_by": "build_frame_guides_v1.py",
        "leaf_guides": {
            "leaf_va": f"0x{L1_VA:x}", "didx": f"0x{L1_DIDX:x}", "grp": L1_GRP, "sid": f"0x{L1_SID:x}",
            "rows_base": f"0x{L1_ROWS_BASE:x}", "nrows": len(L1_ROWS),
            "ck_group": "Tab 0 G12 Marker Display (0x3e50658) slot[2]",
            "ck_event_pair": [f"0x{L1_EV_ON:08x}", f"0x{L1_EV_OFF:08x}"],
            "modes": [{"idx": i, "alias": a, "label": t} for i, a, t in L1_ROWS],
        },
        "leaf_matte": {
            "leaf_va": f"0x{L2_VA:x}", "didx": f"0x{L2_DIDX:x}", "grp": L2_GRP, "sid": f"0x{L2_SID:x}",
            "rows_base": f"0x{L2_ROWS_BASE:x}", "nrows": len(L2_ROWS),
            "ck_group": "Tab 0 G12 Marker Display (0x3e50658) slot[3]",
            "ck_event_pair": [f"0x{L2_EV_ON:08x}", f"0x{L2_EV_OFF:08x}"],
            "modes": [{"idx": i, "alias": a, "label": t} for i, a, t in L2_ROWS],
        },
        "leaf_composition_grid": {
            "leaf_va": f"0x{L3_VA:x}", "didx": f"0x{L3_DIDX:x}", "grp": L3_GRP, "sid": f"0x{L3_SID:x}",
            "rows_base": f"0x{L3_ROWS_BASE:x}", "nrows": len(L3_ROWS),
            "ck_group": "Tab 0 G12 Marker Display (0x3e50658) slot[4]",
            "ck_event_pair": [f"0x{L3_EV_ON:08x}", f"0x{L3_EV_OFF:08x}"],
            "modes": [{"idx": i, "alias": a, "label": t} for i, a, t in L3_ROWS],
        },
        "entry_offsets": {k: f"0x{v:x}" for k, v in entry_offs.items()},
        "block_bytes": len(block_blob),
    }
    (OUT_DES / f"{DESIGN}.json").write_text(json.dumps(doc, indent=2) + "\n", encoding="utf8", newline="\n")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-mno-outline-atomics",
        "-fno-vectorize", "-fno-slp-vectorize", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096", "-Wl,-soname,libJit.so",
    ]
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
    shas = {}
    for lv in (36, 37, 38):
        out_so = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{pb_h.as_posix()}"',
                     str(_src_file("frame_guides_loader.c")), "-o", str(out_so)])
        data = out_so.read_bytes()
        audit_zero_nvram_bytes(data, out_so.name)
        assert len(data) <= 65520, f"{out_so.name} exceeds 65,520 B ({len(data)} B)!"
        so_elf = Elf64(out_so)
        assert so_elf.soname() == "libJit.so", f"Wrong DT_SONAME on {out_so.name}: {so_elf.soname()!r}"
        for p_type, p_flags, p_off, p_va, _, p_fsz, _, _ in so_elf.loads:
            if p_flags & 1:
                insns = list(md.disasm(data[p_off : p_off + (p_fsz & ~3)], p_va))
                for idx_i, ins in enumerate(insns):
                    mn = ins.mnemonic.lower()
                    assert not FP_SIMD_REG_RE.search(ins.op_str.lower()), \
                        f"FP/SIMD in loader {out_so.name}: {mn} {ins.op_str} @ 0x{ins.address:x}"
                    for lse in FORBIDDEN_LSE_PREFIXES:
                        assert not mn.startswith(lse), f"LSE {mn} in {out_so.name} @ 0x{ins.address:x}"
                    if lv == 36 and mn == "svc":
                        win = " ".join(f"{x.mnemonic} {x.op_str}" for x in insns[max(0, idx_i - 6) : idx_i])
                        assert "#0x44" not in win and "#68" not in win, f"pwrite64 in Level 36 {out_so.name}: {win}"
        sha = hashlib.sha256(data).hexdigest()
        print(f"  BUILT {out_so.name}: {len(data):,} B (<= 65,520 B), DT_SONAME=libJit.so, 0 FP/SIMD, SHA256={sha}")
        shas[lv] = (sha, len(data))
    return pb_h, shas


def collision_audit(pb_s0, pb_ds, pb_ptrs, pb_trees):
    our_writes = (
        [(off, off + len(ob)) for off, k, ob, _ in pb_s0 if k != 0] +
        [(va, va + len(ob)) for va, k, ob, _, _ in pb_ds if k != 0] +
        [(va, va + 8) for va, _, _, _ in pb_ptrs]
    )
    our_guards = (
        [(off, off + len(ob)) for off, k, ob, _ in pb_s0 if k == 0 and off != 0] +
        [(va, va + len(ob)) for va, k, ob, _, _ in pb_ds if k == 0]
    )
    our_trees = {(tva, key) for tva, key, _, _ in pb_trees}

    RETIRED = {"expected_mp_lcdcycle_c2_v1.h"}
    TEST_CT6 = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    peer_files = (
        list(KIT_PP.glob("expected_pb_*.h")) +
        list(KIT_HELPER.glob("expected_mp_*.h")) +
        list((TEST_CT6 / "helper_pp").glob("expected_pb_*.h")) +
        list((TEST_CT6 / "helper").glob("expected_mp_*.h")) +
        list(OUT_PP.glob("expected_pb_*.h")) +
        list(STAGE_DIR.rglob("expected_mp_*.h")) +
        list(STAGE_DIR.rglob("expected_pb_*.h"))
    )
    checked = 0
    seen_names = set()
    for hp in sorted(set(peer_files)):
        if hp.name == f"expected_pb_{DESIGN}.h" or hp.name in RETIRED:
            continue
        if hp.name in seen_names:
            continue
        seen_names.add(hp.name)
        txt = hp.read_text(encoding="utf8", errors="ignore")
        if '"appFw.so"' not in txt:
            continue
        checked += 1
        for m in re.finditer(r"\{\s*0x([0-9a-fA-F]+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*\{", txt):
            va, ln, k = int(m.group(1), 16), int(m.group(2)), int(m.group(3))
            if va == 0 and k == 0:
                continue
            for ova, oend in our_writes:
                assert max(va, ova) >= min(va + ln, oend), \
                    f"WRITE COLLISION with {hp.name}: peer 0x{va:x}+{ln} (k={k}) vs our write 0x{ova:x}..0x{oend:x}"
            if k != 0:
                for gva, gend in our_guards:
                    assert max(va, gva) >= min(va + ln, gend), \
                        f"GUARD COLLISION with {hp.name}: peer write 0x{va:x}+{ln} vs our guard 0x{gva:x}..0x{gend:x}"
        for m in re.finditer(r"\{\s*0x([0-9a-fA-F]+)[uUlL]*\s*,\s*0x[0-9a-fA-F]+[uUlL]*\s*,\s*0x[0-9a-fA-F]+[uUlL]*\s*,\s*0x[0-9a-fA-F]+[uUlL]*\s*\}", txt):
            va = int(m.group(1), 16)
            for ova, oend in our_writes + our_guards:
                assert max(va, ova) >= min(va + 8, oend), f"PTR COLLISION with {hp.name} at 0x{va:x}"
        for m in re.finditer(r"\{\s*0x([0-9a-fA-F]+)[uUlL]*\s*,\s*(-?\d+|0x[0-9a-fA-F]+)[uUlL]*\s*,\s*-?\d+[uUlL]*\s*,\s*-?\d+[uUlL]*\s*\}", txt):
            tva = int(m.group(1), 16)
            ks = m.group(2)
            key = int(ks, 16) if ks.lower().startswith("0x") else int(ks)
            assert (tva, key) not in our_trees, f"RB-TREE COLLISION with {hp.name}: (0x{tva:x}, {key})"
    print(f"  Cross-module collision audit PASS: 0 overlaps across {checked} peer appFw headers!")


def main():
    print("=== Step 1: Verify Ver. 2.01 appFw.so/libObj.so & Generate Pool ===")
    pool_txt, labels = build_pool_header_text()
    pb_s0, pb_ds, pb_ptrs, pb_trees = build_menu_sites(labels)
    print(f"  Sites verified: s0={len(pb_s0)}, ds={len(pb_ds)}, ptr={len(pb_ptrs)}, tree={len(pb_trees)}, labels={len(labels)}")

    print("=== Step 2: Run Host C Unit Tests (test_frame_guides_v1.c) ===")
    run_host_tests(pool_txt)

    print("=== Step 3: Compile & Capstone-Audit PIC Block ===")
    block_blob, entry_offs = compile_and_audit_pic_block(pool_txt)

    print("=== Step 4: Build & Audit Staged L36/L37/L38 .so Binaries ===")
    _, shas = build_so_artifacts(pb_s0, pb_ds, pb_ptrs, pb_trees, block_blob, entry_offs)

    print("=== Step 5: Cross-Module Collision Audit ===")
    collision_audit(pb_s0, pb_ds, pb_ptrs, pb_trees)

    if not _paths.skip_builder_selftest():
        print("=== Step 6: c2_level_run --selftest on Staged frame_guides_c2_v1 ===")
        import importlib.util
        sys.path.insert(0, str(KIT_CT6))
        spec = importlib.util.spec_from_file_location("c2_level_run", str(KIT_CT6 / "c2_level_run.py"))
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        for lv, (sha, _) in shas.items():
            mod.PINS[(lv, DESIGN)] = sha
        mod.install()
        for lv, (sha, _) in sorted(shas.items()):
            so_bytes = (OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
            mod.R.LIB_SHA256 = sha
            done = mod.R.selftest(so_bytes)
            assert len(done) == 36
            print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")

    print("\n=== STAGED SHA-256 PINS (frame_guides_c2_v1 Wave 31) ===")
    for lv in (36, 37, 38):
        sha, sz = shas[lv]
        print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {sz:,} B')


if __name__ == "__main__":
    main()
