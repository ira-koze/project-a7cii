#!/usr/bin/env python3
"""
build_precap_timeshift_v1.py — Build, Host-Test, WSL2-QEMU-Test, ARMv7-R CP Oracle-Prove,
                               Capstone-Audit, Collision-Check & Deploy Wave 45 Zero-BKID
                               Native CP Pre-Capture Timeshift:
                                 1. `precap_ts_cp_c2_v1`        (Levels 16 & 17 — `'TSFT'`-gated CP `.text` redirect)
                                 2. `precap_timeshift_c2_v1` (Levels 36, 37 & 38 — DMYL-safe, 0 runtime S1 DMA, 0 BKID)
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
import shutil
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

TEST_TOOLS   = (MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools") if (MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools").is_dir() else (_paths.UPSTREAM_DIR / "windows" / "tools")
KIT_UPSTREAM = (MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools") if (MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools").is_dir() else (_paths.UPSTREAM_DIR / "windows" / "tools")
HELPER       = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2    = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
HELPER_PP    = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
TEST_DESIGNS = TEST_TOOLS / "modding" / "designs"

KIT_HELPER   = KIT_UPSTREAM / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_C2       = KIT_UPSTREAM / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_PP       = KIT_UPSTREAM / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_DESIGNS  = KIT_UPSTREAM / "modding" / "designs"

CP_BASE         = 0x00108000
CP_DESIGN       = "precap_ts_cp_c2_v1"
TSFT_CAVE_VA    = 0x00522370  # 40 B pure-zero RX .text linker veneer alignment cave (XN=0)
TSFT_CAVE_LEN   = 0x28
TSFT_BB4_VA     = 0x00485FE8  # 24 B vacated logger in 0x00485f00: Stage 5 [r5+0xbb4] gate (XN=0)
TSFT_BB4_LEN    = 0x18
TSFT_S6_VA      = 0x0048602C  # 22 B vacated logger in 0x00485f00: Stage 6..17 cap_mode 0x1a router (XN=0)
TSFT_S6_LEN     = 0x16
TSFT_S4PRED_VA  = 0x00B1DB40  # 28 B vacated logger in 0x00b1db2a: Stage 4 TSFT defer predicate (XN=0)
TSFT_S4PRED_LEN = 0x1C
TSFT_DB15_VA    = 0x00B11D38  # 20 B vacated logger in 0x00b11d32: 0x00b15ea0 Stage 4->6 defer (XN=0)
TSFT_DB15_LEN   = 0x14
TSFT_DB17_VA    = 0x00B11DF8  # 24 B vacated logger in 0x00b11dd6: 0x00b17422 Stage 4->6 defer (XN=0)
TSFT_DB17_LEN   = 0x18
TSFT_S5S0_VA    = 0x00B164BC  # 28 B vacated logger in 0x00b164b0: S5[9] Step 0 non-stacked PreReview (XN=0)
TSFT_S5S0_LEN   = 0x1C
TSFT_ISCAP_VA   = 0x00B370FA  # 48 B in-place is_timeshift_capture (XN=0)
TSFT_ISCAP_LEN  = 0x30
TSFT_QCFG_VA    = 0x00B11D4C  # 44 B in-place TimeshiftQueueCfg tail (XN=0)
TSFT_QCFG_LEN   = 0x2C
TSFT_MAILBOX_VA = 0x00115880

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
APPFW_DRIVE_MODE_FN    = 0x2867BE4
APPFW_DRIVE_MODE_OFF   = 0x7E6ECE8
APPFW_STILL_WR_S1_FN   = 0x2861458
APPFW_STILL_WR_S1_OFF  = 0x7E66438
APPFW_STILL_STAT_FN    = 0x285F248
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
    0x01A53480, 0x01A53494, 0x01A53495, 0x01A53496, 0x01A53497,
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


def enc_bl_t1(pc: int, target: int) -> bytes:
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    s     = (diff >> 24) & 1
    i1    = (diff >> 23) & 1
    i2    = (diff >> 22) & 1
    imm10 = (diff >> 12) & 0x3FF
    imm11 = (diff >> 1)  & 0x7FF
    j1    = (~i1 ^ s) & 1
    j2    = (~i2 ^ s) & 1
    hw1   = 0xF000 | (s << 10) | imm10
    hw2   = 0xD000 | (j1 << 13) | (j2 << 11) | imm11
    return struct.pack("<HH", hw1, hw2)


def enc_bw_t4(pc: int, target: int) -> bytes:
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    s     = (diff >> 24) & 1
    i1    = (diff >> 23) & 1
    i2    = (diff >> 22) & 1
    imm10 = (diff >> 12) & 0x3FF
    imm11 = (diff >> 1)  & 0x7FF
    j1    = (~i1 ^ s) & 1
    j2    = (~i2 ^ s) & 1
    hw1   = 0xF000 | (s << 10) | imm10
    hw2   = 0x9000 | (j1 << 13) | (j2 << 11) | imm11
    return struct.pack("<HH", hw1, hw2)


def compile_thumb_cp_section(asm_src: Path, define_flag: str, sec_name: str, entry_sym: str,
                             base_va: int, exact_len: int, extra_lds: str = ""):
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        obj = td / "cp_sec.o"
        ld  = td / "cp_sec.ld"
        elf = td / "cp_sec.elf"
        bn  = td / "cp_sec.bin"
        ld.write_text(f"""ENTRY({entry_sym})
{extra_lds}
SECTIONS {{
    . = 0x{base_va:08x};
    .text : {{ KEEP(*({sec_name})) *(.text*) *(.rodata*) }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) *(.ARM.*) }}
}}
""", encoding="utf-8", newline="\n")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi",
             "-mcpu=cortex_r5", "-mthumb", f"-D{define_flag}",
             "-Wall", "-Wextra", "-Werror", "-c", str(asm_src), "-o", str(obj)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi",
             "-mcpu=cortex_r5", "-nostdlib", f"-Wl,-T,{ld}", "-Wl,--gc-sections",
             "-Wl,--build-id=none", str(obj), "-o", str(elf)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(bn)])

        eb = elf.read_bytes()
        e_shoff, = struct.unpack_from("<I", eb, 0x20)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x2E)
        shstr_off, = struct.unpack_from("<I", eb, e_shoff + e_shstr * e_shent + 16)
        syms = {}
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            sh_name, sh_type, _, _, sh_off, sh_sz, sh_link = struct.unpack_from("<7I", eb, sh)
            nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
            if nm in (".data", ".bss", ".got"):
                assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B"
            if sh_type == 2:
                str_off, = struct.unpack_from("<I", eb, e_shoff + sh_link * e_shent + 16)
                for so in range(sh_off, sh_off + sh_sz, 16):
                    st_name, st_val, _, _, _, _ = struct.unpack_from("<IIIBBH", eb, so)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if snm:
                        syms[snm] = st_val & ~1
        blob = bn.read_bytes()
        assert len(blob) == exact_len, f"{sec_name}: expected {exact_len} B, got {len(blob)} B"
        assert syms.get(entry_sym) == base_va, f"{entry_sym}: expected 0x{base_va:x}, got {syms.get(entry_sym)}"
        return blob, syms


def build_and_verify_precap_cp():
    """Assemble `precap_timeshift_cp.S`, prove 100% cold-boot stock-0 & non-stacked IMX410 'TSFT'
    Stage 4->5->Queue->6 lifecycle in ARMv7-R CP Oracle (with 0x01a53494..97 untouched/ignored!),
    and build L16/L17 `precap_ts_cp_c2_v1`."""
    print(f"=== Building Companion Level 16/17 CP Hook: {CP_DESIGN} ===")
    from cp_oracle import ARMv7ROracleSim, ExecuteNeverFault, RAM_END, RX_HI, RX_LO

    cp_bytes = CPAPP_P.read_bytes()
    asm_src  = _paths.find_file("precap_timeshift_cp.S")
    mdt      = C.Cs(C.CS_ARCH_ARM, C.CS_MODE_THUMB)

    # Verify RX .text linker veneer cave is 100% zero in stock cpapp-b.bin
    assert cp_bytes[TSFT_CAVE_VA - CP_BASE : TSFT_CAVE_VA - CP_BASE + TSFT_CAVE_LEN] == b"\x00" * TSFT_CAVE_LEN

    cave_blob, cave_syms = compile_thumb_cp_section(
        asm_src, "BUILD_TSFT_CAVE", ".text.tsft_cave", "tsft_get_f1_r2", TSFT_CAVE_VA, TSFT_CAVE_LEN
    )
    fn_f1_r2 = cave_syms["tsft_get_f1_r2"]
    fn_f1_r0 = cave_syms["tsft_get_f1_r0"]
    assert fn_f1_r2 == 0x00522370 and fn_f1_r0 == 0x0052237A

    f1_lds = "\n".join([
        f"tsft_get_f1_r0 = 0x{fn_f1_r0 | 1:08x};",
        f"tsft_get_f1_r2 = 0x{fn_f1_r2 | 1:08x};",
    ])

    bb4_blob, bb4_syms = compile_thumb_cp_section(
        asm_src, "BUILD_TSFT_BB4", ".text.tsft_bb4", "tsft_bb4_r5",
        TSFT_BB4_VA, TSFT_BB4_LEN, extra_lds=f1_lds
    )
    fn_bb4_r5 = bb4_syms["tsft_bb4_r5"]
    assert fn_bb4_r5 == TSFT_BB4_VA

    s6_lds = "\n".join([
        f1_lds,
        f"tsft_s6_ts_resume   = 0x{0x00485F9E | 1:08x};",
        f"tsft_s6_stock_entry = 0x{0x00485FD8 | 1:08x};",
    ])
    s6_blob, s6_syms = compile_thumb_cp_section(
        asm_src, "BUILD_TSFT_S6", ".text.tsft_s6", "tsft_s6_mode1a",
        TSFT_S6_VA, TSFT_S6_LEN, extra_lds=s6_lds
    )
    fn_s6_mode1a = s6_syms["tsft_s6_mode1a"]
    assert fn_s6_mode1a == TSFT_S6_VA
    s6_dis = [f"{i.mnemonic} {i.op_str}" for i in mdt.disasm(s6_blob, TSFT_S6_VA)]
    assert "beq #0x485f9e" in s6_dis and "b #0x485fd8" in s6_dis, f"Bad s6 branches: {s6_dis}"

    s4pred_blob, s4pred_syms = compile_thumb_cp_section(
        asm_src, "BUILD_TSFT_S4PRED", ".text.tsft_s4pred", "tsft_is_s4_defer",
        TSFT_S4PRED_VA, TSFT_S4PRED_LEN, extra_lds=f1_lds
    )
    fn_s4_defer = s4pred_syms["tsft_is_s4_defer"]
    assert fn_s4_defer == TSFT_S4PRED_VA

    s4pred_lds = f"{f1_lds}\ntsft_is_s4_defer = 0x{fn_s4_defer | 1:08x};"

    db15_blob, db15_syms = compile_thumb_cp_section(
        asm_src, "BUILD_TSFT_DB15", ".text.tsft_db15", "tsft_defer_b15ea0",
        TSFT_DB15_VA, TSFT_DB15_LEN, extra_lds=s4pred_lds
    )
    fn_db15 = db15_syms["tsft_defer_b15ea0"]
    assert fn_db15 == TSFT_DB15_VA

    db17_blob, db17_syms = compile_thumb_cp_section(
        asm_src, "BUILD_TSFT_DB17", ".text.tsft_db17", "tsft_defer_b17422",
        TSFT_DB17_VA, TSFT_DB17_LEN, extra_lds=s4pred_lds
    )
    fn_db17 = db17_syms["tsft_defer_b17422"]
    assert fn_db17 == TSFT_DB17_VA

    s5s0_lds = "\n".join([
        f"stock_s5_49b67c = 0x{0x0049B67C | 1:08x};",
        f"stock_s5_496d48 = 0x{0x00496D48 | 1:08x};",
    ])
    s5s0_blob, s5s0_syms = compile_thumb_cp_section(
        asm_src, "BUILD_TSFT_S5S0", ".text.tsft_s5s0", "tsft_s5_step0",
        TSFT_S5S0_VA, TSFT_S5S0_LEN, extra_lds=s5s0_lds
    )
    fn_s5_step0 = s5s0_syms["tsft_s5_step0"]
    assert fn_s5_step0 == TSFT_S5S0_VA
    s5s0_dis = [f"{i.mnemonic} {i.op_str}" for i in mdt.disasm(s5s0_blob, TSFT_S5S0_VA)]
    assert "bl #0x49b67c" in s5s0_dis and "bl #0x496d48" in s5s0_dis, f"Bad s5s0 calls: {s5s0_dis}"

    iscap_blob, _ = compile_thumb_cp_section(
        asm_src, "BUILD_TSFT_IS_CAP", ".text.tsft_is_cap", "tsft_is_timeshift_capture",
        TSFT_ISCAP_VA, TSFT_ISCAP_LEN, extra_lds=f1_lds
    )
    assert iscap_blob[-2:] == bytes.fromhex("7047"), "tsft_is_timeshift_capture must end at stock 0x00b37128: bx lr"

    qcfg_blob, _ = compile_thumb_cp_section(
        asm_src, "BUILD_TSFT_QCFG", ".text.tsft_qcfg", "tsft_queue_cfg",
        TSFT_QCFG_VA, TSFT_QCFG_LEN
    )
    assert qcfg_blob[0x22:0x24] == bytes.fromhex("7047"), "tsft_queue_cfg +0x22 (0x00b11d6e) must be bx lr for 0x00b11d34 cbnz!"

    # Verify stock instructions at all 7 redirected 4-byte `bl`/`b.w` sites:
    #   - 3 S1/AF-ON trigger config readers (0x004b51d8, 0x004b5304, 0x004b555a)
    #   - Stage 5 selector ONLY (0x00481972; Stage 4 0x0048461c stays 100% stock non-stacked!)
    #   - S5[9] Step 0 non-stacked PreReview LiveView handoff (0x00481c2c)
    #   - Stage 4->6 deferral hooks in 0x00b15ea0 (0x00b15ea4) & 0x00b17422 (0x00b1742a)
    call_sites = [
        (0x004B51D8, bytes.fromhex("96f8f100"), enc_bl_t1(0x004B51D8, fn_f1_r0),    f"bl #0x{fn_f1_r0:x}"),
        (0x004B5304, bytes.fromhex("9af8f120"), enc_bl_t1(0x004B5304, fn_f1_r2),    f"bl #0x{fn_f1_r2:x}"),
        (0x004B555A, bytes.fromhex("90f8f100"), enc_bl_t1(0x004B555A, fn_f1_r0),    f"bl #0x{fn_f1_r0:x}"),
        (0x00481972, bytes.fromhex("d5f8b40b"), enc_bl_t1(0x00481972, fn_bb4_r5),   f"bl #0x{fn_bb4_r5:x}"),
        (0x00481C2C, bytes.fromhex("19f026bd"), enc_bw_t4(0x00481C2C, fn_s5_step0), f"b.w #0x{fn_s5_step0:x}"),
        (0x00B15EA4, bytes.fromhex("86b00446"), enc_bl_t1(0x00B15EA4, fn_db15),     f"bl #0x{fn_db15:x}"),
        (0x00B1742A, bytes.fromhex("81b00468"), enc_bl_t1(0x00B1742A, fn_db17),     f"bl #0x{fn_db17:x}"),
    ]
    for sva, old4, new4, want_dis in call_sites:
        assert cp_bytes[sva - CP_BASE : sva - CP_BASE + 4] == old4, f"Stock mismatch @ 0x{sva:x}"
        ins = list(mdt.disasm(new4, sva))
        assert len(ins) == 1 and f"{ins[0].mnemonic} {ins[0].op_str}" == want_dis, (
            f"Bad encoding @ 0x{sva:x}: got {[f'{i.mnemonic} {i.op_str}' for i in ins]}, want {want_dis}"
        )

    # Verify stock bytes at all vacating short branches & TBB1/TBB2 tables:
    assert cp_bytes[0x00485F80 - CP_BASE : 0x00485F82 - CP_BASE] == bytes.fromhex("32d8")
    assert cp_bytes[0x00485FDE - CP_BASE : 0x00485FE0 - CP_BASE] == bytes.fromhex("25d2")
    assert cp_bytes[0x00B1DB30 - CP_BASE : 0x00B1DB32 - CP_BASE] == bytes.fromhex("06d1")
    assert cp_bytes[0x00B1DB5C - CP_BASE : 0x00B1DB60 - CP_BASE] == bytes.fromhex("012080bd")
    assert cp_bytes[0x00B11D34 - CP_BASE : 0x00B11D38 - CP_BASE] == bytes.fromhex("51b14cf6")
    assert cp_bytes[0x00B11DD6 - CP_BASE : 0x00B11DD8 - CP_BASE] == bytes.fromhex("79b1")
    assert cp_bytes[0x00B164B8 - CP_BASE : 0x00B164BA - CP_BASE] == bytes.fromhex("0fd1")

    tbb1_old = cp_bytes[0x00485F62 - CP_BASE : 0x00485F62 - CP_BASE + 15]
    tbb2_old = cp_bytes[0x00485F86 - CP_BASE : 0x00485F86 - CP_BASE + 9]
    assert tbb1_old == bytes.fromhex("082d43435043393b43434343080817")
    assert tbb2_old == bytes.fromhex("3e053e47313131311b")
    tbb1_new = bytearray(tbb1_old)
    for idx in (2, 3, 5, 8, 9, 10, 11):
        assert 0x00485F62 + 2 * tbb1_new[idx] == 0x00485FE8
        tbb1_new[idx] = (0x00486000 - 0x00485F62) // 2  # 0x4f
    assert 0x00485F62 + 2 * tbb1_new[7] == 0x00485FD8
    tbb1_new[7] = (TSFT_S6_VA - 0x00485F62) // 2        # 0x65
    tbb2_new = bytearray(tbb2_old)
    for idx in (4, 5, 6, 7):
        assert 0x00485F86 + 2 * tbb2_new[idx] == 0x00485FE8
        tbb2_new[idx] = (0x00486000 - 0x00485F86) // 2  # 0x3d

    # Build aligned 4-byte ram_words (VACATING BRANCHES & HELPERS FIRST, TBB/CALLSITE REDIRECTS LAST!)
    mod_cp = bytearray(cp_bytes)
    mod_cp[TSFT_CAVE_VA   - CP_BASE : TSFT_CAVE_VA   - CP_BASE + TSFT_CAVE_LEN]   = cave_blob
    mod_cp[0x00485F80     - CP_BASE : 0x00485F82     - CP_BASE]                   = bytes.fromhex("3ed8")
    mod_cp[0x00485FDE     - CP_BASE : 0x00485FE0     - CP_BASE]                   = bytes.fromhex("30d2")
    mod_cp[0x00B1DB5C     - CP_BASE : 0x00B1DB60     - CP_BASE]                   = bytes.fromhex("01207047")
    mod_cp[0x00B1DB30     - CP_BASE : 0x00B1DB32     - CP_BASE]                   = bytes.fromhex("14d1")
    mod_cp[0x00B11DD6     - CP_BASE : 0x00B11DD8     - CP_BASE]                   = bytes.fromhex("19b3")
    mod_cp[0x00B164B8     - CP_BASE : 0x00B164BA     - CP_BASE]                   = bytes.fromhex("0fe0")
    mod_cp[TSFT_QCFG_VA   - CP_BASE : TSFT_QCFG_VA   - CP_BASE + TSFT_QCFG_LEN]   = qcfg_blob
    mod_cp[0x00B11D34     - CP_BASE : 0x00B11D38     - CP_BASE]                   = bytes.fromhex("d9b909e0")
    mod_cp[TSFT_BB4_VA    - CP_BASE : TSFT_BB4_VA    - CP_BASE + TSFT_BB4_LEN]    = bb4_blob
    mod_cp[TSFT_S6_VA     - CP_BASE : TSFT_S6_VA     - CP_BASE + TSFT_S6_LEN]     = s6_blob
    mod_cp[TSFT_S4PRED_VA - CP_BASE : TSFT_S4PRED_VA - CP_BASE + TSFT_S4PRED_LEN] = s4pred_blob
    mod_cp[TSFT_DB15_VA   - CP_BASE : TSFT_DB15_VA   - CP_BASE + TSFT_DB15_LEN]   = db15_blob
    mod_cp[TSFT_DB17_VA   - CP_BASE : TSFT_DB17_VA   - CP_BASE + TSFT_DB17_LEN]   = db17_blob
    mod_cp[TSFT_S5S0_VA   - CP_BASE : TSFT_S5S0_VA   - CP_BASE + TSFT_S5S0_LEN]   = s5s0_blob
    mod_cp[0x00485F62     - CP_BASE : 0x00485F62     - CP_BASE + 15]              = bytes(tbb1_new)
    mod_cp[0x00485F86     - CP_BASE : 0x00485F86     - CP_BASE + 9]               = bytes(tbb2_new)
    mod_cp[TSFT_ISCAP_VA  - CP_BASE : TSFT_ISCAP_VA  - CP_BASE + TSFT_ISCAP_LEN]  = iscap_blob
    for sva, _, new4, _ in call_sites:
        mod_cp[sva - CP_BASE : sva - CP_BASE + 4] = new4

    # Double-check Stage 4 selector 0x0048461c is 100% untouched stock!
    assert mod_cp[0x0048461C - CP_BASE : 0x00484620 - CP_BASE] == cp_bytes[0x0048461C - CP_BASE : 0x00484620 - CP_BASE]

    patch_windows = [
        (TSFT_CAVE_VA,   TSFT_CAVE_VA   + TSFT_CAVE_LEN),        # 1. Veneer cave @ 0x00522370 FIRST
        (0x00485F80,     0x00485F84),                            # 2. Vacate 0x00485fe8 (`bhi #0x486000`)
        (0x00485FDC,     0x00485FE0),                            # 3. Vacate 0x0048602c (`bhs #0x486042`)
        (0x00B1DB5C,     0x00B1DB60),                            # 4. Prepare 0x00b1db5c (`movs r0,#1; bx lr`)
        (0x00B1DB30,     0x00B1DB34),                            # 5. Vacate 0x00b1db40..5c (`bne #0xb1db5c`)
        (0x00B11DD4,     0x00B11DD8),                            # 6. Vacate 0x00b11df8..10 (`cbz r1,#0xb11e20`)
        (0x00B164B8,     0x00B164BC),                            # 7. Vacate 0x00b164bc..d8 (`b #0xb164da`)
        (TSFT_QCFG_VA,   TSFT_QCFG_VA   + TSFT_QCFG_LEN),        # 8. Write tsft_queue_cfg @ 0x00b11d4c (places `bx lr` @ 0xb11d6e)
        (0x00B11D34,     0x00B11D38),                            # 9. Vacate 0x00b11d38..4c (`cbnz r1,#0xb11d6e; b #0xb11d4c`)
        (TSFT_BB4_VA,    TSFT_BB4_VA    + TSFT_BB4_LEN),         # 10. Write tsft_bb4_r5 @ 0x00485fe8
        (TSFT_S6_VA & ~3, (TSFT_S6_VA + TSFT_S6_LEN + 3) & ~3),  # 11. Write tsft_s6_mode1a @ 0x0048602c
        (TSFT_S4PRED_VA, TSFT_S4PRED_VA + TSFT_S4PRED_LEN),      # 12. Write tsft_is_s4_defer @ 0x00b1db40
        (TSFT_DB15_VA,   TSFT_DB15_VA   + TSFT_DB15_LEN),        # 13. Write tsft_defer_b15ea0 @ 0x00b11d38
        (TSFT_DB17_VA,   TSFT_DB17_VA   + TSFT_DB17_LEN),        # 14. Write tsft_defer_b17422 @ 0x00b11df8
        (TSFT_S5S0_VA,   TSFT_S5S0_VA   + TSFT_S5S0_LEN),        # 15. Write tsft_s5_step0 @ 0x00b164bc
        (0x00485F64,     0x00485F70),                            # 16. Redirect TBB1 -> 0x486000 & 0x48602c
        (0x00485F88,     0x00485F90),                            # 17. Redirect TBB2 -> 0x486000
        (TSFT_ISCAP_VA & ~3, (TSFT_ISCAP_VA + TSFT_ISCAP_LEN + 3) & ~3),
        (0x004B51D8,     0x004B51DC),
        (0x004B5304,     0x004B5308),
        (0x004B5558,     0x004B5560),
        (0x00481970,     0x00481978),
        (0x00481C2C,     0x00481C30),
        (0x00B15EA4,     0x00B15EA8),
        (0x00B17428,     0x00B17430),
    ]
    cp_words = []
    seen_vas = set()
    for w_lo, w_hi in patch_windows:
        for wva in range(w_lo, w_hi, 4):
            ow = cp_bytes[wva - CP_BASE : wva - CP_BASE + 4]
            nw = bytes(mod_cp[wva - CP_BASE : wva - CP_BASE + 4])
            if ow != nw:
                assert wva not in seen_vas, f"Duplicate CP patch word @ 0x{wva:08x}"
                assert RX_LO <= wva < RX_HI, f"CP .text patch 0x{wva:08x} outside MMU RX .text [0x{RX_LO:08x}..0x{RX_HI:08x})!"
                seen_vas.add(wva)
                cp_words.append((wva, ow, nw))

    # Ensure every single diff between mod_cp and cp_bytes is covered by cp_words!
    for off in range(0, len(cp_bytes), 4):
        if mod_cp[off : off + 4] != cp_bytes[off : off + 4]:
            assert (CP_BASE + off) in seen_vas, f"Uncovered diff @ 0x{CP_BASE + off:08x}!"

    cp_guards = [
        (0x00522360, cp_bytes[0x00522360 - CP_BASE : 0x00522370 - CP_BASE]),
        (0x00522398, cp_bytes[0x00522398 - CP_BASE : 0x005223A8 - CP_BASE]),
        (0x00B370E8, cp_bytes[0x00B370E8 - CP_BASE : 0x00B370F8 - CP_BASE]),
        (0x00B37128, cp_bytes[0x00B37128 - CP_BASE : 0x00B37138 - CP_BASE]),
        (0x00B11D24, cp_bytes[0x00B11D24 - CP_BASE : 0x00B11D34 - CP_BASE]),
        (0x00B11D78, cp_bytes[0x00B11D78 - CP_BASE : 0x00B11D88 - CP_BASE]),
        (0x00B11DC4, cp_bytes[0x00B11DC4 - CP_BASE : 0x00B11DD4 - CP_BASE]),
        (0x00B11E10, cp_bytes[0x00B11E10 - CP_BASE : 0x00B11E20 - CP_BASE]),
        (0x004B51C8, cp_bytes[0x004B51C8 - CP_BASE : 0x004B51D8 - CP_BASE]),
        (0x004B52F4, cp_bytes[0x004B52F4 - CP_BASE : 0x004B5304 - CP_BASE]),
        (0x004B5548, cp_bytes[0x004B5548 - CP_BASE : 0x004B5558 - CP_BASE]),
        (0x004B5560, cp_bytes[0x004B5560 - CP_BASE : 0x004B5570 - CP_BASE]),
        (0x00484610, cp_bytes[0x00484610 - CP_BASE : 0x00484620 - CP_BASE]),  # Proves Stage 4 0x0048461c is stock!
        (0x00481960, cp_bytes[0x00481960 - CP_BASE : 0x00481970 - CP_BASE]),
        (0x00481978, cp_bytes[0x00481978 - CP_BASE : 0x00481988 - CP_BASE]),
        (0x00481C1C, cp_bytes[0x00481C1C - CP_BASE : 0x00481C2C - CP_BASE]),
        (0x00481C30, cp_bytes[0x00481C30 - CP_BASE : 0x00481C40 - CP_BASE]),
        (0x00485F50, cp_bytes[0x00485F50 - CP_BASE : 0x00485F60 - CP_BASE]),
        (0x00485FC8, cp_bytes[0x00485FC8 - CP_BASE : 0x00485FD8 - CP_BASE]),
        (0x00486004, cp_bytes[0x00486004 - CP_BASE : 0x00486014 - CP_BASE]),
        (0x00486044, cp_bytes[0x00486044 - CP_BASE : 0x00486054 - CP_BASE]),
        (0x00B1DB20, cp_bytes[0x00B1DB20 - CP_BASE : 0x00B1DB30 - CP_BASE]),
        (0x00B1DB60, cp_bytes[0x00B1DB60 - CP_BASE : 0x00B1DB70 - CP_BASE]),
        (0x00B164A8, cp_bytes[0x00B164A8 - CP_BASE : 0x00B164B8 - CP_BASE]),
        (0x00B164D8, cp_bytes[0x00B164D8 - CP_BASE : 0x00B164E8 - CP_BASE]),
        (0x00B15E94, cp_bytes[0x00B15E94 - CP_BASE : 0x00B15EA4 - CP_BASE]),
        (0x00B15EA8, cp_bytes[0x00B15EA8 - CP_BASE : 0x00B15EB8 - CP_BASE]),
        (0x00B17418, cp_bytes[0x00B17418 - CP_BASE : 0x00B17428 - CP_BASE]),
        (0x00B17430, cp_bytes[0x00B17430 - CP_BASE : 0x00B17440 - CP_BASE]),
    ]
    for gva, gb in cp_guards:
        assert (gva & 3) == 0 and len(gb) == 16
        for wva, _, _ in cp_words:
            assert not (gva < wva + 4 and wva < gva + len(gb)), f"CP guard 0x{gva:x} overlaps write 0x{wva:x}"
            assert not (0x01A533A4 <= wva < 0x01A538E4), f"Forbidden BKID write 0x{wva:x}"
        assert not (0x01A533A4 < gva + 16 and gva < 0x01A538E4), f"Forbidden BKID guard 0x{gva:x}"

    # Cross-check zero CP collisions against ALL deployed expected_words_*.h!
    word_re  = re.compile(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*\{[^}]*\}\s*,\s*\{[^}]*\}\s*\}")
    guard_re = re.compile(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*(\d+)\s*,\s*\{[^}]*\}\s*\}")
    ours_w = {b for wva, _, _ in cp_words for b in range(wva, wva + 4)}
    ours_g = {b for gva, gb in cp_guards for b in range(gva, gva + len(gb))}
    for hp in sorted(HELPER.glob("expected_words_*.h")):
        if hp.name == f"expected_words_{CP_DESIGN}.h":
            continue
        htxt = hp.read_text(encoding="utf-8", errors="replace")
        mw = re.search(r"ram_words\[\]\s*=\s*\{(.*?)\n\};", htxt, re.S)
        if mw:
            for m in word_re.finditer(mw.group(1)):
                ova = int(m.group(1), 16)
                for b in range(ova, ova + 4):
                    assert b not in ours_w and b not in ours_g, f"CP collision with {hp.name} write 0x{ova:x}"
        mg = re.search(r"ram_guards\[\]\s*=\s*\{(.*?)\n\};", htxt, re.S)
        if mg:
            for m in guard_re.finditer(mg.group(1)):
                ova, oln = int(m.group(1), 16), int(m.group(2))
                for b in range(ova, ova + oln):
                    assert b not in ours_w, f"CP guard collision with {hp.name} guard 0x{ova:x}"

    # ARMv7-R CP Oracle Proofs on patched CP RAM image!
    patched_ram = bytearray(RAM_END - CP_BASE)
    patched_ram[:len(mod_cp)] = mod_cp

    # Oracle Proof A: Cold boot / disarmed ('TSFT' == 0), EVEN WHEN 0x01a53494..97 holds poisoned NVRAM residue!
    sim_cold = ARMv7ROracleSim(bytearray(patched_ram))
    sim_cold.write_bytes_raw(0x01A53494, bytes([0x10, 0x11, 0x01, 50]))  # Poison BKID RAM to prove 100% ignored!
    obj_va = 0x01A444F4
    sim_cold.write_bytes_raw(obj_va, b"\x00" * 0x40)
    sim_cold.call(0x00B11D32 | 1, r0=obj_va, max_steps=500)
    assert sim_cold.read_u32(obj_va + 0x14) == 1 and sim_cold.read_u32(obj_va + 0x18) == 0, \
        "Cold-boot TimeshiftQueueCfg must return 100% stock (cnt=1, ms=0) even if BKID 0x01a53494..97 is poisoned!"
    # Verify vacating branches in 0x00B11D32 ([r0+0x1c]!=0), 0x00B11DD6 (r1==0), 0x00B164B0 ([ctx+0x9cc] in {0,3}), 0x00B1DB2A:
    sim_cold.write_u32(obj_va + 0x14, 0xCAFEBABE)
    sim_cold.write_u32(obj_va + 0x1C, 2)  # busy state -> cbnz r1, #0xb11d6e -> immediate bx lr!
    sim_cold.call(0x00B11D32 | 1, r0=obj_va, max_steps=100)
    assert sim_cold.read_u32(obj_va + 0x14) == 0xCAFEBABE, "0x00B11D32 busy guard must return without overwriting!"
    sim_cold.call(0x00B11DD6 | 1, r0=obj_va, r1=0, max_steps=100)  # null guard -> cbz r1, #0xb11e20 -> bx lr!
    t_ctx, t_job = 0x01A60000, 0x01A68000
    sim_cold.write_bytes_raw(t_ctx, b"\x00" * 0x6800)
    sim_cold.write_u32(t_job, t_ctx)
    for c9cc in (0, 3):
        sim_cold.write_u32(t_ctx + 0x9CC, c9cc)
        assert sim_cold.call(0x00B164B0 | 1, r0=t_job, max_steps=100) == 0
    for bb4_v in (0, 3):
        sim_cold.write_u32(t_ctx + 0xBB4, bb4_v)
        assert sim_cold.call(0x00B1DB2A | 1, r0=t_ctx, max_steps=100) == 1

    for cm in (0, 1, 0x1A, 0x21):
        assert sim_cold.call(0x00B370FA | 1, r0=cm, max_steps=200) == 0, \
            f"Cold-boot is_timeshift_capture(mode={cm}) must return 0!"
    assert sim_cold.call(fn_f1_r0 | 1, r0=0xDEADBEEF) == 0
    assert sim_cold.call(fn_f1_r2 | 1, r0=0x12345678, r2=0xAA) == 0x12345678 and sim_cold.regs[2] == 0

    # Oracle Proof B: Armed 'TSFT' mailbox @ 0x00115880 while 0x01a53494..97 == 0x00000000 untouched stock!
    for dur_cs, exp_ms in [(30, 300), (50, 500), (100, 1000)]:
        sim = ARMv7ROracleSim(bytearray(patched_ram))
        assert sim.read_u32(0x01A53494) == 0, "Stock 0x01a53494..97 must start 0"
        mb = struct.pack("<5I", MAGIC, 2, 1 | (0x11 << 8) | (1 << 16) | (dur_cs << 24), 1,
                         0x10 | (0x11 << 8) | (1 << 16) | (dur_cs << 24))
        sim.write_bytes_raw(TSFT_MAILBOX_VA, mb.ljust(64, b"\x00"))
        sim.write_bytes_raw(obj_va, b"\x00" * 0x40)
        sim.call(0x00B11D32 | 1, r0=obj_va, max_steps=500)
        assert sim.read_u32(obj_va + 0x14) == 0 and sim.read_u32(obj_va + 0x18) == exp_ms, \
            f"Armed TimeshiftQueueCfg(dur={dur_cs}) failed"
        assert sim.read_u32(0x01A53494) == 0, "0x01a53494..97 must remain 0!"

    for gate_b, trig_b, cap_mode, exp_ret in [
        (0x00, 0x11, 1,    0),
        (0x10, 0x00, 1,    0),
        (0x10, 0xFF, 1,    0),
        (0x10, 0x11, 1,    1),
        (0x10, 0x21, 0x1A, 1),
        (0x10, 0x21, 0x21, 1),
        (0x10, 0x11, 0,    0),
    ]:
        sim2 = ARMv7ROracleSim(bytearray(patched_ram))
        mb2 = struct.pack("<5I", MAGIC, 2, 1 | (trig_b << 8) | (1 << 16) | (50 << 24), 1,
                          gate_b | (trig_b << 8) | (1 << 16) | (50 << 24))
        sim2.write_bytes_raw(TSFT_MAILBOX_VA, mb2.ljust(64, b"\x00"))
        got = sim2.call(0x00B370FA | 1, r0=cap_mode, max_steps=200)
        assert got == exp_ret, f"Armed is_timeshift_capture({gate_b:#x},{trig_b:#x},{cap_mode:#x})={got} != {exp_ret}"
        if trig_b in (0x11, 0x21):
            assert sim2.call(fn_f1_r0 | 1, r0=0) == trig_b
            assert sim2.call(fn_f1_r2 | 1, r0=0x12345678) == 0x12345678 and sim2.regs[2] == trig_b
        assert sim2.read_u32(0x01A53494) == 0

    # Oracle Proof C: End-to-End Non-Stacked IMX410 Pipeline (Stage 4 -> Stage 5 S5[9] + PreReview -> Stage 6..17)!
    stock_full_ram = bytearray(RAM_END - CP_BASE)
    stock_full_ram[:len(cp_bytes)] = cp_bytes

    def _prep_pipe_sim(armed: bool, fmt_code: int = 2, use_stock: bool = False):
        s = ARMv7ROracleSim(bytearray(stock_full_ram if use_stock else patched_ram))
        for stub_va in (0x00B1A5CA, 0x004A6B50, 0x00B4457A):
            s.write_bytes_raw(stub_va, bytes.fromhex("7047"))
        s.write_bytes_raw(0x00B19B90, bytes.fromhex("00207047"))  # movs r0, #0; bx lr
        s.write_bytes_raw(0x00B198E0, bytes([fmt_code, 0x20, 0x70, 0x47]))  # movs r0, #fmt; bx lr
        for idx in range(60):
            s.write_u32(0x01A4F94C + idx * 0x14 + 8, 0x5400 + idx)
        for idx in range(12):
            s.write_u32(0x01A4FE38 + idx * 0x14 + 8, 0x5500 + idx)
        if armed:
            mb_arm = struct.pack("<5I", MAGIC, 2, 1 | (0x11 << 8) | (1 << 16) | (50 << 24), 1,
                                 0x10 | (0x11 << 8) | (1 << 16) | (50 << 24))
            s.write_bytes_raw(TSFT_MAILBOX_VA, mb_arm.ljust(64, b"\x00"))
        return s

    ctx_va = 0x01A60000
    job_va = 0x01A68000
    out_va = 0x01A68100

    # C1. Disarmed / cold-boot ('TSFT' == 0): Stage 4 matches 100% unpatched stock non-stacked S4, Stage 5 keeps S5[4]!
    stock_s4_by_fmt = {}
    for fmt_c in (1, 2, 3):
        sstk = _prep_pipe_sim(armed=False, fmt_code=fmt_c, use_stock=True)
        sstk.write_bytes_raw(ctx_va, b"\x00" * 0x6800)
        sstk.write_u32(ctx_va + 0xBB4, 0)
        sstk.write_u32(ctx_va + 0x66E8, 2)
        sstk.write_u32(job_va, ctx_va)
        sstk.call(0x004845AC | 1, r0=out_va, r1=job_va, max_steps=600)
        stk_tag = sstk.read_u32(out_va + 8)
        assert stk_tag not in (0x5400 + 21, 0x5400 + 35, 0x5400 + 51)
        stock_s4_by_fmt[fmt_c] = stk_tag

        sd = _prep_pipe_sim(armed=False, fmt_code=fmt_c)
        sd.write_bytes_raw(ctx_va, b"\x00" * 0x6800)
        sd.write_u32(ctx_va + 0xBB4, 0)
        sd.write_u32(ctx_va + 0x66E8, 2)
        sd.write_u32(job_va, ctx_va)
        sd.call(0x004845AC | 1, r0=out_va, r1=job_va, max_steps=600)
        assert sd.read_u32(out_va + 8) == stk_tag, f"Disarmed Stage 4 fmt={fmt_c} != stock {stk_tag:#x}!"
        sd.call(0x004818D4 | 1, r0=out_va, r1=job_va, max_steps=600)
        assert sd.read_u32(out_va + 8) == (0x5500 + 4), "Disarmed Stage 5 must take stock S5[4]!"
    sd1a = _prep_pipe_sim(armed=False)
    sd1a.write_bytes_raw(ctx_va, b"\x00" * 0x6800)
    sd1a.write_u32(ctx_va + 0x210, 0x1A)
    sd1a.write_u32(ctx_va + 0x66E8, 2)
    assert sd1a.call(0x00485F00 | 1, r0=ctx_va, max_steps=400) == 2, "Disarmed 0x1a must return stock Profile[2]!"

    # C2. Armed ('TSFT' == 0x54465354) + non-Timeshift shot ([ctx+0x66e8] == 1): 100% stock non-TSFT paths!
    sn = _prep_pipe_sim(armed=True, fmt_code=2)
    sn.write_bytes_raw(ctx_va, b"\x00" * 0x6800)
    sn.write_u32(ctx_va + 0xBB4, 0)
    sn.write_u32(ctx_va + 0x210, 0x1A)
    sn.write_u32(ctx_va + 0x66E8, 1)
    sn.write_u32(job_va, ctx_va)
    sn.call(0x004845AC | 1, r0=out_va, r1=job_va, max_steps=600)
    assert sn.read_u32(out_va + 8) == (0x5400 + 30), "Armed non-TSFT JPEG must keep stock S4[30]!"
    sn.call(0x004818D4 | 1, r0=out_va, r1=job_va, max_steps=600)
    assert sn.read_u32(out_va + 8) == (0x5500 + 4), "Armed non-TSFT must keep stock S5[4]!"
    assert sn.call(0x00485F00 | 1, r0=ctx_va, max_steps=400) == 2, "Armed non-TSFT 0x1a must keep stock Profile[2]!"

    # C3. Armed ('TSFT' == 0x54465354) + Timeshift pre-capture frame ([ctx+0x66e8] == 2, non-stacked [ctx+0xbb4] == 0):
    #     1. Stage 4 MUST keep non-stacked S4[16] (RAW), S4[30] (JPEG/HEIF), S4[45] (RAW+JPEG) — NEVER S4[21,35,51]!
    #     2. Stage 5 MUST select S5[9] (TimeshiftQueue Push) without mutating [ctx+0xbb4]!
    for fmt_c in (1, 2, 3):
        sa = _prep_pipe_sim(armed=True, fmt_code=fmt_c)
        sa.write_bytes_raw(ctx_va, b"\x00" * 0x6800)
        sa.write_u32(ctx_va + 0xBB4, 0)
        sa.write_u32(ctx_va + 0x66E8, 2)
        sa.write_u32(job_va, ctx_va)
        sa.call(0x004845AC | 1, r0=out_va, r1=job_va, max_steps=600)
        assert sa.read_u32(out_va + 8) == stock_s4_by_fmt[fmt_c], f"Stage 4 fmt={fmt_c} must match 100% stock non-stacked S4!"
        assert sa.read_u32(ctx_va + 0xBB4) == 0, "[ctx+0xbb4] must NEVER be mutated in RAM!"
        sa.call(0x004818D4 | 1, r0=out_va, r1=job_va, max_steps=600)
        assert sa.read_u32(out_va + 8) == (0x5500 + 9), "Stage 5 must select S5[9] TimeshiftPush!"
        assert sa.read_u32(ctx_va + 0xBB4) == 0

    # C4. Stage 4 -> Stage 6 Deferral Proof on 0x00B15EA0 & 0x00B17422:
    for armed_f, stage_id, s66e8, want_defer in [
        (True,  4, 2, True),   # Armed TSFT in Stage 4 -> DEFERRED (returns 0 immediately, body NOT entered!)
        (True,  6, 2, False),  # Armed TSFT in Stage 6 -> RUNS ONCE!
        (True,  4, 1, False),  # Armed non-TSFT in Stage 4 -> RUNS NORMALLY!
        (False, 4, 2, False),  # Disarmed in Stage 4 -> RUNS NORMALLY!
    ]:
        sdef = _prep_pipe_sim(armed=armed_f)
        # Sentinel body @ 0x00B15EA8: Return r4 (must equal job_va!), balance sp (+0x18 + pop {r4,r6,r7,pc})
        sdef.write_bytes_raw(0x00B15EA8, bytes.fromhex("204606b0d0bd"))
        # Sentinel body @ 0x00B1742E: Return r4 (must equal ctx_va!), balance sp (+4 + pop.w {r8..fp} + pop {r4..r7,pc})
        sdef.write_bytes_raw(0x00B1742E, bytes.fromhex("204601b0bde8000ff0bd"))
        sdef.write_bytes_raw(ctx_va, b"\x00" * 0x6800)
        sdef.write_u32(ctx_va + 0x66E8, s66e8)
        sdef.write_u32(job_va, ctx_va)
        sdef.write_u32(job_va + 0x20, stage_id)

        init_sp = 0x01B7E000
        r_b15 = sdef.call(0x00B15EA0 | 1, r0=job_va, max_steps=200)
        assert sdef.regs[13] == init_sp, f"0x00B15EA0 SP leak: {sdef.regs[13]:#x} != {init_sp:#x}"
        assert r_b15 == (0 if want_defer else job_va), f"0x00B15EA0({armed_f},{stage_id},{s66e8})={r_b15:#x}"

        r_b17 = sdef.call(0x00B17422 | 1, r0=job_va, max_steps=200)
        assert sdef.regs[13] == init_sp, f"0x00B17422 SP leak: {sdef.regs[13]:#x} != {init_sp:#x}"
        assert r_b17 == (0 if want_defer else ctx_va), f"0x00B17422({armed_f},{stage_id},{s66e8})={r_b17:#x}"

    # C5. S5[9] (0x00481C18) Step 0 Non-Stacked PreReview Handoff Proof:
    for bb4_v, b67c_ret, exp_6d48_calls, exp_ret in [
        (0, 0, 1, 0),  # Non-stacked IMX410 (bb4=0), 49b67c ok -> MUST chain 0x00496d48 LiveView PreReview!
        (0, 3, 0, 3),  # Non-stacked IMX410, 49b67c retry=3 -> propagates 3 without calling 0x00496d48!
        (4, 0, 0, 0),  # Stacked sensor (bb4=4) -> skips 0x00496d48!
    ]:
        ss5 = _prep_pipe_sim(armed=True)
        # Stub 0x0049B67C: increment [0x01a70000], return b67c_ret
        ss5.write_bytes_raw(0x0049B67C, bytes([0x02, 0x49, 0x0A, 0x68, 0x01, 0x32, 0x0A, 0x60, b67c_ret, 0x20, 0x70, 0x47]) + struct.pack("<I", 0x01A70000))
        # Stub 0x00496D48: assert (sp & 7) == 0, increment [0x01a70004], return 0
        ss5.write_bytes_raw(0x00496D48, bytes.fromhex("6a46520705d103490a6801320a600020704700de0400a701"))
        ss5.write_u32(0x01A70000, 0)
        ss5.write_u32(0x01A70004, 0)
        ss5.write_bytes_raw(ctx_va, b"\x00" * 0x6800)
        ss5.write_u32(ctx_va + 0xBB4, bb4_v)
        ss5.write_u32(job_va, ctx_va)
        ss5.write_bytes_raw(job_va + 0x27, b"\x00")  # Step 0 of S5[9]
        init_sp5 = 0x01B7E000
        got_s5 = ss5.call(0x00481C18 | 1, r0=job_va, max_steps=200)
        assert ss5.regs[13] == init_sp5, f"S5[9] Step 0 SP leak: {ss5.regs[13]:#x} != {init_sp5:#x}"
        assert got_s5 == exp_ret
        assert ss5.read_u32(0x01A70000) == 1
        assert ss5.read_u32(0x01A70004) == exp_6d48_calls, f"0x496d48 calls={ss5.read_u32(0x01A70004)} != {exp_6d48_calls}"

    # C6. Stage 6..17 Selector (0x00485F00) across ALL 3 Cont E-Shutter modes {1, 0x1A, 0x21}:
    for cm in (1, 0x1A, 0x21):
        sp6 = _prep_pipe_sim(armed=True)
        sp6.write_bytes_raw(ctx_va, b"\x00" * 0x6800)
        sp6.write_u32(ctx_va + 0xBB4, 0)
        sp6.write_u32(ctx_va + 0x210, cm)
        # 1) PopOne(delete=1) ring-trim / S1-release without S2 ([66e8]=2, [6710]=0) -> Profile[6] (Stage6[8] discard, 0 SD writes!)
        sp6.write_u32(ctx_va + 0x66E8, 2)
        sp6.write_bytes_raw(ctx_va + 0x6710, b"\x00")
        assert sp6.call(0x00485F00 | 1, r0=ctx_va, max_steps=400) == 6, f"cm={cm:#x} PopOne discard must return Profile[6]"
        # 2) Pre-queue abort ([66e8]=3) -> Profile[0]
        sp6.write_u32(ctx_va + 0x66E8, 3)
        assert sp6.call(0x00485F00 | 1, r0=ctx_va, max_steps=400) == 0, f"cm={cm:#x} abort=3 must return Profile[0]"
        # 3) S2 commit 1st frame ([66e8]=2, [6710]=1, [6718]==[208]==7) -> Profile[4] (Stage6[4], sends NID 0x1000 FIRST!)
        sp6.write_u32(ctx_va + 0x66E8, 2)
        sp6.write_bytes_raw(ctx_va + 0x6710, b"\x01")
        sp6.write_u32(ctx_va + 0x208, 7)
        sp6.write_u32(ctx_va + 0x6718, 7)
        assert sp6.call(0x00485F00 | 1, r0=ctx_va, max_steps=400) == 4, f"cm={cm:#x} 1st commit must return Profile[4]"
        # 4) S2 commit 2nd+ frame ([66e8]=2, [6710]=1, [208]=8 != [6718]=7) -> Profile[5] (Stage6[6])
        sp6.write_u32(ctx_va + 0x208, 8)
        assert sp6.call(0x00485F00 | 1, r0=ctx_va, max_steps=400) == 5, f"cm={cm:#x} Nth commit must return Profile[5]"

    spr_dis = _prep_pipe_sim(armed=False)
    spr_dis.write_bytes_raw(ctx_va, b"\x00" * 0x6800)
    for bad_cm in (4, 5, 6, 7, 9, 0x15, 0x16, 0x18, 0x1B, 0x1E, 99):
        spr_dis.write_u32(ctx_va + 0x210, bad_cm)
        assert spr_dis.call(0x00485F00 | 1, r0=ctx_va, max_steps=400) == 0x15, f"bad_cm={bad_cm:#x} != 0x15"
    spr_dis.write_u32(ctx_va + 0x210, 0x1A)
    spr_dis.write_u32(ctx_va + 0xBB4, 3)
    assert spr_dis.call(0x00485F00 | 1, r0=ctx_va, max_steps=400) == 2

    # Regression proof: CP MMU XN=1 boundary MUST raise ExecuteNeverFault if PC ever enters 0x00109000..0x00127fff!
    sxn = ARMv7ROracleSim(bytearray(patched_ram))
    try:
        sxn.call(0x00116A00 | 1, max_steps=4)
        raise AssertionError("Expected ExecuteNeverFault on XN address 0x00116a00!")
    except ExecuteNeverFault:
        pass

    print(f"  ARMv7-R CP Oracle PASSED ({len(cp_words)} words, {len(cp_guards)} guards, Non-Stacked S4 + S4->S6 Defer + S5[9] PreReview + S6[4/6/8] + 0 BKID verified!)")

    # Emit expected_words_precap_ts_cp_c2_v1.h + precap_ts_cp_c2_v1.json + L16/L17 .so
    cp_lines = [
        f"/* Generated by build_precap_timeshift_v1.py: {CP_DESIGN} (Wave 45.1 'TSFT'-gated non-stacked IMX410 pipeline; 0 BKID touches). */",
        f'#define WORDS_DESIGN "{CP_DESIGN}"',
        "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
        "static const struct ram_word ram_words[] = {",
    ]
    for wva, ow, nw in cp_words:
        cp_lines.append(f"    {{ 0x{wva:08x}, {{ {hx(ow)} }}, {{ {hx(nw)} }} }},")
    cp_lines.append("};")
    cp_lines.append("struct ram_guard { u32 address; u32 len; u8 bytes[16]; };")
    cp_lines.append("static const struct ram_guard ram_guards[] = {")
    for gva, gb in cp_guards:
        cp_lines.append(f"    {{ 0x{gva:08x}, {len(gb)}, {{ {fmt16(gb)} }} }},")
    cp_lines.append("};")
    cp_h_txt = "\n".join(cp_lines) + "\n"

    for hdir in {STAGE_DIR, HELPER, KIT_HELPER, _paths.HELPER_DIR}:
        if hdir.is_dir():
            (hdir / f"expected_words_{CP_DESIGN}.h").write_text(cp_h_txt, encoding="utf-8", newline="\n")

    cp_doc = {
        "design": CP_DESIGN,
        "build": "a7c2_201",
        "title": "Wave 45.1 Non-Stacked IMX410 Zero-BKID Pre-Capture Timeshift CP .text Redirect ('TSFT'-gated 0x00115880 mailbox, 0x01a53494..97 untouched)",
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, RAM only",
        "generated_by": "build_precap_timeshift_v1.py",
        "mailbox": f"0x{TSFT_MAILBOX_VA:08x} (64 B W23_TIMESHIFT_REG, magic 0x54465354)",
        "cave": f"0x{TSFT_CAVE_VA:08x}..0x{TSFT_CAVE_VA + TSFT_CAVE_LEN:08x} ({TSFT_CAVE_LEN} B RX .text; Stage4-defer/Stage5/Stage6 100% in-place RX .text)",
        "sites": [{"ram_address": f"0x{wva:x}", "old": ow.hex(), "new": nw.hex()} for wva, ow, nw in cp_words],
        "guards": [{"ram_address": f"0x{gva:x}", "bytes": gb.hex()} for gva, gb in cp_guards],
    }
    cp_json_txt = json.dumps(cp_doc, indent=1) + "\n"
    for ddir in {STAGE_DIR, TEST_DESIGNS, KIT_DESIGNS, _paths.DESIGNS_DIR}:
        if ddir.is_dir():
            (ddir / f"{CP_DESIGN}.json").write_text(cp_json_txt, encoding="utf-8", newline="\n")

    cc_cp = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
        "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    cp_pins = {}
    stage_cp_h = (STAGE_DIR / f"expected_words_{CP_DESIGN}.h").resolve().as_posix()
    for lv in (16, 17):
        so_name = f"libJit_c2_level{lv}_{CP_DESIGN}.so"
        out_so  = STAGE_DIR / so_name
        run(cc_cp + [f"-DLEVEL={lv}", f'-DWORDS_H="{stage_cp_h}"',
                     str(HELPER / "readcheck.c"), str(LIBSC_P), "-o", str(out_so)], cwd=HELPER)
        raw = out_so.read_bytes()
        assert len(raw) <= 65520, f"{so_name} too large: {len(raw)} B"
        sha = hashlib.sha256(raw).hexdigest()
        for c2d in {HELPER_C2, KIT_C2, _paths.HELPER_C2_DIR}:
            if c2d.is_dir():
                (c2d / so_name).write_bytes(raw)
        print(f"BUILT & DEPLOYED {so_name}: {len(raw)} B, SHA256={sha}")
        cp_pins[lv] = (sha, len(raw))
    return cp_pins

def build_label_slots():
    """Return exact (va_a, va_b, exp_a, exp_b, text) label slots on leaf 0x05ab8a90 & rows 2726..2730."""
    slots = []
    a0 = appfw.u32(LEAF_VA + 0x00)
    b0 = appfw.u32(LEAF_VA + 0x0C)
    assert (a0 >> 24) == 2 and (b0 >> 24) == 2, f"Unexpected leaf text IDs: {hex(a0)}, {hex(b0)}"
    slots.append((LEAF_VA + 0x00, LEAF_VA + 0x0C, a0, b0, LABELS_TXT[0]))
    for idx, _ in enumerate(ALIASES):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ra = appfw.u32(rva + 0x08)
        rb = appfw.u32(rva + 0x10)
        assert (ra >> 24) == 2 and (rb >> 24) == 2, f"Unexpected row[{idx}] text IDs: {hex(ra)}, {hex(rb)}"
        slots.append((rva + 0x08, rva + 0x10, ra, rb, LABELS_TXT[idx + 1]))
    return slots


def build_pool_header(path: Path, label_slots):
    g_dm = appfw.words(APPFW_DRIVE_MODE_FN, 5)
    assert g_dm[4] == 0xD65F03C0, f"Drive Mode getter word[4] != RET: 0x{g_dm[4]:08x}"
    assert appfw.u32(0x0598A0E0 + 0x60) == 0 and appfw.u16(0x0598A0E0 + 0x32) == 1
    assert appfw.u32(0x0598A0E0 + 0xB8 + 0x60) == 1 and appfw.u16(0x0598A0E0 + 0xB8 + 0x32) == 1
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

    writes_d.append((LEAF_VA + 0x3E, 1, struct.pack("<H", 0), struct.pack("<H", 1), LEAF_VA + 0x3E - RW_DELTA))

    pb_ds = guards_d + labels_d + writes_d
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - RW_DELTA == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert ob != nb

    pb_s0 = [(0x0000000, 0, appfw.buf[:16], b"")]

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
                assert val not in NVRAM_BLACKLIST, f"{label}: blacklisted NVRAM/BKID target 0x{val:x} @ 0x{ins.address:x}"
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
""", encoding="ascii", newline="\n")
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
        print(f"  Capstone PIC audit PASSED: 0 ADRP, 0 LSE, 0 NVRAM, 0 BKID, lock-free get(), code=0x40..0x{ro_s:x}, total={len(code)} B")
        return bytes(img), len(code), syms


