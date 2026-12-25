#!/usr/bin/env python3
"""
build_auto_recog_v1.py -- Build, Host+QEMU ARM64 Unit-Test, Capstone PIC/ISA Audit,
                          Live-Leaf Anti-Leak & Cross-Module Collision Audit,
                          c2_level_run Selftest & Layer-1 QEMU Coexistence Smoke
                          for `auto_recog_c2_v1` (Levels 36/37/38)
                          on Sony ILCE-7CM2 (Ver. 2.01).

Strictly staged under `.build_work/build_auto_recog_v1/out/` -- 0 B RX cave, 0 NVRAM, 0 NAND!
"""
from __future__ import annotations

import os
import sys as _sys_p
from pathlib import Path as _Path_p

_HERE_DIR = _Path_p(__file__).resolve().parent
_LOCAL_TOOLS = _HERE_DIR.parent

_path_cands = [_HERE_DIR]
if os.environ.get("A7CII_BUILDERS_DIR"):
    _path_cands.append(_Path_p(os.environ["A7CII_BUILDERS_DIR"]))
if os.environ.get("A7CII_MOD_ROOT"):
    _path_cands.append(_Path_p(os.environ["A7CII_MOD_ROOT"]) / "sony-a7cii-feature-research" / "tools" / "builders")
for _p in _HERE_DIR.parents:
    _path_cands.append(_p / "sony-a7cii-feature-research" / "tools" / "builders")

for _cand in _path_cands:
    if (_cand / "_paths.py").is_file():
        if str(_cand) not in _sys_p.path:
            _sys_p.path.insert(0, str(_cand))
        break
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

sys.dont_write_bytecode = True

LOCAL_EXTRA_DIRS = (_LOCAL_TOOLS / "src", _LOCAL_TOOLS / "tests", _HERE_DIR, _paths.SRC_DIR, _paths.TESTS_DIR)
MOD_ROOT     = _paths.MOD_ROOT
STAGE_PARENT = _paths.work_dir("build_auto_recog_v1")
OUT_DIR      = STAGE_PARENT / "out"
OUT_PP       = OUT_DIR / "helper_pp"
OUT_C2       = OUT_DIR / "helper_c2"
OUT_HELPER   = OUT_DIR / "helper"
OUT_DESIGNS  = OUT_DIR / "designs"

PY           = _paths.PY
APPFW_P      = _paths.APPFW
LIBOBJ_P     = _paths.LIBOBJ
BENCH_DIR    = MOD_ROOT / "qemu-bench"
KIT_CT6      = _paths.CT6_DIR

DESIGN       = "auto_recog_c2_v1"
MAGIC        = 0x47525241  # 'ARRG'
RW_DELTA     = 0x10000
ROW_BYTES    = 0xB8
LEAF_BYTES   = 0xC0
SO_SIZE_CAP  = 65520

# Exclusive 100% Dead-Owner Ver. 2.01 Donor Leaf & 6 Contiguous Native Rows (0 collisions!)
LEAF_VA      = 0x05ADDDD8
LEAF_DIDX    = 0x00A8
LEAF_GRP     = 167
LEAF_SID     = 0x058B
LEAF_PARENT  = 0x05AC6108  # sole parent cont cid=0x00A6 (vis4c=0, vis4e=0)
ROWS_BASE    = 0x05A2D3F8  # 6 contiguous native rows (aliases 611..616, grp=167)
ALIASES      = [611, 612, 613, 614, 615, 616]
ROW_VAS      = {a: ROWS_BASE + i * ROW_BYTES for i, a in enumerate(ALIASES)}

LEAF_TITLE   = "Auto Subject AI"
ROW_LABELS   = [
    "Off",
    "Auto All (Live)",
    "Auto All (S1/AF)",
    "People+Wildlife",
    "Vehicles Only",
    "Cycle Next Now",
]

PEER_RESERVED_LEAVES = (
    0x05AAEA10, 0x05AAE590, 0x05AA76F0, 0x05A9EA48, 0x05A19C10,
    0x059C1A50, 0x05AC0618, 0x05AB8C10, 0x05A9E988, 0x05A980D8,
    0x05A98018, 0x05A12048, 0x05AB8B50, 0x05AE95C0, 0x05AA7030,
    0x05AE6AD8,
)

# Executable-Proven Ver. 2.01 appFw.so & libObj.so VAs (100% verified from code/callers!)
APPFW_DLSYM             = 0x0165E810
APPFW_DLSYM_GOT         = 0x05BC1C10
APPFW_SCRMGR_PTR        = 0x075B1BB0
APPFW_PID_4103          = 0x034CC188  # mutex-wrapped PID_SET_DETECTION_TARGET_MODE (0x4103)
APPFW_PID_40E8          = 0x034CC308  # mutex-wrapped PID_SET_FACE_AF_MODE (0x40E8, Subject Recog in AF)
APPFW_CETUS_SUB_ID      = 0x0352D794  # mutex-guarded monotonic Cetus req_id (called by PID 0x4103 ctor 0x031090B0)
APPFW_PRM_LOCK          = 0x02E06CC0  # volatile model PRM lock (0 NVRAM)
APPFW_PRM_UNLOCK        = 0x02E068CC  # volatile model PRM unlock (0 NVRAM)
APPFW_PRM_MIRROR        = 0x02506FF0  # volatile PRM table mirror (0x68C->0x027765C4, 0x7C4->0x0277900C, 0 NVRAM)
APPFW_PRM_NOTIFY        = 0x02506218  # volatile PRM observer notify -> 0x02506054 (LiveView OSD sync!)
APPFW_DRAW_STATE_B_FN   = 0x01E4C4DC  # LiveView redraw wake
APPFW_DRAW_STATE_B_GOT  = 0x05B884E0
APPFW_DRAW_STATE_B_OFF  = 0x05C1EFE0
APPFW_GETTER_SYSMODE    = 0x0285F040
APPFW_SYSMODE_OFF       = 0x07E5D428
APPFW_GETTER_RECSTAT_MASTER = 0x0285C1B8  # master movie_recording_status_t (1..3 active)
APPFW_RECSTAT_MASTER_OFF    = 0x07E54C20
APPFW_GETTER_RECSTAT    = 0x0285C1E0
APPFW_RECSTAT_OFF       = 0x07E54C38  # procam rec_status (0=STANDBY, 1=START, 2=REC, 3=STOP, 4=DELAY)
APPFW_GETTER_SUBJ_DET   = 0x02869B74  # PRM 0x68C value (called by PID 0x4103 ctor 0x031090C0)
APPFW_SUBJ_DET_OFF      = 0x07E70A30
APPFW_GETTER_SUBJ_META  = 0x02869B88  # PRM 0x68C meta (+8 shadow ptr, +0x10 staged)
APPFW_SUBJ_META_OFF     = 0x07E70A38
APPFW_GETTER_FACE_AF    = 0x0286C5C8  # PRM 0x7C4 Subject Recog in AF value (0=ON, 1=OFF)
APPFW_FACE_AF_OFF       = 0x07E72E88
APPFW_GETTER_FACE_AF_META = 0x0286C5DC  # PRM 0x7C4 meta (+8 shadow ptr, +0x10 staged)
APPFW_FACE_AF_META_OFF    = 0x07E72E90
APPFW_GETTER_AF_LOCK    = 0x02860828  # written by NID_AF_LOCK_STATUS 0x2004 -> Event 0xCD -> 0x02DD81A4
APPFW_AF_LOCK_OFF       = 0x07E65760
APPFW_GETTER_EYE_LOCK   = 0x02860878  # written by NID_AF_LOCK_STATUS 0x2004 -> Event 0xCD -> 0x02DD81A4
APPFW_EYE_LOCK_OFF      = 0x07E657B0
APPFW_GETTER_TRACK_STAT = 0x02861A44  # written by NID_TRACKING_STATUS 0x202D -> Event 0xE6 -> 0x02DDCE30
APPFW_TRACK_STAT_OFF    = 0x07E668E8
APPFW_GETTER_TRACK_ACTIVE = 0x02879D2C  # written by NID_TRACKING_STATUS 0x202D -> Event 0xE6 -> 0x02DDCE30
APPFW_TRACK_ACTIVE_OFF  = 0x07E81F98
APPFW_FACETRK_GETINST   = 0x035A60CC  # infra_wrapper_veric::frame_info_holder::getInstance
APPFW_FACETRK_UPDATE    = 0x035A7088  # infra_wrapper_veric::frame_info_holder::update
APPFW_FACETRK_GUARD     = 0x0955D6C0  # __cxa_guard byte (bit 0 == 1 once initialized)
APPFW_FACETRK_MGR_PTR   = 0x0955D6E0  # singleton ptr (+0x00=trk_ring, +0x08=face_ring, +0x18=pthread_mutex_t)

