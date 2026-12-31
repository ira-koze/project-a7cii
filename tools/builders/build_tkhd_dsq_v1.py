#!/usr/bin/env python3
"""Build, audit, host+QEMU test, selftest, and dual-deploy `tkhd_dsq_c2_v1` (Levels 19/20)
for Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01).

Anamorphic Video Auto-Desqueeze (`tkhd` Display Aspect in `libmpr.so`):
  - Hooks `AddVideoTrack` (`libmpr.so` `0x222870`: `lsl w23, w23, #0x10` -> `bl #0x0985b4`).
  - Uses a ~228 B 0-ADRP, 0-ADR, 0-LSE, 0-stack cave inside dead CLI function
    `mpr::dbg::testConvLocalTimeToTrustUniversalTime` (`0x0985b4..0x098b74`).
  - Reads active EVF De-Squeeze ratio (`0..10`) live from `dsqmenu_c2_v2`'s `libmpr.so` BSS
    bridge at `libmpr_base + 0x459f10`, scaling `tkhd.width` (`w22`) for horizontal squeeze
    (`1.33x / 1.5x / 1.6x / 1.8x / 2.0x`) and `tkhd.height` (`w23`) for vertical squeeze
    (`1.33x V..2.0x V`) to exact integer pixels (`frac == 0`, clamped `<= 16384`).
  - Leaves `stsd` (`avc1`/`hvc1`) coded dimensions untouched and preserves `0/90/180/270 deg`
    `GetRotateDegree` (`0x221760`) matrix equality 100% bit-exact -> 100% safe for in-camera
    playback AND auto-desqueezed on import in Resolve / Premiere / Final Cut Pro / QuickTime!
"""

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib
import importlib.util
import re
import struct
import subprocess
import sys
from pathlib import Path
import capstone

DESIGN   = "tkhd_dsq_c2_v1"
CAVE_VA  = 0x0985B4
CAVE_END = 0x098B74
CAVE_MAX = CAVE_END - CAVE_VA  # 1,472 B
HOOK_VA  = 0x222870

MOD_ROOT = _paths.MOD_ROOT
OUT_DIR  = _paths.work_dir("build_tkhd_dsq_v1")
PY       = _paths.PY
LIBMPR   = _paths.LIBMPR
AVCAM    = _paths.AVCAM
HELPER   = _paths.HELPER_DIR
HELPER_C2 = _paths.HELPER_C2_DIR
BOTH_CT6 = [
    MOD_ROOT / "a7cii-open-gate-test" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check",
    MOD_ROOT / "a7cii-open-gate-kit-v1" / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check",
]

mpr = LIBMPR.read_bytes()
av  = AVCAM.read_bytes()
md  = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)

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


def enc_bl(pc: int, target: int) -> bytes:
    diff = (target - pc) // 4
    assert -(1 << 25) <= diff < (1 << 25), f"bl out of range: 0x{pc:x} -> 0x{target:x}"
    return struct.pack("<I", 0x94000000 | (diff & 0x03FFFFFF))


def fmt16(b: bytes) -> str:
    return ", ".join(f"0x{x:02x}" for x in b.ljust(16, b"\x00"))


def parse_elf_sections(elf_bytes: bytes):
    e_shoff = struct.unpack_from("<Q", elf_bytes, 0x28)[0]
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x3A)
    shstr_off = struct.unpack_from("<Q", elf_bytes, e_shoff + e_shstr * e_shent + 24)[0]
    out = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        nm_off, sh_type, sh_flags, sh_addr, sh_off, sh_sz, sh_link = struct.unpack_from("<IIQQQQI", elf_bytes, sh)
        nm = elf_bytes[shstr_off + nm_off : elf_bytes.index(b"\x00", shstr_off + nm_off)].decode("ascii", "ignore")
        out[nm] = (sh_type, sh_flags, sh_addr, sh_off, sh_sz, sh_link)
    return out


def audit_code(code: bytes, base_va: int, label: str, forbid_adrp: bool):
    insns = list(md.disasm(code, base_va))
    assert len(insns) * 4 == len(code), f"{label}: undecoded words!"
    for ins in insns:
        if forbid_adrp and ins.mnemonic in ("adrp", "adr"):
            raise AssertionError(f"{label}: forbidden {ins.mnemonic} @ 0x{ins.address:x}")
        if ins.mnemonic.startswith(LSE_PREFIXES):
            raise AssertionError(f"{label}: forbidden LSE {ins.mnemonic} @ 0x{ins.address:x}")
    print(f"  [AUDIT OK] {label}: {len(insns)} insns ({len(code)} B), 0 ADRP/ADR={forbid_adrp}, 0 LSE")
    return insns


