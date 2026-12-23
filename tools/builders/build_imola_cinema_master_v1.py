#!/usr/bin/env python3
"""
build_imola_cinema_master_v1.py — Clean-Room Builder for Wave 27 `imola_cinema_master_c2_v1`
                                  (`--imola-master`, Levels 19/20, 0 B CP footprint, 100% Wake-Heal safe).

Patches 17 aligned 32-bit words in Ver. 2.01 `av-cam.bin` (1 VIPT-aliased code site + 16 RC table data words):
  1. Code page `0x242000` (`imola_enc_param.cpp`):
     - `0x242794`: `mov w24, #2` (`f8031f32`) -> `mov w24, wzr` (`f8031f2a`)
       Sets `set_matrix_table = 0` -> SPU `SM_NONE` (100% flat 16x16 quantization in BOTH HEVC and AVC).
  2. Contiguous data region `0x3e2000..0x3e5000` (`0x3000 B`, Imola2 RC table @ `0x3e291c`, stride `0x118`):
     - AVC movie rows 0 & 2 + HEVC movie rows 18..23: `HevcSaoMode = 0`, `auto_dbf = 0`, `DbfAlpha = -6`, `DbfBeta = -6`.
     - Preserves `MinQp = -12`, S-Log3/HLG dynamic `aid_th` AQ, XAVC S-I native DBF-OFF, and HEIF stills (`rows 24..25`).
"""
from __future__ import annotations

import sys as _sys_p
from pathlib import Path as _Path_p
if str(_Path_p(__file__).resolve().parent) not in _sys_p.path:
    _sys_p.path.insert(0, str(_Path_p(__file__).resolve().parent))
import _paths  # noqa: E402
_paths.ensure_sys_paths()

import hashlib
import importlib.util
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import capstone as C

sys.dont_write_bytecode = True

OUT_ROOT    = _paths.work_dir("build_imola_cinema_master_v1")
OUT_C2      = OUT_ROOT / "helper_c2"
OUT_HELPER  = OUT_ROOT / "helper"
OUT_DESIGNS = OUT_ROOT / "designs"
MOD_ROOT    = _paths.MOD_ROOT

PY          = _paths.PY
DEV         = _paths.DEV_DIR
AVCAM_P     = _paths.AVCAM
SPU_P       = DEV / "nflasha15_unpacked" / "codec" / "vcd_firmware_imola2.bin"
LIBMPR_P    = _paths.LIBMPR

TEST_CT6    = _paths.CT6_DIR
KIT_CT6     = _paths.CT6_DIR

DESIGN           = "imola_cinema_master_c2_v1"
MP_AV_CODE_PAGE  = 0x242000
MP_AV_DATA_PAGE  = 0x3E2000
MP_AV_DATA_BYTES = 0x3000
MP_AV_KVA        = 0xFFFFFFC001000000
MP_AV_ALIGN      = 0x200000
RC_TBL_BASE      = 0x3E291C
RC_ROW_STRIDE    = 0x118

LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
NVRAM_TOKENS = (b"Backup_write", b"backup_write", b"LICENSE_" + b"TYPE", b"/dev/nflash", b"mtdblock")


def run(cmd, cwd=None):
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    print("+", " ".join(str(x) for x in cmd))
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env)
    if r.returncode != 0:
        print("STDOUT:", r.stdout)
        print("STDERR:", r.stderr)
        raise SystemExit(r.returncode)
    return r.stdout


def fmt16(b: bytes) -> str:
    assert len(b) <= 16
    p = b.ljust(16, b"\x00")
    return ", ".join(f"0x{x:02x}" for x in p)


