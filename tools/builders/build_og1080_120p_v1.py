#!/usr/bin/env python3
"""Clean-Room Builder for Wave 29 Fixed 1080p 3:2 Open Gate @ 119.88p NTSC & 100p PAL
(og1080_120p_c2_v1, Candidate A4).

Wave 29 Fixes:
  - libmpr.so DefStruct::FrameRate enum fixed to fr in {8 (100.000p PAL), 9 (119.880p NTSC)}
    (proven across SetEncOpenParam, SetEncOpenParam2 -> ConvertFrameRateForCodec 0x2c3b78,
     ConvertFrameRateToNumer 0x2c3d0c, and MP4TrackMerge 0x21f328 -> table 0x2d5d78).
  - Dynamic evffill_c2_v1 LiveView 3:2 coupling via OG_MODE_REG_CP (0x00115780).

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 appFw.so, 0 paid commercial licenses, <= 65,520 B, DT_SONAME=libJit.so).
Builds BOTH paired modules:
  1. og1080_120p_cp_c2_v1   (Level 16/17, cpapp-b.bin)
  2. og1080_120p_file_c2_v1 (Level 19/20, av-cam.bin + libmpr.so)
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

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

import verify_wave23_envelope as w23  # noqa: E402
import verify_1080_120p_oracle as w28o  # noqa: E402

sys.dont_write_bytecode = True

OUT_DIR  = _paths.work_dir("build_og1080_120p_v1") / "out"
SRC_DIR  = _paths.SRC_DIR
PY       = _paths.PY
CPAPP    = _paths.CPAPP
AVCAM    = _paths.AVCAM
LIBMPR   = _paths.LIBMPR
LIBSC_P  = _paths.LIBSENCORE
KIT_HLP  = _paths.HELPER_DIR

BASE                  = 0x00108000
DRV_RX_BASE           = 0x00C2F400
DRV_RX_LIMIT          = 0x00C2FD80

OG12_ADDR_REG         = 0x00117000
OG12_REG_ON           = 0x4F473132   # 'OG12'
OG12_REG_OFF          = 0x46460000
OG12_ADDR_CFG         = 0x00117040
OG12_ADDR_STATE       = 0x00117140
OG12_ADDR_SPI_BASE    = 0x00117200
OG12_ADDR_JOBS        = 0x00117300
OG12_ADDR_ZPD_OPB     = 0x00117400
OG12_ADDR_ZPD_0AE0    = 0x00117464
OG12_ADDR_BUNDLE      = 0x00117500
OG12_ADDR_SHADOW_TMPL = OG12_ADDR_BUNDLE + 264
OG12_ADDR_REC_AE0     = 0x0011A800 + 30 * 0x170
OG12_ADDR_CC_HEAD     = 0x0011D800
OG12_ADDR_CC_ZAF_NORM = 0x0011F800
OG12_ADDR_DELTAS      = 0x00120800
OG12_ADDR_DELTAS_LIM  = 0x00123000

MPR_CAVE_BASE         = 0x2E4700
MPR_CAVE_LIMIT        = 0x2E4AB0

cp   = CPAPP.read_bytes()
av   = AVCAM.read_bytes()
mpr  = LIBMPR.read_bytes()
mdt  = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

FORBIDDEN_LSE = ("ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin", "swp", "cas")
FP_SIMD_RE = re.compile(r"\b[vqdshb](?:[0-9]|[12][0-9]|3[01])\b")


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


def enc_t32(hw1, hw2): return struct.pack("<HH", hw1, hw2)
def enc_t16(hw):       return struct.pack("<H", hw)


def enc_movw_t3(rd_reg, imm16):
    return enc_t32(0xF240 | (((imm16 >> 11) & 1) << 10) | ((imm16 >> 12) & 0xF),
                   (((imm16 >> 8) & 7) << 12) | (rd_reg << 8) | (imm16 & 0xFF))


def enc_movt_t1(rd_reg, imm16):
    return enc_t32(0xF2C0 | (((imm16 >> 11) & 1) << 10) | ((imm16 >> 12) & 0xF),
                   (((imm16 >> 8) & 7) << 12) | (rd_reg << 8) | (imm16 & 0xFF))


def enc_b_w_t4(pc, target):
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return enc_t32(0xF000 | (S << 10) | ((diff >> 12) & 0x3FF), 0x9000 | (J1 << 13) | (J2 << 11) | ((diff >> 1) & 0x7FF))


def enc_bl_t1(pc, target):
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S, I1, I2 = (diff >> 24) & 1, (diff >> 23) & 1, (diff >> 22) & 1
    J1, J2 = (~I1 ^ S) & 1, (~I2 ^ S) & 1
    return enc_t32(0xF000 | (S << 10) | ((diff >> 12) & 0x3FF), 0xD000 | (J1 << 13) | (J2 << 11) | ((diff >> 1) & 0x7FF))


def enc_a64_b(pc, target):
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


def build_cand_a4_tables():
    e_blk, act_w, act_h, dw, x_in_m = 4, 2134, 1422, -192, 6
    v_m, v_ob = 4, 10
    h_mid = act_h + 2 * v_m
    h_in  = h_mid + v_ob
    crop_y = 781 - v_m - (act_h // 2)
    za4 = 3 * crop_y + 1
    r0006_07 = za4 + 76
    r0008_09 = (h_mid + 2 + 2) // 2
    r000e = e_blk
    r0010 = 49 - e_blk
    r0019 = 59 - e_blk
    zaf_h = 2 * r0010 - 1
    assert (r0006_07 % 6) == 5 and (r0006_07 % 4) == 3 and (r0006_07 - 48 * r000e) == 83

    spi = bytearray(rd(0x010FDCB0 + r * 0x18 + 4 + 3, 1)[0] for r in range(129))
    for row, exp_va, exp_stock in (
        (0,   0x011F82D6, 0x09),
        (2,   0x011F82E6, 0x00),
        (28,  0x011F845E, 0x01),
        (108, 0x011F8672, 0x00),
        (118, 0x011F86A6, 0x08),
    ):
        got_va = struct.unpack_from("<I", rd(0x010FDCB0 + row * 0x18, 4))[0]
        assert got_va == exp_va and spi[row] == exp_stock, f"SPI col 3 row {row} mismatch"
    spi[2]   = 0x05
    spi[3]   = r0006_07 & 0xFF
    spi[4]   = (r0006_07 >> 8) & 0xFF
    spi[5]   = r0008_09 & 0xFF
    spi[6]   = (r0008_09 >> 8) & 0xFF
    spi[7]   = r000e
    spi[8]   = r0010
    spi[10]  = r0019
    spi[28]  = 0x00
    spi[108] = 0x03
    spi[118] = 0x00

    x_crop_start = 12 + (-dw // 2)
    crop_x = (2334 - act_w) // 2
    assert x_crop_start == 108 and crop_x == 100

    crop = get_row(0x00DE9A4C, 20, 11)
    struct.pack_into("<IHHHH", crop, 0, 18, crop_x, crop_y, 0, 0)
    struct.pack_into("<H", crop, 18, r000e)
    meta = get_row(0x00DEA8D4, 28, 11)
    zalign = get_row(0x00EE0ABE, 14, 11)
    struct.pack_into("<HHH", zalign, 6, 3 * crop_x + 4, za4, 1)
    struct.pack_into("<H", zalign, 12, 19 + 48 * r000e)
    tbl_b = get_row(0x00DE9CA4, 28, 6)
    struct.pack_into("<I", tbl_b, 0, 0)
    stride  = get_row(0x00DE9FEC, 12, 11)
    ntsc_hv = get_row(0x00DEA154, 24, 11)
    pal_hv  = get_row(0x00DEA424, 24, 11)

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
        zaf_h=zaf_h, r000e=r000e, crop_y=crop_y, lrc_w=1920, lrc_h=1280, is_msel08=False,
    )
    assert vtot == 1583, f"Unexpected vtot={vtot}"
    zaf_n = w23.synth_zaf_3516_clean(cp, 0x00D6C240, zaf_h, r000e, vtot, w318, alt_mode=False, a4_offset=25)
    zaf_a = w23.synth_zaf_3516_clean(cp, 0x00D6C4B0, zaf_h, r000e, vtot + zaf_h - 25, w318 + zaf_h - 25, alt_mode=True)
    return bytes(spi), bundle, cc_head, zaf_n, zaf_a


def parse_elf32_syms(elf_bytes: bytes, names):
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


def parse_elf64_syms(elf_bytes: bytes, names):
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


def compile_thumb_driver():
    tramp_syms = [
        "tramp_vt18", "tramp_vt1c", "tramp_vt20", "tramp_vt24",
        "tramp_otp_hv", "tramp_write_spi", "og12_is_col_changed",
        "og12_slvsec_hold", "og12_slvsec_restart",
        "tramp_cc_head", "tramp_cc_zaf", "tramp_dfe_get", "tramp_dfe_ptr",
        "tramp_syncrc_og12", "tramp_aspect_og12", "tramp_yc_og12",
    ]
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUT_DIR, prefix="_og12_drv_") as td_s:
        td = Path(td_s)
        ld_drv  = td / "og12_drv.ld"
        drv_c_o = td / "og12_drv_c.o"
        drv_s_o = td / "og12_drv_s.o"
        drv_elf = td / "og12_drv.elf"
        drv_bin = td / "og12_drv.bin"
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
sym_yc_295_case    = 0x004be893;
sym_yc_hd_cont     = 0x004be765;
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.tramps))
        KEEP(*(.text.tramps_hi))
        KEEP(*(.text.og12_is_col_changed))
        KEEP(*(.text.og12_slvsec_hold))
        KEEP(*(.text.og12_slvsec_restart))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

        cc_thumb = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
            "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-ffunction-sections",
            "-Wall", "-Wextra", "-Werror", f"-I{SRC_DIR}",
        ]
        env = dict(os.environ)
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        for cmd in (
            cc_thumb + ["-c", str(_paths.find_file("og1080_120p_cp_drv.c")), "-o", str(drv_c_o)],
            cc_thumb + ["-c", str(_paths.find_file("og1080_120p_cp_tramps.S")), "-o", str(drv_s_o)],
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
        assert sum(i.size for i in insns) == len(drv_code)
        bad_64 = [f"0x{i.address:08x}: {i.mnemonic} {i.op_str}" for i in insns
                  if i.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in i.op_str]
        assert not bad_64, f"Strongly-Ordered unsafe non-stack ldrd/strd in Thumb driver: {bad_64}"
        bad_fp = [f"0x{i.address:08x}: {i.mnemonic} {i.op_str}" for i in insns if i.mnemonic.startswith("v")]
        assert not bad_fp, f"Forbidden FP/VFP instruction in Thumb driver: {bad_fp}"
        return drv_padded, syms


def diff_span(va0: int, new_bytes: bytes):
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


def append_zero_blob(words, va0: int, blob: bytes):
    assert (va0 & 3) == 0
    pad = blob + b"\x00" * ((-len(blob)) & 3)
    for off in range(0, len(pad), 4):
        nw = pad[off:off+4]
        if nw != b"\x00\x00\x00\x00":
            va = va0 + off
            assert rd(va, 4) == b"\x00\x00\x00\x00", f"Expected zero RAM @ 0x{va:08x}!"
            words.append((va, b"\x00\x00\x00\x00", nw))


def build_cp_module() -> dict:
    print("=== [1/2] Building og1080_120p_cp_c2_v1 (Level 16/17, cpapp-b.bin) ===")
    drv_padded, syms = compile_thumb_driver()
    print(f"  [THUMB DRV] 0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} "
          f"({len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B)")

    spi_bytes, bundle, cc_head, zaf_n, zaf_a = build_cand_a4_tables()
    dl_head = make_delta_stream(get_words(0x00D59388, 750), cc_head)
    dl_zn   = make_delta_stream(get_words(0x00D6C240, 156), zaf_n)
    dl_za   = make_delta_stream(get_words(0x00D6C4B0, 156), zaf_a)

    words = []
    append_zero_blob(words, DRV_RX_BASE, drv_padded)
    append_zero_blob(words, OG12_ADDR_REG, struct.pack("<I", OG12_REG_ON))

    zpd_buf = bytearray(rd(0x00DEE6B4, 31 * 8))
    assert struct.unpack_from("<IHH", zpd_buf, 12 * 8) == (0x0AE0, 4, 0)
    append_zero_blob(words, OG12_ADDR_ZPD_OPB, bytes(zpd_buf))

    delta_cursor = OG12_ADDR_DELTAS
    def place(blob: bytes) -> int:
        nonlocal delta_cursor
        va = delta_cursor
        append_zero_blob(words, va, blob)
        delta_cursor = (delta_cursor + len(blob) + 7) & ~7
        assert delta_cursor <= OG12_ADDR_DELTAS_LIM
        return va

    append_zero_blob(words, OG12_ADDR_SPI_BASE, spi_bytes)
    append_zero_blob(words, OG12_ADDR_BUNDLE, bundle)
    append_zero_blob(words, OG12_ADDR_SHADOW_TMPL, make_shadow_tmpl(OG12_ADDR_BUNDLE, 11))

    va_dhead = place(dl_head)
    va_dzn   = place(dl_zn)
    va_dza   = place(dl_za)

    jobs_blob = struct.pack(
        "<" + "4I" * 3,
        0x00D59388, OG12_ADDR_CC_HEAD,             3000, va_dhead,
        0x00D6C240, OG12_ADDR_CC_ZAF_NORM,          624, va_dzn,
        0x00D6C4B0, OG12_ADDR_CC_ZAF_NORM + 624,    624, va_dza,
    )
    assert len(jobs_blob) == 0x30
    append_zero_blob(words, OG12_ADDR_JOBS, jobs_blob)

    state_ptrs_blob = struct.pack(
        "<13I",
        OG12_ADDR_REG, OG12_REG_OFF, 0x018AEB8C, 0x01210F4A, OG12_ADDR_ZPD_0AE0,
        0x010FDCB0, 0x010FE8E0, 0x0039C469, OG12_ADDR_BUNDLE + 0x58,
        OG12_ADDR_SHADOW_TMPL, OG12_ADDR_JOBS, OG12_ADDR_CC_HEAD, OG12_ADDR_REC_AE0,
    )
    append_zero_blob(words, OG12_ADDR_STATE + 0x08, state_ptrs_blob)

    dfe_ae0 = struct.pack(
        "<6I",
        OG12_ADDR_REC_AE0, OG12_ADDR_REC_AE0 + 0x24, OG12_ADDR_REC_AE0 + 0xF0,
        OG12_ADDR_REC_AE0 + 0x15C, 0x00ECB40A, 0x01000000,
    )
    append_zero_blob(words, OG12_ADDR_STATE + 0x48, dfe_ae0)
    append_zero_blob(words, OG12_ADDR_CFG, struct.pack("<BBBBI", 10, 1, 11, 0, 0))

    z1_orig = bytearray(rd(0x003DD868, 0x10)); z1_new = bytearray(z1_orig)
    z1_new[0x00:0x04] = enc_movw_t3(0, OG12_ADDR_ZPD_OPB & 0xFFFF)
    z1_new[0x0A:0x0E] = enc_movt_t1(0, OG12_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x003DD868, bytes(z1_new)))

    z2_orig = bytearray(rd(0x00A3BC52, 0x0C)); z2_new = bytearray(z2_orig)
    z2_new[0x00:0x04] = enc_movw_t3(1, OG12_ADDR_ZPD_OPB & 0xFFFF)
    z2_new[0x06:0x0A] = enc_movt_t1(1, OG12_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x00A3BC52, bytes(z2_new)))

    hook_specs = [
        (0x0098CD86, bytes.fromhex("03460020"),         enc_b_w_t4(0x0098CD86, syms["tramp_vt18"])),
        (0x0098CD9E, bytes.fromhex("03464af67c40"),     enc_b_w_t4(0x0098CD9E, syms["tramp_vt1c"]) + enc_t16(0xBF00)),
        (0x0098CDBE, bytes.fromhex("03464af65c70"),     enc_b_w_t4(0x0098CDBE, syms["tramp_vt20"]) + enc_t16(0xBF00)),
        (0x0098CDE4, bytes.fromhex("03464af68c70"),     enc_b_w_t4(0x0098CDE4, syms["tramp_vt24"]) + enc_t16(0xBF00)),
        (0x0098D2B6, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0098D2B6, syms["tramp_otp_hv"])),
        (0x0098C806, bytes.fromhex("4df6b040c0f20f10"), enc_b_w_t4(0x0098C806, syms["tramp_write_spi"]) + enc_t16(0xBF00) * 2),
        (0x0098CA4C, bytes.fromhex("10784ef6e002"),     enc_b_w_t4(0x0098CA4C, syms["og12_is_col_changed"]) + enc_t16(0xBF00)),
        (0x0098D6C6, bytes.fromhex("d0f83415"),         enc_b_w_t4(0x0098D6C6, syms["og12_slvsec_hold"])),
        (0x0098D6D8, bytes.fromhex("90f88116"),         enc_b_w_t4(0x0098D6D8, syms["og12_slvsec_restart"])),
        (0x002731F8, bytes.fromhex("016845f22002"),     enc_b_w_t4(0x002731F8, syms["tramp_cc_head"]) + enc_t16(0xBF00)),
        (0x002736B8, bytes.fromhex("016845f21f02"),     enc_b_w_t4(0x002736B8, syms["tramp_cc_zaf"]) + enc_t16(0xBF00)),
        (0x00873FB0, bytes.fromhex("b0b502af"),         enc_b_w_t4(0x00873FB0, syms["tramp_dfe_get"])),
        (0x00874094, bytes.fromhex("80b56f46"),         enc_b_w_t4(0x00874094, syms["tramp_dfe_ptr"])),
        (0x004D442C, bytes.fromhex("aaf84800"),         enc_b_w_t4(0x004D442C, syms["tramp_syncrc_og12"])),
        (0x004D4DB6, bytes.fromhex("64f275f2"),         enc_bl_t1 (0x004D4DB6, syms["tramp_aspect_og12"])),
        (0x004BE75C, bytes.fromhex("43f23010c0f2a510"), enc_b_w_t4(0x004BE75C, syms["tramp_yc_og12"]) + enc_t16(0xBF00) * 2),
    ]

    word_map, word_order = {}, []
    for va, ob, nb in words:
        assert va not in word_map
        word_map[va] = (ob, nb); word_order.append(va)
    for va, exp_old, new_b in hook_specs:
        assert rd(va, len(exp_old)) == exp_old
        for wva, wob, wnb in diff_span(va, new_b):
            if wva in word_map:
                pob, pnb = word_map[wva]
                word_map[wva] = (pob, bytes(nb_b if nb_b != ob_b else pnb_b for ob_b, pnb_b, nb_b in zip(pob, pnb, wnb)))
            else:
                word_map[wva] = (wob, wnb); word_order.append(wva)
    final_words = [(va, word_map[va][0], word_map[va][1]) for va in word_order]

    guards = [
        (0x0098CD8C, rd(0x0098CD8C, 16)), (0x0098C810, rd(0x0098C810, 16)),
        (0x0098CA58, rd(0x0098CA58, 16)), (0x0098D6E0, rd(0x0098D6E0, 16)),
        (0x00273200, rd(0x00273200, 16)), (0x002736C0, rd(0x002736C0, 16)),
        (0x00873FB8, rd(0x00873FB8, 16)), (0x0087409C, rd(0x0087409C, 16)),
        (0x004D4430, rd(0x004D4430, 16)), (0x004D4DBC, rd(0x004D4DBC, 16)),
        (0x004BE764, rd(0x004BE764, 16)), (0x004BE892, rd(0x004BE892, 16)),
        (0x00DE99D4, rd(0x00DE99D4, 16)), (0x00DEE6B4, rd(0x00DEE6B4, 16)),
        (0x00116FF0, b"\x00" * 16),       (0x00123000, b"\x00" * 16),
    ]
    for ga, gb in guards:
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb))

    design = "og1080_120p_cp_c2_v1"
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    doc = {
        "design": design,
        "build": "a7c2_201",
        "title": "Wave 29 Silicon Limit Breaker (1080p 3:2 Open Gate @ 119.88p NTSC & 100p PAL CP, Candidate A4 + EVF 3:2)",
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 paid licenses)",
        "generated_by": "tools/builders/build_og1080_120p_v1.py",
        "og12_register": f"0x{OG12_ADDR_REG:08x}",
        "evf_og_reg": "0x00115780",
        "native_mode_ids": ["0x0ae0"],
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B)",
        "rw_ram": f"0x{OG12_ADDR_REG:08x}..0x{delta_cursor:08x}",
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }
    (OUT_DIR / f"{design}.json").write_text(json.dumps(doc, indent=1) + "\n", encoding="utf8")

    hdr_lines = [
        f"/* Generated by tools/builders/build_og1080_120p_v1.py: {design}. Strictly volatile RAM-only. */",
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
    hdr_path = OUT_DIR / f"expected_words_{design}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="utf8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_sig = struct.pack("<I", OG12_ADDR_REG) + b"\x00\x00\x00\x00" + struct.pack("<I", OG12_REG_ON)
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    pins = {}
    for lv in (16, 17):
        out_so = OUT_DIR / f"libJit_c2_level{lv}_{design}.so"
        cmd = cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="{hdr_path.as_posix()}"', "readcheck.c", str(LIBSC_P), "-o", str(out_so)]
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        assert design.encode("ascii") in raw_so and embed_sig in raw_so and len(raw_so) <= 65520
        sha = hashlib.sha256(raw_so).hexdigest()
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B SHA256={sha}")
        pins[lv] = (sha, len(raw_so))
    return pins


def collect_av_og1080_120p_writes():
    prof_by_key = {}
    for poff in range(0x3A901C, 0x3D501C, 0x100):
        if poff + 0x100 > len(av):
            break
        k = struct.unpack_from("<I", av, poff + 0x20)[0]
        w, h = struct.unpack_from("<HH", av, poff + 0x04)
        if k and w in (1280, 1920, 3840, 4096):
            prof_by_key[k] = poff

    D0 = 0x39188C
    other_keys = set()
    target_descs = []
    for idx in range(700):
        base = D0 + idx * 0x90
        if base + 0x90 > len(av):
            break
        f0, f4, f8 = struct.unpack_from("<III", av, base)
        w, h = struct.unpack_from("<HH", av, base + 0x7E)
        key = struct.unpack_from("<I", av, base + 0x28)[0]
        if key == 0:
            continue
        if f4 == 0 and f0 == 0x04 and f8 in (6, 8) and (w, h) == (1920, 1080):
            target_descs.append((idx, base, f0, f8, key))
        else:
            other_keys.add(key)

    assert len(target_descs) == 4
    writes = []
    cf_old = struct.pack("<III", 7680, 4320, 4)
    cf_new = struct.pack("<III", 1920, 1280, 26)
    assert av[0x38F734:0x38F740] == cf_old
    writes.append((0x38F734, cf_old, cf_new))

    seen_profs = set()
    for idx, base, f0, f8, key in target_descs:
        assert key not in other_keys
        poff = prof_by_key[key]
        assert poff not in seen_profs
        seen_profs.add(poff)
        assert struct.unpack_from("<I", av, poff + 0x4C)[0] == 0xB40
        writes.append((base + 0x80, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        writes.append((poff + 0x06, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        writes.append((poff + 0x38, struct.pack("<I", 1080), struct.pack("<I", 1280)))
        writes.append((poff + 0x90, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        if f8 == 6:
            assert av[poff + 0xA7] == 0x33
            writes.append((poff + 0xA7, b"\x33", b"\x34"))

    writes.sort(key=lambda x: x[0])
    for fo, ob, nb in writes:
        assert av[fo : fo + len(ob)] == ob and ob != nb
    for (a, oa, _), (b, _, _) in zip(writes, writes[1:]):
        assert a + len(oa) <= b
    return writes, len(target_descs)


def build_file_module() -> dict:
    print("=== [2/2] Building og1080_120p_file_c2_v1 (Level 19/20, av-cam.bin + libmpr.so) ===")
    design = "og1080_120p_file_c2_v1"
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    with tempfile.TemporaryDirectory(dir=OUT_DIR, prefix="_og12_file_") as td_s:
        td = Path(td_s)
        ld_f  = td / f"{design}.ld"
        res_o = td / f"{design}_res.o"
        tr_o  = td / f"{design}_tr.o"
        elf_f = td / f"{design}.elf"
        bin_f = td / f"{design}.bin"

        ld_f.write_text(f"""ENTRY(og12_tramp_enc1)
