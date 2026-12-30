#!/usr/bin/env python3
"""
build_cinema_textures_v1.py — Build, Host-Test, WSL2-QEMU-AArch64-Test, Capstone-Audit,
                              Collision-Check & Selftest Wave 25 Track A Deliverable 1:
                              ARRI-Style Optical Cinema Textures (`cinema_textures_c2_v1`,
                              Levels 36/37/38, 0 B RX cave, 0 NVRAM, Pure `sen_dma_transfer`).
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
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


def _resolve_mod_root() -> Path:
    return _paths.MOD_ROOT


STAGE_DIR   = _paths.work_dir("build_cinema_textures_v1")
BUILD_ROOT  = STAGE_DIR
COMMON_DIR  = _paths.SRC_DIR
OUT_ROOT    = BUILD_ROOT / "out"
OUT_C2      = OUT_ROOT / "helper_c2"
OUT_PP      = OUT_ROOT / "helper_pp"
OUT_DESIGNS = OUT_ROOT / "designs"
MOD_ROOT    = _paths.MOD_ROOT
PY          = _paths.PY
DEV         = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P     = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P    = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
LIBSEN_P    = DEV / "nflasha15_unpacked" / "lib" / "libsencore.so"

KIT_TOOLS   = _paths.UPSTREAM_DIR / "windows" / "tools"
TEST_TOOLS  = _paths.UPSTREAM_DIR / "windows" / "tools"

DESIGN      = "cinema_textures_c2_v1"
MAGIC       = 0x58455443  # 'CTEX'
RW_DELTA    = 0x10000
LEAF_BYTES  = 0xC0
ROW_BYTES   = 0xB8
DATA_WORDS  = 24

# Canonical Ver. 2.01 zero-collision, exclusive-row dead donor leaf (en9 == 0, grp < 1425, 6 native iconless rows)
LEAF_VA     = 0x059C1C90
LEAF_DIDX   = 0x0454
LEAF_GRP    = 1095
LEAF_SID    = 0x0811
ROWS_BASE   = 0x059861A0
ALIASES     = [3405, 3406, 3407, 3408, 3409, 3410]
ROW_VAS     = {a: ROWS_BASE + idx * ROW_BYTES for idx, a in enumerate(ALIASES)}
LEAF_TITLE  = "Cinema Textures"
LABELS_TXT  = [
    "Off",
    "G733 Organic 500T",
    "P180 Soft Pro-Mist",
    "D210 Deep Contrast",
    "S16 Fine Grain",
    "Restore Now",
]

# Verified Ver. 2.01 offsets
APPFW_DLSYM            = 0x165E810
APPFW_SYSTEM_MODE      = 0x285F040
APPFW_SYSMODE_OFF      = 0x7E5D428
APPFW_REC_STAT_FN      = 0x285C1E0
APPFW_REC_STAT_OFF     = 0x7E54C38
APPFW_DRAW_STATE_B_FN  = 0x1E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x5B884E0
APPFW_DRAW_STATE_B_OFF = 0x5C1EFE0
APPFW_SCRMGR_PTR       = 0x75B1BB0
APPFW_PID_40F3         = 0x34CD848
APPFW_IPC_SEQ_FN       = 0x352D794
APPFW_CL_VAL_FN        = 0x286964C
APPFW_CL_VAL_OFF       = 0x7E70598
APPFW_CL_CTR_TBL_FN    = 0x287EEB0
APPFW_CL_CTR_TBL_OFF   = 0x7EAD048

LIBOBJ_INST            = 0x0174F78
LIBOBJ_MKTEXT          = 0x012459C
LIBOBJ_IMPL            = 0x02EC9B8

LIBSC_ALLOC            = 0x00EDA0
LIBSC_FREE             = 0x00EFA4
LIBSC_CCACHE           = 0x013B9C
LIBSC_XFER             = 0x013D90
LIBSC_MIN_RX           = 0x014000

NVRAM_BLACKLIST = {
    0x36830A8, 0x250BB00, 0x26191E4, 0x2619264, 0x2619404,
    0x26199C8, 0x2619A3C, 0x2619AB0, 0x2619370, 0x1C00A04, 0x25704FC,
    0x165EB40, 0x165F290, 0x165F610, 0x35AA890, 0x35AA8A8,
}
LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)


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

    def u64(self, va: int) -> int:
        return struct.unpack("<Q", self.at(va, 8))[0]

    def u32(self, va: int) -> int:
        return struct.unpack("<I", self.at(va, 4))[0]

    def u16(self, va: int) -> int:
        return struct.unpack("<H", self.at(va, 2))[0]

    def in_relro(self, va: int, n: int) -> bool:
        return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]


appfw  = Elf64(APPFW_P)
libobj = Elf64(LIBOBJ_P)
libsen = Elf64(LIBSEN_P)


def run(cmd, cwd=None):
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    return hx(b.ljust(16, b"\x00"))


def fmt_u32(ws) -> str:
    return ", ".join(f"0x{w:08x}u" for w in ws)


def build_pool_header(pool_h: Path):
    g_dlsym        = struct.unpack("<4I", appfw.at(APPFW_DLSYM, 16))
    g_inst         = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext       = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_sysmode      = struct.unpack("<5I", appfw.at(APPFW_SYSTEM_MODE, 20))
    g_rec_status   = struct.unpack("<5I", appfw.at(APPFW_REC_STAT_FN, 20))
    g_draw_state_b = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))
    g_pid_40f3     = struct.unpack("<8I", appfw.at(APPFW_PID_40F3, 32))
    g_ipc_seq      = struct.unpack("<8I", appfw.at(APPFW_IPC_SEQ_FN, 32))
    g_cl_val       = struct.unpack("<5I", appfw.at(APPFW_CL_VAL_FN, 20))
    g_cl_ctr       = struct.unpack("<5I", appfw.at(APPFW_CL_CTR_TBL_FN, 20))
    g_sc_alloc     = struct.unpack("<8I", libsen.at(LIBSC_ALLOC, 32))
    g_sc_free      = struct.unpack("<8I", libsen.at(LIBSC_FREE, 32))
    g_sc_ccache    = struct.unpack("<8I", libsen.at(LIBSC_CCACHE, 32))
    g_sc_xfer      = struct.unpack("<8I", libsen.at(LIBSC_XFER, 32))

    assert g_dlsym[3] == 0xD61F0220
    assert g_sysmode[4] == 0xD65F03C0
    assert g_rec_status[4] == 0xD65F03C0
    assert g_cl_val[4] == 0xD65F03C0
    assert g_cl_ctr[4] == 0xD65F03C0
    assert appfw.relative[APPFW_DRAW_STATE_B_GOT] == APPFW_DRAW_STATE_B_OFF

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C,
         appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), LEAF_TITLE),
    ]
    for a, txt in zip(ALIASES, LABELS_TXT):
        rva = ROW_VAS[a]
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))

    for va_a, va_b, ea, eb, txt in labels:
        assert len(txt) < 24 and txt.isascii(), f"Bad label: {txt!r}"
        assert (ea >> 24) == 2 and (eb >> 24) == 2, (hex(ea), hex(eb))

    lines = [
        f"/* Auto-generated by build_cinema_textures_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). */",
        f"#define TEX_MAGIC               0x{MAGIC:08x}u",
        f"#define TEX_NLABELS             {len(labels)}u",
        f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_SYSTEM_MODE       0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF       0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_REC_STATUS_FN     0x{APPFW_REC_STAT_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF    0x{APPFW_REC_STAT_OFF:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN   0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT  0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF  0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR        0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_PID_40F3          0x{APPFW_PID_40F3:x}UL",
        f"#define APPFW_IPC_SEQ_FN        0x{APPFW_IPC_SEQ_FN:x}UL",
        f"#define APPFW_CL_VAL_FN         0x{APPFW_CL_VAL_FN:x}UL",
        f"#define APPFW_CL_VAL_OFF        0x{APPFW_CL_VAL_OFF:x}UL",
        f"#define APPFW_CL_CTR_TBL_FN     0x{APPFW_CL_CTR_TBL_FN:x}UL",
        f"#define APPFW_CL_CTR_TBL_OFF    0x{APPFW_CL_CTR_TBL_OFF:x}UL",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBSC_ALLOC             0x{LIBSC_ALLOC:x}UL",
        f"#define LIBSC_FREE              0x{LIBSC_FREE:x}UL",
        f"#define LIBSC_CCACHE            0x{LIBSC_CCACHE:x}UL",
        f"#define LIBSC_XFER              0x{LIBSC_XFER:x}UL",
        f"#define LIBSC_MIN_RX            0x{LIBSC_MIN_RX:x}UL",
        f"static const u32 TEX_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]         = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_INST[7]          = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]        = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SYSMODE[5]       = {{ {fmt_u32(g_sysmode)} }};",
        f"static const u32 G_REC_STATUS[5]    = {{ {fmt_u32(g_rec_status)} }};",
        f"static const u32 G_DRAW_STATE_B[7]  = {{ {fmt_u32(g_draw_state_b)} }};",
        f"static const u32 G_PID_40F3[8]      = {{ {fmt_u32(g_pid_40f3)} }};",
        f"static const u32 G_IPC_SEQ[8]       = {{ {fmt_u32(g_ipc_seq)} }};",
        f"static const u32 G_CL_VAL_FN[5]     = {{ {fmt_u32(g_cl_val)} }};",
        f"static const u32 G_CL_CTR_FN[5]     = {{ {fmt_u32(g_cl_ctr)} }};",
        f"static const u32 G_SC_ALLOC[8]      = {{ {fmt_u32(g_sc_alloc)} }};",
        f"static const u32 G_SC_FREE[8]       = {{ {fmt_u32(g_sc_free)} }};",
        f"static const u32 G_SC_CCACHE[8]     = {{ {fmt_u32(g_sc_ccache)} }};",
        f"static const u32 G_SC_XFER[8]       = {{ {fmt_u32(g_sc_xfer)} }};",
        "static const struct tex_label_slot TEX_LABELS[TEX_NLABELS] = {",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_sites(labels):
    # Verify native rows in group_array (0x3dd2960) & option_index (0x51c7168)
    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x3DD2960 + 8 * k)
        if a in ROW_VAS:
            grp[a] = g
    assert grp == {a: LEAF_GRP for a in ALIASES}, f"Unexpected row group map: {grp}"

    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if a in ROW_VAS:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_VAS[a]

    # Verify canonical dead donor leaf 0x059c1c90 in PT_GNU_RELRO (exact 6 native iconless rows -> 0 nrows patch!)
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x54) == len(ALIASES)
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE

    row_sites = []
    for idx, a in enumerate(ALIASES):
        rva = ROW_VAS[a]
        r = appfw.at(rva, ROW_BYTES)
        assert appfw.in_relro(rva, ROW_BYTES)
        assert struct.unpack_from("<ii", r, 0) == (a, a)
        assert struct.unpack_from("<I", r, 0x0C)[0] == 0xFFFFFFFF  # iconless
        assert struct.unpack_from("<H", r, 0x32)[0] == 0
        cur_ord, cur_sid = struct.unpack_from("<II", r, 0x60)
        assert cur_ord == idx and cur_sid == LEAF_SID
        va = rva + 0x32
        ob, nb = struct.pack("<H", 0), struct.pack("<H", 1)
        assert appfw.at(va, 2) == ob and not (appfw.relocated & set(range(va, va + 2)))
        row_sites.append((va, 1, ob, nb, va - RW_DELTA))
    row_sites.sort(key=lambda x: x[0])

    # Label slots (kind=2)
    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # Leaf activation site: nrows is already 6 natively; en9 0 -> 1 STRICTLY LAST!
    leaf_sites = [
        (LEAF_VA + 0x3E, 1, struct.pack("<H", 0), struct.pack("<H", 1), LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, _, _ in leaf_sites:
        assert appfw.at(va, len(ob)) == ob and not (appfw.relocated & set(range(va, va + len(ob))))

    # Data guards
    guards_d = [(ROW_VAS[a], 0, appfw.at(ROW_VAS[a], 8), b"", ROW_VAS[a] - RW_DELTA) for a in ALIASES]
    guards_d.extend([
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 4),  b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 16), b"", LEAF_VA + 0x60 - RW_DELTA),
    ])
    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    # seg0: ONLY read-only ELF header guard (0 B RX cave writes!)
    pb_s0 = [(0x0000000, 0, appfw.buf[:16], b"")]

    # Pointers (5 leaf callbacks + 6 row avail ptrs = 11 ptrs; leaf+0x58 stays natively at RELRO ROWS_BASE!)
    ptr_specs = [
        (LEAF_VA + 0x70, "cond",   True),
        (LEAF_VA + 0x78, "get",    True),
        (LEAF_VA + 0x80, "set",    True),
        (LEAF_VA + 0x88, "commit", True),  # Non-NULL 0x1c2772c in Ver. 2.01 appFw.so (.rela.dyn)
        (LEAF_VA + 0xA8, "avail",  True),
    ]
    for a in ALIASES:
        ptr_specs.append((ROW_VAS[a] + 0x98, "avail", True))

    ptrs = []
    for va, role, expect_reloc in ptr_specs:
        assert (va & 7) == 0 and appfw.in_relro(va, 8)
        if expect_reloc:
            assert va in appfw.relative, f"Expected .rela.dyn at 0x{va:x}"
            old_t = appfw.relative[va]
        else:
            assert va not in appfw.relocated and appfw.u64(va) == 0, f"Expected raw NULL at 0x{va:x}"
            old_t = 0
        ptrs.append((va, va - RW_DELTA, old_t, role))

    # Strict non-overlap verification
    spans = [(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs]
    spans.sort()
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"pb_ds/ptr overlap: 0x{a:x}+{la} vs 0x{b:x}"

    pb_trees = []
    return pb_s0, pb_ds, ptrs, pb_trees


def audit_isa_and_nvram(code: bytes, base_va: int, label: str, forbid_adrp: bool):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(code, base_va))
    assert len(insns) * 4 == len(code), f"{label}: undecoded words ({len(insns)*4} vs {len(code)})!"
    fp_re = re.compile(r"\b[vqdshb]\d{1,2}\b")
    adrp_hits, lse_hits, fp_hits = [], [], []
    reg_val = {}
    for ins in insns:
        mn = ins.mnemonic.lower()
        if forbid_adrp and mn == "adrp":
            adrp_hits.append((hex(ins.address), f"{ins.mnemonic} {ins.op_str}"))
        if mn.startswith(LSE_PREFIXES):
            lse_hits.append((hex(ins.address), f"{ins.mnemonic} {ins.op_str}"))
        if fp_re.search(ins.op_str):
            fp_hits.append((hex(ins.address), f"{ins.mnemonic} {ins.op_str}"))
        if mn in ("mov", "movz", "movk"):
            m = re.match(r"^([wx]\d+),\s*#(0x[0-9a-fA-F]+|\d+)(?:,\s*lsl\s*#(0x[0-9a-fA-F]+|\d+))?$", ins.op_str)
            if m:
                reg = m.group(1)[1:]
                imm = int(m.group(2), 0)
                sh  = int(m.group(3), 0) if m.group(3) else 0
                if mn == "movk":
                    prev = reg_val.get(reg, 0)
                    val = (prev & ~(0xFFFF << sh)) | ((imm & 0xFFFF) << sh)
                else:
                    val = imm << sh
                reg_val[reg] = val
                assert (val & 0xFFFF0000) != 0x02CF0000, f"{label}: Forbidden NVRAM BKID @ 0x{ins.address:x}: 0x{val:08x}"
                assert val not in NVRAM_BLACKLIST, f"{label}: Forbidden NVRAM writer @ 0x{ins.address:x}: 0x{val:08x}"
    assert not adrp_hits, f"{label}: Forbidden ADRP: {adrp_hits[:8]}"
    assert not lse_hits,  f"{label}: Forbidden ARMv8.1 LSE: {lse_hits[:8]}"
    assert not fp_hits,   f"{label}: Forbidden FP/SIMD: {fp_hits[:8]}"


def compile_pic_block(pool_h: Path):
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        obj = td / "cinema_textures_block.o"
        elf = td / "cinema_textures_block.elf"
        raw_bin = td / "cinema_textures_block.bin"
        lds = td / "pic.ld"
        lds.write_text(
            "SECTIONS {\n"
            "  . = 0;\n"
            "  .text : { *(.text.0hdr) *(.text.1avail) *(.text .text.*) }\n"
            "  . = ALIGN(8);\n"
            "  __rodata_start = .;\n"
            "  .rodata : { *(.rodata .rodata.*) }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n"
            "}\n",
            encoding="ascii",
        )
        run([
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-musl", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics", "-mgeneral-regs-only",
            "-Xclang", "-target-feature", "-Xclang", "-fp-armv8",
            "-Xclang", "-target-feature", "-Xclang", "-neon",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
            "-mcmodel=tiny", "-Oz", "-fPIC", "-fno-plt", "-fno-jump-tables", "-fno-builtin",
            "-ffreestanding", "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
            "-fvisibility=hidden", "-Wall", "-Wextra", "-Werror",
            "-I", str(pool_h.parent), "-I", str(COMMON_DIR),
            "-c", str(_paths.find_file("cinema_textures_block.c")), "-o", str(obj),
        ])
        run([
            str(PY), "-B", "-m", "ziglang", "ld.lld",
            "-T", str(lds), "-nostdlib", "--gc-sections",
            "-e", "tex_avail", str(obj), "-o", str(elf),
        ])
        run([
            str(PY), "-B", "-m", "ziglang", "objcopy",
            "-O", "binary", str(elf), str(raw_bin),
        ])

        eb = elf.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 58)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {"tex_avail", "tex_cond", "tex_get", "tex_set", "tex_commit", "tex_restore_stock", "__rodata_start"}
        syms, sym_sz = {}, {}
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sh_name, sh_type = struct.unpack_from("<II", eb, sh)
            sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
            nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
            if nm.startswith(".rela") or nm in (".got", ".got.plt", ".plt", ".data", ".bss", ".dynamic"):
                assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B!"
            if sh_type == 2:
                str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, 24):
                    st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if snm in want:
                        syms[snm] = st_val
                        sym_sz[snm] = st_size
        for r in want:
            assert r in syms, f"Missing symbol {r}"
        assert syms["tex_avail"] == 0x40, f"tex_avail must be at 0x40, got {hex(syms['tex_avail'])}"

        code = raw_bin.read_bytes()
        ro_start = syms["__rodata_start"]
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0, gsz = syms["tex_get"], sym_sz["tex_get"]
        bad_get = [f"{i.mnemonic} {i.op_str}" for i in md.disasm(code[g0 : g0 + gsz], g0)
                   if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_get, f"tex_get() must be 100% lock-free & syscall-free: {bad_get}"

        audit_isa_and_nvram(code[0x40:ro_start], 0x40, "cinema_textures PIC .text", forbid_adrp=True)
        for off in range(ro_start, len(code) - 3, 4):
            w, = struct.unpack_from("<I", code, off)
            assert (w & 0xFFFF0000) != 0x02CF0000, f"NVRAM BKID in .rodata @ 0x{off:x}"

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)

        assert struct.unpack_from("<II", img, 0) == (MAGIC, 1)
        struct.pack_into(
            "<8I", img, 0x18,
            syms["tex_avail"], syms["tex_get"], syms["tex_set"], syms["tex_commit"],
            0, len(ALIASES), syms["tex_cond"], syms["tex_restore_stock"],
        )
        print(f"  Capstone PIC audit PASSED: 0 ADRP, 0 LSE, 0 NVRAM, lock-free tex_get ({gsz} B), "
              f"code+rodata={len(code)} B, total_block={len(img)} B")
        return bytes(img), len(code), syms


def audit_built_so(so_path: Path, level: int, expected_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520, f"{so_path.name} exceeded 65,520 B: {len(raw)} B!"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and struct.unpack_from("<H", raw, 18)[0] == 183
    assert DESIGN.encode("ascii") in raw, f"{so_path.name}: missing design name!"
    if level == 37:
        assert expected_block in raw, f"{so_path.name}: embedded pb_block bytes mismatch!"
    else:
        assert struct.pack("<I", LEAF_VA + 0x3E) in raw, f"{so_path.name}: missing embedded leaf site VA!"
    assert b"LICENSE_TYPE" not in raw and b"Backup_write" not in raw and b"backup_write" not in raw

    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2:
            dyn_off, dyn_sz = p[2], p[5]
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    text_sec = None
    init_sz = 0
    dynstr_off = 0
    dynsym_sec = None
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, _, _, sh_addr, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".text": text_sec = (sh_addr, sh_off, sh_sz)
        elif nm == ".init_array": init_sz = sh_sz
        elif nm == ".dynstr": dynstr_off = sh_off
        elif nm == ".dynsym": dynsym_sec = (sh_off, sh_sz, sh_entsz or 24)
    assert init_sz == 8, f"{so_path.name}: .init_array={init_sz}"
    soname_idx = None
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0: break
        if tag == 14: soname_idx = val
    soname = raw[dynstr_off + soname_idx : raw.index(b"\x00", dynstr_off + soname_idx)].decode("ascii")
    assert soname == "libJit.so", f"{so_path.name}: DT_SONAME={soname}"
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
    audit_isa_and_nvram(raw[off0 : off0 + sz], va0, f"{so_path.name} .text", forbid_adrp=False)

    if level == 36:
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        insns = list(md.disasm(raw[off0 : off0 + sz], va0))
        for idx, ins in enumerate(insns):
            if ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                for j in range(idx + 1, min(len(insns), idx + 12)):
                    if insns[j].mnemonic in ("svc", "bl"):
                        raise AssertionError(f"Level 36 contains pwrite64 (0x44) at 0x{ins.address:x}!")


def run_wsl_qemu_test(pool_h: Path):
    if _paths.skip_qemu():
        print("  [SKIP] Optional WSL2/QEMU step skipped.")
        return
    sys.path.insert(0, str(MOD_ROOT / "qemu-bench"))
    import layer1_qemu_harness as L1
    qemu_bin, _ = L1.ensure_guest_binaries(PY)
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        aarch64_bin = td / "test_cinema_textures_aarch64"
        run([
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-mno-outline-atomics",
            "-static", "-O2", "-Wall", "-Wextra", "-Werror",
            "-I", str(pool_h.parent), "-I", str(COMMON_DIR), "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT),
            str(_paths.find_file("test_cinema_textures_v1.c")), "-o", str(aarch64_bin),
        ])
        out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(aarch64_bin)])
        print("  WSL2 QEMU AArch64:", out.strip())


def run_c2_selftests(pins: dict[int, tuple[str, int]]):
    if _paths.skip_builder_selftest():
        print("  [SKIP] In-builder c2_level_run selftest deferred.")
        return
    c2_dir = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check"
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for lv, (sha, _) in pins.items():
        mod.PINS[(lv, DESIGN)] = sha
    mod.install()
    for lv, (sha, _) in sorted(pins.items()):
        so_bytes = (OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36, f"Level {lv} selftest {len(done)} != 36"
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")


def main():
    for d in (OUT_C2, OUT_PP, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)
    pool_h = STAGE_DIR / "cinema_textures_pool.h"
    labels = build_pool_header(pool_h)

    # 1. Host unit tests (-O2 -Wall -Wextra -Werror)
    with tempfile.TemporaryDirectory() as td_s:
        exe = _paths.host_exe(Path(td_s) / "test_cinema_textures_v1.exe")
        run([
            str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
            "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(COMMON_DIR),
            str(_paths.find_file("test_cinema_textures_v1.c")), "-o", str(exe),
        ])
        print("  Host C test:", run([str(exe)]).strip())

    # 2. WSL2 QEMU AArch64 unit tests!
    run_wsl_qemu_test(pool_h)

    # 3. Build menu sites + freestanding PIC block
    pb_s0, pb_ds, ptrs, pb_trees = build_sites(labels)
    block, code_bytes, syms = compile_pic_block(pool_h)
    blk_sha = hashlib.sha256(block).hexdigest()

    off_of = {
        "cond":   syms["tex_cond"],
        "get":    syms["tex_get"],
        "set":    syms["tex_set"],
        "commit": syms["tex_commit"],
        "avail":  syms["tex_avail"],
    }
    pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]

    # 4. Generate out/helper_pp/expected_pb_cinema_textures_c2_v1.h
    app_sha = hashlib.sha256(appfw.buf).hexdigest()
    out = [
        f"/* Generated by build_cinema_textures_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, appFw.so {app_sha[:16]}...). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define PB_N_TREE {len(pb_trees)}",
        "#define PB_MAX 64",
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
    out.append("static const volatile struct pb_treev pb_trees[1] = { { 0, 0, 0, 0 } };")
    out.append(f"#define PB_BLOCK_BYTES {len(block)}UL")
    out.append(f"static const u8 pb_block[{len(block)}] = {{ /* sha256 {blk_sha[:16]} */")
    for i in range(0, len(block), 16):
        out.append("    " + hx(block[i : i + 16]) + ",")
    out.append("};")

    hdr_path = OUT_PP / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")

    # 5. Compile Levels 36/37/38 .so into out/helper_c2/
    pins = {}
    for lv in (36, 37, 38):
        so_path = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        run([
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-musl", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics", "-mgeneral-regs-only",
            "-Xclang", "-target-feature", "-Xclang", "-fp-armv8",
            "-Xclang", "-target-feature", "-Xclang", "-neon",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
            "-shared", "-nostdlib", "-ffreestanding", "-fno-builtin",
            "-Oz", "-fno-plt", "-fno-stack-protector",
            "-fno-asynchronous-unwind-tables", "-fvisibility=hidden",
            "-Wall", "-Wextra", "-Werror",
            f"-DLEVEL={lv}", f"-DPB_DATA_WORDS={DATA_WORDS}",
            f'-DPB_H="{hdr_path.resolve().as_posix()}"',
            "-Wl,--soname=libJit.so", "-Wl,--gc-sections", "-Wl,-s", "-Wl,--build-id=none",
            str(_paths.find_file("cinema_textures_loader.c")), "-o", str(so_path),
        ])
        audit_built_so(so_path, lv, block)
        raw = so_path.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        pins[lv] = (sha, len(raw))
        print(f"  Built {so_path.name}: {len(raw):5d} B (headroom {65520-len(raw):5d} B), SHA256={sha}")

    # 6. Run 36/36 c2_level_run --selftest
    run_c2_selftests(pins)

    # 7. Emit design JSON into out/designs/
    des = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": "ARRI-Style Optical Cinema Textures (Pure sen_dma_transfer Decoupled YKNR/CAMNRS/LFNR/YAP, CCNR 100% Untouched, 0 B Cave, 0 NVRAM)",
        "library": "appFw.so",
        "levels": [36, 37, 38],
        "rx_cave_bytes": 0,
        "nvram_writes": 0,
        "ux_toast_source_id": 20,
        "wave26_scope_dmm_yield": True,
        "cp_tables_allowed": {
            "mbl_yknr":   ["0x01ab153e", "0x01ab373e"],
            "camnrs":     ["0x018a3914", "0x018a4914"],
            "calcnrlfnr": ["0x018a8a14", "0x018a9214"],
            "yap_coring": ["0x0189b614", "0x0189ba14"],
            "snapshot_bytes": 5762,
            "span_count": 14,
        },
        "cp_tables_fenced_untouched": {
            "mbl_ccnr":  ["0x018aa114", "0x018acb14"],
            "evf_panel": ["0x0227ad94", "0x0228324e"],
        },
        "menu": {
            "leaf_va": hex(LEAF_VA),
            "didx": hex(LEAF_DIDX),
            "group": LEAF_GRP,
            "sid": hex(LEAF_SID),
            "rows_base": hex(ROWS_BASE),
            "rows": [{"index": i, "label": t, "alias": a, "row_va": hex(ROW_VAS[a])}
                     for i, (a, t) in enumerate(zip(ALIASES, LABELS_TXT))],
        },
        "pic_block": {
            "code_rodata_bytes": code_bytes,
            "total_bytes": len(block),
            "sha256": blk_sha,
            "exports": {k: hex(v) for k, v in sorted(syms.items()) if not k.startswith("__")},
        },
        "outputs": {
            f"level{lv}": {"file": f"libJit_c2_level{lv}_{DESIGN}.so", "bytes": sz, "sha256": sha}
            for lv, (sha, sz) in sorted(pins.items())
        },
    }
    (OUT_DESIGNS / f"{DESIGN}.json").write_text(json.dumps(des, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"=== {DESIGN} COMPLETE ===")


if __name__ == "__main__":
    main()
