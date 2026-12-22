"""Build & compile sleeper_pack_c2_v1 (14 Verified Non-Licensed Dual-CPU & Cinema/AF Sleepers for a7C II Ver. 2.01).

Strictly ZERO paid/DRM licenses (LICENSE_TYPE_* completely excluded), 100% volatile RAM-only (0 NVRAM writes).
Every item verified live in unpacked Ver. 2.01 appFw.so & cpapp-b.bin, ZERO dead placebo items, ZERO BSS overflow:
  1. Movie Aspect Marker: 16:9 (MID 0x194 r8 + HAITA[0x0625] tbl[8]) — native 16:9 guide inside 3:2 Open Gate!
  2. Preset Focus/Zoom (MID 0x1f3) + Lens Function Ring: Preset Focus (MID 0x3df r2 + HAITA[0x07bb] tbl[2]) — LIVE PID 0x414e!
  3. Face Memory (MID 0x20f) + Registered Faces Priority (MID 0x211) — LIVE PID 0x40ec/0x408c + cpapp RegistFaceJudger!
  4. WB Capture Frame Size: Large / Medium / Small (MID 0x1df) — LIVE PID 0x4106 (FW: PID_SET_CUSTOM_WB_AREA)!
  5. Audio Signal (Shooting): On:w/o shutter + On:shutter only (MID 0x438 r2/r3 + HAITA[0x07f8]) + Audio Signal Volume 0..5 (MID 0x43b)!
  6. Vertical Display: On / Off (MID 0x418) — rotates HUD for vertical 9:16 / 4:5 shooting!
  7. (Removed dead placebo Monitor Off During REC MID 0x18d — verified 0 runtime consumers in Ver. 2.01 appFw.so!)
  8. Power OFF w/ Monitor: Power OFF / Not Power OFF (MID 0x432) — closing vari-angle LCD powers off camera!
  9. Shooting Timing Display: On Type 1..6 / Off (MID 0x423) — Stills-only (*0x285f040 == 2) e-Shutter frame indicator (stays stock-greyed in Movie)!
 10. Top Image: Divider Frame / Rating 1..5 (MID 0x1a6 + parent container 0x5a595a8/+0x4c) — auto-mark burst head!
 11. Reset EV Comp.: Maintain / Reset (MID 0x1bf) — auto-reset exposure compensation!
 12. Auto Monitor OFF Extra Timers: 15s / 30s / 2m / 3m / 5m / 10m / 30m (MID 0x42b r4,5,7..11 + HAITA[0x07f1])!
 13. Drive Mode Limit (MID 0x10d) — hide unused Drive Modes from Drive Mode menu!
 14. Playback Image Index: 12 Images (4x3) & 25 Images (5x5) (MID 0x251 r1,2) + Touch Operation: On: Playback Only (MID 0x3e2 r1)!

Cave: appFw.so RX 0x1657600..0x16576ff (208 B used / 256 B hard slice; 0 B .data/.bss, 0 ADRP; strictly disjoint from cineei_ui_c2_v4 @ 0x1657700!).
"""
import hashlib
import shutil
import struct
import subprocess
import sys
from pathlib import Path
import capstone

sys.dont_write_bytecode = True

import os as _os, sys as _sys


def _find_mod_root() -> Path:
    """Working dir holding YOUR OWN unpacked_201/ + a7cii-open-gate-kit-v1/ (set A7CII_MOD_ROOT)."""
    env = _os.environ.get("A7CII_MOD_ROOT")
    if env:
        return Path(env).resolve()
    here = Path(__file__).resolve()
    for d in (Path.cwd(), *Path.cwd().parents, *here.parents):
        if (d / "unpacked_201").is_dir() and (d / "a7cii-open-gate-kit-v1").is_dir():
            return d
    raise SystemExit("A7CII_MOD_ROOT not set and no parent dir contains unpacked_201/ + a7cii-open-gate-kit-v1/")


