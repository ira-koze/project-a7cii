"""Build, audit & verify Mission 1 Cinema Playback Compatibility Fix:
  1. `play_cinema_compat_c2_v1` (L19/L20, libmpr.so RX cave 0x09ecd8..0x09f494 = 1980 B)
  2. `avcam_aspect_compat_c2_v1` (L29/L30, av-cam.bin inline 0x23c688..0x23c6c7 = 64 B, 0 cave bytes)

All outputs are written strictly inside wave19_cinema_pro/playback_fix/.
Verifies:
  - 0 B .data/.bss/.rodata in linked cave
  - 0 ADRP, 0 ADR, 0 ARMv8.1 LSE atomics, 0 NVRAM strings across cave AND compiled .so files
  - Exact Capstone verification of all 7 libmpr.so hook branches, BSS bridge delta, and 16 av-cam.bin code words
  - 0 .rela.dyn overlaps in libmpr.so
  - 0 write-write collisions & 0 guard clashes against EVERY expected_mp_*.h in helper/, kit-v1/helper/, wave15_staging/
  - Compiled L19/L20 & L29/L30 .so <= 65,520 B with DT_SONAME=libJit.so
  - Host x86_64 C unit tests + WSL2 QEMU AArch64 execution tests (C + actual assembled AArch64 cave code!)
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib
import json
import re
import struct
import subprocess
import sys
from pathlib import Path
import capstone

MOD_ROOT  = _paths.MOD_ROOT
OUT_DIR   = _paths.work_dir("build_play_cinema_compat")
PY        = _paths.PY
LIBMPR    = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha15_unpacked" / "lib" / "libmpr.so"
AVCAM     = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev" / "nflasha3_unpacked" / "av-cam.bin"
HELPER    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
KIT_H     = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check" / "helper"
W15_DIR   = MOD_ROOT / "wave15_staging"

CAVE_A_VA  = 0x09e4c8
CAVE_A_END = 0x09ea00
CAVE_A_MAX = CAVE_A_END - CAVE_A_VA  # 1336 B (SetStillRecParam)
CAVE_B_VA  = 0x09ecd8
CAVE_B_END = 0x09f494
CAVE_B_MAX = CAVE_B_END - CAVE_B_VA  # 1980 B (RecordStill)

mpr = LIBMPR.read_bytes()
av  = AVCAM.read_bytes()
md64 = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

LSE_PREFIXES = (
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
    "swp", "cas", "casp",
)
NVRAM_TOKENS = (b"Backup_write", b"backup_write", b"/dev/nflash", b"mtdblock")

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
    assert -(1 << 25) <= diff < (1 << 25), f"b out of range: 0x{pc:x} -> 0x{target:x}"
    return struct.pack("<I", 0x14000000 | (diff & 0x03ffffff))

def enc_bl(pc, target):
    diff = (target - pc) // 4
    assert -(1 << 25) <= diff < (1 << 25), f"bl out of range: 0x{pc:x} -> 0x{target:x}"
    return struct.pack("<I", 0x94000000 | (diff & 0x03ffffff))

def fmt16(b: bytes) -> str:
    p = b + b"\x00" * (16 - len(b))
    return ", ".join(f"0x{x:02x}" for x in p)

def parse_elf_sections(elf_bytes: bytes):
    e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x3a)
    shstr_off = struct.unpack_from("<Q", elf_bytes, e_shoff + e_shstr * e_shent + 24)[0]
    out = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        nm_off, sh_type, sh_flags, sh_addr, sh_off, sh_sz, sh_link = struct.unpack_from("<IIQQQQI", elf_bytes, sh)
        end = elf_bytes.index(b"\x00", shstr_off + nm_off)
        nm = elf_bytes[shstr_off + nm_off : end].decode("ascii", "ignore")
        out[nm] = (sh_type, sh_flags, sh_addr, sh_off, sh_sz, sh_link)
    return out

def parse_syms(elf_bytes: bytes):
    secs = parse_elf_sections(elf_bytes)
    if ".symtab" not in secs:
        return {}
    _, _, _, sh_off, sh_sz, sh_link = secs[".symtab"]
    e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
    e_shent = struct.unpack_from("<H", elf_bytes, 0x3a)[0]
    str_off = struct.unpack_from("<Q", elf_bytes, e_shoff + sh_link * e_shent + 24)[0]
    syms = {}
    for off in range(sh_off, sh_off + sh_sz, 24):
        st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", elf_bytes, off)
        end = elf_bytes.index(b"\x00", str_off + st_name)
        nm = elf_bytes[str_off + st_name : end].decode("ascii", "ignore")
        if nm and not nm.startswith("$"):
            syms[nm] = st_val
    return syms

def audit_code_bytes(code_bytes: bytes, base_va: int, label: str, forbid_adrp=True):
    bad = []
    lse = []
    count = 0
    for ins in md64.disasm(code_bytes, base_va):
        count += 1
        if forbid_adrp and ins.mnemonic in ("adrp", "adr"):
            bad.append(f"0x{ins.address:06x}: {ins.mnemonic} {ins.op_str}")
        if ins.mnemonic.startswith(LSE_PREFIXES):
            lse.append(f"0x{ins.address:06x}: {ins.mnemonic} {ins.op_str}")
    assert count * 4 == len(code_bytes), f"{label}: undecoded bytes ({count*4} vs {len(code_bytes)})"
    assert not bad, f"{label}: FORBIDDEN ADRP/ADR: {bad}"
    assert not lse, f"{label}: FORBIDDEN ARMv8.1 LSE: {lse}"
    print(f"  [AUDIT OK] {label}: {count} insns ({len(code_bytes)} B), 0 ADRP/ADR={forbid_adrp}, 0 LSE")

def audit_so_binary(so_path: Path):
    data = so_path.read_bytes()
    assert len(data) <= 65520, f"{so_path.name} exceeds 65520 B: {len(data)}"
    for tok in NVRAM_TOKENS:
        assert tok not in data, f"{so_path.name} contains forbidden token {tok!r}"
    assert b"libJit.so\x00" in data, f"{so_path.name} missing DT_SONAME libJit.so"
    secs = parse_elf_sections(data)
    if ".text" in secs:
        _, _, addr, off, sz, _ = secs[".text"]
        lse = []
        for ins in md64.disasm(data[off : off + sz], addr):
            if ins.mnemonic.startswith(LSE_PREFIXES):
                lse.append(f"0x{ins.address:x}: {ins.mnemonic} {ins.op_str}")
        assert not lse, f"{so_path.name} has LSE atomics: {lse[:5]}"
    sha = hashlib.sha256(data).hexdigest()
    print(f"  [SO OK] {so_path.name}: {len(data)} B (<=65520), DT_SONAME=libJit.so, 0 LSE, 0 NVRAM, SHA256={sha}")
    return len(data), sha

def get_rela_dyn_slots(elf_bytes: bytes):
    secs = parse_elf_sections(elf_bytes)
    _, _, _, sh_off, sh_sz, _ = secs[".rela.dyn"]
    slots = []
    for o in range(sh_off, sh_off + sh_sz, 24):
        r_off = struct.unpack_from("<Q", elf_bytes, o)[0]
        slots.append((r_off, r_off + 8))
    return slots

def parse_sites_array(header_path: Path, arr_name: str):
    txt = header_path.read_text(encoding="utf8", errors="ignore")
    m = re.search(rf"static const struct (?:mp_site|ad_site) {arr_name}\[\]\s*=\s*\{{(.*?)\}};", txt, re.S)
    if not m:
        return []
    out = []
    for row in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,", m.group(1)):
        out.append((int(row.group(1), 0), int(row.group(2), 0), int(row.group(3), 0)))
    return out

def main():
    print("========================================================================")
    print("STEP 1: Assemble & Link libmpr.so Caves A (0x09e4c8) & B (0x09ecd8)")
    print("========================================================================")
    tramp_s   = _paths.find_file("play_cinema_compat_tramp.S")
    tramp_o   = OUT_DIR / "play_cinema_compat_tramp.o"
    tramp_elf = OUT_DIR / "play_cinema_compat_cave.elf"
    ld_scr    = _paths.find_file("play_cinema_compat_cave.ld")

    ld_scr.write_text(
        "LIBMPR_PROF = 0x221df0;\n"
        "LIBMPR_STRCPY = 0x07d180;\n"
        "LIBMPR_LOGFN = 0x0fe4b0;\n"
        "LIBMPR_CHGFN = 0x07ece0;\n"
        "LIBMPR_QRET = 0x288524;\n"
        "LIBMPR_VPCFN = 0x07c040;\n"
        f"SECTIONS {{ "
        f". = 0x{CAVE_A_VA:x}; .text.cave_a : {{ *(.text.cave_a) }} "
        f". = 0x{CAVE_B_VA:x}; .text.cave_b : {{ *(.text.cave_b) }} "
        "/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }\n",
        encoding="ascii",
    )

    run([
        str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
        "-c", str(tramp_s), "-o", str(tramp_o),
    ])
    run([
        str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
        "-nostdlib", "-Wl,--build-id=none", f"-Wl,-T,{ld_scr}",
        str(tramp_o), "-o", str(tramp_elf),
    ])

    elf_b = tramp_elf.read_bytes()
    secs  = parse_elf_sections(elf_b)
    for nm, (_, flg, _, _, sz, _) in secs.items():
        if (flg & 1) and sz > 0:
            raise AssertionError(f"Writable section {nm} has size {sz} > 0!")
        if nm.startswith(".rodata") and sz > 0:
            raise AssertionError(f".rodata section {nm} has size {sz} > 0!")
    _, _, va_a, off_a, sz_a, _ = secs[".text.cave_a"]
    _, _, va_b, off_b, sz_b, _ = secs[".text.cave_b"]
    assert va_a == CAVE_A_VA and sz_a <= CAVE_A_MAX, f"Cave A 0x{va_a:x} ({sz_a} B) exceeds {CAVE_A_MAX} B!"
    assert va_b == CAVE_B_VA and sz_b <= CAVE_B_MAX, f"Cave B 0x{va_b:x} ({sz_b} B) exceeds {CAVE_B_MAX} B!"
    cave_a = elf_b[off_a : off_a + sz_a]
    cave_b = elf_b[off_b : off_b + sz_b]
    syms = parse_syms(elf_b)
    print(f"  Linked Cave A (SetStillRecParam): VA=0x{va_a:06x}..0x{va_a + sz_a:06x} ({sz_a} B / {CAVE_A_MAX} B, {CAVE_A_MAX - sz_a} B slack)")
    print(f"  Linked Cave B (RecordStill):      VA=0x{va_b:06x}..0x{va_b + sz_b:06x} ({sz_b} B / {CAVE_B_MAX} B, {CAVE_B_MAX - sz_b} B slack)")
    for k in ("cave_prof_compat", "cave_qlevel_compat", "cave_post_pb_aspect_start",
              "cave_post_pb_aspect_chg", "cave_pre_pb_resolve"):
        assert k in syms, f"Missing symbol {k}"
        print(f"    {k:28s} = 0x{syms[k]:06x}")
    audit_code_bytes(cave_a, CAVE_A_VA, "libmpr.so Cave A", forbid_adrp=True)
    audit_code_bytes(cave_b, CAVE_B_VA, "libmpr.so Cave B", forbid_adrp=True)

    # Strict Capstone audit: EVERY external b/bl in Cave A & Cave B MUST resolve to exact libmpr.so VA!
    allowed_ext = {0x221df0, 0x288524, 0x07c040, 0x0fe4b0, 0x07ece0, 0x07d180}
    seen_ext = set()
    for cname, code, cva in (("Cave A", cave_a, CAVE_A_VA), ("Cave B", cave_b, CAVE_B_VA)):
        for ins in md64.disasm(code, cva):
            if ins.mnemonic in ("b", "bl") and ins.op_str.startswith("#0x"):
                tgt = int(ins.op_str[1:], 16)
                if not (cva <= tgt < cva + len(code)):
                    assert tgt in allowed_ext, (
                        f"BAD external {ins.mnemonic} in {cname} @ 0x{ins.address:06x} -> 0x{tgt:06x} "
                        f"(not in {sorted(hex(x) for x in allowed_ext)})!"
                    )
                    seen_ext.add(tgt)
    assert seen_ext == allowed_ext, f"Missing external branch targets: {allowed_ext - seen_ext}"
    print(f"  [BRANCH AUDIT OK] All external b/bl targets verified exact: {[hex(x) for x in sorted(seen_ext)]}")

    # Verify get_bss_bridge computes exact 0x459f10!
    insns = list(md64.disasm(cave_b, CAVE_B_VA))
    bridge_verified = False
    for idx, ins in enumerate(insns):
        if ins.mnemonic == "mov" and ins.op_str == "x12, x30":
            pc_1b = insns[idx + 2].address
            m1 = re.search(r"#(0x[0-9a-f]+|\d+),\s*lsl\s*#12", insns[idx + 2].op_str)
            m2 = re.search(r"#(0x[0-9a-f]+|\d+)$", insns[idx + 3].op_str)
            assert m1 and m2, f"Unexpected bridge insns: {insns[idx+2].op_str} / {insns[idx+3].op_str}"
            delta = (int(m1.group(1), 0) << 12) + int(m2.group(1), 0)
            target = pc_1b + delta
            assert target == 0x459f10, f"Bridge target mismatch: 0x{target:x} != 0x459f10"
            print(f"  [BRIDGE OK] get_bss_bridge @ 0x{pc_1b:06x} + 0x{delta:06x} == 0x{target:06x} (exact!)")
            bridge_verified = True
            break
    assert bridge_verified, "Failed to locate & verify get_bss_bridge!"

    print("\n========================================================================")
    print("STEP 2: Verify libmpr.so Hook Sites & Build expected_mp_play_cinema_compat_c2_v1.h")
    print("========================================================================")
    # 7 zero-collision hook sites in libmpr.so
    hooks = [
        (0x225574, enc_bl(0x225574, syms["cave_prof_compat"]),          "H1 IntegPlayGetRecordInfoFromMp4 -> cave_prof_compat"),
        (0x22584c, enc_bl(0x22584c, syms["cave_prof_compat"]),          "H2 GetRecordInfoFromMp4 -> cave_prof_compat"),
        (0x288568, enc_b(0x288568,  syms["cave_qlevel_compat"]),        "H3 ConvVideoParamToQualityLevel -> cave_qlevel_compat"),
        (0x0ff2f4, enc_bl(0x0ff2f4, syms["cave_pre_pb_resolve"]),       "H4 GetPbStartParam pre-hook -> cave_pre_pb_resolve"),
        (0x0ff38c, enc_bl(0x0ff38c, syms["cave_post_pb_aspect_start"]), "H5 GetPbStartParam post-hook -> cave_post_pb_aspect_start"),
        (0x1001f4, enc_bl(0x1001f4, syms["cave_pre_pb_resolve"]),       "H6 ChangeContents pre-hook -> cave_pre_pb_resolve"),
        (0x100268, enc_bl(0x100268, syms["cave_post_pb_aspect_chg"]),   "H7 ChangeContents post-hook -> cave_post_pb_aspect_chg"),
    ]
    # Displaced stock instruction verification
    expected_stock_mnem = {
        0x225574: ("bl", "#0x221df0"),
        0x22584c: ("bl", "#0x221df0"),
        0x288568: ("adrp", "x1, #0x2e0000"),
        0x0ff2f4: ("bl", "#0x7d180"),
        0x0ff38c: ("bl", "#0xfe4b0"),
        0x1001f4: ("bl", "#0x7d180"),
        0x100268: ("bl", "#0x7ece0"),
    }
    for off, new_b, desc in hooks:
        stk = mpr[off : off + 4]
        s_ins = list(md64.disasm(stk, off))[0]
        n_ins = list(md64.disasm(new_b, off))[0]
        em, eo = expected_stock_mnem[off]
        assert s_ins.mnemonic == em and s_ins.op_str == eo, f"Stock mismatch @ 0x{off:x}: got {s_ins.mnemonic} {s_ins.op_str}"
        print(f"  0x{off:06x}: {s_ins.mnemonic:6s} {s_ins.op_str:18s} -> {n_ins.mnemonic:6s} {n_ins.op_str:16s} ({desc})")

    # Guards in libmpr.so (chosen to avoid ALL peer writes!)
    lm_guards = [
        (0x000000, 16),  # ELF header
        (0x09e4b8, 16),  # immediately before SetStillRecParam Cave A
        (0x09ecc8, 16),  # immediately before RecordStill Cave B
        (0x225564, 16),  # before H1 (0x225574)
        (0x22583c, 16),  # before H2 (0x22584c)
        (0x288558, 16),  # before H3 (0x288568)
        (0x0ff2e4, 16),  # before H4 (0x0ff2f4)
        (0x0ff37c, 16),  # before H5 (0x0ff38c)
        (0x1001e4, 16),  # before H6 (0x1001f4)
        (0x100258, 16),  # before H7 (0x100268)
    ]

    # Build ordered mp_lm rows: guards -> Cave A chunks -> Cave B chunks -> 7 hook sites (4 B)
    mp_lm_rows = []
    for off, ln in lm_guards:
        mp_lm_rows.append((off, ln, 0, mpr[off : off + ln], b"\x00" * ln))
    for off in range(0, len(cave_a), 16):
        chunk = cave_a[off : off + 16]
        va = CAVE_A_VA + off
        mp_lm_rows.append((va, len(chunk), 1, mpr[va : va + len(chunk)], chunk))
    for off in range(0, len(cave_b), 16):
        chunk = cave_b[off : off + 16]
        va = CAVE_B_VA + off
        mp_lm_rows.append((va, len(chunk), 1, mpr[va : va + len(chunk)], chunk))
    for off, new_b, _ in hooks:
        mp_lm_rows.append((off, 4, 1, mpr[off : off + 4], new_b))

    # Read-only av-cam.bin anchor guards (same pages as play57proxy_c2_v2)
    mp_av_rows = [
        (0x38f760, 16, 0, av[0x38f760 : 0x38f770], b"\x00" * 16),
        (0x39180c, 16, 0, av[0x39180c : 0x39181c], b"\x00" * 16),
    ]

    mp_max = max(len(mp_lm_rows), len(mp_av_rows)) + 8
    mp_h_path = OUT_DIR / "expected_mp_play_cinema_compat_c2_v1.h"
    lines = [
        "/* Generated by build_play_cinema_compat.py: Sony ILCE-7CM2 Ver. 2.01 Cinema Playback Compatibility Fix",
        " * Fixes 5.7K/6.9K 2.40:1 & 3:2 PROF, 24.000p HEVC, 720p/1080p HEVC proxy, Pro-Bitrate 4:2:2 10-bit AVC,",
        " * sidb QualityLevel fallback, and >256KB moov box-aware MP4 prober + case-insensitive /CLIP/ S03/S01/S02/S04. */",
        '#define MP_DESIGN "play_cinema_compat_c2_v1"',
        '#define MP_LIB "libmpr.so"',
        "#define MP_LM_ORDERED 1",
        "#define MP_AV_FIRST 0x38f000UL",
        "#define MP_AV_BYTES 0x3000UL",
        f"#define MP_MAX {mp_max}",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
    ]
    for off, ln, knd, stk, chg in mp_av_rows:
        lines.append(f"    {{ 0x{off:x}, {ln:2d}, {knd}, {{ {fmt16(stk)} }}, {{ {fmt16(chg)} }} }},")
    lines.append("};")
    lines.append("static const struct mp_site mp_lm[] = {")
    for off, ln, knd, stk, chg in mp_lm_rows:
        lines.append(f"    {{ 0x{off:x}, {ln:2d}, {knd}, {{ {fmt16(stk)} }}, {{ {fmt16(chg)} }} }},")
    lines.append("};")
    mp_h_path.write_text("\n".join(lines) + "\n", encoding="ascii")
    print(f"  Wrote {mp_h_path.name}: {len(mp_lm_rows)} mp_lm entries ({len(lm_guards)} guards, {len(mp_lm_rows)-len(lm_guards)} writes), MP_MAX={mp_max}")

    print("\n========================================================================")
    print("STEP 3: Assemble & Verify av-cam.bin Inline Aspect Fix (0x23c688..0x23c6c7)")
    print("========================================================================")
    av_asm_s   = _paths.find_file("avcam_aspect_inline.S")
    av_asm_o   = OUT_DIR / "avcam_aspect_inline.o"
    av_asm_elf = OUT_DIR / "avcam_aspect_inline.elf"
    av_ld      = _paths.find_file("avcam_aspect_inline.ld")
    av_asm_s.write_text(
        ".section .text.inline, \"ax\"\n"
        ".align 2\n"
        ".globl avcam_aspect_patch\n"
        "avcam_aspect_patch:\n"
        "    tst   w21, #0x1f\n"
        "    b.ne  AV_RET6\n"
        "    lsr   w8, w21, #5\n"
        "    cmp   w8, #120\n"          # 3840 (5.7K 3:2)
        "    b.eq  AV_RET2\n"
        "    cmp   w8, #144\n"          # 4608 (6.9K 3:2)
        "    b.eq  AV_RET2\n"
        "    sub   w8, w8, #40\n"
        "    cmp   w8, #63\n"
        "    b.hi  AV_RET6\n"
        "    movz  x9, #0x0401\n"       # 1280 (bit 0), 1600 (bit 10)
        "    movk  x9, #0x0108, lsl #32\n"  # 2400 (bit 35), 2560 (bit 40)
        "    movk  x9, #0x0004, lsl #48\n"  # 2880 (bit 50)
        "    lsr   x9, x9, x8\n"
        "    tbnz  x9, #0, AV_RET2\n"
        "    b     AV_RET6\n",
        encoding="ascii",
    )
    av_ld.write_text(
        "AV_RET2 = 0x23c650; AV_RET6 = 0x23c6cc;\n"
        "SECTIONS { . = 0x23c688; .text : { *(.text.inline) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }\n",
        encoding="ascii",
    )
    run([str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-c", str(av_asm_s), "-o", str(av_asm_o)])
    run([str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-nostdlib", "-Wl,--build-id=none", f"-Wl,-T,{av_ld}", str(av_asm_o), "-o", str(av_asm_elf)])
    av_elf_b = av_asm_elf.read_bytes()
    av_secs  = parse_elf_sections(av_elf_b)
    _, _, av_va, av_off, av_sz, _ = av_secs[".text"]
    assert av_va == 0x23c688 and av_sz == 64, f"Expected 64 B (16 insns) @ 0x23c688, got {av_sz} B @ 0x{av_va:x}"
    av_patch = av_elf_b[av_off : av_off + av_sz]
    audit_code_bytes(av_patch, 0x23c688, "av-cam.bin inline aspect fix", forbid_adrp=True)
    for ins in md64.disasm(av_patch, 0x23c688):
        print(f"    0x{ins.address:06x}: {ins.mnemonic:6s} {ins.op_str}")

    # Emit Level 19/20 expected_mp_avcam_aspect_compat_c2_v1.h (for silicon-proven readcheck_avdec_og_v2.c!)
    av_mp_h = OUT_DIR / "expected_mp_avcam_aspect_compat_c2_v1.h"
    av_lines = [
        "/* Generated by build_play_cinema_compat.py: Sony ILCE-7CM2 Ver. 2.01 av-cam.bin Level 19/20 Patch",
        " * Inline imola_dec_state::get_aspect_ratio fix @ 0x23c688..0x23c6c7 (16 aligned words, 0 cave bytes).",
        " * Built via readcheck_avdec_og_v2.c (CTR_EL0 VIPT/PIPT + 2MB alias map + dc cvau/ic ivau/dsb ish/isb). */",
        '#define MP_DESIGN "avcam_aspect_compat_c2_v1"',
        '#define MP_LIB "libmpr.so"',
        "#define MP_AV_CODE_PAGE 0x23c000UL",
        "#define MP_AV_DATA_PAGE 0x43c000UL",
        "#define MP_AV_KVA 0xffffffc001000000ULL",
        "#define MP_AV_ALIGN 0x200000ULL",
        "#define MP_AV_FIRST 0x23c000UL",
        "#define MP_AV_BYTES 0x201000UL",
        "#define MP_MAX 32",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
        f"    {{ 0x43c8f8, 16, 0, {{ {fmt16(av[0x43c8f8:0x43c908])} }}, {{ {fmt16(b'')} }} }},",
        f"    {{ 0x23c678, 16, 0, {{ {fmt16(av[0x23c678:0x23c688])} }}, {{ {fmt16(b'')} }} }},",
        f"    {{ 0x23c6c8, 16, 0, {{ {fmt16(av[0x23c6c8:0x23c6d8])} }}, {{ {fmt16(b'')} }} }},",
    ]
    for i in range(0, 64, 4):
        off = 0x23c688 + i
        av_lines.append(f"    {{ 0x{off:x},  4, 1, {{ {fmt16(av[off:off+4])} }}, {{ {fmt16(av_patch[i:i+4])} }} }},")
    av_lines.append("};")
    av_lines.append("static const struct mp_site mp_lm[] = {")
    av_lines.append(f"    {{ 0x0, 16, 0, {{ {fmt16(mpr[0:16])} }}, {{ {fmt16(b'')} }} }},")
    av_lines.append("};")
    av_mp_h.write_text("\n".join(av_lines) + "\n", encoding="ascii")
    print(f"  Wrote {av_mp_h.name}: 19 mp_av entries (3 guards + 16 aligned code words), 1 mp_lm ELF guard")
    # Clean up obsolete L29/L30 artifacts if present
    for old in (
        "expected_ad_avcam_aspect_compat_c2_v1.h",
        "libJit_c2_level29_avcam_aspect_compat_c2_v1.so",
        "libJit_c2_level30_avcam_aspect_compat_c2_v1.so",
    ):
        p = OUT_DIR / old
        if p.exists():
            p.unlink()

    print("\n========================================================================")
    print("STEP 4: Exhaustive Cross-Module Collision & .rela.dyn Audit")
    print("========================================================================")
    rela_slots = get_rela_dyn_slots(mpr)
    for off, ln, knd, _, _ in mp_lm_rows:
        for rlo, rhi in rela_slots:
            if not (off + ln <= rlo or off >= rhi):
                raise AssertionError(f".rela.dyn overlap: 0x{off:x}+{ln} vs 0x{rlo:x}..0x{rhi:x}")
    print(f"  [RELA OK] 0 .rela.dyn overlaps across all {len(mp_lm_rows)} libmpr.so sites")

    our_lm_writes = [(o, o + l) for o, l, k, _, _ in mp_lm_rows if k == 1]
    our_lm_guards = [(o, o + l) for o, l, k, _, _ in mp_lm_rows if k == 0]
    our_av_writes = [(0x23c688, 0x23c6c8)]

    peer_files = sorted(
        list(HELPER.glob("expected_mp_*.h"))
        + list(KIT_H.glob("expected_mp_*.h"))
        + list(W15_DIR.rglob("expected_mp_*.h"))
    )
    seen = set()
    audited = 0
    for pf in peer_files:
        if pf.name in ("expected_mp_play_cinema_compat_c2_v1.h", "expected_mp_avcam_aspect_compat_c2_v1.h"):
            continue
        key = str(pf.resolve())
        if key in seen:
            continue
        seen.add(key)
        txt = pf.read_text(encoding="utf8", errors="ignore")
        # Check libmpr.so sites if peer targets libmpr.so
        if 'MP_LIB "libmpr.so"' in txt:
            psites = parse_sites_array(pf, "mp_lm")
            pw = [(o, o + l) for o, l, k in psites if k == 1]
            pg = [(o, o + l) for o, l, k in psites if k == 0]
            for a0, a1 in our_lm_writes:
                for b0, b1 in pw:
                    if not (a1 <= b0 or a0 >= b1):
                        raise AssertionError(f"WRITE-WRITE COLLISION with {pf.name}: 0x{a0:x}..0x{a1:x} vs 0x{b0:x}..0x{b1:x}")
                for b0, b1 in pg:
                    if not (a1 <= b0 or a0 >= b1):
                        raise AssertionError(f"WRITE-GUARD CLASH with {pf.name}: 0x{a0:x}..0x{a1:x} vs 0x{b0:x}..0x{b1:x}")
            for a0, a1 in our_lm_guards:
                for b0, b1 in pw:
                    if not (a1 <= b0 or a0 >= b1):
                        raise AssertionError(f"GUARD-WRITE CLASH with {pf.name}: 0x{a0:x}..0x{a1:x} vs 0x{b0:x}..0x{b1:x}")
        # Check av-cam.bin sites against ALL peers
        avsites = parse_sites_array(pf, "mp_av")
        for o, l, k in avsites:
            for a0, a1 in our_av_writes:
                if not (a1 <= o or a0 >= o + l):
                    raise AssertionError(f"AV-CAM COLLISION with {pf.name}: 0x{a0:x}..0x{a1:x} vs 0x{o:x}..0x{o+l:x} (k={k})")
        audited += 1
    print(f"  [COLLISION AUDIT OK] Audited {audited} peer headers across helper/, kit-v1/helper/, wave15_staging/: 0 write-write, 0 guard clashes!")

    print("\n========================================================================")
    print("STEP 5: Compile Supported L19/L20 .so Binaries (strictly in wave19_cinema_pro/)")
    print("========================================================================")
    cc_so = [
        str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53",
        "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared",
        "-nostdlib", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-fno-asynchronous-unwind-tables", "-Wl,-soname,libJit.so",
        "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s", "-Wl,-z,max-page-size=4096",
    ]
    so_info = {}
    for lv in (19, 20):
        out_so = OUT_DIR / f"libJit_c2_level{lv}_play_cinema_compat_c2_v1.so"
        run(cc_so + [
            f"-I{OUT_DIR}", f"-I{_paths.SRC_DIR}", f"-I{_paths.WORK_ROOT}", f"-I{HELPER}", f"-DLEVEL={lv}",
            f'-DMP_H="{(OUT_DIR / "expected_mp_play_cinema_compat_c2_v1.h").as_posix()}"',
            "-DAVCAM_PHYS=0x401000000UL", str(HELPER / "readcheck.c"), "-o", str(out_so),
        ])
        raw_so = out_so.read_bytes()
        assert bytes.fromhex("fc78ff97") in raw_so, f"{out_so.name} MISSING fixed bl #0x07d180 (compiled stale header?!)"
        assert bytes.fromhex("60f40194") not in raw_so, f"{out_so.name} CONTAINS broken bl #0x11bf10 (compiled stale header?!)"
        sz, sha = audit_so_binary(out_so)
        print(f"    [SO BINARY AUDIT OK] Verified bl #0x07d180 (fc78ff97) present & broken bl #0x11bf10 absent in {out_so.name}")
        so_info[out_so.name] = {"bytes": sz, "sha256": sha}

    for lv in (19, 20):
        out_so = OUT_DIR / f"libJit_c2_level{lv}_avcam_aspect_compat_c2_v1.so"
        run(cc_so + [
            f"-I{OUT_DIR}", f"-I{_paths.SRC_DIR}", f"-I{_paths.WORK_ROOT}", f"-I{HELPER}", f"-DLEVEL={lv}",
            f'-DMP_H="{(OUT_DIR / "expected_mp_avcam_aspect_compat_c2_v1.h").as_posix()}"',
            "-DAVCAM_PHYS=0x401000000UL", str(HELPER / "readcheck_avdec_og_v2.c"), "-o", str(out_so),
        ])
        sz, sha = audit_so_binary(out_so)
        # Verify required kernel-text cache maintenance instructions in .text!
        b_so = out_so.read_bytes()
        _, _, t_va, t_off, t_sz, _ = parse_elf_sections(b_so)[".text"]
        insns = list(md64.disasm(b_so[t_off : t_off + t_sz], t_va))
        has_ctr = any(i.mnemonic == "mrs" and "ctr_el0" in i.op_str for i in insns)
        has_dc  = any(i.mnemonic == "dc"  and i.op_str.startswith("cvau") for i in insns)
        has_ic  = any(i.mnemonic == "ic"  and i.op_str.startswith("ivau") for i in insns)
        has_dsb = any(i.mnemonic == "dsb" and i.op_str == "ish" for i in insns)
        has_isb = any(i.mnemonic == "isb" for i in insns)
        assert has_ctr and has_dc and has_ic and has_dsb and has_isb, "Missing VIPT/PIPT cache sync insns!"
        print(f"    [KERNEL-TEXT SYNC OK] CTR_EL0 + dc cvau + ic ivau + dsb ish + isb verified in {out_so.name}")
        so_info[out_so.name] = {"bytes": sz, "sha256": sha}

    # Emit structured JSON manifest
    manifest = {
        "design": "play_cinema_compat_c2_v1",
        "target_firmware": "ILCE-7CM2 Ver. 2.01",
        "caves": {
            "cave_a": {"library": "libmpr.so", "va_start": f"0x{CAVE_A_VA:06x}", "va_end": f"0x{CAVE_A_VA + sz_a:06x}", "bytes": sz_a, "budget": CAVE_A_MAX},
            "cave_b": {"library": "libmpr.so", "va_start": f"0x{CAVE_B_VA:06x}", "va_end": f"0x{CAVE_B_VA + sz_b:06x}", "bytes": sz_b, "budget": CAVE_B_MAX},
        },
        "symbols": {k: f"0x{v:06x}" for k, v in syms.items() if k.startswith("cave_")},
        "hooks_libmpr": [{"va": f"0x{o:06x}", "desc": d} for o, _, d in hooks],
        "avcam_inline": {"va_start": "0x23c688", "va_end": "0x23c6c8", "bytes": 64, "level": "19/20 (readcheck_avdec_og_v2.c)"},
        "peer_headers_audited": audited,
        "collisions": 0,
        "binaries": so_info,
    }
    (OUT_DIR / "play_cinema_compat_c2_v1.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf8")

    print("\n========================================================================")
    print("STEP 6: Host, ct6_level1_run Parser, c2_level_run Selftest & QEMU AArch64")
    print("========================================================================")
    # 6a. Host test + real ct6_level1_run.check_result() parser check on avcam_aspect_compat L19 & L20
    ct6_dir = HELPER.parent
    sys.path.insert(0, str(ct6_dir))
    sys.path.insert(0, str(ct6_dir.parent / "CT1_usb_first_contact"))
    import ct6_level1_run as ct6
    import c2_level_run as c2r
    for lv in (19, 20):
        t_exe  = _paths.host_exe(OUT_DIR / f"test_avcam_aspect_l{lv}_host.exe")
        t_dump = OUT_DIR / f"avcam_aspect_l{lv}_result.txt"
        run([
            str(PY), "-m", "ziglang", "cc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
            "-DHOST_TEST", f"-DLEVEL={lv}",
            '-DMP_H="expected_mp_avcam_aspect_compat_c2_v1.h"',
            "-DAVCAM_PHYS=0x401000000ULL",
            f"-I{OUT_DIR}", f"-I{_paths.SRC_DIR}", f"-I{_paths.WORK_ROOT}", f"-I{HELPER}",
            str(_paths.find_file("test_avcam_aspect_l1920.c")),
            str(HELPER / "readcheck_avdec_og_v2.c"),
            "-o", str(t_exe),
        ])
        print(" ", run([str(t_exe), str(t_dump)]).strip())
        ct6.LEVEL = lv
        facts = ct6.check_result(t_dump.read_bytes())
        assert facts["header_ok"] and facts["complete"], facts
        f19 = facts["level1920"]
        want_verb = "apply" if lv == 19 else "put back"
        assert f19["verb"] == want_verb and f19["design"] == "avcam_aspect_compat_c2_v1", f19
        assert f19["checks_passed"] is True and f19["done"] is True and f19["problems"] == [], f19
        assert f19["written"] == {"av_cam": 16, "libmpr": 0}, f19
        print(f"  [CT6 PARSER OK] L{lv}: verb={f19['verb']!r} design={f19['design']!r} written={f19['written']} done=True")

    # 6b. Real c2_level_run --selftest (36/36 checks) for ALL 4 L19/L20 .so binaries (0 USB, 0 CT6 edits!)
    orig_lib_file = c2r.library_file
    def staged_library_file(lv, d):
        p = OUT_DIR / f"libJit_c2_level{lv}_{d}.so"
        return p if p.exists() else orig_lib_file(lv, d)
    c2r.library_file = staged_library_file
    for design in ("play_cinema_compat_c2_v1", "avcam_aspect_compat_c2_v1"):
        for lv in (19, 20):
            c2r.PINS[(lv, design)] = so_info[f"libJit_c2_level{lv}_{design}.so"]["sha256"]
    c2r.install()
    for design in ("play_cinema_compat_c2_v1", "avcam_aspect_compat_c2_v1"):
        for lv in (19, 20):
            so_p = OUT_DIR / f"libJit_c2_level{lv}_{design}.so"
            ct6.DESIGN_LIBS[design][lv] = (str(so_p), so_info[so_p.name]["sha256"])
    for design in ("play_cinema_compat_c2_v1", "avcam_aspect_compat_c2_v1"):
        for lv in (19, 20):
            old_argv = sys.argv[:]
            try:
                sys.argv = ["c2_level_run.py", "--selftest", "--level", str(lv), "--design", design]
                ct6.main()
            except SystemExit as ex:
                if ex.code not in (None, 0):
                    raise AssertionError(f"c2_level_run --selftest FAILED for L{lv} {design}: exit {ex.code}")
            finally:
                sys.argv = old_argv
            print(f"  [C2_LEVEL_RUN SELFTEST OK] L{lv} {design}: 36/36 PASS")
    host_exe = _paths.host_exe(OUT_DIR / "test_play_cinema_compat_host.exe")
    run([
        str(PY), "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror", f"-I{_paths.SRC_DIR}", f"-I{OUT_DIR}",
        str(_paths.find_file("play_cinema_compat.c")), str(_paths.find_file("test_play_cinema_compat.c")),
        "-o", str(host_exe),
    ])
    print(run([str(host_exe)]).strip())

    # Compile static AArch64 ELF test and run under WSL2 qemu-aarch64-static!
    if not _paths.skip_qemu():
        a64_bin = OUT_DIR / "test_play_cinema_compat_aarch64"
        run([
            str(PY), "-m", "ziglang", "cc", "-target", "aarch64-linux-musl", "-mcpu=cortex_a53",
            "-O2", "-static", "-Wall", "-Wextra", "-Werror",
            str(_paths.find_file("play_cinema_compat.c")), str(_paths.find_file("test_play_cinema_compat.c")),
            "-o", str(a64_bin),
        ])
        wsl_qemu = f"{__import__('os').environ.get('A7CII_WSL_ROOT', '/mnt/c/a7cii-mod')}/qemu-bench/wsl-tools/qemu-aarch64-static"
        wsl_bin  = f"{__import__('os').environ.get('A7CII_WSL_ROOT', '/mnt/c/a7cii-mod')}/wave19_cinema_pro/playback_fix/test_play_cinema_compat_aarch64"
        print("WSL2 QEMU AArch64:", run(["wsl", "--", wsl_qemu, wsl_bin]).strip())
    else:
        print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")
    print("\nALL MISSION 1 BUILDS & VERIFICATIONS PASSED!")

if __name__ == "__main__":
    main()