def parse_elf_sections(elf_bytes: bytes):
    e_shoff, = struct.unpack_from("<Q", elf_bytes, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x3A)
    shstr_off, = struct.unpack_from("<Q", elf_bytes, e_shoff + e_shstr * e_shent + 24)
    out = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        nm_off, sh_type, sh_flags, sh_addr, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", elf_bytes, sh)
        end = elf_bytes.index(b"\x00", shstr_off + nm_off)
        nm = elf_bytes[shstr_off + nm_off : end].decode("ascii", "ignore")
        out[nm] = (sh_type, sh_flags, sh_addr, sh_off, sh_sz, sh_link, sh_entsz)
    return out


def audit_spu_mips_proofs(spu: bytes):
    """Capstone MIPS32 audit directly verifying key Imola2 SPU firmware invariants."""
    md = C.Cs(C.CS_ARCH_MIPS, C.CS_MODE_MIPS32 | C.CS_MODE_LITTLE_ENDIAN)
    md.skipdata = True

    def ins_at(off: int) -> str:
        ins = list(md.disasm(spu[off : off + 4], 0x80000000 + off))
        assert len(ins) == 1
        return f"{ins[0].mnemonic} {ins[0].op_str}".strip()

    checks = [
        (0x18DC7C, "lbu $v1, 5($s5)"),
        (0x18DCA0, "sw $zero, 0x9c($s0)"),
        (0x0F5D88, "lw $v1, 0x68($s1)"),
        (0x0F5E9C, "beqz $v1, 0x800f5e80"),
        (0x0F5EA0, "addiu $v0, $s0, 0x54"),
        (0x18CF84, "lbu $v1, 5($s6)"),
        (0x18CFA8, "sw $zero, 0x9c($s1)"),
        (0x1166A8, "lw $v1, 0x68($s1)"),
        (0x11672C, "beqz $v1, 0x80116710"),
        (0x116730, "addiu $v0, $s0, 0x80"),
        (0x0FCD34, "lbu $v0, 0x54($v1)"),
        (0x0FCD38, "andi $a1, $v0, 3"),
        (0x0FCD3C, "ext $v0, $v0, 2, 1"),
        (0x0FCD54, "addiu $a1, $zero, -6"),
        (0x0FCD58, "addiu $a3, $zero, 6"),
        (0x0FCD5C, "lb $v1, 0x55($a2)"),
        (0x11C68C, "lbu $a1, 0x54($v0)"),
        (0x11C6B4, "ext $v0, $a1, 2, 1"),
        (0x11C6F8, "addiu $t0, $zero, -6"),
        (0x11C6FC, "addiu $a3, $zero, 6"),
        (0x11C71C, "lb $v1, 0x55($a2)"),
        (0x11C72C, "lb $v0, 0xff($a2)"),
        (0x18F4FC, "ext $v1, $v1, 0x12, 1"),
        (0x18F510, "ext $v0, $v0, 0x11, 1"),
        (0x18F524, "andi $v0, $v0, 1"),
        (0x18F568, "sb $v0, 0xff($a2)"),
    ]
    for off, want in checks:
        got = ins_at(off)
        assert got == want, f"SPU MIPS32 mismatch @ 0x{off:06x}: got {got!r}, want {want!r}"
    print(f"  Capstone MIPS32 SPU proof PASSED: {len(checks)}/{len(checks)} hardware handlers verified in vcd_firmware_imola2.bin!")
    return len(checks)


