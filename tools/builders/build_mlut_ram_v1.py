#!/usr/bin/env python3
"""
build_mlut_ram_v1.py — Build, Capstone-Audit (0 ADRP, 0 LSE, 0 NVRAM, 0 /usr/data/lut writes),
                       and Collision-Check Wave 15 Track 3:
                       Live S-Log3 33^3 .cube RAM MLUT Selector (`mlut_ram_c2_v1`, Levels 36/37/38)
                       for Sony ILCE-7CM2 (a7C II, Ver. 2.01).

STRICT ISOLATION:
  - Reads Ver. 2.01 firmware images & KIT_HELPER/readcheck.c READ-ONLY.
  - Writes ALL outputs strictly inside `wave15_staging/mlut_usb/`.
  - ZERO modifications to Wave 14.1 production kits or launchers!
"""
from __future__ import annotations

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

def _resolve_mod_root() -> Path:
    import os as _os
    env_root = _os.environ.get("A7CII_MOD_ROOT")
    if env_root:
        return Path(env_root).resolve()
    here = Path(__file__).resolve().parent
    for cand in (here, here.parent, here.parent.parent, here.parent.parent.parent, Path.cwd().resolve()):
        if (cand / "unpacked_201").is_dir() and (cand / "a7cii-open-gate-kit-v1").is_dir():
            return cand
    return here

MOD_ROOT = _resolve_mod_root()
STAGE_DIR  = MOD_ROOT / "wave15_staging" / "mlut_usb"
PY         = MOD_ROOT / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"
DEV        = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P    = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P   = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"

KIT_CT6    = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_HELPER = KIT_CT6 / "helper"
KIT_PP     = KIT_CT6 / "helper_pp"

DESIGN      = "mlut_ram_c2_v1"
MLUT_MAGIC  = 0x52544C4D  # 'MLTR'
DATA_WORDS  = 20
RW_DELTA    = 0x10000
ROW_BYTES   = 0xB8
LEAF_BYTES  = 0xC0

# Exclusive Wave 15 Track 3 appFw.so resources (ZERO collisions!)
LEAF_VA       = 0x059ECA18  # didx=0x263 (611), grp=602 (0x25a), sid=0x6d3, en9=0, 27 native rows @ 0x59d5f78
LEAF_DIDX     = 0x0263
LEAF_GRP      = 602
LEAF_SID      = 0x06D3
ROWS_VA       = 0x059D5F78
NROWS         = 19          # 0=Off, 1=S-709, 2..17=RAM #1..#16, 18=Import SD *.cube
ALIAS_BASE    = 2590

# Exclusive Custom Key (0x021600b9, 0x021600ba) from dead leaf 0x05a43b08 (mid=399, didx=0x198)
CK_EV0        = 0x021600B9
CK_EV1        = 0x021600BA
CK_DONOR_GRP  = 399
CK_DONOR_DIDX = 0x0198
CK_GRP14_HDR  = 0x03E52424  # gid=14, cnt=9
CK_SLOT2_VA   = 0x03E52650  # slot[2]: didx 0x198 -> 0x263
CK_SLOT2_KT   = 0x03E526D2  # 14 B keytype mask (all 0 -> Still+Movie assignable)
CK_KEYTYPES   = bytes([1, 1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0])
CK_PTR_VA     = 0x0595E098  # R_AARCH64_RELATIVE -> 0x01b2e238 (0x021600b9 direct 1-press handler!)

# Exclusive appFw.so RX Cave Slice: 0x016566b0..0x01656750 (160 B max; we use 124 B = 0x7c B!)
APPFW_CAVE_VA      = 0x016566B0
APPFW_CAVE_LIMIT   = 0x01656750
APPFW_HOOK_LOAD    = 0x03021228  # load_user_lut(u32 idx, struct lut_buf *out)
APPFW_HOOK_EXIST   = 0x03021338  # lut_remove_bin(u32 idx)
APPFW_HOOK_ISBIN   = 0x02887B58  # ret inside get_is_bin_lut_table (0x2887b48..0x2887b58)

# Verified Ver. 2.01 appFw.so & libObj.so runtime functions/offsets
APPFW_FN_MEM_ALLOC     = 0x03020F70
APPFW_FN_COPY_TO_DMM   = 0x030210C8
APPFW_FN_IPC_SET_USER  = 0x034CFAC8
APPFW_FN_MPR_SET_VFX   = 0x034C6418
APPFW_FN_DISP_LUT_VAL  = 0x028672D4
APPFW_FN_SEL_LUT_VAL   = 0x028696C4
APPFW_FN_PROP_NOTIFY1  = 0x02506FF0
APPFW_FN_PROP_NOTIFY2  = 0x02506218
APPFW_FN_DRAW_STATE_B  = 0x01E4C4DC

LIBOBJ_INST            = 0x00174F78
LIBOBJ_MKTEXT          = 0x0012459C