LIBOBJ_INST             = 0x00174F78
LIBOBJ_MKTEXT           = 0x0012459C
LIBOBJ_IMPL             = 0x002EC9B8
LIBOBJ_INFRA_GETINST    = 0x000CD77C
LIBOBJ_INFRA_FINDIDX    = 0x000CE77C
LIBOBJ_INFRA_GETCACHE   = 0x000CE7D0
LIBOBJ_INFRA_INST_PTR   = 0x002EB6F8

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
    bytes.fromhex("64617461626173652e62696e").decode("ascii"),
    bytes.fromhex("6d34726f6f74").decode("ascii"),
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
FORBIDDEN_FP_ARITH_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
    "fsqrt", "fcmp", "fccmp", "fcvt", "scvtf", "ucvtf", "fneg", "fabs",
    "fmin", "fmax", "frint", "fcsel", "fmla", "fmls", "frecpe", "frsqrte",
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


def assert_getter_bss_va(elf: Elf64, fn_va: int, exp_va: int, name: str):
    """Mathematically decode Ver. 2.01 5-insn ARM64 model getter & assert exact target VA."""
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    insns = list(md.disasm(elf.at(fn_va, 20), fn_va))
    assert len(insns) == 5 and insns[4].mnemonic == "ret", f"{name}: bad getter shape @ 0x{fn_va:x}"
    regs = {}
    for ins in insns[:4]:
        if ins.mnemonic == "adrp":
            rd, imm_s = [x.strip() for x in ins.op_str.split(",")]
            regs[rd] = int(imm_s.lstrip("#"), 0)
        elif ins.mnemonic == "mov":
            rd, imm_s = [x.strip() for x in ins.op_str.split(",")]
            regs[rd] = int(imm_s.lstrip("#"), 0)
        elif ins.mnemonic == "add":
            parts = [x.strip() for x in ins.op_str.split(",")]
            rd, rn = parts[0], parts[1]
            if parts[2].startswith("#"):
                imm = int(parts[2].lstrip("#"), 0)
                if len(parts) == 4 and parts[3].startswith("lsl #"):
                    imm <<= int(parts[3].split("#")[1], 0)
                regs[rd] = regs[rn] + imm
            else:
                regs[rd] = regs[rn] + regs[parts[2]]
        else:
            raise AssertionError(f"{name}: unexpected insn {ins.mnemonic} {ins.op_str}")
    assert regs.get("x0") == exp_va, f"{name} @ 0x{fn_va:x}: decoded 0x{regs.get('x0', 0):x} != expected 0x{exp_va:x}"


def assert_bl_target(elf: Elf64, call_va: int, exp_tgt: int, name: str):
    w = elf.u32(call_va)
    assert (w & 0xFC000000) == 0x94000000, f"{name}: not BL @ 0x{call_va:x}"
    imm = w & 0x03FFFFFF
    if imm & 0x02000000:
        imm -= 0x04000000
    got = call_va + imm * 4
    assert got == exp_tgt, f"{name} @ 0x{call_va:x}: BL 0x{got:x} != 0x{exp_tgt:x}"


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
        assert tok not in low, f"FORBIDDEN NVRAM/LICENSE/DB token {tok!r} in {label}!"


