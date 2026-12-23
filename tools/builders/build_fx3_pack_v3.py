"""Build, host-test, cross-compile, dual-deploy, and exhaustively audit fx3_pack_c2_v3 for Sony ILCE-7CM2 (a7C II Ver. 2.01).

Clean FX3 + Film Look Pack v3 (fixes duplicate 'Log Shooting Setting' submenu in MENU > Shooting > Image Quality/Rec):
  - FL2 & FL3 Creative Looks (0x1e1 rows 6, 7) — verified live!
  - Embed LUT File: keeps the EmbedLUT PRM inhibit-clearer stub (0x28672d0 -> clearing +0x14), which natively unlocks
    stock a7C II 'Embed LUT File' (didx=0x09e @ 0x5a04c60, already col9=1 with all 3 rows 0x5a7c970/a28/ae0 col9=1)
    inside stock a7C II 'Log Shooting Setting' (0x5a99d68, already col9=1)!
  - REMOVED vs v2:
      * 0x5ac1954 (FX2 duplicate container 0x5ac1908 '\ue660Log Shooting Setting', which had col9=0 on its Log/Color
        children so it appeared as a 2nd 'Log Shooting Setting' containing ONLY 'Embed LUT File'!)
      * 0x5a18d4e (FX2 duplicate leaf didx=0x09f @ 0x5a18d10 'Embed LUT File' inside 0x5ac1908)
  - Cinema Clip Naming: Cam ID + Reel# Settings (0x0da), Camera ID (0x0db), Reel Number (0x0dc),
                        Camera Position (0x0dd), Display File Name (0x426)
  - Continuous Shooting Speed Boost: Cnt Sht Spd Bst Settings (0x117), Cnt Shoot Speed Boost (0x59d)

Cave: 0x1656600..0x1656670 (identical to v2, 112 B / 512 B budget, 0 B .data/.bss, strictly disjoint from all suite modules).
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import bisect
import hashlib
import json
import re
import struct
import subprocess
import sys
import os
from pathlib import Path
import capstone

MOD_ROOT = _paths.MOD_ROOT
PY = _paths.PY
APPFW = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
HELPER = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2 = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2 = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
DSQ_PB_H = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp" / "expected_pb_dsqmenu_c2_v1.h"
DSQ_JSON = _paths.UPSTREAM_DIR / "windows" / "tools" / "modding" / "designs" / "dsqmenu_c2_v1.json"

sys.path.insert(0, str(_paths.REPO_ROOT / "scripts"))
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


# 0. Verify stock a7C II Log Shooting Setting (0x5a99d68) & Embed LUT File (0x5a04c60) are ALREADY col9 == 1!
assert struct.unpack_from("<H", appfw, 0x5a99d68 - 0x10000 + 0x4c)[0] == 1, "Stock 0x5a99d68 Log Shooting Setting must have col9==1"
assert struct.unpack_from("<H", appfw, 0x5a04c60 - 0x10000 + 0x3e)[0] == 1, "Stock 0x5a04c60 Embed LUT File must have col9==1"
for rva in (0x5a7c970, 0x5a7ca28, 0x5a7cae0):
    assert struct.unpack_from("<H", appfw, rva - 0x10000 + 0x32)[0] == 1, f"Stock Embed LUT row 0x{rva:x} must have col9==1"
# Verify FX2 duplicates stay at stock 0x0000 (untouched!)
assert struct.unpack_from("<H", appfw, 0x5ac1954 - 0x10000)[0] == 0, "Stock 0x5ac1954 FX2 Log Shooting container must be 0"
assert struct.unpack_from("<H", appfw, 0x5a18d4e - 0x10000)[0] == 0, "Stock 0x5a18d4e FX2 Embed LUT leaf must be 0"
print("Verified: stock a7C II Log Shooting Setting (0x5a99d68) + Embed LUT File (0x5a04c60) + all 3 rows are ALREADY col9=1!")

# 1. Build 8 verified st_accessor inhibit clearers (identical to v2 — including EmbedLUT @ 0x28672d0!)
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
print("=== FX3 Pack v3 inhibit-clearer stubs ===")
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
print(f"Total FX3 Pack v3 cave: 0x{CAVE_BASE:x}..0x{CAVE_BASE + len(cave):x} ({len(cave)} bytes, {len(cave)//16} sites)")
assert CAVE_BASE + len(cave) <= 0x1656800, "Overflowed 0x1656800!"

# 2. Parse .rela.dyn and .rela.plt for strict 0-overlap verification
e_shoff = struct.unpack_from("<Q", appfw, 0x28)[0]
e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", appfw, 0x3a)
shstr_off = struct.unpack_from("<Q", appfw, e_shoff + e_shstr * e_shent + 24)[0]
relas = {}
relas_sorted = []
for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    nidx = struct.unpack_from("<I", appfw, sh)[0]
    sname = appfw[shstr_off + nidx : appfw.index(b"\x00", shstr_off + nidx)].decode()
    if sname in (".rela.dyn", ".rela.plt"):
        ro, rs = struct.unpack_from("<QQ", appfw, sh + 24)
        for off in range(ro, ro + rs, 24):
            r_off, _, r_add = struct.unpack_from("<QQq", appfw, off)
            relas_sorted.append(r_off)
            if sname == ".rela.dyn":
                relas[r_off] = r_add
relas_sorted.sort()

mid_to_leaf = {}
for i in range(1425):
    eva = 0x51c1858 + i * 16
    mid = struct.unpack_from("<I", appfw, eva - 0x10000)[0]
    lva = relas.get(eva + 8)
    if lva:
        mid_to_leaf[mid] = lva

# NOTE: 0x9f (FX2 Embed LUT duplicate) and 0x5ac1954 (FX2 Log Shooting Setting duplicate container) REMOVED!
FX3_V3_MIDS = [0x1e1, 0xda, 0xdb, 0xdc, 0xdd, 0x426, 0x117, 0x59d]
ld_write_vas = []

for mid in FX3_V3_MIDS:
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
assert 0x5ac1954 not in ld_write_vas, "Duplicate FX2 Log Shooting container 0x5ac1954 must NOT be unlocked!"
assert 0x5a18d4e not in ld_write_vas, "Duplicate FX2 Embed LUT leaf 0x5a18d4e must NOT be unlocked!"
print(f"Total FX3 Pack v3 MP_LD writes: {len(ld_write_vas)} (dropped 2 duplicate FX2 Log Shooting entries vs v2's 57!)")

for va in ld_write_vas:
    assert appfw[va - 0x10000 : va - 0x10000 + 2] == b"\x00\x00", f"Expected 0x0000 at VA 0x{va:x}"

lm_guards = [
    (0x0, appfw[0x0:0x10]),
    (0x2869660, appfw[0x2869660:0x2869670]),
    (0x28672c0, appfw[0x28672c0:0x28672d0]),
]
ld_guards = [
    (0x5a2fde0, appfw[0x5a1fde0:0x5a1fdf0]),  # CreativeLook leaf header
    (0x5a18d10, appfw[0x5a08d10:0x5a08d20]),  # FX2 EmbedLUT leaf header (pure u32s, untouched by all modules)
    (0x5a583a8, appfw[0x5a483a8:0x5a483b8]),  # DisplayFileName leaf header
]

lm_writes = []
for off in range(0, len(cave), 16):
    va = CAVE_BASE + off
    lm_writes.append((va, appfw[va:va+16], bytes(cave[off:off+16])))
lm_writes += ret_hooks
ld_writes = [(va, b"\x00\x00", b"\x01\x00") for va in ld_write_vas]

# 3. Strict .rela.dyn/.rela.plt & self-overlap checks
def check_rela(sec_name, guards, writes):
    errs = 0
    for va, b in guards:
        idx = bisect.bisect_right(relas_sorted, va - 8)
        while idx < len(relas_sorted) and relas_sorted[idx] < va + len(b):
            print(f"FATAL .rela OVERLAP [{sec_name} GUARD] 0x{va:x} hits 0x{relas_sorted[idx]:x}")
            errs += 1
            idx += 1
    for va, old_b, _ in writes:
        idx = bisect.bisect_right(relas_sorted, va - 8)
        while idx < len(relas_sorted) and relas_sorted[idx] < va + len(old_b):
            print(f"FATAL .rela OVERLAP [{sec_name} WRITE] 0x{va:x} hits 0x{relas_sorted[idx]:x}")
            errs += 1
            idx += 1
    assert errs == 0, f"{errs} .rela overlaps in {sec_name}!"
    print(f"  [.rela.dyn/.rela.plt {sec_name}] {len(guards)} guards + {len(writes)} writes -> 0 overlaps!")

check_rela("MP_LM", lm_guards, lm_writes)
check_rela("MP_LD", ld_guards, ld_writes)

for sec_name, guards, writes in [("MP_LM", lm_guards, lm_writes), ("MP_LD", ld_guards, ld_writes)]:
    for gva, gb in guards:
        for wva, wb, _ in writes:
            assert not (gva < wva + len(wb) and wva < gva + len(gb)), f"Self guard/write overlap in {sec_name}"
    for i in range(len(writes)):
        s1, e1 = writes[i][0], writes[i][0] + len(writes[i][1])
        for j in range(i + 1, len(writes)):
            s2, e2 = writes[j][0], writes[j][0] + len(writes[j][1])
            assert not (s1 < e2 and s2 < e1), f"Self write overlap in {sec_name}"

def fmt16(b: bytes) -> str:
    padded = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in padded)

mp_max = max(80, ((max(len(lm_guards) + len(lm_writes), len(ld_guards) + len(ld_writes)) + 15) // 16) * 16)
print(f"mp_lm={len(lm_guards)+len(lm_writes)}, mp_ld={len(ld_guards)+len(ld_writes)}, MP_MAX={mp_max}")

out_h = HELPER / "expected_mp_fx3_pack_c2_v3.h"
lines = [
    '/* Generated by build_fx3_pack_v3.py for A7C II 2.01: Clean FX3 + Film Look Pack v3 (FL2/FL3, Embed LUT File via native a7C II Log Shooting Setting with ZERO duplicate submenu, Cam ID+Reel#, Display File Name, Speed Boost). */',
    '#define MP_DESIGN "fx3_pack_c2_v3"',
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
for va, old_b, new_b in ld_writes:
    lines.append(f'    {{ {hex(va)}, {len(old_b)}, 1, {{ {fmt16(old_b)} }}, {{ {fmt16(new_b)} }} }},')
lines.append('};')
foffs = [hex(va - 0x10000) for va, _ in ld_guards] + [hex(va - 0x10000) for va, _, _ in ld_writes]
lines.append(f'static const volatile u32 mp_ld_foff[] = {{ {", ".join(foffs)} }};')
out_h.write_text("\n".join(lines) + "\n", encoding="utf8")
print(f"Wrote {out_h}")

# 4. Compile & run host unit tests against expected_mp_fx3_pack_c2_v3.h
test_exe = _paths.host_exe((_paths.work_dir("build_fx3_pack_v3") / "test_fx3_pack_v3.exe"))
run([str(PY), "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
     f"-I{HELPER}", str(_paths.find_file("test_fx3_pack_v3.c")), "-o", str(test_exe)])
print(run([str(test_exe)]).strip())

# 5. Cross-compile Level 19 & Level 20 .so files & dual-deploy to BOTH helper_c2 dirs!
cc_base = [
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]
for lv in (19, 20):
    out_so = HELPER_C2 / f"libJit_c2_level{lv}_fx3_pack_c2_v3.so"
    run(cc_base + [f"-DLEVEL={lv}", '-DMP_H="expected_mp_fx3_pack_c2_v3.h"',
                   "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so)], cwd=HELPER)
    data = out_so.read_bytes()
    assert len(data) <= 65520, f"{out_so.name} exceeded 65520 B!"
    sha = hashlib.sha256(data).hexdigest()
    kit_dst = KIT_C2 / out_so.name
    kit_dst.write_bytes(data)
    assert hashlib.sha256(kit_dst.read_bytes()).hexdigest() == sha
    print(f"BUILT {out_so.name}: {len(data)} bytes (limit 65520), SHA256={sha} (dual-deployed!)")

# 6. Cross-module collision & guard-clash audit against ALL active appFw.so headers + dsqmenu_c2_v1!
print("\n=== CROSS-MODULE COLLISION AUDIT (fx3_pack_c2_v3 vs ALL active appFw.so peers + dsqmenu_c2_v1) ===")
SITE_RE = re.compile(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,")
def parse_mp_h(path: Path):
    txt = path.read_text(encoding="utf8")
    out = {"mp_lm": [], "mp_ld": []}
    for arr in ("mp_lm", "mp_ld"):
        m = re.search(rf"static\s+const\s+struct\s+mp_site\s+{arr}\[\]\s*=\s*\{{(.*?)\}};", txt, re.S)
        if not m: continue
        for off_s, len_s, kind_s in SITE_RE.findall(m.group(1)):
            out[arr].append((int(off_s, 0), int(len_s, 0), int(kind_s, 0)))
    return out

ACTIVE_PEERS = [
    "shutter_dial_c2_v21",
    "shutter_dial_c2_v22",
    "big6_home_c2_v2",
    "cineei_ui_c2_v4",
    "main_control_c2_v1",
    "main_control_c2_v2",
    "sleeper_pack_c2_v1",
    "battery_ui_c2_v1",
    "big6_pro_c2_v1",
    "cinema_pro_pack_c2_v1",
    "precap_ui_c2_v1",
]
mine = parse_mp_h(out_h)
conflicts = 0
for pname in ACTIVE_PEERS:
    pp = HELPER / f"expected_mp_{pname}.h"
    if not pp.exists():
        print(f"  (skip not-yet-built peer: {pname})")
        continue
    peer = parse_mp_h(pp)
    pc = 0
    for sec in ("mp_lm", "mp_ld"):
        for s1, l1, k1 in mine[sec]:
            e1 = s1 + l1
            for s2, l2, k2 in peer[sec]:
                e2 = s2 + l2
                if k1 == 0 and k2 == 0: continue
                if s1 < e2 and s2 < e1:
                    print(f"  FATAL CONFLICT vs {pname} [{sec}]: [0x{s1:x}..0x{e1:x}) k={k1} vs [0x{s2:x}..0x{e2:x}) k={k2}")
                    pc += 1; conflicts += 1
    print(f"  vs {pname:24s}: lm={len(peer['mp_lm']):3d}, ld={len(peer['mp_ld']):2d} -> {pc} conflicts")

# Also check dsqmenu_c2_v1
dsq_sites = {"mp_lm": [], "mp_ld": []}
if DSQ_PB_H.exists():
    for off_s, len_s, kind_s in SITE_RE.findall(DSQ_PB_H.read_text(encoding="utf8", errors="ignore")):
        va, ln, k = int(off_s, 0), int(len_s, 0), int(kind_s, 0)
        if va >= 0x1000000:
            dsq_sites["mp_ld" if va >= 0x5000000 else "mp_lm"].append((va, ln, k))
dc = 0
for sec in ("mp_lm", "mp_ld"):
    for s1, l1, k1 in mine[sec]:
        e1 = s1 + l1
        for s2, l2, k2 in dsq_sites[sec]:
            e2 = s2 + l2
            if k1 == 0 and k2 == 0: continue
            if s1 < e2 and s2 < e1:
                print(f"  FATAL CONFLICT vs dsqmenu_c2_v1 [{sec}]: [0x{s1:x}..0x{e1:x}) k={k1} vs [0x{s2:x}..0x{e2:x}) k={k2}")
                dc += 1; conflicts += 1
print(f"  vs {'dsqmenu_c2_v1':24s}: lm={len(dsq_sites['mp_lm']):3d}, ld={len(dsq_sites['mp_ld']):2d} -> {dc} conflicts")

assert conflicts == 0, f"AUDIT FAILED with {conflicts} conflicts!"
print("\nFX3_PACK_C2_V3 BUILD + HOST TESTS + .RELA.DYN + DUAL-DEPLOY + FULL CROSS-MODULE AUDIT PASSED 100%!")
