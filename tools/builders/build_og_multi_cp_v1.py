"""Build, host-test, Capstone-verify, and cross-compile Unified 6-Mode Data-Driven Coprocessor modules (Level 16/17):
  - og_multi_cp_c2_v1      (NTSC 23.98p: Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1 + centered 1:1 2.4:1 crop + NTSC 0x880 30p restore + S&Q/TL safe!)
  - og_multi_cp_pal_c2_v1  (PAL  25p:    Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1 + centered 1:1 2.4:1 crop + S&Q/TL safe!)

ZERO runtime executable code patching:
  Every hook in cpapp-b.bin is installed ONCE at load time and dynamically reads the mode register at
  0x00115780 (SOLID [3] "BOOT" region 0x00108000..0x00127fff, remapped at 0x00610b28 -> 0x0061a81c with
  attr=0x0c -> ARMv7 L2=0x41f: AP=Priv RW, XN=1, C=1, B=1, S=1 = Normal Write-Back Cacheable RW; live
  writes via DMA MUST follow with post-DMA sen_control_cache_cp(1, 0x00115780, 64) L1D+L2 invalidation!):
    - 0x00000000 (cold boot) or 0x4f470001 -> Mode 1 (4K 3:2:   3840x2560 + 1920x1280, YC 0x2d9, Scaler stock)
    - 0x4f470002                           -> Mode 2 (5.7K 3:2: 5760x3840 + 1920x1280, YC 0x43f, Scaler 4u)
    - 0x4f470003                           -> Mode 3 (6.9K 2.4:1: 6912x2880 + stock 1080p, YC 0x43f, Scaler 4u, centered 1:1 2.4:1 crop)
    - 0x4f470004                           -> Mode 4 (5.7K 2.4:1: 5760x2400 + stock 1080p, YC 0x43f, Scaler 4u, centered 1:1 2.4:1 crop)
    - 0x4f470005                           -> Mode 5 (4K 2.4:1:   3840x1600 + stock 1080p, YC 0x2d9, Scaler stock, centered 1:1 2.4:1 crop)
    - 0x4f470000 (or any other value)      -> Mode 0 (Off 16:9: 3840x2160 + 1920x1080, YC 0x2d9, Scaler stock)

Verified zero .text tail cave layout in cpapp-b.bin (0x00c2f400..0x00c30000 = 3072 B pure zero):
  - 0x00c2f400..0x00c2f48c ( 140 B): sync_rc_4k 6-mode stub (< 0x00c2f490)
  - 0x00c2f490..0x00c2fd44 (2228 B): cp_split880_stub (NTSC only; strictly untouched!)
  - 0x00c2fd50..0x00c2fd98 (  72 B): yc_4k_pool 6-mode stub (< 0x00c2fda0)
  - 0x00c2fda0..0x00c2fdf8 (  88 B): sync_rc_hd 6-mode stub (< 0x00c2fe00)
  - 0x00c2fe00..0x00c2fe20 (  32 B): scaler_4u 6-mode stub (< 0x00c2fe2f; disjoint from evffill @ 0x00c2fe30..0x00c2fe9f & xpan_cp @ 0x00c2fea0..0x00c2feff)
  - 0x00c2ff10..0x00c2ffac ( 156 B): sync_rc_aspect_multi centered 1:1 spherical 2.4:1 Stage-2 crop stub (< 0x00c2ffe0)
  - 0x00c2ffe0..0x00c2fff0 (  16 B): zero guard
"""
import hashlib, json, struct, subprocess
from pathlib import Path
import capstone

import os as _os, sys as _sys


def _find_mod_root() -> Path:
    """Working dir holding YOUR OWN unpacked_201/ + a7cii-open-gate-kit-v1/ (set A7CII_MOD_ROOT)."""
    env = _os.environ.get("A7CII_MOD_ROOT")
    if env:
        return Path(env).resolve()
    here = Path(__file__).resolve()
    for d in (Path.cwd(), *Path.cwd().parents, *here.parents):
        if (d / "unpacked_201").is_dir() and (d / "a7cii-open-gate-kit-v1").is_dir():
            return d
    raise SystemExit("A7CII_MOD_ROOT not set and no parent dir contains unpacked_201/ + a7cii-open-gate-kit-v1/")


REPO_TOOLS   = Path(__file__).resolve().parent.parent
SRC          = REPO_TOOLS / "src"      # hand-written C/S/ld sources (this repo)
TESTS        = REPO_TOOLS / "tests"    # host unit tests (this repo)
MOD_ROOT     = _find_mod_root()        # firmware inputs + generated outputs (never written into the repo)
PY           = Path(_os.environ.get("A7CII_PYTHON", _sys.executable))
CPAPP        = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha8_unpacked" / "cpapp-b.bin"
SENCORE      = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libsencore.so"
HELPER       = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER   = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2    = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2       = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_DESIGNS  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "modding" / "designs"
TEST_DESIGNS = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "modding" / "designs"

BASE            = 0x00108000
MODE_REG_VA     = 0x00115780
CAVE_RC4K_VA    = 0x00c2f400
CAVE_880_VA     = 0x00c2f490
CAVE_880_LIMIT  = 0x00c2fd50
CAVE_YC_VA      = 0x00c2fd50
CAVE_RCHD_VA    = 0x00c2fda0
CAVE_SCALER_VA  = 0x00c2fe00
CAVE_ASPECT_VA  = 0x00c2ff10
CAVE_GUARD_VA   = 0x00c2ffe0

cp  = CPAPP.read_bytes()
mdt = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)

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

