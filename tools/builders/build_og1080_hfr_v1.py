"""Clean-Room Builder for Wave 24 Mode 1:
Non-Licensed 1080p 3:2 Open Gate @ 50p PAL / 59.94p NTSC / 100p PAL (og1080_hfr_c2_v1).

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 appFw.so, 0 LICENSE_TYPE_* touches, <= 65,520 B, DT_SONAME=libJit.so).
NEVER touches USB or connected hardware.

Builds BOTH paired modules into wave24_silicon_modes/out/:
  1. og1080_hfr_cp_c2_v1   (Level 16/17, cpapp-b.bin):
     - Single-Core 11-bit 3x3 MODE_SEL=0x09 (0x5020 col 3 switched to 8-lane r0111=0/r0652=3/r07d9=0,
       r0005=0x00 NO-ROI, 2334x1554 active, h_mid=1562, h_in=1572, S3=1722, vtot=1723, T_ro=8.515..8.525 ms,
       w_pipe=2368=37x64, ZPD_OPB=2, ZAF=0x5020 + 4 Video flags):
       * 0x0b20 (idx=12, 50p PAL / 59.94p NTSC): LRC 2160x1440 (Active IBIS 1.125x overscan -> 1920x1280 VENC),
         isolated from 25p/30p HD via in_hfr_b20 (0x00b29bde sets 1; 0x004c027e clears 0; 0x004c071c sets fp==0 && Fr<=1).
       * 0x0ae0 (idx=11, 100p PAL ONLY): LRC 1920x1280 (direct 1:1 -> 1920x1280 VENC, T_ro=8.525 ms < 10.00 ms, +1.48 ms,
         ZAF_ALT=1795 < 2020), YC pool 0x004be75c upgraded 0x4fa (4 MiB) -> 0x295 (12x8 MiB) for 100p PAL 10-bit 4:2:2!
         119.88p NTSC (is_pal == 0) stays 100% Stock 0x0ae0 (1920x1080 16:9)!
     - Fits contiguously inside 0x00c2f400..0x00c2fe20 (strictly < evffill_c2_v1 @ 0x00c2fe30).
  2. og1080_hfr_file_c2_v1 (Level 19/20, av-cam.bin + libmpr.so):
     - av-cam.bin: convert_ext_isp_clip_size slot 0x38f734 -> {1920, 1280, 26} + all 51 100%-exclusive HD 1920x1080
       descriptors across f8 in {0 (59.94p), 1 (50p), 8 (100p PAL)} for XAVC S (0x04), XAVC S-I (0x18), XAVC HS (0x0e)
       (1-core esram=0xb40 untouched, AVC >= L5.1 0x33, HEVC >= L5.0 0x96). f8==6 (119.88p NTSC) 100% UNTOUCHED STOCK!
     - libmpr.so: PIC AArch64 cave 0x2e4700..0x2e4ab0 (0 ADRP/ADR, 0 .data/.bss, stock elst) rewriting ONLY HD main
       stream at fr in {5 (50p PAL), 7 (59.94p NTSC), 10 (100p PAL)}, sq_mode==0, is_sub==0 -> 1920x1280!
"""
from __future__ import annotations

import hashlib
import json
import os
import struct
import subprocess
import sys
from pathlib import Path

import capstone


def _resolve_mod_root() -> Path:
    env = os.environ.get("A7CII_MOD_ROOT")
    if env:
        return Path(env).resolve()
    here = Path(__file__).resolve().parent
    for cand in (here, *here.parents):
        if (cand / "a7cii-open-gate-kit-v1").is_dir():
            return cand
    return here


MOD_ROOT = _resolve_mod_root()
W24_DIR  = Path(__file__).resolve().parent
OUT_DIR  = W24_DIR / "out"
W23_DIR  = MOD_ROOT / "wave23_silicon_envelope"
PY       = MOD_ROOT / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"
DEV_DIR  = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev"
CPAPP    = DEV_DIR / "nflasha8_unpacked" / "cpapp-b.bin"
AVCAM    = DEV_DIR / "nflasha3_unpacked" / "av-cam.bin"
LIBMPR   = DEV_DIR / "nflasha15_unpacked" / "lib" / "libmpr.so"
LIBSC_P  = DEV_DIR / "nflasha15_unpacked" / "lib" / "libsencore.so"
KIT_CT6  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_HLP  = KIT_CT6 / "helper"

if str(W23_DIR) not in sys.path:
    sys.path.insert(0, str(W23_DIR))
import verify_wave23_envelope as w23

BASE                  = 0x00108000
DRV_RX_BASE           = 0x00C2F400
DRV_RX_LIMIT          = 0x00C2FE20   # Strictly < evffill_c2_v1 @ 0x00c2fe30 (16 B guard!)

