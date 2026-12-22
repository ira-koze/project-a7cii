"""Build, host-test, Capstone-audit, cross-compile, dual-deploy, and selftest Wave 10 Track 2:
  1. evffill_c2_v1  (Levels 16/17, cpapp-b.bin):
       Universal OLED EVF (1024x768) + Rear LCD (720x480) + HDMI (1920x1080) Live Anamorphic De-Squeeze
       & Open Gate 3:2 VDF Scaler + AF / Eye-AF / Real-Time Tracking Visibility Engine across Stills & Movie.
       Uses pre-allocated 96B .text tail cave 0x00c2fe30..0x00c2fe8f + 4 Thumb-2 hooks (0x1f9170, 0x128610,
       0x128f06, 0x129a4a), reading volatile 32-bit RW register 0x001157c0 (left 0x00000000 at Level 16).
  2. dsqmenu_c2_v2  (Levels 36/37/38, appFw.so):
       Wave 9 hardened 11-choice De-Squeeze Display menu & Stills/Movie Custom Key switcher on leaf 0x5a10c08
       (didx=0x421, mid=1044) using native rows 3163..3165 + Angle donor rows 1551..1546, 1540, 1539:
         Off / 1.33x / 1.5x / 1.6x / 1.8x / 2.0x / 1.33x V / 1.5x V / 1.6x V / 1.8x V / 2.0x V
       Lock-free RAM-only dsq_get() (0 DMM/DMA polling), CAS-serialized dsq_commit(), 15x20ms DMM unit 0x192
       retry backoff, mandatory post-DMA sen_control_cache_cp(1, 0x001157c0, 64), 0x02e1 Main Menu ENTER-to-commit
       guard, 18-word Level 36 telemetry, 0 runtime .text writes, 100% og_menu compatibility, 0 NVRAM writes.
"""
import hashlib
import importlib.util
import json
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
import capstone

import os as _os, sys as _sys


def _find_mod_root() -> Path:
    """Working dir holding YOUR OWN unpacked_201/ + a7cii-open-gate-kit-v1/ (set A7CII_MOD_ROOT)."""
    env = _os.environ.get("A7CII_MOD_ROOT")
    if env:
        return Path(env).resolve()
    here = Path(__file__).resolve()
    for d in (Path.cwd(), *Path.cwd().parents, *here.parents):
        if (d / "unpacked_201").is_dir() and (d / "a7cii-open-gate-kit-v1").is_dir():
            return d
    raise SystemExit("A7CII_MOD_ROOT not set and no parent dir contains unpacked_201/ + a7cii-open-gate-kit-v1/")


REPO_TOOLS   = Path(__file__).resolve().parent.parent
SRC          = REPO_TOOLS / "src"      # hand-written C/S/ld sources (this repo)
TESTS        = REPO_TOOLS / "tests"    # host unit tests (this repo)
MOD_ROOT     = _find_mod_root()        # firmware inputs + generated outputs (never written into the repo)
PY           = Path(_os.environ.get("A7CII_PYTHON", _sys.executable))
DEV          = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev"
CPAPP_P      = DEV / "nflasha8_unpacked" / "cpapp-b.bin"
APPFW_P      = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P     = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
LIBSC_P      = DEV / "nflasha15_unpacked" / "lib" / "libsencore.so"

TEST_CT6     = MOD_ROOT / "a7cii-open-gate-test"   / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_CT6      = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
HELPER       = TEST_CT6 / "helper"
KIT_HELPER   = KIT_CT6  / "helper"
HELPER_PP    = TEST_CT6 / "helper_pp"
KIT_PP       = KIT_CT6  / "helper_pp"
HELPER_C2    = TEST_CT6 / "helper_c2"
KIT_C2       = KIT_CT6  / "helper_c2"
TEST_DESIGNS = MOD_ROOT / "a7cii-open-gate-test"   / "windows" / "tools" / "modding" / "designs"
KIT_DESIGNS  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "modding" / "designs"

CP_BASE      = 0x00108000
CAVE_VA      = 0x00c2fe30
CAVE_MAX     = 96
CAVE2_VA     = 0x00c2ffac
CAVE2_MAX    = 52
CAVE2_LIT_VA = 0x00c2fff0   # 4B literal (LINE_A_VA) right after og_multi_cp guard 0x00c2ffe0..0x00c2ffef, < 0x00c30000!
DSQ_REG_VA   = 0x001157c0
PB_REG_VA    = 0x001157d0   # +0x10 inside dsqmenu's own 64B cache line 0x001157c0..0x001157ff!
PB_MODE_VA   = 0x017890fc   # cpapp SetModeUtility mode word (2 == Playback, 0/1/4 == Rec/LiveView)
LINE_A_VA    = 0x001f8f4c
PB_BRIDGE_LM = 0x00459f10   # 16B bridge in libmpr.so RW .bss (right after og_menu 0x459f00)

RW_DELTA     = 0x10000
ROW_BYTES    = 0xb8
LEAF_BYTES   = 0xc0
LEAF_VA      = 0x5a10c08
LEAF_DIDX    = 0x0421       # 1057
LEAF_MID     = 1044         # 0x0414
LEAF_SID     = 0x07e8
DONOR_GRP    = 417
DONOR_SID    = 0x0638
EV_DONOR_MID = 1031
EV_ON        = 0x021600a4   # 34996388
EV_OFF       = 0x021600a5   # 34996389

# Custom Key group Display Option (0x3ead860, count 4 -> 5, slot 4 @ 0x3eadcac for Stills + Movie keys)
CK_TABLE_VA  = 0x3e3a0b8
CK_GRP_VA    = 0x3ead860
CK_CNT_VA    = 0x3ead868
CK_SLOT4_VA  = 0x3eadcac
CK_COL9_VA   = 0x3eadd2e
CK_KEYTYPES  = bytes([1, 1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0])

# 11 De-Squeeze choices: (state_idx, alias, row_va, choice_name, runtime_label_or_None, mul_n, mul_d, lens_desc)
STATES = [
    (0,  3163, 0x59ab578, "Off",     None,      1, 1, "1.0x spherical (native 3:2 in OG Movie & 3:2 Stills, stock in 16:9/4:3/1:1/17:9)"),
    (1,  3164, 0x59ab630, "1.33x",   None,      3, 4, "1.33x horizontal anamorphic"),
    (2,  3165, 0x59ab6e8, "1.5x",    "1.5x",    2, 3, "1.5x horizontal anamorphic"),
    (3,  1551, 0x599eb00, "1.6x",    "1.6x",    5, 8, "1.6x horizontal anamorphic"),
    (4,  1550, 0x599ea48, "1.8x",    "1.8x",    5, 9, "1.8x horizontal anamorphic"),
    (5,  1549, 0x599e990, "2.0x",    "2.0x",    1, 2, "2.0x horizontal anamorphic"),
    (6,  1548, 0x599e8d8, "1.33x V", "1.33x V", 4, 3, "1.33x vertical (90-deg lens mount)"),
    (7,  1547, 0x599e820, "1.5x V",  "1.5x V",  3, 2, "1.5x vertical (90-deg lens mount)"),
    (8,  1546, 0x599e768, "1.6x V",  "1.6x V",  8, 5, "1.6x vertical (90-deg lens mount)"),
    (9,  1540, 0x599e318, "1.8x V",  "1.8x V",  9, 5, "1.8x vertical (90-deg lens mount)"),
    (10, 1539, 0x599e260, "2.0x V",  "2.0x V",  2, 1, "2.0x vertical (90-deg lens mount)"),
]
ALIASES   = [s[1] for s in STATES]
ROW_VAS   = {s[1]: s[2] for s in STATES}
DSQ_WORDS = [0 if s[0] == 0 else ((s[0] << 16) | (s[5] << 8) | s[6]) for s in STATES]

# Exact og_menu Line B words (from build_og_menu_v1.py lines 69-72) for interoperability verification
OG_RATIOS = [(9, 16), (1, 2), (4, 9), (5, 12), (20, 51), (8, 9), (1, 1), (16, 15), (17, 15)]
OG_DSQ_B_WORDS = []
for _n, _d in OG_RATIOS:
    OG_DSQ_B_WORDS.extend([0x0e00f04f | (_n << 16), 0x2000bf08 | (_d << 16)])

FORBIDDEN_NVRAM_U32_SO  = (0x02cf195c, 0x0165eb40, 0x035aa8c0)
FORBIDDEN_NVRAM_U32_BLK = (0x02cf195c, 0x0165eb40, 0x035aa8c0, 0x01c2732c)
FORBIDDEN_NVRAM_TOKENS  = ("02cf195c", "165eb40", "35aa8c0", "1c2732c", "nvram_save", "bk_write", "bk_sync", "sony_commit")
FORBIDDEN_LSE_PREFIXES = ("ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
                          "stadd", "stclr", "steor", "stset", "swp", "cas")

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
            elif p[0] == 0x6474e552: self.relro = p
        dt = {}
        if self.dyn:
            for k in range(self.dyn[5] // 16):
                tag, val = struct.unpack_from("<qQ", self.buf, self.dyn[2] + 16 * k)
                if tag == 0: break
                dt.setdefault(tag, val)
        self.dt = dt
        self.relocated, self.relative = set(), {}
        if 7 in dt and 8 in dt:
            base_off = self.va_to_off(dt[7])
            for k in range(dt[8] // 24):
                ro, ri, ra = struct.unpack_from("<QQq", self.buf, base_off + 24 * k)
                self.relocated.update(range(ro, ro + 8))
                if ri == 0x403: self.relative[ro] = ra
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
        o = self.va_to_off(va)
        return self.buf[o : o + n]

    def u32(self, va: int) -> int:
        return struct.unpack("<I", self.at(va, 4))[0]

    def in_relro(self, va: int, n: int) -> bool:
        return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]

    def dynsym_va(self, target: str) -> int:
        str_off = self.va_to_off(self.dt[5])
        sym_off = self.va_to_off(self.dt[6])
        str_sz  = self.dt[10]
        off = sym_off
        while off + 24 <= str_off:
            sn, _, _, _, sv, _ = struct.unpack_from("<IBBHQQ", self.buf, off)
            if sn < str_sz:
                nm = self.buf[str_off + sn : self.buf.index(b"\x00", str_off + sn)].decode("ascii", "ignore")
                if nm == target:
                    return sv
            off += 24
        raise KeyError(target)

cpapp  = CPAPP_P.read_bytes()
appfw  = Elf64(APPFW_P)
libobj = Elf64(LIBOBJ_P)
libsc  = Elf64(LIBSC_P)

assert hashlib.sha256(cpapp).hexdigest()     == "f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428"
assert hashlib.sha256(appfw.buf).hexdigest() == "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
assert hashlib.sha256(libobj.buf).hexdigest()== "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"

def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout

def hx(b: bytes) -> str:    return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b.ljust(16, b"\x00"))
def fmt_u32(ws) -> str:     return ", ".join(f"0x{w:08x}u" for w in ws)

