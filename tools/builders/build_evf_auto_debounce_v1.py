#!/usr/bin/env python3
"""
build_evf_auto_debounce_v1.py — Build, Host-Test, WSL2-QEMU-AArch64 Cave-Test, Capstone-Audit,
                                Collision-Check & Stage
                                Wave 24 G2: EVF Auto:1/Auto:2 + 500ms Anti-Chest Debounce
                                (`evf_auto_debounce_c2_v1`: L18/19/20 MP + L36/37/38 PB)
                                148 B (<= 160 B) in 0x1656550..0x16565ef, 0 CP patches, 0 NVRAM!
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

STAGE_DIR  = _paths.work_dir("build_evf_auto_debounce_v1")
W24_ROOT   = STAGE_DIR
MOD_ROOT   = _paths.MOD_ROOT
COMMON_DIR = _paths.SRC_DIR
PY         = _paths.PY
DEV        = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P    = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P   = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
AVCAM_P    = DEV / "nflasha3_unpacked" / "av-cam.bin"

KIT_TOOLS  = _paths.UPSTREAM_DIR / "windows" / "tools"
TEST_TOOLS = _paths.UPSTREAM_DIR / "windows" / "tools"
HELPER     = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP  = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_PP     = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"

DESIGN      = "evf_auto_debounce_c2_v1"
MP_DESIGN   = "evf_auto_debounce_cave_c2_v1"
MAGIC       = 0x46564557  # 'WEVF'
RW_DELTA    = 0x10000
ROW_BYTES   = 0xB8
DATA_WORDS  = 16

# AP RX Cave (strictly inside dead .rela.dyn 0x1655e00..0x1655e9f, 160 B max; 0 collisions across ALL 122+ headers!)
CAVE_VA     = 0x1655E00
CAVE_MAX    = 160
HOOK_DEC    = 0x25FBAF4  # stock: cmp w25, #7 (0x71001f3f)
HOOK_EYE_ON = 0x268CD88  # stock: stp x29, x30, [sp, #-0x70]! (0xa9b97bfd)
HOOK_EYE_OF = 0x268CF14  # stock: stp x29, x30, [sp, #-0x80]! (0xa9b87bfd)

# Verified Ver. 2.01 untouched en9=0 iconless zero-parent donor leaf (0 RB-tree writes!)
LEAF_VA     = 0x05AE9440
LEAF_MID    = 0x002B
LEAF_GRP    = 43
LEAF_SID    = 0x051C
ROW_BASE_VA = 0x05ACEC78
ALIASES     = [210, 211, 212, 213, 214]
LABELS_TXT  = [
    "EVF Auto & Debounce",
    "Off",
    "Auto:2 (Fast EVF)",
    "Auto:1 + 500ms",
    "Auto:2 + 500ms",
    "LCD-Only Lock",
]

APPFW_DLSYM            = 0x165E810
APPFW_DLSYM_GOT        = 0x5BC1C10
APPFW_REC_STAT_FN      = 0x285C1E0
APPFW_REC_STAT0_OFF    = 0x7E54C20
APPFW_REC_STAT1_OFF    = 0x7E54C38
APPFW_REC_STAT2_OFF    = 0x7E54C60
APPFW_RAW_EYE_FN       = 0x2880D28
APPFW_APPLY_DISP_FN    = 0x268A554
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
avcam  = AVCAM_P.read_bytes()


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


def enc_b_a64(src_va: int, dst_va: int) -> bytes:
    delta = dst_va - src_va
    assert (delta & 3) == 0 and -(1 << 27) <= delta < (1 << 27)
    imm26 = (delta >> 2) & 0x03FFFFFF
    return struct.pack("<I", 0x14000000 | imm26)


def audit_isa_and_nvram(code: bytes, base_va: int, label: str, forbid_adrp: bool, lit_tail_bytes: int = 0):
    ins_bytes = code[:len(code) - lit_tail_bytes] if lit_tail_bytes else code
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(ins_bytes, base_va))
    assert len(insns) * 4 == len(ins_bytes), f"{label}: undecoded words! ({len(insns)*4} vs {len(ins_bytes)})"
    reg_val = {}
    for ins in insns:
        mn = ins.mnemonic.lower()
        if forbid_adrp and mn == "adrp":
            raise AssertionError(f"{label}: forbidden ADRP @ 0x{ins.address:x}")
        if mn.startswith(LSE_PREFIXES):
            raise AssertionError(f"{label}: forbidden LSE {mn} @ 0x{ins.address:x}")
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


def build_cave():
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        ld_p = td / "cave.ld"
        ld_p.write_text(f"""
