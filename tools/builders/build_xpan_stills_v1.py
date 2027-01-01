#!/usr/bin/env python3
"""
build_xpan_stills_v1.py — Build, Host-Test, Capstone-Audit, Collision-Check, Dual-Deploy &
                          Selftest Wave 10 Track 4: XPAN 65:24 & 2.35:1 Cinema/Pano Crop Stills
                          (100% RAM-Only, 0 NVRAM) for Sony ILCE-7CM2 (a7C II, Ver. 2.01):

  1. xpan_cp_c2_v1     (Levels 16/17, cpapp-b.bin):
       Cold-boot 88 B Thumb-2 dual-hook cave at 0x00c2fea0..0x00c2fef7
       (leaving 0x00c2fe90..0x00c2fe9f all zeroes for zero guard overlap with evffill_c2_v1):
         - Hook 1 @ 0x004a8398 -> b.w #0x00c2fea0 (GetStillImageSize 16px-MCU crop, gated by 0x00115800)
         - Hook 2 @ 0x00b0e0ac -> bl  #0x00c2fee4 (calls 0x00353fec live before capture-start memcpy so
           main JPEG & embedded screenNail stay 100% in lockstep on Shot #1 across Off/65:24/2.35:1!)
  2. xpan_stills_c2_v1 (Levels 36/37/38, appFw.so):
       MENU > Shooting > Image Quality/Rec > Pano Crop on dead (en9=0) donor leaf 0x5a31d60
       (lid=212, didx/grp=211=0x0d3, sid=0x05ab, stock screen 0x02e1 ENTER-to-commit) with
       exclusive Angle donor rows 1531..1533 ("Off", "65:24 XPAN", "2.35:1") + live EVF/LCD
       HUD-preserving cinema letterbox framing bars via RX cave 0x1656060..0x1656097 + 0x1798fc8.
"""

import sys as _sys_p
_sys_p.dont_write_bytecode = True
import os as _os_p
from pathlib import Path as _Path_p
_HERE = _Path_p(__file__).resolve().parent
_STAGE_PROBE = _HERE.parents[1]
_CANDS = [_HERE, _STAGE_PROBE.parents[1] / "sony-a7cii-feature-research" / "tools" / "builders"]
if _os_p.environ.get("A7CII_MOD_ROOT"):
    _CANDS.append(_Path_p(_os_p.environ["A7CII_MOD_ROOT"]) / "sony-a7cii-feature-research" / "tools" / "builders")
for _p in _CANDS:
    if _p.is_dir() and str(_p) not in _sys_p.path:
        _sys_p.path.insert(0, str(_p))
import _paths  # noqa: E402
_paths.ensure_sys_paths()
_OUT_ROOT = _STAGE_PROBE if _STAGE_PROBE.name == "out" else _paths.work_dir("build_xpan_stills_v1")

import argparse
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

STAGE_DIR    = _OUT_ROOT
LOCAL_SRC    = _OUT_ROOT / "tools" / "src"
LOCAL_TESTS  = _OUT_ROOT / "tools" / "tests"
UX_BUILD_DIR = _paths.SRC_DIR
MOD_ROOT     = _paths.MOD_ROOT
PY           = _paths.PY
DEV          = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
CPAPP_P      = DEV / "nflasha8_unpacked" / "cpapp-b.bin"
APPFW_P      = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P     = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
LIBSC_P      = DEV / "nflasha15_unpacked" / "lib" / "libsencore.so"

TEST_CT6     = _paths.UPSTREAM_DIR   / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_CT6      = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
HELPER       = TEST_CT6 / "helper"
KIT_HELPER   = KIT_CT6  / "helper"
HELPER_PP    = TEST_CT6 / "helper_pp"
KIT_PP       = KIT_CT6  / "helper_pp"
OUT_DIR      = _OUT_ROOT
OUT_PP       = OUT_DIR / "helper_pp"
HELPER_C2    = OUT_DIR / "helper_c2"
KIT_C2       = OUT_DIR / "helper_c2"
TEST_DESIGNS = OUT_DIR / "designs"
KIT_DESIGNS  = OUT_DIR / "designs"
OUT_PP.mkdir(parents=True, exist_ok=True)
HELPER_C2.mkdir(parents=True, exist_ok=True)
TEST_DESIGNS.mkdir(parents=True, exist_ok=True)

def _src_file(name: str) -> Path:
    for d in (LOCAL_SRC, LOCAL_TESTS):
        cand = d / name
        if cand.is_file():
            return cand
    return _paths.find_file(name)

CP_DESIGN    = "xpan_cp_c2_v1"
PB_DESIGN    = "xpan_stills_c2_v1"
XPAN_MAGIC   = 0x4E415058  # 'XPAN'
DATA_WORDS   = 18

# Verified Ver. 2.01 cpapp-b.bin addresses
CP_BASE          = 0x00108000
CP_HOOK_VA       = 0x004A8398  # Hook 1: GetStillImageSize tail (ldrh.w r0, [sp, #2] -> b.w #0x00c2fea0)
CP_HOOK_LINE_VA  = 0x004A8380
CP_HOOK2_VA      = 0x00B0E0AC  # Hook 2: Capture-start StillParams snapshot (add.w r0, r4, #0x28 -> bl #0x00c2fee4)
CP_HOOK2_LINE_VA = 0x00B0E080
CP_REFRESH_FN    = 0x00353FEC  # Pure 0-arg idempotent 0x0165a720 StillParams (w,h) recomputation via GetStillImageSize
CP_CAVE_VA       = 0x00C2FEA0  # 0x00c2fe90..9f left all-zero for evffill_c2_v1 ram_guard!
CP_CAVE2_VA      = 0x00C2FEE4  # Hook 2 trampoline inside same 88 B cave (+0x44..+0x4f, 12 B)
CP_CAVE_BYTES    = 0x58        # 88 B (0x00c2fea0..0x00c2fef7 <= 0x00c2feff)
CP_REG_VA        = 0x00115800
CP_PREV_LINE_VA  = 0x00F05A80
CP_PREV_TABLE    = 0x00F05AAC
CP_PREV_BYTES    = 192

# Verified Ver. 2.01 appFw.so addresses (exclusive pre-allocated resources from #188)
RW_DELTA        = 0x10000
ROW_BYTES       = 0xB8
LEAF_BYTES      = 0xC0
LEAF_VA         = 0x5A31D60   # strictly inside [0x5a29000..0x5a42fff], en9=0, sub_id=871
LEAF_LID        = 0x00D4      # 212
LEAF_GRP        = 211         # 0x00d3 (didx & group id)
LEAF_SID        = 0x05AB
DONOR_GRP       = 417
DONOR_SID       = 0x0638
CAUTION_STILLS  = 0x00003975  # Shoot Mode Movie/S&Q/TL caution

APPFW_CAVE_VA      = 0x1656060  # 56 B inside exclusive 0x1656060..0x16562ff (672 B)
APPFW_HOOK_CALL_VA = 0x1798FC8  # bl ux::gfxeng::GraphicsEngine::drawFramebuffer
APPFW_PLT_DRAW_FB  = 0x165F6D0
APPFW_DRAW_FB_GOT  = 0x5BC2370

APPFW_DLSYM          = 0x165E810
APPFW_DLSYM_GOT      = 0x5BC1C10
APPFW_GETTER_STILL_STAT = 0x285F25C
APPFW_STILL_STAT_OFF    = 0x7E5D5F8
APPFW_SYSTEM_MODE    = 0x285F040
APPFW_SYSMODE_OFF    = 0x7E5D428
APPFW_SCRMGR_PTR     = 0x75B1BB0
APPFW_SCRMGR_GETID   = 0x1E4BA34
APPFW_SCRMGR_TOPID   = 0x1E4BD4C
APPFW_DRAW_STATE_B_FN  = 0x1E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x5B884E0
APPFW_DRAW_STATE_B_OFF = 0x5C1EFE0
APPFW_CL_VAL_FN      = 0x286964C
APPFW_CL_VAL_OFF     = 0x7E70598
APPFW_CL_INH_FN      = 0x2869660
APPFW_CL_INH_OFF     = 0x7E705B4

# Wave 19 Cinema Telemetry Pro read-only getters and state offsets.
CHP_GETTER_FOCAL_MM       = 0x28805A8
CHP_OFF_FOCAL_MM          = 0x7EAF728
CHP_GETTER_APERTURE_FNO   = 0x286432C
CHP_OFF_APERTURE_FNO      = 0x7E69DB8
CHP_OFF_CINE_IRIS         = 0x7F03288
CHP_OFF_CINE_IRIS_DEN     = 0x7F032A0
CHP_OFF_APSC_MODE         = 0x7E6E9A8
CHP_GETTER_FOCUS_DIST_MM  = 0x287A8B8
CHP_OFF_FOCUS_DIST_MM     = 0x7E829D8
CHP_GETTER_IMAGER_TEMP_C  = 0x287AE30
CHP_OFF_IMAGER_TEMP_C     = 0x7E82E90
CHP_OFF_BOARD_TEMP_C      = 0x7E82EB0
CHP_GETTER_TEMP_STATE_BOX  = 0x286CF78  # PRM_temperature_state_box (1=NORMAL, 2..4=WARN)
CHP_OFF_TEMP_STATE_BOX     = 0x7E73728
CHP_GETTER_TEMP_STATE_BATT = 0x286CFA0  # PRM_temperature_state_battery (1=NORMAL, 2..4=WARN)
CHP_OFF_TEMP_STATE_BATT    = 0x7E73750
CHP_GETTER_BATT_VOLT_MV   = 0x2864EE4
CHP_OFF_BATT_VOLT_MV      = 0x7E6B790
CHP_OFF_DISPLAY_OUT       = 0x7EAF260
CHP_GETTER_DISP_STILL_MON = 0x286F8B4
CHP_OFF_DISP_STILL_MON    = 0x7E76D70
CHP_OFF_DISP_MOVIE_MON    = 0x7E76E50
CHP_OFF_DISP_STILL_EVF    = 0x7E7C508
CHP_OFF_DISP_MOVIE_EVF    = 0x7E7C528

# Wave 24 Feature 3: Ver. 2.01 Live Active Proxy Recording (BKID 0x0276: 0=ON, 1=OFF) + Movie 120p/100p FPS
APPFW_PROXY_REC_FN        = 0x2860DC8
APPFW_PROXY_REC_VAL_OFF   = 0x7E65C38
APPFW_PROXY_REC_META_OFF  = 0x7E65C40
APPFW_MOV_FMT_FN          = 0x286608C
APPFW_MOV_FMT_OFF         = 0x7E6CBD8
APPFW_MOV_FMT_BAK_OFF     = 0x7E6CBE0
APPFW_FPS_FMT5_FN         = 0x28660DC
APPFW_FPS_FMT5_OFF        = 0x7E6CC28
# Wave 31: Ver. 2.01 Live Movie Recording State getter (0=STANDBY, 1=START_PROC, 2=RECORDING)
APPFW_REC_STATUS_FN       = 0x285C1E0
APPFW_REC_STATUS_OFF      = 0x7E54C38
# Wave 38: Ver. 2.01 2-Axis IMU Roll (PRM 0x0F92, [0..359] whole deg), Pitch (PRM 0x0F93, signed whole deg),
# and IMU Invalid Flag (PRM 0x02D1, 0 = valid, non-zero = invalid) — verified via appFw.so 0x02668d70..0x02668e50!
APPFW_GETTER_ROLL         = 0x287A598
APPFW_ROLL_OFF            = 0x7E82758
APPFW_GETTER_PITCH        = 0x287A5C0
APPFW_PITCH_OFF           = 0x7E82778
APPFW_GETTER_IMU_INV      = 0x2861BFC
APPFW_IMU_INV_OFF         = 0x7E66A50

PEER_OG_LEAF_VA      = 0x5A43BC8
PEER_OG_MAGIC_NTSC   = 0x4E474F4D
PEER_OG_MAGIC_PAL    = 0x50474F4D
PEER_FILM_LEAF_VA    = 0x5A22440
PEER_FILM_MAGIC      = 0x4D4C4946
PEER_DSQ_LEAF_VA     = 0x5A10C08
PEER_DSQ_MAGIC       = 0x32515344
PEER_SFX_LEAF_VA     = 0x5A657A8
PEER_SFX_MAGIC       = 0x58465453
PEER_WH_LEAF_VA      = 0x5A053E0
PEER_WH_MAGIC_NTSC   = 0x4C414857
PEER_WH_MAGIC_PAL    = 0x50414857

LIBOBJ_INST       = 0x0174F78
LIBOBJ_MKTEXT     = 0x012459C
LIBOBJ_IMPL       = 0x02EC9B8
LIBOBJ_FBRM_PTR   = 0x02EBDE0
LIBOBJ_GPERM      = 0x01074C8
LIBOBJ_FULL_DIRTY = 0x012E478
LIBOBJ_PREP_SWAP  = 0x01133E4
LIBOBJ_DRAW_FB    = 0x0174DBC
LIBOBJ_INFRA_GETINST  = 0x00CD77C
LIBOBJ_INFRA_FINDIDX  = 0x00CE77C
LIBOBJ_INFRA_GETCACHE = 0x00CE7D0
LIBOBJ_INFRA_INST_PTR = 0x02EB6F8

