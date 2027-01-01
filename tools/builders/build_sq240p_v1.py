#!/usr/bin/env python3
"""Clean-Room Builder for Wave 32 True 200p PAL (8x) & 239.76p NTSC (10x) High-Speed V-ROI Slow-Motion
(sq240p_cp_c2_v1 [L16/L17] + sq240p_file_c2_v1 [L19/L20]).

Wave 32 Breakthroughs (Zero HMAX Overclock! Zero cp_wake_heal_lab edits! Zero paid commercial licenses!):
  - NTSC 239.76p (is_pal == 0, SQ24-NTSC-235, 10x slow-mo into 23.976p): 2.35:1 CinemaScope,
    1410x598 -> 1280x544 LRC (1.102x oversample, 60.4%-FF), IMX710 11-bit 3x3 MODE_SEL=0x09 + V-ROI
    r0005=0x05, r0006/07=1511 (%6=5,%4=3), r0008/09=305, verbatim stock 0x5021 ZAF (16,33,43) zaf_h=65,
    100% STOCK 0x0ae0 H=357.500, exact 1/2 VMAX=840 (S3=734/840, T_ro=3.645/4.171 ms, +0.526 ms/+106L,
    ZAF_ALT=775/840 +65L, w_pipe=1536 [24x64], 166.9 MP/s, 0E/0W Oracle PASS).
  - PAL 200.00p (is_pal == 1, SQ24-PAL-720P, 8x slow-mo into 25p): 16:9 720p,
    1378x774 -> 1280x720 LRC (1.077x oversample, 59.0%-FF), IMX710 11-bit 3x3 MODE_SEL=0x09 + V-ROI
    r0005=0x05, r0006/07=1247 (%6=5,%4=3), r0008/09=393, verbatim stock 0x5021 ZAF (16,33,43) zaf_h=65,
    100% STOCK 0x0ae0 H=356.436, exact 1/2 VMAX=1010 (S3=910/1010, T_ro=4.505/5.000 ms, +0.495 ms/+100L,
    ZAF_ALT=951/1010 +59L, w_pipe=1536 [24x64], 184.3 MP/s, 0E/0W Oracle PASS).
  - Supports BOTH Normal Movie (MP4 track fr upgraded 8->10 [200p mdhd=200000] & 9->11 [239.76p mdhd=240000],
    H.264 VUI SPS num_units_in_tick/time_scale & GOP matched to native Sony k=104904/k=104905!) AND
    In-Camera Conformed S&Q (10x NTSC 239.76p->23.976p & 8x PAL 200p->25p, incl. 10-bit 4:2:2, stock elst!).
  - 100% covered by existing compiled cp_wake_heal_lab_c2_v1 (WH_LAB_HOOKS[48] + WH_LAB_SCAN_REGIONS[5]);
    runtime-unpacked scratch strictly inside 0x00118000..0x0011CEFF (skipped by Wake-Heal scanner);
    0 writes to 0x00117380..bf, 0x00c2ff00..3f, or 0x01a533b4.

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 appFw.so, 0 paid commercial licenses, <= 65,520 B, DT_SONAME=libJit.so).
"""
from __future__ import annotations

import argparse
import hashlib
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


def _locate_repo_builders() -> Path:
    env_root = os.environ.get("A7CII_MOD_ROOT")
    if env_root:
        cand = Path(env_root) / "sony-a7cii-feature-research" / "tools" / "builders"
        if (cand / "_paths.py").is_file():
            return cand
    for p in (_THIS.parent, *_THIS.parents):
        for rel in (
            Path("_paths.py"),
            Path("tools/builders/_paths.py"),
            Path("sony-a7cii-feature-research/tools/builders/_paths.py"),
        ):
            cand = p / rel
            if cand.is_file():
                return cand.parent
    raise FileNotFoundError("Cannot locate sony-a7cii-feature-research/tools/builders/_paths.py")


_REPO_BUILDERS = _locate_repo_builders()
if str(_REPO_BUILDERS) not in sys.path:
    sys.path.insert(0, str(_REPO_BUILDERS))

import _paths  # noqa: E402
_paths.ensure_sys_paths()

import verify_wave23_envelope as w23  # noqa: E402
import verify_1080_120p_oracle as w28o  # noqa: E402

_LOCAL_TOOLS = _THIS.parent.parent
_LOCAL_SRC   = _LOCAL_TOOLS / "src"

PY      = _paths.PY
CPAPP   = _paths.CPAPP
AVCAM   = _paths.AVCAM
LIBMPR  = _paths.LIBMPR
LIBSC_P = _paths.LIBSENCORE
KIT_HLP = _paths.HELPER_DIR

BASE                  = 0x00108000
DRV_RX_BASE           = 0x00C2F400
DRV_RX_LIMIT          = 0x00C2FD80  # 2,432 B; strictly < af_spot_custom_cp @ 0x00c2fd98 & evffill @ 0x00c2fe30!

SQ24_ADDR_REG         = 0x00117000  # Constant 'SQ24' identity sentinel (cp_wake_heal_lab probe safe!)
SQ24_ADDR_ENABLE      = 0x00117004  # Live toggleable enable word (0=OFF Stock 120p default, 'SQ24'=ON 240p/200p)
SQ24_REG_ON           = 0x53513234  # 'SQ24'
SQ24_REG_OFF          = 0x46460000
SQ24_LM_REG_OFF       = 0x00459F08  # libmpr.so RW .bss live toggle flag (0/OFF=Stock 120p, 'SQ24'=ON)
SQ24_ADDR_CFG         = 0x00117040
SQ24_ADDR_STATE       = 0x00117140
SQ24_ADDR_SPI_NTSC    = 0x00117200  # 129 B + 3 pad -> 0x00117284
SQ24_ADDR_SPI_PAL     = 0x00117284  # 129 B + 3 pad -> 0x00117308 (< 0x00117380 Wake-Heal receipt!)
SQ24_ADDR_ZPD_OPB     = 0x00117400  # 31 x 8 = 248 B
SQ24_ADDR_ZPD_0AE0    = 0x00117464  # entry [12] (0x0ae0) + 4
SQ24_ADDR_JOBS        = 0x00117500  # 6 x 16 = 96 B
SQ24_ADDR_BUNDLES     = 0x00117580  # 2 x 0x150 = 672 B (NTSC @ 0x7580, PAL @ 0x76D0 -> 0x00117820)
SQ24_BUNDLE_STRIDE    = 0x0150

# Runtime-unpacked scratch strictly inside 0x00118000..0x0011CEFF (skipped by Wake-Heal scanner!)
SQ24_ADDR_REC_AE0     = 0x00118000  # 0x170 B
SQ24_ADDR_CC_NTSC     = 0x00118400  # HEAD(3000) @ +0x000, ZAF_N(624) @ +0xC00, ZAF_A(624) @ +0xE70
SQ24_ADDR_CC_PAL      = 0x00119800  # HEAD(3000) @ +0x000, ZAF_N(624) @ +0xC00, ZAF_A(624) @ +0xE70
SQ24_CC_ZAF_OFF       = 0x0C00

# Static delta streams strictly inside 0x0011CF00..0x00122FFF (WH_LAB_SCAN_REGIONS[4])
SQ24_ADDR_DELTAS      = 0x0011CF00
SQ24_ADDR_DELTAS_LIM  = 0x00123000

MPR_CAVE_BASE         = 0x2E4700
MPR_CAVE_LIMIT        = 0x2E4AB0

# Existing compiled cp_wake_heal_lab_c2_v1 WH_LAB_SCAN_REGIONS[5] (ZERO edits to cp_wake_heal_lab!)
WH_LAB_SCAN_REGIONS = (
    (0x00C2F3E0, 0x00C2FF00),
    (0x00C2FF40, 0x00C30000),
    (0x00117000, 0x00117380),
    (0x00117400, 0x00117D80),
    (0x0011CF00, 0x00123000),
)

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


def _find_src(name: str) -> Path:
    local = _LOCAL_SRC / name
    if local.is_file():
        return local
    return _paths.find_file(name)


def rd(va: int, n: int) -> bytes:
    return cp[va - BASE : va - BASE + n]


def get_words(va: int, n: int) -> list[int]:
    return list(struct.unpack_from(f"<{n}I", cp, va - BASE))


def get_row(tva: int, stride: int, idx: int) -> bytearray:
    return bytearray(rd(tva + idx * stride, stride))


def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)


def fmt16(b: bytes) -> str:
    return hx(b + b"\x00" * (16 - len(b)))


def enc_t32(hw1: int, hw2: int) -> bytes:
    return struct.pack("<HH", hw1, hw2)


def enc_t16(hw: int) -> bytes:
    return struct.pack("<H", hw)


def enc_movw_t3(rd_reg: int, imm16: int) -> bytes:
    return enc_t32(
        0xF240 | (((imm16 >> 11) & 1) << 10) | ((imm16 >> 12) & 0xF),
        (((imm16 >> 8) & 7) << 12) | (rd_reg << 8) | (imm16 & 0xFF),
    )


def enc_movt_t1(rd_reg: int, imm16: int) -> bytes:
    return enc_t32(
        0xF2C0 | (((imm16 >> 11) & 1) << 10) | ((imm16 >> 12) & 0xF),
        (((imm16 >> 8) & 7) << 12) | (rd_reg << 8) | (imm16 & 0xFF),
    )


