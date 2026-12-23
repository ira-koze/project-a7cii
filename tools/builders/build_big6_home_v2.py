"""Compile big6_home_v1.c + session-once volatile Swipe-Down default -> cave (0x1656880..0x16568bf)
-> expected_mp_big6_home_c2_v2.h -> dual-deploy libJit_c2_level19/20_big6_home_c2_v2.so (test + kit).

Unlocks Sony's native FX3/FX2 Big6 Home Screen (scr7286_0001) on a7C II Ver. 2.01 (100% volatile RAM, 0 NVRAM writes):
  - Cave: appFw.so 0x1656880..0x16568bf (64 B padded / 128 B slice 0x1656880..0x16568ff; 0 B .data/.bss, 0 ADRP):
      1. 0x1656880: big6_clr_home_state (hooked @ 0x28a06d8, PRM_home_screen_state st @ 0x8025640, clears +0x14..+0x18)
      2. 0x165688c: big6_clr_swipe_down (hooked @ 0x286c5ec, MID 0x3eb Swipe Down st @ 0x7e72e90, clears +0x14..+0x17)
      3. 0x1656898: big6_default_swipe_down (hooked @ 0x286c5d8, Swipe Down val @ 0x7e72e88, w16+wzr only):
         Once per boot session ([0x7e72e8c] == 0 -> 1), defaults [0x7e72e88] = 0 (Open Home Screen) and
         [0x7e72e90] = 0 in volatile .bss RAM so Swipe Down opens Big6 out-of-the-box even right after
         Initialize, while respecting any subsequent user toggle between Open Home Screen (0) and Off (1).
  - Zero-NVRAM Guard:
      * 0x2a6c730: `str w1, [x0, #0x1e0]` -> `nop` (blocks 0x2a6c718 from ever copying volatile *0x286c5c8
        into NVRAM backup buffer 0x83751e0 BKID_APP_SETTING_SHOOTING_SCREEN_SWIPE_DOWN).
  - MP_LD (.data) a7C II menu visibility flags (0x0000 -> 0x0001) for MENU > Setup > Touch Operation > Shooting Screen > Swipe Down:
      1. 0x5a66ba4 (Shooting Screen container 0x5a66b58 + 0x4c a7C II visibility)
      2. 0x5a6ad16 (Swipe Down leaf 0x5a6ace8 + 0x2e mode1 -> 0x00010001 matching Swipe Left/Right/Up)
      3. 0x5a6ad26 (Swipe Down leaf 0x5a6ace8 + 0x3e a7C II visibility)
      4. 0x5a269d2 (row 0 @ 0x5a269a0 + 0x32: Open Home Screen)
      5. 0x5a26a8a (row 1 @ 0x5a26a58 + 0x32: Off)
"""
import hashlib, os, struct, subprocess, sys, tempfile
from pathlib import Path
import capstone

sys.dont_write_bytecode = True

STAGE_DIR  = Path(__file__).resolve().parent
BUILD_ROOT = STAGE_DIR.parent
OUT_HELPER = BUILD_ROOT / "out" / "helper"
OUT_C2     = BUILD_ROOT / "out" / "helper_c2"


def _resolve_mod_root() -> Path:
    env = os.environ.get("A7CII_MOD_ROOT")
    if env:
        return Path(env).expanduser().resolve()
    for cand in (STAGE_DIR, *STAGE_DIR.parents):
        if (cand / "unpacked_201").is_dir() and (cand / "a7cii-open-gate-kit-v1").is_dir():
            return cand
    raise SystemExit("Set A7CII_MOD_ROOT to workspace containing unpacked_201/ and a7cii-open-gate-kit-v1/")


MOD_ROOT  = _resolve_mod_root()
PY        = Path(os.environ.get("A7CII_PYTHON", str(MOD_ROOT / "a7cii-open-gate-test" / "windows" / ".venv" / "Scripts" / "python.exe")))
APPFW     = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
KIT_H     = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_CT6   = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"

sys.path.insert(0, str(MOD_ROOT / "sony-a7cii-feature-research" / "scripts"))
from appfw_elf import AppElf

def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    r = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout

c_file   = STAGE_DIR / "big6_home_v1.c"
ld_file  = STAGE_DIR / "big6_home_v1.ld"
_td = tempfile.TemporaryDirectory()
o_file   = Path(_td.name) / "big6_home_v1.o"
elf_file = Path(_td.name) / "big6_home_v1.elf"
bin_file = Path(_td.name) / "big6_home_v1.bin"

