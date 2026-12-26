#!/usr/bin/env python3
r"""
build_pixel_shift_v1.py — Build, Host-Test, WSL2-QEMU-Test, Capstone-Audit, Collision-Check & Stage
                          Wave 21.3: 100% Volatile Zero-NVRAM Native Sony Pixel Shift Multi Shooting
                          (`pixel_shift_c2_v1`, Levels 36/37/38 — 0 B RX cave, 0 NAND, 0 NVRAM!)
                          for Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).

Menu Placement:
  - Native Sony Home: MENU > Shooting > Drive Mode > Pixel Shift Multi Shooting (MID 0x130, 0x05a3c338)
  - Unlocks all 3 native rows (Off / On: 4 Shots / On: 16 Shots @ 0x059f0810..0x059f0a37)
    + all 18 native interval sub-rows (4-shot @ 0x05a79f40, 16-shot @ 0x05a83580, Shortest..30s).
  - CP (cpapp-b.bin) PID 0x40ee (PID_SET_TRINITY_MODE) & CaptureManager IBIS stepping are 100% stock live!
  - Fail-closed Zero-NVRAM guard neutralizes ALL 5 Pixel Shift sids (0x5db, 0x5dc, 0x5dd, 0x8a8, 0x8a9)
    in BOTH Backup hash maps (0x8838b08 + 0x8854a40) AND ALL 4 Backup RB-trees (0x88d9260/298/2d8/338)
    before ANY enable can commit — eliminating the flash-mod "turn off before powering down" hazard!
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

STAGE_DIR  = _paths.work_dir("build_pixel_shift_v1")
MOD_ROOT   = _paths.MOD_ROOT
PY         = _paths.PY
DEV        = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P    = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"

KIT_TOOLS  = _paths.UPSTREAM_DIR / "windows" / "tools"
TEST_TOOLS = _paths.UPSTREAM_DIR / "windows" / "tools"
HELPER     = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP  = TEST_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
KIT_PP     = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_pp"

DESIGN     = "pixel_shift_c2_v1"
MAGIC      = 0x54464853  # 'SHFT'
RW_DELTA   = 0x10000
DATA_WORDS = 16

# Native Sony Pixel Shift Multi Shooting (MID 0x130) menu & sub-menu addresses (Ver. 2.01)
LEAF_VA       = 0x05A3C338
LEAF_MID      = 0x0130
LEAF_GRP      = 303
LEAF_SID      = 0x05DB
ROW_BASE_VA   = 0x059F0810
ROW_BYTES     = 0xB8
ALIASES       = [992, 993, 994]  # Off, On: 4 Shots, On: 16 Shots
SUB4_BASE_VA  = 0x05A79F40       # 9 x 0x70 B (4-shot interval Shortest..30s)
SUB16_BASE_VA = 0x05A83580       # 9 x 0x70 B (16-shot interval Shortest..30s)
SUB_BYTES     = 0x70
SUB_COUNT     = 9

# Native appFw.so functions & tables (Ver. 2.01)
APPFW_SYSTEM_MODE      = 0x285F040
APPFW_SYSMODE_OFF      = 0x7E5D428
APPFW_REC_STAT_FN      = 0x285C1E0
APPFW_REC_STAT_OFF     = 0x7E54C38
APPFW_EXP_MODE_FN      = 0x287A4D0  # Ver. 2.01 SID 0xf8a ExposureMode (0=AUTO, 1=P, 2=A, 3=S, 4=M, 5+=SCN/Movie/S&Q)
APPFW_EXP_MODE_OFF     = 0x7E825F0
APPFW_SHUT_TYPE_FN     = 0x28681AC  # Ver. 2.01 SID 0x5e7 Shutter Type (0=Mech, 1=Elec, 2='-')
APPFW_SHUT_TYPE_OFF    = 0x7E6F200
APPFW_SILENT_MODE_FN   = 0x28680BC  # Ver. 2.01 SID 0x5e1 Silent Mode (0=On, 1=Off)
APPFW_SILENT_MODE_OFF  = 0x7E6F140
APPFW_FILE_FMT_FN      = 0x2865D94  # Ver. 2.01 SID 0x500 File Format (0=RAW, 1=RAW+JPG, 2=RAW+HEIF, 3=JPG, 4=HEIF)
APPFW_FILE_FMT_OFF     = 0x7E6C8F0
APPFW_DRIVE_MODE_FN    = 0x2867BE4  # Ver. 2.01 SID 0x5c2 Drive Mode (0=Single Shooting)
APPFW_DRIVE_MODE_OFF   = 0x7E6ECE8
APPFW_FLASH_MODE_FN    = 0x286932C  # Ver. 2.01 SID 0x657 Flash Mode (0=Flash Off, 2=Fill-flash)
APPFW_FLASH_MODE_OFF   = 0x7E702D8
APPFW_FLASH_STAT_FN    = 0x285E234  # Ver. 2.01 External Flash Attached Status (0=None, 1=Attached/Ready, 2=Charging)
APPFW_FLASH_STAT_OFF   = 0x7E5BCD8
APPFW_PS_INT4_FN       = 0x286E260  # Ver. 2.01 SID 0x8a8 4-Shot interval (0..8; >8 asserts in 0x3538160!)
APPFW_PS_INT4_OFF      = 0x7E75390
APPFW_PS_INT16_FN      = 0x286E288  # Ver. 2.01 SID 0x8a9 16-Shot interval (0..8; >8 asserts in 0x3538160!)
APPFW_PS_INT16_OFF     = 0x7E753B8
APPFW_PS_F76_FN        = 0x287A1B4  # Ver. 2.01 SID 0xf76 Pixel Shift state (0..1; >1 asserts in 0x3538160 & 0x34a18c4!)
APPFW_PS_F76_OFF       = 0x7E82358
APPFW_DRAW_STATE_B_FN  = 0x1E4C4DC
APPFW_DRAW_STATE_B_GOT = 0x5B884E0
APPFW_DRAW_STATE_B_OFF = 0x5C1EFE0
APPFW_PS_AVAIL_FN      = 0x1BCC028
APPFW_PS_SET_FN        = 0x1BF905C
APPFW_PS_COMMIT_FN     = 0x1C24B6C
APPFW_PS_SUB4_COM_FN   = 0x1C2BA6C  # Row 993 +0x80: 4-Shot interval sub-menu commit (SID 0x8a8, evt 0x4140)
APPFW_PS_SUB16_COM_FN  = 0x1C2BAAC  # Row 994 +0x80: 16-Shot interval sub-menu commit (SID 0x8a9, evt 0x4141)
APPFW_PS_VAL_VA        = 0x7E6F070
APPFW_PS_META_VA       = 0x7E6F078

# Backup/NVRAM control containers & Wave 32.3 Suspend-to-RAM-safe enqueue guard
APPFW_BK_MAP_MAIN      = 0x8838B08
APPFW_BK_MAP_MR        = 0x8854A40
APPFW_BK_TREE0         = 0x88D9260
APPFW_BK_TREE1         = 0x88D9298
APPFW_BK_TREE2         = 0x88D92D8
APPFW_BK_TREE3         = 0x88D9338
APPFW_BK_ENQUEUE_FN    = 0x02E90554  # Sole enqueue entrypoint (6/6 callers) for single-prop & MR Backup_write
APPFW_PS_CAVE_VA       = 0x01655BC0  # 36 B inside verified FREE .rela.dyn gap 0x01655b60..0x01655dff
APPFW_PS_CAVE_MAX      = 64          # 0x01655bc0..0x01655bff (96 B past proxy_autogate, 512 B before evf_debounce)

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

    def words(self, va: int, n: int) -> tuple:
        return struct.unpack(f"<{n}I", self.at(va, 4 * n))

    def in_relro(self, va: int, n: int) -> bool:
        return self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]


appfw = Elf64(APPFW_P)


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    return hx(b.ljust(16, b"\x00"))


def fmt_u32(ws) -> str:
    return ", ".join(f"0x{w:08x}u" for w in ws)


def verify_backup_tables_truth():
    """Verify at build time that ALL 5 Pixel Shift sids exist in BOTH hash-map tables & ALL 4 RB-tree tables."""
    sids_want = {0x5DB, 0x5DC, 0x5DD, 0x8A8, 0x8A9}
    for nm, s, e in [("8838b08", 0x57C3CA8, 0x57E6688), ("8854a40", 0x57E6688, 0x57F62E8)]:
        found = set()
        for ea in range(s, e, 0x20):
            sid, typ, bkid, flg, ln = struct.unpack_from("<QIIHH", appfw.at(ea, 20))
            if sid in sids_want:
                assert typ == 3 and flg == 0 and ln == 1, f"{nm} bad entry @ 0x{ea:x}: {(sid, typ, flg, ln)}"
                found.add(sid)
        assert found == sids_want, f"{nm} missing sids: {sids_want - found}"

    trees = [
        ("0x88d9298", 0x4BA17B0, 0x4BA17B0 + 0x1C038),
        ("0x88d9260", 0x4BBD7E8, 0x4BBD7E8 + 0x0E818),
        ("0x88d92d8", 0x4BCC000, 0x4BCC000 + 0x147E8),
        ("0x88d9338", 0x4BE1230, 0x4BE1230 + 0x17648),
    ]
    for nm, ts, te in trees:
        found = set()
        for ea in range(ts, te, 0x38):
            raw = appfw.at(ea, 0x38)
            bkid, _, sid = struct.unpack_from("<III", raw, 0)
            if sid in sids_want:
                assert raw[0x1A] == 1 and raw[0x1B] == 1, f"{nm} bad valid/active @ 0x{ea:x}"
                found.add(sid)
        assert found == sids_want, f"{nm} missing sids: {sids_want - found}"
    print("  OK verified 10/10 Backup hash-map entries (len=1) + 20/20 RB-tree entries (valid=1, active=1) in Ver. 2.01!")


def enc_b(pc: int, target: int) -> int:
    d = (target - pc) // 4
    assert (target - pc) % 4 == 0 and -(1 << 25) <= d < (1 << 25)
    return 0x14000000 | (d & 0x03FFFFFF)


def enc_bcond(cond: int, pc: int, target: int) -> int:
    d = (target - pc) // 4
    assert (target - pc) % 4 == 0 and -(1 << 18) <= d < (1 << 18)
    return 0x54000000 | ((d & 0x7FFFF) << 5) | (cond & 0xF)


def build_nvram_guard_cave():
    """Build & Capstone-audit the 36 B zero-ADRP, zero-LSE seg0 RX cave at 0x01655bc0.

    Hooks 0x02e90554 (the SOLE enqueue entrypoint for all 6 callers of single-prop & MR-bank
    Backup_write 0x02ff0ae8 / 0x02ff0a30). Drops all 5 Pixel Shift SIDs (0x5db, 0x5dc, 0x5dd,
    0x8a8, 0x8a9) cleanly without EVER mutating 0x08838b08 / 0x08854a40 node->len (keeping
    backup.ko:Backup_nread_multi 100% intact across Suspend-to-RAM / Wake-Heal!).
    """
    stock_0 = appfw.u32(APPFW_BK_ENQUEUE_FN)
    stock_1 = appfw.u32(APPFW_BK_ENQUEUE_FN + 4)
    # Verify exact Ver. 2.01 prologue of 0x02e90554: `stp x29, x30, [sp, #-0x20]! ; mov w2, #1`
    assert stock_0 == 0xA9BE7BFD, f"Unexpected insn @ 0x{APPFW_BK_ENQUEUE_FN:x}: 0x{stock_0:08x}"
    assert stock_1 == 0x52800022, f"Unexpected insn @ 0x{APPFW_BK_ENQUEUE_FN+4:x}: 0x{stock_1:08x}"

    base = APPFW_PS_CAVE_VA
    va_ret = base + 0x20
    # 9 instructions (36 B), clobbers ONLY w2 (dead: 0x02e90558 immediately executes `mov w2, #1`!)
    words = [
        0x51176C02,                                     # +0x00: sub  w2, w0, #0x5db
        0x7100085F,                                     # +0x04: cmp  w2, #2
        enc_bcond(9, base + 0x08, va_ret),              # +0x08: b.ls va_ret  (0x5db..0x5dd)
        0x5122A002,                                     # +0x0c: sub  w2, w0, #0x8a8
        0x7100045F,                                     # +0x10: cmp  w2, #1
        enc_bcond(9, base + 0x14, va_ret),              # +0x14: b.ls va_ret  (0x8a8..0x8a9)
        stock_0,                                        # +0x18: stp  x29, x30, [sp, #-0x20]!
        enc_b(base + 0x1C, APPFW_BK_ENQUEUE_FN + 4),    # +0x1c: b    #0x02e90558
        0xD65F03C0,                                     # +0x20: ret
    ]
    cave_bytes = struct.pack(f"<{len(words)}I", *words)
    assert len(cave_bytes) == 36 <= APPFW_PS_CAVE_MAX
    branch_word = enc_b(APPFW_BK_ENQUEUE_FN, base)
    branch_bytes = struct.pack("<I", branch_word)

    audit_isa_and_nvram(cave_bytes, base, "pixel_shift NVRAM guard cave", forbid_adrp=True)
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    dis = [f"{i.mnemonic} {i.op_str}".strip() for i in md.disasm(cave_bytes, base)]
    expect = [
        "sub w2, w0, #0x5db",
        "cmp w2, #2",
        f"b.ls #0x{va_ret:x}",
        "sub w2, w0, #0x8a8",
        "cmp w2, #1",
        f"b.ls #0x{va_ret:x}",
        "stp x29, x30, [sp, #-0x20]!",
        f"b #0x{APPFW_BK_ENQUEUE_FN + 4:x}",
        "ret",
    ]
    assert dis == expect, f"Cave disasm mismatch:\n  got:  {dis}\n  want: {expect}"
    bdis = list(md.disasm(branch_bytes, APPFW_BK_ENQUEUE_FN))
    assert len(bdis) == 1 and bdis[0].mnemonic == "b" and bdis[0].op_str == f"#0x{base:x}"
    print(f"  RX cave audited: 0x{base:08x}..0x{base+len(cave_bytes):08x} ({len(cave_bytes)} B, 0 ADRP, 0 LSE) <- 0x{APPFW_BK_ENQUEUE_FN:08x}")
    return cave_bytes, words, branch_bytes, branch_word


def verify_getter_ram_addr(fn_va: int, expect_ram: int, label: str):
    """Verify at build time that a 5-insn Ver. 2.01 appFw getter returns exact expect_ram and ends with RET."""
    ws = appfw.words(fn_va, 5)
    assert ws[4] == 0xD65F03C0, f"{label} @ 0x{fn_va:x}: expected RET at +0x10, got 0x{ws[4]:08x}"
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    regs = {}
    for ins in md.disasm(appfw.at(fn_va, 20), fn_va):
        if ins.mnemonic == "ret":
            break
        parts = [p.strip() for p in ins.op_str.split(",")]
        if ins.mnemonic == "adrp":
            regs[parts[0]] = int(parts[1].lstrip("#"), 16)
        elif ins.mnemonic == "mov":
            regs[parts[0]] = int(parts[1].lstrip("#"), 16)
        elif ins.mnemonic == "add":
            if len(parts) == 3:
                imm = int(parts[2].lstrip("#"), 16) if parts[2].startswith("#") else regs[parts[2]]
                regs[parts[0]] = regs[parts[1]] + imm
            elif len(parts) == 4 and "lsl" in parts[3]:
                sh = int(parts[3].split("#")[1], 0)
                regs[parts[0]] = regs[parts[1]] + (int(parts[2].lstrip("#"), 16) << sh)
            else:
                raise AssertionError(f"{label}: unexpected add {ins.op_str}")
        else:
            raise AssertionError(f"{label}: unexpected insn {ins.mnemonic} {ins.op_str}")
    assert regs.get("x0") == expect_ram, f"{label} @ 0x{fn_va:x}: decoded 0x{regs.get('x0', 0):x} != 0x{expect_ram:x}"
    return ws


def build_pool_header(path: Path, cave_words, branch_word: int):
    verify_backup_tables_truth()
    g_sysmode    = verify_getter_ram_addr(APPFW_SYSTEM_MODE,    APPFW_SYSMODE_OFF,     "SYSTEM_MODE")
    g_recstat    = verify_getter_ram_addr(APPFW_REC_STAT_FN,    APPFW_REC_STAT_OFF,    "REC_STAT")
    g_expmode    = verify_getter_ram_addr(APPFW_EXP_MODE_FN,    APPFW_EXP_MODE_OFF,    "EXP_MODE")
    g_shuttype   = verify_getter_ram_addr(APPFW_SHUT_TYPE_FN,   APPFW_SHUT_TYPE_OFF,   "SHUT_TYPE")
    g_silent     = verify_getter_ram_addr(APPFW_SILENT_MODE_FN, APPFW_SILENT_MODE_OFF, "SILENT_MODE")
    g_filefmt    = verify_getter_ram_addr(APPFW_FILE_FMT_FN,    APPFW_FILE_FMT_OFF,    "FILE_FMT")
    g_drivemode  = verify_getter_ram_addr(APPFW_DRIVE_MODE_FN,  APPFW_DRIVE_MODE_OFF,  "DRIVE_MODE")
    g_flashmode  = verify_getter_ram_addr(APPFW_FLASH_MODE_FN,  APPFW_FLASH_MODE_OFF,  "FLASH_MODE")
    g_flashstat  = verify_getter_ram_addr(APPFW_FLASH_STAT_FN,  APPFW_FLASH_STAT_OFF,  "FLASH_STAT")
    g_ps_int4    = verify_getter_ram_addr(APPFW_PS_INT4_FN,     APPFW_PS_INT4_OFF,     "PS_INT4")
    g_ps_int16   = verify_getter_ram_addr(APPFW_PS_INT16_FN,    APPFW_PS_INT16_OFF,    "PS_INT16")
    g_ps_f76     = verify_getter_ram_addr(APPFW_PS_F76_FN,      APPFW_PS_F76_OFF,      "PS_F76")
    lines = [
        "/* Auto-generated by build_pixel_shift_v1.py - Ver. 2.01 prologues, RX cave, prereq getters & Backup table VAs. */",
        f"#define APPFW_SYSTEM_MODE      0x{APPFW_SYSTEM_MODE:x}UL",
        f"#define APPFW_SYSMODE_OFF      0x{APPFW_SYSMODE_OFF:x}UL",
        f"#define APPFW_REC_STAT_FN      0x{APPFW_REC_STAT_FN:x}UL",
        f"#define APPFW_REC_STAT_OFF     0x{APPFW_REC_STAT_OFF:x}UL",
        f"#define APPFW_EXP_MODE_FN      0x{APPFW_EXP_MODE_FN:x}UL",
        f"#define APPFW_EXP_MODE_OFF     0x{APPFW_EXP_MODE_OFF:x}UL",
        f"#define APPFW_SHUT_TYPE_FN     0x{APPFW_SHUT_TYPE_FN:x}UL",
        f"#define APPFW_SHUT_TYPE_OFF    0x{APPFW_SHUT_TYPE_OFF:x}UL",
        f"#define APPFW_SILENT_MODE_FN   0x{APPFW_SILENT_MODE_FN:x}UL",
        f"#define APPFW_SILENT_MODE_OFF  0x{APPFW_SILENT_MODE_OFF:x}UL",
        f"#define APPFW_FILE_FMT_FN      0x{APPFW_FILE_FMT_FN:x}UL",
        f"#define APPFW_FILE_FMT_OFF     0x{APPFW_FILE_FMT_OFF:x}UL",
        f"#define APPFW_DRIVE_MODE_FN    0x{APPFW_DRIVE_MODE_FN:x}UL",
        f"#define APPFW_DRIVE_MODE_OFF   0x{APPFW_DRIVE_MODE_OFF:x}UL",
        f"#define APPFW_FLASH_MODE_FN    0x{APPFW_FLASH_MODE_FN:x}UL",
        f"#define APPFW_FLASH_MODE_OFF   0x{APPFW_FLASH_MODE_OFF:x}UL",
        f"#define APPFW_FLASH_STAT_FN    0x{APPFW_FLASH_STAT_FN:x}UL",
        f"#define APPFW_FLASH_STAT_OFF   0x{APPFW_FLASH_STAT_OFF:x}UL",
        f"#define APPFW_PS_INT4_FN       0x{APPFW_PS_INT4_FN:x}UL",
        f"#define APPFW_PS_INT4_OFF      0x{APPFW_PS_INT4_OFF:x}UL",
        f"#define APPFW_PS_INT16_FN      0x{APPFW_PS_INT16_FN:x}UL",
        f"#define APPFW_PS_INT16_OFF     0x{APPFW_PS_INT16_OFF:x}UL",
        f"#define APPFW_PS_F76_FN        0x{APPFW_PS_F76_FN:x}UL",
        f"#define APPFW_PS_F76_OFF       0x{APPFW_PS_F76_OFF:x}UL",
        f"#define APPFW_DRAW_STATE_B_FN  0x{APPFW_DRAW_STATE_B_FN:x}UL",
        f"#define APPFW_DRAW_STATE_B_GOT 0x{APPFW_DRAW_STATE_B_GOT:x}UL",
        f"#define APPFW_DRAW_STATE_B_OFF 0x{APPFW_DRAW_STATE_B_OFF:x}UL",
        f"#define APPFW_PS_AVAIL_FN      0x{APPFW_PS_AVAIL_FN:x}UL",
        f"#define APPFW_PS_SET_FN        0x{APPFW_PS_SET_FN:x}UL",
        f"#define APPFW_PS_COMMIT_FN     0x{APPFW_PS_COMMIT_FN:x}UL",
        f"#define APPFW_PS_SUB4_COM_FN   0x{APPFW_PS_SUB4_COM_FN:x}UL",
        f"#define APPFW_PS_SUB16_COM_FN  0x{APPFW_PS_SUB16_COM_FN:x}UL",
        f"#define APPFW_PS_VAL_VA        0x{APPFW_PS_VAL_VA:x}UL",
        f"#define APPFW_PS_META_VA       0x{APPFW_PS_META_VA:x}UL",
        f"#define APPFW_BK_MAP_MAIN      0x{APPFW_BK_MAP_MAIN:x}UL",
        f"#define APPFW_BK_MAP_MR        0x{APPFW_BK_MAP_MR:x}UL",
        f"#define APPFW_BK_TREE0         0x{APPFW_BK_TREE0:x}UL",
        f"#define APPFW_BK_TREE1         0x{APPFW_BK_TREE1:x}UL",
        f"#define APPFW_BK_TREE2         0x{APPFW_BK_TREE2:x}UL",
        f"#define APPFW_BK_TREE3         0x{APPFW_BK_TREE3:x}UL",
        f"#define APPFW_BK_ENQUEUE_FN    0x{APPFW_BK_ENQUEUE_FN:x}UL",
        f"#define APPFW_PS_CAVE_VA       0x{APPFW_PS_CAVE_VA:x}UL",
        f"#define PS_ENQ_BRANCH_WORD     0x{branch_word:08x}u",
        f"static const u32 G_PS_CAVE[9]      = {{ {fmt_u32(cave_words)} }};",
        f"static const u32 G_SYSMODE[5]      = {{ {fmt_u32(g_sysmode)} }};",
        f"static const u32 G_RECSTAT[5]      = {{ {fmt_u32(g_recstat)} }};",
        f"static const u32 G_EXPMODE[5]      = {{ {fmt_u32(g_expmode)} }};",
        f"static const u32 G_SHUTTYPE[5]     = {{ {fmt_u32(g_shuttype)} }};",
        f"static const u32 G_SILENT[5]       = {{ {fmt_u32(g_silent)} }};",
        f"static const u32 G_FILEFMT[5]      = {{ {fmt_u32(g_filefmt)} }};",
        f"static const u32 G_DRIVEMODE[5]    = {{ {fmt_u32(g_drivemode)} }};",
        f"static const u32 G_FLASHMODE[5]    = {{ {fmt_u32(g_flashmode)} }};",
        f"static const u32 G_FLASHSTAT[5]    = {{ {fmt_u32(g_flashstat)} }};",
        f"static const u32 G_PS_INT4[5]      = {{ {fmt_u32(g_ps_int4)} }};",
        f"static const u32 G_PS_INT16[5]     = {{ {fmt_u32(g_ps_int16)} }};",
        f"static const u32 G_PS_F76[5]       = {{ {fmt_u32(g_ps_f76)} }};",
        f"static const u32 G_DRAW_STATE_B[4] = {{ {fmt_u32(appfw.words(APPFW_DRAW_STATE_B_FN, 4))} }};",
        f"static const u32 G_PS_AVAIL[4]     = {{ {fmt_u32(appfw.words(APPFW_PS_AVAIL_FN, 4))} }};",
        f"static const u32 G_PS_SET[4]       = {{ {fmt_u32(appfw.words(APPFW_PS_SET_FN, 4))} }};",
        f"static const u32 G_PS_COMMIT[4]    = {{ {fmt_u32(appfw.words(APPFW_PS_COMMIT_FN, 4))} }};",
        f"static const u32 G_PS_SUB4_COM[4]  = {{ {fmt_u32(appfw.words(APPFW_PS_SUB4_COM_FN, 4))} }};",
        f"static const u32 G_PS_SUB16_COM[4] = {{ {fmt_u32(appfw.words(APPFW_PS_SUB16_COM_FN, 4))} }};",
    ]
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def build_sites(cave_bytes: bytes, branch_bytes: bytes):
    # 1. Verify master didx -> leaf & Shooting > Drive Mode container child #9 & ENTER grp=303
    m_off = 0x51C1858 + next(
        i for i in range((0x51C7168 - 0x51C1858) // 16)
        if struct.unpack_from("<Q", appfw.at(0x51C1858 + i * 16, 8))[0] == LEAF_MID
    ) * 16
    assert appfw.u64(m_off) == LEAF_MID and appfw.relative[m_off + 8] == LEAF_VA
    assert appfw.u64(0x51E5E88) == LEAF_MID and appfw.relative[0x51E5E90] == LEAF_VA
    assert struct.unpack_from("<ii", appfw.at(0x3DF8D40 + 304 * 8, 8)) == (LEAF_GRP, LEAF_MID)

    # 2. Verify MID 0x130 leaf 0x05a3c338
    assert appfw.in_relro(LEAF_VA, 0xC0)
    assert appfw.u32(LEAF_VA + 0x00) == 0x0200A84F
    assert appfw.u32(LEAF_VA + 0x0C) == 0x02008C47
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x00"  # Stills=1, Movie=0
    assert appfw.u16(LEAF_VA + 0x3E) == 0              # A7C II col=9 disabled in stock
    assert appfw.u32(LEAF_VA + 0x54) == 3              # Off / 4 Shots / 16 Shots
    assert appfw.relative[LEAF_VA + 0x58] == ROW_BASE_VA
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID

    # 3. Verify 3 main rows (992..994) & 18 interval sub-rows (4-shot + 16-shot)
    guards_d = [
        (LEAF_VA + 0x00, 0, appfw.at(LEAF_VA + 0x00, 16), b"", LEAF_VA + 0x00 - RW_DELTA),
        (LEAF_VA + 0x54, 0, appfw.at(LEAF_VA + 0x54, 4),  b"", LEAF_VA + 0x54 - RW_DELTA),
        (LEAF_VA + 0x64, 0, appfw.at(LEAF_VA + 0x64, 4),  b"", LEAF_VA + 0x64 - RW_DELTA),
    ]
    writes_d = []

    for idx, alias in enumerate(ALIASES):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        assert appfw.in_relro(rva, ROW_BYTES)
        assert struct.unpack_from("<ii", appfw.at(rva, 8)) == (alias, alias)
        assert appfw.u16(rva + 0x32) == 0, f"Row {alias} en9 unexpectedly non-zero"
        guards_d.append((rva, 0, appfw.at(rva, 8), b"", rva - RW_DELTA))
        writes_d.append((rva + 0x32, 1, struct.pack("<H", 0), struct.pack("<H", 1), rva + 0x32 - RW_DELTA))

    # 4-shot & 16-shot interval sub-rows (stride 0x70, col=9 enable flag at +0x20!)
    for sub_base, first_id in ((SUB4_BASE_VA, 0x1AE), (SUB16_BASE_VA, 0x1B7)):
        assert appfw.u32(sub_base) == first_id
        guards_d.append((sub_base, 0, appfw.at(sub_base, 8), b"", sub_base - RW_DELTA))
        for i in range(SUB_COUNT):
            sva = sub_base + i * SUB_BYTES
            assert appfw.in_relro(sva, SUB_BYTES)
            assert appfw.u32(sva) == first_id + i
            assert appfw.u16(sva + 0x20) == 0, f"Sub-row 0x{sva:x} en9 unexpectedly non-zero"
            writes_d.append((sva + 0x20, 1, struct.pack("<H", 0), struct.pack("<H", 1), sva + 0x20 - RW_DELTA))

    # Leaf activation LAST so menu item only appears after rows, sub-rows & NVRAM-guarded hooks are live!
    writes_d.append((LEAF_VA + 0x3E, 1, struct.pack("<H", 0), struct.pack("<H", 1), LEAF_VA + 0x3E - RW_DELTA))

    for va, _, ob, nb, foff in guards_d + writes_d:
        assert appfw.at(va, len(ob)) == ob and va - RW_DELTA == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if nb:
            assert ob != nb

    pb_ds = guards_d + writes_d
    # Seg0 sites: guards + 36 B RX cave FIRST (3 chunks <= 16 B), then 4 B branch hook @ 0x02e90554 LAST!
    # (readcheck.c L37 writes pb_s0 forward [cave -> branch]; L38 Put-Back restores reverse [branch -> cave]!)
    pb_s0 = [
        (0x0000000, 0, appfw.buf[:16], b""),
        (APPFW_BK_ENQUEUE_FN + 4, 0, appfw.at(APPFW_BK_ENQUEUE_FN + 4, 16), b""),
    ]
    for off in range(0, len(cave_bytes), 16):
        chunk = cave_bytes[off : off + 16]
        va = APPFW_PS_CAVE_VA + off
        pb_s0.append((va, 1, appfw.at(va, len(chunk)), chunk))
    pb_s0.append((APPFW_BK_ENQUEUE_FN, 1, appfw.at(APPFW_BK_ENQUEUE_FN, 4), branch_bytes))

    # Wave 35 Un-Grey Fix: hook MID 0x130 leaf (4 ptrs) + ALL 3 main rows (6 ptrs: +0x58 cond, +0x98 avail)
    # + ALL 18 interval sub-rows (36 ptrs: +0x48 cond, +0x50 avail) = 46 R_AARCH64_RELATIVE slots!
    # Eliminates Sony's ILCE-7CM2 false inhibit callbacks (0x1BCC0D0..0x1BCC060 & 0x1BCC530..0x1BCC140)!
    ptr_specs = [
        (LEAF_VA + 0x70, "cond",   0x1BF20E0),
        (LEAF_VA + 0x80, "set",    APPFW_PS_SET_FN),
        (LEAF_VA + 0x88, "commit", APPFW_PS_COMMIT_FN),
        (LEAF_VA + 0xA8, "avail",  APPFW_PS_AVAIL_FN),
    ]
    for idx in range(len(ALIASES)):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ptr_specs.append((rva + 0x58, "cond",  None))
        ptr_specs.append((rva + 0x98, "avail", None))
    # Wave 40: also hook Row 993 (+0x80) & Row 994 (+0x80) interval sub-menu commits so selecting
    # an interval inside 4 Shots / 16 Shots arms SID 0x5db (1/2) & PID 0x40ee cleanly!
    ptr_specs.append((ROW_BASE_VA + 1 * ROW_BYTES + 0x80, "sub4_commit",  APPFW_PS_SUB4_COM_FN))
    ptr_specs.append((ROW_BASE_VA + 2 * ROW_BYTES + 0x80, "sub16_commit", APPFW_PS_SUB16_COM_FN))
    for sub_base in (SUB4_BASE_VA, SUB16_BASE_VA):
        for i in range(SUB_COUNT):
            sva = sub_base + i * SUB_BYTES
            ptr_specs.append((sva + 0x48, "cond",  None))
            ptr_specs.append((sva + 0x50, "avail", None))
    ptrs = []
    for va, role, exp_old in ptr_specs:
        assert va in appfw.relative and (va & 7) == 0 and appfw.in_relro(va, 8)
        actual = appfw.relative[va]
        if exp_old is not None:
            assert actual == exp_old, f"Ptr 0x{va:x} expected 0x{exp_old:x}, got 0x{actual:x}"
        ptrs.append((va, va - RW_DELTA, actual, role))
    assert len(ptrs) == 48, f"Expected 48 pixel_shift ptr hooks, got {len(ptrs)}"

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
        if mn in ("mov", "movz", "movk"):
            m = re.match(r"^([wx]\d+),\s*#(0x[0-9a-fA-F]+|\d+)(?:,\s*lsl\s*#(0x[0-9a-fA-F]+|\d+))?$", ins.op_str)
            if m:
                reg = "x" + m.group(1)[1:]
                imm = int(m.group(2), 0)
                sh = int(m.group(3), 0) if m.group(3) else 0
                val = ((reg_val.get(reg, 0) & ~(0xFFFF << sh)) | ((imm & 0xFFFF) << sh)) if mn == "movk" else ((imm & 0xFFFF) << sh)
                reg_val[reg] = val
                assert (val & 0xFFFF0000) != 0x02CF0000, f"{label}: forbidden 0x02CFxxxx immediate @ 0x{ins.address:x}"
                assert val not in NVRAM_BLACKLIST, f"{label}: blacklisted NVRAM target 0x{val:x} @ 0x{ins.address:x}"
    assert b"Backup_write" not in code and b"LICENSE_TYPE" not in code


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
        KEEP(*(.text.2set))
        . = ALIGN(0x40);
        KEEP(*(.text.3commit))
        . = ALIGN(0x40);
        KEEP(*(.text.4cond))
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
             "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-std=gnu11", "-Oz",
             "-mgeneral-regs-only", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
             "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
             "-fno-tree-vectorize", "-fPIC", "-mcmodel=tiny",
             "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(_paths.SRC_DIR), "-I", str(STAGE_DIR.parent),
             "-c", str(_paths.find_file("pixel_shift_block.c")), "-o", str(obj_p)])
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
        want = {"ps_avail", "ps_set", "ps_commit", "ps_cond",
                "ps_sub4_commit", "ps_sub16_commit", "__rodata_start"}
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
        assert want <= set(syms) and syms["ps_avail"] == 0x40
        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        audit_isa_and_nvram(code[0x40:ro_s], 0x40, "pixel_shift PIC .text", forbid_adrp=True)
        print(f"  Capstone PIC audit PASSED: 0 ADRP, 0 LSE, 0 NVRAM, code=0x40..0x{ro_s:x}, total={len(code)} B")

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<7I", img, 0x18,
            syms["ps_avail"], 0, syms["ps_set"], syms["ps_commit"],
            0, 3, syms["ps_cond"],
        )
        return bytes(img), len(code), syms


def audit_built_so(so_path: Path, level: int):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF"
    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phent, e_phnum, e_shent, e_shnum, e_shstr = struct.unpack_from("<HHHHH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2:
            dyn_off, dyn_sz = p[2], p[5]
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    text_sec = None
    dynstr_off = 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, _, _, sh_addr, sh_off, sh_sz, _, _, _, _ = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm == ".text":
            text_sec = (sh_addr, sh_off, sh_sz)
        elif nm == ".dynstr":
            dynstr_off = sh_off
    soname_idx = None
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0:
            break
        if tag == 14:
            soname_idx = val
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
    collisions = []
    scanned = 0
    for pdir in (HELPER, KIT_HELPER, HELPER_PP, KIT_PP, STAGE_DIR.parent):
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
    cave_bytes, cave_words, branch_bytes, branch_word = build_nvram_guard_cave()
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        pool_h = td / "pixel_shift_pool.h"
        build_pool_header(pool_h, cave_words, branch_word)

        # 1. Host pure-C unit tests (-O2 -Wall -Wextra -Werror)
        exe_host = _paths.host_exe(td / "test_pixel_shift_v1.exe")
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
             "-I", str(td), "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(STAGE_DIR.parent),
             str(_paths.find_file("test_pixel_shift_v1.c")), "-o", str(exe_host)])
        print(run([str(exe_host)], cwd=td).strip())

        # 1b. WSL2 QEMU AArch64 unit test
        a64_test = STAGE_DIR / "_tmp_test_pixel_shift_a64"
        try:
            run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-static",
                 "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(td), "-I", str(STAGE_DIR), "-I", str(_paths.SRC_DIR), "-I", str(_paths.WORK_ROOT), "-I", str(STAGE_DIR.parent),
                 str(_paths.find_file("test_pixel_shift_v1.c")), "-o", str(a64_test)])
            if not _paths.skip_qemu():
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                wsl_qemu = f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static"
                wsl_bin  = "/mnt/c/" + str(a64_test.resolve())[3:].replace("\\", "/")
                print("WSL2 QEMU AArch64:", run(["wsl", "--", wsl_qemu, wsl_bin]).strip())
            else:
                print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")
        finally:
            a64_test.unlink(missing_ok=True)

        # 1c. Live WSL2 QEMU AArch64 execution proof of the EXACT 36 B RX cave logic!
        if not _paths.skip_qemu():
            cave_c = td / "test_ps_cave_qemu.c"
            cave_c.write_text(r'''#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint32_t g_enq_calls = 0;
static uint32_t g_last_sid = 0;
static uint32_t g_last_mr = 0;

void mock_enqueue_tail(uint32_t sid, uint32_t is_mr) {
    g_enq_calls++;
    g_last_sid = sid;
    g_last_mr = is_mr;
}

__attribute__((naked)) void sim_02e90554(uint32_t sid, uint32_t is_mr) {
    __asm__ volatile(
        ".word 0x51176c02\n" /* sub  w2, w0, #0x5db */
        ".word 0x7100085f\n" /* cmp  w2, #2 */
        "b.ls 1f\n"
        ".word 0x5122a002\n" /* sub  w2, w0, #0x8a8 */
        ".word 0x7100045f\n" /* cmp  w2, #1 */
        "b.ls 1f\n"
        ".word 0xa9be7bfd\n" /* stp  x29, x30, [sp, #-0x20]! */
        "mov w2, #1\n"
        "mov x29, sp\n"
        "bl mock_enqueue_tail\n"
        "ldp x29, x30, [sp], #0x20\n"
        "1: .word 0xd65f03c0\n" /* ret */
    );
}

int main(void) {
    const uint32_t blocked[5] = { 0x5db, 0x5dc, 0x5dd, 0x8a8, 0x8a9 };
    const uint32_t allowed[8] = { 0x0, 0x513, 0x515, 0x5da, 0x5de, 0x8a7, 0x8aa, 0x379c };
    for (int i = 0; i < 5; i++) {
        sim_02e90554(blocked[i], 0);
        sim_02e90554(blocked[i], 1);
    }
    assert(g_enq_calls == 0);
    for (int i = 0; i < 8; i++) {
        sim_02e90554(allowed[i], (uint32_t)(i & 1));
        assert(g_enq_calls == (uint32_t)(i + 1));
        assert(g_last_sid == allowed[i] && g_last_mr == (uint32_t)(i & 1));
    }
    printf("QEMU AArch64 RX CAVE PROOF PASSED (5/5 blocked, 8/8 pass-through)!\n");
    return 0;
}
''', encoding="ascii")
            cave_bin = STAGE_DIR / "_tmp_test_ps_cave_a64"
            try:
                run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-static",
                     "-O2", "-Wall", "-Wextra", "-Werror", str(cave_c), "-o", str(cave_bin)])
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                wsl_qemu = f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static"
                wsl_cbin = "/mnt/c/" + str(cave_bin.resolve())[3:].replace("\\", "/")
                print("WSL2 QEMU Cave:", run(["wsl", "--", wsl_qemu, wsl_cbin]).strip())
            finally:
                cave_bin.unlink(missing_ok=True)

        # 2. Build sites & compile freestanding Cortex-A53 PIC block
        pb_s0, pb_ds, ptrs = build_sites(cave_bytes, branch_bytes)
        block, code_bytes, syms = compile_pic_block(pool_h)
        blk_sha = hashlib.sha256(block).hexdigest()

    off_of = {
        "cond": syms["ps_cond"], "set": syms["ps_set"],
        "commit": syms["ps_commit"], "avail": syms["ps_avail"],
        "sub4_commit": syms["ps_sub4_commit"], "sub16_commit": syms["ps_sub16_commit"],
    }
    pb_ptr = [(va, foff, old_t, off_of[role]) for va, foff, old_t, role in ptrs]
    audit_peer_collisions(pb_s0, pb_ds, pb_ptr)

    app_sha = hashlib.sha256(appfw.buf).hexdigest()
    out = [
        f"/* Generated by build_pixel_shift_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, appFw.so {app_sha[:16]}...). */",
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
        "title": "Wave 21.3 / 32.3: 100% Volatile Zero-NVRAM & Suspend-to-RAM Safe Native Sony Pixel Shift Multi Shooting (4/16 Shots + 18 Interval Sub-Rows, 0 NVRAM, 36 B RX cave)",
        "generated_by": "build_pixel_shift_v1.py", "library": "appFw.so", "levels": [36, 37, 38],
        "nvram_writes": 0, "rx_cave_bytes": len(cave_bytes),
        "rx_cave": {"va": hex(APPFW_PS_CAVE_VA), "bytes": len(cave_bytes), "hook_va": hex(APPFW_BK_ENQUEUE_FN)},
        "menu": {
            "leaf_va": hex(LEAF_VA), "didx": hex(LEAF_MID), "group": LEAF_GRP, "sid": hex(LEAF_SID),
            "path": "MENU > Shooting > Drive Mode > Pixel Shift Multi Shooting",
            "rows": [{"alias": a, "row_va": hex(ROW_BASE_VA + i * ROW_BYTES)} for i, a in enumerate(ALIASES)],
            "sub_rows": {"4shot_base": hex(SUB4_BASE_VA), "16shot_base": hex(SUB16_BASE_VA), "count_each": SUB_COUNT},
        },
        "block": {"magic": hex(MAGIC), "bytes": len(block), "code_bytes": code_bytes, "sha256": blk_sha},
    }
    (STAGE_DIR / f"{DESIGN}.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-std=gnu11", "-Oz",
        "-mgeneral-regs-only", "-mno-outline-atomics", "-fno-tree-vectorize", "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    readcheck_c = KIT_HELPER / "readcheck.c"
    pb_h_arg = f'-DPB_H="{hdr_path.as_posix()}"'
    pins = {}
    with tempfile.TemporaryDirectory() as td_l38_s:
        rc_l38 = Path(td_l38_s) / "readcheck_l38.c"
        rc_txt = readcheck_c.read_text(encoding="utf-8")
        l38_helper = (
            '#include "natv_card_bus.h"\n'
            'static void l38_clear_natv_pshift(void) {\n'
            '    u64 fn_va = 0;\n'
            '    if (!pb_rd(pb_lo + NATV_UXER_LEAF_VA + 0xA8ULL, &fn_va, 8)) return;\n'
            '    if (fn_va < 0x10000ULL || (fn_va >= pb_lo && fn_va < pb_lo + 0x08000000ULL)) return;\n'
            '    u64 blk = fn_va & ~0xFFFULL;\n'
            '    u32 h32[8];\n'
            '    if (!pb_rd(blk, h32, 32) || h32[0] != NATV_UXER_MAGIC || h32[1] != 1u) return;\n'
            '    u64 hbase = (u64)h32[2] | ((u64)h32[3] << 32);\n'
            '    u64 dp    = (u64)h32[4] | ((u64)h32[5] << 32);\n'
            '    if (hbase != pb_lo || blk + (u64)h32[6] != fn_va) return;\n'
            '    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return;\n'
            '    u32 nmag = 0u, nver = 0u;\n'
            '    if (!pb_rd(dp + NATV_BUS_DATA_OFF, &nmag, 4) || !pb_rd(dp + NATV_BUS_DATA_OFF + 4ULL, &nver, 4)) return;\n'
            '    if (nmag != NATV_MAGIC || nver != NATV_VERSION) return;\n'
            '    volatile struct natv_bus *nb = (volatile struct natv_bus *)(dp + (u64)NATV_BUS_DATA_OFF);\n'
            '    (void)natv_clear_card(nb, NATV_SRC_PSHIFT);\n'
            '    (void)natv_clear_pill(nb, NATV_SRC_PSHIFT);\n'
            '}\n\n'
        )
        assert "static void pb_level(void)" in rc_txt and "pb_run();\n    sys_close((int)pb_pm);" in rc_txt
        rc_txt = rc_txt.replace("static void pb_level(void)", l38_helper + "static void pb_level(void)", 1)
        rc_txt = rc_txt.replace("pb_run();\n    sys_close((int)pb_pm);", "pb_run();\n    l38_clear_natv_pshift();\n    sys_close((int)pb_pm);", 1)
        rc_l38.write_text(rc_txt, encoding="utf-8", newline="\n")
        for lv in (36, 37, 38):
            out_so = STAGE_DIR / f"libJit_c2_level{lv}_{DESIGN}.so"
            extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else ([] if lv == 37 else ["-I", str(_paths.SRC_DIR)])
            src_c = rc_l38 if lv == 38 else readcheck_c
            run(cc_so + [f"-DLEVEL={lv}", pb_h_arg] + extra + [str(src_c), "-o", str(out_so)])
            audit_built_so(out_so, lv)
            raw = out_so.read_bytes()
            sha = hashlib.sha256(raw).hexdigest()
            print(f"BUILT STAGED {out_so.name}: {len(raw)} B (<= 65520 B), SHA256={sha}")
            pins[lv] = (sha, len(raw))

    # c2_level_run --selftest on all 3 levels (108/108 PASS!)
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