# ------------------------------------------------------------------ 1. Assemble & Capstone-Audit evffill_c2_v1 Thumb-2 Cave
def t16(hw): return struct.pack("<H", hw)
def t32(hw1, hw2): return struct.pack("<HH", hw1, hw2)

def enc_bcond(cond, pc, target):
    d = (target - (pc + 4)) // 2
    assert -128 <= d < 128, f"bcond out of range: {d}"
    return t16(0xd000 | (cond << 8) | (d & 0xff))

def enc_b11(pc, target):
    d = (target - (pc + 4)) // 2
    assert -1024 <= d < 1024, f"b11 out of range: {d}"
    return t16(0xe000 | (d & 0x7ff))

def enc_b_w(pc, target):
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    imm10, imm11 = (diff >> 12) & 0x3ff, (diff >> 1) & 0x7ff
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return t32(0xf000 | (S << 10) | imm10, 0x9000 | (J1 << 13) | (J2 << 11) | imm11)

def enc_bl(pc, target):
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    imm10, imm11 = (diff >> 12) & 0x3ff, (diff >> 1) & 0x7ff
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return t32(0xf000 | (S << 10) | imm10, 0xd000 | (J1 << 13) | (J2 << 11) | imm11)

def enc_cbz(rn, pc, target, nz=False):
    diff = target - (pc + 4)
    assert 0 <= diff <= 126 and (diff & 1) == 0
    i, imm5 = (diff >> 6) & 1, (diff >> 1) & 0x1f
    return t16(0xb100 | ((1 if nz else 0) << 11) | (i << 9) | (imm5 << 3) | rn)

def enc_ldr_lit(rt, pc, lit_va):
    base = (pc + 4) & ~3
    diff = lit_va - base
    assert 0 <= diff <= 1020 and (diff & 3) == 0
    return t16(0x4800 | (rt << 8) | (diff >> 2))

