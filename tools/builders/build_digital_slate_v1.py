#!/usr/bin/env python3
"""
build_digital_slate_v1.py — Build, Host-Test, Capstone-Audit, Collision-Check & Stage
                            Wave 24 Frontier Cinema Feature #4:
                            Digital TC Slate + Hardware Speaker Sync Beep + On-Set JSON Sidecar
                            (`digital_slate_c2_v1`, Levels 36/37/38, 0 B appFw RX cave!)
                            for Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).

Strictly staged inside wave24_frontier_impl/digital_slate/out/ — ZERO writes outside!

Non-Overlapping Ver. 2.01 Resource Allocation:
  - Donor Leaf : 0x05AE6598 (didx=0x0A7, grp=166, sid=0x58A, en9=0, in_tab=0)
  - Native Rows: 8 iconless rows 603..610 @ 0x05A55990 (0 grp=417 donor rows, 0 RB-tree rebinds!)
  - RX Cave    : 0 B! (OffBitmap clapboard card rendered via peer hdr.e_hook @ +0x34 by xpan_stills_c2_v1!)
  - Hardware   : 1-call speaker sync beep appFw 0x034c7d98 (BEEP_ID_RECSTART = 5, 0 NVRAM!)
  - Sidecar    : Isolated /mnt/sd/PRIVATE/CINEMALAB/<CLIP>_SLATE.JSON (0 M4ROOT/DATABASE.BIN touches!)
  - Safety     : 100% RAM-Only, 0 NVRAM, 0 ADRP, 0 ARMv8.1 LSE, <= 65,520 B, DT_SONAME=libJit.so, 36/36 selftest!
"""

import sys as _sys_p
import os as _os_p
from pathlib import Path as _Path_p
_HERE = _Path_p(__file__).resolve().parent
_STAGE_PROBE = _HERE.parents[1]
_CANDIDATE_BUILDERS = [
    _HERE,
    _STAGE_PROBE.parents[1] / "sony-a7cii-feature-research" / "tools" / "builders",
]
if _os_p.environ.get("A7CII_MOD_ROOT"):
    _CANDIDATE_BUILDERS.append(_Path_p(_os_p.environ["A7CII_MOD_ROOT"]) / "sony-a7cii-feature-research" / "tools" / "builders")
for _p in _CANDIDATE_BUILDERS:
    if _p.is_dir() and str(_p) not in _sys_p.path:
        _sys_p.path.insert(0, str(_p))
import _paths  # noqa: E402
_paths.ensure_sys_paths()
_OUT_ROOT = _STAGE_PROBE if _STAGE_PROBE.name == "out" else _paths.work_dir("build_digital_slate_v1")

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

STAGE_DIR   = _OUT_ROOT
LOCAL_SRC   = _OUT_ROOT / "tools" / "src"
LOCAL_TST   = _OUT_ROOT / "tools" / "tests"
MOD_ROOT    = _paths.MOD_ROOT
OUT_DIR     = _OUT_ROOT
OUT_PP      = OUT_DIR / "helper_pp"
OUT_C2      = OUT_DIR / "helper_c2"
OUT_DESIGNS = OUT_DIR / "designs"

def _src_file(name: str) -> Path:
    for d in (LOCAL_SRC, LOCAL_TST):
        cand = d / name
        if cand.is_file():
            return cand
    return _paths.find_file(name)

UX_HDR      = _src_file("ux_toast_bus.h")
NATV_HDR    = _src_file("natv_card_bus.h")
W24_PEER_H  = _src_file("wave24_frontier_peer.h")

PY       = _paths.PY
DEV      = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P  = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"

HELPER    = _paths.UPSTREAM_DIR   / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP = _paths.UPSTREAM_DIR   / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_H     = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_PP    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"

DESIGN      = "digital_slate_c2_v1"
MAGIC       = 0x54414C53  # 'SLAT'
RW_DELTA    = 0x10000
ROW_BYTES   = 0xB8
LEAF_BYTES  = 0xC0
SO_SIZE_CAP = 65520

# Exclusive Ver. 2.01 en9==0 Donor Leaf & 8 Native Iconless Rows (0 RB-tree moves, 0 RX cave!)
LEAF_VA    = 0x05AE6598
LEAF_DIDX  = 0x00A7
LEAF_GRP   = 166
LEAF_SID   = 0x058A
ROWS_BASE  = 0x05A55990
ALIASES    = list(range(603, 611))  # 8 native rows 603..610
ROW_VAS    = {603 + i: ROWS_BASE + i * ROW_BYTES for i in range(8)}
ROW_LABELS = [
    "Off",
    "Show Slate Card",
    "Auto-Log On/Off",
    "Next Take",
    "Next Scene",
    "Next Roll",
    "Flag: KEEP/OK/NG",
    "SD Speed Bench",
]

