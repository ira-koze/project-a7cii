import os
"""Compile shutter_dial_v21.c -> cave binary -> expected_mp_shutter_dial_c2_v21.h -> libJit_c2_level19/20.

Upgrades v20 -> v21 (fixes all 3 live-reported Shutter Angle sync bugs):
  1. Touch / Fn / Big6 / Remote direct Angle picker (0x1b1f3b4, 0x1b1abc8, 0x2684520):
     angle_step_hook (0x268448c) now syncs on delta == 0 (when in Angle mode & idle) with
     was_busy deduplication so dial turns & menu picks drive EXACTLY ONCE.
  2. Touch / Fn / Big6 Shutter Mode switcher (0x1bfe194, MID 0x1b1 +0x80):
     Hooked at 0x1bfe194 -> ui_set_mode_hook -> switch_shutter_mode so switching Speed <-> Angle
     via Touch/Fn/Big6 syncs identically to C2 and Menu (0 recursion).
  3. Live 24p <-> 60p/120p & HD <-> 4K auto-resync fixed in Angle mode:
     Replaced *appfw_shut_inhibit() (0x28a9fa8, which Sony sets to 1 whenever mode_shutter == 1!)
     with exact ExposureMode (0x287a4d0) manual-shutter bitmask 0x3b18c000u (S/M/Flex only),
     plus graceful 24p std-table probe (1/25, 1/50, 1/100) if cpapp omits 1/24, 1/48, 1/96.
"""
import hashlib, struct, subprocess, sys
from pathlib import Path
import capstone

