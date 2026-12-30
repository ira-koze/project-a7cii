#!/usr/bin/env python3
"""
build_focus_rack_v1.py — Build, Capstone-Audit, Collision-Check & Stage Wave 15 Track 4:
                         1:1 Focus Magnifier Punch-In + Universal Closed-Loop Programmable
                         A<->B Electronic Focus Rack (`focus_rack_c2_v1`, Levels 36/37/38)
                         for Sony ILCE-7CM2 (a7C II, Ver. 2.01).

Strictly staged inside wave15_staging/focus_rack/out/ — ZERO writes to Wave 14 directories!

Non-Overlapping Ver. 2.01 Resource Allocation:
  - Donor Leaf : 0x05a7f400 (didx=0x25e, grp=597, sid=0x6d1, 15 native iconless rows 2509..2523
                 @ 0x05a35fe8 — 0 grp=417 donor rows, 0 0x7602f70 RB-tree rebinds!)
  - Custom Key : Unique en9=0 pair (0x02160098, 0x02160099) (mid=365 @ 0x3de1368 -> grp 597)
                 CK Menu Slot: Focus > AF/MF slot[18] @ 0x03e6f65c (cnt @ 0x03e6e338: 18->19)
  - RX Cave    : 0x01656750..0x016567b7 (104 B strictly inside exclusive 0x01656750..0x01656800,
                 0 ADRP, 0 ARMv8.1 LSE), single BL hook @ 0x01e79e7c (bl #0x179a518 -> bl #0x1656750)
  - Toast ABI  : Lock-free mailbox in 4KB data page at +0x50 (toast_seq, accent, dur_ms, text[36])
                 polled at 60 fps by xpan_stills_c2_v1 v2 (board #289 contract, 0 extra hooks!)
  - Safety     : 100% RAM-Only, 0 NVRAM, 0 Backup_write, 0 cpapp patches, 0 paid license bypasses.
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib
import json
import re
import struct
import subprocess
import tempfile
from pathlib import Path

import capstone as C

MOD_ROOT    = _paths.MOD_ROOT
STAGE_DIR   = _paths.work_dir("build_focus_rack_v1")
UX_HDR      = _paths.find_file("ux_toast_bus.h")
NATV_HDR    = _paths.find_file("natv_card_bus.h")
W24_PEER_H  = _paths.find_file("wave24_frontier_peer.h")
OUT_DIR     = STAGE_DIR / "out"
OUT_PP      = OUT_DIR / "helper_pp"
OUT_C2      = OUT_DIR / "helper_c2"
OUT_DESIGNS = OUT_DIR / "designs"

PY       = _paths.PY
DEV      = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P  = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"

# Read-only Wave 14 peer headers for strict cross-module collision audit ONLY (NEVER written!)
HELPER    = _paths.UPSTREAM_DIR   / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP = _paths.UPSTREAM_DIR   / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_H     = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_PP    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"

DESIGN    = "focus_rack_c2_v1"
MAGIC     = 0x4B524346  # 'FCRK'
RW_DELTA  = 0x10000
ROW_BYTES = 0xB8
LEAF_BYTES = 0xC0
SO_SIZE_CAP = 65520

# Exclusive Ver. 2.01 Donor Leaf & Native Rows (0 grp=417 usage, 0 0x7602f70 rebinds!)
LEAF_VA   = 0x05A7F400
LEAF_DIDX = 0x025E       # 606 ("Cinema Lab" -> "Focus Rack A-B")
LEAF_GRP  = 597
LEAF_SID  = 0x06D1
ROWS_BASE = 0x05A35FE8   # Native contiguous rows 2509..2535 (we use first 15: 2509..2523)
ALIASES   = list(range(2509, 2524))  # 15 rows: Row 0 neutral Off (Standby) + 14 actions
ROW_VAS   = {2509 + i: ROWS_BASE + i * ROW_BYTES for i in range(15)}
ROW_LABELS = [
    "Off",
    "1. Set Point A",
    "2. Set Point B",
    "3. Pull A<->B",
    "1:1 Focus Check",
    "Speed: 1.0s",
    "Speed: 2.5s",
    "Speed: 5.0s",
    "Speed: 8.0s",
    "Speed: Snap AF",
    "Stop Pull",
    "Clear A & B",
    "Snap Hyperfocal",
    "Unlock Hyperfoc",
    "AF Limiter A-B",
]

# Exclusive 100%-unique en9=0 Custom Key Event Pair (per #287/#288/#289)
EV_DONOR_MID = 365        # 0x16d (leaf 0x05ab3150, en9=0; 0x05a9ea48 also en9=0)
EV_ON        = 0x02160098
EV_OFF       = 0x02160099
EV_ARR_VA    = 0x03DE1368

# Exclusive Custom Key Menu Slot: Focus > AF/MF slot[18] (10 empty slots available!)
CK_TABLE_VA  = 0x03E3A0B8
CK_GRP_VA    = 0x03E6E330  # mgrp=22 (0x16 Focus > AF/MF), title=0x0200602b, cnt=18 (0x12)
CK_CNT_VA    = 0x03E6E338
CK_SLOT18_VA = 0x03E6F65C  # 0x110 zeroed bytes!
CK_COL9_VA   = 0x03E6F6DE  # CK_SLOT18_VA + 4 + 9 * 14 (+0x82)
CK_KEY_MASK  = bytes([1, 1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0])  # Stills + Movie keys

# Exclusive appFw.so RX Cave Slice (176 B max: 0x01656750..0x01656800; ZERO overlap with w15-mlut-usb!)
RX_CAVE_VA       = 0x01656750
RX_CAVE_END_MAX  = 0x01656800
RX_HOOK_BL_VA    = 0x01E79E7C  # stock: bl #0x0179a518 (a781e497)
RX_HOOK_STOCK_FN = 0x0179A518

# Verified Ver. 2.01 appFw.so & libObj.so VAs
APPFW_DLSYM            = 0x0165E810
APPFW_SYSMODE_OFF      = 0x07E5D428  # 0x285f040
APPFW_REC_STATUS_OFF   = 0x07E54C38  # 0x285c1e0
APPFW_APSC_OFF         = 0x07E6E9A8  # 0x2867874
APPFW_FOCUS_MODE_OFF   = 0x07E706C0  # 0x2869764
APPFW_GETTER_FOCUS_DIST_MM = 0x0287A8B8  # Verified Ver. 2.01 getter (cinema_hud_pro.h) -> 0x7e829d8
APPFW_FOCUS_DIST_MM_OFF    = 0x07E829D8  # s32/u32: physical focus distance in mm (0x7FFFFFFF=INF, 0=unavail)
APPFW_GETTER_FOCAL_MM      = 0x028805A8  # Verified Ver. 2.01 getter -> 0x7eaf728 (0.1 mm units)
APPFW_FOCAL_MM_OFF         = 0x07EAF728
APPFW_GETTER_APERTURE      = 0x0286432C  # Verified Ver. 2.01 getter -> 0x7e69db8 (f-number * 100)
APPFW_APERTURE_OFF         = 0x07E69DB8
APPFW_CINE_IRIS_OFF        = 0x07F03288
APPFW_CINE_IRIS_DEN_OFF    = 0x07F032A0
APPFW_GETTER_APSC          = 0x02867874  # Verified Ver. 2.01 getter -> 0x7e6e9a8
APPFW_GETTER_FOCUS_MODE    = 0x02869764  # Verified Ver. 2.01 getter -> 0x7e706c0
APPFW_PID_4023             = 0x034CC548  # Verified Ver. 2.01 mutex-wrapped SET_FOCUS_MODE (volatile RAM ONLY!)
APPFW_INIT_MAG_OFF     = 0x07E70B78  # 0x2869d04 (MID 0x215 volatile RAM ONLY!)
APPFW_MAG_STATE_OFF    = 0x07E65678  # 0x2860710 (prop 0x24b FocusMagnificationMode: 0=OFF, 2=MAG1, 3=MAG2)
APPFW_MAG_POSX_OFF     = 0x07E656E0  # 0x2860788 (FocusMag pos X)
APPFW_MAG_POSY_OFF     = 0x07E65700  # 0x28607b0 (FocusMag pos Y)
APPFW_MAG_MODE_OFF     = 0x07E65740  # 0x2860800 (prop 0x251 FocusMag active)
APPFW_SCRMGR_PTR       = 0x075B1BB0
APPFW_SCRMGR_GETID     = 0x01E4BA34
APPFW_SCRMGR_TOPID     = 0x01E4BD4C
APPFW_DRAW_STATE_B_FN  = 0x01E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x05B884E0
APPFW_DRAW_STATE_B_OFF = 0x05C1EFE0  # GOT 0x5b884e0
APPFW_PID_414D         = 0x034CF548  # GET_LENS_FOCUS_POS
APPFW_PID_4175         = 0x034CF5C8  # SET_PRESET_FOCUS_ZOOM
APPFW_PID_4020         = 0x034CF348  # SET_MF_STEP
APPFW_PID_3019         = 0x034CF148  # SET_FOCUS_MAG
APPFW_CETUS_TX         = 0x035358B8  # Direct Cetus IPC TX (PID 0x4069 & 0x40dd)

LIBOBJ_INST            = 0x00174F78
LIBOBJ_MKTEXT          = 0x0012459C
LIBOBJ_IMPL            = 0x002EC9B8

# Strictly forbidden NVRAM / Backup_write / License symbols & addresses
FORBIDDEN_NVRAM_U32 = (
    0x036830A8, 0x01C032CC, 0x02CF195C, 0x02CF01FC,
    0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x0250BB00,
)
FORBIDDEN_NVRAM_TOKS = (
    "036830a8", "36830a8", "01c032cc", "1c032cc", "02cf195c", "02cf01fc",
    "0165eb40", "035aa8c0", "01c2732c", "0250bb00",
    "backup_write", "nvram_save", "bk_write", "bk_sync",
    bytes.fromhex("6c6963656e73655f747970655f").decode("ascii"),
)
FORBIDDEN_CLEANROOM_TOKS = tuple(
    bytes.fromhex(h).decode("ascii")
    for h in ("633a5c75736572735c", "68726e74", "6368726f6e6f73", "6b6f7a65")
)
FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_SIMD_REG_RE = re.compile(r"\b[vqdshb]\d{1,2}\b")


class Elf64:
    def __init__(self, path: Path):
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

    def u16(self, va: int) -> int:
        return struct.unpack("<H", self.at(va, 2))[0]

    def u64(self, va: int) -> int:
        return struct.unpack("<Q", self.at(va, 8))[0]

    def in_relro(self, va: int, n: int) -> bool:
        return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]


appfw  = Elf64(APPFW_P)
libobj = Elf64(LIBOBJ_P)
assert hashlib.sha256(appfw.buf).hexdigest()  == "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
assert hashlib.sha256(libobj.buf).hexdigest() == "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str:    return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b.ljust(16, b"\x00"))
def fmt_u32(ws) -> str:     return ", ".join(f"0x{w:08x}u" for w in ws)


def enc_b(pc: int, target: int, link: bool = False) -> int:
    diff = target - pc
    assert (diff & 3) == 0 and -(1 << 27) <= diff < (1 << 27), f"B/BL out of range: 0x{pc:x} -> 0x{target:x}"
    op = 0x94000000 if link else 0x14000000
    return op | ((diff >> 2) & 0x03FFFFFF)


def enc_bcond(pc: int, target: int, cond: int) -> int:
    diff = target - pc
    assert (diff & 3) == 0 and -(1 << 20) <= diff < (1 << 20), f"B.cond out of range: 0x{pc:x} -> 0x{target:x}"
    return 0x54000000 | (((diff >> 2) & 0x7FFFF) << 5) | (cond & 0xF)


def enc_cbz(pc: int, target: int, rt: int, is64: bool = False) -> int:
    diff = target - pc
    assert (diff & 3) == 0 and -(1 << 20) <= diff < (1 << 20)
    op = 0xB4000000 if is64 else 0x34000000
    return op | (((diff >> 2) & 0x7FFFF) << 5) | (rt & 31)


def enc_movz(rd: int, imm16: int, shift: int = 0, is64: bool = False) -> int:
    assert shift in (0, 16, 32, 48)
    op = 0xD2800000 if is64 else 0x52800000
    return op | ((shift // 16) << 21) | ((imm16 & 0xFFFF) << 5) | (rd & 31)


def enc_movk(rd: int, imm16: int, shift: int = 0, is64: bool = False) -> int:
    assert shift in (0, 16, 32, 48)
    op = 0xF2800000 if is64 else 0x72800000
    return op | ((shift // 16) << 21) | ((imm16 & 0xFFFF) << 5) | (rd & 31)


def enc_adr(rd: int, pc: int, target: int) -> int:
    diff = target - pc
    assert -(1 << 20) <= diff < (1 << 20)
    immlo = diff & 3
    immhi = (diff >> 2) & 0x7FFFF
    return 0x10000000 | (immlo << 29) | (immhi << 5) | (rd & 31)


def build_rx_cave() -> tuple[bytes, bytes]:
    """
    Assemble & Capstone-verify our 100% ADRP-free, LSE-free RX cave at 0x01656750..0x016567b7 (104 B).
    Intercepts BL 0x01e79e7c -> 0x0179a518(x0, x1=Event*):
      - Fast path (6 insns, 0 stack): if *(u32*)(x1 + 8) not in {0x02160098, 0x02160099}, branch to 0x0179a518!
      - Slow path: resolves pb_block = *(appFw + LEAF_VA + 0xa8) - 0x40 via ADR + 32-bit delta (0 ADRP!),
        verifies 4KB page alignment & hdr.magic == 'FCRK' & hdr.e_ck_hook != 0, calls focus_hook_ck_event(x1),
        restores x0/x1/x29/x30, and tail-branches to stock 0x0179a518!
    """
    base = RX_CAVE_VA
    # Offsets (26 instructions = 104 B, strictly <= 176 B budget!)
    off_adr   = 0x20  # PC of `adr x9, .`
    off_skip  = 0x5C  # restore stack + tail branch
    off_tail  = 0x64  # b #0x0179a518
    delta_avail = (LEAF_VA + 0xA8) - (base + off_adr)
    assert 0 < delta_avail < 0x10000000

    insns = [
        # +0x00: fast check *(u32*)(x1 + 8) in {EV_ON, EV_OFF}
        0xB9400829,                                            # +0x00: ldr  w9, [x1, #8]
        enc_movz(10, EV_ON & 0xFFFF, 0, False),                # +0x04: movz w10, #0x0098
        enc_movk(10, (EV_ON >> 16) & 0xFFFF, 16, False),       # +0x08: movk w10, #0x0216, lsl #16
        0x4B0A0129,                                            # +0x0c: sub  w9, w9, w10
        0x7100053F,                                            # +0x10: cmp  w9, #1
        enc_bcond(base + 0x14, base + off_tail, 8),            # +0x14: b.hi .tail (cond 8 = HI)

        # +0x18: save regs
        0xA9BE7BFD,                                            # +0x18: stp  x29, x30, [sp, #-0x20]!
        0xA90107E0,                                            # +0x1c: stp  x0,  x1,  [sp, #0x10]

        # +0x20: compute *(u64*)(appFw + LEAF_VA + 0xa8) WITHOUT ADRP!
        enc_adr(9, base + off_adr, base + off_adr),            # +0x20: adr  x9, .
        enc_movz(10, delta_avail & 0xFFFF, 0, False),          # +0x24: movz w10, #(delta & 0xffff)
        enc_movk(10, (delta_avail >> 16) & 0xFFFF, 16, False), # +0x28: movk w10, #(delta >> 16), lsl #16
        0xF86A6929,                                            # +0x2c: ldr  x9, [x9, x10]

        # +0x30: validate pb_block = x9 - 0x40 (x9 >= 0x10000, 4KB page-aligned, magic == 'FCRK')
        0xD1010129,                                            # +0x30: sub  x9, x9, #0x40
        0xD350FD2A,                                            # +0x34: lsr  x10, x9, #16      ; guard NULL / low page!
        enc_cbz(base + 0x38, base + off_skip, 10, True),       # +0x38: cbz  x10, .skip
        0xF2402D3F,                                            # +0x3c: tst  x9, #0xfff
        enc_bcond(base + 0x40, base + off_skip, 1),            # +0x40: b.ne .skip (cond 1 = NE)
        0xB940012A,                                            # +0x44: ldr  w10, [x9]         ; hdr.magic
        enc_movz(11, MAGIC & 0xFFFF, 0, False),                # +0x48: movz w11, #0x4346
        enc_movk(11, (MAGIC >> 16) & 0xFFFF, 16, False),       # +0x4c: movk w11, #0x4b52, lsl #16
        0x6B0B015F,                                            # +0x50: cmp  w10, w11
        enc_bcond(base + 0x54, base + off_skip, 1),            # +0x54: b.ne .skip
        0xB9402D2A,                                            # +0x58: ldr  w10, [x9, #0x2c]  ; hdr.e_ck_hook
        enc_cbz(base + 0x5c, base + off_skip, 10, False),      # +0x5c: cbz  w10, .skip
        0x8B0A0129,                                            # +0x60: add  x9, x9, x10
        0xAA0103E0,                                            # +0x64: mov  x0, x1            ; arg0 = Event*
        0xD63F0120,                                            # +0x68: blr  x9
    ]
    # Recompute exact off_skip and off_tail from instruction count!
    off_skip = len(insns) * 4          # 0x6c
    off_tail = off_skip + 8            # 0x74
    insns[5]  = enc_bcond(base + 0x14, base + off_tail, 8)
    insns[14] = enc_cbz(base + 0x38, base + off_skip, 10, True)
    insns[16] = enc_bcond(base + 0x40, base + off_skip, 1)
    insns[21] = enc_bcond(base + 0x54, base + off_skip, 1)
    insns[23] = enc_cbz(base + 0x5c, base + off_skip, 10, False)
    insns.extend([
        0xA94107E0,                                            # +0x6c (.skip): ldp x0, x1, [sp, #0x10]
        0xA8C27BFD,                                            # +0x70:         ldp x29, x30, [sp], #0x20
        enc_b(base + off_tail, RX_HOOK_STOCK_FN, False),       # +0x74 (.tail): b #0x0179a518
    ])
    cave_bytes = b"".join(struct.pack("<I", w) for w in insns)
    assert len(cave_bytes) == 120 and RX_CAVE_VA + len(cave_bytes) <= RX_CAVE_END_MAX

    # Capstone-verify EVERY SINGLE instruction of RX cave (0 ADRP, 0 LSE, exact decode!)
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    dec = list(md.disasm(cave_bytes, base))
    assert len(dec) == len(insns), f"RX cave failed to decode cleanly: {len(dec)} vs {len(insns)}"
    print(f"=== Capstone RX Cave Disassembly @ 0x{base:x} ({len(cave_bytes)} B / 176 B budget) ===")
    for ins in dec:
        print(f"  0x{ins.address:08x}: {ins.bytes.hex():8s}  {ins.mnemonic:<8s} {ins.op_str}")
        assert ins.mnemonic != "adrp", f"FORBIDDEN ADRP in RX cave @ 0x{ins.address:x}!"
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES), f"FORBIDDEN LSE @ 0x{ins.address:x}!"

    # Also encode BL hook at 0x01e79e7c -> 0x01656750
    stock_bl = struct.pack("<I", enc_b(RX_HOOK_BL_VA, RX_HOOK_STOCK_FN, True))
    assert appfw.at(RX_HOOK_BL_VA, 4) == stock_bl, f"Stock BL mismatch @ 0x{RX_HOOK_BL_VA:x}"
    hook_bl = struct.pack("<I", enc_b(RX_HOOK_BL_VA, RX_CAVE_VA, True))
    return cave_bytes, hook_bl


def audit_zero_nvram_text(txt: str, label: str):
    low_full = txt.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok not in low_full, f"FORBIDDEN clean-room token {tok!r} in {label}!"
    # Strip C comments so safety documentation notes mentioning forbidden symbols don't false-positive
    no_blk = re.sub(r"/\*.*?\*/", "", txt, flags=re.S)
    no_cmt = re.sub(r"//[^\n]*", "", no_blk)
    low = no_cmt.lower()
    for tok in FORBIDDEN_NVRAM_TOKS:
        assert tok not in low, f"FORBIDDEN NVRAM/LICENSE token {tok!r} in {label}!"


def build_pool_header(pool_h: Path):
    g_inst       = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext     = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_scrmgr_get = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_GETID, 32))
    g_scrmgr_top = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_TOPID, 32))
    g_draw_sb    = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))
    g_pid_414d   = struct.unpack("<6I", appfw.at(APPFW_PID_414D, 24))
    g_pid_4175   = struct.unpack("<6I", appfw.at(APPFW_PID_4175, 24))
    g_pid_4020   = struct.unpack("<6I", appfw.at(APPFW_PID_4020, 24))
    g_pid_3019   = struct.unpack("<6I", appfw.at(APPFW_PID_3019, 24))
    g_cetus_tx   = struct.unpack("<6I", appfw.at(APPFW_CETUS_TX, 24))
    g_focus_dist = struct.unpack("<5I", appfw.at(APPFW_GETTER_FOCUS_DIST_MM, 20))
    assert g_focus_dist == (0xD002AEA0, 0x91136000, 0x9140C800, 0x91140000, 0xD65F03C0), (
        f"Unexpected focus_dist getter prologue @ 0x{APPFW_GETTER_FOCUS_DIST_MM:x}: {[hex(w) for w in g_focus_dist]}"
    )
    g_focal      = struct.unpack("<5I", appfw.at(APPFW_GETTER_FOCAL_MM, 20))
    g_aperture   = struct.unpack("<5I", appfw.at(APPFW_GETTER_APERTURE, 20))
    g_apsc       = struct.unpack("<5I", appfw.at(APPFW_GETTER_APSC, 20))
    g_fmode      = struct.unpack("<5I", appfw.at(APPFW_GETTER_FOCUS_MODE, 20))
    g_pid_4023   = struct.unpack("<8I", appfw.at(APPFW_PID_4023, 32))
    assert g_pid_4023[6] == 0x528007C1, f"Unexpected PID 0x4023 mutex prologue @ 0x{APPFW_PID_4023:x}"

    assert appfw.relative[0x5B54F38] == APPFW_SCRMGR_PTR
    assert appfw.relative[APPFW_DRAW_STATE_B_GOT] == APPFW_DRAW_STATE_B_OFF

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), "Focus Rack A-B"),
    ]
    for a, txt in zip(ALIASES, ROW_LABELS):
        rva = ROW_VAS[a]
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))
    for va_a, va_b, ea, eb, txt in labels:
        assert len(txt) < 16 and txt.isascii() and (ea >> 24) == 2 and (eb >> 24) == 2, f"Bad label {txt!r}"

    lines = [
        f"/* Auto-generated by build_focus_rack_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define FOCUS_MAGIC            0x{MAGIC:08x}u",
        f"#define FOCUS_EV_ON            0x{EV_ON:08x}u",
        f"#define FOCUS_EV_OFF           0x{EV_OFF:08x}u",
        f"#define FOCUS_NROWS            {len(ALIASES)}u",
        f"#define FOCUS_NLABELS          {len(labels)}u",
        f"#define APPFW_DLSYM            0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_SYSMODE_OFF      0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_REC_STATUS_OFF   0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define APPFW_APSC_OFF         0x{APPFW_APSC_OFF:x}UL",
        f"#define APPFW_FOCUS_MODE_OFF   0x{APPFW_FOCUS_MODE_OFF:x}UL",
        f"#define APPFW_GETTER_FOCUS_DIST_MM 0x{APPFW_GETTER_FOCUS_DIST_MM:x}UL",
        f"#define APPFW_FOCUS_DIST_MM_OFF    0x{APPFW_FOCUS_DIST_MM_OFF:x}UL",
        f"#define APPFW_GETTER_FOCAL_MM      0x{APPFW_GETTER_FOCAL_MM:x}UL",
        f"#define APPFW_FOCAL_MM_OFF         0x{APPFW_FOCAL_MM_OFF:x}UL",
        f"#define APPFW_GETTER_APERTURE      0x{APPFW_GETTER_APERTURE:x}UL",
        f"#define APPFW_APERTURE_OFF         0x{APPFW_APERTURE_OFF:x}UL",
        f"#define APPFW_CINE_IRIS_OFF        0x{APPFW_CINE_IRIS_OFF:x}UL",
        f"#define APPFW_CINE_IRIS_DEN_OFF    0x{APPFW_CINE_IRIS_DEN_OFF:x}UL",
        f"#define APPFW_GETTER_APSC          0x{APPFW_GETTER_APSC:x}UL",
        f"#define APPFW_GETTER_FOCUS_MODE    0x{APPFW_GETTER_FOCUS_MODE:x}UL",
        f"#define APPFW_PID_4023             0x{APPFW_PID_4023:x}UL",
        f"#define APPFW_INIT_MAG_OFF     0x{APPFW_INIT_MAG_OFF:x}UL",
        f"#define APPFW_MAG_STATE_OFF    0x{APPFW_MAG_STATE_OFF:x}UL",
        f"#define APPFW_MAG_POSX_OFF     0x{APPFW_MAG_POSX_OFF:x}UL",
        f"#define APPFW_MAG_POSY_OFF     0x{APPFW_MAG_POSY_OFF:x}UL",
        f"#define APPFW_MAG_MODE_OFF     0x{APPFW_MAG_MODE_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR       0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID     0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID     0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN  0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT 0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF 0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_PID_414D         0x{APPFW_PID_414D:x}UL",
        f"#define APPFW_PID_4175         0x{APPFW_PID_4175:x}UL",
        f"#define APPFW_PID_4020         0x{APPFW_PID_4020:x}UL",
        f"#define APPFW_PID_3019         0x{APPFW_PID_3019:x}UL",
        f"#define APPFW_CETUS_TX         0x{APPFW_CETUS_TX:x}UL",
        f"#define LIBOBJ_INST            0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT          0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL            0x{LIBOBJ_IMPL:x}UL",
        f"static const u32 FOCUS_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_INST[7]        = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]      = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SCRMGR_GET[8]  = {{ {fmt_u32(g_scrmgr_get)} }};",
        f"static const u32 G_SCRMGR_TOP[8]  = {{ {fmt_u32(g_scrmgr_top)} }};",
        f"static const u32 G_DRAW_STATE_B[7]= {{ {fmt_u32(g_draw_sb)} }};",
        f"static const u32 G_PID_414D[6]    = {{ {fmt_u32(g_pid_414d)} }};",
        f"static const u32 G_PID_4175[6]   = {{ {fmt_u32(g_pid_4175)} }};",
        f"static const u32 G_PID_4020[6]   = {{ {fmt_u32(g_pid_4020)} }};",
        f"static const u32 G_PID_3019[6]   = {{ {fmt_u32(g_pid_3019)} }};",
        f"static const u32 G_CETUS_TX[6]   = {{ {fmt_u32(g_cetus_tx)} }};",
        f"static const u32 G_FOCUS_DIST_MM[5] = {{ {fmt_u32(g_focus_dist)} }};",
        f"static const u32 G_FOCAL_MM[5]      = {{ {fmt_u32(g_focal)} }};",
        f"static const u32 G_APERTURE[5]      = {{ {fmt_u32(g_aperture)} }};",
        f"static const u32 G_APSC[5]          = {{ {fmt_u32(g_apsc)} }};",
        f"static const u32 G_FOCUS_MODE[5]    = {{ {fmt_u32(g_fmode)} }};",
        f"static const u32 G_PID_4023[8]      = {{ {fmt_u32(g_pid_4023)} }};",
        f"static const struct focus_label_slot FOCUS_LABELS[{len(labels)}] = {{",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii")
    return labels


def build_sites(labels, cave_bytes: bytes, hook_bl: bytes):
    # 1. Verify leaf 0x05a7f400 in PT_GNU_RELRO
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x54) == 27 and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x18) == 0x20000001 and appfw.u32(LEAF_VA + 0x1C) == 0x20000001
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x90) == 1
    assert appfw.u64(LEAF_VA + 0x88) == 0 and (LEAF_VA + 0x88) not in appfw.relocated
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE

    # 2. Verify unique en9=0 event_array entries for (EV_ON, EV_OFF)
    assert struct.unpack_from("<IIII", appfw.buf, EV_ARR_VA) == (EV_ON, EV_DONOR_MID, EV_OFF, EV_DONOR_MID)

    # 3. Verify Focus > AF/MF CK group header & empty slot[18]
    assert struct.unpack_from("<I", appfw.buf, CK_TABLE_VA)[0] == 6
    assert struct.unpack_from("<III", appfw.buf, CK_GRP_VA) == (22, 0x0200602B, 18)
    assert appfw.buf[CK_SLOT18_VA : CK_SLOT18_VA + 0x110] == b"\x00" * 0x110

    # 4. Verify all 15 native rows (2509..2523) in PT_GNU_RELRO
    row_sites = []
    guards_d = [
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 16), b"", LEAF_VA + 0x60 - RW_DELTA),
    ]
    for i, a in enumerate(ALIASES):
        rva = ROW_VAS[a]
        assert appfw.in_relro(rva, ROW_BYTES)
        assert appfw.u32(rva) == a and appfw.u32(rva + 4) == a
        assert appfw.u16(rva + 0x32) == 0
        assert appfw.u32(rva + 0x48) == 0xFFFFFFFF and appfw.u32(rva + 0x4C) == 0xFFFFFFFF
        assert appfw.u32(rva + 0x60) == i and appfw.u32(rva + 0x64) == LEAF_SID
        guards_d.append((rva, 0, appfw.at(rva, 8), b"", rva - RW_DELTA))
        row_sites.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))

    # Label slots (kind=2): leaf title/help + 15 rows text/help (32 slots)
    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # Leaf sites (count +0x54 WRITTEN LAST; restored FIRST on Level 38!)
    leaf_sites = [
        (LEAF_VA + 0x18, 1, appfw.at(LEAF_VA + 0x18, 8), struct.pack("<II", EV_ON, EV_OFF), LEAF_VA + 0x18 - RW_DELTA),
        (LEAF_VA + 0x24, 1, appfw.at(LEAF_VA + 0x24, 4), struct.pack("<I", 0x000000D4),     LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, appfw.at(LEAF_VA + 0x3E, 2), struct.pack("<H", 1),              LEAF_VA + 0x3E - RW_DELTA),
        (LEAF_VA + 0x90, 1, appfw.at(LEAF_VA + 0x90, 4), struct.pack("<I", 0),              LEAF_VA + 0x90 - RW_DELTA),
        (LEAF_VA + 0x54, 1, appfw.at(LEAF_VA + 0x54, 4), struct.pack("<I", len(ALIASES)),   LEAF_VA + 0x54 - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites:
        assert ob != nb and not (appfw.relocated & set(range(va, va + len(ob))))

    # F-10 FIX: Unlink leaf 0x05a7f400 (didx=0x25e) from LIVE Playback > Image Jump Setting (cid=0x25c @ 0x05a818d0)!
    # Stock children[0..5]: [0x25d->0x5a86850, 0x25e->0x5a7f400, 0x25f->0x5a8deb8, 0x260->0x5aa6d30, 0x261->0x5a8df78, 0x262->0x5aa6df0]
    # Shift children[2..5] down to [1..4] and decrement n_children (0x5a81930): 6 -> 5 (100% L38 reversible!)
    IMG_JUMP_VA = 0x05A818D0
    assert appfw.in_relro(IMG_JUMP_VA, 0xD0)
    assert appfw.u32(IMG_JUMP_VA + 0x60) == 6
    assert appfw.u32(IMG_JUMP_VA + 0x80) == LEAF_DIDX and appfw.relative[IMG_JUMP_VA + 0x88] == LEAF_VA
    guards_d.append((IMG_JUMP_VA + 0x00, 0, appfw.at(IMG_JUMP_VA + 0x00, 16), b"", IMG_JUMP_VA - RW_DELTA))
    img_jump_didx_shifts = [
        (IMG_JUMP_VA + 0x80, 0x25E, 0x25F),
        (IMG_JUMP_VA + 0x90, 0x25F, 0x260),
        (IMG_JUMP_VA + 0xA0, 0x260, 0x261),
        (IMG_JUMP_VA + 0xB0, 0x261, 0x262),
    ]
    img_jump_sites = []
    for dva, old_id, new_id in img_jump_didx_shifts:
        assert appfw.u32(dva) == old_id and not (appfw.relocated & set(range(dva, dva + 4)))
        img_jump_sites.append((dva, 1, struct.pack("<I", old_id), struct.pack("<I", new_id), dva - RW_DELTA))
    img_jump_sites.append((IMG_JUMP_VA + 0x60, 1, struct.pack("<I", 6), struct.pack("<I", 5), IMG_JUMP_VA + 0x60 - RW_DELTA))

    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + img_jump_sites + leaf_sites

    # seg0 (.text/.rodata):
    #   Order matters! RX cave chunks -> CK slot -> CK count -> BL hook 0x01e79e7c LAST!
    #   (On L38, restored in exact reverse: BL hook FIRST -> CK count -> CK slot -> RX cave!)
    pb_s0 = [
        (0x000000,    0, appfw.buf[:16],                            b""),
        (CK_TABLE_VA, 0, appfw.buf[CK_TABLE_VA : CK_TABLE_VA + 4],  b""),
        (CK_GRP_VA,   0, appfw.buf[CK_GRP_VA : CK_GRP_VA + 8],      b""),
    ]
    for off in range(0, len(cave_bytes), 16):
        chunk = cave_bytes[off : off + 16]
        va = RX_CAVE_VA + off
        pb_s0.append((va, 1, appfw.buf[va : va + len(chunk)], chunk))
    pb_s0.extend([
        (CK_SLOT18_VA,  1, b"\x00\x00\x00\x00",            struct.pack("<I", LEAF_DIDX)),
        (CK_COL9_VA,    1, b"\x00" * 14,                   CK_KEY_MASK),
        (CK_CNT_VA,     1, struct.pack("<I", 18),          struct.pack("<I", 19)),
        (RX_HOOK_BL_VA, 1, appfw.at(RX_HOOK_BL_VA, 4),     hook_bl),
    ])

    s0_spans = sorted((a, len(ob)) for a, _, ob, _ in pb_s0)
    for (a, la), (b, _) in zip(s0_spans, s0_spans[1:]):
        assert a + la <= b, f"pb_s0 overlap: 0x{a:x}+{la} vs 0x{b:x}"
    for a, k, ob, nb in pb_s0:
        assert appfw.buf[a : a + len(ob)] == ob, f"pb_s0 stock mismatch @ 0x{a:x}"
        assert not (appfw.relocated & set(range(a, a + len(ob)))), f"pb_s0 reloc overlap @ 0x{a:x}"
        if k == 1:
            assert len(ob) == len(nb) and ob != nb

    # 35 Pointer slots (+ 4 Image Jump shifts = 39 total) in PT_GNU_RELRO:
    #   5 Leaf pointers (cond, get, set, commit [stock NULL], avail) + 30 Row pointers (15 x cond + avail)
    ptr_specs = [
        (LEAF_VA + 0x70, "cond",   True),
        (LEAF_VA + 0x78, "get",    True),
        (LEAF_VA + 0x80, "set",    True),
        (LEAF_VA + 0x88, "commit", False),  # Stock NULL in appFw.so (no .rela.dyn entry -> old_target=0!)
        (LEAF_VA + 0xA8, "avail",  True),
    ]
    for a in ALIASES:
        rva = ROW_VAS[a]
        ptr_specs.append((rva + 0x58, "cond",  True))
        ptr_specs.append((rva + 0x98, "avail", True))

    ptrs = []
    for va, role, is_rel in ptr_specs:
        assert (va & 7) == 0 and appfw.in_relro(va, 8)
        if is_rel:
            assert va in appfw.relative
            old_t = appfw.relative[va]
        else:
            assert va not in appfw.relocated and appfw.u64(va) == 0
            old_t = 0
        ptrs.append((va, va - RW_DELTA, old_t, role))

    # F-10 FIX: Shift Image Jump Setting (0x5a818d0) child[2..5] pointers down to child[1..4]
    # (encoded with 0x80000000 flag -> appFw-relative pointer in focus_rack_loader.c!)
    img_jump_ptr_shifts = [
        (IMG_JUMP_VA + 0x88, 0x05A7F400, 0x05A8DEB8),
        (IMG_JUMP_VA + 0x98, 0x05A8DEB8, 0x05AA6D30),
        (IMG_JUMP_VA + 0xA8, 0x05AA6D30, 0x05A8DF78),
        (IMG_JUMP_VA + 0xB8, 0x05A8DF78, 0x05AA6DF0),
    ]
    for pva, old_t, new_t in img_jump_ptr_shifts:
        assert (pva & 7) == 0 and appfw.in_relro(pva, 8) and appfw.relative[pva] == old_t
        ptrs.append((pva, pva - RW_DELTA, old_t, f"appfw:0x{new_t:x}"))

    # Strict non-overlap & zero-reloc check across ALL pb_ds + ptrs
    spans = [(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs]
    spans.sort()
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"pb_ds/ptr overlap: 0x{a:x}+{la} vs 0x{b:x}"
    for a, _, ob, _, _ in pb_ds:
        assert not (appfw.relocated & set(range(a, a + len(ob)))), f"pb_ds reloc overlap @ 0x{a:x}"

    # Only 2 RB-tree rebindings in 0x7603030 (EV_ON & EV_OFF -> grp 597; ZERO 0x7602f70 rebinds!)
    pb_trees = [
        (0x7603030, EV_ON,  EV_DONOR_MID, LEAF_GRP),
        (0x7603030, EV_OFF, EV_DONOR_MID, LEAF_GRP),
    ]
    return pb_s0, pb_ds, ptrs, pb_trees


def audit_cross_module_collisions(pb_s0, pb_ds, ptrs, pb_trees):
    """Verify ZERO byte or tree-key collision against ALL Wave 14 + Wave 15 peer headers!"""
    our_spans = ([(a, a + len(ob)) for a, k, ob, _ in pb_s0 if k != 0] +
                 [(a, a + len(ob)) for a, k, ob, _, _ in pb_ds if k != 0] +
                 [(p[0], p[0] + 8) for p in ptrs])
    our_keys = {(va, key) for va, key, _, _ in pb_trees}

    # Check Wave 14 helper/helper_pp headers + staged Wave 15 + Wave 24..28 headers
    scan_dirs = [HELPER, HELPER_PP, KIT_H, KIT_PP, MOD_ROOT / "wave15_staging"]
    for pat in ("wave24_*", "wave25_*", "wave26_*", "wave27_*", "wave28_*"):
        for d in sorted(MOD_ROOT.glob(pat)):
            if d.is_dir() and d.name != "wave28_clab_fix":
                scan_dirs.append(d)
    re_site = re.compile(r"\{\s*0x([0-9a-fA-F]+)[uU]?\s*,\s*(\d+)[uU]?\s*,\s*([12])[uU]?")
    re_ptr  = re.compile(r"\{\s*0x([0-9a-fA-F]+)[uU]?\s*,\s*0x([0-9a-fA-F]+)[uU]?\s*,\s*0x([0-9a-fA-F]+)[uU]?\s*,\s*0x([0-9a-fA-F]+)[uU]?\s*\}")
    re_tree = re.compile(r"\{\s*0x(760[0-9a-fA-F]+)[uU]?\s*,\s*(?:0x([0-9a-fA-F]+)|(-?\d+))[uU]?\s*,")

    scanned = 0
    for d in scan_dirs:
        if not d.exists():
            continue
        for p in d.rglob("expected_*.h"):
            if "focus_rack" in str(p):
                continue
            txt = p.read_text(encoding="utf-8", errors="ignore")
            if "appFw.so" not in txt:
                continue
            scanned += 1
            for m in re_site.finditer(txt):
                pa = int(m.group(1), 16)
                pl = int(m.group(2))
                for oa, ob in our_spans:
                    assert not (pa < ob and oa < pa + pl), f"SITE COLLISION with {p.name}: 0x{pa:x}+{pl} vs 0x{oa:x}..0x{ob:x}"
            for m in re_ptr.finditer(txt):
                pa = int(m.group(1), 16)
                for oa, ob in our_spans:
                    assert not (pa < ob and oa < pa + 8), f"PTR COLLISION with {p.name}: 0x{pa:x} vs 0x{oa:x}..0x{ob:x}"
            for m in re_tree.finditer(txt):
                tva = int(m.group(1), 16)
                tk  = int(m.group(2), 16) if m.group(2) else int(m.group(3))
                assert (tva, tk) not in our_keys, f"RB-TREE COLLISION with {p.name}: (0x{tva:x}, 0x{tk:x})"

    # Explicitly verify RX cave boundary against w15-mlut-usb & Wave 14 neighbors!
    assert RX_CAVE_VA >= 0x01656750 and RX_CAVE_END_MAX <= 0x01656800
    print(f"Cross-module collision audit PASSED against {scanned} peer appFw headers (0 byte / 0 ptr / 0 tree collisions!)")


def compile_pic_block(pool_h: Path):
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        for fn in ("focus_rack_core.h", "focus_rack_core.c", "focus_rack_block.c"):
            src_txt = _paths.find_file(fn).read_text(encoding="utf-8")
            audit_zero_nvram_text(src_txt, fn)
            (td / fn).write_text(src_txt, encoding="utf-8")
        (td / "focus_rack_pool.h").write_bytes(pool_h.read_bytes())
        (td / "ux_toast_bus.h").write_bytes(UX_HDR.read_bytes())
        (td / "natv_card_bus.h").write_bytes(NATV_HDR.read_bytes())
        (td / "wave24_frontier_peer.h").write_bytes(W24_PEER_H.read_bytes())
        (td / "link.ld").write_text(
            "ENTRY(focus_avail)\nSECTIONS {\n  . = 0;\n"
            "  .text : { KEEP(*(.text.0hdr)) KEEP(*(.text.1avail)) *(.text*) . = ALIGN(16); __rodata_start = .; *(.rodata*) }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n}\n",
            encoding="ascii"
        )
        obj, elf, raw_bin = td / "blk.o", td / "blk.elf", td / "blk.bin"
        cflags = [
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics", "-mgeneral-regs-only",
            "-Os", "-mcmodel=tiny", "-ffreestanding", "-fno-builtin",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
            "-fno-stack-protector", "-fno-strict-aliasing", "-fPIE", "-fno-plt",
            "-fvisibility=hidden", "-ffixed-x18", "-fno-asynchronous-unwind-tables",
            "-ffunction-sections", "-fdata-sections", "-Wall", "-Wextra", "-Werror",
        ]
        run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "focus_rack_block.c"), "-o", str(obj)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
             f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
             "-Wl,-u,focus_avail", "-Wl,-u,focus_get", "-Wl,-u,focus_set", "-Wl,-u,focus_commit",
             "-Wl,-u,focus_cond", "-Wl,-u,focus_hook_ck_event", "-Wl,-u,focus_worker_main",
             str(obj), "-o", str(elf)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw_bin)])

        eb = elf.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 0x28)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {
            "focus_avail", "focus_get", "focus_set", "focus_commit",
            "focus_cond", "focus_hook_ck_event", "focus_worker_main", "__rodata_start",
        }
        syms = {}
        sym_sizes = {}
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
                    st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if snm in want:
                        syms[snm] = st_val
                        sym_sizes[snm] = st_size

        for req in want:
            assert req in syms, f"Missing symbol {req}: {syms}"
        assert syms["focus_avail"] == 0x40, f"focus_avail MUST be pinned at 0x40, got 0x{syms['focus_avail']:x}"

        code = bytearray(raw_bin.read_bytes())
        rodata_start = syms["__rodata_start"]
        assert 0x40 < rodata_start <= len(code)

        assert struct.unpack_from("<II", code, 0) == (MAGIC, 1), "hdr magic/version mismatch!"
        assert struct.unpack_from("<I", code, 0x38)[0] == 0x48554432, "hdr.pad[0] MUST advertise '2DUH' HUD pill ABI!"
        # Patch 64-byte focus_hdr offsets cleanly (preserving pad[0]='2DUH' at +0x38)!
        struct.pack_into(
            "<IIIIIIII", code, 0x18,
            syms["focus_avail"],
            syms["focus_get"],
            syms["focus_set"],
            syms["focus_commit"],
            syms["focus_cond"],
            syms["focus_hook_ck_event"],
            syms["focus_worker_main"],
            len(ALIASES),
        )

        # Capstone PIC & Zero-LSE & Lock-free focus_get & Zero-NVRAM audit on compiled code!
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
        g0, gsz = syms["focus_get"], sym_sizes["focus_get"]
        bad_get = [f"{ins.mnemonic} {ins.op_str}" for ins in md.disasm(bytes(code[g0:g0+gsz]), g0)
                   if ins.mnemonic in ("svc", "bl", "blr")]
        assert not bad_get, f"focus_get() MUST be 100% lock-free (0 svc/bl/blr), saw {bad_get}"
        adrp_hits, lse_hits, fp_hits = [], [], []
        for ins in md.disasm(bytes(code[0x40:rodata_start]), 0x40):
            if ins.mnemonic == "adrp":
                adrp_hits.append((hex(ins.address), f"{ins.mnemonic} {ins.op_str}"))
            if ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES):
                lse_hits.append((hex(ins.address), f"{ins.mnemonic} {ins.op_str}"))
            if FP_SIMD_REG_RE.search(ins.op_str):
                fp_hits.append((hex(ins.address), f"{ins.mnemonic} {ins.op_str}"))
        assert len(adrp_hits) == 0, f"PIC block has ADRP: {adrp_hits[:8]}"
        assert len(lse_hits) == 0, f"PIC block has ARMv8.1 LSE: {lse_hits[:8]}"
        assert len(fp_hits) == 0, f"PIC block has FP/SIMD reg: {fp_hits[:8]}"

        # Verify zero forbidden NVRAM 32-bit constants embedded in PIC block
        for fval in FORBIDDEN_NVRAM_U32:
            assert struct.pack("<I", fval) not in code, f"Forbidden NVRAM constant 0x{fval:08x} found in PIC block!"

        # Pad to 16-byte multiple
        while len(code) % 16:
            code.append(0)
        print(f"Compiled PIC block: {len(code)} B (code=0x40..0x{rodata_start:x}, 0 ADRP, 0 LSE, 0 NVRAM, focus_avail=0x40)")
        return bytes(code), syms


def write_expected_header(hdr_p: Path, pb_s0, pb_ds, ptrs, pb_trees, block_bytes: bytes, syms: dict):
    role_off = {
        "avail":  syms["focus_avail"],
        "get":    syms["focus_get"],
        "set":    syms["focus_set"],
        "commit": syms["focus_commit"],
        "cond":   syms["focus_cond"],
    }
    lines = [
        f"/* Auto-generated by build_focus_rack_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f'#define PB_DESIGN       "{DESIGN}"',
        f'#define PB_LIB          "appFw.so"',
        f"#define PB_BLOCK_MAGIC  0x{MAGIC:08x}u",
        f"#define PB_BLOCK_BYTES  {len(block_bytes)}u",
        f"#define PB_INIT_MAG_OFF 0x{APPFW_INIT_MAG_OFF:x}u",
        f"#define PB_N_S0         {len(pb_s0)}u",
        f"#define PB_N_DS         {len(pb_ds)}u",
        f"#define PB_N_PTR        {len(ptrs)}u",
        f"#define PB_N_TREE       {len(pb_trees)}u",
        "",
        f"static const struct pb_site pb_s0[PB_N_S0] = {{",
    ]
    for a, k, ob, nb in pb_s0:
        lines.append(f"    {{ 0x{a:x}u, {len(ob)}u, {k}u, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    lines.append("};")
    lines.append("")
    lines.append("static const struct pb_site pb_ds[PB_N_DS] = {")
    for a, k, ob, nb, _ in pb_ds:
        lines.append(f"    {{ 0x{a:x}u, {len(ob)}u, {k}u, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    lines.append("};")
    lines.append("")
    lines.append("static const struct pb_ptr pb_ptr[PB_N_PTR] = {")
    for va, foff, old_t, role in ptrs:
        if isinstance(role, str) and role.startswith("appfw:"):
            new_v = 0x80000000 | int(role.split(":")[1], 16)
        else:
            new_v = role_off[role]
        lines.append(f"    {{ 0x{va:x}u, 0x{foff:x}u, 0x{old_t:x}u, 0x{new_v:x}u }},")
    lines.append("};")
    lines.append("")
    lines.append("static const struct pb_treev pb_trees[PB_N_TREE] = {")
    for va, key, old_v, new_v in pb_trees:
        lines.append(f"    {{ 0x{va:x}u, (int)0x{key:08x}u, {old_v}, {new_v} }},")
    lines.append("};")
    lines.append("")
    lines.append("static const u8 pb_block[PB_BLOCK_BYTES] = {")
    for off in range(0, len(block_bytes), 16):
        lines.append("    " + hx(block_bytes[off : off + 16]) + ",")
    lines.append("};")
    hdr_p.write_text("\n".join(lines) + "\n", encoding="ascii")


def verify_so_elf(so_p: Path, level: int):
    raw = so_p.read_bytes()
    assert len(raw) <= SO_SIZE_CAP, f"{so_p.name} too large: {len(raw)} B > {SO_SIZE_CAP} B!"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and struct.unpack_from("<H", raw, 18)[0] == 183  # AArch64

    # Verify DT_SONAME == "libJit.so" and 0 forbidden NVRAM constants
    e_phoff, = struct.unpack_from("<Q", raw, 0x20)
    e_phent, e_phnum = struct.unpack_from("<HH", raw, 0x36)
    dyn_off = dyn_sz = 0
    loads = []
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 1: loads.append(p)
        elif p[0] == 2: dyn_off, dyn_sz = p[2], p[5]

    def v2o(va):
        for p in loads:
            if p[3] <= va < p[3] + p[5]:
                return p[2] + (va - p[3])
        raise KeyError(hex(va))

    soname_idx = strtab_va = None
    for k in range(dyn_sz // 16):
        tag, val = struct.unpack_from("<qQ", raw, dyn_off + 16 * k)
        if tag == 0: break
        if tag == 14: soname_idx = val
        if tag == 5: strtab_va = val
    assert soname_idx is not None and strtab_va is not None
    so_off = v2o(strtab_va) + soname_idx
    soname = raw[so_off : raw.index(b"\x00", so_off)].decode("ascii")
    assert soname == "libJit.so", f"Bad DT_SONAME={soname!r} in {so_p.name}"

    for fval in FORBIDDEN_NVRAM_U32:
        assert struct.pack("<I", fval) not in raw, f"Forbidden NVRAM const 0x{fval:08x} in {so_p.name}!"

    # Capstone verify ZERO LSE instructions across loader .text, .init_array == 8 B, 0 SHN_UNDEF, & L36 has 0 pwrite64!
    e_shoff, = struct.unpack_from("<Q", raw, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 0x3A)
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    init_arr_sz = 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, sh_flags, sh_addr, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".init_array":
            init_arr_sz = sh_sz
        elif nm == ".dynsym":
            str_off, = struct.unpack_from("<Q", raw, e_shoff + sh_link * e_shent + 24)
            for off in range(sh_off + (sh_entsz or 24), sh_off + sh_sz, sh_entsz or 24):
                st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
                if st_shndx == 0:
                    snm = raw[str_off + st_name : raw.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    raise AssertionError(f"Undefined symbol {snm!r} in {so_p.name}!")
        elif nm == ".text":
            insns = list(md.disasm(raw[sh_off : sh_off + sh_sz], sh_addr))
            for ins in insns:
                assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES), f"LSE {ins.mnemonic} in {so_p.name}"
                assert not FP_SIMD_REG_RE.search(ins.op_str), f"FP/SIMD {ins.mnemonic} {ins.op_str} in {so_p.name}"
            if level == 36:
                for ins in insns:
                    assert not (ins.mnemonic == "mov" and ins.op_str == "x8, #0x44"), "L36 MUST NOT emit pwrite64 (68)!"
    assert init_arr_sz == 8, f"{so_p.name}: expected .init_array == 8 B, got {init_arr_sz}"

    sha = hashlib.sha256(raw).hexdigest()
    print(f"  Verified {so_p.name}: {len(raw):,} B (<= {SO_SIZE_CAP:,} B, DT_SONAME={soname}, sha256={sha[:16]}...)")
    return len(raw), sha


def build_loader_sos(hdr_p: Path):
    loader_src = (_paths.find_file("focus_rack_loader.c")).read_text(encoding="utf-8")
    audit_zero_nvram_text(loader_src, "focus_rack_loader.c")
    results = {}
    for lvl in (36, 37, 38):
        so_p = OUT_C2 / f"libJit_c2_level{lvl}_{DESIGN}.so"
        run([
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics", "-mgeneral-regs-only",
            "-Os", "-shared", "-fPIC", "-nostdlib", "-ffreestanding", "-fno-builtin",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
            "-Wl,-soname,libJit.so", "-Wl,--build-id=none", "-Wl,--gc-sections",
            "-Wall", "-Wextra", "-Werror",
            f"-DLEVEL={lvl}", f'-DPB_H="{hdr_p.as_posix()}"',
            f"-I{hdr_p.parent.as_posix()}",
            f"-I{NATV_HDR.parent.as_posix()}",
            str(_paths.find_file("focus_rack_loader.c")),
            "-o", str(so_p),
        ])
        sz, sha = verify_so_elf(so_p, lvl)
        results[lvl] = {"path": str(so_p), "size": sz, "sha256": sha}
    return results


def write_design_json(json_p: Path, pb_s0, pb_ds, ptrs, pb_trees, block_bytes, cave_bytes, so_info):
    doc = {
        "design": DESIGN,
        "firmware": "ILCE-7CM2 Ver. 2.01",
        "wave": "Wave 28",
        "ram_only": True,
        "nvram_writes": 0,
        "cpapp_patches": 0,
        "paid_license_bypasses": 0,
        "leaf": {
            "va": hex(LEAF_VA),
            "didx": hex(LEAF_DIDX),
            "grp": LEAF_GRP,
            "sid": hex(LEAF_SID),
            "nrows": len(ALIASES),
            "rows_base": hex(ROWS_BASE),
            "aliases": ALIASES,
            "labels": ROW_LABELS,
        },
        "custom_key": {
            "ev_on": hex(EV_ON),
            "ev_off": hex(EV_OFF),
            "ev_donor_mid": EV_DONOR_MID,
            "ck_group": "Focus > AF/MF",
            "ck_grp_va": hex(CK_GRP_VA),
            "ck_slot_va": hex(CK_SLOT18_VA),
            "ck_cnt_va": hex(CK_CNT_VA),
            "ck_cnt_change": "18 -> 19",
        },
        "rx_cave": {
            "va": hex(RX_CAVE_VA),
            "size": len(cave_bytes),
            "budget_end": hex(RX_CAVE_END_MAX),
            "hook_bl_va": hex(RX_HOOK_BL_VA),
            "hook_stock_target": hex(RX_HOOK_STOCK_FN),
            "adrp_count": 0,
            "lse_count": 0,
        },
        "toast_mailbox_abi": {
            "leaf_va": hex(LEAF_VA),
            "avail_off": "0x40",
            "hdr_magic": hex(MAGIC),
            "hdr_version": 1,
            "data_toast_seq_off": "0x50",
            "data_toast_accent_off": "0x54",
            "data_toast_dur_ms_off": "0x58",
            "data_toast_text_off": "0x5c",
        },
        "counts": {
            "pb_s0": len(pb_s0),
            "pb_ds": len(pb_ds),
            "pb_ptr": len(ptrs),
            "pb_trees": len(pb_trees),
            "pb_block_bytes": len(block_bytes),
        },
        "binaries": {
            f"level{k}": {
                "filename": Path(v["path"]).name,
                "size": v["size"],
                "sha256": v["sha256"],
            }
            for k, v in so_info.items()
        },
    }
    json_p.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")


def main():
    for d in (OUT_DIR, OUT_PP, OUT_C2, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    pool_h = STAGE_DIR / "focus_rack_pool.h"
    hdr_p  = OUT_PP / f"expected_pb_{DESIGN}.h"
    json_p = OUT_DESIGNS / f"{DESIGN}.json"

    labels = build_pool_header(pool_h)

    # Run host unit test suite (-O2 -Wall -Wextra -Werror -DHOST_TEST)
    with tempfile.TemporaryDirectory() as td:
        exe = _paths.host_exe(Path(td) / "test_focus_rack_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
             f"-I{STAGE_DIR}", f"-I{_paths.SRC_DIR}", f"-I{_paths.WORK_ROOT}", f"-I{STAGE_DIR.parent}", str(_paths.find_file("test_focus_rack_v1.c")), "-o", str(exe)])
        print(run([str(exe)]).strip())
        if not _paths.skip_qemu():
            import sys as _sys_q
            if str(MOD_ROOT / "qemu-bench") not in _sys_q.path:
                _sys_q.path.insert(0, str(MOD_ROOT / "qemu-bench"))
            import layer1_qemu_harness as L1  # type: ignore
            qemu_bin, _ = L1.ensure_guest_binaries(PY)
            a64_exe = Path(td) / "test_focus_rack_v1_a64"
            run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-mcpu=cortex_a53",
                 "-mno-outline-atomics", "-static", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
                 f"-I{STAGE_DIR}", f"-I{_paths.SRC_DIR}", f"-I{_paths.WORK_ROOT}", f"-I{STAGE_DIR.parent}",
                 str(_paths.find_file("test_focus_rack_v1.c")), "-o", str(a64_exe)])
            print("[QEMU AARCH64]", run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_exe)]).strip().splitlines()[-1])

    cave_bytes, hook_bl = build_rx_cave()
    pb_s0, pb_ds, ptrs, pb_trees = build_sites(labels, cave_bytes, hook_bl)
    audit_cross_module_collisions(pb_s0, pb_ds, ptrs, pb_trees)
    block_bytes, syms = compile_pic_block(pool_h)
    write_expected_header(hdr_p, pb_s0, pb_ds, ptrs, pb_trees, block_bytes, syms)
    so_info = build_loader_sos(hdr_p)
    write_design_json(json_p, pb_s0, pb_ds, ptrs, pb_trees, block_bytes, cave_bytes, so_info)

    # Run c2_level_run --selftest across Levels 36, 37, 38 (36/36 PASS each!)
    import sys
    ct6_dir = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    sys.path.insert(0, str(ct6_dir.parent / "CT1_usb_first_contact"))
    sys.path.insert(0, str(ct6_dir))
    import c2_level_run as c2
    for lvl, info in so_info.items():
        c2.PINS[(lvl, DESIGN)] = info["sha256"]
    c2.install()
    for lvl, info in so_info.items():
        lib_bytes = Path(info["path"]).read_bytes()
        c2.R.LIB_SHA256 = info["sha256"]
        c2.R.LEVEL = lvl
        done = c2.R.selftest(lib_bytes)
        assert len(done) == 36, f"Expected 36 selftest cases for L{lvl}, got {len(done)}"
        print(f"  c2_level_run --selftest L{lvl} ({DESIGN}): {len(done)}/36 PASS!")

    print("\n=== BUILD COMPLETE ===")
    print(f"  Header : {hdr_p}")
    print(f"  Design : {json_p}")
    for lvl, info in so_info.items():
        print(f"  L{lvl}    : {info['path']} ({info['size']:,} B, sha256={info['sha256']})")


if __name__ == "__main__":
    main()