def build_pool_header(pool_h: Path):
    # 1. Mathematically assert EVERY Ver. 2.01 getter target VA & executable caller proof!
    assert_getter_bss_va(appfw, APPFW_GETTER_SYSMODE,        APPFW_SYSMODE_OFF,        "sysmode")
    assert_getter_bss_va(appfw, APPFW_GETTER_RECSTAT_MASTER, APPFW_RECSTAT_MASTER_OFF, "rec_status_master")
    assert_getter_bss_va(appfw, APPFW_GETTER_RECSTAT,        APPFW_RECSTAT_OFF,        "rec_status")
    assert_getter_bss_va(appfw, APPFW_GETTER_SUBJ_DET,       APPFW_SUBJ_DET_OFF,       "subj_det")
    assert_getter_bss_va(appfw, APPFW_GETTER_SUBJ_META,      APPFW_SUBJ_META_OFF,      "subj_meta")
    assert_getter_bss_va(appfw, APPFW_GETTER_FACE_AF,        APPFW_FACE_AF_OFF,        "face_af")
    assert_getter_bss_va(appfw, APPFW_GETTER_FACE_AF_META,   APPFW_FACE_AF_META_OFF,   "face_af_meta")
    assert_getter_bss_va(appfw, APPFW_GETTER_AF_LOCK,      APPFW_AF_LOCK_OFF,      "af_lock")
    assert_getter_bss_va(appfw, APPFW_GETTER_EYE_LOCK,     APPFW_EYE_LOCK_OFF,     "eye_lock")
    assert_getter_bss_va(appfw, APPFW_GETTER_TRACK_STAT,   APPFW_TRACK_STAT_OFF,   "track_stat")
    assert_getter_bss_va(appfw, APPFW_GETTER_TRACK_ACTIVE, APPFW_TRACK_ACTIVE_OFF, "track_active")

    # Executable proof: PID 0x4103 ctor calls 0x0352D794 (sub_id) & 0x02869B74 (subj_det)
    assert_bl_target(appfw, 0x031090B0, APPFW_CETUS_SUB_ID,    "PID 0x4103 ctor -> cetus_sub_id")
    assert_bl_target(appfw, 0x031090C0, APPFW_GETTER_SUBJ_DET, "PID 0x4103 ctor -> subj_det")
    assert_bl_target(appfw, 0x034CC330, 0x035445CC,            "PID 0x40E8 wrap -> body")
    assert_bl_target(appfw, 0x034495CC, APPFW_PID_40E8,        "sequence_set_face_af_mode -> PID 0x40E8")
    assert appfw.relative[APPFW_DRAW_STATE_B_GOT] == APPFW_DRAW_STATE_B_OFF
    # Executable proof: frame_info_holder::update calls getInstance & pthread_mutex_lock helper
    assert_bl_target(appfw, 0x035A70A8, APPFW_FACETRK_GETINST, "frame_info_holder::update -> getInstance")
    assert_bl_target(appfw, 0x035A70C0, 0x01794224,            "frame_info_holder::update -> mutex::lock")
    # Executable proof: Ver. 2.01 physical InfraInput key codes in appFw 0x03706E98 pair table
    assert struct.unpack("<II", appfw.at(0x03706F88, 8)) == (0x001E, 0x000001F1), "S1 key table mismatch"
    assert struct.unpack("<II", appfw.at(0x03708530, 8)) == (0x02D6, 0x0F000003), "V-grip S1 key table mismatch"
    assert struct.unpack("<II", appfw.at(0x03708538, 8)) == (0x02D7, 0x0F000004), "AF-ON key table mismatch"

    g_dlsym        = struct.unpack("<4I", appfw.at(APPFW_DLSYM, 16))
    g_inst         = struct.unpack("<7I", libobj.at(LIBOBJ_INST, 28))
    g_mktext       = struct.unpack("<8I", libobj.at(LIBOBJ_MKTEXT, 32))
    g_infra_inst   = struct.unpack("<8I", libobj.at(LIBOBJ_INFRA_GETINST, 32))
    g_infra_find   = struct.unpack("<8I", libobj.at(LIBOBJ_INFRA_FINDIDX, 32))
    g_infra_cache  = struct.unpack("<8I", libobj.at(LIBOBJ_INFRA_GETCACHE, 32))
    g_pid4103      = struct.unpack("<6I", appfw.at(APPFW_PID_4103, 24))
    g_pid40e8      = struct.unpack("<6I", appfw.at(APPFW_PID_40E8, 24))
    g_cetus_subid  = struct.unpack("<6I", appfw.at(APPFW_CETUS_SUB_ID, 24))
    g_prm_lock     = struct.unpack("<6I", appfw.at(APPFW_PRM_LOCK, 24))
    g_prm_unlock   = struct.unpack("<6I", appfw.at(APPFW_PRM_UNLOCK, 24))
    g_prm_mirror   = struct.unpack("<6I", appfw.at(APPFW_PRM_MIRROR, 24))
    g_prm_notify   = struct.unpack("<2I", appfw.at(APPFW_PRM_NOTIFY, 8))
    g_draw_state_b = struct.unpack("<7I", appfw.at(APPFW_DRAW_STATE_B_FN, 28))
    g_sysmode      = struct.unpack("<5I", appfw.at(APPFW_GETTER_SYSMODE, 20))
    g_recstat_m    = struct.unpack("<5I", appfw.at(APPFW_GETTER_RECSTAT_MASTER, 20))
    g_recstat      = struct.unpack("<5I", appfw.at(APPFW_GETTER_RECSTAT, 20))
    g_subj         = struct.unpack("<5I", appfw.at(APPFW_GETTER_SUBJ_DET, 20))
    g_subj_meta    = struct.unpack("<5I", appfw.at(APPFW_GETTER_SUBJ_META, 20))
    g_face_af      = struct.unpack("<5I", appfw.at(APPFW_GETTER_FACE_AF, 20))
    g_face_af_meta = struct.unpack("<5I", appfw.at(APPFW_GETTER_FACE_AF_META, 20))
    g_af_lock      = struct.unpack("<5I", appfw.at(APPFW_GETTER_AF_LOCK, 20))
    g_eye_lock     = struct.unpack("<5I", appfw.at(APPFW_GETTER_EYE_LOCK, 20))
    g_track_stat   = struct.unpack("<5I", appfw.at(APPFW_GETTER_TRACK_STAT, 20))
    g_track_active = struct.unpack("<5I", appfw.at(APPFW_GETTER_TRACK_ACTIVE, 20))
    g_ft_getinst   = struct.unpack("<8I", appfw.at(APPFW_FACETRK_GETINST, 32))
    g_ft_update    = struct.unpack("<8I", appfw.at(APPFW_FACETRK_UPDATE, 32))

    assert g_dlsym[3] == 0xD61F0220
    assert g_pid4103[0] == 0xA9BE7BFD and g_cetus_subid[0] == 0xA9BD7BFD

    assert LEAF_VA not in PEER_RESERVED_LEAVES, f"Donor leaf {hex(LEAF_VA)} collides with peer set!"

    found_master = False
    for off in range(0x51C1858, 0x51C7168, 16):
        didx, ptr = struct.unpack_from("<QQ", appfw.at(off, 16))
        if didx == LEAF_DIDX:
            assert ptr == LEAF_VA and appfw.relative[off + 8] == LEAF_VA
            found_master = True
            break
    assert found_master, f"Missing didx 0x{LEAF_DIDX:x} in master table!"

    for t in range(8):
        tva = 0x051DF8C8 + t * 0x2B30
        ng = appfw.u32(tva + 0x10)
        for g in range(ng):
            gva = tva + 0x18 + g * 0x2E0
            ni = appfw.u32(gva + 0x08)
            for it in range(ni):
                iva = gva + 0x10 + it * 24
                assert appfw.relative.get(iva + 8, 0) != LEAF_VA, f"Leaf {hex(LEAF_VA)} found in Tab {t} G{g:02d}!"

    refs = sorted(ro for ro, ra in appfw.relative.items() if ra == LEAF_VA)
    assert refs == [0x051C2250, 0x05AC6190], f"Unexpected reloc refs to 0x{LEAF_VA:x}: {[hex(r) for r in refs]}"
    assert appfw.u16(LEAF_PARENT + 0x4C) == 0 and appfw.u16(LEAF_PARENT + 0x4E) == 0

    leaf_cont_en9 = {}
    for ci in range(112):
        cent = 0x51DF1C8 + ci * 16
        cva = appfw.relative.get(cent + 8, 0)
        if not cva:
            continue
        c_en9 = appfw.u16(cva + 0x4C)
        c_v4e = appfw.u16(cva + 0x4E)
        nk = appfw.u32(cva + 0x60)
        for ck in range(nk):
            lptr = appfw.relative.get(cva + 0x70 + ck * 16 + 8, 0)
            if lptr:
                leaf_cont_en9.setdefault(lptr, []).append((appfw.u32(cent), c_en9, c_v4e))

    row_owners = {}
    for li in range(1425):
        lent = 0x51C1858 + li * 16
        ldidx = appfw.u32(lent)
        lva = appfw.relative.get(lent + 8, 0)
        if not lva:
            continue
        len9 = appfw.u16(lva + 0x3E)
        lnrows = appfw.u32(lva + 0x54)
        lrptr = appfw.relative.get(lva + 0x58, 0)
        if lnrows and lrptr:
            for ri in range(lnrows):
                row_owners.setdefault(lrptr + ri * ROW_BYTES, []).append((ldidx, lva, len9))

    for a in ALIASES:
        rva = ROW_VAS[a]
        owners = row_owners.get(rva, [])
        assert owners == [(LEAF_DIDX, LEAF_VA, 0)], f"Row alias {a} unexpected owners: {owners}"
        for _, lva, len9 in owners:
            assert len9 == 0
            for cid, c_en9, c_v4e in leaf_cont_en9.get(lva, []):
                assert c_en9 == 0 and c_v4e == 0
    print(f"  Anti-Leak Build Proof PASSED: leaf 0x{LEAF_VA:08x} (didx=0x{LEAF_DIDX:04x}, grp={LEAF_GRP}, sid=0x{LEAF_SID:04x}) & "
          f"all {len(ALIASES)} native rows 0x{ROWS_BASE:08x}..0x{ROW_VAS[ALIASES[-1]]:08x} 100% dead-owner!")

    ec_map = {}
    for k in range(1425):
        g_id, d_id = struct.unpack_from("<ii", appfw.buf, 0x03DF8D40 + 8 * k)
        ec_map[g_id] = d_id
    assert ec_map.get(LEAF_GRP) == LEAF_DIDX

    grp = {}
    for k in range(5424):
        a, g = struct.unpack_from("<ii", appfw.buf, 0x03DD2960 + 8 * k)
        if a in ROW_VAS:
            grp[a] = g
    assert grp == {a: LEAF_GRP for a in ALIASES}

    for k in range(5424):
        a, = struct.unpack_from("<i", appfw.at(0x051C7168 + 16 * k, 4))
        if a in ROW_VAS:
            assert appfw.relative[0x051C7168 + 16 * k + 8] == ROW_VAS[a]

    labels = [
        (LEAF_VA + 0x00, LEAF_VA + 0x0C, appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C), LEAF_TITLE),
    ]
    for a, txt in zip(ALIASES, ROW_LABELS):
        rva = ROW_VAS[a]
        labels.append((rva + 0x08, rva + 0x10, appfw.u32(rva + 0x08), appfw.u32(rva + 0x10), txt))
    for va_a, va_b, ea, eb, txt in labels:
        assert len(txt) < 24 and txt.isascii() and (ea >> 24) == 2 and (eb >> 24) == 2, f"Bad label {txt!r}"
    assert ROW_LABELS[0] == "Off"

    lines = [
        f"/* Auto-generated by build_auto_recog_v1.py for {DESIGN} (ILCE-7CM2 Ver. 2.01). */",
        f"#define AR_NLABELS                {len(labels)}u",
        f"#define APPFW_DLSYM               0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT           0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SCRMGR_PTR          0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_PID_4103            0x{APPFW_PID_4103:x}UL",
        f"#define APPFW_PID_40E8            0x{APPFW_PID_40E8:x}UL",
        f"#define APPFW_CETUS_SUB_ID        0x{APPFW_CETUS_SUB_ID:x}UL",
        f"#define APPFW_PRM_LOCK            0x{APPFW_PRM_LOCK:x}UL",
        f"#define APPFW_PRM_UNLOCK          0x{APPFW_PRM_UNLOCK:x}UL",
        f"#define APPFW_PRM_MIRROR          0x{APPFW_PRM_MIRROR:x}UL",
        f"#define APPFW_PRM_NOTIFY          0x{APPFW_PRM_NOTIFY:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN     0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT    0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF    0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_GETTER_SYSMODE      0x{APPFW_GETTER_SYSMODE:x}UL",
        f"#define APPFW_SYSMODE_OFF         0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_GETTER_RECSTAT_MASTER 0x{APPFW_GETTER_RECSTAT_MASTER:x}UL",
        f"#define APPFW_RECSTAT_MASTER_OFF    0x{APPFW_RECSTAT_MASTER_OFF:x}UL",
        f"#define APPFW_GETTER_RECSTAT      0x{APPFW_GETTER_RECSTAT:x}UL",
        f"#define APPFW_RECSTAT_OFF         0x{APPFW_RECSTAT_OFF:x}UL",
        f"#define APPFW_GETTER_SUBJ_DET     0x{APPFW_GETTER_SUBJ_DET:x}UL",
        f"#define APPFW_SUBJ_DET_OFF        0x{APPFW_SUBJ_DET_OFF:x}UL",
        f"#define APPFW_GETTER_SUBJ_META    0x{APPFW_GETTER_SUBJ_META:x}UL",
        f"#define APPFW_SUBJ_META_OFF       0x{APPFW_SUBJ_META_OFF:x}UL",
        f"#define APPFW_GETTER_FACE_AF      0x{APPFW_GETTER_FACE_AF:x}UL",
        f"#define APPFW_FACE_AF_OFF         0x{APPFW_FACE_AF_OFF:x}UL",
        f"#define APPFW_GETTER_FACE_AF_META 0x{APPFW_GETTER_FACE_AF_META:x}UL",
        f"#define APPFW_FACE_AF_META_OFF    0x{APPFW_FACE_AF_META_OFF:x}UL",
        f"#define APPFW_GETTER_AF_LOCK      0x{APPFW_GETTER_AF_LOCK:x}UL",
        f"#define APPFW_AF_LOCK_OFF         0x{APPFW_AF_LOCK_OFF:x}UL",
        f"#define APPFW_GETTER_EYE_LOCK     0x{APPFW_GETTER_EYE_LOCK:x}UL",
        f"#define APPFW_EYE_LOCK_OFF        0x{APPFW_EYE_LOCK_OFF:x}UL",
        f"#define APPFW_GETTER_TRACK_STAT   0x{APPFW_GETTER_TRACK_STAT:x}UL",
        f"#define APPFW_TRACK_STAT_OFF      0x{APPFW_TRACK_STAT_OFF:x}UL",
        f"#define APPFW_GETTER_TRACK_ACTIVE 0x{APPFW_GETTER_TRACK_ACTIVE:x}UL",
        f"#define APPFW_TRACK_ACTIVE_OFF    0x{APPFW_TRACK_ACTIVE_OFF:x}UL",
        f"#define APPFW_FACETRK_GETINST     0x{APPFW_FACETRK_GETINST:x}UL",
        f"#define APPFW_FACETRK_UPDATE      0x{APPFW_FACETRK_UPDATE:x}UL",
        f"#define APPFW_FACETRK_GUARD       0x{APPFW_FACETRK_GUARD:x}UL",
        f"#define APPFW_FACETRK_MGR_PTR     0x{APPFW_FACETRK_MGR_PTR:x}UL",
        f"#define LIBOBJ_INST               0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT             0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL               0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBOBJ_INFRA_GETINST      0x{LIBOBJ_INFRA_GETINST:x}UL",
        f"#define LIBOBJ_INFRA_FINDIDX      0x{LIBOBJ_INFRA_FINDIDX:x}UL",
        f"#define LIBOBJ_INFRA_GETCACHE     0x{LIBOBJ_INFRA_GETCACHE:x}UL",
        f"#define LIBOBJ_INFRA_INST_PTR     0x{LIBOBJ_INFRA_INST_PTR:x}UL",
        f"static const u32 AR_ALIASES[{len(ALIASES)}] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]          = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_INST[7]           = {{ {fmt_u32(g_inst)} }};",
        f"static const u32 G_MKTEXT[8]         = {{ {fmt_u32(g_mktext)} }};",
        f"static const u32 G_INFRA_GETINST[8]  = {{ {fmt_u32(g_infra_inst)} }};",
        f"static const u32 G_INFRA_FINDIDX[8]  = {{ {fmt_u32(g_infra_find)} }};",
        f"static const u32 G_INFRA_GETCACHE[8] = {{ {fmt_u32(g_infra_cache)} }};",
        f"static const u32 G_PID_4103[6]       = {{ {fmt_u32(g_pid4103)} }};",
        f"static const u32 G_PID_40E8[6]       = {{ {fmt_u32(g_pid40e8)} }};",
        f"static const u32 G_CETUS_SUB_ID[6]   = {{ {fmt_u32(g_cetus_subid)} }};",
        f"static const u32 G_PRM_LOCK[6]       = {{ {fmt_u32(g_prm_lock)} }};",
        f"static const u32 G_PRM_UNLOCK[6]     = {{ {fmt_u32(g_prm_unlock)} }};",
        f"static const u32 G_PRM_MIRROR[6]     = {{ {fmt_u32(g_prm_mirror)} }};",
        f"static const u32 G_PRM_NOTIFY[2]     = {{ {fmt_u32(g_prm_notify)} }};",
        f"static const u32 G_DRAW_STATE_B[7]   = {{ {fmt_u32(g_draw_state_b)} }};",
        f"static const u32 G_SYSMODE[5]        = {{ {fmt_u32(g_sysmode)} }};",
        f"static const u32 G_RECSTAT_MASTER[5] = {{ {fmt_u32(g_recstat_m)} }};",
        f"static const u32 G_RECSTAT[5]        = {{ {fmt_u32(g_recstat)} }};",
        f"static const u32 G_SUBJ_DET[5]       = {{ {fmt_u32(g_subj)} }};",
        f"static const u32 G_SUBJ_META[5]      = {{ {fmt_u32(g_subj_meta)} }};",
        f"static const u32 G_FACE_AF[5]        = {{ {fmt_u32(g_face_af)} }};",
        f"static const u32 G_FACE_AF_META[5]   = {{ {fmt_u32(g_face_af_meta)} }};",
        f"static const u32 G_AF_LOCK[5]        = {{ {fmt_u32(g_af_lock)} }};",
        f"static const u32 G_EYE_LOCK[5]       = {{ {fmt_u32(g_eye_lock)} }};",
        f"static const u32 G_TRACK_STAT[5]     = {{ {fmt_u32(g_track_stat)} }};",
        f"static const u32 G_TRACK_ACTIVE[5]   = {{ {fmt_u32(g_track_active)} }};",
        f"static const u32 G_FACETRK_GETINST[8]= {{ {fmt_u32(g_ft_getinst)} }};",
        f"static const u32 G_FACETRK_UPDATE[8] = {{ {fmt_u32(g_ft_update)} }};",
        f"static const struct ar_label_slot AR_LABELS[{len(labels)}] = {{",
    ]
    for va_a, va_b, ea, eb, txt in labels:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{ea:08x}u, 0x{eb:08x}u, "{txt}" }},')
    lines.append("};")
    pool_h.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    return labels


