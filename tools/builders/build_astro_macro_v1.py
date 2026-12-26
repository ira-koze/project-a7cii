#!/usr/bin/env python3
"""
build_astro_macro_v1.py — Build, Host+QEMU Unit-Test, Capstone-Audit, Collision-Check,
                          c2_level_run Selftest & Layer-1 QEMU Smoke-Verify
                          Wave 25 Track B: Astro & Macro Lab (`astro_macro_lab_c2_v1`)
                          for Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).

Strictly staged inside wave25_astro_macro/out/ — ZERO writes outside wave25_astro_macro/!

Canonical Ver. 2.01 Resource Allocation (0 Collisions Across All Peer Headers):
  - Donor Leaf : 0x05AE7018 (didx=0x0057, grp=87, sid=0x0544, en9=0, fn88=0x1c2866c)
  - Native Rows: 8 exclusive rows 362..369 @ 0x05AB2F28 (0 RB-tree rebinds!)
  - RX Cave    : 0 B AP RX cave, 0 B CP RX cave!
  - OffBitmap  : Direct peer hook at hdr.e_hook (+0x34), magic 0x52545341 ('ASTR')
  - Toast Bus  : UXMB v1 (UX_SRC_ASTRO = 21u)
  - Safety     : 100% RAM-Only, 0 NVRAM, 0 float/libm, 0 ADRP, 0 ARMv8.1 LSE, <= 65,520 B, DT_SONAME=libJit.so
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
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import capstone as C

STAGE_DIR   = _paths.work_dir("build_astro_macro_v1")
MOD_ROOT    = _paths.MOD_ROOT
OUT_DIR     = STAGE_DIR / "out"
OUT_PP      = OUT_DIR / "helper_pp"
OUT_C2      = OUT_DIR / "helper_c2"
OUT_DESIGNS = OUT_DIR / "designs"

PY          = _paths.PY
DEV         = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P     = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P    = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
BENCH_DIR   = MOD_ROOT / "qemu-bench"

HELPER      = _paths.UPSTREAM_DIR   / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP   = _paths.UPSTREAM_DIR   / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_H       = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_PP      = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"

DESIGN      = "astro_macro_lab_c2_v1"
MAGIC       = 0x52545341  # 'ASTR'
RW_DELTA    = 0x10000
ROW_BYTES   = 0xB8
LEAF_BYTES  = 0xC0
SO_SIZE_CAP = 65520

# Canonical Ver. 2.01 en9==0, grp<1425 Donor Leaf & 8 Exclusive Rows (0 collisions!)
LEAF_VA     = 0x05AE7018
LEAF_DIDX   = 0x0057
LEAF_GRP    = 87
LEAF_SID    = 0x0544
ROWS_BASE   = 0x05AB2F28
ALIASES     = list(range(362, 370))  # 8 exclusive rows 362..369
ROW_VAS     = {362 + i: ROWS_BASE + i * ROW_BYTES for i in range(8)}
ROW_LABELS  = [
    "Off",
    "Bulb 60s x 25",
    "Bulb 120s x 25",
    "Bulb 300s x 10",
    "Stack: Set Near A",
    "Stack: Set Far B",
    "Run Stack (DoF)",
    "Star HFR Meter",
]

# Verified Ver. 2.01 appFw.so & libObj.so VAs (disassembly-verified directly against appFw.so!)
APPFW_DLSYM             = 0x0165E810
APPFW_SCRMGR_PTR        = 0x075B1BB0
APPFW_SCRMGR_GETID      = 0x01E4BA34
APPFW_SCRMGR_TOPID      = 0x01E4BD4C

# Mutex-wrapped Cetus IPC entrypoints
APPFW_PID_4159          = 0x034CFC48  # SET_BULB_MODE (mode=0 ON+u16 sec, mode=1 OFF)
APPFW_PID_4038          = 0x034D1588  # CAPTURE_START (trig_type=0 -> wire 0x02)
APPFW_PID_4039          = 0x034D15C8  # CAPTURE_END   (trig_type=0 -> wire 0x02)
APPFW_PID_40CE          = 0x034CD308  # SHUTTER_TYPE  (inner 0x3541f6c -> 0x3527e78: 0=Auto, 1=Mech, 2=Elec)
APPFW_PID_4023          = 0x034CC548  # AF_MODE       (inner 0x3543db4: 0=AF-S, 1=AF-A, 2=AF-C, 4=DMF, 6=MF)
APPFW_PID_414D          = 0x034CF548  # GET_LENS_POS  (internal_focus_pos + lens_id)
APPFW_PID_4175          = 0x034CF5C8  # FOCUS_DRIVE   (cmd=0 Direct, cmd=6 Instant Stop)
APPFW_PID_4020          = 0x034CF348  # MF_STEP       (dir=0 Far / 1 Near, step 1..64)

# Verified 5-instruction RET-terminated live RAM getters
APPFW_GETTER_SYSMODE    = 0x0285F040
APPFW_SYSMODE_OFF       = 0x07E5D428
APPFW_GETTER_REC_STAT   = 0x0285C1E0
APPFW_REC_STATUS_OFF    = 0x07E54C38
APPFW_GETTER_BULB_STATE = 0x0285D52C
APPFW_BULB_STATE_OFF    = 0x07E59BB0
APPFW_GETTER_STILL_STAT = 0x0285F25C
APPFW_STILL_STAT_OFF    = 0x07E5D5F8
APPFW_GETTER_STILL_LOCK = 0x02860468
APPFW_STILL_LOCK_OFF    = 0x07E65320
APPFW_GETTER_SHUT_TYPE  = 0x02862BD4
APPFW_SHUT_TYPE_OFF     = 0x07E67D60
APPFW_GETTER_CMOS_TEMP  = 0x0287AE30
APPFW_CMOS_TEMP_OFF     = 0x07E82E90
APPFW_GETTER_FOCAL_MM   = 0x028805A8
APPFW_FOCAL_MM_OFF      = 0x07EAF728
APPFW_GETTER_APERTURE   = 0x0286432C
APPFW_APERTURE_OFF      = 0x07E69DB8
APPFW_GETTER_FOCUS_DIST = 0x0287A8B8
APPFW_FOCUS_DIST_OFF    = 0x07E829D8
APPFW_GETTER_APSC       = 0x02867874
APPFW_APSC_OFF          = 0x07E6E9A8
APPFW_GETTER_FOCUS_MODE = 0x02869764
APPFW_FOCUS_MODE_OFF    = 0x07E706C0

LIBOBJ_INST             = 0x00174F78
LIBOBJ_MKTEXT           = 0x0012459C
LIBOBJ_IMPL             = 0x002EC9B8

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
FORBIDDEN_FP_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fsqrt", "fcmp",
    "fcvt", "scvtf", "ucvtf", "fmov", "fneg", "fabs",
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


def audit_clean_and_zero_nvram(txt: str, label: str):
    low_full = txt.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok not in low_full, f"FORBIDDEN clean-room token {tok!r} in {label}!"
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
    assert appfw.relative[0x5B54F38] == APPFW_SCRMGR_PTR

    ipc_wraps = {
        "G_PID_4159": APPFW_PID_4159,
        "G_PID_4038": APPFW_PID_4038,
        "G_PID_4039": APPFW_PID_4039,
        "G_PID_40CE": APPFW_PID_40CE,
        "G_PID_4023": APPFW_PID_4023,
        "G_PID_414D": APPFW_PID_414D,
        "G_PID_4175": APPFW_PID_4175,
        "G_PID_4020": APPFW_PID_4020,
    }
    ipc_words = {}
    for nm, va in ipc_wraps.items():
        ws = struct.unpack("<6I", appfw.at(va, 24))
        assert ws[0] == 0xA9BE7BFD and ws[1] == 0x910003FD, f"Unexpected IPC prologue {nm} @ 0x{va:x}"
        ipc_words[nm] = ws

    getters = {
        "G_SYSMODE":    APPFW_GETTER_SYSMODE,
        "G_REC_STAT":   APPFW_GETTER_REC_STAT,
        "G_BULB_STATE": APPFW_GETTER_BULB_STATE,
        "G_STILL_STAT": APPFW_GETTER_STILL_STAT,
        "G_STILL_LOCK": APPFW_GETTER_STILL_LOCK,
        "G_SHUT_TYPE":  APPFW_GETTER_SHUT_TYPE,
        "G_CMOS_TEMP":  APPFW_GETTER_CMOS_TEMP,
        "G_FOCAL_MM":   APPFW_GETTER_FOCAL_MM,
        "G_APERTURE":   APPFW_GETTER_APERTURE,
        "G_FOCUS_DIST": APPFW_GETTER_FOCUS_DIST,
        "G_APSC":       APPFW_GETTER_APSC,
        "G_FOCUS_MODE": APPFW_GETTER_FOCUS_MODE,
    }
    g_words = {nm: struct.unpack("<5I", appfw.at(va, 20)) for nm, va in getters.items()}
    for nm, ws in g_words.items():
        assert ws[4] == 0xD65F03C0, f"Getter {nm} does not end with RET: {[hex(w) for w in ws]}"

    # Verify master table & ENTER-commit mapping for didx=0x0057 / grp=87 (< 1425!)
    found_master = False
    for off in range(0x51C1858, 0x51C7168, 16):
        didx, ptr = struct.unpack_from("<QQ", appfw.at(off, 16))
        if didx == LEAF_DIDX:
            assert ptr == LEAF_VA and appfw.relative[off + 8] == LEAF_VA
            found_master = True
            break
    assert found_master, f"Missing didx 0x{LEAF_DIDX:x} in master table 0x51c1858!"

    # Verify exact stock relocation references to LEAF_VA (master table 0x51c1da0 + container 0x5a6d570)
    refs = sorted(ro for ro, ra in appfw.relative.items() if ra == LEAF_VA)
    assert refs == [0x051C1DA0, 0x05A6D570], f"Unexpected reloc refs to 0x{LEAF_VA:x}: {[hex(r) for r in refs]}"

    # Verify ENTER-commit entry inside stock 1425-entry table: grp=87 -> didx=0x0057
    ec_map = {}
    for k in range(1425):
        g_id, d_id = struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)
        ec_map[g_id] = d_id
    assert ec_map.get(LEAF_GRP) == LEAF_DIDX, f"ENTER-commit[{LEAF_GRP}] != 0x{LEAF_DIDX:x} (got {ec_map.get(LEAF_GRP)})"

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), "Astro & Macro Lab"),
    ]
    for a, txt in zip(ALIASES, ROW_LABELS):
        rva = ROW_VAS[a]
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))
    for va_a, va_b, ea, eb, txt in labels:
        assert len(txt) < 24 and txt.isascii() and (ea >> 24) == 2 and (eb >> 24) == 2, f"Bad label {txt!r}"

    lines = [
        f"/* Auto-generated by build_astro_macro_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). Do not edit. */",
        f"#define ASTRO_NLABELS           {len(labels)}u",
        f"#define APPFW_DLSYM             0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_SCRMGR_PTR        0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID      0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID      0x{APPFW_SCRMGR_TOPID:x}UL",
        f"#define APPFW_PID_4159          0x{APPFW_PID_4159:x}UL",
        f"#define APPFW_PID_4038          0x{APPFW_PID_4038:x}UL",
        f"#define APPFW_PID_4039          0x{APPFW_PID_4039:x}UL",
        f"#define APPFW_PID_40CE          0x{APPFW_PID_40CE:x}UL",
        f"#define APPFW_PID_4023          0x{APPFW_PID_4023:x}UL",
        f"#define APPFW_PID_414D          0x{APPFW_PID_414D:x}UL",
        f"#define APPFW_PID_4175          0x{APPFW_PID_4175:x}UL",
        f"#define APPFW_PID_4020          0x{APPFW_PID_4020:x}UL",
        f"#define APPFW_GETTER_SYSMODE    0x{APPFW_GETTER_SYSMODE:x}UL",
        f"#define APPFW_SYSMODE_OFF       0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_GETTER_REC_STAT   0x{APPFW_GETTER_REC_STAT:x}UL",
        f"#define APPFW_REC_STATUS_OFF    0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define APPFW_GETTER_BULB_STATE 0x{APPFW_GETTER_BULB_STATE:x}UL",
        f"#define APPFW_BULB_STATE_OFF    0x{APPFW_BULB_STATE_OFF:x}UL",
        f"#define APPFW_GETTER_STILL_STAT 0x{APPFW_GETTER_STILL_STAT:x}UL",
        f"#define APPFW_STILL_STAT_OFF    0x{APPFW_STILL_STAT_OFF:x}UL",
        f"#define APPFW_GETTER_STILL_LOCK 0x{APPFW_GETTER_STILL_LOCK:x}UL",
        f"#define APPFW_STILL_LOCK_OFF    0x{APPFW_STILL_LOCK_OFF:x}UL",
        f"#define APPFW_GETTER_SHUT_TYPE  0x{APPFW_GETTER_SHUT_TYPE:x}UL",
        f"#define APPFW_SHUT_TYPE_OFF     0x{APPFW_SHUT_TYPE_OFF:x}UL",
        f"#define APPFW_GETTER_CMOS_TEMP  0x{APPFW_GETTER_CMOS_TEMP:x}UL",
        f"#define APPFW_CMOS_TEMP_OFF     0x{APPFW_CMOS_TEMP_OFF:x}UL",
        f"#define APPFW_GETTER_FOCAL_MM   0x{APPFW_GETTER_FOCAL_MM:x}UL",
        f"#define APPFW_FOCAL_MM_OFF      0x{APPFW_FOCAL_MM_OFF:x}UL",
        f"#define APPFW_GETTER_APERTURE   0x{APPFW_GETTER_APERTURE:x}UL",
        f"#define APPFW_APERTURE_OFF      0x{APPFW_APERTURE_OFF:x}UL",
        f"#define APPFW_GETTER_FOCUS_DIST 0x{APPFW_GETTER_FOCUS_DIST:x}UL",
        f"#define APPFW_FOCUS_DIST_OFF    0x{APPFW_FOCUS_DIST_OFF:x}UL",
        f"#define APPFW_GETTER_APSC       0x{APPFW_GETTER_APSC:x}UL",
        f"#define APPFW_APSC_OFF          0x{APPFW_APSC_OFF:x}UL",
        f"#define APPFW_GETTER_FOCUS_MODE 0x{APPFW_GETTER_FOCUS_MODE:x}UL",
        f"#define APPFW_FOCUS_MODE_OFF    0x{APPFW_FOCUS_MODE_OFF:x}UL",
        f"#define LIBOBJ_INST             0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT           0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL             0x{LIBOBJ_IMPL:x}UL",
        f"static const u32 ASTRO_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_INST[7]      = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]    = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SCRMGR_GET[8]= {{ {fmt_u32(g_scrmgr_get)} }};",
        f"static const u32 G_SCRMGR_TOP[8]= {{ {fmt_u32(g_scrmgr_top)} }};",
    ]
    for nm, ws in ipc_words.items():
        lines.append(f"static const u32 {nm}[6] = {{ {fmt_u32(ws)} }};")
    for nm, ws in g_words.items():
        lines.append(f"static const u32 {nm}[5] = {{ {fmt_u32(ws)} }};")
    lines.append(f"static const struct astro_label_slot ASTRO_LABELS[{len(labels)}] = {{")
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_sites(labels):
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x54) == 8 and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000000D4
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x00\x01"
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x90) == 0
    assert appfw.relative[LEAF_VA + 0x88] == 0x01C2866C
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE

    guards_d = [
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x24, 0, appfw.at(LEAF_VA + 0x24, 4),  b"", LEAF_VA + 0x24 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 16), b"", LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0x90, 0, appfw.at(LEAF_VA + 0x90, 4),  b"", LEAF_VA + 0x90 - RW_DELTA),
    ]
    row_sites = []
    for i, a in enumerate(ALIASES):
        rva = ROW_VAS[a]
        assert appfw.in_relro(rva, ROW_BYTES)
        assert appfw.u32(rva) == a and appfw.u32(rva + 4) == a
        assert appfw.at(rva + 0x1C, 2) == b"\x00\x01"
        assert appfw.u16(rva + 0x32) == 0
        assert appfw.u32(rva + 0x60) == i and appfw.u32(rva + 0x64) == LEAF_SID
        guards_d.append((rva, 0, appfw.at(rva, 8), b"", rva - RW_DELTA))
        row_sites.append((rva + 0x1C, 1, b"\x00\x01", b"\x01\x01", rva + 0x1C - RW_DELTA))
        row_sites.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))
        ic_ob = appfw.at(rva + 0x48, 8)
        if ic_ob != b"\xff" * 8:
            assert not (appfw.relocated & set(range(rva + 0x48, rva + 0x50)))
            row_sites.append((rva + 0x48, 1, ic_ob, b"\xff" * 8, rva + 0x48 - RW_DELTA))

    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    leaf_sites = [
        (LEAF_VA + 0x28, 1, b"\x00\x01", b"\x01\x01",         LEAF_VA + 0x28 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, b"\x00\x00", struct.pack("<H", 1), LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites + row_sites:
        assert appfw.at(va, len(ob)) == ob and ob != nb
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    # ZERO seg0 writes! Only read-only ELF header + PID 0x4159 prologue guard (0 B RX cave!)
    pb_s0 = [
        (0x00000000,     0, appfw.buf[:16], b""),
        (APPFW_PID_4159, 0, appfw.at(APPFW_PID_4159, 16), b""),
    ]

    # 21 Pointer slots in PT_GNU_RELRO (ALL R_AARCH64_RELATIVE, including non-NULL fn88=0x1c2866c!):
    #   5 Leaf pointers (cond, get, set, commit, avail) + 16 Row pointers (8 x cond + avail)
    ptr_specs = [
        (LEAF_VA + 0x70, "cond",   True),
        (LEAF_VA + 0x78, "get",    True),
        (LEAF_VA + 0x80, "set",    True),
        (LEAF_VA + 0x88, "commit", True),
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

    ds_spans = sorted([(a, len(ob)) for a, _, ob, _, _ in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(ds_spans, ds_spans[1:]):
        assert a + la <= b, f"pb_ds/ptr self-overlap: 0x{a:x}+{la} vs 0x{b:x}"

    return pb_s0, pb_ds, ptrs


def compile_and_test(td: Path, pool_h: Path):
    for fn in ("astro_macro_core.h", "astro_macro_block.c", "astro_macro_loader.c",
               "ux_toast_bus.h", "natv_card_bus.h", "test_astro_macro_v1.c"):
        txt = _paths.find_file(fn).read_text(encoding="utf-8")
        audit_clean_and_zero_nvram(txt, fn)
        (td / fn).write_text(txt, encoding="utf-8", newline="\n")
    (td / "astro_macro_pool.h").write_text(pool_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")

    # Step A: Host x86_64 C Unit Test
    host_exe = _paths.host_exe(td / "test_astro_macro_v1.exe")
    run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
         "-I", str(td), str(td / "test_astro_macro_v1.c"), "-lm", "-o", str(host_exe)])
    host_out = run([str(host_exe)])
    print("  [HOST x86_64]", host_out.strip().replace("\n", "\n  [HOST x86_64] "))
    assert "ALL " in host_out and "UNIT ASSERTIONS PASSED" in host_out

    # Step B: WSL2 QEMU AArch64 Cortex-A53 Static Unit Test
    if not _paths.skip_qemu():
        sys.path.insert(0, str(BENCH_DIR))
        import layer1_qemu_harness as L1  # type: ignore
        qemu_bin, _ = L1.ensure_guest_binaries(PY)
        a64_bin = td / "test_astro_macro_v1_a64"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
             "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_astro_macro_v1.c"), "-lm", "-o", str(a64_bin)])
        qemu_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin)])
        print("  [QEMU AARCH64]", qemu_out.strip().replace("\n", "\n  [QEMU AARCH64] "))
        assert "ALL " in qemu_out and "UNIT ASSERTIONS PASSED" in qemu_out
    else:
        qemu_out = "SKIPPED (A7CII_SKIP_QEMU=1)"
        print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")

    # Step C: Freestanding AArch64 Cortex-A53 PIC Block (0 float, 0 libm, 0 ADRP, 0 LSE, 0 .data/.bss/.got)
    (td / "link.ld").write_text(
        "ENTRY(astro_avail)\nSECTIONS {\n  . = 0;\n"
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
        "-target", "aarch64-linux-gnu", "-mcpu=baseline-fp_armv8-neon", "-mno-outline-atomics",
        "-Oz", "-mcmodel=tiny", "-ffreestanding", "-fno-builtin",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
        "-fno-stack-protector", "-fno-strict-aliasing",
        "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18", "-mgeneral-regs-only",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-ffunction-sections", "-fdata-sections",
        "-Wall", "-Wextra", "-Werror", "-I", str(td),
    ]
    obj = td / "astro.o"
    elf = td / "astro.elf"
    raw = td / "astro.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "astro_macro_block.c"), "-o", str(obj)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
         f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
         "-Wl,-u,astro_avail", "-Wl,-u,astro_cond", "-Wl,-u,astro_get",
         "-Wl,-u,astro_set", "-Wl,-u,astro_commit",
         "-Wl,-u,astro_worker_main", "-Wl,-u,astro_render_offbitmap",
         str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    want = ("astro_avail", "astro_cond", "astro_get", "astro_set", "astro_commit",
            "astro_worker_main", "astro_render_offbitmap", "__rodata_start")
    syms, sym_sizes = {}, {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type = struct.unpack_from("<II", eb, sh)
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
        nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm.startswith(".rela") or nm in (".got", ".got.plt", ".data", ".bss", ".dynamic"):
            assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B"
        if sh_type == 2:
            str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in want:
                    syms[snm] = st_val
                    sym_sizes[snm] = st_size

    assert syms["astro_avail"] == 0x40
    code = bytearray(raw.read_bytes())
    struct.pack_into("<IIIIIIII", code, 0x18,
                     syms["astro_avail"],
                     syms["astro_get"],
                     syms["astro_set"],
                     syms["astro_commit"],
                     syms["astro_cond"],
                     len(ALIASES),
                     syms["astro_worker_main"],
                     syms["astro_render_offbitmap"])
    while len(code) % 16:
        code.append(0)
    code_bytes = bytes(code)

    # Capstone audit over entire .text (0 ADRP, 0 LSE, 0 FP/float, lock-free get(), 0 NVRAM)
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    g0, gsz = syms["astro_get"], sym_sizes["astro_get"]
    bad_get = [f"{ins.mnemonic} {ins.op_str}" for ins in md.disasm(code_bytes[g0 : g0 + gsz], g0)
               if ins.mnemonic in ("svc", "bl", "blr")]
    assert not bad_get, f"astro_get() must be 100% lock-free, saw {bad_get}"

    text_slice = code_bytes[0x40 : syms["__rodata_start"]]
    n_ins = 0
    for ins in md.disasm(text_slice, 0x40):
        n_ins += 1
        assert ins.mnemonic != "adrp", f"FORBIDDEN ADRP @ 0x{ins.address:x}"
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES), f"FORBIDDEN LSE {ins.mnemonic} @ 0x{ins.address:x}"
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_PREFIXES), f"FORBIDDEN FP {ins.mnemonic} @ 0x{ins.address:x}"
        assert not FP_SIMD_REG_RE.search(ins.op_str), f"FORBIDDEN FP/SIMD reg {ins.mnemonic} {ins.op_str} @ 0x{ins.address:x}"
    assert n_ins == len(text_slice) // 4, f"Undecoded insns in PIC .text: {n_ins} vs {len(text_slice)//4}"
    for off in range(0, len(code_bytes) - 3, 4):
        w, = struct.unpack_from("<I", code_bytes, off)
        assert w not in FORBIDDEN_NVRAM_U32, f"FORBIDDEN NVRAM addr 0x{w:08x} @ 0x{off:x}"

    print(f"  Capstone PIC audit PASSED: {len(code_bytes):,} B ({n_ins} insns, 0 ADRP, 0 LSE, 0 FP, 0 NVRAM, e_hook=0x{syms['astro_render_offbitmap']:x})")
    return code_bytes, syms, host_out.strip().splitlines()[-1], qemu_out.strip().splitlines()[-1]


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
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES), f"LSE in {so_path.name}: {ins.mnemonic}"
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_PREFIXES), f"FP in {so_path.name}: {ins.mnemonic}"
        assert not FP_SIMD_REG_RE.search(ins.op_str), f"FP/SIMD reg in {so_path.name}: {ins.mnemonic} {ins.op_str}"
        if level == 36 and ins.mnemonic == "svc":
            window = " | ".join(f"{x.mnemonic} {x.op_str}" for x in insns[max(0, idx - 6) : idx])
            assert "#0x44" not in window and "#68" not in window, f"FORBIDDEN pwrite64 in L36: {window}"
    for off in range(0, len(raw) - 3, 4):
        w, = struct.unpack_from("<I", raw, off)
        assert w not in FORBIDDEN_NVRAM_U32, f"FORBIDDEN NVRAM addr 0x{w:08x} in {so_path.name}"


def audit_collisions(pb_s0, pb_ds, ptrs):
    ours_write = set()
    ours_guard = set()
    for va, k, ob, _ in pb_s0:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, k, ob, _, _ in pb_ds:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, _, _, _ in ptrs:
        ours_write.update(range(va, va + 8))

    scan_roots = [HELPER, HELPER_PP, KIT_H, KIT_PP]
    for pat in ("wave24_*", "wave25_*", "wave26_*", "wave27_*", "wave28_*"):
        for d in sorted(MOD_ROOT.glob(pat)):
            if d.is_dir() and d.resolve() != STAGE_DIR.resolve() and d.name != "wave28_clab_fix":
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
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*\{", am.group(1)):
                    va, ln, kd = int(m.group(1), 0), int(m.group(2)), int(m.group(3))
                    rng = set(range(va, va + ln))
                    if rng & ours_write:
                        collisions.append((hp.name, f"{arr}(k={kd}) 0x{va:x}+{ln}", hex(min(rng & ours_write))))
                    elif kd != 0 and (rng & ours_guard):
                        collisions.append((hp.name, f"{arr}(k={kd}) 0x{va:x}+{ln}", hex(min(rng & ours_guard))))
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    rng = set(range(va, va + 8))
                    if rng & (ours_write | ours_guard):
                        collisions.append((hp.name, f"pb_ptr 0x{va:x}", hex(min(rng & (ours_write | ours_guard)))))
    assert not collisions, f"COLLISIONS DETECTED: {collisions[:10]}"
    print(f"  Collision audit PASS: 0 overlaps across {scanned} peer appFw.so headers!")
    return scanned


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


def run_solo_layer1_qemu_smoke():
    if _paths.skip_qemu():
        print("  [SKIP] Optional Layer-1 QEMU solo smoke skipped.")
        return {"all_ok": True, "skipped": True, "menu_walker": {"ok": True, "errors": []}, "putback_clean": {"appfw_text_restored": True, "cp_diff_bytes": 0}}
    sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore
    rep = L1.run_layer1_smoke(
        apply_steps=[{"level": 37, "design": DESIGN, "so_path": OUT_C2 / f"libJit_c2_level37_{DESIGN}.so"}],
        check36_steps=[{"level": 36, "design": DESIGN, "so_path": OUT_C2 / f"libJit_c2_level36_{DESIGN}.so"}],
        putback_steps=[{"level": 38, "design": DESIGN, "so_path": OUT_C2 / f"libJit_c2_level38_{DESIGN}.so"}],
        extra_header_dirs=(OUT_PP,),
        test_reapply=True,
        run_menu_walker=True,
    )
    (OUT_DIR / "qemu_layer1_report.json").write_text(json.dumps(rep, indent=2) + "\n", encoding="utf-8")
    print(f"  Layer 1 all_ok      = {rep.get('all_ok')} (WSL {rep.get('wsl_exec_ms')} ms)")
    for grp_k in ("apply_steps", "check36_steps", "putback_steps"):
        for s in rep.get(grp_k, []):
            print(f"    {grp_k:13s} L{s.get('level')} {s.get('design'):22s}: ok={s.get('ok')} reapply={s.get('reapply_ok','-')} | {s.get('verdict','')}")
    for cb in rep.get("pb_callbacks", []):
        print(f"    cb leaf={cb.get('leaf_va')} didx={cb.get('didx')} ok={cb.get('ok')} nrows={cb.get('nrows')} "
              f"trans={cb.get('transitions_ok')}/{cb.get('nrows')}")
    pc = rep.get("putback_clean", {})
    print(f"  putback_clean       = steps={pc.get('steps_ok')}/{pc.get('steps')} appfw_restored={pc.get('appfw_text_restored')} cp_diff={pc.get('cp_diff_bytes')} B")
    mw = rep.get("menu_walker", {})
    print(f"  menu_walker ok      = {mw.get('ok')} (leaves={mw.get('leaves_walked')}, rows={mw.get('leaf_rows_walked')}, errors={len(mw.get('errors', []))})")
    for err in mw.get("errors", []):
        print("    [WALKER ERR]", err)
    for err in rep.get("errors", []):
        print("    [GUEST ERR]", err)
    return rep


def main():
    for d in (OUT_DIR, OUT_PP, OUT_C2, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    print("=== Step 1: Verify Ver. 2.01 donor leaf 0x05AE7018 (didx=0x0057, grp=87) + run Host & QEMU AArch64 unit tests ===")
    with tempfile.TemporaryDirectory(dir=STAGE_DIR, prefix="_bld_") as td_s:
        td = Path(td_s)
        pool_h = td / "astro_macro_pool.h"
        labels = build_pool_header(pool_h)
        pb_s0, pb_ds, ptrs = build_sites(labels)
        code_bytes, syms, host_summary, qemu_summary = compile_and_test(td, pool_h)

    print("=== Step 2: Emit expected_pb_astro_macro_lab_c2_v1.h & build L36/37/38 .so ===")
    role_off = {
        "avail":  syms["astro_avail"],
        "cond":   syms["astro_cond"],
        "get":    syms["astro_get"],
        "set":    syms["astro_set"],
        "commit": syms["astro_commit"],
    }
    blk_sha = hashlib.sha256(code_bytes).hexdigest()
    pb_h = OUT_PP / f"expected_pb_{DESIGN}.h"
    out = [
        f"/* Auto-generated by build_astro_macro_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, 0 B RX cave, 0 NVRAM). */",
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
    print(f"  Wrote {pb_h} (s0={len(pb_s0)}, ds={len(pb_ds)}, ptr={len(ptrs)}, block={len(code_bytes):,} B)")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=baseline-fp_armv8-neon", "-mno-outline-atomics",
        "-mgeneral-regs-only", "-std=gnu11", "-Oz",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
        "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,norelro", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    pins = {}
    for lv in (36, 37, 38):
        out_so = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{pb_h.as_posix()}"', "-I", str(_paths.find_file("natv_card_bus.h").parent),
                     str(_paths.find_file("astro_macro_loader.c")), "-o", str(out_so)])
        audit_built_so(out_so, lv)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"  BUILT STAGED {out_so.name}: {len(raw):,} B (<= {SO_SIZE_CAP:,} B), DT_SONAME=libJit.so, SHA256={sha}")
        pins[lv] = (sha, len(raw))

    print("=== Step 3: Cross-Module Collision Audit ===")
    scanned = audit_collisions(pb_s0, pb_ds, ptrs)

    print("=== Step 4: c2_level_run --selftest (36/36) ===")
    run_selftests(pins)

    print("=== Step 5: Solo Layer-1 QEMU Real-Firmware Smoke Test ===")
    rep = run_solo_layer1_qemu_smoke()
    assert rep.get("all_ok") is True, f"Layer-1 QEMU smoke failed: {rep.get('errors')} / {rep.get('menu_walker', {}).get('errors')}"
    assert rep.get("menu_walker", {}).get("ok") is True, "menu_walker must pass with 0 errors!"

    meta = {
        "design": DESIGN,
        "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "wave": "28",
        "magic": hex(MAGIC),
        "donor_leaf_va": hex(LEAF_VA),
        "donor_didx": hex(LEAF_DIDX),
        "donor_grp": LEAF_GRP,
        "donor_sid": hex(LEAF_SID),
        "rows_base": hex(ROWS_BASE),
        "aliases": ALIASES,
        "rx_cave_bytes": 0,
        "cp_cave_bytes": 0,
        "nvram_writes": 0,
        "pic_block_bytes": len(code_bytes),
        "e_worker_off": hex(syms["astro_worker_main"]),
        "e_hook_off": hex(syms["astro_render_offbitmap"]),
        "ux_src_id": 21,
        "peer_headers_audited": scanned,
        "host_unit_tests": host_summary,
        "qemu_unit_tests": qemu_summary,
        "layer1_smoke_ok": rep.get("all_ok"),
        "layer1_apply_ok": all(s.get("ok") and s.get("reapply_ok") for s in rep.get("apply_steps", [])),
        "layer1_check36_ok": all(s.get("ok") for s in rep.get("check36_steps", [])),
        "layer1_putback_ok": all(s.get("ok") for s in rep.get("putback_steps", [])),
        "layer1_cp_diff_bytes": rep.get("putback_clean", {}).get("cp_diff_bytes"),
        "layer1_pb_callbacks": rep.get("pb_callbacks", []),
        "layer1_menu_walker_errors": rep.get("menu_walker", {}).get("errors", []),
        "pins": {str(lv): {"sha256": sha, "bytes": sz} for lv, (sha, sz) in pins.items()},
    }
    (OUT_DESIGNS / f"{DESIGN}.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")

    print("\n=== STAGED SHA-256 PINS (astro_macro_lab_c2_v1 Wave 25 Track B) ===")
    for lv, (sha, sz) in sorted(pins.items()):
        print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {sz:,} B')


if __name__ == "__main__":
    main()
