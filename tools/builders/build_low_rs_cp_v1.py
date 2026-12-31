#!/usr/bin/env python3
"""Clean-Room Builder for Wave 46 Live-Toggleable Zero-Crop Full-Frame Low Rolling Shutter CP Engine
(low_rs_cp_c2_v1, Levels 16/17, cpapp-b.bin).

Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)

Zero-Crop Full-Frame Low Rolling Shutter (ZERO av-cam.bin, ZERO libmpr.so, ZERO DMM, ZERO BKID, ZERO paid licenses!):
  - Control Mailbox @ 0x00117000 (default-OFF 'LRS0' = 0x4C525330):
      * 0x4C525330 ('LRS0'): 100% Stock Sony readout across all modes (27.40 ms 7K 4K / 9.13 ms 12b FF HD)
      * 0x4C525331 ('LRS1') or alias 0x46460001:
          - 0x08c0 (FF 4K 23.98p): 8-lane MODE_SEL=0x08 3504x1972 NO-ROI -> 4336x2438 -> 3840x2160
                                   H=357.5, V=4200*2=8400, T_act=9.792 ms (-64.3%), T_s3=12.463 ms (+29.25 ms), 0E/0W Oracle!
          - 0x0880 (FF 4K 25.00p): H=356+44/101, V=4040*2=8080, T_act=9.762 ms (-64.3%), T_s3=12.426 ms (+27.57 ms), 0E/0W Oracle!
          - 0x0880 (FF 4K 29.97p): H=356+1/60, V=3374*2=6748, T_act=9.751 ms (-64.4%), T_s3=12.411 ms (+20.96 ms), 0E/0W Oracle!
          - 0x0821 (FF 4K 50/60p): Gate 2G 3504x1972 -> 3840x2160 (in_5060p==1; APS-C 25/30p stays 100% Stock!),
                                   T_act=9.762/9.751 ms, T_s3=12.426/12.411 ms, 0E/0W Oracle!
          - 0x0b20 (FF HD 25/30/50/60p) & 0x0bc0 (FF HD 23.98p): Stock 11-bit col 7 MS=0x13 2334x1314 keeping stock
                                   2160x1218 EIS-ready CamCore LRC (0x00D5AAF8), T_act=6.497..6.524 ms (-28.6%), 0E/0W Oracle!
  - Strictly inside Lab CP RX cave 0x00C2F400..0x00C2FD80 (leaves 0x00C2FD80..0x00C2FEFF free for @rs-gyro-isp!).
  - Strictly skips Wake-Heal receipt 0x00117380..0x001173BF; 100% of static words inside WH_LAB_SCAN_REGIONS[5]
    and 100% of non-zero hook words already covered by existing compiled cp_wake_heal_lab_c2_v1!
  - Dual-deploys expected_words_low_rs_cp_c2_v1.h and libJit_c2_level{16,17}_low_rs_cp_c2_v1.so to BOTH
    a7cii-open-gate-test and a7cii-open-gate-kit-v1 (respecting A7CII_HELPER_DIR / A7CII_OUT_C2 overrides).
"""
from __future__ import annotations

import hashlib
import json
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True

_THIS = Path(__file__).resolve()
_HERE = _THIS.parent
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))

import _paths  # noqa: E402
_paths.ensure_sys_paths()

import capstone  # noqa: E402
import cp_oracle as co  # noqa: E402
import verify_wave23_envelope as w23  # noqa: E402
import build_gate2f_8lane as g2f  # noqa: E402
import build_cp_wake_heal_lab_v1 as whl  # noqa: E402

PY          = _paths.PY
CPAPP       = _paths.CPAPP
LIBSC_P     = _paths.LIBSENCORE
HELPER      = _paths.HELPER_DIR
HELPER_C2   = _paths.HELPER_C2_DIR
DESIGNS_DIR = _paths.DESIGNS_DIR
SRC_DIR     = _paths.SRC_DIR
WORK_DIR    = _paths.work_dir("build_low_rs_cp_v1")

# Mirror to sibling kit(s) only when running in default workspace (not overridden by env vars)
_SIBLING_CT6S = [
    _paths.MOD_ROOT / name / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
    for name in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1")
]
_SIBLING_DESIGNS = [
    _paths.MOD_ROOT / name / "windows" / "tools" / "modding" / "designs"
    for name in ("a7cii-open-gate-test", "a7cii-open-gate-kit-v1")
]
MIRROR_H   = [] if os.environ.get("A7CII_HELPER_DIR")  else [p / "helper"    for p in _SIBLING_CT6S if (p / "helper").is_dir()]
MIRROR_C2  = [] if os.environ.get("A7CII_OUT_C2")      else [p / "helper_c2" for p in _SIBLING_CT6S if (p / "helper_c2").is_dir()]
MIRROR_DES = [] if os.environ.get("A7CII_DESIGNS_DIR") else [p               for p in _SIBLING_DESIGNS if p.is_dir()]

DESIGN                = "low_rs_cp_c2_v1"
BASE                  = 0x00108000
DRV_RX_BASE           = 0x00C2F400
DRV_RX_LIMIT          = 0x00C2FD80  # 2,432 B budget; strictly < 0x00C2FD80 (@rs-gyro-isp / af_spot / evffill)!

LRS_REG_VA            = 0x00117000
LRS_REG_OFF           = 0x4C525330  # 'LRS0' (default OFF at L16 load!)
LRS_REG_ON            = 0x4C525331  # 'LRS1'
LRS_REG_FF60P_ALIAS   = 0x46460001  # ff60p_menu compat ON alias