OG10_ADDR_REG         = 0x00117000
OG10_REG_ON           = 0x4F473130   # 'OG10'
OG10_REG_OFF          = 0x46460000
OG10_ADDR_CFG         = 0x00117040
OG10_ADDR_STATE       = 0x00117140
OG10_ADDR_SPI_BASE    = 0x00117240   # STATE + 0x100
OG10_ADDR_JOBS        = 0x00117300
OG10_ADDR_ZPD_OPB     = 0x00117400
OG10_ADDR_ZPD_0AE0    = 0x00117464   # entry [12] (0x0ae0) + 4
OG10_ADDR_ZPD_0B20    = 0x0011746C   # entry [13] (0x0b20) + 4
OG10_ADDR_BUNDLE_B20  = 0x00117500
OG10_ADDR_BUNDLE_AE0  = 0x00117680
OG10_ADDR_REC_B20     = 0x0011A800 + 29 * 0x170
OG10_ADDR_REC_AE0     = 0x0011A800 + 30 * 0x170
OG10_ADDR_CC_HEAD_B20 = 0x0011D800
OG10_ADDR_CC_ZAF_NORM = 0x0011F800
OG10_ADDR_DELTAS      = 0x00120800
OG10_ADDR_DELTAS_LIM  = 0x00123000

MPR_CAVE_BASE         = 0x2E4700
MPR_CAVE_LIMIT        = 0x2E4AB0     # Strictly < play57proxy_c2_v2 @ 0x2e4ac0

cp   = CPAPP.read_bytes()
av   = AVCAM.read_bytes()
mpr  = LIBMPR.read_bytes()
mdt  = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)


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
    b = (bytes(crop) + bytes(meta) + bytes(tbl_b) + bytes(stride) +
         bytes(ntsc_hv) + bytes(pal_hv) + bytes(zaf_out) + bytes(ro) +
         bytes(zalign) + bytes(win0) + bytes(win1) + b"\x00\x00")
    assert len(b) == 0x108 == 264
    return b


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


def get_spi_1080_3x3_8lane() -> bytearray:
    """Exact Stock 0x5020 col 3 (MODE_SEL=0x09 11-bit 3x3, r0005=0x00 NO-ROI) switched to 8-lane SLVS-EC."""
    col = bytearray(rd(0x010FDCB0 + r * 0x18 + 4 + 3, 1)[0] for r in range(129))
    for row, exp_va, exp_stock in (
        (0,   0x011F82D6, 0x09),  # r0001 MODE_SEL=0x09
        (2,   0x011F82E6, 0x00),  # r0005 NO-ROI
        (28,  0x011F845E, 0x01),  # r0111 6L->8L
        (108, 0x011F8672, 0x00),  # r0652 6L->8L TX
        (118, 0x011F86A6, 0x08),  # r07d9 6L->8L PHY
    ):
        got_va = struct.unpack_from("<I", rd(0x010FDCB0 + row * 0x18, 4))[0]
        assert got_va == exp_va and col[row] == exp_stock, f"SPI col 3 row {row} mismatch"
    col[28]  = 0x00
    col[108] = 0x03
    col[118] = 0x00
    return col