# Verified Ver. 2.01 appFw.so & libObj.so VAs
APPFW_DLSYM            = 0x0165E810
APPFW_SCRMGR_PTR       = 0x075B1BB0
APPFW_SCRMGR_GETID     = 0x01E4BA34
APPFW_SCRMGR_TOPID     = 0x01E4BD4C
APPFW_BEEP_SYNC_FN     = 0x034C7D98  # Hardware speaker sync beep (BEEP_ID_RECSTART=5, 0 NVRAM!)
APPFW_CPW_INST         = 0x017937FC  # Verified Ver. 2.01 osd_transfer_sender::getInstance()
APPFW_CPW_HIDE         = 0x01793BB4  # Verified Ver. 2.01 osd_transfer_sender::hideCpWidget(mgr, 1/0)
APPFW_FSYS_GETDRV      = 0x0165D660  # Verified Ver. 2.01 libInfraFsys.so Fsys_GetDriveLetter
APPFW_FSYS_MKDIR       = 0x0165E080  # Verified Ver. 2.01 libInfraFsys.so Fsys_Mkdir
APPFW_FSYS_OPEN        = 0x0165E3F0  # Verified Ver. 2.01 libInfraFsys.so Fsys_Open
APPFW_FSYS_WRITE       = 0x0165DB20  # Verified Ver. 2.01 libInfraFsys.so Fsys_Write
APPFW_FSYS_CLOSE       = 0x0165FA20  # Verified Ver. 2.01 libInfraFsys.so Fsys_Close
APPFW_FSYS_REMOVE      = 0x0165DA00  # Verified Ver. 2.01 libInfraFsys.so Fsys_Remove
APPFW_GETTER_REC_STAT  = 0x0285C1E0
APPFW_REC_STATUS_OFF   = 0x07E54C38
APPFW_GETTER_SMPTE_TC  = 0x0288E5F8
APPFW_SMPTE_TC_OFF     = 0x07EEC278
APPFW_GETTER_REC_TIME  = 0x028912A0
APPFW_REC_TIME_OFF     = 0x07EF5718
APPFW_GETTER_CLIP_NAME = 0x02895D98
APPFW_CLIP_NAME_OFF    = 0x07F02768
APPFW_GETTER_SHUT      = 0x028636AC
APPFW_SHUT_OFF         = 0x07E685F0
APPFW_GETTER_ISO       = 0x02868ECC  # Verified Ver. 2.01 PRM_setting_iso_sensitivity (0x063B)
APPFW_ISO_OFF          = 0x07E6FE08
APPFW_GETTER_FOCAL     = 0x028805A8
APPFW_FOCAL_OFF        = 0x07EAF728
APPFW_GETTER_APERT     = 0x0286432C
APPFW_APERT_OFF        = 0x07E69DB8
APPFW_GETTER_WB_K      = 0x02868F6C
APPFW_WB_K_OFF         = 0x07E6FEF0
APPFW_GETTER_WB_LIVE   = 0x02895000
APPFW_WB_LIVE_OFF      = 0x07EFD5B8
APPFW_GETTER_PP        = 0x02864174
APPFW_PP_OFF           = 0x07E698D8
APPFW_GETTER_LOG       = 0x0286725C
APPFW_LOG_OFF          = 0x07E6E478
APPFW_GETTER_APSC      = 0x02867874
APPFW_APSC_OFF         = 0x07E6E9A8
APPFW_GETTER_TEMP          = 0x0287AE30
APPFW_TEMP_OFF             = 0x07E82E90
APPFW_GETTER_BOARD_TEMP    = 0x0287AE58
APPFW_BOARD_TEMP_OFF       = 0x07E82EB0
APPFW_GETTER_HOURS_M       = 0x028781B0
APPFW_HOURS_M_OFF          = 0x07E80880
APPFW_GETTER_IMU_INV       = 0x02861BFC  # Ver. 2.01 PRM 0x02D1 -> 0x07E66A50 (0 = valid)
APPFW_IMU_INV_OFF          = 0x07E66A50
APPFW_GETTER_ROLL          = 0x0287A598  # Ver. 2.01 PRM 0x0F92 -> 0x07E82758 ([0..359] deg)
APPFW_ROLL_OFF             = 0x07E82758
APPFW_GETTER_PITCH         = 0x0287A5C0  # Ver. 2.01 PRM 0x0F93 -> 0x07E82778 (signed deg)
APPFW_PITCH_OFF            = 0x07E82778
APPFW_MOV_FMT_FN           = 0x0286608C
APPFW_MOV_FMT_OFF          = 0x07E6CBD8
APPFW_MOV_FMT_BAK_OFF      = 0x07E6CBE0
APPFW_FPS_FMT5_FN          = 0x028660DC
APPFW_FPS_FMT5_OFF         = 0x07E6CC28
APPFW_GETTER_MEDIA_SLOTS   = 0x0285EF78
APPFW_MEDIA_SLOTS_OFF      = 0x07E5D0F8
APPFW_GETTER_SYSMODE       = 0x0285F040
APPFW_SYSMODE_OFF          = 0x07E5D428

LIBOBJ_INST            = 0x00174F78
LIBOBJ_MKTEXT          = 0x0012459C
LIBOBJ_IMPL            = 0x002EC9B8

FORBIDDEN_NVRAM_U32 = (
    0x036830A8, 0x01C032CC, 0x02CF195C, 0x02CF01FC,
    0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x0250BB00,
)
FORBIDDEN_NVRAM_TOKS = (
    "036830a8", "36830a8", "01c032cc", "1c032cc", "02cf195c", "02cf01fc",
    "0165eb40", "035aa8c0", "01c2732c", "0250bb00",
    "backup_write", "nvram_save", "bk_write", "bk_sync", "license_type_",
    "database.bin",
)
FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_SIMD_REG_RE = re.compile(r"\b(?:[bhsdqv](?:[0-9]|[12][0-9]|3[01])|fpcr|fpsr)\b")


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
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str:    return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b.ljust(16, b"\x00"))
def fmt_u32(ws) -> str:     return ", ".join(f"0x{w:08x}u" for w in ws)


def audit_zero_nvram_text(txt: str, label: str):
    no_blk = re.sub(r"/\*.*?\*/", "", txt, flags=re.S)
    no_cmt = re.sub(r"//[^\n]*", "", no_blk)
    low = no_cmt.lower()
    for tok in FORBIDDEN_NVRAM_TOKS:
        assert tok not in low, f"FORBIDDEN token {tok!r} in {label}!"


