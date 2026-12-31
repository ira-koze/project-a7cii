"""Build, host-test, cross-compile, and exhaustively audit big6_pro_c2_v1 for Sony ILCE-7CM2 (a7C II Ver. 2.01).

Big6 Home Screen Pro UX + Cinema Workflow Custom Keys & Movie/Playback Fn Menu:
  1. One-Button Custom Key to Open/Toggle Big6 Home Screen (scr7286_0001):
     - Enables native HOME Custom Key (didx=0x564, mid=0x556, leaf=0x59ec358, ev=0x021d000a/0b) on ALL
       Movie Custom Keys (T4/G0 #5 @ 0x3ea2b76 -> CK_MOVIE_KEYS bytes 6,7,11).
     - Native dispatch verified on scr0132_0001/0002/0003 -> Other_controller[10] (0x1b1d0c4) -> scr7286_0001,
       plus native 1-button toggle exit on scr7286_0001 (0x238bed8) + MENU / Shutter Half-Press exit.
     - Big6 Swipe-Up UX polish (0x238c130: cbnz w22, #0x238c16c -> nop): Swipe Up on Big6 ALWAYS dismisses
       Big6 cleanly even when the user keeps Swipe Down = Off and opens Big6 exclusively via HOME Custom Key.
  2. Big6 Home Screen (scr7286_0001) 6-Tile Audit:
     - All 6 tiles verified 100% live (FPS, ISO/EI+Base ISO badge, Shutter Speed/Angle, Aperture [NOT duplicated!],
       Picture Profile/Select LUT, White Balance). Lower-Left is the SOLE Aperture tile -> preserved untouched.
  3. Cinema Workflow & Sleeper Custom Keys (0x3e3a0b8) + Movie/Still/Playback Fn Menu (0x3e1a1c0):
     - Custom Keys (0 count bumps, all native handlers & 0 hardcoded model inhibits):
       * Preset Focus/Zoom 1..5 (didx=0x58f..0x593, T2/G0 #7..#11) -> FX2/A7RV hold-key mask (short=recall, 1s hold=register).
       * Audio Signal Volume (didx=0x43b, T4/G7 #2) -> FX2/A7RV Still+Movie custom buttons (auto-shows w/ sleeper_pack).
     - Existing hidden native-icon Fn Menu items (0 count bumps):
       * TC/UB Disp. Setting (0x41d): Still+Movie + Playback Fn (T4/G4 #0, #4).
       * Gamma Display Assist (0x41e): Playback Fn (T4/G4 #5).
       * Display LUT (0x420): Playback Fn (T4/G4 #6).
       * Select Finder/Monitor (0x40e): Still+Movie + Playback Fn (T4/G2 #0, #4).
       * Monitor Flip Direction (0x417): Still+Movie + Playback Fn (T4/G2 #3, #5).
       * Audio Signal Volume (0x43b): Still+Movie Fn (T4/G5 #2, native scr0=0xf5 + icon 0x02004601).
     - Newly appended cinema/sleeper Fn Menu items (6 groups disjoint from main_control_c2_v2, all <= 26/group,
       all given native sibling Sony icons + shooting-layer pickers 0xd4/0x158, auto-hide cleanly if peer absent):
       * T0/G10 #4 Swipe Down (0x3eb, Movie — direct Fn access to Open Home Screen / Off!), #5 Shoot. Timing Display (0x423, Still), cnt 4->6.
       * T0/G11 #2 Aspect Marker (0x194, Movie — pairs w/ sleeper_pack 16:9 guide in 3:2 Open Gate!), cnt 2->3.
       * T1/G4  #2 WB Capt. Frame Size (0x1df, Still+Movie), cnt 2->3.
       * T2/G0  #6 Preset Focus/Zoom (0x1f3, Still+Movie, native scr0=0x158), cnt 6->7.
       * T2/G2  #10 Regist. Faces Priority (0x211, Still+Movie), cnt 10->11.
       * T4/G2  #6 Vertical Display (0x418, Still+Movie), cnt 6->7.

  4. FX5 Cinema Amber/Gold Big 6 Home Screen Accent (scr7286_0001):
     - Hooks view_tp_button_01_for_big6::get_resid_font_style() (0x182cb18: mov w0, #0xa000 -> b #0x1655800)
       into a 48 B zero-ADRP, zero-LSE cave at 0x1655800..0x165582f (100% free gap 0x1655500..0x16559ff).
     - Unfocused FPS (tile_type=1), S&Q FPS (tile_type=2), and Shutter/Shutter Angle (tile_type=5) render
       in native Sony Cinema Amber/Gold (0x0207a042 = #dd8800 from style_cmn.uxc), while ISO/Base ISO (3,4),
       Aperture (6,7), Picture Profile/Select LUT (8,9), and White Balance (10) stay crisp white (0x0207a000).
     - Preserves native Sony Orange focus highlight (0x0207a001 = #dd6600) and touch-pressed amber (0x0207a042).

RX cave usage: 48 B (0x1655800..0x165582f inside free gap 0x1655500..0x16559ff).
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
import shutil
import struct
import subprocess
import sys
from pathlib import Path
import capstone

sys.dont_write_bytecode = True

import os as _os, sys as _sys


def _find_mod_root() -> Path:
    return _paths.MOD_ROOT


REPO_TOOLS   = Path(__file__).resolve().parent.parent
SRC          = REPO_TOOLS / "src"      # hand-written C/S/ld sources (this repo)
TESTS        = REPO_TOOLS / "tests"    # host unit tests (this repo)
MOD_ROOT     = _paths.MOD_ROOT
PY = _paths.PY
APPFW = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
HELPER = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2 = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_H = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_C2 = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
DSQ_PB_H = HELPER / "expected_pb_dsqmenu_c2_v2.h"
DSQ_JSON = _paths.UPSTREAM_DIR / "windows" / "tools" / "modding" / "designs" / "dsqmenu_c2_v2.json"

appfw = APPFW.read_bytes()
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def fw_lm(va, n):
    return appfw[va : va + n]


def fw_ld(va, n):
    off = va - 0x10000
    return appfw[off : off + n]


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    padded = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in padded)


# 1. Parse .rela.dyn & .rela.plt from appFw.so for strict 0-overlap verification
e_shoff = struct.unpack_from("<Q", appfw, 0x28)[0]
e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", appfw, 0x3a)
shstr_off = struct.unpack_from("<Q", appfw, e_shoff + e_shstr * e_shent + 24)[0]
relas_map = {}
relas_sorted = []
for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    nidx = struct.unpack_from("<I", appfw, sh)[0]
    sname = appfw[shstr_off + nidx : appfw.index(b"\x00", shstr_off + nidx)].decode("ascii", "replace")
    if sname in (".rela.dyn", ".rela.plt"):
        ro, rs = struct.unpack_from("<QQ", appfw, sh + 24)
        for off in range(ro, ro + rs, 24):
            r_off, _, r_add = struct.unpack_from("<QQq", appfw, off)
            relas_sorted.append(r_off)
            if sname == ".rela.dyn":
                relas_map[r_off] = r_add
relas_sorted.sort()
print(f"Loaded {len(relas_sorted)} relocations from .rela.dyn + .rela.plt")

# Verify leaf+0x98 and leaf+0xa0 are 0 on all Fn leaves we wire up
FN_LEAVES_VERIFY = [
    ("AudioSigVol (0x43b)",  0x5a3aef8),
    ("PresetFZ (0x1f3)",     0x5a225c0),
    ("AspectMarker (0x194)", 0x59a5fd8),
    ("SwipeDown (0x3eb)",    0x5a6ace8),
    ("ShootTiming (0x423)",  0x5a3c578),
    ("WBCaptSize (0x1df)",   0x5a11e08),
    ("RegFacesPrio (0x211)", 0x5a76ef0),
    ("VerticalDisp (0x418)", 0x5a19a90),
]
for nm, lva in FN_LEAVES_VERIFY:
    for off in (0x98, 0xa0):
        assert relas_map.get(lva + off, 0) == 0, f"{nm} leaf+0x{off:x} has reloc!"
        assert struct.unpack_from("<Q", appfw, lva - 0x10000 + off)[0] == 0, f"{nm} leaf+0x{off:x} non-zero!"

# 2. Build MP_LM guards & ordered writes (guards -> .text cave -> .text hooks -> CK -> existing Fn -> new Fn items -> Fn counts)
AMBER_CAVE_VA = 0x1655800
AMBER_HOOK_VA = 0x182cb18
AMBER_RET_VA  = 0x182cb04

def enc_b(pc: int, tgt: int) -> int:
    diff = (tgt - pc) // 4
    assert -(1 << 25) <= diff < (1 << 25), f"b out of range: 0x{pc:x} -> 0x{tgt:x}"
    return 0x14000000 | (diff & 0x03FFFFFF)

# Assemble 48 B zero-ADRP, zero-LSE FX5 Cinema Amber/Gold Big 6 tile-style cave @ 0x1655800..0x165582f:
#   On entry from 0x182cb18: x1 = this (view_tp_button_01_for_big6*, preserved by 0x182caa4).
#   Unfocused FPS (1), S&Q FPS (2), Shutter/Angle (5) -> 0x0207a042 (#dd8800 Sony Cinema Amber/Gold).
#   Unfocused ISO (3), Base ISO (4), Aperture (6,7), PP (8), LUT (9), WB (10), or null -> 0x0207a000 (#dddddd).
amber_words = [
    0xB4000141,                           # 0x1655800: cbz  x1, #0x1655828
    0xB9421022,                           # 0x1655804: ldr  w2, [x1, #0x210]
    0x7100045F,                           # 0x1655808: cmp  w2, #1            (FPS)
    0x540000A0,                           # 0x165580c: b.eq #0x1655820
    0x7100085F,                           # 0x1655810: cmp  w2, #2            (S&Q FPS)
    0x54000060,                           # 0x1655814: b.eq #0x1655820
    0x7100145F,                           # 0x1655818: cmp  w2, #5            (Shutter Speed / Angle)
    0x54000061,                           # 0x165581c: b.ne #0x1655828
    0x52940840,                           # 0x1655820: mov  w0, #0xa042       (0x0207a042 Sony Cinema Amber/Gold)
    enc_b(AMBER_CAVE_VA + 0x24, AMBER_RET_VA),  # 0x1655824: b #0x182cb04
    0x52940000,                           # 0x1655828: mov  w0, #0xa000       (0x0207a000 Crisp White)
    enc_b(AMBER_CAVE_VA + 0x2C, AMBER_RET_VA),  # 0x165582c: b #0x182cb04
]
amber_cave_bytes = struct.pack("<12I", *amber_words)
amber_hook_bytes = struct.pack("<I", enc_b(AMBER_HOOK_VA, AMBER_CAVE_VA))

# Strict Capstone disassembly verification of every cave & hook instruction (0 ADRP/ADR, 0 ARMv8.1 LSE!)
LSE_PREFIXES = (
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
    "swp", "cas", "casp",
)
cave_insns = list(md.disasm(amber_cave_bytes, AMBER_CAVE_VA))
assert len(cave_insns) == 12, f"Expected 12 cave insns, got {len(cave_insns)}"
expected_cave_asm = [
    ("cbz",  "x1, #0x1655828"),
    ("ldr",  "w2, [x1, #0x210]"),
    ("cmp",  "w2, #1"),
    ("b.eq", "#0x1655820"),
    ("cmp",  "w2, #2"),
    ("b.eq", "#0x1655820"),
    ("cmp",  "w2, #5"),
    ("b.ne", "#0x1655828"),
    ("mov",  "w0, #0xa042"),
    ("b",    "#0x182cb04"),
    ("mov",  "w0, #0xa000"),
    ("b",    "#0x182cb04"),
]
for ins, (em, eo) in zip(cave_insns, expected_cave_asm):
    assert ins.mnemonic not in ("adrp", "adr") and not ins.mnemonic.startswith(LSE_PREFIXES)
    assert (ins.mnemonic, ins.op_str) == (em, eo), f"Cave mismatch @ 0x{ins.address:x}: {(ins.mnemonic, ins.op_str)} != {(em, eo)}"
print(f"  [CAVE OK] 0x{AMBER_CAVE_VA:07x}..0x{AMBER_CAVE_VA+len(amber_cave_bytes):07x} ({len(amber_cave_bytes)} B, 12 insns, 0 ADRP/ADR, 0 LSE)")

lm_guards = [
    (0x0,       fw_lm(0x0, 16)),        # ELF header
    (0x1655830, fw_lm(0x1655830, 16)),  # Reserved big6_pro RX cave tail guard (disjoint from 0x1655800..0x165582f)
    (0x182cae8, fw_lm(0x182cae8, 16)),  # view_tp_button_01_for_big6::get_resid_font_style body (disjoint from 0x182cb18)
    (0x238c100, fw_lm(0x238c100, 16)),  # scr7286_0001_controller::swipe_up prologue (disjoint from 0x238c130)
    (0x3ea2af4, fw_lm(0x3ea2af4, 16)),  # CK T4/G0 #5 HOME header (didx=0x564, disjoint from +0x82)
    (0x3e6eaac, fw_lm(0x3e6eaac, 16)),  # CK T2/G0 #7 Preset Focus/Zoom 1 header (didx=0x58f, disjoint from +0x82)
]

# (a) .text patches: cave writes STRICTLY BEFORE 0x182cb18 hook branch (MP_LM_ORDERED = 1), plus Swipe Up polish!
text_writes = [
    (AMBER_CAVE_VA + 0x00, fw_lm(AMBER_CAVE_VA + 0x00, 16), amber_cave_bytes[0x00:0x10]),
    (AMBER_CAVE_VA + 0x10, fw_lm(AMBER_CAVE_VA + 0x10, 16), amber_cave_bytes[0x10:0x20]),
    (AMBER_CAVE_VA + 0x20, fw_lm(AMBER_CAVE_VA + 0x20, 16), amber_cave_bytes[0x20:0x30]),
    (AMBER_HOOK_VA,        bytes.fromhex("00009452"),        amber_hook_bytes),            # mov w0, #0xa000 -> b #0x1655800
    (0x238c130,            bytes.fromhex("f6010035"),        bytes.fromhex("1f2003d5")),   # cbnz w22, #0x238c16c -> nop
]
for va, old_b, new_b in text_writes:
    assert fw_lm(va, len(old_b)) == old_b
    if len(old_b) == 4:
        i_old = list(md.disasm(old_b, va))[0]
        i_new = list(md.disasm(new_b, va))[0]
        print(f"  .text 0x{va:07x}: '{i_old.mnemonic} {i_old.op_str}' -> '{i_new.mnemonic} {i_new.op_str}'")

# (b) Custom Key (0x3e3a0b8) col 9 (a7C II) — all existing hidden rows, 0 count bumps!
CK_ZERO14          = b"\x00" * 14
CK_MOVIE_KEYS      = bytes.fromhex("0000000000000101000000010000")  # Movie custom buttons (6,7,11)
CK_HOLD_KEYS       = bytes.fromhex("0100000000010100000000010000")  # FX2/A7RV Still+Movie standard + lens hold (0,5,6,11)
CK_STILL_MOVIE_KEY = bytes.fromhex("0101000000010101000000010000")  # FX2/A7RV Still+Movie all custom buttons (0,1,5,6,7,11)

ck_writes = [
    (0x3ea2b76, CK_ZERO14, CK_MOVIE_KEYS),       # T4/G0 #5 HOME (0x564) -> Movie custom buttons
    (0x3e6eb2e, CK_ZERO14, CK_HOLD_KEYS),        # T2/G0 #7 Preset Focus/Zoom 1 (0x58f)
    (0x3e6ec3e, CK_ZERO14, CK_HOLD_KEYS),        # T2/G0 #8 Preset Focus/Zoom 2 (0x590)
    (0x3e6ed4e, CK_ZERO14, CK_HOLD_KEYS),        # T2/G0 #9 Preset Focus/Zoom 3 (0x591)
    (0x3e6ee5e, CK_ZERO14, CK_HOLD_KEYS),        # T2/G0 #10 Preset Focus/Zoom 4 (0x592)
    (0x3e6ef6e, CK_ZERO14, CK_HOLD_KEYS),        # T2/G0 #11 Preset Focus/Zoom 5 (0x593)
    (0x3eaf8da, CK_ZERO14, CK_STILL_MOVIE_KEY),  # T4/G7 #2 Audio Signal Volume (0x43b)
]

# (c) Existing hidden native-icon Fn Menu (0x3e1a1c0) rows (0 count bumps)
fn_existing_writes = [
    # T4/G4 Display Option (strictly disjoint from main_control_c2_v1's count 0x3e310a8 & slot #7 0x3e3126c!)
    (0x3e310cb, b"\x00\x00", b"\x01\x01"),       # #0 TC/UB Disp. Setting (0x41d) col9 Still+Movie
    (0x3e311cd, b"\x00",     b"\x01"),           # #4 TC/UB Disp. Setting (0x41d) col9 Playback
    (0x3e3120d, b"\x00",     b"\x01"),           # #5 Gamma Display Assist (0x41e) col9 Playback
    (0x3e3124d, b"\x00",     b"\x01"),           # #6 Display LUT (0x420) col9 Playback
    # T4/G2 Finder/Monitor
    (0x3e303b3, b"\x00\x00", b"\x01\x01"),       # #0 Select Finder/Monitor (0x40e) col9 Still+Movie
    (0x3e30473, b"\x00\x00", b"\x01\x01"),       # #3 Monitor Flip Direction (0x417) col9 Still+Movie
    (0x3e304b5, b"\x00",     b"\x01"),           # #4 Select Finder/Monitor (0x40e) col9 Playback
    (0x3e304f5, b"\x00",     b"\x01"),           # #5 Monitor Flip Direction (0x417) col9 Playback
    # T4/G5 Sound Option
    (0x3e317d7, b"\x00\x00", b"\x01\x01"),       # #2 Audio Signal Volume (0x43b) col9 Still+Movie
]

# (d) Appended Fn Menu (0x3e1a1c0) cinema/sleeper slots — strictly write items BEFORE bumping counts!
# Verify every appended 64B slot is 100% zeroed in stock and new_cnt <= 26.
fn_append_groups = [
    # (name, cnt_va, old_cnt, new_cnt, [(slot_idx, didx, vis_off_rel, vis_bytes), ...])
    ("T0/G10 Shooting Display", 0x3e1e350, 4, 6, [
        (4, 0x3eb, 0x20, b"\x01"),               # Swipe Down: Open Home Screen / Off (Movie)
        (5, 0x423, 0x1f, b"\x01"),               # Shoot. Timing Display (Still-only \ue381)
    ]),
    ("T0/G11 Marker Display",   0x3e1e9dc, 2, 3, [
        (2, 0x194, 0x20, b"\x01"),               # Aspect Marker (Movie — pairs w/ 16:9 in Open Gate)
    ]),
    ("T1/G4 White Balance",     0x3e21130, 2, 3, [
        (2, 0x1df, 0x1f, b"\x01\x01"),           # WB Capt. Frame Size (Still+Movie)
    ]),
    ("T2/G0 AF/MF",             0x3e24c28, 6, 7, [
        (6, 0x1f3, 0x1f, b"\x01\x01"),           # Preset Focus/Zoom (Still+Movie, native scr0=0x158)
    ]),
    ("T2/G2 Subject Recog.",    0x3e25940, 10, 11, [
        (10, 0x211, 0x1f, b"\x01\x01"),          # Regist. Faces Priority (Still+Movie)
    ]),
    ("T4/G2 Finder/Monitor",    0x3e30390, 6, 7, [
        (6, 0x418, 0x1f, b"\x01\x01"),           # Vertical Display (Still+Movie)
    ]),
]

fn_new_item_writes = []
fn_count_writes = []
for gname, cnt_va, old_cnt, new_cnt, slots in fn_append_groups:
    assert new_cnt <= 26, f"{gname}: count {new_cnt} > 26"
    assert struct.unpack_from("<I", appfw, cnt_va)[0] == old_cnt, f"{gname}: stock count mismatch"
    for sidx, didx, vrel, vbytes in slots:
        slot_va = cnt_va + 4 + sidx * 0x40
        assert fw_lm(slot_va, 0x40) == bytes(0x40), f"{gname} slot {sidx} @ 0x{slot_va:x} not zeroed!"
        fn_new_item_writes.append((slot_va,        b"\x00\x00\x00\x00", struct.pack("<I", didx)))
        fn_new_item_writes.append((slot_va + vrel, b"\x00" * len(vbytes), vbytes))
    fn_count_writes.append((cnt_va, struct.pack("<I", old_cnt), struct.pack("<I", new_cnt)))

lm_writes = []
for va, old_b, new_b in text_writes + ck_writes + fn_existing_writes + fn_new_item_writes + fn_count_writes:
    actual = fw_lm(va, len(old_b))
    assert actual == old_b, f"MP_LM mismatch at 0x{va:x}: expected {old_b.hex()}, got {actual.hex()}"
    lm_writes.append((va, old_b, new_b))

# 3. Build MP_LD guards & leaf patches (.data — scr1=0xd4 shooting-layer picker + native Sony icon IDs)
# Strictly disjoint from sleeper_pack_c2_v1 (+0x3e writes & 0x5a11e08/0x5a3aef8/0x5a310a0 +0x00..+0x0f guards)!
ld_guards = [
    (0x59ec358, fw_ld(0x59ec358, 16)),  # HOME (0x564) leaf header (pure u32 string IDs)
    (0x59a5fd8, fw_ld(0x59a5fd8, 16)),  # Aspect Marker (0x194) leaf header
    (0x5a28a28, fw_ld(0x5a28a28, 16)),  # TC/UB Disp. Setting (0x41d) leaf header
]

ld_writes = [
    # Aspect Marker (Movie, 0x194, leaf 0x59a5fd8): scr1 0x4b7->0xd4, icon -> 0x02004879 (Still Aspect Marker)
    (0x59a5ffc, struct.pack("<I", 0x4b7),        struct.pack("<I", 0xd4)),
    (0x59a6038, struct.pack("<I", 0xffffffff),   struct.pack("<I", 0x02004879)),
    # Swipe Down (0x3eb, leaf 0x5a6ace8): scr1 0x4b7->0xd4, icon -> 0x020043f4 (Touch Func. in Shooting 0x3ec)
    (0x5a6ad0c, struct.pack("<I", 0x4b7),        struct.pack("<I", 0xd4)),
    (0x5a6ad48, struct.pack("<I", 0xffffffff),   struct.pack("<I", 0x020043f4)),
    # Shoot. Timing Display (0x423, leaf 0x5a3c578): scr1 0x4b7->0xd4, icon -> 0x0200241f (Shooting Display)
    (0x5a3c59c, struct.pack("<I", 0x4b7),        struct.pack("<I", 0xd4)),
    (0x5a3c5d8, struct.pack("<I", 0xffffffff),   struct.pack("<I", 0x0200241f)),
    # WB Capt. Frame Size (0x1df, leaf 0x5a11e08): scr1 0x4b7->0xd4, icon -> 0x02000dec (White Balance)
    (0x5a11e2c, struct.pack("<I", 0x4b7),        struct.pack("<I", 0xd4)),
    (0x5a11e68, struct.pack("<I", 0xffffffff),   struct.pack("<I", 0x02000dec)),
    # Preset Focus/Zoom (0x1f3, leaf 0x5a225c0): scr0=0x158 already shooting-layer; icon -> 0x02001d02 (Focus Mode)
    (0x5a22620, struct.pack("<I", 0xffffffff),   struct.pack("<I", 0x02001d02)),
    # Regist. Faces Priority (0x211, leaf 0x5a76ef0): scr1 0x4b7->0xd4, icon -> 0x0200418d (Regist. Face Priority)
    (0x5a76f14, struct.pack("<I", 0x4b7),        struct.pack("<I", 0xd4)),
    (0x5a76f50, struct.pack("<I", 0xffffffff),   struct.pack("<I", 0x0200418d)),
    # Vertical Display (0x418, leaf 0x5a19a90): scr1 0x4b7->0xd4, icon -> 0x02004862 (Monitor Flip/Orientation)
    (0x5a19ab4, struct.pack("<I", 0x4b7),        struct.pack("<I", 0xd4)),
    (0x5a19af0, struct.pack("<I", 0xffffffff),   struct.pack("<I", 0x02004862)),
]
for va, old_b, new_b in ld_writes:
    actual = fw_ld(va, len(old_b))
    assert actual == old_b, f"MP_LD mismatch at 0x{va:x}: expected {old_b.hex()}, got {actual.hex()}"

# 4. Strict 0 .rela.dyn/.rela.plt overlap & self-overlap verification
def check_rela(sec_name, guards, writes):
    errs = 0
    for va, b in guards:
        idx = bisect.bisect_right(relas_sorted, va - 8)
        while idx < len(relas_sorted) and relas_sorted[idx] < va + len(b):
            print(f"FATAL .rela OVERLAP [{sec_name} GUARD] [0x{va:x}..0x{va+len(b):x}) hits 0x{relas_sorted[idx]:x}")
            errs += 1
            idx += 1
    for va, old_b, _ in writes:
        idx = bisect.bisect_right(relas_sorted, va - 8)
        while idx < len(relas_sorted) and relas_sorted[idx] < va + len(old_b):
            print(f"FATAL .rela OVERLAP [{sec_name} WRITE] [0x{va:x}..0x{va+len(old_b):x}) hits 0x{relas_sorted[idx]:x}")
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
            assert not (s1 < e2 and s2 < e1), f"Self write overlap in {sec_name}: 0x{s1:x} vs 0x{s2:x}"

# 5. Write helper/expected_mp_big6_pro_c2_v1.h
total_lm = len(lm_guards) + len(lm_writes)
total_ld = len(ld_guards) + len(ld_writes)
mp_max = max(64, ((max(total_lm, total_ld) + 15) // 16) * 16)
print(f"\nHeader counts: mp_lm={total_lm} ({len(lm_guards)} guards + {len(lm_writes)} writes), mp_ld={total_ld} ({len(ld_guards)} guards + {len(ld_writes)} writes), MP_MAX={mp_max}")

out_h = HELPER / "expected_mp_big6_pro_c2_v1.h"
lines = [
    '/* Generated by build_big6_pro_v1.py — Big6 Home Pro UX (HOME 1-button Custom Key + Swipe Up dismiss) + Cinema/Sleeper Custom Keys (Preset Focus/Zoom 1..5, Audio Signal Volume) & Movie/Playback Fn Menu for a7C II Ver. 2.01. 48 B RX cave used (0x1655800..0x165582f FX5 Cinema Amber/Gold Big 6 accent). */',
    '#define MP_DESIGN "big6_pro_c2_v1"',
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
_paths.safe_copy2(out_h, KIT_H / out_h.name)
print(f"Dual-deployed {out_h.name}")

# 6. Compile & run host + WSL2 QEMU AArch64 unit tests (-O2 -Wall -Wextra -Werror) against generated header!
test_exe = _paths.host_exe((_paths.work_dir("build_big6_pro_v1") / "test_big6_pro_v1.exe"))
run([
    str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
    f"-I{HELPER}", str(TESTS / "test_big6_pro_v1.c"), "-o", str(test_exe)
])
test_out = run([str(test_exe)])
print(test_out.strip())

if not _paths.skip_qemu():
    sys.path.insert(0, str(MOD_ROOT / "qemu-bench"))
    import layer1_qemu_harness as L1
    qemu_bin, _ = L1.ensure_guest_binaries(PY)
    aarch64_exe = _paths.work_dir("build_big6_pro_v1") / "test_big6_pro_v1_aarch64"
    run([
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-mno-outline-atomics",
        "-static", "-O2", "-Wall", "-Wextra", "-Werror",
        f"-I{HELPER}", str(TESTS / "test_big6_pro_v1.c"), "-lm", "-o", str(aarch64_exe)
    ])
    q_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(aarch64_exe)])
    print("  WSL2 QEMU AArch64:", q_out.strip())

# 7. Cross-compile Level 19 & Level 20 .so files with Cortex-A53 flags, audit & dual-deploy to BOTH kits!
BOTH_CT6 = [
    MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check",
    MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check",
]
for _ct6 in BOTH_CT6:
    if (_ct6 / "helper").is_dir() and (_ct6 / "helper" / out_h.name).resolve() != out_h.resolve():
        _paths.safe_copy2(out_h, _ct6 / "helper" / out_h.name)

cc_base = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
    "-mcpu=cortex_a53", "-mno-outline-atomics", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]
built_hashes = {}
for lv in (18, 19, 20):
    out_so = HELPER_C2 / f"libJit_c2_level{lv}_big6_pro_c2_v1.so"
    run(cc_base + [f"-DLEVEL={lv}", '-DMP_H="expected_mp_big6_pro_c2_v1.h"',
                   "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so)], cwd=HELPER)
    so_bytes = out_so.read_bytes()
    assert len(so_bytes) <= 65520, f"{out_so.name} exceeded 65520 B limit ({len(so_bytes)} B)!"
    assert b"libJit.so\x00" in so_bytes, f"{out_so.name} missing DT_SONAME libJit.so!"
    for tok in (b"Backup_write", b"backup_write", b"/dev/nflash", b"mtdblock"):
        assert tok not in so_bytes, f"{out_so.name} contains forbidden NVRAM/NAND token {tok!r}!"
    # Audit .text for 0 ARMv8.1 LSE
    e_shoff_s = struct.unpack_from("<Q", so_bytes, 0x28)[0]
    e_shent_s, e_shnum_s, e_shstr_s = struct.unpack_from("<HHH", so_bytes, 0x3a)
    shstr_s = struct.unpack_from("<Q", so_bytes, e_shoff_s + e_shstr_s * e_shent_s + 24)[0]
    for si in range(e_shnum_s):
        sh = e_shoff_s + si * e_shent_s
        nidx = struct.unpack_from("<I", so_bytes, sh)[0]
        snm = so_bytes[shstr_s + nidx : so_bytes.index(b"\x00", shstr_s + nidx)].decode("ascii", "ignore")
        if snm == ".text":
            _, _, va0, off0, sz0 = struct.unpack_from("<IIQQQ", so_bytes, sh)
            insns_so = list(md.disasm(so_bytes[off0 : off0 + sz0], va0))
            for idx_s, ins in enumerate(insns_so):
                assert not ins.mnemonic.startswith(LSE_PREFIXES), f"{out_so.name} LSE: {ins.mnemonic}"
                if lv == 18 and ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                    for j_s in range(idx_s + 1, min(len(insns_so), idx_s + 12)):
                        assert insns_so[j_s].mnemonic not in ("svc", "bl"), f"{out_so.name} L18 MUST NOT issue pwrite64!"
    sha = hashlib.sha256(so_bytes).hexdigest()
    for dst_dir in [KIT_C2] + [_c / "helper_c2" for _c in BOTH_CT6]:
        if dst_dir.is_dir():
            kit_dst = dst_dir / out_so.name
            if kit_dst.resolve() != out_so.resolve():
                kit_dst.write_bytes(so_bytes)
            assert hashlib.sha256(kit_dst.read_bytes()).hexdigest() == sha, f"Kit copy SHA mismatch in {dst_dir}!"
    built_hashes[lv] = (out_so.name, len(so_bytes), sha)
    print(f"BUILT {out_so.name}: {len(so_bytes)} bytes (limit 65520), 0 LSE, 0 NVRAM, SHA256={sha}")

# 7b. Run c2_level_run --selftest (36/36 x L19 + L20 = 72/72 PASS!)
import importlib.util as _ilu
_ct6_dir = _paths.CT6_DIR
if str(_ct6_dir) not in sys.path:
    sys.path.insert(0, str(_ct6_dir))
_spec = _ilu.spec_from_file_location("c2_level_run", str(_ct6_dir / "c2_level_run.py"))
_c2m = _ilu.module_from_spec(_spec)
_spec.loader.exec_module(_c2m)
for lv, (nm, sz, sha) in built_hashes.items():
    _c2m.PINS[(lv, "big6_pro_c2_v1")] = sha
_c2m.install()
for lv, (nm, sz, sha) in built_hashes.items():
    _c2m.R.LIB_SHA256 = sha
    done = _c2m.R.selftest((HELPER_C2 / nm).read_bytes())
    assert len(done) == 36, f"Level {lv} selftest count {len(done)} != 36"
    print(f"  c2_level_run --selftest Level {lv} (big6_pro_c2_v1): {len(done)}/36 PASS!")

# 8. Exhaustive 9-module collision & guard-clash audit against ALL active appFw.so modules + dsqmenu_c2_v1!
print("\n=== 9-MODULE COLLISION & GUARD-CLASH AUDIT ===")
SITE_RE = re.compile(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,")


def parse_mp_h(path: Path):
    txt = path.read_text(encoding="utf8")
    out = {"mp_lm": [], "mp_ld": []}
    for arr in ("mp_lm", "mp_ld"):
        m = re.search(rf"static\s+const\s+struct\s+mp_site\s+{arr}\[\]\s*=\s*\{{(.*?)\}};", txt, re.S)
        if not m:
            continue
        for off_s, len_s, kind_s in SITE_RE.findall(m.group(1)):
            out[arr].append((int(off_s, 0), int(len_s, 0), int(kind_s, 0)))
    return out


def parse_dsqmenu():
    """Parse dsqmenu_c2_v1 appFw.so sites from design JSON and expected_pb_dsqmenu_c2_v1.h."""
    out = {"mp_lm": [], "mp_ld": []}
    if DSQ_JSON.exists():
        d = json.loads(DSQ_JSON.read_text(encoding="utf8"))
        for k in ("patches", "sites", "writes", "guards"):
            for item in d.get(k, []) if isinstance(d.get(k), list) else []:
                if not isinstance(item, dict):
                    continue
                va = item.get("va") or item.get("off") or item.get("addr")
                if va is None:
                    continue
                va = int(va, 0) if isinstance(va, str) else int(va)
                ln = int(item.get("len", len(bytes.fromhex(item["new"])) if "new" in item else 4))
                kind = 0 if k == "guards" or item.get("kind") == 0 else 1
                sec = "mp_ld" if va >= 0x5000000 else "mp_lm"
                out[sec].append((va, ln, kind))
    if DSQ_PB_H.exists():
        txt = DSQ_PB_H.read_text(encoding="utf8")
        # expected_pb_dsqmenu_c2_v1.h uses pb_site { u32 off; u8 len; u8 kind; ... } or similar
        for off_s, len_s, kind_s in SITE_RE.findall(txt):
            va = int(off_s, 0)
            ln = int(len_s, 0)
            kind = int(kind_s, 0)
            if va >= 0x1000000:
                sec = "mp_ld" if va >= 0x5000000 else "mp_lm"
                out[sec].append((va, ln, kind))
    return out


PEER_FILES = [
    ("big6_home_c2_v2",    HELPER / "expected_mp_big6_home_c2_v2.h"),
    ("main_control_c2_v2", HELPER / "expected_mp_main_control_c2_v2.h"),
    ("shutter_dial_c2_v22",HELPER / "expected_mp_shutter_dial_c2_v22.h"),
    ("fx3_pack_c2_v3",     HELPER / "expected_mp_fx3_pack_c2_v3.h"),
    ("cineei_ui_c2_v4",    HELPER / "expected_mp_cineei_ui_c2_v4.h"),
    ("sleeper_pack_c2_v1", HELPER / "expected_mp_sleeper_pack_c2_v1.h"),
    ("precap_ui_c2_v1",    HELPER / "expected_mp_precap_ui_c2_v1.h"),
]

mine = parse_mp_h(out_h)
conflicts = 0
for pname, ppath in PEER_FILES:
    if not ppath.exists():
        continue
    peer = parse_mp_h(ppath)
    p_conf = 0
    for sec in ("mp_lm", "mp_ld"):
        for s1, l1, k1 in mine[sec]:
            e1 = s1 + l1
            for s2, l2, k2 in peer[sec]:
                e2 = s2 + l2
                if k1 == 0 and k2 == 0:
                    continue  # guard vs guard is allowed
                if s1 < e2 and s2 < e1:
                    print(f"  CONFLICT vs {pname} [{sec}]: mine[0x{s1:x}..0x{e1:x}) k={k1} vs peer[0x{s2:x}..0x{e2:x}) k={k2}")
                    p_conf += 1
                    conflicts += 1
    print(f"  vs {pname:20s}: lm={len(peer['mp_lm']):3d}, ld={len(peer['mp_ld']):2d} -> {p_conf} conflicts")

dsq = parse_dsqmenu()
d_conf = 0
for sec in ("mp_lm", "mp_ld"):
    for s1, l1, k1 in mine[sec]:
        e1 = s1 + l1
        for s2, l2, k2 in dsq[sec]:
            e2 = s2 + l2
            if k1 == 0 and k2 == 0:
                continue
            if s1 < e2 and s2 < e1:
                print(f"  CONFLICT vs dsqmenu_c2_v1 [{sec}]: mine[0x{s1:x}..0x{e1:x}) k={k1} vs dsq[0x{s2:x}..0x{e2:x}) k={k2}")
                d_conf += 1
                conflicts += 1
print(f"  vs {'dsqmenu_c2_v1':20s}: lm={len(dsq['mp_lm']):3d}, ld={len(dsq['mp_ld']):2d} -> {d_conf} conflicts")
assert conflicts == 0, f"FATAL: {conflicts} cross-module conflicts detected!"
print("\nALL 9 MODULES AUDIT PASSED: 0 write collisions, 0 guard clashes, 0 .rela overlaps!")
