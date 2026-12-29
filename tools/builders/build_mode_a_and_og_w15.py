"""Build, host-test, Capstone-verify, and cross-compile Wave 15 Step 4 deliverables (STRICTLY inside staging dir):
  1. Mode A Standalone (100%-SAFE GO, 0 sensor/CamCore edits, NTSC+PAL unified):
       - highfps_scope_cp_c2_v1   (Level 16/17: cpapp-b.bin SyncRCCalc 4K + Stage-2 Aspect Fr==1 -> 3840x1600, 12:5 crop)
       - highfps_scope_file_c2_v1 (Level 19/20: av-cam.bin 36 4K 50p/60p profiles 2160->1600 + libmpr.so fr in {6,7}, stock elst)
  2. Mode C 3:2 Open Gate 60p Encoder Companion (NTSC+PAL unified):
       - ff60p_og32_file_c2_v1    (Level 19/20: av-cam.bin 36 4K 50p/60p profiles 2160->2560, HEVC L5.2 + libmpr.so fr in {6,7})
  3. Wave 15 Unified og_multi Upgrade (NTSC + PAL; frees 0x00c2f5c0..0x00c2fd4f = 1936 B RX cave in BOTH NTSC & PAL!):
       - og_multi_cp_w15_c2_v1 / og_multi_cp_pal_w15_c2_v1     (Level 16/17)
       - og_multi_file_w15_c2_v1 / og_multi_file_pal_w15_c2_v1 (Level 19/20)

Zero modifications to Wave 14 directories! All generated headers, JSONs, and .so files live strictly in STAGING.
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib
import json
import re
import struct
import subprocess
from pathlib import Path
import capstone

def _resolve_mod_root() -> Path:
    return _paths.MOD_ROOT

MOD_ROOT = _paths.MOD_ROOT
STAGING  = _paths.work_dir("build_mode_a_and_og_w15")
PY       = _paths.PY
CPAPP    = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha8_unpacked" / "cpapp-b.bin"
LIBMPR   = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libmpr.so"
AVCAM    = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha3_unpacked" / "av-cam.bin"
SENCORE  = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libsencore.so"
HELPER   = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
DESIGNS  = _paths.UPSTREAM_DIR / "windows" / "tools" / "modding" / "designs"

BASE            = 0x00108000
MODE_REG_VA     = 0x00115780
LZSS_DATA_VA    = 0x00116000  # 2050 B cp_stock880_lzss in RW BOOT RAM (frees .text 0x00c2f5c0..0x00c2fd4f!)
W15_FF60P_VA    = 0x00117000

CAVE_RC4K_VA      = 0x00c2f400  # up to 0x00c2f4ef (240 B)
CAVE_880_VA       = 0x00c2f4f0  # up to 0x00c2f5bf (208 B, NTSC code-only!)
CAVE_880_LIMIT    = 0x00c2f5c0  # 0x00c2f5c0..0x00c2fc3f (1664 B) STRICTLY FREE for Wave 15 0x0820 driver (1588 B)!
CAVE_ASPECT_W15   = 0x00c2fc40  # up to 0x00c2fd4f (272 B; strictly disjoint from 0x0820 drv & evffill @ 0x00c2ffac!)
CAVE_YC_VA        = 0x00c2fd50  # 72 B
CAVE_RCHD_VA      = 0x00c2fda0  # 88 B
CAVE_SCALER_VA    = 0x00c2fe00  # 32 B
CAVE_ASPECT_VA    = 0x00c2ff10  # standalone Mode A (100 B, strictly < evffill @ 0x00c2ffac!)
CAVE_ASPECT_LIM   = 0x00c2ffac
CAVE_GUARD_VA     = 0x00c2ffe0

MPR_CAVE_BASE   = 0x2e4700
MPR_CAVE_LIMIT  = 0x2e4ab0
MPR_MODE_REG_VA = 0x459f00

cp  = CPAPP.read_bytes()
mpr = LIBMPR.read_bytes()
av  = AVCAM.read_bytes()
mdt  = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def enc_t32(hw1, hw2): return struct.pack("<HH", hw1, hw2)
def enc_t16(hw):       return struct.pack("<H", hw)


def enc_movw_t3(rd, imm16):
    imm4 = (imm16 >> 12) & 0xf
    i    = (imm16 >> 11) & 1
    imm3 = (imm16 >> 8)  & 7
    imm8 = imm16 & 0xff
    return enc_t32(0xf240 | (i << 10) | imm4, (imm3 << 12) | (rd << 8) | imm8)


def enc_movt_t1(rd, imm16):
    imm4 = (imm16 >> 12) & 0xf
    i    = (imm16 >> 11) & 1
    imm3 = (imm16 >> 8)  & 7
    imm8 = imm16 & 0xff
    return enc_t32(0xf2c0 | (i << 10) | imm4, (imm3 << 12) | (rd << 8) | imm8)


def enc_bcond_t1(cond, pc, target):
    diff = (target - (pc + 4)) // 2
    assert -128 <= diff < 128
    return enc_t16(0xd000 | (cond << 8) | (diff & 0xff))


def enc_b_w_t4(pc, target):
    diff = target - (pc + 4)
    assert -(1 << 24) <= diff < (1 << 24) and (diff & 1) == 0
    S     = (diff >> 24) & 1
    I1    = (diff >> 23) & 1
    I2    = (diff >> 22) & 1
    imm10 = (diff >> 12) & 0x3ff
    imm11 = (diff >> 1)  & 0x7ff
    J1    = (~I1 ^ S) & 1
    J2    = (~I2 ^ S) & 1
    return enc_t32(0xf000 | (S << 10) | imm10, 0x9000 | (J1 << 13) | (J2 << 11) | imm11)


def enc_a64_b(pc, target):
    diff = (target - pc) // 4
    assert -(1 << 25) <= diff < (1 << 25)
    return struct.pack("<I", 0x14000000 | (diff & 0x03ffffff))


def hx(b: bytes) -> str:    return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b + b"\x00" * (16 - len(b)))


def parse_elf32_check_zero_data(elf_bytes: bytes, names):
    e_shoff = struct.unpack_from("<I", elf_bytes, 0x20)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x2e)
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
                st_name, st_val, _, _, _, _ = struct.unpack_from("<IIIBBH", elf_bytes, off)
                end = elf_bytes.index(b"\x00", str_off + st_name)
                snm = elf_bytes[str_off + st_name : end].decode("ascii", "ignore")
                if snm in names:
                    syms[snm] = st_val & ~1
    return syms


def parse_elf64_syms_and_check_zero_data(elf_bytes: bytes, names):
    e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x3a)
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
                end = elf_bytes.index(b"\x00", str_off + st_name)
                snm = elf_bytes[str_off + st_name : end].decode("ascii", "ignore")
                if snm in names:
                    syms[snm] = st_val
    return syms


cc_so = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096", f"-I{STAGING}", f"-I{_paths.SRC_DIR}", f"-I{_paths.WORK_ROOT}", f"-I{HELPER}"
]
cc_thumb = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5",
    "-mno-unaligned-access", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
    "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-ffunction-sections",
    "-Wall", "-Wextra", "-Werror"
]
cc_a64_cave = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
    "-mno-outline-atomics", "-Oz", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
    "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-fomit-frame-pointer",
    "-ffunction-sections", "-Wall", "-Wextra", "-Werror"
]


# =========================================================================
# 1. Host unit test FIRST (-O2 -Wall -Wextra -Werror)
# =========================================================================
_paths.ensure_cp_stock880_lzss()
exe_t = _paths.host_exe(STAGING / "_tmp_test_step4.exe")
run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
     f"-I{MOD_ROOT}", f"-I{_paths.SRC_DIR}", f"-I{_paths.WORK_ROOT}",
     str(_paths.find_file("test_mode_a_and_w15_og.c")),
     str(_paths.find_file("highfps_scope_resolver_v1.c")),
     str(_paths.find_file("og_multi_resolver_w15.c")),
     str(_paths.find_file("cp_split880_w15_stub.c")),
     "-o", str(exe_t)])
print(run([str(exe_t), str(CPAPP)]).strip())
exe_t.unlink(missing_ok=True)
(STAGING / "_tmp_test_step4.pdb").unlink(missing_ok=True)


# =========================================================================
# 2. Extract cp_stock880_lzss bytes from read-only MOD_ROOT/cp_stock880_lzss.h
# =========================================================================
lzss_txt = (_paths.ensure_cp_stock880_lzss()).read_text(encoding="utf8")
lzss_bytes = bytes(int(m, 16) for m in re.findall(r"0x[0-9a-fA-F]{2}", lzss_txt.split("{", 1)[1].split("}", 1)[0]))
assert len(lzss_bytes) == 2026, f"Unexpected lzss length: {len(lzss_bytes)}"
lzss_padded = lzss_bytes + b"\x00" * ((-len(lzss_bytes)) & 3)
assert all(b == 0 for b in cp[LZSS_DATA_VA - BASE : LZSS_DATA_VA - BASE + len(lzss_padded)])


# =========================================================================
# 3. Compile Thumb-2 cpapp-b.bin stubs (Mode A + Wave 15 og_multi + compact cp_split880_w15)
# =========================================================================
def compile_thumb_section(src_path: Path, extra_flags, base_va: int, limit_va: int, sec_name: str, sym_name: str, extra_syms=""):
    obj = STAGING / f"_tmp_{sym_name}.o"
    ld  = STAGING / f"_tmp_{sym_name}.ld"
    elf = STAGING / f"_tmp_{sym_name}.elf"
    bn  = STAGING / f"_tmp_{sym_name}.bin"
    ld.write_text(f"""ENTRY({sym_name})