def audit_built_so(so_path: Path, expected_sites: list[tuple[int, bytes, bytes]]):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520, f"{so_path.name}: {len(raw)} B > 65520 B!"
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and struct.unpack_from("<H", raw, 18)[0] == 183
    assert DESIGN.encode("ascii") in raw, f"{so_path.name}: missing design name!"
    for tok in NVRAM_TOKENS:
        assert tok not in raw, f"{so_path.name}: forbidden token {tok!r}!"
    for _, sb, cb in expected_sites:
        assert sb in raw and cb in raw, f"{so_path.name}: missing embedded site stock/changed bytes!"

    e_phoff, = struct.unpack_from("<Q", raw, 32)
    e_phent, e_phnum = struct.unpack_from("<HH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2:
            dyn_off, dyn_sz = p[2], p[5]
    assert dyn_off > 0

    secs = parse_elf_sections(raw)
    dynstr_off = secs[".dynstr"][3]
    soname_idx = None
    needed = []
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0:
            break
        if tag == 1:
            needed.append(val)
        if tag == 14:
            soname_idx = val
    assert not needed, f"{so_path.name}: DT_NEEDED entries found!"
    assert soname_idx is not None
    soname = raw[dynstr_off + soname_idx : raw.index(b"\x00", dynstr_off + soname_idx)].decode("ascii")
    assert soname == "libJit.so", f"{so_path.name}: DT_SONAME={soname}"
    assert secs[".init_array"][4] == 8, f"{so_path.name}: .init_array={secs['.init_array'][4]}"

    if ".dynsym" in secs:
        _, _, _, o0, sz, _, esz = secs[".dynsym"]
        esz = esz or 24
        undefs = []
        for off in range(o0 + esz, o0 + sz, esz):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_shndx == 0:
                nm = raw[dynstr_off + st_name : raw.index(b"\x00", dynstr_off + st_name)].decode("ascii", "ignore")
                if nm:
                    undefs.append(nm)
        assert not undefs, f"{so_path.name}: undef dynsyms {undefs}"

    _, _, va0, off0, sz, _, _ = secs[".text"]
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(raw[off0 : off0 + sz], va0))
    assert len(insns) * 4 == sz, f"{so_path.name}: undecoded .text"
    lse = [f"0x{i.address:x}: {i.mnemonic} {i.op_str}" for i in insns if i.mnemonic.lower().startswith(LSE_PREFIXES)]
    assert not lse, f"{so_path.name}: LSE atomics {lse[:5]}"

    has_ctr = any(i.mnemonic == "mrs" and "ctr_el0" in i.op_str for i in insns)
    has_dc  = any(i.mnemonic == "dc"  and i.op_str.startswith("cvau") for i in insns)
    has_ic  = any(i.mnemonic == "ic"  and i.op_str.startswith("ivau") for i in insns)
    has_dsb = any(i.mnemonic == "dsb" and i.op_str == "ish" for i in insns)
    has_isb = any(i.mnemonic == "isb" for i in insns)
    assert has_ctr and has_dc and has_ic and has_dsb and has_isb, f"{so_path.name}: missing VIPT cache sync insns!"

    sha = hashlib.sha256(raw).hexdigest()
    print(f"  Built {so_path.name}: {len(raw):5d} B (headroom {65520-len(raw):5d} B), "
          f"DT_SONAME=libJit.so, 0 DT_NEEDED, 0 LSE, VIPT sync OK, SHA256={sha}")
    return len(raw), sha


def parse_av_sites(hp: Path):
    txt = hp.read_text(encoding="utf-8", errors="ignore")
    m = re.search(r"static const struct (?:mp_site|ad_site) mp_av\[[^\]]*\]\s*=\s*\{(.*?)\};", txt, re.S)
    if not m:
        return []
    out = []
    for row in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,", m.group(1)):
        out.append((int(row.group(1), 0), int(row.group(2), 0), int(row.group(3), 0)))
    return out