STATES = [
    (0, 1531, 0x599DCA0, "Off",        0x00000000),
    (1, 1532, 0x599DD58, "65:24 XPAN", 0x58500001),
    (2, 1533, 0x599DE10, "2.35 / Crop", 0x58500002),
]
ALIASES    = [s[1] for s in STATES]
ROW_VAS    = {s[1]: s[2] for s in STATES}
XPAN_WORDS = [s[4] for s in STATES]

# Wave 23A Cinema HUD Donor Leaf (100% untouched Ver. 2.01 en9=0 leaf 0x05ab8790, didx=0x281, sid=0x06eb,
# 5 native contiguous iconless rows 2689..2693 @ 0x05a8a0d8 — 0 RB-tree moves, 0 new .so, 0 RX cave!)
HUD_LEAF_VA = 0x5AB8790
HUD_LEAF_SID = 0x06EB
HUD_STATES = [
    (0, 2689, 0x5A8A0D8, "Active Mods"),
    (1, 2690, 0x5A8A190, "Mods + Optics"),
    (2, 2691, 0x5A8A248, "Full Pro HUD"),
    (3, 2692, 0x5A8A300, "Toasts Only"),
    (4, 2693, 0x5A8A3B8, "Off"),
]
HUD_ALIASES = [s[1] for s in HUD_STATES]

# 12 panoramic preview / screenNail / thumJpg slots in 0x00f05aac..0x00f05b3b (6 rows x {[0]=16:9, [2]=3:2})
PREV_SLOTS = [
    # (row_idx, col_idx, stock_wh, xpan_wh, scope235_wh)
    (0, 0, (1920, 1080), (1920, 704), (1920, 816)),
    (0, 2, (1616, 1080), (1616, 592), (1616, 688)),
    (1, 0, ( 640,  360), ( 640, 240), ( 640, 272)),
    (1, 2, ( 640,  426), ( 640, 240), ( 640, 272)),
    (2, 0, ( 320,  180), ( 320, 120), ( 320, 136)),
    (2, 2, ( 320,  213), ( 320, 120), ( 320, 136)),
    (3, 0, ( 320,  180), ( 320, 120), ( 320, 136)),
    (3, 2, ( 320,  212), ( 320, 120), ( 320, 136)),
    (4, 0, ( 160,   90), ( 160,  60), ( 160,  68)),
    (4, 2, ( 160,  106), ( 160,  60), ( 160,  68)),
    (5, 0, (  80,   45), (  80,  30), (  80,  34)),
    (5, 2, (  80,   53), (  80,  30), (  80,  34)),
]

FORBIDDEN_NVRAM_U32  = (0x02CF195C, 0x02CF01FC, 0x0165EB40, 0x035AA8C0, 0x01C2732C)
FORBIDDEN_NVRAM_TOKS = ("02cf195c", "02cf01fc", "165eb40", "35aa8c0", "1c2732c",
                        "backup_write", "nvram_save", "bk_write", "bk_sync", "license_type_")
FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_SIMD_REG_RE = re.compile(r"\b(?:[bhsdqv]\d+|fpcr|fpsr)\b")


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

assert hashlib.sha256(cpapp).hexdigest()      == "f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428"
assert hashlib.sha256(appfw.buf).hexdigest()  == "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
assert hashlib.sha256(libobj.buf).hexdigest() == "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"
assert hashlib.sha256(libsc.buf).hexdigest()  == "3362d4b6e03dc517b04f1eb04d4199ff16d33f6e8f1bfddce657a375778d79e7"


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


def audit_zero_nvram_text(txt: str, label: str):
    low = txt.lower()
    for tok in FORBIDDEN_NVRAM_TOKS:
        # Allow protective doc comments only if not executable, so verify non-comment lines strictly!
        for line in low.splitlines():
            s = line.strip()
            if s.startswith("*") or s.startswith("/*") or s.startswith("//") or s.startswith("#"):
                continue
            assert tok not in s, f"FORBIDDEN NVRAM/LICENSE token '{tok}' in {label}: {line}"


def audit_zero_nvram_bytes(blob: bytes, label: str):
    for w in FORBIDDEN_NVRAM_U32:
        pat = struct.pack("<I", w)
        assert pat not in blob, f"FORBIDDEN NVRAM address 0x{w:08x} found in {label}!"
    assert b"LICENSE_TYPE_" not in blob, f"FORBIDDEN LICENSE_TYPE_ found in {label}!"


# =========================================================================
# 1. Assemble & Capstone-Audit xpan_cp_c2_v1 Thumb-2 Cave (0x00c2fea0..f7)
# =========================================================================
def t16(hw):         return struct.pack("<H", hw)
def t32(hw1, hw2):   return struct.pack("<HH", hw1, hw2)

def enc_bcond(cond, pc, target):
    d = (target - (pc + 4)) // 2
    assert -128 <= d < 128, f"bcond out of range: {d}"
    return t16(0xD000 | (cond << 8) | (d & 0xFF))

def enc_b16(pc, target):
    d = (target - (pc + 4)) // 2
    assert -1024 <= d < 1024, f"b16 out of range: {d}"
    return t16(0xE000 | (d & 0x7FF))

def enc_b_w(pc, target):
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    imm10, imm11 = (diff >> 12) & 0x3FF, (diff >> 1) & 0x7FF
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return t32(0xF000 | (S << 10) | imm10, 0x9000 | (J1 << 13) | (J2 << 11) | imm11)

def enc_bl_w(pc, target):
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    imm10, imm11 = (diff >> 12) & 0x3FF, (diff >> 1) & 0x7FF
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return t32(0xF000 | (S << 10) | imm10, 0xD000 | (J1 << 13) | (J2 << 11) | imm11)

def enc_cbz(rn, pc, target, nz=False):
    diff = target - (pc + 4)
    assert 0 <= diff <= 126 and (diff & 1) == 0
    i, imm5 = (diff >> 6) & 1, (diff >> 1) & 0x1F
    return t16(0xB100 | ((1 if nz else 0) << 11) | (i << 9) | (imm5 << 3) | rn)

def enc_ldr_lit(rt, pc, lit_va):
    base = (pc + 4) & ~3
    diff = lit_va - base
    assert 0 <= diff <= 1020 and (diff & 3) == 0
    return t16(0x4800 | (rt << 8) | (diff >> 2))


def build_xpan_cp_cave_and_hook():
    assert cpapp[0x00C2FE90 - CP_BASE : 0x00C2FF00 - CP_BASE] == b"\x00" * 112
    assert cpapp[CP_REG_VA  - CP_BASE : CP_REG_VA  - CP_BASE + 64] == b"\x00" * 64

    L_chk   = CP_CAVE_VA + 0x0C
    L_xpan  = CP_CAVE_VA + 0x28
    L_calc  = CP_CAVE_VA + 0x2C
    L_store = CP_CAVE_VA + 0x3E
    L_hook2 = CP_CAVE_VA + 0x44
    lit_reg = CP_CAVE_VA + 0x50
    lit_w1  = CP_CAVE_VA + 0x54
    assert L_hook2 == CP_CAVE2_VA

    buf = bytearray()
    def cur(): return CP_CAVE_VA + len(buf)

    # Hook 1 handler (+0x00..+0x43): entered from 0x004a8398 after stock ldrh r0,[sp]; strh r0,[r8]
    buf += t32(0xF8BD, 0x1002)                      # +0x00: ldrh.w r1, [sp, #2]     (stock_h)
    buf += t16(0x2E01)                              # +0x04: cmp    r6, #1         (16:9)
    buf += enc_bcond(0, cur(), L_chk)               # +0x06: beq    L_chk
    buf += t16(0x2E03)                              # +0x08: cmp    r6, #3         (3:2)
    buf += enc_bcond(1, cur(), L_store)             # +0x0a: bne    L_store        (4:3 & 1:1 bypass)
    assert cur() == L_chk
    buf += t16(0x28A0)                              # +0x0c: cmp    r0, #160       (w >= 160 guard)
    buf += enc_bcond(3, cur(), L_store)             # +0x0e: blo    L_store
    buf += enc_ldr_lit(2, cur(), lit_reg)           # +0x10: ldr    r2, [pc, #...] (0x00115800)
    buf += t16(0x6812)                              # +0x12: ldr    r2, [r2]
    buf += enc_cbz(2, cur(), L_store, nz=False)     # +0x14: cbz    r2, L_store    (Off fast path)
    buf += enc_ldr_lit(3, cur(), lit_w1)            # +0x16: ldr    r3, [pc, #...] (0x58500001)
    buf += t16(0x429A)                              # +0x18: cmp    r2, r3
    buf += enc_bcond(0, cur(), L_xpan)              # +0x1a: beq    L_xpan
    buf += t16(0x3301)                              # +0x1c: adds   r3, #1         (0x58500002)
    buf += t16(0x429A)                              # +0x1e: cmp    r2, r3
    buf += enc_bcond(1, cur(), L_store)             # +0x20: bne    L_store
    buf += t16(0x2214)                              # +0x22: movs   r2, #20        (2.35:1 = 47:20)
    buf += t16(0x232F)                              # +0x24: movs   r3, #47
    buf += enc_b16(cur(), L_calc)                   # +0x26: b      L_calc
    assert cur() == L_xpan
    buf += t16(0x2218)                              # +0x28: movs   r2, #24        (65:24 XPAN)
    buf += t16(0x2341)                              # +0x2a: movs   r3, #65
    assert cur() == L_calc
    buf += t16(0x4342)                              # +0x2c: muls   r2, r0, r2     (w * num)
    buf += t32(0xFBB2, 0xF2F3)                      # +0x2e: udiv   r2, r2, r3     ((w * num) / den)
    buf += t16(0x3208)                              # +0x32: adds   r2, #8
    buf += t32(0xF022, 0x020F)                      # +0x34: bic.w  r2, r2, #15    (16-px MCU align)
    buf += t16(0x428A)                              # +0x38: cmp    r2, r1         (clamp <= stock_h)
    buf += t16(0xBF38)                              # +0x3a: it     lo
    buf += t16(0x4611)                              # +0x3c: movlo  r1, r2
    assert cur() == L_store
    buf += t16(0x4608)                              # +0x3e: mov    r0, r1         (stock 0x004a839c stores r0)
    buf += enc_b_w(cur(), 0x004A839C)               # +0x40: b.w    #0x4a839c

    # Hook 2 trampoline (+0x44..+0x4f, 12 B, 8B AAPCS stack aligned):
    # Called via BL from 0x00b0e0ac right before memcpy(0x0171f500, 0x0165a720, 0xd64).
    # Recomputes 0x0165a720 (+0xd8/+0xdc/+0xe4/+0x10c/+0x11c) live via pure 0-arg 0x00353fec!
    assert cur() == L_hook2
    buf += t16(0xB508)                              # +0x44: push   {r3, lr}
    buf += enc_bl_w(cur(), CP_REFRESH_FN)           # +0x46: bl     #0x353fec
    buf += t32(0xF104, 0x0028)                      # +0x4a: add.w  r0, r4, #0x28  (displaced 0x00b0e0ac)
    buf += t16(0xBD08)                              # +0x4e: pop    {r3, pc}

    assert cur() == lit_reg
    buf += struct.pack("<II", CP_REG_VA, 0x58500001)
    assert len(buf) == CP_CAVE_BYTES

    mdt = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
    insns = list(mdt.disasm(bytes(buf[:0x50]), CP_CAVE_VA))
    assert sum(i.size for i in insns) == 0x50, "Thumb-2 decode gap in xpan_cp_c2_v1 cave!"
    imap = {i.address: f"{i.mnemonic} {i.op_str}".strip() for i in insns}
    assert imap[CP_CAVE_VA + 0x00] == "ldrh.w r1, [sp, #2]", imap[CP_CAVE_VA + 0x00]
    assert imap[CP_CAVE_VA + 0x2E] == "udiv r2, r2, r3", imap[CP_CAVE_VA + 0x2E]
    assert imap[CP_CAVE_VA + 0x34] == "bic r2, r2, #0xf", imap[CP_CAVE_VA + 0x34]
    assert imap[CP_CAVE_VA + 0x3E] == "mov r0, r1", imap[CP_CAVE_VA + 0x3E]
    assert imap[CP_CAVE_VA + 0x40] == "b.w #0x4a839c", imap[CP_CAVE_VA + 0x40]
    assert imap[CP_CAVE_VA + 0x44] == "push {r3, lr}", imap[CP_CAVE_VA + 0x44]
    assert imap[CP_CAVE_VA + 0x46] == f"bl #0x{CP_REFRESH_FN:x}", imap[CP_CAVE_VA + 0x46]
    assert imap[CP_CAVE_VA + 0x4A] == "add.w r0, r4, #0x28", imap[CP_CAVE_VA + 0x4A]
    assert imap[CP_CAVE_VA + 0x4E] == "pop {r3, pc}", imap[CP_CAVE_VA + 0x4E]

    hook_old = cpapp[CP_HOOK_VA - CP_BASE : CP_HOOK_VA - CP_BASE + 4]
    stock_d = list(mdt.disasm(hook_old, CP_HOOK_VA))
    assert len(stock_d) == 1 and f"{stock_d[0].mnemonic} {stock_d[0].op_str}" == "ldrh.w r0, [sp, #2]"

    hook_new = enc_b_w(CP_HOOK_VA, CP_CAVE_VA)
    new_d = list(mdt.disasm(hook_new, CP_HOOK_VA))
    assert len(new_d) == 1 and f"{new_d[0].mnemonic} {new_d[0].op_str}" == f"b.w #0x{CP_CAVE_VA:x}"

    hook_stock64 = bytes(cpapp[CP_HOOK_LINE_VA - CP_BASE : CP_HOOK_LINE_VA - CP_BASE + 64])
    hook_exp64 = bytearray(hook_stock64)
    hook_exp64[CP_HOOK_VA - CP_HOOK_LINE_VA : CP_HOOK_VA - CP_HOOK_LINE_VA + 4] = hook_new

    hook2_old = cpapp[CP_HOOK2_VA - CP_BASE : CP_HOOK2_VA - CP_BASE + 4]
    stock_d2 = list(mdt.disasm(hook2_old, CP_HOOK2_VA))
    assert len(stock_d2) == 1 and f"{stock_d2[0].mnemonic} {stock_d2[0].op_str}" == "add.w r0, r4, #0x28"

    hook2_new = enc_bl_w(CP_HOOK2_VA, CP_CAVE2_VA)
    new_d2 = list(mdt.disasm(hook2_new, CP_HOOK2_VA))
    assert len(new_d2) == 1 and f"{new_d2[0].mnemonic} {new_d2[0].op_str}" == f"bl #0x{CP_CAVE2_VA:x}"

    hook2_stock64 = bytes(cpapp[CP_HOOK2_LINE_VA - CP_BASE : CP_HOOK2_LINE_VA - CP_BASE + 64])
    hook2_exp64 = bytearray(hook2_stock64)
    hook2_exp64[CP_HOOK2_VA - CP_HOOK2_LINE_VA : CP_HOOK2_VA - CP_HOOK2_LINE_VA + 4] = hook2_new

    return (
        bytes(buf),
        hook_old, hook_new, bytes(hook_exp64), hook_stock64,
        hook2_old, hook2_new, bytes(hook2_exp64), hook2_stock64,
    )


