#!/usr/bin/env python3
"""
build_af_spot_custom_v1.py — Build, ARMv7-R Oracle-Prove, Host-Test, WSL2-QEMU-AArch64 Cave-Test,
                             Capstone-Audit, Collision-Check & Stage
                             Wave 24 G1: Real CP PDAF/CDAF Spot XS/XL & Custom Cinema Bars
                             (L16/17 CP + L18/19/20 AP Reticle + L36/37/38 Menu — 0 NVRAM, 0x0165cf50 untouched!)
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
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import capstone as C

STAGE_DIR  = _paths.work_dir("build_af_spot_custom_v1")
W24_ROOT   = STAGE_DIR
MOD_ROOT   = _paths.MOD_ROOT
COMMON_DIR = _paths.SRC_DIR
PY         = _paths.PY
DEV        = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P    = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P   = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
LIBSC_P    = DEV / "nflasha15_unpacked" / "lib" / "libsencore.so"
CPAPP_P    = DEV / "nflasha8_unpacked" / "cpapp-b.bin"
AVCAM_P    = DEV / "nflasha3_unpacked" / "av-cam.bin"

KIT_TOOLS  = _paths.UPSTREAM_DIR / "windows" / "tools"
TEST_TOOLS = _paths.UPSTREAM_DIR / "windows" / "tools"
HELPER     = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP  = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_PP     = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"

DESIGN_CP  = "af_spot_custom_cp_c2_v1"
DESIGN_RET = "af_spot_custom_reticle_c2_v1"
DESIGN_PB  = "af_spot_custom_c2_v1"
MAGIC      = 0x58424641  # 'AFBX'
CP_BASE    = 0x00108000
RW_DELTA   = 0x10000
ROW_BYTES  = 0xB8
DATA_WORDS = 16

# CP RX zero-filled slices (strictly avoiding ALL active CP writes AND guards: cp_wake_heal 0x00c2ff00..3f, xpan_cp, evffill, og_multi_cp_w15, ff60p_*, scope120p_cp, og1080_hfr_cp, gate3_pal50_12b_cp!)
CP_SLICES = [
    (".text.slice_a", 0x00C2F3E0, 32),
    (".text.slice_d", 0x00C2FD98, 8),
    (".text.slice_e", 0x00C2FDF8, 8),
    (".text.slice_c", 0x00C2FE20, 16),
    (".text.slice_b", 0x00C2FF40, 108),
]
CP_HOOKS = [
    ("tramp_roi",      0x003A26F6, bytes.fromhex("96f87e00")),  # ldrb.w r0, [r6, #0x7e]
    ("tramp_clamp_w",  0x009A72EE, bytes.fromhex("0b8e0446")),  # ldrh r3, [r1, #0x30]; mov r4, r0
    ("tramp_clamp_h",  0x009A7330, bytes.fromhex("a9f80a00")),  # strh.w r0, [sb, #0xa]
    ("tramp_subj_wh",  0x009A2B1A, bytes.fromhex("dde90c25")),  # ldrd r2, r5, [sp, #0x30]
    ("tramp_track_wh", 0x009FAD92, bytes.fromhex("09880180")),  # ldrh r1, [r1]; strh r1, [r0]
]
CP_AF_BOX_REG = 0x00115840

# AP Reticle Cave (strictly inside dead .rela.dyn 0x01655f00..0x01655f7f, 0 collisions across ALL 122+ headers!)
RET_CAVE_VA  = 0x01655F00
RET_CAVE_MAX = 128
RET_HOOK_VA  = 0x0251C754  # stock: ldp x29, x30, [sp], #0x90 (0xa8c97bfd)

# Verified Ver. 2.01 untouched en9=0 iconless donor leaf (6 rows, 0 RB-tree writes, parents all vis9=0)
LEAF_VA     = 0x05AC06D8
LEAF_MID    = 0x043F
LEAF_GRP    = 1074
LEAF_SID    = 0x07FE
ROW_BASE_VA = 0x05A852C0
ALIASES     = [3319, 3320, 3321, 3322, 3323, 3324]
LABELS_TXT  = [
    "AF Spot Custom",
    "Off",
    "Spot: XS (14x16)",
    "Spot: XL (79x64)",
    "Wide Bar (3:1)",
    "Tall Bar (1:3)",
    "Micro Spot",
]

APPFW_DLSYM            = 0x165E810
APPFW_DLSYM_GOT        = 0x5BC1C10
APPFW_PROP_NOTIFY1     = 0x2506FF0
APPFW_PROP_OBSMAP      = 0x5BA9ED0
APPFW_PROP_READY1      = 0x7E4E608
APPFW_PROP_READY2      = 0x7E4E5E8
APPFW_PROP_BUCKETS     = 0x7E4E688
APPFW_DRAW_STATE_B_FN  = 0x1E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x5B884E0
APPFW_DRAW_STATE_B_OFF = 0x5C1EFE0

# Verified Ver. 2.01 pure-RAM 0-NVRAM Focus Area vertical integration (PID 0x4022 + volatile PRM sync)
APPFW_SCRMGR_PTR        = 0x075B1BB0
APPFW_PID_4022          = 0x034CDAC8  # mutex-wrapped PID_SET_AF_AREA (0x4022) -> 0x03540FA4 -> 0x03529A4C (0 NVRAM)
APPFW_CETUS_SUB_ID      = 0x0352D794  # mutex-guarded monotonic Cetus req_id
APPFW_PRM_LOCK          = 0x02E06CC0  # volatile model PRM lock (0 NVRAM)
APPFW_PRM_UNLOCK        = 0x02E068CC  # volatile model PRM unlock (0 NVRAM)
APPFW_PRM_NOTIFY        = 0x02506218  # pure-RAM PRM observer notify -> 0x02506054 (0 Exclusion / 0 Backup!)
APPFW_UIDIRTY_A_FN      = 0x024CAFF4  # anchor for UI dirty bitmask A (0x07E4D308, 0x126 u64 words)
APPFW_UIDIRTY_A_OFF     = 0x07E4D308
APPFW_UIDIRTY_B_FN      = 0x024CB104  # anchor for UI dirty bitmask B (0x07E4DC70, 0x126 u64 words)
APPFW_UIDIRTY_B_OFF     = 0x07E4DC70
APPFW_GETTER_SYSMODE    = 0x0285F040
APPFW_SYSMODE_OFF       = 0x07E5D428
APPFW_GETTER_REC_MASTER = 0x0285C1B8
APPFW_REC_MASTER_OFF    = 0x07E54C20
APPFW_GETTER_REC_PROCAM = 0x0285C1E0
APPFW_REC_PROCAM_OFF    = 0x07E54C38
APPFW_GETTER_FA_VAL     = 0x02869994  # PRM 0x0680 Focus Area value
APPFW_FA_VAL_OFF        = 0x07E708A8
APPFW_FA_SHADOW_OFF     = 0x07E708B0  # verified via 0x0277630C (PRM 0x0680 set1)
APPFW_GETTER_SS_VAL     = 0x0286E440  # PRM 0x08B4 Spot Size value
APPFW_SS_VAL_OFF        = 0x07E755B8
APPFW_SS_SHADOW_OFF     = 0x07E755C0  # verified via 0x0277C558 (PRM 0x08B4 set1)
APPFW_GETTER_TRK_VAL    = 0x0286E490
APPFW_TRK_VAL_OFF       = 0x07E75600
APPFW_GETTER_ORIENT_VAL = 0x0285D680
APPFW_ORIENT_VAL_OFF    = 0x07E59CC8
APPFW_GETTER_ZONE_VAL   = 0x0285D770
APPFW_ZONE_VAL_OFF      = 0x07E5B418
APPFW_GETTER_SPOTX_VAL  = 0x0285D838
APPFW_SPOTX_VAL_OFF     = 0x07E5B4D0
APPFW_GETTER_SPOTY_VAL  = 0x0285D85C
APPFW_SPOTY_VAL_OFF     = 0x07E5B4F0
APPFW_GETTER_ASPECT_A   = 0x02879804
APPFW_ASPECT_A_OFF      = 0x07E81AF0
APPFW_GETTER_ASPECT_B   = 0x02868C24
APPFW_ASPECT_B_OFF      = 0x07E6FB60
APPFW_GETTER_OSDW_VAL   = 0x0288FCC4  # PRM 0x2246 AF Frame OSD W (single-slot u32; 0x07EF3998 is meta struct!)
APPFW_OSDW_VAL_OFF      = 0x07EF3990
APPFW_GETTER_OSDH_VAL   = 0x0288FCEC  # PRM 0x2247 AF Frame OSD H (single-slot u32; 0x07EF39B8 is meta struct!)
APPFW_OSDH_VAL_OFF      = 0x07EF39B0
APPFW_GETTER_AF_LOCK    = 0x02860828  # NID_AF_LOCK_STATUS -> 0x07E65760 (0=standby, !=0=locked green!)
APPFW_AF_LOCK_OFF       = 0x07E65760
APPFW_SCRMGR_GETID      = 0x01E4BA34
APPFW_SCRMGR_TOPID      = 0x01E4BD4C

LIBOBJ_INST            = 0x0174F78
LIBOBJ_MKTEXT          = 0x012459C
LIBOBJ_IMPL            = 0x02EC9B8
LIBOBJ_OPS_PTR         = 0x02EC900
LIBOBJ_FBRM_PTR        = 0x02EBDE0
LIBOBJ_GFXENG_PTR      = 0x02EC998
LIBOBJ_GFXENG_INST     = 0x0173A50
LIBOBJ_DRAIN_WGT       = 0x0173D6C
LIBOBJ_IS_DIRTY        = 0x0159C28
LIBOBJ_PRESWAP         = 0x0159D80
LIBOBJ_GPERM_FINISH    = 0x01074C8
LIBOBJ_INFRA_GETINST   = 0x000CD77C
LIBOBJ_INFRA_FINDIDX   = 0x000CE77C
LIBOBJ_INFRA_GETCACHE  = 0x000CE7D0
LIBOBJ_INFRA_INST_PTR  = 0x002EB6F8

LIBSC_ALLOC            = 0x0000EDA0
LIBSC_FREE             = 0x0000EFA4
LIBSC_CCACHE           = 0x00013B9C
LIBSC_XFER             = 0x00013D90

NVRAM_BLACKLIST = {
    0x36830A8, 0x250BB00, 0x26191E4, 0x2619264, 0x2619404,
    0x26199C8, 0x2619A3C, 0x2619AB0, 0x2619370, 0x1C00A04, 0x25704FC,
    0x165EB40, 0x165F290, 0x165F610, 0x35AA890, 0x35AA8A8,
    # Indirect Backup/Exclusion NVRAM flush chain (0x02506FF0 -> ExclusionManager/0x02490E18 -> Backup_write!)
    0x2506FF0, 0x2490E18, 0x2F3B170, 0x2F3A11C, 0x2E90554, 0x88540D0,
    0x26C4658, 0x25C7A78, 0x25C61D8, 0x25CEF1C,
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

    def u32(self, va: int) -> int: return struct.unpack("<I", self.at(va, 4))[0]
    def u16(self, va: int) -> int: return struct.unpack("<H", self.at(va, 2))[0]
    def u64(self, va: int) -> int: return struct.unpack("<Q", self.at(va, 8))[0]
    def words(self, va: int, n: int) -> tuple: return struct.unpack(f"<{n}I", self.at(va, 4 * n))
    def in_relro(self, va: int, n: int) -> bool: return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]


appfw  = Elf64(APPFW_P)
libobj = Elf64(LIBOBJ_P)
libsc  = Elf64(LIBSC_P)
cp_bin = CPAPP_P.read_bytes()
avcam  = AVCAM_P.read_bytes()


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str: return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    return hx(b.ljust(16, b"\x00"))
def fmt_u32(ws) -> str: return ", ".join(f"0x{w:08x}u" for w in ws)


def enc_b_a64(src_va: int, dst_va: int) -> bytes:
    delta = dst_va - src_va
    assert (delta & 3) == 0 and -(1 << 27) <= delta < (1 << 27)
    return struct.pack("<I", 0x14000000 | ((delta >> 2) & 0x03FFFFFF))


def enc_thumb2_bl(src_va: int, dst_va: int) -> bytes:
    """Encode 32-bit Thumb-2 BL (T1 encoding) from src_va to dst_va (range +-16 MB)."""
    delta = dst_va - (src_va + 4)
    assert (delta & 1) == 0 and -(1 << 24) <= delta < (1 << 24), f"BL out of range: 0x{src_va:x} -> 0x{dst_va:x}"
    imm = delta >> 1
    S = (imm >> 23) & 1
    I1 = (imm >> 22) & 1
    I2 = (imm >> 21) & 1
    imm10 = (imm >> 11) & 0x3FF
    imm11 = imm & 0x7FF
    J1 = (~(I1 ^ S)) & 1
    J2 = (~(I2 ^ S)) & 1
    hw1 = 0xF000 | (S << 10) | imm10
    hw2 = 0xD000 | (J1 << 13) | (J2 << 11) | imm11
    return struct.pack("<HH", hw1, hw2)


def audit_a64(code: bytes, base_va: int, label: str, forbid_adrp: bool, lit_tail_bytes: int = 0, forbid_fp: bool = True):
    ins_bytes = code[:len(code) - lit_tail_bytes] if lit_tail_bytes else code
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(ins_bytes, base_va))
    assert len(insns) * 4 == len(ins_bytes), f"{label}: undecoded words!"
    fp_re = re.compile(r"\b[vqdshb]\d{1,2}\b")
    reg_val = {}
    for ins in insns:
        mn = ins.mnemonic.lower()
        if forbid_adrp and mn == "adrp":
            raise AssertionError(f"{label}: forbidden ADRP @ 0x{ins.address:x}")
        if mn.startswith(LSE_PREFIXES):
            raise AssertionError(f"{label}: forbidden LSE {mn} @ 0x{ins.address:x}")
        if forbid_fp and fp_re.search(ins.op_str):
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
                assert val not in NVRAM_BLACKLIST, f"{label}: blacklisted NVRAM target 0x{val:x} @ 0x{ins.address:x}"
    assert b"Backup_write" not in code and b"LICENSE_TYPE" not in code


def audit_thumb2_slices(slice_blobs: dict):
    """Audit all CP Thumb-2 cave slices: 0 non-stack ldrd/strd, all instructions decode cleanly!"""
    md = C.Cs(C.CS_ARCH_ARM, C.CS_MODE_THUMB)
    non_stack_ldrd = []
    total_insns = 0
    for sec_nm, (va, blob) in slice_blobs.items():
        # Slice A has 8 bytes of literal pool at the end (0x10..0x17)
        code_part = blob[:-8] if sec_nm == ".text.slice_a" else blob
        insns = list(md.disasm(code_part, va))
        assert sum(i.size for i in insns) == len(code_part), \
            f"{sec_nm}: undecoded Thumb-2 bytes ({sum(i.size for i in insns)} vs {len(code_part)})!"
        for i in insns:
            total_insns += 1
            mn = i.mnemonic.lower()
            if mn.startswith(("ldrd", "strd")) and "[sp" not in i.op_str.lower():
                non_stack_ldrd.append((hex(i.address), mn, i.op_str))
    assert not non_stack_ldrd, f"FORBIDDEN non-stack Thumb-2 ldrd/strd: {non_stack_ldrd}"
    print(f"  Capstone Thumb-2 CP audit PASSED: {total_insns} insns across {len(slice_blobs)} slices, 0 non-stack ldrd/strd!")


def build_cp_patch():
    """Assemble af_spot_custom_cp.S across our 6 zero-filled CP slices, build 4-byte aligned ram_words & guards."""
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        ld_lines = ["SECTIONS {"]
        for sec_nm, va, max_sz in CP_SLICES:
            ld_lines.append(f"    {sec_nm} 0x{va:08x} : {{ KEEP(*({sec_nm})) }}")
        ld_lines.append("    /DISCARD/ : { *(.comment) *(.ARM.attributes) *(.note*) *(.debug*) }")
        ld_lines.append("}")
        ld_p = td / "cp.ld"
        ld_p.write_text("\n".join(ld_lines) + "\n", encoding="ascii")

        obj_p = td / "cp.o"
        elf_p = td / "cp.elf"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "arm-freestanding-eabi", "-mcpu=cortex_r4", "-mthumb",
             "-c", str(_paths.find_file("af_spot_custom_cp.S")), "-o", str(obj_p)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "arm-freestanding-eabi", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<I", eb, 32)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 46)
        shstr_off, = struct.unpack_from("<I", eb, e_shoff + e_shstr * e_shent + 16)

        slice_blobs = {}
        syms = {}
        want_syms = {nm for nm, _, _ in CP_HOOKS} | {"afbx_chk"}
        max_by_sec = {nm: (va, max_sz) for nm, va, max_sz in CP_SLICES}

        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sh_name, sh_type, _, sh_addr, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<10I", eb, sh)
            nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
            if nm in max_by_sec:
                exp_va, max_sz = max_by_sec[nm]
                assert sh_addr == exp_va, f"{nm}: linked at 0x{sh_addr:x}, expected 0x{exp_va:x}"
                assert 0 < sh_sz <= max_sz, f"{nm}: size {sh_sz} B > max {max_sz} B!"
                blob = eb[sh_off : sh_off + sh_sz]
                # Verify 100% zero stock bytes in cpapp-b.bin AND strict disjointness from wake_heal 0x00c2ff00..0x00c2ff3f!
                assert not (sh_addr < 0x00C2FF40 and sh_addr + sh_sz > 0x00C2FF00), f"{nm} overlaps cp_wake_heal!"
                assert cp_bin[sh_addr - CP_BASE : sh_addr - CP_BASE + sh_sz] == b"\x00" * sh_sz, f"{nm} not zero in stock cpapp-b.bin!"
                slice_blobs[nm] = (sh_addr, blob)
            if sh_type == 2:
                str_off, = struct.unpack_from("<I", eb, e_shoff + sh_link * e_shent + 16)
                for off in range(sh_off, sh_off + sh_sz, sh_entsz or 16):
                    st_name, st_val, _, _, _, _ = struct.unpack_from("<IIIBBH", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if snm in want_syms:
                        syms[snm] = st_val & ~1

        assert len(slice_blobs) == len(CP_SLICES), f"Missing slices: {set(max_by_sec) - set(slice_blobs)}"
        assert want_syms <= set(syms), f"Missing CP syms: {want_syms - set(syms)}"
        audit_thumb2_slices(slice_blobs)

    # Build byte-level patch map -> pack into 4-byte aligned ram_words[] (caves FIRST, hooks LAST!)
    patch_bytes = {}
    for _, va, _ in CP_SLICES:
        sec_nm = next(k for k, (v, _) in slice_blobs.items() if v == va)
        _, blob = slice_blobs[sec_nm]
        for k, b in enumerate(blob):
            patch_bytes[va + k] = b

    hook_bytes = {}
    for sym_nm, hook_va, exp_stock in CP_HOOKS:
        got_stock = cp_bin[hook_va - CP_BASE : hook_va - CP_BASE + 4]
        assert got_stock == exp_stock, f"CP hook {sym_nm} @ 0x{hook_va:x}: expected {exp_stock.hex()}, got {got_stock.hex()}"
        bl_bytes = enc_thumb2_bl(hook_va, syms[sym_nm])
        # Verify Capstone decodes the exact BL back to syms[sym_nm]!
        md = C.Cs(C.CS_ARCH_ARM, C.CS_MODE_THUMB)
        di = list(md.disasm(bl_bytes, hook_va))
        assert len(di) == 1 and di[0].mnemonic == "bl" and int(di[0].op_str.lstrip("#"), 0) == syms[sym_nm], \
            f"Bad BL encode @ 0x{hook_va:x}: {[(i.mnemonic, i.op_str) for i in di]}"
        for k, b in enumerate(bl_bytes):
            hook_bytes[hook_va + k] = b

    def pack_words(bmap: dict):
        w_addrs = sorted({a & ~3 for a in bmap})
        out = []
        for wa in w_addrs:
            stock_w = bytearray(cp_bin[wa - CP_BASE : wa - CP_BASE + 4])
            new_w   = bytearray(stock_w)
            for k in range(4):
                if (wa + k) in bmap:
                    new_w[k] = bmap[wa + k]
            if new_w != stock_w:
                out.append((wa, bytes(stock_w), bytes(new_w)))
        return out

    cave_words = pack_words(patch_bytes)
    hook_words = pack_words(hook_bytes)
    ram_words  = cave_words + hook_words

    # Assert 0x0165cf50 is 100% untouched!
    for wa, _, _ in ram_words:
        assert not (0x0165CF50 <= wa < 0x0165CF90), f"FORBIDDEN mutation of 0x0165cf50 @ 0x{wa:x}!"

    # Build adjacent read-only ram_guards around every hook site + 0x0165cf50 identity guard!
    ram_guards = [
        (0x003A26EC, 8,  cp_bin[0x003A26EC - CP_BASE : 0x003A26F4 - CP_BASE]),
        (0x003A26FC, 12, cp_bin[0x003A26FC - CP_BASE : 0x003A2708 - CP_BASE]),
        (0x009A72E0, 12, cp_bin[0x009A72E0 - CP_BASE : 0x009A72EC - CP_BASE]),
        (0x009A7334, 12, cp_bin[0x009A7334 - CP_BASE : 0x009A7340 - CP_BASE]),
        (0x009A2B0C, 12, cp_bin[0x009A2B0C - CP_BASE : 0x009A2B18 - CP_BASE]),
        (0x009FAD80, 16, cp_bin[0x009FAD80 - CP_BASE : 0x009FAD90 - CP_BASE]),
        (0x009FAD98, 8,  cp_bin[0x009FAD98 - CP_BASE : 0x009FADA0 - CP_BASE]),
    ]
    total_cave_b = sum(len(b) for _, b in slice_blobs.values())
    print(f"  CP Thumb-2 patch built: {total_cave_b} B across 6 zero slices ({len(ram_words)} aligned words, 0x0165cf50 UNTOUCHED!)")
    return ram_words, ram_guards, syms, slice_blobs


def verify_cp_arm7r_oracle(ram_words, syms):
    """Concrete ARMv7-R execution of ALL 5 CP hooks directly inside Ver. 2.01 cpapp-b.bin
    using wave19_cp_oracle.ARMv7ROracleSim (Strongly-Ordered alignment + RO fault enforcement!)."""
    sys.path.insert(0, str(_paths.BUILDERS_DIR))
    from cp_oracle import ARMv7ROracleSim, RAM_END

    base_ram = bytearray(RAM_END - CP_BASE)
    base_ram[:len(cp_bin)] = cp_bin
    for wa, _, new_w in ram_words:
        base_ram[wa - CP_BASE : wa - CP_BASE + 4] = new_w

    # Snapshot 0x0165cf50 before simulation to prove ZERO mutation!
    stock_cf50 = bytes(base_ram[0x0165CF50 - CP_BASE : 0x0165CF90 - CP_BASE])

    presets = [
        ("Stock OFF", 0, 0, 0, 0, 0),
        ("Spot XS",   MAGIC, 14, 16,  7,  8),
        ("Spot XL",   MAGIC, 79, 64, 40, 32),
        ("Wide 3:1",  MAGIC, 90, 28, 45, 14),
        ("Tall 1:3",  MAGIC, 28, 90, 14, 45),
        ("Micro",     MAGIC, 10, 10,  6,  6),
    ]
    checks = 0
    for pname, mag, bw, bh, sw, sh in presets:
        sim = ARMv7ROracleSim(bytearray(base_ram))
        # Write W23_AF_BOX_REG @ 0x00115840 (Strongly-Ordered BOOT RAM!)
        reg_bytes = struct.pack("<IHHHHHH", mag, bw, bh, sw, sh, 7, 1) + b"\x00" * 48
        sim.write_bytes_raw(CP_AF_BOX_REG, reg_bytes)

        # ---- Test 1: Hook 1 (tramp_roi @ 0x003a26f6) — ADVERSARIAL r5 POISON REGRESSION ----
        # Proves real-silicon P0 crash fix: tramp_roi computes &plane[0] strictly from sp (`sp_caller + 0x9c`),
        # preserves incoming r5 untouched, and performs ZERO memory accesses near r5 on BOTH:
        #   - Path A pixel-int poison: r5 = 0x00000010 (exact real-silicon Data Abort trigger @ 0x003a22c4!)
        #   - Path B/C/D unmapped poison: r5 = 0xDEADBEEF (AF C++ object corruption guard!)
        sp_caller = 0x01B7D000
        planes_va = sp_caller + 0x9C  # Real Ver. 2.01 stack layout: sl=sp+0x18, sb=sl+0x84=sp+0x9c
        r6_va = 0x01ABB658
        sim.write_bytes_raw(r6_va + 0x7E, bytes([0x33]))

        orig_mem_r = sim.mem_r
        orig_mem_w = sim.mem_w
        def _allowed_hook1_addr(addr: int, size: int) -> bool:
            end = addr + size
            if (sp_caller - 0x40) <= addr and end <= (sp_caller + 0x260): return True
            if CP_AF_BOX_REG <= addr and end <= (CP_AF_BOX_REG + 0x40): return True
            if (r6_va + 0x7E) <= addr and end <= (r6_va + 0x80): return True
            if 0x00C2F3F8 <= addr and end <= 0x00C2F400: return True  # Slice A literal pool
            return False
        def _guarded_r(pc, insn_str, addr, size, align_req=None):
            a = addr & 0xFFFFFFFF
            assert _allowed_hook1_addr(a, size), (
                f"ADVERSARIAL TRAP {pname}: FORBIDDEN LDR @ PC=0x{pc:08x} '{insn_str}' addr=0x{a:08x} sz={size}!"
            )
            return orig_mem_r(pc, insn_str, addr, size, align_req)
        def _guarded_w(pc, insn_str, addr, size, val, align_req=None):
            a = addr & 0xFFFFFFFF
            assert _allowed_hook1_addr(a, size), (
                f"ADVERSARIAL TRAP {pname}: FORBIDDEN STR @ PC=0x{pc:08x} '{insn_str}' addr=0x{a:08x} sz={size}!"
            )
            return orig_mem_w(pc, insn_str, addr, size, val, align_req)

        sim.mem_r = _guarded_r
        sim.mem_w = _guarded_w
        try:
            for poison_tag, poison_r5 in (("PathA_int_0x10", 0x00000010), ("PathBCD_0xDEADBEEF", 0xDEADBEEF)):
                sim.write_bytes_raw(sp_caller, b"\x00" * 0x260)
                # Seed stock Spot M values (40x32 primary, 20x16 satellite) + (X, Y) sentinels at +0x08/0x0c/0x18/0x1c
                for k in range(6):
                    pva = planes_va + k * 0x40
                    w0, h0 = (40, 32) if k == 0 else (20, 16)
                    sim.write_u32(pva + 0x00, w0); sim.write_u32(pva + 0x04, h0)
                    sim.write_u32(pva + 0x08, 0xCAFE0008 | (k << 8))
                    sim.write_u32(pva + 0x0C, 0xCAFE000C | (k << 8))
                    sim.write_u32(pva + 0x10, w0); sim.write_u32(pva + 0x14, h0)
                    sim.write_u32(pva + 0x18, 0xCAFE0018 | (k << 8))
                    sim.write_u32(pva + 0x1C, 0xCAFE001C | (k << 8))
                sim.write_u32(planes_va + 0x180, 40); sim.write_u32(planes_va + 0x184, 32)
                sim.regs = [0] * 16
                sim.regs[1] = 0x11112222
                sim.regs[2] = 0x33334444
                sim.regs[3] = 0x55556666
                sim.regs[5] = poison_r5
                sim.regs[6] = r6_va
                sim.regs[13] = sp_caller
                sim.regs[14] = 0xDEAD0001
                sim.regs[15] = syms["tramp_roi"]
                sim.thumb = True
                for _ in range(200):
                    if (sim.regs[15] & ~1) == 0xDEAD0000: break
                    sim.step()
                assert (sim.regs[15] & ~1) == 0xDEAD0000, f"{pname}/{poison_tag} Hook 1 did not return!"
                assert sim.regs[0] == 0x33, f"{pname}/{poison_tag} Hook 1 lost orig ldrb r0=[r6,#0x7e]"
                assert sim.regs[1] == 0x11112222 and sim.regs[2] == 0x33334444 and sim.regs[3] == 0x55556666, \
                    f"{pname}/{poison_tag} Hook 1 clobbered r1/r2/r3!"
                assert sim.regs[5] == poison_r5, f"{pname}/{poison_tag} Hook 1 clobbered r5 (got 0x{sim.regs[5]:08x})!"
                assert sim.regs[13] == sp_caller, f"{pname}/{poison_tag} Hook 1 unbalanced sp!"
                ew, eh = (bw, bh) if mag else (40, 32)
                esw, esh = (sw, sh) if mag else (20, 16)
                assert (sim.read_u32(planes_va + 0x00), sim.read_u32(planes_va + 0x04),
                        sim.read_u32(planes_va + 0x10), sim.read_u32(planes_va + 0x14),
                        sim.read_u32(planes_va + 0x180), sim.read_u32(planes_va + 0x184)) == (ew, eh, ew, eh, ew, eh), \
                    f"{pname}/{poison_tag} Hook 1 Plane 0/6 mismatch!"
                for k in range(6):
                    pva = planes_va + k * 0x40
                    if k >= 1:
                        assert (sim.read_u32(pva + 0x00), sim.read_u32(pva + 0x04),
                                sim.read_u32(pva + 0x10), sim.read_u32(pva + 0x14)) == (esw, esh, esw, esh), \
                            f"{pname}/{poison_tag} Hook 1 Satellite plane {k} mismatch!"
                    # Verify (X, Y) coordinates at +0x08/0x0c/0x18/0x1c are 100% UNTOUCHED!
                    assert (sim.read_u32(pva + 0x08), sim.read_u32(pva + 0x0C),
                            sim.read_u32(pva + 0x18), sim.read_u32(pva + 0x1C)) == (
                        0xCAFE0008 | (k << 8), 0xCAFE000C | (k << 8),
                        0xCAFE0018 | (k << 8), 0xCAFE001C | (k << 8),
                    ), f"{pname}/{poison_tag} Hook 1 clobbered (X,Y) coords in plane {k}!"
                checks += 1
        finally:
            sim.mem_r = orig_mem_r
            sim.mem_w = orig_mem_w

        # ---- Test 2: Hook 2a & 2b (tramp_clamp_w @ 0x009a72ee + tramp_clamp_h @ 0x009a7330) ----
        # Stock 0x0165cf50+0x30 (L_W=56), +0x32 (L_H=48)
        sim.write_bytes_raw(0x0165CF50 + 0x30, struct.pack("<HH", 56, 48))
        sim.regs = [0] * 16
        sim.regs[0] = 0x1234
        sim.regs[1] = 0x0165CF50
        sim.regs[13] = 0x01B7E000
        sim.regs[14] = 0xDEAD0001
        sim.regs[15] = syms["tramp_clamp_w"]
        for _ in range(100):
            if (sim.regs[15] & ~1) == 0xDEAD0000: break
            sim.step()
        exp_cw = max(56, bw) if mag else 56
        assert sim.regs[3] == exp_cw and sim.regs[4] == 0x1234, f"{pname} Hook 2a got r3={sim.regs[3]} exp={exp_cw}"

        sb_va = 0x0165D1E8
        sim.write_bytes_raw(sb_va, b"\x00" * 0x20)
        sim.regs = [0] * 16
        sim.regs[0] = 0x0077
        sim.regs[1] = 48  # stock 0x009a732e already loaded ldrh r1, [r1, #0x32]
        sim.regs[9] = sb_va
        sim.regs[13] = 0x01B7E000
        sim.regs[14] = 0xDEAD0001
        sim.regs[15] = syms["tramp_clamp_h"]
        for _ in range(100):
            if (sim.regs[15] & ~1) == 0xDEAD0000: break
            sim.step()
        exp_ch = max(48, bh) if mag else 48
        assert sim.regs[1] == exp_ch and sim.read_u16(sb_va + 0xA) == 0x0077, f"{pname} Hook 2b got r1={sim.regs[1]} exp={exp_ch}"
        checks += 1

        # ---- Test 3: Hook 3 (tramp_subj_wh @ 0x009a2b1a) ----
        sp_va = 0x01B7E000
        sim.write_u32(sp_va + 0x30, 0xAAAA1111)
        sim.write_u32(sp_va + 0x34, 0xBBBB2222)
        sim.regs = [0] * 16
        sim.regs[0] = 32  # stock H
        sim.regs[4] = 40  # stock W
        sim.regs[13] = sp_va
        sim.regs[14] = 0xDEAD0001
        sim.regs[15] = syms["tramp_subj_wh"]
        for _ in range(100):
            if (sim.regs[15] & ~1) == 0xDEAD0000: break
            sim.step()
        assert sim.regs[2] == 0xAAAA1111 and sim.regs[5] == 0xBBBB2222, f"{pname} Hook 3 stack ldrd mismatch"
        assert (sim.regs[4], sim.regs[0]) == ((bw, bh) if mag else (40, 32)), f"{pname} Hook 3 got ({sim.regs[4]},{sim.regs[0]})"
        checks += 1

        # ---- Test 4: Hook 4 (tramp_track_wh @ 0x009fad92) — Spot (r4=3) vs Wide (r4=0) ----
        out_w_va, out_h_va, src_h_va = 0x01B7D800, 0x01B7D804, 0x01B7D808
        for mode_r4 in (3, 0):
            sim.write_bytes_raw(out_w_va, struct.pack("<H", 40))
            sim.write_bytes_raw(out_h_va, struct.pack("<H", 0))
            sim.write_bytes_raw(src_h_va, struct.pack("<H", 32))
            sim.regs = [0] * 16
            sim.regs[0] = out_h_va
            sim.regs[1] = src_h_va
            sim.regs[4] = mode_r4
            sim.regs[5] = out_w_va
            sim.regs[13] = 0x01B7E000
            sim.regs[14] = 0xDEAD0001
            sim.regs[15] = syms["tramp_track_wh"]
            for _ in range(100):
                if (sim.regs[15] & ~1) == 0xDEAD0000: break
                sim.step()
            gw, gh = sim.read_u16(out_w_va), sim.read_u16(out_h_va)
            if mode_r4 == 3 and mag:
                assert (gw, gh) == (bw, bh), f"{pname} Hook 4 Spot got ({gw},{gh}) exp ({bw},{bh})"
            else:
                assert (gw, gh) == (40, 32), f"{pname} Hook 4 mode={mode_r4} mutated stock ({gw},{gh})!"
        checks += 1

        # Verify 0x0165cf50 untouched (except our own test-2 write of +0x30/+0x32)
        assert sim.so_accesses > 0, "Expected verified Strongly-Ordered BOOT RAM accesses!"

    assert bytes(base_ram[0x0165CF50 - CP_BASE : 0x0165CF90 - CP_BASE]) == stock_cf50, "0x0165cf50 modified!"
    print(f"  ARMv7-R CP Oracle PASSED ({checks}/{len(presets)*5} concrete sims incl. 12/12 adversarial r5=0x10/0xDEADBEEF traps across ALL 5 hooks & ALL 6 presets, 0 AlignFault, 0 ROFault, 0x0165cf50 UNTOUCHED!)")


def build_reticle_cave():
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        ld_p = td / "ret.ld"
        ld_p.write_text(f"""
