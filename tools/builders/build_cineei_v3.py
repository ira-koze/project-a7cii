"""Build, host-test, cross-compile, and exhaustively audit Dual-CPU True Cine EI / Cine EI Quick v3
(`cineei_ui_c2_v3`, L19/L20) for Sony ILCE-7CM2 (a7C II Ver. 2.01).

ROOT-CAUSE FIXES IN v3 (100% binary-proven against unpacked Ver. 2.01 appFw.so + cpapp-b.bin + BK4):
  1. Mode-aware Base ISO inhibit (cineei_clr_base_iso @ 0x2868f90):
       - Enabled (st[0x14]=0) ONLY in manual Cine EI (LogShooting==3) when LogShooting_st[0x14]==0
         (not Still mode, not Movie Recording).
       - Inhibited (st[0x14]=1) in Cine EI Quick (LogShooting==2), Off (0), Flexible ISO (1),
         Still mode, and Movie Recording — stops Main 1 [19] Base ISO & Base ISO Switch from
         opening screen 0xd4 in Cine EI Quick and corrupting BaseSens + EI_Active!
  2. Mode-aware EI inhibits + native LogShooting inhibit preservation:
       - LogShooting (0x2867280): preserves Sony's native st[0x14..16] (Still/Rec global inhibit +
         Off + Flex) and mirrors st[0x16] -> st[0x17] (Cine EI Quick) & st[0x18] (Cine EI).
       - EIQuick (0x2868fe0): enabled ONLY when LogShooting==2.
       - ExpLow  (0x2869008): enabled ONLY when LogShooting==3 && BaseISO==0.
       - ExpHigh (0x2869030): enabled ONLY when LogShooting==3 && BaseISO==1.
  3. Factory NVRAM clamps on value getters (0x2868f7c, 0x2868fcc, 0x2868ff4, 0x286901c):
       - BaseISO (0x02cf1023 factory=0x02 '-'): snaps >=2 -> 0 (800) in LogShooting==3 (prevents
         fatal assert at 0x1b65a8c in Main 1 [20] ISO/EI redirect).
       - EIQuick (0x02cf1027 factory=0x19 = ISO 51200): clamps outside [1..19] -> 7 (ISO 800).
       - ExpLow  (0x642): clamps outside [1..13] -> 7 (ISO 800).
       - ExpHigh (0x02cf102b factory=0x19 = ISO 51200): clamps outside [7..19] -> 13 (ISO 3200,
         0.00 EV), eliminating +4 EV/+6 EV first-switch overexposure & grain even in manual Cine EI!
  4. ExpHigh (MID 0x1b7, 0x5a35188) row visibility off-by-6 fix:
       - ExpHigh rows start at enum=6 (ISO 640); valid ISO 800..12800 (-2.0E..+2.0E) are
         rows[1..13] (`range(1, 14)`), NOT `range(7, 20)` (which hid 800..2500 & exposed 16000..51200!).
  5. Real HAITA[0x0585] (`BKID_APP_SETTING_LOG_SHOOTING`) fix:
       - Drops bogus v1/v2 HAITA[0x0654] (`FACE_DETECTION_IN_MULTI`) patches at 0x4b30980 & 0x56cd908.
       - Patches real HAITA[0x0585] @ 0x4b2be98 (`01 01 00 00` -> `01 01 01 01`, cnt already 4).
  6. Retains both verified Dual-CPU wire-ISO lock trampolines (0x352a678 PID 0x4029 & 0x344daf8 IPC 0x200d/0x15f).
"""
import os
import bisect
import hashlib
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path
import capstone

MOD_ROOT = Path(os.environ.get("A7CII_MOD_ROOT", ".")).resolve()
PY = Path(os.environ.get("A7CII_PYTHON", sys.executable))
APPFW = MOD_ROOT / "unpacked_201" / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "appFw.so"
HELPER = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
HELPER_C2_TEST = MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"
HELPER_C2_KIT  = MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper_c2"