LRS_ADDR_CFG          = 0x00117040
LRS_ADDR_STATE        = 0x00117140
LRS_ADDR_SPI_4K       = 0x00117220
LRS_ADDR_JOBS         = 0x001172B0
# 0x00117380..0x001173BF strictly RESERVED/ZERO for Wake-Heal receipt!
LRS_ADDR_ZPD_OPB      = 0x00117400
LRS_ADDR_BUNDLES      = 0x00117500
LRS_ADDR_DFE_BASE     = 0x00117BA0
# Runtime-unpacked scratch strictly inside 0x00118000..0x0011CEFF (skipped by Wake-Heal scanner!)
LRS_ADDR_REC_BASE     = 0x00118000
LRS_ADDR_CC_4K        = 0x00118800
# Static RLE deltas strictly inside 0x0011CF00..0x00122FFF (WH_LAB_SCAN_REGIONS[4])
LRS_ADDR_DELTAS       = 0x0011CF00
LRS_ADDR_DELTAS_LIM   = 0x00123000

LRS_BUNDLE_STRIDE     = 0x150
LRS_REC_STRIDE        = 0x170

# Wave 30 cp_wake_heal_lab_c2_v1 static scan regions (100% of zero-stock writes must sit inside these!)
WH_LAB_SCAN_REGIONS = (
    (0x00C2F3E0, 0x00C2FF00),
    (0x00C2FF40, 0x00C30000),
    (0x00117000, 0x00117380),
    (0x00117400, 0x00117D80),
    (0x0011CF00, 0x00123000),
)

# Exact 0.000 ppm stock IMX710 11-bit HV tuples (0 overclock!)
HV_24P = (357, 4200, 1,   2,  1, 0)  # H=357.500000, V=4200 (*2=8400 -> 23.976024p; *1 -> 47.952048p)
HV_25P = (356, 4040, 1, 101, 44, 0)  # H=356.435644, V=4040 (*2=8080 -> 25.000000p; *1 -> 50.000000p)
HV_30P = (356, 3374, 1,  60,  1, 0)  # H=356.016667, V=3374 (*2=6748 -> 29.970030p; *1 -> 59.940060p)

cp  = CPAPP.read_bytes()
mdt = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)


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


def make_rle_delta_stream(src_words: list[int], dst_words: list[int]) -> bytes:
    assert len(src_words) == len(dst_words)
    out = bytearray()
    n = len(src_words)
    i = 0
    while i < n:
        if src_words[i] == dst_words[i]:
            i += 1
            continue
        start = i
        while i < n and src_words[i] != dst_words[i]:
            i += 1
        cnt = i - start
        out += struct.pack("<I", (cnt << 16) | start)
        for j in range(start, i):
            out += struct.pack("<I", dst_words[j])
    out += struct.pack("<I", 0)
    assert (len(out) & 3) == 0
    return bytes(out)


def diff_span(va0: int, new_bytes: bytes) -> list[tuple[int, bytes, bytes]]:
    a0 = va0 & ~3
    a1 = (va0 + len(new_bytes) + 3) & ~3
    orig = bytearray(rd(a0, a1 - a0))
    mod  = bytearray(orig)
    mod[va0 - a0 : va0 - a0 + len(new_bytes)] = new_bytes
    out = []
    for off in range(0, len(orig), 4):
        ob, nb = bytes(orig[off : off + 4]), bytes(mod[off : off + 4])
        if ob != nb:
            out.append((a0 + off, ob, nb))
    return out


