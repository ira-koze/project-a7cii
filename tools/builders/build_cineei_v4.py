"""Build, host-test, cross-compile, and exhaustively audit Dual-CPU True Cine EI / Cine EI Quick v4
(`cineei_ui_c2_v4`, L19/L20) for Sony ILCE-7CM2 (a7C II Ver. 2.01).

WAVE 4 DEEP AUDIT FIXES OVER v3 (100% binary-proven against unpacked Ver. 2.01 appFw.so + cpapp-b.bin + BK4):
  1. [CRITICAL — Direct 4K 24p Horizontal-Banding Amplifier] Single chokepoint hook at 0x34efc24
     inside 0x34efc10 (called by 0x34c8c18 IPC 0x200d/0x15f SET_ISO -> cpapp MLUT base_iso):
     - Drops partial v3 caller hook at 0x344daf8 (which missed 5 of 6 callers!).
     - Protects ALL 6 callers (0x3104d3c, 0x338e7c0, 0x33a5c34, 0x33a7c28, 0x33a9f48, 0x344daf8).
     - Gated on BOTH MovieMode (0x2879804 != 0) AND LogShooting in {2, 3}, with BaseSens==0
       fallback to clamped BaseISO / EIQuick >= 13.
  2. [HIGH — Still-Mode ISO Lock Prevention + Stale BaseSens Leak Fix] PID 0x4029 trampoline (0x352a678):
     - Checks BOTH [x29,#0x58] (MovieMode != 0) AND [x29,#0x50] (LogShooting in {2,3}).
     - Forces w21=0 (wire BaseSens=2 Off) & leaves ISO untouched in Still mode, Off, and Flexible ISO.
     - In Movie Cine EI / Quick, derives w21 (1/2) on BaseSens==0 transition and locks wire ISO to
       exact matching 0x0e (800) / 0x14 (3200).
  3. [HIGH — Eliminate ALL 6 Direct-ADRP Raw .bss Bypasses] Property table 0x5584c10 q[4] getters:
     - Hooks BaseISO (0x277541c), QuickThresh (0x2775458), EIQuick (0x2775494), ExpLow (0x27754d0),
       ExpHigh (0x277550c), HighBase (0x282ac6c) after stock ADRP (zero ADRP in cave) so HAITA
       (0x24cb320, ISO wheel 0x26a856c/0x26a8660) & property-sync (0x28bb0c8) never read raw 0x19/0x02/12800.
  4. [MEDIUM-HIGH — Clamp EI_Active (prop 0x1e02)] Pointer getter (0x288e388) + raw getter (0x282a8c4):
     - Clamps outside [1..19] (ISO 200..12800) -> (BaseSens==2 ? 13 : 7), blocking dirty v2 NVRAM 0x19.
  5. [MEDIUM — Live-Sync StopEV_1e0e / StopEV_Low / StopEV_High] Pointer & raw getters:
     - Syncs exact 0x253ba24 StopEV formula on read so Base ISO toggles update HUD +/- X.XE immediately.
  6. Retains ALL verified v3 fixes (mode-aware Base ISO/EI inhibits, native LogShooting inhibit
     preservation, inline ISO 3200 fixes, ExpHigh rows 1..13, real HAITA[0x0585] @ 0x4b2be98).
"""
import bisect
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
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
APPFW = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
HELPER = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2_TEST = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
HELPER_C2_KIT  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

sys.path.insert(0, str(REPO_TOOLS.parent / "scripts"))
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


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    p = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in p)