(
    cp_cave_blob,
    cp_hook_old, cp_hook_new, cp_hook_exp64, cp_hook_stock64,
    cp_hook2_old, cp_hook2_new, cp_hook2_exp64, cp_hook2_stock64,
) = build_xpan_cp_cave_and_hook()


# =========================================================================
# 2. Assemble & Capstone-Audit appFw.so RX Cave Trampoline (0x1656060..97)
# =========================================================================
def build_appfw_trampoline():
    assert 0x1656060 <= APPFW_CAVE_VA and APPFW_CAVE_VA + 56 <= 0x1656300
    avail_ptr_va = LEAF_VA + 0xA8  # 0x5a31e08
    target_page  = avail_ptr_va & ~0xFFF
    page_off     = avail_ptr_va & 0xFFF
    assert (page_off & 7) == 0

    pg_delta = (target_page - (APPFW_CAVE_VA & ~0xFFF)) >> 12
    immlo = pg_delta & 3
    immhi = (pg_delta >> 2) & 0x7FFFF
    w_adrp      = 0x90000010 | (immlo << 29) | (immhi << 5)
    w_ldr_avail = 0xF9400210 | ((page_off // 8) << 10)
    w_sub       = 0xD1010210  # sub x16, x16, #0x40
    w_tst       = 0xF2402E1F  # tst x16, #0xfff
    w_bne       = 0x54000001 | (6 << 5)  # +0x10 -> +0x28
    w_ldr_mag   = 0xB9400211  # ldr w17, [x16]
    w_movz      = 0x5280000F | ((XPAN_MAGIC & 0xFFFF) << 5)
    w_movk      = 0x72A0000F | (((XPAN_MAGIC >> 16) & 0xFFFF) << 5)
    w_cmp       = 0x6B0F023F  # cmp w17, w15
    w_beq       = 0x54000000 | (2 << 5)  # +0x24 -> +0x2c
    b_delta     = (APPFW_PLT_DRAW_FB - (APPFW_CAVE_VA + 0x28)) // 4
    assert -(1 << 25) <= b_delta < (1 << 25)
    w_bfall     = 0x14000000 | (b_delta & 0x03FFFFFF)
    w_ldr_ehook = 0xB9400211 | ((0x34 // 4) << 10)
    w_add_ehook = 0x8B314210  # add x16, x16, w17, uxtw
    w_br        = 0xD61F0200  # br x16

    cave_bytes = struct.pack(
        "<14I",
        w_adrp, w_ldr_avail, w_sub, w_tst, w_bne,
        w_ldr_mag, w_movz, w_movk, w_cmp, w_beq,
        w_bfall, w_ldr_ehook, w_add_ehook, w_br,
    )
    assert len(cave_bytes) == 56

    bl_delta = (APPFW_CAVE_VA - APPFW_HOOK_CALL_VA) // 4
    assert -(1 << 25) <= bl_delta < (1 << 25)
    call_patch = struct.pack("<I", 0x94000000 | (bl_delta & 0x03FFFFFF))

    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
    insns = [(i.address, i.mnemonic, i.op_str) for i in md.disasm(cave_bytes, APPFW_CAVE_VA)]
    assert len(insns) == 14
    assert insns[0]  == (APPFW_CAVE_VA + 0x00, "adrp", "x16, #0x5a31000"), insns[0]
    assert insns[1]  == (APPFW_CAVE_VA + 0x04, "ldr",  "x16, [x16, #0xe08]"), insns[1]
    assert insns[2]  == (APPFW_CAVE_VA + 0x08, "sub",  "x16, x16, #0x40"), insns[2]
    assert insns[3]  == (APPFW_CAVE_VA + 0x0C, "tst",  "x16, #0xfff"), insns[3]
    assert insns[4]  == (APPFW_CAVE_VA + 0x10, "b.ne", f"#0x{APPFW_CAVE_VA + 0x28:x}"), insns[4]
    assert insns[10] == (APPFW_CAVE_VA + 0x28, "b",    f"#0x{APPFW_PLT_DRAW_FB:x}"), insns[10]
    assert insns[11] == (APPFW_CAVE_VA + 0x2C, "ldr",  "w17, [x16, #0x34]"), insns[11]
    assert insns[13] == (APPFW_CAVE_VA + 0x34, "br",   "x16"), insns[13]

    st_ins = list(md.disasm(appfw.at(APPFW_HOOK_CALL_VA, 4), APPFW_HOOK_CALL_VA))
    assert len(st_ins) == 1 and (st_ins[0].mnemonic, st_ins[0].op_str) == ("bl", f"#0x{APPFW_PLT_DRAW_FB:x}")
    nw_ins = list(md.disasm(call_patch, APPFW_HOOK_CALL_VA))
    assert len(nw_ins) == 1 and (nw_ins[0].mnemonic, nw_ins[0].op_str) == ("bl", f"#0x{APPFW_CAVE_VA:x}")
    return cave_bytes, call_patch


appfw_cave_bytes, appfw_call_patch = build_appfw_trampoline()


# =========================================================================
# 3. Generate xpan_stills_pool.h (in memory) & Run Pure-C Host Unit Test FIRST
# =========================================================================
def make_pool_header_text():
    sc_alloc  = libsc.dynsym_va("_Z9dmm_allocjPj")
    sc_free   = libsc.dynsym_va("_Z8dmm_freej")
    sc_xfer   = libsc.dynsym_va("sen_dma_transfer")
    sc_ccache = libsc.dynsym_va("_Z20sen_control_cache_cpimj")
    assert (sc_alloc, sc_free, sc_ccache, sc_xfer) == (0x0000EDA0, 0x0000EFA4, 0x00013B9C, 0x00013D90)

    g_inst       = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext     = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_gperm      = struct.unpack("<4I", libobj.at(LIBOBJ_GPERM, 16))
    g_full_dirty = struct.unpack("<6I", libobj.at(LIBOBJ_FULL_DIRTY, 24))
    g_prep_swap  = struct.unpack("<6I", libobj.at(LIBOBJ_PREP_SWAP, 24))
    g_draw_fb      = struct.unpack("<8I", libobj.at(LIBOBJ_DRAW_FB, 32))
    g_infra_inst   = struct.unpack("<8I", libobj.at(LIBOBJ_INFRA_GETINST, 32))
    g_infra_find   = struct.unpack("<8I", libobj.at(LIBOBJ_INFRA_FINDIDX, 32))
    g_infra_cache  = struct.unpack("<8I", libobj.at(LIBOBJ_INFRA_GETCACHE, 32))
    g_scrmgr     = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_GETID, 32))
    g_scrmgr_top = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_TOPID, 32))
    g_dsb        = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))
    g_cl_val     = struct.unpack("<5I", appfw.at(APPFW_CL_VAL_FN, 20))
    g_cl_inh     = struct.unpack("<5I", appfw.at(APPFW_CL_INH_FN, 20))
    g_chp_focal  = struct.unpack("<5I", appfw.at(CHP_GETTER_FOCAL_MM, 20))
    g_chp_fno    = struct.unpack("<5I", appfw.at(CHP_GETTER_APERTURE_FNO, 20))
    g_chp_fdist  = struct.unpack("<5I", appfw.at(CHP_GETTER_FOCUS_DIST_MM, 20))
    g_chp_temp      = struct.unpack("<5I", appfw.at(CHP_GETTER_IMAGER_TEMP_C, 20))
    g_chp_temp_box  = struct.unpack("<5I", appfw.at(CHP_GETTER_TEMP_STATE_BOX, 20))
    g_chp_temp_batt = struct.unpack("<5I", appfw.at(CHP_GETTER_TEMP_STATE_BATT, 20))
    g_chp_batt      = struct.unpack("<5I", appfw.at(CHP_GETTER_BATT_VOLT_MV, 20))
    g_chp_disp   = struct.unpack("<5I", appfw.at(CHP_GETTER_DISP_STILL_MON, 20))
    g_proxy_rec  = struct.unpack("<5I", appfw.at(APPFW_PROXY_REC_FN, 20))
    g_mov_fmt    = struct.unpack("<5I", appfw.at(APPFW_MOV_FMT_FN, 20))
    g_fps_fmt5   = struct.unpack("<5I", appfw.at(APPFW_FPS_FMT5_FN, 20))
    g_rec_status = struct.unpack("<5I", appfw.at(APPFW_REC_STATUS_FN, 20))
    g_still_stat = struct.unpack("<5I", appfw.at(APPFW_GETTER_STILL_STAT, 20))
    g_roll       = struct.unpack("<5I", appfw.at(APPFW_GETTER_ROLL, 20))
    g_pitch      = struct.unpack("<5I", appfw.at(APPFW_GETTER_PITCH, 20))
    g_imu_inv    = struct.unpack("<5I", appfw.at(APPFW_GETTER_IMU_INV, 20))
    g_dlsym      = struct.unpack("<4I", appfw.at(APPFW_DLSYM, 16))
    assert g_dlsym[3] == 0xD61F0220, f"Unexpected dlsym PLT stub: {[hex(x) for x in g_dlsym]}"
    for _getter in (g_chp_focal, g_chp_fno, g_chp_fdist, g_chp_temp, g_chp_temp_box, g_chp_temp_batt, g_chp_batt, g_chp_disp,
                    g_proxy_rec, g_mov_fmt, g_fps_fmt5, g_rec_status, g_still_stat, g_roll, g_pitch, g_imu_inv):
        assert _getter[4] == 0xD65F03C0, f"Cinema telemetry getter must end in ret: {[hex(x) for x in _getter]}"
    # Decode exact ADRP+ADD target VAs for Roll/Pitch/IMU_INV getters to prove 0 address drift!
    def _dec_getter_va(fn_va, words):
        w0, w1, w2, w3 = words[:4]
        assert (w0 & 0x9F000000) == 0x90000000
        imm = (((w0 >> 5) & 0x7FFFF) << 2) | ((w0 >> 29) & 3)
        if imm & (1 << 20):
            imm -= (1 << 21)
        va = (fn_va & ~0xFFF) + (imm << 12)
        for wi in (w1, w2, w3):
            assert (wi & 0x7F800000) == 0x11000000
            sh = 12 if ((wi >> 22) & 1) else 0
            va += ((wi >> 10) & 0xFFF) << sh
        return va
    assert _dec_getter_va(APPFW_GETTER_ROLL,    g_roll)    == APPFW_ROLL_OFF
    assert _dec_getter_va(APPFW_GETTER_PITCH,   g_pitch)   == APPFW_PITCH_OFF
    assert _dec_getter_va(APPFW_GETTER_IMU_INV,       g_imu_inv)       == APPFW_IMU_INV_OFF
    assert _dec_getter_va(CHP_GETTER_TEMP_STATE_BOX,  g_chp_temp_box)  == CHP_OFF_TEMP_STATE_BOX
    assert _dec_getter_va(CHP_GETTER_TEMP_STATE_BATT, g_chp_temp_batt) == CHP_OFF_TEMP_STATE_BATT
    g_sc_al      = struct.unpack("<8I", libsc.at(sc_alloc, 32))
    g_sc_fr      = struct.unpack("<8I", libsc.at(sc_free, 32))
    g_sc_xf      = struct.unpack("<8I", libsc.at(sc_xfer, 32))
    g_sc_cc      = struct.unpack("<8I", libsc.at(sc_ccache, 32))

    # Binary-verify libObj drawFramebuffer passes x20 (x19+0xb0), NOT x20+0x40, to 0x1133e4!
    md_chk = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
    dfb_tail = {i.address: (i.mnemonic, i.op_str) for i in md_chk.disasm(libobj.at(0x174E4C, 20), 0x174E4C)}
    assert dfb_tail[0x174E50] == ("mov", "x0, x20")
    assert dfb_tail[0x174E58] == ("bl", f"#0x{LIBOBJ_PREP_SWAP:x}")

    # Runtime labels: leaf title/help ("Pano Crop") + 3 rows ("Off", "65:24 XPAN", "2.35:1")
    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), "Pano Crop"),
    ]
    for _, _, rva, txt, _ in STATES:
        assert len(txt) < 12
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))

    # Wave 23A Cinema HUD runtime labels: leaf 0x05ab8790 ("Cinema HUD") + 5 native rows 2689..2693
    hud_labels = [
        (HUD_LEAF_VA + 0x00, HUD_LEAF_VA + 0x0C, appfw.u32(HUD_LEAF_VA + 0x00), appfw.u32(HUD_LEAF_VA + 0x0C), "Cinema HUD"),
    ]
    for _, _, rva, txt in HUD_STATES:
        assert len(txt) < 16
        hud_labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))

    # Verify stock preview table 0x00f05a80..0x00f05b3f (192 B)
    prev_stock192 = cpapp[CP_PREV_LINE_VA - CP_BASE : CP_PREV_LINE_VA - CP_BASE + CP_PREV_BYTES]
    prev_offs = []
    for row_i, col_i, stock_wh, _, _ in PREV_SLOTS:
        va = CP_PREV_TABLE + row_i * 24 + col_i * 4
        rel_off = va - CP_PREV_LINE_VA
        assert struct.unpack_from("<HH", prev_stock192, rel_off) == stock_wh
        prev_offs.append(rel_off)

    lines = [
        "/* Auto-generated by build_xpan_stills_v1.py from Ver. 2.01 cpapp-b.bin / appFw.so / libObj.so / libsencore.so */",
        f"#define XPAN_MAGIC              0x{XPAN_MAGIC:08x}u",
        f"#define XPAN_NSTATES            {len(STATES)}u",
        f"#define XPAN_NLABELS            {len(labels)}u",
        f"#define HUD_NSTATES             {len(HUD_STATES)}u",
        f"#define HUD_NLABELS             {len(hud_labels)}u",
        f"#define XPAN_CAVE_BYTES         {CP_CAVE_BYTES}u",
        f"#define XPAN_NPREV_SLOTS        {len(PREV_SLOTS)}u",
        f"#define XPAN_LEAF_VA            0x{LEAF_VA:x}UL",
        f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT         0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_GETTER_STILL_STAT 0x{APPFW_GETTER_STILL_STAT:x}UL",
        f"#define APPFW_STILL_STAT_OFF    0x{APPFW_STILL_STAT_OFF:x}UL",
        f"#define APPFW_SYSTEM_MODE       0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF       0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR        0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID      0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID      0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN   0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT  0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF  0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_CL_VAL_FN         0x{APPFW_CL_VAL_FN:x}UL",
        f"#define APPFW_CL_VAL_OFF        0x{APPFW_CL_VAL_OFF:x}UL",
        f"#define APPFW_CL_INH_FN         0x{APPFW_CL_INH_FN:x}UL",
        f"#define APPFW_CL_INH_OFF        0x{APPFW_CL_INH_OFF:x}UL",
        f"#define CHP_GETTER_FOCAL_MM     0x{CHP_GETTER_FOCAL_MM:x}UL",
        f"#define CHP_OFF_FOCAL_MM        0x{CHP_OFF_FOCAL_MM:x}UL",
        f"#define CHP_GETTER_APERTURE_FNO 0x{CHP_GETTER_APERTURE_FNO:x}UL",
        f"#define CHP_OFF_APERTURE_FNO    0x{CHP_OFF_APERTURE_FNO:x}UL",
        f"#define CHP_OFF_CINE_IRIS       0x{CHP_OFF_CINE_IRIS:x}UL",
        f"#define CHP_OFF_CINE_IRIS_DEN   0x{CHP_OFF_CINE_IRIS_DEN:x}UL",
        f"#define CHP_OFF_APSC_MODE       0x{CHP_OFF_APSC_MODE:x}UL",
        f"#define CHP_GETTER_FOCUS_DIST_MM 0x{CHP_GETTER_FOCUS_DIST_MM:x}UL",
        f"#define CHP_OFF_FOCUS_DIST_MM   0x{CHP_OFF_FOCUS_DIST_MM:x}UL",
        f"#define CHP_GETTER_IMAGER_TEMP_C 0x{CHP_GETTER_IMAGER_TEMP_C:x}UL",
        f"#define CHP_OFF_IMAGER_TEMP_C   0x{CHP_OFF_IMAGER_TEMP_C:x}UL",
        f"#define CHP_OFF_BOARD_TEMP_C    0x{CHP_OFF_BOARD_TEMP_C:x}UL",
        f"#define CHP_GETTER_TEMP_STATE_BOX  0x{CHP_GETTER_TEMP_STATE_BOX:x}UL",
        f"#define CHP_OFF_TEMP_STATE_BOX     0x{CHP_OFF_TEMP_STATE_BOX:x}UL",
        f"#define CHP_GETTER_TEMP_STATE_BATT 0x{CHP_GETTER_TEMP_STATE_BATT:x}UL",
        f"#define CHP_OFF_TEMP_STATE_BATT    0x{CHP_OFF_TEMP_STATE_BATT:x}UL",
        f"#define CHP_GETTER_BATT_VOLT_MV 0x{CHP_GETTER_BATT_VOLT_MV:x}UL",
        f"#define CHP_OFF_BATT_VOLT_MV    0x{CHP_OFF_BATT_VOLT_MV:x}UL",
        f"#define CHP_OFF_DISPLAY_OUT     0x{CHP_OFF_DISPLAY_OUT:x}UL",
        f"#define CHP_GETTER_DISP_STILL_MON 0x{CHP_GETTER_DISP_STILL_MON:x}UL",
        f"#define CHP_OFF_DISP_STILL_MON  0x{CHP_OFF_DISP_STILL_MON:x}UL",
        f"#define CHP_OFF_DISP_MOVIE_MON  0x{CHP_OFF_DISP_MOVIE_MON:x}UL",
        f"#define CHP_OFF_DISP_STILL_EVF  0x{CHP_OFF_DISP_STILL_EVF:x}UL",
        f"#define CHP_OFF_DISP_MOVIE_EVF  0x{CHP_OFF_DISP_MOVIE_EVF:x}UL",
        f"#define APPFW_PROXY_REC_FN       0x{APPFW_PROXY_REC_FN:x}UL",
        f"#define APPFW_PROXY_REC_VAL_OFF  0x{APPFW_PROXY_REC_VAL_OFF:x}UL",
        f"#define APPFW_PROXY_REC_META_OFF 0x{APPFW_PROXY_REC_META_OFF:x}UL",
        f"#define APPFW_MOV_FMT_FN         0x{APPFW_MOV_FMT_FN:x}UL",
        f"#define APPFW_MOV_FMT_OFF        0x{APPFW_MOV_FMT_OFF:x}UL",
        f"#define APPFW_MOV_FMT_BAK_OFF    0x{APPFW_MOV_FMT_BAK_OFF:x}UL",
        f"#define APPFW_FPS_FMT5_FN        0x{APPFW_FPS_FMT5_FN:x}UL",
        f"#define APPFW_FPS_FMT5_OFF       0x{APPFW_FPS_FMT5_OFF:x}UL",
        f"#define APPFW_REC_STATUS_FN      0x{APPFW_REC_STATUS_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF     0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define APPFW_GETTER_ROLL        0x{APPFW_GETTER_ROLL:x}UL",
        f"#define APPFW_ROLL_OFF           0x{APPFW_ROLL_OFF:x}UL",
        f"#define APPFW_GETTER_PITCH       0x{APPFW_GETTER_PITCH:x}UL",
        f"#define APPFW_PITCH_OFF          0x{APPFW_PITCH_OFF:x}UL",
        f"#define APPFW_GETTER_IMU_INV     0x{APPFW_GETTER_IMU_INV:x}UL",
        f"#define APPFW_IMU_INV_OFF        0x{APPFW_IMU_INV_OFF:x}UL",
        f"#define APPFW_PLT_DRAW_FB       0x{APPFW_PLT_DRAW_FB:x}UL",
        f"#define APPFW_DRAW_FB_GOT       0x{APPFW_DRAW_FB_GOT:x}UL",
        f"#define PEER_OG_LEAF_VA         0x{PEER_OG_LEAF_VA:x}UL",
        f"#define PEER_OG_MAGIC_NTSC      0x{PEER_OG_MAGIC_NTSC:08x}u",
        f"#define PEER_OG_MAGIC_PAL       0x{PEER_OG_MAGIC_PAL:08x}u",
        f"#define PEER_FILM_LEAF_VA       0x{PEER_FILM_LEAF_VA:x}UL",
        f"#define PEER_FILM_MAGIC         0x{PEER_FILM_MAGIC:08x}u",
        f"#define PEER_DSQ_LEAF_VA        0x{PEER_DSQ_LEAF_VA:x}UL",
        f"#define PEER_DSQ_MAGIC          0x{PEER_DSQ_MAGIC:08x}u",
        f"#define PEER_SFX_LEAF_VA        0x{PEER_SFX_LEAF_VA:x}UL",
        f"#define PEER_SFX_MAGIC          0x{PEER_SFX_MAGIC:08x}u",
        f"#define PEER_WH_LEAF_VA         0x{PEER_WH_LEAF_VA:x}UL",
        f"#define PEER_WH_MAGIC_NTSC      0x{PEER_WH_MAGIC_NTSC:08x}u",
        f"#define PEER_WH_MAGIC_PAL       0x{PEER_WH_MAGIC_PAL:08x}u",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBOBJ_FBRM_PTR         0x{LIBOBJ_FBRM_PTR:x}UL",
        f"#define LIBOBJ_GPERM            0x{LIBOBJ_GPERM:x}UL",
        f"#define LIBOBJ_FULL_DIRTY       0x{LIBOBJ_FULL_DIRTY:x}UL",
        f"#define LIBOBJ_PREP_SWAP        0x{LIBOBJ_PREP_SWAP:x}UL",
        f"#define LIBOBJ_DRAW_FB          0x{LIBOBJ_DRAW_FB:x}UL",
        f"#define LIBOBJ_INFRA_GETINST    0x{LIBOBJ_INFRA_GETINST:x}UL",
        f"#define LIBOBJ_INFRA_FINDIDX    0x{LIBOBJ_INFRA_FINDIDX:x}UL",
        f"#define LIBOBJ_INFRA_GETCACHE   0x{LIBOBJ_INFRA_GETCACHE:x}UL",
        f"#define LIBOBJ_INFRA_INST_PTR   0x{LIBOBJ_INFRA_INST_PTR:x}UL",
        f"#define LIBSC_DMM_ALLOC         0x{sc_alloc:x}UL",
        f"#define LIBSC_DMM_FREE          0x{sc_free:x}UL",
        f"#define LIBSC_DMA_XFER          0x{sc_xfer:x}UL",
        f"#define LIBSC_CCACHE            0x{sc_ccache:x}UL",
        f"static const u32 XPAN_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 HUD_ALIASES[{len(HUD_ALIASES)}] = {{ {', '.join(f'{a}u' for a in HUD_ALIASES)} }};",
        f"static const u32 XPAN_WORDS[{len(XPAN_WORDS)}] = {{ {fmt_u32(XPAN_WORDS)} }};",
        f"static const u8  XPAN_HOOK_EXP64[64] = {{ {hx(cp_hook_exp64)} }};",
        f"static const u8  XPAN_HOOK_STOCK64[64] = {{ {hx(cp_hook_stock64)} }};",
        f"static const u8  XPAN_HOOK2_EXP64[64] = {{ {hx(cp_hook2_exp64)} }};",
        f"static const u8  XPAN_HOOK2_STOCK64[64] = {{ {hx(cp_hook2_stock64)} }};",
        f"static const u8  XPAN_CAVE_EXP[{CP_CAVE_BYTES}] = {{ {hx(cp_cave_blob)} }};",
        f"static const u8  XPAN_PREV_STOCK192[{CP_PREV_BYTES}] = {{ {hx(prev_stock192)} }};",
        f"static const u16 XPAN_PREV_OFFS[{len(prev_offs)}] = {{ {', '.join(f'{o}u' for o in prev_offs)} }};",
        f"static const u16 XPAN_PREV_WH[3][{len(PREV_SLOTS)}][2] = {{",
    ]
    for mode_col in (2, 3, 4):  # stock_wh, xpan_wh, scope235_wh
        pairs = ", ".join(f"{{ {s[mode_col][0]}u, {s[mode_col][1]}u }}" for s in PREV_SLOTS)
        lines.append(f"    {{ {pairs} }},")
    lines += [
        "};",
        f"static const u32 G_INST[7]         = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]       = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_GPERM[4]        = {{ {fmt_u32(g_gperm)} }};",
        f"static const u32 G_FULL_DIRTY[6]   = {{ {fmt_u32(g_full_dirty)} }};",
        f"static const u32 G_PREP_SWAP[6]    = {{ {fmt_u32(g_prep_swap)} }};",
        f"static const u32 G_DRAW_FB[8]      = {{ {fmt_u32(g_draw_fb)} }};",
        f"static const u32 G_INFRA_GETINST[8] = {{ {fmt_u32(g_infra_inst)} }};",
        f"static const u32 G_INFRA_FINDIDX[8] = {{ {fmt_u32(g_infra_find)} }};",
        f"static const u32 G_INFRA_GETCACHE[8]= {{ {fmt_u32(g_infra_cache)} }};",
        f"static const u32 G_SCRMGR[8]       = {{ {fmt_u32(g_scrmgr)} }};",
        f"static const u32 G_SCRMGR_TOP[8]   = {{ {fmt_u32(g_scrmgr_top)} }};",
        f"static const u32 G_DRAW_STATE_B[7] = {{ {fmt_u32(g_dsb)} }};",
        f"static const u32 G_CL_VAL_FN[5]    = {{ {fmt_u32(g_cl_val)} }};",
        f"static const u32 G_CL_INH_FN[5]    = {{ {fmt_u32(g_cl_inh)} }};",
        f"static const u32 G_CHP_FOCAL[5]    = {{ {fmt_u32(g_chp_focal)} }};",
        f"static const u32 G_CHP_FNO[5]      = {{ {fmt_u32(g_chp_fno)} }};",
        f"static const u32 G_CHP_FDIST[5]    = {{ {fmt_u32(g_chp_fdist)} }};",
        f"static const u32 G_CHP_TEMP[5]      = {{ {fmt_u32(g_chp_temp)} }};",
        f"static const u32 G_CHP_TEMP_BOX[5]  = {{ {fmt_u32(g_chp_temp_box)} }};",
        f"static const u32 G_CHP_TEMP_BATT[5] = {{ {fmt_u32(g_chp_temp_batt)} }};",
        f"static const u32 G_CHP_BATT[5]      = {{ {fmt_u32(g_chp_batt)} }};",
        f"static const u32 G_CHP_DISP_SM[5]  = {{ {fmt_u32(g_chp_disp)} }};",
        f"static const u32 G_PROXY_REC_FN[5] = {{ {fmt_u32(g_proxy_rec)} }};",
        f"static const u32 G_MOV_FMT_FN[5]   = {{ {fmt_u32(g_mov_fmt)} }};",
        f"static const u32 G_FPS_FMT5_FN[5]  = {{ {fmt_u32(g_fps_fmt5)} }};",
        f"static const u32 G_REC_STATUS[5]   = {{ {fmt_u32(g_rec_status)} }};",
        f"static const u32 G_STILL_STAT[5]   = {{ {fmt_u32(g_still_stat)} }};",
        f"static const u32 G_ROLL[5]         = {{ {fmt_u32(g_roll)} }};",
        f"static const u32 G_PITCH[5]        = {{ {fmt_u32(g_pitch)} }};",
        f"static const u32 G_IMU_INV[5]      = {{ {fmt_u32(g_imu_inv)} }};",
        f"static const u32 G_DLSYM[4]        = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_SC_ALLOC[8]     = {{ {fmt_u32(g_sc_al)} }};",
        f"static const u32 G_SC_FREE[8]      = {{ {fmt_u32(g_sc_fr)} }};",
        f"static const u32 G_SC_XFER[8]      = {{ {fmt_u32(g_sc_xf)} }};",
        f"static const u32 G_SC_CCACHE[8]    = {{ {fmt_u32(g_sc_cc)} }};",
        "static const struct xpan_label_slot XPAN_LABELS[XPAN_NLABELS] = {",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    lines.append("static const struct hud_label_slot HUD_LABELS[HUD_NLABELS] = {")
    for va_a, va_b, ea, eb, txt in hud_labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    return "\n".join(lines) + "\n", labels, hud_labels


pool_txt, xpan_labels, hud_labels = make_pool_header_text()


def run_host_unit_tests():
    blk_src  = _src_file("xpan_stills_block.c").read_text(encoding="utf8")
    test_src = _src_file("test_xpan_stills_v1.c").read_text(encoding="utf8")
    ux_hdr   = _src_file("ux_toast_bus.h").read_text(encoding="utf8")
    fg_builders = _HERE if (_HERE / "build_frame_guides_v1.py").is_file() else (_paths.REPO_ROOT / "tools" / "builders")
    fg_src = LOCAL_SRC if (LOCAL_SRC / "frame_guides_block.c").is_file() else (_paths.REPO_ROOT / "tools" / "src")
    os.environ["A7CII_MOD_ROOT"] = str(MOD_ROOT)
    if str(fg_builders) not in sys.path:
        sys.path.insert(0, str(fg_builders))
    import build_frame_guides_v1 as fg_builder  # type: ignore
    fg_pool_txt, _ = fg_builder.build_pool_header_text()
    audit_zero_nvram_text(blk_src, "xpan_stills_block.c")
    audit_zero_nvram_text(ux_hdr,  "ux_toast_bus.h")
    audit_zero_nvram_text(pool_txt, "xpan_stills_pool.h")
    # Regression guards for Wave 11 live-hardware fixes:
    assert "0x1133e4" not in blk_src or "(x20_40)" not in [
        ln for ln in blk_src.splitlines() if ("0x1133e4" in ln or "LIBOBJ_PREP_SWAP" in ln)
    ], "REGRESSION: PrepareSwap (0x1133e4) must NEVER receive x20_40!"
    assert "LIBOBJ_PREP_SWAP)(x20)" in blk_src, "PrepareSwap must receive x20 (gfxeng + 0xb0)!"
    assert "LIBOBJ_FULL_DIRTY)(x20_40)" in blk_src, "Full-dirty invalidation must call 0x12e478(x20_40)!"
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "ux_toast_bus.h").write_text(ux_hdr, encoding="utf8", newline="\n")
        peer_hdr_p = _src_file("wave24_frontier_peer.h")
        (td / "wave24_frontier_peer.h").write_text(peer_hdr_p.read_text(encoding="utf8"), encoding="utf8", newline="\n")
        (td / "xpan_custom_crop.h").write_text(_src_file("xpan_custom_crop.h").read_text(encoding="utf8"), encoding="utf8", newline="\n")
        (td / "fsys_sd_common.h").write_text(_src_file("fsys_sd_common.h").read_text(encoding="utf8"), encoding="utf8", newline="\n")
        (td / "xpan_stills_pool.h").write_text(pool_txt, encoding="ascii", newline="\n")
        (td / "xpan_stills_block.c").write_text(blk_src, encoding="utf8", newline="\n")
        (td / "test_xpan_stills_v1.c").write_text(test_src, encoding="utf8", newline="\n")
        (td / "frame_guides_core.h").write_text(
            (fg_src / "frame_guides_core.h").read_text(encoding="utf8"),
            encoding="utf8", newline="\n",
        )
        (td / "frame_guides_block.c").write_text(
            (fg_src / "frame_guides_block.c").read_text(encoding="utf8"),
            encoding="utf8", newline="\n",
        )
        (td / "frame_guides_pool.h").write_text(fg_pool_txt, encoding="ascii", newline="\n")
        exe = _paths.host_exe(td / "test_xpan_stills_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-Wno-unused-function",
             "-DHOST_TEST", str(td / "test_xpan_stills_v1.c"), str(td / "frame_guides_block.c"),
             "-o", str(exe)])
        out = run([str(exe), str(CPAPP_P), str(APPFW_P)])
        print("  [HOST x86_64]", out.strip())
        assert "ALL " in out and "HOST ASSERTIONS PASSED" in out
        qemu_bin = MOD_ROOT / "qemu-bench" / "wsl-tools" / "qemu-aarch64-static"
        if not _paths.skip_qemu() and qemu_bin.is_file():
            def _wsl(p_):
                rp = str(Path(p_).resolve()).replace("\\", "/")
                return f"/mnt/{rp[0].lower()}{rp[2:]}" if (len(rp) >= 2 and rp[1] == ":") else rp
            a64 = td / "test_xpan_stills_v1_a64"
            run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl",
                 "-mcpu=cortex_a53", "-static", "-O2", "-Wall", "-Wextra", "-Werror",
                 "-Wno-unused-function", "-DHOST_TEST",
                 str(td / "test_xpan_stills_v1.c"), str(td / "frame_guides_block.c"),
                 "-o", str(a64)])
            qout = run(["wsl", "-d", "Ubuntu", "--", _wsl(qemu_bin), _wsl(a64), _wsl(CPAPP_P), _wsl(APPFW_P)])
            print("  [QEMU AARCH64]", qout.strip())
            assert "ALL " in qout and "HOST ASSERTIONS PASSED" in qout
            gcc_bin = td / "test_xpan_stills_v1_gcc"
            run(["wsl", "-d", "Ubuntu", "--", "gcc", "-O2", "-Wall", "-Wextra", "-Werror",
                 "-Wno-unused-function", "-Wno-attributes", "-DHOST_TEST",
                 _wsl(td / "test_xpan_stills_v1.c"), _wsl(td / "frame_guides_block.c"),
                 "-o", _wsl(gcc_bin)])
            gout = run(["wsl", "-d", "Ubuntu", "--", _wsl(gcc_bin), _wsl(CPAPP_P), _wsl(APPFW_P)])
            print("  [WSL2 GCC]", gout.strip())
            assert "ALL " in gout and "HOST ASSERTIONS PASSED" in gout


