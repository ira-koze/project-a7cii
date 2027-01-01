#!/usr/bin/env python3
"""
build_anamorphic_ibis_v1.py — Build, Ver. 2.01 cpapp-b.bin + appFw.so + libsencore.so Verify,
                              Host/Ubuntu-GCC-Test, WSL2-QEMU-AArch64-Test, Capstone ARM64 &
                              Thumb-2 Audit, Collision-Check, Selftest (36/36 x 3) &
                              Layer-1 QEMU Coexistence Smoke for:
                              Wave 39 Deliverable 2: `anamorphic_ibis_c2_v1` (`--anamorphic-ibis`)
                              (True 2-Axis Anamorphic IBIS Directional Scaling + 90-deg Vertiscope
                               Auto-Sync via pure volatile ephemeral AP->CP DMA, 0 NAND, 0 NVRAM).
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import argparse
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

REPO_ROOT  = _paths.REPO_ROOT
COMMON_DIR = _paths.SRC_DIR
MOD_ROOT   = _paths.MOD_ROOT
PY         = _paths.PY
KIT_TOOLS  = _paths.UPSTREAM_DIR / "windows" / "tools"
DEV        = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
APPFW_P    = DEV / "nflasha15_unpacked" / "lib" / "appFw.so"
LIBOBJ_P   = DEV / "nflasha15_unpacked" / "lib" / "libObj.so"
LIBSEN_P   = DEV / "nflasha15_unpacked" / "lib" / "libsencore.so"
CPAPP_P    = DEV / "nflasha8_unpacked" / "cpapp-b.bin"

STAGE_ROOT = _paths.work_dir("build_anamorphic_ibis_v1")
STAGE_PP   = STAGE_ROOT / "helper_pp"
STAGE_C2   = STAGE_ROOT / "helper_c2"
STAGE_DES  = STAGE_ROOT / "designs"

DESIGN     = "anamorphic_ibis_c2_v1"
MAGIC      = 0x53494241  # 'ABIS'
DATA_WORDS = 24
LEAF_BYTES = 0xC0
ROW_BYTES  = 0xB8

# Verified Ver. 2.01 SHA-256 digests
EXP_SHA_APPFW  = "2ea02f7ecbc5bb917316fe8ef4ce5ffd87eb66efaae78ba2ce11420552df539b"
EXP_SHA_LIBOBJ = "c0897d72a40bf0a161fa7f89e9a34eef4d19e0506c7817a5c11a6f53897cdbbc"
EXP_SHA_CPAPP  = "f5a477588698ef965748903b8959a39ce4f59ffd4aee4d4234ef1670f56a1428"

# Exclusive Wave 40 dead-parent zero-hijack donor leaf (relocated from 0x040C which was
# special-cased at appFw 0x01B59BA4 inside vt[+0xA8] 0x01B598B0!; 0 Tab 0..7 refs,
# sole parent cid=0x40A @ 0x05AC0DE8 has vis4c==0 && vis4e==0, native scr=(0x02E1,0x04B7)!)
LEAF_MID        = 0x040D
LEAF_VA         = 0x05ADE0D8
LEAF_GRP        = 1024
LEAF_SID        = 0x07D8
STOCK_NROWS     = 2
STOCK_ROWS_VA   = 0x05AB2010

# 7 exclusive orphan rows from dead leaf 0x05F7 (0x05A7F340, en9=0, 0 parents, 0 Tab refs):
# r[26..32] @ 0x05A0A668..0x05A0AB6F, aliases 5227..5233, RB-tree 0x7602f70: 1513 -> 1024
ROW_OWNER_MID   = 0x05F7
ROW_OWNER_VA    = 0x05A7F340
ROW_BASE_VA     = 0x05A0A668
LEAF_RBTREE_OLD = 1513
ALIASES         = [5227, 5228, 5229, 5230, 5231, 5232, 5233]

# Ver. 2.01 appFw.so hijacked/special-cased didx blacklist (0x01B5DADC, 0x01B71AF4, 0x01B598B0, 0x01794260)
FORBIDDEN_HIJACK_DIDX = (
    set(range(0x0024, 0x002B))
    | set(range(0x002B, 0x0048))
    | set(range(0x004E, 0x0055))
    | set(range(0x0056, 0x0075))
    | set(range(0x0081, 0x0099))
    | {0x01A6, 0x01A7, 0x01BD, 0x040C, 0x059D}
)

LABELS_TXT = [
    "Anamorphic IBIS",
    "Off",
    "1.33x Anamorphic IBIS",
    "1.5x Anamorphic IBIS",
    "1.6x Anamorphic IBIS",
    "1.8x Anamorphic IBIS",
    "2.0x Anamorphic IBIS",
    "Auto-Sync De-Sq + 90deg",
]

# Verified Ver. 2.01 AP offsets
APPFW_DLSYM          = 0x0165E810
APPFW_DLSYM_GOT      = 0x05BC1C10
APPFW_REC_STATUS_FN  = 0x0285C1E0
APPFW_REC_STATUS_OFF = 0x07E54C38
APPFW_GETTER_ROLL    = 0x0287A598
APPFW_ROLL_OFF       = 0x07E82758
APPFW_GETTER_IMU_INV = 0x02861BFC
APPFW_IMU_INV_OFF    = 0x07E66A50
LIBOBJ_INST          = 0x00174F78
LIBOBJ_MKTEXT        = 0x0012459C
LIBOBJ_IMPL          = 0x002EC9B8
LIBSC_ALLOC          = 0x0000EDA0
LIBSC_FREE           = 0x0000EFA4
LIBSC_CCACHE         = 0x00013B9C
LIBSC_DMMCP          = 0x00013C80
LIBSC_XFER           = 0x00013D90

# Verified Ver. 2.01 CP (cpapp-b.bin, base 0x00108000) addresses & exact stock bytes
CP_BASE             = 0x00108000
CP_MAILBOX_VA       = 0x001158C0
CP_HOOK_CAVE_VA     = 0x00C2FD00  # 64 B aligned inside verified 92 B zero SOLID .text hole 0x00C2FCF4..0x00C2FD50!
CP_EXEC_CAVE_LO     = 0x00C2F3E0
CP_EXEC_CAVE_HI     = 0x00C30000
CP_COLD_FLUSH_VA    = 0x00C2FF00
CP_SITE_VA          = 0x00AB7AFA
CP_SITE_STOCK_10B   = bytes([0x41, 0xF6, 0x35, 0x30, 0x10, 0x80, 0x01, 0x20, 0x70, 0x47])
CP_PATCH_BW_4B      = bytes([0x78, 0xF1, 0x01, 0xB9])  # b.w #0x00c2fd00 (Capstone-verified!)
# Menus-only experimental lab CP headers + superseded pre-W15 legacy CP headers that extend into
# 0x00C2FD00..0x00C2FD3F (also guarded at runtime by Pre-flight Guard 1 requiring 64 zero bytes!).
# NOTE: af_spot_custom_cp_c2_v1.h & highfps_scope_cp_c2_v1.h are NO LONGER excluded — strictly verified 0-collision!
LEGACY_EXCL_CP_CAVE_HEADERS = {
    "expected_words_low_rs_cp_c2_v1.h",
    "expected_words_og1080_hfr_cp_c2_v1.h",
    "expected_words_og58k_50p_cp_c2_v1.h",
    "expected_words_og_allfps_cp_c2_v1.h",
    "expected_words_og_multi_cp_c2_v1.h",
    "expected_words_og_multi_cp_pal_c2_v1.h",
    "expected_words_og57cp_safe_c2_v1.h",
    "expected_words_og57cp_safe_c2_v2.h",
    "expected_words_ogan69cp_safe_c2_v1.h",
    "expected_words_ogan69cp_safe_c2_v2.h",
    "expected_words_outsz2560_safe_c2_v3.h",
}
# Critical active CP peers that MUST be present and verified 0-collision against 0x00C2FD00..0x00C2FD3F:
REQUIRED_ZERO_COLLISION_CP_HEADERS = {
    "expected_words_og_multi_cp_w15_c2_v1.h",
    "expected_words_og_multi_cp_pal_w15_c2_v1.h",
    "expected_words_ff60p_2f_8lane_c2_v1.h",
    "expected_words_af_spot_custom_cp_c2_v1.h",
    "expected_words_highfps_scope_cp_c2_v1.h",
    "expected_words_rs_gyro_rtmd_cp_c2_v1.h",
    "expected_words_evffill_c2_v1.h",
    "expected_words_xpan_cp_c2_v1.h",
}
CP_THUMB_HOOK_52B   = bytes.fromhex(
    "012814d81ab445f6c003c0f211031c6844f24121c5f249318c4207d1043333f8100018b11abc1080012070471abc41f63530108001207047"
)
# Both CXD90057 BIS DSP and External SPI Servo MCU callers of 0x00ab7afa:
CP_CALLERS_00AB7AFA = (0x0041CE32, 0x0041CE3C, 0x00A6ACD8, 0x00A6ACE2)

NVRAM_BLACKLIST = {
    0x36830A8, 0x250BB00, 0x26191E4, 0x2619264, 0x2619404,
    0x26199C8, 0x2619A3C, 0x2619AB0, 0x2619370, 0x1C00A04, 0x25704FC,
    0x165EB40, 0x165F290, 0x165F610, 0x35AA890, 0x35AA8A8,
    0x2CF195C, 0x2CF01FC, 0x35AA8C0, 0x1C2732C,
}
LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_ARITH_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
    "fcmp", "fcmpe", "fcvt", "scvtf", "ucvtf", "fmov", "fneg", "fabs",
    "fsqrt", "fmax", "fmin", "frint", "fcsel",
)
FP_SIMD_REG_RE = re.compile(r"\b(?:[bhsdqv]\d+|fpcr|fpsr)\b")
FORBIDDEN_OBJ_RELOC_TYPES = {257: "R_AARCH64_ABS64", 1027: "R_AARCH64_RELATIVE"}
FORBIDDEN_CLEANROOM_TOKS = ("ko-fi", "kofi", "cdn.", "unpkg", "jsdelivr", "innerhtml", "c:\\users\\")


class Elf64Img:
    def __init__(self, path: Path, exp_sha: str | None = None):
        self.path = path
        self.buf = path.read_bytes()
        self.sha = hashlib.sha256(self.buf).hexdigest()
        if exp_sha is not None:
            assert self.sha == exp_sha, f"{path.name} SHA mismatch: {self.sha} != {exp_sha}"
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
            base_off = self.v2o(dt[7], dt[8])
            for k in range(dt[8] // 24):
                ro, ri, ra = struct.unpack_from("<QQq", self.buf, base_off + 24 * k)
                self.relocated.update(range(ro, ro + 8))
                if (ri & 0xFFFFFFFF) == 0x403:
                    self.relative[ro] = ra
        if 0x17 in dt and 2 in dt:
            base_off = self.v2o(dt[0x17], dt[2])
            for k in range(dt[2] // 24):
                ro, = struct.unpack_from("<Q", self.buf, base_off + 24 * k)
                self.relocated.update(range(ro, ro + 8))

    def v2o(self, va: int, n: int = 1) -> int:
        for p in self.loads:
            if p[3] <= va and va + n <= p[3] + p[5]:
                return p[2] + (va - p[3])
        raise KeyError(hex(va))

    def rw_delta(self, va: int) -> int:
        for p in self.loads:
            if p[3] <= va < p[3] + p[5]:
                return p[3] - p[2]
        raise KeyError(hex(va))

    def at(self, va: int, n: int) -> bytes:
        o = self.v2o(va, n)
        return self.buf[o : o + n]

    def u64(self, va: int) -> int: return struct.unpack("<Q", self.at(va, 8))[0]
    def u32(self, va: int) -> int: return struct.unpack("<I", self.at(va, 4))[0]
    def u16(self, va: int) -> int: return struct.unpack("<H", self.at(va, 2))[0]
    def words(self, va: int, n: int) -> list[int]: return list(struct.unpack(f"<{n}I", self.at(va, 4 * n)))
    def in_relro(self, va: int, n: int) -> bool:
        return self.relro is not None and self.relro[3] <= va and va + n <= self.relro[3] + self.relro[5]


def run(cmd, cwd=None):
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run([str(x) for x in cmd], cwd=cwd, capture_output=True, text=True,
                       encoding="utf-8", errors="replace", env=env)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def hx(b: bytes) -> str: return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: assert len(b) <= 16; return hx(b.ljust(16, b"\x00"))
def fmt_u32(ws) -> str: return ", ".join(f"0x{w:08x}u" for w in ws)


def verify_source_invariants():
    for fname in ("anamorphic_ibis_core.h", "anamorphic_ibis_block.c"):
        txt = (COMMON_DIR / fname).read_text(encoding="utf-8")
        low = txt.lower()
        for tok in FORBIDDEN_CLEANROOM_TOKS:
            assert tok not in low, f"Forbidden token {tok!r} in {fname}!"
        assert '"/tmp/' not in txt, f"Forbidden /tmp/ path in {fname}!"
    blk = (COMMON_DIR / "anamorphic_ibis_block.c").read_text(encoding="utf-8")
    assert "anib_cp_write_allowed" in blk, "Missing CP address fence!"
    assert "an_read_rec_status" in blk, "Missing REC guard!"
    assert "an_rollback_from_snap" in blk, "Missing snapshot rollback!"
    assert "an_cp_poke_raw32" in blk and "an_cp_peek_raw32" in blk, "Missing raw-poke I-cache flush!"
    assert "an_cp_dmm_write_16" in blk and "anib_cp_dmm_buf_allowed" in blk, "Missing SenSlave WR DMM I-cache fallback!"
    assert "natv_card_bus.h" in blk and "natv_publish_pill" in blk and "natv_clear_pill" in blk, "Missing NATV pill wiring!"
    print("  [SOURCE AUDIT] 0 /tmp/ paths, 0 CDNs, strict CP fence + raw-poke I-cache + NATV pill + REC guard verified!")


def verify_ver201_cpapp_and_thumb2():
    cp = CPAPP_P.read_bytes()
    sha = hashlib.sha256(cp).hexdigest()
    assert sha == EXP_SHA_CPAPP, f"cpapp-b.bin SHA mismatch: {sha}"

    # 1. Verify pure-data mailbox (0x001158C0..+64) AND executable SOLID .text cave (0x00C2FD00..+64)
    #    are 100% all-zero stock, 64 B aligned, and cave lies strictly inside 0x00C2F3E0..0x00C2FF00!
    assert (CP_MAILBOX_VA & 63) == 0 and (CP_HOOK_CAVE_VA & 63) == 0
    assert CP_EXEC_CAVE_LO <= CP_HOOK_CAVE_VA and CP_HOOK_CAVE_VA + 64 <= CP_EXEC_CAVE_HI
    assert CP_HOOK_CAVE_VA + 64 <= CP_COLD_FLUSH_VA or CP_HOOK_CAVE_VA >= CP_COLD_FLUSH_VA + 64
    mb_off = CP_MAILBOX_VA - CP_BASE
    cv_off = CP_HOOK_CAVE_VA - CP_BASE
    assert cp[mb_off : mb_off + 64] == b"\x00" * 64, "CP mailbox 0x001158C0..+64 is NOT all-zero!"
    assert cp[cv_off : cv_off + 64] == b"\x00" * 64, f"CP exec cave 0x{CP_HOOK_CAVE_VA:08x}..+64 is NOT all-zero!"
    # Also verify full 92-byte enclosing hole 0x00C2FCF4..0x00C2FD50 is 100% zero in Ver. 2.01 cpapp-b.bin!
    hole_off = 0x00C2FCF4 - CP_BASE
    assert cp[hole_off : hole_off + 92] == b"\x00" * 92, "CP 92 B hole 0x00C2FCF4..0x00C2FD50 is NOT all-zero!"

    # 2. Verify exact 10 B stock get_gyro_sensitivity @ 0x00ab7afa..0x00ab7b03
    s_off = CP_SITE_VA - CP_BASE
    assert cp[s_off : s_off + 10] == CP_SITE_STOCK_10B, f"Unexpected 0x00ab7afa bytes: {cp[s_off:s_off+10].hex()}"

    # 3. Verify BOTH IBIS backends (CXD90057 BIS DSP + External SPI Servo MCU) BL directly to 0x00ab7afa!
    md_t = C.Cs(C.CS_ARCH_ARM, C.CS_MODE_THUMB)
    for caller in CP_CALLERS_00AB7AFA:
        co = caller - CP_BASE
        ins = list(md_t.disasm(cp[co : co + 4], caller))
        assert len(ins) == 1 and ins[0].mnemonic == "bl" and int(ins[0].op_str.lstrip("#"), 0) == CP_SITE_VA, (
            f"Caller 0x{caller:08x} does not BL 0x00ab7afa: {[(i.mnemonic, i.op_str) for i in ins]}"
        )

    # 4. Verify Telemetry CSV header string @ 0x00f89240 contains GyroPIDOUT_Gain_0 & GyroPIDOUT_Gain_1
    hdr_off = 0x00F89240 - CP_BASE
    hdr_s = cp[hdr_off : hdr_off + 2048]
    assert b"GyroPIDOUT_Gain_0" in hdr_s and b"GyroPIDOUT_Gain_1" in hdr_s

    # 5. Disassemble & verify our 52 B Thumb-2 hook @ 0x00c2fd00 and 4 B B.W @ 0x00ab7afa!
    bw_ins = list(md_t.disasm(CP_PATCH_BW_4B, CP_SITE_VA))
    assert len(bw_ins) == 1 and bw_ins[0].mnemonic == "b.w" and int(bw_ins[0].op_str.lstrip("#"), 0) == CP_HOOK_CAVE_VA
    hk_ins = list(md_t.disasm(CP_THUMB_HOOK_52B, CP_HOOK_CAVE_VA))
    assert sum(i.size for i in hk_ins) == len(CP_THUMB_HOOK_52B)
    assert hk_ins[0].mnemonic == "cmp" and hk_ins[-1].mnemonic == "bx" and hk_ins[-4].op_str == "r0, #0x1b35"
    # Verify every internal branch inside the 52 B Thumb-2 hook lands on the fallback movw r0, #0x1b35!
    fb_pop_va   = CP_HOOK_CAVE_VA + 0x2C
    fb_nopop_va = CP_HOOK_CAVE_VA + 0x2E
    for ins in hk_ins:
        if ins.mnemonic == "bhi":
            tgt_tok = ins.op_str.split(",")[-1].strip().lstrip("#")
            assert int(tgt_tok, 0) == fb_nopop_va, f"Unexpected bhi target {ins.op_str}"
        elif ins.mnemonic in ("bne", "cbz"):
            tgt_tok = ins.op_str.split(",")[-1].strip().lstrip("#")
            assert int(tgt_tok, 0) == fb_pop_va, f"Unexpected {ins.mnemonic} target {ins.op_str}"

    # 6. Verify 0 collisions across ALL CP expected_words_*.h headers (mailbox+site across ALL;
    #    executable cave 0x00C2FD00..+64 across ALL active Wave 15-41 headers!)
    always_cp_bytes = set(range(CP_MAILBOX_VA, CP_MAILBOX_VA + 64)) | set(range(CP_SITE_VA, CP_SITE_VA + 4))
    cave_cp_bytes   = set(range(CP_HOOK_CAVE_VA, CP_HOOK_CAVE_VA + 64))
    test_ct6 = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    cp_checked, active_checked = 0, 0
    seen_cp = set()
    for d in (_paths.HELPER_DIR, test_ct6 / "helper", REPO_ROOT / ".build_work"):
        if not d.exists():
            continue
        for hp in sorted(d.rglob("expected_words_*.h")):
            if hp.name in seen_cp:
                continue
            seen_cp.add(hp.name)
            cp_checked += 1
            is_legacy = hp.name in LEGACY_EXCL_CP_CAVE_HEADERS
            if not is_legacy:
                active_checked += 1
            txt = hp.read_text(encoding="utf-8", errors="replace")
            for m in re.finditer(r"\{\s*0x([0-9a-fA-F]+)\s*,\s*(?:(\d+)\s*,)?", txt):
                a = int(m.group(1), 16)
                ln = int(m.group(2)) if (m.group(2) and 0 < int(m.group(2)) <= 4096) else 4
                for b in range(a, a + ln):
                    assert b not in always_cp_bytes, f"CP MAILBOX/SITE COLLISION with {hp.name} @ 0x{b:08x}!"
                    if not is_legacy:
                        assert b not in cave_cp_bytes, f"CP EXEC CAVE COLLISION with {hp.name} @ 0x{b:08x}!"
    missing_req = REQUIRED_ZERO_COLLISION_CP_HEADERS - seen_cp
    assert not missing_req, f"Required active CP peer headers missing from scan: {sorted(missing_req)}"
    print(f"  [VER 2.01 CPAPP] Verified cpapp-b.bin (0x00ab7afa stock + 4/4 BIS/SPI callers + "
          f"mailbox 0x{CP_MAILBOX_VA:08x} + 92B hole 0x00c2fcf4..0x00c2fd50 & cave 0x{CP_HOOK_CAVE_VA:08x} all-zero + "
          f"56B Thumb-2 hook + 0 collisions across {active_checked}/{cp_checked} active CP headers "
          f"incl. {len(REQUIRED_ZERO_COLLISION_CP_HEADERS)}/{len(REQUIRED_ZERO_COLLISION_CP_HEADERS)} required peers)!")


def audit_dead_donor_leaf(appfw: Elf64Img):
    assert appfw.u16(LEAF_VA + 0x3E) == 0 and appfw.u16(ROW_OWNER_VA + 0x3E) == 0
    for t in range(8):
        tva = 0x51DF8C8 + t * 0x2B30
        ng = appfw.u32(tva + 0x10)
        for g in range(ng):
            gva = tva + 0x18 + g * 0x2E0
            ni = appfw.u32(gva + 0x08)
            for it in range(ni):
                iva = gva + 0x10 + it * 24
                assert appfw.relative.get(iva + 8, 0) not in (LEAF_VA, ROW_OWNER_VA)
                assert appfw.u64(iva) not in (LEAF_MID, ROW_OWNER_MID)

    leaf_parents, row_parents = [], []
    for i in range(112):
        ent = 0x51DF1C8 + i * 16
        cid, cva = appfw.u32(ent), appfw.relative.get(ent + 8, 0)
        if not cva or not appfw.in_relro(cva, 0x70):
            continue
        for k in range(appfw.u32(cva + 0x60)):
            ce = cva + 0x70 + k * 16
            clva, cdid = appfw.relative.get(ce + 8, 0), appfw.u64(ce)
            if clva == LEAF_VA or cdid == LEAF_MID:
                assert appfw.u16(cva + 0x4C) == 0 and appfw.u16(cva + 0x4E) == 0
                leaf_parents.append((cid, cva))
            if clva == ROW_OWNER_VA or cdid == ROW_OWNER_MID:
                row_parents.append((cid, cva))
    assert len(row_parents) == 0

    our_rows = {ROW_BASE_VA + idx * ROW_BYTES for idx in range(len(ALIASES))}
    for i in range(1425):
        off = 0x51C1858 + i * 16
        mid, lva = appfw.u64(off), appfw.relative.get(off + 8, 0)
        if not lva or mid == ROW_OWNER_MID or not appfw.in_relro(lva, 0xC0):
            continue
        nr, rb = appfw.u32(lva + 0x54), appfw.relative.get(lva + 0x58, 0)
        if rb and 0 < nr <= 64:
            for r in range(nr):
                assert (rb + r * ROW_BYTES) not in our_rows

    assert struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DF8D40 + LEAF_MID * 8, 8)) == (LEAF_GRP, LEAF_MID)
    grp_map = {}
    for k in range(5424):
        ak, gk = struct.unpack_from("<ii", appfw.buf, appfw.v2o(0x3DD2960 + 8 * k, 8))
        if ak in ALIASES:
            grp_map[ak] = gk
    assert grp_map == {a: LEAF_RBTREE_OLD for a in ALIASES}
    for k in range(5424):
        ak, = struct.unpack_from("<i", appfw.at(0x51C7168 + 16 * k, 4))
        if ak in ALIASES:
            assert appfw.relative[0x51C7168 + 16 * k + 8] == ROW_BASE_VA + ALIASES.index(ak) * ROW_BYTES
    print(f"  [DEAD-OWNER AUDIT] leaf 0x{LEAF_MID:04x} (0x{LEAF_VA:08x}, grp={LEAF_GRP}, {len(leaf_parents)} dead parent) "
          f"+ 7 orphan rows 0x{ROW_OWNER_MID:04x} r[26..32] (RB-tree {LEAF_RBTREE_OLD}->{LEAF_GRP}): 100% PASS!")


def build_label_slots(appfw: Elf64Img):
    slots = []
    a0, b0 = appfw.u32(LEAF_VA + 0x00), appfw.u32(LEAF_VA + 0x0C)
    assert (a0 >> 24) == 2
    slots.append((LEAF_VA + 0x00, LEAF_VA + 0x0C if (b0 >> 24) == 2 else 0, a0, b0 if (b0 >> 24) == 2 else 0, LABELS_TXT[0]))
    for idx in range(len(ALIASES)):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        ra, rb = appfw.u32(rva + 0x08), appfw.u32(rva + 0x10)
        assert (ra >> 24) == 2
        slots.append((rva + 0x08, rva + 0x10 if (rb >> 24) == 2 else 0, ra, rb if (rb >> 24) == 2 else 0, LABELS_TXT[idx + 1]))
    return slots


def build_pool_header(path: Path, appfw: Elf64Img, libobj: Elf64Img, libsen: Elf64Img, label_slots):
    g_dlsym = appfw.words(APPFW_DLSYM, 4)
    g_rec   = appfw.words(APPFW_REC_STATUS_FN, 5)
    g_roll  = appfw.words(APPFW_GETTER_ROLL, 5)
    g_inv   = appfw.words(APPFW_GETTER_IMU_INV, 5)
    assert g_dlsym[3] == 0xD61F0220
    assert g_rec[4] == 0xD65F03C0 and g_roll[4] == 0xD65F03C0 and g_inv[4] == 0xD65F03C0
    lines = [
        f"/* Auto-generated by build_anamorphic_ibis_v1.py for {DESIGN} (Ver. 2.01). */",
        f"#define ANIBIS_LEAF_SID      0x{LEAF_SID:x}u",
        f"#define ANIBIS_NLABELS       {len(label_slots)}u",
        f"#define APPFW_DLSYM          0x{APPFW_DLSYM:x}UL",
        f"#define APPFW_DLSYM_GOT      0x{APPFW_DLSYM_GOT:x}UL",
        f"#define APPFW_REC_STATUS_FN  0x{APPFW_REC_STATUS_FN:x}UL",
        f"#define APPFW_REC_STATUS_OFF 0x{APPFW_REC_STATUS_OFF:x}UL",
        f"#define APPFW_GETTER_ROLL    0x{APPFW_GETTER_ROLL:x}UL",
        f"#define APPFW_ROLL_OFF       0x{APPFW_ROLL_OFF:x}UL",
        f"#define APPFW_GETTER_IMU_INV 0x{APPFW_GETTER_IMU_INV:x}UL",
        f"#define APPFW_IMU_INV_OFF    0x{APPFW_IMU_INV_OFF:x}UL",
        f"#define LIBOBJ_INST          0x{LIBOBJ_INST:x}UL",
        f"#define LIBOBJ_MKTEXT        0x{LIBOBJ_MKTEXT:x}UL",
        f"#define LIBOBJ_IMPL          0x{LIBOBJ_IMPL:x}UL",
        f"#define LIBSC_ALLOC          0x{LIBSC_ALLOC:x}UL",
        f"#define LIBSC_FREE           0x{LIBSC_FREE:x}UL",
        f"#define LIBSC_CCACHE         0x{LIBSC_CCACHE:x}UL",
        f"#define LIBSC_DMMCP          0x{LIBSC_DMMCP:x}UL",
        f"#define LIBSC_XFER           0x{LIBSC_XFER:x}UL",
        f"static const u32 ANIBIS_ALIASES[{len(ALIASES)}] = {{ " + ", ".join(f"{a}u" for a in ALIASES) + " };",
        f"static const u32 G_DLSYM[4]      = {{ {fmt_u32(g_dlsym)} }};",
        f"static const u32 G_REC_STATUS[5] = {{ {fmt_u32(g_rec)} }};",
        f"static const u32 G_ROLL[5]       = {{ {fmt_u32(g_roll)} }};",
        f"static const u32 G_IMU_INV[5]    = {{ {fmt_u32(g_inv)} }};",
        f"static const u32 G_OBJ_INST[7]   = {{ {fmt_u32(libobj.words(LIBOBJ_INST, 7))} }};",
        f"static const u32 G_OBJ_MKTEXT[8] = {{ {fmt_u32(libobj.words(LIBOBJ_MKTEXT, 8))} }};",
        f"static const u32 G_SC_ALLOC[4]   = {{ {fmt_u32(libsen.words(LIBSC_ALLOC, 4))} }};",
        f"static const u32 G_SC_FREE[4]    = {{ {fmt_u32(libsen.words(LIBSC_FREE, 4))} }};",
        f"static const u32 G_SC_CCACHE[4]  = {{ {fmt_u32(libsen.words(LIBSC_CCACHE, 4))} }};",
        f"static const u32 G_SC_DMMCP[4]   = {{ {fmt_u32(libsen.words(LIBSC_DMMCP, 4))} }};",
        f"static const u32 G_SC_XFER[4]    = {{ {fmt_u32(libsen.words(LIBSC_XFER, 4))} }};",
        "static const struct anib_label_slot ANIBIS_LABELS[ANIBIS_NLABELS] = {",
    ]
    for va_a, va_b, exp_a, exp_b, txt in label_slots:
        assert len(txt) < 28 and txt.isascii(), f"Bad label {txt!r}"
        lines.append(f'    {{ 0x{va_a:x}u, 0x{va_b:x}u, 0x{exp_a:08x}u, 0x{exp_b:08x}u, "{txt}" }},')
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def build_sites(appfw: Elf64Img, label_slots):
    rw_delta = appfw.rw_delta(LEAF_VA)
    assert appfw.in_relro(LEAF_VA, LEAF_BYTES)
    assert appfw.u16(LEAF_VA + 0x3E) == 0
    assert appfw.u32(LEAF_VA + 0x54) == STOCK_NROWS
    assert appfw.relative[LEAF_VA + 0x58] == STOCK_ROWS_VA
    assert appfw.u32(LEAF_VA + 0x64) == LEAF_SID
    assert appfw.u32(LEAF_VA + 0x20) == 0x000002E1 and appfw.u32(LEAF_VA + 0x24) == 0x000004B7
    assert appfw.at(LEAF_VA + 0x28, 2) == b"\x01\x01"
    assert appfw.u32(LEAF_VA + 0x60) == 0xFFFFFFFF
    assert appfw.relative.get(LEAF_VA + 0x70) == 0x01BF20E0, "Donor leaf+0x70 must be universal cond 0x01BF20E0!"
    assert appfw.u32(LEAF_VA + 0xBC) == 0x00000B81, "Donor leaf+0xBC must be universal 0x0B81 (0x01B7692C)!"
    assert LEAF_MID not in FORBIDDEN_HIJACK_DIDX, f"Donor leaf 0x{LEAF_MID:04x} is in Ver. 2.01 hijack blacklist!"

    guards_d = [
        (LEAF_VA + 0x20, 0, appfw.at(LEAF_VA + 0x20, 8), b"", LEAF_VA + 0x20 - rw_delta),
        (LEAF_VA + 0x64, 0, appfw.at(LEAF_VA + 0x64, 4), b"", LEAF_VA + 0x64 - rw_delta),
    ]
    labels_d, writes_d = [], []
    writes_d.append((
        LEAF_VA + 0x54, 1,
        struct.pack("<I", STOCK_NROWS), struct.pack("<I", len(ALIASES)),
        LEAF_VA + 0x54 - rw_delta,
    ))
    for va_a, va_b, exp_a, exp_b, _ in label_slots:
        labels_d.append((va_a, 2, struct.pack("<I", exp_a), b"", va_a - rw_delta))
        if va_b:
            labels_d.append((va_b, 2, struct.pack("<I", exp_b), b"", va_b - rw_delta))

    block_rows = []
    for idx, alias in enumerate(ALIASES):
        rva = ROW_BASE_VA + idx * ROW_BYTES
        assert appfw.in_relro(rva, ROW_BYTES)
        row_buf = bytearray(appfw.at(rva, ROW_BYTES))
        assert struct.unpack_from("<ii", row_buf, 0) == (alias, alias)
        assert row_buf[0x1C : 0x1E] == b"\x01\x00"
        assert struct.unpack_from("<H", row_buf, 0x32)[0] == 0
        guards_d.append((rva, 0, bytes(row_buf[:8]), b"", rva - rw_delta))
        writes_d.append((rva + 0x1C, 1, b"\x01\x00", b"\x01\x01", rva + 0x1C - rw_delta))
        row_buf[0x1C : 0x1E] = b"\x01\x01"
        writes_d.append((rva + 0x32, 1, struct.pack("<H", 0), struct.pack("<H", 1), rva + 0x32 - rw_delta))
        row_buf[0x32 : 0x34] = struct.pack("<H", 1)
        ic_old = bytes(row_buf[0x48 : 0x50])
        ic_new = struct.pack("<II", 0xFFFFFFFF, 0xFFFFFFFF)
        if ic_old != ic_new:
            writes_d.append((rva + 0x48, 1, ic_old, ic_new, rva + 0x48 - rw_delta))
            row_buf[0x48 : 0x50] = ic_new
        idx_sid_old = bytes(row_buf[0x60 : 0x68])
        idx_sid_new = struct.pack("<II", idx, LEAF_SID)
        assert idx_sid_old != idx_sid_new
        writes_d.append((rva + 0x60, 1, idx_sid_old, idx_sid_new, rva + 0x60 - rw_delta))
        row_buf[0x60 : 0x68] = idx_sid_new
        block_rows.append(bytes(row_buf))

    writes_d.append((LEAF_VA + 0x3E, 1, struct.pack("<H", 0), struct.pack("<H", 1), LEAF_VA + 0x3E - rw_delta))
    pb_ds = guards_d + labels_d + writes_d
    assert len(pb_ds) <= 64, f"PB_N_DS overflow: {len(pb_ds)}"
    for va, k, ob, nb, foff in pb_ds:
        assert appfw.at(va, len(ob)) == ob and va - rw_delta == foff
        assert not (appfw.relocated & set(range(va, va + len(ob))))
        if k == 1:
            assert ob != nb

    pb_s0 = [(0x00000000, 0, appfw.buf[:16], b""), (APPFW_DLSYM, 0, appfw.at(APPFW_DLSYM, 16), b"")]
    ptr_specs = [
        (LEAF_VA + 0x58, "rows"),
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
        ptrs.append((va, va - rw_delta, appfw.relative[va], role))

    spans = sorted([(e[0], len(e[2])) for e in pb_ds] + [(p[0], 8) for p in ptrs])
    for (a, la), (b, _) in zip(spans, spans[1:]):
        assert a + la <= b, f"Self overlap: 0x{a:x}+{la} vs 0x{b:x}"
    return pb_s0, pb_ds, ptrs, block_rows


def audit_obj_zero_abs_relocs(obj_path: Path):
    ob = obj_path.read_bytes()
    e_shoff, = struct.unpack_from("<Q", ob, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", ob, 0x3A)
    shstr_off, = struct.unpack_from("<Q", ob, e_shoff + e_shstr * e_shent + 24)
    bad, total = [], 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, _, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", ob, sh)
        sec_nm = ob[shstr_off + sh_name : ob.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if sec_nm.startswith(".data.rel.ro"):
            assert sh_sz == 0
        if sh_type not in (4, 9):
            continue
        step = sh_entsz or (24 if sh_type == 4 else 16)
        for off in range(sh_off, sh_off + sh_sz, step):
            r_off, r_info = struct.unpack_from("<QQ", ob, off)
            rtype = r_info & 0xFFFFFFFF
            total += 1
            if rtype in FORBIDDEN_OBJ_RELOC_TYPES:
                bad.append((sec_nm, hex(r_off), FORBIDDEN_OBJ_RELOC_TYPES[rtype]))
    assert not bad, f"FORBIDDEN PIC relocs: {bad[:12]}"
    print(f"  [ELF64 RELOC] {obj_path.name}: 0 ABS64/RELATIVE / 0 .data.rel.ro* across {total} relocs!")


def audit_isa(code: bytes, base_va: int, label: str, forbid_adrp: bool):
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(code, base_va))
    assert len(insns) * 4 == len(code), f"{label}: undecoded words ({len(insns)*4} != {len(code)})"
    reg_val = {}
    for ins in insns:
        mn = ins.mnemonic.lower()
        if forbid_adrp and mn == "adrp":
            raise AssertionError(f"{label}: forbidden ADRP @ 0x{ins.address:x}")
        if mn.startswith(LSE_PREFIXES):
            raise AssertionError(f"{label}: forbidden ARMv8.1 LSE {mn} @ 0x{ins.address:x}")
        if mn.startswith(FP_ARITH_PREFIXES) or FP_SIMD_REG_RE.search(ins.op_str.lower()):
            raise AssertionError(f"{label}: forbidden FP/SIMD {mn} {ins.op_str} @ 0x{ins.address:x}")
        if mn in ("mov", "movz", "movk"):
            m = re.match(r"^([wx]\d+),\s*#(0x[0-9a-fA-F]+|\d+)(?:,\s*lsl\s*#(0x[0-9a-fA-F]+|\d+))?$", ins.op_str)
            if m:
                reg = "x" + m.group(1)[1:]
                imm = int(m.group(2), 0)
                sh = int(m.group(3), 0) if m.group(3) else 0
                val = ((reg_val.get(reg, 0) & ~(0xFFFF << sh)) | ((imm & 0xFFFF) << sh)) if mn == "movk" else ((imm & 0xFFFF) << sh)
                reg_val[reg] = val
                assert (val & 0xFFFF0000) != 0x02CF0000
                assert val not in NVRAM_BLACKLIST
    assert b"Backup_write" not in code and b"LICENSE_TYPE" not in code


def audit_pb_block_zero_internal_str_ptrs(code_bytes: bytes, label: str):
    hits, n = [], len(code_bytes)
    for off in range(0x40, n - 7, 8):
        q, = struct.unpack_from("<Q", code_bytes, off)
        if 0x40 <= q < n:
            end = code_bytes.find(b"\x00", q, min(n, q + 256))
            if end != -1 and (end - q) >= 3 and all(0x20 <= b <= 0x7E for b in code_bytes[q:end]):
                hits.append((hex(off), hex(q), code_bytes[q:end].decode("ascii")))
    assert not hits, f"{label} Section 1B internal ASCII ptrs: {hits[:8]}"


def compile_pic_block(pool_h: Path, block_rows: list[bytes]):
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
        KEEP(*(.text.6worker))
        . = ALIGN(0x40);
        KEEP(*(.text.7putback))
        *(.text*)
        . = ALIGN(8);
        __rodata_start = .;
        *(.rodata*)
    }
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
""", encoding="ascii")
        obj_p, elf_p, bin_p = td / "blk.o", td / "blk.elf", td / "blk.bin"
        run([PY, "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon",
             "-mgeneral-regs-only", "-mno-implicit-float", "-std=gnu11", "-Oz",
             "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
             "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-mno-outline-atomics",
             "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
             "-fPIC", "-fvisibility=hidden", "-mcmodel=tiny", "-ffixed-x18",
             "-Wall", "-Wextra", "-Werror", "-I", str(pool_h.parent), "-I", str(COMMON_DIR),
             "-c", str(COMMON_DIR / "anamorphic_ibis_block.c"), "-o", str(obj_p)])
        audit_obj_zero_abs_relocs(obj_p)
        run([PY, "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", str(obj_p), "-o", str(elf_p)])
        run([PY, "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_p), str(bin_p)])

        eb = elf_p.read_bytes()
        e_shoff, = struct.unpack_from("<Q", eb, 40)
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 58)
        shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
        want = {
            "anib_avail", "anib_get", "anib_set", "anib_commit",
            "anib_cond", "anib_worker_main", "anib_putback", "__rodata_start",
        }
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
        assert want <= set(syms) and syms["anib_avail"] == 0x40
        code = bin_p.read_bytes()
        ro_s = syms["__rodata_start"]
        audit_isa(code[0x40:ro_s], 0x40, f"{DESIGN} PIC .text", forbid_adrp=True)

        md_g = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
        g0 = syms["anib_get"]
        g1 = min(v for v in syms.values() if v > g0)
        g_insns = list(md_g.disasm(code[g0:g1], g0))
        bad_g = [f"{i.mnemonic} {i.op_str}" for i in g_insns if i.mnemonic in ("svc", "bl", "blr")]
        assert not bad_g, f"anib_get() must be 100% lock-free, saw {bad_g}"
        assert any(i.mnemonic == "ldr" and "#0x10" in i.op_str for i in g_insns[:10])

        img = bytearray(code)
        img += b"\x00" * ((-len(img)) % 16)
        rows_off = len(img)
        for rb in block_rows:
            img += rb
        img += b"\x00" * ((-len(img)) % 16)
        struct.pack_into(
            "<8I", img, 0x18,
            syms["anib_avail"], syms["anib_get"], syms["anib_set"], syms["anib_commit"],
            syms["anib_cond"], len(ALIASES), syms["anib_worker_main"], syms["anib_putback"],
        )
        audit_pb_block_zero_internal_str_ptrs(bytes(img), DESIGN)
        print(f"  [CAPSTONE PIC] 0 ADRP, 0 LSE, 0 FP/SIMD insns & regs, 0 NVRAM, Section 1B 0 ptrs, lock-free anib_get(), "
              f"code=0x40..0x{ro_s:x}, rows_off=0x{rows_off:x}, total={len(img)} B")
        return bytes(img), len(code), rows_off, syms


def audit_built_so(so_path: Path, level: int, embedded_block: bytes):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520 and raw[:4] == b"\x7fELF"
    assert b"libJit.so\x00" in raw and DESIGN.encode("ascii") in raw and embedded_block in raw
    e_shoff, = struct.unpack_from("<Q", raw, 40)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", raw, 58)
    shstr_off, = struct.unpack_from("<Q", raw, e_shoff + e_shstr * e_shent + 24)
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, sh_addr, sh_off, sh_sz, _, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", raw, sh)
        nm = raw[shstr_off + sh_name : raw.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if sh_type == 6:
            for off in range(sh_off, sh_off + sh_sz, sh_entsz or 16):
                d_tag, _ = struct.unpack_from("<qQ", raw, off)
                assert d_tag != 1
        if nm == ".text":
            md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
            insns = list(md.disasm(raw[sh_off : sh_off + sh_sz], sh_addr))
            for idx_i, ins in enumerate(insns):
                mn = ins.mnemonic.lower()
                assert not mn.startswith(LSE_PREFIXES)
                assert not mn.startswith(FP_ARITH_PREFIXES) and not FP_SIMD_REG_RE.search(ins.op_str.lower())
                if level == 36 and mn == "svc":
                    for prev in insns[max(0, idx_i - 6) : idx_i]:
                        if prev.mnemonic == "mov" and re.match(r"^[wx]8,\s*#(0x44|68)$", prev.op_str):
                            raise AssertionError(f"L36 forbidden pwrite64 @ 0x{ins.address:x}")


def audit_peer_collisions(pb_ds, pb_ptr):
    ours_write, ours_guard = {}, {}
    for va, k, ob, _, _ in pb_ds:
        dst = ours_guard if k == 0 else ours_write
        for b in range(va, va + len(ob)):
            dst[b] = f"pb_ds(k={k}) 0x{va:x}+{len(ob)}"
    for va, _, _, _ in pb_ptr:
        for b in range(va, va + 8):
            ours_write[b] = f"pb_ptr 0x{va:x}"
    seen, scanned, collisions = set(), 0, []
    test_ct6 = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    scan_dirs = (_paths.HELPER_PP_DIR, _paths.HELPER_DIR, test_ct6 / "helper", test_ct6 / "helper_pp", REPO_ROOT / ".build_work")
    for d in scan_dirs:
        if not d.exists():
            continue
        for hp in sorted(d.rglob("expected_*.h")):
            if hp.name == f"expected_pb_{DESIGN}.h" or hp.name in seen:
                continue
            seen.add(hp.name)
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
                    for b in range(va, va + ln):
                        if b in ours_write:
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_write[b])); break
                        if kd != 0 and b in ours_guard:
                            collisions.append((hp.name, f"{arr} 0x{va:x}+{ln}", ours_guard[b])); break
            pm = re.search(r"\bpb_ptr\[[A-Z_0-9]*\]\s*=\s*\{{(.*?)\}};", txt, re.S)
            if pm:
                for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,", pm.group(1)):
                    va = int(m.group(1), 16)
                    for b in range(va, va + 8):
                        if b in ours_write or b in ours_guard:
                            collisions.append((hp.name, f"pb_ptr 0x{va:x}", ours_write.get(b, ours_guard.get(b)))); break
    assert not collisions, f"AP COLLISIONS: {collisions}"
    print(f"  [AP COLLISION] 0 collisions across {scanned} existing appFw.so headers!")