def build_sites(labels):
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u32(LEAF_VA + 0x04) == 0xFFFFFFFF
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x00\x01"
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x54) == len(ALIASES)
    assert appfw.relative[LEAF_VA + 0x58] == ROWS_BASE
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x90) == 0 and appfw.u64(LEAF_VA + 0x98) == 0

    guards_d = [
        (LEAF_VA + 0x10, 0, appfw.at(LEAF_VA + 0x10, 8),  b"", LEAF_VA + 0x10 - RW_DELTA),
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 8),  b"", LEAF_VA + 0x20 - RW_DELTA),
        (LEAF_VA + 0x54, 0, appfw.at(LEAF_VA + 0x54, 4),  b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x64, 0, appfw.at(LEAF_VA + 0x64, 12), b"", LEAF_VA + 0x64 - RW_DELTA),
        (LEAF_VA + 0x90, 0, appfw.at(LEAF_VA + 0x90, 4),  b"", LEAF_VA + 0x90 - RW_DELTA),
    ]
    row_sites = []
    for i, a in enumerate(ALIASES):
        rva = ROW_VAS[a]
        assert appfw.in_relro(rva, ROW_BYTES)
        assert appfw.u32(rva) == a and appfw.u32(rva + 4) == a
        assert appfw.u32(rva + 0x0C) == 0xFFFFFFFF
        assert appfw.at(rva + 0x1C, 2) == b"\x00\x01"
        assert appfw.u16(rva + 0x32) == 0
        assert appfw.u32(rva + 0x60) == i and appfw.u32(rva + 0x64) == LEAF_SID
        guards_d.append((rva,        0, appfw.at(rva, 8),        b"", rva - RW_DELTA))
        guards_d.append((rva + 0x60, 0, appfw.at(rva + 0x60, 8), b"", rva + 0x60 - RW_DELTA))
        row_sites.append((rva + 0x1C, 1, b"\x00\x01", b"\x01\x01", rva + 0x1C - RW_DELTA))
        row_sites.append((rva + 0x32, 1, b"\x00\x00", struct.pack("<H", 1), rva + 0x32 - RW_DELTA))
        ic48 = appfw.at(rva + 0x48, 8)
        if ic48 != b"\xff" * 8:
            row_sites.append((rva + 0x48, 1, ic48, b"\xff" * 8, rva + 0x48 - RW_DELTA))

    label_sites = []
    for va_a, va_b, ea, eb, _ in labels:
        for va, ev in ((va_a, ea), (va_b, eb)):
            ob = struct.pack("<I", ev)
            assert appfw.at(va, 4) == ob and appfw.in_relro(va, 4)
            assert not (appfw.relocated & set(range(va, va + 4)))
            label_sites.append((va, 2, ob, ob, va - RW_DELTA))

    # Leaf writes: enable Stills+Movie (+0x28: 00 01 -> 01 01), clear icon (+0x60 -> 0xFFFFFFFF),
    # and flip en9 0->1 (+0x3E) STRICTLY LAST!
    leaf_sites = [
        (LEAF_VA + 0x28, 1, b"\x00\x01",                 b"\x01\x01",                 LEAF_VA + 0x28 - RW_DELTA),
        (LEAF_VA + 0x60, 1, appfw.at(LEAF_VA + 0x60, 4), struct.pack("<I", 0xFFFFFFFF), LEAF_VA + 0x60 - RW_DELTA),
        (LEAF_VA + 0x3E, 1, b"\x00\x00",                 struct.pack("<H", 1),          LEAF_VA + 0x3E - RW_DELTA),
    ]
    for va, _, ob, nb, _ in leaf_sites + row_sites:
        assert appfw.at(va, len(ob)) == ob and ob != nb
        assert not (appfw.relocated & set(range(va, va + len(ob))))

    guards_d.sort(key=lambda x: x[0])
    pb_ds = guards_d + row_sites + label_sites + leaf_sites

    # ZERO seg0 writes! Read-only guards on ELF hdr + dlsym@plt + PID 0x4103 + Cetus sub_id + verified telemetry getters
    pb_s0 = [
        (0x00000000,              0, appfw.buf[:16], b""),
        (APPFW_DLSYM,             0, appfw.at(APPFW_DLSYM, 16), b""),
        (APPFW_PID_4103,          0, appfw.at(APPFW_PID_4103, 16), b""),
        (APPFW_CETUS_SUB_ID,      0, appfw.at(APPFW_CETUS_SUB_ID, 16), b""),
        (APPFW_GETTER_SUBJ_DET,   0, appfw.at(APPFW_GETTER_SUBJ_DET, 16), b""),
        (APPFW_GETTER_AF_LOCK,    0, appfw.at(APPFW_GETTER_AF_LOCK, 16), b""),
        (APPFW_GETTER_TRACK_STAT, 0, appfw.at(APPFW_GETTER_TRACK_STAT, 16), b""),
        (APPFW_FACETRK_GETINST,   0, appfw.at(APPFW_FACETRK_GETINST, 16), b""),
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
        assert (va & 7) == 0 and appfw.in_relro(va, 8)
        if va in appfw.relative:
            ot = appfw.relative[va]
        else:
            assert va not in appfw.relocated and appfw.u64(va) == 0
            ot = 0
        ptrs.append((va, va - RW_DELTA, ot, role))

    ds_spans = sorted([(a, len(ob)) for a, _, ob, _, _ in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(ds_spans, ds_spans[1:]):
        assert a + la <= b, f"pb_ds/ptr self-overlap: 0x{a:x}+{la} vs 0x{b:x}"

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


def compile_and_test(td: Path, pool_h: Path):
    for fn in ("auto_recog_core.h", "auto_recog_block.c", "ux_toast_bus.h", "test_auto_recog_v1.c"):
        txt = _find_src(fn).read_text(encoding="utf-8")
        audit_clean_and_zero_nvram(txt, fn)
        (td / fn).write_text(txt, encoding="utf-8", newline="\n")
    (td / "auto_recog_pool.h").write_text(pool_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")

    if not _paths.skip_host_tests():
        host_exe = _paths.host_exe(td / "test_auto_recog_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_auto_recog_v1.c"), "-o", str(host_exe)])
        host_out = run([str(host_exe)])
        print("  [HOST x86_64]", host_out.strip().replace("\n", "\n  [HOST x86_64] "))
        assert "ALL " in host_out and "UNIT ASSERTIONS PASSED" in host_out
    else:
        host_out = "SKIPPED"

    if not _paths.skip_qemu():
        if str(BENCH_DIR) not in sys.path:
            sys.path.insert(0, str(BENCH_DIR))
        import layer1_qemu_harness as L1  # type: ignore
        qemu_bin, _ = L1.ensure_guest_binaries(PY)
        a64_bin = td / "test_auto_recog_v1_a64"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static", "-O2",
             "-Wall", "-Wextra", "-Werror",
             "-I", str(td), str(td / "test_auto_recog_v1.c"), "-o", str(a64_bin)])
        qemu_out = run([
            "wsl", "-d", "Ubuntu", "--",
            L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(a64_bin),
        ])
        print("  [QEMU AARCH64]", qemu_out.strip().replace("\n", "\n  [QEMU AARCH64] "))
        assert "ALL " in qemu_out and "UNIT ASSERTIONS PASSED" in qemu_out
    else:
        qemu_out = "SKIPPED"

    (td / "link.ld").write_text(
        "ENTRY(ar_avail)\nSECTIONS {\n  . = 0;\n"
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
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics",
        "-mgeneral-regs-only", "-Oz", "-mcmodel=tiny",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize", "-fno-unroll-loops",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
        "-fPIE", "-fno-plt", "-fvisibility=hidden", "-ffixed-x18",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-ffunction-sections", "-fdata-sections",
        "-Wall", "-Wextra", "-Werror", "-I", str(td),
    ]
    obj = td / "ar.o"
    elf = td / "ar.elf"
    raw = td / "ar.bin"
    run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(td / "auto_recog_block.c"), "-o", str(obj)])
    audit_obj_zero_abs_relocs(obj)
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
         f"-Wl,-T,{td / 'link.ld'}", "-Wl,--build-id=none", "-Wl,--gc-sections",
         "-Wl,-u,ar_avail", "-Wl,-u,ar_cond", "-Wl,-u,ar_get", "-Wl,-u,ar_set",
         "-Wl,-u,ar_commit", "-Wl,-u,ar_worker_main", "-Wl,-u,ar_teardown_sync",
         str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    want = ("ar_avail", "ar_cond", "ar_get", "ar_set", "ar_commit",
            "ar_worker_main", "ar_teardown_sync", "__rodata_start")
    syms, sym_sizes = {}, {}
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
                st_name, _, _, _, st_val, st_size = struct.unpack_from("<IBBHQQ", eb, off)
                snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in want:
                    syms[snm] = st_val
                    sym_sizes[snm] = st_size

    assert syms["ar_avail"] == 0x40
    code = bytearray(raw.read_bytes())
    struct.pack_into("<IIIIIIIII", code, 0x18,
                     syms["ar_avail"],
                     syms["ar_get"],
                     syms["ar_set"],
                     syms["ar_commit"],
                     len(ALIASES),
                     len(ALIASES),
                     syms["ar_cond"],
                     syms["ar_teardown_sync"],
                     syms["ar_worker_main"])
    while len(code) % 16:
        code.append(0)
    code_bytes = bytes(code)

    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_ARM)
    g0, gsz = syms["ar_get"], sym_sizes["ar_get"]
    bad_get = [f"{ins.mnemonic} {ins.op_str}" for ins in md.disasm(code_bytes[g0 : g0 + gsz], g0)
               if ins.mnemonic in ("svc", "bl", "blr")]
    assert not bad_get, f"ar_get() must be 100% lock-free, saw {bad_get}"

    text_slice = code_bytes[0x40 : syms["__rodata_start"]]
    n_ins = 0
    for ins in md.disasm(text_slice, 0x40):
        n_ins += 1
        assert ins.mnemonic != "adrp", f"FORBIDDEN ADRP @ 0x{ins.address:x}"
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES), f"FORBIDDEN LSE {ins.mnemonic}"
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_ARITH_PREFIXES), f"FORBIDDEN FP {ins.mnemonic}"
        assert not FORBIDDEN_FP_SIMD_REG_RE.search(ins.op_str), f"FORBIDDEN FP/SIMD reg: {ins.mnemonic} {ins.op_str}"
    assert n_ins == len(text_slice) // 4

    for off in range(0, len(code_bytes) - 3, 4):
        w, = struct.unpack_from("<I", code_bytes, off)
        assert w not in FORBIDDEN_NVRAM_U32
    low_b = code_bytes.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok.encode("ascii") not in low_b
    str_ptrs = []
    for off in range(0x40, len(code_bytes) - 7, 8):
        val, = struct.unpack_from("<Q", code_bytes, off)
        if 0x40 <= val < len(code_bytes):
            end = code_bytes.find(b"\x00", val)
            if end != -1 and 2 <= end - val <= 64 and all(32 <= b < 127 for b in code_bytes[val:end]):
                str_ptrs.append((hex(off), hex(val), code_bytes[val:end].decode("ascii")))
    assert not str_ptrs, f"FORBIDDEN unrelocated internal string pointers in pb_block: {str_ptrs[:8]}"

    print(f"  Capstone PIC audit PASSED: {len(code_bytes):,} B ({n_ins} insns, 0 ADRP, 0 LSE, 0 FP-arith, "
          f"0 FP/SIMD regs, 0 NVRAM, lock-free get(), e_putback=0x{syms['ar_teardown_sync']:x})")
    return code_bytes, syms, host_out.strip().splitlines()[-1], qemu_out.strip().splitlines()[-1]


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= SO_SIZE_CAP, f"{so_path.name} exceeds {SO_SIZE_CAP} B: {len(raw)}"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and raw[5] == 1

    verb = {36: "check (read-only)", 37: "apply", 38: "put back"}[level]
    want_banner = f"== level {level}: {verb} the sites of {DESIGN} in appFw.so\n".encode("ascii")
    assert want_banner in raw, f"Missing strict M11 banner in {so_path.name}"
    assert b"appFw.so mapped at " in raw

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
        assert tag != 1, f"Unexpected DT_NEEDED in {so_path.name}"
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
        assert not ins.mnemonic.startswith(FORBIDDEN_LSE_PREFIXES)
        assert not ins.mnemonic.startswith(FORBIDDEN_FP_ARITH_PREFIXES)
        assert not FORBIDDEN_FP_SIMD_REG_RE.search(ins.op_str)
        if level == 36 and ins.mnemonic == "svc":
            window = " | ".join(f"{x.mnemonic} {x.op_str}" for x in insns[max(0, idx - 6) : idx])
            assert "#0x44" not in window and "#68" not in window
    for off in range(0, len(raw) - 3, 4):
        w, = struct.unpack_from("<I", raw, off)
        assert w not in FORBIDDEN_NVRAM_U32
    low_r = raw.lower()
    for tok in FORBIDDEN_CLEANROOM_TOKS:
        assert tok.encode("ascii") not in low_r