FORBIDDEN_NVRAM_U32  = (0x02CF195C, 0x02CF01FC, 0x0165EB40, 0x035AA8C0, 0x01C2732C)
FORBIDDEN_NVRAM_TOKS = (
    "02cf195c", "02cf01fc", "165eb40", "35aa8c0", "1c2732c",
    "backup_write", "nvram_save", "bk_write", "bk_sync", "license_type_",
    "/usr/data/lut",
)
FORBIDDEN_LSE_PREFIXES = (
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
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    return hx(b.ljust(16, b"\x00"))


def fmt_u32(ws) -> str:
    return ", ".join(f"0x{w:08x}u" for w in ws)


def audit_zero_nvram_text(txt: str, label: str):
    low = txt.lower()
    for line in low.splitlines():
        s = line.strip()
        if s.startswith("*") or s.startswith("/*") or s.startswith("//") or s.startswith("#"):
            continue
        for tok in FORBIDDEN_NVRAM_TOKS:
            assert tok not in s, f"FORBIDDEN token '{tok}' in {label}: {line}"


def audit_zero_nvram_bytes(blob: bytes, label: str):
    for w in FORBIDDEN_NVRAM_U32:
        assert struct.pack("<I", w) not in blob, f"FORBIDDEN NVRAM addr 0x{w:08x} in {label}"
    assert b"LICENSE_TYPE_" not in blob, f"FORBIDDEN LICENSE_TYPE_ in {label}"
    assert b"/usr/data/lut" not in blob, f"FORBIDDEN /usr/data/lut in {label}"


# =========================================================================
# 1. Assemble & Capstone-Audit ZERO-ADRP 124 B RX Cave (0x016566b0..0x0165672b)
# =========================================================================
def enc_b(pc: int, target: int) -> int:
    d = (target - pc) // 4
    assert -(1 << 25) <= d < (1 << 25) and (target - pc) % 4 == 0
    return 0x14000000 | (d & 0x03FFFFFF)


def enc_adr(rd: int, pc: int, target: int) -> int:
    d = target - pc
    assert -(1 << 20) <= d < (1 << 20)
    immlo = d & 3
    immhi = (d >> 2) & 0x7FFFF
    return 0x10000000 | (immlo << 29) | (immhi << 5) | (rd & 31)


def enc_movz_w(rd: int, imm16: int) -> int:
    return 0x52800000 | ((imm16 & 0xFFFF) << 5) | (rd & 31)


def enc_movk_w(rd: int, imm16: int, lsl16: bool = True) -> int:
    hw = 1 if lsl16 else 0
    return 0x72800000 | (hw << 21) | ((imm16 & 0xFFFF) << 5) | (rd & 31)


def enc_movz_x(rd: int, imm16: int) -> int:
    return 0xD2800000 | ((imm16 & 0xFFFF) << 5) | (rd & 31)


def enc_movk_x(rd: int, imm16: int, hw: int = 1) -> int:
    return 0xF2800000 | ((hw & 3) << 21) | ((imm16 & 0xFFFF) << 5) | (rd & 31)


def enc_cbz_x(rt: int, pc: int, target: int) -> int:
    d = (target - pc) // 4
    assert -(1 << 18) <= d < (1 << 18)
    return 0xB4000000 | ((d & 0x7FFFF) << 5) | (rt & 31)


def enc_bcond(cond: int, pc: int, target: int) -> int:
    d = (target - pc) // 4
    assert -(1 << 18) <= d < (1 << 18)
    return 0x54000000 | ((d & 0x7FFFF) << 5) | (cond & 0xF)


def build_rx_cave():
    base = APPFW_CAVE_VA
    va_load       = base + 0x00
    va_exist      = base + 0x0C
    va_isbin      = base + 0x18
    va_isbin_fb   = base + 0x24
    va_load_fb    = base + 0x28
    va_exist_fb   = base + 0x30
    va_dispatch   = base + 0x38
    va_fb_br      = base + 0x78

    # Verify stock displaced instructions at the 3 hook sites
    stock_load  = appfw.u32(APPFW_HOOK_LOAD)
    stock_exist = appfw.u32(APPFW_HOOK_EXIST)
    stock_isbin = appfw.u32(APPFW_HOOK_ISBIN)
    assert stock_load  == 0xA9B97BFD, f"0x3021228 stock mismatch: 0x{stock_load:08x}"   # stp x29, x30, [sp, #-0x70]!
    assert stock_exist == 0xA9BC7BFD, f"0x3021338 stock mismatch: 0x{stock_exist:08x}"  # stp x29, x30, [sp, #-0x40]!
    assert stock_isbin == 0xD65F03C0, f"0x2887b58 stock mismatch: 0x{stock_isbin:08x}"  # ret

    # Delta from va_dispatch (`adr x16, #0`) to LEAF_VA + 0xa8 (avail ptr)
    delta = (LEAF_VA + 0xA8) - va_dispatch
    assert 0 < delta < (1 << 32)

    words = [
        # +0x00: cave_load (3 insns)
        enc_movz_w(15, 0x34),                      # +0x00: mov w15, #0x34 (e_hook_load)
        enc_adr(14, va_load + 4, va_load_fb),      # +0x04: adr x14, cave_load_fb
        enc_b(va_load + 8, va_dispatch),           # +0x08: b   cave_dispatch

        # +0x0c: cave_exist (3 insns)
        enc_movz_w(15, 0x38),                      # +0x0c: mov w15, #0x38 (e_hook_exist)
        enc_adr(14, va_exist + 4, va_exist_fb),    # +0x10: adr x14, cave_exist_fb
        enc_b(va_exist + 8, va_dispatch),          # +0x14: b   cave_dispatch

        # +0x18: cave_isbin (3 insns)
        enc_movz_w(15, 0x3C),                      # +0x18: mov w15, #0x3c (e_hook_isbin)
        enc_adr(14, va_isbin + 4, va_isbin_fb),    # +0x1c: adr x14, cave_isbin_fb
        enc_b(va_isbin + 8, va_dispatch),          # +0x20: b   cave_dispatch

        # +0x24: cave_isbin_fb (1 insn)
        0xD65F03C0,                                # +0x24: ret

        # +0x28: cave_load_fb (2 insns) — also called directly by mlut_hook_load for stock fallback!
        stock_load,                                # +0x28: stp x29, x30, [sp, #-0x70]!
        enc_b(va_load_fb + 4, APPFW_HOOK_LOAD + 4),# +0x2c: b   #0x302122c

        # +0x30: cave_exist_fb (2 insns) — also called directly by mlut_hook_exist for stock fallback!
        stock_exist,                               # +0x30: stp x29, x30, [sp, #-0x40]!
        enc_b(va_exist_fb + 4, APPFW_HOOK_EXIST + 4), # +0x34: b #0x302133c

        # +0x38: cave_dispatch (17 insns, ZERO ADRP!)
        enc_adr(16, va_dispatch, va_dispatch),             # +0x38: adr  x16, #0
        enc_movz_x(17, delta & 0xFFFF),                    # +0x3c: movz x17, #(delta & 0xffff)
        enc_movk_x(17, (delta >> 16) & 0xFFFF, hw=1),      # +0x40: movk x17, #(delta >> 16), lsl #16
        0xF8716A10,                                        # +0x44: ldr  x16, [x16, x17]
        0xD1010210,                                        # +0x48: sub  x16, x16, #0x40
        enc_cbz_x(16, va_dispatch + 0x14, va_fb_br),       # +0x4c: cbz  x16, fb
        0xF2402E1F,                                        # +0x50: tst  x16, #0xfff
        enc_bcond(1, va_dispatch + 0x1C, va_fb_br),        # +0x54: b.ne fb
        0xB9400211,                                        # +0x58: ldr  w17, [x16]
        enc_movz_w(13, MLUT_MAGIC & 0xFFFF),               # +0x5c: movz w13, #0x4c4d
        enc_movk_w(13, (MLUT_MAGIC >> 16) & 0xFFFF, True), # +0x60: movk w13, #0x5254, lsl #16
        0x6B0D023F,                                        # +0x64: cmp  w17, w13
        enc_bcond(1, va_dispatch + 0x30, va_fb_br),        # +0x68: b.ne fb
        0xB86F6A11,                                        # +0x6c: ldr  w17, [x16, x15]
        0x8B314210,                                        # +0x70: add  x16, x16, w17, uxtw
        0xD61F0200,                                        # +0x74: br   x16
        0xD61F01C0,                                        # +0x78: br   x14 (fb)
    ]

    cave_bytes = struct.pack(f"<{len(words)}I", *words)
    assert len(cave_bytes) == 0x7C == 124
    assert base + len(cave_bytes) <= APPFW_CAVE_LIMIT

    patch_load  = struct.pack("<I", enc_b(APPFW_HOOK_LOAD, va_load))
    patch_exist = struct.pack("<I", enc_b(APPFW_HOOK_EXIST, va_exist))
    patch_isbin = struct.pack("<I", enc_b(APPFW_HOOK_ISBIN, va_isbin))

    # Strict Capstone audit of RX cave & all 3 branch patches
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(cave_bytes, base))
    assert len(insns) == len(words), f"Decode mismatch in RX cave: {len(insns)} != {len(words)}"
    for ins in insns:
        mn = ins.mnemonic.lower()
        assert mn != "adrp", f"FORBIDDEN ADRP in RX cave @ 0x{ins.address:x}: {mn} {ins.op_str}"
        for lse in FORBIDDEN_LSE_PREFIXES:
            assert not mn.startswith(lse), f"FORBIDDEN LSE '{mn}' in RX cave @ 0x{ins.address:x}"

    imap = {ins.address: f"{ins.mnemonic} {ins.op_str}".strip() for ins in insns}
    assert imap[va_dispatch + 0x00] == f"adr x16, #0x{va_dispatch:x}", imap[va_dispatch + 0x00]
    assert imap[va_dispatch + 0x0C] == "ldr x16, [x16, x17]", imap[va_dispatch + 0x0C]
    assert imap[va_dispatch + 0x10] == "sub x16, x16, #0x40", imap[va_dispatch + 0x10]
    assert imap[va_dispatch + 0x18] == "tst x16, #0xfff", imap[va_dispatch + 0x18]
    assert imap[va_dispatch + 0x34] == "ldr w17, [x16, x15]", imap[va_dispatch + 0x34]
    assert imap[va_dispatch + 0x38] == "add x16, x16, w17, uxtw", imap[va_dispatch + 0x38]
    assert imap[va_dispatch + 0x3C] == "br x16", imap[va_dispatch + 0x3C]
    assert imap[va_fb_br]           == "br x14", imap[va_fb_br]
    assert imap[va_load_fb + 4]     == f"b #0x{APPFW_HOOK_LOAD + 4:x}", imap[va_load_fb + 4]
    assert imap[va_exist_fb + 4]    == f"b #0x{APPFW_HOOK_EXIST + 4:x}", imap[va_exist_fb + 4]

    for pva, pb, tgt in (
        (APPFW_HOOK_LOAD, patch_load, va_load),
        (APPFW_HOOK_EXIST, patch_exist, va_exist),
        (APPFW_HOOK_ISBIN, patch_isbin, va_isbin),
    ):
        di = list(md.disasm(pb, pva))
        assert len(di) == 1 and di[0].mnemonic == "b" and di[0].op_str == f"#0x{tgt:x}", (hex(pva), di)

    print(f"  RX cave audited: 0x{base:08x}..0x{base+len(cave_bytes):08x} ({len(cave_bytes)} B, 0 ADRP, 0 LSE)")
    return cave_bytes, patch_load, patch_exist, patch_isbin, va_load_fb, va_exist_fb


