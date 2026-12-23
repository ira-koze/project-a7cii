"""Clean-Room Builder for Wave 24 Mode 2:
Non-Licensed Gate 3 Mode B PAL 50p 28-Block 12-bit Unbinned 2.40:1 CinemaScope (gate3_pal50_12b_c2_v1).

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 appFw.so, 0 LICENSE_TYPE_* touches, <= 65,520 B, DT_SONAME=libJit.so).
NEVER touches USB or connected hardware.

Builds BOTH paired modules into wave24_silicon_modes/out/:
  1. gate3_pal50_12b_cp_c2_v1   (Level 16/17, cpapp-b.bin):
     - Native Dual-Core ZIT member 0x0821 (idx=23, col=14) active STRICTLY ONLY for PAL 50p 4K (in_pal50==1 && is_pal==1):
       * 92.1%-FF 7008x2688 active (12-bit unbinned MSEL=0x02 col 5 + 28-block V-ROI: r0005=0x05,
         r0006_07=1103, r0008_09=1354, r000e=21, r0010=28, r0019=38, zaf_h=55, 8-lane SLVS-EC pad=0x20,
         tbl_b[8]=1 vmult=1, pal_hv=(488, 2950, +1, 59, 8, 0) -> exact 50.000 fps, S3=2844, vtot=2845,
         T_ro=19.281 ms < 20.00 ms, +0.719 ms / +106L, ZAF_ALT=2875 < 2950, SLVS=977 MP/s, w_pipe=3520=55x64,
         full_w=7040=55x128, CamNrv +0x698=1352 %8==0, ZPD_OPB=3, is_apsc=0).
       * Dual-Core 1:1 square-pixel LRC 4336x1662 (mR=+3.67px, mV=+2.75px) -> SyncRCCalc 3840x1600 + Stage-2 Aspect 12:5!
       * Clean Normal2Core / PAL 50p isolation: PAL 25p APS-C 4K (0x004c01cc/0x004c02a4 clear in_pal50=0),
         PAL 25p FF 4K (0x0880), NTSC 59.94p 4K (is_pal==0), HD, S&Q/TL, and Stills stay 100% Stock!
     - Fits contiguously inside 0x00c2f400..0x00c2fe20 (strictly < evffill_c2_v1 @ 0x00c2fe30).
  2. gate3_pal50_12b_file_c2_v1 (Level 19/20, av-cam.bin + libmpr.so):
     - av-cam.bin: convert_ext_isp_clip_size slot 0x38f744 -> {3840, 1600, 23} + all 18 100%-exclusive 4K 50p PAL
       (f8==1) descriptors (7 XAVC S, 2 XAVC S-I, 9 XAVC HS: 2160->1600, S-I half-H 1072->800, stock AVC L5.2 / HEVC L5.1,
       0 overlap with bitrate_4k_pro_c2_v1!). NTSC 59.94p (f8==0), 25p/24p/30p, HD, and proxies stay 100% UNTOUCHED STOCK!
     - libmpr.so: PIC AArch64 cave 0x2e4700..0x2e4ab0 (0 ADRP/ADR, 0 .data/.bss, stock elst) rewriting ONLY 4K main
       stream at fr == 5 (50.00p PAL ONLY!), sq_mode==0, is_sub==0 -> 3840x1600!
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

G3P5_ADDR_REG         = 0x00117000
G3P5_REG_ON           = 0x47335035   # 'G3P5'
G3P5_REG_OFF          = 0x46460000
G3P5_ADDR_CFG         = 0x00117040
G3P5_ADDR_STATE       = 0x00117140
G3P5_ADDR_SPI_BASE    = 0x00117200   # STATE + 0xc0
G3P5_ADDR_JOBS        = 0x00117300
G3P5_ADDR_ZPD_OPB     = 0x00117400
G3P5_ADDR_ZPD_0821    = 0x001174C4   # entry [24] (0x0821) + 4
G3P5_ADDR_BUNDLE      = 0x00117500
G3P5_ADDR_SHADOW_TMPL = G3P5_ADDR_BUNDLE + 264
G3P5_ADDR_REC_FF      = 0x0011A800 + 30 * 0x170
G3P5_ADDR_CC_HEAD_L   = 0x0011D800
G3P5_ADDR_CC_ZAF_NORM = 0x0011F800
G3P5_ADDR_DELTAS      = 0x00120800
G3P5_ADDR_DELTAS_LIM  = 0x00123000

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


def make_delta_stream(src_words: list[int], dst_words: list[int]) -> bytes:
    assert len(src_words) == len(dst_words)
    diffs = [(i, w) for i, (s, w) in enumerate(zip(src_words, dst_words)) if s != w]
    out = bytearray(struct.pack("<I", len(diffs)))
    for idx, val in diffs:
        out += struct.pack("<II", idx, val)
    assert (len(out) & 3) == 0
    return bytes(out)


def get_spi_gate3_28blk() -> bytearray:
    """Exact 12-bit 8-lane MODE_SEL=0x02 (col 5) + 28-block IMX710 V-ROI SPI (129 bytes).
    7008x2688 active, actA=2704, r0005=0x05, r0006_07=1103 (0x044F), r0008_09=1354 (0x054A),
    r000e=21, r0010=28 (zaf_h=55), r0019=38."""
    col = bytearray(rd(0x010FDCB0 + r * 0x18 + 4 + 5, 1)[0] for r in range(129))
    for row, exp_va, exp_stock in (
        (0,   0x011F82D6, 0x02),  # r0001 MODE_SEL=0x02
        (2,   0x011F82E6, 0x00),  # r0005 NO-ROI stock col 5
        (28,  0x011F845E, 0x00),  # r0111 8L
        (108, 0x011F8672, 0x03),  # r0652 8L TX
        (118, 0x011F86A6, 0x00),  # r07d9 8L PHY
    ):
        got_va = struct.unpack_from("<I", rd(0x010FDCB0 + row * 0x18, 4))[0]
        assert got_va == exp_va and col[row] == exp_stock, f"SPI col 5 row {row} mismatch"

    r0006_07 = 21 * 48 + 95          # 1103 = 0x044F (mod 4 == 3!)
    r0008_09 = (2688 + 16 + 2 + 2) // 2  # 1354 = 0x054A (2*1354 = 2708 = actA+vob2+post)
    col[2]  = 0x05                   # Image V-ROI + ZAF V-ROI enabled
    col[3]  = r0006_07 & 0xFF        # 0x4F
    col[4]  = (r0006_07 >> 8) & 0xFF # 0x04
    col[5]  = r0008_09 & 0xFF        # 0x4A
    col[6]  = (r0008_09 >> 8) & 0xFF # 0x05
    col[7]  = 21                     # r000e
    col[8]  = 28                     # r0010 -> zaf_h = 2*28 - 1 = 55
    col[10] = 38                     # r0019 (21 + 38 = 59)
    return col


def make_gate3_row_bundle() -> bytes:
    """28-block 12-bit unbinned PAL 50p row bundle (idx=23, cloned from idx=9 0x0880, vmult=1!)."""
    new_h, new_zaf_h, r000e, r0019, crop_y = 2688, 55, 21, 38, 990
    h_in = new_h + 16 + 26  # 2730

    crop = get_row(0x00DE9A4C, 20, 9)
    struct.pack_into("<H", crop, 6, crop_y)
    struct.pack_into("<H", crop, 18, r000e)
    meta = get_row(0x00DEA8D4, 28, 9)
    zalign = get_row(0x00EE0ABE, 14, 9)
    struct.pack_into("<H", zalign, 8, crop_y)
    struct.pack_into("<H", zalign, 12, 19 + 48 * r000e)
    tbl_b = get_row(0x00DE9CA4, 28, 9)
    tbl_b[8] = 1  # CRITICAL: vmult=1 -> exact 50.000000 fps!
    stride = get_row(0x00DE9FEC, 12, 9)
    # Stock 0x0821 NTSC HV in unused NTSC slot; exact 50.000000 fps PAL HV in PAL slot
    ntsc_hv = get_row(0x00DEA154, 24, 23)
    pal_hv  = struct.pack("<IIBBBBIIBBBB", 488, 2950, 1, 59, 8, 0, 488, 2950, 1, 59, 8, 0)
    win0 = get_row(0x00EE01D6, 38, 9)
    struct.pack_into("<H", win0, 26, new_h)
    win1 = get_row(0x00EE064A, 38, 9)
    struct.pack_into("<H", win1, 26, new_zaf_h)
    zaf_out = get_row(0x00DEA6F4, 16, 9)
    ro = get_row(0x00EE0C62, 20, 9)
    struct.pack_into("<H", ro, 8, r0019)
    struct.pack_into("<H", ro, 12, 1600)
    struct.pack_into("<H", ro, 16, (h_in // 2) + 22)  # 1387 < 1475 = 2950/2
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
        "tramp_otp_hv", "tramp_write_spi", "g3p5_is_col_changed",
        "g3p5_slvsec_hold", "g3p5_slvsec_restart", "tramp_is_apsc",
        "tramp_cc_head", "tramp_cc_zaf", "tramp_dfe_get", "tramp_dfe_ptr",
        "tramp_sel_50p_a", "tramp_sel_50p_b", "tramp_sel_25p_a", "tramp_sel_25p_b",
        "tramp_syncrc_g3p5", "tramp_aspect_g3p5",
    ]
    ld_drv  = W24_DIR / "_tmp_g3p5_drv.ld"
    drv_c_o = W24_DIR / "_tmp_g3p5_drv_c.o"
    drv_s_o = W24_DIR / "_tmp_g3p5_drv_s.o"
    drv_elf = W24_DIR / "_tmp_g3p5_drv.elf"
    drv_bin = W24_DIR / "_tmp_g3p5_drv.bin"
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
sym_syncrc_cont       = 0x004d4431;
sym_aspect_call       = 0x00b392a5;
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.tramps))
        KEEP(*(.text.tramps_hi))
        KEEP(*(.text.g3p5_is_col_changed))
        KEEP(*(.text.g3p5_slvsec_hold))
        KEEP(*(.text.g3p5_slvsec_restart))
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
            cc_thumb + ["-c", str(W24_DIR / "gate3_pal50_12b_cp_drv.c"), "-o", str(drv_c_o)],
            cc_thumb + ["-c", str(W24_DIR / "gate3_pal50_12b_cp_tramps.S"), "-o", str(drv_s_o)],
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
    print("=== [1/2] Building gate3_pal50_12b_cp_c2_v1 (Level 16/17, cpapp-b.bin) ===")
    drv_padded, syms = compile_thumb_driver()
    print(f"  [THUMB DRV] 0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} "
          f"({len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B, free {DRV_RX_LIMIT - DRV_RX_BASE - len(drv_padded)} B)")

    cc_l, vtot_l = w23.synth_mode_b_dual_head(cp, 0x00D57C18, False, 2688, 55, 990, 1662, 21)
    cc_r, vtot_r = w23.synth_mode_b_dual_head(cp, 0x00D587D0, True,  2688, 55, 990, 1662, 21)
    assert vtot_l == vtot_r == 2845

    w318 = cc_l[0x318 // 4]
    zaf_n = w23.synth_zaf_3516_clean(cp, 0x00D6BD60, 55, 21, vtot_l, w318, alt_mode=False, a4_offset=25)
    alt_vtot = vtot_l + 55 - 25  # 2875 < 2950!
    alt_c8_hi = w318 + 55 - 25
    zaf_a = w23.synth_zaf_3516_clean(cp, 0x00D6BFD0, 55, 21, alt_vtot, alt_c8_hi, alt_mode=True)

    dl_l  = make_delta_stream(get_words(0x00D57C18, 750), cc_l)
    dl_r  = make_delta_stream(get_words(0x00D587D0, 750), cc_r)
    dl_zn = make_delta_stream(get_words(0x00D6BD60, 156), zaf_n)
    dl_za = make_delta_stream(get_words(0x00D6BFD0, 156), zaf_a)

    spi_28 = get_spi_gate3_28blk()
    row_bundle = make_gate3_row_bundle()

    words = []
    append_zero_blob(words, DRV_RX_BASE, drv_padded)
    append_zero_blob(words, G3P5_ADDR_REG, struct.pack("<I", G3P5_REG_ON))

    # Relocated RW copy of ZPD_OPB (0x00dee6b4, 31 x 8 B); entry [24] = (0x0821, 7, 0)
    zpd_buf = bytearray(rd(0x00DEE6B4, 31 * 8))
    assert struct.unpack_from("<IHH", zpd_buf, 24 * 8) == (0x0821, 7, 0)
    append_zero_blob(words, G3P5_ADDR_ZPD_OPB, bytes(zpd_buf))

    delta_cursor = G3P5_ADDR_DELTAS
    def place(blob: bytes) -> int:
        nonlocal delta_cursor
        va = delta_cursor
        append_zero_blob(words, va, blob)
        delta_cursor = (delta_cursor + len(blob) + 7) & ~7
        assert delta_cursor <= G3P5_ADDR_DELTAS_LIM, f"Delta overflow: 0x{delta_cursor:x}"
        return va

    append_zero_blob(words, G3P5_ADDR_SPI_BASE, bytes(spi_28))
    append_zero_blob(words, G3P5_ADDR_BUNDLE, row_bundle)

    # Precomputed 72 B shadow DrvParam template pointing all 11 table bases at (row_va - 23 * stride)
    tbl_specs = [
        (5,  20), (7,  28), (9,  28), (10, 12),
        (11, 24), (12, 24), (15, 16), (17, 20),
        (8,  14), (13, 38), (14, 38),
    ]
    tmpl = [0] * 18
    rb_va = G3P5_ADDR_BUNDLE
    for dp_idx, stride in tbl_specs:
        tmpl[dp_idx] = (rb_va - 23 * stride) & 0xFFFFFFFF
        rb_va += stride
    assert rb_va == G3P5_ADDR_BUNDLE + 262
    append_zero_blob(words, G3P5_ADDR_SHADOW_TMPL, struct.pack("<18I", *tmpl))

    va_dl = place(dl_l)
    va_dr = place(dl_r)
    va_zn = place(dl_zn)
    va_za = place(dl_za)

    jobs_blob = struct.pack(
        "<" + "4I" * 4,
        0x00D57C18, G3P5_ADDR_CC_HEAD_L,        3000, va_dl,
        0x00D587D0, G3P5_ADDR_CC_HEAD_L + 3000, 3000, va_dr,
        0x00D6BD60, G3P5_ADDR_CC_ZAF_NORM,       624, va_zn,
        0x00D6BFD0, G3P5_ADDR_CC_ZAF_NORM + 624, 624, va_za,
    )
    assert len(jobs_blob) == 0x40
    append_zero_blob(words, G3P5_ADDR_JOBS, jobs_blob)

    state_ptrs_blob = struct.pack(
        "<14I",
        G3P5_ADDR_REG,             # +0x08: reg_va
        G3P5_REG_OFF,              # +0x0c: reg_off_magic
        0x018AEB8C,                # +0x10: live_imx_va
        0x01210F4A,                # +0x14: cc_nocache_va
        G3P5_ADDR_ZPD_0821,        # +0x18: zpd_0821_va
        0x010FDCB0,                # +0x1c: spi_tbl_va
        0x010FE8E0,                # +0x20: col_tbl_va
        0x0039C469,                # +0x24: build_rec_fn (Thumb)
        G3P5_ADDR_BUNDLE + 0x70,   # +0x28: hv_pal_va (NTSC at -24)
        G3P5_ADDR_SHADOW_TMPL,     # +0x2c: shadow_tmpl_va
        G3P5_ADDR_JOBS,            # +0x30: jobs_va
        G3P5_ADDR_CC_HEAD_L,       # +0x34: cc_head_l
        G3P5_ADDR_REC_FF,          # +0x38: rec_ff
        0,                         # +0x3c: pad_3c
    )
    assert len(state_ptrs_blob) == 0x38
    append_zero_blob(words, G3P5_ADDR_STATE + 0x08, state_ptrs_blob)

    dfe_blob = struct.pack(
        "<6I",
        G3P5_ADDR_REC_FF,
        G3P5_ADDR_REC_FF + 0x24,
        G3P5_ADDR_REC_FF + 0xF0,
        G3P5_ADDR_REC_FF + 0x15C,
        0x00ECB40A,
        0x01000000,
    )
    append_zero_blob(words, G3P5_ADDR_STATE + 0x48, dfe_blob)

    # Marker cfg @ G3P5_ADDR_CFG: kind=7 (ff60p_menu passive!)
    append_zero_blob(words, G3P5_ADDR_CFG, struct.pack("<BBBBI", 7, 1, 23, 1, 0))

    # Relocate ZPD_OPB consumers (0x003DD868 & 0x00A3BC52) to RW 0x00117400 (0 .rodata writes!)
    z1_orig = bytearray(rd(0x003DD868, 0x10)); z1_new = bytearray(z1_orig)
    z1_new[0x00:0x04] = enc_movw_t3(0, G3P5_ADDR_ZPD_OPB & 0xFFFF)
    z1_new[0x0A:0x0E] = enc_movt_t1(0, G3P5_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x003DD868, bytes(z1_new)))

    z2_orig = bytearray(rd(0x00A3BC52, 0x0C)); z2_new = bytearray(z2_orig)
    z2_new[0x00:0x04] = enc_movw_t3(1, G3P5_ADDR_ZPD_OPB & 0xFFFF)
    z2_new[0x06:0x0A] = enc_movt_t1(1, G3P5_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x00A3BC52, bytes(z2_new)))

    hook_specs = [
        # 14 core Dual-Core 0x0821 driver hooks:
        (0x0098CD86, bytes.fromhex("03460020"),         enc_b_w_t4(0x0098CD86, syms["tramp_vt18"])),
        (0x0098CD9E, bytes.fromhex("03464af67c40"),     enc_b_w_t4(0x0098CD9E, syms["tramp_vt1c"]) + enc_t16(0xBF00)),
        (0x0098CDBE, bytes.fromhex("03464af65c70"),     enc_b_w_t4(0x0098CDBE, syms["tramp_vt20"]) + enc_t16(0xBF00)),
        (0x0098CDE4, bytes.fromhex("03464af68c70"),     enc_b_w_t4(0x0098CDE4, syms["tramp_vt24"]) + enc_t16(0xBF00)),
        (0x0098D2B6, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0098D2B6, syms["tramp_otp_hv"])),
        (0x0098C806, bytes.fromhex("4df6b040c0f20f10"), enc_b_w_t4(0x0098C806, syms["tramp_write_spi"]) + enc_t16(0xBF00) * 2),
        (0x0098CA4C, bytes.fromhex("10784ef6e002"),     enc_b_w_t4(0x0098CA4C, syms["g3p5_is_col_changed"]) + enc_t16(0xBF00)),
        (0x0098D6C6, bytes.fromhex("d0f83415"),         enc_b_w_t4(0x0098D6C6, syms["g3p5_slvsec_hold"])),
        (0x0098D6D8, bytes.fromhex("90f88116"),         enc_b_w_t4(0x0098D6D8, syms["g3p5_slvsec_restart"])),
        (0x0098B072, bytes.fromhex("0146b1f5804f"),     enc_b_w_t4(0x0098B072, syms["tramp_is_apsc"]) + enc_t16(0xBF00)),
        (0x002731F8, bytes.fromhex("016845f22002"),     enc_b_w_t4(0x002731F8, syms["tramp_cc_head"]) + enc_t16(0xBF00)),
        (0x002736B8, bytes.fromhex("016845f21f02"),     enc_b_w_t4(0x002736B8, syms["tramp_cc_zaf"]) + enc_t16(0xBF00)),
        (0x00873FB0, bytes.fromhex("b0b502af"),         enc_b_w_t4(0x00873FB0, syms["tramp_dfe_get"])),
        (0x00874094, bytes.fromhex("80b56f46"),         enc_b_w_t4(0x00874094, syms["tramp_dfe_ptr"])),
        # 6 Wave 24 PAL 50p selector isolation, SyncRCCalc & Stage-2 Aspect hooks:
        (0x00B29B5C, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x00B29B5C, syms["tramp_sel_50p_a"]) + enc_t16(0xBF00) * 2),
        (0x00B29B70, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x00B29B70, syms["tramp_sel_50p_b"]) + enc_t16(0xBF00) * 2),
        (0x004C01CC, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x004C01CC, syms["tramp_sel_25p_a"]) + enc_t16(0xBF00) * 2),
        (0x004C02A4, bytes.fromhex("40f6210140f62106"), enc_b_w_t4(0x004C02A4, syms["tramp_sel_25p_b"]) + enc_t16(0xBF00) * 2),
        (0x004D442C, bytes.fromhex("aaf84800"),         enc_b_w_t4(0x004D442C, syms["tramp_syncrc_g3p5"])),
        (0x004D4DB6, bytes.fromhex("64f275f2"),         enc_bl_t1 (0x004D4DB6, syms["tramp_aspect_g3p5"])),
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
        (0x0098B07C, rd(0x0098B07C, 16)), (0x00273200, rd(0x00273200, 16)),
        (0x002736C0, rd(0x002736C0, 16)), (0x00873FB8, rd(0x00873FB8, 16)),
        (0x0087409C, rd(0x0087409C, 16)), (0x00B29B7C, rd(0x00B29B7C, 16)),
        (0x004C01D4, rd(0x004C01D4, 16)), (0x004C02AC, rd(0x004C02AC, 16)),
        (0x004D4430, rd(0x004D4430, 16)), (0x004D4DBC, rd(0x004D4DBC, 16)),
        (0x00DE99D4, rd(0x00DE99D4, 16)), (0x00DEE6B4, rd(0x00DEE6B4, 16)),
        (0x00116FF0, b"\x00" * 16),       (0x00123000, b"\x00" * 16),
    ]
    for ga, gb in guards:
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:08x} overlaps 0x{va:08x}"

    design = "gate3_pal50_12b_cp_c2_v1"
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    doc = {
        "design": design,
        "build": "a7c2_201",
        "title": "Wave 24 Silicon Mode 2 (Gate 3 Mode B PAL 50p 28-Block 12-bit Unbinned 2.40:1 CinemaScope CP): Native Dual-Core 0x0821 MSEL=0x02 V-ROI (7008x2688 -> 4336x1662 LRC -> 3840x1600, S3=2844, T_ro=19.281ms < 20.00ms, ZAF_ALT=2875 < 2950, NTSC/25p/HD Stock!)",
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 LICENSE_TYPE_*)",
        "generated_by": "wave24_silicon_modes/build_gate3_pal50_12b_v1.py",
        "g3p5_register": f"0x{G3P5_ADDR_REG:08x}",
        "native_mode_id": "0x0821",
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B)",
        "rw_ram": f"0x{G3P5_ADDR_REG:08x}..0x{delta_cursor:08x}",
        "meta": {
            "sensor": "7008x2688 active (92.1%-FF 12-bit unbinned MSEL=0x02 + 28-blk V-ROI r0005=0x05, r0006/07=1103, r0008/09=1354, r000e=21, r0010=28, r0019=38, 8L pad=0x20, full PDAF)",
            "lrc_out": "4336x1662 (1:1 square-pixel Dual-Core LRC h_scale=0x19dc, v_scale=0x19e1, mR=+3.67px, mV=+2.75px, w_pipe=3520=55x64, full_w=7040=55x128)",
            "venc_out": "3840x1600 (2.40:1 CinemaScope @ 50.000p PAL ONLY; NTSC 59.94p & PAL 25p APS-C/FF stay 100% Stock!)",
            "vtot": 2845, "s3_live": 2844, "t_ro_ms_pal": 19.281, "zaf_alt": 2875, "vmax": 2950,
            "isolation": "in_pal50 set ONLY at 50p 0x0821 (0x00b29b5c/0x00b29b70) when is_pal==1; cleared at 25p APS-C (0x004c01cc/0x004c02a4)!",
        },
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }
    (OUT_DIR / f"{design}.json").write_text(json.dumps(doc, indent=1) + "\n", encoding="utf8")

    hdr_lines = [
        f"/* Generated by wave24_silicon_modes/build_gate3_pal50_12b_v1.py: {design}. Strictly volatile RAM-only. */",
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
    print(f"  [BUILT] {design}: {len(final_words)} RAM words, deltas L={len(dl_l)}B R={len(dl_r)}B ZN={len(dl_zn)}B ZA={len(dl_za)}B -> 0x{delta_cursor:08x}")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_sig = struct.pack("<I", G3P5_ADDR_REG) + b"\x00\x00\x00\x00" + struct.pack("<I", G3P5_REG_ON)
    pins = {}
    for lv in (16, 17):
        out_so = OUT_DIR / f"libJit_c2_level{lv}_{design}.so"
        cmd = cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="{hdr_path.as_posix()}"', "readcheck.c", str(LIBSC_P), "-o", str(out_so)]
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        assert design.encode("ascii") in raw_so, f"Missing design string in {out_so.name} (header shadowing!)"
        assert embed_sig in raw_so, f"Missing G3P5_ADDR_REG/ON embedded word in {out_so.name}!"
        sha = hashlib.sha256(raw_so).hexdigest()
        assert len(raw_so) <= 65520, f"{out_so.name} exceeded 65520 B: {len(raw_so)} B!"
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = (sha, len(raw_so))
    return pins


def collect_av_gate3_pal50_writes():
    """Collect EXACT writes for all 18 100%-exclusive 4K 50p PAL (f8 == 1) descriptors
    for f0 in {0x04 (XAVC S), 0x18 (XAVC S-I), 0x0e (XAVC HS)}.
    ZERO level bumps (already AVC L5.2 0x34 / HEVC L5.1 0x99), ZERO bitrate/RC touches (0 overlap with bitrate_4k_pro!),
    NTSC 59.94p (f8 == 0), 25p/24p/30p, HD, and proxies stay 100% UNTOUCHED STOCK!"""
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
        if f4 == 0 and f0 in (0x04, 0x18, 0x0E) and f8 == 1 and (w, h) == (3840, 2160):
            target_descs.append((idx, base, f0, f8, key))
        else:
            other_keys.add(key)

    assert len(target_descs) == 18, f"Expected 18 4K 50p PAL descriptors, got {len(target_descs)}"
    writes = []
    # convert_ext_isp_clip_size slot 0x38f744 ({5760, 3240, 10}) -> {3840, 1600, 23}
    clip_old = struct.pack("<III", 5760, 3240, 10)
    clip_new = struct.pack("<III", 3840, 1600, 23)
    assert av[0x38F744:0x38F750] == clip_old
    writes.append((0x38F744, clip_old, clip_new))

    seen_profs = set()
    for idx, base, f0, f8, key in target_descs:
        assert key not in other_keys, f"idx={idx} key={key} shared with non-target descriptor!"
        poff = prof_by_key[key]
        assert poff not in seen_profs, f"Duplicate profile @ 0x{poff:x}"
        seen_profs.add(poff)
        assert struct.unpack_from("<I", av, poff + 0x4C)[0] == 0x1680
        writes.append((base + 0x80, struct.pack("<H", 2160), struct.pack("<H", 1600)))
        writes.append((poff + 0x06, struct.pack("<H", 2160), struct.pack("<H", 1600)))
        writes.append((poff + 0x38, struct.pack("<I", 2160), struct.pack("<I", 1600)))
        if f0 == 0x18:
            writes.append((poff + 0x56, struct.pack("<H", 1072), struct.pack("<H", 800)))
        if f0 in (0x04, 0x18):
            assert av[poff + 0xA7] == 0x34  # Already AVC L5.2
            writes.append((poff + 0x90, struct.pack("<H", 2160), struct.pack("<H", 1600)))
        if f0 == 0x0E:
            assert av[poff + 0x9E] == 0x99  # Already HEVC L5.1
            writes.append((poff + 0x8C, struct.pack("<H", 2160), struct.pack("<H", 1600)))

    writes.sort(key=lambda x: x[0])
    for fo, ob, nb in writes:
        assert av[fo : fo + len(ob)] == ob, f"av-cam stock mismatch @ 0x{fo:x}"
        assert ob != nb
    for (a, oa, _), (b, _, _) in zip(writes, writes[1:]):
        assert a + len(oa) <= b, f"av-cam overlap @ 0x{a:x}"
    return writes, len(target_descs)


def build_file_module() -> dict:
    print("=== [2/2] Building gate3_pal50_12b_file_c2_v1 (Level 19/20, av-cam.bin + libmpr.so) ===")
    design = "gate3_pal50_12b_file_c2_v1"
    ld_f  = W24_DIR / f"_tmp_{design}.ld"
    res_o = W24_DIR / f"_tmp_{design}_res.o"
    tr_o  = W24_DIR / f"_tmp_{design}_tr.o"
    elf_f = W24_DIR / f"_tmp_{design}.elf"
    bin_f = W24_DIR / f"_tmp_{design}.bin"

    ld_f.write_text(f"""ENTRY(g3p5_tramp_enc1)