def _to_wsl(p: Path) -> str:
    s = str(p.resolve())
    return "/mnt/" + s[0].lower() + "/" + s[3:].replace("\\", "/")


def run_c_unit_tests(skip_qemu: bool):
    test_c = REPO_ROOT / "tools" / "tests" / "test_anamorphic_ibis_v1.c"
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        exe_host = td / "test_anibis_host.exe"
        run([PY, "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
             f"-I{COMMON_DIR}", str(test_c), "-o", str(exe_host)])
        out_h = run([exe_host], cwd=td).strip()
        assert "0 failed" in out_h, f"Host test failed:\n{out_h}"
        print(f"  [HOST C TEST] {out_h}")

        if not skip_qemu:
            wsl_test_c = _to_wsl(test_c)
            wsl_inc    = _to_wsl(COMMON_DIR)
            wsl_gcc_bin = "/tmp/w41_test_anamorphic_ibis_gcc"
            out_g = run(["wsl", "-d", "Ubuntu", "--", "bash", "-ec",
                         f"trap 'rm -f {wsl_gcc_bin}' EXIT; "
                         f"gcc -O2 -Wall -Wextra -Werror -DHOST_TEST=1 -std=gnu11 -I'{wsl_inc}' '{wsl_test_c}' -o {wsl_gcc_bin}; "
                         f"{wsl_gcc_bin}"]).strip()
            assert "0 failed" in out_g, f"Ubuntu GCC test failed:\n{out_g}"
            print(f"  [UBUNTU GCC TEST] {out_g}")

            a64_bin = STAGE_ROOT / "_tmp_test_anibis_a64"
            try:
                run([PY, "-B", "-m", "ziglang", "cc",
                     "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
                     "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
                     f"-I{COMMON_DIR}", str(test_c), "-o", str(a64_bin)])
                wsl_qemu = _to_wsl(MOD_ROOT / "qemu-bench" / "wsl-tools" / "qemu-aarch64-static")
                wsl_bin  = _to_wsl(a64_bin)
                out_q = run(["wsl", "-d", "Ubuntu", "--", wsl_qemu, "-cpu", "cortex-a53", wsl_bin]).strip()
                assert "TARGET=AArch64" in out_q and "0 failed" in out_q, f"QEMU AArch64 test failed:\n{out_q}"
                print(f"  [QEMU AArch64 TEST] {out_q}")
            finally:
                a64_bin.unlink(missing_ok=True)