PROVIDE(target_decider_ret = 0x{HOOK_DEC + 4:x});
PROVIDE(target_eye_on_ret  = 0x{HOOK_EYE_ON + 4:x});
PROVIDE(target_eye_off_ret = 0x{HOOK_EYE_OF + 4:x});
SECTIONS {{
    . = 0x{CAVE_VA:x};
    .text : {{ *(.text*) }}
    /DISCARD/ : {{ *(.comment) *(.eh_frame*) *(.note*) }}
}}
""", encoding="ascii")
        obj_p = td / "cave.o"
        elf_p = td / "cave.elf"
        bin_p = td / "cave.bin"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
             "-c", str(_paths.find_file("evf_cave.S")), "-o", str(obj_p)])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, _ = struct.unpack_from("<HHH", eb, 58)
        want = {"find_evf_blk", "tramp_decider", "tramp_eye_on", "tramp_eye_off", "orig_eye_on", "orig_eye_off"}
        syms = {}
        for i in range(e_shnum):
            sh = e_shoff + i * e_shent
            _, sh_type, _, _, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", eb, sh)
            if sh_type == 2:
                str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
                for off in range(sh_off, sh_off + sh_sz, sh_entsz or 24):
                    st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", eb, off)
                    snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                    if snm in want:
                        syms[snm] = st_val
        assert want <= set(syms), f"Missing cave syms: {want - set(syms)}"
        cave_bytes = bin_p.read_bytes()
        assert len(cave_bytes) <= CAVE_MAX, f"Cave {len(cave_bytes)} B > {CAVE_MAX} B!"
        audit_isa_and_nvram(cave_bytes, CAVE_VA, "evf_cave.S", forbid_adrp=True, lit_tail_bytes=8)
        print(f"  AP RX cave PASSED: 0x{CAVE_VA:x}..0x{CAVE_VA + len(cave_bytes):x} ({len(cave_bytes)} B <= {CAVE_MAX} B), 0 ADRP, 0 LSE")
        return cave_bytes, syms


def build_mp_sites(cave_bytes: bytes, cave_syms: dict):
    # Verify exact Ver. 2.01 stock instructions at all 3 hook sites
    assert appfw.u32(HOOK_DEC)    == 0x71001F3F, f"Bad 0x25fbaf4: {hex(appfw.u32(HOOK_DEC))}"
    assert appfw.u32(HOOK_EYE_ON) == 0xA9B97BFD, f"Bad 0x268cd88: {hex(appfw.u32(HOOK_EYE_ON))}"
    assert appfw.u32(HOOK_EYE_OF) == 0xA9B87BFD, f"Bad 0x268cf14: {hex(appfw.u32(HOOK_EYE_OF))}"

    # Read-only av-cam.bin identity guards (0 av-cam writes; identical to markers_og_c2_v1)
    mp_av = [
        (0x38F760, 0, avcam[0x38F760 : 0x38F770], b""),
        (0x39180C, 0, avcam[0x39180C : 0x39181C], b""),
    ]

    # MP_LM_ORDERED=1: guards -> cave chunks FIRST -> 3 branch hooks LAST!
    mp_lm = [
        (0x0000000, 0, appfw.at(0x0, 16), b""),
        (HOOK_DEC - 8, 0, appfw.at(HOOK_DEC - 8, 8), b""),
        (HOOK_DEC + 4, 0, appfw.at(HOOK_DEC + 4, 8), b""),
        (HOOK_EYE_ON + 4, 0, appfw.at(HOOK_EYE_ON + 4, 12), b""),
        (HOOK_EYE_OF + 4, 0, appfw.at(HOOK_EYE_OF + 4, 12), b""),
    ]
    for off in range(0, len(cave_bytes), 16):
        chunk = cave_bytes[off : off + 16]
        va = CAVE_VA + off
        mp_lm.append((va, 1, appfw.at(va, len(chunk)), chunk))
    mp_lm.append((HOOK_DEC,    1, appfw.at(HOOK_DEC, 4),    enc_b_a64(HOOK_DEC,    cave_syms["tramp_decider"])))
    mp_lm.append((HOOK_EYE_ON, 1, appfw.at(HOOK_EYE_ON, 4), enc_b_a64(HOOK_EYE_ON, cave_syms["tramp_eye_on"])))
    mp_lm.append((HOOK_EYE_OF, 1, appfw.at(HOOK_EYE_OF, 4), enc_b_a64(HOOK_EYE_OF, cave_syms["tramp_eye_off"])))

    for va, k, ob, nb in mp_lm:
        assert appfw.at(va, len(ob)) == ob
        if k == 1:
            assert ob != nb
    return mp_av, mp_lm


def build_label_slots():
    slots = []
    a0, b0 = appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C)
    assert (a0 >> 24) == 2 and (b0 >> 24) == 2
    slots.append((LEAF_VA + 0x00, LEAF_VA + 0x0C, a0, b0, LABELS_TXT[0]))
    for idx in range(len(ALIASES)):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ra, rb = appfw.u32(rva + 0x08), appfw.u32(rva + 0x10)
        assert (ra >> 24) == 2 and (rb >> 24) == 2
        slots.append((rva + 0x08, rva + 0x10, ra, rb, LABELS_TXT[idx + 1]))
    return slots


def build_pool_header(path: Path, label_slots, cave_syms: dict):
    lines = [
        "/* Auto-generated by build_evf_auto_debounce_v1.py - Ver. 2.01 verified addresses & prologues. */",
        f"#define EVF_LEAF_SID           0x{LEAF_SID:x}u",
        f"#define EVF_NLABELS            {len(label_slots)}u",
        f"#define EVF_CAVE_ORIG_ON       0x{cave_syms['orig_eye_on']:x}UL",
        f"#define EVF_CAVE_ORIG_OFF      0x{cave_syms['orig_eye_off']:x}UL",
        f"#define APPFW_DLSYM            0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT        0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_REC_STAT_FN      0x{APPFW_REC_STAT_FN:x}UL",
        f"#define APPFW_REC_STAT0_OFF    0x{APPFW_REC_STAT0_OFF:x}UL",
        f"#define APPFW_REC_STAT1_OFF    0x{APPFW_REC_STAT1_OFF:x}UL",
        f"#define APPFW_REC_STAT2_OFF    0x{APPFW_REC_STAT2_OFF:x}UL",
        f"#define APPFW_RAW_EYE_FN       0x{APPFW_RAW_EYE_FN:x}UL",
        f"#define APPFW_APPLY_DISP_FN    0x{APPFW_APPLY_DISP_FN:x}UL",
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
        f"static const u32 EVF_ALIASES[5]    = {{ {', '.join(f'{a}u' for a in ALIASES)} }};",
        f"static const u32 G_DLSYM[4]        = {{ {fmt_u32(appfw.words(APPFW_DLSYM, 4))} }};",
        f"static const u32 G_REC_STAT[5]     = {{ {fmt_u32(appfw.words(APPFW_REC_STAT_FN, 5))} }};",
        f"static const u32 G_RAW_EYE[5]      = {{ {fmt_u32(appfw.words(APPFW_RAW_EYE_FN, 5))} }};",
        f"static const u32 G_APPLY_DISP[4]   = {{ {fmt_u32(appfw.words(APPFW_APPLY_DISP_FN, 4))} }};",
        f"static const u32 G_PROP1[4]        = {{ {fmt_u32(appfw.words(APPFW_PROP_NOTIFY1, 4))} }};",
        f"static const u32 G_DRAW_STATE_B[4] = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 4))} }};",
        f"static const u32 G_INST[7]         = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_MKTEXT[8]       = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        "static const struct evf_label_slot EVF_LABELS[EVF_NLABELS] = {",
    ]
    for va_a, va_b, exp_a, exp_b, txt in label_slots:
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{exp_a:08x}u, 0x{exp_b:08x}u, "{txt}" }},')
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def build_pb_sites(label_slots):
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
    # Verify stock leaf+0xa8 is NOT 0x...040 (guarantees cave `tst #0xfff` fast-fails on stock!)
    assert ((appfw.relative[LEAF_VA + 0xA8] - 0x40) & 0xFFF) != 0

    guards_d = [
        (LEAF_VA + 0x54, 0, appfw.at(LEAF_VA + 0x54, 4), b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x64, 0, appfw.at(LEAF_VA + 0x64, 4), b"", LEAF_VA + 0x64 - RW_DELTA),
    ]
    writes_d, labels_d = [], []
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
        if k == 1: assert ob != nb
    pb_s0 = [(0x0000000, 0, appfw.buf[:16], b"")]

    # Wave 35 Un-Grey Fix: hook ALL 5 leaf ptrs + ALL 5 rows' +0x58(cond) and +0x98(avail)
    # so Sony's dead donor PRM 0x051C inhibit callbacks (0x1BE0118..0x1BE0038 & 0x1B8C7BC) NEVER grey out EVF!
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
        . = ALIGN(0x40);
        KEEP(*(.text.7eye_on))
        . = ALIGN(0x40);
        KEEP(*(.text.8eye_off))
        *(.text*)
        . = ALIGN(8);
        __rodata_start = .;
        *(.rodata*)
    }
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
""", encoding="ascii")
        obj_p, elf_p, bin_p = td / "blk.o", td / "blk.elf", td / "blk.bin"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-std=gnu11", "-Oz",
             "-mgeneral-regs-only", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
             "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
             "-fno-tree-vectorize", "-fPIC", "-mcmodel=tiny",
             "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(COMMON_DIR),
             "-c", str(_paths.find_file("evf_auto_debounce_block.c")), "-o", str(obj_p)])
        # Zero R_AARCH64_ABS64 / R_AARCH64_ABS32 reloc audit on object file (prevents Section 1B ptrs!)
        ob = obj_p.read_bytes()
        o_shoff, = struct.unpack_from("<Q", ob, 0x28)
        o_shent, o_shnum, o_shstr = struct.unpack_from("<HHH", ob, 0x3A)
        o_shstr_off, = struct.unpack_from("<Q", ob, o_shoff + o_shstr * o_shent + 24)
        for i in range(o_shnum):
            sh = o_shoff + i * o_shent
            sh_name, sh_type, _, _, sh_off, sh_sz = struct.unpack_from("<IIQQQQ", ob, sh)
            if sh_type == 4:
                snm = ob[o_shstr_off + sh_name : ob.index(b"\x00", o_shstr_off + sh_name)].decode("ascii", "ignore")
                for roff in range(sh_off, sh_off + sh_sz, 24):
                    r_off, r_info, _ = struct.unpack_from("<QQq", ob, roff)
                    rtype = r_info & 0xFFFFFFFF
                    assert rtype not in (257, 258, 1025, 1027), (
                        f"FORBIDDEN absolute reloc type {rtype} in {snm} @ 0x{r_off:x}!"
                    )
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 58)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {"evf_avail", "evf_get", "evf_set", "evf_commit", "evf_cond", "evf_putback",
                "evf_hook_eye_on", "evf_hook_eye_off", "__rodata_start"}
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
        assert want <= set(syms) and syms["evf_avail"] == 0x40
        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        audit_isa_and_nvram(code[0x40:ro_s], 0x40, f"{DESIGN} PIC .text", forbid_adrp=True)
        print(f"  Capstone PIC audit PASSED: 0 ADRP, 0 LSE, 0 NVRAM, code=0x40..0x{ro_s:x}, total={len(code)} B")

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<10I", img, 0x18,
            syms["evf_avail"], syms["evf_get"], syms["evf_set"], syms["evf_commit"],
            0, len(ALIASES), syms["evf_cond"], syms["evf_putback"],
            syms["evf_hook_eye_on"], syms["evf_hook_eye_off"],
        )
        return bytes(img), len(code), syms


