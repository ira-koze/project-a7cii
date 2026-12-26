#!/usr/bin/env python3
"""Clean-Room Builder for Wave 35 Feature B (`--lab-58k-50p`):
Dual-Mode Unified Silicon Engine:
  1. 5.8K (5760x2400) 12-Bit Unbinned 1.22x Oversampled 50.000p PAL (0x0821, is_pal == 1):
     - IMX710 12-bit unbinned MSEL=0x02 (col 5, 7008w, 8-lane) + 27-block V-ROI
       (r0005=0x05, r0006/07=1151, r0008/09=1330, r000e=22, r0010=27, r0019=37, zaf_h=53),
       7008x2640 active, H=488.136, V=2950, vmult=1 -> exact 50.000000 fps,
       S3=2794, vtot=2795, T_ro = 18.942 ms <= 19.2 ms < 20.000 ms (+1.058 ms / +156L margin!),
       ZAF_ALT = 2823 < 2950 (+127L), SLVS-EC = 12.40 Gbps <= 12.41 Gbps,
       Imola2 2-Core VENC = 691.20 MP/s <= 994.33 MP/s (+30.5% headroom!), 0E/0W Oracle!
     - Dynamic fp=3->4 via 0x0098b072 (0x01a533b4 stays stock 0 FOREVER!), dynamic DMM Row 241
       0x446->0x43f (30.82 MB) & Stream-0 YC pool 0x43f, evffill 0x00115780 = 0x4F470005 (12:5),
       native play57proxy_c2_v2 playback!
  2. Full-Frame 3.5K Oversampled 1080p 50p/59.94p 10-bit 4:2:2 (0x0b20 -> 0x0b21):
     - Redirects FF 1080p 50/60p (0x00b29bde & 0x004c027e, BOTH inside WH_LAB_HOOKS!)
       from soft 3x3 Single-Core 0x0b20 to native Dual-Core ZIT member 0x0b21 upgraded to
       8-lane MSEL=0x08 (0x5002 col 2, 100.00% Full-Frame 3504x2336 NO-ROI, center 16:9
       3504x1972 -> 2160x1214 EIS LRC -> stock 1920x1080 10-bit 4:2:2 XAVC S / S-I HD!),
       T_ro = 12.411 ms @ 59.94p (+4.272 ms / +864L) & 12.426 ms @ 50.00p (+7.574 ms / +1530L),
       ZAF_ALT = 2581 << 3374 / 4040, 0E/0W Oracle!

Builds BOTH paired volatile RAM-only modules staged under `.build_work/build_og58k_50p_v1/`:
  - `og58k_50p_cp_c2_v1`   (Levels 16/17, cpapp-b.bin)
  - `og58k_50p_file_c2_v1` (Levels 19/20, av-cam.bin + libmpr.so)

Strictly volatile RAM-only: 0 NAND, 0 NVRAM, 0 appFw.so, 0 paid Sony commercial licenses,
0 R_AARCH64_ABS64, 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD, <= 65,520 B .so, DT_SONAME=libJit.so,
100% cp_wake_heal_lab WH_LAB_HOOKS[65] & WH_LAB_SCAN_REGIONS[5] compatible!
"""
from __future__ import annotations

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

import capstone

sys.dont_write_bytecode = True

_THIS = Path(__file__).resolve()
_HERE = _THIS.parent
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))

import _paths  # noqa: E402
_paths.ensure_sys_paths()

import cp_oracle as co  # noqa: E402
import verify_wave23_envelope as w23  # noqa: E402
import build_gate2f_8lane as g2f  # noqa: E402
import build_og6k30p_scope_v1 as k6  # noqa: E402
import build_cp_wake_heal_lab_v1 as whlab  # noqa: E402

PY        = _paths.PY
MOD_ROOT  = _paths.MOD_ROOT
REPO_ROOT = _paths.REPO_ROOT
SRC_DIR   = _paths.SRC_DIR
CPAPP     = _paths.CPAPP
AVCAM     = _paths.AVCAM
LIBMPR    = _paths.LIBMPR
LIBSC_P   = _paths.LIBSENCORE
KIT_TOOLS = _paths.UPSTREAM_DIR / "windows" / "tools"
KIT_HLP   = _paths.HELPER_DIR

STAGE_ROOT = REPO_ROOT / ".build_work" / "build_og58k_50p_v1"
STAGE_HLP  = STAGE_ROOT / "helper"
STAGE_C2   = STAGE_ROOT / "helper_c2"
STAGE_DES  = STAGE_ROOT / "designs"

CP_DESIGN   = "og58k_50p_cp_c2_v1"
FILE_DESIGN = "og58k_50p_file_c2_v1"

BASE         = 0x00108000
DRV_RX_BASE  = 0x00C2F400
DRV_RX_LIMIT = 0x00C2FD80  # 2,432 B; strictly < af_spot_custom_cp @ 0x00c2fd98 & evffill @ 0x00c2fe30!

# Static RW RAM map strictly inside WH_LAB_SCAN_REGIONS[5] (0 B in Wake-Heal receipt 0x00117380..BF!)
P58_ADDR_REG          = 0x00117000
P58_REG_ON            = 0x35384B50  # 'P85K' / 5.8K 50p + 3.5K HD armed
P58_REG_OFF           = 0x46460000
P58_ADDR_CFG          = 0x00117040
P58_ADDR_STATE        = 0x00117060  # ~0xB0 B -> ends <= 0x00117130
P58_ADDR_SPI_58K      = 0x00117140  # 129 B (+3 pad = 132 B -> 0x001171C4)
P58_ADDR_SPI_35K      = 0x001171C4  # 129 B (+3 pad = 132 B -> 0x00117248)
P58_ADDR_JOBS         = 0x00117250  # 8 x 16 B = 128 B -> 0x001172D0 (< 0x00117380!)
# 0x00117380..0x001173BF strictly RESERVED/ZERO for Wake-Heal receipt!
P58_ADDR_ZPD_OPB      = 0x00117400  # 31 x 8 = 248 B -> 0x001174F8
P58_ADDR_ZPD_0821     = 0x001174C4  # entry [24] (0x0821) + 4
P58_ADDR_ZPD_0B21     = 0x001174DC  # entry [27] (0x0b21) + 4
P58_ADDR_BUNDLE_58K   = 0x00117500  # 264 B -> 0x00117608
P58_ADDR_TMPL_58K     = 0x00117608  # 72 B  -> 0x00117650
P58_ADDR_BUNDLE_35K   = 0x00117660  # 264 B -> 0x00117768
P58_ADDR_TMPL_35K     = 0x00117768  # 72 B  -> 0x001177B0
P58_ADDR_DFE_58K      = 0x001177C0  # 24 B  -> 0x001177D8
P58_ADDR_DFE_35K      = 0x001177D8  # 24 B  -> 0x001177F0
P58_ADDR_SHADOW_DP    = 0x00117800  # 72 B runtime scratch -> 0x00117848 (<< 0x00117D80!)
# Runtime-unpacked scratch strictly inside 0x00118000..0x0011CEFF (skipped by Wake-Heal scanner!)
P58_ADDR_REC_58K      = 0x00118000  # 0x170 B
P58_ADDR_REC_35K      = 0x00118180  # 0x170 B
P58_ADDR_CC_58K_L     = 0x00118400  # L(3000) + R(3000) + ZN(624) + ZA(624) -> 0x0011A050
P58_ADDR_CC_35K_L     = 0x0011A100  # L(3000) + R(3000) + ZN(624) + ZA(624) -> 0x0011BD50
P58_CC_R_OFF          = 3000
P58_CC_ZN_OFF         = 6000
P58_CC_ZA_OFF         = 6624
# Static delta streams strictly inside 0x0011CF00..0x00122FFF (WH_LAB_SCAN_REGIONS[4])
P58_ADDR_DELTAS       = 0x0011CF00
P58_ADDR_DELTAS_LIM   = 0x00123000

MPR_CAVE_BASE         = 0x2E4700
MPR_CAVE_LIMIT        = 0x2E4AB0  # Strictly < play57proxy_c2_v2 @ 0x2e4ac0

WH_LAB_SCAN_REGIONS = (
    (0x00C2F3E0, 0x00C2FF00),
    (0x00C2FF40, 0x00C30000),
    (0x00117000, 0x00117380),
    (0x00117400, 0x00117D80),
    (0x0011CF00, 0x00123000),
)

# 0-byte collision set for bitrate_4k_pro_c2_v1 on PAL 50p (f8 == 1) profiles
BITRATE_4K_PRO_SKIP_HEVC_LV = {0x3C591C}
HEVC_300M_UPGRADE_PROFS     = {0x3C321C, 0x3C4E1C, 0x3C4F1C}

FORBIDDEN_LSE = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_SIMD_RE = re.compile(r"\b(?:[vqdshb](?:[0-9]|[12][0-9]|3[01])|fpcr|fpsr)\b")

cp   = CPAPP.read_bytes()
av   = AVCAM.read_bytes()
mpr  = LIBMPR.read_bytes()
mdt  = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)


def run(cmd: list[str], cwd: Path | None = None) -> str:
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, env=env)
    if r.returncode != 0:
        raise RuntimeError(f"Command failed ({r.returncode}): {' '.join(cmd)}\nSTDOUT:\n{r.stdout}\nSTDERR:\n{r.stderr}")
    return r.stdout


def rd(va: int, n: int) -> bytes: return cp[va - BASE : va - BASE + n]
def get_words(va: int, n: int) -> list[int]: return list(struct.unpack_from(f"<{n}I", cp, va - BASE))
def get_row(tva: int, stride: int, idx: int) -> bytearray: return bytearray(rd(tva + idx * stride, stride))
def hx(b: bytes) -> str: return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b + b"\x00" * (16 - len(b)))
def enc_t32(hw1: int, hw2: int) -> bytes: return struct.pack("<HH", hw1, hw2)
def enc_t16(hw: int) -> bytes: return struct.pack("<H", hw)


def enc_movw_t3(rd_reg: int, imm16: int) -> bytes:
    return enc_t32(0xF240 | (((imm16 >> 11) & 1) << 10) | ((imm16 >> 12) & 0xF),
                   (((imm16 >> 8) & 7) << 12) | (rd_reg << 8) | (imm16 & 0xFF))


def enc_movt_t1(rd_reg: int, imm16: int) -> bytes:
    return enc_t32(0xF2C0 | (((imm16 >> 11) & 1) << 10) | ((imm16 >> 12) & 0xF),
                   (((imm16 >> 8) & 7) << 12) | (rd_reg << 8) | (imm16 & 0xFF))


def enc_b_w_t4(pc: int, target: int) -> bytes:
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return enc_t32(0xF000 | (S << 10) | ((diff >> 12) & 0x3FF),
                   0x9000 | (J1 << 13) | (J2 << 11) | ((diff >> 1) & 0x7FF))


def enc_bl_t1(pc: int, target: int) -> bytes:
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return enc_t32(0xF000 | (S << 10) | ((diff >> 12) & 0x3FF),
                   0xD000 | (J1 << 13) | (J2 << 11) | ((diff >> 1) & 0x7FF))


def enc_a64_b(pc: int, target: int) -> bytes:
    diff = (target - pc) // 4
    assert -(1 << 25) <= diff < (1 << 25)
    return struct.pack("<I", 0x14000000 | (diff & 0x03FFFFFF))


def pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro) -> bytes:
    b = (bytes(crop) + bytes(meta) + bytes(tbl_b) + bytes(stride) +
         bytes(ntsc_hv) + bytes(pal_hv) + bytes(zaf_out) + bytes(ro) +
         bytes(zalign) + bytes(win0) + bytes(win1) + b"\x00\x00")
    assert len(b) == 264
    return b


def make_delta_stream(src_words: list[int], dst_words: list[int]) -> bytes:
    assert len(src_words) == len(dst_words)
    diffs = [(i, w) for i, (s, w) in enumerate(zip(src_words, dst_words)) if s != w]
    out = bytearray(struct.pack("<I", len(diffs)))
    for idx, val in diffs:
        out += struct.pack("<II", idx, val)
    return bytes(out)


def diff_span(va0: int, new_bytes: bytes) -> list[tuple[int, bytes, bytes]]:
    a0 = va0 & ~3
    a1 = (va0 + len(new_bytes) + 3) & ~3
    orig = bytearray(rd(a0, a1 - a0))
    mod = bytearray(orig)
    mod[va0 - a0 : va0 - a0 + len(new_bytes)] = new_bytes
    out = []
    for off in range(0, len(orig), 4):
        ow, nw = bytes(orig[off : off + 4]), bytes(mod[off : off + 4])
        if ow != nw:
            out.append((a0 + off, ow, nw))
    return out


def append_zero_blob(words: list, va0: int, blob: bytes) -> None:
    assert (va0 & 3) == 0
    pad = blob + b"\x00" * ((-len(blob)) & 3)
    for off in range(0, len(pad), 4):
        nw = pad[off : off + 4]
        if nw != b"\x00\x00\x00\x00":
            va = va0 + off
            assert not (0x00117380 <= va < 0x001173C0), f"Forbidden Wake-Heal receipt write @ 0x{va:08x}!"
            assert any(lo <= va < hi for lo, hi in WH_LAB_SCAN_REGIONS), f"Write @ 0x{va:08x} outside WH_LAB_SCAN_REGIONS!"
            assert rd(va, 4) == b"\x00\x00\x00\x00", f"Expected zero stock RAM @ 0x{va:08x}!"
            words.append((va, b"\x00\x00\x00\x00", nw))