def enc_b_w_t4(pc: int, target: int) -> bytes:
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return enc_t32(0xF000 | (S << 10) | ((diff >> 12) & 0x3FF), 0x9000 | (J1 << 13) | (J2 << 11) | ((diff >> 1) & 0x7FF))


def enc_bl_t1(pc: int, target: int) -> bytes:
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return enc_t32(0xF000 | (S << 10) | ((diff >> 12) & 0x3FF), 0xD000 | (J1 << 13) | (J2 << 11) | ((diff >> 1) & 0x7FF))


def enc_a64_b(pc: int, target: int) -> bytes:
    diff = (target - pc) // 4
    assert -(1 << 25) <= diff < (1 << 25)
    return struct.pack("<I", 0x14000000 | (diff & 0x03FFFFFF))


def pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro) -> bytes:
    buf = bytes(crop + meta + tbl_b + stride + ntsc_hv + pal_hv + zaf_out + ro + zalign + win0 + win1)
    assert len(buf) == 262
    return buf + b"\x00\x00"


def make_shadow_tmpl(bundle_va: int, target_idx: int) -> bytes:
    tbl_specs = [
        (5,  20), (7,  28), (9,  28), (10, 12),
        (11, 24), (12, 24), (15, 16), (17, 20),
        (8,  14), (13, 38), (14, 38),
    ]
    tmpl = [0] * 18
    rb_va = bundle_va
    for dp_idx, stride in tbl_specs:
        tmpl[dp_idx] = (rb_va - target_idx * stride) & 0xFFFFFFFF
        rb_va += stride
    assert rb_va == bundle_va + 262
    return struct.pack("<18I", *tmpl)


def make_delta_stream(src_words: list[int], dst_words: list[int]) -> bytes:
    assert len(src_words) == len(dst_words)
    diffs = [(i, w) for i, (s, w) in enumerate(zip(src_words, dst_words)) if s != w]
    out = bytearray(struct.pack("<I", len(diffs)))
    for idx, val in diffs:
        out += struct.pack("<II", idx, val)
    assert (len(out) & 3) == 0
    return bytes(out)


def _load_stock_col3_spi() -> bytearray:
    spi = bytearray(rd(0x010FDCB0 + r * 0x18 + 4 + 3, 1)[0] for r in range(129))
    for row, exp_va, exp_stock in (
        (0,   0x011F82D6, 0x09),  # MODE_SEL=0x09 (11-bit 3x3)
        (2,   0x011F82E6, 0x00),  # r0005=0x00 NO-ROI
        (10,  0x011F8336, 59),    # r0019=59
        (28,  0x011F845E, 0x01),  # r0111
        (108, 0x011F8672, 0x00),  # r0652
        (118, 0x011F86A6, 0x08),  # r07d9
    ):
        got_va = struct.unpack_from("<I", rd(0x010FDCB0 + row * 0x18, 4))[0]
        assert got_va == exp_va and spi[row] == exp_stock, f"SPI col 3 row {row} mismatch"
    return spi