def enc_b_t2(pc, target):
    diff = (target - (pc + 4)) // 2
    assert -1024 <= diff < 1024, f"b_t2 out of range: pc=0x{pc:x} target=0x{target:x}"
    return enc_t16(0xe000 | (diff & 0x7ff))

def enc_bcond_t1(cond, pc, target):
    diff = (target - (pc + 4)) // 2
    assert -128 <= diff < 128, f"bcond out of range: pc=0x{pc:x} target=0x{target:x}"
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
    hw1   = 0xf000 | (S << 10) | imm10
    hw2   = 0x9000 | (J1 << 13) | (J2 << 11) | imm11
    return enc_t32(hw1, hw2)

def hx(b: bytes) -> str:    return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b + b"\x00" * (16 - len(b)))

# ------------------------------------------------------------------ 1. Host unit test FIRST (-O2 -Wall -Wextra -Werror)
assert (MOD_ROOT / "cp_stock880_lzss.h").is_file(), "cp_stock880_lzss.h missing!"
assert (MOD_ROOT / "cp_split880_stub.bin").is_file(), "cp_split880_stub.bin missing!"
run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST",
     str(TESTS / "test_og_multi_cp_v1.c"),
     str(SRC / "cp_split880_stub.c"),
     "-o", str(MOD_ROOT / "test_og_multi_cp_v1.exe")])
print(run([str(MOD_ROOT / "test_og_multi_cp_v1.exe"), str(CPAPP)]).strip())
(MOD_ROOT / "test_og_multi_cp_v1.exe").unlink(missing_ok=True)
(MOD_ROOT / "test_og_multi_cp_v1.pdb").unlink(missing_ok=True)

cave_880 = (MOD_ROOT / "cp_split880_stub.bin").read_bytes()
cave_880_padded = cave_880 + b"\x00" * ((-len(cave_880)) & 3)
assert CAVE_880_VA + len(cave_880_padded) <= CAVE_880_LIMIT
assert all(b == 0 for b in cp[CAVE_RC4K_VA - BASE : 0x00c30000 - BASE])