cp_ret_rc4k   = 0x004d442d;
cp_ret_aspect = 0x004d4db5;
{extra_syms}
SECTIONS {{
    . = 0x{base_va:08x};
    .text : {{
        KEEP(*({sec_name}))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.ARM.*) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")
    run(cc_thumb + list(extra_flags) + ["-c", str(src_path), "-o", str(obj)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "thumb-freestanding-eabi", "-mcpu=cortex_r5", "-nostdlib",
         f"-Wl,-T,{ld}", "-Wl,--gc-sections", "-Wl,--build-id=none", str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(bn)])
    syms = parse_elf32_check_zero_data(elf.read_bytes(), {sym_name})
    assert syms[sym_name] == base_va, f"Expected {sym_name} @ 0x{base_va:x}, got 0x{syms[sym_name]:x}"
    code = bn.read_bytes()
    padded = code + b"\x00" * ((-len(code)) & 3)
    assert base_va + len(padded) <= limit_va, f"{sym_name} overflowed: 0x{base_va+len(padded):x} > 0x{limit_va:x} ({len(padded)} B)!"
    assert all(b == 0 for b in cp[base_va - BASE : base_va - BASE + len(padded)])
    insns = list(mdt.disasm(code, base_va))
    assert sum(i.size for i in insns) == len(code), f"Capstone decode gap in {sym_name}"
    print(f"  [THUMB] {sym_name:22s}: 0x{base_va:08x}..0x{base_va+len(padded):08x} ({len(padded):3d} B / {limit_va-base_va} B, {len(insns)} insns, 0 B .data/.bss)")
    for p in (obj, ld, elf, bn):
        p.unlink(missing_ok=True)
    return padded


stub_rc4k_mode_a   = compile_thumb_section(_paths.find_file("w15_syncrc_stubs.S"), ["-DBUILD_STANDALONE_MODE_A"], CAVE_RC4K_VA, 0x00c2f4f0, ".text.rc4k_mode_a", "rc4k_mode_a")
stub_aspect_mode_a = compile_thumb_section(_paths.find_file("w15_syncrc_stubs.S"), ["-DBUILD_STANDALONE_MODE_A"], CAVE_ASPECT_VA, CAVE_ASPECT_LIM, ".text.aspect_mode_a", "aspect_mode_a")

stub_rc4k_w15_ntsc   = compile_thumb_section(_paths.find_file("w15_syncrc_stubs.S"), ["-DW15_TARGET_FR=3"], CAVE_RC4K_VA, CAVE_880_VA, ".text.rc4k_w15", "rc4k_w15")
stub_aspect_w15_ntsc = compile_thumb_section(_paths.find_file("w15_syncrc_stubs.S"), ["-DW15_TARGET_FR=3"], CAVE_ASPECT_W15, CAVE_YC_VA, ".text.aspect_w15", "aspect_w15")
stub_rc4k_w15_pal    = compile_thumb_section(_paths.find_file("w15_syncrc_stubs.S"), ["-DW15_TARGET_FR=2"], CAVE_RC4K_VA, CAVE_880_VA, ".text.rc4k_w15", "rc4k_w15")
stub_aspect_w15_pal  = compile_thumb_section(_paths.find_file("w15_syncrc_stubs.S"), ["-DW15_TARGET_FR=2"], CAVE_ASPECT_W15, CAVE_YC_VA, ".text.aspect_w15", "aspect_w15")
stub_split880_w15    = compile_thumb_section(_paths.find_file("cp_split880_w15_stub.c"), [], CAVE_880_VA, CAVE_880_LIMIT, ".text.cp_split880_c", "cp_split880_w15_entry")


# Reuse verified Wave 14 yc_pool, sync_rc_hd, scaler_4u helpers for og_multi_cp_w15
def build_yc_pool_multi(base_va: int, target_fr: int) -> bytes:
    big_va, stock_va = base_va + 0x38, base_va + 0x40
    code = (
        enc_t32(0xf8db, 0x14f4) + enc_t16(0x2900 | target_fr) + enc_bcond_t1(1, base_va + 0x06, stock_va) +
        enc_t16(0x9a02) + enc_t16(0x68d2) + enc_t32(0xf8d2, 0x2b98) + enc_t32(0xf002, 0x0207) +
        enc_t16(0x2a02) + enc_bcond_t1(0, base_va + 0x16, stock_va) +
        enc_t16(0x2a04) + enc_bcond_t1(0, base_va + 0x1a, stock_va) +
        enc_t16(0x2a06) + enc_bcond_t1(0, base_va + 0x1e, stock_va) +
        enc_movw_t3(2, MODE_REG_VA & 0xffff) + enc_movt_t1(2, MODE_REG_VA >> 16) +
        enc_t16(0x6811) + enc_movw_t3(2, 0x0002) + enc_movt_t1(2, 0x4f47) +
        enc_t16(0x1a89) + enc_t16(0x2902) + enc_bcond_t1(8, base_va + 0x36, stock_va) +
        enc_movw_t3(1, 0x043f) + enc_b_w_t4(base_va + 0x3c, 0x004be730) +
        enc_movw_t3(1, 0x02d9) + enc_b_w_t4(base_va + 0x44, 0x004be730)
    )
    assert len(code) == 72
    return code


def build_sync_rc_hd_multi(base_va: int, target_fr: int) -> bytes:
    og_va, stock_va = base_va + 0x40, base_va + 0x4c
    code = (
        enc_t32(0xf8d6, 0x0088) + enc_t16(0x2800 | target_fr) + enc_bcond_t1(1, base_va + 0x06, stock_va) +
        enc_t32(0xf8d8, 0x100c) + enc_t32(0xf8d1, 0x0b98) + enc_t32(0xf000, 0x0007) +
        enc_t16(0x2802) + enc_bcond_t1(0, base_va + 0x16, stock_va) +
        enc_t16(0x2804) + enc_bcond_t1(0, base_va + 0x1a, stock_va) +
        enc_t16(0x2806) + enc_bcond_t1(0, base_va + 0x1e, stock_va) +
        enc_movw_t3(1, MODE_REG_VA & 0xffff) + enc_movt_t1(1, MODE_REG_VA >> 16) +
        enc_t16(0x6808) + enc_t16(0x2800) + enc_bcond_t1(0, base_va + 0x2c, og_va) +
        enc_movw_t3(1, 0x0001) + enc_movt_t1(1, 0x4f47) +
        enc_t16(0x4288) + enc_bcond_t1(0, base_va + 0x38, og_va) +
        enc_t16(0x3101) + enc_t16(0x4288) + enc_bcond_t1(1, base_va + 0x3e, stock_va) +
        enc_movw_t3(0, 1920) + enc_movt_t1(0, 1280) + enc_b_w_t4(base_va + 0x48, 0x004d442c) +
        enc_movw_t3(0, 1920) + enc_movt_t1(0, 1080) + enc_b_w_t4(base_va + 0x54, 0x004d442c)
    )
    assert len(code) == 88
    return code


def build_scaler_4u_multi(base_va: int) -> bytes:
    code = (
        enc_movw_t3(2, MODE_REG_VA & 0xffff) + enc_movt_t1(2, MODE_REG_VA >> 16) +
        enc_t16(0x6812) + enc_movw_t3(3, 0x0002) + enc_movt_t1(3, 0x4f47) +
        enc_t16(0x1ad2) + enc_t16(0x2a02) + enc_t16(0xbf98) + enc_t16(0x2104) +
        enc_b_w_t4(base_va + 0x1a, 0x004c0e2e) + enc_t16(0xbf00)
    )
    assert len(code) == 32
    return code


def diff_words(va0: int, orig: bytes, mod: bytes):
    assert (va0 & 3) == 0 and (len(orig) & 3) == 0 and len(orig) == len(mod)
    out = []
    for off in range(0, len(orig), 4):
        ow, nw = orig[off:off+4], mod[off:off+4]
        if ow != nw:
            va = va0 + off
            assert cp[va - BASE : va - BASE + 4] == ow
            out.append((va, ow, nw))
    return out


def append_cave_words(words, base_va: int, blob: bytes):
    assert (base_va & 3) == 0 and (len(blob) & 3) == 0
    for off in range(0, len(blob), 4):
        nw = blob[off:off+4]
        if nw != b"\x00\x00\x00\x00":
            va = base_va + off
            assert cp[va - BASE : va - BASE + 4] == b"\x00\x00\x00\x00", f"Cave 0x{va:x} not zero!"
            words.append((va, b"\x00\x00\x00\x00", nw))


def emit_cp_so(design: str, label: str, words, guards, extra_meta=None):
    seen = set()
    for va, _, _ in words:
        assert va not in seen, f"Duplicate write @ 0x{va:x}"
        seen.add(va)
    for ga, gb in guards:
        for va, _, _ in words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:x} overlaps write 0x{va:x}"

    lines = [
        f"/* Generated by build_mode_a_and_og_w15.py: {design} ({label}). */",
        f'#define WORDS_DESIGN "{design}"',
        "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
        "static const struct ram_word ram_words[] = {",
    ]
    for va, ob, nb in words:
        lines.append(f"    {{ 0x{va:08x}, {{ {hx(ob)} }}, {{ {hx(nb)} }} }},")
    lines.append("};")
    lines.append("struct ram_guard { u32 address; u32 len; u8 bytes[16]; };")
    lines.append("static const struct ram_guard ram_guards[] = {")
    for ga, gb in guards:
        lines.append(f"    {{ 0x{ga:08x}, {len(gb)}, {{ {fmt16(gb)} }} }},")
    lines.append("};")
    hdr = STAGING / f"expected_words_{design}.h"
    hdr.write_text("\n".join(lines) + "\n", encoding="utf8")

    des = {
        "design": design, "build": "a7c2_201", "title": label, "kind": "ram_words",
        "artifact": "cpapp-b.bin, RAM only", "generated_by": "build_mode_a_and_og_w15.py",
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in words],
        "guards": [{"ram_address": f"0x{ga:x}", "bytes": gb.hex()} for ga, gb in guards],
    }
    if extra_meta:
        des.update(extra_meta)
    (STAGING / f"{design}.json").write_text(json.dumps(des, indent=1) + "\n", encoding="utf8")

    hdr_path = hdr.as_posix()
    out = {}
    for lv in (16, 17):
        so = STAGING / f"libJit_c2_level{lv}_{design}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="{hdr_path}"',
                     str(HELPER / "readcheck.c"), str(SENCORE), "-o", str(so)])
        data = so.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        assert len(data) <= 65520, f"{so.name} exceeded 65520 B: {len(data)} B!"
        print(f"  BUILT {so.name}: {len(data):5d} B ({len(words)} words, {len(guards)} guards) SHA256={sha}")
        out[lv] = (sha, len(data))
    return out