print("=== Step 1: Pure-C Host Unit Test & Wave 23A UX Verification ===")
run_host_unit_tests()


# =========================================================================
# 4. Staged Wave 23A Build (xpan_cp_c2_v1 unchanged; ZERO writes outside STAGE_DIR!)
# =========================================================================
cc_so = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
    "-mcpu=cortex_a53", "-shared", "-fPIC", "-Os", "-nostdlib",
    "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
    "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
    "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096", "-Wl,-soname,libJit.so",
]
cc_so_pb = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
    "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-mno-implicit-float", "-mno-outline-atomics",
    "-fno-vectorize", "-fno-slp-vectorize", "-fno-ident", "-fno-jump-tables",
    "-shared", "-fPIC", "-Oz", "-g0", "-s", "-nostdlib",
    "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fmerge-all-constants",
    "-ffunction-sections", "-fdata-sections",
    "-fno-asynchronous-unwind-tables", "-fno-unwind-tables", "-Wall", "-Wextra", "-Werror",
    "-Wl,--no-undefined", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-z,norelro",
    "-Wl,-z,max-page-size=4096", "-Wl,-soname,libJit.so",
]

def build_and_deploy_xpan_cp():
    words = []
    for i in range(0, CP_CAVE_BYTES, 4):
        va = CP_CAVE_VA + i
        words.append((va, b"\x00\x00\x00\x00", cp_cave_blob[i : i + 4]))
    words.append((CP_HOOK_VA, cp_hook_old, cp_hook_new))
    words.append((CP_HOOK2_VA, cp_hook2_old, cp_hook2_new))

    guards = [
        (0x004A8380, cpapp[0x004A8380 - CP_BASE : 0x004A8390 - CP_BASE]),
        (0x004A8390, cpapp[0x004A8390 - CP_BASE : 0x004A8398 - CP_BASE]),
        (0x004A839C, cpapp[0x004A839C - CP_BASE : 0x004A83AC - CP_BASE]),
        (0x00B0E09C, cpapp[0x00B0E09C - CP_BASE : 0x00B0E0AC - CP_BASE]),
        (0x00B0E0B0, cpapp[0x00B0E0B0 - CP_BASE : 0x00B0E0C0 - CP_BASE]),
        (0x00C2FEF8, cpapp[0x00C2FEF8 - CP_BASE : 0x00C2FF00 - CP_BASE]),
    ]
    for va, ob, nb in words:
        assert cpapp[va - CP_BASE : va - CP_BASE + 4] == ob and ob != nb and (va & 3) == 0

    lines = [
        f"/* Generated by build_xpan_stills_v1.py: {CP_DESIGN} (XPAN 65:24 & 2.35:1 GetStillImageSize 16px-MCU cave). */",
        f'#define WORDS_DESIGN "{CP_DESIGN}"',
        "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
        "static const struct ram_word ram_words[] = {",
    ]
    for va, ob, nb in words:
        lines.append(f"    {{ 0x{va:08x}, {{ {hx(ob)} }}, {{ {hx(nb)} }} }},")
    lines += [
        "};",
        "struct ram_guard { u32 address; u32 len; u8 bytes[16]; };",
        "static const struct ram_guard ram_guards[] = {",
    ]
    for ga, gb in guards:
        lines.append(f"    {{ 0x{ga:08x}, {len(gb)}, {{ {fmt16(gb)} }} }},")
    lines.append("};")
    h_txt = "\n".join(lines) + "\n"
    OUT_PP.mkdir(parents=True, exist_ok=True)
    HELPER_C2.mkdir(parents=True, exist_ok=True)
    TEST_DESIGNS.mkdir(parents=True, exist_ok=True)
    for hdir in (OUT_DIR / "helper", OUT_PP):
        hdir.mkdir(parents=True, exist_ok=True)
        (hdir / f"expected_words_{CP_DESIGN}.h").write_text(h_txt, encoding="utf8", newline="\n")

    doc = {
        "design": CP_DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "title": "XPAN 65:24 & 2.35:1 Cinema/Pano Stills GetStillImageSize 16px-MCU Cold-Boot Cave",
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, RAM only (0 NVRAM writes)",
        "generated_by": "build_xpan_stills_v1.py",
        "cave": {"va": f"0x{CP_CAVE_VA:08x}", "bytes": CP_CAVE_BYTES, "evffill_guard_0xc2fe90_untouched": True},
        "mode_register": {"va": f"0x{CP_REG_VA:08x}", "cold_boot_value": "0x00000000", "cache_line": "0x00115800..0x0011583f"},
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in words],
        "guards": [{"ram_address": f"0x{ga:x}", "bytes": gb.hex()} for ga, gb in guards],
    }
    j_txt = json.dumps(doc, indent=2) + "\n"
    for ddir in (TEST_DESIGNS,):
        ddir.mkdir(parents=True, exist_ok=True)
        (ddir / f"{CP_DESIGN}.json").write_text(j_txt, encoding="utf8", newline="\n")

    shas = {}
    for lv in (16, 17):
        out_so = HELPER_C2 / f"libJit_c2_level{lv}_{CP_DESIGN}.so"
        run(cc_so + [f"-DLEVEL={lv}", f"-I{OUT_DIR / 'helper'}", f'-DWORDS_H="expected_words_{CP_DESIGN}.h"',
                     "readcheck.c", str(LIBSC_P), "-o", str(out_so)], cwd=KIT_HELPER)
        data = out_so.read_bytes()
        audit_zero_nvram_bytes(data, out_so.name)
        assert len(data) <= 65520, f"{out_so.name} > 65520 B!"
        sha = hashlib.sha256(data).hexdigest()
        print(f"  BUILT {out_so.name}: {len(data)} B ({len(words)} words, {len(guards)} guards), SHA256={sha}")
        shas[(lv, CP_DESIGN)] = (sha, len(data))
    return shas