def audit_avcam_collisions(our_entries: list[tuple[int, int, int, bytes, bytes]]):
    our_writes = [(o, o + l) for o, l, k, _, _ in our_entries if k == 1]
    our_guards = [(o, o + l) for o, l, k, _, _ in our_entries if k == 0]
    search_dirs = [_paths.HELPER_DIR, _paths.WORK_ROOT]
    seen = set()
    audited = 0
    for d in search_dirs:
        if not d.is_dir():
            continue
        for hp in sorted(d.rglob("expected_mp_*.h")):
            if hp.name == f"expected_mp_{DESIGN}.h":
                continue
            rp = str(hp.resolve())
            if rp in seen:
                continue
            seen.add(rp)
            audited += 1
            for o, l, k in parse_av_sites(hp):
                for a0, a1 in our_writes:
                    assert a1 <= o or a0 >= o + l, (
                        f"AV-CAM COLLISION (our write vs {hp.name}): 0x{a0:x}..0x{a1:x} vs 0x{o:x}..0x{o+l:x} (k={k})"
                    )
                if k == 1:
                    for a0, a1 in our_guards:
                        assert a1 <= o or a0 >= o + l, (
                            f"AV-CAM COLLISION (our guard vs {hp.name} write): 0x{a0:x}..0x{a1:x} vs 0x{o:x}..0x{o+l:x}"
                        )
    print(f"  AV-CAM collision audit PASSED: {audited} unique peer headers audited, 0 collisions!")
    return audited


def run_host_and_qemu_tests(hdr_path: Path) -> dict:
    if _paths.skip_host_tests():
        print("  [SKIP] Host & QEMU Imola2 unit tests skipped (A7CII_SKIP_HOST_TESTS=1)")
        return {}

    if str(TEST_CT6) not in sys.path:
        sys.path.insert(0, str(TEST_CT6))
    if str(TEST_CT6.parent / "CT1_usb_first_contact") not in sys.path:
        sys.path.insert(0, str(TEST_CT6.parent / "CT1_usb_first_contact"))
    import ct6_level1_run as ct6

    rc_src = _paths.find_file("readcheck_imola_master_v1.c")
    tst_src = _paths.find_file("test_imola_cinema_master_v1.c")

    L1 = None
    qemu_bin = None
    if not _paths.skip_qemu():
        sys.path.insert(0, str(MOD_ROOT / "qemu-bench"))
        import layer1_qemu_harness as L1  # type: ignore
        qemu_bin, _ = L1.ensure_guest_binaries(PY)

    results = {}
    with tempfile.TemporaryDirectory(dir=OUT_ROOT, prefix="_tst_imola_") as td_s:
        td = Path(td_s)
        for lv in (19, 20):
            t_exe  = _paths.host_exe(td / f"test_imola_master_l{lv}_host")
            t_dump = td / f"imola_master_l{lv}_result.txt"
            run([
                str(PY), "-B", "-m", "ziglang", "cc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
                "-DHOST_TEST", f"-DLEVEL={lv}",
                f'-DMP_H="{hdr_path.resolve().as_posix()}"',
                "-DAVCAM_PHYS=0x401000000ULL",
                f"-I{_paths.SRC_DIR}",
                str(tst_src), str(rc_src), "-o", str(t_exe),
            ])
            host_out = run([str(t_exe), str(t_dump)]).strip()
            print("  Host C test:", host_out)

            ct6.LEVEL = lv
            facts = ct6.check_result(t_dump.read_bytes())
            assert facts["header_ok"] and facts["complete"], facts
            f19 = facts["level1920"]
            want_verb = "apply" if lv == 19 else "put back"
            assert f19["verb"] == want_verb and f19["design"] == DESIGN, f19
            assert f19["checks_passed"] is True and f19["done"] is True and f19["problems"] == [], f19
            assert f19["written"] == {"av_cam": 17, "libmpr": 0}, f19
            print(f"  CT6 parser OK (L{lv}): verb={f19['verb']!r} design={f19['design']!r} written={f19['written']} done=True")

            qemu_out = "skipped"
            if L1 is not None and qemu_bin is not None:
                t_a64 = td / f"test_imola_master_l{lv}_aarch64"
                run([
                    str(PY), "-B", "-m", "ziglang", "cc",
                    "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-mno-outline-atomics",
                    "-static", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
                    "-DHOST_TEST", f"-DLEVEL={lv}",
                    f'-DMP_H="{hdr_path.resolve().as_posix()}"',
                    "-DAVCAM_PHYS=0x401000000ULL",
                    f"-I{_paths.SRC_DIR}",
                    str(tst_src), str(rc_src), "-o", str(t_a64),
                ])
                qemu_out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(t_a64)]).strip()
                print("  WSL2 QEMU AArch64:", qemu_out)
            results[f"level{lv}"] = {"host": host_out, "qemu_aarch64": qemu_out, "ct6_written": f19["written"]}
    return results


