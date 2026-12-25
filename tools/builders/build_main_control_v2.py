"""Build, host-test, cross-compile, dual-deploy, and exhaustively audit main_control_c2_v2 for Sony ILCE-7CM2 (a7C II Ver. 2.01).

Wave 6 Cinema UX Upgrade (eliminates duplicate LUT icons, puts 1-tap Cinema Scopes right next to Display LUT, preserves Stills Main 1 battery corner clearance):
  1. Movie Main 1 Dashboard (scr7001_1003, 5x4 grid, 20/20 slots filled — ZERO empty box, ZERO duplicate LUT icons!):
     - Row 1 (1,3): Shutter Mode (Speed <-> Angle, mid=0x19f) in Movie M/S/A/P/S&Q (dynamic Speed/Angle 70x60 icons!)
     - Row 1 (1,4): Compact Shutter Speed / Native FX2 Shutter Angle (mid=0x5d1) / Var. Shutter (w=2->1)
     - Row 2 (1,7..8): Native FX2 Base ISO (mid=0x1aa) + ISO/EI (mid=0x510) in Cine EI / Cine EI Quick
     - Row 4 (1,16) RIGHT NEXT TO Display LUT (1,15):
         * Cinema Scopes (mid=0x415, repurposed dead [30] 0x59fb7d8) gated by `!appfw_cond_gamma_assist()` (0x1be3258 == 0)!
         * When Log Shooting == Off (or Stills): (1,15) = Gamma Display Assist, (1,16) = Gamma Disp. Assist Typ. (100% stock!)
         * When Log Shooting != Off (Flex ISO / Cine EI Quick / Cine EI): (1,15) = Display LUT (LUT icon), (1,16) = Cinema Scopes
           with crisp native 70x60 3D Multi-Plane Scope/Graph Grid icon (0x02002f7b via Hook 3 @ 0x1b63950, 0 bytes written inside scope_osd_c2_v1!).
         * Strictly mutually exclusive with [57] Gamma Disp. Assist Typ. AND with Main 2 [65] Cinema Scopes!
         * Auto-shows whenever scope_osd_c2_v1 is loaded; auto-hides cleanly with --no-scopes or --mode menus-only!
  2. Movie Main 2 Dashboard (scr7001_1003 — ZERO duplicates, ZERO blank icons, 5 Cinema Monitoring tiles!):
     - (2,1): Stock a7C II Log Shooting Setting (mid=0x09b — ONE clean Log Shooting tile; removed duplicate 0x09c!)
     - (2,12): Shutter Mode (mid=0x19f, Flex Exposure only, crisp 70x60 Speed/Angle icons!)
     - (2,13): Marker Display (mid=0x189, repurposed truly-dead [41] 0x5a3d968 — native 70x60 On/Off icons!)
     - (2,14): De-Squeeze Display (mid=0x414, repurposed truly-dead [29] 0x5a55118 — crisp 70x60 Aspect icon 0x02004879 via Hook 3!)
     - (2,15): Zebra Display (mid=0x1e0, repurposed truly-dead [33] 0x5a3d820 — native 70x60 On/Off icons!)
     - (2,16): Peaking Display (mid=0x212, repurposed truly-dead [63] 0x5a1bf50 — native 70x60 On/Off icons!)
     - (2,17): Cinema Scopes (mid=0x415, repurposed truly-dead [65] 0x5a54fd0 — gated by `appfw_cond_gamma_assist() != 0`,
               auto-appears on Main 2 when Log Shooting == Off so Cinema Scopes is ALWAYS 1-tap on Main 1 or Main 2!)
  3. Stills Main 1 Dashboard (scr7001_1003 Stills col9 +0x54):
     - Kept 100% stock (slots 1..18 only; descriptor [67] 0x5a1c328 untouched at (0,0))!
       Ver. 2.01 view_list_shooting_setting (0x01806f1c / 0x0180b1c4..0x0180b29c) renders Sony's
       embedded view_battery ([99%] + USB plug) directly over Row 4 bottom-right (slots 19..20);
       keeping Stills Main 1 at stock max_slot=18 guarantees zero tile/battery overlap!
       Open Gate stays #1 in Cinema Lab -> G01 -> Open Gate (and customizable via Fn/Custom Key).
  4. Crisp Verified 70x60 Native Sony Icons (ALL 16 verified 70x60 flg=0xc0000000 in image_00/01/02_32_IPSX.uxc, ZERO duplicate LUT icons!):
     - Embed LUT File (0x5a04c60, Log Shooting Setting & Movie Fn): Write/Embed File leaf=0x020047de,
       On=(0x020047e9, 0x02004812), Off=(0x020047f3, 0x02004887) — 100% distinct from Display LUT!
     - Log Shooting (0x59f2d08, Movie Fn): leaf=0x02003aea (S-Log3), Off=(0x02001447, 0x0200145b Picture Profile OFF),
       FlexISO=(0x02003aea, 0x02003be8), Cine EI Quick=(0x02003ba2, 0x02003ba2), Cine EI=(0x02003b82, 0x02003b82)
     - Shutter Mode (0x59f2dc8): leaf=0x02002f7d (Shutter), Speed=(0x02002737, 0x02002737), Angle=(0x02002f7d, 0x02002f7d)
     - De-Squeeze Display (0x414): 0x02004879 via Hook 3 @ 0x1b63950 (0 bytes written inside dsqmenu_c2_v1!)
     - Cinema Scopes (0x415): 0x02002f7b (3D Multi-Plane Scope/Graph Grid, dead Pixel Shift leaf vis9=0) via Hook 3 @ 0x1b63950 (0 bytes written inside scope_osd_c2_v1!)
  5. Fn Menu (0x3e1a1c0), Movie Custom Key (0x3e3a0b8), and Custom Dial (0x3e11048):
     - Fn T4/G4 Display Option adds BOTH De-Squeeze Display (0x421, slot #7) AND Cinema Scopes (0x422, slot #8, Still+Movie)!
     - All v1 Fn Menu (ISO/EI, Base ISO, Shutter Mode, Log Shooting, Embed LUT File), Custom Key, and Custom Dial features preserved 100%!

RX cave budget: 0x1657300..0x16575ff (768 B, 0 B .data/.bss, strictly disjoint from all other suite modules).
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import bisect
import hashlib
import os
import re
import struct
import subprocess
import sys
from pathlib import Path
import capstone

STAGE_DIR = _paths.work_dir("build_main_control_v2")
MOD_ROOT = _paths.MOD_ROOT
PY = _paths.PY
UNPACKED = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked"
APPFW = UNPACKED / "lib" / "appFw.so"
# Read-only reference directories (NEVER written to by Wave 23B staged build!)
HELPER = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_PP = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_pp"
WAVE23B_BUILD = STAGE_DIR.parent


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")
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


# 0. Verify EVERY icon ID we embed exists as a real 70x60 flg=0xc0000000 resource in image_00/01/02_32_IPSX.uxc!
USED_ICONS = {
    0x02002f7d: "Shutter (leaf & Angle)",
    0x02002737: "Shutter Speed (VarShutter)",
    0x02003aea: "S-Log3 (ic1)",
    0x02003be8: "S-Log3 (ic2)",
    0x02001447: "Picture Profile OFF (Log Off ic1)",
    0x0200145b: "Picture Profile OFF (Log Off ic2)",
    0x02003ba2: "ISO/EI (Cine EI Quick)",
    0x02003b82: "Base ISO/EI (Cine EI)",
    0x020047de: "Write/Embed File (Embed LUT leaf)",
    0x020047e9: "Write/Embed File ON (ic1)",
    0x02004812: "Write/Embed File ON (ic2)",
    0x020047f3: "Write/Embed File OFF (ic1)",
    0x02004887: "Write/Embed File OFF (ic2)",
    0x02004879: "Aspect Marker (De-Squeeze)",
    0x02001d05: "Metering Mode Reticle (Cinema Scopes)",
    0x02003b52: "Rec Frame Rate (FF 4K 60p)",
    0x02002f73: "Marker Display (Cinema Frame Guides)",
    0x02000de8: "Aspect Ratio (Frame Guide Matte)",
    0x02003b43: "Select LUT (Monitor LUT)",
    0x02002396: "AF Transition Speed (Focus Rack A-B)",
    0x02002290: "Creative Look (Film Recipes)",
    0x0200483f: "Crop Frame (Pano Crop XPAN)",
    0x02000de0: "Picture Effect (Stills FX)",
    0x0200485b: "Select Finder/Monitor (Cinema HUD)",
    0x02004b57: "4K AoV Frame (Open Gate)",
}
assert 0x02002f7b not in USED_ICONS, "FATAL: Pixel Shift icon 0x02002f7b must NOT be reused!"
assert 0x02002f72 not in USED_ICONS, "FATAL: Audio Level icon 0x02002f72 must NOT be reused!"
uxc_blobs = [(fn, (UNPACKED / "share" / "app" / fn).read_bytes())
             for fn in ("image_00_32_IPSX.uxc", "image_01_32_IPSX.uxc", "image_02_32_IPSX.uxc")]
print(f"=== Verify ALL {len(USED_ICONS)} icon IDs exist as 70x60 (flg=0xc0000000) in image_*.uxc ===")
for ic, lbl in sorted(USED_ICONS.items()):
    pat = struct.pack("<I", ic + 0x18000000)
    ok = False
    for fn, blob in uxc_blobs:
        pos = blob.find(pat, 0, 0x80000)
        if pos >= 0:
            rid, flg, w, h, sz, _ = struct.unpack_from("<IIHHII", blob, pos)
            if flg == 0xc0000000 and w == 70 and h == 60 and sz > 0:
                print(f"  OK  0x{ic:08x} ({lbl:28s}) -> {fn[:8]} {w}x{h} sz={sz}")
                ok = True
                break
    assert ok, f"FATAL: icon 0x{ic:08x} ({lbl}) not found as 70x60 in image_*.uxc!"

# 1. Compile and run host unit tests (strictly inside STAGE_DIR)
test_c = _paths.find_file("test_main_control_v2.c")
c_file = _paths.find_file("main_control_v2.c")
test_exe = _paths.host_exe(STAGE_DIR / "test_main_control_v2.exe")
run([str(PY), "-B", "-m", "ziglang", "cc", "-DHOST_TEST", "-Wall", "-Wextra", "-Werror", "-O2",
     str(test_c), str(c_file), "-o", str(test_exe)])
print(run([str(test_exe)]).strip())

# 2. Cross-compile main_control_v2.c -> .o -> .elf -> .bin (strictly 0 B .data/.bss, ARMv8.0 Cortex-A53, 0 ADRP, 0 LSE)
ld_file = _paths.find_file("main_control_v2.ld")
o_file = STAGE_DIR / "main_control_v2.o"
elf_file = STAGE_DIR / "main_control_v2.elf"
bin_file = STAGE_DIR / "main_control_v2.bin"

run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-Oz",
     "-mcmodel=tiny", "-ffreestanding",
     "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
     "-fno-jump-tables", "-fomit-frame-pointer", "-Wall", "-Wextra", "-Werror",
     "-c", str(c_file), "-o", str(o_file)])
run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-nostdlib",
     f"-Wl,-T,{ld_file}", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
     str(o_file), "-o", str(elf_file)])
run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf_file), str(bin_file)])

# Resolve entry symbols from ELF symtab
elf_bytes = elf_file.read_bytes()
e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
e_shent, e_shnum = struct.unpack_from("<HH", elf_bytes, 0x3a)
syms = {}
want_syms = {
    "main_desc_cond_tramp",
    "main_ev_to_mid_hook",
    "main_leaf_icon_tramp",
}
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
CAVE_LIMIT = 0x16573e0  # Hard stop before markers_og_c2_v1 Slice A @ 0x16573e0!
print("\nResolved cave symbols:", {k: hex(v) for k, v in sorted(syms.items())})
assert set(syms.keys()) == want_syms
assert syms["main_desc_cond_tramp"] == CAVE_BASE

code_raw = bin_file.read_bytes()
cave_bytes = code_raw + b"\x00" * ((-len(code_raw)) & 15)
assert CAVE_BASE + len(cave_bytes) <= CAVE_LIMIT, f"Cave overflow: {len(cave_bytes)} B (limit {CAVE_LIMIT - CAVE_BASE} B)"
print(f"RX cave: 0x{CAVE_BASE:x}..0x{CAVE_BASE + len(cave_bytes):x} ({len(code_raw)} B code+rodata, {len(cave_bytes)} B padded / {CAVE_LIMIT - CAVE_BASE} B budget)")

LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
# Disassemble code up to the compact 44 B CINEMA_LAB_ICONS .rodata table at the tail
code_end_va = CAVE_BASE + len(code_raw) - 44
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
print("\n=== Capstone disassembly of main_control_v2 RX cave (verify 0 ADRP & 0 LSE!) ===")
for ins in md.disasm(code_raw[:len(code_raw) - 44], CAVE_BASE):
    print(f"  0x{ins.address:07x}: {ins.mnemonic:8s} {ins.op_str}")
    assert ins.mnemonic != "adrp", f"FATAL: ADRP found in cave at 0x{ins.address:x}!"
    assert not any(ins.mnemonic.startswith(p) for p in LSE_PREFIXES), f"FATAL: ARMv8.1 LSE {ins.mnemonic} at 0x{ins.address:x}!"

# 3. Load appFw.so & .rela.dyn / .rela.plt for verification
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


def fw_lm(va, n):
    assert va + n <= 0x51a6cff
    return appfw[va : va + n]


def fw_ld(va, n):
    assert 0x51b7718 <= va and va + n <= 0x5f63fb8
    foff = va - 0x10000
    return appfw[foff : foff + n]


# Verify ALL 8 repurposed Movie descriptors are (0,0) on BOTH a7C II Stills (+0x54) AND a7C II Movie (+0xec)!
# Note: Descriptor [67] (0x5a1c328) is deliberately left untouched stock (0,0) so Stills Main 1 stays at
# stock max_slot=18 and NEVER collides with Sony's embedded view_battery widget in Row 4 bottom-right!
REPURPOSED_DESCS = [
    (13, 0x5998238, "Shutter Mode M1 (1,3)"),
    (30, 0x59fb7d8, "Cinema Scopes M1 (1,16)"),
    (65, 0x5a54fd0, "Cinema Scopes M2 (2,17)"),
    (69, 0x5a25820, "Shutter Mode M2 (2,12)"),
    (41, 0x5a3d968, "Marker Display M2 (2,13)"),
    (29, 0x5a55118, "De-Squeeze Display M2 (2,14)"),
    (33, 0x5a3d820, "Zebra Display M2 (2,15)"),
    (63, 0x5a1bf50, "Peaking Display M2 (2,16)"),
]
for idx, dva, lbl in REPURPOSED_DESCS:
    sp, ss = struct.unpack_from("<II", fw_ld(dva + 0x54, 8))
    mp, ms = struct.unpack_from("<II", fw_ld(dva + 0xec, 8))
    assert (sp, ss) == (0, 0), f"Descriptor [{idx}] {lbl} is NOT dead in a7C II Stills: ({sp},{ss})!"
    assert (mp, ms) == (0, 0), f"Descriptor [{idx}] {lbl} is NOT dead in a7C II Movie: ({mp},{ms})!"
# Build-time Stills Main 1 battery corner clearance proof (0x05c1ed98: all 73 descriptors, col 9 +0x54):
stills_m1_max_slot = 0
for _di in range(73):
    _dptr = struct.unpack_from("<Q", fw_ld(0x5c1ed98 + _di * 8, 8))[0]
    _sp, _ss = struct.unpack_from("<II", fw_ld(_dptr + 0x54, 8))
    if _sp == 1 and _ss > stills_m1_max_slot:
        stills_m1_max_slot = _ss
assert stills_m1_max_slot == 18, f"Expected stock a7C II Stills Main 1 max_slot==18, got {stills_m1_max_slot}!"
print(f"Verified all {len(REPURPOSED_DESCS)} repurposed Movie descriptors are 100% (0,0) and Stills Main 1 stays stock max_slot={stills_m1_max_slot} (slots 19..20 clear for view_battery)!")

# 4. Build ordered MP_LM list: guards -> cave chunks -> 3 hooks -> Fn/CK/Dial item data -> group counts
lm_guards = [
    (0x0,       fw_lm(0x0, 16)),
    (0x1b60738, fw_lm(0x1b60738, 16)),  # right before Main 1/2 cond blr hook @ 0x1b60750
    (0x1b6c930, fw_lm(0x1b6c930, 16)),  # right before ev->mid bl hook @ 0x1b6c944
    (0x1b6393c, fw_lm(0x1b6393c, 16)),  # right before leaf_icon ldr hook @ 0x1b63950
    (0x3e1f704, fw_lm(0x3e1f704, 16)),  # Fn T1/G0 Exposure item #0 (ISO)
    (0x3e541ec, fw_lm(0x3e541ec, 16)),  # right before CK T1/G0 Exposure header
    (0x3e1235c, fw_lm(0x3e1235c, 16)),  # Custom Dial ISO item right before ISO/EI
]

lm_writes = []
# (a) RX cave chunks FIRST (exact stock bytes from .rela.dyn tail!)
for off in range(0, len(cave_bytes), 16):
    va = CAVE_BASE + off
    lm_writes.append((va, fw_lm(va, 16), cave_bytes[off : off + 16]))

# (b) Three 4-byte .text hooks (strictly AFTER cave is populated!)
hooks = [
    (0x1b60750, bytes.fromhex("00003fd6"), enc_bl(0x1b60750, syms["main_desc_cond_tramp"])),  # blr x0
    (0x1b6c944, bytes.fromhex("1fc9ff97"), enc_bl(0x1b6c944, syms["main_ev_to_mid_hook"])),   # bl 0x1b5edc0
    (0x1b63950, bytes.fromhex("146040b9"), enc_bl(0x1b63950, syms["main_leaf_icon_tramp"])),  # ldr w20, [x0, #0x60]
]
print("\n=== Verify .text hooks ===")
for va, old_b, new_b in hooks:
    assert fw_lm(va, len(old_b)) == old_b, f"Hook stock mismatch at 0x{va:x}: got {fw_lm(va, len(old_b)).hex()}"
    i_old = list(md.disasm(old_b, va))[0]
    i_new = list(md.disasm(new_b, va))[0]
    print(f"  0x{va:07x}: '{i_old.mnemonic} {i_old.op_str}' -> '{i_new.mnemonic} {i_new.op_str}'")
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
    # T4/G4 Display Option: new slot #7 De-Squeeze Display (0x421) + slot #8 Cinema Scopes (0x422), then count 7->9
    (0x3e3126c, struct.pack("<I", 0), struct.pack("<I", 0x421)),       # didx = De-Squeeze Display
    (0x3e3128b, b"\x00\x00", b"\x01\x01"),                             # col9 Still+Movie=(1,1)
    (0x3e312ac, struct.pack("<I", 0), struct.pack("<I", 0x422)),       # didx = Cinema Scopes
    (0x3e312cb, b"\x00\x00", b"\x01\x01"),                             # col9 Still+Movie=(1,1)
    (0x3e310a8, struct.pack("<I", 7), struct.pack("<I", 9)),           # count 7 -> 9
]

# (d) Movie Custom Key (0x3e3a0b8) — T1/G0 Exposure (disjoint from dsqmenu & cinema_pro_pack!)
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
    (0x3e123f9, b"\x00\x00\x00\x00\x00", b"\x01\x01\x01\x00\x00"),
]

for va, old_b, new_b in fn_writes + ck_writes + dial_writes:
    actual = fw_lm(va, len(old_b))
    assert actual == old_b, f"MP_LM mismatch at 0x{va:x}: expected {old_b.hex()}, got {actual.hex()}"
    lm_writes.append((va, old_b, new_b))

# 5. Build MP_LD list (.data / .data.rel.ro — ZERO .rela.dyn overlaps, ZERO peer collisions!)
FF4 = struct.pack("<I", 0xffffffff)
FF8 = struct.pack("<II", 0xffffffff, 0xffffffff)

ld_guards = [
    (0x5ab4e08, fw_ld(0x5ab4e08, 16)),  # AngleTile (0x5df) leaf header (pure u32 string IDs)
    (0x5a04c60, fw_ld(0x5a04c60, 16)),  # Embed LUT File (0x09e) leaf header
    (0x5a07800, fw_ld(0x5a07800, 16)),  # Main 1 desc [4] Shutter Angle Flex header
]

ld_writes = [
    # --- AngleTile (0x5df, mid=0x5d1) leaf visibility col 9: 0 -> 1 ---
    (0x5ab4e46, b"\x00\x00", b"\x01\x00"),

    # --- Shutter Mode (0x1a8, mid=0x19f, leaf 0x59f2dc8, rows 0x5997a60/b18) ---
    (0x59f2de0, struct.pack("<II", 0x20000001, 0x20000001), struct.pack("<II", 0x021600c7, 0x021600c8)),
    (0x59f2dec, struct.pack("<I", 0x4b7), struct.pack("<I", 0xd4)),
    (0x59f2e28, FF4, struct.pack("<I", 0x02002f7d)),                                       # leaf+0x60: 70x60 Shutter
    (0x5997aa8, FF8, struct.pack("<II", 0x02002737, 0x02002737)),                          # row[0] Speed: 70x60 Shutter Speed
    (0x5997b60, FF8, struct.pack("<II", 0x02002f7d, 0x02002f7d)),                          # row[1] Angle: 70x60 Shutter/Rotary

    # --- Log Shooting (0x09c, leaf 0x59f2d08, rows 0x5a683c0..0x5a686a0) — Fn Menu crisp dynamic icons! ---
    (0x59f2d2c, struct.pack("<I", 0x4b7), struct.pack("<I", 0xd4)),
    (0x59f2d68, FF4, struct.pack("<I", 0x02003aea)),                                       # leaf+0x60: 70x60 S-Log3
    (0x5a68408, FF8, struct.pack("<II", 0x02001447, 0x0200145b)),                          # row[0] Off: 70x60 Picture Profile OFF (distinct from LUT OFF!)
    (0x5a684c0, FF8, struct.pack("<II", 0x02003aea, 0x02003be8)),                          # row[1] On (Flex ISO): S-Log3
    (0x5a68578, FF8, struct.pack("<II", 0x02003aea, 0x02003be8)),                          # row[2] Flexible ISO: S-Log3
    (0x5a68630, FF8, struct.pack("<II", 0x02003ba2, 0x02003ba2)),                          # row[3] Cine EI Quick: ISO/EI
    (0x5a686e8, FF8, struct.pack("<II", 0x02003b82, 0x02003b82)),                          # row[4] Cine EI: Base ISO/EI

    # --- Embed LUT File (0x09e, leaf 0x5a04c60, rows 0x5a7c970/a28) — distinct Write/Embed File icons (ZERO overlap with Display LUT!) ---
    (0x5a04c84, struct.pack("<I", 0x4b7), struct.pack("<I", 0xd4)),
    (0x5a04cc0, FF4, struct.pack("<I", 0x020047de)),                                       # leaf+0x60: 70x60 Write/Embed File
    (0x5a7c9b8, FF8, struct.pack("<II", 0x020047e9, 0x02004812)),                          # row[0] On: 70x60 Write/Embed File ON
    (0x5a7ca70, FF8, struct.pack("<II", 0x020047f3, 0x02004887)),                          # row[1] Off: 70x60 Write/Embed File OFF

    # --- Main 1 Dashboard (0x5c1ed98): 20/20 slots filled (Cinema Scopes right next to Display LUT, ZERO duplicate LUT icons!) ---
    # [3] Shutter Speed SM (0x5a672a8): w 2->1, M28 (1,3)->(1,4)
    (0x5a672b0, struct.pack("<I", 2), struct.pack("<I", 1)),
    (0x5a67394, struct.pack("<II", 1, 3), struct.pack("<II", 1, 4)),
    # [4] Shutter Angle Flex (0x5a07800): M28 (0,0)->(1,4)
    (0x5a078ec, struct.pack("<II", 0, 0), struct.pack("<II", 1, 4)),
    # [5] Shutter Angle SM (0x5a25968): w 2->1, M28 (0,0)->(1,4)
    (0x5a25970, struct.pack("<I", 2), struct.pack("<I", 1)),
    (0x5a25a54, struct.pack("<II", 0, 0), struct.pack("<II", 1, 4)),
    # [7] Var. Shutter Set. SM (0x5a32c50): w 2->1, M28 (1,3)->(1,4)
    (0x5a32c58, struct.pack("<I", 2), struct.pack("<I", 1)),
    (0x5a32d3c, struct.pack("<II", 1, 3), struct.pack("<II", 1, 4)),
    # [13] Repurposed dead ND Filter (0x5998238): mid 0x1b3->0x19f (Shutter Mode), M28 (0,0)->(1,3) [!Flex via hook]
    (0x599823c, struct.pack("<I", 0x1b3), struct.pack("<I", 0x19f)),
    (0x5998324, struct.pack("<II", 0, 0), struct.pack("<II", 1, 3)),
    # [19] FX2 Base ISO (0x5993360): M28 (0,0)->(1,7) [Cine EI / Cine EI Quick]
    (0x599344c, struct.pack("<II", 0, 0), struct.pack("<II", 1, 7)),
    # [20] FX2 ISO/EI (0x59da9d8): M28 (0,0)->(1,8) [Cine EI / Cine EI Quick]
    (0x59daac4, struct.pack("<II", 0, 0), struct.pack("<II", 1, 8)),
    # [30] Repurposed dead desc (0x59fb7d8): mid 0x0bc->0x415 (Cinema Scopes), M28 (0,0)->(1,16) [!gamma_assist via hook!]
    #      Sits RIGHT NEXT TO Display LUT (1,15) whenever Log Shooting != Off; yields (1,16) to [57] when Log == Off!
    (0x59fb7dc, struct.pack("<I", 0x0bc), struct.pack("<I", 0x415)),
    (0x59fb8c4, struct.pack("<II", 0, 0), struct.pack("<II", 1, 16)),

    # --- Stills Main 1 Dashboard (col9 +0x54): 100% stock (slots 1..18) ---
    # Descriptor [67] (0x5a1c328) deliberately untouched so Row 4 slots 19..20 remain clear
    # for Sony's embedded view_battery ([99%] + USB plug) in view_list_shooting_setting!

    # --- Main 2 Dashboard (0x5c1ed98): ZERO duplicate Log Shooting, ZERO blank icons, 5 Cinema Monitoring tiles! ---
    # [69] Repurposed dead Mic Directivity (0x5a25820): mid 0x155->0x19f (Shutter Mode), M28 (0,0)->(2,12) [Flex via hook]
    (0x5a25824, struct.pack("<I", 0x155), struct.pack("<I", 0x19f)),
    (0x5a2590c, struct.pack("<II", 0, 0), struct.pack("<II", 2, 12)),
    # [41] Repurposed dead Flash Timing (0x5a3d968): mid 0x1ce->0x189 (Marker Display, native 70x60 icons!), M28 (0,0)->(2,13)
    (0x5a3d96c, struct.pack("<I", 0x1ce), struct.pack("<I", 0x189)),
    (0x5a3da54, struct.pack("<II", 0, 0), struct.pack("<II", 2, 13)),
    # [29] Repurposed dead desc (0x5a55118): mid 0x0a2->0x414 (De-Squeeze Display, auto-shows w/ dsqmenu, 0x02004879 via hook!), M28 (0,0)->(2,14)
    (0x5a5511c, struct.pack("<I", 0x0a2), struct.pack("<I", 0x414)),
    (0x5a55204, struct.pack("<II", 0, 0), struct.pack("<II", 2, 14)),
    # [33] Repurposed dead Drive Mode alt (0x5a3d820): mid 0x10a->0x1e0 (Zebra Display, native 70x60 icons!), M28 (0,0)->(2,15)
    (0x5a3d824, struct.pack("<I", 0x10a), struct.pack("<I", 0x1e0)),
    (0x5a3d90c, struct.pack("<II", 0, 0), struct.pack("<II", 2, 15)),
    # [63] Repurposed dead Fixed/Var Select (0x5a1bf50): mid 0x076->0x212 (Peaking Display, native 70x60 icons!), M28 (0,0)->(2,16)
    (0x5a1bf54, struct.pack("<I", 0x076), struct.pack("<I", 0x212)),
    (0x5a1c03c, struct.pack("<II", 0, 0), struct.pack("<II", 2, 16)),
    # [65] Repurposed dead desc (0x5a54fd0): mid 0x09f->0x415 (Cinema Scopes when Log == Off, 0x02002f7b via hook!), M28 (0,0)->(2,17)
    (0x5a54fd4, struct.pack("<I", 0x09f), struct.pack("<I", 0x415)),
    (0x5a550bc, struct.pack("<II", 0, 0), struct.pack("<II", 2, 17)),
]

for va, old_b, new_b in ld_writes:
    actual = fw_ld(va, len(old_b))
    assert actual == old_b, f"MP_LD mismatch at 0x{va:x}: expected {old_b.hex()}, got {actual.hex()}"
    # Regression guard: NEVER write Stills Main 1 col 9 (+0x54) on any Main12 descriptor (protects battery corner)!
    for _di in range(73):
        _dptr = struct.unpack_from("<Q", fw_ld(0x5c1ed98 + _di * 8, 8))[0]
        assert not (va < _dptr + 0x5c and _dptr + 0x54 < va + len(old_b)), (
            f"FATAL: ld_write @ 0x{va:x} modifies Stills Main 1 col 9 (+0x54) on desc [{_di}]!"
        )

# 6. Strict self-check: ZERO .rela.dyn/.rela.plt 8-byte overlaps & zero self-overlaps!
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
    print(f"  [.rela.dyn/.rela.plt {sec_name}] {len(guards)} guards + {len(writes)} writes -> 0 overlaps!")

check_rela("MP_LM", lm_guards, lm_writes)
check_rela("MP_LD", ld_guards, ld_writes)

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

# 7. Write helper/expected_mp_main_control_c2_v2.h
total_lm = len(lm_guards) + len(lm_writes)
total_ld = len(ld_guards) + len(ld_writes)
mp_max = max(64, ((max(total_lm, total_ld) + 15) // 16) * 16)
print(f"\nHeader counts: mp_lm={total_lm} ({len(lm_guards)} guards + {len(lm_writes)} writes), mp_ld={total_ld} ({len(ld_guards)} guards + {len(ld_writes)} writes), MP_MAX={mp_max}")

out_h = STAGE_DIR / "expected_mp_main_control_c2_v2.h"
lines = [
    '/* Generated by build_main_control_v2.py (Wave 23B staged) for A7C II 2.01: Main 1 (1,16) & Main 2 (2,17) Cinema Scopes (distinct 0x02001d05 Metering Mode reticle, NOT Pixel Shift 0x02002f7b!) + stock Stills Main 1 (max_slot=18, unobstructed view_battery corner!) + Main 2 Marker/De-Squeeze/Zebra/Peaking + all 11 Cinema Lab leaf fallback 70x60 icons + Fn/CK/Dial. Cave 0x1657300..0x16573df (224 B, strictly before markers_og @ 0x16573e0), 0B .data/.bss. */',
    '#define MP_DESIGN "main_control_c2_v2"',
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

# 8. Compile Level 19 & Level 20 shared objects strictly inside STAGE_DIR!
cc_base = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53-fp_armv8-neon", "-mgeneral-regs-only", "-mno-implicit-float", "-mno-outline-atomics", "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096",
    f"-I{STAGE_DIR}", f"-I{_paths.SRC_DIR}", f"-I{_paths.WORK_ROOT}", f"-I{KIT_HELPER}",
]
for lv in (19, 20):
    out_so = STAGE_DIR / f"libJit_c2_level{lv}_main_control_c2_v2.so"
    run(cc_base + [f"-DLEVEL={lv}", f'-DMP_H="{out_h.as_posix()}"',
                   "-DAVCAM_PHYS=0x401000000UL", str(KIT_HELPER / "readcheck.c"), "-o", str(out_so)], cwd=STAGE_DIR)
    data = out_so.read_bytes()
    assert len(data) <= 65520, f"{out_so.name} exceeded 65520 B limit ({len(data)} B)!"
    for _va, _old_b, _new_b in lm_writes:
        assert _new_b in data, f"HEADER SHADOWING: {out_so.name} missing Wave 23B patch @ 0x{_va:x}!"
    sha = hashlib.sha256(data).hexdigest()
    print(f"BUILT {out_so.name}: {len(data)} bytes (limit 65520), SHA256={sha}")

# 9. Exhaustive cross-module collision & guard-clash audit against ALL active kit-v1 + Wave 23B appFw.so headers!
print("\n=== CROSS-MODULE COLLISION & GUARD-CLASH AUDIT (main_control_c2_v2 vs ALL active appFw.so peers) ===")
SITE_RE = re.compile(r"\{\s*(0x[0-9a-fA-F]+|\d+)u?\s*,\s*(\d+)u?\s*,\s*(\d+)u?\s*,")


def parse_mp_h(path: Path):
    txt = path.read_text(encoding="utf8", errors="ignore")
    m = re.search(r'#define MP_LIB "([^"]+)"', txt)
    lib = m.group(1) if m else "libmpr.so"
    out = {"lm": [], "ld": []}
    for arr in ("mp_lm", "mp_ld"):
        am = re.search(rf"static\s+const\s+struct\s+mp_site\s+{arr}\[\]\s*=\s*\{{(.*?)\}};", txt, re.S)
        if not am:
            continue
        for row in SITE_RE.finditer(am.group(1)):
            out[arr[3:]].append((int(row.group(1), 0), int(row.group(2), 0), int(row.group(3), 0)))
    return lib, out


_, mine = parse_mp_h(out_h)
errs = 0
mp_peers = []
for pp in sorted(KIT_HELPER.glob("expected_mp_*.h")):
    if "main_control" in pp.name or "lcdcycle" in pp.name:
        continue
    mp_peers.append((pp.stem, pp))
# Include our freshly-built Wave 23B shutter_dial_c2_v22
w23_sd = _paths.HELPER_DIR / "expected_mp_shutter_dial_c2_v22.h"
if w23_sd.is_file():
    mp_peers.append(("w23b_shutter_dial_c2_v22", w23_sd))

for pname, pp in mp_peers:
    lib, peer = parse_mp_h(pp)
    if lib != "appFw.so":
        continue
    pc = 0
    for sec in ("lm", "ld"):
        for s1, l1, k1 in mine[sec]:
            e1 = s1 + l1
            for s2, l2, k2 in peer[sec]:
                e2 = s2 + l2
                if k1 == 0 and k2 == 0:
                    continue
                if s1 < e2 and s2 < e1:
                    print(f"  FATAL CONFLICT vs {pname} [{sec}]: mine[0x{s1:x}..0x{e1:x}) k={k1} vs peer[0x{s2:x}..0x{e2:x}) k={k2}")
                    pc += 1
                    errs += 1
    print(f"  vs {pname:34s}: lm={len(peer['lm']):3d}, ld={len(peer['ld']):2d} -> {pc} conflicts")

# Also check ALL Level 37 PB peers (kit-v1 + Wave 23B frame_guides_c2_v1)!
pb_peers = [(p.stem, p) for p in sorted(HELPER_PP.glob("expected_pb_*.h"))]
w23_fg = _paths.HELPER_DIR / "expected_pb_frame_guides_c2_v1.h"
if w23_fg.is_file():
    pb_peers.append(("w23b_frame_guides_c2_v1", w23_fg))

for pb_name, pb_path in pb_peers:
    txt = pb_path.read_text(encoding="utf8", errors="ignore")
    if '#define PB_LIB "appFw.so"' not in txt and '#define MP_LIB "appFw.so"' not in txt:
        continue
    pb_errs = 0
    for m in SITE_RE.finditer(txt):
        s2, l2, k2 = int(m.group(1), 0), int(m.group(2), 0), int(m.group(3), 0)
        if s2 < 0x1000000:
            continue
        sec = "ld" if s2 >= 0x5000000 else "lm"
        for s1, l1, k1 in mine[sec]:
            if k1 == 0 and k2 == 0:
                continue
            if s1 < s2 + l2 and s2 < s1 + l1:
                print(f"  FATAL {pb_name} SITE COLLISION [{sec}]: mine[0x{s1:x}..0x{s1+l1:x}) k={k1} vs peer[0x{s2:x}..0x{s2+l2:x}) k={k2}")
                pb_errs += 1
    errs += pb_errs
    print(f"  vs {pb_name:34s}: exact PB sites -> {pb_errs} conflicts")

assert errs == 0, f"AUDIT FAILED with {errs} conflicts!"
print("\nMAIN_CONTROL_C2_V2 BUILD + 70x60 ICON CHECK + HOST TESTS + .RELA.DYN + FULL CROSS-MODULE AUDIT PASSED 100%!")