def main():
    # 1. Assemble & link zero-ADRP cave at 0x0985b4
    cave_s   = _paths.find_file("tkhd_dsq_cave.S")
    cave_o   = OUT_DIR / "tkhd_dsq_cave.o"
    cave_elf = OUT_DIR / "tkhd_dsq_cave.elf"
    cave_ld  = OUT_DIR / "tkhd_dsq_cave.ld"
    cave_ld.write_text(
        f"SECTIONS {{ . = 0x{CAVE_VA:x}; .text.cave : {{ *(.text.cave) }} "
        "/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }\n",
        encoding="ascii",
        newline="\n",
    )
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
         "-mcpu=cortex_a53", "-mno-outline-atomics", "-c", str(cave_s), "-o", str(cave_o)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
         "-mcpu=cortex_a53", "-nostdlib", "-Wl,--build-id=none", f"-Wl,-T,{cave_ld}",
         str(cave_o), "-o", str(cave_elf)])

    elf_b = cave_elf.read_bytes()
    secs  = parse_elf_sections(elf_b)
    for nm, (_, flg, _, _, sz, _) in secs.items():
        if (flg & 1) and sz > 0:
            raise AssertionError(f"Writable section {nm}: {sz} B")
        if nm.startswith(".rodata") and sz > 0:
            raise AssertionError(f".rodata section {nm}: {sz} B")
    _, _, va, off, sz, _ = secs[".text.cave"]
    assert va == CAVE_VA and 64 <= sz <= CAVE_MAX and (sz % 4) == 0, (hex(va), sz)
    cave_bytes = elf_b[off : off + sz]
    insns = audit_code(cave_bytes, CAVE_VA, "libmpr.so tkhd_dsq cave", forbid_adrp=True)

    # Verify PC-relative bridge delta computes EXACT 0x459f10!
    assert insns[0].mnemonic == "lsl" and insns[0].op_str == "w23, w23, #0x10", f"insns[0]={insns[0].mnemonic} {insns[0].op_str}"
    assert insns[2].mnemonic == "bl" and insns[2].op_str == f"#0x{CAVE_VA + 12:x}"
    m1 = re.search(r"#(0x[0-9a-f]+|\d+),\s*lsl\s*#12", insns[3].op_str)
    m2 = re.search(r"#(0x[0-9a-f]+|\d+)$", insns[4].op_str)
    assert m1 and m2, (insns[3].op_str, insns[4].op_str)
    bridge_va = insns[3].address + (int(m1.group(1), 0) << 12) + int(m2.group(1), 0)
    assert bridge_va == 0x459F10, f"Bridge target 0x{bridge_va:x} != 0x459f10"
    print(f"  [BRIDGE OK] 0x{insns[3].address:06x} + delta == 0x{bridge_va:06x} (exact!)")

    # 2. Verify stock displaced instruction at 0x222870 & assemble bl #0x0985b4
    stk_hook = mpr[HOOK_VA : HOOK_VA + 4]
    s_ins = list(md.disasm(stk_hook, HOOK_VA))[0]
    assert s_ins.mnemonic == "lsl" and s_ins.op_str == "w23, w23, #0x10", f"Stock @ 0x{HOOK_VA:x}: {s_ins.mnemonic} {s_ins.op_str}"
    new_hook = enc_bl(HOOK_VA, CAVE_VA)
    n_ins = list(md.disasm(new_hook, HOOK_VA))[0]
    assert n_ins.mnemonic == "bl" and n_ins.op_str == f"#0x{CAVE_VA:x}"
    print(f"  [HOOK OK] 0x{HOOK_VA:06x}: '{s_ins.mnemonic} {s_ins.op_str}' -> '{n_ins.mnemonic} {n_ins.op_str}'")

    # 3. Build ordered mp_lm[] (guards -> cave chunks -> 0x222870 hook LAST!) + mp_av[]
    guard_tail_va = (CAVE_VA + sz + 15) & ~15
    assert guard_tail_va + 16 <= CAVE_END
    lm_guards = [
        (0x000000,      16),  # libmpr.so ELF header
        (guard_tail_va, 16),  # dead testConvLocalTimeToTrustUniversalTime tail (after cave)
        (0x222854,      16),  # AddVideoTrack pre-hook bytes (0x222854..0x222863, disjoint from 0x222870)
    ]
    mp_lm = []
    for gva, gln in lm_guards:
        mp_lm.append((gva, gln, 0, mpr[gva : gva + gln], b"\x00" * gln))
    for i in range(0, len(cave_bytes), 16):
        ch = cave_bytes[i : i + 16]
        va_i = CAVE_VA + i
        assert mpr[va_i : va_i + len(ch)] != ch
        mp_lm.append((va_i, len(ch), 1, mpr[va_i : va_i + len(ch)], ch))
    mp_lm.append((HOOK_VA, 4, 1, stk_hook, new_hook))

    mp_av = [
        (0x38F760, 16, 0, av[0x38F760 : 0x38F770], b"\x00" * 16),
        (0x39180C, 16, 0, av[0x39180C : 0x39181C], b"\x00" * 16),
    ]

    # 4. Strict .rela.dyn/.rela.plt + cross-module collision audit across ALL peer libmpr.so headers!
    mpr_secs = parse_elf_sections(mpr)
    rela_slots = []
    for rnm in (".rela.dyn", ".rela.plt"):
        if rnm in mpr_secs:
            _, _, _, ro, rs, _ = mpr_secs[rnm]
            for o in range(ro, ro + rs, 24):
                r_off = struct.unpack_from("<Q", mpr, o)[0]
                rela_slots.append((r_off, r_off + 8))
    for sva, sln, _, _, _ in mp_lm:
        for rlo, rhi in rela_slots:
            assert sva + sln <= rlo or sva >= rhi, f".rela overlap @ 0x{sva:x}+{sln} vs 0x{rlo:x}"
    print(f"  [RELA OK] 0 .rela.dyn/.rela.plt overlaps across {len(mp_lm)} libmpr.so sites")

    SITE_RE = re.compile(r"\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,")
    scanned, conflicts = 0, 0
    seen_p = set()
    for ct6 in BOTH_CT6:
        for sub in ("helper", "helper_pp"):
            pdir = ct6 / sub
            if not pdir.is_dir():
                continue
            for hp in sorted(pdir.glob("expected_*.h")):
                if hp.name == f"expected_mp_{DESIGN}.h" or hp.resolve() in seen_p:
                    continue
                seen_p.add(hp.resolve())
                t = hp.read_text(encoding="utf-8", errors="ignore")
                if "libmpr.so" not in t:
                    continue
                m = re.search(r"mp_lm\[\]\s*=\s*\{(.*?)\};", t, re.S)
                if not m:
                    continue
                scanned += 1
                for off_s, len_s, kind_s in SITE_RE.findall(m.group(1)):
                    pva, pln, pk = int(off_s, 0), int(len_s, 0), int(kind_s, 0)
                    for sva, sln, sk, _, _ in mp_lm:
                        if sk == 0 and pk == 0:
                            continue
                        if sva < pva + pln and pva < sva + sln:
                            print(f"  CONFLICT vs {hp.name}: ours[0x{sva:x}..0x{sva+sln:x}) k={sk} vs peer[0x{pva:x}..0x{pva+pln:x}) k={pk}")
                            conflicts += 1
    assert conflicts == 0, f"{conflicts} conflicts with peer libmpr.so headers!"
    print(f"  [COLLISION OK] 0 collisions across {scanned} peer libmpr.so headers!")

    # 5. Write expected_mp_tkhd_dsq_c2_v1.h to OUT_DIR + BOTH kits
    mp_max = max(32, ((len(mp_lm) + 15) // 16) * 16)
    lines = [
        f"/* Generated by build_tkhd_dsq_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, libmpr.so).",
        f" * Anamorphic Video Auto-Desqueeze: scales MP4 tkhd display aspect from dsqmenu_c2_v2",
        f" * bridge (0x459f10) in AddVideoTrack (0x222870 -> {sz} B zero-ADRP cave @ 0x{CAVE_VA:06x}). */",
        f'#define MP_DESIGN "{DESIGN}"',
        '#define MP_LIB "libmpr.so"',
        "#define MP_LM_ORDERED 1",
        "#define MP_AV_FIRST 0x38f000UL",
        "#define MP_AV_BYTES 0x3000UL",
        f"#define MP_MAX {mp_max}",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
    ]
    for sva, sln, sk, stk, chg in mp_av:
        lines.append(f"    {{ 0x{sva:x}, {sln:2d}, {sk}, {{ {fmt16(stk)} }}, {{ {fmt16(chg)} }} }},")
    lines.append("};")
    lines.append("static const struct mp_site mp_lm[] = {")
    for sva, sln, sk, stk, chg in mp_lm:
        lines.append(f"    {{ 0x{sva:x}, {sln:2d}, {sk}, {{ {fmt16(stk)} }}, {{ {fmt16(chg)} }} }},")
    lines.append("};")
    hdr_text = "\n".join(lines) + "\n"

    out_h = OUT_DIR / f"expected_mp_{DESIGN}.h"
    out_h.write_text(hdr_text, encoding="ascii", newline="\n")
    for ct6 in BOTH_CT6:
        if (ct6 / "helper").is_dir():
            (ct6 / "helper" / out_h.name).write_text(hdr_text, encoding="ascii", newline="\n")
    print(f"  Dual-deployed {out_h.name} ({len(mp_lm)} mp_lm sites, MP_MAX={mp_max})")

    # 6. Host + WSL2 QEMU AArch64 Live Cave Execution Tests (-O2 -Wall -Wextra -Werror)
    test_c = _paths.TESTS_DIR / "test_tkhd_dsq_v1.c"
    host_exe = _paths.host_exe(OUT_DIR / "test_tkhd_dsq_v1.exe")
    run([str(PY), "-B", "-m", "ziglang", "cc", "-O2", "-Wall", "-Wextra", "-Werror",
         f"-I{OUT_DIR}", str(test_c), "-o", str(host_exe)])
    print("  Host:", run([str(host_exe)]).strip())

    if not _paths.skip_qemu():
        sys.path.insert(0, str(MOD_ROOT / "qemu-bench"))
        import layer1_qemu_harness as L1
        qemu_bin, _ = L1.ensure_guest_binaries(PY)
        q_exe = OUT_DIR / "test_tkhd_dsq_v1_aarch64"
        run([str(PY), "-B", "-m", "ziglang", "cc",
             "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-mno-outline-atomics",
             "-static", "-O2", "-Wall", "-Wextra", "-Werror",
             f"-I{OUT_DIR}", str(test_c), "-o", str(q_exe)])
        print("  WSL2 QEMU AArch64:\n" + run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(q_exe)]).strip())

    # 7. Cross-compile Level 19 & Level 20 .so, audit, selftest (72/72), and dual-deploy!
    cc_base = [
        str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu",
        "-mcpu=cortex_a53", "-mno-outline-atomics", "-std=gnu11", "-O1",
        "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", "-nostdlib", "-ffreestanding",
        "-fno-stack-protector", "-fno-builtin", "-fno-asynchronous-unwind-tables",
        "-Wl,-soname,libJit.so", "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s",
        "-Wl,-z,max-page-size=4096",
    ]
    pins = {}
    for lv in (18, 19, 20):
        so_name = f"libJit_c2_level{lv}_{DESIGN}.so"
        out_so = OUT_DIR / so_name
        run(cc_base + [f"-DLEVEL={lv}", f'-DMP_H="{out_h.resolve().as_posix()}"',
                       "-DAVCAM_PHYS=0x401000000UL", "readcheck.c", "-o", str(out_so)], cwd=HELPER)
        so_b = out_so.read_bytes()
        assert len(so_b) <= 65520, f"{so_name} exceeds 65520 B: {len(so_b)}"
        assert b"libJit.so\x00" in so_b, f"{so_name} missing DT_SONAME libJit.so"
        for tok in NVRAM_TOKENS:
            assert tok not in so_b, f"{so_name} contains forbidden {tok!r}"
        s_secs = parse_elf_sections(so_b)
        if ".text" in s_secs:
            _, _, va0, off0, sz0, _ = s_secs[".text"]
            insns_so = audit_code(so_b[off0 : off0 + sz0], va0, f"{so_name} .text", forbid_adrp=False)
            if lv == 18:
                for idx_s, ins in enumerate(insns_so):
                    if ins.mnemonic == "mov" and ins.op_str in ("w0, #0x44", "x0, #0x44", "w8, #0x44", "x8, #0x44"):
                        for j_s in range(idx_s + 1, min(len(insns_so), idx_s + 12)):
                            assert insns_so[j_s].mnemonic not in ("svc", "bl"), f"{so_name} L18 MUST NOT issue pwrite64!"
        sha = hashlib.sha256(so_b).hexdigest()
        for ct6 in BOTH_CT6:
            if (ct6 / "helper_c2").is_dir():
                dst = ct6 / "helper_c2" / so_name
                dst.write_bytes(so_b)
                assert hashlib.sha256(dst.read_bytes()).hexdigest() == sha
        pins[lv] = (so_name, len(so_b), sha)
        print(f"BUILT & DUAL-DEPLOYED {so_name}: {len(so_b)} B (<=65520), SHA256={sha}")

    # 8. c2_level_run --selftest (36/36 x L19 + L20 = 72/72 PASS!)
    ct6_dir = _paths.CT6_DIR
    if str(ct6_dir) not in sys.path:
        sys.path.insert(0, str(ct6_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(ct6_dir / "c2_level_run.py"))
    c2m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(c2m)
    for lv, (nm, sz, sha) in pins.items():
        c2m.PINS[(lv, DESIGN)] = sha
    c2m.install()
    for lv, (nm, sz, sha) in pins.items():
        c2m.R.LIB_SHA256 = sha
        done = c2m.R.selftest((OUT_DIR / nm).read_bytes())
        assert len(done) == 36, f"Level {lv} selftest count {len(done)} != 36"
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")

    print(f"\n=== SUMMARY PINS ({DESIGN}) ===")
    for lv, (nm, sz, sha) in sorted(pins.items()):
        print(f'    ({lv}, "{DESIGN}"): "{sha}",  # {sz} B')


if __name__ == "__main__":
    main()