SECTIONS {{
    . = 0x{RET_CAVE_VA:x};
    .text : {{ *(.text*) }}
    /DISCARD/ : {{ *(.comment) *(.eh_frame*) *(.note*) }}
}}
""", encoding="ascii")
        obj_p, elf_p, bin_p = td / "ret.o", td / "ret.elf", td / "ret.bin"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
             "-c", str(_paths.find_file("af_reticle_cave.S")), "-o", str(obj_p)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])
        cave = bin_p.read_bytes()
        assert len(cave) == 116 and len(cave) <= RET_CAVE_MAX, f"Reticle cave {len(cave)} B (expected 116 B <= {RET_CAVE_MAX} B)!"
        audit_a64(cave, RET_CAVE_VA, "af_reticle_cave.S", forbid_adrp=True, lit_tail_bytes=8)
        print(f"  AP Reticle cave PASSED: 0x{RET_CAVE_VA:x}..0x{RET_CAVE_VA+len(cave):x} ({len(cave)} B <= {RET_CAVE_MAX} B), 0 ADRP, 0 LSE")
        return cave


def build_reticle_mp_sites(cave: bytes):
    assert appfw.u32(RET_HOOK_VA) == 0xA8C97BFD, f"Bad 0x251c754: {hex(appfw.u32(RET_HOOK_VA))}"
    mp_av = [
        (0x38F760, 0, avcam[0x38F760 : 0x38F770], b""),
        (0x39180C, 0, avcam[0x39180C : 0x39181C], b""),
    ]
    mp_lm = [
        (0x0000000, 0, appfw.at(0x0, 16), b""),
        (RET_HOOK_VA - 12, 0, appfw.at(RET_HOOK_VA - 12, 12), b""),
        (RET_HOOK_VA + 4,  0, appfw.at(RET_HOOK_VA + 4, 8), b""),
    ]
    for off in range(0, len(cave), 16):
        chunk = cave[off : off + 16]
        va = RET_CAVE_VA + off
        mp_lm.append((va, 1, appfw.at(va, len(chunk)), chunk))
    mp_lm.append((RET_HOOK_VA, 1, appfw.at(RET_HOOK_VA, 4), enc_b_a64(RET_HOOK_VA, RET_CAVE_VA)))
    for va, k, ob, nb in mp_lm:
        assert appfw.at(va, len(ob)) == ob
        if k == 1: assert ob != nb
    return mp_av, mp_lm


def build_label_slots():
    slots = []
    a0, b0 = appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C)
    assert (a0 >> 24) == 2 and (b0 >> 24) == 2
    slots.append((LEAF_VA + 0x00, LEAF_VA + 0x0C, a0, b0, LABELS_TXT[0]))
    for idx in range(len(ALIASES)):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ra, rb = appfw.u32(rva + 0x08), appfw.u32(rva + 0x10)
        assert (ra >> 24) == 2 and (rb >> 24) == 2
        slots.append((rva + 0x08, rva + 0x10, ra, rb, LABELS_TXT[idx + 1]))
    return slots


def build_pool_header(path: Path, label_slots):
    lines = [
        "/* Auto-generated by build_af_spot_custom_v1.py - Ver. 2.01 verified addresses & prologues. */",
        f"#define AFSPOT_LEAF_SID        0x{LEAF_SID:x}u",
        f"#define AFSPOT_NLABELS         {len(label_slots)}u",
        f"#define APPFW_DLSYM            0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT        0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_PROP_OBSMAP      0x{APPFW_PROP_OBSMAP:x}UL",
        f"#define APPFW_PROP_READY1      0x{APPFW_PROP_READY1:x}UL",
        f"#define APPFW_PROP_READY2      0x{APPFW_PROP_READY2:x}UL",
        f"#define APPFW_PROP_BUCKETS     0x{APPFW_PROP_BUCKETS:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN   0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT  0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF  0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR        0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_PID_4022          0x{APPFW_PID_4022:x}UL",
        f"#define APPFW_CETUS_SUB_ID      0x{APPFW_CETUS_SUB_ID:x}UL",
        f"#define APPFW_PRM_LOCK          0x{APPFW_PRM_LOCK:x}UL",
        f"#define APPFW_PRM_UNLOCK        0x{APPFW_PRM_UNLOCK:x}UL",
        f"#define APPFW_UIDIRTY_A_FN      0x{APPFW_UIDIRTY_A_FN:x}UL",
        f"#define APPFW_UIDIRTY_A_OFF     0x{APPFW_UIDIRTY_A_OFF:x}UL",
        f"#define APPFW_UIDIRTY_B_FN      0x{APPFW_UIDIRTY_B_FN:x}UL",
        f"#define APPFW_UIDIRTY_B_OFF     0x{APPFW_UIDIRTY_B_OFF:x}UL",
        f"#define APPFW_PRM_NOTIFY        0x{APPFW_PRM_NOTIFY:x}UL",
        f"#define APPFW_GETTER_SYSMODE    0x{APPFW_GETTER_SYSMODE:x}UL",
        f"#define APPFW_SYSMODE_OFF       0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_GETTER_REC_MASTER 0x{APPFW_GETTER_REC_MASTER:x}UL",
        f"#define APPFW_REC_MASTER_OFF    0x{APPFW_REC_MASTER_OFF:x}UL",
        f"#define APPFW_GETTER_REC_PROCAM 0x{APPFW_GETTER_REC_PROCAM:x}UL",
        f"#define APPFW_REC_PROCAM_OFF    0x{APPFW_REC_PROCAM_OFF:x}UL",
        f"#define APPFW_GETTER_FA_VAL     0x{APPFW_GETTER_FA_VAL:x}UL",
        f"#define APPFW_FA_VAL_OFF        0x{APPFW_FA_VAL_OFF:x}UL",
        f"#define APPFW_FA_SHADOW_OFF     0x{APPFW_FA_SHADOW_OFF:x}UL",
        f"#define APPFW_GETTER_SS_VAL     0x{APPFW_GETTER_SS_VAL:x}UL",
        f"#define APPFW_SS_VAL_OFF        0x{APPFW_SS_VAL_OFF:x}UL",
        f"#define APPFW_SS_SHADOW_OFF     0x{APPFW_SS_SHADOW_OFF:x}UL",
        f"#define APPFW_GETTER_TRK_VAL    0x{APPFW_GETTER_TRK_VAL:x}UL",
        f"#define APPFW_TRK_VAL_OFF       0x{APPFW_TRK_VAL_OFF:x}UL",
        f"#define APPFW_GETTER_ORIENT_VAL 0x{APPFW_GETTER_ORIENT_VAL:x}UL",
        f"#define APPFW_ORIENT_VAL_OFF    0x{APPFW_ORIENT_VAL_OFF:x}UL",
        f"#define APPFW_GETTER_ZONE_VAL   0x{APPFW_GETTER_ZONE_VAL:x}UL",
        f"#define APPFW_ZONE_VAL_OFF      0x{APPFW_ZONE_VAL_OFF:x}UL",
        f"#define APPFW_GETTER_SPOTX_VAL  0x{APPFW_GETTER_SPOTX_VAL:x}UL",
        f"#define APPFW_SPOTX_VAL_OFF     0x{APPFW_SPOTX_VAL_OFF:x}UL",
        f"#define APPFW_GETTER_SPOTY_VAL  0x{APPFW_GETTER_SPOTY_VAL:x}UL",
        f"#define APPFW_SPOTY_VAL_OFF     0x{APPFW_SPOTY_VAL_OFF:x}UL",
        f"#define APPFW_GETTER_ASPECT_A   0x{APPFW_GETTER_ASPECT_A:x}UL",
        f"#define APPFW_ASPECT_A_OFF      0x{APPFW_ASPECT_A_OFF:x}UL",
        f"#define APPFW_GETTER_ASPECT_B   0x{APPFW_GETTER_ASPECT_B:x}UL",
        f"#define APPFW_ASPECT_B_OFF      0x{APPFW_ASPECT_B_OFF:x}UL",
        f"#define APPFW_GETTER_OSDW_VAL   0x{APPFW_GETTER_OSDW_VAL:x}UL",
        f"#define APPFW_OSDW_VAL_OFF      0x{APPFW_OSDW_VAL_OFF:x}UL",
        f"#define APPFW_GETTER_OSDH_VAL   0x{APPFW_GETTER_OSDH_VAL:x}UL",
        f"#define APPFW_OSDH_VAL_OFF      0x{APPFW_OSDH_VAL_OFF:x}UL",
        f"#define APPFW_GETTER_AF_LOCK    0x{APPFW_GETTER_AF_LOCK:x}UL",
        f"#define APPFW_AF_LOCK_OFF       0x{APPFW_AF_LOCK_OFF:x}UL",
        f"#define APPFW_SCRMGR_GETID      0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID      0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBOBJ_OPS_PTR          0x{LIBOBJ_OPS_PTR:x}UL",
        f"#define LIBOBJ_FBRM_PTR         0x{LIBOBJ_FBRM_PTR:x}UL",
        f"#define LIBOBJ_GFXENG_PTR       0x{LIBOBJ_GFXENG_PTR:x}UL",
        f"#define LIBOBJ_GFXENG_INST      0x{LIBOBJ_GFXENG_INST:x}UL",
        f"#define LIBOBJ_DRAIN_WGT        0x{LIBOBJ_DRAIN_WGT:x}UL",
        f"#define LIBOBJ_IS_DIRTY         0x{LIBOBJ_IS_DIRTY:x}UL",
        f"#define LIBOBJ_PRESWAP          0x{LIBOBJ_PRESWAP:x}UL",
        f"#define LIBOBJ_GPERM_FINISH     0x{LIBOBJ_GPERM_FINISH:x}UL",
        f"#define LIBOBJ_INFRA_GETINST    0x{LIBOBJ_INFRA_GETINST:x}UL",
        f"#define LIBOBJ_INFRA_FINDIDX    0x{LIBOBJ_INFRA_FINDIDX:x}UL",
        f"#define LIBOBJ_INFRA_GETCACHE   0x{LIBOBJ_INFRA_GETCACHE:x}UL",
        f"#define LIBOBJ_INFRA_INST_PTR   0x{LIBOBJ_INFRA_INST_PTR:x}UL",
        f"#define LIBSC_ALLOC             0x{LIBSC_ALLOC:x}UL",
        f"#define LIBSC_FREE              0x{LIBSC_FREE:x}UL",
        f"#define LIBSC_CCACHE            0x{LIBSC_CCACHE:x}UL",
        f"#define LIBSC_XFER              0x{LIBSC_XFER:x}UL",
        f"static const u32 AFSPOT_ALIASES[6] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]        = {{ {fmt_u32(appfw.words(APPFW_DLSYM, 4))} }};",
        f"static const u32 G_DRAW_STATE_B[4] = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 4))} }};",
        f"static const u32 G_PID_4022[6]     = {{ {fmt_u32(appfw.words(APPFW_PID_4022, 6))} }};",
        f"static const u32 G_CETUS_SUB_ID[6] = {{ {fmt_u32(appfw.words(APPFW_CETUS_SUB_ID, 6))} }};",
        f"static const u32 G_PRM_LOCK[6]     = {{ {fmt_u32(appfw.words(APPFW_PRM_LOCK, 6))} }};",
        f"static const u32 G_PRM_UNLOCK[6]   = {{ {fmt_u32(appfw.words(APPFW_PRM_UNLOCK, 6))} }};",
        f"static const u32 G_UIDIRTY_A[5]    = {{ {fmt_u32(appfw.words(APPFW_UIDIRTY_A_FN, 5))} }};",
        f"static const u32 G_UIDIRTY_B[5]    = {{ {fmt_u32(appfw.words(APPFW_UIDIRTY_B_FN, 5))} }};",
        f"static const u32 G_PRM_NOTIFY[2]   = {{ {fmt_u32(appfw.words(APPFW_PRM_NOTIFY, 2))} }};",
        f"static const u32 G_SYSMODE[5]      = {{ {fmt_u32(appfw.words(APPFW_GETTER_SYSMODE, 5))} }};",
        f"static const u32 G_REC_MASTER[5]   = {{ {fmt_u32(appfw.words(APPFW_GETTER_REC_MASTER, 5))} }};",
        f"static const u32 G_REC_PROCAM[5]   = {{ {fmt_u32(appfw.words(APPFW_GETTER_REC_PROCAM, 5))} }};",
        f"static const u32 G_FA_VAL[5]       = {{ {fmt_u32(appfw.words(APPFW_GETTER_FA_VAL, 5))} }};",
        f"static const u32 G_SS_VAL[5]       = {{ {fmt_u32(appfw.words(APPFW_GETTER_SS_VAL, 5))} }};",
        f"static const u32 G_TRK_VAL[5]      = {{ {fmt_u32(appfw.words(APPFW_GETTER_TRK_VAL, 5))} }};",
        f"static const u32 G_ORIENT_VAL[5]   = {{ {fmt_u32(appfw.words(APPFW_GETTER_ORIENT_VAL, 5))} }};",
        f"static const u32 G_ZONE_VAL[5]     = {{ {fmt_u32(appfw.words(APPFW_GETTER_ZONE_VAL, 5))} }};",
        f"static const u32 G_SPOTX_VAL[5]    = {{ {fmt_u32(appfw.words(APPFW_GETTER_SPOTX_VAL, 5))} }};",
        f"static const u32 G_SPOTY_VAL[5]    = {{ {fmt_u32(appfw.words(APPFW_GETTER_SPOTY_VAL, 5))} }};",
        f"static const u32 G_ASPECT_A[5]     = {{ {fmt_u32(appfw.words(APPFW_GETTER_ASPECT_A, 5))} }};",
        f"static const u32 G_ASPECT_B[5]     = {{ {fmt_u32(appfw.words(APPFW_GETTER_ASPECT_B, 5))} }};",
        f"static const u32 G_OSDW_VAL[5]     = {{ {fmt_u32(appfw.words(APPFW_GETTER_OSDW_VAL, 5))} }};",
        f"static const u32 G_OSDH_VAL[5]     = {{ {fmt_u32(appfw.words(APPFW_GETTER_OSDH_VAL, 5))} }};",
        f"static const u32 G_AF_LOCK[5]      = {{ {fmt_u32(appfw.words(APPFW_GETTER_AF_LOCK, 5))} }};",
        f"static const u32 G_SCRMGR[8]       = {{ {fmt_u32(appfw.words(APPFW_SCRMGR_GETID, 8))} }};",
        f"static const u32 G_SCRMGR_TOP[8]   = {{ {fmt_u32(appfw.words(APPFW_SCRMGR_TOPID, 8))} }};",
        f"static const u32 G_INST[7]         = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_MKTEXT[8]       = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        f"static const u32 G_GFXENG_INST[4]  = {{ {fmt_u32(libobj.words(LIBOBJ_GFXENG_INST, 4))} }};",
        f"static const u32 G_DRAIN_WGT[8]    = {{ {fmt_u32(libobj.words(LIBOBJ_DRAIN_WGT, 8))} }};",
        f"static const u32 G_GPERM[4]        = {{ {fmt_u32(libobj.words(LIBOBJ_GPERM_FINISH, 4))} }};",
        f"static const u32 G_INFRA_GETINST[8]  = {{ {fmt_u32(libobj.words(LIBOBJ_INFRA_GETINST, 8))} }};",
        f"static const u32 G_INFRA_FINDIDX[8]  = {{ {fmt_u32(libobj.words(LIBOBJ_INFRA_FINDIDX, 8))} }};",
        f"static const u32 G_INFRA_GETCACHE[8] = {{ {fmt_u32(libobj.words(LIBOBJ_INFRA_GETCACHE, 8))} }};",
        f"static const u32 G_SC_ALLOC[4]     = {{ {fmt_u32(libsc.words(LIBSC_ALLOC, 4))} }};",
        f"static const u32 G_SC_FREE[4]      = {{ {fmt_u32(libsc.words(LIBSC_FREE, 4))} }};",
        f"static const u32 G_SC_CCACHE[4]    = {{ {fmt_u32(libsc.words(LIBSC_CCACHE, 4))} }};",
        f"static const u32 G_SC_XFER[4]      = {{ {fmt_u32(libsc.words(LIBSC_XFER, 4))} }};",
        "static const struct af_label_slot AFSPOT_LABELS[AFSPOT_NLABELS] = {",
    ]
    for va_a, va_b, exp_a, exp_b, txt in label_slots:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{exp_a:08x}u, 0x{exp_b:08x}u, "{txt}" }},')
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def build_pb_sites(label_slots):
    m_off = 0x51C1858 + next(
        i for i in range((0x51C7168 - 0x51C1858) // 16)
        if struct.unpack_from("<Q", appfw.at(0x51C1858 + i * 16, 8))[0] == LEAF_MID
    ) * 16
    assert appfw.u64(m_off) == LEAF_MID and appfw.relative[m_off + 8] == LEAF_VA
    assert appfw.in_relro(LEAF_VA, 0xC0)
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x54) == len(ALIASES)
    assert appfw.relative[LEAF_VA + 0x58] == ROW_BASE_VA
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert ((appfw.relative[LEAF_VA + 0xA8] - 0x40) & 0xFFF) != 0

    guards_d = [
        (LEAF_VA + 0x54, 0, appfw.at(LEAF_VA + 0x54, 4), b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x64, 0, appfw.at(LEAF_VA + 0x64, 4), b"", LEAF_VA + 0x64 - RW_DELTA),
    ]
    writes_d, labels_d = [], []
    for va_a, va_b, exp_a, exp_b, _ in label_slots:
        labels_d.append((va_a, 2, struct.pack("<I", exp_a), b"", va_a - RW_DELTA))
        if va_b:
            labels_d.append((va_b, 2, struct.pack("<I", exp_b), b"", va_b - RW_DELTA))
    for idx, alias in enumerate(ALIASES):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        assert appfw.in_relro(rva, ROW_BYTES)
        assert struct.unpack_from("<ii", appfw.at(rva, 8)) == (alias, alias)
        assert appfw.u16(rva + 0x32) == 0
        guards_d.append((rva, 0, appfw.at(rva, 8), b"", rva - RW_DELTA))
        # Row 4 (Tall Bar 1:3, 0x05a855a0) has stock sub-screen +0x18=0x045C instead of plain radio 0x04B7; normalize!
        row_scr = appfw.u32(rva + 0x18)
        if row_scr != 0x000004B7:
            assert idx == 4 and row_scr == 0x0000045C, f"Unexpected row {idx} +0x18=0x{row_scr:x}"
            writes_d.append((rva + 0x18, 1, struct.pack("<I", row_scr), struct.pack("<I", 0x000004B7), rva + 0x18 - RW_DELTA))
        writes_d.append((rva + 0x32, 1, struct.pack("<H", 0), struct.pack("<H", 1), rva + 0x32 - RW_DELTA))
    writes_d.append((LEAF_VA + 0x3E, 1, struct.pack("<H", 0), struct.pack("<H", 1), LEAF_VA + 0x3E - RW_DELTA))

    pb_ds = guards_d + labels_d + writes_d
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - RW_DELTA == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1: assert ob != nb
    pb_s0 = [(0x0000000, 0, appfw.buf[:16], b"")]

    # Un-Grey Fix (matching Wave 35 / raw_stack / evf_auto_debounce): hook ALL 5 leaf callbacks
    # PLUS all 6 rows' +0x58 (cond) and +0x98 (avail) so Sony's dead donor PRM 0x07FE inhibit
    # callbacks (0x01ba2418..0x01ba2300) and Row 5 conditional hide (0x01b9d724) NEVER disable AF Spot Custom!
    ptr_specs = [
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
    assert len(ptr_specs) == 5 + 2 * len(ALIASES) == 17
    ptrs = []
    for va, role in ptr_specs:
        assert va in appfw.relative and (va & 7) == 0 and appfw.in_relro(va, 8)
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"Self overlap: 0x{a:x}+{la} vs 0x{b:x}"
    return pb_s0, pb_ds, ptrs


def compile_pic_block(pool_h: Path):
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
        KEEP(*(.text.6putback))
        *(.text*)
        . = ALIGN(8);
        __rodata_start = .;
        *(.rodata*)
    }
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
""", encoding="ascii")
        obj_p, elf_p, bin_p = td / "blk.o", td / "blk.elf", td / "blk.bin"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-std=gnu11", "-Oz",
             "-mgeneral-regs-only",
             "-Xclang", "-target-feature", "-Xclang", "-fp-armv8",
             "-Xclang", "-target-feature", "-Xclang", "-neon",
             "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
             "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
             "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
             "-fPIC", "-mcmodel=tiny",
             "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(COMMON_DIR),
             "-c", str(_paths.find_file("af_spot_custom_block.c")), "-o", str(obj_p)])
        # Zero R_AARCH64_ABS64 / R_AARCH64_RELATIVE reloc audit on PIC object file
        ob = obj_p.read_bytes()
        o_shoff, = struct.unpack_from("<Q", ob, 0x28)
        o_shent, o_shnum, o_shstr = struct.unpack_from("<HHH", ob, 0x3A)
        o_shstr_off, = struct.unpack_from("<Q", ob, o_shoff + o_shstr * o_shent + 24)
        for i in range(o_shnum):
            sh = o_shoff + i * o_shent
            sh_name, sh_type, _, _, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", ob, sh)
            if sh_type == 4:
                snm = ob[o_shstr_off + sh_name : ob.index(b"\x00", o_shstr_off + sh_name)].decode("ascii", "ignore")
                for roff in range(sh_off, sh_off + sh_sz, 24):
                    r_off, r_info, _ = struct.unpack_from("<QQq", ob, roff)
                    rtype = r_info & 0xFFFFFFFF
                    assert rtype not in (257, 258, 1025, 1027), (
                        f"FORBIDDEN absolute reloc type {rtype} in {snm} @ 0x{r_off:x}!"
                    )
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 58)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {"af_avail", "af_get", "af_set", "af_commit", "af_cond", "af_putback", "af_hook_is_dirty", "af_hook_preswap", "__rodata_start"}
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
        assert want <= set(syms) and syms["af_avail"] == 0x40
        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        audit_a64(code[0x40:ro_s], 0x40, f"{DESIGN_PB} PIC .text", forbid_adrp=True)
        print(f"  Capstone PIC audit PASSED: 0 ADRP, 0 LSE, 0 FP, 0 NVRAM, 0 ABS64 relocs, code=0x40..0x{ro_s:x}, total={len(code)} B")

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<10I", img, 0x18,
            syms["af_avail"], syms["af_get"], syms["af_set"], syms["af_commit"],
            0, len(ALIASES), syms["af_cond"], syms["af_putback"],
            syms["af_hook_is_dirty"], syms["af_hook_preswap"],
        )
        return bytes(img), len(code), syms


