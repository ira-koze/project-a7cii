#!/usr/bin/env python3
"""
build_mlut_ram_v4.py — Wave 27 Clean-Room Builder for `mlut_ram_c2_v1` v4
                       (Spectral Print-Film & Cinema Monitoring 20^3 HW IPSX Engine).

Performs Capstone ISA Audit (0 ADRP, 0 LSE, 0 FP/SIMD, 0 NVRAM), Host (+ optional WSL2 QEMU AArch64)
Pure-C Unit Tests across ALL 11 procedural built-ins, Cross-Module Collision Audit,
and builds L36/L37/L38 + `libJit_mlut_usb_template.so` cleanly into `_paths.work_dir("build_mlut_ram_v4")`.
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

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

OUT_DIR    = _paths.work_dir("build_mlut_ram_v4")
MOD_ROOT   = _paths.MOD_ROOT
PY         = _paths.PY
APPFW_P    = _paths.APPFW
LIBOBJ_P   = _paths.LIBOBJ

KIT_CT6    = _paths.CT6_DIR
KIT_HELPER = _paths.HELPER_DIR
KIT_PP     = _paths.HELPER_PP_DIR
TEST_CT6   = _paths.CT6_DIR
QEMU_BENCH = MOD_ROOT / "qemu-bench"

DESIGN      = "mlut_ram_c2_v1"
MLUT_MAGIC  = 0x52544C4D  # 'MLTR'
DATA_WORDS  = 20
RW_DELTA    = 0x10000
ROW_BYTES   = 0xB8
LEAF_BYTES  = 0xC0

# Exclusive appFw.so resources (ZERO collisions across ALL kit/test headers!)
LEAF_VA       = 0x059ECA18  # didx=0x263 (611), grp=602 (0x25a), sid=0x6d3, en9=0, ALL 27 native rows @ 0x59d5f78
LEAF_DIDX     = 0x0263
LEAF_GRP      = 602
LEAF_SID      = 0x06D3
ROWS_VA       = 0x059D5F78
NROWS         = 27          # ALL 27 native contiguous iconless rows (2590..2616)
ALIAS_BASE    = 2590

# Exclusive Custom Key (0x021600b9, 0x021600ba)
CK_EV0        = 0x021600B9
CK_EV1        = 0x021600BA
CK_DONOR_GRP  = 399
CK_DONOR_DIDX = 0x0198
CK_GRP14_HDR  = 0x03E52424
CK_SLOT2_VA   = 0x03E52650
CK_SLOT2_KT   = 0x03E526D2
CK_KEYTYPES   = bytes([1, 1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0])
CK_PTR_VA     = 0x0595E098

# Exclusive appFw.so RX Cave Slice: 0x016566b0..0x01656750 (124 B used, 0 ADRP)
APPFW_CAVE_VA      = 0x016566B0
APPFW_CAVE_LIMIT   = 0x01656750
APPFW_HOOK_LOAD    = 0x03021228
APPFW_HOOK_EXIST   = 0x03021338
APPFW_HOOK_ISBIN   = 0x02887B58

# Verified Ver. 2.01 appFw.so & libObj.so runtime functions/offsets
APPFW_FN_MEM_ALLOC     = 0x03020F70
APPFW_FN_COPY_TO_DMM   = 0x030210C8
APPFW_FN_IPC_SET_APPLY = 0x034CFA08  # Cetus PID 0x4154 (set_apply_lut)
APPFW_FN_IPC_SET_BASE  = 0x034CFA48  # Cetus PID 0x4157 (set_base_picture_setting)
APPFW_FN_IPC_SET_USER  = 0x034CFAC8  # Cetus PID 0x4155 (set_user_lut_binary_data)
APPFW_FN_MPR_SET_DISP  = 0x034C6398  # MPR 0x200d/0x0163 (video_set_disp_lut)
APPFW_FN_MPR_SET_VFX   = 0x034C6418  # MPR 0x200d/0x0166 (SetVfxMlutParam)
APPFW_FN_SEQ_NEXT_ID   = 0x0352D794  # volatile monotonic IPC seq_id counter
APPFW_FN_DISP_LUT_VAL  = 0x0286CB40  # PRM_setting_apply_lut (sid=0x07e7, 0x07e73340, 0=ON, 1=OFF!)
APPFW_FN_SEL_LUT_VAL   = 0x028696C4  # PRM_setting_select_lut (sid=0x066e, 0x07e70620)
APPFW_FN_LOG_SHOOT_VAL = 0x0286725C  # PRM_setting_log_shooting (sid=0x0585, 0x07e6e478)
APPFW_FN_GAMUT_VAL     = 0x02867284  # PRM_setting_gamut (sid=0x0586, 0x07e6e4a0)
APPFW_FN_EMBED_LUT_VAL = 0x028672AC  # PRM_setting_embed_lut_file (sid=0x0587, 0x07e6e4c0, 0=ON, 1=OFF, 2=INVALID!)
APPFW_FN_PP_VAL        = 0x0286969C  # PRM_setting_picture_profile (sid=0x066d, 0x07e705f0)
APPFW_FN_GEN_MODE_VAL  = 0x02879804  # general_shooting_mode (0x07e81af0, 0=Still, 1=Movie)
APPFW_FN_SUB_MODE_VAL  = 0x0287A9F8  # sub_mode (0x07e82ae8)
APPFW_FN_DISP_X2C_VAL  = 0x0286CFC8  # sid=0x0804 (0x07e73770)
APPFW_FN_CINE_MODE_VAL = 0x02868C24  # cinematic_mode (0x07e6fb60)
APPFW_FN_CINE_LOOK_VAL = 0x0286DCE8  # cinematic_mode_look (0x07e74ce0)
APPFW_FN_USER_EXIST    = 0x0288E2D8  # is_exist_user_lut[16] (0x07ee92d0)
APPFW_FN_USER_INSIG    = 0x0288E328  # user_lut_input_sig[16] (0x07eeb468)
APPFW_FN_PROP_NOTIFY1  = 0x02506FF0
APPFW_FN_PROP_NOTIFY2  = 0x02506218
APPFW_FN_DRAW_STATE_B  = 0x01E4C4DC

LIBOBJ_INST            = 0x00174F78
LIBOBJ_MKTEXT          = 0x0012459C

FORBIDDEN_NVRAM_U32  = (0x02CF195C, 0x02CF01FC, 0x0165EB40, 0x035AA8C0, 0x01C2732C)
FORBIDDEN_NVRAM_TOKS = (
    "02cf195c", "02cf01fc", "165eb40", "35aa8c0", "1c2732c",
    "backup_write", "nvram_save", "bk_write", "bk_sync", "license_" + "type_",
    "/usr/data/lut",
)
FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FORBIDDEN_FP_REG_RE = re.compile(r"\b([sdqhv]\d{1,2})\b")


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
        self.needed = []
        if self.dyn:
            for k in range(self.dyn[5] // 16):
                tag, val = struct.unpack_from("<qQ", self.buf, self.dyn[2] + 16 * k)
                if tag == 0:
                    break
                if tag == 1:
                    self.needed.append(val)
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

    def undef_dynsyms(self) -> list[str]:
        e_shoff, = struct.unpack_from("<Q", self.buf, 0x28)
        e_shent, e_shnum = struct.unpack_from("<HH", self.buf, 0x3A)
        undef = []
        for i in range(e_shnum):
            sh = struct.unpack_from("<IIQQQQIIQQ", self.buf, e_shoff + i * e_shent)
            if sh[1] == 11:
                str_sh = struct.unpack_from("<IIQQQQIIQQ", self.buf, e_shoff + sh[6] * e_shent)
                for k in range(1, sh[5] // 24):
                    st_n, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", self.buf, sh[4] + 24 * k)
                    if st_shndx == 0:
                        end = self.buf.index(b"\x00", str_sh[4] + st_n)
                        undef.append(self.buf[str_sh[4] + st_n : end].decode("ascii", "ignore"))
        return undef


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
    assert (b"LICENSE_" + b"TYPE_") not in blob, f"FORBIDDEN license token in {label}"
    assert b"/usr/data/lut" not in blob, f"FORBIDDEN /usr/data/lut in {label}"


def is_fp_insn(ins) -> bool:
    mn = ins.mnemonic.lower()
    if mn.startswith(("fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fcvt", "fcmp", "fmov", "scvtf", "ucvtf")):
        return True
    if FORBIDDEN_FP_REG_RE.search(ins.op_str.lower()):
        return True
    return False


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
    return 0x10000000 | ((d & 3) << 29) | (((d >> 2) & 0x7FFFF) << 5) | (rd & 31)


def enc_movz_w(rd: int, imm16: int) -> int:
    return 0x52800000 | ((imm16 & 0xFFFF) << 5) | (rd & 31)


def enc_movk_w(rd: int, imm16: int, lsl16: bool = True) -> int:
    return 0x72800000 | ((1 if lsl16 else 0) << 21) | ((imm16 & 0xFFFF) << 5) | (rd & 31)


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

    stock_load  = appfw.u32(APPFW_HOOK_LOAD)
    stock_exist = appfw.u32(APPFW_HOOK_EXIST)
    stock_isbin = appfw.u32(APPFW_HOOK_ISBIN)
    assert stock_load  == 0xA9B97BFD
    assert stock_exist == 0xA9BC7BFD
    assert stock_isbin == 0xD65F03C0

    delta = (LEAF_VA + 0xA8) - va_dispatch
    assert 0 < delta < (1 << 32)

    words = [
        enc_movz_w(15, 0x34),
        enc_adr(14, va_load + 4, va_load_fb),
        enc_b(va_load + 8, va_dispatch),
        enc_movz_w(15, 0x38),
        enc_adr(14, va_exist + 4, va_exist_fb),
        enc_b(va_exist + 8, va_dispatch),
        enc_movz_w(15, 0x3C),
        enc_adr(14, va_isbin + 4, va_isbin_fb),
        enc_b(va_isbin + 8, va_dispatch),
        0xD65F03C0,
        stock_load,
        enc_b(va_load_fb + 4, APPFW_HOOK_LOAD + 4),
        stock_exist,
        enc_b(va_exist_fb + 4, APPFW_HOOK_EXIST + 4),
        enc_adr(16, va_dispatch, va_dispatch),
        enc_movz_x(17, delta & 0xFFFF),
        enc_movk_x(17, (delta >> 16) & 0xFFFF, hw=1),
        0xF8716A10,
        0xD1010210,
        enc_cbz_x(16, va_dispatch + 0x14, va_fb_br),
        0xF2402E1F,
        enc_bcond(1, va_dispatch + 0x1C, va_fb_br),
        0xB9400211,
        enc_movz_w(13, MLUT_MAGIC & 0xFFFF),
        enc_movk_w(13, (MLUT_MAGIC >> 16) & 0xFFFF, True),
        0x6B0D023F,
        enc_bcond(1, va_dispatch + 0x30, va_fb_br),
        0xB86F6A11,
        0x8B314210,
        0xD61F0200,
        0xD61F01C0,
    ]
    cave_bytes = struct.pack(f"<{len(words)}I", *words)
    assert len(cave_bytes) == 124 and base + len(cave_bytes) <= APPFW_CAVE_LIMIT

    patch_load  = struct.pack("<I", enc_b(APPFW_HOOK_LOAD, va_load))
    patch_exist = struct.pack("<I", enc_b(APPFW_HOOK_EXIST, va_exist))
    patch_isbin = struct.pack("<I", enc_b(APPFW_HOOK_ISBIN, va_isbin))

    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(cave_bytes, base))
    assert len(insns) == len(words)
    for ins in insns:
        mn = ins.mnemonic.lower()
        assert mn != "adrp"
        assert not is_fp_insn(ins)
        for lse in FORBIDDEN_LSE_PREFIXES:
            assert not mn.startswith(lse)
    print(f"  RX cave audited: 0x{base:08x}..0x{base+len(cave_bytes):08x} ({len(cave_bytes)} B, 0 ADRP, 0 LSE, 0 FP)")
    return cave_bytes, patch_load, patch_exist, patch_isbin, va_load_fb, va_exist_fb


cave_bytes, patch_load, patch_exist, patch_isbin, va_load_fb, va_exist_fb = build_rx_cave()


# =========================================================================
# 2. Generate mlut_ram_pool.h (ALL 27 Native Rows + Ver. 2.01 Prologue Guards)
# =========================================================================
def make_pool_header():
    g_inst          = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext        = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_mem_alloc     = struct.unpack("<6I", appfw.at(APPFW_FN_MEM_ALLOC, 24))
    g_copy_to_dmm   = struct.unpack("<6I", appfw.at(APPFW_FN_COPY_TO_DMM, 24))
    g_ipc_set_apply = struct.unpack("<8I", appfw.at(APPFW_FN_IPC_SET_APPLY, 32))
    g_ipc_set_base  = struct.unpack("<8I", appfw.at(APPFW_FN_IPC_SET_BASE, 32))
    g_ipc_set_user  = struct.unpack("<6I", appfw.at(APPFW_FN_IPC_SET_USER, 24))
    g_mpr_set_disp  = struct.unpack("<8I", appfw.at(APPFW_FN_MPR_SET_DISP, 32))
    g_mpr_set_vfx   = struct.unpack("<6I", appfw.at(APPFW_FN_MPR_SET_VFX, 24))
    g_seq_next_id   = struct.unpack("<6I", appfw.at(APPFW_FN_SEQ_NEXT_ID, 24))
    g_disp_lut_fn   = struct.unpack("<5I", appfw.at(APPFW_FN_DISP_LUT_VAL, 20))
    g_sel_lut_fn    = struct.unpack("<5I", appfw.at(APPFW_FN_SEL_LUT_VAL, 20))
    g_log_shoot_fn  = struct.unpack("<5I", appfw.at(APPFW_FN_LOG_SHOOT_VAL, 20))
    g_gamut_fn      = struct.unpack("<5I", appfw.at(APPFW_FN_GAMUT_VAL, 20))
    g_embed_lut_fn  = struct.unpack("<5I", appfw.at(APPFW_FN_EMBED_LUT_VAL, 20))
    g_pp_fn         = struct.unpack("<5I", appfw.at(APPFW_FN_PP_VAL, 20))
    g_gen_mode_fn   = struct.unpack("<5I", appfw.at(APPFW_FN_GEN_MODE_VAL, 20))
    g_sub_mode_fn   = struct.unpack("<5I", appfw.at(APPFW_FN_SUB_MODE_VAL, 20))
    g_disp_x2c_fn   = struct.unpack("<5I", appfw.at(APPFW_FN_DISP_X2C_VAL, 20))
    g_cine_mode_fn  = struct.unpack("<5I", appfw.at(APPFW_FN_CINE_MODE_VAL, 20))
    g_cine_look_fn  = struct.unpack("<5I", appfw.at(APPFW_FN_CINE_LOOK_VAL, 20))
    g_user_exist_fn = struct.unpack("<5I", appfw.at(APPFW_FN_USER_EXIST, 20))
    g_user_insig_fn = struct.unpack("<5I", appfw.at(APPFW_FN_USER_INSIG, 20))
    g_prop_n1       = struct.unpack("<6I", appfw.at(APPFW_FN_PROP_NOTIFY1, 24))
    g_prop_n2       = struct.unpack("<2I", appfw.at(APPFW_FN_PROP_NOTIFY2, 8))
    g_draw_state_b  = struct.unpack("<7I", appfw.at(APPFW_FN_DRAW_STATE_B, 28))

    # Binary-verify unique trace IDs & getter RET epilogues on Ver. 2.01 appFw.so!
    assert g_ipc_set_apply[6] == 0x52802221, hex(g_ipc_set_apply[6])  # mov w1, #0x111 (set_apply_lut)
    assert g_ipc_set_base[6]  == 0x52802241, hex(g_ipc_set_base[6])   # mov w1, #0x112 (set_base_picture_setting)
    assert g_mpr_set_disp[6]  == 0x52800661, hex(g_mpr_set_disp[6])   # mov w1, #0x33  (video_set_disp_lut)
    for g in (g_disp_lut_fn, g_sel_lut_fn, g_log_shoot_fn, g_gamut_fn, g_embed_lut_fn,
              g_pp_fn, g_gen_mode_fn, g_sub_mode_fn, g_disp_x2c_fn, g_cine_mode_fn,
              g_cine_look_fn, g_user_exist_fn, g_user_insig_fn):
        assert g[4] == 0xD65F03C0, [hex(x) for x in g]

    row_texts = (
        [
            "Off",
            "S-709",
            "EL Zone S-Log3",
            "ARRI False Color",
            "Kodak 2383 D65",
            "ARRI Reveal 709",
            "Kodak Tri-X 400",
            "Fujifilm 3513DI",
            "CineStill 800T",
            "2383 D55 [Next]",
        ]
        + [f"RAM #{i}" for i in range(1, 17)]
        + ["Import SD *.cube"]
    )
    assert len(row_texts) == NROWS

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), "Monitor LUT"),
    ]
    for i, txt in enumerate(row_texts):
        assert len(txt) < 20, f"Label too long: {txt}"
        rva = ROWS_VA + i * ROW_BYTES
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))

    lines = [
        "/* Auto-generated by build_mlut_ram_v4.py from Ver. 2.01 appFw.so & libObj.so */",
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
        f"static const u32 G_LOG_SHOOT_FN[5]  = {{ {fmt_u32(g_log_shoot_fn)} }};",
        f"static const u32 G_EMBED_LUT_FN[5]  = {{ {fmt_u32(g_embed_lut_fn)} }};",
        f"static const u32 G_PROP_NOTIFY1[6]   = {{ {fmt_u32(g_prop_n1)} }};",
        f"static const u32 G_PROP_NOTIFY2[2]   = {{ {fmt_u32(g_prop_n2)} }};",
        f"static const u32 G_DRAW_STATE_B[7]   = {{ {fmt_u32(g_draw_state_b)} }};",
        "#ifndef MLUT_NO_LABELS",
        f"static const u32 G_IPC_SET_APPLY[8]  = {{ {fmt_u32(g_ipc_set_apply)} }};",
        f"static const u32 G_IPC_SET_BASE[8]   = {{ {fmt_u32(g_ipc_set_base)} }};",
        f"static const u32 G_MPR_SET_DISP[8]   = {{ {fmt_u32(g_mpr_set_disp)} }};",
        f"static const u32 G_SEQ_NEXT_ID[6]    = {{ {fmt_u32(g_seq_next_id)} }};",
        f"static const u32 G_GAMUT_FN[5]       = {{ {fmt_u32(g_gamut_fn)} }};",
        f"static const u32 G_PP_FN[5]          = {{ {fmt_u32(g_pp_fn)} }};",
        f"static const u32 G_GEN_MODE_FN[5]    = {{ {fmt_u32(g_gen_mode_fn)} }};",
        f"static const u32 G_SUB_MODE_FN[5]    = {{ {fmt_u32(g_sub_mode_fn)} }};",
        f"static const u32 G_DISP_X2C_FN[5]    = {{ {fmt_u32(g_disp_x2c_fn)} }};",
        f"static const u32 G_CINE_MODE_FN[5]   = {{ {fmt_u32(g_cine_mode_fn)} }};",
        f"static const u32 G_CINE_LOOK_FN[5]   = {{ {fmt_u32(g_cine_look_fn)} }};",
        f"static const u32 G_USER_EXIST_FN[5]  = {{ {fmt_u32(g_user_exist_fn)} }};",
        f"static const u32 G_USER_INSIG_FN[5]  = {{ {fmt_u32(g_user_insig_fn)} }};",
        f"static const u32 G_INST[7]           = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]         = {{ {fmt_u32(g_mktext)} }};",
        "static const struct mlut_label_slot MLUT_LABELS[MLUT_NLABELS] = {",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:07x}u, 0x{va_b:07x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    lines.append("#endif")
    return "\n".join(lines) + "\n", labels


pool_hdr_txt, mlut_labels = make_pool_header()
(OUT_DIR / "mlut_ram_pool.h").write_text(pool_hdr_txt, encoding="ascii", newline="\n")


# =========================================================================
# 3. Run Pure-C Host (+ optional WSL2 QEMU AArch64) Unit Tests (ALL 11 Built-ins!)
# =========================================================================
def win_to_wsl(p: Path) -> str:
    s = str(p.resolve()).replace("\\", "/")
    if len(s) >= 2 and s[1] == ":":
        return f"/mnt/{s[0].lower()}{s[2:]}"
    return s


def run_host_and_qemu_unit_tests():
    if _paths.skip_host_tests():
        print("  [SKIP] Host & QEMU MLUT unit tests skipped (A7CII_SKIP_HOST_TESTS=1)")
        return

    import color_science_q28_ref as ref    # noqa: E402
    import ipsx_cube_compiler as icc       # noqa: E402
    import verify_procedural_mluts as vp   # noqa: E402

    with tempfile.TemporaryDirectory(dir=OUT_DIR, prefix="_tst_mlut_") as td_s:
        td = Path(td_s)
        ref_paths = []
        for idx in range(len(ref.BUILTIN_NAMES)):
            p = td / f"ref_bi{idx:02d}.bin"
            p.write_bytes(ref.synth_builtin_ipsx_q28(idx))
            ref_paths.append(p)

        def _write_synth_cube_fn(path: Path, n: int, eval_fn, title: str):
            rows = [f'TITLE "{title}"', f"LUT_3D_SIZE {n}"]
            nm1 = float(n - 1)
            for b in range(n):
                bf = b / nm1
                for g in range(n):
                    gf = g / nm1
                    for r in range(n):
                        ro, go, bo = eval_fn(r / nm1, gf, bf)
                        rows.append(f"{ro:.6f} {go:.6f} {bo:.6f}")
            path.write_text("\n".join(rows) + "\n", encoding="ascii", newline="\n")

        c33_p = _paths.LUTS_DIR / "a7cii_kodak_2383_d65_33.cube"
        if not c33_p.is_file():
            c33_p = td / "synth_2383_33.cube"
            _write_synth_cube_fn(c33_p, 33, vp.eval_kodak_2383_d, "SYNTH_2383_33")
        o33_p = td / "oracle_33.bin"
        o33_p.write_bytes(icc.compile_cube_file(c33_p)[0])

        c17_p = td / "synth_trixbw_17.cube"
        _write_synth_cube_fn(c17_p, 17, vp.eval_trix_bw_d, "SYNTH_TRIX_17")
        o17_p = td / "oracle_17.bin"
        o17_p.write_bytes(icc.compile_cube_file(c17_p)[0])

        cfc_p = _paths.find_file("a7cii_FalseColor_SLOG3.cube")
        ofc_p = td / "oracle_fc_slog3_33.bin"
        ofc_p.write_bytes(icc.compile_cube_file(cfc_p)[0])

        common_args = [c33_p, o33_p, c17_p, o17_p, cfc_p, ofc_p] + ref_paths

        # 3a. Host pure-C unit test
        exe_host = _paths.host_exe(td / "test_mlut_ram_v2")
        run([
            str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
            "-DHOST_TEST", f"-I{OUT_DIR}", f"-I{_paths.SRC_DIR}",
            str(_paths.find_file("test_mlut_ram_v2.c")), "-o", str(exe_host),
        ])
        tout = run([str(exe_host)] + [str(p) for p in common_args])
        print("  [HOST]", tout.strip())

        # 3b. Cross-compiled AArch64 unit test under WSL2 qemu-aarch64-static (when available)
        if not _paths.skip_qemu():
            exe_arm64 = td / "test_mlut_ram_v4_aarch64"
            run([
                str(PY), "-B", "-m", "ziglang", "cc",
                "-target", "aarch64-linux-musl", "-static", "-O2", "-mcpu=cortex_a53",
                "-mno-outline-atomics",
                "-Wall", "-Wextra", "-Werror",
                "-DHOST_TEST", f"-I{OUT_DIR}", f"-I{_paths.SRC_DIR}",
                str(_paths.find_file("test_mlut_ram_v2.c")), "-o", str(exe_arm64),
            ])
            qemu_bin = QEMU_BENCH / "wsl-tools" / "qemu-aarch64-static"
            qout = run(
                ["wsl", "-d", "Ubuntu", "--", win_to_wsl(qemu_bin), win_to_wsl(exe_arm64)]
                + [win_to_wsl(p) for p in common_args]
            )
            print("  [WSL2 QEMU AArch64]", qout.strip())


if not _paths.skip_host_tests():
    run_host_and_qemu_unit_tests()


# =========================================================================
# 4. Build appFw.so Site Tables (ALL 27 Native Rows + RX Cave + Custom Key)
# =========================================================================
def build_sites():
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x54) == 27
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_VA
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert (LEAF_VA + 0x88) not in appfw.relative and appfw.u32(LEAF_VA + 0x88) == 0

    row_en_sites = []
    for i in range(NROWS):
        rva = ROWS_VA + i * ROW_BYTES
        assert appfw.in_relro(rva, ROW_BYTES)
        assert struct.unpack("<ii", appfw.at(rva, 8)) == (ALIAS_BASE + i, ALIAS_BASE + i)
        assert appfw.at(rva + 0x1C, 2) == b"\x01\x01"
        assert struct.unpack("<H", appfw.at(rva + 0x32, 2))[0] == 0
        assert struct.unpack("<II", appfw.at(rva + 0x60, 8)) == (i, LEAF_SID)
        assert appfw.relative[rva + 0x58] == 0x01BF20E0
        assert (rva + 0x98) in appfw.relative
        row_en_sites.append((rva + 0x32, 1, b"\x00\x00", b"\x01\x00", rva + 0x32 - RW_DELTA))

    label_sites = []
    for va_a, va_b, ea, eb, _ in mlut_labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    leaf_sites = [
        (LEAF_VA + 0x18, 1, appfw.at(LEAF_VA + 0x18, 8), struct.pack("<II", CK_EV0, CK_EV1), LEAF_VA + 0x18 - RW_DELTA),
        (LEAF_VA + 0x24, 1, appfw.at(LEAF_VA + 0x24, 4), struct.pack("<I", 0x000000D4),      LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x90, 1, appfw.at(LEAF_VA + 0x90, 4), struct.pack("<I", 0),               LEAF_VA + 0x90 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, appfw.at(LEAF_VA + 0x3E, 2), struct.pack("<H", 1),               LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites:
        assert ob != nb and not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d = [
        (ROWS_VA,                           0, appfw.at(ROWS_VA, 8),                           b"", ROWS_VA - RW_DELTA),
        (ROWS_VA + (NROWS - 1) * ROW_BYTES, 0, appfw.at(ROWS_VA + (NROWS - 1) * ROW_BYTES, 8), b"", ROWS_VA + (NROWS - 1) * ROW_BYTES - RW_DELTA),
        (LEAF_VA + 0x04,                    0, appfw.at(LEAF_VA + 0x04, 8),                    b"", LEAF_VA + 0x04 - RW_DELTA),
        (LEAF_VA + 0x20,                    0, appfw.at(LEAF_VA + 0x20, 4),                    b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x28,                    0, appfw.at(LEAF_VA + 0x28, 4),                    b"", LEAF_VA + 0x28 - RW_DELTA),
        (LEAF_VA + 0x54,                    0, appfw.at(LEAF_VA + 0x54, 4),                    b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x60,                    0, appfw.at(LEAF_VA + 0x60, 16),                   b"", LEAF_VA + 0x60 - RW_DELTA),
    ]
    pb_ds = guards_d + row_en_sites + label_sites + leaf_sites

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
        (APPFW_HOOK_LOAD,  1, appfw.at(APPFW_HOOK_LOAD, 4),  patch_load),
        (APPFW_HOOK_EXIST, 1, appfw.at(APPFW_HOOK_EXIST, 4), patch_exist),
        (APPFW_HOOK_ISBIN, 1, appfw.at(APPFW_HOOK_ISBIN, 4), patch_isbin),
    ]
    for va, k, ob, nb in pb_s0:
        assert appfw.at(va, len(ob)) == ob
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert len(ob) == len(nb) and ob != nb

    ptr_specs = [
        (LEAF_VA + 0x70, "cond",     True),
        (LEAF_VA + 0x78, "get",      True),
        (LEAF_VA + 0x80, "set",      True),
        (LEAF_VA + 0x88, "commit",   False),
        (LEAF_VA + 0xA8, "avail",    True),
        (CK_PTR_VA,      "ck_cycle", True),
    ]
    for i in range(NROWS):
        rva = ROWS_VA + i * ROW_BYTES
        ptr_specs.append((rva + 0x98, "avail", True))

    pb_ptrs = []
    for va, role, expect_rel in ptr_specs:
        assert (va & 7) == 0 and appfw.in_relro(va, 8)
        old_t = appfw.relative[va] if expect_rel else 0
        pb_ptrs.append((va, va - RW_DELTA, old_t, role))

    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in pb_ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"Internal pb_ds/ptr overlap: 0x{a:x}+{la} vs 0x{b:x}"

    pb_trees = [
        (0x07603030, CK_EV0, CK_DONOR_GRP, LEAF_GRP),
        (0x07603030, CK_EV1, CK_DONOR_GRP, LEAF_GRP),
    ]

    print(f"  Sites built: pb_s0={len(pb_s0)}, pb_ds={len(pb_ds)}, pb_ptr={len(pb_ptrs)}, pb_tree={len(pb_trees)}")
    return pb_s0, pb_ds, pb_ptrs, pb_trees


pb_s0, pb_ds, pb_ptrs, pb_trees = build_sites()


# =========================================================================
# 5. Compile & Capstone-Audit PIC AArch64 Block (-mgeneral-regs-only: 0 ADRP, 0 LSE, 0 FP!)
# =========================================================================
def compile_and_audit_pic_block():
    abi_src = _paths.find_file("mlut_ram_abi.h").read_text(encoding="utf8")
    blk_src = _paths.find_file("mlut_ram_block.c").read_text(encoding="utf8")
    audit_zero_nvram_text(abi_src, "mlut_ram_abi.h")
    audit_zero_nvram_text(blk_src, "mlut_ram_block.c")
    audit_zero_nvram_text(pool_hdr_txt, "mlut_ram_pool.h")

    with tempfile.TemporaryDirectory(dir=OUT_DIR, prefix="_pic_mlut_") as td_s:
        td = Path(td_s)
        (td / "mlut_ram_abi.h").write_text(abi_src, encoding="utf8", newline="\n")
        (td / "mlut_ram_pool.h").write_text(pool_hdr_txt, encoding="ascii", newline="\n")
        (td / "ux_toast_bus.h").write_bytes(_paths.find_file("ux_toast_bus.h").read_bytes())
        (td / "mlut_ram_block.c").write_text(blk_src, encoding="utf8", newline="\n")
        (td / "link.ld").write_text(
            "ENTRY(mlut_avail)\nSECTIONS {\n  . = 0;\n"
            "  .text : { KEEP(*(.text.0hdr)) KEEP(*(.text.1avail)) *(.text*) *(.rodata*) }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n}\n",
            encoding="ascii", newline="\n",
        )
        obj, elf, raw_bin = td / "blk.o", td / "blk.elf", td / "blk.bin"
        cflags = [
            "-target", "aarch64-linux-gnu", "-mcpu=generic-fp_armv8-neon", "-Oz", "-mcmodel=tiny",
            "-mgeneral-regs-only",
            "-fno-jump-tables", "-fno-tree-vectorize",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fPIE", "-fno-plt",
            "-ffixed-x18", "-fno-asynchronous-unwind-tables", "-mno-outline-atomics",
            "-ffunction-sections", "-Wall", "-Wextra", "-Werror", f"-I{td}",
        ]
        run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "mlut_ram_block.c"), "-o", str(obj)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
             f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,-u,mlut_scope_override", str(obj), "-o", str(elf)])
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

        assert syms["H"] == 0 and syms["mlut_avail"] == 0x40
        entry_offs = {
            "avail":          syms["mlut_avail"],
            "get":            syms["mlut_get"],
            "set":            syms["mlut_set"],
            "commit":         syms["mlut_commit"],
            "ck_cycle":       syms["mlut_ck_cycle"],
            "activate_slot":  syms["mlut_activate_slot"],
            "cond":           syms["mlut_cond"],
            "hook_load":      syms["mlut_hook_load"],
            "hook_exist":     syms["mlut_hook_exist"],
            "hook_isbin":     syms["mlut_hook_isbin"],
            "scope_override": syms["mlut_scope_override"],
        }
        struct.pack_into(
            "<10I", raw, 0x18,
            entry_offs["avail"], entry_offs["get"], entry_offs["set"], entry_offs["commit"],
            entry_offs["ck_cycle"], entry_offs["activate_slot"], entry_offs["cond"],
            entry_offs["hook_load"], entry_offs["hook_exist"], entry_offs["hook_isbin"],
        )

        md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
        total_insns = 0
        get_svcs = 0
        fp_insns = 0
        for fn_name, fva, fsz in funcs:
            insns = list(md.disasm(bytes(raw[fva : fva + fsz]), fva))
            assert sum(i.size for i in insns) == fsz, f"Disasm gap in {fn_name}"
            total_insns += len(insns)
            for ins in insns:
                mn = ins.mnemonic.lower()
                assert mn != "adrp", f"FORBIDDEN ADRP in {fn_name} @ 0x{ins.address:x}: {mn} {ins.op_str}"
                for lse in FORBIDDEN_LSE_PREFIXES:
                    assert not mn.startswith(lse), f"FORBIDDEN LSE '{mn}' in {fn_name} @ 0x{ins.address:x}"
                if is_fp_insn(ins):
                    fp_insns += 1
                    raise AssertionError(f"FORBIDDEN FP/SIMD in {fn_name} @ 0x{ins.address:x}: {mn} {ins.op_str}")
                if fn_name == "mlut_get" and mn == "svc":
                    get_svcs += 1
        assert get_svcs == 0 and fp_insns == 0
        audit_zero_nvram_bytes(bytes(raw), "mlut_ram_block.bin")
        print(f"  PIC block audited: {len(raw):,} B ({len(funcs)} funcs, {total_insns} insns, "
              f"0 ADRP, 0 LSE, 0 FP/SIMD, 0 svc in mlut_get, 0 NVRAM, 0 /usr/data/lut)")
        return bytes(raw), entry_offs, len(funcs), total_insns


block_blob, entry_offs, pic_nfuncs, pic_ninsns = compile_and_audit_pic_block()


# =========================================================================
# 6. Emit expected_pb_mlut_ram_c2_v1.h, mlut_ram_c2_v1.json & Build L36/37/38
# =========================================================================
def build_levels_36_37_38():
    pb_max = max(128, len(pb_s0), len(pb_ds), len(pb_ptrs), len(pb_trees))
    lines = [
        f"/* Generated by build_mlut_ram_v4.py: {DESIGN} (Wave 27 v4: Spectral Print-Film 20^3 HW IPSX Engine). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_MAX {pb_max}",
        f"#define PB_RW_DELTA 0x{RW_DELTA:x}",
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptrs)}",
        f"#define PB_N_TREE {len(pb_trees)}",
        f"#define PB_OFF_SCOPE_OVERRIDE 0x{entry_offs['scope_override']:x}u",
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
    hdr_path = OUT_DIR / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text("\n".join(lines) + "\n", encoding="utf8", newline="\n")

    loader_p = _paths.find_file("mlut_ram_loader.c")
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=generic-fp_armv8-neon", "-mgeneral-regs-only", "-mno-outline-atomics",
        "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
        f"-I{OUT_DIR}", f"-I{_paths.SRC_DIR}",
    ]

    audit_zero_nvram_text(loader_p.read_text(encoding="utf8"), "mlut_ram_loader.c")
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
    shas = {}
    for lv in (36, 37, 38):
        out_so = OUT_DIR / f"libJit_c2_level{lv}_{DESIGN}.so"
        extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else []
        run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="expected_pb_{DESIGN}.h"'] + extra +
            [str(loader_p), "-o", str(out_so)])
        data = out_so.read_bytes()
        audit_zero_nvram_bytes(data, out_so.name)
        assert len(data) <= 65520, f"{out_so.name} exceeds 65,520 B limit ({len(data)} B)!"
        so_elf = Elf64(out_so)
        assert so_elf.soname() == "libJit.so"
        assert len(so_elf.needed) == 0, f"Unexpected DT_NEEDED in {out_so.name}"
        assert len(so_elf.undef_dynsyms()) == 0, f"Undefined dynsyms in {out_so.name}: {so_elf.undef_dynsyms()}"
        for _, p_flags, p_off, p_va, _, p_fsz, _, _ in so_elf.loads:
            if p_flags & 1:
                insns = list(md.disasm(data[p_off : p_off + (p_fsz & ~3)], p_va))
                for idx_i, ins in enumerate(insns):
                    mn = ins.mnemonic.lower()
                    for lse in FORBIDDEN_LSE_PREFIXES:
                        assert not mn.startswith(lse)
                    assert not is_fp_insn(ins), f"Unexpected FP in {out_so.name}: {mn} {ins.op_str}"
                    if lv == 36 and mn == "svc":
                        win = " ".join(f"{x.mnemonic} {x.op_str}" for x in insns[max(0, idx_i - 6) : idx_i])
                        assert "#0x44" not in win and "#68" not in win
        sha = hashlib.sha256(data).hexdigest()
        shas[lv] = (sha, len(data))
        print(f"  BUILT {out_so.name}: {len(data):,} B (<= 65,520 B, headroom {65520-len(data):,} B), SONAME=libJit.so, 0 FP/LSE, SHA256={sha}")

    return shas


shas = build_levels_36_37_38()


def build_usb_uploader_template():
    src_p = _paths.find_file("mlut_usb_uploader.c")
    audit_zero_nvram_text(src_p.read_text(encoding="utf8"), "mlut_usb_uploader.c")
    out_so = OUT_DIR / "libJit_mlut_usb_template.so"
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=generic-fp_armv8-neon", "-mgeneral-regs-only", "-mno-outline-atomics",
        "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
        f"-I{OUT_DIR}", f"-I{_paths.SRC_DIR}",
    ]
    run(cc_so + [str(src_p), "-o", str(out_so)])
    data = out_so.read_bytes()
    audit_zero_nvram_bytes(data, out_so.name)
    assert len(data) <= 65520
    so_elf = Elf64(out_so)
    assert so_elf.soname() == "libJit.so"
    assert len(so_elf.needed) == 0 and len(so_elf.undef_dynsyms()) == 0
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
    for _, p_flags, p_off, p_va, _, p_fsz, _, _ in so_elf.loads:
        if p_flags & 1:
            for ins in md.disasm(data[p_off : p_off + (p_fsz & ~3)], p_va):
                mn = ins.mnemonic.lower()
                for lse in FORBIDDEN_LSE_PREFIXES:
                    assert not mn.startswith(lse)
                assert not is_fp_insn(ins)
    marker = struct.pack("<IIIII3I", 0x554C4D57, 1, 0, 3, 0, 0x50544C4D, 0x31565355, 0x42554321) + b"MLUT_TEMPLATE_PLACEHOLDER_V1\x00"
    off = data.find(marker)
    assert off > 0 and data.find(marker, off + 1) == -1 and (off & 63) == 0
    sha = hashlib.sha256(data).hexdigest()
    print(f"  BUILT {out_so.name}: {len(data):,} B (<= 65,520 B, payload@0x{off:x}, SONAME=libJit.so), SHA256={sha}")
    return sha, len(data), off


tmpl_sha, tmpl_sz, tmpl_off = build_usb_uploader_template()

doc = {
    "design": DESIGN,
    "version": "v4",
    "build": "a7c2_201",
    "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
    "title": "Wave 27 v4: Pure-Integer Spectral Print-Film & Cinema Monitoring 20^3 HW IPSX Engine (11 Procedural LUTs + 16-Slot RAM Pool + MLSP Tier A)",
    "kind": "pb_block",
    "artifact": "appFw.so volatile RAM pool (0 /usr/data/lut writes, 0 NVRAM, 0 cpapp patches, 0 float/FP insns)",
    "generated_by": "build_mlut_ram_v4.py",
    "pic_block": {
        "bytes": len(block_blob),
        "functions": pic_nfuncs,
        "instructions": pic_ninsns,
        "zero_adrp": True,
        "zero_lse": True,
        "zero_fp_simd": True,
    },
    "builtins": [
        {"id": 0,  "row": 2,    "name": "EL Zone S-Log3",   "desc": "Ed Lachman 15-stop scale in S-Log3 / S-Gamut3.Cine (MLSP Tier A)"},
        {"id": 1,  "row": 3,    "name": "ARRI False Color", "desc": "ARRI IRE False Color calibrated for S-Log3 IPSX (MLSP Tier A)"},
        {"id": 2,  "row": 4,    "name": "Kodak 2383 D65",   "desc": "Subtractive CMY Beer-Lambert Kodak 2383 D65 Spectral Cinema Print"},
        {"id": 3,  "row": 5,    "name": "ARRI Reveal 709",  "desc": "ARRI Reveal-style neutral Cine 709 with perceptual highlight roll-off"},
        {"id": 4,  "row": 6,    "name": "Kodak Tri-X 400",  "desc": "Panchromatic silver-gelatin Kodak Tri-X 400 B&W darkroom print"},
        {"id": 5,  "row": None, "name": "IRE Spectrum",     "desc": "11-band stepped IRE contour (MLSP Tier A peer for scope_osd v4.1)"},
        {"id": 6,  "row": None, "name": "Astro Night Red",  "desc": "650 nm scotopic night vision (8000/8000 G==0&&B==0, MLSP Tier A)"},
        {"id": 7,  "row": 9,    "name": "Kodak 2383 D55",   "desc": "Warm 5500K theatrical Kodak 2383 print (Row 9 Bank[0])"},
        {"id": 8,  "row": 7,    "name": "Fujifilm 3513DI",  "desc": "Subtractive CMY Beer-Lambert Fujifilm 3513DI cinema print"},
        {"id": 9,  "row": 8,    "name": "CineStill 800T",   "desc": "Tungsten 3200K night-shoulder cinema print stock"},
        {"id": 10, "row": 9,    "name": "Mono Clip Check",  "desc": "Monochrome exposure + >94% crimson clip / <3% cobalt crush (Row 9 Bank[1])"},
    ],
    "menu_leaf": {
        "placement": "Cinema Lab > Monitor LUT",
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
    "entry_offsets": {k: f"0x{v:x}" for k, v in entry_offs.items()},
    "binaries": {
        f"level{lv}": {"file": f"libJit_c2_level{lv}_{DESIGN}.so", "bytes": sz, "sha256": sha}
        for lv, (sha, sz) in shas.items()
    },
    "usb_template": {
        "file": "libJit_mlut_usb_template.so",
        "bytes": tmpl_sz,
        "payload_offset": f"0x{tmpl_off:x}",
        "sha256": tmpl_sha,
    },
}
(OUT_DIR / f"{DESIGN}.json").write_text(json.dumps(doc, indent=2) + "\n", encoding="utf8", newline="\n")


# =========================================================================
# 7. Cross-Suite Collision Audit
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

    RETIRED = {"expected_mp_lcdcycle_c2_v1.h", f"expected_pb_{DESIGN}.h"}
    headers = []
    for root in (KIT_PP, KIT_HELPER, _paths.WORK_ROOT):
        if root.exists():
            headers += list(root.rglob("expected_pb_*.h")) + list(root.rglob("expected_mp_*.h"))

    checked = 0
    seen = set()
    for hp in sorted(headers):
        rp = hp.resolve()
        if rp in seen or hp.name in RETIRED:
            continue
        seen.add(rp)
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

    print(f"  CROSS-MODULE COLLISION AUDIT PASSED: 0 collisions across {checked} peer appFw.so headers!")


audit_collisions()


# =========================================================================
# 8. Optional c2_level_run --selftest (36/36) + Layer-1 WSL2 QEMU
# =========================================================================
def run_selftests_and_layer1_qemu():
    if not _paths.skip_builder_selftest():
        sys.path.insert(0, str(TEST_CT6.parent / "CT1_usb_first_contact"))
        sys.path.insert(0, str(TEST_CT6))
        import c2_level_run as c2  # noqa: E402

        for lv, (sha, _) in shas.items():
            c2.PINS[(lv, DESIGN)] = sha
        c2.install()

        for lv, (sha, _) in shas.items():
            so = OUT_DIR / f"libJit_c2_level{lv}_{DESIGN}.so"
            lib_bytes = so.read_bytes()
            assert hashlib.sha256(lib_bytes).hexdigest() == sha
            c2.R.LIB_SHA256 = sha
            c2.R.LEVEL = lv
            done = c2.R.selftest(lib_bytes)
            assert len(done) == 36, f"Expected 36 selftest cases for L{lv}, got {len(done)}"
            print(f"  c2_level_run --selftest L{lv} ({DESIGN}): {len(done)}/36 PASS!")

    if not _paths.skip_qemu():
        sys.path.insert(0, str(QEMU_BENCH))
        import layer1_qemu_harness as l1  # noqa: E402

        rep = l1.run_layer1_smoke(
            apply_steps=[{"level": 37, "design": DESIGN, "so_path": str(OUT_DIR / f"libJit_c2_level37_{DESIGN}.so")}],
            check36_steps=[{"level": 36, "design": DESIGN, "so_path": str(OUT_DIR / f"libJit_c2_level36_{DESIGN}.so")}],
            putback_steps=[{"level": 38, "design": DESIGN, "so_path": str(OUT_DIR / f"libJit_c2_level38_{DESIGN}.so")}],
            extra_header_dirs=[OUT_DIR],
            test_reapply=True,
            run_menu_walker=True,
        )
        (OUT_DIR / "layer1_qemu_report.json").write_text(json.dumps(rep, indent=2) + "\n", encoding="utf8")
        assert rep.get("all_ok") is True, f"Layer-1 QEMU smoke FAILED! See {OUT_DIR / 'layer1_qemu_report.json'}"
        mw = rep.get("menu_walker", {})
        print(f"  LAYER-1 WSL2 QEMU SMOKE PASSED: all_ok={rep['all_ok']}, "
              f"menu_walker_ok={mw.get('ok')}, wall_ms={rep.get('host_wall_ms')} ms!")


run_selftests_and_layer1_qemu()

print("\n=== BUILD SUCCESS: Wave 27 Hardware 3D-MLUT v4 (`mlut_ram_c2_v1`) ===")
for lv in (36, 37, 38):
    sha, sz = shas[lv]
    print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {sz:,} B')
print(f'    ("template", "libJit_mlut_usb_template.so"): "{tmpl_sha}",  # {tmpl_sz:,} B (payload@0x{tmpl_off:x})')