run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-mno-outline-atomics",
     "-Os", "-ffreestanding",
     "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
     "-fno-jump-tables", "-fomit-frame-pointer", "-Wall", "-Wextra", "-Werror",
     "-c", str(c_file), "-o", str(o_file)])

run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
     f"-Wl,-T,{ld_file}", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
     str(o_file), "-o", str(elf_file)])

run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_file), str(bin_file)])

elf_bytes = elf_file.read_bytes()
e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
e_shent, e_shnum = struct.unpack_from("<HH", elf_bytes, 0x3a)
syms = {}
for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    if struct.unpack_from("<I", elf_bytes, sh + 4)[0] == 2:
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", elf_bytes, sh + 24)
        str_off = struct.unpack_from("<Q", elf_bytes, e_shoff + sh_link * e_shent + 24)[0]
        for off in range(sh_off, sh_off + sh_sz, 24):
            st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", elf_bytes, off)
            end = elf_bytes.index(b"\x00", str_off + st_name)
            nm = elf_bytes[str_off + st_name : end].decode("ascii", "ignore")
            if nm in ("big6_clr_home_state", "big6_clr_swipe_down"):
                syms[nm] = st_val

CAVE_BASE = 0x1656880
CAVE_END  = 0x1656900  # strict 128 B slice in MEMORY_MAP_AND_VERIFICATION.md
base_code = bin_file.read_bytes()
assert len(base_code) % 4 == 0 and 24 <= len(base_code) <= 84, f"Unexpected base_code size {len(base_code)}B"
assert syms["big6_clr_home_state"] == 0x1656880
assert CAVE_BASE < syms["big6_clr_swipe_down"] < CAVE_BASE + len(base_code)

# Append big6_default_swipe_down right after base_code (28 B, 0 ADRP, 0 stack, w16+wzr only):
#   +0x00: ldr  w16, [x0, #4]      (0xb9400410)
#   +0x04: cbnz w16, +0x14         (0x350000b0)
#   +0x08: mov  w16, #1            (0x52800030)
#   +0x0c: str  w16, [x0, #4]      (0xb9000410)
#   +0x10: str  wzr, [x0]          (0xb900001f)
#   +0x14: str  wzr, [x0, #8]      (0xb900081f)
#   +0x18: ret                     (0xd65f03c0)
def_swipe_off = len(base_code)
syms["big6_default_swipe_down"] = CAVE_BASE + def_swipe_off
default_stub = struct.pack("<7I",
    0xb9400410,
    0x350000b0,
    0x52800030,
    0xb9000410,
    0xb900001f,
    0xb900081f,
    0xd65f03c0,
)
code = base_code + default_stub
pad = (-len(code)) & 15
cave_bytes = code + b"\x00" * pad
assert CAVE_BASE + len(cave_bytes) <= CAVE_END, f"Cave overflow: 0x{CAVE_BASE + len(cave_bytes):x} > 0x{CAVE_END:x}"
print("Resolved big6 symbols:", {k: hex(v) for k, v in syms.items()})
print(f"Big6 cave: 0x{CAVE_BASE:x}..0x{CAVE_BASE + len(cave_bytes):x} ({len(cave_bytes)} B / {CAVE_END - CAVE_BASE} B budget)")