# ------------------------------------------------------------------ 2. Thumb-2 6-mode stub builders (strict Capstone verification)
def build_sync_rc_4k_multi(base_va: int, target_fr: int) -> bytes:
    """140-byte Thumb-2 6-mode SyncRCCalc 4K stub (uses ONLY r0, r1; reads 0x00115780; strictly < 0x00c2f490)."""
    stock_va = base_va + 0x4a
    m4k_va   = base_va + 0x54
    m57k_va  = base_va + 0x5e
    m69k_va  = base_va + 0x68
    m57a_va  = base_va + 0x72
    m4ka_va  = base_va + 0x7c
    done_va  = base_va + 0x84
    code = (
        enc_t32(0xf8d6, 0x0088) +                  # +0x00: ldr.w r0, [r6, #0x88] (Fr)
        enc_t16(0x2800 | target_fr) +              # +0x04: cmp   r0, #target_fr
        enc_bcond_t1(1, base_va + 0x06, stock_va) +# +0x06: bne   stock_va
        enc_t32(0xf8d8, 0x100c) +                  # +0x08: ldr.w r1, [r8, #0xc]
        enc_t32(0xf8d1, 0x0b98) +                  # +0x0c: ldr.w r0, [r1, #0xb98]
        enc_t32(0xf000, 0x0007) +                  # +0x10: and   r0, r0, #7
        enc_t16(0x2802) +                          # +0x14: cmp   r0, #2
        enc_bcond_t1(0, base_va + 0x16, stock_va) +# +0x16: beq   stock_va
        enc_t16(0x2804) +                          # +0x18: cmp   r0, #4
        enc_bcond_t1(0, base_va + 0x1a, stock_va) +# +0x1a: beq   stock_va
        enc_t16(0x2806) +                          # +0x1c: cmp   r0, #6
        enc_bcond_t1(0, base_va + 0x1e, stock_va) +# +0x1e: beq   stock_va
        enc_movw_t3(1, MODE_REG_VA & 0xffff) +     # +0x20: movw  r1, #0x5780
        enc_movt_t1(1, MODE_REG_VA >> 16) +        # +0x24: movt  r1, #0x0011
        enc_t16(0x6808) +                          # +0x28: ldr   r0, [r1]
        enc_t16(0x2800) +                          # +0x2a: cmp   r0, #0
        enc_bcond_t1(0, base_va + 0x2c, m4k_va) +  # +0x2c: beq   m4k_va
        enc_movw_t3(1, 0x0001) +                   # +0x2e: movw  r1, #1
        enc_movt_t1(1, 0x4f47) +                   # +0x32: movt  r1, #0x4f47
        enc_t16(0x1a40) +                          # +0x36: subs  r0, r0, r1 (r0 - 0x4f470001)
        enc_bcond_t1(0, base_va + 0x38, m4k_va) +  # +0x38: beq   m4k_va   (0x4f470001: 4K 3:2)
        enc_t16(0x2801) +                          # +0x3a: cmp   r0, #1
        enc_bcond_t1(0, base_va + 0x3c, m57k_va) + # +0x3c: beq   m57k_va  (0x4f470002: 5.7K 3:2)
        enc_t16(0x2802) +                          # +0x3e: cmp   r0, #2
        enc_bcond_t1(0, base_va + 0x40, m69k_va) + # +0x40: beq   m69k_va  (0x4f470003: 6.9K 2.4:1)
        enc_t16(0x2803) +                          # +0x42: cmp   r0, #3
        enc_bcond_t1(0, base_va + 0x44, m57a_va) + # +0x44: beq   m57a_va  (0x4f470004: 5.7K 2.4:1)
        enc_t16(0x2804) +                          # +0x46: cmp   r0, #4
        enc_bcond_t1(0, base_va + 0x48, m4ka_va) + # +0x48: beq   m4ka_va  (0x4f470005: 4K 2.4:1)
        # +0x4a stock_va (3840x2160):
        enc_movw_t3(0, 3840) +                     # +0x4a
        enc_movt_t1(0, 2160) +                     # +0x4e
        enc_b_t2(base_va + 0x52, done_va) +        # +0x52
        # +0x54 m4k_va (3840x2560):
        enc_movw_t3(0, 3840) +                     # +0x54
        enc_movt_t1(0, 2560) +                     # +0x58
        enc_b_t2(base_va + 0x5c, done_va) +        # +0x5c
        # +0x5e m57k_va (5760x3840):
        enc_movw_t3(0, 5760) +                     # +0x5e
        enc_movt_t1(0, 3840) +                     # +0x62
        enc_b_t2(base_va + 0x66, done_va) +        # +0x66
        # +0x68 m69k_va (6912x2880):
        enc_movw_t3(0, 6912) +                     # +0x68
        enc_movt_t1(0, 2880) +                     # +0x6c
        enc_b_t2(base_va + 0x70, done_va) +        # +0x70
        # +0x72 m57a_va (5760x2400 Spherical 2.4:1):
        enc_movw_t3(0, 5760) +                     # +0x72
        enc_movt_t1(0, 2400) +                     # +0x76
        enc_b_t2(base_va + 0x7a, done_va) +        # +0x7a
        # +0x7c m4ka_va (3840x1600 Spherical 2.4:1):
        enc_movw_t3(0, 3840) +                     # +0x7c
        enc_movt_t1(0, 1600) +                     # +0x80
        # +0x84 done_va:
        enc_b_w_t4(base_va + 0x84, 0x004d442c) +   # +0x84
        enc_t16(0xbf00) * 2                        # +0x88..0x8b (140 B, 4 B aligned, < 0x00c2f490)
    )
    assert len(code) == 140 and base_va + len(code) <= CAVE_880_VA
    ins = {i.address - base_va: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(code, base_va)}
    assert ins[0x00] == "ldr.w r0, [r6, #0x88]"
    assert ins[0x04] == f"cmp r0, #{target_fr}"
    assert ins[0x06] == f"bne #0x{stock_va:x}"
    assert ins[0x20] == "movw r1, #0x5780"
    assert ins[0x24] == "movt r1, #0x11"
    assert ins[0x28] == "ldr r0, [r1]"
    assert ins[0x2c] == f"beq #0x{m4k_va:x}"
    assert ins[0x32] == "movt r1, #0x4f47"
    assert ins[0x36] == "subs r0, r0, r1"
    assert ins[0x38] == f"beq #0x{m4k_va:x}"
    assert ins[0x3c] == f"beq #0x{m57k_va:x}"
    assert ins[0x40] == f"beq #0x{m69k_va:x}"
    assert ins[0x44] == f"beq #0x{m57a_va:x}"
    assert ins[0x48] == f"beq #0x{m4ka_va:x}"
    assert ins[0x4a] == "movw r0, #0xf00" and ins[0x4e] == "movt r0, #0x870" and ins[0x52] == f"b #0x{done_va:x}"
    assert ins[0x54] == "movw r0, #0xf00" and ins[0x58] == "movt r0, #0xa00" and ins[0x5c] == f"b #0x{done_va:x}"
    assert ins[0x5e] == "movw r0, #0x1680" and ins[0x62] == "movt r0, #0xf00" and ins[0x66] == f"b #0x{done_va:x}"
    assert ins[0x68] == "movw r0, #0x1b00" and ins[0x6c] == "movt r0, #0xb40" and ins[0x70] == f"b #0x{done_va:x}"
    assert ins[0x72] == "movw r0, #0x1680" and ins[0x76] == "movt r0, #0x960" and ins[0x7a] == f"b #0x{done_va:x}"
    assert ins[0x7c] == "movw r0, #0xf00" and ins[0x80] == "movt r0, #0x640" and ins[0x84] == "b.w #0x4d442c"
    return code