cave_bytes, patch_load, patch_exist, patch_isbin, va_load_fb, va_exist_fb = build_rx_cave()


# =========================================================================
# 2. Generate mlut_ram_pool.h (Ver. 2.01 Prologue Guards & Initial Labels)
# =========================================================================
def make_pool_header():
    g_inst         = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext       = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_mem_alloc    = struct.unpack("<6I", appfw.at(APPFW_FN_MEM_ALLOC, 24))
    g_copy_to_dmm  = struct.unpack("<6I", appfw.at(APPFW_FN_COPY_TO_DMM, 24))
    g_ipc_set_user = struct.unpack("<6I", appfw.at(APPFW_FN_IPC_SET_USER, 24))
    g_mpr_set_vfx  = struct.unpack("<6I", appfw.at(APPFW_FN_MPR_SET_VFX, 24))
    g_disp_lut_fn  = struct.unpack("<5I", appfw.at(APPFW_FN_DISP_LUT_VAL, 20))
    g_sel_lut_fn   = struct.unpack("<5I", appfw.at(APPFW_FN_SEL_LUT_VAL, 20))
    g_prop_n1      = struct.unpack("<6I", appfw.at(APPFW_FN_PROP_NOTIFY1, 24))
    g_prop_n2      = struct.unpack("<2I", appfw.at(APPFW_FN_PROP_NOTIFY2, 8))
    g_draw_state_b = struct.unpack("<7I", appfw.at(APPFW_FN_DRAW_STATE_B, 28))

    # 1 leaf title/help + 19 native rows (Off, S-709, RAM #1..#16, Import SD *.cube)
    row_texts = ["Off (Stock)", "S-709"] + [f"RAM #{i}" for i in range(1, 17)] + ["Import SD *.cube"]
    assert len(row_texts) == NROWS

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), "RAM MLUT Select"),
    ]
    for i, txt in enumerate(row_texts):
        assert len(txt) < 20
        rva = ROWS_VA + i * ROW_BYTES
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))

    lines = [
        "/* Auto-generated by build_mlut_ram_v1.py from Ver. 2.01 appFw.so & libObj.so */",
        f"#define MLUT_NLABELS          {len(labels)}u",
        f"#define MLUT_CAVE_VA          0x{APPFW_CAVE_VA:08x}UL",
        f"#define MLUT_CAVE_FB_LOAD     0x{va_load_fb:08x}UL",
        f"#define MLUT_CAVE_FB_EXIST    0x{va_exist_fb:08x}UL",
        f"static const u32 G_MEM_ALLOC[6]     = {{ {fmt_u32(g_mem_alloc)} }};",
        f"static const u32 G_COPY_TO_DMM[6]   = {{ {fmt_u32(g_copy_to_dmm)} }};",
        f"static const u32 G_IPC_SET_USER[6]  = {{ {fmt_u32(g_ipc_set_user)} }};",
        f"static const u32 G_MPR_SET_VFX[6]   = {{ {fmt_u32(g_mpr_set_vfx)} }};",
        f"static const u32 G_DISP_LUT_FN[5]   = {{ {fmt_u32(g_disp_lut_fn)} }};",
        f"static const u32 G_SEL_LUT_FN[5]    = {{ {fmt_u32(g_sel_lut_fn)} }};",
        f"static const u32 G_PROP_NOTIFY1[6]  = {{ {fmt_u32(g_prop_n1)} }};",
        f"static const u32 G_PROP_NOTIFY2[2]  = {{ {fmt_u32(g_prop_n2)} }};",
        f"static const u32 G_DRAW_STATE_B[7]  = {{ {fmt_u32(g_draw_state_b)} }};",
        "#ifndef MLUT_NO_LABELS",
        f"static const u32 G_INST[7]          = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]        = {{ {fmt_u32(g_mktext)} }};",
        "static const struct mlut_label_slot MLUT_LABELS[MLUT_NLABELS] = {",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:07x}u, 0x{va_b:07x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    lines.append("#endif")
    return "\n".join(lines) + "\n", labels


pool_hdr_txt, mlut_labels = make_pool_header()
(STAGE_DIR / "mlut_ram_pool.h").write_text(pool_hdr_txt, encoding="ascii", newline="\n")


# =========================================================================
# 3. Build appFw.so Site Tables (pb_s0, pb_ds, pb_ptr, pb_trees)
# =========================================================================
def build_sites():
    # Verify donor leaf 0x059eca18 stock Ver. 2.01 invariants
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x18) == 0x20000001 and appfw.u32(LEAF_VA + 0x1C) == 0x20000001
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1
    assert appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 4) == b"\x01\x01\x00\x00"  # Still + Movie visible!
    assert struct.unpack("<H", appfw.at(LEAF_VA + 0x3E, 2))[0] == 0
    assert appfw.u32(LEAF_VA + 0x54) == 27
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_VA
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert (LEAF_VA + 0x88) not in appfw.relative and appfw.u32(LEAF_VA + 0x88) == 0
    assert appfw.u32(LEAF_VA + 0x90) == 1

    # Verify all 19 native rows @ 0x059d5f78 (stride 0xb8)
    row_en_sites = []
    for i in range(NROWS):
        rva = ROWS_VA + i * ROW_BYTES
        assert appfw.in_relro(rva, ROW_BYTES)
        assert struct.unpack("<ii", appfw.at(rva, 8)) == (ALIAS_BASE + i, ALIAS_BASE + i)
        assert appfw.at(rva + 0x1C, 2) == b"\x01\x01"
        assert struct.unpack("<H", appfw.at(rva + 0x32, 2))[0] == 0
        assert struct.unpack("<II", appfw.at(rva + 0x60, 8)) == (i, LEAF_SID)
        assert appfw.relative[rva + 0x58] == 0x01BF20E0  # mov w0, #1; ret
        assert (rva + 0x98) in appfw.relative
        row_en_sites.append((rva + 0x32, 1, b"\x00\x00", b"\x01\x00", rva + 0x32 - RW_DELTA))

    # Label slots (kind=2): 1 leaf (title +0x00, help +0x0c) + 19 rows (+0x08, +0x10) = 40 slots
    label_sites = []
    for va_a, va_b, ea, eb, _ in mlut_labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # Leaf scalar sites (written LAST: +0x90 1->0 enables ENTER-to-commit via +0x88, +0x3e 0->1 enables leaf!)
    leaf_sites = [
        (LEAF_VA + 0x18, 1, appfw.at(LEAF_VA + 0x18, 8), struct.pack("<II", CK_EV0, CK_EV1), LEAF_VA + 0x18 - RW_DELTA),
        (LEAF_VA + 0x24, 1, appfw.at(LEAF_VA + 0x24, 4), struct.pack("<I", 0x000000D4),      LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x54, 1, appfw.at(LEAF_VA + 0x54, 4), struct.pack("<I", NROWS),           LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x90, 1, appfw.at(LEAF_VA + 0x90, 4), struct.pack("<I", 0),               LEAF_VA + 0x90 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, appfw.at(LEAF_VA + 0x3E, 2), struct.pack("<H", 1),               LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites:
        assert ob != nb and not (appfw.relocated & set(range(va, va + len(ob))))

    # Data guards (kind=0)
    guards_d = [
        (ROWS_VA,                          0, appfw.at(ROWS_VA, 8),                          b"", ROWS_VA - RW_DELTA),
        (ROWS_VA + (NROWS - 1) * ROW_BYTES, 0, appfw.at(ROWS_VA + (NROWS - 1) * ROW_BYTES, 8), b"", ROWS_VA + (NROWS - 1) * ROW_BYTES - RW_DELTA),
        (LEAF_VA + 0x04,                   0, appfw.at(LEAF_VA + 0x04, 8),                   b"", LEAF_VA + 0x04 - RW_DELTA),
        (LEAF_VA + 0x20,                   0, appfw.at(LEAF_VA + 0x20, 4),                   b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x28,                   0, appfw.at(LEAF_VA + 0x28, 4),                   b"", LEAF_VA + 0x28 - RW_DELTA),
        (LEAF_VA + 0x60,                   0, appfw.at(LEAF_VA + 0x60, 16),                  b"", LEAF_VA + 0x60 - RW_DELTA),
    ]
    pb_ds = guards_d + row_en_sites + label_sites + leaf_sites

    # seg0 sites: guards -> 124 B RX cave (8 chunks) -> CK Group 14 slot[2] -> 3 RX hook branches LAST!
    assert appfw.u32(CK_SLOT2_VA) == CK_DONOR_DIDX
    assert appfw.at(CK_SLOT2_KT, 14) == b"\x00" * 14
    pb_s0 = [
        (0x0000000,            0, appfw.buf[:16],                     b""),
        (APPFW_HOOK_LOAD + 4,  0, appfw.at(APPFW_HOOK_LOAD + 4, 8),   b""),
        (APPFW_HOOK_EXIST + 4, 0, appfw.at(APPFW_HOOK_EXIST + 4, 8),  b""),
        (0x02887B48,           0, appfw.at(0x02887B48, 16),           b""),
        (CK_GRP14_HDR,         0, appfw.at(CK_GRP14_HDR, 12),         b""),
    ]
    for off in range(0, len(cave_bytes), 16):
        chunk = cave_bytes[off : off + 16]
        va = APPFW_CAVE_VA + off
        pb_s0.append((va, 1, appfw.at(va, len(chunk)), chunk))
    pb_s0 += [
        (CK_SLOT2_VA,      1, appfw.at(CK_SLOT2_VA, 4),  struct.pack("<I", LEAF_DIDX)),
        (CK_SLOT2_KT,      1, appfw.at(CK_SLOT2_KT, 14), CK_KEYTYPES),
        # 3 branch hooks written LAST on Level 37 apply and restored FIRST on Level 38 put-back!
        (APPFW_HOOK_LOAD,  1, appfw.at(APPFW_HOOK_LOAD, 4),  patch_load),
        (APPFW_HOOK_EXIST, 1, appfw.at(APPFW_HOOK_EXIST, 4), patch_exist),
        (APPFW_HOOK_ISBIN, 1, appfw.at(APPFW_HOOK_ISBIN, 4), patch_isbin),
    ]
    for va, k, ob, nb in pb_s0:
        assert appfw.at(va, len(ob)) == ob
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert len(ob) == len(nb) and ob != nb

    # 25 pointer slots: 5 leaf (cond, get, set, stock-NULL commit, avail) + 19 native row avail + 1 direct CK ptr!
    ptr_specs = [
        (LEAF_VA + 0x70, "cond",     True),
        (LEAF_VA + 0x78, "get",      True),
        (LEAF_VA + 0x80, "set",      True),
        (LEAF_VA + 0x88, "commit",   False),  # stock NULL (0ULL) -> ENTER-to-commit!
        (LEAF_VA + 0xA8, "avail",    True),
        (CK_PTR_VA,      "ck_cycle", True),
    ]
    for i in range(NROWS):
        rva = ROWS_VA + i * ROW_BYTES
        ptr_specs.append((rva + 0x98, "avail", True))

    pb_ptrs = []
    for va, role, expect_rel in ptr_specs:
        assert (va & 7) == 0 and appfw.in_relro(va, 8)
        if expect_rel:
            assert va in appfw.relative
            old_t = appfw.relative[va]
        else:
            assert va not in appfw.relative and struct.unpack("<Q", appfw.at(va, 8))[0] == 0
            old_t = 0
        pb_ptrs.append((va, va - RW_DELTA, old_t, role))

    # Verify 0 internal overlaps inside pb_ds + pb_ptrs
    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in pb_ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"Internal pb_ds/ptr overlap: 0x{a:x}+{la} vs 0x{b:x}"

    # 2 Custom Key RB-tree rebinds in 0x7603030 (399 -> 602); 0 row RB-tree rebinds!
    pb_trees = [
        (0x07603030, CK_EV0, CK_DONOR_GRP, LEAF_GRP),
        (0x07603030, CK_EV1, CK_DONOR_GRP, LEAF_GRP),
    ]

    print(f"  Sites built: pb_s0={len(pb_s0)}, pb_ds={len(pb_ds)}, pb_ptr={len(pb_ptrs)}, pb_tree={len(pb_trees)}")
    return pb_s0, pb_ds, pb_ptrs, pb_trees


pb_s0, pb_ds, pb_ptrs, pb_trees = build_sites()


# =========================================================================
# 4. Compile & Capstone-Audit PIC AArch64 Block (0 ADRP, 0 LSE, 0 NVRAM)
# =========================================================================
def compile_and_audit_pic_block():
    abi_src = (STAGE_DIR / "mlut_ram_abi.h").read_text(encoding="utf8")
    blk_src = (STAGE_DIR / "mlut_ram_block.c").read_text(encoding="utf8")
    audit_zero_nvram_text(abi_src, "mlut_ram_abi.h")
    audit_zero_nvram_text(blk_src, "mlut_ram_block.c")
    audit_zero_nvram_text(pool_hdr_txt, "mlut_ram_pool.h")

    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "mlut_ram_abi.h").write_text(abi_src, encoding="utf8", newline="\n")
        (td / "mlut_ram_pool.h").write_text(pool_hdr_txt, encoding="ascii", newline="\n")
        (td / "mlut_ram_block.c").write_text(blk_src, encoding="utf8", newline="\n")
        (td / "link.ld").write_text(
            "ENTRY(mlut_avail)\nSECTIONS {\n  . = 0;\n"
            "  .text : { KEEP(*(.text.0hdr)) KEEP(*(.text.1avail)) *(.text*) *(.rodata*) }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n}\n",
            encoding="ascii", newline="\n",
        )
        obj, elf, raw_bin = td / "blk.o", td / "blk.elf", td / "blk.bin"
        cflags = [
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-Oz", "-mcmodel=tiny",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fPIE", "-fno-plt",
            "-ffixed-x18", "-ffp-contract=off", "-fno-asynchronous-unwind-tables",
            "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
        ]
        run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "mlut_ram_block.c"), "-o", str(obj)])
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
            if sh[1] == 2:  # SHT_SYMTAB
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

        assert syms["H"] == 0, f"H must be at 0x0, got 0x{syms['H']:x}"
        assert syms["mlut_avail"] == 0x40, f"mlut_avail must be at 0x40, got 0x{syms['mlut_avail']:x}"
        entry_offs = {
            "avail":         syms["mlut_avail"],
            "get":           syms["mlut_get"],
            "set":           syms["mlut_set"],
            "commit":        syms["mlut_commit"],
            "ck_cycle":      syms["mlut_ck_cycle"],
            "activate_slot": syms["mlut_activate_slot"],
            "cond":          syms["mlut_cond"],
            "hook_load":     syms["mlut_hook_load"],
            "hook_exist":    syms["mlut_hook_exist"],
            "hook_isbin":    syms["mlut_hook_isbin"],
        }
        struct.pack_into(
            "<10I", raw, 0x18,
            entry_offs["avail"],
            entry_offs["get"],
            entry_offs["set"],
            entry_offs["commit"],
            entry_offs["ck_cycle"],
            entry_offs["activate_slot"],
            entry_offs["cond"],
            entry_offs["hook_load"],
            entry_offs["hook_exist"],
            entry_offs["hook_isbin"],
        )

        # Strict Capstone PIC & ARMv8.0 Cortex-A53 ISA Audit
        md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
        total_insns = 0
        get_svcs = 0
        for fn_name, fva, fsz in funcs:
            insns = list(md.disasm(bytes(raw[fva : fva + fsz]), fva))
            assert sum(i.size for i in insns) == fsz, f"Disasm gap in {fn_name}"
            total_insns += len(insns)
            for ins in insns:
                mn = ins.mnemonic.lower()
                assert mn != "adrp", f"FORBIDDEN ADRP in PIC block ({fn_name} @ 0x{ins.address:x}: {mn} {ins.op_str})"
                for lse in FORBIDDEN_LSE_PREFIXES:
                    assert not mn.startswith(lse), f"FORBIDDEN LSE '{mn}' in {fn_name} @ 0x{ins.address:x}"
                if fn_name == "mlut_get" and mn == "svc":
                    get_svcs += 1
        assert get_svcs == 0, f"mlut_get must have 0 svc instructions, found {get_svcs}"
        audit_zero_nvram_bytes(bytes(raw), "mlut_ram_block.bin")
        print(f"  PIC block audited: {len(raw):,} B ({len(funcs)} funcs, {total_insns} insns, "
              f"0 ADRP, 0 LSE, 0 svc in mlut_get, 0 NVRAM, 0 /usr/data/lut)")
        return bytes(raw), entry_offs