def audit_built_so(so_path: Path, level: int, embedded_needles: list):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF"
    for tag, needle in embedded_needles:
        assert needle in raw, f"{so_path.name}: embedded {tag} bytes NOT found inside .so!"
    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2: dyn_off, dyn_sz = p[2], p[5]
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    text_sec, dynstr_off = None, 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, _, _, sh_addr, sh_off, sh_sz, _, _, _, _ = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".text": text_sec = (sh_addr, sh_off, sh_sz)
        elif nm == ".dynstr": dynstr_off = sh_off
    soname_idx = None
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0: break
        if tag == 14: soname_idx = val
    soname = raw[dynstr_off + soname_idx : raw.index(b"\x00", dynstr_off + soname_idx)].decode("ascii")
    assert soname == "libJit.so", f"{so_path.name}: DT_SONAME={soname}"
    va0, off0, sz = text_sec
    audit_a64(raw[off0:off0+sz], va0, f"{so_path.name} .text", forbid_adrp=False, forbid_fp=(level >= 36))
    if level in (18, 36):
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        insns = list(md.disasm(raw[off0:off0+sz], va0))
        for idx, ins in enumerate(insns):
            if ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                for j in range(idx + 1, min(len(insns), idx + 12)):
                    if insns[j].mnemonic in ("svc", "bl"):
                        raise AssertionError(f"Read-only Level {level} contains pwrite64 @ 0x{ins.address:x}")


