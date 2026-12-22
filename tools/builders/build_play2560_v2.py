"""Build, ARM64-emulate, and compile play2560_c2_v2 (All-Mode 4K 3:2 3840x2560 + 4K 2.4:1 3840x1600 +
5.7K 3:2 5760x3840 + 5.7K 2.4:1 5760x2400 + 6.9K 2.4:1 6912x2880 + 1080p 3:2 1920x1280
native in-camera playback + valid AVC/HEVC level_idc [L5.2 4K, L6.0 5.7K/6.9K] + libmpr gates).

Cave: libmpr.so RX 0x2e4540..0x2e4700 (440 B raw / 448 B budget; 0 B .data/.bss; 0 ADRP/ADR;
      strictly disjoint from og_multi_file @ 0x2e4700..0x2e4aaf & play57proxy @ 0x2e4ac0..0x2e4fff).

All 20 hooks (paired with play57proxy_c2_v2's 6 5.7K/6.9K width gates for complete 6-mode playback):
  1-6.   6-height 4K+ gates H6={2160,2560,1600,3840,2400,2880} via shared chk_h6 (0x1811a4, 0x21eac8,
         0x21ee40, 0x241ef0, 0x241fd8, 0x2421bc)
  7.     GetProfileId_HEVC (0x21ef9c): {2160,2560,1600} -> 0x21f018 (L5.2 0x9c);
         {3840,2400,2880} -> 0x21eff4 (spec-valid L6.0 0xb4 / L6.1 0xb7 instead of L4.1 0x7b!)
  8.     SetStreamPropertyAspectAndHdFlag 4K+ (0x221664): accepts width in {3840, 5760, 6912} -> *x2 = 1!
  9.     mpr::GetProfileLevel legacy compat (0x0ca94c)
  10-18. All 9 verified 1080p (1080 || 1280) gates (0x1811b4, 0x21eabc, 0x21ee38 [L5.1 0x33], 0x21efb0,
         0x220a20, 0x2215a0, 0x241fd0, 0x2421b4, 0x2424e0)
  19-20. GetProfileId_HEVC 4K 24p/30p (0x21f038: 0x96->0x9c) & 50p/60p (0x21f05c: 0x99->0x9c) L5.2 hvcC
"""
import hashlib, struct, subprocess
from pathlib import Path
import capstone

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
PY           = Path(_os.environ.get("A7CII_PYTHON", _sys.executable))
LIBMPR = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libmpr.so"
HELPER = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_HELPER = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2 = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
KIT_C2 = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

mpr = LIBMPR.read_bytes()
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout

def enc_b(pc, target):
    diff = (target - pc) // 4
    assert -(1 << 25) <= diff < (1 << 25)
    return struct.pack("<I", 0x14000000 | (diff & 0x03ffffff))

def enc_bl(pc, target):
    diff = (target - pc) // 4
    assert -(1 << 25) <= diff < (1 << 25)
    return struct.pack("<I", 0x94000000 | (diff & 0x03ffffff))

def enc_b_cond(pc, target, cond):
    diff = (target - pc) // 4
    assert -(1 << 18) <= diff < (1 << 18)
    return struct.pack("<I", 0x54000000 | ((diff & 0x7ffff) << 5) | cond)

def enc_b_eq(pc, target): return enc_b_cond(pc, target, 0x0)
def enc_b_ne(pc, target): return enc_b_cond(pc, target, 0x1)
def enc_ret(): return struct.pack("<I", 0xd65f03c0)

def enc_cmp_w_imm(rn, imm12):
    assert 0 <= rn < 31 and 0 <= imm12 <= 0xfff
    return struct.pack("<I", 0x7100001f | (imm12 << 10) | (rn << 5))

def enc_cmp_w_reg(rn, rm):
    assert 0 <= rn < 31 and 0 <= rm < 31
    return struct.pack("<I", 0x6b00001f | (rm << 16) | (rn << 5))

def enc_mov_w(rd, rm):
    return struct.pack("<I", 0x2a0003e0 | (rm << 16) | rd)

def enc_mov_x(rd, rm):
    return struct.pack("<I", 0xaa0003e0 | (rm << 16) | rd)

def enc_uxth_w(rd, rn):
    return struct.pack("<I", 0x53003c00 | (rn << 5) | rd)

def enc_lsr_w_imm(rd, rn, sh):
    return struct.pack("<I", 0x53007c00 | (sh << 16) | (rn << 5) | rd)

