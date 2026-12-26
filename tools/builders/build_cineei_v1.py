
import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import os
"""Build & compile Dual-CPU True Cine EI / Cine EI Quick (ISO 800 / 3200) for Sony a7C II Ver. 2.01:

1. CPU 2 (cpapp-b.bin — Level 16/17 `cineei_cp_c2_v1`):
   Patches the 3 static Thumb-2 `ldrb.w` BKID flag reads directly in cpapp-b.bin code to `mov.w rX, #1`:
     - VA 0x08a964e (file 0x7a164e): ldrb.w r0, [r0, #0x2d] -> mov.w r0, #1  (forwards BaseSens 1/2 instead of 0xff -> eliminates ISO 51,200 grain!)
     - VA 0x08a9e9a (file 0x7a1e9a): ldrb.w r5, [r3, #0x30] -> mov.w r5, #1  (secondary Cine EI mode gate)
     - VA 0x08a9eac (file 0x7a1eac): ldrb.w r3, [r3, #0x3d] -> mov.w r3, #1  (routes Dual Native ISO HCG/LCG through 0x8a9474)
   5 aligned 32-bit words total, 100% static code guards, ZERO dependence on runtime BKID RAM bytes!
   Also writes modding/designs/cineei_cp_c2_v1.json for run_live offline_checks().

2. CPU 1 (appFw.so — Level 19/20 `cineei_ui_c2_v1`):
   - Compiles & runs host tests on cineei_stubs_v1.c (200 B @ 0x1656900..0x16569cf, 0 B .data/.bss).
   - 7 zero-overflow getter hooks (HighBaseISO=0x14, QuickThresh=0x0d, LogShooting, BaseISO, EI Quick, ExpLow, ExpHigh).
   - 3 inline a7C II ISO 3200 fixes: 0x1b62f44 (cmp #0x14), 0x1b62f60 (mov #0x6be), 0x2da9624 (mov #0xc80).
   - HAITA[0x0654]: 0x4b30983 (.rodata 0->1) + 0x56cd908 (.data cnt 3->4) to permit LogShooting=3 (Cine EI).
   - Clean MP_LD (.data) a7C II visibility flags:
       * MID 0x09c (LogShooting): rows 3 (Cine EI Quick) & 4 (Cine EI) ONLY (no duplicate Flexible ISO row 2).
       * MID 0x1b3 (BaseISO): leaf + rows 0 (800), 2 (3200), 4 ('-') ONLY (FX3/FX30 2500 & 12800 stay hidden).
       * MID 0x1b5 (EI Quick): leaf + rows 1..19 (ISO 200..12800) ONLY (zero '${v2}.${v3}E' rows!).
       * MID 0x1b6 (ExpIdxLow): leaf + rows 1..13 (ISO 200..3200).
       * MID 0x1b7 (ExpIdxHigh): leaf + rows 7..19 (ISO 800..12800).
"""
import hashlib, json, struct, subprocess, sys
from pathlib import Path
import capstone

MOD_ROOT = _paths.MOD_ROOT
PY = _paths.PY
CPAPP = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha8_unpacked" / "cpapp-b.bin"
SENCORE = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libsencore.so"
APPFW = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
HELPER = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2 = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_DESIGNS = _paths.UPSTREAM_DIR / "windows" / "tools" / "modding" / "designs"
TEST_DESIGNS = _paths.UPSTREAM_DIR / "windows" / "tools" / "modding" / "designs"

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

def hx(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b)

def fmt16(b: bytes) -> str:
    p = b + b"\x00" * (16 - len(b))
    return hx(p)

cc_so = [
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]

# ==============================================================================
# PART 1: CPU 2 (cpapp-b.bin — cineei_cp_c2_v1, L16/L17)
# ==============================================================================
BASE = 0x108000
cp = CPAPP.read_bytes()
mdt = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)

# Thumb-2 32-bit mov.w rD, #1: hw1 = 0xf04f, hw2 = (rD << 8) | 0x01
def enc_movw_imm1(rd: int) -> bytes:
    return struct.pack("<HH", 0xf04f, (rd << 8) | 1)

cp_edits = [
    (0x08a964e, bytes.fromhex("90f82d00"), enc_movw_imm1(0), "mov.w r0, #1"),
    (0x08a9e9a, bytes.fromhex("93f83050"), enc_movw_imm1(5), "mov.w r5, #1"),
    (0x08a9eac, bytes.fromhex("93f83d30"), enc_movw_imm1(3), "mov.w r3, #1"),
]