def build_yc_pool_multi(base_va: int, target_fr: int) -> bytes:
    """72-byte Thumb-2 6-mode YC pool stub (preserves r0! uses ONLY r1, r2; 0x43f for Modes 2, 3, 4; 0x2d9 for 0, 1, 5)."""
    big_va   = base_va + 0x38
    stock_va = base_va + 0x40
    code = (
        enc_t32(0xf8db, 0x14f4) +                  # +0x00: ldr.w r1, [fp, #0x4f4] (Fr)
        enc_t16(0x2900 | target_fr) +              # +0x04: cmp   r1, #target_fr
        enc_bcond_t1(1, base_va + 0x06, stock_va) +# +0x06: bne   stock_va
        enc_t16(0x9a02) +                          # +0x08: ldr   r2, [sp, #8]
        enc_t16(0x68d2) +                          # +0x0a: ldr   r2, [r2, #0xc]
        enc_t32(0xf8d2, 0x2b98) +                  # +0x0c: ldr.w r2, [r2, #0xb98]
        enc_t32(0xf002, 0x0207) +                  # +0x10: and   r2, r2, #7
        enc_t16(0x2a02) +                          # +0x14: cmp   r2, #2
        enc_bcond_t1(0, base_va + 0x16, stock_va) +# +0x16: beq   stock_va
        enc_t16(0x2a04) +                          # +0x18: cmp   r2, #4
        enc_bcond_t1(0, base_va + 0x1a, stock_va) +# +0x1a: beq   stock_va
        enc_t16(0x2a06) +                          # +0x1c: cmp   r2, #6
        enc_bcond_t1(0, base_va + 0x1e, stock_va) +# +0x1e: beq   stock_va
        enc_movw_t3(2, MODE_REG_VA & 0xffff) +     # +0x20: movw  r2, #0x5780
        enc_movt_t1(2, MODE_REG_VA >> 16) +        # +0x24: movt  r2, #0x0011
        enc_t16(0x6811) +                          # +0x28: ldr   r1, [r2]
        enc_movw_t3(2, 0x0002) +                   # +0x2a: movw  r2, #2
        enc_movt_t1(2, 0x4f47) +                   # +0x2e: movt  r2, #0x4f47
        enc_t16(0x1a89) +                          # +0x32: subs  r1, r1, r2
        enc_t16(0x2902) +                          # +0x34: cmp   r1, #2 (0x4f470002..0x4f470004)
        enc_bcond_t1(8, base_va + 0x36, stock_va) +# +0x36: bhi   stock_va
        # +0x38 big_va:
        enc_movw_t3(1, 0x043f) +                   # +0x38: movw  r1, #0x43f
        enc_b_w_t4(base_va + 0x3c, 0x004be730) +   # +0x3c: b.w   #0x4be730
        # +0x40 stock_va:
        enc_movw_t3(1, 0x02d9) +                   # +0x40: movw  r1, #0x2d9
        enc_b_w_t4(base_va + 0x44, 0x004be730)     # +0x44: b.w   #0x4be730
    )
    assert len(code) == 72 and base_va + len(code) <= CAVE_RCHD_VA
    ins = {i.address - base_va: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(code, base_va)}
    assert ins[0x00] == "ldr.w r1, [fp, #0x4f4]"
    assert ins[0x04] == f"cmp r1, #{target_fr}"
    assert ins[0x20] == "movw r2, #0x5780"
    assert ins[0x24] == "movt r2, #0x11"
    assert ins[0x28] == "ldr r1, [r2]"
    assert ins[0x2e] == "movt r2, #0x4f47"
    assert ins[0x32] == "subs r1, r1, r2"
    assert ins[0x34] == "cmp r1, #2"
    assert ins[0x36] == f"bhi #0x{stock_va:x}"
    assert ins[0x38] == "movw r1, #0x43f" and ins[0x3c] == "b.w #0x4be730"
    assert ins[0x40] == "movw r1, #0x2d9" and ins[0x44] == "b.w #0x4be730"
    return code

def build_sync_rc_hd_multi(base_va: int, target_fr: int) -> bytes:
    """88-byte Thumb-2 6-mode SyncRCCalc 1080p stub (1920x1280 for cold-boot/4K 3:2/5.7K 3:2; stock 1080p for Off/2.4:1/S&Q/TL)."""
    og_va    = base_va + 0x40
    stock_va = base_va + 0x4c
    code = (
        enc_t32(0xf8d6, 0x0088) +                  # +0x00: ldr.w r0, [r6, #0x88] (Fr)
        enc_t16(0x2800 | target_fr) +              # +0x04: cmp   r0, #target_fr
        enc_bcond_t1(1, base_va + 0x06, stock_va) +# +0x06: bne   stock_va
        enc_t32(0xf8d8, 0x100c) +                  # +0x08: ldr.w r1, [r8, #0xc]
        enc_t32(0xf8d1, 0x0b98) +                  # +0x0c: ldr.w r0, [r1, #0xb98]
        enc_t32(0xf000, 0x0007) +                  # +0x10: and   r0, r0, #7
        enc_t16(0x2802) +                          # +0x14: cmp   r0, #2
        enc_bcond_t1(0, base_va + 0x16, stock_va) +# +0x16: beq   stock_va
        enc_t16(0x2804) +                          # +0x18: cmp   r0, #4
        enc_bcond_t1(0, base_va + 0x1a, stock_va) +# +0x1a: beq   stock_va
        enc_t16(0x2806) +                          # +0x1c: cmp   r0, #6
        enc_bcond_t1(0, base_va + 0x1e, stock_va) +# +0x1e: beq   stock_va
        enc_movw_t3(1, MODE_REG_VA & 0xffff) +     # +0x20: movw  r1, #0x5780
        enc_movt_t1(1, MODE_REG_VA >> 16) +        # +0x24: movt  r1, #0x0011
        enc_t16(0x6808) +                          # +0x28: ldr   r0, [r1]
        enc_t16(0x2800) +                          # +0x2a: cmp   r0, #0 (cold boot -> 1920x1280)
        enc_bcond_t1(0, base_va + 0x2c, og_va) +   # +0x2c: beq   og_va
        enc_movw_t3(1, 0x0001) +                   # +0x2e: movw  r1, #1
        enc_movt_t1(1, 0x4f47) +                   # +0x32: movt  r1, #0x4f47
        enc_t16(0x4288) +                          # +0x36: cmp   r0, r1 (4K 3:2)
        enc_bcond_t1(0, base_va + 0x38, og_va) +   # +0x38: beq   og_va
        enc_t16(0x3101) +                          # +0x3a: adds  r1, #1 (5.7K 3:2)
        enc_t16(0x4288) +                          # +0x3c: cmp   r0, r1
        enc_bcond_t1(1, base_va + 0x3e, stock_va) +# +0x3e: bne   stock_va
        # +0x40 og_va (1920x1280):
        enc_movw_t3(0, 1920) +                     # +0x40
        enc_movt_t1(0, 1280) +                     # +0x44
        enc_b_w_t4(base_va + 0x48, 0x004d442c) +   # +0x48
        # +0x4c stock_va (1920x1080):
        enc_movw_t3(0, 1920) +                     # +0x4c
        enc_movt_t1(0, 1080) +                     # +0x50
        enc_b_w_t4(base_va + 0x54, 0x004d442c)     # +0x54
    )
    assert len(code) == 88 and base_va + len(code) <= CAVE_SCALER_VA
    ins = {i.address - base_va: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(code, base_va)}
    assert ins[0x00] == "ldr.w r0, [r6, #0x88]"
    assert ins[0x2c] == f"beq #0x{og_va:x}"
    assert ins[0x38] == f"beq #0x{og_va:x}"
    assert ins[0x3e] == f"bne #0x{stock_va:x}"
    assert ins[0x40] == "movw r0, #0x780" and ins[0x44] == "movt r0, #0x500" and ins[0x48] == "b.w #0x4d442c"
    assert ins[0x4c] == "movw r0, #0x780" and ins[0x50] == "movt r0, #0x438" and ins[0x54] == "b.w #0x4d442c"
    return code