def enc_tst_w_bit0(rn):
    return struct.pack("<I", 0x7200001f | (rn << 5))

def enc_movz_w(rd, imm16, hw=0):
    return struct.pack("<I", 0x52800000 | (hw << 21) | (imm16 << 5) | rd)

def enc_movk_w(rd, imm16, hw=1):
    return struct.pack("<I", 0x72800000 | (hw << 21) | (imm16 << 5) | rd)

CAVE_BASE = 0x2e4540
CAVE_END  = 0x2e4700
assert all(b == 0 for b in mpr[CAVE_BASE:CAVE_END]), "Cave 0x2e4540..0x2e4700 not zero!"

cave = bytearray()
hooks = []

print("=== Building Wave 12 play2560_c2_v2 (4K+5.7K+6.9K H6 + L5.2/L6.0 + Mp4Valid_4K + 1080p 1280) @ 0x2e4540 ===")

# 0. Shared leaf helper chk_h6 @ CAVE_BASE (48 B):
#    Input w16; returns with Z=1 iff w16 in {0x870, 0xa00, 0x640, 0xf00, 0x960, 0xb40}.
#    Secondary entrypoint chk_h6_hi (+24 B): Z=1 iff w16 in {0xf00, 0x960, 0xb40} (5.7K/6.9K L6.0)!
#    Clobbers ONLY w16 (verified dead across all target functions)!
chk_h6_va    = CAVE_BASE + len(cave)
chk_h6_ret   = chk_h6_va + 44
chk_h6_hi_va = chk_h6_va + 24
h6_vals = (0x870, 0xa00, 0x640, 0xf00, 0x960, 0xb40)
parts = []
for idx, v in enumerate(h6_vals):
    parts.append(enc_cmp_w_imm(16, v))
    if idx + 1 < len(h6_vals):
        parts.append(enc_b_eq(chk_h6_va + len(parts) * 4, chk_h6_ret))
parts.append(enc_ret())
chk_h6_blob = b"".join(parts)
assert len(chk_h6_blob) == 48
cave += chk_h6_blob
print(f"  {'chk_h6':18s} 0x{chk_h6_va:06x} (chk_h6_hi=0x{chk_h6_hi_va:06x}, 48 B)")

# 1. Six 4K/5.7K/6.9K height gates (20 B each -> 120 B; preserves x30 via x17, clobbers only w16/x17!)
H6_SITES = [
    ("4K_CompareRes", 0x1811a4, 1),
    ("4K_SizeToEnum", 0x21eac8, 1),
    ("4K_ProfId_AVC", 0x21ee40, 0),
    ("4K_XavcKey1",   0x241ef0, 1),
    ("4K_XavcKey2",   0x241fd8, 0),
    ("4K_XavcKey3",   0x2421bc, 2),
]
for name, va, reg in H6_SITES:
    exp_old = enc_cmp_w_imm(reg, 0x870)
    assert mpr[va:va+4] == exp_old, f"Mismatch at {name} 0x{va:x}"
    stub_va = CAVE_BASE + len(cave)
    stub = (
        enc_mov_w(16, reg) +
        enc_mov_x(17, 30) +
        enc_bl(stub_va + 8, chk_h6_va) +
        enc_mov_x(30, 17) +
        enc_b(stub_va + 16, va + 4)
    )
    assert len(stub) == 20
    cave += stub
    hooks.append((va, exp_old, enc_b(va, stub_va)))
    print(f"  {name:18s} 0x{va:06x} -> 0x{stub_va:06x}: w{reg} in H6 (20 B)")

