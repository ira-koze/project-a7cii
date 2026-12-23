#!/usr/bin/env python3
"""
build_og6k30p_scope_v1.py — Clean-Room Builder for Wave 31 Track 1 (SILICON WORLD FIRST):
True 12-Bit Unbinned 6K (5760x2400) 2.40:1 CinemaScope @ 29.97p (30p)
Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)

Builds BOTH paired volatile RAM-only modules strictly under --out-dir:
  1. og6k30p_scope_cp_c2_v1   (Level 16/17, cpapp-b.bin)
     - 100% Full-Width 12-bit unbinned 7008x2880 (MODE_SEL=0x02, 30-blk V-ROI r0005=0x05,
       100% STOCK H=500.5 V=4800, T_ro=21.132/33.367 ms = +12.234 ms margin, ZAF_ALT=3075 << 4800).
     - True 5760x2400 Dual-Core Stage-1 LRC (0% upscaling, 64-px RDC EncType=6 w_pipe=3520,
       exact Sony 0x007a4a6e LRC scale/phase 0x1377/0x1333, 8-px aligned CamNrv=1448).
     - Dynamic 4-scaler-unit promotion via 0x0098b072 (inside cp_wake_heal_lab WH_LAB_HOOKS[48]!)
       updating fp=3->4 ONLY for active NTSC 0x0880 (0x01a533b4 stays stock 0 FOREVER ->
       mathematically impossible to hit FW: FATAL! Mode/GetInfo.cpp:1184!).
     - Dynamic DMM Row 241 (0x446->0x43f key 0x5f2 30.82 MB) & Stream-0 4K YC pool (0x43f <-> 0x2d9)
       + evffill_c2_v1 dynamic 2.40:1 LiveView framing (0x00115780 = 0x4F470005) + Aspect (16,9)->(12,5).
     - Strictly NTSC 0x0880 ONLY (orig_dp[0x0c] == 0); PAL 25p, 23.98p, 50/60p, HD, S&Q/TL & Stills 100% stock!
     - 100% compatible with Wave 30 cp_wake_heal_lab_c2_v1 (ZERO hooks outside WH_LAB_HOOKS[48] & WH_LAB_SCAN_REGIONS[5]).

  2. og6k30p_scope_file_c2_v1 (Level 19/20, av-cam.bin + libmpr.so)
     - 5760x2400 @ 29.970p (414.30 MP/s, +58.3% Imola2 2-Core headroom) across all 21 exclusive f8==2 profiles
       (9 XAVC HS 4K + 8 XAVC S 4K + 4 XAVC S-I 4K), 2-Core, M=1 I/P, A0-unit {0x477,0x486,0x474,0x47a},
       A3-clip 0x38F724 -> (5760,2400,23), Sony-native 300 Mbps L6.1 (0xB7) on top-tier non-colliding HS 30p profiles,
       HEVC L6.0 (0xB4) / AVC L6.0 (0x3C) on peers, 0-byte collision with bitrate_4k_pro_c2_v1 & all playback peers!
     - 7 libmpr.so hooks (0x11E3B4, 0x0D2CBC, 0x0D2F9C, 0x21F2F8, 0x11E420, 0x220868=5760, 0x22247C=5760),
       cave strictly inside 0x2E4700..0x2E4AB0 (0 ADRP, 0 LSE, 0 FP/SIMD, 0 B .data/.bss/.rodata).

Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 appFw.so, 0 paid Sony commercial licenses, <= 65,520 B, DT_SONAME=libJit.so).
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
    for p in _THIS.parents:
        for rel in (Path("tools/builders/_paths.py"), Path("sony-a7cii-feature-research/tools/builders/_paths.py")):
            if (p / rel).is_file():
                return (p / rel).parent
    raise FileNotFoundError("Cannot locate sony-a7cii-feature-research/tools/builders/_paths.py")


_REPO_BUILDERS = _locate_repo_builders()
if str(_REPO_BUILDERS) not in sys.path:
    sys.path.insert(0, str(_REPO_BUILDERS))

import _paths  # noqa: E402
_paths.ensure_sys_paths()

import cp_oracle as co  # noqa: E402
import verify_wave23_envelope as w23  # noqa: E402

PY      = _paths.PY
CPAPP   = _paths.CPAPP
AVCAM   = _paths.AVCAM
LIBMPR  = _paths.LIBMPR
LIBSC_P = _paths.LIBSENCORE
KIT_HLP = _paths.HELPER_DIR

_LOCAL_TOOLS = _THIS.parent.parent
_LOCAL_SRC   = _LOCAL_TOOLS / "src"

BASE                  = 0x00108000
DRV_RX_BASE           = 0x00C2F400
DRV_RX_LIMIT          = 0x00C2FD80  # 2,432 B; strictly < af_spot_custom_cp @ 0x00c2fd98 & evffill @ 0x00c2fe30!

K6_ADDR_REG           = 0x00117000
K6_REG_ON             = 0x364B3330  # '6K30'
K6_REG_OFF            = 0x46460000
K6_ADDR_CFG           = 0x00117040
K6_ADDR_STATE         = 0x00117140
K6_ADDR_SPI_BASE      = 0x00117200  # STATE + 0xc0
K6_ADDR_JOBS          = 0x00117300
# 0x00117380..0x001173BF strictly RESERVED/ZERO for Wake-Heal receipt!
K6_ADDR_ZPD_OPB       = 0x00117400
K6_ADDR_ZPD_0880      = 0x00117454
K6_ADDR_BUNDLE        = 0x00117500
K6_ADDR_SHADOW_TMPL   = 0x00117608  # BUNDLE + 264
# Runtime-unpacked scratch strictly inside 0x00118000..0x0011CEFF (skipped by Wake-Heal scanner!)
K6_ADDR_REC_FF        = 0x00118000
K6_ADDR_CC_HEAD_L     = 0x00118400
K6_ADDR_CC_ZAF_NORM   = 0x0011A400
# Static delta streams strictly inside 0x0011CF00..0x00122FFF (WH_LAB_SCAN_REGIONS[4]!)
K6_ADDR_DELTAS        = 0x0011CF00
K6_ADDR_DELTAS_LIM    = 0x00123000

MPR_CAVE_BASE         = 0x2E4700
MPR_CAVE_LIMIT        = 0x2E4AB0    # 944 B; strictly < play57proxy_c2_v2 @ 0x2e4ac0!

# 0-byte collision sets for bitrate_4k_pro_c2_v1 on f8 == 2 profiles
BITRATE_4K_PRO_SKIP_HEVC_LV = {0x3C481C}
HEVC_300M_UPGRADE_PROFS     = {0x3C2D1C, 0x3C2E1C, 0x3CCF1C}  # 100M 4:2:0 8b, 100M 4:2:0 10b, 75M 4:2:2 10b

# Wave 30 cp_wake_heal_lab_c2_v1 static scan regions (must contain 100% of zero-stock writes!)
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


def rd(va: int, n: int) -> bytes:
    return cp[va - BASE : va - BASE + n]


def get_words(va: int, n: int) -> list[int]:
    return list(struct.unpack_from(f"<{n}I", cp, va - BASE))


def get_row(tva: int, stride: int, idx: int) -> bytearray:
    return bytearray(rd(tva + idx * stride, stride))


def pk(hi: int, lo: int) -> int:
    return ((hi & 0xFFFF) << 16) | (lo & 0xFFFF)


def upk(v: int) -> tuple[int, int]:
    return (v >> 16) & 0xFFFF, v & 0xFFFF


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
    b = (
        bytes(crop) + bytes(meta) + bytes(tbl_b) + bytes(stride) +
        bytes(ntsc_hv) + bytes(pal_hv) + bytes(zaf_out) + bytes(ro) +
        bytes(zalign) + bytes(win0) + bytes(win1) + b"\x00\x00"
    )
    assert len(b) == 0x108 == 264
    return b


def make_delta_stream(src_words: list[int], dst_words: list[int]) -> bytes:
    assert len(src_words) == len(dst_words)
    diffs = [(i, w) for i, (s, w) in enumerate(zip(src_words, dst_words)) if s != w]
    out = bytearray(struct.pack("<I", len(diffs)))
    for idx, val in diffs:
        out += struct.pack("<II", idx, val)
    return bytes(out)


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


def diff_span(va0: int, new_bytes: bytes) -> list[tuple[int, bytes, bytes]]:
    a0 = va0 & ~3
    a1 = (va0 + len(new_bytes) + 3) & ~3
    orig = bytearray(rd(a0, a1 - a0))
    mod  = bytearray(orig)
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
            assert not (0x00117380 <= va < 0x001173C0), f"Forbidden write into Wake-Heal receipt @ 0x{va:08x}!"
            assert any(lo <= va < hi for lo, hi in WH_LAB_SCAN_REGIONS), (
                f"Static zero-stock write @ 0x{va:08x} outside cp_wake_heal_lab WH_LAB_SCAN_REGIONS[5]!"
            )
            assert rd(va, 4) == b"\x00\x00\x00\x00", f"Expected zero RAM @ 0x{va:08x}!"
            words.append((va, b"\x00\x00\x00\x00", nw))


def load_og57n_and_ogsq_refs() -> tuple[list[int], list[int], list[int], list[int]]:
    def grab(fname: str, sym: str) -> list[int]:
        txt = (KIT_HLP / fname).read_text(encoding="utf-8")
        m = re.search(rf"{sym}\[\d+\]\s*=\s*\{{(.*?)\}};", txt, re.S)
        assert m, f"Missing {sym} in {fname}"
        return list(struct.unpack("<750I", bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", m.group(1)))))

    return (
        grab("expected_sites_og57n_c2_v1.h", "site0_new"),
        grab("expected_sites_og57n_c2_v1.h", "site1_new"),
        grab("expected_sites_ogsq_c2_v1.h", "site0_new"),
        grab("expected_sites_ogsq_c2_v1.h", "site1_new"),
    )


def synth_5760_dual_head(
    n57_l: list[int], n57_r: list[int], sq_l: list[int], sq_r: list[int],
    is_right: bool, new_h: int, new_zaf_h: int, new_crop_y: int, new_lrc_h: int, new_r000e: int,
) -> tuple[list[int], int]:
    """Synthesize a True 5760-wide Dual-Core 7008px CamCore Head from stock 0x0880 + silicon-proven og57n geometry."""
    src_va = 0x00D587D0 if is_right else 0x00D57C18
    w, vtot = w23.synth_mode_b_dual_head(cp, src_va, is_right, new_h, new_zaf_h, new_crop_y, 2438, new_r000e)
    sq_ref  = sq_r  if is_right else sq_l
    n57_ref = n57_r if is_right else n57_l

    dh_from_4672  = new_h - 4672
    dlh_from_3840 = new_lrc_h - 3840
    dqh_from_3840 = (new_lrc_h // 4) - (3840 // 4)

    hi_dh_offs  = {0x12C, 0x134, 0x13C, 0x148, 0x150, 0x158, 0x160, 0x168, 0x170}
    lo_dh_offs  = {0x64C, 0x6C8, 0x6D0, 0x6D8, 0x6DC, 0x6E0, 0x6E4, 0x724, 0x72C, 0x734, 0x738, 0x73C, 0x77C, 0x9FC, 0xA9C, 0xB3C}
    hi_dlh_offs = {0x178, 0x180, 0x188, 0x194, 0x19C, 0x1A4, 0x818, 0x838, 0x8CC, 0x8EC, 0x930}
    lo_dlh_offs = {
        0x780, 0x790, 0x798, 0x7A0, 0x7A8, 0x7B8, 0x7CC, 0x7D4, 0x7D8, 0x7DC, 0x7F0,
        0x844, 0x84C, 0x854, 0x85C, 0x86C, 0x880, 0x888, 0x88C, 0x890, 0x8A4,
    }
    hi_dqh_offs = {0x1AC, 0x1B4, 0x1BC, 0x1C4, 0x1CC, 0x1D4, 0x918, 0x92C}
    lo_dqh_offs = {0x8F8, 0x900, 0x908, 0x90C, 0x910}

    for i in range(750):
        off = i * 4
        if n57_ref[i] != sq_ref[i]:
            hi, lo = upk(n57_ref[i])
            if off in hi_dh_offs:  hi += dh_from_4672
            if off in lo_dh_offs:  lo += dh_from_4672
            if off in hi_dlh_offs: hi += dlh_from_3840
            if off in lo_dlh_offs: lo += dlh_from_3840
            if off in hi_dqh_offs: hi += dqh_from_3840
            if off in lo_dqh_offs: lo += dqh_from_3840
            w[i] = pk(hi, lo)

    h_scale, v_scale, l788, v78c, r788 = w23.sony_lrc_exact(
        act_w=7008, act_h=new_h, lrc_w=5760, lrc_h=new_lrc_h,
        x_in_start=12, y_in_start=8, x_out_start=10, y_out_start=6,
        r174=0x0B34, r15c=0x0D9C, is_dual=True,
    )
    w[0x784 // 4] = pk(h_scale, v_scale)
    w[0x788 // 4] = r788 if is_right else l788
    w[0x78C // 4] = v78c
    return w, vtot


def get_stock_dfe_0880_tail() -> tuple[int, int]:
    base_ram, _ = co.build_base_cp_ram()
    sim = co.ARMv7ROracleSim(base_ram)
    mode_va = 0x02610900
    sim.write_u32(mode_va, 0x0880)
    ptr = sim.call(0x00874094, r0=0, r1=0, r2=mode_va)
    assert ptr >= BASE, f"Stock DfeCoreCtrl_GetPtr(0x0880) returned invalid ptr 0x{ptr:x}"
    return sim.read_u32(ptr + 16), sim.read_u32(ptr + 20)


def compile_thumb_driver(work_parent: Path) -> tuple[bytes, dict[str, int]]:
    tramp_syms = {
        "tramp_vt18", "tramp_vt1c", "tramp_vt20", "tramp_vt24",
        "tramp_otp_hv", "tramp_write_spi", "k6_is_col_changed",
        "k6_slvsec_hold", "k6_slvsec_restart",
        "tramp_cc_head", "tramp_cc_zaf", "tramp_dfe_get", "tramp_dfe_ptr",
        "tramp_mode_commit", "tramp_syncrc_k6", "tramp_aspect_k6",
    }
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    with tempfile.TemporaryDirectory(dir=work_parent, prefix="_k6_drv_") as td_s:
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
sym_mode_commit_cont  = 0x0098b079;
sym_syncrc_cont       = 0x004d4431;
sym_aspect_call       = 0x00b392a5;
SECTIONS {{
    . = 0x{DRV_RX_BASE:08x};
    .text : {{
        KEEP(*(.text.tramps))
        KEEP(*(.text.tramps_hi))
        KEEP(*(.text.k6_is_col_changed))
        KEEP(*(.text.k6_slvsec_hold))
        KEEP(*(.text.k6_slvsec_restart))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf-8")

        cc_thumb = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
            "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-ffunction-sections",
            "-Wall", "-Wextra", "-Werror", f"-I{_LOCAL_SRC}",
        ]
        for cmd in (
            cc_thumb + ["-c", str(_LOCAL_SRC / "og6k30p_scope_cp_drv.c"), "-o", str(drv_c_o)],
            cc_thumb + ["-c", str(_LOCAL_SRC / "og6k30p_scope_cp_tramps.S"), "-o", str(drv_s_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5", "-nostdlib",
             f"-Wl,-T,{ld_drv}", "-Wl,--gc-sections", "-Wl,--build-id=none", str(drv_s_o), str(drv_c_o), "-o", str(drv_elf)],
            [str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(drv_elf), str(drv_bin)],
        ):
            r = subprocess.run(cmd, capture_output=True, text=True, env=env)
            if r.returncode != 0:
                raise RuntimeError(f"Thumb compile failed:\n{r.stdout}\n{r.stderr}")

        syms = parse_elf32_syms(drv_elf.read_bytes(), tramp_syms)
        missing = sorted(tramp_syms - set(syms.keys()))
        assert not missing, f"Missing Thumb symbols: {missing}"
        drv_code = drv_bin.read_bytes()
        drv_padded = drv_code + b"\x00" * ((-len(drv_code)) & 3)
        assert DRV_RX_BASE + len(drv_padded) <= DRV_RX_LIMIT, (
            f"Driver RX cave overflow: {len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B"
        )
        assert all(b == 0 for b in cp[DRV_RX_BASE - BASE : DRV_RX_BASE - BASE + len(drv_padded)])

        insns = list(mdt.disasm(drv_code, DRV_RX_BASE))
        assert sum(i.size for i in insns) == len(drv_code), "Capstone Thumb decode gap!"
        bad_64 = [f"0x{i.address:08x}: {i.mnemonic} {i.op_str}" for i in insns if i.mnemonic.startswith(("ldrd", "strd")) and "[sp" not in i.op_str]
        assert not bad_64, f"Unsafe non-stack ldrd/strd: {bad_64}"
        bad_fp = [f"0x{i.address:08x}: {i.mnemonic} {i.op_str}" for i in insns if i.mnemonic.startswith("v")]
        assert not bad_fp, f"Forbidden FP/VFP insn: {bad_fp}"
        return drv_padded, syms


def load_wh_lab_hooks() -> list[tuple[int, int, bytes]] | None:
    """Locate Wave 30 cp_wake_heal_lab_pool.h (strict read-only) to prove 100% span coverage when present."""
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


def build_cp_module(out_dir: Path, dfe_w4: int, dfe_w5: int) -> dict:
    design = "og6k30p_scope_cp_c2_v1"
    hlp_dir = out_dir / "helper"
    c2_dir  = out_dir / "helper_c2"
    des_dir = out_dir / "designs"
    for d in (hlp_dir, c2_dir, des_dir):
        d.mkdir(parents=True, exist_ok=True)

    print(f"\n=== Building {design} (Level 16/17, cpapp-b.bin) ===")
    drv_padded, syms = compile_thumb_driver(out_dir)
    print(f"  [THUMB DRV] 0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} "
          f"({len(drv_padded)} B / {DRV_RX_LIMIT - DRV_RX_BASE} B, free {DRV_RX_LIMIT - DRV_RX_BASE - len(drv_padded)} B)")

    new_h, new_zaf_h, r000e, r0010, r0019 = 2880, 59, 19, 30, 40
    crop_y, r0006_07, new_lrc_h = 894, 19 * 48 + 95, 2400

    spi = w23.get_spi_col(cp, 5)  # 12-bit unbinned MODE_SEL=0x02 base
    r0008_09 = (new_h + 16 + 2 + 2) // 2  # 1450
    spi[2]  = 0x05
    spi[3]  = r0006_07 & 0xFF
    spi[4]  = (r0006_07 >> 8) & 0xFF
    spi[5]  = r0008_09 & 0xFF
    spi[6]  = (r0008_09 >> 8) & 0xFF
    spi[7]  = r000e
    spi[8]  = r0010
    spi[10] = r0019
    spi_bytes = bytes(spi)
    assert len(spi_bytes) == 129, f"Expected 129 SPI bytes, got {len(spi_bytes)}"

    crop = get_row(co.ADDR_IMX710_CROP_TBL, 20, 9)
    struct.pack_into("<H", crop, 6, crop_y)
    struct.pack_into("<H", crop, 18, r000e)
    meta = get_row(co.ADDR_IMX710_META_TBL, 28, 9)
    zalign = get_row(co.ADDR_IMX710_ZAF_ALIGN, 14, 9)
    struct.pack_into("<H", zalign, 8, crop_y)
    struct.pack_into("<H", zalign, 12, 19 + 48 * r000e)
    tbl_b   = get_row(co.ADDR_IMX710_TBL_B, 28, 9)
    stride  = get_row(co.ADDR_IMX710_TBL_STRIDE, 12, 9)
    ntsc_hv = get_row(co.ADDR_IMX710_NTSC_HV, 24, 9)
    pal_hv  = get_row(co.ADDR_IMX710_PAL_HV, 24, 9)
    win0 = get_row(co.ADDR_IMX710_WIN0_TBL, 38, 9)
    struct.pack_into("<H", win0, 26, new_h)
    win1 = get_row(co.ADDR_IMX710_WIN1_TBL, 38, 9)
    struct.pack_into("<H", win1, 26, new_zaf_h)
    zaf_out = get_row(co.ADDR_IMX710_ZAF_OUT, 16, 9)
    ro = get_row(co.ADDR_IMX710_RO_TBL, 20, 9)
    h_in = new_h + 16 + 26
    struct.pack_into("<H", ro, 8, r0019)
    struct.pack_into("<H", ro, 12, 2400)
    struct.pack_into("<H", ro, 16, (h_in // 2) + 22)
    row_bundle = pack_row_bundle(crop, meta, zalign, tbl_b, stride, ntsc_hv, pal_hv, win0, win1, zaf_out, ro)

    n57_l, n57_r, sq_l, sq_r = load_og57n_and_ogsq_refs()
    cc_l, vtot_l = synth_5760_dual_head(n57_l, n57_r, sq_l, sq_r, False, new_h, new_zaf_h, crop_y, new_lrc_h, r000e)
    cc_r, vtot_r = synth_5760_dual_head(n57_l, n57_r, sq_l, sq_r, True,  new_h, new_zaf_h, crop_y, new_lrc_h, r000e)
    assert vtot_l == vtot_r == 3041
    w318 = cc_l[0x318 // 4]
    zaf_n = w23.synth_zaf_3516_clean(cp, 0x00D6BD60, new_zaf_h, r000e, vtot_l, w318, alt_mode=False, a4_offset=25)
    alt_vtot = vtot_l + new_zaf_h - 25
    assert alt_vtot == 3075
    zaf_a = w23.synth_zaf_3516_clean(cp, 0x00D6BFD0, new_zaf_h, r000e, alt_vtot, w318 + new_zaf_h - 25, alt_mode=True)

    src_l, src_r, src_zn, src_za = 0x00D57C18, 0x00D587D0, 0x00D6BD60, 0x00D6BFD0
    dl_l  = make_delta_stream(get_words(src_l,  750), cc_l)
    dl_r  = make_delta_stream(get_words(src_r,  750), cc_r)
    dl_zn = make_delta_stream(get_words(src_zn, 156), zaf_n)
    dl_za = make_delta_stream(get_words(src_za, 156), zaf_a)

    words: list[tuple[int, bytes, bytes]] = []
    append_zero_blob(words, DRV_RX_BASE, drv_padded)
    append_zero_blob(words, K6_ADDR_REG, struct.pack("<I", K6_REG_ON))

    zpd_buf = bytearray(rd(0x00DEE6B4, 31 * 8))
    assert struct.unpack_from("<IHH", zpd_buf, 10 * 8) == (0x0880, 3, 0)
    append_zero_blob(words, K6_ADDR_ZPD_OPB, bytes(zpd_buf))

    delta_cursor = K6_ADDR_DELTAS
    def place(blob: bytes) -> int:
        nonlocal delta_cursor
        va = delta_cursor
        append_zero_blob(words, va, blob)
        delta_cursor = (delta_cursor + len(blob) + 7) & ~7
        assert delta_cursor <= K6_ADDR_DELTAS_LIM, f"Delta overflow: 0x{delta_cursor:x}"
        return va

    append_zero_blob(words, K6_ADDR_SPI_BASE, spi_bytes)
    append_zero_blob(words, K6_ADDR_BUNDLE, row_bundle)

    tbl_specs = [
        (5,  20), (7,  28), (9,  28), (10, 12),
        (11, 24), (12, 24), (15, 16), (17, 20),
        (8,  14), (13, 38), (14, 38),
    ]
    tmpl = [0] * 18
    rb_va = K6_ADDR_BUNDLE
    for dp_idx, stride_b in tbl_specs:
        tmpl[dp_idx] = (rb_va - 9 * stride_b) & 0xFFFFFFFF
        rb_va += stride_b
    assert rb_va == K6_ADDR_BUNDLE + 262
    append_zero_blob(words, K6_ADDR_SHADOW_TMPL, struct.pack("<18I", *tmpl))

    va_dl = place(dl_l)
    va_dr = place(dl_r)
    va_zn = place(dl_zn)
    va_za = place(dl_za)

    jobs_blob = struct.pack(
        "<" + "4I" * 4,
        src_l,  K6_ADDR_CC_HEAD_L,        3000, va_dl,
        src_r,  K6_ADDR_CC_HEAD_L + 3000, 3000, va_dr,
        src_zn, K6_ADDR_CC_ZAF_NORM,       624, va_zn,
        src_za, K6_ADDR_CC_ZAF_NORM + 624, 624, va_za,
    )
    append_zero_blob(words, K6_ADDR_JOBS, jobs_blob)

    state_ptrs_blob = struct.pack(
        "<14I",
        K6_ADDR_REG,
        K6_REG_OFF,
        0x018AEB8C,
        0x01210F4A,
        K6_ADDR_ZPD_0880,
        0x010FDCB0,
        0x010FE8E0,
        0x0039C469,
        K6_ADDR_BUNDLE + 0x58,
        K6_ADDR_SHADOW_TMPL,
        K6_ADDR_JOBS,
        K6_ADDR_CC_HEAD_L,
        K6_ADDR_REC_FF,
        0,
    )
    append_zero_blob(words, K6_ADDR_STATE + 0x08, state_ptrs_blob)

    dfe_blob = struct.pack(
        "<6I",
        K6_ADDR_REC_FF,
        K6_ADDR_REC_FF + 0x24,
        K6_ADDR_REC_FF + 0xF0,
        K6_ADDR_REC_FF + 0x15C,
        dfe_w4,
        dfe_w5,
    )
    append_zero_blob(words, K6_ADDR_STATE + 0x48, dfe_blob)
    append_zero_blob(words, K6_ADDR_CFG, struct.pack("<BBBBI", 10, 1, 9, 1, 0))

    # ZPD_OPB relocations (both inside WH_LAB_HOOKS[48]!)
    z1_orig = bytearray(rd(0x003DD868, 0x10)); z1_new = bytearray(z1_orig)
    z1_new[0x00:0x04] = enc_movw_t3(0, K6_ADDR_ZPD_OPB & 0xFFFF)
    z1_new[0x0A:0x0E] = enc_movt_t1(0, K6_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x003DD868, bytes(z1_new)))

    z2_orig = bytearray(rd(0x00A3BC52, 0x0C)); z2_new = bytearray(z2_orig)
    z2_new[0x00:0x04] = enc_movw_t3(1, K6_ADDR_ZPD_OPB & 0xFFFF)
    z2_new[0x06:0x0A] = enc_movt_t1(1, K6_ADDR_ZPD_OPB >> 16)
    words.extend(diff_span(0x00A3BC52, bytes(z2_new)))

    # 16 Branch hooks — EVERY SINGLE ONE strictly inside cp_wake_heal_lab_c2_v1 WH_LAB_HOOKS[48]!
    hook_specs = [
        (0x0098CD86, bytes.fromhex("03460020"),         enc_b_w_t4(0x0098CD86, syms["tramp_vt18"])),
        (0x0098CD9E, bytes.fromhex("03464af67c40"),     enc_b_w_t4(0x0098CD9E, syms["tramp_vt1c"]) + enc_t16(0xBF00)),
        (0x0098CDBE, bytes.fromhex("03464af65c70"),     enc_b_w_t4(0x0098CDBE, syms["tramp_vt20"]) + enc_t16(0xBF00)),
        (0x0098CDE4, bytes.fromhex("03464af68c70"),     enc_b_w_t4(0x0098CDE4, syms["tramp_vt24"]) + enc_t16(0xBF00)),
        (0x0098D2B6, bytes.fromhex("f0b503af"),         enc_b_w_t4(0x0098D2B6, syms["tramp_otp_hv"])),
        (0x0098C806, bytes.fromhex("4df6b040c0f20f10"), enc_b_w_t4(0x0098C806, syms["tramp_write_spi"]) + enc_t16(0xBF00) * 2),
        (0x0098CA4C, bytes.fromhex("10784ef6e002"),     enc_b_w_t4(0x0098CA4C, syms["k6_is_col_changed"]) + enc_t16(0xBF00)),
        (0x0098D6C6, bytes.fromhex("d0f83415"),         enc_b_w_t4(0x0098D6C6, syms["k6_slvsec_hold"])),
        (0x0098D6D8, bytes.fromhex("90f88116"),         enc_b_w_t4(0x0098D6D8, syms["k6_slvsec_restart"])),
        (0x002731F8, bytes.fromhex("016845f22002"),     enc_b_w_t4(0x002731F8, syms["tramp_cc_head"]) + enc_t16(0xBF00)),
        (0x002736B8, bytes.fromhex("016845f21f02"),     enc_b_w_t4(0x002736B8, syms["tramp_cc_zaf"]) + enc_t16(0xBF00)),
        (0x00873FB0, bytes.fromhex("b0b502af"),         enc_b_w_t4(0x00873FB0, syms["tramp_dfe_get"])),
        (0x00874094, bytes.fromhex("80b56f46"),         enc_b_w_t4(0x00874094, syms["tramp_dfe_ptr"])),
        (0x0098B072, bytes.fromhex("0146b1f5804f"),     enc_b_w_t4(0x0098B072, syms["tramp_mode_commit"]) + enc_t16(0xBF00)),
        (0x004D442C, bytes.fromhex("aaf84800"),         enc_b_w_t4(0x004D442C, syms["tramp_syncrc_k6"])),
        (0x004D4DB6, bytes.fromhex("64f275f2"),         enc_bl_t1 (0x004D4DB6, syms["tramp_aspect_k6"])),
    ]

    word_map: dict[int, tuple[bytes, bytes]] = {}
    word_order: list[int] = []
    for va, ob, nb in words:
        assert va not in word_map, f"Duplicate write @ 0x{va:08x}"
        word_map[va] = (ob, nb)
        word_order.append(va)
    for va, exp_old, new_b in hook_specs:
        assert rd(va, len(exp_old)) == exp_old, f"Stock mismatch @ 0x{va:08x}: got {rd(va, len(exp_old)).hex()}"
        for wva, wob, wnb in diff_span(va, new_b):
            if wva in word_map:
                pob, pnb = word_map[wva]
                word_map[wva] = (pob, bytes(nb_b if nb_b != ob_b else pnb_b for ob_b, pnb_b, nb_b in zip(pob, pnb, wnb)))
            else:
                word_map[wva] = (wob, wnb)
                word_order.append(wva)
    final_words = [(va, word_map[va][0], word_map[va][1]) for va in word_order]

    # Hard Wake-Heal Compatibility Gate: prove EVERY non-zero-stock word is covered by WH_LAB_HOOKS[48],
    # and EVERY zero-stock word is covered by WH_LAB_SCAN_REGIONS[5]!
    wh_spans = load_wh_lab_hooks()
    hook_word_cnt = 0
    cave_word_cnt = 0
    for va, ob, _ in final_words:
        assert va != 0x01A533B4, "FORBIDDEN: 0x01a533b4 must stay stock 0 forever!"
        if ob == b"\x00\x00\x00\x00":
            cave_word_cnt += 1
            assert any(lo <= va < hi for lo, hi in WH_LAB_SCAN_REGIONS), f"Cave word 0x{va:08x} outside WH_LAB_SCAN_REGIONS!"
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
    if wh_spans is not None:
        print(f"  [WH_LAB GATE] PASS: {hook_word_cnt} hook words 100% inside WH_LAB_HOOKS[48], {cave_word_cnt} cave/RW words 100% inside WH_LAB_SCAN_REGIONS[5]!")
    else:
        print(f"  [WH_LAB GATE] DEFERRED (cold Stage-1 build; {hook_word_cnt} hook words, {cave_word_cnt} cave/RW words 100% inside WH_LAB_SCAN_REGIONS[5])")

    guards = [
        (0x0098CD8C, rd(0x0098CD8C, 16)), (0x0098C810, rd(0x0098C810, 16)),
        (0x0098CA58, rd(0x0098CA58, 16)), (0x0098D6E0, rd(0x0098D6E0, 16)),
        (0x0098B078, rd(0x0098B078, 16)), (0x00273200, rd(0x00273200, 16)),
        (0x002736C0, rd(0x002736C0, 16)), (0x00873FB8, rd(0x00873FB8, 16)),
        (0x0087409C, rd(0x0087409C, 16)), (0x004D4430, rd(0x004D4430, 16)),
        (0x004D4DBC, rd(0x004D4DBC, 16)), (0x00DE99D4, rd(0x00DE99D4, 16)),
        (0x00DEE6B4, rd(0x00DEE6B4, 16)), (0x00116FF0, b"\x00" * 16),
        (0x00117380, b"\x00" * 16),       (0x00123000, b"\x00" * 16),
    ]
    for ga, gb in guards:
        for va, _, _ in final_words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:08x} overlaps write 0x{va:08x}"

    doc = {
        "design": design,
        "build": "a7c2_201",
        "title": (
            "Wave 31 Track 1 Silicon World First (og6k30p_scope CP): True 12-Bit Unbinned 6K (5760x2400) 2.40:1 @ 29.97p "
            "(Native 0x0880 -> MSEL=0x02 30-blk V-ROI 7008x2880, STOCK H=500.5 V=4800, +12.234 ms margin, "
            "True 5760x2400 Dual-Core LRC, Dynamic fp=3->4 Scaler Units & 0x43f YC Pool via 0x0098b072 [100% WH_LAB_HOOKS], "
            "EVF 2.40:1 0x00115780=0x4F470005, Aspect 12:5; PAL 25p & 23.98p Stock!)"
        ),
        "kind": "ram_words",
        "artifact": "cpapp-b.bin, strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 paid licenses)",
        "generated_by": "tools/builders/build_og6k30p_scope_v1.py",
        "register": f"0x{K6_ADDR_REG:08x}",
        "reg_on_magic": f"0x{K6_REG_ON:08x}",
        "evf_og_reg": "0x00115780",
        "native_mode_id": "0x0880",
        "rx_cave": f"0x{DRV_RX_BASE:08x}..0x{DRV_RX_BASE+len(drv_padded):08x} ({len(drv_padded)} B)",
        "rw_ram_static": f"0x{K6_ADDR_REG:08x}..0x{delta_cursor:08x}",
        "wh_lab_hooks_covered": hook_word_cnt,
        "wh_lab_scan_words_covered": cave_word_cnt,
        "meta": {
            "sensor": "7008x2880 active (100% FF 12-bit unbinned MSEL=0x02, 30-blk V-ROI r0005=0x05, 100% STOCK H=500.5 V=4800)",
            "lrc_out": "5760x2400 (True 6K Dual-Core LRC, 0% upscaling, h_scale=0x1377, v_scale=0x1333, w_pipe=3520, full_w=7040)",
            "dmm_raw_wb_0x43e": "20,387,840 B (7040x2896 <= 27,864,320 B stock 0x57f & <= 33,003,520 B dmmwb4688)",
            "dmm_yc_0x43f": "17,280,000 B fmt=2 / 20,736,000 B fmt=1 <= 30,824,400 B (key 0x5f2 x 6 units, +13.54 MB headroom)",
            "scaler_units": "4 via 0x0098b072 -> fp=4 on active NTSC 0x0880 (0x01a533b4 stays stock 0 FOREVER!)",
            "venc_out": "5760x2400 @ 29.970p NTSC ONLY (414.30 MP/s, +58.3% Imola2 2-Core headroom)",
            "evf_og_reg": "0x00115780 -> 0x4F470005 (2.40:1 active) / 0x0 (inactive)",
            "vtot": 3041, "s3_live": 3040, "t_ro_ms": 21.132, "margin_ms": 12.234, "zaf_alt": 3075, "vmax": 4800,
        },
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in final_words],
        "guards": [{"ram_address": f"0x{ga:x}", "len": len(gb), "bytes": gb.hex()} for ga, gb in guards],
    }
    (des_dir / f"{design}.json").write_text(json.dumps(doc, indent=1) + "\n", encoding="utf-8")

    hdr_lines = [
        f"/* Generated by tools/builders/build_og6k30p_scope_v1.py: {design}. Strictly volatile RAM-only. */",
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
    print(f"  [BUILT] {design}: {len(final_words)} RAM words, deltas L={len(dl_l)}B R={len(dl_r)}B ZN={len(dl_zn)}B ZA={len(dl_za)}B -> 0x{delta_cursor:08x}")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-mno-outline-atomics", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_sig = struct.pack("<I", K6_ADDR_REG) + b"\x00\x00\x00\x00" + struct.pack("<I", K6_REG_ON)
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    pins = {}
    for lv in (16, 17):
        out_so = c2_dir / f"libJit_c2_level{lv}_{design}.so"
        cmd = cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="{hdr_path.as_posix()}"', "readcheck.c", str(LIBSC_P), "-o", str(out_so)]
        r = subprocess.run(cmd, cwd=KIT_HLP, capture_output=True, text=True, env=env)
        if r.returncode != 0:
            raise RuntimeError(f"L{lv} .so build ({design}) failed:\n{r.stdout}\n{r.stderr}")
        raw_so = out_so.read_bytes()
        assert design.encode("ascii") in raw_so
        assert embed_sig in raw_so
        sha = hashlib.sha256(raw_so).hexdigest()
        assert len(raw_so) <= 65520, f"{out_so.name} exceeded 65520 B: {len(raw_so)} B!"
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw_so), "file": out_so.name}
    return {
        "design": design,
        "ram_words": len(final_words),
        "hook_words": hook_word_cnt,
        "cave_words": cave_word_cnt,
        "rx_cave_bytes": len(drv_padded),
        "levels": pins,
    }


def collect_av_6k30p_writes() -> tuple[list[tuple[int, bytes, bytes]], int]:
    """Collect verified av-cam.bin writes for 5760x2400 @ 29.97p across all 21 exclusive f8==2 descriptors."""
    prof_by_key: dict[int, int] = {}
    for poff in range(0x3A901C, 0x3D501C, 0x100):
        if poff + 0x100 > len(av):
            break
        k = struct.unpack_from("<I", av, poff + 0x20)[0]
        w, _ = struct.unpack_from("<HH", av, poff + 0x04)
        if k and w in (1280, 1920, 3840, 4096):
            prof_by_key[k] = poff

    D0 = 0x39188C
    other_keys: set[int] = set()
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

    assert len(target_descs) == 21, f"Expected 21 exclusive f8==2 4K 29.97p descriptors, got {len(target_descs)}"
    writes: list[tuple[int, bytes, bytes]] = []

    # A3-clip @ 0x38F724: unused 8192x4320 (code 3) -> 5760x2400 (code 23)
    clip_old = struct.pack("<III", 8192, 4320, 3)
    clip_new = struct.pack("<III", 5760, 2400, 23)
    assert av[0x38F724:0x38F730] == clip_old
    writes.append((0x38F724, clip_old, clip_new))

    # A0-unit @ 0x39181C (Row 3 > 8,847,360 px): silicon-proven 5.7K/6K block order {CD=0x477, LD=0x486, Multi=0x474, ES=0x47a}
    u_old = struct.pack("<4I", 0, 0x473, 0x476, 0x479)
    u_new = struct.pack("<4I", 0x477, 0x486, 0x474, 0x47A)
    assert av[0x39181C:0x39182C] == u_old
    writes.append((0x39181C, u_old, u_new))

    # Sony-native 5760x3240 @ 29.97p 300 Mbps RC tuple (#464 @ 0x3c6d1c + 0xac..0xc3)
    REF_HEVC_300M = av[0x3C6D1C + 0xAC : 0x3C6D1C + 0xC4]
    assert struct.unpack_from("<I", av, 0x3C6D1C + 0x20)[0] == 100900
    s0, v0 = struct.unpack_from("<2I", REF_HEVC_300M, 0)
    assert 299.5 < ((v0 + 1) << (s0 + 6)) / 1e6 < 300.5

    seen_profs: set[int] = set()
    for idx, base, f0, f8, key in target_descs:
        assert key not in other_keys, f"Shared key {key} on desc #{idx}!"
        poff = prof_by_key[key]
        assert poff not in seen_profs
        seen_profs.add(poff)
        assert struct.unpack_from("<I", av, poff + 0x4C)[0] == 5760

        if f0 == 0x0E:  # XAVC HS 4K (HEVC)
            assert av[base + 0x38 : base + 0x40] == struct.pack("<II", 0, 1)
            writes.append((base + 0x38, struct.pack("<II", 0, 1), struct.pack("<II", 2, 6)))
            b78_old = av[base + 0x78 : base + 0x82]
            assert b78_old[0] == 0 and b78_old[2] == 1 and b78_old[6:10] == struct.pack("<HH", 3840, 2160)
            b78_new = bytes([2]) + b78_old[1:6] + struct.pack("<HH", 5760, 2400)
            writes.append((base + 0x78, b78_old, b78_new))
            assert av[base + 0x85] == 3
            writes.append((base + 0x85, b"\x03", b"\x01"))  # PredMode M = 1

            writes.append((poff + 0x04, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))
            writes.append((poff + 0x34, struct.pack("<II", 3840, 2160), struct.pack("<II", 5760, 2400)))
            b4c_old = av[poff + 0x4C : poff + 0x58]
            assert b4c_old[:4] == struct.pack("<I", 5760) and b4c_old[10:12] == struct.pack("<H", 0)
            # HEVC 2-core rows_for_first_core = ((2400 // 2) + 31) & ~31 = 1216 (19x64 CTU aligned!)
            b4c_new = struct.pack("<I", 8640) + b4c_old[4:10] + struct.pack("<H", 1216)
            writes.append((poff + 0x4C, b4c_old, b4c_new))
            writes.append((poff + 0x8A, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))
            assert av[poff + 0x97] == 3
            writes.append((poff + 0x97, b"\x03", b"\x01"))  # MParam M = 1

            assert av[poff + 0x9E] == 0x96
            if poff in HEVC_300M_UPGRADE_PROFS:
                # Top-tier 300 Mbps L6.1 (0xB7) — exact Sony #464/#468 RC tuple, 0 collision with bitrate_4k_pro!
                writes.append((poff + 0x9E, b"\x96", b"\xb7"))
                writes.append((poff + 0xAC, av[poff + 0xAC : poff + 0xBC], REF_HEVC_300M[:16]))
                writes.append((poff + 0xBC, av[poff + 0xBC : poff + 0xC4], REF_HEVC_300M[16:24]))
            elif poff not in BITRATE_4K_PRO_SKIP_HEVC_LV:
                writes.append((poff + 0x9E, b"\x96", b"\xb4"))  # HEVC L6.0 (0xB4)

        elif f0 == 0x04:  # XAVC S 4K (AVC)
            assert av[base + 0x38 : base + 0x40] == struct.pack("<II", 0, 1)
            writes.append((base + 0x38, struct.pack("<II", 0, 1), struct.pack("<II", 2, 6)))
            b78_old = av[base + 0x78 : base + 0x82]
            assert b78_old[0] == 0 and b78_old[2] == 1 and b78_old[6:10] == struct.pack("<HH", 3840, 2160)
            b78_new = bytes([2]) + b78_old[1:6] + struct.pack("<HH", 5760, 2400)
            writes.append((base + 0x78, b78_old, b78_new))
            assert av[base + 0x85] == 3
            writes.append((base + 0x85, b"\x03", b"\x01"))  # PredMode M = 1

            writes.append((poff + 0x04, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))
            writes.append((poff + 0x34, struct.pack("<II", 3840, 2160), struct.pack("<II", 5760, 2400)))
            b4c_old = av[poff + 0x4C : poff + 0x58]
            assert b4c_old[:4] == struct.pack("<I", 5760) and b4c_old[10:12] == struct.pack("<H", 0)
            # AVC 2-core rows_for_first_core = 2400 // 2 = 1200 (75x16 MB rows)
            b4c_new = struct.pack("<I", 8640) + b4c_old[4:10] + struct.pack("<H", 1200)
            writes.append((poff + 0x4C, b4c_old, b4c_new))
            writes.append((poff + 0x8E, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))
            assert av[poff + 0x9B] == 3
            writes.append((poff + 0x9B, b"\x03", b"\x01"))  # AVC MParam M = 1
            assert av[poff + 0xA7] == 0x33
            writes.append((poff + 0xA7, b"\x33", b"\x3c"))  # AVC L6.0 (0x3C)

        elif f0 == 0x18:  # XAVC S-I 4K (All-Intra AVC)
            u38, uc = struct.unpack_from("<II", av, base + 0x38)
            if u38 == 0:
                writes.append((base + 0x38, struct.pack("<II", u38, uc), struct.pack("<II", 2, 6)))
            b78_old = av[base + 0x78 : base + 0x82]
            assert b78_old[6:10] == struct.pack("<HH", 3840, 2160)
            if b78_old[0] == 0:
                b78_new = bytes([2]) + b78_old[1:6] + struct.pack("<HH", 5760, 2400)
                writes.append((base + 0x78, b78_old, b78_new))
            else:
                writes.append((base + 0x7E, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))

            writes.append((poff + 0x04, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))
            writes.append((poff + 0x34, struct.pack("<II", 3840, 2160), struct.pack("<II", 5760, 2400)))
            b4c_old = av[poff + 0x4C : poff + 0x58]
            assert b4c_old[:4] == struct.pack("<I", 5760) and b4c_old[10:12] == struct.pack("<H", 1072)
            b4c_new = struct.pack("<I", 8640) + b4c_old[4:10] + struct.pack("<H", 1200)
            writes.append((poff + 0x4C, b4c_old, b4c_new))
            writes.append((poff + 0x8E, struct.pack("<HH", 3840, 2160), struct.pack("<HH", 5760, 2400)))
            assert av[poff + 0xA7] == 0x33
            writes.append((poff + 0xA7, b"\x33", b"\x3c"))  # AVC L6.0 (0x3C)

    writes.sort(key=lambda x: x[0])
    for fo, ob, nb in writes:
        assert fo >= 0x1000, f"Forbidden Page-0 av-cam.bin write @ 0x{fo:x}!"
        assert av[fo : fo + len(ob)] == ob and ob != nb, f"av-cam stock mismatch @ 0x{fo:x}"
    for (a, oa, _), (b, _, _) in zip(writes, writes[1:]):
        assert a + len(oa) <= b, f"av-cam write overlap @ 0x{a:x} vs 0x{b:x}"
    return writes, len(target_descs)


def build_file_module(out_dir: Path) -> dict:
    design = "og6k30p_scope_file_c2_v1"
    hlp_dir = out_dir / "helper"
    c2_dir  = out_dir / "helper_c2"
    des_dir = out_dir / "designs"
    for d in (hlp_dir, c2_dir, des_dir):
        d.mkdir(parents=True, exist_ok=True)

    print(f"\n=== Building {design} (Level 19/20, av-cam.bin + libmpr.so) ===")
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    with tempfile.TemporaryDirectory(dir=out_dir, prefix="_k6_mpr_") as td_s:
        td = Path(td_s)
        ld_f  = td / "cave.ld"
        res_o = td / "res.o"
        tr_o  = td / "tr.o"
        elf_f = td / "cave.elf"
        bin_f = td / "cave.bin"

        ld_f.write_text(f"""ENTRY(k6f_tramp_enc1)