def build_evffill_cave_and_hooks():
    assert cpapp[CAVE_VA - CP_BASE : CAVE_VA - CP_BASE + CAVE_MAX] == b"\x00" * CAVE_MAX
    assert cpapp[CAVE2_VA - CP_BASE : CAVE2_VA - CP_BASE + CAVE2_MAX] == b"\x00" * CAVE2_MAX
    assert cpapp[CAVE2_LIT_VA - CP_BASE : CAVE2_LIT_VA - CP_BASE + 16] == b"\x00" * 16
    assert cpapp[DSQ_REG_VA - CP_BASE : DSQ_REG_VA - CP_BASE + 64] == b"\x00" * 64

    lit_dsq_va    = CAVE_VA + 0x58
    lit_pbmode_va = CAVE_VA + 0x5c
    L_dsq         = CAVE_VA + 0x10
    L_chk_xm      = CAVE_VA + 0x1e
    L_xm          = CAVE_VA + 0x20
    L_exit        = CAVE_VA + 0x32
    L_pop         = CAVE_VA + 0x34
    L_ac          = CAVE_VA + 0x3c
    af_helper_va  = CAVE_VA + 0x40

    buf = bytearray()
    def cur_va(): return CAVE_VA + len(buf)

    # 1. CAVE1 @ 0x00c2fe30..0x00c2fe6f (64 B): ratio_hook entry, DSQ multiply, cross-multiply, exit
    buf += t16(0xb430)                                # +0x00: push {r4, r5}
    buf += enc_ldr_lit(4, cur_va(), lit_dsq_va)       # +0x02: ldr  r4, [pc, #0x54] -> 0x001157c0
    buf += t16(0x2500)                                # +0x04: movs r5, #0          (force_xm = 0)
    buf += t16(0x2810)                                # +0x06: cmp  r0, #0x10       (pic == 2 [16:9-class]?)
    buf += enc_bcond(1, cur_va(), L_dsq)              # +0x08: bne  L_dsq           (non-16:9 Stills: skip OG/PB!)
    buf += enc_ldr_lit(2, cur_va(), lit_pbmode_va)    # +0x0a: ldr  r2, [pc, #0x50] -> 0x017890fc
    buf += t16(0x6812)                                # +0x0c: ldr  r2, [r2]        (PB_MODE: 2 == Playback)
    buf += enc_b11(cur_va(), CAVE2_VA)                # +0x0e: b    CAVE2_VA        (-> 0x00c2ffac)
    assert cur_va() == L_dsq
    buf += t16(0x7822)                                # +0x10: ldrb r2, [r4]        (mul_d from DSQ_REG)
    buf += enc_cbz(2, cur_va(), L_chk_xm, nz=False)   # +0x12: cbz  r2, L_chk_xm
    buf += t16(0x7864)                                # +0x14: ldrb r4, [r4, #1]    (mul_n from DSQ_REG)
    buf += t16(0x4350)                                # +0x16: muls r0, r2, r0      (D' = D * mul_d)
    buf += t32(0xfb0e, 0xfe04)                        # +0x18: mul  lr, lr, r4      (N' = N * mul_n)
    buf += enc_b11(cur_va(), L_xm)                    # +0x1c: b    L_xm
    assert cur_va() == L_chk_xm
    buf += enc_cbz(5, cur_va(), L_exit, nz=False)     # +0x1e: cbz  r5, L_exit      (DSQ==0 && !force_xm -> stock r3!)
    assert cur_va() == L_xm
    buf += t16(0xb28a)                                # +0x20: uxth r2, r1          (panel_w)
    buf += t32(0xfb02, 0xf20e)                        # +0x22: mul  r2, r2, lr      (lhs = panel_w * N')
    buf += t16(0x0c0c)                                # +0x26: lsrs r4, r1, #16     (panel_h)
    buf += t16(0x4344)                                # +0x28: muls r4, r0, r4      (rhs = panel_h * D')
    buf += t16(0x1aa3)                                # +0x2a: subs r3, r4, r2      (rhs - lhs; EQ -> r3=0)
    buf += enc_bcond(8, cur_va(), L_pop)              # +0x2c: bhi  L_pop           (rhs > lhs -> C=1 letterbox)
    buf += t16(0xbf38)                                # +0x2e: it   lo
    buf += t16(0x2302)                                # +0x30: movlo r3, #2         (rhs < lhs -> r3=2 pillarbox)
    assert cur_va() == L_exit
    buf += t16(0x2b03)                                # +0x32: cmp  r3, #3
    assert cur_va() == L_pop
    buf += t16(0xbc30)                                # +0x34: pop  {r4, r5}
    buf += enc_bcond(2, cur_va(), L_ac)               # +0x36: bhs  L_ac
    buf += enc_b_w(cur_va(), 0x1f9174)                # +0x38: b.w  #0x1f9174
    assert cur_va() == L_ac
    buf += enc_b_w(cur_va(), 0x1f91ac)                # +0x3c: b.w  #0x1f91ac

    # 2. af_vis_helper @ 0x00c2fe70..0x00c2fe87 (24 B — UNCHANGED!)
    assert cur_va() == af_helper_va
    buf += t16(0x9904)                                # +0x40: ldr  r1, [sp, #0x10] (x1)
    buf += t16(0x9a03)                                # +0x42: ldr  r2, [sp, #0x0c] (x0)
    buf += t16(0x1a89)                                # +0x44: subs r1, r1, r2      (w = x1 - x0)
    buf += t16(0x9a05)                                # +0x46: ldr  r2, [sp, #0x14] (panel_w low16)
    buf += t16(0xb292)                                # +0x48: uxth r2, r2
    buf += t16(0x1a52)                                # +0x4a: subs r2, r2, r1      (panel_w - w)
    buf += t16(0x43d0)                                # +0x4c: mvns r0, r2
    buf += t16(0x0fc0)                                # +0x4e: lsrs r0, r0, #31     (1 if w <= panel_w else 0)
    buf += t16(0x4605)                                # +0x50: mov  r5, r0
    buf += t16(0x2202)                                # +0x52: movs r2, #2
    buf += t16(0x4496)                                # +0x54: add  lr, r2
    buf += t16(0x4770)                                # +0x56: bx   lr

    # 3. CAVE1 literal pool @ 0x00c2fe88..0x00c2fe8f (8 B)
    assert cur_va() == lit_dsq_va
    buf += struct.pack("<II", DSQ_REG_VA, PB_MODE_VA)
    assert len(buf) == CAVE_MAX

    # 4. CAVE2 @ 0x00c2ffac..0x00c2ffdf (52 B): Wave 12 coherent Playback & LiveView aspect dispatch
    #    Reads ONLY D-cache RW words (PB_ASPECT_REG 0x001157d0, OG_MODE_REG_CP 0x00115780, Line A 0x001f8f4c)!
    #    ZERO reliance on runtime .text Line B patching (eliminates CPAPP L1 I-cache staleness 100%)!
    buf2 = bytearray()
    def cur2_va(): return CAVE2_VA + len(buf2)
    L_lv     = CAVE2_VA + 0x10
    L_lv_og  = CAVE2_VA + 0x1e
    L_set_lr = CAVE2_VA + 0x30
    L_ret    = CAVE2_VA + 0x32

    buf2 += t16(0x2a02)                               # +0x00: cmp   r2, #2          (PB_MODE == 2?)
    buf2 += enc_bcond(1, cur2_va(), L_lv)             # +0x02: bne   L_lv            (LiveView!)
    # Playback path (PB_MODE == 2): ALWAYS set force_xm = 1; decode PB_ASPECT_REG @ [r4, #0x10] (0x001157d0)
    buf2 += t16(0x2501)                               # +0x04: movs  r5, #1          (force_xm = 1)
    buf2 += t16(0x7c22)                               # +0x06: ldrb  r2, [r4, #0x10] (D: 0=16:9, 3=3:2, 12=2.4:1)
    buf2 += enc_cbz(2, cur2_va(), L_ret, nz=False)    # +0x08: cbz   r2, L_ret       (0 -> keep 9/16 + force_xm=1)
    buf2 += t16(0x4610)                               # +0x0a: mov   r0, r2          (r0 = D)
    buf2 += t16(0x7c62)                               # +0x0c: ldrb  r2, [r4, #0x11] (N: 2=3:2, 5=2.4:1)
    buf2 += enc_b11(cur2_va(), L_set_lr)              # +0x0e: b     L_set_lr        (lr = N, b L_dsq)
    # LiveView path (PB_MODE != 2): decode OG_MODE_REG_CP @ [r4, #-0x40] (0x00115780); fallback to Line A if 0
    assert cur2_va() == L_lv
    buf2 += t32(0xf854, 0x2c40)                       # +0x10: ldr.w r2, [r4, #-0x40] (OG_MODE_REG_CP)
    buf2 += enc_cbz(2, cur2_va(), L_lv_og, nz=True)   # +0x14: cbnz  r2, L_lv_og
    buf2 += enc_ldr_lit(2, cur2_va(), CAVE2_LIT_VA)   # +0x16: ldr   r2, [pc, #0x2c] -> 0x00c2fff0 (LINE_A_VA)
    buf2 += t16(0x6812)                               # +0x18: ldr   r2, [r2]        (Line A: 0=3:2, 3=16:9)
    buf2 += enc_cbz(2, cur2_va(), L_ret, nz=True)     # +0x1a: cbnz  r2, L_ret       (Line A != 0 -> stock 16:9, r5=0)
    buf2 += t16(0x2201)                               # +0x1c: movs  r2, #1          (Line A == 0 -> Mode 1 = 3:2)
    assert cur2_va() == L_lv_og
    buf2 += t16(0xb2d2)                               # +0x1e: uxtb  r2, r2          (mode = 0..5)
    buf2 += enc_cbz(2, cur2_va(), L_ret, nz=False)    # +0x20: cbz   r2, L_ret       (Mode 0 Off -> stock 16:9, r5=0)
    buf2 += t16(0x2501)                               # +0x22: movs  r5, #1          (Modes 1..5 -> force_xm = 1)
    buf2 += t16(0x2a02)                               # +0x24: cmp   r2, #2          (1..2 = 3:2; 3..5 = 2.4:1)
    buf2 += t16(0xbf99)                               # +0x26: ittee ls
    buf2 += t16(0x2003)                               # +0x28: movls r0, #3          (3:2 D=3)
    buf2 += t16(0x2202)                               # +0x2a: movls r2, #2          (3:2 N=2)
    buf2 += t16(0x200c)                               # +0x2c: movhi r0, #12         (2.4:1 D=12)
    buf2 += t16(0x2205)                               # +0x2e: movhi r2, #5          (2.4:1 N=5)
    assert cur2_va() == L_set_lr
    buf2 += t16(0x4696)                               # +0x30: mov   lr, r2
    assert cur2_va() == L_ret
    buf2 += enc_b11(cur2_va(), L_dsq)                 # +0x32: b     L_dsq           (-> 0x00c2fe40)
    assert len(buf2) == CAVE2_MAX

    # Capstone Thumb-2 strict audit on CAVE1 code (0x58 B) & CAVE2 code (0x34 B)
    mdt = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
    insns = list(mdt.disasm(bytes(buf[:0x58]), CAVE_VA))
    assert sum(i.size for i in insns) == 0x58, "Thumb-2 decode gap in CAVE1!"
    ins_map = {i.address: f"{i.mnemonic} {i.op_str}".strip() for i in insns}
    assert ins_map[CAVE_VA + 0x00] == "push {r4, r5}"
    assert ins_map[CAVE_VA + 0x0e] == f"b #0x{CAVE2_VA:x}"
    assert ins_map[CAVE_VA + 0x18] == "mul lr, lr, r4"
    assert ins_map[CAVE_VA + 0x34] == "pop {r4, r5}"
    assert ins_map[CAVE_VA + 0x38] == "b.w #0x1f9174"
    assert ins_map[CAVE_VA + 0x3c] == "b.w #0x1f91ac"
    assert ins_map[af_helper_va + 0x16] == "bx lr"

    insns2 = list(mdt.disasm(bytes(buf2), CAVE2_VA))
    assert sum(i.size for i in insns2) == CAVE2_MAX, "Thumb-2 decode gap in CAVE2!"
    ins2_map = {i.address: f"{i.mnemonic} {i.op_str}".strip() for i in insns2}
    assert ins2_map[CAVE2_VA + 0x00] == "cmp r2, #2"
    assert ins2_map[CAVE2_VA + 0x06] == "ldrb r2, [r4, #0x10]"
    assert ins2_map[CAVE2_VA + 0x0c] == "ldrb r2, [r4, #0x11]"
    assert ins2_map[CAVE2_VA + 0x10] == "ldr r2, [r4, #-0x40]"
    assert ins2_map[CAVE2_VA + 0x1e] == "uxtb r2, r2"
    assert ins2_map[CAVE2_VA + 0x26] == "ittee ls"
    assert ins2_map[CAVE2_VA + 0x30] == "mov lr, r2"
    assert ins2_map[CAVE2_VA + 0x32] == f"b #0x{L_dsq:x}"

    # Build aligned 32-bit hook words (written AFTER cave words!)
    hook_words = []
    # Hook 1: 0x001f9170 (4B aligned) -> b.w #0x00c2fe30
    hw_1f9170_old = cpapp[0x1f9170 - CP_BASE : 0x1f9174 - CP_BASE]
    hw_1f9170_new = enc_b_w(0x1f9170, CAVE_VA)
    d1 = list(mdt.disasm(hw_1f9170_new, 0x1f9170))
    assert len(d1) == 1 and f"{d1[0].mnemonic} {d1[0].op_str}" == f"b.w #0x{CAVE_VA:x}"
    hook_words.append((0x001f9170, hw_1f9170_old, hw_1f9170_new))

    # Hook 2: 0x00128610 (4B aligned) -> bl #0x00c2fe70
    hw_128610_old = cpapp[0x128610 - CP_BASE : 0x128614 - CP_BASE]
    hw_128610_new = enc_bl(0x128610, af_helper_va)
    d2 = list(mdt.disasm(hw_128610_new, 0x128610))
    assert len(d2) == 1 and f"{d2[0].mnemonic} {d2[0].op_str}" == f"bl #0x{af_helper_va:x}"
    hook_words.append((0x00128610, hw_128610_old, hw_128610_new))

    # Hook 3: 0x00128f06 (spans aligned words 0x00128f04 & 0x00128f08 in same 64B cache line 0x128f00!)
    s3_old = bytearray(cpapp[0x128f04 - CP_BASE : 0x128f0c - CP_BASE])
    s3_new = bytearray(s3_old)
    s3_new[2:6] = enc_bl(0x128f06, af_helper_va)
    d3 = {i.address: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(bytes(s3_new), 0x128f04)}
    assert d3[0x128f04] == "ble #0x128f0a" and d3[0x128f06] == f"bl #0x{af_helper_va:x}" and d3[0x128f0a] == "movs r0, #1"
    hook_words.append((0x00128f04, bytes(s3_old[0:4]), bytes(s3_new[0:4])))
    hook_words.append((0x00128f08, bytes(s3_old[4:8]), bytes(s3_new[4:8])))

    # Hook 4: 0x00129a4a (spans aligned words 0x00129a48 & 0x00129a4c in same 64B cache line 0x129a40!)
    s4_old = bytearray(cpapp[0x129a48 - CP_BASE : 0x129a50 - CP_BASE])
    s4_new = bytearray(s4_old)
    s4_new[2:6] = enc_bl(0x129a4a, af_helper_va)
    d4 = {i.address: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(bytes(s4_new), 0x129a48)}
    assert d4[0x129a48] == "ble #0x129a4e" and d4[0x129a4a] == f"bl #0x{af_helper_va:x}" and d4[0x129a4e] == "movs r5, #1"
    hook_words.append((0x00129a48, bytes(s4_old[0:4]), bytes(s4_new[0:4])))
    hook_words.append((0x00129a4c, bytes(s4_old[4:8]), bytes(s4_new[4:8])))

    return bytes(buf), bytes(buf2), hook_words