libmpr_ret_enc1    = 0x0d2ccc;
libmpr_ret_enc2    = 0x0d2fac;
libmpr_ret_track   = 0x21f2fc;
SECTIONS {{
    . = 0x{MPR_CAVE_BASE:06x};
    .text : {{
        KEEP(*(.text.g3p5_tramp_enc1))
        KEEP(*(.text.g3p5_tramp_enc2))
        KEEP(*(.text.g3p5_tramp_track))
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
            cc_a64_cave + ["-c", str(W24_DIR / "gate3_pal50_12b_file_resolver.c"), "-o", str(res_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
             "-c", str(W24_DIR / "gate3_pal50_12b_file_tramps.S"), "-o", str(tr_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_f}", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
             str(tr_o), str(res_o), "-o", str(elf_f)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_f), str(bin_f)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True)
            if r.returncode != 0:
                raise RuntimeError(f"A64 cave compile failed:\n{r.stdout}\n{r.stderr}")

        syms = parse_elf64_syms(elf_f.read_bytes(), {"g3p5_tramp_enc1", "g3p5_tramp_enc2", "g3p5_tramp_track"})
        assert syms["g3p5_tramp_enc1"] == MPR_CAVE_BASE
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
        ("SetEncOpenParam",  0x0D2CBC, bytes.fromhex("600b4079"), enc_a64_b(0x0D2CBC, syms["g3p5_tramp_enc1"])),
        ("SetEncOpenParam2", 0x0D2F9C, bytes.fromhex("600b4079"), enc_a64_b(0x0D2F9C, syms["g3p5_tramp_enc2"])),
        ("MP4TrackMerge",    0x21F2F8, bytes.fromhex("07840079"), enc_a64_b(0x21F2F8, syms["g3p5_tramp_track"])),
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

    av_writes, n_descs = collect_av_gate3_pal50_writes()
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
        f"/* Generated by wave24_silicon_modes/build_gate3_pal50_12b_v1.py: {design}. Strictly volatile RAM-only. */",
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
        "label": "Wave 24 Silicon Mode 2 (Gate 3 Mode B PAL 50p 2.40:1 CinemaScope 3840x1600 Encoder+Muxer: 18 4K 50p PAL profiles 2160->1600, stock AVC L5.2 / HEVC L5.1, stock elst, NTSC 59.94p & 25p untouched!)",
        "generated_by": "wave24_silicon_modes/build_gate3_pal50_12b_v1.py",
        "cave": f"0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x}",
        "cave_bytes": len(cave),
        "lm_hooks": [{"name": nm, "va": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for nm, va, ob, nb in hooks],
        "av_profiles_patched": n_descs,
        "av_write_count": len(av_writes),
        "target_width": 3840,
        "target_height": 1600,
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
    embed_clip = struct.pack("<III", 3840, 1600, 23)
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
        assert embed_clip in raw_so, f"Missing 3840x1600 clip table payload in {out_so.name}!"
        assert cave[:16] in raw_so, f"Missing libmpr cave payload in {out_so.name}!"
        sha = hashlib.sha256(raw_so).hexdigest()
        assert len(raw_so) <= 65520, f"{out_so.name} exceeded 65520 B: {len(raw_so)} B!"
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = (sha, len(raw_so))
    return pins


def main():
    cp_pins   = build_cp_module()
    file_pins = build_file_module()
    print("\n=== Wave 24 Mode 2 (gate3_pal50_12b) Build Summary ===")
    for lv, (sha, sz) in sorted(cp_pins.items()):
        print(f"  L{lv} gate3_pal50_12b_cp_c2_v1   : {sz:5d} B  {sha}")
    for lv, (sha, sz) in sorted(file_pins.items()):
        print(f"  L{lv} gate3_pal50_12b_file_c2_v1 : {sz:5d} B  {sha}")


if __name__ == "__main__":
    main()