# 2. 4K_ProfId_HEVC @ 0x21ef9c (36 B):
#    {3840, 2400, 2880} -> 0x21eff4 (HEVC L6.0 0xb4 / L6.1 0xb7);
#    {2160, 2560, 1600} -> returns Z=1 to 0x21efa0 (b.eq 0x21f018 -> HEVC L5.2 0x9c);
#    all other heights  -> returns Z=0 to 0x21efa0 (falls through to 8K 0x10e0 / 1080p 0x438)!
hevc_va = 0x21ef9c
hevc_old = enc_cmp_w_imm(0, 0x870)
assert mpr[hevc_va:hevc_va+4] == hevc_old
stub_va = CAVE_BASE + len(cave)
stub_hevc = (
    enc_mov_w(16, 0) +                     # +0x00
    enc_mov_x(17, 30) +                    # +0x04
    enc_bl(stub_va + 8, chk_h6_hi_va) +    # +0x08: 5.7K/6.9K (3840, 2400, 2880)?
    enc_mov_x(30, 17) +                    # +0x0c
    enc_b_ne(stub_va + 16, stub_va + 24) + # +0x10
    enc_b(stub_va + 20, 0x21eff4) +        # +0x14: -> L6.0 (0xb4) / L6.1 (0xb7)!
    enc_bl(stub_va + 24, chk_h6_va) +      # +0x18: 4K (2160, 2560, 1600)?
    enc_mov_x(30, 17) +                    # +0x1c
    enc_b(stub_va + 32, hevc_va + 4)       # +0x20: -> 0x21efa0 (b.eq 0x21f018 L5.2)
)
assert len(stub_hevc) == 36
cave += stub_hevc
hooks.append((hevc_va, hevc_old, enc_b(hevc_va, stub_va)))
print(f"  {'4K_ProfId_HEVC':18s} 0x{hevc_va:06x} -> 0x{stub_va:06x}: 4K->L5.2, 5.7K/6.9K->L6.0 (36 B)")

# 3. Mp4Valid_4K @ 0x221664 (40 B, replaces `cmp w0, w1` inside SetStreamPropertyAspectAndHdFlag):
#    w0 = (height << 16) | width; w1 = 0x08700f00.
#    Returns to 0x221668 (`b.ne #0x221674; mov w0, #1`) with Z=1 iff width in {3840, 5760, 6912}!
#    Preserves 4096x2160 (*x2=4) & 7680x4320 (*x2=1) stock paths 100% identically!
mp4_4k_va = 0x221664
mp4_4k_old = enc_cmp_w_reg(0, 1)
assert mpr[mp4_4k_va:mp4_4k_va+4] == mp4_4k_old
stub_va = CAVE_BASE + len(cave)
mp4_ret = stub_va + 36
stub_mp4_4k = (
    enc_uxth_w(16, 0) +                    # +0x00: w16 = width
    enc_cmp_w_imm(16, 0xf00) +             # +0x04: 3840?
    enc_b_eq(stub_va + 8, mp4_ret) +       # +0x08: Z=1
    enc_tst_w_bit0(16) +                   # +0x0c: odd width?
    enc_b_ne(stub_va + 16, mp4_ret) +      # +0x10: odd -> Z=0!
    enc_lsr_w_imm(16, 16, 1) +             # +0x14: w16 = width / 2
    enc_cmp_w_imm(16, 0xb40) +             # +0x18: 5760 / 2?
    enc_b_eq(stub_va + 28, mp4_ret) +      # +0x1c: Z=1
    enc_cmp_w_imm(16, 0xd80) +             # +0x20: 6912 / 2? (sets Z=1 iff 6912, else Z=0!)
    enc_b(mp4_ret, mp4_4k_va + 4)          # +0x24: -> 0x221668 (b.ne #0x221674)
)
assert len(stub_mp4_4k) == 40
cave += stub_mp4_4k
hooks.append((mp4_4k_va, mp4_4k_old, enc_b(mp4_4k_va, stub_va)))
print(f"  {'Mp4Valid_4K':18s} 0x{mp4_4k_va:06x} -> 0x{stub_va:06x}: w in {{3840,5760,6912}} -> *x2=1 (40 B)")

# 4. All 7 1080p (0x438 || 0x500, 16 B each -> 112 B, zero register clobber!)
HD_SITES = [
    ("HD_CompareRes",    0x1811b4, 1),
    ("HD_ProfId_HEVC",   0x21efb0, 0),
    ("HD_Mp4Flag",       0x220a20, 3),
    ("HD_Mp4Valid",      0x2215a0, 0),
    ("HD_XavcKey2",      0x241fd0, 0),
    ("HD_XavcKey3",      0x2421b4, 2),
    ("HD_XavcKey4",      0x2424e0, 1),
]
for name, va, reg in HD_SITES:
    exp_old = enc_cmp_w_imm(reg, 0x438)
    assert mpr[va:va+4] == exp_old, f"Mismatch at {name} 0x{va:x}"
    stub_va = CAVE_BASE + len(cave)
    stub = (
        enc_cmp_w_imm(reg, 0x438) +
        enc_b_eq(stub_va + 4, stub_va + 12) +
        enc_cmp_w_imm(reg, 0x500) +
        enc_b(stub_va + 12, va + 4)
    )
    assert len(stub) == 16
    cave += stub
    hooks.append((va, exp_old, enc_b(va, stub_va)))
    print(f"  {name:18s} 0x{va:06x} -> 0x{stub_va:06x}: w{reg} in {{0x438, 0x500}} (16 B)")