block_blob, entry_offs = compile_and_audit_pic_block()


# =========================================================================
# 5. Emit expected_pb_mlut_ram_c2_v1.h, mlut_ram_c2_v1.json & Build L36/37/38
# =========================================================================
def build_levels_36_37_38():
    pb_max = max(96, len(pb_s0), len(pb_ds), len(pb_ptrs), len(pb_trees))
    lines = [
        f"/* Generated by build_mlut_ram_v1.py: {DESIGN} (Wave 15 Track 3: Live S-Log3 33^3 RAM MLUT Selector). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_MAX {pb_max}",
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
        lines.append(f"    {{ 0x{tva:07x}, 0x{key:08x}, {old_v}, {new_v} }},")
    lines.append("};")
    lines.append("static const u8 pb_block[PB_BLOCK_BYTES] = {")
    for i in range(0, len(block_blob), 16):
        lines.append("    " + hx(block_blob[i : i + 16]) + ",")
    lines.append("};")
    hdr_path = STAGE_DIR / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text("\n".join(lines) + "\n", encoding="utf8", newline="\n")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
        f"-I{STAGE_DIR}",
    ]

    audit_zero_nvram_text((STAGE_DIR / "mlut_ram_loader.c").read_text(encoding="utf8"), "mlut_ram_loader.c")
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
    shas = {}
    for lv in (36, 37, 38):
        out_so = STAGE_DIR / f"libJit_c2_level{lv}_{DESIGN}.so"
        extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else []
        run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="expected_pb_{DESIGN}.h"'] + extra +
            [str(STAGE_DIR / "mlut_ram_loader.c"), "-o", str(out_so)])
        data = out_so.read_bytes()
        audit_zero_nvram_bytes(data, out_so.name)
        assert len(data) <= 65520, f"{out_so.name} exceeds 65,520 B limit ({len(data)} B)!"
        so_elf = Elf64(out_so)
        assert so_elf.soname() == "libJit.so", f"Bad DT_SONAME in {out_so.name}: {so_elf.soname()!r}"
        for _, p_flags, p_off, p_va, _, p_fsz, _, _ in so_elf.loads:
            if p_flags & 1:
                insns = list(md.disasm(data[p_off : p_off + (p_fsz & ~3)], p_va))
                for idx_i, ins in enumerate(insns):
                    mn = ins.mnemonic.lower()
                    for lse in FORBIDDEN_LSE_PREFIXES:
                        assert not mn.startswith(lse), f"LSE {mn} in {out_so.name} @ 0x{ins.address:x}"
                    if lv == 36 and mn == "svc":
                        win = " ".join(f"{x.mnemonic} {x.op_str}" for x in insns[max(0, idx_i - 6) : idx_i])
                        assert "#0x44" not in win and "#68" not in win, f"pwrite64 in Level 36 {out_so.name}: {win}"
        sha = hashlib.sha256(data).hexdigest()
        shas[lv] = (sha, len(data))
        print(f"  BUILT {out_so.name}: {len(data):,} B, SONAME={so_elf.soname()}, SHA256={sha}")

    doc = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "title": "Wave 15 Track 3: Live S-Log3 33^3 .cube RAM MLUT Selector (100% RAM-Only, 0 NAND, 0 NVRAM)",
        "kind": "pb_block",
        "artifact": "appFw.so volatile RAM pool (0 /usr/data/lut writes, 0 NVRAM, 0 cpapp patches)",
        "generated_by": "build_mlut_ram_v1.py",
        "menu_leaf": {
            "placement": "Cinema Lab > RAM MLUT Select",
            "leaf_va": f"0x{LEAF_VA:08x}",
            "didx": f"0x{LEAF_DIDX:04x}",
            "grp": LEAF_GRP,
            "sid": f"0x{LEAF_SID:04x}",
            "rows_va": f"0x{ROWS_VA:08x}",
            "nrows": NROWS,
        },
        "custom_key": {
            "events": [f"0x{CK_EV0:08x}", f"0x{CK_EV1:08x}"],
            "ck_group14_slot2_va": f"0x{CK_SLOT2_VA:08x}",
            "direct_1press_ptr_va": f"0x{CK_PTR_VA:08x}",
        },
        "rx_cave": {
            "va": f"0x{APPFW_CAVE_VA:08x}",
            "bytes": len(cave_bytes),
            "hooks": {
                "load_user_lut": f"0x{APPFW_HOOK_LOAD:08x}",
                "lut_remove_bin": f"0x{APPFW_HOOK_EXIST:08x}",
                "get_is_bin_lut_table": f"0x{APPFW_HOOK_ISBIN:08x}",
            },
            "zero_adrp": True,
        },
        "toast_mailbox": {
            "magic": "MLTR",
            "leaf_va": f"0x{LEAF_VA:08x}",
            "offset_in_data": "0x50",
        },
        "entry_offsets": {k: f"0x{v:x}" for k, v in entry_offs.items()},
        "binaries": {
            f"level{lv}": {"file": f"libJit_c2_level{lv}_{DESIGN}.so", "bytes": sz, "sha256": sha}
            for lv, (sha, sz) in shas.items()
        },
    }
    (STAGE_DIR / f"{DESIGN}.json").write_text(json.dumps(doc, indent=2) + "\n", encoding="utf8", newline="\n")
    return shas