def make_og10_row_bundle(target_idx: int, hv_src: int) -> bytes:
    crop   = get_row(0x00DE9A4C, 20, 6)
    meta   = get_row(0x00DEA8D4, 28, target_idx)
    zalign = get_row(0x00EE0ABE, 14, 6)
    tbl_b  = get_row(0x00DE9CA4, 28, 6)
    struct.pack_into("<I", tbl_b, 0, 0)  # Video class = 0
    stride  = get_row(0x00DE9FEC, 12, target_idx)
    ntsc_hv = get_row(0x00DEA154, 24, hv_src)
    pal_hv  = get_row(0x00DEA424, 24, hv_src)
    win0    = get_row(0x00EE01D6, 38, 6)
    struct.pack_into("<HHH", win0, 24, 4, 1554, 4)  # v_m=4, act_h=1554 -> h_mid=1562, S3=1722
    win1    = get_row(0x00EE064A, 38, 6)
    zaf_out = get_row(0x00DEA6F4, 16, 6)
    ro      = get_row(0x00EE0C62, 20, 6)
    struct.pack_into("<H", ro, 12, 2500)
    return pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro)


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
        "tramp_otp_hv", "tramp_write_spi", "og10_is_col_changed",
        "og10_slvsec_hold", "og10_slvsec_restart",
        "tramp_cc_head", "tramp_cc_zaf", "tramp_dfe_get", "tramp_dfe_ptr",
        "tramp_sel_hfr_b20", "tramp_sel_25p_b20", "tramp_sel_lv_hd",
        "tramp_syncrc_og10", "tramp_aspect_og10", "tramp_yc_100p",
    ]
    ld_drv  = W24_DIR / "_tmp_og10_drv.ld"
    drv_c_o = W24_DIR / "_tmp_og10_drv_c.o"
    drv_s_o = W24_DIR / "_tmp_og10_drv_s.o"
    drv_elf = W24_DIR / "_tmp_og10_drv.elf"
    drv_bin = W24_DIR / "_tmp_og10_drv.bin"
    ld_drv.write_text(f"""ENTRY(tramp_vt18)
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
sym_sel_hfr_b20_cont  = 0x00b29be7;
sym_sel_25p_b20_cont  = 0x004c0287;
sym_sel_lv_hd_cont    = 0x004c0725;
sym_syncrc_cont       = 0x004d4431;
sym_aspect_call       = 0x00b392a5;
sym_yc_295_case       = 0x004be893;
sym_yc_hd_cont        = 0x004be765;
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.tramps))
        KEEP(*(.text.tramps_hi))
        KEEP(*(.text.og10_is_col_changed))
        KEEP(*(.text.og10_slvsec_hold))
        KEEP(*(.text.og10_slvsec_restart))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

    cc_thumb = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
        "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-ffunction-sections",
        "-Wall", "-Wextra", "-Werror", f"-I{W24_DIR}",
    ]
    try:
        for cmd in (
            cc_thumb + ["-c", str(W24_DIR / "og1080_hfr_cp_drv.c"), "-o", str(drv_c_o)],
            cc_thumb + ["-c", str(W24_DIR / "og1080_hfr_cp_tramps.S"), "-o", str(drv_s_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5", "-nostdlib",
             f"-Wl,-T,{ld_drv}", "-Wl,--gc-sections", "-Wl,--build-id=none", str(drv_s_o), str(drv_c_o), "-o", str(drv_elf)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(drv_elf), str(drv_bin)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True)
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
        assert sum(i.size for i in insns) == len(drv_code), "Capstone Thumb decode gap!"
        bad_64 = [
            f"0x{i.address:08x}: {i.mnemonic} {i.op_str}"
            for i in insns
            if i.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in i.op_str
        ]
        assert not bad_64, f"Strongly-Ordered unsafe non-stack ldrd/strd in Thumb driver: {bad_64}"
        return drv_padded, syms
    finally:
        for p in (ld_drv, drv_c_o, drv_s_o, drv_elf, drv_bin):
            p.unlink(missing_ok=True)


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
    print("=== [1/2] Building og1080_hfr_cp_c2_v1 (Level 16/17, cpapp-b.bin) ===")
    drv_padded, syms = compile_thumb_driver()
    print(f"  [THUMB DRV] 0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} "
          f"({len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B, free {DRV_RX_LIMIT - DRV_RX_BASE - len(drv_padded)} B)")

    cc_b20, vtot_b20 = w23.synth_single_core_1080_3x2_head(cp, lrc_w=2160, lrc_h=1440)
    cc_ae0, vtot_ae0 = w23.synth_single_core_1080_3x2_head(cp, lrc_w=1920, lrc_h=1280)
    assert vtot_b20 == vtot_ae0 == 1723

    zaf_n = get_words(0x00D6DF80, 156)
    zaf_a = get_words(0x00D6E1F0, 156)
    for zw in (zaf_n, zaf_a):
        zw[0x074 // 4] = 0x00000100
        zw[0x078 // 4] = 0x00000001
        zw[0x080 // 4] = 0x00010101
        zw[0x084 // 4] = 0x00000001

    dl_b20 = make_delta_stream(get_words(0x00D5AAF8, 750), cc_b20)
    dl_ae0 = make_delta_stream(get_words(0x00D59388, 750), cc_ae0)
    dl_zn  = make_delta_stream(get_words(0x00D6DF80, 156), zaf_n)
    dl_za  = make_delta_stream(get_words(0x00D6E1F0, 156), zaf_a)

    spi_3x3 = get_spi_1080_3x3_8lane()
    bundle_b20 = make_og10_row_bundle(target_idx=12, hv_src=6)
    bundle_ae0 = make_og10_row_bundle(target_idx=11, hv_src=11)

    words = []
    append_zero_blob(words, DRV_RX_BASE, drv_padded)
    append_zero_blob(words, OG10_ADDR_REG, struct.pack("<I", OG10_REG_ON))

    # Relocated RW copy of ZPD_OPB (0x00dee6b4, 31 x 8 B); [12]=0x0ae0(4), [13]=0x0b20(4)
    zpd_buf = bytearray(rd(0x00DEE6B4, 31 * 8))
    assert struct.unpack_from("<IHH", zpd_buf, 12 * 8) == (0x0AE0, 4, 0)
    assert struct.unpack_from("<IHH", zpd_buf, 13 * 8) == (0x0B20, 4, 0)
    append_zero_blob(words, OG10_ADDR_ZPD_OPB, bytes(zpd_buf))

    delta_cursor = OG10_ADDR_DELTAS
    def place(blob: bytes) -> int:
        nonlocal delta_cursor
        va = delta_cursor
        append_zero_blob(words, va, blob)
        delta_cursor = (delta_cursor + len(blob) + 7) & ~7
        assert delta_cursor <= OG10_ADDR_DELTAS_LIM, f"Delta overflow: 0x{delta_cursor:x}"
        return va

    append_zero_blob(words, OG10_ADDR_SPI_BASE, bytes(spi_3x3))
    append_zero_blob(words, OG10_ADDR_BUNDLE_B20, bundle_b20)
    append_zero_blob(words, OG10_ADDR_BUNDLE_B20 + 264, make_shadow_tmpl(OG10_ADDR_BUNDLE_B20, 12))
    append_zero_blob(words, OG10_ADDR_BUNDLE_AE0, bundle_ae0)
    append_zero_blob(words, OG10_ADDR_BUNDLE_AE0 + 264, make_shadow_tmpl(OG10_ADDR_BUNDLE_AE0, 11))

    va_db20 = place(dl_b20)
    va_dae0 = place(dl_ae0)
    va_dzn  = place(dl_zn)
    va_dza  = place(dl_za)

    jobs_blob = struct.pack(
        "<" + "4I" * 4,
        0x00D5AAF8, OG10_ADDR_CC_HEAD_B20,        3000, va_db20,
        0x00D59388, OG10_ADDR_CC_HEAD_B20 + 3000, 3000, va_dae0,
        0x00D6DF80, OG10_ADDR_CC_ZAF_NORM,         624, va_dzn,
        0x00D6E1F0, OG10_ADDR_CC_ZAF_NORM + 624,   624, va_dza,
    )
    assert len(jobs_blob) == 0x40
    append_zero_blob(words, OG10_ADDR_JOBS, jobs_blob)

    # struct og10_drv_state @ OG10_ADDR_STATE: +0x0c..+0x47 (15 u32), +0x48..+0x5f (dfe_b20), +0x60..+0x77 (dfe_ae0)
    state_ptrs_blob = struct.pack(
        "<15I",
        OG10_ADDR_REG,             # +0x0c: reg_va
        OG10_REG_OFF,              # +0x10: reg_off_magic
        0x018AEB8C,                # +0x14: live_imx_va
        0x01210F4A,                # +0x18: cc_nocache_va
        OG10_ADDR_ZPD_0AE0,        # +0x1c: zpd_0ae0_va
        OG10_ADDR_ZPD_0B20,        # +0x20: zpd_0b20_va
        0x010FDCB0,                # +0x24: spi_tbl_va
        0x010FE8E0,                # +0x28: col_tbl_va
        0x0039C469,                # +0x2c: build_rec_fn (Thumb)
        OG10_ADDR_BUNDLE_B20,      # +0x30: bundle_b20_va
        OG10_ADDR_BUNDLE_AE0,      # +0x34: bundle_ae0_va
        OG10_ADDR_JOBS,            # +0x38: jobs_va
        OG10_ADDR_CC_HEAD_B20,     # +0x3c: cc_head_b20
        OG10_ADDR_REC_B20,         # +0x40: rec_b20
        OG10_ADDR_REC_AE0,         # +0x44: rec_ae0
    )
    assert len(state_ptrs_blob) == 60
    append_zero_blob(words, OG10_ADDR_STATE + 0x0C, state_ptrs_blob)

    dfe_b20 = struct.pack("<6I", OG10_ADDR_REC_B20, OG10_ADDR_REC_B20 + 0x24, OG10_ADDR_REC_B20 + 0xF0,
                          OG10_ADDR_REC_B20 + 0x15C, 0x00ECB40A, 0x01000000)
    dfe_ae0 = struct.pack("<6I", OG10_ADDR_REC_AE0, OG10_ADDR_REC_AE0 + 0x24, OG10_ADDR_REC_AE0 + 0xF0,
                          OG10_ADDR_REC_AE0 + 0x15C, 0x00ECB40A, 0x01000000)
    append_zero_blob(words, OG10_ADDR_STATE + 0x48, dfe_b20 + dfe_ae0)

    # Marker cfg @ OG10_ADDR_CFG: kind=6 (ff60p_menu passive!)
    append_zero_blob(words, OG10_ADDR_CFG, struct.pack("<BBBBI", 6, 1, 12, 11, 0))

    # Relocate ZPD_OPB consumers (0x003DD868 & 0x00A3BC52) to RW 0x00117400 (0 .rodata writes!)
    z1_orig = bytearray(rd(0x003DD868, 0x10)); z1_new = bytearray(z1_orig)
    z1_new[0x00:0x04] = enc_movw_t3(0, OG10_ADDR_ZPD_OPB & 0xFFFF)
    z1_new[0x0A:0x0E] = enc_movt_t1(0, OG10_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x003DD868, bytes(z1_new)))

    z2_orig = bytearray(rd(0x00A3BC52, 0x0C)); z2_new = bytearray(z2_orig)
    z2_new[0x00:0x04] = enc_movw_t3(1, OG10_ADDR_ZPD_OPB & 0xFFFF)
    z2_new[0x06:0x0A] = enc_movt_t1(1, OG10_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x00A3BC52, bytes(z2_new)))

    hook_specs = [
        # 13 core driver hooks (0x0b20 idx=12 & 0x0ae0 idx=11; 0x0b20/0x0ae0 are already FF is_apsc=0!)
        (0x0098CD86, bytes.fromhex("03460020"),         enc_b_w_t4(0x0098CD86, syms["tramp_vt18"])),
        (0x0098CD9E, bytes.fromhex("03464af67c40"),     enc_b_w_t4(0x0098CD9E, syms["tramp_vt1c"]) + enc_t16(0xBF00)),
        (0x0098CDBE, bytes.fromhex("03464af65c70"),     enc_b_w_t4(0x0098CDBE, syms["tramp_vt20"]) + enc_t16(0xBF00)),
        (0x0098CDE4, bytes.fromhex("03464af68c70"),     enc_b_w_t4(0x0098CDE4, syms["tramp_vt24"]) + enc_t16(0xBF00)),
        (0x0098D2B6, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0098D2B6, syms["tramp_otp_hv"])),
        (0x0098C806, bytes.fromhex("4df6b040c0f20f10"), enc_b_w_t4(0x0098C806, syms["tramp_write_spi"]) + enc_t16(0xBF00) * 2),
        (0x0098CA4C, bytes.fromhex("10784ef6e002"),     enc_b_w_t4(0x0098CA4C, syms["og10_is_col_changed"]) + enc_t16(0xBF00)),
        (0x0098D6C6, bytes.fromhex("d0f83415"),         enc_b_w_t4(0x0098D6C6, syms["og10_slvsec_hold"])),
        (0x0098D6D8, bytes.fromhex("90f88116"),         enc_b_w_t4(0x0098D6D8, syms["og10_slvsec_restart"])),
        (0x002731F8, bytes.fromhex("016845f22002"),     enc_b_w_t4(0x002731F8, syms["tramp_cc_head"]) + enc_t16(0xBF00)),
        (0x002736B8, bytes.fromhex("016845f21f02"),     enc_b_w_t4(0x002736B8, syms["tramp_cc_zaf"]) + enc_t16(0xBF00)),
        (0x00873FB0, bytes.fromhex("b0b502af"),         enc_b_w_t4(0x00873FB0, syms["tramp_dfe_get"])),
        (0x00874094, bytes.fromhex("80b56f46"),         enc_b_w_t4(0x00874094, syms["tramp_dfe_ptr"])),
        # 6 Wave 24 selector isolation, SyncRCCalc, Stage-2 Aspect & 100p PAL YC Pool hooks:
        (0x00B29BDE, bytes.fromhex("4ff432664ff43261"), enc_b_w_t4(0x00B29BDE, syms["tramp_sel_hfr_b20"]) + enc_t16(0xBF00) * 2),
        (0x004C027E, bytes.fromhex("4ff432664ff43261"), enc_b_w_t4(0x004C027E, syms["tramp_sel_25p_b20"]) + enc_t16(0xBF00) * 2),
        (0x004C071C, bytes.fromhex("4ff43c624ff43261"), enc_b_w_t4(0x004C071C, syms["tramp_sel_lv_hd"]) + enc_t16(0xBF00) * 2),
        (0x004D442C, bytes.fromhex("aaf84800"),         enc_b_w_t4(0x004D442C, syms["tramp_syncrc_og10"])),
        (0x004D4DB6, bytes.fromhex("64f275f2"),         enc_bl_t1 (0x004D4DB6, syms["tramp_aspect_og10"])),
        (0x004BE75C, bytes.fromhex("43f23010c0f2a510"), enc_b_w_t4(0x004BE75C, syms["tramp_yc_100p"]) + enc_t16(0xBF00) * 2),
    ]

    word_map, word_order = {}, []
    for va, ob, nb in words:
        assert va not in word_map, f"Duplicate write @ 0x{va:08x}"
        word_map[va] = (ob, nb); word_order.append(va)
    for va, exp_old, new_b in hook_specs:
        assert rd(va, len(exp_old)) == exp_old, f"Stock mismatch @ 0x{va:08x}: got {rd(va, len(exp_old)).hex()}"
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
        (0x00B29BE8, rd(0x00B29BE8, 16)), (0x004C0288, rd(0x004C0288, 16)),
        (0x004C0724, rd(0x004C0724, 16)), (0x004D4430, rd(0x004D4430, 16)),
        (0x004D4DBC, rd(0x004D4DBC, 16)), (0x004BE764, rd(0x004BE764, 16)),
        (0x004BE892, rd(0x004BE892, 16)), (0x00DE99D4, rd(0x00DE99D4, 16)),
        (0x00DEE6B4, rd(0x00DEE6B4, 16)), (0x00116FF0, b"\x00" * 16),
        (0x00123000, b"\x00" * 16),
    ]
    for ga, gb in guards:
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:08x} overlaps 0x{va:08x}"

    design = "og1080_hfr_cp_c2_v1"
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    doc = {
        "design": design,
        "build": "a7c2_201",
        "title": "Wave 24 Silicon Mode 1 (1080p 3:2 Open Gate @ 50p / 59.94p / 100p PAL CP): Single-Core 11-bit 3x3 MSEL=0x09 8L (0x0b20 2160x1440 EIS + 0x0ae0 1920x1280 PAL 100p ONLY, T_ro=8.52ms, 119.88p NTSC & 25p/30p/24p Stock)",
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 LICENSE_TYPE_*)",
        "generated_by": "wave24_silicon_modes/build_og1080_hfr_v1.py",
        "og10_register": f"0x{OG10_ADDR_REG:08x}",
        "native_mode_ids": ["0x0b20", "0x0ae0"],
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B)",
        "rw_ram": f"0x{OG10_ADDR_REG:08x}..0x{delta_cursor:08x}",
        "meta": {
            "sensor": "2334x1554 active (MSEL=0x09 11-bit 3x3, r0005=0x00 NO-ROI, 8L r0111=0/r0652=3/r07d9=0, w_pipe=2368=37x64)",
            "lrc_out": "0x0b20: 2160x1440 (Active IBIS 50p/59.94p) | 0x0ae0: 1920x1280 (Direct 100p PAL ONLY)",
            "venc_out": "1920x1280 (3:2 Open Gate @ 50p PAL / 59.94p NTSC / 100p PAL; 119.88p NTSC isolated to stock 1920x1080)",
            "vtot": 1723, "s3_live": 1722, "t_ro_ms_ntsc": 8.515, "t_ro_ms_pal": 8.525,
            "zaf_alt": 1795, "yc_pool_100p": "0x295 (12x8 MiB) for 100p PAL; 0x4fa untouched for 119.88p NTSC",
        },
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }
    (OUT_DIR / f"{design}.json").write_text(json.dumps(doc, indent=1) + "\n", encoding="utf8")

    hdr_lines = [
        f"/* Generated by wave24_silicon_modes/build_og1080_hfr_v1.py: {design}. Strictly volatile RAM-only. */",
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
    print(f"  [BUILT] {design}: {len(final_words)} RAM words, deltas B20={len(dl_b20)}B AE0={len(dl_ae0)}B ZN={len(dl_zn)}B ZA={len(dl_za)}B -> 0x{delta_cursor:08x}")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    # Assert embedded signature (#466 header-shadowing guard!)
    embed_sig = struct.pack("<I", OG10_ADDR_REG) + b"\x00\x00\x00\x00" + struct.pack("<I", OG10_REG_ON)
    pins = {}
    for lv in (16, 17):
        out_so = OUT_DIR / f"libJit_c2_level{lv}_{design}.so"
        cmd = cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="{hdr_path.as_posix()}"', "readcheck.c", str(LIBSC_P), "-o", str(out_so)]
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        assert design.encode("ascii") in raw_so, f"Missing design string in {out_so.name} (header shadowing!)"
        assert embed_sig in raw_so, f"Missing OG10_ADDR_REG/ON embedded word in {out_so.name}!"
        sha = hashlib.sha256(raw_so).hexdigest()
        assert len(raw_so) <= 65520, f"{out_so.name} exceeded 65520 B: {len(raw_so)} B!"
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = (sha, len(raw_so))
    return pins


def collect_av_og1080_hfr_writes():
    """Collect EXACT writes for all 51 100%-exclusive HD 1920x1080 descriptors across
    f8 in {0 (59.94p), 1 (50p), 8 (100p PAL)} for f0 in {0x04 (XAVC S), 0x18 (XAVC S-I), 0x0e (XAVC HS)}.
    f8==6 (119.88p NTSC), 24p/25p/30p, 4K, and proxies stay 100% UNTOUCHED STOCK!"""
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
        if f4 == 0 and f0 in (0x04, 0x18, 0x0E) and f8 in (0, 1, 8) and (w, h) == (1920, 1080):
            target_descs.append((idx, base, f0, f8, key))
        else:
            other_keys.add(key)

    assert len(target_descs) == 51, f"Expected 51 HD descriptors, got {len(target_descs)}"
    writes = []
    # convert_ext_isp_clip_size slot 0x38f734 ({7680, 4320, 4}) -> {1920, 1280, 26}
    cf_old = struct.pack("<III", 7680, 4320, 4)
    cf_new = struct.pack("<III", 1920, 1280, 26)
    assert av[0x38F734:0x38F740] == cf_old
    writes.append((0x38F734, cf_old, cf_new))

    seen_profs = set()
    for idx, base, f0, f8, key in target_descs:
        assert key not in other_keys, f"idx={idx} key={key} shared with non-target descriptor!"
        poff = prof_by_key[key]
        assert poff not in seen_profs, f"Duplicate profile @ 0x{poff:x}"
        seen_profs.add(poff)
        # Keep 1-core esram=0xb40 untouched!
        assert struct.unpack_from("<I", av, poff + 0x4C)[0] == 0xB40
        writes.append((base + 0x80, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        writes.append((poff + 0x06, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        writes.append((poff + 0x38, struct.pack("<I", 1080), struct.pack("<I", 1280)))
        if f0 == 0x18:
            writes.append((poff + 0x56, struct.pack("<H", 544), struct.pack("<H", 640)))
        if f0 in (0x04, 0x18):
            writes.append((poff + 0x90, struct.pack("<H", 1080), struct.pack("<H", 1280)))
            lv = av[poff + 0xA7]
            if lv < 0x33:
                writes.append((poff + 0xA7, bytes([lv]), b"\x33"))  # AVC L5.1
        if f0 == 0x0E:
            writes.append((poff + 0x8C, struct.pack("<H", 1080), struct.pack("<H", 1280)))
            lv = av[poff + 0x9E]
            if lv < 0x96:
                writes.append((poff + 0x9E, bytes([lv]), b"\x96"))  # HEVC L5.0

    writes.sort(key=lambda x: x[0])
    for fo, ob, nb in writes:
        assert av[fo : fo + len(ob)] == ob, f"av-cam stock mismatch @ 0x{fo:x}"
        assert ob != nb
    for (a, oa, _), (b, _, _) in zip(writes, writes[1:]):
        assert a + len(oa) <= b, f"av-cam overlap @ 0x{a:x}"
    return writes, len(target_descs)


def build_file_module() -> dict:
    print("=== [2/2] Building og1080_hfr_file_c2_v1 (Level 19/20, av-cam.bin + libmpr.so) ===")
    design = "og1080_hfr_file_c2_v1"
    ld_f  = W24_DIR / f"_tmp_{design}.ld"
    res_o = W24_DIR / f"_tmp_{design}_res.o"
    tr_o  = W24_DIR / f"_tmp_{design}_tr.o"
    elf_f = W24_DIR / f"_tmp_{design}.elf"
    bin_f = W24_DIR / f"_tmp_{design}.bin"

    ld_f.write_text(f"""ENTRY(og10_tramp_enc1)
libmpr_ret_enc1    = 0x0d2ccc;
libmpr_ret_enc2    = 0x0d2fac;
libmpr_ret_track   = 0x21f2fc;
SECTIONS {{
    . = 0x{MPR_CAVE_BASE:06x};
    .text : {{
        KEEP(*(.text.og10_tramp_enc1))
        KEEP(*(.text.og10_tramp_enc2))
        KEEP(*(.text.og10_tramp_track))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

    cc_a64_cave = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
        "-mno-outline-atomics", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-fomit-frame-pointer",
        "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
    ]
    try:
        for cmd in (
            cc_a64_cave + ["-c", str(W24_DIR / "og1080_hfr_file_resolver.c"), "-o", str(res_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
             "-c", str(W24_DIR / "og1080_hfr_file_tramps.S"), "-o", str(tr_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_f}", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
             str(tr_o), str(res_o), "-o", str(elf_f)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_f), str(bin_f)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True)
            if r.returncode != 0:
                raise RuntimeError(f"A64 cave compile failed:\n{r.stdout}\n{r.stderr}")

        syms = parse_elf64_syms(elf_f.read_bytes(), {"og10_tramp_enc1", "og10_tramp_enc2", "og10_tramp_track"})
        assert syms["og10_tramp_enc1"] == MPR_CAVE_BASE
        code = bin_f.read_bytes()
        cave = code + b"\x00" * ((-len(code)) & 15)
        assert MPR_CAVE_BASE + len(cave) <= MPR_CAVE_LIMIT
        assert all(b == 0 for b in mpr[MPR_CAVE_BASE : MPR_CAVE_BASE + len(cave)])
        insns = list(md64.disasm(code, MPR_CAVE_BASE))
        assert len(insns) * 4 == len(code)
        for ins in insns:
            assert ins.mnemonic not in ("adr", "adrp"), f"Unexpected {ins.mnemonic} in libmpr cave @ 0x{ins.address:x}"
        print(f"  [A64 CAVE] 0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x} ({len(cave)} B, {len(insns)} insns, 0 ADRP, 0 B .data/.bss)")
    finally:
        for p in (ld_f, res_o, tr_o, elf_f, bin_f):
            p.unlink(missing_ok=True)

    hooks = [
        ("TrackSqModePass",  0x11E3B4, bytes.fromhex("a2724279"), bytes.fromhex("a23641b9")),
        ("SetEncOpenParam",  0x0D2CBC, bytes.fromhex("600b4079"), enc_a64_b(0x0D2CBC, syms["og10_tramp_enc1"])),
        ("SetEncOpenParam2", 0x0D2F9C, bytes.fromhex("600b4079"), enc_a64_b(0x0D2F9C, syms["og10_tramp_enc2"])),
        ("MP4TrackMerge",    0x21F2F8, bytes.fromhex("07840079"), enc_a64_b(0x21F2F8, syms["og10_tramp_track"])),
    ]
    for nm, va, ob, _ in hooks:
        assert mpr[va : va + 4] == ob, f"libmpr stock mismatch at {nm} @ 0x{va:x}"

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

    av_writes, n_descs = collect_av_og1080_hfr_writes()
    av_guards = [
        (0x38F760, av[0x38F760:0x38F770]),
        (0x39180C, av[0x39180C:0x39181C]),
        (0x3C691C, av[0x3C691C:0x3C692C]),
        (0x3CF01C, av[0x3CF01C:0x3CF02C]),
    ]
    av_entries = [(fo, len(gb), 0, gb, b"") for fo, gb in av_guards] + [(fo, len(ob), 1, ob, nb) for fo, ob, nb in av_writes]
    av_entries.sort(key=lambda x: x[0])
    for (a, la, _, _, _), (b, _, _, _, _) in zip(av_entries, av_entries[1:]):
        assert a + la <= b, f"av-cam site overlap: 0x{a:x}+{la} vs 0x{b:x}"
    av_first = av_entries[0][0] & ~0xFFF
    av_bytes = ((av_entries[-1][0] + av_entries[-1][1] + 0xFFF) & ~0xFFF) - av_first

    mp_max = ((max(len(av_entries), len(lm_entries)) + 15) // 16) * 16
    hdr_lines = [
        f"/* Generated by wave24_silicon_modes/build_og1080_hfr_v1.py: {design}. Strictly volatile RAM-only. */",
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
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    mp_hdr = OUT_DIR / f"expected_mp_{design}.h"
    mp_hdr.write_text("\n".join(hdr_lines) + "\n", encoding="utf8")

    des = {
        "design": design,
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "label": "Wave 24 Silicon Mode 1 (1080p 3:2 Open Gate 1920x1280 @ 50p / 59.94p / 100p PAL Encoder+Muxer: 51 HD profiles 1-core esram=0xb40, AVC L5.1 / HEVC L5.0, stock elst, 119.88p NTSC untouched!)",
        "generated_by": "wave24_silicon_modes/build_og1080_hfr_v1.py",
        "cave": f"0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x}",
        "cave_bytes": len(cave),
        "lm_hooks": [{"name": nm, "va": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for nm, va, ob, nb in hooks],
        "av_profiles_patched": n_descs,
        "av_write_count": len(av_writes),
        "target_width": 1920,
        "target_height": 1280,
    }
    (OUT_DIR / f"{design}.json").write_text(json.dumps(des, indent=2) + "\n", encoding="utf8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53", "-shared", "-fPIC", "-Os", "-nostdlib",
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
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        assert design.encode("ascii") in raw_so, f"Missing design string in {out_so.name}!"
        assert embed_clip in raw_so, f"Missing 1920x1280 clip table payload in {out_so.name}!"
        assert cave[:16] in raw_so, f"Missing libmpr cave payload in {out_so.name}!"
        sha = hashlib.sha256(raw_so).hexdigest()
        assert len(raw_so) <= 65520, f"{out_so.name} exceeded 65520 B: {len(raw_so)} B!"
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = (sha, len(raw_so))
    return pins


def main():
    cp_pins   = build_cp_module()
    file_pins = build_file_module()
    print("\n=== Wave 24 Mode 1 (og1080_hfr) Build Summary ===")
    for lv, (sha, sz) in sorted(cp_pins.items()):
        print(f"  L{lv} og1080_hfr_cp_c2_v1   : {sz:5d} B  {sha}")
    for lv, (sha, sz) in sorted(file_pins.items()):
        print(f"  L{lv} og1080_hfr_file_c2_v1 : {sz:5d} B  {sha}")


if __name__ == "__main__":
    main()