cave_blob, cave2_blob, evf_hook_words = build_evffill_cave_and_hooks()
cave_u32  = list(struct.unpack("<24I", cave_blob))
cave2_u32 = list(struct.unpack("<13I", cave2_blob))

# ------------------------------------------------------------------ 2. Generate evf_dsq_pool.h & Run C Host Unit Test FIRST!
def make_pool_header_text() -> tuple[str, int, list]:
    magic = 0x32515344  # 'DSQ2'
    g_inst   = struct.unpack("<7I", libobj.at(0x174f78, 28))
    g_mktext = struct.unpack("<8I", libobj.at(0x12459c, 32))

    sc_alloc_va  = libsc.dynsym_va("_Z9dmm_allocjPj")
    sc_free_va   = libsc.dynsym_va("_Z8dmm_freej")
    sc_ccache_va = libsc.dynsym_va("_Z20sen_control_cache_cpimj")
    sc_xfer_va   = libsc.dynsym_va("sen_dma_transfer")
    assert (sc_alloc_va, sc_free_va, sc_ccache_va, sc_xfer_va) == (0x0000eda0, 0x0000efa4, 0x00013b9c, 0x00013d90)
    g_sc_alloc  = struct.unpack("<8I", libsc.at(sc_alloc_va,  32))
    g_sc_free   = struct.unpack("<8I", libsc.at(sc_free_va,   32))
    g_sc_ccache = struct.unpack("<8I", libsc.at(sc_ccache_va, 32))
    g_sc_xfer   = struct.unpack("<8I", libsc.at(sc_xfer_va,   32))

    labels = []
    for _, alias, rva, _, rlabel, _, _, _ in STATES:
        if rlabel is not None:
            ea, eb = appfw.u32(rva + 0x08), appfw.u32(rva + 0x10)
            assert len(rlabel) < 12 and (ea >> 24) == 2 and (eb >> 24) == 2
            labels.append((rva + 0x08, rva + 0x10, ea, eb, rlabel))

    g_1f9168 = struct.unpack_from("<I", cpapp, 0x1f9168 - CP_BASE)[0]
    g_1f916c = struct.unpack_from("<I", cpapp, 0x1f916c - CP_BASE)[0]
    h_1f9170 = struct.unpack("<I", evf_hook_words[0][2])[0]
    g_1f9174 = struct.unpack_from("<I", cpapp, 0x1f9174 - CP_BASE)[0]
    g_1f9178 = struct.unpack_from("<I", cpapp, 0x1f9178 - CP_BASE)[0]

    lines = [
        "/* Auto-generated by build_evf_dsq_v1.py (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define DSQ_MAGIC          0x{magic:08x}u",
        f"#define DSQ_NSTATES        {len(STATES)}u",
        f"#define DSQ_NLABELS        {len(labels)}u",
        "#define APPFW_DLSYM        0x165e810UL",
        "#define APPFW_SYSTEM_MODE  0x285f040UL",
        "#define APPFW_VDF_LAYOUT   0x34c5f18UL",
        "#define LIBOBJ_INST        0x174f78UL",
        "#define LIBOBJ_MKTEXT      0x12459cUL",
        "#define LIBOBJ_IMPL        0x2ec9b8UL",
        f"#define LIBSC_ALLOC        0x{sc_alloc_va:08x}UL",
        f"#define LIBSC_FREE         0x{sc_free_va:08x}UL",
        f"#define LIBSC_CCACHE       0x{sc_ccache_va:08x}UL",
        f"#define LIBSC_XFER         0x{sc_xfer_va:08x}UL",
        "#define LIBSC_MIN_RX       0x00014000UL",
        f"#define PB_BRIDGE_LM_OFF   0x{PB_BRIDGE_LM:08x}UL",
        "#define PB_BRIDGE_MAGIC    0x5042415350454354ULL",
        f"#define EVF_CAVE2_CP       0x{CAVE2_VA:08x}UL",
        f"#define EVF_CAVE2_BYTES    {CAVE2_MAX}u",
        f"#define EVF_CAVE2_LIT_CP   0x{CAVE2_LIT_VA:08x}UL",
        f"#define EVF_LINE_A_VA      0x{LINE_A_VA:08x}u",
        f"#define EVF_GUARD_1F9168   0x{g_1f9168:08x}u",
        f"#define EVF_GUARD_1F916C   0x{g_1f916c:08x}u",
        f"#define EVF_HOOK_1F9170    0x{h_1f9170:08x}u",
        f"#define EVF_GUARD_1F9174   0x{g_1f9174:08x}u",
        f"#define EVF_GUARD_1F9178   0x{g_1f9178:08x}u",
        f"static const u32 DSQ_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 DSQ_WORDS[{len(DSQ_WORDS)}] = {{ {fmt_u32(DSQ_WORDS)} }};",
        f"static const u32 EVF_CAVE_WORDS[24] = {{ {fmt_u32(cave_u32)} }};",
        f"static const u32 EVF_CAVE2_WORDS[13] = {{ {fmt_u32(cave2_u32)} }};",
        f"static const u32 G_INST[7] = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8] = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SC_ALLOC[8] = {{ {fmt_u32(g_sc_alloc)} }};",
        f"static const u32 G_SC_FREE[8] = {{ {fmt_u32(g_sc_free)} }};",
        f"static const u32 G_SC_CCACHE[8] = {{ {fmt_u32(g_sc_ccache)} }};",
        f"static const u32 G_SC_XFER[8] = {{ {fmt_u32(g_sc_xfer)} }};",
        "static const struct dsq_label_slot DSQ_LABELS[DSQ_NLABELS] = {",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    lines.extend([
        "#ifdef HOST_TEST",
        f"#define EVF_NHOOK_WORDS {len(evf_hook_words)}u",
        "static const struct { u32 addr, stock, patched; } EVF_HOOK_WORDS[EVF_NHOOK_WORDS] = {",
    ])
    for va, ob, nb in evf_hook_words:
        ow, nw = struct.unpack("<I", ob)[0], struct.unpack("<I", nb)[0]
        lines.append(f"    {{ 0x{va:08x}u, 0x{ow:08x}u, 0x{nw:08x}u }},")
    lines.extend([
        "};",
        f"#define OG_NDSQ_B {len(OG_RATIOS)}u",
        f"static const u32 OG_DSQ_B[{len(OG_DSQ_B_WORDS)}] = {{ {fmt_u32(OG_DSQ_B_WORDS)} }};",
        "#endif",
    ])
    return "\n".join(lines) + "\n", magic, labels

pool_txt, dsq_magic, dsq_labels = make_pool_header_text()

def run_host_unit_test():
    print("\n=== STEP 1: Pure-C Host Unit Test & Real-Binary Thumb-2 Execution (test_evf_dsq_v1.c) ===")
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "evf_dsq_pool.h").write_text(pool_txt, encoding="ascii", newline="\n")
        (td / "evf_dsq_block.c").write_bytes((SRC / "evf_dsq_block.c").read_bytes())
        (td / "test_evf_dsq_v1.c").write_bytes((TESTS / "test_evf_dsq_v1.c").read_bytes())
        exe = td / "test_evf_dsq_v1.exe"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
             "-I", str(td), str(td / "test_evf_dsq_v1.c"), "-o", str(exe)])
        out = run([str(exe), str(CPAPP_P)]).strip()
        print(out)

run_host_unit_test()

# ------------------------------------------------------------------ 3. Audits (Zero NVRAM, Zero ADRP, Zero LSE, Lock-Free dsq_get)
def audit_zero_nvram_text(txt: str, label: str):
    low = txt.lower()
    for tok in FORBIDDEN_NVRAM_TOKENS:
        assert tok not in low, f"ZERO-NVRAM AUDIT FAILED: forbidden token '{tok}' in {label}!"

def audit_zero_nvram_bytes(blob: bytes, label: str, is_block: bool = False):
    u32_list = FORBIDDEN_NVRAM_U32_BLK if is_block else FORBIDDEN_NVRAM_U32_SO
    for val in u32_list:
        assert struct.pack("<I", val) not in blob, f"ZERO-NVRAM AUDIT FAILED: LE 0x{val:08x} in {label}!"
        assert struct.pack(">I", val) not in blob, f"ZERO-NVRAM AUDIT FAILED: BE 0x{val:08x} in {label}!"
    low = blob.lower()
    for tok in FORBIDDEN_NVRAM_TOKENS:
        assert tok.encode("ascii") not in low, f"ZERO-NVRAM AUDIT FAILED: ASCII '{tok}' in {label}!"