# =========================================================================
# 4. Build Mode A Standalone CP (highfps_scope_cp_c2_v1) + Wave 15 og_multi CP (NTSC + PAL)
# =========================================================================
print("\n=== Building CP Modules (Level 16/17) ===")
# 4a. Standalone Mode A CP (0 sensor/CamCore edits; 0 overlap with 0x00c2f5c0..0x00c2fd4f, evffill, xpan_cp)
w_ma = []
append_cave_words(w_ma, CAVE_RC4K_VA,   stub_rc4k_mode_a)
append_cave_words(w_ma, CAVE_ASPECT_VA, stub_aspect_mode_a)
w_ma.extend(diff_words(0x4d43b0, cp[0x4d43b0 - BASE : 0x4d43bc - BASE], enc_b_w_t4(0x4d43b0, CAVE_RC4K_VA) + enc_t16(0xbf00) * 4))
w_ma.append((0x4d4db0, cp[0x4d4db0 - BASE : 0x4d4db4 - BASE], enc_b_w_t4(0x4d4db0, CAVE_ASPECT_VA)))
g_ma = [
    (0x004d43a0, cp[0x4d43a0 - BASE : 0x4d43b0 - BASE]),
    (0x004d43bc, cp[0x4d43bc - BASE : 0x4d43cc - BASE]),
    (0x004d442c, cp[0x4d442c - BASE : 0x4d443c - BASE]),
    (0x004d4da0, cp[0x4d4da0 - BASE : 0x4d4db0 - BASE]),
    (0x004d4db4, cp[0x4d4db4 - BASE : 0x4d4dc4 - BASE]),
    (CAVE_GUARD_VA, b"\x00" * 16),
]
pins = {}
pins["highfps_scope_cp_c2_v1"] = emit_cp_so(
    "highfps_scope_cp_c2_v1",
    "Wave 15 Mode A (100%-SAFE GO): 4K 2.4:1 (3840x1600) @ 50p/60p CP SyncRCCalc (0 sensor/CamCore edits, centered 12:5 crop, S&Q/TL safe)",
    w_ma, g_ma, {"mode": "ModeA_Standalone", "rx_cave_free": "0x00c2f5c0..0x00c2fd4f"}
)

# 4b. Wave 15 Unified og_multi CP (NTSC & PAL)
def build_og_multi_cp_w15(design: str, target_fr: int, unshare_880: bool, label: str):
    w = []
    # DMM pool row 241: 0x446 -> 0x43f (5.7K/6.9K 24p/25p)
    w.append((0x025b8674, bytes.fromhex("70a65b02"), bytes.fromhex("48a75b02")))
    w.append((0x025b8670, bytes.fromhex("46040000"), bytes.fromhex("3f040000")))
    # Caves FIRST
    append_cave_words(w, CAVE_RC4K_VA,   stub_rc4k_w15_ntsc if target_fr == 3 else stub_rc4k_w15_pal)
    if unshare_880:
        append_cave_words(w, LZSS_DATA_VA, lzss_padded)
        append_cave_words(w, CAVE_880_VA,  stub_split880_w15)
    append_cave_words(w, CAVE_YC_VA,      build_yc_pool_multi(CAVE_YC_VA, target_fr))
    append_cave_words(w, CAVE_RCHD_VA,    build_sync_rc_hd_multi(CAVE_RCHD_VA, target_fr))
    append_cave_words(w, CAVE_SCALER_VA,  build_scaler_4u_multi(CAVE_SCALER_VA))
    append_cave_words(w, CAVE_ASPECT_W15, stub_aspect_w15_ntsc if target_fr == 3 else stub_aspect_w15_pal)
    # Branch hooks LAST
    va_sc = 0x4c0e14
    orig_sc = cp[va_sc - BASE : va_sc - BASE + 0x1c]
    buf_sc = bytearray(orig_sc)
    buf_sc[0:26] = (
        enc_t16(0x2801) + enc_bcond_t1(1, 0x4c0e16, 0x4c0e2e) +
        enc_t16(0x2e03) + enc_bcond_t1(1, 0x4c0e1a, 0x4c0e2e) +
        enc_t16(0x2d00 | target_fr) + enc_bcond_t1(1, 0x4c0e1e, 0x4c0e2e) +
        enc_b_w_t4(0x4c0e20, CAVE_SCALER_VA) + enc_t16(0xbf00) * 5
    )
    w.extend(diff_words(va_sc, orig_sc, bytes(buf_sc)))
    w.extend(diff_words(0x4d43b0, cp[0x4d43b0 - BASE : 0x4d43bc - BASE], enc_b_w_t4(0x4d43b0, CAVE_RC4K_VA) + enc_t16(0xbf00) * 4))
    w.extend(diff_words(0x4d43cc, cp[0x4d43cc - BASE : 0x4d43d8 - BASE], enc_b_w_t4(0x4d43cc, CAVE_RCHD_VA) + enc_t16(0xbf00) * 4))
    w.append((0x4be72c, cp[0x4be72c - BASE : 0x4be730 - BASE], enc_b_w_t4(0x4be72c, CAVE_YC_VA)))
    w.append((0x4d4db0, cp[0x4d4db0 - BASE : 0x4d4db4 - BASE], enc_b_w_t4(0x4d4db0, CAVE_ASPECT_W15)))
    if unshare_880:
        w.append((0x273220, cp[0x273220 - BASE : 0x273224 - BASE], enc_b_w_t4(0x273220, CAVE_880_VA)))

    g = [
        (0x01a531c0, bytes.fromhex("000f70083e040000000f7008d9020000")),
        # Issue #18: 0x01a533b4 (BKID 0x00030072 + 0x10) is per-body persistent NVRAM and is neither read nor written
        # here (its sole firmware reader 0x004c0e14..0x004c0e2d is overwritten and bracketed by 0x004c0e04 & 0x004c0e30).
        (0x025b8668, bytes.fromhex("4504000068a65b02")),
        (0x025b8748, bytes.fromhex("9804000048a75b02")),
        (0x025ba748, bytes.fromhex("f2050000ffffffff")),
        (0x004d4374, cp[0x4d4374 - BASE : 0x4d4384 - BASE]),
        (0x004d43a0, cp[0x4d43a0 - BASE : 0x4d43b0 - BASE]),
        (0x004d43bc, cp[0x4d43bc - BASE : 0x4d43cc - BASE]),
        (0x004d43d8, cp[0x4d43d8 - BASE : 0x4d43e8 - BASE]),
        (0x004d442c, cp[0x4d442c - BASE : 0x4d443c - BASE]),
        (0x004d4da0, cp[0x4d4da0 - BASE : 0x4d4db0 - BASE]),
        (0x004d4db4, cp[0x4d4db4 - BASE : 0x4d4dc4 - BASE]),
        (0x004be71c, cp[0x4be71c - BASE : 0x4be72c - BASE]),
        (0x004be730, cp[0x4be730 - BASE : 0x4be738 - BASE]),
        (0x004c0e04, cp[0x4c0e04 - BASE : 0x4c0e14 - BASE]),
        (0x004c0e30, cp[0x4c0e30 - BASE : 0x4c0e40 - BASE]),
        (0x001157c0, b"\x00" * 16),
        (CAVE_GUARD_VA, b"\x00" * 16),
    ]
    if unshare_880:
        g.extend([
            (0x00273210, cp[0x273210 - BASE : 0x273220 - BASE]),
            (0x00273224, cp[0x273224 - BASE : 0x273234 - BASE]),
            (0x00113ff0, b"\x00" * 16),
            (0x00116810, b"\x00" * 16),
        ])
    return emit_cp_so(design, label, w, g, {
        "mode_register": f"0x{MODE_REG_VA:08x}", "w15_ff60p_register": f"0x{W15_FF60P_VA:08x}",
        "target_fr": target_fr, "unshare_880": unshare_880,
        "rx_cave_free": "0x00c2f5c0..0x00c2fd4f (1936 B)"
    })