def audit_built_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF"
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
    seen_dirs = set()
    for pdir in (HELPER, KIT_HELPER, HELPER_PP, KIT_PP, W24_ROOT):
        if not pdir.is_dir():
            continue
        rp = pdir.resolve()
        if rp in seen_dirs:
            continue
        seen_dirs.add(rp)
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
    cp_pins = build_and_verify_precap_cp()

    print(f"\n=== Building {DESIGN} ===")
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

    hdr_txt  = "\n".join(out) + "\n"
    hdr_path = STAGE_DIR / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text(hdr_txt, encoding="ascii", newline="\n")
    for pp_dir in (HELPER_PP, KIT_PP, HELPER, KIT_HELPER):
        if pp_dir.is_dir():
            dst_h = pp_dir / f"expected_pb_{DESIGN}.h"
            if pp_dir in (HELPER_PP, KIT_PP) or dst_h.is_file():
                dst_h.write_text(hdr_txt, encoding="ascii", newline="\n")

    des_doc = {
        "design": DESIGN, "build": "a7c2_201", "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": "Wave 45 Zero-BKID Native CP Pre-Capture Timeshift (DMYL-safe, 0 runtime S1 DMA, 0 BKID, paired with precap_cp_c2_v1)",
        "generated_by": "build_precap_timeshift_v1.py", "library": "appFw.so", "levels": [36, 37, 38],
        "companion_cp_design": CP_DESIGN,
        "nvram_writes": 0, "bkid_writes": 0, "rx_cave_bytes": 0, "cp_patches": 0,
        "cp_runtime_dma": [
            {"addr": "0x01a53140", "len": 64, "field": "0x01a5317c unbacked .bss timeshift_enable"},
            {"addr": "0x00115880", "len": 64, "field": "W23_TIMESHIFT_REG 'TSFT' volatile mailbox"},
        ],
        "menu": {
            "leaf_va": hex(LEAF_VA), "didx": hex(LEAF_MID), "group": LEAF_GRP, "sid": hex(LEAF_SID),
            "rows": [{"alias": a, "label": LABELS_TXT[i+1], "row_va": hex(ROW_BASE_VA + i * ROW_BYTES)} for i, a in enumerate(ALIASES)],
        },
        "block": {"magic": hex(MAGIC), "bytes": len(block), "code_bytes": code_bytes, "sha256": blk_sha},
    }
    des_txt = json.dumps(des_doc, indent=2) + "\n"
    for ddir in {STAGE_DIR, TEST_DESIGNS, KIT_DESIGNS, _paths.DESIGNS_DIR}:
        if ddir.is_dir():
            (ddir / f"{DESIGN}.json").write_text(des_txt, encoding="utf-8", newline="\n")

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
        so_name = f"libJit_c2_level{lv}_{DESIGN}.so"
        out_so  = STAGE_DIR / so_name
        extra   = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else []
        run(cc_so + [f"-DLEVEL={lv}", pb_h_arg] + extra + [str(loader_c), "-o", str(out_so)])
        audit_built_so(out_so, lv, block)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        for c2d in {HELPER_C2, KIT_C2, _paths.HELPER_C2_DIR}:
            if c2d.is_dir():
                (c2d / so_name).write_bytes(raw)
        print(f"BUILT & DEPLOYED {so_name}: {len(raw)} B (<= 65520 B), SHA256={sha}")
        pins[lv] = (sha, len(raw))

    # c2_level_run --selftest on ALL 5 .so helpers (L16, L17 precap_cp_c2_v1 + L36, L37, L38 precap_timeshift_c2_v1)!
    c2_dir = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check"
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for lv, (sha, _) in cp_pins.items():
        mod.PINS[(lv, CP_DESIGN)] = sha
    for lv, (sha, _) in pins.items():
        mod.PINS[(lv, DESIGN)] = sha
    mod.install()
    for dname, pin_map in ((CP_DESIGN, cp_pins), (DESIGN, pins)):
        for lv, (sha, _) in sorted(pin_map.items()):
            so_bytes = (HELPER_C2 / f"libJit_c2_level{lv}_{dname}.so").read_bytes()
            mod.R.LIB_SHA256 = sha
            done = mod.R.selftest(so_bytes)
            assert len(done) == 36, f"Level {lv} ({dname}) selftest count {len(done)} != 36"
            print(f"  c2_level_run --selftest Level {lv} ({dname}): {len(done)}/36 PASS!")

    print("\n=== WAVE 45 PRECAP PINS ===")
    for lv, (sha, sz) in sorted(cp_pins.items()):
        print(f'    ({lv}, "{CP_DESIGN}"): "{sha}",  # {sz} B')
    for lv, (sha, sz) in sorted(pins.items()):
        print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {sz} B')


if __name__ == "__main__":
    main()