def run_c2_selftests(pins: dict[int, tuple[str, int]]) -> int:
    if _paths.skip_builder_selftest():
        return 0
    if str(KIT_CT6) not in sys.path:
        sys.path.insert(0, str(KIT_CT6))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(KIT_CT6 / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for lv, (sha, _) in pins.items():
        mod.PINS[(lv, DESIGN)] = sha
    mod.install()
    total = 0
    for lv, (sha, _) in sorted(pins.items()):
        so_bytes = (OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36, f"Level {lv} selftest {len(done)} != 36"
        total += len(done)
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")
    return total


def run_layer1_qemu_smoke() -> dict:
    if _paths.skip_qemu():
        return {}
    sys.path.insert(0, str(MOD_ROOT / "qemu-bench"))
    import layer1_qemu_harness as L1

    l19 = OUT_C2 / f"libJit_c2_level19_{DESIGN}.so"
    l20 = OUT_C2 / f"libJit_c2_level20_{DESIGN}.so"

    rep_solo = L1.run_layer1_smoke(
        apply_steps=[{"level": 19, "design": DESIGN, "so_path": l19}],
        putback_steps=[{"level": 20, "design": DESIGN, "so_path": l20}],
        test_reapply=True,
        run_menu_walker=False,
    )
    assert rep_solo["all_ok"], f"Solo Layer-1 QEMU smoke FAILED:\n{json.dumps(rep_solo, indent=2)}"
    assert rep_solo["apply_steps"][0]["ok"] is True and rep_solo["apply_steps"][0]["reapply_ok"] is True
    assert rep_solo["putback_steps"][0]["ok"] is True
    assert rep_solo["putback_clean"]["cp_diff_bytes"] == 0
    assert rep_solo["putback_clean"]["appfw_text_restored"] is True
    print(f"  Layer-1 QEMU solo PASSED: Apply=DONE ({rep_solo['apply_steps'][0]['ms']} ms), "
          f"ReApply=NOTHING_TO_DO ({rep_solo['apply_steps'][0]['reapply_ms']} ms), "
          f"PutBack=DONE ({rep_solo['putback_steps'][0]['ms']} ms), cp_diff_bytes=0")
    return {
        "solo": {
            "all_ok": rep_solo["all_ok"],
            "apply_verdict": rep_solo["apply_steps"][0]["verdict"],
            "reapply_verdict": rep_solo["apply_steps"][0]["reapply_verdict"],
            "putback_verdict": rep_solo["putback_steps"][0]["verdict"],
            "cp_diff_bytes": rep_solo["putback_clean"]["cp_diff_bytes"],
            "appfw_text_restored": rep_solo["putback_clean"]["appfw_text_restored"],
        },
    }


def main():
    for d in (OUT_C2, OUT_HELPER, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    av = AVCAM_P.read_bytes()
    libmpr = LIBMPR_P.read_bytes()
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)

    spu_checks = audit_spu_mips_proofs(SPU_P.read_bytes()) if SPU_P.is_file() else 0

    code_pre_guard  = av[0x242784 : 0x242794]
    code_post_guard = av[0x242798 : 0x2427A8]
    csel_ins = list(md.disasm(av[0x2427A8 : 0x2427AC], 0x2427A8))
    assert len(csel_ins) == 1 and csel_ins[0].mnemonic == "csel", f"Unexpected @ 0x2427a8: {csel_ins}"

    patch_specs: list[tuple[int, bytes, bytes, str]] = [
        (0x242794, bytes.fromhex("f8031f32"), bytes.fromhex("f8031f2a"),
         "imola_enc_param: set_matrix_table = 0 (SM_NONE flat 16x16 quantization, HEVC & AVC)"),
    ]
    for off, sb, pb, desc in patch_specs:
        assert av[off : off + 4] == sb, f"Stock mismatch @ 0x{off:x}: {av[off:off+4].hex()} != {sb.hex()}"
        si = list(md.disasm(sb, off))
        pi = list(md.disasm(pb, off))
        assert len(si) == 1 and len(pi) == 1
        assert pi[0].mnemonic not in ("adrp", "adr") and not pi[0].mnemonic.lower().startswith(LSE_PREFIXES)
        print(f"  Verified CODE 0x{off:06x}: {si[0].mnemonic} {si[0].op_str} -> {pi[0].mnemonic} {pi[0].op_str}  [{desc}]")

    row_specs = [
        (0,  0x0600F8F8, 0x02FAF8F8, 0x00000000, 0x000000FA, "AVC row 0 (XAVC S 4K/HD Long-GOP): m=2, auto_dbf=0, alpha=-6, beta=-6"),
        (2,  0x0C00F8F8, 0x00FAF8F8, 0x00000000, 0x000000FA, "AVC row 2 (XAVC S I+P/Proxy): m=0, auto_dbf=0, alpha=-6, beta=-6"),
        (18, 0x0000F8F8, 0x00FAF8F8, 0x00000000, 0x000000FA, "HEVC row 18 (XAVC HS Long-GOP): SAO=0, m=0, auto_dbf=0, alpha=-6, beta=-6"),
        (19, 0x0000F8F8, 0x00FAF8F8, 0x00000000, 0x000000FA, "HEVC row 19 (HEVC I+P): SAO=0, m=0, auto_dbf=0, alpha=-6, beta=-6"),
        (20, 0x0000F8F8, 0x00FAF8F8, 0x00000000, 0x000000FA, "HEVC row 20 (XAVC HS high-rate): SAO=0, m=0, auto_dbf=0, alpha=-6, beta=-6"),
        (21, 0x0000F8F8, 0x00FAF8F8, 0x00000000, 0x000000FA, "HEVC row 21 (XAVC HS high-rate): SAO=0, m=0, auto_dbf=0, alpha=-6, beta=-6"),
        (22, 0x0000F8F8, 0x00FAF8F8, 0x00070000, 0x000000FA, "HEVC row 22 (HEVC Proxy/Stream): SAO=7->0, m=0, auto_dbf=0, alpha=-6, beta=-6"),
        (23, 0x0000F8F8, 0x00FAF8F8, 0x00070000, 0x000000FA, "HEVC row 23 (HEVC SAO backup): SAO=7->0, m=0, auto_dbf=0, alpha=-6, beta=-6"),
    ]
    for row_idx, s50, p50, sf8, pf8, desc in row_specs:
        r_off = RC_TBL_BASE + row_idx * RC_ROW_STRIDE
        assert av[r_off + 0x20] == 0xF4, f"Row {row_idx} MinQp != -12!"
        w9c, = struct.unpack_from("<I", av, r_off + 0x9C)
        assert (w9c & 0x8000) != 0, f"Row {row_idx} dynamic aid_th bit 15 not set!"
        o50 = r_off + 0x50
        of8 = r_off + 0xF8
        b_s50, b_p50 = struct.pack("<I", s50), struct.pack("<I", p50)
        b_sf8, b_pf8 = struct.pack("<I", sf8), struct.pack("<I", pf8)
        assert av[o50 : o50 + 4] == b_s50, f"Row {row_idx} +0x50 mismatch"
        assert av[of8 : of8 + 4] == b_sf8, f"Row {row_idx} +0xf8 mismatch"
        patch_specs.append((o50, b_s50, b_p50, f"{desc} [w50]"))
        patch_specs.append((of8, b_sf8, b_pf8, f"{desc} [wf8]"))

    r0_hdr  = av[RC_TBL_BASE +  0 * RC_ROW_STRIDE : RC_TBL_BASE +  0 * RC_ROW_STRIDE + 16]
    r18_hdr = av[RC_TBL_BASE + 18 * RC_ROW_STRIDE : RC_TBL_BASE + 18 * RC_ROW_STRIDE + 16]
    r24_hdr = av[RC_TBL_BASE + 24 * RC_ROW_STRIDE : RC_TBL_BASE + 24 * RC_ROW_STRIDE + 16]
    r24_w50 = av[RC_TBL_BASE + 24 * RC_ROW_STRIDE + 0x50 : RC_TBL_BASE + 24 * RC_ROW_STRIDE + 0x54]
    assert r24_w50 == struct.pack("<I", 0x0100F8F8)

    mp_av: list[tuple[int, int, int, bytes, bytes]] = [
        (0x242784, 16, 0, code_pre_guard,  b""),
        (0x242798, 16, 0, code_post_guard, b""),
        (RC_TBL_BASE +  0 * RC_ROW_STRIDE,        16, 0, r0_hdr,  b""),
        (RC_TBL_BASE + 18 * RC_ROW_STRIDE,        16, 0, r18_hdr, b""),
        (RC_TBL_BASE + 24 * RC_ROW_STRIDE,        16, 0, r24_hdr, b""),
        (RC_TBL_BASE + 24 * RC_ROW_STRIDE + 0x50,  4, 0, r24_w50, b""),
    ]
    for off, sb, pb, _ in patch_specs:
        mp_av.append((off, 4, 1, sb, pb))

    spans = sorted((o, o + l) for o, l, _, _, _ in mp_av)
    for (a0, a1), (b0, _) in zip(spans, spans[1:]):
        assert a1 <= b0, f"Internal mp_av overlap: 0x{a0:x}..0x{a1:x} vs 0x{b0:x}"
    for o, l, _, _, _ in mp_av:
        in_code = (MP_AV_CODE_PAGE <= o and o + l <= MP_AV_CODE_PAGE + 0x1000)
        in_data = (MP_AV_DATA_PAGE <= o and o + l <= MP_AV_DATA_PAGE + MP_AV_DATA_BYTES)
        assert in_code or in_data

    audited = audit_avcam_collisions(mp_av)

    av_sha = hashlib.sha256(av).hexdigest()
    hdr_lines = [
        f"/* Generated by build_imola_cinema_master_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, av-cam.bin {av_sha[:16]}...).",
        " * Imola2 --imola-master hardware cinema mastering patch (17 aligned 32-bit words, 0 B CP footprint):",
        " *   - 0x242794: mov w24, #2 -> mov w24, wzr (set_matrix_table=0 => SM_NONE flat 16x16 quantization, HEVC & AVC)",
        " *   - 0x3e291c RC table (AVC rows 0, 2 & HEVC rows 18..23): HevcSaoMode=0, auto_dbf=0, DbfAlpha=-6, DbfBeta=-6.",
        " * Preserves MinQp=-12, S-Log3/HLG dynamic aid_th AQ, XAVC S-I DBF-OFF, and HEIF still rows 24..25.",
        " * Built via readcheck_imola_master_v1.c (CTR_EL0 VIPT/PIPT + 2MB alias + dc cvau/ic ivau/dsb ish/isb). */",
        f'#define MP_DESIGN "{DESIGN}"',
        '#define MP_LIB "libmpr.so"',
        f"#define MP_AV_CODE_PAGE 0x{MP_AV_CODE_PAGE:x}UL",
        f"#define MP_AV_DATA_PAGE 0x{MP_AV_DATA_PAGE:x}UL",
        f"#define MP_AV_DATA_BYTES 0x{MP_AV_DATA_BYTES:x}UL",
        f"#define MP_AV_KVA 0x{MP_AV_KVA:x}ULL",
        f"#define MP_AV_ALIGN 0x{MP_AV_ALIGN:x}ULL",
        "#define MP_MAX 64",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
    ]
    for off, ln, kd, sb, cb in mp_av:
        hdr_lines.append(f"    {{ 0x{off:x}, {ln:2d}, {kd}, {{ {fmt16(sb)} }}, {{ {fmt16(cb)} }} }},")
    hdr_lines.append("};")
    hdr_lines.append("static const struct mp_site mp_lm[] = {")
    hdr_lines.append(f"    {{ 0x0, 16, 0, {{ {fmt16(libmpr[:16])} }}, {{ {fmt16(b'')} }} }},")
    hdr_lines.append("};")

    hdr_path = OUT_HELPER / f"expected_mp_{DESIGN}.h"
    hdr_path.write_text("\n".join(hdr_lines) + "\n", encoding="ascii", newline="\n")

    rc_src = _paths.find_file("readcheck_imola_master_v1.c")
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=cortex_a53", "-mno-outline-atomics",
        "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared",
        "-nostdlib", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-fno-asynchronous-unwind-tables", "-Wl,-soname,libJit.so",
        "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s", "-Wl,-z,max-page-size=4096",
        "-Wl,--build-id=none",
    ]
    pins = {}
    site_bytes = [(o, sb, cb) for o, sb, cb, _ in patch_specs]
    for lv in (19, 20):
        so_path = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        run(cc_so + [
            f"-I{OUT_HELPER}", f"-I{_paths.SRC_DIR}", f"-DLEVEL={lv}",
            f'-DMP_H="{hdr_path.resolve().as_posix()}"',
            "-DAVCAM_PHYS=0x401000000UL",
            str(rc_src), "-o", str(so_path),
        ])
        sz, sha = audit_built_so(so_path, site_bytes)
        pins[lv] = (sha, sz)

    unit_res = run_host_and_qemu_tests(hdr_path)
    selftest_total = run_c2_selftests(pins)
    l1_rep = run_layer1_qemu_smoke()

    des = {
        "design": DESIGN,
        "cli_flag": "--imola-master",
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": "Imola2 --imola-master Hardware Cinema Mastering (SM_NONE Flat 16x16 Quantization + HevcSaoMode=0 + Manual DBF -6/-6, 0 B CP Footprint, 0 NVRAM)",
        "target_binary": "av-cam.bin",
        "library_guard": "libmpr.so",
        "levels": [19, 20],
        "rx_cave_bytes": 0,
        "cp_footprint_bytes": 0,
        "wake_heal_compatible": True,
        "nvram_writes": 0,
        "avcam_phys": "0x401000000",
        "code_page": hex(MP_AV_CODE_PAGE),
        "data_page": hex(MP_AV_DATA_PAGE),
        "data_bytes": hex(MP_AV_DATA_BYTES),
        "spu_mips32_checks": spu_checks,
        "peer_headers_audited": audited,
        "collisions": 0,
        "c2_selftest_passed": selftest_total,
        "layer1_qemu_smoke": l1_rep,
        "unit_tests": unit_res,
        "patches": [
            {
                "offset": hex(o),
                "stock_hex": sb.hex(),
                "patch_hex": cb.hex(),
                "desc": desc,
            }
            for o, sb, cb, desc in patch_specs
        ],
        "outputs": {
            f"level{lv}": {"file": f"libJit_c2_level{lv}_{DESIGN}.so", "bytes": sz, "sha256": sha}
            for lv, (sha, sz) in sorted(pins.items())
        },
    }
    (OUT_DESIGNS / f"{DESIGN}.json").write_text(json.dumps(des, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"=== {DESIGN} COMPLETE ===")


if __name__ == "__main__":
    main()
