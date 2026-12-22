import os
"""Build, host-test, cross-compile, and exhaustively audit main_control_c2_v1 for Sony ILCE-7CM2 (a7C II Ver. 2.01).

Surfaces native Main Control, Fn Menu, Custom Key, and Custom Dial access for:
  1. Main 1 Dashboard (scr7001_1003):
     - Shutter Mode (Speed <-> Angle, mid=0x19f) directly on Main 1 Row 1 slot (1,3) in Movie M/S/A/P/S&Q
       (compact Shutter Speed/Angle/Var.Shutter w=2->1 at (1,4), right beside Shutter Mode!).
     - Native FX2 Shutter Angle tile (mid=0x5d1, leaf 0x5ab4e08) on Main 1 (1,4) in BOTH standard & Flex modes.
     - Native FX2 Base ISO (mid=0x1aa) at (1,7) and ISO/EI (mid=0x510) at (1,8) in Cine EI / Cine EI Quick.
  2. Main 2 Dashboard (scr7001_1003):
     - Shutter Mode (mid=0x19f) at (2,12) when in Flex Exposure (where Tv Auto/Manual owns (1,3) — 0 duplicate mids).
     - Log Shooting (mid=0x09c) direct 1-tap tile at (2,13).
     - Embed LUT File (mid=0x09e) direct 1-tap tile at (2,14).
  3. Movie Fn Menu (0x3e1a1c0):
     - Exposure (T1/G0): ISO/EI (0x51e), Base ISO (0x1b3), Shutter Mode (0x1a8, new slot #9).
     - Color/Tone (T1/G5): Log Shooting (0x09c, #6), Embed LUT File (0x09e, #7).
     - Display Option (T4/G4): De-Squeeze Display (0x421, #7 — auto-shows with dsqmenu_c2_v1, 0 overlap).
  4. Movie Custom Key (0x3e3a0b8) & Custom Dial (0x3e11048):
     - Custom Key Exposure (T1/G0): ISO/EI (0x51e), Base ISO Switch (0x51f), Shutter Mode (0x1a8, #24 via clean
       unused ND Filter donor events 0x021600c7/0x021600c8 + 5-insn ev->mid hook at 0x1b6c944).
     - Custom Dial/Wheel: ISO/EI (0x51e) assignable to Front/Rear dials & Control Wheel in Movie mode.

RX cave budget: 0x1657300..0x16575ff (768 B, 0 B .data/.bss, strictly disjoint from all other suite modules).
"""
import bisect
import hashlib
import re
import struct
import subprocess
import sys
from pathlib import Path
import capstone

