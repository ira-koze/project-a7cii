#!/usr/bin/env python3
"""
build_ultra_hdr_v1.py — Build, Host+QEMU ARM64 Unit-Test, Capstone PIC/ISA Audit,
                        Anti-Leak Proof & c2_level_run Selftest for Project a7C II v33.0:
                        `ultra_hdr_c2_v1` (ISO 21496-1 Ultra HDR Gain Map JPEG + 15MP Night HDR).

SPDX-License-Identifier: GPL-3.0-only

Exclusive Ver. 2.01 Resource Allocation (Claimed #128, 0 Collisions, 0 Live-Leaf Leaks):
  - Donor Leaf : 0x05A12048 (didx=0x0175, grp=370, sid=0x060D, scr20=0x02E1, scr24=0x00F0->0x04B7,
                 nrows=8->6, en9=0->1, sole parent cont cid=0x0173 @ 0x05A5A658 vis4c=0, vis4e=0!)
  - Native Rows: First 6 contiguous native rows 0x05A5CE68..0x05A5D200 (aliases 1289..1294,
                 grp=370 native -> 0 RB-tree rebinds, ic48_lo -> 0xFFFFFFFF iconless!)
  - RX Cave    : 0 B AP RX cave, 0 B CP RX cave!
  - Peer ABI   : 64-byte `'UHDR'` peer struct @ H.data + 0x0080 + 6-arg OffBitmap `e_hook` @ +0x34
  - Toast Bus  : UXMB v1 (`UX_SRC_ULTRA_HDR = 38u`)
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
STAGE_PARENT = _paths.work_dir("build_ultra_hdr_v1")
OUT_DIR      = STAGE_PARENT / "out"

PY           = _paths.PY
APPFW_P      = _paths.APPFW
LIBOBJ_P     = _paths.LIBOBJ
BENCH_DIR    = MOD_ROOT / "qemu-bench"
KIT_CT6      = _paths.CT6_DIR

DESIGN       = "ultra_hdr_c2_v1"
MAGIC        = 0x52444855  # 'UHDR'
RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0
SO_SIZE_CAP  = 65520

# Exclusive 100% Dead-Owner Ver. 2.01 Donor Leaf & 6 Native Contiguous Rows (Claimed #128)
LEAF_VA      = 0x05A12048
LEAF_DIDX    = 0x0175
LEAF_GRP     = 370
LEAF_SID     = 0x060D      # Stock donor SID (collided with raw_video_c2_v1)
PATCHED_SID  = 0x065F      # Wave 45 verified 100% free SID (0 stock leaves in 0x051C1858, 0 peer builders)
LEAF_PARENT  = 0x05A5A658  # cont cid=0x0173 (vis4c=0, vis4e=0)
ROWS_BASE    = 0x05A5CE68
ALIASES      = [1289, 1290, 1291, 1292, 1293, 1294]
ROW_VAS      = {a: ROWS_BASE + i * ROW_BYTES for i, a in enumerate(ALIASES)}

LEAF_TITLE   = "Ultra HDR"
ROW_LABELS   = [
    "Off",
    "Ultra HDR +1.5EV",
    "Ultra HDR +2.0EV",
    "Ultra HDR +3.0EV",
    "Night HDR 15MP",
    "In-Place +2.0EV",
]

# Verified Ver. 2.01 appFw.so & libObj.so VAs
APPFW_DLSYM            = 0x0165E810
APPFW_DLSYM_GOT        = 0x05BC1C10
APPFW_SYSTEM_MODE      = 0x0285F040
APPFW_SYSMODE_OFF      = 0x07E5D428
APPFW_REC_STATUS_MASTER     = 0x0285C1B8
APPFW_REC_STATUS_MASTER_OFF = 0x07E54C20
APPFW_REC_STATUS_FN    = 0x0285C1E0
APPFW_REC_STATUS_OFF   = 0x07E54C38
APPFW_GETTER_STILL_STAT= 0x0285F25C
APPFW_STILL_STAT_OFF   = 0x07E5D5F8
APPFW_DRAW_STATE_B_FN  = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x05B884E0
APPFW_DRAW_STATE_B_OFF = 0x05C1EFE0

LIBOBJ_INST            = 0x00174F78
LIBOBJ_MKTEXT          = 0x0012459C
LIBOBJ_IMPL            = 0x002EC9B8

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
            if p[0] == 1: self.loads.append(p)
            elif p[0] == 2: self.dyn = p
            elif p[0] == 0x6474E552: self.relro = p
        dt = {}
        if self.dyn:
            for k in range(self.dyn[5] // 16):
                tag, val = struct.unpack_from("<qQ", self.buf, self.dyn[2] + 16 * k)
                if tag == 0: break
                dt.setdefault(tag, val)
        self.relocated, self.relative = set(), {}
        if 7 in dt and 8 in dt:
            base_off = self.va_to_off(dt[7])
            for k in range(dt[8] // 24):
                ro, ri, ra = struct.unpack_from("<QQq", self.buf, base_off + 24 * k)
                self.relocated.update(range(ro, ro + 8))
                if (ri & 0xFFFFFFFF) == 0x403: self.relative[ro] = ra
        if 0x17 in dt and 2 in dt:
            base_off = self.va_to_off(dt[0x17])
            for k in range(dt[2] // 24):
                ro, = struct.unpack_from("<Q", self.buf, base_off + 24 * k)
                self.relocated.update(range(ro, ro + 8))

    def va_to_off(self, va: int) -> int:
        for p in self.loads:
            if p[3] <= va < p[3] + p[5]: return p[2] + (va - p[3])
        raise KeyError(hex(va))

    def at(self, va: int, n: int) -> bytes:
        o = self.va_to_off(va); return self.buf[o : o + n]
    def u16(self, va: int) -> int: return struct.unpack("<H", self.at(va, 2))[0]
    def u32(self, va: int) -> int: return struct.unpack("<I", self.at(va, 4))[0]
    def u64(self, va: int) -> int: return struct.unpack("<Q", self.at(va, 8))[0]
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


def assert_getter_bss_va(elf: Elf64, fn_va: int, exp_va: int, name: str):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    insns = list(md.disasm(elf.at(fn_va, 20), fn_va))
    assert len(insns) == 5 and insns[4].mnemonic == "ret", f"{name}: bad getter @ 0x{fn_va:x}"
    regs = {}
    for ins in insns[:4]:
        if ins.mnemonic in ("adrp", "mov"):
            rd, imm_s = [x.strip() for x in ins.op_str.split(",")]
            regs[rd] = int(imm_s.lstrip("#"), 0)
        elif ins.mnemonic == "add":
            parts = [x.strip() for x in ins.op_str.split(",")]
            rd, rn = parts[0], parts[1]
            if parts[2].startswith("#"):
                imm = int(parts[2].lstrip("#"), 0)
                if len(parts) == 4 and parts[3].startswith("lsl #"):
                    imm <<= int(parts[3].split("#")[1], 0)
                regs[rd] = regs[rn] + imm
            else:
                regs[rd] = regs[rn] + regs[parts[2]]
        else:
            raise AssertionError(f"{name}: unexpected insn {ins.mnemonic} {ins.op_str}")
    assert regs.get("x0") == exp_va, f"{name} @ 0x{fn_va:x}: decoded 0x{regs.get('x0', 0):x} != 0x{exp_va:x}"


def audit_obj_zero_abs_relocs(obj_path: Path):
    FORBIDDEN = {257: "R_AARCH64_ABS64", 258: "R_AARCH64_ABS32", 259: "R_AARCH64_ABS16",
                 275: "R_AARCH64_ADR_PREL_PG_HI21", 311: "R_AARCH64_ADR_GOT_PAGE",
                 312: "R_AARCH64_LD64_GOT_LO12_NC", 1025: "R_AARCH64_GLOB_DAT",
                 1026: "R_AARCH64_JUMP_SLOT", 1027: "R_AARCH64_RELATIVE"}
    ALLOWED = {260, 261, 262, 273, 274, 279, 280, 282, 283}
    ob = obj_path.read_bytes()
    e_shoff, = struct.unpack_from("<Q", ob, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", ob, 0x3A)
    shstr_off, = struct.unpack_from("<Q", ob, e_shoff + e_shstr * e_shent + 24)
    sec_names, shdrs = [], []
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, _, sh_off, sh_sz, sh_link, sh_info = struct.unpack_from("<IIQQQQII", ob, sh)
        nm = ob[shstr_off + sh_name : ob.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        sec_names.append(nm); shdrs.append((nm, sh_type, sh_off, sh_sz, sh_link, sh_info))
    bad = []
    reloc_cnt = 0
    for nm, sh_type, sh_off, sh_sz, _, sh_info in shdrs:
        if nm.startswith((".data.rel.ro", ".got", ".data.", ".bss.")) or nm in (".data", ".bss"):
            assert sh_sz == 0, f"FORBIDDEN non-empty section {nm} ({sh_sz} B) in {obj_path.name}"
        if sh_type in (4, 9):
            step = 24 if sh_type == 4 else 16
            for off in range(sh_off, sh_off + sh_sz, step):
                r_off, r_info = struct.unpack_from("<QQ", ob, off)
                rt = r_info & 0xFFFFFFFF
                reloc_cnt += 1
                if rt in FORBIDDEN or rt not in ALLOWED:
                    bad.append((nm, hex(r_off), FORBIDDEN.get(rt, f"r_type_{rt}")))
    assert not bad, f"FORBIDDEN PIC relocations in {obj_path.name}: {bad[:10]}"
    print(f"  Zero-reloc .o audit PASSED ({obj_path.name}): 0 ABS64/RELATIVE/ADRP, 0 .data.rel.ro* ({reloc_cnt} PC-rel relocs)")


def build_pool_header(pool_h: Path):
    assert_getter_bss_va(appfw, APPFW_SYSTEM_MODE,       APPFW_SYSMODE_OFF,           "sysmode")
    assert_getter_bss_va(appfw, APPFW_REC_STATUS_MASTER, APPFW_REC_STATUS_MASTER_OFF, "rec_status_master")
    assert_getter_bss_va(appfw, APPFW_REC_STATUS_FN,     APPFW_REC_STATUS_OFF,        "rec_status_procam")
    assert_getter_bss_va(appfw, APPFW_GETTER_STILL_STAT, APPFW_STILL_STAT_OFF,        "still_stat")

    g_dlsym        = struct.unpack("<4I", appfw.at(APPFW_DLSYM, 16))
    g_inst         = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext       = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_sysmode      = struct.unpack("<5I", appfw.at(APPFW_SYSTEM_MODE, 20))
    g_rec_master   = struct.unpack("<5I", appfw.at(APPFW_REC_STATUS_MASTER, 20))
    g_rec_status   = struct.unpack("<5I", appfw.at(APPFW_REC_STATUS_FN, 20))
    g_still_stat   = struct.unpack("<5I", appfw.at(APPFW_GETTER_STILL_STAT, 20))
    g_draw_state_b = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))

    assert g_dlsym[3] == 0xD61F0220
    assert g_sysmode[4] == 0xD65F03C0
    assert g_rec_master[4] == 0xD65F03C0
    assert g_rec_status[4] == 0xD65F03C0
    assert g_still_stat[4] == 0xD65F03C0
    assert g_draw_state_b[6] == 0xD65F03C0
    assert appfw.relative[APPFW_DRAW_STATE_B_GOT] == APPFW_DRAW_STATE_B_OFF

    # Anti-leak build proof over ALL 1,425 leaves & ALL 112 containers + 8 live tabs
    refs = sorted(ro for ro, ra in appfw.relative.items() if ra == LEAF_VA)
    assert refs == [0x051C2DC0, 0x05A5A6E0], f"Unexpected reloc refs to 0x{LEAF_VA:x}: {[hex(r) for r in refs]}"
    assert appfw.u16(LEAF_PARENT + 0x4C) == 0 and appfw.u16(LEAF_PARENT + 0x4E) == 0, "Parent container not dead!"

    live_tab_leaves = set()
    for t in range(8):
        th = 0x051DF8C8 + t * 0x2B30
        n_grp = appfw.u32(th + 0x04)
        for g in range(min(n_grp, 10)):
            gh = th + 0x08 + g * 0x448
            n_it = appfw.u32(gh + 0x04)
            for j in range(min(n_it, 10)):
                p = appfw.relative.get(gh + 0x08 + j * 8, 0)
                if p: live_tab_leaves.add(p)
    assert LEAF_VA not in live_tab_leaves, f"LIVE TAB LEAK: 0x{LEAF_VA:x}!"

    ec_map = {struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)[0]:
              struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)[1] for k in range(1425)}
    assert ec_map.get(LEAF_GRP) == LEAF_DIDX

    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x03DD2960 + 8 * k)
        if a in ROW_VAS: grp[a] = g
    assert grp == {a: LEAF_GRP for a in ALIASES}, f"Unexpected row group map: {grp}"
    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x051C7168 + 16 * k, 4))
        if a in ROW_VAS: assert appfw.relative[0x051C7168 + 16 * k + 8] == ROW_VAS[a]

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), LEAF_TITLE),
    ]
    for a, txt in zip(ALIASES, ROW_LABELS):
        rva = ROW_VAS[a]
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))
    assert ROW_LABELS[0] == "Off", "Row 0 label must be plain 'Off'!"
    for _, _, ea, eb, txt in labels:
        assert len(txt) < 20 and txt.isascii() and (ea >> 24) == 2 and (eb >> 24) == 2, f"Bad label {txt!r}"

    lines = [
        f"/* Auto-generated by build_ultra_hdr_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). */",
        f"#define UHDR_NLABELS            {len(labels)}u",
        f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT         0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SYSTEM_MODE       0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF       0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_REC_STATUS_MASTER     0x{APPFW_REC_STATUS_MASTER:x}UL",
        f"#define APPFW_REC_STATUS_MASTER_OFF 0x{APPFW_REC_STATUS_MASTER_OFF:x}UL",
        f"#define APPFW_REC_STATUS_FN     0x{APPFW_REC_STATUS_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF    0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define APPFW_GETTER_STILL_STAT 0x{APPFW_GETTER_STILL_STAT:x}UL",
        f"#define APPFW_STILL_STAT_OFF    0x{APPFW_STILL_STAT_OFF:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN   0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT  0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF  0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"static const u32 UHDR_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]         = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_INST[7]          = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]        = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SYSMODE[5]       = {{ {fmt_u32(g_sysmode)} }};",
        f"static const u32 G_REC_STATUS_MASTER[5] = {{ {fmt_u32(g_rec_master)} }};",
        f"static const u32 G_REC_STATUS[5]    = {{ {fmt_u32(g_rec_status)} }};",
        f"static const u32 G_STILL_STAT[5]    = {{ {fmt_u32(g_still_stat)} }};",
        f"static const u32 G_DRAW_STATE_B[7]  = {{ {fmt_u32(g_draw_state_b)} }};",
        f"static const struct uhdr_label_slot UHDR_LABELS[{len(labels)}] = {{",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    print("  Anti-Leak Proof PASSED: leaf 0x05A12048 (didx=0x0175, grp=370) & 6 native rows 1289..1294 exclusive & dead!")
    return labels


def build_sites(labels):
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x04) == 0xFFFFFFFF
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000000F0
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x54) == 8
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE
    assert appfw.u32(LEAF_VA + 0x60) == 0x02004628 and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    for _li in range(1425):
        _lva = appfw.relative.get(0x051C1858 + 16 * _li + 8, 0)
        if _lva:
            assert appfw.u32(_lva + 0x64) != PATCHED_SID, f'Stock leaf 0x{_li:x} uses PATCHED_SID 0x{PATCHED_SID:04x}!'

    guards_d = [
        (LEAF_VA + 0x04, 0, appfw.at(LEAF_VA + 0x04, 4), b"", LEAF_VA + 0x04 - RW_DELTA),
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8), b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 4), b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x28, 0, appfw.at(LEAF_VA + 0x28, 2), b"", LEAF_VA + 0x28 - RW_DELTA),
        (LEAF_VA + 0x68, 0, appfw.at(LEAF_VA + 0x68, 8), b"", LEAF_VA + 0x68 - RW_DELTA),
        (LEAF_VA + 0x90, 0, appfw.at(LEAF_VA + 0x90, 4), b"", LEAF_VA + 0x90 - RW_DELTA),
    ]
    row_sites = []
    for i, a in enumerate(ALIASES):
        rva = ROW_VAS[a]
        assert appfw.in_relro(rva, ROW_BYTES)
        assert appfw.u32(rva) == a and appfw.u32(rva + 4) == a
        assert appfw.u32(rva + 0x0C) == 0xFFFFFFFF and appfw.u32(rva + 0x4C) == 0xFFFFFFFF
        assert appfw.at(rva + 0x1C, 2) == b"\x01\x01"
        assert appfw.u16(rva + 0x32) == 0
        assert appfw.u32(rva + 0x60) == i and appfw.u32(rva + 0x64) == LEAF_SID
        guards_d.append((rva, 0, appfw.at(rva, 8), b"", rva - RW_DELTA))
        guards_d.append((rva + 0x60, 0, appfw.at(rva + 0x60, 4), b"", rva + 0x60 - RW_DELTA))
        row_sites.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))
        row_sites.append((rva + 0x64, 1, struct.pack("<I", LEAF_SID), struct.pack("<I", PATCHED_SID), rva + 0x64 - RW_DELTA))
        # Clear stale donor icon ID at row+0x48 so every row renders crisp iconless text
        ob_ic = appfw.at(rva + 0x48, 4)
        nb_ic = struct.pack("<I", 0xFFFFFFFF)
        assert ob_ic != nb_ic
        row_sites.append((rva + 0x48, 1, ob_ic, nb_ic, rva + 0x48 - RW_DELTA))

    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # Leaf sites: scr24 0x00F0->0x04B7, nrows 8->6, clear leaf icon +0x60 -> 0xFFFFFFFF, en9 0->1 STRICTLY LAST!
    leaf_sites = [
        (LEAF_VA + 0x24, 1, struct.pack("<I", 0x000000F0), struct.pack("<I", 0x000004B7), LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x54, 1, struct.pack("<I", 8),          struct.pack("<I", len(ALIASES)), LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x60, 1, struct.pack("<II", 0x02004628, LEAF_SID), struct.pack("<II", 0xFFFFFFFF, PATCHED_SID), LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, b"\x00\x00",                             struct.pack("<H", 1),                        LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites + row_sites:
        assert appfw.at(va, len(ob)) == ob and ob != nb
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + leaf_sites
    pb_s0 = [
        (0x00000000,            0, appfw.buf[:16], b""),
        (APPFW_DRAW_STATE_B_FN, 0, appfw.at(APPFW_DRAW_STATE_B_FN, 16), b""),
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
        assert a + la <= b, f"pb_ds/ptr self-overlap: 0x{a:x}+{la} vs 0x{b:x}"
    return pb_s0, pb_ds, ptrs


def audit_code_isa(code: bytes, base_va: int, label: str, forbid_adrp: bool):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(code, base_va))
    assert len(insns) * 4 == len(code), f"{label}: undecoded words!"
    adrp_hits, lse_hits, fp_hits = [], [], []
    for ins in insns:
        mn = ins.mnemonic.lower()
        ops = ins.op_str.lower()
        if forbid_adrp and mn == "adrp": adrp_hits.append((hex(ins.address), mn))
        if mn.startswith(FORBIDDEN_LSE_PREFIXES): lse_hits.append((hex(ins.address), f"{mn} {ops}"))
        if FORBIDDEN_FP_SIMD_REG_RE.search(ops): fp_hits.append((hex(ins.address), f"{mn} {ops}"))
    assert not adrp_hits, f"{label}: Forbidden ADRP: {adrp_hits[:8]}"
    assert not lse_hits,  f"{label}: Forbidden LSE: {lse_hits[:8]}"
    assert not fp_hits,   f"{label}: Forbidden FP/SIMD regs: {fp_hits[:8]}"


def audit_so(so_path: Path, level: int, expected_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP, f"{so_path.name} exceeded {SO_SIZE_CAP} B: {len(raw)} B!"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and struct.unpack_from("<H", raw, 18)[0] == 183
    assert DESIGN.encode("ascii") in raw
    if level == 37:
        assert expected_block in raw, f"{so_path.name}: pb_block mismatch!"
    else:
        assert struct.pack("<I", LEAF_VA + 0x3E) in raw

    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2: dyn_off, dyn_sz = p[2], p[5]
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    text_sec = None; init_sz = 0; dynstr_off = 0; dynsym_sec = None
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, _, _, sh_addr, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".text": text_sec = (sh_addr, sh_off, sh_sz)
        elif nm == ".init_array": init_sz = sh_sz
        elif nm == ".dynstr": dynstr_off = sh_off
        elif nm == ".dynsym": dynsym_sec = (sh_off, sh_sz, sh_entsz or 24)
    assert init_sz == 8
    soname_idx = None; needed = []
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0: break
        if tag == 1: needed.append(val)
        if tag == 14: soname_idx = val
    assert not needed, f"{so_path.name}: DT_NEEDED non-empty!"
    soname = raw[dynstr_off + soname_idx : raw.index(b"\x00", dynstr_off + soname_idx)].decode("ascii")
    assert soname == "libJit.so", f"DT_SONAME={soname}"
    undefs = []
    if dynsym_sec:
        o0, sz, esz = dynsym_sec
        for off in range(o0 + esz, o0 + sz, esz):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_shndx == 0:
                nm = raw[dynstr_off + st_name : raw.index(b"\x00", dynstr_off + st_name)].decode("ascii", "ignore")
                if nm: undefs.append(nm)
    assert not undefs, f"{so_path.name}: undef dynsyms {undefs}"
    va0, off0, sz = text_sec
    audit_code_isa(raw[off0 : off0 + sz], va0, f"{so_path.name} .text", forbid_adrp=False)
    if level == 36:
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        insns = list(md.disasm(raw[off0 : off0 + sz], va0))
        for idx, ins in enumerate(insns):
            if ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                for j in range(idx + 1, min(len(insns), idx + 12)):
                    if insns[j].mnemonic in ("svc", "bl"):
                        raise AssertionError(f"Level 36 contains pwrite64 (0x44) at 0x{ins.address:x}!")


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        pool_h = td / "ultra_hdr_pool.h"
        labels = build_pool_header(pool_h)
        pb_s0, pb_ds, ptrs = build_sites(labels)

        for fn in ("ultra_hdr_core.h", "ultra_hdr_block.c", "ultra_hdr_loader.c",
                   "fsys_sd_common.h", "ux_toast_bus.h", "test_ultra_hdr_v1.c"):
            txt = _find_src(fn).read_text(encoding="utf-8")
            audit_clean_and_zero_nvram(txt, fn)
            (td / fn).write_text(txt, encoding="utf-8", newline="\n")

        # 1. Host x86_64 Unit Tests
        host_exe = _paths.host_exe(td / "test_ultra_hdr_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_ultra_hdr_v1.c"), "-o", str(host_exe)])
        host_out = run([str(host_exe)])
        print("  [HOST x86_64]", host_out.strip())
        assert "ALL " in host_out and "UNIT ASSERTIONS PASSED" in host_out

        # 2. WSL2 QEMU AArch64 Cortex-A53 Static Unit Tests
        if not _paths.skip_qemu():
            if str(BENCH_DIR) not in sys.path: sys.path.insert(0, str(BENCH_DIR))
            import layer1_qemu_harness as L1  # type: ignore
            qemu_bin, _ = L1.ensure_guest_binaries(PY)
            a64_bin = td / "test_ultra_hdr_v1_a64"
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
                 "-Wall", "-Wextra", "-Werror", "-I", str(td),
                 str(td / "test_ultra_hdr_v1.c"), "-o", str(a64_bin)])
            qemu_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin)])
            print("  [QEMU AARCH64]", qemu_out.strip())
            assert "ALL " in qemu_out and "UNIT ASSERTIONS PASSED" in qemu_out

        # 3. Freestanding ARM64 Cortex-A53 Pure-Integer PIC Block
        (td / "link.ld").write_text(
            "ENTRY(uhdr_avail)\nSECTIONS {\n  . = 0;\n"
            "  .text : {\n    KEEP(*(.text.0hdr))\n    . = 0x40;\n    KEEP(*(.text.1avail))\n"
            "    *(.text*)\n    . = ALIGN(16);\n    __rodata_start = .;\n    *(.rodata*)\n  }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n}\n",
            encoding="ascii",
        )
        cflags = [
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics",
            "-mgeneral-regs-only", "-Oz", "-mcmodel=tiny",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize", "-fno-unroll-loops",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
            "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
            "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
            "-ffunction-sections", "-fdata-sections", "-Wall", "-Wextra", "-Werror", "-I", str(td),
        ]
        obj = td / "uhdr.o"; elf = td / "uhdr.elf"; raw_bin = td / "uhdr.bin"
        run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "ultra_hdr_block.c"), "-o", str(obj)])
        audit_obj_zero_abs_relocs(obj)
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
             f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
             "-Wl,-u,uhdr_avail", "-Wl,-u,uhdr_cond", "-Wl,-u,uhdr_get", "-Wl,-u,uhdr_set",
             "-Wl,-u,uhdr_commit", "-Wl,-u,uhdr_worker_main", "-Wl,-u,uhdr_render_offbitmap",
             str(obj), "-o", str(elf)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw_bin)])

        eb = elf.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 0x28)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = ("uhdr_avail", "uhdr_cond", "uhdr_get", "uhdr_set", "uhdr_commit",
                "uhdr_worker_main", "uhdr_render_offbitmap", "__rodata_start")
        syms, sym_sz = {}, {}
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
                    if snm in want: syms[snm] = st_val; sym_sz[snm] = st_size
        assert syms["uhdr_avail"] == 0x40
        code = bytearray(raw_bin.read_bytes())
        struct.pack_into("<IIIIIIII", code, 0x18,
                         syms["uhdr_avail"], syms["uhdr_get"], syms["uhdr_set"], syms["uhdr_commit"],
                         syms["uhdr_cond"], len(ALIASES), syms["uhdr_worker_main"], syms["uhdr_render_offbitmap"])
        ro_start = syms["__rodata_start"]
        audit_code_isa(bytes(code[0x40:ro_start]), 0x40, "ultra_hdr PIC .text", forbid_adrp=True)
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0, gsz = syms["uhdr_get"], sym_sz["uhdr_get"]
        bad_get = [f"{i.mnemonic} {i.op_str}" for i in md.disasm(bytes(code[g0:g0+gsz]), g0)
                   if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_get, f"uhdr_get() must be lock-free: {bad_get}"
        for off in range(ro_start, len(code) - 3, 4):
            w, = struct.unpack_from("<I", code, off)
            assert w not in FORBIDDEN_NVRAM_U32 and (w & 0xFFFF0000) != 0x02CF0000
        block = bytes(code)
        str_ptrs = []
        for off in range(0x40, len(block) - 7, 8):
            val, = struct.unpack_from("<Q", block, off)
            if 0x40 <= val < len(block):
                end = block.find(b"\x00", val)
                if end != -1 and 2 <= end - val <= 64 and all(32 <= b < 127 for b in block[val:end]):
                    str_ptrs.append((hex(off), hex(val), block[val:end].decode("ascii")))
        assert not str_ptrs, f"FORBIDDEN unrelocated internal string pointers in pb_block: {str_ptrs[:8]}"
        print(f"  Capstone PIC audit PASSED: 0 ADRP, 0 LSE, 0 FP/SIMD, 0 NVRAM, 0 Section-1B ptrs, lock-free uhdr_get ({gsz} B), block={len(block)} B")

        # 4. Emit expected_pb_ultra_hdr_c2_v1.h
        off_of = {"cond": syms["uhdr_cond"], "get": syms["uhdr_get"], "set": syms["uhdr_set"],
                  "commit": syms["uhdr_commit"], "avail": syms["uhdr_avail"]}
        pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]
        blk_sha = hashlib.sha256(block).hexdigest()
        app_sha = hashlib.sha256(appfw.buf).hexdigest()
        out = [
            f"/* Generated by build_ultra_hdr_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, appFw.so {app_sha[:16]}...). */",
            f'#define PB_DESIGN "{DESIGN}"',
            '#define PB_LIB "appFw.so"',
            f"#define PB_N_S0 {len(pb_s0)}",
            f"#define PB_N_DS {len(pb_ds)}",
            f"#define PB_N_PTR {len(pb_ptr)}",
            "#define PB_N_TREE 0",
            "#define PB_MAX 128",
            f"static const struct pb_site pb_s0[{len(pb_s0)}] = {{",
        ]
        for va, k, ob, nb in pb_s0:
            out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
        out.append("};")
        out.append(f"static const struct pb_site pb_ds[{len(pb_ds)}] = {{")
        for va, k, ob, nb, _ in pb_ds:
            out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
        out.append("};")
        out.append(f"static const volatile u32 pb_ds_foff[{len(pb_ds)}] = {{ " + ", ".join(f"0x{e[4]:x}" for e in pb_ds) + " };")
        out.append(f"static const struct pb_ptr pb_ptr[{len(pb_ptr)}] = {{")
        for va, foff, old_t, bo in pb_ptr:
            out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{old_t:x}, 0x{bo:x} }},")
        out.append("};")
        out.append(f"#define PB_BLOCK_BYTES {len(block)}UL")
        out.append(f"static const u8 pb_block[{len(block)}] = {{ /* sha256 {blk_sha[:16]} */")
        for i in range(0, len(block), 16):
            out.append("    " + hx(block[i : i + 16]) + ",")
        out.append("};")
        hdr_path = OUT_DIR / f"expected_pb_{DESIGN}.h"
        hdr_path.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")

        # 5. Build Levels 36/37/38 .so
        pins = {}
        for lv in (36, 37, 38):
            so_path = OUT_DIR / f"libJit_c2_level{lv}_{DESIGN}.so"
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
                 "-mgeneral-regs-only", "-mno-implicit-float", "-mno-outline-atomics",
                 "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
                 "-shared", "-nostdlib", "-ffreestanding", "-fno-builtin", "-Oz", "-fno-plt", "-fno-stack-protector",
                 "-fno-asynchronous-unwind-tables", "-fvisibility=hidden",
                 "-Wall", "-Wextra", "-Werror", f"-DLEVEL={lv}",
                 f'-DPB_H="{hdr_path.resolve().as_posix()}"',
                 "-Wl,--soname=libJit.so", "-Wl,--gc-sections", "-Wl,-s", "-Wl,--build-id=none",
                 str(td / "ultra_hdr_loader.c"), "-o", str(so_path)])
            audit_so(so_path, lv, block)
            raw = so_path.read_bytes()
            sha = hashlib.sha256(raw).hexdigest()
            pins[lv] = (sha, len(raw))
            print(f"  Built {so_path.name}: {len(raw):5d} B (headroom {SO_SIZE_CAP - len(raw):5d} B), SHA256={sha}")

        # 6. c2_level_run --selftest x 3
        if not _paths.skip_builder_selftest():
            if str(KIT_CT6) not in sys.path: sys.path.insert(0, str(KIT_CT6))
            spec = importlib.util.spec_from_file_location("c2_level_run", str(KIT_CT6 / "c2_level_run.py"))
            mod = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(mod)
            for lv, (sha, _) in pins.items(): mod.PINS[(lv, DESIGN)] = sha
            mod.install()
            for lv, (sha, _) in sorted(pins.items()):
                so_bytes = (OUT_DIR / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
                mod.R.LIB_SHA256 = sha
                done = mod.R.selftest(so_bytes)
                assert len(done) == 36, f"Level {lv} selftest {len(done)} != 36"
                print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")

        manifest = {
            "design": DESIGN, "magic": f"0x{MAGIC:08x}", "leaf_va": f"0x{LEAF_VA:08x}",
            "didx": f"0x{LEAF_DIDX:04x}", "grp": LEAF_GRP, "sid": f"0x{LEAF_SID:04x}",
            "aliases": ALIASES, "ux_src": 38, "rx_cave_bytes": 0, "nvram_writes": 0,
            "peer_data_off": "0x0080", "e_hook_off": "0x0034",
            "pic_block_bytes": len(block), "pic_block_sha256": blk_sha,
            "levels": {str(lv): {"bytes": sz, "sha256": sha} for lv, (sha, sz) in pins.items()},
        }
        (OUT_DIR / f"{DESIGN}_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        print(f"=== {DESIGN} COMPLETE ===")


if __name__ == "__main__":
    main()