def enc_b(pc, target): return struct.pack("<I", 0x14000000 | (((target - pc) // 4) & 0x3FFFFFF))
def fmt16(b: bytes):
    p = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in p)

elf = AppElf(APPFW)
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

# Verify exact Ver. 2.01 .bss offset between PRM_home_screen_state_st (0x28a06c8) and APPFW_SYSTEM_MODE (0x285f040)!
assert struct.unpack_from("<5I", elf.data, 0x285f040) == (0xb002af80, 0xd299ea01, 0x91136000, 0x8b010000, 0xd65f03c0)
assert struct.unpack_from("<5I", elf.data, 0x28a06c8) == (0x9002ad80, 0x91136000, 0x91475400, 0x9105a000, 0xd65f03c0)
assert (0x7e50000 + 0x4d8 + 0x1d5000 + 0x168) - (0x7e50000 + 0x4d8 + 0xcf50) == 0x1c8218

print("=== Disasm big6 cave (Capstone 0-ADRP / 0-LSE verification) ===")
LSE_PFX = ("ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin", "swp", "cas", "stadd", "stclr", "steor", "stset")
cave_insns = list(md.disasm(code, CAVE_BASE))
assert len(cave_insns) == len(code) // 4
for i in cave_insns:
    mn = i.mnemonic.lower()
    assert mn != "adrp", f"FATAL ADRP in cave @ 0x{i.address:x}"
    assert not any(mn.startswith(p) for p in LSE_PFX), f"FATAL LSE {mn} in cave @ 0x{i.address:x}"
    print(f"  0x{i.address:07x}: {i.bytes.hex()}  {i.mnemonic:7s} {i.op_str}")

# Strictly order cave chunks BEFORE .text patches/hooks (MP_LM_ORDERED = 1)!
patches = []
for off in range(0, len(cave_bytes), 16):
    va = CAVE_BASE + off
    patches.append((va, elf.data[va : va + 16], cave_bytes[off : off + 16]))

hooks = [
    # Zero-NVRAM guard: block 0x2a6c718 from writing volatile *0x286c5c8 to NVRAM mirror 0x83751e0
    (0x2a6c730, bytes.fromhex("01e001b9"), bytes.fromhex("1f2003d5")),
    (0x28a06d8, bytes.fromhex("c0035fd6"), enc_b(0x28a06d8, syms["big6_clr_home_state"])),
    (0x286c5ec, bytes.fromhex("c0035fd6"), enc_b(0x286c5ec, syms["big6_clr_swipe_down"])),
    (0x286c5d8, bytes.fromhex("c0035fd6"), enc_b(0x286c5d8, syms["big6_default_swipe_down"])),
]
for va, old_b, new_b in hooks:
    assert elf.offset(va) == va and elf.data[va : va + 4] == old_b, f"Stock mismatch @ 0x{va:x}"
    ins = list(md.disasm(new_b, va))[0]
    assert ins.mnemonic != "adrp"
    print(f"  Hook 0x{va:07x}: {ins.mnemonic} {ins.op_str}")
    patches.append((va, old_b, new_b))

lm_guards = [
    (0x0,       elf.data[0x0:0x10]),
    (0x28a06c8, elf.data[0x28a06c8:0x28a06d8]),
    (0x286c5c8, elf.data[0x286c5c8:0x286c5d8]),
    (0x286c5dc, elf.data[0x286c5dc:0x286c5ec]),
    (0x2a6c720, elf.data[0x2a6c720:0x2a6c730]),
]

# MP_LD (.data) a7C II visibility flags for Shooting Screen container (0x5a66b58) + MID 0x3eb (Swipe Down) + its 2 rows
ld_guards = [
    (0x5a66b58, elf.data[0x5a56b58 : 0x5a56b68]),  # Shooting Screen container header (0x2cb)
    (0x5a6ace8, elf.data[0x5a5ace8 : 0x5a5acf8]),  # SwipeDown leaf header
    (0x5a269a0, elf.data[0x5a169a0 : 0x5a169b0]),  # SwipeDown row 0 (Open Home Screen) header
]
ld_write_vas = [
    0x5a66ba4,  # Shooting Screen container + 0x4c (a7C II visibility)
    0x5a6ad16,  # SwipeDown leaf + 0x2e (mode1 -> 0x00010001 matching Swipe Left/Right/Up)
    0x5a6ad26,  # SwipeDown leaf + 0x3e (a7C II visibility)
    0x5a269d2,  # Row 0 (Open Home Screen) + 0x32
    0x5a26a8a,  # Row 1 (Off) + 0x32
]
for va in ld_write_vas:
    assert elf.data[va - 0x10000 : va - 0x10000 + 2] == b"\x00\x00", f"Expected 0x0000 at VA 0x{va:x}"
    for gva, _ in ld_guards:
        assert not (gva <= va < gva + 16), f"Guard 0x{gva:x} overlaps write 0x{va:x}"
print("Verified MP_LD writes:", [hex(v) for v in ld_write_vas])

# Verify 0 .rela.dyn / .rela.plt overlaps across ALL guards & writes (MP_LM + MP_LD)!
my_checked_bytes = set()
for va, g in lm_guards:
    my_checked_bytes.update(range(va, va + len(g)))
for va, old_b, _ in patches:
    my_checked_bytes.update(range(va, va + len(old_b)))
for va, g in ld_guards:
    my_checked_bytes.update(range(va, va + len(g)))
for va in ld_write_vas:
    my_checked_bytes.update(range(va, va + 2))

app_b = elf.data
ashoff = struct.unpack_from("<Q", app_b, 0x28)[0]
ashent, ashnum, ashstr = struct.unpack_from("<HHH", app_b, 0x3a)
asstroff = struct.unpack_from("<Q", app_b, ashoff + ashstr * ashent + 24)[0]
rela_cnt = 0
for i in range(ashnum):
    sh = ashoff + i * ashent
    ni, st, sf, sa, soff, ssz = struct.unpack_from("<IIQQQQ", app_b, sh)
    nm = app_b[asstroff + ni : app_b.index(b"\x00", asstroff + ni)].decode("ascii", "ignore")
    if nm in (".rela.dyn", ".rela.plt"):
        for off in range(soff, soff + ssz, 24):
            ro = struct.unpack_from("<Q", app_b, off)[0]
            rela_cnt += 1
            for b_va in range(ro, ro + 8):
                assert b_va not in my_checked_bytes, f"FATAL {nm} overlap at 0x{b_va:x} (r_offset=0x{ro:x})"
print(f"Relocation audit PASS: 0 overlaps across {rela_cnt} .rela.dyn/.rela.plt entries!")

OUT_HELPER.mkdir(parents=True, exist_ok=True)
OUT_C2.mkdir(parents=True, exist_ok=True)
out_h = OUT_HELPER / "expected_mp_big6_home_c2_v2.h"
lines = [
    '/* Generated for A7C II 2.01: Big6 Home Screen v2 (scr7286_0001) — Wave 25 [P3-02] sm in {2,3}-gated home_state + swipe_down inhibit clear + volatile session-once Swipe Down default @ 0x1656880 + 0x2a6c730 0-NVRAM NOP + Shooting Screen & MID 0x3eb MP_LD visibility. */',
    '#define MP_DESIGN "big6_home_c2_v2"',
    '#define MP_LIB "appFw.so"',
    '#define MP_LM_ORDERED 1',
    '#define MP_LD 1',
    '#define MP_AV_FIRST 0x38f000UL',
    '#define MP_AV_BYTES 0x3000UL',
    '#define MP_MAX 32',
    f'#define BIG6_CAVE_BYTES {len(cave_bytes)}u',
    f'#define BIG6_DEF_SWIPE_OFF 0x{def_swipe_off:x}u',
    'struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };',
    'static const struct mp_site mp_av[] = {',
    '    { 0x38f760, 16, 0, { 0x01, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x70, 0x08, 0x00, 0x00, 0x17, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },',
    '    { 0x39180c, 16, 0, { 0x86, 0x04, 0x00, 0x00, 0x74, 0x04, 0x00, 0x00, 0x77, 0x04, 0x00, 0x00, 0x7a, 0x04, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },',
    '};',
    'static const struct mp_site mp_lm[] = {',
]
for va, g in lm_guards:
    lines.append(f'    {{ {hex(va)}, {len(g)}, 0, {{ {fmt16(g)} }}, {{ {fmt16(b"")} }} }},')
for va, old_b, new_b in patches:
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
print(f"Wrote STAGED {out_h.name} (SHA256={hashlib.sha256(out_h.read_bytes()).hexdigest()})")

# Compile & run host unit tests!
test_c   = STAGE_DIR / "test_big6_home_v1.c"
test_exe = Path(_td.name) / "test_big6_home_v1.exe"
run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
     f"-I{OUT_HELPER}", str(c_file), str(test_c), "-o", str(test_exe)])
