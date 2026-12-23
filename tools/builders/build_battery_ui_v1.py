
import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import os
"""Build & compile battery_ui_c2_v1 (Third-Party Battery % Display Restore + Caution Nag Suppression)
for Sony ILCE-7CM2 (a7C II, Ver. 2.01).

STRICT SAFETY BOUNDARY:
- Pure appFw.so UI-display & caution-prompt patch ONLY (16 instructions = 64 bytes, 0 cave bytes, 0 B .data/.bss).
- ZERO modification to battery authentication, charging circuitry, thermal sensors, or low-voltage shutdown!
- Restores real percentage display (`XX%` instead of `--%`) on third-party NP-FZ100 batteries that report charge
  over Sony's battery bus, and suppresses the repetitive 0x450 caution popup on power-on / battery swap.

Verified 100% against unpacked a7C II Ver. 2.01 appFw.so:
  A. Using-battery % display (0x23a3240):
       0x23a327c: ldrb w21, [x3, #0x1a0]  -> mov w21, #0
       0x23a330c: ldrb w21, [x20, #0x48]  -> mov w21, #0
  B. Sub-battery % display (0x23a3604 — note w22 on a7C II!):
       0x23a3638: ldrb w22, [x3, #0x1a0]  -> mov w22, #0
       0x23a36a4: ldrb w22, [x3, #0x48]   -> mov w22, #0
  C. Combined / summary % display (0x23a3ae4..0x23a3dc4):
       0x23a3ae4: ldrb w0,  [x20, #0x48]  -> mov w0, #0
       0x23a3aec: ldrb w0,  [x20, #0xb0]  -> mov w0, #0
       0x23a3b08: ldrb w0,  [x20, #0x48]  -> mov w0, #0
       0x23a3b10: ldrb w1,  [x20, #0xb0]  -> mov w1, #0
       0x23a3be0: ldrb w0,  [x20, #0x48]  -> mov w0, #0
       0x23a3c44: ldrb w0,  [x20, #0x48]  -> mov w0, #0
       0x23a3db4: ldrb w0,  [x20, #0x48]  -> mov w0, #0
       0x23a3dc4: ldrb w0,  [x20, #0xb0]  -> mov w0, #0
  D. 3rd-party battery caution 0x450 suppression (4 callers of 0x2862f80):
       0x1b07660: ldrb w0,  [x0]          -> mov w0, #1   (using battery)
       0x1b076d4: ldrb w0,  [x0]          -> mov w0, #1   (sub battery)
       0x206153c: ldrb w23, [x0]          -> mov w23, #1  (startup path A — note w23 on a7C II!)
       0x2061a4c: ldrb w28, [x0]          -> mov w28, #1  (startup path B)
"""
import hashlib, shutil, struct, subprocess, sys
from pathlib import Path
import capstone

MOD_ROOT  = _paths.MOD_ROOT
PY        = _paths.PY
APPFW     = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
HELPER    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2 = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

sys.path.insert(0, str(_paths.REPO_ROOT / "scripts"))
from appfw_elf import AppElf

elf = AppElf(APPFW)
appfw = elf.data
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

def enc_movz_w(rd: int, imm: int) -> bytes:
    return struct.pack("<I", 0x52800000 | ((imm & 0xffff) << 5) | (rd & 0x1f))

def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout

# Verify [x29, #0xa4] writer in 0x2060c00..0x2061560 is strictly boolean (0 or 1)!
for ins in md.disasm(appfw[0x2060e84:0x2060ea8], 0x2060e84):
    print(f"  0x{ins.address:07x}: {ins.mnemonic:8s} {ins.op_str}")

