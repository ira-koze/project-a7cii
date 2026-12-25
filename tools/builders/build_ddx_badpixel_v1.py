#!/usr/bin/env python3
"""
build_ddx_badpixel_v1.py — Build, Host+QEMU ARM64 Unit-Test, Ver. 2.01 Binary Proof,
                           Capstone PIC/ISA Audit, Anti-Leak Proof, c2_level_run Selftest &
                           Layer-1 QEMU Coexistence Smoke for Project a7C II v33.0:
                           `ddx_badpixel_c2_v1` (Auto Hardware Bad-Pixel Projection DDX).

SPDX-License-Identifier: GPL-3.0-only

Exclusive Ver. 2.01 Resource Allocation (Claimed #147, 0 Collisions, 0 Live-Leaf Leaks):
  - Donor Leaf : 0x05AE6AD8 (didx=0x02A3, grp=663, k=675<1425, sid=0x06FD unique,
                 scr=(0x02E1, 0x04B7) stock, nrows=3 stock, stmv=0101 stock, en9=0->1,
                 sole dead parent cont cid=0x0297 @ 0x05A823F0 vis4c=0, vis4e=0!)
  - Native Rows: ALL 3 contiguous dead iconless rows 0x05A9C1E0..0x05A9C350 (aliases 2735..2737)
  - RX Cave    : 0 B AP RX cave, 0 B CP RX cave, 0 CP code patches, 0 NVRAM/NAND/license!
  - Peer ABI   : Standardized 64-byte header (`magic='DDXP'`, `version=1`, `e_avail=0x40`,
                 `e_teardown @ +0x30`, `e_peer_sync @ +0x34`) discoverable via `LEAF_VA + 0xA8`.
  - Toast Bus  : UXMB v1 (`UX_SRC_DDX = 34u`)
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p

_HERE_DIR = _Path_p(__file__).resolve().parent
_LOCAL_TOOLS = _HERE_DIR.parent
for _cand in (
    _HERE_DIR,
    *(_p / "sony-a7cii-feature-research" / "tools" / "builders" for _p in _HERE_DIR.parents),
):
    if (_cand / "_paths.py").is_file():
        if str(_cand) not in _sys_p.path:
            _sys_p.path.insert(0, str(_cand))
        break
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

sys.dont_write_bytecode = True

LOCAL_EXTRA_DIRS = (_LOCAL_TOOLS / "src", _LOCAL_TOOLS / "tests", _HERE_DIR, _paths.SRC_DIR, _paths.TESTS_DIR)
MOD_ROOT     = _paths.MOD_ROOT
STAGE_PARENT = _paths.work_dir("build_ddx_badpixel_v1")
OUT_DIR      = STAGE_PARENT / "out"

PY           = _paths.PY
APPFW_P      = _paths.APPFW
LIBOBJ_P     = _paths.LIBOBJ
LIBSEN_P     = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libsencore.so"
CPAPP_P      = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha8_unpacked" / "cpapp-b.bin"
BENCH_DIR    = MOD_ROOT / "qemu-bench"
KIT_CT6      = _paths.CT6_DIR

DESIGN       = "ddx_badpixel_c2_v1"
MAGIC        = 0x50584444  # 'DDXP'
RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0
SO_SIZE_CAP  = 65520

# Exclusive 100% Dead-Owner Ver. 2.01 Donor Leaf & 3 Native Contiguous Iconless Rows (Claimed #147)
LEAF_VA      = 0x05AE6AD8
LEAF_DIDX    = 0x02A3
LEAF_GRP     = 663
LEAF_SID     = 0x06FD
LEAF_PARENT  = 0x05A823F0  # sole parent cont cid=0x0297 (vis4c=0, vis4e=0)
ROWS_BASE    = 0x05A9C1E0
ALIASES      = [2735, 2736, 2737]
ROW_VAS      = {a: ROWS_BASE + i * ROW_BYTES for i, a in enumerate(ALIASES)}

LEAF_TITLE   = "Bad-Pixel DDX"
ROW_LABELS   = [
    "Off",
    "Auto (OG+60p)",
    "OG 3:2 Only",
]

# Verified Ver. 2.01 appFw.so, libObj.so & libsencore.so VAs
APPFW_DLSYM                    = 0x0165E810
APPFW_SYSTEM_MODE              = 0x0285F040
APPFW_SYSMODE_OFF              = 0x07E5D428
APPFW_REC_STAT_FN              = 0x0285C1E0
APPFW_SHOOT_MODE_FN            = 0x0287A4D0
APPFW_UVC_MODE_FN              = 0x0288BADC
APPFW_UVC_MODE_OFF             = 0x07EDDBB8
APPFW_MODEL_LOCK_OWNER         = 0x088385F0
APPFW_MODEL_GET_TID_FN         = 0x02E063C0
APPFW_RELEASE_MODEL_MUTEX_FN   = 0x02E06A24
APPFW_RESTRAINT_MODEL_MUTEX_FN = 0x02E07630
APPFW_GET_IMG_REQ_ID_FN        = 0x0352D794
APPFW_IMG_SET_STILL_EE_FN      = 0x03546040
APPFW_IMG_SET_MOVIE_EE_FN      = 0x035461E8
APPFW_MPR_EXIT_REC_FN          = 0x0357CF94
APPFW_MPR_ENTER_REC_FN         = 0x0357CDE0

LIBOBJ_INST                    = 0x00174F78
LIBOBJ_MKTEXT                  = 0x0012459C
LIBOBJ_IMPL                    = 0x002EC9B8

LIBSC_ALLOC                    = 0x0000EDA0
LIBSC_FREE                     = 0x0000EFA4
LIBSC_CCACHE                   = 0x00013B9C
LIBSC_XFER                     = 0x00013D90
LIBSC_MIN_RX                   = 0x00014000

FORBIDDEN_NVRAM_U32 = (
    0x036830A8, 0x01C032CC, 0x02CF195C, 0x02CF01FC,
    0x0165EB40, 0x035AA8C0, 0x01C2732C, 0x0250BB00,
)
FORBIDDEN_NVRAM_TOKS = (
    "036830a8", "36830a8", "01c032cc", "1c032cc", "02cf195c", "02cf01fc",
    "0165eb40", "035aa8c0", "01c2732c", "0250bb00",
    bytes.fromhex("6261636b75705f7772697465").decode("ascii"),
    "nvram_save", "bk_write", "bk_sync",
    bytes.fromhex("6c6963656e73655f747970655f").decode("ascii"),
)
FORBIDDEN_CLEANROOM_TOKS = tuple(
    bytes.fromhex(h).decode("ascii")
    for h in (
        "633a5c75736572735c", "2f75736572732f", "2f6d6e742f632f7573657273",
        "68726e74", "6368726f6e6f73", "6b6f7a65", "3236396237316364",
        "643131356230313466613838", "736372617463682f736f6e792d6d6f64",
    )
)
FORBIDDEN_LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FORBIDDEN_FP_SIMD_REG_RE = re.compile(r"\b[vqdshb](?:[0-9]|[12][0-9]|3[01])\b")


def _find_src(name: str) -> Path:
    return _paths.find_file(name, extra_dirs=LOCAL_EXTRA_DIRS)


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
                if (ri & 0xFFFFFFFF) == 0x403: self.relative[ro] = ra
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
        o = self.va_to_off(va); return self.buf[o : o + n]
    def u16(self, va: int) -> int: return struct.unpack("<H", self.at(va, 2))[0]
    def u32(self, va: int) -> int: return struct.unpack("<I", self.at(va, 4))[0]
    def u64(self, va: int) -> int: return struct.unpack("<Q", self.at(va, 8))[0]
    def in_relro(self, va: int, n: int) -> bool:
        return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]


appfw  = Elf64(APPFW_P)
libobj = Elf64(LIBOBJ_P)
libsen = Elf64(LIBSEN_P)
cpbuf  = CPAPP_P.read_bytes()
assert hashlib.sha256(appfw.buf).hexdigest()  == "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
assert hashlib.sha256(libobj.buf).hexdigest() == "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"
assert hashlib.sha256(cpbuf).hexdigest()      == "f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428"


def verify_cp_ddx_binary_proofs():
    """Verify every Ver. 2.01 cpapp-b.bin DDX constant directly against the stock binary."""
    CP_BASE = 0x00108000
    md = C.Cs(C.CS_ARCH_ARM, C.CS_MODE_THUMB)

    def ins_at(va: int, n: int):
        o = va - CP_BASE
        return list(md.disasm(cpbuf[o : o + n], va))

    # 1. Hardware DDX SRAM table @ 0x00D56484: Pipe 0 L = 0xFF0B0000 (192 KB), Pipe 1 R = 0xFF000000 (128 KB)
    p1 = struct.unpack_from("<III", cpbuf, 0x00D56484 - CP_BASE + 12)
    p2 = struct.unpack_from("<III", cpbuf, 0x00D56484 - CP_BASE + 24)
    assert p1 == (0xFF0B0000, 0x30000, 0x30000), f"Unexpected DDX L SRAM desc: {p1}"
    assert p2 == (0xFF000000, 0x20000, 0x00000), f"Unexpected DDX R SRAM desc: {p2}"

    # 2. Exact sentinel 0x3FFEFFE0 in convDDXtoPOS (0x0036A698) & convPOStoDDX (0x0036A86A)
    d1 = " | ".join(f"{i.mnemonic} {i.op_str}" for i in ins_at(0x0036A698, 20))
    assert "movw r2, #0xffe0" in d1 and "movt r2, #0x3ffe" in d1, f"convDDXtoPOS sentinel mismatch: {d1}"
    d2 = " | ".join(f"{i.mnemonic} {i.op_str}" for i in ins_at(0x0036A86A, 12))
    assert "movw ip, #0xffe0" in d2 and "movt ip, #0x3ffe" in d2, f"convPOStoDDX sentinel mismatch: {d2}"

    # 3. Exact DB0 (0x01871D28), DB1 (0x01873E18), VALID (0x01871A08), DISABLE (0x01B04715), GEN (0x01AA9F8E)
    d3 = " | ".join(f"{i.mnemonic} {i.op_str}" for i in ins_at(0x008DFD9C, 0x70))
    assert "movw r0, #0x1a08" in d3 and "movt r0, #0x187" in d3, "DDX_CP_VALID_VA mismatch"
    assert "movw r0, #0x4715" in d3 and "movt r0, #0x1b0" in d3, "DDX_CP_DISABLE_VA mismatch"
    assert "movw r8, #0x1d28" in d3 and "movt r8, #0x187" in d3, "DDX_CP_DB0_VA mismatch"
    assert "movw sb, #0x3e18" in d3 and "movt sb, #0x187" in d3, "DDX_CP_DB1_VA mismatch"

    d4 = " | ".join(f"{i.mnemonic} {i.op_str}" for i in ins_at(0x008DFD0A, 16))
    assert "movw r0, #0x9f8e" in d4 and "movt r0, #0x1aa" in d4 and "ldrh r1, [r0]" in d4 and "strh r1, [r0]" in d4, (
        f"DDX_CP_GEN_VA u16 bump mismatch: {d4}"
    )

    # 4. Exact DB1 static pool 0x01F59A30 / cap 0x6E000 @ 0x008DE66A
    d5 = " | ".join(f"{i.mnemonic} {i.op_str}" for i in ins_at(0x008DE66A, 28))
    assert "movw r1, #0x9a30" in d5 and "movt r1, #0x1f5" in d5 and "mov.w r2, #0x6e000" in d5, f"DB1 pool mismatch: {d5}"

    # 5. Exact getDefectPosPtr (0x008E3A5A: idx==0 -> offset 0, else span[idx].byte_offset & ~3 at +0x978)
    d6 = " | ".join(f"{i.mnemonic} {i.op_str}" for i in ins_at(0x008E3A5A, 24))
    assert "cmp r1, #0" in d6 and "ldr r0, [r2, #8]" in d6 and "#0x978" in d6 and "bic r1, r1, #3" in d6, (
        f"getDefectPosPtr mismatch: {d6}"
    )
    print("  Ver. 2.01 cpapp-b.bin DDX Binary Proofs PASSED (DB0=0x01871D28, DB1=0x01873E18, GEN=0x01AA9F8E, SRAM 192K/128K, sentinel 0x3FFEFFE0)!")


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
    g_dlsym        = struct.unpack("<4I", appfw.at(APPFW_DLSYM, 16))
    g_inst         = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext       = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_sysmode      = struct.unpack("<5I", appfw.at(APPFW_SYSTEM_MODE, 20))
    g_recstat      = struct.unpack("<2I", appfw.at(APPFW_REC_STAT_FN, 8))
    g_shootmode    = struct.unpack("<2I", appfw.at(APPFW_SHOOT_MODE_FN, 8))
    g_uvc_mode     = struct.unpack("<5I", appfw.at(APPFW_UVC_MODE_FN, 20))
    g_get_tid      = struct.unpack("<2I", appfw.at(APPFW_MODEL_GET_TID_FN, 8))
    g_rel_mmutex   = struct.unpack("<2I", appfw.at(APPFW_RELEASE_MODEL_MUTEX_FN, 8))
    g_res_mmutex   = struct.unpack("<2I", appfw.at(APPFW_RESTRAINT_MODEL_MUTEX_FN, 8))
    g_get_req_id   = struct.unpack("<2I", appfw.at(APPFW_GET_IMG_REQ_ID_FN, 8))
    g_set_still_ee = struct.unpack("<2I", appfw.at(APPFW_IMG_SET_STILL_EE_FN, 8))
    g_set_movie_ee = struct.unpack("<2I", appfw.at(APPFW_IMG_SET_MOVIE_EE_FN, 8))
    g_mpr_exit_rec = struct.unpack("<2I", appfw.at(APPFW_MPR_EXIT_REC_FN, 8))
    g_mpr_enter_rec= struct.unpack("<2I", appfw.at(APPFW_MPR_ENTER_REC_FN, 8))
    g_sc_alloc     = struct.unpack("<8I", libsen.at(LIBSC_ALLOC, 32))
    g_sc_free      = struct.unpack("<8I", libsen.at(LIBSC_FREE, 32))
    g_sc_ccache    = struct.unpack("<8I", libsen.at(LIBSC_CCACHE, 32))
    g_sc_xfer      = struct.unpack("<8I", libsen.at(LIBSC_XFER, 32))

    assert g_sysmode[4] == 0xD65F03C0
    assert g_uvc_mode[4] == 0xD65F03C0
    assert g_recstat == (0x9002AFA0, 0xD288EC01)
    assert g_shootmode == (0xD002AEA0, 0x91136000)
    assert g_rel_mmutex == (0xA9BA7BFD, 0xD002D181)
    assert g_res_mmutex == (0xA9B87BFD, 0xB002D181)

    # Anti-leak build proof over ALL 1,425 leaves, 112 containers & 8 live tabs
    refs = sorted(ro for ro, ra in appfw.relative.items() if ra == LEAF_VA)
    assert refs == [0x051C3F20, 0x05A824E8], f"Unexpected reloc refs to 0x{LEAF_VA:x}: {[hex(r) for r in refs]}"
    assert appfw.u16(LEAF_PARENT + 0x4C) == 0 and appfw.u16(LEAF_PARENT + 0x4E) == 0, "Parent container not dead!"

    for t in range(8):
        tva = 0x051DF8C8 + t * 0x2B30
        ng = appfw.u32(tva + 0x10)
        for g in range(ng):
            gva = tva + 0x18 + g * 0x2E0
            ni = appfw.u32(gva + 0x08)
            for it in range(ni):
                assert appfw.relative.get(gva + 0x10 + it * 24 + 8, 0) != LEAF_VA, f"LIVE TAB LEAK: 0x{LEAF_VA:x}!"

    ec_map = {struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)[0]:
              struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)[1] for k in range(1425)}
    assert ec_map.get(LEAF_GRP) == LEAF_DIDX, f"0x03DF8D40[{LEAF_GRP}] != 0x{LEAF_DIDX:x}"

    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x03DD2960 + 8 * k)
        if a in ROW_VAS: grp[a] = g
    assert grp == {a: LEAF_GRP for a in ALIASES}, f"Unexpected row group map: {grp}"
    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x051C7168 + 16 * k, 4))
        if a in ROW_VAS: assert appfw.relative[0x051C7168 + 16 * k + 8] == ROW_VAS[a]

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), LEAF_TITLE),
    ]
    for a, txt in zip(ALIASES, ROW_LABELS):
        rva = ROW_VAS[a]
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))
    assert ROW_LABELS[0] == "Off", "Row 0 label must be plain 'Off'!"
    for _, _, ea, eb, txt in labels:
        assert len(txt) < 20 and txt.isascii() and (ea >> 24) == 2 and (eb >> 24) == 2, f"Bad label {txt!r}"

    lines = [
        f"/* Auto-generated by build_ddx_badpixel_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). */",
        f"#define DDX_NLABELS                    {len(labels)}u",
        f"#define APPFW_DLSYM                    0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_SYSTEM_MODE              0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF              0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_REC_STAT_FN              0x{APPFW_REC_STAT_FN:x}UL",
        f"#define APPFW_SHOOT_MODE_FN            0x{APPFW_SHOOT_MODE_FN:x}UL",
        f"#define APPFW_UVC_MODE_FN              0x{APPFW_UVC_MODE_FN:x}UL",
        f"#define APPFW_UVC_MODE_OFF             0x{APPFW_UVC_MODE_OFF:x}UL",
        f"#define APPFW_MODEL_LOCK_OWNER         0x{APPFW_MODEL_LOCK_OWNER:x}UL",
        f"#define APPFW_MODEL_GET_TID_FN         0x{APPFW_MODEL_GET_TID_FN:x}UL",
        f"#define APPFW_RELEASE_MODEL_MUTEX_FN   0x{APPFW_RELEASE_MODEL_MUTEX_FN:x}UL",
        f"#define APPFW_RESTRAINT_MODEL_MUTEX_FN 0x{APPFW_RESTRAINT_MODEL_MUTEX_FN:x}UL",
        f"#define APPFW_GET_IMG_REQ_ID_FN        0x{APPFW_GET_IMG_REQ_ID_FN:x}UL",
        f"#define APPFW_IMG_SET_STILL_EE_FN      0x{APPFW_IMG_SET_STILL_EE_FN:x}UL",
        f"#define APPFW_IMG_SET_MOVIE_EE_FN      0x{APPFW_IMG_SET_MOVIE_EE_FN:x}UL",
        f"#define APPFW_MPR_EXIT_REC_FN          0x{APPFW_MPR_EXIT_REC_FN:x}UL",
        f"#define APPFW_MPR_ENTER_REC_FN         0x{APPFW_MPR_ENTER_REC_FN:x}UL",
        f"#define LIBOBJ_INST                    0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT                  0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL                    0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBSC_ALLOC                    0x{LIBSC_ALLOC:x}UL",
        f"#define LIBSC_FREE                     0x{LIBSC_FREE:x}UL",
        f"#define LIBSC_CCACHE                   0x{LIBSC_CCACHE:x}UL",
        f"#define LIBSC_XFER                     0x{LIBSC_XFER:x}UL",
        f"#define LIBSC_MIN_RX                   0x{LIBSC_MIN_RX:x}UL",
        f"static const u32 DDX_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]         = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_INST[7]          = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]        = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_SYSMODE[5]       = {{ {fmt_u32(g_sysmode)} }};",
        f"static const u32 G_RECSTAT[2]       = {{ {fmt_u32(g_recstat)} }};",
        f"static const u32 G_SHOOTMODE[2]     = {{ {fmt_u32(g_shootmode)} }};",
        f"static const u32 G_UVC_MODE[5]      = {{ {fmt_u32(g_uvc_mode)} }};",
        f"static const u32 G_GET_TID[2]       = {{ {fmt_u32(g_get_tid)} }};",
        f"static const u32 G_REL_MMUTEX[2]    = {{ {fmt_u32(g_rel_mmutex)} }};",
        f"static const u32 G_RES_MMUTEX[2]    = {{ {fmt_u32(g_res_mmutex)} }};",
        f"static const u32 G_GET_REQ_ID[2]    = {{ {fmt_u32(g_get_req_id)} }};",
        f"static const u32 G_SET_STILL_EE[2]  = {{ {fmt_u32(g_set_still_ee)} }};",
        f"static const u32 G_SET_MOVIE_EE[2]  = {{ {fmt_u32(g_set_movie_ee)} }};",
        f"static const u32 G_MPR_EXIT_REC[2]  = {{ {fmt_u32(g_mpr_exit_rec)} }};",
        f"static const u32 G_MPR_ENTER_REC[2] = {{ {fmt_u32(g_mpr_enter_rec)} }};",
        f"static const u32 G_SC_ALLOC[8]      = {{ {fmt_u32(g_sc_alloc)} }};",
        f"static const u32 G_SC_FREE[8]       = {{ {fmt_u32(g_sc_free)} }};",
        f"static const u32 G_SC_CCACHE[8]     = {{ {fmt_u32(g_sc_ccache)} }};",
        f"static const u32 G_SC_XFER[8]       = {{ {fmt_u32(g_sc_xfer)} }};",
        f"static const struct ddx_label_slot DDX_LABELS[{len(labels)}] = {{",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    print("  Anti-Leak Proof PASSED: leaf 0x05AE6AD8 (didx=0x02A3, grp=663, sid=0x06FD) & 3 native iconless rows 2735..2737 exclusive & dead!")
    return labels


def build_sites(labels):
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x04) == 0xFFFFFFFF
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x54) == len(ALIASES)
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE
    assert appfw.u32(LEAF_VA + 0x60) == 0xFFFFFFFF and appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x90) == 0

    guards_d = [
        (LEAF_VA + 0x04, 0, appfw.at(LEAF_VA + 0x04, 4),  b"", LEAF_VA + 0x04 - RW_DELTA),
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 10), b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x54, 0, appfw.at(LEAF_VA + 0x54, 4),  b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x60, 0, appfw.at(LEAF_VA + 0x60, 8),  b"", LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0x90, 0, appfw.at(LEAF_VA + 0x90, 4),  b"", LEAF_VA + 0x90 - RW_DELTA),
    ]
    row_sites = []
    for i, a in enumerate(ALIASES):
        rva = ROW_VAS[a]
        assert appfw.in_relro(rva, ROW_BYTES)
        assert appfw.u32(rva) == a and appfw.u32(rva + 4) == a
        assert appfw.u32(rva + 0x0C) == 0xFFFFFFFF and appfw.at(rva + 0x48, 8) == b"\xff" * 8
        assert appfw.at(rva + 0x1C, 2) == b"\x01\x01"
        assert appfw.u16(rva + 0x32) == 0
        assert appfw.u32(rva + 0x60) == i and appfw.u32(rva + 0x64) == LEAF_SID
        guards_d.append((rva, 0, appfw.at(rva, 8), b"", rva - RW_DELTA))
        row_sites.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))

    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # Leaf activation: ONLY en9 0->1 STRICTLY LAST!
    leaf_sites = [
        (LEAF_VA + 0x3E, 1, b"\x00\x00", struct.pack("<H", 1), LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites + row_sites:
        assert appfw.at(va, len(ob)) == ob and ob != nb
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + leaf_sites
    pb_s0 = [
        (0x00000000,                   0, appfw.buf[:16], b""),
        (APPFW_RELEASE_MODEL_MUTEX_FN, 0, appfw.at(APPFW_RELEASE_MODEL_MUTEX_FN, 16), b""),
    ]

    ptr_specs = [
        (LEAF_VA + 0x70, "cond"),
        (LEAF_VA + 0x78, "get"),
        (LEAF_VA + 0x80, "set"),
        (LEAF_VA + 0x88, "commit"),
        (LEAF_VA + 0xA8, "avail"),
    ]
    for a in ALIASES:
        rva = ROW_VAS[a]
        ptr_specs.append((rva + 0x58, "cond"))
        ptr_specs.append((rva + 0x98, "avail"))

    ptrs = []
    for va, role in ptr_specs:
        assert (va & 7) == 0 and appfw.in_relro(va, 8) and va in appfw.relative
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    ds_spans = sorted([(a, len(ob)) for a, _, ob, _, _ in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(ds_spans, ds_spans[1:]):
        assert a + la <= b, f"pb_ds/ptr self-overlap: 0x{a:x}+{la} vs 0x{b:x}"
    return pb_s0, pb_ds, ptrs


def audit_code_isa(code: bytes, base_va: int, label: str, forbid_adrp: bool):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(code, base_va))
    assert len(insns) * 4 == len(code), f"{label}: undecoded words!"
    adrp_hits, lse_hits, fp_hits = [], [], []
    for ins in insns:
        mn = ins.mnemonic.lower()
        ops = ins.op_str.lower()
        if forbid_adrp and mn == "adrp": adrp_hits.append((hex(ins.address), mn))
        if mn.startswith(FORBIDDEN_LSE_PREFIXES): lse_hits.append((hex(ins.address), f"{mn} {ops}"))
        if FORBIDDEN_FP_SIMD_REG_RE.search(ops): fp_hits.append((hex(ins.address), f"{mn} {ops}"))
    assert not adrp_hits, f"{label}: Forbidden ADRP: {adrp_hits[:8]}"
    assert not lse_hits,  f"{label}: Forbidden LSE: {lse_hits[:8]}"
    assert not fp_hits,   f"{label}: Forbidden FP/SIMD regs: {fp_hits[:8]}"


def audit_so(so_path: Path, level: int, expected_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP, f"{so_path.name} exceeded {SO_SIZE_CAP} B: {len(raw)} B!"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and struct.unpack_from("<H", raw, 18)[0] == 183
    assert DESIGN.encode("ascii") in raw
    if level == 37: assert expected_block in raw
    else: assert struct.pack("<I", LEAF_VA + 0x3E) in raw

    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2: dyn_off, dyn_sz = p[2], p[5]
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    text_sec = None; init_sz = 0; dynstr_off = 0; dynsym_sec = None
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, _, _, sh_addr, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".text": text_sec = (sh_addr, sh_off, sh_sz)
        elif nm == ".init_array": init_sz = sh_sz
        elif nm == ".dynstr": dynstr_off = sh_off
        elif nm == ".dynsym": dynsym_sec = (sh_off, sh_sz, sh_entsz or 24)
    assert init_sz == 8
    soname_idx = None; needed = []
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0: break
        if tag == 1: needed.append(val)
        if tag == 14: soname_idx = val
    assert not needed
    soname = raw[dynstr_off + soname_idx : raw.index(b"\x00", dynstr_off + soname_idx)].decode("ascii")
    assert soname == "libJit.so"
    undefs = []
    if dynsym_sec:
        o0, sz, esz = dynsym_sec
        for off in range(o0 + esz, o0 + sz, esz):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_shndx == 0:
                nm = raw[dynstr_off + st_name : raw.index(b"\x00", dynstr_off + st_name)].decode("ascii", "ignore")
                if nm: undefs.append(nm)
    assert not undefs
    va0, off0, sz = text_sec
    audit_code_isa(raw[off0 : off0 + sz], va0, f"{so_path.name} .text", forbid_adrp=False)
    if level == 36:
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        insns = list(md.disasm(raw[off0 : off0 + sz], va0))
        for idx, ins in enumerate(insns):
            if ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                for j in range(idx + 1, min(len(insns), idx + 12)):
                    if insns[j].mnemonic in ("svc", "bl"):
                        raise AssertionError(f"Level 36 contains pwrite64 (0x44) at 0x{ins.address:x}!")


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    verify_cp_ddx_binary_proofs()
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        pool_h = td / "ddx_badpixel_pool.h"
        labels = build_pool_header(pool_h)
        pb_s0, pb_ds, ptrs = build_sites(labels)

        for fn in ("ddx_badpixel_core.h", "ddx_badpixel_block.c", "ddx_badpixel_loader.c",
                   "ux_toast_bus.h", "scope_dmm_yield.h", "test_ddx_badpixel_v1.c"):
            txt = _find_src(fn).read_text(encoding="utf-8")
            audit_clean_and_zero_nvram(txt, fn)
            (td / fn).write_text(txt, encoding="utf-8", newline="\n")

        # 1. Host x86_64 Unit Tests
        host_exe = _paths.host_exe(td / "test_ddx_badpixel_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_ddx_badpixel_v1.c"), "-o", str(host_exe)])
        host_out = run([str(host_exe)])
        print("  [HOST x86_64]", host_out.strip())
        assert "ALL " in host_out and "UNIT ASSERTIONS PASSED" in host_out

        # 2. WSL2 QEMU AArch64 Cortex-A53 Static Unit Tests
        if not _paths.skip_qemu():
            if str(BENCH_DIR) not in sys.path: sys.path.insert(0, str(BENCH_DIR))
            import layer1_qemu_harness as L1  # type: ignore
            qemu_bin, _ = L1.ensure_guest_binaries(PY)
            a64_bin = td / "test_ddx_badpixel_v1_a64"
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
                 "-Wall", "-Wextra", "-Werror", "-I", str(td),
                 str(td / "test_ddx_badpixel_v1.c"), "-o", str(a64_bin)])
            qemu_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin)])
            print("  [QEMU AARCH64]", qemu_out.strip())
            assert "ALL " in qemu_out and "UNIT ASSERTIONS PASSED" in qemu_out

        # 3. Freestanding ARM64 Cortex-A53 Pure-Integer PIC Block
        (td / "link.ld").write_text(
            "ENTRY(ddx_avail)\nSECTIONS {\n  . = 0;\n"
            "  .text : {\n    KEEP(*(.text.0hdr))\n    . = 0x40;\n    KEEP(*(.text.1avail))\n"
            "    *(.text*)\n    . = ALIGN(16);\n    __rodata_start = .;\n    *(.rodata*)\n  }\n"
            "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n}\n",
            encoding="ascii",
        )
        cflags = [
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics",
            "-mgeneral-regs-only", "-mno-implicit-float", "-Oz", "-mcmodel=tiny",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize", "-fno-unroll-loops",
            "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
            "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
            "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
            "-ffunction-sections", "-fdata-sections", "-Wall", "-Wextra", "-Werror", "-I", str(td),
        ]
        obj = td / "ddx.o"; elf = td / "ddx.elf"; raw_bin = td / "ddx.bin"
        run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "ddx_badpixel_block.c"), "-o", str(obj)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
             f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
             "-Wl,-u,ddx_avail", "-Wl,-u,ddx_cond", "-Wl,-u,ddx_get", "-Wl,-u,ddx_set",
             "-Wl,-u,ddx_commit", "-Wl,-u,ddx_teardown", "-Wl,-u,ddx_peer_sync",
             str(obj), "-o", str(elf)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw_bin)])

        eb = elf.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 0x28)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = ("ddx_avail", "ddx_cond", "ddx_get", "ddx_set", "ddx_commit",
                "ddx_teardown", "ddx_peer_sync", "__rodata_start")
        syms, sym_sz = {}, {}
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sh_name, sh_type = struct.unpack_from("<II", eb, sh)
            sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
            nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
            if nm.startswith(".rela") or nm in (".got", ".got.plt", ".data", ".data.rel.ro", ".bss", ".dynamic"):
                assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B"
            if sh_type == 2:
                str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, 24):
                    st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if snm in want: syms[snm] = st_val; sym_sz[snm] = st_size
        assert syms["ddx_avail"] == 0x40
        code = bytearray(raw_bin.read_bytes())
        struct.pack_into("<IIIIIIII", code, 0x18,
                         syms["ddx_avail"], syms["ddx_get"], syms["ddx_set"], syms["ddx_commit"],
                         syms["ddx_cond"], len(ALIASES), syms["ddx_teardown"], syms["ddx_peer_sync"])
        ro_start = syms["__rodata_start"]
        audit_code_isa(bytes(code[0x40:ro_start]), 0x40, "ddx_badpixel PIC .text", forbid_adrp=True)
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0, gsz = syms["ddx_get"], sym_sz["ddx_get"]
        bad_get = [f"{i.mnemonic} {i.op_str}" for i in md.disasm(bytes(code[g0:g0+gsz]), g0)
                   if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_get, f"ddx_get() must be lock-free: {bad_get}"
        for off in range(ro_start, len(code) - 3, 4):
            w, = struct.unpack_from("<I", code, off)
            assert w not in FORBIDDEN_NVRAM_U32 and (w & 0xFFFF0000) != 0x02CF0000
        block = bytes(code)
        print(f"  Capstone PIC audit PASSED: 0 ADRP, 0 LSE, 0 FP/SIMD, 0 NVRAM, lock-free ddx_get ({gsz} B), block={len(block)} B")

        # 4. Emit expected_pb_ddx_badpixel_c2_v1.h
        off_of = {"cond": syms["ddx_cond"], "get": syms["ddx_get"], "set": syms["ddx_set"],
                  "commit": syms["ddx_commit"], "avail": syms["ddx_avail"]}
        pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]
        blk_sha = hashlib.sha256(block).hexdigest()
        app_sha = hashlib.sha256(appfw.buf).hexdigest()
        out = [
            f"/* Generated by build_ddx_badpixel_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, appFw.so {app_sha[:16]}...). */",
            f'#define PB_DESIGN "{DESIGN}"',
            '#define PB_LIB "appFw.so"',
            f"#define PB_N_S0 {len(pb_s0)}",
            f"#define PB_N_DS {len(pb_ds)}",
            f"#define PB_N_PTR {len(pb_ptr)}",
            "#define PB_N_TREE 0",
            "#define PB_MAX 128",
            f"static const struct pb_site pb_s0[{len(pb_s0)}] = {{",
        ]
        for va, k, ob, nb in pb_s0:
            out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
        out.append("};")
        out.append(f"static const struct pb_site pb_ds[{len(pb_ds)}] = {{")
        for va, k, ob, nb, _ in pb_ds:
            out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
        out.append("};")
        out.append(f"static const volatile u32 pb_ds_foff[{len(pb_ds)}] = {{ " + ", ".join(f"0x{e[4]:x}" for e in pb_ds) + " };")
        out.append(f"static const struct pb_ptr pb_ptr[{len(pb_ptr)}] = {{")
        for va, foff, old_t, bo in pb_ptr:
            out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{old_t:x}, 0x{bo:x} }},")
        out.append("};")
        out.append(f"#define PB_BLOCK_BYTES {len(block)}UL")
        out.append(f"static const u8 pb_block[{len(block)}] = {{ /* sha256 {blk_sha[:16]} */")
        for i in range(0, len(block), 16):
            out.append("    " + hx(block[i : i + 16]) + ",")
        out.append("};")
        hdr_path = OUT_DIR / f"expected_pb_{DESIGN}.h"
        hdr_path.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")

        # 5. Build Levels 36/37/38 .so
        pins = {}
        for lv in (36, 37, 38):
            so_path = OUT_DIR / f"libJit_c2_level{lv}_{DESIGN}.so"
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
                 "-mgeneral-regs-only", "-mno-implicit-float", "-mno-outline-atomics",
                 "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
                 "-shared", "-nostdlib", "-ffreestanding", "-fno-builtin", "-Oz", "-fno-plt", "-fno-stack-protector",
                 "-fno-asynchronous-unwind-tables", "-fvisibility=hidden",
                 "-Wall", "-Wextra", "-Werror", f"-DLEVEL={lv}",
                 f'-DPB_H="{hdr_path.resolve().as_posix()}"',
                 "-Wl,--soname=libJit.so", "-Wl,--gc-sections", "-Wl,-s", "-Wl,--build-id=none",
                 str(td / "ddx_badpixel_loader.c"), "-o", str(so_path)])
            audit_so(so_path, lv, block)
            raw = so_path.read_bytes()
            sha = hashlib.sha256(raw).hexdigest()
            pins[lv] = (sha, len(raw))
            print(f"  Built {so_path.name}: {len(raw):5d} B (headroom {SO_SIZE_CAP - len(raw):5d} B), SHA256={sha}")

        # 6. c2_level_run --selftest x 3
        if not _paths.skip_builder_selftest():
            if str(KIT_CT6) not in sys.path: sys.path.insert(0, str(KIT_CT6))
            spec = importlib.util.spec_from_file_location("c2_level_run", str(KIT_CT6 / "c2_level_run.py"))
            mod = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(mod)
            for lv, (sha, _) in pins.items(): mod.PINS[(lv, DESIGN)] = sha
            mod.install()
            for lv, (sha, _) in sorted(pins.items()):
                so_bytes = (OUT_DIR / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
                mod.R.LIB_SHA256 = sha
                done = mod.R.selftest(so_bytes)
                assert len(done) == 36, f"Level {lv} selftest {len(done)} != 36"
                print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")

        # 7. Layer-1 QEMU Coexistence Smoke (L36 -> L37 -> pb_callbacks -> menu_walker -> L38 clean put-back!)
        if not _paths.skip_qemu():
            if str(BENCH_DIR) not in sys.path: sys.path.insert(0, str(BENCH_DIR))
            import layer1_qemu_harness as L1  # type: ignore
            kit_c2 = KIT_CT6 / "helper_c2"
            kit_h  = KIT_CT6 / "helper"
            kit_pp = KIT_CT6 / "helper_pp"
            apply_steps = [
                {"level": 19, "design": "cinema_lab_c2_v1",       "so_path": kit_c2 / "libJit_c2_level19_cinema_lab_c2_v1.so"},
                {"level": 37, "design": DESIGN,                   "so_path": OUT_DIR / f"libJit_c2_level37_{DESIGN}.so"},
                {"level": 37, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level37_cinema_lab_label_c2_v1.so"},
            ]
            check36_steps = [
                {"level": 36, "design": s["design"], "so_path": s["so_path"].parent / f"libJit_c2_level36_{s['design']}.so"}
                for s in apply_steps if s["level"] == 37
            ]
            putback_steps = [
                {"level": {37: 38, 19: 20}[st["level"]], "design": st["design"],
                 "so_path": st["so_path"].parent / f"libJit_c2_level{38 if st['level'] == 37 else 20}_{st['design']}.so"}
                for st in reversed(apply_steps)
            ]
            l1_rep = L1.run_layer1_smoke(
                apply_steps=apply_steps,
                check36_steps=check36_steps,
                putback_steps=putback_steps,
                extra_header_dirs=(OUT_DIR, kit_h, kit_pp),
                test_reapply=True,
                run_menu_walker=True,
            )
            mw  = l1_rep.get("menu_walker", {})
            mlb = l1_rep.get("menu_list_bounds", {})
            lrl = l1_rep.get("live_leaf_row_leaks", {})
            pc  = l1_rep.get("putback_clean", {})
            cbs = l1_rep.get("pb_callbacks", [])
            ap_ok = all(s.get("ok") and s.get("reapply_ok") for s in l1_rep.get("apply_steps", []))
            c36_ok = all(s.get("ok") for s in l1_rep.get("check36_steps", []))
            pb_ok = all(s.get("ok") for s in l1_rep.get("putback_steps", []))
            ddx_cb = [c for c in cbs if int(c.get("didx", "0"), 16) == LEAF_DIDX]
            print(f"  [LAYER-1 QEMU] apply_ok={ap_ok} check36_ok={c36_ok} putback_ok={pb_ok} "
                  f"menu_walker.ok={mw.get('ok')} (leaves={mw.get('leaves_walked')}, rows={mw.get('leaf_rows_walked')}) "
                  f"bounds={mlb.get('ok')} leaks={len(lrl.get('leaks', []))} "
                  f"putback={pc.get('steps_ok')}/{pc.get('steps')} appfw_restored={pc.get('appfw_text_restored')} cp_diff={pc.get('cp_diff_bytes')} B")
            print(f"  [LAYER-1 QEMU] ddx_cb={ddx_cb}")
            assert ap_ok and c36_ok and pb_ok and mw.get("ok") and mlb.get("ok") and lrl.get("ok"), (
                f"Layer-1 QEMU failed: {json.dumps(l1_rep, indent=2)}"
            )
            assert pc.get("appfw_text_restored") is True and pc.get("cp_diff_bytes") == 0
            assert len(ddx_cb) == 1 and ddx_cb[0].get("leaf_title_runtime") is True and ddx_cb[0].get("row_runtime_labels") == len(ALIASES), (
                f"DDX runtime labels check failed: {ddx_cb}"
            )
            assert ddx_cb[0].get("initial_raw") == 0 and ddx_cb[0].get("avail_stills") == 0 and ddx_cb[0].get("avail_playback") == 1, (
                f"DDX avail/get ABI check failed: {ddx_cb}"
            )

        manifest = {
            "design": DESIGN, "magic": f"0x{MAGIC:08x}", "leaf_va": f"0x{LEAF_VA:08x}",
            "didx": f"0x{LEAF_DIDX:04x}", "grp": LEAF_GRP, "sid": f"0x{LEAF_SID:04x}",
            "aliases": ALIASES, "ux_src": 34, "rx_cave_bytes": 0, "nvram_writes": 0,
            "cp_ddx_addrs": {
                "db0_factory": "0x01871D28", "db1_user": "0x01873E18",
                "valid_flag": "0x01871A08", "disable_flag": "0x01B04715", "gen_u16": "0x01AA9F8E",
                "sram_l": "0xFF0B0000 (192 KB)", "sram_r": "0xFF000000 (128 KB)",
            },
            "e_teardown_off": "0x0030", "e_peer_sync_off": "0x0034",
            "pic_block_bytes": len(block), "pic_block_sha256": blk_sha,
            "levels": {str(lv): {"bytes": sz, "sha256": sha} for lv, (sha, sz) in pins.items()},
        }
        (OUT_DIR / f"{DESIGN}_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        print(f"=== {DESIGN} COMPLETE ===")


if __name__ == "__main__":
    main()