print(run([str(test_exe)]).strip())

cc_so = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-mno-outline-atomics",
    "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]
pins = {}
for lv in (19, 20):
    out_so = OUT_C2 / f"libJit_c2_level{lv}_big6_home_c2_v2.so"
    run(cc_so + [f"-DLEVEL={lv}", f'-DMP_H="{out_h.resolve().as_posix()}"',
                 "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so)], cwd=KIT_H)
    data = out_so.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    assert len(data) <= 65520
    pins[lv] = (sha, len(data))
    print(f"BUILT STAGED {out_so.name}: {len(data)} bytes (limit 65520), SHA256={sha}")

sys.path.insert(0, str(KIT_CT6.parent / "CT1_usb_first_contact"))
sys.path.insert(0, str(KIT_CT6))
import c2_level_run as c2  # noqa: E402
for lv, (sha, _) in pins.items():
    c2.PINS[(lv, "big6_home_c2_v2")] = sha
c2.install()
for lv, (sha, _) in pins.items():
    lib_bytes = (OUT_C2 / f"libJit_c2_level{lv}_big6_home_c2_v2.so").read_bytes()
    c2.R.LIB_SHA256 = sha
    c2.R.LEVEL = lv
    done = c2.R.selftest(lib_bytes)
    assert len(done) == 36, f"Expected 36 selftest cases for L{lv}, got {len(done)}"
    print(f"  c2_level_run --selftest L{lv} (big6_home_c2_v2): {len(done)}/36 PASS!")
_td.cleanup()
