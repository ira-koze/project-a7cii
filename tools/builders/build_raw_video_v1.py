#!/usr/bin/env python3
"""Clean-Room Builder for Wave 34 Path A — True Continuous 24p Internal Bayer RAW Video
(`raw_video_cp_c2_v1` [L16/L17] + `raw_video_c2_v1` [L36/L37/L38], opt-in `--lab-raw-video`).

100% Volatile RAM-Only (0 NAND, 0 NVRAM, 0 paid Sony licenses, 0 B appFw.so RX cave):
  - CP Module (`raw_video_cp_c2_v1`, L16/L17):
      * Disjoint CP RX cave  : 0x00C2F5C0..0x00C2F7A0 (<= 480 B; actual 464 B Thumb-2)
      * Disjoint CP RW mbox  : 0x00116900..0x0011697F (128 B = 2 cache lines; 0 overlap across ALL CP modules!)
      * Hook 1 @ 0x004e2c7a  : SyncUtilityCamCore::SetParamL0 (aif_id=30 RdcL0 tap -> DmmCfg 0x0047 8-slot ring)
      * Hook 2 @ 0x004e2e48  : Post-EEController::SetParamL0 telemetry + IEEE 802.3 CRC-32 + Mode 1 auto-disarm
      * 5-state CP control   : 0=Off (100% stock passthrough), 1=Safe 1-Frame Silicon Gate Probe,
                               2=2.3K 3:2 Open Gate 12b 24p, 3=2.3K 16:9 Low-RS 12b 24p, 4=3.5K 16:9 LJ92 24p
  - AP Module (`raw_video_c2_v1`, L36/L37/L38):
      * Exclusive Ver. 2.01 dead donor leaf didx=0x0221 (VA 0x059D9FE8, grp=536, sid=0x06A2, 6 rows 2299..2304)
      * PB_N_PTR = 17 (5 leaf callbacks + 12 row cond/avail callbacks -> zero "currently disabled" greyouts!)
      * Zero-CP-CPU `/dev/pcidma` ioctl 0x40185001 multi-MB reader + pure-integer ARM64 NEON LJ92 compressor
      * Magic Lantern Video (.MLV v2.0) writer via strict 0-NAND `libInfraFsys.so` Fsys_* APIs (`/dev/mmca`/`/dev/mmcb` only)
      * Zero R_AARCH64_ABS64/RELATIVE, Section 1B 0 internal ASCII ptrs, 0 ADRP, 0 LSE, 0 FP-arith, lock-free get()
      * Stages all outputs into `.build_work/build_raw_video_v1/` (never mutates existing kit/repo files!).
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
import zlib
from pathlib import Path

import capstone as C

sys.dont_write_bytecode = True

_THIS = Path(__file__).resolve()


def _locate_repo_builders() -> Path:
    env_root = os.environ.get("A7CII_MOD_ROOT")
    if env_root:
        cand = Path(env_root) / "sony-a7cii-feature-research" / "tools" / "builders"
        if (cand / "_paths.py").is_file():
            return cand
    for p in (_THIS.parent, *_THIS.parents):
        for rel in (
            Path("_paths.py"),
            Path("tools/builders/_paths.py"),
            Path("sony-a7cii-feature-research/tools/builders/_paths.py"),
        ):
            cand = p / rel
            if cand.is_file():
                return cand.parent
    raise FileNotFoundError("Cannot locate sony-a7cii-feature-research/tools/builders/_paths.py")


_REPO_BUILDERS = _locate_repo_builders()
if str(_REPO_BUILDERS) not in sys.path:
    sys.path.insert(0, str(_REPO_BUILDERS))

import _paths  # noqa: E402
_paths.ensure_sys_paths()

CP_DESIGN = "raw_video_cp_c2_v1"
AP_DESIGN = "raw_video_c2_v1"
MAGIC     = 0x56574152  # 'RAWV'

PY        = _paths.PY
MOD_ROOT  = _paths.MOD_ROOT
REPO_ROOT = _paths.REPO_ROOT
KIT_TOOLS = _paths.UPSTREAM_TOOLS
KIT_HLP   = _paths.HELPER_DIR
COMMON_DIR = _paths.SRC_DIR

CPAPP_P   = _paths.CPAPP
APPFW_P   = _paths.APPFW
LIBOBJ_P  = _paths.LIBOBJ
LIBSC_P   = _paths.LIBSENCORE

STAGE_ROOT = _paths.work_dir("build_raw_video_v1")
STAGE_HLP  = STAGE_ROOT / "helper"
STAGE_PP   = STAGE_ROOT / "helper_pp"
STAGE_C2   = STAGE_ROOT / "helper_c2"
STAGE_DES  = STAGE_ROOT / "designs"

# Verified Ver. 2.01 firmware SHA-256 digests
EXP_CPAPP_SHA  = "f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428"
EXP_APPFW_SHA  = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
EXP_LIBOBJ_SHA = "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"

# =========================================================================
# Part 1 Constants: CP (`raw_video_cp_c2_v1`, cpapp-b.bin base 0x00108000)
# =========================================================================
CP_BASE        = 0x00108000
CP_RX_BASE     = 0x00C2F5C0
CP_RX_LIMIT    = 0x00C2F8C0  # 768 B hard ceiling (well below og_multi_cp_w15 @ 0x00C2FC40)
CP_MBOX_BASE   = 0x00116900  # 128 B Strongly-Ordered RW scratch (0x00116900..0x0011697F)
CP_MBOX_BYTES  = 128

CP_HOOK1_VA    = 0x004E2C7A  # SyncUtilityCamCore::SetParamL0 (ldr.w r0, [sb, #0x70])
CP_HOOK1_STOCK = bytes.fromhex("d9f87000")
CP_HOOK2_VA    = 0x004E2E48  # Post-EEController::SetParamL0 (add.w r0, sb, #0x548)
CP_HOOK2_STOCK = bytes.fromhex("09f5a960")
CP_SETAIF_VA   = 0x0012D660  # CamCore::setAif_RawOut guard anchor

# Co-resident flagship CP modules that MUST have 0 overlap on our CP RX cave (0x00C2F5C0..0x00C2F7A0)!
# Standalone mutually-exclusive sensor modes (ff60p_*, sq240p_cp, og30p/scope30p/gate3/120p/hfr/og57/ogan69/outsz2560/legacy og_multi_cp)
# share the opt-in 0x00C2F5C0..0x00C2FC38 tail by design, while STILL having 0 overlap on our 0x00116900..7F mailbox and SetParamL0 hooks!
CP_CORESIDENT_STRICT = {
    "expected_words_og_multi_cp_w15_c2_v1.h",
    "expected_words_og_multi_cp_pal_w15_c2_v1.h",
    "expected_words_evffill_c2_v1.h",
    "expected_words_lcdfill_c2_v1.h",
    "expected_words_xpan_cp_c2_v1.h",
    "expected_words_af_spot_custom_cp_c2_v1.h",
    "expected_words_focusmap_og_c2_v1.h",
    "expected_words_cineei_cp_c2_v1.h",
    "expected_words_highfps_scope_cp_c2_v1.h",
    "expected_words_og_multi_cp_pal_c2_v1.h",
}

# =========================================================================
# Part 2 Constants: AP (`raw_video_c2_v1`, appFw.so exclusive donor leaf)
# =========================================================================
# Wave 40 Verified Ver. 2.01 Radio-List Donor Leaf 0x0296 (0x05A9E208, scr=0x02E1/0x04B7, +0x70=0x01BF20E0, +0xBC=0x0B81)
# Borrowed 6 orphan rows from dead leaf 0x01A9 r[12..17] (0x0599F458, aliases 1462..1467, RB-tree 416->653)
LEAF_VA         = 0x05A9E208
LEAF_MID        = 0x0296
LEAF_GRP        = 653
LEAF_SID        = 0x06F6
STOCK_NROWS     = 2
STOCK_ROWS_VA   = 0x05A67BD8
ROW_OWNER_MID   = 0x01A9
ROW_OWNER_VA    = 0x05A5A608
LEAF_RBTREE_OLD = 416
ROW_BASE_VA     = 0x0599F458
ROW_BYTES       = 0xB8
ALIASES         = [1462, 1463, 1464, 1465, 1466, 1467]
DATA_WORDS      = 32
FORBIDDEN_HIJACK_DIDX = {
    0x001E, 0x0024, 0x002A, 0x0054, 0x007F, 0x00FC, 0x01A7, 0x01BD, 0x0221, 0x0238, 0x040C,
}

LABELS_TXT = [
    "RAW Video Lab",        # Leaf title (+0x00 / +0x0C)
    "Off",                  # Row 0 (alias 2299): mode 0
    "Silicon Probe (1f)",   # Row 1 (alias 2300): mode 1
    "2.3K OG 12b 24p",      # Row 2 (alias 2301): mode 2
    "2.3K 16:9 12b 24p",    # Row 3 (alias 2302): mode 3
    "3.5K LJ92 24p",        # Row 4 (alias 2303): mode 4
    "Probe Report Toast",   # Row 5 (alias 2304): instant diagnostic toast
]

APPFW_DLSYM            = 0x0165E810
APPFW_DLSYM_GOT        = 0x05BC1C10
APPFW_SYSMODE_FN       = 0x0285F040
APPFW_SYSMODE_OFF      = 0x07E5D428
APPFW_STILL_STAT_FN    = 0x0285F25C
APPFW_STILL_STAT_OFF   = 0x07E5D5F8
APPFW_NTSC_PAL_FN      = 0x0287ABD8
APPFW_NTSC_PAL_OFF     = 0x07E82C90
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

LIBSC_ALLOC            = 0x0000EDA0
LIBSC_FREE             = 0x0000EFA4
LIBSC_CCACHE           = 0x00013B9C
LIBSC_XFER             = 0x00013D90

LSE_PREFIXES = (
    "cas", "swp", "ldadd", "ldclr", "ldeor", "ldset",
    "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset",
    "stsmax", "stsmin", "stumax", "stumin",
)
FP_ARITH_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
    "fneg", "fabs", "fsqrt", "fcmp", "fccmp", "fcsel", "fcvt", "scvtf", "ucvtf",
    "frint", "fmin", "fmax", "fmla", "fmls",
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


def run(cmd: list[str], cwd: Path | None = None) -> str:
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, env=env)
    if r.returncode != 0:
        raise RuntimeError(f"Command failed ({r.returncode}): {' '.join(cmd)}\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}")
    return r.stdout


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    return hx(b + b"\x00" * (16 - len(b)))


def fmt_u32(ws: list[int]) -> str:
    return ", ".join(f"0x{w:08x}u" for w in ws)


def encode_thumb2_bw(src_va: int, dst_va: int) -> bytes:
    """Encode ARMv7-R Thumb-2 unconditional wide branch `b.w dst_va` from `src_va`."""
    delta = dst_va - (src_va + 4)
    assert (delta & 1) == 0 and -16777216 <= delta <= 16777214, f"b.w out of range: {delta}"
    s  = (delta >> 24) & 1
    i1 = (delta >> 23) & 1
    i2 = (delta >> 22) & 1
    j1 = (~(i1 ^ s)) & 1
    j2 = (~(i2 ^ s)) & 1
    imm10 = (delta >> 12) & 0x3FF
    imm11 = (delta >> 1) & 0x7FF
    hw1 = 0xF000 | (s << 10) | imm10
    hw2 = 0x9000 | (j1 << 13) | (j2 << 11) | imm11
    return struct.pack("<HH", hw1, hw2)


class Elf64Img:
    """Minimal pure-Python ELF64 AArch64 inspector (loads PT_LOAD, RELRO, RELA)."""
    def __init__(self, path: Path, exp_sha: str | None = None):
        self.path = path
        self.buf = path.read_bytes()
        self.sha = hashlib.sha256(self.buf).hexdigest()
        if exp_sha:
            assert self.sha == exp_sha, f"{path.name} SHA mismatch: {self.sha} != {exp_sha}"
        assert self.buf[:5] == b"\x7fELF\x02" and self.buf[5] == 1
        e_phoff, e_shoff = struct.unpack_from("<QQ", self.buf, 0x20)
        e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", self.buf, 0x36)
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
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            _, st, _, _, so, ss, _, _, _, se = struct.unpack_from("<IIQQQQIIQQ", self.buf, sh)
            if st == 4 and ss:
                step = se or 24
                for off in range(so, so + ss, step):
                    r_off, r_info, r_add = struct.unpack_from("<QQq", self.buf, off)
                    if (r_info & 0xFFFFFFFF) == 1027:
                        self.relative[r_off] = r_add & 0xFFFFFFFFFFFFFFFF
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

    def in_relro(self, va: int, ln: int) -> bool:
        return self.relro is not None and self.relro[0] <= va and va + ln <= self.relro[1]

    def rw_delta(self, va: int) -> int:
        for lo, hi, po, dlt, _, _ in self.loads:
            if lo <= va < hi:
                return dlt
        raise KeyError(f"No PT_LOAD for 0x{va:x}")


# =========================================================================
# Part 1: CP Module Builder (`raw_video_cp_c2_v1`, L16/L17)
# =========================================================================
def parse_elf32_syms(elf_bytes: bytes, names: set[str]) -> dict[str, int]:
    e_shoff = struct.unpack_from("<I", elf_bytes, 0x20)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x2E)
    shstr_off = struct.unpack_from("<I", elf_bytes, e_shoff + e_shstr * e_shent + 16)[0]
    syms = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, _, sh_off, sh_sz, sh_link = struct.unpack_from("<7I", elf_bytes, sh)
        if sh_type == 2:  # SHT_SYMTAB
            str_off = struct.unpack_from("<I", elf_bytes, e_shoff + sh_link * e_shent + 16)[0]
            for off in range(sh_off, sh_off + sh_sz, 16):
                st_name, st_val, _, _, _, _ = struct.unpack_from("<IIIBBH", elf_bytes, off)
                snm = elf_bytes[str_off + st_name : elf_bytes.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in names:
                    syms[snm] = st_val & ~1
    return syms


def verify_cp_oracle(cp_buf: bytes, cave_bin: bytes, syms: dict[str, int]):
    """Run all 5 concrete ARMv7-R CP Oracle tests using cp_oracle.ARMv7ROracleSim."""
    import cp_oracle  # from builders/_paths.ensure_sys_paths()

    hook_vsync = syms["rawv_cp_hook_vsync"]
    hook_done  = syms["rawv_cp_hook_done"]
    assert hook_vsync == CP_RX_BASE, f"hook_vsync 0x{hook_vsync:x} != 0x{CP_RX_BASE:x}"

    def run_until(sim, targets, max_steps=4000):
        for _ in range(max_steps):
            if (sim.regs[15] & ~1) in targets:
                return sim.regs[15] & ~1
            sim.step()
        raise AssertionError(f"CP Oracle exceeded {max_steps} steps @ PC=0x{sim.regs[15]:08x}")

    def make_sim():
        cp_ram = bytearray(cp_buf) + bytearray(max(0, 0x02800000 - CP_BASE - len(cp_buf)))
        sim = cp_oracle.ARMv7ROracleSim(cp_ram)
        sim.thumb = True
        sim.it_conds = []
        sim.write_bytes_raw(CP_RX_BASE, cave_bin)
        sim.invalidate_cache()
        # Map fake DmmCfg 0x0047 idle unit object @ 0x01C00000 via free-list table @ 0x01C01000
        sim.write_u32(0x01A8C0CC, 0x01C01000)
        sim.write_u32(0x01C01000 + 0x47 * 8, 0x01C00000)
        sim.write_bytes_raw(0x01C00000 + 0x02, struct.pack("<H", 0x0000))  # flags: undivided
        sim.write_u32(0x01C00000 + 0x04, 0x00000001)  # mask: CP LPDDR4 Bank 1
        sim.write_u32(0x01C00000 + 0x08, 0x00000000)  # base_lo
        sim.write_u32(0x01C00000 + 0x0C, 0x00000008)  # base_hi (0x08_xxxxxxxx)
        sim.write_u32(0x01C00000 + 0x10, 0x30000000)  # rel_offset -> phys_lo=0x30000000
        sim.write_u32(0x01C00000 + 0x14, 0x14D00000)  # 333 MiB
        sim.write_u32(0x01C00000 + 0x24, 0x00000047)  # key 0x0047
        sim.write_u32(0x01C00000 + 0x28, 0x00000000)  # owner = 0 (idle)
        sim.write_u32(0x01C00000 + 0x44, 0x00000000)  # next = NULL
        sim.write_u32(0x01A6A7E0, 0x12345678)         # CP monotonic timer
        sim.write_u32(0x01D00070, 0xFFFFFFFF)         # [sb+0x70] = 0xFFFFFFFF (no stock rawOut)
        sim.write_u32(0xF3411380, 0x00000000)         # aif[30] HW reg idle (bit 0 == 0)
        return sim

    def init_mbox(sim, mode, enc=0, slot_count=8, slot_stride=0x800000):
        sim.write_bytes_raw(CP_MBOX_BASE, b"\x00" * CP_MBOX_BYTES)
        sim.write_u32(CP_MBOX_BASE + 0x00, MAGIC)
        sim.write_u32(CP_MBOX_BASE + 0x04, 1)
        sim.write_u32(CP_MBOX_BASE + 0x08, mode)
        sim.write_u32(CP_MBOX_BASE + 0x0C, enc)
        sim.write_u32(CP_MBOX_BASE + 0x10, 0)
        sim.write_u32(CP_MBOX_BASE + 0x14, slot_count)
        sim.write_u32(CP_MBOX_BASE + 0x18, slot_stride)
        sim.write_u32(CP_MBOX_BASE + 0x1C, 0)           # rd_seq
        sim.write_u32(CP_MBOX_BASE + 0x30, 0xFFFFFFFF)  # active_slot

    def run_hook1(sim):
        sp = 0x01E00000
        sim.regs = [0] * 16
        sim.regs[9]  = 0x01D00000  # sb
        sim.regs[13] = sp
        sim.regs[15] = hook_vsync
        sim.thumb = True
        sim.it_conds = []
        sim.write_u32(sp + 0x20, 0)
        pc = run_until(sim, {0x004E2C7E, 0x004E2CE0}, max_steps=40000)
        return pc, sp

    def run_hook2(sim, sp, ee_ret, width, height):
        rawout = sp + 0x270
        sim.write_u32(sp + 0x2C, rawout)
        sim.write_bytes_raw(rawout + 0x04, struct.pack("<HH", width, height))
        sim.regs[1]  = ee_ret
        sim.regs[9]  = 0x01D00000
        sim.regs[13] = sp
        sim.regs[15] = hook_done
        sim.thumb = True
        sim.it_conds = []
        pc = run_until(sim, {0x004E2E4C}, max_steps=4000)
        assert pc == 0x004E2E4C
        assert sim.regs[0] == 0x01D00548, "Displaced add.w r0, sb, #0x548 must match!"

    # Test 1: Mode 0 (Off) -> 100% stock transparent passthrough
    sim = make_sim()
    init_mbox(sim, mode=0)
    pc, _ = run_hook1(sim)
    assert pc == 0x004E2C7E and sim.regs[0] == 0xFFFFFFFF and sim.regs[5] == 0

    # Test 2: Mode 1 (Safe 1-Frame Silicon Gate Probe) -> auto-resolves 0x0047, bit-exact CRC-32, auto-disarms
    sim = make_sim()
    init_mbox(sim, mode=1, enc=0, slot_count=1, slot_stride=0x800000)
    pc, sp = run_hook1(sim)
    assert pc == 0x004E2CE0 and sim.regs[5] == sp + 0x270 and sim.read_u32(sp + 0x20) == 1
    assert sim.read_u32(sp + 0x298) == 0x30000000 and sim.read_u32(sp + 0x29C) == 0x00000008
    run_hook2(sim, sp, ee_ret=0, width=2334, height=1314)
    exp_crc = zlib.crc32(struct.pack("<6I", 2334, 1314, 16, 4668, 0x30000000, 1)) & 0xFFFFFFFF
    assert sim.read_u32(CP_MBOX_BASE + 0x40) == 1          # wr_seq
    assert sim.read_u32(CP_MBOX_BASE + 0x48) == 2334       # width
    assert sim.read_u32(CP_MBOX_BASE + 0x4C) == 1314       # height
    assert sim.read_u32(CP_MBOX_BASE + 0x50) == 16         # bpp
    assert sim.read_u32(CP_MBOX_BASE + 0x54) == 4668       # line_stride
    assert sim.read_u32(CP_MBOX_BASE + 0x60) == 1          # otf_ok
    assert sim.read_u32(CP_MBOX_BASE + 0x68) == exp_crc    # bit-exact IEEE 802.3 CRC-32
    assert sim.read_u32(CP_MBOX_BASE + 0x2C) == 1          # probe_done
    assert sim.read_u32(CP_MBOX_BASE + 0x08) == 0          # auto-disarmed mode=0!

    # Test 3: Mode 2 (2.3K OG 12b) -> 8-slot ring fill, 9th frame drop backpressure, AP drain & wrap
    sim = make_sim()
    init_mbox(sim, mode=2, enc=7, slot_count=8, slot_stride=0x800000)
    for f in range(8):
        pc, sp = run_hook1(sim)
        assert pc == 0x004E2CE0 and sim.read_u32(sp + 0x298) == 0x30000000 + f * 0x800000
        assert sim.read_u32(sp + 0x2E8) == 7
        run_hook2(sim, sp, ee_ret=0, width=2334, height=1558)
    assert sim.read_u32(CP_MBOX_BASE + 0x40) == 8 and sim.read_u32(CP_MBOX_BASE + 0x54) == 3504
    pc, sp = run_hook1(sim)
    assert pc == 0x004E2C7E and sim.read_u32(CP_MBOX_BASE + 0x44) == 1  # dropped cleanly, 0 stall!
    sim.write_u32(CP_MBOX_BASE + 0x1C, 2)  # AP drains 2 slots
    pc, sp = run_hook1(sim)
    assert pc == 0x004E2CE0 and sim.read_u32(sp + 0x298) == 0x30000000  # wrapped back to slot 0!

    # Test 4: Stills safety (DmmCfg 0x0047 flags |= 1 divided) -> ERR_POOL_BUSY + passthrough
    sim = make_sim()
    sim.write_bytes_raw(0x01C00000 + 0x02, struct.pack('<H', 0x0001))
    init_mbox(sim, mode=2, enc=7, slot_count=8, slot_stride=0x800000)
    pc, _ = run_hook1(sim)
    assert pc == 0x004E2C7E and sim.read_u32(CP_MBOX_BASE + 0x6C) == 1  # RAWV_ERR_POOL_BUSY

    # Test 5: EEController::SetParamL0 non-zero error -> fail-closed otf_ok=0 + auto-disarm
    sim = make_sim()
    init_mbox(sim, mode=2, enc=7, slot_count=8, slot_stride=0x800000)
    pc, sp = run_hook1(sim)
    assert pc == 0x004E2CE0
    run_hook2(sim, sp, ee_ret=0x80000005, width=2334, height=1558)
    assert sim.read_u32(CP_MBOX_BASE + 0x60) == 0          # otf_ok == 0
    assert sim.read_u32(CP_MBOX_BASE + 0x08) == 0          # auto-disarmed!
    assert sim.read_u32(CP_MBOX_BASE + 0x6C) == 0x80000005 # err recorded

    # Test 6: Auto-scaling when 8 * 48 MiB > 333 MiB (shrinks cleanly 8 -> 4 slots = 192 MiB <= 333 MiB!)
    #         AND single-slot OOB (350 MiB > 333 MiB) -> ERR_BAD_CFG + passthrough!
    sim = make_sim()
    init_mbox(sim, mode=2, enc=7, slot_count=8, slot_stride=0x03000000)
    pc, _ = run_hook1(sim)
    assert pc == 0x004E2CE0 and sim.read_u32(CP_MBOX_BASE + 0x14) == 4  # auto-scaled 8 -> 4 slots!

    sim = make_sim()
    init_mbox(sim, mode=2, enc=7, slot_count=8, slot_stride=0x15E00000)  # 350 MiB > 333 MiB
    pc, _ = run_hook1(sim)
    assert pc == 0x004E2C7E and sim.read_u32(CP_MBOX_BASE + 0x6C) == 2  # RAWV_ERR_BAD_CFG

    # Test 7: u32 multiply-overflow trap (8 * 0x20000001 wraps u32 to 8 < 333 MiB!) -> ERR_BAD_CFG + passthrough!
    sim = make_sim()
    init_mbox(sim, mode=2, enc=7, slot_count=8, slot_stride=0x20000001)
    pc, _ = run_hook1(sim)
    assert pc == 0x004E2C7E and sim.read_u32(CP_MBOX_BASE + 0x6C) == 2  # RAWV_ERR_BAD_CFG

    # Test 8: Mode 1 Probe oversized single slot (> 333 MiB) -> ERR_BAD_CFG + passthrough!
    sim = make_sim()
    init_mbox(sim, mode=1, enc=0, slot_count=1, slot_stride=0x15000000)
    pc, _ = run_hook1(sim)
    assert pc == 0x004E2C7E and sim.read_u32(CP_MBOX_BASE + 0x6C) == 2  # RAWV_ERR_BAD_CFG

    # Test 9: EXACT live CXD90057 Ver. 2.01 Movie DMM layout!
    # 0x0047 subdivided; 0x0039 hop0 subdivided -> hop1 owned -> hop2 IDLE @ 0x28200000+0x06600000=0x2E800000 (102 MiB).
    # Then mid-recording Sony allocates hop2 (owner=1) -> next VSYNC MUST fail closed with ERR_POOL_BUSY!
    sim = make_sim()
    sim.write_bytes_raw(0x01C00000 + 0x02, struct.pack("<H", 0x0001))
    sim.write_u32(0x01C00000 + 0x08, 0x21C00000)
    sim.write_u32(0x01C00000 + 0x10, 0x00000000)
    sim.write_u32(0x01C01000 + 0x39 * 8, 0x01C00100)
    for va, fl, own, blo, roff, nxt in (
        (0x01C00100, 1, 0,      0x21C00000, 0x00000000, 0x01C00180),
        (0x01C00180, 0, 0x1234, 0x28200000, 0x00000000, 0x01C00200),
        (0x01C00200, 0, 0,      0x28200000, 0x06600000, 0x00000000),
    ):
        sim.write_bytes_raw(va + 0x02, struct.pack("<H", fl))
        sim.write_u32(va + 0x04, 0x00000001)
        sim.write_u32(va + 0x08, blo)
        sim.write_u32(va + 0x0C, 0x00000008)
        sim.write_u32(va + 0x10, roff)
        sim.write_u32(va + 0x14, 0x06600000)
        sim.write_u32(va + 0x24, 0x00000039)
        sim.write_u32(va + 0x28, own)
        sim.write_u32(va + 0x44, nxt)
    init_mbox(sim, mode=2, enc=7, slot_count=8, slot_stride=0x600000)
    pc, sp = run_hook1(sim)
    assert pc == 0x004E2CE0
    assert sim.read_u32(CP_MBOX_BASE + 0x20) == 0x2E800000
    assert sim.read_u32(CP_MBOX_BASE + 0x24) == 0x00000008
    assert sim.read_u32(CP_MBOX_BASE + 0x28) == 0x06600000
    assert sim.read_u32(CP_MBOX_BASE + 0x78) == 0x01C00200
    assert sim.read_u32(CP_MBOX_BASE + 0x7C) == 0x00000039
    assert sim.read_u32(sp + 0x298) == 0x2E800000
    run_hook2(sim, sp, ee_ret=0, width=2334, height=1314)
    sim.write_u32(0x01C00200 + 0x28, 0x00000001)  # live Stills allocation!
    pc, _ = run_hook1(sim)
    assert pc == 0x004E2C7E and sim.read_u32(CP_MBOX_BASE + 0x6C) == 1  # live re-check fails closed!

    # Test 10: Full 0x900 scanner finds silicon-proven 0x02ac (27 MiB @ 0x08_36900000) when 0x47/0x39/0x0f busy,
    #          and auto-scales 2.3K 8x6 MiB -> 4x6 MiB (24 MiB <= 27 MiB)!
    sim = make_sim()
    sim.write_bytes_raw(0x01C00000 + 0x02, struct.pack("<H", 0x0001))
    sim.write_u32(0x01C01000 + 0x02AC * 8, 0x01C00300)
    sim.write_bytes_raw(0x01C00300 + 0x02, struct.pack("<H", 0x0000))
    sim.write_u32(0x01C00300 + 0x04, 0x00000001)
    sim.write_u32(0x01C00300 + 0x08, 0x21C00000)
    sim.write_u32(0x01C00300 + 0x0C, 0x00000008)
    sim.write_u32(0x01C00300 + 0x10, 0x14D00000)  # -> 0x08_36900000!
    sim.write_u32(0x01C00300 + 0x14, 0x01B00000)  # 27 MiB!
    sim.write_u32(0x01C00300 + 0x24, 0x000002AC)
    sim.write_u32(0x01C00300 + 0x28, 0x00000000)
    sim.write_u32(0x01C00300 + 0x44, 0x00000000)
    init_mbox(sim, mode=2, enc=7, slot_count=8, slot_stride=0x600000)
    for f in range(4):
        pc, sp = run_hook1(sim)
        assert pc == 0x004E2CE0 and sim.read_u32(sp + 0x298) == 0x36900000 + f * 0x600000
        run_hook2(sim, sp, ee_ret=0, width=2334, height=1314)
    assert sim.read_u32(CP_MBOX_BASE + 0x7C) == 0x000002AC
    assert sim.read_u32(CP_MBOX_BASE + 0x14) == 4  # auto-scaled 8 -> 4 slots!
    pc, _ = run_hook1(sim)
    assert pc == 0x004E2C7E and sim.read_u32(CP_MBOX_BASE + 0x44) == 1  # 5th frame drops cleanly!

    # Test 11: PROBE_1F on 27 MiB 0x02ac clamps 64M->27M and SUCCEEDS on 2.3K (0x0ae0),
    #          but REFUSES 7K (0x0880) with ERR_SENSOR_BIG (8) to prevent DMA overrun!
    sim.write_u32(0x018AEB8C, 0x01C00800)
    sim.write_u32(0x01C00800 + 0x534, 0x0880)  # 7K active!
    init_mbox(sim, mode=1, enc=7, slot_count=1, slot_stride=0x04000000)
    pc, _ = run_hook1(sim)
    assert pc == 0x004E2C7E and sim.read_u32(CP_MBOX_BASE + 0x6C) == 8  # ERR_SENSOR_BIG!
    sim.write_u32(0x01C00800 + 0x534, 0x0AE0)  # 2.3K 120p active!
    init_mbox(sim, mode=1, enc=7, slot_count=1, slot_stride=0x04000000)
    pc, sp = run_hook1(sim)
    assert pc == 0x004E2CE0 and sim.read_u32(CP_MBOX_BASE + 0x18) == 0x01B00000  # clamped cleanly to 27 MiB!

    # Test 12: Tiny 4 MiB pool -> ERR_POOL_BUSY (1) WITH pool_bytes=4 MiB & dmm_key=0x3c2 diagnostics!
    sim = make_sim()
    sim.write_bytes_raw(0x01C00000 + 0x02, struct.pack("<H", 0x0001))
    sim.write_u32(0x01C01000 + 0x03C2 * 8, 0x01C00300)
    sim.write_bytes_raw(0x01C00300 + 0x02, struct.pack("<H", 0x0000))
    sim.write_u32(0x01C00300 + 0x04, 0x00000001)
    sim.write_u32(0x01C00300 + 0x08, 0x00000000)
    sim.write_u32(0x01C00300 + 0x0C, 0x00000008)
    sim.write_u32(0x01C00300 + 0x10, 0x14200000)
    sim.write_u32(0x01C00300 + 0x14, 0x00400000)  # 4 MiB < 6 MiB minimum
    sim.write_u32(0x01C00300 + 0x24, 0x000003C2)
    sim.write_u32(0x01C00300 + 0x28, 0x00000000)
    sim.write_u32(0x01C00300 + 0x44, 0x00000000)
    init_mbox(sim, mode=2, enc=7, slot_count=8, slot_stride=0x600000)
    pc, _ = run_hook1(sim)
    assert pc == 0x004E2C7E and sim.read_u32(CP_MBOX_BASE + 0x6C) == 1
    assert sim.read_u32(CP_MBOX_BASE + 0x28) == 0x00400000 and sim.read_u32(CP_MBOX_BASE + 0x7C) == 0x03C2

    # Test 13: Wave 54.5 Continuous RawOut anti-0x2a06 suite:
    #   (a) cooldown_reload=1 forces 1 clean RawOut=NULL passthrough VSYNC after every captured frame
    #   (b) live AIF30 busy bit (0xF3411380 & 1) skips cleanly with 0 error & 0 disarm until idle
    #   (c) transient 0x2a06 in hook_done increments drop_cnt, sets cooldown=3, and keeps mode=2 armed!
    sim = make_sim()
    init_mbox(sim, mode=2, enc=0, slot_count=8, slot_stride=0x800000)
    sim.write_u32(CP_MBOX_BASE + 0x3C, 1)  # cooldown_reload = 1
    pc, sp = run_hook1(sim)
    assert pc == 0x004E2CE0 and sim.read_u32(sp + 0x2E8) == 0  # Frame 0 captured (encType=0)
    run_hook2(sim, sp, ee_ret=0, width=2368, height=1322)
    assert sim.read_u32(CP_MBOX_BASE + 0x40) == 1 and sim.read_u32(CP_MBOX_BASE + 0x54) == 4736
    assert sim.read_u32(CP_MBOX_BASE + 0x38) == 1  # cooldown armed!
    pc, _ = run_hook1(sim)
    assert pc == 0x004E2C7E and sim.read_u32(CP_MBOX_BASE + 0x38) == 0 and sim.read_u32(CP_MBOX_BASE + 0x6C) == 0  # passthrough!
    # Now simulate AIF30 still busy (bit 0 == 1): MUST pass through cleanly with 0 error!
    sim.write_u32(0xF3411380, 0x00000001)
    pc, _ = run_hook1(sim)
    assert pc == 0x004E2C7E and sim.read_u32(CP_MBOX_BASE + 0x6C) == 0 and sim.read_u32(CP_MBOX_BASE + 0x08) == 2
    # AIF30 finishes (bit 0 == 0) -> Frame 1 captures cleanly into Slot 1!
    sim.write_u32(0xF3411380, 0x00000000)
    pc, sp = run_hook1(sim)
    assert pc == 0x004E2CE0 and sim.read_u32(sp + 0x298) == 0x30800000
    # Simulate transient 0x2a06 on Frame 1 -> self-heals (drop_cnt=1, cooldown=3, mode STILL 2, err STILL 0)!
    run_hook2(sim, sp, ee_ret=0x2a06, width=2368, height=1322)
    assert sim.read_u32(CP_MBOX_BASE + 0x08) == 2 and sim.read_u32(CP_MBOX_BASE + 0x6C) == 0
    assert sim.read_u32(CP_MBOX_BASE + 0x44) == 1 and sim.read_u32(CP_MBOX_BASE + 0x38) == 3
    print(f"  [CP ORACLE] 13/13 ARMv7-R concrete tests PASSED (CRC-32=0x{exp_crc:08x}, 0x900 scanner, 0x02ac auto-scale, AIF30 busy + cooldown + 0x2a06 self-heal)!")


def audit_cp_peer_collisions(final_words: list[tuple[int, bytes, bytes]]):
    """Audit 0 overlap of our CP hooks, RX cave (vs co-resident CP), and 128 B RW mailbox (vs ALL CP!)."""
    our_hook_bytes = set()
    our_cave_bytes = set()
    for va, _, _ in final_words:
        rng = range(va, va + 4)
        if CP_RX_BASE <= va < CP_RX_LIMIT:
            our_cave_bytes.update(rng)
        else:
            our_hook_bytes.update(rng)
    our_mbox_bytes = set(range(CP_MBOX_BASE, CP_MBOX_BASE + CP_MBOX_BYTES))

    seen = set()
    scanned = 0
    collisions = []
    for d in (KIT_HLP, _paths.HELPER_PP_DIR, REPO_ROOT / ".build_work"):
        if not d.exists():
            continue
        for hp in sorted(d.rglob("expected_words_*.h")):
            if hp.name == f"expected_words_{CP_DESIGN}.h" or hp.name in seen:
                continue
            seen.add(hp.name)
            txt = hp.read_text(encoding="utf-8", errors="replace")
            if "ram_words" not in txt:
                continue
            scanned += 1
            for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*\{[^}]+\}\s*,\s*\{[^}]+\}\s*\}", txt):
                va = int(m.group(1), 16)
                for b in range(va, va + 4):
                    if b in our_mbox_bytes:
                        collisions.append((hp.name, f"0x{va:08x}", "CP RW MBOX 0x00116900..7F"))
                        break
                    if b in our_hook_bytes:
                        collisions.append((hp.name, f"0x{va:08x}", "SetParamL0 hook"))
                        break
                    if b in our_cave_bytes and hp.name in CP_CORESIDENT_STRICT:
                        collisions.append((hp.name, f"0x{va:08x}", "CP RX cave vs co-resident flagship"))
                        break
    assert not collisions, f"CP COLLISIONS: {collisions}"
    print(f"  [CP COLLISION] 0 collisions across {scanned} existing CP modules (0x00116900..7F disjoint from ALL {scanned}!)")


def build_cp_module() -> dict:
    print(f"\n=== [Part 1] Building CP Module: {CP_DESIGN} (L16/L17) ===")
    cp_buf = CPAPP_P.read_bytes()
    cp_sha = hashlib.sha256(cp_buf).hexdigest()
    assert cp_sha == EXP_CPAPP_SHA, f"cpapp-b.bin SHA mismatch: {cp_sha}"

    # Verify verbatim Ver. 2.01 stock bytes at both hook sites & setAif_RawOut guard
    h1_off = CP_HOOK1_VA - CP_BASE
    h2_off = CP_HOOK2_VA - CP_BASE
    assert cp_buf[h1_off : h1_off + 4] == CP_HOOK1_STOCK, "Hook 1 stock bytes mismatch"
    assert cp_buf[h2_off : h2_off + 4] == CP_HOOK2_STOCK, "Hook 2 stock bytes mismatch"
    cave_off = CP_RX_BASE - CP_BASE
    assert all(b == 0 for b in cp_buf[cave_off : cave_off + (CP_RX_LIMIT - CP_RX_BASE)]), "CP RX cave not zero in stock"

    tramp_s = COMMON_DIR / "raw_video_cp_tramps.S"
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        ld_p = td / "cp_tramps.ld"
        ld_p.write_text(f"""