def build_scaler_4u_multi(base_va: int) -> bytes:
    """32-byte Thumb-2 6-mode scaler helper (uses ONLY dead r2, r3; sets r1=4 ONLY in >4K Modes 2, 3, 4)."""
    code = (
        enc_movw_t3(2, MODE_REG_VA & 0xffff) +     # +0x00: movw  r2, #0x5780
        enc_movt_t1(2, MODE_REG_VA >> 16) +        # +0x04: movt  r2, #0x0011
        enc_t16(0x6812) +                          # +0x08: ldr   r2, [r2]
        enc_movw_t3(3, 0x0002) +                   # +0x0a: movw  r3, #2
        enc_movt_t1(3, 0x4f47) +                   # +0x0e: movt  r3, #0x4f47
        enc_t16(0x1ad2) +                          # +0x12: subs  r2, r2, r3
        enc_t16(0x2a02) +                          # +0x14: cmp   r2, #2 (0x4f470002..0x4f470004)
        enc_t16(0xbf98) +                          # +0x16: it    ls
        enc_t16(0x2104) +                          # +0x18: movls r1, #4
        enc_b_w_t4(base_va + 0x1a, 0x004c0e2e) +   # +0x1a: b.w   #0x4c0e2e
        enc_t16(0xbf00)                            # +0x1e: nop pad (32 B)
    )
    assert len(code) == 32 and base_va + len(code) <= 0x00c2fe2f
    ins = {i.address - base_va: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(code, base_va)}
    assert ins[0x00] == "movw r2, #0x5780"
    assert ins[0x04] == "movt r2, #0x11"
    assert ins[0x08] == "ldr r2, [r2]"
    assert ins[0x0e] == "movt r3, #0x4f47"
    assert ins[0x12] == "subs r2, r2, r3"
    assert ins[0x14] == "cmp r2, #2"
    assert ins[0x16] == "it ls"
    assert ins[0x18] == "movls r1, #4"
    assert ins[0x1a] == "b.w #0x4c0e2e"
    return code