def enc_b(pc, target):            return struct.pack("<I", 0x14000000 | (((target - pc) // 4) & 0x3FFFFFF))
def enc_bl(pc, target):           return struct.pack("<I", 0x94000000 | (((target - pc) // 4) & 0x3FFFFFF))
def enc_b_cond(pc, target, cond): return struct.pack("<I", 0x54000000 | ((((target - pc) // 4) & 0x7FFFF) << 5) | cond)
def enc_cbz_w(pc, target, rt):    return struct.pack("<I", 0x34000000 | ((((target - pc) // 4) & 0x7FFFF) << 5) | (rt & 31))


# ==============================================================================
# 0. Verify ALL relative .bss offsets directly from unpacked appFw.so Ver. 2.01!
# ==============================================================================
elf = AppElf(APPFW)
appfw = elf.data
md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)


def decode_getter_addr(va):
    ins = list(md.disasm(appfw[va : va + 24], va))
    assert ins[0].mnemonic == "adrp", f"Expected adrp at 0x{va:x}"
    addr = int(ins[0].op_str.split("#")[1], 16)
    for x in ins[1:]:
        if x.mnemonic == "ret":
            break
        assert x.mnemonic == "add", f"Unexpected {x.mnemonic} at 0x{x.address:x}"
        imm = int(x.op_str.split("#")[1].split(",")[0], 16)
        if "lsl #12" in x.op_str:
            imm <<= 12
        addr += imm
    return addr


bss_addrs = {
    "LogShooting_val":  decode_getter_addr(0x286725c),
    "LogShooting_st":   decode_getter_addr(0x2867270),
    "BaseISO_val":      decode_getter_addr(0x2868f6c),
    "BaseISO_st":       decode_getter_addr(0x2868f80),
    "QuickThresh_val":  decode_getter_addr(0x2868f94),
    "EIQuick_val":      decode_getter_addr(0x2868fbc),
    "EIQuick_st":       decode_getter_addr(0x2868fd0),
    "ExpLow_val":       decode_getter_addr(0x2868fe4),
    "ExpLow_st":        decode_getter_addr(0x2868ff8),
    "ExpHigh_val":      decode_getter_addr(0x286900c),
    "ExpHigh_st":       decode_getter_addr(0x2869020),
    "MovieMode_val":    decode_getter_addr(0x2879804),
    "EI_Active_1e02":   decode_getter_addr(0x288e378),
    "HighBase_1e03":    decode_getter_addr(0x288e3a0),
    "BaseSens_1e04":    decode_getter_addr(0x288e3c8),
    "StopEV_1e0e":      decode_getter_addr(0x288e558),
    "StopEV_Low_1e0f":  decode_getter_addr(0x288e580),
    "StopEV_High_1e10": decode_getter_addr(0x288e5a8),
}
print("Decoded appFw.so static .bss addresses:", {k: hex(v) for k, v in bss_addrs.items()})
assert (bss_addrs["LogShooting_st"] + 0x14) - bss_addrs["LogShooting_val"] == 0x001c
assert bss_addrs["BaseISO_val"]      - bss_addrs["LogShooting_val"] == 0x1a78
assert bss_addrs["BaseISO_st"]       - bss_addrs["LogShooting_val"] == 0x1a80
assert bss_addrs["EIQuick_st"]       - bss_addrs["LogShooting_val"] == 0x1ad8
assert bss_addrs["ExpLow_st"]        - bss_addrs["LogShooting_val"] == 0x1b10
assert bss_addrs["ExpLow_st"]        - bss_addrs["BaseISO_val"]     == 0x0098
assert bss_addrs["ExpHigh_st"]       - bss_addrs["LogShooting_val"] == 0x1b48
assert bss_addrs["ExpHigh_st"]       - bss_addrs["BaseISO_val"]     == 0x00d0
assert bss_addrs["BaseSens_1e04"]    - bss_addrs["EI_Active_1e02"]  == 0x0080
assert bss_addrs["StopEV_1e0e"]      - bss_addrs["LogShooting_val"] == 0x7dd50
assert bss_addrs["StopEV_1e0e"]      - bss_addrs["EIQuick_val"]     == 0x7c280
assert bss_addrs["StopEV_Low_1e0f"]  - bss_addrs["LogShooting_val"] == 0x7dd80
assert bss_addrs["StopEV_Low_1e0f"]  - bss_addrs["ExpLow_val"]      == 0x7c278
assert bss_addrs["StopEV_High_1e10"] - bss_addrs["LogShooting_val"] == 0x7ddb0
assert bss_addrs["StopEV_High_1e10"] - bss_addrs["ExpHigh_val"]     == 0x7c270
# Verify page-relative offsets for all 10 .act (+0x28) AND 5 Group A .set (+0x20) getters in prop table 0x5584c38
assert bss_addrs["LogShooting_st"] - bss_addrs["LogShooting_val"] == 8
assert (bss_addrs["BaseISO_val"]      & 0xfff) == 0xef0
assert (bss_addrs["BaseISO_st"]       & 0xfff) == 0xef8
assert (bss_addrs["QuickThresh_val"]  & 0xfff) == 0xf10
assert ((bss_addrs["QuickThresh_val"] + 8) & 0xfff) == 0xf18
assert (bss_addrs["EIQuick_val"]      & 0xfff) == 0xf48
assert (bss_addrs["EIQuick_st"]       & 0xfff) == 0xf50
assert (bss_addrs["ExpLow_val"]       & 0xfff) == 0xf80
assert (bss_addrs["ExpLow_st"]        & 0xfff) == 0xf88
assert (bss_addrs["ExpHigh_val"]      & 0xfff) == 0xfb8
assert (bss_addrs["ExpHigh_st"]       & 0xfff) == 0xfc0
assert (bss_addrs["EI_Active_1e02"]   & 0xfff) == 0xf58
assert (bss_addrs["HighBase_1e03"]    & 0xfff) == 0xf90
assert (bss_addrs["StopEV_1e0e"]      & 0xfff) == 0x1c8
assert (bss_addrs["StopEV_Low_1e0f"]  & 0xfff) == 0x1f8
assert (bss_addrs["StopEV_High_1e10"] & 0xfff) == 0x228
print("ALL 31 ASLR-safe relative .bss deltas & .act/.set page offsets verified 100% against unpacked appFw.so!")

# ==============================================================================
# 1. Host-test cineei_stubs_v4.c (-DHOST_TEST -O2 -Wall -Wextra -Werror)
# ==============================================================================
run([
    str(PY), "-m", "ziglang", "cc", "-DHOST_TEST", "-Wall", "-Wextra", "-Werror", "-O2",
    str(TESTS / "test_cineei_stubs_v4.c"),
    str(SRC / "cineei_stubs_v4.c"),
    str(SRC / "cineei_logic.c"),
    "-o", str(MOD_ROOT / "test_cineei_stubs_v4.exe"),
])
print(run([str(MOD_ROOT / "test_cineei_stubs_v4.exe")]).strip())

# ==============================================================================
# 2. Cross-compile cineei_stubs_v4.c -> Dual RX caves (0 .data/.bss/.rodata, 0 ADRP)
# ==============================================================================
c_file   = SRC / "cineei_stubs_v4.c"
ld_file  = SRC / "cineei_stubs_v4.ld"
o_file   = MOD_ROOT / "cineei_stubs_v4.o"
elf_file = MOD_ROOT / "cineei_stubs_v4.elf"

run([
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-Os", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-fno-jump-tables", "-fomit-frame-pointer", "-Wall", "-Wextra", "-Werror",
    "-c", str(c_file), "-o", str(o_file),
])
run([
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib",
    f"-Wl,-T,{ld_file}", "-Wl,--build-id=none", "-Wl,-z,max-page-size=4096",
    str(o_file), "-o", str(elf_file),
])

elf_bytes = elf_file.read_bytes()
e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x3a)
shstr_off = struct.unpack_from("<Q", elf_bytes, e_shoff + e_shstr * e_shent + 24)[0]

syms = {}
want_syms = {
    "cineei_set_highbase_3200", "cineei_set_quick_thresh", "cineei_clr_log_shooting",
    "cineei_get_base_iso", "cineei_clr_base_iso",
    "cineei_get_ei_quick", "cineei_get_exp_low", "cineei_get_exp_high", "cineei_get_ei_active",
    "cineei_mask_ei_quick", "cineei_mask_exp_low", "cineei_mask_exp_high",
    "cineei_get_stopev_quick", "cineei_get_stopev_low", "cineei_get_stopev_high",
    "cineei_raw_base_iso", "cineei_raw_quick_thresh", "cineei_raw_ei_quick",
    "cineei_raw_exp_low", "cineei_raw_exp_high", "cineei_raw_ei_active", "cineei_raw_highbase",
    "cineei_raw_stopev_quick", "cineei_raw_stopev_low", "cineei_raw_stopev_high",
    "cineei_set_raw_base_iso", "cineei_set_raw_quick_thresh", "cineei_set_raw_ei_quick",
    "cineei_set_raw_exp_low", "cineei_set_raw_exp_high",
}
cave1_code = None
cave2_code = None

for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    nidx, sh_type = struct.unpack_from("<II", elf_bytes, sh)
    sname = elf_bytes[shstr_off + nidx : elf_bytes.index(b"\x00", shstr_off + nidx)].decode("ascii", "ignore")
    sh_addr, sh_off, sh_sz, sh_link = struct.unpack_from("<QQQI", elf_bytes, sh + 16)
    if sname in (".data", ".bss", ".rodata"):
        assert sh_sz == 0, f"FATAL: non-empty {sname} ({sh_sz} B) in RX cave!"
    if sname == ".text.cave1":
        assert sh_addr == 0x1656900
        cave1_code = elf_bytes[sh_off : sh_off + sh_sz]
    elif sname == ".text.cave2":
        assert sh_addr == 0x1657700
        cave2_code = elf_bytes[sh_off : sh_off + sh_sz]
    if sh_type == 2:  # SHT_SYMTAB
        str_off = struct.unpack_from("<Q", elf_bytes, e_shoff + sh_link * e_shent + 24)[0]
        for off in range(sh_off, sh_off + sh_sz, 24):
            st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", elf_bytes, off)
            end = elf_bytes.index(b"\x00", str_off + st_name)
            nm = elf_bytes[str_off + st_name : end].decode("ascii", "ignore")
            if nm in want_syms:
                syms[nm] = st_val

assert cave1_code is not None and cave2_code is not None
assert set(syms.keys()) == want_syms, f"Missing syms: {want_syms - set(syms.keys())}"
print(f"\nResolved all {len(syms)} cineei v4 C symbols:")
for k, v in sorted(syms.items(), key=lambda kv: kv[1]):
    print(f"  0x{v:07x}: {k}")

print(f"\nCompiled C stubs sizes: Cave1={len(cave1_code)} B (0x1656900..0x{0x1656900+len(cave1_code):x}), "
      f"Cave2={len(cave2_code)} B (0x1657700..0x{0x1657700+len(cave2_code):x})")

for label, base, blob in [("Cave1", 0x1656900, cave1_code), ("Cave2", 0x1657700, cave2_code)]:
    for ins in md.disasm(blob, base):
        assert ins.mnemonic != "adrp", f"FATAL: ADRP found in {label} at 0x{ins.address:x}: {ins.mnemonic} {ins.op_str}"
print("ADRP audit over compiled C stubs: 0 ADRP instructions!")

# ==============================================================================
# 3. Assemble the 2 v4 ARM64 wire-ISO trampolines & place cleanly in Cave1 / Cave2
# ==============================================================================
CAVE1_BASE, CAVE1_LIMIT = 0x1656900, 0x1656b00  # 512 B (owned by cineei)
CAVE2_BASE, CAVE2_LIMIT = 0x1657700, 0x1657ae0  # 992 B (free post-sleeper_pack RX cave, < 0x1657ae0 cinema_pro_pack)
CAVE3_BASE, CAVE3_LIMIT = 0x1657b60, 0x1657dd0  # 624 B (free post-frontier_cinema RX cave, < 0x1657de0 .rela.plt)

def build_tramp1(va):
    """PID 0x4029 wire-ISO + MovieMode + stale-BaseSens-clear + BaseSens==0 fallback (26 insns = 104 B)."""
    # Offsets (in instructions from va):
    #  0: ldr w1, [x29, #0x58]    ; MovieMode (0x2879804)
    #  1: cbz w1, clear_bs(24)    ; Still mode -> clear w21 & pass orig w0
    #  2: ldr w1, [x29, #0x50]    ; LogShooting
    #  3: sub w2, w1, #2
    #  4: cmp w2, #1
    #  5: b.hi clear_bs(24)       ; Off(0)/Flex(1) -> clear w21 & pass orig w0
    #  6: sub w2, w21, #1         ; BaseSens - 1
    #  7: cmp w2, #1
    #  8: b.ls lock_iso(19)       ; w21 in {1,2} -> fast path (0 stack!)
    #  9: str x30, [sp, #-0x10]!  ; fallback: save x30 (16B aligned)
    # 10: cmp w1, #3
    # 11: b.eq fb_man(16)
    # 12: bl #0x2868fbc           ; Quick: &EIQuick_val (clamped [1..19])
    # 13: ldr w2, [x0]
    # 14: cmp w2, #13
    # 15: b fb_cset_hs -> wait, emit cset w2, hs; b fb_done(19 -> 20)
    # Let's keep exact 26 insns:
    # 15: cset w2, hs
    # 16: b fb_done(21)
    # 17: fb_man: bl #0x2868f6c   ; Manual: &BaseISO_val (clamped {0,1})
    # 18: ldr w2, [x0]
    # 19: cmp w2, #1
    # 20: cset w2, eq
    # 21: fb_done: add w21, w2, #1
    # 22: ldr x30, [sp], #0x10
    # 23: lock_iso: cmp w21, #2
    # 24: mov w0, #0x0e
    # 25: mov w1, #0x14
    # 26: csel w0, w1, w0, eq
    # 27: b #0x351d7fc
    # 28: clear_bs: mov w21, #0
    # 29: b #0x351d7fc
    L_fb_man   = va + 17 * 4
    L_fb_done  = va + 21 * 4
    L_lock_iso = va + 23 * 4
    L_clear_bs = va + 28 * 4
    insns = [
        struct.pack("<I", 0xb9405ba1),                #  0: ldr  w1, [x29, #0x58]
        enc_cbz_w(va + 1*4, L_clear_bs, 1),           #  1: cbz  w1, clear_bs
        struct.pack("<I", 0xb94053a1),                #  2: ldr  w1, [x29, #0x50]
        struct.pack("<I", 0x51000822),                #  3: sub  w2, w1, #2
        struct.pack("<I", 0x7100045f),                #  4: cmp  w2, #1
        enc_b_cond(va + 5*4, L_clear_bs, 8),          #  5: b.hi clear_bs
        struct.pack("<I", 0x510006a2),                #  6: sub  w2, w21, #1
        struct.pack("<I", 0x7100045f),                #  7: cmp  w2, #1
        enc_b_cond(va + 8*4, L_lock_iso, 9),          #  8: b.ls lock_iso
        struct.pack("<I", 0xf81f0ffe),                #  9: str  x30, [sp, #-0x10]!
        struct.pack("<I", 0x71000c3f),                # 10: cmp  w1, #3
        enc_b_cond(va + 11*4, L_fb_man, 0),           # 11: b.eq fb_man
        enc_bl(va + 12*4, 0x2868fbc),                 # 12: bl   #0x2868fbc (EIQuick_val)
        struct.pack("<I", 0xb9400002),                # 13: ldr  w2, [x0]
        struct.pack("<I", 0x7100345f),                # 14: cmp  w2, #0xd
        struct.pack("<I", 0x1a9f37e2),                # 15: cset w2, hs
        enc_b(va + 16*4, L_fb_done),                  # 16: b    fb_done
        enc_bl(va + 17*4, 0x2868f6c),                 # 17: bl   #0x2868f6c (BaseISO_val)
        struct.pack("<I", 0xb9400002),                # 18: ldr  w2, [x0]
        struct.pack("<I", 0x7100045f),                # 19: cmp  w2, #1
        struct.pack("<I", 0x1a9f17e2),                # 20: cset w2, eq
        struct.pack("<I", 0x11000455),                # 21: add  w21, w2, #1
        struct.pack("<I", 0xf84107fe),                # 22: ldr  x30, [sp], #0x10
        struct.pack("<I", 0x71000abf),                # 23: cmp  w21, #2
        struct.pack("<I", 0x528001c0),                # 24: mov  w0, #0xe
        struct.pack("<I", 0x52800281),                # 25: mov  w1, #0x14
        struct.pack("<I", 0x1a800020),                # 26: csel w0, w1, w0, eq
        enc_b(va + 27*4, 0x351d7fc),                  # 27: b    #0x351d7fc
        struct.pack("<I", 0x52800015),                # 28: mov  w21, #0
        enc_b(va + 29*4, 0x351d7fc),                  # 29: b    #0x351d7fc
    ]
    blob = b"".join(insns)
    assert len(blob) == 30 * 4
    expected = [
        "ldr w1, [x29, #0x58]", f"cbz w1, #0x{L_clear_bs:x}",
        "ldr w1, [x29, #0x50]", "sub w2, w1, #2", "cmp w2, #1", f"b.hi #0x{L_clear_bs:x}",
        "sub w2, w21, #1", "cmp w2, #1", f"b.ls #0x{L_lock_iso:x}",
        "str x30, [sp, #-0x10]!", "cmp w1, #3", f"b.eq #0x{L_fb_man:x}",
        "bl #0x2868fbc", "ldr w2, [x0]", "cmp w2, #0xd", "cset w2, hs", f"b #0x{L_fb_done:x}",
        "bl #0x2868f6c", "ldr w2, [x0]", "cmp w2, #1", "cset w2, eq",
        "add w21, w2, #1", "ldr x30, [sp], #0x10",
        "cmp w21, #2", "mov w0, #0xe", "mov w1, #0x14", "csel w0, w1, w0, eq", "b #0x351d7fc",
        "mov w21, #0", "b #0x351d7fc",
    ]
    got = [f"{i.mnemonic} {i.op_str}".strip() for i in md.disasm(blob, va)]
    assert got == expected, f"Tramp1 disasm mismatch!\nGOT: {got}\nEXP: {expected}"
    return blob


def build_tramp2(va):
    """Single chokepoint inside 0x34efc10 @ 0x34efc24 covering ALL 6 callers of IPC 0x200d/0x15f (32 insns = 128 B)."""
    L_fb_man  = va + 20 * 4
    L_fb_add  = va + 24 * 4
    L_have_bs = va + 25 * 4
    L_pass    = va + 30 * 4
    L_done    = va + 31 * 4
    insns = [
        struct.pack("<I", 0xa9bf7bf4),                #  0: stp  x20, x30, [sp, #-0x10]!
        struct.pack("<I", 0x2a0003f4),                #  1: mov  w20, w0          ; orig_iso
        enc_bl(va + 2*4, 0x2879804),                  #  2: bl   #0x2879804       ; MovieMode_val
        struct.pack("<I", 0xb9400001),                #  3: ldr  w1, [x0]
        enc_cbz_w(va + 4*4, L_pass, 1),               #  4: cbz  w1, pass
        enc_bl(va + 5*4, 0x286725c),                  #  5: bl   #0x286725c       ; LogShooting_val
        struct.pack("<I", 0xb9400002),                #  6: ldr  w2, [x0]
        struct.pack("<I", 0x51000843),                #  7: sub  w3, w2, #2
        struct.pack("<I", 0x7100047f),                #  8: cmp  w3, #1
        enc_b_cond(va + 9*4, L_pass, 8),              #  9: b.hi pass
        struct.pack("<I", 0x2a0203f4),                # 10: mov  w20, w2          ; save LogShooting (2 or 3)
        enc_bl(va + 11*4, 0x288e3c8),                 # 11: bl   #0x288e3c8       ; BaseSens_1e04
        struct.pack("<I", 0xb9400002),                # 12: ldr  w2, [x0]
        struct.pack("<I", 0x51000443),                # 13: sub  w3, w2, #1
        struct.pack("<I", 0x7100047f),                # 14: cmp  w3, #1
        enc_b_cond(va + 15*4, L_have_bs, 9),          # 15: b.ls have_bs
        struct.pack("<I", 0x71000e9f),                # 16: cmp  w20, #3
        enc_b_cond(va + 17*4, L_fb_man, 0),           # 17: b.eq fb_man
        enc_bl(va + 18*4, 0x2868fbc),                 # 18: bl   #0x2868fbc       ; EIQuick_val
        struct.pack("<I", 0xb9400002),                # 19: ldr  w2, [x0]
        # Wait: need cmp w2, #13; cset w2, hs; b fb_add before fb_man! Fix offsets:
    ]
    # Recompute exact indices cleanly (35 insns = 140 B)
    L_fb_man  = va + 23 * 4
    L_fb_add  = va + 27 * 4
    L_have_bs = va + 28 * 4
    L_pass    = va + 33 * 4
    L_done    = va + 34 * 4
    insns = [
        struct.pack("<I", 0xa9bf7bf4),                #  0: stp  x20, x30, [sp, #-0x10]!
        struct.pack("<I", 0x2a0003f4),                #  1: mov  w20, w0
        enc_bl(va + 2*4, 0x2879804),                  #  2: bl   #0x2879804
        struct.pack("<I", 0xb9400001),                #  3: ldr  w1, [x0]
        enc_cbz_w(va + 4*4, L_pass, 1),               #  4: cbz  w1, pass
        enc_bl(va + 5*4, 0x286725c),                  #  5: bl   #0x286725c
        struct.pack("<I", 0xb9400002),                #  6: ldr  w2, [x0]
        struct.pack("<I", 0x51000843),                #  7: sub  w3, w2, #2
        struct.pack("<I", 0x7100047f),                #  8: cmp  w3, #1
        enc_b_cond(va + 9*4, L_pass, 8),              #  9: b.hi pass
        struct.pack("<I", 0x2a0203f4),                # 10: mov  w20, w2
        enc_bl(va + 11*4, 0x288e3c8),                 # 11: bl   #0x288e3c8
        struct.pack("<I", 0xb9400002),                # 12: ldr  w2, [x0]
        struct.pack("<I", 0x51000443),                # 13: sub  w3, w2, #1
        struct.pack("<I", 0x7100047f),                # 14: cmp  w3, #1
        enc_b_cond(va + 15*4, L_have_bs, 9),          # 15: b.ls have_bs
        struct.pack("<I", 0x71000e9f),                # 16: cmp  w20, #3
        enc_b_cond(va + 17*4, L_fb_man, 0),           # 17: b.eq fb_man
        enc_bl(va + 18*4, 0x2868fbc),                 # 18: bl   #0x2868fbc
        struct.pack("<I", 0xb9400002),                # 19: ldr  w2, [x0]
        struct.pack("<I", 0x7100345f),                # 20: cmp  w2, #0xd
        struct.pack("<I", 0x1a9f37e2),                # 21: cset w2, hs
        enc_b(va + 22*4, L_fb_add),                   # 22: b    fb_add
        enc_bl(va + 23*4, 0x2868f6c),                 # 23: fb_man: bl #0x2868f6c
        struct.pack("<I", 0xb9400002),                # 24: ldr  w2, [x0]
        struct.pack("<I", 0x7100045f),                # 25: cmp  w2, #1
        struct.pack("<I", 0x1a9f17e2),                # 26: cset w2, eq
        struct.pack("<I", 0x11000442),                # 27: fb_add: add w2, w2, #1
        struct.pack("<I", 0x7100085f),                # 28: have_bs: cmp w2, #2
        struct.pack("<I", 0x528001c0),                # 29: mov  w0, #0xe
        struct.pack("<I", 0x52800281),                # 30: mov  w1, #0x14
        struct.pack("<I", 0x1a800020),                # 31: csel w0, w1, w0, eq
        enc_b(va + 32*4, L_done),                     # 32: b    done
        struct.pack("<I", 0x2a1403e0),                # 33: pass: mov w0, w20
        struct.pack("<I", 0x528401a1),                # 34: done: mov w1, #0x200d
        struct.pack("<I", 0xa8c17bf4),                # 35: ldp  x20, x30, [sp], #0x10
        struct.pack("<I", 0xd65f03c0),                # 36: ret
    ]
    blob = b"".join(insns)
    assert len(blob) == 37 * 4
    expected = [
        "stp x20, x30, [sp, #-0x10]!", "mov w20, w0",
        "bl #0x2879804", "ldr w1, [x0]", f"cbz w1, #0x{L_pass:x}",
        "bl #0x286725c", "ldr w2, [x0]", "sub w3, w2, #2", "cmp w3, #1", f"b.hi #0x{L_pass:x}",
        "mov w20, w2", "bl #0x288e3c8", "ldr w2, [x0]", "sub w3, w2, #1", "cmp w3, #1", f"b.ls #0x{L_have_bs:x}",
        "cmp w20, #3", f"b.eq #0x{L_fb_man:x}",
        "bl #0x2868fbc", "ldr w2, [x0]", "cmp w2, #0xd", "cset w2, hs", f"b #0x{L_fb_add:x}",
        "bl #0x2868f6c", "ldr w2, [x0]", "cmp w2, #1", "cset w2, eq",
        "add w2, w2, #1", "cmp w2, #2", "mov w0, #0xe", "mov w1, #0x14", "csel w0, w1, w0, eq", f"b #0x{L_done:x}",
        "mov w0, w20", "mov w1, #0x200d", "ldp x20, x30, [sp], #0x10", "ret",
    ]
    got = [f"{i.mnemonic} {i.op_str}".strip() for i in md.disasm(blob, va)]
    assert got == expected, f"Tramp2 disasm mismatch!\nGOT: {got}\nEXP: {expected}"
    return blob


def build_tramp3(va):
    """Cine EI Focus Peaking grain-suppression trampoline @ vdf_set_peaking 0x34e8118 (41 insns = 164 B, 0 ADRP).
    PROVEN polarity (appFw 0x59f9e90 + string_english*.uxc + 0x34e7f14):
      wire_level [x29, #0x5a]: 0=Low (least grain), 1=Mid, 2=High (most grain).
      mag_key    [x29, #0x5b]: 0x00/0x0a=1x (hw 0..2), 0x28=4x (hw 6..8), 0x50=8x (hw 9..11).
    In Movie Cine EI / Quick when PeakingDisplay != 0 && orig_wire_level > 0:
      - NEVER boosts mag_key (keeps 1x strictly in 0x00/0x0a -> hw_val 0..1).
      - Steps wire_level DOWN (2->1, 1->0) and clamps straight to 0 (Low) at High Base 3200 or pushed EI > Base!
      - Still mode, Log Off, Flex ISO, Peaking Off, and Low (0) are 100% pass-through!"""
    L_man     = va + 22 * 4
    L_man_low = va + 28 * 4
    L_man_ld  = va + 30 * 4
    L_apply   = va + 31 * 4
    L_pop     = va + 38 * 4
    L_ret     = va + 39 * 4
    insns = [
        struct.pack("<I", 0x394167a1),                #  0: ldrb w1, [x29, #0x59] (PeakingDisplay)
        enc_cbz_w(va + 1*4, L_ret, 1),                #  1: cbz  w1, L_ret
        struct.pack("<I", 0x39416ba0),                #  2: ldrb w0, [x29, #0x5a] (orig wire_level: 0=Low, 1=Mid, 2=High)
        enc_cbz_w(va + 3*4, L_ret, 0),                #  3: cbz  w0, L_ret (already Low -> 0-cost fast exit!)
        struct.pack("<I", 0xa9bf7bf4),                #  4: stp  x20, x30, [sp, #-0x10]!
        enc_bl(va + 5*4, 0x2879804),                  #  5: bl   #0x2879804 (MovieMode_val)
        struct.pack("<I", 0xb9400001),                #  6: ldr  w1, [x0]
        enc_cbz_w(va + 7*4, L_pop, 1),                #  7: cbz  w1, L_pop
        enc_bl(va + 8*4, 0x286725c),                  #  8: bl   #0x286725c (LogShooting_val)
        struct.pack("<I", 0xb9400014),                #  9: ldr  w20, [x0]
        struct.pack("<I", 0x51000a81),                # 10: sub  w1, w20, #2
        struct.pack("<I", 0x7100043f),                # 11: cmp  w1, #1
        enc_b_cond(va + 12*4, L_pop, 8),              # 12: b.hi L_pop
        struct.pack("<I", 0x71000e9f),                # 13: cmp  w20, #3
        enc_b_cond(va + 14*4, L_man, 0),              # 14: b.eq L_man
        enc_bl(va + 15*4, 0x2868fbc),                 # 15: bl   #0x2868fbc (EIQuick_val, clamped 1..19)
        struct.pack("<I", 0xb9400002),                # 16: ldr  w2, [x0]
        struct.pack("<I", 0x528000e1),                # 17: mov  w1, #7
        struct.pack("<I", 0x528001a3),                # 18: mov  w3, #0xd
        struct.pack("<I", 0x7100345f),                # 19: cmp  w2, #0xd
        struct.pack("<I", 0x1a812061),                # 20: csel w1, w3, w1, hs
        enc_b(va + 21*4, L_apply),                    # 21: b    L_apply
        enc_bl(va + 22*4, 0x2868f6c),                 # 22: L_man: bl #0x2868f6c (BaseISO_val, clamped 0..1)
        struct.pack("<I", 0xb9400001),                # 23: ldr  w1, [x0]
        enc_cbz_w(va + 24*4, L_man_low, 1),           # 24: cbz  w1, L_man_low
        enc_bl(va + 25*4, 0x286900c),                 # 25: bl   #0x286900c (ExpHigh_val, clamped 7..19)
        struct.pack("<I", 0x528001a1),                # 26: mov  w1, #0xd
        enc_b(va + 27*4, L_man_ld),                   # 27: b    L_man_ld
        enc_bl(va + 28*4, 0x2868fe4),                 # 28: L_man_low: bl #0x2868fe4 (ExpLow_val, clamped 1..13)
        struct.pack("<I", 0x528000e1),                # 29: mov  w1, #7
        struct.pack("<I", 0xb9400002),                # 30: L_man_ld: ldr w2, [x0]
        struct.pack("<I", 0x39416ba0),                # 31: L_apply: ldrb w0, [x29, #0x5a] (orig_lvl in {1, 2})
        struct.pack("<I", 0x51000400),                # 32: sub  w0, w0, #1 (step DOWN: 2->1, 1->0)
        struct.pack("<I", 0x7100343f),                # 33: cmp  w1, #0xd (High Base 3200?)
        struct.pack("<I", 0x1a8023e0),                # 34: csel w0, wzr, w0, hs -> force 0 (Low)
        struct.pack("<I", 0x6b01005f),                # 35: cmp  w2, w1 (ei_idx > base_idx?)
        struct.pack("<I", 0x1a8083e0),                # 36: csel w0, wzr, w0, hi -> force 0 (Low)
        struct.pack("<I", 0x39016ba0),                # 37: strb w0, [x29, #0x5a] (mag_key untouched!)
        struct.pack("<I", 0xa8c17bf4),                # 38: L_pop: ldp x20, x30, [sp], #0x10
        struct.pack("<I", 0xb9401661),                # 39: L_ret: ldr w1, [x19, #0x14]
        struct.pack("<I", 0xd65f03c0),                # 40: ret
    ]
    blob = b"".join(insns)
    assert len(blob) == 41 * 4
    expected = [
        "ldrb w1, [x29, #0x59]", f"cbz w1, #0x{L_ret:x}",
        "ldrb w0, [x29, #0x5a]", f"cbz w0, #0x{L_ret:x}",
        "stp x20, x30, [sp, #-0x10]!",
        "bl #0x2879804", "ldr w1, [x0]", f"cbz w1, #0x{L_pop:x}",
        "bl #0x286725c", "ldr w20, [x0]", "sub w1, w20, #2", "cmp w1, #1", f"b.hi #0x{L_pop:x}",
        "cmp w20, #3", f"b.eq #0x{L_man:x}",
        "bl #0x2868fbc", "ldr w2, [x0]", "mov w1, #7", "mov w3, #0xd", "cmp w2, #0xd", "csel w1, w3, w1, hs", f"b #0x{L_apply:x}",
        "bl #0x2868f6c", "ldr w1, [x0]", f"cbz w1, #0x{L_man_low:x}",
        "bl #0x286900c", "mov w1, #0xd", f"b #0x{L_man_ld:x}",
        "bl #0x2868fe4", "mov w1, #7",
        "ldr w2, [x0]",
        "ldrb w0, [x29, #0x5a]", "sub w0, w0, #1",
        "cmp w1, #0xd", "csel w0, wzr, w0, hs",
        "cmp w2, w1", "csel w0, wzr, w0, hi",
        "strb w0, [x29, #0x5a]",
        "ldp x20, x30, [sp], #0x10",
        "ldr w1, [x19, #0x14]", "ret",
    ]
    got = [f"{i.mnemonic} {i.op_str}".strip() for i in md.disasm(blob, va)]
    assert got == expected, f"Tramp3 disasm mismatch!\nGOT: {got}\nEXP: {expected}"
    return blob


# Place tramp1 (120 B) + tramp2 (148 B) = 268 B cleanly in Cave 2 right after cave2_code (or split across Cave 1 & Cave 2 if needed!)
cave1_free = CAVE1_LIMIT - (CAVE1_BASE + ((len(cave1_code) + 3) & ~3))
cave2_free = CAVE2_LIMIT - (CAVE2_BASE + ((len(cave2_code) + 3) & ~3))
print(f"Free space before trampolines: Cave1={cave1_free} B, Cave2={cave2_free} B (need 120 + 148 = 268 B)")

c1_pad = cave1_code + b"\x00" * ((-len(cave1_code)) & 3)
c2_pad = cave2_code + b"\x00" * ((-len(cave2_code)) & 3)

if len(c2_pad) + 268 <= (CAVE2_LIMIT - CAVE2_BASE):
    tramp1_va = CAVE2_BASE + len(c2_pad)
    tramp1 = build_tramp1(tramp1_va)
    tramp2_va = tramp1_va + len(tramp1)
    tramp2 = build_tramp2(tramp2_va)
    cave1_final = c1_pad + b"\x00" * ((-len(c1_pad)) & 15)
    cave2_final = c2_pad + tramp1 + tramp2
    cave2_final = cave2_final + b"\x00" * ((-len(cave2_final)) & 15)
else:
    # Place tramp1 (120 B) in Cave 1 and tramp2 (148 B) in Cave 2!
    tramp1_va = CAVE1_BASE + len(c1_pad)
    tramp1 = build_tramp1(tramp1_va)
    tramp2_va = CAVE2_BASE + len(c2_pad)
    tramp2 = build_tramp2(tramp2_va)
    cave1_final = c1_pad + tramp1
    cave1_final = cave1_final + b"\x00" * ((-len(cave1_final)) & 15)
    cave2_final = c2_pad + tramp2
    cave2_final = cave2_final + b"\x00" * ((-len(cave2_final)) & 15)

assert CAVE1_BASE + len(cave1_final) <= CAVE1_LIMIT, f"Cave 1 overflow: {len(cave1_final)} > 512"
assert CAVE2_BASE + len(cave2_final) <= CAVE2_LIMIT, f"Cave 2 overflow: {len(cave2_final)} > {CAVE2_LIMIT - CAVE2_BASE}"
tramp3_va = CAVE3_BASE
tramp3 = build_tramp3(tramp3_va)
cave3_final = tramp3 + b"\x00" * ((-len(tramp3)) & 15)
assert CAVE3_BASE + len(cave3_final) <= CAVE3_LIMIT, f"Cave 3 overflow: {len(cave3_final)}"
print(f"FINAL RX CAVES: Cave1 0x{CAVE1_BASE:x}..0x{CAVE1_BASE+len(cave1_final):x} ({len(cave1_final)}/512 B), "
      f"Cave2 0x{CAVE2_BASE:x}..0x{CAVE2_BASE+len(cave2_final):x} ({len(cave2_final)}/{CAVE2_LIMIT-CAVE2_BASE} B), "
      f"Cave3 0x{CAVE3_BASE:x}..0x{CAVE3_BASE+len(cave3_final):x} ({len(cave3_final)}/{CAVE3_LIMIT-CAVE3_BASE} B)")
print(f"Tramp1 (PID 0x4029 @ 0x352a678) -> 0x{tramp1_va:x} (120 B)")
print(f"Tramp2 (IPC 0x200d/0x15f @ 0x34efc24) -> 0x{tramp2_va:x} (148 B)")
for label, base, blob in [("Cave1", CAVE1_BASE, cave1_final), ("Cave2", CAVE2_BASE, cave2_final), ("Cave3", CAVE3_BASE, cave3_final)]:
    for ins in md.disasm(blob, base):
        assert ins.mnemonic != "adrp", f"FATAL: ADRP in {label} @ 0x{ins.address:x}: {ins.mnemonic} {ins.op_str}"
print("ADRP audit over ALL 3 final RX caves (C stubs + tramp1 + tramp2 + tramp3): 0 ADRP instructions!")

# ==============================================================================
# 3b. Exhaustive ARM64 decoded-instruction simulator over emitted tramp1 & tramp2!
# ==============================================================================
def sim_arm64(blob, base_va, regs, mem, getters, stop_targets):
    """Execute actual Capstone-decoded instructions from emitted trampoline bytes."""
    imap = {ins.address: (ins.mnemonic, ins.op_str) for ins in md.disasm(blob, base_va)}
    pc = base_va
    flags = {"Z": 0, "C": 0}
    steps = 0
    while pc not in stop_targets:
        steps += 1
        assert steps < 200, f"Infinite loop at 0x{pc:x}"
        mn, op = imap[pc]
        nxt = pc + 4
        def rget(name):
            if name == "sp": return regs["sp"]
            if name in ("wzr", "xzr"): return 0
            n = int(name[1:])
            v = regs[n]
            return (v & 0xffffffff) if name[0] == "w" else (v & 0xffffffffffffffff)
        def rset(name, val):
            if name == "sp": regs["sp"] = val & 0xffffffffffffffff
            else:
                n = int(name[1:])
                regs[n] = (val & 0xffffffff) if name[0] == "w" else (val & 0xffffffffffffffff)
        if mn == "ldr":
            m_post = re.match(r"([wx]\d+), \[sp\], #(0x[0-9a-f]+|\d+)$", op)
            m_off  = re.match(r"([wx]\d+), \[([wx]\d+)(?:, #(0x[0-9a-f]+|\d+))?\]$", op)
            if m_post:
                rt, imm = m_post.group(1), int(m_post.group(2), 0)
                rset(rt, mem[regs["sp"]])
                regs["sp"] += imm
            elif m_off:
                rt, rn, imm = m_off.group(1), m_off.group(2), int(m_off.group(3) or "0", 0)
                rset(rt, mem[rget(rn) + imm])
            else:
                raise AssertionError(f"Unhandled ldr: {op}")
        elif mn == "ldrb":
            m_off = re.match(r"w(\d+), \[([wx]\d+)(?:, #(0x[0-9a-f]+|\d+))?\]$", op)
            assert m_off, f"Unhandled ldrb: {op}"
            rt, rn, imm = f"w{m_off.group(1)}", m_off.group(2), int(m_off.group(3) or "0", 0)
            rset(rt, mem[rget(rn) + imm] & 0xff)
        elif mn == "strb":
            m_off = re.match(r"w(\d+), \[([wx]\d+)(?:, #(0x[0-9a-f]+|\d+))?\]$", op)
            assert m_off, f"Unhandled strb: {op}"
            rt, rn, imm = f"w{m_off.group(1)}", m_off.group(2), int(m_off.group(3) or "0", 0)
            mem[rget(rn) + imm] = rget(rt) & 0xff
        elif mn == "str":
            m_pre = re.match(r"([wx]\d+), \[sp, #-(0x[0-9a-f]+|\d+)\]!$", op)
            assert m_pre, f"Unhandled str: {op}"
            rt, imm = m_pre.group(1), int(m_pre.group(2), 0)
            regs["sp"] -= imm
            mem[regs["sp"]] = rget(rt)
        elif mn == "stp":
            m_pre = re.match(r"x(\d+), x(\d+), \[sp, #-(0x[0-9a-f]+|\d+)\]!$", op)
            assert m_pre, f"Unhandled stp: {op}"
            r1, r2, imm = int(m_pre.group(1)), int(m_pre.group(2)), int(m_pre.group(3), 0)
            regs["sp"] -= imm
            mem[regs["sp"]] = regs[r1]
            mem[regs["sp"] + 8] = regs[r2]
        elif mn == "ldp":
            m_post = re.match(r"x(\d+), x(\d+), \[sp\], #(0x[0-9a-f]+|\d+)$", op)
            assert m_post, f"Unhandled ldp: {op}"
            r1, r2, imm = int(m_post.group(1)), int(m_post.group(2)), int(m_post.group(3), 0)
            regs[r1] = mem[regs["sp"]]
            regs[r2] = mem[regs["sp"] + 8]
            regs["sp"] += imm
        elif mn == "mov":
            a, b = [x.strip() for x in op.split(",")]
            rset(a, int(b[1:], 0) if b.startswith("#") else rget(b))
        elif mn == "sub":
            a, b, c = [x.strip() for x in op.split(",")]
            rset(a, (rget(b) - int(c[1:], 0)) & 0xffffffff)
        elif mn == "add":
            a, b, c = [x.strip() for x in op.split(",")]
            rset(a, (rget(b) + int(c[1:], 0)) & 0xffffffff)
        elif mn == "cmp":
            a, b = [x.strip() for x in op.split(",")]
            va = rget(a) & 0xffffffff
            vb = (int(b[1:], 0) if b.startswith("#") else rget(b)) & 0xffffffff
            diff = (va - vb) & 0xffffffff
            flags["Z"] = 1 if diff == 0 else 0
            flags["C"] = 1 if va >= vb else 0
        elif mn == "cset":
            a, cond = [x.strip() for x in op.split(",")]
            ok = (flags["Z"] == 1) if cond == "eq" else (flags["C"] == 1 if cond == "hs" else None)
            assert ok is not None
            rset(a, 1 if ok else 0)
        elif mn == "csel":
            d, n, m_, cond = [x.strip() for x in op.split(",")]
            if cond == "eq":
                take = (flags["Z"] == 1)
            elif cond == "hs":
                take = (flags["C"] == 1)
            elif cond == "hi":
                take = (flags["C"] == 1 and flags["Z"] == 0)
            else:
                raise AssertionError(f"Unhandled csel cond: {cond}")
            rset(d, rget(n) if take else rget(m_))
        elif mn == "cbz":
            r, tgt = [x.strip() for x in op.split(",")]
            if rget(r) == 0: nxt = int(tgt[1:], 0)
        elif mn == "b":
            nxt = int(op[1:], 0)
        elif mn == "b.eq":
            if flags["Z"] == 1: nxt = int(op[1:], 0)
        elif mn == "b.hs":
            if flags["C"] == 1: nxt = int(op[1:], 0)
        elif mn == "b.hi":
            if flags["C"] == 1 and flags["Z"] == 0: nxt = int(op[1:], 0)
        elif mn == "b.ls":
            if not (flags["C"] == 1 and flags["Z"] == 0): nxt = int(op[1:], 0)
        elif mn == "bl":
            tgt = int(op[1:], 0)
            regs[30] = pc + 4
            regs[0] = getters[tgt]
        elif mn == "ret":
            nxt = regs[30]
        else:
            raise AssertionError(f"Unhandled insn @ 0x{pc:x}: {mn} {op}")
        pc = nxt
    return pc, regs

sim_cases = 0
for mv in (0, 1):
    for log_s in (0, 1, 2, 3):
        for bs in (0, 1, 2):
            for bi in (0, 1):
                for eq in (1, 7, 12, 13, 19):
                    for orig in (0, 5, 14, 20, 26):
                        want_active = (mv != 0 and log_s in (2, 3))
                        want_bs = (bs if bs in (1, 2) else ((2 if bi == 1 else 1) if log_s == 3 else (2 if eq >= 13 else 1))) if want_active else 0
                        want_iso = (0x14 if want_bs == 2 else 0x0e) if want_active else orig
                        # Simulate Tramp1 (PID 0x4029 @ 0x352a678)
                        mem1 = {0x900050: log_s, 0x900058: mv, 0x700100: bi, 0x700200: eq}
                        r1 = {i: 0xdead0000 + i for i in range(31)}
                        r1.update({0: orig, 21: bs, 29: 0x900000, 30: 0x352a67c, "sp": 0x800000})
                        end1, out1 = sim_arm64(tramp1, tramp1_va, r1, mem1, {0x2868f6c: 0x700100, 0x2868fbc: 0x700200}, {0x351d7fc})
                        assert end1 == 0x351d7fc and out1["sp"] == 0x800000 and out1[30] == 0x352a67c
                        assert out1[0] == want_iso and out1[21] == want_bs, f"Tramp1 fail: mv={mv} log={log_s} bs={bs} bi={bi} eq={eq} orig={orig} -> ({out1[0]},{out1[21]}) want ({want_iso},{want_bs})"
                        # Simulate Tramp2 (IPC 0x200d/0x15f @ 0x34efc24)
                        mem2 = {0x700010: mv, 0x700020: log_s, 0x700030: bs, 0x700100: bi, 0x700200: eq}
                        r2 = {i: 0xbeef0000 + i for i in range(31)}
                        r2.update({0: orig, 19: 0x55550000, 20: 0x66660000, 29: 0x900000, 30: 0x34efc28, "sp": 0x800000})
                        end2, out2 = sim_arm64(tramp2, tramp2_va, r2, mem2,
                            {0x2879804: 0x700010, 0x286725c: 0x700020, 0x288e3c8: 0x700030, 0x2868f6c: 0x700100, 0x2868fbc: 0x700200},
                            {0x34efc28})
                        assert end2 == 0x34efc28 and out2["sp"] == 0x800000 and out2[19] == 0x55550000 and out2[20] == 0x66660000 and out2[30] == 0x34efc28
                        assert out2[0] == want_iso and out2[1] == 0x200d, f"Tramp2 fail: mv={mv} log={log_s} bs={bs} bi={bi} eq={eq} orig={orig} -> (w0={out2[0]},w1={hex(out2[1])})"
                        sim_cases += 1
print(f"ARM64 decoded-instruction trampoline simulator: {sim_cases}/{sim_cases} cases x 2 trampolines ({sim_cases*2} executions) 100% PASS!")

peak_sim_cases = 0
for disp in (0, 1):
    for orig_lvl in (0, 1, 2):
        for orig_mag in (0x00, 0x0a, 0x28):
            for mv in (0, 1):
                for log_s in (0, 1, 2, 3):
                    for bi in (0, 1):
                        for eq in (1, 7, 8, 10, 12, 13, 14, 16, 19):
                            el = min(eq, 13)
                            eh = max(eq, 7)
                            mem3 = {
                                0x900059: disp, 0x90005a: orig_lvl, 0x90005b: orig_mag,
                                0x600014: 2,  # PeakingColor = 2
                                0x700010: mv, 0x700020: log_s, 0x700100: bi,
                                0x700200: eq, 0x700300: el, 0x700400: eh,
                            }
                            r3 = {i: 0xcafe0000 + i for i in range(31)}
                            r3.update({19: 0x600000, 20: 0x77770000, 22: 0x88880000, 29: 0x900000, 30: 0x34e811c, "sp": 0x800000})
                            end3, out3 = sim_arm64(
                                tramp3, tramp3_va, r3, mem3,
                                {0x2879804: 0x700010, 0x286725c: 0x700020, 0x2868f6c: 0x700100,
                                 0x2868fbc: 0x700200, 0x2868fe4: 0x700300, 0x286900c: 0x700400},
                                {0x34e811c},
                            )
                            assert end3 == 0x34e811c and out3["sp"] == 0x800000
                            assert out3[1] == 2 and out3[19] == 0x600000 and out3[20] == 0x77770000 and out3[22] == 0x88880000
                            if disp == 0 or orig_lvl == 0 or mv == 0 or log_s not in (2, 3):
                                want_lvl, want_mag = orig_lvl, orig_mag
                            else:
                                b_idx = (13 if eq >= 13 else 7) if log_s == 2 else (13 if bi == 1 else 7)
                                e_idx = eq if log_s == 2 else (eh if bi == 1 else el)
                                want_mag = orig_mag
                                want_lvl = 0 if (b_idx >= 13 or e_idx > b_idx) else (orig_lvl - 1)
                            assert mem3[0x90005a] == want_lvl and mem3[0x90005b] == want_mag, (
                                f"Tramp3 fail disp={disp} mv={mv} ls={log_s} bi={bi} eq={eq} lvl={orig_lvl} mag=0x{orig_mag:x}: "
                                f"got ({mem3[0x90005a]}, 0x{mem3[0x90005b]:x}) want ({want_lvl}, 0x{want_mag:x})"
                            )
                            peak_sim_cases += 1
print(f"ARM64 decoded-instruction Tramp3 (vdf_set_peaking) simulator: {peak_sim_cases}/{peak_sim_cases} executions 100% PASS!")

lm_patches = []
for off in range(0, len(cave1_final), 16):
    va = CAVE1_BASE + off
    lm_patches.append((va, appfw[va : va + 16], cave1_final[off : off + 16]))
for off in range(0, len(cave2_final), 16):
    va = CAVE2_BASE + off
    lm_patches.append((va, appfw[va : va + 16], cave2_final[off : off + 16]))
for off in range(0, len(cave3_final), 16):
    va = CAVE3_BASE + off
    lm_patches.append((va, appfw[va : va + 16], cave3_final[off : off + 16]))

# ==============================================================================
# 4. Hooks, inline fixes, and REAL HAITA[0x0585] — strictly AFTER caves!
# ==============================================================================
RET = bytes.fromhex("c0035fd6")
inline_and_hooks = [
    # 15 pointer/inhibit getter tail-branch hooks (11 from v3 + EI_Active + 3 StopEV sync)
    (0x288e3b0, RET, enc_b(0x288e3b0, syms["cineei_set_highbase_3200"])),
    (0x2868fa4, RET, enc_b(0x2868fa4, syms["cineei_set_quick_thresh"])),
    (0x2867280, RET, enc_b(0x2867280, syms["cineei_clr_log_shooting"])),
    (0x2868f7c, RET, enc_b(0x2868f7c, syms["cineei_get_base_iso"])),
    (0x2868f90, RET, enc_b(0x2868f90, syms["cineei_clr_base_iso"])),
    (0x2868fcc, RET, enc_b(0x2868fcc, syms["cineei_get_ei_quick"])),
    (0x2868fe0, RET, enc_b(0x2868fe0, syms["cineei_mask_ei_quick"])),
    (0x2868ff4, RET, enc_b(0x2868ff4, syms["cineei_get_exp_low"])),
    (0x2869008, RET, enc_b(0x2869008, syms["cineei_mask_exp_low"])),
    (0x286901c, RET, enc_b(0x286901c, syms["cineei_get_exp_high"])),
    (0x2869030, RET, enc_b(0x2869030, syms["cineei_mask_exp_high"])),
    (0x288e388, RET, enc_b(0x288e388, syms["cineei_get_ei_active"])),
    (0x288e568, RET, enc_b(0x288e568, syms["cineei_get_stopev_quick"])),
    (0x288e590, RET, enc_b(0x288e590, syms["cineei_get_stopev_low"])),
    (0x288e5b8, RET, enc_b(0x288e5b8, syms["cineei_get_stopev_high"])),
    # 10 direct-ADRP property table 0x5584c38 +0x28 (.act, dispatched by 0x28bb0e4) raw getter hooks
    (0x277541c, bytes.fromhex("00f04eb9"), enc_b(0x277541c, syms["cineei_raw_base_iso"])),
    (0x2775458, bytes.fromhex("00104fb9"), enc_b(0x2775458, syms["cineei_raw_quick_thresh"])),
    (0x2775494, bytes.fromhex("00484fb9"), enc_b(0x2775494, syms["cineei_raw_ei_quick"])),
    (0x27754d0, bytes.fromhex("00804fb9"), enc_b(0x27754d0, syms["cineei_raw_exp_low"])),
    (0x277550c, bytes.fromhex("00b84fb9"), enc_b(0x277550c, syms["cineei_raw_exp_high"])),
    (0x282a8c4, bytes.fromhex("00584fb9"), enc_b(0x282a8c4, syms["cineei_raw_ei_active"])),
    (0x282ac6c, bytes.fromhex("00904fb9"), enc_b(0x282ac6c, syms["cineei_raw_highbase"])),
    (0x282ac00, bytes.fromhex("00c841b9"), enc_b(0x282ac00, syms["cineei_raw_stopev_quick"])),
    (0x282ac0c, bytes.fromhex("00f841b9"), enc_b(0x282ac0c, syms["cineei_raw_stopev_low"])),
    (0x282abdc, bytes.fromhex("002842b9"), enc_b(0x282abdc, syms["cineei_raw_stopev_high"])),
    # 10 direct-ADRP property table 0x5584c38 +0x20 (.set, dispatched by 0x28bb0c8 / HAITA & prop-sync!) raw getter hooks
    # Group A (reads *_st + 0x00 on page 0x7e6f000):
    (0x2775434, bytes.fromhex("00f84eb9"), enc_b(0x2775434, syms["cineei_set_raw_base_iso"])),
    (0x2775470, bytes.fromhex("00184fb9"), enc_b(0x2775470, syms["cineei_set_raw_quick_thresh"])),
    (0x27754ac, bytes.fromhex("00504fb9"), enc_b(0x27754ac, syms["cineei_set_raw_ei_quick"])),
    (0x27754e8, bytes.fromhex("00884fb9"), enc_b(0x27754e8, syms["cineei_set_raw_exp_low"])),
    (0x2775524, bytes.fromhex("00c04fb9"), enc_b(0x2775524, syms["cineei_set_raw_exp_high"])),
    # Group B (reads exact same .bss word as .act — 0 extra cave bytes!):
    (0x27b0ba4, bytes.fromhex("00584fb9"), enc_b(0x27b0ba4, syms["cineei_raw_ei_active"])),
    (0x27b0bd4, bytes.fromhex("00904fb9"), enc_b(0x27b0bd4, syms["cineei_raw_highbase"])),
    (0x27b0de4, bytes.fromhex("00c841b9"), enc_b(0x27b0de4, syms["cineei_raw_stopev_quick"])),
    (0x27b0e14, bytes.fromhex("00f841b9"), enc_b(0x27b0e14, syms["cineei_raw_stopev_low"])),
    (0x27b0e44, bytes.fromhex("002842b9"), enc_b(0x27b0e44, syms["cineei_raw_stopev_high"])),
    # 2 Dual-CPU wire-ISO lock chokepoints (PID 0x4029 + ALL 6 callers of IPC 0x200d/0x15f!)
    (0x352a678, bytes.fromhex("61ccff97"), enc_bl(0x352a678, tramp1_va)),
    (0x34efc24, bytes.fromhex("a1018452"), enc_bl(0x34efc24, tramp2_va)),
    # 1 Cine EI Focus Peaking noise-coring chokepoint (vdf_set_peaking @ 0x34e8118 -> IPC 0x200d/0x0152)
    (0x34e8118, bytes.fromhex("611640b9"), enc_bl(0x34e8118, tramp3_va)),
    # 3 inline a7C II ISO 3200 fixes
    (0x1b62f44, bytes.fromhex("1f4c0071"), bytes.fromhex("1f500071")),     # cmp w0, #0x13 -> #0x14
    (0x1b62f60, bytes.fromhex("a1d78052"), bytes.fromhex("c1d78052")),     # mov w1, #0x6bd -> #0x6be (ISO 3200)
    (0x2da9624, bytes.fromhex("01408652"), bytes.fromhex("01908152")),     # mov w1, #0x3200 -> #0xc80 (3200)
    # REAL HAITA[0x0585] (BKID_APP_SETTING_LOG_SHOOTING, cnt=4 @ 0x56cc5a0): permit values 2 (Quick) & 3 (Cine EI)!
    (0x4b2be98, bytes.fromhex("01010000"), bytes.fromhex("01010101")),
]

print(f"\n=== Verify ALL {len(inline_and_hooks)} cineei_ui_c2_v4 MP_LM hook/inline sites ===")
for va, old_b, new_b in inline_and_hooks:
    assert elf.offset(va) == va, f"Expected VA==foff at 0x{va:x}"
    assert appfw[va : va + len(old_b)] == old_b, f"Stock mismatch at 0x{va:x}: got {appfw[va:va+len(old_b)].hex()}"
    if va != 0x4b2be98:
        ins = list(md.disasm(new_b, va))[0]
        print(f"  0x{va:07x}: {ins.mnemonic:8s} {ins.op_str}")
    else:
        print(f"  0x{va:07x}: HAITA[0x0585].tbl[0..3] {old_b.hex()} -> {new_b.hex()}")
    lm_patches.append((va, old_b, new_b))

# ==============================================================================
# 5. MP_LD (.data) writes: identical verified v3 clean a7C II menus (53 writes)
# ==============================================================================
vis_vas = []
for r in (3, 4): vis_vas.append(0x5a683c0 + r * 0xb8 + 0x32)
vis_vas.append(0x59c18d0 + 0x3e)
for r in (0, 2, 4): vis_vas.append(0x5983f20 + r * 0xb8 + 0x32)
vis_vas.append(0x5a7f040 + 0x3e)
for r in range(1, 20): vis_vas.append(0x5a33ed8 + r * 0xb8 + 0x32)
vis_vas.append(0x5a769b0 + 0x3e)
for r in range(1, 14): vis_vas.append(0x5a2c878 + r * 0xb8 + 0x32)
vis_vas.append(0x5a7f100 + 0x3e)
for r in range(1, 14):
    row_va = 0x5a35188 + r * 0xb8
    row_enum = struct.unpack_from("<I", appfw, row_va - 0x10000 + 0x60)[0]
    assert row_enum == r + 6, f"ExpHigh row[{r}] enum mismatch: {row_enum}"
    vis_vas.append(row_va + 0x32)

ld_writes = [(va, b"\x00\x00", b"\x01\x00") for va in sorted(set(vis_vas))]
for va, old_b, _ in ld_writes:
    assert appfw[va - 0x10000 : va - 0x10000 + len(old_b)] == old_b, f"LD stock mismatch at 0x{va:x}"

lm_guards = [
    (0x0,       appfw[0x0:0x10]),
    (0x288e3a0, appfw[0x288e3a0:0x288e3b0]),
    (0x34e8108, appfw[0x34e8108:0x34e8118]),  # right before vdf_set_peaking 0x34e8118 hook
    (0x352a668, appfw[0x352a668:0x352a678]),  # right before PID 0x4029 hook
    (0x34efc10, appfw[0x34efc10:0x34efc20]),  # prologue of 0x34efc10 (before 0x34efc24 hook)
    (0x4b2be88, appfw[0x4b2be88:0x4b2be98]),  # right before HAITA[0x0585]
]
ld_guards = [
    (0x59f2d08, appfw[0x59e2d08:0x59e2d18]),
    (0x59c18d0, appfw[0x59b18d0:0x59b18e0]),
    (0x5a7f040, appfw[0x5a6f040:0x5a6f050]),
]

for gva, gb in lm_guards:
    for wva, wb, _ in lm_patches:
        assert not (gva < wva + len(wb) and wva < gva + len(gb)), f"LM guard/write overlap 0x{gva:x} vs 0x{wva:x}"
for gva, gb in ld_guards:
    for wva, wb, _ in ld_writes:
        assert not (gva < wva + len(wb) and wva < gva + len(gb)), f"LD guard/write overlap 0x{gva:x} vs 0x{wva:x}"

# ==============================================================================
# 6. Strict 8-byte .rela.dyn / .rela.plt overlap audit on EVERY guard & write!
# ==============================================================================
e_shoff_fw = struct.unpack_from("<Q", appfw, 0x28)[0]
e_shent_fw, e_shnum_fw = struct.unpack_from("<HH", appfw, 0x3a)
relas = []
for i in range(e_shnum_fw):
    sh = e_shoff_fw + i * e_shent_fw
    if struct.unpack_from("<I", appfw, sh + 4)[0] == 4:  # SHT_RELA
        sh_off, sh_sz = struct.unpack_from("<QQ", appfw, sh + 24)
        sh_ent = struct.unpack_from("<Q", appfw, sh + 56)[0] or 24
        for off in range(sh_off, sh_off + sh_sz, sh_ent):
            relas.append(struct.unpack_from("<Q", appfw, off)[0])
relas.sort()


def assert_no_rela_overlap(va, ln, tag):
    idx = bisect.bisect_left(relas, va - 7)
    while idx < len(relas) and relas[idx] < va + ln:
        r = relas[idx]
        if r < va + ln and va < r + 8:
            raise AssertionError(f"FATAL .rela overlap on {tag} @ 0x{va:x}+{ln} with rela 0x{r:x}..0x{r+8:x}")
        idx += 1


for va, b in lm_guards:     assert_no_rela_overlap(va, len(b), "lm_guard")
for va, b, _ in lm_patches: assert_no_rela_overlap(va, len(b), "lm_write")
for va, b in ld_guards:     assert_no_rela_overlap(va, len(b), "ld_guard")
for va, b, _ in ld_writes:  assert_no_rela_overlap(va, len(b), "ld_write")
print(f"\n.rela.dyn/.rela.plt 8-byte overlap audit: 0 overlaps across {len(relas)} entries!")

# ==============================================================================
# 7. Cross-module collision & guard-clash audit vs ALL active suite headers!
# ==============================================================================
my_writes = [(va, va + len(ob)) for va, ob, _ in lm_patches] + [(va, va + len(ob)) for va, ob, _ in ld_writes]
my_guards = [(va, va + len(gb)) for va, gb in lm_guards] + [(va, va + len(gb)) for va, gb in ld_guards]

ACTIVE_CO_RESIDENT_HEADERS = [
    "expected_mp_lcdcycle_c2_v1.h",
    "expected_mp_shutter_dial_c2_v21.h",
    "expected_mp_fx3_pack_c2_v2.h",
    "expected_mp_big6_home_c2_v2.h",
    "expected_mp_main_control_c2_v1.h",
    "expected_mp_sleeper_pack_c2_v1.h",
    "expected_mp_battery_ui_c2_v1.h",
    "expected_mp_big6_pro_c2_v1.h",
    "expected_mp_precap_ui_c2_v1.h",
]
# Also check Wave 4 og_multi_ui if present!
if (HELPER / "expected_mp_og_multi_ui_c2_v1.h").is_file():
    ACTIVE_CO_RESIDENT_HEADERS.append("expected_mp_og_multi_ui_c2_v1.h")

audited_hdrs = []
for hname in ACTIVE_CO_RESIDENT_HEADERS:
    hp = HELPER / hname
    assert hp.is_file(), f"Missing active suite header {hp}"
    txt = hp.read_text(encoding="utf8", errors="ignore")
    if '#define MP_LIB "appFw.so"' not in txt:
        continue
    audited_hdrs.append(hname)
    for sec in ("mp_lm", "mp_ld"):
        m = re.search(rf"static const struct mp_site {sec}\[\] = \{{(.*?)\}};", txt, re.S)
        if not m:
            continue
        for em in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,", m.group(1)):
            ova, olen, okind = int(em.group(1), 0), int(em.group(2), 0), int(em.group(3), 0)
            oend = ova + olen
            if okind == 1:
                for s, e in my_writes:
                    assert not (s < oend and ova < e), f"WRITE COLLISION with {hname} ({sec}) 0x{ova:x}..0x{oend:x} vs 0x{s:x}..0x{e:x}"
                for s, e in my_guards:
                    assert not (s < oend and ova < e), f"OUR GUARD CLASHES WITH WRITE in {hname} ({sec}) 0x{ova:x}..0x{oend:x} vs 0x{s:x}..0x{e:x}"
            else:
                for s, e in my_writes:
                    assert not (s < oend and ova < e), f"OUR WRITE CLASHES WITH GUARD in {hname} ({sec}) 0x{ova:x}..0x{oend:x} vs 0x{s:x}..0x{e:x}"
print(f"Cross-module collision & guard-clash audit: 0 collisions across all {len(audited_hdrs)} active co-resident appFw.so modules: {audited_hdrs}")

# ==============================================================================
# 8. Emit helper/expected_mp_cineei_ui_c2_v4.h and compile L19/L20 .so to BOTH dirs
# ==============================================================================
mp_max = max(128, ((max(len(lm_guards) + len(lm_patches), len(ld_guards) + len(ld_writes)) + 15) // 16) * 16)
print(f"mp_lm={len(lm_guards)+len(lm_patches)} ({len(lm_guards)} guards + {len(lm_patches)} writes), "
      f"mp_ld={len(ld_guards)+len(ld_writes)} ({len(ld_guards)} guards + {len(ld_writes)} writes), MP_MAX={mp_max}")

ui_design = "cineei_ui_c2_v4"
out_h = HELPER / f"expected_mp_{ui_design}.h"
lines = [
    '/* Generated for A7C II 2.01: cineei_ui_c2_v4 — Wave 4 Deep Audit: ALL 6 IPC 0x200d/0x15f callers locked @ 0x34efc24, Still-safe PID 0x4029 w/ stale-BaseSens clear, ALL 20 prop-table 0x5584c38 (.set + .act) raw .bss bypasses clamped, EI_Active 0x1e02 clamped, StopEV live-synced, ExpHigh rows 1..13, HAITA[0x0585]. */',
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
print(f"Wrote {out_h}")

cc_so = [
    str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096",
]
pins_v4 = {}
for lv in (19, 20):
    fname = f"libJit_c2_level{lv}_{ui_design}.so"
    out_test = HELPER_C2_TEST / fname
    out_kit  = HELPER_C2_KIT  / fname
    run(cc_so + [
        f"-DLEVEL={lv}", f'-DMP_H="expected_mp_{ui_design}.h"',
        "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_test),
    ], cwd=HELPER)
    shutil.copy2(out_test, out_kit)
    d1, d2 = out_test.read_bytes(), out_kit.read_bytes()
    assert d1 == d2, f"Copy mismatch for {fname}"
    assert len(d1) <= 65520, f"Oversize .so: {len(d1)} B"
    sha = hashlib.sha256(d1).hexdigest()
    print(f"BUILT & COPIED {fname}: {len(d1)} B, SHA256={sha}")
    pins_v4[lv] = (sha, len(d1))

# Run c2_level_run --selftest across Levels 19 & 20 (36/36 PASS each!)
TEST_CT6 = HELPER.parent
sys.path.insert(0, str(TEST_CT6.parent / "CT1_usb_first_contact"))
sys.path.insert(0, str(TEST_CT6))
import c2_level_run as c2  # noqa: E402
for lv, (sha, _) in pins_v4.items():
    c2.PINS[(lv, ui_design)] = sha
c2.install()
for lv, (sha, _) in pins_v4.items():
    lib_bytes = (HELPER_C2_TEST / f"libJit_c2_level{lv}_{ui_design}.so").read_bytes()
    c2.R.LIB_SHA256 = sha
    c2.R.LEVEL = lv
    done = c2.R.selftest(lib_bytes)
    assert len(done) == 36, f"Expected 36 selftest cases for L{lv}, got {len(done)}"
    print(f"  c2_level_run --selftest L{lv} ({ui_design}): {len(done)}/36 PASS!")