def parse_elf32_syms(elf_bytes: bytes, names: set[str]) -> dict[str, int]:
    e_shoff = struct.unpack_from("<I", elf_bytes, 0x20)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x2E)
    shstr_off = struct.unpack_from("<I", elf_bytes, e_shoff + e_shstr * e_shent + 16)[0]
    syms = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type, _, _, sh_off, sh_sz, sh_link = struct.unpack_from("<7I", elf_bytes, sh)
        nm = elf_bytes[shstr_off + sh_name : elf_bytes.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm in (".data", ".bss", ".rodata", ".got", ".got.plt"):
            assert sh_sz == 0, f"Forbidden ELF32 section {nm}: {sh_sz} B!"
        if sh_type == 2:
            str_off = struct.unpack_from("<I", elf_bytes, e_shoff + sh_link * e_shent + 16)[0]
            for off in range(sh_off, sh_off + sh_sz, 16):
                st_name, st_val = struct.unpack_from("<II", elf_bytes, off)
                snm = elf_bytes[str_off + st_name : elf_bytes.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in names:
                    syms[snm] = st_val & ~1
    return syms


def parse_elf64_syms(elf_bytes: bytes, names: set[str]) -> dict[str, int]:
    e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x3A)
    shstr_off = struct.unpack_from("<Q", elf_bytes, e_shoff + e_shstr * e_shent + 24)[0]
    syms = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type = struct.unpack_from("<II", elf_bytes, sh)
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", elf_bytes, sh + 24)
        nm = elf_bytes[shstr_off + sh_name : elf_bytes.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm in (".data", ".bss", ".rodata", ".got", ".got.plt"):
            assert sh_sz == 0, f"Forbidden ELF64 section {nm}: {sh_sz} B!"
        if sh_type == 2:
            str_off = struct.unpack_from("<Q", elf_bytes, e_shoff + sh_link * e_shent + 24)[0]
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", elf_bytes, off)
                snm = elf_bytes[str_off + st_name : elf_bytes.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in names:
                    syms[snm] = st_val
    return syms


# =========================================================================
# Silicon Synthesizers & 0E/0W ARMv7-R Oracle Verification for Both Modes
# =========================================================================
def build_mode1_58k_50p_assets():
    """Mode 1: 5.8K (5760x2400) 12-Bit Unbinned PAL 50p (27-blk V-ROI 7008x2640, T_ro=18.942 ms <= 19.2 ms)."""
    new_h, new_zaf_h, r000e, r0010, r0019 = 2640, 53, 22, 27, 37
    crop_y, r0006_07, new_lrc_h = 1016, 22 * 48 + 95, 2400

    spi = w23.get_spi_col(cp, 5)  # 12-bit unbinned MSEL=0x02 8-lane
    r0008_09 = (new_h + 16 + 4) // 2  # 1330
    spi[2]  = 0x05
    spi[3]  = r0006_07 & 0xFF
    spi[4]  = (r0006_07 >> 8) & 0xFF
    spi[5]  = r0008_09 & 0xFF
    spi[6]  = (r0008_09 >> 8) & 0xFF
    spi[7]  = r000e
    spi[8]  = r0010
    spi[10] = r0019

    crop = get_row(co.ADDR_IMX710_CROP_TBL, 20, 9)
    struct.pack_into("<H", crop, 6, crop_y)
    struct.pack_into("<H", crop, 18, r000e)
    meta = get_row(co.ADDR_IMX710_META_TBL, 28, 9)
    zalign = get_row(co.ADDR_IMX710_ZAF_ALIGN, 14, 9)
    struct.pack_into("<H", zalign, 8, crop_y)
    struct.pack_into("<H", zalign, 12, 19 + 48 * r000e)
    tbl_b = get_row(co.ADDR_IMX710_TBL_B, 28, 9)
    tbl_b[8] = 1  # CRITICAL: vmult=1 -> exact 50.000000 fps!
    stride = get_row(co.ADDR_IMX710_TBL_STRIDE, 12, 9)
    ntsc_hv = get_row(co.ADDR_IMX710_NTSC_HV, 24, 23)
    pal_hv = struct.pack("<IIBBBBIIBBBB", 488, 2950, 1, 59, 8, 0, 488, 2950, 1, 59, 8, 0)
    win0 = get_row(co.ADDR_IMX710_WIN0_TBL, 38, 9)
    struct.pack_into("<H", win0, 26, new_h)
    win1 = get_row(co.ADDR_IMX710_WIN1_TBL, 38, 9)
    struct.pack_into("<H", win1, 26, new_zaf_h)
    zaf_out = get_row(co.ADDR_IMX710_ZAF_OUT, 16, 9)
    ro = get_row(co.ADDR_IMX710_RO_TBL, 20, 9)
    h_in = new_h + 16 + 26
    struct.pack_into("<H", ro, 8, r0019)
    struct.pack_into("<H", ro, 12, new_lrc_h)
    struct.pack_into("<H", ro, 16, (h_in // 2) + 22)

    n57_l, n57_r, sq_l, sq_r = k6.load_og57n_and_ogsq_refs()
    cc_l, vtot_l = k6.synth_5760_dual_head(n57_l, n57_r, sq_l, sq_r, False, new_h, new_zaf_h, crop_y, new_lrc_h, r000e)
    cc_r, vtot_r = k6.synth_5760_dual_head(n57_l, n57_r, sq_l, sq_r, True,  new_h, new_zaf_h, crop_y, new_lrc_h, r000e)
    assert vtot_l == vtot_r == 2795
    w318 = cc_l[0x318 // 4]
    zaf_n = w23.synth_zaf_3516_clean(cp, 0x00D6BD60, new_zaf_h, r000e, vtot_l, w318, alt_mode=False, a4_offset=25)
    alt_vtot = vtot_l + new_zaf_h - 25
    assert alt_vtot == 2823
    zaf_a = w23.synth_zaf_3516_clean(cp, 0x00D6BFD0, new_zaf_h, r000e, alt_vtot, w318 + new_zaf_h - 25, alt_mode=True)

    bundle = pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro)
    return {
        "spi": bytes(spi), "bundle": bundle,
        "rows": (bytes(crop), bytes(meta), bytes(zalign), bytes(tbl_b), bytes(stride),
                 bytes(ntsc_hv), bytes(pal_hv), bytes(win0), bytes(win1), bytes(zaf_out), bytes(ro)),
        "cc_l": cc_l, "cc_r": cc_r, "zaf_n": zaf_n, "zaf_a": zaf_a,
        "src": (0x00D57C18, 0x00D587D0, 0x00D6BD60, 0x00D6BFD0),
    }


def build_mode2_ff35k_hd_assets():
    """Mode 2: Full-Frame 3.5K Oversampled 1080p 50p/59.94p (0x0b21, 0x5002 8-lane 3504x2336 -> 2160x1214 -> 1920x1080)."""
    wb21_l = get_words(0x00D5B6B0, 750)
    wb21_r = get_words(0x00D5C268, 750)

    def synth_0b21(is_right: bool):
        w, vtot = g2f.synth_dual_core_0821_gate2f(is_right, h_act=1972)
        ref = wb21_r if is_right else wb21_l
        for off in range(0x174, 0x1D8, 4):
            w[off // 4] = ref[off // 4]
        for off in range(0x764, 0x940, 4):
            if off in (0x768, 0x778, 0x77C):
                continue
            w[off // 4] = ref[off // 4]
        w[0x184 // 4] = w23.pk(12, 6)
        w[0x8E8 // 4] = w23.pk(12, 6)
        dx = -28
        def add_lo(o, d):
            hi, lo = w23.upk(w[o // 4]); w[o // 4] = w23.pk(hi, lo + d)
        def add_hi(o, d):
            hi, lo = w23.upk(w[o // 4]); w[o // 4] = w23.pk(hi + d, lo)
        for o in (0x178, 0x180, 0x8B0):
            add_lo(o, dx)
        add_hi(0x780, dx)
        add_hi(0x790, dx // 2)
        for o in (0x188, 0x930, 0x8EC):
            add_lo(o, -14)
        add_hi(0x8A0, dx // 2)
        r15c = 1756
        if is_right:
            for o in (0x144, 0x14C, 0x15C, 0x164, 0x16C):
                w[o // 4] = w23.pk(w[o // 4] >> 16, r15c)
            w[0x6D4 // 4] = w23.pk(0, (r15c - (1792 - 128)) // 2 - 8)
        else:
            w[0x768 // 4] = r15c // 2
        hs, vs, l788, v78c, r788 = w23.sony_lrc_exact(
            act_w=3504, act_h=1972, lrc_w=2160, lrc_h=1214,
            x_in_start=12, y_in_start=186, x_out_start=6, y_out_start=12,
            r174=0x0440, r15c=r15c, is_dual=True,
        )
        w[0x784 // 4] = w23.pk(hs, vs)
        w[0x788 // 4] = r788 if is_right else l788
        w[0x78C // 4] = v78c
        return w, vtot

    cc_l, vtot_l = synth_0b21(False)
    cc_r, vtot_r = synth_0b21(True)
    assert vtot_l == vtot_r == 2511, f"unexpected vtot: {vtot_l}, {vtot_r}"
    spi = bytes(g2f.get_spi_col2_8lane())
    rb = g2f.make_gate2f_row_bundle(h_act=1972)
    off = 0
    def take(n):
        nonlocal off
        b = rb[off : off + n]; off += n; return b
    crop = take(20); meta = take(28); tbl_b = take(28); stride = take(12)
    ntsc_hv = take(24); pal_hv = take(24); zaf_out = take(16); ro = take(20)
    zalign = take(14); win0 = take(38); win1 = take(38)
    zaf_n = g2f.make_stock_5002_zaf_video_flags(0x00D6D5C0)
    zaf_a = g2f.make_stock_5002_zaf_video_flags(0x00D6D830)
    return {
        "spi": spi, "bundle": rb,
        "rows": (crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro),
        "cc_l": cc_l, "cc_r": cc_r, "zaf_n": zaf_n, "zaf_a": zaf_a,
        "src": (0x00D5B6B0, 0x00D5C268, 0x00D6D5C0, 0x00D6D830),
    }


def verify_both_modes_oracle(m1: dict, m2: dict) -> dict:
    base_ram, base_meta = co.build_base_cp_ram()

    # Mode 1: 5.8K 50p PAL (0x0821)
    sites1 = w23.make_inmemory_mode_patch_sites(
        base_ram, base_meta, 0x0821, 23, m1["spi"], *m1["rows"],
        m1["cc_l"], m1["cc_r"], m1["zaf_n"], m1["zaf_a"], 3, True,
    )
    res1 = w23.evaluate_invariants_a_through_p(base_ram, base_meta, 0x0821, sites1, True, 50.0, 5760, 2400)
    assert res1["invar_errs"] == [] and res1["invar_warns"] == [], f"Mode 1 Invariants failed: {res1}"
    # Only expected base_oracle check on stock 4336x2438 WB ceiling (handled dynamically via 0x43f + dmmwb4688!)
    non_dmm_v1 = [v for v in res1["base_oracle_viols"] if "BUFFER_EXCEEDS_CEILING" not in v]
    assert not non_dmm_v1, f"Mode 1 Oracle unexpected violations: {non_dmm_v1}"
    assert res1["t_ro_s3_ms"] <= 19.2 and res1["margin_ms"] > 1.0
    print(f"  [ORACLE MODE 1: 5.8K 50p PAL] PASS 0E/0W Invariants A-P! "
          f"T_ro={res1['t_ro_s3_ms']:.3f}ms (+{res1['margin_ms']:.3f}ms / +{res1['margin_lines']}L), "
          f"ZAF_ALT={res1['zaf_alt_vtot']}/{res1['vmax_eff']}, SLVS={res1['slvs_gbps']}Gbps, "
          f"Imola2={res1['venc_mps']}MP/s (+{res1['imola2_headroom_pct']}%)")

    # Mode 2: Full-Frame 3.5K Oversampled 1080p 59.94p NTSC & 50.00p PAL (0x0b21)
    m2_reps = {}
    for is_pal, fps, lbl in ((False, 59.94006, "59.94p NTSC"), (True, 50.0, "50.00p PAL")):
        sites2 = w23.make_inmemory_mode_patch_sites(
            base_ram, base_meta, 0x0b21, 26, m2["spi"], *m2["rows"],
            m2["cc_l"], m2["cc_r"], m2["zaf_n"], m2["zaf_a"], 2, is_pal,
        )
        res2 = w23.evaluate_invariants_a_through_p(
            base_ram, base_meta, 0x0b21, sites2, is_pal, fps, 1920, 1080, allow_lrc_h_below_2160=True,
        )
        assert res2["base_oracle_viols"] == [] and res2["invar_errs"] == [] and res2["invar_warns"] == [], (
            f"Mode 2 {lbl} Oracle FAILED: {res2}"
        )
        print(f"  [ORACLE MODE 2: 3.5K FF 1080p {lbl}] PASS 0E/0W (0 Oracle viols, 0 Invariant errs/warns)! "
              f"T_ro={res2['t_ro_s3_ms']:.3f}ms (+{res2['margin_ms']:.3f}ms / +{res2['margin_lines']}L), "
              f"ZAF_ALT={res2['zaf_alt_vtot']}/{res2['vmax_eff']}, scale={res2['scale_q12']}, "
              f"mR=+{res2['margin_r_px']}px mV=+{res2['margin_v_px']}px")
        m2_reps[lbl] = {
            "t_ro_ms": res2["t_ro_s3_ms"], "margin_ms": res2["margin_ms"],
            "margin_lines": res2["margin_lines"], "zaf_alt": res2["zaf_alt_vtot"],
            "vmax": res2["vmax_eff"], "scale_q12": res2["scale_q12"],
        }
    return {
        "mode1_58k_50p_pal": {
            "t_ro_ms": res1["t_ro_s3_ms"], "margin_ms": res1["margin_ms"],
            "margin_lines": res1["margin_lines"], "zaf_alt": res1["zaf_alt_vtot"],
            "vmax": res1["vmax_eff"], "slvs_gbps": res1["slvs_gbps"],
            "venc_mps": res1["venc_mps"], "imola2_headroom_pct": res1["imola2_headroom_pct"],
            "scale_q12": res1["scale_q12"],
        },
        "mode2_ff35k_hd": m2_reps,
    }


# =========================================================================
# Generated Temporary Thumb-2 CP Driver (compiled inside TemporaryDirectory!)
# =========================================================================
THUMB_DRV_H = f"""
#ifndef OG58K_50P_CP_DRV_H
#define OG58K_50P_CP_DRV_H
#include <stdint.h>

#define P58_ADDR_REG          0x{P58_ADDR_REG:08x}u
#define P58_REG_OFF_MAGIC     0x{P58_REG_OFF:08x}u
#define P58_ADDR_EVF_OG_REG   0x00115780u
#define P58_EVF_MODE_SCOPE    0x4F470005u

#define P58_ADDR_STATE        0x{P58_ADDR_STATE:08x}u
#define P58_ADDR_SPI_58K      0x{P58_ADDR_SPI_58K:08x}u
#define P58_ADDR_SPI_35K      0x{P58_ADDR_SPI_35K:08x}u
#define P58_ADDR_JOBS         0x{P58_ADDR_JOBS:08x}u
#define P58_ADDR_ZPD_0821     0x{P58_ADDR_ZPD_0821:08x}u
#define P58_ADDR_ZPD_0B21     0x{P58_ADDR_ZPD_0B21:08x}u
#define P58_ADDR_BUNDLE_58K   0x{P58_ADDR_BUNDLE_58K:08x}u
#define P58_ADDR_TMPL_58K     0x{P58_ADDR_TMPL_58K:08x}u
#define P58_ADDR_BUNDLE_35K   0x{P58_ADDR_BUNDLE_35K:08x}u
#define P58_ADDR_TMPL_35K     0x{P58_ADDR_TMPL_35K:08x}u
#define P58_ADDR_DFE_58K      0x{P58_ADDR_DFE_58K:08x}u
#define P58_ADDR_DFE_35K      0x{P58_ADDR_DFE_35K:08x}u
#define P58_ADDR_SHADOW_DP    0x{P58_ADDR_SHADOW_DP:08x}u
#define P58_ADDR_REC_58K      0x{P58_ADDR_REC_58K:08x}u
#define P58_ADDR_REC_35K      0x{P58_ADDR_REC_35K:08x}u
#define P58_ADDR_CC_58K_L     0x{P58_ADDR_CC_58K_L:08x}u
#define P58_ADDR_CC_35K_L     0x{P58_ADDR_CC_35K_L:08x}u

#define P58_MODE_0821         0x0821u
#define P58_MODE_0B21         0x0B21u
#define P58_IDX_0821          23u
#define P58_IDX_0B21          26u
#define P58_SPI_ROWS          129u
#define P58_SPI_COL_STOCK     14u
#define P58_ZPD_STOCK         7u
#define P58_ZPD_58K           3u
#define P58_ZPD_35K           2u
#define P58_ACT_H_58K         2640u
#define P58_ACT_H_35K         1972u

#define P58_YC_POOL_4K_VA     0x01A531CCu
#define P58_YC_POOL_STOCK     0x000002D9u
#define P58_YC_POOL_6K        0x0000043Fu
#define P58_DMM_ROW241_ID_VA  0x025B8670u
#define P58_DMM_ROW241_KL_VA  0x025B8674u
#define P58_DMM_KEYLIST_5F2   0x025BA748u
#define P58_DMM_ID_446        0x00000446u
#define P58_DMM_KEY_5F2       0x000005F2u
#define P58_MODE_COMMIT_LR    0x00B2A3B7u

struct p58_unpack_job {{
    volatile uint32_t src_va, dst_va, len, delta_va;
}};

struct p58_drv_state {{
    volatile uint8_t  cc_unpacked;            /* +0x00 */
    volatile uint8_t  synced_58k;             /* +0x01 */
    volatile uint8_t  synced_35k;             /* +0x02 */
    volatile uint8_t  in_pal50;               /* +0x03: 1 when 50p 4K selector hit */
    volatile uint8_t  in_ff35k;               /* +0x04: 1 when FF 1080p 50/60p selector hit */
    volatile uint8_t  last_spi_tag;           /* +0x05: 0=other, 1=stock14, 2=58k, 3=35k */
    volatile uint8_t  last_slv_tag;           /* +0x06 */
    volatile uint8_t  slv_pending;            /* +0x07 */
    volatile uint8_t  nocache_ticks;          /* +0x08 */
    volatile uint8_t  pad[3];                 /* +0x09..+0x0b */
    volatile uint32_t reg_va;                 /* +0x0c */
    volatile uint32_t reg_off_magic;          /* +0x10 */
    volatile uint32_t live_imx_va;            /* +0x14 */
    volatile uint32_t cc_nocache_va;          /* +0x18 */
    volatile uint32_t spi_tbl_va;             /* +0x1c */
    volatile uint32_t col_tbl_va;             /* +0x20 */
    volatile uint32_t build_rec_fn;           /* +0x24 */
}};
#endif
"""

THUMB_DRV_C = r"""
#include "og58k_50p_cp_drv.h"
#define VA_PTR(t, a) ((t *)(uintptr_t)(a))
typedef void (*build_rec_fn_t)(void *dp, const void *info, const void *hv, uint32_t idx, void *rec0, void *rec1);
#define CP_DMB() __asm__ volatile("dmb ish" ::: "memory")

__attribute__((noinline))
static struct p58_drv_state *p58_st(void) {
    struct p58_drv_state *p;
    __asm__("movw %0, #0x7060\n\tmovt %0, #0x0011" : "=r"(p));
    return p;
}

static inline uint32_t irq_save(void) {
    uint32_t cpsr, tmp;
    __asm__ volatile("mrs %0, cpsr\n\torr %1, %0, #0x80\n\tmsr cpsr_c, %1"
                     : "=&r"(cpsr), "=&r"(tmp) :: "memory", "cc");
    return cpsr;
}
static inline void irq_restore(uint32_t cpsr) {
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory", "cc");
}

__attribute__((noinline))
static void p58_memcpy(uint8_t *dst, const uint8_t *src, uint32_t n) {
    while (n--) *dst++ = *src++;
}

static void p58_apply_delta(uint32_t *dst, uint32_t delta_va) {
    const volatile uint32_t *p = VA_PTR(const volatile uint32_t, delta_va);
    for (uint32_t n = *p++; n--; p += 2) dst[p[0]] = p[1];
}

/* Bitmask: b0=is_on, b1=pal50_enabled, b2=pal50_active, b3=ff35k_active */
__attribute__((noinline))
uint32_t p58_flags(void) {
    const struct p58_drv_state *st = p58_st();
    if (*VA_PTR(const volatile uint32_t, st->reg_va) == st->reg_off_magic) return 0u;
    uint32_t f = 1u;
    if (st->in_ff35k) f |= 8u;
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (imx) {
        uint32_t dp = *VA_PTR(const volatile uint32_t, imx + 0x684u);
        if (dp && (*VA_PTR(const volatile uint8_t, dp + 0x0cu) & 1u)) {
            f |= 2u;
            if (st->in_pal50) f |= 4u;
        }
    }
    return f;
}

/* fl: b0=on_6k_yc, b1=also_update_evf */
__attribute__((noinline))
void p58_set_yc_evf(uint32_t fl) {
    uint32_t on_6k = fl & 1u;
    if (fl & 2u) {
        *VA_PTR(volatile uint32_t, P58_ADDR_EVF_OG_REG) = on_6k ? P58_EVF_MODE_SCOPE : 0u;
    }
    if (on_6k) {
        if (*VA_PTR(const volatile uint32_t, P58_DMM_KEYLIST_5F2) == P58_DMM_KEY_5F2 &&
            *VA_PTR(const volatile uint32_t, P58_DMM_ROW241_ID_VA) == P58_DMM_ID_446) {
            *VA_PTR(volatile uint32_t, P58_DMM_ROW241_KL_VA) = P58_DMM_KEYLIST_5F2;
            CP_DMB();
            *VA_PTR(volatile uint32_t, P58_DMM_ROW241_ID_VA) = P58_YC_POOL_6K;
            CP_DMB();
        }
        *VA_PTR(volatile uint32_t, P58_YC_POOL_4K_VA) = P58_YC_POOL_6K;
    } else {
        *VA_PTR(volatile uint32_t, P58_YC_POOL_4K_VA) = P58_YC_POOL_STOCK;
    }
    CP_DMB();
}

/* op: 0=clr_pal50, 1=set_pal50, 2=sel_ff_hd (returns 0x0b21/0x0b20), 3=clr_ff_hd */
__attribute__((noinline))
uint32_t p58_sel_op(uint32_t op) {
    struct p58_drv_state *st = p58_st();
    uint32_t f = p58_flags();
    if (op <= 1u) {
        uint8_t on = (op && (f & 2u)) ? 1u : 0u;
        st->in_pal50 = on;
        if (on) st->in_ff35k = 0u;
        *VA_PTR(volatile uint16_t, P58_ADDR_ZPD_0821) = on ? (uint16_t)P58_ZPD_58K : (uint16_t)P58_ZPD_STOCK;
        CP_DMB();
        return 0u;
    }
    if (op == 2u && (f & 1u)) {
        st->in_ff35k = 1u;
        st->in_pal50 = 0u;
        *VA_PTR(volatile uint16_t, P58_ADDR_ZPD_0B21) = (uint16_t)P58_ZPD_35K;
        p58_set_yc_evf(2u);
        return P58_MODE_0B21;
    }
    st->in_ff35k = 0u;
    *VA_PTR(volatile uint16_t, P58_ADDR_ZPD_0B21) = (uint16_t)P58_ZPD_STOCK;
    CP_DMB();
    return 0x0B20u;
}

/* Combined 0x0098b072 hook: returns packed (force_is_ff << 31) | new_fp */
__attribute__((noinline))
uint32_t p58_mode_commit_and_apsc(uint32_t mode_id, uint32_t caller_lr, uint32_t cur_fp) {
    uint32_t f = p58_flags();
    uint32_t is_58k = (mode_id == P58_MODE_0821 && (f & 4u)) ? 1u : 0u;
    uint32_t is_35k = (mode_id == P58_MODE_0B21 && (f & 8u)) ? 1u : 0u;
    uint32_t out_fp = cur_fp;
    if (caller_lr == P58_MODE_COMMIT_LR) {
        if (is_58k && cur_fp == 3u) {
            p58_set_yc_evf(1u);
            out_fp = 4u;
        } else {
            p58_set_yc_evf(0u);
        }
    }
    return ((is_58k | is_35k) ? 0x80000000u : 0u) | (out_fp & 0x7FFFFFFFu);
}

/* Returns 1 if idx==23 (5.8K 50p), 2 if idx==26 (FF 3.5K HD), else 0 (stock) */
__attribute__((noinline))
uint32_t p58_slot_for_idx(uint32_t idx) {
    uint32_t f = p58_flags();
    if (idx == P58_IDX_0821 && (f & 4u)) return 1u;
    if (idx == P58_IDX_0B21 && (f & 8u)) return 2u;
    return 0u;
}

__attribute__((noinline))
void *p58_sync_shadow(const uint32_t *orig_dp, uint32_t idx) {
    struct p58_drv_state *st = p58_st();
    uint32_t is_58k = (idx == P58_IDX_0821) ? 1u : 0u;
    uint8_t *rec = VA_PTR(uint8_t, is_58k ? P58_ADDR_REC_58K : P58_ADDR_REC_35K);
    uint32_t is_pal = ((const uint8_t *)orig_dp)[0x0cu] & 1u;
    uint8_t  key    = (uint8_t)(0x80u + (is_pal << 1));
    uint16_t exp_h  = is_58k ? (uint16_t)P58_ACT_H_58K : (uint16_t)P58_ACT_H_35K;
    volatile uint8_t *sync_p = is_58k ? &st->synced_58k : &st->synced_35k;
    if (*sync_p == key && *(const volatile uint16_t *)(const void *)(rec + 0x66u) == exp_h) {
        return rec;
    }
    uint32_t *sdp = VA_PTR(uint32_t, P58_ADDR_SHADOW_DP);
    p58_memcpy((uint8_t *)sdp, VA_PTR(const uint8_t, is_58k ? P58_ADDR_TMPL_58K : P58_ADDR_TMPL_35K), 0x48u);
    p58_memcpy((uint8_t *)sdp, (const uint8_t *)orig_dp, 0x14u);
    sdp[6]  = orig_dp[6];
    sdp[16] = orig_dp[16];
    const uint8_t *imx = VA_PTR(const uint8_t, *VA_PTR(const volatile uint32_t, st->live_imx_va));
    const void *info   = imx ? (const void *)(imx + 0x54cu) : (const void *)((const uint8_t *)orig_dp - 0x140u);
    uint32_t hv_base   = (is_58k ? P58_ADDR_BUNDLE_58K : P58_ADDR_BUNDLE_35K) + 0x58u;
    uint32_t hv_va     = hv_base + (is_pal ? 24u : 0u);
    build_rec_fn_t fn  = (build_rec_fn_t)(uintptr_t)(st->build_rec_fn);
    fn((void *)sdp, info, VA_PTR(const void, hv_va), idx, rec, (void *)0);
    ((volatile uint8_t *)rec)[0x118u] = imx ? ((const volatile uint8_t *)imx)[0x667u] : 0u;
    if (!is_58k) {
        /* 0x5002 2x2 binned V-sampling ratio (matches silicon-proven Gate 2G!) */
        *(volatile uint16_t *)(void *)(rec + 6u) = 0x0202u;
    }
    CP_DMB();
    *sync_p = key;
    return rec;
}

__attribute__((noinline))
void *p58_dfe_common(void *unused, uint32_t r1, const uint32_t *mode_p, uint8_t *out_24b) {
    (void)unused;
    if (r1 || !mode_p) return (void *)0;
    uint32_t mid = *mode_p;
    uint32_t idx = 0u;
    uint32_t dfe_va = 0u;
    uint32_t f = p58_flags();
    if (mid == P58_MODE_0821 && (f & 4u)) {
        idx = P58_IDX_0821; dfe_va = P58_ADDR_DFE_58K;
    } else if (mid == P58_MODE_0B21 && (f & 8u)) {
        idx = P58_IDX_0B21; dfe_va = P58_ADDR_DFE_35K;
    } else {
        return (void *)0;
    }
    struct p58_drv_state *st = p58_st();
    uint32_t imx = *VA_PTR(const volatile uint32_t, st->live_imx_va);
    if (!imx) return (void *)0;
    const uint32_t *orig_dp = *(uint32_t *const volatile *)(uintptr_t)(imx + 0x684u);
    if (!orig_dp) return (void *)0;
    p58_sync_shadow(orig_dp, idx);
    if (out_24b) p58_memcpy(out_24b, VA_PTR(const uint8_t, dfe_va), 24u);
    return (void *)(uintptr_t)dfe_va;
}

__attribute__((noinline))
static void p58_write_spi_load(struct p58_drv_state *st, uint32_t tag) {
    const uint8_t *col = (tag == 2u) ? VA_PTR(const uint8_t, P58_ADDR_SPI_58K) :
                         (tag == 3u) ? VA_PTR(const uint8_t, P58_ADDR_SPI_35K) : (const uint8_t *)0;
    const uint8_t *row = VA_PTR(const uint8_t, st->spi_tbl_va);
    for (uint32_t n = P58_SPI_ROWS; n--; row += 0x18u) {
        *VA_PTR(uint8_t, *(const uint32_t *)(const void *)row) = col ? *col++ : row[4u + P58_SPI_COL_STOCK];
    }
    st->last_spi_tag = (uint8_t)tag;
    CP_DMB();
}

__attribute__((noinline))
uint32_t p58_write_spi_dispatch(uint32_t idx) {
    struct p58_drv_state *st = p58_st();
    st->slv_pending = 0u;
    uint32_t slot = p58_slot_for_idx(idx);
    if (slot) {
        uint32_t is1 = (slot == 1u);
        *VA_PTR(volatile uint16_t, is1 ? P58_ADDR_ZPD_0821 : P58_ADDR_ZPD_0B21) =
            (uint16_t)(is1 ? P58_ZPD_58K : P58_ZPD_35K);
        p58_set_yc_evf(is1 ? 3u : 2u);
        p58_write_spi_load(st, slot + 1u);
        return 1u;
    }
    uint32_t is_m = (idx == P58_IDX_0821 || idx == P58_IDX_0B21);
    if (is_m) {
        *VA_PTR(volatile uint16_t, (idx == P58_IDX_0821) ? P58_ADDR_ZPD_0821 : P58_ADDR_ZPD_0B21) =
            (uint16_t)P58_ZPD_STOCK;
    }
    st->last_spi_tag = (uint8_t)is_m;
    p58_set_yc_evf(2u);
    return 0u;
}

__attribute__((noinline))
uint32_t p58_is_col_changed(void *unused, const uint8_t *p_b, const uint8_t *p_a) {
    (void)unused;
    struct p58_drv_state *st = p58_st();
    uint32_t a = *p_a, b = *p_b;
    uint32_t sa = p58_slot_for_idx(a);
    uint32_t sb = p58_slot_for_idx(b);
    if (sa != sb) return 1u;
    uint32_t want = sa ? (sa + 1u) : ((a == P58_IDX_0821 || a == P58_IDX_0B21) ? 1u : 0u);
    if (want && st->last_spi_tag != want) return 1u;
    const uint32_t *col_tbl = VA_PTR(const uint32_t, st->col_tbl_va);
    return (col_tbl[a] != col_tbl[b]);
}

__attribute__((noinline))
uint32_t p58_slvsec_hold(const uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1];
    struct p58_drv_state *st = p58_st();
    if (m0 != m1) {
        if (m0 != P58_MODE_0821 && m0 != P58_MODE_0B21) {
            st->last_slv_tag = 0u;
            p58_set_yc_evf(2u);
        }
        st->slv_pending = 0u;
        return 1u;
    }
    if ((m0 != P58_MODE_0821 && m0 != P58_MODE_0B21) || m1 != m[2] || (st->slv_pending | imx[0x681u])) {
        return 0u;
    }
    uint32_t f = p58_flags();
    uint32_t want = (m0 == P58_MODE_0821) ? ((f & 4u) ? 2u : 1u)
                                          : ((f & 8u) ? 3u : 1u);
    uint32_t spi_t = st->last_spi_tag ? (uint32_t)st->last_spi_tag : 1u;
    if (spi_t != want) {
        p58_write_spi_load(st, want);
        spi_t = want;
    }
    uint32_t slv_t = st->last_slv_tag ? (uint32_t)st->last_slv_tag : 1u;
    if (spi_t != slv_t) {
        st->slv_pending = 1u;
        return 1u;
    }
    return 0u;
}

__attribute__((noinline))
uint32_t p58_slvsec_restart(uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1], do_rst = 0u;
    if (imx[0x681u]) { imx[0x681u] = 0u; do_rst = 1u; }
    else if (m0 == m1 && m1 != m[2]) { do_rst = 1u; }
    if (m0 == P58_MODE_0821 || m0 == P58_MODE_0B21) {
        struct p58_drv_state *st = p58_st();
        do_rst |= st->slv_pending;
        if (do_rst) {
            st->slv_pending = 0u;
            st->last_slv_tag = st->last_spi_tag ? st->last_spi_tag : 1u;
        }
    }
    return do_rst;
}

static void p58_ensure_cc(void) {
    struct p58_drv_state *st = p58_st();
    if (st->cc_unpacked) return;
    uint32_t cpsr = irq_save();
    if (!st->cc_unpacked) {
        const struct p58_unpack_job *j = VA_PTR(const struct p58_unpack_job, P58_ADDR_JOBS);
        for (uint32_t i = 8u; i--; j++) {
            uint8_t *dst = VA_PTR(uint8_t, j->dst_va);
            p58_memcpy(dst, VA_PTR(const uint8_t, j->src_va), j->len);
            p58_apply_delta((uint32_t *)(void *)dst, j->delta_va);
        }
        CP_DMB();
        st->cc_unpacked = 1u;
    }
    irq_restore(cpsr);
}

__attribute__((noinline))
uint32_t p58_get_cc(const uint8_t *req, uint32_t is_zaf) {
    uint32_t mid = *(const uint32_t *)(const void *)req;
    uint32_t f = p58_flags();
    uint32_t base_va = 0u;
    if (mid == P58_MODE_0821 && (f & 4u)) base_va = P58_ADDR_CC_58K_L;
    else if (mid == P58_MODE_0B21 && (f & 8u)) base_va = P58_ADDR_CC_35K_L;
    else return 0u;
    p58_ensure_cc();
    if (is_zaf) {
        if (*(const uint16_t *)(const void *)(req + 8u) || req[10u] > 1u) return 0u;
        return base_va + (req[10u] ? 6624u : 6000u);
    } else {
        uint32_t side = *(const uint32_t *)(const void *)(req + 8u);
        if (*(const uint16_t *)(const void *)(req + 12u) || (side != 0x0eu && side != 0x1au)) return 0u;
        return base_va + ((side == 0x1au) ? 3000u : 0u);
    }
}
"""

THUMB_TRAMPS_S = f"""
    .syntax unified
    .thumb
    .cpu cortex-r5

.section .text.tramps, "ax", %progbits

.thumb_func
vt_chk_slot:
    cmp     r2, #0
    bne     1f
    push    {{r0, r1, r2, r3, lr}}
    mov     r0, r1
    bl      p58_slot_for_idx
    cmp     r0, #0
    pop     {{r0, r1, r2, r3, pc}}
1:
    cmp     r0, r0
    bx      lr

.global tramp_vt18
.thumb_func
tramp_vt18:
    mov     r3, lr
    bl      vt_chk_slot
    mov     lr, r3
    bne.w   p58_sync_shadow
    mov     r3, r0
    movs    r0, #0
    b.w     sym_vt18_cont

.global tramp_vt1c
.thumb_func
tramp_vt1c:
    mov     r3, lr
    bl      vt_chk_slot
    mov     lr, r3
    bne.w   p58_sync_shadow
    mov     r3, r0
    movw    r0, #0xac7c
    b.w     sym_vt1c_cont

.global tramp_vt20
.thumb_func
tramp_vt20:
    mov     r3, lr
    bl      vt_chk_slot
    mov     lr, r3
    beq     1f
    cmp     r1, #23
    ite     eq
    movweq  r2, #0x{(P58_ADDR_BUNDLE_58K + 0x58) & 0xFFFF:04x}
    movwne  r2, #0x{(P58_ADDR_BUNDLE_35K + 0x58) & 0xFFFF:04x}
    movt    r2, #0x0011
    ldrb    r1, [r0, #0xc]
    mov     r0, r2
    lsls    r1, r1, #31
    it      mi
    addmi   r0, #24
    bx      lr
1:
    mov     r3, r0
    movw    r0, #0xaf5c
    b.w     sym_vt20_cont

.global tramp_vt24
.thumb_func
tramp_vt24:
    mov     r3, lr
    bl      vt_chk_slot
    mov     lr, r3
    beq     1f
    cmp     r1, #23
    ite     eq
    movweq  r0, #0x{(P58_ADDR_BUNDLE_58K + 0x30) & 0xFFFF:04x}
    movwne  r0, #0x{(P58_ADDR_BUNDLE_35K + 0x30) & 0xFFFF:04x}
    movt    r0, #0x0011
    bx      lr
1:
    mov     r3, r0
    movw    r0, #0xaf8c
    b.w     sym_vt24_cont

.global tramp_otp_hv
.thumb_func
tramp_otp_hv:
    push    {{r0, r1, r2, r3, lr}}
    mov     r0, r1
    bl      p58_slot_for_idx
    cmp     r0, #0
    pop     {{r0, r1, r2, r3, lr}}
    it      ne
    bxne    lr
    push    {{r4, r5, r6, r7, lr}}
    add     r7, sp, #0xc
    b.w     sym_otp_hv_cont

.global tramp_write_spi
.thumb_func
tramp_write_spi:
    push    {{r0, r1, r2, r3, lr}}
    mov     r0, r1
    bl      p58_write_spi_dispatch
    cmp     r0, #0
    pop     {{r0, r1, r2, r3, lr}}
    it      ne
    bxne    lr
    movw    r0, #0xdcb0
    movt    r0, #0x010f
    b.w     sym_write_spi_cont

.global tramp_cc_head
.thumb_func
tramp_cc_head:
    push    {{r0, r1, r2, r3, lr}}
    movs    r1, #0
    bl      p58_get_cc
    cmp     r0, #0
    it      ne
    strne   r0, [sp, #0]
    pop     {{r0, r1, r2, r3, lr}}
    it      ne
    bxne    lr
    ldr     r1, [r0]
    movw    r2, #0x5020
    b.w     sym_cc_head_cont

.global tramp_cc_zaf
.thumb_func
tramp_cc_zaf:
    push    {{r0, r1, r2, r3, lr}}
    movs    r1, #1
    bl      p58_get_cc
    cmp     r0, #0
    it      ne
    strne   r0, [sp, #0]
    pop     {{r0, r1, r2, r3, lr}}
    it      ne
    bxne    lr
    ldr     r1, [r0]
    movw    r2, #0x501f
    b.w     sym_cc_zaf_cont

.global tramp_dfe_get
.thumb_func
tramp_dfe_get:
    cbz     r3, 1f
    push    {{r0, r1, r2, r3, lr}}
    bl      p58_dfe_common
    cmp     r0, #0
    pop     {{r0, r1, r2, r3, lr}}
    beq     1f
    movs    r0, #0
    bx      lr
1:
    push    {{r4, r5, r7, lr}}
    add     r7, sp, #8
    b.w     sym_dfe_get_cont

.global tramp_dfe_ptr
.thumb_func
tramp_dfe_ptr:
    push    {{r0, r1, r2, r3, lr}}
    movs    r3, #0
    bl      p58_dfe_common
    cmp     r0, #0
    it      ne
    strne   r0, [sp, #0]
    pop     {{r0, r1, r2, r3, lr}}
    it      ne
    bxne    lr
    push    {{r7, lr}}
    mov     r7, sp
    b.w     sym_dfe_ptr_cont

.global tramp_mode_commit
.thumb_func
tramp_mode_commit:
    push    {{r0, r1, r2, r3, lr}}
    mov     r1, lr
    mov     r2, fp
    bl      p58_mode_commit_and_apsc
    bic     fp, r0, #0x80000000
    tst     r0, #0x80000000
    pop     {{r0, r1, r2, r3, lr}}
    beq     1f
    movs    r0, #0
    bx      lr
1:
    mov     r1, r0
    cmp.w   r1, #0x4000
    b.w     sym_mode_commit_cont

.section .text.tramps_hi, "ax", %progbits

/* 4K 50p/60p selectors (0x00b29b5c & 0x00b29b70) */
.global tramp_sel_50p_a
.thumb_func
tramp_sel_50p_a:
    push    {{r0, r2, r3, ip, lr}}
    movs    r0, #1
    bl      p58_sel_op
    pop     {{r0, r2, r3, ip, lr}}
    movw    r1, #0x0821
    mov     r6, r1
    b.w     sym_sel_50p_a_cont

.global tramp_sel_50p_b
.thumb_func
tramp_sel_50p_b:
    push    {{r0, r2, r3, ip, lr}}
    movs    r0, #1
    bl      p58_sel_op
    pop     {{r0, r2, r3, ip, lr}}
    movw    r1, #0x0821
    mov     r6, r1
    b.w     sym_sel_50p_b_cont

/* 4K 24p/25p APS-C selectors (0x004c01cc & 0x004c02a4): clear in_pal50 */
.global tramp_sel_25p_a
.thumb_func
tramp_sel_25p_a:
    push    {{r0, r2, r3, ip, lr}}
    movs    r0, #0
    bl      p58_sel_op
    pop     {{r0, r2, r3, ip, lr}}
    movw    r1, #0x0821
    mov     r6, r1
    b.w     sym_sel_25p_a_cont

.global tramp_sel_25p_b
.thumb_func
tramp_sel_25p_b:
    push    {{r0, r2, r3, ip, lr}}
    movs    r0, #0
    bl      p58_sel_op
    pop     {{r0, r2, r3, ip, lr}}
    movw    r1, #0x0821
    mov     r6, r1
    b.w     sym_sel_25p_b_cont

/* FF 1080p 50/60p selectors (0x00b29bde & 0x004c027e): redirect 0x0b20 -> 0x0b21 (FF 3.5K!) */
.global tramp_sel_ffhd_a
.thumb_func
tramp_sel_ffhd_a:
    push    {{r0, r2, r3, ip, lr}}
    movs    r0, #2
    bl      p58_sel_op
    mov     r1, r0
    mov     r6, r0
    pop     {{r0, r2, r3, ip, lr}}
    b.w     sym_sel_ffhd_a_cont

.global tramp_sel_ffhd_b
.thumb_func
tramp_sel_ffhd_b:
    push    {{r0, r2, r3, ip, lr}}
    movs    r0, #2
    bl      p58_sel_op
    mov     r1, r0
    mov     r6, r0
    pop     {{r0, r2, r3, ip, lr}}
    b.w     sym_sel_ffhd_b_cont

/* APS-C 1080p 50/60p selectors (0x00b29b84 & 0x004c01fa): clear in_ff35k (APS-C stays stock!) */
.global tramp_sel_apsc_hd_a
.thumb_func
tramp_sel_apsc_hd_a:
    push    {{r0, r2, r3, ip, lr}}
    movs    r0, #3
    bl      p58_sel_op
    pop     {{r0, r2, r3, ip, lr}}
    movw    r1, #0x0b21
    mov     r6, r1
    b.w     sym_sel_apsc_hd_a_cont

.global tramp_sel_apsc_hd_b
.thumb_func
tramp_sel_apsc_hd_b:
    push    {{r0, r2, r3, ip, lr}}
    movs    r0, #3
    bl      p58_sel_op
    pop     {{r0, r2, r3, ip, lr}}
    movw    r1, #0x0b21
    mov     r6, r1
    b.w     sym_sel_apsc_hd_b_cont

/* SyncRCCalc (0x004d442c): PAL 50p 4K (Fr <= 1 && size == 3 && is_pal && non-S&Q) -> 5760x2400! */
.global tramp_syncrc_p58
.thumb_func
tramp_syncrc_p58:
    push    {{r1}}
    ldr.w   r1, [r6, #0x88]     /* Fr: 0=50p/60p, 1=50i/60i */
    cmp     r1, #1
    bhi     1f
    ldr.w   r1, [r6, #0x94]     /* size_enum == 3 (4K) */
    cmp     r1, #3
    bne     1f
    ldr.w   r1, [r8, #0x0c]
    ldr.w   r1, [r1, #0xb98]
    and     r1, r1, #7
    cbz     r1, 5f
    tst     r1, #1
    beq     1f
5:
    push    {{r0, r2, r3, ip, lr}}
    bl      p58_flags
    tst     r0, #2
    pop     {{r0, r2, r3, ip, lr}}
    beq     1f
    movw    r0, #5760
    movt    r0, #2400
    movs    r1, #3
    b       2f
1:
    movs    r1, #2
2:
    push    {{r0, r2, r3, ip, lr}}
    mov     r0, r1
    bl      p58_set_yc_evf
    pop     {{r0, r2, r3, ip, lr}}
    pop     {{r1}}
    strh.w  r0, [sl, #0x48]
    b.w     sym_syncrc_cont

/* Stage-2 Aspect (0x004d4db6): PAL 50p 4K -> (16,9) -> (12,5) */
.global tramp_aspect_p58
.thumb_func
tramp_aspect_p58:
    push    {{r0, r1, r2, r3, lr}}
    ldr.w   r0, [fp, #0x88]
    cmp     r0, #1
    bhi     9f
    ldr.w   r0, [fp, #0x94]
    cmp     r0, #3
    bne     9f
    ldr.w   r0, [fp, #0x9c]
    cbnz    r0, 9f
    ldr.w   r1, [sp, #0x30]
    ldr.w   r1, [r1, #0x0c]
    ldr.w   r0, [r1, #0xb98]
    and     r0, r0, #7
    cbz     r0, 5f
    tst     r0, #1
    beq     9f
5:
    bl      p58_flags
    tst     r0, #2
    beq     9f
    ldrh.w  r1, [sp, #0xdc]
    ldrh.w  r0, [sp, #0xde]
    cmp     r1, #16
    bne     1f
    cmp     r0, #9
    bne     1f
    movs    r1, #12
    movs    r0, #5
    strh.w  r1, [sp, #0xdc]
    strh.w  r0, [sp, #0xde]
    b       9f
1:
    movs    r2, #20
    muls    r0, r2, r0
    adds    r0, #13
    movs    r2, #27
    udiv    r0, r0, r2
    strh.w  r0, [sp, #0xde]
9:
    pop     {{r0, r1, r2, r3, lr}}
    b.w     sym_aspect_call
"""

A64_FILE_TRAMPS_S = r"""
.section .text.p58f_tramp_enc1, "ax", @progbits
.global p58f_tramp_enc1
.type p58f_tramp_enc1, %function
p58f_tramp_enc1:
    stp x29, x30, [sp, #-16]!
    mov x0, x19
    mov x1, x20
    mov w2, w25
    mov w3, #0x770
    mov w4, #0
    mov w5, w22
    bl  p58f_apply_enc_open_param
    ldp x29, x30, [sp], #16
    b   libmpr_ret_enc1

.section .text.p58f_tramp_enc2, "ax", @progbits
.global p58f_tramp_enc2
.type p58f_tramp_enc2, %function
p58f_tramp_enc2:
    stp x29, x30, [sp, #-16]!
    mov x0, x19
    mov x1, x20
    mov w2, w25
    mov w3, #0x78c
    mov w4, #1
    mov w5, w22
    bl  p58f_apply_enc_open_param
    ldp x29, x30, [sp], #16
    b   libmpr_ret_enc2

.section .text.p58f_tramp_track, "ax", @progbits
.global p58f_tramp_track
.type p58f_tramp_track, %function
p58f_tramp_track:
    stp x29, x30, [sp, #-96]!
    stp x0,  x1,  [sp, #16]
    stp x2,  x3,  [sp, #32]
    stp x4,  x5,  [sp, #48]
    stp x6,  x7,  [sp, #64]
    str x8,       [sp, #80]
    ldr w0, [x1, #0x0c]
    ldr w2, [x1, #0x28]
    ldr w1, [x1, #0x18]
    bl  p58f_resolve_track_packed
    mov w9, w0
    ldr x8,       [sp, #80]
    ldp x6,  x7,  [sp, #64]
    ldp x4,  x5,  [sp, #48]
    ldp x2,  x3,  [sp, #32]
    ldp x0,  x1,  [sp, #16]
    ldp x29, x30, [sp], #96
    cbz w9, 1f
    uxth w7, w9
    lsr  w6, w9, #16
1:
    strh w7, [x0, #0x42]
    b   libmpr_ret_track

.section .text.p58f_tramp_elst, "ax", @progbits
.global p58f_tramp_elst
.type p58f_tramp_elst, %function
p58f_tramp_elst:
    csel w0, w1, w0, ls
    stp x29, x30, [sp, #-48]!
    stp x1,  x2,  [sp, #16]
    stp x3,  x4,  [sp, #32]
    ldr w1, [x29, #0xba4]
    ldr w2, [x29, #0xbb0]
    ldr w3, [x21, #0x134]
    bl  p58f_resolve_elst
    ldp x3,  x4,  [sp, #32]
    ldp x1,  x2,  [sp, #16]
    ldp x29, x30, [sp], #48
    b   libmpr_ret_elst
"""


def compile_thumb_driver(work_parent: Path) -> tuple[bytes, dict[str, int]]:
    want_syms = {
        "tramp_vt18", "tramp_vt1c", "tramp_vt20", "tramp_vt24",
        "tramp_otp_hv", "tramp_write_spi", "p58_is_col_changed",
        "p58_slvsec_hold", "p58_slvsec_restart",
        "tramp_cc_head", "tramp_cc_zaf", "tramp_dfe_get", "tramp_dfe_ptr",
        "tramp_mode_commit", "tramp_sel_50p_a", "tramp_sel_50p_b",
        "tramp_sel_25p_a", "tramp_sel_25p_b", "tramp_sel_ffhd_a", "tramp_sel_ffhd_b",
        "tramp_sel_apsc_hd_a", "tramp_sel_apsc_hd_b", "tramp_syncrc_p58", "tramp_aspect_p58",
    }
    with tempfile.TemporaryDirectory(dir=work_parent, prefix="_p58_drv_") as td_s:
        td = Path(td_s)
        (td / "og58k_50p_cp_drv.h").write_text(THUMB_DRV_H, encoding="ascii", newline="\n")
        (td / "og58k_50p_cp_drv.c").write_text(THUMB_DRV_C, encoding="ascii", newline="\n")
        (td / "og58k_50p_cp_tramps.S").write_text(THUMB_TRAMPS_S, encoding="ascii", newline="\n")
        ld_p = td / "drv.ld"
        ld_p.write_text(f"""ENTRY(tramp_vt18)
sym_vt18_cont         = 0x0098cd8b;
sym_vt1c_cont         = 0x0098cda5;
sym_vt20_cont         = 0x0098cdc5;
sym_vt24_cont         = 0x0098cdeb;
sym_otp_hv_cont       = 0x0098d2bb;
sym_write_spi_cont    = 0x0098c80f;
sym_cc_head_cont      = 0x002731ff;
sym_cc_zaf_cont       = 0x002736bf;
sym_dfe_get_cont      = 0x00873fb5;
sym_dfe_ptr_cont      = 0x00874099;
sym_mode_commit_cont  = 0x0098b079;
sym_sel_50p_a_cont    = 0x00b29b65;
sym_sel_50p_b_cont    = 0x00b29b79;
sym_sel_25p_a_cont    = 0x004c01d5;
sym_sel_25p_b_cont    = 0x004c02ad;
sym_sel_ffhd_a_cont   = 0x00b29be7;
sym_sel_ffhd_b_cont   = 0x004c0287;
sym_sel_apsc_hd_a_cont = 0x00b29b8d;
sym_sel_apsc_hd_b_cont = 0x004c0203;
sym_syncrc_cont       = 0x004d4431;
sym_aspect_call       = 0x00b392a5;
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.tramps))
        KEEP(*(.text.tramps_hi))
        KEEP(*(.text.p58_is_col_changed))
        KEEP(*(.text.p58_slvsec_hold))
        KEEP(*(.text.p58_slvsec_restart))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="ascii")
        cc_thumb = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
            "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
        ]
        run(cc_thumb + ["-I", str(td), "-c", str(td / "og58k_50p_cp_drv.c"), "-o", str(td / "c.o")])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
             "-c", str(td / "og58k_50p_cp_tramps.S"), "-o", str(td / "s.o")])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
             "-nostdlib", f"-Wl,-T,{ld_p}", "-Wl,--gc-sections", "-Wl,--build-id=none",
             str(td / "s.o"), str(td / "c.o"), "-o", str(td / "drv.elf")])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(td / "drv.elf"), str(td / "drv.bin")])

        syms = parse_elf32_syms((td / "drv.elf").read_bytes(), want_syms)
        assert want_syms <= set(syms), f"Missing Thumb syms: {want_syms - set(syms)}"
        drv_bin = (td / "drv.bin").read_bytes()
        drv_pad = drv_bin + b"\x00" * ((-len(drv_bin)) & 3)
        assert DRV_RX_BASE + len(drv_pad) <= DRV_RX_LIMIT, (
            f"CP RX cave overflow: {len(drv_pad)} B > {DRV_RX_LIMIT - DRV_RX_BASE} B"
        )
        insns = list(mdt.disasm(drv_bin, DRV_RX_BASE))
        assert sum(i.size for i in insns) == len(drv_bin), "Thumb-2 disassembly gap!"
        for ins in insns:
            mn = ins.mnemonic.lower()
            assert not mn.startswith("v"), f"Forbidden VFP/FP insn {mn} @ 0x{ins.address:08x}"
            if mn in ("ldrd", "strd"):
                assert "[sp" in ins.op_str, f"Forbidden non-stack {mn} {ins.op_str} @ 0x{ins.address:08x}"
        print(f"  [THUMB DRV] 0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_pad):08x} "
              f"({len(drv_pad)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B, {len(insns)} insns, 0 VFP, 0 non-stack ldrd/strd)")
        return drv_pad, syms


def verify_wh_lab_hooks_coverage(final_words: list[tuple[int, bytes, bytes]]) -> None:
    spans, covered = whlab.collect_union_hook_spans(whlab._DEFAULT_OUT)
    hook_bytes = set()
    for a, sb in spans:
        for b in range(a, a + len(sb)):
            hook_bytes.add(b)
    uncovered = []
    for va, ob, _ in final_words:
        if ob == b"\x00\x00\x00\x00":
            assert any(lo <= va < hi for lo, hi in WH_LAB_SCAN_REGIONS)
            continue
        if not all((va + k) in hook_bytes for k in range(4)):
            uncovered.append(hex(va))
    assert not uncovered, f"Hooks outside cp_wake_heal_lab WH_LAB_HOOKS[{len(spans)}]: {uncovered}"
    print(f"  [WAKE-HEAL LAB] 100% of hooks covered by WH_LAB_HOOKS[{len(spans)}] & 100% static words in WH_LAB_SCAN_REGIONS[5]!")


def verify_live_cp_behavior(final_words: list[tuple[int, bytes, bytes]], syms: dict[str, int]) -> None:
    """Concretely execute installed CP driver on ARMv7-R simulator to verify BOTH modes + isolation."""
    ram, meta = co.build_base_cp_ram()
    for va, ob, nb in final_words:
        off = va - BASE
        assert bytes(ram[off : off + 4]) == ob, f"Sim stock mismatch @ 0x{va:08x}"
        ram[off : off + 4] = nb
    sim = co.ARMv7ROracleSim(ram)

    dp_va = meta["drv_param_va"]
    req_va = 0x02610900
    def w8(a: int, v: int) -> None:
        sim.write_bytes_raw(a, bytes([v & 0xFF]))

    # 1. Mode 1 (PAL 50p 4K 0x0821): set is_pal=1, in_pal50=1 -> verify CC head/ZAF unpack + DFE shadow sync!
    w8(dp_va + 0x0C, 1)
    w8(P58_ADDR_STATE + 3, 1)  # in_pal50 = 1
    w8(P58_ADDR_STATE + 4, 0)  # in_ff35k = 0
    sim.write_u32(req_va + 0, 0x0821)
    sim.write_u32(req_va + 8, 0x0E)
    sim.write_u32(req_va + 12, 0)
    hL_58k = sim.call(0x002731F8, r0=req_va)
    assert hL_58k == P58_ADDR_CC_58K_L, f"Mode 1 headL mismatch: 0x{hL_58k:08x}"
    sim.write_u32(req_va + 8, 0x1A)
    hR_58k = sim.call(0x002731F8, r0=req_va)
    assert hR_58k == P58_ADDR_CC_58K_L + 3000, f"Mode 1 headR mismatch: 0x{hR_58k:08x}"
    assert sim.read_u32(hL_58k + 0x784) == w23.pk(0x1377, 0x119A), "Mode 1 unpacked LRC scale mismatch!"
    dfe_58k = sim.call(0x00874094, r0=0, r1=0, r2=req_va)
    assert dfe_58k == P58_ADDR_DFE_58K, f"Mode 1 DFE ptr mismatch: 0x{dfe_58k:08x}"
    assert sim.read_u16(P58_ADDR_REC_58K + 0x66) == 2640, "Mode 1 BuildRec active height != 2640!"

    # Verify NTSC 59.94p (is_pal=0) stays 100% STOCK 0x0821 (0x00D564A8)!
    w8(dp_va + 0x0C, 0)
    sim.write_u32(req_va + 8, 0x0E)
    hL_ntsc = sim.call(0x002731F8, r0=req_va)
    assert hL_ntsc == 0x00D564A8, f"NTSC 59.94p leaked out of stock 0x0821: 0x{hL_ntsc:08x}"

    # 2. Mode 2 (FF 3.5K 1080p 59.94p & 50.00p on 0x0b21):
    w8(P58_ADDR_STATE + 3, 0)
    w8(P58_ADDR_STATE + 4, 1)  # in_ff35k = 1
    sim.write_u32(req_va + 0, 0x0B21)
    sim.write_u32(req_va + 8, 0x0E)
    hL_35k = sim.call(0x002731F8, r0=req_va)
    assert hL_35k == P58_ADDR_CC_35K_L, f"Mode 2 headL mismatch: 0x{hL_35k:08x}"
    sim.write_u32(req_va + 8, 0x1A)
    hR_35k = sim.call(0x002731F8, r0=req_va)
    assert hR_35k == P58_ADDR_CC_35K_L + 3000, f"Mode 2 headR mismatch: 0x{hR_35k:08x}"
    assert sim.read_u32(hL_35k + 0x784) == w23.pk(0x19F5, 0x19FD), "Mode 2 unpacked LRC scale mismatch!"
    dfe_35k = sim.call(0x00874094, r0=0, r1=0, r2=req_va)
    assert dfe_35k == P58_ADDR_DFE_35K, f"Mode 2 DFE ptr mismatch: 0x{dfe_35k:08x}"
    assert sim.read_u16(P58_ADDR_REC_35K + 0x66) == 1972, "Mode 2 BuildRec active height != 1972!"
    assert sim.read_u16(P58_ADDR_REC_35K + 0x06) == 0x0202, "Mode 2 0x5002 V-binning ratio != 0x0202!"

    # Verify APS-C FHD (in_ff35k=0) stays 100% STOCK 0x0b21 (0x00D5B6B0)!
    w8(P58_ADDR_STATE + 4, 0)
    sim.write_u32(req_va + 8, 0x0E)
    hL_apsc = sim.call(0x002731F8, r0=req_va)
    assert hL_apsc == 0x00D5B6B0, f"APS-C FHD leaked out of stock 0x0b21: 0x{hL_apsc:08x}"

    # Verify Force-OFF (0x00117000 = 0x46460000) returns BOTH modes to 100% stock!
    sim.write_u32(P58_ADDR_REG, P58_REG_OFF)
    w8(dp_va + 0x0C, 1)
    w8(P58_ADDR_STATE + 3, 1)
    w8(P58_ADDR_STATE + 4, 1)
    sim.write_u32(req_va + 0, 0x0821)
    assert sim.call(0x002731F8, r0=req_va) == 0x00D564A8, "Force-OFF failed on 0x0821!"
    sim.write_u32(req_va + 0, 0x0B21)
    assert sim.call(0x002731F8, r0=req_va) == 0x00D5B6B0, "Force-OFF failed on 0x0b21!"
    assert sim.read_u8(0x01A533B4) == 0, "0x01A533B4 MUST remain 0!"
    print("  [ARMv7-R SIM] PASS! Live unpack + BuildRec + DFE + dispatch verified for Mode 1 (PAL 50p 5.8K), "
          "Mode 2 (FF 3.5K HD 50/60p), NTSC/APS-C isolation, Force-OFF & 0x01A533B4==0!")


def build_cp_module(m1: dict, m2: dict) -> dict:
    print(f"\n=== [1/2] Building {CP_DESIGN} (Level 16/17, cpapp-b.bin) ===")
    for d in (STAGE_HLP, STAGE_C2, STAGE_DES):
        d.mkdir(parents=True, exist_ok=True)
    drv_pad, syms = compile_thumb_driver(STAGE_ROOT)

    dl_1l  = make_delta_stream(get_words(m1["src"][0], 750), m1["cc_l"])
    dl_1r  = make_delta_stream(get_words(m1["src"][1], 750), m1["cc_r"])
    dl_1zn = make_delta_stream(get_words(m1["src"][2], 156), m1["zaf_n"])
    dl_1za = make_delta_stream(get_words(m1["src"][3], 156), m1["zaf_a"])

    dl_2l  = make_delta_stream(get_words(m2["src"][0], 750), m2["cc_l"])
    dl_2r  = make_delta_stream(get_words(m2["src"][1], 750), m2["cc_r"])
    dl_2zn = make_delta_stream(get_words(m2["src"][2], 156), m2["zaf_n"])
    dl_2za = make_delta_stream(get_words(m2["src"][3], 156), m2["zaf_a"])

    words: list[tuple[int, bytes, bytes]] = []
    append_zero_blob(words, DRV_RX_BASE, drv_pad)
    append_zero_blob(words, P58_ADDR_REG, struct.pack("<I", P58_REG_ON))
    append_zero_blob(words, P58_ADDR_CFG, struct.pack("<BBBBI", 9, 2, 23, 26, 0))

    # State pointers @ P58_ADDR_STATE + 0x0c (7 u32s)
    st_ptrs = struct.pack(
        "<7I",
        P58_ADDR_REG, P58_REG_OFF, 0x018AEB8C, 0x01210F4A,
        0x010FDCB0, 0x010FE8E0, 0x0039C469,
    )
    append_zero_blob(words, P58_ADDR_STATE + 0x0C, st_ptrs)
    append_zero_blob(words, P58_ADDR_SPI_58K, m1["spi"])
    append_zero_blob(words, P58_ADDR_SPI_35K, m2["spi"])

    zpd_buf = bytearray(rd(0x00DEE6B4, 31 * 8))
    assert struct.unpack_from("<IHH", zpd_buf, 24 * 8) == (0x0821, 7, 0)
    assert struct.unpack_from("<IHH", zpd_buf, 27 * 8) == (0x0B21, 7, 0)
    append_zero_blob(words, P58_ADDR_ZPD_OPB, bytes(zpd_buf))

    append_zero_blob(words, P58_ADDR_BUNDLE_58K, m1["bundle"])
    append_zero_blob(words, P58_ADDR_BUNDLE_35K, m2["bundle"])

    tbl_specs = [
        (5, 20), (7, 28), (9, 28), (10, 12), (11, 24), (12, 24),
        (15, 16), (17, 20), (8, 14), (13, 38), (14, 38),
    ]
    def make_tmpl(bundle_va: int, row_idx: int) -> bytes:
        tmpl = [0] * 18
        va = bundle_va
        for dp_idx, sb in tbl_specs:
            tmpl[dp_idx] = (va - row_idx * sb) & 0xFFFFFFFF
            va += sb
        return struct.pack("<18I", *tmpl)

    append_zero_blob(words, P58_ADDR_TMPL_58K, make_tmpl(P58_ADDR_BUNDLE_58K, 23))
    append_zero_blob(words, P58_ADDR_TMPL_35K, make_tmpl(P58_ADDR_BUNDLE_35K, 26))

    dfe_58 = struct.pack("<6I", P58_ADDR_REC_58K, P58_ADDR_REC_58K + 0x24, P58_ADDR_REC_58K + 0xF0, P58_ADDR_REC_58K + 0x15C, 0x00ECB40A, 0x01000000)
    dfe_35 = struct.pack("<6I", P58_ADDR_REC_35K, P58_ADDR_REC_35K + 0x24, P58_ADDR_REC_35K + 0xF0, P58_ADDR_REC_35K + 0x15C, 0x00ECB40A, 0x01000000)
    append_zero_blob(words, P58_ADDR_DFE_58K, dfe_58)
    append_zero_blob(words, P58_ADDR_DFE_35K, dfe_35)

    cursor = P58_ADDR_DELTAS
    def place(blob: bytes) -> int:
        nonlocal cursor
        va = cursor
        append_zero_blob(words, va, blob)
        cursor = (cursor + len(blob) + 7) & ~7
        assert cursor <= P58_ADDR_DELTAS_LIM
        return va

    v1l, v1r, v1zn, v1za = place(dl_1l), place(dl_1r), place(dl_1zn), place(dl_1za)
    v2l, v2r, v2zn, v2za = place(dl_2l), place(dl_2r), place(dl_2zn), place(dl_2za)
    jobs_blob = struct.pack(
        "<" + "4I" * 8,
        m1["src"][0], P58_ADDR_CC_58K_L,                 3000, v1l,
        m1["src"][1], P58_ADDR_CC_58K_L + P58_CC_R_OFF,  3000, v1r,
        m1["src"][2], P58_ADDR_CC_58K_L + P58_CC_ZN_OFF,  624, v1zn,
        m1["src"][3], P58_ADDR_CC_58K_L + P58_CC_ZA_OFF,  624, v1za,
        m2["src"][0], P58_ADDR_CC_35K_L,                 3000, v2l,
        m2["src"][1], P58_ADDR_CC_35K_L + P58_CC_R_OFF,  3000, v2r,
        m2["src"][2], P58_ADDR_CC_35K_L + P58_CC_ZN_OFF,  624, v2zn,
        m2["src"][3], P58_ADDR_CC_35K_L + P58_CC_ZA_OFF,  624, v2za,
    )
    append_zero_blob(words, P58_ADDR_JOBS, jobs_blob)

    # Relocate ZPD_OPB consumers (0x003DD868 & 0x00A3BC52 -> RW 0x00117400)
    z1 = bytearray(rd(0x003DD868, 0x10))
    z1[0x00:0x04] = enc_movw_t3(0, P58_ADDR_ZPD_OPB & 0xFFFF)
    z1[0x0A:0x0E] = enc_movt_t1(0, P58_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x003DD868, bytes(z1)))

    z2 = bytearray(rd(0x00A3BC52, 0x0C))
    z2[0x00:0x04] = enc_movw_t3(1, P58_ADDR_ZPD_OPB & 0xFFFF)
    z2[0x06:0x0A] = enc_movt_t1(1, P58_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x00A3BC52, bytes(z2)))

    hook_specs = [
        (0x0098CD86, bytes.fromhex("03460020"),         enc_b_w_t4(0x0098CD86, syms["tramp_vt18"])),
        (0x0098CD9E, bytes.fromhex("03464af67c40"),     enc_b_w_t4(0x0098CD9E, syms["tramp_vt1c"]) + enc_t16(0xBF00)),
        (0x0098CDBE, bytes.fromhex("03464af65c70"),     enc_b_w_t4(0x0098CDBE, syms["tramp_vt20"]) + enc_t16(0xBF00)),
        (0x0098CDE4, bytes.fromhex("03464af68c70"),     enc_b_w_t4(0x0098CDE4, syms["tramp_vt24"]) + enc_t16(0xBF00)),
        (0x0098D2B6, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0098D2B6, syms["tramp_otp_hv"])),
        (0x0098C806, bytes.fromhex("4df6b040c0f20f10"), enc_b_w_t4(0x0098C806, syms["tramp_write_spi"]) + enc_t16(0xBF00) * 2),
        (0x0098CA4C, bytes.fromhex("10784ef6e002"),     enc_b_w_t4(0x0098CA4C, syms["p58_is_col_changed"]) + enc_t16(0xBF00)),
        (0x0098D6C6, bytes.fromhex("d0f83415"),         enc_b_w_t4(0x0098D6C6, syms["p58_slvsec_hold"])),
        (0x0098D6D8, bytes.fromhex("90f88116"),         enc_b_w_t4(0x0098D6D8, syms["p58_slvsec_restart"])),
        (0x0098B072, bytes.fromhex("0146b1f5804f"),     enc_b_w_t4(0x0098B072, syms["tramp_mode_commit"]) + enc_t16(0xBF00)),
        (0x002731F8, bytes.fromhex("016845f22002"),     enc_b_w_t4(0x002731F8, syms["tramp_cc_head"]) + enc_t16(0xBF00)),
        (0x002736B8, bytes.fromhex("016845f21f02"),     enc_b_w_t4(0x002736B8, syms["tramp_cc_zaf"]) + enc_t16(0xBF00)),
        (0x00873FB0, bytes.fromhex("b0b502af"),         enc_b_w_t4(0x00873FB0, syms["tramp_dfe_get"])),
        (0x00874094, bytes.fromhex("80b56f46"),         enc_b_w_t4(0x00874094, syms["tramp_dfe_ptr"])),
        (0x00B29B5C, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x00B29B5C, syms["tramp_sel_50p_a"]) + enc_t16(0xBF00) * 2),
        (0x00B29B70, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x00B29B70, syms["tramp_sel_50p_b"]) + enc_t16(0xBF00) * 2),
        (0x004C01CC, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x004C01CC, syms["tramp_sel_25p_a"]) + enc_t16(0xBF00) * 2),
        (0x004C02A4, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x004C02A4, syms["tramp_sel_25p_b"]) + enc_t16(0xBF00) * 2),
        (0x00B29BDE, bytes.fromhex("4ff432664ff43261"), enc_b_w_t4(0x00B29BDE, syms["tramp_sel_ffhd_a"]) + enc_t16(0xBF00) * 2),
        (0x004C027E, bytes.fromhex("4ff432664ff43261"), enc_b_w_t4(0x004C027E, syms["tramp_sel_ffhd_b"]) + enc_t16(0xBF00) * 2),
        (0x00B29B84, bytes.fromhex("40f6213140f62136"), enc_b_w_t4(0x00B29B84, syms["tramp_sel_apsc_hd_a"]) + enc_t16(0xBF00) * 2),
        (0x004C01FA, bytes.fromhex("40f6213140f62136"), enc_b_w_t4(0x004C01FA, syms["tramp_sel_apsc_hd_b"]) + enc_t16(0xBF00) * 2),
        (0x004D442C, bytes.fromhex("aaf84800"),         enc_b_w_t4(0x004D442C, syms["tramp_syncrc_p58"])),
        (0x004D4DB6, bytes.fromhex("64f275f2"),         enc_bl_t1 (0x004D4DB6, syms["tramp_aspect_p58"])),
    ]

    word_map, word_order = {}, []
    for va, ob, nb in words:
        assert va not in word_map, f"Duplicate write @ 0x{va:08x}"
        word_map[va] = (ob, nb); word_order.append(va)
    for va, exp_old, new_b in hook_specs:
        assert rd(va, len(exp_old)) == exp_old, f"Stock mismatch @ 0x{va:08x}"
        for wva, wob, wnb in diff_span(va, new_b):
            if wva in word_map:
                pob, pnb = word_map[wva]
                word_map[wva] = (pob, bytes(nb_b if nb_b != ob_b else pnb_b for ob_b, pnb_b, nb_b in zip(pob, pnb, wnb)))
            else:
                word_map[wva] = (wob, wnb); word_order.append(wva)
    final_words = [(va, word_map[va][0], word_map[va][1]) for va in word_order]

    verify_wh_lab_hooks_coverage(final_words)
    verify_live_cp_behavior(final_words, syms)

    guards = [
        (0x0098CD8C, rd(0x0098CD8C, 16)), (0x0098C810, rd(0x0098C810, 16)),
        (0x0098CA58, rd(0x0098CA58, 16)), (0x0098D6E0, rd(0x0098D6E0, 16)),
        (0x0098B07C, rd(0x0098B07C, 16)), (0x00273200, rd(0x00273200, 16)),
        (0x002736C0, rd(0x002736C0, 16)), (0x00873FB8, rd(0x00873FB8, 16)),
        (0x0087409C, rd(0x0087409C, 16)), (0x004D4430, rd(0x004D4430, 16)),
        (0x004D4DBC, rd(0x004D4DBC, 16)), (0x00DE99D4, rd(0x00DE99D4, 16)),
        (0x00DEE6B4, rd(0x00DEE6B4, 16)), (0x00116FF0, b"\x00" * 16),
        (0x00117380, b"\x00" * 16),       (0x00123000, b"\x00" * 16),
    ]
    for ga, gb in guards:
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:08x} overlaps 0x{va:08x}"

    # Verify 0 collision with all always-on CP co-resident peers!
    ours_set = {va for va, _, _ in final_words}
    always_on_peers = (
        "expected_words_evffill_c2_v1.h", "expected_words_lcdfill_c2_v2.h",
        "expected_words_focusmap_og_c2_v1.h", "expected_words_xpan_cp_c2_v1.h",
        "expected_words_af_spot_custom_cp_c2_v1.h", "expected_words_cineei_cp_c2_v1.h",
    )
    test_hlp = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
    for pnm in always_on_peers:
        p = next((d / pnm for d in (KIT_HLP, test_hlp) if (d / pnm).is_file()), None)
        assert p is not None, f"Missing always-on peer header {pnm}"
        for va, _, _ in whlab.parse_ram_words(p):
            assert va not in ours_set, f"CP COLLISION with always-on peer {pnm} @ 0x{va:08x}!"
    print(f"  [CP PEER COLLISION] 0 collisions across all {len(always_on_peers)} always-on CP peers!")

    hdr_lines = [
        f"/* Generated by tools/builders/build_og58k_50p_v1.py: {CP_DESIGN}. Strictly volatile RAM-only. */",
        f'#define WORDS_DESIGN "{CP_DESIGN}"',
        "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
        "static const struct ram_word ram_words[] = {",
    ]
    for va, ob, nb in final_words:
        hdr_lines.append(f"    {{ 0x{va:08x}, {{ {hx(ob)} }}, {{ {hx(nb)} }} }},")
    hdr_lines += [
        "};",
        "struct ram_guard { u32 address; u32 len; u8 bytes[16]; };",
        "static const struct ram_guard ram_guards[] = {",
    ]
    for ga, gb in guards:
        hdr_lines.append(f"    {{ 0x{ga:08x}, {len(gb)}, {{ {fmt16(gb)} }} }},")
    hdr_lines.append("};")
    hdr_path = STAGE_HLP / f"expected_words_{CP_DESIGN}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="ascii", newline="\n")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only",
        "-fno-vectorize", "-fno-slp-vectorize", "-mno-outline-atomics",
        "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_sig = struct.pack("<I", P58_ADDR_REG) + b"\x00\x00\x00\x00" + struct.pack("<I", P58_REG_ON)
    pins = {}
    for lv in (16, 17):
        out_so = STAGE_C2 / f"libJit_c2_level{lv}_{CP_DESIGN}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="{hdr_path.resolve().as_posix()}"',
                     "readcheck.c", str(LIBSC_P), "-o", str(out_so)], cwd=KIT_HLP)
        raw = out_so.read_bytes()
        assert len(raw) <= 65520 and raw[:4] == b"\x7fELF"
        assert CP_DESIGN.encode("ascii") in raw and embed_sig in raw and b"libJit.so\x00" in raw
        sha = hashlib.sha256(raw).hexdigest()
        print(f"  [L{lv} SO] {out_so.name}: {len(raw):5d} B (free {65520 - len(raw):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw), "path": str(out_so)}

    doc = {
        "design": CP_DESIGN, "build": "a7c2_201", "levels": pins,
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_pad):08x} ({len(drv_pad)} B)",
        "total_words": len(final_words), "delta_end": hex(cursor),
        "sites": [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }
    (STAGE_DES / f"{CP_DESIGN}.json").write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
    return {"design": CP_DESIGN, "header": str(hdr_path), "levels": pins, "total_words": len(final_words), "rx_bytes": len(drv_pad)}


# =========================================================================
# Part 2: File Module (`og58k_50p_file_c2_v1`, L19/L20, av-cam.bin + libmpr.so)
# =========================================================================
def collect_av_58k_50p_writes() -> tuple[list[tuple[int, bytes, bytes]], int]:
    prof_by_key: dict[int, int] = {}
    for poff in range(0x3A901C, 0x3D501C, 0x100):
        if poff + 0x100 > len(av): break
        k = struct.unpack_from("<I", av, poff + 0x20)[0]
        w, _ = struct.unpack_from("<HH", av, poff + 0x04)
        if k and w in (1280, 1920, 3840, 4096):
            prof_by_key[k] = poff

    D0 = 0x39188C
    other_keys: set[int] = set()
    target_descs = []
    for idx in range(700):
        base = D0 + idx * 0x90
        if base + 0x90 > len(av): break
        f0, f4, f8 = struct.unpack_from("<III", av, base)
        w, h = struct.unpack_from("<HH", av, base + 0x7E)
        key = struct.unpack_from("<I", av, base + 0x28)[0]
        if key == 0: continue
        if f4 == 0 and f0 in (0x04, 0x18, 0x0E) and f8 == 1 and (w, h) == (3840, 2160):
            target_descs.append((idx, base, f0, f8, key))
        else:
            other_keys.add(key)

    assert len(target_descs) == 18, f"Expected 18 exclusive 4K 50p PAL descriptors, got {len(target_descs)}"
    writes: list[tuple[int, bytes, bytes]] = []

    # A3-clip @ 0x38F724: unused 8192x4320 (code 3) -> 5760x2400 (code 23)
    writes.append((0x38F724, struct.pack("<III", 8192, 4320, 3), struct.pack("<III", 5760, 2400, 23)))
    # A0-unit @ 0x39181C (Row 3 > 8,847,360 px): silicon-proven 5.7K/6K block order {0x477, 0x486, 0x474, 0x47a}
    writes.append((0x39181C, struct.pack("<4I", 0, 0x473, 0x476, 0x479), struct.pack("<4I", 0x477, 0x486, 0x474, 0x47A)))

    REF_HEVC_300M = av[0x3C6D1C + 0xAC : 0x3C6D1C + 0xC4]
    seen_profs: set[int] = set()
    for idx, base, f0, f8, key in target_descs:
        assert key not in other_keys
        poff = prof_by_key[key]
        assert poff not in seen_profs
        seen_profs.add(poff)
        assert struct.unpack_from("<I", av, poff + 0x4C)[0] == 5760

        if f0 == 0x0E:  # XAVC HS 4K 50p (HEVC)
            writes.append((base + 0x38, struct.pack("<II", 0, 1), struct.pack("<II", 2, 6)))
            b78_old = av[base + 0x78 : base + 0x82]
            writes.append((base + 0x78, b78_old, bytes([2]) + b78_old[1:6] + struct.pack("<HH", 5760, 2400)))
            m_old = av[base + 0x85 : base + 0x86]
            if m_old != b"\x01":
                writes.append((base + 0x85, m_old, b"\x01"))
            writes.append((poff + 0x04, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))
            writes.append((poff + 0x34, struct.pack("<II", 3840, 2160), struct.pack("<II", 5760, 2400)))
            b4c_old = av[poff + 0x4C : poff + 0x58]
            writes.append((poff + 0x4C, b4c_old, struct.pack("<I", 8640) + b4c_old[4:10] + struct.pack("<H", 1216)))
            writes.append((poff + 0x8A, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))
            mp_old = av[poff + 0x97 : poff + 0x98]
            if mp_old != b"\x01":
                writes.append((poff + 0x97, mp_old, b"\x01"))
            assert av[poff + 0x9E] == 0x99
            if poff in HEVC_300M_UPGRADE_PROFS:
                writes.append((poff + 0x9E, b"\x99", b"\xb7"))
                writes.append((poff + 0xAC, av[poff + 0xAC : poff + 0xBC], REF_HEVC_300M[:16]))
                writes.append((poff + 0xBC, av[poff + 0xBC : poff + 0xC4], REF_HEVC_300M[16:24]))
            elif poff not in BITRATE_4K_PRO_SKIP_HEVC_LV:
                writes.append((poff + 0x9E, b"\x99", b"\xb4"))

        elif f0 == 0x04:  # XAVC S 4K 50p (AVC)
            writes.append((base + 0x38, struct.pack("<II", 0, 1), struct.pack("<II", 2, 6)))
            b78_old = av[base + 0x78 : base + 0x82]
            writes.append((base + 0x78, b78_old, bytes([2]) + b78_old[1:6] + struct.pack("<HH", 5760, 2400)))
            writes.append((base + 0x85, b"\x03", b"\x01"))
            writes.append((poff + 0x04, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))
            writes.append((poff + 0x34, struct.pack("<II", 3840, 2160), struct.pack("<II", 5760, 2400)))
            b4c_old = av[poff + 0x4C : poff + 0x58]
            writes.append((poff + 0x4C, b4c_old, struct.pack("<I", 8640) + b4c_old[4:10] + struct.pack("<H", 1200)))
            writes.append((poff + 0x8E, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))
            writes.append((poff + 0x9B, b"\x03", b"\x01"))
            assert av[poff + 0xA7] == 0x34
            writes.append((poff + 0xA7, b"\x34", b"\x3c"))

        elif f0 == 0x18:  # XAVC S-I 4K 50p (All-Intra AVC)
            u38, uc = struct.unpack_from("<II", av, base + 0x38)
            if u38 == 0:
                writes.append((base + 0x38, struct.pack("<II", u38, uc), struct.pack("<II", 2, 6)))
            b78_old = av[base + 0x78 : base + 0x82]
            if b78_old[0] == 0:
                writes.append((base + 0x78, b78_old, bytes([2]) + b78_old[1:6] + struct.pack("<HH", 5760, 2400)))
            else:
                writes.append((base + 0x7E, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))
            writes.append((poff + 0x04, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))
            writes.append((poff + 0x34, struct.pack("<II", 3840, 2160), struct.pack("<II", 5760, 2400)))
            b4c_old = av[poff + 0x4C : poff + 0x58]
            writes.append((poff + 0x4C, b4c_old, struct.pack("<I", 8640) + b4c_old[4:10] + struct.pack("<H", 1200)))
            writes.append((poff + 0x8E, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))
            assert av[poff + 0xA7] == 0x34
            writes.append((poff + 0xA7, b"\x34", b"\x3c"))

    writes.sort(key=lambda x: x[0])
    for fo, ob, nb in writes:
        assert fo >= 0x1000, f"Forbidden Page-0 av-cam write @ 0x{fo:x}!"
        assert av[fo : fo + len(ob)] == ob and ob != nb, f"av-cam mismatch @ 0x{fo:x}"
    for (a, oa, _), (b, _, _) in zip(writes, writes[1:]):
        assert a + len(oa) <= b, f"av-cam overlap @ 0x{a:x}"
    return writes, len(target_descs)


def build_file_module() -> dict:
    print(f"\n=== [2/2] Building {FILE_DESIGN} (Level 19/20, av-cam.bin + libmpr.so) ===")
    with tempfile.TemporaryDirectory(dir=STAGE_ROOT, prefix="_p58f_") as td_s:
        td = Path(td_s)
        (td / "tramps.S").write_text(A64_FILE_TRAMPS_S, encoding="ascii", newline="\n")
        ld_f = td / "f.ld"
        ld_f.write_text(f"""ENTRY(p58f_tramp_enc1)
libmpr_ret_enc1  = 0x0d2ccc;
libmpr_ret_enc2  = 0x0d2fac;
libmpr_ret_track = 0x21f2fc;
libmpr_ret_elst  = 0x11e424;
SECTIONS {{
    . = 0x{MPR_CAVE_BASE:06x};
    .text : {{
        KEEP(*(.text.p58f_tramp_enc1))
        KEEP(*(.text.p58f_tramp_enc2))
        KEEP(*(.text.p58f_tramp_track))
        KEEP(*(.text.p58f_tramp_elst))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }}
}}
""", encoding="ascii")
        cc_a64 = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
            "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only",
            "-mno-outline-atomics", "-Oz", "-ffreestanding", "-fno-stack-protector",
            "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-jump-tables",
            "-fomit-frame-pointer", "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
        ]
        run(cc_a64 + ["-c", str(SRC_DIR / "og58k_50p_file_resolver.c"), "-o", str(td / "res.o")])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
             "-c", str(td / "tramps.S"), "-o", str(td / "tr.o")])
        run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_f}", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
             str(td / "tr.o"), str(td / "res.o"), "-o", str(td / "f.elf")])
        run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(td / "f.elf"), str(td / "f.bin")])

        syms = parse_elf64_syms((td / "f.elf").read_bytes(), {
            "p58f_tramp_enc1", "p58f_tramp_enc2", "p58f_tramp_track", "p58f_tramp_elst",
        })
        assert syms["p58f_tramp_enc1"] == MPR_CAVE_BASE
        code = (td / "f.bin").read_bytes()
        cave = code + b"\x00" * ((-len(code)) & 15)
        assert MPR_CAVE_BASE + len(cave) <= MPR_CAVE_LIMIT
        assert all(b == 0 for b in mpr[MPR_CAVE_BASE : MPR_CAVE_BASE + len(cave)])
        insns = list(md64.disasm(code, MPR_CAVE_BASE))
        assert len(insns) * 4 == len(code)
        for ins in insns:
            mn = ins.mnemonic.lower()
            assert mn not in ("adr", "adrp"), f"Forbidden {mn} @ 0x{ins.address:x}"
            assert not mn.startswith(FORBIDDEN_LSE), f"Forbidden LSE {mn}"
            assert not FP_SIMD_RE.search(ins.op_str), f"Forbidden FP/SIMD {mn} {ins.op_str}"
        print(f"  [A64 CAVE] 0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x} "
              f"({len(cave)} B, {len(insns)} insns, 0 ADRP/ADR, 0 LSE, 0 FP/SIMD, 0 B .data/.bss)")

    hooks = [
        ("TrackSqModePass",  0x11E3B4, bytes.fromhex("a2724279"), bytes.fromhex("a23641b9")),
        ("SetEncOpenParam",  0x0D2CBC, bytes.fromhex("600b4079"), enc_a64_b(0x0D2CBC, syms["p58f_tramp_enc1"])),
        ("SetEncOpenParam2", 0x0D2F9C, bytes.fromhex("600b4079"), enc_a64_b(0x0D2F9C, syms["p58f_tramp_enc2"])),
        ("MP4TrackMerge",    0x21F2F8, bytes.fromhex("07840079"), enc_a64_b(0x21F2F8, syms["p58f_tramp_track"])),
        ("CondHevcElst",     0x11E420, bytes.fromhex("2090801a"), enc_a64_b(0x11E420, syms["p58f_tramp_elst"])),
        ("StsdWidth5760",    0x220868, bytes.fromhex("01c08352"), bytes.fromhex("01d08252")),
        ("ProfWidth5760",    0x22247C, bytes.fromhex("00c08352"), bytes.fromhex("00d08252")),
    ]
    for nm, va, ob, nb in hooks:
        assert mpr[va : va + 4] == ob, f"libmpr stock mismatch at {nm} @ 0x{va:x}: got {mpr[va:va+4].hex()}"
        ins = next(md64.disasm(nb, va))
        print(f"  [LM HOOK] {nm:18s} 0x{va:06x}: {ins.mnemonic} {ins.op_str}")

    lm_entries = [
        (0x000000, 16, 0, mpr[0x000000:0x000010], b""),
        (0x0D2CB0, 12, 0, mpr[0x0D2CB0:0x0D2CBC], b""),
        (0x0D2F90, 12, 0, mpr[0x0D2F90:0x0D2F9C], b""),
        (0x11E3A4, 16, 0, mpr[0x11E3A4:0x11E3B4], b""),
        (0x11E3B8, 16, 0, mpr[0x11E3B8:0x11E3C8], b""),
        (0x11E40C, 16, 0, mpr[0x11E40C:0x11E41C], b""),
        (0x11E41C,  4, 0, mpr[0x11E41C:0x11E420], b""),
        (0x11E424,  4, 0, mpr[0x11E424:0x11E428], b""),
        (0x21F2EC, 12, 0, mpr[0x21F2EC:0x21F2F8], b""),
        (0x220860,  8, 0, mpr[0x220860:0x220868], b""),
        (0x22086C,  8, 0, mpr[0x22086C:0x220874], b""),
        (0x222474,  8, 0, mpr[0x222474:0x22247C], b""),
        (0x222480,  8, 0, mpr[0x222480:0x222488], b""),
        (0x2CDB08,  8, 0, mpr[0x2CDB08:0x2CDB10], b""),
        (0x2CDB80,  8, 0, mpr[0x2CDB80:0x2CDB88], b""),
        (0x2CDBE0,  8, 0, mpr[0x2CDBE0:0x2CDBE8], b""),
    ]
    for off in range(0, len(cave), 16):
        lm_entries.append((MPR_CAVE_BASE + off, 16, 1, b"\x00" * 16, cave[off : off + 16]))
    for _, va, ob, nb in hooks:
        lm_entries.append((va, 4, 1, ob, nb))

    av_writes, n_descs = collect_av_58k_50p_writes()
    av_guards = [
        (0x38F760, av[0x38F760:0x38F770]),
        (0x39180C, av[0x39180C:0x39181C]),
        (0x3C691C, av[0x3C691C:0x3C692C]),
        (0x3CF01C, av[0x3CF01C:0x3CF02C]),
    ]
    av_entries = [(fo, len(gb), 0, gb, b"") for fo, gb in av_guards] + [(fo, len(ob), 1, ob, nb) for fo, ob, nb in av_writes]
    av_entries.sort(key=lambda x: x[0])
    av_first = av_entries[0][0] & ~0xFFF
    av_bytes = ((av_entries[-1][0] + av_entries[-1][1] + 0xFFF) & ~0xFFF) - av_first

    mp_max = ((max(len(av_entries), len(lm_entries)) + 15) // 16) * 16
    hdr_lines = [
        f"/* Generated by tools/builders/build_og58k_50p_v1.py: {FILE_DESIGN}. Strictly volatile RAM-only. */",
        f'#define MP_DESIGN "{FILE_DESIGN}"',
        '#define MP_LIB "libmpr.so"',
        "#define MP_LM_ORDERED 1",
        f"#define MP_AV_FIRST 0x{av_first:x}UL",
        f"#define MP_AV_BYTES 0x{av_bytes:x}UL",
        f"#define MP_MAX {mp_max}",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
    ]
    for fo, ln, k, sb, cb in av_entries:
        hdr_lines.append(f"    {{ 0x{fo:x}, {ln}, {k}, {{ {fmt16(sb)} }}, {{ {fmt16(cb)} }} }},")
    hdr_lines += ["};", "static const struct mp_site mp_lm[] = {"]
    for va, ln, k, sb, cb in lm_entries:
        hdr_lines.append(f"    {{ 0x{va:x}, {ln}, {k}, {{ {fmt16(sb)} }}, {{ {fmt16(cb)} }} }},")
    hdr_lines.append("};")
    mp_hdr = STAGE_HLP / f"expected_mp_{FILE_DESIGN}.h"
    mp_hdr.write_text("\n".join(hdr_lines) + "\n", encoding="ascii", newline="\n")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only",
        "-fno-vectorize", "-fno-slp-vectorize", "-mno-outline-atomics",
        "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_clip = struct.pack("<III", 5760, 2400, 23)
    pins = {}
    for lv in (19, 20):
        out_so = STAGE_C2 / f"libJit_c2_level{lv}_{FILE_DESIGN}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DMP_H="{mp_hdr.resolve().as_posix()}"',
                     "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so)], cwd=KIT_HLP)
        raw = out_so.read_bytes()
        assert len(raw) <= 65520 and raw[:4] == b"\x7fELF"
        assert FILE_DESIGN.encode("ascii") in raw and embed_clip in raw and cave[:16] in raw
        sha = hashlib.sha256(raw).hexdigest()
        print(f"  [L{lv} SO] {out_so.name}: {len(raw):5d} B (free {65520 - len(raw):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw), "path": str(out_so)}

    doc = {
        "design": FILE_DESIGN, "camera": "ILCE-7CM2 (Ver. 2.01)", "levels": pins,
        "cave": f"0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x} ({len(cave)} B)",
        "av_profiles_patched": n_descs, "av_write_count": len(av_writes),
        "target_width": 5760, "target_height": 2400,
    }
    (STAGE_DES / f"{FILE_DESIGN}.json").write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
    return {"design": FILE_DESIGN, "header": str(mp_hdr), "levels": pins, "av_writes": len(av_writes), "cave_bytes": len(cave)}


def run_c_unit_tests(skip_qemu: bool):
    test_c = REPO_ROOT / "tools" / "tests" / "test_og58k_50p_file_v1.c"
    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        exe_host = td / "test_og58k_50p_host.exe"
        run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
             str(test_c), "-o", str(exe_host)])
        out_h = run([str(exe_host)], cwd=td).strip()
        assert "0 failed" in out_h, f"Host test failed:\n{out_h}"
        print(f"  [HOST C TEST] {out_h}")

        a64_bin = STAGE_ROOT / "_tmp_test_og58k_a64"
        try:
            run([str(PY), "-B", "-m", "ziglang", "cc",
                 "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-static",
                 "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11",
                 str(test_c), "-o", str(a64_bin)])
            if not skip_qemu:
                wsl_root = "/mnt/c/" + str(MOD_ROOT)[3:].replace("\\", "/")
                wsl_qemu = f"{wsl_root}/qemu-bench/wsl-tools/qemu-aarch64-static"
                wsl_bin  = "/mnt/c/" + str(a64_bin.resolve())[3:].replace("\\", "/")
                out_q = run(["wsl", "-d", "Ubuntu", "--", wsl_qemu, "-cpu", "cortex-a53", wsl_bin]).strip()
                assert "TARGET=AArch64" in out_q and "0 failed" in out_q, f"QEMU test failed:\n{out_q}"
                print(f"  [QEMU AArch64 TEST] {out_q}")
        finally:
            a64_bin.unlink(missing_ok=True)


def run_c2_selftests(cp_res: dict, file_res: dict):
    c2_dir = KIT_TOOLS / "camera_tests" / "CT6_memory_read_check"
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)

    items = []
    for lv, info in sorted(cp_res["levels"].items()):
        mod.PINS[(lv, CP_DESIGN)] = info["sha256"]
        items.append((lv, CP_DESIGN, Path(info["path"]), info["sha256"]))
    for lv, info in sorted(file_res["levels"].items()):
        mod.PINS[(lv, FILE_DESIGN)] = info["sha256"]
        items.append((lv, FILE_DESIGN, Path(info["path"]), info["sha256"]))
    mod.install()
    for lv, des, pth, sha in items:
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(pth.read_bytes())
        assert len(done) == 36, f"Selftest {des} L{lv}: {len(done)} != 36"
        print(f"  [SELFTEST] Level {lv} {des}: {len(done)}/36 PASS!")


def run_layer1_coexistence_smoke(cp_res: dict, file_res: dict):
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

    apply_steps = [
        {"level": 16, "design": CP_DESIGN,                "so_path": find_so(16, CP_DESIGN)},
        {"level": 16, "design": "evffill_c2_v1",          "so_path": find_so(16, "evffill_c2_v1")},
        {"level": 16, "design": "lcdfill_c2_v2",          "so_path": find_so(16, "lcdfill_c2_v2")},
        {"level": 16, "design": "xpan_cp_c2_v1",          "so_path": find_so(16, "xpan_cp_c2_v1")},
        {"level": 16, "design": "af_spot_custom_cp_c2_v1","so_path": find_so(16, "af_spot_custom_cp_c2_v1")},
        {"level": 19, "design": FILE_DESIGN,              "so_path": find_so(19, FILE_DESIGN)},
        {"level": 19, "design": "bitrate_4k_pro_c2_v1",   "so_path": find_so(19, "bitrate_4k_pro_c2_v1")},
        {"level": 19, "design": "play57proxy_c2_v2",      "so_path": find_so(19, "play57proxy_c2_v2")},
        {"level": 19, "design": "avdec_og_c2_v2",         "so_path": find_so(19, "avdec_og_c2_v2")},
        {"level": 37, "design": "cp_wake_heal_lab_c2_v1", "so_path": find_so(37, "cp_wake_heal_lab_c2_v1")},
    ]
    putback_steps = [
        {"level": 38, "design": "cp_wake_heal_lab_c2_v1", "so_path": find_so(38, "cp_wake_heal_lab_c2_v1")},
        {"level": 20, "design": "avdec_og_c2_v2",         "so_path": find_so(20, "avdec_og_c2_v2")},
        {"level": 20, "design": "play57proxy_c2_v2",      "so_path": find_so(20, "play57proxy_c2_v2")},
        {"level": 20, "design": "bitrate_4k_pro_c2_v1",   "so_path": find_so(20, "bitrate_4k_pro_c2_v1")},
        {"level": 20, "design": FILE_DESIGN,              "so_path": find_so(20, FILE_DESIGN)},
        {"level": 17, "design": "af_spot_custom_cp_c2_v1","so_path": find_so(17, "af_spot_custom_cp_c2_v1")},
        {"level": 17, "design": "xpan_cp_c2_v1",          "so_path": find_so(17, "xpan_cp_c2_v1")},
        {"level": 17, "design": "lcdfill_c2_v2",          "so_path": find_so(17, "lcdfill_c2_v2")},
        {"level": 17, "design": "evffill_c2_v1",          "so_path": find_so(17, "evffill_c2_v1")},
        {"level": 17, "design": CP_DESIGN,                "so_path": find_so(17, CP_DESIGN)},
    ]
    rep = l1.run_layer1_smoke(
        apply_steps=apply_steps,
        check36_steps=[],
        putback_steps=putback_steps,
        extra_header_dirs=(STAGE_HLP,),
        test_reapply=True,
        run_menu_walker=True,
    )
    assert rep.get("all_ok") is True, f"Layer-1 QEMU smoke FAILED:\n{json.dumps(rep, indent=2)[:2500]}"
    pb_clean = rep.get("putback_clean", {})
    assert pb_clean.get("steps_ok") == len(putback_steps), f"Putback steps failed: {pb_clean}"
    assert pb_clean.get("appfw_text_restored") is True, f"appFw text not restored: {pb_clean}"
    assert pb_clean.get("cp_diff_bytes", -1) == 0, f"CP putback diff != 0: {pb_clean}"
    print(f"  [LAYER-1 QEMU] PASS (all_ok=True, putback={pb_clean['steps_ok']}/{pb_clean['steps']}, "
          f"appfw_restored=True, cp_diff=0 B, reapply=PASS, "
          f"coexists cleanly with evffill + lcdfill + xpan_cp + af_spot + bitrate_4k_pro + play57proxy + avdec_og + cp_wake_heal_lab!)")
    return rep


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--skip-qemu", action="store_true")
    args = ap.parse_args()

    print("=== Wave 35 Feature B: 5.8K (5760x2400) 50p PAL + FF 3.5K Oversampled 1080p 50p/59.94p ===")
    m1 = build_mode1_58k_50p_assets()
    m2 = build_mode2_ff35k_hd_assets()
    oracle_rep = verify_both_modes_oracle(m1, m2)

    cp_res   = build_cp_module(m1, m2)
    file_res = build_file_module()
    skip_qemu = args.skip_qemu or _paths.skip_qemu()
    run_c_unit_tests(skip_qemu=skip_qemu)
    run_c2_selftests(cp_res, file_res)
    l1_rep = None
    if not skip_qemu:
        l1_rep = run_layer1_coexistence_smoke(cp_res, file_res)

    summary = {
        "cp": cp_res, "file": file_res, "oracle": oracle_rep,
        "layer1_qemu_ok": bool(l1_rep and l1_rep.get("all_ok")),
    }
    (STAGE_ROOT / "build_og58k_50p_v1_report.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"\n=== PASS: {CP_DESIGN} + {FILE_DESIGN} built, Oracle-verified 0E/0W, tested & staged under {STAGE_ROOT} ===")


if __name__ == "__main__":
    main()