# Build modified slices and extract exact 4-byte aligned words
cp_words = []
for start_va, end_va, check_list in [
    (0x08a9646, 0x08a9658, [(0x08a964e, "mov.w r0, #1"), (0x08a9652, "cbz r0, #0x8a9664")]),
    (0x08a9e8c, 0x08a9eb4, [(0x08a9e9a, "mov.w r5, #1"), (0x08a9ea6, "cmp r5, #1"),
                            (0x08a9eac, "mov.w r3, #1"), (0x08a9eb0, "cmp r3, #1")]),
]:
    fo = start_va - BASE
    orig = cp[fo : fo + (end_va - start_va)]
    buf = bytearray(orig)
    for eva, old_b, new_b, _ in cp_edits:
        if start_va <= eva < end_va:
            rel = eva - start_va
            assert orig[rel : rel + len(old_b)] == old_b, f"Mismatch at 0x{eva:x}"
            buf[rel : rel + len(new_b)] = new_b
    insns = list(mdt.disasm(bytes(buf), start_va))
    print(f"\n=== cpapp-b.bin patched 0x{start_va:x}..0x{end_va:x} ===")
    for i in insns:
        print(f"  0x{i.address:07x}: {i.bytes.hex():<10} {i.mnemonic} {i.op_str}")
    mnems = {(i.address, f"{i.mnemonic} {i.op_str}") for i in insns}
    for req in check_list:
        assert req in mnems, f"Missing expected insn {req} in {mnems}"
    # Collect changed 4-byte aligned words
    w_start = start_va & ~3
    w_end = (end_va + 3) & ~3
    for wva in range(w_start, w_end, 4):
        wfo = wva - BASE
        orig_w = cp[wfo : wfo + 4]
        new_w = bytearray(orig_w)
        for k in range(4):
            a = wva + k
            if start_va <= a < end_va:
                new_w[k] = buf[a - start_va]
        if bytes(new_w) != orig_w:
            cp_words.append((wva, orig_w, bytes(new_w)))

print(f"\nTotal cineei_cp_c2_v1 aligned words: {len(cp_words)}")
for wva, ow, nw in cp_words:
    print(f"  0x{wva:08x}: {ow.hex()} -> {nw.hex()}")
assert len(cp_words) == 5

cp_guards = [
    (0x08a963c, cp[0x08a963c - BASE : 0x08a963c - BASE + 16]),  # right before 0x08a964c
    (0x08a9654, cp[0x08a9654 - BASE : 0x08a9654 - BASE + 16]),  # right after 0x08a9650
    (0x08a9e88, cp[0x08a9e88 - BASE : 0x08a9e88 - BASE + 16]),  # right before 0x08a9e98
    (0x08a9eb0, cp[0x08a9eb0 - BASE : 0x08a9eb0 - BASE + 16]),  # right after 0x08a9eac
]
for gva, gb in cp_guards:
    for wva, _, _ in cp_words:
        assert not (gva <= wva < gva + len(gb)) and not (wva <= gva < wva + 4), f"Guard/write overlap: 0x{gva:x} vs 0x{wva:x}"

cp_design = "cineei_cp_c2_v1"
cp_h = HELPER / f"expected_words_{cp_design}.h"
cp_lines = [
    '/* Generated for A7C II 2.01: cineei_cp_c2_v1 — enables Dual Native ISO 800/3200 & BaseSens forwarding in cpapp-b.bin. */',
    f'#define WORDS_DESIGN "{cp_design}"',
    'struct ram_word { u32 address; u8 stock[4]; u8 changed[4]; };',
    'static const struct ram_word ram_words[] = {',
]
for wva, ow, nw in cp_words:
    cp_lines.append(f'    {{ 0x{wva:08x}, {{ {hx(ow)} }}, {{ {hx(nw)} }} }},')
cp_lines.append('};')
cp_lines.append('struct ram_guard { u32 address; u32 len; u8 bytes[16]; };')
cp_lines.append('static const struct ram_guard ram_guards[] = {')
for gva, gb in cp_guards:
    cp_lines.append(f'    {{ 0x{gva:08x}, {len(gb)}, {{ {fmt16(gb)} }} }},')
cp_lines.append('};')
cp_h.write_text("\n".join(cp_lines) + "\n", encoding="utf8")
print(f"Wrote {cp_h.name}")