def append_zero_blob(words: list, va0: int, blob: bytes) -> None:
    assert (va0 & 3) == 0
    pad = blob + b"\x00" * ((-len(blob)) & 3)
    for off in range(0, len(pad), 4):
        nw = pad[off : off + 4]
        if nw != b"\x00\x00\x00\x00":
            va = va0 + off
            assert not (0x00117380 <= va < 0x001173C0), f"Forbidden write into Wake-Heal receipt @ 0x{va:08x}!"
            assert any(lo <= va < hi for lo, hi in WH_LAB_SCAN_REGIONS), (
                f"Static zero-stock write @ 0x{va:08x} outside WH_LAB_SCAN_REGIONS!"
            )
            assert rd(va, 4) == b"\x00\x00\x00\x00", f"Expected zero RAM @ 0x{va:08x}!"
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
            assert sh_sz == 0, f"Forbidden non-empty ELF32 section {nm}: {sh_sz} B!"
        if sh_type == 2:
            str_off = struct.unpack_from("<I", elf_bytes, e_shoff + sh_link * e_shent + 16)[0]
            for off in range(sh_off, sh_off + sh_sz, 16):
                st_name, st_val = struct.unpack_from("<II", elf_bytes, off)
                snm = elf_bytes[str_off + st_name : elf_bytes.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in names:
                    syms[snm] = st_val & ~1
    return syms


def audit_elf64_so(so_bytes: bytes, name: str) -> None:
    """Verify DT_SONAME=libJit.so, 0 unexpected undefined dynsyms (only libsencore.so imports), <= 65,520 B."""
    assert len(so_bytes) <= 65520, f"{name} exceeds 65,520 B: {len(so_bytes)} B"
    assert so_bytes[:4] == b"\x7fELF" and so_bytes[4] == 2
    e_shoff = struct.unpack_from("<Q", so_bytes, 0x28)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", so_bytes, 0x3A)
    shstr_off = struct.unpack_from("<Q", so_bytes, e_shoff + e_shstr * e_shent + 24)[0]
    dynsym_off = dynsym_sz = dynstr_off = dynamic_off = dynamic_sz = 0
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type = struct.unpack_from("<II", so_bytes, sh)
        sh_off, sh_sz = struct.unpack_from("<QQ", so_bytes, sh + 24)
        nm = so_bytes[shstr_off + sh_name : so_bytes.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if sh_type == 11:
            dynsym_off, dynsym_sz = sh_off, sh_sz
        elif nm == ".dynstr":
            dynstr_off = sh_off
        elif sh_type == 6:
            dynamic_off, dynamic_sz = sh_off, sh_sz

    soname = None
    for off in range(dynamic_off, dynamic_off + dynamic_sz, 16):
        tag, val = struct.unpack_from("<qQ", so_bytes, off)
        if tag == 0:
            break
        if tag == 14:  # DT_SONAME
            soname = so_bytes[dynstr_off + val : so_bytes.index(b"\x00", dynstr_off + val)].decode("ascii")
    assert soname == "libJit.so", f"{name} DT_SONAME={soname!r} != 'libJit.so'"

    undefs = []
    for off in range(dynsym_off, dynsym_off + dynsym_sz, 24):
        st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", so_bytes, off)
        if st_name and st_shndx == 0:
            sym = so_bytes[dynstr_off + st_name : so_bytes.index(b"\x00", dynstr_off + st_name)].decode("ascii")
            undefs.append(sym)
    bad_builtins = [s for s in undefs if s in ("memcpy", "memset", "memmove", "memcmp", "abort", "__stack_chk_fail")]
    assert not bad_builtins, f"{name} linked forbidden libc builtins: {bad_builtins}"
    allowed_libsencore = {"_Z9dmm_allocjPj", "_Z8dmm_freej", "sen_dma_transfer", "sen_dma_cache_clean"}
    bad_undefs = [s for s in undefs if s not in allowed_libsencore]
    assert not bad_undefs, f"{name} unexpected undefined dynsyms: {bad_undefs}"
    # Confirm every imported symbol exists verbatim in Ver. 2.01 libsencore.so!
    sc_bytes = LIBSC_P.read_bytes()
    for sym in undefs:
        assert (sym.encode("ascii") + b"\x00") in sc_bytes, f"{name} imports {sym!r} missing from libsencore.so!"


def make_ms08_16x9_bundle(vmult: int, ntsc_hv_t: tuple, pal_hv_t: tuple) -> bytes:
    """Gate 2G silicon-proven 8-lane MODE_SEL=0x08 3504x1972 NO-ROI bundle (100.00% Zero-Crop FF 16:9)."""
    h_act  = 1972
    v_m    = (2344 - h_act) // 2   # 186 (Bayer-even!)
    crop_y = (2336 - h_act) // 2   # 182 (Bayer-even!)
    crop = bytearray(20)
    struct.pack_into("<IHHHH", crop, 0, 4, 0, crop_y, 0, 0)
    struct.pack_into("<HH", crop, 16, 0xFFFF, 0)
    meta = get_row(co.ADDR_IMX710_META_TBL, 28, 23)
    struct.pack_into("<HH", meta, 6, 3, 3)
    zalign = get_row(co.ADDR_IMX710_ZAF_ALIGN, 14, 5)
    struct.pack_into("<H", zalign, 8, 2 * crop_y + 1)
    tbl_b = get_row(co.ADDR_IMX710_TBL_B, 28, 5)
    struct.pack_into("<I", tbl_b, 0, 0)       # cls = 0 (Movie)
    tbl_b[8]  = vmult                         # vmult = 2 for 24/25/30p, 1 for 50/60p
    tbl_b[10] = 11                            # 11-bit ADC
    stride  = struct.pack("<III", 0, 2, 1760)
    ntsc_hv = struct.pack("<IIBBBBIIBBBB", *(ntsc_hv_t * 2))
    pal_hv  = struct.pack("<IIBBBBIIBBBB", *(pal_hv_t  * 2))
    win0 = get_row(co.ADDR_IMX710_WIN0_TBL, 38, 5)
    struct.pack_into("<HHH", win0, 24, v_m, h_act, v_m)
    win1    = get_row(co.ADDR_IMX710_WIN1_TBL, 38, 5)
    zaf_out = get_row(co.ADDR_IMX710_ZAF_OUT, 16, 5)
    ro      = get_row(co.ADDR_IMX710_RO_TBL, 20, 5)
    struct.pack_into("<H", ro, 16, (2358 // 2) + 20)  # 1199
    return pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro)


def make_ms13_hd_bundle(ntsc_hv_t: tuple, pal_hv_t: tuple) -> bytes:
    """Stock 0x0ae0 (col 7, MS=0x13, 11-bit 8-lane 3x3 2334x1314) bundle for 0x0b20/0x0bc0 FF HD Low-RS (6.50 ms)."""
    idx_ae0 = 11
    crop    = get_row(co.ADDR_IMX710_CROP_TBL,   20, idx_ae0)
    meta    = get_row(co.ADDR_IMX710_META_TBL,   28, idx_ae0)
    zalign  = get_row(co.ADDR_IMX710_ZAF_ALIGN,  14, idx_ae0)
    tbl_b   = get_row(co.ADDR_IMX710_TBL_B,      28, idx_ae0)
    stride  = get_row(co.ADDR_IMX710_TBL_STRIDE, 12, idx_ae0)
    ntsc_hv = struct.pack("<IIBBBBIIBBBB", *(ntsc_hv_t * 2))
    pal_hv  = struct.pack("<IIBBBBIIBBBB", *(pal_hv_t  * 2))
    win0    = get_row(co.ADDR_IMX710_WIN0_TBL,   38, idx_ae0)
    win1    = get_row(co.ADDR_IMX710_WIN1_TBL,   38, idx_ae0)
    zaf_out = get_row(co.ADDR_IMX710_ZAF_OUT,    16, idx_ae0)
    ro      = get_row(co.ADDR_IMX710_RO_TBL,     20, idx_ae0)
    return pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro)


def get_stock_dfe_tails() -> dict[int, tuple[int, int]]:
    base_ram, _ = co.build_base_cp_ram()
    sim = co.ARMv7ROracleSim(bytearray(base_ram))
    res = {}
    mva = 0x02610900
    for mid in (0x0880, 0x08C0, 0x0821, 0x0B20, 0x0BC0):
        sim.write_u32(mva, mid)
        ptr = sim.call(0x00874094, r0=0, r1=0, r2=mva)
        assert ptr >= BASE, f"DfeCoreCtrl_GetPtr(0x{mid:04x}) returned invalid ptr 0x{ptr:x}"
        res[mid] = (sim.read_u32(ptr + 16), sim.read_u32(ptr + 20))
    return res


def compile_thumb_driver(tmp_root: Path) -> tuple[bytes, dict[str, int]]:
    tramp_syms = [
        "tramp_vt18", "tramp_vt1c", "tramp_vt20", "tramp_vt24",
        "tramp_otp_hv", "tramp_write_spi", "lrs_is_col_changed",
        "lrs_slvsec_hold", "lrs_slvsec_restart", "tramp_is_apsc",
        "tramp_cc_head", "tramp_cc_zaf", "tramp_dfe_get", "tramp_dfe_ptr",
        "tramp_sel_50p_a", "tramp_sel_50p_b", "tramp_sel_25p_a", "tramp_sel_25p_b",
    ]
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    with tempfile.TemporaryDirectory(dir=tmp_root, prefix="_lrs_cp_") as td_s:
        td = Path(td_s)
        ld_drv  = td / "lrs_drv.ld"
        drv_o   = td / "lrs_drv.o"
        drv_elf = td / "lrs_drv.elf"
        drv_bin = td / "lrs_drv.bin"
        ld_drv.write_text(f"""ENTRY(tramp_vt18)
sym_vt18_cont         = 0x0098cd8b;
sym_vt1c_cont         = 0x0098cda5;
sym_vt20_cont         = 0x0098cdc5;
sym_vt24_cont         = 0x0098cdeb;
sym_otp_hv_cont       = 0x0098d2bb;
sym_write_spi_cont    = 0x0098c80f;
sym_is_apsc_cont      = 0x0098b079;
sym_cc_head_cont      = 0x002731ff;
sym_cc_zaf_cont       = 0x002736bf;
sym_dfe_get_cont      = 0x00873fb5;
sym_dfe_ptr_cont      = 0x00874099;
sym_sel_50p_a_cont    = 0x00b29b65;
sym_sel_50p_b_cont    = 0x00b29b79;
sym_sel_25p_a_cont    = 0x004c01d5;
sym_sel_25p_b_cont    = 0x004c02ad;
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.tramps))
        KEEP(*(.text.lrs_is_col_changed))
        KEEP(*(.text.lrs_slvsec_hold))
        KEEP(*(.text.lrs_slvsec_restart))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

        cc_thumb = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
            "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-ffunction-sections",
            "-Wall", "-Wextra", "-Werror",
        ]
        for cmd in (
            cc_thumb + ["-c", str(SRC_DIR / "low_rs_cp_drv.c"), "-o", str(drv_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5", "-nostdlib",
             f"-Wl,-T,{ld_drv}", "-Wl,--gc-sections", "-Wl,--build-id=none", str(drv_o), "-o", str(drv_elf)],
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
            f"Driver RX cave overflow: {len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B"
        )
        assert all(b == 0 for b in cp[DRV_RX_BASE - BASE : DRV_RX_BASE - BASE + len(drv_padded)]), (
            "Non-zero firmware bytes inside RX cave!"
        )
        insns = list(mdt.disasm(drv_code, DRV_RX_BASE))
        assert sum(i.size for i in insns) == len(drv_code), "Capstone Thumb decode gap!"
        bad_64 = [
            f"0x{i.address:08x}: {i.mnemonic} {i.op_str}"
            for i in insns
            if i.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in i.op_str
        ]
        assert not bad_64, f"Forbidden non-stack ldrd/strd: {bad_64}"
        bad_fp = [f"0x{i.address:08x}: {i.mnemonic} {i.op_str}" for i in insns if i.mnemonic.startswith("v")]
        assert not bad_fp, f"Forbidden VFP/FP instruction: {bad_fp}"
        return drv_padded, syms


def verify_oracle_invariants(doc: dict) -> None:
    """Run unmodified ARMv7-R cp_oracle.py + ALL Invariants A-P across ALL 9 active modes (strictly 0E / 0W!)."""
    print("=== [ORACLE] Verifying Invariants A-P across ALL 9 active Low-RS modes (strictly 0E / 0W) ===")
    base_ram, base_meta = co.build_base_cp_ram()

    # Flip control mailbox 0x00117000 -> LRS_REG_ON ('LRS1') in an in-memory copy of sites for active evaluation!
    sites_on = []
    for s in doc["sites"]:
        if int(s["ram_address"], 16) == LRS_REG_VA:
            sites_on.append({"ram_address": s["ram_address"], "old": s["old"], "new": struct.pack("<I", LRS_REG_ON).hex()})
        else:
            sites_on.append(s)

    cases = [
        ("4K 23.98p NTSC (0x08c0, 3504x1972 16:9)", 0x08C0, False, 23.976, 3840, 2160, False, 1972, 357.5),
        ("4K 25.00p PAL  (0x0880, 3504x1972 16:9)", 0x0880, True,  25.000, 3840, 2160, False, 1972, 356.0 + 44.0/101.0),
        ("4K 29.97p NTSC (0x0880, 3504x1972 16:9)", 0x0880, False, 29.970, 3840, 2160, False, 1972, 356.0 + 1.0/60.0),
        ("4K 50.00p PAL  (0x0821, 3504x1972 16:9)", 0x0821, True,  50.000, 3840, 2160, False, 1972, 356.0 + 44.0/101.0),
        ("4K 59.94p NTSC (0x0821, 3504x1972 16:9)", 0x0821, False, 59.940, 3840, 2160, False, 1972, 356.0 + 1.0/60.0),
        ("HD 59.94p NTSC (0x0b20, 2334x1314 11b)",  0x0B20, False, 59.940, 1920, 1080, True,  1314, 356.0 + 1.0/60.0),
        ("HD 50.00p PAL  (0x0b20, 2334x1314 11b)",  0x0B20, True,  50.000, 1920, 1080, True,  1314, 356.0 + 44.0/101.0),
        ("HD 47.95p/24p  (0x0bc0, 2334x1314 11b)",  0x0BC0, False, 47.952, 1920, 1080, True,  1314, 357.5),
        ("HD 50.00p PAL  (0x0bc0, 2334x1314 11b)",  0x0BC0, True,  50.000, 1920, 1080, True,  1314, 356.0 + 44.0/101.0),
    ]
    for lbl, mid, is_pal, tfps, vw, vh, allow_lo, act_h, h_avg in cases:
        r = w23.evaluate_invariants_a_through_p(
            base_ram, base_meta, mid, sites_on, is_pal, tfps, vw, vh, allow_lrc_h_below_2160=allow_lo
        )
        n_err = len(r["base_oracle_viols"]) + len(r["invar_errs"])
        n_wrn = len(r["invar_warns"])
        t_act_ms = act_h * (h_avg / 72.0) / 1000.0
        print(
            f"  [{'PASS' if (n_err == 0 and n_wrn == 0) else 'FAIL':4s}] {lbl} | "
            f"act={r['act_wh']:9s} -> LRC={r['lrc_wh']:9s} | "
            f"T_act={t_act_ms:.3f}ms T_s3={r['t_ro_s3_ms']:.3f}/{r['budget_ms']:.3f}ms ({r['margin_ms']:+.2f}ms) | "
            f"FPS={r['actual_fps']:.4f} | 8L={r['spi_8lane']} 64px={r['align_64_ok']} | "
            f"ZAF_ALT={r['zaf_alt_vtot']}/{r['vmax_eff']} | E={n_err} W={n_wrn}"
        )
        assert n_err == 0 and n_wrn == 0, (
            f"Oracle violation on {lbl}:\n  BASE={r['base_oracle_viols']}\n  ERRS={r['invar_errs']}\n  WARNS={r['invar_warns']}"
        )

    # Also prove default-OFF ('LRS0' = 0x4C525330) is 100% stock passthrough across all 5 slots!
    print("=== [ORACLE] Verifying default-OFF ('LRS0') 100% Stock Passthrough ===")
    for lbl, mid, is_pal, tfps, vw, vh, allow_lo, exp_act in [
        ("Stock OFF 0x08c0 24p", 0x08C0, False, 23.976, 3840, 2160, False, "7008x3942"),
        ("Stock OFF 0x0880 30p", 0x0880, False, 29.970, 3840, 2160, False, "7008x3942"),
        ("Stock OFF 0x0821 60p", 0x0821, False, 59.940, 3840, 2160, False, "4608x2592"),
        ("Stock OFF 0x0b20 60p", 0x0B20, False, 59.940, 1920, 1080, True,  "2334x1314"),
    ]:
        r = w23.evaluate_invariants_a_through_p(
            base_ram, base_meta, mid, doc["sites"], is_pal, tfps, vw, vh, allow_lrc_h_below_2160=allow_lo
        )
        n_err = len(r["base_oracle_viols"]) + len(r["invar_errs"])
        n_wrn = len(r["invar_warns"])
        assert r["act_wh"] == exp_act and n_err == 0 and n_wrn == 0, (
            f"Stock OFF failure on {lbl}: act={r['act_wh']} != {exp_act}, E={n_err}, W={n_wrn}"
        )
        print(f"  [PASS] {lbl}: act={r['act_wh']}, T_s3={r['t_ro_s3_ms']:.3f}ms, E=0 W=0")


def main() -> None:
    print(f"=== Building {DESIGN} (Levels 16/17, cpapp-b.bin) ===")
    WORK_DIR.mkdir(parents=True, exist_ok=True)
    HELPER.mkdir(parents=True, exist_ok=True)
    HELPER_C2.mkdir(parents=True, exist_ok=True)
    DESIGNS_DIR.mkdir(parents=True, exist_ok=True)

    drv_padded, syms = compile_thumb_driver(WORK_DIR)
    rx_end = DRV_RX_BASE + len(drv_padded)
    print(
        f"  [THUMB DRV] 0x{DRV_RX_BASE:08x}..0x{rx_end:08x} "
        f"({len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B, free {DRV_RX_LIMIT - rx_end} B)"
    )

    dfe_tails = get_stock_dfe_tails()
    print("  [DFE TAILS] " + ", ".join(f"0x{m:04x}=({w4:#x},{w5:#x})" for m, (w4, w5) in dfe_tails.items()))

    # 1. Shared Gate 2G 8-lane MODE_SEL=0x08 3504x1972 CamCore + ZAF + SPI tables
    spi_4k = bytes(g2f.get_spi_col2_8lane())
    assert spi_4k[0] == 0x08 and spi_4k[2] == 0x00 and (spi_4k[28], spi_4k[108], spi_4k[118]) == (0x00, 0x03, 0x00)
    cc_4k_l, vtot_l = g2f.synth_dual_core_0821_gate2f(False, h_act=1972)
    cc_4k_r, vtot_r = g2f.synth_dual_core_0821_gate2f(True,  h_act=1972)
    assert vtot_l == vtot_r == 2511
    zaf_4k_n = g2f.make_stock_5002_zaf_video_flags(0x00D6D5C0)
    zaf_4k_a = g2f.make_stock_5002_zaf_video_flags(0x00D6D830)

    dl_4k_l  = make_rle_delta_stream(get_words(0x00D564A8, 750), cc_4k_l)
    dl_4k_r  = make_rle_delta_stream(get_words(0x00D57060, 750), cc_4k_r)
    dl_4k_zn = make_rle_delta_stream(get_words(0x00D6D5C0, 156), zaf_4k_n)
    dl_4k_za = make_rle_delta_stream(get_words(0x00D6D830, 156), zaf_4k_a)

    # 2. 5 Row Bundles (1:1 with slots 0..4: 0x0880, 0x08c0, 0x0821, 0x0b20, 0x0bc0)
    b_0880 = make_ms08_16x9_bundle(vmult=2, ntsc_hv_t=HV_30P, pal_hv_t=HV_25P)
    b_08c0 = make_ms08_16x9_bundle(vmult=2, ntsc_hv_t=HV_24P, pal_hv_t=HV_25P)
    b_0821 = make_ms08_16x9_bundle(vmult=1, ntsc_hv_t=HV_30P, pal_hv_t=HV_25P)
    b_0b20 = make_ms13_hd_bundle  (         ntsc_hv_t=HV_30P, pal_hv_t=HV_25P)
    b_0bc0 = make_ms13_hd_bundle  (         ntsc_hv_t=HV_24P, pal_hv_t=HV_25P)

    words: list[tuple[int, bytes, bytes]] = []
    append_zero_blob(words, DRV_RX_BASE, drv_padded)
    # Default-OFF ('LRS0' = 0x4C525330) so loading L16 leaves camera 100% Stock until user toggles ON!
    append_zero_blob(words, LRS_REG_VA, struct.pack("<I", LRS_REG_OFF))
    append_zero_blob(words, LRS_ADDR_CFG, struct.pack("<BBBB I", 46, 5, 0, 0, LRS_REG_OFF))

    # Relocated RW ZPD_OPB (0x00117400): exact stock 31 x 8 B copy with verified slot offsets!
    zpd_buf = bytearray(rd(0x00DEE6B4, 31 * 8))
    assert struct.unpack_from("<IHH", zpd_buf, 10 * 8) == (0x0880, 3, 0)  # +0x54
    assert struct.unpack_from("<IHH", zpd_buf, 11 * 8) == (0x08C0, 3, 0)  # +0x5c
    assert struct.unpack_from("<IHH", zpd_buf, 13 * 8) == (0x0B20, 4, 0)  # +0x6c
    assert struct.unpack_from("<IHH", zpd_buf, 14 * 8) == (0x0BC0, 4, 0)  # +0x74
    assert struct.unpack_from("<IHH", zpd_buf, 24 * 8) == (0x0821, 7, 0)  # +0xc4
    append_zero_blob(words, LRS_ADDR_ZPD_OPB, bytes(zpd_buf))

    append_zero_blob(words, LRS_ADDR_SPI_4K, spi_4k)

    # 5 Row Bundles + Shadow DP Templates @ LRS_ADDR_BUNDLES (stride 0x150 = 336 B -> 0x00117B90 < 0x00117D80!)
    bundle_defs = [
        (0, b_0880,  9),
        (1, b_08c0, 10),
        (2, b_0821, 23),
        (3, b_0b20, 12),
        (4, b_0bc0, 13),
    ]
    for si, bbytes, tidx in bundle_defs:
        bva = LRS_ADDR_BUNDLES + si * LRS_BUNDLE_STRIDE
        assert len(bbytes) == 264
        append_zero_blob(words, bva, bbytes)
        append_zero_blob(words, bva + 0x108, make_shadow_tmpl(bva, tidx))

    # 5 Per-Slot DFE descriptors @ LRS_ADDR_DFE_BASE (0x00117BA0..0x00117C18 < 0x00117D80!)
    for slot, mid in enumerate((0x0880, 0x08C0, 0x0821, 0x0B20, 0x0BC0)):
        rec_va = LRS_ADDR_REC_BASE + slot * LRS_REC_STRIDE
        w4, w5 = dfe_tails[mid]
        dfe_b = struct.pack("<6I", rec_va, rec_va + 0x24, rec_va + 0xF0, rec_va + 0x15C, w4, w5)
        append_zero_blob(words, LRS_ADDR_DFE_BASE + slot * 24, dfe_b)

    # Place all 4 RLE delta streams contiguously inside LRS_ADDR_DELTAS..LRS_ADDR_DELTAS_LIM
    delta_cursor = LRS_ADDR_DELTAS
    def place_delta(blob: bytes) -> int:
        nonlocal delta_cursor
        va = delta_cursor
        append_zero_blob(words, va, blob)
        delta_cursor = (delta_cursor + len(blob) + 7) & ~7
        assert delta_cursor <= LRS_ADDR_DELTAS_LIM, f"Delta RAM overflow: 0x{delta_cursor:x}"
        return va

    va_d = [place_delta(b) for b in (dl_4k_l, dl_4k_r, dl_4k_zn, dl_4k_za)]
    print(f"  [RLE DELTAS] 0x{LRS_ADDR_DELTAS:08x}..0x{delta_cursor:08x} ({delta_cursor - LRS_ADDR_DELTAS} B / {LRS_ADDR_DELTAS_LIM - LRS_ADDR_DELTAS} B)")

    jobs_blob = struct.pack(
        "<" + "4I" * 4,
        0x00D564A8, LRS_ADDR_CC_4K,        3000, va_d[0],
        0x00D57060, LRS_ADDR_CC_4K + 3000, 3000, va_d[1],
        0x00D6D5C0, LRS_ADDR_CC_4K + 6000,  624, va_d[2],
        0x00D6D830, LRS_ADDR_CC_4K + 6624,  624, va_d[3],
    )
    assert len(jobs_blob) == 64
    append_zero_blob(words, LRS_ADDR_JOBS, jobs_blob)

    # struct lrs_drv_state @ LRS_ADDR_STATE (0x00117140, 0xB4 B -> 0x001171F4)
    state_blob = (
        struct.pack(
            "<15I",
            LRS_REG_VA,           # +0x00 reg_va
            LRS_REG_ON,           # +0x04 reg_on_magic
            LRS_REG_FF60P_ALIAS,  # +0x08 reg_alias_magic
            0x018AEB8C,           # +0x0c live_imx_va
            0x01210F4A,           # +0x10 cc_nocache_va
            LRS_ADDR_ZPD_OPB,     # +0x14 zpd_base_va
            0x010FDCB0,           # +0x18 spi_tbl_va
            0x010FE8E0,           # +0x1c col_tbl_va
            0x0039C469,           # +0x20 build_rec_fn
            LRS_ADDR_BUNDLES,     # +0x24 bundles_va
            LRS_ADDR_DFE_BASE,    # +0x28 dfe_base_va
            LRS_ADDR_REC_BASE,    # +0x2c rec_base_va
            LRS_ADDR_JOBS,        # +0x30 jobs_va
            LRS_ADDR_CC_4K,       # +0x34 cc_4k_va
            LRS_ADDR_SPI_4K,      # +0x38 spi_4k_va
        )
        + struct.pack("<5HH", 0x0880, 0x08C0, 0x0821, 0x0B20, 0x0BC0, 0)   # +0x3c slot_mode[5] + pad
        + struct.pack("<5B", 9, 10, 23, 12, 13)                            # +0x48 slot_idx[5]
        + struct.pack("<5B", 0x54, 0x5C, 0xC4, 0x6C, 0x74)                 # +0x4d zpd_off[5]
        + struct.pack("<5B", 3, 3, 7, 4, 4)                                # +0x52 zpd_stock[5]
        + struct.pack("<5B", 2, 2, 2, 4, 4)                                # +0x57 zpd_lrs[5]
        + struct.pack("<I", 0)                                             # +0x5c pad_dp_align (shadow_dp @ +0x60 8B-aligned!)
        + (b"\x00" * 72)                                                   # +0x60 shadow_dp[18]
        + struct.pack("<16B", 1, 0, 0, 0, 0, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)  # +0xa8 in_5060p=1, active_slot=0xff
    )
    assert len(state_blob) == 0xB8
    append_zero_blob(words, LRS_ADDR_STATE, state_blob)

    # Relocate ZPD_OPB consumers (0x003DD868 & 0x00A3BC52) to RW LRS_ADDR_ZPD_OPB (0 .rodata writes!)
    z1_orig = bytearray(rd(0x003DD868, 0x10)); z1_new = bytearray(z1_orig)
    z1_new[0x00:0x04] = enc_movw_t3(0, LRS_ADDR_ZPD_OPB & 0xFFFF)
    z1_new[0x0A:0x0E] = enc_movt_t1(0, LRS_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x003DD868, bytes(z1_new)))

    z2_orig = bytearray(rd(0x00A3BC52, 0x0C)); z2_new = bytearray(z2_orig)
    z2_new[0x00:0x04] = enc_movw_t3(1, LRS_ADDR_ZPD_OPB & 0xFFFF)
    z2_new[0x06:0x0A] = enc_movt_t1(1, LRS_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x00A3BC52, bytes(z2_new)))

    hook_specs = [
        (0x0098CD86, bytes.fromhex("03460020"),         enc_b_w_t4(0x0098CD86, syms["tramp_vt18"])),
        (0x0098CD9E, bytes.fromhex("03464af67c40"),     enc_b_w_t4(0x0098CD9E, syms["tramp_vt1c"]) + enc_t16(0xBF00)),
        (0x0098CDBE, bytes.fromhex("03464af65c70"),     enc_b_w_t4(0x0098CDBE, syms["tramp_vt20"]) + enc_t16(0xBF00)),
        (0x0098CDE4, bytes.fromhex("03464af68c70"),     enc_b_w_t4(0x0098CDE4, syms["tramp_vt24"]) + enc_t16(0xBF00)),
        (0x0098D2B6, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0098D2B6, syms["tramp_otp_hv"])),
        (0x0098C806, bytes.fromhex("4df6b040c0f20f10"), enc_b_w_t4(0x0098C806, syms["tramp_write_spi"]) + enc_t16(0xBF00) * 2),
        (0x0098CA4C, bytes.fromhex("10784ef6e002"),     enc_b_w_t4(0x0098CA4C, syms["lrs_is_col_changed"]) + enc_t16(0xBF00)),
        (0x0098D6C6, bytes.fromhex("d0f83415"),         enc_b_w_t4(0x0098D6C6, syms["lrs_slvsec_hold"])),
        (0x0098D6D8, bytes.fromhex("90f88116"),         enc_b_w_t4(0x0098D6D8, syms["lrs_slvsec_restart"])),
        (0x0098B072, bytes.fromhex("0146b1f5804f"),     enc_b_w_t4(0x0098B072, syms["tramp_is_apsc"]) + enc_t16(0xBF00)),
        (0x002731F8, bytes.fromhex("016845f22002"),     enc_b_w_t4(0x002731F8, syms["tramp_cc_head"]) + enc_t16(0xBF00)),
        (0x002736B8, bytes.fromhex("016845f21f02"),     enc_b_w_t4(0x002736B8, syms["tramp_cc_zaf"]) + enc_t16(0xBF00)),
        (0x00873FB0, bytes.fromhex("b0b502af"),         enc_b_w_t4(0x00873FB0, syms["tramp_dfe_get"])),
        (0x00874094, bytes.fromhex("80b56f46"),         enc_b_w_t4(0x00874094, syms["tramp_dfe_ptr"])),
        (0x00B29B5C, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x00B29B5C, syms["tramp_sel_50p_a"]) + enc_t16(0xBF00) * 2),
        (0x00B29B70, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x00B29B70, syms["tramp_sel_50p_b"]) + enc_t16(0xBF00) * 2),
        (0x004C01CC, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x004C01CC, syms["tramp_sel_25p_a"]) + enc_t16(0xBF00) * 2),
        (0x004C02A4, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x004C02A4, syms["tramp_sel_25p_b"]) + enc_t16(0xBF00) * 2),
    ]

    word_map: dict[int, tuple[bytes, bytes]] = {}
    word_order: list[int] = []
    for va, ob, nb in words:
        assert va not in word_map, f"Duplicate RAM word @ 0x{va:08x}"
        word_map[va] = (ob, nb)
        word_order.append(va)
    for va, exp_old, new_b in hook_specs:
        got = rd(va, len(exp_old))
        assert got == exp_old, f"Hook stock mismatch @ 0x{va:08x}: got {got.hex()} != {exp_old.hex()}"
        for wva, wob, wnb in diff_span(va, new_b):
            if wva in word_map:
                pob, pnb = word_map[wva]
                word_map[wva] = (pob, bytes(nb_b if nb_b != ob_b else pnb_b for ob_b, pnb_b, nb_b in zip(pob, pnb, wnb)))
            else:
                word_map[wva] = (wob, wnb)
                word_order.append(wva)
    final_words = [(va, word_map[va][0], word_map[va][1]) for va in word_order]

    # CRITICAL INVARIANT: Assert 100% of non-zero hook words are ALREADY covered by compiled cp_wake_heal_lab_c2_v1!
    wh_spans, _ = whl.collect_union_hook_spans(_paths.work_dir("build_og_allfps_v1") / "out")
    wh_hook_addrs = {addr + off for addr, buf in wh_spans for off in range(0, len(buf), 4)}
    non_zero_hooks = [va for va, ob, _ in final_words if ob != b"\x00\x00\x00\x00"]
    uncovered = [f"0x{va:08x}" for va in non_zero_hooks if va not in wh_hook_addrs]
    assert not uncovered, f"Hooks missing from compiled cp_wake_heal_lab_c2_v1: {uncovered}"
    print(f"  [WAKE-HEAL] {len(non_zero_hooks)}/{len(non_zero_hooks)} non-zero hook words 100% covered by cp_wake_heal_lab_c2_v1!")

    # Assert 0 writes in reserved Wake-Heal receipt & @rs-gyro-isp cave
    for va, _, _ in final_words:
        assert not (0x00117380 <= va < 0x001173C0), f"Forbidden Wake-Heal receipt write @ 0x{va:08x}"
        assert not (0x00C2FD80 <= va < 0x00C30000), f"Forbidden write past 0x00C2FD80 @ 0x{va:08x}"

    guards = [
        (0x0098CD8C, rd(0x0098CD8C, 16)), (0x0098C810, rd(0x0098C810, 16)),
        (0x0098CA58, rd(0x0098CA58, 16)), (0x0098D6E0, rd(0x0098D6E0, 16)),
        (0x0098B07C, rd(0x0098B07C, 16)), (0x00273200, rd(0x00273200, 16)),
        (0x002736C0, rd(0x002736C0, 16)), (0x00873FB8, rd(0x00873FB8, 16)),
        (0x0087409C, rd(0x0087409C, 16)), (0x00DE99D4, rd(0x00DE99D4, 16)),
        (0x00DEE6B4, rd(0x00DEE6B4, 16)), (0x00116FF0, b"\x00" * 16),
        (0x00117380, b"\x00" * 16),       (0x00123000, b"\x00" * 16),
    ]
    for ga, gb in guards:
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:x} overlaps site 0x{va:x}"

    print(f"  [CP WORDS] total={len(final_words)} words ({len(non_zero_hooks)} hooks + {len(final_words)-len(non_zero_hooks)} cave/RAM)")

    doc = {
        "design": DESIGN,
        "build": "a7c2_201",
        "title": "Wave 46 Live-Toggleable Zero-Crop Full-Frame Low Rolling Shutter CP Engine (4K 9.75-9.79 ms + HD 6.50-6.52 ms)",
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, strictly volatile RAM-only (0 BKID, 0 NAND, 0 NVRAM, 0 paid licenses)",
        "generated_by": "tools/builders/build_low_rs_cp_v1.py",
        "ctrl_register": f"0x{LRS_REG_VA:08x}",
        "ctrl_off": f"0x{LRS_REG_OFF:08x}",
        "ctrl_on": f"0x{LRS_REG_ON:08x}",
        "ctrl_alias_on": f"0x{LRS_REG_FF60P_ALIAS:08x}",
        "native_mode_ids": ["0x0880", "0x08c0", "0x0821", "0x0b20", "0x0bc0"],
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{rx_end:08x} ({len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B)",
        "rw_ram": f"0x{LRS_REG_VA:08x}..0x{delta_cursor:08x}",
        "wake_heal_receipt_reserved": "0x00117380..0x001173bf (64 B free)",
        "hook_count": len(non_zero_hooks),
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }

    # Run concrete ARMv7-R Silicon Oracle Invariants A-P BEFORE emitting artifacts!
    verify_oracle_invariants(doc)

    # Emit design JSON (primary + mirror)
    des_path = DESIGNS_DIR / f"{DESIGN}.json"
    des_txt = json.dumps(doc, indent=1) + "\n"
    des_path.write_text(des_txt, encoding="utf-8", newline="\n")
    for dst_d in MIRROR_DES:
        if dst_d.resolve() != DESIGNS_DIR.resolve():
            _paths.safe_copy2(des_path, dst_d / des_path.name)

    # Emit canonical expected_words_low_rs_cp_c2_v1.h (primary + mirror)
    hdr_lines = [
        f"/* Generated by tools/builders/build_low_rs_cp_v1.py: {DESIGN}. Strictly volatile RAM-only. */",
        f'#define WORDS_DESIGN "{DESIGN}"',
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
    hdr_path = HELPER / f"expected_words_{DESIGN}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="utf-8", newline="\n")
    hdr_sha = hashlib.sha256(hdr_path.read_bytes()).hexdigest()
    for dst_h in MIRROR_H:
        if dst_h.resolve() != HELPER.resolve():
            _paths.safe_copy2(hdr_path, dst_h / hdr_path.name)
            assert hashlib.sha256((dst_h / hdr_path.name).read_bytes()).hexdigest() == hdr_sha
    print(f"  [HEADER] {hdr_path.name} ({len(final_words)} words, SHA256={hdr_sha})")

    # Compile Level 16 (apply) & Level 17 (put-back) .so with Issue #19 freestanding flags
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-mno-outline-atomics", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_sig = struct.pack("<I", LRS_REG_VA) + b"\x00\x00\x00\x00" + struct.pack("<I", LRS_REG_OFF)
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    for lv in (16, 17):
        out_so = HELPER_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        cmd = cc_so + [
            f"-DLEVEL={lv}",
            f'-DWORDS_H="{hdr_path.as_posix()}"',
            "readcheck.c",
            str(LIBSC_P),
            "-o",
            str(out_so),
        ]
        r = subprocess.run(cmd, cwd=HELPER, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        assert DESIGN.encode("ascii") in raw_so and embed_sig in raw_so
        audit_elf64_so(raw_so, out_so.name)
        sha = hashlib.sha256(raw_so).hexdigest()
        for dst_c2 in MIRROR_C2:
            if dst_c2.resolve() != HELPER_C2.resolve():
                _paths.safe_copy2(out_so, dst_c2 / out_so.name)
                assert hashlib.sha256((dst_c2 / out_so.name).read_bytes()).hexdigest() == sha
        print(f"  [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")

    print(f"=== {DESIGN} BUILD + ORACLE A-P + DUAL-KIT DEPLOY PASSED! ===")


if __name__ == "__main__":
    main()
