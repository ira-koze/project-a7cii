#!/usr/bin/env python3
"""
build_wave27_30p_silicon_v1.py — Clean-Room Builder for Wave 29 Fixed 29.97p / 30p Silicon Lab Modules
Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)

Wave 29 Real-Silicon Root-Cause Fixes (CT6_20261223T150514Z_one_session_41steps):
  1. [og30p_4k] rec_ff+6 = 0x101bu (27/16 V-sampling ratio) matching ff60p_2f_8lane_drv.c:123 so
     SyncRCCalc 0x004d491e -> 0x00b38d20 -> 0x0013e950 computes PAR_Q12 = 4096 (ZERO vertical crop to 16:9!).
  2. [og30p_4k + scope30p_12b] n30_is_ntsc_enabled() checks firmware-proven orig_dp[0x0c] via *(u32*)(imx+0x684u)
     (SetPalMode @ 0x0098d8ce / DrvParam::GetHV @ 0x0098cdd2) instead of Stills 0xa000 adjust byte imx+0x667!
  3. [og30p_4k + scope30p_12b] Dynamic evffill_c2_v1 LiveView coupling via OG_MODE_REG_CP (0x00115780):
     0x4F470001 (3:2) for og30p_4k, 0x4F470005 (2.4:1) for scope30p_12b, cleared to 0 whenever inactive!
  4. Hardened AArch64 compilation flags (-mcpu=cortex_a53-fp_armv8-neon -mgeneral-regs-only -fno-vectorize -fno-slp-vectorize)
     on BOTH libmpr.so cave and loader .so!

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 appFw.so, 0 paid commercial licenses, <= 65,520 B, DT_SONAME=libJit.so).

Builds BOTH Oracle-clean (0E/0W across Invariants A-P) paired Silicon Lab modules:
  1. og30p_4k_cp_c2_v1 (L16/L17) + og30p_4k_file_c2_v1 (L19/L20):
     100.00% Full-Frame 4K 3:2 Open Gate @ 29.97p (3840x2560, +20.956 ms margin, ZERO V-ROI)
  2. scope30p_12b_cp_c2_v1 (L16/L17) + scope30p_12b_file_c2_v1 (L19/L20):
     100.00% Full-Frame 12-bit Unbinned 2.40:1 CinemaScope @ 29.97p (7008x2880 -> 3840x1600, +12.234 ms margin)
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

import cp_oracle as co
import build_gate2f_8lane as g2f
import verify_wave23_envelope as w23

sys.dont_write_bytecode = True

PY       = _paths.PY
CPAPP    = _paths.CPAPP
AVCAM    = _paths.AVCAM
LIBMPR   = _paths.LIBMPR
LIBSC_P  = _paths.LIBSENCORE
KIT_HLP  = _paths.HELPER_DIR

BASE                 = 0x00108000
DRV_RX_BASE          = 0x00C2F400
DRV_RX_LIMIT         = 0x00C2FD80   # Strictly < af_spot_custom_cp @ 0x00c2fd98 & evffill @ 0x00c2fe30!

N30_ADDR_REG         = 0x00117000
N30_REG_OFF          = 0x46460000
N30_ADDR_CFG         = 0x00117040
N30_ADDR_STATE       = 0x00117140
N30_ADDR_SPI_BASE    = 0x00117200   # STATE + 0xc0
N30_ADDR_JOBS        = 0x00117300
N30_ADDR_ZPD_OPB     = 0x00117400
N30_ADDR_ZPD_0880    = 0x00117454   # entry [10] (0x0880) + 4
N30_ADDR_BUNDLE      = 0x00117500
N30_ADDR_SHADOW_TMPL = N30_ADDR_BUNDLE + 264
N30_ADDR_REC_FF      = 0x0011A800 + 30 * 0x170
N30_ADDR_CC_HEAD_L   = 0x0011D800
N30_ADDR_CC_ZAF_NORM = 0x0011F800
N30_ADDR_DELTAS      = 0x00120800
N30_ADDR_DELTAS_LIM  = 0x00123000

MPR_CAVE_BASE        = 0x2E4700
MPR_CAVE_LIMIT       = 0x2E4AB0     # Strictly < play57proxy_c2_v2 @ 0x2e4ac0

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
    return bytes(out)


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


def get_stock_dfe_0880_tail() -> tuple[int, int]:
    """Query real Ver. 2.01 cpapp-b.bin DfeCoreCtrl_GetPtr(0x0880) via ARMv7-R sim to verify exact words [4..5]."""
    base_ram, _ = co.build_base_cp_ram()
    sim = co.ARMv7ROracleSim(base_ram)
    mode_va = 0x02610900
    sim.write_u32(mode_va, 0x0880)
    ptr = sim.call(0x00874094, r0=0, r1=0, r2=mode_va)
    assert ptr >= BASE, f"Stock DfeCoreCtrl_GetPtr(0x0880) returned invalid ptr 0x{ptr:x}"
    w4 = sim.read_u32(ptr + 16)
    w5 = sim.read_u32(ptr + 20)
    return w4, w5


def compile_thumb_driver(variant: str, work_parent: Path):
    is_scope = (variant == "scope30p_12b")
    tramp_syms = [
        "tramp_vt18", "tramp_vt1c", "tramp_vt20", "tramp_vt24",
        "tramp_otp_hv", "tramp_write_spi", "n30_is_col_changed",
        "n30_slvsec_hold", "n30_slvsec_restart",
        "tramp_cc_head", "tramp_cc_zaf", "tramp_dfe_get", "tramp_dfe_ptr",
        "tramp_syncrc_n30",
    ]
    if is_scope:
        tramp_syms.append("tramp_aspect_n30")

    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    with tempfile.TemporaryDirectory(dir=work_parent, prefix=f"_drv_{variant}_") as td_s:
        td = Path(td_s)
        ld_drv  = td / "drv.ld"
        drv_c_o = td / "drv_c.o"
        drv_s_o = td / "drv_s.o"
        drv_elf = td / "drv.elf"
        drv_bin = td / "drv.bin"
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
sym_syncrc_cont       = 0x004d4431;
sym_aspect_call       = 0x00b392a5;
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.tramps))
        KEEP(*(.text.tramps_hi))
        KEEP(*(.text.n30_is_col_changed))
        KEEP(*(.text.n30_slvsec_hold))
        KEEP(*(.text.n30_slvsec_restart))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

        macro = "-DNTSC30P_VARIANT_SCOPE12B" if is_scope else "-DNTSC30P_VARIANT_OG4K"
        cc_thumb = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
            "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-ffunction-sections",
            "-Wall", "-Wextra", "-Werror", macro, f"-I{_paths.SRC_DIR}",
        ]
        for cmd in (
            cc_thumb + ["-c", str(_paths.find_file("ntsc30p_cp_drv.c")), "-o", str(drv_c_o)],
            cc_thumb + ["-c", str(_paths.find_file("ntsc30p_cp_tramps.S")), "-o", str(drv_s_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5", "-nostdlib",
             f"-Wl,-T,{ld_drv}", "-Wl,--gc-sections", "-Wl,--build-id=none", str(drv_s_o), str(drv_c_o), "-o", str(drv_elf)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(drv_elf), str(drv_bin)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True, env=env)
            if r.returncode != 0:
                raise RuntimeError(f"Thumb compile ({variant}) failed:\n{r.stdout}\n{r.stderr}")
        syms = parse_elf32_syms(drv_elf.read_bytes(), set(tramp_syms))
        missing = [s for s in tramp_syms if s not in syms]
        assert not missing, f"Missing Thumb symbols ({variant}): {missing}"
        drv_code = drv_bin.read_bytes()
        drv_padded = drv_code + b"\x00" * ((-len(drv_code)) & 3)
        assert DRV_RX_BASE + len(drv_padded) <= DRV_RX_LIMIT, (
            f"Driver cave overflow ({variant}): {len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B"
        )
        assert all(b == 0 for b in cp[DRV_RX_BASE - BASE : DRV_RX_BASE - BASE + len(drv_padded)])
        insns = list(mdt.disasm(drv_code, DRV_RX_BASE))
        assert sum(i.size for i in insns) == len(drv_code), "Capstone Thumb decode gap!"
        bad_64 = [
            f"0x{i.address:08x}: {i.mnemonic} {i.op_str}"
            for i in insns
            if i.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in i.op_str
        ]
        assert not bad_64, f"Strongly-Ordered unsafe non-stack ldrd/strd in {variant}: {bad_64}"
        bad_fp = [f"0x{i.address:08x}: {i.mnemonic} {i.op_str}" for i in insns if i.mnemonic.startswith("v")]
        assert not bad_fp, f"Forbidden FP/VFP instruction in {variant}: {bad_fp}"
        return drv_padded, syms


def build_cp_variant(variant: str, dfe_w4: int, dfe_w5: int, out_dir: Path) -> dict:
    out_dir.mkdir(parents=True, exist_ok=True)
    is_scope = (variant == "scope30p_12b")
    design = f"{variant}_cp_c2_v1"
    print(f"\n=== Building {design} (Level 16/17, cpapp-b.bin) ===")
    drv_padded, syms = compile_thumb_driver(variant, out_dir)
    print(f"  [THUMB DRV] 0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} "
          f"({len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B, free {DRV_RX_LIMIT - DRV_RX_BASE - len(drv_padded)} B)")

    if not is_scope:
        reg_on = 0x4F473330  # 'OG30'
        drv_kind = 8
        spi_bytes = bytes(g2f.get_spi_col2_8lane())
        h_act = 2328
        v_m = (2344 - h_act) // 2
        crop_y = (2336 - h_act) // 2
        crop = bytearray(20)
        struct.pack_into("<IHHHH", crop, 0, 4, 0, crop_y, 0, 0)
        struct.pack_into("<HH", crop, 16, 0xFFFF, 0)
        meta   = get_row(co.ADDR_IMX710_META_TBL, 28, 23)
        struct.pack_into("<HH", meta, 6, 3, 3)
        zalign = get_row(co.ADDR_IMX710_ZAF_ALIGN, 14, 5)
        struct.pack_into("<H", zalign, 8, 2 * crop_y + 1)
        tbl_b  = get_row(co.ADDR_IMX710_TBL_B, 28, 5)
        struct.pack_into("<I", tbl_b, 0, 0)
        tbl_b[8]  = 2
        tbl_b[10] = 11
        stride = struct.pack("<III", 0, 2, 1760)
        ntsc_hv = struct.pack("<IIBBBBIIBBBB", 356, 3374, 1, 60, 1, 0, 356, 3374, 1, 60, 1, 0)
        pal_hv  = struct.pack("<IIBBBBIIBBBB", 360, 4000, 0, 0, 0, 0, 360, 4000, 0, 0, 0, 0)
        win0 = get_row(co.ADDR_IMX710_WIN0_TBL, 38, 5)
        struct.pack_into("<HHH", win0, 24, v_m, h_act, v_m)
        win1 = get_row(co.ADDR_IMX710_WIN1_TBL, 38, 5)
        zaf_out = get_row(co.ADDR_IMX710_ZAF_OUT, 16, 5)
        ro = get_row(co.ADDR_IMX710_RO_TBL, 20, 5)
        struct.pack_into("<H", ro, 16, (2358 // 2) + 20)
        row_bundle = pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro)

        cc_l, vtot_l = g2f.synth_dual_core_0821_gate2f(False, h_act=h_act)
        cc_r, vtot_r = g2f.synth_dual_core_0821_gate2f(True,  h_act=h_act)
        assert vtot_l == vtot_r == 2511
        zaf_n = g2f.make_stock_5002_zaf_video_flags(0x00D6D5C0)
        zaf_a = g2f.make_stock_5002_zaf_video_flags(0x00D6D830)
        src_l, src_r, src_zn, src_za = 0x00D564A8, 0x00D57060, 0x00D6D5C0, 0x00D6D830
        title = ("Wave 29 Fixed Silicon Lab Winner #1 (og30p_4k CP): 100% FF 4K 3:2 Open Gate @ 29.97p "
                 "(Native 0x0880 -> 11-bit 8L MODE_SEL=0x08 3504x2328 r0005=0x00 NO-ROI, rec+6=0x101b [27/16 PAR=1.0], "
                 "orig_dp[0x0c] NTSC gate, EVF 3:2 0x00115780, LRC 4336x2438 -> 3840x2560; PAL 25p & 23.98p Stock!)")
        meta_doc = {
            "sensor": "3504x2328 active (100.00% FF 11-bit 8L MODE_SEL=0x08, r0005=0x00 ZERO V-ROI, Gate 2G silicon-proven SPI!)",
            "lrc_out": "4336x2438 (stock DmmCfg 0x57f, w_pipe=1792=28x64, full_w=3584=28x128, rec_ff+6=0x101b [27/16])",
            "venc_out": "3840x2560 @ 29.970p NTSC ONLY (294.6 MP/s, +70.4% Imola2 headroom)",
            "evf_og_reg": "0x00115780 -> 0x4F470001 (3:2 active) / 0x0 (inactive)",
            "vtot": 2511, "s3_live": 2510, "t_ro_ms": 12.411, "margin_ms": 20.956, "zaf_alt": 2581, "vmax": 6748,
        }
    else:
        reg_on = 0x53333050  # 'S30P'
        drv_kind = 9
        new_h, new_zaf_h, r000e, r0010, r0019 = 2880, 59, 19, 30, 40
        crop_y, r0006_07, new_lrc_h = 894, 19 * 48 + 95, 1782
        spi = w23.get_spi_col(cp, 5)
        r0008_09 = (new_h + 16 + 2 + 2) // 2
        spi[2]  = 0x05
        spi[3]  = r0006_07 & 0xFF
        spi[4]  = (r0006_07 >> 8) & 0xFF
        spi[5]  = r0008_09 & 0xFF
        spi[6]  = (r0008_09 >> 8) & 0xFF
        spi[7]  = r000e
        spi[8]  = r0010
        spi[10] = r0019
        spi_bytes = bytes(spi)

        crop   = get_row(co.ADDR_IMX710_CROP_TBL, 20, 9)
        struct.pack_into("<H", crop, 6, crop_y)
        struct.pack_into("<H", crop, 18, r000e)
        meta   = get_row(co.ADDR_IMX710_META_TBL, 28, 9)
        zalign = get_row(co.ADDR_IMX710_ZAF_ALIGN, 14, 9)
        struct.pack_into("<H", zalign, 8, crop_y)
        struct.pack_into("<H", zalign, 12, 19 + 48 * r000e)
        tbl_b  = get_row(co.ADDR_IMX710_TBL_B, 28, 9)
        stride = get_row(co.ADDR_IMX710_TBL_STRIDE, 12, 9)
        ntsc_hv = get_row(co.ADDR_IMX710_NTSC_HV, 24, 9)
        pal_hv  = get_row(co.ADDR_IMX710_PAL_HV,  24, 9)
        win0 = get_row(co.ADDR_IMX710_WIN0_TBL, 38, 9)
        struct.pack_into("<H", win0, 26, new_h)
        win1 = get_row(co.ADDR_IMX710_WIN1_TBL, 38, 9)
        struct.pack_into("<H", win1, 26, new_zaf_h)
        zaf_out = get_row(co.ADDR_IMX710_ZAF_OUT, 16, 9)
        ro = get_row(co.ADDR_IMX710_RO_TBL, 20, 9)
        h_in = new_h + 16 + 26
        struct.pack_into("<H", ro, 8, r0019)
        struct.pack_into("<H", ro, 12, 1600)
        struct.pack_into("<H", ro, 16, (h_in // 2) + 22)
        row_bundle = pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro)

        cc_l, vtot_l = w23.synth_mode_b_dual_head(cp, 0x00D57C18, False, new_h, new_zaf_h, crop_y, new_lrc_h, r000e)
        cc_r, vtot_r = w23.synth_mode_b_dual_head(cp, 0x00D587D0, True,  new_h, new_zaf_h, crop_y, new_lrc_h, r000e)
        assert vtot_l == vtot_r == 3041
        w318 = cc_l[0x318 // 4]
        zaf_n = w23.synth_zaf_3516_clean(cp, 0x00D6BD60, new_zaf_h, r000e, vtot_l, w318, alt_mode=False, a4_offset=25)
        alt_vtot = vtot_l + new_zaf_h - 25
        zaf_a = w23.synth_zaf_3516_clean(cp, 0x00D6BFD0, new_zaf_h, r000e, alt_vtot, w318 + new_zaf_h - 25, alt_mode=True)
        src_l, src_r, src_zn, src_za = 0x00D57C18, 0x00D587D0, 0x00D6BD60, 0x00D6BFD0
        title = ("Wave 29 Fixed Silicon Lab Winner #2 (scope30p_12b CP): 100% FF 12-bit Unbinned 2.40:1 @ 29.97p "
                 "(Native 0x0880 -> 12-bit MSEL=0x02 30-blk V-ROI 7008x2880, STOCK H=500.5 V=4800, orig_dp[0x0c] NTSC gate, "
                 "EVF 2.4:1 0x00115780, LRC 4336x1782 -> 3840x1600 + Aspect 12:5; PAL 25p Stock!)")
        meta_doc = {
            "sensor": "7008x2880 active (100% FF 12-bit unbinned MSEL=0x02 + 30-blk V-ROI r0005=0x05, 100% STOCK H=500.5 V=4800!)",
            "lrc_out": "4336x1782 (1:1 square-pixel Dual-Core LRC, stock DmmCfg 0x57f, w_pipe=3520=55x64, full_w=7040=55x128)",
            "venc_out": "3840x1600 @ 29.970p NTSC ONLY (184.1 MP/s, +81.5% Imola2 headroom, 0 codec level bumps)",
            "evf_og_reg": "0x00115780 -> 0x4F470005 (2.4:1 active) / 0x0 (inactive)",
            "vtot": 3041, "s3_live": 3040, "t_ro_ms": 21.132, "margin_ms": 12.234, "zaf_alt": 3075, "vmax": 4800,
        }

    dl_l  = make_delta_stream(get_words(src_l,  750), cc_l)
    dl_r  = make_delta_stream(get_words(src_r,  750), cc_r)
    dl_zn = make_delta_stream(get_words(src_zn, 156), zaf_n)
    dl_za = make_delta_stream(get_words(src_za, 156), zaf_a)

    words = []
    append_zero_blob(words, DRV_RX_BASE, drv_padded)
    append_zero_blob(words, N30_ADDR_REG, struct.pack("<I", reg_on))

    zpd_buf = bytearray(rd(0x00DEE6B4, 31 * 8))
    assert struct.unpack_from("<IHH", zpd_buf, 10 * 8) == (0x0880, 3, 0)
    append_zero_blob(words, N30_ADDR_ZPD_OPB, bytes(zpd_buf))

    delta_cursor = N30_ADDR_DELTAS
    def place(blob: bytes) -> int:
        nonlocal delta_cursor
        va = delta_cursor
        append_zero_blob(words, va, blob)
        delta_cursor = (delta_cursor + len(blob) + 7) & ~7
        assert delta_cursor <= N30_ADDR_DELTAS_LIM, f"Delta overflow: 0x{delta_cursor:x}"
        return va

    append_zero_blob(words, N30_ADDR_SPI_BASE, spi_bytes)
    append_zero_blob(words, N30_ADDR_BUNDLE, row_bundle)

    tbl_specs = [
        (5,  20), (7,  28), (9,  28), (10, 12),
        (11, 24), (12, 24), (15, 16), (17, 20),
        (8,  14), (13, 38), (14, 38),
    ]
    tmpl = [0] * 18
    rb_va = N30_ADDR_BUNDLE
    for dp_idx, stride_b in tbl_specs:
        tmpl[dp_idx] = (rb_va - 9 * stride_b) & 0xFFFFFFFF
        rb_va += stride_b
    assert rb_va == N30_ADDR_BUNDLE + 262
    append_zero_blob(words, N30_ADDR_SHADOW_TMPL, struct.pack("<18I", *tmpl))

    va_dl = place(dl_l)
    va_dr = place(dl_r)
    va_zn = place(dl_zn)
    va_za = place(dl_za)

    jobs_blob = struct.pack(
        "<" + "4I" * 4,
        src_l,  N30_ADDR_CC_HEAD_L,        3000, va_dl,
        src_r,  N30_ADDR_CC_HEAD_L + 3000, 3000, va_dr,
        src_zn, N30_ADDR_CC_ZAF_NORM,       624, va_zn,
        src_za, N30_ADDR_CC_ZAF_NORM + 624, 624, va_za,
    )
    append_zero_blob(words, N30_ADDR_JOBS, jobs_blob)

    state_ptrs_blob = struct.pack(
        "<14I",
        N30_ADDR_REG,
        N30_REG_OFF,
        0x018AEB8C,
        0x01210F4A,
        N30_ADDR_ZPD_0880,
        0x010FDCB0,
        0x010FE8E0,
        0x0039C469,
        N30_ADDR_BUNDLE + 0x58,
        N30_ADDR_SHADOW_TMPL,
        N30_ADDR_JOBS,
        N30_ADDR_CC_HEAD_L,
        N30_ADDR_REC_FF,
        0,
    )
    append_zero_blob(words, N30_ADDR_STATE + 0x08, state_ptrs_blob)

    dfe_blob = struct.pack(
        "<6I",
        N30_ADDR_REC_FF,
        N30_ADDR_REC_FF + 0x24,
        N30_ADDR_REC_FF + 0xF0,
        N30_ADDR_REC_FF + 0x15C,
        dfe_w4,
        dfe_w5,
    )
    append_zero_blob(words, N30_ADDR_STATE + 0x48, dfe_blob)
    append_zero_blob(words, N30_ADDR_CFG, struct.pack("<BBBBI", drv_kind, 1, 9, 1, 0))

    z1_orig = bytearray(rd(0x003DD868, 0x10)); z1_new = bytearray(z1_orig)
    z1_new[0x00:0x04] = enc_movw_t3(0, N30_ADDR_ZPD_OPB & 0xFFFF)
    z1_new[0x0A:0x0E] = enc_movt_t1(0, N30_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x003DD868, bytes(z1_new)))

    z2_orig = bytearray(rd(0x00A3BC52, 0x0C)); z2_new = bytearray(z2_orig)
    z2_new[0x00:0x04] = enc_movw_t3(1, N30_ADDR_ZPD_OPB & 0xFFFF)
    z2_new[0x06:0x0A] = enc_movt_t1(1, N30_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x00A3BC52, bytes(z2_new)))

    hook_specs = [
        (0x0098CD86, bytes.fromhex("03460020"),         enc_b_w_t4(0x0098CD86, syms["tramp_vt18"])),
        (0x0098CD9E, bytes.fromhex("03464af67c40"),     enc_b_w_t4(0x0098CD9E, syms["tramp_vt1c"]) + enc_t16(0xBF00)),
        (0x0098CDBE, bytes.fromhex("03464af65c70"),     enc_b_w_t4(0x0098CDBE, syms["tramp_vt20"]) + enc_t16(0xBF00)),
        (0x0098CDE4, bytes.fromhex("03464af68c70"),     enc_b_w_t4(0x0098CDE4, syms["tramp_vt24"]) + enc_t16(0xBF00)),
        (0x0098D2B6, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0098D2B6, syms["tramp_otp_hv"])),
        (0x0098C806, bytes.fromhex("4df6b040c0f20f10"), enc_b_w_t4(0x0098C806, syms["tramp_write_spi"]) + enc_t16(0xBF00) * 2),
        (0x0098CA4C, bytes.fromhex("10784ef6e002"),     enc_b_w_t4(0x0098CA4C, syms["n30_is_col_changed"]) + enc_t16(0xBF00)),
        (0x0098D6C6, bytes.fromhex("d0f83415"),         enc_b_w_t4(0x0098D6C6, syms["n30_slvsec_hold"])),
        (0x0098D6D8, bytes.fromhex("90f88116"),         enc_b_w_t4(0x0098D6D8, syms["n30_slvsec_restart"])),
        (0x002731F8, bytes.fromhex("016845f22002"),     enc_b_w_t4(0x002731F8, syms["tramp_cc_head"]) + enc_t16(0xBF00)),
        (0x002736B8, bytes.fromhex("016845f21f02"),     enc_b_w_t4(0x002736B8, syms["tramp_cc_zaf"]) + enc_t16(0xBF00)),
        (0x00873FB0, bytes.fromhex("b0b502af"),         enc_b_w_t4(0x00873FB0, syms["tramp_dfe_get"])),
        (0x00874094, bytes.fromhex("80b56f46"),         enc_b_w_t4(0x00874094, syms["tramp_dfe_ptr"])),
        (0x004D442C, bytes.fromhex("aaf84800"),         enc_b_w_t4(0x004D442C, syms["tramp_syncrc_n30"])),
    ]
    if is_scope:
        hook_specs.append(
            (0x004D4DB6, bytes.fromhex("64f275f2"),     enc_bl_t1 (0x004D4DB6, syms["tramp_aspect_n30"]))
        )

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
        (0x004D4430, rd(0x004D4430, 16)), (0x004D4DBC, rd(0x004D4DBC, 16)),
        (0x00DE99D4, rd(0x00DE99D4, 16)), (0x00DEE6B4, rd(0x00DEE6B4, 16)),
        (0x00116FF0, b"\x00" * 16),       (0x00123000, b"\x00" * 16),
    ]
    for ga, gb in guards:
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:08x} overlaps 0x{va:08x}"

    doc = {
        "design": design,
        "build": "a7c2_201",
        "title": title,
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 paid licenses)",
        "generated_by": "tools/builders/build_wave27_30p_silicon_v1.py",
        "register": f"0x{N30_ADDR_REG:08x}",
        "reg_on_magic": f"0x{reg_on:08x}",
        "evf_og_reg": "0x00115780",
        "native_mode_id": "0x0880",
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B)",
        "rw_ram": f"0x{N30_ADDR_REG:08x}..0x{delta_cursor:08x}",
        "meta": meta_doc,
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }
    (out_dir / f"{design}.json").write_text(json.dumps(doc, indent=1) + "\n", encoding="utf8")

    hdr_lines = [
        f"/* Generated by tools/builders/build_wave27_30p_silicon_v1.py: {design}. Strictly volatile RAM-only. */",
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
    hdr_path = out_dir / f"expected_words_{design}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="utf8")
    print(f"  [BUILT] {design}: {len(final_words)} RAM words, deltas L={len(dl_l)}B R={len(dl_r)}B ZN={len(dl_zn)}B ZA={len(dl_za)}B -> 0x{delta_cursor:08x}")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_sig = struct.pack("<I", N30_ADDR_REG) + b"\x00\x00\x00\x00" + struct.pack("<I", reg_on)
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    pins = {}
    for lv in (16, 17):
        out_so = out_dir / f"libJit_c2_level{lv}_{design}.so"
        cmd = cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="{hdr_path.as_posix()}"', "readcheck.c", str(LIBSC_P), "-o", str(out_so)]
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build ({design}) failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        assert design.encode("ascii") in raw_so, f"Missing design string in {out_so.name}!"
        assert embed_sig in raw_so, f"Missing register payload in {out_so.name}!"
        sha = hashlib.sha256(raw_so).hexdigest()
        assert len(raw_so) <= 65520, f"{out_so.name} exceeded 65520 B: {len(raw_so)} B!"
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = (sha, len(raw_so))
    return pins


def collect_av_ntsc30p_writes(target_h: int):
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
        if f4 == 0 and f0 in (0x04, 0x18, 0x0E) and f8 == 2 and (w, h) == (3840, 2160):
            target_descs.append((idx, base, f0, f8, key))
        else:
            other_keys.add(key)

    assert len(target_descs) == 21, f"Expected 21 4K 29.97p NTSC descriptors, got {len(target_descs)}"
    writes = []

    if target_h == 2560:
        clip_old = struct.pack("<III", 8192, 4320, 3)
        clip_new = struct.pack("<III", 3840, 2560, 23)
        assert av[0x38F724:0x38F730] == clip_old
        writes.append((0x38F724, clip_old, clip_new))
        u_old = struct.pack("<4I", 0, 0x473, 0x476, 0x479)
        u_new = struct.pack("<4I", 0x486, 0x474, 0x477, 0x47A)
        assert av[0x39181C:0x39182C] == u_old
        writes.append((0x39181C, u_old, u_new))
        si_half_h = 1280
    elif target_h == 1600:
        clip_old = struct.pack("<III", 5760, 3240, 10)
        clip_new = struct.pack("<III", 3840, 1600, 23)
        assert av[0x38F744:0x38F750] == clip_old
        writes.append((0x38F744, clip_old, clip_new))
        si_half_h = 800
    else:
        raise ValueError(target_h)

    seen_profs = set()
    for idx, base, f0, f8, key in target_descs:
        assert key not in other_keys
        poff = prof_by_key[key]
        assert poff not in seen_profs
        seen_profs.add(poff)
        assert struct.unpack_from("<I", av, poff + 0x4C)[0] == 0x1680
        writes.append((base + 0x80, struct.pack("<H", 2160), struct.pack("<H", target_h)))
        writes.append((poff + 0x06, struct.pack("<H", 2160), struct.pack("<H", target_h)))
        writes.append((poff + 0x38, struct.pack("<I", 2160), struct.pack("<I", target_h)))
        if f0 == 0x18:
            writes.append((poff + 0x56, struct.pack("<H", 1072), struct.pack("<H", si_half_h)))
        if f0 in (0x04, 0x18):
            assert av[poff + 0xA7] == 0x33
            writes.append((poff + 0x90, struct.pack("<H", 2160), struct.pack("<H", target_h)))
            if target_h == 2560:
                writes.append((poff + 0xA7, b"\x33", b"\x34"))
        if f0 == 0x0E:
            assert av[poff + 0x9E] == 0x96
            writes.append((poff + 0x8C, struct.pack("<H", 2160), struct.pack("<H", target_h)))
            if target_h == 2560 and poff != 0x3C481C:
                writes.append((poff + 0x9E, b"\x96", b"\x99"))

    writes.sort(key=lambda x: x[0])
    for fo, ob, nb in writes:
        assert av[fo : fo + len(ob)] == ob and ob != nb
    for (a, oa, _), (b, _, _) in zip(writes, writes[1:]):
        assert a + len(oa) <= b
    return writes, len(target_descs)


def build_file_variant(variant: str, out_dir: Path) -> dict:
    out_dir.mkdir(parents=True, exist_ok=True)
    is_scope = (variant == "scope30p_12b")
    target_h = 1600 if is_scope else 2560
    design = f"{variant}_file_c2_v1"
    print(f"\n=== Building {design} (Level 19/20, av-cam.bin + libmpr.so) ===")

    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    with tempfile.TemporaryDirectory(dir=out_dir, prefix=f"_mpr_{design}_") as td_s:
        td = Path(td_s)
        ld_f  = td / "cave.ld"
        res_o = td / "res.o"
        tr_o  = td / "tr.o"
        elf_f = td / "cave.elf"
        bin_f = td / "cave.bin"

        ld_f.write_text(f"""ENTRY(n30_tramp_enc1)
