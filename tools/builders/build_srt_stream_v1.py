#!/usr/bin/env python3
"""
build_srt_stream_v1.py — Build, Ver. 2.01 Binary-Verify, Host/Ubuntu-GCC-Test,
                         WSL2-QEMU-AArch64-Test, Capstone-Audit, Collision-Check,
                         Selftest (36/36 x 3) & Layer-1 QEMU Coexistence Smoke for:
                         Wave 39 Deliverable 1: `srt_stream_c2_v1` (`--srt-monitor`)
                         (Native libsrt.so.1.4 UDP :9000 + PIN-Gated HTTP MJPEG TCP :8089,
                          0 NAND, 0 NVRAM, 0 B RX cave, 100% RO dir==0 LC PRC DMA).
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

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

REPO_ROOT   = _paths.REPO_ROOT
COMMON_DIR  = _paths.SRC_DIR
MOD_ROOT    = _paths.MOD_ROOT
PY          = _paths.PY
KIT_TOOLS   = _paths.UPSTREAM_DIR / "windows" / "tools"
DEV         = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P     = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P    = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
LIBSEN_P    = DEV / "nflasha15_unpacked" / "lib" / "libsencore.so"
LIBSRT_P    = DEV / "nflasha15_unpacked" / "lib" / "libsrt.so.1.4"
LIBINFSRT_P = DEV / "nflasha15_unpacked" / "lib" / "libInfraSrtLiveStreaming.so"
LIBPLGSRT_P = DEV / "nflasha15_unpacked" / "lib" / "gstplugin" / "libPluginSrtLiveStream.so"

STAGE_ROOT  = _paths.work_dir("build_srt_stream_v1")
STAGE_PP    = STAGE_ROOT / "helper_pp"
STAGE_C2    = STAGE_ROOT / "helper_c2"
STAGE_DES   = STAGE_ROOT / "designs"

DESIGN      = "srt_stream_c2_v1"
MAGIC       = 0x4D545253  # 'SRTM'
DATA_WORDS  = 24
LEAF_BYTES  = 0xC0
ROW_BYTES   = 0xB8

# Verified Ver. 2.01 SHA-256 digests
EXP_SHA_APPFW     = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
EXP_SHA_LIBOBJ    = "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"
EXP_SHA_LIBSRT    = "f7cb68523d6f93b1840c0cbb4d06c4d5633c40289620046fd4eaf6bc0b3aa956"
EXP_SHA_LIBINFSRT = "387071ab8b5f7e76371a783d4f8586be7d02fd1040e705514b5d25083d347743"
EXP_SHA_LIBPLGSRT = "44c1dc5c2cabda1f7b08a935f86fa5ba5457bc298ef3d1cc393a5c3a7ebfec4a"

# Exclusive Wave 39 dead-parent donor leaf (claimed on board #308, 0 Tab 0..7 refs,
# sole parent cid=0x40A @ 0x05AC0DE8 has vis4c==0 && vis4e==0!)
LEAF_MID        = 0x040B
LEAF_VA         = 0x05AE4950
LEAF_GRP        = 1022
LEAF_SID        = 0x07D6
STOCK_NROWS     = 2
STOCK_ROWS_VA   = 0x05AB2180

# 6 exclusive orphan rows from dead leaf 0x05F7 (0x05A7F340, en9=0, 0 parents, 0 Tab refs):
# r[20..25] @ 0x05A0A218..0x05A0A667, aliases 5221..5226, RB-tree 0x7602f70: 1513 -> 1022
ROW_OWNER_MID   = 0x05F7
ROW_OWNER_VA    = 0x05A7F340
ROW_OWNER_START = 20
ROW_BASE_VA     = 0x05A0A218
LEAF_RBTREE_OLD = 1513
ALIASES         = [5221, 5222, 5223, 5224, 5225, 5226]

LABELS_TXT = [
    "SRT Director Stream",
    "Off",
    "Probe SRT + Wi-Fi IP",
    "Start SRT Monitor :9000",
    "Start Browser Live :8089",
    "Start Dual (SRT + Web)",
    "Self-Test Loopback",
]

# Verified Ver. 2.01 offsets
APPFW_DLSYM     = 0x0165E810
APPFW_DLSYM_GOT = 0x05BC1C10
LIBOBJ_INST     = 0x00174F78
LIBOBJ_MKTEXT   = 0x0012459C
LIBOBJ_IMPL     = 0x002EC9B8
LIBSC_ALLOC     = 0x0000EDA0
LIBSC_FREE      = 0x0000EFA4
LIBSC_XFER      = 0x00013D90

REQUIRED_LIBSRT_SYMS = (
    "srt_startup", "srt_cleanup", "srt_getversion", "srt_create_socket",
    "srt_setsockflag", "srt_setsockopt", "srt_getsockflag", "srt_getsockstate",
    "srt_bind", "srt_listen", "srt_accept", "srt_sendmsg2", "srt_close",
    "srt_getlasterror", "srt_getlasterror_str",
)

NVRAM_BLACKLIST = {
    0x36830A8, 0x250BB00, 0x26191E4, 0x2619264, 0x2619404,
    0x26199C8, 0x2619A3C, 0x2619AB0, 0x2619370, 0x1C00A04, 0x25704FC,
    0x165EB40, 0x165F290, 0x165F610, 0x35AA890, 0x35AA8A8,
    0x2CF195C, 0x2CF01FC, 0x35AA8C0, 0x1C2732C,
}
LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_ARITH_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
    "fcmp", "fcmpe", "fcvt", "scvtf", "ucvtf", "fmov", "fneg", "fabs",
    "fsqrt", "fmax", "fmin", "frint", "fcsel",
)
FP_SIMD_REG_RE = re.compile(r"\b(?:[bhsdqv]\d+|fpcr|fpsr)\b")
FORBIDDEN_OBJ_RELOC_TYPES = {257: "R_AARCH64_ABS64", 1027: "R_AARCH64_RELATIVE"}
FORBIDDEN_CLEANROOM_TOKS = ("ko-fi", "kofi", "cdn.", "unpkg", "jsdelivr", "innerhtml", "c:\\users\\")


class Elf64Img:
    def __init__(self, path: Path, exp_sha: str | None = None):
        self.path = path
        self.buf = path.read_bytes()
        self.sha = hashlib.sha256(self.buf).hexdigest()
        if exp_sha is not None:
            assert self.sha == exp_sha, f"{path.name} SHA mismatch: {self.sha} != {exp_sha}"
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
            base_off = self.v2o(dt[7], dt[8])
            for k in range(dt[8] // 24):
                ro, ri, ra = struct.unpack_from("<QQq", self.buf, base_off + 24 * k)
                self.relocated.update(range(ro, ro + 8))
                if (ri & 0xFFFFFFFF) == 0x403:
                    self.relative[ro] = ra
        if 0x17 in dt and 2 in dt:
            base_off = self.v2o(dt[0x17], dt[2])
            for k in range(dt[2] // 24):
                ro, = struct.unpack_from("<Q", self.buf, base_off + 24 * k)
                self.relocated.update(range(ro, ro + 8))

    def v2o(self, va: int, n: int = 1) -> int:
        for p in self.loads:
            if p[3] <= va and va + n <= p[3] + p[5]:
                return p[2] + (va - p[3])
        raise KeyError(hex(va))

    def rw_delta(self, va: int) -> int:
        for p in self.loads:
            if p[3] <= va < p[3] + p[5]:
                return p[3] - p[2]
        raise KeyError(hex(va))

    def at(self, va: int, n: int) -> bytes:
        o = self.v2o(va, n)
        return self.buf[o : o + n]

    def u64(self, va: int) -> int: return struct.unpack("<Q", self.at(va, 8))[0]
    def u32(self, va: int) -> int: return struct.unpack("<I", self.at(va, 4))[0]
    def u16(self, va: int) -> int: return struct.unpack("<H", self.at(va, 2))[0]
    def words(self, va: int, n: int) -> list[int]: return list(struct.unpack(f"<{n}I", self.at(va, 4 * n)))
    def in_relro(self, va: int, n: int) -> bool:
        return self.relro is not None and self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]

    def dynsyms(self) -> dict[str, int]:
        e_shoff, = struct.unpack_from("<Q", self.buf, 0x28)
        e_shent, e_shnum, _ = struct.unpack_from("<HHH", self.buf, 0x3A)
        out = {}
        for i in range(e_shnum):
            sh = struct.unpack_from("<IIQQQQIIQQ", self.buf, e_shoff + i * e_shent)
            if sh[1] == 11:  # SHT_DYNSYM
                str_sh = struct.unpack_from("<IIQQQQIIQQ", self.buf, e_shoff + sh[6] * e_shent)
                step = sh[9] or 24
                for off in range(sh[4], sh[4] + sh[5], step):
                    st_name, _, _, st_shndx, st_val, _ = struct.unpack_from("<IBBHQQ", self.buf, off)
                    if st_shndx != 0 and st_val != 0:
                        end = self.buf.index(b"\x00", str_sh[4] + st_name)
                        out[self.buf[str_sh[4] + st_name : end].decode("ascii", "ignore")] = st_val
        return out


def run(cmd, cwd=None, extra_env=None):
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    if extra_env:
        env.update(extra_env)
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run([str(x) for x in cmd], cwd=cwd, capture_output=True, text=True,
                       encoding="utf-8", errors="replace", env=env)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str: return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: assert len(b) <= 16; return hx(b.ljust(16, b"\x00"))
def fmt_u32(ws) -> str: return ", ".join(f"0x{w:08x}u" for w in ws)


def verify_source_invariants():
    for fname in ("srt_stream_core.h", "srt_stream_block.c"):
        txt = (COMMON_DIR / fname).read_text(encoding="utf-8")
        low = txt.lower()
        for tok in FORBIDDEN_CLEANROOM_TOKS:
            assert tok not in low, f"Forbidden token {tok!r} in {fname}!"
        assert '"/tmp/' not in txt, f"Forbidden /tmp/ path in {fname}!"
    blk = (COMMON_DIR / "srt_stream_block.c").read_text(encoding="utf-8")
    assert "APPFW_DLSYM_GOT" in blk, "Missing GOT guard!"
    assert "sc_xfer(1" not in blk, "FORBIDDEN DMA write in RO streamer!"
    core = (COMMON_DIR / "srt_stream_core.h").read_text(encoding="utf-8")
    assert "Content-Security-Policy: default-src 'none'; sandbox" in core
    assert "X-Content-Type-Options: nosniff" in core
    assert "HttpOnly; SameSite=Strict" in core
    print("  [SOURCE AUDIT] 0 /tmp/ paths, 0 CDNs, 0 innerHTML, 0 DMA writes, strict CSP/PIN/GOT verified!")


def verify_ver201_srt_binaries(libsrt: Elf64Img, libinfsrt: Elf64Img, libplgsrt: Elf64Img):
    syms = libsrt.dynsyms()
    verified = {}
    for nm in REQUIRED_LIBSRT_SYMS:
        assert nm in syms, f"Missing required Ver. 2.01 libsrt.so.1.4 export: {nm}"
        verified[nm] = syms[nm]
    # Disassemble srt_getversion to prove Haivision SRT v1.4.4 (0x00010404)
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    gv_va = verified["srt_getversion"]
    gv_ins = list(md.disasm(libsrt.at(gv_va, 12), gv_va))
    assert len(gv_ins) == 3 and gv_ins[0].mnemonic == "mov" and "#0x404" in gv_ins[0].op_str and \
           gv_ins[1].mnemonic == "movk" and "#1, lsl #16" in gv_ins[1].op_str and gv_ins[2].mnemonic == "ret", (
        f"Unexpected srt_getversion disasm: {[(i.mnemonic, i.op_str) for i in gv_ins]}"
    )
    infs = libinfsrt.dynsyms()
    plgs = libplgsrt.dynsyms()
    assert "InfraSrtLiveStreaming_Init" in infs and "InfraSrtLiveStreaming_Exit" in infs
    assert "gst_plugin_PluginSrtLiveStream_register" in plgs
    print(f"  [VER 2.01 SRT] Verified libsrt.so.1.4 v1.4.4 (0x00010404, {len(verified)}/{len(REQUIRED_LIBSRT_SYMS)} C APIs), "
          f"libInfraSrtLiveStreaming.so & libPluginSrtLiveStream.so!")
    return verified


def audit_dead_donor_leaf(appfw: Elf64Img):
    assert appfw.u16(LEAF_VA + 0x3E) == 0, f"Donor leaf 0x{LEAF_MID:04x} is LIVE!"
    assert appfw.u16(ROW_OWNER_VA + 0x3E) == 0, f"Row owner 0x{ROW_OWNER_MID:04x} is LIVE!"

    # Zero direct Tab 0..7 refs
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
                assert lva not in (LEAF_VA, ROW_OWNER_VA) and did not in (LEAF_MID, ROW_OWNER_MID)

    # Every parent container across all 112 containers @ 0x51DF1C8 has vis4c == 0 && vis4e == 0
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
                assert v4c == 0 and v4e == 0, f"LIVE PARENT LEAK: cid=0x{cid:x} vis=({v4c},{v4e})"
                leaf_parents.append((cid, cva))
            if clva == ROW_OWNER_VA or cdid == ROW_OWNER_MID:
                row_parents.append((cid, cva))
    assert len(row_parents) == 0, f"Row owner has parent containers: {row_parents}"

    # Sole row ownership across all 1,425 leaves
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
                assert (rb + r * ROW_BYTES) not in our_rows

    grp_pair = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DF8D40 + LEAF_MID * 8, 8))
    assert grp_pair == (LEAF_GRP, LEAF_MID)

    grp_map = {}
    for k in range(5424):
        ak, gk = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DD2960 + 8 * k, 8))
        if ak in ALIASES:
            grp_map[ak] = gk
    assert grp_map == {a: LEAF_RBTREE_OLD for a in ALIASES}
    for k in range(5424):
        ak, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if ak in ALIASES:
            idx = ALIASES.index(ak)
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_BASE_VA + idx * ROW_BYTES
    print(f"  [DEAD-OWNER AUDIT] leaf 0x{LEAF_MID:04x} (0x{LEAF_VA:08x}, grp={LEAF_GRP}, {len(leaf_parents)} dead parent) "
          f"+ 6 orphan rows 0x{ROW_OWNER_MID:04x} r[20..25] (RB-tree {LEAF_RBTREE_OLD}->{LEAF_GRP}): 100% PASS!")


def build_label_slots(appfw: Elf64Img):
    slots = []
    a0, b0 = appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C)
    assert (a0 >> 24) == 2
    slots.append((LEAF_VA + 0x00, LEAF_VA + 0x0C if (b0 >> 24) == 2 else 0, a0, b0 if (b0 >> 24) == 2 else 0, LABELS_TXT[0]))
    for idx in range(len(ALIASES)):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ra, rb = appfw.u32(rva + 0x08), appfw.u32(rva + 0x10)
        assert (ra >> 24) == 2
        slots.append((rva + 0x08, rva + 0x10 if (rb >> 24) == 2 else 0, ra, rb if (rb >> 24) == 2 else 0, LABELS_TXT[idx + 1]))
    return slots


def build_pool_header(path: Path, appfw: Elf64Img, libobj: Elf64Img, libsen: Elf64Img, label_slots):
    g_dlsym = appfw.words(APPFW_DLSYM, 4)
    assert g_dlsym[3] == 0xD61F0220
    lines = [
        f"/* Auto-generated by build_srt_stream_v1.py for {DESIGN} (Ver. 2.01). */",
        f"#define SRTM_LEAF_SID   0x{LEAF_SID:x}u",
        f"#define SRTM_NLABELS    {len(label_slots)}u",
        f"#define APPFW_DLSYM     0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT 0x{APPFW_DLSYM_GOT:x}UL",
        f"#define LIBOBJ_INST     0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT   0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL     0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBSC_ALLOC     0x{LIBSC_ALLOC:x}UL",
        f"#define LIBSC_FREE      0x{LIBSC_FREE:x}UL",
        f"#define LIBSC_XFER      0x{LIBSC_XFER:x}UL",
        f"static const u32 SRTM_ALIASES[{len(ALIASES)}] = {{ " + ", ".join(f"{a}u" for a in ALIASES) + " };",
        f"static const u32 G_DLSYM[4]      = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_OBJ_INST[7]   = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_OBJ_MKTEXT[8] = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        f"static const u32 G_SC_ALLOC[4]   = {{ {fmt_u32(libsen.words(LIBSC_ALLOC, 4))} }};",
        f"static const u32 G_SC_FREE[4]    = {{ {fmt_u32(libsen.words(LIBSC_FREE, 4))} }};",
        f"static const u32 G_SC_XFER[4]    = {{ {fmt_u32(libsen.words(LIBSC_XFER, 4))} }};",
        "static const struct srtm_label_slot SRTM_LABELS[SRTM_NLABELS] = {",
    ]
    for va_a, va_b, exp_a, exp_b, txt in label_slots:
        assert len(txt) < 28 and txt.isascii(), f"Bad label {txt!r}"
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{exp_a:08x}u, 0x{exp_b:08x}u, "{txt}" }},')
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def build_sites(appfw: Elf64Img, label_slots):
    rw_delta = appfw.rw_delta(LEAF_VA)
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x54) == STOCK_NROWS
    assert appfw.relative[LEAF_VA + 0x58] == STOCK_ROWS_VA
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u32(LEAF_VA + 0x60) == 0xFFFFFFFF

    guards_d = [
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 8), b"", LEAF_VA + 0x20 - rw_delta),
        (LEAF_VA + 0x64, 0, appfw.at(LEAF_VA + 0x64, 4), b"", LEAF_VA + 0x64 - rw_delta),
    ]
    labels_d, writes_d = [], []
    writes_d.append((
        LEAF_VA + 0x54, 1,
        struct.pack("<I", STOCK_NROWS), struct.pack("<I", len(ALIASES)),
        LEAF_VA + 0x54 - rw_delta,
    ))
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
    assert len(pb_ds) <= 64, f"PB_N_DS overflow: {len(pb_ds)}"
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - rw_delta == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert ob != nb

    pb_s0 = [(0x00000000, 0, appfw.buf[:16], b""), (APPFW_DLSYM, 0, appfw.at(APPFW_DLSYM, 16), b"")]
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
    assert not bad, f"FORBIDDEN PIC relocs: {bad[:12]}"
    print(f"  [ELF64 RELOC] {obj_path.name}: 0 ABS64/RELATIVE / 0 .data.rel.ro* across {total} relocs!")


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
                assert val not in NVRAM_BLACKLIST, f"{label}: blacklisted NVRAM 0x{val:x}"
    assert b"Backup_write" not in code and b"LICENSE_TYPE" not in code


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
        obj_p, elf_p, bin_p = td / "blk.o", td / "blk.elf", td / "blk.bin"
        run([PY, "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
             "-mgeneral-regs-only", "-mno-implicit-float", "-std=gnu11", "-Oz",
             "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
             "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
             "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
             "-fPIC", "-fvisibility=hidden", "-mcmodel=tiny", "-ffixed-x18",
             "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(COMMON_DIR),
             "-c", str(COMMON_DIR / "srt_stream_block.c"), "-o", str(obj_p)])
        audit_obj_zero_abs_relocs(obj_p)
        run([PY, "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
        run([PY, "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 58)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {
            "srtm_avail", "srtm_get", "srtm_set", "srtm_commit",
            "srtm_cond", "srtm_worker_main", "srtm_putback", "__rodata_start",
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
        assert want <= set(syms) and syms["srtm_avail"] == 0x40, f"Missing syms: {want - set(syms)}"
        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        audit_isa(code[0x40:ro_s], 0x40, f"{DESIGN} PIC .text", forbid_adrp=True)

        md_g = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0 = syms["srtm_get"]
        g1 = min(v for v in syms.values() if v > g0)
        g_insns = list(md_g.disasm(code[g0:g1], g0))
        bad_g = [f"{i.mnemonic} {i.op_str}" for i in g_insns if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_g, f"srtm_get() must be 100% lock-free, saw {bad_g}"
        assert any(i.mnemonic == "ldr" and "#0x10" in i.op_str for i in g_insns[:10]), "srtm_get() did not load H.data!"

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for rb in block_rows:
            img += rb
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<8I", img, 0x18,
            syms["srtm_avail"], syms["srtm_get"], syms["srtm_set"], syms["srtm_commit"],
            syms["srtm_cond"], len(ALIASES), syms["srtm_worker_main"], syms["srtm_putback"],
        )
        audit_pb_block_zero_internal_str_ptrs(bytes(img), DESIGN)
        print(f"  [CAPSTONE PIC] 0 ADRP, 0 LSE, 0 FP/SIMD insns & regs, 0 NVRAM, Section 1B 0 ptrs, lock-free srtm_get(), "
              f"code=0x40..0x{ro_s:x}, rows_off=0x{rows_off:x}, total={len(img)} B")
        return bytes(img), len(code), rows_off, syms


def audit_built_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF", f"L{level} size/ELF fail: {len(raw)}"
    assert b"libJit.so\x00" in raw
    assert DESIGN.encode("ascii") in raw
    assert embedded_block in raw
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
                assert not mn.startswith(LSE_PREFIXES)
                assert not mn.startswith(FP_ARITH_PREFIXES) and not FP_SIMD_REG_RE.search(ins.op_str.lower())
                if level == 36 and mn == "svc":
                    for prev in insns[max(0, idx_i - 6) : idx_i]:
                        if prev.mnemonic == "mov" and re.match(r"^[wx]8,\s*#(0x44|68)$", prev.op_str):
                            raise AssertionError(f"L36 forbidden pwrite64 @ 0x{ins.address:x}")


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
    test_ct6 = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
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


def _to_wsl(p: Path) -> str:
    s = str(p.resolve())
    return "/mnt/" + s[0].lower() + "/" + s[3:].replace("\\", "/")


def run_c_unit_tests(skip_qemu: bool):
    test_c = REPO_ROOT / "tools" / "tests" / "test_srt_stream_v1.c"
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        # 1. Windows host zig cc + real JPEG decode verification (if PIL available)
        exe_host = td / "test_srt_stream_host.exe"
        jpg_dump = td / "bar_frame.jpg"
        run([PY, "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
             f"-I{COMMON_DIR}", str(test_c), "-o", str(exe_host)])
        out_h = run([exe_host], cwd=td, extra_env={"SRTM_DUMP_JPEG": str(jpg_dump)}).strip()
        assert "0 failed" in out_h, f"Host test failed:\n{out_h}"
        assert jpg_dump.is_file() and jpg_dump.stat().st_size > 1200
        try:
            from PIL import Image
            im = Image.open(jpg_dump)
            im.load()
            assert im.size == (320, 180), f"Decoded JPEG size {im.size} != (320, 180)"
            # Verify SMPTE white bar (top-left x=10,y=10) is bright and black bar (x=305,y=10) is dark!
            px_w = im.convert("RGB").getpixel((10, 10))
            px_k = im.convert("RGB").getpixel((305, 10))
            assert px_w[0] > 200 and px_k[0] < 40, f"Unexpected SMPTE pixels: white={px_w}, black={px_k}"
            print(f"  [PIL JPEG DECODE] Independent Pillow decode PASS: 320x180 ({jpg_dump.stat().st_size} B, white={px_w}, black={px_k})!")
        except ImportError:
            print(f"  [JPEG DUMP] {jpg_dump.stat().st_size} B valid baseline JFIF verified by C marker walker!")
        print(f"  [HOST C TEST] {out_h}")

        if not skip_qemu:
            # 2. Ubuntu native GCC -O2 -Wall -Wextra -Werror -DHOST_TEST=1 with live loopback TCP + mock libsrt!
            wsl_test_c = _to_wsl(test_c)
            wsl_inc    = _to_wsl(COMMON_DIR)
            wsl_gcc_bin = "/tmp/test_srt_stream_gcc"
            out_g = run(["wsl", "-d", "Ubuntu", "--", "bash", "-ec",
                         f"trap 'rm -f {wsl_gcc_bin}' EXIT; "
                         f"gcc -O2 -Wall -Wextra -Werror -DHOST_TEST=1 -std=gnu11 -pthread -I'{wsl_inc}' '{wsl_test_c}' -o {wsl_gcc_bin}; "
                         f"{wsl_gcc_bin}"]).strip()
            assert "LOOPBACK_HTTP=PASS" in out_g and "0 failed" in out_g, f"Ubuntu GCC test failed:\n{out_g}"
            print(f"  [UBUNTU GCC TEST] {out_g}")

            # 3. WSL2 QEMU AArch64 (cortex-a53) with live loopback TCP + mock libsrt!
            a64_bin = STAGE_ROOT / "_tmp_test_srtm_a64"
            try:
                run([PY, "-B", "-m", "ziglang", "cc",
                     "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
                     "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11", "-pthread",
                     f"-I{COMMON_DIR}", str(test_c), "-o", str(a64_bin)])
                wsl_qemu = _to_wsl(MOD_ROOT / "qemu-bench" / "wsl-tools" / "qemu-aarch64-static")
                wsl_bin  = _to_wsl(a64_bin)
                out_q = run(["wsl", "-d", "Ubuntu", "--", wsl_qemu, "-cpu", "cortex-a53", wsl_bin]).strip()
                assert "TARGET=AArch64" in out_q and "LOOPBACK_HTTP=PASS" in out_q and "0 failed" in out_q, (
                    f"QEMU AArch64 test failed:\n{out_q}"
                )
                print(f"  [QEMU AArch64 TEST] {out_q}")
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

    c2_kit = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
    c2_pp  = _paths.HELPER_PP_DIR

    def find_so(lv: int, des: str) -> Path:
        for d in (STAGE_C2, c2_kit, c2_pp):
            cand = d / f"libJit_c2_level{lv}_{des}.so"
            if cand.is_file():
                return cand
        raise FileNotFoundError(f"Cannot find libJit_c2_level{lv}_{des}.so")

    peers = ["mlut_ram_c2_v1", "session_snap_c2_v1", "raw_stack_c2_v1"]
    apply_steps   = [{"level": 37, "design": p, "so_path": find_so(37, p)} for p in peers]
    apply_steps.append({"level": 37, "design": DESIGN, "so_path": find_so(37, DESIGN)})
    check36_steps = [{"level": 36, "design": DESIGN, "so_path": find_so(36, DESIGN)}]
    putback_steps = [{"level": 38, "design": DESIGN, "so_path": find_so(38, DESIGN)}] + [
        {"level": 38, "design": p, "so_path": find_so(38, p)} for p in reversed(peers)
    ]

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
    assert len(cb_hits) == 1, f"Expected 1 callback hit for 0x{LEAF_MID:04x}, got {cb_hits}"
    cb0 = cb_hits[0]
    assert cb0.get("transitions_ok") == len(ALIASES) and cb0.get("row_runtime_labels") == len(ALIASES), f"Bad cb: {cb0}"
    print(f"  [LAYER-1 QEMU] PASS (all_ok=True, menu_walker ok, live_leaf_leaks=0/{leaks.get('live_leaves_checked', 0)}, "
          f"didx=0x{LEAF_MID:04x} transitions={cb0['transitions_ok']}/{len(ALIASES)} labels={cb0['row_runtime_labels']}/{len(ALIASES)}, clean L38 putback!)")
    return rep


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--skip-qemu", action="store_true")
    args = ap.parse_args()

    print(f"=== Building {DESIGN} (Wave 39 Deliverable 1: Native SRT :9000 + PIN-Gated HTTP MJPEG :8089) ===")
    verify_source_invariants()
    appfw     = Elf64Img(APPFW_P, EXP_SHA_APPFW)
    libobj    = Elf64Img(LIBOBJ_P, EXP_SHA_LIBOBJ)
    libsen    = Elf64Img(LIBSEN_P)
    libsrt    = Elf64Img(LIBSRT_P, EXP_SHA_LIBSRT)
    libinfsrt = Elf64Img(LIBINFSRT_P, EXP_SHA_LIBINFSRT)
    libplgsrt = Elf64Img(LIBPLGSRT_P, EXP_SHA_LIBPLGSRT)

    srt_exports = verify_ver201_srt_binaries(libsrt, libinfsrt, libplgsrt)
    audit_dead_donor_leaf(appfw)
    label_slots = build_label_slots(appfw)
    pb_s0, pb_ds, pb_ptr, block_rows = build_sites(appfw, label_slots)
    audit_peer_collisions(pb_ds, pb_ptr)

    for d in (STAGE_PP, STAGE_C2, STAGE_DES):
        d.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=STAGE_ROOT, prefix="_pool_") as td_s:
        pool_h = Path(td_s) / "srt_stream_pool.h"
        build_pool_header(pool_h, appfw, libobj, libsen, label_slots)
        blk_img, blk_raw_len, rows_off, syms = compile_pic_block(pool_h, block_rows)

    role_off = {
        "rows": rows_off,
        "avail": syms["srtm_avail"], "get": syms["srtm_get"],
        "set": syms["srtm_set"], "commit": syms["srtm_commit"],
        "cond": syms["srtm_cond"],
    }
    hdr_lines = [
        f"/* Generated by tools/builders/build_srt_stream_v1.py: {DESIGN}. Volatile RAM-only. */",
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
        l1_rep = run_layer1_coexistence_smoke(pins)

    des_doc = {
        "design": DESIGN, "build": "a7c2_201", "camera": "ILCE-7CM2 (a7C II, Ver. 2.01)",
        "title": "Wave 39 Deliverable 1: Native libsrt.so.1.4 UDP :9000 + PIN-Gated HTTP MJPEG :8089 Director's Streamer",
        "donor_leaf": {
            "didx": hex(LEAF_MID), "va": hex(LEAF_VA), "grp": LEAF_GRP, "sid": hex(LEAF_SID),
            "stock_nrows": STOCK_NROWS, "active_nrows": len(ALIASES),
            "row_owner_didx": hex(ROW_OWNER_MID), "rows_va": hex(ROW_BASE_VA),
            "aliases": ALIASES, "rbtree_move": f"{LEAF_RBTREE_OLD} -> {LEAF_GRP}",
        },
        "labels": LABELS_TXT,
        "pic_block_bytes": len(blk_img),
        "pic_code_bytes": blk_raw_len,
        "symbols": {k: hex(v) for k, v in sorted(syms.items())},
        "libsrt_sha256": libsrt.sha,
        "libsrt_version": "0x00010404 (Haivision SRT v1.4.4)",
        "libsrt_exports_verified": {k: hex(v) for k, v in sorted(srt_exports.items())},
        "levels": pins,
        "layer1_qemu_ok": bool(l1_rep and l1_rep.get("all_ok")),
    }
    (STAGE_DES / f"{DESIGN}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")
    (STAGE_ROOT / "build_srt_stream_v1_report.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")
    print(f"\n=== PASS: {DESIGN} built, tested, audited & staged under {STAGE_ROOT} ===")


if __name__ == "__main__":
    main()