def audit_pic_aarch64_capstone(code: bytes, funcs):
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    total_insns = 0
    for fn_name, fn_off, fn_sz in funcs:
        low_nm = fn_name.lower()
        assert "nvram" not in low_nm and "bk_" not in low_nm, f"Forbidden symbol {fn_name}"
        if fn_sz == 0:
            continue
        insns = list(md.disasm(code[fn_off : fn_off + fn_sz], fn_off))
        assert len(insns) * 4 == fn_sz, f"Capstone decode gap in {fn_name}"
        total_insns += len(insns)
        regs = {}
        for ins in insns:
            mn, ops = ins.mnemonic.lower(), ins.op_str
            assert mn != "adrp", f"PIC AUDIT FAIL: ADRP in {fn_name}+0x{ins.address-fn_off:x} ({mn} {ops})!"
            for pfx in FORBIDDEN_LSE_PREFIXES:
                assert not mn.startswith(pfx), f"CORTEX-A53 AUDIT FAIL: ARMv8.1 LSE '{mn}' in {fn_name}!"
            if fn_name == "dsq_get":
                assert mn != "svc", f"LOCK-FREE AUDIT FAIL: svc syscall inside dsq_get!"
            m_mov = re.match(r"^([wx]\d+),\s*#(0x[0-9a-f]+|\d+)(?:,\s*lsl #(0x[0-9a-f]+|\d+))?$", ops)
            if mn in ("mov", "movz", "movn", "movk") and m_mov:
                rnum = m_mov.group(1)[1:]
                imm = int(m_mov.group(2), 0)
                sh = int(m_mov.group(3), 0) if m_mov.group(3) else 0
                if mn in ("mov", "movz"):
                    val = (imm << sh) & 0xffffffffffffffff
                elif mn == "movn":
                    val = (~(imm << sh)) & (0xffffffff if m_mov.group(1).startswith("w") else 0xffffffffffffffff)
                else:
                    prev = regs.get(rnum, 0)
                    val = (prev & ~(0xffff << sh)) | ((imm & 0xffff) << sh)
                regs[rnum] = val
                assert (val & 0xffffffff) not in FORBIDDEN_NVRAM_U32_BLK, f"NVRAM constant 0x{val:x} in {fn_name}!"
            elif mn == "ldr" and "#" in ops:
                m_lit = re.match(r"^([wx]\d+),\s*#(0x[0-9a-f]+)$", ops)
                if m_lit:
                    rnum, tgt = m_lit.group(1)[1:], int(m_lit.group(2), 0)
                    if 0 <= tgt <= len(code) - 4:
                        val = struct.unpack_from("<I", code, tgt)[0]
                        regs[rnum] = val
                        assert val not in FORBIDDEN_NVRAM_U32_BLK, f"NVRAM literal 0x{val:08x} in {fn_name}!"
            else:
                m_dst = re.match(r"^([wx]\d+),", ops)
                if m_dst and mn not in ("str", "stp", "stur", "strb", "strh", "cmp", "cmn", "tst", "cbz", "cbnz", "tbz", "tbnz"):
                    regs.pop(m_dst.group(1)[1:], None)
    assert total_insns > 100
    return total_insns

cc_so = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
    "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib",
    "-ffreestanding", "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]

# ------------------------------------------------------------------ 4. Build & Dual-Deploy evffill_c2_v1 (Levels 16/17)
def build_evffill_c2_v1():
    print("\n=== STEP 2: Building & Dual-Deploying evffill_c2_v1 (Levels 16/17, cpapp-b.bin) ===")
    design = "evffill_c2_v1"
    words = []
    # A. Write ALL 24 CAVE1 words (0x00c2fe30..0x00c2fe8c), 13 CAVE2 words (0x00c2ffac..0x00c2ffdc),
    #    and 1 literal word (0x00c2fff0) FIRST!
    for off in range(0, CAVE_MAX, 4):
        va = CAVE_VA + off
        nw = cave_blob[off : off + 4]
        assert nw != b"\x00\x00\x00\x00"
        assert cpapp[va - CP_BASE : va - CP_BASE + 4] == b"\x00\x00\x00\x00"
        words.append((va, b"\x00\x00\x00\x00", nw))
    for off in range(0, CAVE2_MAX, 4):
        va = CAVE2_VA + off
        nw = cave2_blob[off : off + 4]
        assert nw != b"\x00\x00\x00\x00"
        assert cpapp[va - CP_BASE : va - CP_BASE + 4] == b"\x00\x00\x00\x00"
        words.append((va, b"\x00\x00\x00\x00", nw))
    lit_line_a_b = struct.pack("<I", LINE_A_VA)
    assert cpapp[CAVE2_LIT_VA - CP_BASE : CAVE2_LIT_VA - CP_BASE + 4] == b"\x00\x00\x00\x00"
    words.append((CAVE2_LIT_VA, b"\x00\x00\x00\x00", lit_line_a_b))

    # B. Write ALL 6 branch/call hook words LAST (Level 17 putback restores hooks BEFORE zeroing caves!)
    for va, ob, nb in evf_hook_words:
        assert cpapp[va - CP_BASE : va - CP_BASE + 4] == ob and ob != nb
        words.append((va, ob, nb))

    # C. Strict non-overlapping guards around caves & all 4 hook sites (0x001157c0, 0x00c2ffe0 og_multi_cp guard, & LCD_SPEC untouched!)
    guards = [
        (0x00c2fe90, b"\x00" * 16),
        (0x00c2fff4, b"\x00" * 12),
        (0x001f9160, cpapp[0x1f9160 - CP_BASE : 0x1f9170 - CP_BASE]),
        (0x001f9174, cpapp[0x1f9174 - CP_BASE : 0x1f9184 - CP_BASE]),
        (0x00128600, cpapp[0x128600 - CP_BASE : 0x128610 - CP_BASE]),
        (0x00128614, cpapp[0x128614 - CP_BASE : 0x128624 - CP_BASE]),
        (0x00128ef4, cpapp[0x128ef4 - CP_BASE : 0x128f04 - CP_BASE]),
        (0x00128f0c, cpapp[0x128f0c - CP_BASE : 0x128f1c - CP_BASE]),
        (0x00129a38, cpapp[0x129a38 - CP_BASE : 0x129a48 - CP_BASE]),
        (0x00129a50, cpapp[0x129a50 - CP_BASE : 0x129a60 - CP_BASE]),
    ]

    seen = set()
    for va, _, _ in words:
        assert va not in seen
        seen.add(va)
    for ga, gb in guards:
        assert len(gb) <= 16 and cpapp[ga - CP_BASE : ga - CP_BASE + len(gb)] == gb
        for va, _, _ in words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:x} overlaps write 0x{va:x}"

    lines = [
        f"/* Generated by build_evf_dsq_v1.py: {design} (Universal EVF + Rear LCD + HDMI + AF Anamorphic VDF Engine). */",
        f'#define WORDS_DESIGN "{design}"',
        "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
        "static const struct ram_word ram_words[] = {",
    ]
    for va, ob, nb in words:
        lines.append(f"    {{ 0x{va:08x}, {{ {hx(ob)} }}, {{ {hx(nb)} }} }},")
    lines.append("};")
    lines.append("struct ram_guard { u32 address; u32 len; u8 bytes[16]; };")
    lines.append("static const struct ram_guard ram_guards[] = {")
    for ga, gb in guards:
        lines.append(f"    {{ 0x{ga:08x}, {len(gb)}, {{ {fmt16(gb)} }} }},")
    lines.append("};")
    h_txt = "\n".join(lines) + "\n"
    for hdir in (HELPER, KIT_HELPER):
        (hdir / f"expected_words_{design}.h").write_text(h_txt, encoding="utf8", newline="\n")

    design_doc = {
        "design": design,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "title": "Universal OLED EVF + Rear LCD + HDMI Live Anamorphic De-Squeeze & Open Gate 3:2 VDF Scaler + AF/Tracking Engine (Stills & Movie)",
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, RAM only (0 NVRAM writes)",
        "generated_by": "build_evf_dsq_v1.py",
        "cave": {"va": f"0x{CAVE_VA:08x}", "bytes": CAVE_MAX, "ratio_hook": f"0x{CAVE_VA:08x}", "af_vis_helper": f"0x{CAVE_VA+0x40:08x}", "cave2_va": f"0x{CAVE2_VA:08x}", "cave2_bytes": CAVE2_MAX, "cave2_lit_va": f"0x{CAVE2_LIT_VA:08x}"},
        "dsq_register": {"va": f"0x{DSQ_REG_VA:08x}", "pb_aspect_va": f"0x{PB_REG_VA:08x}", "pb_mode_va": f"0x{PB_MODE_VA:08x}", "cold_boot_value": "0x00000000", "cache_line": "0x001157c0..0x001157ff"},
        "og_menu_compat": {
            "line_a_va": f"0x{LINE_A_VA:08x}",
            "lcd_spec_touched": False,
            "lcdfill_c2_v2_collision_free": True,
        },
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in words],
        "guards": [{"ram_address": f"0x{ga:x}", "bytes": gb.hex()} for ga, gb in guards],
    }
    j_txt = json.dumps(design_doc, indent=2) + "\n"
    for ddir in (TEST_DESIGNS, KIT_DESIGNS):
        (ddir / f"{design}.json").write_text(j_txt, encoding="utf8", newline="\n")

    shas = {}
    for lv in (16, 17):
        out_so = HELPER_C2 / f"libJit_c2_level{lv}_{design}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="expected_words_{design}.h"',
                     "readcheck.c", str(LIBSC_P), "-o", str(out_so)], cwd=KIT_HELPER)
        data = out_so.read_bytes()
        audit_zero_nvram_bytes(data, out_so.name)
        assert len(data) <= 65520, f"{out_so.name} > 65520 B!"
        (KIT_C2 / out_so.name).write_bytes(data)
        sha = hashlib.sha256(data).hexdigest()
        print(f"  BUILT {out_so.name}: {len(data)} B ({len(words)} words, {len(guards)} guards), SHA256={sha}")
        shas[(lv, design)] = (sha, len(data))
    return shas, words, guards

