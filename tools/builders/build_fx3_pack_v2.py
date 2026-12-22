import os
"""Build & compile clean fx3_pack_c2_v2 (verified, playback/ISO-safe features only!):
  - FL2 & FL3 Creative Looks (0x1e1 rows 6, 7) — confirmed working live!
  - Embed LUT File (0x09f + parent container 0x5ac1954) — confirmed working live with stock Flexible ISO!
  - Cinema Clip Naming: Cam ID + Reel# Settings (0x0da), Camera ID (0x0db), Reel Number (0x0dc),
                        Camera Position (0x0dd), Display File Name (0x426)
  - Continuous Shooting Speed Boost: Cnt Sht Spd Bst Settings (0x117), Cnt Shoot Speed Boost (0x59d)

REMOVED vs v1 (confirmed FX3/FX30-only in appFw 0x1b62f20 which only accepts 0x13=2500 & 0x1a=12800, not a7C II 0x14=3200):
  - Cine EI / Cine EI Quick (0x09c extra rows) — caused sensor ISO 51,200 (0xc800) grain bug!
  - Base ISO (0x1b3), Base ISO Switch EI (0x1b4), Exposure Index (0x1b5) — caused '${v2}.${v3}E' raw template & unsticking menu!

Cave: 0x1656600..0x1656680 (100% disjoint from shutter_dial_c2_v18 0x1656000..0x1656470 & dsqmenu_c2_v1).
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

elf = AppElf(APPFW)
appfw = elf.data
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout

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

# 8 verified st_accessor inhibit clearers (all BSS spans audited — zero overflow!)
STUBS = [
    ("CreativeLook_FL2_FL3", 0x2869670, [0x26, 0x27]),
    ("EmbedLUT",             0x28672d0, [0x14]),
    ("CamIDReelSettings",    0x28678e8, [0x14]),
    ("CameraID",             0x2867910, list(range(0x14, 0x2f))),
    ("CameraPosition",       0x2867938, list(range(0x14, 0x18))),
    ("DisplayFileName",      0x286cc54, [0x14, 0x15, 0x16]),
    ("SpeedBoostSettings",   0x2867cd0, list(range(0x14, 0x1c))),
    ("SpeedBoost",           0x286d53c, list(range(0x74, 0x7d))),
]

CAVE_BASE = 0x1656600
cave = bytearray()
ret_hooks = []
print("=== FX3 Pack v2 inhibit-clearer stubs ===")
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
print(f"Total FX3 Pack v2 cave: 0x{CAVE_BASE:x}..0x{CAVE_BASE + len(cave):x} ({len(cave)} bytes, {len(cave)//16} sites)")
assert CAVE_BASE + len(cave) <= 0x1656800, "Overflowed 0x1656800!"

# Parse .rela.dyn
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

FX3_V2_MIDS = [0x1e1, 0x9f, 0xda, 0xdb, 0xdc, 0xdd, 0x426, 0x117, 0x59d]
ld_write_vas = [0x5ac1954]  # Embed LUT File parent container (+0x4c)

for mid in FX3_V2_MIDS:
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
print(f"Total FX3 Pack v2 MP_LD writes: {len(ld_write_vas)}")

FORBIDDEN_LD = {0x59f2e06, 0x5997a92, 0x5997b4a}
for va in ld_write_vas:
    assert va not in FORBIDDEN_LD, f"Collision with shutter_dial_c2_v18 at 0x{va:x}!"
    assert not (0x599e768 <= va < 0x599eb00), f"Collision with dsqmenu rows at 0x{va:x}!"
    assert not (0x59ab578 <= va < 0x59ab788), f"Collision with dsqmenu at 0x{va:x}!"
    assert not (0x5a10c08 <= va < 0x5a10cb8), f"Collision with dsqmenu at 0x{va:x}!"
    assert appfw[va - 0x10000 : va - 0x10000 + 2] == b"\x00\x00", f"Expected 0x0000 at VA 0x{va:x}"

lm_guards = [
    (0x0, appfw[0x0:0x10]),
    (0x2869660, appfw[0x2869660:0x2869670]),
    (0x28672c0, appfw[0x28672c0:0x28672d0]),
]
ld_guards = [
    (0x5a2fde0, appfw[0x5a1fde0:0x5a1fdf0]),  # CreativeLook leaf header
    (0x5a18d10, appfw[0x5a08d10:0x5a08d20]),  # EmbedLUT leaf header
    (0x5a583a8, appfw[0x5a483a8:0x5a483b8]),  # DisplayFileName leaf header
]
for gva, _ in ld_guards:
    for wva in ld_write_vas:
        assert not (gva <= wva < gva + 16), f"Guard 0x{gva:x} overlaps write 0x{wva:x}!"

def fmt16(b: bytes) -> str:
    padded = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in padded)

lm_writes = []
for off in range(0, len(cave), 16):
    va = CAVE_BASE + off
    lm_writes.append((va, appfw[va:va+16], bytes(cave[off:off+16])))
lm_writes += ret_hooks

mp_max = max(80, ((max(len(lm_guards) + len(lm_writes), len(ld_guards) + len(ld_write_vas)) + 15) // 16) * 16)
print(f"mp_lm={len(lm_guards)+len(lm_writes)}, mp_ld={len(ld_guards)+len(ld_write_vas)}, MP_MAX={mp_max}")

out_h = HELPER / "expected_mp_fx3_pack_c2_v2.h"
lines = [
    '/* Generated for A7C II 2.01: Clean FX3 + Film Look Pack v2 (FL2/FL3, Embed LUT File, Cam ID+Reel#, Display File Name, Speed Boost). */',
    '#define MP_DESIGN "fx3_pack_c2_v2"',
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

cc_base = [
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]
for lv in (19, 20):
    out_so = HELPER_C2 / f"libJit_c2_level{lv}_fx3_pack_c2_v2.so"
    run(cc_base + [f"-DLEVEL={lv}", '-DMP_H="expected_mp_fx3_pack_c2_v2.h"',
                   "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so)], cwd=HELPER)
    data = out_so.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    print(f"BUILT {out_so.name}: {len(data)} bytes (limit 65520), SHA256={sha}")
    assert len(data) <= 65520
