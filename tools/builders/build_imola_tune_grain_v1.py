#!/usr/bin/env python3
"""
build_imola_tune_grain_v1.py — Build, Host-Test, WSL2-QEMU-AArch64-Test, Capstone-Audit,
                               Collision-Check & Selftest Wave 25 Track A Deliverable 2:
                               Imola2 `--tune-grain` (`imola_tune_grain_c2_v1`, Levels 19/20,
                               0 B RX cave, `av-cam.bin` VIPT RAM patch).

Patches 3 aligned 32-bit instructions in Ver. 2.01 `av-cam.bin` (`ImolaEncStart` param loader):
  - 0x21ed28: ldrb w10, [sp, #0x49] (ea 27 41 39) -> movz w10, #0    (0a 00 80 52) [HevcSaoMode = 0]
  - 0x21ed30: ldrb w10, [sp, #0x4a] (ea 2b 41 39) -> movz w10, #0xfa (4a 1f 80 52) [DbfAlpha = -6]
  - 0x21ed38: ldrb w10, [sp, #0x4b] (ea 2f 41 39) -> movz w10, #0xfa (4a 1f 80 52) [DbfBeta  = -6]
"""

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


def _resolve_mod_root() -> Path:
    return _paths.MOD_ROOT


STAGE_DIR   = _paths.work_dir("build_imola_tune_grain_v1")
BUILD_ROOT  = STAGE_DIR
OUT_ROOT    = BUILD_ROOT / "out"
OUT_C2      = OUT_ROOT / "helper_c2"
OUT_HELPER  = OUT_ROOT / "helper"
OUT_DESIGNS = OUT_ROOT / "designs"
MOD_ROOT    = _paths.MOD_ROOT
PY          = _paths.PY
DEV         = _paths.UNPACKED_DIR / "firmware.tar_unpacked" / "0700_part_image" / "dev"
AVCAM_P     = DEV / "nflasha3_unpacked" / "av-cam.bin"
LIBMPR_P    = DEV / "nflasha15_unpacked" / "lib" / "libmpr.so"

TEST_CT6    = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
KIT_CT6     = _paths.UPSTREAM_DIR / "windows" / "tools" / "camera_tests" / "CT6_memory_read_check"
HELPER_SRC  = TEST_CT6 / "helper"

DESIGN          = "imola_tune_grain_c2_v1"
MP_AV_CODE_PAGE = 0x21E000
MP_AV_DATA_PAGE = 0x439000
MP_AV_KVA       = 0xFFFFFFC001000000
MP_AV_ALIGN     = 0x200000
MP_AV_FIRST     = 0x21E000
MP_AV_BYTES     = 0x21C000

LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
NVRAM_TOKENS = (b"Backup_write", b"backup_write", b"LICENSE_TYPE", b"/dev/nflash", b"mtdblock")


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


def audit_built_so(so_path: Path, level: int, expected_sites: list[tuple[int, bytes, bytes]]):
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
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0:
            break
        if tag == 14:
            soname_idx = val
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
          f"DT_SONAME=libJit.so, 0 LSE, VIPT sync OK, SHA256={sha}")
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
    search_dirs = [
        TEST_CT6 / "helper",
        KIT_CT6 / "helper",
        MOD_ROOT / "wave19_cinema_pro",
        MOD_ROOT / "wave23_cinema_ux",
        MOD_ROOT / "wave24_parity_build",
        MOD_ROOT / "wave24_reclaim_impl",
    ]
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
    print(f"  AV-CAM collision audit PASSED: {audited} peer headers audited, 0 collisions!")
    return audited