cp_doc = {
    "design": cp_design,
    "build": "a7c2_201",
    "title": "Dual-CPU Cine EI / Cine EI Quick coprocessor BaseSens + Dual Native ISO 800/3200 gates",
    "kind": "ram_words",
    "artifact": "cpapp-b.bin, RAM only",
    "generated_by": "build_cineei_v1.py",
    "sites": [{"ram_address": f"0x{wva:x}", "old": ow.hex(), "new": nw.hex()} for wva, ow, nw in cp_words],
    "guards": [{"ram_address": f"0x{gva:x}", "bytes": gb.hex()} for gva, gb in cp_guards],
}
for ddir in (KIT_DESIGNS, TEST_DESIGNS):
    if ddir.is_dir():
        (ddir / f"{cp_design}.json").write_text(json.dumps(cp_doc, indent=1) + "\n", encoding="utf8")

cp_shas = {}
for lv in (16, 17):
    out_so = HELPER_C2 / f"libJit_c2_level{lv}_{cp_design}.so"
    run(cc_so + [f"-DLEVEL={lv}", f'-DWORDS_H="expected_words_{cp_design}.h"',
                 "readcheck.c", str(SENCORE), "-o", str(out_so)], cwd=HELPER)
    d = out_so.read_bytes()
    sha = hashlib.sha256(d).hexdigest()
    assert len(d) <= 65520
    print(f"BUILT {out_so.name}: {len(d)} B, SHA256={sha}")
    cp_shas[lv] = sha

# ==============================================================================
# PART 2: CPU 1 (appFw.so — cineei_ui_c2_v1, L19/L20)
# ==============================================================================
# 2a. Host-test cineei_stubs_v1.c
if not _paths.skip_host_tests():
    _test_exe = _paths.host_exe(_paths.work_dir("build_cineei_v1") / "test_cineei_stubs_v1.exe")
    run([str(PY), "-B", "-m", "ziglang", "cc", "-DHOST_TEST", "-Wall", "-Wextra", "-Werror", "-O2",
         str(_paths.find_file("test_cineei_stubs_v1.c")),
         str(_paths.find_file("cineei_stubs_v1.c")),
         str(_paths.find_file("cineei_logic.c")),
         "-o", str(_test_exe)])
    print(run([str(_test_exe)]).strip())
else:
    print("  [SKIP] Host test_cineei_stubs_v1 skipped (A7CII_SKIP_HOST_TESTS=1)")

# 2b. Cross-compile cineei_stubs_v1.c -> 0x1656900
c_file = _paths.find_file("cineei_stubs_v1.c")
ld_file = _paths.find_file("cineei_stubs_v1.ld")
o_file = (_paths.work_dir("build_cineei_v1") / "cineei_stubs_v1.o")
elf_file = (_paths.work_dir("build_cineei_v1") / "cineei_stubs_v1.elf")
bin_file = (_paths.work_dir("build_cineei_v1") / "cineei_stubs_v1.bin")

run([str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-Os", "-ffreestanding",
     "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
     "-fno-jump-tables", "-fomit-frame-pointer", "-Wall", "-Wextra", "-Werror",
     "-c", str(c_file), "-o", str(o_file)])
run([str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
     f"-Wl,-T,{ld_file}", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
     str(o_file), "-o", str(elf_file)])
run([str(PY), "-m", "ziglang", "objcopy", "-O", "binary", str(elf_file), str(bin_file)])

elf_bytes = elf_file.read_bytes()
e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
e_shent, e_shnum = struct.unpack_from("<HH", elf_bytes, 0x3a)
syms = {}
want_syms = {
    "cineei_set_highbase_3200", "cineei_set_quick_thresh", "cineei_clr_log_shooting",
    "cineei_clr_base_iso", "cineei_mask_ei_quick", "cineei_mask_exp_low", "cineei_mask_exp_high",
}
for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    if struct.unpack_from("<I", elf_bytes, sh + 4)[0] == 2:
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", elf_bytes, sh + 24)
        str_off = struct.unpack_from("<Q", elf_bytes, e_shoff + sh_link * e_shent + 24)[0]
        for off in range(sh_off, sh_off + sh_sz, 24):
            st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", elf_bytes, off)
            end = elf_bytes.index(b"\x00", str_off + st_name)
            nm = elf_bytes[str_off + st_name : end].decode("ascii", "ignore")
            if nm in want_syms:
                syms[nm] = st_val