# 5. HD_SizeToEnum @ 0x21eabc (20 B)
sz_va = 0x21eabc
sz_old = mpr[sz_va:sz_va+4]
ins_sz = next(md.disasm(sz_old, sz_va))
assert f"{ins_sz.mnemonic} {ins_sz.op_str}" == "ccmp w1, w3, #0, eq"
stub_va = CAVE_BASE + len(cave)
stub_sz = (
    enc_b_ne(stub_va + 0, stub_va + 16) +
    enc_cmp_w_imm(1, 0x438) +
    enc_b_eq(stub_va + 8, stub_va + 16) +
    enc_cmp_w_imm(1, 0x500) +
    enc_b(stub_va + 16, sz_va + 4)
)
assert len(stub_sz) == 20
cave += stub_sz
hooks.append((sz_va, sz_old, enc_b(sz_va, stub_va)))
print(f"  {'HD_SizeToEnum':18s} 0x{sz_va:06x} -> 0x{stub_va:06x} (20 B)")

# 6. HD_ProfId_AVC @ 0x21ee38 (20 B: 1920x1280 -> Level 5.1 0x33 @ 0x21eeb8)
avc_va = 0x21ee38
avc_old = enc_cmp_w_imm(0, 0x438)
assert mpr[avc_va:avc_va+4] == avc_old
ins_l51 = list(md.disasm(mpr[0x21eeb8:0x21eec0], 0x21eeb8))
assert ins_l51[0].mnemonic == "mov" and ins_l51[0].op_str == "w0, #0x33" and ins_l51[1].mnemonic == "ret"
stub_va = CAVE_BASE + len(cave)
stub_avc = (
    enc_cmp_w_imm(0, 0x500) +
    enc_b_eq(stub_va + 4, stub_va + 16) +
    enc_cmp_w_imm(0, 0x438) +
    enc_b(stub_va + 12, avc_va + 4) +
    enc_b(stub_va + 16, 0x21eeb8)
)
assert len(stub_avc) == 20
cave += stub_avc
hooks.append((avc_va, avc_old, enc_b(avc_va, stub_va)))
print(f"  {'HD_ProfId_AVC':18s} 0x{avc_va:06x} -> 0x{stub_va:06x} (20 B)")

# 7. Legacy GetProfileLevel compat @ 0x0ca94c (44 B)
PROF_VA = 0x0ca94c
PROF_RET = 0x0caad4
exp_prof = enc_movz_w(2, 0x3d)
assert mpr[PROF_VA:PROF_VA+4] == exp_prof
stub_va = CAVE_BASE + len(cave)
done_va = stub_va + 0x28
stub8 = (
    enc_movz_w(1, 0x247b) + enc_cmp_w_reg(0, 1) + enc_movz_w(2, 0x30) + enc_b_eq(stub_va + 0x0c, done_va) +
    enc_movz_w(1, 0x1028) + enc_movk_w(1, 0x7a, hw=1) + enc_cmp_w_reg(0, 1) + enc_movz_w(2, 0x1b) +
    enc_b_eq(stub_va + 0x20, done_va) + enc_movz_w(2, 0x3d) + enc_b(done_va, PROF_RET)
)
assert len(stub8) == 44
cave += stub8
hooks.append((PROF_VA, exp_prof, enc_b(PROF_VA, stub_va)))
print(f"  {'GetProfileLevel':18s} 0x{PROF_VA:06x} -> 0x{stub_va:06x} (44 B)")

# 8. GetProfileId_HEVC 4K hvcC general_level_idc L5.2 (0x9c) direct 4-byte patches
for hname, hva, hold_imm in [("HEVC_4K24_L52", 0x21f038, 0x96), ("HEVC_4K60_L52", 0x21f05c, 0x99)]:
    hold_b = enc_movz_w(0, hold_imm)
    hnew_b = enc_movz_w(0, 0x9c)
    assert mpr[hva:hva+4] == hold_b, f"Mismatch at {hname} 0x{hva:x}"
    hooks.append((hva, hold_b, hnew_b))
    print(f"  {hname:18s} 0x{hva:06x}: mov w0, #0x{hold_imm:x} -> mov w0, #0x9c")