def run_c2_selftests(pins: dict):
    c2_dir = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check"
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for lv, info in sorted(pins.items()):
        mod.PINS[(lv, DESIGN)] = info["sha256"]
    mod.install()
    for lv, info in sorted(pins.items()):
        mod.R.LIB_SHA256 = info["sha256"]
        done = mod.R.selftest(Path(info["path"]).read_bytes())
        assert len(done) == 36, f"Selftest {DESIGN} L{lv}: {len(done)} != 36"
        print(f"  [SELFTEST] Level {lv} {DESIGN}: {len(done)}/36 PASS!")


def run_layer1_coexistence_smoke(pins: dict):
    l1_dir = REPO_ROOT / "tools" / "qemu_smoke"
    if str(l1_dir) not in sys.path:
        sys.path.insert(0, str(l1_dir))
    import layer1_qemu_harness as l1

    c2_kit = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
    c2_pp  = _paths.HELPER_PP_DIR

    def find_so(lv: int, des: str) -> Path:
        for d in (STAGE_C2, c2_kit, c2_pp):
            cand = d / f"libJit_c2_level{lv}_{des}.so"
            if cand.is_file():
                return cand
        raise FileNotFoundError(f"Cannot find libJit_c2_level{lv}_{des}.so")

    peers = ["mlut_ram_c2_v1", "session_snap_c2_v1", "raw_stack_c2_v1"]
    apply_steps   = [{"level": 37, "design": p, "so_path": find_so(37, p)} for p in peers]
    apply_steps.append({"level": 37, "design": DESIGN, "so_path": find_so(37, DESIGN)})
    check36_steps = [{"level": 36, "design": DESIGN, "so_path": find_so(36, DESIGN)}]
    putback_steps = [{"level": 38, "design": DESIGN, "so_path": find_so(38, DESIGN)}] + [
        {"level": 38, "design": p, "so_path": find_so(38, p)} for p in reversed(peers)
    ]

    rep = l1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=check36_steps,
        putback_steps=putback_steps,
        extra_header_dirs=(STAGE_PP,),
        test_reapply=True,
        run_menu_walker=True,
    )
    mw = rep.get("menu_walker", {})
    leaks = rep.get("live_leaf_row_leaks", {})
    assert rep.get("all_ok") is True, f"Layer-1 QEMU smoke FAILED:\n{json.dumps(rep, indent=2)[:2500]}"
    assert mw.get("ok") is True, f"Menu walker FAILED: {mw.get('errors')}"
    assert leaks.get("leaks_count", -1) == 0, f"Live leaf leaks: {leaks}"
    cb_hits = [c for c in rep.get("pb_callbacks", []) if int(str(c.get("didx", "0")), 16) == LEAF_MID]
    assert len(cb_hits) == 1
    cb0 = cb_hits[0]
    assert cb0.get("transitions_ok") == len(ALIASES) and cb0.get("row_runtime_labels") == len(ALIASES), f"Bad cb: {cb0}"
    print(f"  [LAYER-1 QEMU] PASS (all_ok=True, menu_walker ok, live_leaf_leaks=0/{leaks.get('live_leaves_checked', 0)}, "
          f"didx=0x{LEAF_MID:04x} transitions={cb0['transitions_ok']}/{len(ALIASES)} labels={cb0['row_runtime_labels']}/{len(ALIASES)}, clean L38 putback!)")
    return rep