sys.path.insert(0, str(MOD_ROOT / "sony-a7cii-feature-research" / "scripts"))
from appfw_elf import AppElf


def run(cmd, cwd=None):
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    p = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in p)


def enc_b(pc, target):  return struct.pack("<I", 0x14000000 | (((target - pc) // 4) & 0x3FFFFFF))
def enc_bl(pc, target): return struct.pack("<I", 0x94000000 | (((target - pc) // 4) & 0x3FFFFFF))
def enc_b_cond(pc, target, cond): return struct.pack("<I", 0x54000000 | ((((target - pc) // 4) & 0x7FFFF) << 5) | cond)


# ==============================================================================
# 0. Verify all relative .bss offsets directly from unpacked appFw.so Ver. 2.01!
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
    "LogShooting_val": decode_getter_addr(0x286725c),
    "LogShooting_st":  decode_getter_addr(0x2867270),
    "BaseISO_val":     decode_getter_addr(0x2868f6c),
    "BaseISO_st":      decode_getter_addr(0x2868f80),
    "EIQuick_val":     decode_getter_addr(0x2868fbc),
    "EIQuick_st":      decode_getter_addr(0x2868fd0),
    "ExpLow_val":      decode_getter_addr(0x2868fe4),
    "ExpLow_st":       decode_getter_addr(0x2868ff8),
    "ExpHigh_val":     decode_getter_addr(0x286900c),
    "ExpHigh_st":      decode_getter_addr(0x2869020),
}
print("Decoded appFw.so static .bss addresses:", {k: hex(v) for k, v in bss_addrs.items()})
assert (bss_addrs["LogShooting_st"] + 0x14) - bss_addrs["LogShooting_val"] == 0x001c
assert bss_addrs["BaseISO_val"] - bss_addrs["LogShooting_val"] == 0x1a78
assert bss_addrs["BaseISO_st"]  - bss_addrs["LogShooting_val"] == 0x1a80
assert bss_addrs["EIQuick_st"]  - bss_addrs["LogShooting_val"] == 0x1ad8
assert bss_addrs["ExpLow_st"]   - bss_addrs["LogShooting_val"] == 0x1b10
assert bss_addrs["ExpLow_st"]   - bss_addrs["BaseISO_val"]     == 0x0098
assert bss_addrs["ExpHigh_st"]  - bss_addrs["LogShooting_val"] == 0x1b48
assert bss_addrs["ExpHigh_st"]  - bss_addrs["BaseISO_val"]     == 0x00d0
print("ALL 8 ASLR-safe relative .bss deltas verified 100% against unpacked appFw.so!")

# ==============================================================================
# 1. Host-test cineei_stubs_v3.c (-DHOST_TEST -O2 -Wall -Wextra -Werror)
# ==============================================================================
run([
    str(PY), "-m", "ziglang", "cc", "-DHOST_TEST", "-Wall", "-Wextra", "-Werror", "-O2",
    str(MOD_ROOT / "test_cineei_stubs_v3.c"),
    str(MOD_ROOT / "cineei_stubs_v3.c"),
    str(MOD_ROOT / "cineei_logic.c"),
    "-o", str(MOD_ROOT / "test_cineei_stubs_v3.exe"),
])
print(run([str(MOD_ROOT / "test_cineei_stubs_v3.exe")]).strip())

# ==============================================================================
# 2. Cross-compile cineei_stubs_v3.c -> 0x1656900 (0 B .data/.bss/.rodata, 0 ADRP)
# ==============================================================================
c_file   = MOD_ROOT / "cineei_stubs_v3.c"
ld_file  = MOD_ROOT / "cineei_stubs_v3.ld"
o_file   = MOD_ROOT / "cineei_stubs_v3.o"
elf_file = MOD_ROOT / "cineei_stubs_v3.elf"
bin_file = MOD_ROOT / "cineei_stubs_v3.bin"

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
run([str(PY), "-m", "ziglang", "objcopy", "-O", "binary", str(elf_file), str(bin_file)])

elf_bytes = elf_file.read_bytes()
e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x3a)
shstr_off = struct.unpack_from("<Q", elf_bytes, e_shoff + e_shstr * e_shent + 24)[0]

syms = {}
want_syms = {
    "cineei_set_highbase_3200", "cineei_set_quick_thresh", "cineei_clr_log_shooting",
    "cineei_get_base_iso", "cineei_clr_base_iso",
    "cineei_get_ei_quick", "cineei_get_exp_low", "cineei_get_exp_high",
    "cineei_mask_ei_quick", "cineei_mask_exp_low", "cineei_mask_exp_high",
}
for i in range(e_shnum):
    sh = e_shoff + i * e_shent
    nidx, sh_type = struct.unpack_from("<II", elf_bytes, sh)
    sname = elf_bytes[shstr_off + nidx : elf_bytes.index(b"\x00", shstr_off + nidx)].decode("ascii", "ignore")
    sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", elf_bytes, sh + 24)
    if sname in (".data", ".bss", ".rodata"):
        assert sh_sz == 0, f"FATAL: non-empty {sname} ({sh_sz} B) in RX cave!"
    if sh_type == 2:  # SHT_SYMTAB
        str_off = struct.unpack_from("<Q", elf_bytes, e_shoff + sh_link * e_shent + 24)[0]
        for off in range(sh_off, sh_off + sh_sz, 24):
            st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", elf_bytes, off)
            end = elf_bytes.index(b"\x00", str_off + st_name)
            nm = elf_bytes[str_off + st_name : end].decode("ascii", "ignore")
            if nm in want_syms:
                syms[nm] = st_val

print("\nResolved cineei v3 symbols:", {k: hex(v) for k, v in sorted(syms.items(), key=lambda kv: kv[1])})
assert set(syms.keys()) == want_syms, f"Missing syms: {want_syms - set(syms.keys())}"
assert syms["cineei_set_highbase_3200"] == 0x1656900

code = bin_file.read_bytes()
print(f"\nCompiled C stubs size: {len(code)} B (at 0x1656900..0x{0x1656900+len(code):x})")
print("=== Capstone disassembly of compiled C stubs ===")
for ins in md.disasm(code, 0x1656900):
    assert ins.mnemonic != "adrp", f"FATAL: ADRP found at 0x{ins.address:x}: {ins.mnemonic} {ins.op_str}"
    print(f"  0x{ins.address:07x}: {ins.mnemonic:8s} {ins.op_str}")

code_aligned = code + b"\x00" * ((-len(code)) & 15)
CAVE1_BASE  = 0x1656900
CAVE1_LIMIT = 0x1656b00
CAVE2_BASE  = 0x1656060
CAVE2_LIMIT = 0x1656300

# Decide trampoline placement: prefer same cave 0x1656900..0x1656aff if total <= 512 B,
# else cleanly use authorized secondary cave 0x1656060..0x16562ff!
TRAMP_TOTAL = 48 + 56  # 104 B (padded to 112 B)
if CAVE1_BASE + len(code_aligned) + ((TRAMP_TOTAL + 15) & ~15) <= CAVE1_LIMIT:
    tramp1_va = CAVE1_BASE + len(code_aligned)
    split_caves = False
else:
    tramp1_va = CAVE2_BASE
    split_caves = True

# ==============================================================================
# 3. Assemble the 2 zero-stack, register-preserving ARM64 wire-ISO trampolines
# ==============================================================================
t1_tail = tramp1_va + 11 * 4  # 1: b #0x351d7fc
tramp1 = b"".join([
    struct.pack("<I", 0xb94053a1),            # ldr  w1, [x29, #0x50]  ; LogShooting
    struct.pack("<I", 0x51000821),            # sub  w1, w1, #2
    struct.pack("<I", 0x7100043f),            # cmp  w1, #1
    enc_b_cond(tramp1_va + 12, t1_tail, 8),   # b.hi 1f
    struct.pack("<I", 0x510006a2),            # sub  w2, w21, #1       ; BaseSens - 1
    struct.pack("<I", 0x7100045f),            # cmp  w2, #1
    enc_b_cond(tramp1_va + 24, t1_tail, 8),   # b.hi 1f
    struct.pack("<I", 0x71000abf),            # cmp  w21, #2
    struct.pack("<I", 0x528001c0),            # mov  w0, #0x0e         ; ISO 800 step
    struct.pack("<I", 0x52800281),            # mov  w1, #0x14         ; ISO 3200 step
    struct.pack("<I", 0x1a800020),            # csel w0, w1, w0, eq    ; BaseSens==2 ? 0x14 : 0x0e
    enc_b(t1_tail, 0x351d7fc),                # 1: b #0x351d7fc
])
assert len(tramp1) == 48

tramp2_va = tramp1_va + len(tramp1)
t2_tail = tramp2_va + 13 * 4  # 1: b #0x34c8c18
tramp2 = b"".join([
    struct.pack("<I", 0xb9403e62),            # ldr  w2, [x19, #0x3c]  ; LogShooting
    struct.pack("<I", 0x51000842),            # sub  w2, w2, #2
    struct.pack("<I", 0x7100045f),            # cmp  w2, #1
    enc_b_cond(tramp2_va + 12, t2_tail, 8),   # b.hi 1f
    struct.pack("<I", 0xb9403263),            # ldr  w3, [x19, #0x30]  ; BaseSens
    struct.pack("<I", 0x51000464),            # sub  w4, w3, #1
    struct.pack("<I", 0x7100049f),            # cmp  w4, #1
    enc_b_cond(tramp2_va + 28, t2_tail, 8),   # b.hi 1f
    struct.pack("<I", 0x7100087f),            # cmp  w3, #2
    struct.pack("<I", 0x528001c2),            # mov  w2, #0x0e         ; ISO 800 step
    struct.pack("<I", 0x52800284),            # mov  w4, #0x14         ; ISO 3200 step
    struct.pack("<I", 0x1a820082),            # csel w2, w4, w2, eq
    struct.pack("<I", 0xb9000002),            # str  w2, [x0]          ; update *x0
    enc_b(t2_tail, 0x34c8c18),                # 1: b #0x34c8c18
])
assert len(tramp2) == 56

print(f"\n=== Verify Trampoline 1 (cineei_4029_iso_tramp @ 0x{tramp1_va:x}) ===")
t1_insns = [f"{i.mnemonic} {i.op_str}" for i in md.disasm(tramp1, tramp1_va)]
for idx, s in enumerate(t1_insns):
    print(f"  0x{tramp1_va + idx*4:07x}: {s}")
assert t1_insns == [
    "ldr w1, [x29, #0x50]", "sub w1, w1, #2", "cmp w1, #1", f"b.hi #0x{t1_tail:x}",
    "sub w2, w21, #1", "cmp w2, #1", f"b.hi #0x{t1_tail:x}", "cmp w21, #2",
    "mov w0, #0xe", "mov w1, #0x14", "csel w0, w1, w0, eq", "b #0x351d7fc",
]

print(f"\n=== Verify Trampoline 2 (cineei_ipc15f_iso_tramp @ 0x{tramp2_va:x}) ===")
t2_insns = [f"{i.mnemonic} {i.op_str}" for i in md.disasm(tramp2, tramp2_va)]
for idx, s in enumerate(t2_insns):
    print(f"  0x{tramp2_va + idx*4:07x}: {s}")
assert t2_insns == [
    "ldr w2, [x19, #0x3c]", "sub w2, w2, #2", "cmp w2, #1", f"b.hi #0x{t2_tail:x}",
    "ldr w3, [x19, #0x30]", "sub w4, w3, #1", "cmp w4, #1", f"b.hi #0x{t2_tail:x}",
    "cmp w3, #2", "mov w2, #0xe", "mov w4, #0x14", "csel w2, w4, w2, eq",
    "str w2, [x0]", "b #0x34c8c18",
]

lm_patches = []
if not split_caves:
    raw_cave = code_aligned + tramp1 + tramp2
    cave_bytes = raw_cave + b"\x00" * ((-len(raw_cave)) & 15)
    assert CAVE1_BASE + len(cave_bytes) <= CAVE1_LIMIT
    print(f"\nSingle RX cave: 0x{CAVE1_BASE:x}..0x{CAVE1_BASE+len(cave_bytes):x} ({len(cave_bytes)} B / 512 B budget)")
    for off in range(0, len(cave_bytes), 16):
        va = CAVE1_BASE + off
        lm_patches.append((va, appfw[va : va + 16], cave_bytes[off : off + 16]))
else:
    cave1_bytes = code_aligned
    tramp_raw = tramp1 + tramp2
    cave2_bytes = tramp_raw + b"\x00" * ((-len(tramp_raw)) & 15)
    assert CAVE1_BASE + len(cave1_bytes) <= CAVE1_LIMIT
    assert CAVE2_BASE + len(cave2_bytes) <= CAVE2_LIMIT
    print(f"\nSplit RX caves: primary 0x{CAVE1_BASE:x}..0x{CAVE1_BASE+len(cave1_bytes):x} ({len(cave1_bytes)} B / 512 B) "
          f"+ secondary 0x{CAVE2_BASE:x}..0x{CAVE2_BASE+len(cave2_bytes):x} ({len(cave2_bytes)} B / 672 B)")
    for off in range(0, len(cave1_bytes), 16):
        va = CAVE1_BASE + off
        lm_patches.append((va, appfw[va : va + 16], cave1_bytes[off : off + 16]))
    for off in range(0, len(cave2_bytes), 16):
        va = CAVE2_BASE + off
        lm_patches.append((va, appfw[va : va + 16], cave2_bytes[off : off + 16]))

# ==============================================================================
# 4. Hooks, inline fixes, and REAL HAITA[0x0585] (LogShooting) — strictly AFTER caves!
# ==============================================================================
RET = bytes.fromhex("c0035fd6")
inline_and_hooks = [
    # 11 getter tail-branch hooks (7 inhibit/const + 4 factory-NVRAM value clamps)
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
    # 2 Dual-CPU wire-ISO lock hooks
    (0x352a678, bytes.fromhex("61ccff97"), enc_bl(0x352a678, tramp1_va)),  # PID 0x4029 byte[8]
    (0x344daf8, bytes.fromhex("48ec0194"), enc_bl(0x344daf8, tramp2_va)),  # IPC 0x200d/0x15f numeric ISO
    # 3 inline a7C II ISO 3200 fixes
    (0x1b62f44, bytes.fromhex("1f4c0071"), bytes.fromhex("1f500071")),     # cmp w0, #0x13 -> #0x14
    (0x1b62f60, bytes.fromhex("a1d78052"), bytes.fromhex("c1d78052")),     # mov w1, #0x6bd -> #0x6be (ISO 3200)
    (0x2da9624, bytes.fromhex("01408652"), bytes.fromhex("01908152")),     # mov w1, #0x3200 -> #0xc80 (3200)
    # REAL HAITA[0x0585] (BKID_APP_SETTING_LOG_SHOOTING, cnt=4 @ 0x56cc5a0): permit values 2 (Quick) & 3 (Cine EI)!
    (0x4b2be98, bytes.fromhex("01010000"), bytes.fromhex("01010101")),
]

print("\n=== Verify cineei_ui_c2_v3 MP_LM sites ===")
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
# 5. MP_LD (.data) writes: clean a7C II menus (FIXED ExpHigh range(1, 14)!)
#    Note: bogus HAITA[0x0654] write at 0x56cd908 REMOVED! HAITA[0x0585].cnt is already 4!
# ==============================================================================
vis_vas = []
# MID 0x09c (LogShooting): rows 3 (Cine EI Quick) & 4 (Cine EI) ONLY
for r in (3, 4): vis_vas.append(0x5a683c0 + r * 0xb8 + 0x32)
# MID 0x1b3 (BaseISO): leaf + rows 0 (800), 2 (3200), 4 ('-') ONLY
vis_vas.append(0x59c18d0 + 0x3e)
for r in (0, 2, 4): vis_vas.append(0x5983f20 + r * 0xb8 + 0x32)
# MID 0x1b5 (EI Quick): leaf + rows 1..19 (enum 1..19 = ISO 200..12800) ONLY
vis_vas.append(0x5a7f040 + 0x3e)
for r in range(1, 20): vis_vas.append(0x5a33ed8 + r * 0xb8 + 0x32)
# MID 0x1b6 (ExpLow): leaf + rows 1..13 (enum 1..13 = ISO 200..3200, -2.0E..+2.0E)
vis_vas.append(0x5a769b0 + 0x3e)
for r in range(1, 14): vis_vas.append(0x5a2c878 + r * 0xb8 + 0x32)
# MID 0x1b7 (ExpHigh): leaf + FIXED rows 1..13 (enum 7..19 = ISO 800..12800, -2.0E..+2.0E)!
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
    (0x0, appfw[0x0:0x10]),
    (0x288e3a0, appfw[0x288e3a0:0x288e3b0]),
    (0x352a668, appfw[0x352a668:0x352a678]),  # right before PID 0x4029 hook
    (0x4b2be88, appfw[0x4b2be88:0x4b2be98]),  # right before HAITA[0x0585]
]
ld_guards = [
    (0x59f2d08, appfw[0x59e2d08:0x59e2d18]),  # pure u32 IDs, 0 .rela.dyn
    (0x59c18d0, appfw[0x59b18d0:0x59b18e0]),
    (0x5a7f040, appfw[0x5a6f040:0x5a6f050]),
]

# Verify guard/write disjointness inside cineei_ui_c2_v3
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
audited_hdrs = []
for hname in ACTIVE_CO_RESIDENT_HEADERS:
    hp = HELPER / hname
    assert hp.is_file(), f"Missing active suite header {hp}"
    txt = hp.read_text(encoding="utf8", errors="ignore")
    assert '#define MP_LIB "appFw.so"' in txt, f"Expected appFw.so in {hname}"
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
# 8. Emit helper/expected_mp_cineei_ui_c2_v3.h and compile L19/L20 .so to BOTH dirs
# ==============================================================================
mp_max = max(96, ((max(len(lm_guards) + len(lm_patches), len(ld_guards) + len(ld_writes)) + 15) // 16) * 16)
print(f"mp_lm={len(lm_guards)+len(lm_patches)} ({len(lm_guards)} guards + {len(lm_patches)} writes), "
      f"mp_ld={len(ld_guards)+len(ld_writes)} ({len(ld_guards)} guards + {len(ld_writes)} writes), MP_MAX={mp_max}")

ui_design = "cineei_ui_c2_v3"
out_h = HELPER / f"expected_mp_{ui_design}.h"
lines = [
    '/* Generated for A7C II 2.01: cineei_ui_c2_v3 — Mode-aware Cine EI / Cine EI Quick (ISO 800/3200, Base ISO inhibited in Quick, NVRAM clamps, ExpHigh rows 1..13, HAITA[0x0585], wire-ISO locked). */',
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
    str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-std=gnu11", "-O1",
    "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
    "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
    "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
    "-Wl,-z,max-page-size=4096",
]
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