print("=== Step 2: Build xpan_cp_c2_v1 (Levels 16/17, DT_SONAME=libJit.so) ===")
cp_shas = build_and_deploy_xpan_cp()



# =========================================================================
# 5. Build Sites, Compile & Capstone-Audit PIC Block, Build xpan_stills_c2_v1
# =========================================================================
def build_xpan_stills_sites():
    assert 0x5A29000 <= LEAF_VA <= 0x5A42FFF and LEAF_VA != 0x5A43BC8

    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x3DD2960 + 8 * k)
        if a in ROW_VAS:
            grp[a] = g
    for a in ALIASES:
        assert grp[a] == DONOR_GRP, f"group_array[{a}] = {grp[a]} != {DONOR_GRP}"
    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if a in ROW_VAS:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_VAS[a]

    # Verify leaf 0x5a31d60 stock invariants
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x18) == 0x20000001 and appfw.u32(LEAF_VA + 0x1C) == 0x20000001
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1  # ALREADY 0x02e1 ENTER-to-commit in Main Menu!
    assert appfw.u32(LEAF_VA + 0x24) == 0x000004B7  # -> 0x000000d4
    assert appfw.at(LEAF_VA + 0x28, 4) == b"\x01\x00\x00\x00"  # Stills-visible, Movie-hidden!
    assert struct.unpack("<H", appfw.at(LEAF_VA + 0x3E, 2))[0] == 0
    assert appfw.u32(LEAF_VA + 0x54) == 2 and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0xB8) == 0x00004946

    rows = {a: bytearray(appfw.at(ROW_VAS[a], ROW_BYTES)) for a in ALIASES}
    row_plan = []
    for idx, alias, rva, _, _ in STATES:
        r = rows[alias]
        assert appfw.in_relro(rva, ROW_BYTES)
        assert struct.unpack_from("<ii", r, 0) == (alias, alias)
        assert bytes(r[0x1C:0x1E]) == b"\x01\x01"
        assert struct.unpack_from("<H", r, 0x32)[0] == 0
        assert struct.unpack_from("<I", r, 0x64)[0] == DONOR_SID
        assert struct.unpack_from("<I", r, 0xA8)[0] == 0x00004946
        row_plan.append((alias, 0x32, struct.pack("<H", 1)))
        row_plan.append((alias, 0x60, struct.pack("<II", idx, LEAF_SID)))
        row_plan.append((alias, 0xA8, struct.pack("<I", CAUTION_STILLS)))

    row_sites = []
    for alias, off, new_b in row_plan:
        va = ROW_VAS[alias] + off
        old_b = bytes(rows[alias][off : off + len(new_b)])
        assert old_b != new_b and appfw.at(va, len(new_b)) == old_b
        assert not (appfw.relocated & set(range(va, va + len(new_b))))
        rows[alias][off : off + len(new_b)] = new_b
        row_sites.append((va, 1, old_b, new_b, va - RW_DELTA))
    row_sites.sort(key=lambda x: x[0])

    # Label slots (kind=2): XPAN (1 leaf + 3 rows = 8) + Cinema HUD (1 leaf + 5 rows = 12) = 20 slots
    label_sites = []
    for va_a, va_b, ea, eb, _ in xpan_labels + hud_labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # Wave 23A Cinema HUD donor leaf 0x05ab8790 + 5 native rows 2689..2693 (0 RB-tree moves!)
    assert appfw.in_relro(HUD_LEAF_VA, LEAF_BYTES)
    assert appfw.u32(HUD_LEAF_VA + 0x20) == 0x000002E1
    assert appfw.u32(HUD_LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(HUD_LEAF_VA + 0x28, 4) == b"\x01\x01\x00\x00"  # Stills & Movie!
    assert struct.unpack("<H", appfw.at(HUD_LEAF_VA + 0x3E, 2))[0] == 0
    assert appfw.u32(HUD_LEAF_VA + 0x54) == 5 and appfw.u32(HUD_LEAF_VA + 0x64) == HUD_LEAF_SID
    assert appfw.relative[HUD_LEAF_VA + 0x58] == HUD_STATES[0][2]

    hud_row_sites = []
    hud_guards = [
        (HUD_LEAF_VA + 0x04, 0, appfw.at(HUD_LEAF_VA + 0x04, 8),  b"", HUD_LEAF_VA + 0x04 - RW_DELTA),
        (HUD_LEAF_VA + 0x20, 0, appfw.at(HUD_LEAF_VA + 0x20, 4),  b"", HUD_LEAF_VA + 0x20 - RW_DELTA),
        (HUD_LEAF_VA + 0x28, 0, appfw.at(HUD_LEAF_VA + 0x28, 4),  b"", HUD_LEAF_VA + 0x28 - RW_DELTA),
        (HUD_LEAF_VA + 0x54, 0, appfw.at(HUD_LEAF_VA + 0x54, 4),  b"", HUD_LEAF_VA + 0x54 - RW_DELTA),
        (HUD_LEAF_VA + 0x60, 0, appfw.at(HUD_LEAF_VA + 0x60, 16), b"", HUD_LEAF_VA + 0x60 - RW_DELTA),
    ]
    for idx, alias, rva, _ in HUD_STATES:
        assert appfw.in_relro(rva, ROW_BYTES)
        assert struct.unpack("<ii", appfw.at(rva, 8)) == (alias, alias)
        assert appfw.at(rva + 0x1C, 2) == b"\x01\x01"
        assert appfw.u32(rva + 0x64) == HUD_LEAF_SID
        hud_guards.append((rva, 0, appfw.at(rva, 8), b"", rva - RW_DELTA))
        cur_en9 = struct.unpack("<H", appfw.at(rva + 0x32, 2))[0]
        if cur_en9 != 1:
            hud_row_sites.append((rva + 0x32, 1, struct.pack("<H", cur_en9), struct.pack("<H", 1), rva + 0x32 - RW_DELTA))
        cur_val = appfw.u32(rva + 0x60)
        if cur_val != idx:
            hud_row_sites.append((rva + 0x60, 1, struct.pack("<I", cur_val), struct.pack("<I", idx), rva + 0x60 - RW_DELTA))
    for va, _, ob, nb, _ in hud_row_sites:
        assert ob != nb and appfw.at(va, len(ob)) == ob and not (appfw.relocated & set(range(va, va + len(ob))))

    # Leaf scalar sites: XPAN + Cinema HUD (col9 0 -> 1 LAST!)
    leaf_sites = [
        (LEAF_VA + 0x24, 1, appfw.at(LEAF_VA + 0x24, 4), struct.pack("<I", LEAF_LID),       LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0xB8, 1, appfw.at(LEAF_VA + 0xB8, 4), struct.pack("<I", CAUTION_STILLS), LEAF_VA + 0xB8 - RW_DELTA),
        (LEAF_VA + 0x54, 1, appfw.at(LEAF_VA + 0x54, 4), struct.pack("<I", len(STATES)),    LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, appfw.at(LEAF_VA + 0x3E, 2), struct.pack("<H", 1),              LEAF_VA + 0x3E - RW_DELTA),
        (HUD_LEAF_VA + 0x24, 1, appfw.at(HUD_LEAF_VA + 0x24, 4), struct.pack("<I", 0x000000D4), HUD_LEAF_VA + 0x24 - RW_DELTA),
        (HUD_LEAF_VA + 0x3E, 1, appfw.at(HUD_LEAF_VA + 0x3E, 2), struct.pack("<H", 1),          HUD_LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites:
        assert ob != nb and not (appfw.relocated & set(range(va, va + len(ob))))

    # Data guards: 3 XPAN row header guards + XPAN leaf + Cinema HUD leaf & 5 rows
    guards_d = [(ROW_VAS[a], 0, appfw.at(ROW_VAS[a], 8), b"", ROW_VAS[a] - RW_DELTA) for a in ALIASES] + [
        (LEAF_VA + 0x04, 0, appfw.at(LEAF_VA + 0x04, 8),  b"", LEAF_VA + 0x04 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 4),  b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x28, 0, appfw.at(LEAF_VA + 0x28, 4),  b"", LEAF_VA + 0x28 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 16), b"", LEAF_VA + 0x60 - RW_DELTA),
    ] + hud_guards
    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + hud_row_sites + label_sites + leaf_sites

    # seg0 (.text RX cave 0x1656060..0x1656097 written FIRST; callsite 0x1798fc8 written LAST!)
    pb_s0 = [
        (0x000000,               0, appfw.buf[:16],                                      b""),
        (APPFW_HOOK_CALL_VA - 8, 0, appfw.at(APPFW_HOOK_CALL_VA - 8, 8),                 b""),
        (APPFW_HOOK_CALL_VA + 4, 0, appfw.at(APPFW_HOOK_CALL_VA + 4, 8),                 b""),
        (APPFW_CAVE_VA + 0x00,   1, appfw.at(APPFW_CAVE_VA + 0x00, 16),                   appfw_cave_bytes[0x00:0x10]),
        (APPFW_CAVE_VA + 0x10,   1, appfw.at(APPFW_CAVE_VA + 0x10, 16),                   appfw_cave_bytes[0x10:0x20]),
        (APPFW_CAVE_VA + 0x20,   1, appfw.at(APPFW_CAVE_VA + 0x20, 16),                   appfw_cave_bytes[0x20:0x30]),
        (APPFW_CAVE_VA + 0x30,   1, appfw.at(APPFW_CAVE_VA + 0x30, 8),                    appfw_cave_bytes[0x30:0x38]),
        (APPFW_HOOK_CALL_VA,     1, appfw.at(APPFW_HOOK_CALL_VA, 4),                     appfw_call_patch),
    ]
    for a, k, ob, nb in pb_s0:
        assert appfw.at(a, len(ob)) == ob
        assert not (appfw.relocated & set(range(a, a + len(ob))))
        if k == 1:
            assert len(ob) == len(nb) and ob != nb

    # 27 R_AARCH64_RELATIVE pointer slots: 12 XPAN (6 leaf + 3*2 rows) + 15 Cinema HUD (5 leaf + 5*2 rows)
    ptr_specs = [
        (LEAF_VA + 0x58, "rows"),
        (LEAF_VA + 0x70, "cond"),
        (LEAF_VA + 0x78, "get"),
        (LEAF_VA + 0x80, "set"),
        (LEAF_VA + 0x88, "commit"),
        (LEAF_VA + 0xA8, "avail"),
    ]
    for _, _, rva, _, _ in STATES:
        ptr_specs.append((rva + 0x58, "cond"))
        ptr_specs.append((rva + 0x98, "avail"))
    ptr_specs += [
        (HUD_LEAF_VA + 0x70, "hud_cond"),
        (HUD_LEAF_VA + 0x78, "hud_get"),
        (HUD_LEAF_VA + 0x80, "hud_set"),
        (HUD_LEAF_VA + 0x88, "hud_commit"),
        (HUD_LEAF_VA + 0xA8, "hud_avail"),
    ]
    for _, _, rva, _ in HUD_STATES:
        ptr_specs.append((rva + 0x58, "hud_cond"))
        ptr_specs.append((rva + 0x98, "hud_avail"))

    ptrs = []
    for va, role in ptr_specs:
        assert va in appfw.relative and (va & 7) == 0 and appfw.in_relro(va, 8)
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"pb_ds/ptr overlap: 0x{a:x}+{la} vs 0x{b:x}"

    pb_trees = [(0x7602F70, alias, DONOR_GRP, LEAF_GRP) for alias in ALIASES]
    block_rows = [bytes(rows[a]) for a in ALIASES]
    return pb_s0, pb_ds, ptrs, pb_trees, block_rows



FORBIDDEN_OBJ_RELOC_TYPES = {
    257: "R_AARCH64_ABS64",
    258: "R_AARCH64_ABS32",
    259: "R_AARCH64_ABS16",
    1025: "R_AARCH64_GLOB_DAT",
    1026: "R_AARCH64_JUMP_SLOT",
    1027: "R_AARCH64_RELATIVE",
}

def audit_obj_zero_abs_relocs(obj_path: Path):
    ob = obj_path.read_bytes()
    assert ob[:5] == b"\x7fELF\x02" and ob[5] == 1
    e_shoff, = struct.unpack_from("<Q", ob, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", ob, 0x3A)
    shstr_off, = struct.unpack_from("<Q", ob, e_shoff + e_shstr * e_shent + 24)
    bad = []
    total = 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, _, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", ob, sh)
        if sh_type not in (4, 9):
            continue
        sec_nm = ob[shstr_off + sh_name : ob.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        step = sh_entsz or (24 if sh_type == 4 else 16)
        for off in range(sh_off, sh_off + sh_sz, step):
            r_off, r_info = struct.unpack_from("<QQ", ob, off)
            rtype = r_info & 0xFFFFFFFF
            total += 1
            if rtype in FORBIDDEN_OBJ_RELOC_TYPES:
                bad.append((sec_nm, hex(r_off), FORBIDDEN_OBJ_RELOC_TYPES[rtype]))
    assert not bad, f"FORBIDDEN unrelocated PIC relocs in {obj_path.name}: {bad[:12]}"
    print(f"  PIC .o relocation audit PASS ({obj_path.name}): 0 R_AARCH64_ABS64/RELATIVE across {total} relocs!")

def audit_pb_block_zero_internal_str_ptrs(code_bytes: bytes, label: str):
    hits = []
    n = len(code_bytes)
    for off in range(0x40, n - 7, 8):
        q, = struct.unpack_from("<Q", code_bytes, off)
        if 0x40 <= q < n:
            end = code_bytes.find(b"\x00", q, min(n, q + 256))
            if end != -1 and (end - q) >= 3 and all(0x20 <= b <= 0x7E for b in code_bytes[q:end]):
                hits.append((hex(off), hex(q), code_bytes[q:end].decode("ascii")))
    assert not hits, f"FORBIDDEN internal ASCII string pointers in {label}: {hits[:10]}"

def compile_and_audit_pic_block(block_rows):
    src_txt = _src_file("xpan_stills_block.c").read_text(encoding="utf8")
    ux_hdr  = _src_file("ux_toast_bus.h").read_text(encoding="utf8")
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "ux_toast_bus.h").write_text(ux_hdr, encoding="utf8", newline="\n")
        peer_hdr_p = _src_file("wave24_frontier_peer.h")
        (td / "wave24_frontier_peer.h").write_text(peer_hdr_p.read_text(encoding="utf8"), encoding="utf8", newline="\n")
        (td / "xpan_custom_crop.h").write_text(_src_file("xpan_custom_crop.h").read_text(encoding="utf8"), encoding="utf8", newline="\n")
        (td / "fsys_sd_common.h").write_text(_src_file("fsys_sd_common.h").read_text(encoding="utf8"), encoding="utf8", newline="\n")
        (td / "xpan_stills_block.c").write_text(src_txt, encoding="utf8", newline="\n")
        (td / "xpan_stills_pool.h").write_text(pool_txt, encoding="ascii", newline="\n")
        (td / "link.ld").write_text(
            "ENTRY(xpan_avail)\nSECTIONS {\n  . = 0;\n"
            "  .text : { KEEP(*(.text.0hdr)) KEEP(*(.text.1avail)) *(.text*) *(.rodata*) }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n}\n",
            encoding="ascii", newline="\n",
        )
        obj, elf, raw_bin = td / "blk.o", td / "blk.elf", td / "blk.bin"
        cflags = [
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-Oz", "-mcmodel=tiny",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fPIE", "-fno-plt",
            "-ffixed-x18", "-mgeneral-regs-only", "-fno-asynchronous-unwind-tables",
            "-ffunction-sections", "-fdata-sections", "-fmerge-all-constants", "-Wall", "-Wextra", "-Werror",
        ]
        run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "xpan_stills_block.c"), "-o", str(obj)])
        audit_obj_zero_abs_relocs(obj)
        gc_keep = [
            "-Wl,--gc-sections", 
            "-Wl,-u,xpan_avail", "-Wl,-u,xpan_get", "-Wl,-u,xpan_set", "-Wl,-u,xpan_commit",
            "-Wl,-u,xpan_cond", "-Wl,-u,xpan_hook_draw_fb",
            "-Wl,-u,hud_avail", "-Wl,-u,hud_get", "-Wl,-u,hud_set", "-Wl,-u,hud_commit", "-Wl,-u,hud_cond",
        ]
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
             f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none"] + gc_keep + [str(obj), "-o", str(elf)])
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
        rows_off = len(raw)
        for rb in block_rows:
            raw.extend(rb)

        assert syms["H"] == 0
        assert syms["xpan_avail"] == 0x40, f"xpan_avail must be at 0x40, got 0x{syms['xpan_avail']:x}"
        entry_offs = {
            "avail":      syms["xpan_avail"],
            "get":        syms["xpan_get"],
            "set":        syms["xpan_set"],
            "commit":     syms["xpan_commit"],
            "cond":       syms["xpan_cond"],
            "hook":       syms["xpan_hook_draw_fb"],
            "rows":       rows_off,
            "hud_avail":  syms["hud_avail"],
            "hud_get":    syms["hud_get"],
            "hud_set":    syms["hud_set"],
            "hud_commit": syms["hud_commit"],
            "hud_cond":   syms["hud_cond"],
        }
        struct.pack_into(
            "<8I", raw, 0x18,
            entry_offs["avail"], entry_offs["get"], entry_offs["set"],
            entry_offs["commit"], rows_off, len(STATES), entry_offs["cond"], entry_offs["hook"],
        )
        assert struct.unpack_from("<2I", raw, 0x38) == (0x424D5855, 0x0DA0), \
            f"UXMB header advertisement mismatch @ +0x38: {struct.unpack_from('<2I', raw, 0x38)}"

        # Strict Capstone PIC & ARMv8.0 Cortex-A53 ISA Audit
        md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
        total_insns = 0
        get_svcs = 0
        for fn_name, fva, fsz in funcs:
            insns = list(md.disasm(bytes(raw[fva : fva + fsz]), fva))
            assert sum(ins.size for ins in insns) == fsz, f"Disasm gap in {fn_name}"
            total_insns += len(insns)
            for ins in insns:
                mn = ins.mnemonic.lower()
                assert mn != "adrp", f"Forbidden ADRP in PIC block ({fn_name} @ 0x{ins.address:x})"
                for lse in FORBIDDEN_LSE_PREFIXES:
                    assert not mn.startswith(lse), f"Forbidden ARMv8.1 LSE '{mn}' in {fn_name} @ 0x{ins.address:x}"
                if fn_name in ("xpan_get", "hud_get") and mn == "svc":
                    get_svcs += 1
        assert get_svcs == 0, f"xpan_get/hud_get must have 0 svc instructions, found {get_svcs}"
        audit_pb_block_zero_internal_str_ptrs(bytes(raw), "xpan_stills_block.bin")
        audit_zero_nvram_bytes(bytes(raw), "xpan_stills_block.bin")
        topf = ", ".join(f"{n}:{s}" for n, _, s in sorted(funcs, key=lambda x: -x[2])[:8])
        print(f"  Top funcs: {topf}")
        print(f"  PIC block audited: {len(raw)} B ({len(funcs)} funcs, {total_insns} insns, "
              f"0 ADRP, 0 LSE, 0 svc in xpan_get/hud_get, 0 NVRAM, UXMB@+0x38 OK)")
        return bytes(raw), entry_offs