raw_len = len(cave)
while len(cave) % 16 != 0:
    cave += b"\x00"
print(f"Total play2560_c2_v2 cave: 0x{CAVE_BASE:06x}..0x{CAVE_BASE+len(cave):06x} ({raw_len} B raw, {len(cave)} B padded / {CAVE_END-CAVE_BASE} B budget)")
assert CAVE_BASE + len(cave) <= CAVE_END, f"Cave overflowed 0x{CAVE_END:x}!"

# Capstone audit of ENTIRE cave (0 ADRP, 0 ADR, 0 decode gaps) + all 20 hooks + real ARM64 stub simulation!
cave_insns = list(md.disasm(bytes(cave[:raw_len]), CAVE_BASE))
assert len(cave_insns) * 4 == raw_len, "Decode gap in play2560_c2_v2 cave!"
for ins in cave_insns:
    assert ins.mnemonic not in ("adrp", "adr"), f"Forbidden {ins.mnemonic} @ 0x{ins.address:x}"
by_va = {i.address: i for i in cave_insns}

patched = bytearray(mpr)
patched[CAVE_BASE : CAVE_BASE + len(cave)] = cave
for va, old_b, new_b in hooks:
    assert patched[va:va+4] == old_b
    patched[va:va+4] = new_b
    hi = next(md.disasm(bytes(new_b), va))
    if va in (0x21f038, 0x21f05c):
        assert hi.mnemonic == "mov" and hi.op_str == "w0, #0x9c"
    else:
        assert hi.mnemonic == "b"

def sim_cave(start_va, init_regs, stop_vas):
    regs = {k: v for k, v in init_regs.items()}
    regs.setdefault(30, 0xdead0000)
    z = 0
    pc = start_va
    for _ in range(64):
        if pc in stop_vas:
            return pc, z, regs
        ins = by_va[pc]
        m, op = ins.mnemonic, ins.op_str
        p = [x.strip() for x in op.split(",")] if op else []
        def ridx(s): return int(s[1:])
        def rval(s): return (regs.get(ridx(s), 0) & (0xffffffff if s[0] == "w" else 0xffffffffffffffff))
        if m == "mov":
            regs[ridx(p[0])] = int(p[1].lstrip("#"), 0) if p[1].startswith("#") else rval(p[1])
            pc += 4
        elif m == "uxth":
            regs[ridx(p[0])] = rval(p[1]) & 0xffff
            pc += 4
        elif m == "lsr":
            regs[ridx(p[0])] = (rval(p[1]) >> int(p[2].lstrip("#"), 0)) & 0xffffffff
            pc += 4
        elif m == "cmp":
            rhs = int(p[1].lstrip("#"), 0) if p[1].startswith("#") else rval(p[1])
            z = 1 if rval(p[0]) == rhs else 0
            pc += 4
        elif m == "tst":
            rhs = int(p[1].lstrip("#"), 0)
            z = 1 if (rval(p[0]) & rhs) == 0 else 0
            pc += 4
        elif m == "b":
            pc = int(p[0].lstrip("#"), 0)
        elif m == "bl":
            regs[30] = pc + 4
            pc = int(p[0].lstrip("#"), 0)
        elif m == "ret":
            pc = regs[30]
        elif m == "b.eq":
            pc = int(p[0].lstrip("#"), 0) if z else pc + 4
        elif m == "b.ne":
            pc = int(p[0].lstrip("#"), 0) if not z else pc + 4
        else:
            raise AssertionError(f"Unhandled sim insn: {m} {op}")
    raise AssertionError(f"Sim timeout from 0x{start_va:x}")

# Verify H6 stubs, ProfId_HEVC L5.2 vs L6.0, and Mp4Valid_4K across exhaustive test inputs!
hook_tgt = {va: int(next(md.disasm(nb, va)).op_str.lstrip("#"), 0) for va, _, nb in hooks if va not in (0x21f038, 0x21f05c)}
for name, va, reg in H6_SITES:
    for h in (720, 1080, 1280, 1600, 2160, 2400, 2560, 2880, 3840, 4320):
        pc, z, regs = sim_cave(hook_tgt[va], {reg: h, 30: 0x12345678}, {va + 4})
        assert pc == va + 4 and regs[30] == 0x12345678 and z == (1 if h in h6_vals else 0), (name, h, z)