print("\nResolved cineei symbols:", {k: hex(v) for k, v in syms.items()})
assert set(syms.keys()) == want_syms
assert syms["cineei_set_highbase_3200"] == 0x1656900

code = bin_file.read_bytes()
pad = (-len(code)) & 15
cave_bytes = code + b"\x00" * pad
CAVE_BASE = 0x1656900
assert CAVE_BASE + len(cave_bytes) <= 0x1656b00
print(f"Cine EI cave: 0x{CAVE_BASE:x}..0x{CAVE_BASE+len(cave_bytes):x} ({len(cave_bytes)} B)")

def enc_b(pc, target): return struct.pack("<I", 0x14000000 | (((target - pc) // 4) & 0x3FFFFFF))

elf = AppElf(APPFW)
appfw = elf.data
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

lm_patches = []
for off in range(0, len(cave_bytes), 16):
    va = CAVE_BASE + off
    lm_patches.append((va, appfw[va : va + 16], cave_bytes[off : off + 16]))

# 7 getter tail-branch hooks + 3 inline ISO 3200 fixes + 1 HAITA .rodata byte
RET = bytes.fromhex("c0035fd6")
inline_and_hooks = [
    (0x288e3b0, RET, enc_b(0x288e3b0, syms["cineei_set_highbase_3200"])),
    (0x2868fa4, RET, enc_b(0x2868fa4, syms["cineei_set_quick_thresh"])),
    (0x2867280, RET, enc_b(0x2867280, syms["cineei_clr_log_shooting"])),
    (0x2868f90, RET, enc_b(0x2868f90, syms["cineei_clr_base_iso"])),
    (0x2868fe0, RET, enc_b(0x2868fe0, syms["cineei_mask_ei_quick"])),
    (0x2869008, RET, enc_b(0x2869008, syms["cineei_mask_exp_low"])),
    (0x2869030, RET, enc_b(0x2869030, syms["cineei_mask_exp_high"])),
    # 3 inline ISO 3200 fixes (verified against appFw.so!)
    (0x1b62f44, bytes.fromhex("1f4c0071"), bytes.fromhex("1f500071")),  # cmp w0, #0x13 -> #0x14 (ISO 3200)
    (0x1b62f60, bytes.fromhex("a1d78052"), bytes.fromhex("c1d78052")),  # mov w1, #0x6bd -> #0x6be (ISO 3200 ResID)
    (0x2da9624, bytes.fromhex("01408652"), bytes.fromhex("01908152")),  # mov w1, #0x3200 -> #0xc80 (3200)
    # HAITA[0x0654] .rodata table entry [3] (0x4b30980..0x4b30983 in PT_LOAD[0])
    (0x4b30980, bytes.fromhex("01010100"), bytes.fromhex("01010101")),
]
print("\n=== Verify cineei_ui_c2_v1 MP_LM sites ===")
for va, old_b, new_b in inline_and_hooks:
    assert elf.offset(va) == va, f"Expected VA==foff for PT_LOAD[0] at 0x{va:x}"
    assert appfw[va : va + len(old_b)] == old_b, f"Stock mismatch at 0x{va:x}: got {appfw[va:va+len(old_b)].hex()}"
    if va != 0x4b30980:
        ins = list(md.disasm(new_b, va))[0]
        print(f"  0x{va:07x}: {ins.mnemonic} {ins.op_str}")
    else:
        print(f"  0x{va:07x}: HAITA[0x0654].tbl[0..3] {old_b.hex()} -> {new_b.hex()}")
    lm_patches.append((va, old_b, new_b))

# MP_LD (.data) writes: HAITA[0x0654].cnt (0x56cd908: 3->4) + curated clean Cine EI menu visibility flags
ld_writes = [
    (0x56cd908, b"\x03\x00", b"\x04\x00"),  # HAITA[0x0654] cnt 3 -> 4 (allow LogShooting = 3 Cine EI)
]

# Curated visibility flags (ZERO duplicate Flexible ISO row 2, ZERO FX3 2500/12800 BaseISO, ZERO '${v2}.${v3}E' rows!)
vis_vas = []
# MID 0x09c (LogShooting, leaf 0x59f2d08 already vis=1): rows 3 (Cine EI Quick) & 4 (Cine EI)
for r in (3, 4):
    vis_vas.append(0x5a683c0 + r * 0xb8 + 0x32)
# MID 0x1b3 (BaseISO, leaf 0x59c18d0): leaf + rows 0 (800), 2 (3200), 4 ('-')
vis_vas.append(0x59c18d0 + 0x3e)
for r in (0, 2, 4):
    vis_vas.append(0x5983f20 + r * 0xb8 + 0x32)
# MID 0x1b5 (EI Quick, leaf 0x5a7f040): leaf + rows 1..19 (ISO 200..12800)
vis_vas.append(0x5a7f040 + 0x3e)
for r in range(1, 20):
    vis_vas.append(0x5a33ed8 + r * 0xb8 + 0x32)
# MID 0x1b6 (ExpIdxLow, leaf 0x5a769b0): leaf + rows 1..13 (ISO 200..3200)
vis_vas.append(0x5a769b0 + 0x3e)
for r in range(1, 14):
    vis_vas.append(0x5a2c878 + r * 0xb8 + 0x32)
# MID 0x1b7 (ExpIdxHigh, leaf 0x5a7f100): leaf + rows 7..19 (ISO 800..12800)
vis_vas.append(0x5a7f100 + 0x3e)
for r in range(7, 20):
    vis_vas.append(0x5a35188 + r * 0xb8 + 0x32)

for va in sorted(set(vis_vas)):
    ld_writes.append((va, b"\x00\x00", b"\x01\x00"))
ld_writes.sort(key=lambda x: x[0])

for va, old_b, _ in ld_writes:
    assert appfw[va - 0x10000 : va - 0x10000 + len(old_b)] == old_b, f"MP_LD mismatch at VA 0x{va:x}"
print(f"Verified cineei_ui_c2_v1 MP_LD writes: {len(ld_writes)}")

lm_guards = [
    (0x0, appfw[0x0:0x10]),
    (0x288e3a0, appfw[0x288e3a0:0x288e3b0]),
    (0x2867270, appfw[0x2867270:0x2867280]),
]
ld_guards = [
    (0x59f2d08, appfw[0x59e2d08:0x59e2d18]),  # MID 0x09c LogShooting leaf header (pure u32 IDs, 0 .rela.dyn)
    (0x59c18d0, appfw[0x59b18d0:0x59b18e0]),  # BaseISO leaf header (pure u32 IDs, 0 .rela.dyn)
    (0x5a7f040, appfw[0x5a6f040:0x5a6f050]),  # ExpIdx leaf header (pure u32 IDs, 0 .rela.dyn)
]
for gva, _ in ld_guards:
    for wva, _, _ in ld_writes:
        assert not (gva <= wva < gva + 16), f"Guard 0x{gva:x} overlaps write 0x{wva:x}"

mp_max = max(80, ((max(len(lm_guards) + len(lm_patches), len(ld_guards) + len(ld_writes)) + 15) // 16) * 16)
print(f"mp_lm={len(lm_guards)+len(lm_patches)}, mp_ld={len(ld_guards)+len(ld_writes)}, MP_MAX={mp_max}")

ui_design = "cineei_ui_c2_v1"
out_h = HELPER / f"expected_mp_{ui_design}.h"
lines = [
    '/* Generated for A7C II 2.01: cineei_ui_c2_v1 — Dual-CPU True Cine EI / Cine EI Quick (ISO 800/3200, 0 grain, 0 raw EI strings). */',
    f'#define MP_DESIGN "{ui_design}"',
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
for va, old_b, new_b in lm_patches:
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
print(f"Wrote {out_h.name}")

ui_shas = {}
for lv in (19, 20):
    out_so = HELPER_C2 / f"libJit_c2_level{lv}_{ui_design}.so"
    run(cc_so + [f"-DLEVEL={lv}", f'-DMP_H="expected_mp_{ui_design}.h"',
                 "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so)], cwd=HELPER)
    d = out_so.read_bytes()
    sha = hashlib.sha256(d).hexdigest()
    assert len(d) <= 65520
    print(f"BUILT {out_so.name}: {len(d)} B, SHA256={sha}")
    ui_shas[lv] = sha

print("\n=== SUMMARY PINS (cineei) ===")
for lv, sha in cp_shas.items(): print(f'    ({lv}, "{cp_design}"): "{sha}",')
for lv, sha in ui_shas.items(): print(f'    ({lv}, "{ui_design}"): "{sha}",')