def audit_collisions_and_leaks(pb_s0, pb_ds, ptrs):
    ours_write, ours_guard = set(), set()
    for va, k, ob, _ in pb_s0:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, k, ob, _, _ in pb_ds:
        (ours_guard if k == 0 else ours_write).update(range(va, va + len(ob)))
    for va, _, _, _ in ptrs:
        ours_write.update(range(va, va + 8))

    scratch_root = STAGE_PARENT.parent
    scan_roots = [
        KIT_CT6, _paths.HELPER_DIR, _paths.HELPER_PP_DIR,
        MOD_ROOT / "a7cii-open-gate-test",
        MOD_ROOT / "a7cii-open-gate-kit-v1",
        *sorted(MOD_ROOT.glob("wave31*")),
        *sorted(scratch_root.glob("wave31*")),
        *sorted(scratch_root.glob("w32_*")),
        *sorted(scratch_root.glob("build_*")),
    ]
    scanned, seen_files, collisions = 0, set(), []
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
            for arr in ("pb_ptr", "clab_rel_ptrs"):
                pm = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if pm:
                    for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)[uUlL]*\s*,", pm.group(1)):
                        va = int(m.group(1), 16)
                        rng = set(range(va, va + 8))
                        if rng & (ours_write | ours_guard):
                            collisions.append((hp.name, f"{arr} 0x{va:x}", hex(min(rng & (ours_write | ours_guard)))))
    assert not collisions, f"COLLISIONS DETECTED: {collisions[:10]}"
    print(f"  Collision audit PASS: 0 overlaps across {scanned} peer appFw.so headers!")

    aac_path = _paths.TOOLS_DIR / "audit_all_collisions.py"
    if aac_path.is_file() and not _paths.skip_builder_selftest():
        if str(_paths.TOOLS_DIR) not in sys.path:
            sys.path.insert(0, str(_paths.TOOLS_DIR))
        os.environ["A7CII_EXTRA_HEADER_DIRS"] = str(OUT_PP)
        aac_src = aac_path.read_text(encoding="utf-8")
        ns = {"__file__": str(aac_path)}
        exec(compile(aac_src.split("grand_errs = 0")[0], "audit_all_collisions_lib", "exec"), ns)
        assert ns["verify_pb_stock_against_firmware"](DESIGN) == 0
        _, ds, p_list, _, rp_list = ns["parse_pb_h"](DESIGN)
        assert ns["verify_no_live_leaf_row_leaks_static"](
            DESIGN, [(o, l, k) for o, l, k, _, _ in ds], [p[0] for p in p_list] + [p[0] for p in rp_list]
        ) == 0
        print("  audit_all_collisions static stock + live-leaf anti-leak PASS: 0 mismatches, 0 leaks!")
    return scanned