shas = build_levels_36_37_38()


def build_usb_uploader_template():
    src_p = STAGE_DIR / "mlut_usb_uploader.c"
    audit_zero_nvram_text(src_p.read_text(encoding="utf8"), "mlut_usb_uploader.c")
    out_so = STAGE_DIR / "libJit_mlut_usb_template.so"
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
        f"-I{STAGE_DIR}",
    ]
    run(cc_so + [str(src_p), "-o", str(out_so)])
    data = out_so.read_bytes()
    audit_zero_nvram_bytes(data, out_so.name)
    assert len(data) <= 65520, f"{out_so.name} exceeds 65,520 B USB limit ({len(data)} B)!"
    so_elf = Elf64(out_so)
    assert so_elf.soname() == "libJit.so", f"Bad DT_SONAME: {so_elf.soname()!r}"

    # Verify 0 LSE instructions in executable PT_LOADs
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
    for _, p_flags, p_off, p_va, _, p_fsz, _, _ in so_elf.loads:
        if p_flags & 1:
            for ins in md.disasm(data[p_off : p_off + (p_fsz & ~3)], p_va):
                mn = ins.mnemonic.lower()
                for lse in FORBIDDEN_LSE_PREFIXES:
                    assert not mn.startswith(lse), f"LSE {mn} in {out_so.name} @ 0x{ins.address:x}"

    # Verify unique patchable payload header offset (48,256 B) inside .rodata
    marker = struct.pack("<IIIII3I", 0x554C4D57, 1, 0, 3, 0, 0x50544C4D, 0x31565355, 0x42554321) + b"MLUT_TEMPLATE_PLACEHOLDER_V1\x00"
    off = data.find(marker)
    assert off > 0 and data.find(marker, off + 1) == -1, f"Template marker not unique (off={off})"
    assert (off & 63) == 0, f"Template payload not 64-byte aligned (off=0x{off:x})"
    assert off + 48256 <= len(data) and data[off + 0x60] == 0x57, "Template payload bytes truncated"
    sha = hashlib.sha256(data).hexdigest()
    print(f"  BUILT {out_so.name}: {len(data):,} B (<= 65,520 B, payload@0x{off:x}, SONAME=libJit.so), SHA256={sha}")
    return sha, len(data), off


