#!/usr/bin/env python3
"""
build_shutter_dial_v22.py (Wave 19 F-01 Staged) — Build, 3-Stage Host-Test, Capstone PIC-Audit,
and stage Level 19 & Level 20 .so binaries strictly inside wave19_fixes/shutter_fix/ (zero external edits!).
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib, os, re, struct, subprocess, sys
from pathlib import Path
import capstone

HERE     = _paths.work_dir("build_shutter_dial_v22")
MOD_ROOT = _paths.MOD_ROOT
PY       = _paths.PY
APPFW    = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
HELPER   = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_CT6  = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"

sys.dont_write_bytecode = True
sys.path.insert(0, str(_paths.REPO_ROOT / "scripts"))
from appfw_elf import AppElf


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=str(cwd or HERE), capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


# 0. Compile & run exhaustive 3-stage async host test suite!
if not _paths.skip_host_tests():
    test_c   = _paths.find_file("test_shutter_dial_v22.c")
    test_exe = _paths.host_exe(HERE / "test_shutter_dial_v22.exe")
    run([str(PY), "-B", "-m", "ziglang", "cc", "-DHOST_TEST", "-Wall", "-Wextra", "-Werror", "-O2",
         "-I" + str(MOD_ROOT), "-I" + str(_paths.SRC_DIR), "-I" + str(_paths.WORK_ROOT), str(test_c), "-o", str(test_exe)])
    print(run([str(test_exe)]).strip())
else:
    print("  [SKIP] Host test_shutter_dial_v22 skipped (A7CII_SKIP_HOST_TESTS=1)")

# 1. Cross-compile shutter_dial_v22.c (-mcmodel=tiny -> 0 ADRP, -mcpu=cortex_a53 -> 0 LSE!) -> .o -> .elf -> .bin
c_file   = _paths.find_file("shutter_dial_v22.c")
ld_file  = _paths.find_file("shutter_dial_v22.ld")
o_file   = HERE / "shutter_dial_v22.o"
elf_file = HERE / "shutter_dial_v22.elf"
bin_file = HERE / "shutter_dial_v22.bin"

run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mgeneral-regs-only", "-Oz",
     "-mcmodel=tiny", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
     "-fno-asynchronous-unwind-tables", "-fno-jump-tables", "-fomit-frame-pointer",
     "-fno-vectorize", "-fno-slp-vectorize", "-fno-unroll-loops",
     "-Wall", "-Wextra", "-Werror", "-c", str(c_file), "-o", str(o_file)])

run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
     "-Wl,-T," + str(ld_file), "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
     str(o_file), "-o", str(elf_file)])

run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_file), str(bin_file)])

# 2. Verify ELF sections (0 B .data/.bss/.got/.plt), symbols, 0 ADRP, 0 LSE, & x8 sret ABI!
elf_bytes = elf_file.read_bytes()
e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x3a)
shstr_off = struct.unpack_from("<Q", elf_bytes, e_shoff + e_shstr * e_shent + 24)[0]

syms = {}
func_ranges = []
want = (
    "toggle_shutter_mode", "angle_step_hook", "menu_set_mode_hook", "menu_set_angle_hook",
    "auto_resync_hook", "ui_set_mode_hook", "angle_inhibit_hook", "dial_mode_shutter_hook",
    "clr_mode_hook", "clr_ang_hook",
)
for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    ni, st, sf, sa, soff, ssz = struct.unpack_from("<IIQQQQ", elf_bytes, sh)
    sec_nm = elf_bytes[shstr_off + ni : elf_bytes.index(b"\x00", shstr_off + ni)].decode("ascii", "ignore")
    if sec_nm in (".data", ".bss", ".got", ".plt"):
        assert ssz == 0, f"FATAL: non-zero {sec_nm}: {ssz} B"
    if st == 2:
        sh_link = struct.unpack_from("<I", elf_bytes, sh + 40)[0]
        str_off = struct.unpack_from("<Q", elf_bytes, e_shoff + sh_link * e_shent + 24)[0]
        for off in range(soff, soff + ssz, 24):
            st_name, st_info, _, _, st_val, st_sz = struct.unpack_from("<IBBHQQ", elf_bytes, off)
            end = elf_bytes.index(b"\x00", str_off + st_name)
            name = elf_bytes[str_off + st_name : end].decode("ascii", "ignore")
            if name in want:
                syms[name] = st_val
            if (st_info & 0xf) == 2 and st_sz > 0 and 0x1656b00 <= st_val < 0x1657300:
                func_ranges.append((name, st_val, st_sz))

V22_BASE = 0x1656b00
assert set(syms.keys()) == set(want), f"Missing symbols: {set(want) - set(syms.keys())}"
assert syms["toggle_shutter_mode"] == V22_BASE

code_bin = bin_file.read_bytes()
print(f"Compiled shutter_dial_v22.bin: {len(code_bin)} bytes (0x{V22_BASE:x}..0x{V22_BASE + len(code_bin):x})")
assert V22_BASE + len(code_bin) <= 0x16572e0, f"Cave too large: {len(code_bin)} bytes"

LSE_PREFIXES = (
    "cas", "swp", "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin",
    "ldumax", "ldumin", "stadd", "stclr", "steor", "stset", "stsmax", "stsmin",
    "stumax", "stumin",
)
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
sret_ok = False
for fn_name, va, sz in func_ranges:
    insns = list(md.disasm(code_bin[va - V22_BASE : va - V22_BASE + sz], va))
    for idx, ins in enumerate(insns):
        mn = ins.mnemonic.lower()
        assert mn != "adrp", f"FATAL ADRP in {fn_name} @ 0x{ins.address:x}"
        assert not any(mn.startswith(p) for p in LSE_PREFIXES), f"FATAL LSE in {fn_name} @ 0x{ins.address:x}"
        if ins.mnemonic == "bl" and ins.op_str == "#0x2d4c500":
            prev_ops = [insns[j].op_str for j in range(max(0, idx - 6), idx)]
            assert any(op.startswith("x8,") for op in prev_ops), f"Missing x8 sret: {prev_ops}"
            sret_ok = True
assert sret_ok, "Did not find verified x8 sret call to 0x2d4c500!"
print("Capstone PIC audit PASS: 0 ADRP, 0 LSE, 0 .data/.bss/.got/.plt, x8 sret verified!")


def enc_b(pc, target):  return struct.pack("<I", 0x14000000 | (((target - pc) // 4) & 0x3FFFFFF))
def enc_bl(pc, target): return struct.pack("<I", 0x94000000 | (((target - pc) // 4) & 0x3FFFFFF))


c2_stub = bytearray([
    0x30, 0x08, 0x40, 0xb9, 0x71, 0x00, 0x80, 0x52, 0xb1, 0x42, 0xa0, 0x72, 0x1f, 0x02, 0x11, 0x6b,
    0xa0, 0x00, 0x00, 0x54, 0x11, 0x00, 0x80, 0x52, 0x71, 0x40, 0xa0, 0x72, 0x1f, 0x02, 0x11, 0x6b,
    0xc1, 0x01, 0x00, 0x54, 0xfd, 0x7b, 0xbc, 0xa9, 0xfd, 0x03, 0x00, 0x91, 0xe0, 0x07, 0x01, 0xa9,
    0xe2, 0x0f, 0x02, 0xa9, 0x0b, 0x00, 0x00, 0x94, 0xf0, 0x03, 0x00, 0x2a, 0xe2, 0x0f, 0x42, 0xa9,
    0xe0, 0x07, 0x41, 0xa9, 0x90, 0x00, 0x00, 0x34, 0xd1, 0x17, 0x80, 0x52, 0xf1, 0x41, 0xa0, 0x72,
    0x31, 0x08, 0x00, 0xb9, 0xfd, 0x7b, 0xc4, 0xa8, 0xff, 0x03, 0x12, 0xd1, 0x43, 0x8f, 0x20, 0x14,
])
c2_stub[0x34:0x38] = enc_bl(0x1656034, syms["toggle_shutter_mode"])
c2_stub = bytes(c2_stub)

pad = (-len(code_bin)) & 15
code_bin_padded = code_bin + b"\x00" * pad
shut_pos_tramp_va = V22_BASE + len(code_bin_padded)
shut_pos_tramp_bytes = (
    enc_bl(shut_pos_tramp_va, syms["auto_resync_hook"])
    + enc_b(shut_pos_tramp_va + 4, 0x2db5d40)
    + b"\x00" * 8
)
v22_blob = code_bin_padded + shut_pos_tramp_bytes
assert len(v22_blob) % 16 == 0 and V22_BASE + len(v22_blob) <= 0x1657300
print(f"V22 cave: 0x{V22_BASE:x}..0x{V22_BASE + len(v22_blob):x} ({len(v22_blob)} B / 2048 B, {0x1657300 - (V22_BASE + len(v22_blob))} B spare)")

elf = AppElf(APPFW)
patches = []
for off in range(0, len(c2_stub), 16):
    va = 0x1656000 + off
    patches.append((va, elf.data[va : va + 16], c2_stub[off : off + 16]))
for off in range(0, len(v22_blob), 16):
    va = V22_BASE + off
    patches.append((va, elf.data[va : va + 16], v22_blob[off : off + 16]))

hook_list = [
    (0x1e79d64, bytes.fromhex("ff0312d1"), enc_b(0x1e79d64, 0x1656000)),
    (0x268448c, bytes.fromhex("fd7bbaa9"), enc_b(0x268448c, syms["angle_step_hook"])),
    (0x1c25654, bytes.fromhex("ae222594"), enc_bl(0x1c25654, syms["menu_set_mode_hook"])),
    (0x1c25694, bytes.fromhex("d67b2994"), enc_bl(0x1c25694, syms["menu_set_angle_hook"])),
    (0x1bfe194, bytes.fromhex("fd7bb9a9"), enc_b(0x1bfe194, syms["ui_set_mode_hook"])),
    (0x2ded56c, bytes.fromhex("f521ff17"), enc_b(0x2ded56c, shut_pos_tramp_va)),
    (0x339703c, bytes.fromhex("c0035fd6"), enc_b(0x339703c, syms["auto_resync_hook"])),
    (0x2dbe9d4, bytes.fromhex("e27cdd97"), enc_bl(0x2dbe9d4, syms["auto_resync_hook"])),
    (0x1b08768, bytes.fromhex("a7813594"), enc_bl(0x1b08768, syms["dial_mode_shutter_hook"])),
    (0x28a9fbc, bytes.fromhex("20ad02f0"), enc_b(0x28a9fbc, syms["angle_inhibit_hook"])),
    (0x2868e28, bytes.fromhex("c0035fd6"), enc_b(0x2868e28, syms["clr_mode_hook"])),
    (0x2868e78, bytes.fromhex("c0035fd6"), enc_b(0x2868e78, syms["clr_ang_hook"])),
    (0x268454c, bytes.fromhex("80000035"), bytes.fromhex("1f2003d5")),
    (0x2684558, bytes.fromhex("00010034"), bytes.fromhex("08000014")),
]
for va, old_b, new_b in hook_list:
    assert elf.data[va : va + len(old_b)] == old_b, f"Stock mismatch at 0x{va:x}"
    patches.append((va, old_b, new_b))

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


def fmt16(b: bytes) -> str:
    padded = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in padded)


g0 = elf.data[0x0:0x10]
g1 = elf.data[0x1e79d54:0x1e79d64]
g2 = elf.data[0x268447c:0x268448c]
total_lm = 3 + len(patches)
mp_max = max(128, ((total_lm + 15) // 16) * 16)

lines = [
    '/* Generated for A7C II 2.01: Shutter Angle v22 (Wave 19 F-01 Fixed) — 0 busy drives, pending_exit_ang @ 0x804937c, 0B .data/.bss, 0 ADRP. */',
    '#define MP_DESIGN "shutter_dial_c2_v22"',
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
hdr_text = "\n".join(lines) + "\n"

out_h = HERE / "expected_mp_shutter_dial_c2_v22.h"
out_h.write_text(hdr_text, encoding="utf8")

cc_base = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]
for lv in (19, 20):
    so_name = f"libJit_c2_level{lv}_shutter_dial_c2_v22.so"
    out_so = HERE / so_name
    run(cc_base + [f"-DLEVEL={lv}", "-I" + str(HERE), "-I" + str(_paths.SRC_DIR), "-I" + str(_paths.WORK_ROOT), "-I" + str(HELPER),
                   f'-DMP_H="{out_h.as_posix()}"',
                   "-DAVCAM_PHYS=0x401000000UL", str(HELPER / "readcheck.c"), "-o", str(out_so)], cwd=HERE)
    data = out_so.read_bytes()
    assert len(data) <= 65520, f"{so_name} exceeds 65520 B: {len(data)} B"
    assert b"libJit.so\x00" in data, f"Missing DT_SONAME in {so_name}"
    for _va, _old_b, _new_b in patches:
        assert _new_b in data, f"HEADER SHADOWING: {so_name} missing Wave 23B patch @ 0x{_va:x}!"
    sha = hashlib.sha256(data).hexdigest()
    print(f"STAGED {so_name}: {len(data)} B (<= 65520, DT_SONAME=libJit.so), SHA256={sha}")

# 3. Read-only Cross-Module Collision Audit against ALL active appFw.so peers
RETIRED = {"expected_mp_lcdcycle_c2_v1.h", "expected_mp_shutter_dial_c2_v21.h", "expected_mp_shutter_dial_c2_v22.h"}
SITE_RE = re.compile(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,")
def parse_mp_sections(txt):
    out = {"lm": [], "ld": []}
    for arr in ("mp_lm", "mp_ld"):
        am = re.search(rf"static\s+const\s+struct\s+mp_site\s+{arr}\[\]\s*=\s*\{{(.*?)\}};", txt, re.S)
        if am:
            for m in SITE_RE.finditer(am.group(1)):
                out[arr[3:]].append((int(m.group(1), 0), int(m.group(2), 0), int(m.group(3), 0)))
    return out

mine = parse_mp_sections(hdr_text)
peer_files = list((KIT_CT6 / "helper").glob("expected_mp_*.h")) + list((KIT_CT6 / "helper_pp").glob("expected_pb_*.h"))
checked = 0
for hp in sorted(set(peer_files)):
    if hp.name in RETIRED:
        continue
    txt = hp.read_text(encoding="utf8", errors="ignore")
    if '"appFw.so"' not in txt:
        continue
    checked += 1
    if hp.name.startswith("expected_mp_"):
        peer = parse_mp_sections(txt)
        for sec in ("lm", "ld"):
            for s1, l1, k1 in mine[sec]:
                for s2, l2, k2 in peer[sec]:
                    if k1 == 0 and k2 == 0: continue
                    assert not (s1 < s2 + l2 and s2 < s1 + l1), f"COLLISION vs {hp.name} [{sec}]: 0x{s1:x}+{l1} vs 0x{s2:x}+{l2}"
    else:
        for m in SITE_RE.finditer(txt):
            s2, l2, k2 = int(m.group(1), 0), int(m.group(2), 0), int(m.group(3), 0)
            if s2 == 0 and k2 == 0: continue
            sec = "ld" if s2 >= 0x5000000 else "lm"
            for s1, l1, k1 in mine[sec]:
                if k1 == 0 and k2 == 0: continue
                assert not (s1 < s2 + l2 and s2 < s1 + l1), f"PB COLLISION vs {hp.name} [{sec}]: 0x{s1:x}+{l1} vs 0x{s2:x}+{l2}"
print(f"Cross-module collision audit PASS: 0 overlaps across {checked} peer appFw headers!")