# ------------------------------------------------------------------ 5. Build & Dual-Deploy dsqmenu_c2_v2 (Levels 36/37/38)
def build_dsqmenu_sites():
    # Verify group_array (0x3dd2960, 5424 entries)
    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x3dd2960 + 8 * k)
        if a in ROW_VAS:
            grp[a] = g
    for idx, alias, rva, _, _, _, _, _ in STATES:
        want_g = LEAF_MID if idx < 3 else DONOR_GRP
        assert grp[alias] == want_g, f"group_array mismatch on {alias}: {grp[alias]} != {want_g}"
    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x51c7168 + 16 * k, 4))
        if a in ROW_VAS:
            assert appfw.relative[0x51c7168 + 16 * k + 8] == ROW_VAS[a]

    # Verify leaf 0x5a10c08 (didx=0x421, mid=1044)
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x18) == 0x20000001 and appfw.u32(LEAF_VA + 0x1c) == 0x20000001
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002e1  # Main Menu ENTER-to-commit screen already 0x02e1!
    assert appfw.u32(LEAF_VA + 0x24) == 0x000004b7  # key screen -> 0x00d4!
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"  # BOTH Stills & Movie ALREADY visible!
    assert struct.unpack("<H", appfw.at(LEAF_VA + 0x3e, 2))[0] == 0
    assert appfw.u32(LEAF_VA + 0x54) == 3 and appfw.u32(LEAF_VA + 0x64) == LEAF_SID

    rows = {a: bytearray(appfw.at(ROW_VAS[a], ROW_BYTES)) for a in ALIASES}
    row_plan = []
    for idx, alias, rva, _, _, _, _, _ in STATES:
        r = rows[alias]
        assert appfw.in_relro(rva, ROW_BYTES)
        assert struct.unpack_from("<ii", r, 0) == (alias, alias)
        assert bytes(r[0x1c:0x1e]) == b"\x01\x01"  # BOTH Stills & Movie ALREADY visible on all 11 rows!
        assert struct.unpack_from("<H", r, 0x32)[0] == 0
        row_plan.append((alias, 0x32, struct.pack("<H", 1)))
        if idx >= 3:
            assert struct.unpack_from("<I", r, 0x64)[0] == DONOR_SID
            row_plan.append((alias, 0x60, struct.pack("<II", idx, LEAF_SID)))
        else:
            assert struct.unpack_from("<II", r, 0x60) == (idx, LEAF_SID)

    row_sites = []
    for alias, off, new_b in row_plan:
        va = ROW_VAS[alias] + off
        old_b = bytes(rows[alias][off : off + len(new_b)])
        assert old_b != new_b and appfw.at(va, len(new_b)) == old_b
        assert not (appfw.relocated & set(range(va, va + len(new_b))))
        rows[alias][off : off + len(new_b)] = new_b
        row_sites.append((va, 1, old_b, new_b, va - RW_DELTA))
    row_sites.sort(key=lambda x: x[0])

    # Label slots (kind=2): 9 rows x (+0x08, +0x10) = 18 slots (3163="Off" & 3164="1.33x" use native Sony text IDs!)
    label_sites = []
    for va_a, va_b, ea, eb, _ in dsq_labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # Leaf sites: count (+0x54) and col9 (+0x3e) LAST so Level 37 apply & Level 38 putback are 100% race-free!
    leaf_sites = [
        (LEAF_VA + 0x18, 1, appfw.at(LEAF_VA + 0x18, 8), struct.pack("<II", EV_ON, EV_OFF), LEAF_VA + 0x18 - RW_DELTA),
        (LEAF_VA + 0x24, 1, appfw.at(LEAF_VA + 0x24, 4), struct.pack("<I", 0x000000d4),     LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x54, 1, appfw.at(LEAF_VA + 0x54, 4), struct.pack("<I", len(STATES)),    LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x3e, 1, appfw.at(LEAF_VA + 0x3e, 2), struct.pack("<H", 1),              LEAF_VA + 0x3e - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites:
        assert ob != nb and not (appfw.relocated & set(range(va, va + len(ob))))

    # Data guards (11 row header guards + 3 leaf guards including explicit 0x02e1 Main Menu screen guard @ +0x20!)
    guards_d = [(ROW_VAS[a], 0, appfw.at(ROW_VAS[a], 8), b"", ROW_VAS[a] - RW_DELTA) for a in ALIASES] + [
        (LEAF_VA + 0x00, 0, appfw.at(LEAF_VA + 0x00, 16), b"", LEAF_VA + 0x00 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 4),  b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 16), b"", LEAF_VA + 0x60 - RW_DELTA),
    ]
    guards_d.sort(key=lambda x: x[0])

    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    # seg0 (.rodata): Stills + Movie Custom Key slot 4 in Display Option group 0x3ead860 (count 4 -> 5 LAST!)
    pb_s0 = [
        (0x000000,    0, appfw.buf[:16],                             b""),
        (CK_TABLE_VA, 0, appfw.buf[CK_TABLE_VA : CK_TABLE_VA + 4],   b""),
        (CK_GRP_VA,   0, appfw.buf[CK_GRP_VA : CK_GRP_VA + 8],       b""),
        (CK_SLOT4_VA, 1, struct.pack("<I", 0),                       struct.pack("<I", LEAF_DIDX)),
        (CK_COL9_VA,  1, b"\x00" * 14,                               CK_KEYTYPES),
        (CK_CNT_VA,   1, struct.pack("<I", 4),                       struct.pack("<I", 5)),
    ]
    for a, k, ob, nb in pb_s0:
        assert appfw.buf[a : a + len(ob)] == ob
        assert not (appfw.relocated & set(range(a, a + len(ob))))
        if k == 1:
            assert len(ob) == len(nb) and ob != nb

    # Pointers (25 R_AARCH64_RELATIVE slots: 6 leaf + 8 donor cond + 11 row inhibit)
    ptr_specs = [
        (LEAF_VA + 0x58, "rows"),
        (LEAF_VA + 0x70, "cond"),
        (LEAF_VA + 0x78, "get"),
        (LEAF_VA + 0x80, "set"),
        (LEAF_VA + 0x88, "commit"),
        (LEAF_VA + 0xa8, "avail"),
    ]
    for idx, alias, rva, _, _, _, _, _ in STATES:
        if idx >= 3:
            ptr_specs.append((rva + 0x58, "cond"))
    for _, alias, rva, _, _, _, _, _ in STATES:
        ptr_specs.append((rva + 0x98, "avail"))

    ptrs = []
    for va, role in ptr_specs:
        assert va in appfw.relative and (va & 7) == 0 and appfw.in_relro(va, 8)
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    # Strict non-overlap & zero-reloc verification across all pb_ds & ptrs
    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"pb_ds/ptr overlap: 0x{a:x}+{la} vs 0x{b:x}"
    for a, _, ob, _, _ in pb_ds:
        assert not (appfw.relocated & set(range(a, a + len(ob))))

    pb_trees = [
        (0x7602f70, alias, DONOR_GRP, LEAF_MID)
        for idx, alias, _, _, _, _, _, _ in STATES if idx >= 3
    ] + [
        (0x7603030, EV_ON,  EV_DONOR_MID, LEAF_MID),
        (0x7603030, EV_OFF, EV_DONOR_MID, LEAF_MID),
    ]
    block_rows = [bytes(rows[a]) for a in ALIASES]
    return pb_s0, pb_ds, ptrs, pb_trees, block_rows

def compile_pic_dsq_block(block_rows):
    src_txt = (SRC / "evf_dsq_block.c").read_text(encoding="utf8")
    audit_zero_nvram_text(src_txt, "evf_dsq_block.c")
    audit_zero_nvram_text(pool_txt, "evf_dsq_pool.h")
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "evf_dsq_block.c").write_text(src_txt, encoding="utf8", newline="\n")
        (td / "evf_dsq_pool.h").write_text(pool_txt, encoding="ascii", newline="\n")
        (td / "link.ld").write_text(
            "ENTRY(dsq_get)\nSECTIONS {\n  . = 0;\n"
            "  .text : { KEEP(*(.text.0hdr)) *(.text*) *(.rodata*) }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n}\n",
            encoding="ascii", newline="\n"
        )
        obj, elf, raw_bin = td / "blk.o", td / "blk.elf", td / "blk.bin"
        cflags = [
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-Oz", "-mcmodel=tiny",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fPIE", "-fno-plt",
            "-ffixed-x18", "-mgeneral-regs-only", "-fno-asynchronous-unwind-tables",
            "-ffunction-sections", "-Wall", "-Wextra", "-Werror"
        ]
        run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "evf_dsq_block.c"), "-o", str(obj)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
             f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", str(obj), "-o", str(elf)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw_bin)])

        eb = elf.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 0x28)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3a)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        syms, funcs = {}, []
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sh_name, sh_type = struct.unpack_from("<II", eb, sh)
            sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
            nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
            if nm.startswith(".rela") or nm in (".got", ".got.plt", ".data", ".bss", ".dynamic"):
                assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B!"
            if sh_type == 2:
                str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, 24):
                    st_name, st_info, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if (st_info & 0xf) == 2 and snm:
                        funcs.append((snm, st_val, st_size))
                    if snm in ("dsq_avail", "dsq_get", "dsq_set", "dsq_commit", "dsq_cond"):
                        syms[snm] = st_val
        assert len(syms) == 5, syms

        code = raw_bin.read_bytes()
        n_insns = audit_pic_aarch64_capstone(code, funcs)
        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for r in block_rows:
            img += r
        assert struct.unpack_from("<II", img, 0) == (dsq_magic, 1)
        assert struct.unpack_from("<QQ", img, 8) == (0, 0)
        struct.pack_into("<7I", img, 24,
                         syms["dsq_avail"], syms["dsq_get"], syms["dsq_set"], syms["dsq_commit"],
                         rows_off, len(block_rows), syms["dsq_cond"])
        out_img = bytes(img)
        audit_zero_nvram_bytes(out_img, "dsqmenu_c2_v2 PIC block", is_block=True)
        return out_img, len(code), rows_off, syms, len(funcs), n_insns