for h in (720, 1080, 1280, 1600, 2160, 2400, 2560, 2880, 3840, 4320):
    pc, z, regs = sim_cave(hook_tgt[hevc_va], {0: h, 30: 0x12345678}, {0x21eff4, hevc_va + 4})
    assert regs[30] == 0x12345678
    if h in (3840, 2400, 2880):
        assert pc == 0x21eff4, f"ProfId_HEVC h={h} failed L6.0 route: 0x{pc:x}"
    elif h in (2160, 2560, 1600):
        assert pc == hevc_va + 4 and z == 1, f"ProfId_HEVC h={h} failed L5.2 route"
    else:
        assert pc == hevc_va + 4 and z == 0, f"ProfId_HEVC h={h} false match"

for w, h, want in [
    (3840, 2160, 1), (3840, 2560, 1), (3840, 1600, 1),
    (5760, 3840, 1), (5760, 2400, 1), (6912, 2880, 1),
    (4096, 2160, 0), (7680, 4320, 0), (1920, 1080, 0),
    (5761, 2400, 0), (6913, 2880, 0),
]:
    pc, z, regs = sim_cave(hook_tgt[mp4_4k_va], {0: (h << 16) | w, 1: 0x08700f00}, {mp4_4k_va + 4})
    assert pc == mp4_4k_va + 4 and z == want, f"Mp4Valid_4K {w}x{h}: got {z}, want {want}"
print("  [PASS] ARM64 simulation verified ALL H6, ProfId_HEVC L5.2/L6.0, and Mp4Valid_4K stubs (0 ADRP/ADR, x30 preserved)!")

# Write expected_mp_play2560_c2_v2.h (MP_LM_ORDERED 1: guards -> cave FIRST -> 20 hooks LAST!)
def fmt16(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in (b + b"\x00" * (16 - len(b))))

guards = [
    (0x0,      mpr[0x0:0x10]),
    (0x0ca93c, mpr[0x0ca93c:0x0ca94c]),
    (0x21ee20, mpr[0x21ee20:0x21ee30]),
    (0x21ef88, mpr[0x21ef88:0x21ef98]),
    (0x241ec8, mpr[0x241ec8:0x241ed8]),
    (0x220a0c, mpr[0x220a0c:0x220a1c]),
    (0x221588, mpr[0x221588:0x221598]),
]
for gva, gb in guards:
    for hva, _, _ in hooks:
        assert not (gva <= hva < gva + len(gb)), f"Guard 0x{gva:x} overlaps hook 0x{hva:x}"

lm_writes = []
for off in range(0, len(cave), 16):
    va = CAVE_BASE + off
    lm_writes.append((va, b"\x00" * 16, bytes(cave[off : off + 16])))
for va, old_b, new_b in hooks:
    lm_writes.append((va, old_b, new_b))

mp_max = ((len(guards) + len(lm_writes) + 15) // 16) * 16
lines = [
    '/* Generated by build_play2560_v2.py: All-Mode 4K/5.7K/6.9K H6 + L5.2/L6.0 + Mp4Valid_4K + 1080p 1280 libmpr gates. */',
    '#define MP_DESIGN "play2560_c2_v2"',
    '#define MP_LIB "libmpr.so"',
    '#define MP_LM_ORDERED 1',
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
for va, g in guards:
    lines.append(f'    {{ {hex(va)}, {len(g)}, 0, {{ {fmt16(g)} }}, {{ {fmt16(b"")} }} }},')
for va, old_b, new_b in lm_writes:
    lines.append(f'    {{ {hex(va)}, {len(old_b)}, 1, {{ {fmt16(old_b)} }}, {{ {fmt16(new_b)} }} }},')
lines.append('};')
h_txt = "\n".join(lines) + "\n"
(HELPER / "expected_mp_play2560_c2_v2.h").write_text(h_txt, encoding="utf8")
(KIT_HELPER / "expected_mp_play2560_c2_v2.h").write_text(h_txt, encoding="utf8")

cc_base = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096"
]
for lv in (19, 20):
    out_so = HELPER_C2 / f"libJit_c2_level{lv}_play2560_c2_v2.so"
    run(cc_base + [f"-DLEVEL={lv}", '-DMP_H="expected_mp_play2560_c2_v2.h"',
                   "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so)], cwd=HELPER)
    data = out_so.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    assert len(data) <= 65520
    (KIT_C2 / out_so.name).write_bytes(data)
    print(f"BUILT {out_so.name}: {len(data)} bytes, SHA256={sha}")
print("ALL 20 HOOKS VERIFIED & COMPILED!")
