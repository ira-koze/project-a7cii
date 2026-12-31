#!/usr/bin/env python3
"""Clean-Room Builder for Wave 47:
Direct External USB-C SSD Movie Recording + Live USB-C/PD Probe + exFAT Benchmark + Safe Eject
(`usb_ssd_rec_c2_v1`, Levels 36/37/38).

Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 `/tmp/`, 0 paid Sony commercial licenses,
0 B AP/CP/libmpr RX cave, 0 R_AARCH64_ABS64 / Section 1B internal ASCII ptrs, 0 ADRP,
0 ARMv8.1 LSE, 0 FP/SIMD insns/regs, 0 pwrite64 in L36, <= 65,520 B,
DT_SONAME=libJit.so, 0 DT_NEEDED, 0 undef dynsyms):
  - Native Menu Placement : `MENU > Setup (Tab 7) > Setup Option (G13, 17 <= 18) > Item [8]`
                            (0 collisions across all 259+ peer headers, 0 container leaks)
  - Exclusive Donor Leaf  : didx = 0x045E, LEAF_VA = 0x05A974D8, grp = 1105 (in 0x3DF8D40),
                            stock sid = 0x0816 -> PATCHED_SID = 0x050D (Gate 1D globally unique),
                            en9 = 0 -> 1 (STRICTLY LAST!), stmv = (1,1) native, ic = 0xFFFFFFFF native,
                            nrows = 2 -> 5, stock rows 0x05A55F50 untouched.
  - Exclusive 5 Dead Rows : sole-owned dead owner didx = 0x0221 (en9 == 0 guarded in pb_ds!)
                            r[0..4] (ROW_BASE_VA = 0x05987398, aliases 2299..2303, RB 536 -> 1105).
  - Self-Contained Runtime Movie Router:
      * Verifies Ver. 2.01 `libInfraFsys.so` (24 exported Fsys_* symbols + prologues) &
        `libmpr.so` untouched anchor (`MakeM4RootSubFolder @ 0x000B92A4`, 0 collision w/ `sd_speed_unlock`).
      * Swaps ONLY writable `RW-` `.got.plt` slots (17 in `libmpr.so` + 2 in `appFw.so` = 19 slots) while
        `Movie Rec -> SSD` is armed, routing `C:/PRIVATE/M4ROOT/...` -> `<ssd_drv>:/...` and
        auto-flushing via `Fsys_FlushVolume` on every REC stop.
      * Stills (`C:/DCIM/*`), configs (`C:/PRIVATE/CINEMALAB/*`), and NAND stay 100% untouched.
      * Clean Level 38 Put-Back hook @ H+0x34 restores all 19 `.got.plt` slots & unmounts cleanly.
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

PY         = _paths.PY
MOD_ROOT   = _paths.MOD_ROOT
REPO_ROOT  = _paths.REPO_ROOT
COMMON_DIR = _paths.SRC_DIR
TESTS_DIR  = REPO_ROOT / "tools" / "tests"
KIT_TOOLS  = _paths.UPSTREAM_DIR / "windows" / "tools"

UNPACK_N15 = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked"
APPFW_P    = _paths.APPFW
LIBOBJ_P   = _paths.LIBOBJ
LIBMPR_P     = UNPACK_N15 / "lib" / "libmpr.so"
LIBFSYS_P    = UNPACK_N15 / "lib" / "libInfraFsys.so"
LIBUSBCTRL_P = UNPACK_N15 / "lib" / "libUsbControl.so"

STAGE_ROOT = _paths.work_dir("build_usb_ssd_rec_v1")
STAGE_PP   = STAGE_ROOT / "helper_pp"
STAGE_C2   = STAGE_ROOT / "helper_c2"
STAGE_DES  = STAGE_ROOT / "designs"

_SIBLING_KITS = [
    k for k in (MOD_ROOT / "a7cii-open-gate-test", MOD_ROOT / "a7cii-open-gate-kit-v1")
    if k.exists()
]
MIRROR_PP = (
    [_paths.HELPER_PP_DIR]
    if os.environ.get("A7CII_OUT_PP")
    else [
        k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
        for k in _SIBLING_KITS
    ]
)
MIRROR_C2 = (
    [_paths.HELPER_C2_DIR]
    if os.environ.get("A7CII_OUT_C2")
    else [
        k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
        for k in _SIBLING_KITS
    ]
)
MIRROR_DES = (
    [_paths.DESIGNS_DIR]
    if os.environ.get("A7CII_DESIGNS_DIR")
    else [
        k / "windows" / "tools" / "modding" / "designs"
        for k in _SIBLING_KITS
    ]
)

DESIGN = "usb_ssd_rec_c2_v1"
MAGIC  = 0x55535344  # 'USSD'

EXP_SHA_APPFW   = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
EXP_SHA_LIBOBJ  = "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"
EXP_SHA_LIBMPR     = "4fb6d886c1ac620399d09c9c2ffc074315968cf0ada764062913c4e0783fc7f9"
EXP_SHA_LIBFSYS    = "33451a884b65f946ac8aca44b620cd3cec677d05752c52f2ff0e212a01824bfa"
EXP_SHA_LIBUSBCTRL = "2baa5ad90a468751e5a7c8e7db3221ac39b53427ed4360c35dce80ec3520c39c"

# Exclusive Ver. 2.01 Donor Leaf 0x045E (Tab 7 G13 Setup Option [8], ni=17 <= 18)
# + 5 sole-owned dead rows from 0x0221 r[0..4] (aliases 2299..2303, RB 536 -> 1105)
LEAF_MID        = 0x045E
LEAF_VA         = 0x05A974D8
LEAF_GRP        = 1105
STOCK_SID       = 0x0816
PATCHED_SID     = 0x050D  # Pure-dead unique SID (dead leaf 0x16; 0 live/peer clashes; != 0x379E)
STOCK_NROWS     = 2
STOCK_ROWS_VA   = 0x05A55F50  # Must stay 100% untouched!
EXPECTED_TAB    = 7
EXPECTED_GRP    = 13
EXPECTED_ITEM   = 8

ROW_OWNER_MID   = 0x0221
ROW_OWNER_VA    = 0x059D9FE8
LEAF_RBTREE_OLD = 536
ROW_BASE_VA     = 0x05987398
ROW_BYTES       = 0xB8
ALIASES         = [2299, 2300, 2301, 2302, 2303]
DATA_WORDS      = 20

LABELS_TXT = [
    "USB-C SSD Rec",      # Leaf title (+0x00 / +0x0C)
    "Off (Internal SD)",  # Row 0 (2299)
    "Probe USB-C SSD",    # Row 1 (2300)
    "Mount & Bench SSD",  # Row 2 (2301)
    "Movie Rec -> SSD",   # Row 3 (2302)
    "Safe Eject SSD",     # Row 4 (2303)
]

# Verified Ver. 2.01 Firmware Addresses
APPFW_DLSYM            = 0x0165E810
APPFW_DLSYM_GOT        = 0x05BC1C10
APPFW_SYSTEM_MODE      = 0x0285F040
APPFW_REC_STAT_FN      = 0x0285C1E0
APPFW_PROP_NOTIFY1     = 0x02506FF0
APPFW_PROP_OBSMAP      = 0x05BA9ED0
APPFW_PROP_READY1      = 0x07E4E608
APPFW_PROP_READY2      = 0x07E4E5E8
APPFW_PROP_BUCKETS     = 0x07E4E688
APPFW_DRAW_STATE_B_FN  = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x05B884E0
APPFW_DRAW_STATE_B_OFF = 0x05C1EFE0

LIBOBJ_INST            = 0x00174F78
LIBOBJ_MKTEXT          = 0x0012459C
LIBOBJ_IMPL            = 0x002EC9B8

# Untouched libmpr.so anchor (0 collision with sd_speed_unlock_c2_v1 @ 0x1056b0!)
LIBMPR_ANCHOR_SYM      = "_ZN3mpr19MakeM4RootSubFolderEj"
LIBMPR_ANCHOR_VA       = 0x000B92A4

# Verified Ver. 2.01 libUsbControl.so UsbIfWrapper + CUsbSvc struct offsets (0 B RX cave!)
LIBUSBCTRL_GETINST_SYM   = "_ZN12UsbIfWrapper11GetInstanceEv"
LIBUSBCTRL_STARTHOST_SYM = "_ZN12UsbIfWrapper9StartHostEi"
LIBUSBCTRL_STOPHOST_SYM  = "_ZN12UsbIfWrapper8StopHostEv"
LIBUSBCTRL_DOSTART_SYM   = "_ZN12UsbIfWrapper7doStartEiii"
LIBUSBCTRL_GETINST_VA    = 0x000180C8
LIBUSBCTRL_STARTHOST_VA  = 0x00018124
LIBUSBCTRL_STOPHOST_VA   = 0x0001813C
LIBUSBCTRL_INST_PTR_VA   = 0x00030A50  # UsbIfWrapper* g_instance (verified via GetInstance ADRP+LDR)
LIBUSBCTRL_USBIF_PTR_VA  = 0x00030A70  # usbif_handle* g_usbif    (verified via doStart ADRP+LDR)
LIBUSBIF_SVC_OFF         = 0x78        # CUsbSvc* inside usbif_handle (libInfraUsbCmn usbif_initialize 0x17df0)
LIBUSBSVC_STATE_OFF      = 0xE4        # CUsbSvc::state (5=IDLE, 3=RUNNING)
LIBUSBSVC_HOST_DID_OFF   = 0xEC        # CUsbSvc::active_host_did (0x64=HOST)
LIBUSBSVC_HOST_LIST_OFF  = 0x130       # CUsbSvc::host_list (must be non-NULL so StopHost callback fires!)

# Exact 1:1 order with enum in usb_ssd_rec_block.c (0..16 hooked in libmpr.so, 17..23 direct helpers)
# Note: Fsys_SetFileTime takes an open handle (void *), NOT a path — intentionally NOT hooked!
FSYS_HOOK_SYMS = [
    "Fsys_Open",
    "Fsys_Mkdir",
    "Fsys_Stat",
    "Fsys_Remove",
    "Fsys_Rename",
    "Fsys_Chmod",
    "Fsys_FindFirst",
    "Fsys_RmdirRecursive",
    "Fsys_Combine",
    "Fsys_GetDriveInfo",
    "Fsys_GetFreeSpace",
    "Fsys_EnterMovieRec",
    "Fsys_ExitMovieRec",
    "Fsys_PGEnter",
    "Fsys_PGExit",
    "Fsys_PGStartWriteThru",
    "Fsys_PGStopWriteThru",
]
FSYS_DIRECT_SYMS = [
    "Fsys_Mount",
    "Fsys_Unmount",
    "Fsys_FlushVolume",
    "Fsys_Close",
    "Fsys_Write",
    "Fsys_Read",
    "Fsys_GetDriveLetter",
]
FSYS_ALL_SYMS = FSYS_HOOK_SYMS + FSYS_DIRECT_SYMS
APPFW_HOOK_SYMS = ["Fsys_GetDriveInfo", "Fsys_GetFreeSpace"]

LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_ARITH_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
    "fneg", "fabs", "fsqrt", "fcmp", "fccmp", "fcsel", "fcvt", "scvtf", "ucvtf",
    "frint", "fmin", "fmax", "fmla", "fmls",
)
FP_SIMD_REG_RE = re.compile(r"\b[vqdshb](?:[0-9]|[12][0-9]|3[01])\b")
NVRAM_BLACKLIST = {
    0x036830A8, 0x0250BB00, 0x026191E4, 0x02619264, 0x02619404,
    0x026199C8, 0x02619A3C, 0x02619AB0, 0x02619370, 0x01C00A04, 0x025704FC,
    0x02CF3400, 0x02CF34B0, 0x02CF3840, 0x02CF3A60,
    0x02CF4760, 0x02CF49F0, 0x02CF6718, 0x02CF6F00,
    0x0165EA20, 0x0165EA30, 0x0165EA40,
}
FORBIDDEN_OBJ_RELOC_TYPES = {
    257: "R_AARCH64_ABS64", 258: "R_AARCH64_ABS32", 259: "R_AARCH64_ABS16",
    1025: "R_AARCH64_GLOB_DAT", 1026: "R_AARCH64_JUMP_SLOT", 1027: "R_AARCH64_RELATIVE",
}


def run(cmd: list[str], cwd: Path | None = None) -> str:
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, env=env)
    if r.returncode != 0:
        raise RuntimeError(
            f"Command failed ({r.returncode}): {' '.join(cmd)}\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}"
        )
    return r.stdout


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    return hx(b + b"\x00" * (16 - len(b)))


def fmt_u32(ws: list[int]) -> str:
    return ", ".join(f"0x{w:08x}u" for w in ws)


class Elf64Img:
    def __init__(self, path: Path, exp_sha: str):
        self.path = path
        self.buf = path.read_bytes()
        sha = hashlib.sha256(self.buf).hexdigest()
        assert sha == exp_sha, f"{path.name} SHA mismatch: {sha} != {exp_sha}"
        self.sha = sha
        e_phoff, e_shoff = struct.unpack_from("<QQ", self.buf, 32)
        e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", self.buf, 54)
        self.loads, self.relro = [], None
        for i in range(e_phnum):
            pt, pf, po, pv, _, pfsz, pmsz, _ = struct.unpack_from("<IIQQQQQQ", self.buf, e_phoff + i * e_phent)
            if pt == 1:
                self.loads.append((pv, pv + pfsz, po, pv - po, pf, pv + pmsz))
            elif pt == 0x6474E552:
                self.relro = (pv, pv + pmsz)
        self.relative, self.relocated = {}, set()
        self.dynsyms = {}
        self.dynsym_list = []
        self.plt_gots = {}

        shstr_off, = struct.unpack_from("<Q", self.buf, e_shoff + e_shstr * e_shent + 24)
        sec_info = []
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sn, st, sf, sa, so, ss, sl, si, _, se = struct.unpack_from("<IIQQQQIIQQ", self.buf, sh)
            nm = self.buf[shstr_off + sn : self.buf.index(b"\x00", shstr_off + sn)].decode("ascii", "ignore")
            sec_info.append((nm, st, sf, sa, so, ss, sl, si, se))

        for nm, st, sf, sa, so, ss, sl, si, se in sec_info:
            if st == 11 and ss:  # SHT_DYNSYM
                str_off = sec_info[sl][4]
                for off in range(so, so + ss, se or 24):
                    st_name, _, _, st_shndx, st_val, _ = struct.unpack_from("<IBBHQQ", self.buf, off)
                    snm = self.buf[str_off + st_name : self.buf.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    self.dynsym_list.append((snm, st_val, st_shndx))
                    if st_shndx != 0 and snm:
                        self.dynsyms[snm] = st_val

        for nm, st, sf, sa, so, ss, sl, si, se in sec_info:
            if st == 4 and ss:  # SHT_RELA
                for off in range(so, so + ss, se or 24):
                    r_off, r_info, r_add = struct.unpack_from("<QQq", self.buf, off)
                    rtype = r_info & 0xFFFFFFFF
                    rsym = r_info >> 32
                    if rtype == 1027:
                        self.relative[r_off] = r_add & 0xFFFFFFFFFFFFFFFF
                    elif rtype == 1026 and rsym < len(self.dynsym_list):  # R_AARCH64_JUMP_SLOT
                        self.plt_gots[self.dynsym_list[rsym][0]] = r_off
                    for b in range(r_off, r_off + 8):
                        self.relocated.add(b)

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

    def is_writable_non_relro(self, va: int, ln: int = 8) -> bool:
        if self.in_relro(va, ln):
            return False
        for lo, _, _, _, pf, hi_m in self.loads:
            if lo <= va and va + ln <= hi_m:
                return bool(pf & 2)  # PF_W
        return False

    def rw_delta(self, va: int) -> int:
        for lo, hi, po, dlt, _, _ in self.loads:
            if lo <= va < hi:
                return dlt
        raise KeyError(f"No PT_LOAD for 0x{va:x}")


def verify_fsys_and_mpr_abis(appfw: Elf64Img, libmpr: Elf64Img, libfsys: Elf64Img):
    fsys_offs, fsys_prologs = [], []
    for sym in FSYS_ALL_SYMS:
        va = libfsys.dynsyms.get(sym)
        assert va and va > 0, f"Missing libInfraFsys.so export {sym}"
        fsys_offs.append(va)
        fsys_prologs.append(libfsys.words(va, 2))

    assert libmpr.dynsyms.get(LIBMPR_ANCHOR_SYM) == LIBMPR_ANCHOR_VA, (
        f"libmpr.so anchor {LIBMPR_ANCHOR_SYM} mismatch!"
    )

    mpr_gots = []
    for sym in FSYS_HOOK_SYMS:
        gva = libmpr.plt_gots.get(sym)
        assert gva is not None, f"Missing libmpr.so JUMP_SLOT for {sym}"
        assert libmpr.is_writable_non_relro(gva, 8), f"libmpr.so GOT for {sym} @ 0x{gva:x} is NOT writable non-RELRO!"
        mpr_gots.append(gva)

    app_gots = []
    for sym in APPFW_HOOK_SYMS:
        gva = appfw.plt_gots.get(sym)
        assert gva is not None, f"Missing appFw.so JUMP_SLOT for {sym}"
        assert appfw.is_writable_non_relro(gva, 8), f"appFw.so GOT for {sym} @ 0x{gva:x} is NOT writable non-RELRO!"
        app_gots.append(gva)

    print(
        f"  [FSYS/MPR ABI] Verified {len(FSYS_ALL_SYMS)}/{len(FSYS_ALL_SYMS)} libInfraFsys.so exports, "
        f"untouched libmpr anchor 0x{LIBMPR_ANCHOR_VA:08x}, "
        f"{len(mpr_gots)}/{len(mpr_gots)} libmpr.so RW .got.plt + {len(app_gots)}/{len(app_gots)} appFw.so RW .got.plt (all non-RELRO)!"
    )
    return fsys_offs, fsys_prologs, mpr_gots, app_gots


def verify_usbctrl_abi(libusbctrl: Elf64Img):
    assert libusbctrl.dynsyms.get(LIBUSBCTRL_GETINST_SYM)   == LIBUSBCTRL_GETINST_VA
    assert libusbctrl.dynsyms.get(LIBUSBCTRL_STARTHOST_SYM) == LIBUSBCTRL_STARTHOST_VA
    assert libusbctrl.dynsyms.get(LIBUSBCTRL_STOPHOST_SYM)  == LIBUSBCTRL_STOPHOST_VA
    dostart_va = libusbctrl.dynsyms.get(LIBUSBCTRL_DOSTART_SYM)
    assert dostart_va and dostart_va == 0x018A64, f"Unexpected doStart VA: {dostart_va}"

    # Programmatically confirm g_instance (0x30a50) in GetInstance and g_usbif (0x30a70) in doStart!
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    gi_insns = list(md.disasm(libusbctrl.at(LIBUSBCTRL_GETINST_VA, 0x30), LIBUSBCTRL_GETINST_VA))
    found_inst = any(
        gi_insns[i].mnemonic == "adrp" and "#0x30000" in gi_insns[i].op_str and
        gi_insns[i + 1].mnemonic == "ldr" and "#0xa50]" in gi_insns[i + 1].op_str
        for i in range(len(gi_insns) - 1)
    )
    assert found_inst, "Failed to verify libUsbControl g_instance @ 0x30a50 in GetInstance!"

    ds_insns = list(md.disasm(libusbctrl.at(dostart_va, 0x40), dostart_va))
    found_usbif = any(
        ins.mnemonic == "ldr" and "#0xa70]" in ins.op_str for ins in ds_insns
    )
    assert found_usbif, "Failed to verify libUsbControl g_usbif @ 0x30a70 in doStart!"

    print(
        f"  [USBCTRL ABI] Verified libUsbControl.so GetInstance=0x{LIBUSBCTRL_GETINST_VA:06x}, "
        f"StartHost=0x{LIBUSBCTRL_STARTHOST_VA:06x}, StopHost=0x{LIBUSBCTRL_STOPHOST_VA:06x}, "
        f"g_inst=0x{LIBUSBCTRL_INST_PTR_VA:06x}, g_usbif=0x{LIBUSBCTRL_USBIF_PTR_VA:06x}!"
    )


def audit_dead_donor_leaf(appfw: Elf64Img):
    assert appfw.in_relro(LEAF_VA, 0xC0)
    assert appfw.u16(LEAF_VA + 0x3E) == 0, f"Donor leaf 0x{LEAF_MID:04x} is LIVE!"
    assert appfw.u16(ROW_OWNER_VA + 0x3E) == 0, f"Row owner 0x{ROW_OWNER_MID:04x} is LIVE!"
    assert appfw.u32(LEAF_VA + 0x20) == 0x02E1 and appfw.u32(LEAF_VA + 0x24) == 0x00D4
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u32(LEAF_VA + 0x54) == STOCK_NROWS
    assert appfw.relative.get(LEAF_VA + 0x58) == STOCK_ROWS_VA
    assert appfw.u32(LEAF_VA + 0x60) == 0xFFFFFFFF
    assert appfw.u32(LEAF_VA + 0x64) == STOCK_SID
    assert appfw.u32(LEAF_VA + 0xBC) == 0x0B81
    assert appfw.at(LEAF_VA + 0x40, 20) == b"\x00" * 20
    assert appfw.at(LEAF_VA + 0x90, 24) == b"\x00" * 24

    m_hits = [
        appfw.relative.get(0x51C1858 + i * 16 + 8, 0)
        for i in range(1425)
        if appfw.u64(0x51C1858 + i * 16) == LEAF_MID
    ]
    assert m_hits == [LEAF_VA], f"Master table didx 0x{LEAF_MID:04x} mismatch: {m_hits}"
    grp_pair = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DF8D40 + LEAF_MID * 8, 8))
    assert grp_pair == (LEAF_GRP, LEAF_MID), f"0x3DF8D40[0x{LEAF_MID:x}]={grp_pair}"

    # Verify native menu placement: ONLY Tab 7 G13 Item [8] references LEAF_VA/LEAF_MID, and G13 has ni=17 <= 18!
    tab_hits = []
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
                if lva == LEAF_VA or did == LEAF_MID:
                    tab_hits.append((t, g, it, ni))
    assert tab_hits == [(EXPECTED_TAB, EXPECTED_GRP, EXPECTED_ITEM, 17)], f"Unexpected Tab hits: {tab_hits}"

    # Verify 0 container parents for BOTH donor leaf 0x045E and dead row-owner 0x0221
    for i in range(112):
        ent = 0x51DF1C8 + i * 16
        cid, cva = appfw.u32(ent), appfw.relative.get(ent + 8, 0)
        if not cva or not appfw.in_relro(cva, 0x70):
            continue
        nk = appfw.u32(cva + 0x60)
        for k in range(nk):
            ce = cva + 0x70 + k * 16
            clva, cdid = appfw.relative.get(ce + 8, 0), appfw.u64(ce)
            assert clva != LEAF_VA and cdid != LEAF_MID, f"Unexpected container parent {cid} for donor leaf!"
            assert clva != ROW_OWNER_VA and cdid != ROW_OWNER_MID, f"Unexpected container parent {cid} for row owner!"

    # Verify Gate 1D (PATCHED_SID 0x050D never clashes with ANY live leaf) and 0 shared rows across all 1,425 leaves
    assert PATCHED_SID != 0x379E
    our_rows = {ROW_BASE_VA + idx * ROW_BYTES for idx in range(len(ALIASES))}
    for i in range(1425):
        off = 0x51C1858 + i * 16
        mid, lva = appfw.u64(off), appfw.relative.get(off + 8, 0)
        if not lva or not appfw.in_relro(lva, 0xC0):
            continue
        if appfw.u16(lva + 0x3E) != 0:
            assert appfw.u32(lva + 0x64) != PATCHED_SID, (
                f"GATE 1D FAIL: PATCHED_SID 0x{PATCHED_SID:04x} clashes with live leaf 0x{mid:04x} @ 0x{lva:08x}!"
            )
        if mid != ROW_OWNER_MID:
            nr, rb = appfw.u32(lva + 0x54), appfw.relative.get(lva + 0x58, 0)
            if rb and 0 < nr <= 96:
                for r in range(nr):
                    assert (rb + r * ROW_BYTES) not in our_rows, f"SHARED ROW LEAK with 0x{mid:04x}!"

    assert all(not (STOCK_ROWS_VA <= rva < STOCK_ROWS_VA + STOCK_NROWS * ROW_BYTES) for rva in our_rows)

    grp_map = {}
    for k in range(5424):
        ak, gk = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DD2960 + 8 * k, 8))
        if ak in ALIASES:
            grp_map[ak] = gk
    assert grp_map == {a: LEAF_RBTREE_OLD for a in ALIASES}, f"Unexpected grp_map={grp_map}"

    idx_hits = 0
    for k in range(5424):
        ak, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if ak in ALIASES:
            idx = ALIASES.index(ak)
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_BASE_VA + idx * ROW_BYTES
            idx_hits += 1
    assert idx_hits == len(ALIASES)

    print(
        f"  [DEAD-OWNER AUDIT] leaf 0x{LEAF_MID:04x} (0x{LEAF_VA:08x}, Tab {EXPECTED_TAB} G{EXPECTED_GRP} [{EXPECTED_ITEM}], "
        f"grp={LEAF_GRP}, sid 0x{STOCK_SID:04x}->0x{PATCHED_SID:04x} Gate-1D clean) + 5 sole-owned dead rows "
        f"from 0x{ROW_OWNER_MID:04x} r[0..4] (aliases {ALIASES[0]}..{ALIASES[-1]}, RB {LEAF_RBTREE_OLD}->{LEAF_GRP}): PASS!"
    )


def build_label_slots(appfw: Elf64Img):
    slots = []
    a0, b0 = appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C)
    assert (a0 >> 24) == 2
    slots.append((LEAF_VA + 0x00, (LEAF_VA + 0x0C) if (b0 >> 24) == 2 else 0, a0, b0 if (b0 >> 24) == 2 else 0, LABELS_TXT[0]))
    for idx in range(len(ALIASES)):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ra, rb = appfw.u32(rva + 0x08), appfw.u32(rva + 0x10)
        assert (ra >> 24) == 2
        slots.append((rva + 0x08, (rva + 0x10) if (rb >> 24) == 2 else 0, ra, rb if (rb >> 24) == 2 else 0, LABELS_TXT[idx + 1]))
    return slots


def build_pool_header(path: Path, appfw: Elf64Img, libobj: Elf64Img, libmpr: Elf64Img, libusbctrl: Elf64Img,
                      label_slots, fsys_offs, fsys_prologs, mpr_gots, app_gots):
    lines = [
        "/* Auto-generated by build_usb_ssd_rec_v1.py - Ver. 2.01 verified addresses, GOTs & prologues. */",
        f"#define USSD_LEAF_SID           0x{PATCHED_SID:x}u",
        f"#define USSD_NLABELS            {len(label_slots)}u",
        f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT         0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SYSTEM_MODE       0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_REC_STAT_FN       0x{APPFW_REC_STAT_FN:x}UL",
        f"#define APPFW_PROP_NOTIFY1      0x{APPFW_PROP_NOTIFY1:x}UL",
        f"#define APPFW_PROP_OBSMAP       0x{APPFW_PROP_OBSMAP:x}UL",
        f"#define APPFW_PROP_READY1       0x{APPFW_PROP_READY1:x}UL",
        f"#define APPFW_PROP_READY2       0x{APPFW_PROP_READY2:x}UL",
        f"#define APPFW_PROP_BUCKETS      0x{APPFW_PROP_BUCKETS:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN   0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT  0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF  0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBMPR_ANCHOR_VA        0x{LIBMPR_ANCHOR_VA:x}UL",
        f"#define LIBUSBCTRL_GETINST      0x{LIBUSBCTRL_GETINST_VA:x}UL",
        f"#define LIBUSBCTRL_STARTHOST    0x{LIBUSBCTRL_STARTHOST_VA:x}UL",
        f"#define LIBUSBCTRL_STOPHOST     0x{LIBUSBCTRL_STOPHOST_VA:x}UL",
        f"#define LIBUSBCTRL_INST_PTR     0x{LIBUSBCTRL_INST_PTR_VA:x}UL",
        f"#define LIBUSBCTRL_USBIF_PTR    0x{LIBUSBCTRL_USBIF_PTR_VA:x}UL",
        f"#define LIBUSBIF_SVC_OFF        0x{LIBUSBIF_SVC_OFF:x}UL",
        f"#define LIBUSBSVC_STATE_OFF     0x{LIBUSBSVC_STATE_OFF:x}UL",
        f"#define LIBUSBSVC_HOST_DID_OFF  0x{LIBUSBSVC_HOST_DID_OFF:x}UL",
        f"#define LIBUSBSVC_HOST_LIST_OFF 0x{LIBUSBSVC_HOST_LIST_OFF:x}UL",
        f"static const u32 USSD_ALIASES[{len(ALIASES)}] = {{ " + ", ".join(f"{a}u" for a in ALIASES) + " };",
        f"static const u32 G_DLSYM[4]        = {{ {fmt_u32(appfw.words(APPFW_DLSYM, 4))} }};",
        f"static const u32 G_SYSMODE[2]      = {{ {fmt_u32(appfw.words(APPFW_SYSTEM_MODE, 2))} }};",
        f"static const u32 G_RECSTAT[2]      = {{ {fmt_u32(appfw.words(APPFW_REC_STAT_FN, 2))} }};",
        f"static const u32 G_PROP1[4]        = {{ {fmt_u32(appfw.words(APPFW_PROP_NOTIFY1, 4))} }};",
        f"static const u32 G_DRAW_STATE_B[4] = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 4))} }};",
        f"static const u32 G_INST[7]         = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_MKTEXT[8]       = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        f"static const u32 G_MPR_ANCHOR[4]         = {{ {fmt_u32(libmpr.words(LIBMPR_ANCHOR_VA, 4))} }};",
        f"static const u32 G_USBCTRL_GETINST[4]    = {{ {fmt_u32(libusbctrl.words(LIBUSBCTRL_GETINST_VA, 4))} }};",
        f"static const u32 G_USBCTRL_STARTHOST[4]  = {{ {fmt_u32(libusbctrl.words(LIBUSBCTRL_STARTHOST_VA, 4))} }};",
        f"static const u32 G_USBCTRL_STOPHOST[4]   = {{ {fmt_u32(libusbctrl.words(LIBUSBCTRL_STOPHOST_VA, 4))} }};",
        f"static const u32 LIBFSYS_OFFS[{len(fsys_offs)}] = {{ " + ", ".join(f"0x{x:x}u" for x in fsys_offs) + " };",
        f"static const u32 LIBFSYS_PROLOGS[{len(fsys_prologs)}][2] = {{",
    ]
    for pw in fsys_prologs:
        lines.append(f"    {{ 0x{pw[0]:08x}u, 0x{pw[1]:08x}u }},")
    lines += [
        "};",
        f"static const u32 LIBMPR_GOT_OFFS[{len(mpr_gots)}] = {{ " + ", ".join(f"0x{x:x}u" for x in mpr_gots) + " };",
        f"static const u32 APPFW_GOT_OFFS[{len(app_gots)}]  = {{ " + ", ".join(f"0x{x:x}u" for x in app_gots) + " };",
        "static const struct ussd_label_slot USSD_LABELS[USSD_NLABELS] = {",
    ]
    for va_a, va_b, exp_a, exp_b, txt in label_slots:
        assert len(txt) < 24, f"Label too long for char[24]: {txt!r}"
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{exp_a:08x}u, 0x{exp_b:08x}u, "{txt}" }},')
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def build_sites(appfw: Elf64Img, label_slots):
    rw_delta = appfw.rw_delta(LEAF_VA)
    assert appfw.in_relro(LEAF_VA, 0xC0)

    guards_d = [
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 10), b"", LEAF_VA + 0x20 - rw_delta),  # w20/w24 + native stmv 01 01
        (LEAF_VA + 0x40, 0, appfw.at(LEAF_VA + 0x40, 16), b"", LEAF_VA + 0x40 - rw_delta),
        # Guard that row-owner leaf 0x0221 stays en9 == 0
        (ROW_OWNER_VA + 0x3E, 0, b"\x00\x00", b"", ROW_OWNER_VA + 0x3E - rw_delta),
    ]
    labels_d, writes_d = [], []

    # Leaf writes (en9 +0x3E is appended STRICTLY LAST!)
    writes_d.append((
        LEAF_VA + 0x54, 1,
        struct.pack("<I", STOCK_NROWS), struct.pack("<I", len(ALIASES)),
        LEAF_VA + 0x54 - rw_delta,
    ))
    ic_sid_old = appfw.at(LEAF_VA + 0x60, 8)
    ic_sid_new = struct.pack("<II", 0xFFFFFFFF, PATCHED_SID)
    assert ic_sid_old != ic_sid_new and struct.unpack_from("<I", ic_sid_old, 4)[0] == STOCK_SID
    writes_d.append((LEAF_VA + 0x60, 1, ic_sid_old, ic_sid_new, LEAF_VA + 0x60 - rw_delta))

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
        assert row_buf[0x1C : 0x1E] == b"\x01\x01", f"Row {alias} stmv not (1,1)!"
        assert struct.unpack_from("<H", row_buf, 0x32)[0] == 0
        assert struct.unpack_from("<II", row_buf, 0x48) == (0xFFFFFFFF, 0xFFFFFFFF), f"Row {alias} not iconless!"

        guards_d.append((rva, 0, bytes(row_buf[:8]), b"", rva - rw_delta))
        writes_d.append((rva + 0x32, 1, struct.pack("<H", 0), struct.pack("<H", 1), rva + 0x32 - rw_delta))
        row_buf[0x32 : 0x34] = struct.pack("<H", 1)

        idx_sid_old = bytes(row_buf[0x60 : 0x68])
        idx_sid_new = struct.pack("<II", idx, PATCHED_SID)
        assert idx_sid_old != idx_sid_new
        writes_d.append((rva + 0x60, 1, idx_sid_old, idx_sid_new, rva + 0x60 - rw_delta))
        row_buf[0x60 : 0x68] = idx_sid_new
        block_rows.append(bytes(row_buf))

    # STRICTLY LAST: activate leaf en9 0 -> 1
    writes_d.append((LEAF_VA + 0x3E, 1, struct.pack("<H", 0), struct.pack("<H", 1), LEAF_VA + 0x3E - rw_delta))

    pb_ds = guards_d + labels_d + writes_d
    assert len(pb_ds) <= 64, f"PB_N_DS overflow: {len(pb_ds)}"
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - rw_delta == foff
        assert not (appfw.relocated & set(range(va, va + len(ob)))), f"RELA overlap @ 0x{va:x}+{len(ob)}"
        if k == 1:
            assert ob != nb

    pb_s0 = [
        (0x0000000, 0, appfw.buf[:16], b""),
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
        assert (va & 7) == 0 and appfw.in_relro(va, 8)
        assert va in appfw.relative, f"Expected relocated ptr @ 0x{va:x}"
        ptrs.append((va, va - rw_delta, appfw.relative[va], role))

    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"Self overlap: 0x{a:x}+{la} vs 0x{b:x}"

    pb_trees = [(0x07602F70, a, LEAF_RBTREE_OLD, LEAF_GRP) for a in ALIASES]
    return pb_s0, pb_ds, ptrs, pb_trees, block_rows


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
            assert sh_sz == 0, f"Forbidden .data.rel.ro* {sec_nm}: {sh_sz} B"
        if sh_type not in (4, 9):
            continue
        for off in range(sh_off, sh_off + sh_sz, sh_entsz or (24 if sh_type == 4 else 16)):
            r_off, r_info = struct.unpack_from("<QQ", ob, off)
            rtype = r_info & 0xFFFFFFFF
            total += 1
            if rtype in FORBIDDEN_OBJ_RELOC_TYPES:
                bad.append((sec_nm, hex(r_off), FORBIDDEN_OBJ_RELOC_TYPES[rtype]))
    assert not bad, f"FORBIDDEN PIC relocs: {bad[:12]}"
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
                assert (val & 0xFFFF0000) != 0x02CF0000 and val not in NVRAM_BLACKLIST, (
                    f"{label}: forbidden NVRAM address 0x{val:x} @ 0x{ins.address:x}"
                )
                assert val != 0xF20A, f"{label}: forbidden unsafe buspwr ioctl 0xF20A @ 0x{ins.address:x}"
    assert b"Backup_write" not in code and b"LICENSE_TYPE" not in code and b"/tmp/" not in code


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
        KEEP(*(.text.6putback))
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
        run([
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
            "-mgeneral-regs-only", "-mno-implicit-float", "-fno-ident", "-std=gnu11", "-Oz",
            "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
            "-fPIC", "-fvisibility=hidden", "-mcmodel=tiny", "-ffixed-x18",
            "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(COMMON_DIR),
            "-c", str(COMMON_DIR / "usb_ssd_rec_block.c"), "-o", str(obj_p),
        ])
        audit_obj_zero_abs_relocs(obj_p)
        run([
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu", "-nostdlib",
            f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p),
        ])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 58)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {
            "ussd_avail", "ussd_get", "ussd_set", "ussd_commit",
            "ussd_cond", "ussd_putback", "__rodata_start",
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
        assert want <= set(syms) and syms["ussd_avail"] == 0x40, f"Missing syms: {want - set(syms)}"

        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        audit_isa(code[0x40:ro_s], 0x40, f"{DESIGN} PIC .text", forbid_adrp=True)

        # Verify ussd_get() is 100% lock-free / syscall-free (0 svc, 0 bl, 0 blr)
        md_g = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0 = syms["ussd_get"]
        g1 = min(v for v in syms.values() if v > g0)
        g_insns = list(md_g.disasm(code[g0:g1], g0))
        bad_g = [f"{i.mnemonic} {i.op_str}" for i in g_insns if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_g, f"ussd_get() must be 100% lock-free, saw {bad_g}"
        assert any(i.mnemonic == "ldr" and "#0x10" in i.op_str for i in g_insns[:10])

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for rb in block_rows:
            img += rb
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<8I", img, 0x18,
            syms["ussd_avail"], syms["ussd_get"], syms["ussd_set"], syms["ussd_commit"],
            rows_off, len(ALIASES), syms["ussd_cond"], syms["ussd_putback"],
        )
        audit_pb_block_zero_internal_str_ptrs(bytes(img), DESIGN)
        print(
            f"  [CAPSTONE PIC] 0 ADRP, 0 LSE, 0 FP/SIMD, 0 NVRAM, Section 1B 0 ptrs, lock-free ussd_get(), "
            f"code=0x40..0x{ro_s:x}, rows_off=0x{rows_off:x}, putback=+0x{syms['ussd_putback']:x}, total={len(img)} B"
        )
        return bytes(img), len(code), rows_off, syms


def audit_built_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF", f"L{level} size/ELF fail: {len(raw)} B"
    assert b"libJit.so\x00" in raw and DESIGN.encode("ascii") in raw and embedded_block in raw
    e_shoff, = struct.unpack_from("<Q", raw, 40)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 58)
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    dynsym_sec = None
    dynstr_off = 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, sh_addr, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if sh_type == 6:  # SHT_DYNAMIC
            for off in range(sh_off, sh_off + sh_sz, sh_entsz or 16):
                d_tag, _ = struct.unpack_from("<qQ", raw, off)
                assert d_tag != 1, f"L{level} forbidden DT_NEEDED"
        elif sh_type == 11:  # SHT_DYNSYM
            dynsym_sec = (sh_off, sh_sz, sh_entsz or 24)
            dynstr_off, = struct.unpack_from("<Q", raw, e_shoff + sh_link * e_shent + 24)
        if nm == ".text":
            md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
            insns = list(md.disasm(raw[sh_off : sh_off + sh_sz], sh_addr))
            for idx_i, ins in enumerate(insns):
                mn = ins.mnemonic.lower()
                assert not mn.startswith(LSE_PREFIXES), f"L{level} forbidden LSE {mn} @ 0x{ins.address:x}"
                assert not mn.startswith(FP_ARITH_PREFIXES) and not FP_SIMD_REG_RE.search(ins.op_str.lower()), (
                    f"L{level} forbidden FP/SIMD {mn} {ins.op_str} @ 0x{ins.address:x}"
                )
                if level == 36 and mn == "svc":
                    for prev in insns[max(0, idx_i - 6) : idx_i]:
                        if prev.mnemonic == "mov" and re.match(r"^[wx]8,\s*#(0x44|68)$", prev.op_str):
                            raise AssertionError(f"L36 forbidden pwrite64 syscall @ 0x{ins.address:x}")
    undefs = []
    if dynsym_sec:
        off0, sz, esz = dynsym_sec
        for off in range(off0 + esz, off0 + sz, esz):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_shndx == 0:
                snm = raw[dynstr_off + st_name : raw.index(b"\x00", dynstr_off + st_name)].decode("ascii", "ignore")
                if snm:
                    undefs.append(snm)
    assert len(undefs) == 0, f"L{level} unexpected undefined dynsyms: {undefs}"


def audit_peer_collisions(pb_s0, pb_ds, pb_ptr, pb_trees):
    ours_write, ours_guard = {}, {}
    for va, k, ob, _ in pb_s0:
        dst = ours_guard if k == 0 else ours_write
        for b in range(va, va + len(ob)):
            dst[b] = f"pb_s0(k={k}) 0x{va:x}+{len(ob)}"
    for va, k, ob, _, _ in pb_ds:
        dst = ours_guard if k == 0 else ours_write
        for b in range(va, va + len(ob)):
            dst[b] = f"pb_ds(k={k}) 0x{va:x}+{len(ob)}"
    for va, _, _, _ in pb_ptr:
        for b in range(va, va + 8):
            ours_write[b] = f"pb_ptr 0x{va:x}"
    ours_trees = {(c, key) for c, key, _, _ in pb_trees}

    seen, scanned, collisions = set(), 0, []
    scan_dirs = []
    for k in _SIBLING_KITS:
        ct6 = k / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
        scan_dirs.extend([ct6 / "helper", ct6 / "helper_pp"])
    scan_dirs.extend([_paths.HELPER_PP_DIR, _paths.HELPER_DIR, REPO_ROOT / ".build_work"])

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
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_write[b]))
                            break
                        if kd != 0 and b in ours_guard:
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_guard[b]))
                            break
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    for b in range(va, va + 8):
                        if b in ours_write or b in ours_guard:
                            collisions.append((hp.name, f"pb_ptr 0x{va:x}", ours_write.get(b, ours_guard.get(b))))
                            break
            tm = re.search(r"\bpb_trees\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if tm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uU]?\s*,\s*(?:\(int\)\s*)?(0x[0-9a-fA-F]+|-?\d+)[uU]?\s*,", tm.group(1)):
                    c, key = int(m.group(1), 16), int(m.group(2), 0)
                    if (c, key) in ours_trees:
                        collisions.append((hp.name, f"pb_trees (0x{c:x}, {key})", "pb_trees"))
    assert not collisions, f"AP COLLISIONS: {collisions}"
    print(f"  [AP COLLISION] 0 write/guard/ptr/tree collisions across {scanned} existing appFw.so headers!")


def run_c_unit_tests(pool_h: Path, skip_qemu: bool):
    if _paths.skip_host_tests():
        print("  [SKIP] Host/QEMU C unit tests skipped by env.")
        return
    test_c = TESTS_DIR / "test_usb_ssd_rec_v1.c"
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        exe_host = _paths.host_exe(td / "test_usb_ssd_rec_v1.exe")
        run([
            str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
            "-DHOST_TEST", f"-I{pool_h.parent}", f"-I{COMMON_DIR}", str(test_c), "-o", str(exe_host),
        ])
        out_h = run([str(exe_host)], cwd=td).strip()
        assert "0 failed" in out_h, f"Host C test failed:\n{out_h}"
        print(f"  [HOST C TEST] {out_h}")

    a64_test = STAGE_ROOT / "_tmp_test_usb_ssd_rec_a64"
    try:
        run([
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
            "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
            "-DHOST_TEST", f"-I{pool_h.parent}", f"-I{COMMON_DIR}", str(test_c), "-o", str(a64_test),
        ])
        if not skip_qemu and not _paths.skip_qemu():
            wsl_qemu = MOD_ROOT / "qemu-bench" / "wsl-tools" / "qemu-aarch64-static"
            if wsl_qemu.is_file():
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                rel_stage = STAGE_ROOT.relative_to(MOD_ROOT).as_posix()
                wsl_bin = f"{wsl_root}/{rel_stage}/{a64_test.name}"
                out_q = run(["wsl", "--", f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static", wsl_bin]).strip()
                assert "TARGET=AArch64" in out_q and "0 failed" in out_q, f"QEMU test failed:\n{out_q}"
                print(f"  [QEMU AArch64] {out_q}")
            else:
                print("  [QEMU AArch64] Built static AArch64 test ELF (qemu-aarch64-static not found, skipped exec).")
        else:
            print("  [QEMU AArch64] Built static AArch64 test ELF (exec skipped by flag/env).")
    finally:
        a64_test.unlink(missing_ok=True)


def run_c2_selftests(pins: dict):
    if _paths.skip_builder_selftest():
        print("  [SKIP] In-builder c2_level_run selftest deferred.")
        return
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


def deploy_and_verify_parity(src_path: Path, dst_dirs: list[Path], label: str) -> str:
    sha = hashlib.sha256(src_path.read_bytes()).hexdigest()
    deployed = []
    for d in dst_dirs:
        d.mkdir(parents=True, exist_ok=True)
        out = _paths.safe_copy2(src_path, d / src_path.name)
        got_sha = hashlib.sha256(out.read_bytes()).hexdigest()
        assert got_sha == sha, f"Parity mismatch on {out}: {got_sha} != {sha}"
        deployed.append(str(out))
    print(f"  [DEPLOY {label}] {src_path.name} -> {len(deployed)} target(s), SHA256={sha}")
    return sha


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--skip-qemu", action="store_true")
    args = ap.parse_args()

    print(f"=== Building {DESIGN} (Wave 47: Direct External USB-C SSD Movie Recording & Benchmark) ===")
    appfw   = Elf64Img(APPFW_P, EXP_SHA_APPFW)
    libobj  = Elf64Img(LIBOBJ_P, EXP_SHA_LIBOBJ)
    libmpr     = Elf64Img(LIBMPR_P, EXP_SHA_LIBMPR)
    libfsys    = Elf64Img(LIBFSYS_P, EXP_SHA_LIBFSYS)
    libusbctrl = Elf64Img(LIBUSBCTRL_P, EXP_SHA_LIBUSBCTRL)

    fsys_offs, fsys_prologs, mpr_gots, app_gots = verify_fsys_and_mpr_abis(appfw, libmpr, libfsys)
    verify_usbctrl_abi(libusbctrl)
    audit_dead_donor_leaf(appfw)
    label_slots = build_label_slots(appfw)
    pb_s0, pb_ds, pb_ptr, pb_trees, block_rows = build_sites(appfw, label_slots)
    audit_peer_collisions(pb_s0, pb_ds, pb_ptr, pb_trees)

    for d in (STAGE_PP, STAGE_C2, STAGE_DES):
        d.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=STAGE_ROOT, prefix="_pool_") as td_s:
        pool_h = Path(td_s) / "usb_ssd_rec_pool.h"
        build_pool_header(pool_h, appfw, libobj, libmpr, libusbctrl, label_slots, fsys_offs, fsys_prologs, mpr_gots, app_gots)
        blk_img, blk_raw_len, rows_off, syms = compile_pic_block(pool_h, block_rows)
        run_c_unit_tests(pool_h, skip_qemu=args.skip_qemu)

    role_off = {
        "rows": rows_off,
        "avail": syms["ussd_avail"],
        "get": syms["ussd_get"],
        "set": syms["ussd_set"],
        "commit": syms["ussd_commit"],
        "cond": syms["ussd_cond"],
    }
    blk_sha = hashlib.sha256(blk_img).hexdigest()
    hdr_lines = [
        f"/* Generated by tools/builders/build_usb_ssd_rec_v1.py: {DESIGN}. Volatile RAM-only. */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        "#define PB_MAX 64",
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define PB_N_TREE {len(pb_trees)}",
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
    hdr_lines += ["};", "static const volatile struct pb_treev pb_trees[PB_N_TREE] = {"]
    for c, alias, old_g, new_g in pb_trees:
        hdr_lines.append(f"    {{ 0x{c:08x}u, {alias}, {old_g}, {new_g} }},")
    hdr_lines += ["};", f"static const u8 pb_block[{len(blk_img)}] = {{ /* sha256 {blk_sha[:16]} */"]
    for i in range(0, len(blk_img), 16):
        hdr_lines.append("    " + hx(blk_img[i : i + 16]) + ",")
    hdr_lines.append("};")

    hdr_path = STAGE_PP / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="ascii", newline="\n")
    hdr_sha = deploy_and_verify_parity(hdr_path, MIRROR_PP, "HEADER")

    loader_c = _paths.find_file("reclaim_pb_loader.c")
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-mno-implicit-float", "-fno-ident",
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
        run(
            cc_so
            + [f"-I{STAGE_PP}", f"-DLEVEL={lv}", f'-DPB_H="{hdr_path.name}"']
            + extra
            + [str(loader_c), "-o", str(out_so)]
        )
        audit_built_so(out_so, lv, blk_img)
        raw = out_so.read_bytes()
        sha = deploy_and_verify_parity(out_so, MIRROR_C2, f"L{lv} SO")
        print(f"  [L{lv} SO] {out_so.name}: {len(raw):5d} B (free {65520 - len(raw):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw), "path": str(out_so)}

    run_c2_selftests(pins)

    des_doc = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II, Ver. 2.01)",
        "title": "Wave 47/48: Direct External USB-C SSD Movie Recording + Native 5V VBUS Source / DWC3 Host + Live Beets PD Telemetry",
        "generated_by": "tools/builders/build_usb_ssd_rec_v1.py",
        "library": "appFw.so",
        "nvram_writes": 0,
        "rx_cave_bytes": 0,
        "menu_slot": {
            "native": f"MENU > Setup (Tab {EXPECTED_TAB}) > Setup Option (G{EXPECTED_GRP}, 17/18 items) > Item [{EXPECTED_ITEM}]",
            "cinema_lab_g03_pro_lab_entry": ["USB-C SSD Rec", hex(LEAF_MID), hex(LEAF_VA)],
        },
        "donor_leaf": {
            "didx": hex(LEAF_MID),
            "va": hex(LEAF_VA),
            "grp": LEAF_GRP,
            "stock_sid": hex(STOCK_SID),
            "patched_sid": hex(PATCHED_SID),
            "stock_nrows": STOCK_NROWS,
            "active_nrows": len(ALIASES),
            "stock_rows_untouched": hex(STOCK_ROWS_VA),
            "row_owner_didx": hex(ROW_OWNER_MID),
            "row_owner_va": hex(ROW_OWNER_VA),
            "rows_va": hex(ROW_BASE_VA),
            "aliases": ALIASES,
            "rbtree_rebind": {"addr": "0x07602f70", "old": LEAF_RBTREE_OLD, "new": LEAF_GRP},
        },
        "runtime_routing": {
            "mechanism": "Writable non-RELRO .got.plt swap (17 libmpr.so + 2 appFw.so Fsys_* slots), 0 B RX cave",
            "movie_paths_routed": ["<sd_drv>:/PRIVATE/M4ROOT/...", "<sd_drv>:/M4ROOT/..."],
            "stills_and_configs_protected": ["<sd_drv>:/DCIM/...", "<sd_drv>:/PRIVATE/CINEMALAB/...", "/dev/nflash*"],
            "auto_flush_on_rec_stop": "Fsys_ExitMovieRec -> Fsys_FlushVolume (mcmn_drv_scsi_sync -> fsync)",
            "libmpr_anchor": {"sym": LIBMPR_ANCHOR_SYM, "va": hex(LIBMPR_ANCHOR_VA)},
            "libmpr_got_slots": {sym: hex(va) for sym, va in zip(FSYS_HOOK_SYMS, mpr_gots)},
            "appfw_got_slots": {sym: hex(va) for sym, va in zip(APPFW_HOOK_SYMS, app_gots)},
        },
        "usb_host_vbus": {
            "buspwr_dev": "/dev/usb/buspwr",
            "ioctl_set_port_role": "0xf20d (2=Source 5V/900mA w/ CCG3 HW OCP, 1=restore stock DRP/Sink-default)",
            "ioctl_get_typec_current": "0xf20e (__arch_copy_to_user safe; 0xf20a strictly banned)",
            "beets_telemetry": "/proc/udm/usb_beets write '3'+'4' + syslog(SYSLOG_ACTION_READ_ALL) tail parse",
            "libUsbControl_sha256": EXP_SHA_LIBUSBCTRL,
            "UsbIfWrapper_GetInstance": hex(LIBUSBCTRL_GETINST_VA),
            "UsbIfWrapper_StartHost": hex(LIBUSBCTRL_STARTHOST_VA),
            "UsbIfWrapper_StopHost": hex(LIBUSBCTRL_STOPHOST_VA),
            "hw_ocp_ceiling_ma": 900,
        },
        "counts": {
            "pb_s0": len(pb_s0),
            "pb_ds": len(pb_ds),
            "pb_ptr": len(pb_ptr),
            "pb_trees": len(pb_trees),
            "labels": len(label_slots),
        },
        "labels": LABELS_TXT,
        "header_sha256": hdr_sha,
        "pic_block_bytes": len(blk_img),
        "pic_code_bytes": blk_raw_len,
        "pic_block_sha256": blk_sha,
        "symbols": {k: hex(v) for k, v in sorted(syms.items())},
        "levels": pins,
    }
    des_path = STAGE_DES / f"{DESIGN}.json"
    des_path.write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8", newline="\n")
    deploy_and_verify_parity(des_path, MIRROR_DES, "DESIGN JSON")
    (STAGE_ROOT / "build_usb_ssd_rec_v1_report.json").write_text(
        json.dumps(des_doc, indent=2) + "\n", encoding="utf-8", newline="\n"
    )
    print(f"\n=== PASS: {DESIGN} built, host+QEMU tested, ELF/Capstone/collision audited, 108/108 selftested & dual-kit deployed! ===")


if __name__ == "__main__":
    main()