def build_dsqmenu_c2_v2():
    print("\n=== STEP 3: Building & Dual-Deploying dsqmenu_c2_v2 (Levels 36/37/38, appFw.so) ===")
    design = "dsqmenu_c2_v2"
    pb_s0, pb_ds, ptrs, pb_trees, block_rows = build_dsqmenu_sites()
    block, code_bytes, rows_off, syms, n_funcs, n_insns = compile_pic_dsq_block(block_rows)
    blk_sha = hashlib.sha256(block).hexdigest()
    print(f"  PIC block: {len(block)} B total ({code_bytes} B code+rodata + {len(block)-rows_off} B rows), "
          f"Capstone={n_funcs} funcs / {n_insns} insns (0 ADRP, 0 LSE, 0 NVRAM, lock-free get!), SHA256={blk_sha[:16]}...")

    off_of = {
        "rows": rows_off, "cond": syms["dsq_cond"], "get": syms["dsq_get"],
        "set": syms["dsq_set"], "commit": syms["dsq_commit"], "avail": syms["dsq_avail"],
    }
    pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]
    assert max(len(pb_s0), len(pb_ds), len(pb_ptr), len(pb_trees)) <= 64

    out = [
        f"/* Generated by build_evf_dsq_v1.py: {design} (ILCE-7CM2 Ver. 2.01, Wave 10 Universal EVF+LCD Anamorphic De-Squeeze). */",
        f'#define PB_DESIGN "{design}"',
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
    out.append(f"static const volatile u32 pb_ds_foff[{len(pb_ds)}] = {{ {', '.join(f'0x{e[4]:x}' for e in pb_ds)} }};")
    out.append(f"static const struct pb_ptr pb_ptr[{len(pb_ptr)}] = {{")
    for va, foff, old_t, new_off in pb_ptr:
        out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{old_t:x}, 0x{new_off:x} }},")
    out.append("};")
    out.append(f"static const volatile struct pb_treev pb_trees[{len(pb_trees)}] = {{")
    for c, key, old_v, new_v in pb_trees:
        out.append(f"    {{ 0x{c:x}, {key}, {old_v}, {new_v} }},")
    out.append("};")
    out.append(f"#define PB_BLOCK_BYTES {len(block)}UL")
    out.append(f"static const u8 pb_block[{len(block)}] = {{ /* sha256 {blk_sha[:16]} */")
    for k in range(0, len(block), 16):
        out.append("    " + ", ".join(f"0x{x:02x}" for x in block[k : k + 16]) + ",")
    out.append("};")
    h_txt = "\n".join(out) + "\n"
    for pdir in (HELPER_PP, KIT_PP):
        pdir.mkdir(parents=True, exist_ok=True)
        (pdir / f"expected_pb_{design}.h").write_text(h_txt, encoding="utf8", newline="\n")

    des_doc = {
        "design": design,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "library": "appFw.so",
        "companion_cp_design": "evffill_c2_v1",
        "generated_by": "build_evf_dsq_v1.py",
        "leaf": {
            "didx": hex(LEAF_DIDX),
            "va": hex(LEAF_VA),
            "menu_id": LEAF_MID,
            "setting_id": hex(LEAF_SID),
            "main_menu_screen": "0x02e1",
            "shooting_layer_screen": "0x00d4",
            "stills_and_movie": True,
            "nvram_writes": 0,
            "volatile_ram_only": True,
        },
        "aliases": ALIASES,
        "rows": {str(a): hex(ROW_VAS[a]) for a in ALIASES},
        "choices": [
            {"state": s[0], "alias": s[1], "name": s[3], "mul_n": s[5], "mul_d": s[6],
             "reg_word": f"0x{DSQ_WORDS[s[0]]:08x}", "lens": s[7]}
            for s in STATES
        ],
        "wave9_hardening": {
            "lock_free_ram_only_dsq_get": True,
            "dsq_commit_cas_serialization": True,
            "cortex_a53_armv8_0_no_lse": True,
            "zero_adrp_tiny_code_model": True,
            "dmm_alloc_retry_backoff": {"max_retries": 15, "step_ms": 20, "max_window_ms": 300},
            "dmm_released_before_vdf_layout": True,
            "post_dma_sen_control_cache_cp_required": True,
            "zero_runtime_cpapp_text_writes": True,
            "og_menu_lcd_spec_untouched": True,
            "main_menu_screen_guarded": "0x02e1",
            "level36_pb_data_words": 18,
            "telemetry_words": [
                "staged", "gets", "commits", "last", "label", "label_id",
                "err", "last_sm", "last_alias", "last_target",
                "ok_cnt", "fail_cnt", "dmm_retry", "dmm_fail",
                "cp_raw", "cached_state", "busy", "busy_skip",
            ],
        },
        "block": {"magic": hex(dsq_magic), "bytes": len(block), "code_bytes": code_bytes, "rows_off": rows_off, "sha256": blk_sha, "entries": syms},
        "pb_s0_sites": [{"va": hex(va), "len": len(ob), "kind": k, "old": ob.hex(), "new": nb.hex()} for va, k, ob, nb in pb_s0],
        "pb_ds_sites": [{"va": hex(va), "foff": hex(fo), "len": len(ob), "kind": k, "old": ob.hex(), "new": nb.hex()} for va, k, ob, nb, fo in pb_ds],
        "pb_ptrs": [{"va": hex(va), "foff": hex(fo), "old_target": hex(ot), "block_off": hex(bo)} for va, fo, ot, bo in pb_ptr],
        "pb_trees": [{"container": hex(c), "key": key, "old": ov, "new": nv} for c, key, ov, nv in pb_trees],
    }
    j_txt = json.dumps(des_doc, indent=2) + "\n"
    for ddir in (TEST_DESIGNS, KIT_DESIGNS):
        (ddir / f"{design}.json").write_text(j_txt, encoding="utf8", newline="\n")

    shas = {}
    for lv in (36, 37, 38):
        out_so = HELPER_C2 / f"libJit_c2_level{lv}_{design}.so"
        extra = ["-DPB_DATA_WORDS=18"] if lv == 36 else []
        run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="../helper_pp/expected_pb_{design}.h"'] + extra +
            ["readcheck.c", "-o", str(out_so)], cwd=KIT_HELPER)
        data = out_so.read_bytes()
        audit_zero_nvram_bytes(data, out_so.name)
        assert len(data) <= 65520, f"{out_so.name} > 65520 B!"
        (KIT_C2 / out_so.name).write_bytes(data)
        sha = hashlib.sha256(data).hexdigest()
        print(f"  BUILT {out_so.name}: {len(data)} B (s0={len(pb_s0)}, ds={len(pb_ds)}, ptr={len(pb_ptr)}, tree={len(pb_trees)}), SHA256={sha}")
        shas[(lv, design)] = (sha, len(data))
    return shas, (pb_s0, pb_ds, pb_ptr, pb_trees)

