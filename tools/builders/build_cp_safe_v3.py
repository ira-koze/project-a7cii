"""Build, host-test, and compile S&Q/Time-Lapse/0x880-Safe Coprocessor modules (Level 16/17):
  - outsz2560_safe_c2_v3      (NTSC 23.98p -> 3840x2560 + 1080p 1920x1280; S&Q/TL/30/60/120p/Proxy stock 16:9 + NTSC 0x880 30p un-sharing!)
  - outsz2560_safe_pal_c2_v3  (PAL  25p    -> 3840x2560 + 1080p 1920x1280; S&Q/TL/50/100p/Proxy stock 16:9)
  - og57cp_safe_c2_v2         (NTSC 23.98p -> 5760x3840 + 1080p 1920x1280; S&Q/TL/30/60/120p/Proxy stock 16:9 + NTSC 0x880 un-sharing + S&Q-safe YC)
  - og57cp_safe_pal_c2_v2     (PAL  25p    -> 5760x3840 + 1080p 1920x1280; S&Q/TL/50/100p/Proxy stock 16:9 + S&Q-safe YC)
  - ogan69cp_safe_c2_v2       (NTSC 23.98p -> 6912x2880 + stock 1080p; S&Q/TL/30/60/120p/Proxy stock 16:9 + NTSC 0x880 un-sharing + S&Q-safe YC)
  - ogan69cp_safe_pal_c2_v2   (PAL  25p    -> 6912x2880 + stock 1080p; S&Q/TL/50/100p/Proxy stock 16:9 + S&Q-safe YC)

Wave 3 Forensic Video-Lines Fixes:
  1. [CRITICAL] outsz2560_safe_c2_v3 NTSC now includes verified mode-0x880 split-record un-sharing
     (0x273220 -> 0x00c2f490, unpacking stock 3942-row 0x880 L/R records to 0x00114000..0x0011576f)
     so NTSC 4K 30p no longer feeds 3942 rows into ogsq_c2_v1's 4688-row ISP records!
  2. [CRITICAL] ALL 6 variants now guard SyncRCCalc (0x4d43b0 4K & 0x4d43cc 1080p) AND YC buffer pool
     (0x4be72c -> 0x00c2fd50 in 5.7K/6.9K) against S&Q (([r8,#0xc]->[0xb98] & 7) in {2, 6}, exact stock
     0x4be2bc predicate) AND Time-Lapse ((b98 & 7) == 4, exact stock 0x4d810c/0x4bf5d4 predicate)!
     Eliminates the 14.4 MB YC buffer overrun & CP/MP raster mismatch in S&Q 60/120fps->24p!
  3. Leaves SyncRCCalc cases 0/1 (0x4d438a..0x4d43a0) and YC Case 1 (0x4be6e6..0x4be6fc) 100% STOCK!

Verified zero .text tail cave layout in cpapp-b.bin (0x00c2f400..0x00c30000 = 3072 B pure zero):
  - 0x00c2f400..0x00c2f438 ( 56 B): sync_rc_4k stub (all 6 variants)
  - 0x00c2f438..0x00c2f470 ( 56 B): sync_rc_hd stub (4K & 5.7K variants; 0 B in 6.9K)
  - 0x00c2f490..0x00c2fd44 (2228 B): cp_split880_stub (NTSC variants only; strictly untouched!)
  - 0x00c2fd50..0x00c2fd80 ( 48 B): yc_4k_pool stub (5.7K & 6.9K variants)
  - 0x00c2fe00..0x00c2fe10 ( 16 B): zero guard
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import os, sys
import hashlib, json, struct, subprocess
from pathlib import Path
import capstone

MOD_ROOT     = _paths.MOD_ROOT
PY           = _paths.PY
CPAPP        = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha8_unpacked" / "cpapp-b.bin"
SENCORE      = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libsencore.so"
HELPER       = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER   = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2       = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_DESIGNS  = _paths.UPSTREAM_DIR / "windows" / "tools" / "modding" / "designs"
TEST_DESIGNS = _paths.UPSTREAM_DIR / "windows" / "tools" / "modding" / "designs"

BASE            = 0x108000
CAVE_RC4K_VA    = 0x00c2f400
CAVE_RCHD_VA    = 0x00c2f438
CAVE_880_VA     = 0x00c2f490
CAVE_880_LIMIT  = 0x00c2fd50
CAVE_YC_VA      = 0x00c2fd50
CAVE_TOTAL_LIM  = 0x00c2fe00  # 0x00c2fe00..0x00c30000 kept zero & guarded!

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
    hw1   = 0xf000 | (S << 10) | imm10
    hw2   = 0x9000 | (J1 << 13) | (J2 << 11) | imm11
    return enc_t32(hw1, hw2)

def hx(b: bytes) -> str:    return ", ".join(f"0x{x:02x}" for x in b)
def fmt16(b: bytes) -> str: return hx(b + b"\x00" * (16 - len(b)))

# ------------------------------------------------------------------ 1. Host-test & compile 0x880 LZSS stub
assert (_paths.ensure_cp_stock880_lzss()).is_file(), "cp_stock880_lzss.h missing!"
run([str(PY), "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", "-DHOST_TEST", f"-I{_paths.WORK_ROOT}", f"-I{_paths.SRC_DIR}",
     str(_paths.find_file("test_cp_safe_v3.c")),
     str(_paths.find_file("cp_split880_stub.c")),
     "-o", str(_paths.host_exe((_paths.work_dir("build_cp_safe_v3") / "test_cp_safe_v3.exe")))])
print(run([str(_paths.host_exe((_paths.work_dir("build_cp_safe_v3") / "test_cp_safe_v3.exe"))), str(CPAPP)]).strip())

# Re-verify freestanding Thumb-2 0x880 cave binary @ 0x00c2f490
bin_880 = _paths.ensure_cp_split880_stub_bin()
assert bin_880.is_file(), "cp_split880_stub.bin missing!"
cave_880 = bin_880.read_bytes()
cave_880_padded = cave_880 + b"\x00" * ((-len(cave_880)) & 3)
assert CAVE_880_VA + len(cave_880_padded) <= CAVE_880_LIMIT, f"0x880 cave reaches 0x{CAVE_880_VA+len(cave_880_padded):x} > 0x{CAVE_880_LIMIT:x}!"
assert all(b == 0 for b in cp[CAVE_RC4K_VA - BASE : CAVE_TOTAL_LIM - BASE])
print(f"Verified 0x880 cave: 0x{CAVE_880_VA:08x}..0x{CAVE_880_VA+len(cave_880_padded):08x} ({len(cave_880_padded)} B)")

# ------------------------------------------------------------------ 2. Thumb-2 stub builders with strict Capstone verification
def build_sync_rc_stub(base_va: int, target_fr: int, og_w: int, og_h: int, stock_w: int, stock_h: int) -> bytes:
    """56-byte Thumb-2 stub: checks [r6,#0x88]==target_fr AND ([r8,#0xc]->[0xb98] & 7) not in {2,4,6}."""
    stock_va = base_va + 0x2c
    code = (
        enc_t32(0xf8d6, 0x0088) +               # +0x00: ldr.w r0, [r6, #0x88] (Fr)
        enc_t16(0x2800 | target_fr) +           # +0x04: cmp   r0, #target_fr
        enc_bcond_t1(1, base_va + 0x06, stock_va) + # +0x06: bne stock_va
        enc_t32(0xf8d8, 0x100c) +               # +0x08: ldr.w r1, [r8, #0xc]  (root->cfg)
        enc_t32(0xf8d1, 0x0b98) +               # +0x0c: ldr.w r0, [r1, #0xb98] (mode flags)
        enc_t32(0xf000, 0x0007) +               # +0x10: and   r0, r0, #7
        enc_t16(0x2802) +                       # +0x14: cmp   r0, #2 (S&Q)
        enc_bcond_t1(0, base_va + 0x16, stock_va) + # +0x16: beq stock_va
        enc_t16(0x2804) +                       # +0x18: cmp   r0, #4 (Time-Lapse)
        enc_bcond_t1(0, base_va + 0x1a, stock_va) + # +0x1a: beq stock_va
        enc_t16(0x2806) +                       # +0x1c: cmp   r0, #6 (S&Q variant)
        enc_bcond_t1(0, base_va + 0x1e, stock_va) + # +0x1e: beq stock_va
        enc_movw_t3(0, og_w) +                  # +0x20: movw  r0, #og_w
        enc_movt_t1(0, og_h) +                  # +0x24: movt  r0, #og_h
        enc_b_w_t4(base_va + 0x28, 0x004d442c) +# +0x28: b.w   #0x4d442c
        enc_movw_t3(0, stock_w) +               # +0x2c: movw  r0, #stock_w
        enc_movt_t1(0, stock_h) +               # +0x30: movt  r0, #stock_h
        enc_b_w_t4(base_va + 0x34, 0x004d442c)  # +0x34: b.w   #0x4d442c
    )
    assert len(code) == 56
    ins = {i.address - base_va: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(code, base_va)}
    assert ins[0x00] == "ldr.w r0, [r6, #0x88]"
    assert ins[0x04] == f"cmp r0, #{target_fr}"
    assert ins[0x06] == f"bne #0x{stock_va:x}"
    assert ins[0x08] == "ldr.w r1, [r8, #0xc]"
    assert ins[0x0c] == "ldr.w r0, [r1, #0xb98]"
    assert ins[0x10] == "and r0, r0, #7"
    assert ins[0x14] == "cmp r0, #2"
    assert ins[0x16] == f"beq #0x{stock_va:x}"
    assert ins[0x18] == "cmp r0, #4"
    assert ins[0x1a] == f"beq #0x{stock_va:x}"
    assert ins[0x1c] == "cmp r0, #6"
    assert ins[0x1e] == f"beq #0x{stock_va:x}"
    assert ins[0x20] == f"movw r0, #0x{og_w:x}"
    assert ins[0x24] == f"movt r0, #0x{og_h:x}"
    assert ins[0x28] == "b.w #0x4d442c"
    assert ins[0x2c] == f"movw r0, #0x{stock_w:x}"
    assert ins[0x30] == f"movt r0, #0x{stock_h:x}"
    assert ins[0x34] == "b.w #0x4d442c"
    return code

def build_yc_pool_stub(base_va: int, target_fr: int) -> bytes:
    """48-byte Thumb-2 stub: checks [fp,#0x4f4]==target_fr AND ([sp,#8]->[0xc]->[0xb98] & 7) not in {2,4,6}.
    Preserves r0 (SIZE_TABLE 0x01a53130); r2 is verified dead after 0x4be730."""
    stock_va = base_va + 0x28
    code = (
        enc_t32(0xf8db, 0x14f4) +               # +0x00: ldr.w r1, [fp, #0x4f4] (capture Fr)
        enc_t16(0x2900 | target_fr) +           # +0x04: cmp   r1, #target_fr
        enc_bcond_t1(1, base_va + 0x06, stock_va) + # +0x06: bne stock_va
        enc_t16(0x9a02) +                       # +0x08: ldr   r2, [sp, #8]  (root obj stored @ 0x4be390)
        enc_t16(0x68d2) +                       # +0x0a: ldr   r2, [r2, #0xc] (root->cfg)
        enc_t32(0xf8d2, 0x2b98) +               # +0x0c: ldr.w r2, [r2, #0xb98] (mode flags)
        enc_t32(0xf002, 0x0207) +               # +0x10: and   r2, r2, #7
        enc_t16(0x2a02) +                       # +0x14: cmp   r2, #2 (S&Q)
        enc_bcond_t1(0, base_va + 0x16, stock_va) + # +0x16: beq stock_va
        enc_t16(0x2a04) +                       # +0x18: cmp   r2, #4 (Time-Lapse)
        enc_bcond_t1(0, base_va + 0x1a, stock_va) + # +0x1a: beq stock_va
        enc_t16(0x2a06) +                       # +0x1c: cmp   r2, #6 (S&Q variant)
        enc_bcond_t1(0, base_va + 0x1e, stock_va) + # +0x1e: beq stock_va
        enc_movw_t3(1, 0x043f) +                # +0x20: movw  r1, #0x43f (30.8 MB pool)
        enc_b_w_t4(base_va + 0x24, 0x004be730) +# +0x24: b.w   #0x4be730
        enc_movw_t3(1, 0x02d9) +                # +0x28: movw  r1, #0x2d9 (stock 13.2 MB pool)
        enc_b_w_t4(base_va + 0x2c, 0x004be730)  # +0x2c: b.w   #0x4be730
    )
    assert len(code) == 48
    ins = {i.address - base_va: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(code, base_va)}
    assert ins[0x00] == "ldr.w r1, [fp, #0x4f4]"
    assert ins[0x04] == f"cmp r1, #{target_fr}"
    assert ins[0x06] == f"bne #0x{stock_va:x}"
    assert ins[0x08] == "ldr r2, [sp, #8]"
    assert ins[0x0a] == "ldr r2, [r2, #0xc]"
    assert ins[0x0c] == "ldr.w r2, [r2, #0xb98]"
    assert ins[0x10] == "and r2, r2, #7"
    assert ins[0x14] == "cmp r2, #2"
    assert ins[0x16] == f"beq #0x{stock_va:x}"
    assert ins[0x18] == "cmp r2, #4"
    assert ins[0x1a] == f"beq #0x{stock_va:x}"
    assert ins[0x1c] == "cmp r2, #6"
    assert ins[0x1e] == f"beq #0x{stock_va:x}"
    assert ins[0x20] == "movw r1, #0x43f"
    assert ins[0x24] == "b.w #0x4be730"
    assert ins[0x28] == "movw r1, #0x2d9"
    assert ins[0x2c] == "b.w #0x4be730"
    return code

cc_so = [
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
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

def build_cp_variant(design: str, target_fr: int, mod_w: int, mod_h: int,
                     enable_hd32: bool, need_big_yc: bool, unshare_880: bool, label: str):
    assert target_fr in (2, 3)
    words = []

    # --- A. [5.7K/6.9K only] DMM pool row 241 + Scaler split rule ---
    if need_big_yc:
        words.append((0x025b8674, bytes.fromhex("70a65b02"), bytes.fromhex("48a75b02")))
        words.append((0x025b8670, bytes.fromhex("46040000"), bytes.fromhex("3f040000")))

        va_sc = 0x4c0e14
        orig_sc = cp[va_sc - BASE : va_sc - BASE + 0x1c]
        buf_sc = bytearray(orig_sc)
        code_sc = (
            enc_t16(0x2801) +
            enc_bcond_t1(1, 0x4c0e16, 0x4c0e2e) +
            enc_t16(0x2e03) +
            enc_bcond_t1(1, 0x4c0e1a, 0x4c0e2e) +
            enc_t16(0x2d00 | target_fr) +
            enc_t16(0xbf08) +
            enc_t16(0x2104) +
            enc_t16(0xbf00) * 6
        )
        assert len(code_sc) == 26
        buf_sc[0:26] = code_sc
        ins_sc = {i.address: f"{i.mnemonic} {i.op_str}".strip() for i in mdt.disasm(bytes(buf_sc), va_sc)}
        assert ins_sc[0x4c0e14] == "cmp r0, #1" and ins_sc[0x4c0e1c] == f"cmp r5, #{target_fr}" and ins_sc[0x4c0e20] == "moveq r1, #4"
        words.extend(diff_words(va_sc, orig_sc, bytes(buf_sc)))

    # --- B. Write ALL cave stubs FIRST (strictly before any branch hooks!) ---
    stub_4k = build_sync_rc_stub(CAVE_RC4K_VA, target_fr, mod_w, mod_h, 3840, 2160)
    append_cave_words(words, CAVE_RC4K_VA, stub_4k)

    if enable_hd32:
        stub_hd = build_sync_rc_stub(CAVE_RCHD_VA, target_fr, 1920, 1280, 1920, 1080)
        append_cave_words(words, CAVE_RCHD_VA, stub_hd)

    if unshare_880:
        append_cave_words(words, CAVE_880_VA, cave_880_padded)

    if need_big_yc:
        stub_yc = build_yc_pool_stub(CAVE_YC_VA, target_fr)
        append_cave_words(words, CAVE_YC_VA, stub_yc)

    # --- C. Write ALL branch hooks LAST (putback restores hooks first, then zeroes caves!) ---
    # C1. SyncRCCalc 4K Case 3 @ 0x4d43b0 -> b.w 0x00c2f400 (replaces 0x4d43b0..0x4d43bb; 0x4d43bc untouched stock!)
    va_4k = 0x4d43b0
    orig_4k = cp[va_4k - BASE : va_4k - BASE + 12]
    new_4k = enc_b_w_t4(va_4k, CAVE_RC4K_VA) + enc_t16(0xbf00) * 4
    ins_4k = list(mdt.disasm(new_4k, va_4k))
    assert f"{ins_4k[0].mnemonic} {ins_4k[0].op_str}" == f"b.w #0x{CAVE_RC4K_VA:x}"
    words.extend(diff_words(va_4k, orig_4k, new_4k))

    # C2. [4K & 5.7K] SyncRCCalc 1080p Case 5 @ 0x4d43cc -> b.w 0x00c2f438 (0x4d43d8 untouched stock!)
    if enable_hd32:
        va_hd = 0x4d43cc
        orig_hd = cp[va_hd - BASE : va_hd - BASE + 12]
        new_hd = enc_b_w_t4(va_hd, CAVE_RCHD_VA) + enc_t16(0xbf00) * 4
        ins_hd = list(mdt.disasm(new_hd, va_hd))
        assert f"{ins_hd[0].mnemonic} {ins_hd[0].op_str}" == f"b.w #0x{CAVE_RCHD_VA:x}"
        words.extend(diff_words(va_hd, orig_hd, new_hd))

    # C3. [5.7K/6.9K] YC buffer pool loader @ 0x4be72c -> b.w 0x00c2fd50 (single 4-byte Thumb-2 b.w!)
    if need_big_yc:
        va_yc = 0x4be72c
        orig_yc = cp[va_yc - BASE : va_yc - BASE + 4]
        assert orig_yc == bytes.fromhex("d0f89c10")  # ldr.w r1, [r0, #0x9c]
        new_yc = enc_b_w_t4(va_yc, CAVE_YC_VA)
        ins_yc = list(mdt.disasm(new_yc, va_yc))
        assert len(ins_yc) == 1 and f"{ins_yc[0].mnemonic} {ins_yc[0].op_str}" == f"b.w #0x{CAVE_YC_VA:x}"
        words.append((va_yc, orig_yc, new_yc))

    # C4. [NTSC] Mode 0x880 split-record un-sharing hook @ 0x273220 -> b.w 0x00c2f490
    if unshare_880:
        va_hook = 0x273220
        orig_hook = cp[va_hook - BASE : va_hook - BASE + 4]
        assert orig_hook == bytes.fromhex("b1f5086f")
        new_hook = enc_b_w_t4(va_hook, CAVE_880_VA)
        ins_hk = list(mdt.disasm(new_hook, va_hook))
        assert len(ins_hk) == 1 and f"{ins_hk[0].mnemonic} {ins_hk[0].op_str}" == f"b.w #0x{CAVE_880_VA:x}"
        words.append((va_hook, orig_hook, new_hook))

    # --- D. Guards (disjoint from all writes; live across apply + putback) ---
    guards = [
        (0x01a531c0, bytes.fromhex("000f70083e040000000f7008d9020000")),  # Stock SIZE_TABLE[3]
        (0x004d4374, cp[0x4d4374 - BASE : 0x4d4384 - BASE]),              # SyncRCCalc tbh table
        (0x004d43a0, cp[0x4d43a0 - BASE : 0x4d43b0 - BASE]),              # Case 1 end + Case 2
        (0x004d43bc, cp[0x4d43bc - BASE : 0x4d43cc - BASE]),              # Case 3 end + Case 4
        (0x004d43d8, cp[0x4d43d8 - BASE : 0x4d43e8 - BASE]),              # Case 5 end + Case 6
        (0x00c2fe00, b"\x00" * 16),                                       # Tail zero guard
    ]
    if need_big_yc:
        guards.extend([
            (0x01a533ac, b"\x00" * 16),                                   # Stock 0x1a533b4==0
            (0x025b8668, bytes.fromhex("4504000068a65b02")),              # DMM row 240
            (0x025b8748, bytes.fromhex("9804000048a75b02")),              # DMM row 0x498
            (0x025ba748, bytes.fromhex("f2050000ffffffff")),              # Key list 0x5f2
            (0x004c0e04, cp[0x4c0e04 - BASE : 0x4c0e14 - BASE]),          # Before scaler override
            (0x004be71c, cp[0x4be71c - BASE : 0x4be72c - BASE]),          # YC Case 3 head
        ])
    if unshare_880:
        guards.extend([
            (0x00273210, cp[0x273210 - BASE : 0x273220 - BASE]),          # Before 0x273220 hook
            (0x00113ff0, b"\x00" * 16),                                   # Before 0x114000 RW unpack buffer
            (0x00115780, b"\x00" * 16),                                   # After 0x115770 STOK magic
        ])

    seen_w = set()
    for wva, _, _ in words:
        assert wva not in seen_w, f"Duplicate write 0x{wva:x}"
        seen_w.add(wva)
        for gva, gb in guards:
            assert not (gva < wva + 4 and wva < gva + len(gb)), f"Guard 0x{gva:x} overlaps write 0x{wva:x}"

    # Emit header to BOTH helper dirs
    lines = [
        f"/* Generated by build_cp_safe_v3.py: {design} ({label}). */",
        f'#define WORDS_DESIGN "{design}"',
        "struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };",
        "static const struct ram_word ram_words[] = {",
    ]
    for va, ow, nw in words:
        lines.append(f"    {{ 0x{va:08x}, {{ {hx(ow)} }}, {{ {hx(nw)} }} }},")
    lines.append("};")
    lines.append("struct ram_guard { u32 address; u32 len; u8 bytes[16]; };")
    lines.append("static const struct ram_guard ram_guards[] = {")
    for va, gb in guards:
        lines.append(f"    {{ 0x{va:08x}, {len(gb)}, {{ {fmt16(gb)} }} }},")
    lines.append("};")
    h_txt = "\n".join(lines) + "\n"
    (HELPER / f"expected_words_{design}.h").write_text(h_txt, encoding="utf8")
    (KIT_HELPER / f"expected_words_{design}.h").write_text(h_txt, encoding="utf8")

    # Emit JSON design to BOTH designs/ dirs
    design_doc = {
        "design": design, "build": "a7c2_201", "title": label, "kind": "ram_words",
        "artifact": "cpapp-b.bin, RAM only", "generated_by": "build_cp_safe_v3.py",
        "sites":  [{"ram_address": f"0x{va:x}", "old": ow.hex(), "new": nw.hex()} for va, ow, nw in words],
        "guards": [{"ram_address": f"0x{va:x}", "bytes": gb.hex()} for va, gb in guards],
    }
    for ddir in (KIT_DESIGNS, TEST_DESIGNS):
        if ddir.is_dir():
            (ddir / f"{design}.json").write_text(json.dumps(design_doc, indent=1) + "\n", encoding="utf8")

    shas = {}
    for lv in (16, 17):
        out_so = HELPER_C2 / f"libJit_c2_level{lv}_{design}.so"
        run(cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="expected_words_{design}.h"',
                     "readcheck.c", str(SENCORE), "-o", str(out_so)], cwd=HELPER)
        data = out_so.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        assert len(data) <= 65520, f"{out_so.name} too large: {len(data)} B"
        (KIT_C2 / out_so.name).write_bytes(data)
        print(f"BUILT {out_so.name}: {len(data)} B ({len(words)} words, {len(guards)} guards), SHA256={sha}")
        shas[lv] = (sha, len(data))
    return shas

if __name__ == "__main__":
    variants = [
        ("outsz2560_safe_c2_v3",     3, 3840, 2560, True,  False, True,  "NTSC Auto-Safe 4K 3:2 (3840x2560 + 1080p 1920x1280 @ 24p; S&Q/TL/30/60/120p & Proxy stock 16:9 + 0x880 un-shared)"),
        ("outsz2560_safe_pal_c2_v3", 2, 3840, 2560, True,  False, False, "PAL Auto-Safe 4K 3:2 (3840x2560 + 1080p 1920x1280 @ 25p; S&Q/TL/50/100p & Proxy stock 16:9)"),
        ("og57cp_safe_c2_v2",        3, 5760, 3840, True,  True,  True,  "NTSC Auto-Safe 5.7K 3:2 (5760x3840 + 1080p 1920x1280 @ 24p; S&Q/TL/30/60/120p & Proxy stock 16:9 + 0x880 un-shared)"),
        ("og57cp_safe_pal_c2_v2",    2, 5760, 3840, True,  True,  False, "PAL Auto-Safe 5.7K 3:2 (5760x3840 + 1080p 1920x1280 @ 25p; S&Q/TL/50/100p & Proxy stock 16:9)"),
        ("ogan69cp_safe_c2_v2",      3, 6912, 2880, False, True,  True,  "NTSC Auto-Safe 6.9K 2.4:1 (6912x2880 @ 24p; 1080p/S&Q/TL/30/60/120p & Proxy stock 16:9 + 0x880 un-shared)"),
        ("ogan69cp_safe_pal_c2_v2",  2, 6912, 2880, False, True,  False, "PAL Auto-Safe 6.9K 2.4:1 (6912x2880 @ 25p; 1080p/S&Q/TL/50/100p & Proxy stock 16:9)"),
    ]
    all_shas = {}
    for args in variants:
        all_shas[args[0]] = build_cp_variant(*args)
    print("\n=== SUMMARY PINS (cpapp-safe Wave 3) ===")
    for name, shas in all_shas.items():
        for lv, (sha, sz) in shas.items():
            print(f'    ({lv}, "{name}"): "{sha}",  # {sz} B')