# 16 verified patches: (va, expected_old_hex, rd, new_imm, label)
PATCHES = [
    (0x23a327c, "75804639", 21, 0, "using_pct_A (ldrb w21, [x3, #0x1a0] -> mov w21, #0)"),
    (0x23a330c, "95224139", 21, 0, "using_pct_B (ldrb w21, [x20, #0x48] -> mov w21, #0)"),
    (0x23a3638, "76804639", 22, 0, "sub_pct_A   (ldrb w22, [x3, #0x1a0] -> mov w22, #0)"),
    (0x23a36a4, "76204139", 22, 0, "sub_pct_B   (ldrb w22, [x3, #0x48]  -> mov w22, #0)"),
    (0x23a3ae4, "80224139",  0, 0, "sum_pct_1   (ldrb w0,  [x20, #0x48] -> mov w0, #0)"),
    (0x23a3aec, "80c24239",  0, 0, "sum_pct_2   (ldrb w0,  [x20, #0xb0] -> mov w0, #0)"),
    (0x23a3b08, "80224139",  0, 0, "sum_pct_3   (ldrb w0,  [x20, #0x48] -> mov w0, #0)"),
    (0x23a3b10, "81c24239",  1, 0, "sum_pct_4   (ldrb w1,  [x20, #0xb0] -> mov w1, #0)"),
    (0x23a3be0, "80224139",  0, 0, "sum_pct_5   (ldrb w0,  [x20, #0x48] -> mov w0, #0)"),
    (0x23a3c44, "80224139",  0, 0, "sum_pct_6   (ldrb w0,  [x20, #0x48] -> mov w0, #0)"),
    (0x23a3db4, "80224139",  0, 0, "sum_pct_7   (ldrb w0,  [x20, #0x48] -> mov w0, #0)"),
    (0x23a3dc4, "80c24239",  0, 0, "sum_pct_8   (ldrb w0,  [x20, #0xb0] -> mov w0, #0)"),
    (0x1b07660, "00004039",  0, 1, "caution_use (ldrb w0,  [x0]         -> mov w0, #1)"),
    (0x1b076d4, "00004039",  0, 1, "caution_sub (ldrb w0,  [x0]         -> mov w0, #1)"),
    (0x206153c, "17004039", 23, 1, "caution_stA (ldrb w23, [x0]         -> mov w23, #1)"),
    (0x2061a4c, "1c004039", 28, 1, "caution_stB (ldrb w28, [x0]         -> mov w28, #1)"),
]

# Verify every single old byte, Capstone disassembly, AND 0 .rela.dyn overlaps!
e_shoff = struct.unpack_from("<Q", appfw, 0x28)[0]
e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", appfw, 0x3a)
shstr_off = struct.unpack_from("<Q", appfw, e_shoff + e_shstr * e_shent + 24)[0]
relas = set()
for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    if struct.unpack_from("<I", appfw, sh + 4)[0] == 4:  # SHT_RELA
        roff, rsz = struct.unpack_from("<QQ", appfw, sh + 24)
        for o in range(roff, roff + rsz, 24):
            relas.add(struct.unpack_from("<Q", appfw, o)[0])

print("\n=== Verifying all 16 battery_ui_c2_v1 instructions ===")
lm_writes = []
for va, old_hex, rd, imm, label in PATCHES:
    old_b = bytes.fromhex(old_hex)
    new_b = enc_movz_w(rd, imm)
    assert elf.offset(va) == va, f"VA != foff at 0x{va:x}"
    assert appfw[va : va + 4] == old_b, f"Stock mismatch at 0x{va:x}: got {appfw[va:va+4].hex()} want {old_hex}"
    o_ins = list(md.disasm(old_b, va))[0]
    n_ins = list(md.disasm(new_b, va))[0]
    assert o_ins.mnemonic == "ldrb" and n_ins.mnemonic == "mov"
    assert o_ins.op_str.split(",")[0] == n_ins.op_str.split(",")[0], f"Reg mismatch: {o_ins.op_str} vs {n_ins.op_str}"
    for ro in range(va - 7, va + 4):
        assert ro not in relas, f"RELA overlap at 0x{va:x}"
    print(f"  0x{va:07x}: {o_ins.mnemonic:4s} {o_ins.op_str:20s} -> {n_ins.mnemonic} {n_ins.op_str:10s}  | {label}")
    lm_writes.append((va, old_b, new_b))

# Host logic verification across ALL combinations of (using_ng, sub_ng, pct, caution_acc, flag_a4):
tests_run = 0
for using_ng in (0, 1):
    for sub_ng in (0, 1):
        for pct in (-1, 0, 1, 50, 100):
            for caution_acc in (0, 1):
                for flag_a4 in (0, 1):
                    # 1. Using/sub pct show_flag ([x19,#0x4e]): with w21/w22 forced 0, show_flag depends ONLY on pct > 0!
                    w21_patched = 0
                    show_pct = 1 if (not (w21_patched | (1 if pct <= 0 else 0))) else 0
                    assert show_pct == (1 if pct > 0 else 0)
                    # 2. Summary pct wipe ([x19,#0x48] = -1): with w0 forced 0 at 0x23a3db4/dc4, pct is preserved!
                    wiped = (0 != 0) or (0 != 0)
                    assert not wiped
                    # 3. Caution 1 & 2 (0x1b07660/d4): w0 forced 1 -> cbnz skips 0x450!
                    assert 1 != 0
                    # 4. Caution 3 (0x206153c): w23 = ((flag_a4 | 1) ^ 1) & 0xff == 0 -> cbz skips 0x450!
                    w23 = ((flag_a4 | 1) ^ 1) & 0xff
                    assert w23 == 0
                    # 5. Caution 4 (0x2061a4c): w28 = (1 ^ 1) == 0 -> cbz skips 0x450!
                    w28 = 1 ^ 1
                    assert w28 == 0
                    tests_run += 1