def audit_built_so(so_path: Path, level: int, embedded_needles: list):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF"
    for tag, needle in embedded_needles:
        assert needle in raw, f"{so_path.name}: embedded {tag} bytes NOT found inside .so!"
    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2: dyn_off, dyn_sz = p[2], p[5]
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    text_sec, dynstr_off = None, 0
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
    if level in (18, 36):
        md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        insns = list(md.disasm(raw[off0:off0+sz], va0))
        for idx, ins in enumerate(insns):
            if ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                for j in range(idx + 1, min(len(insns), idx + 12)):
                    if insns[j].mnemonic in ("svc", "bl"):
                        raise AssertionError(f"Read-only Level {level} contains pwrite64 @ 0x{ins.address:x}")


def audit_peer_collisions(mp_lm, pb_s0, pb_ds, pb_ptr):
    ours_write, ours_guard = {}, {}
    for va, k, ob, _ in mp_lm:
        (ours_write if k else ours_guard).update({b: f"mp_lm@0x{va:x}" for b in range(va, va + len(ob))})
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
            if hp.name in (f"expected_mp_{MP_DESIGN}.h", f"expected_mp_{DESIGN}.h", f"expected_pb_{DESIGN}.h"): continue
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
    print(f"=== Building {DESIGN} (L18/19/20 MP + L36/37/38 PB) ===")
    cave_bytes, cave_syms = build_cave()
    mp_av, mp_lm = build_mp_sites(cave_bytes, cave_syms)
    label_slots = build_label_slots()

    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        pool_h = td / "evf_auto_debounce_pool.h"
        build_pool_header(pool_h, label_slots, cave_syms)

        # Write cave bytes header for REAL AArch64 QEMU cave execution test!
        cave_h = td / "evf_cave_bytes.h"
        cave_h.write_text(
            f"#define EVF_CAVE_TRAMP_DECIDER 0x{cave_syms['tramp_decider']:x}UL\n"
            f"static const unsigned char EVF_CAVE_BYTES[{len(cave_bytes)}] = {{ {hx(cave_bytes)} }};\n",
            encoding="ascii",
        )

        # 1a. Host pure-C unit tests
        exe_host = _paths.host_exe(td / "test_evf_auto_debounce_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(COMMON_DIR), "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(td),
             str(_paths.find_file("test_evf_auto_debounce_v1.c")), "-o", str(exe_host)])
        print("HOST:", run([str(exe_host)], cwd=td).strip())

        # 1b. WSL2 QEMU AArch64 unit tests (INCLUDES REAL AArch64 execution of 148 B evf_cave.S!)
        a64_test = STAGE_DIR / "_tmp_test_evf_a64"
        try:
            run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-static",
                 "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(COMMON_DIR), "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(td),
                 str(_paths.find_file("test_evf_auto_debounce_v1.c")), "-o", str(a64_test)])
            if not _paths.skip_qemu():
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                wsl_qemu = f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static"
                wsl_bin  = "/mnt/c/" + str(a64_test.resolve())[3:].replace("\\", "/")
                print("WSL2 QEMU AArch64 (with REAL cave exec):", run(["wsl", "--", wsl_qemu, wsl_bin]).strip())
            else:
                print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")
        finally:
            a64_test.unlink(missing_ok=True)

        # 2. Build PB sites & compile PIC block
        pb_s0, pb_ds, ptrs = build_pb_sites(label_slots)
        block, code_bytes, syms = compile_pic_block(pool_h)
        blk_sha = hashlib.sha256(block).hexdigest()

    off_of = {
        "cond": syms["evf_cond"], "get": syms["evf_get"],
        "set": syms["evf_set"], "commit": syms["evf_commit"], "avail": syms["evf_avail"],
    }
    pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]
    audit_peer_collisions(mp_lm, pb_s0, pb_ds, pb_ptr)

    # Emit expected_mp_evf_auto_debounce_cave_c2_v1.h (L18/19/20)
    mp_hdr = STAGE_DIR / f"expected_mp_{MP_DESIGN}.h"
    mp_out = [
        f"/* Generated by build_evf_auto_debounce_v1.py: {MP_DESIGN} MP cave 0x{CAVE_VA:x}..0x{CAVE_VA+len(cave_bytes):x} ({len(cave_bytes)} B), 0 ADRP, 0 LSE, 0 NVRAM. */",
        f'#define MP_DESIGN "{MP_DESIGN}"',
        '#define MP_LIB "appFw.so"',
        "#define MP_LM_ORDERED 1",
        "#define MP_AV_FIRST 0x38f000UL",
        "#define MP_AV_BYTES 0x3000UL",
        "#define MP_MAX 64",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
    ]
    for va, k, ob, nb in mp_av:
        mp_out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    mp_out.append("};")
    mp_out.append("static const struct mp_site mp_lm[] = {")
    for va, k, ob, nb in mp_lm:
        mp_out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    mp_out.append("};")
    mp_hdr.write_text("\n".join(mp_out) + "\n", encoding="ascii", newline="\n")

    # Emit expected_pb_evf_auto_debounce_c2_v1.h (L36/37/38)
    pb_hdr = STAGE_DIR / f"expected_pb_{DESIGN}.h"
    pb_out = [
        f"/* Generated by build_evf_auto_debounce_v1.py: {DESIGN} PB (ILCE-7CM2 Ver. 2.01). */",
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
        pb_out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    pb_out.append("};")
    pb_out.append(f"static const struct pb_site pb_ds[{len(pb_ds)}] = {{")
    for va, k, ob, nb, _ in pb_ds:
        pb_out.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    pb_out.append("};")
    pb_out.append(f"static const volatile u32 pb_ds_foff[{len(pb_ds)}] = {{ {', '.join(f'0x{e[4]:x}' for e in pb_ds)} }};")
    pb_out.append(f"static const struct pb_ptr pb_ptr[{len(pb_ptr)}] = {{")
    for va, foff, old_t, bo in pb_ptr:
        pb_out.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{old_t:x}, 0x{bo:x} }},")
    pb_out.append("};")
    pb_out.append("static const volatile struct pb_treev pb_trees[1] = { { 0, 0, 0, 0 } };")
    pb_out.append(f"#define PB_BLOCK_BYTES {len(block)}UL")
    pb_out.append(f"static const u8 pb_block[{len(block)}] = {{ /* sha256 {blk_sha[:16]} */")
    for i in range(0, len(block), 16):
        pb_out.append("    " + hx(block[i : i + 16]) + ",")
    pb_out.append("};")
    pb_hdr.write_text("\n".join(pb_out) + "\n", encoding="ascii", newline="\n")

    des_doc = {
        "design": DESIGN, "build": "a7c2_201", "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": "Wave 24 G2: EVF Auto:1/Auto:2 + 500ms Anti-Chest Debounce + LCD-Only Lock (148 B AP cave, 0 CP patches, 0 NVRAM)",
        "generated_by": "build_evf_auto_debounce_v1.py", "library": "appFw.so", "levels": [18, 19, 20, 36, 37, 38],
        "nvram_writes": 0, "cp_patches": 0,
        "rx_cave": {"va": hex(CAVE_VA), "bytes": len(cave_bytes), "max_bytes": CAVE_MAX,
                    "hooks": [hex(HOOK_DEC), hex(HOOK_EYE_ON), hex(HOOK_EYE_OF)]},
        "menu": {
            "leaf_va": hex(LEAF_VA), "didx": hex(LEAF_MID), "group": LEAF_GRP, "sid": hex(LEAF_SID),
            "rows": [{"alias": a, "label": LABELS_TXT[i+1], "row_va": hex(ROW_BASE_VA + i * ROW_BYTES)} for i, a in enumerate(ALIASES)],
        },
        "block": {"magic": hex(MAGIC), "bytes": len(block), "code_bytes": code_bytes, "sha256": blk_sha},
    }
    (STAGE_DIR / f"{DESIGN}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-std=gnu11", "-Oz",
        "-mgeneral-regs-only", "-fno-tree-vectorize", "-mno-outline-atomics", "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    readcheck_c = KIT_HELPER / "readcheck.c"
    loader_c    = _paths.find_file("reclaim_pb_loader.c")
    mp_h_arg    = f'-DMP_H="{mp_hdr.resolve().as_posix()}"'
    pb_h_arg    = f'-DPB_H="{pb_hdr.resolve().as_posix()}"'

    pins = {}
    # Build L18/19/20 MP .so
    mp_needles = [("cave_head16", cave_bytes[:16]), ("hook_dec_branch", enc_b_a64(HOOK_DEC, cave_syms["tramp_decider"]))]
    for lv in (18, 19, 20):
        out_so = STAGE_DIR / f"libJit_c2_level{lv}_{MP_DESIGN}.so"
        run(cc_so + [f"-DLEVEL={lv}", "-DAVCAM_PHYS=0x401000000UL", mp_h_arg, str(readcheck_c), "-o", str(out_so)])
        audit_built_so(out_so, lv, mp_needles)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"BUILT STAGED {out_so.name}: {len(raw)} B (<= 65520 B), SHA256={sha}")
        pins[(lv, MP_DESIGN)] = (sha, len(raw), out_so)

    # Build L36/37/38 PB .so
    pb_needles = [("pb_block", block)]
    for lv in (36, 37, 38):
        out_so = STAGE_DIR / f"libJit_c2_level{lv}_{DESIGN}.so"
        extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else []
        run(cc_so + [f"-DLEVEL={lv}", pb_h_arg] + extra + [str(loader_c), "-o", str(out_so)])
        audit_built_so(out_so, lv, pb_needles)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"BUILT STAGED {out_so.name}: {len(raw)} B (<= 65520 B), SHA256={sha}")
        pins[(lv, DESIGN)] = (sha, len(raw), out_so)

    # c2_level_run --selftest on ALL 6 levels (36/36 each!)
    c2_dir = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check"
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for (lv, des), (sha, _, _) in pins.items():
        mod.PINS[(lv, des)] = sha
    mod.install()
    for (lv, des), (sha, _, out_so) in sorted(pins.items()):
        so_bytes = out_so.read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36, f"Level {lv} selftest count {len(done)} != 36"
        print(f"  c2_level_run --selftest Level {lv} ({des}): {len(done)}/36 PASS!")


if __name__ == "__main__":
    main()
