#!/usr/bin/env python3
"""
build_precap_timeshift_v1.py — Build, Host-Test, WSL2-QEMU-Test, ARMv7-R CP Oracle-Prove,
                               Capstone-Audit, Collision-Check & Stage
                               Wave 24 G4: Native CP Pre-Capture Timeshift (`precap_timeshift_c2_v1`)
                               (Levels 36/37/38 — 0 B RX cave, 0 NAND, 0 NVRAM!)
                               for Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).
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

STAGE_DIR  = _paths.work_dir("build_precap_timeshift_v1")
W24_ROOT   = STAGE_DIR
MOD_ROOT   = _paths.MOD_ROOT
COMMON_DIR = _paths.SRC_DIR
PY         = _paths.PY
DEV        = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P    = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P   = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
LIBSC_P    = DEV / "nflasha15_unpacked" / "lib" / "libsencore.so"
CPAPP_P    = DEV / "nflasha8_unpacked" / "cpapp-b.bin"

KIT_TOOLS  = _paths.UPSTREAM_DIR / "windows" / "tools"
TEST_TOOLS = _paths.UPSTREAM_DIR / "windows" / "tools"
HELPER     = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP  = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_PP     = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"

DESIGN     = "precap_timeshift_c2_v1"
MAGIC      = 0x54465354  # 'TSFT'
RW_DELTA   = 0x10000
ROW_BYTES  = 0xB8
DATA_WORDS = 24

# Verified Ver. 2.01 untouched en9=0 iconless donor leaf (0 RB-tree writes, dead parent 0x5a823f0)
LEAF_VA     = 0x05AB8A90
LEAF_MID    = 0x029A
LEAF_GRP    = 656
LEAF_SID    = 0x06F9
ROW_BASE_VA = 0x05AABA10
ALIASES     = [2726, 2727, 2728, 2729, 2730]
LABELS_TXT  = [
    "Pre-Capture",
    "Off",
    "0.3s (S1)",
    "0.5s (S1)",
    "1.0s (S1)",
    "0.5s (AF-ON)",
]

APPFW_DLSYM            = 0x165E810
APPFW_DLSYM_GOT        = 0x5BC1C10
APPFW_SYSMODE_FN       = 0x285F040
APPFW_SYSMODE_OFF      = 0x7E5D428
APPFW_REC_MASTER_FN    = 0x285C1B8
APPFW_REC_MASTER_OFF   = 0x7E54C20
APPFW_REC_STAT_FN      = 0x285C1E0
APPFW_REC_STAT_OFF     = 0x7E54C38
APPFW_REC_SLOT1_FN     = 0x285C208
APPFW_REC_SLOT1_OFF    = 0x7E54C60
APPFW_SH_SILENT_FN     = 0x28681AC
APPFW_SH_SILENT_OFF    = 0x7E6F200
APPFW_SH_TYPE_FN       = 0x28681D4
APPFW_SH_TYPE_OFF      = 0x7E6F220
APPFW_DRIVE_MODE_FN    = 0x2867BE4  # Ver. 2.01 PRM_setting_menu_drive_mode (leaf 0x059E38C8, 1=Continuous)
APPFW_DRIVE_MODE_OFF   = 0x7E6ECE8
APPFW_STILL_WR_S1_FN   = 0x2861458  # Ver. 2.01 PRM media_still_writing_state_slot1
APPFW_STILL_WR_S1_OFF  = 0x7E66438
APPFW_STILL_STAT_FN    = 0x285F248  # Ver. 2.01 PRM 0x180 still_image_shooting_status
APPFW_STILL_STAT_OFF   = 0x7E5D5F0
APPFW_SCRMGR_PTR       = 0x75B1BB0
APPFW_SCRMGR_GETID     = 0x1E4BA34
APPFW_SCRMGR_TOPID     = 0x1E4BD4C
APPFW_PROP_NOTIFY1     = 0x2506FF0
APPFW_PROP_OBSMAP      = 0x5BA9ED0
APPFW_PROP_READY1      = 0x7E4E608
APPFW_PROP_READY2      = 0x7E4E5E8
APPFW_PROP_BUCKETS     = 0x7E4E688
APPFW_DRAW_STATE_B_FN  = 0x1E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x5B884E0
APPFW_DRAW_STATE_B_OFF = 0x5C1EFE0

LIBOBJ_INST            = 0x0174F78
LIBOBJ_MKTEXT          = 0x012459C
LIBOBJ_IMPL            = 0x02EC9B8
LIBOBJ_INFRA_GETINST   = 0x00CD77C
LIBOBJ_INFRA_INST_PTR  = 0x02EB6F8
LIBOBJ_INFRA_FINDIDX   = 0x00CE77C
LIBOBJ_INFRA_GETCACHE  = 0x00CE7D0

LIBSC_ALLOC            = 0x0000EDA0
LIBSC_FREE             = 0x0000EFA4
LIBSC_CCACHE           = 0x00013B9C
LIBSC_XFER             = 0x00013D90

NVRAM_BLACKLIST = {
    0x36830A8, 0x250BB00, 0x26191E4, 0x2619264, 0x2619404,
    0x26199C8, 0x2619A3C, 0x2619AB0, 0x2619370, 0x1C00A04, 0x25704FC,
    0x165EB40, 0x165F290, 0x165F610, 0x35AA890, 0x35AA8A8,
}
LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_SIMD_REG_RE = re.compile(r"\b[vqdshb](?:[0-9]|[12][0-9]|3[01])\b")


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


def verify_cp_timeshift_oracle():
    """Concrete ARMv7-R simulation of Sony's real Ver. 2.01 TimeshiftQueueCfg (0x0b11d32)
    using wave19_cp_oracle.ARMv7ROracleSim, proving exact 300ms/500ms/1000ms windows!"""
    sys.path.insert(0, str(_paths.BUILDERS_DIR))
    from cp_oracle import ARMv7ROracleSim, CP_BASE, RAM_END

    cp_bytes = CPAPP_P.read_bytes()
    md = C.Cs(C.CS_ARCH_ARM, C.CS_MODE_THUMB)
    ins_chk = list(md.disasm(cp_bytes[0x047a370 - CP_BASE : 0x047a38c - CP_BASE], 0x047a370))
    assert any("mls" in i.mnemonic or "mla" in i.mnemonic or "mul" in i.mnemonic for i in ins_chk), \
        f"Unexpected Timeshift_CheckNoNeedInstance @ 0x047a370: {[i.mnemonic for i in ins_chk]}"

    base_ram = bytearray(RAM_END - CP_BASE)
    base_ram[:len(cp_bytes)] = cp_bytes

    # Run real Ver. 2.01 TimeshiftQueueCfg (0x0b11d32) for all 3 durations: 30->300ms, 50->500ms, 100->1000ms
    sim_passed = 0
    for dur_cs, exp_ms in [(30, 300), (50, 500), (100, 1000)]:
        sim = ARMv7ROracleSim(bytearray(base_ram))
        obj_va = 0x01A444F4
        sim.write_bytes_raw(obj_va, b"\x00" * 0x40)
        sim.write_bytes_raw(0x01A53495, bytes([0x11, 0x01, dur_cs]))
        sim.call(0x00B11D32 | 1, r0=obj_va, max_steps=500)
        got_mode_cnt = sim.read_u32(obj_va + 0x14)
        got_ms       = sim.read_u32(obj_va + 0x18)
        assert got_mode_cnt == 0 and got_ms == exp_ms, \
            f"ARMv7-R TimeshiftQueueCfg(dur={dur_cs}) got cnt={got_mode_cnt} ms={got_ms}, expected ms={exp_ms}"
        sim_passed += 1

    # Also verify TIMESHIFT_SETTING trigger-bitmask logic @ 0x04b5336..0x04b534c exists verbatim
    ins_trig = list(md.disasm(cp_bytes[0x04b5334 - CP_BASE : 0x04b5350 - CP_BASE], 0x04b5334))
    mnems = [(hex(i.address), i.mnemonic, i.op_str) for i in ins_trig]
    assert any("0x1b" in op for _, _, op in mnems) and any("0x1a" in op for _, _, op in mnems), \
        f"Missing S1(bit4)/AF-ON(bit5) shift checks @ 0x04b5334: {mnems}"
    # Issue #17 ARMv7-R CP Oracle proof of is_timeshift_capture @ 0x00b370fa (0x01a53494 bit 4 = 0x10 gate!)
    for b94, b95, cap_mode, exp_ret in [
        (0x00, 0x11, 1,    0),  # Bug reproduced: bit 4 == 0 -> bypasses TimeshiftQueueController!
        (0x10, 0x11, 1,    1),  # Fixed: bit 4 == 1, Cont E-Shutter mode 1 -> enters TimeshiftQueue!
        (0x10, 0x21, 0x1a, 1),  # Fixed: AF-ON + mode 0x1a -> enters TimeshiftQueue!
        (0x10, 0x21, 0x21, 1),  # Fixed: AF-ON + mode 0x21 -> enters TimeshiftQueue!
        (0x10, 0x11, 0,    0),  # Single Shooting mode 0 -> rejected (why we auto-disarm when cont=0!)
    ]:
        sim2 = ARMv7ROracleSim(bytearray(base_ram))
        sim2.write_bytes_raw(0x01A53494, bytes([b94, b95, 0x01, 50]))
        got_ret = sim2.call(0x00B370FA | 1, r0=cap_mode, max_steps=200)
        assert got_ret == exp_ret, (
            f"is_timeshift_capture(94=0x{b94:02x},95=0x{b95:02x},mode={cap_mode}) got {got_ret}, expected {exp_ret}"
        )
    print(f"  ARMv7-R CP Oracle PASSED ({sim_passed}/3 TimeshiftQueueCfg + 5/5 is_timeshift_capture 0x00b370fa concrete sims verified!)")


def build_label_slots():
    """Return exact (va_a, va_b, exp_a, exp_b, text) label slots on leaf 0x05ab8a90 & rows 2726..2730."""
    slots = []
    # Leaf title: +0x00 (primary) and +0x0c (short/value title)
    a0 = appfw.u32(LEAF_VA + 0x00)
    b0 = appfw.u32(LEAF_VA + 0x0C)
    assert (a0 >> 24) == 2 and (b0 >> 24) == 2, f"Unexpected leaf text IDs: {hex(a0)}, {hex(b0)}"
    slots.append((LEAF_VA + 0x00, LEAF_VA + 0x0C, a0, b0, LABELS_TXT[0]))
    for idx, alias in enumerate(ALIASES):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ra = appfw.u32(rva + 0x08)
        rb = appfw.u32(rva + 0x10)
        assert (ra >> 24) == 2 and (rb >> 24) == 2, f"Unexpected row[{idx}] text IDs: {hex(ra)}, {hex(rb)}"
        slots.append((rva + 0x08, rva + 0x10, ra, rb, LABELS_TXT[idx + 1]))
    return slots


def build_pool_header(path: Path, label_slots):
    # Build-time Ver. 2.01 proofs: Drive Mode PRM, ScreenManager, InfraInput & S1/AF-ON keycodes
    g_dm = appfw.words(APPFW_DRIVE_MODE_FN, 5)
    assert g_dm[4] == 0xD65F03C0, f"Drive Mode getter word[4] != RET: 0x{g_dm[4]:08x}"
    assert appfw.u32(0x0598A0E0 + 0x60) == 0 and appfw.u16(0x0598A0E0 + 0x32) == 1  # Single Shooting
    assert appfw.u32(0x0598A0E0 + 0xB8 + 0x60) == 1 and appfw.u16(0x0598A0E0 + 0xB8 + 0x32) == 1  # Continuous
    assert appfw.relative[0x5B54F38] == APPFW_SCRMGR_PTR
    assert any(p[3] <= LIBOBJ_INFRA_INST_PTR < p[3] + p[6] for p in libobj.loads)
    o_kmap = appfw.va_to_off(0x03706E98)
    log2phy = dict(struct.unpack_from("<II", appfw.buf, o_kmap + i * 8) for i in range(0x2300 // 8))
    assert log2phy.get(0x001D) == 0x000001F1 and log2phy.get(0x000F) == 0x000000A7 and log2phy.get(0x02D7) == 0x0F000004
    print("  Ver. 2.01 Drive Mode PRM (0x07E6ECE8) + InfraInput S1/AF-ON Proof PASSED!")
    lines = [
        "/* Auto-generated by build_precap_timeshift_v1.py - Ver. 2.01 verified addresses & prologues. */",
        f"#define PRECAP_LEAF_SID        0x{LEAF_SID:x}u",
        f"#define PRECAP_NLABELS         {len(label_slots)}u",
        f"#define APPFW_DLSYM            0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT        0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_SYSMODE_FN       0x{APPFW_SYSMODE_FN:x}UL",
        f"#define APPFW_SYSMODE_OFF      0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_REC_MASTER_FN    0x{APPFW_REC_MASTER_FN:x}UL",
        f"#define APPFW_REC_MASTER_OFF   0x{APPFW_REC_MASTER_OFF:x}UL",
        f"#define APPFW_REC_STAT_FN      0x{APPFW_REC_STAT_FN:x}UL",
        f"#define APPFW_REC_STAT_OFF     0x{APPFW_REC_STAT_OFF:x}UL",
        f"#define APPFW_REC_SLOT1_FN     0x{APPFW_REC_SLOT1_FN:x}UL",
        f"#define APPFW_REC_SLOT1_OFF    0x{APPFW_REC_SLOT1_OFF:x}UL",
        f"#define APPFW_SH_SILENT_FN     0x{APPFW_SH_SILENT_FN:x}UL",
        f"#define APPFW_SH_SILENT_OFF    0x{APPFW_SH_SILENT_OFF:x}UL",
        f"#define APPFW_SH_TYPE_FN       0x{APPFW_SH_TYPE_FN:x}UL",
        f"#define APPFW_SH_TYPE_OFF      0x{APPFW_SH_TYPE_OFF:x}UL",
        f"#define APPFW_DRIVE_MODE_FN    0x{APPFW_DRIVE_MODE_FN:x}UL",
        f"#define APPFW_DRIVE_MODE_OFF   0x{APPFW_DRIVE_MODE_OFF:x}UL",
        f"#define APPFW_STILL_WR_S1_FN   0x{APPFW_STILL_WR_S1_FN:x}UL",
        f"#define APPFW_STILL_WR_S1_OFF  0x{APPFW_STILL_WR_S1_OFF:x}UL",
        f"#define APPFW_STILL_STAT_FN    0x{APPFW_STILL_STAT_FN:x}UL",
        f"#define APPFW_STILL_STAT_OFF   0x{APPFW_STILL_STAT_OFF:x}UL",
        f"#define APPFW_SCRMGR_PTR       0x{APPFW_SCRMGR_PTR:x}UL",
        f"#define APPFW_SCRMGR_GETID     0x{APPFW_SCRMGR_GETID:x}UL",
        f"#define APPFW_SCRMGR_TOPID     0x{APPFW_SCRMGR_TOPID:x}UL",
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
        f"#define LIBOBJ_INFRA_GETINST   0x{LIBOBJ_INFRA_GETINST:x}UL",
        f"#define LIBOBJ_INFRA_INST_PTR  0x{LIBOBJ_INFRA_INST_PTR:x}UL",
        f"#define LIBOBJ_INFRA_FINDIDX   0x{LIBOBJ_INFRA_FINDIDX:x}UL",
        f"#define LIBOBJ_INFRA_GETCACHE  0x{LIBOBJ_INFRA_GETCACHE:x}UL",
        f"#define LIBSC_ALLOC            0x{LIBSC_ALLOC:x}UL",
        f"#define LIBSC_FREE             0x{LIBSC_FREE:x}UL",
        f"#define LIBSC_CCACHE           0x{LIBSC_CCACHE:x}UL",
        f"#define LIBSC_XFER             0x{LIBSC_XFER:x}UL",
        f"static const u32 PRECAP_ALIASES[5] = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]        = {{ {fmt_u32(appfw.words(APPFW_DLSYM, 4))} }};",
        f"static const u32 G_SYSMODE[5]      = {{ {fmt_u32(appfw.words(APPFW_SYSMODE_FN, 5))} }};",
        f"static const u32 G_RECMASTER[5]    = {{ {fmt_u32(appfw.words(APPFW_REC_MASTER_FN, 5))} }};",
        f"static const u32 G_RECSTAT[5]      = {{ {fmt_u32(appfw.words(APPFW_REC_STAT_FN, 5))} }};",
        f"static const u32 G_RECSLOT1[5]     = {{ {fmt_u32(appfw.words(APPFW_REC_SLOT1_FN, 5))} }};",
        f"static const u32 G_SH_SILENT[5]    = {{ {fmt_u32(appfw.words(APPFW_SH_SILENT_FN, 5))} }};",
        f"static const u32 G_SH_TYPE[5]      = {{ {fmt_u32(appfw.words(APPFW_SH_TYPE_FN, 5))} }};",
        f"static const u32 G_DRIVE_MODE[5]   = {{ {fmt_u32(g_dm)} }};",
        f"static const u32 G_STILL_WR_S1[5]  = {{ {fmt_u32(appfw.words(APPFW_STILL_WR_S1_FN, 5))} }};",
        f"static const u32 G_STILL_STAT[5]   = {{ {fmt_u32(appfw.words(APPFW_STILL_STAT_FN, 5))} }};",
        f"static const u32 G_SCRMGR_GET[8]   = {{ {fmt_u32(appfw.words(APPFW_SCRMGR_GETID, 8))} }};",
        f"static const u32 G_SCRMGR_TOP[8]   = {{ {fmt_u32(appfw.words(APPFW_SCRMGR_TOPID, 8))} }};",
        f"static const u32 G_PROP1[4]        = {{ {fmt_u32(appfw.words(APPFW_PROP_NOTIFY1, 4))} }};",
        f"static const u32 G_DRAW_STATE_B[4] = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 4))} }};",
        f"static const u32 G_INST[7]         = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_MKTEXT[8]       = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        f"static const u32 G_INFRA_GETINST[8]  = {{ {fmt_u32(libobj.words(LIBOBJ_INFRA_GETINST, 8))} }};",
        f"static const u32 G_INFRA_FINDIDX[8]  = {{ {fmt_u32(libobj.words(LIBOBJ_INFRA_FINDIDX, 8))} }};",
        f"static const u32 G_INFRA_GETCACHE[8] = {{ {fmt_u32(libobj.words(LIBOBJ_INFRA_GETCACHE, 8))} }};",
        f"static const u32 G_SC_ALLOC[4]     = {{ {fmt_u32(libsc.words(LIBSC_ALLOC, 4))} }};",
        f"static const u32 G_SC_FREE[4]      = {{ {fmt_u32(libsc.words(LIBSC_FREE, 4))} }};",
        f"static const u32 G_SC_CCACHE[4]    = {{ {fmt_u32(libsc.words(LIBSC_CCACHE, 4))} }};",
        f"static const u32 G_SC_XFER[4]      = {{ {fmt_u32(libsc.words(LIBSC_XFER, 4))} }};",
        "static const struct precap_label_slot PRECAP_LABELS[PRECAP_NLABELS] = {",
    ]
    for va_a, va_b, exp_a, exp_b, txt in label_slots:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{exp_a:08x}u, 0x{exp_b:08x}u, "{txt}" }},')
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def build_sites(label_slots):
    # Verify master table didx -> leaf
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

    guards_d = [
        (LEAF_VA + 0x54, 0, appfw.at(LEAF_VA + 0x54, 4), b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x64, 0, appfw.at(LEAF_VA + 0x64, 4), b"", LEAF_VA + 0x64 - RW_DELTA),
    ]
    writes_d = []
    labels_d = []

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
        writes_d.append((rva + 0x32, 1, struct.pack("<H", 0), struct.pack("<H", 1), rva + 0x32 - RW_DELTA))

    # Enable leaf LAST
    writes_d.append((LEAF_VA + 0x3E, 1, struct.pack("<H", 0), struct.pack("<H", 1), LEAF_VA + 0x3E - RW_DELTA))

    pb_ds = guards_d + labels_d + writes_d
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - RW_DELTA == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert ob != nb

    pb_s0 = [(0x0000000, 0, appfw.buf[:16], b"")]

    # Patch leaf callbacks AND ALL 5 row cond(+0x58)/avail(+0x98) callbacks!
    # Stock rows 2726..2730 +0x98 pointed to 0x01BB0680..0x01BB05A0 reading dead donor 0x029A
    # inhibit bytes [0x07E718D8 + 0x15..0x19] -> caused "This function is currently disabled"!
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
    ptrs = []
    for va, role in ptr_specs:
        assert va in appfw.relative and (va & 7) == 0 and appfw.in_relro(va, 8)
        ptrs.append((va, va - RW_DELTA, appfw.relative[va], role))

    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"Self overlap: 0x{a:x}+{la} vs 0x{b:x}"

    return pb_s0, pb_ds, ptrs


def audit_isa_and_nvram(code: bytes, base_va: int, label: str, forbid_adrp: bool):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(code, base_va))
    assert len(insns) * 4 == len(code), f"{label}: undecoded words!"
    reg_val = {}
    for ins in insns:
        mn = ins.mnemonic.lower()
        if forbid_adrp and mn == "adrp":
            raise AssertionError(f"{label}: forbidden ADRP @ 0x{ins.address:x}")
        if mn.startswith(LSE_PREFIXES):
            raise AssertionError(f"{label}: forbidden LSE {mn} @ 0x{ins.address:x}")
        if FP_SIMD_REG_RE.search(ins.op_str):
            raise AssertionError(f"{label}: forbidden FP/SIMD reg @ 0x{ins.address:x}: {mn} {ins.op_str}")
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


FORBIDDEN_OBJ_RELOC_TYPES = {
    257: "R_AARCH64_ABS64", 258: "R_AARCH64_ABS32", 259: "R_AARCH64_ABS16",
    1025: "R_AARCH64_GLOB_DAT", 1026: "R_AARCH64_JUMP_SLOT", 1027: "R_AARCH64_RELATIVE",
}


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
        if sh_type not in (4, 9): continue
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
    hits, n = [], len(code_bytes)
    for off in range(0x40, n - 7, 8):
        q, = struct.unpack_from("<Q", code_bytes, off)
        if 0x40 <= q < n:
            end = code_bytes.find(b"\x00", q, min(n, q + 256))
            if end != -1 and (end - q) >= 3 and all(0x20 <= b <= 0x7E for b in code_bytes[q:end]):
                hits.append((hex(off), hex(q), code_bytes[q:end].decode("ascii")))
    assert not hits, f"FORBIDDEN unrelocated internal ASCII string pointers in {label}: {hits[:10]}"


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
        obj_p = td / "blk.o"
        elf_p = td / "blk.elf"
        bin_p = td / "blk.bin"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-std=gnu11", "-Oz",
             "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
             "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
             "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize", "-mno-implicit-float", "-fPIC", "-mcmodel=tiny",
             "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(COMMON_DIR),
             "-c", str(_paths.find_file("precap_timeshift_block.c")), "-o", str(obj_p)])
        audit_obj_zero_abs_relocs(obj_p)
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 58)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {"precap_avail", "precap_get", "precap_set", "precap_commit", "precap_cond", "precap_putback", "precap_worker_main", "__rodata_start"}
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
        assert want <= set(syms) and syms["precap_avail"] == 0x40
        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        audit_isa_and_nvram(code[0x40:ro_s], 0x40, f"{DESIGN} PIC .text", forbid_adrp=True)
        md_g = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0 = syms["precap_get"]
        g1 = min(v for k, v in syms.items() if v > g0)
        bad_g = [f"{i.mnemonic} {i.op_str}" for i in md_g.disasm(code[g0:g1], g0) if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_g, f"precap_get() must be 100% lock-free, saw {bad_g}"

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<9I", img, 0x18,
            syms["precap_avail"], syms["precap_get"], syms["precap_set"], syms["precap_commit"],
            0, len(ALIASES), syms["precap_cond"], syms["precap_putback"], syms["precap_worker_main"],
        )
        audit_pb_block_zero_internal_str_ptrs(bytes(img), DESIGN)
        print(f"  Capstone PIC audit PASSED: 0 ADRP, 0 LSE, 0 NVRAM, lock-free get(), code=0x40..0x{ro_s:x}, total={len(code)} B")
        return bytes(img), len(code), syms


def audit_built_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF"
    # Assert embedded block bytes are ACTUALLY present inside the built .so!
    assert embedded_block in raw, f"{so_path.name}: embedded pb_block bytes NOT found inside .so!"
    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2: dyn_off, dyn_sz = p[2], p[5]
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    text_sec = None
    dynstr_off = 0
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
    audit_isa_and_nvram(raw[off0:off0+sz], va0, f"{so_path.name} .text", forbid_adrp=False)
    if level == 36:
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        insns = list(md.disasm(raw[off0:off0+sz], va0))
        for idx, ins in enumerate(insns):
            if ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                for j in range(idx + 1, min(len(insns), idx + 12)):
                    if insns[j].mnemonic in ("svc", "bl"):
                        raise AssertionError(f"Level 36 pwrite64 @ 0x{ins.address:x}")


def audit_peer_collisions(pb_s0, pb_ds, pb_ptr):
    ours_write, ours_guard = {}, {}
    for va, k, ob, _ in pb_s0:
        (ours_write if k else ours_guard).update({b: f"s0@0x{va:x}" for b in range(va, va + len(ob))})
    for va, k, ob, _, _ in pb_ds:
        (ours_write if k else ours_guard).update({b: f"ds@0x{va:x}" for b in range(va, va + len(ob))})
    for va, _, _, _ in pb_ptr:
        ours_write.update({b: f"ptr@0x{va:x}" for b in range(va, va + 8)})
    collisions, scanned = [], 0
    for pdir in (HELPER, KIT_HELPER, HELPER_PP, KIT_PP, MOD_ROOT / "wave23_cinema_ux" / "build", W24_ROOT):
        if not pdir.is_dir(): continue
        for hp in sorted(pdir.rglob("expected_*.h")):
            if hp.name == f"expected_pb_{DESIGN}.h": continue
            txt = hp.read_text(encoding="utf-8", errors="replace")
            if '"appFw.so"' not in txt: continue
            scanned += 1
            for arr in ("mp_lm", "mp_ld", "pb_s0", "pb_ds"):
                am = re.search(rf"\b{arr}\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
                if not am: continue
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*\{", am.group(1)):
                    va, ln, kd = int(m.group(1), 0), int(m.group(2)), int(m.group(3))
                    for b in range(va, va + ln):
                        if b in ours_write:
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_write[b])); break
                        if kd != 0 and b in ours_guard:
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_guard[b])); break
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    for b in range(va, va + 8):
                        if b in ours_write or b in ours_guard:
                            collisions.append((hp.name, f"pb_ptr 0x{va:x}", ours_write.get(b, ours_guard.get(b)))); break
    assert not collisions, f"COLLISIONS: {collisions}"
    print(f"CROSS-MODULE COLLISION AUDIT PASSED: 0 collisions across {scanned} appFw.so headers!")


def main():
    print(f"=== Building {DESIGN} ===")
    verify_cp_timeshift_oracle()
    label_slots = build_label_slots()

    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        pool_h = td / "precap_timeshift_pool.h"
        build_pool_header(pool_h, label_slots)

        # 1a. Host pure-C unit tests
        exe_host = _paths.host_exe(td / "test_precap_timeshift_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(COMMON_DIR), "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT),
             str(_paths.find_file("test_precap_timeshift_v1.c")), "-o", str(exe_host)])
        print("HOST:", run([str(exe_host)], cwd=td).strip())

        # 1b. WSL2 QEMU AArch64 unit tests
        a64_test = STAGE_DIR / "_tmp_test_precap_a64"
        try:
            run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-static",
                 "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(COMMON_DIR), "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT),
                 str(_paths.find_file("test_precap_timeshift_v1.c")), "-o", str(a64_test)])
            if not _paths.skip_qemu():
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                wsl_qemu = f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static"
                wsl_bin  = "/mnt/c/" + str(a64_test.resolve())[3:].replace("\\", "/")
                print("WSL2 QEMU AArch64:", run(["wsl", "--", wsl_qemu, wsl_bin]).strip())
            else:
                print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")
        finally:
            a64_test.unlink(missing_ok=True)

        # 2. Build sites & compile freestanding PIC block
        pb_s0, pb_ds, ptrs = build_sites(label_slots)
        block, code_bytes, syms = compile_pic_block(pool_h)
        blk_sha = hashlib.sha256(block).hexdigest()

    off_of = {
        "cond": syms["precap_cond"], "get": syms["precap_get"],
        "set": syms["precap_set"], "commit": syms["precap_commit"], "avail": syms["precap_avail"],
    }
    pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]
    audit_peer_collisions(pb_s0, pb_ds, pb_ptr)

    app_sha = hashlib.sha256(appfw.buf).hexdigest()
    out = [
        f"/* Generated by build_precap_timeshift_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, appFw.so {app_sha[:16]}...). */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        "#define PB_N_TREE 0",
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
    out.append("static const volatile struct pb_treev pb_trees[1] = { { 0, 0, 0, 0 } };")
    out.append(f"#define PB_BLOCK_BYTES {len(block)}UL")
    out.append(f"static const u8 pb_block[{len(block)}] = {{ /* sha256 {blk_sha[:16]} */")
    for i in range(0, len(block), 16):
        out.append("    " + hx(block[i : i + 16]) + ",")
    out.append("};")

    hdr_path = STAGE_DIR / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text("\n".join(out) + "\n", encoding="ascii", newline="\n")

    des_doc = {
        "design": DESIGN, "build": "a7c2_201", "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": "Wave 24 G4: Native CP Pre-Capture Timeshift (TimeshiftQueueController via sen_dma_transfer, 0 B RX cave, 0 NVRAM)",
        "generated_by": "build_precap_timeshift_v1.py", "library": "appFw.so", "levels": [36, 37, 38],
        "nvram_writes": 0, "rx_cave_bytes": 0, "cp_patches": 0,
        "cp_runtime_dma": [
            {"addr": "0x01a53140", "len": 64, "field": "0x01a5317c timeshift_enable"},
            {"addr": "0x01a53480", "len": 64, "field": "0x01a53495..97 start_trig/mode/dur_10ms"},
            {"addr": "0x00115880", "len": 64, "field": "W23_TIMESHIFT_REG shadow"},
        ],
        "menu": {
            "leaf_va": hex(LEAF_VA), "didx": hex(LEAF_MID), "group": LEAF_GRP, "sid": hex(LEAF_SID),
            "rows": [{"alias": a, "label": LABELS_TXT[i+1], "row_va": hex(ROW_BASE_VA + i * ROW_BYTES)} for i, a in enumerate(ALIASES)],
        },
        "block": {"magic": hex(MAGIC), "bytes": len(block), "code_bytes": code_bytes, "sha256": blk_sha},
    }
    (STAGE_DIR / f"{DESIGN}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-std=gnu11", "-Oz",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize", "-mno-implicit-float", "-mno-outline-atomics", "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    loader_c = _paths.find_file("reclaim_pb_loader.c")
    pb_h_arg = f'-DPB_H="{hdr_path.resolve().as_posix()}"'
    pins = {}
    for lv in (36, 37, 38):
        out_so = STAGE_DIR / f"libJit_c2_level{lv}_{DESIGN}.so"
        extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else []
        run(cc_so + [f"-DLEVEL={lv}", pb_h_arg] + extra + [str(loader_c), "-o", str(out_so)])
        audit_built_so(out_so, lv, block)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"BUILT STAGED {out_so.name}: {len(raw)} B (<= 65520 B), SHA256={sha}")
        pins[lv] = (sha, len(raw))

    # c2_level_run --selftest on all 3 levels (36/36 each!)
    c2_dir = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check"
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for lv, (sha, _) in pins.items():
        mod.PINS[(lv, DESIGN)] = sha
    mod.install()
    for lv, (sha, _) in sorted(pins.items()):
        so_bytes = (STAGE_DIR / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36, f"Level {lv} selftest count {len(done)} != 36"
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")


if __name__ == "__main__":
    main()