def run_host_and_qemu_tests(hdr_path: Path):
    L1 = qemu_bin = None
    if not _paths.skip_qemu():
        sys.path.insert(0, str(MOD_ROOT / "qemu-bench"))
        import layer1_qemu_harness as L1
        qemu_bin, _ = L1.ensure_guest_binaries(PY)

    ct6_dir = TEST_CT6
    if str(ct6_dir) not in sys.path:
        sys.path.insert(0, str(ct6_dir))
    if str(ct6_dir.parent / "CT1_usb_first_contact") not in sys.path:
        sys.path.insert(0, str(ct6_dir.parent / "CT1_usb_first_contact"))
    import ct6_level1_run as ct6

    with tempfile.TemporaryDirectory() as td_s:
        td = Path(td_s)
        for lv in (19, 20):
            # 1. Host test + exact ct6_level1_run.check_result() parser check
            t_exe  = _paths.host_exe(td / f"test_imola_l{lv}_host.exe")
            t_dump = td / f"imola_l{lv}_result.txt"
            run([
                str(PY), "-B", "-m", "ziglang", "cc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
                "-DHOST_TEST", f"-DLEVEL={lv}",
                f'-DMP_H="{hdr_path.resolve().as_posix()}"',
                "-DAVCAM_PHYS=0x401000000ULL",
                f"-I{HELPER_SRC}",
                str(_paths.find_file("test_imola_tune_grain_v1.c")),
                str(HELPER_SRC / "readcheck_avdec_og_v2.c"),
                "-o", str(t_exe),
            ])
            print("  Host C test:", run([str(t_exe), str(t_dump)]).strip())

            ct6.LEVEL = lv
            facts = ct6.check_result(t_dump.read_bytes())
            assert facts["header_ok"] and facts["complete"], facts
            f19 = facts["level1920"]
            want_verb = "apply" if lv == 19 else "put back"
            assert f19["verb"] == want_verb and f19["design"] == DESIGN, f19
            assert f19["checks_passed"] is True and f19["done"] is True and f19["problems"] == [], f19
            assert f19["written"] == {"av_cam": 3, "libmpr": 0}, f19
            print(f"  CT6 parser OK (L{lv}): verb={f19['verb']!r} design={f19['design']!r} written={f19['written']} done=True")

            # 2. WSL2 QEMU AArch64 static test
            if not _paths.skip_qemu() and L1 is not None:
                t_a64 = td / f"test_imola_l{lv}_aarch64"
                run([
                    str(PY), "-B", "-m", "ziglang", "cc",
                    "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-mno-outline-atomics",
                    "-static", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
                    "-DHOST_TEST", f"-DLEVEL={lv}",
                    f'-DMP_H="{hdr_path.resolve().as_posix()}"',
                    "-DAVCAM_PHYS=0x401000000ULL",
                    f"-I{HELPER_SRC}",
                    str(_paths.find_file("test_imola_tune_grain_v1.c")),
                    str(HELPER_SRC / "readcheck_avdec_og_v2.c"),
                    "-o", str(t_a64),
                ])
                out = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(t_a64)])
                print("  WSL2 QEMU AArch64:", out.strip())
            else:
                print("  [SKIP] Optional WSL2 QEMU AArch64 check skipped.")