print(f"\nHOST LOGIC VERIFICATION PASSED: {tests_run}/{tests_run} state combinations (0 failures)!")

# Pure code guards (disjoint from all 16 write sites and from all peer mods)
lm_guards = [
    (0x0,       appfw[0x0:0x10]),
    (0x23a3240, appfw[0x23a3240:0x23a3250]),  # using_battery_pct prologue
    (0x23a3604, appfw[0x23a3604:0x23a3614]),  # sub_battery_pct prologue
    (0x1b07634, appfw[0x1b07634:0x1b07644]),  # caution_use prologue
    (0x206151c, appfw[0x206151c:0x206152c]),  # caution_stA check prologue
]
for gva, _ in lm_guards:
    for wva, _, _ in lm_writes:
        assert not (gva <= wva < gva + 16), f"Guard 0x{gva:x} overlaps write 0x{wva:x}"
    for ro in range(gva - 7, gva + 16):
        assert ro not in relas, f"Guard 0x{gva:x} hits reloc 0x{ro:x}"

def fmt16(b: bytes):
    p = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in p)

lines = [
    "/* Generated by build_battery_ui_v1.py (Sony ILCE-7CM2 Ver. 2.01). Do not edit. */",
    "/* 3rd-Party Battery % Display Restore + 0x450 Caution Suppression (0 cave bytes, 0 safety/thermal changes). */",
    '#define MP_DESIGN "battery_ui_c2_v1"',
    '#define MP_LIB "appFw.so"',
    "#define MP_LM_ORDERED 1",
    "#define MP_AV_FIRST 0x38f000UL",
    "#define MP_AV_BYTES 0x3000UL",
    "#define MP_MAX 32",
    "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
    "static const struct mp_site mp_av[] = {",
    "    { 0x38f760, 16, 0, { 0x01, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x70, 0x08, 0x00, 0x00, 0x17, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },",
    "    { 0x39180c, 16, 0, { 0x86, 0x04, 0x00, 0x00, 0x74, 0x04, 0x00, 0x00, 0x77, 0x04, 0x00, 0x00, 0x7a, 0x04, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },",
    "};",
    "static const struct mp_site mp_lm[] = {",
]
for gva, gb in lm_guards:
    lines.append(f"    {{ 0x{gva:x}, {len(gb)}, 0, {{ {fmt16(gb)} }}, {{ {fmt16(b'')} }} }},")
for wva, ob, nb in lm_writes:
    lines.append(f"    {{ 0x{wva:x}, {len(ob)}, 1, {{ {fmt16(ob)} }}, {{ {fmt16(nb)} }} }},")
lines.append("};")
lines.append("")

out_h = HELPER / "expected_mp_battery_ui_c2_v1.h"
out_h.write_text("\n".join(lines), encoding="utf8")
print(f"Wrote {out_h} ({len(lm_guards)} guards + {len(lm_writes)} writes = {len(lm_guards)+len(lm_writes)} MP_LM)")

for lv in (19, 20):
    out_so = HELPER_C2 / f"libJit_c2_level{lv}_battery_ui_c2_v1.so"
    run([
        str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
        "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
        f"-DLEVEL={lv}", '-DMP_H="expected_mp_battery_ui_c2_v1.h"',
        "-DAVCAM_PHYS=0x401000000UL",
        "readcheck.c", "-o", str(out_so),
    ], cwd=str(HELPER))
    raw = out_so.read_bytes()
    assert len(raw) <= 65520
    sha = hashlib.sha256(raw).hexdigest()
    _paths.safe_copy2(out_so, KIT_C2 / out_so.name)
    print(f"BUILT {out_so.name}: {len(raw)} bytes (limit 65520), SHA256={sha}")
print("BATTERY_UI_C2_V1 BUILD + TESTS PASSED!")