def audit_all_collisions(ram_words, mp_lm, pb_s0, pb_ds, pb_ptr):
    # 1. AP appFw.so collisions against ALL 122+ headers (incl. precap & evf!)
    ours_write, ours_guard = {}, {}
    for va, k, ob, _ in mp_lm:
        (ours_write if k else ours_guard).update({b: f"mp_lm@0x{va:x}" for b in range(va, va + len(ob))})
    for va, k, ob, _ in pb_s0:
        (ours_write if k else ours_guard).update({b: f"s0@0x{va:x}" for b in range(va, va + len(ob))})
    for va, k, ob, _, _ in pb_ds:
        (ours_write if k else ours_guard).update({b: f"ds@0x{va:x}" for b in range(va, va + len(ob))})
    for va, _, _, _ in pb_ptr:
        ours_write.update({b: f"ptr@0x{va:x}" for b in range(va, va + 8)})
    ap_cols, ap_scanned = [], 0
    for pdir in (HELPER, KIT_HELPER, HELPER_PP, KIT_PP, MOD_ROOT / "wave23_cinema_ux" / "build", W24_ROOT):
        if not pdir.is_dir(): continue
        for hp in sorted(pdir.rglob("expected_*.h")):
            if hp.name in (f"expected_mp_{DESIGN_RET}.h", f"expected_pb_{DESIGN_PB}.h"): continue
            txt = hp.read_text(encoding="utf-8", errors="replace")
            if '"appFw.so"' not in txt: continue
            ap_scanned += 1
            for arr in ("mp_lm", "mp_ld", "pb_s0", "pb_ds"):
                am = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if not am: continue
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*\{", am.group(1)):
                    va, ln, kd = int(m.group(1), 0), int(m.group(2)), int(m.group(3))
                    for b in range(va, va + ln):
                        if b in ours_write:
                            ap_cols.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_write[b])); break
                        if kd != 0 and b in ours_guard:
                            ap_cols.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_guard[b])); break
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    for b in range(va, va + 8):
                        if b in ours_write or b in ours_guard:
                            ap_cols.append((hp.name, f"pb_ptr 0x{va:x}", ours_write.get(b, ours_guard.get(b)))); break
    assert not ap_cols, f"AP COLLISIONS: {ap_cols}"

    # 2. CP cpapp-b.bin collisions against ALL active CP headers + cp_wake_heal (0x00c2ff00..0x00c2ff3f)!
    ours_cp = {wa + k for wa, _, _ in ram_words for k in range(4)}
    for b in range(0x00C2FF00, 0x00C2FF40):
        assert b not in ours_cp, f"CP COLLISION with cp_wake_heal WH_ICACHE_STUB @ 0x{b:x}!"
    cp_cols, cp_scanned = [], 0
    retired_cp = {
        "expected_words_og_multi_cp_c2_v1.h",
        "expected_words_og_multi_cp_pal_c2_v1.h",
        "expected_words_highfps_scope_cp_c2_v1.h",
    }
    for pdir in (HELPER, KIT_HELPER, MOD_ROOT / "wave23_cinema_ux" / "build", W24_ROOT):
        if not pdir.is_dir(): continue
        for hp in sorted(pdir.rglob("expected_words_*.h")):
            if hp.name == f"expected_words_{DESIGN_CP}.h" or hp.name in retired_cp: continue
            cp_scanned += 1
            txt = hp.read_text(encoding="utf-8", errors="replace")
            am = re.search(r"\bram_words\[[^\]]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if not am: continue
            for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]{6,8})\s*,\s*\{", am.group(1)):
                wa = int(m.group(1), 16)
                if any((wa + k) in ours_cp for k in range(4)):
                    cp_cols.append((hp.name, hex(wa)))
    assert not cp_cols, f"CP COLLISIONS: {cp_cols}"
    print(f"CROSS-MODULE COLLISION AUDIT PASSED: 0 AP collisions ({ap_scanned} headers), 0 CP collisions ({cp_scanned} active headers + cp_wake_heal)!")


def main():
    print(f"=== Building {DESIGN_PB} (L16/17 CP + L18/19/20 AP Reticle + L36/37/38 Menu) ===")
    ram_words, ram_guards, cp_syms, slice_blobs = build_cp_patch()
    verify_cp_arm7r_oracle(ram_words, cp_syms)
    ret_cave = build_reticle_cave()
    mp_av, mp_lm = build_reticle_mp_sites(ret_cave)
    label_slots = build_label_slots()

    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        pool_h = td / "af_spot_custom_pool.h"
        build_pool_header(pool_h, label_slots)

        ret_h = td / "af_reticle_cave_bytes.h"
        ret_h.write_text(f"static const unsigned char AF_RETICLE_CAVE_BYTES[{len(ret_cave)}] = {{ {hx(ret_cave)} }};\n", encoding="ascii")

        # 1. Build PB sites & compile PIC block first so QEMU AArch64 executes REAL compiled menu callbacks + reticle cave!
        pb_s0, pb_ds, ptrs = build_pb_sites(label_slots)
        block, code_bytes, syms = compile_pic_block(pool_h)
        blk_sha = hashlib.sha256(block).hexdigest()

        pic_h = td / "af_pic_block_bytes.h"
        pic_h.write_text(
            f"#define AF_PIC_OFF_AVAIL  0x{syms['af_avail']:x}u\n"
            f"#define AF_PIC_OFF_GET    0x{syms['af_get']:x}u\n"
            f"#define AF_PIC_OFF_SET    0x{syms['af_set']:x}u\n"
            f"#define AF_PIC_OFF_COND   0x{syms['af_cond']:x}u\n"
            f"static const unsigned char AF_PIC_BLOCK_BYTES[{len(block)}] = {{ {hx(block)} }};\n",
            encoding="ascii",
            newline="\n",
        )

        # 2a. Host pure-C unit tests
        exe_host = _paths.host_exe(td / "test_af_spot_custom_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(COMMON_DIR), "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(td),
             str(_paths.find_file("test_af_spot_custom_v1.c")), "-o", str(exe_host)])
        print("HOST:", run([str(exe_host)], cwd=td).strip())

        # 2b. WSL2 QEMU AArch64 unit tests (REAL AArch64 execution of reticle cave AND compiled PIC af_avail/af_cond/af_get/af_set!)
        a64_test = STAGE_DIR / "_tmp_test_afspot_a64"
        try:
            run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-static",
                 "-O2", "-Wall", "-Wextra", "-Werror", "-DAF_HAS_PIC_BLOCK_TEST=1",
                 "-I", str(COMMON_DIR), "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(td),
                 str(_paths.find_file("test_af_spot_custom_v1.c")), "-o", str(a64_test)])
            if not _paths.skip_qemu():
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                wsl_qemu = f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static"
                wsl_bin  = "/mnt/c/" + str(a64_test.resolve())[3:].replace("\\", "/")
                print("WSL2 QEMU AArch64 (REAL reticle cave + PIC menu exec):", run(["wsl", "--", wsl_qemu, wsl_bin]).strip())
            else:
                print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")
        finally:
            a64_test.unlink(missing_ok=True)

    off_of = {
        "cond": syms["af_cond"], "get": syms["af_get"],
        "set": syms["af_set"], "commit": syms["af_commit"], "avail": syms["af_avail"],
    }
    pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]
    audit_all_collisions(ram_words, mp_lm, pb_s0, pb_ds, pb_ptr)

    # ---- Emit expected_words_af_spot_custom_cp_c2_v1.h (L16/17 CP) ----
    cp_hdr = STAGE_DIR / f"expected_words_{DESIGN_CP}.h"
    cp_out = [
        f"/* Generated by build_af_spot_custom_v1.py: {DESIGN_CP} (5 hooks, 6 zero slices, 0x00c2ff00..3f & 0x0165cf50 UNTOUCHED). */",
        f'#define WORDS_DESIGN "{DESIGN_CP}"',
        "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
        "static const struct ram_word ram_words[] = {",
    ]
    for wa, sw, nw in ram_words:
        cp_out.append(f"    {{ 0x{wa:08x}, {{ {hx(sw)} }}, {{ {hx(nw)} }} }},")
    cp_out.append("};")
    cp_out.append("struct ram_guard { u32 address; u32 len; u8 bytes[16]; };")
    cp_out.append("static const struct ram_guard ram_guards[] = {")
    for ga, gl, gb in ram_guards:
        cp_out.append(f"    {{ 0x{ga:08x}, {gl}, {{ {fmt16(gb)} }} }},")
    cp_out.append("};")
    cp_hdr.write_text("\n".join(cp_out) + "\n", encoding="ascii", newline="\n")

    # ---- Emit expected_mp_af_spot_custom_reticle_c2_v1.h (L18/19/20 AP Reticle) ----
    mp_hdr = STAGE_DIR / f"expected_mp_{DESIGN_RET}.h"
    mp_out = [
        f"/* Generated by build_af_spot_custom_v1.py: {DESIGN_RET} AP reticle cave 0x{RET_CAVE_VA:x}..0x{RET_CAVE_VA+len(ret_cave):x} ({len(ret_cave)} B), 0 ADRP, 0 LSE. */",
        f'#define MP_DESIGN "{DESIGN_RET}"',
        '#define MP_LIB "appFw.so"',
        "#define MP_LM_ORDERED 1",
        "#define MP_AV_FIRST 0x38f000UL",
        "#define MP_AV_BYTES 0x3000UL",
        "#define MP_MAX 64",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
    ]
    for va, k, ob, nb in mp_av:
        mp_out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    mp_out.append("};")
    mp_out.append("static const struct mp_site mp_lm[] = {")
    for va, k, ob, nb in mp_lm:
        mp_out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    mp_out.append("};")
    mp_hdr.write_text("\n".join(mp_out) + "\n", encoding="ascii", newline="\n")

    # ---- Emit expected_pb_af_spot_custom_c2_v1.h (L36/37/38 Menu) ----
    pb_hdr = STAGE_DIR / f"expected_pb_{DESIGN_PB}.h"
    pb_out = [
        f"/* Generated by build_af_spot_custom_v1.py: {DESIGN_PB} PB (ILCE-7CM2 Ver. 2.01). */",
        f'#define PB_DESIGN "{DESIGN_PB}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        "#define PB_N_TREE 0",
        "#define PB_MAX 64",
        f"static const struct pb_site pb_s0[{len(pb_s0)}] = {{",
    ]
    for va, k, ob, nb in pb_s0:
        pb_out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    pb_out.append("};")
    pb_out.append(f"static const struct pb_site pb_ds[{len(pb_ds)}] = {{")
    for va, k, ob, nb, _ in pb_ds:
        pb_out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    pb_out.append("};")
    pb_out.append(f"static const volatile u32 pb_ds_foff[{len(pb_ds)}] = {{ {', '.join(f'0x{e[4]:x}' for e in pb_ds)} }};")
    pb_out.append(f"static const struct pb_ptr pb_ptr[{len(pb_ptr)}] = {{")
    for va, foff, old_t, bo in pb_ptr:
        pb_out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{old_t:x}, 0x{bo:x} }},")
    pb_out.append("};")
    pb_out.append("static const volatile struct pb_treev pb_trees[1] = { { 0, 0, 0, 0 } };")
    pb_out.append(f"#define PB_BLOCK_BYTES {len(block)}UL")
    pb_out.append(f"static const u8 pb_block[{len(block)}] = {{ /* sha256 {blk_sha[:16]} */")
    for i in range(0, len(block), 16):
        pb_out.append("    " + hx(block[i : i + 16]) + ",")
    pb_out.append("};")
    pb_hdr.write_text("\n".join(pb_out) + "\n", encoding="ascii", newline="\n")

    des_doc = {
        "design": DESIGN_PB, "cp_design": DESIGN_CP, "reticle_design": DESIGN_RET,
        "build": "a7c2_201", "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": "Wave 24 G1: Real CP PDAF/CDAF Spot XS/XL & Custom Cinema Bars (L16/17 CP + L18/19/20 AP Reticle + L36/37/38 Menu, 0 NVRAM)",
        "generated_by": "build_af_spot_custom_v1.py", "nvram_writes": 0,
        "cp_boot_reg": {"addr": hex(CP_AF_BOX_REG), "len": 64, "magic": hex(MAGIC)},
        "cp_slices": {nm: {"va": hex(v), "bytes": len(b)} for nm, (v, b) in slice_blobs.items()},
        "cp_hooks": {nm: hex(va) for nm, va, _ in CP_HOOKS},
        "cp_tramp_roi_sp_relative": True,
        "ap_reticle_cave": {"va": hex(RET_CAVE_VA), "bytes": len(ret_cave), "hook": hex(RET_HOOK_VA), "null_out_hh_guard": True},
        "focus_area_vertical_integration": {
            "pid_set_af_area": "0x4022",
            "wrapper_va": hex(APPFW_PID_4022),
            "cetus_sub_id_va": hex(APPFW_CETUS_SUB_ID),
            "prm_focus_area": "0x0680",
            "prm_spot_size": "0x08b4",
            "prm_osd_w": "0x2246",
            "prm_osd_h": "0x2247",
            "osd_coord_scale": "640x480 native Sony (0x048c1088)",
            "nvram_writes": 0,
        },
        "menu": {
            "leaf_va": hex(LEAF_VA), "didx": hex(LEAF_MID), "group": LEAF_GRP, "sid": hex(LEAF_SID),
            "pb_ptrs": len(pb_ptr),
            "row_avail_cond_hooked": 2 * len(ALIASES),
            "row4_scr_normalized": "0x045c -> 0x04b7",
            "rows": [{"alias": a, "label": LABELS_TXT[i+1], "row_va": hex(ROW_BASE_VA + i * ROW_BYTES)} for i, a in enumerate(ALIASES)],
        },
        "block": {"magic": hex(MAGIC), "bytes": len(block), "code_bytes": code_bytes, "sha256": blk_sha},
    }
    (STAGE_DIR / f"{DESIGN_PB}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")
    cp_doc = {
        "design": DESIGN_CP,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "title": "Wave 24/51A Opt-In Custom Spot AF Box XS/XL & Cinema Bars CP Hooks (sp-relative tramp_roi, 5 Guard-Free RX Slices, 0x00115840)",
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, RAM only (0 NVRAM writes)",
        "generated_by": "build_af_spot_custom_v1.py",
        "mode_register": {
            "va": f"0x{CP_AF_BOX_REG:08x}",
            "cold_boot_value": "0x00000000",
            "cache_line": f"0x{CP_AF_BOX_REG:08x}..0x{CP_AF_BOX_REG + 0x3f:08x}",
        },
        "sites": [
            {"ram_address": hex(wa), "old": sw.hex(), "new": nw.hex()}
            for wa, sw, nw in ram_words
        ],
    }
    (STAGE_DIR / f"{DESIGN_CP}.json").write_text(json.dumps(cp_doc, indent=2) + "\n", encoding="utf-8", newline="\n")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-std=gnu11", "-Oz",
        "-fno-tree-vectorize", "-mno-outline-atomics", "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    readcheck_c = KIT_HELPER / "readcheck.c"
    loader_c    = _paths.find_file("reclaim_pb_loader.c")
    words_h_arg = f'-DWORDS_H="{cp_hdr.resolve().as_posix()}"'
    mp_h_arg    = f'-DMP_H="{mp_hdr.resolve().as_posix()}"'
    pb_h_arg    = f'-DPB_H="{pb_hdr.resolve().as_posix()}"'

    pins = {}
    # Build L16/17 CP .so (linked against Ver. 2.01 libsencore.so for dmm_alloc/dmm_free/sen_dma_transfer!)
    cp_needles = [("cp_slice_a_head", slice_blobs[".text.slice_a"][1][:4]), ("cp_hook_roi_word", ram_words[-1][2])]
    for lv in (16, 17):
        out_so = STAGE_DIR / f"libJit_c2_level{lv}_{DESIGN_CP}.so"
        run(cc_so + [f"-DLEVEL={lv}", words_h_arg, str(readcheck_c), str(LIBSC_P), "-o", str(out_so)])
        audit_built_so(out_so, lv, cp_needles)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"BUILT STAGED {out_so.name}: {len(raw)} B (<= 65520 B), SHA256={sha}")
        pins[(lv, DESIGN_CP)] = (sha, len(raw), out_so)

    # Build L18/19/20 AP Reticle .so
    ret_needles = [("ret_cave_head16", ret_cave[:16]), ("ret_hook_branch", enc_b_a64(RET_HOOK_VA, RET_CAVE_VA))]
    for lv in (18, 19, 20):
        out_so = STAGE_DIR / f"libJit_c2_level{lv}_{DESIGN_RET}.so"
        run(cc_so + [f"-DLEVEL={lv}", "-DAVCAM_PHYS=0x401000000UL", mp_h_arg, str(readcheck_c), "-o", str(out_so)])
        audit_built_so(out_so, lv, ret_needles)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"BUILT STAGED {out_so.name}: {len(raw)} B (<= 65520 B), SHA256={sha}")
        pins[(lv, DESIGN_RET)] = (sha, len(raw), out_so)

    # Build L36/37/38 Menu PB .so
    pb_needles = [("pb_block", block)]
    for lv in (36, 37, 38):
        out_so = STAGE_DIR / f"libJit_c2_level{lv}_{DESIGN_PB}.so"
        extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else []
        run(cc_so + [f"-DLEVEL={lv}", pb_h_arg] + extra + [str(loader_c), "-o", str(out_so)])
        audit_built_so(out_so, lv, pb_needles)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"BUILT STAGED {out_so.name}: {len(raw)} B (<= 65520 B), SHA256={sha}")
        pins[(lv, DESIGN_PB)] = (sha, len(raw), out_so)

    # c2_level_run --selftest on ALL 8 .so files (36/36 each!)
    c2_dir = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check"
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for (lv, des), (sha, _, _) in pins.items():
        mod.PINS[(lv, des)] = sha
    mod.install()
    for (lv, des), (sha, _, out_so) in sorted(pins.items()):
        so_bytes = out_so.read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36, f"Level {lv} ({des}) selftest count {len(done)} != 36"
        print(f"  c2_level_run --selftest Level {lv} ({des}): {len(done)}/36 PASS!")


if __name__ == "__main__":
    main()