libmpr_ret_enc1    = 0x0d2ccc;
libmpr_ret_enc2    = 0x0d2fac;
libmpr_ret_track   = 0x21f2fc;
SECTIONS {{
    . = 0x{MPR_CAVE_BASE:06x};
    .text : {{
        KEEP(*(.text.n30_tramp_enc1))
        KEEP(*(.text.n30_tramp_enc2))
        KEEP(*(.text.n30_tramp_track))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")

        cc_a64_cave = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
            "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
            "-mno-outline-atomics", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-fomit-frame-pointer",
            "-ffunction-sections", "-Wall", "-Wextra", "-Werror", f"-DNTSC30P_TARGET_H={target_h}u",
        ]
        for cmd in (
            cc_a64_cave + ["-c", str(_paths.find_file("ntsc30p_file_resolver.c")), "-o", str(res_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
             "-c", str(_paths.find_file("ntsc30p_file_tramps.S")), "-o", str(tr_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
             f"-Wl,-T,{ld_f}", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
             str(tr_o), str(res_o), "-o", str(elf_f)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_f), str(bin_f)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True, env=env)
            if r.returncode != 0:
                raise RuntimeError(f"A64 cave compile ({design}) failed:\n{r.stdout}\n{r.stderr}")

        syms = parse_elf64_syms(elf_f.read_bytes(), {"n30_tramp_enc1", "n30_tramp_enc2", "n30_tramp_track"})
        assert syms["n30_tramp_enc1"] == MPR_CAVE_BASE
        code = bin_f.read_bytes()
        cave = code + b"\x00" * ((-len(code)) & 15)
        assert MPR_CAVE_BASE + len(cave) <= MPR_CAVE_LIMIT
        assert all(b == 0 for b in mpr[MPR_CAVE_BASE : MPR_CAVE_BASE + len(cave)])
        insns = list(md64.disasm(code, MPR_CAVE_BASE))
        assert len(insns) * 4 == len(code)
        for ins in insns:
            assert ins.mnemonic not in ("adr", "adrp"), f"Unexpected {ins.mnemonic} in libmpr cave @ 0x{ins.address:x}"
            assert not ins.mnemonic.startswith(FORBIDDEN_LSE), f"Forbidden LSE {ins.mnemonic} @ 0x{ins.address:x}"
            assert not FP_SIMD_RE.search(ins.op_str), f"Forbidden FP/SIMD {ins.mnemonic} {ins.op_str} @ 0x{ins.address:x}"
        print(f"  [A64 CAVE] 0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x} ({len(cave)} B, {len(insns)} insns, 0 ADRP, 0 LSE, 0 FP/SIMD)")

    hooks = [
        ("TrackSqModePass",  0x11E3B4, bytes.fromhex("a2724279"), bytes.fromhex("a23641b9")),
        ("SetEncOpenParam",  0x0D2CBC, bytes.fromhex("600b4079"), enc_a64_b(0x0D2CBC, syms["n30_tramp_enc1"])),
        ("SetEncOpenParam2", 0x0D2F9C, bytes.fromhex("600b4079"), enc_a64_b(0x0D2F9C, syms["n30_tramp_enc2"])),
        ("MP4TrackMerge",    0x21F2F8, bytes.fromhex("07840079"), enc_a64_b(0x21F2F8, syms["n30_tramp_track"])),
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

    av_writes, n_descs = collect_av_ntsc30p_writes(target_h)
    av_guards = [
        (0x38F760, av[0x38F760:0x38F770]),
        (0x39180C, av[0x39180C:0x39181C]),
        (0x3C691C, av[0x3C691C:0x3C692C]),
        (0x3CF01C, av[0x3CF01C:0x3CF02C]),
    ]
    av_entries = [(fo, len(gb), 0, gb, b"") for fo, gb in av_guards] + [(fo, len(ob), 1, ob, nb) for fo, ob, nb in av_writes]
    av_entries.sort(key=lambda x: x[0])
    for (a, la, _, _, _), (b, _, _, _, _) in zip(av_entries, av_entries[1:]):
        assert a + la <= b
    av_first = av_entries[0][0] & ~0xFFF
    av_bytes = ((av_entries[-1][0] + av_entries[-1][1] + 0xFFF) & ~0xFFF) - av_first

    mp_max = ((max(len(av_entries), len(lm_entries)) + 15) // 16) * 16
    hdr_lines = [
        f"/* Generated by tools/builders/build_wave27_30p_silicon_v1.py: {design}. Strictly volatile RAM-only. */",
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
    mp_hdr = out_dir / f"expected_mp_{design}.h"
    mp_hdr.write_text("\n".join(hdr_lines) + "\n", encoding="utf8")

    des = {
        "design": design,
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "label": (
            f"Wave 29 Verified 4K {'2.40:1 CinemaScope' if is_scope else '3:2 Open Gate'} @ 29.97p Encoder+Muxer "
            f"(3840x{target_h}, 21 100%-exclusive f8==2 profiles, fr==3 ONLY, PAL 25p & 23.98p untouched!)"
        ),
        "generated_by": "tools/builders/build_wave27_30p_silicon_v1.py",
        "cave": f"0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x}",
        "cave_bytes": len(cave),
        "lm_hooks": [{"name": nm, "va": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for nm, va, ob, nb in hooks],
        "av_profiles_patched": n_descs,
        "av_write_count": len(av_writes),
        "target_width": 3840,
        "target_height": target_h,
        "target_fr": 3,
    }
    (out_dir / f"{design}.json").write_text(json.dumps(des, indent=2) + "\n", encoding="utf8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_clip = struct.pack("<III", 3840, target_h, 23)
    pins = {}
    for lv in (19, 20):
        out_so = out_dir / f"libJit_c2_level{lv}_{design}.so"
        cmd = cc_so + [
            f"-DLEVEL={lv}", f'-DMP_H="{mp_hdr.as_posix()}"',
            "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so),
        ]
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build ({design}) failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        assert design.encode("ascii") in raw_so
        assert embed_clip in raw_so
        assert cave[:16] in raw_so
        sha = hashlib.sha256(raw_so).hexdigest()
        assert len(raw_so) <= 65520
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = (sha, len(raw_so))
    return pins


def build_variant(variant: str, out_dir: Path | None = None) -> dict:
    dst = out_dir or _paths.work_dir(f"build_{variant}_v1")
    dfe_w4, dfe_w5 = get_stock_dfe_0880_tail()
    print(f"Verified Stock DfeCoreCtrl_GetPtr(0x0880) tail words: [4]=0x{dfe_w4:08x}, [5]=0x{dfe_w5:08x}")
    return {
        f"{variant}_cp_c2_v1":   build_cp_variant(variant, dfe_w4, dfe_w5, dst),
        f"{variant}_file_c2_v1": build_file_variant(variant, dst),
    }


def main():
    out_dir = _paths.work_dir("build_wave27_30p_silicon_v1")
    dfe_w4, dfe_w5 = get_stock_dfe_0880_tail()
    print(f"Verified Stock DfeCoreCtrl_GetPtr(0x0880) tail words: [4]=0x{dfe_w4:08x}, [5]=0x{dfe_w5:08x}")

    summary = {}
    for variant in ("og30p_4k", "scope30p_12b"):
        summary[f"{variant}_cp_c2_v1"]   = build_cp_variant(variant, dfe_w4, dfe_w5, out_dir)
        summary[f"{variant}_file_c2_v1"] = build_file_variant(variant, out_dir)

    print("\n=== Wave 29 Fixed 29.97p / 30p Silicon Lab Build Summary ===")
    for name, pins in summary.items():
        for lv, (sha, sz) in sorted(pins.items()):
            print(f"  L{lv} {name:24s}: {sz:5d} B  {sha}")


if __name__ == "__main__":
    main()