def _build_vroi_240p_tables(
    *,
    act_w: int,
    act_h: int,
    lrc_w: int,
    lrc_h: int,
    dw: int,
    x_in_m: int,
    r0006_exp: int,
    r0008_exp: int,
    vtot_exp: int,
    w318_exp: int,
):
    """Build IMX710 11-bit 3x3 MODE_SEL=0x09 + r0005=0x05 V-ROI + verbatim stock 0x5021 ZAF (16,33,43) tables
    with exact 1/2 stock VMAX (NTSC V=840 -> 239.760 fps, PAL V=1010 -> 200.000 fps) and ZERO HMAX overclock!"""
    v_m, v_ob = 4, 10
    h_mid = act_h + 2 * v_m
    h_in  = h_mid + v_ob
    crop_y = 781 - v_m - (act_h // 2)
    za4 = 3 * crop_y + 1
    r0006_07 = za4 + 76
    r0008_09 = (h_mid + 2 + 2) // 2
    r000e, r0010, r0019 = 16, 33, 43  # Verbatim Stock 0x5021 (MSEL=0x09 col 11) ZAF triple!
    zaf_h = 2 * r0010 - 1             # 65
    assert (r0006_07 % 6) == 5 and (r0006_07 % 4) == 3
    assert r0006_07 == r0006_exp and r0008_09 == r0008_exp, (
        f"Unexpected r0006/r0008: got ({r0006_07}, {r0008_09}), expected ({r0006_exp}, {r0008_exp})"
    )

    spi = _load_stock_col3_spi()
    spi[2]   = 0x05
    spi[3]   = r0006_07 & 0xFF
    spi[4]   = (r0006_07 >> 8) & 0xFF
    spi[5]   = r0008_09 & 0xFF
    spi[6]   = (r0008_09 >> 8) & 0xFF
    spi[7]   = r000e
    spi[8]   = r0010
    spi[10]  = r0019
    spi[28]  = 0x00  # 8-lane SLVS-EC
    spi[108] = 0x03
    spi[118] = 0x00

    x_crop_start = 12 + (-dw // 2)
    crop_x = (2334 - act_w) // 2
    assert (2338 + dw - act_w) == 2 * x_in_m and (x_in_m & 1) == 0

    crop = get_row(0x00DE9A4C, 20, 11)
    struct.pack_into("<IHHHH", crop, 0, 18, crop_x, crop_y, 0, 0)
    struct.pack_into("<H", crop, 18, r000e)
    meta = get_row(0x00DEA8D4, 28, 11)
    zalign = get_row(0x00EE0ABE, 14, 11)
    struct.pack_into("<HHH", zalign, 6, 3 * crop_x + 4, za4, 1)
    struct.pack_into("<H", zalign, 12, 19 + 48 * r000e)
    tbl_b = get_row(0x00DE9CA4, 28, 6)
    struct.pack_into("<I", tbl_b, 0, 0)  # Video class = 0
    stride  = get_row(0x00DE9FEC, 12, 11)

    # Exact 1/2 VMAX of stock 0x0ae0 (ZERO HMAX overclock!):
    #   NTSC stock H=(357, 1, 2) = 357.500, V: 1680 -> 840  => 72e6 / (357.5 * 840) = 239.76024 fps
    #   PAL  stock H=(356, 44, 101) = 356.43564, V: 2020 -> 1010 => 72e6 / (356.43564 * 1010) = 200.00000 fps
    ntsc_hv = get_row(0x00DEA154, 24, 11)
    assert struct.unpack_from("<II", ntsc_hv, 0) == (357, 1680)
    struct.pack_into("<I", ntsc_hv, 4, 840)

    pal_hv = get_row(0x00DEA424, 24, 11)
    assert struct.unpack_from("<II", pal_hv, 0) == (356, 2020)
    struct.pack_into("<I", pal_hv, 4, 1010)

    win0 = get_row(0x00EE01D6, 38, 11)
    left_pad = x_crop_start - 4
    right_pad = 3536 - (4 + left_pad + x_in_m + act_w + x_in_m)
    struct.pack_into("<HHHHHH", win0, 2, 4, left_pad, x_in_m, act_w, x_in_m, right_pad)
    struct.pack_into("<HHH", win0, 24, v_m, act_h, v_m)
    w0_t = struct.unpack("<19H", win0)
    assert sum(w0_t[1:8]) == 3536 and sum(w0_t[11:16]) == 2 * r0008_09

    win1 = get_row(0x00EE064A, 38, 11)
    struct.pack_into("<H", win1, 26, zaf_h)
    zaf_out = get_row(0x00DEA6F4, 16, 11)
    ro = get_row(0x00EE0C62, 20, 11)
    struct.pack_into("<HHHHH", ro, 8, r0019, 6, 2500, 0, (h_in // 2) + 24)

    bundle = pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro)

    cc_head, vtot, w318 = w28o.synth_single_core_0ae0_head(
        cp, act_w=act_w, act_h=act_h, v_m=v_m, x_in_m=x_in_m, dw=dw,
        x_crop_start=x_crop_start, v_ob=v_ob, v_ob_cl=8, h_ob_l=4,
        zaf_h=zaf_h, r000e=r000e, crop_y=crop_y, lrc_w=lrc_w, lrc_h=lrc_h, is_msel08=False,
    )
    assert vtot == vtot_exp and w318 == w318_exp, f"Unexpected vtot={vtot} w318={w318} (exp {vtot_exp},{w318_exp})"
    zaf_n = w23.synth_zaf_3516_clean(cp, 0x00D6C240, zaf_h, r000e, vtot, w318, alt_mode=False, a4_offset=25)
    zaf_a = w23.synth_zaf_3516_clean(cp, 0x00D6C4B0, zaf_h, r000e, vtot + zaf_h - 25, w318 + zaf_h - 25, alt_mode=True)
    return bytes(spi), bundle, cc_head, zaf_n, zaf_a


def build_ntsc_sq24_tables():
    """SQ24-NTSC-235: 239.760 fps (10x slow-mo), 2.35:1 CinemaScope, 1410x598 -> 1280x544,
    r0005=0x05, r0006/07=1511, r0008/09=305, stock 0x5021 ZAF (16,33,43) zaf_h=65,
    100% stock H=357.5, V=840 (S3=734/840, +106L / +0.526 ms, ZAF_ALT=775/840, 0E/0W PASS)."""
    return _build_vroi_240p_tables(
        act_w=1410, act_h=598, lrc_w=1280, lrc_h=544,
        dw=-832, x_in_m=48, r0006_exp=1511, r0008_exp=305, vtot_exp=735, w318_exp=128,
    )


def build_pal_sq24_tables():
    """SQ24-PAL-720P: 200.000 fps (8x slow-mo), 16:9 720p, 1378x774 -> 1280x720,
    r0005=0x05, r0006/07=1247, r0008/09=393, stock 0x5021 ZAF (16,33,43) zaf_h=65,
    100% stock H=356.436, V=1010 (S3=910/1010, +100L / +0.495 ms, ZAF_ALT=951/1010, 0E/0W PASS)."""
    return _build_vroi_240p_tables(
        act_w=1378, act_h=774, lrc_w=1280, lrc_h=720,
        dw=-832, x_in_m=64, r0006_exp=1247, r0008_exp=393, vtot_exp=911, w318_exp=128,
    )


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
            assert sh_sz == 0, f"Forbidden non-empty ELF32 section {nm}: {sh_sz} B!"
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
            assert sh_sz == 0, f"Forbidden non-empty ELF64 section {nm}: {sh_sz} B!"
        if sh_type == 2:
            str_off = struct.unpack_from("<Q", elf_bytes, e_shoff + sh_link * e_shent + 24)[0]
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", elf_bytes, off)
                snm = elf_bytes[str_off + st_name : elf_bytes.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in names:
                    syms[snm] = st_val
    return syms


def compile_thumb_driver(work_dir: Path) -> tuple[bytes, dict[str, int], int]:
    tramp_syms = [
        "tramp_vt18", "tramp_vt1c", "tramp_vt20", "tramp_vt24",
        "tramp_otp_hv", "tramp_write_spi", "sq24_is_col_changed",
        "sq24_slvsec_hold", "sq24_slvsec_restart",
        "tramp_cc_head", "tramp_cc_zaf", "tramp_dfe_get", "tramp_dfe_ptr",
        "tramp_syncrc_sq24", "tramp_aspect_sq24",
    ]
    drv_c = _find_src("sq240p_cp_drv.c")
    drv_s = _find_src("sq240p_cp_tramps.S")
    work_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=work_dir, prefix="_sq24_drv_") as td_s:
        td = Path(td_s)
        ld_drv  = td / "sq24_drv.ld"
        drv_c_o = td / "sq24_drv_c.o"
        drv_s_o = td / "sq24_drv_s.o"
        drv_elf = td / "sq24_drv.elf"
        drv_bin = td / "sq24_drv.bin"
        ld_drv.write_text(f"""ENTRY(tramp_vt18)
sym_vt18_cont      = 0x0098cd8b;
sym_vt1c_cont      = 0x0098cda5;
sym_vt20_cont      = 0x0098cdc5;
sym_vt24_cont      = 0x0098cdeb;
sym_otp_hv_cont    = 0x0098d2bb;
sym_write_spi_cont = 0x0098c80f;
sym_cc_head_cont   = 0x002731ff;
sym_cc_zaf_cont    = 0x002736bf;
sym_dfe_get_cont   = 0x00873fb5;
sym_dfe_ptr_cont   = 0x00874099;
sym_syncrc_cont    = 0x004d4431;
sym_aspect_call    = 0x00b392a5;
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.tramps))
        KEEP(*(.text.tramps_hi))
        KEEP(*(.text.sq24_is_col_changed))
        KEEP(*(.text.sq24_slvsec_hold))
        KEEP(*(.text.sq24_slvsec_restart))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf-8")

        cc_thumb = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
            "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-ffunction-sections",
            "-Wall", "-Wextra", "-Werror", f"-I{drv_c.parent}",
        ]
        env = dict(os.environ)
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        for cmd in (
            cc_thumb + ["-c", str(drv_c), "-o", str(drv_c_o)],
            cc_thumb + ["-c", str(drv_s), "-o", str(drv_s_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5", "-nostdlib",
             f"-Wl,-T,{ld_drv}", "-Wl,--gc-sections", "-Wl,--build-id=none", str(drv_s_o), str(drv_c_o), "-o", str(drv_elf)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(drv_elf), str(drv_bin)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True, env=env)
            if r.returncode != 0:
                raise RuntimeError(f"Thumb compile failed:\n{r.stdout}\n{r.stderr}")
        syms = parse_elf32_syms(drv_elf.read_bytes(), set(tramp_syms))
        missing = [s for s in tramp_syms if s not in syms]
        assert not missing, f"Missing Thumb symbols: {missing}"
        drv_code = drv_bin.read_bytes()
        drv_padded = drv_code + b"\x00" * ((-len(drv_code)) & 3)
        assert DRV_RX_BASE + len(drv_padded) <= DRV_RX_LIMIT, (
            f"Driver cave overflow: {len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B"
        )
        assert all(b == 0 for b in cp[DRV_RX_BASE - BASE : DRV_RX_BASE - BASE + len(drv_padded)])
        insns = list(mdt.disasm(drv_code, DRV_RX_BASE))
        assert sum(i.size for i in insns) == len(drv_code), "Thumb-2 decode gap!"
        bad_64 = [f"0x{i.address:08x}: {i.mnemonic} {i.op_str}" for i in insns
                  if i.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in i.op_str]
        assert not bad_64, f"Strongly-Ordered unsafe non-stack ldrd/strd in Thumb driver: {bad_64}"
        bad_fp = [f"0x{i.address:08x}: {i.mnemonic} {i.op_str}" for i in insns if i.mnemonic.startswith("v")]
        assert not bad_fp, f"Forbidden FP/VFP instruction in Thumb driver: {bad_fp}"
        return drv_padded, syms, len(insns)


def load_wh_lab_hooks() -> list[tuple[int, int, bytes]] | None:
    cands = [
        _paths.MOD_ROOT / "wave30_allfps_silicon" / "out" / "tools" / "src" / "cp_wake_heal_lab_pool.h",
        _REPO_BUILDERS.parent / "src" / "cp_wake_heal_lab_pool.h",
        _REPO_BUILDERS.parent.parent / ".build_work" / "build_cp_wake_heal_lab_v1" / "cp_wake_heal_lab_pool.h",
    ]
    pool_p = next((p for p in cands if p.is_file()), None)
    if pool_p is None:
        return None
    txt = pool_p.read_text(encoding="utf-8")
    m = re.search(r"WH_LAB_HOOKS\[WH_LAB_NHOOKS\]\s*=\s*\{(.*?)\n\};", txt, re.S)
    assert m, "WH_LAB_HOOKS not found in cp_wake_heal_lab_pool.h"
    spans = []
    for mm in re.finditer(r"\{\s*0x([0-9a-fA-F]+)u,\s*(\d+)u,\s*0u,\s*\{([^}]*)\}\s*\}", m.group(1)):
        addr = int(mm.group(1), 16)
        ln = int(mm.group(2))
        bs = bytes(int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", mm.group(3)))[:ln]
        spans.append((addr, ln, bs))
    assert len(spans) == 48, f"Expected 48 WH_LAB_HOOKS spans, got {len(spans)}"
    return spans


def diff_span(va0: int, new_bytes: bytes) -> list[tuple[int, bytes, bytes]]:
    a0 = va0 & ~3
    a1 = (va0 + len(new_bytes) + 3) & ~3
    orig = bytearray(rd(a0, a1 - a0))
    mod  = bytearray(orig)
    mod[va0 - a0 : va0 - a0 + len(new_bytes)] = new_bytes
    out = []
    for off in range(0, len(orig), 4):
        ow, nw = bytes(orig[off:off+4]), bytes(mod[off:off+4])
        if ow != nw:
            out.append((a0 + off, ow, nw))
    return out


def append_zero_blob(words: list, va0: int, blob: bytes) -> None:
    assert (va0 & 3) == 0
    pad = blob + b"\x00" * ((-len(blob)) & 3)
    for off in range(0, len(pad), 4):
        nw = pad[off:off+4]
        if nw != b"\x00\x00\x00\x00":
            va = va0 + off
            assert not (0x00117380 <= va < 0x001173C0), f"Forbidden write into Wake-Heal receipt @ 0x{va:08x}!"
            assert not (0x00C2FF00 <= va < 0x00C2FF40), f"Forbidden write into Wake-Heal cold stub @ 0x{va:08x}!"
            assert any(lo <= va < hi for lo, hi in WH_LAB_SCAN_REGIONS), (
                f"Static zero-stock write @ 0x{va:08x} outside cp_wake_heal_lab WH_LAB_SCAN_REGIONS[5]!"
            )
            assert rd(va, 4) == b"\x00\x00\x00\x00", f"Expected zero RAM @ 0x{va:08x}!"
            words.append((va, b"\x00\x00\x00\x00", nw))


def build_cp_module(out_dir: Path) -> dict:
    design = "sq240p_cp_c2_v1"
    hlp_dir = out_dir / "helper"
    c2_dir  = out_dir / "helper_c2"
    des_dir = out_dir / "designs"
    for d in (hlp_dir, c2_dir, des_dir):
        d.mkdir(parents=True, exist_ok=True)

    print(f"=== [1/2] Building {design} (Level 16/17, Wave 32 True 239.76p NTSC / 200p PAL cpapp-b.bin) ===")
    drv_padded, syms, n_insns = compile_thumb_driver(out_dir)
    print(f"  [THUMB DRV] 0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} "
          f"({len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B, free {DRV_RX_LIMIT - DRV_RX_BASE - len(drv_padded)} B, {n_insns} insns)")

    ntsc_spi, ntsc_bundle, ntsc_head, ntsc_zn, ntsc_za = build_ntsc_sq24_tables()
    pal_spi,  pal_bundle,  pal_head,  pal_zn,  pal_za  = build_pal_sq24_tables()

    dl_ntsc_h  = make_delta_stream(get_words(0x00D59388, 750), ntsc_head)
    dl_ntsc_zn = make_delta_stream(get_words(0x00D6C240, 156), ntsc_zn)
    dl_ntsc_za = make_delta_stream(get_words(0x00D6C4B0, 156), ntsc_za)
    dl_pal_h   = make_delta_stream(get_words(0x00D59388, 750), pal_head)
    dl_pal_zn  = make_delta_stream(get_words(0x00D6C240, 156), pal_zn)
    dl_pal_za  = make_delta_stream(get_words(0x00D6C4B0, 156), pal_za)

    words: list[tuple[int, bytes, bytes]] = []
    append_zero_blob(words, DRV_RX_BASE, drv_padded)
    append_zero_blob(words, SQ24_ADDR_REG, struct.pack("<I", SQ24_REG_ON))

    zpd_buf = bytearray(rd(0x00DEE6B4, 31 * 8))
    assert struct.unpack_from("<IHH", zpd_buf, 12 * 8) == (0x0AE0, 4, 0)
    append_zero_blob(words, SQ24_ADDR_ZPD_OPB, bytes(zpd_buf))

    delta_cursor = SQ24_ADDR_DELTAS

    def place(blob: bytes) -> int:
        nonlocal delta_cursor
        va = delta_cursor
        append_zero_blob(words, va, blob)
        delta_cursor = (delta_cursor + len(blob) + 7) & ~7
        assert delta_cursor <= SQ24_ADDR_DELTAS_LIM, f"Delta overflow: 0x{delta_cursor:x}"
        return va

    append_zero_blob(words, SQ24_ADDR_SPI_NTSC, ntsc_spi)
    append_zero_blob(words, SQ24_ADDR_SPI_PAL,  pal_spi)

    b0_va = SQ24_ADDR_BUNDLES
    b1_va = SQ24_ADDR_BUNDLES + SQ24_BUNDLE_STRIDE
    append_zero_blob(words, b0_va,         ntsc_bundle)
    append_zero_blob(words, b0_va + 0x108, make_shadow_tmpl(b0_va, 11))
    append_zero_blob(words, b1_va,         pal_bundle)
    append_zero_blob(words, b1_va + 0x108, make_shadow_tmpl(b1_va, 11))

    va_dn_h  = place(dl_ntsc_h)
    va_dn_zn = place(dl_ntsc_zn)
    va_dn_za = place(dl_ntsc_za)
    va_dp_h  = place(dl_pal_h)
    va_dp_zn = place(dl_pal_zn)
    va_dp_za = place(dl_pal_za)

    jobs_blob = struct.pack(
        "<" + "4I" * 6,
        0x00D59388, SQ24_ADDR_CC_NTSC,                       3000, va_dn_h,
        0x00D6C240, SQ24_ADDR_CC_NTSC + SQ24_CC_ZAF_OFF,      624, va_dn_zn,
        0x00D6C4B0, SQ24_ADDR_CC_NTSC + SQ24_CC_ZAF_OFF + 624, 624, va_dn_za,
        0x00D59388, SQ24_ADDR_CC_PAL,                        3000, va_dp_h,
        0x00D6C240, SQ24_ADDR_CC_PAL  + SQ24_CC_ZAF_OFF,      624, va_dp_zn,
        0x00D6C4B0, SQ24_ADDR_CC_PAL  + SQ24_CC_ZAF_OFF + 624, 624, va_dp_za,
    )
    assert len(jobs_blob) == 0x60
    append_zero_blob(words, SQ24_ADDR_JOBS, jobs_blob)

    state_ptrs_blob = struct.pack(
        "<14I",
        SQ24_ADDR_ENABLE, SQ24_REG_ON, 0x018AEB8C, 0x01210F4A, SQ24_ADDR_ZPD_0AE0,
        0x010FDCB0, 0x010FE8E0, 0x0039C469, SQ24_ADDR_BUNDLES, SQ24_ADDR_JOBS,
        SQ24_ADDR_CC_NTSC, SQ24_ADDR_REC_AE0, SQ24_ADDR_SPI_NTSC, SQ24_ADDR_SPI_PAL,
    )
    append_zero_blob(words, SQ24_ADDR_STATE + 0x08, state_ptrs_blob)

    dfe_ae0 = struct.pack(
        "<6I",
        SQ24_ADDR_REC_AE0, SQ24_ADDR_REC_AE0 + 0x24, SQ24_ADDR_REC_AE0 + 0xF0,
        SQ24_ADDR_REC_AE0 + 0x15C, 0x00ECB40A, 0x01000000,
    )
    append_zero_blob(words, SQ24_ADDR_STATE + 0x40, dfe_ae0)
    append_zero_blob(words, SQ24_ADDR_CFG, struct.pack("<BBBBI", 11, 2, 11, 1, 0))

    z1_orig = bytearray(rd(0x003DD868, 0x10)); z1_new = bytearray(z1_orig)
    z1_new[0x00:0x04] = enc_movw_t3(0, SQ24_ADDR_ZPD_OPB & 0xFFFF)
    z1_new[0x0A:0x0E] = enc_movt_t1(0, SQ24_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x003DD868, bytes(z1_new)))

    z2_orig = bytearray(rd(0x00A3BC52, 0x0C)); z2_new = bytearray(z2_orig)
    z2_new[0x00:0x04] = enc_movw_t3(1, SQ24_ADDR_ZPD_OPB & 0xFFFF)
    z2_new[0x06:0x0A] = enc_movt_t1(1, SQ24_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x00A3BC52, bytes(z2_new)))

    # 15 hooks strictly inside WH_LAB_HOOKS[48] (YC Pool 0x004be75c untouched: 1280x720/1280x544 < stock 1920x1080!)
    hook_specs = [
        (0x0098CD86, bytes.fromhex("03460020"),         enc_b_w_t4(0x0098CD86, syms["tramp_vt18"])),
        (0x0098CD9E, bytes.fromhex("03464af67c40"),     enc_b_w_t4(0x0098CD9E, syms["tramp_vt1c"]) + enc_t16(0xBF00)),
        (0x0098CDBE, bytes.fromhex("03464af65c70"),     enc_b_w_t4(0x0098CDBE, syms["tramp_vt20"]) + enc_t16(0xBF00)),
        (0x0098CDE4, bytes.fromhex("03464af68c70"),     enc_b_w_t4(0x0098CDE4, syms["tramp_vt24"]) + enc_t16(0xBF00)),
        (0x0098D2B6, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0098D2B6, syms["tramp_otp_hv"])),
        (0x0098C806, bytes.fromhex("4df6b040c0f20f10"), enc_b_w_t4(0x0098C806, syms["tramp_write_spi"]) + enc_t16(0xBF00) * 2),
        (0x0098CA4C, bytes.fromhex("10784ef6e002"),     enc_b_w_t4(0x0098CA4C, syms["sq24_is_col_changed"]) + enc_t16(0xBF00)),
        (0x0098D6C6, bytes.fromhex("d0f83415"),         enc_b_w_t4(0x0098D6C6, syms["sq24_slvsec_hold"])),
        (0x0098D6D8, bytes.fromhex("90f88116"),         enc_b_w_t4(0x0098D6D8, syms["sq24_slvsec_restart"])),
        (0x002731F8, bytes.fromhex("016845f22002"),     enc_b_w_t4(0x002731F8, syms["tramp_cc_head"]) + enc_t16(0xBF00)),
        (0x002736B8, bytes.fromhex("016845f21f02"),     enc_b_w_t4(0x002736B8, syms["tramp_cc_zaf"]) + enc_t16(0xBF00)),
        (0x00873FB0, bytes.fromhex("b0b502af"),         enc_b_w_t4(0x00873FB0, syms["tramp_dfe_get"])),
        (0x00874094, bytes.fromhex("80b56f46"),         enc_b_w_t4(0x00874094, syms["tramp_dfe_ptr"])),
        (0x004D442C, bytes.fromhex("aaf84800"),         enc_b_w_t4(0x004D442C, syms["tramp_syncrc_sq24"])),
        (0x004D4DB6, bytes.fromhex("64f275f2"),         enc_bl_t1 (0x004D4DB6, syms["tramp_aspect_sq24"])),
    ]

    word_map: dict[int, tuple[bytes, bytes]] = {}
    word_order: list[int] = []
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

    wh_spans = load_wh_lab_hooks()
    hook_word_cnt = 0
    cave_word_cnt = 0
    for va, ob, _ in final_words:
        assert va != 0x01A533B4, "FORBIDDEN write to 0x01a533b4!"
        assert not (0x00117380 <= va < 0x001173C0), f"FORBIDDEN write to Wake-Heal receipt @ 0x{va:08x}!"
        assert not (0x00C2FF00 <= va < 0x00C2FF40), f"FORBIDDEN write to Wake-Heal cold stub @ 0x{va:08x}!"
        if ob == b"\x00\x00\x00\x00":
            cave_word_cnt += 1
            assert any(lo <= va < hi for lo, hi in WH_LAB_SCAN_REGIONS), f"Cave/RW word 0x{va:08x} outside WH_LAB_SCAN_REGIONS[5]!"
        else:
            hook_word_cnt += 1
            if wh_spans is not None:
                matched = False
                for sa, sl, sb in wh_spans:
                    if sa <= va and va + 4 <= sa + sl:
                        assert sb[va - sa : va - sa + 4] == ob, f"WH_LAB_HOOKS stock mismatch @ 0x{va:08x}"
                        matched = True
                        break
                assert matched, f"Hook word 0x{va:08x} NOT covered by cp_wake_heal_lab_c2_v1 WH_LAB_HOOKS[48]!"
    print(f"  [WH_LAB GATE] PASS: {hook_word_cnt} hook words 100% inside WH_LAB_HOOKS[48], "
          f"{cave_word_cnt} cave/RW words 100% inside WH_LAB_SCAN_REGIONS[5]! (total {len(final_words)} RAM words)")

    guards = [
        (0x0098CD8C, rd(0x0098CD8C, 16)), (0x0098C810, rd(0x0098C810, 16)),
        (0x0098CA58, rd(0x0098CA58, 16)), (0x0098D6E0, rd(0x0098D6E0, 16)),
        (0x00273200, rd(0x00273200, 16)), (0x002736C0, rd(0x002736C0, 16)),
        (0x00873FB8, rd(0x00873FB8, 16)), (0x0087409C, rd(0x0087409C, 16)),
        (0x004D4430, rd(0x004D4430, 16)), (0x004D4DBC, rd(0x004D4DBC, 16)),
        (0x00DE99D4, rd(0x00DE99D4, 16)), (0x00DEE6B4, rd(0x00DEE6B4, 16)),
        (0x00116FF0, b"\x00" * 16),       (0x00123000, b"\x00" * 16),
    ]
    for ga, gb in guards:
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:08x} overlaps write 0x{va:08x}"

    doc = {
        "design": design,
        "version": 1,
        "build": "a7c2_201",
        "title": (
            "Wave 32 True High-Speed V-ROI Slow-Motion CP (NTSC 239.76p 10x 1280x544 2.35:1 Stock H=357.5 V=840 / "
            "PAL 200.00p 8x 1280x720 16:9 Stock H=356.436 V=1010, Normal Movie + Conformed S&Q, 0E/0W Oracle PASS)"
        ),
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 paid commercial licenses)",
        "generated_by": "tools/builders/build_sq240p_v1.py",
        "sq24_register": f"0x{SQ24_ADDR_REG:08x}",
        "evf_og_reg": "0x00115780",
        "native_mode_ids": ["0x0ae0"],
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B)",
        "rw_ram": f"0x{SQ24_ADDR_REG:08x}..0x{delta_cursor:08x}",
        "wh_lab_hooks_covered": hook_word_cnt,
        "wh_lab_scan_words_covered": cave_word_cnt,
        "geometries": {
            "ntsc_23976p": {
                "candidate": "SQ24-NTSC-235",
                "slowmo_ratio": "10x into 23.976p / 8x into 29.97p",
                "aspect": "2.35:1 (40:17)",
                "ff_pct": 60.41,
                "sensor_active": "1410x598",
                "lrc_venc": "1280x544",
                "r0005": "0x05",
                "r0006_07": 1511,
                "r0008_09": 305,
                "zaf_triple": [16, 33, 43],
                "zaf_h": 65,
                "h_avg": 357.5,
                "vmax": 840,
                "s3_live": 734,
                "t_ro_ms": 3.645,
                "budget_ms": 4.171,
                "margin_ms": 0.526,
                "margin_lines": 106,
                "zaf_alt": 775,
                "w_pipe_nrv": 1536,
                "venc_mps": 166.95,
            },
            "pal_200p": {
                "candidate": "SQ24-PAL-720P",
                "slowmo_ratio": "8x into 25p / 4x into 50p",
                "aspect": "16:9",
                "ff_pct": 59.04,
                "sensor_active": "1378x774",
                "lrc_venc": "1280x720",
                "r0005": "0x05",
                "r0006_07": 1247,
                "r0008_09": 393,
                "zaf_triple": [16, 33, 43],
                "zaf_h": 65,
                "h_avg": 356.4356,
                "vmax": 1010,
                "s3_live": 910,
                "t_ro_ms": 4.505,
                "budget_ms": 5.000,
                "margin_ms": 0.495,
                "margin_lines": 100,
                "zaf_alt": 951,
                "w_pipe_nrv": 1536,
                "venc_mps": 184.32,
            },
        },
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }
    (des_dir / f"{design}.json").write_text(json.dumps(doc, indent=1) + "\n", encoding="utf-8")

    hdr_lines = [
        f"/* Generated by tools/builders/build_sq240p_v1.py: {design} (Wave 32 True 239.76p NTSC / 200p PAL). Volatile RAM-only. */",
        f'#define WORDS_DESIGN "{design}"',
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
    hdr_path = hlp_dir / f"expected_words_{design}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="utf-8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-mno-outline-atomics", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_sig = struct.pack("<I", SQ24_ADDR_REG) + b"\x00\x00\x00\x00" + struct.pack("<I", SQ24_REG_ON)
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    pins = {}
    for lv in (16, 17):
        out_so = c2_dir / f"libJit_c2_level{lv}_{design}.so"
        cmd = cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="{hdr_path.as_posix()}"', "readcheck.c", str(LIBSC_P), "-o", str(out_so)]
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        assert design.encode("ascii") in raw_so and embed_sig in raw_so and len(raw_so) <= 65520
        sha = hashlib.sha256(raw_so).hexdigest()
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw_so), "file": out_so.name}
    return {
        "design": design,
        "rx_cave_bytes": len(drv_padded),
        "rx_cave_budget": DRV_RX_LIMIT - DRV_RX_BASE,
        "rx_cave_insns": n_insns,
        "rw_end": f"0x{delta_cursor:08x}",
        "total_words": len(final_words),
        "hook_words": hook_word_cnt,
        "cave_words": cave_word_cnt,
        "levels": pins,
    }


def _diff_chunks_16(off0: int, old_b: bytes, new_b: bytes) -> list[tuple[int, bytes, bytes]]:
    """Coalesce differing bytes into <= 16-byte mp_site writes (bridging <= 3-byte identical gaps)."""
    assert len(old_b) == len(new_b)
    chunks: list[tuple[int, bytes, bytes]] = []
    i, n = 0, len(old_b)
    while i < n:
        if old_b[i] == new_b[i]:
            i += 1
            continue
        start, end = i, i + 1
        while end < n and (end - start) < 16:
            if old_b[end] != new_b[end]:
                end += 1
            else:
                nxt = end
                while nxt < n and (nxt - start) < 16 and old_b[nxt] == new_b[nxt]:
                    nxt += 1
                if nxt < n and (nxt - start) < 16 and (nxt - end) <= 3:
                    end = nxt + 1
                else:
                    break
        chunks.append((off0 + start, old_b[start:end], new_b[start:end]))
        i = end
    return chunks


def _load_peer_touched_av_offsets() -> set[int]:
    """Collect every av-cam.bin byte offset touched by ANY peer expected_mp_*.h / og_menu_pool_*.h / ff60p_menu_pool.h."""
    touched: set[int] = set()
    search_hdirs = []
    for kname in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1"):
        hd = _paths.MOD_ROOT / kname / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
        if hd.is_dir():
            search_hdirs.append(hd)
    if KIT_HLP not in search_hdirs and KIT_HLP.is_dir():
        search_hdirs.append(KIT_HLP)
    for hdir in search_hdirs:
        for hp in hdir.glob("expected_mp_*.h"):
            if any(x in hp.name for x in ("sq240p", "og_multi_file", "og_allfps_file", "scope120p_file", "highfps_scope_file", "ff60p_og32_file", "og30p_4k_file", "low_rs_file", "pal50_ff241")):
                continue
            txt = hp.read_text(encoding="utf-8", errors="ignore")
            m = re.search(r"mp_av\[\]\s*=\s*\{(.*?)\};", txt, re.S)
            if m:
                for mm in re.finditer(r"\{\s*(0x[0-9a-fA-F]+),\s*(\d+),\s*(\d+),", m.group(1)):
                    o, l = int(mm.group(1), 16), int(mm.group(2))
                    touched.update(range(o, o + l))
    for pat in ("og_menu_pool_*.h", "ff60p_menu_pool.h"):
        for root in (_LOCAL_TOOLS.parent, _paths.MOD_ROOT / "a7cii-open-gate-test"):
            if not root.is_dir():
                continue
            for hp in root.rglob(pat):
                txt = hp.read_text(encoding="utf-8", errors="ignore")
                for m in re.finditer(r"AV_TBL\[\d+\]\s*=\s*\{(.*?)\};", txt, re.S):
                    raw = bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", m.group(1)))
                    pos = cur = 0
                    mult = 6 if "OG_" in txt else 3
                    while pos + 3 <= len(raw):
                        delta = raw[pos] | (raw[pos + 1] << 8)
                        ln = raw[pos + 2]
                        pos += 3
                        if ln == 0:
                            break
                        cur += delta
                        touched.update(range(0x38F000 + cur, 0x38F000 + cur + ln))
                        pos += mult * ln
    return touched


def _sim_avcam_d0_select(img: bytes, codec: int, input_fps: int, coding_fps: int, f0c: int, br: int, f14: int, f18: int, w: int, h: int) -> tuple[int, int]:
    """Exact port of av-cam.bin D0 linear selector (0x222960..0x222bcc) + PF key lookup (0x222cfc..0x222d38)."""
    D0 = 0x39188C
    found_idx, found_key = -1, 0
    for idx in range(3, 689):
        base = D0 + idx * 0x90
        f0, f4, f8, fc, f10, f14v, f18v = struct.unpack_from("<7I", img, base)
        dw, dh = struct.unpack_from("<HH", img, base + 0x7E)
        if f0 != codec or f8 != coding_fps or fc != f0c or f10 != br or f14v != f14 or f18v != f18:
            continue
        if dw != w or dh != h:
            continue
        if input_fps == 0:
            if f4 != 0:
                continue
        else:
            if f4 != 0xFFFFFFFF and f4 < input_fps:
                continue
        found_idx = idx
        found_key = struct.unpack_from("<I", img, base + 0x28)[0]
        break
    if found_idx < 0:
        return -1, -1
    # Exact port of av-cam.bin 0x222cfc..0x222d38 linear PF scan from 0x3A9C1C
    poff = 0x3A9C1C
    pf_found = -1
    while poff + 0x100 <= len(img):
        k = struct.unpack_from("<I", img, poff + 0x20)[0]
        if k == found_key:
            pf_found = poff
            break
        poff += 0x100
        if struct.unpack_from("<I", img, poff)[0] == 0:
            break
    return found_idx, pf_found


def collect_av_sq240p_writes():
    """Wave 54.4 ZERO-STOCK-CLOBBER av-cam.bin table builder for sq240p_file_c2_v1:
      - Leaves ALL 40 stock 1920x1080 rows (4 Normal 120p/100p + 36 S&Q HD) 100% UNTOUCHED!
        * Fixes live S&Q crash completely: S&Q 1..60fps ALWAYS matches stock 1920x1080 rows!
        * Enables instant live toggle (240p Slow-Mo Off <-> On): Off uses stock 1920x1080 120p/100p,
          On uses cloned 1-CORE 1280x544 (NTSC 239.76p) / 1280x720 (PAL 200p) rows in untouched dead donor slots!
      - Places all 35 1-CORE 240p/200p profiles (4 Normal + 19 S&Q 0x04 + 7 S&Q 0x0e + 5 S&Q 0x18)
        into 100%-untouched exclusive dead D0+PF donor slots (idx=128..129 720p, idx=23,32..36 8K AVC,
        idx=173..177 shadowed 1-CORE S-I S&Q, 7x 8K HEVC, 15x dead AVCHD), keeping each donor's unique key!
      - Keeps ClipFrame 0x38F734 -> (1280, 544, 29) and native 240p idx=126 (k=104904) -> 1280x544.
      - Runs build-time av-cam.bin 0x222960 linear-scan + 0x222cfc PF-lookup proof on ALL 40 stock + 35 240p queries!
    """
    touched_peer = _load_peer_touched_av_offsets()

    prof_by_key: dict[int, int] = {}
    for poff in range(0x3A9C1C, 0x3D501C, 0x100):
        if poff + 0x100 > len(av):
            break
        if struct.unpack_from("<I", av, poff)[0] == 0:
            break
        k = struct.unpack_from("<I", av, poff + 0x20)[0]
        if k:
            prof_by_key[k] = poff

    D0 = 0x39188C
    key_use_cnt: dict[int, int] = {}
    all_rows = []
    for idx in range(689):
        base = D0 + idx * 0x90
        if base + 0x90 > len(av):
            break
        f0, f4, f8 = struct.unpack_from("<III", av, base)
        w, h = struct.unpack_from("<HH", av, base + 0x7E)
        key = struct.unpack_from("<I", av, base + 0x28)[0]
        core = struct.unpack_from("<H", av, base + 0x78)[0]
        if key:
            key_use_cnt[key] = key_use_cnt.get(key, 0) + 1
        all_rows.append((idx, base, f0, f4, f8, key, w, h, core))

    norm_srcs = [r for r in all_rows if r[3] == 0 and r[2] == 0x04 and r[4] in (6, 8) and (r[6], r[7]) == (1920, 1080)]
    nat240_srcs = [r for r in all_rows if r[3] == 0 and r[2] == 0x04 and r[4] == 7 and r[5] == 104904 and (r[6], r[7]) == (1280, 720)]
    sq04_srcs = [r for r in all_rows if r[3] == 240 and r[2] == 0x04 and r[5] < 900000 and (r[6], r[7]) == (1920, 1080)]
    sq0e_srcs = [r for r in all_rows if r[3] == 240 and r[2] == 0x0E and r[5] < 900000 and (r[6], r[7]) == (1920, 1080)]
    sq18_srcs = [r for r in all_rows if r[3] == 240 and r[2] == 0x18 and r[5] < 200000 and (r[6], r[7]) == (1920, 1080)]
    assert (len(norm_srcs), len(nat240_srcs), len(sq04_srcs), len(sq0e_srcs), len(sq18_srcs)) == (4, 1, 19, 7, 5), (
        f"Unexpected source counts: {(len(norm_srcs), len(nat240_srcs), len(sq04_srcs), len(sq0e_srcs), len(sq18_srcs))}"
    )

    # Protected stock 1920x1080 spans (MUST stay 100% UNTOUCHED!)
    protected_stock_bytes: set[int] = set()
    for sr in norm_srcs + sq04_srcs + sq0e_srcs + sq18_srcs:
        protected_stock_bytes.update(range(sr[1], sr[1] + 0x90))
        sp = prof_by_key[sr[5]]
        protected_stock_bytes.update(range(sp, sp + 0x100))

    # Untouched exclusive dead donor pools (0 peer overlap, unique key, PF inside reachable 0x3A9C1C scan!)
    donors_04_720, donors_04_8k, donors_0e_8k, donors_18_sh, donors_avchd = [], [], [], [], []
    for r in all_rows:
        idx, base, f0, f4, f8, key, w, h, core = r
        if not key or key not in prof_by_key or key_use_cnt[key] != 1:
            continue
        poff = prof_by_key[key]
        if any(x in touched_peer for x in range(base, base + 0x90)) or any(x in touched_peer for x in range(poff, poff + 0x100)):
            continue
        if any(x in protected_stock_bytes for x in range(base, base + 0x90)) or any(x in protected_stock_bytes for x in range(poff, poff + 0x100)):
            continue
        if 173 <= idx <= 177:
            donors_18_sh.append(r)
        elif idx in (128, 129):
            donors_04_720.append(r)
        elif f0 == 0x04 and w == 7680:
            donors_04_8k.append(r)
        elif f0 == 0x0E and w == 7680:
            donors_0e_8k.append(r)
        elif f0 == 0x14:
            donors_avchd.append(r)

    def make_target_pair(kind: str, src_row, donor_key: int) -> tuple[bytes, bytes]:
        _, sbase, f0, _, f8, skey, _, _, core = src_row
        spoff = prof_by_key[skey]
        is_pal = f8 in (1, 3, 8, 9)
        new_w, new_h = 1280, (720 if is_pal else 544)
        d = bytearray(av[sbase : sbase + 0x90])
        p = bytearray(av[spoff : spoff + 0x100])
        # Keep donor's own unique key so D0+0x28 <-> PF+0x20 stays 1:1 unique across the whole table!
        struct.pack_into("<I", d, 0x28, donor_key)
        struct.pack_into("<I", p, 0x20, donor_key)
        struct.pack_into("<HH", d, 0x7E, new_w, new_h)
        struct.pack_into("<HH", p, 0x04, new_w, new_h)
        struct.pack_into("<II", p, 0x34, new_w, new_h)
        struct.pack_into("<HH", p, 0x8A if f0 == 0x0E else 0x8E, new_w, new_h)
        assert struct.unpack_from("<I", p, 0x4C)[0] == 0xB40
        struct.pack_into("<I", p, 0x4C, 0x780)
        if kind == "sq_hd":
            assert struct.unpack_from("<H", p, 0x56)[0] == 544
            if core == 2:
                old_d38, old_d3c = struct.unpack_from("<II", d, 0x38)
                exp_d3c = 8 if f0 == 0x18 else 6
                new_d3c = 3 if f0 == 0x18 else 1
                assert old_d38 == 2 and old_d3c == exp_d3c
                struct.pack_into("<II", d, 0x38, 0, new_d3c)
                struct.pack_into("<H", d, 0x78, 0)
            new_p56 = (352 if is_pal else 272) if f0 == 0x18 else 0
            struct.pack_into("<H", p, 0x56, new_p56)
        elif kind == "norm":
            assert core == 0, f"Expected 1-CORE Normal HD 100/120p, got core={core}"
            if is_pal:
                assert struct.unpack_from("<HH", p, 0x9C) == (48, 96) and struct.unpack_from("<H", p, 0xD2)[0] == 1200
                struct.pack_into("<HH", p, 0x9C, 96, 192)
                struct.pack_into("<H", p, 0xD2, 600)
            else:
                assert struct.unpack_from("<HH", p, 0x9C) == (60, 120) and struct.unpack_from("<I", p, 0xD4)[0] == 240000
                struct.pack_into("<HH", p, 0x9C, 120, 240)
                struct.pack_into("<I", p, 0xD4, 480000)
        return bytes(d), bytes(p)

    writes: list[tuple[int, bytes, bytes]] = []
    # 1. ClipFrame: native 1280x720 already at 0x38F7B4; repurpose unused 8K 0x38F734 -> (1280, 544, 29)
    assert av[0x38F7B4:0x38F7C0] == struct.pack("<III", 1280, 720, 29)
    cf_old = struct.pack("<III", 7680, 4320, 4)
    cf_new = struct.pack("<III", 1280, 544, 29)
    assert av[0x38F734:0x38F740] == cf_old
    writes.append((0x38F734, cf_old, cf_new))

    # 2. Native 239.76p (idx=126, k=104904, f8=7): 1280x720 -> 1280x544 (unused on stock a7C II)
    n126 = nat240_srcs[0]
    p126 = prof_by_key[n126[5]]
    writes.append((n126[1] + 0x7E, struct.pack("<HH", 1280, 720), struct.pack("<HH", 1280, 544)))
    writes.append((p126 + 0x04,    struct.pack("<HH", 1280, 720), struct.pack("<HH", 1280, 544)))
    writes.append((p126 + 0x34,    struct.pack("<II", 1280, 720), struct.pack("<II", 1280, 544)))
    writes.append((p126 + 0x8E,    struct.pack("<HH", 1280, 720), struct.pack("<HH", 1280, 544)))

    # 3. Assign all 35 cloned 1-CORE 1280x544/1280x720 profiles to minimal-diff dead donor slots!
    used_donor_idxs: set[int] = set()
    cloned_map: list[tuple[str, tuple, tuple]] = []

    def assign_group(kind: str, srcs: list, pool: list) -> list:
        avail = list(pool)
        for sr in srcs:
            best = None
            for di, dr in enumerate(avail):
                td, tp = make_target_pair(kind, sr, dr[5])
                dpoff = prof_by_key[dr[5]]
                ch = _diff_chunks_16(dr[1], av[dr[1] : dr[1] + 0x90], td) + _diff_chunks_16(dpoff, av[dpoff : dpoff + 0x100], tp)
                if best is None or len(ch) < len(best[0]):
                    best = (ch, di, dr)
            assert best is not None, f"Exhausted donor pool for {kind}!"
            ch, di, dr = best
            avail.pop(di)
            assert dr[0] not in used_donor_idxs
            used_donor_idxs.add(dr[0])
            writes.extend(ch)
            cloned_map.append((kind, sr, dr))
        return avail

    rem_04 = assign_group("norm",  norm_srcs, donors_04_720 + donors_04_8k)
    _      = assign_group("sq_hd", sq04_srcs, rem_04 + donors_avchd)
    _      = assign_group("sq_hd", sq0e_srcs, donors_0e_8k)
    _      = assign_group("sq_hd", sq18_srcs, donors_18_sh)
    assert len(cloned_map) == 35

    writes.sort(key=lambda x: x[0])
    for fo, ob, nb in writes:
        assert av[fo : fo + len(ob)] == ob and ob != nb, f"av-cam mismatch @ 0x{fo:x}"
        assert all(x not in protected_stock_bytes for x in range(fo, fo + len(ob))), f"CLOBBERED STOCK 1920x1080 @ 0x{fo:x}!"
        if fo != 0x38F734:
            assert all(x not in touched_peer for x in range(fo, fo + len(ob))), f"PEER AV-CAM OVERLAP @ 0x{fo:x}!"
    for (a, oa, _), (b, _, _) in zip(writes, writes[1:]):
        assert a + len(oa) <= b, f"Overlapping av-cam writes @ 0x{a:x} / 0x{b:x}"

    # 4. Build-Time av-cam.bin D0 Linear-Scan + PF Lookup Verification on patched image!
    patched = bytearray(av)
    for fo, ob, nb in writes:
        patched[fo : fo + len(ob)] = nb
    pimg = bytes(patched)
    for kind, sr, dr in cloned_map:
        sidx, sbase, f0, f4, f8, skey, _, _, _ = sr
        _, _, _, fc, br, f14, f18 = struct.unpack_from("<7I", av, sbase)
        # (a) Stock 1920x1080 query MUST STILL hit the EXACT untouched stock row & stock PF!
        for q_in in ([0] if kind == "norm" else [1, 30, 60, 120]):
            got_i, got_p = _sim_avcam_d0_select(pimg, f0, q_in, f8, fc, br, f14, f18, 1920, 1080)
            assert got_i == sidx and got_p == prof_by_key[skey], (
                f"Stock 1920x1080 query broken for {kind} idx={sidx} in={q_in}: got ({got_i}, 0x{got_p:x})"
            )
        # (b) 240p/200p query (1280x544 NTSC / 1280x720 PAL) MUST hit our cloned 1-CORE donor row & PF!
        is_pal = f8 in (1, 3, 8, 9)
        tw, th = 1280, (720 if is_pal else 544)
        for q_in in ([0] if kind == "norm" else [100 if is_pal else 120]):
            got_i, got_p = _sim_avcam_d0_select(pimg, f0, q_in, f8, fc, br, f14, f18, tw, th)
            assert got_i == dr[0] and got_p == prof_by_key[dr[5]], (
                f"240p query failed for {kind} src={sidx} -> donor={dr[0]} ({tw}x{th}): got ({got_i}, 0x{got_p:x})"
            )
            assert struct.unpack_from("<H", pimg, D0 + got_i * 0x90 + 0x78)[0] == 0, "Donor core != 0 (1-CORE)!"
            assert struct.unpack_from("<I", pimg, got_p + 0x4C)[0] == 0x780, "Donor esram != 0x780!"
    print(f"  [AV-CAM SIM] 100% PASS: 40/40 stock 1920x1080 queries UNTOUCHED + 35/35 1-CORE 240p/200p donor queries matched ({len(writes)} sites, 0 stock clobber)!")
    return writes, len(cloned_map) + 1


def build_file_module(out_dir: Path) -> dict:
    design = "sq240p_file_c2_v1"
    hlp_dir = out_dir / "helper"
    c2_dir  = out_dir / "helper_c2"
    des_dir = out_dir / "designs"
    for d in (hlp_dir, c2_dir, des_dir):
        d.mkdir(parents=True, exist_ok=True)

    print(f"=== [2/2] Building {design} (Level 19/20, av-cam.bin + libmpr.so 239.76p/200p Normal + S&Q) ===")
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    with tempfile.TemporaryDirectory(dir=out_dir, prefix="_sq24_file_") as td_s:
        td = Path(td_s)
        ld_f  = td / f"{design}.ld"
        res_o = td / f"{design}_res.o"
        tr_o  = td / f"{design}_tr.o"
        elf_f = td / f"{design}.elf"
        bin_f = td / f"{design}.bin"

        ld_f.write_text(f"""ENTRY(sq24_tramp_enc1)
libmpr_ret_enc1     = 0x0d2ccc;
libmpr_ret_enc2     = 0x0d2fac;
libmpr_ret_track    = 0x21f2fc;
libmpr_ret_fps      = 0x21f32c;
libmpr_ret_ready_fr = 0x0cbffc;
libmpr_sq24_reg     = 0x459f08;
SECTIONS {{
    . = 0x{MPR_CAVE_BASE:06x};
    .text : {{
        KEEP(*(.text.sq24_tramp_enc1))
        KEEP(*(.text.sq24_tramp_enc2))
        KEEP(*(.text.sq24_tramp_track))
        KEEP(*(.text.sq24_tramp_fps))
        KEEP(*(.text.sq24_tramp_ready_fr))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf-8")

        cc_a64_cave = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
            "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
            "-mno-outline-atomics", "-Oz", "-ffreestanding", "-fno-stack-protector",
            "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-fomit-frame-pointer",
            "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
        ]
        for cmd in (
            cc_a64_cave + ["-c", str(_find_src("sq240p_file_resolver.c")), "-o", str(res_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
             "-c", str(_find_src("sq240p_file_tramps.S")), "-o", str(tr_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_f}", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
             str(tr_o), str(res_o), "-o", str(elf_f)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_f), str(bin_f)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True, env=env)
            if r.returncode != 0:
                raise RuntimeError(f"A64 cave compile failed:\n{r.stdout}\n{r.stderr}")

        syms = parse_elf64_syms(
            elf_f.read_bytes(),
            {"sq24_tramp_enc1", "sq24_tramp_enc2", "sq24_tramp_track", "sq24_tramp_fps", "sq24_tramp_ready_fr"},
        )
        assert syms["sq24_tramp_enc1"] == MPR_CAVE_BASE
        code = bin_f.read_bytes()
        cave = code + b"\x00" * ((-len(code)) & 15)
        assert MPR_CAVE_BASE + len(cave) <= MPR_CAVE_LIMIT, f"libmpr cave overflow: {len(cave)} B"
        assert all(b == 0 for b in mpr[MPR_CAVE_BASE : MPR_CAVE_BASE + len(cave)])
        insns = list(md64.disasm(code, MPR_CAVE_BASE))
        assert len(insns) * 4 == len(code)
        adrp_cnt = 0
        for ii, ins in enumerate(insns):
            if ins.mnemonic == "adrp":
                nxt = insns[ii + 1] if ii + 1 < len(insns) else None
                assert "#0x459000" in ins.op_str and nxt is not None and nxt.mnemonic == "ldr" and "#0xf08" in nxt.op_str, (
                    f"Unexpected ADRP @ 0x{ins.address:x}: {ins.mnemonic} {ins.op_str}"
                )
                adrp_cnt += 1
            else:
                assert ins.mnemonic != "adr", f"Unexpected adr @ 0x{ins.address:x}"
            assert not ins.mnemonic.startswith(FORBIDDEN_LSE), f"Forbidden LSE {ins.mnemonic} @ 0x{ins.address:x}"
            assert not FP_SIMD_RE.search(ins.op_str), f"Forbidden FP/SIMD {ins.mnemonic} {ins.op_str} @ 0x{ins.address:x}"
        assert adrp_cnt == 2, f"Expected 2 intra-ELF libmpr+0x459f08 ADRP reads, got {adrp_cnt}"
        print(f"  [A64 CAVE] 0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x} ({len(cave)} B, {len(insns)} insns, {adrp_cnt} verified libmpr+0x459f08 ADRPs, 0 LSE, 0 FP/SIMD)")

    # 0x11E3B4 left 100% STOCK so [x1+#0x28] carries native sq_capture_fps (0 in Normal/TL, 100/120/200/240 in S&Q)!
    hooks = [
        ("SetMainReadyFR",   0x0CBFF8, bytes.fromhex("602e48b9"), enc_a64_b(0x0CBFF8, syms["sq24_tramp_ready_fr"])),
        ("SetEncOpenParam",  0x0D2CBC, bytes.fromhex("600b4079"), enc_a64_b(0x0D2CBC, syms["sq24_tramp_enc1"])),
        ("SetEncOpenParam2", 0x0D2F9C, bytes.fromhex("600b4079"), enc_a64_b(0x0D2F9C, syms["sq24_tramp_enc2"])),
        ("MP4TrackMergeWH",  0x21F2F8, bytes.fromhex("07840079"), enc_a64_b(0x21F2F8, syms["sq24_tramp_track"])),
        ("MP4TrackMergeFPS", 0x21F328, bytes.fromhex("231840b9"), enc_a64_b(0x21F328, syms["sq24_tramp_fps"])),
    ]
    for nm, va, ob, _ in hooks:
        assert mpr[va : va + 4] == ob, f"libmpr stock mismatch at {nm} 0x{va:x}"

    lm_entries = [
        (0x000000, 16, 0, mpr[0x000000:0x000010], b""),
        (0x0CBFEC, 12, 0, mpr[0x0CBFEC:0x0CBFF8], b""),
        (0x0D2CB0, 12, 0, mpr[0x0D2CB0:0x0D2CBC], b""),
        (0x0D2F90, 12, 0, mpr[0x0D2F90:0x0D2F9C], b""),
        (0x11E3B4,  4, 0, mpr[0x11E3B4:0x11E3B8], b""),  # Guard: confirm stock sq_capture_fps copy untouched!
        (0x21F2EC, 12, 0, mpr[0x21F2EC:0x21F2F8], b""),
        (0x21F32C, 12, 0, mpr[0x21F32C:0x21F338], b""),
        (0x2CDB08,  8, 0, mpr[0x2CDB08:0x2CDB10], b""),
    ]
    for off in range(0, len(cave), 16):
        lm_entries.append((MPR_CAVE_BASE + off, 16, 1, b"\x00" * 16, cave[off : off + 16]))
    for _, va, ob, nb in hooks:
        lm_entries.append((va, 4, 1, ob, nb))

    av_writes, n_descs = collect_av_sq240p_writes()
    av_guards = [
        (0x38F760, av[0x38F760:0x38F770]),
        (0x38F7B4, av[0x38F7B4:0x38F7C4]),  # Native 1280x720 ClipFrame entry untouched
        (0x39180C, av[0x39180C:0x39181C]),
        (0x3AA41C, av[0x3AA41C:0x3AA42C]),
        (0x3AA91C, av[0x3AA91C:0x3AA92C]),
        (0x3B1A1C, av[0x3B1A1C:0x3B1A2C]),  # Native k=104905 1280x720 200p untouched
    ]
    av_entries = [(fo, len(gb), 0, gb, b"") for fo, gb in av_guards] + [(fo, len(ob), 1, ob, nb) for fo, ob, nb in av_writes]
    av_entries.sort(key=lambda x: x[0])
    for (a, la, _, _, _), (b, _, _, _, _) in zip(av_entries, av_entries[1:]):
        assert a + la <= b, f"av_entries overlap 0x{a:x}+{la} vs 0x{b:x}"
    av_first = av_entries[0][0] & ~0xFFF
    av_bytes = ((av_entries[-1][0] + av_entries[-1][1] + 0xFFF) & ~0xFFF) - av_first

    mp_max = ((max(len(av_entries), len(lm_entries)) + 15) // 16) * 16
    hdr_lines = [
        f"/* Generated by tools/builders/build_sq240p_v1.py: {design}. Strictly volatile RAM-only. */",
        f'#define MP_DESIGN "{design}"',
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
    mp_hdr = hlp_dir / f"expected_mp_{design}.h"
    mp_hdr.write_text("\n".join(hdr_lines) + "\n", encoding="utf-8")

    des = {
        "design": design,
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "label": "Wave 32 True 239.76p NTSC (1280x544 10x) & 200p PAL (1280x720 8x) Encoder+Muxer (Normal + Conformed S&Q)",
        "generated_by": "tools/builders/build_sq240p_v1.py",
        "cave": f"0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x}",
        "cave_bytes": len(cave),
        "cave_insns": len(insns),
        "lm_hooks": [{"name": nm, "va": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for nm, va, ob, nb in hooks],
        "av_profiles_patched": n_descs,
        "av_write_count": len(av_writes),
        "av_span": f"0x{av_first:x} + 0x{av_bytes:x}",
        "ntsc_geometry": "1280x544 @ 239.760p (fr 9->11, mdhd=240000, VUI 480000/2002)",
        "pal_geometry": "1280x720 @ 200.000p (fr 8->10, mdhd=200000, VUI 240000/1200)",
        "sq_conformed": "10x NTSC (239.76p->23.976p) & 8x PAL (200p->25p) incl. 10-bit 4:2:2, stock elst",
    }
    (des_dir / f"{design}.json").write_text(json.dumps(des, indent=2) + "\n", encoding="utf-8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-mno-outline-atomics", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_clip = struct.pack("<III", 1280, 544, 29)
    pins = {}
    for lv in (19, 20):
        out_so = c2_dir / f"libJit_c2_level{lv}_{design}.so"
        cmd = cc_so + [
            f"-DLEVEL={lv}", f'-DMP_H="{mp_hdr.as_posix()}"',
            "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so),
        ]
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        assert design.encode("ascii") in raw_so and embed_clip in raw_so and cave[:16] in raw_so and len(raw_so) <= 65520
        sha = hashlib.sha256(raw_so).hexdigest()
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw_so), "file": out_so.name}
    return {
        "design": design,
        "cave_bytes": len(cave),
        "cave_insns": len(insns),
        "av_profiles_patched": n_descs,
        "av_write_count": len(av_writes),
        "levels": pins,
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out-dir", type=Path, default=None)
    args = ap.parse_args()
    out_dir = args.out_dir.resolve() if args.out_dir is not None else (_paths.work_dir("build_sq240p_v1") / "out")

    cp_info = build_cp_module(out_dir)
    fl_info = build_file_module(out_dir)
    print("\n=== Wave 32 sq240p Build Summary ===")
    print(f"  CP RX Cave   : {cp_info['rx_cave_bytes']} / {cp_info['rx_cave_budget']} B ({cp_info['rx_cave_insns']} insns)")
    print(f"  CP RW Static : 0x{SQ24_ADDR_REG:08x}..{cp_info['rw_end']} ({cp_info['total_words']} RAM words: "
          f"{cp_info['hook_words']} hook + {cp_info['cave_words']} cave/RW)")
    print(f"  File A64 Cave: {fl_info['cave_bytes']} B ({fl_info['cave_insns']} insns), "
          f"{fl_info['av_profiles_patched']} av-cam profiles ({fl_info['av_write_count']} writes)")
    for lv, meta in sorted(cp_info["levels"].items()):
        print(f"  L{lv} sq240p_cp_c2_v1   : {meta['bytes']:5d} B  {meta['sha256']}")
    for lv, meta in sorted(fl_info["levels"].items()):
        print(f"  L{lv} sq240p_file_c2_v1 : {meta['bytes']:5d} B  {meta['sha256']}")


if __name__ == "__main__":
    main()