pins["og_multi_cp_w15_c2_v1"] = build_og_multi_cp_w15(
    "og_multi_cp_w15_c2_v1", 3, True,
    "Wave 15 NTSC Unified 6-Mode CP + High-FPS 60p Mode A/C + Relocated 0x880 LZSS (frees 0x00c2f5c0..0x00c2fd4f!)"
)
pins["og_multi_cp_pal_w15_c2_v1"] = build_og_multi_cp_w15(
    "og_multi_cp_pal_w15_c2_v1", 2, False,
    "Wave 15 PAL Unified 6-Mode CP + High-FPS 50p Mode A/B/C (0x00c2f5c0..0x00c2fd4f 100% free!)"
)


# =========================================================================
# 5. Collect av-cam.bin 4K 50p/60p non-S&Q profiles (exact verification!)
# =========================================================================
def collect_av_highfps_4k_writes(f8_allowed, target_h: int, bump_hevc_l52: bool = False):
    """Collect ALL unique non-S&Q 4K 50p (f8=1) / 60p (f8=0) av-cam.bin writes for target_h (1600 or 2560)."""
    prof_by_key = {}
    for poff in range(0x3a901c, 0x3d501c, 0x100):
        if poff + 0x100 > len(av):
            break
        k = struct.unpack_from("<I", av, poff + 0x20)[0]
        w, h = struct.unpack_from("<HH", av, poff + 0x04)
        if k and w in (1280, 1920, 3840, 4096):
            prof_by_key[k] = poff

    # Cross-check zero sharing with S&Q/Proxy/24p/25p/30p/100p/120p!
    other_keys = set()
    target_descs = []
    D0 = 0x39188c
    for idx in range(700):
        base = D0 + idx * 0x90
        if base + 0x90 > len(av):
            break
        w, h = struct.unpack_from("<HH", av, base + 0x7e)
        f0, f4, f8 = struct.unpack_from("<III", av, base)
        key = struct.unpack_from("<I", av, base + 0x28)[0]
        if key == 0:
            continue
        if w == 3840 and h == 2160 and f0 in (0x04, 0x0e, 0x18) and f4 == 0 and f8 in f8_allowed:
            target_descs.append((base, f0, f8, key))
        else:
            other_keys.add(key)

    writes = []
    seen_profs = set()
    for base, f0, f8, key in target_descs:
        assert key not in other_keys, f"Profile key {key} shared with non-target descriptor!"
        poff = prof_by_key[key]
        assert poff not in seen_profs, f"Duplicate profile @ 0x{poff:x}"
        seen_profs.add(poff)
        assert av[base + 0x80 : base + 0x82] == struct.pack("<H", 2160)
        writes.append((base + 0x80, struct.pack("<H", 2160), struct.pack("<H", target_h)))
        assert av[poff + 0x06 : poff + 0x08] == struct.pack("<H", 2160)
        writes.append((poff + 0x06, struct.pack("<H", 2160), struct.pack("<H", target_h)))
        assert av[poff + 0x38 : poff + 0x3c] == struct.pack("<I", 2160)
        writes.append((poff + 0x38, struct.pack("<I", 2160), struct.pack("<I", target_h)))
        u38_s, uc_s = struct.unpack_from("<II", av, base + 0x38)
        core_s, esr_s = struct.unpack_from("<HH", av, base + 0x78)
        p56_s = struct.unpack_from("<H", av, poff + 0x56)[0]
        if target_h == 2560 and f0 in (0x04, 0x0e):
            # Wave 21.2 2CORE_ESRAM_SPEED (3840x2560 > 8.85 MP CORE0 ceiling!)
            assert (u38_s, uc_s, core_s, esr_s, p56_s) == (0, 1, 0, 1, 0)
            writes.append((base + 0x38, struct.pack("<II", 0, 1), struct.pack("<II", 2, 6)))
            writes.append((base + 0x78, struct.pack("<H", 0), struct.pack("<H", 2)))
            writes.append((poff + 0x56, struct.pack("<H", 0), struct.pack("<H", 1280)))
        if f0 == 0x18:
            # XAVC S-I verified half-height @ +0x56 (stock 1072 -> 800 for 1600, 1280 for 2560)
            assert p56_s == 1072, f"Unexpected SI +0x56 @ 0x{poff:x}"
            writes.append((poff + 0x56, struct.pack("<H", 1072), struct.pack("<H", target_h // 2)))
            if target_h == 2560 and core_s == 0:
                assert (u38_s, uc_s, core_s, esr_s) == (0, 3, 0, 0)
                writes.append((base + 0x38, struct.pack("<II", 0, 3), struct.pack("<II", 2, 7)))
                writes.append((base + 0x78, struct.pack("<H", 0), struct.pack("<H", 2)))
        if f0 in (0x04, 0x18):
            assert av[poff + 0x90 : poff + 0x92] == struct.pack("<H", 2160)
            writes.append((poff + 0x90, struct.pack("<H", 2160), struct.pack("<H", target_h)))
            if target_h == 2560:
                assert av[poff + 0xa7] == 0x34
                writes.append((poff + 0xa7, b"\x34", b"\x3c"))  # AVC Level 6.0
        if f0 == 0x0e:
            assert av[poff + 0x8c : poff + 0x8e] == struct.pack("<H", 2160)
            writes.append((poff + 0x8c, struct.pack("<H", 2160), struct.pack("<H", target_h)))
            if target_h == 2560:
                # Wave 42 CRITICAL IMOLA2 VCD MultiBuf fix (User Reports #39 & #50):
                # At 3840x2560 HEVC (n_tiles=2400), PredMode=3 (n=11) overflows DMM 0x0477 (0x00d90000):
                #   10b=0x00e98000 (+1.02 MiB OVERFLOW), 8b=0x01038000 (+2.66 MiB OVERFLOW) -> dyn_pool_mng err 0x3000!
                # PredMode=1 / poff+0x91=1 / M=1 (matching stock 60p PredMode=1 HEVC 0x3cf01c..0x3cf51c & ff60p_menu)
                # + GopStrFlags 0x80->0x00, +0xcc 0x01->0x00 + HEVC L6.0 (0xB4) drops MultiBuf to 0x00950000/0x00a58000!
                assert av[base + 0x85] == 4 and av[poff + 0x91] == 4 and av[poff + 0x97] == 4
                assert av[poff + 0xc8] == 0x80 and av[poff + 0xcc] == 0x01
                writes.append((base + 0x85, b"\x04", b"\x01"))
                writes.append((poff + 0x91, b"\x04", b"\x01"))
                writes.append((poff + 0x97, b"\x04", b"\x01"))
                writes.append((poff + 0xc8, b"\x80", b"\x00"))
                writes.append((poff + 0xcc, b"\x01", b"\x00"))
                lv = av[poff + 0x9e]
                assert lv == 0x99
                writes.append((poff + 0x9e, b"\x99", b"\xb4"))
            elif bump_hevc_l52:
                lv = av[poff + 0x9e]
                if lv < 0x9c:
                    writes.append((poff + 0x9e, bytes([lv]), b"\x9c"))

    if target_h == 2560:
        for pidx in (651, 653, 661, 663):
            pbase = D0 + pidx * 0x90
            pf0, pf4, pf8 = struct.unpack_from("<III", av, pbase)
            puc = struct.unpack_from("<I", av, pbase + 0x3c)[0]
            pcomp = struct.unpack_from("<8I", av, pbase + 0x40)
            assert pf0 == 0x13 and pf4 == 0 and pf8 in (0, 1) and puc == 5 and pcomp == (1, 0, 3, 2, 10, 10, 10, 256)
            writes.append((pbase + 0x50, struct.pack("<I", 10), struct.pack("<I", 6)))

    expected_n = 18 * len(f8_allowed)
    assert len(target_descs) == expected_n, f"Expected {expected_n} 4K 50p/60p descriptors, got {len(target_descs)}"
    return writes, len(target_descs)


def collect_av_w14_og_multi():
    """Wave 32 og_multi_file av-cam.bin writes: Mode 1 4K 3:2 (2CORE + AVC/HEVC L6.0 + HEVC secondary compat) + 1080p 3:2 + 4K Pro Bitrate."""
    d_hs = json.loads((DESIGNS / "ogfile2560_hs_s_c2_v2.json").read_text(encoding="utf8"))
    d_si = json.loads((DESIGNS / "ogfilesi2560_c2_v1.json").read_text(encoding="utf8"))
    writes = []
    touched_4k_profs = set()
    touched_4k_descs = set()
    for src in (d_hs, d_si):
        for p in src["patches"]:
            if p.get("binary") == "av-cam.bin":
                fo = int(p["file_off"], 16)
                old_b, new_b = bytes.fromhex(p["old"]), bytes.fromhex(p["new"])
                assert av[fo : fo + len(old_b)] == old_b
                writes.append((fo, old_b, new_b))
                if 0x3a9c1c <= fo < 0x3d501c:
                    touched_4k_profs.add(((fo - 0x3a901c) // 0x100) * 0x100 + 0x3a901c)
                elif 0x39188c <= fo < 0x3a9c1c:
                    touched_4k_descs.add(0x39188c + ((fo - 0x39188c) // 0x90) * 0x90)
    assert len(touched_4k_profs) == 33 and len(touched_4k_descs) == 33
    for poff in sorted(touched_4k_profs):
        k = struct.unpack_from("<I", av, poff)[0]
        if k in (0x04, 0x18):
            assert av[poff + 0x90 : poff + 0x92] == struct.pack("<H", 2160)
            writes.append((poff + 0x90, struct.pack("<H", 2160), struct.pack("<H", 2560)))
    writes.append((0x38f734, struct.pack("<III", 7680, 4320, 4), struct.pack("<III", 1920, 1280, 26)))

    prof_by_key = {}
    for poff in range(0x3a9c1c, 0x3d501c, 0x100):
        if poff + 0x100 > len(av): break
        k = struct.unpack_from("<I", av, poff + 0x20)[0]
        w, h = struct.unpack_from("<HH", av, poff + 0x04)
        if k and w in (1280, 1920, 3840, 4096):
            prof_by_key[k] = poff

    # Wave 32 CRITICAL 4K 3:2 (3840x2560) 24p/25p Imola2 VCD fix:
    #   3840x2560 = 9,830,400 px (38,400 MBs) exceeds BOTH av-cam.bin:0x21ac4c CORE0 ceiling (8,847,360 px)
    #   AND AVC L5.1 MaxFS (36,864) / HEVC L5.0-L5.2 MaxLumaPS (8,912,896)!
    #   Upgrade all 29 Long-GOP 24p/25p descriptors to 2CORE_ESRAM_SPEED (+0x38=(2,6), +0x78=2, prof+0x56=1280),
    #   all 21 AVC/S-I profiles to Level 6.0 (0x3c), and all 12 HEVC profiles to Level 6.0 (0xb4).
    #   Wave 42: HEVC PredMode 3->1 / M 3->1 keeps BOTH LD (0x0258a000 <= 0x03070000) AND MultiBuf (0x00950000/0x00a58000 <= 0x00d90000) safe!
    n_lg, n_si, n_hevc, n_avc = 0, 0, 0, 0
    for base in sorted(touched_4k_descs):
        f0, f4, f8 = struct.unpack_from("<III", av, base)
        key = struct.unpack_from("<I", av, base + 0x28)[0]
        poff = prof_by_key[key]
        assert poff in touched_4k_profs and f4 == 0 and f8 in (3, 5)
        u38, uc = struct.unpack_from("<II", av, base + 0x38)
        core, esr = struct.unpack_from("<HH", av, base + 0x78)
        p56 = struct.unpack_from("<H", av, poff + 0x56)[0]
        if f0 in (0x04, 0x0e):
            assert (u38, uc, core, esr, p56) == (0, 1, 0, 1, 0), f"Unexpected 24p/25p LG @ 0x{base:x}"
            writes.append((base + 0x38, struct.pack("<II", 0, 1), struct.pack("<II", 2, 6)))
            writes.append((base + 0x78, struct.pack("<H", 0), struct.pack("<H", 2)))
            writes.append((poff + 0x56, struct.pack("<H", 0), struct.pack("<H", 1280)))
            n_lg += 1
        else:
            assert f0 == 0x18 and (u38, core, esr, p56) == (2, 2, 0, 1072) and uc in (7, 8)
            n_si += 1
        if f0 == 0x0e:
            assert av[poff + 0x9e] == 0x96 and av[base + 0x85] == 3 and av[poff + 0x97] == 3
            assert av[poff + 0xc8] == 0 and av[poff + 0xcc] == 0
            # Wave 42 CRITICAL IMOLA2 VCD MultiBuf fix (User Reports #39 & #50; cold-boot L19 apply t=0):
            # At 3840x2560 HEVC (n_tiles=2400), PredMode=3 overflows DMM 0x0477 (0x00d90000): 0x00e98000 (10b) /
            # 0x01038000 (8b) -> err 0x3000 freeze on first Movie REC! PredMode=1 / M=1 (matching live-silicon-proven
            # 5.7K Mode 2 & og_menu) -> 0x00950000 (10b, +4.25 MiB) / 0x00a58000 (8b, +3.22 MiB) <= 0x00d90000!
            writes.append((base + 0x85, b"\x03", b"\x01"))
            writes.append((poff + 0x97, b"\x03", b"\x01"))
            writes.append((poff + 0x9e, b"\x96", b"\xb4"))
            n_hevc += 1
        else:
            assert av[poff + 0xa7] == 0x33
            writes.append((poff + 0xa7, b"\x33", b"\x3c"))
            n_avc += 1
    assert (n_lg, n_si, n_hevc, n_avc) == (29, 4, 12, 21), (n_lg, n_si, n_hevc, n_avc)

    # 24p/25p HEVC secondary-channel 2CORE_ESRAM_SPEED compat (idx 657, 659, 667, 669; mirrors Wave 21.2 50p/60p fix):
    for pidx in (657, 659, 667, 669):
        pbase = 0x39188c + pidx * 0x90
        pf0, pf4, pf8 = struct.unpack_from("<III", av, pbase)
        puc = struct.unpack_from("<I", av, pbase + 0x3c)[0]
        pcomp = struct.unpack_from("<8I", av, pbase + 0x40)
        assert pf0 == 0x13 and pf4 == 0 and pf8 in (3, 5) and puc == 5 and pcomp == (1, 0, 3, 2, 10, 10, 10, 256)
        writes.append((pbase + 0x50, struct.pack("<I", 10), struct.pack("<I", 6)))

    for idx in range(700):
        base = 0x39188c + idx * 0x90
        if base + 0x90 > len(av): break
        w, h = struct.unpack_from("<HH", av, base + 0x7e)
        if w != 1920 or h != 1080: continue
        f0, f4, f8 = struct.unpack_from("<III", av, base)
        if f0 not in (0x04, 0x18) or f4 != 0 or f8 not in (3, 5): continue
        poff = prof_by_key[struct.unpack_from("<I", av, base + 0x28)[0]]
        writes.append((base + 0x80, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        writes.append((poff + 0x06, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        writes.append((poff + 0x38, struct.pack("<I", 1080), struct.pack("<I", 1280)))
        if f0 == 0x18:
            writes.append((poff + 0x56, struct.pack("<H", 544), struct.pack("<H", 640)))
        writes.append((poff + 0x90, struct.pack("<H", 1080), struct.pack("<H", 1280)))
        writes.append((poff + 0xa7, av[poff + 0xa7 : poff + 0xa8], b"\x33"))

    REF_HEVC_200M   = av[0x3c581c + 0xac : 0x3c581c + 0xc4]
    REF_HEVC_280M   = av[0x3c691c + 0xac : 0x3c691c + 0xc4]
    REF_AVC_200M    = av[0x3ae71c + 0xb0 : 0x3ae71c + 0xc8]
    REF_AVC_200M_F8 = av[0x3ae71c + 0xf8 : 0x3ae71c + 0xfc]
    REF_AVC_150M    = av[0x3a9e1c + 0xb0 : 0x3a9e1c + 0xc8]
    for poff, want_lv in [(0x3c331c, b"\x99"), (0x3c341c, b"\x9c"), (0x3c351c, b"\x9c"), (0x3c481c, b"\x99"), (0x3c491c, b"\x99")]:
        if poff not in touched_4k_profs:
            writes.append((poff + 0x9e, b"\x96", want_lv))
        writes.append((poff + 0xac, av[poff + 0xac : poff + 0xbc], REF_HEVC_200M[:16]))
        writes.append((poff + 0xbc, av[poff + 0xbc : poff + 0xc4], REF_HEVC_200M[16:24]))
    for poff in (0x3c581c, 0x3c591c, 0x3c5f1c, 0x3c601c):
        writes.append((poff + 0x9e, b"\x99", b"\x9c"))
        writes.append((poff + 0xac, av[poff + 0xac : poff + 0xbc], REF_HEVC_280M[:16]))
        writes.append((poff + 0xbc, av[poff + 0xbc : poff + 0xc4], REF_HEVC_280M[16:24]))
    for poff in (0x3ab51c, 0x3ac31c, 0x3ac41c, 0x3b271c, 0x3b281c):
        writes.append((poff + 0xb0, av[poff + 0xb0 : poff + 0xc0], REF_AVC_200M[:16]))
        writes.append((poff + 0xc0, av[poff + 0xc0 : poff + 0xc8], REF_AVC_200M[16:24]))
        writes.append((poff + 0xf8, struct.pack("<I", 0x1805), REF_AVC_200M_F8))
    for poff in (0x3a9f1c, 0x3aa01c, 0x3aa11c):
        writes.append((poff + 0xb0, av[poff + 0xb0 : poff + 0xc0], REF_AVC_150M[:16]))
        writes.append((poff + 0xc0, av[poff + 0xc0 : poff + 0xc8], REF_AVC_150M[16:24]))
    assert len(writes) == 251 + 29 * 3 + 33 + 12 * 2 + 4 - 4, f"Unexpected write count: {len(writes)}"
    # Build-time Imola2 VCD MultiBuf proof (vcd_firmware_imola2.bin:0x800663f4 + DmmCfg 0x0477=0x00d90000):
    def _vcd_multibuf(w: int, h: int, pred_mode: int, is_8bit: int) -> int:
        n_tiles = (w // 64) * (h // 64)
        mb_h = h // 16
        s3 = n_tiles << 9
        s1 = n_tiles << (7 if is_8bit else 6)
        n_buf = 11 if pred_mode == 3 else (7 if pred_mode == 1 else 15)
        raw = s3 * n_buf + s1 * n_buf + (mb_h << 8) * 2
        return (raw + 0x7FFF) & ~0x7FFF
    assert _vcd_multibuf(3840, 2560, 3, 0) == 0x00E98000 > 0x00D90000
    assert _vcd_multibuf(3840, 2560, 3, 1) == 0x01038000 > 0x00D90000
    assert _vcd_multibuf(3840, 2560, 1, 0) == 0x00950000 <= 0x00D90000
    assert _vcd_multibuf(3840, 2560, 1, 1) == 0x00A58000 <= 0x00D90000
    return writes


def finalize_av_entries(writes, guards):
    dedup = {}
    for fo, ob, nb in writes:
        if fo in dedup:
            assert dedup[fo] == (ob, nb), f"Conflicting av-cam write @ 0x{fo:x}: {dedup[fo]} vs {(ob, nb)}"
        else:
            dedup[fo] = (ob, nb)
    writes = sorted(((fo, ob, nb) for fo, (ob, nb) in dedup.items()), key=lambda x: x[0])
    for (a, oa, na), (b, _, _) in zip(writes, writes[1:]):
        assert av[a : a + len(oa)] == oa, f"Stock av-cam mismatch @ 0x{a:x}"
        assert oa != na
        assert a + len(oa) <= b, f"av-cam write overlap: 0x{a:x}+{len(oa)} vs 0x{b:x}"
    all_av = [(fo, len(gb), 0, gb, b"") for fo, gb in guards] + [(fo, len(ob), 1, ob, nb) for fo, ob, nb in writes]
    all_av.sort(key=lambda x: x[0])
    for (a, la, _, _, _), (b, _, _, _, _) in zip(all_av, all_av[1:]):
        assert a + la <= b, f"av-cam site overlap: 0x{a:x}+{la} vs 0x{b:x}"
    first_pg = all_av[0][0] & ~0xfff
    last_end = (all_av[-1][0] + all_av[-1][1] + 0xfff) & ~0xfff
    return all_av, first_pg, last_end - first_pg


def emit_mp_so(design: str, label: str, av_entries, av_first, av_bytes, lm_entries, des_meta):
    for i in range(len(lm_entries)):
        a, la, ka, _, _ = lm_entries[i]
        for j in range(i + 1, len(lm_entries)):
            b, lb, kb, _, _ = lm_entries[j]
            if ka == 0 and kb == 0: continue
            assert not (a < b + lb and b < a + la), f"lm overlap: 0x{a:x}+{la} vs 0x{b:x}+{lb}"

    mp_max = ((max(len(av_entries), len(lm_entries)) + 15) // 16) * 16
    lines = [
        f"/* Generated by build_mode_a_and_og_w15.py: {design} ({label}). */",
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
        lines.append(f"    {{ 0x{fo:x}, {ln}, {k}, {{ {fmt16(sb)} }}, {{ {fmt16(cb)} }} }},")
    lines.append("};")
    lines.append("static const struct mp_site mp_lm[] = {")
    for va, ln, k, sb, cb in lm_entries:
        lines.append(f"    {{ 0x{va:x}, {ln}, {k}, {{ {fmt16(sb)} }}, {{ {fmt16(cb)} }} }},")
    lines.append("};")
    (STAGING / f"expected_mp_{design}.h").write_text("\n".join(lines) + "\n", encoding="utf8")
    (STAGING / f"{design}.json").write_text(json.dumps(des_meta, indent=2) + "\n", encoding="utf8")

    mp_hdr_path = (STAGING / f"expected_mp_{design}.h").as_posix()
    out = {}
    for lv in (19, 20):
        so = STAGING / f"libJit_c2_level{lv}_{design}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DMP_H="{mp_hdr_path}"',
                     "-DAVCAM_PHYS=0x401000000UL", str(HELPER / "readcheck.c"), "-o", str(so)])
        data = so.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        assert len(data) <= 65520, f"{so.name} exceeded 65520 B: {len(data)} B!"
        print(f"  BUILT {so.name}: {len(data):5d} B (av={len(av_entries)}, lm={len(lm_entries)}) SHA256={sha}")
        out[lv] = (sha, len(data))
    return out


# =========================================================================
# 6. Build Standalone Mode A File (1600) & Mode C 3:2 OG 60p File (2560)
# =========================================================================
print("\n=== Building Standalone Mode A & Mode C 3:2 OG 60p File Modules (Level 19/20) ===")
def build_standalone_highfps_file(design: str, target_h: int, bump_l52: bool, label: str):
    ld_f = STAGING / f"_tmp_{design}.ld"
    res_o = STAGING / f"_tmp_{design}_res.o"
    tr_o  = STAGING / f"_tmp_{design}_tr.o"
    elf_f = STAGING / f"_tmp_{design}.elf"
    bin_f = STAGING / f"_tmp_{design}.bin"
    ld_f.write_text(f"""ENTRY(hf_tramp_enc1)
libmpr_ret_enc1    = 0x0d2ccc;
libmpr_ret_enc2    = 0x0d2fac;
libmpr_ret_track   = 0x21f2fc;
SECTIONS {{
    . = 0x{MPR_CAVE_BASE:06x};
    .text : {{
        KEEP(*(.text.hf_tramp_enc1))
        KEEP(*(.text.hf_tramp_enc2))
        KEEP(*(.text.hf_tramp_track))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")
    run(cc_a64_cave + [f"-DHIGHFPS_H={target_h}u", "-c", str(_paths.find_file("highfps_scope_resolver_v1.c")), "-o", str(res_o)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", f"-DHIGHFPS_H={target_h}",
         "-c", str(_paths.find_file("highfps_scope_tramps_v1.S")), "-o", str(tr_o)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
         f"-Wl,-T,{ld_f}", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
         str(tr_o), str(res_o), "-o", str(elf_f)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_f), str(bin_f)])

    syms = parse_elf64_syms_and_check_zero_data(elf_f.read_bytes(), {"hf_tramp_enc1", "hf_tramp_enc2", "hf_tramp_track"})
    assert syms["hf_tramp_enc1"] == MPR_CAVE_BASE
    code = bin_f.read_bytes()
    cave = code + b"\x00" * ((-len(code)) & 15)
    assert MPR_CAVE_BASE + len(cave) <= MPR_CAVE_LIMIT
    assert all(b == 0 for b in mpr[MPR_CAVE_BASE : MPR_CAVE_BASE + len(cave)])
    insns = list(md64.disasm(code, MPR_CAVE_BASE))
    assert len(insns) * 4 == len(code)
    for ins in insns:
        assert ins.mnemonic not in ("adr", "adrp"), f"Unexpected {ins.mnemonic} in standalone cave @ 0x{ins.address:x}"
    print(f"  [A64] {design:26s}: cave 0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x} ({len(cave)} B, {len(insns)} insns, 0 ADRP, 0 B .data/.bss)")

    hooks = [
        ("TrackSqModePass",  0x11e3b4, bytes.fromhex("a2724279"), bytes.fromhex("a23641b9")),
        ("SetEncOpenParam",  0x0d2cbc, bytes.fromhex("600b4079"), enc_a64_b(0x0d2cbc, syms["hf_tramp_enc1"])),
        ("SetEncOpenParam2", 0x0d2f9c, bytes.fromhex("600b4079"), enc_a64_b(0x0d2f9c, syms["hf_tramp_enc2"])),
        ("MP4TrackMerge",    0x21f2f8, bytes.fromhex("07840079"), enc_a64_b(0x21f2f8, syms["hf_tramp_track"])),
    ]
    for nm, va, ob, _ in hooks:
        assert mpr[va : va + 4] == ob, f"libmpr stock mismatch at {nm}"

    lm_entries = [
        (0x000000, 16, 0, mpr[0x000000:0x000010], b""),
        (0x0d2cb0, 12, 0, mpr[0x0d2cb0:0x0d2cbc], b""),
        (0x0d2f90, 12, 0, mpr[0x0d2f90:0x0d2f9c], b""),
        (0x11e3a4, 16, 0, mpr[0x11e3a4:0x11e3b4], b""),
        (0x11e3b8, 16, 0, mpr[0x11e3b8:0x11e3c8], b""),
        (0x21f2ec, 12, 0, mpr[0x21f2ec:0x21f2f8], b""),
        (0x2cdb08,  8, 0, mpr[0x2cdb08:0x2cdb10], b""),
    ]
    for off in range(0, len(cave), 16):
        lm_entries.append((MPR_CAVE_BASE + off, 16, 1, b"\x00" * 16, cave[off : off + 16]))
    for _, va, ob, nb in hooks:
        lm_entries.append((va, 4, 1, ob, nb))

    av_writes, n_prof = collect_av_highfps_4k_writes({0, 1}, target_h, bump_hevc_l52=bump_l52)
    av_guards = [
        (0x39180c, av[0x39180c:0x39181c]),
        (0x3c691c, av[0x3c691c:0x3c692c]),
        (0x3cf01c, av[0x3cf01c:0x3cf02c]),
    ]
    av_entries, av_first, av_bytes = finalize_av_entries(av_writes, av_guards)
    des = {
        "design": design, "camera": "ILCE-7CM2 (a7C II Ver. 2.01)", "label": label,
        "cave": f"0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x}", "cave_bytes": len(cave),
        "lm_hooks": [{"name": nm, "va": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for nm, va, ob, nb in hooks],
        "av_profiles_patched": n_prof, "av_write_count": len(av_writes), "target_height": target_h,
    }
    for p in (ld_f, res_o, tr_o, elf_f, bin_f):
        p.unlink(missing_ok=True)
    return emit_mp_so(design, label, av_entries, av_first, av_bytes, lm_entries, des)


pins["highfps_scope_file_c2_v1"] = build_standalone_highfps_file(
    "highfps_scope_file_c2_v1", 1600, False,
    "Wave 15.1 Mode A (100%-SAFE GO): 4K 2.4:1 (3840x1600) @ 50p/60p Encoder+Muxer (36 profiles, stock elst, 1080p Proxy & S&Q untouched)"
)


# =========================================================================
# 7. Build Wave 15.1 Unified og_multi File (NTSC + PAL) & Mode C 3:2 OG 60p Companion
# =========================================================================
print("\n=== Building Wave 15.1 Unified og_multi File & Mode C 3:2 OG 60p Companion (Level 19/20) ===")
w14_av = collect_av_w14_og_multi()

def build_og_multi_file_w15(design: str, family_id: int, label: str, unified_og32_60p: bool = False):
    ld_f  = STAGING / f"_tmp_{design}.ld"
    res_o = STAGING / f"_tmp_{design}_res.o"
    tr_o  = STAGING / f"_tmp_{design}_tr.o"
    elf_f = STAGING / f"_tmp_{design}.elf"
    bin_f = STAGING / f"_tmp_{design}.bin"
    ld_f.write_text(f"""ENTRY(og_tramp_enc1)
libmpr_og_mode_reg = 0x{MPR_MODE_REG_VA:06x};
libmpr_ret_enc1    = 0x0d2ccc;
libmpr_ret_enc2    = 0x0d2fac;
libmpr_ret_track   = 0x21f2fc;
libmpr_ret_elst    = 0x11e424;
libmpr_stsd_accept = 0x2208bc;
libmpr_stsd_reject = 0x22082c;
libmpr_prof_accept = 0x222488;
libmpr_prof_reject = 0x222448;
SECTIONS {{
    . = 0x{MPR_CAVE_BASE:06x};
    .text : {{
        KEEP(*(.text.og_tramp_enc1))
        KEEP(*(.text.og_tramp_enc2))
        KEEP(*(.text.og_tramp_track))
        KEEP(*(.text.og_tramp_elst))
        KEEP(*(.text.og_tramp_stsd_w))
        KEEP(*(.text.og_tramp_prof_w))
        *(.text*)
    }}
    /DISCARD/ : {{ *(.comment) *(.note*) *(.eh_frame*) }}
}}
""", encoding="utf8")
    res_flags = ["-DOG_BUILD_FF60P_OG32_UNIFIED"] if unified_og32_60p else []
    run(cc_a64_cave + res_flags + ["-c", str(_paths.find_file("og_multi_resolver_w15.c")), "-o", str(res_o)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", f"-DOG_BUILD_FAMILY={family_id}",
         "-c", str(_paths.find_file("og_multi_trampolines_w15.S")), "-o", str(tr_o)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
         f"-Wl,-T,{ld_f}", "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
         str(tr_o), str(res_o), "-o", str(elf_f)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_f), str(bin_f)])

    want_syms = {
        "og_tramp_enc1", "og_tramp_enc2", "og_tramp_track", "og_tramp_elst",
        "og_tramp_stsd_w", "og_tramp_prof_w",
        "og_apply_enc_open_param_w15", "og_resolve_track_packed_w15", "og_resolve_elst_w15"
    }
    syms = parse_elf64_syms_and_check_zero_data(elf_f.read_bytes(), want_syms)
    assert syms["og_tramp_enc1"] == MPR_CAVE_BASE
    c_start = min(syms["og_apply_enc_open_param_w15"], syms["og_resolve_track_packed_w15"], syms["og_resolve_elst_w15"])
    code = bin_f.read_bytes()
    cave = code + b"\x00" * ((-len(code)) & 15)
    assert MPR_CAVE_BASE + len(cave) <= MPR_CAVE_LIMIT, f"Cave overflow: {len(cave)} B"
    assert all(b == 0 for b in mpr[MPR_CAVE_BASE : MPR_CAVE_BASE + len(cave)])
    insns = list(md64.disasm(code, MPR_CAVE_BASE))
    assert len(insns) * 4 == len(code)
    adrp_n = 0
    for idx, ins in enumerate(insns):
        assert ins.mnemonic != "adr"
        if ins.mnemonic == "adrp":
            assert ins.address < c_start, f"ADRP inside C resolver @ 0x{ins.address:x}"
            pg = int(ins.op_str.split("#")[1], 16)
            nxt = insns[idx + 1]
            assert nxt.mnemonic == "ldr" and "#0xf00]" in nxt.op_str
            assert pg + 0xf00 == MPR_MODE_REG_VA
            adrp_n += 1
    assert adrp_n == 3
    print(f"  [A64] {design:26s}: cave 0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x} ({len(cave)} B / 944 B, {len(insns)} insns, 3/3 ADRP->0x459f00, 0 B .data/.bss)")

    hooks = [
        ("TrackSqModePass",  0x11e3b4, bytes.fromhex("a2724279"), bytes.fromhex("a23641b9")),
        ("SetEncOpenParam",  0x0d2cbc, bytes.fromhex("600b4079"), enc_a64_b(0x0d2cbc, syms["og_tramp_enc1"])),
        ("SetEncOpenParam2", 0x0d2f9c, bytes.fromhex("600b4079"), enc_a64_b(0x0d2f9c, syms["og_tramp_enc2"])),
        ("MP4TrackMerge",    0x21f2f8, bytes.fromhex("07840079"), enc_a64_b(0x21f2f8, syms["og_tramp_track"])),
        ("HEVC_elst_gate",   0x11e420, bytes.fromhex("2090801a"), enc_a64_b(0x11e420, syms["og_tramp_elst"])),
        ("stsd_8k_width",    0x220868, bytes.fromhex("01c08352"), enc_a64_b(0x220868, syms["og_tramp_stsd_w"])),
        ("PROF_8k_width",    0x22247c, bytes.fromhex("00c08352"), enc_a64_b(0x22247c, syms["og_tramp_prof_w"])),
    ]
    for nm, va, ob, _ in hooks:
        assert mpr[va : va + 4] == ob

    lm_entries = [
        (0x000000, 16, 0, mpr[0x000000:0x000010], b""),
        (0x0d2cb0, 12, 0, mpr[0x0d2cb0:0x0d2cbc], b""),
        (0x0d2f90, 12, 0, mpr[0x0d2f90:0x0d2f9c], b""),
        (0x11e3a4, 16, 0, mpr[0x11e3a4:0x11e3b4], b""),
        (0x11e3b8, 16, 0, mpr[0x11e3b8:0x11e3c8], b""),
        (0x11e40c, 16, 0, mpr[0x11e40c:0x11e41c], b""),
        (0x11e41c,  4, 0, mpr[0x11e41c:0x11e420], b""),
        (0x11e424,  4, 0, mpr[0x11e424:0x11e428], b""),
        (0x21f2ec, 12, 0, mpr[0x21f2ec:0x21f2f8], b""),
        (0x220860,  8, 0, mpr[0x220860:0x220868], b""),
        (0x22086c,  8, 0, mpr[0x22086c:0x220874], b""),
        (0x222474,  8, 0, mpr[0x222474:0x22247c], b""),
        (0x222480,  8, 0, mpr[0x222480:0x222488], b""),
        (0x2cdb08,  8, 0, mpr[0x2cdb08:0x2cdb10], b""),
        (0x2cdb80,  8, 0, mpr[0x2cdb80:0x2cdb88], b""),
        (0x2cdbe0,  8, 0, mpr[0x2cdbe0:0x2cdbe8], b""),
    ]
    for off in range(0, len(cave), 16):
        lm_entries.append((MPR_CAVE_BASE + off, 16, 1, b"\x00" * 16, cave[off : off + 16]))
    for _, va, ob, nb in hooks:
        lm_entries.append((va, 4, 1, ob, nb))

    # Wave 15.1 Fix (#308):
    #   - Standard og_multi_file_w15 (NTSC & PAL) leaves ALL 36 4K 50p/60p av-cam profiles 100% stock 2160!
    #   - Unified ff60p_og32_file_c2_v1 folds BOTH 24p/25p Wave 14 Open Gate AND 36 50p/60p 2560 HEVC L5.2!
    if unified_og32_60p:
        hf_av, n_hf = collect_av_highfps_4k_writes({0, 1}, 2560, bump_hevc_l52=True)
    else:
        hf_av, n_hf = [], 0
    av_guards = [
        (0x38f760, av[0x38f760:0x38f770]),
        (0x39180c, av[0x39180c:0x39181c]),
        (0x395844, av[0x395844:0x395848]),
        (0x3958d4, av[0x3958d4:0x3958d8]),
        (0x3c691c, av[0x3c691c:0x3c692c]),
        (0x3cf01c, av[0x3cf01c:0x3cf02c]),
    ]
    if unified_og32_60p:
        # In unified 60p 3:2 OG companion, 50p/60p Pro-BR HEVC L6.0 (0x3c58ba/0x3c59ba -> 0xb4) supersedes 0x9c.
        hf_offs = {fo for fo, _, _ in hf_av}
        merged_av = [(fo, ob, nb) for fo, ob, nb in w14_av if fo not in hf_offs] + hf_av
    else:
        merged_av = w14_av
    av_entries, av_first, av_bytes = finalize_av_entries(merged_av, av_guards)
    des = {
        "design": design, "camera": "ILCE-7CM2 (a7C II Ver. 2.01)", "label": label,
        "mode_register": f"libmpr_base + 0x{MPR_MODE_REG_VA:x}",
        "ff60p_register": f"libmpr_base + 0x{MPR_MODE_REG_VA+4:x}",
        "cave": f"0x{MPR_CAVE_BASE:x}..0x{MPR_CAVE_BASE+len(cave):x}", "cave_bytes": len(cave),
        "lm_hooks": [{"name": nm, "va": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for nm, va, ob, nb in hooks],
        "av_highfps_profiles": n_hf, "av_write_count": sum(1 for e in av_entries if e[2] == 1),
    }
    for p in (ld_f, res_o, tr_o, elf_f, bin_f):
        p.unlink(missing_ok=True)
    return emit_mp_so(design, label, av_entries, av_first, av_bytes, lm_entries, des)


pins["og_multi_file_w15_c2_v1"] = build_og_multi_file_w15(
    "og_multi_file_w15_c2_v1", 0,
    "Wave 15.1 NTSC Unified 6-Mode Open Gate + Stock 4K 60p 2160 Parity (fixes #308 60p av-cam mismatch!)"
)
pins["og_multi_file_pal_w15_c2_v1"] = build_og_multi_file_w15(
    "og_multi_file_pal_w15_c2_v1", 1,
    "Wave 15.1 PAL Unified 6-Mode Open Gate + Stock 4K 50p 2160 Parity (fixes #308 50p av-cam mismatch!)"
)
pins["ff60p_og32_file_c2_v1"] = build_og_multi_file_w15(
    "ff60p_og32_file_c2_v1", 0,
    "Wave 15.1 Unified 24p/25p Open Gate + Mode C 3:2 50p/60p (3840x2560, HEVC L5.2, NTSC+PAL, preserves 24p/25p OG!)",
    unified_og32_60p=True
)

print("\n=== STEP 4 BUILD COMPLETE (7 designs / 14 .so files) ===")
for k, v in pins.items():
    for lv, (sha, sz) in v.items():
        print(f"  ({lv:2d}, {k:28s}): {sz:5d} B  {sha}")
