"""Build & compile Experimental Pre-Capture (TIMESHIFT) RAM-only unlock:
  1. precap_cp_c2_v1 (Level 16/17): writes [0x01a5317c] = 1 in cpapp RAM (guarded by unconditional Init_BootFactor fields 0x01a53164 & 0x01a53178).
  2. precap_ui_c2_v1 (Level 19/20): unlocks appFw.so menu 0x119..0x11b, 0x1a7 + parent containers 0x5a8895c & 0x5a595f4 + 4 st_accessor inhibit clearers.
Cave: 0x1656800..0x1656880 (100% disjoint from shutter_dial_c2_v18 & fx3_pack_c2_v1 & dsqmenu_c2_v1).
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib, struct, subprocess, sys
import os
from pathlib import Path
import capstone

MOD_ROOT = _paths.MOD_ROOT
PY = _paths.PY
UNP_LIB = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib"
APPFW = UNP_LIB / "appFw.so"
SENCORE = UNP_LIB / "libsencore.so"
HELPER = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2 = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

sys.path.insert(0, str(_paths.REPO_ROOT / "scripts"))
from appfw_elf import AppElf

def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout

cc_base = [
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]

# ==============================================================================
# PART 1: precap_cp_c2_v1 (Level 16/17 coprocessor RAM word [0x01a5317c] = 1)
# ==============================================================================
cp_h = HELPER / "expected_words_precap_cp_c2_v1.h"
cp_h.write_text("""/* Generated for A7C II 2.01: Experimental Pre-Capture (TIMESHIFT) coprocessor RAM enable ([0x01a53130 + 0x4c] = 1). */
#define WORDS_DESIGN "precap_cp_c2_v1"
struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };
static const struct ram_word ram_words[] = {
    { 0x01a5317c, { 0x00, 0x00, 0x00, 0x00 }, { 0x01, 0x00, 0x00, 0x00 } },
};
/* Unconditional Init_BootFactor fields: +0x34=1, +0x38=0 (0x01a53164, 8B) and +0x48=2 (0x01a53178, 4B) */
struct ram_guard { u32 address; u32 len; u8 bytes[16]; };
static const struct ram_guard ram_guards[] = {
    { 0x01a53164, 8, { 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },
    { 0x01a53178, 4, { 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },
};
""", encoding="utf8")
print(f"Wrote {cp_h}")

assert SENCORE.is_file(), f"Missing {SENCORE}"
for lv in (16, 17):
    out_so = HELPER_C2 / f"libJit_c2_level{lv}_precap_cp_c2_v1.so"
    run(cc_base + [f"-DLEVEL={lv}", '-DWORDS_H="expected_words_precap_cp_c2_v1.h"',
                   "readcheck.c", str(SENCORE), "-o", str(out_so)], cwd=HELPER)
    data = out_so.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    print(f"BUILT {out_so.name}: {len(data)} bytes (limit 65520), SHA256={sha}")
    assert len(data) <= 65520

# ==============================================================================
# PART 2: precap_ui_c2_v1 (Level 19/20 appFw.so menu + inhibit clearers)
# ==============================================================================
elf = AppElf(APPFW)
appfw = elf.data
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

def enc_b(pc, target):   return struct.pack("<I", 0x14000000 | (((target - pc) // 4) & 0x3FFFFFF))
def enc_strb_z(off):     return struct.pack("<I", 0x3900001f | ((off & 0xfff) << 10))
def enc_strh_z(off):     assert off % 2 == 0; return struct.pack("<I", 0x7900001f | (((off // 2) & 0xfff) << 10))
def enc_strw_z(off):     assert off % 4 == 0; return struct.pack("<I", 0xb900001f | (((off // 4) & 0xfff) << 10))
def enc_strx_z(off):     assert off % 8 == 0; return struct.pack("<I", 0xf900001f | (((off // 8) & 0xfff) << 10))
RET = struct.pack("<I", 0xd65f03c0)

def gen_clear_stub(offsets):
    rem = sorted(set(offsets))
    code = bytearray()
    while rem:
        o = rem[0]
        if o % 8 == 0 and all((o + k) in rem for k in range(8)):
            code += enc_strx_z(o); rem = [x for x in rem if not (o <= x < o + 8)]; continue
        if o % 4 == 0 and all((o + k) in rem for k in range(4)):
            code += enc_strw_z(o); rem = [x for x in rem if not (o <= x < o + 4)]; continue
        if o % 2 == 0 and (o + 1) in rem:
            code += enc_strh_z(o); rem = [x for x in rem if not (o <= x < o + 2)]; continue
        code += enc_strb_z(o); rem.remove(o)
    code += RET
    return bytes(code)

STUBS = [
    ("PreCapture",           0x2867cf8, [0x14, 0x15, 0x16]),
    ("PreCaptureRecTime",    0x2867d20, list(range(0x14, 0x29))),
    ("PreCaptureTrigger",    0x2867d48, list(range(0x14, 0x18))),
    ("PreCaptureShutterRel", 0x2868e00, list(range(0x14, 0x1b))),
]

CAVE_BASE = 0x1656800
cave = bytearray()
ret_hooks = []
print("\n=== Pre-Capture inhibit-clearer stubs ===")
for name, ret_va, offs in STUBS:
    assert appfw[ret_va:ret_va+4] == RET, f"Expected ret at 0x{ret_va:x}"
    stub_va = CAVE_BASE + len(cave)
    stub_code = gen_clear_stub(offs)
    cave += stub_code
    ins_txt = "; ".join(f"{i.mnemonic} {i.op_str}" for i in md.disasm(stub_code, stub_va))
    print(f"  {name:22s} ret=0x{ret_va:x} -> stub=0x{stub_va:x} ({len(stub_code):2d}B): {ins_txt}")
    ret_hooks.append((ret_va, RET, enc_b(ret_va, stub_va)))

while len(cave) % 16 != 0:
    cave += b"\x00"
print(f"Total Pre-Capture cave: 0x{CAVE_BASE:x}..0x{CAVE_BASE+len(cave):x} ({len(cave)} bytes)")
assert CAVE_BASE + len(cave) <= 0x1656a00

# Collect all MP_LD sites for 0x119, 0x11a, 0x11b, 0x1a7 + parent containers 0x5a8895c & 0x5a595f4
e_shoff = struct.unpack_from("<Q", appfw, 0x28)[0]
e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", appfw, 0x3a)
shstr_off = struct.unpack_from("<Q", appfw, e_shoff + e_shstr * e_shent + 24)[0]
rela_off = rela_sz = 0
for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    nidx = struct.unpack_from("<I", appfw, sh)[0]
    if appfw[shstr_off + nidx : appfw.index(b"\x00", shstr_off + nidx)].decode() == ".rela.dyn":
        rela_off, rela_sz = struct.unpack_from("<QQ", appfw, sh + 24)
relas = {}
for off in range(rela_off, rela_off + rela_sz, 24):
    ro, ri, ra = struct.unpack_from("<QQq", appfw, off)
    relas[ro] = ra

mid_to_leaf = {}
for i in range(1425):
    eva = 0x51c1858 + i * 16
    mid = struct.unpack_from("<I", appfw, eva - 0x10000)[0]
    lva = relas.get(eva + 8)
    if lva:
        mid_to_leaf[mid] = lva

ld_write_vas = [0x5a8895c, 0x5a595f4]  # PreCap & PreCapRel parent containers (+0x4c)
for mid in [0x119, 0x11a, 0x11b, 0x1a7]:
    lva = mid_to_leaf[mid]
    lf = lva - 0x10000
    cnt = struct.unpack_from("<I", appfw, lf + 0x54)[0]
    if struct.unpack_from("<H", appfw, lf + 0x3e)[0] == 0:
        ld_write_vas.append(lva + 0x3e)
    rows_va = relas.get(lva + 0x58, 0)
    for r in range(cnt):
        rva = rows_va + r * 0xb8
        if struct.unpack_from("<H", appfw, rva - 0x10000 + 0x32)[0] == 0:
            ld_write_vas.append(rva + 0x32)
ld_write_vas = sorted(set(ld_write_vas))
print(f"Total Pre-Capture MP_LD writes: {len(ld_write_vas)}")
for va in ld_write_vas:
    assert appfw[va - 0x10000 : va - 0x10000 + 2] == b"\x00\x00", f"Expected 0x0000 at 0x{va:x}"

lm_guards = [
    (0x0, appfw[0x0:0x10]),
    (0x2867ce8, appfw[0x2867ce8:0x2867cf8]),
    (0x2868df0, appfw[0x2868df0:0x2868e00]),
]
ld_guards = [
    (0x59e4108, appfw[0x59d4108:0x59d4118]),  # PreCapture leaf header
    (0x5ae6118, appfw[0x5ad6118:0x5ad6128]),  # PreCaptureShutterRel leaf header
]

def fmt16(b: bytes) -> str:
    padded = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in padded)

lm_writes = []
for off in range(0, len(cave), 16):
    va = CAVE_BASE + off
    lm_writes.append((va, appfw[va:va+16], bytes(cave[off:off+16])))
lm_writes += ret_hooks

out_h = HELPER / "expected_mp_precap_ui_c2_v1.h"
lines = [
    '/* Generated for A7C II 2.01: Experimental Pre-Capture (TIMESHIFT) UI menu unlock (0x119..0x11b, 0x1a7 + parent containers). */',
    '#define MP_DESIGN "precap_ui_c2_v1"',
    '#define MP_LIB "appFw.so"',
    '#define MP_LM_ORDERED 1',
    '#define MP_LD 1',
    '#define MP_AV_FIRST 0x38f000UL',
    '#define MP_AV_BYTES 0x3000UL',
    '#define MP_MAX 64',
    'struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };',
    'static const struct mp_site mp_av[] = {',
    '    { 0x38f760, 16, 0, { 0x01, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x70, 0x08, 0x00, 0x00, 0x17, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },',
    '    { 0x39180c, 16, 0, { 0x86, 0x04, 0x00, 0x00, 0x74, 0x04, 0x00, 0x00, 0x77, 0x04, 0x00, 0x00, 0x7a, 0x04, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },',
    '};',
    'static const struct mp_site mp_lm[] = {',
]
for va, g in lm_guards:
    lines.append(f'    {{ {hex(va)}, 16, 0, {{ {fmt16(g)} }}, {{ {fmt16(b"")} }} }},')
for va, old_b, new_b in lm_writes:
    lines.append(f'    {{ {hex(va)}, {len(old_b)}, 1, {{ {fmt16(old_b)} }}, {{ {fmt16(new_b)} }} }},')
lines.append('};')
lines.append('static const struct mp_site mp_ld[] = {')
for va, g in ld_guards:
    lines.append(f'    {{ {hex(va)}, 16, 0, {{ {fmt16(g)} }}, {{ {fmt16(b"")} }} }},')
for va in ld_write_vas:
    lines.append(f'    {{ {hex(va)}, 2, 1, {{ {fmt16(b"\x00\x00")} }}, {{ {fmt16(b"\x01\x00")} }} }},')
lines.append('};')
foffs = [hex(va - 0x10000) for va, _ in ld_guards] + [hex(va - 0x10000) for va in ld_write_vas]
lines.append(f'static const volatile u32 mp_ld_foff[] = {{ {", ".join(foffs)} }};')
out_h.write_text("\n".join(lines) + "\n", encoding="utf8")
print(f"Wrote {out_h}")

for lv in (19, 20):
    out_so = HELPER_C2 / f"libJit_c2_level{lv}_precap_ui_c2_v1.so"
    run(cc_base + [f"-DLEVEL={lv}", '-DMP_H="expected_mp_precap_ui_c2_v1.h"',
                   "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so)], cwd=HELPER)
    data = out_so.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    print(f"BUILT {out_so.name}: {len(data)} bytes (limit 65520), SHA256={sha}")
    assert len(data) <= 65520