def run_c2_selftests(pins: dict[int, tuple[str, int]]):
    if _paths.skip_builder_selftest():
        print("  [SKIP] In-builder c2_level_run selftest deferred.")
        return
    c2_dir = KIT_CT6
    if str(c2_dir) not in sys.path:
        sys.path.insert(0, str(c2_dir))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(c2_dir / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for lv, (sha, _) in pins.items():
        mod.PINS[(lv, DESIGN)] = sha
    mod.install()
    for lv, (sha, _) in sorted(pins.items()):
        so_bytes = (OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36, f"Level {lv} selftest {len(done)} != 36"
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")


def main():
    for d in (OUT_C2, OUT_HELPER, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)

    av = AVCAM_P.read_bytes()
    libmpr = LIBMPR_P.read_bytes()
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)

    # Verify stock bytes & Capstone disassembly in av-cam.bin
    pre_guard   = av[0x21ED18 : 0x21ED28]
    inter_g1    = av[0x21ED2C : 0x21ED30]
    inter_g2    = av[0x21ED34 : 0x21ED38]
    post_guard  = av[0x21ED3C : 0x21ED4C]
    data_g1     = av[0x43969F : 0x4396AF]
    data_g2     = av[0x4396CE : 0x4396DE]

    assert data_g1.startswith(b"HevcSaoMode"),   f"Unexpected data guard 1: {data_g1!r}"
    assert data_g2.startswith(b"DbfAlphaValue"), f"Unexpected data guard 2: {data_g2!r}"
    assert inter_g1 == bytes.fromhex("0ab50039"), "Expected strb w10, [x8, #0x2d]"
    assert inter_g2 == bytes.fromhex("0ab90039"), "Expected strb w10, [x8, #0x2e]"

    patch_specs = [
        (0x21ED28, bytes.fromhex("ea274139"), bytes.fromhex("0a008052"), "HevcSaoMode=0 (movz w10, #0)"),
        (0x21ED30, bytes.fromhex("ea2b4139"), bytes.fromhex("4a1f8052"), "DbfAlpha=-6 (movz w10, #0xfa)"),
        (0x21ED38, bytes.fromhex("ea2f4139"), bytes.fromhex("4a1f8052"), "DbfBeta=-6 (movz w10, #0xfa)"),
    ]
    for off, stock_b, patch_b, desc in patch_specs:
        assert av[off : off + 4] == stock_b, f"Stock mismatch at 0x{off:x}: {av[off:off+4].hex()} != {stock_b.hex()}"
        si = list(md.disasm(stock_b, off))
        pi = list(md.disasm(patch_b, off))
        assert len(si) == 1 and len(pi) == 1
        assert pi[0].mnemonic not in ("adrp", "adr") and not pi[0].mnemonic.lower().startswith(LSE_PREFIXES)
        print(f"  Verified 0x{off:06x}: {si[0].mnemonic} {si[0].op_str} -> {pi[0].mnemonic} {pi[0].op_str}  [{desc}]")

    mp_av = [
        (0x43969F, 16, 0, data_g1,    b""),
        (0x4396CE, 16, 0, data_g2,    b""),
        (0x21ED18, 16, 0, pre_guard,  b""),
        (0x21ED2C,  4, 0, inter_g1,   b""),
        (0x21ED34,  4, 0, inter_g2,   b""),
        (0x21ED3C, 16, 0, post_guard, b""),
        (0x21ED28,  4, 1, patch_specs[0][1], patch_specs[0][2]),
        (0x21ED30,  4, 1, patch_specs[1][1], patch_specs[1][2]),
        (0x21ED38,  4, 1, patch_specs[2][1], patch_specs[2][2]),
    ]
    # Strict non-overlap within mp_av
    spans = sorted((o, o + l) for o, l, _, _, _ in mp_av)
    for (a0, a1), (b0, _) in zip(spans, spans[1:]):
        assert a1 <= b0, f"Internal mp_av overlap: 0x{a0:x}..0x{a1:x} vs 0x{b0:x}"

    audited = audit_avcam_collisions(mp_av)

    # Emit out/helper/expected_mp_imola_tune_grain_c2_v1.h
    av_sha = hashlib.sha256(av).hexdigest()
    hdr_lines = [
        f"/* Generated by build_imola_tune_grain_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, av-cam.bin {av_sha[:16]}...).",
        " * Inline Imola2 --tune-grain encoder patch @ 0x21ed28/0x21ed30/0x21ed38 (3 aligned words, 0 cave bytes):",
        " *   HevcSaoMode = 0 (disable HEVC SAO), DbfAlpha = -6 (0xfa), DbfBeta = -6 (0xfa).",
        " * Built via readcheck_avdec_og_v2.c (CTR_EL0 VIPT/PIPT + 2MB alias map + dc cvau/ic ivau/dsb ish/isb). */",
        f'#define MP_DESIGN "{DESIGN}"',
        '#define MP_LIB "libmpr.so"',
        f"#define MP_AV_CODE_PAGE 0x{MP_AV_CODE_PAGE:x}UL",
        f"#define MP_AV_DATA_PAGE 0x{MP_AV_DATA_PAGE:x}UL",
        f"#define MP_AV_KVA 0x{MP_AV_KVA:x}ULL",
        f"#define MP_AV_ALIGN 0x{MP_AV_ALIGN:x}ULL",
        f"#define MP_AV_FIRST 0x{MP_AV_FIRST:x}UL",
        f"#define MP_AV_BYTES 0x{MP_AV_BYTES:x}UL",
        "#define MP_MAX 32",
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

    # Compile L19 / L20 .so binaries via silicon-proven readcheck_avdec_og_v2.c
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
            f"-I{OUT_HELPER}", f"-I{HELPER_SRC}", f"-DLEVEL={lv}",
            f'-DMP_H="{hdr_path.resolve().as_posix()}"',
            "-DAVCAM_PHYS=0x401000000UL",
            str(HELPER_SRC / "readcheck_avdec_og_v2.c"), "-o", str(so_path),
        ])
        sz, sha = audit_built_so(so_path, lv, site_bytes)
        pins[lv] = (sha, sz)

    # Host C + CT6 parser + WSL2 QEMU AArch64 unit tests
    run_host_and_qemu_tests(hdr_path)

    # 36/36 c2_level_run --selftest
    run_c2_selftests(pins)

    # Emit design JSON
    des = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": "Imola2 --tune-grain Encoder Mode (HevcSaoMode=0, DbfAlpha=-6, DbfBeta=-6, 0 B Cave, 0 NVRAM)",
        "target_binary": "av-cam.bin",
        "library_guard": "libmpr.so",
        "levels": [19, 20],
        "rx_cave_bytes": 0,
        "nvram_writes": 0,
        "avcam_phys": "0x401000000",
        "code_page": hex(MP_AV_CODE_PAGE),
        "data_page_guard": hex(MP_AV_DATA_PAGE),
        "peer_headers_audited": audited,
        "collisions": 0,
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