def deploy_to_kits(hdr_path: Path, pins: dict, des_json_path: Path):
    kits = [
        MOD_ROOT / "a7cii-open-gate-test",
        MOD_ROOT / "a7cii-open-gate-kit-v1",
    ]
    deployed = 0
    for kit in kits:
        if not kit.is_dir():
            continue
        ct6 = kit / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
        for hsub in ("helper_pp", "helper"):
            dst_h = ct6 / hsub / hdr_path.name
            if dst_h.parent.is_dir():
                dst_h.write_bytes(hdr_path.read_bytes())
                assert dst_h.read_bytes() == hdr_path.read_bytes()
        for lv, info in sorted(pins.items()):
            src_so = Path(info["path"])
            dst_so = ct6 / "helper_c2" / src_so.name
            dst_so.parent.mkdir(parents=True, exist_ok=True)
            dst_so.write_bytes(src_so.read_bytes())
            assert hashlib.sha256(dst_so.read_bytes()).hexdigest() == info["sha256"]
        dst_des = kit / "windows" / "tools" / "modding" / "designs" / des_json_path.name
        dst_des.parent.mkdir(parents=True, exist_ok=True)
        dst_des.write_bytes(des_json_path.read_bytes())
        assert dst_des.read_bytes() == des_json_path.read_bytes()
        deployed += 1
    assert deployed == 2, f"Expected 2 sibling kits for dual-kit deploy, got {deployed}"
    print(f"  [DUAL-KIT DEPLOY] Mirrored {DESIGN} header (helper_pp+helper), L36/37/38 .so, and design JSON identically to {deployed} kits!")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--skip-qemu", action="store_true")
    ap.add_argument("--deploy", action="store_true", help="Mirror rebuilt header, L36/37/38 .so, and design JSON identically to both sibling kits")
    args = ap.parse_args()

    print(f"=== Building {DESIGN} (Wave 39 Deliverable 2: True Anamorphic IBIS Directional Scaling) ===")
    verify_source_invariants()
    verify_ver201_cpapp_and_thumb2()
    appfw  = Elf64Img(APPFW_P, EXP_SHA_APPFW)
    libobj = Elf64Img(LIBOBJ_P, EXP_SHA_LIBOBJ)
    libsen = Elf64Img(LIBSEN_P)

    audit_dead_donor_leaf(appfw)
    label_slots = build_label_slots(appfw)
    pb_s0, pb_ds, pb_ptr, block_rows = build_sites(appfw, label_slots)
    audit_peer_collisions(pb_ds, pb_ptr)

    for d in (STAGE_PP, STAGE_C2, STAGE_DES):
        d.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=STAGE_ROOT, prefix="_pool_") as td_s:
        pool_h = Path(td_s) / "anamorphic_ibis_pool.h"
        build_pool_header(pool_h, appfw, libobj, libsen, label_slots)
        blk_img, blk_raw_len, rows_off, syms = compile_pic_block(pool_h, block_rows)

    role_off = {
        "rows": rows_off,
        "avail": syms["anib_avail"], "get": syms["anib_get"],
        "set": syms["anib_set"], "commit": syms["anib_commit"],
        "cond": syms["anib_cond"],
    }
    hdr_lines = [
        f"/* Generated by tools/builders/build_anamorphic_ibis_v1.py: {DESIGN}. Volatile RAM-only. */",
        f'#define PB_DESIGN "{DESIGN}"',
        '#define PB_LIB "appFw.so"',
        "#define PB_MAX 64",
        f"#define PB_N_S0 {len(pb_s0)}",
        f"#define PB_N_DS {len(pb_ds)}",
        f"#define PB_N_PTR {len(pb_ptr)}",
        f"#define PB_N_TREE {len(ALIASES)}",
        f"#define PB_BLOCK_BYTES {len(blk_img)}UL",
        "static const struct pb_site pb_s0[PB_N_S0] = {",
    ]
    for off, k, ob, nb in pb_s0:
        hdr_lines.append(f"    {{ 0x{off:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    hdr_lines += ["};", "static const struct pb_site pb_ds[PB_N_DS] = {"]
    for va, k, ob, nb, _ in pb_ds:
        hdr_lines.append(f"    {{ 0x{va:x}, {len(ob)}, {k}, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
    hdr_lines += [
        "};",
        f"static const volatile u32 pb_ds_foff[{len(pb_ds)}] = {{ {', '.join(f'0x{e[4]:x}' for e in pb_ds)} }};",
        "static const struct pb_ptr pb_ptr[PB_N_PTR] = {",
    ]
    for va, foff, old_t, role in pb_ptr:
        hdr_lines.append(f"    {{ 0x{va:x}, 0x{foff:x}, 0x{old_t:x}, 0x{role_off[role]:x} }},")
    hdr_lines += [
        "};",
        f"static const volatile struct pb_treev pb_trees[{len(ALIASES)}] = {{",
    ]
    for al in ALIASES:
        hdr_lines.append(f"    {{ 0x7602f70, {al}, {LEAF_RBTREE_OLD}, {LEAF_GRP} }},")
    hdr_lines += [
        "};",
        f"static const u8 pb_block[{len(blk_img)}] = {{",
    ]
    for i in range(0, len(blk_img), 16):
        hdr_lines.append("    " + hx(blk_img[i : i + 16]) + ",")
    hdr_lines.append("};")

    hdr_path = STAGE_PP / f"expected_pb_{DESIGN}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="ascii", newline="\n")

    loader_c = _paths.find_file("reclaim_pb_loader.c")
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-mno-implicit-float",
        "-fno-vectorize", "-fno-slp-vectorize", "-mno-outline-atomics",
        "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    pins = {}
    for lv in (36, 37, 38):
        out_so = STAGE_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        extra = [f"-DPB_DATA_WORDS={DATA_WORDS}"] if lv == 36 else []
        run(cc_so + [f"-DLEVEL={lv}", f'-DPB_H="{hdr_path.resolve().as_posix()}"'] + extra +
            [str(loader_c), "-o", str(out_so)])
        audit_built_so(out_so, lv, blk_img)
        raw = out_so.read_bytes()
        sha = hashlib.sha256(raw).hexdigest()
        print(f"  [L{lv} SO] {out_so.name}: {len(raw):5d} B (free {65520 - len(raw):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw), "path": str(out_so)}

    skip_qemu = args.skip_qemu or _paths.skip_qemu()
    run_c_unit_tests(skip_qemu=skip_qemu)
    run_c2_selftests(pins)
    l1_rep = None
    if not skip_qemu:
        l1_rep = run_layer1_coexistence_smoke(pins)

    des_doc = {
        "design": DESIGN, "build": "a7c2_201", "camera": "ILCE-7CM2 (a7C II, Ver. 2.01)",
        "title": "Wave 39 Deliverable 2: True 2-Axis Anamorphic IBIS Directional Scaling + 90-deg Vertiscope Auto-Sync",
        "donor_leaf": {
            "didx": hex(LEAF_MID), "va": hex(LEAF_VA), "grp": LEAF_GRP, "sid": hex(LEAF_SID),
            "stock_nrows": STOCK_NROWS, "active_nrows": len(ALIASES),
            "row_owner_didx": hex(ROW_OWNER_MID), "rows_va": hex(ROW_BASE_VA),
            "aliases": ALIASES, "rbtree_move": f"{LEAF_RBTREE_OLD} -> {LEAF_GRP}",
        },
        "cp_silicon": {
            "cpapp_sha256": EXP_SHA_CPAPP,
            "hook_site_va": hex(CP_SITE_VA),
            "hook_cave_va": hex(CP_HOOK_CAVE_VA),
            "hook_cave_bytes": len(CP_THUMB_HOOK_52B),
            "mailbox_va": hex(CP_MAILBOX_VA),
            "stock_gyro_sens": "0x1b35 (6965)",
            "callers_verified": [hex(c) for c in CP_CALLERS_00AB7AFA],
        },
        "labels": LABELS_TXT,
        "pic_block_bytes": len(blk_img),
        "pic_code_bytes": blk_raw_len,
        "symbols": {k: hex(v) for k, v in sorted(syms.items())},
        "levels": pins,
        "layer1_qemu_ok": bool(l1_rep and l1_rep.get("all_ok")),
    }
    des_json_p = STAGE_DES / f"{DESIGN}.json"
    des_json_p.write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8", newline="\n")
    (STAGE_ROOT / "build_anamorphic_ibis_v1_report.json").write_text(json.dumps(des_doc, indent=2) + "\n", encoding="utf-8", newline="\n")
    if args.deploy:
        deploy_to_kits(hdr_path, pins, des_json_p)
    print("\n=== SHA-256 PINS (anamorphic_ibis_c2_v1) ===")
    for lv in (36, 37, 38):
        b_sz = pins[lv]["bytes"]
        print(f'    ({lv}, "{DESIGN}"): "{pins[lv]["sha256"]}",  # {b_sz:,} B (free {65520 - b_sz:,} B)')
    print(f"\n=== PASS: {DESIGN} built, tested, audited & staged under {STAGE_ROOT} ===")


if __name__ == "__main__":
    main()