def build_sync_rc_aspect_multi(base_va: int, target_fr: int) -> bytes:
    """156-byte Thumb-2 centered 1:1 square-pixel 2.4:1 Stage-2 crop stub @ 0x00c2ff10 (hooked at 4B-aligned 0x4d4db0)."""
    ff_act_va   = base_va + 0x5e
    apsc_va     = base_va + 0x6c
    apsc_act_va = base_va + 0x76
    store_wh_va = base_va + 0x88
    store_h_va  = base_va + 0x8c
    done_va     = base_va + 0x90
    code = (
        enc_t32(0xf8db, 0x0088) +                  # +0x00: ldr.w  r0, [fp, #0x88] (Fr)
        enc_t16(0x2800 | target_fr) +              # +0x04: cmp    r0, #target_fr
        enc_bcond_t1(1, base_va + 0x06, done_va) + # +0x06: bne    done_va
        enc_t32(0xf8db, 0x0094) +                  # +0x08: ldr.w  r0, [fp, #0x94] (size_enum == 3 for 4K)
        enc_t16(0x2803) +                          # +0x0c: cmp    r0, #3
        enc_bcond_t1(1, base_va + 0x0e, done_va) + # +0x0e: bne    done_va
        enc_t32(0xf8db, 0x009c) +                  # +0x10: ldr.w  r0, [fp, #0x9c] (aspect_enum == 0 for 16:9 Movie)
        enc_t16(0x2800) +                          # +0x14: cmp    r0, #0
        enc_bcond_t1(1, base_va + 0x16, done_va) + # +0x16: bne    done_va
        enc_t16(0x9907) +                          # +0x18: ldr    r1, [sp, #0x1c]
        enc_t16(0x68c9) +                          # +0x1a: ldr    r1, [r1, #0xc]
        enc_t32(0xf8d1, 0x0b98) +                  # +0x1c: ldr.w  r0, [r1, #0xb98]
        enc_t32(0xf000, 0x0007) +                  # +0x20: and    r0, r0, #7
        enc_t16(0x2802) +                          # +0x24: cmp    r0, #2
        enc_bcond_t1(0, base_va + 0x26, done_va) + # +0x26: beq    done_va
        enc_t16(0x2804) +                          # +0x28: cmp    r0, #4
        enc_bcond_t1(0, base_va + 0x2a, done_va) + # +0x2a: beq    done_va
        enc_t16(0x2806) +                          # +0x2c: cmp    r0, #6
        enc_bcond_t1(0, base_va + 0x2e, done_va) + # +0x2e: beq    done_va
        enc_movw_t3(1, MODE_REG_VA & 0xffff) +     # +0x30: movw   r1, #0x5780
        enc_movt_t1(1, MODE_REG_VA >> 16) +        # +0x34: movt   r1, #0x0011
        enc_t16(0x6808) +                          # +0x38: ldr    r0, [r1]
        enc_movw_t3(1, 0x0003) +                   # +0x3a: movw   r1, #3
        enc_movt_t1(1, 0x4f47) +                   # +0x3e: movt   r1, #0x4f47
        enc_t16(0x1a40) +                          # +0x42: subs   r0, r0, r1
        enc_t16(0x2802) +                          # +0x44: cmp    r0, #2 (Modes 3, 4, 5: 6.9K/5.7K/4K 2.4:1)
        enc_bcond_t1(8, base_va + 0x46, done_va) + # +0x46: bhi    done_va
        enc_t32(0xf89b, 0x1004) +                  # +0x48: ldrb.w r1, [fp, #4] (is_apsc_s35)
        enc_t32(0xf8bd, 0x00c8) +                  # +0x4c: ldrh.w r0, [sp, #0xc8]
        enc_t16(0x2900) +                          # +0x50: cmp    r1, #0
        enc_bcond_t1(1, base_va + 0x52, apsc_va) + # +0x52: bne    apsc_va
        # Full-Frame 3:2 sensor (27/32 DrvParam): (128, 45) -> 7008x2920 exact 2.400000:1
        enc_t16(0x2810) +                          # +0x54: cmp    r0, #16
        enc_bcond_t1(1, base_va + 0x56, ff_act_va) + # +0x56: bne  ff_act_va
        enc_t16(0x2180) +                          # +0x58: movs   r1, #128
        enc_t16(0x202d) +                          # +0x5a: movs   r0, #45
        enc_b_t2(base_va + 0x5c, store_wh_va) +    # +0x5c: b      store_wh_va
        # +0x5e ff_act_va (SteadyShot Active/Dynamic Active/Breathing Comp): H = (H * 5 + 4) >> 3
        enc_t32(0xf8bd, 0x00ca) +                  # +0x5e: ldrh.w r0, [sp, #0xca]
        enc_t32(0xeb00, 0x0080) +                  # +0x62: add.w  r0, r0, r0, lsl #2
        enc_t16(0x3004) +                          # +0x66: adds   r0, #4
        enc_t16(0x08c0) +                          # +0x68: lsrs   r0, r0, #3
        enc_b_t2(base_va + 0x6a, store_h_va) +     # +0x6a: b      store_h_va
        # +0x6c apsc_va (Super35/APS-C 16:9 sensor, 1/1 DrvParam): (12, 5) -> 4608x1920 exact 2.400000:1
        enc_t16(0x2810) +                          # +0x6c: cmp    r0, #16
        enc_bcond_t1(1, base_va + 0x6e, apsc_act_va) + # +0x6e: bne apsc_act_va
        enc_t16(0x210c) +                          # +0x70: movs   r1, #12
        enc_t16(0x2005) +                          # +0x72: movs   r0, #5
        enc_b_t2(base_va + 0x74, store_wh_va) +    # +0x74: b      store_wh_va
        # +0x76 apsc_act_va (Super35 SteadyShot Active): H = (H * 20 + 13) / 27
        enc_t32(0xf8bd, 0x00ca) +                  # +0x76: ldrh.w r0, [sp, #0xca]
        enc_t16(0x2114) +                          # +0x7a: movs   r1, #20
        enc_t16(0x4348) +                          # +0x7c: muls   r0, r1, r0
        enc_t16(0x300d) +                          # +0x7e: adds   r0, #13
        enc_t16(0x211b) +                          # +0x80: movs   r1, #27
        enc_t32(0xfbb0, 0xf0f1) +                  # +0x82: udiv   r0, r0, r1
        enc_b_t2(base_va + 0x86, store_h_va) +     # +0x86: b      store_h_va
        # +0x88 store_wh_va / +0x8c store_h_va:
        enc_t32(0xf8ad, 0x10c8) +                  # +0x88: strh.w r1, [sp, #0xc8]
        enc_t32(0xf8ad, 0x00ca) +                  # +0x8c: strh.w r0, [sp, #0xca]
        # +0x90 done_va: restore r0 = sp+0x138 and execute displaced 0x4d4db0..0x4d4db3 (add r1, sp, #0x98; mov r2, sl)
        enc_t16(0xa84e) +                          # +0x90: add    r0, sp, #0x138
        enc_t16(0xa926) +                          # +0x92: add    r1, sp, #0x98
        enc_t16(0x4652) +                          # +0x94: mov    r2, sl
        enc_b_w_t4(base_va + 0x96, 0x004d4db4) +   # +0x96: b.w    #0x4d4db4
        enc_t16(0xbf00)                            # +0x9a: nop pad (156 B, 4 B aligned, < 0x00c2ffe0)
    )
    assert len(code) == 156 and base_va + len(code) <= CAVE_GUARD_VA
    ins = {i.address - base_va: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(code, base_va)}
    assert ins[0x00] == "ldr.w r0, [fp, #0x88]"
    assert ins[0x08] == "ldr.w r0, [fp, #0x94]"
    assert ins[0x10] == "ldr.w r0, [fp, #0x9c]"
    assert ins[0x18] == "ldr r1, [sp, #0x1c]"
    assert ins[0x30] == "movw r1, #0x5780"
    assert ins[0x42] == "subs r0, r0, r1" and ins[0x44] == "cmp r0, #2" and ins[0x46] == f"bhi #0x{done_va:x}"
    assert ins[0x48] == "ldrb.w r1, [fp, #4]"
    assert ins[0x4c] == "ldrh.w r0, [sp, #0xc8]"
    assert ins[0x58] == "movs r1, #0x80" and ins[0x5a] == "movs r0, #0x2d"
    assert ins[0x62] == "add.w r0, r0, r0, lsl #2" and ins[0x68] == "lsrs r0, r0, #3"
    assert ins[0x70] == "movs r1, #0xc" and ins[0x72] == "movs r0, #5"
    assert ins[0x82] == "udiv r0, r0, r1"
    assert ins[0x88] == "strh.w r1, [sp, #0xc8]" and ins[0x8c] == "strh.w r0, [sp, #0xca]"
    assert ins[0x90] == "add r0, sp, #0x138" and ins[0x92] == "add r1, sp, #0x98"
    assert ins[0x94] == "mov r2, sl" and ins[0x96] == "b.w #0x4d4db4"
    return code