print("=== Step 3: Build & Capstone-Audit xpan_stills_c2_v1 (Levels 36/37/38) ===")
pb_s0, pb_ds, pb_ptrs, pb_trees, block_rows = build_xpan_stills_sites()
block_blob, entry_offs = compile_and_audit_pic_block(block_rows)


def build_and_deploy_xpan_stills():
    pb_max = max(64, ((max(len(pb_s0), len(pb_ds), len(pb_ptrs), len(pb_trees)) + 15) // 16) * 16)
    lines = [
        f"/* Generated by build_xpan_stills_v1.py (Wave 23A): {PB_DESIGN} (XPAN + UXMB v1 + 64-Glyph Font + Dynamic Focus Rack C0..C3 + Cinema HUD 0x05ab8790). */",
        f'#define PB_DESIGN "{PB_DESIGN}"',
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
        lines.append(f"    {{ 0x{tva:07x}, {key}, {old_v}, {new_v} }},")
    lines.append("};")
    lines.append("static const u8 pb_block[PB_BLOCK_BYTES] = {")
    for i in range(0, len(block_blob), 16):
        lines.append("    " + hx(block_blob[i : i + 16]) + ",")
    lines.append("};")
    h_txt = "\n".join(lines) + "\n"
    pb_h = OUT_PP / f"expected_pb_{PB_DESIGN}.h"
    pb_h.write_text(h_txt, encoding="utf8", newline="\n")

    doc = {
        "design": PB_DESIGN,
        "build": "a7c2_201",
        "wave": "31",
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "title": "XPAN Stills + Wave 31 Cinema HUD Engine (ARRI 3px REC Tally Frame, Zero-Distraction REC Toast Filter, Master Clean-View, AUDL/VITL/FIZC Peer Compositors)",
        "kind": "pb_block",
        "artifact": "appFw.so + cpapp-b.bin via DMM PCIe DMA, RAM only (0 NVRAM writes)",
        "companion_cp_design": CP_DESIGN,
        "generated_by": "build_xpan_stills_v1.py",
        "menu_leaf": {
            "placement": "MENU > Cinema Lab > Pano Crop",
            "leaf_va": f"0x{LEAF_VA:x}",
            "lid": f"0x{LEAF_LID:04x}",
            "didx": f"0x{LEAF_GRP:04x}",
            "sid": f"0x{LEAF_SID:04x}",
            "main_menu_screen": "0x02e1",
        },
        "cinema_hud_leaf": {
            "placement": "MENU > Cinema Lab > Cinema HUD",
            "leaf_va": f"0x{HUD_LEAF_VA:x}",
            "didx": "0x0281",
            "sid": f"0x{HUD_LEAF_SID:04x}",
            "rows": [{"mode": idx, "alias": al, "row_va": f"0x{rva:x}", "label": lbl} for idx, al, rva, lbl in HUD_STATES],
        },
        "uxmb_v1": {"hdr_magic_off": "0x38", "hdr_data_off": "0x3c", "data_off": "0x0da0", "bytes": 320},
        "rx_osd_hook": {
            "cave_va": f"0x{APPFW_CAVE_VA:x}",
            "cave_bytes": len(appfw_cave_bytes),
            "callsite_va": f"0x{APPFW_HOOK_CALL_VA:x}",
            "stock_callee": f"0x{APPFW_PLT_DRAW_FB:x}",
        },
        "modes": [
            {"mode": idx, "alias": alias, "row_va": f"0x{rva:x}", "label": lbl, "cp_word": f"0x{w:08x}"}
            for idx, alias, rva, lbl, w in STATES
        ],
        "entry_offsets": {k: f"0x{v:x}" for k, v in entry_offs.items()},
    }
    (TEST_DESIGNS / f"{PB_DESIGN}.json").write_text(json.dumps(doc, indent=2) + "\n", encoding="utf8", newline="\n")

    # Internal packed-site L37 header (keeps expected_pb_xpan_stills_c2_v1.h 100% standard
    # and pb_block 100% uncompressed verbatim inside libJit_c2_level37_xpan_stills_c2_v1.so!)
    assert all(fo == va - RW_DELTA for va, _, _, _, fo in pb_ds), "pb_ds foff != va - RW_DELTA"
    assert all(fo == va - RW_DELTA and entry_offs[role] <= 0xFFFF for va, fo, _, role in pb_ptrs), "pb_ptr pack bounds"
    assert all(0 <= ov <= 0xFFFF and 0 <= nv <= 0xFFFF for _, _, ov, nv in pb_trees), "pb_trees pack bounds"

    def _pack_sites(items):
        buf = bytearray()
        for va, k, ob, nb in items:
            assert 1 <= len(ob) <= 16
            buf += struct.pack("<IBB", va, len(ob), k) + ob
            if k == 1:
                assert len(nb) == len(ob)
                buf += nb
        return bytes(buf)

    s0_pk = _pack_sites(pb_s0)
    ds_pk = _pack_sites([(va, k, ob, nb) for va, k, ob, nb, _ in pb_ds])
    pk_lines = [
        f"/* Internal packed-site L37 header for {PB_DESIGN} (pb_block stays 100% uncompressed!). */",
        f'#define PB_DESIGN "{PB_DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_MAX {pb_max}",
        f"#define PB_RW_DELTA 0x{RW_DELTA:x}ULL",
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptrs)}",
        f"#define PB_N_TREE {len(pb_trees)}",
        f"#define PB_BLOCK_BYTES {len(block_blob)}UL",
        f"static const u8 pb_s0_pk[{len(s0_pk)}] = {{",
    ]
    for i in range(0, len(s0_pk), 16):
        pk_lines.append("    " + hx(s0_pk[i : i + 16]) + ",")
    pk_lines.append("};")
    pk_lines.append(f"static const u8 pb_ds_pk[{len(ds_pk)}] = {{")
    for i in range(0, len(ds_pk), 16):
        pk_lines.append("    " + hx(ds_pk[i : i + 16]) + ",")
    pk_lines.append("};")
    pk_lines.append("static const struct pb_ptr pb_ptr[PB_N_PTR] = {")
    for va, foff, old_t, role in pb_ptrs:
        pk_lines.append(f"    {{ 0x{va:07x}, 0x{old_t:07x}, 0x{entry_offs[role]:04x} }},")
    pk_lines.append("};")
    pk_lines.append("static const volatile struct pb_treev pb_trees[PB_N_TREE] = {")
    for tva, key, old_v, new_v in pb_trees:
        pk_lines.append(f"    {{ 0x{tva:07x}, {key}, {old_v}, {new_v} }},")
    pk_lines.append("};")
    pk_lines.append("static const u8 pb_block[PB_BLOCK_BYTES] = {")
    for i in range(0, len(block_blob), 16):
        pk_lines.append("    " + hx(block_blob[i : i + 16]) + ",")
    pk_lines.append("};")
    pk_h = OUT_DIR / f"expected_pb_{PB_DESIGN}_pk.h"
    pk_h.write_text("\n".join(pk_lines) + "\n", encoding="ascii", newline="\n")

    loader_c = _src_file("xpan_stills_loader.c")
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
    shas = {}
    for lv in (36, 37, 38):
        out_so = HELPER_C2 / f"libJit_c2_level{lv}_{PB_DESIGN}.so"
        extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else ([f'-DPB_PK_H="{pk_h.resolve().as_posix()}"'] if lv == 37 else [])
        run(cc_so_pb + [f"-DLEVEL={lv}", f'-DPB_H="{pb_h.resolve().as_posix()}"'] + extra +
            [str(loader_c), "-o", str(out_so)])
        data = out_so.read_bytes()
        audit_zero_nvram_bytes(data, out_so.name)
        assert len(data) <= 65520, f"{out_so.name} > 65520 B ({len(data)} B)!"
        headroom = 65520 - len(data)
        if lv == 37:
            assert block_blob in data, f"{out_so.name}: embedded pb_block bytes mismatch!"
            assert headroom >= 1500, f"L37 headroom too tight: {headroom} B < 1,500 B!"

        so_elf = Elf64(out_so)
        assert so_elf.soname() == "libJit.so", f"Wrong DT_SONAME on {out_so.name}: {so_elf.soname()!r}"
        for p_type, p_flags, p_off, p_va, _, p_fsz, _, _ in so_elf.loads:
            if p_flags & 1:
                insns = list(md.disasm(data[p_off : p_off + (p_fsz & ~3)], p_va))
                for idx_i, ins in enumerate(insns):
                    mn = ins.mnemonic.lower()
                    assert not FP_SIMD_REG_RE.search(ins.op_str.lower()), f"FP/SIMD in loader {out_so.name}: {mn} {ins.op_str} @ 0x{ins.address:x}"
                    for lse in FORBIDDEN_LSE_PREFIXES:
                        assert not mn.startswith(lse), f"LSE {mn} in {out_so.name} @ 0x{ins.address:x}"
                    if lv == 36 and mn == "svc":
                        win = " ".join(f"{x.mnemonic} {x.op_str}" for x in insns[max(0, idx_i - 6) : idx_i])
                        assert "#0x44" not in win and "#68" not in win, f"pwrite64 in Level 36 {out_so.name}: {win}"

        sha = hashlib.sha256(data).hexdigest()
        print(f"  BUILT STAGED {out_so.name}: {len(data):,} B (free {headroom:,} B), DT_SONAME=libJit.so, 0 FP/SIMD, SHA256={sha}")
        shas[(lv, PB_DESIGN)] = (sha, len(data))
    return shas


pb_shas = build_and_deploy_xpan_stills()


# =========================================================================
# 6. Cross-Module Collision Audit (0 writes outside STAGE_DIR!)
# =========================================================================
print("=== Step 4: Cross-Module Collision Audit ===")
our_appfw_writes = (
    [(off, off + len(ob)) for off, k, ob, _ in pb_s0 if k != 0] +
    [(va, va + len(ob)) for va, k, ob, _, _ in pb_ds if k != 0] +
    [(va, va + 8) for va, _, _, _ in pb_ptrs]
)
our_appfw_guards = (
    [(off, off + len(ob)) for off, k, ob, _ in pb_s0 if k == 0 and off != 0] +
    [(va, va + len(ob)) for va, k, ob, _, _ in pb_ds if k == 0]
)
our_tree_keys = {(tva, key) for tva, key, _, _ in pb_trees}

RETIRED_MP_PREFIXES = (
    "expected_mp_lcdcycle_c2_v1.h",
    "expected_mp_shutter_restore_",
    "expected_mp_shutter_state_",
    "expected_mp_shutter_dial_v",
)
def _is_retired_header(name: str) -> bool:
    if any(name.startswith(p) for p in RETIRED_MP_PREFIXES):
        return True
    m_sd = re.match(r"expected_mp_shutter_dial_c2_v(\d+)\.h$", name)
    return bool(m_sd and int(m_sd.group(1)) < 22)

peer_appfw_checked = 0
peer_headers = sorted(
    list(KIT_PP.glob("expected_pb_*.h"))
    + list(KIT_HELPER.glob("expected_mp_*.h"))
    + list(HELPER_PP.glob("expected_pb_*.h"))
    + list(HELPER.glob("expected_mp_*.h"))
    + list(UX_BUILD_DIR.rglob("expected_*.h"))
    + ([] if not (MOD_ROOT / "wave26_film_fx_live").is_dir() else list((MOD_ROOT / "wave26_film_fx_live").rglob("expected_*.h")))
    + ([] if not (MOD_ROOT / "wave31_pro_audio").is_dir() else list((MOD_ROOT / "wave31_pro_audio").rglob("expected_*.h")))
    + ([] if not (MOD_ROOT / "wave31_cinema_vitals").is_dir() else list((MOD_ROOT / "wave31_cinema_vitals").rglob("expected_*.h")))
    + ([] if not (MOD_ROOT / "wave31_cine_fiz").is_dir() else list((MOD_ROOT / "wave31_cine_fiz").rglob("expected_*.h")))
)
for hp in peer_headers:
    if hp.name in (f"expected_pb_{PB_DESIGN}.h",) or _is_retired_header(hp.name):
        continue
    txt = hp.read_text(encoding="utf8", errors="ignore")
    if '"appFw.so"' not in txt:
        continue
    peer_appfw_checked += 1
    for m in re.finditer(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,", txt):
        va, ln, k = int(m.group(1), 16), int(m.group(2)), int(m.group(3))
        if va == 0 and k == 0:
            continue
        for ova, oend in our_appfw_writes:
            assert max(va, ova) >= min(va + ln, oend), \
                f"APPFW WRITE COLLISION with {hp.name}: peer 0x{va:x}+{ln} (k={k}) vs our write 0x{ova:x}..0x{oend:x}"
        if k != 0:
            for gva, gend in our_appfw_guards:
                assert max(va, gva) >= min(va + ln, gend), \
                    f"APPFW GUARD COLLISION with {hp.name}: peer write 0x{va:x}+{ln} vs our guard 0x{gva:x}..0x{gend:x}"
    for m in re.finditer(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*0x[0-9a-fA-F]+\s*,\s*0x[0-9a-fA-F]+\s*,\s*0x[0-9a-fA-F]+\s*\}", txt):
        va = int(m.group(1), 16)
        for ova, oend in our_appfw_writes + our_appfw_guards:
            assert max(va, ova) >= min(va + 8, oend), f"APPFW PTR COLLISION with {hp.name} at 0x{va:x}"
    for m in re.finditer(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*\d+\s*,\s*\d+\s*\}", txt):
        tva, key = int(m.group(1), 16), int(m.group(2))
        assert (tva, key) not in our_tree_keys, f"RB-TREE KEY COLLISION with {hp.name}: (0x{tva:x}, {key})"

print(f"  Collision audit PASS: 0 overlaps across {peer_appfw_checked} peer appFw headers (incl. Cinema HUD 0x05ab8790)!")


# =========================================================================
# 7. Run c2_level_run.py --selftest Directly on Staged .so Artifacts
# =========================================================================
if _paths.skip_builder_selftest():
    print("  [SKIP] c2_level_run selftest deferred.")
    sys.exit(0)
print("=== Step 5: c2_level_run --selftest on Staged xpan_stills_c2_v1 ===")
import importlib.util
sys.path.insert(0, str(KIT_CT6))
spec = importlib.util.spec_from_file_location("c2_level_run", str(KIT_CT6 / "c2_level_run.py"))
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)
for (lv, des), (sha, _) in pb_shas.items():
    mod.PINS[(lv, des)] = sha
mod.install()
for (lv, des), (sha, _) in sorted(pb_shas.items()):
    so_bytes = (HELPER_C2 / f"libJit_c2_level{lv}_{des}.so").read_bytes()
    mod.R.LIB_SHA256 = sha
    done = mod.R.selftest(so_bytes)
    assert len(done) == 36
    print(f"  c2_level_run --selftest Level {lv} ({des}): {len(done)}/36 PASS!")

# =========================================================================
# 8. Layer-1 QEMU Smoke & Dual-Kit Deployment (--deploy default True)
# =========================================================================
_ap = argparse.ArgumentParser(add_help=False)
_ap.add_argument("--deploy", dest="deploy", action="store_true", default=True)
_ap.add_argument("--no-deploy", dest="deploy", action="store_false")
_args, _ = _ap.parse_known_args()

if not _paths.skip_qemu():
    bench_dir = MOD_ROOT / "qemu-bench"
    if (bench_dir / "layer1_qemu_harness.py").is_file():
        if str(bench_dir) not in sys.path:
            sys.path.insert(0, str(bench_dir))
        import layer1_qemu_harness as L1  # type: ignore
        rep = L1.run_layer1_smoke(
            apply_steps=[
                {"level": 16, "design": CP_DESIGN, "so_path": HELPER_C2 / f"libJit_c2_level16_{CP_DESIGN}.so"},
                {"level": 37, "design": PB_DESIGN, "so_path": HELPER_C2 / f"libJit_c2_level37_{PB_DESIGN}.so"},
            ],
            check36_steps=[
                {"level": 36, "design": PB_DESIGN, "so_path": HELPER_C2 / f"libJit_c2_level36_{PB_DESIGN}.so"},
            ],
            putback_steps=[
                {"level": 38, "design": PB_DESIGN, "so_path": HELPER_C2 / f"libJit_c2_level38_{PB_DESIGN}.so"},
                {"level": 17, "design": CP_DESIGN, "so_path": HELPER_C2 / f"libJit_c2_level17_{CP_DESIGN}.so"},
            ],
            extra_header_dirs=(OUT_PP, OUT_DIR / "helper"),
            test_reapply=True,
            run_menu_walker=True,
        )
        assert rep.get("all_ok") is True and rep.get("menu_walker", {}).get("ok") is True, (
            f"Layer-1 QEMU smoke failed: {json.dumps(rep, indent=2)[:2000]}"
        )
        print("  [LAYER-1 QEMU]    L37 Apply -> L36 Verify -> Menu Walker -> L38 Put-Back -> L36 Stock -> L37 Re-Apply: PASS!")

if _args.deploy:
    _kits = [MOD_ROOT / nm for nm in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1") if (MOD_ROOT / nm).is_dir()]
    def _mirror(src: Path, rels: list[str], tag: str):
        sha = hashlib.sha256(src.read_bytes()).hexdigest()
        cnt = 0
        for k in _kits:
            for r in rels:
                dst = k / r / src.name
                dst.parent.mkdir(parents=True, exist_ok=True)
                out = _paths.safe_copy2(src, dst)
                assert hashlib.sha256(out.read_bytes()).hexdigest() == sha, f"Parity mismatch: {out}"
                cnt += 1
        print(f"  [DEPLOY {tag}] {src.name} -> {cnt} target(s) across {len(_kits)} kit(s), SHA256={sha}")
    _mirror(OUT_PP / f"expected_pb_{PB_DESIGN}.h",
            ["windows/tools/camera_tests/CT6_memory_read_check/helper_pp",
             "windows/tools/camera_tests/CT6_memory_read_check/helper"], "HEADER")
    _mirror(TEST_DESIGNS / f"{PB_DESIGN}.json",
            ["windows/tools/modding/designs",
             "modding/designs",
             "windows/tools/camera_tests/CT6_memory_read_check/designs"], "DESIGN JSON")
    for lv in (36, 37, 38):
        _mirror(HELPER_C2 / f"libJit_c2_level{lv}_{PB_DESIGN}.so",
                ["windows/tools/camera_tests/CT6_memory_read_check/helper_c2"], f"L{lv} SO")

print("\n=== SHA-256 PINS (xpan_stills_c2_v1 Wave 54 Packed L37 + Surround View) ===")
for (lv, des), (sha, sz) in sorted(pb_shas.items()):
    print(f'    ({lv}, "{des}"): "{sha}",  # {sz:,} B (free {65520 - sz:,} B)')