def build_pool_header(pool_h: Path):
    g_inst      = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext    = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_scrmgr    = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_GETID, 32))
    g_scrmgr_tp = struct.unpack("<8I", appfw.at(APPFW_SCRMGR_TOPID, 32))
    g_beep_sync = struct.unpack("<8I", appfw.at(APPFW_BEEP_SYNC_FN, 32))
    assert g_beep_sync == (0xA9BE7BFD, 0x910003FD, 0xA90153F3, 0xAA0003F3,
                           0xAA0103F4, 0x52800000, 0x52801361, 0x9406ED5C), (
        f"Unexpected BEEP_SYNC prologue @ 0x{APPFW_BEEP_SYNC_FN:x}: {[hex(w) for w in g_beep_sync]}"
    )
    g_cpw_inst = struct.unpack("<4I", appfw.at(APPFW_CPW_INST, 16))
    g_cpw_hide = struct.unpack("<4I", appfw.at(APPFW_CPW_HIDE, 16))
    assert g_cpw_inst == (0xA9BD7BFD, 0x910003FD, 0xA90153F3, 0xB0023E93), f"Bad CPW_INST: {[hex(w) for w in g_cpw_inst]}"
    assert g_cpw_hide == (0xA9BE7BFD, 0x910003FD, 0xF9000BF3, 0xAA0003F3), f"Bad CPW_HIDE: {[hex(w) for w in g_cpw_hide]}"
    g_fsys_getdrv = struct.unpack("<4I", appfw.at(APPFW_FSYS_GETDRV, 16))
    g_fsys_mkdir  = struct.unpack("<4I", appfw.at(APPFW_FSYS_MKDIR, 16))
    g_fsys_open   = struct.unpack("<4I", appfw.at(APPFW_FSYS_OPEN, 16))
    g_fsys_write  = struct.unpack("<4I", appfw.at(APPFW_FSYS_WRITE, 16))
    g_fsys_close  = struct.unpack("<4I", appfw.at(APPFW_FSYS_CLOSE, 16))
    g_fsys_remove = struct.unpack("<4I", appfw.at(APPFW_FSYS_REMOVE, 16))
    for _fnm, _fw in (("FSYS_GETDRV", g_fsys_getdrv), ("FSYS_MKDIR", g_fsys_mkdir), ("FSYS_OPEN", g_fsys_open),
                      ("FSYS_WRITE", g_fsys_write), ("FSYS_CLOSE", g_fsys_close), ("FSYS_REMOVE", g_fsys_remove)):
        assert _fw[3] == 0xD61F0220, f"PLT {_fnm} word[3] != BR x17: 0x{_fw[3]:08x}" 

    getters = {
        "G_REC_STAT":      APPFW_GETTER_REC_STAT,
        "G_SMPTE_TC":      APPFW_GETTER_SMPTE_TC,
        "G_REC_TIME":      APPFW_GETTER_REC_TIME,
        "G_CLIP_NAME":     APPFW_GETTER_CLIP_NAME,
        "G_SHUT":          APPFW_GETTER_SHUT,
        "G_ISO":           APPFW_GETTER_ISO,
        "G_FOCAL":         APPFW_GETTER_FOCAL,
        "G_APERT":         APPFW_GETTER_APERT,
        "G_WB_K":          APPFW_GETTER_WB_K,
        "G_WB_LIVE":       APPFW_GETTER_WB_LIVE,
        "G_PP":            APPFW_GETTER_PP,
        "G_LOG":           APPFW_GETTER_LOG,
        "G_APSC":          APPFW_GETTER_APSC,
        "G_TEMP":          APPFW_GETTER_TEMP,
        "G_BOARD_TEMP":    APPFW_GETTER_BOARD_TEMP,
        "G_HOURS_M":       APPFW_GETTER_HOURS_M,
        "G_IMU_INV":       APPFW_GETTER_IMU_INV,
        "G_PITCH":         APPFW_GETTER_PITCH,
        "G_ROLL":          APPFW_GETTER_ROLL,
        "G_MOV_FMT":       APPFW_MOV_FMT_FN,
        "G_FPS_FMT5":      APPFW_FPS_FMT5_FN,
        "G_MEDIA_SLOTS":   APPFW_GETTER_MEDIA_SLOTS,
        "G_SYSMODE":       APPFW_GETTER_SYSMODE,
    }
    g_words = {nm: struct.unpack("<5I", appfw.at(va, 20)) for nm, va in getters.items()}
    for nm, ws in g_words.items():
        assert ws[4] == 0xD65F03C0, f"Getter {nm} does not end with RET: {[hex(w) for w in ws]}"
    # Disassembly-decode build-time proof for Ver. 2.01 IMU_INV/ROLL/PITCH!
    for _gnm, _gva, _goff in (
        ("IMU_INV", APPFW_GETTER_IMU_INV, APPFW_IMU_INV_OFF),
        ("ROLL",    APPFW_GETTER_ROLL,    APPFW_ROLL_OFF),
        ("PITCH",   APPFW_GETTER_PITCH,   APPFW_PITCH_OFF),
    ):
        _w0, _w1, _w2, _w3 = struct.unpack("<4I", appfw.at(_gva, 16))
        assert (_w0 & 0x9F000000) == 0x90000000
        _imm = (((_w0 >> 5) & 0x7FFFF) << 2) | ((_w0 >> 29) & 0x3)
        if _imm & (1 << 20): _imm -= (1 << 21)
        _addr = (_gva & ~0xFFF) + (_imm << 12)
        for _wi in (_w1, _w2, _w3):
            assert (_wi & 0xFF800000) == 0x91000000
            _addr += ((_wi >> 10) & 0xFFF) << (12 if ((_wi >> 22) & 1) else 0)
        assert _addr == _goff, f"{_gnm} decoded 0x{_addr:x} != 0x{_goff:x}"

    # Verify master table & ENTER-commit mapping for didx=0x0A7 / grp=166
    found_master = False
    for off in range(0x51C1858, 0x51C7168, 16):
        didx, ptr = struct.unpack_from("<QQ", appfw.at(off, 16))
        if didx == LEAF_DIDX:
            assert ptr == LEAF_VA and appfw.relative[off + 8] == LEAF_VA
            found_master = True
            break
    assert found_master, f"Missing didx 0x{LEAF_DIDX:x} in master table 0x51c1858!"
    ec_map = {}
    for k in range(1425):
        gid, did = struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)
        ec_map[gid] = did
    assert ec_map.get(LEAF_GRP) == LEAF_DIDX, f"ENTER-commit[{LEAF_GRP}] != 0x{LEAF_DIDX:x}"

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), "Digital Slate"),
    ]
    for a, txt in zip(ALIASES, ROW_LABELS):
        rva = ROW_VAS[a]
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))
    for va_a, va_b, ea, eb, txt in labels:
        assert len(txt) < 24 and txt.isascii() and (ea >> 24) == 2 and (eb >> 24) == 2, f"Bad label {txt!r}"

    lines = [
        f"/* Auto-generated by build_digital_slate_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define SLATE_NLABELS          {len(labels)}u",
        f"#define APPFW_DLSYM            0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_SCRMGR_PTR       0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID     0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID     0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_BEEP_SYNC_FN     0x{APPFW_BEEP_SYNC_FN:x}UL",
        f"#define APPFW_CPW_INST         0x{APPFW_CPW_INST:x}UL",
        f"#define APPFW_CPW_HIDE         0x{APPFW_CPW_HIDE:x}UL",
        f"#define APPFW_FSYS_GETDRV      0x{APPFW_FSYS_GETDRV:x}UL",
        f"#define APPFW_FSYS_MKDIR       0x{APPFW_FSYS_MKDIR:x}UL",
        f"#define APPFW_FSYS_OPEN        0x{APPFW_FSYS_OPEN:x}UL",
        f"#define APPFW_FSYS_WRITE       0x{APPFW_FSYS_WRITE:x}UL",
        f"#define APPFW_FSYS_CLOSE       0x{APPFW_FSYS_CLOSE:x}UL",
        f"#define APPFW_FSYS_REMOVE      0x{APPFW_FSYS_REMOVE:x}UL",
        f"#define APPFW_GETTER_REC_STAT  0x{APPFW_GETTER_REC_STAT:x}UL",
        f"#define APPFW_REC_STATUS_OFF   0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define APPFW_GETTER_SMPTE_TC  0x{APPFW_GETTER_SMPTE_TC:x}UL",
        f"#define APPFW_SMPTE_TC_OFF     0x{APPFW_SMPTE_TC_OFF:x}UL",
        f"#define APPFW_GETTER_REC_TIME  0x{APPFW_GETTER_REC_TIME:x}UL",
        f"#define APPFW_REC_TIME_OFF     0x{APPFW_REC_TIME_OFF:x}UL",
        f"#define APPFW_GETTER_CLIP_NAME 0x{APPFW_GETTER_CLIP_NAME:x}UL",
        f"#define APPFW_CLIP_NAME_OFF    0x{APPFW_CLIP_NAME_OFF:x}UL",
        f"#define APPFW_GETTER_SHUT      0x{APPFW_GETTER_SHUT:x}UL",
        f"#define APPFW_SHUT_OFF         0x{APPFW_SHUT_OFF:x}UL",
        f"#define APPFW_GETTER_ISO       0x{APPFW_GETTER_ISO:x}UL",
        f"#define APPFW_ISO_OFF          0x{APPFW_ISO_OFF:x}UL",
        f"#define APPFW_GETTER_FOCAL     0x{APPFW_GETTER_FOCAL:x}UL",
        f"#define APPFW_FOCAL_OFF        0x{APPFW_FOCAL_OFF:x}UL",
        f"#define APPFW_GETTER_APERT     0x{APPFW_GETTER_APERT:x}UL",
        f"#define APPFW_APERT_OFF        0x{APPFW_APERT_OFF:x}UL",
        f"#define APPFW_GETTER_WB_K      0x{APPFW_GETTER_WB_K:x}UL",
        f"#define APPFW_WB_K_OFF         0x{APPFW_WB_K_OFF:x}UL",
        f"#define APPFW_GETTER_WB_LIVE   0x{APPFW_GETTER_WB_LIVE:x}UL",
        f"#define APPFW_WB_LIVE_OFF      0x{APPFW_WB_LIVE_OFF:x}UL",
        f"#define APPFW_GETTER_PP        0x{APPFW_GETTER_PP:x}UL",
        f"#define APPFW_PP_OFF           0x{APPFW_PP_OFF:x}UL",
        f"#define APPFW_GETTER_LOG       0x{APPFW_GETTER_LOG:x}UL",
        f"#define APPFW_LOG_OFF          0x{APPFW_LOG_OFF:x}UL",
        f"#define APPFW_GETTER_APSC      0x{APPFW_GETTER_APSC:x}UL",
        f"#define APPFW_APSC_OFF         0x{APPFW_APSC_OFF:x}UL",
        f"#define APPFW_GETTER_TEMP          0x{APPFW_GETTER_TEMP:x}UL",
        f"#define APPFW_TEMP_OFF             0x{APPFW_TEMP_OFF:x}UL",
        f"#define APPFW_GETTER_BOARD_TEMP    0x{APPFW_GETTER_BOARD_TEMP:x}UL",
        f"#define APPFW_BOARD_TEMP_OFF       0x{APPFW_BOARD_TEMP_OFF:x}UL",
        f"#define APPFW_GETTER_HOURS_M       0x{APPFW_GETTER_HOURS_M:x}UL",
        f"#define APPFW_HOURS_M_OFF          0x{APPFW_HOURS_M_OFF:x}UL",
        f"#define APPFW_GETTER_IMU_INV       0x{APPFW_GETTER_IMU_INV:x}UL",
        f"#define APPFW_IMU_INV_OFF          0x{APPFW_IMU_INV_OFF:x}UL",
        f"#define APPFW_GETTER_PITCH         0x{APPFW_GETTER_PITCH:x}UL",
        f"#define APPFW_PITCH_OFF            0x{APPFW_PITCH_OFF:x}UL",
        f"#define APPFW_GETTER_ROLL          0x{APPFW_GETTER_ROLL:x}UL",
        f"#define APPFW_ROLL_OFF             0x{APPFW_ROLL_OFF:x}UL",
        f"#define APPFW_MOV_FMT_FN           0x{APPFW_MOV_FMT_FN:x}UL",
        f"#define APPFW_MOV_FMT_OFF          0x{APPFW_MOV_FMT_OFF:x}UL",
        f"#define APPFW_MOV_FMT_BAK_OFF      0x{APPFW_MOV_FMT_BAK_OFF:x}UL",
        f"#define APPFW_FPS_FMT5_FN          0x{APPFW_FPS_FMT5_FN:x}UL",
        f"#define APPFW_FPS_FMT5_OFF         0x{APPFW_FPS_FMT5_OFF:x}UL",
        f"#define APPFW_GETTER_MEDIA_SLOTS   0x{APPFW_GETTER_MEDIA_SLOTS:x}UL",
        f"#define APPFW_MEDIA_SLOTS_OFF      0x{APPFW_MEDIA_SLOTS_OFF:x}UL",
        f"#define APPFW_GETTER_SYSMODE       0x{APPFW_GETTER_SYSMODE:x}UL",
        f"#define APPFW_SYSMODE_OFF          0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define LIBOBJ_INST            0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT          0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL            0x{LIBOBJ_IMPL:x}UL",
        f"static const u32 SLATE_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_INST[7]      = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]    = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SCRMGR[8]    = {{ {fmt_u32(g_scrmgr)} }};",
        f"static const u32 G_SCRMGR_TOP[8]= {{ {fmt_u32(g_scrmgr_tp)} }};",
        f"static const u32 G_BEEP_SYNC[8] = {{ {fmt_u32(g_beep_sync)} }};",
        f"static const u32 G_CPW_INST[4]  = {{ {fmt_u32(g_cpw_inst)} }};",
        f"static const u32 G_CPW_HIDE[4]  = {{ {fmt_u32(g_cpw_hide)} }};",
        f"static const u32 G_FSYS_GETDRV[4]= {{ {fmt_u32(g_fsys_getdrv)} }};",
        f"static const u32 G_FSYS_MKDIR[4] = {{ {fmt_u32(g_fsys_mkdir)} }};",
        f"static const u32 G_FSYS_OPEN[4]  = {{ {fmt_u32(g_fsys_open)} }};",
        f"static const u32 G_FSYS_WRITE[4] = {{ {fmt_u32(g_fsys_write)} }};",
        f"static const u32 G_FSYS_CLOSE[4] = {{ {fmt_u32(g_fsys_close)} }};",
        f"static const u32 G_FSYS_REMOVE[4]= {{ {fmt_u32(g_fsys_remove)} }};",
    ]
    for nm, ws in g_words.items():
        lines.append(f"static const u32 {nm}[5] = {{ {fmt_u32(ws)} }};")
    lines.append(f"static const struct slate_label_slot SLATE_LABELS[{len(labels)}] = {{")
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_sites(labels):
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x54) == 8 and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x00\x01"
    assert appfw.u64(LEAF_VA + 0x88) == 0 and (LEAF_VA + 0x88) not in appfw.relocated
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE

    guards_d = [
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 16), b"", LEAF_VA + 0x60 - RW_DELTA),
    ]
    row_sites = []
    for i, a in enumerate(ALIASES):
        rva = ROW_VAS[a]
        assert appfw.in_relro(rva, ROW_BYTES)
        assert appfw.u32(rva) == a and appfw.u32(rva + 4) == a
        assert appfw.at(rva + 0x1C, 2) == b"\x00\x01"
        assert appfw.u16(rva + 0x32) == 0
        assert appfw.u32(rva + 0x48) == 0xFFFFFFFF and appfw.u32(rva + 0x4C) == 0xFFFFFFFF
        assert appfw.u32(rva + 0x60) == i and appfw.u32(rva + 0x64) == LEAF_SID
        guards_d.append((rva, 0, appfw.at(rva, 8), b"", rva - RW_DELTA))
        row_sites.append((rva + 0x1C, 1, b"\x00\x01", b"\x01\x01", rva + 0x1C - RW_DELTA))
        row_sites.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))

    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    leaf_sites = [
        (LEAF_VA + 0x24, 1, appfw.at(LEAF_VA + 0x24, 4), struct.pack("<I", 0x000000D4), LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x28, 1, b"\x00\x01",                 b"\x01\x01",                   LEAF_VA + 0x28 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, b"\x00\x00",                 struct.pack("<H", 1),          LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites:
        assert appfw.at(va, len(ob)) == ob and ob != nb
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    # ZERO seg0 writes! Only read-only ELF header + BEEP_SYNC prologue guards (0 B RX cave!)
    pb_s0 = [
        (0x00000000,         0, appfw.buf[:16], b""),
        (APPFW_BEEP_SYNC_FN, 0, appfw.at(APPFW_BEEP_SYNC_FN, 16), b""),
    ]

    # 21 Pointer slots in PT_GNU_RELRO:
    #   5 Leaf pointers (cond, get, set, commit [stock NULL], avail) + 16 Row pointers (8 x cond + avail)
    ptr_specs = [
        (LEAF_VA + 0x70, "cond",   True),
        (LEAF_VA + 0x78, "get",    True),
        (LEAF_VA + 0x80, "set",    True),
        (LEAF_VA + 0x88, "commit", False),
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
            assert appfw.u64(va) == 0 and va not in appfw.relocated
            old_t = 0
        ptrs.append((va, va - RW_DELTA, old_t, role))

    # Self-overlap check
    ds_spans = sorted((a, len(ob)) for a, _, ob, _, _ in pb_ds)
    for (a, la), (b, _) in zip(ds_spans, ds_spans[1:]):
        assert a + la <= b, f"pb_ds self-overlap: 0x{a:x}+{la} vs 0x{b:x}"

    return pb_s0, pb_ds, ptrs


def audit_obj_zero_abs_relocs(obj_path: Path):
    """Build-time ZERO R_AARCH64_ABS64 / R_AARCH64_RELATIVE / .data.rel.ro* gate on compiled .o."""
    FORBIDDEN_RELOC_NAMES = {
        257: "R_AARCH64_ABS64",
        258: "R_AARCH64_ABS32",
        259: "R_AARCH64_ABS16",
        275: "R_AARCH64_ADR_PREL_PG_HI21",
        311: "R_AARCH64_ADR_GOT_PAGE",
        312: "R_AARCH64_LD64_GOT_LO12_NC",
        1025: "R_AARCH64_GLOB_DAT",
        1026: "R_AARCH64_JUMP_SLOT",
        1027: "R_AARCH64_RELATIVE",
    }
    ALLOWED_PIC_RELOCS = {260, 261, 262, 273, 274, 279, 280, 282, 283}
    ob = obj_path.read_bytes()
    assert ob[:4] == b"\x7fELF" and ob[4] == 2 and ob[5] == 1, f"{obj_path.name}: not ELF64 LE"
    e_shoff, = struct.unpack_from("<Q", ob, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", ob, 0x3A)
    shstr_off, = struct.unpack_from("<Q", ob, e_shoff + e_shstr * e_shent + 24)
    sec_names, shdrs = [], []
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, _, sh_off, sh_sz, sh_link, sh_info = struct.unpack_from("<IIQQQQII", ob, sh)
        nm = ob[shstr_off + sh_name : ob.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        sec_names.append(nm)
        shdrs.append((nm, sh_type, sh_off, sh_sz, sh_link, sh_info))
    reloc_counts = {}
    bad_relocs = []
    for nm, sh_type, sh_off, sh_sz, _, sh_info in shdrs:
        if nm.startswith((".data.rel.ro", ".got", ".data.", ".bss.")) or nm in (".data", ".bss"):
            assert sh_sz == 0, f"FORBIDDEN non-empty section {nm} ({sh_sz} B) in {obj_path.name}"
        if sh_type in (4, 9):  # SHT_RELA / SHT_REL
            step = 24 if sh_type == 4 else 16
            tgt_nm = sec_names[sh_info] if sh_info < len(sec_names) else "?"
            for off in range(sh_off, sh_off + sh_sz, step):
                r_off, r_info = struct.unpack_from("<QQ", ob, off)
                r_type = r_info & 0xFFFFFFFF
                reloc_counts[r_type] = reloc_counts.get(r_type, 0) + 1
                if r_type in FORBIDDEN_RELOC_NAMES or r_type not in ALLOWED_PIC_RELOCS:
                    rname = FORBIDDEN_RELOC_NAMES.get(r_type, f"r_type_{r_type}")
                    bad_relocs.append((nm, tgt_nm, hex(r_off), rname))
    assert not bad_relocs, f"FORBIDDEN PIC relocations in {obj_path.name}: {bad_relocs[:12]}"
    print(f"  Zero-reloc .o audit PASSED ({obj_path.name}): 0 ABS64/ABS32/ABS16/RELATIVE, 0 .data.rel.ro* (PC-rel types={dict(sorted(reloc_counts.items()))})")


def compile_and_audit_pic(td: Path, pool_h: Path):
    src_core = _src_file("digital_slate_core.h").read_text(encoding="utf-8")
    src_blk  = _src_file("digital_slate_block.c").read_text(encoding="utf-8")
    src_ux   = UX_HDR.read_text(encoding="utf-8")
    src_natv = NATV_HDR.read_text(encoding="utf-8")
    src_peer = W24_PEER_H.read_text(encoding="utf-8")
    audit_zero_nvram_text(src_core, "digital_slate_core.h")
    audit_zero_nvram_text(src_blk,  "digital_slate_block.c")
    audit_zero_nvram_text(src_ux,   "ux_toast_bus.h")
    audit_zero_nvram_text(src_natv, "natv_card_bus.h")

    (td / "digital_slate_core.h").write_text(src_core, encoding="utf-8", newline="\n")
    (td / "digital_slate_block.c").write_text(src_blk, encoding="utf-8", newline="\n")
    (td / "ux_toast_bus.h").write_text(src_ux, encoding="utf-8", newline="\n")
    (td / "natv_card_bus.h").write_text(src_natv, encoding="utf-8", newline="\n")
    (td / "wave24_frontier_peer.h").write_text(src_peer, encoding="utf-8", newline="\n")
    (td / "fsys_sd_common.h").write_text(_src_file("fsys_sd_common.h").read_text(encoding="utf-8"), encoding="utf-8", newline="\n")
    (td / "digital_slate_pool.h").write_text(pool_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")

    # Step A: Host C unit test + real JSON schema verification via Python json.loads!
    (td / "test_digital_slate_v1.c").write_text(
        _src_file("test_digital_slate_v1.c").read_text(encoding="utf-8"),
        encoding="utf-8", newline="\n",
    )
    host_exe = _paths.host_exe(td / "test_digital_slate_v1.exe")
    json_dir = td / "slate_json_out"
    json_dir.mkdir(exist_ok=True)
    run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
         "-I", str(td), str(td / "test_digital_slate_v1.c"), "-o", str(host_exe)])
    out = run([str(host_exe), str(json_dir)])
    print(" ", out.strip())
    assert "ALL " in out and "HOST ASSERTIONS PASSED" in out
    written_jsons = list(json_dir.glob("*_SLATE.JSON"))
    assert len(written_jsons) >= 2, f"Expected >=2 JSON sidecars on disk, got {written_jsons}"
    for jp in written_jsons:
        parsed = json.loads(jp.read_text(encoding="utf-8"))
        assert parsed["schema"] == "a7cii.slate.v1" and parsed["camera"] == "ILCE-7CM2"
        assert parsed["firmware"] == "2.01" and len(parsed["tc"]) == 11
        for k in ("cmos_c", "board_c", "hours_m", "pitch_x10", "roll_x10"):
            assert k in parsed, f"Missing Wave 25 telemetry key {k!r} in {jp.name}"
    assert not (json_dir / "BENCH.TMP").exists(), "BENCH.TMP MUST be unlinked immediately (0 B left on SD!)"
    assert not (json_dir / "CLIP_FLAGS.TMP").exists(), "CLIP_FLAGS.TMP MUST be atomically renamed (0 .TMP leftover!)"
    flags_csv = json_dir / "CLIP_FLAGS.CSV"
    assert flags_csv.is_file(), "Expected CLIP_FLAGS.CSV written by test_digital_slate_v1!"
    import csv as _csv
    with flags_csv.open("r", encoding="utf-8", newline="") as _cf:
        _rdr = _csv.DictReader(_cf)
        assert _rdr.fieldnames == ["clip_name", "rating", "smpte_tc", "scene", "take", "utc_epoch"], (
            f"Bad CLIP_FLAGS.CSV header: {_rdr.fieldnames}"
        )
        _rows = list(_rdr)
    assert len(_rows) >= 4, f"Expected >=4 CLIP_FLAGS.CSV rows, got {len(_rows)}"
    for _r in _rows:
        assert _r["rating"] in ("KEEP", "OK", "NG"), f"Invalid rating: {_r}"
        assert len(_r["smpte_tc"]) == 11, f"Invalid TC: {_r}"
        assert int(_r["take"]) >= 1 and int(_r["utc_epoch"]) >= 1700000000, f"Invalid take/epoch: {_r}"
    print(f"  Verified {len(written_jsons)} JSON sidecars + {len(_rows)} CLIP_FLAGS.CSV rows parse cleanly & 0 .TMP leftovers!")

    # Step A1b: WSL2 Ubuntu GCC (-O2 -Wall -Wextra -Werror) parity verification
    if not _paths.skip_qemu():
        bench_dir = MOD_ROOT / "qemu-bench"
        if str(bench_dir) not in sys.path:
            sys.path.insert(0, str(bench_dir))
        import layer1_qemu_harness as L1  # type: ignore
        gcc_json_dir = td / "slate_json_out_gcc"
        gcc_json_dir.mkdir(exist_ok=True)
        w_td = L1.win_to_wsl_path(td)
        w_out = L1.win_to_wsl_path(gcc_json_dir)
        g_out = run([
            "wsl", "-d", "Ubuntu", "--", "bash", "-c",
            f"gcc -O2 -Wall -Wextra -Werror -std=gnu11 -I'{w_td}' '{w_td}/test_digital_slate_v1.c' -o /tmp/test_slate_gcc && /tmp/test_slate_gcc '{w_out}' && rm -f /tmp/test_slate_gcc"
        ])
        print("  [UBUNTU GCC]", g_out.strip())
        assert "ALL " in g_out and "HOST ASSERTIONS PASSED" in g_out

    # Step A2: WSL2 QEMU AArch64 Cortex-A53 static unit test verification
    if not _paths.skip_qemu():
        bench_dir = MOD_ROOT / "qemu-bench"
        if str(bench_dir) not in sys.path:
            sys.path.insert(0, str(bench_dir))
        import layer1_qemu_harness as L1  # type: ignore
        qemu_bin, _ = L1.ensure_guest_binaries(PY)
        a64_bin = td / "test_digital_slate_v1_a64"
        q_json_dir = td / "slate_json_out_a64"
        q_json_dir.mkdir(exist_ok=True)
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
             "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_digital_slate_v1.c"), "-o", str(a64_bin)])
        q_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin),
                     L1.win_to_wsl_path(a64_bin), L1.win_to_wsl_path(q_json_dir)])
        print("  [QEMU AARCH64]", q_out.strip())
        assert "ALL " in q_out and "HOST ASSERTIONS PASSED" in q_out

    # Step B: Compile AArch64 Cortex-A53 freestanding PIC block (0 ADRP, 0 LSE, 0 .data/.bss/.got/.rela)
    (td / "link.ld").write_text(
        "ENTRY(slate_avail)\nSECTIONS {\n  . = 0;\n"
        "  .text : {\n"
        "    KEEP(*(.text.0hdr))\n"
        "    . = 0x40;\n"
        "    KEEP(*(.text.1avail))\n"
        "    *(.text*)\n"
        "    . = ALIGN(16);\n"
        "    __rodata_start = .;\n"
        "    *(.rodata*)\n"
        "  }\n"
        "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n"
        "}\n",
        encoding="ascii",
    )
    cflags = [
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-Oz", "-mcmodel=tiny",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
        "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18", "-mgeneral-regs-only",
        "-mno-outline-atomics", "-fno-vectorize", "-fno-slp-vectorize",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-ffunction-sections", "-fdata-sections",
        "-Wall", "-Wextra", "-Werror", "-I", str(td),
    ]
    obj = td / "slate.o"
    elf = td / "slate.elf"
    raw = td / "slate.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "digital_slate_block.c"), "-o", str(obj)])
    audit_obj_zero_abs_relocs(obj)
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
         f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
         "-Wl,-u,slate_avail", "-Wl,-u,slate_cond", "-Wl,-u,slate_get",
         "-Wl,-u,slate_set", "-Wl,-u,slate_commit",
         "-Wl,-u,slate_io_worker_main", "-Wl,-u,slate_render_offbitmap",
         str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    syms = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type = struct.unpack_from("<II", eb, sh)
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
        nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if sh_type in (4, 9) or nm.startswith((".rela", ".rel.", ".got", ".data", ".bss", ".dynamic")):
            assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B"
        if sh_type == 2:
            str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", eb, off)
                snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in ("slate_avail", "slate_cond", "slate_get", "slate_set", "slate_commit",
                           "slate_io_worker_main", "slate_render_offbitmap", "__rodata_start"):
                    syms[snm] = st_val

    assert syms["slate_avail"] == 0x40
    code = bytearray(raw.read_bytes())
    struct.pack_into("<IIIIIII", code, 0x18,
                     syms["slate_avail"],
                     syms["slate_get"],
                     syms["slate_set"],
                     syms["slate_commit"],
                     syms["slate_cond"],
                     len(ALIASES),
                     syms["slate_io_worker_main"])
    struct.pack_into("<I", code, 0x34, syms["slate_render_offbitmap"])
    code_bytes = bytes(code)

    # Capstone audit over entire .text (0 FP/SIMD, 0 ADRP, 0 LSE, 0 forbidden NVRAM addresses!)
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    text_slice = code_bytes[0x40 : syms["__rodata_start"]]
    n_ins = 0
    for ins in md.disasm(text_slice, 0x40):
        n_ins += 1
        mn = ins.mnemonic.lower()
        assert mn != "adrp", f"FORBIDDEN ADRP @ 0x{ins.address:x}"
        assert not mn.startswith(FORBIDDEN_LSE_PREFIXES), f"FORBIDDEN LSE {ins.mnemonic} @ 0x{ins.address:x}"
        assert not FP_SIMD_REG_RE.search(ins.op_str.lower()), (
            f"FORBIDDEN FP/SIMD in PIC block: {mn} {ins.op_str} @ 0x{ins.address:x}"
        )
    assert n_ins == len(text_slice) // 4, f"Undecoded insns in PIC .text: {n_ins} vs {len(text_slice)//4}"
    for off in range(0, len(code_bytes) - 3, 4):
        w, = struct.unpack_from("<I", code_bytes, off)
        assert w not in FORBIDDEN_NVRAM_U32, f"FORBIDDEN NVRAM addr 0x{w:08x} @ 0x{off:x}"
    low_bytes = code_bytes.lower()
    for bad_s in (b"backup_write", b"license_type_"):
        assert bad_s not in low_bytes, f"Clean-room violation: found {bad_s!r} in PIC block!"
    str_ptrs = []
    for off in range(0x40, len(code_bytes) - 7, 8):
        val, = struct.unpack_from("<Q", code_bytes, off)
        if 0x40 <= val < len(code_bytes):
            end = code_bytes.find(b"\x00", val)
            if end != -1 and 2 <= end - val <= 64 and all(32 <= b < 127 for b in code_bytes[val:end]):
                str_ptrs.append((hex(off), hex(val), code_bytes[val:end].decode("ascii")))
    assert not str_ptrs, f"FORBIDDEN unrelocated internal string pointers in pb_block: {str_ptrs[:8]}"

    print(f"  Capstone PIC audit PASSED: {len(code_bytes)} B ({n_ins} insns, 0 FP/SIMD, 0 ADRP, 0 LSE, 0 NVRAM, e_hook=0x{syms['slate_render_offbitmap']:x})")
    return code_bytes, syms


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP, f"{so_path.name} exceeds 65,520 B: {len(raw)}"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and raw[5] == 1
    e_shoff, = struct.unpack_from("<Q", raw, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 0x3A)
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    dynstr = b""
    dynsym_sec = dynamic_sec = text_sec = None
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, sh_addr, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".dynstr": dynstr = raw[sh_off : sh_off + sh_sz]
        elif nm == ".dynsym": dynsym_sec = (sh_off, sh_sz)
        elif nm == ".dynamic": dynamic_sec = (sh_off, sh_sz)
        elif nm == ".text": text_sec = (sh_addr, sh_off, sh_sz)
    assert dynamic_sec and text_sec
    soname = ""
    for off in range(dynamic_sec[0], dynamic_sec[0] + dynamic_sec[1], 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 14:
            soname = dynstr[val : dynstr.index(b"\x00", val)].decode("ascii")
        assert tag != 1, f"Unexpected DT_NEEDED in freestanding {so_path.name}"
    assert soname == "libJit.so", f"Wrong DT_SONAME={soname!r}"
    if dynsym_sec:
        for off in range(dynsym_sec[0], dynsym_sec[0] + dynsym_sec[1], 24):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_name and st_shndx == 0:
                snm = dynstr[st_name : dynstr.index(b"\x00", st_name)].decode("ascii")
                raise AssertionError(f"Undefined dynsym {snm} in {so_path.name}")

    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    t_addr, t_off, t_sz = text_sec
    insns = list(md.disasm(raw[t_off : t_off + t_sz], t_addr))
    for idx, ins in enumerate(insns):
        mn = ins.mnemonic.lower()
        assert not mn.startswith(FORBIDDEN_LSE_PREFIXES), f"LSE in {so_path.name}: {ins.mnemonic}"
        assert not FP_SIMD_REG_RE.search(ins.op_str.lower()), (
            f"FP/SIMD in loader {so_path.name}: {mn} {ins.op_str} @ 0x{ins.address:x}"
        )
        if level == 36 and mn == "svc":
            # Confirm ZERO pwrite64 (NR=68 = 0x44) in read-only Level 36!
            window = " | ".join(f"{x.mnemonic} {x.op_str}" for x in insns[max(0, idx - 6) : idx])
            assert "#0x44" not in window and "#68" not in window, f"FORBIDDEN pwrite64 in L36: {window}"


def audit_collisions(pb_s0, pb_ds, ptrs):
    ours_write = set()
    ours_guard = set()
    for va, k, ob, _ in pb_s0:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, k, ob, _, _ in pb_ds:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, _, _, _ in ptrs:
        ours_write.update(range(va, va + 8))

    scan_roots = [HELPER, HELPER_PP, KIT_H, KIT_PP, OUT_PP]
    for pat in ("wave24_*", "wave25_*", "wave26_*", "wave28_*", "wave29_*", "wave30_*", "wave31_*"):
        for d in sorted(MOD_ROOT.glob(pat)):
            if d.is_dir():
                scan_roots.append(d)

    scanned = 0
    seen_files = set()
    collisions = []
    for root in scan_roots:
        if not root.is_dir():
            continue
        for hp in sorted(root.rglob("expected_*.h")):
            rp = hp.resolve()
            if rp in seen_files or hp.name == f"expected_pb_{DESIGN}.h":
                continue
            seen_files.add(rp)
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
                    rng = set(range(va, va + ln))
                    if rng & ours_write:
                        collisions.append((hp.name, f"{arr}(k={kd}) 0x{va:x}+{ln}", hex(min(rng & ours_write))))
                    elif kd != 0 and (rng & ours_guard):
                        collisions.append((hp.name, f"{arr}(k={kd}) 0x{va:x}+{ln}", hex(min(rng & ours_guard))))
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    rng = set(range(va, va + 8))
                    if rng & (ours_write | ours_guard):
                        collisions.append((hp.name, f"pb_ptr 0x{va:x}", hex(min(rng & (ours_write | ours_guard)))))
    assert not collisions, f"COLLISIONS DETECTED: {collisions[:10]}"
    print(f"  Collision audit PASS: 0 overlaps across {scanned} peer appFw.so headers (kit + test + wave24_*)!")


def run_selftests(pins):
    if _paths.skip_builder_selftest():
        print("  [SKIP] In-builder c2_level_run selftest deferred.")
        return
    c2_dir = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for lv, (sha, _) in pins.items():
        mod.PINS[(lv, DESIGN)] = sha
    mod.install()
    for lv, (sha, _) in sorted(pins.items()):
        so_bytes = (OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")


def main():
    for d in (OUT_DIR, OUT_PP, OUT_C2, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    print("=== Step 1: Verify Ver. 2.01 donor leaf 0x05AE6598 + getters + run host C tests ===")
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        pool_h = td / "digital_slate_pool.h"
        labels = build_pool_header(pool_h)
        pb_s0, pb_ds, ptrs = build_sites(labels)
        code_bytes, syms = compile_and_audit_pic(td, pool_h)

    print("=== Step 2: Emit expected_pb_digital_slate_c2_v1.h & build L36/37/38 .so ===")
    role_off = {
        "avail":  syms["slate_avail"],
        "cond":   syms["slate_cond"],
        "get":    syms["slate_get"],
        "set":    syms["slate_set"],
        "commit": syms["slate_commit"],
    }
    blk_sha = hashlib.sha256(code_bytes).hexdigest()
    pb_h = OUT_PP / f"expected_pb_{DESIGN}.h"
    out = [
        f"/* Auto-generated by build_digital_slate_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, 0 B RX cave, 0 NVRAM). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(ptrs)}",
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
    out.append(f"static const volatile struct pb_ptr pb_ptr[{len(ptrs)}] = {{")
    for va, foff, ot, role in ptrs:
        out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{ot:x}, 0x{role_off[role]:x} }},")
    out.append("};")
    out.append(f"#define PB_BLOCK_BYTES {len(code_bytes)}UL")
    out.append(f"static const u8 pb_block[{len(code_bytes)}] = {{ /* sha256 {blk_sha[:16]} */")
    for i in range(0, len(code_bytes), 16):
        out.append("    " + hx(code_bytes[i : i + 16]) + ",")
    out.append("};")
    pb_h.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")
    print(f"  Wrote {pb_h} (s0={len(pb_s0)}, ds={len(pb_ds)}, ptr={len(ptrs)}, block={len(code_bytes)} B)")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only",
        "-mno-outline-atomics", "-fno-vectorize", "-fno-slp-vectorize", "-std=gnu11", "-Oz",
        "-fno-tree-vectorize", "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,norelro", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    pins = {}
    for lv in (36, 37, 38):
        out_so = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{pb_h.as_posix()}"', "-I", str(NATV_HDR.parent),
                     str(_src_file("digital_slate_loader.c")), "-o", str(out_so)])
        audit_built_so(out_so, lv)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"  BUILT STAGED {out_so.name}: {len(raw):,} B (<= {SO_SIZE_CAP:,} B), DT_SONAME=libJit.so, 0 FP/SIMD, SHA256={sha}")
        pins[lv] = (sha, len(raw))

    print("=== Step 3: Cross-Module Collision Audit ===")
    audit_collisions(pb_s0, pb_ds, ptrs)

    print("=== Step 4: c2_level_run --selftest ===")
    run_selftests(pins)

    meta = {
        "design": DESIGN,
        "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "wave": "54.0",
        "donor_leaf_va": hex(LEAF_VA),
        "donor_didx": hex(LEAF_DIDX),
        "donor_grp": LEAF_GRP,
        "donor_sid": hex(LEAF_SID),
        "rows_base": hex(ROWS_BASE),
        "aliases": ALIASES,
        "row_labels": ROW_LABELS,
        "default_auto_log": False,
        "edge_to_edge_card": True,
        "menu_exit_deferral": True,
        "card_hold_frames": 120,
        "card_flash_frames": 6,
        "rx_cave_bytes": 0,
        "nvram_writes": 0,
        "m4root_touches": 0,
        "sidecar_dir": "/mnt/sd/PRIVATE/CINEMALAB",
        "beep_sync_va": hex(APPFW_BEEP_SYNC_FN),
        "beep_id": 5,
        "pic_block_bytes": len(code_bytes),
        "e_hook_off": hex(syms["slate_render_offbitmap"]),
        "pins": {str(lv): {"sha256": sha, "bytes": sz} for lv, (sha, sz) in pins.items()},
    }
    (OUT_DESIGNS / f"{DESIGN}.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")

    print("\n=== STAGED SHA-256 PINS (digital_slate_c2_v1 Wave 31) ===")
    for lv, (sha, sz) in sorted(pins.items()):
        print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {sz:,} B')


if __name__ == "__main__":
    main()