cc_so = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]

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

def build_variant(design: str, target_fr: int, unshare_880: bool, label: str):
    assert target_fr in (2, 3)
    words = []

    # A. DMM pool row 241: unopenable 0x446 -> 0x43f (harmless in Off/4K; used in 5.7K/6.9K)
    words.append((0x025b8674, bytes.fromhex("70a65b02"), bytes.fromhex("48a75b02")))
    words.append((0x025b8670, bytes.fromhex("46040000"), bytes.fromhex("3f040000")))

    # B. Write ALL cave stubs FIRST (strictly before any branch hooks!)
    append_cave_words(words, CAVE_RC4K_VA,   build_sync_rc_4k_multi(CAVE_RC4K_VA, target_fr))
    if unshare_880:
        append_cave_words(words, CAVE_880_VA, cave_880_padded)
    append_cave_words(words, CAVE_YC_VA,     build_yc_pool_multi(CAVE_YC_VA, target_fr))
    append_cave_words(words, CAVE_RCHD_VA,   build_sync_rc_hd_multi(CAVE_RCHD_VA, target_fr))
    append_cave_words(words, CAVE_SCALER_VA, build_scaler_4u_multi(CAVE_SCALER_VA))
    append_cave_words(words, CAVE_ASPECT_VA, build_sync_rc_aspect_multi(CAVE_ASPECT_VA, target_fr))

    # C. Write ALL branch hooks LAST (putback restores hooks first, then zeroes caves!)
    # C1. Scaler @ 0x4c0e14..0x4c0e2d: check is_split==1 && class==3 && Fr==target_fr, then b.w CAVE_SCALER_VA
    va_sc = 0x4c0e14
    orig_sc = cp[va_sc - BASE : va_sc - BASE + 0x1c]
    buf_sc = bytearray(orig_sc)
    code_sc = (
        enc_t16(0x2801) +                         # 0x4c0e14: cmp r0, #1
        enc_bcond_t1(1, 0x4c0e16, 0x4c0e2e) +     # 0x4c0e16: bne #0x4c0e2e
        enc_t16(0x2e03) +                         # 0x4c0e18: cmp r6, #3
        enc_bcond_t1(1, 0x4c0e1a, 0x4c0e2e) +     # 0x4c0e1a: bne #0x4c0e2e
        enc_t16(0x2d00 | target_fr) +             # 0x4c0e1c: cmp r5, #target_fr
        enc_bcond_t1(1, 0x4c0e1e, 0x4c0e2e) +     # 0x4c0e1e: bne #0x4c0e2e
        enc_b_w_t4(0x4c0e20, CAVE_SCALER_VA) +    # 0x4c0e20: b.w #0x00c2fe00
        enc_t16(0xbf00) * 5                       # 0x4c0e24..0x4c0e2d: 5x nop
    )
    assert len(code_sc) == 26
    buf_sc[0:26] = code_sc
    ins_sc = {i.address: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(bytes(buf_sc), va_sc)}
    assert ins_sc[0x4c0e14] == "cmp r0, #1" and ins_sc[0x4c0e18] == "cmp r6, #3"
    assert ins_sc[0x4c0e1c] == f"cmp r5, #{target_fr}" and ins_sc[0x4c0e20] == f"b.w #0x{CAVE_SCALER_VA:x}"
    assert ins_sc[0x4c0e2e] == "cmp r0, #1"
    words.extend(diff_words(va_sc, orig_sc, bytes(buf_sc)))

    # C2. SyncRCCalc 4K Case 3 @ 0x4d43b0 -> b.w CAVE_RC4K_VA
    va_4k = 0x4d43b0
    orig_4k = cp[va_4k - BASE : va_4k - BASE + 12]
    new_4k = enc_b_w_t4(va_4k, CAVE_RC4K_VA) + enc_t16(0xbf00) * 4
    ins_4k = list(mdt.disasm(new_4k, va_4k))
    assert f"{ins_4k[0].mnemonic} {ins_4k[0].op_str}" == f"b.w #0x{CAVE_RC4K_VA:x}"
    words.extend(diff_words(va_4k, orig_4k, new_4k))

    # C3. SyncRCCalc 1080p Case 5 @ 0x4d43cc -> b.w CAVE_RCHD_VA
    va_hd = 0x4d43cc
    orig_hd = cp[va_hd - BASE : va_hd - BASE + 12]
    new_hd = enc_b_w_t4(va_hd, CAVE_RCHD_VA) + enc_t16(0xbf00) * 4
    ins_hd = list(mdt.disasm(new_hd, va_hd))
    assert f"{ins_hd[0].mnemonic} {ins_hd[0].op_str}" == f"b.w #0x{CAVE_RCHD_VA:x}"
    words.extend(diff_words(va_hd, orig_hd, new_hd))

    # C4. YC pool @ 0x4be72c -> b.w CAVE_YC_VA
    va_yc = 0x4be72c
    orig_yc = cp[va_yc - BASE : va_yc - BASE + 4]
    assert orig_yc == bytes.fromhex("d0f89c10")
    new_yc = enc_b_w_t4(va_yc, CAVE_YC_VA)
    ins_yc = list(mdt.disasm(new_yc, va_yc))
    assert len(ins_yc) == 1 and f"{ins_yc[0].mnemonic} {ins_yc[0].op_str}" == f"b.w #0x{CAVE_YC_VA:x}"
    words.append((va_yc, orig_yc, new_yc))

    # C5. Stage-2 2.4:1 CinemaScope centered crop @ 4B-aligned 0x4d4db0 -> b.w CAVE_ASPECT_VA
    va_asp = 0x4d4db0
    orig_asp = cp[va_asp - BASE : va_asp - BASE + 4]
    assert orig_asp == bytes.fromhex("26a95246")
    new_asp = enc_b_w_t4(va_asp, CAVE_ASPECT_VA)
    ins_asp = list(mdt.disasm(new_asp, va_asp))
    assert len(ins_asp) == 1 and f"{ins_asp[0].mnemonic} {ins_asp[0].op_str}" == f"b.w #0x{CAVE_ASPECT_VA:x}"
    words.append((va_asp, orig_asp, new_asp))

    # C6. [NTSC] 0x880 split-record un-sharing @ 0x273220 -> b.w CAVE_880_VA
    if unshare_880:
        va_hook = 0x273220
        orig_hook = cp[va_hook - BASE : va_hook - BASE + 4]
        assert orig_hook == bytes.fromhex("b1f5086f")
        new_hook = enc_b_w_t4(va_hook, CAVE_880_VA)
        ins_hk = list(mdt.disasm(new_hook, va_hook))
        assert len(ins_hk) == 1 and f"{ins_hk[0].mnemonic} {ins_hk[0].op_str}" == f"b.w #0x{CAVE_880_VA:x}"
        words.append((va_hook, orig_hook, new_hook))

    # D. Guards (disjoint from all writes; note 0x00115780 is NOT guarded so live switching stays valid!)
    guards = [
        (0x01a531c0, bytes.fromhex("000f70083e040000000f7008d9020000")),
        (0x01a533ac, b"\x00" * 16),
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
        guards.extend([
            (0x00273210, cp[0x273210 - BASE : 0x273220 - BASE]),
            (0x00273224, cp[0x273224 - BASE : 0x273234 - BASE]),
            (0x00113ff0, b"\x00" * 16),
        ])

    seen = set()
    for va, _, _ in words:
        assert va not in seen, f"Duplicate write @ 0x{va:x}"
        seen.add(va)
    for ga, gb in guards:
        for va, _, _ in words:
            assert not (ga < va + 4 and va < ga + len(gb)), f"Guard 0x{ga:x} overlaps write 0x{va:x}"

    # Emit expected_words_<design>.h to BOTH helper dirs
    lines = [
        f"/* Generated by build_og_multi_cp_v1.py: {design} ({label}). */",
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
    h_txt = "\n".join(lines) + "\n"
    (HELPER / f"expected_words_{design}.h").write_text(h_txt, encoding="utf8")
    (KIT_HELPER / f"expected_words_{design}.h").write_text(h_txt, encoding="utf8")

    design_json = {
        "design": design, "build": "a7c2_201", "title": label, "kind": "ram_words",
        "artifact": "cpapp-b.bin, RAM only", "generated_by": "build_og_multi_cp_v1.py",
        "mode_register": f"0x{MODE_REG_VA:08x}", "target_fr": target_fr, "unshare_880": unshare_880,
        "sites":  [{"ram_address": f"0x{va:x}", "old": ob.hex(), "new": nb.hex()} for va, ob, nb in words],
        "guards": [{"ram_address": f"0x{ga:x}", "bytes": gb.hex()} for ga, gb in guards],
    }
    for ddir in (KIT_DESIGNS, TEST_DESIGNS):
        if ddir.is_dir():
            (ddir / f"{design}.json").write_text(json.dumps(design_json, indent=1) + "\n", encoding="utf8")

    shas = {}
    for lv in (16, 17):
        out_so = HELPER_C2 / f"libJit_c2_level{lv}_{design}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="expected_words_{design}.h"',
                     "readcheck.c", str(SENCORE), "-o", str(out_so)], cwd=HELPER)
        data = out_so.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        assert len(data) <= 65520, f"{out_so.name} exceeded 65520 B: {len(data)} B!"
        (KIT_C2 / out_so.name).write_bytes(data)
        print(f"BUILT {out_so.name}: {len(data)} B ({len(words)} words, {len(guards)} guards), SHA256={sha}")
        shas[lv] = (sha, len(data))
    return shas

if __name__ == "__main__":
    s_ntsc = build_variant("og_multi_cp_c2_v1", 3, True,
        "NTSC Unified 6-Mode Data-Driven CP (Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1 @ 24p; centered 1:1 2.4:1 crop; 0x880 30p restore; S&Q/TL safe)")
    s_pal  = build_variant("og_multi_cp_pal_c2_v1", 2, False,
        "PAL Unified 6-Mode Data-Driven CP (Off 16:9 / 4K 3:2 / 4K 2.4:1 / 5.7K 3:2 / 5.7K 2.4:1 / 6.9K 2.4:1 @ 25p; centered 1:1 2.4:1 crop; S&Q/TL safe)")
    print("\n=== SUMMARY PINS (og_multi_cp_v1) ===")
    for lv, (sha, sz) in s_ntsc.items(): print(f'    ({lv}, "og_multi_cp_c2_v1"):     "{sha}",  # {sz} B')
    for lv, (sha, sz) in s_pal.items():  print(f'    ({lv}, "og_multi_cp_pal_c2_v1"): "{sha}",  # {sz} B')