ENTRY(rawv_cp_hook_vsync)
PROVIDE(ret_setparam_passthrough = 0x004e2c7f);
PROVIDE(ret_setparam_rawout   = 0x004e2ce1);
PROVIDE(ret_setparam_done     = 0x004e2e4d);
SECTIONS {{
    . = 0x{CP_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.rawv_cp))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.ARM.*) *(.comment) *(.note*) }}
}}
""", encoding="ascii")
        obj_p = td / "tramp.o"
        elf_p = td / "tramp.elf"
        bin_p = td / "tramp.bin"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r7", "-mthumb",
             "-c", str(tramp_s), "-o", str(obj_p)])
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r7", "-mthumb",
             "-nostdlib", f"-Wl,-T,{ld_p}", "-Wl,--build-id=none",
             str(obj_p), "-o", str(elf_p)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])
        syms = parse_elf32_syms(elf_p.read_bytes(), {"rawv_cp_hook_vsync", "rawv_cp_hook_done"})
        cave_bin = bin_p.read_bytes()

    assert len(cave_bin) <= (CP_RX_LIMIT - CP_RX_BASE), f"CP RX cave overflow: {len(cave_bin)} B > {CP_RX_LIMIT - CP_RX_BASE} B"
    cave_padded = cave_bin + b"\x00" * ((-len(cave_bin)) % 4)
    # Capstone Thumb-2 verification (exclude trailing 28-byte literal pool: 7 words)
    md_t = C.Cs(C.CS_ARCH_ARM, C.CS_MODE_THUMB | C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md_t.disasm(cave_padded[:-28], CP_RX_BASE))
    assert sum(i.size for i in insns) == len(cave_padded) - 28, "Undecoded Thumb-2 bytes in CP cave"
    print(f"  [CP ASM] {len(cave_padded)} B <= {CP_RX_LIMIT - CP_RX_BASE} B ({len(insns)} Thumb-2 insns; "
          f"vsync=0x{syms['rawv_cp_hook_vsync']:08x}, done=0x{syms['rawv_cp_hook_done']:08x})")

    verify_cp_oracle(cp_buf, cave_padded, syms)

    # Patch mutable copy of CP image to emit aligned 4-byte ram_words cleanly (handles halfword-aligned 0x004e2c7a!)
    patched = bytearray(cp_buf)
    patched[cave_off : cave_off + len(cave_padded)] = cave_padded
    bw1 = encode_thumb2_bw(CP_HOOK1_VA, syms["rawv_cp_hook_vsync"])
    bw2 = encode_thumb2_bw(CP_HOOK2_VA, syms["rawv_cp_hook_done"])
    patched[h1_off : h1_off + 4] = bw1
    patched[h2_off : h2_off + 4] = bw2

    final_words = []
    # Emit cave words first, hook words last (so hooks only activate after cave is 100% written!)
    for off in range(cave_off, cave_off + len(cave_padded), 4):
        ob = bytes(cp_buf[off : off + 4])
        nb = bytes(patched[off : off + 4])
        if ob != nb:
            final_words.append((CP_BASE + off, ob, nb))
    for va_span in (0x004E2C78, 0x004E2C7C, 0x004E2E48):
        off = va_span - CP_BASE
        ob = bytes(cp_buf[off : off + 4])
        nb = bytes(patched[off : off + 4])
        assert ob != nb
        final_words.append((va_span, ob, nb))

    audit_cp_peer_collisions(final_words)

    guards = [
        (CP_SETAIF_VA, bytes(cp_buf[CP_SETAIF_VA - CP_BASE : CP_SETAIF_VA - CP_BASE + 16])),
        (0x004E2C70,   bytes(cp_buf[0x004E2C70 - CP_BASE : 0x004E2C70 - CP_BASE + 8])),
        (0x004E2E40,   bytes(cp_buf[0x004E2E40 - CP_BASE : 0x004E2E40 - CP_BASE + 8])),
    ]

    STAGE_HLP.mkdir(parents=True, exist_ok=True)
    STAGE_C2.mkdir(parents=True, exist_ok=True)
    STAGE_DES.mkdir(parents=True, exist_ok=True)

    hdr_lines = [
        f"/* Generated by tools/builders/build_raw_video_v1.py: {CP_DESIGN} (Wave 34 Path A Continuous 24p RAW Video CP Tap). Volatile RAM-only. */",
        f'#define WORDS_DESIGN "{CP_DESIGN}"',
        "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
        "static const struct ram_word ram_words[] = {",
    ]
    for va, ob, nb in final_words:
        hdr_lines.append(f"    {{ 0x{va:08x}, {{ {hx(ob)} }}, {{ {hx(nb)} }} }},")
    hdr_lines += [
        "};",
        "struct ram_guard { u32 address; u32 len; u8 bytes[16]; };",
        "static const struct ram_guard ram_guards[] = {",
    ]
    for ga, gb in guards:
        hdr_lines.append(f"    {{ 0x{ga:08x}, {len(gb)}, {{ {fmt16(gb)} }} }},")
    hdr_lines.append("};")
    hdr_path = STAGE_HLP / f"expected_words_{CP_DESIGN}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="ascii", newline="\n")

    des_doc = {
        "design": CP_DESIGN, "build": "a7c2_201", "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": "Wave 34 Path A: Continuous 24p Internal Bayer RAW Video CP Tap (CAM0 L0 aif_id=30 + DmmCfg 0x0047 8-slot ring)",
        "generated_by": "build_raw_video_v1.py", "levels": [16, 17],
        "rx_cave_base": f"0x{CP_RX_BASE:08x}", "rx_cave_bytes": len(cave_padded), "rx_cave_budget": CP_RX_LIMIT - CP_RX_BASE,
        "rw_mbox_base": f"0x{CP_MBOX_BASE:08x}", "rw_mbox_bytes": CP_MBOX_BYTES,
        "symbols": {k: f"0x{v:08x}" for k, v in syms.items()},
        "sites": [{"ram_address": f"0x{va:08x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:08x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }
    (STAGE_DES / f"{CP_DESIGN}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-mno-outline-atomics", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_sig = struct.pack("<I", CP_HOOK2_VA) + CP_HOOK2_STOCK + bw2
    pins = {}
    for lv in (16, 17):
        out_so = STAGE_C2 / f"libJit_c2_level{lv}_{CP_DESIGN}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="{hdr_path.resolve().as_posix()}"',
                     "readcheck.c", str(LIBSC_P), "-o", str(out_so)], cwd=KIT_HLP)
        raw_so = out_so.read_bytes()
        assert len(raw_so) <= 65520 and raw_so[:4] == b"\x7fELF"
        assert CP_DESIGN.encode("ascii") in raw_so and embed_sig in raw_so
        assert b"libJit.so\x00" in raw_so
        sha = hashlib.sha256(raw_so).hexdigest()
        print(f"  [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw_so), "path": str(out_so)}

    return {
        "design": CP_DESIGN,
        "header": str(hdr_path),
        "rx_cave_bytes": len(cave_padded),
        "rw_mbox_base": f"0x{CP_MBOX_BASE:08x}",
        "total_words": len(final_words),
        "levels": pins,
    }


# =========================================================================
# Part 2: AP Module Builder (`raw_video_c2_v1`, L36/L37/L38)
# =========================================================================
def audit_source_invariants():
    src = (COMMON_DIR / "raw_video_block.c").read_text(encoding="utf-8")
    for req in (
        "Fsys_GetDriveLetter",
        "Fsys_GetMountDrives",
        "fsys_sd_common.h",
        "scope_dmm_yield.h",
        "APPFW_DLSYM_GOT",
        "RAWV_PCIDMA_IOCTL_XFER",
        "rawv_lj92_encode_neon",
        "rawv_unpack12_line_neon",
        "request_appfw_redraw",
        "if (sm != 3u || st != 0u)",
        "if (cur_mode == RAWV_MODE_OFF) break;",
    ):
        assert req in src, f"Missing required invariant {req!r} in raw_video_block.c"
    for bad in ("Backup_write", "LICENSE_TYPE_", "/dev/nflash", "nflasha", "c:\\users", "io.ccache(0u, ap_phys"):
        assert bad.lower() not in src.lower(), f"Forbidden token {bad!r} in raw_video_block.c"
    print("  [AP SOURCE] 0-NAND Fsys (/dev/mmca & /dev/mmcb only), APPFW_DLSYM_GOT, /dev/pcidma & NEON invariants PASS!")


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
        assert (ra >> 24) == 2 and (rb >> 24) == 2, f"Unexpected row[{idx}] text IDs: {hex(ra)}, {hex(rb)}"
        slots.append((rva + 0x08, rva + 0x10, ra, rb, LABELS_TXT[idx + 1]))
    return slots


def build_pool_header(path: Path, appfw: Elf64Img, libobj: Elf64Img, libsc: Elf64Img, label_slots):
    lines = [
        "/* Auto-generated by build_raw_video_v1.py - Ver. 2.01 verified addresses & prologues. */",
        f"#define RAWV_LEAF_SID          0x{LEAF_SID:x}u",
        f"#define RAWV_NLABELS           {len(label_slots)}u",
        f"#define APPFW_DLSYM            0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT        0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SYSMODE_FN       0x{APPFW_SYSMODE_FN:x}UL",
        f"#define APPFW_SYSMODE_OFF      0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_STILL_STAT_FN    0x{APPFW_STILL_STAT_FN:x}UL",
        f"#define APPFW_STILL_STAT_OFF   0x{APPFW_STILL_STAT_OFF:x}UL",
        f"#define APPFW_NTSC_PAL_FN      0x{APPFW_NTSC_PAL_FN:x}UL",
        f"#define APPFW_NTSC_PAL_OFF     0x{APPFW_NTSC_PAL_OFF:x}UL",
        f"#define APPFW_PROP_NOTIFY1     0x{APPFW_PROP_NOTIFY1:x}UL",
        f"#define APPFW_PROP_OBSMAP      0x{APPFW_PROP_OBSMAP:x}UL",
        f"#define APPFW_PROP_READY1      0x{APPFW_PROP_READY1:x}UL",
        f"#define APPFW_PROP_READY2      0x{APPFW_PROP_READY2:x}UL",
        f"#define APPFW_PROP_BUCKETS     0x{APPFW_PROP_BUCKETS:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN  0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT 0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF 0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define LIBOBJ_INST            0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT          0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL            0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBSC_ALLOC            0x{LIBSC_ALLOC:x}UL",
        f"#define LIBSC_FREE             0x{LIBSC_FREE:x}UL",
        f"#define LIBSC_CCACHE           0x{LIBSC_CCACHE:x}UL",
        f"#define LIBSC_XFER             0x{LIBSC_XFER:x}UL",
        f"static const u32 RAWV_ALIASES[RAWV_NROWS] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]        = {{ {fmt_u32(appfw.words(APPFW_DLSYM, 4))} }};",
        f"static const u32 G_SYSMODE[5]      = {{ {fmt_u32(appfw.words(APPFW_SYSMODE_FN, 5))} }};",
        f"static const u32 G_STILL_STAT[5]   = {{ {fmt_u32(appfw.words(APPFW_STILL_STAT_FN, 5))} }};",
        f"static const u32 G_NTSC_PAL[5]     = {{ {fmt_u32(appfw.words(APPFW_NTSC_PAL_FN, 5))} }};",
        f"static const u32 G_PROP1[4]        = {{ {fmt_u32(appfw.words(APPFW_PROP_NOTIFY1, 4))} }};",
        f"static const u32 G_DRAW_STATE_B[4] = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 4))} }};",
        f"static const u32 G_INST[7]         = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_MKTEXT[8]       = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        f"static const u32 G_SC_ALLOC[4]     = {{ {fmt_u32(libsc.words(LIBSC_ALLOC, 4))} }};",
        f"static const u32 G_SC_FREE[4]      = {{ {fmt_u32(libsc.words(LIBSC_FREE, 4))} }};",
        f"static const u32 G_SC_CCACHE[4]    = {{ {fmt_u32(libsc.words(LIBSC_CCACHE, 4))} }};",
        f"static const u32 G_SC_XFER[4]      = {{ {fmt_u32(libsc.words(LIBSC_XFER, 4))} }};",
        "static const struct rawv_label_slot RAWV_LABELS[RAWV_NLABELS] = {",
    ]
    for va_a, va_b, exp_a, exp_b, txt in label_slots:
        assert len(txt) < 24, f"Label too long for inline char[24]: {txt!r}"
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{exp_a:08x}u, 0x{exp_b:08x}u, "{txt}" }},')
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def audit_dead_donor_leaf(appfw: Elf64Img):
    assert LEAF_MID not in FORBIDDEN_HIJACK_DIDX, f"Donor leaf 0x{LEAF_MID:04x} blacklisted!"
    assert appfw.u16(LEAF_VA + 0x3E) == 0 and appfw.u16(ROW_OWNER_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01" and appfw.u32(LEAF_VA + 0x60) == 0xFFFFFFFF
    assert appfw.relative.get(LEAF_VA + 0x70) == 0x01BF20E0 and appfw.u32(LEAF_VA + 0xBC) == 0x00000B81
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
    our_rows = {ROW_BASE_VA + idx * ROW_BYTES for idx in range(len(ALIASES))}
    for i in range(1425):
        off = 0x51C1858 + i * 16
        mid, lva = appfw.u64(off), appfw.relative.get(off + 8, 0)
        if not lva or mid == ROW_OWNER_MID or not appfw.in_relro(lva, 0xC0):
            continue
        nr, rb = appfw.u32(lva + 0x54), appfw.relative.get(lva + 0x58, 0)
        if rb and 0 < nr <= 64:
            for r in range(nr):
                assert (rb + r * ROW_BYTES) not in our_rows
    assert struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DF8D40 + LEAF_MID * 8, 8)) == (LEAF_GRP, LEAF_MID)
    for k in range(5424):
        ak, gk = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DD2960 + 8 * k, 8))
        if ak in ALIASES:
            assert gk == LEAF_RBTREE_OLD
    for k in range(5424):
        ak, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if ak in ALIASES:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_BASE_VA + ALIASES.index(ak) * ROW_BYTES
    print(f"  [RADIO-LIST AUDIT] leaf 0x{LEAF_MID:04x} (0x{LEAF_VA:08x}, grp={LEAF_GRP}, scr=02e1/04b7, +70=1bf20e0, +bc=0b81, "
          f"{len(leaf_parents)} dead parent) + 6 orphan rows 0x{ROW_OWNER_MID:04x} (RB {LEAF_RBTREE_OLD}->{LEAF_GRP}): 100% PASS!")


def build_sites(appfw: Elf64Img, label_slots):
    rw_delta = appfw.rw_delta(LEAF_VA)
    m_off = 0x51C1858 + next(
        i for i in range((0x51C7168 - 0x51C1858) // 16)
        if struct.unpack_from("<Q", appfw.at(0x51C1858 + i * 16, 8))[0] == LEAF_MID
    ) * 16
    assert appfw.u64(m_off) == LEAF_MID and appfw.relative[m_off + 8] == LEAF_VA
    assert appfw.in_relro(LEAF_VA, 0xC0)
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x54) == STOCK_NROWS
    assert appfw.relative[LEAF_VA + 0x58] == STOCK_ROWS_VA
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"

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
    ic60_old = appfw.at(LEAF_VA + 0x60, 4)
    ic60_new = struct.pack("<I", 0xFFFFFFFF)
    if ic60_old != ic60_new:
        writes_d.append((LEAF_VA + 0x60, 1, ic60_old, ic60_new, LEAF_VA + 0x60 - rw_delta))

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

    writes_d.append((LEAF_VA + 0x3E, 1, struct.pack("<H", 0), struct.pack("<H", 1), LEAF_VA + 0x3E - rw_delta))

    pb_ds = guards_d + labels_d + writes_d
    assert len(pb_ds) <= 64, f"PB_N_DS overflow: {len(pb_ds)}"
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - rw_delta == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert ob != nb

    pb_s0 = [(0x0000000, 0, appfw.buf[:16], b"")]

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


def audit_isa_and_neon(code: bytes, base_va: int, label: str, forbid_adrp: bool, expect_neon_int: bool):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(code, base_va))
    assert len(insns) * 4 == len(code), f"{label}: undecoded words ({len(insns)*4} != {len(code)})"
    reg_val, neon_ops = {}, set()
    for ins in insns:
        mn = ins.mnemonic.lower()
        if forbid_adrp and mn == "adrp":
            raise AssertionError(f"{label}: forbidden ADRP @ 0x{ins.address:x}")
        if mn.startswith(LSE_PREFIXES):
            raise AssertionError(f"{label}: forbidden ARMv8.1 LSE {mn} @ 0x{ins.address:x}")
        if mn.startswith(FP_ARITH_PREFIXES):
            raise AssertionError(f"{label}: forbidden FP-arith {mn} {ins.op_str} @ 0x{ins.address:x}")
        if mn in ("ld2", "ld3", "st2", "ext", "umin", "umax", "uaddw", "addv", "uminv", "umaxv"):
            neon_ops.add(mn)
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
    if expect_neon_int:
        for req in ("ld2", "ld3", "st2", "ext"):
            assert req in neon_ops, f"{label}: expected integer NEON op {req!r}, saw {sorted(neon_ops)}"
    return sorted(neon_ops)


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
        /* Keep .rodata past 0x4980 so stock Sony row integer 0x4946 (+0x68/+0xa8) never coincides with an ASCII string */
        . = (. < 0x4980) ? 0x4980 : ALIGN(16);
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
             "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-std=gnu11", "-Oz",
             "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
             "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
             "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
             "-fPIC", "-mcmodel=tiny", "-ffixed-x18",
             "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(COMMON_DIR),
             "-c", str(COMMON_DIR / "raw_video_block.c"), "-o", str(obj_p)])
        audit_obj_zero_abs_relocs(obj_p)
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 58)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {
            "rawv_avail", "rawv_get", "rawv_set", "rawv_commit",
            "rawv_cond", "rawv_worker_main", "rawv_putback", "__rodata_start",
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
        assert want <= set(syms) and syms["rawv_avail"] == 0x40, f"Missing syms: {want - set(syms)}"
        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        neon_ops = audit_isa_and_neon(code[0x40:ro_s], 0x40, f"{AP_DESIGN} PIC .text",
                                      forbid_adrp=True, expect_neon_int=True)
        md_g = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0 = syms["rawv_get"]
        g1 = min(v for v in syms.values() if v > g0)
        bad_g = [f"{i.mnemonic} {i.op_str}" for i in md_g.disasm(code[g0:g1], g0) if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_g, f"rawv_get() must be 100% lock-free, saw {bad_g}"

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for rb in block_rows:
            img += rb
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<8I", img, 0x18,
            syms["rawv_avail"], syms["rawv_get"], syms["rawv_set"], syms["rawv_commit"],
            syms["rawv_cond"], len(ALIASES), syms["rawv_worker_main"], syms["rawv_putback"],
        )
        audit_pb_block_zero_internal_str_ptrs(bytes(img), AP_DESIGN)
        print(f"  [CAPSTONE PIC] 0 ADRP, 0 LSE, 0 FP-arith, 0 NVRAM, Section 1B 0 ptrs, lock-free get(), "
              f"NEON={neon_ops}, code=0x40..0x{ro_s:x}, total={len(img)} B")
        return bytes(img), len(code), rows_off, syms


def audit_built_ap_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF", f"L{level} size/ELF fail: {len(raw)}"
    assert b"libJit.so\x00" in raw, f"L{level} missing DT_SONAME libJit.so"
    assert AP_DESIGN.encode("ascii") in raw, f"L{level} missing PB_DESIGN"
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
            for idx_i, ins in enumerate(insns):
                mn = ins.mnemonic.lower()
                assert not mn.startswith(LSE_PREFIXES), f"L{level} loader LSE {mn}"
                assert not mn.startswith(FP_ARITH_PREFIXES), f"L{level} loader FP {mn}"
                if level == 36 and mn == "svc":
                    for prev in insns[max(0, idx_i - 6) : idx_i]:
                        if prev.mnemonic == "mov" and re.match(r"^[wx]8,\s*#(0x44|68)$", prev.op_str):
                            raise AssertionError(f"L36 forbidden pwrite64 syscall @ 0x{ins.address:x}")


def audit_ap_peer_collisions(pb_s0, pb_ds, pb_ptr):
    ours_write, ours_guard = {}, {}
    for va, k, ob, _, _ in pb_ds:
        dst = ours_guard if k == 0 else ours_write
        for b in range(va, va + len(ob)):
            dst[b] = f"pb_ds(k={k}) 0x{va:x}+{len(ob)}"
    for va, _, _, _ in pb_ptr:
        for b in range(va, va + 8):
            ours_write[b] = f"pb_ptr 0x{va:x}"
    seen, scanned, collisions = set(), 0, []
    for d in (_paths.HELPER_PP_DIR, REPO_ROOT / ".build_work"):
        if not d.exists():
            continue
        for hp in sorted(d.rglob("expected_pb_*.h")):
            if hp.name == f"expected_pb_{AP_DESIGN}.h" or hp.name in seen:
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
    test_c = REPO_ROOT / "tools" / "tests" / "test_raw_video_v1.c"
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        exe_host = td / "test_raw_video_v1_host.exe"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-std=c11",
             str(test_c), "-o", str(exe_host)])
        out_h = run([str(exe_host)], cwd=td).strip()
        assert "0 failed" in out_h, f"Host test failed:\n{out_h}"
        print(f"  [HOST C TEST] {out_h.splitlines()[-1]}")

        a64_bin = STAGE_ROOT / "_tmp_test_rawv_a64"
        try:
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
                 "-O2", "-Wall", "-Wextra", "-Werror", "-std=c11",
                 str(test_c), "-o", str(a64_bin)])
            if not skip_qemu:
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                wsl_qemu = f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static"
                wsl_bin  = "/mnt/c/" + str(a64_bin.resolve())[3:].replace("\\", "/")
                out_q = run(["wsl", "--", wsl_qemu, "-cpu", "cortex-a53", wsl_bin]).strip()
                assert "TARGET=AArch64-NEON-SIMD" in out_q and "0 failed" in out_q, f"QEMU NEON test failed:\n{out_q}"
                print(f"  [QEMU AArch64 NEON] {out_q.splitlines()[0]} | {out_q.splitlines()[-1]}")
            else:
                print("  [QEMU AArch64 NEON] skipped (--skip-qemu)")
        finally:
            a64_bin.unlink(missing_ok=True)


def run_c2_selftests(cp_res: dict, ap_res: dict):
    c2_dir = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check"
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)

    all_items = []
    for lv, info in sorted(cp_res["levels"].items()):
        mod.PINS[(lv, CP_DESIGN)] = info["sha256"]
        all_items.append((lv, CP_DESIGN, Path(info["path"]), info["sha256"]))
    for lv, info in sorted(ap_res["levels"].items()):
        mod.PINS[(lv, AP_DESIGN)] = info["sha256"]
        all_items.append((lv, AP_DESIGN, Path(info["path"]), info["sha256"]))
    mod.install()
    for lv, des, pth, sha in all_items:
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(pth.read_bytes())
        assert len(done) == 36, f"Selftest {des} L{lv}: {len(done)} != 36"
        print(f"  [SELFTEST] Level {lv} {des}: {len(done)}/36 PASS!")


def run_layer1_coexistence_smoke(cp_res: dict, ap_res: dict):
    bench_dir = MOD_ROOT / "qemu-bench"
    if str(bench_dir) not in sys.path:
        sys.path.insert(0, str(bench_dir))
    import layer1_qemu_harness as l1

    c2_kit = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
    c2_pp  = _paths.HELPER_PP_DIR
    def find_so(lv: int, des: str) -> Path:
        for d in (STAGE_C2, c2_kit, c2_pp):
            cand = d / f"libJit_c2_level{lv}_{des}.so"
            if cand.is_file():
                return cand
        raise FileNotFoundError(f"Cannot find libJit_c2_level{lv}_{des}.so")

    apply_steps = [
        {"level": 16, "design": "og_multi_cp_w15_c2_v1",   "so_path": find_so(16, "og_multi_cp_w15_c2_v1")},
        {"level": 16, "design": "evffill_c2_v1",           "so_path": find_so(16, "evffill_c2_v1")},
        {"level": 16, "design": "xpan_cp_c2_v1",           "so_path": find_so(16, "xpan_cp_c2_v1")},
        {"level": 16, "design": "cineei_cp_c2_v1",         "so_path": find_so(16, "cineei_cp_c2_v1")},
        {"level": 16, "design": CP_DESIGN,                 "so_path": find_so(16, CP_DESIGN)},
        {"level": 37, "design": "xpan_stills_c2_v1",       "so_path": find_so(37, "xpan_stills_c2_v1")},
        {"level": 37, "design": "raw_stack_c2_v1",         "so_path": find_so(37, "raw_stack_c2_v1")},
        {"level": 37, "design": "pro_audio_lab_c2_v1",     "so_path": find_so(37, "pro_audio_lab_c2_v1")},
        {"level": 37, "design": "precap_timeshift_c2_v1",  "so_path": find_so(37, "precap_timeshift_c2_v1")},
        {"level": 37, "design": AP_DESIGN,                 "so_path": find_so(37, AP_DESIGN)},
    ]
    check36_steps = [
        {"level": 36, "design": AP_DESIGN,                 "so_path": find_so(36, AP_DESIGN)},
    ]
    putback_steps = [
        {"level": 38, "design": AP_DESIGN,                 "so_path": find_so(38, AP_DESIGN)},
        {"level": 38, "design": "precap_timeshift_c2_v1",  "so_path": find_so(38, "precap_timeshift_c2_v1")},
        {"level": 38, "design": "pro_audio_lab_c2_v1",     "so_path": find_so(38, "pro_audio_lab_c2_v1")},
        {"level": 38, "design": "raw_stack_c2_v1",         "so_path": find_so(38, "raw_stack_c2_v1")},
        {"level": 38, "design": "xpan_stills_c2_v1",       "so_path": find_so(38, "xpan_stills_c2_v1")},
        {"level": 17, "design": CP_DESIGN,                 "so_path": find_so(17, CP_DESIGN)},
        {"level": 17, "design": "cineei_cp_c2_v1",         "so_path": find_so(17, "cineei_cp_c2_v1")},
        {"level": 17, "design": "xpan_cp_c2_v1",           "so_path": find_so(17, "xpan_cp_c2_v1")},
        {"level": 17, "design": "evffill_c2_v1",           "so_path": find_so(17, "evffill_c2_v1")},
        {"level": 17, "design": "og_multi_cp_w15_c2_v1",   "so_path": find_so(17, "og_multi_cp_w15_c2_v1")},
    ]
    rep = l1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=(STAGE_HLP, STAGE_PP),
        test_reapply=True,
        run_menu_walker=True,
    )
    mw = rep.get("menu_walker", {})
    pb_clean = rep.get("putback_clean", {})
    leaks = rep.get("live_leaf_row_leaks", {})
    cp_diff = pb_clean.get("cp_diff_bytes", -1)
    assert rep.get("all_ok") is True, f"Layer-1 QEMU smoke FAILED:\n{json.dumps(rep, indent=2)[:2500]}"
    assert cp_diff == 0, f"CP putback diff != 0: {cp_diff}"
    assert mw.get("ok") is True, f"Menu walker FAILED: {mw.get('errors')}"
    assert leaks.get("leaks_count", -1) == 0, f"Live leaf leaks: {leaks}"
    rv_cb = [c for c in rep.get("pb_callbacks", []) if int(str(c.get("didx", "0")), 16) == LEAF_MID]
    assert rv_cb and rv_cb[0].get("ok") is True and rv_cb[0].get("transitions_ok") == len(ALIASES), f"raw_video cb: {rv_cb}"
    print(f"  [LAYER-1 QEMU] 10-module coexistence PASS! all_ok=True, cp_diff={cp_diff} B, "
          f"raw_video didx={rv_cb[0]['didx']} nrows={rv_cb[0]['nrows']} transitions={rv_cb[0]['transitions_ok']}/6 ok=True, "
          f"leaves={mw.get('leaves_walked')}, leaks={leaks.get('leaks_count')}!")
    return rep


def build_ap_module(skip_qemu: bool) -> dict:
    print(f"\n=== [Part 2] Building AP Module: {AP_DESIGN} (L36/L37/L38) ===")
    audit_source_invariants()
    appfw  = Elf64Img(APPFW_P, EXP_APPFW_SHA)
    libobj = Elf64Img(LIBOBJ_P, EXP_LIBOBJ_SHA)
    libsc  = Elf64Img(LIBSC_P)

    audit_dead_donor_leaf(appfw)
    run_c_unit_tests(skip_qemu)
    label_slots = build_label_slots(appfw)

    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        pool_h = td / "raw_video_pool.h"
        build_pool_header(pool_h, appfw, libobj, libsc, label_slots)
        pb_s0, pb_ds, ptrs, block_rows = build_sites(appfw, label_slots)
        block, code_bytes, rows_off, syms = compile_pic_block(pool_h, block_rows)
        blk_sha = hashlib.sha256(block).hexdigest()

    off_of = {
        "rows": rows_off,
        "cond": syms["rawv_cond"], "get": syms["rawv_get"],
        "set": syms["rawv_set"], "commit": syms["rawv_commit"], "avail": syms["rawv_avail"],
    }
    pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]
    audit_ap_peer_collisions(pb_s0, pb_ds, pb_ptr)

    STAGE_PP.mkdir(parents=True, exist_ok=True)
    STAGE_C2.mkdir(parents=True, exist_ok=True)
    STAGE_DES.mkdir(parents=True, exist_ok=True)

    out = [
        f"/* Generated by build_raw_video_v1.py: {AP_DESIGN} (ILCE-7CM2 Ver. 2.01, appFw.so {appfw.sha[:16]}...). */",
        f'#define PB_DESIGN "{AP_DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define PB_N_TREE {len(ALIASES)}",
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
    out.append(f"static const volatile u32 pb_ds_foff[{len(pb_ds)}] = {{ {', '.join(f'0x{e[4]:x}' for e in pb_ds)} }};")
    out.append(f"static const struct pb_ptr pb_ptr[{len(pb_ptr)}] = {{")
    for va, foff, old_t, bo in pb_ptr:
        out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{old_t:x}, 0x{bo:x} }},")
    out.append("};")
    out.append(f"static const volatile struct pb_treev pb_trees[{len(ALIASES)}] = {{")
    for al in ALIASES:
        out.append(f"    {{ 0x07602f70u, {al}, {LEAF_RBTREE_OLD}, {LEAF_GRP} }},")
    out.append("};")
    out.append(f"#define PB_BLOCK_BYTES {len(block)}UL")
    out.append(f"static const u8 pb_block[{len(block)}] = {{ /* sha256 {blk_sha[:16]} */")
    for i in range(0, len(block), 16):
        out.append("    " + hx(block[i : i + 16]) + ",")
    out.append("};")

    hdr_path = STAGE_PP / f"expected_pb_{AP_DESIGN}.h"
    hdr_path.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")

    des_doc = {
        "design": AP_DESIGN, "build": "a7c2_201", "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": "Wave 34 Path A: True Continuous 24p Internal Bayer RAW Video (/dev/pcidma + NEON LJ92 + MLV v2.0, 0 NAND, 0 NVRAM)",
        "generated_by": "build_raw_video_v1.py", "library": "appFw.so", "levels": [36, 37, 38],
        "nvram_writes": 0, "nand_writes": 0, "rx_cave_bytes": 0,
        "cp_runtime_dma": [{"addr": f"0x{CP_MBOX_BASE:08x}", "len": CP_MBOX_BYTES, "field": "RAWV 128B CP mailbox"}],
        "menu": {
            "leaf_va": hex(LEAF_VA), "didx": hex(LEAF_MID), "group": LEAF_GRP, "sid": hex(LEAF_SID),
            "rows": [{"alias": a, "label": LABELS_TXT[i + 1], "row_va": hex(ROW_BASE_VA + i * ROW_BYTES)}
                     for i, a in enumerate(ALIASES)],
        },
        "block": {"magic": hex(MAGIC), "bytes": len(block), "code_bytes": code_bytes, "sha256": blk_sha},
    }
    (STAGE_DES / f"{AP_DESIGN}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only",
        "-std=gnu11", "-Oz", "-fno-tree-vectorize", "-mno-outline-atomics",
        "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-Wl,--build-id=none",
        "-g0", "-s", "-Wl,-z,max-page-size=4096",
    ]
    loader_c = _paths.find_file("reclaim_pb_loader.c")
    pb_h_arg = f'-DPB_H="{hdr_path.resolve().as_posix()}"'
    pins = {}
    for lv in (36, 37, 38):
        out_so = STAGE_C2 / f"libJit_c2_level{lv}_{AP_DESIGN}.so"
        extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else []
        run(cc_so + [f"-DLEVEL={lv}", pb_h_arg] + extra + [str(loader_c), "-o", str(out_so)])
        audit_built_ap_so(out_so, lv, block)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"  [L{lv} SO] {out_so.name}: {len(raw):5d} B (free {65520 - len(raw):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw), "path": str(out_so)}

    return {
        "design": AP_DESIGN,
        "header": str(hdr_path),
        "block_bytes": len(block),
        "block_sha256": blk_sha,
        "pb_n_ptr": len(pb_ptr),
        "levels": pins,
    }


def main():
    ap = argparse.ArgumentParser(description="Build Wave 34 Path A (raw_video_cp_c2_v1 + raw_video_c2_v1)")
    ap.add_argument("--skip-qemu", action="store_true", help="Skip WSL2 QEMU AArch64 NEON & Layer-1 smoke")
    args = ap.parse_args()
    skip_qemu = args.skip_qemu or _paths.skip_qemu()

    cp_res = build_cp_module()
    ap_res = build_ap_module(skip_qemu)
    print("\n=== [Part 3] c2_level_run --selftest (36/36 x 5) ===")
    run_c2_selftests(cp_res, ap_res)

    l1_summary = None
    if not skip_qemu:
        print("\n=== [Part 4] Layer-1 QEMU Coexistence Smoke ===")
        l1_rep = run_layer1_coexistence_smoke(cp_res, ap_res)
        l1_summary = {
            "all_ok": l1_rep.get("all_ok"),
            "cp_diff_bytes": l1_rep.get("putback_clean", {}).get("cp_diff_bytes"),
            "menu_walker_ok": l1_rep.get("menu_walker", {}).get("ok"),
            "leaves_walked": l1_rep.get("menu_walker", {}).get("leaves_walked"),
            "live_leaves_checked": l1_rep.get("live_leaf_row_leaks", {}).get("live_leaves_checked"),
            "leaks": l1_rep.get("live_leaf_row_leaks", {}).get("leaks_count", -1),
        }

    manifest = {
        "wave": "Wave 34 Path A",
        "cp": cp_res,
        "ap": ap_res,
        "layer1_qemu": l1_summary,
    }
    man_p = STAGE_ROOT / "build_raw_video_v1_manifest.json"
    man_p.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"\nALL WAVE 34 PATH A BUILD & VERIFICATION GATES PASSED! Manifest: {man_p}")


if __name__ == "__main__":
    main()