MOD_ROOT = Path(os.environ.get("A7CII_MOD_ROOT", Path(__file__).resolve().parent))
PY = os.environ.get("A7CII_PYTHON", str(MOD_ROOT / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe"))
APPFW = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
HELPER = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2 = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

sys.path.insert(0, str(MOD_ROOT / "sony-a7cii-feature-research" / "scripts"))
from appfw_elf import AppElf

def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout

# 0. Run host unit tests first!
test_c = MOD_ROOT / "test_shutter_dial_v21.c"
test_exe = MOD_ROOT / "test_shutter_dial_v21.exe"
run([str(PY), "-m", "ziglang", "cc", "-Wall", "-Wextra", "-Werror", "-O2", str(test_c), "-o", str(test_exe)])
print(run([str(test_exe)]).strip())

# 1. Compile shutter_dial_v21.c -> .o -> .elf -> .bin
c_file = MOD_ROOT / "shutter_dial_v21.c"
ld_file = MOD_ROOT / "shutter_dial_v21.ld"
o_file = MOD_ROOT / "shutter_dial_v21.o"
elf_file = MOD_ROOT / "shutter_dial_v21.elf"
bin_file = MOD_ROOT / "shutter_dial_v21.bin"

run([str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-Os", "-ffreestanding",
     "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
     "-fno-jump-tables", "-fomit-frame-pointer", "-Wall", "-Wextra", "-Werror",
     "-c", str(c_file), "-o", str(o_file)])

run([str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
     "-Wl,-T," + str(ld_file), "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
     str(o_file), "-o", str(elf_file)])

run([str(PY), "-m", "ziglang", "objcopy", "-O", "binary", str(elf_file), str(bin_file)])

elf_bytes = elf_file.read_bytes()
e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
e_shent, e_shnum = struct.unpack_from("<HH", elf_bytes, 0x3a)
syms = {}
want = ("toggle_shutter_mode", "angle_step_hook", "menu_set_mode_hook", "menu_set_angle_hook", "auto_resync_hook", "ui_set_mode_hook")
for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    if struct.unpack_from("<I", elf_bytes, sh + 4)[0] == 2:
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", elf_bytes, sh + 24)
        str_off = struct.unpack_from("<Q", elf_bytes, e_shoff + sh_link * e_shent + 24)[0]
        for off in range(sh_off, sh_off + sh_sz, 24):
            st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", elf_bytes, off)
            end = elf_bytes.index(b"\x00", str_off + st_name)
            name = elf_bytes[str_off + st_name:end].decode("ascii", "ignore")
            if name in want:
                syms[name] = st_val
print("Resolved entry symbols:", {k: hex(v) for k, v in syms.items()})
V21_BASE = 0x1656b00
assert set(syms.keys()) == set(want)
assert syms["toggle_shutter_mode"] == V21_BASE

code_bin = bin_file.read_bytes()
print(f"Compiled shutter_dial_v21.bin: {len(code_bin)} bytes (0x{V21_BASE:x}..0x{V21_BASE + len(code_bin):x})")
assert V21_BASE + len(code_bin) <= 0x16572c0, f"Cave too large: {len(code_bin)} bytes"

def enc_b(pc, target):  return struct.pack("<I", 0x14000000 | (((target - pc) // 4) & 0x3FFFFFF))
def enc_bl(pc, target): return struct.pack("<I", 0x94000000 | (((target - pc) // 4) & 0x3FFFFFF))
def enc_adrp(pc, reg, target):
    imm = ((target & ~0xfff) - (pc & ~0xfff)) >> 12
    immlo = imm & 3
    immhi = (imm >> 2) & 0x7ffff
    return struct.pack("<I", 0x90000000 | (immlo << 29) | (immhi << 5) | reg)
def enc_add_imm(rd, rn, imm12):
    return struct.pack("<I", 0x91000000 | ((imm12 & 0xfff) << 10) | (rn << 5) | rd)

c2_stub = bytearray([
    0x30, 0x08, 0x40, 0xb9, 0x71, 0x00, 0x80, 0x52, 0xb1, 0x42, 0xa0, 0x72, 0x1f, 0x02, 0x11, 0x6b,
    0xa0, 0x00, 0x00, 0x54, 0x11, 0x00, 0x80, 0x52, 0x71, 0x40, 0xa0, 0x72, 0x1f, 0x02, 0x11, 0x6b,
    0xc1, 0x01, 0x00, 0x54, 0xfd, 0x7b, 0xbc, 0xa9, 0xfd, 0x03, 0x00, 0x91, 0xe0, 0x07, 0x01, 0xa9,
    0xe2, 0x0f, 0x02, 0xa9, 0x0b, 0x00, 0x00, 0x94, 0xf0, 0x03, 0x00, 0x2a, 0xe2, 0x0f, 0x42, 0xa9,
    0xe0, 0x07, 0x41, 0xa9, 0x90, 0x00, 0x00, 0x34, 0xd1, 0x17, 0x80, 0x52, 0xf1, 0x41, 0xa0, 0x72,
    0x31, 0x08, 0x00, 0xb9, 0xfd, 0x7b, 0xc4, 0xa8, 0xff, 0x03, 0x12, 0xd1, 0x43, 0x8f, 0x20, 0x14,
])
assert len(c2_stub) == 0x60
assert bytes(c2_stub[0x34:0x38]) == bytes([0x0b, 0x00, 0x00, 0x94])
c2_stub[0x34:0x38] = enc_bl(0x1656034, syms["toggle_shutter_mode"])
c2_stub = bytes(c2_stub)

pad = (-len(code_bin)) & 15
code_bin_padded = code_bin + b"\x00" * pad

shut_pos_tramp_va = V21_BASE + len(code_bin_padded)
shut_pos_tramp_bytes = (
    enc_bl(shut_pos_tramp_va, syms["auto_resync_hook"])
    + enc_b(shut_pos_tramp_va + 4, 0x2db5d40)
    + b"\x00" * 8
)

clr_mode_va = shut_pos_tramp_va + 0x10
clr_mode_bytes = struct.pack("<IIII", 0x3900501f, 0x3900541f, 0x3900581f, 0xd65f03c0)

clr_ang_va = clr_mode_va + 0x10
clr_ang_bytes = struct.pack("<IIIIIIII",
    0xb900141f, 0xf9000c1f, 0xf900101f, 0xf900141f,
    0xf900181f, 0xd65f03c0, 0x00000000, 0x00000000)

zero_byte_va = clr_ang_va + 0x18
v21_blob = code_bin_padded + shut_pos_tramp_bytes + clr_mode_bytes + clr_ang_bytes
assert len(v21_blob) % 16 == 0
print(f"C2 stub:  0x1656000..0x1656060 (96 B)")
print(f"V21 cave: 0x{V21_BASE:x}..0x{V21_BASE + len(v21_blob):x} ({len(v21_blob)} B)")
print(f"  shut_pos_tramp=0x{shut_pos_tramp_va:x}, clr_mode=0x{clr_mode_va:x}, clr_ang=0x{clr_ang_va:x}, zero=0x{zero_byte_va:x}")
assert V21_BASE + len(v21_blob) <= 0x1657300

elf = AppElf(APPFW)
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

stub_28a9fbc = enc_adrp(0x28a9fbc, 0, zero_byte_va) + enc_add_imm(0, 0, zero_byte_va & 0xfff) + struct.pack("<I", 0xd65f03c0)

patches = []
for off in range(0, len(c2_stub), 16):
    va = 0x1656000 + off
    patches.append((va, elf.data[va:va+16], c2_stub[off:off+16]))
for off in range(0, len(v21_blob), 16):
    va = V21_BASE + off
    patches.append((va, elf.data[va:va+16], v21_blob[off:off+16]))

hook_list = [
    (0x1e79d64, bytes.fromhex("ff0312d1"), enc_b(0x1e79d64, 0x1656000)),
    (0x268448c, elf.data[0x268448c:0x2684490], enc_b(0x268448c, syms["angle_step_hook"])),
    (0x1c25654, elf.data[0x1c25654:0x1c25658], enc_bl(0x1c25654, syms["menu_set_mode_hook"])),
    (0x1c25694, elf.data[0x1c25694:0x1c25698], enc_bl(0x1c25694, syms["menu_set_angle_hook"])),
    # NEW v21: Touch / Fn / Big6 Shutter Mode switcher (MID 0x1b1 +0x80) -> switch_shutter_mode!
    (0x1bfe194, bytes.fromhex("fd7bb9a9"), enc_b(0x1bfe194, syms["ui_set_mode_hook"])),
    # Closed-loop post-commit & post-cpapp hooks:
    (0x2d9e568, bytes.fromhex("c0035fd6"), enc_b(0x2d9e568, syms["auto_resync_hook"])),
    (0x2ded56c, bytes.fromhex("f521ff17"), enc_b(0x2ded56c, shut_pos_tramp_va)),
    (0x2868e28, bytes.fromhex("c0035fd6"), enc_b(0x2868e28, clr_mode_va)),
    (0x2868e78, bytes.fromhex("c0035fd6"), enc_b(0x2868e78, clr_ang_va)),
    (0x28a9fbc, elf.data[0x28a9fbc:0x28a9fc8], stub_28a9fbc),
    (0x1befe48, elf.data[0x1befe48:0x1befe50], struct.pack("<II", 0x52800000, 0xd65f03c0)),
    (0x1b087e8, bytes.fromhex("150040b9"), struct.pack("<I", 0xb9400000)),
    (0x1b087ec, bytes.fromhex("bf060071"), struct.pack("<I", 0x7100041f)),
    (0x1b087fc, bytes.fromhex("40010035"), bytes.fromhex("1f2003d5")),
    (0x268454c, bytes.fromhex("80000035"), bytes.fromhex("1f2003d5")),
    (0x2684558, bytes.fromhex("00010034"), bytes.fromhex("08000014")),
]

print("\n=== Verify every hook instruction ===")
for va, old_b, new_b in hook_list:
    assert elf.offset(va) == va
    assert elf.data[va:va+len(old_b)] == old_b, f"Mismatch at 0x{va:x}: got {elf.data[va:va+len(old_b)].hex()}"
    ins_str = "; ".join(f"{i.mnemonic} {i.op_str}" for i in md.disasm(new_b, va))
    print(f"  0x{va:07x}: {ins_str}")
    patches.append((va, old_b, new_b))

def fmt16(b: bytes) -> str:
    padded = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in padded)

g0 = elf.data[0x0:0x10]
g1 = elf.data[0x1e79d54:0x1e79d64]
g2 = elf.data[0x268447c:0x268448c]

ld_guards = [
    (0x59f2dc8, elf.data[0x59e2dc8:0x59e2dd8]),
    (0x5997a60, elf.data[0x5987a60:0x5987a70]),
    (0x5997b18, elf.data[0x5987b18:0x5987b28]),
]
ld_writes = [
    (0x59f2e06, b"\x00\x00", b"\x01\x00"),
    (0x5997a92, b"\x00\x00", b"\x01\x00"),
    (0x5997b4a, b"\x00\x00", b"\x01\x00"),
]
for va, old_b, _ in ld_writes:
    assert elf.data[va - 0x10000 : va - 0x10000 + len(old_b)] == old_b

total_lm = 3 + len(patches)
mp_max = max(128, ((total_lm + 15) // 16) * 16)
print(f"\nmp_lm count = {total_lm}, MP_MAX = {mp_max}")

out_h = HELPER / "expected_mp_shutter_dial_c2_v21.h"
lines = [
    '/* Generated for A7C II 2.01: Shutter Angle v21 — Touch/Fn/Big6 picker (delta==0) + UI mode hook (0x1bfe194) + ExposureMode manual auto-resync + 24p std probe, 0B .data/.bss. */',
    '#define MP_DESIGN "shutter_dial_c2_v21"',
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
    f'    {{ 0x0, 16, 0, {{ {fmt16(g0)} }}, {{ {fmt16(b"")} }} }},',
    f'    {{ 0x1e79d54, 16, 0, {{ {fmt16(g1)} }}, {{ {fmt16(b"")} }} }},',
    f'    {{ 0x268447c, 16, 0, {{ {fmt16(g2)} }}, {{ {fmt16(b"")} }} }},',
]
for va, old_b, new_b in patches:
    lines.append(f'    {{ {hex(va)}, {len(old_b)}, 1, {{ {fmt16(old_b)} }}, {{ {fmt16(new_b)} }} }},')
lines.append('};')
lines.append('static const struct mp_site mp_ld[] = {')
for va, g in ld_guards:
    lines.append(f'    {{ {hex(va)}, 16, 0, {{ {fmt16(g)} }}, {{ {fmt16(b"")} }} }},')
for va, old_b, new_b in ld_writes:
    lines.append(f'    {{ {hex(va)}, {len(old_b)}, 1, {{ {fmt16(old_b)} }}, {{ {fmt16(new_b)} }} }},')
lines.append('};')
foffs = [hex(va - 0x10000) for va, _ in ld_guards] + [hex(va - 0x10000) for va, _, _ in ld_writes]
lines.append(f'static const volatile u32 mp_ld_foff[] = {{ {", ".join(foffs)} }};')
out_h.write_text("\n".join(lines) + "\n", encoding="utf8")
print(f"Wrote {out_h}")

cc_base = [
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]
for lv in (19, 20):
    out_so = HELPER_C2 / f"libJit_c2_level{lv}_shutter_dial_c2_v21.so"
    run(cc_base + [f"-DLEVEL={lv}", '-DMP_H="expected_mp_shutter_dial_c2_v21.h"',
                   "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so)], cwd=HELPER)
    data = out_so.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    print(f"BUILT {out_so.name}: {len(data)} bytes (limit 65520), SHA256={sha}")
    assert len(data) <= 65520
