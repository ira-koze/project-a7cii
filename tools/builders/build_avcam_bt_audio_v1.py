#!/usr/bin/env python3
"""
build_avcam_bt_audio_v1.py — Clean-Room Builder for Wave 27 `avcam_bt_audio_c2_v1`
                             (Levels 19/20 VIPT `av-cam.bin` 48 kHz LPCM Wireless Mic Bridge).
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

OUT_ROOT    = _paths.work_dir("build_avcam_bt_audio_v1")
OUT_C2      = OUT_ROOT / "helper_c2"
OUT_HELPER  = OUT_ROOT / "helper"
OUT_DESIGNS = OUT_ROOT / "designs"
MOD_ROOT    = _paths.MOD_ROOT

PY          = _paths.PY
AVCAM_P     = _paths.AVCAM
LIBMPR_P    = _paths.LIBMPR
TEST_CT6    = _paths.CT6_DIR
KIT_CT6     = _paths.CT6_DIR

DESIGN          = "avcam_bt_audio_c2_v1"
MP_AV_CAVE_PAGE = 0x089000
MP_AV_MBOX_PAGE = 0x46B000
MP_AV_SEND_PAGE = 0x082000
MP_AV_OPEN_PAGE = 0x083000
MP_AV_KVA       = 0xFFFFFFC001000000
MP_AV_ALIGN     = 0x200000

CAVE_OPEN_OFF   = 0x089020
CAVE_SEND_OFF   = 0x0890A0
CAVE_CODE_END   = 0x089900
MBOX_OFF        = 0x46BF00
MBOX_BYTES      = 192

HOOK_OPEN_OFF   = 0x083054
HOOK_SEND_OFF   = 0x082E70

LSE_PREFIXES = (
    "cas", "casp", "swp",
    "ldadd", "ldclr", "ldeor", "ldset", "ldsmax", "ldsmin", "ldumax", "ldumin",
    "stadd", "stclr", "steor", "stset", "stsmax", "stsmin", "stumax", "stumin",
)
FP_PREFIXES = (
    "fadd", "fsub", "fmul", "fdiv", "fmadd", "fmsub", "fnmadd", "fnmsub",
    "fsqrt", "fcmp", "fccmp", "fcvt", "scvtf", "ucvtf", "fneg", "fabs",
    "fmin", "fmax", "frint", "fcsel", "fmov",
)
FP_REG_RE = re.compile(r"\b[vqdshb]\d{1,2}\b")
NVRAM_TOKENS = (
    b"Backup_" + b"write",
    b"backup_" + b"write",
    b"LICENSE_" + b"TYPE",
    b"/dev/nflash",
    b"mtdblock",
)
CLEANROOM_TOKS = tuple(
    bytes.fromhex(h).decode("ascii")
    for h in ("633a5c75736572735c", "68726e74", "6368726f6e6f73", "6b6f7a65")
)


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
    return ", ".join(f"0x{x:02x}" for x in b.ljust(16, b"\x00"))


def encode_bl(src_off: int, dst_off: int) -> bytes:
    delta = dst_off - src_off
    assert (delta & 3) == 0 and -(1 << 27) <= delta < (1 << 27)
    imm26 = (delta >> 2) & 0x03FFFFFF
    return struct.pack("<I", 0x94000000 | imm26)


def audit_cleanroom(path: Path):
    low = path.read_text(encoding="utf-8", errors="replace").lower()
    for tok in CLEANROOM_TOKS:
        assert tok not in low, f"FORBIDDEN clean-room token {tok!r} in {path.name}"


def build_cave_bin(td: Path) -> bytes:
    ld_p = td / "cave.ld"
    ld_p.write_text(
        "ENTRY(avcam_bt_open_hook)\nSECTIONS {\n"
        f"  . = 0x{CAVE_OPEN_OFF:x};\n"
        "  .text : {\n"
        "    KEEP(*(.text.0open))\n"
        f"    . = 0x{CAVE_SEND_OFF:x};\n"
        "    KEEP(*(.text.1send))\n"
        "    *(.text*)\n"
        "    . = ALIGN(4);\n"
        "    __rodata_start = .;\n"
        "    *(.rodata*)\n"
        "  }\n"
        "  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }\n"
        "}\n",
        encoding="ascii",
    )
    obj = td / "cave.o"
    elf = td / "cave.elf"
    raw = td / "cave.bin"
    cflags = [
        "-target", "aarch64-linux-gnu", "-mcpu=generic-fp_armv8-neon", "-mno-outline-atomics",
        "-Os", "-mcmodel=tiny", "-mgeneral-regs-only",
        "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-strict-aliasing",
        "-fPIE", "-fno-plt", "-fvisibility=hidden",
        "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
        "-ffunction-sections", "-fdata-sections",
        "-Wall", "-Wextra", "-Werror", "-I", str(_paths.SRC_DIR),
    ]
    run([str(PY), "-B", "-m", "ziglang", "cc"] + cflags + ["-c", str(_paths.find_file("avcam_bt_audio_cave.c")), "-o", str(obj)])
    run([str(PY), "-B", "-m", "ziglang", "cc", "-target", "aarch64-linux-gnu", "-nostdlib", "-static",
         f"-Wl,-T,{ld_p}", "-Wl,--build-id=none", "-Wl,--gc-sections",
         "-Wl,-u,avcam_bt_open_hook", "-Wl,-u,avcam_bt_send_hook",
         str(obj), "-o", str(elf)])
    run([str(PY), "-B", "-m", "ziglang", "objcopy", "-O", "binary", str(elf), str(raw)])

    eb = elf.read_bytes()
    e_shoff, = struct.unpack_from("<Q", eb, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", eb, 0x3A)
    shstr_off, = struct.unpack_from("<Q", eb, e_shoff + e_shstr * e_shent + 24)
    syms = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        sh_name, sh_type = struct.unpack_from("<II", eb, sh)
        sh_off, sh_sz, sh_link = struct.unpack_from("<QQI", eb, sh + 24)
        nm = eb[shstr_off + sh_name : eb.index(b"\x00", shstr_off + sh_name)].decode("ascii", "ignore")
        if nm.startswith(".rela") or nm in (".got", ".got.plt", ".data", ".bss", ".dynamic"):
            assert sh_sz == 0, f"Forbidden section {nm}: {sh_sz} B"
        if sh_type == 2:
            str_off, = struct.unpack_from("<Q", eb, e_shoff + sh_link * e_shent + 24)
            for off in range(sh_off, sh_off + sh_sz, 24):
                st_name, _, _, _, st_val, _ = struct.unpack_from("<IBBHQQ", eb, off)
                snm = eb[str_off + st_name : eb.index(b"\x00", str_off + st_name)].decode("ascii", "ignore")
                if snm in ("avcam_bt_open_hook", "avcam_bt_send_hook", "__rodata_start"):
                    syms[snm] = st_val

    assert syms["avcam_bt_open_hook"] == CAVE_OPEN_OFF
    assert syms["avcam_bt_send_hook"] == CAVE_SEND_OFF

    code = raw.read_bytes()
    assert len(code) % 4 == 0 and CAVE_OPEN_OFF + len(code) <= CAVE_CODE_END

    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    ro_rel = syms["__rodata_start"] - CAVE_OPEN_OFF
    has_cntvct = False
    has_dc_cvac = False
    n_ins = 0
    for rel in range(0, ro_rel, 4):
        w, = struct.unpack_from("<I", code, rel)
        addr = CAVE_OPEN_OFF + rel
        if w == 0 and CAVE_OPEN_OFF < addr < CAVE_SEND_OFF:
            continue
        di = list(md.disasm(code[rel : rel + 4], addr))
        assert len(di) == 1
        ins = di[0]
        n_ins += 1
        assert ins.mnemonic != "adrp"
        assert not ins.mnemonic.startswith(LSE_PREFIXES)
        assert not ins.mnemonic.startswith(FP_PREFIXES)
        assert not FP_REG_RE.search(ins.op_str)
        if ins.mnemonic == "mrs" and "cntvct_el0" in ins.op_str:
            has_cntvct = True
        if ins.mnemonic == "dc" and "cvac" in ins.op_str:
            has_dc_cvac = True
    assert has_cntvct and has_dc_cvac
    print(f"  Capstone av-cam.bin cave audit PASSED: {len(code)} B ({n_ins} insns @ 0x{CAVE_OPEN_OFF:06x}..0x{CAVE_OPEN_OFF+len(code):06x}, "
          f"0 ADRP, 0 LSE, 0 FP, cntvct_el0 + dc cvac verified)")
    return code


def parse_elf_sections(elf_bytes: bytes):
    e_shoff, = struct.unpack_from("<Q", elf_bytes, 0x28)
    e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf_bytes, 0x3A)
    shstr_off, = struct.unpack_from("<Q", elf_bytes, e_shoff + e_shstr * e_shent + 24)
    out = {}
    for i in range(e_shnum):
        sh = e_shoff + i * e_shent
        nm_off, sh_type, sh_flags, sh_addr, sh_off, sh_sz, sh_link, _, _, sh_entsz = struct.unpack_from("<IIQQQQIIQQ", elf_bytes, sh)
        nm = elf_bytes[shstr_off + nm_off : elf_bytes.index(b"\x00", shstr_off + nm_off)].decode("ascii", "ignore")
        out[nm] = (sh_type, sh_flags, sh_addr, sh_off, sh_sz, sh_link, sh_entsz)
    return out


def audit_built_so(so_path: Path):
    raw = so_path.read_bytes()
    assert len(raw) <= 65520
    assert raw[:4] == b"\x7fELF" and raw[4] == 2 and struct.unpack_from("<H", raw, 18)[0] == 183
    for tok in NVRAM_TOKENS:
        assert tok not in raw

    secs = parse_elf_sections(raw)
    dynstr_off = secs[".dynstr"][3]
    e_phoff, = struct.unpack_from("<Q", raw, 32)
    e_phent, e_phnum = struct.unpack_from("<HH", raw, 54)
    dyn_off = dyn_sz = 0
    for i in range(e_phnum):
        p = struct.unpack_from("<IIQQQQQQ", raw, e_phoff + i * e_phent)
        if p[0] == 2:
            dyn_off, dyn_sz = p[2], p[5]
    soname = ""
    for off in range(dyn_off, dyn_off + dyn_sz, 16):
        tag, val = struct.unpack_from("<qQ", raw, off)
        if tag == 0: break
        assert tag != 1
        if tag == 14:
            soname = raw[dynstr_off + val : raw.index(b"\x00", dynstr_off + val)].decode("ascii")
    assert soname == "libJit.so"

    if ".dynsym" in secs:
        _, _, _, o0, sz, _, esz = secs[".dynsym"]
        for off in range(o0 + (esz or 24), o0 + sz, esz or 24):
            st_name, _, _, st_shndx, _, _ = struct.unpack_from("<IBBHQQ", raw, off)
            if st_shndx == 0 and st_name:
                nm = raw[dynstr_off + st_name : raw.index(b"\x00", dynstr_off + st_name)].decode("ascii", "ignore")
                raise AssertionError(f"Undef dynsym {nm} in {so_path.name}")

    _, _, va0, off0, sz, _, _ = secs[".text"]
    md = C.Cs(C.CS_ARCH_ARM64, C.CS_MODE_LITTLE_ENDIAN)
    insns = list(md.disasm(raw[off0 : off0 + sz], va0))
    assert len(insns) * 4 == sz
    for ins in insns:
        assert not ins.mnemonic.startswith(LSE_PREFIXES)
        assert not ins.mnemonic.startswith(FP_PREFIXES)
        assert not FP_REG_RE.search(ins.op_str)
    assert any(i.mnemonic == "mrs" and "ctr_el0" in i.op_str for i in insns)
    assert any(i.mnemonic == "dc"  and i.op_str.startswith("cvau") for i in insns)
    assert any(i.mnemonic == "ic"  and i.op_str.startswith("ivau") for i in insns)
    sha = hashlib.sha256(raw).hexdigest()
    print(f"  Built {so_path.name}: {len(raw):5d} B (headroom {65520-len(raw):5d} B), DT_SONAME=libJit.so, 0 LSE, 0 FP, VIPT OK, SHA256={sha}")
    return len(raw), sha


def audit_avcam_collisions(our_entries):
    our_writes = [(o, o + l) for o, l, k, _, _ in our_entries if k != 0]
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
            txt = hp.read_text(encoding="utf-8", errors="ignore")
            m = re.search(r"static const struct (?:mp_site|ad_site) mp_av\[[^\]]*\]\s*=\s*\{(.*?)\};", txt, re.S)
            if not m:
                continue
            audited += 1
            for row in re.finditer(r"\{\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,\s*(\d+)[uUlL]*\s*,", m.group(1)):
                o, l, k = int(row.group(1), 0), int(row.group(2), 0), int(row.group(3), 0)
                for a0, a1 in our_writes:
                    assert a1 <= o or a0 >= o + l, f"AV-CAM COLLISION vs {hp.name}"
                if k != 0:
                    for a0, a1 in our_guards:
                        assert a1 <= o or a0 >= o + l, f"AV-CAM GUARD COLLISION vs {hp.name}"
    print(f"  AV-CAM collision audit PASSED: {audited} peer av-cam.bin headers audited, 0 collisions!")
    return audited


def run_host_and_qemu_tests(hdr_path: Path):
    if _paths.skip_host_tests():
        print("  [SKIP] Host & QEMU avcam_bt_audio tests skipped (A7CII_SKIP_HOST_TESTS=1)")
        return {}

    if str(TEST_CT6) not in sys.path:
        sys.path.insert(0, str(TEST_CT6))
    if str(TEST_CT6.parent / "CT1_usb_first_contact") not in sys.path:
        sys.path.insert(0, str(TEST_CT6.parent / "CT1_usb_first_contact"))
    import ct6_level1_run as ct6

    L1 = None
    qemu_bin = None
    if not _paths.skip_qemu():
        sys.path.insert(0, str(MOD_ROOT / "qemu-bench"))
        import layer1_qemu_harness as L1  # type: ignore
        qemu_bin, _ = L1.ensure_guest_binaries(PY)

    ldr_src = _paths.find_file("avcam_bt_audio_loader.c")
    tst_src = _paths.find_file("test_avcam_bt_audio_v1.c")
    summaries = {}
    with tempfile.TemporaryDirectory(dir=OUT_ROOT, prefix="_tst_") as td_s:
        td = Path(td_s)
        for lv in (19, 20):
            t_exe = _paths.host_exe(td / f"test_avcam_bt_l{lv}")
            t_dmp = td / f"avcam_bt_l{lv}_result.txt"
            run([
                str(PY), "-B", "-m", "ziglang", "cc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
                "-DHOST_TEST", f"-DLEVEL={lv}",
                f'-DMP_H="{hdr_path.resolve().as_posix()}"',
                "-DAVCAM_PHYS=0x401000000ULL",
                f"-I{_paths.SRC_DIR}",
                str(tst_src), str(ldr_src), "-lm", "-o", str(t_exe),
            ])
            hout = run([str(t_exe), str(t_dmp)]).strip()
            print(f"  [HOST L{lv}] {hout}")
            assert "0 failed" in hout

            ct6.LEVEL = lv
            facts = ct6.check_result(t_dmp.read_bytes())
            assert facts["header_ok"] and facts["complete"], facts
            f19 = facts["level1920"]
            want_verb = "apply" if lv == 19 else "put back"
            assert f19["verb"] == want_verb and f19["design"] == DESIGN, f19
            assert f19["checks_passed"] is True and f19["done"] is True and f19["problems"] == [], f19

            qout = "skipped"
            if L1 is not None and qemu_bin is not None:
                t_a64 = td / f"test_avcam_bt_l{lv}_a64"
                run([
                    str(PY), "-B", "-m", "ziglang", "cc",
                    "-target", "aarch64-linux-musl", "-mcpu=cortex_a53", "-mno-outline-atomics",
                    "-static", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
                    "-DHOST_TEST", f"-DLEVEL={lv}",
                    f'-DMP_H="{hdr_path.resolve().as_posix()}"',
                    "-DAVCAM_PHYS=0x401000000ULL",
                    f"-I{_paths.SRC_DIR}",
                    str(tst_src), str(ldr_src), "-lm", "-o", str(t_a64),
                ])
                qout = run(["wsl", "-d", "Ubuntu", "--", L1.win_to_wsl_path(qemu_bin), L1.win_to_wsl_path(t_a64)]).strip()
                print(f"  [QEMU AARCH64 L{lv}] {qout}")
                assert "0 failed" in qout
            summaries[f"L{lv}_host"] = hout
            summaries[f"L{lv}_qemu"] = qout
    return summaries


def run_c2_selftests(pins):
    if _paths.skip_builder_selftest():
        return
    if str(KIT_CT6) not in sys.path:
        sys.path.insert(0, str(KIT_CT6))
    spec = importlib.util.spec_from_file_location("c2_level_run", str(KIT_CT6 / "c2_level_run.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    for lv, (sha, _) in pins.items():
        mod.PINS[(lv, DESIGN)] = sha
    mod.install()
    for lv, (sha, _) in sorted(pins.items()):
        so_bytes = (OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so").read_bytes()
        mod.R.LIB_SHA256 = sha
        done = mod.R.selftest(so_bytes)
        assert len(done) == 36
        print(f"  c2_level_run --selftest Level {lv} ({DESIGN}): {len(done)}/36 PASS!")


def main():
    for d in (OUT_C2, OUT_HELPER, OUT_DESIGNS):
        d.mkdir(parents=True, exist_ok=True)
    for fn in ("bt_audio_bridge_abi.h", "avcam_bt_audio_cave.c",
               "avcam_bt_audio_loader.c", "test_avcam_bt_audio_v1.c"):
        audit_cleanroom(_paths.find_file(fn))

    av = AVCAM_P.read_bytes()
    libmpr = LIBMPR_P.read_bytes()
    av_sha = hashlib.sha256(av).hexdigest()
    assert av_sha == "90343f5f2edc0393ad8809d907cfe648dfd3a82ce0ef39cf06167929d8955096"

    with tempfile.TemporaryDirectory(dir=OUT_ROOT, prefix="_cave_") as td_s:
        cave_bytes = build_cave_bin(Path(td_s))

    assert av[0x46BC70:0x46C000] == b"\x00" * (0x46C000 - 0x46BC70)
    assert av[MBOX_OFF : MBOX_OFF + MBOX_BYTES] == b"\x00" * MBOX_BYTES
    assert 0x089018 <= CAVE_OPEN_OFF and CAVE_OPEN_OFF + len(cave_bytes) <= CAVE_CODE_END <= 0x089C50
    assert CAVE_OPEN_OFF >= 0x10000 and MBOX_OFF >= 0x10000
    stock_open = av[HOOK_OPEN_OFF : HOOK_OPEN_OFF + 4]
    stock_send = av[HOOK_SEND_OFF : HOOK_SEND_OFF + 4]
    assert stock_open == bytes.fromhex("695200b9")
    assert stock_send == bytes.fromhex("c91200f9")
    patch_open = encode_bl(HOOK_OPEN_OFF, CAVE_OPEN_OFF)
    patch_send = encode_bl(HOOK_SEND_OFF, CAVE_SEND_OFF)

    mp_av = [
        (0x089008, 16, 0, av[0x089008:0x089018], b""),
        (0x089C40, 16, 0, av[0x089C40:0x089C50], b""),
        (0x46BC50, 16, 0, av[0x46BC50:0x46BC60], b""),
        (0x46BC60, 16, 0, av[0x46BC60:0x46BC70], b""),
        (0x082E60, 16, 0, av[0x082E60:0x082E70], b""),
        (0x082E74, 16, 0, av[0x082E74:0x082E84], b""),
        (0x083044, 16, 0, av[0x083044:0x083054], b""),
        (0x083058, 16, 0, av[0x083058:0x083068], b""),
    ]
    for rel in range(0, len(cave_bytes), 16):
        chunk = cave_bytes[rel : rel + 16]
        stock_chunk = av[CAVE_OPEN_OFF + rel : CAVE_OPEN_OFF + rel + len(chunk)]
        mp_av.append((CAVE_OPEN_OFF + rel, len(chunk), 1, stock_chunk, chunk))

    init_mbox_hdr = struct.pack("<II", 0x42415442, 1) + b"\x00" * 8
    init_dsp_hdr  = struct.pack("<II", 0x50534442, 1) + b"\x00" * 8
    mp_av.append((MBOX_OFF, 16, 2, b"\x00" * 16, init_mbox_hdr))
    for rel in range(16, 128, 16):
        mp_av.append((MBOX_OFF + rel, 16, 2, b"\x00" * 16, b"\x00" * 16))
    mp_av.append((MBOX_OFF + 128, 16, 2, b"\x00" * 16, init_dsp_hdr))
    for rel in range(144, MBOX_BYTES, 16):
        mp_av.append((MBOX_OFF + rel, 16, 2, b"\x00" * 16, b"\x00" * 16))

    mp_av.append((HOOK_SEND_OFF, 4, 1, stock_send, patch_send))
    mp_av.append((HOOK_OPEN_OFF, 4, 1, stock_open, patch_open))

    spans = sorted((o, o + l) for o, l, _, _, _ in mp_av)
    for (a0, a1), (b0, _) in zip(spans, spans[1:]):
        assert a1 <= b0

    audited = audit_avcam_collisions(mp_av)

    hdr_path = OUT_HELPER / f"expected_mp_{DESIGN}.h"
    lines = [
        f"/* Auto-generated by build_avcam_bt_audio_v1.py: {DESIGN} (ILCE-7CM2 Ver. 2.01, av-cam.bin {av_sha[:16]}).",
        f" * Cave: 0x{CAVE_OPEN_OFF:06x}..0x{CAVE_OPEN_OFF+len(cave_bytes):06x} ({len(cave_bytes)} B, .text page 0x{MP_AV_CAVE_PAGE:06x}), "
        f"Mailbox+DSP: 0x{MBOX_OFF:06x}..0x{MBOX_OFF+MBOX_BYTES:06x} ({MBOX_BYTES} B, phys 0x{0x401000000+MBOX_OFF:x}).",
        f" * Hooks: 0x083054 (OpenLpcmMemUnit) -> bl #0x{CAVE_OPEN_OFF:x}, 0x082e70 (SendLpcmPin) -> bl #0x{CAVE_SEND_OFF:x}. 0 Page-0, 0 NVRAM, 0 CP. */",
        f'#define MP_DESIGN "{DESIGN}"',
        '#define MP_LIB "libmpr.so"',
        f"#define MP_AV_CAVE_PAGE 0x{MP_AV_CAVE_PAGE:x}UL",
        f"#define MP_AV_MBOX_PAGE 0x{MP_AV_MBOX_PAGE:x}UL",
        f"#define MP_AV_SEND_PAGE 0x{MP_AV_SEND_PAGE:x}UL",
        f"#define MP_AV_OPEN_PAGE 0x{MP_AV_OPEN_PAGE:x}UL",
        f"#define MP_AV_MBOX_OFF  0x{MBOX_OFF:x}UL",
        f"#define MP_AV_KVA       0x{MP_AV_KVA:x}ULL",
        f"#define MP_AV_ALIGN     0x{MP_AV_ALIGN:x}ULL",
        f"#define MP_MAX          {len(mp_av) + 8}",
        "struct mp_site { u32 off; u8 len; u8 kind; u8 stock[16]; u8 changed[16]; };",
        "static const struct mp_site mp_av[] = {",
    ]
    for off, ln, kd, sb, cb in mp_av:
        lines.append(f"    {{ 0x{off:x}, {ln:2d}, {kd}, {{ {fmt16(sb)} }}, {{ {fmt16(cb)} }} }},")
    lines.append("};")
    lines.append("static const struct mp_site mp_lm[] = {")
    lines.append(f"    {{ 0x0, 16, 0, {{ {fmt16(libmpr[:16])} }}, {{ {fmt16(b'')} }} }},")
    lines.append("};")
    hdr_path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")

    ldr_src = _paths.find_file("avcam_bt_audio_loader.c")
    cc_so = [
        str(PY), "-B", "-m", "ziglang", "cc",
        "-target", "aarch64-linux-gnu", "-mcpu=generic-fp_armv8-neon", "-mno-outline-atomics",
        "-mgeneral-regs-only", "-fno-vectorize", "-fno-slp-vectorize", "-fno-tree-vectorize",
        "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared",
        "-nostdlib", "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
        "-fno-asynchronous-unwind-tables", "-Wl,-soname,libJit.so",
        "-Wl,--no-undefined", "-Wl,-z,now", "-g0", "-s", "-Wl,-z,max-page-size=4096",
        "-Wl,--build-id=none",
    ]
    pins = {}
    for lv in (19, 20):
        so_path = OUT_C2 / f"libJit_c2_level{lv}_{DESIGN}.so"
        run(cc_so + [
            f"-I{OUT_HELPER}", f"-I{_paths.SRC_DIR}", f"-DLEVEL={lv}",
            f'-DMP_H="{hdr_path.resolve().as_posix()}"',
            "-DAVCAM_PHYS=0x401000000UL",
            str(ldr_src), "-o", str(so_path),
        ])
        sz, sha = audit_built_so(so_path)
        pins[lv] = (sha, sz)

    summaries = run_host_and_qemu_tests(hdr_path)
    run_c2_selftests(pins)

    des = {
        "design": DESIGN,
        "build": "a7c2_201",
        "camera": "ILCE-7CM2 (A7C II), firmware 2.01",
        "title": "av-cam.bin 48 kHz LPCM Wireless Mic Bridge + Safety -12 dB Ch 2 Track & Soft-Knee Peak Limiter (0 CP, 0 NVRAM)",
        "target_binary": "av-cam.bin",
        "library_guard": "libmpr.so",
        "levels": [19, 20],
        "avcam_phys": "0x401000000",
        "cave_range": f"0x{CAVE_OPEN_OFF:06x}..0x{CAVE_OPEN_OFF+len(cave_bytes):06x}",
        "cave_bytes": len(cave_bytes),
        "mailbox_offset": hex(MBOX_OFF),
        "mailbox_phys": hex(0x401000000 + MBOX_OFF),
        "hooks": [
            {"offset": hex(HOOK_OPEN_OFF), "func": "CdLpcmPinSender::OpenLpcmMemUnit", "stock": stock_open.hex(), "patch": patch_open.hex()},
            {"offset": hex(HOOK_SEND_OFF), "func": "CdLpcmPinSender::SendLpcmPin",     "stock": stock_send.hex(), "patch": patch_send.hex()},
        ],
        "peer_headers_audited": audited,
        "collisions": 0,
        "tests": summaries,
        "outputs": {
            f"level{lv}": {"file": f"libJit_c2_level{lv}_{DESIGN}.so", "bytes": sz, "sha256": sha}
            for lv, (sha, sz) in sorted(pins.items())
        },
    }
    (OUT_DESIGNS / f"{DESIGN}.json").write_text(json.dumps(des, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"=== {DESIGN} COMPLETE ===")


if __name__ == "__main__":
    main()