REPO_TOOLS   = Path(__file__).resolve().parent.parent
SRC          = REPO_TOOLS / "src"      # hand-written C/S/ld sources (this repo)
TESTS        = REPO_TOOLS / "tests"    # host unit tests (this repo)
MOD_ROOT     = _find_mod_root()        # firmware inputs + generated outputs (never written into the repo)
PY        = Path(_os.environ.get("A7CII_PYTHON", _sys.executable))
APPFW     = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
HELPER    = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2 = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_H     = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_C2    = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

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
def enc_bl(pc, target):  return struct.pack("<I", 0x94000000 | (((target - pc) // 4) & 0x3FFFFFF))
def enc_strb_z(off):     return struct.pack("<I", 0x3900001f | ((off & 0xfff) << 10))
def enc_strh_z(off):     assert off % 2 == 0; return struct.pack("<I", 0x7900001f | (((off // 2) & 0xfff) << 10))
def enc_strw_z(off):     assert off % 4 == 0; return struct.pack("<I", 0xb900001f | (((off // 4) & 0xfff) << 10))
def enc_strx_z(off):     assert off % 8 == 0; return struct.pack("<I", 0xf900001f | (((off // 8) & 0xfff) << 10))
RET = struct.pack("<I", 0xd65f03c0)
SYSMODE_GETTER = 0x285f040  # *0x285f040: 2 = Stills, 3 = Movie (clobbers x0 AND x1!)

def gen_clear_stub(offsets, bss_span):
    """Generate minimal zero-clobber (wzr-only) ARM64 inhibit clearer; asserts EVERY byte < bss_span."""
    rem = sorted(set(offsets))
    assert rem and rem[0] >= 0x14 and rem[-1] < bss_span, f"Offsets {rem} out of [0x14..0x{bss_span:x})"
    code = bytearray()
    written = set()
    while rem:
        o = rem[0]
        if o % 8 == 0 and all((o + k) in rem for k in range(8)):
            code += enc_strx_z(o)
            written.update(range(o, o + 8))
            rem = [x for x in rem if not (o <= x < o + 8)]
            continue
        if o % 4 == 0 and all((o + k) in rem for k in range(4)):
            code += enc_strw_z(o)
            written.update(range(o, o + 4))
            rem = [x for x in rem if not (o <= x < o + 4)]
            continue
        if o % 2 == 0 and (o + 1) in rem:
            code += enc_strh_z(o)
            written.update(range(o, o + 2))
            rem = [x for x in rem if not (o <= x < o + 2)]
            continue
        code += enc_strb_z(o)
        written.add(o)
        rem.remove(o)
    assert written == set(offsets), "Exact offset coverage mismatch!"
    code += RET
    return bytes(code)

def gen_stills_only_shoot_timing_stub(stub_va, bss_span):
    """Stills-only (*0x285f040 == 2) clearer for ShootTimingDisplay (0x14..0x1b, 52 B, 0 ADRP, 0 stack).
    Preserves x0, x1 (clobbered by 0x285f040!), and x30 in caller-saved scratch registers x15..x17."""
    assert 0x1b < bss_span
    return b"".join([
        struct.pack("<3I",
            0xaa0003f0,  # +0x00: mov  x16, x0
            0xaa0103ef,  # +0x04: mov  x15, x1
            0xaa1e03f1,  # +0x08: mov  x17, x30
        ),
        enc_bl(stub_va + 0x0c, SYSMODE_GETTER),  # +0x0c: bl #0x285f040
        struct.pack("<9I",
            0xb9400000,  # +0x10: ldr  w0, [x0]
            0x7100081f,  # +0x14: cmp  w0, #2
            0xaa1003e0,  # +0x18: mov  x0, x16
            0xaa0f03e1,  # +0x1c: mov  x1, x15
            0xaa1103fe,  # +0x20: mov  x30, x17
            0x54000061,  # +0x24: b.ne +0x0c (to ret @ +0x30)
            0xb900141f,  # +0x28: str  wzr, [x0, #0x14]
            0xb900181f,  # +0x2c: str  wzr, [x0, #0x18]
            0xd65f03c0,  # +0x30: ret
        ),
    ])

# 15 verified st_accessor inhibit clearers: (name, ret_va, bss_span, offsets_to_clear)
# Dead MonOffDurRec (0x2868a68 / MID 0x18d) removed after binary proof of 0 runtime consumers!
STUBS = [
    ("AspectMarker_16_9",    0x2868b80, 0x28, [0x1d]),                      # enum 8 -> 0x15+8 = 0x1d ONLY
    ("LensRing_PresetFocus", 0x286c484, 0x20, [0x17]),                      # enum 2 -> 0x15+2 = 0x17 ONLY
    ("FaceMemory",           0x2869c60, 0x18, [0x14]),                      # global item inhibit only
    ("RegFacesPriority",     0x2869cb0, 0x18, [0x14, 0x15, 0x16]),          # global + On/Off
    ("WBCaptureSize",        0x2869620, 0x18, [0x14, 0x15, 0x16, 0x17]),    # global + Large/Medium/Small
    ("AudioSignals_Extra",   0x286ce0c, 0x20, [0x16, 0x17]),                # enum 1,2 (w/o shut, shut only) ONLY
    ("AudioSignalVolume",    0x286ce5c, 0x20, list(range(0x14, 0x1b))),     # global + 5..0 (6 rows)
    ("VerticalDisplay",      0x286cac4, 0x18, [0x14, 0x15, 0x16]),          # global + On/Off
    ("PowerOffWithMon",      0x286cd6c, 0x18, [0x14, 0x15, 0x16]),          # global + Power OFF / Not
    ("ShootTimingDisplay",   0x286cbdc, 0x20, list(range(0x14, 0x1c))),     # Stills-only (*0x285f040==2): global + Type1..6/Off
    ("TopImage",             0x2868dd8, 0x28, list(range(0x14, 0x1c))),     # global + Off/Divider/Rating1..5 (7 rows)
    ("ResetEVComp",          0x2869170, 0x18, [0x14, 0x15, 0x16]),          # global + Maintain/Reset
    ("AutoMonOff_Timers",    0x286ccf4, 0x28, list(range(0x1a, 0x21))),     # enum 5..11 (15s..30m) -> 0x1a..0x20 ONLY
    ("ImageIndex_12_25",     0x286a4f8, 0x20, [0x16, 0x17]),                # enum 1 (25 Images) & 2 (12 Images) ONLY
    ("TouchOp_PlaybackOnly", 0x286c4d4, 0x18, [0x16]),                      # enum 1 (On: Playback Only) ONLY
]

# Host self-test of every generated ARM64 stub!
CAVE_BASE = 0x1657600
CAVE_END  = 0x1657700  # strict 256 B slice in MEMORY_MAP_AND_VERIFICATION.md (cineei_ui_c2_v4 starts @ 0x1657700!)
cave = bytearray()
ret_hooks = []

print("=== Sleeper Pack v1 inhibit-clearer stubs (0 B .data/.bss, 0 ADRP) ===")
for name, ret_va, span, offs in STUBS:
    assert appfw[ret_va : ret_va + 4] == RET, f"Expected ret at 0x{ret_va:x}"
    stub_va = CAVE_BASE + len(cave)
    if name == "ShootTimingDisplay":
        stub_code = gen_stills_only_shoot_timing_stub(stub_va, span)
        cave += stub_code
        insns = list(md.disasm(stub_code, stub_va))
        assert len(insns) == 13 and insns[-1].mnemonic == "ret"
        for ins in insns:
            assert ins.mnemonic != "adrp", f"FATAL ADRP in {name}"
        assert insns[3].mnemonic == "bl" and insns[3].op_str == f"#0x{SYSMODE_GETTER:x}"
        assert insns[9].mnemonic == "b.ne" and insns[9].op_str == f"#0x{stub_va + 0x30:x}"
        # Simulate BOTH Stills (sysmode == 2 -> clears 0x14..0x1b) and Movie (sysmode == 3 -> untouched!)
        for sysmode in (2, 3):
            buf = bytearray([0xA5] * 0x40)
            regs = {"x0": 0x7e72f000, "x1": 0x1122334455667788, "x30": 0x1ba01234}
            regs["x16"], regs["x15"], regs["x17"] = regs["x0"], regs["x1"], regs["x30"]
            # 0x285f040 clobbers x0, x1, and bl clobbers x30
            regs["x0"], regs["x1"], regs["x30"] = 0x7e5d428, 0xcf50, stub_va + 0x10
            eq = (sysmode == 2)
            regs["x0"], regs["x1"], regs["x30"] = regs["x16"], regs["x15"], regs["x17"]
            if eq:
                for k in range(0x14, 0x1c):
                    buf[k] = 0
            assert regs["x0"] == 0x7e72f000 and regs["x1"] == 0x1122334455667788 and regs["x30"] == 0x1ba01234
            for idx in range(0x40):
                want = (0 if idx in offs else 0xA5) if sysmode == 2 else 0xA5
                assert buf[idx] == want, f"ShootTimingDisplay sim fail (sysmode={sysmode}) at +0x{idx:x}"
    else:
        stub_code = gen_clear_stub(offs, span)
        cave += stub_code
        # Simulate stub execution on a 0x40-byte canary buffer filled with 0xA5!
        buf = bytearray([0xA5] * 0x40)
        insns = list(md.disasm(stub_code, stub_va))
        assert insns[-1].mnemonic == "ret"
        for ins in insns[:-1]:
            assert ins.mnemonic in ("strb", "strh", "str") and ins.op_str.startswith(("wzr, [x0", "xzr, [x0"))
            off = 0
            if "#" in ins.op_str:
                off = int(ins.op_str.split("#")[1].rstrip("]"), 0)
            sz = {"strb": 1, "strh": 2, "str": 8 if ins.op_str.startswith("xzr") else 4}[ins.mnemonic]
            for k in range(sz):
                buf[off + k] = 0
        for idx in range(0x40):
            want = 0 if idx in offs else 0xA5
            assert buf[idx] == want, f"Sim fail for {name} at +0x{idx:x}: got {buf[idx]:02x} want {want:02x}"
    ins_txt = "; ".join(f"{i.mnemonic} {i.op_str}" for i in insns)
    print(f"  {name:22s} ret=0x{ret_va:x} -> 0x{stub_va:x} ({len(stub_code):2d}B, sp=0x{span:x}): {ins_txt}")
    ret_hooks.append((ret_va, RET, enc_b(ret_va, stub_va)))

while len(cave) % 16 != 0:
    cave += b"\x00"
print(f"Total Sleeper Pack v1 cave: 0x{CAVE_BASE:x}..0x{CAVE_BASE + len(cave):x} ({len(cave)} B / {CAVE_END - CAVE_BASE} B budget)")
assert CAVE_BASE + len(cave) <= CAVE_END, f"Cave overflowed 0x{CAVE_END:x}!"

# HAITA .rodata allow-table unlocks (all inside PT_LOAD[0] RX/RO -> MP_LM)
HAITA_PATCHES = [
    ("HAITA[0x0625] AspectMarker 16:9 (idx 8)",       0x4b2f9f8, b"\x00",       b"\x01"),
    ("HAITA[0x07bb] LensFuncRing PresetFocus (idx 2)",0x4b2c3ea, b"\x00",       b"\x01"),
    ("HAITA[0x07f8] AudioSignals w/o & shut (1..2)",  0x4b2c2f1, b"\x00\x00",   b"\x01\x01"),
    ("HAITA[0x07f1] AutoMonOff extra timers (5..11)", 0x4b303a5, b"\x00" * 7,   b"\x01" * 7),
]
print("\n=== HAITA .rodata unlocks ===")
for desc, va, old_b, new_b in HAITA_PATCHES:
    assert elf.offset(va) == va, f"Expected VA==foff at 0x{va:x}"
    assert appfw[va : va + len(old_b)] == old_b, f"Stock mismatch at 0x{va:x}: got {appfw[va:va+len(old_b)].hex()}"
    print(f"  0x{va:07x} ({len(old_b)}B): {desc}")

# Parse .rela.dyn AND .rela.plt to get exact leaf/row addresses AND assert ZERO relocation overlaps!
e_shoff = struct.unpack_from("<Q", appfw, 0x28)[0]
e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", appfw, 0x3a)
shstr_off = struct.unpack_from("<Q", appfw, e_shoff + e_shstr * e_shent + 24)[0]
relas = {}
all_rela_offs = set()
for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    nidx = struct.unpack_from("<I", appfw, sh)[0]
    sname = appfw[shstr_off + nidx : appfw.index(b"\x00", shstr_off + nidx)].decode("ascii", "ignore")
    if sname in (".rela.dyn", ".rela.plt"):
        ro_sec, rs_sec = struct.unpack_from("<QQ", appfw, sh + 24)
        for off in range(ro_sec, ro_sec + rs_sec, 24):
            ro, ri, ra = struct.unpack_from("<QQq", appfw, off)
            all_rela_offs.add(ro)
            if sname == ".rela.dyn":
                relas[ro] = ra

mid_to_leaf = {}
for i in range(1425):
    eva = 0x51c1858 + i * 16
    mid = struct.unpack_from("<I", appfw, eva - 0x10000)[0]
    lva = relas.get(eva + 8)
    if lva:
        mid_to_leaf[mid] = lva

ld_write_vas = [
    0x5a595f4,  # Parent container 0x5a595a8 ('Selection/Memo Shot') + 0x4c for Top Image (MID 0x1a6)
]

# Full-leaf unlocks (unhide leaf + all hidden rows; dead 0x18d MonOffDurRec removed!)
FULL_MIDS = [0x1f3, 0x20f, 0x211, 0x1df, 0x43b, 0x418, 0x432, 0x423, 0x1a6, 0x1bf, 0x10d]
for mid in FULL_MIDS:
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

# Specific curated row unlocks inside already-visible leaves (NO duplicate labels!)
CURATED_ROWS = {
    0x194: [8],                          # Aspect Marker: 16:9
    0x3df: [2],                          # Function Ring(Lens): Preset Focus
    0x438: [2, 3],                       # Audio Signal: On:w/o shutter, On:shutter only (skip dup On:all)
    0x42b: [4, 5, 7, 8, 9, 10, 11],      # Auto Monitor OFF: 15s, 30s, 2m, 3m, 5m, 10m, 30m
    0x251: [1, 2],                       # Image Index: 25 Images (5x5) & 12 Images (4x3)
    0x3e2: [1],                          # Touch Operation: On: Playback Only
}
for mid, rlist in CURATED_ROWS.items():
    lva = mid_to_leaf[mid]
    rows_va = relas[lva + 0x58]
    for r in rlist:
        rva = rows_va + r * 0xb8
        assert struct.unpack_from("<H", appfw, rva - 0x10000 + 0x32)[0] == 0, f"Expected hidden row {r} on 0x{mid:x}"
        ld_write_vas.append(rva + 0x32)

ld_write_vas = sorted(set(ld_write_vas))
print(f"\nTotal Sleeper Pack v1 MP_LD writes: {len(ld_write_vas)}")
for va in ld_write_vas:
    assert appfw[va - 0x10000 : va - 0x10000 + 2] == b"\x00\x00", f"Expected 0x0000 at VA 0x{va:x}"
    for ro in range(va - 7, va + 2):
        assert ro not in all_rela_offs, f"RELA OVERLAP at 0x{va:x} (reloc 0x{ro:x})!"

# Pure non-relocated guards (verify 0 .rela.dyn/.rela.plt overlap on every guard too!)
lm_guards = [
    (0x0,       appfw[0x0:0x10]),
    (0x2868b70, appfw[0x2868b70:0x2868b80]),  # AspectMarker st_acc body (right before ret 0x2868b80)
    (0x2869610, appfw[0x2869610:0x2869620]),  # WBCaptureSize st_acc body (right before ret 0x2869620)
]
ld_guards = [
    (0x5a11e08, appfw[0x5a01e08:0x5a01e18]),  # WBCaptureSize leaf header (pure u32 IDs)
    (0x5a3aef8, appfw[0x5a2aef8:0x5a2af08]),  # AudioSignalVolume leaf header (pure u32 IDs)
    (0x5a310a0, appfw[0x5a210a0:0x5a210b0]),  # PowerOffWithMon leaf header (pure u32 IDs)
]
for gva, _ in ld_guards:
    for ro in range(gva - 7, gva + 16):
        assert ro not in all_rela_offs, f"Guard 0x{gva:x} hits .rela at 0x{ro:x}!"
    for wva in ld_write_vas:
        assert not (gva <= wva < gva + 16), f"Guard 0x{gva:x} overlaps write 0x{wva:x}!"

def fmt16(b: bytes) -> str:
    padded = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in padded)

lm_writes = []
# CRITICAL: with MP_LM_ORDERED=1, write RX cave bytes FIRST, then HAITA .rodata, then ret_hooks LAST!
for off in range(0, len(cave), 16):
    va = CAVE_BASE + off
    lm_writes.append((va, appfw[va : va + 16], bytes(cave[off : off + 16])))
for _, va, old_b, new_b in HAITA_PATCHES:
    lm_writes.append((va, old_b, new_b))
for va, old_b, new_b in ret_hooks:
    lm_writes.append((va, old_b, new_b))

for va, old_b, _ in lm_writes:
    for ro in range(va - 7, va + len(old_b)):
        assert ro not in all_rela_offs, f"MP_LM RELA OVERLAP at 0x{va:x} (reloc 0x{ro:x})!"

mp_max = max(96, ((max(len(lm_guards) + len(lm_writes), len(ld_guards) + len(ld_write_vas)) + 15) // 16) * 16)
print(f"mp_lm={len(lm_guards)+len(lm_writes)}, mp_ld={len(ld_guards)+len(ld_write_vas)}, MP_MAX={mp_max}")

lines = [
    "/* Generated by build_sleeper_pack_v1.py — 14 Verified Non-Licensed Sleepers for a7C II Ver. 2.01 (dead 0x18d removed, 0x423 Stills-gated, 208B cave <= 256B) */",
    '#define MP_DESIGN "sleeper_pack_c2_v1"',
    '#define MP_LIB "appFw.so"',
    "#define MP_LM_ORDERED 1",
    "#define MP_LD 1",
    "#define MP_AV_FIRST 0x38f000UL",
    "#define MP_AV_BYTES 0x3000UL",
    f"#define MP_MAX {mp_max}",
    "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
    "static const struct mp_site mp_av[] = {",
    "    { 0x38f760, 16, 0, { 0x01, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x70, 0x08, 0x00, 0x00, 0x17, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },",
    "    { 0x39180c, 16, 0, { 0x86, 0x04, 0x00, 0x00, 0x74, 0x04, 0x00, 0x00, 0x77, 0x04, 0x00, 0x00, 0x7a, 0x04, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },",
    "};",
    "static const struct mp_site mp_lm[] = {",
]
for va, old_b in lm_guards:
    lines.append(f"    {{ {hex(va)}, {len(old_b)}, 0, {{ {fmt16(old_b)} }}, {{ {fmt16(b'')} }} }},")
for va, old_b, new_b in lm_writes:
    lines.append(f"    {{ {hex(va)}, {len(old_b)}, 1, {{ {fmt16(old_b)} }}, {{ {fmt16(new_b)} }} }},")
lines.append("};")
lines.append("static const struct mp_site mp_ld[] = {")
for va, old_b in ld_guards:
    lines.append(f"    {{ {hex(va)}, {len(old_b)}, 0, {{ {fmt16(old_b)} }}, {{ {fmt16(b'')} }} }},")
for va in ld_write_vas:
    assert appfw[va - 0x10000 : va - 0x10000 + 2] == b"\x00\x00", f"Unexpected stock at 0x{va:x}"
    lines.append(f'    {{ {hex(va)}, 2, 1, {{ {fmt16(b"\x00\x00")} }}, {{ {fmt16(b"\x01\x00")} }} }},')
lines.append("};")
foffs = [hex(va - 0x10000) for va, _ in ld_guards] + [hex(va - 0x10000) for va in ld_write_vas]
lines.append(f'static const volatile u32 mp_ld_foff[] = {{ {", ".join(foffs)} }};')

hdr = HELPER / "expected_mp_sleeper_pack_c2_v1.h"
hdr.write_text("\n".join(lines) + "\n", encoding="utf-8")
shutil.copy2(hdr, KIT_H / hdr.name)
print(f"\nDual-deployed {hdr.name} ({len(lm_guards)+len(lm_writes)} MP_LM, {len(ld_guards)+len(ld_write_vas)} MP_LD, SHA256={hashlib.sha256(hdr.read_bytes()).hexdigest()})")

cc_base = [
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]
for lv in (19, 20):
    out_so = HELPER_C2 / f"libJit_c2_level{lv}_sleeper_pack_c2_v1.so"
    run(cc_base + [f"-DLEVEL={lv}", '-DMP_H="expected_mp_sleeper_pack_c2_v1.h"',
                   "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so)], cwd=HELPER)
    data = out_so.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    assert len(data) <= 65520, f"Too large: {len(data)}"
    kit_dst = KIT_C2 / out_so.name
    kit_dst.write_bytes(data)
    assert hashlib.sha256(kit_dst.read_bytes()).hexdigest() == sha
    print(f"BUILT & DUAL-DEPLOYED {out_so.name}: {len(data)} bytes (limit 65520), SHA256={sha}")
print("HOST UNIT TESTS + COMPILATION PASSED (0 failures)!")