libmpr_ret_enc1    = 0x0d2ccc;
libmpr_ret_enc2    = 0x0d2fac;
libmpr_ret_track   = 0x21f2fc;
SECTIONS {{
    . = 0x{MPR_CAVE_BASE:06x};
    .text : {{
        KEEP(*(.text.og12_tramp_enc1))
        KEEP(*(.text.og12_tramp_enc2))
        KEEP(*(.text.og12_tramp_track))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

        cc_a64_cave = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
            "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
            "-mno-outline-atomics", "-Oz", "-ffreestanding", "-fno-stack-protector",
            "-fno-builtin", "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-fomit-frame-pointer",
            "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
        ]
        for cmd in (
            cc_a64_cave + ["-c", str(_paths.find_file("og1080_120p_file_resolver.c")), "-o", str(res_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
             "-c", str(_paths.find_file("og1080_120p_file_tramps.S")), "-o", str(tr_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_f}", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
             str(tr_o), str(res_o), "-o", str(elf_f)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_f), str(bin_f)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True, env=env)
            if r.returncode != 0:
                raise RuntimeError(f"A64 cave compile failed:\n{r.stdout}\n{r.stderr}")

        syms = parse_elf64_syms(elf_f.read_bytes(), {"og12_tramp_enc1", "og12_tramp_enc2", "og12_tramp_track"})
        assert syms["og12_tramp_enc1"] == MPR_CAVE_BASE
        code = bin_f.read_bytes()
        cave = code + b"\x00" * ((-len(code)) & 15)
        assert MPR_CAVE_BASE + len(cave) <= MPR_CAVE_LIMIT
        assert all(b == 0 for b in mpr[MPR_CAVE_BASE : MPR_CAVE_BASE + len(cave)])
        insns = list(md64.disasm(code, MPR_CAVE_BASE))
        assert len(insns) * 4 == len(code)
        for ins in insns:
            assert ins.mnemonic not in ("adr", "adrp"), f"Unexpected {ins.mnemonic} @ 0x{ins.address:x}"
            assert not ins.mnemonic.startswith(FORBIDDEN_LSE), f"Forbidden LSE {ins.mnemonic} @ 0x{ins.address:x}"
            assert not FP_SIMD_RE.search(ins.op_str), f"Forbidden FP/SIMD {ins.mnemonic} {ins.op_str} @ 0x{ins.address:x}"
        print(f"  [A64 CAVE] 0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x} ({len(cave)} B, {len(insns)} insns, 0 ADRP, 0 LSE, 0 FP/SIMD)")

    hooks = [
        ("TrackSqModePass",  0x11E3B4, bytes.fromhex("a2724279"), bytes.fromhex("a23641b9")),
        ("SetEncOpenParam",  0x0D2CBC, bytes.fromhex("600b4079"), enc_a64_b(0x0D2CBC, syms["og12_tramp_enc1"])),
        ("SetEncOpenParam2", 0x0D2F9C, bytes.fromhex("600b4079"), enc_a64_b(0x0D2F9C, syms["og12_tramp_enc2"])),
        ("MP4TrackMerge",    0x21F2F8, bytes.fromhex("07840079"), enc_a64_b(0x21F2F8, syms["og12_tramp_track"])),
    ]
    for nm, va, ob, _ in hooks:
        assert mpr[va : va + 4] == ob

    lm_entries = [
        (0x000000, 16, 0, mpr[0x000000:0x000010], b""),
        (0x0D2CB0, 12, 0, mpr[0x0D2CB0:0x0D2CBC], b""),
        (0x0D2F90, 12, 0, mpr[0x0D2F90:0x0D2F9C], b""),
        (0x11E3A4, 16, 0, mpr[0x11E3A4:0x11E3B4], b""),
        (0x11E3B8, 16, 0, mpr[0x11E3B8:0x11E3C8], b""),
        (0x21F2EC, 12, 0, mpr[0x21F2EC:0x21F2F8], b""),
        (0x2CDB08,  8, 0, mpr[0x2CDB08:0x2CDB10], b""),
    ]
    for off in range(0, len(cave), 16):
        lm_entries.append((MPR_CAVE_BASE + off, 16, 1, b"\x00" * 16, cave[off : off + 16]))
    for _, va, ob, nb in hooks:
        lm_entries.append((va, 4, 1, ob, nb))

    av_writes, n_descs = collect_av_og1080_120p_writes()
    av_guards = [
        (0x38F760, av[0x38F760:0x38F770]),
        (0x39180C, av[0x39180C:0x39181C]),
        (0x3AA41C, av[0x3AA41C:0x3AA42C]),
        (0x3AA91C, av[0x3AA91C:0x3AA92C]),
    ]
    av_entries = [(fo, len(gb), 0, gb, b"") for fo, gb in av_guards] + [(fo, len(ob), 1, ob, nb) for fo, ob, nb in av_writes]
    av_entries.sort(key=lambda x: x[0])
    for (a, la, _, _, _), (b, _, _, _, _) in zip(av_entries, av_entries[1:]):
        assert a + la <= b
    av_first = av_entries[0][0] & ~0xFFF
    av_bytes = ((av_entries[-1][0] + av_entries[-1][1] + 0xFFF) & ~0xFFF) - av_first

    mp_max = ((max(len(av_entries), len(lm_entries)) + 15) // 16) * 16
    hdr_lines = [
        f"/* Generated by tools/builders/build_og1080_120p_v1.py: {design}. Strictly volatile RAM-only. */",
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
    mp_hdr = OUT_DIR / f"expected_mp_{design}.h"
    mp_hdr.write_text("\n".join(hdr_lines) + "\n", encoding="utf8")

    des = {
        "design": design,
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "label": "Wave 29 Silicon Limit Breaker (1080p 3:2 Open Gate 1920x1280 @ 119.88p NTSC [fr=9] & 100p PAL [fr=8] Encoder+Muxer)",
        "generated_by": "tools/builders/build_og1080_120p_v1.py",
        "cave": f"0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x}",
        "cave_bytes": len(cave),
        "lm_hooks": [{"name": nm, "va": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for nm, va, ob, nb in hooks],
        "av_profiles_patched": n_descs,
        "av_write_count": len(av_writes),
        "target_width": 1920,
        "target_height": 1280,
        "target_fr": [8, 9],
    }
    (OUT_DIR / f"{design}.json").write_text(json.dumps(des, indent=2) + "\n", encoding="utf8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_clip = struct.pack("<III", 1920, 1280, 26)
    pins = {}
    for lv in (19, 20):
        out_so = OUT_DIR / f"libJit_c2_level{lv}_{design}.so"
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
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B SHA256={sha}")
        pins[lv] = (sha, len(raw_so))
    return pins


def main():
    cp_pins   = build_cp_module()
    file_pins = build_file_module()
    print("\n=== Wave 29 Silicon Limit Breaker (og1080_120p) Build Summary ===")
    for lv, (sha, sz) in sorted(cp_pins.items()):
        print(f"  L{lv} og1080_120p_cp_c2_v1   : {sz:5d} B  {sha}")
    for lv, (sha, sz) in sorted(file_pins.items()):
        print(f"  L{lv} og1080_120p_file_c2_v1 : {sz:5d} B  {sha}")


if __name__ == "__main__":
    main()