tmpl_sha, tmpl_sz, tmpl_off = build_usb_uploader_template()


# =========================================================================
# 6. Cross-Suite Collision Audit (ALL Wave 14 Headers + Wave 15 Peer Map)
# =========================================================================
def audit_collisions():
    our_writes = (
        [(off, off + len(ob)) for off, k, ob, _ in pb_s0 if k != 0]
        + [(va, va + len(ob)) for va, k, ob, _, _ in pb_ds if k != 0]
        + [(va, va + 8) for va, _, _, _ in pb_ptrs]
    )
    our_guards = (
        [(off, off + len(ob)) for off, k, ob, _ in pb_s0 if k == 0 and off != 0]
        + [(va, va + len(ob)) for va, k, ob, _, _ in pb_ds if k == 0]
    )
    our_trees = {(tva, key) for tva, key, _, _ in pb_trees}

    # Explicit Wave 15 peer allocations from WAVE15_SPEC_UI_SCOPES.md & board #282..#291
    w15_peer_spans = [
        # w15-scopes-guides
        ("w15-scopes-guides leaf 0x5a196d0", 0x05A196D0, 0x05A196D0 + 0xC0),
        ("w15-scopes-guides leaf 0x5a59068", 0x05A59068, 0x05A59068 + 0xC0),
        ("w15-scopes-guides leaf 0x5a53430", 0x05A53430, 0x05A53430 + 0xC0),
        # w15-recipes-hub
        ("w15-recipes-hub leaf 0x5a534f0",   0x05A534F0, 0x05A534F0 + 0xC0),
        ("w15-recipes-hub CK slot3 0x3e52760", 0x03E52760, 0x03E52760 + 0x110),
        # w15-focus-rack
        ("w15-focus-rack leaf 0x5a7f400",    0x05A7F400, 0x05A7F400 + 0xC0),
        ("w15-focus-rack cave 0x1656750",    0x01656750, 0x01656800),
        ("w15-focus-rack cave2 0x1655c00",   0x01655C00, 0x01655FE0),
    ]
    for pname, ps, pe in w15_peer_spans:
        for ova, oend in our_writes + our_guards:
            assert max(ps, ova) >= min(pe, oend), \
                f"WAVE 15 PEER COLLISION with {pname} [0x{ps:x}..0x{pe:x}) vs ours [0x{ova:x}..0x{oend:x})"

    # Check ALL Wave 14 appFw headers in KIT_PP & KIT_HELPER (plus any already-staged Wave 15 headers!)
    RETIRED = {"expected_mp_lcdcycle_c2_v1.h"}
    headers = list(KIT_PP.glob("expected_pb_*.h")) + list(KIT_HELPER.glob("expected_mp_*.h"))
    for p in (MOD_ROOT / "wave15_staging").rglob("expected_pb_*.h"):
        if p.resolve() != (STAGE_DIR / f"expected_pb_{DESIGN}.h").resolve():
            headers.append(p)

    checked = 0
    for hp in sorted(headers):
        if hp.name in RETIRED:
            continue
        txt = hp.read_text(encoding="utf8", errors="ignore")
        if '"appFw.so"' not in txt:
            continue
        checked += 1
        for m in re.finditer(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,", txt):
            va, ln, k = int(m.group(1), 16), int(m.group(2)), int(m.group(3))
            if va == 0 and k == 0:
                continue
            for ova, oend in our_writes:
                assert max(va, ova) >= min(va + ln, oend), \
                    f"WRITE COLLISION with {hp}: peer 0x{va:x}+{ln} (k={k}) vs ours 0x{ova:x}..0x{oend:x}"
            if k != 0:
                for gva, gend in our_guards:
                    assert max(va, gva) >= min(va + ln, gend), \
                        f"GUARD COLLISION with {hp}: peer write 0x{va:x}+{ln} vs our guard 0x{gva:x}..0x{gend:x}"
        for m in re.finditer(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*0x[0-9a-fA-F]+\s*,\s*0x[0-9a-fA-F]+\s*,\s*0x[0-9a-fA-F]+\s*\}", txt):
            va = int(m.group(1), 16)
            for ova, oend in our_writes + our_guards:
                assert max(va, ova) >= min(va + 8, oend), f"PTR COLLISION with {hp} @ 0x{va:x}"
        for m in re.finditer(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*(?:0x([0-9a-fA-F]+)|(\d+))\s*,\s*\d+\s*,\s*\d+\s*\}", txt):
            tva = int(m.group(1), 16)
            key = int(m.group(2), 16) if m.group(2) else int(m.group(3))
            assert (tva, key) not in our_trees, f"TREE KEY COLLISION with {hp}: (0x{tva:x}, 0x{key:x})"

    print(f"  Collision audit PASS: 0 overlaps across {checked} Wave 14/15 appFw headers + peer resource locks!")


audit_collisions()
print("\n=== BUILD SUCCESS: mlut_ram_c2_v1 (L36/L37/L38) + USB Uploader Template ===")
for lv in (36, 37, 38):
    sha, sz = shas[lv]
    print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {sz:,} B')
print(f'    ("template", "libJit_mlut_usb_template.so"): "{tmpl_sha}",  # {tmpl_sz:,} B (payload@0x{tmpl_off:x})')