libmpr_ret_enc1    = 0x0d2ccc;
libmpr_ret_enc2    = 0x0d2fac;
libmpr_ret_track   = 0x21f2fc;
libmpr_ret_elst    = 0x11e424;
SECTIONS {{
    . = 0x{MPR_CAVE_BASE:06x};
    .text : {{
        KEEP(*(.text.k6f_tramp_enc1))
        KEEP(*(.text.k6f_tramp_enc2))
        KEEP(*(.text.k6f_tramp_track))
        KEEP(*(.text.k6f_tramp_elst))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf-8")

        cc_a64_cave = [
            str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
            "-mcpu=cortex_a53-fp_armv8-neon",
            "-Xclang", "-target-feature", "-Xclang", "-neon",
            "-Xclang", "-target-feature", "-Xclang", "-fp-armv8",
            "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
            "-mno-outline-atomics", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
            "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-fomit-frame-pointer",
            "-ffunction-sections", "-Wall", "-Wextra", "-Werror",
        ]
        for cmd in (
            cc_a64_cave + ["-c", str(_LOCAL_SRC / "og6k30p_scope_file_resolver.c"), "-o", str(res_o)],
            [str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
             "-c", str(_LOCAL_SRC / "og6k30p_scope_file_tramps.S"), "-o", str(tr_o)],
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
            {"k6f_tramp_enc1", "k6f_tramp_enc2", "k6f_tramp_track", "k6f_tramp_elst"},
        )
        assert syms["k6f_tramp_enc1"] == MPR_CAVE_BASE
        code = bin_f.read_bytes()
        cave = code + b"\x00" * ((-len(code)) & 15)
        assert MPR_CAVE_BASE + len(cave) <= MPR_CAVE_LIMIT, f"Cave overflow: {len(cave)} B"
        assert all(b == 0 for b in mpr[MPR_CAVE_BASE : MPR_CAVE_BASE + len(cave)])

        insns = list(md64.disasm(code, MPR_CAVE_BASE))
        assert len(insns) * 4 == len(code), "Capstone A64 decode gap!"
        for ins in insns:
            assert ins.mnemonic not in ("adr", "adrp"), f"Forbidden {ins.mnemonic} @ 0x{ins.address:x}"
            assert not ins.mnemonic.startswith(FORBIDDEN_LSE), f"Forbidden LSE {ins.mnemonic} @ 0x{ins.address:x}"
            assert not FP_SIMD_RE.search(ins.op_str), f"Forbidden FP/SIMD {ins.mnemonic} {ins.op_str} @ 0x{ins.address:x}"

        # Regression gate: k6f_tramp_track MUST NOT clobber x1 before all [x1, #off] loads complete!
        x1_clobbered = False
        x1_loads = []
        for ins in insns:
            if ins.address < syms["k6f_tramp_track"]:
                continue
            if ins.mnemonic == "bl":
                break
            if "[x1," in ins.op_str or "[x1]" in ins.op_str:
                assert not x1_clobbered, f"x1 clobbered before load @ 0x{ins.address:x}"
                x1_loads.append((ins.op_str.split(",")[0].strip(), ins.op_str.split("[")[1].rstrip("]")))
            if ins.mnemonic in ("ldr", "ldrh", "ldrb", "mov") and ins.op_str.split(",")[0].strip() in ("w1", "x1"):
                x1_clobbered = True
        assert x1_loads == [("w0", "x1, #0xc"), ("w2", "x1, #0x28"), ("w1", "x1, #0x18")], f"Bad x1 loads: {x1_loads}"
        print(f"  [A64 CAVE] 0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x} ({len(cave)} B / {MPR_CAVE_LIMIT-MPR_CAVE_BASE} B, {len(insns)} insns, 0 ADRP, 0 LSE, 0 FP/SIMD)")

    hooks = [
        ("TrackSqModePass",  0x11E3B4, bytes.fromhex("a2724279"), bytes.fromhex("a23641b9")),
        ("SetEncOpenParam",  0x0D2CBC, bytes.fromhex("600b4079"), enc_a64_b(0x0D2CBC, syms["k6f_tramp_enc1"])),
        ("SetEncOpenParam2", 0x0D2F9C, bytes.fromhex("600b4079"), enc_a64_b(0x0D2F9C, syms["k6f_tramp_enc2"])),
        ("MP4TrackMerge",    0x21F2F8, bytes.fromhex("07840079"), enc_a64_b(0x21F2F8, syms["k6f_tramp_track"])),
        ("HEVC_elst_gate",   0x11E420, bytes.fromhex("2090801a"), enc_a64_b(0x11E420, syms["k6f_tramp_elst"])),
        ("stsd_8k_width",    0x220868, bytes.fromhex("01c08352"), bytes.fromhex("01d08252")),  # mov w1, #5760
        ("PROF_8k_width",    0x22247C, bytes.fromhex("00c08352"), bytes.fromhex("00d08252")),  # mov w0, #5760
    ]
    for nm, va, ob, nb in hooks:
        assert mpr[va : va + 4] == ob, f"libmpr stock mismatch at {nm} @ 0x{va:x}"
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

    for i in range(len(lm_entries)):
        a, la, ka, _, _ = lm_entries[i]
        for j in range(i + 1, len(lm_entries)):
            b, lb, kb, _, _ = lm_entries[j]
            if ka == 0 and kb == 0:
                continue
            assert not (a < b + lb and b < a + la), f"lm overlap: 0x{a:x}+{la} vs 0x{b:x}+{lb}"

    av_writes, n_descs = collect_av_6k30p_writes()
    av_guards = [
        (0x38F760, av[0x38F760:0x38F770]),
        (0x39180C, av[0x39180C:0x39181C]),
        (0x3C691C, av[0x3C691C:0x3C692C]),
        (0x3CF01C, av[0x3CF01C:0x3CF02C]),
    ]
    av_entries = [(fo, len(gb), 0, gb, b"") for fo, gb in av_guards] + [(fo, len(ob), 1, ob, nb) for fo, ob, nb in av_writes]
    av_entries.sort(key=lambda x: x[0])
    for (a, la, _, _, _), (b, _, _, _, _) in zip(av_entries, av_entries[1:]):
        assert a + la <= b, f"av-cam overlap @ 0x{a:x} vs 0x{b:x}"
    av_first = av_entries[0][0] & ~0xFFF
    av_bytes = ((av_entries[-1][0] + av_entries[-1][1] + 0xFFF) & ~0xFFF) - av_first

    mp_max = ((max(len(av_entries), len(lm_entries)) + 15) // 16) * 16
    hdr_lines = [
        f"/* Generated by tools/builders/build_og6k30p_scope_v1.py: {design}. Strictly volatile RAM-only. */",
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
        "label": (
            "Wave 31 Track 1 Silicon World First: True 6K (5760x2400) 2.40:1 CinemaScope @ 29.97p Encoder+Muxer "
            "(21 exclusive f8==2 profiles, 2-Core, M=1 + HEVC elst=0, 300M L6.1 HS, L6.0 AVC/S-I, stsd/PROF=5760, "
            "fr==3 ONLY, 0 collisions w/ bitrate_4k_pro & play57proxy, PAL 25p & 23.98p untouched!)"
        ),
        "generated_by": "tools/builders/build_og6k30p_scope_v1.py",
        "cave": f"0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x}",
        "cave_bytes": len(cave),
        "lm_hooks": [{"name": nm, "va": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for nm, va, ob, nb in hooks],
        "av_profiles_patched": n_descs,
        "av_write_count": len(av_writes),
        "a0_unit_row3": ["0x477", "0x486", "0x474", "0x47a"],
        "a3_clip": {"off": "0x38f724", "w": 5760, "h": 2400, "code": 23},
        "target_width": 5760,
        "target_height": 2400,
        "target_fr": 3,
    }
    (des_dir / f"{design}.json").write_text(json.dumps(des, indent=2) + "\n", encoding="utf-8")

    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53-fp_armv8-neon",
        "-Xclang", "-target-feature", "-Xclang", "-neon",
        "-Xclang", "-target-feature", "-Xclang", "-fp-armv8",
        "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize",
        "-mno-outline-atomics", "-shared", "-fPIC", "-Os", "-nostdlib",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
        "-Wl,-soname,libJit.so", "-Wl,-z,now", "-Wl,--build-id=none", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    embed_clip = struct.pack("<III", 5760, 2400, 23)
    pins = {}
    for lv in (19, 20):
        out_so = c2_dir / f"libJit_c2_level{lv}_{design}.so"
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
        assert len(raw_so) <= 65520, f"{out_so.name} exceeded 65520 B: {len(raw_so)} B!"
        print(f"    [L{lv} SO] {out_so.name}: {len(raw_so):5d} B (free {65520 - len(raw_so):5d} B) SHA256={sha}")
        pins[lv] = {"sha256": sha, "bytes": len(raw_so), "file": out_so.name}
    return {
        "design": design,
        "av_writes": len(av_writes),
        "av_profiles": n_descs,
        "lm_cave_bytes": len(cave),
        "lm_hooks": len(hooks),
        "levels": pins,
    }


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out-dir", type=Path, default=(_LOCAL_TOOLS.parent if _LOCAL_TOOLS.parent.name == "out" else _paths.work_dir("build_og6k30p_scope_v1") / "out"), help="Staging output root directory")
    args = ap.parse_args()
    out_dir = args.out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    dfe_w4, dfe_w5 = get_stock_dfe_0880_tail()
    print(f"Verified Stock DfeCoreCtrl_GetPtr(0x0880) tail words: [4]=0x{dfe_w4:08x}, [5]=0x{dfe_w5:08x}")

    cp_info   = build_cp_module(out_dir, dfe_w4, dfe_w5)
    file_info = build_file_module(out_dir)

    summary = {
        "wave": "wave31_track1_6k30p_silicon",
        "camera": "ILCE-7CM2 (a7C II Ver. 2.01)",
        "cp": cp_info,
        "file": file_info,
    }
    (out_dir / "og6k30p_scope_build_summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print("\n=== Wave 31 6K 30p CinemaScope Build Summary ===")
    for blk in (cp_info, file_info):
        for lv, info in sorted(blk["levels"].items()):
            print(f"  L{lv} {info['file']:44s}: {info['bytes']:5d} B  {info['sha256']}")


if __name__ == "__main__":
    main()