MOD_ROOT = Path(os.environ.get("A7CII_MOD_ROOT", Path(__file__).resolve().parent))
PY = os.environ.get("A7CII_PYTHON", str(MOD_ROOT / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"))
APPFW = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
HELPER = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2 = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def enc_bl(pc, target):
    return struct.pack("<I", 0x94000000 | (((target - pc) // 4) & 0x3FFFFFF))


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    padded = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in padded)


# 0. Compile and run host unit tests
test_c = MOD_ROOT / "test_main_control_v1.c"
c_file = MOD_ROOT / "main_control_v1.c"
test_exe = MOD_ROOT / "test_main_control_v1.exe"
run([str(PY), "-m", "ziglang", "cc", "-DHOST_TEST", "-Wall", "-Wextra", "-Werror", "-O2",
     str(test_c), str(c_file), "-o", str(test_exe)])
print(run([str(test_exe)]).strip())

# 1. Cross-compile main_control_v1.c -> .o -> .elf -> .bin (strictly 0 B .data/.bss)
ld_file = MOD_ROOT / "main_control_v1.ld"
o_file = MOD_ROOT / "main_control_v1.o"
elf_file = MOD_ROOT / "main_control_v1.elf"
bin_file = MOD_ROOT / "main_control_v1.bin"

run([str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-Os", "-ffreestanding",
     "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
     "-fno-jump-tables", "-fomit-frame-pointer", "-Wall", "-Wextra", "-Werror",
     "-c", str(c_file), "-o", str(o_file)])
run([str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
     f"-Wl,-T,{ld_file}", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
     str(o_file), "-o", str(elf_file)])
run([str(PY), "-m", "ziglang", "objcopy", "-O", "binary", str(elf_file), str(bin_file)])

# Resolve entry symbols from ELF symtab
elf_bytes = elf_file.read_bytes()
e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
e_shent, e_shnum = struct.unpack_from("<HH", elf_bytes, 0x3a)
syms = {}
want_syms = {"main_desc_cond_tramp", "main_desc_cond_hook", "main_ev_to_mid_hook"}
for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    if struct.unpack_from("<I", elf_bytes, sh + 4)[0] == 2:  # SHT_SYMTAB
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", elf_bytes, sh + 24)
        str_off = struct.unpack_from("<Q", elf_bytes, e_shoff + sh_link * e_shent + 24)[0]
        for off in range(sh_off, sh_off + sh_sz, 24):
            st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", elf_bytes, off)
            end = elf_bytes.index(b"\x00", str_off + st_name)
            nm = elf_bytes[str_off + st_name : end].decode("ascii", "ignore")
            if nm in want_syms:
                syms[nm] = st_val

CAVE_BASE = 0x1657300
CAVE_LIMIT = 0x1657600
print("\nResolved cave symbols:", {k: hex(v) for k, v in sorted(syms.items())})
assert set(syms.keys()) == want_syms
assert syms["main_desc_cond_tramp"] == CAVE_BASE

code_raw = bin_file.read_bytes()
cave_bytes = code_raw + b"\x00" * ((-len(code_raw)) & 15)
assert CAVE_BASE + len(cave_bytes) <= CAVE_LIMIT, f"Cave overflow: {len(cave_bytes)} B"
print(f"RX cave: 0x{CAVE_BASE:x}..0x{CAVE_BASE + len(cave_bytes):x} ({len(code_raw)} B code, {len(cave_bytes)} B padded / 768 B budget)")

md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
print("\n=== Capstone disassembly of main_control_v1 RX cave ===")
for ins in md.disasm(code_raw, CAVE_BASE):
    print(f"  0x{ins.address:07x}: {ins.mnemonic:8s} {ins.op_str}")

# 2. Load appFw.so & .rela.dyn / .rela.plt for verification
appfw = APPFW.read_bytes()
e_shoff_fw = struct.unpack_from("<Q", appfw, 0x28)[0]
e_shent_fw, e_shnum_fw = struct.unpack_from("<HH", appfw, 0x3a)
relas = []
for i in range(e_shnum_fw):
    sh = e_shoff_fw + i * e_shent_fw
    if struct.unpack_from("<I", appfw, sh + 4)[0] == 4:  # SHT_RELA
        sh_off, sh_sz = struct.unpack_from("<QQ", appfw, sh + 24)
        sh_entsize = struct.unpack_from("<Q", appfw, sh + 56)[0] or 24
        for off in range(sh_off, sh_off + sh_sz, sh_entsize):
            relas.append(struct.unpack_from("<Q", appfw, off)[0])
relas.sort()
print(f"\nLoaded {len(relas)} .rela.dyn/.rela.plt entries from appFw.so")

# Helper to read PT_LOAD[0] (VA == foff) and PT_LOAD[1] (foff == VA - 0x10000)
def fw_lm(va, n):
    assert va + n <= 0x51a6cff
    return appfw[va : va + n]


def fw_ld(va, n):
    assert 0x51b7718 <= va and va + n <= 0x5f63fb8
    foff = va - 0x10000
    return appfw[foff : foff + n]


# 3. Build ordered MP_LM list: guards -> cave chunks -> 2 hooks -> Fn/CK/Dial item data -> group counts
lm_guards = [
    (0x0,       fw_lm(0x0, 16)),
    (0x1b60738, fw_lm(0x1b60738, 16)),  # right before Main 1/2 cond blr hook @ 0x1b60750
    (0x1b6c930, fw_lm(0x1b6c930, 16)),  # right before ev->mid bl hook @ 0x1b6c944
    (0x3e1f704, fw_lm(0x3e1f704, 16)),  # Fn T1/G0 Exposure item #0 (ISO)
    (0x3e541ec, fw_lm(0x3e541ec, 16)),  # right before CK T1/G0 Exposure header
    (0x3e1235c, fw_lm(0x3e1235c, 16)),  # Custom Dial ISO item right before ISO/EI
]

lm_writes = []
# (a) RX cave chunks FIRST (exact stock bytes from .rela.dyn tail!)
for off in range(0, len(cave_bytes), 16):
    va = CAVE_BASE + off
    lm_writes.append((va, fw_lm(va, 16), cave_bytes[off : off + 16]))

# (b) Two 4-byte .text hooks (strictly AFTER cave is populated!)
hooks = [
    (0x1b60750, bytes.fromhex("00003fd6"), enc_bl(0x1b60750, syms["main_desc_cond_tramp"])),
    (0x1b6c944, bytes.fromhex("1fc9ff97"), enc_bl(0x1b6c944, syms["main_ev_to_mid_hook"])),
]
print("\n=== Verify .text hooks ===")
for va, old_b, new_b in hooks:
    assert fw_lm(va, len(old_b)) == old_b, f"Hook stock mismatch at 0x{va:x}: got {fw_lm(va, len(old_b)).hex()}"
    ins = list(md.disasm(new_b, va))[0]
    print(f"  0x{va:07x}: {ins.mnemonic} {ins.op_str}")
    lm_writes.append((va, old_b, new_b))

# (c) Movie Fn Menu (0x3e1a1c0) — populate items BEFORE bumping group counts!
fn_writes = [
    # T1/G0 Exposure: existing hidden ISO/EI (#2) & Base ISO (#3) Movie flag
    (0x3e1f7a4, b"\x00", b"\x01"),                                     # ISO/EI (0x51e) col9 Movie=1
    (0x3e1f7e4, b"\x00", b"\x01"),                                     # Base ISO (0x1b3) col9 Movie=1
    # T1/G0 Exposure: new slot #9 Shutter Mode (0x1a8), then count 9->10
    (0x3e1f944, struct.pack("<I", 0), struct.pack("<I", 0x1a8)),       # didx = Shutter Mode
    (0x3e1f964, b"\x00", b"\x01"),                                     # col9 Movie=1
    (0x3e1f700, struct.pack("<I", 9), struct.pack("<I", 10)),          # count 9 -> 10
    # T1/G5 Color/Tone: new slot #6 Log Shooting (0x09c), #7 Embed LUT File (0x09e), then count 6->8
    (0x3e21940, struct.pack("<I", 0), struct.pack("<I", 0x09c)),       # didx = Log Shooting
    (0x3e21960, b"\x00", b"\x01"),                                     # col9 Movie=1
    (0x3e21980, struct.pack("<I", 0), struct.pack("<I", 0x09e)),       # didx = Embed LUT File
    (0x3e219a0, b"\x00", b"\x01"),                                     # col9 Movie=1
    (0x3e217bc, struct.pack("<I", 6), struct.pack("<I", 8)),           # count 6 -> 8
    # T4/G4 Display Option: new slot #7 De-Squeeze Display (0x421), then count 7->8
    (0x3e3126c, struct.pack("<I", 0), struct.pack("<I", 0x421)),       # didx = De-Squeeze Display
    (0x3e3128b, b"\x00\x00", b"\x01\x01"),                             # col9 Still+Movie=(1,1)
    (0x3e310a8, struct.pack("<I", 7), struct.pack("<I", 8)),           # count 7 -> 8
]

# (d) Movie Custom Key (0x3e3a0b8) — T1/G0 Exposure (completely disjoint from dsqmenu T4/G6 0x3ead860!)
CK_MOVIE_DIAL = bytes.fromhex("0000000000000101010001010000")          # FX2 col0 ISO/EI (Movie keys + dial/wheel)
CK_MOVIE_KEYS = bytes.fromhex("0000000000000101000000010000")          # FX2 col0 Base ISO Switch / a7CII Select LUT
CK_ZERO14     = b"\x00" * 14
ck_writes = [
    (0x3e549fa, CK_ZERO14, CK_MOVIE_DIAL),                             # #7 ISO/EI (0x51e) col9
    (0x3e54c1a, CK_ZERO14, CK_MOVIE_KEYS),                             # #9 Base ISO Switch (0x51f) col9
    (0x3e55b88, struct.pack("<I", 0), struct.pack("<I", 0x1a8)),       # #24 didx = Shutter Mode
    (0x3e55c0a, CK_ZERO14, CK_MOVIE_KEYS),                             # #24 col9 Movie keys
    (0x3e54204, struct.pack("<I", 24), struct.pack("<I", 25)),         # count 24 -> 25
]

# (e) Custom Dial / Wheel (0x3e11048) — ISO/EI (0x51e) Movie Front/Rear/Wheel dial assignment
dial_writes = [
    (0x3e123f9, b"\x00\x00\x00\x00\x00", b"\x01\x01\x01\x00\x00"),     # matches FX2 col0 & stock ISO col9
]

for va, old_b, new_b in fn_writes + ck_writes + dial_writes:
    actual = fw_lm(va, len(old_b))
    assert actual == old_b, f"MP_LM mismatch at 0x{va:x}: expected {old_b.hex()}, got {actual.hex()}"
    lm_writes.append((va, old_b, new_b))

# 4. Build MP_LD list (.data / .data.rel.ro — ZERO .rela.dyn overlaps!)
ld_guards = [
    (0x5ab4e08, fw_ld(0x5ab4e08, 16)),  # AngleTile (0x5df) leaf header (pure u32 string IDs)
    (0x5a04c60, fw_ld(0x5a04c60, 16)),  # Embed LUT File (0x09e) leaf header
    (0x5a07800, fw_ld(0x5a07800, 16)),  # Main 1 desc [4] Shutter Angle Flex header
]

ld_writes = [
    # AngleTile (0x5df, mid=0x5d1) leaf visibility col 9: 0 -> 1
    (0x5ab4e46, b"\x00\x00", b"\x01\x00"),
    # Shutter Mode (0x1a8, mid=0x19f) leaf: Custom Key events + Fn/CK screen 0xd4 + Shutter icon (disjoint from v21!)
    (0x59f2de0, struct.pack("<II", 0x20000001, 0x20000001), struct.pack("<II", 0x021600c7, 0x021600c8)),
    (0x59f2dec, struct.pack("<I", 0x4b7), struct.pack("<I", 0xd4)),
    (0x59f2e28, struct.pack("<I", 0xffffffff), struct.pack("<I", 0x02002f7d)),
    # Log Shooting (0x09c) & Embed LUT File (0x09e): Fn Menu shooting-layer screen 0xd4
    (0x59f2d2c, struct.pack("<I", 0x4b7), struct.pack("<I", 0xd4)),
    (0x5a04c84, struct.pack("<I", 0x4b7), struct.pack("<I", 0xd4)),
    # Main 1 Dashboard (0x5c1ed98): compact Shutter tiles w=2->1 at (1,4) + Shutter Mode at (1,3) + FX2 Angle/BaseISO/ISO-EI!
    # [3] Shutter Speed SM (0x5a672a8): w 2->1, M9 (1,3)->(1,4)
    (0x5a672b0, struct.pack("<I", 2), struct.pack("<I", 1)),
    (0x5a67394, struct.pack("<II", 1, 3), struct.pack("<II", 1, 4)),
    # [4] Shutter Angle Flex (0x5a07800): M9 (0,0)->(1,4)
    (0x5a078ec, struct.pack("<II", 0, 0), struct.pack("<II", 1, 4)),
    # [5] Shutter Angle SM (0x5a25968): w 2->1, M9 (0,0)->(1,4)
    (0x5a25970, struct.pack("<I", 2), struct.pack("<I", 1)),
    (0x5a25a54, struct.pack("<II", 0, 0), struct.pack("<II", 1, 4)),
    # [7] Var. Shutter Set. SM (0x5a32c50): w 2->1, M9 (1,3)->(1,4)
    (0x5a32c58, struct.pack("<I", 2), struct.pack("<I", 1)),
    (0x5a32d3c, struct.pack("<II", 1, 3), struct.pack("<II", 1, 4)),
    # [13] Repurposed dead ND Filter (0x5998238): mid 0x1b3->0x19f (Shutter Mode), M9 (0,0)->(1,3) [!Flex via hook]
    (0x599823c, struct.pack("<I", 0x1b3), struct.pack("<I", 0x19f)),
    (0x5998324, struct.pack("<II", 0, 0), struct.pack("<II", 1, 3)),
    # [19] FX2 Base ISO (0x5993360): M9 (0,0)->(1,7) [Cine EI / Cine EI Quick]
    (0x599344c, struct.pack("<II", 0, 0), struct.pack("<II", 1, 7)),
    # [20] FX2 ISO/EI (0x59da9d8): M9 (0,0)->(1,8) [Cine EI / Cine EI Quick]
    (0x59daac4, struct.pack("<II", 0, 0), struct.pack("<II", 1, 8)),
    # Main 2 Dashboard (empty slots 12..14 via dead descriptors):
    # [69] Repurposed dead Mic Directivity (0x5a25820): mid 0x155->0x19f (Shutter Mode), M9 (0,0)->(2,12) [Flex via hook]
    (0x5a25824, struct.pack("<I", 0x155), struct.pack("<I", 0x19f)),
    (0x5a2590c, struct.pack("<II", 0, 0), struct.pack("<II", 2, 12)),
    # [41] Repurposed dead Flash Timing (0x5a3d968): mid 0x1ce->0x09c (Log Shooting), M9 (0,0)->(2,13)
    (0x5a3d96c, struct.pack("<I", 0x1ce), struct.pack("<I", 0x09c)),
    (0x5a3da54, struct.pack("<II", 0, 0), struct.pack("<II", 2, 13)),
    # [30] Repurposed dead desc (0x59fb7d8): mid 0x0bc->0x09e (Embed LUT File), M9 (0,0)->(2,14)
    (0x59fb7dc, struct.pack("<I", 0x0bc), struct.pack("<I", 0x09e)),
    (0x59fb8c4, struct.pack("<II", 0, 0), struct.pack("<II", 2, 14)),
]

for va, old_b, new_b in ld_writes:
    actual = fw_ld(va, len(old_b))
    assert actual == old_b, f"MP_LD mismatch at 0x{va:x}: expected {old_b.hex()}, got {actual.hex()}"

# 5. Strict self-check: ZERO .rela.dyn/.rela.plt 8-byte overlaps on EVERY guard and write!
def check_rela(sec_name, guards, writes):
    errs = 0
    for va, b in guards:
        idx = bisect.bisect_right(relas, va - 8)
        while idx < len(relas) and relas[idx] < va + len(b):
            print(f"FATAL .rela OVERLAP [{sec_name} GUARD] [0x{va:x}..0x{va+len(b):x}) hits 0x{relas[idx]:x}")
            errs += 1
            idx += 1
    for va, old_b, _ in writes:
        idx = bisect.bisect_right(relas, va - 8)
        while idx < len(relas) and relas[idx] < va + len(old_b):
            print(f"FATAL .rela OVERLAP [{sec_name} WRITE] [0x{va:x}..0x{va+len(old_b):x}) hits 0x{relas[idx]:x}")
            errs += 1
            idx += 1
    assert errs == 0, f"{errs} .rela.dyn overlaps in {sec_name}!"
    print(f"  [.rela.dyn check {sec_name}] {len(guards)} guards + {len(writes)} writes -> 0 overlaps!")

check_rela("MP_LM", lm_guards, lm_writes)
check_rela("MP_LD", ld_guards, ld_writes)

# Self guard-vs-write overlap check
for sec_name, guards, writes in [("MP_LM", lm_guards, lm_writes), ("MP_LD", ld_guards, ld_writes)]:
    for gva, gb in guards:
        for wva, wb, _ in writes:
            assert not (gva < wva + len(wb) and wva < gva + len(gb)), \
                f"Self guard/write overlap in {sec_name}: 0x{gva:x} vs 0x{wva:x}"
    for i in range(len(writes)):
        s1, e1 = writes[i][0], writes[i][0] + len(writes[i][1])
        for j in range(i + 1, len(writes)):
            s2, e2 = writes[j][0], writes[j][0] + len(writes[j][1])
            assert not (s1 < e2 and s2 < e1), f"Self write overlap in {sec_name}: 0x{s1:x} vs 0x{s2:x}"

# 6. Write helper/expected_mp_main_control_c2_v1.h
total_lm = len(lm_guards) + len(lm_writes)
total_ld = len(ld_guards) + len(ld_writes)
mp_max = max(64, ((max(total_lm, total_ld) + 15) // 16) * 16)
print(f"\nHeader counts: mp_lm={total_lm}, mp_ld={total_ld}, MP_MAX={mp_max}")

out_h = HELPER / "expected_mp_main_control_c2_v1.h"
lines = [
    '/* Generated for A7C II 2.01: Native Main Control (Main 1/2 Shutter Mode + FX2 Angle/BaseISO/ISO-EI + Log/EmbedLUT) + Movie Fn Menu + Custom Key (Shutter Mode/ISO-EI/Base ISO Switch) + Custom Dial (ISO/EI). Cave 0x1657300..0x165737f, 0B .data/.bss. */',
    '#define MP_DESIGN "main_control_c2_v1"',
    '#define MP_LIB "appFw.so"',
    '#define MP_LM_ORDERED 1',
    '#define MP_LD 1',
    '#define MP_AV_FIRST 0x38f000UL',
    '#define MP_AV_BYTES 0x3000UL',
    f'#define MP_MAX {mp_max}',
    'struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };',
    'static const struct mp_site mp_av[] = {',
    '    { 0x38f760, 16, 0, { 0x01, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x70, 0x08, 0x00, 0x00, 0x17, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },',
    '    { 0x39180c, 16, 0, { 0x86, 0x04, 0x00, 0x00, 0x74, 0x04, 0x00, 0x00, 0x77, 0x04, 0x00, 0x00, 0x7a, 0x04, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },',
    '};',
    'static const struct mp_site mp_lm[] = {',
]
for va, gb in lm_guards:
    lines.append(f'    {{ {hex(va)}, {len(gb)}, 0, {{ {fmt16(gb)} }}, {{ {fmt16(b"")} }} }},')
for va, old_b, new_b in lm_writes:
    lines.append(f'    {{ {hex(va)}, {len(old_b)}, 1, {{ {fmt16(old_b)} }}, {{ {fmt16(new_b)} }} }},')
lines.append('};')
lines.append('static const struct mp_site mp_ld[] = {')
for va, gb in ld_guards:
    lines.append(f'    {{ {hex(va)}, {len(gb)}, 0, {{ {fmt16(gb)} }}, {{ {fmt16(b"")} }} }},')
for va, old_b, new_b in ld_writes:
    lines.append(f'    {{ {hex(va)}, {len(old_b)}, 1, {{ {fmt16(old_b)} }}, {{ {fmt16(new_b)} }} }},')
lines.append('};')
foffs = [hex(va - 0x10000) for va, _ in ld_guards] + [hex(va - 0x10000) for va, _, _ in ld_writes]
lines.append(f'static const volatile u32 mp_ld_foff[] = {{ {", ".join(foffs)} }};')
out_h.write_text("\n".join(lines) + "\n", encoding="utf8")
print(f"Wrote {out_h}")

# 7. Compile Level 19 & Level 20 shared objects
cc_base = [
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]
built_hashes = {}
for lv in (19, 20):
    out_so = HELPER_C2 / f"libJit_c2_level{lv}_main_control_c2_v1.so"
    run(cc_base + [f"-DLEVEL={lv}", '-DMP_H="expected_mp_main_control_c2_v1.h"',
                   "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so)], cwd=HELPER)
    data = out_so.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    built_hashes[lv] = (out_so.name, len(data), sha)
    print(f"BUILT {out_so.name}: {len(data)} bytes (limit 65520), SHA256={sha}")
    assert len(data) <= 65520, f"{out_so.name} exceeded 65520 B limit!"

# 8. Cross-module collision & guard-clash audit against ALL appFw.so headers in helper/ + dsqmenu_c2_v1!
print("\n=== CROSS-MODULE COLLISION & GUARD-CLASH AUDIT (ALL appFw.so modules + dsqmenu_c2_v1) ===")
def parse_mp_h(path: Path):
    txt = path.read_text(encoding="utf8")
    m = re.search(r'#define MP_LIB "([^"]+)"', txt)
    lib = m.group(1) if m else "libmpr.so"
    out = {"lm": [], "ld": []}
    for arr in ("mp_lm", "mp_ld"):
        am = re.search(rf"static const struct mp_site {arr}\[\] = \{{(.*?)\}};", txt, re.S)
        if not am:
            continue
        for row in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,", am.group(1)):
            out[arr[3:]].append((int(row.group(1), 0), int(row.group(2), 0), int(row.group(3), 0)))
    return lib, out

peer_designs = [
    "shutter_dial_c2_v21",
    "fx3_pack_c2_v2",
    "big6_home_c2_v2",
    "cineei_ui_c2_v2",
    "sleeper_pack_c2_v1",
    "precap_ui_c2_v1",
]
active_peers = []
lm_all = []
ld_all = []
for name in ["main_control_c2_v1"] + peer_designs:
    p = HELPER / f"expected_mp_{name}.h"
    if not p.is_file():
        print(f"  (skip absent optional peer: {name})")
        continue
    lib, secs = parse_mp_h(p)
    assert lib == "appFw.so"
    active_peers.append(name)
    for o, l, k in secs["lm"]:
        lm_all.append((name, o, l, k))
    for o, l, k in secs["ld"]:
        ld_all.append((name, o, l, k))

errs = 0
peer_notes = 0
for sec_name, entries in [("appFw.so:lm", lm_all), ("appFw.so:ld", ld_all)]:
    writes = [(d, o, o + l) for d, o, l, k in entries if k == 1]
    guards = [(d, o, o + l) for d, o, l, k in entries if k == 0]
    sec_errs = 0
    for i in range(len(writes)):
        d1, s1, e1 = writes[i]
        for j in range(i + 1, len(writes)):
            d2, s2, e2 = writes[j]
            if s1 < e2 and s2 < e1:
                if "main_control_c2_v1" in (d1, d2):
                    print(f"  FATAL WRITE COLLISION [{sec_name}]: {d1} [0x{s1:x}..0x{e1:x}) vs {d2} [0x{s2:x}..0x{e2:x})")
                    sec_errs += 1
                else:
                    print(f"  (peer-only FYI [{sec_name}]: {d1} vs {d2} @ 0x{s1:x}..0x{e1:x})")
                    peer_notes += 1
    for dg, sg, eg in guards:
        for dw, sw, ew in writes:
            if dg != dw and sg < ew and sw < eg:
                if "main_control_c2_v1" in (dg, dw):
                    print(f"  FATAL GUARD CLASH [{sec_name}]: {dg} guard [0x{sg:x}..0x{eg:x}) vs {dw} write [0x{sw:x}..0x{ew:x})")
                    sec_errs += 1
                else:
                    print(f"  (peer-only guard FYI [{sec_name}]: {dg} vs {dw} @ 0x{sw:x})")
                    peer_notes += 1
    errs += sec_errs
    print(f"  [{sec_name:14s}] main_control_c2_v1 vs {len(active_peers)-1} peers ({len(writes)} writes, {len(guards)} guards) -> {sec_errs} conflicts")

# Also check dsqmenu_c2_v1 (both MP_LM Custom Key Display Option AND MP_LD De-Squeeze leaf/rows!)
DSQ_LM_RANGES = [(0x3ead860, 0x3eaddbc)]
DSQ_LD_RANGES = [(0x599e768, 0x599eb00), (0x59ab578, 0x59ab788), (0x5a10c08, 0x5a10cb8)]
dsq_errs = 0
for va, old_b, _ in lm_writes:
    for ds, de in DSQ_LM_RANGES:
        if va < de and ds < va + len(old_b):
            print(f"  FATAL DSQMENU LM COLLISION: 0x{va:x} vs [0x{ds:x}..0x{de:x})")
            dsq_errs += 1
for va, old_b, _ in ld_writes:
    for ds, de in DSQ_LD_RANGES:
        if va < de and ds < va + len(old_b):
            print(f"  FATAL DSQMENU LD COLLISION: 0x{va:x} vs [0x{ds:x}..0x{de:x})")
            dsq_errs += 1
errs += dsq_errs
print(f"  [dsqmenu_c2_v1 ] LM + LD ranges -> {dsq_errs} conflicts")

assert errs == 0, f"AUDIT FAILED with {errs} conflicts!"
print(f"\nMAIN_CONTROL_C2_V1 BUILD + HOST TESTS + .RELA.DYN + FULL CROSS-MODULE AUDIT PASSED 100% (0 conflicts; {peer_notes} peer-only FYI)!")