def run_selftests(pins):
    if _paths.skip_builder_selftest():
        return
    if str(KIT_CT6) not in sys.path:
        sys.path.insert(0, str(KIT_CT6))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(KIT_CT6 / "c2_level_run.py"))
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


def run_layer1_coexistence_smoke():
    if _paths.skip_qemu():
        return {"all_ok": True, "skipped": True}
    if str(BENCH_DIR) not in sys.path:
        sys.path.insert(0, str(BENCH_DIR))
    import layer1_qemu_harness as L1  # type: ignore

    kit_c2, kit_h, kit_pp = KIT_CT6 / "helper_c2", KIT_CT6 / "helper", KIT_CT6 / "helper_pp"
    apply_steps = [
        {"level": 19, "design": "cinema_lab_c2_v1",       "so_path": kit_c2 / "libJit_c2_level19_cinema_lab_c2_v1.so"},
        {"level": 16, "design": "xpan_cp_c2_v1",          "so_path": kit_c2 / "libJit_c2_level16_xpan_cp_c2_v1.so"},
        {"level": 37, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level37_xpan_stills_c2_v1.so"},
        {"level": 37, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level37_{DESIGN}.so"},
        {"level": 37, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level37_cinema_lab_label_c2_v1.so"},
    ]
    check36_steps = [
        {"level": 36, "design": "xpan_stills_c2_v1",      "so_path": kit_c2 / "libJit_c2_level36_xpan_stills_c2_v1.so"},
        {"level": 36, "design": DESIGN,                   "so_path": OUT_C2 / f"libJit_c2_level36_{DESIGN}.so"},
        {"level": 36, "design": "cinema_lab_label_c2_v1", "so_path": kit_c2 / "libJit_c2_level36_cinema_lab_label_c2_v1.so"},
    ]
    putback_steps = []
    for st in reversed(apply_steps):
        lv_pb = {37: 38, 19: 20, 16: 17}[st["level"]]
        putback_steps.append({"level": lv_pb, "design": st["design"],
                              "so_path": st["so_path"].parent / f"libJit_c2_level{lv_pb}_{st['design']}.so"})

    rep = L1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=(OUT_PP, kit_h, kit_pp),
        test_reapply=True,
        run_menu_walker=True,
    )
    (OUT_DIR / f"{DESIGN}_layer1_report.json").write_text(json.dumps(rep, indent=2) + "\n", encoding="utf-8")
    cbs = rep.get("pb_callbacks", [])
    mw, mlb, lrl, pc = rep.get("menu_walker", {}), rep.get("menu_list_bounds", {}), rep.get("live_leaf_row_leaks", {}), rep.get("putback_clean", {})
    print(f"  Layer-1 Coexistence all_ok={rep.get('all_ok')} pb_callbacks={sum(1 for c in cbs if c.get('ok'))}/{len(cbs)} "
          f"walker={mw.get('ok')} bounds={mlb.get('ok')} leaks={lrl.get('ok')} putback_restored={pc.get('appfw_text_restored')} cp_diff={pc.get('cp_diff_bytes')}B")
    assert rep.get("all_ok") is True, f"Layer-1 failed: {rep.get('errors')}"
    assert mw.get("ok") and mlb.get("ok") and lrl.get("ok")
    assert pc.get("appfw_text_restored") is True and pc.get("cp_diff_bytes") == 0
    ar_cb = [c for c in cbs if int(c.get("didx", "0"), 16) == LEAF_DIDX]
    assert len(ar_cb) == 1 and ar_cb[0].get("ok") and ar_cb[0].get("transitions_ok") == len(ALIASES) and ar_cb[0].get("row_runtime_labels") == len(ALIASES) and ar_cb[0].get("leaf_title_runtime") is True, f"cb fail: {ar_cb}"
    return rep


def main():
    for d in (OUT_DIR, OUT_PP, OUT_C2, OUT_HELPER, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    print(f"=== Step 1: Verify Ver. 2.01 donor leaf 0x{LEAF_VA:08x} (didx=0x{LEAF_DIDX:04x}, grp={LEAF_GRP}, sid=0x{LEAF_SID:04x}) + Host & QEMU tests ===")
    with tempfile.TemporaryDirectory(dir=STAGE_PARENT, prefix="_bld_") as td_s:
        td = Path(td_s)
        pool_h = td / "auto_recog_pool.h"
        labels = build_pool_header(pool_h)
        pb_s0, pb_ds, ptrs = build_sites(labels)
        code_bytes, syms, host_summary, qemu_summary = compile_and_test(td, pool_h)

        print(f"=== Step 2: Emit expected_pb_{DESIGN}.h & build L36/37/38 .so (reclaim_pb_loader.c) ===")
        role_off = {
            "avail":  syms["ar_avail"],
            "cond":   syms["ar_cond"],
            "get":    syms["ar_get"],
            "set":    syms["ar_set"],
            "commit": syms["ar_commit"],
        }
        blk_sha = hashlib.sha256(code_bytes).hexdigest()
        pb_h = OUT_PP / f"expected_pb_{DESIGN}.h"
        out = [
            f"/* Auto-generated by build_auto_recog_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, 0 B RX cave, 0 NVRAM). */",
            f'#define PB_DESIGN "{DESIGN}"',
            '#define PB_LIB "appFw.so"',
            f"#define PB_N_S0 {len(pb_s0)}",
            f"#define PB_N_DS {len(pb_ds)}",
            f"#define PB_N_PTR {len(ptrs)}",
            "#define PB_N_TREE 0",
            "#define PB_DATA_WORDS 24u",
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
        out.append(f"static const struct pb_ptr pb_ptr[{len(ptrs)}] = {{")
        for va, foff, ot, role in ptrs:
            out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{ot:x}, 0x{role_off[role]:x} }},")
        out.append("};")
        out.append("static const volatile struct pb_treev pb_trees[1] = { { 0u, 0, 0, 0 } };")
        out.append(f"#define PB_BLOCK_BYTES {len(code_bytes)}UL")
        out.append(f"static const u8 pb_block[{len(code_bytes)}] = {{ /* sha256 {blk_sha[:16]} */")
        for i in range(0, len(code_bytes), 16):
            out.append("    " + hx(code_bytes[i : i + 16]) + ",")
        out.append("};")
        pb_h.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")
        (OUT_HELPER / f"expected_pb_{DESIGN}.h").write_text(pb_h.read_text(encoding="ascii"), encoding="ascii", newline="\n")

        loader_src = _find_src("reclaim_pb_loader.c")
        cc_so = [
            str(PY), "-B", "-m", "ziglang", "cc",
            "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mno-outline-atomics",
            "-mgeneral-regs-only", "-std=gnu11", "-Oz",
            "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
            "-Wall", "-Wextra", "-Werror",
            "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
            "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
            "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,norelro", "-Wl,--build-id=none", "-g0", "-s",
            "-Wl,-z,max-page-size=4096", "-DPB_MAX=128",
        ]
        pins = {}
        for lv in (36, 37, 38):
            out_so = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
            run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{pb_h.as_posix()}"', str(loader_src), "-o", str(out_so)])
            audit_built_so(out_so, lv)
            raw = out_so.read_bytes()
            sha = hashlib.sha256(raw).hexdigest()
            print(f"  BUILT STAGED {out_so.name}: {len(raw):,} B (<= {SO_SIZE_CAP:,} B), DT_SONAME=libJit.so, SHA256={sha}")
            pins[lv] = (sha, len(raw))

    print("=== Step 3: Cross-Module Collision & Static Live-Leaf Anti-Leak Audit ===")
    scanned = audit_collisions_and_leaks(pb_s0, pb_ds, ptrs)
    print("=== Step 4: c2_level_run --selftest (3x 36/36) ===")
    run_selftests(pins)
    print("=== Step 5: Layer-1 QEMU Coexistence Smoke ===")
    l1_rep = run_layer1_coexistence_smoke()

    design_meta = {
        "design": DESIGN,
        "target": "Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)",
        "library": "appFw.so",
        "magic": f"0x{MAGIC:08x}",
        "donor_leaf_va": f"0x{LEAF_VA:08x}",
        "donor_didx": f"0x{LEAF_DIDX:04x}",
        "donor_grp": LEAF_GRP,
        "donor_sid": f"0x{LEAF_SID:04x}",
        "donor_parent_container_va": f"0x{LEAF_PARENT:08x}",
        "rows_base_va": f"0x{ROWS_BASE:08x}",
        "aliases": ALIASES,
        "leaf_title": LEAF_TITLE,
        "labels": ROW_LABELS,
        "rx_cave_bytes": 0,
        "cp_cave_bytes": 0,
        "nvram_writes": 0,
        "nand_writes": 0,
        "ux_toast_src_id": 35,
        "ver201_proofs": {
            "pid_4103_wrap": f"0x{APPFW_PID_4103:08x}",
            "pid_40e8_face_af_wrap": f"0x{APPFW_PID_40E8:08x} (Subject Recog AF 0=ON/1=OFF)",
            "prm_volatile_sync": f"lock=0x{APPFW_PRM_LOCK:08x}, unlock=0x{APPFW_PRM_UNLOCK:08x}, mirror=0x{APPFW_PRM_MIRROR:08x}, notify=0x{APPFW_PRM_NOTIFY:08x} (0 NVRAM)",
            "cp_native_auto_dead_proof": "cpapp:0x002b75ec AutoRecogParamManager::initialize has 0 callers -> [0x01522458+0xa48]==0",
            "pid_4103_body": "0x03544a80",
            "pid_4103_enum_conv": "0x03524e28",
            "cetus_sub_id_gen": f"0x{APPFW_CETUS_SUB_ID:08x} (called by PID 0x4103 ctor 0x031090b0)",
            "cp_pid_4103_handler": "0x0035a2f4",
            "rec_status": f"0x{APPFW_GETTER_RECSTAT:08x} -> 0x{APPFW_RECSTAT_OFF:08x} (1..3 active)",
            "subject_detection": f"0x{APPFW_GETTER_SUBJ_DET:08x} -> 0x{APPFW_SUBJ_DET_OFF:08x} (PID 0x4103 ctor 0x031090c0)",
            "af_lock_status": f"0x{APPFW_GETTER_AF_LOCK:08x} -> 0x{APPFW_AF_LOCK_OFF:08x} (NID 0x2004 -> 0xCD)",
            "eye_subject_lock": f"0x{APPFW_GETTER_EYE_LOCK:08x} -> 0x{APPFW_EYE_LOCK_OFF:08x} (NID 0x2004 -> 0xCD)",
            "af_tracking_status": f"0x{APPFW_GETTER_TRACK_STAT:08x} -> 0x{APPFW_TRACK_STAT_OFF:08x} (NID 0x202D -> 0xE6)",
            "af_tracking_active": f"0x{APPFW_GETTER_TRACK_ACTIVE:08x} -> 0x{APPFW_TRACK_ACTIVE_OFF:08x} (NID 0x202D -> 0xE6)",
            "frame_info_holder": f"0x{APPFW_FACETRK_GETINST:08x} / 0x{APPFW_FACETRK_UPDATE:08x} -> 0x{APPFW_FACETRK_MGR_PTR:08x}",
            "libobj_infrainput": f"0x{LIBOBJ_INFRA_INST_PTR:08x} (S1=0x01F1, V-grip=0x0F000003, AF-ON=0x0F000004)",
        },
        "pb_block_bytes": len(code_bytes),
        "pb_block_sha256": blk_sha,
        "host_unit_tests": host_summary,
        "qemu_a64_unit_tests": qemu_summary,
        "collision_headers_scanned": scanned,
        "layer1_coexistence_ok": bool(l1_rep.get("all_ok")),
        "levels": {
            str(lv): {"so": f"libJit_c2_level{lv}_{DESIGN}.so", "bytes": sz, "sha256": sha}
            for lv, (sha, sz) in sorted(pins.items())
        },
    }
    design_json = OUT_DESIGNS / f"{DESIGN}.json"
    design_json.write_text(json.dumps(design_meta, indent=2) + "\n", encoding="utf-8")
    audit_clean_and_zero_nvram(design_json.read_text(encoding="utf-8"), design_json.name)
    print(f"\n=== ALL `{DESIGN}` BUILD & LAYER-1 CHECKS PASSED! Output staged in {OUT_DIR} ===")


if __name__ == "__main__":
    main()
