#!/usr/bin/env python3
"""Clean-Room Builder for Wave 36 Feature 1:
Direct On-Camera PIN-Gated 5 GHz Wi-Fi Browser Gallery & Volatile RAM .cube LUT Uploader
(`wifi_gallery_c2_v1`, opt-in `--wifi-gallery`, Levels 36/37/38).

Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 paid Sony commercial licenses,
0 external CDNs, 0 R_AARCH64_ABS64 / .data.rel.ro* / Section 1B internal ASCII ptrs,
0 ADRP, 0 ARMv8.1 LSE, 0 FP-arith, 0 pwrite64 in L36, lock-free wgal_get(),
<= 65,520 B, DT_SONAME=libJit.so, 0 DT_NEEDED).

Exclusive Ver. 2.01 Donor Leaf (claimed on Wave 36 board #244):
  - didx = 0x0238, LEAF_VA = 0x05A23040, grp = 559, sid = 0x06B5, Tab 5 Group 2 [Network],
    stmv = (1, 1), iconless, en9 = 0 -> 1, nrows = 16 -> 6,
    rows @ 0x059EB598..0x059EB9E7 (aliases 2372..2377, en9 = 0 -> 1; rows 6..15 untouched en9 = 0).
  - 0 collisions across ALL existing mp/pb headers + Wave 36 peer claims, 0 live-leaf leaks.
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

PY          = _paths.PY
MOD_ROOT    = _paths.MOD_ROOT
REPO_ROOT   = _paths.REPO_ROOT
COMMON_DIR  = _paths.SRC_DIR
KIT_TOOLS   = _paths.UPSTREAM_DIR / "windows" / "tools"
APPFW_P     = _paths.APPFW
LIBOBJ_P    = _paths.LIBOBJ
LIBFSYS_P   = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libInfraFsys.so"

STAGE_ROOT  = REPO_ROOT / ".build_work" / "build_wifi_gallery_v1"
STAGE_PP    = STAGE_ROOT / "helper_pp"
STAGE_C2    = STAGE_ROOT / "helper_c2"
STAGE_DES   = STAGE_ROOT / "designs"

DESIGN = "wifi_gallery_c2_v1"

EXP_SHA_APPFW   = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
EXP_SHA_LIBOBJ  = "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"
EXP_SHA_LIBFSYS = "33451a884b65f946ac8aca44b620cd3cec677d05752c52f2ff0e212a01824bfa"

# Wave 40 Verified Ver. 2.01 Radio-List Donor Leaf 0x026B (0x05AE4AD0, scr=0x02E1/0x04B7, +0x70=0x01BF20E0, +0xBC=0x0B81)
# Borrowed 6 orphan rows from dead leaf 0x01A9 r[46..51] (0x059A0CC8, aliases 1496..1501, RB-tree 416->610)
LEAF_MID        = 0x026B
LEAF_VA         = 0x05AE4AD0
LEAF_GRP        = 610
LEAF_SID        = 0x06DA
STOCK_NROWS     = 3
STOCK_ROWS_VA   = 0x05AA4A20
ROW_OWNER_MID   = 0x01A9
ROW_OWNER_VA    = 0x059FA610
LEAF_RBTREE_OLD = 416
ROW_BASE_VA     = 0x059A0CC8
ROW_BYTES       = 0xB8
ALIASES         = [1496, 1497, 1498, 1499, 1500, 1501]
DATA_WORDS      = 20
FORBIDDEN_HIJACK_DIDX = {
    0x001E, 0x0024, 0x002A, 0x0054, 0x007F, 0x00FC, 0x01A7, 0x01BD, 0x0221, 0x0238, 0x040C,
}

LABELS_TXT = [
    "Wi-Fi Gallery",        # Leaf title (+0x00 / +0x0C)
    "Off",                  # Row 0 (2372)
    "Start Gallery :8088",  # Row 1 (2373)
    "Gallery + LUT Upload", # Row 2 (2374)
    "Rotate Session PIN",   # Row 3 (2375)
    "Show PIN / IP",        # Row 4 (2376)
    "Self-Test Loopback",   # Row 5 (2377)
]

# Wave 36 peer reserved leaves (strictly disjoint!)
WAVE36_PEER_LEAVES = (
    0x05AE6118,  # w36-bt-earbud-mic (didx=0x01a7)
    0x05AA7F30,  # w36-field-and-vintage field_triggers (didx=0x007f)
    0x05A3C0F8,  # w36-field-and-vintage vintage_lens (didx=0x01bd)
)

APPFW_DLSYM            = 0x0165E810
APPFW_DLSYM_GOT        = 0x05BC1C10
APPFW_DRAW_STATE_B_FN  = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x05B884E0
APPFW_DRAW_STATE_B_OFF = 0x05C1EFE0
LIBOBJ_INST            = 0x00174F78
LIBOBJ_MKTEXT          = 0x0012459C
LIBOBJ_IMPL            = 0x002EC9B8

REQUIRED_LIBFSYS_EXPORTS = (
    "Fsys_GetMountDrives",
    "Fsys_GetDriveLetter",
    "Fsys_FindFirst",
    "Fsys_FindNext",
    "Fsys_Open",
    "Fsys_Close",
    "Fsys_Read",
    "Fsys_Seek",
)

LSE_PREFIXES = (
    "cas", "swp", "ldadd", "ldclr", "ldeor", "ldset",
    "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset",
    "stsmax", "stsmin", "stumax", "stumin",
)
FP_ARITH_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
    "fneg", "fabs", "fsqrt", "fcmp", "fccmp", "fcsel", "fcvt", "scvtf", "ucvtf",
    "frint", "fmin", "fmax", "fmla", "fmls", "frecpe", "frsqrte",
)
NVRAM_BLACKLIST = {
    0x02CF3400, 0x02CF34B0, 0x02CF3840, 0x02CF3A60,
    0x02CF4760, 0x02CF49F0, 0x02CF6718, 0x02CF6F00,
    0x0165EA20, 0x0165EA30, 0x0165EA40,
}
FORBIDDEN_OBJ_RELOC_TYPES = {
    257: "R_AARCH64_ABS64", 258: "R_AARCH64_ABS32", 259: "R_AARCH64_ABS16",
    1025: "R_AARCH64_GLOB_DAT", 1026: "R_AARCH64_JUMP_SLOT", 1027: "R_AARCH64_RELATIVE",
}
FORBIDDEN_CLEANROOM_TOKS = tuple(
    bytes.fromhex(h).decode("ascii")
    for h in (
        "633a5c75736572735c", "2f75736572732f", "2f6d6e742f632f7573657273",
        "68726e74", "6b6f7a65", "3236396237316364",
        "736372617463682f736f6e792d6d6f64",
        "63646e2e", "676f6f676c6561706973", "6a7364656c697672", "756e706b67",
        "6b6f2d6669", "6261636b75705f7772697465", "6c6963656e73655f74797065",
    )
)


def run(cmd: list[str], cwd: Path | None = None) -> str:
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env)
    if r.returncode != 0:
        raise RuntimeError(f"Command failed ({r.returncode}): {' '.join(cmd)}\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}")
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
                        snm = self.buf[str_off + st_name : self.buf.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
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


def verify_libfsys_exports(libfsys: Elf64Img) -> dict[str, int]:
    found = {}
    for nm in REQUIRED_LIBFSYS_EXPORTS:
        assert nm in libfsys.dynsyms, f"Missing Ver. 2.01 libInfraFsys.so export {nm}!"
        found[nm] = libfsys.dynsyms[nm]
    print(f"  [LIBFSYS ABI] Verified {len(found)}/{len(REQUIRED_LIBFSYS_EXPORTS)} Ver. 2.01 libInfraFsys.so exports (SHA={libfsys.sha[:16]}...)")
    return found


def verify_source_invariants():
    for fname in ("wifi_gallery_core.h", "wifi_gallery_block.c", "wifi_gallery_loader.c", "pb_loader_packed_common.h"):
        p = COMMON_DIR / fname
        txt = p.read_text(encoding="utf-8")
        low = txt.lower()
        for tok in FORBIDDEN_CLEANROOM_TOKS:
            assert tok not in low, f"Forbidden token {tok!r} in {fname}!"
        assert '"/tmp/' not in txt, f"Forbidden NAND /tmp/ write path in {fname}!"
    blk = (COMMON_DIR / "wifi_gallery_block.c").read_text(encoding="utf-8")
    assert "fsys_sd_common.h" in blk, "Missing canonical fsys_sd_common.h SD resolver include!"
    assert "APPFW_DLSYM_GOT" in blk, "Missing APPFW_DLSYM_GOT guard!"
    assert "HttpOnly; SameSite=Strict" in blk, "Missing HttpOnly; SameSite=Strict cookie flags!"
    assert "X-Gallery-Pin" in blk, "Missing X-Gallery-Pin auth header!"
    assert "WGAL_MAX_SD_FDS" in blk, "Missing <= 3 SD FD cap!"
    # Extract WGAL_INDEX_HTML C string literal and verify embedded <script> JS syntax!
    m_html = re.search(r"static const char WGAL_INDEX_HTML\[\]\s*=\s*((?:\s*\"(?:\\.|[^\"\\])*\")+)\s*;", blk, re.S)
    assert m_html, "Could not locate WGAL_INDEX_HTML in wifi_gallery_block.c!"
    parts = re.findall(r'"((?:\\.|[^"\\])*)"', m_html.group(1))
    assert parts, "Empty WGAL_INDEX_HTML string literal!"
    html_text = "".join(
        re.sub(r"\\(.)", lambda m: {"n": "\n", "r": "\r", "t": "\t", '"': '"', "\\": "\\"}.get(m.group(1), "\\" + m.group(1)), s)
        for s in parts
    )
    m_js = re.search(r"<script>(.*?)</script>", html_text, re.S)
    assert m_js, "Missing <script>...</script> in WGAL_INDEX_HTML!"
    js_src = m_js.group(1)
    assert "doAuth(" in js_src and "})();" in js_src, "Malformed WGAL_INDEX_HTML script!"
    # Pure-Python balanced delimiter check (strings/regexes skipped)
    stk = []
    pairs = {")": "(", "}": "{", "]": "["}
    i, n = 0, len(js_src)
    while i < n:
        ch = js_src[i]
        if ch in ("'", '"'):
            q = ch; i += 1
            while i < n and js_src[i] != q:
                if js_src[i] == "\\": i += 1
                i += 1
            i += 1
            continue
        if ch == "/" and i + 1 < n and js_src[i + 1] not in ("/", "*"):
            # Skip simple regex literal if preceded by operator/delim
            prev = js_src[:i].rstrip()[-1:] if js_src[:i].rstrip() else ""
            if prev in ("(", ",", "=", "!", "&", "|", "?", ":", ";", "{"):
                i += 1
                while i < n and js_src[i] != "/":
                    if js_src[i] == "\\": i += 1
                    i += 1
                i += 1
                continue
        if ch in "({[":
            stk.append(ch)
        elif ch in ")}]":
            assert stk and stk[-1] == pairs[ch], f"Unbalanced JS delimiter {ch!r} at pos {i} in WGAL_INDEX_HTML!"
            stk.pop()
        i += 1
    assert not stk, f"Unclosed JS delimiters {stk!r} in WGAL_INDEX_HTML!"
    import shutil
    node_exe = shutil.which("node")
    if node_exe:
        with tempfile.TemporaryDirectory(prefix="_wgal_js_") as td:
            jsp = Path(td) / "gallery.js"
            jsp.write_text(js_src, encoding="utf-8", newline="\n")
            run([node_exe, "--check", str(jsp)])
        print(f"  [JS SYNTAX AUDIT] node --check PASS ({len(js_src)} B embedded script, 0 syntax errors)!")
    else:
        print(f"  [JS SYNTAX AUDIT] balanced-delimiter PASS ({len(js_src)} B embedded script)!")
    print("  [SOURCE AUDIT] 0 NAND /tmp/ paths, 0 CDNs, 0 leaks, strict Fsys/PIN/cookie/FD guards verified!")


def verify_anti_leak(appfw: Elf64Img):
    assert LEAF_MID not in FORBIDDEN_HIJACK_DIDX, f"Donor leaf 0x{LEAF_MID:04x} is in Ver. 2.01 hijack blacklist!"
    assert appfw.u16(LEAF_VA + 0x3E) == 0, f"Donor leaf 0x{LEAF_MID:04x} is LIVE (en9 != 0)!"
    assert appfw.u16(ROW_OWNER_VA + 0x3E) == 0, f"Row owner 0x{ROW_OWNER_MID:04x} is LIVE (en9 != 0)!"
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u32(LEAF_VA + 0x60) == 0xFFFFFFFF
    assert appfw.relative.get(LEAF_VA + 0x70) == 0x01BF20E0
    assert appfw.u32(LEAF_VA + 0xBC) == 0x00000B81
    for t in range(8):
        tva = 0x51DF8C8 + t * 0x2B30
        for g in range(appfw.u32(tva + 0x10)):
            gva = tva + 0x18 + g * 0x2E0
            for it in range(appfw.u32(gva + 0x08)):
                iva = gva + 0x10 + it * 24
                assert appfw.relative.get(iva + 8, 0) != LEAF_VA and appfw.u64(iva) != LEAF_MID
    leaf_parents, row_parents = [], []
    for i in range(112):
        ent = 0x51DF1C8 + i * 16
        cid, cva = appfw.u32(ent), appfw.relative.get(ent + 8, 0)
        if not cva or not appfw.in_relro(cva, 0x70):
            continue
        for k in range(appfw.u32(cva + 0x60)):
            ce = cva + 0x70 + k * 16
            clva, cdid = appfw.relative.get(ce + 8, 0), appfw.u64(ce)
            if clva == LEAF_VA or cdid == LEAF_MID:
                assert appfw.u16(cva + 0x4C) == 0 and appfw.u16(cva + 0x4E) == 0
                leaf_parents.append((cid, cva))
            if clva == ROW_OWNER_VA or cdid == ROW_OWNER_MID:
                row_parents.append((cid, cva))
    assert len(row_parents) == 0
    row_owners = {}
    live_leaves = 0
    for li in range(1425):
        lent = 0x51C1858 + li * 16
        ldidx = appfw.u32(lent)
        lva = appfw.relative.get(lent + 8, 0)
        if not lva:
            continue
        len9 = appfw.u16(lva + 0x3E)
        if len9 != 0:
            live_leaves += 1
        lnrows = appfw.u32(lva + 0x54)
        lrptr = appfw.relative.get(lva + 0x58, 0)
        if lnrows and lrptr:
            for ri in range(lnrows):
                row_owners.setdefault(lrptr + ri * ROW_BYTES, []).append((ldidx, lva, len9))
    for idx in range(len(ALIASES)):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        assert row_owners.get(rva, []) == [(ROW_OWNER_MID, ROW_OWNER_VA, 0)]
    assert struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + LEAF_MID * 8) == (LEAF_GRP, LEAF_MID)
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x03DD2960 + 8 * k)
        if a in ALIASES:
            assert g == LEAF_RBTREE_OLD, f"Alias {a} grp={g} != {LEAF_RBTREE_OLD}"
    for k in range(5424):
        ak, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if ak in ALIASES:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_BASE_VA + ALIASES.index(ak) * ROW_BYTES
    print(f"  [RADIO-LIST AUDIT] leaf 0x{LEAF_MID:04x} (0x{LEAF_VA:08x}, grp={LEAF_GRP}, scr=02e1/04b7, +70=1bf20e0, +bc=0b81, "
          f"{len(leaf_parents)} dead parent) + 6 orphan rows 0x{ROW_OWNER_MID:04x} (RB {LEAF_RBTREE_OLD}->{LEAF_GRP}, 0/{live_leaves} leaks)!")


def build_label_slots(appfw: Elf64Img):
    slots = []
    a0 = appfw.u32(LEAF_VA + 0x00)
    b0 = appfw.u32(LEAF_VA + 0x0C)
    assert (a0 >> 24) == 2 and (b0 >> 24) == 2, f"Unexpected leaf text IDs: {hex(a0)}, {hex(b0)}"
    slots.append((LEAF_VA + 0x00, LEAF_VA + 0x0C, a0, b0, LABELS_TXT[0]))
    for idx in range(len(ALIASES)):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ra = appfw.u32(rva + 0x08)
        rb = appfw.u32(rva + 0x10)
        assert (ra >> 24) == 2, f"Unexpected row[{idx}] la ID: {hex(ra)}"
        if (rb >> 24) == 2:
            slots.append((rva + 0x08, rva + 0x10, ra, rb, LABELS_TXT[idx + 1]))
        else:
            assert rb == 0xFFFFFFFF, f"Unexpected row[{idx}] lb ID: {hex(rb)}"
            slots.append((rva + 0x08, 0, ra, 0, LABELS_TXT[idx + 1]))
    return slots


def build_pool_header(path: Path, appfw: Elf64Img, libobj: Elf64Img, label_slots):
    g_dlsym = appfw.words(APPFW_DLSYM, 4)
    g_dsb   = appfw.words(APPFW_DRAW_STATE_B_FN, 4)
    assert g_dlsym[3] == 0xD61F0220, f"Unexpected dlsym@plt prologue: {[hex(w) for w in g_dlsym]}"
    lines = [
        "/* Auto-generated by build_wifi_gallery_v1.py - Ver. 2.01 verified addresses & prologues. */",
        f"#define WGAL_LEAF_SID          0x{LEAF_SID:x}u",
        f"#define WGAL_NLABELS           {len(label_slots)}u",
        f"#define APPFW_DLSYM            0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT        0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN  0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT 0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF 0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define LIBOBJ_INST            0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT          0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL            0x{LIBOBJ_IMPL:x}UL",
        f"static const u32 WGAL_ALIASES[{len(ALIASES)}] = {{ " + ", ".join(f"{a}u" for a in ALIASES) + " };",
        f"static const u32 G_DLSYM[4]        = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_DRAW_STATE_B[4] = {{ {fmt_u32(g_dsb)} }};",
        f"static const u32 G_OBJ_INST[7]     = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_OBJ_MKTEXT[8]   = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        "static const struct wgal_label_slot WGAL_LABELS[WGAL_NLABELS] = {",
    ]
    for va_a, va_b, exp_a, exp_b, txt in label_slots:
        assert len(txt) < 24 and txt.isascii(), f"Invalid label {txt!r}"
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
    assert appfw.u16(LEAF_VA + 0x3E) == 0, f"Donor leaf 0x{LEAF_MID:04x} must be dead (en9 == 0)!"
    assert appfw.u32(LEAF_VA + 0x54) == STOCK_NROWS
    assert appfw.relative[LEAF_VA + 0x58] == STOCK_ROWS_VA
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u32(LEAF_VA + 0x60) == 0xFFFFFFFF

    guards_d = [
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 10), b"", LEAF_VA + 0x20 - rw_delta),
        (LEAF_VA + 0x64, 0, appfw.at(LEAF_VA + 0x64, 4),  b"", LEAF_VA + 0x64 - rw_delta),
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
        assert struct.unpack_from("<I", row_buf, 0x18)[0] == 0x000004B7
        assert row_buf[0x1C : 0x1E] == b"\x01\x01"
        assert struct.unpack_from("<H", row_buf, 0x32)[0] == 0
        guards_d.append((rva, 0, bytes(row_buf[:8]), b"", rva - rw_delta))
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

    # Flip leaf en9 0->1 strictly LAST
    writes_d.append((LEAF_VA + 0x3E, 1, struct.pack("<H", 0), struct.pack("<H", 1), LEAF_VA + 0x3E - rw_delta))

    pb_ds = guards_d + labels_d + writes_d
    assert len(pb_ds) <= 64, f"PB_N_DS overflow: {len(pb_ds)}"
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - rw_delta == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert ob != nb

    pb_s0 = [
        (0x00000000, 0, appfw.buf[:16], b""),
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
        if mn.startswith(FP_ARITH_PREFIXES):
            raise AssertionError(f"{label}: forbidden FP-arith {mn} {ins.op_str} @ 0x{ins.address:x}")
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
        obj_p = td / "blk.o"
        elf_p = td / "blk.elf"
        bin_p = td / "blk.bin"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
             "-mgeneral-regs-only", "-std=gnu11", "-Oz", "-ffunction-sections", "-fdata-sections",
             "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
             "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
             "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
             "-fPIC", "-fvisibility=hidden", "-mcmodel=tiny", "-ffixed-x18",
             "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(COMMON_DIR),
             "-c", str(COMMON_DIR / "wifi_gallery_block.c"), "-o", str(obj_p)])
        audit_obj_zero_abs_relocs(obj_p)
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", "-Wl,--gc-sections", str(obj_p), "-o", str(elf_p)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 58)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {
            "wgal_avail", "wgal_get", "wgal_set", "wgal_commit",
            "wgal_cond", "wgal_worker_main", "wgal_putback", "__rodata_start",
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
        assert want <= set(syms) and syms["wgal_avail"] == 0x40, f"Missing syms: {want - set(syms)}"
        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        audit_isa(code[0x40:ro_s], 0x40, f"{DESIGN} PIC .text", forbid_adrp=True)

        md_g = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0 = syms["wgal_get"]
        g1 = min(v for v in syms.values() if v > g0)
        g_insns = list(md_g.disasm(code[g0:g1], g0))
        bad_g = [f"{i.mnemonic} {i.op_str}" for i in g_insns if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_g, f"wgal_get() must be 100% lock-free, saw {bad_g}"
        assert any(i.mnemonic == "ldr" and "#0x10" in i.op_str for i in g_insns[:10]), "wgal_get() did not load runtime H.data!"
        assert len(code) >= 2048, f"PIC block unexpectedly small ({len(code)} B)"

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for rb in block_rows:
            img += rb
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<8I", img, 0x18,
            syms["wgal_avail"], syms["wgal_get"], syms["wgal_set"], syms["wgal_commit"],
            syms["wgal_cond"], len(ALIASES), syms["wgal_worker_main"], syms["wgal_putback"],
        )
        audit_pb_block_zero_internal_str_ptrs(bytes(img), DESIGN)
        print(f"  [CAPSTONE PIC] 0 ADRP, 0 LSE, 0 FP-arith, 0 NVRAM, Section 1B 0 ptrs, lock-free wgal_get(), "
              f"code=0x40..0x{ro_s:x}, total={len(img)} B")
        return bytes(img), len(code), rows_off, syms


def audit_built_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF", f"L{level} size/ELF fail: {len(raw)}"
    assert b"libJit.so\x00" in raw, f"L{level} missing DT_SONAME libJit.so"
    assert DESIGN.encode("ascii") in raw, f"L{level} missing PB_DESIGN"
    assert embedded_block in raw, f"L{level} missing embedded PIC block!"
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
            fp_reg_re = re.compile(r"\b[vqdshb](?:[0-9]|[12][0-9]|3[01])\b")
            for idx_i, ins in enumerate(insns):
                mn = ins.mnemonic.lower()
                assert mn != "adrp", f"L{level} loader forbidden ADRP @ 0x{ins.address:x}"
                assert not mn.startswith(LSE_PREFIXES), f"L{level} loader LSE {mn}"
                assert not mn.startswith(FP_ARITH_PREFIXES), f"L{level} loader FP {mn}"
                assert not fp_reg_re.search(ins.op_str.lower()), f"L{level} loader FP/SIMD reg {mn} {ins.op_str}"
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
    for d in (_paths.HELPER_PP_DIR, _paths.HELPER_DIR, REPO_ROOT / ".build_work"):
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
    test_c = REPO_ROOT / "tools" / "tests" / "test_wifi_gallery_v1.c"
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        exe_host = td / "test_wifi_gallery_host.exe"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
             f"-I{COMMON_DIR}", str(test_c), "-o", str(exe_host)])
        out_h = run([str(exe_host)], cwd=td).strip()
        assert "0 failed" in out_h, f"Host test failed:\n{out_h}"
        print(f"  [HOST C TEST] {out_h}")

        if not skip_qemu:
            wsl_test_c = "/mnt/" + str(test_c.resolve())[0].lower() + "/" + str(test_c.resolve())[3:].replace("\\", "/")
            wsl_inc    = "/mnt/" + str(COMMON_DIR.resolve())[0].lower() + "/" + str(COMMON_DIR.resolve())[3:].replace("\\", "/")
            out_g = run(["wsl", "-d", "Ubuntu", "--", "bash", "-ec",
                         f"trap 'rm -f /tmp/w54_test_wgal_gcc' EXIT; "
                         f"gcc -O2 -Wall -Wextra -Werror -DHOST_TEST=1 -std=gnu11 -I'{wsl_inc}' '{wsl_test_c}' -lm -lpthread -o /tmp/w54_test_wgal_gcc; "
                         f"/tmp/w54_test_wgal_gcc"]).strip()
            assert "0 failed" in out_g, f"WSL2 GCC test failed:\n{out_g}"
            print(f"  [WSL2 GCC TEST] {out_g}")

        a64_bin = STAGE_ROOT / "_tmp_test_wgal_a64"
        try:
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
                 "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11", "-pthread",
                 f"-I{COMMON_DIR}", str(test_c), "-o", str(a64_bin)])
            if not skip_qemu:
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                wsl_qemu = f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static"
                wsl_bin  = "/mnt/c/" + str(a64_bin.resolve())[3:].replace("\\", "/")
                out_q = run(["wsl", "-d", "Ubuntu", "--", wsl_qemu, "-cpu", "cortex-a53", wsl_bin]).strip()
                assert "TARGET=AArch64" in out_q and "LOOPBACK_HTTP=PASS" in out_q and "0 failed" in out_q, (
                    f"QEMU AArch64 loopback test failed:\n{out_q}"
                )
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
    apply_steps = [{"level": 37, "design": p, "so_path": find_so(37, p)} for p in peers]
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
    assert len(cb_hits) == 1, f"Expected 1 callback for 0x{LEAF_MID:04x}, got {cb_hits}"
    cb0 = cb_hits[0]
    assert cb0.get("transitions_ok") == len(ALIASES) and cb0.get("row_runtime_labels") == len(ALIASES), f"Bad cb: {cb0}"
    print(f"  [LAYER-1 QEMU] PASS (all_ok=True, menu_walker ok, live_leaf_leaks=0/{leaks.get('live_leaves_checked', 0)}, "
          f"didx=0x{LEAF_MID:04x} transitions={cb0['transitions_ok']}/{len(ALIASES)} labels={cb0['row_runtime_labels']}/{len(ALIASES)}, clean L38 putback!)")
    return rep


def deploy_dual_kits(hdr_path: Path, pins: dict, des_path: Path):
    kits = [MOD_ROOT / k for k in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1") if (MOD_ROOT / k).is_dir()]
    assert len(kits) == 2, f"Expected both sibling kits, found {kits}"
    hdr_sha = hashlib.sha256(hdr_path.read_bytes()).hexdigest()
    des_sha = hashlib.sha256(des_path.read_bytes()).hexdigest()
    for kit in kits:
        ct6 = kit / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
        des = kit / "windows" / "tools" / "modding" / "designs"
        for sub in ("helper_pp", "helper"):
            dst_h = ct6 / sub / hdr_path.name
            dst_h.parent.mkdir(parents=True, exist_ok=True)
            _paths.safe_copy2(hdr_path, dst_h)
            assert hashlib.sha256(dst_h.read_bytes()).hexdigest() == hdr_sha, f"Header parity mismatch on {dst_h}"
        for lv, info in sorted(pins.items()):
            src_so = Path(info["path"])
            dst_so = ct6 / "helper_c2" / src_so.name
            dst_so.parent.mkdir(parents=True, exist_ok=True)
            _paths.safe_copy2(src_so, dst_so)
            assert hashlib.sha256(dst_so.read_bytes()).hexdigest() == info["sha256"], f"SO parity mismatch on {dst_so}"
        dst_d = des / des_path.name
        dst_d.parent.mkdir(parents=True, exist_ok=True)
        _paths.safe_copy2(des_path, dst_d)
        assert hashlib.sha256(dst_d.read_bytes()).hexdigest() == des_sha, f"Design parity mismatch on {dst_d}"
    print(f"  [DUAL-KIT DEPLOY] Mirrored {DESIGN} header, L36/37/38 .so, and design JSON identically to {len(kits)} kits!")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--skip-qemu", action="store_true")
    ap.add_argument("--deploy", action="store_true", help="Mirror built artifacts identically to both sibling kits.")
    args = ap.parse_args()

    print(f"=== Building {DESIGN} (Wave 36: PIN-Gated 5 GHz Wi-Fi Browser Gallery & LUT Uploader) ===")
    verify_source_invariants()
    appfw   = Elf64Img(APPFW_P, EXP_SHA_APPFW)
    libobj  = Elf64Img(LIBOBJ_P, EXP_SHA_LIBOBJ)
    libfsys = Elf64Img(LIBFSYS_P, EXP_SHA_LIBFSYS)
    fsys_exports = verify_libfsys_exports(libfsys)
    verify_anti_leak(appfw)

    label_slots = build_label_slots(appfw)
    pb_s0, pb_ds, pb_ptr, block_rows = build_sites(appfw, label_slots)
    audit_peer_collisions(pb_ds, pb_ptr)

    for d in (STAGE_PP, STAGE_C2, STAGE_DES):
        d.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=STAGE_ROOT, prefix="_pool_") as td_s:
        pool_h = Path(td_s) / "wifi_gallery_pool.h"
        build_pool_header(pool_h, appfw, libobj, label_slots)
        blk_img, blk_raw_len, rows_off, syms = compile_pic_block(pool_h, block_rows)

    role_off = {
        "rows": rows_off,
        "avail": syms["wgal_avail"], "get": syms["wgal_get"],
        "set": syms["wgal_set"], "commit": syms["wgal_commit"],
        "cond": syms["wgal_cond"],
    }
    hdr_lines = [
        f"/* Generated by tools/builders/build_wifi_gallery_v1.py: {DESIGN}. Volatile RAM-only. */",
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
    ] + [f"    {{ 0x07602f70u, {al}, {LEAF_RBTREE_OLD}, {LEAF_GRP} }}," for al in ALIASES] + [
        "};",
        f"static const u8 pb_block[{len(blk_img)}] = {{",
    ]
    for i in range(0, len(blk_img), 16):
        hdr_lines.append("    " + hx(blk_img[i : i + 16]) + ",")
    hdr_lines.append("};")

    hdr_path = STAGE_PP / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="ascii", newline="\n")

    # Internal packed site-table header for Level 37 only (keeps expected_pb_*.h 100% standard
    # for L36/L38 & readback_expectations, and keeps pb_block 100% uncompressed verbatim!)
    rw_delta = appfw.rw_delta(LEAF_VA)
    assert all(fo == va - rw_delta for va, _, _, _, fo in pb_ds), "pb_ds foff != va - rw_delta"
    assert all(foff == va - rw_delta and role_off[role] <= 0xFFFF for va, foff, _, role in pb_ptr)
    assert 0 <= LEAF_RBTREE_OLD <= 0xFFFF and 0 <= LEAF_GRP <= 0xFFFF
    def pack_sites(items):
        buf = bytearray()
        for va, k, ob, nb in items:
            assert 1 <= len(ob) <= 16
            buf += struct.pack("<IBB", va, len(ob), k) + ob
            if k == 1:
                assert len(nb) == len(ob)
                buf += nb
        return bytes(buf)
    s0_pk = pack_sites(pb_s0)
    ds_pk = pack_sites([(va, k, ob, nb) for va, k, ob, nb, _ in pb_ds])
    pk_lines = [
        f"/* Internal packed-site L37 header for {DESIGN} (pb_block stays 100% uncompressed!). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_RW_DELTA 0x{rw_delta:x}ULL",
        "#define PB_MAX 64",
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define PB_N_TREE {len(ALIASES)}",
        f"#define PB_BLOCK_BYTES {len(blk_img)}UL",
        f"static const u8 pb_s0_pk[{len(s0_pk)}] = {{",
    ]
    for i in range(0, len(s0_pk), 16):
        pk_lines.append("    " + hx(s0_pk[i : i + 16]) + ",")
    pk_lines += ["};", f"static const u8 pb_ds_pk[{len(ds_pk)}] = {{"]
    for i in range(0, len(ds_pk), 16):
        pk_lines.append("    " + hx(ds_pk[i : i + 16]) + ",")
    pk_lines += ["};", "static const struct pb_ptr pb_ptr[PB_N_PTR] = {"]
    for va, foff, old_t, role in pb_ptr:
        pk_lines.append(f"    {{ 0x{va:x}, 0x{old_t:x}, 0x{role_off[role]:x} }},")
    pk_lines += ["};", f"static const volatile struct pb_treev pb_trees[{len(ALIASES)}] = {{"]
    for al in ALIASES:
        pk_lines.append(f"    {{ 0x07602f70u, {al}, {LEAF_RBTREE_OLD}, {LEAF_GRP} }},")
    pk_lines += ["};", f"static const u8 pb_block[{len(blk_img)}] = {{"]
    for i in range(0, len(blk_img), 16):
        pk_lines.append("    " + hx(blk_img[i : i + 16]) + ",")
    pk_lines.append("};")
    pk_hdr_path = STAGE_ROOT / f"expected_pb_{DESIGN}_pk.h"
    pk_hdr_path.write_text("\n".join(pk_lines) + "\n", encoding="ascii", newline="\n")

    loader_c = _paths.find_file("wifi_gallery_loader.c")
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-mno-implicit-float",
        "-mcmodel=tiny", "-std=gnu11", "-Oz",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize", "-mno-outline-atomics",
        "-ffunction-sections", "-fdata-sections", "-fmerge-all-constants", "-fno-ident",
        "-fno-jump-tables", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
        "-shared", "-fPIC", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-Wall", "-Wextra", "-Werror", f"-I{COMMON_DIR}",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,--gc-sections",
        "-Wl,-z,norelro", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    pins = {}
    for lv in (36, 37, 38):
        out_so = STAGE_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else ([f'-DPB_PK_H="{pk_hdr_path.resolve().as_posix()}"'] if lv == 37 else [])
        run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{hdr_path.resolve().as_posix()}"'] + extra +
            [str(loader_c), "-o", str(out_so)])
        audit_built_so(out_so, lv, blk_img)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        free_b = 65520 - len(raw)
        if lv == 37:
            assert free_b >= 1500, f"L37 headroom below 1500 B target: {free_b} B ({len(raw)} B)"
        print(f"  [L{lv} SO] {out_so.name}: {len(raw):5d} B (free {free_b:5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw), "path": str(out_so)}

    skip_qemu = args.skip_qemu or _paths.skip_qemu()
    run_c_unit_tests(skip_qemu=skip_qemu)
    run_c2_selftests(pins)
    l1_rep = None
    if not skip_qemu:
        l1_rep = run_layer1_coexistence_smoke(pins)

    des_doc = {
        "design": DESIGN, "build": "a7c2_201", "camera": "ILCE-7CM2 (a7C II, Ver. 2.01)",
        "title": "Wave 36 Feature 1: Opt-In PIN-Gated 5 GHz Wi-Fi Browser Gallery & Volatile RAM .cube LUT Uploader",
        "donor_leaf": {
            "didx": hex(LEAF_MID), "va": hex(LEAF_VA), "grp": LEAF_GRP, "sid": hex(LEAF_SID),
            "tab": "Tab 5 Group 2 (Network)",
            "stock_nrows": STOCK_NROWS, "active_nrows": len(ALIASES),
            "rows_va": hex(ROW_BASE_VA), "aliases": ALIASES,
        },
        "labels": LABELS_TXT,
        "pic_block_bytes": len(blk_img),
        "pic_code_bytes": blk_raw_len,
        "symbols": {k: hex(v) for k, v in sorted(syms.items())},
        "libfsys_sha256": libfsys.sha,
        "libfsys_exports_verified": {k: hex(v) for k, v in sorted(fsys_exports.items())},
        "levels": pins,
        "layer1_qemu_ok": bool(l1_rep and l1_rep.get("all_ok")),
    }
    des_path = STAGE_DES / f"{DESIGN}.json"
    des_path.write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8", newline="\n")
    (STAGE_ROOT / "build_wifi_gallery_v1_report.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8", newline="\n")
    if args.deploy:
        deploy_dual_kits(hdr_path, pins, des_path)
    print("\n=== SHA-256 PINS (wifi_gallery_c2_v1) ===")
    for lv, info in sorted(pins.items()):
        print(f'    ({lv}, "{DESIGN}"): "{info["sha256"]}",  # {info["bytes"]:,} B (free {65520 - info["bytes"]:,} B)')
    print(f"\n=== PASS: {DESIGN} built, tested, audited & staged under {STAGE_ROOT} ===")


if __name__ == "__main__":
    main()