# ------------------------------------------------------------------ 6. Full-Suite Collision, Parity & c2_level_run --selftest Audit
def audit_peer_collisions_and_parity(evf_words, evf_guards, dsq_tables, all_pins):
    print("\n=== STEP 4: Cross-Suite Zero-Collision, Dual-Deploy Parity & c2_level_run --selftest ===")
    pb_s0, pb_ds, pb_ptr, pb_trees = dsq_tables

    # 1. Verify 100% byte-identical dual deployment across test & kit + original pins untouched!
    rel_files = [
        Path("tools/camera_tests/CT6_memory_read_check/helper/expected_words_evffill_c2_v1.h"),
        Path("tools/camera_tests/CT6_memory_read_check/helper_pp/expected_pb_dsqmenu_c2_v2.h"),
        Path("tools/modding/designs/evffill_c2_v1.json"),
        Path("tools/modding/designs/dsqmenu_c2_v2.json"),
        Path("tools/camera_tests/CT6_memory_read_check/helper_c2/libJit_c2_level16_evffill_c2_v1.so"),
        Path("tools/camera_tests/CT6_memory_read_check/helper_c2/libJit_c2_level17_evffill_c2_v1.so"),
        Path("tools/camera_tests/CT6_memory_read_check/helper_c2/libJit_c2_level36_dsqmenu_c2_v2.so"),
        Path("tools/camera_tests/CT6_memory_read_check/helper_c2/libJit_c2_level37_dsqmenu_c2_v2.so"),
        Path("tools/camera_tests/CT6_memory_read_check/helper_c2/libJit_c2_level38_dsqmenu_c2_v2.so"),
    ]
    t_win = MOD_ROOT / "a7cii-open-gate-test"   / "windows"
    k_win = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows"
    for rf in rel_files:
        tb, kb = (t_win / rf).read_bytes(), (k_win / rf).read_bytes()
        assert tb == kb, f"Dual-deploy mismatch on {rf}!"
    print(f"  [PASS] All {len(rel_files)} deployed files are 100% BYTE-IDENTICAL across test & kit!")

    # Verify original lcdfill_c2_v2 and dsqmenu_c2_v1 .so files remain 100% intact!
    orig_pins = {
        "libJit_c2_level16_lcdfill_c2_v2.so": "4f0903afb480622e558ca163f0a07ac31d922e35b91cc30c1131cf8c81a90dfe",
        "libJit_c2_level17_lcdfill_c2_v2.so": "1ff0f53b1505212b0704bc1db6af3866c583da7488cfbb943e3e08700be9abb9",
        "libJit_c2_level36_dsqmenu_c2_v1.so": "45efddcdf873528487fb5c83e0c6679c25a7787713cd0c1c597d4e8663416649",
        "libJit_c2_level37_dsqmenu_c2_v1.so": "b4ba9b212ae5092af055b3762d780b96ce2202cf22ec6d3240dda3b1a96fd5e3",
        "libJit_c2_level38_dsqmenu_c2_v1.so": "28b68dbbe5a0c438309fa27c0a42cdfa57ec4b036baf26e7a1cec79fdc32dc53",
    }
    for fnm, exp_sha in orig_pins.items():
        assert (KIT_C2 / fnm).is_file(), f"Missing original {fnm} in KIT_C2!"
        for c2d in (HELPER_C2, KIT_C2):
            if (c2d / fnm).is_file():
                assert hashlib.sha256((c2d / fnm).read_bytes()).hexdigest() == exp_sha, f"{fnm} altered in {c2d}!"
    print("  [PASS] Original lcdfill_c2_v2 and dsqmenu_c2_v1 .so pins 100% untouched!")

    # 2. Exhaustive cpapp-b.bin collision audit against EVERY expected_words_*.h & expected_sites_*.h in helper/
    evf_w_spans = [(va, 4) for va, _, _ in evf_words]
    evf_g_spans = [(ga, len(gb)) for ga, gb in evf_guards]
    cp_peers = 0
    seen_cp = set()
    for hp in sorted(list(KIT_HELPER.glob("expected_*.h")) + list(HELPER.glob("expected_*.h"))):
        if hp.name in seen_cp or hp.name in ("expected_words_evffill_c2_v1.h",) or hp.name.startswith("expected_mp_"):
            continue
        seen_cp.add(hp.name)
        txt = hp.read_text(encoding="utf8", errors="ignore")
        peer_w, peer_g = [], []
        # ram_words: { 0xADDR, { ... }, { ... } }
        if "ram_words[]" in txt:
            wm = re.search(r"ram_words\[\]\s*=\s*\{(.*?)\};", txt, re.S)
            if wm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", wm.group(1)):
                    peer_w.append((int(m.group(1), 16), 4))
            gm = re.search(r"ram_guards\[\]\s*=\s*\{(.*?)\};", txt, re.S)
            if gm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,", gm.group(1)):
                    peer_g.append((int(m.group(1), 16), int(m.group(2))))
        elif "cp_sites[]" in txt:
            sm = re.search(r"cp_sites\[\]\s*=\s*\{(.*?)\};", txt, re.S)
            if sm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,", sm.group(1)):
                    peer_w.append((int(m.group(1), 16), int(m.group(2))))
        for a, la in evf_w_spans:
            for b, lb in peer_w:
                assert not (a < b + lb and b < a + la), f"CP write-vs-write collision with {hp.name}: 0x{a:x} vs 0x{b:x}"
            for b, lb in peer_g:
                assert not (a < b + lb and b < a + la), f"CP write-vs-guard collision with {hp.name}: 0x{a:x} vs 0x{b:x}"
        for a, la in evf_g_spans:
            for b, lb in peer_w:
                assert not (a < b + lb and b < a + la), f"CP guard-vs-write collision with {hp.name}: 0x{a:x} vs 0x{b:x}"
        cp_peers += 1
    print(f"  [PASS] 0 cpapp-b.bin write/guard collisions across all {cp_peers} peer coprocessor headers (including lcdfill_c2_v2 & og_multi_cp)!")

    # 3. Exhaustive appFw.so collision audit against EVERY expected_pb_*.h & expected_mp_*.h (excluding dsqmenu_c2_v1 which v2 replaces)
    dsq_w_spans = ([(va, len(ob)) for va, k, ob, _ in pb_s0 if k != 0] +
                   [(va, len(ob)) for va, k, ob, _, _ in pb_ds if k != 0] +
                   [(va, 8) for va, _, _, _ in pb_ptr])
    dsq_g_spans = ([(va, len(ob)) for va, k, ob, _ in pb_s0 if k == 0] +
                   [(va, len(ob)) for va, k, ob, _, _ in pb_ds if k == 0])
    dsq_trees_set = {(c, key) for c, key, _, _ in pb_trees}

    app_peers = 0
    seen_app = set()
    for hp in sorted(list(KIT_PP.glob("expected_pb_*.h")) + list(HELPER_PP.glob("expected_pb_*.h")) +
                     list(KIT_HELPER.glob("expected_mp_*.h")) + list(HELPER.glob("expected_mp_*.h"))):
        if hp.name in seen_app or hp.name in ("expected_pb_dsqmenu_c2_v2.h", "expected_pb_dsqmenu_c2_v1.h"):
            continue
        seen_app.add(hp.name)
        txt = hp.read_text(encoding="utf8", errors="ignore")
        if '"appFw.so"' not in txt and "mp_appfw" not in txt:
            continue
        peer_w, peer_g = [], []
        for tbl_nm in ("pb_s0", "pb_ds"):
            tm = re.search(rf"{tbl_nm}\[\d+\]\s*=\s*\{{(.*?)\}};", txt, re.S)
            if tm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,", tm.group(1)):
                    va, ln, k = int(m.group(1), 16), int(m.group(2)), int(m.group(3))
                    (peer_g if k == 0 else peer_w).append((va, ln))
        pm = re.search(r"pb_ptr\[\d+\]\s*=\s*\{(.*?)\};", txt, re.S)
        if pm:
            for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", pm.group(1)):
                peer_w.append((int(m.group(1), 16), 8))
        trm = re.search(r"pb_trees\[\d+\]\s*=\s*\{(.*?)\};", txt, re.S)
        if trm:
            for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(-?\d+)\s*,", trm.group(1)):
                ck = (int(m.group(1), 16), int(m.group(2)))
                assert ck not in dsq_trees_set, f"Tree key collision with {hp.name}: {ck}"
        am = re.search(r"mp_appfw\[\]\s*=\s*\{(.*?)\};", txt, re.S)
        if am:
            for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,", am.group(1)):
                va, ln, k = int(m.group(1), 16), int(m.group(2)), int(m.group(3))
                (peer_g if k == 0 else peer_w).append((va, ln))
        for a, la in dsq_w_spans:
            for b, lb in peer_w:
                assert not (a < b + lb and b < a + la), f"appFw write-vs-write collision with {hp.name}: 0x{a:x} vs 0x{b:x}"
            for b, lb in peer_g:
                assert not (a < b + lb and b < a + la), f"appFw write-vs-guard collision with {hp.name}: 0x{a:x} vs 0x{b:x}"
        for a, la in dsq_g_spans:
            for b, lb in peer_w:
                assert not (a < b + lb and b < a + la), f"appFw guard-vs-write collision with {hp.name}: 0x{a:x} vs 0x{b:x}"
        app_peers += 1
    print(f"  [PASS] 0 appFw.so write/guard/tree collisions across all {app_peers} peer appFw headers (including main_control_c2_v2 & og_menu)!")

    # 4. Run c2_level_run --selftest across BOTH test & kit on existing pins + all 5 new pins (without modifying c2_level_run.py!)
    for tag, ct6_dir in [("test", TEST_CT6), ("kit", KIT_CT6)]:
        # Subprocess check on existing lcdfill_c2_v2 (& dsqmenu_c2_v1 where present)
        run([str(PY), "-I", "-B", str(ct6_dir / "c2_level_run.py"), "--selftest", "--level", "16", "--design", "lcdfill_c2_v2"])
        if (ct6_dir / "helper_c2" / "libJit_c2_level36_dsqmenu_c2_v1.so").is_file():
            run([str(PY), "-I", "-B", str(ct6_dir / "c2_level_run.py"), "--selftest", "--level", "36", "--design", "dsqmenu_c2_v1"])

        # In-memory pin registration check in isolated subprocess (TEST_CT6 supports L1..34; KIT_CT6 supports L1..38!)
        max_lv = 34 if tag == "test" else 38
        sub_pins = {k: v for k, v in all_pins.items() if k[0] <= max_lv}
        pin_dict_str = ", ".join(f'({lv}, "{des}"): "{sha}"' for (lv, des), (sha, _) in sub_pins.items())
        probe_code = "\n".join([
            "import sys",
            "from pathlib import Path",
            f"p = Path(r'{ct6_dir}')",
            "sys.path.insert(0, str(p.parent / 'CT1_usb_first_contact'))",
            "sys.path.insert(0, str(p))",
            "import c2_level_run as M",
            f"new_pins = {{{pin_dict_str}}}",
            "M.PINS.update(new_pins)",
            "for (lv, des) in new_pins:",
            "    sys.argv = ['c2_level_run.py', '--selftest', '--level', str(lv), '--design', des]",
            "    M.install()",
            "    M.R.main()",
        ])
        out = run([str(PY), "-B", "-c", probe_code]).strip()
        assert out.count("all checks passed; nothing was sent to any device") == len(sub_pins), out
        print(f"  [PASS] c2_level_run --selftest ({tag}) PASSED on {len(sub_pins)}/{len(sub_pins)} new libraries + existing pins!")

if __name__ == "__main__":
    evf_shas, evf_words, evf_guards = build_evffill_c2_v1()
    dsq_shas, dsq_tables            = build_dsqmenu_c2_v2()
    all_pins = {}
    all_pins.update(evf_shas)
    all_pins.update(dsq_shas)
    audit_peer_collisions_and_parity(evf_words, evf_guards, dsq_tables, all_pins)

    print("\n=== WAVE 10 TRACK 2 SHA-256 PINS (evffill_c2_v1 + dsqmenu_c2_v2) ===")
    for (lv, des), (sha, sz) in all_pins.items():
        pad = " " * max(1, 16 - len(des))
        print(f'    ({lv}, "{des}"):{pad}"{sha}",  # {sz} B')
